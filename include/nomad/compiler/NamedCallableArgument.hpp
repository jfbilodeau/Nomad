// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Argument.hpp>

namespace nomad {

class NamedCallableArgument final : public Argument {
public:
    NamedCallableArgument(
        NomadIndex line,
        NomadIndex column,
        NomadString name,
        std::unique_ptr<Argument> value
    );
    [[nodiscard]] OverloadArgument getOverloadArgument(
        CompilerContext* context,
        ScriptCallableBase* function
    ) override;
    [[nodiscard]] bool bindParameter(
        CompilerContext* context,
        ScriptCallableBase* function,
        const Type* type
    ) override;
    [[nodiscard]] NomadIndex getStackValueCount() const override;

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override;

private:
    NomadString m_name;
    std::unique_ptr<Argument> m_value;
    std::unique_ptr<Argument> m_bound;
};

} // namespace nomad
