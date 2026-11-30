// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Member.hpp>

namespace nomad {

class Runtime;
class Type;

namespace compiler {

// Language visibility only; private access requires the lexical declaring type, not a receiver's type.
[[nodiscard]] bool canAccessMember(
    const Runtime& runtime,
    const MemberReference& member,
    const Type* declaringType = nullptr,
    bool assignment = false,
    const NomadString& sourceName = {}
);
[[nodiscard]] bool canAccessConstructor(
    const Runtime& runtime,
    CallableId id,
    const Type* declaringType = nullptr,
    const NomadString& sourceName = {}
);

} // namespace compiler

} // namespace nomad
