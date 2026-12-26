// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

namespace nomad {

class Runtime;

class ModuleBindings {
public:
    ModuleBindings() = default;
    virtual ~ModuleBindings() = default;

    ModuleBindings(const ModuleBindings&) = delete;
    ModuleBindings& operator=(const ModuleBindings&) = delete;

    virtual void bindImplementations(Runtime& runtime) = 0;
    virtual void registerBindings(Runtime& runtime) = 0;
    virtual void releaseBindings() noexcept = 0;
};

} // namespace nomad
