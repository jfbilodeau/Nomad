// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/GameBindings.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/Scene.hpp>
#include <nomad/game/SceneObject.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Closure.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <utility>

namespace nomad {

void bindGameSceneMembers(Runtime& runtime) {
    const auto* type = runtime.getTypeByName("game.Scene");
    const auto* classType = type != nullptr ? type->asClassType() : nullptr;
    if (classType == nullptr) {
        throw GameException("Scene bindings require the script-declared game.Scene class");
    }

    const auto* cameraX = classType->getProperty("cameraX");
    const auto* cameraY = classType->getProperty("cameraY");
    const auto* name = classType->getProperty("name");
    const auto* tint = classType->getProperty("tint");
    const auto* z = classType->getProperty("z");
    if (
        cameraX == nullptr ||
        cameraY == nullptr ||
        name == nullptr ||
        tint == nullptr ||
        z == nullptr
    ) {
        throw GameException("Scene bindings require script-declared cameraX, cameraY, name, tint, and z properties");
    }

    runtime.bindNativeMethod(cameraX->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setFloatResult(machine->getThisAs<SceneObject>()->getScene().getCameraX());
    });
    runtime.bindNativeMethod(cameraX->getSetterCallableId(), [](VirtualMachine* machine) {
        machine->getThisAs<SceneObject>()->getScene().setCameraX(machine->getFloatParameter(0));
    });
    runtime.bindNativeMethod(cameraY->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setFloatResult(machine->getThisAs<SceneObject>()->getScene().getCameraY());
    });
    runtime.bindNativeMethod(cameraY->getSetterCallableId(), [](VirtualMachine* machine) {
        machine->getThisAs<SceneObject>()->getScene().setCameraY(machine->getFloatParameter(0));
    });
    runtime.bindNativeMethod(name->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setStringResult(machine->getThisAs<SceneObject>()->getScene().getName());
    });
    runtime.bindNativeMethod(name->getSetterCallableId(), [](VirtualMachine* machine) {
        machine->getThisAs<SceneObject>()->getScene().setName(machine->getStringParameter(0)->getString());
    });
    runtime.bindNativeMethod(tint->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setIntegerResult(machine->getThisAs<SceneObject>()->getScene().getTint().rgba);
    });
    runtime.bindNativeMethod(tint->getSetterCallableId(), [](VirtualMachine* machine) {
        machine->getThisAs<SceneObject>()->getScene().setTint(
            Color{static_cast<Rgba>(machine->getIntegerParameter(0))}
        );
    });
    runtime.bindNativeMethod(z->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setIntegerResult(machine->getThisAs<SceneObject>()->getScene().getZ());
    });
    runtime.bindNativeMethod(z->getSetterCallableId(), [](VirtualMachine* machine) {
        machine->getThisAs<SceneObject>()->getScene().setZ(machine->getIntegerParameter(0));
    });

    const auto bindSceneMethod = [&runtime, classType](
        const NomadStringView name,
        NativeFunctionFn implementation
    ) {
        const auto* method = classType->getMethod(name);
        if (method == nullptr) {
            throw GameException("Scene bindings require script-declared method '" + NomadString(name) + "'");
        }

        runtime.bindNativeMethod(method->getId(), std::move(implementation));
    };

    bindSceneMethod("addAnimatedTile", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        if (!scene.addAnimatedTile(
            machine->getStringParameter(0)->getString(),
            machine->getIntegerParameter(1),
            machine->getIntegerParameter(2)
        )) {
            log::error("Cannot add animated tile with an unknown name, invalid count, or invalid speed");
        }
    });

    bindSceneMethod("cameraFollow", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        scene.cameraStartFollowEntity(machine->getIdParameter(0));
    });

    bindSceneMethod("createEntity", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        scene.getGame()->addEntityToScene(
            scene.getId(),
            ClosureRef(machine->getParameter(3).asObject<Closure>()),
            machine->getFloatParameter(0),
            machine->getFloatParameter(1),
            0.0,
            0.0,
            machine->getIntegerParameter(2),
            ""
        );
    });

    bindSceneMethod("createEntityByName", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        auto* game = scene.getGame();
        const auto& functionName = machine->getStringParameter(0)->getString();
        const auto functionId = game->getFunctionId(functionName);
        if (functionId.isInvalid()) {
            log::warning("Function '" + functionName + "' not found. Cannot create entity.");

            return;
        }

        game->addEntityToScene(
            scene.getId(),
            machine->createClosure(game->getRuntime(), functionId),
            machine->getFloatParameter(1),
            machine->getFloatParameter(2),
            0.0,
            0.0,
            machine->getIntegerParameter(3),
            ""
        );
    });

    bindSceneMethod("createEntityByNameThen", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        auto* game = scene.getGame();
        const auto& functionName = machine->getStringParameter(0)->getString();
        const auto functionId = game->getFunctionId(functionName);
        if (functionId.isInvalid()) {
            log::warning("Function '" + functionName + "' not found. Cannot create entity.");

            return;
        }

        auto callback = ClosureRef(machine->getParameter(4).asObject<Closure>());
        game->addEntityToScene(
            scene.getId(),
            machine->createClosure(game->getRuntime(), functionId),
            machine->getFloatParameter(1),
            machine->getFloatParameter(2),
            0.0,
            0.0,
            machine->getIntegerParameter(3),
            "",
            std::move(callback)
        );
    });

    bindSceneMethod("createEntityThen", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        auto* game = scene.getGame();
        auto initializer = ClosureRef(machine->getParameter(3).asObject<Closure>());
        auto callback = ClosureRef(machine->getParameter(4).asObject<Closure>());
        game->addEntityToScene(
            scene.getId(),
            std::move(initializer),
            machine->getFloatParameter(0),
            machine->getFloatParameter(1),
            0.0,
            0.0,
            machine->getIntegerParameter(2),
            "",
            std::move(callback)
        );
    });

    bindSceneMethod("createTextByNameEntity", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        auto* game = scene.getGame();
        const auto& functionName = machine->getStringParameter(0)->getString();
        const auto functionId = game->getFunctionId(functionName);
        if (functionId.isInvalid()) {
            log::warning("Function '" + functionName + "' not found. Cannot create entity.");

            return;
        }

        game->addEntityToScene(
            scene.getId(),
            machine->createClosure(game->getRuntime(), functionId),
            machine->getFloatParameter(1),
            machine->getFloatParameter(2),
            0.0,
            0.0,
            machine->getIntegerParameter(3),
            machine->getStringParameter(4)->getString()
        );
    });

    bindSceneMethod("createTextEntity", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        scene.getGame()->addEntityToScene(
            scene.getId(),
            ClosureRef(machine->getParameter(4).asObject<Closure>()),
            machine->getFloatParameter(0),
            machine->getFloatParameter(1),
            0.0,
            0.0,
            machine->getIntegerParameter(2),
            machine->getStringParameter(3)->getString()
        );
    });

    bindSceneMethod("createTextEntityAndThen", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        auto* game = scene.getGame();
        const auto& functionName = machine->getStringParameter(0)->getString();
        const auto functionId = game->getFunctionId(functionName);
        if (functionId.isInvalid()) {
            log::warning("Function '" + functionName + "' not found. Cannot create entity.");

            return;
        }

        auto callback = ClosureRef(machine->getParameter(5).asObject<Closure>());
        game->addEntityToScene(
            scene.getId(),
            machine->createClosure(game->getRuntime(), functionId),
            machine->getFloatParameter(1),
            machine->getFloatParameter(2),
            0.0,
            0.0,
            machine->getIntegerParameter(3),
            machine->getStringParameter(4)->getString(),
            std::move(callback)
        );
    });

    bindSceneMethod("loadInputMapping", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        scene.loadActionMapping(machine->getStringParameter(0)->getString());
    });

    bindSceneMethod("loadMap", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        scene.loadTileMap(
            machine->getStringParameter(0)->getString() + ".tmj",
            machine->getStringParameter(1)->getString() + ".png"
        );
    });

    bindSceneMethod("pauseAll", [](VirtualMachine* machine) {
        machine->getThisAs<SceneObject>()->getScene().pauseAllEntities();
    });

    bindSceneMethod("removeSelf", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        scene.getGame()->removeScene(&scene);
    });

    bindSceneMethod("unpauseAll", [](VirtualMachine* machine) {
        machine->getThisAs<SceneObject>()->getScene().unpauseAllEntities();
    });
}

} // namespace nomad
