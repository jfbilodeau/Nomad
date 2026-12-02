// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <TestDirectory.hpp>

#include <nomad/system/ModuleHost.hpp>

namespace nomad::test {

class ModuleTestFixture {
public:
    ModuleTestFixture();
    ~ModuleTestFixture();
    ModuleTestFixture(const ModuleTestFixture&) = delete;
    ModuleTestFixture& operator=(const ModuleTestFixture&) = delete;

    [[nodiscard]] const TestDirectory& getDirectory() const;
    [[nodiscard]] ModuleHost& getHost() const;
    // Starting/resetting a session invalidates every borrowed view of the previous host.
    ModuleHost& start(
        std::vector<ModuleManifest> modules,
        ModuleMode mode = ModuleMode::Analysis,
        NomadConfiguration configuration = {},
        ProjectMetadata metadata = {}
    );
    void reset();

private:
    TestDirectory m_directory;
    std::unique_ptr<ModuleHost> m_host;
};

} // namespace nomad::test
