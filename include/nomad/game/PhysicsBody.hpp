// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/game/BodyType.hpp>
#include <nomad/game/PhysicsBodyType.hpp>
#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/geometry/PointF.hpp>
#include <nomad/geometry/RectangleF.hpp>

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

#include <box2d/box2d.h>

namespace nomad {

namespace generated::game {
class PhysicsWorld;
class PointF;
class RectangleF;
enum class body : NomadInteger;
}

class PhysicsBody final : public NomadObject {
public:
    using TypeDescriptor = PhysicsBodyType;

    [[nodiscard]] static PhysicsBody* create(
        VirtualMachine& machine,
        const generated::game::PhysicsWorld& world,
        generated::game::body type
    );

    PhysicsBody(PhysicsWorldRef world, BodyType type);
    PhysicsBody(const PhysicsBody&) = delete;
    PhysicsBody& operator=(const PhysicsBody&) = delete;
    ~PhysicsBody() override;

    [[nodiscard]] bool getValid() const noexcept;
    [[nodiscard]] b2BodyId getBodyId() const;
    [[nodiscard]] NomadFloat getX() const;
    [[nodiscard]] NomadFloat getY() const;
    [[nodiscard]] NomadFloat getAngle() const;
    [[nodiscard]] NomadBoolean getValid(VirtualMachine& machine) const;
    [[nodiscard]] NomadFloat getX(VirtualMachine& machine) const;
    [[nodiscard]] NomadFloat getY(VirtualMachine& machine) const;
    [[nodiscard]] NomadFloat getAngle(VirtualMachine& machine) const;
    void setTransform(NomadFloat x, NomadFloat y, NomadFloat angle);
    void setTransform(VirtualMachine& machine, NomadFloat x, NomadFloat y, NomadFloat angle);
    void setVelocity(NomadFloat x, NomadFloat y);
    void setVelocity(VirtualMachine& machine, NomadFloat x, NomadFloat y);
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
    [[nodiscard]] NomadInteger addCircle(
        VirtualMachine& machine,
        const generated::game::PointF& center,
        NomadFloat radius,
        NomadInteger category,
        NomadInteger mask,
        NomadBoolean sensor
    );
    [[nodiscard]] NomadInteger addRectangle(
        VirtualMachine& machine,
        const generated::game::RectangleF& rectangle,
        NomadInteger category,
        NomadInteger mask,
        NomadBoolean sensor
    );
    void setContactEvents(b2ShapeId shapeId, NomadBoolean enabled);
    void setContactEvents(VirtualMachine& machine, NomadInteger shape, NomadBoolean enabled);
    void destroy() noexcept;
    void destroy(VirtualMachine& machine);

private:
    PhysicsWorldRef m_world;
    b2BodyId m_bodyId = {};
};

using PhysicsBodyRef = Reference<PhysicsBody>;

} // namespace nomad
