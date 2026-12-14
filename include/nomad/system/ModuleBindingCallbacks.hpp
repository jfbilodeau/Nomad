// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

namespace nomad {

class Runtime;

using ModuleRegisterCallback = void (*)(Runtime&);
using ModuleReleaseCallback = void (*)() noexcept;
using ModuleBindCallback = void (*)(Runtime&);

struct ModuleBindingCallbacks {
    ModuleRegisterCallback registerBindings = nullptr;
    ModuleReleaseCallback releaseBindings = nullptr;
    ModuleBindCallback bindImplementations = nullptr;
};

} // namespace nomad
