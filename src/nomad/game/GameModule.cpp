// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/Module.hpp>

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
    context.tools.copyDirectory(context.resourceDirectory, "res");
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
        context.tools.getRuntime(),
        [&context] {
            auto game = nomad::Game::createForRuntime(
                &context.tools.getRuntime(),
                getGameOptions(context),
                context.mode != nomad::ModuleMode::Application
            );
            game->setExitHandler(
                [&tools = context.tools] { tools.requestExit(0); },
                [&tools = context.tools] { return tools.pollExit(); }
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

void bindGameImplementations(nomad::Runtime& runtime) {
    auto& game = nomad::generated::game::GameHubInstance<nomad::Game>::getInstance(runtime).getNative();
    nomad::generated::game::bindImageMembers<nomad::Texture>(runtime);
    nomad::generated::game::bindPhysicsWorldMembers<nomad::PhysicsWorld>(runtime);
    nomad::generated::game::bindPhysicsBodyMembers<nomad::PhysicsBody>(runtime);
    nomad::generated::game::bindFontMembers<nomad::FontObject>(runtime);
    nomad::generated::game::bindAudioMembers<nomad::AudioObject>(runtime);
    game.registerBodyFunctions();
    game.registerFontFunctions();
}

} // namespace

NOMAD_MODULE_EXPORT void configureModule(nomad::ModuleContext* context, nomad::ModuleCallbacks* callbacks) noexcept(false) {
    context->tools.setBindings({
        nomad::generated::game::registerBindings,
        nomad::generated::game::releaseBindings,
        bindGameImplementations
    });
    context->tools.setPackageHandler(packageModule);
    if (context->mode == nomad::ModuleMode::Packaging) {
        return;
    }
    auto* game = &createGame(*context);
    auto& hub = nomad::generated::game::GameHubInstance<nomad::Game>::getInstance(context->tools.getRuntime());
    callbacks->shutdown = [&hub] { hub.shutdown(); };
    context->tools.setResourceCheck([context] { return nomad::checkGameResources(*context); });
    callbacks->preRun = [game, mode = context->mode](nomad::VirtualMachine& machine) {
        game->setVirtualMachine(machine);

        if (mode == nomad::ModuleMode::Application) {
            game->loadSprites();
        }
    };

    if (context->mode == nomad::ModuleMode::Application) {
        callbacks->run = [game](nomad::VirtualMachine&) { return runModule(*game); };
        context->tools.setExitNotification([game] { game->quit(); });
    }
}
