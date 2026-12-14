// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/game/resource/Audio.hpp>
#include <nomad/game/resource/ResourceManager.hpp>

#include <nomad/script/VirtualMachine.hpp>
#include <nomad/script/Runtime.hpp>

namespace nomad {

void Game::initGameDynamicVariables() {
    log::debug("Initializing game dynamic variables");

    m_runtime->registerDynamicVariable(
        DEBUG_CONSOLE_VISIBLE_VARIABLE,
        [this](VirtualMachine* /*interpreter*/, const RuntimeValue& value) {
            setDebugConsoleVisible(value.getBooleanValue());
        },
        [this](VirtualMachine* /*interpreter*/, RuntimeValue& value) {
            ensureDebugSettingsLoaded();
            value.setBooleanValue(m_debugConsoleVisible);
        },
        m_runtime->getBooleanType(),
        NomadDoc("Whether the debug console is visible. Only has an effect in debug mode. Saved to `debug.json` when changed.")
    );

    m_runtime->registerDynamicVariable(
        DEBUG_CONSOLE_SCALE_VARIABLE,
        [this](VirtualMachine* /*interpreter*/, const RuntimeValue& value) {
            setDebugConsoleScale(value.getFloatValue());
        },
        [this](VirtualMachine* /*interpreter*/, RuntimeValue& value) {
            ensureDebugSettingsLoaded();
            value.setFloatValue(m_debugConsoleScale);
        },
        m_runtime->getFloatType(),
        NomadDoc("The debug console UI scale, clamped between 0.8 and 2.0. Saved to `debug.json` when changed.")
    );

    m_runtime->registerDynamicVariable(
        DEBUG_DRAW_VISIBLE_VARIABLE,
        [this](VirtualMachine* /*interpreter*/, const RuntimeValue& value) {
            setDebugDrawVisible(value.getBooleanValue());
        },
        [this](VirtualMachine* /*interpreter*/, RuntimeValue& value) {
            ensureDebugSettingsLoaded();
            value.setBooleanValue(m_debugDrawVisible);
        },
        m_runtime->getBooleanType(),
        NomadDoc("Whether physics debug drawing is visible. Only has an effect in debug mode. Saved to `debug.json` when changed.")
    );
}

} // nomad
