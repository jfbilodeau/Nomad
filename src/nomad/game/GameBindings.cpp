// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/GameBindings.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/EntityObject.hpp>
#include <nomad/game/PhysicsBody.hpp>
#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/modules/ForeignBinding.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

namespace {

Entity& getEntity(const NomadObject& object) {
    const auto* reference = dynamic_cast<const EntityObject*>(&object);
    if (reference == nullptr) {
        throw NomadException("Entity geometry requires a scene-created entity reference");
    }

    return reference->getEntity();
}

void bindPhysicsWorld(Runtime& runtime) {
    using World = PhysicsWorld;
    using ForeignBindings = generated::game::PhysicsWorldForeignBindings;
    ForeignBindings::bindConstructor<World>(
        runtime,
        [](const NomadFloat gravityX, const NomadFloat gravityY) {
            return new World(gravityX, gravityY);
        }
    );
    ForeignBindings::bindGetValid<World>(runtime, [](const World& world) {
        return world.getValid();
    });
    ForeignBindings::bindStep<World>(runtime, [](World& world, const NomadFloat timeStep) {
        world.step(timeStep);
    });
    const auto& owner = generated::game::PhysicsWorld::bind(runtime).getType();
    const auto* handlerType = generated::game::PhysicsCollisionHandler::bind(runtime)
        .getConstantBinding(0).valueType;
    const auto enumeration = runtime.resolveMethod(&owner, "forEachCollision", {handlerType});
    if (!enumeration.isResolved()) {
        throw NomadException("Cannot resolve PhysicsWorld.forEachCollision");
    }

    (void)binding::requireForeignMethod(runtime, enumeration.id, owner);
    runtime.bindNativeMethod(enumeration.id, [](VirtualMachine* active) {
        const auto collisions = active->getThisAs<World>()->getCollisions();
        const generated::game::PhysicsCollisionHandler handler(
            *active,
            ClosureRef(active->getParameter(0).asObject<Closure>())
        );
        for (const auto& collision : collisions) {
            const auto value = generated::game::PhysicsCollision::create(
                *active,
                static_cast<generated::game::PhysicsCollisionKind>(collision.kind),
                getPhysicsShapeToken(collision.firstShape),
                getPhysicsShapeToken(collision.secondShape)
            );
            handler.invoke(*active, value);
        }
    });
    ForeignBindings::bindDestroy<World>(runtime, [](World& world) {
        world.destroy();
    });
}

void bindPhysicsBody(Runtime& runtime) {
    using Body = PhysicsBody;
    using World = PhysicsWorld;
    using ForeignBindings = generated::game::PhysicsBodyForeignBindings;
    ForeignBindings::bindConstructor<Body>(
        runtime,
        [](const generated::game::PhysicsWorld& world, const generated::game::body type) {
            return new Body(
                PhysicsWorldRef(static_cast<World*>(world.getObject())),
                static_cast<BodyType>(type)
            );
        }
    );
    ForeignBindings::bindGetValid<Body>(runtime, [](const Body& body) {
        return body.getValid();
    });
    ForeignBindings::bindGetX<Body>(runtime, [](const Body& body) {
        return body.getX();
    });
    ForeignBindings::bindGetY<Body>(runtime, [](const Body& body) {
        return body.getY();
    });
    ForeignBindings::bindGetAngle<Body>(runtime, [](const Body& body) {
        return body.getAngle();
    });
    ForeignBindings::bindSetTransform<Body>(
        runtime,
        [](
            Body& body,
            const NomadFloat x,
            const NomadFloat y,
            const NomadFloat angle
        ) {
            body.setTransform(x, y, angle);
        }
    );
    ForeignBindings::bindSetVelocity<Body>(
        runtime,
        [](Body& body, const NomadFloat x, const NomadFloat y) {
            body.setVelocity(x, y);
        }
    );
    ForeignBindings::bindAddCircle<Body>(
        runtime,
        [](
            Body& body,
            const generated::game::Point& center,
            const NomadFloat radius,
            const NomadInteger category,
            const NomadInteger mask,
            const NomadBoolean sensor
        ) {
            return getPhysicsShapeToken(
                body.addCircle({center.getX(), center.getY()}, radius, category, mask, sensor)
            );
        }
    );
    ForeignBindings::bindAddRectangle<Body>(
        runtime,
        [](
            Body& body,
            const generated::game::Rectangle& rectangle,
            const NomadInteger category,
            const NomadInteger mask,
            const NomadBoolean sensor
        ) {
            return getPhysicsShapeToken(
                body.addRectangle(
                    {rectangle.getX(), rectangle.getY(), rectangle.getWidth(), rectangle.getHeight()},
                    category,
                    mask,
                    sensor
                )
            );
        }
    );
    ForeignBindings::bindSetContactEvents<Body>(
        runtime,
        [](Body& body, const NomadInteger shape, const NomadBoolean enabled) {
            body.setContactEvents(getPhysicsShapeId(shape), enabled);
        }
    );
    ForeignBindings::bindDestroy<Body>(runtime, [](Body& body) {
        body.destroy();
    });
}

} // namespace

void bindEntityProperties(Runtime& runtime) {
    using Bindings = generated::game::game_EntityForeignBindings;
    Bindings::bindGetHeight<NomadObject>(runtime, [](const NomadObject& object) {
        return getEntity(object).getHeight();
    });
    Bindings::bindSetHeight<NomadObject>(runtime, [](NomadObject& object, const NomadFloat value) {
        getEntity(object).setHeight(value);
    });
    Bindings::bindGetWidth<NomadObject>(runtime, [](const NomadObject& object) {
        return getEntity(object).getWidth();
    });
    Bindings::bindSetWidth<NomadObject>(runtime, [](NomadObject& object, const NomadFloat value) {
        getEntity(object).setWidth(value);
    });
    Bindings::bindGetX<NomadObject>(runtime, [](const NomadObject& object) {
        return getEntity(object).getX();
    });
    Bindings::bindSetX<NomadObject>(runtime, [](NomadObject& object, const NomadFloat value) {
        getEntity(object).setX(value);
    });
    Bindings::bindGetY<NomadObject>(runtime, [](const NomadObject& object) {
        return getEntity(object).getY();
    });
    Bindings::bindSetY<NomadObject>(runtime, [](NomadObject& object, const NomadFloat value) {
        getEntity(object).setY(value);
    });
}

void bindGameTypes(Runtime& runtime) {
    bindEntityProperties(runtime);
    bindPhysicsWorld(runtime);
    bindPhysicsBody(runtime);
}

} // namespace nomad
