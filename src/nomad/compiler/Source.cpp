// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Source.hpp>

#include <nomad/system/Path.hpp>

namespace nomad {

NomadString SourceText::getIdentity() const {
    return filePath ?
        pathToGenericUtf8(std::filesystem::absolute(*filePath).lexically_normal()) : sourceName;
}

} // namespace nomad
