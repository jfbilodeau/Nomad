// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/CompositeMemberDeclaration.hpp>
#include <nomad/compiler/SyntaxTree.hpp>

namespace nomad {

class CompositeType;
enum class ClassMode;
enum class PreParsePhase;

class CompositeDeclaration : public Statement {
public:
    [[nodiscard]] const CompositeType* getCompositeType() const;
    [[nodiscard]] const std::vector<std::unique_ptr<CompositeMemberDeclaration>>& getMembers() const;
    [[nodiscard]] NomadBoolean isDeclaration() const override;

protected:
    CompositeDeclaration(
        NomadIndex line,
        NomadIndex column,
        const CompositeType* type,
        std::vector<std::unique_ptr<CompositeMemberDeclaration>> members
    );

    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;

private:
    const CompositeType* m_type;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> m_members;
};

bool preParseCompositeStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    NomadStringView keyword,
    ClassMode mode,
    PreParsePhase phase
);

std::unique_ptr<Statement> parseCompositeStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    NomadStringView keyword
);

} // namespace nomad
