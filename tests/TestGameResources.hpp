// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/game/GameBindings.hpp>

#include <nomad/script/Runtime.hpp>

#include <nomad/system/ProjectSession.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <vector>

namespace nomad::test {

inline SourceBatch loadGameResourceSources() {
    auto sources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    std::erase_if(sources.sources, [](const ScriptSource& source) {
        return
            source.scriptName == "$game.body" ||
            source.scriptName == "$game.entity" ||
            source.scriptName == "$game.point" ||
            source.scriptName == "$game.pointF" ||
            source.scriptName == "$game.rectangle" ||
            source.scriptName == "$game.rectangleF";
    });

    return sources;
}

inline void compileGameResources(Runtime& runtime) {
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    auto sources = loadGameResourceSources();
    if (runtime.getTypeByName("Font") != nullptr) {
        std::erase_if(sources.sources, [](const ScriptSource& source) {
            return source.scriptName == "$game.font";
        });
    }

    if (runtime.getTypeByName("Audio") != nullptr) {
        std::erase_if(sources.sources, [](const ScriptSource& source) {
            return source.scriptName == "$game.audio";
        });
    }

    if (runtime.getTypeByName("Image") != nullptr) {
        std::erase_if(sources.sources, [](const ScriptSource& source) {
            return source.scriptName == "$game.image";
        });
    }

    if (runtime.getTypeByName("Color") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.color";
        });
    }

    if (runtime.getNativeFunction("game.loadFont") != nullptr) {
        std::erase_if(sources.sources, [](const ScriptSource& source) {
            return source.scriptName == "$game.game";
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

    if (runtime.getTypeByName("game.SceneCallback") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.sceneCallback";
        });
    }

    if (runtime.getTypeByName("game.Scene") != nullptr) {
        std::erase_if(sources.sources, [](const auto& source) {
            return source.scriptName == "$game.scene";
        });
    }

    compiler->registerSources(&context, sources);
    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    BOOST_REQUIRE_MESSAGE(compiled, (error ? formatDiagnostic(*error) : "Game resource compilation failed"));
    bindGameTypes(runtime);
}

} // namespace nomad::test
