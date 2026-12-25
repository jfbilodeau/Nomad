// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/GameBindings.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/PhysicsBody.hpp>
#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/script/Property.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

namespace {

Game& getGameForDebug(VirtualMachine& machine) {
    return generated::game::GameHubInstance<Game>::getInstance(*machine.getRuntime()).getNative();
}

} // namespace

void bindGameDebugHubs(Runtime& runtime) {
    const auto* consoleVisible = runtime.getHubProperty(DEBUG_CONSOLE_VISIBLE_VARIABLE);
    const auto* consoleScale = runtime.getHubProperty(DEBUG_CONSOLE_SCALE_VARIABLE);
    const auto* drawVisible = runtime.getHubProperty("game.debug.draw");
    if (consoleVisible == nullptr || consoleScale == nullptr || drawVisible == nullptr) {
        throw GameException("Debug bindings require script-declared game.debug properties");
    }

    runtime.bindNativeFunction(consoleVisible->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setBooleanResult(getGameForDebug(*machine).getDebugConsoleVisible(*machine));
    });
    runtime.bindNativeFunction(consoleVisible->getSetterCallableId(), [](VirtualMachine* machine) {
        getGameForDebug(*machine).setDebugConsoleVisible(machine->getBooleanParameter(0));
    });
    runtime.bindNativeFunction(consoleScale->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setFloatResult(getGameForDebug(*machine).getDebugConsoleScale(*machine));
    });
    runtime.bindNativeFunction(consoleScale->getSetterCallableId(), [](VirtualMachine* machine) {
        getGameForDebug(*machine).setDebugConsoleScale(machine->getFloatParameter(0));
    });
    runtime.bindNativeFunction(drawVisible->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setBooleanResult(getGameForDebug(*machine).getDebugDrawVisible(*machine));
    });
    runtime.bindNativeFunction(drawVisible->getSetterCallableId(), [](VirtualMachine* machine) {
        getGameForDebug(*machine).setDebugDrawVisible(machine->getBooleanParameter(0));
    });
}

void bindGameTypes(Runtime& runtime) {
    generated::game::bindGameHubMembers<Game>(runtime);
    bindGameAudioHub(runtime);
    bindGameDebugHubs(runtime);
    bindGameEntityMembers(runtime);
    bindGameMusicHub(runtime);
    bindGameSceneMembers(runtime);
    generated::game::bindImageMembers<Texture>(runtime);
    generated::game::bindPhysicsWorldMembers<PhysicsWorld>(runtime);
    generated::game::bindPhysicsBodyMembers<PhysicsBody>(runtime);
    generated::game::bindFontMembers<FontObject>(runtime);
    generated::game::bindAudioMembers<AudioObject>(runtime);
}

} // namespace nomad
