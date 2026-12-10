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
}

namespace generated::game {

using NativeBody = ::nomad::PhysicsBody;
using NativeTexture = ::nomad::Texture;
using NativeWorld = ::nomad::PhysicsWorld;

namespace {

const NativeTexture& requireNativeTexture(const Texture& receiver) {
    const auto* texture = dynamic_cast<const NativeTexture*>(receiver.getObject());
    if (texture == nullptr) {
        throw NomadException("Texture binding requires a native Texture resource");
    }

    return *texture;
}

} // namespace

NomadString TextureForeignImplementation::getName(VirtualMachine&, const Texture& receiver) {
    return requireNativeTexture(receiver).getName();
}

NomadInteger TextureForeignImplementation::getWidth(VirtualMachine&, const Texture& receiver) {
    return requireNativeTexture(receiver).getWidth();
}

NomadInteger TextureForeignImplementation::getHeight(VirtualMachine&, const Texture& receiver) {
    return requireNativeTexture(receiver).getHeight();
}

NomadBoolean TextureForeignImplementation::getValid(VirtualMachine&, const Texture& receiver) {
    return requireNativeTexture(receiver).getValid();
}

NomadObject* PhysicsWorldForeignImplementation::construct(
    VirtualMachine&,
    const NomadFloat gravityX,
    const NomadFloat gravityY
) {
    return new NativeWorld(gravityX, gravityY);
}

NomadBoolean PhysicsWorldForeignImplementation::getValid(
    VirtualMachine&,
    const PhysicsWorld& receiver
) {
    return static_cast<NativeWorld*>(receiver.getObject())->getValid();
}

void PhysicsWorldForeignImplementation::invokeStep(
    VirtualMachine&,
    const PhysicsWorld& receiver,
    const NomadFloat timeStep
) {
    static_cast<NativeWorld*>(receiver.getObject())->step(timeStep);
}

void PhysicsWorldForeignImplementation::invokeForEachCollision(
    VirtualMachine& machine,
    const PhysicsWorld& receiver,
    const PhysicsCollisionHandler& handler
) {
    const auto collisions = static_cast<NativeWorld*>(receiver.getObject())->getCollisions();
    for (const auto& collision : collisions) {
        const auto value = PhysicsCollision::create(
            machine,
            static_cast<PhysicsCollisionKind>(collision.kind),
            getPhysicsShapeToken(collision.firstShape),
            getPhysicsShapeToken(collision.secondShape)
        );
        handler.invoke(machine, value);
    }
}

void PhysicsWorldForeignImplementation::invokeDestroy(
    VirtualMachine&,
    const PhysicsWorld& receiver
) {
    static_cast<NativeWorld*>(receiver.getObject())->destroy();
}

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
