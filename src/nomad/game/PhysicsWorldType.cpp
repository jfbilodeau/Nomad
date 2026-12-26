// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/PhysicsWorldType.hpp>

namespace nomad {

PhysicsWorldType::PhysicsWorldType(Runtime* runtime, const TypeId id):
    ClassType(runtime, id, "PhysicsWorld", ClassMode::Closed)
{}

} // namespace nomad
