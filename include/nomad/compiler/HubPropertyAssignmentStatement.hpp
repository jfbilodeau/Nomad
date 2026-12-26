// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/CallNode.hpp>

namespace nomad {

class HubPropertyAssignmentStatement final : public Statement {
public:
    HubPropertyAssignmentStatement(
        NomadIndex line,
        NomadIndex column,
        const Property& property,
        const Runtime& runtime,
        std::unique_ptr<Expression> value
    );
    [[nodiscard]] bool usesReceiver() const override;

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override;

private:
    PropertyId m_propertyId;
    FunctionCallStatementNode m_call;
};

} // namespace nomad
