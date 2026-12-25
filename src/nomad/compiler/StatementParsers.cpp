// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/StatementParsers.hpp>

#include <nomad/Nomad.hpp>

#include <nomad/compiler/CallableDocumentation.hpp>
#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/ClassDeclaration.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/CompositeMemberDeclaration.hpp>
#include <nomad/compiler/NativeDeclaration.hpp>
#include <nomad/compiler/LoopStatement.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/StructDeclaration.hpp>
#include <nomad/compiler/SyntaxTree.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/interpreter/InterpreterContext.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/Runtime.hpp>

#include <nomad/system/String.hpp>

#include <algorithm>
#include <limits>

namespace nomad {

NomadString generateFunFunctionName(CompilerContext* context, ScriptCallableBase* function, NomadIndex line) {
    // Generate function name
    NomadString testFunctionName;
    auto count = 0;
    auto testId = CallableId{};

    do {
        testFunctionName = function->getQualifiedName() + "@" + toString(line) + "[" + toString(count) + "]";
        testId = context->getRuntime()->getScriptFunctionId(testFunctionName);
        count++;

        if (count > 1000) {
            // Hopefully this will never happen...
            context->getCompiler()->reportInternalError("could not generate `fun` function name");
        }
    } while (testId.isValid());

    return testFunctionName;
}

FunStatementNode::FunStatementNode(NomadIndex line, NomadIndex column, ScriptCallableBase* function, std::unique_ptr<Expression> /*ptr*/):
    Statement(line, column),
    m_function(function)
{}

void FunStatementNode::onCompile(Compiler* /*compiler*/, ScriptCallableBase* /*function*/) {
    // `fun` will be build along other functions
}

void FunStatementNode::addParameter(const NomadString& parameter_name) {
    m_parameters.push_back(parameter_name);
}

NomadIndex FunStatementNode::getParameterCount() const {
    return m_parameters.size();
}

ScriptCallableBase* FunStatementNode::getFunction() const {
    return m_function;
}

const NomadString& FunStatementNode::getFunctionName() const {
    return m_function->getQualifiedName();
}

StatementList& FunStatementNode::getBody() {
    return m_body;
}

bool FunStatementNode::usesReceiver() const {
    return m_body.usesReceiver();
}

class HubDeclaration final : public Statement {
public:
    HubDeclaration(NomadIndex line, NomadIndex column): Statement(line, column) {}
    [[nodiscard]] NomadBoolean isDeclaration() const override { return true; }
    [[nodiscard]] bool usesReceiver() const override { return m_body.usesReceiver(); }
    StatementList& getBody() { return m_body; }

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override {
        (void)m_body.resolve(context, function);
    }

private:
    StatementList m_body;
};

namespace {

bool parseHubHeader(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens, NomadString& name) {
    if (!tokens->nextIdentifier(name) || !parser::expectEndOfLine(context, function, tokens)) {
        return false;
    }
    name = context->qualifyDeclaration(name);
    if (std::ranges::count(name, '.') >= 64) {
        context->addError("Hub nesting exceeds the maximum depth of 64", tokens);
        return false;
    }
    return true;
}

bool preParseHub(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const HubMode mode,
    const bool declare
) {
    const auto declarationLine = tokens->getLineIndex();
    NomadString name;
    if (!parseHubHeader(context, function, tokens, name)) {
        return false;
    }
    if (declare) {
        auto* runtime = context->getRuntime();
        const auto id = runtime->registerHub(name, mode);
        if (id.isInvalid()) {
            context->addError("Cannot declare hub '" + name + "': invalid or conflicting name", tokens);

            return false;
        }

        if (auto documentation = getDeclarationDocumentation(*tokens, declarationLine)) {
            const auto& identity = context->getSourceIdentity().empty() ?
                tokens->getSourceName() : context->getSourceIdentity();
            if (!runtime->getMutableHub(id)->setSourceDocumentation(
                std::move(*documentation),
                identity,
                declarationLine
            )) {
                context->addError(
                    "Hub '" + name + "' documentation may only be declared once",
                    tokens->getSourceName(),
                    declarationLine,
                    1
                );

                return false;
            }
        }
    }

    context->setHub(std::move(name));

    return true;
}

bool expectOpenStatement(CompilerContext* context, Tokenizer* tokens, NomadString& statement) {
    if (tokens->is("struct")) {
        context->addError("Open structs are not supported", tokens);
        return false;
    }
    if (!tokens->is("hub") && !tokens->is("class")) {
        context->addError("Expected 'hub' or 'class' after 'open'", tokens);
        return false;
    }
    statement = tokens->next().textValue;
    return true;
}

} // namespace

bool isFunStatementBlock(const Tokenizer* tokens) {
    return !isNativeDeclaration(tokens);
}

bool isPropertyStatementBlock(const Tokenizer* tokens) {
    const auto index = tokens->getTokenAt(0) == "private" ? NomadIndex{1} : NomadIndex{0};

    return tokens->getTokenCount() == index + 2;
}

bool isIfStatementBlock(const Tokenizer* tokens) {
    for (auto index = NomadIndex{0}; index < tokens->getTokenCount(); ++index) {
        if (tokens->getTokenTypeAt(index) == TokenType::Identifier &&
            (tokens->getTokenAt(index) == "break" || tokens->getTokenAt(index) == "continue")) {
            return false;
        }
    }
    return true;
}

bool isOpenStatementBlock(const Tokenizer* tokens) {
    return tokens->getTokenCount() > 1 && tokens->getTokenTypeAt(1) == TokenType::Identifier &&
        (tokens->getTokenAt(1) == "hub" || tokens->getTokenAt(1) == "class");
}

bool preParseHubStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    return preParseHub(context, function, tokens, HubMode::Closed, phase == PreParsePhase::Declarations);
}

bool preParseOpenStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    NomadString statement;
    if (!expectOpenStatement(context, tokens, statement)) {
        return false;
    }
    if (statement == "class") {
        return preParseOpenClassStatement(context, function, tokens, phase);
    }
    return preParseHub(context, function, tokens, HubMode::Opened, phase == PreParsePhase::Declarations);
}

std::unique_ptr<Statement> parseOpenStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    NomadString statement;
    if (!expectOpenStatement(context, tokens, statement)) {
        return nullptr;
    }
    if (statement == "class") {
        return parseClassStatement(context, function, tokens);
    }
    return parseHubStatement(context, function, tokens);
}

std::unique_ptr<Statement> parseHubStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    NomadString qualifiedName;
    if (!parseHubHeader(context, function, tokens, qualifiedName)) {
        return nullptr;
    }
    if (context->currentBodyEndsAtEnd() || !context->isFunctionRoot(function)) {
        context->addError("Hubs may only be declared at script level or inside another hub", tokens);
        return nullptr;
    }
    const CompilerHubScope hubScope(*context, qualifiedName);
    auto declaration = std::make_unique<HubDeclaration>(tokens->getLineIndex(), tokens->getColumnIndex());
    while (tokens->nextLine()) {
        if (tokens->is("end")) {
            declaration->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());
            tokens->next();
            if (!parser::expectEndOfLine(context, function, tokens)) {
                return nullptr;
            }
            return declaration;
        }
        if (tokens->endOfLine()) {
            continue;
        }
        const auto variableIndex = tokens->is("private") ? NomadIndex{1} : NomadIndex{0};
        if (tokens->getTokenCount() >= variableIndex + 3 &&
            tokens->getTokenTypeAt(variableIndex) == TokenType::Identifier &&
            tokens->getTokenAt(variableIndex + 1) == "="
        ) {
            const auto line = tokens->getLineIndex();
            const auto column = tokens->getColumnIndex();
            const CompilerDeclarationScope declarationScope(*context, variableIndex != 0);

            if (variableIndex != 0) {
                tokens->next();
            }

            const auto variableName = context->getCompiler()->getDeclarationName(context, tokens->next().textValue);

            if (!tokens->expect("=")) {
                continue;
            }
            auto* compiler = context->getCompiler();
            const auto errorCount = context->getErrorCount();
            std::unique_ptr<Expression> expression;
            auto validLine = false;
            {
                const CompilerHubInitializerScope initializerScope(*context, qualifiedName);
                expression = parser::parseExpression(context, function, tokens);
                validLine = parser::expectEndOfLine(context, function, tokens);
            }

            if (expression == nullptr || !validLine || context->getErrorCount() != errorCount) {
                continue;
            }
            auto initializer = std::make_unique<HubInitializerStatement>(
                line, column, variableName, std::move(expression), function, qualifiedName
            );
            initializer->setEndSpan(line, tokens->getColumnIndex());
            compiler->registerScriptInitializer(
                context, compiler->getScriptId(function->getId()), std::move(initializer)
            );
            continue;
        }
        const auto openDeclaration = tokens->is("open") && tokens->getTokenCount() >= 2 &&
            (tokens->getTokenAt(1) == "hub" || tokens->getTokenAt(1) == "class");
        if (
            !openDeclaration && 
            !tokens->is("private") && 
            !tokens->is("class") && 
            !tokens->is("struct") && 
            !tokens->is("hub") && 
            !tokens->is("fun") && 
            !tokens->is("foreign") &&
            !tokens->is("prop") &&
            !tokens->is("const") &&
            !tokens->is("enum") && 
            !tokens->is("delegate")
        ) {
            context->addError("A hub may contain only variable, hub, class, struct, function, constant, enum, or delegate declarations", tokens);
            continue;
        }
        auto statement = parser::parseLine(context, function, tokens);
        if (statement != nullptr) {
            declaration->getBody().addStatement(std::move(statement));
        }
    }
    context->addError("Unexpected end of file in hub '" + qualifiedName + "': expected 'end'", tokens);
    return nullptr;
}

bool preParseFunStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (phase == PreParsePhase::Declarations) {
        return true;
    }

    const auto declarationLine = tokens->getLineIndex();
    NomadString funName;

    if (!tokens->nextIdentifier(funName)) {
        return false;
    }

    if (context->getRuntime()->getKeywordId(funName).isValid()) {
        context->addError("Function name '" + funName + "' is a reserved keyword", tokens);

        return false;
    }

    auto* compiler = context->getCompiler();
    if (const auto* owner = compiler->getObjectScriptClass(function)) {
        const auto privateMethod = context->consumePrivateDeclaration();
        funName = context->qualifyDeclaration(funName);
        
        if (
            funName.find('.') != NomadString::npos ||
            funName == "init" ||
            context->getRuntime()->getKeywordId(funName).isValid()
        ) {
            context->addError(
                "Object script method declarations require unqualified, non-reserved, non-constructor names", tokens
            );

            return false;
        }

        std::vector<Parameter> parameters;
        if (!parser::parseParameters(context, tokens, parameters)) {

            return false;
        }

        const auto id = context->getRuntime()->registerScriptClassMethod(
            owner->getId(),
            funName,
            std::move(parameters),
            tokens->getSourceName(),
            tokens->getSource()
        );
        if (id.isInvalid()) {
            context->addError("Cannot register object script method '" + funName + "'", tokens);

            return false;
        }

        auto* method = context->getRuntime()->getScriptCallable(id);
        method->setHub(context->getHub());
        method->setVisibility(privateMethod ? MemberVisibility::Private : MemberVisibility::Public);
        compiler->registerMemberCompilation(id, function->getId(), CompilationCallableTarget::Function);

        return parseCallableDocumentation(*context, *tokens, declarationLine, id);
    }

    const auto privateFunction = context->isPrivateDeclaration();
    funName = compiler->getDeclarationName(context, funName);
    if (context->getRuntime()->isHub(funName)) {
        context->addError("Function name '" + funName + "' is reserved by a hub", tokens);
        return false;
    }

    // Make sure name is not already in use.
    auto identifierType = parser::getIdentifierType(context->getCompiler(), funName);

    if (identifierType == IdentifierType::ContextVariable) {
        // See if the name of the context variable is used.
        const auto contextId = context->getRuntime()->getVariableContextIdByPrefix(funName);

        if (contextId.isInvalid()) {
            context->getCompiler()->reportInternalError("Unknown variable context for '" + funName + "'");
        }

        const auto variableId = context->getRuntime()->getContextVariableId(funName);

        if (variableId.isValid()) {
            log::warning("Function name '" + funName + "' is already used as a context variable name");
        }
    } else if (
        identifierType != IdentifierType::Unknown &&
        !context->getRuntime()->functionExists(funName)
    ) {
        context->addError("Function name '" + funName + "' is already used", tokens);

        return false;
    }

    std::vector<Parameter> parameters;
    if (!parser::parseParameters(context, tokens, parameters)) {
        return false;
    }

    const auto funId = compiler->createFunction(
        context,
        compiler->getScriptId(function->getId()),
        funName,
        CompilationCallableTarget::Function,
        std::move(parameters)
    );
    if (funId.isInvalid()) {
        return false;
    }

    auto fun = context->getRuntime()->getScriptCallable(funId);
    fun->setVisibility(privateFunction ? MemberVisibility::Private : MemberVisibility::Public);

    return parseCallableDocumentation(*context, *tokens, declarationLine, funId);
}

bool parseCallbackFunParameters(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens, const FunctionType* callbackType) {
    for (
        auto i = NomadIndex{0};
        callbackType != nullptr ? i < callbackType->getParameterCount() : !tokens->endOfLine();
        ++i
    ) {
        NomadString parameterName;

        if (!tokens->nextIdentifier(parameterName)) {
            return false;
        }
        if (context->getRuntime()->getKeywordId(parameterName).isValid()) {
            context->addError("Parameter name '" + parameterName + "' is a reserved keyword", tokens);
            return false;
        }

        const auto parameterType = callbackType != nullptr ? callbackType->getParameterType(toNomadId(i)) : nullptr;

        if (function->getParameterId(parameterName) != NOMAD_INVALID_ID) {
            context->addError("Parameter '" + parameterName + "' is already defined", tokens);

            return false;
        }
        function->addParameter(parameterName, parameterType, "");
    }

    NomadString error;
    if (!validateCallbackParameterOrder(function->getParameters(), error)) {
        context->addError(error, tokens);

        return false;
    }

    return true;
}

std::unique_ptr<FunctionNode> parseFunBody(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadIndex startLine,
    const bool endsAtSet
) {
    auto fun = std::make_unique<FunctionNode>(startLine, 0);

    const ParserBlockScope bodyScope(*context, function, nullptr, true, true, endsAtSet);
    const auto valid = parser::parseBlock(
        context, 
        function, 
        tokens, 
        endsAtSet ? std::vector<NomadString>{"end", "set"} : std::vector<NomadString>{"end"},
        fun->getStatements()
    );

    if (tokens->isEndOfFile()) {
        return nullptr;
    }

    fun->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());

    tokens->next();

    if (!valid) {
        return nullptr;
    }

    return fun;
}

std::unique_ptr<Statement> parsePropertyStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    if (context->getHub().empty() || context->currentBodyEndsAtEnd() || !context->isFunctionRoot(function)) {
        context->addError("Properties may only be declared inside a class, struct, or hub", tokens);

        return nullptr;
    }

    const auto visibility = context->consumePrivateDeclaration() ? MemberVisibility::Private : MemberVisibility::Public;
    auto member = parsePropertyMember(
        context, function, tokens, "Hub", visibility, tokens->getLineIndex(), tokens->getColumnIndex()
    );
    if (!member) {
        return nullptr;
    }

    const CompilerDeclarationScope declarationScope(*context, visibility == MemberVisibility::Private);
    const auto name = context->getCompiler()->getDeclarationName(context, member->getName());
    const auto* property = context->getRuntime()->getHubProperty(name);
    if (property == nullptr) {
        context->addError("Hub property '" + name + "' has no registered declaration", tokens);

        return nullptr;
    }

    if (!parsePropertyBodies(
        context,
        context->getRuntime()->getScriptCallable(property->getGetterCallableId()),
        context->getRuntime()->getScriptCallable(property->getSetterCallableId()),
        tokens,
        *member
    )) {
        return nullptr;
    }

    auto declaration = std::make_unique<PropertyDeclaration>(member->getLine(), member->getColumn(), name, property->getId());
    declaration->setEndSpan(member->getEndLine(), member->getEndColumn());

    return declaration;
}

bool preParsePropertyStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (context->getHub().empty()) {
        context->addError("Properties may only be declared inside a class, struct, or hub", tokens);

        return false;
    }

    const auto visibility = context->consumePrivateDeclaration() ? MemberVisibility::Private : MemberVisibility::Public;
    auto member = parsePropertyMember(
        context, function, tokens, "Hub", visibility, tokens->getLineIndex(), tokens->getColumnIndex()
    );
    if (!member) {
        return false;
    }

    if (phase == PreParsePhase::Declarations) {
        return true;
    }

    const CompilerDeclarationScope declarationScope(*context, visibility == MemberVisibility::Private);
    auto* compiler = context->getCompiler();
    auto* runtime = context->getRuntime();
    const auto name = compiler->getDeclarationName(context, member->getName());
    const auto id = runtime->registerScriptHubProperty(
        name, tokens->getSourceName(), tokens->getSource(), member->getSetterLine() != NOMAD_INVALID_INDEX
    );
    if (id.isInvalid()) {
        context->addError("Cannot register hub property '" + member->getName() + "'", tokens);

        return false;
    }

    auto* property = runtime->getTypeManager().getMutableProperty(id);
    if (auto documentation = getDeclarationDocumentation(*tokens, member->getLine())) {
        property->setDocumentation(std::move(*documentation));
    }

    property->setVisibility(visibility);
    property->setSetterVisibility(member->getSetterVisibility());
    auto* getter = runtime->getScriptCallable(property->getGetterCallableId());
    getter->setHub(context->getHub());
    compiler->registerMemberCompilation(getter->getId(), function->getId(), CompilationCallableTarget::PropertyGetter);
    if (property->hasSetterCallable()) {
        auto* setter = runtime->getScriptCallable(property->getSetterCallableId());
        setter->setHub(context->getHub());
        compiler->registerMemberCompilation(setter->getId(), function->getId(), CompilationCallableTarget::PropertySetter);
    }

    return true;
}

std::unique_ptr<Statement> parsePrivateStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    const CompilerDeclarationScope scope(*context, true);
    if (isNativeDeclaration(tokens)) {
        tokens->next();

        return parseNativeStatement(context, function, tokens);
    }

    if (tokens->is("class")) {
        tokens->next();

        return parseClassStatement(context, function, tokens);
    }

    if (tokens->is("struct")) {
        tokens->next();

        return parseStructStatement(context, function, tokens);
    }

    if (tokens->is("fun")) {
        tokens->next();

        return parseFunStatement(context, function, tokens);
    }

    if (tokens->is("const")) {
        tokens->next();

        return parseConstStatement(context, function, tokens);
    }
    if (tokens->is("prop")) {
        tokens->next();

        return parsePropertyStatement(context, function, tokens);
    }

    context->addError("Expected class, struct, fun, or const after 'private'", tokens);

    return nullptr;
}

bool preParsePrivateStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    const CompilerDeclarationScope scope(*context, true);
    if (isNativeDeclaration(tokens)) {
        tokens->next();

        return preParseNativeStatement(context, function, tokens, phase);
    }

    if (tokens->is("class")) {
        tokens->next();

        return preParseClassStatement(context, function, tokens, phase);
    }

    if (tokens->is("struct")) {
        tokens->next();

        return preParseStructStatement(context, function, tokens, phase);
    }

    if (tokens->is("fun")) {
        tokens->next();

        return preParseFunStatement(context, function, tokens, phase);
    }

    if (tokens->is("const")) {
        tokens->next();

        return preParseConstStatement(context, function, tokens, phase);
    }
    if (tokens->is("prop")) {
        tokens->next();

        return preParsePropertyStatement(context, function, tokens, phase);
    }

    context->addError("Expected class, struct, fun, or const after 'private'", tokens);

    return false;
}

std::unique_ptr<FunctionNode> parseThenBody(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadIndex startLine
) {
    const auto errorCount = context->getErrorCount();

    auto thenBody = std::make_unique<FunctionNode>(startLine, 0);

    const auto endsAtEnd = context->currentBodyEndsAtEnd();
    const auto endsAtSet = context->currentBodyEndsAtSet();
    const ParserBlockScope bodyScope(*context, function, nullptr, true, endsAtEnd, endsAtSet);
    while (
        !tokens->isEndOfFile() &&
        !(endsAtEnd && tokens->is("end")) &&
        !(endsAtSet && parser::isPropertySetterHeader(tokens))
    ) {
        auto statement = parser::parseLine(context, function, tokens);
        thenBody->addStatement(std::move(statement));

        if ((
            endsAtEnd && tokens->is("end")) || 
            (endsAtSet && parser::isPropertySetterHeader(tokens)
        )) {
            break;
        }
        if (!tokens->nextLine()) {
            break;
        }
    }

    thenBody->setEndSpan(tokens->getLineIndex(), 0);

    if (context->getErrorCount() != errorCount) {
        return nullptr;
    }

    return thenBody;
}

std::unique_ptr<Statement> parseFunStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    NomadString funName;

    if (!tokens->is(TokenType::Identifier)) {
        context->addError("Identifier expected", tokens);

        return nullptr;
    }

    funName = tokens->next().textValue;

    const auto declarationLine = tokens->getLineIndex();
    const auto* owner = context->getCompiler()->getObjectScriptClass(function);
    if (owner != nullptr) {
        (void)context->consumePrivateDeclaration();
        funName = context->qualifyDeclaration(funName);
    } else {
        funName = context->getCompiler()->getDeclarationName(context, funName);
    }

    std::vector<Parameter> parameters;
    if (!parser::parseParameters(context, tokens, parameters)) {
        return nullptr;
    }

    std::vector<const Type*> types;
    for (const auto& parameter : parameters) {
        types.push_back(parameter.type);
    }

    const auto resolution = owner != nullptr ?
        context->getRuntime()->resolveMethod(owner, funName, types) :
        context->getRuntime()->resolveFunction(funName, types);
    const auto funId = resolution.isResolved() ? resolution.id : CallableId::INVALID;

    // Fun is already registered by pre_parse_fun_statement
    tokens->nextLine();

    auto funFunction = context->getRuntime()->getScriptCallable(funId);

    if (funFunction == nullptr) {
        // Pre-parsing failed to register the function and already reported why.
        context->addError("Failed to get function '" + funName + "'", tokens);

        return nullptr;
    }

    auto funBody = parseFunBody(context, funFunction, tokens, declarationLine);

    if (funBody == nullptr) {
        return nullptr;
    }

    context->getCompiler()->setFunctionBody(funId, std::move(funBody));

    // Create a FunctionDeclaration node for the AST so the declaration is visible in the parsed tree.
    auto functionDecl = std::make_unique<FunctionDeclaration>(
        tokens->getLineIndex(),
        tokens->getColumnIndex(),
        funName
    );

    // Link AST node to the runtime function id for later passes/tooling
    functionDecl->setFunctionId(funId);

    return functionDecl;
}

class AssertStatement : public Statement {
public:
    AssertStatement(
        NomadIndex row,
        NomadIndex col,
        NomadString line,
        std::unique_ptr<Expression> expression,
        bool enabled
    ) :
        Statement(row, col),
        m_line(std::move(line)),
        m_expression(std::move(expression)),
        m_enabled(enabled)
    {}

    [[nodiscard]] bool usesReceiver() const override {
        return m_expression->usesReceiver();
    }

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override {
        if (!m_expression->resolve(context, function)) {
            return;
        }

        if (m_expression->getType() != context->getRuntime()->getBooleanType()) {
            reportError(context, function, "Assert expression must be a boolean expression");
        }
    }

    void onCompile(Compiler* compiler, ScriptCallableBase* function) override {
        if (!m_enabled) {
            return;
        }

        auto assert_message =
            "Assertion failed: " +
            function->getQualifiedName() +
            "[" +
            toString(getLine()) +
            "]: " +
            m_line;

        auto assertMessageId = compiler->getRuntime()->registerString(assert_message);

        m_expression->compile(compiler, function, ExpressionTarget::Result);

        compiler->addOpCode(OpCodes::op_id_load_i);
        compiler->addId(assertMessageId.id);

        compiler->addOpCode(OpCodes::op_assert);
    }

private:
    NomadString m_line;
    std::unique_ptr<Expression> m_expression;
    bool m_enabled;
};

std::unique_ptr<Statement> parseAssertStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    auto line = stringTrimCopy(tokens->getLine());

    auto expression = parser::parseExpression(context, function, tokens);

    if (expression == nullptr) {
        return nullptr;
    }

    return std::make_unique<AssertStatement>(
        tokens->getLineIndex(),
        tokens->getColumnIndex(),
        std::move(line),
        std::move(expression),
        context->getOptions().getAssertionsEnabled()
    );
}

class ConstStatement : public Statement {
public:
    ConstStatement(NomadIndex row, NomadIndex col, NomadString name, const Type* type, const RuntimeValue& value) :
        Statement(row, col),
        m_name(std::move(name)),
        m_type(type),
        m_value(value)
    {}

protected:
    void onCompile(Compiler* /*compiler*/, ScriptCallableBase* /*function*/) override {
        // Nothing to do...
    }

private:
    NomadString m_name;
    const Type* m_type;
    RuntimeValue m_value;
};

struct ConstantValue {
    ~ConstantValue() {
        if (type != nullptr) {
            type->freeValue(&value);
        }
    }

    RuntimeValue value;
    const Type* type = nullptr;
};

// The constant expression parsers below report errors to the tokenizer's context and return false on error.
bool parseConstantExpression(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant);

bool parseConstantPrimary(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant) {
    if (tokens->endOfLine()) {
        context->addError("Unexpected end of line in constant expression", tokens);

        return false;
    }

    auto& token = tokens->next();

    if (token.type == TokenType::Boolean) {
        constant.value.setBooleanValue(token.booleanValue);
        constant.type = context->getRuntime()->getBooleanType();

        return true;
    }

    if (token.type == TokenType::Integer) {
        constant.value.setIntegerValue(token.integerValue);
        constant.type = context->getRuntime()->getIntegerType();

        return true;
    }

    if (token.type == TokenType::Float) {
        constant.value.setFloatValue(token.floatValue);
        constant.type = context->getRuntime()->getFloatType();

        return true;
    }

    if (token.type == TokenType::String) {
        constant.value.setStringValue(token.textValue);
        constant.type = context->getRuntime()->getStringType();

        return true;
    }

    // Constant reference?
    if (token.type == TokenType::Identifier) {
        auto constantId = context->getRuntime()->getConstantId(
            context->getRuntime()->resolveDeclarationName(token.textValue, context->getSourceName())
        );

        if (constantId.isInvalid()) {
            context->addError("Unknown constant '" + token.textValue + "'", tokens);

            return false;
        }

        // `getConstantValue` borrows the runtime's value, so take an owned copy: `ConstantValue`
        // frees whatever it holds.
        RuntimeValue borrowedValue;
        context->getRuntime()->getConstantValue(constantId, borrowedValue);
        constant.type = context->getRuntime()->getConstantType(constantId);
        constant.type->copyValue(&borrowedValue, &constant.value);

        return true;
    }

    context->addError("Unexpected token in constant expression: '" + token.textValue + "'", tokens);

    return false;
}

bool parseConstantBitwiseAnd(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant);

bool parseConstantParentheses(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant) {
    if (tokens->is("(")) {
        tokens->next();

        return parseConstantBitwiseAnd(context, tokens, constant) && tokens->expect(")");
    }

    return parseConstantPrimary(context, tokens, constant);
}

bool parseConstantUnaryOperator(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant) {
    if (tokens->is("-") || tokens->is("+") || tokens->is("!")) {
        auto& token = tokens->next();

        UnaryOperator op;

        if (token.textValue == "-") {
            op = UnaryOperator::Minus;
        } else if (token.textValue == "+") {
            op = UnaryOperator::Plus;
        } else {
            op = UnaryOperator::Bang;
        }

        if (!parseConstantParentheses(context, tokens, constant)) {
            return false;
        }

        auto foldResult = context->getCompiler()->foldUnary(
            op,
            constant.type,
            constant.value,
            constant.value
        );

        if (!foldResult) {
            context->addError("Failed to fold unary operator '" + token.textValue + "'", tokens);

            return false;
        }

        return true;
    }

    return parseConstantParentheses(context, tokens, constant);
}

bool foldConstantBinary(
    CompilerContext* context,
    Tokenizer* tokens,
    BinaryOperator op,
    const NomadString& operatorText,
    ConstantValue& constant,
    const ConstantValue& rhs
) {
    const auto foldResult = context->getCompiler()->foldBinary(
        op,
        constant.type,
        constant.value,
        rhs.type,
        rhs.value,
        constant.value
    );

    if (!foldResult) {
        context->addError("Failed to fold binary operator '" + operatorText + "'", tokens);

        return false;
    }

    return true;
}

bool parseConstantProduct(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant) {
    if (!parseConstantUnaryOperator(context, tokens, constant)) {
        return false;
    }

    while (tokens->is("*") || tokens->is("/") || tokens->is("%")) {
        auto& token = tokens->next();

        BinaryOperator op;

        if (token.textValue == "*") {
            op = BinaryOperator::Star;
        } else if (token.textValue == "/") {
            op = BinaryOperator::Slash;
        } else {
            op = BinaryOperator::Percent;
        }

        ConstantValue rhs;

        if (!parseConstantUnaryOperator(context, tokens, rhs) ||
            !foldConstantBinary(context, tokens, op, token.textValue, constant, rhs)) {
            return false;
        }
    }

    return true;
}

bool parseConstantTerm(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant) {
    if (!parseConstantProduct(context, tokens, constant)) {
        return false;
    }

    while (tokens->is("+") || tokens->is("-")) {
        auto& token = tokens->next();

        const auto op = token.textValue == "+" ? BinaryOperator::Plus : BinaryOperator::Minus;

        ConstantValue rhs;

        if (!parseConstantProduct(context, tokens, rhs) ||
            !foldConstantBinary(context, tokens, op, token.textValue, constant, rhs)) {
            return false;
        }
    }

    return true;
}

bool parseConstantBitwiseOr(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant) {
    if (!parseConstantTerm(context, tokens, constant)) {
        return false;
    }

    while (tokens->is("|")) {
        auto& token = tokens->next();

        ConstantValue rhs;

        if (!parseConstantTerm(context, tokens, rhs) ||
            !foldConstantBinary(context, tokens, BinaryOperator::Pipe, token.textValue, constant, rhs)) {
            return false;
        }
    }

    return true;
}

bool parseConstantBitwiseXor(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant) {
    if (!parseConstantBitwiseOr(context, tokens, constant)) {
        return false;
    }

    while (tokens->is("^")) {
        auto& token = tokens->next();

        ConstantValue rhs;

        if (!parseConstantBitwiseOr(context, tokens, rhs) ||
            !foldConstantBinary(context, tokens, BinaryOperator::Caret, token.textValue, constant, rhs)) {
            return false;
        }
    }

    return true;
}

bool parseConstantBitwiseAnd(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant) {
    if (!parseConstantBitwiseXor(context, tokens, constant)) {
        return false;
    }

    while (tokens->is("&")) {
        auto& token = tokens->next();

        ConstantValue rhs;

        if (!parseConstantBitwiseXor(context, tokens, rhs) ||
            !foldConstantBinary(context, tokens, BinaryOperator::And, token.textValue, constant, rhs)) {
            return false;
        }
    }

    return true;
}

bool parseConstantExpression(CompilerContext* context, Tokenizer* tokens, ConstantValue& constant) {
    if (!parseConstantBitwiseAnd(context, tokens, constant)) {
        return false;
    }

    if (!tokens->endOfLine()) {
        context->addError("Unexpected token in constant expression: '" + tokens->currentToken().textValue + "'", tokens);

        return false;
    }

    return true;
}

// Parses `<name> =` at the start of a `const` statement.
bool parseConstantName(CompilerContext* context, Tokenizer* tokens, NomadString& constantName) {
    if (tokens->endOfLine()) {
        context->addError("Identifier expected", tokens);

        return false;
    }

    auto& constantToken = tokens->next();

    if (constantToken.type != TokenType::Identifier) {
        context->addError("Identifier expected. Got '" + constantToken.textValue + "' instead", tokens);

        return false;
    }

    constantName = constantToken.textValue;
    if (context->getRuntime()->getKeywordId(constantName).isValid()) {
        context->addError("Constant name '" + constantName + "' is a reserved keyword", tokens);
        return false;
    }
    constantName = context->getCompiler()->getDeclarationName(context, constantName);

    return tokens->expect(TokenType::Operator) && tokens->expect("=");
}

bool preParseConstStatement(
    CompilerContext* context,
    ScriptCallableBase* /*function*/,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (phase == PreParsePhase::Declarations) {
        return true;
    }

    const auto declarationLine = tokens->getLineIndex();
    NomadString constantName;

    if (!parseConstantName(context, tokens, constantName)) {
        return false;
    }

    if (context->getRuntime()->isHub(constantName)) {
        context->addError("Constant name '" + constantName + "' is reserved by a hub", tokens);
        return false;
    }
    if (context->getRuntime()->getConstantId(constantName).isValid()) {
        context->addError("Constant '" + constantName + "' is already defined", tokens);

        return false;
    }

    ConstantValue constant;

    if (!parseConstantExpression(context, tokens, constant)) {
        return false;
    }

    if (context->getRuntime()->registerConstant(
        constantName,
        constant.value,
        constant.type,
        getDeclarationDocumentation(*tokens, declarationLine).value_or("")
    ).isInvalid()) {
        context->addError("Failed to register constant '" + constantName + "'", tokens);
        return false;
    }
    return true;
}

std::unique_ptr<Statement> parseConstStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    NomadString constantName;

    if (!parseConstantName(context, tokens, constantName)) {
        return nullptr;
    }

    // Parse initializer as a regular expression so AST contains the expression node
    auto initializer = parser::parseExpression(context, function, tokens);

    if (initializer == nullptr) {
        return nullptr;
    }

    return std::make_unique<ConstDeclaration>(
        tokens->getLineIndex(),
        tokens->getColumnIndex(),
        constantName,
        std::move(initializer)
    );
}

bool parseEnumDefinition(
    CompilerContext* context,
    Tokenizer* tokens,
    NomadString& enumName,
    std::vector<EnumValueDefinition>& values
) {
    auto valid = true;

    if (!tokens->nextIdentifier(enumName)) {
        valid = false;
    } else if (!tokens->endOfLine()) {
        context->addError("Unexpected token after enum name: '" + tokens->currentToken().textValue + "'", tokens);
        valid = false;
    }
    enumName = context->qualifyDeclaration(enumName);

    while (tokens->nextLine()) {
        if (tokens->is("end")) {
            tokens->next();

            if (!tokens->endOfLine()) {
                context->addError("Unexpected token after 'end': '" + tokens->currentToken().textValue + "'", tokens);
                valid = false;
            }

            if (values.empty()) {
                context->addError("Enum '" + enumName + "' must declare at least one value", tokens);
                valid = false;
            }

            return valid;
        }

        if (!tokens->is(TokenType::Identifier)) {
            context->addError("Enum value name expected", tokens);
            valid = false;
            continue;
        }

        const auto declarationLine = tokens->getLineIndex();
        const auto valueName = tokens->next().textValue;
        const auto explicitlyNumbered = tokens->is("=");
        auto value = NomadInteger{1};
        if (explicitlyNumbered) {
            tokens->next();
            if (!tokens->nextInteger(value)) {
                valid = false;
                continue;
            }
        }

        if (!tokens->endOfLine()) {
            context->addError(
                "Unexpected token after enum value '" + valueName + "': '" + tokens->currentToken().textValue + "'",
                tokens
            );
            valid = false;
            continue;
        }

        if (std::ranges::find(values, valueName, &EnumValueDefinition::name) != values.end()) {
            context->addError("Enum '" + enumName + "' already contains value '" + valueName + "'", tokens);
            valid = false;
            continue;
        }

        if (!explicitlyNumbered && !values.empty()) {
            if (values.back().value == std::numeric_limits<NomadInteger>::max()) {
                context->addError(
                    "Enum value '" + valueName + "' exceeds the int range",
                    tokens
                );
                valid = false;
                continue;
            }

            value = values.back().value + 1;
        }

        if (std::ranges::find(values, value, &EnumValueDefinition::value) != values.end()) {
            context->addError(
                "Enum '" + enumName + "' assigns value " + std::to_string(value) + " more than once",
                tokens
            );
            valid = false;
            continue;
        }

        values.push_back({
            valueName,
            value,
            getDeclarationDocumentation(*tokens, declarationLine).value_or("")
        });
    }

    context->addError("Unexpected end of file while parsing enum '" + enumName + "': expected 'end'", tokens);
    return false;
}

bool preParseEnumStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (phase == PreParsePhase::Declarations) {
        return true;
    }

    const auto declarationLine = tokens->getLineIndex();
    NomadString enumName;
    std::vector<EnumValueDefinition> values;

    if (!parseEnumDefinition(context, tokens, enumName, values)) {
        return false;
    }

    auto* compiler = context->getCompiler();
    auto* runtime = context->getRuntime();

    if (runtime->isHub(enumName)) {
        context->addError("Type name '" + enumName + "' is reserved by a hub", tokens);
        return false;
    }
    if (runtime->getTypeByName(enumName) != nullptr) {
        context->addError("Type '" + enumName + "' is already defined", tokens);
        return false;
    }

    if (compiler->getIdentifierType(enumName, function) != IdentifierType::Unknown) {
        context->addError("Identifier '" + enumName + "' is already defined", tokens);
        return false;
    }

    for (const auto& definition: values) {
        const auto qualifiedName = enumName + "." + definition.name;

        if (compiler->getIdentifierType(qualifiedName, function) != IdentifierType::Unknown) {
            context->addError("Identifier '" + qualifiedName + "' is already defined", tokens);
            return false;
        }
    }

    if (runtime->createEnum(
        enumName,
        std::move(values),
        getDeclarationDocumentation(*tokens, declarationLine).value_or("")
    ).isInvalid()) {
        context->addError("Failed to register enum '" + enumName + "'", tokens);
        return false;
    }

    return true;
}

std::unique_ptr<Statement> parseEnumStatement(
    CompilerContext* context,
    ScriptCallableBase* /*function*/,
    Tokenizer* tokens
) {
    NomadString enumName;
    std::vector<EnumValueDefinition> values;

    if (!parseEnumDefinition(context, tokens, enumName, values)) {
        return nullptr;
    }

    std::vector<NomadString> valueNames;
    valueNames.reserve(values.size());

    for (auto& definition: values) {
        valueNames.push_back(std::move(definition.name));
    }

    return std::make_unique<EnumDeclaration>(
        tokens->getLineIndex(),
        tokens->getColumnIndex(),
        std::move(enumName),
        std::move(valueNames)
    );
}

std::unique_ptr<Statement> parseDelegateStatement(CompilerContext* context, ScriptCallableBase* /*function*/, Tokenizer* tokens) {
    // Delegate signatures were resolved during pre-parse.
    if (!tokens->is(TokenType::Identifier)) {
        context->addError("Delegate name expected", tokens);

        return nullptr;
    }

    const auto eventName = context->qualifyDeclaration(tokens->next().textValue);

    auto eventDecl = std::make_unique<EventDeclaration>(tokens->getLineIndex(), tokens->getColumnIndex(), eventName);
    const auto* declaration = context->getRuntime()->getDelegateDefinition(context->getRuntime()->getDelegateId(eventName));
    if (
        declaration == nullptr ||
        declaration->callbackType == nullptr ||
        !declaration->callbackType->isSignatureResolved()
    ) {
        context->addError("Delegate '" + eventName + "' has no resolved declaration", tokens);

        return nullptr;
    }

    for (auto index = NomadIndex{0}; index < declaration->parameters.size(); ++index) {
        eventDecl->addParam(
            std::make_unique<ParameterDeclaration>(
                tokens->getLineIndex(), tokens->getColumnIndex(), declaration->parameters[index].name,
                declaration->callbackType->getParameterType(index)
            )
        );
    }

    while (!tokens->endOfLine()) {
        tokens->next();
    }

    return eventDecl;
}

std::unique_ptr<Statement> parseOnStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    // Syntax: on <eventName> fun <params> <body> end  OR on <eventName> <functionName>
    if (!tokens->is(TokenType::Identifier)) {
        context->addError("Event name expected", tokens);

        return nullptr;
    }

    const auto eventName = tokens->next().textValue;

    // Expect 'fun' keyword or identifier for function name
    if (tokens->is("fun")) {
        tokens->next();

        // Inline handler: parse parameters and body as a generated function
        const auto handlerFunctionName = generateFunFunctionName(context, function, tokens->getLineIndex());
        auto* compiler = context->getCompiler();
        const auto handlerFunctionId = compiler->createFunction(
            context, compiler->getScriptId(function->getId()), handlerFunctionName);
        if (handlerFunctionId.isInvalid()) {
            return nullptr;
        }
        auto handlerFunction = context->getRuntime()->getScriptCallable(handlerFunctionId);

        // Parse parameters (names only for now)
        const auto declarationLine = tokens->getLineIndex();
        const auto parametersParsed = preParseParamsStatement(context, handlerFunction, tokens, PreParsePhase::Signatures);

        auto handlerBody = parseFunBody(context, handlerFunction, tokens, declarationLine);

        if (!parametersParsed || handlerBody == nullptr) {
            return nullptr;
        }

        context->getCompiler()->setFunctionBody(handlerFunctionId, std::move(handlerBody));

        // Create FunctionDecl for handler
        auto handlerDecl = std::make_unique<FunctionDeclaration>(tokens->getLineIndex(), tokens->getColumnIndex(), handlerFunctionName);

        return std::make_unique<EventHandlerDeclaration>(tokens->getLineIndex(), tokens->getColumnIndex(), eventName, std::move(handlerDecl));
    }

    // Named handler reference
    NomadString handlerName;

    if (!tokens->nextIdentifier(handlerName)) {
        return nullptr;
    }

    const auto handlerFunctionId = context->getRuntime()->getScriptFunctionId(handlerName);

    if (handlerFunctionId.isInvalid()) {
        context->addError("Unknown handler function '" + handlerName + "'", tokens);

        return nullptr;
    }

    // Create a lightweight handler decl that references the existing function name
    auto handlerDecl = std::make_unique<FunctionDeclaration>(tokens->getLineIndex(), tokens->getColumnIndex(), handlerName);

    return std::make_unique<EventHandlerDeclaration>(tokens->getLineIndex(), tokens->getColumnIndex(), eventName, std::move(handlerDecl));
}

class IfStatementNode : public Statement {
private:
    struct Branch {
        std::unique_ptr<Expression> expression;
        StatementList statements;
    };

public:
    IfStatementNode(NomadIndex line, NomadIndex column) :
        Statement(line, column)
    {
    }

    void setExpression(std::unique_ptr<Expression> expression) {
        m_expression = std::move(expression);
    }

    StatementList* getBody() { return &m_body; }

    [[nodiscard]] bool usesReceiver() const override {
        return m_expression->usesReceiver() || m_body.usesReceiver() || m_elseStatements.usesReceiver() ||
            std::ranges::any_of(m_branches, [](const auto& branch) {
                return branch.expression->usesReceiver() || branch.statements.usesReceiver();
            });
    }

    static void resolveCondition(CompilerContext* context, ScriptCallableBase* function, Expression* condition) {
        if (!condition->resolve(context, function)) {
            return;
        }

        if (condition->getType() != context->getRuntime()->getBooleanType()) {
            context->addError(
                "If statement condition must be a boolean expression",
                function != nullptr ? function->getPath() : NomadString{},
                condition->getLine(),
                condition->getColumn()
            );
        }
    }

    void addBranch(std::unique_ptr<Expression> expression, StatementList statements) {
        auto branch = Branch {
            .expression = std::move(expression),
            .statements = std::move(statements)
        };

        m_branches.push_back(std::move(branch));
    }

    void setElseStatements(StatementList statements) {
        m_elseStatements = std::move(statements);
    }

    // Without an `else`, execution can skip every branch.
    [[nodiscard]] NomadBoolean alwaysReturns() const override {
        if (m_elseStatements.isEmpty() || !m_elseStatements.alwaysReturns() || !m_body.alwaysReturns()) {
            return false;
        }

        return std::ranges::all_of(m_branches, [](const Branch& branch) {
            return branch.statements.alwaysReturns();
        });
    }

    void checkReachability(CompilerContext* context, const ScriptCallableBase* function) const override {
        m_body.checkReachability(context, function);

        for (const auto& branch : m_branches) {
            branch.statements.checkReachability(context, function);
        }

        m_elseStatements.checkReachability(context, function);
    }

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase* function) override {
        resolveCondition(context, function, m_expression.get());
        (void)m_body.resolve(context, function);

        for (const auto& branch : m_branches) {
            resolveCondition(context, function, branch.expression.get());
            (void)branch.statements.resolve(context, function);
        }

        (void)m_elseStatements.resolve(context, function);
    }

    void onCompile(Compiler* compiler, ScriptCallableBase* function) override {
        std::vector<size_t> jumpEndIndices;

        m_expression->compile(compiler, function, ExpressionTarget::Result);

        compiler->addOpCode(OpCodes::op_jump_if_false);
        const auto jumpInstructionIndex = compiler->addIndex(NOMAD_INVALID_INDEX); // Placeholder for jump address.

        m_body.compile(compiler, function);

        if (!m_branches.empty() || !m_elseStatements.isEmpty()) {
            // Jump to end...
            compiler->addOpCode(OpCodes::op_jump);

            const auto ifJumpIndex = compiler->addIndex(NOMAD_INVALID_INDEX); // Placeholder for jump

            jumpEndIndices.push_back(ifJumpIndex);
        }

        compiler->setIndex(jumpInstructionIndex, compiler->getOpCodeSize());

        for (auto branch = m_branches.begin(); branch != m_branches.end(); ++branch) {
            branch->expression->compile(compiler, function, ExpressionTarget::Result);

            compiler->addOpCode(OpCodes::op_jump_if_false);
            const auto elseIfJumpInstructionIndex = compiler->addIndex(NOMAD_INVALID_INDEX); // Placeholder for jump address.

            branch->statements.compile(compiler, function);

            // Jump to end...
            if (branch + 1 != m_branches.end() || !m_elseStatements.isEmpty()) {
                compiler->addOpCode(OpCodes::op_jump);
                auto elseIfJumpIndex = compiler->addIndex(NOMAD_INVALID_INDEX); // Placeholder for jump

                jumpEndIndices.push_back(elseIfJumpIndex);
            }

            compiler->setIndex(elseIfJumpInstructionIndex, compiler->getOpCodeSize());
        }

        if (m_elseStatements.getStatementCount() > 0) {
            m_elseStatements.compile(compiler, function);
        }

        // Resolve jump addresses to end of if statement
        for (const auto index: jumpEndIndices) {
            compiler->setIndex(index, compiler->getOpCodeSize());
        }
    }

    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override {
        if (m_expression->evaluate(context).getValue().getBooleanValue()) {
            return m_body.evaluate(context);
        }
        for (const auto& branch : m_branches) {
            if (branch.expression->evaluate(context).getValue().getBooleanValue()) {
                return branch.statements.evaluate(context);
            }
        }
        return m_elseStatements.evaluate(context);
    }

private:
    std::unique_ptr<Expression> m_expression;
    StatementList m_body;
    std::vector<Branch> m_branches;
    StatementList m_elseStatements;
};

std::unique_ptr<Statement> parseIfStatement(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    auto ifStatement = std::make_unique<IfStatementNode>(tokens->getLineIndex(), tokens->getColumnIndex());

    // Keep parsing after a condition error so the blocks and `end` are consumed by this statement.
    auto valid = true;

    auto ifExpression = parser::parseExpression(context, function, tokens);

    if (ifExpression != nullptr && (tokens->is("break") || tokens->is("continue"))) {
        auto control = parseLoopControlStatement(context, function, tokens);
        if (control == nullptr || !parser::expectEndOfLine(context, function, tokens)) {
            return nullptr;
        }
        ifStatement->setExpression(std::move(ifExpression));
        ifStatement->getBody()->addStatement(std::move(control));
        return ifStatement;
    }

    if (ifExpression == nullptr || !parser::expectEndOfLine(context, function, tokens)) {
        valid = false;
    }

    ifStatement->setExpression(std::move(ifExpression));

    tokens->nextLine();

    const ParserBlockScope block(*context, function, nullptr, false, context->currentBodyEndsAtEnd());
    valid = parser::parseBlock(context, function, tokens, {"else", "end"}, ifStatement->getBody()) && valid;

    while (tokens->is("else")) {
        // Make sure there's nothing else after `else`
        tokens->next();

        if (tokens->is("if")) {
            // Skip over 'elseIf'
            tokens->next();

            auto branchExpression = parser::parseExpression(context, function, tokens);
            auto branchStatements = StatementList();

            if (branchExpression == nullptr || !parser::expectEndOfLine(context, function, tokens)) {
                valid = false;
            }

            tokens->nextLine();

            valid = parser::parseBlock(context, function, tokens, {"else", "end"}, &branchStatements) && valid;

            ifStatement->addBranch(std::move(branchExpression), std::move(branchStatements));
        } else {
            if (!parser::expectEndOfLine(context, function, tokens)) {
                valid = false;
            }

            // Skip over 'else'
            tokens->nextLine();

            StatementList elseStatements;

            valid = parser::parseBlock(context, function, tokens, {"end"}, &elseStatements) && valid;

            ifStatement->setElseStatements(std::move(elseStatements));

            // Break out of 'else' while loop
            break;
        }
    }

    if (!tokens->is("end")) {
        // parseBlock already reported an unexpected end of file.
        if (!tokens->isEndOfFile()) {
            context->addError("Expected 'end' to close 'if' statement.", tokens);
        }

        return nullptr;
    }

    tokens->next(); // Consume 'end'

    if (!valid) {
        return nullptr;
    }

    return ifStatement;
}

bool preParseParamsStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (phase == PreParsePhase::Declarations) {
        return true;
    }
    if (
        function->getClassType() != nullptr &&
        !context->getCompiler()->isObjectScriptInitializer(function)
    ) {
        context->addError("Class member parameters must be declared in the member header", tokens);
        return false;
    }
    if (function->getParameterCount() > 0) {
        context->addError("Function '" + function->getQualifiedName() + "' already has parameters", tokens);

        return false;
    }

    std::vector<Parameter> parameters;
    if (!parser::parseParameters(context, tokens, parameters)) {
        return false;
    }
    if (
        function->getClassType() != nullptr &&
        std::ranges::any_of(parameters, [](const auto& parameter) { return parameter.name == "this"; })
    ) {
        context->addError("'this' names the class receiver and cannot be a parameter", tokens);

        return false;
    }

    for (const auto& parameter : parameters) {
        function->addParameter(parameter.name, parameter.type, "");
    }

    return true;
}

} // nomad
