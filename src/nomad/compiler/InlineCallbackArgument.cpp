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
    argument.type = getType();
    argument.callbackParameterCount = callback->getParameterCount() - callback->getCaptureCount() -
        (callback->getCallbackReceiverType() != nullptr ? 1 : 0);

    return argument;
}

bool InlineCallbackArgument::bindParameter(
    CompilerContext* context,
    ScriptCallableBase* function,
    const Type* type
) {
    if (m_bound == nullptr || getType() != type) {
        m_bound = createCallbackArgument(getLine(), getColumn(), type, m_functionId);
    }

    if (!m_bound->bindParameter(context, function, type)) {
        return false;
    }

    setType(type);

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
