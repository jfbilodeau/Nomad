// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/script/VirtualMachine.hpp>
#include <nomad/script/Runtime.hpp>

namespace nomad {

#define CHECK_SCENE_NOT_NULL(message) \
    auto scene = getCurrentContext()->getScene(); \
    if (scene == nullptr) { \
        log::error(message); \
        return; \
    }

void Game::initSceneDynamicVariables() const {
    log::debug("Initializing scene dynamic variables");

    m_runtime->registerDynamicVariable(
        "select.count",
        nullptr,
        [this](VirtualMachine* /*interpreter*/, RuntimeValue& value) {
            CHECK_SCENE_NOT_NULL("Can't get select count, scene is null")

            const auto count = static_cast<NomadInteger>(getCurrentContext()->getOtherEntities().size());

            value.setIntegerValue(count);
        },
        m_runtime->getIntegerType(),
        NomadDoc("The number of entities currently selected")
    );


}

} // nomad
