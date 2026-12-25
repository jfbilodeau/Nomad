// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Entity.hpp>

#include <nomad/collections/Array1dObject.hpp>

#include <nomad/game/Canvas.hpp>
#include <nomad/game/EntityObject.hpp>
#include <nomad/game/EventRegistration.hpp>
#include <nomad/game/Game.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/geometry/Intersection.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/game/resource/Animation.hpp>
#include <nomad/game/resource/Font.hpp>
#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Sprite.hpp>

#include <algorithm>
#include <utility>

namespace nomad {

namespace {

Scene* bindEntityScene(Scene& scene) {
    if (scene.getGame() == nullptr) {
        throw NomadException("Cannot create Entity: its scene must belong to a Game");
    }

    return &scene;
}

Array1dObjectRef createCollisionEntities(Runtime& runtime, Entity* counterpart) {
    const auto result = Array1dObjectRef::adopt(new Array1dObject(
        runtime.getTypeByName("Entity"),
        counterpart != nullptr ? 1 : 0
    ));
    if (counterpart != nullptr) {
        RuntimeValue value;
        value.setObjectValue(counterpart->getEntityObject());
        result->setValue(0, value);
    }

    return result;
}

} // namespace

Entity::Entity(
    Scene& scene,
    const VariableMap* variableMap,
    const NomadId id,
    const NomadFloat x,
    const NomadFloat y,
    const NomadInteger layer
):
    m_scene(bindEntityScene(scene)),
    m_entityObject(EntityObjectRef::adopt(new EntityObject(*this, id, x, y))),
    m_layer(layer),
    m_variables(variableMap)
{
}

Entity::~Entity() {
    m_entityObject->detachEntity();
    invalidateTextTexture(); // Clear the text texture if it exists
}

void Entity::update(const Scene* scene) {
    const auto game = scene->getGame();

    // Run system functions
    executeSystemsBeforeUpdate();

    const auto updateClosure = getOnUpdate();

    if (updateClosure != nullptr) {
        const auto updateReceiver = m_entityObject;
        RuntimeValue receiver;
        receiver.setObjectValue(updateReceiver.get());
        game->executeFunction(updateClosure.get(), m_scene, this, {receiver});
        (void)updateReceiver->getEntity();
    }

    // Run after update systems.
    executeSystemsAfterUpdate();

    // Update movement.
    if (getMovingToDestination()) {
        auto& machine = game->getVirtualMachine();
        generated::game::Entity object(machine, m_entityObject.get());
        const auto arrival = object.invokeAdvanceMovement(machine, static_cast<NomadFloat>(game->getFps()));
        const auto& callback = arrival.getClosure();
        if (callback != nullptr && !callback->isEmpty()) {
            const auto arrivalReceiver = m_entityObject;
            RuntimeValue receiver;
            receiver.setObjectValue(arrivalReceiver.get());
            game->executeFunction(callback.get(), m_scene, this, {receiver});
            (void)arrivalReceiver->getEntity();
        }
    }

    // Do we need to select new animation?
    if (getAnimationDirty()) {
        setAnimationDirty(false);
        const auto animationName = getAnimationName();
        const auto animationVariant = getAnimationVariant();
        const auto animationDirection = getAnimationDirection();

        auto animation = game->getResources()->getAnimations()->getAnimation(
            animationName.empty() ? getName() : animationName,
            animationVariant,
            animationDirection
            );

        if (animation == nullptr) {
            log::warning(
                "Animation '" + animationName + "_" + animationVariant + "_" + animationDirection +
                "' not found"
                );
        }

        setAnimation(animation);
    }

    // Update animation
    if (m_animation != nullptr) {
        const auto frameCount = m_animation->getFrameCount();
        if (frameCount == 0) {
            m_sprite.reset();

            return;
        }

        auto& machine = game->getVirtualMachine();
        generated::game::Entity object(machine, m_entityObject.get());
        if (!m_sprite) {
            const auto frameIndex = static_cast<NomadIndex>(object.getAnimationFrameIndex(machine));
            setAnimationFrame(m_animation->getFrame(frameIndex));
        }

        if (object.invokeAdvanceAnimationCountdown(machine)) {
            const auto completed = object.invokeAdvanceAnimationFrame(
                machine,
                static_cast<NomadInteger>(frameCount)
            );
            if (completed) {
                if (!object.getAnimationRepeat(machine)) {
                    const auto frame = object.getAnimationReverse(machine) ?
                        m_animation->getFrame(0) : m_animation->getLastFrame();
                    setSprite(frame ? &*frame : nullptr);
                }

                const auto completion = object.getOnAnimationEnd(machine);
                const auto& callback = completion.getClosure();
                if (callback != nullptr && !callback->isEmpty()) {
                    const auto completionReceiver = m_entityObject;
                    RuntimeValue receiver;
                    receiver.setObjectValue(completionReceiver.get());
                    game->executeFunction(callback.get(), m_scene, this, {receiver});
                    (void)completionReceiver->getEntity();
                }
            }

            // Update sprite if the animation has not been stopped
            if (m_animation != nullptr) {
                if (m_animation->getFrameCount() == 0) {
                    m_sprite.reset();

                    return;
                }

                object.invokeReloadAnimationCountdown(machine);
                const auto frameIndex = static_cast<NomadIndex>(object.getAnimationFrameIndex(machine));
                setAnimationFrame(m_animation->getFrame(frameIndex));
            }
        }
    }
}

void Entity::render(Canvas* canvas) {
    if (!isVisible()) {
        return;
    }

    const NomadFloat entity_x = getX();
    const NomadFloat entity_y = getY();

    if (m_sprite) {
        const auto sprite_x = entity_x - getSpriteX();
        const auto sprite_y = entity_y - getSpriteY();

        canvas->renderSprite(&*m_sprite, sprite_x, sprite_y, getOpacity());
    }

    if (m_textTexture == nullptr && !m_textValue.empty()) {
        generateTextTexture(canvas);
    }

    if (m_textTexture != nullptr) {
        PointF textAnchor;

        const auto textX = m_textPosition.getX();
        const auto textY = m_textPosition.getY();

        const auto textWidth = static_cast<Coord>(m_textTexture->getWidth());
        const auto textHeight = static_cast<Coord>(m_textTexture->getHeight());

        switch (m_textAlignment) {
        case Alignment::TopLeft:
            textAnchor.set(textX - textWidth, textY - textHeight);
            break;

        case Alignment::TopMiddle:
            textAnchor.set(textX - (textWidth / 2), textY - textHeight);
            break;

        case Alignment::TopRight:
            textAnchor.set(textX, textY - textHeight);
            break;

        case Alignment::CenterLeft:
            textAnchor.set(textX - textWidth, textY - (textHeight / 2));
            break;

        case Alignment::CenterMiddle:
            textAnchor.set(textX - (textWidth / 2), textY - (textHeight / 2));
            break;

        case Alignment::CenterRight:
            textAnchor.set(textX, textY - (textHeight / 2));
            break;

        case Alignment::BottomLeft:
            textAnchor.set(textX - textWidth, textY);
            break;

        case Alignment::BottomMiddle:
            textAnchor.set(textX - (textWidth / 2), textY);
            break;

        case Alignment::BottomRight:
            textAnchor.set(textX, textY);
            break;

        default:
            log::warning(
                "Invalid text alignment " +
                toString(static_cast<int>(m_textAlignment)) +
                " for entity '" +
                getName() +
                "'"
                );
            return;
        }

        const auto source = RectangleF {
            0.0,
            0.0,
            textWidth,
            textHeight
        };

        const auto destination = RectangleF {
            textAnchor.getX() + entity_x,
            textAnchor.getY() + entity_y,
            textWidth,
            textHeight
        };

        canvas->renderTexture(m_textTexture.get(), source, destination);
    }
}

NomadId Entity::getId() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return toNomadId(object.getId(machine));
}

Scene* Entity::getScene() const {
    return m_scene;
}

EntityObject* Entity::getEntityObject() const {

    return m_entityObject.get();
}

void Entity::setName(const NomadString& name) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setName(machine, name);
}

NomadString Entity::getName() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getName(machine);
}

void Entity::setFunctionName(const NomadString& functionName) {
    m_functionName = functionName;
}

const NomadString& Entity::getFunctionName() const {
    return m_functionName;
}

void Entity::setX(const NomadFloat x) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setX(machine, x);
}

NomadFloat Entity::getX() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());

    return object.getX(machine);
}

void Entity::setY(NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setY(machine, y);
}

NomadFloat Entity::getY() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());

    return object.getY(machine);
}

void Entity::setZ(NomadFloat z) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setZ(machine, z);
}

NomadFloat Entity::getZ() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getZ(machine);
}

void Entity::setLocation(NomadFloat x, NomadFloat y) {
    setGeometryPosition(x, y);
    setPositionInvalidated(true);
}

void Entity::setLocation(const PointF& location) {
    setGeometryPosition(location.getX(), location.getY());
}

PointF Entity::getPosition() const {
    return {getX(), getY()};
}

void Entity::setGeometryPosition(const NomadFloat x, const NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    auto rectangle = object.getRectangle(machine);
    rectangle.setX(x);
    rectangle.setY(y);
    object.setRectangle(machine, rectangle);
}

bool Entity::getMovingToDestination() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getMovingToDestination(machine);
}

bool Entity::getPositionInvalidated() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getPositionInvalidated(machine);
}

void Entity::setPositionInvalidated(const bool invalidated) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setPositionInvalidated(machine, invalidated);
}

bool Entity::getVelocityInvalidated() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getVelocityInvalidated(machine);
}

void Entity::setVelocityInvalidated(const bool invalidated) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setVelocityInvalidated(machine, invalidated);
}

void Entity::setPreviousPosition(const PointF &position) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    auto previousPosition = object.getPreviousPosition(machine);
    previousPosition.setX(position.getX());
    previousPosition.setY(position.getY());
    object.setPreviousPosition(machine, previousPosition);
}

void Entity::setPreviousX(NomadFloat x) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    auto previousPosition = object.getPreviousPosition(machine);
    previousPosition.setX(x);
    object.setPreviousPosition(machine, previousPosition);
}

void Entity::setPreviousY(NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    auto previousPosition = object.getPreviousPosition(machine);
    previousPosition.setY(y);
    object.setPreviousPosition(machine, previousPosition);
}

PointF Entity::getPreviousPosition() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());
    const auto previousPosition = object.getPreviousPosition(machine);

    return {previousPosition.getX(), previousPosition.getY()};
}

NomadFloat Entity::getDeltaX() const {
    return getX() - getPreviousPosition().getX();
}

NomadFloat Entity::getDeltaY() const {
    return getY() - getPreviousPosition().getY();
}

NomadFloat Entity::getDistanceMoved() const {
    return getPosition().distanceTo(getPreviousPosition());
}

NomadBoolean Entity::hasMoved() const {
    return getPosition() != getPreviousPosition();
}

void Entity::setSize(const NomadFloat width, const NomadFloat height) {
    setWidth(width);
    setHeight(height);
}

void Entity::setWidth(const NomadFloat width) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setWidth(machine, width);
}

NomadFloat Entity::getWidth() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());

    return object.getWidth(machine);
}

void Entity::setHeight(const NomadFloat height) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setHeight(machine, height);
}

NomadFloat Entity::getHeight() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());

    return object.getHeight(machine);
}

PointF Entity::getSize() const {
    return {getWidth(), getHeight()};
}

void Entity::pause() {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokePause(machine);
}

void Entity::unpause() {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeUnpause(machine);
}

void Entity::setPause(bool pause) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setPaused(machine, pause);
}

bool Entity::isPaused() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getPaused(machine);
}

void Entity::hide() {
    setVisible(false);
}

void Entity::show() {
    setVisible(true);
}

void Entity::setVisible(bool visible) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setVisible(machine, visible);
}

bool Entity::isVisible() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getVisible(machine);
}

bool Entity::isHidden() const {
    return !isVisible();
}

void Entity::setOpacity(const NomadFloat opacity) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setOpacity(machine, opacity);
}

NomadFloat Entity::getOpacity() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getOpacity(machine);
}

void Entity::stopMoving() {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeStopMoving(machine);
}

void Entity::move(const PointF& velocity) {
    move(velocity.getX(), velocity.getY());
}

void Entity::move(const NomadFloat x, const NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeMove(machine, x, y);
}

void Entity::startMovingInDirection(const NomadFloat angle, const NomadFloat speed) {
    move(
        std::cos(angle) * speed,
        std::sin(angle) * speed
    );
}

void Entity::moveTo(
    const PointF& destination,
    const NomadFloat speed,
    ClosureRef onArriveAtDestination
) {
    moveTo(destination.getX(), destination.getY(), speed, std::move(onArriveAtDestination));
}

void Entity::moveTo(
    const NomadFloat x,
    const NomadFloat y,
    const NomadFloat speed,
    ClosureRef onArriveAtDestination
) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    const generated::game::Entity_OnArrival arrival(machine, std::move(onArriveAtDestination));
    object.invokeMoveToThen(machine, x, y, speed, arrival);
}

bool Entity::isMoving() const {
    return getVelocity().is_zero();
}

void Entity::setVelocity(NomadFloat x, NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeSetVelocity(machine, x, y);
}

void Entity::setVelocity(const PointF& velocity) {
    setVelocity(velocity.getX(), velocity.getY());
}

void Entity::setVelocity(Cardinal direction, NomadFloat speed) {
    switch (direction) {
    case Cardinal::North:
        setVelocity(0.0f, -speed);
        break;

    case Cardinal::East:
        setVelocity(speed, 0.0f);
        break;

    case Cardinal::South:
        setVelocity(0.0f, speed);
        break;

    case Cardinal::West:
        setVelocity(-speed, 0.0f);
        break;

    case Cardinal::Unknown:
        setVelocity(0.0f, 0.0f);
        break;
    }
    setVelocityInvalidated(true);
}

void Entity::setVelocityX(NomadFloat x) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeSetVelocityX(machine, x);
}

void Entity::setVelocityY(NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeSetVelocityY(machine, y);
}

PointF Entity::getVelocity() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());
    const auto velocity = object.getVelocity(machine);

    return {velocity.getX(), velocity.getY()};
}

void Entity::setDestination(NomadFloat x, NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    auto destination = object.getDestination(machine);
    destination.setX(x);
    destination.setY(y);
    object.setDestination(machine, destination);
}

void Entity::setDestination(const PointF& destination) {
    setDestination(destination.getX(), destination.getY());
}

PointF Entity::getDestination() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());
    const auto destination = object.getDestination(machine);

    return {destination.getX(), destination.getY()};
}

void Entity::setDestinationX(NomadFloat x) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    auto destination = object.getDestination(machine);
    destination.setX(x);
    object.setDestination(machine, destination);
}

NomadFloat Entity::get_destination_x() const {
    return getDestination().getX();
}

void Entity::set_destination_y(NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    auto destination = object.getDestination(machine);
    destination.setY(y);
    object.setDestination(machine, destination);
}

NomadFloat Entity::getDestinationY() const {
    return getDestination().getY();
}

void Entity::setSpeed(NomadFloat speed) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setSpeed(machine, speed);
}

NomadFloat Entity::getSpeed() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getSpeed(machine);
}

void Entity::setMask(const NomadInteger mask) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setMask(machine, mask);
}

NomadInteger Entity::getMask() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getMask(machine);
}

void Entity::setCollisionMask(const NomadInteger collisionMask) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setCollisionMask(machine, collisionMask);
}

[[nodiscard]] NomadInteger Entity::getCollisionMask() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getCollisionMask(machine);
}

void Entity::setSensorMask(const NomadInteger sensorMask) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setSensorMask(machine, sensorMask);
}

NomadInteger Entity::getSensorMask() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getSensorMask(machine);
}

void Entity::setNoBody() {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeSetNoBody(machine);
}

void Entity::setCircleBody(const BodyType bodyType, const NomadFloat radius) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeSetCircleBody(
        machine,
        static_cast<generated::game::body>(bodyType),
        radius
    );
}

void Entity::setRectangleBody(const BodyType bodyType, const NomadFloat width, const NomadFloat height) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeSetRectangleBody(
        machine,
        static_cast<generated::game::body>(bodyType),
        width,
        height
    );
}

void Entity::destroyBody() {
    if (m_physicsBody != nullptr) {
        m_physicsBody->destroy();
        m_physicsBody.reset();
    }
}

PhysicsBody* Entity::getPhysicsBody() const {
    return m_physicsBody.get();
}

BodyType Entity::getBodyType() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return static_cast<BodyType>(object.getBodyType(machine));
}

BodyShape Entity::getBodyShape() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return static_cast<BodyShape>(object.getBodyShape(machine));
}

NomadFloat Entity::getBodyWidth() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getBodyWidth(machine);
}

NomadFloat Entity::getBodyHeight() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getBodyHeight(machine);
}

NomadFloat Entity::getBodyRadius() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getBodyRadius(machine);
}

bool Entity::isTouching(const RectangleF& rectangle) const {
    const auto bodyShape = getBodyShape();
    if (bodyShape == BodyShape::Rectangle) {
        const auto bodyWidth = getBodyWidth();
        const auto bodyHeight = getBodyHeight();
        const auto entity_rectangle = RectangleF(
            getX() - bodyWidth / 2,
            getY() - bodyHeight / 2,
            bodyWidth,
            bodyHeight
            );

        return rectangleRectangleIntersect(entity_rectangle, rectangle);
    } else if (bodyShape == BodyShape::Circle) {
        const auto entity_circle = CircleF(
            getX(),
            getY(),
            getBodyRadius()
            );

        return circleRectangleIntersect(entity_circle, rectangle);
    }

    return false;
}

bool Entity::isTouching(const CircleF& circle) const {
    const auto bodyShape = getBodyShape();
    if (bodyShape == BodyShape::Rectangle) {
        const auto bodyWidth = getBodyWidth();
        const auto bodyHeight = getBodyHeight();
        const auto entity_rectangle = RectangleF(
            getX() - bodyWidth / 2,
            getY() - bodyHeight / 2,
            bodyWidth,
            bodyHeight
            );

        return circleRectangleIntersect(circle, entity_rectangle);
    } else if (bodyShape == BodyShape::Circle) {
        const auto entity_circle = CircleF(
            getX(),
            getY(),
            getBodyRadius()
            );

        return circleCircleIntersect(entity_circle, circle);
    }

    return false;
}

bool Entity::isTouching(const Entity* entity) const {
    const auto entity_body_shape = entity->getBodyShape();

    if (entity_body_shape == BodyShape::Rectangle) {
        const auto entity_rectangle = RectangleF(
            entity->getX() - entity->getBodyWidth() / 2,
            entity->getY() - entity->getBodyHeight() / 2,
            entity->getBodyWidth(),
            entity->getBodyHeight()
            );

        return isTouching(entity_rectangle);
    } else if (entity_body_shape == BodyShape::Circle) {
        const auto entity_circle = CircleF(
            entity->getX(),
            entity->getY(),
            entity->getBodyRadius()
            );

        return isTouching(entity_circle);
    }

    return false;
}

RectangleF& Entity::getBoundingBox(RectangleF &boundingBox) const {
    boundingBox = RectangleF{
        getX(),
        getY(),
        0.0f,
        0.0f
    };

    if (auto sprite = getSprite()) {
        boundingBox = sprite->getFrame().toRectangleF();
    }

    const auto bodyShape = getBodyShape();
    switch (bodyShape) {
    case BodyShape::None:
        // Ignore
        break;
    case BodyShape::Rectangle:
        boundingBox = boundingBox.unionRect({
            getX() - getBodyWidth() / 2,
            getY() - getBodyHeight() / 2,
            getBodyWidth(),
            getBodyHeight()
        });
        break;
    case BodyShape::Circle:
        boundingBox = boundingBox.unionRect({
            getX() - getBodyWidth() / 2,
            getY() - getBodyHeight() / 2,
            getBodyRadius(),
            getBodyRadius()
        });
        break;
    default:
        log::error("Invalid body shape: " + toString(static_cast<int>(bodyShape)));
    }

    return boundingBox;
}

void Entity::addSystemBeforeUpdate(NomadString systemId, ClosureRef closure) {
    // Is system already registered?
    auto i = std::ranges::find_if(m_systemsBeforeUpdate, [systemId](auto& s) { return s.systemId == systemId; });

    if (i != m_systemsBeforeUpdate.end()) {
        // Already registered, update registration
        i->closure = std::move(closure);
    } else {
        // Let's register it.
        m_systemsBeforeUpdate.emplace_back(systemId, std::move(closure));
    }
}

void Entity::addSystemAfterUpdate(NomadString systemId, ClosureRef closure) {
    // Is system already registered?
    auto i = std::ranges::find_if(m_systemsAfterUpdate, [systemId](auto& s) { return s.systemId == systemId; });

    if (i != m_systemsAfterUpdate.end()) {
        // Already registered, update registration
        i->closure = std::move(closure);
    } else {
        // Let's register it.
        m_systemsAfterUpdate.emplace_back(systemId, std::move(closure));
    }
}

void Entity::removeSystem(const NomadString& systemId) {
    std::erase_if(m_systemsBeforeUpdate, [systemId](auto& s) { return s.systemId == systemId; });
    std::erase_if(m_systemsAfterUpdate, [systemId](auto& s) { return s.systemId == systemId; });
}

void Entity::removeAllSystems() {
    m_systemsBeforeUpdate.clear();
    m_systemsAfterUpdate.clear();
}

void Entity::executeSystemsBeforeUpdate() {
    for (const auto& system : m_systemsBeforeUpdate) {
        const auto closure = system.closure;
        m_scene->getGame()->executeFunction(closure.get(), m_scene, this);
    }
}

void Entity::executeSystemsAfterUpdate() {
    for (const auto& system : m_systemsAfterUpdate) {
        const auto closure = system.closure;
        m_scene->getGame()->executeFunction(closure.get(), m_scene, this);
    }
}

void Entity::triggerBeginCollision(Entity* other, const NomadInteger mask) {
    const auto receiver = m_entityObject;
    auto* game = m_scene->getGame();
    auto& machine = game->getVirtualMachine();
    const auto counterparts = createCollisionEntities(*game->getRuntime(), other);
    game->getCurrentContext()->reset(m_scene, this);
    generated::game::Entity object(machine, receiver.get());
    object.invokeTriggerBeginCollision(machine, counterparts, mask);
    (void)receiver->getEntity();
}

void Entity::triggerEndCollision(Entity *other, const NomadInteger mask) {
    const auto receiver = m_entityObject;
    auto* game = m_scene->getGame();
    auto& machine = game->getVirtualMachine();
    const auto counterparts = createCollisionEntities(*game->getRuntime(), other);
    game->getCurrentContext()->reset(m_scene, this);
    generated::game::Entity object(machine, receiver.get());
    object.invokeTriggerEndCollision(machine, counterparts, mask);
    (void)receiver->getEntity();
}

void Entity::notifyBeginCollision(Entity* counterpart, ClosureRef callback) {
    const auto receiver = m_entityObject;
    auto* game = m_scene->getGame();
    auto& machine = game->getVirtualMachine();
    const auto counterparts = createCollisionEntities(*game->getRuntime(), counterpart);
    game->getCurrentContext()->reset(m_scene, this);
    generated::game::Entity object(machine, receiver.get());
    object.invokeNotifyBeginCollision(
        machine,
        counterparts,
        generated::game::Entity_OnBeginCollision(machine, std::move(callback))
    );
    (void)receiver->getEntity();
}

void Entity::notifyEndCollision(Entity* counterpart, ClosureRef callback) {
    const auto receiver = m_entityObject;
    auto* game = m_scene->getGame();
    auto& machine = game->getVirtualMachine();
    const auto counterparts = createCollisionEntities(*game->getRuntime(), counterpart);
    game->getCurrentContext()->reset(m_scene, this);
    generated::game::Entity object(machine, receiver.get());
    object.invokeNotifyEndCollision(
        machine,
        counterparts,
        generated::game::Entity_OnEndCollision(machine, std::move(callback))
    );
    (void)receiver->getEntity();
}

void Entity::enterCamera() {
    if (m_inCamera) {
        return;
    }

    const auto closure = m_oldEvents.getClosureForSystemEvent(SystemEvent::EnterCamera);

    if (closure != nullptr) {
        m_scene->getGame()->executeFunction(closure.get(), m_scene, this);
    }
}

void Entity::exitCamera() {
    if (!m_inCamera) {
        return;
    }

    const auto closure = m_oldEvents.getClosureForSystemEvent(SystemEvent::ExitCamera);

    if (closure != nullptr) {
        m_scene->getGame()->executeFunction(closure.get(), m_scene, this);
    }
}

void Entity::setOnEnterCamera(ClosureRef closure) {
    m_oldEvents.registerSystemEvent(SystemEvent::EnterCamera, std::move(closure));
}

ClosureRef Entity::getOnEnterCamera() const {
    return m_oldEvents.getClosureForSystemEvent(SystemEvent::EnterCamera);
}

void Entity::setOnExitCamera(ClosureRef closure) {
    m_oldEvents.registerSystemEvent(SystemEvent::ExitCamera, std::move(closure));
}

ClosureRef Entity::getOnExitCamera() const {
    return m_oldEvents.getClosureForSystemEvent(SystemEvent::ExitCamera);
}

bool Entity::isInCamera() const {
    return m_inCamera;
}

bool Entity::getBodyInvalidated() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getBodyInvalidated(machine);
}

void Entity::setBodyInvalidated(const bool invalidated) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setBodyInvalidated(machine, invalidated);
}

void Entity::invalidatePhysicsBody() {
    setBodyInvalidated(true);
}

void Entity::beforeSimulationUpdate(const PhysicsWorldRef& world) {
    if (getBodyInvalidated()) {
        destroyBody();

        if (getBodyShape() != BodyShape::None) {
            generateBody(world);

            // Re-initialize position and velocity
            setPositionInvalidated(true);
            setVelocityInvalidated(true);
        }

        setBodyInvalidated(false);
    }

    if (m_physicsBody != nullptr) {
        if (getPositionInvalidated()) {
            m_physicsBody->setTransform(getX(), getY(), 0.0f);
        }

        if (getVelocityInvalidated()) {
            const auto velocity = getVelocity();
            const auto paused = isPaused();
            m_physicsBody->setVelocity(
                paused ? 0.0f : velocity.getX(),
                paused ? 0.0f : velocity.getY()
            );
        }
    }

    setPositionInvalidated(false);
    setVelocityInvalidated(false);
}

void Entity::afterSimulationUpdate() {
    // Update entity position based on physics body.
    if (m_physicsBody != nullptr) {
        setGeometryPosition(m_physicsBody->getX(), m_physicsBody->getY());
    } else {
        // When no physics body, manually update velocity.
        const auto velocity = getVelocity();
        setGeometryPosition(getX() + velocity.getX(), getY() + velocity.getY());
    }
}

void Entity::setLayer(const NomadInteger layer) {
    m_layer = layer;
    invalidatePhysicsBody();
}

NomadInteger Entity::getLayer() const {
    return m_layer;
}

void Entity::setSpriteName(const NomadString& spriteName) {
    const auto sprite = m_scene->getGame()->getResources()->getSprites()->getSpriteByName(spriteName);

    if (sprite == nullptr) {
        log::warning("Sprite '" + spriteName + "' not found");
        return;
    }

    setSprite(sprite);
}

NomadString Entity::getSpriteName() const {
    if (!m_sprite) {
        return NOMAD_EMPTY_STRING;
    }

    return m_sprite->getName();
}

void Entity::setSprite(const Sprite* sprite) {
    // Disable animation.
    m_animation = nullptr;

    if (sprite == nullptr) {
        m_sprite.reset();

        return;
    }

    if (m_sprite && sprite->getDescriptor().getObject() == m_sprite->getDescriptor().getObject()) {
        return;
    }

    m_sprite.emplace(*sprite);
}

const Sprite* Entity::getSprite() const {
    return m_sprite ? &*m_sprite : nullptr;
}

void Entity::setAnimationFrame(std::optional<Sprite> frame) {
    m_sprite.reset();
    if (frame) {
        m_sprite.emplace(std::move(*frame));
    }
}

void Entity::setSpriteX(NomadFloat x) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setSpriteX(machine, x);
}

NomadFloat Entity::getSpriteX() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getSpriteX(machine);
}

void Entity::setSpriteY(NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setSpriteY(machine, y);
}

NomadFloat Entity::getSpriteY() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getSpriteY(machine);
}

void Entity::setSpriteAnchor(const PointF& anchor) {
    setSpriteAnchor(anchor.getX(), anchor.getY());
}

void Entity::setSpriteAnchor(NomadFloat x, NomadFloat y) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeSetSpriteAnchor(machine, x, y);
}

PointF Entity::getSpriteAnchor() const {
    return {getSpriteX(), getSpriteY()};
}

void Entity::setAnimation(const Animation* animation) {
    if (animation == m_animation) {
        return;
    }

    m_animation = animation;
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setAnimationCountdown(machine, 0);

    if (m_animation == nullptr) {
        setSprite(nullptr);
        return;
    }

    if (getAnimationReverse()) {
        setAnimationFrame(m_animation->getLastFrame());
    } else {
        setAnimationFrame(m_animation->getFrame(0));
    }
}

[[nodiscard]] const Animation* Entity::getAnimation() const {
    return m_animation;
}

void Entity::setAnimationName(const NomadString& animationName) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setAnimationName(machine, animationName);
}

NomadString Entity::getAnimationName() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getAnimationName(machine);
}

void Entity::setAnimationVariant(const NomadString& animationVariant) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setAnimationVariant(machine, animationVariant);
}

NomadString Entity::getAnimationVariant() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getAnimationVariant(machine);
}

void Entity::setAnimationDirection(const NomadString& animationDirection) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setAnimationDirection(machine, animationDirection);
}

NomadString Entity::getAnimationDirection() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getAnimationDirection(machine);
}

bool Entity::getAnimationDirty() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getAnimationDirty(machine);
}

void Entity::setAnimationDirty(const bool dirty) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setAnimationDirty(machine, dirty);
}

void Entity::setAnimationDuration(NomadInteger speed) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setAnimationDuration(machine, speed);
}

NomadInteger Entity::getAnimationDuration() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getAnimationDuration(machine);
}

void Entity::setAnimationRepeat(bool repeat) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setAnimationRepeat(machine, repeat);
}

bool Entity::getAnimationRepeat() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getAnimationRepeat(machine);
}

void Entity::setAnimationReverse(bool reverse) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.setAnimationReverse(machine, reverse);
}

bool Entity::getAnimationReverse() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());

    return object.getAnimationReverse(machine);
}

void Entity::setOnAnimationEnd(ClosureRef closure) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    const generated::game::Entity_OnAnimationEnd completion(machine, std::move(closure));
    object.setOnAnimationEnd(machine, completion);
}

void Entity::playAnimation(
    const NomadString& variant,
    const NomadInteger duration,
    const NomadBoolean repeat,
    const NomadBoolean reverse,
    ClosureRef onAnimationEnd
) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    const generated::game::Entity_OnAnimationEnd completion(machine, std::move(onAnimationEnd));
    object.invokePlayAnimationThen(
        machine,
        variant,
        duration,
        repeat,
        reverse,
        completion
    );
}

void Entity::setText(const NomadString& text) {
    if (text != m_textValue) {
        m_textValue = text;

        invalidateTextTexture();
    }
}

const NomadString& Entity::getText() {
    return m_textValue;
}

void Entity::setTextAlignment(Alignment alignment) {
    if (alignment == m_textAlignment) {
        return;
    }

    m_textAlignment = alignment;

    invalidateTextTexture();
}

Alignment Entity::getTextAlignment() const {
    return m_textAlignment;
}

void Entity::setTextPosition(NomadFloat x, NomadFloat y) {
    m_textPosition = { x, y };
}

void Entity::setTextPosition(const PointF &position) {
    m_textPosition = position;
}

const PointF & Entity::getTextPosition() const {
    return m_textPosition;
}

void Entity::setTextX(NomadFloat x) {
    m_textPosition.setX(x);
}

NomadFloat Entity::getTextX() const {
    return m_textPosition.getX();
}

void Entity::setTextY(NomadFloat y) {
    m_textPosition.setY(y);
}

NomadFloat Entity::getTextY() const {
    return m_textPosition.getY();
}

void Entity::setTextWidth(NomadFloat width) {
    if (width == m_textWidth) {
        return;
    }

    m_textWidth = width;

    invalidateTextTexture();
}

NomadFloat Entity::getTextWidth() const {
    return m_textWidth;
}

void Entity::setTextHeight(NomadFloat height) {
    if (height == m_textHeight) {
        return;
    }

    m_textHeight = height;

    invalidateTextTexture();
}

NomadFloat Entity::getTextHeight() const {
    return m_textHeight;
}

void Entity::setTextLineSpacing(NomadFloat lineSpacing) {
    if (lineSpacing == m_textLineSpacing) {
        return;
    }

    m_textLineSpacing = lineSpacing;

    invalidateTextTexture();
}

NomadFloat Entity::getTextLineSpacing() const {
    return m_textLineSpacing;
}

void Entity::setTextColor(const Color& color) {
    if (color == m_textColor) {
        return;
    }

    m_textColor = color;

    invalidateTextTexture();
}

Color Entity::getTextColor() const {
    return m_textColor;
}

void Entity::setFont(FontObject* font) {
    if (font == m_textFont.get()) {
        return;
    }

    m_textFont.reset(font);

    invalidateTextTexture();
}

FontObject* Entity::getFont() const {
    return m_textFont.get();
}

void Entity::setVariableValue(const VariableId variableId, const RuntimeValue& value) {
    m_variables.setVariableValue(variableId, value);
}

void Entity::getVariableValue(const VariableId variableId, RuntimeValue& value) const {
    if (const auto* variableValue = m_variables.getVariableValue(variableId)) {
        value = *variableValue;
    }
}

ClosureRef Entity::getOnUpdate() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());
    const auto callback = object.getOnUpdateCallback(machine).getClosure();
    if (callback != nullptr && callback->isEmpty()) {
        return {};
    }

    return callback;
}

void Entity::setOnUpdate(ClosureRef closure) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeOnUpdate(
        machine,
        generated::game::Entity_OnUpdate(machine, std::move(closure))
    );
}

void Entity::setOnBeginCollision(ClosureRef closure) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeOnBeginCollision(
        machine,
        generated::game::Entity_OnBeginCollision(machine, std::move(closure))
    );
}

ClosureRef Entity::getOnBeginCollision() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());
    const auto callback = object.getOnBeginCollisionCallback(machine).getClosure();

    return callback != nullptr && !callback->isEmpty() ? callback : ClosureRef{};
}

void Entity::setOnBeginCollisionWith(const NomadInteger mask, ClosureRef closure) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeOnBeginCollisionWith(
        machine,
        mask,
        generated::game::Entity_OnBeginCollision(machine, std::move(closure))
    );
}

ClosureRef Entity::getOnBeginCollisionWith(const NomadInteger mask) const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    const auto callback = object.invokeFindBeginCollisionHandler(machine, mask).getClosure();

    return callback != nullptr && !callback->isEmpty() ? callback : ClosureRef{};
}

void Entity::setOnEndCollision(ClosureRef closure) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeOnEndCollision(
        machine,
        generated::game::Entity_OnEndCollision(machine, std::move(closure))
    );
}

ClosureRef Entity::getOnEndCollision() const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    const generated::game::Entity object(machine, m_entityObject.get());
    const auto callback = object.getOnEndCollisionCallback(machine).getClosure();

    return callback != nullptr && !callback->isEmpty() ? callback : ClosureRef{};
}

void Entity::setOnEndCollisionWith(const NomadInteger mask, ClosureRef closure) {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    object.invokeOnEndCollisionWith(
        machine,
        mask,
        generated::game::Entity_OnEndCollision(machine, std::move(closure))
    );
}

ClosureRef Entity::getOnEndCollisionWith(const NomadInteger mask) const {
    auto& machine = m_scene->getGame()->getVirtualMachine();
    generated::game::Entity object(machine, m_entityObject.get());
    const auto callback = object.invokeFindEndCollisionHandler(machine, mask).getClosure();

    return callback != nullptr && !callback->isEmpty() ? callback : ClosureRef{};
}

void Entity::invalidateTextTexture() {
    m_textTexture.reset();
}

void Entity::generateTextTexture(Canvas* canvas) {
    invalidateTextTexture();

    if (m_textFont == nullptr) {
        log::warning("No font set for entity '" + getName() + "'");
    } else {
        const auto* font = m_textFont.get();

        m_textTexture = font->generateTexture(
            canvas,
            m_textValue,
            m_textColor,
            getHorizontalAlignment(m_textAlignment),
            static_cast<NomadInteger>(m_textWidth),
            static_cast<NomadInteger>(m_textHeight),
            m_textLineSpacing
            );
    }
}

void Entity::generateBody(const PhysicsWorldRef& world) {
    auto body = PhysicsBodyRef::adopt(new PhysicsBody(world, getBodyType()));
    const auto bodyShape = getBodyShape();
    const auto category = getMask();
    const auto collisionMask = getCollisionMask();
    const auto sensorMask = getSensorMask();
    for (const auto sensor : {false, true}) {
        const auto mask = sensor ? sensorMask : collisionMask;
        if (mask == 0) {
            continue;
        }

        if (bodyShape == BodyShape::Rectangle) {
            (void)body->addRectangle(
                {0.0f, 0.0f, getBodyWidth(), getBodyHeight()},
                category,
                mask,
                sensor
            );
        } else if (bodyShape == BodyShape::Circle) {
            (void)body->addCircle({0.0f, 0.0f}, getBodyRadius(), category, mask, sensor);
        } else {
            throw NomadException("Invalid entity body shape");
        }
    }

    m_physicsBody = std::move(body);
}

} // namespace nomad
