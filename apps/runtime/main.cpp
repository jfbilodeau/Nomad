// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/log/Logger.hpp>

#include <nomad/system/Path.hpp>
#include <nomad/system/ProgramOptions.hpp>
#include <nomad/system/ProjectSession.hpp>

#include <nomad/Version.hpp>

#include <boost/nowide/args.hpp>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <vector>

namespace {

struct RuntimeParameters {
    std::optional<nomad::NomadString> projectPath;
    std::optional<bool> assertions;
    std::vector<nomad::NomadString> applicationArguments;
};

int runProject(RuntimeParameters& parameters, const std::vector<nomad::NomadString>& arguments) {
    using namespace nomad;
    auto projectPath = std::filesystem::current_path();
    if (parameters.projectPath) {
        if (parameters.projectPath->empty() || parameters.projectPath->starts_with("--")) {
            throw NomadException("--project-path requires a project directory or nomad.toml");
        }

        projectPath = pathFromUtf8(*parameters.projectPath);
    }

    const auto project = discoverNomadProject(projectPath);
    validateNomadVersionCompatibility(project.configuration.sdk.version, getNomadVersion());
    auto session = ModuleHost::create(
        project.document, project.root,
        resolveProjectModules(project, getSdkDirectory()), arguments, ModuleMode::Application,
        project.configuration.project
    );
    const auto result = session->compileProject();
    for (const auto& diagnostic : result.diagnostics) {
        std::cerr << formatDiagnostic(diagnostic) << '\n';
    }

    if (!result.succeeded()) {
        throw NomadException("Script compilation failed");
    }

    return session->run();
}

} // namespace

int main(int argc, char** argv) {
    boost::nowide::args nowideArgs(argc, argv);
    using namespace nomad;
    try {
        const std::vector<NomadString> arguments(argv + 1, argv + argc);
        ProgramOptions program(
            "nomad-runtime",
            "Run a Nomad project; additional options are forwarded to its modules."
        );
        program.addRoot<RuntimeParameters>([&arguments](RuntimeParameters& parameters) {
            return runProject(parameters, arguments);
        })
            .allowUnregisteredOptions()
            .addApplicationArguments(&RuntimeParameters::applicationArguments)
            .addOption("project-path", "", &RuntimeParameters::projectPath, "Project directory or nomad.toml")
            .addFlag(
                "assertions", "", &RuntimeParameters::assertions,
                std::optional<bool>{true}, std::optional<bool>{},
                "Include script assertions"
            )
            .addFlag(
                "no-assertions", "", &RuntimeParameters::assertions,
                std::optional<bool>{false}, std::optional<bool>{},
                "Omit script assertions"
            );

        return program.run(arguments, std::cout);
    } catch (const std::exception& error) {
        log::error(error.what());
        return EXIT_FAILURE;
    }
}
