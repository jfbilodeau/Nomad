// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/GameBindings.hpp>

#include <nomad/game/EntitySelection.hpp>
#include <nomad/game/Game.hpp>
#include <nomad/game/Scene.hpp>
#include <nomad/game/SceneObject.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Closure.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <utility>
#include <vector>

namespace nomad {

void bindGameSceneMembers(Runtime& runtime) {
    const auto* type = runtime.getTypeByName("game.Scene");
    const auto* classType = type != nullptr ? type->asClassType() : nullptr;
    if (classType == nullptr) {
        throw GameException("Scene bindings require the script-declared game.Scene class");
    }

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

    bindSceneMethod("createEntityByNameThen", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        auto* game = scene.getGame();
        const auto& functionName = machine->getStringParameter(0)->getString();
        const auto functionId = game->getEntityInitializerId(functionName);
        if (functionId.isInvalid()) {
            log::warning(
                "Entity initializer '" + functionName +
                "' must name a void script function taking one game.Entity argument. Cannot create entity."
            );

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
        const auto functionId = game->getEntityInitializerId(functionName);
        if (functionId.isInvalid()) {
            log::warning(
                "Entity initializer '" + functionName +
                "' must name a void script function taking one game.Entity argument. Cannot create entity."
            );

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

    bindSceneMethod("select", [](VirtualMachine* machine) {
        auto& scene = machine->getThisAs<SceneObject>()->getScene();
        const generated::game::game_SelectPredicate predicate(
            *machine,
            ClosureRef(machine->getParameter(0).asObject<Closure>())
        );
        std::vector<EntityObjectRef> candidates;
        scene.forEachEntities([&candidates](Entity* entity) {
            candidates.emplace_back(entity->getEntityObject());
        });
        auto result = selectEntities(*machine, predicate, candidates);
        machine->getResult().setObjectValue(result.detach());
    });

    bindSceneMethod("unpauseAll", [](VirtualMachine* machine) {
        machine->getThisAs<SceneObject>()->getScene().unpauseAllEntities();
    });
}

} // namespace nomad
