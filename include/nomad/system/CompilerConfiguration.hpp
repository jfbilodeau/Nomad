// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/CompilerOptions.hpp>

#include <nomad/system/NomadConfiguration.hpp>

#include <span>

namespace nomad {

[[nodiscard]] CompilerOptions readCompilerOptions(
    const NomadConfiguration& configuration,
    std::span<const NomadString> arguments = {},
    const CompilerOptions& defaults = {}
);

} // namespace nomad
