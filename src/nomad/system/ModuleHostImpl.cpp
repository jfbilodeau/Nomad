// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/ModuleHostImpl.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/CompilerConfiguration.hpp>
#include <nomad/system/Path.hpp>

#include <boost/scope_exit.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <exception>
#include <memory>
#include <system_error>
#include <utility>

namespace nomad {

namespace {

std::atomic_flag s_moduleSessionActive = ATOMIC_FLAG_INIT;

constexpr std::array PHASE_CALLBACKS{
    &ModuleCallbacks::configureCompiler,
    &ModuleCallbacks::preParse,
    &ModuleCallbacks::parse,
    &ModuleCallbacks::prepareFormatStrings,
    &ModuleCallbacks::resolve,
    &ModuleCallbacks::emit,
    &ModuleCallbacks::link,
    &ModuleCallbacks::verify,
    &ModuleCallbacks::compilationCompleted
};

} // namespace

ModuleHostImpl::~ModuleHostImpl() {
    if (!m_modules.empty() && isExecutionMode(m_mode)) {
        requestExit(0);
        try {
            (void)pollExit();
        } catch (const std::exception& error) {
            log::error("Module exit notification failed: " + NomadString(error.what()));
        }
    }
    for (auto module = m_modules.rbegin(); module != m_modules.rend(); ++module) {
        if ((*module)->callbacks.shutdown) {
            try {
                (*module)->callbacks.shutdown();
            } catch (const std::exception& error) {
                log::error("Module shutdown failed: " + NomadString(error.what()));
            }
        }
    }
    m_compiler.reset();
    m_virtualMachine.reset();
    m_runtime.reset();
    for (auto module = m_modules.rbegin(); module != m_modules.rend(); ++module) {
        (*module)->callbacks = {};
    }

    for (auto module = m_modules.rbegin(); module != m_modules.rend(); ++module) {
        if ((*module)->bindingsRegistered) {
            (*module)->bindings->releaseBindings();
        }
    }
    while (!m_modules.empty()) {
        m_modules.pop_back();
    }

    if (m_mode != ModuleMode::Packaging) {
        s_moduleSessionActive.clear();
    }
}

void ModuleHostImpl::requestExit(const int status) {
    const auto lock = std::lock_guard(m_exitMutex);
    if (!m_exitRequested.load()) {
        m_exitStatus.store(status);
        m_exitRequested.store(true);
    }
}

bool ModuleHostImpl::pollExit() {
    if (!m_exitRequested.load()) {
        return false;
    }
    if (!m_exitNotified) {
        m_exitNotified = true;
        for (auto module = m_modules.rbegin(); module != m_modules.rend(); ++module) {
            if ((*module)->callbacks.exit) {
                (*module)->callbacks.exit();
            }
        }
    }
    return true;
}

ModuleHostImpl::ModuleHostImpl(
    NomadConfiguration configuration,
    NomadPath projectDirectory,
    std::vector<NomadString> arguments,
    const ModuleMode mode,
    ProjectMetadata projectMetadata
) : m_configuration(std::move(configuration)),
    m_projectMetadata(std::move(projectMetadata)),
    m_projectDirectory(std::move(projectDirectory)),
    m_arguments(std::move(arguments)),
    m_mode(mode) {
    CompilerOptions defaults;
    defaults.setAssertionsEnabled(
        mode == ModuleMode::Test ||
        !m_configuration.contains("project") ||
        m_configuration.contains("project.executable")
    );
    m_compilerOptions = readCompilerOptions(m_configuration, m_arguments, defaults);
    if (mode != ModuleMode::Packaging) {
        if (s_moduleSessionActive.test_and_set()) {
            throw ModuleException("Only one module runtime session may be active in a process");
        }

        try {
            m_runtime = std::make_unique<Runtime>();
            m_compiler = m_runtime->createCompiler();
            if (isExecutionMode(mode)) {
                m_virtualMachine = m_runtime->createVirtualMachine();
            }
        } catch (...) {
            s_moduleSessionActive.clear();

            throw;
        }
    }
}

void ModuleHostImpl::loadModules(const std::vector<ModuleManifest>& modules) {
    m_moduleScriptRoots = getModuleScriptRoots(modules);
    const auto testRoots = getTestSourceRoots(m_configuration, m_projectDirectory);
    if (m_mode == ModuleMode::Test) {
        if (const auto owner = m_configuration.getString("module.name")) {
            const auto target = std::ranges::find(modules, *owner, &ModuleManifest::name);
            if (target == modules.end()) {
                throw ModuleException("Test target module '" + *owner + "' is not loaded");
            }

            m_testSourceRoots = getTestSourceRoots(*target);
        } else {
            m_testSourceRoots = testRoots;
        }
    }

    for (auto& root : m_moduleScriptRoots) {
        for (const auto& tests : testRoots) {
            root.excludedPaths.push_back(tests.path);
        }
    }

#ifdef _WIN32
    const auto loadMode = static_cast<boost::dll::load_mode::type>(
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS
    );
#else
    const auto loadMode = boost::dll::load_mode::load_with_altered_search_path;
#endif
    for (const auto& manifest : modules) {
        auto loaded = std::make_unique<LoadedModule>();
        loaded->name = manifest.name;
        const auto libraryPath = manifest.directory / getModuleLibraryName(manifest.name);
        try {
#ifdef _WIN32
            // Package dependencies live at the package root, which differs from
            // the running executable's directory when SDK tools check an external package.
            // Register it only for this load; the deleter removes the process-wide search entry.
            const auto dependencyDirectory = std::filesystem::absolute(manifest.directory).parent_path().parent_path();
            const auto dependencySearch = std::unique_ptr<void, decltype(&RemoveDllDirectory)>(
                AddDllDirectory(dependencyDirectory.c_str()), &RemoveDllDirectory
            );
            if (!dependencySearch) {
                throw std::system_error(
                    static_cast<int>(GetLastError()), std::system_category(),
                    "Failed to add module dependency directory '" + pathToUtf8(dependencyDirectory) + "'"
                );
            }
#endif
            loaded->library.load(std::filesystem::absolute(libraryPath).native(), loadMode);
        } catch (const std::exception& error) {
            throw ModuleException("Failed to load module '" + manifest.name + "' at '" +
                pathToUtf8(libraryPath) + "': " + error.what());
        }
        if (!loaded->library.has("registerModule")) {
            throw ModuleException("Module '" + manifest.name + "' does not export registerModule");
        }
        if (loaded->library.has("getModuleBindings")) {
            loaded->bindings = &loaded->library.get<GetModuleBindingsFn>("getModuleBindings")();
            if (loaded->bindings->registerBindings == nullptr || loaded->bindings->releaseBindings == nullptr) {
                throw ModuleException("Module '" + manifest.name + "' exports invalid generated binding callbacks");
            }
        }

        loaded->context = {
            m_runtime.get(), m_compiler.get(), &m_configuration, &log::getLogger(), m_mode,
            m_projectDirectory, manifest.directory, m_arguments,
            [this](const int status) { requestExit(status); },
            [this] { return pollExit(); }, {},
            &m_projectMetadata, m_virtualMachine.get()
        };
        m_modules.push_back(std::move(loaded));
    }

    for (auto& loaded : m_modules) {
        try {
            loaded->library.get<RegisterModuleFn>("registerModule")(&loaded->context, &loaded->callbacks);
        } catch (const NomadBug&) {
            throw;
        } catch (const NomadException& error) {
            throw ModuleException("Module '" + loaded->name + "' registration failed: " + error.what());
        }
    }
    auto runProviders = 0;
    for (const auto& loaded : m_modules) {
        if (loaded->callbacks.run) {
            ++runProviders;
        }
    }
    if (runProviders > 1) {
        throw ModuleException("Only one configured module may provide an application run callback");
    }
    if (m_runtime != nullptr) {
        const auto configureCompiler = [this](Compiler* compiler) {
            compiler->registerSourceRoots(m_moduleScriptRoots);
            compiler->registerSourceRoots(m_testSourceRoots);
            compiler->registerPhaseHook([this](CompilerContext*, const CompilationPhase phase) {
                if (phase == CompilationPhase::Configure) {
                    m_compilationFailed = true;
                }
            });
        };

        configureCompiler(m_compiler.get());
        m_runtime->registerCompilerSetup(configureCompiler);
        for (const auto& loaded : m_modules) {
            auto* module = loaded.get();
            m_compiler->registerPhaseHook([module](CompilerContext* context, const CompilationPhase phase) {
                if (
                    phase == CompilationPhase::Parse &&
                    !context->hasError() &&
                    module->bindings != nullptr &&
                    module->bindings->bindImplementations != nullptr
                ) {
                    try {
                        module->bindings->bindImplementations(*module->context.runtime);
                    } catch (const NomadBug&) {
                        throw;
                    } catch (const NomadException& error) {
                        throw ModuleException("Module '" + module->name + "' foreign implementations failed: " + error.what());
                    }
                }

                const auto index = static_cast<NomadIndex>(phase) - 1U;
                if (index < PHASE_CALLBACKS.size()) {
                    const auto& callback = module->callbacks.*PHASE_CALLBACKS[index];
                    if (callback) {
                        try {
                            callback(context);
                        } catch (const NomadBug&) {
                            throw;
                        } catch (const NomadException& error) {
                            throw ModuleException("Module '" + module->name + "' compiler hook failed: " + error.what());
                        }
                    }
                }
            });
        }
        m_compiler->registerPhaseHook([this](CompilerContext* context, const CompilationPhase phase) {
            if (phase != CompilationPhase::Completed) {
                return;
            }
            if (!context->hasError()) {
                for (const auto& module : m_modules) {
                    if (module->bindings == nullptr) {
                        continue;
                    }

                    try {
                        module->bindings->registerBindings(*m_runtime);
                        module->bindingsRegistered = true;
                    } catch (const NomadBug&) {
                        throw;
                    } catch (const NomadException& error) {
                        throw ModuleException("Module '" + module->name + "' generated bindings failed: " + error.what());
                    }
                }
            }

            m_compilationFailed = context->hasError();
        });
    }
}

Runtime* ModuleHostImpl::getRuntime() const {
    return m_runtime.get();
}

Compiler* ModuleHostImpl::getCompiler() const {
    return m_compiler.get();
}

VirtualMachine* ModuleHostImpl::getVirtualMachine() const {
    return m_virtualMachine.get();
}

int ModuleHostImpl::run() {
    if (!isExecutionMode(m_mode)) {
        throw ModuleException("Only application or test sessions can run");
    }
    const auto runnable = std::ranges::find_if(m_modules, [](const auto& module) {
        return module->callbacks.run != nullptr;
    });
    if (runnable == m_modules.end()) {
        throw ModuleException("An application requires a module with a run callback");
    }
    if (m_compilationFailed) {
        throw ModuleException("Cannot run an application after script compilation failed");
    }
    try {
        m_runtime->validateNativeBindings();
        m_runtime->initializeScripts();
        if (!pollExit()) {
            const auto status = (*runnable)->callbacks.run();
            if (!m_exitRequested.load()) {
                requestExit(status);
            }
        }

        if (!m_exitRequested.load()) {
            requestExit();
        }

        (void)pollExit();

        return m_exitStatus.load();
    } catch (const std::exception& error) {
        // The caller may handle this exception after the module library is unloaded.
        throw ModuleException(error.what());
    }
}

void ModuleHostImpl::package(ModulePackageContext& context) {
    for (const auto& module : m_modules) {
        if (module->callbacks.package) {
            context.moduleDirectory = module->context.moduleDirectory;
            module->callbacks.package(context);
        }
    }
}

CompilationResult ModuleHostImpl::compileProject() {
    if (m_mode == ModuleMode::Packaging) {
        throw ModuleException("Packaging sessions cannot compile scripts");
    }
    m_compilationFailed = true;
    const auto paths = resolveScriptPaths(m_configuration, m_projectDirectory);
    return compileSources(loadSources(paths),
        m_mode == ModuleMode::Analysis ? CompilationTarget::Analysis : CompilationTarget::Executable);
}

SourceBatch ModuleHostImpl::loadSources(
    const std::span<const NomadPath> paths,
    const std::span<const ScriptSource> overrides
) const {
    auto roots = m_moduleScriptRoots;
    std::vector<NomadPath> excludedPaths;
    for (const auto& tests : getTestSourceRoots(m_configuration, m_projectDirectory)) {
        excludedPaths.push_back(tests.path);
    }

    for (const auto& root : m_moduleScriptRoots) {
        excludedPaths.insert(excludedPaths.end(), root.excludedPaths.begin(), root.excludedPaths.end());
    }

    for (const auto& path : paths) {
        roots.push_back({path, {}, true, excludedPaths});
    }

    return loadSourceRoots(roots, overrides);
}

CompilationResult ModuleHostImpl::compileSources(const SourceBatch& sources, const CompilationTarget target) {
    if (m_mode == ModuleMode::Packaging) {
        throw ModuleException("Packaging sessions cannot compile scripts");
    }
    m_compilationFailed = true;
    CompilationResult result;
    try {
        prepareCompilation([&] {
            result = nomad::compileSources(sources, *m_compiler, target, m_compilerOptions);

            return result;
        });
    } catch (...) {
        m_compilationFailed = true;

        throw;
    }

    m_compilationFailed = !result.succeeded();

    return result;
}

void ModuleHostImpl::prepareCompilation(const std::function<CompilationResult()>& compileScripts) {
    if (m_mode == ModuleMode::Packaging) {
        throw ModuleException("Packaging sessions cannot compile scripts");
    }
    LoadedModule* coordinator = nullptr;
    for (const auto& module : m_modules) {
        if (!module->callbacks.prepareCompilation || !isExecutionMode(module->context.mode)) {
            continue;
        }
        if (coordinator != nullptr) {
            throw ModuleException("Only one module may coordinate compilation");
        }
        coordinator = module.get();
    }
    if (coordinator == nullptr) {
        compileScripts();
        return;
    }
    auto invoked = std::atomic<bool>{false};
    coordinator->context.compileScripts = [&] {
        if (invoked.exchange(true)) {
            throw ModuleException("Compilation coordinator invoked compilation more than once");
        }
        return compileScripts();
    };
    {
        BOOST_SCOPE_EXIT_ALL(=) {
            coordinator->context.compileScripts = nullptr;
        };

        coordinator->callbacks.prepareCompilation();
    }

    if (!invoked.load()) {
        throw ModuleException("Compilation coordinator did not compile scripts");
    }
}

NomadString ModuleHostImpl::checkResources() {
    NomadString report;
    for (const auto& module : m_modules) {
        if (module->callbacks.checkResources) {
            report += module->callbacks.checkResources();
        }
    }
    return report;
}

} // namespace nomad
