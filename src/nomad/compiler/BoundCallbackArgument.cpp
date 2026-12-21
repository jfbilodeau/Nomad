// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#include <nomad/compiler/BoundCallbackArgument.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/InlineCallbackArgument.hpp>

#include <nomad/compiler/statements/ReturnStatement.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>

#include <utility>

namespace nomad {

BoundCallbackArgument::BoundCallbackArgument(
    const NomadIndex line,
    const NomadIndex column,
    std::unique_ptr<Expression> receiver,
    const VariableId receiverVariable,
    const CallableId functionId,
    NomadString methodName
):
    Argument(line, column, nullptr),
    m_receiver(std::move(receiver)),
    m_receiverVariable(receiverVariable),
    m_functionId(functionId),
    m_methodName(std::move(methodName))
{
    if (m_methodName.empty()) {
        m_callback = std::make_unique<InlineCallbackArgument>(line, column, functionId);
    }
}

bool BoundCallbackArgument::usesReceiver() const {
    return m_receiver->usesReceiver();
}

bool BoundCallbackArgument::resolveReceiver(CompilerContext* context, ScriptCallableBase* function) {
    if (!m_receiver->resolve(context, function)) {
        return false;
    }

    const auto* type = m_receiver->getType();
    if (type == nullptr) {
        reportError(context, function, "Cannot determine bind receiver type");

        return false;
    }

    if (!type->isClass() && !type->isStruct()) {
        reportError(context, function, "bind requires a class or struct receiver");

        return false;
    }

    function->setVariableType(m_receiverVariable, type);

    return true;
}

OverloadArgument BoundCallbackArgument::getOverloadArgument(
    CompilerContext* context,
    ScriptCallableBase* function
) {
    if (m_callback != nullptr) {
        return m_callback->getOverloadArgument(context, function);
    }

    OverloadArgument argument;
    argument.type = getType();
    argument.pending = true;

    return argument;
}

void BoundCallbackArgument::createMethodBody(CompilerContext* context, const FunctionType& type) {
    auto* callback = context->getRuntime()->getScriptFunction(m_functionId);
    ArgumentList arguments;
    for (auto index = NomadIndex{0}; index < type.getParameterCount(); ++index) {
        const auto name = "boundArgument" + std::to_string(index);
        const auto* parameterType = type.getParameterType(index);
        callback->addParameter(name, parameterType, "");
        arguments.addExpressionArgument(
            getLine(),
            getColumn(),
            parameterType,
            std::make_unique<IdentifierExpression>(nullptr, getLine(), getColumn(), name)
        );
    }

    auto call = std::make_unique<NativeMemberExpression>(
        nullptr,
        getLine(),
        getColumn(),
        "this." + m_methodName,
        m_methodName,
        std::make_unique<IdentifierExpression>(nullptr, getLine(), getColumn(), "this"),
        std::move(arguments)
    );
    auto body = std::make_unique<FunctionNode>(getLine(), getColumn());
    body->setEndSpan(getEndLine(), getEndColumn());
    if (type.getReturnType()->isVoid()) {
        call->setAllowVoid(true);
        body->addStatement(std::make_unique<ExpressionStatement>(
            getLine(),
            getColumn(),
            std::move(call)
        ));
    } else {
        body->addStatement(std::make_unique<ReturnStatementNode>(
            getLine(),
            getColumn(),
            std::move(call)
        ));
    }

    context->getCompiler()->setFunctionBody(m_functionId, std::move(body));
    m_callback = std::make_unique<InlineCallbackArgument>(getLine(), getColumn(), m_functionId);
}

bool BoundCallbackArgument::bindParameter(
    CompilerContext* context,
    ScriptCallableBase* function,
    const Type* type
) {
    const auto* expected = type != nullptr ? type->asCallback() : nullptr;
    if (expected == nullptr) {
        reportError(context, function, "bind requires an expected callback signature");

        return false;
    }

    if (!resolveReceiver(context, function)) {
        return false;
    }

    if (!m_methodName.empty()) {
        const auto* owner = m_receiver->getType()->asCompositeType();
        if (owner == nullptr || owner->getMethod(m_methodName) == nullptr) {
            reportError(context, function, "Unknown bind method '" + m_methodName + "'");

            return false;
        }

        if (m_callback == nullptr) {
            createMethodBody(context, *expected);
        }
    }

    auto* callback = context->getRuntime()->getScriptFunction(m_functionId);
    callback->createCapture(m_receiverVariable, "this", m_receiver->getType());
    if (!m_callback->bindParameter(context, function, type)) {
        return false;
    }

    setType(type);

    return true;
}

void BoundCallbackArgument::onResolve(CompilerContext* context, ScriptCallableBase* function) {
    if (!bindParameter(context, function, getType())) {
        return;
    }

    (void)m_callback->resolve(context, function);
}

void BoundCallbackArgument::onCompile(Compiler* compiler, ScriptCallableBase* function) {
    m_receiver->compileIntoLocal(compiler, function, m_receiverVariable);
    m_callback->generateCode(compiler, function);
    m_receiver->getType()->emitFreeFunctionVariable(
        *compiler,
        function->getVariableOffset(m_receiverVariable)
    );
}

} // namespace nomad
