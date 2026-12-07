// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/statements/DelegateStatement.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/Tokenizer.hpp>

namespace nomad {

bool preParseDelegateStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    NomadString name;
    if (!tokens->nextIdentifier(name)) {
        return false;
    }

    if (context->getRuntime()->getKeywordId(name).isValid()) {
        context->addError("Delegate name '" + name + "' is a reserved keyword", tokens);

        return false;
    }

    name = context->qualifyDeclaration(name);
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

    std::vector<Parameter> parameters;
    if (!parser::parseParameters(context, tokens, parameters, "return")) {
        return false;
    }

    for (const auto& parameter : parameters) {
        if (parameter.callerInformation != CallerInformation::None) {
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

    if (!runtime->resolveDelegateSignature(runtime->getDelegateId(name), definitions, returnType)) {
        context->addError("Cannot resolve delegate '" + name + "'", tokens);

        return false;
    }

    return true;
}

} // namespace nomad
