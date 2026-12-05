// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/ExpressionSyntaxGraph.hpp>

#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/NamedCallableArgument.hpp>

namespace nomad {

ExpressionSyntaxGraph::ExpressionSyntaxGraph(const Tokenizer& tokens):
    m_tokens(tokens)
{}

ExpressionSyntaxGraph::~ExpressionSyntaxGraph() = default;

ExpressionSyntaxId ExpressionSyntaxGraph::add(
    const TokenCursor begin,
    const TokenCursor end,
    const NomadIndex line,
    const NomadIndex column,
    ExpressionSyntaxValue value
) {
    const auto id = ExpressionSyntaxId{toNomadId(m_nodes.size())};
    m_nodes.push_back({begin, end, line, column, std::move(value)});
    m_lowered.push_back(false);

    return id;
}

const ExpressionSyntaxNode& ExpressionSyntaxGraph::getNode(const ExpressionSyntaxId id) const {
    return m_nodes.at(toNomadIndex(id.id));
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lower(
    const ExpressionSyntaxId id,
    const Expression* parent
) {
    const auto index = toNomadIndex(id.id);
    auto& node = m_nodes.at(index);
    if (m_lowered.at(index)) {
        throw NomadBug("Expression syntax cannot be lowered into multiple AST owners");
    }

    m_lowered[index] = true;
    auto expression = std::visit(
        [&](auto& value) {
            return lowerValue(value, node, parent);
        },
        node.value
    );
    const auto end = m_tokens.getEndPosition(node.end);
    expression->setEndSpan(end.line, end.column);

    return expression;
}

ArgumentList ExpressionSyntaxGraph::lowerArguments(ExpressionSyntaxArguments arguments) {
    ArgumentList result;
    for (auto& argument : arguments) {
        result.add(lowerArgument(std::move(argument)));
    }

    return result;
}

std::unique_ptr<Argument> ExpressionSyntaxGraph::lowerArgument(ExpressionSyntaxArgument argument) {
    return std::visit(
        [&](auto& value) {
            return lowerArgumentValue(value, argument);
        },
        argument.value
    );
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    IntegerExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    return std::make_unique<IntegerLiteral>(parent, node.line, node.column, value.value);
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    FloatExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    return std::make_unique<FloatLiteral>(parent, node.line, node.column, value.value);
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    StringExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    return std::make_unique<StringLiteral>(parent, node.line, node.column, value.value);
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    FormatExpressionSyntax& value,
    const ExpressionSyntaxNode&,
    const Expression* parent
) {
    value.literal->m_parent = parent;

    return std::move(value.literal);
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    IdentifierExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    return std::make_unique<IdentifierExpression>(parent, node.line, node.column, value.name);
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    ConstantExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    return std::make_unique<ConstantValueExpression>(parent, node.line, node.column, value.name);
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    GroupExpressionSyntax& value,
    const ExpressionSyntaxNode&,
    const Expression*
) {
    return lower(value.expression);
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    UnaryExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    return std::make_unique<UnaryExpression>(
        parent,
        node.line,
        node.column,
        value.operation,
        lower(value.expression, parent)
    );
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    DynamicFormatExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    return std::make_unique<DynamicFormatExpression>(
        parent,
        node.line,
        node.column,
        lower(value.expression, parent)
    );
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    BinaryExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    auto left = lower(value.left, parent);
    auto right = lower(value.right, parent);

    return std::make_unique<BinaryExpression>(
        parent,
        node.line,
        node.column,
        value.operation,
        std::move(left),
        std::move(right)
    );
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    FunctionCallExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    auto expression = std::make_unique<FunctionCallExpression>(
        parent,
        node.line,
        node.column,
        std::move(value.name)
    );
    *expression->getArguments() = lowerArguments(std::move(value.arguments));

    return expression;
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    ConstructorExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    return std::make_unique<ConstructorExpression>(
        parent,
        node.line,
        node.column,
        std::move(value.name),
        value.type,
        lowerArguments(std::move(value.arguments))
    );
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    MemberExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    if (const auto* receiver = std::get_if<ExpressionSyntaxId>(&value.receiver)) {
        auto expression = lower(*receiver, parent);

        return std::make_unique<NativeMemberExpression>(
            parent,
            node.line,
            node.column,
            std::move(value.qualifiedName),
            std::move(value.memberName),
            std::move(expression),
            lowerArguments(std::move(value.arguments)),
            value.hasExplicitArguments
        );
    }

    return std::make_unique<NativeMemberExpression>(
        parent,
        node.line,
        node.column,
        std::move(value.qualifiedName),
        std::move(value.memberName),
        std::get<const Type*>(value.receiver),
        lowerArguments(std::move(value.arguments)),
        value.hasExplicitArguments
    );
}

std::unique_ptr<Expression> ExpressionSyntaxGraph::lowerValue(
    IndexerExpressionSyntax& value,
    const ExpressionSyntaxNode& node,
    const Expression* parent
) {
    auto receiver = lower(value.receiver, parent);
    std::vector<std::unique_ptr<Expression>> indexes;
    for (const auto index : value.indexes) {
        indexes.push_back(lower(index));
    }

    return std::make_unique<IndexerExpression>(
        parent,
        node.line,
        node.column,
        std::move(receiver),
        std::move(indexes)
    );
}

std::unique_ptr<Argument> ExpressionSyntaxGraph::lowerArgumentValue(
    const ExpressionSyntaxId value,
    const ExpressionSyntaxArgument& argument
) {
    return createExpressionArgument(argument.line, argument.column, argument.type, lower(value));
}

std::unique_ptr<Argument> ExpressionSyntaxGraph::lowerArgumentValue(
    NamedCallableSyntaxArgument& value,
    const ExpressionSyntaxArgument& argument
) {
    auto expression = value.value.isValid()
        ? createExpressionArgument(argument.line, argument.column, nullptr, lower(value.value))
        : nullptr;

    return std::make_unique<NamedCallableArgument>(
        argument.line,
        argument.column,
        std::move(value.name),
        std::move(expression)
    );
}

std::unique_ptr<Argument> ExpressionSyntaxGraph::lowerArgumentValue(
    DelegateCallbackSyntaxArgument& value,
    const ExpressionSyntaxArgument& argument
) {
    return createDelegateCallbackArgument(
        argument.line,
        argument.column,
        argument.type,
        value.delegateId,
        lowerArgument(std::move(*value.callback))
    );
}

std::unique_ptr<Argument> ExpressionSyntaxGraph::lowerArgumentValue(
    std::unique_ptr<Argument>& value,
    const ExpressionSyntaxArgument&
) {
    return std::move(value);
}

} // namespace nomad
