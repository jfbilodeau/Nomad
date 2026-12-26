// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/system/ModuleHost.hpp>
#include <nomad/system/ModuleHostToolsImpl.hpp>

#include <boost/dll/shared_library.hpp>

#include <atomic>
#include <mutex>

namespace nomad {

class ModuleHostImpl final : public ModuleHost {
public:
    ModuleHostImpl(
        NomadConfiguration configuration,
        NomadPath projectDirectory,
        std::vector<NomadString> arguments,
        ModuleMode mode,
        ProjectMetadata projectMetadata
    );
    ~ModuleHostImpl() override;

    void loadModules(const std::vector<ModuleManifest>& modules);
    [[nodiscard]] Runtime* getRuntime() const override;
    [[nodiscard]] Compiler* getCompiler() const override;
    [[nodiscard]] VirtualMachine* getVirtualMachine() const override;
    [[nodiscard]] bool pollExit() override;
    void requestExit(int status = 0) override;
    [[nodiscard]] int run() override;
    [[nodiscard]] CompilationResult compileProject() override;
    [[nodiscard]] SourceBatch loadSources(
        std::span<const NomadPath> paths,
        std::span<const ScriptSource> overrides = {}
    ) const override;
    [[nodiscard]] CompilationResult compileSources(
        const SourceBatch& sources,
        CompilationTarget target
    ) override;
    void package(ModulePackageContext& context) override;
    [[nodiscard]] NomadString checkResources() override;

private:
    struct LoadedModule {
        LoadedModule(ModuleHostImpl& host, const ModuleManifest& manifest);

        NomadString name;
        boost::dll::shared_library library;
        ModuleHostToolsImpl tools;
        ModuleContext context;
        ModuleCallbacks callbacks;
        bool bindingsRegistered = false;
    };

    void prepareRun();

    NomadConfiguration m_configuration;
    ProjectMetadata m_projectMetadata;
    NomadPath m_projectDirectory;
    std::vector<NomadString> m_arguments;
    CompilerOptions m_compilerOptions;
    std::vector<std::unique_ptr<LoadedModule>> m_modules;
    std::vector<SourceRoot> m_moduleScriptRoots;
    std::vector<SourceRoot> m_testSourceRoots;
    std::unique_ptr<Runtime> m_runtime;
    std::unique_ptr<Compiler> m_compiler;
    std::unique_ptr<VirtualMachine> m_virtualMachine;
    std::atomic<bool> m_exitRequested = false;
    std::atomic<int> m_exitStatus = 0;
    std::mutex m_exitMutex;
    bool m_exitNotified = false;
    ModuleMode m_mode;
    bool m_compilationFailed = false;
    bool m_preRunStarted = false;
    bool m_preRunCompleted = false;
};

} // namespace nomad
