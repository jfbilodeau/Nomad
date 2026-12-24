// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Scene.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/SceneObject.hpp>

#include <nomad/game/resource/ResourceManager.hpp>

#include <nomad/script/Runtime.hpp>

#include <box2d/box2d.h>

#include <algorithm>

namespace nomad {

static inline bool shapeIdsEqual(const b2ShapeId& a, const b2ShapeId& b) {
    return B2_ID_EQUALS(a, b);
}

// Scene tick update
void Scene::update(Game* game) {
    const auto closure = getOnUpdateCallback();

    if (closure != nullptr) {
        const auto updateReceiver = m_sceneObject;
        RuntimeValue receiver;
        receiver.setObjectValue(updateReceiver.get());
        game->executeFunction(closure.get(), this, nullptr, {}, {receiver});
        (void)updateReceiver->getScene();
    }

    for (const auto& entity : m_entities) {
        if (!entity->isPaused()) {
            entity->update(this);
        }
    }

    // Store previous position of entities.
    for (const auto& entity : m_entities) {
        entity->setPreviousPosition(entity->getPosition());
    }

    // Update layers physics
    if (m_physicsEnabled) {
        updatePhysics();
    }

    // Update camera
    updateCamera();

    // Make sure entities are in the right layer
    updateEntityLayers();

    // Sort entities by 'z'
    for (auto& layer : m_layers) {
        std::ranges::sort(layer.entities, [](auto a, auto b) {
            return a->getZ() < b->getZ();
        });
    }

    // Clear 'pressed' and 'released' flags on action mapping
    for (auto& map : m_actionMapping) {
        map.pressed = false;
        map.released = false;
    }

    // Execute post-update event
    const auto postUpdateClosure = getOnPostUpdateCallback();

    if (postUpdateClosure != nullptr) {
        const auto updateReceiver = m_sceneObject;
        RuntimeValue receiver;
        receiver.setObjectValue(updateReceiver.get());
        game->executeFunction(postUpdateClosure.get(), this, nullptr, {}, {receiver});
        (void)updateReceiver->getScene();
    }

    // Increment frame number
    ++m_frameNumber;
}

void Scene::generateLayerPhysicsBodies(Scene::Layer& layer) const {
    const auto tileMapWidth = getTileMapWidth();
    const auto tileMapHeight = getTileMapHeight();
    const auto tileWidth = getTileWidth();
    const auto tileHeight = getTileHeight();
    // Destroy existing walls.
    for (const auto& wall : layer.bodies) {
        b2DestroyBody(wall);
    }

    layer.bodies.clear();

    // Auxiliary vector to track processed tiles
    auto processed = createTempVector<bool>(static_cast<size_t>(tileMapHeight * tileMapWidth), false);

    for (auto y = 0; y < tileMapHeight; ++y) {
        for (auto x = 0; x < tileMapWidth; ++x) {
            const auto currentMask = getTileMask(layer.tileMap[static_cast<std::size_t>(y * tileMapWidth + x)]);

            if (currentMask == 0 || processed[static_cast<std::size_t>(y * tileMapWidth + x)]) {
                continue; // Skip empty or already processed tiles
            }

            // Determine the bounds of the rectangle
            const int startX = x, startY = y;
            int endX = x, endY = y;

            // Expand horizontally
            while (
                endX + 1 < tileMapWidth &&
                getTileMask(
                    layer.tileMap[static_cast<std::size_t>(y * tileMapWidth + (endX + 1))]
                ) == currentMask &&
                !processed[static_cast<std::size_t>(y * tileMapWidth + (endX + 1))]
            ) {
                ++endX;
            }

            // Expand vertically
            bool canExpandVertically = true;
            while (canExpandVertically && endY + 1 < tileMapHeight) {
                for (int i = startX; i <= endX; ++i) {
                    if (
                        getTileMask(
                            layer.tileMap[static_cast<std::size_t>((endY + 1) * tileMapWidth + i)]
                        ) != currentMask ||
                        processed[static_cast<std::size_t>((endY + 1) * tileMapWidth + i)]
                    ) {
                        canExpandVertically = false;
                        break;
                    }
                }
                if (canExpandVertically) {
                    ++endY;
                }
            }

            // Mark tiles as processed
            for (int i = startY; i <= endY; ++i) {
                for (int j = startX; j <= endX; ++j) {
                    processed[static_cast<std::size_t>(i * tileMapWidth + j)] = true;
                }
            }

            // Create the physics body for the rectangle
            const auto x1 = startX * tileWidth;
            const auto x2 = (endX + 1) * tileWidth;
            const auto y1 = startY * tileHeight;
            const auto y2 = (endY + 1) * tileHeight;

            auto bodyDef = b2DefaultBodyDef();
            bodyDef.type = b2_staticBody;
            bodyDef.position = b2Vec2{
                static_cast<float>(x1 + x2) / 2.0f,
                static_cast<float>(y1 + y2) / 2.0f
            };

            auto bodyId = b2CreateBody(layer.physicsWorld->getWorldId(), &bodyDef);

            b2Polygon rectangle = b2MakeBox(
                static_cast<float>(x2 - x1) / 2.0f,
                static_cast<float>(y2 - y1) / 2.0f
            );

            b2ShapeDef shapeDef = b2DefaultShapeDef();
            shapeDef.enableSensorEvents = true;
            shapeDef.filter = b2Filter {
                static_cast<unsigned long long>(currentMask),
                std::numeric_limits<uint64_t>::max(),
                0,
            };
            b2CreatePolygonShape(bodyId, &shapeDef, &rectangle);

            layer.bodies.push_back(bodyId);
        }
    }
}

Entity* Scene::getEntityByPhysicsBodyId(const b2BodyId bodyId) const {
    for (const auto& entity : m_entities) {
        const auto* body = entity->getPhysicsBody();
        if (body != nullptr && body->getValid() && B2_ID_EQUALS(body->getBodyId(), bodyId)) {
            return entity.get();
        }
    }

    return nullptr;
}

void Scene::updatePhysics() {
    auto timeStep = 1.0f / static_cast<float>(m_game->getFps());

    for (auto& layer : m_layers) {
        // Check for invalidated walls.
        if (layer.bodiesInvalidated) {
            layer.bodiesInvalidated = false;

            generateLayerPhysicsBodies(layer);
        }

        for (auto entity : layer.entities) {
            entity->beforeSimulationUpdate(layer.physicsWorld);
        }

        layer.physicsWorld->step(timeStep);

        const auto collisions = layer.physicsWorld->getCollisions();
        for (const auto& collision : collisions) {
            const auto firstShape = collision.firstShape;
            const auto secondShape = collision.secondShape;
            switch (collision.kind) {
            case PhysicsCollisionKind::SensorBegin: {
                if (!b2Shape_IsValid(firstShape) || !b2Shape_IsValid(secondShape)) {
                    break;
                }

                auto* entitySensor = getEntityByPhysicsBodyId(b2Shape_GetBody(firstShape));
                auto* entityVisitor = getEntityByPhysicsBodyId(b2Shape_GetBody(secondShape));
                if (entitySensor == nullptr) {
                    break;
                }

                const auto visitorMask = entityVisitor != nullptr ?
                    entityVisitor->getMask() :
                    static_cast<NomadInteger>(b2Shape_GetFilter(secondShape).categoryBits);
                layer.activeSensorCollisions.push_back({
                    firstShape, secondShape, entitySensor, entityVisitor, visitorMask
                });
                entitySensor->triggerBeginCollision(entityVisitor, visitorMask);
                break;
            }

            case PhysicsCollisionKind::SensorEnd: {
                Entity* entitySensor = nullptr;
                Entity* entityVisitor = nullptr;
                auto visitorMask = NomadInteger{0};
                const auto found = std::ranges::find_if(
                    layer.activeSensorCollisions,
                    [&](const SensorCollisionPair& pair) {
                        return shapeIdsEqual(pair.sensorShapeId, firstShape) &&
                            shapeIdsEqual(pair.visitorShapeId, secondShape);
                    }
                );
                if (found != layer.activeSensorCollisions.end()) {
                    entitySensor = found->sensorEntity;
                    entityVisitor = found->visitorEntity;
                    visitorMask = found->visitorMask;
                    layer.activeSensorCollisions.erase(found);
                } else if (b2Shape_IsValid(firstShape) && b2Shape_IsValid(secondShape)) {
                    entitySensor = getEntityByPhysicsBodyId(b2Shape_GetBody(firstShape));
                    entityVisitor = getEntityByPhysicsBodyId(b2Shape_GetBody(secondShape));
                    visitorMask = entityVisitor != nullptr ?
                        entityVisitor->getMask() :
                        static_cast<NomadInteger>(b2Shape_GetFilter(secondShape).categoryBits);
                }

                if (entitySensor != nullptr) {
                    entitySensor->triggerEndCollision(entityVisitor, visitorMask);
                }

                break;
            }

            case PhysicsCollisionKind::ContactBegin: {
                if (!b2Shape_IsValid(firstShape) || !b2Shape_IsValid(secondShape)) {
                    break;
                }

                const auto bodyIdA = b2Shape_GetBody(firstShape);
                const auto bodyIdB = b2Shape_GetBody(secondShape);
                auto* entityA = getEntityByPhysicsBodyId(bodyIdA);
                auto* entityB = getEntityByPhysicsBodyId(bodyIdB);
                const auto closureA = entityA != nullptr ? entityA->getOnBeginCollision() : ClosureRef{};
                const auto closureB = entityB != nullptr ? entityB->getOnBeginCollision() : ClosureRef{};
                if (closureA != nullptr && entityB != nullptr) {
                    m_game->executeFunction(closureA.get(), this, entityA, {entityB});
                }

                entityA = getEntityByPhysicsBodyId(bodyIdA);
                entityB = getEntityByPhysicsBodyId(bodyIdB);
                if (closureB != nullptr && entityA != nullptr && entityB != nullptr) {
                    m_game->executeFunction(closureB.get(), this, entityB, {entityA});
                }

                break;
            }

            case PhysicsCollisionKind::ContactEnd: {
                if (!b2Shape_IsValid(firstShape) || !b2Shape_IsValid(secondShape)) {
                    break;
                }

                const auto bodyIdA = b2Shape_GetBody(firstShape);
                const auto bodyIdB = b2Shape_GetBody(secondShape);
                auto* entityA = getEntityByPhysicsBodyId(bodyIdA);
                auto* entityB = getEntityByPhysicsBodyId(bodyIdB);
                const auto closureA = entityA != nullptr ? entityA->getOnEndCollision() : ClosureRef{};
                const auto closureB = entityB != nullptr ? entityB->getOnEndCollision() : ClosureRef{};
                if (closureA != nullptr) {
                    if (entityB != nullptr) {
                        m_game->executeFunction(closureA.get(), this, entityA, {entityB});
                    } else {
                        m_game->executeFunction(closureA.get(), this, entityA);
                    }
                }

                entityA = getEntityByPhysicsBodyId(bodyIdA);
                entityB = getEntityByPhysicsBodyId(bodyIdB);
                if (closureB != nullptr && entityB != nullptr) {
                    if (entityA != nullptr) {
                        m_game->executeFunction(closureB.get(), this, entityB, {entityA});
                    } else {
                        m_game->executeFunction(closureB.get(), this, entityB);
                    }
                }

                break;
            }
            }
        }

        for (auto entity : layer.entities) {
            entity->afterSimulationUpdate();
        }
    }
}

void Scene::updateEntityLayers() {
    for (NomadIndex layerIndex = 0; layerIndex < m_layers.size(); ++layerIndex) {
        const auto layer = &m_layers[layerIndex];

        // If entity is not in the right layer, move it to its layer.
        NomadIndex entityIndex = 0;

        while (entityIndex < layer->entities.size()) {
            auto entity = layer->entities[entityIndex];
            auto entityLayer = entity->getLayer();
            if (entityLayer != static_cast<NomadInteger>(layerIndex)) {
                if (entityLayer < 0 || entityLayer >= static_cast<NomadInteger>(m_layers.size())) {
                    log::warning("Entity '" + entity->getName() + "'[" + toString(entity->getId()) + "] has an invalid layer : " + std::to_string(entityLayer) + ".Moving to layer 0");

                    entityLayer = 0;

                    entity->setLayer(entityLayer);

                    if (layerIndex == 0) {
                        // Already in the right layer
                        continue;
                    }
                }

                m_layers[static_cast<std::size_t>(entityLayer)].entities.push_back(entity);
                layer->entities.erase(layer->entities.begin() + entityIndex);
                // The earlier physics pass still used the source layer's world.
                entity->invalidatePhysicsBody();
            }
            else {
                // Entity is in the right layer, move to next entity.
                ++entityIndex;
            }
        }
    }
}

void Scene::updateCamera() {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::Scene object(machine, m_sceneObject.get());
    const auto cameraFollowEntityId = toNomadId(object.getCameraFollowEntityId(machine));
    if (cameraFollowEntityId != NOMAD_INVALID_ID) {
        const auto entity = getEntityById(cameraFollowEntityId);

        if (entity) {
            setCameraPosition(entity->getPosition());
        } else {
            cameraStopFollowEntity();
        }
    }

    // Update which entities are in the camera view
    const auto resolution = m_game->getResolution().toPointF();
    const auto cameraPosition = getCameraPosition();

    const auto cameraRectangle = RectangleF{
        cameraPosition.getX() - resolution.getX() / 2,
        cameraPosition.getY() - resolution.getY() / 2,
        resolution.getX(),
        resolution.getY()
    };

    for (const auto& entity : m_entities) {
        RectangleF boundingBox;

        entity->getBoundingBox(boundingBox);

        if (cameraRectangle.intersects(boundingBox)) {
            entity->enterCamera();
        } else {
            entity->exitCamera();
        }
    }
}

} // nomad
