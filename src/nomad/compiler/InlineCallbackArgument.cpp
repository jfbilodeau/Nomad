// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/InlineCallbackArgument.hpp>

#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>

namespace nomad {

InlineCallbackArgument::InlineCallbackArgument(
    const NomadIndex line,
    const NomadIndex column,
    const CallableId functionId
):
    Argument(line, column, nullptr),
    m_functionId(functionId)
{}

OverloadArgument InlineCallbackArgument::getOverloadArgument(
    CompilerContext* context,
    ScriptCallableBase*
) {
    const auto* callback = context->getRuntime()->getScriptFunction(m_functionId);
    OverloadArgument argument;
    argument.callbackParameterCount = callback->getParameterCount() - callback->getCaptureCount();
    argument.callbackReturnType = callback->getReturnType();

    return argument;
}

bool InlineCallbackArgument::bindParameter(
    CompilerContext* context,
    ScriptCallableBase* function,
    const Type* type
) {
    const auto* expected = type != nullptr ? type->asCallback() : nullptr;
    if (expected == nullptr) {
        reportError(context, function, "Inline callback does not match the selected parameter");

        return false;
    }

    if (!bindCallbackParameters(context, function, *expected)) {
        return false;
    }

    if (getType() != type) {
        setType(type);
        m_bound = createCallbackArgument(getLine(), getColumn(), type, m_functionId);
    }

    return true;
}

bool InlineCallbackArgument::bindCallbackParameters(
    CompilerContext* context,
    ScriptCallableBase* function,
    const FunctionType& type
) {
    auto* callback = context->getRuntime()->getScriptFunction(m_functionId);
    if (type.getParameterCount() != callback->getParameterCount() - callback->getCaptureCount()) {
        reportError(context, function, "Inline callback does not match the selected parameter");

        return false;
    }

    for (auto index = NomadIndex{0}; index < type.getParameterCount(); ++index) {
        callback->addParameter(
            callback->getParameterName(toNomadId(index)),
            type.getParameterType(toNomadId(index)),
            ""
        );
    }

    return true;
}

void InlineCallbackArgument::onResolve(CompilerContext* context, ScriptCallableBase* function) {
    if (m_bound == nullptr) {
        reportError(context, function, "Cannot determine the expected callback signature");

        return;
    }

    (void)m_bound->resolve(context, function);
}

void InlineCallbackArgument::onCompile(Compiler* compiler, ScriptCallableBase* function) {
    m_bound->generateCode(compiler, function);
}

} // namespace nomad
