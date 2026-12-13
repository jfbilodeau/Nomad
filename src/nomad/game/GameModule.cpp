// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/Module.hpp>

#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/GameConfiguration.hpp>
#include <nomad/game/GamePackaging.hpp>
#include <nomad/game/GameResourceCheck.hpp>
#include <nomad/game/PhysicsBody.hpp>
#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/system/ModuleManifest.hpp>
#include <nomad/system/Path.hpp>

#include <memory>

namespace {

void packageModule(nomad::ModulePackageContext& context) {
    context.resourceDirectory = nomad::resolveGameResourcePath(*context.source, context.projectDirectory);
    const auto output = context.stagingDirectory.parent_path();
    const auto within = [](const nomad::NomadPath& path, const nomad::NomadPath& parent) {
        const auto relative = path.lexically_normal().lexically_relative(parent.lexically_normal());
        return !relative.empty() && *relative.begin() != "..";
    };
    if (within(output, context.resourceDirectory) || within(context.resourceDirectory, output)) {
        throw nomad::ModuleException("Package output must not contain or replace the project resources");
    }
    nomad::normalizeGameConfiguration(*context.source, *context.release);
    nomad::packageGameResources(&context);
    context.copyDirectory(context.resourceDirectory, "res");
}

nomad::GameOptions getGameOptions(const nomad::ModuleContext& context) {
    auto options = nomad::readGameOptions(*context.configuration);

    if (!options.title || options.title->empty()) {
        options.title = "Nomad";
    }

    options.resourcePath = nomad::pathToUtf8(
        nomad::resolveGameResourcePath(*context.configuration, context.projectDirectory)
    );

    options.audio.missingDirectoriesAllowed = !context.configuration->contains("project.executable");
    options.sprites.missingDirectoriesAllowed = options.audio.missingDirectoriesAllowed;
    auto hasDebug = false;
    auto hasNoDebug = false;
    for (const auto& argument : context.arguments) {
        if (argument == "--") {
            break;
        }
        hasDebug = hasDebug || argument == "--debug";
        hasNoDebug = hasNoDebug || argument == "--no-debug";
    }
    if (hasDebug && hasNoDebug) {
        throw nomad::GameException("--debug and --no-debug cannot be used together");
    }
    if (hasDebug || hasNoDebug) {
        options.debug = hasDebug;
    }
    return options;
}

nomad::Game& createGame(const nomad::ModuleContext& context) {
    auto& hub = nomad::generated::game::GameHubInstance<nomad::Game>::registerInstance(
        *context.runtime,
        [&context] {
            auto game = nomad::Game::createForRuntime(
                context.runtime,
                getGameOptions(context),
                context.mode != nomad::ModuleMode::Application
            );
            game->setExitHandler(
                [requestExit = context.requestExit] { requestExit(0); },
                context.pollExit
            );

            return game;
        }
    );

    return hub.getNative();
}

int runModule(nomad::Game& game) {
    game.executeEntry();
    game.onEntryExecuted();
    game.run();
    return 0;
}

} // namespace

NOMAD_MODULE_EXPORT void registerModule(nomad::ModuleContext* context, nomad::ModuleCallbacks* callbacks) noexcept(false) {
    callbacks->package = packageModule;
    if (context->mode == nomad::ModuleMode::Packaging) {
        return;
    }
    auto* game = &createGame(*context);
    auto& hub = nomad::generated::game::GameHubInstance<nomad::Game>::getInstance(*context->runtime);
    callbacks->shutdown = [&hub] { hub.shutdown(); };
    callbacks->checkResources = [context] { return nomad::checkGameResources(*context); };
    callbacks->parse = [game, registered = false](nomad::CompilerContext* compilerContext) mutable {
        if (!registered && !compilerContext->hasError()) {
            nomad::generated::game::bindTextureMembers<nomad::Texture>(*compilerContext->getRuntime());
            nomad::generated::game::bindPhysicsWorldMembers<nomad::PhysicsWorld>(*compilerContext->getRuntime());
            nomad::generated::game::bindPhysicsBodyMembers<nomad::PhysicsBody>(*compilerContext->getRuntime());
            nomad::generated::game::bindFontMembers<nomad::FontObject>(*compilerContext->getRuntime());
            nomad::generated::game::bindAudioMembers<nomad::AudioObject>(*compilerContext->getRuntime());
            game->registerBodyFunctions();
            game->registerFontFunctions();
            game->registerAudioFunctions();
            registered = true;
        }

    };
    callbacks->compilationCompleted = [game, context](nomad::CompilerContext* compilerContext) {
        if (compilerContext->hasError()) {
            return;
        }

        if (nomad::isExecutionMode(context->mode)) {
            if (context->virtualMachine == nullptr) {
                throw nomad::GameException("Game module requires the host's application virtual machine");
            }

            game->setVirtualMachine(*context->virtualMachine);
        }
    };

    if (context->mode == nomad::ModuleMode::Application) {
        callbacks->prepareCompilation = [game, context] { (void)game->prepareScripts(context->compileScripts); };
        callbacks->run = [game] { return runModule(*game); };
        callbacks->exit = [game] { game->quit(); };
    }
}

NOMAD_MODULE_EXPORT const nomad::ModuleBindingCallbacks& getModuleBindings() {
    static const nomad::ModuleBindingCallbacks callbacks{
        nomad::generated::game::registerBindings,
        nomad::generated::game::releaseBindings,
        nomad::generated::game::bindGameHubMembers<nomad::Game>
    };

    return callbacks;
}
