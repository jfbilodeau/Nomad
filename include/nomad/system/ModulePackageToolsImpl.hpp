// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/system/ModulePackageTools.hpp>

#include <functional>

namespace nomad {

class ModulePackageToolsImpl final : public ModulePackageTools {
public:
    ModulePackageToolsImpl(
        std::function<void(const NomadPath&, const NomadPath&)> copyFile,
        std::function<void(const NomadPath&, const NomadPath&)> copyDirectory,
        std::function<void(const NomadPath&, NomadStringView)> writeFile,
        std::function<void(const NomadPath&)> recordFile,
        std::function<void(const NomadPath&)> excludeResource,
        std::function<bool(const NomadPath&)> isResourceExcluded
    );

    void copyFile(const NomadPath& source, const NomadPath& destination) override;
    void copyDirectory(const NomadPath& source, const NomadPath& destination) override;
    void writeFile(const NomadPath& path, NomadStringView content) override;
    void recordFile(const NomadPath& path) override;
    void excludeResource(const NomadPath& path) override;
    [[nodiscard]] bool isResourceExcluded(const NomadPath& path) const override;

private:
    std::function<void(const NomadPath&, const NomadPath&)> m_copyFile;
    std::function<void(const NomadPath&, const NomadPath&)> m_copyDirectory;
    std::function<void(const NomadPath&, NomadStringView)> m_writeFile;
    std::function<void(const NomadPath&)> m_recordFile;
    std::function<void(const NomadPath&)> m_excludeResource;
    std::function<bool(const NomadPath&)> m_isResourceExcluded;
};

} // namespace nomad
