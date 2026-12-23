// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/generated/foreign-fixture/Bindings.hpp>
#include <nomad/generated/wrapper-fixture/Bindings.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/collections/Array1dObject.hpp>
#include <nomad/collections/Array2dObject.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/modules/HubWrapper.hpp>
#include <nomad/modules/ScriptBindings.hpp>

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/TypeManager.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/Path.hpp>
#include <nomad/system/String.hpp>

#include <NativeCounterObject.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <optional>
#include <type_traits>
#include <utility>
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

void bindForeignFixture(Runtime& runtime, VirtualMachine& machine, NomadInteger& current) {
    using Receiver = nomad::test::NativeCounterObject;
    foreignApi_CounterForeignBindings::bindConstructor<Receiver>(runtime, [](const NomadInteger initial) {
        return new Receiver(initial);
    });
    foreignApi_CounterForeignBindings::bindGetValue<Receiver>(runtime, [](const Receiver& receiver) {
        return receiver.getValue();
    });
    foreignApi_CounterForeignBindings::bindSetValue<Receiver>(runtime, [](Receiver& receiver, const NomadInteger value) {
        receiver.setValue(value);
    });
    foreignApi_CounterForeignBindings::bindGetIndexedValue<Receiver>(
        runtime, [](const Receiver& receiver, const NomadInteger index) {
            return toString(receiver.getValue() + index);
        }
    );
    foreignApi_CounterForeignBindings::bindAdvance<Receiver>(runtime, [](Receiver& receiver, const NomadInteger amount) {
        return receiver.advance(amount);
    });
    foreignApi_CounterForeignBindings::bindAppend<Receiver>(runtime, [](Receiver&, const NomadString& suffix) {
        return NomadString("prefix\0", 7) + suffix;
    });
    foreignApi_CounterForeignBindings::bindApply<Receiver>(
        runtime,
        [&machine](Receiver&, const NomadInteger value, const foreignApi_Measure& operation) {
            return operation.invoke(machine, value);
        }
    );
    foreignApi_CounterForeignBindings::bindReset<Receiver>(runtime, [](Receiver& receiver, const NomadInteger amount) {
        receiver.setValue(amount);
    });
    foreignApiForeignBindings::bindEcho(runtime, [](const NomadInteger value) {
        return value;
    });
    foreignApiForeignBindings::bindEcho(runtime, [](const NomadString& value) {
        return value;
    });
    foreignApiForeignBindings::bindEchoMode(runtime, [](const foreignApi_Mode value) {
        return value;
    });
    foreignApiForeignBindings::bindEchoData(runtime,
        [](const foreignApi_Data& value, const NomadInteger tail) {
            auto result = value;
            result.setNumber(tail);

            return result;
        });
    foreignApiForeignBindings::bindEchoChild(runtime, [](const foreignApi_Child& value) {
        return value;
    });
    foreignApiForeignBindings::bindEchoConfiguration(runtime, [&machine](const foreignApi_Configuration& value) {
        return foreignApi_Configuration(machine, value.nomad::ScriptBindingObject::getObject());
    });
    foreignApiForeignBindings::bindEchoDelegate(runtime, [](const foreignApi_Measure& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoTextDelegate(runtime, [](const foreignApi_TextTransform& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoDataDelegate(runtime, [](const foreignApi_DataTransform& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoEmptyDelegate(runtime, [](const foreignApi_EmptyTransform& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoAction(runtime, [](const foreignApi_Action& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoHigherOrder(runtime, [](const foreignApi_HigherOrder& operation) {
        return operation;
    });
    foreignApiForeignBindings::bindEchoChildren(runtime, [](const Array1dObjectRef& values, NomadInteger) {
        return values;
    });
    foreignApiForeignBindings::bindEchoStrings(runtime, [](const Array1dObjectRef& values, NomadInteger) {
        return values;
    });
    foreignApiForeignBindings::bindEchoIntegers(runtime, [](const Array1dObjectRef& values) {
        return values;
    });
    foreignApiForeignBindings::bindGetChildren(runtime, [&runtime] {
        return Array1dObjectRef::adopt(new Array1dObject(runtime.getTypeByName("foreignApi.Child")));
    });
    foreignApiForeignBindings::bindGetCurrent(runtime, [&current] { return current; });
    foreignApiForeignBindings::bindSetCurrent(runtime, [&current](const NomadInteger value) { current = value; });
    foreignApiForeignBindings::bindGetSnapshot(runtime, [&machine] {
        return foreignApi_Data::create(machine, 13, NomadString("snapshot\0value", 14));
    });
}

template<typename Wrapper>
concept HasReadOnlySetter = requires(Wrapper& wrapper, VirtualMachine& machine) {
    wrapper.setReadOnly(machine, NomadInteger{1});
};

template<typename Wrapper>
concept HasDoubledSetter = requires(Wrapper& wrapper, VirtualMachine& machine) {
    wrapper.setDoubled(machine, NomadInteger{1});
};

static_assert(HasReadOnlySetter<adaptersHub>);
static_assert(HasDoubledSetter<adapters_Data>);
static_assert(std::is_same_v<
    decltype(std::declval<const adaptersHub&>().getOwner(std::declval<VirtualMachine&>())), adapters_Owner
>);

template<typename Function>
concept CanBindForeignAdvance = requires(Runtime& runtime, Function function) {
    foreignApi_CounterForeignBindings::bindAdvance<nomad::test::NativeCounterObject>(runtime, function);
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
concept HasValueSetter = requires(Wrapper& wrapper, VirtualMachine& machine) {
    wrapper.setValue(machine, NomadInteger{1});
};

static_assert(HasValueSetter<foreignApi_Counter>);

template<typename Function>
concept CanBindForeignDelegate = requires(Runtime& runtime, Function function) {
    foreignApiForeignBindings::bindEchoDelegate(runtime, function);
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

BOOST_AUTO_TEST_CASE(generated_bindings_access_private_members_without_relaxing_source_privacy) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileWrapperFixture(runtime);
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    auto owner = adapters_Owner::create(machine);
    BOOST_TEST(owner.get_v(machine).getValue() == 0);
    auto value = adapters_Data::create(machine, 3, "private");
    owner.set_v(machine, value);
    owner.invokeSetVel(machine, NomadInteger{5}, NomadInteger{7});
    BOOST_TEST(owner.getVel(machine).getValue() == 12);
    BOOST_TEST(owner.getVel(machine).getLabel() == "private");
    owner.setVel(machine, value);
    BOOST_TEST(owner.get_v(machine).getValue() == 3);
    value.setValue(19);
    owner.invokeSetVel(machine, value);
    BOOST_TEST(owner.getVel(machine).getValue() == 19);
    owner.setHidden(machine, 21);
    BOOST_TEST(owner.getSecret(machine) == 21);
    BOOST_TEST(owner.invokeInternal(machine) == 21);
    value.setDoubled(machine, 16);
    BOOST_TEST(value.getValue() == 8);
    adaptersHub hub(machine);
    hub.setReadOnly(machine, 11);
    BOOST_TEST(hub.getCount() == 11);
    const Interpreter interpreter(machine);
    InterpreterContext context(interpreter);
    const auto reference = owner.toValue(machine);
    context.setVariable("target", reference.getType(), reference.getValue());
    for (const auto* expression : {
        "target._v", "target.secret", "target.internal",
        "target.vel = target.vel", "new adapters.Owner",
        "adapters.readOnly = 3"
    }) {
        BOOST_TEST_CONTEXT(expression) {
            BOOST_TEST(!interpreter.execute(expression, context));
            BOOST_TEST(context.hasError());
        }
    }

    BOOST_TEST(interpreter.execute("target.setVel 1 2", context));
    BOOST_TEST(owner.getVel(machine).getValue() == 3);
}

BOOST_AUTO_TEST_CASE(script_objects_own_native_resources_through_existing_foreign_constructors) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileForeignFixture(
            runtime,
            "class ResourceOwner\n"
            "init initial:int\nthis.resource = foreignApi.Counter.make initial\nend\n"
            "fun advance amount:int\nreturn this.resource.advance amount\nend\n"
            "prop value this.resource.value\nend\n"
            "owner = new ResourceOwner 7\nalias = owner\n"
            "result = alias.advance 4\nassert result == 11\nassert owner.value == 11\nreturn owner"
        );
        VirtualMachine machine(&runtime);
        const Interpreter interpreter(machine);
        auto current = NomadInteger{0};
        bindForeignFixture(runtime, machine, current);
        runtime.initializeScripts();
        const auto initializedObjects = Runtime::getObjectCount();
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
            BOOST_TEST(Runtime::getObjectCount() == initializedObjects + 2);
        }

        BOOST_TEST(Runtime::getObjectCount() == initializedObjects);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(generated_event_bindings_supply_receivers_and_retain_ordinary_captures) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileWrapperFixture(runtime);
        VirtualMachine machine(&runtime);
        runtime.initializeScripts();
        adaptersHub hub(machine);
        auto first = adapters_Owner::create(machine, 40);
        auto second = adapters_Owner::create(machine, 50);
        auto operation = hub.invokeMakeOwnerMeasure(machine, 1);
        const auto retained = operation;
        operation = adapters_Owner_Measure(machine);
        BOOST_TEST(retained.invoke(machine, first, 1) == 42);
        BOOST_TEST(retained.invoke(machine, second, 2) == 53);
        BOOST_CHECK_THROW(operation.invoke(machine, first, 1), NomadException);
        const auto method = hub.invokeMakeOwnerMethod(machine);
        BOOST_TEST(method.invoke(machine, first, 2) == 42);
        BOOST_TEST(method.invoke(machine, second, 3) == 53);
        auto otherMachine = runtime.createVirtualMachine();
        BOOST_TEST(retained.invoke(*otherMachine, first, 1) == 44);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(generated_callable_bindings_share_object_calls_and_return_owned_closures) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileForeignFixture(runtime);
        VirtualMachine machine(&runtime);
        auto current = NomadInteger{0};
        bindForeignFixture(runtime, machine, current);
        runtime.initializeScripts();
        foreignApiHub hub(machine);
        auto operation = hub.invokeMakeMeasure(machine, 17);
        const auto* original = operation.getObject();
        const auto& retained = operation.getClosure();
        operation = foreignApi_Measure(machine);
        BOOST_TEST(operation.getObject() == nullptr);
        BOOST_REQUIRE(retained.get() == original);
        foreignApi_Measure restored(machine, retained);
        const ObjectTypeWrapper& object = restored;
        const auto& adapter = restored.getAdapter();
        const Interpreter interpreter(machine);
        const std::array arguments{
            InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{25}})
        };
        BOOST_TEST(object.callMethod(adapter, interpreter, 0, arguments).getValue().getIntegerValue() == 42);
        BOOST_TEST(object.getValue(adapter).getType() == runtime.getTypeByName("foreignApi.Measure"));
        const foreignApi_Equivalent equivalent(machine, restored.getValue());
        BOOST_TEST(equivalent.getObject() == original);
        BOOST_TEST(equivalent.invoke(machine, 26) == 43);
        auto moved = std::move(restored);
        BOOST_TEST(restored.getObject() == nullptr);
        BOOST_TEST(restored.getValue().getValue().getObjectValue() == nullptr);
        BOOST_TEST(moved.invoke(machine, 27) == 44);
        BOOST_CHECK_THROW(static_cast<void>(restored.invoke(machine, 1)), NomadException);
        const ObjectTypeWrapper empty(adapter, nullptr);
        BOOST_TEST(empty.getValue(adapter).getValue().getObjectValue() == nullptr);
        const auto unrelated = NomadObjectRef::adopt(new NomadObject);
        BOOST_CHECK_THROW(static_cast<void>(ObjectTypeWrapper(adapter, unrelated.get())), NomadException);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(generated_delegate_bindings_retain_capture_identity_and_invoke_typed_values) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileForeignFixture(runtime);
        VirtualMachine machine(&runtime);
        auto current = NomadInteger{0};
        bindForeignFixture(runtime, machine, current);
        std::optional<foreignApi_Measure> retained;
        foreignApiForeignBindings::bindEchoDelegate(runtime, [&retained](const foreignApi_Measure& operation) {
            retained = operation;

            return operation;
        });
        runtime.initializeScripts();
        foreignApiHub hub(machine);
        auto operation = hub.invokeMakeMeasure(machine, 17);
        auto echoed = hub.invokeEchoDelegate(machine, operation);
        BOOST_REQUIRE(retained.has_value());
        BOOST_TEST(echoed.getClosure().get() == operation.getClosure().get());
        BOOST_TEST(retained->getClosure().get() == operation.getClosure().get());
        auto holder = foreignApi_DelegateHolder::create(machine, echoed);
        operation = foreignApi_Measure(machine);
        echoed = foreignApi_Measure(machine);
        auto secondMachine = runtime.createVirtualMachine();
        BOOST_TEST(retained->invoke(*secondMachine, 25) == 42);
        BOOST_TEST(holder.getOperation(machine).invoke(machine, 26) == 43);
        holder.setCallback(machine, hub.invokeMakeMeasure(machine, 5));
        BOOST_TEST(holder.getCallback(machine).invoke(machine, 4) == 9);
        auto counter = foreignApi_Counter::invokeMake(machine, 0);
        BOOST_TEST(counter.invokeApply(machine, 3, *retained) == 20);
        const auto text = NomadString("pre\0fix", 7);
        auto transformText = hub.invokeEchoTextDelegate(machine, hub.invokeMakeText(machine, text));
        BOOST_TEST(transformText.invoke(machine, NomadString("a\0b", 3)) == NomadString("a\0b", 3));
        BOOST_TEST(transformText.invoke(machine, "") == text);
        auto transformData = hub.invokeEchoDataDelegate(machine, hub.invokeMakeData(machine, 2));
        auto data = foreignApi_Data::create(machine, 7, text);
        auto result = transformData.invoke(machine, data);
        BOOST_TEST(data.getNumber() == 7);
        BOOST_TEST(result.getNumber() == 9);
        BOOST_TEST(result.getLabel() == text);
        auto transformEmpty = hub.invokeEchoEmptyDelegate(machine, hub.invokeMakeEmpty(machine));
        auto empty = foreignApi_Empty::create(machine);
        auto emptyResult = transformEmpty.invoke(machine, empty);
        BOOST_TEST(emptyResult.getStorage().empty());
        auto child = foreignApi_Child::create(machine, "before");
        auto action = hub.invokeEchoAction(machine, hub.invokeMakeAction(machine, child));
        action.invoke(machine);
        BOOST_TEST(child.getLabel(machine) == "invoked");
        auto higherOrder = hub.invokeEchoHigherOrder(machine, hub.invokeMakeHigherOrder(machine));
        const auto nested = higherOrder.invoke(machine, *retained);
        BOOST_TEST(nested.getClosure().get() == retained->getClosure().get());
        BOOST_TEST(nested.invoke(machine, 1) == 18);
        foreignApi_Equivalent compatible(machine, retained->getValue());
        BOOST_TEST(compatible.getClosure().get() == retained->getClosure().get());
        BOOST_TEST(compatible.invoke(machine, 2) == 19);
        const foreignApi_Recursive recursive(machine);
        BOOST_TEST(recursive.getClosure().get() == nullptr);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(generated_recursive_delegate_wrappers_keep_the_receiver_as_the_invocation_target) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::vector<NomadInteger> invocations;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordInvocation",
        [&](const NomadInteger marker) { invocations.push_back(marker); },
        {{"marker", ""}},
        ""
    ).isValid());
    compileForeignFixture(runtime,
        "fun retainRecursive operation:foreignApi.Recursive\nreturn operation\nend\n"
        "fun makeRecursive marker:int\n"
        "return retainRecursive fun next\nrecordInvocation marker\nreturn next\nend\nend\n"
        "return 0"
    );
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    const auto function = runtime.getScriptFunctionId("makeRecursive");
    BOOST_REQUIRE(function.isValid());
    const auto make = [&](const NomadInteger marker) {
        const std::array arguments{
            InterpreterValue(runtime.getIntegerType(), RuntimeValue{marker})
        };

        return foreignApi_Recursive(machine, interpreter.runFunction(function, arguments));
    };
    const auto first = make(1);
    const auto second = make(2);
    BOOST_TEST(invocations.empty());
    const auto result = first.invoke(machine, second);
    BOOST_TEST(invocations == std::vector<NomadInteger>({1}), boost::test_tools::per_element());
    BOOST_TEST(result.getClosure().get() == second.getClosure().get());
}

BOOST_AUTO_TEST_CASE(generated_delegate_bindings_preserve_unbound_values_and_reject_wrong_runtimes_or_signatures) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileForeignFixture(runtime);
    VirtualMachine machine(&runtime);
    auto current = NomadInteger{0};
    bindForeignFixture(runtime, machine, current);
    runtime.initializeScripts();
    foreignApiHub hub(machine);
    const foreignApi_Measure unbound(machine);
    const auto echoed = hub.invokeEchoDelegate(machine, unbound);
    BOOST_TEST(echoed.getClosure().get() == nullptr);
    BOOST_CHECK_THROW(static_cast<void>(echoed.invoke(machine, 1)), NomadException);
    auto holder = foreignApi_DelegateHolder::create(machine, unbound);
    BOOST_TEST(holder.getOperation(machine).getClosure().get() == nullptr);
    RuntimeValue emptyValue;
    runtime.getConstantValue(runtime.getConstantId("foreignApi.Measure.empty"), emptyValue);
    const foreignApi_Measure empty(machine, ClosureRef(emptyValue.asObject<Closure>()));
    BOOST_TEST(hub.invokeEchoDelegate(machine, empty).getClosure().get() == empty.getClosure().get());
    holder.setOperation(machine, empty);
    BOOST_TEST(holder.getOperation(machine).getClosure().get() == empty.getClosure().get());
    BOOST_CHECK_THROW(static_cast<void>(empty.invoke(machine, 1)), NomadException);
    auto operation = hub.invokeMakeMeasure(machine, 5);
    auto wrongSignature = hub.invokeMakeText(machine, "prefix");
    BOOST_CHECK_THROW(
        (void)foreignApi_Measure(machine, wrongSignature.getClosure()), NomadException
    );
    BOOST_CHECK_THROW(
        (void)foreignApi_Measure(machine, wrongSignature.getValue()), NomadException
    );
    const auto unrelated = NomadObjectRef::adopt(new NomadObject);
    RuntimeValue object;
    object.setObjectValue(unrelated.get());
    const InterpreterValue invalid(runtime.getTypeByName("foreignApi.Measure"), object);
    BOOST_CHECK_THROW((void)foreignApi_Measure(machine, invalid), NomadException);
    const auto foreignRuntimeOwner = Runtime::create();
    auto& foreignRuntime = *foreignRuntimeOwner;
    compileForeignFixture(foreignRuntime);
    VirtualMachine foreignMachine(&foreignRuntime);
    auto foreignCurrent = NomadInteger{0};
    bindForeignFixture(foreignRuntime, foreignMachine, foreignCurrent);
    foreignRuntime.initializeScripts();
    RuntimeValue foreignEmptyValue;
    foreignRuntime.getConstantValue(
        foreignRuntime.getConstantId("foreignApi.Measure.empty"), foreignEmptyValue
    );
    BOOST_CHECK_THROW(
        (void)foreignApi_Measure(machine, ClosureRef(foreignEmptyValue.asObject<Closure>())),
        NomadException
    );
    foreignApiHub foreignHub(foreignMachine);
    auto foreign = foreignHub.invokeMakeMeasure(foreignMachine, 7);
    BOOST_CHECK_THROW((void)foreignApi_Measure(machine, foreign.getClosure()), NomadException);
    BOOST_CHECK_THROW((void)foreignApi_Measure(machine, foreign.getValue()), NomadException);
    BOOST_CHECK_THROW(static_cast<void>(operation.invoke(foreignMachine, 1)), NomadException);
    BOOST_CHECK_THROW(static_cast<void>(hub.invokeEchoDelegate(machine, foreign)), std::invalid_argument);
    foreignApiForeignBindings::bindEchoDelegate(runtime, [&foreign](const foreignApi_Measure&) {
        return foreign;
    });
    BOOST_CHECK_THROW(static_cast<void>(hub.invokeEchoDelegate(machine, operation)), NomadException);
}

BOOST_AUTO_TEST_CASE(generated_delegate_invocation_propagates_failures_without_losing_retained_state) {
    NomadStringObject::createEmpty()->releaseRef();

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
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
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    auto current = NomadInteger{0};
    bindForeignFixture(runtime, machine, current);
    runtime.initializeScripts();
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("main"), {});
    const foreignApi_TextTransform operation(machine, value);
    const auto objectsBefore = Runtime::getObjectCount();
    const auto referencesBefore = operation.getClosure()->getReferenceCount();
    for (auto attempt = 0; attempt < 3; ++attempt) {
        BOOST_CHECK_EXCEPTION(
            static_cast<void>(operation.invoke(machine, "input")),
            NomadException,
            [](const NomadException& exception) {
                return NomadString{exception.what()} == "Expected generated delegate failure";
            }
        );
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
        BOOST_TEST(operation.getClosure()->getReferenceCount() == referencesBefore);
    }
}

BOOST_AUTO_TEST_CASE(generated_foreign_bindings_execute_private_construction_and_typed_values) {
    NomadStringObject::createEmpty()->releaseRef();

    const auto objectsBefore = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileForeignFixture(runtime,
            "counter = foreignApi.Counter.make 7\n"
            "assert (counter.advance 3) == 10\ncounter.replace 12\nassert counter.doubled == 24\n"
            "counter.clear 4\nassert counter.value == 4\n"
            "assert counter[3] == \"7\"\n"
            "assert (foreignApi.echo 19) == 19\n"
            "foreignApi.replaceCurrent 8\nassert foreignApi.current == 8\nreturn counter.value\n"
        );
        VirtualMachine machine(&runtime);
        auto current = NomadInteger{3};
        BOOST_CHECK_THROW(runtime.initializeScripts(), NomadException);
        bindForeignFixture(runtime, machine, current);
        runtime.initializeScripts();
        RuntimeValue result;
        machine.executeFunction(runtime.getScriptFunctionId("main"), {}, result);
        BOOST_TEST(result.getIntegerValue() == 4);
        const auto& adapter = foreignApi_CounterForeignBindings::bind(runtime);
        BOOST_TEST(&adapter == &foreignApi_CounterForeignBindings::bind(runtime));
        auto counter = foreignApi_Counter::create(machine, 5);
        BOOST_TEST(counter.getValue(machine) == 5);
        counter.setValue(machine, 9);
        BOOST_TEST(counter.getValue(machine) == 9);
        counter.invokeReset(machine, 5);
        BOOST_TEST(counter.invokeGetIndexedValue(machine, 2) == "7");
        const Interpreter interpreter(machine);
        InterpreterContext context(interpreter);
        const auto evaluated = interpreter.execute("(foreignApi.Counter.make 6)[2]", context);
        NomadString diagnostics;
        for (const auto& diagnostic : context.getDiagnostics()) {
            diagnostics += formatDiagnostic(diagnostic) + "\n";
        }

        BOOST_REQUIRE_MESSAGE(evaluated, diagnostics);
        BOOST_REQUIRE(context.getResult() != nullptr);
        BOOST_TEST(context.getResult()->getValue().getStringValue() == "8");
        const auto embedded = NomadString("text\0tail", 9);
        BOOST_TEST(counter.invokeAppend(machine, embedded) == NomadString("prefix\0", 7) + embedded);
        foreignApiHub hub(machine);
        BOOST_TEST(hub.invokeEcho(machine, embedded) == embedded);
        BOOST_CHECK(hub.invokeEchoMode(machine, foreignApi_ModeFromInteger(-9)) == foreignApi_ModeFromInteger(-9));
        auto data = foreignApi_Data::create(machine, 2, embedded);
        auto copied = hub.invokeEchoData(machine, data, 42);
        BOOST_TEST(data.getNumber() == 2);
        BOOST_TEST(copied.getNumber() == 42);
        BOOST_TEST(copied.getLabel() == embedded);
        auto snapshot = hub.getSnapshot(machine);
        BOOST_TEST(snapshot.getNumber() == 13);
        BOOST_TEST(snapshot.getLabel() == NomadString("snapshot\0value", 14));
        auto child = foreignApi_Child::create(machine, embedded);
        auto alias = hub.invokeEchoChild(machine, child);
        alias.setLabel(machine, "shared");
        BOOST_TEST(child.getLabel(machine) == "shared");
        auto configuration = foreignApi_Configuration::create(machine);
        auto sameConfiguration = hub.invokeEchoConfiguration(machine, configuration);
        sameConfiguration.setValue(19);
        BOOST_TEST(configuration.getValue() == 19);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(generated_foreign_bindings_reject_empty_callbacks_stale_targets_and_cross_runtime_results) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileForeignFixture(runtime);
    VirtualMachine machine(&runtime);
    auto current = NomadInteger{0};
    using Receiver = nomad::test::NativeCounterObject;
    std::function<NomadInteger(Receiver&, NomadInteger)> empty;
    BOOST_CHECK_THROW(foreignApi_CounterForeignBindings::bindAdvance<Receiver>(runtime, empty), NomadException);
    NomadInteger (*nullFunction)(NomadInteger) = nullptr;
    BOOST_CHECK_THROW(foreignApiForeignBindings::bindEcho(runtime, nullFunction), NomadException);
    bindForeignFixture(runtime, machine, current);
    runtime.initializeScripts();
    foreignApiForeignBindings::bindEcho(runtime, [calls = NomadInteger{0}](const NomadInteger value) mutable {
        return value + ++calls;
    });
    foreignApiHub hub(machine);
    BOOST_TEST(hub.invokeEcho(machine, NomadInteger{3}) == 4);
    BOOST_TEST(hub.invokeEcho(machine, NomadInteger{3}) == 5);

    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    compileForeignFixture(other);
    VirtualMachine otherMachine(&other);
    foreignApiForeignBindings::bindEchoData(runtime,
        [&otherMachine](const foreignApi_Data&, NomadInteger) {
            return foreignApi_Data::create(otherMachine, 1, "wrong runtime");
        });
    auto data = foreignApi_Data::create(machine, 1, "local");
    const auto copiedData = hub.invokeEchoData(machine, data, 2);
    BOOST_TEST(copiedData.getLabel() == "wrong runtime");
    BOOST_TEST(data.getLabel() == "local");
    foreignApiForeignBindings::bindEchoChild(runtime,
        [&otherMachine](const foreignApi_Child&) {
            return foreignApi_Child::create(otherMachine, "foreign object");
        });
    const auto localChild = foreignApi_Child::create(machine, "local");
    BOOST_CHECK_THROW((void)hub.invokeEchoChild(machine, localChild), NomadException);

    const auto staleOwner = Runtime::create();
    auto& stale = *staleOwner;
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
    BOOST_CHECK_THROW(foreignApi_CounterForeignBindings::bindConstructor<Receiver>(
        stale, [](NomadInteger value) { return new Receiver(value); }
    ), NomadException);
}

BOOST_AUTO_TEST_CASE(generated_array_bindings_share_ordinary_arrays_across_fields_values_and_callbacks) {
    NomadStringObject::createEmpty()->releaseRef();

    const auto objectsBefore = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileForeignFixture(runtime,
            "holder = new foreignApi.ArrayHolder\n"
            "assert holder.values.count == 0\n"
            "values = new foreignApi.Child[2]\n"
            "values[0] = new foreignApi.Child \"first\"\n"
            "values[1] = new foreignApi.Child \"second\"\n"
            "holder.items = values\n"
            "alias = foreignApi.echoChildren holder.values -1\n"
            "alias[0].label = \"shared\"\n"
            "assert holder.values[0].label == \"shared\"\n"
            "assert holder.items[1].label == \"second\"\n"
            "foreignApi.sharedChildren = alias\n"
            "return holder\n"
        );
        VirtualMachine machine(&runtime);
        const Interpreter interpreter(machine);
        auto current = NomadInteger{0};
        bindForeignFixture(runtime, machine, current);
        runtime.initializeScripts();
        const auto result = interpreter.runFunction(runtime.getScriptFunctionId("main"), {});
        const foreignApi_ArrayHolder holder(machine, result.getValue().getObjectValue());
        auto values = holder.getValues(machine);
        BOOST_TEST(values->getCount() == 2);
        BOOST_TEST(holder.getItems(machine).get() == values.get());
        BOOST_TEST(holder.invokeEcho(machine, values).get() == values.get());
        foreignApiHub hub(machine);
        BOOST_TEST(hub.getSharedChildren(machine).get() == values.get());
        BOOST_TEST(hub.invokeEchoChildren(machine, values, -1).get() == values.get());
        BOOST_TEST(hub.getChildren(machine)->getCount() == 0);

        auto created = foreignApi_ArrayHolder::create(machine, values);
        BOOST_TEST(created.getValues(machine).get() == values.get());
        auto empty = foreignApi_ArrayHolder::create(machine);
        BOOST_TEST(empty.getValues(machine)->getCount() == 0);
        empty.setValues(machine, values);
        BOOST_TEST(empty.getItems(machine).get() == values.get());
        empty.setItems(machine, hub.getChildren(machine));
        BOOST_TEST(empty.getValues(machine)->getCount() == 0);
        BOOST_TEST(holder.getValues(machine)->getCount() == 2);

        const auto state = foreignApi_ArrayState::create(machine, values);
        auto copied = state;
        BOOST_TEST(copied.getValues(machine).get() == values.get());
        const auto defaultState = foreignApi_ArrayState::create(machine);
        BOOST_TEST(defaultState.getValues(machine)->getCount() == 0);
        copied.setValues(machine, defaultState.getValues(machine));
        BOOST_TEST(copied.getValues(machine)->getCount() == 0);
        BOOST_TEST(state.getValues(machine).get() == values.get());
        BOOST_TEST(hub.invokeMakeArrayTransform(machine).invoke(machine, values).get() == values.get());

        auto integers = Array1dObjectRef::adopt(new Array1dObject(runtime.getIntegerType(), 1));
        RuntimeValue integer;
        integer.setIntegerValue(19);
        integers->setValue(0, integer);
        BOOST_TEST(hub.invokeEchoIntegers(machine, integers).get() == integers.get());
        auto strings = Array1dObjectRef::adopt(new Array1dObject(runtime.getStringType(), 1));
        const auto text = makeBindingStringValue(*runtime.getStringType(), NomadString("embedded\0tail", 13));
        strings->setValue(0, text.getValue());
        const auto returned = hub.invokeEchoStrings(machine, strings, -1);
        BOOST_TEST(returned.get() == strings.get());
        RuntimeValue string;
        const RuntimeValueGuard stringGuard(*runtime.getStringType(), &string);
        returned->getValue(0, string);
        BOOST_TEST(string.getStringObject()->getString() == NomadString("embedded\0tail", 13));
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(generated_array_bindings_reject_invalid_native_references_without_mutating_fields) {
    const auto objectsBefore = Runtime::getObjectCount();
    {
        const auto otherOwner = Runtime::create();
        auto& other = *otherOwner;
        compileForeignFixture(other);
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileForeignFixture(runtime);
        VirtualMachine machine(&runtime);
        auto current = NomadInteger{0};
        bindForeignFixture(runtime, machine, current);
        runtime.initializeScripts();
        const auto* elementType = runtime.getTypeByName("foreignApi.Child");
        auto values = Array1dObjectRef::adopt(new Array1dObject(elementType, 1));
        auto holder = foreignApi_ArrayHolder::create(machine, values);
        const auto strings = Array1dObjectRef::adopt(new Array1dObject(runtime.getStringType()));
        const auto foreignValues = Array1dObjectRef::adopt(
            new Array1dObject(other.getTypeByName("foreignApi.Child"))
        );
        const auto* arrayType = runtime.getTypeManager().getParameterizedType("Array1", {elementType});
        BOOST_REQUIRE(arrayType != nullptr);
        const auto matrix = Array2dObjectRef::adopt(new Array2dObject(elementType, 1, 1));
        RuntimeValue matrixValue;
        matrixValue.setObjectValue(matrix.get());
        const InterpreterValue wrongRank(arrayType, matrixValue);
        BOOST_CHECK_THROW((void)getBindingArrayValue(wrongRank), NomadException);
        const auto unrelated = NomadObjectRef::adopt(new NomadObject);
        RuntimeValue unrelatedValue;
        unrelatedValue.setObjectValue(unrelated.get());
        const InterpreterValue wrongPayload(arrayType, unrelatedValue);
        BOOST_CHECK_THROW((void)getBindingArrayValue(wrongPayload), NomadException);
        const auto referencesBefore = values->getReferenceCount();
        for (auto attempt = 0; attempt < 3; ++attempt) {
            BOOST_CHECK_THROW(holder.setValues(machine, strings), NomadException);
            BOOST_CHECK_THROW(holder.setItems(machine, foreignValues), NomadException);
            BOOST_CHECK_THROW(holder.setValues(machine, {}), NomadException);
            BOOST_CHECK_THROW((void)holder.invokeEcho(machine, strings), NomadException);
            BOOST_CHECK_THROW((void)foreignApi_ArrayHolder::create(machine, foreignValues), NomadException);
            BOOST_TEST(holder.getValues(machine).get() == values.get());
            BOOST_TEST(values->getReferenceCount() == referencesBefore);
        }

        const auto state = foreignApi_ArrayState::create(machine, values);
        auto otherState = foreignApi_ArrayState::create(machine);
        BOOST_CHECK_THROW(otherState.setValues(machine, strings), NomadException);
        BOOST_TEST(otherState.getValues(machine)->getCount() == 0);
        VirtualMachine otherMachine(&other);
        BOOST_CHECK_THROW((void)state.toValue(otherMachine), NomadException);

        foreignApiHub hub(machine);
        BOOST_CHECK_THROW((void)hub.invokeMakeArrayTransform(machine).invoke(machine, foreignValues), NomadException);
        const auto foreignIntegers = Array1dObjectRef::adopt(new Array1dObject(other.getIntegerType()));
        BOOST_CHECK_THROW((void)hub.invokeEchoIntegers(machine, foreignIntegers), NomadException);
        foreignApiForeignBindings::bindEchoChildren(runtime,
            [foreignValues](const Array1dObjectRef&, NomadInteger) {
                return foreignValues;
            }
        );
        BOOST_CHECK_THROW((void)hub.invokeEchoChildren(machine, values, -1), NomadException);
        foreignApiForeignBindings::bindEchoChildren(runtime,
            [](const Array1dObjectRef&, NomadInteger) {
                return Array1dObjectRef{};
            }
        );
        VirtualMachine nullResultMachine(&runtime);
        const foreignApiHub nullResultHub(nullResultMachine);
        BOOST_CHECK_THROW(
            (void)nullResultHub.invokeEchoChildren(nullResultMachine, values, -1),
            NomadException
        );
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(generated_configuration_values_keep_legacy_references_and_runtime_identity) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileWrapperFixture(runtime);
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    auto configuration = adapters_Configuration::create(machine);
    configuration.setValue(12);
    auto owner = adapters_Owner::create(machine, 1);
    owner.setConfiguration(machine, configuration);
    auto field = owner.getConfiguration(machine);
    field.setValue(15);
    BOOST_TEST(configuration.getValue() == 15);
    auto property = owner.getSettings(machine);
    owner.setSettings(machine, property);
    auto returned = owner.invokeTakeConfiguration(machine, configuration);
    returned.setValue(18);
    BOOST_TEST(owner.getConfiguration(machine).getValue() == 18);
    adaptersHub hub(machine);
    BOOST_TEST(hub.invokeAcceptConfiguration(machine, configuration).getValue() == 18);

    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    compileWrapperFixture(other);
    VirtualMachine otherMachine(&other);
    auto incompatible = adapters_Configuration::create(otherMachine);
    BOOST_CHECK_THROW(owner.setConfiguration(machine, incompatible), NomadException);
}

BOOST_AUTO_TEST_CASE(generated_wrappers_marshal_methods_properties_references_and_struct_values) {
    NomadStringObject::createEmpty()->releaseRef();

    const auto objectsBefore = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileWrapperFixture(runtime);
        runtime.initializeScripts();
        VirtualMachine machine(&runtime);
        auto owner = adapters_Owner::create(machine, 7);
        BOOST_TEST(owner.invokeAdd(machine, NomadInteger{3}) == 10);
        BOOST_TEST(owner.invokeAdd(machine, NomadString{"!"}) == "initial!");
        BOOST_TEST(owner.getChildReference(machine).getLabel(machine) == "initial!");
        const NomadString embedded("child\0label", 11);
        auto child = adapters_Child::create(machine, embedded);
        auto retainedChild = owner.invokeTakeChild(machine, child);
        retainedChild.setLabel(machine, "replacement");
        BOOST_TEST(child.getLabel(machine) == "replacement");
        BOOST_TEST(owner.getChild(machine).getLabel(machine) == "replacement");
        auto data = adapters_Data::create(machine, 12, "typed");
        BOOST_TEST(data.getValue() == 12);
        BOOST_TEST(data.getDoubled(machine) == 24);
        auto copied = owner.invokeTakeData(machine, data);
        copied.setValue(90);
        BOOST_TEST(owner.getData(machine).getValue() == 12);
        BOOST_TEST(data.getValue() == 12);
        auto position = owner.getPosition(machine);
        position.setValue(25);
        owner.setPosition(machine, position);
        BOOST_TEST(owner.getData(machine).getValue() == 25);
        BOOST_TEST(owner.getData(machine).getLabel() == "typed");
        auto empty = adapters_Owner::invokeMakeEmpty(machine);
        BOOST_TEST(empty.getStorage().empty());
        BOOST_TEST(empty.getAnswer(machine) == 42);
        owner.setMode(machine, NomadInteger{999});
        BOOST_TEST(owner.getModeAsInteger(machine) == 999);
        BOOST_CHECK(owner.getMode(machine) == adapters_ModeFromInteger(999));
    }
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(inline_structs_preserve_nested_private_and_reference_fields_without_execution_contexts) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileWrapperFixture(runtime);
        runtime.initializeScripts();
        std::optional<adapters_Bundle> retained;
        std::optional<adapters_Child> child;
        {
            auto initialMachine = runtime.createVirtualMachine();
            adaptersHub hub(*initialMachine);
            retained.emplace(hub.invokeMakeBundle(*initialMachine));
            child.emplace(retained->invokeProduceChild(*initialMachine));
        }

        auto machine = runtime.createVirtualMachine();
        BOOST_TEST(retained->getNext(*machine) == 8);
        BOOST_TEST(retained->getNext(*machine) == 9);
        BOOST_TEST(retained->invokeInspect(*machine, 35) == 42);
        BOOST_TEST(child->invokeAppend(*machine, "!") == "child!");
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
        auto data = copy.getData(*machine);
        data.setLabel(NomadString{"copied\0label", 12});
        auto movedData = std::move(data);
        BOOST_CHECK_THROW((void)data.getLabel(), NomadException);
        data = movedData;
        copy.setData(*machine, data);
        BOOST_TEST(retained->getData(*machine).getLabel() == "nested");
        BOOST_TEST(copy.getData(*machine).getLabel() == NomadString("copied\0label", 12));
        BOOST_TEST(copy.getChild(*machine).getObject() == child->getObject());
        BOOST_TEST(copy.invokeInspect(*machine, 1) == 8);
        const auto otherOwner = Runtime::create();
        auto& other = *otherOwner;
        compileWrapperFixture(other);
        other.initializeScripts();
        auto otherMachine = other.createVirtualMachine();
        BOOST_CHECK_THROW((void)copy.toValue(*otherMachine), NomadException);
        BOOST_CHECK_THROW((void)retained->invokeInspect(*otherMachine, 1), NomadException);
        BOOST_CHECK_THROW((void)retained->getNext(*otherMachine), NomadException);
        BOOST_TEST(retained->getNext(*machine) == 10);
        BOOST_CHECK_THROW((void)child->invokeAppend(*otherMachine, "!"), NomadException);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(inline_scalar_and_string_values_do_not_retain_runtime_metadata) {
    std::optional<foreignApi_Data> retained;
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        compileForeignFixture(runtime);
        VirtualMachine machine(&runtime);
        retained.emplace(foreignApi_Data::create(machine, 19, "retained"));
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
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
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
        BOOST_CHECK_THROW((void)adapters_Data::bind(runtime), NomadException);
        BOOST_CHECK_THROW((void)adapters_Bundle::bind(runtime), NomadException);
    }
}

BOOST_AUTO_TEST_CASE(generated_hub_wrappers_share_live_state_and_return_owned_snapshots) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileWrapperFixture(runtime);
    VirtualMachine machine(&runtime);
    adaptersHub hub(machine);
    // Uninitialized internal class slots are not nullable generated references.
    BOOST_CHECK_THROW((void)hub.getOwner(machine), NomadException);
    runtime.initializeScripts();
    adaptersHub alias(machine);
    BOOST_TEST(&hub.getAdapter() == &alias.getAdapter());
    BOOST_TEST(hub.getINITIAL() == 4);
    BOOST_TEST(hub.invokeAdd(machine, 3) == 5);
    BOOST_TEST(alias.getCount() == 5);
    alias.setDoubled(machine, 20);
    BOOST_TEST(hub.getCount() == 10);
    BOOST_TEST(hub.getReadOnly(machine) == 10);
    auto data = hub.getData(machine);
    BOOST_TEST(data.getValue() == 10);
    data.setValue(27);
    BOOST_TEST(hub.getCount() == 10);
    hub.setData(machine, data);
    BOOST_TEST(alias.getCount() == 27);
    auto copied = hub.invokeAcceptData(machine, data);
    copied.setValue(99);
    BOOST_TEST(data.getValue() == 27);
    auto owner = hub.getOwner(machine);
    auto reference = alias.invokeAcceptOwner(machine, owner);
    reference.setActive(machine, false);
    BOOST_TEST(!hub.getOwner(machine).getActive(machine));
    hub.setOwner(machine, reference);
    BOOST_TEST(hub.invokeAppend(machine, "!") == "initial!");
    hub.setText(NomadString("a\0b", 3));
    BOOST_TEST(alias.getText() == NomadString("a\0b", 3));
    BOOST_CHECK(hub.invokeEchoMode(machine, adapters_ModeFromInteger(-1)) == adapters_ModeFromInteger(-1));
    adapters_nestedHub nested(machine);
    BOOST_TEST(nested.invokeEcho(machine, "!") == "nested!");
    BOOST_TEST(hub.getCount() == 27);

    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    compileWrapperFixture(other);
    VirtualMachine otherMachine(&other);
    BOOST_CHECK_THROW((void)hub.invokeAdd(otherMachine, 1), NomadException);
    const auto& adapter = adaptersHub::bind(runtime);
    auto mismatch = adapter.getContract();
    mismatch.variables[0].type = "string";
    BOOST_CHECK_THROW((void)runtime.getScriptBindings().getHubAdapter(mismatch), NomadException);
    BOOST_TEST(&adaptersHub::bind(runtime) == &adapter);
}

BOOST_AUTO_TEST_CASE(hub_adapters_resolve_existing_native_function_overloads) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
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
    VirtualMachine machine(&runtime);
    HubWrapper wrapper(runtime.getScriptBindings().getHubAdapter(contract));
    const InterpreterValue number(runtime.getIntegerType(), RuntimeValue{NomadInteger{7}});
    BOOST_TEST(wrapper.callFunction(machine, 0, {&number, 1}).getValue().getIntegerValue() == 8);
    const auto text = makeBindingStringValue(*runtime.getStringType(), "overload");
    BOOST_TEST(wrapper.callFunction(machine, 1, {&text, 1}).getValue().getStringValue() == "overload");
}

BOOST_AUTO_TEST_SUITE_END()
