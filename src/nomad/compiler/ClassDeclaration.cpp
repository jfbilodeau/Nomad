// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/ClassDeclaration.hpp>

#include <nomad/script/ClassType.hpp>

#include <utility>

namespace nomad {

ClassDeclaration::ClassDeclaration(
    const NomadIndex line,
    const NomadIndex column,
    const ClassType* type,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members
):
    CompositeDeclaration(line, column, type, std::move(members))
{
}

const ClassType* ClassDeclaration::getType() const {

    return getCompositeType()->asClassType();
}

bool preParseOpenClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {

    return preParseCompositeStatement(context, function, tokens, "class", ClassMode::Opened, phase);
}

bool preParseClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {

    return preParseCompositeStatement(context, function, tokens, "class", ClassMode::Closed, phase);
}

std::unique_ptr<Statement> parseClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {

    return parseCompositeStatement(context, function, tokens, "class");
}

} // namespace nomad
