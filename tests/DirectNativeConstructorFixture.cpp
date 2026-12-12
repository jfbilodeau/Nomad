// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <DirectNativeConstructorFixture.hpp>

#if defined(NOMAD_DIRECT_CONSTRUCTOR_GENERATOR)
#include <nomad/modules/BindingGenerator.hpp>

#include <nomad/system/Path.hpp>

#include <filesystem>
#include <fstream>
#else
#include <nomad/generated/direct-constructor/Bindings.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <array>
#endif

#include <exception>
#include <iostream>
#include <utility>

using namespace nomad;

#if defined(NOMAD_DIRECT_CONSTRUCTOR_GENERATOR)

int main(const int argumentCount, char** arguments) {
    try {
        if (argumentCount != 2) {
            throw NomadException("Expected a direct-constructor output directory");
        }

        BindingWrapperType type{
            "NativeCounter", BindingTypeKind::Class, {},
            {{"value", "int", true, false}, {"label", "string", true, false}}, {},
            {{}, {{"value", "int"}, {"label", "string"}}}
        };
        type.foreignProperties = type.properties;
        type.foreignConstructors = type.constructors;
        type.nativeBacked = true;
        const BindingModel model{"direct-constructor", {}, {}, {std::move(type)}};
        const auto directory = pathFromUtf8(arguments[1]);
        for (const auto& output : renderModuleBindings(model)) {
            const auto path = directory / output.path;
            std::filesystem::create_directories(path.parent_path());
            std::ofstream file(path, std::ios::binary);
            file << output.content;
            file.close();
            if (!file) {
                throw NomadException("Cannot write direct-constructor fixture: " + pathToUtf8(path));
            }
        }

        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}

#else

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

void runConstructorFixture() {
    using Native = nomad::test::DirectNativeConstructorFixture;
    using Handle = generated::direct_constructor::NativeCounter;
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        auto runtime = Runtime::create();
        generated::direct_constructor::registerNativeCounterType<Native>(*runtime);
        auto compiler = runtime->createCompiler();
        const auto compilation = compileSources({{{"direct", {"direct.nomad",
            "foreign class NativeCounter\n"
            "foreign init\nforeign init value:int label:string\n"
            "foreign prop value:int\nforeign prop label:string\nend\n"
            "fun makeNativeCounter value:int label:string\n"
            "return new NativeCounter value label\nend\n"
        }}}, {}}, *compiler);
        if (!compilation.succeeded()) {
            NomadString diagnostics;
            for (const auto& diagnostic : compilation.diagnostics) {
                diagnostics += formatDiagnostic(diagnostic) + "\n";
            }

            throw NomadException(diagnostics);
        }

        generated::direct_constructor::bindNativeCounterMembers<Native>(*runtime);
        runtime->initializeScripts();
        VirtualMachine machine(runtime.get());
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
    }

    requireConstructorResult(Runtime::getObjectCount() == objectsBefore, "Constructor fixture retained native objects");
}

} // namespace

int main() {
    try {
        runConstructorFixture();

        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';

        return 1;
    }
}

#endif
