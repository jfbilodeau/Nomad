// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

namespace nomad {

class ModulePackageTools {
public:
    ModulePackageTools() = default;
    virtual ~ModulePackageTools() = default;

    ModulePackageTools(const ModulePackageTools&) = delete;
    ModulePackageTools& operator=(const ModulePackageTools&) = delete;

    virtual void copyFile(const NomadPath& source, const NomadPath& destination) = 0;
    virtual void copyDirectory(const NomadPath& source, const NomadPath& destination) = 0;
    virtual void writeFile(const NomadPath& path, NomadStringView content) = 0;
    virtual void recordFile(const NomadPath& path) = 0;
    virtual void excludeResource(const NomadPath& path) = 0;
    [[nodiscard]] virtual bool isResourceExcluded(const NomadPath& path) const = 0;
};

} // namespace nomad
