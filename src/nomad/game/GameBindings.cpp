// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/GameBindings.hpp>

#include <nomad/game/PhysicsBody.hpp>
#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/game/resource/Texture.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

void bindGameTypes(Runtime& runtime) {
    generated::game::bindForeignImplementations(runtime);
    generated::game::bindTextureMembers<Texture>(runtime);
    generated::game::bindPhysicsWorldMembers<PhysicsWorld>(runtime);
}

namespace generated::game {

using NativeBody = ::nomad::PhysicsBody;
using NativeWorld = ::nomad::PhysicsWorld;

NomadObject* PhysicsBodyForeignImplementation::construct(
    VirtualMachine&,
    const PhysicsWorld& world,
    const body type
) {
    return new NativeBody(
        PhysicsWorldRef(static_cast<NativeWorld*>(world.getObject())),
        static_cast<BodyType>(type)
    );
}

NomadBoolean PhysicsBodyForeignImplementation::getValid(
    VirtualMachine&,
    const PhysicsBody& receiver
) {
    return static_cast<NativeBody*>(receiver.getObject())->getValid();
}

NomadFloat PhysicsBodyForeignImplementation::getX(
    VirtualMachine&,
    const PhysicsBody& receiver
) {
    return static_cast<NativeBody*>(receiver.getObject())->getX();
}

NomadFloat PhysicsBodyForeignImplementation::getY(
    VirtualMachine&,
    const PhysicsBody& receiver
) {
    return static_cast<NativeBody*>(receiver.getObject())->getY();
}

NomadFloat PhysicsBodyForeignImplementation::getAngle(
    VirtualMachine&,
    const PhysicsBody& receiver
) {
    return static_cast<NativeBody*>(receiver.getObject())->getAngle();
}

void PhysicsBodyForeignImplementation::invokeSetTransform(
    VirtualMachine&,
    const PhysicsBody& receiver,
    const NomadFloat x,
    const NomadFloat y,
    const NomadFloat angle
) {
    static_cast<NativeBody*>(receiver.getObject())->setTransform(x, y, angle);
}

void PhysicsBodyForeignImplementation::invokeSetVelocity(
    VirtualMachine&,
    const PhysicsBody& receiver,
    const NomadFloat x,
    const NomadFloat y
) {
    static_cast<NativeBody*>(receiver.getObject())->setVelocity(x, y);
}

NomadInteger PhysicsBodyForeignImplementation::invokeAddCircle(
    VirtualMachine&,
    const PhysicsBody& receiver,
    const PointF& center,
    const NomadFloat radius,
    const NomadInteger category,
    const NomadInteger mask,
    const NomadBoolean sensor
) {
    return getPhysicsShapeToken(static_cast<NativeBody*>(receiver.getObject())->addCircle(
        {center.getX(), center.getY()}, radius, category, mask, sensor
    ));
}

NomadInteger PhysicsBodyForeignImplementation::invokeAddRectangle(
    VirtualMachine&,
    const PhysicsBody& receiver,
    const RectangleF& rectangle,
    const NomadInteger category,
    const NomadInteger mask,
    const NomadBoolean sensor
) {
    return getPhysicsShapeToken(static_cast<NativeBody*>(receiver.getObject())->addRectangle(
        {rectangle.getX(), rectangle.getY(), rectangle.getWidth(), rectangle.getHeight()},
        category,
        mask,
        sensor
    ));
}

void PhysicsBodyForeignImplementation::invokeSetContactEvents(
    VirtualMachine&,
    const PhysicsBody& receiver,
    const NomadInteger shape,
    const NomadBoolean enabled
) {
    static_cast<NativeBody*>(receiver.getObject())->setContactEvents(getPhysicsShapeId(shape), enabled);
}

void PhysicsBodyForeignImplementation::invokeDestroy(
    VirtualMachine&,
    const PhysicsBody& receiver
) {
    static_cast<NativeBody*>(receiver.getObject())->destroy();
}

} // namespace generated::game

} // namespace nomad
