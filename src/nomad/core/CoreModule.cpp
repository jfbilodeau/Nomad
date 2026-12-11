// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/core/CoreModule.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>

#include <nomad/core/Bindings.hpp>
#include <nomad/core/CoreSource.hpp>

#include <nomad/script/NativeString.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

void registerCoreModule(Runtime& runtime) {
    if (runtime.m_coreModuleRegistered) {
        return;
    }

    if (runtime.getTypeByName(STRING_TYPE_NAME) != nullptr) {
        throw NomadException("Core bootstrap requires Runtime::createForBootstrap()");
    }

    auto compiler = runtime.createCompiler();
    const SourceBatch sources{{{
        "$core.string",
        {"core:string.nomad", detail::coreStringSource},
        "core",
        "string.nomad"
    }}, {}};
    const auto compilation = compileSources(sources, *compiler, CompilationTarget::Analysis);
    if (!compilation.succeeded()) {
        NomadString message = "Built-in core compilation failed";
        for (const auto& diagnostic : compilation.diagnostics) {
            message += "\n" + formatDiagnostic(diagnostic);
        }

        throw NomadException(message);
    }

    runtime.initializeStringMembers();
    generated::core::bindForeignImplementations(runtime);
    generated::core::registerBindings(runtime);
    runtime.m_coreModuleRegistered = true;
}

namespace generated::core {

NomadInteger stringForeignImplementation::getLength(VirtualMachine& machine, const StringBinding& receiver) {
    const auto* value = dynamic_cast<const NomadStringObject*>(receiver.getObject());
    if (value == nullptr) {
        throw NomadException("Core string binding requires a native string value");
    }

    return getStringLength(machine, value->getString());
}

} // namespace generated::core

} // namespace nomad
