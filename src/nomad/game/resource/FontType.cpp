// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/resource/FontType.hpp>

namespace nomad {

FontType::FontType(Runtime* runtime, const TypeId id):
    ClassType(runtime, id, "Font", ClassMode::Closed)
{}

} // namespace nomad
