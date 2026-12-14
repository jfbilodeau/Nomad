// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/system/ModuleBindingCallbacks.hpp>
#include <nomad/system/ModuleContext.hpp>
#include <nomad/system/ModulePackageContext.hpp>

#include <functional>

#if defined(_WIN32)
#define NOMAD_MODULE_EXPORT extern "C" __declspec(dllexport)
#else
#define NOMAD_MODULE_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace nomad {

class VirtualMachine;

// configureModule performs configuration and supplies the remaining three lifecycle callbacks.
struct ModuleCallbacks {
    // Called once before script initializers, in module dependency order.
    std::function<void(VirtualMachine&)> preRun;
    std::function<int(VirtualMachine&)> run;
    std::function<void()> shutdown;
};

using ConfigureModuleFn = void(ModuleContext*, ModuleCallbacks*);

} // namespace nomad
