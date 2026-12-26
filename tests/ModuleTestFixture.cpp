// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <ModuleTestFixture.hpp>

#include <utility>

namespace nomad::test {

ModuleTestFixture::ModuleTestFixture():
    m_directory("nomad_module_session")
{}

ModuleTestFixture::~ModuleTestFixture() = default;

const TestDirectory& ModuleTestFixture::getDirectory() const {
    return m_directory;
}

ModuleHost& ModuleTestFixture::getHost() const {
    if (m_host == nullptr) {
        throw NomadException("Module test fixture has no active host");
    }

    return *m_host;
}

ModuleHost& ModuleTestFixture::start(
    std::vector<ModuleManifest> modules,
    const ModuleMode mode,
    NomadConfiguration configuration,
    ProjectMetadata metadata
) {
    reset();
    m_host = ModuleHost::create(
        std::move(configuration),
        m_directory.getPath(),
        std::move(modules),
        {},
        mode,
        std::move(metadata)
    );

    return *m_host;
}

void ModuleTestFixture::reset() {
    m_host.reset();
}

} // namespace nomad::test
