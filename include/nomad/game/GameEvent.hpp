// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/script/Closure.hpp>

#include <variant>

namespace nomad {

struct GameEventCreateScene {
    NomadId sceneId;
    NomadString sceneName;
    ClosureRef initClosure;
    ClosureRef postCreateClosure;
};

struct GameEventRemoveScene {
    NomadId sceneId;
};

struct GameEventCreateEntity {
    NomadId entityId;
    NomadId sceneId;
    ClosureRef initClosure;
    NomadFloat x, y;
    NomadFloat width, height;
    NomadInteger layer;
    NomadString text;
    ClosureRef postCreateClosure;
};

struct GameEventRemoveEntity {
    NomadId entityId;
    NomadId sceneId;
};

struct GameEventTriggerEntityCallback {
    NomadId  sceneId;
    NomadId entityId;
    NomadInteger frameCount;
    NomadInteger triggerAtFrame;
    NomadBoolean repeat;
    ClosureRef closure;
};

using GameEvent = std::variant<
    GameEventCreateScene,
    GameEventRemoveScene,
    GameEventCreateEntity,
    GameEventRemoveEntity,
    GameEventTriggerEntityCallback
>;

}
