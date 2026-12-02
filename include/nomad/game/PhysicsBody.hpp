// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/game/BodyType.hpp>
#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/geometry/PointF.hpp>
#include <nomad/geometry/RectangleF.hpp>

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

#include <box2d/box2d.h>

namespace nomad {

class PhysicsBody final : public NomadObject {
public:
    PhysicsBody(PhysicsWorldRef world, BodyType type);
    PhysicsBody(const PhysicsBody&) = delete;
    PhysicsBody& operator=(const PhysicsBody&) = delete;
    ~PhysicsBody() override;

    [[nodiscard]] bool getValid() const noexcept;
    [[nodiscard]] b2BodyId getBodyId() const;
    [[nodiscard]] NomadFloat getX() const;
    [[nodiscard]] NomadFloat getY() const;
    [[nodiscard]] NomadFloat getAngle() const;
    void setTransform(NomadFloat x, NomadFloat y, NomadFloat angle);
    void setVelocity(NomadFloat x, NomadFloat y);
    [[nodiscard]] b2ShapeId addCircle(
        const PointF& center,
        NomadFloat radius,
        NomadInteger category,
        NomadInteger mask,
        NomadBoolean sensor
    );
    [[nodiscard]] b2ShapeId addRectangle(
        const RectangleF& rectangle,
        NomadInteger category,
        NomadInteger mask,
        NomadBoolean sensor
    );
    void setContactEvents(b2ShapeId shapeId, NomadBoolean enabled);
    void destroy() noexcept;

private:
    PhysicsWorldRef m_world;
    b2BodyId m_bodyId = {};
};

using PhysicsBodyRef = Reference<PhysicsBody>;

} // namespace nomad
