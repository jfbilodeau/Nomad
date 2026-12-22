// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/SyntaxTree.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/Member.hpp>
#include <nomad/script/NativeFunctionTemplate.hpp>

#include <optional>

namespace nomad {

class CompositeType;

enum class CompositeMemberKind {
    Variable = 1,
    Constructor,
    Method,
    Property,
    Indexer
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
        std::vector<CompositeMemberSourceLine> sourceLines,
        NomadString documentation = {}
    );

    [[nodiscard]] CompositeMemberKind getKind() const;
    [[nodiscard]] const NomadString& getName() const;
    [[nodiscard]] const NomadString& getDocumentation() const;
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
    [[nodiscard]] bool isShortcut() const;
    void setShortcut(bool shortcut, NomadIndex getterEndLine);
    [[nodiscard]] NomadIndex getGetterEndLine() const;
    [[nodiscard]] bool isNative() const;
    [[nodiscard]] const Type* getDeclaredType() const;
    void setDeclaredType(const Type* type) { m_declaredType = type; }
    void setNative(const Type* declaredType);
    [[nodiscard]] const NativeFunctionTemplateSignature* getFunctionTemplateSignature() const;
    void setFunctionTemplateSignature(NativeFunctionTemplateSignature signature);

private:
    CompositeMemberKind m_kind;
    NomadString m_name;
    NomadString m_documentation;
    MemberVisibility m_visibility = MemberVisibility::Public;
    MemberVisibility m_setterVisibility = MemberVisibility::Public;
    std::vector<Parameter> m_parameters;
    std::vector<CompositeMemberSourceLine> m_sourceLines;
    CallableId m_callableId{};
    MemberVariableId m_memberId;
    std::unique_ptr<Expression> m_initializer;
    NomadIndex m_setterLine = NOMAD_INVALID_INDEX;
    bool m_shortcut = false;
    NomadIndex m_getterEndLine = NOMAD_INVALID_INDEX;
    bool m_native = false;
    const Type* m_declaredType = nullptr;
    std::optional<NativeFunctionTemplateSignature> m_functionTemplateSignature;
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

std::unique_ptr<CompositeMemberDeclaration> parsePropertyMember(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    NomadStringView ownerDescription,
    MemberVisibility visibility,
    NomadIndex line,
    NomadIndex column
);

bool parsePropertyBodies(
    CompilerContext* context,
    ScriptCallableBase* getter,
    ScriptCallableBase* setter,
    const Tokenizer* source,
    CompositeMemberDeclaration& member
);

} // namespace nomad
