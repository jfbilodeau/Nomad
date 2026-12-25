// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/GameExecutionContext.hpp>

namespace nomad {

void GameExecutionContext::reset(Scene* scene, Entity* entity) {
    m_scene = scene;
    m_entity = entity;
}

void GameExecutionContext::setScene(Scene* scene) {
    m_scene = scene;
}

Scene* GameExecutionContext::getScene() const {
    return m_scene;
}

void GameExecutionContext::setThisEntity(Entity* entity) {
    m_entity = entity;
}

Entity* GameExecutionContext::getThisEntity() const {
    return m_entity;
}

} // nomad
