// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/Module.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/NomadConfiguration.hpp>

#include <vector>

NOMAD_MODULE_EXPORT void configureModule(
    nomad::ModuleContext* context,
    nomad::ModuleCallbacks* callbacks
) noexcept(false) {
    if (!nomad::isExecutionMode(context->mode)) {
        return;
    }

    callbacks->run = [context](nomad::VirtualMachine& machine) {
        auto& runtime = context->tools.getRuntime();
        const auto selected = context->mode == nomad::ModuleMode::Test;
        const auto* stringType = runtime.getStringType();
        const auto resolution = runtime.resolveFunction(
            "test.run",
            selected ? std::vector<const nomad::Type*>{stringType, stringType} :
                std::vector<const nomad::Type*>{}
        );
        const auto* function = runtime.getScriptFunction(
            resolution.id
        );
        if (
            !resolution.isResolved() ||
            function == nullptr ||
            !function->isCompiled() ||
            function->getReturnType() != runtime.getIntegerType()
        ) {
            throw nomad::NomadException("Test module requires a compiled test.run returning int");
        }

        std::vector<nomad::InterpreterValue> arguments;
        if (selected) {
            const auto owner = context->configuration->getString("module.name").value_or("");
            const auto prefix = owner.empty() ? "$tests." : "$" + owner + ".$tests.";
            arguments.push_back(nomad::makeBindingStringValue(*stringType, owner));
            arguments.push_back(nomad::makeBindingStringValue(*stringType, prefix));
        }

        const auto result = nomad::Interpreter(machine).runFunction(function->getId(), arguments);

        return static_cast<int>(result.getValue().getIntegerValue());
    };
}
