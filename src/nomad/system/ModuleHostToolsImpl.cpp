// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#include <nomad/system/ModuleHostToolsImpl.hpp>

#include <nomad/system/ModuleManifest.hpp>

#include <utility>

namespace nomad {

ModuleHostToolsImpl::ModuleHostToolsImpl(
    Runtime* runtime,
    Compiler* compiler,
    Logger& logger,
    std::function<void(int)> requestExit,
    std::function<bool()> pollExit
) : m_runtime(runtime),
    m_compiler(compiler),
    m_logger(logger),
    m_requestExit(std::move(requestExit)),
    m_pollExit(std::move(pollExit)) {
}

Runtime& ModuleHostToolsImpl::getRuntime() const {
    if (m_runtime == nullptr) {
        throw ModuleException("Module runtime is unavailable in this session");
    }

    return *m_runtime;
}

Compiler& ModuleHostToolsImpl::getCompiler() const {
    if (m_compiler == nullptr) {
        throw ModuleException("Module compiler is unavailable in this session");
    }

    return *m_compiler;
}

Logger& ModuleHostToolsImpl::getLogger() const {
    return m_logger;
}

void ModuleHostToolsImpl::requestExit(const int status) {
    if (!m_requestExit) {
        throw ModuleException("Module exit requests are unavailable in this session");
    }

    m_requestExit(status);
}

bool ModuleHostToolsImpl::pollExit() {
    if (!m_pollExit) {
        throw ModuleException("Module exit polling is unavailable in this session");
    }

    return m_pollExit();
}

void ModuleHostToolsImpl::setBindings(const ModuleBindingCallbacks bindings) {
    m_bindings = bindings;
}

void ModuleHostToolsImpl::setExitNotification(std::function<void()> notification) {
    m_exitNotification = std::move(notification);
}

void ModuleHostToolsImpl::setResourceCheck(std::function<NomadString()> check) {
    m_resourceCheck = std::move(check);
}

void ModuleHostToolsImpl::setPackageHandler(std::function<void(ModulePackageContext&)> handler) {
    m_packageHandler = std::move(handler);
}

const ModuleBindingCallbacks& ModuleHostToolsImpl::getBindings() const {
    return m_bindings;
}

const std::function<void()>& ModuleHostToolsImpl::getExitNotification() const {
    return m_exitNotification;
}

const std::function<NomadString()>& ModuleHostToolsImpl::getResourceCheck() const {
    return m_resourceCheck;
}

const std::function<void(ModulePackageContext&)>& ModuleHostToolsImpl::getPackageHandler() const {
    return m_packageHandler;
}

void ModuleHostToolsImpl::clearServices() noexcept {
    m_exitNotification = {};
    m_resourceCheck = {};
    m_packageHandler = {};
}

} // namespace nomad
