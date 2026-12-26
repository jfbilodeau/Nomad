// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/resource/TextureType.hpp>

namespace nomad {

TextureType::TextureType(Runtime* runtime, const TypeId id):
    ClassType(runtime, id, "Image", ClassMode::Closed)
{}

} // namespace nomad
