// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/FunctionTemplate.hpp>

#include <nomad/compiler/CallableValidation.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/Type.hpp>

#include <algorithm>
#include <memory>
#include <utility>

namespace nomad {

namespace {

bool validatePattern(
    const Runtime& runtime,
    const TypePattern& pattern,
    const NomadIndex parameterCount,
    std::vector<bool>& referenced,
    NomadString& error,
    const bool nested = false,
    const NomadIndex depth = 0
) {
    if (depth >= 64) {
        error = "Type nesting exceeds the maximum depth of 64";

        return false;
    }

    if (const auto* type = std::get_if<const Type*>(&pattern.type)) {
        if (
            !pattern.arguments.empty() ||
            !runtime.getTypeManager().ownsType(*type) ||
            (nested && ((*type)->isVoid() || (*type)->isInternal() || (*type)->isStruct()))
        ) {
            error = "Type pattern requires a registered type valid at this position";

            return false;
        }

        return true;
    }

    if (const auto* parameter = std::get_if<TypeParameterIndex>(&pattern.type)) {
        if (!pattern.arguments.empty() || parameter->index >= parameterCount) {
            error = "Type pattern refers to an invalid type parameter";

            return false;
        }

        referenced[parameter->index] = true;

        return true;
    }

    const auto& name = std::get<NomadString>(pattern.type);
    const auto count = runtime.getTypeManager().getParameterizedTypeArgumentCount(name);
    if (!count || *count != pattern.arguments.size()) {
        error = "Type pattern has an unknown family or incorrect type argument count for '" + name + "'";

        return false;
    }

    for (const auto& argument : pattern.arguments) {
        if (!validatePattern(runtime, argument, parameterCount, referenced, error, true, depth + 1)) {
            return false;
        }
    }

    return true;
}

bool inferPattern(
    const Runtime& runtime,
    const TypePattern& pattern,
    const Type* argument,
    std::vector<const Type*>& bindings,
    NomadString& error
) {
    if (argument == nullptr) {
        return true;
    }

    if (!runtime.getTypeManager().ownsType(argument)) {
        error = "Argument type belongs to another runtime or is unresolved";

        return false;
    }

    if (const auto* type = std::get_if<const Type*>(&pattern.type)) {
        if (!(*type)->acceptsArgument(argument)) {
            error = "Expected '" + (*type)->getSourceTypeName() + "', received '" + argument->getSourceTypeName() + "'";

            return false;
        }

        return true;
    }

    if (const auto* parameter = std::get_if<TypeParameterIndex>(&pattern.type)) {
        if (argument->isVoid() || argument->isInternal()) {
            error = "Type arguments must be non-void, public value types";

            return false;
        }

        auto& binding = bindings[parameter->index];
        if (binding != nullptr && !binding->sameType(argument)) {
            error = "Conflicting type arguments '" + binding->getSourceTypeName() +
                "' and '" + argument->getSourceTypeName() + "'";

            return false;
        }

        if (binding == nullptr) {
            binding = argument;
        }

        return true;
    }

    const auto& family = std::get<NomadString>(pattern.type);
    const auto name = runtime.getTypeManager().getParameterizedTypeName(argument);
    const auto typeArguments = runtime.getTypeManager().getTypeArguments(argument);
    if (!name || *name != family || typeArguments.size() != pattern.arguments.size()) {
        error = "Expected an instance of type family '" + family + "'";

        return false;
    }

    for (auto index = NomadIndex{0}; index < typeArguments.size(); ++index) {
        if (!inferPattern(runtime, pattern.arguments[index], typeArguments[index], bindings, error)) {
            return false;
        }
    }

    return true;
}

const Type* substitutePattern(
    Runtime& runtime,
    const TypePattern& pattern,
    const std::vector<const Type*>& bindings
) {
    if (const auto* type = std::get_if<const Type*>(&pattern.type)) {
        return *type;
    }

    if (const auto* parameter = std::get_if<TypeParameterIndex>(&pattern.type)) {
        return bindings[parameter->index];
    }

    std::vector<const Type*> arguments;
    for (const auto& argument : pattern.arguments) {
        arguments.push_back(substitutePattern(runtime, argument, bindings));
    }

    const auto* type = runtime.getTypeManager().getParameterizedType(std::get<NomadString>(pattern.type), arguments);
    if (type == nullptr) {
        throw NomadException("Cannot substitute foreign function type pattern");
    }

    return type;
}

} // namespace

bool validateNativeFunctionTemplate(
    const Runtime& runtime,
    const std::vector<Parameter>& parameters,
    const NativeFunctionTemplateSignature& signature,
    NomadString& error
) {
    if (signature.typeParameters.empty() || parameters.size() != signature.parameters.size()) {
        error = "A foreign function template requires type parameters and matching parameter patterns";

        return false;
    }

    for (auto index = NomadIndex{0}; index < signature.typeParameters.size(); ++index) {
        const auto& name = signature.typeParameters[index];
        if (
            name.empty() ||
            name.find('.') != NomadString::npos ||
            std::ranges::find(signature.typeParameters.begin(), signature.typeParameters.begin() + index, name) !=
                signature.typeParameters.begin() + index
        ) {
            error = "Type parameter names must be distinct, nonempty and unqualified";

            return false;
        }
    }

    std::vector<bool> referenced(signature.typeParameters.size(), false);
    for (auto index = NomadIndex{0}; index < parameters.size(); ++index) {
        const auto& parameter = parameters[index];
        const auto& pattern = signature.parameters[index];
        if (
            parameter.name.empty() ||
            parameter.type != pattern.getConcreteType() ||
            (parameter.type != nullptr && parameter.type->isVoid()) ||
            !validatePattern(runtime, pattern, referenced.size(), referenced, error)
        ) {
            if (error.empty()) {
                error = "Invalid foreign function template parameter '" + parameter.name + "'";
            }

            return false;
        }
    }

    if (std::ranges::find(referenced, false) != referenced.end()) {
        error = "Every type parameter must appear in a parameter annotation";

        return false;
    }

    return validatePattern(runtime, signature.returnType, referenced.size(), referenced, error) &&
        validateCallbackParameterOrder(parameters, error);
}

NativeFunctionTemplateInference inferNativeFunctionTemplate(
    Runtime& runtime,
    const NativeFunctionTemplate& function,
    const std::vector<OverloadArgument>& arguments,
    const bool sourceCall
) {
    NativeFunctionTemplateInference result;
    const auto sourceParameters = sourceCall ?
        getSourceCallParameters(runtime, function.getParameters()) : std::vector<const Parameter*>{};
    const auto parameterCount = sourceCall ? sourceParameters.size() : function.getParameterCount();
    if (parameterCount != arguments.size()) {
        result.status = ResolveStatus::NoMatchingArity;

        return result;
    }

    const auto& signature = function.getSignature();
    result.typeArguments.resize(signature.typeParameters.size(), nullptr);
    for (auto index = NomadIndex{0}; index < arguments.size(); ++index) {
        const auto parameterIndex = sourceCall ?
            static_cast<NomadIndex>(sourceParameters[index] - function.getParameters().data()) : index;
        if (!inferPattern(runtime, signature.parameters[parameterIndex], arguments[index].type, result.typeArguments, result.error)) {
            result.error = "Cannot infer foreign function '" + function.getQualifiedName() + "': " + result.error;
            result.typeArguments.clear();

            return result;
        }
    }

    for (auto index = NomadIndex{0}; index < result.typeArguments.size(); ++index) {
        if (result.typeArguments[index] == nullptr) {
            result.status = ResolveStatus::UnresolvedArguments;
            result.error = "Cannot infer type parameter '" + signature.typeParameters[index] +
                "' for foreign function '" + function.getQualifiedName() + "'";
            result.typeArguments.clear();

            return result;
        }
    }

    try {
        for (auto index = NomadIndex{0}; index < function.getParameterCount(); ++index) {
            auto parameter = function.getParameters()[index];
            parameter.type = substitutePattern(runtime, signature.parameters[index], result.typeArguments);
            result.parameters.push_back(std::move(parameter));
        }

        result.returnType = substitutePattern(runtime, signature.returnType, result.typeArguments);
    } catch (const NomadException& error) {
        result.error = "Cannot specialize foreign function '" + function.getQualifiedName() + "': " + error.what();
        result.typeArguments.clear();
        result.parameters.clear();

        return result;
    }

    if (!validateCallbackParameterOrder(result.parameters, result.error)) {
        result.error = "Cannot specialize foreign function '" + function.getQualifiedName() + "': " + result.error;

        return result;
    }

    if (runtime.getFunctionOverloadCount(runtime.getFunctionLookupKey(function.getId())) > 1) {
        for (const auto& parameter : result.parameters) {
            if (!isOverloadableShape(runtime.getParameterShape(parameter.type))) {
                result.error = "Parameter '" + parameter.name + "' cannot take part in overloading";

                return result;
            }
        }
    }

    result.status = ResolveStatus::Resolved;

    return result;
}

ResolveResult resolveCallableCandidates(
    const Runtime& runtime,
    const std::span<const Callable* const> candidates,
    const std::vector<OverloadArgument>& arguments,
    const bool sourceCall
) {
    ResolveResult result;
    for (const auto& argument : arguments) {
        result.argumentTypes.push_back(argument.type);
    }

    if (candidates.empty()) {
        return result;
    }

    for (const auto* callable : candidates) {
        result.candidates.push_back(callable->getId());
        const auto* function = callable->getType() == CallableType::Function ?
            static_cast<const Function*>(callable) : nullptr;
        const auto* native = function != nullptr ? function->asNativeFunction() : nullptr;
        if (
            (native != nullptr && !native->isSignatureResolved()) ||
            (function != nullptr && function->asNativeFunctionTemplate() != nullptr)
        ) {
            result.status = ResolveStatus::UnresolvedSignature;

            return result;
        }
    }

    std::vector<CallableId> exactMatches;
    std::vector<CallableId> compatibleMatches;
    auto pendingMatch = false;
    auto hasArity = false;
    for (const auto* callable : candidates) {
        const auto sourceParameters = sourceCall ?
            getSourceCallParameters(runtime, callable->getParameters()) : std::vector<const Parameter*>{};
        const auto parameterCount = sourceCall ? sourceParameters.size() : callable->getParameterCount();
        if (parameterCount != arguments.size()) {
            continue;
        }

        hasArity = true;
        auto isExact = true;
        auto isCompatible = true;
        auto isPending = false;
        for (auto index = NomadIndex{0}; index < arguments.size(); ++index) {
            const auto& argument = arguments[index];
            const auto* parameterType = sourceCall ?
                sourceParameters[index]->type : callable->getParameters()[index].type;
            if (argument.callbackParameterCount) {
                const auto* callback = parameterType != nullptr ? parameterType->asCallback() : nullptr;
                if (callback == nullptr || callback->getParameterCount() != *argument.callbackParameterCount) {
                    isCompatible = false;

                    break;
                }
            }

            if (argument.pending) {
                isPending = true;

                continue;
            }

            if (argument.type == nullptr || parameterType == argument.type) {
                continue;
            }

            isExact = false;
            if (parameterType == nullptr || !parameterType->acceptsArgument(argument.type)) {
                isCompatible = false;

                break;
            }
        }

        if (!isCompatible) {
            continue;
        }

        if (isPending) {
            pendingMatch = true;
        } else if (isExact) {
            exactMatches.push_back(callable->getId());
        } else {
            compatibleMatches.push_back(callable->getId());
        }
    }

    const auto& matches = exactMatches.empty() ? compatibleMatches : exactMatches;
    if (pendingMatch) {
        result.status = ResolveStatus::UnresolvedArguments;
    } else if (matches.size() == 1) {
        result.status = ResolveStatus::Resolved;
        result.id = matches.front();
    } else if (matches.size() > 1) {
        result.status = ResolveStatus::Ambiguous;
        result.candidates = matches;
    } else {
        result.status = hasArity ? ResolveStatus::NoMatchingTypes : ResolveStatus::NoMatchingArity;
    }

    return result;
}

ResolveResult resolveFunctionTemplates(
    Runtime& runtime,
    const std::vector<CallableId>& candidates,
    const std::vector<OverloadArgument>& arguments,
    const bool sourceCall
) {
    std::vector<const Callable*> callables;
    std::vector<std::unique_ptr<NativeFunction>> previews;
    std::vector<std::pair<CallableId, NativeFunctionTemplateInference>> inferences;
    NomadString inferenceError;
    auto hasArity = false;
    auto pending = false;
    for (const auto id : candidates) {
        const auto* function = runtime.getFunction(id);
        if (function == nullptr) {
            const auto* callable = runtime.getCallable(id);
            if (callable != nullptr) {
                callables.push_back(callable);
            }

            continue;
        }

        const auto* declaration = function->asNativeFunctionTemplate();
        if (declaration == nullptr) {
            callables.push_back(function);

            continue;
        }

        const auto parameterCount = sourceCall ?
            getSourceCallParameters(runtime, function->getParameters()).size() : function->getParameterCount();
        hasArity = hasArity || parameterCount == arguments.size();
        auto inference = inferNativeFunctionTemplate(runtime, *declaration, arguments, sourceCall);
        if (!inference.isResolved()) {
            pending = pending || inference.status == ResolveStatus::UnresolvedArguments;
            if (candidates.size() == 1) {
                inferenceError = inference.error;
            }

            continue;
        }

        auto preview = std::make_unique<NativeFunction>(
            id, function->getQualifiedName(), NativeFunctionFn{}, inference.parameters,
            inference.returnType, function->getDoc()
        );
        callables.push_back(preview.get());
        previews.push_back(std::move(preview));
        inferences.emplace_back(id, std::move(inference));
    }

    auto result = resolveCallableCandidates(runtime, callables, arguments, sourceCall);
    if (pending) {
        result.status = ResolveStatus::UnresolvedArguments;
        result.id = CallableId::INVALID;
    }

    if (!result.isResolved()) {
        if (result.status == ResolveStatus::UnknownName && !candidates.empty()) {
            result.status = hasArity ? ResolveStatus::NoMatchingTypes : ResolveStatus::NoMatchingArity;
        }

        result.error = std::move(inferenceError);
        if (result.candidates.empty()) {
            result.candidates = candidates;
        }

        return result;
    }

    for (const auto& [id, inference] : inferences) {
        if (id == result.id) {
            result.id = runtime.specializeNativeFunctionTemplate(
                id, inference.typeArguments, inference.parameters, inference.returnType
            );

            break;
        }
    }

    return result;
}

} // namespace nomad
