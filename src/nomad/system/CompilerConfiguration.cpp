// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/CompilerConfiguration.hpp>

namespace nomad {

CompilerOptions readCompilerOptions(
    const NomadConfiguration& configuration,
    const std::span<const NomadString> arguments,
    const CompilerOptions& defaults
) {
    configuration.validateSection("compiler");
    auto options = defaults;
    if (const auto assertions = configuration.getBoolean("compiler.assertions")) {
        options.setAssertionsEnabled(*assertions);
    }

    auto hasAssertions = false;
    auto hasNoAssertions = false;
    for (const auto& argument : arguments) {
        if (argument == "--") {
            break;
        }

        hasAssertions = hasAssertions || argument == "--assertions";
        hasNoAssertions = hasNoAssertions || argument == "--no-assertions";
    }

    if (hasAssertions && hasNoAssertions) {
        throw NomadException("--assertions and --no-assertions cannot be used together");
    }

    if (hasAssertions || hasNoAssertions) {
        options.setAssertionsEnabled(hasAssertions);
    }

    return options;
}

} // namespace nomad
