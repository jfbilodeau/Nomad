// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/statements/DelegateStatement.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/Tokenizer.hpp>

namespace nomad {

namespace {

bool preParseDelegateDeclaration(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase,
    const NomadString& ownerName,
    const MemberVisibility visibility
) {
    NomadString name;
    if (!tokens->nextIdentifier(name)) {
        return false;
    }

    if (context->getRuntime()->getKeywordId(name).isValid()) {
        context->addError("Delegate name '" + name + "' is a reserved keyword", tokens);

        return false;
    }

    if (!ownerName.empty() && name.find('.') != NomadString::npos) {
        context->addError("Message names must be unqualified", tokens);

        return false;
    }

    name = ownerName.empty() ? context->qualifyDeclaration(name) : ownerName + "." + name;
    auto* runtime = context->getRuntime();
    const auto separator = name.rfind('.');
    const auto* owner = separator != NomadString::npos ?
        runtime->getTypeByName(name.substr(0, separator)) : nullptr;
    const ClassType* receiverType = nullptr;
    if (ownerName.empty() && owner != nullptr) {
        context->addError("Delegates belong at root or hub scope; declare a message inside a class", tokens);

        return false;
    }

    if (!ownerName.empty()) {
        receiverType = owner != nullptr ? owner->asClassType() : nullptr;
        if (
            receiverType == nullptr ||
            owner->asCallback() != nullptr ||
            owner->asDelegate() != nullptr
        ) {
            context->addError("Messages may only be declared inside classes", tokens);

            return false;
        }

        const auto memberName = name.substr(separator + 1);
        if (
            memberName == "init" ||
            receiverType->getMethod(memberName) != nullptr ||
            receiverType->getProperty(memberName) != nullptr ||
            receiverType->getVariable(memberName) != nullptr
        ) {
            context->addError("Message '" + name + "' conflicts with an existing class member", tokens);

            return false;
        }
    }

    if (phase == PreParsePhase::Declarations) {
        if (runtime->getDelegateId(name).isValid()) {
            context->addError("Delegate '" + name + "' is already declared", tokens);

            return false;
        }

        const auto id = runtime->declareDelegate(name, receiverType);
        if (id.isInvalid()) {
            context->addError("Cannot declare delegate '" + name + "': name is reserved or already declared", tokens);

            return false;
        }

        auto* callback = static_cast<FunctionType*>(runtime->getTypeManager().getMutableClassType(
            runtime->getDelegateDefinition(id)->callbackType
        ));
        callback->setVisibility(visibility);

        return true;
    }

    std::vector<Parameter> parameters;
    if (!parser::parseParameters(context, tokens, parameters, "return")) {
        return false;
    }

    for (const auto& parameter : parameters) {
        if (parameter.type->getActualType() != parameter.type) {
            context->addError("Caller-information annotations require a concrete callable, not a delegate signature", tokens);

            return false;
        }
    }

    const auto* returnType = runtime->getVoidType();
    if (tokens->is("return")) {
        tokens->next();
        returnType = parser::parseType(context, tokens);

        if (returnType == nullptr) {
            return false;
        }
    }

    if (!parser::expectEndOfLine(context, function, tokens)) {
        return false;
    }

    const auto checkPublicType = [&](const Type* type) {
        const auto privateScope = visibility == MemberVisibility::Private ||
            (owner != nullptr && runtime->getInaccessibleType(owner) != nullptr);
        if (const auto* privateType = runtime->getInaccessibleType(
            type,
            privateScope ? tokens->getSourceName() : NomadString{},
            privateScope ? owner : nullptr
        )) {
            context->addError(
                "Public delegate '" + name + "' exposes private type '" +
                    runtime->getDeclarationName(privateType->getTypeName()) + "'",
                tokens
            );

            return false;
        }

        return true;
    };

    if (!checkPublicType(returnType)) {
        return false;
    }

    std::vector<DelegateParameter> definitions;
    
    for (const auto& parameter : parameters) {
        if (parameter.type->isVoid() || !checkPublicType(parameter.type)) {
            context->addError("Delegate parameters require non-void public types", tokens);

            return false;
        }

        definitions.push_back({parameter.name, parameter.type->getId(), parameter.type->getSourceTypeName()});
    }

    if (!runtime->resolveDelegateSignature(
        runtime->getDelegateId(name),
        definitions,
        returnType,
        receiverType
    )) {
        context->addError("Cannot resolve delegate '" + name + "'", tokens);

        return false;
    }

    return true;
}

} // namespace

bool preParseDelegateStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    return preParseDelegateDeclaration(context, function, tokens, phase, {}, MemberVisibility::Public);
}

bool preParseClassMessageStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase,
    const NomadString& ownerName,
    const MemberVisibility visibility
) {
    return preParseDelegateDeclaration(context, function, tokens, phase, ownerName, visibility);
}

} // namespace nomad
