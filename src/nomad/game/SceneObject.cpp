// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/SceneObject.hpp>

#include <nomad/compiler/CompilerDiagnostic.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptObject.hpp>

#include <array>

namespace nomad {

SceneObject::SceneObject(Scene& scene, const NomadId id) : m_scene(&scene) {
    auto* game = scene.getGame();
    if (game == nullptr) {
        throw NomadException("Cannot create Scene: a Game is required");
    }

    const auto* type = game->getRuntime()->getTypeByName("game.Scene");
    const auto* classType = type != nullptr ? type->asClassType() : nullptr;
    if (classType == nullptr) {
        throw NomadException("Scene field storage requires the registered game.Scene class");
    }

    const auto* idType = game->getRuntime()->getIntegerType();
    const auto constructor = game->getRuntime()->resolveConstructor(classType, {idType});
    if (!constructor.isResolved()) {
        throw NomadException(describeResolveFailure("game.Scene", constructor));
    }

    const std::array arguments{
        InterpreterValue(idType, RuntimeValue{static_cast<NomadInteger>(id)})
    };
    const auto value = Interpreter(game->getVirtualMachine()).construct(constructor.id, arguments);
    auto* storage = value.getValue().getObjectValue()->asScriptObject();
    if (storage == nullptr || storage->getClassType() != classType) {
        throw NomadException("Scene constructor requires ordinary game.Scene field storage");
    }

    m_storage = ScriptObjectRef(storage);
}

SceneObject::~SceneObject() = default;

Scene& SceneObject::getScene() const {
    if (m_scene == nullptr) {
        throw NomadException("Scene is no longer available");
    }

    return *m_scene;
}

ScriptObject* SceneObject::asScriptObject() noexcept {

    return m_storage.get();
}

const ScriptObject* SceneObject::asScriptObject() const noexcept {

    return m_storage.get();
}

void SceneObject::detachScene() noexcept {
    m_scene = nullptr;
    m_storage.reset();
}

} // namespace nomad
