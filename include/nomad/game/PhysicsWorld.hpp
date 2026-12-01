// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

#include <box2d/box2d.h>

namespace nomad {

class PhysicsWorld final : public NomadObject {
public:
    PhysicsWorld(NomadFloat gravityX, NomadFloat gravityY);
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;
    ~PhysicsWorld() override;

    [[nodiscard]] bool getValid() const noexcept;
    [[nodiscard]] b2WorldId getWorldId() const;
    void step(NomadFloat timeStep);
    void destroy() noexcept;

private:
    b2WorldId m_worldId = {};
};

using PhysicsWorldRef = Reference<PhysicsWorld>;

} // namespace nomad
