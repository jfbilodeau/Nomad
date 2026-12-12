// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/PhysicsBodyType.hpp>

namespace nomad {

PhysicsBodyType::PhysicsBodyType(Runtime* runtime, const TypeId id):
    ClassType(runtime, id, "PhysicsBody", ClassMode::Closed)
{}

} // namespace nomad
