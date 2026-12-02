// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/game/GameBindings.hpp>

#include <nomad/script/Runtime.hpp>

#include <nomad/system/ProjectSession.hpp>

#include <boost/test/unit_test.hpp>

#include <vector>

namespace nomad::test {

inline SourceBatch loadGameEntitySources() {
    auto sources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    std::erase_if(sources.sources, [](const ScriptSource& source) {
        return source.scriptName != "$game.entity";
    });

    return sources;
}

inline void compileGameEntity(Runtime& runtime) {
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, loadGameEntitySources());
    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    BOOST_REQUIRE_MESSAGE(compiled, (error.has_value() ? error->message : "Entity declaration compilation failed"));
    bindEntityProperties(runtime);
}

} // namespace nomad::test
