// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/SyntaxTree.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/Callable.hpp>
#include <nomad/script/MemberVisibility.hpp>
#include <nomad/script/Variable.hpp>

namespace nomad {

class CompositeType;

enum class CompositeMemberKind {
    Variable = 1,
    Constructor,
    Method,
    Property
};

struct CompositeMemberSourceLine {
    NomadIndex line;
    std::vector<Token> tokens;
};

class CompositeMemberDeclaration final : public AstNode {
public:
    CompositeMemberDeclaration(
        NomadIndex line,
        NomadIndex column,
        CompositeMemberKind kind,
        NomadString name,
        std::vector<Parameter> parameters,
        std::vector<CompositeMemberSourceLine> sourceLines
    );

    [[nodiscard]] CompositeMemberKind getKind() const;
    [[nodiscard]] const NomadString& getName() const;
    [[nodiscard]] MemberVisibility getVisibility() const;
    void setVisibility(MemberVisibility visibility);
    [[nodiscard]] MemberVisibility getSetterVisibility() const;
    void setSetterVisibility(MemberVisibility visibility);
    [[nodiscard]] const std::vector<Parameter>& getParameters() const;
    [[nodiscard]] bool conflictsWith(const CompositeMemberDeclaration& other) const;
    // Field initializer tokens or callable body tokens, excluding the callable header and its closing end.
    [[nodiscard]] const std::vector<CompositeMemberSourceLine>& getSourceLines() const;
    [[nodiscard]] CallableId getCallableId() const;
    void setCallableId(CallableId id);
    [[nodiscard]] const Expression* getInitializer() const;
    [[nodiscard]] Expression* getInitializer();
    void setInitializer(std::unique_ptr<Expression> initializer);
    [[nodiscard]] MemberVariableId getMemberId() const;
    void setMemberId(MemberVariableId id);
    [[nodiscard]] NomadIndex getSetterLine() const;
    void setSetterLine(NomadIndex line);

private:
    CompositeMemberKind m_kind;
    NomadString m_name;
    MemberVisibility m_visibility = MemberVisibility::Public;
    MemberVisibility m_setterVisibility = MemberVisibility::Public;
    std::vector<Parameter> m_parameters;
    std::vector<CompositeMemberSourceLine> m_sourceLines;
    CallableId m_callableId{};
    MemberVariableId m_memberId;
    std::unique_ptr<Expression> m_initializer;
    NomadIndex m_setterLine = NOMAD_INVALID_INDEX;
};

std::unique_ptr<CompositeMemberDeclaration> parseCompositeMember(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    NomadStringView ownerDescription,
    bool resolveParameters
);

bool parseCompositeMemberBody(
    CompilerContext* context,
    const CompositeType* owner,
    const Tokenizer* source,
    CompositeMemberDeclaration& member,
    NomadStringView ownerDescription
);

} // namespace nomad
