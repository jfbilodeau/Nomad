// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/PhysicsWorld.hpp>

#include <cmath>

namespace nomad {

PhysicsWorld::PhysicsWorld(const NomadFloat gravityX, const NomadFloat gravityY) {
    if (!std::isfinite(gravityX) || !std::isfinite(gravityY)) {
        throw NomadException("PhysicsWorld gravity must be finite");
    }

    auto definition = b2DefaultWorldDef();
    definition.gravity = {gravityX, gravityY};
    m_worldId = b2CreateWorld(&definition);
    if (!getValid()) {
        throw NomadException("Failed to create PhysicsWorld");
    }
}

PhysicsWorld::~PhysicsWorld() {
    destroy();
}

bool PhysicsWorld::getValid() const noexcept {
    return b2World_IsValid(m_worldId);
}

b2WorldId PhysicsWorld::getWorldId() const {
    if (!getValid()) {
        throw NomadException("PhysicsWorld has been destroyed");
    }

    return m_worldId;
}

void PhysicsWorld::step(const NomadFloat timeStep) {
    const auto worldId = getWorldId();
    if (!std::isfinite(timeStep) || timeStep < 0.0f) {
        throw NomadException("PhysicsWorld time step must be finite and nonnegative");
    }

    b2World_Step(worldId, timeStep, 4);
}

void PhysicsWorld::destroy() noexcept {
    if (getValid()) {
        b2DestroyWorld(m_worldId);
    }

    m_worldId = {};
}

} // namespace nomad
