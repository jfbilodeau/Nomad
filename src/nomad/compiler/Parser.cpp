// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Parser.hpp>

#include <nomad/compiler/Argument.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/ExpressionSyntaxGraph.hpp>
#include <nomad/compiler/FormatStringCompiler.hpp>
#include <nomad/compiler/HubPropertyAssignmentStatement.hpp>
#include <nomad/compiler/InlineCallbackArgument.hpp>
#include <nomad/compiler/NativeDeclaration.hpp>
#include <nomad/compiler/StatementParsers.hpp>
#include <nomad/compiler/SyntaxTree.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/compiler/statements/ReturnStatement.hpp>

#include <nomad/script/FunctionResolution.hpp>

#include <nomad/system/String.hpp>

#include <algorithm>
#include <optional>

namespace nomad {

namespace parser {

namespace {

const Type* parseTypeName(
    CompilerContext* context,
    Tokenizer* tokens,
    const NomadIndex depth,
    NomadString name = {}
) {
    if (depth >= 64) {
        context->addError("Type nesting exceeds the maximum depth of 64", tokens);
        return nullptr;
    }
    if (name.empty() && !tokens->nextIdentifier(name)) {
        return nullptr;
    }
    auto* runtime = context->getRuntime();
    const auto argumentCount = runtime->getTypeManager().getParameterizedTypeArgumentCount(name);
    if (tokens->is("<")) {
        tokens->next();
        if (!argumentCount) {
            context->addError("Unknown parameterized type '" + name + "'", tokens);
            return nullptr;
        }
        std::vector<const Type*> arguments;
        while (!tokens->is(">")) {
            if (tokens->endOfLine()) {
                context->addError("Expected '>' to close type arguments for '" + name + "'", tokens);
                return nullptr;
            }
            const auto* argument = parseTypeName(context, tokens, depth + 1);
            if (argument == nullptr) {
                return nullptr;
            }
            if (argument->isVoid() || argument->isInternal() || argument->isStruct()) {
                context->addError("Invalid type argument '" + argument->getTypeName() + "' for '" + name + "'", tokens);
                return nullptr;
            }
            arguments.push_back(argument);
        }
        tokens->next();
        if (arguments.size() != *argumentCount) {
            context->addError(
                "Parameterized type '" + name + "' expects " + std::to_string(*argumentCount) +
                " type arguments, got " + std::to_string(arguments.size()), tokens
            );
            return nullptr;
        }
        const auto* type = runtime->getTypeManager().getParameterizedType(name, arguments);
        if (type == nullptr) {
            context->addError("Cannot resolve parameterized type '" + name + "'", tokens);
        }
        return type;
    }
    if (argumentCount) {
        context->addError("Type arguments required for parameterized type '" + name + "'", tokens);
        return nullptr;
    }
    const auto sourceName = context->getSourceName().empty() ? tokens->getSourceName() : context->getSourceName();
    const auto registeredName = runtime->resolveDeclarationName(name, sourceName);
    const auto* type = runtime->getTypeByName(registeredName);
    if (type == nullptr) {
        context->addError("Unknown type '" + name + "' for parameter", tokens);
    } else if (type->isInternal()) {
        context->addError("Internal type '" + name + "' cannot be used for parameter", tokens);
        return nullptr;
    } else if (const auto* inaccessible = runtime->getInaccessibleType(type, sourceName)) {
        context->addError("Cannot access private type '" + runtime->getDeclarationName(inaccessible->getTypeName()) + "'", tokens);

        return nullptr;
    }
    return type;
}

} // namespace

const Type* parseType(CompilerContext* context, Tokenizer* tokens) {
    return parseTypeName(context, tokens, 0);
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

using ParseExpressionSyntaxFunction = ExpressionSyntaxId (*)(
    CompilerContext*, 
    ScriptCallableBase*, 
    Tokenizer*,
    ExpressionSyntaxGraph&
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
};

bool parseArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<ParameterSyntax>& syntax,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments,
    bool allowOmittedArguments
);

bool parseCallableArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<Parameter>& parameters,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments,
    bool allowOmittedArguments = false
);
bool parseCallableArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Callable& callable,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments,
    bool allowOmittedArguments = false
);
bool parseCallableArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<const Callable*>& candidates,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments,
    bool allowOmittedArguments = false
);
std::optional<ExpressionSyntaxArgument> parseExpressionArgumentSyntax(
    CompilerContext* context,
    const Type* type,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
);

ExpressionSyntaxId parseLogicalAndSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseLogicalOrSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseRelationalSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseBitwiseAndSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseBitwiseXorSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseBitwiseOrSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseTermSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseProductSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseUnarySyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parsePostfixSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseNewSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parsePrimarySyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&
);
ExpressionSyntaxId parseFunctionCallSyntax(
    CompilerContext*,
    ScriptCallableBase*,
    Tokenizer*,
    ExpressionSyntaxGraph&,
    const NomadString&,
    TokenCursor
);

std::optional<MemberNameParts> splitMemberName(const NomadString& name) {
    const auto separator = name.rfind('.');
    if (separator == NomadString::npos || separator == 0 || separator + 1 >= name.size()) {
        return std::nullopt;
    }

    auto member = name.substr(separator + 1);
    return MemberNameParts{name.substr(0, separator), std::move(member)};
}

ExpressionSyntaxId createQualifiedReceiverSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    ExpressionSyntaxGraph& graph,
    const NomadString& name,
    NomadIndex line,
    NomadIndex column,
    TokenCursor begin,
    TokenCursor end
);

bool parseNativeMemberArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadString& memberName,
    const Type* receiverType,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments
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
        return parseCallableArgumentSyntax(context, function, tokens, candidates, graph, arguments, true);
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
    return parseCallableArgumentSyntax(context, function, tokens, signature->parameters, graph, arguments);
}

ExpressionSyntaxId createNativeMemberSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph,
    NomadString qualifiedName,
    NomadString memberName,
    const ExpressionSyntaxId receiver,
    const bool parseArguments,
    const NomadIndex line,
    const NomadIndex column
) {
    ExpressionSyntaxArguments arguments;
    const auto begin = graph.getNode(receiver).begin;
    auto end = tokens != nullptr ? tokens->getCursor() : graph.getNode(receiver).end;

    auto storedField = false;
    const Type* receiverType = nullptr;
    auto receiverSyntax = receiver;
    while (const auto* group = std::get_if<GroupExpressionSyntax>(&graph.getNode(receiverSyntax).value)) {
        receiverSyntax = group->expression;
    }

    if (const auto* identifier = std::get_if<IdentifierExpressionSyntax>(&graph.getNode(receiverSyntax).value)) {
        IdentifierDefinition definition;
        context->getCompiler()->getIdentifierDefinition(identifier->name, function, definition);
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
        if (!parseNativeMemberArgumentSyntax(context, function, tokens, memberName, receiverType, graph, arguments)) {
            return ExpressionSyntaxId::INVALID;
        }
        hasExplicitArguments = tokens->getLineIndex() != argumentLine || tokens->getColumnIndex() != argumentColumn;
        end = tokens->getCursor();
    }

    return graph.add(
        begin,
        end,
        line,
        column,
        MemberExpressionSyntax{
            std::move(qualifiedName), std::move(memberName), receiver, std::move(arguments), hasExplicitArguments
        }
    );
}

ExpressionSyntaxId createQualifiedReceiverSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    ExpressionSyntaxGraph& graph,
    const NomadString& name,
    const NomadIndex line,
    const NomadIndex column,
    const TokenCursor begin,
    const TokenCursor end
) {
    const auto* declaringType = context->getCompiler()->getDeclaringType(function);
    if (declaringType != nullptr && name == "this") {

        return graph.add(begin, end, line, column, IdentifierExpressionSyntax{name});
    }

    if (context->getCompiler()->getIdentifierType(name, function) == IdentifierType::Parameter) {
        return graph.add(begin, end, line, column, IdentifierExpressionSyntax{name});
    }

    if (declaringType == nullptr || !name.starts_with("this.")) {
        const auto registeredName = context->getCompiler()->resolveDeclarationName(name, function);
        const auto functionId = context->getRuntime()->getFunctionId(registeredName);
        if (functionId.isValid()) {
            if (!context->getRuntime()->resolveFunction(registeredName, {}).isResolved()) {
                context->addError("Function receiver '" + name + "' requires arguments");

                return ExpressionSyntaxId::INVALID;
            }

            return graph.add(begin, end, line, column, FunctionCallExpressionSyntax{name, {}});
        }

        if (context->getRuntime()->getConstantId(registeredName).isValid()) {

            return graph.add(begin, end, line, column, ConstantExpressionSyntax{name});
        }

        for (auto* scope = function; scope != nullptr;
            scope = context->getRuntime()->getScriptCallable(scope->getParentId())) {
            if (context->getCompiler()->getIdentifierType(name, scope) != IdentifierType::Unknown) {

                return graph.add(begin, end, line, column, IdentifierExpressionSyntax{name});
            }
        }

        if (context->getCompiler()->getIdentifierType(name, nullptr) != IdentifierType::Unknown) {

            return graph.add(begin, end, line, column, IdentifierExpressionSyntax{name});
        }
    }

    const auto parts = splitMemberName(name);
    if (!parts) {
        return graph.add(begin, end, line, column, IdentifierExpressionSyntax{name});
    }

    if (const auto* type = context->getCompiler()->getTypeQualifier(parts->receiver, function)) {
        return graph.add(
            begin,
            end,
            line,
            column,
            MemberExpressionSyntax{name, parts->member, type, {}, false}
        );
    }

    const auto receiver = createQualifiedReceiverSyntax(
        context,
        function,
        graph,
        parts->receiver,
        line,
        column,
        begin,
        end
    );
    if (receiver.isInvalid()) {
        return ExpressionSyntaxId::INVALID;
    }

    return createNativeMemberSyntax(
        context,
        function,
        nullptr,
        graph,
        name,
        parts->member,
        receiver,
        false,
        line,
        column
    );
}

std::unique_ptr<Expression> createQualifiedReceiverExpression(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadString& name,
    const NomadIndex line,
    const NomadIndex column,
    const TokenCursor begin
) {
    ExpressionSyntaxGraph graph(*tokens);
    const auto receiver = createQualifiedReceiverSyntax(
        context,
        function,
        graph,
        name,
        line,
        column,
        begin,
        {begin.lineIndex, begin.tokenIndex + 1}
    );

    return receiver.isValid() ? graph.lower(receiver) : nullptr;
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
    if (compiler->getDeclaringType(function) != nullptr && name.starts_with("this.")) {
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

ExpressionSyntaxId parseBinaryOperatorSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph,
    const std::vector<BinaryOperator>& operators,
    const ParseExpressionSyntaxFunction nextParse
) {
    const auto begin = tokens->getCursor();
    auto expression = nextParse(context, function, tokens, graph);

    if (expression.isInvalid()) {
        return ExpressionSyntaxId::INVALID;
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

            const auto right = nextParse(context, function, tokens, graph);

            if (right.isInvalid()) {
                return ExpressionSyntaxId::INVALID;
            }

            expression = graph.add(
                begin,
                tokens->getCursor(),
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                BinaryExpressionSyntax{op, expression, right}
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
    const FunctionType* callbackType)
{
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

        const auto declarationLine = tokens->getLineIndex();
        auto parametersParsed = parseCallbackFunParameters(context, callbackFunction, tokens, callbackType);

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

std::optional<ExpressionSyntaxArgument> parseCallbackArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const FunctionType* callbackType,
    ExpressionSyntaxGraph& graph
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    if (!tokens->is("fun") && !tokens->is("then") && isCallbackValue(context, function, tokens)) {
        return parseExpressionArgumentSyntax(context, callbackType, function, tokens, graph);
    }

    const auto functionId = parseCallbackParameter(context, function, tokens, callbackType);
    if (functionId.isInvalid()) {
        return std::nullopt;
    }

    return ExpressionSyntaxArgument{
        line, column, callbackType, createCallbackArgument(line, column, callbackType, functionId)
    };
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
    ExpressionSyntaxGraph graph(*tokens);
    const auto expression = parseExpressionSyntax(context, function, tokens, graph);

    return expression.isValid() ? graph.lower(expression) : nullptr;
}

ExpressionSyntaxId parseExpressionSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    return parseLogicalAndSyntax(context, function, tokens, graph);
}

namespace {

ExpressionSyntaxId parseLogicalAndSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    return parseBinaryOperatorSyntax(
        context,
        function,
        tokens,
        graph,
        {BinaryOperator::AndAnd},
        &parseLogicalOrSyntax
    );
}


ExpressionSyntaxId parseLogicalOrSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    return parseBinaryOperatorSyntax(
        context,
        function,
        tokens,
        graph,
        {BinaryOperator::PipePipe},
        &parseRelationalSyntax
    );
}

ExpressionSyntaxId parseRelationalSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    return parseBinaryOperatorSyntax(
        context,
        function,
        tokens,
        graph,
        {
            BinaryOperator::EqualEqual,
            BinaryOperator::BangEqual,
            BinaryOperator::LessThan,
            BinaryOperator::LessThanEqual,
            BinaryOperator::GreaterThan,
            BinaryOperator::GreaterThanEqual,
        },
        &parseBitwiseAndSyntax
    );
}

ExpressionSyntaxId parseBitwiseAndSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    return parseBinaryOperatorSyntax(
        context,
        function,
        tokens,
        graph,
        {
            BinaryOperator::And,
        },
        &parseBitwiseXorSyntax
    );
}

ExpressionSyntaxId parseBitwiseXorSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    return parseBinaryOperatorSyntax(
        context,
        function,
        tokens,
        graph,
        {
            BinaryOperator::Caret,
        },
        &parseBitwiseOrSyntax
    );
}

ExpressionSyntaxId parseBitwiseOrSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    return parseBinaryOperatorSyntax(
        context,
        function,
        tokens,
        graph,
        {
            BinaryOperator::Pipe,
        },
        &parseTermSyntax
    );
}

ExpressionSyntaxId parseTermSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    return parseBinaryOperatorSyntax(
        context,
        function,
        tokens,
        graph,
        {
            BinaryOperator::Plus,
            BinaryOperator::Minus,
        },
        &parseProductSyntax
    );
}

ExpressionSyntaxId parseProductSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    return parseBinaryOperatorSyntax(
        context,
        function,
        tokens,
        graph,
        {BinaryOperator::Star, BinaryOperator::Slash, BinaryOperator::Percent},
        &parseUnarySyntax
    );
}

ExpressionSyntaxId parseUnarySyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    if (tokens->endOfLine()) {
        context->addError("Unexpected end of line", tokens);

        return ExpressionSyntaxId::INVALID;
    }

    const auto begin = tokens->getCursor();
    auto token = tokens->currentToken();

    if (token.type == TokenType::Operator && token.textValue == "$") {
        const auto line = tokens->getLineIndex();
        tokens->next();
        const auto expression = parseUnarySyntax(context, function, tokens, graph);
        if (expression.isInvalid()) {
            return ExpressionSyntaxId::INVALID;
        }

        return graph.add(
            begin,
            tokens->getCursor(),
            line,
            token.column,
            DynamicFormatExpressionSyntax{expression}
        );
    }

    auto op = getUnaryOperator(token.textValue);

    if (op == UnaryOperator::Unknown) {
        return parsePostfixSyntax(context, function, tokens, graph);
    }

    tokens->next();

    const auto expression = parseUnarySyntax(context, function, tokens, graph);
    if (expression.isInvalid()) {
        return ExpressionSyntaxId::INVALID;
    }

    return graph.add(
        begin,
        tokens->getCursor(),
        tokens->getLineIndex(),
        tokens->getColumnIndex(),
        UnaryExpressionSyntax{op, expression}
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

ExpressionSyntaxId parseNewSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    const auto begin = tokens->getCursor();
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    if (!tokens->expect("new")) {
        return ExpressionSyntaxId::INVALID;
    }
    if (tokens->endOfLine()) {
        context->addError("Expected constructor name after 'new'", tokens);
        return ExpressionSyntaxId::INVALID;
    }
    auto* runtime = context->getRuntime();
    NomadString constructorName = tokens->currentToken().textValue;
    if (const auto count = runtime->getTypeManager().getParameterizedConstructorArgumentCount(constructorName)) {
        tokens->next();
        if (!tokens->expect("<")) {
            return ExpressionSyntaxId::INVALID;
        }
        std::vector<const Type*> typeArguments;
        while (!tokens->endOfLine() && !tokens->is(">")) {
            const auto* argument = parseType(context, tokens);
            if (argument == nullptr) {
                return ExpressionSyntaxId::INVALID;
            }
            if (argument->isStruct()) {
                context->addError("Struct type argument '" + argument->getTypeName() +
                    "' is not supported for constructor '" + constructorName + "'", tokens);
                return ExpressionSyntaxId::INVALID;
            }
            typeArguments.push_back(argument);
        }
        if (!tokens->expect(">")) {
            return ExpressionSyntaxId::INVALID;
        }
        if (typeArguments.size() != *count) {
            context->addError("Incorrect number of constructor type arguments for '" + constructorName + "'", tokens);
            return ExpressionSyntaxId::INVALID;
        }
        constructorName = runtime->getTypeManager().getParameterizedConstructorName(constructorName, typeArguments);
        if (constructorName.empty()) {
            context->addError("Cannot resolve parameterized constructor", tokens);
            return ExpressionSyntaxId::INVALID;
        }
    } else if (runtime->getTypeManager().getParameterizedTypeArgumentCount(constructorName)) {
        tokens->next();
        if (!tokens->is("<")) {
            const auto signature = runtime->getTypeManager().getConstructorTemplate(constructorName);
            if (!signature) {
                context->addError("Constructor '" + constructorName +
                    "' requires explicit type arguments: no inference signature is registered", tokens);
                return ExpressionSyntaxId::INVALID;
            }
            std::vector<Parameter> parameters;
            parameters.reserve(signature->size());
            for (const auto& parameter : *signature) {
                const auto* concreteType = std::get_if<const Type*>(&parameter.type);
                parameters.push_back(defParameter(
                    parameter.name, concreteType != nullptr ? *concreteType : nullptr, parameter.doc
                ));
            }
            ExpressionSyntaxArguments arguments;
            if (!parseCallableArgumentSyntax(context, function, tokens, parameters, graph, arguments)) {
                return ExpressionSyntaxId::INVALID;
            }

            return graph.add(
                begin,
                tokens->getCursor(),
                line,
                column,
                ConstructorExpressionSyntax{constructorName, nullptr, std::move(arguments)}
            );
        }
        const auto* type = parseTypeName(context, tokens, 0, constructorName);
        if (type == nullptr) {
            return ExpressionSyntaxId::INVALID;
        }
        constructorName = type->getTypeName();
    } else {
        NomadString sourceName;
        if (!tokens->nextIdentifier(sourceName)) {
            return ExpressionSyntaxId::INVALID;
        }

        constructorName = context->getCompiler()->resolveDeclarationName(constructorName, function);
    }
    std::vector<const Callable*> candidates;
    const auto* classType = runtime->getTypeByName(constructorName);
    if (const auto* composite = classType != nullptr ? classType->asCompositeType() : nullptr) {
        for (const auto* constructor : composite->getConstructors()) {
            candidates.push_back(constructor);
        }
    }
    if (candidates.empty()) {
        context->addError("No registered constructor named '" + constructorName + "'", tokens);
        return ExpressionSyntaxId::INVALID;
    }

    ExpressionSyntaxArguments arguments;
    if (!parseCallableArgumentSyntax(context, function, tokens, candidates, graph, arguments, true)) {
        return ExpressionSyntaxId::INVALID;
    }

    return graph.add(
        begin,
        tokens->getCursor(),
        line,
        column,
        ConstructorExpressionSyntax{constructorName, classType, std::move(arguments)}
    );
}

ExpressionSyntaxId parsePostfixSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    const auto begin = tokens->getCursor();
    auto expression = ExpressionSyntaxId::INVALID;

    if (tokens->is(TokenType::Operator) && tokens->is("(")) {
        tokens->next();
        expression = parseExpressionSyntax(context, function, tokens, graph);

        if (expression.isInvalid() || !tokens->expect(")")) {
            return ExpressionSyntaxId::INVALID;
        }

        expression = graph.add(
            begin,
            tokens->getCursor(),
            graph.getNode(expression).line,
            graph.getNode(expression).column,
            GroupExpressionSyntax{expression}
        );
    } else if ((tokens->is(TokenType::Identifier) || tokens->is(TokenType::Keyword)) && tokens->is("new")) {
        expression = parseNewSyntax(context, function, tokens, graph);
        if (expression.isInvalid()) {
            return ExpressionSyntaxId::INVALID;
        }
    } else {
        expression = parsePrimarySyntax(context, function, tokens, graph);
        if (expression.isInvalid()) {
            return ExpressionSyntaxId::INVALID;
        }
    }

    while (tokens->is(TokenType::Operator) && (tokens->is(".") || tokens->is("["))) {
        if (tokens->is("[")) {
            const auto line = tokens->getLineIndex();
            const auto column = tokens->getColumnIndex();
            tokens->next();
            if (tokens->is(TokenType::Operator) && tokens->is("]")) {
                context->addError("Indexer requires at least one index", tokens);
                return ExpressionSyntaxId::INVALID;
            }
            std::vector<ExpressionSyntaxId> indexes;
            while (!tokens->endOfLine() && (!tokens->is(TokenType::Operator) || !tokens->is("]"))) {
                const auto index = parseExpressionSyntax(context, function, tokens, graph);
                if (index.isInvalid()) {
                    return ExpressionSyntaxId::INVALID;
                }

                indexes.push_back(index);
            }
            if (!tokens->is(TokenType::Operator) || !tokens->is("]")) {
                context->addError("Expected ']' after index expressions", tokens);
                return ExpressionSyntaxId::INVALID;
            }
            tokens->next();
            expression = graph.add(
                begin,
                tokens->getCursor(),
                line,
                column,
                IndexerExpressionSyntax{expression, std::move(indexes)}
            );
            continue;
        }
        tokens->next();

        NomadString memberPath;
        if (!tokens->nextIdentifier(memberPath)) {
            return ExpressionSyntaxId::INVALID;
        }

        NomadIndex start = 0;
        while (start < memberPath.size()) {
            const auto separator = memberPath.find('.', start);
            const auto isLast = separator == NomadString::npos;
            auto memberName = memberPath.substr(start, isLast ? NomadString::npos : separator - start);

            expression = createNativeMemberSyntax(
                context,
                function,
                tokens,
                graph,
                memberName,
                memberName,
                expression,
                isLast,
                tokens->getLineIndex(),
                tokens->getColumnIndex()
            );
            if (expression.isInvalid()) {
                return ExpressionSyntaxId::INVALID;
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
    ExpressionSyntaxGraph graph(*tokens);
    const auto expression = parseNewSyntax(context, function, tokens, graph);

    return expression.isValid() ? graph.lower(expression, parent) : nullptr;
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
            createQualifiedReceiverExpression(context, function, tokens, memberParts->receiver, line, column, begin);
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

ExpressionSyntaxId parsePrimarySyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    if (tokens->endOfLine()) {
        context->addError("Unexpected end of line", tokens);

        return ExpressionSyntaxId::INVALID;
    }

    const auto begin = tokens->getCursor();
    auto token = tokens->next();

    if (token.type == TokenType::FormatString) {
        auto expression = std::make_unique<FormatStringLiteral>(
            nullptr,
            tokens->getLineIndex(),
            token.column,
            token.textValue
        );
        const auto offset = token.column - 1;
        const auto& sourceLine = tokens->getLine();
        const auto end = findFormatStringLiteralEnd(sourceLine, offset);
        if (!end) {
            const auto line = expression->getLine();
            const auto column = expression->getColumn();

            return graph.add(
                begin,
                tokens->getCursor(),
                line,
                column,
                FormatExpressionSyntax{std::move(expression)}
            );
        }
        if (context->getMode() == CompilerMode::Script && function != nullptr) {
            context->getCompiler()->deferFormatString(expression.get(), function->getId(),
                sourceLine.substr(offset + 2, *end - offset - 2), context->getHub(), context->isHubInitializer());
        }
        const auto line = expression->getLine();
        const auto column = expression->getColumn();

        return graph.add(
            begin,
            tokens->getCursor(),
            line,
            column,
            FormatExpressionSyntax{std::move(expression)}
        );
    }

    if (token.type == TokenType::String) {
        return graph.add(
            begin,
            tokens->getCursor(),
            tokens->getLineIndex(),
            tokens->getColumnIndex(),
            StringExpressionSyntax{token.textValue}
        );
    }

    if (token.type == TokenType::Integer) {
        return graph.add(
            begin,
            tokens->getCursor(),
            tokens->getLineIndex(),
            tokens->getColumnIndex(),
            IntegerExpressionSyntax{token.integerValue}
        );
    }

    if (token.type == TokenType::Float) {
        return graph.add(
            begin,
            tokens->getCursor(),
            tokens->getLineIndex(),
            tokens->getColumnIndex(),
            FloatExpressionSyntax{token.floatValue}
        );
    }

    // auto& identifier = token.textValue;

    if (token.type == TokenType::Identifier) {
        if (
            (context->getCompiler()->getDeclaringType(function) != nullptr && token.textValue == "this") ||
            context->getCompiler()->getIdentifierType(token.textValue, function) == IdentifierType::Parameter
        ) {
            return graph.add(
                begin,
                tokens->getCursor(),
                tokens->getLineIndex(),
                token.column,
                IdentifierExpressionSyntax{token.textValue}
            );
        }
        const auto memberCandidate = isNativeMemberCandidate(context->getCompiler(), function, token.textValue);
        const auto registeredName = context->getCompiler()->resolveDeclarationName(token.textValue, function);
        const auto functionId = context->getRuntime()->getFunctionId(registeredName);

        if (functionId.isValid() && !memberCandidate) {
            return parseFunctionCallSyntax(context, function, tokens, graph, token.textValue, begin);
        }

        // Constant?
        const auto constantId = context->getRuntime()->getConstantId(registeredName);

        if (constantId.isValid() && !memberCandidate) {
            return graph.add(
                begin,
                tokens->getCursor(),
                tokens->getLineIndex(), 
                tokens->getColumnIndex(),
                ConstantExpressionSyntax{token.textValue}
            );
        }

        if (memberCandidate) {
            const auto memberParts = splitMemberName(token.textValue);

            if (memberParts) {
                if (const auto* type = context->getCompiler()->getTypeQualifier(memberParts->receiver, function)) {
                    ExpressionSyntaxArguments arguments;

                    if (!parseNativeMemberArgumentSyntax(
                        context,
                        function,
                        tokens,
                        memberParts->member,
                        type,
                        graph,
                        arguments
                    )) {
                        return ExpressionSyntaxId::INVALID;
                    }

                    return graph.add(
                        begin,
                        tokens->getCursor(),
                        tokens->getLineIndex(), 
                        token.column, 
                        MemberExpressionSyntax{
                            token.textValue, memberParts->member, type, std::move(arguments), true
                        }
                    );
                }

                const auto receiver = createQualifiedReceiverSyntax(
                    context,
                    function,
                    graph,
                    memberParts->receiver,
                    tokens->getLineIndex(),
                    tokens->getColumnIndex(),
                    begin,
                    tokens->getCursor()
                );
                if (receiver.isInvalid()) {
                    return ExpressionSyntaxId::INVALID;
                }

                return createNativeMemberSyntax(
                    context,
                    function,
                    tokens,
                    graph,
                    token.textValue,
                    memberParts->member,
                    receiver,
                    true,
                    tokens->getLineIndex(),
                    tokens->getColumnIndex()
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
                return ExpressionSyntaxId::INVALID;
            }
        }

        // Identifier
        return graph.add(
            begin,
            tokens->getCursor(),
            tokens->getLineIndex(),
            tokens->getColumnIndex(),
            IdentifierExpressionSyntax{token.textValue}
        );
    }

    context->addError("Unexpected token '" + token.textValue + "'", tokens);

    return ExpressionSyntaxId::INVALID;
}

ExpressionSyntaxId parseFunctionCallSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph,
    const NomadString& functionName,
    const TokenCursor begin
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();

    const auto functionId = context->getRuntime()->getFunctionId(
        context->getCompiler()->resolveDeclarationName(functionName, function)
    );
    const auto* targetFunction = context->getRuntime()->getFunction(functionId);

    if (targetFunction == nullptr) {
        context->addError("Unknown function '" + functionName + "'", tokens);
        return ExpressionSyntaxId::INVALID;
    }

    ExpressionSyntaxArguments arguments;
    if (!parseCallableArgumentSyntax(context, function, tokens, *targetFunction, graph, arguments)) {
        return ExpressionSyntaxId::INVALID;
    }

    return graph.add(
        begin,
        tokens->getCursor(),
        line,
        column,
        FunctionCallExpressionSyntax{functionName, std::move(arguments)}
    );
}

// Returns false on error.
bool parseEventDispatch(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments
) {
    NomadString eventName;

    if (!tokens->nextIdentifier(eventName)) {
        return false;
    }

    const auto eventId = context->getRuntime()->getDelegateId(eventName);

    if (eventId.isInvalid()) {
        context->addError("Unknown event name '" + eventName + "'", tokens);

        return false;
    }

    const auto* event = context->getRuntime()->getDelegateDefinition(eventId);

    if (!event) {
        context->getCompiler()->reportInternalError("Unknown event declaration '" + eventName + "'");
    }

    auto eventArgument = createDelegateDispatchArgument(
        tokens->getLineIndex(),
        tokens->getColumnIndex(),
        context->getRuntime()->getDelegateDispatchType(),
        *event
    );

    arguments.push_back({0, 0, nullptr, std::move(eventArgument)});

    for (auto& eventParameter: event->parameters) {
        const auto eventParameterType = context->getRuntime()->getType(eventParameter.typeId);

        if (!eventParameterType) {
            context->getCompiler()->reportInternalError("Invalid type id in event: " + toString(eventParameter.typeId.id) + " (" + eventParameter.typeName + ")");
        }

        const auto expression = parseExpressionSyntax(context, function, tokens, graph);

        if (expression.isInvalid()) {
            return false;
        }

        arguments.push_back({
            tokens->getLineIndex(),
            tokens->getColumnIndex(),
            *eventParameterType,
            expression
        });
    }

    return true;
}

bool parseCallableArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Callable& callable,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments,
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

    return parseCallableArgumentSyntax(
        context,
        function,
        tokens,
        candidates,
        graph,
        arguments,
        allowOmittedArguments
    );
}

bool parseCallableArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<Parameter>& parameters,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments,
    const bool allowOmittedArguments
) {
    std::vector<ParameterSyntax> syntax;
    for (const auto& parameter : parameters) {
        syntax.push_back({parameter});
    }

    return parseArgumentSyntax(context, function, tokens, syntax, graph, arguments, allowOmittedArguments);
}

bool parseCallableArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<const Callable*>& candidates,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments,
    const bool allowOmittedArguments
) {
    if (candidates.size() == 1) {
        return parseCallableArgumentSyntax(
            context,
            function,
            tokens,
            candidates.front()->getParameters(),
            graph,
            arguments,
            allowOmittedArguments
        );
    }

    auto parameterCount = NomadIndex{0};
    auto allowOmitted = allowOmittedArguments;
    for (const auto* candidate : candidates) {
        parameterCount = std::max(parameterCount, candidate->getParameterCount());
        allowOmitted = allowOmitted || candidate->getParameterCount() != candidates.front()->getParameterCount();
    }

    std::vector<ParameterSyntax> syntax;
    auto* runtime = context->getRuntime();
    for (auto index = NomadIndex{0}; index < parameterCount; ++index) {
        const Parameter* first = nullptr;
        auto value = false;
        auto callback = false;
        auto callbackMayEndCall = false;
        auto sameType = true;
        for (const auto* candidate : candidates) {
            if (index >= candidate->getParameterCount()) {
                continue;
            }

            const auto& parameter = candidate->getParameters()[index];
            if (first == nullptr) {
                first = &parameter;
            } else {
                sameType = sameType && first->type == parameter.type;
            }

            const auto shape = runtime->getParameterShape(parameter.type);
            value = value || shape == ParameterShape::Value;
            callback = callback || (shape == ParameterShape::Callback && parameter.type->asCallback() != nullptr);
            callbackMayEndCall = callbackMayEndCall ||
                (shape == ParameterShape::Callback && index + 1 == candidate->getParameterCount());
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

        syntax.push_back({std::move(parameter), callback, value, callbackMayEndCall});
    }

    return parseArgumentSyntax(context, function, tokens, syntax, graph, arguments, allowOmitted);
}

bool parseArgumentSyntax(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<ParameterSyntax>& syntax,
    ExpressionSyntaxGraph& graph,
    ExpressionSyntaxArguments& arguments,
    const bool allowOmittedArguments
) {
    const auto* runtime = context->getRuntime();
    auto omitRemainingArguments = false;

    for (NomadIndex i = 0; i < syntax.size(); ++i) {
        const auto& parameter = syntax[i].parameter;
        const auto parameterShape = runtime->getParameterShape(parameter.type);

        // Hidden source parameters are supplied by the compiler and consume no tokens.
        const auto isSourceParameter =
            parameterShape == ParameterShape::SourceFile ||
            parameterShape == ParameterShape::SourceFunction ||
            parameterShape == ParameterShape::SourceLine;

        // Overloads with fewer parameters leave the trailing script-supplied arguments out.
        if (allowOmittedArguments && !isSourceParameter &&
            (omitRemainingArguments || !isArgumentStart(tokens))) {
            omitRemainingArguments = true;
            continue;
        }

        if (!isSourceParameter && (tokens->endOfLine() || (parameter.type == nullptr && !isArgumentStart(tokens)))) {
            const auto typeName = parameter.type != nullptr ? ":" + parameter.type->getTypeName() : "";
            context->addError("Expected arguments for `" + parameter.name + typeName + "`", tokens);

            return false;
        }

        const auto argumentType = parameter.type;

        if (syntax[i].contextualCallback) {
            const auto line = tokens->getLineIndex();
            const auto column = tokens->getColumnIndex();
            if (tokens->is("fun") || tokens->is("then")) {
                if (tokens->is("then") && !syntax[i].callbackMayEndCall) {
                    context->addError("`then` callback must be the last argument", tokens);

                    return false;
                }

                const auto id = parseCallbackParameter(context, function, tokens, nullptr);
                if (id.isInvalid()) {
                    return false;
                }

                arguments.push_back({line, column, nullptr, std::make_unique<InlineCallbackArgument>(line, column, id)});
            } else if (!isCallbackValue(context, function, tokens)) {
                const auto index = tokens->getTokenIndex();
                const auto compoundValue = syntax[i].valueAlternative && index + 1 < tokens->getTokenCount() &&
                    tokens->getTokenTypeAt(index + 1) == TokenType::Operator &&
                    getBinaryOperator(tokens->getTokenAt(index + 1)) != BinaryOperator::Unknown;
                if (compoundValue) {
                    auto argument = parseExpressionArgumentSyntax(context, nullptr, function, tokens, graph);
                    if (!argument) {
                        return false;
                    }

                    arguments.push_back(std::move(*argument));
                } else {
                    const auto begin = tokens->getCursor();
                    const auto name = tokens->next().textValue;
                    auto value = ExpressionSyntaxId::INVALID;
                    std::vector<CallableId> named;
                    runtime->getFunctionIds(context->getCompiler()->resolveDeclarationName(name, function), named);
                    for (const auto id : named) {
                        const auto* candidate = runtime->getFunction(id);
                        const auto supplied = std::ranges::all_of(candidate->getParameters(), [&](const auto& parameter) {
                            const auto shape = runtime->getParameterShape(parameter.type);

                            return shape == ParameterShape::SourceFile ||
                                shape == ParameterShape::SourceFunction || shape == ParameterShape::SourceLine;
                        });
                        if (!supplied) {
                            continue;
                        }

                        ExpressionSyntaxArguments valueArguments;
                        if (!parseCallableArgumentSyntax(
                            context,
                            function,
                            tokens,
                            candidate->getParameters(),
                            graph,
                            valueArguments
                        )) {
                            return false;
                        }

                        value = graph.add(
                            begin,
                            tokens->getCursor(),
                            line,
                            column,
                            FunctionCallExpressionSyntax{name, std::move(valueArguments)}
                        );
                        break;
                    }

                    arguments.push_back({line, column, nullptr, NamedCallableSyntaxArgument{name, value}});
                }
            } else {
                auto argument = parseExpressionArgumentSyntax(context, nullptr, function, tokens, graph);
                if (!argument) {
                    return false;
                }

                arguments.push_back(std::move(*argument));
            }
        } else if (parameterShape == ParameterShape::SourceFile) {
            auto argument = createFileNameArgument(
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                parameter.type,
                function->getPath()
            );

            arguments.push_back({0, 0, nullptr, std::move(argument)});
        } else if (parameterShape == ParameterShape::SourceFunction) {
            auto argument = createFunctionNameArgument(
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                parameter.type,
                function->getQualifiedName()
            );
            arguments.push_back({0, 0, nullptr, std::move(argument)});
        } else if (parameterShape == ParameterShape::SourceLine) {
            auto argument = createLineNumberArgument(
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                parameter.type
            );
            arguments.push_back({0, 0, nullptr, std::move(argument)});
        } else if (parameterShape == ParameterShape::EventDispatch) {
            if (!parseEventDispatch(context, function, tokens, graph, arguments)) {
                return false;
            }
        } else if (parameterShape == ParameterShape::EventCallback) {
            NomadString eventName;

            if (!tokens->nextIdentifier(eventName)) {
                return false;
            }

            const auto eventId = context->getRuntime()->getDelegateId(eventName);

            if (eventId.isInvalid()) {
                context->addError("Unknown event name '" + eventName + "'", tokens);

                return false;
            }

            const auto* event = context->getRuntime()->getDelegateDefinition(eventId);

            if (!event) {
                context->getCompiler()->reportInternalError("Unknown event declaration '" + eventName + "'");
            }

            auto callback = parseCallbackArgumentSyntax(context, function, tokens, event->callbackType, graph);

            if (!callback) {
                return false;
            }

            arguments.push_back({
                tokens->getLineIndex(),
                tokens->getColumnIndex(),
                context->getRuntime()->getDelegateCallbackType(),
                DelegateCallbackSyntaxArgument{
                    eventId, std::make_unique<ExpressionSyntaxArgument>(std::move(*callback))
                }
            });

        } else if (parameterShape == ParameterShape::Callback) {
            const auto* callbackType = argumentType->asCallback();

            if (tokens->is("then") && i + 1 < syntax.size()) {
                context->addError("`then` callback must be the last argument", tokens);

                return false;
            }

            auto argument = parseCallbackArgumentSyntax(context, function, tokens, callbackType, graph);
            if (!argument) {
                return false;
            }

            arguments.push_back(std::move(*argument));
        } else if (argumentType == context->getRuntime()->getTypeManager().getPredicateType()) {
            auto argument = parsePredicateArgument(context, function, tokens);

            if (argument == nullptr) {
                return false;
            }

            arguments.push_back({0, 0, nullptr, std::move(argument)});
        } else {
            auto argument = parseExpressionArgumentSyntax(context, argumentType, function, tokens, graph);

            if (!argument) {
                return false;
            }

            arguments.push_back(std::move(*argument));
        }
    }

    return true;
}

std::optional<ExpressionSyntaxArgument> parseExpressionArgumentSyntax(
    CompilerContext* context,
    const Type* type,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    ExpressionSyntaxGraph& graph
) {
    const auto expression = parseExpressionSyntax(context, function, tokens, graph);
    if (expression.isInvalid()) {
        return std::nullopt;
    }

    return ExpressionSyntaxArgument{tokens->getLineIndex(), tokens->getColumnIndex(), type, expression};
}

} // namespace

bool parseCallableArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<Parameter>& parameters,
    ArgumentList* arguments,
    const bool allowOmittedArguments
) {
    ExpressionSyntaxGraph graph(*tokens);
    ExpressionSyntaxArguments syntax;
    if (!parseCallableArgumentSyntax(context, function, tokens, parameters, graph, syntax, allowOmittedArguments)) {
        return false;
    }

    auto lowered = graph.lowerArguments(std::move(syntax));
    arguments->addAll(std::move(lowered.getArguments()));

    return true;
}

bool parseCallableArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const Callable& callable,
    ArgumentList* arguments,
    const bool allowOmittedArguments
) {
    ExpressionSyntaxGraph graph(*tokens);
    ExpressionSyntaxArguments syntax;
    if (!parseCallableArgumentSyntax(context, function, tokens, callable, graph, syntax, allowOmittedArguments)) {
        return false;
    }

    auto lowered = graph.lowerArguments(std::move(syntax));
    arguments->addAll(std::move(lowered.getArguments()));

    return true;
}

bool parseCallableArguments(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const std::vector<const Callable*>& candidates,
    ArgumentList* arguments,
    const bool allowOmittedArguments
) {
    ExpressionSyntaxGraph graph(*tokens);
    ExpressionSyntaxArguments syntax;
    if (!parseCallableArgumentSyntax(context, function, tokens, candidates, graph, syntax, allowOmittedArguments)) {
        return false;
    }

    auto lowered = graph.lowerArguments(std::move(syntax));
    arguments->addAll(std::move(lowered.getArguments()));

    return true;
}

std::unique_ptr<Argument> parseExpressionArgument(
    CompilerContext* context,
    const Type* argumentType,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    auto expression = parseExpression(context, function, tokens);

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
