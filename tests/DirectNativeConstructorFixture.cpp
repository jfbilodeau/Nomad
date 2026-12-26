// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <DirectNativeConstructorFixture.hpp>

#include <nomad/generated/direct-constructor/Bindings.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/Path.hpp>

#include <array>
#include <exception>
#include <iostream>
#include <utility>
#include <vector>

using namespace nomad;

namespace nomad::test {

DirectNativeConstructorFixture::DirectNativeConstructorFixture(const NomadInteger value, NomadString label):
    m_value(value),
    m_label(std::move(label))
{}

DirectNativeConstructorFixture* DirectNativeConstructorFixture::create(VirtualMachine&) {
    return new DirectNativeConstructorFixture(0, "default");
}

#if NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE == 0
DirectNativeConstructorFixture* DirectNativeConstructorFixture::create(
    VirtualMachine& machine,
    const NomadInteger value,
    const NomadString& label
) {
    if (value == -1) {
        return nullptr;
    }

    auto object = DirectNativeConstructorFixtureRef::adopt(new DirectNativeConstructorFixture(value, label));
    if (value == -2) {
        machine.fault("Expected native constructor factory failure");
    }

    return object.detach();
}
#endif

NomadInteger DirectNativeConstructorFixture::getValue(VirtualMachine&) const {
    return m_value;
}

NomadString DirectNativeConstructorFixture::getLabel(VirtualMachine&) const {
    return m_label;
}

void DirectNativeConstructorFixture::setValue(VirtualMachine&, const NomadInteger value) {
    m_value = value;
}

#if NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE != 6 && NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE != 7
NomadInteger DirectNativeConstructorFixture::advance(VirtualMachine&, const NomadInteger amount) {
    m_value += amount;

    return m_value;
}
#endif

} // namespace nomad::test

namespace {

void requireConstructorResult(const bool condition, const NomadString& message) {
    if (!condition) {
        throw NomadException(message);
    }
}

template<typename Function>
void expectConstructorFailure(Function function, const NomadString& expected) {
    try {
        function();
    } catch (const NomadException& error) {
        requireConstructorResult(
            NomadString(error.what()).find(expected) != NomadString::npos,
            "Unexpected constructor failure: " + NomadString(error.what())
        );

        return;
    }

    throw NomadException("Expected constructor failure: " + expected);
}

void runConstructorFixture(const NomadPath& moduleDirectory) {
    using Native = nomad::test::DirectNativeConstructorFixture;
    using Handle = generated::direct_constructor::NativeCounter;
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        auto runtime = Runtime::create();
        VirtualMachine machine(runtime.get());
        using HubInstance = generated::direct_constructor::OwnedCounterHubInstance<Native>;
        auto constructions = 0;
        auto& hub = HubInstance::registerInstance(*runtime, [&] {
            ++constructions;

            return std::unique_ptr<Native>(Native::create(machine));
        });
        requireConstructorResult(&HubInstance::registerInstance(*runtime, [&] {
            ++constructions;

            return std::unique_ptr<Native>{};
        }) == &hub, "Repeated registration changed hub identity");
        requireConstructorResult(constructions == 1, "Repeated registration recreated native state");
        generated::direct_constructor::registerNativeCounterType<Native>(*runtime);
        auto compiler = runtime->createCompiler();
        const auto sources = loadSourceRoots(std::vector{
            SourceRoot{moduleDirectory / "scripts", "direct-constructor"}
        });
        const auto compilation = compileSources(sources, *compiler);
        if (!compilation.succeeded()) {
            NomadString diagnostics;
            for (const auto& diagnostic : compilation.diagnostics) {
                diagnostics += formatDiagnostic(diagnostic) + "\n";
            }

            throw NomadException(diagnostics);
        }

        generated::direct_constructor::bindNativeCounterMembers<Native>(*runtime);
        generated::direct_constructor::bindOwnedCounterHubMembers<Native>(*runtime);
        const auto initializationId = runtime->getContextVariableId("ownedCounter.initializations");
        RuntimeValue initializations;
        runtime->getContextVariableValue(initializationId, initializations);
        requireConstructorResult(
            initializations.getIntegerValue() == 0,
            "Compilation executed hub initialization"
        );
        runtime->initializeScripts();
        runtime->initializeScripts();
        runtime->getContextVariableValue(initializationId, initializations);
        requireConstructorResult(
            initializations.getIntegerValue() == 1,
            "Hub initialization did not execute exactly once"
        );
        const Interpreter hubInterpreter(machine);
        InterpreterContext hubContext(hubInterpreter);
        requireConstructorResult(
            hubInterpreter.execute("ownedCounter.value = 12", hubContext) &&
                hubInterpreter.execute("ownedCounter.advance 3", hubContext),
            "Native hub property or function dispatch failed"
        );
        requireConstructorResult(
            hubContext.getResult()->getValue().getIntegerValue() == 15 &&
                hub.getNative().getValue(machine) == 15,
            "Native hub calls did not share the owned state"
        );
        const auto liveObjects = Runtime::getObjectCount();
        {
            auto value = Handle::create(machine);
            requireConstructorResult(value.getValue(machine) == 0, "Default constructor lost native state");
            requireConstructorResult(value.getLabel(machine) == "default", "Default constructor lost its label");
            requireConstructorResult(
                value.getObject()->getReferenceCount() == 1,
                "Constructor did not transfer ownership"
            );
        }

        const NomadString label("native\0label", 12);
        {
            auto value = Handle::create(machine, 42, label);
            requireConstructorResult(value.getValue(machine) == 42, "Parameterized constructor lost native state");
            requireConstructorResult(value.getLabel(machine) == label, "Constructor did not preserve embedded nulls");
            requireConstructorResult(
                value.getObject()->getReferenceCount() == 1,
                "Constructor retained an extra reference"
            );
        }

        const Interpreter interpreter(machine);
        {
            const std::array arguments{
                InterpreterValue(runtime->getIntegerType(), RuntimeValue{NomadInteger{7}}),
                makeBindingStringValue(*runtime->getStringType(), label)
            };
            const auto result = interpreter.runFunction(runtime->getScriptFunctionId("makeNativeCounter"), arguments);
            Handle value(machine, result.getValue().getObjectValue());
            requireConstructorResult(value.getValue(machine) == 7, "Compiled constructor call lost its argument");
            requireConstructorResult(value.getLabel(machine) == label, "Compiled constructor call lost its label");
        }

        for (const auto value : {NomadInteger{-1}, NomadInteger{-2}}) {
            expectConstructorFailure(
                [&] { (void)Handle::create(machine, value, label); },
                value == -1 ? "constructor returned a null object" : "Expected native constructor factory failure"
            );
            requireConstructorResult(
                Runtime::getObjectCount() == liveObjects,
                "Failed constructor retained an object"
            );
        }

        {
            auto recovered = Handle::create(machine, 9, "recovered");
            requireConstructorResult(recovered.getValue(machine) == 9, "Constructor did not recover after failure");
        }

        const auto hubId = runtime->getHubId("ownedCounter");
        hub.shutdown();
        hub.shutdown();
        requireConstructorResult(runtime->getHub(hubId) == &hub, "Shutdown destroyed registered hub metadata");
        requireConstructorResult(
            !hubInterpreter.execute("ownedCounter.value", hubContext),
            "Native hub call succeeded after shutdown"
        );
        requireConstructorResult(
            hubContext.getFirstError().has_value() &&
                hubContext.getFirstError()->message.find("has no active native implementation") != NomadString::npos,
            "Native hub shutdown did not report an explicit failure"
        );
    }

    requireConstructorResult(Runtime::getObjectCount() == objectsBefore, "Constructor fixture retained native objects");
}

} // namespace

int main(const int argumentCount, char** arguments) {
    try {
        if (argumentCount != 2) {
            throw NomadException("Expected the direct-constructor module directory");
        }

        runConstructorFixture(pathFromUtf8(arguments[1]));

        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}
