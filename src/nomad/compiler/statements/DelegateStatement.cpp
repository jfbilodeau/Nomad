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
    const NomadString& ownerName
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
        context->addError("Class delegate names must be unqualified", tokens);

        return false;
    }

    name = ownerName.empty() ? context->qualifyDeclaration(name) : ownerName + "." + name;
    auto* runtime = context->getRuntime();
    if (phase == PreParsePhase::Declarations) {
        if (runtime->getDelegateId(name).isValid()) {
            context->addError("Delegate '" + name + "' is already declared", tokens);

            return false;
        }

        if (runtime->declareDelegate(name).isInvalid()) {
            context->addError("Cannot declare delegate '" + name + "': name is reserved or already declared", tokens);

            return false;
        }

        return true;
    }

    const ClassType* receiverType = nullptr;
    const auto separator = name.rfind('.');
    const auto* owner = separator != NomadString::npos ?
        runtime->getTypeByName(name.substr(0, separator)) : nullptr;
    if (owner != nullptr) {
        if (
            !owner->isClass() ||
            owner->asCallback() != nullptr ||
            owner->asDelegate() != nullptr
        ) {
            context->addError("A receiver delegate must belong to a class", tokens);

            return false;
        }

        receiverType = owner->asClassType();
        if (ownerName.empty() && !receiverType->isOpen()) {
            context->addError("External delegate declarations require an open class", tokens);

            return false;
        }

        const auto memberName = name.substr(separator + 1);
        if (
            receiverType->getMethod(memberName) != nullptr ||
            receiverType->getProperty(memberName) != nullptr ||
            receiverType->getVariable(memberName) != nullptr
        ) {
            context->addError("Delegate '" + name + "' conflicts with an existing class member", tokens);

            return false;
        }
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
        if (const auto* privateType = runtime->getInaccessibleType(type)) {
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
    return preParseDelegateDeclaration(context, function, tokens, phase, {});
}

bool preParseClassDelegateStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase,
    const NomadString& ownerName
) {
    return preParseDelegateDeclaration(context, function, tokens, phase, ownerName);
}

} // namespace nomad
