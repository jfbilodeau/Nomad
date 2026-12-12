// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/resource/AudioType.hpp>

namespace nomad {

AudioType::AudioType(Runtime* runtime, const TypeId id):
    ClassType(
        runtime,
        id,
        "Audio",
        ClassMode::Closed,
        {},
        NomadDoc("A sound effect that can be played, paused, resumed, stopped, looped, and adjusted independently.")
    )
{}

} // namespace nomad
