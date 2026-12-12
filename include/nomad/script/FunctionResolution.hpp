// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/script/Callable.hpp>

#include <optional>
#include <vector>

namespace nomad {

class Type;

// Why a call could not be resolved to a single callable.
enum class ResolveStatus {
    Resolved = 1,
    UnknownName,         // No callable is registered under that name (or for that class type).
    NoMatchingArity,     // Callables exist, but none accepts this number of arguments.
    NoMatchingTypes,     // Some accept this many arguments, but none accepts these types.
    Ambiguous,           // Several callables match equally well.
    UnresolvedSignature, // Native declarations still contain deferred types or await validation.
    UnresolvedArguments,
};

struct OverloadArgument {
    const Type* type = nullptr;
    std::optional<NomadIndex> callbackParameterCount;
    bool pending = false;
};

struct ResolveResult {
    ResolveStatus status = ResolveStatus::UnknownName;
    // Valid only when `status` is Resolved.
    CallableId id = CallableId{};
    // The callables that were considered; when Ambiguous, the ones that tied.
    std::vector<CallableId> candidates;
    // Known argument types; null entries can be pending or compiler-supplied.
    std::vector<const Type*> argumentTypes;
    NomadString error;

    [[nodiscard]] bool isResolved() const { return status == ResolveStatus::Resolved; }
};

struct ConstructorInferenceResult {
    ResolveStatus status = ResolveStatus::UnknownName;
    // Complete and valid only when resolved; failures never return partial bindings.
    std::vector<const Type*> typeArguments;
    NomadString error;

    [[nodiscard]] bool isResolved() const { return status == ResolveStatus::Resolved; }
};

// How the parser consumes the tokens of a parameter.
enum class ParameterShape {
    Value = 1,      // An ordinary value argument, parsed as an expression independently of the expected type.
    SourceFile,     // Caller filename; supplied without consuming tokens.
    SourceFunction, // Hidden `$function`; supplied by the compiler and consumes no tokens.
    SourceLine,     // Caller line number; supplied without consuming tokens.
    EventDispatch,
    EventCallback,
    // Also covers predicates: the predicate type is a callback type, and the parser treats it as one.
    Callback,
};

[[nodiscard]] constexpr bool isSourceParameter(const ParameterShape shape) {
    return shape == ParameterShape::SourceFile ||
        shape == ParameterShape::SourceFunction ||
        shape == ParameterShape::SourceLine;
}

// Shapes that produce exactly one argument and whose parsing does not depend on the parameter type. Only these can
// appear in a free-function overload: the other shapes either consume a variable number of tokens or produce a variable
// number of arguments, which would make the parse ambiguous before an overload is chosen.
[[nodiscard]] constexpr bool isOverloadableShape(const ParameterShape shape) {
    return shape == ParameterShape::Value ||
        shape == ParameterShape::SourceFile ||
        shape == ParameterShape::SourceFunction ||
        shape == ParameterShape::SourceLine;
}

} // nomad
