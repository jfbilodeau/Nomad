// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/TypePattern.hpp>

#include <nomad/collections/ArrayType.hpp>

#include <nomad/script/Type.hpp>

namespace nomad {

const Type* TypePattern::getConcreteType() const {
    const auto* concrete = std::get_if<const Type*>(&type);

    return concrete != nullptr ? *concrete : nullptr;
}

NomadString TypePattern::getTypeName(const std::span<const NomadString> typeParameters) const {
    if (const auto* concrete = std::get_if<const Type*>(&type)) {
        if (*concrete == nullptr) {
            throw NomadException("Type pattern has no concrete type");
        }

        return (*concrete)->getSourceTypeName();
    }

    if (const auto* parameter = std::get_if<TypeParameterIndex>(&type)) {
        if (parameter->index >= typeParameters.size()) {
            throw NomadException("Type pattern refers to an invalid type parameter");
        }

        return typeParameters[parameter->index];
    }

    const auto& family = std::get<NomadString>(type);
    if (arguments.size() == 1) {
        for (auto rank = NomadIndex{1}; rank <= 3; ++rank) {
            if (family == "Array" + std::to_string(rank)) {
                return getArraySourceTypeName(arguments.front().getTypeName(typeParameters), rank);
            }
        }
    }

    auto name = family + "<";
    for (auto index = NomadIndex{0}; index < arguments.size(); ++index) {
        if (index != 0) {
            name += " ";
        }

        name += arguments[index].getTypeName(typeParameters);
    }

    return name + ">";
}

} // namespace nomad
