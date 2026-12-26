// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/script/Callable.hpp>

namespace nomad::adapter {

[[nodiscard]] const Type* resolveValueType(Runtime& runtime, const NomadString& name);
[[nodiscard]] std::vector<const Type*> resolveParameters(
    Runtime& runtime,
    const std::vector<NomadString>& names
);
void requireExactParameters(const Callable& callable, const std::vector<const Type*>& types);
void requireEnums(Runtime& runtime, const std::vector<BindingEnum>& enums);
void requireCallbackValue(const FunctionType& type, const NomadObject* object);

} // namespace nomad::adapter
