// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/resource/FontType.hpp>

namespace nomad {

FontType::FontType(Runtime* runtime, const TypeId id):
    ClassType(
        runtime,
        id,
        "Font",
        ClassMode::Closed,
        {},
        NomadDoc("A font at a specific point size for displaying text.")
    )
{}

} // namespace nomad
