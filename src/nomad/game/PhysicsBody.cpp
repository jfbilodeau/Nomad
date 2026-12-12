// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/PhysicsBody.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <cmath>
#include <cstdint>
#include <utility>

namespace nomad {

namespace {

b2ShapeDef createShapeDefinition(
    const NomadInteger category,
    const NomadInteger mask,
    const NomadBoolean sensor
) {
    auto definition = b2DefaultShapeDef();
    definition.isSensor = sensor;
    definition.enableSensorEvents = true;
    definition.filter = {
        static_cast<std::uint64_t>(category),
        static_cast<std::uint64_t>(mask),
        0
    };

    return definition;
}

} // namespace

PhysicsBody* PhysicsBody::create(
    VirtualMachine&,
    const generated::game::PhysicsWorld& world,
    const generated::game::body type
) {
    return new PhysicsBody(
        PhysicsWorldRef(dynamic_cast<PhysicsWorld*>(world.getObject())),
        static_cast<BodyType>(type)
    );
}

PhysicsBody::PhysicsBody(PhysicsWorldRef world, const BodyType type):
    m_world(std::move(world))
{
    if (m_world == nullptr || !m_world->getValid()) {
        throw NomadException("PhysicsBody requires a live PhysicsWorld");
    }

    auto definition = b2DefaultBodyDef();
    switch (type) {
    case BodyType::Static:
        definition.type = b2_staticBody;
        break;
    case BodyType::Dynamic:
        definition.type = b2_dynamicBody;
        break;
    case BodyType::Kinematic:
        definition.type = b2_kinematicBody;
        break;
    default:
        throw NomadException("Invalid PhysicsBody type");
    }

    m_bodyId = b2CreateBody(m_world->getWorldId(), &definition);
    if (!getValid()) {
        throw NomadException("Failed to create PhysicsBody");
    }
}

PhysicsBody::~PhysicsBody() {
    destroy();
}

bool PhysicsBody::getValid() const noexcept {
    return m_world != nullptr && m_world->getValid() && b2Body_IsValid(m_bodyId);
}

b2BodyId PhysicsBody::getBodyId() const {
    if (!getValid()) {
        throw NomadException("PhysicsBody has been destroyed");
    }

    return m_bodyId;
}

NomadFloat PhysicsBody::getX() const {
    return b2Body_GetPosition(getBodyId()).x;
}

NomadFloat PhysicsBody::getY() const {
    return b2Body_GetPosition(getBodyId()).y;
}

NomadFloat PhysicsBody::getAngle() const {
    return b2Rot_GetAngle(b2Body_GetRotation(getBodyId()));
}

NomadBoolean PhysicsBody::getValid(VirtualMachine&) const {
    return getValid();
}

NomadFloat PhysicsBody::getX(VirtualMachine&) const {
    return getX();
}

NomadFloat PhysicsBody::getY(VirtualMachine&) const {
    return getY();
}

NomadFloat PhysicsBody::getAngle(VirtualMachine&) const {
    return getAngle();
}

void PhysicsBody::setTransform(
    const NomadFloat x,
    const NomadFloat y,
    const NomadFloat angle
) {
    const auto bodyId = getBodyId();
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(angle)) {
        throw NomadException("PhysicsBody transform must be finite");
    }

    b2Body_SetTransform(bodyId, {x, y}, b2MakeRot(angle));
}

void PhysicsBody::setTransform(
    VirtualMachine&,
    const NomadFloat x,
    const NomadFloat y,
    const NomadFloat angle
) {
    setTransform(x, y, angle);
}

void PhysicsBody::setVelocity(const NomadFloat x, const NomadFloat y) {
    const auto bodyId = getBodyId();
    if (!std::isfinite(x) || !std::isfinite(y)) {
        throw NomadException("PhysicsBody velocity must be finite");
    }

    b2Body_SetLinearVelocity(bodyId, {x, y});
}

void PhysicsBody::setVelocity(VirtualMachine&, const NomadFloat x, const NomadFloat y) {
    setVelocity(x, y);
}

b2ShapeId PhysicsBody::addCircle(
    const PointF& center,
    const NomadFloat radius,
    const NomadInteger category,
    const NomadInteger mask,
    const NomadBoolean sensor
) {
    const auto bodyId = getBodyId();
    if (
        !std::isfinite(center.getX()) ||
        !std::isfinite(center.getY()) ||
        !std::isfinite(radius) ||
        radius < 0.0f
    ) {
        throw NomadException("PhysicsBody circle requires a finite center and nonnegative finite radius");
    }

    const auto definition = createShapeDefinition(category, mask, sensor);
    const b2Circle circle{{center.getX(), center.getY()}, radius};
    const auto shapeId = b2CreateCircleShape(bodyId, &definition, &circle);
    if (!b2Shape_IsValid(shapeId)) {
        throw NomadException("Failed to add circle to PhysicsBody");
    }

    return shapeId;
}

NomadInteger PhysicsBody::addCircle(
    VirtualMachine&,
    const generated::game::PointF& center,
    const NomadFloat radius,
    const NomadInteger category,
    const NomadInteger mask,
    const NomadBoolean sensor
) {
    return getPhysicsShapeToken(addCircle(
        {center.getX(), center.getY()},
        radius,
        category,
        mask,
        sensor
    ));
}

NomadInteger PhysicsBody::addRectangle(
    VirtualMachine&,
    const generated::game::RectangleF& rectangle,
    const NomadInteger category,
    const NomadInteger mask,
    const NomadBoolean sensor
) {
    return getPhysicsShapeToken(addRectangle(
        {rectangle.getX(), rectangle.getY(), rectangle.getWidth(), rectangle.getHeight()},
        category,
        mask,
        sensor
    ));
}

b2ShapeId PhysicsBody::addRectangle(
    const RectangleF& rectangle,
    const NomadInteger category,
    const NomadInteger mask,
    const NomadBoolean sensor
) {
    const auto bodyId = getBodyId();
    const auto halfWidth = rectangle.getWidth() / 2.0f;
    const auto halfHeight = rectangle.getHeight() / 2.0f;
    const auto centerX = rectangle.getLeft() + halfWidth;
    const auto centerY = rectangle.getTop() + halfHeight;
    if (
        !std::isfinite(rectangle.getLeft()) ||
        !std::isfinite(rectangle.getTop()) ||
        !std::isfinite(halfWidth) ||
        !std::isfinite(halfHeight) ||
        !std::isfinite(centerX) ||
        !std::isfinite(centerY) ||
        halfWidth <= 0.0f ||
        halfHeight <= 0.0f
    ) {
        throw NomadException("PhysicsBody rectangle requires finite coordinates and positive finite dimensions");
    }

    const auto definition = createShapeDefinition(category, mask, sensor);
    const auto polygon = b2MakeOffsetBox(halfWidth, halfHeight, {centerX, centerY}, b2Rot_identity);
    const auto shapeId = b2CreatePolygonShape(bodyId, &definition, &polygon);
    if (!b2Shape_IsValid(shapeId)) {
        throw NomadException("Failed to add rectangle to PhysicsBody");
    }

    return shapeId;
}

void PhysicsBody::setContactEvents(const b2ShapeId shapeId, const NomadBoolean enabled) {
    const auto bodyId = getBodyId();
    // Box2D subtracts one from the shape index during validation.
    if (
        shapeId.index1 <= 0 ||
        !b2Shape_IsValid(shapeId) ||
        !B2_ID_EQUALS(b2Shape_GetBody(shapeId), bodyId)
    ) {
        throw NomadException("PhysicsBody contact events require a live shape owned by this body");
    }

    b2Shape_EnableContactEvents(shapeId, enabled);
}

void PhysicsBody::setContactEvents(
    VirtualMachine&,
    const NomadInteger shape,
    const NomadBoolean enabled
) {
    setContactEvents(getPhysicsShapeId(shape), enabled);
}

void PhysicsBody::destroy() noexcept {
    if (getValid()) {
        b2DestroyBody(m_bodyId);
    }

    m_bodyId = {};
    m_world.reset();
}

void PhysicsBody::destroy(VirtualMachine&) {
    destroy();
}

} // namespace nomad
