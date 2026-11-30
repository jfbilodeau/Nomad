// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/TypedNativeFunction.hpp>

#include <concepts>
#include <type_traits>

namespace nomad::binding {

template<typename Actual, typename Expected>
inline constexpr bool isForeignArgument =
    std::same_as<std::remove_cvref_t<Actual>, std::remove_cvref_t<Expected>> &&
    !std::is_volatile_v<std::remove_reference_t<Actual>> &&
    (
        (!std::is_reference_v<Actual> && std::copy_constructible<Actual>) ||
        (std::is_lvalue_reference_v<Actual> && std::is_const_v<std::remove_reference_t<Actual>>) ||
        std::same_as<Actual, Expected>
    ) &&
    !std::is_rvalue_reference_v<Actual>;

template<typename Function, typename Result, typename... Arguments>
consteval bool matchesForeignSignature() {
    using Traits = detail::TypedNativeFunctionTraits<Function>;
    if constexpr (!requires { typename Traits::ReturnType; typename Traits::ArgumentTypes; }) {
        return false;
    } else if constexpr (
        !std::same_as<typename Traits::ReturnType, Result> ||
        Traits::parameterCount != sizeof...(Arguments) ||
        !std::copy_constructible<Function> ||
        std::is_member_function_pointer_v<Function>
    ) {
        return false;
    } else {
        return []<std::size_t... Indices>(std::index_sequence<Indices...>) {
            return (isForeignArgument<
                std::tuple_element_t<Indices, typename Traits::ArgumentTypes>,
                std::tuple_element_t<Indices, std::tuple<Arguments...>>
            > && ...);
        }(std::index_sequence_for<Arguments...>{});
    }
}

template<typename Function, typename Result, typename... Arguments>
concept ForeignCallback = matchesForeignSignature<Function, Result, Arguments...>();

template<typename Function>
void requireForeignCallback(const Function& function) {
    if constexpr (std::is_pointer_v<Function>) {
        if (function == nullptr) {
            throw NomadException("Foreign binding: callback is null");
        }
    } else if constexpr (requires { static_cast<bool>(function); }) {
        if (!static_cast<bool>(function)) {
            throw NomadException("Foreign binding: callback is empty");
        }
    }
}

inline const NativeFunction& requireForeignFunction(Runtime& runtime, const CallableId id) {
    const auto* function = runtime.getNativeFunction(id);
    if (function == nullptr || function->getReceiverType() != nullptr) {
        throw NomadException("Foreign binding: expected a foreign function");
    }

    return *function;
}

inline const NativeMethod& requireForeignMethod(Runtime& runtime, const CallableId id, const Type& owner) {
    const auto* method = runtime.getNativeMethod(id);
    if (method == nullptr || method->getReceiverType() != &owner) {
        throw NomadException("Foreign binding: expected a foreign instance method");
    }

    return *method;
}

inline const NativeConstructor& requireForeignConstructor(Runtime& runtime, const CallableId id, const Type& owner) {
    const auto* constructor = runtime.getNativeConstructor(id);
    if (constructor == nullptr || constructor->getConstructedType() != &owner) {
        throw NomadException("Foreign binding: expected a foreign constructor");
    }

    return *constructor;
}

inline void requireForeignResult(const InterpreterValue& value, const Type& expected) {
    if (value.getType() != &expected) {
        throw NomadException("Foreign binding: result belongs to another type or runtime");
    }
}

template<typename Receiver>
concept ForeignReceiver = std::derived_from<Receiver, NomadObject>;

} // namespace nomad::binding
