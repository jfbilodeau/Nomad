// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

namespace nomad {

enum class ModuleMode {
    Application = 1,
    Analysis,
    Packaging,
    Test
};

[[nodiscard]] constexpr bool isExecutionMode(const ModuleMode mode) {
    return mode == ModuleMode::Application || mode == ModuleMode::Test;
}

} // namespace nomad
