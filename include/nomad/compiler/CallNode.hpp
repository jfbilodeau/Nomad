// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/SyntaxTree.hpp>

#include <nomad/script/Callable.hpp>
#include <nomad/script/Delegate.hpp>
#include <nomad/script/FunctionResolution.hpp>

namespace nomad {

class InterpreterValue;
struct DelegateDefinition;

///////////////////////////////////////////////////////////////////////////////
/// ArgumentList
///////////////////////////////////////////////////////////////////////////////
class ArgumentList {
public:
    explicit ArgumentList();

    void addExpressionArgument(NomadIndex line, NomadIndex column, const Type* type, std::unique_ptr<Expression> expression);
    void addPredicateArgument(NomadIndex line, NomadIndex column, CallableId predicateFunctionId);
    void addCallbackArgument(NomadIndex line, NomadIndex column, const Type* type, CallableId functionId);
    void addDelegateCallbackArgument(
        NomadIndex line,
        NomadIndex column,
        const Type* type,
        DelegateId delegateId,
        std::unique_ptr<Argument> callback
    );
    void addDelegateDispatchArgument(NomadIndex line, NomadIndex column, const Type* type, const DelegateDefinition& delegateDefinition);
    void addFileNameArgument(NomadIndex line, NomadIndex column, const Type* type, NomadString fileName);
    void addLineNumberArgument(NomadIndex line, NomadIndex column, const Type* type);

    void add(std::unique_ptr<Argument>&& argument);
    void addAll(std::vector<std::unique_ptr<Argument>>&& arguments);

    [[nodiscard]] NomadBoolean resolve(CompilerContext* context, ScriptCallableBase* function) const;
    [[nodiscard]] ResolveResult resolveOverload(
        CompilerContext* context,
        ScriptCallableBase* function,
        std::vector<CallableId> candidates
    ) const;
    [[nodiscard]] bool bindParameters(
        CompilerContext* context,
        ScriptCallableBase* function,
        const Callable& callable,
        const AstNode& callSite
    );
    [[nodiscard]] bool usesReceiver() const;
    void compile(Compiler* compiler, ScriptCallableBase* function) const;
    // Evaluates right-to-left, retaining values in logical parameter order.
    [[nodiscard]] std::vector<InterpreterValue> evaluate(InterpreterContext& context) const;

    // Number of stack slots used by explicit arguments; excludes an optional receiver.
    [[nodiscard]]
    NomadIndex getArgumentCount() const;

    // Optional `this` argument. The receiver value must be in the intermediate register when `compile` runs; it
    // is pushed before the other arguments and shares ownership with the intermediate register (it is popped,
    // never freed, with the arguments).
    void setReceiverType(const Type* receiverType);

    [[nodiscard]]
    const Type* getReceiverType() const;

    // Number of stack slots taken by the arguments, including `this`.
    [[nodiscard]]
    NomadIndex getStackCount() const;

    [[nodiscard]]
    std::vector<std::unique_ptr<Argument>>& getArguments();

    [[nodiscard]]
    const std::vector<std::unique_ptr<Argument>>& getArguments() const;

private:
    std::vector<std::unique_ptr<Argument>> m_arguments;
    const Type* m_receiverType = nullptr;
};

// Resolves a free-function call and assigns selected parameter types to overloaded arguments.
// Non-overloaded signatures retain specialized argument validation, including expanded delegate arguments.
[[nodiscard]] const Function* resolveFunctionCallArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    const NomadString& name,
    ArgumentList* arguments,
    const AstNode& callSite,
    NomadString& error
);


///////////////////////////////////////////////////////////////////////////////
/// CallStatementNode
///////////////////////////////////////////////////////////////////////////////
class CallStatementNode : public Statement {
public:
    CallStatementNode(NomadIndex line, NomadIndex column);

    void addArgument(std::unique_ptr<Argument> argument);

    [[nodiscard]] ArgumentList* getArguments();
    [[nodiscard]] const ArgumentList* getArguments() const;
    [[nodiscard]] bool usesReceiver() const override;

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;

private:
    ArgumentList m_arguments;
};

///////////////////////////////////////////////////////////////////////////////
/// FunctionCallStatementNode
///////////////////////////////////////////////////////////////////////////////
class FunctionCallStatementNode : public CallStatementNode {
public:
    FunctionCallStatementNode(NomadIndex line, NomadIndex column, NomadString name);

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override;

private:
    NomadString m_name;
    const Function* m_function = nullptr;
    VariableId m_destination = VariableId::INVALID;
};


} // namespace nomad
