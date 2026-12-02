// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/PhysicsCollision.hpp>

#include <bit>
#include <cstdint>

namespace nomad {

NomadInteger getPhysicsShapeToken(const b2ShapeId shapeId) noexcept {
    return std::bit_cast<NomadInteger>(b2StoreShapeId(shapeId));
}

b2ShapeId getPhysicsShapeId(const NomadInteger token) noexcept {
    return b2LoadShapeId(std::bit_cast<std::uint64_t>(token));
}

} // namespace nomad
