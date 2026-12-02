// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/generated/foreign-fixture/Bindings.hpp>
#include <nomad/generated/wrapper-fixture/Bindings.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/modules/HubWrapper.hpp>
#include <nomad/modules/ScriptBindings.hpp>

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/Path.hpp>

#include <NativeCounterObject.hpp>

#include <boost/test/unit_test.hpp>

#include <optional>
#include <type_traits>
#include <vector>

using namespace nomad;
using namespace nomad::generated::wrapper_fixture;
using namespace nomad::generated::foreign_fixture;

namespace {

void compileWrapperFixture(Runtime& runtime) {
    auto compiler = runtime.createCompiler();
    const std::vector roots{
        SourceRoot{pathFromUtf8(NOMAD_TEST_WRAPPER_MODULE_DIRECTORY) / "scripts", "wrapper-fixture"}
    };
    const auto result = compileSources(loadSourceRoots(roots), *compiler);
    NomadString diagnostics;
    for (const auto& diagnostic : result.diagnostics) {
        diagnostics += formatDiagnostic(diagnostic) + "\n";
    }
    BOOST_REQUIRE_MESSAGE(result.succeeded(), diagnostics);
}

void compileForeignFixture(Runtime& runtime, const NomadString& userSource = {}) {
    auto compiler = runtime.createCompiler();
    auto sources = loadSourceRoots(std::vector{
        SourceRoot{pathFromUtf8(NOMAD_TEST_FOREIGN_MODULE_DIRECTORY) / "scripts", "foreign-fixture"}
    });
    if (!userSource.empty()) {
        sources.sources.push_back({"main", {"main.nomad", userSource}});
    }

    const auto result = compileSources(sources, *compiler);
    NomadString diagnostics;
    for (const auto& diagnostic : result.diagnostics) {
        diagnostics += formatDiagnostic(diagnostic) + "\n";
    }

    BOOST_REQUIRE_MESSAGE(result.succeeded(), diagnostics);
}

void bindForeignFixture(ScriptBindings& bindings, const Interpreter& interpreter, NomadInteger& current) {
    using Receiver = nomad::test::NativeCounterObject;
    foreignApi_CounterForeignBindings::bindConstructor<Receiver>(bindings, [](const NomadInteger initial) {
        return new Receiver(initial);
    });
    foreignApi_CounterForeignBindings::bindGetValue<Receiver>(bindings, [](const Receiver& receiver) {
        return receiver.getValue();
    });
    foreignApi_CounterForeignBindings::bindSetValue<Receiver>(bindings, [](Receiver& receiver, const NomadInteger value) {
        receiver.setValue(value);
    });
    foreignApi_CounterForeignBindings::bindAdvance<Receiver>(bindings, [](Receiver& receiver, const NomadInteger amount) {
        return receiver.advance(amount);
    });
    foreignApi_CounterForeignBindings::bindAppend<Receiver>(bindings, [](Receiver&, const NomadString& suffix) {
        return NomadString("prefix\0", 7) + suffix;
    });
    foreignApi_CounterForeignBindings::bindApply<Receiver>(
        bindings,
        [&interpreter](Receiver&, const foreignApi_Measure& operation, const NomadInteger value) {
            return operation.invoke(interpreter, value);
        }
    );
    foreignApi_CounterForeignBindings::bindReset<Receiver>(bindings, [](Receiver& receiver, const NomadInteger amount) {
        receiver.setValue(amount);
    });
    foreignApiForeignBindings::bindEcho(bindings, [](const NomadInteger value) {
        return value;
    });
    foreignApiForeignBindings::bindEcho(bindings, [](const NomadString& value) {
        return value;
    });
    foreignApiForeignBindings::bindEchoMode(bindings, [](const foreignApi_Mode value) {
        return value;
    });
    foreignApiForeignBindings::bindEchoData(bindings,
        [](const foreignApi_Data& value, const NomadInteger tail) {
            auto result = value;
            result.setNumber(tail);

            return result;
        });
    foreignApiForeignBindings::bindEchoChild(bindings, [](const foreignApi_Child& value) {
        return value;
    });
    foreignApiForeignBindings::bindEchoConfiguration(bindings, [&bindings](const foreignApi_Configuration& value) {
        return foreignApi_Configuration(bindings, value.nomad::ScriptBindingObject::getObject());
    });
    foreignApiForeignBindings::bindEchoDelegate(bindings, [](const foreignApi_Measure& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoTextDelegate(bindings, [](const foreignApi_TextTransform& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoDataDelegate(bindings, [](const foreignApi_DataTransform& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoEmptyDelegate(bindings, [](const foreignApi_EmptyTransform& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoAction(bindings, [](const foreignApi_Action& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoHigherOrder(bindings, [](const foreignApi_HigherOrder& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindGetCurrent(bindings, [&current] { return current; });
    foreignApiForeignBindings::bindSetCurrent(bindings, [&current](const NomadInteger value) { current = value; });
    foreignApiForeignBindings::bindGetSnapshot(bindings, [&bindings, &interpreter] {
        return foreignApi_Data::create(bindings, interpreter, 13, NomadString("snapshot\0value", 14));
    });
}

template<typename Wrapper>
concept HasReadOnlySetter = requires(Wrapper& wrapper) {
    wrapper.setReadOnly(NomadInteger{1});
};

template<typename Wrapper>
concept HasDoubledSetter = requires(Wrapper& wrapper) {
    wrapper.setDoubled(NomadInteger{1});
};

static_assert(!HasReadOnlySetter<adaptersHub>);
static_assert(!HasDoubledSetter<adapters_Data>);
static_assert(std::is_same_v<decltype(std::declval<const adaptersHub&>().getOwner()), adapters_Owner>);

template<typename Function>
concept CanBindForeignAdvance = requires(ScriptBindings& bindings, Function function) {
    foreignApi_CounterForeignBindings::bindAdvance<nomad::test::NativeCounterObject>(bindings, function);
};

static_assert(CanBindForeignAdvance<decltype([](nomad::test::NativeCounterObject&, NomadInteger) {
    return NomadInteger{1};
})>);
static_assert(!CanBindForeignAdvance<decltype([](nomad::test::NativeCounterObject&, int) {
    return NomadInteger{1};
})>);
static_assert(!CanBindForeignAdvance<decltype([](nomad::test::NativeCounterObject&, NomadInteger) {
    return 1;
})>);
template<typename Wrapper>
concept HasValueSetter = requires(Wrapper& wrapper) {
    wrapper.setValue(NomadInteger{1});
};

static_assert(!HasValueSetter<foreignApi_Counter>);

template<typename Function>
concept CanBindForeignDelegate = requires(ScriptBindings& bindings, Function function) {
    foreignApiForeignBindings::bindEchoDelegate(bindings, function);
};

static_assert(CanBindForeignDelegate<decltype([](const foreignApi_Measure& operation) {
    return operation;
})>);
static_assert(!CanBindForeignDelegate<decltype([](const ClosureRef& operation) {
    return operation;
})>);
static_assert(!CanBindForeignDelegate<decltype([](const foreignApi_Equivalent& operation) {
    return operation;
})>);
static_assert(sizeof(adapters_Child) == sizeof(NomadObjectRef));
static_assert(sizeof(adapters_Data) == 2 * sizeof(RuntimeValue));
static_assert(std::is_standard_layout_v<adapters_Data>);
static_assert(!std::is_trivially_copyable_v<adapters_Data>);

} // namespace

BOOST_AUTO_TEST_SUITE(script_bindings)

BOOST_AUTO_TEST_CASE(script_objects_own_native_resources_through_existing_foreign_constructors) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = NomadObject::getLiveObjectCount();
    {
        Runtime runtime;
        compileForeignFixture(
            runtime,
            "class ResourceOwner\n"
            "init initial:int\nthis.resource = foreignApi.Counter.make initial\nend\n"
            "fun advance amount:int\nreturn this.resource.advance amount\nend\n"
            "prop value this.resource.value\nend\n"
            "owner = new ResourceOwner 7\nalias = owner\n"
            "result = alias.advance 4\nassert result == 11\nassert owner.value == 11\nreturn owner"
        );
        ScriptBindings bindings(runtime);
        VirtualMachine machine(&runtime);
        const Interpreter interpreter(machine);
        auto current = NomadInteger{0};
        bindForeignFixture(bindings, interpreter, current);
        runtime.initializeScripts();
        const auto initializedObjects = NomadObject::getLiveObjectCount();
        {
            const auto owner = interpreter.runFunction(runtime.getScriptFunctionId("main"), {});
            const auto* object = owner.getValue().getObjectValue()->asScriptObject();
            BOOST_REQUIRE(object != nullptr);
            const auto* type = object->getClassType();
            const auto* field = type->getVariable("resource");
            BOOST_REQUIRE(field != nullptr);
            const auto* resource = object->getField(type->getFieldIndex(field->getId()))
                .asObject<nomad::test::NativeCounterObject>();
            BOOST_REQUIRE(resource != nullptr);
            BOOST_TEST(resource->getValue() == 11);
            BOOST_TEST(NomadObject::getLiveObjectCount() == initializedObjects + 2);
        }

        BOOST_TEST(NomadObject::getLiveObjectCount() == initializedObjects);
    }

    BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(generated_delegate_bindings_retain_capture_identity_and_invoke_typed_values) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = NomadObject::getLiveObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    {
        Runtime runtime;
        compileForeignFixture(runtime);
        ScriptBindings bindings(runtime);
        VirtualMachine machine(&runtime);
        const Interpreter interpreter(machine);
        auto current = NomadInteger{0};
        bindForeignFixture(bindings, interpreter, current);
        std::optional<foreignApi_Measure> retained;
        foreignApiForeignBindings::bindEchoDelegate(bindings, [&retained](const foreignApi_Measure& operation) {
            retained = operation;

            return operation;
        });
        runtime.initializeScripts();
        foreignApiHub hub(bindings, interpreter);
        auto operation = hub.makeMeasure(17);
        auto echoed = hub.echoDelegate(operation);
        BOOST_REQUIRE(retained.has_value());
        BOOST_TEST(echoed.getClosure().get() == operation.getClosure().get());
        BOOST_TEST(retained->getClosure().get() == operation.getClosure().get());
        auto holder = foreignApi_DelegateHolder::create(bindings, interpreter, echoed);
        operation = foreignApi_Measure(bindings);
        echoed = foreignApi_Measure(bindings);
        auto secondMachine = runtime.createVirtualMachine();
        const Interpreter secondInterpreter(*secondMachine);
        BOOST_TEST(retained->invoke(secondInterpreter, 25) == 42);
        BOOST_TEST(holder.getOperation(bindings).invoke(interpreter, 26) == 43);
        holder.setCallback(bindings, interpreter, hub.makeMeasure(5));
        BOOST_TEST(holder.getCallback(bindings, interpreter).invoke(interpreter, 4) == 9);
        auto counter = foreignApi_Counter::make(bindings, interpreter, 0);
        BOOST_TEST(counter.apply(bindings, interpreter, *retained, 3) == 20);
        const auto text = NomadString("pre\0fix", 7);
        auto transformText = hub.echoTextDelegate(hub.makeText(text));
        BOOST_TEST(transformText.invoke(interpreter, NomadString("a\0b", 3)) == NomadString("a\0b", 3));
        BOOST_TEST(transformText.invoke(interpreter, "") == text);
        auto transformData = hub.echoDataDelegate(hub.makeData(2));
        auto data = foreignApi_Data::create(bindings, interpreter, 7, text);
        auto result = transformData.invoke(interpreter, data);
        BOOST_TEST(data.getNumber() == 7);
        BOOST_TEST(result.getNumber() == 9);
        BOOST_TEST(result.getLabel() == text);
        auto transformEmpty = hub.echoEmptyDelegate(hub.makeEmpty());
        auto empty = foreignApi_Empty::create(bindings, interpreter);
        auto emptyResult = transformEmpty.invoke(interpreter, empty);
        BOOST_TEST(emptyResult.getStorage().empty());
        auto child = foreignApi_Child::create(bindings, interpreter, "before");
        auto action = hub.echoAction(hub.makeAction(child));
        action.invoke(interpreter);
        BOOST_TEST(child.getLabel(bindings) == "invoked");
        auto higherOrder = hub.echoHigherOrder(hub.makeHigherOrder());
        const auto nested = higherOrder.invoke(interpreter, *retained);
        BOOST_TEST(nested.getClosure().get() == retained->getClosure().get());
        BOOST_TEST(nested.invoke(interpreter, 1) == 18);
        foreignApi_Equivalent compatible(bindings, retained->getValue());
        BOOST_TEST(compatible.getClosure().get() == retained->getClosure().get());
        BOOST_TEST(compatible.invoke(interpreter, 2) == 19);
        const foreignApi_Recursive recursive(bindings);
        BOOST_TEST(recursive.getClosure().get() == nullptr);
    }

    BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(generated_delegate_bindings_preserve_unbound_values_and_reject_wrong_runtimes_or_signatures) {
    Runtime runtime;
    compileForeignFixture(runtime);
    ScriptBindings bindings(runtime);
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    auto current = NomadInteger{0};
    bindForeignFixture(bindings, interpreter, current);
    runtime.initializeScripts();
    foreignApiHub hub(bindings, interpreter);
    const foreignApi_Measure unbound(bindings);
    const auto echoed = hub.echoDelegate(unbound);
    BOOST_TEST(echoed.getClosure().get() == nullptr);
    BOOST_CHECK_THROW(static_cast<void>(echoed.invoke(interpreter, 1)), NomadException);
    auto holder = foreignApi_DelegateHolder::create(bindings, interpreter);
    BOOST_TEST(holder.getOperation(bindings).getClosure().get() == nullptr);
    RuntimeValue emptyValue;
    runtime.getConstantValue(runtime.getConstantId("foreignApi.Measure.empty"), emptyValue);
    const foreignApi_Measure empty(bindings, ClosureRef(emptyValue.asObject<Closure>()));
    BOOST_TEST(hub.echoDelegate(empty).getClosure().get() == empty.getClosure().get());
    holder.setOperation(bindings, empty);
    BOOST_TEST(holder.getOperation(bindings).getClosure().get() == empty.getClosure().get());
    BOOST_CHECK_THROW(static_cast<void>(empty.invoke(interpreter, 1)), NomadException);
    auto operation = hub.makeMeasure(5);
    auto wrongSignature = hub.makeText("prefix");
    BOOST_CHECK_THROW(
        (void)foreignApi_Measure(bindings, wrongSignature.getClosure()), NomadException
    );
    BOOST_CHECK_THROW(
        (void)foreignApi_Measure(bindings, wrongSignature.getValue()), NomadException
    );
    const auto unrelated = NomadObjectRef::adopt(new NomadObject);
    RuntimeValue object;
    object.setObjectValue(unrelated.get());
    const InterpreterValue invalid(runtime.getTypeByName("foreignApi.Measure"), object);
    BOOST_CHECK_THROW((void)foreignApi_Measure(bindings, invalid), NomadException);
    Runtime foreignRuntime;
    compileForeignFixture(foreignRuntime);
    ScriptBindings foreignBindings(foreignRuntime);
    VirtualMachine foreignMachine(&foreignRuntime);
    const Interpreter foreignInterpreter(foreignMachine);
    auto foreignCurrent = NomadInteger{0};
    bindForeignFixture(foreignBindings, foreignInterpreter, foreignCurrent);
    foreignRuntime.initializeScripts();
    RuntimeValue foreignEmptyValue;
    foreignRuntime.getConstantValue(
        foreignRuntime.getConstantId("foreignApi.Measure.empty"), foreignEmptyValue
    );
    BOOST_CHECK_THROW(
        (void)foreignApi_Measure(bindings, ClosureRef(foreignEmptyValue.asObject<Closure>())),
        NomadException
    );
    foreignApiHub foreignHub(foreignBindings, foreignInterpreter);
    auto foreign = foreignHub.makeMeasure(7);
    BOOST_CHECK_THROW((void)foreignApi_Measure(bindings, foreign.getClosure()), NomadException);
    BOOST_CHECK_THROW((void)foreignApi_Measure(bindings, foreign.getValue()), NomadException);
    BOOST_CHECK_THROW(static_cast<void>(operation.invoke(foreignInterpreter, 1)), NomadException);
    BOOST_CHECK_THROW(static_cast<void>(hub.echoDelegate(foreign)), std::invalid_argument);
    foreignApiForeignBindings::bindEchoDelegate(bindings, [&foreign](const foreignApi_Measure&) {
        return foreign;
    });
    BOOST_CHECK_THROW(static_cast<void>(hub.echoDelegate(operation)), NomadException);
}

BOOST_AUTO_TEST_CASE(generated_delegate_invocation_propagates_failures_without_losing_retained_state) {
    Runtime runtime;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "failGeneratedDelegate",
        [](VirtualMachine*) {
            throw NomadException("Expected generated delegate failure");
        },
        {},
        runtime.getStringType(),
        ""
    ).isValid());
    compileForeignFixture(
        runtime,
        "prefix = \"captured\"\nreturn foreignApi.keepText fun value\n"
        "assert prefix.length == 8\nreturn failGeneratedDelegate\nend"
    );
    ScriptBindings bindings(runtime);
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    auto current = NomadInteger{0};
    bindForeignFixture(bindings, interpreter, current);
    runtime.initializeScripts();
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("main"), {});
    const foreignApi_TextTransform operation(bindings, value);
    const auto objectsBefore = NomadObject::getLiveObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto referencesBefore = operation.getClosure()->getReferenceCount();
    for (auto attempt = 0; attempt < 3; ++attempt) {
        BOOST_CHECK_EXCEPTION(
            static_cast<void>(operation.invoke(interpreter, "input")),
            NomadException,
            [](const NomadException& exception) {
                return NomadString{exception.what()} == "Expected generated delegate failure";
            }
        );
        BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
        BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
        BOOST_TEST(operation.getClosure()->getReferenceCount() == referencesBefore);
    }
}

BOOST_AUTO_TEST_CASE(generated_foreign_bindings_execute_private_construction_and_typed_values) {
    const auto objectsBefore = NomadObject::getLiveObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    {
        Runtime runtime;
        compileForeignFixture(runtime,
            "counter = foreignApi.Counter.make 7\n"
            "assert (counter.advance 3) == 10\ncounter.replace 12\nassert counter.doubled == 24\n"
            "counter.clear 4\nassert counter.value == 4\n"
            "assert (foreignApi.echo 19) == 19\n"
            "foreignApi.replaceCurrent 8\nassert foreignApi.current == 8\nreturn counter.value\n"
        );
        ScriptBindings bindings(runtime);
        VirtualMachine machine(&runtime);
        const Interpreter interpreter(machine);
        auto current = NomadInteger{3};
        BOOST_CHECK_THROW(runtime.initializeScripts(), NomadException);
        bindForeignFixture(bindings, interpreter, current);
        runtime.initializeScripts();
        RuntimeValue result;
        machine.executeFunction(runtime.getScriptFunctionId("main"), {}, result);
        BOOST_TEST(result.getIntegerValue() == 4);
        const auto& adapter = foreignApi_CounterForeignBindings::bind(bindings);
        BOOST_TEST(&adapter == &foreignApi_CounterForeignBindings::bind(bindings));
        auto counter = foreignApi_Counter::make(bindings, interpreter, 5);
        BOOST_TEST(counter.getValue(bindings, interpreter) == 5);
        const auto embedded = NomadString("text\0tail", 9);
        BOOST_TEST(counter.append(bindings, machine, embedded) == NomadString("prefix\0", 7) + embedded);
        foreignApiHub hub(bindings, interpreter);
        BOOST_TEST(hub.echo(embedded) == embedded);
        BOOST_CHECK(hub.echoMode(foreignApi_ModeFromInteger(-9)) == foreignApi_ModeFromInteger(-9));
        auto data = foreignApi_Data::create(bindings, interpreter, 2, embedded);
        auto copied = hub.echoData(data, 42);
        BOOST_TEST(data.getNumber() == 2);
        BOOST_TEST(copied.getNumber() == 42);
        BOOST_TEST(copied.getLabel() == embedded);
        auto snapshot = hub.getSnapshot();
        BOOST_TEST(snapshot.getNumber() == 13);
        BOOST_TEST(snapshot.getLabel() == NomadString("snapshot\0value", 14));
        auto child = foreignApi_Child::create(bindings, interpreter, embedded);
        auto alias = hub.echoChild(child);
        alias.setLabel(bindings, "shared");
        BOOST_TEST(child.getLabel(bindings) == "shared");
        auto configuration = foreignApi_Configuration::create(bindings, machine);
        auto sameConfiguration = hub.echoConfiguration(configuration);
        sameConfiguration.setValue(19);
        BOOST_TEST(configuration.getValue() == 19);
    }

    BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(generated_foreign_bindings_reject_empty_callbacks_stale_targets_and_cross_runtime_results) {
    Runtime runtime;
    compileForeignFixture(runtime);
    ScriptBindings bindings(runtime);
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    auto current = NomadInteger{0};
    using Receiver = nomad::test::NativeCounterObject;
    std::function<NomadInteger(Receiver&, NomadInteger)> empty;
    BOOST_CHECK_THROW(foreignApi_CounterForeignBindings::bindAdvance<Receiver>(bindings, empty), NomadException);
    NomadInteger (*nullFunction)(NomadInteger) = nullptr;
    BOOST_CHECK_THROW(foreignApiForeignBindings::bindEcho(bindings, nullFunction), NomadException);
    bindForeignFixture(bindings, interpreter, current);
    runtime.initializeScripts();
    foreignApiForeignBindings::bindEcho(bindings, [calls = NomadInteger{0}](const NomadInteger value) mutable {
        return value + ++calls;
    });
    foreignApiHub hub(bindings, interpreter);
    BOOST_TEST(hub.echo(NomadInteger{3}) == 4);
    BOOST_TEST(hub.echo(NomadInteger{3}) == 5);

    Runtime other;
    compileForeignFixture(other);
    ScriptBindings otherBindings(other);
    VirtualMachine otherMachine(&other);
    const Interpreter otherInterpreter(otherMachine);
    foreignApiForeignBindings::bindEchoData(bindings,
        [&otherBindings, &otherInterpreter](const foreignApi_Data&, NomadInteger) {
            return foreignApi_Data::create(otherBindings, otherInterpreter, 1, "wrong runtime");
        });
    auto data = foreignApi_Data::create(bindings, interpreter, 1, "local");
    const auto copiedData = hub.echoData(data, 2);
    BOOST_TEST(copiedData.getLabel() == "wrong runtime");
    BOOST_TEST(data.getLabel() == "local");
    foreignApiForeignBindings::bindEchoChild(bindings,
        [&otherBindings, &otherInterpreter](const foreignApi_Child&) {
            return foreignApi_Child::create(otherBindings, otherInterpreter, "foreign object");
        });
    const auto localChild = foreignApi_Child::create(bindings, interpreter, "local");
    BOOST_CHECK_THROW((void)hub.echoChild(localChild), NomadException);

    Runtime stale;
    auto compiler = stale.createCompiler();
    auto sources = loadSourceRoots(std::vector{
        SourceRoot{pathFromUtf8(NOMAD_TEST_FOREIGN_MODULE_DIRECTORY) / "scripts", "foreign-fixture"}
    });
    auto& source = sources.sources.front().source.text;
    const auto position = source.find("private foreign init initial:int");
    BOOST_REQUIRE(position != NomadString::npos);
    source.replace(position, NomadString("private foreign init initial:int").size(), "private init initial:int\nend");
    const auto compiled = compileSources(sources, *compiler);
    BOOST_REQUIRE(compiled.succeeded());
    ScriptBindings staleBindings(stale);
    BOOST_CHECK_THROW(foreignApi_CounterForeignBindings::bindConstructor<Receiver>(
        staleBindings, [](NomadInteger value) { return new Receiver(value); }
    ), NomadException);
}

BOOST_AUTO_TEST_CASE(generated_configuration_values_keep_legacy_references_and_runtime_identity) {
    Runtime runtime;
    compileWrapperFixture(runtime);
    runtime.initializeScripts();
    ScriptBindings bindings(runtime);
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    auto configuration = adapters_Configuration::create(bindings, machine);
    configuration.setValue(12);
    auto owner = adapters_Owner::create(bindings, interpreter, 1);
    owner.setConfiguration(bindings, configuration);
    auto field = owner.getConfiguration(bindings);
    field.setValue(15);
    BOOST_TEST(configuration.getValue() == 15);
    auto property = owner.getSettings(bindings, interpreter);
    owner.setSettings(bindings, interpreter, property);
    auto returned = owner.takeConfiguration(bindings, machine, configuration);
    returned.setValue(18);
    BOOST_TEST(owner.getConfiguration(bindings).getValue() == 18);
    adaptersHub hub(bindings, interpreter);
    BOOST_TEST(hub.acceptConfiguration(configuration).getValue() == 18);

    Runtime other;
    compileWrapperFixture(other);
    ScriptBindings otherBindings(other);
    VirtualMachine otherMachine(&other);
    auto incompatible = adapters_Configuration::create(otherBindings, otherMachine);
    BOOST_CHECK_THROW(owner.setConfiguration(bindings, incompatible), NomadException);
}

BOOST_AUTO_TEST_CASE(generated_wrappers_marshal_methods_properties_references_and_struct_values) {
    const auto objectsBefore = NomadObject::getLiveObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    {
        Runtime runtime;
        compileWrapperFixture(runtime);
        runtime.initializeScripts();
        ScriptBindings bindings(runtime);
        VirtualMachine machine(&runtime);
        const Interpreter interpreter(machine);
        auto owner = adapters_Owner::create(bindings, interpreter, 7);
        BOOST_TEST(owner.add(bindings, interpreter, NomadInteger{3}) == 10);
        BOOST_TEST(owner.add(bindings, machine, NomadString{"!"}) == "initial!");
        BOOST_TEST(owner.getChildReference(bindings, interpreter).getLabel(bindings) == "initial!");
        const NomadString embedded("child\0label", 11);
        auto child = adapters_Child::create(bindings, interpreter, embedded);
        auto retainedChild = owner.takeChild(bindings, machine, child);
        retainedChild.setLabel(bindings, "replacement");
        BOOST_TEST(child.getLabel(bindings) == "replacement");
        BOOST_TEST(owner.getChild(bindings).getLabel(bindings) == "replacement");
        auto data = adapters_Data::create(bindings, interpreter, 12, "typed");
        BOOST_TEST(data.getValue() == 12);
        BOOST_TEST(data.getDoubled(bindings, machine) == 24);
        auto copied = owner.takeData(bindings, interpreter, data);
        copied.setValue(90);
        BOOST_TEST(owner.getData(bindings).getValue() == 12);
        BOOST_TEST(data.getValue() == 12);
        auto position = owner.getPosition(bindings, machine);
        position.setValue(25);
        owner.setPosition(bindings, interpreter, position);
        BOOST_TEST(owner.getData(bindings).getValue() == 25);
        BOOST_TEST(owner.getData(bindings).getLabel() == "typed");
        auto empty = adapters_Owner::makeEmpty(bindings, interpreter);
        BOOST_TEST(empty.getStorage().empty());
        BOOST_TEST(empty.getAnswer(bindings, machine) == 42);
        owner.setMode(bindings, NomadInteger{999});
        BOOST_TEST(owner.getModeAsInteger(bindings) == 999);
        BOOST_CHECK(owner.getMode(bindings) == adapters_ModeFromInteger(999));
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(inline_structs_preserve_nested_private_and_reference_fields_without_execution_contexts) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = NomadObject::getLiveObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    {
        Runtime runtime;
        compileWrapperFixture(runtime);
        runtime.initializeScripts();
        std::optional<adapters_Bundle> retained;
        std::optional<adapters_Child> child;
        {
            ScriptBindings initialBindings(runtime);
            auto initialMachine = runtime.createVirtualMachine();
            const Interpreter initialInterpreter(*initialMachine);
            adaptersHub hub(initialBindings, initialInterpreter);
            retained.emplace(hub.makeBundle());
            child.emplace(retained->produceChild(initialBindings, *initialMachine));
        }

        ScriptBindings bindings(runtime);
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        BOOST_TEST(retained->getNext(bindings, *machine) == 8);
        BOOST_TEST(retained->getNext(bindings, interpreter) == 9);
        BOOST_TEST(retained->inspect(bindings, *machine, 35) == 42);
        BOOST_TEST(child->append(bindings, interpreter, "!") == "child!");
        auto copy = *retained;
        const auto references = child->getObject()->getReferenceCount();
        {
            auto second = copy;
            BOOST_TEST(child->getObject()->getReferenceCount() == references + 1);
            auto moved = std::move(second);
            BOOST_TEST(child->getObject()->getReferenceCount() == references + 1);
            second = moved;
            BOOST_TEST(child->getObject()->getReferenceCount() == references + 2);
            second = std::move(moved);
            BOOST_TEST(child->getObject()->getReferenceCount() == references + 1);
        }

        BOOST_TEST(child->getObject()->getReferenceCount() == references);
        auto data = copy.getData(bindings);
        data.setLabel(NomadString{"copied\0label", 12});
        auto movedData = std::move(data);
        BOOST_CHECK_THROW((void)data.getLabel(), NomadException);
        data = movedData;
        copy.setData(bindings, data);
        BOOST_TEST(retained->getData(bindings).getLabel() == "nested");
        BOOST_TEST(copy.getData(bindings).getLabel() == NomadString("copied\0label", 12));
        BOOST_TEST(copy.getChild(bindings).getObject() == child->getObject());
        BOOST_TEST(copy.inspect(bindings, interpreter, 1) == 8);
        Runtime other;
        compileWrapperFixture(other);
        other.initializeScripts();
        ScriptBindings otherBindings(other);
        auto otherMachine = other.createVirtualMachine();
        BOOST_CHECK_THROW((void)copy.toValue(otherBindings), NomadException);
        BOOST_CHECK_THROW((void)retained->inspect(bindings, *otherMachine, 1), NomadException);
        BOOST_CHECK_THROW((void)child->append(bindings, *otherMachine, "!"), NomadException);
    }

    BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(inline_scalar_and_string_values_do_not_retain_runtime_metadata) {
    std::optional<foreignApi_Data> retained;
    {
        Runtime runtime;
        compileForeignFixture(runtime);
        ScriptBindings bindings(runtime);
        VirtualMachine machine(&runtime);
        retained.emplace(foreignApi_Data::create(bindings, machine, 19, "retained"));
    }

    auto copy = *retained;
    copy.setLabel("independent");
    BOOST_TEST(retained->getLabel() == "retained");
    BOOST_TEST(copy.getNumber() == 19);
    BOOST_TEST(copy.getLabel() == "independent");
}

BOOST_AUTO_TEST_CASE(inline_layout_contracts_reject_reordered_added_and_nested_private_fields) {
    for (const auto* replacement : {
        "label = \"\"\n        value = 0",
        "value = 0\n        label = \"\"\n        private extra = 1"
    }) {
        Runtime runtime;
        auto sources = loadSourceRoots(std::vector{
            SourceRoot{pathFromUtf8(NOMAD_TEST_WRAPPER_MODULE_DIRECTORY) / "scripts", "wrapper-fixture"}
        });
        auto& source = sources.sources.front().source.text;
        const auto position = source.find("value = 0");
        BOOST_REQUIRE(position != NomadString::npos);
        const auto end = source.find("label = \"\"", position);
        BOOST_REQUIRE(end != NomadString::npos);
        source.replace(position, end + NomadString{"label = \"\""}.size() - position, replacement);
        auto compiler = runtime.createCompiler();
        const auto compiled = compileSources(sources, *compiler);
        BOOST_REQUIRE_MESSAGE(compiled.succeeded(),
            (compiled.diagnostics.empty() ? "" : formatDiagnostic(compiled.diagnostics.front())));
        ScriptBindings bindings(runtime);
        BOOST_CHECK_THROW((void)adapters_Data::bind(bindings), NomadException);
        BOOST_CHECK_THROW((void)adapters_Bundle::bind(bindings), NomadException);
    }
}

BOOST_AUTO_TEST_CASE(generated_hub_wrappers_share_live_state_and_return_owned_snapshots) {
    Runtime runtime;
    compileWrapperFixture(runtime);
    ScriptBindings bindings(runtime);
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    adaptersHub hub(bindings, interpreter);
    // Uninitialized internal class slots are not nullable generated references.
    BOOST_CHECK_THROW((void)hub.getOwner(), NomadException);
    runtime.initializeScripts();
    adaptersHub alias(bindings, interpreter);
    BOOST_TEST(&hub.getAdapter() == &alias.getAdapter());
    BOOST_TEST(hub.getINITIAL() == 4);
    BOOST_TEST(hub.add(3) == 5);
    BOOST_TEST(alias.getCount() == 5);
    alias.setDoubled(20);
    BOOST_TEST(hub.getCount() == 10);
    BOOST_TEST(hub.getReadOnly() == 10);
    auto data = hub.getData();
    BOOST_TEST(data.getValue() == 10);
    data.setValue(27);
    BOOST_TEST(hub.getCount() == 10);
    hub.setData(data);
    BOOST_TEST(alias.getCount() == 27);
    auto copied = hub.acceptData(data);
    copied.setValue(99);
    BOOST_TEST(data.getValue() == 27);
    auto owner = hub.getOwner();
    auto reference = alias.acceptOwner(owner);
    reference.setActive(bindings, false);
    BOOST_TEST(!hub.getOwner().getActive(bindings));
    hub.setOwner(reference);
    BOOST_TEST(hub.append("!") == "initial!");
    hub.setText(NomadString("a\0b", 3));
    BOOST_TEST(alias.getText() == NomadString("a\0b", 3));
    BOOST_CHECK(hub.echoMode(adapters_ModeFromInteger(-1)) == adapters_ModeFromInteger(-1));
    adapters_nestedHub nested(bindings, interpreter);
    BOOST_TEST(nested.echo("!") == "nested!");
    BOOST_TEST(hub.getCount() == 27);

    Runtime other;
    compileWrapperFixture(other);
    VirtualMachine otherMachine(&other);
    const Interpreter otherInterpreter(otherMachine);
    BOOST_CHECK_THROW(adaptersHub(bindings, otherInterpreter), NomadException);
    const auto& adapter = adaptersHub::bind(bindings);
    auto mismatch = adapter.getContract();
    mismatch.variables[0].type = "string";
    BOOST_CHECK_THROW((void)bindings.getHubAdapter(mismatch), NomadException);
    BOOST_TEST(&adaptersHub::bind(bindings) == &adapter);
}

BOOST_AUTO_TEST_CASE(hub_adapters_resolve_existing_native_function_overloads) {
    Runtime runtime;
    const auto hubId = runtime.registerHub("overloaded", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    BOOST_REQUIRE(runtime.registerHubNativeFunction(
        hubId,
        "echo",
        [](VirtualMachine* machine) { machine->setIntegerResult(machine->getIntegerParameter(0) + 1); },
        {defParameter("value", runtime.getIntegerType(), "")},
        runtime.getIntegerType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerHubNativeFunction(
        hubId,
        "echo",
        [](VirtualMachine* machine) { machine->getResult().setStringValue(machine->getStringParameter(0)->getString()); },
        {defParameter("value", runtime.getStringType(), "")},
        runtime.getStringType(),
        ""
    ).isValid());
    const BindingHub contract{
        "overloaded", {}, {}, {}, {{"echo", {"int"}, "int"}, {"echo", {"string"}, "string"}}
    };
    ScriptBindings bindings(runtime);
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    HubWrapper wrapper(bindings.getHubAdapter(contract), interpreter);
    const InterpreterValue number(runtime.getIntegerType(), RuntimeValue{NomadInteger{7}});
    BOOST_TEST(wrapper.callFunction(0, {&number, 1}).getValue().getIntegerValue() == 8);
    const auto text = makeBindingStringValue(*runtime.getStringType(), "overload");
    BOOST_TEST(wrapper.callFunction(1, {&text, 1}).getValue().getStringValue() == "overload");
}

BOOST_AUTO_TEST_SUITE_END()
