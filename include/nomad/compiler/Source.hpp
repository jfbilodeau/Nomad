// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/CompilerDiagnostic.hpp>

#include <filesystem>
#include <optional>
#include <vector>

namespace nomad {

// The name identifies the source in diagnostics; it need not refer to a file on disk.
struct SourceText {
    NomadString sourceName;
    NomadString text;
    // Identifies the backing file, if any. The supplied text remains authoritative.
    std::optional<std::filesystem::path> filePath = std::nullopt;

    [[nodiscard]] NomadString getIdentity() const;
};

struct ScriptSource {
    NomadString scriptName;
    SourceText source;
    NomadString owner = {};
    NomadPath relativePath = {};
    NomadString receiverTypeName = {};
};

struct ObjectScriptRoot {
    NomadPath path;
    NomadString receiverTypeName;
};

struct SourceRoot {
    NomadPath path;
    NomadString owner = {};
    bool required = true;
    // Filesystem paths resolved independently of this root, using normal path semantics.
    std::vector<NomadPath> excludedPaths = {};
    // Prefix for file-entry identities; diagnostic paths and ownership are unchanged.
    NomadString namePrefix = {};
};

struct SourceBatch {
    std::vector<ScriptSource> sources;
    std::vector<CompilerDiagnostic> diagnostics;
};

} // namespace nomad
