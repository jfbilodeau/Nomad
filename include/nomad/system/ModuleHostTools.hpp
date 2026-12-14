// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <functional>

namespace nomad {

class Compiler;
class Logger;
class Runtime;
struct ModuleBindingCallbacks;
struct ModulePackageContext;

class ModuleHostTools {
public:
    ModuleHostTools() = default;
    virtual ~ModuleHostTools() = default;

    ModuleHostTools(const ModuleHostTools&) = delete;
    ModuleHostTools& operator=(const ModuleHostTools&) = delete;

    [[nodiscard]] virtual Runtime& getRuntime() const = 0;
    [[nodiscard]] virtual Compiler& getCompiler() const = 0;
    [[nodiscard]] virtual Logger& getLogger() const = 0;
    virtual void requestExit(int status = 0) = 0;
    [[nodiscard]] virtual bool pollExit() = 0;
    virtual void setBindings(ModuleBindingCallbacks bindings) = 0;
    virtual void setExitNotification(std::function<void()> notification) = 0;
    virtual void setResourceCheck(std::function<NomadString()> check) = 0;
    virtual void setPackageHandler(std::function<void(ModulePackageContext&)> handler) = 0;
};

} // namespace nomad
