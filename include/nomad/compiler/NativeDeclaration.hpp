// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Member.hpp>

#include <memory>

namespace nomad {

class CompilerContext;
class CompositeMemberDeclaration;
class CompositeType;
enum class PreParsePhase;
class ScriptCallableBase;
class Statement;
class Tokenizer;

[[nodiscard]] bool isNativeDeclaration(const Tokenizer* tokens);

[[nodiscard]] std::unique_ptr<CompositeMemberDeclaration> parseNativeMember(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    NomadStringView ownerDescription,
    MemberVisibility visibility,
    bool resolveParameters,
    NomadIndex line,
    NomadIndex column
);
bool registerNativeMember(
    CompilerContext* context,
    const CompositeType* owner,
    CompositeMemberDeclaration& member,
    const NomadString& name,
    const Tokenizer* source
);
bool preParseNativeStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    PreParsePhase phase
);
[[nodiscard]] std::unique_ptr<Statement> parseNativeStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
);

} // namespace nomad
