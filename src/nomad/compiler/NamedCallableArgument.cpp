// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/NamedCallableArgument.hpp>

#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/interpreter/InterpreterValue.hpp>

namespace nomad {

NamedCallableArgument::NamedCallableArgument(
    const NomadIndex line,
    const NomadIndex column,
    NomadString name,
    std::unique_ptr<Argument> value
):
    Argument(line, column, nullptr),
    m_name(std::move(name)),
    m_value(std::move(value))
{}

OverloadArgument NamedCallableArgument::getOverloadArgument(
    CompilerContext* context,
    ScriptCallableBase* function
) {
    if (m_bound != nullptr) {
        return m_bound->getOverloadArgument(context, function);
    }

    if (m_value != nullptr) {
        return m_value->getOverloadArgument(context, function);
    }

    reportError(context, function, "Callable '" + m_name + "' requires arguments");

    return {.pending = true};
}

bool NamedCallableArgument::bindParameter(
    CompilerContext* context,
    ScriptCallableBase* function,
    const Type* type
) {
    if (m_bound != nullptr && getType() == type) {
        return true;
    }

    const auto* callback = type != nullptr ? type->asCallback() : nullptr;
    if (callback != nullptr) {
        const auto id = resolveCallbackFunction(context, function, m_name, callback, getLine(), getColumn());
        if (id.isInvalid()) {
            return false;
        }

        m_bound = createCallbackArgument(getLine(), getColumn(), type, id);
    } else {
        if (m_value == nullptr) {
            reportError(context, function, "Callable '" + m_name + "' requires arguments");

            return false;
        }

        m_bound = std::move(m_value);
        m_bound->setType(type);
    }

    setType(type);

    return true;
}

NomadIndex NamedCallableArgument::getStackValueCount() const {
    return m_bound != nullptr ? m_bound->getStackValueCount() : NomadIndex{1};
}

void NamedCallableArgument::onResolve(CompilerContext* context, ScriptCallableBase* function) {
    if (m_bound == nullptr) {
        reportError(context, function, "Cannot determine the parameter type for callable '" + m_name + "'");

        return;
    }

    (void)m_bound->resolve(context, function);
}

void NamedCallableArgument::onCompile(Compiler* compiler, ScriptCallableBase* function) {
    m_bound->generateCode(compiler, function);
}

InterpreterValue NamedCallableArgument::onEvaluate(InterpreterContext& context) const {
    return m_bound->evaluate(context);
}

} // namespace nomad
