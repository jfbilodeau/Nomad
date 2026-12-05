// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/NamedCallableArgument.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/interpreter/InterpreterValue.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>

namespace nomad {

NamedCallableArgument::NamedCallableArgument(
    const NomadIndex line,
    const NomadIndex column,
    NomadString name
):
    Argument(line, column, nullptr),
    m_name(std::move(name))
{}

OverloadArgument NamedCallableArgument::getOverloadArgument(
    CompilerContext* context,
    ScriptCallableBase* function
) {
    if (m_bound != nullptr) {
        return m_bound->getOverloadArgument(context, function);
    }

    OverloadArgument argument;
    argument.pending = true;
    const auto* runtime = context->getRuntime();
    const auto* callable = runtime->getFunction(runtime->getFunctionId(
        context->getCompiler()->resolveDeclarationName(m_name, function)
    ));
    if (callable != nullptr) {
        const auto* script = callable->asScriptFunction();
        argument.callbackParameterCount = callable->getParameterCount() -
            (script != nullptr ? script->getCaptureCount() : NomadIndex{0});
    }

    return argument;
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
    if (callback == nullptr) {
        reportError(context, function, "Named callable '" + m_name + "' requires a callback parameter");

        return false;
    }

    const auto id = resolveCallbackFunction(context, function, m_name, callback, getLine(), getColumn());
    if (id.isInvalid()) {
        return false;
    }

    m_bound = createCallbackArgument(getLine(), getColumn(), type, id);
    setType(type);

    return true;
}

void NamedCallableArgument::onResolve(CompilerContext* context, ScriptCallableBase* function) {
    if (m_bound == nullptr && getType() != nullptr && !bindParameter(context, function, getType())) {
        return;
    }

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
