// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Callable.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Variable.hpp>

#include <variant>
#include <vector>

namespace nomad {

using MemberReference = std::variant<MemberVariableId, PropertyId, CallableId>;

inline std::ostream& operator<<(std::ostream& output, const MemberReference& member) {
    return std::visit([&output](const auto id) -> std::ostream& { return output << id; }, member);
}

enum class MemberType {
    Unknown = 1,
    Variable,
    Property,
    Method,
};

enum class MemberVisibility {
    Public = 1,
    Private
};

struct MemberSignature {
    MemberType type = MemberType::Unknown;
    std::vector<Parameter> parameters;
};

} // namespace nomad
