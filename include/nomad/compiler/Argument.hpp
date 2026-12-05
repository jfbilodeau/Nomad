// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/SyntaxTree.hpp>

#include <nomad/script/Delegate.hpp>
#include <nomad/script/FunctionResolution.hpp>

namespace nomad {

struct DelegateDefinition;
class FunctionType;

///////////////////////////////////////////////////////////////////////////////
/// Argument
///////////////////////////////////////////////////////////////////////////////
class Argument : public AstNode {
public:
    Argument(NomadIndex line, NomadIndex column, const Type* type);
    ~Argument() override = default;

    [[nodiscard]]
    const Type* getType() const;

    // Overload resolution assigns the parameter type only once the overload has been selected.
    void setType(const Type* type);
    [[nodiscard]] virtual bool bindParameter(
        CompilerContext* context,
        ScriptCallableBase* function,
        const Type* type
    );
    // Supplies callback parameter types without choosing the argument's delegate type.
    [[nodiscard]] virtual bool bindCallbackParameters(
        CompilerContext* context,
        ScriptCallableBase* function,
        const FunctionType& type
    );
    [[nodiscard]] virtual OverloadArgument getOverloadArgument(
        CompilerContext* context,
        ScriptCallableBase* function
    );

    // Resolves the argument's own expression without checking it against the parameter type, and returns the type
    // that expression yields. Returns `nullptr` for arguments whose value does not depend on the parameter type, and
    // for expressions that failed to resolve. Overload resolution uses this to learn the argument types before the
    // parameter types are known.
    [[nodiscard]] virtual const Type* resolveOverloadType(CompilerContext* context, ScriptCallableBase* function);

    [[nodiscard]]
    virtual NomadIndex getStackValueCount() const { return 1; }

    [[nodiscard]] InterpreterValue evaluate(InterpreterContext& context) const;
    // Resolves the argument's expression (if any). Returns false if errors were reported.
    [[nodiscard]] NomadBoolean resolve(CompilerContext* context, ScriptCallableBase* function);
    void generateCode(Compiler* compiler, ScriptCallableBase* function);

protected:
    virtual void onResolve(CompilerContext* context, ScriptCallableBase* function);
    virtual void onCompile(Compiler* compiler, ScriptCallableBase* function) = 0;
    [[nodiscard]] virtual InterpreterValue onEvaluate(InterpreterContext& context) const;

private:
    const Type* m_type = nullptr;
};

// Argument factories
std::unique_ptr<Argument> createExpressionArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type,
    std::unique_ptr<Expression> expression
);
std::unique_ptr<Argument> createPredicateArgument(NomadIndex line, NomadIndex column, CallableId predicateFunctionId);
std::unique_ptr<Argument> createCallbackArgument(NomadIndex line, NomadIndex column, const Type* type, CallableId functionId);
std::unique_ptr<Argument> createDelegateCallbackArgument(
    NomadIndex line,
    NomadIndex column,
    const Type* type,
    DelegateId delegateId,
    std::unique_ptr<Argument> callback
);
std::unique_ptr<Argument> createDelegateDispatchArgument(NomadIndex line, NomadIndex column, const Type* type, const DelegateDefinition& delegateDefinition);
std::unique_ptr<Argument> createFileNameArgument(NomadIndex line, NomadIndex column, const Type* type, NomadString fileName);
std::unique_ptr<Argument> createFunctionNameArgument(NomadIndex line, NomadIndex column, const Type* type, NomadString functionName);
std::unique_ptr<Argument> createLineNumberArgument(NomadIndex line, NomadIndex column, const Type* type);
[[nodiscard]] CallableId resolveCallbackFunction(
    CompilerContext* context,
    ScriptCallableBase* function,
    const NomadString& name,
    const FunctionType* callbackType,
    NomadIndex line,
    NomadIndex column
);

} // namespace nomad
