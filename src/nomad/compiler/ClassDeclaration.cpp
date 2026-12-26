// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/ClassDeclaration.hpp>

#include <nomad/compiler/CallableDocumentation.hpp>
#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/ClassFieldInitializerStatement.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/NativeDeclaration.hpp>
#include <nomad/compiler/Parser.hpp>

#include <nomad/compiler/statements/DelegateStatement.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Runtime.hpp>

#include <algorithm>
#include <optional>
#include <utility>

namespace nomad {

namespace {

struct ClassMessageSource {
    NomadString source;
    NomadIndex line;
    MemberVisibility visibility;
};

bool parseClassDefinition(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    NomadString& name,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>>& members,
    const bool resolveParameters,
    const bool foreign = false,
    const std::optional<PreParsePhase> delegatePhase = std::nullopt,
    const ClassMode mode = ClassMode::Closed
) {
    if (!tokens->nextIdentifier(name)) {

        return false;
    }

    if (context->getRuntime()->getKeywordId(name).isValid()) {
        context->addError("Class name '" + name + "' is a reserved keyword", tokens);

        return false;
    }

    if (!parser::expectEndOfLine(context, function, tokens)) {

        return false;
    }

    name = context->getCompiler()->getDeclarationName(context, name);
    auto* runtime = context->getRuntime();
    std::vector<ClassMessageSource> messages;
    const CompilerTypeScope typeScope(*context, runtime->getTypeByName(name));
    while (tokens->nextLine()) {
        if (tokens->is(TokenType::Identifier) && tokens->is("end")) {
            tokens->next();
            if (!parser::expectEndOfLine(context, function, tokens)) {
                return false;
            }

            if (delegatePhase == PreParsePhase::Declarations) {
                // Validate the full class before publishing its owner and message types.
                if (
                    context->getCompiler()->getIdentifierType(name, nullptr) != IdentifierType::Unknown ||
                    (
                        foreign ? runtime->createNativeClass(
                            name, context->getCompilationTarget() == CompilationTarget::Analysis
                        ) : runtime->registerClass(name, mode)
                    ).isInvalid()
                ) {
                    context->addError("Cannot declare class '" + name + (foreign ?
                        "': identifier is already declared, invalid, or has no native factory" :
                        "': identifier is already declared or invalid"), tokens);

                    return false;
                }

                for (const auto& message : messages) {
                    Tokenizer declaration(context, tokens->getSourceName(), message.source, message.line);
                    if (!declaration.nextLine()) {
                        context->addError("Cannot read message declaration", tokens);

                        return false;
                    }

                    if (message.visibility == MemberVisibility::Private) {
                        declaration.next();
                    }

                    if (
                        !declaration.expect("message") ||
                        !preParseClassMessageStatement(
                            context,
                            function,
                            &declaration,
                            PreParsePhase::Declarations,
                            name,
                            message.visibility
                        )
                    ) {
                        return false;
                    }
                }
            }

            return true;
        }

        if (tokens->endOfLine()) {
            continue;
        }

        const auto tokenIndex = tokens->getCursor().tokenIndex;
        const auto privateDeclaration = tokens->is("private") &&
            tokenIndex + 1 < tokens->getTokenCount();
        const auto declaration = privateDeclaration ? tokens->getTokenAt(tokenIndex + 1) :
            tokens->currentToken().textValue;
        if (declaration == "delegate") {
            context->addError("Delegates belong at root or hub scope; declare a message inside a class", tokens);

            return false;
        }

        if (declaration == "message") {
            const auto visibility = privateDeclaration ? MemberVisibility::Private : MemberVisibility::Public;
            if (delegatePhase == PreParsePhase::Declarations) {
                messages.push_back({tokens->getLine(), tokens->getLineIndex(), visibility});
                while (!tokens->endOfLine()) {
                    tokens->next();
                }

                continue;
            }

            if (privateDeclaration) {
                tokens->next();
            }

            tokens->next();
            if (delegatePhase.has_value()) {
                if (!preParseClassMessageStatement(context, function, tokens, *delegatePhase, name, visibility)) {
                    return false;
                }
            } else {
                while (!tokens->endOfLine()) {
                    tokens->next();
                }
            }

            continue;
        }

        auto member = parseCompositeMember(context, function, tokens, "Class", resolveParameters);
        if (!member) {

            return false;
        }

        if (foreign && !member->isNative()) {
            context->addError("Foreign classes require foreign member declarations", tokens);

            return false;
        }

        if (resolveParameters && std::ranges::any_of(members, [&member](const auto& existing) {

            return member->conflictsWith(*existing);
        })) {
            context->addError(
                "Duplicate class member '" + member->getName() + "'",
                tokens->getSourceName(), member->getLine(), member->getColumn()
            );

            return false;
        }

        members.push_back(std::move(member));
    }

    context->addError("Unexpected end of file in class '" + name + "': expected 'end'", tokens);

    return false;
}

bool preDeclareClass(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const ClassMode mode,
    const bool foreign = false
) {
    NomadString name;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members;
    if (!parseClassDefinition(
        context,
        function,
        tokens,
        name,
        members,
        false,
        foreign,
        PreParsePhase::Declarations,
        mode
    )) {

        return false;
    }

    return true;
}

bool registerClassMemberSignatures(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const bool foreign = false
) {
    const auto declarationLine = tokens->getLineIndex();
    NomadString name;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members;
    if (!parseClassDefinition(
        context,
        function,
        tokens,
        name,
        members,
        true,
        foreign,
        PreParsePhase::Signatures
    )) {

        return false;
    }

    auto* runtime = context->getRuntime();
    const auto* registeredType = runtime->getTypeByName(name);
    const auto* type = registeredType != nullptr ? registeredType->asClassType() : nullptr;
    if (type == nullptr) {
        context->addError("Class '" + name + "' has no registered class type", tokens);

        return false;
    }

    if (auto documentation = getDeclarationDocumentation(*tokens, declarationLine)) {
        runtime->getTypeManager().getMutableCompositeType(type->getId())->setDocumentation(
            std::move(*documentation)
        );
    }

    const auto& initializerName = type->getInitializerName();
    auto initializerRegistered = type->getInitializer() != nullptr;
    for (const auto& member : members) {
        if (runtime->getDelegateId(name + "." + member->getName()).isValid()) {
            context->addError(
                "Class member '" + member->getName() + "' conflicts with a message",
                tokens->getSourceName(), member->getLine(), member->getColumn()
            );

            return false;
        }

        if (member->isNative()) {
            if (!registerNativeMember(context, type, *member, member->getName(), tokens)) {
                return false;
            }

            continue;
        }

        if (member->getKind() == CompositeMemberKind::Property) {
            const auto prefix = "$" + member->getName();
            const auto getterId = runtime->registerScriptClassMethod(
                type->getId(), prefix + "$get", {}, tokens->getSourceName(), tokens->getSource()
            );
            auto setterId = CallableId::INVALID;
            if (member->getSetterLine() != NOMAD_INVALID_INDEX) {
                setterId = runtime->registerScriptClassMethod(
                    type->getId(), prefix + "$set", {}, tokens->getSourceName(), tokens->getSource()
                );
                if (setterId.isInvalid()) {
                    context->addError("Cannot register setter for property '" + member->getName() + "'", tokens);

                    return false;
                }

                auto* setter = runtime->getScriptCallable(setterId);
                setter->addParameter("value", nullptr, "");
                setter->setHub(context->getHub());
                setter->setVisibility(member->getSetterVisibility());
                context->getCompiler()->registerMemberCompilation(
                    setterId, function->getId(), CompilationCallableTarget::PropertySetter
                );
            }

            const auto propertyId = getterId.isValid() ? 
                runtime->registerAccessorProperty(
                    type->getId(), 
                    member->getName(), 
                    getterId, 
                    setterId
                ) : 
                PropertyId::INVALID;

            if (propertyId.isInvalid()) {
                context->addError("Cannot register property '" + member->getName() + "'", tokens);

                return false;
            }

            auto* property = runtime->getTypeManager().getMutableProperty(propertyId);
            if (auto documentation = getDeclarationDocumentation(*tokens, member->getLine())) {
                property->setDocumentation(std::move(*documentation));
            }

            property->setVisibility(member->getVisibility());
            property->setSetterVisibility(member->getSetterVisibility());
            auto* getter = runtime->getScriptCallable(getterId);
            getter->setHub(context->getHub());
            getter->setVisibility(member->getVisibility());
            context->getCompiler()->registerMemberCompilation(
                getterId, 
                function->getId(), 
                CompilationCallableTarget::PropertyGetter
            );
            continue;
        }

        for (const auto& parameter : member->getParameters()) {
            if (parameter.name == "this") {
                context->addError(
                    "'this' names the class receiver and cannot be a parameter",
                    tokens->getSourceName(), member->getLine(), member->getColumn()
                );

                return false;
            }
        }

        const auto validateCallbackSignature = [&](const Callable* existing) {
            NomadString error;
            if (validateCallbackOverload(existing->getParameters(), member->getParameters(), error)) {
                return true;
            }

            context->addError(error, tokens->getSourceName(), member->getLine(), member->getColumn());

            return false;
        };
        if (member->getKind() == CompositeMemberKind::Constructor) {
            for (const auto* existing : type->getConstructors()) {
                if (!validateCallbackSignature(existing)) {
                    return false;
                }
            }
        } else if (member->getKind() == CompositeMemberKind::Method) {
            for (const auto* existing : type->getMethods()) {
                if (existing->getShortName() == member->getName() && !validateCallbackSignature(existing)) {
                    return false;
                }
            }
        }

        CallableId id;
        if (member->getKind() == CompositeMemberKind::Variable) {
            if (initializerRegistered) {
                continue;
            }

            initializerRegistered = true;
            id = runtime->registerScriptClassMethod(
                type->getId(), initializerName, {}, tokens->getSourceName(), tokens->getSource()
            );
        } else if (member->getKind() == CompositeMemberKind::Constructor) {
            id = runtime->registerScriptClassConstructor(
                type->getId(), member->getParameters(), tokens->getSourceName(), tokens->getSource()
            );
        } else {
            id = runtime->registerScriptClassMethod(
                type->getId(),
                member->getName(),
                member->getParameters(),
                tokens->getSourceName(),
                tokens->getSource()
            );
        }

        if (id.isInvalid()) {
            context->addError(
                "Cannot register class member '" + member->getName() + "'",
                tokens->getSourceName(), member->getLine(), member->getColumn()
            );

            return false;
        }

        auto* callable = runtime->getScriptCallable(id);
        callable->setHub(context->getHub());
        if (
            member->getKind() == CompositeMemberKind::Method ||
            member->getKind() == CompositeMemberKind::Constructor
        ) {
            callable->setVisibility(member->getVisibility());
            if (!parseCallableDocumentation(*context, *tokens, member->getLine(), id)) {
                return false;
            }
        }

        callable->setSourceLineRange(member->getLine(), member->getEndLine());
        const auto kind = member->getKind() == CompositeMemberKind::Variable ?
            CompilationCallableTarget::VariableInitializer :
            member->getKind() == CompositeMemberKind::Constructor ?
                CompilationCallableTarget::Constructor : CompilationCallableTarget::Function;
        context->getCompiler()->registerMemberCompilation(id, function->getId(), kind);
        if (member->getKind() == CompositeMemberKind::Variable) {
            auto body = std::make_unique<FunctionNode>(member->getLine(), member->getColumn());
            body->setEndSpan(member->getEndLine(), member->getEndColumn());
            context->getCompiler()->setFunctionBody(id, std::move(body));
        }
    }

    if (foreign) {
        return true;
    }

    if (!initializerRegistered) {
        const auto id = runtime->registerScriptClassMethod(
            type->getId(), initializerName, {}, tokens->getSourceName(), tokens->getSource()
        );
        if (id.isInvalid()) {
            context->addError("Cannot register class initializer", tokens);

            return false;
        }

        auto* callable = runtime->getScriptCallable(id);
        callable->setHub(context->getHub());
        context->getCompiler()->registerMemberCompilation(
            id, function->getId(), CompilationCallableTarget::VariableInitializer
        );
        context->getCompiler()->setFunctionBody(id, std::make_unique<FunctionNode>(0, 0));
    }

    if (type->getConstructors().empty()) {
        const auto id = runtime->registerScriptClassConstructor(
            type->getId(), {}, tokens->getSourceName(), tokens->getSource()
        );
        if (id.isInvalid()) {
            context->addError("Cannot register default class constructor", tokens);

            return false;
        }

        runtime->getScriptCallable(id)->setHub(context->getHub());
        context->getCompiler()->registerMemberCompilation(
            id, function->getId(), CompilationCallableTarget::Constructor
        );
        context->getCompiler()->setFunctionBody(id, std::make_unique<FunctionNode>(0, 0));
    }

    return true;
}

bool parseClassMemberBodies(
    CompilerContext* context,
    const ClassType* type,
    const Tokenizer* source,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>>& members
) {
    const CompilerTypeScope typeScope(*context, type);
    auto initializerBody = std::make_unique<FunctionNode>(source->getLineIndex(), source->getColumnIndex());
    for (auto& member : members) {
        if (!parseCompositeMemberBody(context, type, source, *member, "Class")) {

            return false;
        }

        if (member->getKind() == CompositeMemberKind::Variable && member->getInitializer() != nullptr) {
            initializerBody->addStatement(std::make_unique<ClassFieldInitializerStatement>(member.get()));
        }
    }

    context->getCompiler()->setFunctionBody(type->getInitializer()->getId(), std::move(initializerBody));

    return true;
}

} // namespace

ClassDeclaration::ClassDeclaration(
    const NomadIndex line,
    const NomadIndex column,
    const ClassType* type,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members
):
    CompositeDeclaration(line, column, type, std::move(members))
{
}

const ClassType* ClassDeclaration::getType() const {

    return getCompositeType()->asClassType();
}

void ClassDeclaration::onResolve(CompilerContext* context, ScriptCallableBase*) {
    for (const auto& member : getMembers()) {
        if (
            !member->isNative() &&
            member->getKind() == CompositeMemberKind::Variable &&
            (member->getInitializer() != nullptr || member->getDeclaredType() != nullptr)
        ) {
            auto* initializer = member->getInitializer();
            auto* callable = context->getRuntime()->getScriptCallable(member->getCallableId());
            if (initializer == nullptr || initializer->resolve(context, callable)) {
                const auto* variable = context->getCompiler()->resolveClassField(
                    context,
                    callable,
                    member->getName(),
                    initializer != nullptr ? initializer->getType() : member->getDeclaredType(),
                    true,
                    member->getLine(),
                    member->getColumn()
                );
                if (variable != nullptr) {
                    member->setMemberId(variable->getId());
                    context->getRuntime()->setVariableHasExplicitInitializer(variable->getId(), initializer != nullptr);
                    auto* mutableVariable = context->getRuntime()->getTypeManager().getMutableVariable(
                        variable->getId()
                    );
                    mutableVariable->setVisibility(member->getVisibility());
                    mutableVariable->setSetterVisibility(member->getSetterVisibility());
                    mutableVariable->setDocumentation(member->getDocumentation());
                }
            }
        }
    }
}

bool preParseOpenClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (phase == PreParsePhase::Declarations) {

        return preDeclareClass(context, function, tokens, ClassMode::Opened);
    }

    return registerClassMemberSignatures(context, function, tokens);
}

bool preParseClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (phase == PreParsePhase::Declarations) {

        return preDeclareClass(context, function, tokens, ClassMode::Closed);
    }

    return registerClassMemberSignatures(context, function, tokens);
}

bool preParseForeignClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (phase == PreParsePhase::Declarations) {
        return preDeclareClass(context, function, tokens, ClassMode::Closed, true);
    }

    return registerClassMemberSignatures(context, function, tokens, true);
}

namespace {

std::unique_ptr<Statement> parseClassDeclaration(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const bool foreign
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    if (context->currentBodyEndsAtEnd() || !context->isFunctionRoot(function)) {
        context->addError("Classes may only be declared at script level or inside a hub", tokens);

        return nullptr;
    }

    NomadString name;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members;
    if (!parseClassDefinition(context, function, tokens, name, members, true, foreign)) {

        return nullptr;
    }

    if (context->getCompiler()->getIdentifierType(name, nullptr) != IdentifierType::Unknown) {
        context->addError("Cannot declare class '" + name + "': identifier is already declared", tokens);

        return nullptr;
    }

    const auto* registeredType = context->getRuntime()->getTypeByName(name);
    const auto* type = registeredType != nullptr ? registeredType->asClassType() : nullptr;
    if (type == nullptr) {
        context->addError("Class '" + name + "' has no registered class type", tokens);

        return nullptr;
    }

    if (!foreign && !parseClassMemberBodies(context, type, tokens, members)) {

        return nullptr;
    }

    auto declaration = std::make_unique<ClassDeclaration>(line, column, type, std::move(members));
    declaration->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());

    return declaration;
}

} // namespace

std::unique_ptr<Statement> parseClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    return parseClassDeclaration(context, function, tokens, false);
}

std::unique_ptr<Statement> parseForeignClassStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    return parseClassDeclaration(context, function, tokens, true);
}

} // namespace nomad
