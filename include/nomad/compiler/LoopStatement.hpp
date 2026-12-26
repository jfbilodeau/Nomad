// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/SyntaxTree.hpp>

namespace nomad {

class Tokenizer;

class LoopStatement : public Statement {
public:
    LoopStatement(NomadIndex line, NomadIndex column, bool postTest, bool until);
    [[nodiscard]] StatementList& getBody();
    void setCondition(std::unique_ptr<Expression> condition);
    void setUntil(bool until);
    void compileControl(Compiler* compiler, bool isBreak);
    void checkReachability(CompilerContext* context, const ScriptCallableBase* function) const override;
    [[nodiscard]] bool usesReceiver() const override;

protected:
    void patchControls(Compiler* compiler, NomadIndex continuation, NomadIndex end);
    void resetControls();
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;
    void onCompile(Compiler* compiler, ScriptCallableBase* function) override;
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override;

    StatementList m_body;

private:
    std::unique_ptr<Expression> m_condition;
    bool m_postTest;
    bool m_until;
    std::vector<NomadIndex> m_breaks;
    std::vector<NomadIndex> m_continues;
};

std::unique_ptr<Statement> parseWhileStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
);
std::unique_ptr<Statement> parseForStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
);
std::unique_ptr<Statement> parseUntilStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
);
std::unique_ptr<Statement> parseDoStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
);
std::unique_ptr<Statement> parseBreakStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
);
std::unique_ptr<Statement> parseContinueStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
);
std::unique_ptr<Statement> parseLoopControlStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
);

} // namespace nomad
