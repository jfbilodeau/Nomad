// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Scene.hpp>

#include <nomad/geometry/Rectangle.hpp>
#include <nomad/geometry/CircleF.hpp>

#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/SceneObject.hpp>

#include <nomad/script/Runtime.hpp>

#include <algorithm>
#include <utility>

namespace nomad {

Scene::Scene(Game* game, const NomadId sceneId):
    m_game(game),
    m_sceneObject(SceneObjectRef::adopt(new SceneObject(*this, sceneId))),
    m_variables(game->getSceneVariables())
{
    initializePhysicsLayers();
}

void Scene::initializePhysicsLayers() {
    // Create Box2D worlds
    for (NomadInteger layerNumber = 0; layerNumber < SCENE_LAYER_COUNT; ++layerNumber) {
        auto& layerDefinition = m_layers[static_cast<size_t>(layerNumber)];

        layerDefinition.number = layerNumber;

        layerDefinition.physicsWorld = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    }
}

Scene::~Scene() {
    m_sceneObject->detachScene();
    if (m_game != nullptr && m_game->getCurrentContext()->getScene() == this) {
        m_game->getCurrentContext()->reset(nullptr, nullptr);
    }

    while (!m_entities.empty()) {
        removeEntity(m_entities.back().get());
    }

    for (const auto& layer : m_layers) {
        layer.physicsWorld->destroy();
    }
}

Game* Scene::getGame() const {
    return m_game;
}

SceneObject* Scene::getSceneObject() const {

    return m_sceneObject.get();
}

NomadId Scene::getId() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return toNomadId(object.getId(machine));
}

void Scene::setName(const NomadString& name) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.setName(machine, name);
}

NomadString Scene::getName() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return object.getName(machine);
}

void Scene::setZ(const NomadInteger z) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.setZ(machine, z);
}

NomadInteger Scene::getZ() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return object.getZ(machine);
}

void Scene::setFrameNumber(NomadInteger frameNumber) {
    m_frameNumber = frameNumber;
}

NomadInteger Scene::getFrameNumber() const {
    return m_frameNumber;
}

void Scene::processInputEvent(const InputEvent& event) {
    NomadString action_name;

    if (m_actionManager.getActionNameForInput(event.code, action_name)) {
        for (auto& map: m_actionMapping) {
            if (
                map.name == action_name &&
                map.action == event.action
            ) {
                map.pressed = event.action == InputAction::Pressed;
                map.released = event.action == InputAction::Released;
                map.held = map.pressed;

                const auto entity = getEntityById(map.entityId);

                const auto closure = map.closure;
                m_game->executeFunction(closure.get(), this, entity);
            }
        }
    }
}

void Scene::setVariableValue(VariableId variableId, const RuntimeValue& value) {
    m_variables.setVariableValue(variableId, value);
}

void Scene::getVariableValue(VariableId variableId, RuntimeValue& value) const {
    if (const auto* variableValue = m_variables.getVariableValue(variableId)) {
        value = *variableValue;
    }
}

void Scene::addEntity(std::unique_ptr<Entity> entity) {
    auto entityPtr = entity.get();
    m_entities.push_back(std::move(entity));

    auto entityLayer = entityPtr->getLayer();

    if (entityLayer < 0 || entityLayer >= static_cast<NomadInteger>(m_layers.size())) {
        log::warning("Entity '" + entityPtr->getName() + "' has an invalid layer id: " + std::to_string(entityLayer) + ". Defaulting to layer 0");

        entityLayer = 0;
    }

    entityPtr->setLayer(entityLayer);

    m_layers[static_cast<size_t>(entityLayer)].entities.push_back(entityPtr);
}

void Scene::removeEntity(Entity* entity) {
    // Remove all events associated with this entity
    auto entityId = entity->getId();
    unregisterEntityFromAllEvents(entityId);

    const auto [first, last] = std::ranges::remove_if(m_actionMapping,
    [entityId](const ActionMapping& mapping) {
           return mapping.entityId == entityId;
        }
    );

    // Remove physics
    entity->destroyBody();

    // Remove entity from collision tracking to prevent dangling pointers
    removeEntityFromCollisionTracking(entity);

    // Remove from layer.
    const auto entityLayer = entity->getLayer();
    if (entityLayer >= 0 && entityLayer < static_cast<NomadInteger>(m_layers.size())) {
        auto& layerEntities = m_layers[static_cast<size_t>(entityLayer)].entities;
        std::erase(layerEntities, entity);
    }


    m_actionMapping.erase(first, last);

    const auto ownedEntity = std::ranges::find_if(
        m_entities,
        [entity](const std::unique_ptr<Entity>& candidate) {
            return candidate.get() == entity;
        }
    );

    if (ownedEntity != m_entities.end()) {
        m_entities.erase(ownedEntity);
    }
}

Entity* Scene::getEntityById(const NomadId id) const {
    for (const auto& entity : m_entities) {
        if (entity->getId() == id) {
            return entity.get();
        }
    }

    return nullptr;
}

NomadId Scene::generateEntityId() {
    if (m_entities.size() >= NOMAD_ID_MAX - NOMAD_ID_MIN) {
        // We're already at the max number of entities.
        return NOMAD_INVALID_ID;
    }

    const auto startId = ++m_entityIdCounter;

    while (true) {
        const auto entity = getEntityById(m_entityIdCounter);

        if (entity == nullptr) {
            return m_entityIdCounter;
        }

        m_entityIdCounter++;

        if (m_entityIdCounter == NOMAD_ID_MAX) {
            m_entityIdCounter = NOMAD_ID_MIN;
        }

        if (m_entityIdCounter == startId) {
            return NOMAD_INVALID_ID;
        }
    }
}

Entity* Scene::getEntityByName(const NomadString& name) const {
    for (const auto& entity : m_entities) {
        if (entity->getName() == name) {
            return entity.get();
        }
    }

    return nullptr;
}

void Scene::getEntitiesByName(const NomadString& name, EntityList& entities) const {
    for (const auto& entity : m_entities) {
        if (entity->getName() == name) {
            entities.push_back(entity.get());
        }
    }
}

void Scene::pauseOtherEntities(Entity* entity) {
    for (const auto& other_entity : m_entities) {
        if (other_entity.get() != entity) {
            other_entity->pause();
        }
    }
}

void Scene::pauseOtherEntities(const std::vector<Entity*>& entities) {
    for (const auto& other_entity : m_entities) {
        if (std::find(entities.begin(), entities.end(), other_entity.get()) == entities.end()) {
            other_entity->pause();
        }
    }
}

void Scene::pauseAllEntities() {
    for (const auto& entity : m_entities) {
        entity->pause();
    }
}

void Scene::unpauseAllEntities() {
    for (const auto& entity : m_entities) {
        entity->unpause();
    }
}

void Scene::unpauseAllVisibleEntities() {
    for (const auto& entity : m_entities) {
        if (entity->isVisible()) {
            entity->unpause();
        }
    }
}

void Scene::loadActionMapping(const NomadString& mappingName) {
    m_actionManager.loadMapping(m_game, mappingName);
}

void Scene::saveActionMapping(const NomadString& mappingName) {
    m_actionManager.saveMapping(m_game, mappingName);
}

void Scene::resetActionMapping(const NomadString& mappingName) {
    m_actionManager.resetMappingToDefaults(m_game, mappingName);
}

void Scene::addActionPressed(const NomadString& actionName, ClosureRef closure, NomadId entityId) {
    auto mapping = getActionMapping(actionName, InputAction::Pressed, entityId);

    if (mapping) {
        // Update mapping:
        mapping->closure = std::move(closure);
    } else {
        m_actionMapping.emplace_back(
            ActionMapping{
                actionName,
                InputAction::Pressed,
                std::move(closure),
                entityId
            }
        );
    }
}

void Scene::addActionReleased(const NomadString& actionName, ClosureRef closure, NomadId entityId) {
    auto mapping = getActionMapping(actionName, InputAction::Released, entityId);

    if (mapping) {
        // Update mapping:
        mapping->closure = std::move(closure);
    } else {
        m_actionMapping.emplace_back(
            ActionMapping{
                actionName,
                InputAction::Released,
                std::move(closure),
                entityId
            }
        );
    }
}

void Scene::removeActionPressed(const NomadString& actionName, NomadId entityId) {
    const auto i = std::find_if(m_actionMapping.begin(), m_actionMapping.end(), [actionName, entityId](const ActionMapping& mapping) {
        return mapping.name == actionName && mapping.action == InputAction::Pressed && mapping.entityId == entityId;
    });

    m_actionMapping.erase(i);
}

void Scene::removeActionReleased(const NomadString& actionName, NomadId entityId) {
    const auto i = std::find_if(m_actionMapping.begin(), m_actionMapping.end(), [actionName, entityId](const ActionMapping& mapping) {
        return mapping.name == actionName && mapping.action == InputAction::Pressed && mapping.entityId == entityId;
    });

    m_actionMapping.erase(i);
}

Scene::ActionMapping* Scene::getActionMapping(const NomadString& name, InputAction type, NomadId entityId) {
    for (auto& mapping : m_actionMapping) {
        if (mapping.name == name && mapping.action == type && mapping.entityId == entityId) {
            return &mapping;
        }
    }

    return nullptr;
}

bool Scene::addAnimatedTile(const NomadString& tileName, const NomadInteger count, const NomadInteger speed) {
    const auto tile = std::ranges::find_if(m_tiles, [&tileName](const TileDefinition& definition) {
        return definition.name == tileName;
    });

    if (tileName.empty() || tile == m_tiles.end()) {
        return false;
    }

    const auto startId = static_cast<NomadInteger>(std::distance(m_tiles.begin(), tile));
    if (
        startId <= 0 ||
        count <= 0 ||
        speed <= 0 ||
        startId >= m_tileCount ||
        count > m_tileCount - startId
    ) {
        return false;
    }

    m_animatedTiles.push_back({
        static_cast<NomadIndex>(startId),
        static_cast<NomadIndex>(count),
        speed,
        m_frameNumber
    });

    return true;
}

NomadIndex AnimatedTileDefinition::resolveTileId(const NomadIndex tileId, const NomadInteger frameNumber) const {
    if (tileId != startId || frameNumber < startFrame) {
        return tileId;
    }

    const auto elapsedFrames = frameNumber - startFrame;
    const auto frameOffset = static_cast<NomadIndex>(elapsedFrames / speed) % count;
    return startId + frameOffset;
}

void Scene::initTileSet(
    const Texture* texture,
    const NomadInteger tileWidth,
    const NomadInteger tileHeight,
    const NomadInteger firstTileIndex,
    const std::vector<NomadInteger>& masks
) {
    if (texture == nullptr || tileWidth <= 0 || tileHeight <= 0) {
        log::error("Cannot initialize tileset with invalid texture or tile size");
        return;
    }

    m_tileTexture = texture;
    const auto horizontalTileCount = texture->getWidth() / tileWidth;
    const auto verticalTileCount = texture->getHeight() / tileHeight;
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.setTileWidth(machine, tileWidth);
    object.setTileHeight(machine, tileHeight);
    m_tileCount = horizontalTileCount * verticalTileCount + firstTileIndex;
    m_tiles.resize(static_cast<size_t>(m_tileCount));

    // Reset tile masks
    std::ranges::fill(m_tiles, TileDefinition{});

    for (size_t i = 0; i < masks.size() && i < m_tiles.size(); ++i) {
        m_tiles[i].mask = masks[i];
    }

    // Init source coordinates for each tile
    for (NomadInteger y = 0; y < verticalTileCount; ++y) {
        for (NomadInteger x = 0; x < horizontalTileCount; ++x) {
            const auto tileIndex = y * horizontalTileCount + x + firstTileIndex;
            if (tileIndex >= static_cast<NomadInteger>(m_tiles.size())) {
                log::error("Calculated tile index is outside the tileset");
                return;
            }

            m_tiles[static_cast<NomadIndex>(tileIndex)].source = Rectangle(
                x * tileWidth,
                y * tileHeight,
                tileWidth,
                tileHeight
            );
        }
    }
}

void Scene::setTileMask(NomadIndex tileIndex, NomadInteger tileMask) {
    if (tileIndex >= m_tiles.size()) {
        return;
    }

    m_tiles[tileIndex].mask = tileMask;
}

NomadInteger Scene::getTileMask(NomadIndex tileIndex) const {
    if (tileIndex >= m_tiles.size()) {
        return 0;
    }

    return m_tiles[tileIndex].mask;
}

void Scene::setTileMapSize(NomadInteger width, NomadInteger height) {
    const auto previousWidth = getTileMapWidth();
    const auto previousHeight = getTileMapHeight();
    for (auto& layer : m_layers) {
        std::vector<NomadIndex> newTileLayer(static_cast<size_t>(width * height));
        std::vector<NomadIndex> newWallTileLayer(static_cast<size_t>(width * height));

        for (NomadInteger y = 0; y < height; ++y) {
            for (NomadInteger x = 0; x < width; ++x) {
                if (x < previousWidth && y < previousHeight) {
                    newTileLayer[static_cast<size_t>(y * width + x)] =
                        layer.tileMap[static_cast<size_t>(y * previousWidth + x)];
                } else {
                    newTileLayer[static_cast<size_t>(y * width + x)] = 0;
                }
            }
        }

        layer.tileMap = std::move(newTileLayer);
    }

    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.setTileMapWidth(machine, width);
    object.setTileMapHeight(machine, height);
}

NomadInteger Scene::getTileWidth() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return object.getTileWidth(machine);
}

NomadInteger Scene::getTileHeight() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return object.getTileHeight(machine);
}

NomadInteger Scene::getTileMapWidth() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return object.getTileMapWidth(machine);
}

NomadInteger Scene::getTileMapHeight() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return object.getTileMapHeight(machine);
}

void Scene::setTileId(const NomadInteger layer, const NomadInteger x, const NomadInteger y, const NomadIndex tileId) {
    const auto layerIndex = static_cast<size_t>(layer);

    if (layerIndex >= m_layers.size()) {
        return;
    }

    auto& tile_layer = m_layers[layerIndex];
    const auto tileMapWidth = getTileMapWidth();
    const auto tileMapHeight = getTileMapHeight();

    if (x < 0 || x >= tileMapWidth || y < 0 || y >= tileMapHeight) {
        return;
    }

    tile_layer.tileMap[static_cast<size_t>(y * tileMapWidth + x)] = tileId;
}

NomadIndex Scene::getTileId(const NomadInteger layer, const NomadInteger x, const NomadInteger y) const {
    const auto layerIndex = static_cast<size_t>(layer);
    if (layerIndex >= m_layers.size()) {
        return 0;
    }

    const auto tileMapWidth = getTileMapWidth();
    const auto tileMapHeight = getTileMapHeight();
    if (x < 0 || x >= tileMapWidth || y < 0 || y >= tileMapHeight) {
        return 0;
    }

    return m_layers[layerIndex].tileMap[static_cast<size_t>(y * tileMapWidth + x)];
}

NomadInteger Scene::getTileMask(const NomadInteger layerId, const NomadInteger x, const NomadInteger y) const {
    const auto layer = static_cast<std::size_t>(layerId);

    if (layer >= m_layers.size()) {
        return 0;
    }

    const auto tileId = getTileId(layerId, x, y);

    if (tileId >= m_tiles.size()) {
        return 0;
    }

    return m_tiles[tileId].mask;
}

void Scene::processGroundTilesAt(const NomadInteger layer, const Rectangle& rectangle, const TileCallback& callback) const {
    const auto layerIndex = static_cast<std::size_t>(layer);

    if (layerIndex >= m_layers.size()) {
        return;
    }

    auto& tileLayer = m_layers[layerIndex];
    const auto tileWidth = getTileWidth();
    const auto tileHeight = getTileHeight();
    const auto tileMapWidth = getTileMapWidth();
    const auto tileMapHeight = getTileMapHeight();

    const auto tileLeft = std::max(rectangle.getLeft() / tileWidth, static_cast<NomadInteger>(0));
    const auto tileRight = std::min(rectangle.getRight() / tileWidth, tileMapWidth - 1);
    const auto tileTop = std::max(rectangle.getTop() / tileHeight, static_cast<NomadInteger>(0));
    const auto tileBottom = std::min(rectangle.getBottom() / tileHeight, tileMapHeight - 1);

    for (NomadInteger y = tileTop; y <= tileBottom; ++y) {
        for (NomadInteger x = tileLeft; x <= tileRight; ++x) {
            const auto tileId = tileLayer.tileMap[static_cast<size_t>(y * tileMapWidth + x)];
            const auto tileMask = m_tiles[tileId].mask;

            TileInformation information {
                x,
                y,
                tileId,
                tileMask
            };

            callback(information);
        }
    }
}

void Scene::setCameraPosition(const PointF& position) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.setCameraXValue(machine, position.getX());
    object.setCameraYValue(machine, position.getY());
}

void Scene::setCameraPosition(const NomadFloat x, const NomadFloat y) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.invokeSetCameraPosition(machine, x, y);
}

void Scene::setCameraX(const NomadFloat x) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.setCameraX(machine, x);
}

void Scene::setCameraY(const NomadFloat y) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.setCameraY(machine, y);
}

void Scene::cameraStartFollowEntity(const NomadId entityId) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.invokeCameraFollow(machine, entityId);
}

void Scene::cameraStopFollowEntity() {
    cameraStartFollowEntity(NOMAD_INVALID_ID);
}

PointF Scene::getCameraPosition() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return {object.getCameraX(machine), object.getCameraY(machine)};
}

NomadFloat Scene::getCameraX() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return object.getCameraX(machine);
}

NomadFloat Scene::getCameraY() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());

    return object.getCameraY(machine);
}

NomadInteger Scene::getMaskAtLocation(const NomadInteger layer, const PointF &location, const Entity * /*exclude*/) const {
    const auto layerIndex = static_cast<std::size_t>(layer);
    const auto& l = m_layers[layerIndex];

    const auto x = location.getX();
    const auto y = location.getY();
    const auto tileWidth = getTileWidth();
    const auto tileHeight = getTileHeight();
    const auto tileMapWidth = getTileMapWidth();
    const auto tileMapHeight = getTileMapHeight();

    const auto tileX = static_cast<NomadInteger>(x) / tileWidth;
    const auto tileY = static_cast<NomadInteger>(y) / tileHeight;

    NomadInteger mask = 0;

    if (tileX >= 0 && tileX < tileMapWidth && tileY >= 0 && tileY < tileMapHeight) {
        const auto tileId = l.tileMap[static_cast<size_t>(tileY * tileMapWidth + tileX)];

        if (tileId < m_tiles.size()) {
            mask |= m_tiles[tileId].mask;
        }
    }

    // TODO: Add entities mask at location

    return mask;
}

NomadInteger Scene::getMaskAtEntity(const Entity* entity) const {
    if (entity == nullptr) {
        return 0;
    }

    const auto layer = entity->getLayer();

    const auto bodyShape = entity->getBodyShape();

    if (bodyShape == BodyShape::Rectangle) {
        const auto width = entity->getBodyWidth();
        const auto height = entity->getBodyHeight();
        const auto x = entity->getX() - width / 2;
        const auto y = entity->getY() - height / 2;

        const RectangleF rectangle(x, y, width, height);

        return getMaskInRectangle(layer, rectangle, entity);
    } else if (bodyShape == BodyShape::Circle) {
        const auto x = entity->getX();
        const auto y = entity->getY();
        const auto radius = entity->getBodyRadius();

        const CircleF circle(x, y, radius);

        return getMaskInCircle(layer, circle, entity);
    } else if (bodyShape == BodyShape::None) {
        // No body shape, so no mask
        return 0;
    } else {
        log::warning("Unexpected body shape: " + std::to_string(static_cast<int>(bodyShape)));
        return 0;
    }
}

NomadInteger Scene::getMaskAtEntity(const Entity* entity, const PointF& location) const {
    // Offset location to sprite.
    const auto x = location.getX() + entity->getX();
    const auto y = location.getY() + entity->getY();

    return getMaskAtLocation(entity->getLayer(), { x, y }, entity);
}

NomadInteger Scene::getMaskFromEntitiesAt(NomadInteger /*layer*/, const RectangleF& /*rectangle*/, const Entity* /*exclude*/) const {
   // if (layer >= m_layers.size()) {
   //     return 0;
   // }
   //
   // NomadInteger mask = 0;
   //
   // for (auto entity : m_layers[layer].entities) {
   //     if (entity == exclude) {
   //         continue;
   //     }
   //
   //     if (entity->is_touching(rectangle)) {
   //         mask |= entity->get_mask();
   //     }
   // }
   //
   // return mask;
    return 0;
}

NomadInteger Scene::getMaskFromEntitiesAt(NomadInteger /*layer*/, const CircleF& /*circle*/, const Entity* /*exclude*/) const {
//    if (layer >= m_layers.size()) {
//        return 0;
//    }
//
//    NomadInteger mask = 0;
//
//    for (auto entity : m_layers[layer].entities) {
//        if (entity == exclude) {
//            continue;
//        }
//
//        if (entity->is_touching(circle)) {
//            mask |= entity->get_mask();
//        }
//    }
//
//    return mask;
    return 0;
}

NomadInteger Scene::getMaskInRectangle(NomadInteger layer, const RectangleF& rectangle, const Entity* exclude) const {
    if (layer >= static_cast<NomadInteger>(m_layers.size())) {
        return 0;
    }

    NomadInteger mask = 0;

    mask |= getMaskFromEntitiesAt(layer, rectangle, exclude);

    Rectangle tile_area {
        static_cast<NomadInteger>(rectangle.getLeft()),
        static_cast<NomadInteger>(rectangle.getTop()),
        static_cast<NomadInteger>(rectangle.getRight()),
        static_cast<NomadInteger>(rectangle.getBottom())
    };

    processGroundTilesAt(layer, tile_area, [&mask](const TileInformation& information) {
        mask |= information.mask;
    });

    return mask;
}

NomadInteger Scene::getMaskInCircle(const NomadInteger layer, const CircleF& circle, const Entity* exclude) const {
    if (layer >= static_cast<NomadInteger>(m_layers.size())) {
        return 0;
    }

    NomadInteger mask = 0;

    mask |= getMaskFromEntitiesAt(layer, circle, exclude);

    const Rectangle tileArea {
        static_cast<NomadInteger>(circle.getX() - circle.getRadius()),
        static_cast<NomadInteger>(circle.getY() - circle.getRadius()),
        static_cast<NomadInteger>(circle.getX() + circle.getRadius()),
        static_cast<NomadInteger>(circle.getY() + circle.getRadius())
    };

    processGroundTilesAt(layer, tileArea, [&mask](const TileInformation& information) {
        mask |= information.mask;
    });

    return mask;
}

void Scene::registerUserEvent(const NomadString &eventName, ClosureRef closure) {
    m_events.registerUserEvent(eventName, std::move(closure));
}

void Scene::unregisterUserEvent(const NomadString &eventName) {
    m_events.unregisterUserEvent(eventName);
}

void Scene::setOnUpdate(ClosureRef closure) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.invokeOnUpdate(
        machine,
        generated::game::game_SceneCallback(machine, std::move(closure))
    );
}

void Scene::clearUpdate() {
    setOnUpdate({});
}

ClosureRef Scene::getOnUpdateCallback() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());
    const auto callback = object.getOnUpdateCallback(machine).getClosure();
    if (callback != nullptr && callback->isEmpty()) {
        return {};
    }

    return callback;
}

void Scene::setOnPostUpdateCallback(ClosureRef closure) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.invokeOnPostUpdate(
        machine,
        generated::game::game_SceneCallback(machine, std::move(closure))
    );
}

void Scene::clearPostUpdateCallback() {
    setOnPostUpdateCallback({});
}

ClosureRef Scene::getOnPostUpdateCallback() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());
    const auto callback = object.getOnPostUpdateCallback(machine).getClosure();
    if (callback != nullptr && callback->isEmpty()) {
        return {};
    }

    return callback;
}

void Scene::registerEntityEvent(const NomadString &name, NomadId entityId, ClosureRef closure) {
    const auto registrationsIt = std::ranges::find_if(
        m_entityEvents,
        [&name](const auto& event) {
            return event.name == name;
        }
    );

    if (registrationsIt == m_entityEvents.end()) {
        auto registration = std::vector<Event>();
        registration.emplace_back(entityId, std::move(closure));
        m_entityEvents.emplace_back(name, registration);
    } else {
        auto& registrations = registrationsIt->registrations;

        auto it = std::ranges::find_if(
            registrationsIt->registrations,
            [entityId](const Event& registration) {
                return registration.entityId == entityId;
            }
        );

        if (it == registrations.end()) {
            registrations.emplace_back(entityId, std::move(closure));
        } else {
            it->closure = std::move(closure);
        }
    }
}

void Scene::registerEntityEvent(const DelegateId eventId, const NomadId entityId, ClosureRef closure) {
    if (const auto* eventDeclaration = m_game->getRuntime()->getDelegateDefinition(eventId)) {
        registerEntityEvent(eventDeclaration->name, entityId, std::move(closure));
    } else {
        log::warning("Event ID " + toString(eventId.id) + " not found");
    }
}

void Scene::unregisterEntityEvent(const NomadString &name, NomadId entityId) {
    const auto events_it = std::ranges::find_if(
        m_entityEvents,
        [&name](const auto& event) {
            return event.name == name;
        }
    );

    if (events_it != m_entityEvents.end()) {
        auto& registrations = events_it->registrations;

        std::erase_if(
            registrations,
            [entityId](const Event& registration) {
                return registration.entityId == entityId;
            }
        );
    } else {
        log::warning("Entity ID " + toString(entityId) + " requested to unregister event '" + name + "' but no such event was found");
    }
}

void Scene::unregisterEntityFromAllEvents(NomadId entityId) {
    for (auto&[name, registrations] : m_entityEvents) {
        std::erase_if(
            registrations,
            [entityId](const Event& registration) {
                return registration.entityId == entityId;
            }
        );
    }
}

void Scene::triggerUserEvent(const NomadString &name, Entity *entity) const {
    entity->triggerUserEvent(name);
}

void Scene::dispatchEvent(const DelegateDispatch& dispatch) {
    if (dispatch.delegateId == DelegateId::INVALID) {
        return;
    }

    if (dispatch.sceneId == getId() || dispatch.sceneId == NOMAD_INVALID_ID) {
        for (const auto& layer : m_layers) {
            if (dispatch.layerId == layer.number || dispatch.layerId == NOMAD_INVALID_ID)     {
                for (const auto& entity : layer.entities) {
                    if (dispatch.entityId == entity->getId() || dispatch.entityId == NOMAD_INVALID_ID) {
                        entity->dispatchEvent(dispatch);
                    }
                }
            }
        }
    }
}

void Scene::triggerUserEvent(const NomadString &name) {
    const auto closure = m_events.getClosureForUserEvent(name);

    if (closure != nullptr) {
        m_game->executeFunction(closure.get(), this, nullptr);
    }

    for (const auto& entity: m_entities) {
        entity->triggerUserEvent(name);
    }
}

void Scene::triggerEventLayer(const NomadString &name, const NomadInteger layer) {
    const auto eventsIt = std::ranges::find_if(m_entityEvents,
         [&name](const auto& event) {
             return event.name == name;
        }
    );

    if (eventsIt != m_entityEvents.end()) {
        const auto& registrations = eventsIt->registrations;

        for (const auto&[entityId, callback] : registrations) {
            const auto entity = getEntityById(entityId);

            if (entity && entity->getLayer() == static_cast<NomadInteger>(layer)) {
                const auto closure = callback;
                m_game->executeFunction(closure.get(), this, entity);
            }
        }
    } else {
        log::warning("Event '" + name + "' not found");
    }
}

void Scene::scheduleEvent(const NomadString &name, NomadInteger frameCount) {
    const auto currentFrame = getFrameNumber();

    m_scheduledEvents.emplace_back(ScheduledEventRegistration{
        name,
        currentFrame + frameCount,
    });

    std::ranges::sort(
        m_scheduledEvents,
        [](const ScheduledEventRegistration& a, const ScheduledEventRegistration& b) {
            return a.frameNumber < b.frameNumber;
        }
    );
}

void Scene::dispatchEvent(const NomadString &name) {
    const auto eventsIt = std::ranges::find_if(
        m_entityEvents,
        [&name](const auto& event) {
            return event.name == name;
        }
     );

    if (eventsIt != m_entityEvents.end()) {
        const auto& registrations = eventsIt->registrations;

        for (const auto& registration : registrations) {
            const auto entity = getEntityById(registration.entityId);

            if (entity) {
                const auto closure = registration.closure;
                m_game->executeFunction(closure.get(), this, entity);
            }
        }
    } else {
        // log::warning("No entities registered for event '" + name + "'");
    }
}

void Scene::dispatchEventForEntity(const NomadString &name, Entity *entity) {
    const auto eventsIt = std::ranges::find_if(
         m_entityEvents,
         [&name](const auto& event) {
             return event.name == name;
         }
     );

    if (eventsIt == m_entityEvents.end()) {
        log::warning("Event '" + name + "' not found");
        return;
    }

    const auto& registrations = eventsIt->registrations;

    for (const auto& registration : registrations) {
        if (registration.entityId == entity->getId()) {
            const auto closure = registration.closure;
            m_game->executeFunction(closure.get(), this, entity);
            return;
        }
    }
}

void Scene::forEachEntities(const std::function<void(Entity*)>& callback) const {
    for (const auto& entity : m_entities) {
        callback(entity.get());
    }
}

void Scene::forEachEntityByLayer(const NomadInteger layerIndex, const std::function<void(Entity*)>& callback) const {
    const auto index = static_cast<NomadIndex>(layerIndex);

    if (index >= m_layers.size()) {
        return;
    }

    const auto& layer = m_layers[index];

    for (auto entity : layer.entities) {
        callback(entity);
    }
}

void Scene::removeEntityFromCollisionTracking(Entity* entity) {
    // Remove all collision pairs involving this entity from all layers
    for (auto& layer : m_layers) {
        std::erase_if(
            layer.activeSensorCollisions,
            [entity](const SensorCollisionPair& pair) {
                return pair.sensorEntity == entity || pair.visitorEntity == entity;
            }
        );
    }
}

void Scene::setTint(const Color& color) {
    auto& machine = m_game->getVirtualMachine();
    generated::game::game_Scene object(machine, m_sceneObject.get());
    object.setTint(machine, generated::game::Color::create(machine, color.rgba));
}

Color Scene::getTint() const {
    auto& machine = m_game->getVirtualMachine();
    const generated::game::game_Scene object(machine, m_sceneObject.get());
    auto tint = object.getTint(machine);

    return Color{static_cast<Rgba>(tint.getValue(machine))};
}

} // nomad
