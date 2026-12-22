// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Argument.hpp>

#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/CompilerDiagnostic.hpp>
#include <nomad/compiler/Expression.hpp>

#include <nomad/compiler/statements/ReturnStatement.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/Path.hpp>
#include <nomad/system/String.hpp>

#include <optional>
#include <span>
#include <utility>

namespace nomad {

std::unique_ptr<Argument> createSourceArgument(
    const NomadIndex line,
    const NomadIndex column,
    const Type* type,
    const ScriptCallableBase& function
) {
    switch (type->getRuntime()->getParameterShape(type)) {
        case ParameterShape::SourceFile:
            return createFileNameArgument(
                line,
                column,
                type,
                pathToUtf8(pathFromUtf8(function.getRelativeSourcePath()).filename())
            );

        case ParameterShape::SourceFunction:
            return createFunctionNameArgument(line, column, type, function.getQualifiedName());

        case ParameterShape::SourceLine:
            return createLineNumberArgument(line, column, type);

        default:
            throw NomadBug("Source argument requires a compiler-supplied parameter type");
    }
}

CallableId resolveCallbackFunction(
    CompilerContext* context,
    ScriptCallableBase* function,
    const NomadString& name,
    const FunctionType* callbackType,
    const NomadIndex line,
    const NomadIndex column
) {
    auto* runtime = context->getRuntime();
    const auto report = [&](const NomadString& message) {
        context->addError(message, function != nullptr ? function->getPath() : context->getSourceName(), line, column);
    };
    if (callbackType->getReceiverType() != nullptr) {
        report("Message handlers require a class-qualified method reference or an anonymous method");

        return CallableId::INVALID;
    }

    const auto registeredName = context->getCompiler()->resolveDeclarationName(name, function);
    auto id = runtime->getScriptFunctionId(registeredName);
    if (runtime->getFunctionOverloadCount(registeredName) > 1) {
        std::vector<const Type*> types;
        for (auto index = NomadIndex{0}; index < callbackType->getParameterCount(); ++index) {
            types.push_back(callbackType->getParameterType(toNomadId(index)));
        }

        const auto resolution = runtime->resolveFunction(registeredName, types);
        if (!resolution.isResolved()) {
            report(describeResolveFailure(name, resolution));

            return CallableId::INVALID;
        }

        id = runtime->getScriptFunction(resolution.id) != nullptr ? resolution.id : CallableId::INVALID;
    }

    const auto* callback = runtime->getScriptFunction(id);
    if (callback == nullptr) {
        report("Unknown callback function name '" + name + "'");

        return CallableId::INVALID;
    }

    if (callback->getParameterCount() - callback->getCaptureCount() != callbackType->getParameterCount()) {
        report("Callback function '" + name + "' has incorrect number of parameters");

        return CallableId::INVALID;
    }

    for (auto index = NomadIndex{0}; index < callbackType->getParameterCount(); ++index) {
        const auto expected = callbackType->getParameterType(toNomadId(index));
        const auto actual = callback->getParameterType(toNomadId(index));
        if (expected == nullptr || actual == nullptr || !expected->sameType(actual)) {
            report("Callback function '" + name + "' parameter type mismatch at index " + toString(index));

            return CallableId::INVALID;
        }
    }

    return id;
}


//////////////////////////////////////////////////////////////////////////////
/// Declare specialized argument types.
//////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////
// ExpressionArgument
///////////////////////////////////////////////////////////////////////////////
class ExpressionArgument : public Argument {
public:
    ExpressionArgument(
        NomadIndex line,
        NomadIndex column,
        const Type* type,
        std::unique_ptr<Expression> expression
    );

    [[nodiscard]] const Type* resolveOverloadType(CompilerContext* context, ScriptCallableBase* function) override;
    [[nodiscard]] OverloadArgument getOverloadArgument(
        CompilerContext* context,
        ScriptCallableBase* function
    ) override;
    [[nodiscard]] NomadIndex getStackValueCount() const override;
    [[nodiscard]] bool usesReceiver() const override;
    [[nodiscard]] bool bindParameter(
        CompilerContext* context,
        ScriptCallableBase* function,
        const Type* type
    ) override;

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override;

private:
    // Resolves `m_expression`, so overload resolution and the regular resolve pass can both ask for its type.
    bool resolveExpression(CompilerContext* context, ScriptCallableBase* function);

    std::unique_ptr<Expression> m_expression;
    std::unique_ptr<Argument> m_callback;
    VariableId m_stagingVariable = VariableId::INVALID;
    bool m_directStack = false;
};

///////////////////////////////////////////////////////////////////////////////
// PredicateArgument
///////////////////////////////////////////////////////////////////////////////
class PredicateArgument : public Argument {
public:
    PredicateArgument(NomadIndex line, NomadIndex column, CallableId predicateFunctionId);

protected:
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;

private:
    CallableId m_predicateFunctionId;
};

///////////////////////////////////////////////////////////////////////////////
// CallbackArgument
///////////////////////////////////////////////////////////////////////////////
class CallbackArgument : public Argument {
public:
    CallbackArgument(NomadIndex line, NomadIndex column, const Type* type, CallableId functionId);
    CallbackArgument(
        NomadIndex line,
        NomadIndex column,
        const Type* type,
        CallableId functionId,
        std::unique_ptr<Expression> receiver,
        VariableId receiverVariable,
        NomadString methodName
    );

    [[nodiscard]]
    CallableId getFunctionId() const;
    [[nodiscard]] bool usesReceiver() const override;
    [[nodiscard]] OverloadArgument getOverloadArgument(
        CompilerContext* context,
        ScriptCallableBase* function
    ) override;
    [[nodiscard]] bool bindParameter(
        CompilerContext* context,
        ScriptCallableBase* function,
        const Type* type
    ) override;

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override;

private:
    struct ReceiverBinding {
        std::unique_ptr<Expression> receiver;
        VariableId variable;
        NomadString methodName;
        bool methodBodyCreated = false;
    };

    [[nodiscard]] bool resolveReceiver(CompilerContext* context, ScriptCallableBase* function);
    void createMethodBody(CompilerContext* context, const FunctionType& type);

    CallableId m_functionId;
    std::optional<ReceiverBinding> m_receiverBinding;
};

///////////////////////////////////////////////////////////////////////////////
// FileNameArgument
///////////////////////////////////////////////////////////////////////////////
class FileNameArgument: public Argument {
public:
    FileNameArgument(NomadIndex line, NomadIndex column, const Type* type, NomadString fileName);

protected:
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override;

private:
    NomadString m_fileName;
};

///////////////////////////////////////////////////////////////////////////////
// FunctionNameArgument
///////////////////////////////////////////////////////////////////////////////
class FunctionNameArgument: public Argument {
public:
    FunctionNameArgument(NomadIndex line, NomadIndex column, const Type* type, NomadString functionName);

protected:
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override;

private:
    NomadString m_functionName;
};

///////////////////////////////////////////////////////////////////////////////
// LineNumberArgument
///////////////////////////////////////////////////////////////////////////////
class LineNumberArgument: public Argument {
public:
    LineNumberArgument(NomadIndex line, NomadIndex column, const Type* type);

protected:
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override;

private:

};

///////////////////////////////////////////////////////////////////////////////
/// Argument implementations.
///////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////
// ExpressionArgument
///////////////////////////////////////////////////////////////////////////////
ExpressionArgument::ExpressionArgument(
    const NomadIndex line,
    const NomadIndex column,
    const Type* type,
    std::unique_ptr<Expression> expression
):
    Argument(line, column, type),
    m_expression(std::move(expression))
{
}

bool ExpressionArgument::resolveExpression(CompilerContext* context, ScriptCallableBase* function) {
    // Deliberately not cached: type inference resolves a function more than once, and the expression's type may only
    // settle on a later pass.
    return m_expression->resolve(context, function);
}

bool ExpressionArgument::usesReceiver() const {
    return m_expression->usesReceiver();
}

bool ExpressionArgument::bindParameter(
    CompilerContext* context,
    ScriptCallableBase* function,
    const Type* type
) {
    const auto* expected = type != nullptr ? type->asCallback() : nullptr;
    if (m_callback == nullptr && expected != nullptr && expected->getReceiverType() != nullptr) {
        if (const auto* member = m_expression->asNativeExpression()) {
            const auto errors = context->getErrorCount();
            m_callback = member->createCallbackArgument(context, function, *expected);
            if (context->getErrorCount() != errors) {
                return false;
            }
        }
    }

    if (m_callback != nullptr && !m_callback->bindParameter(context, function, type)) {
        return false;
    }

    return Argument::bindParameter(context, function, type);
}

const Type* ExpressionArgument::resolveOverloadType(CompilerContext* context, ScriptCallableBase* function) {
    if (m_callback != nullptr) {
        return m_callback->getType();
    }

    if (!resolveExpression(context, function)) {
        return nullptr;
    }

    return m_expression->getType();
}

OverloadArgument ExpressionArgument::getOverloadArgument(
    CompilerContext* context,
    ScriptCallableBase* function
) {
    if (m_callback != nullptr) {
        return m_callback->getOverloadArgument(context, function);
    }

    OverloadArgument argument;
    argument.type = resolveOverloadType(context, function);
    argument.pending = argument.type == nullptr;

    return argument;
}

void ExpressionArgument::onResolve(CompilerContext* context, ScriptCallableBase* function) {
    if (m_callback != nullptr) {
        (void)m_callback->resolve(context, function);

        return;
    }

    if (!resolveExpression(context, function)) {
        return;
    }

    const auto* argumentType = getType();
    const auto* expressionType = m_expression->getType();

    if (argumentType == nullptr || expressionType == nullptr) {
        reportError(context, function, "Cannot determine type of argument");
        return;
    }

    if (!argumentType->acceptsArgument(expressionType)) {
        reportError(
            context,
            function,
            "Argument type mismatch. Expected " + getTypeDisplayName(argumentType) + " but got " +
                getTypeDisplayName(expressionType)
        );
        return;
    }
    if (context->getMode() == CompilerMode::Script && expressionType->isStruct()) {
        m_directStack = m_expression->getStorageLocation().has_value();
        if (!m_directStack && m_stagingVariable.isInvalid()) {
            m_stagingVariable = function->registerVariable(
                "$argument" + std::to_string(function->getVariableCount()), expressionType);
        }
    }
}

NomadIndex ExpressionArgument::getStackValueCount() const {
    const auto* type = getType();
    return type != nullptr && type->isStruct() ? type->getSize() : 1;
}

void ExpressionArgument::onCompile(Compiler* compiler, ScriptCallableBase* function) {
    if (m_callback != nullptr) {
        m_callback->generateCode(compiler, function);

        return;
    }

    if (!m_directStack && m_stagingVariable.isValid()) {
        m_expression->compileIntoLocal(compiler, function, m_stagingVariable);
        const auto offset = function->getVariableOffset(m_stagingVariable);
        getType()->emitPushFunctionVariable(*compiler, offset);
        getType()->emitFreeFunctionVariable(*compiler, offset);
        return;
    }
    m_expression->compile(compiler, function, ExpressionTarget::Stack);
}

InterpreterValue ExpressionArgument::onEvaluate(InterpreterContext& context) const {
    return m_callback != nullptr ? m_callback->evaluate(context) : m_expression->evaluate(context);
}

///////////////////////////////////////////////////////////////////////////////
// PredicateArgument
///////////////////////////////////////////////////////////////////////////////
PredicateArgument::PredicateArgument(
    const NomadIndex line,
    const NomadIndex column,
    const CallableId predicateFunctionId
):
    Argument(line, column, nullptr),
    m_predicateFunctionId(predicateFunctionId)
{
}

void PredicateArgument::onCompile(Compiler* compiler, ScriptCallableBase* /*function*/) {
    compiler->addIndex(toNomadIndex(m_predicateFunctionId.id));
}

///////////////////////////////////////////////////////////////////////////////
// CallbackArgument
///////////////////////////////////////////////////////////////////////////////
CallbackArgument::CallbackArgument(NomadIndex line, NomadIndex column, const Type* type, const CallableId functionId):
    Argument(line, column, type),
    m_functionId(functionId)
{

}

CallbackArgument::CallbackArgument(
    const NomadIndex line,
    const NomadIndex column,
    const Type* type,
    const CallableId functionId,
    std::unique_ptr<Expression> receiver,
    const VariableId receiverVariable,
    NomadString methodName
):
    CallbackArgument(line, column, type, functionId)
{
    m_receiverBinding.emplace(ReceiverBinding{
        std::move(receiver),
        receiverVariable,
        std::move(methodName)
    });
}

CallableId CallbackArgument::getFunctionId() const {
    return m_functionId;
}

bool CallbackArgument::usesReceiver() const {
    return m_receiverBinding.has_value() && m_receiverBinding->receiver != nullptr &&
        m_receiverBinding->receiver->usesReceiver();
}

bool CallbackArgument::resolveReceiver(CompilerContext* context, ScriptCallableBase* function) {
    auto& binding = *m_receiverBinding;
    if (!binding.receiver->resolve(context, function)) {
        return false;
    }

    const auto* type = binding.receiver->getType();
    if (type == nullptr) {
        reportError(context, function, "Cannot determine bind receiver type");

        return false;
    }

    if (!type->isClass() && !type->isStruct()) {
        reportError(context, function, "bind requires a class or struct receiver");

        return false;
    }

    function->setVariableType(binding.variable, type);

    return true;
}

OverloadArgument CallbackArgument::getOverloadArgument(
    CompilerContext* context,
    ScriptCallableBase* function
) {
    if (!m_receiverBinding.has_value()) {
        return Argument::getOverloadArgument(context, function);
    }

    OverloadArgument argument;
    argument.type = getType();
    const auto& binding = *m_receiverBinding;
    if (binding.methodName.empty() || binding.methodBodyCreated) {
        const auto* callback = context->getRuntime()->getScriptFunction(m_functionId);
        argument.callbackParameterCount = callback->getParameterCount() - callback->getCaptureCount() -
            (callback->getCallbackReceiverType() != nullptr ? 1 : 0);
    } else {
        argument.pending = true;
    }

    return argument;
}

void CallbackArgument::createMethodBody(CompilerContext* context, const FunctionType& type) {
    auto& binding = *m_receiverBinding;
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
        "this." + binding.methodName,
        binding.methodName,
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
    binding.methodBodyCreated = true;
}

bool CallbackArgument::bindParameter(
    CompilerContext* context,
    ScriptCallableBase* function,
    const Type* type
) {
    const auto* expected = type != nullptr ? type->asCallback() : nullptr;
    if (expected == nullptr) {
        reportError(
            context,
            function,
            m_receiverBinding.has_value() ? "bind requires an expected callback signature" :
                "Inline callback does not match the selected parameter"
        );

        return false;
    }

    auto* callback = context->getRuntime()->getScriptFunction(m_functionId);
    callback->setCallbackSignaturePending(false);
    if (const auto* receiverType = expected->getReceiverType()) {
        if (m_receiverBinding.has_value() && m_receiverBinding->receiver != nullptr) {
            reportError(context, function, "bind creates a delegate closure, not a message callback");

            return false;
        }

        if (callback->getCallbackReceiverType() == nullptr) {
            if (callback->getParameterId("this") != NOMAD_INVALID_ID) {
                reportError(context, function, "Message callbacks supply 'this'; it cannot be an ordinary parameter");

                return false;
            }

            callback->setCallbackReceiverType(receiverType);
        } else if (callback->getCallbackReceiverType() != receiverType) {
            reportError(context, function, "Message callback has an incompatible receiver type");

            return false;
        }
    }

    if (m_receiverBinding.has_value()) {
        if (m_receiverBinding->receiver != nullptr && !resolveReceiver(context, function)) {
            return false;
        }

        auto& binding = *m_receiverBinding;
        if (!binding.methodName.empty()) {
            const auto* owner = binding.receiver != nullptr ? binding.receiver->getType()->asCompositeType() :
                expected->getReceiverType();
            if (owner == nullptr || owner->getMethod(binding.methodName) == nullptr) {
                reportError(context, function, "Unknown bind method '" + binding.methodName + "'");

                return false;
            }

            if (!binding.methodBodyCreated) {
                createMethodBody(context, *expected);
            }
        }

        if (binding.receiver != nullptr) {
            callback->createCapture(binding.variable, "this", binding.receiver->getType());
        }
    }

    if (expected->getInvocationParameterCount() != callback->getParameterCount() - callback->getCaptureCount()) {
        reportError(context, function, "Inline callback does not match the selected parameter");

        return false;
    }

    for (auto index = NomadIndex{0}; index < expected->getInvocationParameterCount(); ++index) {
        callback->addParameter(
            callback->getParameterName(toNomadId(index)),
            expected->getInvocationParameterType(index),
            ""
        );
    }

    NomadString error;
    if (!validateCallbackParameterOrder(
        std::span<const Parameter>{callback->getParameters()}.first(expected->getInvocationParameterCount()),
        error
    )) {
        reportError(context, function, error);

        return false;
    }

    setType(type);

    return true;
}

void CallbackArgument::onResolve(CompilerContext* context, ScriptCallableBase* function) {
    const auto* callbackType = getType() == nullptr ? nullptr : getType()->asCallback();
    if (
        (m_receiverBinding.has_value() || (callbackType != nullptr && callbackType->getReceiverType() != nullptr)) &&
        !bindParameter(context, function, getType())
    ) {
        return;
    }

    const auto* callbackFunction = context->getRuntime()->getScriptCallable(m_functionId);

    if (callbackType == nullptr || callbackFunction == nullptr) {
        return;
    }

    const auto* expectedReturnType = callbackType->getReturnType();
    const auto* actualReturnType = callbackFunction->getReturnType();

    // The return type is unknown until type inference has seen the callback's `return` statements.
    if (expectedReturnType == nullptr || actualReturnType == nullptr) {
        return;
    }

    if (!expectedReturnType->sameType(actualReturnType)) {
        reportError(
            context,
            function,
            "Callback return type mismatch. Expected " + getTypeDisplayName(expectedReturnType) + " but got " +
                getTypeDisplayName(actualReturnType)
        );
    }
}

void CallbackArgument::onCompile(Compiler* compiler, ScriptCallableBase* function) {
    if (m_receiverBinding.has_value() && m_receiverBinding->receiver != nullptr) {
        m_receiverBinding->receiver->compileIntoLocal(compiler, function, m_receiverBinding->variable);
    }

    const auto* constructor = compiler->getRuntime()->getCallbackConstructor(getType()->asCallback());
    compiler->addOpCode(OpCodes::op_push_this);
    compiler->addOpCode(OpCodes::op_id_push_v);
    compiler->addIndex(toNomadIndex(m_functionId.id));
    compiler->addOpCode(OpCodes::op_create_native_object);
    compiler->addId(constructor->getId().id);
    compiler->addOpCode(OpCodes::op_pop_1);
    compiler->addOpCode(OpCodes::op_pop_this);
    getType()->emitMoveResultToStack(*compiler);
    if (m_receiverBinding.has_value() && m_receiverBinding->receiver != nullptr) {
        m_receiverBinding->receiver->getType()->emitFreeFunctionVariable(
            *compiler,
            function->getVariableOffset(m_receiverBinding->variable)
        );
    }
}

InterpreterValue CallbackArgument::onEvaluate(InterpreterContext& context) const {
    if (m_receiverBinding.has_value()) {
        raiseException("Creating bound callbacks requires compiled source");
    }

    const auto* runtime = context.getRuntime();
    const auto* function = runtime->getScriptCallable(m_functionId);
    const auto* callbackType = getType() == nullptr ? nullptr : getType()->asCallback();

    if (function == nullptr) {
        throw AstException("Unknown callback function", getLine(), getColumn());
    }
    if (function->getFunctionStart() == NOMAD_INVALID_INDEX) {
        throw AstException(
            "Callback function '" + function->getQualifiedName() +
            "' is not compiled; interpreter callbacks must reference compiled named functions",
            getLine(),
            getColumn()
        );
    }
    const auto* expectedReturnType = callbackType == nullptr ? nullptr : callbackType->getReturnType();
    const auto* actualReturnType = function->getReturnType();
    if (callbackType == nullptr ||
        function->getParameterCount() != callbackType->getParameterCount() ||
        expectedReturnType == nullptr || actualReturnType == nullptr ||
        !expectedReturnType->sameType(actualReturnType)) {
        throw AstException("Callback function signature does not match its parameter", getLine(), getColumn());
    }

    for (NomadIndex index = 0; index < callbackType->getParameterCount(); ++index) {
        const auto* expectedType = callbackType->getParameterType(index);
        const auto* actualType = function->getParameterType(toNomadId(index));
        if (expectedType == nullptr || actualType == nullptr || !expectedType->sameType(actualType)) {
            throw AstException("Callback function signature does not match its parameter", getLine(), getColumn());
        }
    }

    const auto closure = context.getInterpreter().getVirtualMachine().createClosure(runtime, m_functionId);
    RuntimeValue value;
    value.setObjectValue(closure.get());

    return InterpreterValue(getType(), value);
}

///////////////////////////////////////////////////////////////////////////////
// FileNameArgument
///////////////////////////////////////////////////////////////////////////////
FileNameArgument::FileNameArgument(
    const NomadIndex line,
    const NomadIndex column,
    const Type* type,
    NomadString fileName
):
    Argument(line, column, type),
    m_fileName(std::move(fileName))
{
}

void FileNameArgument::onCompile(Compiler* compiler, ScriptCallableBase* /*function*/) {
    compiler->addLoadStringValue(m_fileName, ExpressionTarget::Stack);
}

InterpreterValue FileNameArgument::onEvaluate(InterpreterContext& /*context*/) const {
    RuntimeValue value;
    value.setStringValue(m_fileName);
    InterpreterValue result(getType(), value);
    value.freeObjectValue();

    return result;
}

///////////////////////////////////////////////////////////////////////////////
// FunctionNameArgument
///////////////////////////////////////////////////////////////////////////////
FunctionNameArgument::FunctionNameArgument(
    const NomadIndex line,
    const NomadIndex column,
    const Type* type,
    NomadString  functionName
):
    Argument(line, column, type),
    m_functionName(std::move(functionName))
{
}

void FunctionNameArgument::onCompile(Compiler* compiler, ScriptCallableBase* /*function*/) {
    compiler->addLoadStringValue(m_functionName, ExpressionTarget::Stack);
}

InterpreterValue FunctionNameArgument::onEvaluate(InterpreterContext& /*context*/) const {
    RuntimeValue value;
    value.setStringValue(m_functionName);
    InterpreterValue result(getType(), value);
    value.freeObjectValue();

    return result;
}

LineNumberArgument::LineNumberArgument(const NomadIndex line, const NomadIndex column, const Type* type):
    Argument(line, column, type)
{
}

void LineNumberArgument::onCompile(Compiler* compiler, ScriptCallableBase* /*function*/) {
    compiler->addLoadIntegerValue(static_cast<NomadInteger>(getLine()), ExpressionTarget::Stack);
}

InterpreterValue LineNumberArgument::onEvaluate(InterpreterContext& /*context*/) const {
    return InterpreterValue(getType(), RuntimeValue{static_cast<NomadInteger>(getLine())});
}

///////////////////////////////////////////////////////////////////////////////
// Factories
///////////////////////////////////////////////////////////////////////////////
std::unique_ptr<Argument> createExpressionArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type,
    std::unique_ptr<Expression> expression
) {
    return std::make_unique<ExpressionArgument>(
        line,
        column,
        type,
        std::move(expression)
    );
}

std::unique_ptr<Argument> createPredicateArgument(
    NomadIndex line,
    NomadIndex column,
    CallableId predicateFunctionId
) {
    return std::make_unique<PredicateArgument>(line, column, predicateFunctionId);
}

std::unique_ptr<Argument> createCallbackArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type,
    CallableId functionId
) {
    return std::make_unique<CallbackArgument>(line, column, type, functionId);
}

std::unique_ptr<Argument> createCallbackArgument(
    const NomadIndex line,
    const NomadIndex column,
    const Type* type,
    const CallableId functionId,
    std::unique_ptr<Expression> receiver,
    const VariableId receiverVariable,
    NomadString methodName
) {
    return std::make_unique<CallbackArgument>(
        line,
        column,
        type,
        functionId,
        std::move(receiver),
        receiverVariable,
        std::move(methodName)
    );
}

std::unique_ptr<Argument> createMethodCallbackArgument(
    CompilerContext* context,
    ScriptCallableBase* function,
    const FunctionType& type,
    const NomadIndex line,
    const NomadIndex column,
    NomadString methodName
) {
    if (context->getMode() != CompilerMode::Script) {
        context->addError(
            "Creating message method references requires compiled source",
            function != nullptr ? function->getPath() : context->getSourceName(),
            line,
            column
        );

        return nullptr;
    }

    auto* compiler = context->getCompiler();
    const auto id = compiler->createFunction(
        context,
        compiler->getScriptId(function->getId()),
        compiler->generateFunctionName("message", function, line)
    );
    if (id.isInvalid()) {
        return nullptr;
    }

    const auto parentId = context->isHubInitializer() && function->getParentId().isInvalid() ?
        compiler->ensureScriptInitializer(context, compiler->getScriptId(function->getId())) :
        function->getId();
    auto* callback = context->getRuntime()->getScriptFunction(id);
    callback->setParentId(parentId);
    callback->setCallbackReceiverType(type.getReceiverType());
    compiler->setFunctionBody(id, std::make_unique<FunctionNode>(line, column));

    return createCallbackArgument(
        line, column, &type, id, nullptr, VariableId::INVALID, std::move(methodName)
    );
}

std::unique_ptr<Argument> createFileNameArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type,
    NomadString fileName
) {
    return std::make_unique<FileNameArgument>(line, column, type,std::move(fileName));
}

std::unique_ptr<Argument> createFunctionNameArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type,
    NomadString functionName
) {
    return std::make_unique<FunctionNameArgument>(line, column, type, std::move(functionName));
}

std::unique_ptr<Argument> createLineNumberArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type
) {
    return std::make_unique<LineNumberArgument>(line, column, type);
}
} // namespace nomad
