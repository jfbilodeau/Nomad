// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/system/ModulePackageTools.hpp>

namespace nomad {

class NomadConfiguration;

struct ModulePackageContext {
    const NomadConfiguration* source = nullptr;
    NomadConfiguration* release = nullptr;
    NomadPath projectDirectory = {};
    NomadPath resourceDirectory = {};
    NomadPath moduleDirectory = {};
    bool dryRun = false;
    NomadPath stagingDirectory = {};
    ModulePackageTools& tools;
};

} // namespace nomad
