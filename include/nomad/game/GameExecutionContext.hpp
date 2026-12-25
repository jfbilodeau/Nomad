// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

namespace nomad {

// Forward declarations
class Entity;
class Game;
class Scene;

class GameExecutionContext {
public:
    explicit GameExecutionContext() = default;
    GameExecutionContext(const GameExecutionContext&) = delete;
    ~GameExecutionContext() = default;

    void reset(Scene* scene, Entity* thisEntity);

    void setScene(Scene* scene);
    [[nodiscard]]
    Scene* getScene() const;

    void setThisEntity(Entity* entity);
    [[nodiscard]]
    Entity* getThisEntity() const;

private:
    Scene* m_scene = nullptr;
    Entity* m_entity = nullptr;
};

} // nomad
