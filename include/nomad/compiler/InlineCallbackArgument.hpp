// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Argument.hpp>

namespace nomad {

class InlineCallbackArgument final : public Argument {
public:
    InlineCallbackArgument(NomadIndex line, NomadIndex column, CallableId functionId);
    [[nodiscard]] OverloadArgument getOverloadArgument(
        CompilerContext* context,
        ScriptCallableBase* function
    ) override;
    [[nodiscard]] bool bindParameter(
        CompilerContext* context,
        ScriptCallableBase* function,
        const Type* type
    ) override;
    [[nodiscard]] bool bindCallbackParameters(
        CompilerContext* context,
        ScriptCallableBase* function,
        const FunctionType& type
    ) override;

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;

private:
    CallableId m_functionId;
    std::unique_ptr<Argument> m_bound;
};

} // namespace nomad
