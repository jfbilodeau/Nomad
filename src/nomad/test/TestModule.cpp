// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/Module.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

NOMAD_MODULE_EXPORT void registerModule(
    nomad::ModuleContext* context,
    nomad::ModuleCallbacks* callbacks
) noexcept(false) {
    if (context->mode != nomad::ModuleMode::Application) {
        return;
    }

    callbacks->run = [context] {
        const auto* function = context->runtime->getScriptFunction(
            context->runtime->getScriptFunctionId("test.run")
        );
        if (
            context->virtualMachine == nullptr ||
            function == nullptr ||
            !function->isCompiled() ||
            function->getParameterCount() != 0 ||
            function->getReturnType() != context->runtime->getIntegerType()
        ) {
            throw nomad::NomadException("Test module requires a compiled test.run returning int");
        }

        const auto result = nomad::Interpreter(*context->virtualMachine).runFunction(function->getId(), {});

        return static_cast<int>(result.getValue().getIntegerValue());
    };
}
