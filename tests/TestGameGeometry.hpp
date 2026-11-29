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

inline void compileGameGeometry(Runtime& runtime) {
    const std::vector roots{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    };
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, loadSourceRoots(roots));
    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    const auto diagnostic = error.has_value() ? error->message : "Game geometry compilation failed";
    BOOST_REQUIRE_MESSAGE(compiled, diagnostic);
}

} // namespace nomad::test
