// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/CallableValidation.hpp>

#include <nomad/script/FunctionResolution.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/Type.hpp>

#include <algorithm>

namespace nomad {

std::vector<const Parameter*> getSourceCallParameters(
    const Runtime& runtime,
    const std::span<const Parameter> parameters
) {
    std::vector<const Parameter*> explicitParameters;
    for (const auto& parameter : parameters) {
        if (!isSourceParameter(runtime.getParameterShape(parameter.type))) {
            explicitParameters.push_back(&parameter);
        }
    }

    return explicitParameters;
}

bool haveSameParameterTypes(const std::vector<Parameter>& first, const std::vector<Parameter>& second) {
    return std::ranges::equal(first, second, {}, &Parameter::type, &Parameter::type);
}

bool haveSameSourceParameterTypes(
    const Runtime& runtime,
    const std::span<const Parameter> first,
    const std::span<const Parameter> second
) {
    const auto firstParameters = getSourceCallParameters(runtime, first);
    const auto secondParameters = getSourceCallParameters(runtime, second);
    const auto parameterType = [](const Parameter* parameter) { return parameter->type; };

    return std::ranges::equal(firstParameters, secondParameters, {}, parameterType, parameterType);
}

bool validateCallbackParameterOrder(const std::span<const Parameter> parameters, NomadString& error) {
    auto hasCallback = false;
    for (const auto& parameter : parameters) {
        if (parameter.type != nullptr && parameter.type->asCallback() != nullptr) {
            hasCallback = true;
        } else if (hasCallback && parameter.type != nullptr) {
            error = "Parameter '" + parameter.name + "' cannot follow callback parameters";

            return false;
        }
    }

    return true;
}

bool validateCallbackOverload(
    const std::vector<Parameter>& existing,
    const std::vector<Parameter>& parameters,
    NomadString& error
) {
    if (!validateCallbackParameterOrder(existing, error) || !validateCallbackParameterOrder(parameters, error)) {
        return false;
    }

    auto existingCallbackStart = existing.size();
    auto callbackStart = parameters.size();
    while (
        existingCallbackStart > 0 &&
        existing[existingCallbackStart - 1].type != nullptr &&
        existing[existingCallbackStart - 1].type->asCallback() != nullptr
    ) {
        --existingCallbackStart;
    }

    while (
        callbackStart > 0 &&
        parameters[callbackStart - 1].type != nullptr &&
        parameters[callbackStart - 1].type->asCallback() != nullptr
    ) {
        --callbackStart;
    }

    if (
        existing.size() - existingCallbackStart != parameters.size() - callbackStart ||
        !std::equal(
            existing.begin() + existingCallbackStart,
            existing.end(),
            parameters.begin() + callbackStart,
            [](const auto& previous, const auto& candidate) { return previous.type == candidate.type; }
        )
    ) {
        error = "Overloads must have identical trailing callback parameters; use different callable names";

        return false;
    }

    return true;
}

bool canOverloadCallable(
    const Runtime& runtime,
    const NomadString& name,
    const std::vector<Parameter>& parameters,
    NomadString& error,
    const CallableId excludedId,
    const NativeFunctionTemplateSignature* signature
) {
    for (NomadIndex index = 0; index < parameters.size(); ++index) {
        if (!isOverloadableShape(runtime.getParameterShape(parameters[index].type))) {
            error = "parameter '" + parameters[index].name + "' cannot take part in overloading";

            return false;
        }
    }

    std::vector<CallableId> overloads;
    runtime.getFunctionIds(name, overloads);
    const auto sourceParameters = getSourceCallParameters(runtime, parameters);

    for (const auto id : overloads) {
        if (id == excludedId) {
            continue;
        }

        const auto* existingFunction = runtime.getFunction(id);
        for (const auto& parameter : existingFunction->getParameters()) {
            if (!isOverloadableShape(runtime.getParameterShape(parameter.type))) {
                error = "parameter '" + parameter.name + "' cannot take part in overloading";

                return false;
            }
        }

        const auto* existingTemplate = existingFunction->asNativeFunctionTemplate();
        auto sameTypes = haveSameSourceParameterTypes(runtime, parameters, existingFunction->getParameters());
        if (signature != nullptr && existingTemplate != nullptr) {
            const auto existingParameters = getSourceCallParameters(runtime, existingFunction->getParameters());
            sameTypes = sourceParameters.size() == existingParameters.size();
            for (auto index = NomadIndex{0}; sameTypes && index < sourceParameters.size(); ++index) {
                const auto parameterIndex = sourceParameters[index] - parameters.data();
                const auto existingIndex = existingParameters[index] - existingFunction->getParameters().data();
                sameTypes = signature->parameters[parameterIndex] ==
                    existingTemplate->getSignature().parameters[existingIndex];
            }
        }

        if (sameTypes) {
            error = "an overload with the same parameter types is already registered";

            return false;
        }
    }

    return true;
}

bool validateFunctionOverload(const Runtime& runtime, const CallableId id, NomadString& error) {
    const auto* function = runtime.getFunction(id);
    if (function == nullptr) {
        throw NomadException("Cannot validate function overload: invalid function ID");
    }

    const auto& name = runtime.getFunctionLookupKey(id);
    if (runtime.getFunctionOverloadCount(name) < 2) {
        return true;
    }

    return canOverloadCallable(
        runtime,
        name,
        function->getParameters(),
        error,
        id
    );
}

bool canRegisterMemberSignature(
    const Runtime& runtime,
    const NomadString& name,
    const MemberType type,
    const std::vector<Parameter>& parameters,
    NomadString& error
) {
    if (type != MemberType::Property && type != MemberType::Method) {
        error = "member must be a property or method";

        return false;
    }

    if (type == MemberType::Property && !parameters.empty()) {
        error = "properties cannot take parameters";

        return false;
    }

    if (const auto existing = runtime.getMemberSignature(name)) {
        const auto& existingParameters = existing->parameters;
        if (existingParameters.size() != parameters.size()) {
            error = "members sharing a name must take the same number of parameters";

            return false;
        }

        for (NomadIndex index = 0; index < parameters.size(); ++index) {
            const auto candidateShape = runtime.getParameterShape(parameters[index].type);
            const auto existingShape = runtime.getParameterShape(existingParameters[index].type);

            if (candidateShape != existingShape) {
                error = "members sharing a name must agree on the kind of every parameter";

                return false;
            }

            if (candidateShape != ParameterShape::Value && parameters[index].type != existingParameters[index].type) {
                error = "members sharing a name must agree on parser-dependent parameter types";

                return false;
            }
        }
    }

    return true;
}

void completeNativeFunctionSignatures(Runtime& runtime) {
    const auto& typeManager = runtime.getTypeManager();
    std::vector<NativeFunction*> pending;
    for (
        auto id = runtime.getFirstNativeFunctionId();
        id != CallableId::INVALID;
        id = runtime.getNextNativeFunctionId(id)
    ) {
        auto* function = runtime.getNativeFunction(id);
        if (!function->isSignatureResolved()) {
            if (
                !typeManager.ownsType(function->getReturnType()) ||
                std::ranges::any_of(
                    function->getParameters(),
                    [&typeManager](const auto& parameter) {
                        return !typeManager.ownsType(parameter.type);
                    }
                )
            ) {
                throw NomadException("Native function '" + function->getQualifiedName() + "' has an unresolved signature");
            }

            pending.push_back(function);
        }
    }

    for (const auto* function : pending) {
        NomadString error;
        if (!validateCallbackParameterOrder(function->getParameters(), error)) {
            throw NomadException("Cannot resolve native function '" + function->getQualifiedName() + "': " + error);
        }

        const auto& lookupKey = runtime.getFunctionLookupKey(function->getId());
        if (runtime.getFunctionOverloadCount(lookupKey) > 1) {
            if (
                !canOverloadCallable(
                    runtime,
                    lookupKey,
                    function->getParameters(),
                    error,
                    function->getId()
                )
            ) {
                throw NomadException("Cannot resolve native function '" + function->getQualifiedName() + "': " + error);
            }
        }
    }

    for (auto* function : pending) {
        function->completeSignatureResolution();
    }
}

} // namespace nomad
