// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Callable.hpp>

#include <span>
#include <vector>

namespace nomad {

class Runtime;
struct NativeFunctionTemplateSignature;
enum class MemberType;

[[nodiscard]] std::vector<const Parameter*> getSourceCallParameters(
    const Runtime& runtime,
    std::span<const Parameter> parameters
);
[[nodiscard]] bool haveSameParameterTypes(
    const std::vector<Parameter>& first,
    const std::vector<Parameter>& second
);
[[nodiscard]] bool haveSameSourceParameterTypes(
    const Runtime& runtime,
    std::span<const Parameter> first,
    std::span<const Parameter> second
);
[[nodiscard]] bool validateCallbackParameterOrder(std::span<const Parameter> parameters, NomadString& error);
[[nodiscard]] bool validateCallbackOverload(
    const std::vector<Parameter>& existing,
    const std::vector<Parameter>& parameters,
    NomadString& error
);
[[nodiscard]] bool canOverloadCallable(
    const Runtime& runtime,
    const NomadString& name,
    const std::vector<Parameter>& parameters,
    NomadString& error,
    CallableId excludedId = {},
    const NativeFunctionTemplateSignature* signature = nullptr
);
[[nodiscard]] bool validateFunctionOverload(const Runtime& runtime, CallableId id, NomadString& error);
[[nodiscard]] bool canRegisterMemberSignature(
    const Runtime& runtime,
    const NomadString& name,
    MemberType type,
    const std::vector<Parameter>& parameters,
    NomadString& error
);
void completeNativeFunctionSignatures(Runtime& runtime);

} // namespace nomad
