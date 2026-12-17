// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/game/resource/ResourceManager.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

#define CHECK_SCENE_NOT_NULL(message) \
    auto scene = getCurrentContext()->getScene(); \
    if (scene == nullptr) { \
        log::error(message); \
        return; \
    }

void Game::initSceneFunctions() {
    log::debug("Initializing scene functions");

    m_runtime->registerNativeFunction(
        "scene.queue",
        [this](const VirtualMachine* interpreter) {
            CHECK_SCENE_NOT_NULL("Cannot trigger event outside of a scene")

            const auto& eventName = interpreter->getStringParameter(1)->getString();
            auto frameCount = interpreter->getIntegerParameter(0);

            scene->scheduleEvent(eventName, frameCount);
        },
        {
            defParameter("frameCount", m_runtime->getIntegerType(), NomadParamDoc("Number of frames to wait before triggering the event.")),
            defParameter("eventName", m_runtime->getStringType(), NomadParamDoc("Name of the event to trigger."))
        },
        m_runtime->getVoidType(),
        NomadDoc("Trigger an event after a specified number of frames.")
    );

}

} // nomad
