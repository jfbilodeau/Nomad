// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Compiler.hpp>

#include <nomad/compiler/Argument.hpp>
#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/CallNode.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/CompilerDiagnostic.hpp>
#include <nomad/compiler/FunctionTemplate.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <algorithm>
#include <limits>

namespace nomad {

///////////////////////////////////////////////////////////////////////////////
/// Argument
///////////////////////////////////////////////////////////////////////////////
Argument::Argument(const NomadIndex line, const NomadIndex column, const Type* type):
    AstNode(line, column),
    m_type(type)
{
}

const Type* Argument::getType() const {
    return m_type;
}

void Argument::setType(const Type* type) {
    m_type = type;
}

bool Argument::bindParameter(CompilerContext*, ScriptCallableBase*, const Type* type) {
    setType(type);

    return true;
}

OverloadArgument Argument::getOverloadArgument(CompilerContext*, ScriptCallableBase*) {
    OverloadArgument argument;
    if (getType() != nullptr && getType()->asCallback() != nullptr) {
        argument.type = getType();
    }

    return argument;
}

const Type* Argument::resolveOverloadType(CompilerContext* /*context*/, ScriptCallableBase* /*function*/) {
    // Most arguments are built by the parser with a fixed type and cannot tell overloads apart.
    return nullptr;
}

InterpreterValue Argument::evaluate(InterpreterContext& context) const {
    if (context.hasError()) {
        raiseException(context.getFirstError()->message);
    }
    auto value = onEvaluate(context);
    if (context.hasError()) {
        raiseException(context.getFirstError()->message);
    }
    return value;
}

InterpreterValue Argument::onEvaluate(InterpreterContext& /*context*/) const {
    throw AstException("Argument kind is not supported by the interpreter", getLine(), getColumn());
}

NomadBoolean Argument::resolve(CompilerContext* context, ScriptCallableBase* function) {
    const auto errorCount = context->getErrorCount();

    onResolve(context, function);

    return context->getErrorCount() == errorCount;
}

void Argument::onResolve(CompilerContext* /*context*/, ScriptCallableBase* /*function*/) {
    // Most arguments have nothing to resolve.
}

void Argument::generateCode(Compiler* compiler, ScriptCallableBase* function) {
    onCompile(compiler, function);
}

/////////////////////////////////////////////////////////////////////////////
/// ArgumentList
/////////////////////////////////////////////////////////////////////////////
ArgumentList::ArgumentList() = default;

bool ArgumentList::usesReceiver() const {
    return std::ranges::any_of(m_arguments, [](const auto& argument) {
        return argument->usesReceiver();
    });
}

bool CallStatementNode::usesReceiver() const {
    return m_arguments.usesReceiver();
}

void ArgumentList::addExpressionArgument(
    const NomadIndex line,
    const NomadIndex column,
    const Type* type,
    std::unique_ptr<Expression> expression)
{
    auto argument = createExpressionArgument(line, column, type, std::move(expression));

    add(std::move(argument));
}

void ArgumentList::addPredicateArgument(NomadIndex line, NomadIndex column, CallableId predicateFunctionId) {
    add(createPredicateArgument(line, column, predicateFunctionId));
}

void ArgumentList::addCallbackArgument(NomadIndex line, NomadIndex column, const Type* type, CallableId functionId) {
    add(createCallbackArgument(line, column, type, functionId));
}

void ArgumentList::addDelegateCallbackArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type,
    DelegateId delegateId,
    std::unique_ptr<Argument> callback
) {
    add(createDelegateCallbackArgument(line, column, type, delegateId, std::move(callback)));
}

void ArgumentList::addDelegateDispatchArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type,
    const DelegateDefinition& delegateDefinition
) {
    add(createDelegateDispatchArgument(line, column, type, delegateDefinition));
}

void ArgumentList::addFileNameArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type,
    NomadString fileName
) {
    add(createFileNameArgument(line, column, type, std::move(fileName)));
}

void ArgumentList::addLineNumberArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type
) {
    add(createLineNumberArgument(line, column, type));
}

void ArgumentList::add(std::unique_ptr<Argument>&& argument) {
    m_arguments.push_back(std::move(argument));
}

void ArgumentList::addAll(std::vector<std::unique_ptr<Argument>>&& arguments) {
    for (auto& argument : arguments) {
        add(std::move(argument));
    }
}

NomadBoolean ArgumentList::resolve(CompilerContext* context, ScriptCallableBase* function) const {
    NomadBoolean resolved = true;

    for (const auto& argument : m_arguments) {
        if (!argument->resolve(context, function)) {
            resolved = false;
        }
    }

    return resolved;
}

ResolveResult ArgumentList::resolveOverload(
    CompilerContext* context,
    ScriptCallableBase* function,
    std::vector<CallableId> candidates
) const {
    auto* runtime = context->getRuntime();
    std::vector<Argument*> sourceArguments;
    for (const auto& argument : m_arguments) {
        if (!isSourceParameter(runtime->getParameterShape(argument->getType()))) {
            sourceArguments.push_back(argument.get());
        }
    }

    std::vector<std::pair<CallableId, std::vector<Parameter>>> inferredParameters;
    if (std::ranges::any_of(candidates, [runtime](const auto id) {
        return runtime->getNativeFunctionTemplate(id) != nullptr;
    })) {
        std::vector<OverloadArgument> initialArguments;
        for (auto* argument : sourceArguments) {
            initialArguments.push_back(argument->getOverloadArgument(context, function));
        }

        for (const auto id : candidates) {
            if (const auto* declaration = runtime->getNativeFunctionTemplate(id)) {
                auto inference = inferNativeFunctionTemplate(*runtime, *declaration, initialArguments, true);
                if (inference.isResolved()) {
                    inferredParameters.emplace_back(id, std::move(inference.parameters));
                }
            }
        }
    }

    for (auto index = NomadIndex{0}; index < sourceArguments.size(); ++index) {
        const Type* expected = nullptr;
        auto first = true;
        auto agrees = true;
        for (const auto id : candidates) {
            const auto* callable = runtime->getCallable(id);
            if (callable == nullptr) {
                continue;
            }

            const auto inferred = std::ranges::find(inferredParameters, id, [](const auto& entry) { return entry.first; });
            const auto parameters = getSourceCallParameters(
                *runtime,
                inferred != inferredParameters.end() ? inferred->second : callable->getParameters()
            );
            if (parameters.size() != sourceArguments.size()) {
                continue;
            }

            const auto* type = parameters[index]->type;
            if (first) {
                expected = type;
                first = false;
            } else if (type != expected) {
                agrees = false;
            }
        }

        if (
            agrees &&
            expected != nullptr &&
            expected->asCallback() != nullptr &&
            !sourceArguments[index]->bindParameter(context, function, expected)
        ) {
            ResolveResult result;
            result.status = ResolveStatus::NoMatchingTypes;
            result.candidates = std::move(candidates);

            return result;
        }
    }

    std::vector<OverloadArgument> arguments;
    arguments.reserve(sourceArguments.size());
    for (auto* argument : sourceArguments) {
        arguments.push_back(argument->getOverloadArgument(context, function));
    }

    return resolveFunctionTemplates(*runtime, candidates, arguments, true);
}

bool ArgumentList::bindParameters(
    CompilerContext* context,
    ScriptCallableBase* function,
    const Callable& callable,
    const AstNode& callSite
) {
    if (m_arguments.size() != callable.getParameterCount()) {
        auto* runtime = context->getRuntime();
        const auto parameters = getSourceCallParameters(*runtime, callable.getParameters());
        const auto argumentCount = std::ranges::count_if(m_arguments, [runtime](const auto& argument) {
            return !isSourceParameter(runtime->getParameterShape(argument->getType()));
        });
        if (static_cast<NomadIndex>(argumentCount) != parameters.size() || function == nullptr) {
            context->addError(
                "Cannot bind source arguments for '" + callable.getQualifiedName() + "'",
                context->getSourceName(),
                callSite.getLine(),
                callSite.getColumn()
            );

            return false;
        }

        std::vector<std::unique_ptr<Argument>> explicitArguments;
        for (auto& argument : m_arguments) {
            if (!isSourceParameter(runtime->getParameterShape(argument->getType()))) {
                explicitArguments.push_back(std::move(argument));
            }
        }

        std::vector<std::unique_ptr<Argument>> boundArguments;
        boundArguments.reserve(callable.getParameterCount());
        auto argumentIndex = NomadIndex{0};
        for (const auto& parameter : callable.getParameters()) {
            if (isSourceParameter(runtime->getParameterShape(parameter.type))) {
                boundArguments.push_back(createSourceArgument(
                    callSite.getLine(),
                    callSite.getColumn(),
                    parameter.type,
                    *function
                ));
            } else {
                boundArguments.push_back(std::move(explicitArguments[argumentIndex++]));
            }
        }

        m_arguments = std::move(boundArguments);
    }

    for (auto index = NomadIndex{0}; index < m_arguments.size(); ++index) {
        if (!m_arguments[index]->bindParameter(context, function, callable.getParameters()[index].type)) {
            return false;
        }
    }

    return true;
}

void ArgumentList::compile(Compiler* compiler, ScriptCallableBase* function) const {
    if (m_receiverType != nullptr) {
        compiler->addPushIntermediate(m_receiverType);
    }

    // Push arguments right-to-left
    for (auto argument = m_arguments.rbegin(); argument != m_arguments.rend(); ++argument) {
        (*argument)->generateCode(compiler, function);
    }
}

std::vector<InterpreterValue> ArgumentList::evaluate(InterpreterContext& context) const {
    std::vector<InterpreterValue> evaluatedArguments;
    evaluatedArguments.reserve(m_arguments.size());
    for (auto argument = m_arguments.rbegin(); argument != m_arguments.rend(); ++argument) {
        evaluatedArguments.push_back((*argument)->evaluate(context));
    }
    std::reverse(evaluatedArguments.begin(), evaluatedArguments.end());
    return evaluatedArguments;
}

NomadIndex ArgumentList::getArgumentCount() const {
    NomadIndex total = 0;

    for (const auto& argument : m_arguments) {
        const auto count = argument->getStackValueCount();
        if (count > std::numeric_limits<NomadIndex>::max() - total) {
            throw NomadException("Argument storage size exceeds the maximum slot count");
        }

        total += count;
    }

    return total;
}

void ArgumentList::setReceiverType(const Type* receiverType) {
    m_receiverType = receiverType;
}

const Type* ArgumentList::getReceiverType() const {
    return m_receiverType;
}

NomadIndex ArgumentList::getStackCount() const {
    return getArgumentCount() + (m_receiverType != nullptr ? 1 : 0);
}

std::vector<std::unique_ptr<Argument>>& ArgumentList::getArguments() {
    return m_arguments;
}

const std::vector<std::unique_ptr<Argument>>& ArgumentList::getArguments() const {
    return m_arguments;
}

///////////////////////////////////////////////////////////////////////////////
// CallStatementNode
CallStatementNode::CallStatementNode(const NomadIndex line, const NomadIndex column):
    Statement(line, column)
{
}

void CallStatementNode::addArgument(std::unique_ptr<Argument> argument) {
    m_arguments.add(std::move(argument));
}

ArgumentList* CallStatementNode::getArguments() {
    return &m_arguments;
}

const ArgumentList* CallStatementNode::getArguments() const {
    return &m_arguments;
}

void CallStatementNode::onResolve(CompilerContext* context, ScriptCallableBase* function) {
    (void)m_arguments.resolve(context, function);
}

const Function* resolveFunctionCallArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    const NomadString& name,
    ArgumentList* arguments,
    const AstNode& callSite,
    NomadString& error
) {
    const auto* runtime = context->getRuntime();
    const auto registeredName = context->getCompiler()->resolveDeclarationName(name, function);
    const auto* first = runtime->getFunction(runtime->getFunctionId(registeredName));
    if (
        runtime->getFunctionOverloadCount(registeredName) <= 1 &&
        (first == nullptr || first->asNativeFunctionTemplate() == nullptr)
    ) {
        const auto* selected = first;
        if (selected == nullptr) {
            error = "Unknown function '" + name + "'";

            return nullptr;
        }

        const auto hasExpandedArguments = std::ranges::any_of(selected->getParameters(), [runtime](const auto& parameter) {
            const auto shape = runtime->getParameterShape(parameter.type);

            return shape == ParameterShape::EventDispatch || shape == ParameterShape::EventCallback;
        });
        if (!hasExpandedArguments && arguments->getArguments().size() != selected->getParameterCount()) {
            const auto errorCount = context->getErrorCount();
            const auto resolution = arguments->resolveOverload(context, function, {selected->getId()});
            if (context->getErrorCount() != errorCount) {
                error.clear();

                return nullptr;
            }

            if (resolution.isResolved()) {
                if (arguments->bindParameters(context, function, *selected, callSite)) {
                    return selected;
                }

                error = "Cannot bind arguments for '" + name + "'";

                return nullptr;
            }

            error = describeResolveFailure(name, resolution);

            return nullptr;
        }

        return selected;
    }
    std::vector<CallableId> candidates;
    runtime->getFunctionIds(registeredName, candidates);
    const auto selected = arguments->resolveOverload(context, function, std::move(candidates));

    if (!selected.isResolved()) {
        error = describeResolveFailure(name, selected);
        return nullptr;
    }
    const auto* selectedFunction = runtime->getFunction(selected.id);

    if (!arguments->bindParameters(context, function, *selectedFunction, callSite)) {
        error = "Cannot bind arguments for '" + name + "'";

        return nullptr;
    }

    return selectedFunction;
}

///////////////////////////////////////////////////////////////////////////////
// FunctionCallStatementNode
FunctionCallStatementNode::FunctionCallStatementNode(const NomadIndex line, const NomadIndex column, NomadString name):
    CallStatementNode(line, column),
    m_name(std::move(name)) {
}

void FunctionCallStatementNode::onResolve(CompilerContext* context, ScriptCallableBase* function) {
    NomadString error;
    m_function = resolveFunctionCallArguments(context, function, m_name, getArguments(), *this, error);
    if (m_function == nullptr) {
        if (!error.empty()) {
            reportError(context, function, error);
        }

        return;
    }

    const auto* script = m_function->asScriptFunction();
    if (context->getMode() != CompilerMode::Script && script != nullptr &&
        script->getFunctionStart() == NOMAD_INVALID_INDEX) {
        reportError(context, function, "Function '" + m_name + "' has not been compiled");
        return;
    }

    CallStatementNode::onResolve(context, function);
    if (context->getMode() == CompilerMode::Script && function != nullptr &&
        m_function->getReturnType() != nullptr && m_function->getReturnType()->isStruct() &&
        m_destination.isInvalid()) {
        m_destination = function->registerVariable(
            "$discard" + std::to_string(function->getVariableCount()), m_function->getReturnType());
    }
}

void FunctionCallStatementNode::onCompile(Compiler* compiler, ScriptCallableBase* function) {
    if (m_function == nullptr) {
        raiseException("Function call to '" + m_name + "' has not been resolved");
    }
    if (m_destination.isValid()) {
        compiler->addFunctionCallIntoLocal(m_function->getId(), function, getArguments(), m_destination);
        m_function->getReturnType()->emitFreeFunctionVariable(*compiler, function->getVariableOffset(m_destination));
        return;
    }
    if (const auto* native = m_function->asNativeFunction()) {
        compiler->addNativeFunctionCall(native->getId(), function, getArguments());
    } else if (const auto* script = m_function->asScriptFunction()) {
        compiler->addScriptFunctionCall(script->getId(), function, getArguments());
    } else {
        raiseException("Unsupported implementation of function '" + m_name + "'");
    }

    // The statement discards the function's return value.
    if (const auto* returnType = m_function->getReturnType()) {
        returnType->emitFreeResult(*compiler);
    }
}

InterpreterValue FunctionCallStatementNode::onEvaluate(InterpreterContext& context) const {
    if (m_function == nullptr) {
        raiseException("Function call to '" + m_name + "' has not been resolved");
    }
    const auto evaluatedArguments = getArguments()->evaluate(context);
    static_cast<void>(context.getInterpreter().runFunction(
        m_function->getId(),
        evaluatedArguments
    ));
    return InterpreterValue(context.getRuntime()->getVoidType(), RuntimeValue{});
}

} // namespace nomad
