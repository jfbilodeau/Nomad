// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Callable.hpp>

#include <span>
#include <variant>
#include <vector>

namespace nomad {

struct TypePattern {
    std::variant<const Type*, TypeParameterIndex, NomadString> type;
    std::vector<TypePattern> arguments = {};

    [[nodiscard]] const Type* getConcreteType() const;
    [[nodiscard]] NomadString getTypeName(std::span<const NomadString> typeParameters) const;
    [[nodiscard]] bool operator==(const TypePattern&) const = default;
};

} // namespace nomad
