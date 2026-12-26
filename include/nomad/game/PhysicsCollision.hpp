// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <box2d/box2d.h>

namespace nomad {

enum class PhysicsCollisionKind : NomadInteger {
    SensorBegin = 1,
    SensorEnd,
    ContactBegin,
    ContactEnd,
};

struct PhysicsCollision {
    PhysicsCollisionKind kind;
    b2ShapeId firstShape;
    b2ShapeId secondShape;
};

[[nodiscard]] NomadInteger getPhysicsShapeToken(b2ShapeId shapeId) noexcept;
[[nodiscard]] b2ShapeId getPhysicsShapeId(NomadInteger token) noexcept;

} // namespace nomad
