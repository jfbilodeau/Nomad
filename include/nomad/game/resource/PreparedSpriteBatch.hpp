// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/game/resource/Texture.hpp>

#include <nomad/geometry/Rectangle.hpp>

#include <vector>

namespace nomad {

struct PreparedSpriteDefinition {
    NomadString name;
    TextureRef texture;
    Rectangle source;
    Rectangle frame;
};

struct PreparedSpriteBatch {
    std::vector<TextureRef> textures;
    std::vector<PreparedSpriteDefinition> sprites;
};

} // namespace nomad
