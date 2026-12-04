// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/script/Runtime.hpp>

#include <nomad/system/SystemFunctions.hpp>

#include <boost/test/unit_test.hpp>

namespace nomad::test {

inline void compileSystemFunctions(Runtime& runtime) {
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    registerSystemFunctions(&context);
    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    BOOST_REQUIRE_MESSAGE(compiled, (error ? formatDiagnostic(*error) : "System function compilation failed"));
}

} // namespace nomad::test
