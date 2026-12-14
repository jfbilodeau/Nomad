// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#include <nomad/system/ModulePackageToolsImpl.hpp>

#include <nomad/system/ModuleManifest.hpp>

#include <utility>

namespace nomad {

ModulePackageToolsImpl::ModulePackageToolsImpl(
    std::function<void(const NomadPath&, const NomadPath&)> copyFile,
    std::function<void(const NomadPath&, const NomadPath&)> copyDirectory,
    std::function<void(const NomadPath&, NomadStringView)> writeFile,
    std::function<void(const NomadPath&)> recordFile,
    std::function<void(const NomadPath&)> excludeResource,
    std::function<bool(const NomadPath&)> isResourceExcluded
) : m_copyFile(std::move(copyFile)),
    m_copyDirectory(std::move(copyDirectory)),
    m_writeFile(std::move(writeFile)),
    m_recordFile(std::move(recordFile)),
    m_excludeResource(std::move(excludeResource)),
    m_isResourceExcluded(std::move(isResourceExcluded)) {
}

void ModulePackageToolsImpl::copyFile(const NomadPath& source, const NomadPath& destination) {
    if (!m_copyFile) {
        throw ModuleException("Module package file copying is unavailable");
    }

    m_copyFile(source, destination);
}

void ModulePackageToolsImpl::copyDirectory(const NomadPath& source, const NomadPath& destination) {
    if (!m_copyDirectory) {
        throw ModuleException("Module package directory copying is unavailable");
    }

    m_copyDirectory(source, destination);
}

void ModulePackageToolsImpl::writeFile(const NomadPath& path, const NomadStringView content) {
    if (!m_writeFile) {
        throw ModuleException("Module package file writing is unavailable");
    }

    m_writeFile(path, content);
}

void ModulePackageToolsImpl::recordFile(const NomadPath& path) {
    if (!m_recordFile) {
        throw ModuleException("Module package file recording is unavailable");
    }

    m_recordFile(path);
}

void ModulePackageToolsImpl::excludeResource(const NomadPath& path) {
    if (!m_excludeResource) {
        throw ModuleException("Module package resource exclusion is unavailable");
    }

    m_excludeResource(path);
}

bool ModulePackageToolsImpl::isResourceExcluded(const NomadPath& path) const {
    if (!m_isResourceExcluded) {
        throw ModuleException("Module package resource exclusion queries are unavailable");
    }

    return m_isResourceExcluded(path);
}

} // namespace nomad
