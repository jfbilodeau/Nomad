// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/FunctionResolution.hpp>
#include <nomad/script/NativeFunctionTemplate.hpp>

#include <span>

namespace nomad {

class Runtime;

struct NativeFunctionTemplateInference {
    ResolveStatus status = ResolveStatus::NoMatchingTypes;
    std::vector<const Type*> typeArguments;
    std::vector<Parameter> parameters;
    const Type* returnType = nullptr;
    NomadString error;

    [[nodiscard]] bool isResolved() const { return status == ResolveStatus::Resolved; }
};

[[nodiscard]] bool validateNativeFunctionTemplate(
    const Runtime& runtime,
    const std::vector<Parameter>& parameters,
    const NativeFunctionTemplateSignature& signature,
    NomadString& error
);
[[nodiscard]] NativeFunctionTemplateInference inferNativeFunctionTemplate(
    Runtime& runtime,
    const NativeFunctionTemplate& function,
    const std::vector<OverloadArgument>& arguments,
    bool sourceCall = false
);
[[nodiscard]] ResolveResult resolveCallableCandidates(
    const Runtime& runtime,
    std::span<const Callable* const> candidates,
    const std::vector<OverloadArgument>& arguments,
    bool sourceCall = false
);
[[nodiscard]] ResolveResult resolveFunctionTemplates(
    Runtime& runtime,
    const std::vector<CallableId>& candidates,
    const std::vector<OverloadArgument>& arguments,
    bool sourceCall = false
);

} // namespace nomad
