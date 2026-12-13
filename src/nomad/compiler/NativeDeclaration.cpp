// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/NativeDeclaration.hpp>

#include <nomad/compiler/CallableDocumentation.hpp>
#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/ClassDeclaration.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/CompositeMemberDeclaration.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/Runtime.hpp>

#include <nomad/system/String.hpp>

#include <algorithm>
#include <utility>
#include <vector>

namespace nomad {

namespace {

bool parseFunctionTemplateParameters(
    CompilerContext* context,
    Tokenizer* tokens,
    std::vector<Parameter>& parameters,
    NativeFunctionTemplateSignature& signature
) {
    while (!tokens->endOfLine() && !tokens->is("return")) {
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

        TypePattern pattern;
        if (!parser::parseTypePattern(context, tokens, pattern, signature.typeParameters, true)) {
            return false;
        }

        parameters.push_back(defParameter(name, pattern.getConcreteType(), ""));
        signature.parameters.push_back(std::move(pattern));
    }

    NomadString error;
    if (!validateCallbackParameterOrder(parameters, error)) {
        context->addError(error, tokens);

        return false;
    }

    return true;
}

std::vector<ParameterDefinition> parameterDefinitions(const std::vector<Parameter>& parameters) {
    std::vector<ParameterDefinition> definitions;
    for (const auto& parameter : parameters) {
        definitions.push_back({
            parameter.type->getId(),
            parameter.name,
            parameter.doc
        });
    }

    return definitions;
}

bool checkPublicNativeTypes(
    CompilerContext* context,
    const CompositeType* owner,
    const CompositeMemberDeclaration& member,
    const NomadString& name,
    const Tokenizer* source
) {
    auto* runtime = context->getRuntime();
    if (
        member.getVisibility() == MemberVisibility::Private ||
        (owner != nullptr && runtime->getInaccessibleType(owner) != nullptr)
    ) {
        return true;
    }

    const auto check = [&](const Type* type) {
        if (const auto* privateType = runtime->getInaccessibleType(type)) {
            context->addError(
                "Public foreign declaration '" + name + "' exposes private type '" +
                    runtime->getDeclarationName(privateType->getTypeName()) + "'",
                source->getSourceName(), member.getLine(), member.getColumn()
            );

            return false;
        }

        return true;
    };
    const auto checkPattern = [&](const auto& self, const TypePattern& pattern) -> bool {
        if (const auto* type = pattern.getConcreteType(); type != nullptr && !check(type)) {
            return false;
        }

        for (const auto& argument : pattern.arguments) {
            if (!self(self, argument)) {
                return false;
            }
        }

        return true;
    };
    if (const auto* signature = member.getFunctionTemplateSignature()) {
        for (const auto& parameter : signature->parameters) {
            if (!checkPattern(checkPattern, parameter)) {
                return false;
            }
        }

        return checkPattern(checkPattern, signature->returnType);
    }

    for (const auto& parameter : member.getParameters()) {
        if (!check(parameter.type)) {
            return false;
        }
    }

    return check(member.getDeclaredType());
}

bool checkNativeScope(CompilerContext* context, ScriptCallableBase* function, Tokenizer* tokens) {
    if (!context->isFunctionRoot(function) || context->currentBodyEndsAtEnd()) {
        context->addError("Foreign declarations require a script, hub, class, or struct declaration scope", tokens);

        return false;
    }

    return true;
}

} // namespace

bool isNativeDeclaration(const Tokenizer* tokens) {
    if (tokens->getTokenCount() == 0) {
        return false;
    }

    const auto index = tokens->getTokenAt(0) == "private" ? NomadIndex{1} : NomadIndex{0};
    if (
        tokens->getTokenCount() <= index + 1 ||
        tokens->getTokenTypeAt(index) != TokenType::Identifier ||
        tokens->getTokenAt(index) != "foreign"
    ) {
        return false;
    }

    const auto& declaration = tokens->getTokenAt(index + 1);

    return declaration == "fun" || declaration == "prop" || declaration == "init" || declaration == "class";
}

std::unique_ptr<CompositeMemberDeclaration> parseNativeMember(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const NomadStringView ownerDescription,
    const MemberVisibility visibility,
    const bool resolveParameters,
    const NomadIndex line,
    const NomadIndex column
) {
    CompositeMemberKind kind;
    if (tokens->is("fun")) {
        kind = CompositeMemberKind::Method;
    } else if (tokens->is("prop")) {
        kind = CompositeMemberKind::Property;
    } else if (tokens->is("init") && ownerDescription != "Function") {
        kind = CompositeMemberKind::Constructor;
    } else {
        context->addError("Expected fun, prop, or init after 'foreign'", tokens);

        return nullptr;
    }

    NomadString name;
    if (kind == CompositeMemberKind::Constructor) {
        name = tokens->next().textValue;
    } else {
        tokens->next();
        if (kind == CompositeMemberKind::Property && tokens->is("[")) {
            if (ownerDescription != "Class") {
                context->addError("Foreign indexers require a class declaration scope", tokens);

                return nullptr;
            }

            kind = CompositeMemberKind::Indexer;
            name = "[]";
        } else {
            if (!tokens->nextIdentifier(name)) {
                return nullptr;
            }

            if (
                ((ownerDescription != "Function" || kind == CompositeMemberKind::Property) &&
                    name.find('.') != NomadString::npos) ||
                context->getRuntime()->getKeywordId(name).isValid() ||
                (kind == CompositeMemberKind::Method && name == "init" && ownerDescription != "Function")
            ) {
                context->addError("Foreign declaration requires an unqualified, non-reserved member name", tokens);

                return nullptr;
            }
        }
    }

    std::vector<Parameter> parameters;
    const auto* declaredType = context->getRuntime()->getVoidType();
    NativeFunctionTemplateSignature signature;
    signature.returnType.type = declaredType;
    const auto allowTemplate = kind == CompositeMemberKind::Method && ownerDescription == "Function" &&
        context->getCompiler()->getObjectScriptClass(function) == nullptr;
    if (kind == CompositeMemberKind::Indexer) {
        tokens->next();
        if (!resolveParameters) {
            while (!tokens->endOfLine()) {
                tokens->next();
            }
        } else {
            if (!parser::parseParameters(context, tokens, parameters, "]") || !tokens->expect("]")) {
                return nullptr;
            }

            if (parameters.empty()) {
                context->addError("Foreign indexers require at least one index parameter", tokens);

                return nullptr;
            }
        }
    }

    if (
        kind == CompositeMemberKind::Property ||
        (kind == CompositeMemberKind::Indexer && resolveParameters)
    ) {
        if (!tokens->expect(":")) {
            return nullptr;
        }

        if (resolveParameters) {
            declaredType = parser::parseType(context, tokens);
            if (declaredType == nullptr || declaredType->isVoid()) {
                context->addError("Foreign property requires a non-void value type", tokens);

                return nullptr;
            }
        } else {
            while (!tokens->endOfLine()) {
                tokens->next();
            }
        }
    } else if (kind != CompositeMemberKind::Indexer && resolveParameters) {
        const auto parsed = allowTemplate ?
            parseFunctionTemplateParameters(context, tokens, parameters, signature) :
            parser::parseParameters(context, tokens, parameters, "return");
        if (!parsed) {
            return nullptr;
        }

        if (tokens->is("return")) {
            if (kind == CompositeMemberKind::Constructor) {
                context->addError("Foreign constructors have no return annotation", tokens);

                return nullptr;
            }

            tokens->next();
            if (allowTemplate) {
                if (!parser::parseTypePattern(context, tokens, signature.returnType, signature.typeParameters, false)) {
                    return nullptr;
                }

                declaredType = signature.returnType.getConcreteType();
            } else {
                declaredType = parser::parseType(context, tokens);
                if (declaredType == nullptr) {
                    return nullptr;
                }
            }
        }
    } else {
        while (!tokens->endOfLine()) {
            tokens->next();
        }
    }

    auto setterLine = NOMAD_INVALID_INDEX;
    auto setterVisibility = visibility;
    if (
        resolveParameters &&
        (kind == CompositeMemberKind::Property || kind == CompositeMemberKind::Indexer) &&
        (tokens->is("set") || tokens->is("private"))
    ) {
        if (kind == CompositeMemberKind::Indexer) {
            context->addError("Foreign indexer declarations are read-only; set is not supported", tokens);

            return nullptr;
        }

        if (tokens->is("private")) {
            setterVisibility = MemberVisibility::Private;
            tokens->next();
        }

        if (!tokens->expect("set")) {
            return nullptr;
        }

        setterLine = line;
    }

    if (!parser::expectEndOfLine(context, function, tokens)) {
        return nullptr;
    }

    auto member = std::make_unique<CompositeMemberDeclaration>(
        line, column, kind, std::move(name), std::move(parameters), std::vector<CompositeMemberSourceLine>{}
    );
    member->setNative(declaredType);
    if (!signature.typeParameters.empty()) {
        member->setFunctionTemplateSignature(std::move(signature));
    }

    member->setVisibility(visibility);
    member->setSetterVisibility(setterVisibility);
    member->setSetterLine(setterLine);

    member->setEndSpan(tokens->getLineIndex(), tokens->getColumnIndex());

    return member;
}

bool registerNativeMember(
    CompilerContext* context,
    const CompositeType* owner,
    CompositeMemberDeclaration& member,
    const NomadString& name,
    const Tokenizer* source
) {
    auto* runtime = context->getRuntime();
    if (!checkPublicNativeTypes(context, owner, member, name, source)) {
        return false;
    }

    for (const auto& parameter : member.getParameters()) {
        if (owner != nullptr && parameter.name == "this") {
            context->addError("Foreign member parameters cannot be named 'this'", source);

            return false;
        }
    }

    auto id = CallableId::INVALID;
    if (member.getKind() == CompositeMemberKind::Indexer) {
        const auto documentation = getDeclarationDocumentation(*source, member.getLine()).value_or(NomadString{});
        const auto* type = owner != nullptr ? owner->asClassType() : nullptr;
        if (type == nullptr) {
            context->addError("Foreign indexers require a class declaration scope", source);

            return false;
        }

        const auto getterName = "$indexer" + toString(member.getParameters().size()) + "$get";
        id = runtime->declareNativeMethod(type->getId(), {
            .name = getterName,
            .parameters = parameterDefinitions(member.getParameters()),
            .returnTypeId = member.getDeclaredType()->getId(),
            .function = nullptr,
            .documentation = documentation
        });
        std::vector<TypeId> indexTypes;
        for (const auto& parameter : member.getParameters()) {
            indexTypes.push_back(parameter.type->getId());
        }

        if (
            id.isInvalid() ||
            runtime->registerNativeClassIndexer(type->getId(), {
                .valueTypeId = member.getDeclaredType()->getId(),
                .indexTypes = std::move(indexTypes),
                .getter = {},
                .setter = {},
                .documentation = documentation,
                .getterMethodId = id
            }).isInvalid()
        ) {
            context->addError("Cannot declare foreign indexer for '" + type->getTypeName() + "'", source);

            return false;
        }
    } else if (member.getKind() == CompositeMemberKind::Constructor) {
        if (owner != nullptr) {
            id = runtime->declareNativeConstructor(owner->getId(), {
                .parameters = parameterDefinitions(member.getParameters()),
                .function = nullptr,
                .documentation = ""
            });
        }
    } else if (member.getKind() == CompositeMemberKind::Method) {
        if (owner != nullptr) {
            id = runtime->declareNativeMethod(
                owner->getId(), {
                    .name = name,
                    .parameters = parameterDefinitions(member.getParameters()),
                    .returnTypeId = member.getDeclaredType()->getId(),
                    .function = nullptr,
                    .documentation = ""
                }
            );
        } else if (const auto* signature = member.getFunctionTemplateSignature()) {
            id = runtime->declareNativeFunctionTemplate(name, member.getParameters(), *signature);
        } else {
            id = runtime->declareNativeFunction(name, member.getParameters(), member.getDeclaredType());
        }
    } else {
        const auto prefix = owner != nullptr ? "$" + name :
            runtime->getContainingHub(name) + "$" + member.getName();
        const auto* valueType = member.getDeclaredType();
        auto setterId = CallableId::INVALID;
        const auto hasSetter = member.getSetterLine() != NOMAD_INVALID_INDEX;
        if (owner != nullptr) {
            id = runtime->declareNativeMethod(
                owner->getId(), {
                    .name = prefix + "$get",
                    .parameters = {},
                    .returnTypeId = valueType->getId(),
                    .function = nullptr,
                    .documentation = "",
                }
            );
            if (hasSetter) {
                setterId = runtime->declareNativeMethod(owner->getId(), {
                    .name = prefix + "$set",
                    .parameters = {{valueType->getId(), "value", ""}},
                    .returnTypeId = runtime->getVoidType()->getId(),
                    .function = nullptr,
                    .documentation = "",
                });
            }
        } else {
            const auto* hub = runtime->getHub(runtime->getHubId(runtime->getContainingHub(name)));
            id = runtime->declareNativeFunction(prefix + "$get", {}, valueType);
            if (id.isValid()) {
                runtime->getNativeFunction(id)->setDeclaringHub(hub);
            }

            if (hasSetter) {
                setterId = runtime->declareNativeFunction(
                    prefix + "$set", {defParameter("value", valueType, "")}, runtime->getVoidType()
                );
                if (setterId.isValid()) {
                    runtime->getNativeFunction(setterId)->setDeclaringHub(hub);
                }
            }
        }

        if (id.isInvalid() || (hasSetter && setterId.isInvalid())) {
            context->addError("Cannot declare foreign property accessors for '" + name + "'", source);

            return false;
        }

        const auto propertyId = owner != nullptr ?
            runtime->registerAccessorProperty(owner->getId(), name, id, setterId) :
            runtime->registerHubAccessorProperty(name, id, setterId, source->getSourceName());
        if (propertyId.isInvalid()) {
            context->addError("Cannot declare foreign property '" + name + "'", source);

            return false;
        }

        auto* property = runtime->getTypeManager().getMutableProperty(propertyId);
        if (auto documentation = getDeclarationDocumentation(*source, member.getLine())) {
            property->setDocumentation(std::move(*documentation));
        }

        property->setVisibility(member.getVisibility());
        property->setSetterVisibility(member.getSetterVisibility());
        const auto qualifiedName = owner != nullptr ?
            runtime->getDeclarationName(owner->getTypeName()) + "." + name : runtime->getDeclarationName(name);
        const auto separator = qualifiedName.rfind('.');
        const auto accessorPrefix = qualifiedName.substr(0, separator + 1) + "$" + qualifiedName.substr(separator + 1);
        runtime->setCallableDeclarationSource(
            id, source->getSourceName(), context->getSourceIdentity(), accessorPrefix + "$get"
        );
        if (setterId.isValid()) {
            runtime->setCallableVisibility(setterId, member.getSetterVisibility());
            runtime->setCallableDeclarationSource(
                setterId, source->getSourceName(), context->getSourceIdentity(), accessorPrefix + "$set"
            );
        }
    }

    if (id.isInvalid()) {
        context->addError("Cannot declare foreign callable '" + name + "'", source);

        return false;
    }

    if (member.getKind() != CompositeMemberKind::Property) {
        runtime->setCallableDeclarationSource(
            id,
            source->getSourceName(),
            context->getSourceIdentity(),
            owner == nullptr ? runtime->getDeclarationName(name) : NomadString{}
        );
    }

    runtime->setCallableVisibility(id, member.getVisibility());
    member.setCallableId(id);

    if (
        member.getKind() == CompositeMemberKind::Method ||
        member.getKind() == CompositeMemberKind::Constructor
    ) {
        return parseCallableDocumentation(*context, *source, member.getLine(), id);
    }

    return true;
}

bool preParseNativeStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens,
    const PreParsePhase phase
) {
    if (tokens->is("class")) {
        tokens->next();

        return preParseForeignClassStatement(context, function, tokens, phase);
    }

    if (!isNativeDeclaration(tokens)) {
        return true;
    }

    const auto visibility = context->isPrivateDeclaration() ? MemberVisibility::Private : MemberVisibility::Public;
    auto member = parseNativeMember(
        context, function, tokens, "Function", visibility, phase == PreParsePhase::Signatures,
        tokens->getLineIndex(), tokens->getColumnIndex()
    );
    if (!member) {
        return false;
    }

    if (phase == PreParsePhase::Declarations) {
        return true;
    }

    const auto* owner = context->getCompiler()->getObjectScriptClass(function);
    if (member->getKind() == CompositeMemberKind::Property && context->getHub().empty() && owner == nullptr) {
        context->addError("Foreign properties require a class, struct, or hub", tokens);

        return false;
    }

    const auto name = owner != nullptr ? member->getName() :
        context->getCompiler()->getDeclarationName(context, member->getName());

    return registerNativeMember(context, owner, *member, name, tokens);
}

std::unique_ptr<Statement> parseNativeStatement(
    CompilerContext* context,
    ScriptCallableBase* function,
    Tokenizer* tokens
) {
    if (tokens->is("class")) {
        tokens->next();

        return parseForeignClassStatement(context, function, tokens);
    }

    if (!checkNativeScope(context, function, tokens)) {
        return nullptr;
    }

    const auto visibility = context->isPrivateDeclaration() ? MemberVisibility::Private : MemberVisibility::Public;
    auto member = parseNativeMember(
        context, function, tokens, "Function", visibility, true, tokens->getLineIndex(), tokens->getColumnIndex()
    );
    if (!member) {
        return nullptr;
    }

    const auto* owner = context->getCompiler()->getObjectScriptClass(function);
    const auto name = owner != nullptr ? member->getName() :
        context->getCompiler()->getDeclarationName(context, member->getName());
    if (member->getKind() == CompositeMemberKind::Property) {
        const auto* property = owner != nullptr ? owner->getProperty(name) : context->getRuntime()->getHubProperty(name);
        if (property == nullptr) {
            context->addError("Foreign property '" + name + "' has no registered declaration", tokens);

            return nullptr;
        }

        auto declaration = std::make_unique<PropertyDeclaration>(
            member->getLine(), member->getColumn(), name, property->getId()
        );
        declaration->setEndSpan(member->getEndLine(), member->getEndColumn());

        return declaration;
    }

    std::vector<const Type*> types;
    for (const auto& parameter : member->getParameters()) {
        types.push_back(parameter.type);
    }

    ResolveResult resolved;
    if (const auto* signature = member->getFunctionTemplateSignature()) {
        std::vector<CallableId> candidates;
        context->getRuntime()->getFunctionIds(name, candidates);
        for (const auto id : candidates) {
            const auto* declaration = context->getRuntime()->getNativeFunctionTemplate(id);
            if (declaration != nullptr && declaration->getSignature() == *signature) {
                resolved.status = ResolveStatus::Resolved;
                resolved.id = id;

                break;
            }
        }
    } else {
        resolved = owner != nullptr ? context->getRuntime()->resolveMethod(owner, name, types) :
            context->getRuntime()->resolveFunction(name, types);
    }

    if (!resolved.isResolved()) {
        context->addError("Foreign function '" + name + "' has no registered signature", tokens);

        return nullptr;
    }

    auto declaration = std::make_unique<FunctionDeclaration>(member->getLine(), member->getColumn(), name);
    declaration->setFunctionId(resolved.id);
    declaration->setEndSpan(member->getEndLine(), member->getEndColumn());

    return declaration;
}

} // namespace nomad
