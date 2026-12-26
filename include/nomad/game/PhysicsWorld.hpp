// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/game/PhysicsCollision.hpp>
#include <nomad/game/PhysicsWorldType.hpp>

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

#include <box2d/box2d.h>

#include <vector>

namespace nomad {

class VirtualMachine;

namespace generated::game {
class PhysicsCollisionHandler;
}

class PhysicsWorld final : public NomadObject {
public:
    using TypeDescriptor = PhysicsWorldType;

    [[nodiscard]] static PhysicsWorld* create(
        VirtualMachine& machine,
        NomadFloat gravityX,
        NomadFloat gravityY
    );

    PhysicsWorld(NomadFloat gravityX, NomadFloat gravityY);
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;
    ~PhysicsWorld() override;

    [[nodiscard]] bool getValid() const noexcept;
    [[nodiscard]] NomadBoolean getValid(VirtualMachine& machine) const;
    [[nodiscard]] b2WorldId getWorldId() const;
    [[nodiscard]] std::vector<PhysicsCollision> getCollisions() const;
    void step(NomadFloat timeStep);
    void step(VirtualMachine& machine, NomadFloat timeStep);
    void forEachCollision(
        VirtualMachine& machine,
        const generated::game::PhysicsCollisionHandler& handler
    ) const;
    void destroy() noexcept;
    void destroy(VirtualMachine& machine);

private:
    b2WorldId m_worldId = {};
};

using PhysicsWorldRef = Reference<PhysicsWorld>;

} // namespace nomad
