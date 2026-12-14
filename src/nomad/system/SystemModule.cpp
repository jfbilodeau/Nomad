// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/Module.hpp>

#include <nomad/compiler/Compiler.hpp>

#include <nomad/generated/system/Bindings.hpp>

#include <nomad/script/Runtime.hpp>

#include <nomad/system/SystemFunctions.hpp>

NOMAD_MODULE_EXPORT void configureModule(
    nomad::ModuleContext* context,
    nomad::ModuleCallbacks*
) noexcept(false) {
    using nomad::NomadString;

    if (context->mode == nomad::ModuleMode::Packaging) {

        return;
    }

    nomad::registerSystemPrimitives(&context->tools.getRuntime());
    nomad::generated::system::configureBindings(*context);

    context->tools.getCompiler().registerPhaseHook([context, registered = false](
        nomad::CompilerContext*,
        const nomad::CompilationPhase phase
    ) mutable {
        if (phase != nomad::CompilationPhase::Parse || registered) {

            return;
        }

        auto& runtime = context->tools.getRuntime();
        const auto hubId = runtime.getHubId("system");
        if (hubId.isInvalid()) {
            throw nomad::NomadException("System module requires a script-declared system hub");
        }

        const auto id = runtime.registerHubNativeFunction(
            hubId,
            "exit",
            [&tools = context->tools](nomad::VirtualMachine*) { tools.requestExit(0); },
            {},
            runtime.getVoidType(),
            NomadDoc("Requests orderly application shutdown after the current script invocation.")
        );
        if (id.isInvalid()) {
            throw nomad::NomadException("Failed to register system.exit");
        }

        registered = true;
    });
}
