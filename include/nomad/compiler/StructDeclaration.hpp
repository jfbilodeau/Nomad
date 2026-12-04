// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/CompositeDeclaration.hpp>

namespace nomad {

enum class PreParsePhase;

class StructType;
class Tokenizer;

class StructDeclaration final : public CompositeDeclaration {
public:
    StructDeclaration(
        NomadIndex line,
        NomadIndex column,
        const StructType* type,
        std::vector<std::unique_ptr<CompositeMemberDeclaration>> members
    );
    [[nodiscard]] const StructType* getType() const;

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override;
};

bool preParseStructStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    PreParsePhase phase
);
std::unique_ptr<Statement> parseStructStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens);

} // namespace nomad
