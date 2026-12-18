// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/system/ModuleBindings.hpp>

namespace nomad::test {

class FixtureModuleBindings final : public ModuleBindings {
public:
    FixtureModuleBindings(NomadPath directory, NomadString failure);

    void bindImplementations(Runtime& runtime) override;
    void registerBindings(Runtime& runtime) override;
    void releaseBindings() noexcept override;

private:
    void record(NomadStringView event) const;

    NomadPath m_directory;
    NomadString m_failure;
};

} // namespace nomad::test
