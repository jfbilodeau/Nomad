// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/CompositeDeclaration.hpp>

#include <nomad/compiler/ClassDeclaration.hpp>
#include <nomad/compiler/ClassFieldInitializerStatement.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/StatementParsers.hpp>
#include <nomad/compiler/StructDeclaration.hpp>
#include <nomad/compiler/StructFieldInitializerStatement.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/CompositeType.hpp>
#include <nomad/script/Runtime.hpp>

#include <algorithm>
#include <utility>

namespace nomad {

namespace {

CompositeMemberSourceLine takeSourceLine(Tokenizer* tokens) {
    CompositeMemberSourceLine sourceLine{tokens->getLineIndex(), {}};
    while (!tokens->endOfLine()) {
        sourceLine.tokens.push_back(tokens->next());
    }
    return sourceLine;
}

bool readCallableBody(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadStringView keyword,
    std::vector<CompositeMemberSourceLine>& sourceLines,
    NomadIndex* setterLine = nullptr
) {
    auto depth = NomadIndex{1};
    while (tokens->nextLine()) {
        if (depth == 1 && setterLine != nullptr && tokens->is("set")) {
            *setterLine = tokens->getLineIndex();
            tokens->next();
            if (!parser::expectEndOfLine(context, function, tokens)) {

                return false;
            }

            return readCallableBody(context, function, tokens, keyword, sourceLines);
        }

        if (tokens->is(TokenType::Identifier) && tokens->is("end")) {
            if (--depth == 0) {
                tokens->next();
                return parser::expectEndOfLine(context, function, tokens);
            }
        } else {
            depth += parser::countBlockOpenings(context->getCompiler(), tokens);
        }
        sourceLines.push_back(takeSourceLine(tokens));
    }
    context->addError("Unexpected end of file in " + NomadString{keyword} + " callable: expected 'end'", tokens);
    return false;
}

bool readMemberName(
    CompilerContext* context,
    Tokenizer* tokens,
    const NomadStringView keyword,
    NomadString& name
) {
    if (!tokens->nextIdentifier(name)) {
        return false;
    }
    if (name.find('.') != NomadString::npos || context->getRuntime()->getKeywordId(name).isValid()) {
        const auto title = keyword == "struct" ? "Struct" : "Class";
        context->addError(NomadString{title} + " member names must be unqualified, non-reserved identifiers", tokens);
        return false;
    }
    return true;
}

std::unique_ptr<CompositeMemberDeclaration> parseMember(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadStringView keyword,
    const bool resolveParameters
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    if (!tokens->expect(TokenType::Identifier)) {
        return nullptr;
    }
    auto kind = CompositeMemberKind::Variable;
    NomadString name;
    if (tokens->is("init")) {
        kind = CompositeMemberKind::Constructor;
        name = tokens->next().textValue;
    } else {
        if (tokens->is("prop")) {
            tokens->next();
            kind = CompositeMemberKind::Property;
        } else if (tokens->is("fun")) {
            tokens->next();
            kind = CompositeMemberKind::Method;
        }
        if (!readMemberName(context, tokens, keyword, name)) {
            return nullptr;
        }
        if (kind == CompositeMemberKind::Method && name == "init") {
            context->addError("Use 'init' without 'fun' to declare a constructor", tokens);
            return nullptr;
        }
    }

    std::vector<Parameter> parameters;
    std::vector<CompositeMemberSourceLine> sourceLines;
    auto setterLine = NOMAD_INVALID_INDEX;
    if (kind == CompositeMemberKind::Variable) {
        if (!tokens->expect("=")) {
            return nullptr;
        }
        if (tokens->endOfLine()) {
            const auto title = keyword == "struct" ? "Struct" : "Class";
            context->addError(NomadString{title} + " field '" + name + "' requires an initializer", tokens);
            return nullptr;
        }
        auto depth = parser::countBlockOpenings(context->getCompiler(), tokens);
        sourceLines.push_back(takeSourceLine(tokens));
        while (depth > 0) {
            if (!tokens->nextLine()) {
                context->addError(
                    "Unexpected end of file in " + NomadString{keyword} + " field initializer: expected 'end'", tokens
                );
                return nullptr;
            }
            if (tokens->is(TokenType::Identifier) && tokens->is("end")) {
                --depth;
            } else {
                depth += parser::countBlockOpenings(context->getCompiler(), tokens);
            }
            sourceLines.push_back(takeSourceLine(tokens));
        }
    } else {
        if (kind == CompositeMemberKind::Property) {
            if (!parser::expectEndOfLine(context, function, tokens)) {

                return nullptr;
            }
        } else if (resolveParameters) {
            if (!parser::parseParameters(context, tokens, parameters)) {
                return nullptr;
            }
        } else {
            while (!tokens->endOfLine()) {
                tokens->next();
            }
        }
        if (!readCallableBody(
            context, function, tokens, keyword, sourceLines,
            kind == CompositeMemberKind::Property ? &setterLine : nullptr
        )) {
            return nullptr;
        }
    }
    auto member = std::make_unique<CompositeMemberDeclaration>(
        line, column, kind, std::move(name), std::move(parameters), std::move(sourceLines)
    );
    member->setSetterLine(setterLine);
    member->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());
    return member;
}

bool parseCompositeDefinition(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadStringView keyword,
    NomadString& name,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>>& members,
    const bool resolveParameters
) {
    if (!tokens->nextIdentifier(name)) {
        return false;
    }
    if (context->getRuntime()->getKeywordId(name).isValid()) {
        const auto title = keyword == "struct" ? "Struct" : "Class";
        context->addError(NomadString{title} + " name '" + name + "' is a reserved keyword", tokens);
        return false;
    }
    if (!parser::expectEndOfLine(context, function, tokens)) {
        return false;
    }
    name = context->qualifyDeclaration(name);
    while (tokens->nextLine()) {
        if (tokens->is(TokenType::Identifier) && tokens->is("end")) {
            tokens->next();
            return parser::expectEndOfLine(context, function, tokens);
        }
        if (!tokens->endOfLine()) {
            auto member = parseMember(context, function, tokens, keyword, resolveParameters);
            if (!member) {
                return false;
            }
            if (resolveParameters) {
                for (const auto& existing : members) {
                    if (existing->getName() != member->getName()) {
                        continue;
                    }
                    if (existing->getKind() == CompositeMemberKind::Variable || member->getKind() == CompositeMemberKind::Variable ||
                        existing->getKind() == CompositeMemberKind::Property || member->getKind() == CompositeMemberKind::Property ||
                        std::ranges::equal(existing->getParameters(), member->getParameters(),
                            [](const auto& first, const auto& second) { return first.type == second.type; })) {
                        context->addError(
                            "Duplicate " + NomadString{keyword} + " member '" + member->getName() + "'",
                            tokens->getSourceName(), member->getLine(), member->getColumn()
                        );
                        return false;
                    }
                }
            }
            members.push_back(std::move(member));
        }
    }
    context->addError("Unexpected end of file in " + NomadString{keyword} + " '" + name + "': expected 'end'", tokens);
    return false;
}

bool registerCompositeMemberSignatures(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadStringView keyword
) {
    NomadString name;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members;
    if (!parseCompositeDefinition(context, function, tokens, keyword, name, members, true)) {
        return false;
    }
    auto* runtime = context->getRuntime();
    const auto* registeredType = runtime->getTypeByName(name);
    const auto* type = registeredType != nullptr ? registeredType->asCompositeType() : nullptr;
    if (type == nullptr || (keyword == "struct" ? !type->isStruct() : !type->isClass())) {
        const auto title = keyword == "struct" ? "Struct" : "Class";
        context->addError(
            NomadString{title} + " '" + name + "' has no registered " + NomadString{keyword} + " type", tokens
        );
        return false;
    }
    const auto registerMethod = type->isStruct() ?
        &Runtime::registerScriptStructMethod : &Runtime::registerScriptClassMethod;
    const auto registerConstructor = type->isStruct() ?
        &Runtime::registerScriptStructConstructor : &Runtime::registerScriptClassConstructor;
    const auto& initializerName = type->getInitializerName();
    auto initializerRegistered = std::ranges::any_of(type->getMethods(), [&](const auto* method) {
        return method->getName() == initializerName;
    });
    for (const auto& member : members) {
        if (member->getKind() == CompositeMemberKind::Property) {
            const auto prefix = type->getTypeName() + "$" + member->getName();
            const auto getterId = (runtime->*registerMethod)(
                type->getId(), prefix + "$get", {}, tokens->getSourceName(), tokens->getSource()
            );
            auto setterId = CallableId::INVALID;
            if (member->getSetterLine() != NOMAD_INVALID_INDEX) {
                setterId = (runtime->*registerMethod)(
                    type->getId(), prefix + "$set", {}, tokens->getSourceName(), tokens->getSource()
                );
                if (setterId.isInvalid()) {
                    context->addError("Cannot register setter for property '" + member->getName() + "'", tokens);

                    return false;
                }

                auto* setter = runtime->getScriptCallable(setterId);
                setter->addParameter("value", nullptr, "");
                setter->setHub(context->getHub());
                context->getCompiler()->registerMemberCompilation(
                    setterId, function->getId(), CompilationCallableTarget::PropertySetter
                );
            }

            if (getterId.isInvalid() || runtime->registerScriptAccessorProperty(
                type->getId(), member->getName(), getterId, setterId
            ).isInvalid()) {
                context->addError("Cannot register property '" + member->getName() + "'", tokens);

                return false;
            }

            runtime->getScriptCallable(getterId)->setHub(context->getHub());
            context->getCompiler()->registerMemberCompilation(
                getterId, function->getId(), CompilationCallableTarget::PropertyGetter
            );
            continue;
        }

        for (const auto& parameter : member->getParameters()) {
            if (parameter.name == "this") {
                context->addError("'this' names the " + NomadString{keyword} + " receiver and cannot be a parameter",
                    tokens->getSourceName(), member->getLine(), member->getColumn());
                return false;
            }
        }
        CallableId id;
        if (member->getKind() == CompositeMemberKind::Variable) {
            if (initializerRegistered) continue;
            initializerRegistered = true;
            id = (runtime->*registerMethod)(
                type->getId(), initializerName, {}, tokens->getSourceName(), tokens->getSource()
            );
        } else if (member->getKind() == CompositeMemberKind::Constructor) {
            id = (runtime->*registerConstructor)(
                type->getId(), member->getParameters(), tokens->getSourceName(), tokens->getSource()
            );
        } else {
            id = (runtime->*registerMethod)(
                type->getId(), member->getName(), member->getParameters(), tokens->getSourceName(), tokens->getSource()
            );
        }
        if (id.isInvalid()) {
            context->addError("Cannot register " + NomadString{keyword} + " member '" + member->getName() + "'",
                tokens->getSourceName(), member->getLine(), member->getColumn());
            return false;
        }
        auto* callable = runtime->getScriptCallable(id);
        callable->setHub(context->getHub());
        callable->setSourceLineRange(member->getLine(), member->getEndLine());
        const auto kind = member->getKind() == CompositeMemberKind::Variable ? CompilationCallableTarget::VariableInitializer :
            member->getKind() == CompositeMemberKind::Constructor ? CompilationCallableTarget::Constructor : CompilationCallableTarget::Function;
        context->getCompiler()->registerMemberCompilation(id, function->getId(), kind);
        if (member->getKind() == CompositeMemberKind::Variable) {
            auto body = std::make_unique<FunctionNode>(member->getLine(), member->getColumn());
            body->setEndSpan(member->getEndLine(), member->getEndColumn());
            context->getCompiler()->setFunctionBody(id, std::move(body));
        }
    }
    if (!initializerRegistered) {
        const auto id = (runtime->*registerMethod)(
            type->getId(), initializerName, {}, tokens->getSourceName(), tokens->getSource()
        );
        if (id.isInvalid()) {
            context->addError("Cannot register " + NomadString{keyword} + " initializer", tokens);
            return false;
        }
        auto* callable = runtime->getScriptCallable(id);
        callable->setHub(context->getHub());
        context->getCompiler()->registerMemberCompilation(id, function->getId(), CompilationCallableTarget::VariableInitializer);
        context->getCompiler()->setFunctionBody(id, std::make_unique<FunctionNode>(0, 0));
    }
    if (type->getConstructors().empty()) {
        const auto id = (runtime->*registerConstructor)(
            type->getId(), {}, tokens->getSourceName(), tokens->getSource()
        );
        if (id.isInvalid()) {
            context->addError("Cannot register default " + NomadString{keyword} + " constructor", tokens);
            return false;
        }
        runtime->getScriptCallable(id)->setHub(context->getHub());
        context->getCompiler()->registerMemberCompilation(id, function->getId(), CompilationCallableTarget::Constructor);
        context->getCompiler()->setFunctionBody(id, std::make_unique<FunctionNode>(0, 0));
    }
    return true;
}

CallableId findMemberCallable(const CompositeType* type, const CompositeMemberDeclaration& member) {
    if (member.getKind() == CompositeMemberKind::Property) {
        const auto* property = type->getProperty(member.getName());

        return property != nullptr ? property->getGetterMethodId() : CallableId::INVALID;
    } else if (member.getKind() == CompositeMemberKind::Constructor) {
        for (const auto* constructor : type->getConstructors()) {
            if (std::ranges::equal(constructor->getParameters(), member.getParameters(),
                [](const auto& first, const auto& second) { return first.type == second.type; })) {
                return constructor->getId();
            }
        }
    } else {
        const auto& name = member.getKind() == CompositeMemberKind::Variable ? type->getInitializerName() : member.getName();
        for (const auto* method : type->getMethods()) {
            if (method->getName() == name && (member.getKind() == CompositeMemberKind::Variable ||
                std::ranges::equal(method->getParameters(), member.getParameters(),
                    [](const auto& first, const auto& second) { return first.type == second.type; }))) {
                return method->getId();
            }
        }
    }
    return CallableId::INVALID;
}

bool parseCallableBody(
    CompilerContext* context,
    ScriptCallableBase* callable,
    const Tokenizer* source,
    const NomadIndex startLine,
    const NomadIndex endLine,
    const bool endsAtSet
) {
    Tokenizer tokens(context, source->getSourceName(), source->getSource());
    while (tokens.nextLine() && tokens.getLineIndex() < startLine) {}
    while (tokens.nextLine() && tokens.getLineIndex() < endLine) {
        const auto statement = tokens.next().textValue;
        PreParseStatementFn preParser = nullptr;
        if (statement == "class" || statement == "struct" || statement == "hub" || statement == "open") continue;
        ParseStatementFn parser = nullptr;
        StatementAvailability availability;
        if (context->getCompiler()->getParseStatementFn(statement, parser, availability) &&
            availability != StatementAvailability::Interpreter &&
            context->getCompiler()->getPreParseStatementFn(statement, preParser) && preParser != nullptr &&
            !preParser(context, callable, &tokens, PreParsePhase::Signatures)) {

            return false;
        }
    }

    tokens.reset();
    while (tokens.nextLine() && tokens.getLineIndex() < startLine) {}
    tokens.nextLine();
    auto body = parseFunBody(context, callable, &tokens, startLine, endsAtSet);
    if (!body) {

        return false;
    }

    context->getCompiler()->setFunctionBody(callable->getId(), std::move(body));

    return true;
}

bool parseCompositeMemberBodies(
    CompilerContext* context,
    const CompositeType* type,
    const Tokenizer* source,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>>& members
) {
    auto initializerBody = std::make_unique<FunctionNode>(source->getLineIndex(), source->getColumnIndex());
    auto initializerId = CallableId::INVALID;
    for (const auto* method : type->getMethods()) {
        if (method->getName() == type->getInitializerName()) {
            initializerId = method->getId();
            break;
        }
    }
    for (auto& member : members) {
        const auto id = findMemberCallable(type, *member);
        auto* callable = context->getRuntime()->getScriptCallable(id);
        if (callable == nullptr) {
            const auto title = type->isStruct() ? "Struct" : "Class";
            context->addError(NomadString{title} + " member '" + member->getName() + "' has no registered signature",
                source->getSourceName(), member->getLine(), member->getColumn());
            return false;
        }
        member->setCallableId(id);
        Tokenizer tokens(context, source->getSourceName(), source->getSource());
        while (tokens.nextLine() && tokens.getLineIndex() < member->getLine()) {}
        if (member->getKind() == CompositeMemberKind::Variable) {
            tokens.next();
            if (!tokens.expect("=")) return false;
            const ParserBlockScope scope(*context, callable, nullptr, true, true);
            auto initializer = parser::parseExpression(context, callable, &tokens);
            if (!initializer || !parser::expectEndOfLine(context, callable, &tokens, member->getLine())) {
                return false;
            }
            member->setInitializer(std::move(initializer));
            if (type->isStruct()) {
                initializerBody->addStatement(std::make_unique<StructFieldInitializerStatement>(member.get()));
            } else {
                initializerBody->addStatement(std::make_unique<ClassFieldInitializerStatement>(member.get()));
            }
        } else {
            const auto property = member->getKind() == CompositeMemberKind::Property;
            const auto setterLine = member->getSetterLine();
            if (!parseCallableBody(
                context, callable, source, member->getLine(),
                property && setterLine != NOMAD_INVALID_INDEX ? setterLine : member->getEndLine(), property
            )) {

                return false;
            }

            if (property && setterLine != NOMAD_INVALID_INDEX) {
                auto* setter = context->getRuntime()->getScriptCallable(
                    type->getProperty(member->getName())->getSetterMethodId()
                );
                if (!parseCallableBody(context, setter, source, setterLine, member->getEndLine(), false)) {

                    return false;
                }
            }
        }
    }
    context->getCompiler()->setFunctionBody(initializerId, std::move(initializerBody));
    return true;
}

} // namespace

CompositeDeclaration::CompositeDeclaration(
    const NomadIndex line,
    const NomadIndex column,
    const CompositeType* type,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members
):
    Statement(line, column),
    m_type(type),
    m_members(std::move(members))
{}

const CompositeType* CompositeDeclaration::getCompositeType() const {
    return m_type;
}

const std::vector<std::unique_ptr<CompositeMemberDeclaration>>& CompositeDeclaration::getMembers() const {
    return m_members;
}

NomadBoolean CompositeDeclaration::isDeclaration() const {
    return true;
}

void CompositeDeclaration::onResolve(CompilerContext* context, ScriptCallableBase* /*function*/) {
    auto* compiler = context->getCompiler();
    const auto resolveField = m_type->isStruct() ? &Compiler::resolveStructField : &Compiler::resolveClassField;
    for (const auto& member : m_members) {
        if (auto* initializer = member->getInitializer()) {
            auto* callable = context->getRuntime()->getScriptCallable(member->getCallableId());
            if (initializer->resolve(context, callable)) {
                const auto* property = (compiler->*resolveField)(
                    context,
                    callable,
                    member->getName(),
                    initializer->getType(),
                    true,
                    member->getLine(),
                    member->getColumn()
                );
                if (property != nullptr) {
                    member->setMemberId(property->getId());
                    context->getRuntime()->setVariableHasExplicitInitializer(property->getId(), true);
                }
            }
        }
    }
}

bool preParseCompositeStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadStringView keyword,
    const ClassMode mode,
    const PreParsePhase phase
) {
    if (phase != PreParsePhase::Declarations) {

        return registerCompositeMemberSignatures(context, function, tokens, keyword);
    }

    NomadString name;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members;
    if (!parseCompositeDefinition(context, function, tokens, keyword, name, members, false)) {

        return false;
    }

    auto* runtime = context->getRuntime();
    if (
        context->getCompiler()->getIdentifierType(name, nullptr) != IdentifierType::Unknown ||
        (keyword == "struct" ? runtime->registerStruct(name) : runtime->registerClass(name, mode)).isInvalid()
    ) {
        context->addError(
            "Cannot declare " + NomadString{keyword} + " '" + name + "': identifier is already declared or invalid",
            tokens
        );

        return false;
    }

    return true;
}

std::unique_ptr<Statement> parseCompositeStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadStringView keyword
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    if (context->currentBodyEndsAtEnd() || !context->isFunctionRoot(function)) {
        const auto title = keyword == "struct" ? "Structs" : "Classes";
        context->addError(NomadString{title} + " may only be declared at script level or inside a hub", tokens);

        return nullptr;
    }

    NomadString name;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members;
    if (!parseCompositeDefinition(context, function, tokens, keyword, name, members, true)) {

        return nullptr;
    }

    if (context->getCompiler()->getIdentifierType(name, nullptr) != IdentifierType::Unknown) {
        context->addError(
            "Cannot declare " + NomadString{keyword} + " '" + name + "': identifier is already declared", tokens
        );

        return nullptr;
    }

    const auto* registeredType = context->getRuntime()->getTypeByName(name);
    const auto* type = registeredType != nullptr ? registeredType->asCompositeType() : nullptr;
    if (type == nullptr || (keyword == "struct" ? !type->isStruct() : !type->isClass())) {
        const auto title = keyword == "struct" ? "Struct" : "Class";
        context->addError(
            NomadString{title} + " '" + name + "' has no registered " + NomadString{keyword} + " type", tokens
        );

        return nullptr;
    }

    if (!parseCompositeMemberBodies(context, type, tokens, members)) {

        return nullptr;
    }

    std::unique_ptr<CompositeDeclaration> declaration;
    if (type->isStruct()) {
        declaration = std::make_unique<StructDeclaration>(line, column, type->asStructType(), std::move(members));
    } else {
        declaration = std::make_unique<ClassDeclaration>(line, column, type->asClassType(), std::move(members));
    }

    declaration->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());

    return declaration;
}

} // namespace nomad
