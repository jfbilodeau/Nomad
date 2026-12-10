// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/script/Runtime.hpp>

#include <nomad/system/ProjectSession.hpp>

#include <boost/test/unit_test.hpp>

#include <vector>

namespace nomad::test {

inline SourceBatch loadGameGeometrySources() {
    const std::vector roots{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    };
    auto sources = loadSourceRoots(roots);
    std::erase_if(sources.sources, [](const ScriptSource& source) {
        return
            source.scriptName != "$game.point" &&
            source.scriptName != "$game.pointF" &&
            source.scriptName != "$game.rectangle" &&
            source.scriptName != "$game.rectangleF";
    });

    return sources;
}

inline void compileGameGeometry(Runtime& runtime) {
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, loadGameGeometrySources());
    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    const auto diagnostic = error.has_value() ? error->message : "Game geometry compilation failed";
    BOOST_REQUIRE_MESSAGE(compiled, diagnostic);
}

} // namespace nomad::test
