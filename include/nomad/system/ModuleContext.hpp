// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/system/ModuleHostTools.hpp>
#include <nomad/system/ModuleMode.hpp>

#include <span>

namespace nomad {

class NomadConfiguration;
struct ProjectMetadata;

struct ModuleContext {
    const NomadConfiguration* configuration = nullptr;
    ModuleMode mode = {};
    NomadPath projectDirectory = {};
    NomadPath moduleDirectory = {};
    // Runtime launches supply module options followed by optional "--" application arguments, without argv[0].
    std::span<const NomadString> arguments = {};
    const ProjectMetadata* projectMetadata = nullptr;
    ModuleHostTools& tools;
};

} // namespace nomad
