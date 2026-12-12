// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <cmath>

namespace nomad {

PhysicsWorld* PhysicsWorld::create(
    VirtualMachine&,
    const NomadFloat gravityX,
    const NomadFloat gravityY
) {
    return new PhysicsWorld(gravityX, gravityY);
}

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

NomadBoolean PhysicsWorld::getValid(VirtualMachine&) const {
    return getValid();
}

b2WorldId PhysicsWorld::getWorldId() const {
    if (!getValid()) {
        throw NomadException("PhysicsWorld has been destroyed");
    }

    return m_worldId;
}

std::vector<PhysicsCollision> PhysicsWorld::getCollisions() const {
    const auto worldId = getWorldId();
    const auto sensors = b2World_GetSensorEvents(worldId);
    const auto contacts = b2World_GetContactEvents(worldId);
    std::vector<PhysicsCollision> collisions;
    collisions.reserve(
        static_cast<NomadIndex>(sensors.beginCount) +
        static_cast<NomadIndex>(sensors.endCount) +
        static_cast<NomadIndex>(contacts.beginCount) +
        static_cast<NomadIndex>(contacts.endCount)
    );
    for (auto index = 0; index < sensors.beginCount; ++index) {
        const auto& event = sensors.beginEvents[index];
        collisions.push_back({
            PhysicsCollisionKind::SensorBegin, event.sensorShapeId, event.visitorShapeId
        });
    }

    for (auto index = 0; index < sensors.endCount; ++index) {
        const auto& event = sensors.endEvents[index];
        collisions.push_back({
            PhysicsCollisionKind::SensorEnd, event.sensorShapeId, event.visitorShapeId
        });
    }

    for (auto index = 0; index < contacts.beginCount; ++index) {
        const auto& event = contacts.beginEvents[index];
        collisions.push_back({
            PhysicsCollisionKind::ContactBegin, event.shapeIdA, event.shapeIdB
        });
    }

    for (auto index = 0; index < contacts.endCount; ++index) {
        const auto& event = contacts.endEvents[index];
        collisions.push_back({
            PhysicsCollisionKind::ContactEnd, event.shapeIdA, event.shapeIdB
        });
    }

    return collisions;
}

void PhysicsWorld::step(const NomadFloat timeStep) {
    const auto worldId = getWorldId();
    if (!std::isfinite(timeStep) || timeStep < 0.0f) {
        throw NomadException("PhysicsWorld time step must be finite and nonnegative");
    }

    b2World_Step(worldId, timeStep, 4);
}

void PhysicsWorld::step(VirtualMachine&, const NomadFloat timeStep) {
    step(timeStep);
}

void PhysicsWorld::forEachCollision(
    VirtualMachine& machine,
    const generated::game::PhysicsCollisionHandler& handler
) const {
    const auto collisions = getCollisions();
    for (const auto& collision : collisions) {
        const auto value = generated::game::PhysicsCollision::create(
            machine,
            static_cast<generated::game::PhysicsCollisionKind>(collision.kind),
            getPhysicsShapeToken(collision.firstShape),
            getPhysicsShapeToken(collision.secondShape)
        );
        handler.invoke(machine, value);
    }
}

void PhysicsWorld::destroy() noexcept {
    if (getValid()) {
        b2DestroyWorld(m_worldId);
    }

    m_worldId = {};
}

void PhysicsWorld::destroy(VirtualMachine&) {
    destroy();
}

} // namespace nomad
