// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Argument.hpp>
#include <nomad/compiler/CallNode.hpp>
#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/Operators.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <memory>
#include <variant>
#include <vector>

namespace nomad {

DeclareId(ExpressionSyntaxId);

struct NamedCallableSyntaxArgument {
    NomadString name;
    ExpressionSyntaxId value;
};

struct ExpressionSyntaxArgument;

struct DelegateCallbackSyntaxArgument {
    DelegateId delegateId;
    std::unique_ptr<ExpressionSyntaxArgument> callback;
};

struct ExpressionSyntaxArgument {
    NomadIndex line = 0;
    NomadIndex column = 0;
    const Type* type = nullptr;
    std::variant<
        ExpressionSyntaxId,
        NamedCallableSyntaxArgument,
        DelegateCallbackSyntaxArgument,
        std::unique_ptr<Argument>
    > value;
};

using ExpressionSyntaxArguments = std::vector<ExpressionSyntaxArgument>;

struct IntegerExpressionSyntax {
    NomadInteger value;
};

struct FloatExpressionSyntax {
    NomadFloat value;
};

struct StringExpressionSyntax {
    NomadString value;
};

struct FormatExpressionSyntax {
    std::unique_ptr<FormatStringLiteral> literal;
};

struct IdentifierExpressionSyntax {
    NomadString name;
};

struct ConstantExpressionSyntax {
    NomadString name;
};

struct GroupExpressionSyntax {
    ExpressionSyntaxId expression;
};

struct UnaryExpressionSyntax {
    UnaryOperator operation;
    ExpressionSyntaxId expression;
};

struct DynamicFormatExpressionSyntax {
    ExpressionSyntaxId expression;
};

struct BinaryExpressionSyntax {
    BinaryOperator operation;
    ExpressionSyntaxId left;
    ExpressionSyntaxId right;
};

struct FunctionCallExpressionSyntax {
    NomadString name;
    ExpressionSyntaxArguments arguments;
};

struct ConstructorExpressionSyntax {
    NomadString name;
    const Type* type;
    ExpressionSyntaxArguments arguments;
};

struct MemberExpressionSyntax {
    NomadString qualifiedName;
    NomadString memberName;
    std::variant<ExpressionSyntaxId, const Type*> receiver;
    ExpressionSyntaxArguments arguments;
    bool hasExplicitArguments = false;
};

struct IndexerExpressionSyntax {
    ExpressionSyntaxId receiver;
    std::vector<ExpressionSyntaxId> indexes;
};

using ExpressionSyntaxValue = std::variant<
    IntegerExpressionSyntax,
    FloatExpressionSyntax,
    StringExpressionSyntax,
    FormatExpressionSyntax,
    IdentifierExpressionSyntax,
    ConstantExpressionSyntax,
    GroupExpressionSyntax,
    UnaryExpressionSyntax,
    DynamicFormatExpressionSyntax,
    BinaryExpressionSyntax,
    FunctionCallExpressionSyntax,
    ConstructorExpressionSyntax,
    MemberExpressionSyntax,
    IndexerExpressionSyntax
>;

struct ExpressionSyntaxNode {
    TokenCursor begin;
    TokenCursor end;
    NomadIndex line;
    NomadIndex column;
    ExpressionSyntaxValue value;
};

class ExpressionSyntaxGraph {
public:
    // The tokenized source must outlive capture and lowering.
    explicit ExpressionSyntaxGraph(const Tokenizer& tokens);
    ExpressionSyntaxGraph(const ExpressionSyntaxGraph&) = delete;
    ExpressionSyntaxGraph& operator=(const ExpressionSyntaxGraph&) = delete;
    ~ExpressionSyntaxGraph();

    [[nodiscard]] ExpressionSyntaxId add(
        TokenCursor begin,
        TokenCursor end,
        NomadIndex line,
        NomadIndex column,
        ExpressionSyntaxValue value
    );
    [[nodiscard]] const ExpressionSyntaxNode& getNode(ExpressionSyntaxId id) const;
    [[nodiscard]] std::unique_ptr<Expression> lower(ExpressionSyntaxId id, const Expression* parent = nullptr);
    [[nodiscard]] ArgumentList lowerArguments(ExpressionSyntaxArguments arguments);
    [[nodiscard]] std::unique_ptr<Argument> lowerArgument(ExpressionSyntaxArgument argument);

private:
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        IntegerExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        FloatExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        StringExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        FormatExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        IdentifierExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        ConstantExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        GroupExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        UnaryExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        DynamicFormatExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        BinaryExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        FunctionCallExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        ConstructorExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        MemberExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Expression> lowerValue(
        IndexerExpressionSyntax& value,
        const ExpressionSyntaxNode& node,
        const Expression* parent
    );
    [[nodiscard]] std::unique_ptr<Argument> lowerArgumentValue(
        ExpressionSyntaxId value,
        const ExpressionSyntaxArgument& argument
    );
    [[nodiscard]] std::unique_ptr<Argument> lowerArgumentValue(
        NamedCallableSyntaxArgument& value,
        const ExpressionSyntaxArgument& argument
    );
    [[nodiscard]] std::unique_ptr<Argument> lowerArgumentValue(
        DelegateCallbackSyntaxArgument& value,
        const ExpressionSyntaxArgument& argument
    );
    [[nodiscard]] std::unique_ptr<Argument> lowerArgumentValue(
        std::unique_ptr<Argument>& value,
        const ExpressionSyntaxArgument& argument
    );

    const Tokenizer& m_tokens;
    std::vector<ExpressionSyntaxNode> m_nodes;
    std::vector<bool> m_lowered;
};

} // namespace nomad
