// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/GameBindings.hpp>

#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/script/Runtime.hpp>

#include <nomad/system/ProjectSession.hpp>

#include <boost/test/unit_test.hpp>

#include <vector>

namespace nomad::test {

inline SourceBatch loadGameEntitySources(const bool includeFont = false, const bool includeAudio = false) {
    auto sources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    std::erase_if(sources.sources, [includeFont, includeAudio](const ScriptSource& source) {
        return source.scriptName != "$game.body" && source.scriptName != "$game.entity" &&
            source.scriptName != "$game.alignment" && source.scriptName != "$game.font" &&
            source.scriptName != "$game.entityCallback" &&
            source.scriptName != "$game.selectPredicate" &&
            (!includeFont ||
                (source.scriptName != "$game.color" &&
                    source.scriptName != "$game.font" && source.scriptName != "$game.game" &&
                    source.scriptName != "$game.image" && source.scriptName != "$game.scene")) &&
            (!includeAudio || source.scriptName != "$game.audio");
    });

    return sources;
}

inline void compileGameEntity(Runtime& runtime) {
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    const auto includeFont = runtime.getTypeByName("Font") == nullptr &&
        runtime.getTypeManager().hasNativeClassFactory("Font");
    const auto includeAudio = runtime.getTypeByName("Audio") == nullptr &&
        runtime.getTypeManager().hasNativeClassFactory("Audio");
    auto sources = loadGameEntitySources(
        includeFont,
        includeAudio
    );
    if (runtime.getTypeByName("Image") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.image";
        });
    }

    if (runtime.getTypeByName("Font") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.font";
        });
    }

    if (runtime.getTypeByName("alignment") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.alignment";
        });
    }

    if (runtime.getTypeByName("game.EntityCallback") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.entityCallback";
        });
    }

    if (runtime.getTypeByName("game.SelectPredicate") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.selectPredicate";
        });
    }

    if (runtime.getTypeByName("Scene") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.scene";
        });
    }

    if (runtime.getTypeByName("Color") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.color";
        });
    }

    compiler->registerSources(&context, sources);
    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    BOOST_REQUIRE_MESSAGE(compiled, (error.has_value() ? error->message : "Entity declaration compilation failed"));
    if (includeFont) {
        generated::game::bindImageMembers<Texture>(runtime);
        generated::game::bindGameHubMembers<Game>(runtime);
        bindGameAudioHub(runtime);
        bindGameDebugHubs(runtime);
        bindGameEntityMembers(runtime);
        bindGameMusicHub(runtime);
        bindGameSceneMembers(runtime);
    }

    if (includeAudio) {
        generated::game::bindAudioMembers<AudioObject>(runtime);
    }
}

} // namespace nomad::test
