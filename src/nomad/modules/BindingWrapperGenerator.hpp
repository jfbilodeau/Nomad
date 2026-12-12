// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/BindingGenerator.hpp>

#include <iosfwd>
#include <set>

namespace nomad::binding {

[[noreturn]] void generatorError(const NomadString& message);
[[nodiscard]] NomadString identifier(NomadString name, char separator);
[[nodiscard]] NomadString typeIdentifier(const NomadString& name);
[[nodiscard]] NomadString accessorSuffix(const NomadString& name);
[[nodiscard]] NomadString cppType(const NomadString& name);
[[nodiscard]] bool isPrimitive(const NomadString& name);
[[nodiscard]] NomadString integerLiteral(NomadInteger value);
void validateWrapperModel(
    const BindingModel& model,
    const std::set<NomadString>& typeNames,
    std::set<NomadString>& names
);
void renderWrapperBindings(const BindingModel& model, std::ostream& header, std::ostream& source);
void renderForeignImplementations(const BindingModel& model, std::ostream& header, std::ostream& moduleSource);

} // namespace nomad::binding
