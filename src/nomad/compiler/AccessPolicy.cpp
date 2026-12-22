// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/AccessPolicy.hpp>

#include <nomad/script/Runtime.hpp>

#include <variant>

namespace nomad {

bool canAccessMember(
    const Runtime& runtime,
    const MemberReference& member,
    const Type* declaringType,
    const bool assignment,
    const NomadString& sourceName
) {
    if (const auto* variableId = std::get_if<MemberVariableId>(&member)) {
        const auto* variable = runtime.getVariable(*variableId);
        if (
            variable == nullptr ||
            runtime.getInaccessibleType(variable->getOwnerType(), sourceName, declaringType) != nullptr
        ) {
            return false;
        }

        const auto visibility = assignment ? variable->getSetterVisibility() : variable->getVisibility();

        return visibility == MemberVisibility::Public || variable->getOwnerType() == declaringType;
    }

    if (const auto* propertyId = std::get_if<PropertyId>(&member)) {
        const auto* property = runtime.getProperty(*propertyId);
        if (property == nullptr) {
            return false;
        }

        if (property->getDeclaringHub() != nullptr) {
            return runtime.canAccessHubProperty(property->getId(), sourceName, assignment);
        }

        if (runtime.getInaccessibleType(property->getOwnerType(), sourceName, declaringType) != nullptr) {
            return false;
        }

        const auto visibility = assignment ? property->getSetterVisibility() : property->getVisibility();

        return visibility == MemberVisibility::Public || property->getOwnerType() == declaringType;
    }

    const auto* method = runtime.getMethod(std::get<CallableId>(member));

    return method != nullptr &&
        runtime.getInaccessibleType(method->getClassType(), sourceName, declaringType) == nullptr && (
        method->getVisibility() == MemberVisibility::Public ||
        method->getClassType() == declaringType
    );
}

bool canAccessConstructor(
    const Runtime& runtime,
    const CallableId id,
    const Type* declaringType,
    const NomadString& sourceName
) {
    const auto* constructor = runtime.getConstructor(id);

    return constructor != nullptr && runtime.getInaccessibleType(constructor->getClassType(), sourceName) == nullptr && (
        constructor->getVisibility() == MemberVisibility::Public ||
        constructor->getClassType() == declaringType
    );
}

} // namespace nomad
