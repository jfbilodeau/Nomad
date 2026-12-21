// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Argument.hpp>

namespace nomad {

class BoundCallbackArgument final : public Argument {
public:
    BoundCallbackArgument(
        NomadIndex line,
        NomadIndex column,
        std::unique_ptr<Expression> receiver,
        VariableId receiverVariable,
        CallableId functionId,
        NomadString methodName = {}
    );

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

private:
    [[nodiscard]] bool resolveReceiver(CompilerContext* context, ScriptCallableBase* function);
    void createMethodBody(CompilerContext* context, const FunctionType& type);

    std::unique_ptr<Expression> m_receiver;
    VariableId m_receiverVariable;
    CallableId m_functionId;
    NomadString m_methodName;
    std::unique_ptr<Argument> m_callback;
};

} // namespace nomad
