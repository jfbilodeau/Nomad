// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/StructDeclaration.hpp>

#include <nomad/script/StructType.hpp>

#include <utility>

namespace nomad {

StructDeclaration::StructDeclaration(
    const NomadIndex line,
    const NomadIndex column,
    const StructType* type,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members
):
    CompositeDeclaration(line, column, type, std::move(members))
{
}

const StructType* StructDeclaration::getType() const {

    return getCompositeType()->asStructType();
}

bool preParseStructStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {

    return preParseCompositeStatement(context, function, tokens, "struct", ClassMode::Closed, phase);
}

std::unique_ptr<Statement> parseStructStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {

    return parseCompositeStatement(context, function, tokens, "struct");
}

} // namespace nomad
