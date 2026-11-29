// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/EntityObject.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

void Game::initEntityProperties() {
    const auto typeId = m_runtime->getTypeId("game.Entity");
    const auto heightId = m_runtime->registerNativeClassProperty(typeId, {
        .valueType = m_runtime->getFloatType(),
        .name = "height",
        .getter = [](VirtualMachine* machine, RuntimeValue& value) {
            value.setFloatValue(machine->getThisAs<EntityObject>()->getEntity().getHeight());
        },
        .setter = [](VirtualMachine* machine, const RuntimeValue& value) {
            machine->getThisAs<EntityObject>()->getEntity().setHeight(value.getFloatValue());
        },
        .documentation = NomadDoc("The height of the entity.")
    });
    const auto widthId = m_runtime->registerNativeClassProperty(typeId, {
        .valueType = m_runtime->getFloatType(),
        .name = "width",
        .getter = [](VirtualMachine* machine, RuntimeValue& value) {
            value.setFloatValue(machine->getThisAs<EntityObject>()->getEntity().getWidth());
        },
        .setter = [](VirtualMachine* machine, const RuntimeValue& value) {
            machine->getThisAs<EntityObject>()->getEntity().setWidth(value.getFloatValue());
        },
        .documentation = NomadDoc("The width of the entity.")
    });
    const auto xId = m_runtime->registerNativeClassProperty(typeId, {
        .valueType = m_runtime->getFloatType(),
        .name = "x",
        .getter = [](VirtualMachine* machine, RuntimeValue& value) {
            value.setFloatValue(machine->getThisAs<EntityObject>()->getEntity().getX());
        },
        .setter = [](VirtualMachine* machine, const RuntimeValue& value) {
            machine->getThisAs<EntityObject>()->getEntity().setX(value.getFloatValue());
        },
        .documentation = NomadDoc("The entity's x position. Assignment also sets its x movement destination.")
    });
    const auto yId = m_runtime->registerNativeClassProperty(typeId, {
        .valueType = m_runtime->getFloatType(),
        .name = "y",
        .getter = [](VirtualMachine* machine, RuntimeValue& value) {
            value.setFloatValue(machine->getThisAs<EntityObject>()->getEntity().getY());
        },
        .setter = [](VirtualMachine* machine, const RuntimeValue& value) {
            machine->getThisAs<EntityObject>()->getEntity().setY(value.getFloatValue());
        },
        .documentation = NomadDoc("The entity's y position. Assignment also sets its y movement destination.")
    });

    if (
        heightId.isInvalid() ||
        widthId.isInvalid() ||
        xId.isInvalid() ||
        yId.isInvalid()
    ) {
        raiseError("Failed to register entity geometry properties");
    }
}

} // namespace nomad
