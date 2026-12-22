// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/CompositeMemberDeclaration.hpp>

#include <nomad/compiler/CallableDocumentation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/NativeDeclaration.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/StatementParsers.hpp>

#include <nomad/compiler/statements/ReturnStatement.hpp>

#include <nomad/script/CompositeType.hpp>
#include <nomad/script/Runtime.hpp>

#include <nomad/system/String.hpp>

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
    const NomadStringView ownerDescription,
    std::vector<CompositeMemberSourceLine>& sourceLines,
    MemberVisibility& setterVisibility,
    NomadIndex* setterLine = nullptr
) {
    auto depth = NomadIndex{1};
    while (tokens->nextLine()) {
        if (depth == 1 && setterLine != nullptr && parser::isPropertySetterHeader(tokens)) {
            *setterLine = tokens->getLineIndex();
            if (tokens->is("private")) {
                setterVisibility = MemberVisibility::Private;
                tokens->next();
            }

            tokens->next();
            if (!parser::expectEndOfLine(context, function, tokens)) {

                return false;
            }

            return readCallableBody(context, function, tokens, ownerDescription, sourceLines, setterVisibility);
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

    context->addError(
        "Unexpected end of file in " + stringToLowerAscii(ownerDescription) + " callable: expected 'end'", tokens
    );

    return false;
}

bool readMemberName(
    CompilerContext* context,
    Tokenizer* tokens,
    const NomadStringView ownerDescription,
    NomadString& name
) {
    if (!tokens->nextIdentifier(name)) {

        return false;
    }

    if (name.find('.') != NomadString::npos || context->getRuntime()->getKeywordId(name).isValid()) {
        context->addError(
            NomadString{ownerDescription} + " member names must be unqualified, non-reserved identifiers", tokens
        );

        return false;
    }

    return true;
}

CallableId findMemberCallable(const CompositeType* owner, const CompositeMemberDeclaration& member) {
    if (member.getKind() == CompositeMemberKind::Indexer) {
        const auto* type = owner->asClassType();
        const auto* indexer = type != nullptr ? type->getNativeIndexer(member.getParameters().size()) : nullptr;

        return indexer != nullptr ? indexer->getterMethodId : CallableId::INVALID;
    }

    if (member.getKind() == CompositeMemberKind::Property) {
        const auto* property = owner->getProperty(member.getName());

        return property != nullptr ? property->getGetterMethodId() : CallableId::INVALID;
    }

    if (member.getKind() == CompositeMemberKind::Constructor) {
        for (const auto* constructor : owner->getConstructors()) {
            if (std::ranges::equal(
                constructor->getParameters(),
                member.getParameters(),
                [](const auto& first, const auto& second) { return first.type == second.type; }
            )) {

                return constructor->getId();
            }
        }
    } else {
        const auto& name = member.getKind() == CompositeMemberKind::Variable ?
            owner->getInitializerName() : member.getName();
        for (const auto* method : owner->getMethods()) {
            if (
                method->getShortName() == name &&
                (
                    member.getKind() == CompositeMemberKind::Variable ||
                    std::ranges::equal(
                        method->getParameters(),
                        member.getParameters(),
                        [](const auto& first, const auto& second) { return first.type == second.type; }
                    )
                )
            ) {

                return method->getId();
            }
        }
    }

    return CallableId::INVALID;
}

bool preParseCallableLines(
    CompilerContext* context,
    ScriptCallableBase* callable,
    const Tokenizer* source,
    const NomadIndex startLine,
    const NomadIndex endLine,
    const bool shortcut = false,
    const bool getter = false
) {
    Tokenizer tokens(context, source->getSourceName(), source->getSource());
    while (tokens.nextLine() && tokens.getLineIndex() < startLine) {}
    if (!shortcut) {
        tokens.nextLine();
    } else {
        if (tokens.is("private")) {
            tokens.next();
        }

        tokens.next();
        if (getter) {
            tokens.next();
        }
    }

    while (!tokens.isEndOfFile() && tokens.getLineIndex() < endLine + (shortcut ? 1 : 0)) {
        const auto statement = tokens.next().textValue;
        PreParseStatementFn preParser = nullptr;
        if (statement == "class" || statement == "struct" || statement == "hub" || statement == "open") {
            tokens.nextLine();
            continue;
        }

        ParseStatementFn parser = nullptr;
        StatementAvailability availability;
        if (
            context->getCompiler()->getParseStatementFn(statement, parser, availability) &&
            availability != StatementAvailability::Interpreter &&
            context->getCompiler()->getPreParseStatementFn(statement, preParser) &&
            preParser != nullptr &&
            !preParser(context, callable, &tokens, PreParsePhase::Signatures)
        ) {

            return false;
        }

        tokens.nextLine();
    }

    return true;
}

bool parseCallableBody(
    CompilerContext* context,
    ScriptCallableBase* callable,
    const Tokenizer* source,
    const NomadIndex startLine,
    const NomadIndex endLine,
    const bool endsAtSet
) {
    if (!preParseCallableLines(context, callable, source, startLine, endLine)) {
        return false;
    }

    Tokenizer tokens(context, source->getSourceName(), source->getSource());
    while (tokens.nextLine() && tokens.getLineIndex() < startLine) {}
    tokens.nextLine();
    auto body = parseFunBody(context, callable, &tokens, startLine, endsAtSet);
    if (!body) {

        return false;
    }

    context->getCompiler()->setFunctionBody(callable->getId(), std::move(body));

    return true;
}

bool readShortcutBody(
    CompilerContext* context,
    Tokenizer* tokens,
    std::vector<CompositeMemberSourceLine>& sourceLines
) {
    auto depth = parser::countBlockOpenings(context->getCompiler(), tokens);
    sourceLines.push_back(takeSourceLine(tokens));
    while (depth > 0) {
        if (!tokens->nextLine()) {
            context->addError("Unexpected end of file in property shortcut callback: expected 'end'", tokens);

            return false;
        }

        if (tokens->is("end")) {
            --depth;
        } else {
            depth += parser::countBlockOpenings(context->getCompiler(), tokens);
        }

        sourceLines.push_back(takeSourceLine(tokens));
    }

    return true;
}

bool parseShortcutBody(
    CompilerContext* context,
    ScriptCallableBase* callable,
    const Tokenizer* source,
    const NomadIndex startLine,
    const NomadIndex endLine,
    const bool getter
) {
    if (!preParseCallableLines(context, callable, source, startLine, endLine, true, getter)) {
        return false;
    }

    Tokenizer tokens(context, source->getSourceName(), source->getSource());
    while (tokens.nextLine() && tokens.getLineIndex() < startLine) {}
    if (tokens.is("private")) {
        tokens.next();
    }

    tokens.next();
    if (getter) {
        tokens.next();
    }

    const ParserBlockScope scope(*context, callable, nullptr, false);
    auto body = std::make_unique<FunctionNode>(startLine, 0);
    if (getter) {
        auto expression = parser::parseExpression(context, callable, &tokens);
        if (!expression || !parser::expectEndOfLine(context, callable, &tokens, startLine)) {
            return false;
        }

        body->addStatement(std::make_unique<ReturnStatementNode>(startLine, 0, std::move(expression)));
    } else {
        auto statement = parser::parseLine(context, callable, &tokens);
        if (!statement || !parser::expectEndOfLine(context, callable, &tokens, startLine)) {
            return false;
        }

        body->addStatement(std::move(statement));
    }

    body->setEndSpan(endLine, tokens.getColumnIndex());
    context->getCompiler()->setFunctionBody(callable->getId(), std::move(body));

    return true;
}

} // namespace

bool CompositeMemberDeclaration::isShortcut() const {
    return m_shortcut;
}

void CompositeMemberDeclaration::setShortcut(const bool shortcut, const NomadIndex getterEndLine) {
    m_shortcut = shortcut;
    m_getterEndLine = getterEndLine;
}

NomadIndex CompositeMemberDeclaration::getGetterEndLine() const {
    return m_shortcut ? m_getterEndLine :
        (m_setterLine != NOMAD_INVALID_INDEX ? m_setterLine : getEndLine());
}

std::unique_ptr<CompositeMemberDeclaration> parsePropertyMember(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadStringView ownerDescription,
    const MemberVisibility visibility,
    const NomadIndex line,
    const NomadIndex column
) {
    NomadString name;
    if (!readMemberName(context, tokens, ownerDescription, name)) {
        return nullptr;
    }

    const auto shortcut = !tokens->endOfLine();
    std::vector<CompositeMemberSourceLine> sourceLines;
    auto setterLine = NOMAD_INVALID_INDEX;
    auto setterVisibility = visibility;
    auto getterEndLine = NOMAD_INVALID_INDEX;
    if (shortcut) {
        if (!readShortcutBody(context, tokens, sourceLines)) {
            return nullptr;
        }

        getterEndLine = tokens->getLineIndex();
        const auto next = tokens->peekNextLine();
        const auto setterIndex = !next.empty() && next[0].textValue == "private" ? NomadIndex{1} : NomadIndex{0};
        if (next.size() > setterIndex && next[setterIndex].textValue == "set" &&
            (next.size() == setterIndex + 1 || next[setterIndex + 1].textValue != "=")) {
            tokens->nextLine();
            setterLine = tokens->getLineIndex();
            if (setterIndex != 0) {
                setterVisibility = MemberVisibility::Private;
                tokens->next();
            }

            tokens->next();
            if (tokens->endOfLine()) {
                context->addError("A shortcut property requires a shortcut setter statement", tokens);

                return nullptr;
            }

            if (!readShortcutBody(context, tokens, sourceLines)) {
                return nullptr;
            }
        }
    } else if (!readCallableBody(
        context, function, tokens, ownerDescription, sourceLines, setterVisibility, &setterLine
    )) {
        return nullptr;
    }

    auto member = std::make_unique<CompositeMemberDeclaration>(
        line, column, CompositeMemberKind::Property, std::move(name), std::vector<Parameter>{}, std::move(sourceLines)
    );
    member->setVisibility(visibility);
    member->setSetterVisibility(setterVisibility);
    member->setSetterLine(setterLine);
    member->setShortcut(shortcut, getterEndLine);
    member->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());

    return member;
}

bool parsePropertyBodies(
    CompilerContext* context,
    ScriptCallableBase* getter,
    ScriptCallableBase* setter,
    const Tokenizer* source,
    CompositeMemberDeclaration& member
) {
    if (member.isShortcut()) {
        if (!parseShortcutBody(context, getter, source, member.getLine(), member.getGetterEndLine(), true)) {
            return false;
        }

        return setter == nullptr ||
            parseShortcutBody(context, setter, source, member.getSetterLine(), member.getEndLine(), false);
    }

    if (!parseCallableBody(context, getter, source, member.getLine(), member.getGetterEndLine(), true)) {
        return false;
    }

    return setter == nullptr ||
        parseCallableBody(context, setter, source, member.getSetterLine(), member.getEndLine(), false);
}

CallableId CompositeMemberDeclaration::getCallableId() const {

    return m_callableId;
}

void CompositeMemberDeclaration::setCallableId(const CallableId id) {
    m_callableId = id;
}

MemberVariableId CompositeMemberDeclaration::getMemberId() const {

    return m_memberId;
}

void CompositeMemberDeclaration::setMemberId(const MemberVariableId id) {
    m_memberId = id;
}

const Expression* CompositeMemberDeclaration::getInitializer() const {

    return m_initializer.get();
}

Expression* CompositeMemberDeclaration::getInitializer() {

    return m_initializer.get();
}

void CompositeMemberDeclaration::setInitializer(std::unique_ptr<Expression> initializer) {
    m_initializer = std::move(initializer);
}

CompositeMemberDeclaration::CompositeMemberDeclaration(
    const NomadIndex line,
    const NomadIndex column,
    const CompositeMemberKind kind,
    NomadString name,
    std::vector<Parameter> parameters,
    std::vector<CompositeMemberSourceLine> sourceLines,
    NomadString documentation
):
    AstNode(line, column),
    m_kind(kind),
    m_name(std::move(name)),
    m_documentation(std::move(documentation)),
    m_parameters(std::move(parameters)),
    m_sourceLines(std::move(sourceLines))
{}

CompositeMemberKind CompositeMemberDeclaration::getKind() const {

    return m_kind;
}

const NomadString& CompositeMemberDeclaration::getName() const {

    return m_name;
}

const NomadString& CompositeMemberDeclaration::getDocumentation() const {
    return m_documentation;
}

MemberVisibility CompositeMemberDeclaration::getVisibility() const {
    return m_visibility;
}

void CompositeMemberDeclaration::setVisibility(const MemberVisibility visibility) {
    m_visibility = visibility;
}

MemberVisibility CompositeMemberDeclaration::getSetterVisibility() const {
    return m_visibility == MemberVisibility::Private ? m_visibility : m_setterVisibility;
}

void CompositeMemberDeclaration::setSetterVisibility(const MemberVisibility visibility) {
    m_setterVisibility = visibility;
}

const std::vector<Parameter>& CompositeMemberDeclaration::getParameters() const {

    return m_parameters;
}

const NativeFunctionTemplateSignature* CompositeMemberDeclaration::getFunctionTemplateSignature() const {
    return m_functionTemplateSignature ? &*m_functionTemplateSignature : nullptr;
}

void CompositeMemberDeclaration::setFunctionTemplateSignature(NativeFunctionTemplateSignature signature) {
    m_functionTemplateSignature = std::move(signature);
}

bool CompositeMemberDeclaration::conflictsWith(const CompositeMemberDeclaration& other) const {
    if (m_name != other.m_name) {

        return false;
    }

    if (m_kind == CompositeMemberKind::Indexer && other.m_kind == CompositeMemberKind::Indexer) {
        return m_parameters.size() == other.m_parameters.size();
    }

    if (
        m_kind == CompositeMemberKind::Variable ||
        other.m_kind == CompositeMemberKind::Variable ||
        m_kind == CompositeMemberKind::Property ||
        other.m_kind == CompositeMemberKind::Property
    ) {

        return true;
    }

    return std::ranges::equal(m_parameters, other.m_parameters, [](const auto& first, const auto& second) {

        return first.type == second.type;
    });
}

const std::vector<CompositeMemberSourceLine>& CompositeMemberDeclaration::getSourceLines() const {

    return m_sourceLines;
}

NomadIndex CompositeMemberDeclaration::getSetterLine() const {

    return m_setterLine;
}

void CompositeMemberDeclaration::setSetterLine(const NomadIndex line) {
    m_setterLine = line;
}

bool CompositeMemberDeclaration::isNative() const {
    return m_native;
}

const Type* CompositeMemberDeclaration::getDeclaredType() const {
    return m_declaredType;
}

void CompositeMemberDeclaration::setNative(const Type* declaredType) {
    m_native = true;
    m_declaredType = declaredType;
}

std::unique_ptr<CompositeMemberDeclaration> parseCompositeMember(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadStringView ownerDescription,
    const bool resolveParameters
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    if (!tokens->expect(TokenType::Identifier)) {

        return nullptr;
    }

    const auto presentField = tokens->is("present");
    auto visibility = MemberVisibility::Public;
    if (tokens->is("private") || presentField) {
        visibility = presentField ? MemberVisibility::Public : MemberVisibility::Private;
        tokens->next();
        if (!tokens->expect(TokenType::Identifier)) {
            return nullptr;
        }
    }

    if (
        presentField &&
        (
            isNativeDeclaration(tokens) ||
            tokens->is("init") ||
            tokens->is("fun") ||
            tokens->is("prop")
        )
    ) {
        context->addError("'present' is only allowed on stored class or struct fields", tokens);

        return nullptr;
    }

    if (isNativeDeclaration(tokens)) {
        tokens->next();

        return parseNativeMember(
            context, function, tokens, ownerDescription, visibility, resolveParameters, line, column
        );
    }

    auto kind = CompositeMemberKind::Variable;
    NomadString name;
    if (tokens->is("init")) {
        kind = CompositeMemberKind::Constructor;
        name = tokens->next().textValue;
    } else {
        if (tokens->is("prop")) {
            tokens->next();

            return parsePropertyMember(context, function, tokens, ownerDescription, visibility, line, column);
        } else if (tokens->is("fun")) {
            tokens->next();
            kind = CompositeMemberKind::Method;
        }

        if (!readMemberName(context, tokens, ownerDescription, name)) {

            return nullptr;
        }

        if (kind == CompositeMemberKind::Method && name == "init") {
            context->addError("Use 'init' without 'fun' to declare a constructor", tokens);

            return nullptr;
        }
    }

    std::vector<Parameter> parameters;
    std::vector<CompositeMemberSourceLine> sourceLines;
    NomadString documentation;
    const Type* declaredType = nullptr;
    auto setterLine = NOMAD_INVALID_INDEX;
    auto setterVisibility = presentField ? MemberVisibility::Private : visibility;
    if (kind == CompositeMemberKind::Variable) {
        documentation = getDeclarationDocumentation(*tokens, line).value_or("");
        if (tokens->is(":")) {
            tokens->next();
            if (resolveParameters) {
                declaredType = parser::parseType(context, tokens);
                if (declaredType == nullptr) {
                    return nullptr;
                }

                if (declaredType->isVoid() || declaredType->getActualType() != declaredType) {
                    context->addError("Stored fields require a concrete non-void value type", tokens);

                    return nullptr;
                }
            } else {
                while (!tokens->endOfLine()) {
                    tokens->next();
                }
            }

            if (!parser::expectEndOfLine(context, function, tokens)) {
                return nullptr;
            }
        } else {
            if (!tokens->expect("=")) {

                return nullptr;
            }

            if (tokens->endOfLine()) {
                context->addError(NomadString{ownerDescription} + " field '" + name + "' requires an initializer", tokens);

                return nullptr;
            }

            auto depth = parser::countBlockOpenings(context->getCompiler(), tokens);
            sourceLines.push_back(takeSourceLine(tokens));
            while (depth > 0) {
                if (!tokens->nextLine()) {
                    context->addError(
                        "Unexpected end of file in " + stringToLowerAscii(ownerDescription) +
                            " field initializer: expected 'end'",
                        tokens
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
            context,
            function,
            tokens,
            ownerDescription,
            sourceLines,
            setterVisibility,
            kind == CompositeMemberKind::Property ? &setterLine : nullptr
        )) {

            return nullptr;
        }
    }

    auto member = std::make_unique<CompositeMemberDeclaration>(
        line,
        column,
        kind,
        std::move(name),
        std::move(parameters),
        std::move(sourceLines),
        std::move(documentation)
    );
    member->setVisibility(visibility);
    member->setDeclaredType(declaredType);
    member->setSetterVisibility(setterVisibility);
    member->setSetterLine(setterLine);
    member->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());

    return member;
}

bool parseCompositeMemberBody(
    CompilerContext* context,
    const CompositeType* owner,
    const Tokenizer* source,
    CompositeMemberDeclaration& member,
    const NomadStringView ownerDescription
) {
    const auto id = findMemberCallable(owner, member);
    if (member.isNative()) {
        if (id.isInvalid()) {
            context->addError(
                NomadString{ownerDescription} + " foreign member '" + member.getName() + "' has no registered signature",
                source->getSourceName(), member.getLine(), member.getColumn()
            );

            return false;
        }

        member.setCallableId(id);

        return true;
    }

    auto* callable = context->getRuntime()->getScriptCallable(id);
    if (callable == nullptr) {
        context->addError(
            NomadString{ownerDescription} + " member '" + member.getName() + "' has no registered signature",
            source->getSourceName(), member.getLine(), member.getColumn()
        );

        return false;
    }

    member.setCallableId(id);
    if (member.getKind() == CompositeMemberKind::Variable) {
        if (member.getDeclaredType() != nullptr) {
            return true;
        }

        Tokenizer tokens(context, source->getSourceName(), source->getSource());
        while (tokens.nextLine() && tokens.getLineIndex() < member.getLine()) {}
        if (tokens.is("private") || tokens.is("present")) {
            tokens.next();
        }

        tokens.next();
        if (!tokens.expect("=")) {

            return false;
        }

        const ParserBlockScope scope(*context, callable, nullptr, true, true);
        auto initializer = parser::parseExpression(context, callable, &tokens);
        if (!initializer || !parser::expectEndOfLine(context, callable, &tokens, member.getLine())) {

            return false;
        }

        member.setInitializer(std::move(initializer));

        return true;
    }

    const auto property = member.getKind() == CompositeMemberKind::Property;
    if (property) {
        auto* setter = context->getRuntime()->getScriptCallable(
            owner->getProperty(member.getName())->getSetterMethodId()
        );

        return parsePropertyBodies(context, callable, setter, source, member);
    }

    return parseCallableBody(context, callable, source, member.getLine(), member.getEndLine(), false);
}

} // namespace nomad
