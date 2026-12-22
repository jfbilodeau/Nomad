// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/compiler/SyntaxTree.hpp>

#include <nomad/script/Member.hpp>

#include <memory>

namespace nomad {

enum class PreParsePhase;

// Forward declaration
class Compiler;
class Expression;
class ScriptCallableBase;
class Statement;
class SyntaxTree;
class Tokenizer;

class DelegateStatementNode final : public Statement {
public:
    explicit DelegateStatementNode(NomadIndex line, NomadIndex column, const NomadString& delegateName, std::vector<NomadString> parameters);

protected:
    //Pre-parsed declaration only--nothing to compile

private:
    std::vector<NomadString> m_parameters;
};

bool preParseDelegateStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    PreParsePhase phase
);

bool preParseClassMessageStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    PreParsePhase phase,
    const NomadString& ownerName,
    MemberVisibility visibility
);

} // namespace nomad
