// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/project/ProjectConfiguration.hpp>

#include <optional>
#include <vector>

namespace nomad {

struct ProjectPackageResult {
    NomadPath output;
    std::vector<NomadPath> files;
};

class ProjectPackagingException final : public NomadException {
public:
    using NomadException::NomadException;
};

[[nodiscard]] NomadStringView getPackagePlatform();

void writeDeterministicZipArchive(
    const NomadPath& destination,
    const NomadPath& root,
    const std::vector<NomadPath>& files
);

[[nodiscard]] ProjectPackageResult packageProject(
    const NomadProject& project,
    const NomadPath& runtimeDirectory,
    bool force,
    bool dryRun = false,
    std::optional<CompilerOptions> compilerOptions = std::nullopt
);

} // namespace nomad
