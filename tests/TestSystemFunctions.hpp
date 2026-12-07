// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/collections/RegisterArrayType.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/script/Runtime.hpp>

#include <nomad/system/ProjectSession.hpp>
#include <nomad/system/SystemFunctions.hpp>

#include <boost/test/unit_test.hpp>

namespace nomad::test {

inline void configureSystemSources(Compiler& compiler) {
    auto* runtime = compiler.getRuntime();
    if (!runtime->getTypeManager().getParameterizedTypeArgumentCount("Array1")) {
        registerArrayType(runtime);
    }

    const auto modules = resolveModules(getSdkDirectory() / "modules", {"system"});
    compiler.registerSourceRoots(getModuleScriptRoots(modules));
    compiler.registerPhaseHook([runtime, bound = false](CompilerContext*, const CompilationPhase phase) mutable {
        if (phase == CompilationPhase::Parse && !bound) {
            registerSystemHubFunctions(runtime);
            bound = true;
        }
    });
}

inline void configureSystemCompiler(Compiler& compiler) {
    registerSystemPrimitives(compiler.getRuntime());
    configureSystemSources(compiler);
}

inline void compileSystemFunctions(Runtime& runtime) {
    auto compiler = runtime.createCompiler();
    configureSystemCompiler(*compiler);
    CompilerContext context(compiler.get());
    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    BOOST_REQUIRE_MESSAGE(compiled, (error ? formatDiagnostic(*error) : "System function compilation failed"));
}

} // namespace nomad::test
