// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/ProjectSession.hpp>

#include <nomad/Version.hpp>

#include <nomad/system/Path.hpp>

#include <boost/dll/runtime_symbol_info.hpp>

#include <algorithm>
#include <array>
#include <utility>

namespace nomad {

namespace {

NomadPath findTestManifest(const NomadPath& target) {
    auto directory = std::filesystem::absolute(target).lexically_normal();
    if (std::filesystem::is_regular_file(directory)) {
        if (directory.filename() == NOMAD_PROJECT_FILE_NAME || directory.filename() == "module.toml") {
            return directory;
        }

        throw NomadConfigurationException("A test target file must be nomad.toml or module.toml");
    }

    if (!std::filesystem::is_directory(directory)) {
        throw NomadConfigurationException("Test target directory does not exist: '" + pathToUtf8(directory) + "'");
    }

    while (true) {
        const auto projectFile = directory / NOMAD_PROJECT_FILE_NAME;
        const auto moduleFile = directory / "module.toml";
        const auto project = std::filesystem::is_regular_file(projectFile);
        const auto module = std::filesystem::is_regular_file(moduleFile);
        if (project && module) {
            throw NomadConfigurationException(
                "Test target contains both nomad.toml and module.toml; select a manifest explicitly"
            );
        }

        if (project || module) {
            return project ? projectFile : moduleFile;
        }

        const auto parent = directory.parent_path();
        if (parent == directory) {
            throw NomadConfigurationException(
                "Could not find nomad.toml or module.toml for test target '" + pathToUtf8(target) + "'"
            );
        }

        directory = parent;
    }
}

} // namespace

NomadPath getSdkDirectory() {
    return NomadPath(boost::dll::program_location().native()).parent_path();
}

std::vector<ModuleManifest> resolveProjectModules(
    const NomadProject& project,
    const NomadPath& sdkDirectory
) {
    if (project.configuration.type == ProjectConfigurationType::Development) {
        return resolveModules(sdkDirectory / "modules", project.configuration.sdk.modules);
    }
    return resolveModules(project.root / "modules", project.configuration.sdk.modules);
}

std::unique_ptr<ModuleHost> createProjectSession(
    const NomadProject& project,
    const ModuleMode mode,
    std::vector<NomadString> arguments
) {
    validateNomadVersionCompatibility(project.configuration.sdk.version, getNomadVersion());
    return ModuleHost::create(
        project.document, project.root,
        resolveProjectModules(project, getSdkDirectory()), std::move(arguments), mode,
        project.configuration.project
    );
}

std::unique_ptr<ModuleHost> createTestSession(
    const NomadPath& target,
    std::vector<NomadString> arguments
) {
    const auto manifest = findTestManifest(target);
    const auto sdk = getSdkDirectory();
    if (manifest.filename() == NOMAD_PROJECT_FILE_NAME) {
        const auto project = loadNomadProject(manifest);
        validateNomadVersionCompatibility(project.configuration.sdk.version, getNomadVersion());
        if (project.configuration.type != ProjectConfigurationType::Development) {
            throw NomadConfigurationException("Test execution requires a development project, not a packaged project");
        }

        auto requested = project.configuration.sdk.modules;
        if (std::ranges::find(requested, "test") == requested.end()) {
            requested.emplace_back("test");
        }

        return ModuleHost::create(
            project.document,
            project.root,
            resolveModules(sdk / "modules", requested),
            std::move(arguments),
            ModuleMode::Test,
            project.configuration.project
        );
    }

    const auto module = loadModuleManifest(manifest.parent_path());
    if (!std::filesystem::is_regular_file(module.directory / getModuleLibraryName(module.name))) {
        throw ModuleException("Module tests require the target's built/staged native library in '" +
            pathToUtf8(module.directory) + "'");
    }

    auto configuration = NomadConfiguration::readFile(manifest);
    configuration.setStringArray("scripts.directories", {});
    const std::array overrides{module};

    return ModuleHost::create(
        std::move(configuration),
        module.directory,
        resolveModules(sdk / "modules", {module.name, "test"}, overrides),
        std::move(arguments),
        ModuleMode::Test
    );
}

} // namespace nomad
