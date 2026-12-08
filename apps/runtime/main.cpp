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
    bool test = false;
};

int runProject(RuntimeParameters& parameters, const std::vector<nomad::NomadString>& arguments) {
    using namespace nomad;
    auto projectPath = std::filesystem::current_path();
    if (parameters.projectPath) {
        if (parameters.projectPath->empty() || parameters.projectPath->starts_with("--")) {
            throw NomadException("--project-path requires an application/module directory or manifest");
        }

        projectPath = pathFromUtf8(*parameters.projectPath);
    }

    auto session = parameters.test ?
        createTestSession(projectPath, arguments) :
        createProjectSession(discoverNomadProject(projectPath), ModuleMode::Application, arguments);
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
            .addOption("project-path", "", &RuntimeParameters::projectPath,
                "Project directory or manifest; --test also accepts built modules")
            .addFlag("test", "", &RuntimeParameters::test, "Run the selected application's or module's tests")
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
