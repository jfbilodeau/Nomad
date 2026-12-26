// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

void Game::initThisDynamicVariables() {
    log::debug("Initializing this dynamic variables");

    m_runtime->registerDynamicVariable(
        "this",
        nullptr,
        [this](VirtualMachine* /*machine*/, RuntimeValue& value) {
            const auto* entity = getCurrentContext()->getThisEntity();
            if (entity == nullptr) {
                log::error("Cannot access 'this' outside of an entity");
                return;
            }

            value.setIntegerValue(entity->getId());
        },
        m_runtime->getIntegerType(),
        "Get the ID of the `this` entity."
    );

    m_runtime->registerDynamicVariable(
        "this.text.alignment",
        [this](VirtualMachine* /*machine*/, const RuntimeValue& value) {
            auto* entity = getCurrentContext()->getThisEntity();
            if (entity == nullptr) {
                log::error("Attempted to set text alignment of null entity");
                return;
            }

            entity->setTextAlignment(static_cast<Alignment>(value.getIntegerValue()));
        },
        [this](VirtualMachine* /*machine*/, RuntimeValue& value) {
            const auto* entity = getCurrentContext()->getThisEntity();
            if (entity == nullptr) {
                log::error("Attempted to get text alignment of null entity");
                return;
            }

            value.setIntegerValue(static_cast<NomadInteger>(entity->getTextAlignment()));
        },
        m_runtime->getTypeByName("alignment"),
        NomadDoc("The point of the text anchored at the entity position plus its text offsets. "
            "topLeft anchors the top-left corner, centerMiddle the center, and bottomRight the bottom-right corner.")
    );
}

} // namespace nomad
