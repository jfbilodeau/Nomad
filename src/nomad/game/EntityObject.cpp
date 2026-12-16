// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/EntityObject.hpp>

#include <nomad/compiler/CompilerDiagnostic.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/Game.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptObject.hpp>

#include <array>

namespace nomad {

EntityObject::EntityObject(
    Entity& entity,
    const NomadId id,
    const NomadFloat x,
    const NomadFloat y
): m_entity(&entity) {
    auto* scene = entity.getScene();
    auto* game = scene != nullptr ? scene->getGame() : nullptr;
    if (game == nullptr) {

        return;
    }

    const auto* type = game->getRuntime()->getTypeByName("game.Entity");
    const auto* classType = type != nullptr ? type->asClassType() : nullptr;
    if (classType == nullptr) {
        throw NomadException("Entity field storage requires the registered game.Entity class");
    }

    const auto* idType = game->getRuntime()->getIntegerType();
    const auto* coordinateType = game->getRuntime()->getFloatType();
    const auto constructor = game->getRuntime()->resolveConstructor(
        classType,
        {idType, coordinateType, coordinateType}
    );
    if (!constructor.isResolved()) {
        throw NomadException(describeResolveFailure("game.Entity", constructor));
    }

    const std::array arguments{
        InterpreterValue(idType, RuntimeValue{static_cast<NomadInteger>(id)}),
        InterpreterValue(coordinateType, RuntimeValue{x}),
        InterpreterValue(coordinateType, RuntimeValue{y})
    };
    const auto value = Interpreter(game->getVirtualMachine()).construct(constructor.id, arguments);
    auto* storage = value.getValue().getObjectValue()->asScriptObject();
    if (storage == nullptr || storage->getClassType() != classType) {
        throw NomadException("Entity constructor requires ordinary game.Entity field storage");
    }

    m_storage = ScriptObjectRef(storage);
}

EntityObject::~EntityObject() = default;

Entity& EntityObject::getEntity() const {
    if (m_entity == nullptr) {
        throw NomadException("Entity is no longer available");
    }

    return *m_entity;
}

ScriptObject* EntityObject::asScriptObject() noexcept {

    return m_storage.get();
}

const ScriptObject* EntityObject::asScriptObject() const noexcept {

    return m_storage.get();
}

void EntityObject::detachEntity() noexcept {
    m_entity = nullptr;
    m_storage.reset();
}

} // namespace nomad
