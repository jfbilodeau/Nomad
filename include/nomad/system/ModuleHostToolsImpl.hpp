// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/system/ModuleBindingCallbacks.hpp>
#include <nomad/system/ModuleHostTools.hpp>

namespace nomad {

class ModuleHostToolsImpl final : public ModuleHostTools {
public:
    ModuleHostToolsImpl(
        Runtime* runtime,
        Compiler* compiler,
        Logger& logger,
        std::function<void(int)> requestExit = {},
        std::function<bool()> pollExit = {}
    );

    [[nodiscard]] Runtime& getRuntime() const override;
    [[nodiscard]] Compiler& getCompiler() const override;
    [[nodiscard]] Logger& getLogger() const override;
    void requestExit(int status = 0) override;
    [[nodiscard]] bool pollExit() override;
    void setBindings(ModuleBindingCallbacks bindings) override;
    void setExitNotification(std::function<void()> notification) override;
    void setResourceCheck(std::function<NomadString()> check) override;
    void setPackageHandler(std::function<void(ModulePackageContext&)> handler) override;

    [[nodiscard]] const ModuleBindingCallbacks& getBindings() const;
    [[nodiscard]] const std::function<void()>& getExitNotification() const;
    [[nodiscard]] const std::function<NomadString()>& getResourceCheck() const;
    [[nodiscard]] const std::function<void(ModulePackageContext&)>& getPackageHandler() const;
    void clearServices() noexcept;

private:
    Runtime* m_runtime;
    Compiler* m_compiler;
    Logger& m_logger;
    std::function<void(int)> m_requestExit;
    std::function<bool()> m_pollExit;
    ModuleBindingCallbacks m_bindings;
    std::function<void()> m_exitNotification;
    std::function<NomadString()> m_resourceCheck;
    std::function<void(ModulePackageContext&)> m_packageHandler;
};

} // namespace nomad
