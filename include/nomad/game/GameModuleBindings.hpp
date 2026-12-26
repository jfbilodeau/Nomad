// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/system/ModuleBindings.hpp>

namespace nomad {

class GameModuleBindings final : public ModuleBindings {
public:
    void bindImplementations(Runtime& runtime) override;
    void registerBindings(Runtime& runtime) override;
    void releaseBindings() noexcept override;
};

} // namespace nomad
