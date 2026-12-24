// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Parser.hpp>

#include <nomad/compiler/Argument.hpp>
#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/FormatStringCompiler.hpp>
#include <nomad/compiler/HubPropertyAssignmentStatement.hpp>
#include <nomad/compiler/InlineCallbackArgument.hpp>
#include <nomad/compiler/NamedCallableArgument.hpp>
#include <nomad/compiler/NativeDeclaration.hpp>
#include <nomad/compiler/StatementParsers.hpp>
#include <nomad/compiler/SyntaxTree.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/compiler/statements/ReturnStatement.hpp>

#include <nomad/script/FunctionResolution.hpp>

#include <nomad/system/Path.hpp>
#include <nomad/system/String.hpp>

#include <algorithm>
#include <optional>
#include <ranges>

namespace nomad {

namespace parser {

namespace {

bool parseTypePatternName(
    CompilerContext* context,
    Tokenizer* tokens,
    NomadIndex depth,
    TypePattern& pattern,
    std::vector<NomadString>* typeParameters,
    bool introduceParameters,
    NomadString name = {}
);

bool resolveTypePatternFamily(CompilerContext* context, Tokenizer* tokens, TypePattern& pattern) {
    const auto& name = std::get<NomadString>(pattern.type);
    std::vector<const Type*> arguments;
    auto concrete = true;
    for (const auto& argumentPattern : pattern.arguments) {
        const auto* argument = argumentPattern.getConcreteType();
        if (argument != nullptr && (argument->isVoid() || argument->isInternal() || argument->isStruct())) {
            context->addError("Invalid type argument '" + argument->getTypeName() + "' for '" + name + "'", tokens);

            return false;
        }

        concrete = concrete && argument != nullptr;
        arguments.push_back(argument);
    }

    if (!concrete) {
        return true;
    }

    const auto* type = context->getRuntime()->getTypeManager().getParameterizedType(name, arguments);
    if (type == nullptr) {
        context->addError("Cannot resolve parameterized type '" + name + "'", tokens);

        return false;
    }

    pattern.type = type;
    pattern.arguments.clear();

    return true;
}

bool parseTypePatternBase(
    CompilerContext* context,
    Tokenizer* tokens,
    const NomadIndex depth,
    TypePattern& pattern,
    std::vector<NomadString>* typeParameters,
    const bool introduceParameters,
    NomadString name = {}
) {
    if (depth >= 64) {
        context->addError("Type nesting exceeds the maximum depth of 64", tokens);

        return false;
    }

    if (name.empty() && !tokens->nextIdentifier(name)) {
        return false;
    }

    auto* runtime = context->getRuntime();
    const auto argumentCount = runtime->getTypeManager().getParameterizedTypeArgumentCount(name);
    if (tokens->is("<")) {
        tokens->next();
        if (!argumentCount) {
            context->addError("Unknown parameterized type '" + name + "'", tokens);

            return false;
        }

        pattern.type = name;
        while (!tokens->is(">")) {
            if (tokens->endOfLine()) {
                context->addError("Expected '>' to close type arguments for '" + name + "'", tokens);

                return false;
            }

            TypePattern argumentPattern;
            if (!parseTypePatternName(
                context, tokens, depth + 1, argumentPattern, typeParameters, introduceParameters
            )) {
                return false;
            }

            pattern.arguments.push_back(std::move(argumentPattern));
        }

        tokens->next();
        if (pattern.arguments.size() != *argumentCount) {
            context->addError(
                "Parameterized type '" + name + "' expects " + std::to_string(*argumentCount) +
                " type arguments, got " + std::to_string(pattern.arguments.size()), tokens
            );

            return false;
        }

        return resolveTypePatternFamily(context, tokens, pattern);
    }

    if (argumentCount && runtime->getTypeByName(name) == nullptr) {
        context->addError("Type arguments required for parameterized type '" + name + "'", tokens);

        return false;
    }

    const auto sourceName = context->getSourceName().empty() ? tokens->getSourceName() : context->getSourceName();
    const auto registeredName = runtime->resolveDeclarationName(name, sourceName);
    const auto* type = runtime->getTypeByName(registeredName);
    if (type == nullptr) {
        if (
            typeParameters != nullptr &&
            name.find('.') == NomadString::npos &&
            runtime->getKeywordId(name).isInvalid()
        ) {
            const auto parameter = std::ranges::find(*typeParameters, name);
            if (parameter != typeParameters->end()) {
                pattern.type = TypeParameterIndex{static_cast<NomadIndex>(parameter - typeParameters->begin())};

                return true;
            }

            if (introduceParameters) {
                pattern.type = TypeParameterIndex{typeParameters->size()};
                typeParameters->push_back(std::move(name));

                return true;
            }
        }

        context->addError("Unknown type '" + name + "' for parameter", tokens);

        return false;
    } else if (type->isInternal()) {
        context->addError("Internal type '" + name + "' cannot be used for parameter", tokens);

        return false;
    } else if (const auto* inaccessible = runtime->getInaccessibleType(
        type, sourceName, context->getTypeScope()
    )) {
        context->addError("Cannot access private type '" + runtime->getDeclarationName(inaccessible->getTypeName()) + "'", tokens);

        return false;
    }

    pattern.type = type;

    return true;
}

bool parseTypePatternName(
    CompilerContext* context,
    Tokenizer* tokens,
    const NomadIndex depth,
    TypePattern& pattern,
    std::vector<NomadString>* typeParameters,
    const bool introduceParameters,
    NomadString name
) {
    if (!parseTypePatternBase(
        context,
        tokens,
        depth,
        pattern,
        typeParameters,
        introduceParameters,
        std::move(name)
    )) {
        return false;
    }

    auto suffixDepth = depth;
    while (tokens->is("[")) {
        if (++suffixDepth >= 64) {
            context->addError("Type nesting exceeds the maximum depth of 64", tokens);

            return false;
        }

        tokens->next();
        auto rank = NomadIndex{0};
        while (tokens->is("*")) {
            ++rank;
            tokens->next();
        }

        if (!tokens->is("]") || rank > 3) {
            context->addError("Array annotations require '[]' or one to three '*' dimension markers", tokens);

            return false;
        }

        tokens->next();
        TypePattern array{NomadString{"Array"} + std::to_string(rank == 0 ? 1 : rank), {}};
        array.arguments.push_back(std::move(pattern));
        pattern = std::move(array);
        if (!resolveTypePatternFamily(context, tokens, pattern)) {
            return false;
        }
    }

    return true;
}

const Type* parseTypeName(
    CompilerContext* context,
    Tokenizer* tokens,
    const NomadIndex depth,
    NomadString name = {}
) {
    TypePattern pattern;
    if (!parseTypePatternName(context, tokens, depth, pattern, nullptr, false, std::move(name))) {
        return nullptr;
    }

    return pattern.getConcreteType();
}

} // namespace

const Type* parseType(CompilerContext* context, Tokenizer* tokens) {
    return parseTypeName(context, tokens, 0);
}

const Type* parseTypeBase(CompilerContext* context, Tokenizer* tokens, NomadString name) {
    TypePattern pattern;
    if (!parseTypePatternBase(
        context,
        tokens,
        0,
        pattern,
        nullptr,
        false,
        std::move(name)
    )) {
        return nullptr;
    }

    return pattern.getConcreteType();
}

bool parseTypePattern(
    CompilerContext* context,
    Tokenizer* tokens,
    TypePattern& pattern,
    std::vector<NomadString>& typeParameters,
    const bool introduceParameters
) {
    return parseTypePatternName(context, tokens, 0, pattern, &typeParameters, introduceParameters);
}

bool parseParameters(
    CompilerContext* context,
    Tokenizer* tokens,
    std::vector<Parameter>& parameters,
    const NomadString& endToken
) {
    while (!tokens->endOfLine() && (endToken.empty() || !tokens->is(endToken))) {
        NomadString name;
        if (!tokens->nextIdentifier(name) || !tokens->expect(":")) {
            return false;
        }
        if (context->getRuntime()->getKeywordId(name).isValid()) {
            context->addError("Parameter name '" + name + "' is a reserved keyword", tokens);
            return false;
        }
        if (std::ranges::any_of(parameters, [&name](const auto& parameter) { return parameter.name == name; })) {
            context->addError("Parameter '" + name + "' is already defined", tokens);
            return false;
        }
        const auto* type = parseType(context, tokens);
        if (type == nullptr) {
            return false;
        }

        parameters.push_back(defParameter(name, type, ""));
    }

    NomadString error;
    if (!validateCallbackParameterOrder(parameters, error)) {
        context->addError(error, tokens);

        return false;
    }

    return true;
}

NomadIndex countBlockOpenings(const Compiler* compiler, const Tokenizer* tokens) {
    auto count = NomadIndex{0};
    for (auto index = NomadIndex{0}; index < tokens->getTokenCount(); ++index) {
        if (tokens->getTokenTypeAt(index) == TokenType::Identifier &&
            compiler->statementOpensBlock(tokens, index)) {
            ++count;
        }
    }
    return count;
}

using ParseExpressionFunction = std::unique_ptr<Expression> (*)(
    CompilerContext*, 
    ScriptCallableBase*, 
    Tokenizer*,
    const Expression*
);

namespace {

struct MemberNameParts {
    NomadString receiver;
    NomadString member;
};

struct ParameterSyntax {
    Parameter parameter;
    bool contextualCallback = false;
    bool valueAlternative = false;
    bool callbackMayEndCall = false;
    bool genericValue = false;
};

bool isArgumentStart(const Tokenizer* tokens);

bool parseArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<ParameterSyntax>& syntax,
    ArgumentList* arguments,
    bool allowOmittedArguments
);

std::unique_ptr<Expression> parseLogicalAndExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseLogicalOrExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseRelationalExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseBitwiseAndExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseBitwiseXorExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseBitwiseOrExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseTermExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseProductExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseUnaryOperatorExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parsePostfixExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseConstructorExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parsePrimaryExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*
);
std::unique_ptr<Expression> parseFunctionCallExpression(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    const Expression*,
    const NomadString&
);

std::unique_ptr<Expression> finishExpression(
    std::unique_ptr<Expression> expression,
    const Tokenizer& tokens,
    const TokenCursor end
) {
    const auto position = tokens.getEndPosition(end);
    expression->setEndSpan(position.line, position.column);

    return expression;
}

std::optional<MemberNameParts> splitMemberName(const NomadString& name) {
    const auto separator = name.rfind('.');
    if (separator == NomadString::npos || separator == 0 || separator + 1 >= name.size()) {
        return std::nullopt;
    }

    auto member = name.substr(separator + 1);
    return MemberNameParts{name.substr(0, separator), std::move(member)};
}

std::unique_ptr<Expression> createQualifiedReceiverExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent,
    const NomadString& name,
    NomadIndex line,
    NomadIndex column,
    TokenCursor end
);

bool parseNativeMemberArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadString& memberName,
    const Type* receiverType,
    ArgumentList& arguments
) {
    auto* runtime = context->getRuntime();
    std::vector<const Callable*> candidates;
    for (auto index = NomadIndex{0}; index < runtime->getCallableCount(); ++index) {
        const auto* method = runtime->getMethod(CallableId{toNomadId(index)});
        if (method != nullptr && method->getShortName() == memberName &&
            (receiverType == nullptr || method->getClassType() == receiverType)) {
            candidates.push_back(method);
        }
    }
    if (!candidates.empty()) {
        return parseCallableArguments(context, function, tokens, candidates, &arguments, true);
    }
    const auto signature = context->getRuntime()->getMemberSignature(memberName);
    if (!signature) {
        return true;
    }

    if (signature->type == MemberType::Property) {
        return true;
    }

    if (tokens->endOfLine() && std::ranges::any_of(signature->parameters, [](const auto& parameter) {
        return parameter.type == nullptr || !parameter.type->isInternal();
    })) {
        // The receiver may resolve to a stored field rather than this native method.
        return true;
    }
    return parseCallableArguments(context, function, tokens, signature->parameters, &arguments);
}

std::unique_ptr<Expression> createNativeMemberExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent,
    NomadString qualifiedName,
    NomadString memberName,
    std::unique_ptr<Expression> receiver,
    const bool parseArguments,
    const NomadIndex line,
    const NomadIndex column,
    TokenCursor end
) {
    ArgumentList arguments;

    auto storedField = false;
    const Type* receiverType = nullptr;
    if (const auto* identifier = receiver->asIdentifierExpression()) {
        IdentifierDefinition definition;
        context->getCompiler()->getIdentifierDefinition(identifier->getIdentifier(), function, definition);
        receiverType = definition.valueType;
        if (const auto* composite = receiverType != nullptr ? receiverType->asCompositeType() : nullptr) {
            const auto nativeMember = context->getRuntime()->getNativeMemberId(receiverType, memberName);
            storedField = !nativeMember && composite->getMethod(memberName) == nullptr;
        }
    }
    auto hasExplicitArguments = false;
    if (parseArguments && !storedField) {
        const auto argumentLine = tokens->getLineIndex();
        const auto argumentColumn = tokens->getColumnIndex();
        if (!parseNativeMemberArguments(context, function, tokens, memberName, receiverType, arguments)) {
            return nullptr;
        }
        hasExplicitArguments = tokens->getLineIndex() != argumentLine || tokens->getColumnIndex() != argumentColumn;
        end = tokens->getCursor();
    }

    return finishExpression(
        std::make_unique<NativeMemberExpression>(
            parent,
            line,
            column,
            std::move(qualifiedName),
            std::move(memberName),
            std::move(receiver),
            std::move(arguments),
            hasExplicitArguments
        ),
        *tokens,
        end
    );
}

std::unique_ptr<Expression> createQualifiedReceiverExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent,
    const NomadString& name,
    const NomadIndex line,
    const NomadIndex column,
    const TokenCursor end
) {
    const auto hasLexicalReceiver = context->getCompiler()->getDeclaringType(function) != nullptr ||
        context->getCompiler()->getReceiverType(function) != nullptr;
    if (hasLexicalReceiver && name == "this") {

        return finishExpression(
            std::make_unique<IdentifierExpression>(parent, line, column, name),
            *tokens,
            end
        );
    }

    if (context->getCompiler()->getIdentifierType(name, function) == IdentifierType::Parameter) {
        return finishExpression(
            std::make_unique<IdentifierExpression>(parent, line, column, name),
            *tokens,
            end
        );
    }

    if (!hasLexicalReceiver || !name.starts_with("this.")) {
        const auto registeredName = context->getCompiler()->resolveDeclarationName(name, function);
        const auto functionId = context->getRuntime()->getFunctionId(registeredName);
        if (functionId.isValid()) {
            if (!context->getRuntime()->resolveFunction(registeredName, {}).isResolved()) {
                context->addError("Function receiver '" + name + "' requires arguments");

                return nullptr;
            }

            return finishExpression(
                std::make_unique<FunctionCallExpression>(parent, line, column, name),
                *tokens,
                end
            );
        }

        if (context->getRuntime()->getConstantId(registeredName).isValid()) {

            return finishExpression(
                std::make_unique<ConstantValueExpression>(parent, line, column, name),
                *tokens,
                end
            );
        }

        for (auto* scope = function; scope != nullptr;
            scope = context->getRuntime()->getScriptCallable(scope->getParentId())) {
            if (context->getCompiler()->getIdentifierType(name, scope) != IdentifierType::Unknown) {

                return finishExpression(
                    std::make_unique<IdentifierExpression>(parent, line, column, name),
                    *tokens,
                    end
                );
            }
        }

        if (context->getCompiler()->getIdentifierType(name, nullptr) != IdentifierType::Unknown) {

            return finishExpression(
                std::make_unique<IdentifierExpression>(parent, line, column, name),
                *tokens,
                end
            );
        }
    }

    const auto parts = splitMemberName(name);
    if (!parts) {
        return finishExpression(
            std::make_unique<IdentifierExpression>(parent, line, column, name),
            *tokens,
            end
        );
    }

    if (const auto* type = context->getCompiler()->getTypeQualifier(parts->receiver, function)) {
        return finishExpression(
            std::make_unique<NativeMemberExpression>(
                parent,
                line,
                column,
                name,
                parts->member,
                type,
                ArgumentList{},
                false
            ),
            *tokens,
            end
        );
    }

    auto receiver = createQualifiedReceiverExpression(
        context,
        function,
        tokens,
        parent,
        parts->receiver,
        line,
        column,
        end
    );
    if (receiver == nullptr) {
        return nullptr;
    }

    return createNativeMemberExpression(
        context,
        function,
        tokens,
        parent,
        name,
        parts->member,
        std::move(receiver),
        false,
        line,
        column,
        end
    );
}

bool isPotentialMemberExpression(CompilerContext* context, ScriptCallableBase* function, const Tokenizer* tokens) {
    if (tokens->endOfLine()) {
        return false;
    }

    const auto& first = tokens->currentToken();
    if (
        context->getCompiler()->isStatement(first.textValue) &&
        (first.textValue != "foreign" || isNativeDeclaration(tokens))
    ) {
        return false;
    }
    if (first.type == TokenType::Identifier) {
        const auto kind = context->getCompiler()->getIdentifierType(first.textValue, function);
        if (kind == IdentifierType::NativeFunction || kind == IdentifierType::ScriptFunction) {
            return false;
        }
    }

    for (NomadIndex index = 0; index < tokens->getTokenCount(); ++index) {
        if (tokens->getTokenTypeAt(index) == TokenType::Operator && tokens->getTokenAt(index) == "[") {
            return true;
        }
    }

    if (first.type == TokenType::Identifier) {
        const auto name = first.textValue;
        if (context->getCompiler()->getIdentifierType(name, function) != IdentifierType::Unknown) {
            return false;
        }

        return splitMemberName(name).has_value();
    }

    for (NomadIndex index = 0; index < tokens->getTokenCount(); ++index) {
        if (tokens->getTokenAt(index) == ".") {
            return true;
        }
    }

    return false;
}

} // namespace

std::unique_ptr<Expression> parseStatementExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadIndex statementLine
) {
    if (!tokens->isReportingTo(context)) {
        context->getCompiler()->reportInternalError("Parser and tokenizer must share the same compiler context");
    }

    auto expression = parseExpression(context, function, tokens);
    if (expression == nullptr || !expectEndOfLine(context, function, tokens, statementLine)) {

        return nullptr;
    }

    if (auto* member = expression->asNativeExpression()) {
        member->setAllowVoid(true);
    } else if (auto* call = dynamic_cast<FunctionCallExpression*>(expression.get())) {
        call->setAllowVoid(true);
    }

    return expression;
}

bool hasAssignmentOperator(const Tokenizer* tokens) {
    for (NomadIndex index = 0; index < tokens->getTokenCount(); ++index) {
        if (tokens->getTokenTypeAt(index) == TokenType::Operator && tokens->getTokenAt(index) == "=") {
            return true;
        }
    }
    return false;
}

bool isPropertySetterHeader(const Tokenizer* tokens) {
    return (tokens->is("set") && (tokens->getTokenCount() == 1 || tokens->getTokenAt(1) != "=")) || (
        tokens->is("private") &&
        tokens->getTokenCount() > 1 &&
        tokens->getTokenAt(1) == "set"
    );
}

bool isNativeMemberCandidate(const Compiler* compiler, const ScriptCallableBase* function, const NomadString& name) {
    if (!splitMemberName(name)) {
        return false;
    }

    // A lexical receiver shadows runtime "this." contexts, including in closures.
    if (
        (compiler->getDeclaringType(function) != nullptr || compiler->getReceiverType(function) != nullptr) &&
        name.starts_with("this.")
    ) {
        return true;
    }

    // Exact qualified identifiers take precedence, including those captured from an enclosing scope.
    for (auto* scope = function; scope != nullptr;) {
        if (compiler->getIdentifierType(name, scope) != IdentifierType::Unknown) {
            return false;
        }
        scope = compiler->getRuntime()->getScriptCallable(scope->getParentId());
    }
    return compiler->getIdentifierType(name, nullptr) == IdentifierType::Unknown;
}

namespace {

std::unique_ptr<Expression> parseBinaryOperatorExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent,
    const std::vector<BinaryOperator>& operators,
    const ParseExpressionFunction nextParse
) {
    auto expression = nextParse(context, function, tokens, parent);

    if (expression == nullptr) {
        return nullptr;
    }

    while (true) {
        if (!tokens->is(TokenType::Operator)) {
            return expression;
        }

        auto& operatorToken = tokens->currentToken();

        BinaryOperator op = getBinaryOperator(operatorToken.textValue);

        auto opIterator = std::ranges::find(operators, op);

        if (opIterator != operators.end()) {
            tokens->next();

            auto right = nextParse(context, function, tokens, parent);

            if (right == nullptr) {
                return nullptr;
            }

            expression = finishExpression(
                std::make_unique<BinaryExpression>(
                    parent,
                    tokens->getLineIndex(),
                    tokens->getColumnIndex(),
                    op,
                    std::move(expression),
                    std::move(right)
                ),
                *tokens,
                tokens->getCursor()
            );
        } else {
            return expression;
        }
    }
}

} // namespace

std::unique_ptr<Statement> parseLine(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokenizer) {
    if (!tokenizer->isReportingTo(context)) {
        context->getCompiler()->reportInternalError("Parser and tokenizer must share the same compiler context");
    }

    if (tokenizer->endOfLine()) {
        // Empty line
        return nullptr;
    }

    if (
        hasAssignmentOperator(tokenizer) &&
        (
            !context->getCompiler()->isStatement(tokenizer->currentToken().textValue) ||
            (tokenizer->is("foreign") && !isNativeDeclaration(tokenizer))
        )
    ) {
        return parseAssignmentStatement(context, function, tokenizer);
    }

    if (isPotentialMemberExpression(context, function, tokenizer) ||
        context->getCompiler()->getIdentifierType(tokenizer->currentToken().textValue, function) == IdentifierType::HubProperty) {
        const auto statementLine = tokenizer->getLineIndex();
        auto expression = parseStatementExpression(context, function, tokenizer, statementLine);
        if (expression == nullptr) {

            return nullptr;
        }

        return std::make_unique<ExpressionStatement>(expression->getLine(), expression->getColumn(),
                                                     std::move(expression));
    }

    return parseStatement(context, function, tokenizer);
}

bool parseBlock(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<NomadString>& endTokens,
    StatementList* statements
) {
    const auto errorCount = context->getErrorCount();
    const auto isBlockEnd = [&] {
        auto endReached = std::ranges::find(endTokens, tokens->currentToken().textValue) != endTokens.end();
        return endReached ||
            (
                std::ranges::find(endTokens, "set") != endTokens.end() &&
                isPropertySetterHeader(tokens)
            );
    };

    while (true) {
        if (tokens->isEndOfFile()) {
            context->addError("Unexpected end of file", tokens);

            return false;
        }

        if (isBlockEnd()) {
            return context->getErrorCount() == errorCount;
        }

        const auto statementLine = tokens->getLineIndex();
        auto statement = parseLine(context, function, tokens);

        if (statement != nullptr) {
            statements->addStatement(std::move(statement));
        }

        if (!tokens->endOfLine() && tokens->getLineIndex() != statementLine && isBlockEnd()) {
            return context->getErrorCount() == errorCount;
        }
        tokens->nextLine();
    }
}

std::unique_ptr<Statement> parseStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    const auto statementName = tokens->next().textValue;
    ParseStatementFn statementFn;
    StatementAvailability availability;

    if (
        (statementName != "foreign" || isNativeDeclaration(tokens)) &&
        context->getCompiler()->getParseStatementFn(statementName, statementFn, availability)
    ) {
        const auto interpreter = context->getMode() == CompilerMode::Interpreter;
        if ((interpreter && availability == StatementAvailability::Compiler) ||
            (!interpreter && availability == StatementAvailability::Interpreter)) {
            context->addError("Statement '" + statementName + "' is not supported by the " +
                (interpreter ? "interpreter" : "compiler"), tokens);
            return nullptr;
        }
        if (statementFn == nullptr) {
            return nullptr;
        }

        auto currentLine = tokens->getLineIndex();

        auto statement = statementFn(context, function, tokens);

        if (statement == nullptr) {
            return nullptr;
        }

        if (tokens->getLineIndex() == currentLine && !expectEndOfLine(context, function, tokens)) {
            return nullptr;
        }

        return statement;
    }

    const auto qualifiedName = statementName;
    const auto functionId = context->getRuntime()->getFunctionId(
        context->getCompiler()->resolveDeclarationName(qualifiedName, function)
    );

    if (
        functionId.isValid() &&
        context->getCompiler()->getIdentifierType(qualifiedName, function) != IdentifierType::Parameter
    ) {
        const auto callLine = tokens->getLineIndex();
        auto statement = parseFunctionCall(context, function, tokens, qualifiedName);

        if (statement == nullptr || !expectEndOfLine(context, function, tokens, callLine)) {
            return nullptr;
        }

        return statement;
    }

    context->addError("Unknown statement, native function or function name: '" + statementName + "'", tokens);

    return nullptr;
}

CallableId parseCallbackParameter(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const FunctionType* callbackType,
    const VariableId boundReceiver
) {
    const auto isFun = tokens->is("fun");

    if (isFun || tokens->is("then")) {
        if (!isFun && !context->isFunctionRoot(function)) {
            context->addError(
                "`then` is only allowed at the root of a script or function body. "
                "Use an explicit `fun ... end` callback inside control-flow blocks.", tokens
            );
            return CallableId::INVALID;
        }
        if (context->getMode() != CompilerMode::Script) {
            context->addError(
                NomadString("Inline `") + (isFun ? "fun" : "then") + "` callbacks are not supported by the interpreter"
            , tokens);

            return CallableId::INVALID;
        }

        tokens->next();

        const auto functionName = generateFunFunctionName(context, function, tokens->getLineIndex());
        auto* compiler = context->getCompiler();
        const auto functionId = compiler->createFunction(context, compiler->getScriptId(function->getId()), functionName);
        if (functionId.isInvalid()) {
            return CallableId::INVALID;
        }

        const auto callbackFunction = context->getRuntime()->getScriptCallable(functionId);

        // Hub initialization has no active entry-script frame.
        const auto parentId = context->isHubInitializer() && function->getParentId().isInvalid()
            ? compiler->ensureScriptInitializer(context, compiler->getScriptId(function->getId()))
            : function->getId();
        if (parentId.isInvalid()) {
            return CallableId::INVALID;
        }

        callbackFunction->setParentId(parentId);
        callbackFunction->setCallbackSignaturePending(callbackType == nullptr && boundReceiver.isInvalid());
        if (callbackType != nullptr && callbackType->getReceiverType() != nullptr) {
            callbackFunction->setCallbackReceiverType(callbackType->getReceiverType());
        }

        const auto declarationLine = tokens->getLineIndex();
        auto parametersParsed = parseCallbackFunParameters(context, callbackFunction, tokens, callbackType);
        if (parametersParsed && boundReceiver.isValid()) {
            if (callbackFunction->getParameterId("this") != NOMAD_INVALID_ID) {
                context->addError("bind supplies 'this'; it cannot also be a callback parameter", tokens);
                parametersParsed = false;
            } else {
                callbackFunction->createCapture(boundReceiver, "this", function->getVariableType(boundReceiver));
            }
        }

        if (parametersParsed) {
            parametersParsed = tokens->expectEndOfLine();
        } else {
            // Still parse the body so its lines are not reported as top-level statements.
            tokens->nextLine();
        }

        auto callbackBody = isFun
            ? parseFunBody(context, callbackFunction, tokens, declarationLine)
            : parseThenBody(context, callbackFunction, tokens, declarationLine);

        if (!parametersParsed || callbackBody == nullptr) {
            return CallableId::INVALID;
        }

        context->getCompiler()->setFunctionBody(functionId, std::move(callbackBody));

        return functionId;
    }

    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    NomadString funName;

    if (!tokens->nextIdentifier(funName)) {
        return CallableId::INVALID;
    }

    return resolveCallbackFunction(context, function, funName, callbackType, line, column);
}

namespace {

bool isCallbackValue(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    auto isValue = !tokens->is(TokenType::Identifier);
    if (!tokens->is("fun") && !tokens->is("then")) {
        const auto& name = tokens->currentToken().textValue;
        const auto namedFunction = context->getRuntime()->functionExists(
            context->getCompiler()->resolveDeclarationName(name, function)
        );
        isValue = isValue || (name.find('.') != NomadString::npos && !namedFunction) ||
            isNativeMemberCandidate(context->getCompiler(), function, name);
        for (auto* scope = function; scope != nullptr;
            scope = context->getRuntime()->getScriptCallable(scope->getParentId())) {
            IdentifierDefinition definition;
            context->getCompiler()->getIdentifierDefinition(name, scope, definition);
            if (
                definition.identifierType == IdentifierType::FunctionVariable ||
                definition.identifierType == IdentifierType::Parameter ||
                definition.identifierType == IdentifierType::HubProperty ||
                definition.identifierType == IdentifierType::Constant ||
                definition.identifierType == IdentifierType::DynamicVariable ||
                definition.identifierType == IdentifierType::ContextVariable
            ) {
                isValue = true;
                break;
            }
        }
    }

    return isValue;
}

} // namespace

namespace {

std::unique_ptr<Argument> parseCallbackArgument(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const FunctionType* callbackType,
    const bool callbackMayEndCall = true
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    if (tokens->is("bind")) {
        if (callbackType != nullptr && callbackType->getReceiverType() != nullptr) {
            context->addError("bind creates a delegate closure, not a message callback", tokens);

            return nullptr;
        }

        if (context->getMode() != CompilerMode::Script) {
            context->addError("Creating bound callbacks requires compiled source", tokens);

            return nullptr;
        }

        tokens->next();
        auto receiver = parsePostfixExpression(context, function, tokens, nullptr);
        if (receiver == nullptr) {
            return nullptr;
        }

        const auto receiverVariable = function->registerVariable(
            "$boundReceiver" + std::to_string(function->getVariableCount()),
            nullptr
        );
        auto functionId = CallableId::INVALID;
        NomadString methodName;
        if (tokens->is("fun") || tokens->is("then")) {
            if (tokens->is("then") && !callbackMayEndCall) {
                context->addError("`then` callback must be the last argument", tokens);

                return nullptr;
            }

            functionId = parseCallbackParameter(context, function, tokens, callbackType, receiverVariable);
        } else {
            if (!tokens->nextIdentifier(methodName)) {
                return nullptr;
            }

            if (methodName.find('.') != NomadString::npos) {
                context->addError("bind requires an unqualified method name after its receiver", tokens);

                return nullptr;
            }

            auto* compiler = context->getCompiler();
            functionId = compiler->createFunction(
                context,
                compiler->getScriptId(function->getId()),
                compiler->generateFunctionName("bind", function, line)
            );
            if (functionId.isValid()) {
                const auto parentId = context->isHubInitializer() && function->getParentId().isInvalid()
                    ? compiler->ensureScriptInitializer(context, compiler->getScriptId(function->getId()))
                    : function->getId();
                context->getRuntime()->getScriptFunction(functionId)->setParentId(parentId);
                compiler->setFunctionBody(functionId, std::make_unique<FunctionNode>(line, column));
            }
        }

        if (functionId.isInvalid()) {
            return nullptr;
        }

        auto argument = createCallbackArgument(
            line,
            column,
            callbackType,
            functionId,
            std::move(receiver),
            receiverVariable,
            std::move(methodName)
        );
        argument->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());

        return argument;
    }

    if (
        callbackType != nullptr &&
        callbackType->getReceiverType() != nullptr &&
        tokens->is(TokenType::Identifier) &&
        !tokens->is("fun") &&
        !tokens->is("then")
    ) {
        const auto name = tokens->currentToken().textValue;
        const auto separator = name.rfind('.');
        const auto* owner = separator != NomadString::npos ?
            context->getRuntime()->getTypeByName(context->getCompiler()->resolveDeclarationName(
                name.substr(0, separator), function
            )) : nullptr;
        if (owner != nullptr && owner->asCallback() == nullptr && owner->asCompositeType() != nullptr) {
            if (owner != callbackType->getReceiverType()) {
                context->addError("Message method reference has an incompatible receiver type", tokens);

                return nullptr;
            }

            tokens->next();
            auto argument = createMethodCallbackArgument(
                context, function, *callbackType, line, column, name.substr(separator + 1)
            );
            if (argument == nullptr) {
                return nullptr;
            }

            argument->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());

            return argument;
        }
    }

    if (!tokens->is("fun") && !tokens->is("then") && isCallbackValue(context, function, tokens)) {
        auto expression = parsePostfixExpression(context, function, tokens, nullptr);
        if (expression == nullptr) {
            return nullptr;
        }

        return createExpressionArgument(line, column, callbackType, std::move(expression));
    }

    if (!tokens->is("fun") && !tokens->is("then")) {
        NomadString name;
        if (!tokens->nextIdentifier(name)) {
            return nullptr;
        }

        auto argument = std::make_unique<NamedCallableArgument>(line, column, std::move(name));
        argument->setType(callbackType);

        return argument;
    }

    const auto functionId = parseCallbackParameter(context, function, tokens, callbackType);
    if (functionId.isInvalid()) {
        return nullptr;
    }

    if (callbackType == nullptr) {
        return std::make_unique<InlineCallbackArgument>(line, column, functionId);
    }

    return createCallbackArgument(line, column, callbackType, functionId);
}

bool parseAdditionalArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ArgumentList& arguments
) {
    while (
        isArgumentStart(tokens) &&
        !(context->currentBodyEndsAtEnd() && tokens->is("end")) &&
        !(context->currentBodyEndsAtSet() && isPropertySetterHeader(tokens))
    ) {
        auto argument = tokens->is("bind") || tokens->is("fun") || tokens->is("then") ||
            !isCallbackValue(context, function, tokens)
            ? parseCallbackArgument(context, function, tokens, nullptr)
            : parseExpressionArgument(context, nullptr, function, tokens);
        if (argument == nullptr) {
            return false;
        }

        arguments.add(std::move(argument));
    }

    return true;
}

} // namespace

std::unique_ptr<Statement> parseFunctionCall(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadString& functionName
) {
    auto functionCallStatement = std::make_unique<FunctionCallStatementNode>(
        tokens->getLineIndex(),
        tokens->getColumnIndex(),
        functionName
    );

    const auto functionId = context->getRuntime()->getFunctionId(
        context->getCompiler()->resolveDeclarationName(functionName, function)
    );

    if (functionId.isInvalid()) {
        context->addError("Unknown function name: '" + functionName + "'", tokens);

        return nullptr;
    }

    const auto* targetFunction = context->getRuntime()->getFunction(functionId);

    if (!parseCallableArguments(context, function, tokens, *targetFunction, functionCallStatement->getArguments())) {
        return nullptr;
    }

    if (!parseAdditionalArguments(context, function, tokens, *functionCallStatement->getArguments())) {
        return nullptr;
    }

    return functionCallStatement;
}

std::unique_ptr<Statement> parseReturnStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    auto expression = parseExpression(context, function, tokens);

    if (expression == nullptr) {
        return nullptr;
    }

    return std::make_unique<ReturnStatementNode>(tokens->getLineIndex(), tokens->getColumnIndex(), std::move(expression));
}

std::unique_ptr<Expression> parseExpression(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    auto expression = parseLogicalAndExpression(context, function, tokens, nullptr);
    if (expression == nullptr) {
        return nullptr;
    }

    if (auto* arguments = expression->getArguments()) {
        if (!parseAdditionalArguments(context, function, tokens, *arguments)) {
            return nullptr;
        }

        return finishExpression(std::move(expression), *tokens, tokens->getCursor());
    }

    return expression;
}

namespace {

std::unique_ptr<Expression> parseLogicalAndExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    return parseBinaryOperatorExpression(
        context,
        function,
        tokens,
        parent,
        {BinaryOperator::AndAnd},
        &parseLogicalOrExpression
    );
}


std::unique_ptr<Expression> parseLogicalOrExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    return parseBinaryOperatorExpression(
        context,
        function,
        tokens,
        parent,
        {BinaryOperator::PipePipe},
        &parseRelationalExpression
    );
}

std::unique_ptr<Expression> parseRelationalExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    return parseBinaryOperatorExpression(
        context,
        function,
        tokens,
        parent,
        {
            BinaryOperator::EqualEqual,
            BinaryOperator::BangEqual,
            BinaryOperator::LessThan,
            BinaryOperator::LessThanEqual,
            BinaryOperator::GreaterThan,
            BinaryOperator::GreaterThanEqual,
        },
        &parseBitwiseAndExpression
    );
}

std::unique_ptr<Expression> parseBitwiseAndExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    return parseBinaryOperatorExpression(
        context,
        function,
        tokens,
        parent,
        {
            BinaryOperator::And,
        },
        &parseBitwiseXorExpression
    );
}

std::unique_ptr<Expression> parseBitwiseXorExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    return parseBinaryOperatorExpression(
        context,
        function,
        tokens,
        parent,
        {
            BinaryOperator::Caret,
        },
        &parseBitwiseOrExpression
    );
}

std::unique_ptr<Expression> parseBitwiseOrExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    return parseBinaryOperatorExpression(
        context,
        function,
        tokens,
        parent,
        {
            BinaryOperator::Pipe,
        },
        &parseTermExpression
    );
}

std::unique_ptr<Expression> parseTermExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    return parseBinaryOperatorExpression(
        context,
        function,
        tokens,
        parent,
        {
            BinaryOperator::Plus,
            BinaryOperator::Minus,
        },
        &parseProductExpression
    );
}

std::unique_ptr<Expression> parseProductExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    return parseBinaryOperatorExpression(
        context,
        function,
        tokens,
        parent,
        {BinaryOperator::Star, BinaryOperator::Slash, BinaryOperator::Percent},
        &parseUnaryOperatorExpression
    );
}

std::unique_ptr<Expression> parseUnaryOperatorExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    if (tokens->endOfLine()) {
        context->addError("Unexpected end of line", tokens);

        return nullptr;
    }

    auto token = tokens->currentToken();

    if (token.type == TokenType::Operator && token.textValue == "$") {
        const auto line = tokens->getLineIndex();
        tokens->next();
        auto expression = parseUnaryOperatorExpression(context, function, tokens, parent);
        if (expression == nullptr) {
            return nullptr;
        }

        return finishExpression(
            std::make_unique<DynamicFormatExpression>(parent, line, token.column, std::move(expression)),
            *tokens,
            tokens->getCursor()
        );
    }

    auto op = getUnaryOperator(token.textValue);

    if (op == UnaryOperator::Unknown) {
        return parsePostfixExpression(context, function, tokens, parent);
    }

    tokens->next();

    auto expression = parseUnaryOperatorExpression(context, function, tokens, parent);
    if (expression == nullptr) {
        return nullptr;
    }

    return finishExpression(
        std::make_unique<UnaryExpression>(
            parent,
            tokens->getLineIndex(),
            tokens->getColumnIndex(),
            op,
            std::move(expression)
        ),
        *tokens,
        tokens->getCursor()
    );
}

// True when the current token can begin an argument; false at the end of the line or at a closing/binary operator.
bool isArgumentStart(const Tokenizer* tokens) {
    if (tokens->endOfLine()) {
        return false;
    }
    if (!tokens->is(TokenType::Operator)) {
        return true;
    }
    if (tokens->is(")") || tokens->is("]")) {
        return false;
    }
    return tokens->is("(") || tokens->is("$") ||
           getUnaryOperator(tokens->currentToken().textValue) != UnaryOperator::Unknown;
}

bool parseBracketExpressions(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    std::vector<std::unique_ptr<Expression>>& expressions,
    const NomadStringView description
) {
    if (!tokens->expect("[")) {
        return false;
    }

    while (
        !tokens->endOfLine() &&
        !(tokens->is(TokenType::Operator) && tokens->is("]"))
    ) {
        auto expression = parseLogicalAndExpression(context, function, tokens, nullptr);
        if (expression == nullptr) {
            return false;
        }

        expressions.push_back(std::move(expression));
    }

    if (!tokens->is(TokenType::Operator) || !tokens->is("]")) {
        context->addError("Expected ']' after " + NomadString{description}, tokens);

        return false;
    }

    tokens->next();

    return true;
}

std::unique_ptr<Expression> parseConstructorExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    if (!tokens->expect("new")) {
        return nullptr;
    }
    if (tokens->endOfLine()) {
        context->addError("Expected constructor name after 'new'", tokens);
        return nullptr;
    }
    auto* runtime = context->getRuntime();
    NomadString constructorName = tokens->currentToken().textValue;
    if (const auto count = runtime->getTypeManager().getParameterizedConstructorArgumentCount(constructorName)) {
        tokens->next();
        if (!tokens->expect("<")) {
            return nullptr;
        }
        std::vector<const Type*> typeArguments;
        while (!tokens->endOfLine() && !tokens->is(">")) {
            const auto* argument = parseType(context, tokens);
            if (argument == nullptr) {
                return nullptr;
            }
            if (argument->isStruct()) {
                context->addError("Struct type argument '" + argument->getTypeName() +
                    "' is not supported for constructor '" + constructorName + "'", tokens);
                return nullptr;
            }
            typeArguments.push_back(argument);
        }
        if (!tokens->expect(">")) {
            return nullptr;
        }
        if (typeArguments.size() != *count) {
            context->addError("Incorrect number of constructor type arguments for '" + constructorName + "'", tokens);
            return nullptr;
        }
        constructorName = runtime->getTypeManager().getParameterizedConstructorName(constructorName, typeArguments);
        if (constructorName.empty()) {
            context->addError("Cannot resolve parameterized constructor", tokens);
            return nullptr;
        }
    } else if (runtime->getTypeManager().getParameterizedTypeArgumentCount(constructorName)) {
        tokens->next();
        if (!tokens->is("<")) {
            const auto signature = runtime->getTypeManager().getConstructorTemplate(constructorName);
            if (!signature) {
                context->addError("Constructor '" + constructorName +
                    "' requires explicit type arguments: no inference signature is registered", tokens);
                return nullptr;
            }
            std::vector<Parameter> parameters;
            parameters.reserve(signature->size());
            for (const auto& parameter : *signature) {
                const auto* concreteType = std::get_if<const Type*>(&parameter.type);
                parameters.push_back(defParameter(
                    parameter.name, concreteType != nullptr ? *concreteType : nullptr, parameter.doc
                ));
            }
            ArgumentList arguments;
            if (!parseCallableArguments(context, function, tokens, parameters, &arguments)) {
                return nullptr;
            }

            return finishExpression(
                std::make_unique<ConstructorExpression>(
                    parent,
                    line,
                    column,
                    constructorName,
                    nullptr,
                    std::move(arguments)
                ),
                *tokens,
                tokens->getCursor()
            );
        }
        const auto* type = parseTypeBase(context, tokens, constructorName);
        if (type == nullptr) {
            return nullptr;
        }

        constructorName = type->getTypeName();
    } else {
        NomadString sourceName;
        if (!tokens->nextIdentifier(sourceName)) {
            return nullptr;
        }

        constructorName = context->getCompiler()->resolveDeclarationName(constructorName, function);
    }
    const auto* classType = runtime->getTypeByName(constructorName);
    ArgumentList arguments;
    const auto arrayConstruction = tokens->is(TokenType::Operator) && tokens->is("[");
    if (arrayConstruction) {
        if (classType == nullptr) {
            context->addError("Unknown array element type '" + constructorName + "'", tokens);

            return nullptr;
        }

        std::vector<std::unique_ptr<Expression>> dimensions;
        if (!parseBracketExpressions(context, function, tokens, dimensions, "array dimensions")) {
            return nullptr;
        }

        if (dimensions.empty() || dimensions.size() > 3) {
            context->addError("Array construction requires one to three dimension expressions", tokens);

            return nullptr;
        }

        TypePattern pattern{
            NomadString{"Array"} + std::to_string(dimensions.size()),
            {{classType}}
        };
        if (!resolveTypePatternFamily(context, tokens, pattern)) {
            return nullptr;
        }

        classType = pattern.getConcreteType();
        constructorName = classType->getTypeName();
        for (auto& dimension : dimensions) {
            const auto dimensionLine = dimension->getLine();
            const auto dimensionColumn = dimension->getColumn();
            arguments.addExpressionArgument(
                dimensionLine,
                dimensionColumn,
                runtime->getIntegerType(),
                std::move(dimension)
            );
        }
    }

    std::vector<const Callable*> candidates;
    if (const auto* composite = classType != nullptr ? classType->asCompositeType() : nullptr) {
        for (const auto* constructor : composite->getConstructors()) {
            candidates.push_back(constructor);
        }
    }
    if (candidates.empty()) {
        context->addError("No registered constructor named '" + constructorName + "'", tokens);
        return nullptr;
    }

    if (!arrayConstruction && !parseCallableArguments(context, function, tokens, candidates, &arguments, true)) {
        return nullptr;
    }

    return finishExpression(
        std::make_unique<ConstructorExpression>(
            parent,
            line,
            column,
            constructorName,
            classType,
            std::move(arguments)
        ),
        *tokens,
        tokens->getCursor()
    );
}

std::unique_ptr<Expression> parsePostfixExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    std::unique_ptr<Expression> expression;

    if (tokens->is(TokenType::Operator) && tokens->is("(")) {
        tokens->next();
        expression = parseExpression(context, function, tokens);

        if (expression == nullptr || !tokens->expect(")")) {
            return nullptr;
        }

        expression = finishExpression(std::move(expression), *tokens, tokens->getCursor());
    } else if ((tokens->is(TokenType::Identifier) || tokens->is(TokenType::Keyword)) && tokens->is("new")) {
        expression = parseConstructorExpression(context, function, tokens, parent);
        if (expression == nullptr) {
            return nullptr;
        }
    } else {
        expression = parsePrimaryExpression(context, function, tokens, parent);
        if (expression == nullptr) {
            return nullptr;
        }
    }

    while (tokens->is(TokenType::Operator) && (tokens->is(".") || tokens->is("["))) {
        if (tokens->is("[")) {
            const auto line = tokens->getLineIndex();
            const auto column = tokens->getColumnIndex();
            std::vector<std::unique_ptr<Expression>> indexes;
            if (!parseBracketExpressions(context, function, tokens, indexes, "index expressions")) {
                return nullptr;
            }

            if (indexes.empty()) {
                context->addError("Indexer requires at least one index", tokens);

                return nullptr;
            }

            expression = finishExpression(
                std::make_unique<IndexerExpression>(
                    parent,
                    line,
                    column,
                    std::move(expression),
                    std::move(indexes)
                ),
                *tokens,
                tokens->getCursor()
            );
            continue;
        }
        tokens->next();

        NomadString memberPath;
        if (!tokens->nextIdentifier(memberPath)) {
            return nullptr;
        }

        NomadIndex start = 0;
        while (start < memberPath.size()) {
            const auto separator = memberPath.find('.', start);
            const auto isLast = separator == NomadString::npos;
            auto memberName = memberPath.substr(start, isLast ? NomadString::npos : separator - start);

            expression = createNativeMemberExpression(
                context,
                function,
                tokens,
                parent,
                memberName,
                memberName,
                std::move(expression),
                isLast,
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                tokens->getCursor()
            );
            if (expression == nullptr) {
                return nullptr;
            }

            if (isLast) {
                break;
            }

            start = separator + 1;
        }
    }

    return expression;
}

} // namespace

std::unique_ptr<Expression> parseNewExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    return parseConstructorExpression(context, function, tokens, parent);
}

bool expectEndOfLine(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    NomadIndex statementLine
) {
    if (
        statementLine != NOMAD_INVALID_INDEX &&
        tokens->getLineIndex() != statementLine &&
        context->isFunctionRoot(function) &&
        (
            (
                tokens->getTokenCount() == 1 && tokens->is("end") && 
                context->currentBodyEndsAtEnd()
            ) || (
                isPropertySetterHeader(tokens) && 
                context->currentBodyEndsAtSet()
            )
        )) {
        return true;
    }
    if (!tokens->endOfLine()) {
        context->addError("Expected end of line", tokens);

        return false;
    }

    return true;
}

IdentifierType getIdentifierType(const Compiler* compiler, const NomadString& name, const ScriptCallableBase* function) {
    return compiler->getIdentifierType(name, function);
}

std::unique_ptr<Statement> parseAssignmentStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    const auto tokenIndex = tokens->getTokenIndex();
    const auto begin = tokens->getCursor();
    if (context->getCompiler()->getDeclaringType(function) != nullptr &&
        context->getCompiler()->getReceiverType(function) == nullptr &&
        !function->isCallbackSignaturePending() &&
        tokens->is(TokenType::Identifier) &&
        (tokens->is("this") || tokens->currentToken().textValue.starts_with("this."))) {
        context->addError("Auto-static methods have no 'this' receiver", tokens);

        return nullptr;
    }

    if (context->getCompiler()->getReceiverType(function) != nullptr && tokens->is(TokenType::Identifier)) {
        const auto& target = tokens->currentToken().textValue;
        const auto* receiverType = context->getCompiler()->getReceiverType(function);
        const auto* property = target.starts_with("this.") ?
            receiverType->asCompositeType()->getProperty(target.substr(5)) : nullptr;
        if (target == "this") {
            context->addError("Cannot reassign the class receiver 'this'", tokens);
            return nullptr;
        }
        if (
            context->getMode() != CompilerMode::Interpreter &&
            context->getCompiler()->getReceiverType(function)->isClass() &&
            target.starts_with("this.") &&
            target.find('.', 5) == NomadString::npos &&
            property == nullptr &&
            !context->getRuntime()->getNativeMemberId(
                context->getCompiler()->getReceiverType(function),
                target.substr(5)
            ).has_value() &&
            tokens->getTokenCount() >= tokenIndex + 3 &&
            tokens->getTokenAt(tokenIndex + 1) == "="
        ) {
            auto name = tokens->next().textValue;
            tokens->next();
            auto expression = parseExpression(context, function, tokens);
            if (expression == nullptr || !expectEndOfLine(context, function, tokens, line)) {
                return nullptr;
            }
            return std::make_unique<AssignmentStatement>(line, column, std::move(name), std::move(expression));
        }
    }

    const auto isDirectIdentifier = tokens->getTokenCount() >= tokenIndex + 3 &&
        tokens->currentToken().type == TokenType::Identifier && tokens->getTokenAt(tokenIndex + 1) == "=";

    if (!isDirectIdentifier) {
        auto target = parseExpression(context, function, tokens);
        if (target == nullptr) {
            return nullptr;
        }

        if (!tokens->expect("=")) {
            return nullptr;
        }

        auto expression = parseExpression(context, function, tokens);
        if (expression == nullptr || !expectEndOfLine(context, function, tokens, line)) {
            return nullptr;
        }

        return std::make_unique<MemberAssignmentStatement>(line, column, std::move(target), std::move(expression));
    }

    auto variableName = tokens->currentToken().textValue;
    auto* runtime = context->getRuntime();
    if (runtime->isHub(variableName)) {
        context->addError("Cannot assign a value to hub '" + variableName + "'", tokens);
        return nullptr;
    }
    auto hasValueReceiver = false;
    if (const auto parts = splitMemberName(variableName)) {
        auto receiver = parts->receiver;
        while (!receiver.empty()) {
            hasValueReceiver = context->getCompiler()->getIdentifierType(receiver, nullptr) != IdentifierType::Unknown;
            for (auto* scope = function; scope != nullptr;
                scope = runtime->getScriptCallable(scope->getParentId())) {
                if (context->getCompiler()->getIdentifierType(receiver, scope) != IdentifierType::Unknown) {
                    hasValueReceiver = true;
                    break;
                }
            }
            if (hasValueReceiver) break;
            const auto separator = receiver.rfind('.');
            if (separator == NomadString::npos) {
                break;
            }
            receiver.resize(separator);
        }
    }
    const auto registeredName = context->getCompiler()->resolveDeclarationName(variableName, function);
    if (const auto* property = runtime->getHubProperty(registeredName)) {
        if (!property->hasSetterCallable()) {
            context->addError("Hub property '" + variableName + "' is read-only", tokens);

            return nullptr;
        }

        tokens->next();
        if (!tokens->expect("=")) {
            return nullptr;
        }

        auto value = parseExpression(context, function, tokens);
        if (value == nullptr || !expectEndOfLine(context, function, tokens, line)) {
            return nullptr;
        }

        return std::make_unique<HubPropertyAssignmentStatement>(
            line, column, *property, *runtime, std::move(value)
        );
    }

    const auto memberParts = splitMemberName(variableName);
    if (memberParts) {
        if (const auto* type = context->getCompiler()->getTypeQualifier(memberParts->receiver, function)) {
            tokens->next();
            if (!tokens->expect("=")) {
                return nullptr;
            }

            auto target = std::make_unique<NativeMemberExpression>(
                nullptr, line, column, variableName, memberParts->member, type, ArgumentList{}
            );
            auto expression = parseExpression(context, function, tokens);
            if (expression == nullptr || !expectEndOfLine(context, function, tokens, line)) {
                return nullptr;
            }

            return std::make_unique<MemberAssignmentStatement>(line, column, std::move(target), std::move(expression));
        }
    }

    if (!runtime->getContainingHub(registeredName).empty() &&
        !runtime->isHubVariable(registeredName) &&
        runtime->getConstantId(registeredName).isInvalid() &&
        !runtime->functionExists(registeredName) &&
        runtime->getDynamicVariableId(registeredName).isInvalid() &&
        runtime->getTypeByName(registeredName) == nullptr &&
        !hasValueReceiver) {
        context->addError("Hub members must be declared inside a hub block: '" + variableName + "'", tokens);
        return nullptr;
    }

    IdentifierDefinition identifierDefinition;
    context->getCompiler()->getIdentifierDefinition(variableName, function, identifierDefinition);

    if (memberParts && isNativeMemberCandidate(context->getCompiler(), function, variableName) && hasValueReceiver) {
        tokens->next();
        if (!tokens->expect("=")) {
            return nullptr;
        }

        auto receiver =
            createQualifiedReceiverExpression(
                context,
                function,
                tokens,
                nullptr,
                memberParts->receiver,
                line,
                column,
                {begin.lineIndex, begin.tokenIndex + 1}
            );
        if (!receiver) {
            return nullptr;
        }

        ArgumentList arguments;
        auto target = std::make_unique<NativeMemberExpression>(nullptr, line, column, variableName,
                                                                  memberParts->member, std::move(receiver),
                                                                  std::move(arguments));

        auto expression = parseExpression(context, function, tokens);
        if (expression == nullptr || !expectEndOfLine(context, function, tokens, line)) {
            return nullptr;
        }

        return std::make_unique<MemberAssignmentStatement>(
            line, column, std::move(target), std::move(expression));
    }

    if (identifierDefinition.identifierType == IdentifierType::Unknown && function != nullptr) {
        // Runtime context variables keep their normal registration path.
        const auto contextId = context->getRuntime()->getVariableContextIdByPrefix(variableName);

        if (contextId.isValid()) {
            // Register new context variable
            const auto variableId = context->getRuntime()->registerOrUpdateContextVariable(variableName, nullptr);

            if (variableId.isInvalid()) {
                context->getCompiler()->reportInternalError("Failed to register context variable: " + variableName);
            }
        } else if (context->getMode() == CompilerMode::Script ||
            (context->getMode() == CompilerMode::Interpreter && variableName.find('.') == NomadString::npos)) {
            function->registerVariable(variableName, nullptr);
        }
    }

    tokens->next(); // Consume variable name

    if (!tokens->expect("=")) {
        return nullptr;
    }

    auto expression = parseExpression(context, function, tokens);

    if (expression == nullptr || !expectEndOfLine(context, function, tokens, line)) {
        return nullptr;
    }

    return std::make_unique<AssignmentStatement>(line, column, variableName, std::move(expression));
}

namespace {

std::unique_ptr<Expression> parsePrimaryExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent
) {
    if (tokens->endOfLine()) {
        context->addError("Unexpected end of line", tokens);

        return nullptr;
    }

    auto token = tokens->next();

    if (token.type == TokenType::FormatString) {
        auto expression = std::make_unique<FormatStringLiteral>(
            parent,
            tokens->getLineIndex(),
            token.column,
            token.textValue
        );
        const auto offset = token.column - 1;
        const auto& sourceLine = tokens->getLine();
        const auto end = findFormatStringLiteralEnd(sourceLine, offset);
        if (!end) {
            return finishExpression(std::move(expression), *tokens, tokens->getCursor());
        }
        if (context->getMode() == CompilerMode::Script && function != nullptr) {
            context->getCompiler()->deferFormatString(expression.get(), function->getId(),
                sourceLine.substr(offset + 2, *end - offset - 2), context->getHub(), context->isHubInitializer());
        }
        return finishExpression(std::move(expression), *tokens, tokens->getCursor());
    }

    if (token.type == TokenType::String) {
        return finishExpression(
            std::make_unique<StringLiteral>(
                parent,
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                token.textValue
            ),
            *tokens,
            tokens->getCursor()
        );
    }

    if (token.type == TokenType::Integer) {
        return finishExpression(
            std::make_unique<IntegerLiteral>(
                parent,
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                token.integerValue
            ),
            *tokens,
            tokens->getCursor()
        );
    }

    if (token.type == TokenType::Float) {
        return finishExpression(
            std::make_unique<FloatLiteral>(
                parent,
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                token.floatValue
            ),
            *tokens,
            tokens->getCursor()
        );
    }

    // auto& identifier = token.textValue;

    if (token.type == TokenType::Identifier) {
        if (
            (context->getCompiler()->getDeclaringType(function) != nullptr && token.textValue == "this") ||
            context->getCompiler()->getIdentifierType(token.textValue, function) == IdentifierType::Parameter
        ) {
            return finishExpression(
                std::make_unique<IdentifierExpression>(
                    parent,
                    tokens->getLineIndex(),
                    token.column,
                    token.textValue
                ),
                *tokens,
                tokens->getCursor()
            );
        }
        const auto memberCandidate = isNativeMemberCandidate(context->getCompiler(), function, token.textValue);
        const auto registeredName = context->getCompiler()->resolveDeclarationName(token.textValue, function);
        const auto functionId = context->getRuntime()->getFunctionId(registeredName);

        if (functionId.isValid() && !memberCandidate) {
            return parseFunctionCallExpression(context, function, tokens, parent, token.textValue);
        }

        // Constant?
        const auto constantId = context->getRuntime()->getConstantId(registeredName);

        if (constantId.isValid() && !memberCandidate) {
            return finishExpression(
                std::make_unique<ConstantValueExpression>(
                    parent,
                    tokens->getLineIndex(),
                    tokens->getColumnIndex(),
                    token.textValue
                ),
                *tokens,
                tokens->getCursor()
            );
        }

        if (memberCandidate) {
            const auto memberParts = splitMemberName(token.textValue);

            if (memberParts) {
                if (const auto* type = context->getCompiler()->getTypeQualifier(memberParts->receiver, function)) {
                    ArgumentList arguments;

                    if (!parseNativeMemberArguments(
                        context,
                        function,
                        tokens,
                        memberParts->member,
                        type,
                        arguments
                    )) {
                        return nullptr;
                    }

                    return finishExpression(
                        std::make_unique<NativeMemberExpression>(
                            parent,
                            tokens->getLineIndex(),
                            token.column,
                            token.textValue,
                            memberParts->member,
                            type,
                            std::move(arguments)
                        ),
                        *tokens,
                        tokens->getCursor()
                    );
                }

                auto receiver = createQualifiedReceiverExpression(
                    context,
                    function,
                    tokens,
                    parent,
                    memberParts->receiver,
                    tokens->getLineIndex(),
                    tokens->getColumnIndex(),
                    tokens->getCursor()
                );
                if (receiver == nullptr) {
                    return nullptr;
                }

                return createNativeMemberExpression(
                    context,
                    function,
                    tokens,
                    parent,
                    token.textValue,
                    memberParts->member,
                    std::move(receiver),
                    true,
                    tokens->getLineIndex(),
                    tokens->getColumnIndex(),
                    tokens->getCursor()
                );
            }
        }

        if (context->getMode() != CompilerMode::Script &&
            context->getCompiler()->getIdentifierType(token.textValue, function) == IdentifierType::Unknown &&
            !tokens->endOfLine()) {
            const auto nextType = tokens->currentToken().type;
            if (nextType == TokenType::Identifier ||
                nextType == TokenType::Boolean ||
                nextType == TokenType::Integer ||
                nextType == TokenType::Float ||
                nextType == TokenType::String ||
                nextType == TokenType::FormatString ||
                tokens->is("(")) {
                context->addError("Unknown function '" + token.textValue + "'", tokens);
                return nullptr;
            }
        }

        // Identifier
        return finishExpression(
            std::make_unique<IdentifierExpression>(
                parent,
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                token.textValue
            ),
            *tokens,
            tokens->getCursor()
        );
    }

    context->addError("Unexpected token '" + token.textValue + "'", tokens);

    return nullptr;
}

std::unique_ptr<Expression> parseFunctionCallExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Expression* parent,
    const NomadString& functionName
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();

    const auto functionId = context->getRuntime()->getFunctionId(
        context->getCompiler()->resolveDeclarationName(functionName, function)
    );
    const auto* targetFunction = context->getRuntime()->getFunction(functionId);

    if (targetFunction == nullptr) {
        context->addError("Unknown function '" + functionName + "'", tokens);
        return nullptr;
    }

    auto expression = std::make_unique<FunctionCallExpression>(parent, line, column, functionName);
    if (!parseCallableArguments(
        context,
        function,
        tokens,
        *targetFunction,
        expression->getArguments()
    )) {
        return nullptr;
    }

    return finishExpression(std::move(expression), *tokens, tokens->getCursor());
}

} // namespace

bool parseCallableArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Callable& callable,
    ArgumentList* arguments,
    const bool allowOmittedArguments
) {
    std::vector<const Callable*> candidates;
    auto* runtime = context->getRuntime();
    if (runtime->getFunction(callable.getId()) == &callable) {
        std::vector<CallableId> overloads;
        runtime->getFunctionIds(runtime->getFunctionLookupKey(callable.getId()), overloads);
        for (const auto id : overloads) {
            const auto* candidate = runtime->getFunction(id);
            candidates.push_back(candidate);
        }
    } else {
        candidates.push_back(&callable);
    }

    return parseCallableArguments(
        context,
        function,
        tokens,
        candidates,
        arguments,
        allowOmittedArguments
    );
}

bool parseCallableArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<Parameter>& parameters,
    ArgumentList* arguments,
    const bool allowOmittedArguments
) {
    std::vector<ParameterSyntax> syntax;
    for (auto index = NomadIndex{0}; index < parameters.size(); ++index) {
        const auto& parameter = parameters[index];
        const auto callback = parameter.type != nullptr && parameter.type->asCallback() != nullptr;
        syntax.push_back({parameter, callback, false, callback && index + 1 == parameters.size()});
    }

    return parseArgumentSyntax(
        context, function, tokens, syntax, arguments, allowOmittedArguments
    );
}

bool parseCallableArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<const Callable*>& candidates,
    ArgumentList* arguments,
    const bool allowOmittedArguments
) {
    if (
        candidates.size() == 1 &&
        context->getRuntime()->getNativeFunctionTemplate(candidates.front()->getId()) == nullptr
    ) {
        return parseCallableArguments(
            context,
            function,
            tokens,
            candidates.front()->getParameters(),
            arguments,
            allowOmittedArguments
        );
    }

    auto parameterCount = NomadIndex{0};
    auto allowOmitted = allowOmittedArguments;
    auto* runtime = context->getRuntime();
    std::vector<std::vector<const Parameter*>> sourceParameters;
    for (const auto* candidate : candidates) {
        sourceParameters.push_back(getSourceCallParameters(*runtime, candidate->getParameters()));
        parameterCount = std::max(parameterCount, sourceParameters.back().size());
        allowOmitted = allowOmitted || sourceParameters.back().size() != sourceParameters.front().size();
    }

    std::vector<ParameterSyntax> syntax;
    for (auto index = NomadIndex{0}; index < parameterCount; ++index) {
        const Parameter* first = nullptr;
        auto value = false;
        auto callback = false;
        auto callbackMayEndCall = false;
        auto genericValue = false;
        auto sameType = true;
        for (auto candidateIndex = NomadIndex{0}; candidateIndex < candidates.size(); ++candidateIndex) {
            const auto* candidate = candidates[candidateIndex];
            const auto& parameters = sourceParameters[candidateIndex];
            if (index >= parameters.size()) {
                continue;
            }

            const auto& parameter = *parameters[index];
            const auto parameterIndex = parameters[index] - candidate->getParameters().data();
            const auto* declaration = runtime->getNativeFunctionTemplate(candidate->getId());
            const auto variable = declaration != nullptr &&
                std::holds_alternative<TypeParameterIndex>(declaration->getSignature().parameters[parameterIndex].type);
            genericValue = genericValue || variable;
            if (first == nullptr) {
                first = &parameter;
            } else {
                sameType = sameType && first->type == parameter.type;
            }

            const auto shape = runtime->getParameterShape(parameter.type);
            value = value || shape == ParameterShape::Value;
            callback = callback || (shape == ParameterShape::Callback && parameter.type->asCallback() != nullptr);
            callbackMayEndCall = callbackMayEndCall ||
                ((shape == ParameterShape::Callback || variable) && index + 1 == parameters.size());
            const auto firstShape = runtime->getParameterShape(first->type);
            if (shape != firstShape &&
                ((shape != ParameterShape::Value && shape != ParameterShape::Callback) ||
                    (firstShape != ParameterShape::Value && firstShape != ParameterShape::Callback))) {
                context->addError("Overloads disagree on compiler-supplied argument syntax", tokens);

                return false;
            }
        }

        auto parameter = *first;
        if (!sameType || (callback && value)) {
            parameter.type = nullptr;
        }

        syntax.push_back({std::move(parameter), callback, value, callbackMayEndCall, genericValue});
    }

    return parseArgumentSyntax(context, function, tokens, syntax, arguments, allowOmitted);
}

namespace {

bool parseArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<ParameterSyntax>& syntax,
    ArgumentList* arguments,
    const bool allowOmittedArguments
) {
    const auto* runtime = context->getRuntime();
    auto omitRemainingArguments = false;

    for (NomadIndex i = 0; i < syntax.size(); ++i) {
        const auto& parsing = syntax[i];
        const auto& parameter = parsing.parameter;
        const auto parameterShape = runtime->getParameterShape(parameter.type);

        // Hidden source parameters are supplied by the compiler and consume no tokens.
        const auto sourceParameter = isSourceParameter(parameterShape);

        // Overloads with fewer parameters leave the trailing script-supplied arguments out.
        if (allowOmittedArguments && !sourceParameter &&
            (omitRemainingArguments || !isArgumentStart(tokens))) {
            omitRemainingArguments = true;
            continue;
        }

        if (!sourceParameter && (tokens->endOfLine() || (parameter.type == nullptr && !isArgumentStart(tokens)))) {
            const auto typeName = parameter.type != nullptr ? ":" + parameter.type->getTypeName() : "";
            context->addError("Expected arguments for `" + parameter.name + typeName + "`", tokens);

            return false;
        }

        const auto argumentType = parameter.type;

        const auto genericCallback = parsing.genericValue &&
            (tokens->is("bind") || tokens->is("fun") || tokens->is("then") ||
                !isCallbackValue(context, function, tokens));
        if (
            genericCallback ||
            (
                parsing.contextualCallback &&
                (!parsing.valueAlternative || tokens->is("bind") || tokens->is("fun") || tokens->is("then") ||
                    tokens->is("(") || !isCallbackValue(context, function, tokens) ||
                    (tokens->is(TokenType::Identifier) && tokens->currentToken().textValue.find('.') != NomadString::npos))
            )
        ) {
            if (tokens->is("then") && !parsing.callbackMayEndCall) {
                context->addError("`then` callback must be the last argument", tokens);

                return false;
            }

            auto argument = parseCallbackArgument(
                context,
                function,
                tokens,
                argumentType != nullptr ? argumentType->asCallback() : nullptr,
                parsing.callbackMayEndCall
            );
            if (argument == nullptr) {
                return false;
            }

            arguments->add(std::move(argument));
        } else if (sourceParameter) {
            arguments->add(createSourceArgument(
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                parameter.type,
                *function
            ));
        } else if (argumentType == context->getRuntime()->getTypeManager().getPredicateType()) {
            auto argument = parsePredicateArgument(context, function, tokens);

            if (argument == nullptr) {
                return false;
            }

            arguments->add(std::move(argument));
        } else {
            auto expression = parseLogicalAndExpression(context, function, tokens, nullptr);
            if (expression == nullptr) {
                return false;
            }

            arguments->add(createExpressionArgument(
                tokens->getLineIndex(), tokens->getColumnIndex(), argumentType, std::move(expression)
            ));
        }
    }

    return true;
}

} // namespace

std::unique_ptr<Argument> parseExpressionArgument(
    CompilerContext* context,
    const Type* argumentType,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    auto expression = parseLogicalAndExpression(context, function, tokens, nullptr);

    if (expression == nullptr) {
        return nullptr;
    }

    return createExpressionArgument(
        tokens->getLineIndex(),
        tokens->getColumnIndex(),
        argumentType,
        std::move(expression)
    );
}

std::unique_ptr<Argument> parsePredicateArgument(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    const auto predicateFunctionName = context->getCompiler()->generateFunctionName("predicate", function, tokens->getLineIndex());

    auto* compiler = context->getCompiler();
    const auto predicateFunctionId = compiler->createFunction(
        context, compiler->getScriptId(function->getId()), predicateFunctionName);
    if (predicateFunctionId.isInvalid()) {
        return nullptr;
    }

    auto predicateExpression = parser::parseExpression(context, function, tokens);

    if (predicateExpression == nullptr) {
        return nullptr;
    }

    // Wrap predicate in return statement.
    auto returnStatement = std::make_unique<ReturnStatementNode>(tokens->getLineIndex(), tokens->getColumnIndex(), std::move(predicateExpression));

    // Wrap statement in statement list.
    auto functionNode = std::make_unique<FunctionNode>(tokens->getLineIndex(), tokens->getColumnIndex());
    functionNode->addStatement(std::move(returnStatement));

    // Assign statement list to function
    context->getCompiler()->setFunctionBody(predicateFunctionId, std::move(functionNode));

    auto predicateArgument = createPredicateArgument(
        tokens->getLineIndex(),
        tokens->getColumnIndex(),
        predicateFunctionId
    );

    return predicateArgument;
}

} // namespace parser

} // namespace nomad
