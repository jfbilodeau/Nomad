// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/CompositeDeclaration.hpp>

namespace nomad {

enum class PreParsePhase;

class ClassType;
class Tokenizer;

class ClassDeclaration final : public CompositeDeclaration {
public:
    ClassDeclaration(
        NomadIndex line,
        NomadIndex column,
        const ClassType* type,
        std::vector<std::unique_ptr<CompositeMemberDeclaration>> members
    );
    [[nodiscard]] const ClassType* getType() const;

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;
};

bool preParseClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    PreParsePhase phase
);
bool preParseOpenClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    PreParsePhase phase
);
bool preParseForeignClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    PreParsePhase phase
);
std::unique_ptr<Statement> parseClassStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens);
std::unique_ptr<Statement> parseForeignClassStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens);
} // namespace nomad
