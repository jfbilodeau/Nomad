// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/StructDeclaration.hpp>

#include <nomad/compiler/CallableDocumentation.hpp>
#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/NativeDeclaration.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/StructFieldInitializerStatement.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/StructType.hpp>

#include <algorithm>
#include <utility>

namespace nomad {

namespace {

bool parseStructDefinition(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    NomadString& name,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>>& members,
    const bool resolveParameters
) {
    if (!tokens->nextIdentifier(name)) {

        return false;
    }

    if (context->getRuntime()->getKeywordId(name).isValid()) {
        context->addError("Struct name '" + name + "' is a reserved keyword", tokens);

        return false;
    }

    if (!parser::expectEndOfLine(context, function, tokens)) {

        return false;
    }

    name = context->getCompiler()->getDeclarationName(context, name);
    while (tokens->nextLine()) {
        if (tokens->is(TokenType::Identifier) && tokens->is("end")) {
            tokens->next();

            return parser::expectEndOfLine(context, function, tokens);
        }

        if (tokens->endOfLine()) {
            continue;
        }

        auto member = parseCompositeMember(context, function, tokens, "Struct", resolveParameters);
        if (!member) {

            return false;
        }

        if (resolveParameters && std::ranges::any_of(members, [&member](const auto& existing) {

            return member->conflictsWith(*existing);
        })) {
            context->addError(
                "Duplicate struct member '" + member->getName() + "'",
                tokens->getSourceName(), member->getLine(), member->getColumn()
            );

            return false;
        }

        members.push_back(std::move(member));
    }

    context->addError("Unexpected end of file in struct '" + name + "': expected 'end'", tokens);

    return false;
}

bool preDeclareStruct(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    NomadString name;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members;
    if (!parseStructDefinition(context, function, tokens, name, members, false)) {

        return false;
    }

    if (
        context->getCompiler()->getIdentifierType(name, nullptr) != IdentifierType::Unknown ||
        context->getRuntime()->registerStruct(name).isInvalid()
    ) {
        context->addError("Cannot declare struct '" + name + "': identifier is already declared or invalid", tokens);

        return false;
    }

    return true;
}

bool registerStructMemberSignatures(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    const auto declarationLine = tokens->getLineIndex();
    NomadString name;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members;
    if (!parseStructDefinition(context, function, tokens, name, members, true)) {

        return false;
    }

    auto* runtime = context->getRuntime();
    const auto* registeredType = runtime->getTypeByName(name);
    const auto* type = registeredType != nullptr ? registeredType->asStructType() : nullptr;
    if (type == nullptr) {
        context->addError("Struct '" + name + "' has no registered struct type", tokens);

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
        if (member->isNative()) {
            if (!registerNativeMember(context, type, *member, member->getName(), tokens)) {
                return false;
            }

            continue;
        }

        if (member->getKind() == CompositeMemberKind::Property) {
            const auto prefix = "$" + member->getName();
            const auto getterId = runtime->registerScriptStructMethod(
                type->getId(), prefix + "$get", {}, tokens->getSourceName(), tokens->getSource()
            );
            auto setterId = CallableId::INVALID;
            if (member->getSetterLine() != NOMAD_INVALID_INDEX) {
                setterId = runtime->registerScriptStructMethod(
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
                ) : PropertyId::INVALID;
                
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
                getterId, function->getId(), CompilationCallableTarget::PropertyGetter
            );
            continue;
        }

        for (const auto& parameter : member->getParameters()) {
            if (parameter.name == "this") {
                context->addError(
                    "'this' names the struct receiver and cannot be a parameter",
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
            id = runtime->registerScriptStructMethod(
                type->getId(), initializerName, {}, tokens->getSourceName(), tokens->getSource()
            );
        } else if (member->getKind() == CompositeMemberKind::Constructor) {
            id = runtime->registerScriptStructConstructor(
                type->getId(), member->getParameters(), tokens->getSourceName(), tokens->getSource()
            );
        } else {
            id = runtime->registerScriptStructMethod(
                type->getId(),
                member->getName(),
                member->getParameters(),
                tokens->getSourceName(),
                tokens->getSource()
            );
        }

        if (id.isInvalid()) {
            context->addError(
                "Cannot register struct member '" + member->getName() + "'",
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

    if (!initializerRegistered) {
        const auto id = runtime->registerScriptStructMethod(
            type->getId(), initializerName, {}, tokens->getSourceName(), tokens->getSource()
        );
        if (id.isInvalid()) {
            context->addError("Cannot register struct initializer", tokens);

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
        const auto id = runtime->registerScriptStructConstructor(
            type->getId(), {}, tokens->getSourceName(), tokens->getSource()
        );
        if (id.isInvalid()) {
            context->addError("Cannot register default struct constructor", tokens);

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

bool parseStructMemberBodies(
    CompilerContext* context,
    const StructType* type,
    const Tokenizer* source,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>>& members
) {
    auto initializerBody = std::make_unique<FunctionNode>(source->getLineIndex(), source->getColumnIndex());
    for (auto& member : members) {
        if (!parseCompositeMemberBody(context, type, source, *member, "Struct")) {

            return false;
        }

        if (member->getKind() == CompositeMemberKind::Variable && member->getInitializer() != nullptr) {
            initializerBody->addStatement(std::make_unique<StructFieldInitializerStatement>(member.get()));
        }
    }

    context->getCompiler()->setFunctionBody(type->getInitializer()->getId(), std::move(initializerBody));

    return true;
}

} // namespace

StructDeclaration::StructDeclaration(
    const NomadIndex line,
    const NomadIndex column,
    const StructType* type,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members
):
    CompositeDeclaration(line, column, type, std::move(members))
{
}

const StructType* StructDeclaration::getType() const {

    return getCompositeType()->asStructType();
}

void StructDeclaration::onResolve(CompilerContext* context, ScriptCallableBase*) {
    for (const auto& member : getMembers()) {
        if (
            !member->isNative() &&
            member->getKind() == CompositeMemberKind::Variable &&
            (member->getInitializer() != nullptr || member->getDeclaredType() != nullptr)
        ) {
            auto* initializer = member->getInitializer();
            auto* callable = context->getRuntime()->getScriptCallable(member->getCallableId());
            if (initializer == nullptr || initializer->resolve(context, callable)) {
                const auto* variable = context->getCompiler()->resolveStructField(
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

bool preParseStructStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (phase == PreParsePhase::Declarations) {

        return preDeclareStruct(context, function, tokens);
    }

    return registerStructMemberSignatures(context, function, tokens);
}

std::unique_ptr<Statement> parseStructStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    const auto line = tokens->getLineIndex();
    const auto column = tokens->getColumnIndex();
    if (context->currentBodyEndsAtEnd() || !context->isFunctionRoot(function)) {
        context->addError("Structs may only be declared at script level or inside a hub", tokens);

        return nullptr;
    }

    NomadString name;
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members;
    if (!parseStructDefinition(context, function, tokens, name, members, true)) {

        return nullptr;
    }

    if (context->getCompiler()->getIdentifierType(name, nullptr) != IdentifierType::Unknown) {
        context->addError("Cannot declare struct '" + name + "': identifier is already declared", tokens);

        return nullptr;
    }

    const auto* registeredType = context->getRuntime()->getTypeByName(name);
    const auto* type = registeredType != nullptr ? registeredType->asStructType() : nullptr;
    if (type == nullptr) {
        context->addError("Struct '" + name + "' has no registered struct type", tokens);

        return nullptr;
    }

    if (!parseStructMemberBodies(context, type, tokens, members)) {

        return nullptr;
    }

    auto declaration = std::make_unique<StructDeclaration>(line, column, type, std::move(members));
    declaration->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());

    return declaration;
}

} // namespace nomad
