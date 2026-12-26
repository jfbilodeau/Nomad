// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <EventRegistrationCopyType.hpp>
#include <LanguageTestFixture.hpp>

#include <nomad/collections/Array1dObject.hpp>

#include <nomad/compiler/Compiler.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterCallFrame.hpp>

#include <nomad/modules/CallbackTypeWrapper.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/Delegate.hpp>
#include <nomad/script/ExecutionStateGuard.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/NativeFunction.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/StructType.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/scope_exit.hpp>
#include <boost/test/unit_test.hpp>

#include <array>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace nomad;
using namespace nomad::test;

static_assert(std::is_same_v<decltype(DelegateDefinition{}.id), DelegateId>);
static_assert(std::is_same_v<decltype(IdentifierDefinition{}.delegateId), DelegateId>);
static_assert(!std::is_convertible_v<NomadId, DelegateId>);
static_assert(!std::is_convertible_v<DelegateId, NomadId>);
static_assert(!std::is_convertible_v<CallableId, DelegateId>);
static_assert(!std::is_convertible_v<DelegateId, CallableId>);
static_assert(!std::is_convertible_v<ConstantId, DelegateId>);
static_assert(!std::is_convertible_v<DelegateId, ConstantId>);
static_assert(!std::is_copy_constructible_v<Closure>);
static_assert(!std::is_copy_assignable_v<Closure>);
static_assert(!std::is_convertible_v<TypeId, DelegateId>);
static_assert(!std::is_invocable_v<decltype(&Runtime::getDelegateDefinition), Runtime&, NomadId>);

namespace {

struct CallbackStore {
    ClosureRef closure;
};

// `test.store callback:(int) -> int` keeps the callback so the test can invoke it once the function has finished.
void registerCallbackNativeFunctions(Runtime& runtime, CallbackStore& store) {
    runtime.registerNativeFunction(
        "test.store",
        [&runtime, &store](VirtualMachine* virtualMachine) {
            store.closure = ClosureRef(virtualMachine->getParameter(0).asObject<Closure>());
        },
        {
            defParameter(
                "callback",
                runtime.getTypeManager().getCallbackType({runtime.getIntegerType()}, runtime.getIntegerType()),
                NomadParamDoc("Callback to store")
            ),
        },
        runtime.getVoidType(),
        NomadDoc("Store a callback")
    );

    runtime.registerNativeFunction(
        "test.storeVoid",
        [&runtime, &store](VirtualMachine* virtualMachine) {
            store.closure = ClosureRef(virtualMachine->getParameter(0).asObject<Closure>());
        },
        {
            defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getVoidType()), NomadParamDoc("Callback to store")),
        },
        runtime.getVoidType(),
        NomadDoc("Store a callback without parameters")
    );

}

FunctionOutcome invokeStoredClosure(
    Runtime& runtime,
    VirtualMachine& machine,
    const CallbackStore& store,
    const std::vector<RuntimeValue>& arguments
) {
    FunctionOutcome outcome;
    outcome.compiled = true;

    if (store.closure == nullptr) {
        outcome.fault = "No callback stored";

        return outcome;
    }

    RuntimeValue result;

    try {
        machine.executeFunction(store.closure.get(), arguments, result);
    } catch (const VirtualMachineException& exception) {
        outcome.fault = exception.what();

        return outcome;
    }

    const auto returnType = store.closure->getFunction()->getReturnType();

    if (returnType != nullptr && !returnType->isVoid()) {
        outcome.returnTypeName = returnType->getTypeName();
        outcome.text = returnType->toString(&result);

        if (returnType == runtime.getIntegerType()) {
            outcome.integerValue = result.getIntegerValue();
        }

        returnType->freeValue(&result);
    }

    return outcome;
}

} // namespace

BOOST_AUTO_TEST_SUITE(language_callbacks)

BOOST_AUTO_TEST_CASE(class_messages_shadow_dynamic_properties_and_chain_class_callbacks) {
    LanguageTestFixture fixture;
    auto legacyReads = 0;
    auto legacyWrites = 0;
    auto& runtime = fixture.getRuntime();
    BOOST_REQUIRE(runtime.registerDynamicVariable(
        "this.number",
        [&](VirtualMachine*, const RuntimeValue&) { ++legacyWrites; },
        [&](VirtualMachine*, RuntimeValue& value) {
            ++legacyReads;
            value.setIntegerValue(-1);
        },
        runtime.getIntegerType(),
        ""
    ).isValid());
    fixture.addFunction("main", R"nomad(
class MessageReceiver
    message Action
    value = 40
    prop number this.value
    set this.value = value
end
class Registration
    fun create
        return keepPair fun
            this.number = 100
        end fun
            this.number = this.number + 2
        end
    end
end
fun keep operation:MessageReceiver.Action
    return operation
end
fun keepPair first:MessageReceiver.Action second:MessageReceiver.Action
    return second
end
receiver = new MessageReceiver
operation = keep fun
    this.number = this.number + 2
end
operation.invoke receiver
registered = Registration.create
registered.invoke receiver
return receiver.number
)nomad");
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 44);
    BOOST_TEST(legacyReads == 0);
    BOOST_TEST(legacyWrites == 0);
}

BOOST_AUTO_TEST_CASE(class_messages_invoke_selected_receivers_and_interoperate_with_host_wrappers) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    };

    LanguageTestFixture fixture;
    fixture.addFunction("main", R"nomad(
class Receiver
    message Measure amount:int return int
    message Equivalent renamed:int return int
    private message Hidden
    number = 40
    callback:Receiver.Measure
    private fun calculate amount:int
        return this.number + amount
    end
    fun named
        return keepReceiver Receiver.calculate
    end
    fun captured offset:int
        return keepReceiver fun amount
            return this.number + amount + offset
        end
    end
end
open class External
    message Measure amount:int return int
    number = 7
    fun calculate amount:int
        return this.number + amount
    end
end
fun keepReceiver callback:Receiver.Measure
    return callback
end
fun equivalent callback:Receiver.Equivalent
    return callback
end
fun keepExternal callback:External.Measure
    return callback
end
fun makeOwnedCallback
    return (new Receiver).named
end
fun unownedCallback amount:int
    return amount
end
fun unownedReceiverCallback receiver:Receiver amount:int
    return receiver.number + amount
end
fun makeReceiver
    return new Receiver
end
receiver = new Receiver
assert Receiver.Measure.isEmpty receiver.callback
receiver.callback = receiver.named
selected = new Receiver
selected.number = 50
assert (receiver.callback.invoke selected 2) == 52
compatible = equivalent receiver.callback
assert (compatible.invoke receiver 3) == 43
captured = Receiver.captured 1
assert (captured.invoke receiver 1) == 42
assert (captured.invoke selected 1) == 52
external = keepExternal External.calculate
assert (external.invoke (new External) 2) == 9
receiver.callback = Receiver.Measure.empty
assert Receiver.Measure.isEmpty receiver.callback
return 0
)nomad");
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* signature = runtime.getTypeByName("Receiver.Measure")->asCallback();
    const auto* other = runtime.getTypeByName("External.Measure")->asCallback();
    BOOST_TEST(signature->getReceiverType() == runtime.getTypeByName("Receiver"));
    BOOST_TEST(signature->sameType(runtime.getTypeByName("Receiver.Equivalent")));
    BOOST_TEST(!signature->sameType(other));
    const auto* ordinary = runtime.getTypeManager().getCallbackType(
        {runtime.getIntegerType()},
        runtime.getIntegerType()
    );
    BOOST_TEST(!signature->sameType(ordinary));
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 0);
    auto& machine = fixture.getVirtualMachine();
    const Interpreter interpreter(machine);
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("makeOwnedCallback"), {});
    const TypeAdapter adapter(runtime, BindingType{
        .name = "Receiver.Measure",
        .methods = {{"invoke", {"Receiver", "int"}, "int"}}
    });
    const CallbackTypeWrapper callback(adapter, value);
    const auto receiver = interpreter.runFunction(runtime.getScriptFunctionId("makeReceiver"), {});
    const std::array arguments{
        receiver,
        InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{2}})
    };
    BOOST_TEST(callback.invoke(machine, arguments).getValue().getIntegerValue() == 42);
    BOOST_CHECK_THROW(CallbackTypeWrapper(adapter, ClosureRef{}).invoke(machine, arguments), NomadException);
    RuntimeValue empty;
    runtime.getConstantValue(runtime.getConstantId("Receiver.Measure.empty"), empty);
    const InterpreterValue emptyEvent(signature, empty);
    BOOST_CHECK_EXCEPTION(
        interpreter.runObjectMethod(
            emptyEvent,
            signature->getMethod("invoke")->getId(),
            arguments
        ),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()}.find("empty") != NomadString::npos;
        }
    );
    const auto unownedReceiver = machine.createClosure(
        &runtime, runtime.getScriptFunctionId("unownedReceiverCallback")
    );
    BOOST_CHECK_EXCEPTION(
        CallbackTypeWrapper(adapter, unownedReceiver),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()}.find("invocation receiver") != NomadString::npos;
        }
    );
    const auto unowned = machine.createClosure(&runtime, runtime.getScriptFunctionId("unownedCallback"));
    BOOST_CHECK_EXCEPTION(
        CallbackTypeWrapper(adapter, unowned),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()}.find("incompatible signature") != NomadString::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(callable_object_bindings_resolve_signatures_without_losing_source_metadata) {
    SystemLanguageTestFixture fixture;
    fixture.addFunction("main", R"nomad(
delegate Measure amount:int return int
fun keep operation:Measure
    return operation
end
fun make offset:int
    return keep fun amount
        return offset + amount
    end
end
operation = make 17
assert operation.name != ""
assert (Measure.invoke 25 operation) == 42
return 0
)nomad");
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    auto& machine = fixture.getVirtualMachine();
    const TypeAdapter adapter(runtime, BindingType{
        .name = "Measure",
        .methods = {{"$invoke", {"int"}, "int"}}
    });
    const auto* signature = runtime.getTypeByName("Measure");
    BOOST_TEST(&adapter.getType() == signature);
    const auto* invocation = runtime.getMethod(adapter.getMethodBinding(0).id);
    BOOST_REQUIRE(invocation != nullptr);
    BOOST_CHECK(invocation->getVisibility() == MemberVisibility::Private);
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 0);
    const Interpreter interpreter(machine);
    const std::array captureArguments{
        InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{17}})
    };
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("make"), captureArguments);
    const ObjectTypeWrapper object(adapter, value.getValue().getObjectValue());
    const std::array arguments{
        InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{25}})
    };
    BOOST_TEST(object.callMethod(adapter, interpreter, 0, arguments).getValue().getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(class_messages_preserve_qualified_types_and_forward_references) {
    const auto outcome = runSource(R"nomad(
fun local callback:api.Receiver.Local
    return callback
end
hub api
    open class Receiver
        message Local amount:int return int
        number = 40
        fun calculate amount:int
            return this.number + amount
        end
    end
end
receiver = new api.Receiver
first = local api.Receiver.calculate
assert (first.invoke receiver 2) == 42
second = local fun amount
    return this.number + amount
end
assert (second.invoke receiver 3) == 43
return 0
)nomad");
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 0);
}

BOOST_AUTO_TEST_CASE(class_messages_reject_invalid_declarations_receivers_captures_and_private_access) {
    for (const auto* source : {
        "message Notice",
        "hub api\nmessage Notice\nend",
        "struct Owner\nmessage Notice\nend",
        "class Owner\nevent Notice\nend",
        "class Owner\nprivate event Notice\nend",
        "class Owner\nend\ndelegate Owner.Notice",
        "struct Owner\nend\ndelegate Owner.Notice",
        "class Owner\ndelegate Notice\nend",
        "class Owner\nmessage Notice\nmessage Notice\nend",
        "class Owner\nmessage Notice\nNotice = 1\nend",
        "class Owner\nmessage Notice\nfun Notice value:int\nend\nend",
        "open class Owner\nNotice = 1\nend\ndelegate Owner.Notice",
        "open class Owner\nend\nmessage Owner.Notice",
        "class Owner\nmessage Notice value:int return int\nend\n"
            "class Other\nfun calculate value:int\nreturn value\nend\nend\n"
            "fun keep callback:Owner.Notice\nreturn callback\nend\nkeep Other.calculate",
        "class Owner\nmessage Notice value:int return int\nend\n"
            "fun keep callback:Owner.Notice\nreturn callback\nend\n"
            "fun plain value:int\nreturn value\nend\nkeep plain",
        "class Owner\nmessage Notice value:int return int\nend\n"
            "delegate Plain value:int return int\nfun keep callback:Owner.Notice\nreturn callback\nend\n"
            "keep Plain.empty",
        "class Owner\nmessage Notice value:int return int\nprivate number = 1\nend\n"
            "fun keep callback:Owner.Notice\nreturn callback\nend\n"
            "keep fun value\nreturn this.number + value\nend",
        "class Owner\nmessage Notice value:int return int\nfun calculate value:int\nreturn value\nend\nend\n"
            "fun keep callback:Owner.Notice\nreturn callback\nend\nkeep bind (new Owner) calculate",
        "class Owner\nprivate message Hidden\nend\nfun outside callback:Owner.Hidden\nend",
        "class Owner\nprivate message Hidden\nend\nvalue = Owner.Hidden.empty",
        "class Owner\nprivate message Hidden\nmessage Public\nend\nOwner.Hidden.isEmpty Owner.Public.empty",
        "class Owner\nmessage Notice value:int return int\nend\n"
            "fun keep callback:Owner.Notice\nreturn callback\nend\n"
            "value = keep fun amount\nreturn amount\nend\nvalue.invoke 2",
        "class Owner\nfield:void\nend",
        "class Owner\nmessage Notice value:int return int\nend\n"
            "fun keep callback:Owner.Notice\nreturn callback\nend\nkeep fun amount\nreturn true\nend"
    }) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(source).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(bind_method_references_evaluate_receivers_once_and_retain_them_after_return) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    };

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    CallbackStore store;
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase == CompilationPhase::Completed) {
            runtime.bindNativeFunction(runtime.getFunctionId("storeBound"), [&store](VirtualMachine* machine) {
                store.closure = ClosureRef(machine->getParameter(0).asObject<Closure>());
            });
        }
    });
    fixture.addFunction("main", R"nomad(
delegate Measure amount:int return int
hub probe
    receivers = 0
    calls = 0
end
class Receiver
    number = 0
    init number:int
        this.number = number
    end
    fun calculate amount:int
        probe.calls = probe.calls + 1
        return this.number + amount
    end
    fun calculate amount:string
        return -1
    end
    fun keepOwnCallback
        return keep bind this calculate
    end
end
fun keep operation:Measure
    return operation
end
foreign fun storeBound operation:Measure
fun createReceiver
    probe.receivers = probe.receivers + 1
    return new Receiver 40
end
operation = keep bind (createReceiver) calculate
assert probe.receivers == 1
assert probe.calls == 0
alias = operation
replacement = new Receiver 100
operation = keep bind replacement calculate
assert (Measure.invoke 2 alias) == 42
assert (Measure.invoke 2 operation) == 102
assert (Measure.invoke 3 (replacement.keepOwnCallback)) == 103
assert probe.receivers == 1
assert probe.calls == 3
storeBound alias
return 0
)nomad");
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    const auto invoked = invokeStoredClosure(
        runtime,
        fixture.getVirtualMachine(),
        store,
        {RuntimeValue{NomadInteger{5}}}
    );
    BOOST_REQUIRE_MESSAGE(!invoked.fault, invoked.fault.value_or(""));
    BOOST_TEST(invoked.integerValue == 45);
}

BOOST_AUTO_TEST_CASE(bind_inline_and_then_callbacks_use_the_selected_receiver_and_ordinary_captures) {
    const auto outcome = runSource(R"nomad(
delegate Measure amount:int return int
fun keep operation:Measure
    return operation
end
class Receiver
    number = 40
end
class Creator
    number = 1000
    fun make target:Receiver offset:int
        return keep bind target fun amount
            nested = keep fun extra
                return this.number + extra + offset
            end
            return Measure.invoke amount nested
        end
    end
end
fun makeThen target:Receiver offset:int
    return keep bind target then amount
    return this.number + amount + offset
end
struct Counter
    number = 7
    fun add amount:int
        this.number = this.number + amount
        return this.number
    end
end
creator = new Creator
target = new Receiver
operation = creator.make target 1
continuation = makeThen target 2
assert (Measure.invoke 1 operation) == 42
assert (Measure.invoke 2 continuation) == 44
assert creator.number == 1000
target.number = 50
assert (Measure.invoke 1 operation) == 52
counter = new Counter
snapshot = keep bind counter add
counter.number = 100
assert (Measure.invoke 2 snapshot) == 9
assert (Measure.invoke 2 snapshot) == 9
assert counter.number == 100
return 0
)nomad");
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 0);
}

BOOST_AUTO_TEST_CASE(bind_supports_native_methods_and_complete_value_arguments_and_results) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    const auto outcome = runSource(R"nomad(
struct BindingPayload
    text = "value"
    number = 7
end
struct BindingEmpty
end
delegate Clean return string
delegate Check text:string return bool
delegate Transform value:BindingPayload empty:BindingEmpty return BindingPayload
fun keepClean callback:Clean
    return callback
end
fun keepCheck callback:Check
    return callback
end
fun keepTransform callback:Transform
    return callback
end
class Processor
    prefix = "bound:"
    fun transform value:BindingPayload empty:BindingEmpty
        value.text = $"{this.prefix}{value.text}"
        value.number = value.number + 2
        return value
    end
end
text = " AbC "
clean = keepClean bind text trim
check = keepCheck bind text contains
assert (Clean.invoke clean) == "AbC"
assert Check.invoke "bC" check
processor = new Processor
transform = keepTransform bind processor transform
source = new BindingPayload
result = Transform.invoke source (new BindingEmpty) transform
assert result.text == "bound:value"
assert result.number == 9
assert source.text == "value"
assert source.number == 7
return 0
)nomad");
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 0);
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(bind_rejects_invalid_receivers_methods_and_callback_signatures) {
    const NomadString prefix =
        "delegate Measure amount:int return int\n"
        "fun keep operation:Measure\nreturn operation\nend\n";
    for (const auto* source : {
        "class Receiver\nfun calculate amount:int\nreturn amount\nend\nend\n"
            "keep bind 1 calculate",
        "class Receiver\nend\nkeep bind (new Receiver) missing",
        "class Receiver\nfun calculate amount:string\nreturn 1\nend\nend\n"
            "keep bind (new Receiver) calculate",
        "class Receiver\nfun calculate amount:int\nreturn \"wrong\"\nend\nend\n"
            "keep bind (new Receiver) calculate",
        "class Receiver\nprivate fun calculate amount:int\nreturn amount\nend\nend\n"
            "keep bind (new Receiver) calculate",
        "class Receiver\nprivate number = 1\nend\n"
            "keep bind (new Receiver) fun value\nreturn this.number + value\nend",
        "class Receiver\nend\nkeep bind (new Receiver) fun\nreturn 1\nend",
        "class Receiver\nend\nkeep bind (new Receiver) fun this\nreturn 1\nend",
        "class Receiver\nend\nfun two first:Measure second:Measure\nend\n"
            "two bind (new Receiver) then value\nreturn value"
    }) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(prefix + source).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(delegate_values_forward_return_and_remain_callable_after_the_creator_returns) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    };

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    CallbackStore store;
    registerCallbackNativeFunctions(runtime, store);
    fixture.getCompiler().registerPhaseHook([&runtime](CompilerContext*, const CompilationPhase phase) {
        if (phase == CompilationPhase::Completed) {
            runtime.bindNativeFunction(runtime.getFunctionId("sameDelegate"), [](VirtualMachine* machine) {
                machine->setBooleanResult(
                    machine->getParameter(0).getObjectValue() == machine->getParameter(1).getObjectValue()
                );
            });
        }
    });
    fixture.addFunction(
        "main",
        "delegate Measure amount:int return int\n"
        "delegate Equivalent renamed:int return int\n"
        "foreign fun sameDelegate first:Measure second:Equivalent return bool\n"
        "fun forward operation:Equivalent\nreturn operation\nend\n"
        "fun make offset:int\n"
        "return forward fun value\nreturn offset + value\nend\nend\n"
        "class Holder\ninit operation:Measure\nthis.operation = operation\nend\nend\n"
        "operation = make 17\ncopy = forward operation\nassert sameDelegate operation copy\n"
        "holder = new Holder copy\n"
        "assert (Measure.invoke 25 holder.operation) == 42\n"
        "test.store holder.operation\nreturn 0"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    const auto result = invokeStoredClosure(
        fixture.getRuntime(), fixture.getVirtualMachine(), store, {RuntimeValue{NomadInteger{25}}}
    );
    BOOST_REQUIRE_MESSAGE(!result.fault.has_value(), result.fault.value_or(""));
    BOOST_TEST(result.integerValue == 42);
    const auto* type = fixture.getRuntime().getTypeByName("Measure");
    BOOST_REQUIRE(type != nullptr);
    BOOST_TEST(type->asClassType()->getMethod("invoke") == nullptr);
    const auto* invocation = type->asCallback()->getMethod("$invoke");
    BOOST_REQUIRE(invocation != nullptr);
    BOOST_CHECK(invocation->getVisibility() == MemberVisibility::Private);
    RuntimeValue receiver;
    receiver.setObjectValue(store.closure.get());
    const InterpreterValue value(type, receiver);
    const InterpreterValue argument(fixture.getRuntime().getIntegerType(), RuntimeValue{NomadInteger{26}});
    const std::array arguments{argument, value};
    const auto invoked = Interpreter(fixture.getVirtualMachine()).runFunction(
        runtime.getFunctionId("Measure.invoke"), arguments
    );
    BOOST_TEST(invoked.getValue().getIntegerValue() == 43);
}

BOOST_AUTO_TEST_CASE(delegate_invoke_supports_struct_empty_owned_results_and_nested_calls) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    };

    const auto outcome = runSource(
        "struct Payload\nnumber = 7\ntext = \"value\"\nend\n"
        "struct Empty\nend\n"
        "delegate Transform value:Payload return Payload\n"
        "delegate PassEmpty value:Empty return Empty\n"
        "delegate Decorate value:string return string\n"
        "fun keepTransform operation:Transform\nreturn operation\nend\n"
        "fun keepEmpty operation:PassEmpty\nreturn operation\nend\n"
        "fun keepText operation:Decorate\nreturn operation\nend\n"
        "suffix = \"saved\"\n"
        "transform = keepTransform fun value\n"
        "value.number = value.number + 1\nvalue.text = $\"{value.text}:{suffix}\"\nreturn value\nend\n"
        "empty = keepEmpty fun value\nreturn value\nend\n"
        "text = keepText fun value\nreturn $\"[{value}]\"\nend\n"
        "original = new Payload\nfirst = Transform.invoke original transform\nsecond = Transform.invoke first transform\n"
        "copy = PassEmpty.invoke (new Empty) empty\n"
        "assert original.number == 7\nassert second.number == 9\n"
        "return Decorate.invoke (Decorate.invoke second.text text) text"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.text == "[[value:saved:saved]]");
}

BOOST_AUTO_TEST_CASE(delegate_invocation_accepts_named_fun_and_then_targets_after_values) {
    for (const auto* callback : {
        "increment",
        "fun value\nreturn value + 1\nend",
        "then value\nreturn value + 1"
    }) {
        const auto outcome = runSource(
            "delegate Measure value:int return int\n"
            "fun increment value:int\nreturn value + 1\nend\n"
            "return Measure.invoke 41 " + NomadString{callback}
        );
        BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 42);
    }

    BOOST_TEST(!compileErrors(
        "delegate Measure value:int return int\nreturn Measure.invoke Measure.empty 41"
    ).empty());
}

BOOST_AUTO_TEST_CASE(delegate_invocation_evaluates_the_target_before_value_arguments_and_invokes_it_once) {
    LanguageTestFixture fixture;
    std::vector<NomadInteger> evaluations;
    BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
        "record", [&](const NomadInteger marker) { evaluations.push_back(marker); }, {{"marker", ""}}, ""
    ).isValid());
    BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
        "readValue",
        [&] {
            evaluations.push_back(2);

            return NomadInteger{41};
        },
        {},
        ""
    ).isValid());
    fixture.addFunction("main",
        "delegate Measure value:int return int\n"
        "fun keep operation:Measure\nreturn operation\nend\n"
        "fun make offset:int\nrecord 1\n"
        "return keep fun value\nrecord 3\nreturn value + offset\nend\nend\n"
        "return Measure.invoke readValue (make 1)"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    BOOST_TEST(evaluations.empty());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    BOOST_TEST(evaluations == std::vector<NomadInteger>({1, 2, 3}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(recursive_delegate_invocation_distinguishes_the_target_from_same_typed_arguments) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    std::vector<NomadInteger> invocations;
    std::vector<ClosureRef> delegates;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "record", [&](const NomadInteger marker) { invocations.push_back(marker); }, {{"marker", ""}}, ""
    ).isValid());
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Completed) {
            return;
        }

        runtime.bindNativeFunction(runtime.getFunctionId("saveRecursive"), [&](VirtualMachine* machine) {
            delegates.emplace_back(machine->getParameter(0).asObject<Closure>());
        });
        runtime.bindNativeFunction(runtime.getFunctionId("sameDelegate"), [](VirtualMachine* machine) {
            machine->setBooleanResult(
                machine->getParameter(0).getObjectValue() == machine->getParameter(1).getObjectValue()
            );
        });
    });
    fixture.addFunction("main",
        "delegate Recursive next:Recursive return Recursive\n"
        "foreign fun saveRecursive operation:Recursive\n"
        "foreign fun sameDelegate first:Recursive second:Recursive return bool\n"
        "fun keep operation:Recursive\nreturn operation\nend\n"
        "fun make marker:int\n"
        "return keep fun next\nrecord marker\nreturn next\nend\nend\n"
        "first = make 1\nsecond = make 2\nsaveRecursive first\nsaveRecursive second\n"
        "returned = Recursive.invoke second first\nassert sameDelegate returned second\nreturn 42"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    BOOST_REQUIRE(delegates.size() == 2u);
    BOOST_TEST(invocations == std::vector<NomadInteger>({1}), boost::test_tools::per_element());
    const auto* type = runtime.getTypeByName("Recursive");
    RuntimeValue argument;
    argument.setObjectValue(delegates[1].get());
    RuntimeValue target;
    target.setObjectValue(delegates[0].get());
    const std::array arguments{InterpreterValue(type, argument), InterpreterValue(type, target)};
    const auto result = Interpreter(fixture.getVirtualMachine()).runFunction(
        runtime.getFunctionId("Recursive.invoke"), arguments
    );
    BOOST_TEST(result.getValue().getObjectValue() == delegates[1].get());
    BOOST_TEST(invocations == std::vector<NomadInteger>({1, 1}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(native_returned_delegate_values_use_a_compatible_delegate_namespace) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    };

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    const auto* type = runtime.getTypeManager().getCallbackType(
        {runtime.getIntegerType()}, runtime.getIntegerType()
    );
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "provideDelegate",
        [&runtime](VirtualMachine* machine) {
            auto closure = machine->createClosure(&runtime, runtime.getScriptFunctionId("increment"));
            machine->getResult().setObjectValue(closure.detach());
        },
        {},
        type,
        ""
    ).isValid());
    fixture.addFunction(
        "main",
        "delegate Measure value:int return int\n"
        "fun increment value:int\nreturn value + 1\nend\nreturn Measure.invoke 41 (provideDelegate)"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
}

BOOST_AUTO_TEST_CASE(void_delegate_invoke_and_forwarded_notification_handlers_keep_captures) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    };

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    CallbackStore store;
    std::vector<NomadInteger> observed;
    registerCallbackNativeFunctions(runtime, store);
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordDelegate",
        [&observed](VirtualMachine* machine) {
            observed.push_back(machine->getIntegerParameter(0));
        },
        {defParameter("value", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    fixture.addFunction(
        "main",
        "delegate Action\ndelegate Signal value:int\n"
        "fun keep operation:Action\nreturn operation\nend\n"
        "foreign fun storeSignal operation:Signal\n"
        "fun install operation:Signal\nstoreSignal operation\nend\n"
        "class Counter\nvalue = 0\nend\ncounter = new Counter\n"
        "operation = keep fun\ncounter.value = counter.value + 1\nend\n"
        "Action.invoke operation\nAction.invoke operation\nassert counter.value == 2\n"
        "offset = 10\ninstall fun value\nrecordDelegate (value + offset)\nend"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    runtime.bindNativeFunction(runtime.getFunctionId("storeSignal"), [&store](VirtualMachine* machine) {
        store.closure = ClosureRef(machine->getParameter(0).asObject<Closure>());
    });
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_REQUIRE(store.closure.get() != nullptr);
    fixture.getVirtualMachine().executeFunction(store.closure.get(), {RuntimeValue{NomadInteger{7}}});
    BOOST_TEST(observed == std::vector<NomadInteger>{17});
}

BOOST_AUTO_TEST_CASE(delegate_invoke_propagates_errors_and_releases_owned_call_storage) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto initialObjects = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == initialObjects);
    };

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    ClosureRef closure;
    const auto* type = runtime.getCallbackType({runtime.getStringType()}, runtime.getStringType());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "retainTextDelegate",
        [&closure](VirtualMachine* machine) {
            closure = ClosureRef(machine->getParameter(0).asObject<Closure>());
        },
        {defParameter("callback", type, "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "failTextDelegate",
        [](VirtualMachine*) {
            throw NomadException("Expected delegate failure");
        },
        {},
        runtime.getStringType(),
        ""
    ).isValid());
    fixture.addFunction(
        "main",
        "delegate TextOperation value:string return string\n"
        "prefix = \"captured\"\nretainTextDelegate fun value\n"
        "assert prefix.length == 8\nreturn failTextDelegate\nend"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_REQUIRE(closure.get() != nullptr);
    RuntimeValue receiver;
    receiver.setObjectValue(closure.get());
    const InterpreterValue callback(type, receiver);
    RuntimeValue argumentValue{NomadString{"input"}};
    const RuntimeValueGuard argumentGuard(*runtime.getStringType(), &argumentValue);
    const InterpreterValue argument(runtime.getStringType(), argumentValue);
    const auto invocation = runtime.getFunctionId("TextOperation.invoke");
    BOOST_REQUIRE(invocation.isValid());
    const std::array arguments{argument, callback};
    const auto objectsBefore = Runtime::getObjectCount();
    const auto argumentReferences = argumentValue.getObjectValue()->getReferenceCount();
    const auto captureReferences = closure->getCaptureValue(0).getObjectValue()->getReferenceCount();
    const Interpreter interpreter(fixture.getVirtualMachine());
    for (auto attempt = 0; attempt < 3; ++attempt) {
        BOOST_CHECK_EXCEPTION(
            static_cast<void>(interpreter.runFunction(invocation, arguments)),
            NomadException,
            [](const NomadException& exception) {
                return NomadString{exception.what()} == "Expected delegate failure";
            }
        );
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
        BOOST_TEST(argumentValue.getObjectValue()->getReferenceCount() == argumentReferences);
        BOOST_TEST(closure->getCaptureValue(0).getObjectValue()->getReferenceCount() == captureReferences);
    }
}

BOOST_AUTO_TEST_CASE(delegate_defaults_are_unbound_and_ordinary_invoke_methods_are_unaffected) {
    LanguageTestFixture fixture;
    fixture.addFunction(
        "main",
        "delegate Action\n"
        "class Holder\ninit value:int\nthis.operation = Action.empty\nend\ninit\nend\nend\n"
        "fun invokeUnbound operation:Action\nAction.invoke operation\nend\n"
        "holder = new Holder\nassert Action.isEmpty holder.operation\nreturn holder.operation"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto defaultValue = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!defaultValue.fault.has_value(), defaultValue.fault.value_or(""));
    BOOST_TEST(defaultValue.returnTypeName == "Action");
    const auto outcome = fixture.execute("invokeUnbound", {RuntimeValue{}});
    BOOST_REQUIRE(outcome.fault.has_value());
    BOOST_TEST(*outcome.fault == "Cannot invoke an empty delegate");

    const auto ordinary = runSource(
        "class Ordinary\nfun invoke value:int\nreturn value + 1\nend\nend\n"
        "fun invoke value:int\nreturn value + 2\nend\n"
        "return (new Ordinary).invoke (invoke 39)"
    );
    BOOST_REQUIRE_MESSAGE(ordinary.compiled, ordinary.diagnostics);
    BOOST_REQUIRE_MESSAGE(!ordinary.fault.has_value(), ordinary.fault.value_or(""));
    BOOST_TEST(ordinary.integerValue == 42);
}

BOOST_AUTO_TEST_CASE(delegate_forwarding_and_invoke_reject_incompatible_signatures) {
    for (const auto* source : {
        "delegate Operation value:int return int\n"
        "fun apply operation:Operation\nreturn Operation.invoke \"wrong\" operation\nend",
        "delegate First value:int return int\ndelegate Second value:float return int\n"
        "fun apply operation:Second\nreturn First.invoke 1 operation\nend",
        "delegate First value:int return int\ndelegate Second value:float return int\n"
        "return First.isEmpty Second.empty",
        "delegate Action\nfun apply operation:Action\noperation.invoke\nend",
        "delegate Action\nfun apply operation:Action\nreturn operation.isEmpty\nend",
        "delegate Action\nreturn new Action",
        "delegate First value:int return int\ndelegate Second value:float return int\n"
        "fun apply operation:First\nreturn operation\nend\n"
        "fun forward operation:Second\nreturn apply operation\nend"
    }) {
        BOOST_TEST(!compileErrors(source).empty());
    }
}

BOOST_AUTO_TEST_CASE(delegate_namespaces_share_empty_values_without_retaining_cleared_captures) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    };

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "liveObjects",
        [](VirtualMachine* machine) {
            machine->setIntegerResult(static_cast<NomadInteger>(Runtime::getObjectCount()));
        },
        {},
        runtime.getIntegerType(),
        ""
    ).isValid());
    fixture.getCompiler().registerPhaseHook([&runtime](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Completed) {
            return;
        }

        runtime.bindNativeFunction(runtime.getFunctionId("references"), [](VirtualMachine* machine) {
            machine->setIntegerResult(machine->getParameter(0).getObjectValue()->getReferenceCount());
        });
    });
    fixture.addFunction(
        "main",
        "hub api\ndelegate Measure value:int return int\ndelegate Equivalent value:int return int\nend\n"
        "class Captured\nnumber = 17\nend\n"
        "foreign fun references value:Captured return int\n"
        "fun keep operation:api.Measure\nreturn operation\nend\n"
        "fun make value:Captured\n"
        "return keep fun amount\nreturn value.number + amount\nend\nend\n"
        "assert api.Measure.isEmpty api.Measure.empty\n"
        "assert api.Equivalent.isEmpty api.Measure.empty\n"
        "assert api.Measure.isEmpty api.Equivalent.empty\n"
        "baseline = liveObjects\n"
        "operation = api.Measure.empty\ncopy = api.Measure.empty\n"
        "assert liveObjects == baseline\n"
        "captured = new Captured\nbefore = references captured\n"
        "operation = make captured\ncopy = operation\n"
        "assert !(api.Measure.isEmpty operation)\n"
        "assert (references captured) == before + 1\n"
        "operation = api.Measure.empty\n"
        "assert api.Measure.isEmpty operation\n"
        "assert (references captured) == before + 1\n"
        "assert (api.Equivalent.invoke 25 copy) == 42\n"
        "copy = api.Measure.empty\n"
        "assert api.Measure.isEmpty copy\n"
        "assert (references captured) == before\nreturn 0"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto* hub = runtime.getHub(runtime.getHubId("api.Measure"));
    BOOST_REQUIRE(hub != nullptr);
    BOOST_REQUIRE(hub->getMember("empty") != nullptr);
    BOOST_REQUIRE(hub->getMember("isEmpty") != nullptr);
    BOOST_REQUIRE(hub->getMember("invoke") != nullptr);
    RuntimeValue empty;
    RuntimeValue repeated;
    RuntimeValue equivalent;
    runtime.getConstantValue(runtime.getConstantId("api.Measure.empty"), empty);
    runtime.getConstantValue(runtime.getConstantId("api.Measure.empty"), repeated);
    runtime.getConstantValue(runtime.getConstantId("api.Equivalent.empty"), equivalent);
    BOOST_REQUIRE(empty.getObjectValue() != nullptr);
    BOOST_TEST(empty.getObjectValue() == repeated.getObjectValue());
    BOOST_TEST(empty.getObjectValue() != equivalent.getObjectValue());
    BOOST_TEST(empty.asObject<Closure>()->isEmpty());
    BOOST_TEST(empty.asObject<Closure>()->getCaptureCount() == 0U);
    const auto beforeExecution = Runtime::getObjectCount();
    for (auto attempt = 0; attempt < 2; ++attempt) {
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(Runtime::getObjectCount() == beforeExecution);
    }
}

BOOST_AUTO_TEST_CASE(empty_delegate_invocation_rejects_all_return_shapes_without_leaks) {
    NomadStringObject::createEmpty()->releaseRef();

    LanguageTestFixture fixture;
    fixture.addFunction(
        "main",
        "struct Payload\ntext = \"value\"\nend\n"
        "struct Empty\nend\n"
        "delegate Action\n"
        "delegate Number return int\n"
        "delegate Text return string\n"
        "delegate Data return Payload\n"
        "delegate Zero return Empty\nreturn 0"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const Interpreter interpreter(fixture.getVirtualMachine());
    const auto objectsBefore = Runtime::getObjectCount();
    for (const auto* name : {"Action", "Number", "Text", "Data", "Zero"}) {
        RuntimeValue empty;
        runtime.getConstantValue(runtime.getConstantId(NomadString{name} + ".empty"), empty);
        const InterpreterValue argument(runtime.getTypeByName(name), empty);
        BOOST_CHECK_EXCEPTION(
            static_cast<void>(interpreter.runFunction(
                runtime.getFunctionId(NomadString{name} + ".invoke"), {&argument, 1}
            )),
            VirtualMachineException,
            [](const VirtualMachineException& exception) {
                return NomadString{exception.what()} == "Cannot invoke an empty delegate";
            }
        );
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(retained_closure_values_survive_copied_host_references) {
    NomadStringObject::createEmpty()->releaseRef();

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    CallbackStore store;
    registerCallbackNativeFunctions(runtime, store);
    fixture.addFunction(
        "main",
        "class RetainedCapture\nvalue = 7\nend\n"
        "captured = new RetainedCapture\n"
        "text = $\"captured {captured.value}\"\n"
        "test.store fun amount\n"
        "assert text == \"captured 7\"\n"
        "captured.value = captured.value + amount\n"
        "return captured.value\nend"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    runtime.initializeScripts();
    const auto objectsBefore = Runtime::getObjectCount();
    for (const auto copyReference : {false, true}) {
        RuntimeValue original;
        RuntimeValue retained;
        BOOST_SCOPE_EXIT_ALL(&) {
            original.freeObjectValue();
            retained.freeObjectValue();
        };

        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_REQUIRE(store.closure.get() != nullptr);
        store.closure->addRef();
        original.setObjectValue(store.closure.get());
        retained.copyObjectValue(original);
        original.freeObjectValue();
        if (copyReference) {
            auto copied = store.closure;
            store.closure.reset();
            BOOST_TEST(copied->getReferenceCount() == 2U);
            copied.reset();
        } else {
            store.closure.reset();
        }

        const auto* closure = retained.asObject<Closure>();
        BOOST_TEST(closure->getReferenceCount() == 1U);
        for (const auto expected : {9, 11}) {
            RuntimeValue result;
            fixture.getVirtualMachine().executeFunction(closure, {RuntimeValue{NomadInteger{2}}}, result);
            BOOST_TEST(result.getIntegerValue() == expected);
        }

        retained.freeObjectValue();
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }
}

BOOST_AUTO_TEST_CASE(source_struct_captures_are_snapshots_across_nested_and_repeated_callback_invocation) {
    NomadStringObject::createEmpty()->releaseRef();

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto* virtualMachine = &fixture.getVirtualMachine();
    std::vector<ClosureRef> callbacks;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "test.keepStructCapture",
        [&](VirtualMachine* active) {
            callbacks.emplace_back(active->getParameter(0).asObject<Closure>());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({runtime.getIntegerType()}, runtime.getIntegerType()), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "test.reenterStructCapture",
        [&](VirtualMachine* active) {
            const auto* callable = active->getCurrentCallable();
            const auto savedResult = active->getResult();
            const auto savedIntermediate = active->getIntermediate();
            const Interpreter interpreter(*active);
            const InterpreterValue argument(runtime.getIntegerType(), active->getParameter(0));
            const auto result = interpreter.runFunction(*callbacks[0], {&argument, 1});
            BOOST_TEST(active->getCurrentCallable() == callable);
            BOOST_TEST(active->getIntegerParameter(0) == 2);
            BOOST_TEST(active->getResult().getIntegerValue() == savedResult.getIntegerValue());
            BOOST_TEST(active->getIntermediate().getIntegerValue() == savedIntermediate.getIntegerValue());
            active->setIntegerResult(result.getValue().getIntegerValue());
        },
        {defParameter("value", runtime.getIntegerType(), "")},
        runtime.getIntegerType(),
        ""
    ).isValid());
    fixture.addFunction("reenterStructCapture", "return test.reenterStructCapture 2");
    fixture.addFunction(
        "main",
        "class CapturedShared\nnumber = 5\nend\n"
        "struct CapturedEmpty\nend\n"
        "struct CapturedSingle\nnumber = 11\nend\n"
        "struct CapturedLeaf\nnumber = 7\ntext = \"captured\"\nshared = new CapturedShared\nend\n"
        "struct CapturedRoot\nleaf = new CapturedLeaf\nempty = new CapturedEmpty\nend\n"
        "fun createStructCallback parameter:CapturedRoot tail:int\n"
        "local = parameter\nempty = new CapturedEmpty\nsingle = new CapturedSingle\n"
        "test.keepStructCapture fun delta\n"
        "local.leaf.number = local.leaf.number + delta\n"
        "parameter.leaf.number = parameter.leaf.number + 1\ncopy = empty\nsingle.number = 53\n"
        "local.leaf.shared.number = local.leaf.shared.number + 1\n"
        "test.keepStructCapture fun amount\n"
        "local.leaf.number = local.leaf.number + amount\n"
        "return local.leaf.number + parameter.leaf.number + tail\nend\n"
        "return local.leaf.number + parameter.leaf.number + tail\nend\n"
        "local.leaf.number = 99\nparameter.leaf.number = 101\nend\n"
        "root = new CapturedRoot\ncreateStructCallback root 3\nroot.leaf.number = 201\nreturn 0"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto iteration = 0; iteration < 3; ++iteration) {
        {
            const auto outcome = fixture.execute("main");
            BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
            BOOST_REQUIRE(callbacks.size() == 1U);
            const auto* original = callbacks[0].get();
            const auto* function = original->getFunction();
            const auto localId = function->getCaptureId("local");
            const auto parameterId = function->getCaptureId("parameter");
            const auto emptyId = function->getCaptureId("empty");
            const auto singleId = function->getCaptureId("single");
            BOOST_REQUIRE(localId != NOMAD_INVALID_ID);
            BOOST_REQUIRE(parameterId != NOMAD_INVALID_ID);
            BOOST_REQUIRE(emptyId != NOMAD_INVALID_ID);
            BOOST_REQUIRE(singleId != NOMAD_INVALID_ID);
            BOOST_TEST(original->getCaptureStorage(toNomadIndex(localId))[0].getIntegerValue() == 7);
            BOOST_TEST(original->getCaptureStorage(toNomadIndex(parameterId))[0].getIntegerValue() == 7);
            BOOST_TEST(original->getCaptureStorage(toNomadIndex(emptyId)).data() == nullptr);
            BOOST_TEST(original->getCaptureStorage(toNomadIndex(singleId)).size() == 1U);
            auto machine = runtime.createVirtualMachine();
            const Interpreter interpreter(*machine);
            const InterpreterValue delta(runtime.getIntegerType(), RuntimeValue{NomadInteger{2}});
            machine->pushInteger(1234);
            machine->setIntegerResult(41);
            machine->setIntegerIntermediate(43);
            for (auto invocation = 0; invocation < 2; ++invocation) {
                const auto result = interpreter.runFunction(*original, {&delta, 1});
                BOOST_TEST(result.getValue().getIntegerValue() == 20);
                BOOST_TEST(original->getCaptureStorage(toNomadIndex(localId))[0].getIntegerValue() == 7);
                BOOST_TEST(original->getCaptureStorage(toNomadIndex(parameterId))[0].getIntegerValue() == 7);
                BOOST_TEST(original->getCaptureStorage(toNomadIndex(singleId))[0].getIntegerValue() == 11);
                const auto nested = interpreter.runFunction(*callbacks.back(), {&delta, 1});
                BOOST_TEST(nested.getValue().getIntegerValue() == 22);
                BOOST_TEST(machine->getIntegerResult() == 41);
                BOOST_TEST(machine->getIntegerIntermediate() == 43);
                BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
            }

            RuntimeValue rawResult;
            virtualMachine->executeFunction(original, {RuntimeValue{NomadInteger{2}}}, rawResult);
            BOOST_TEST(rawResult.getIntegerValue() == 20);
            BOOST_TEST(original->getCaptureStorage(toNomadIndex(localId))[2].getObjectValue() ==
                original->getCaptureStorage(toNomadIndex(parameterId))[2].getObjectValue());
            auto* shared = static_cast<ScriptObject*>(
                original->getCaptureStorage(toNomadIndex(localId))[2].getObjectValue()
            );
            BOOST_TEST(shared->getFieldStorage(0)[0].getIntegerValue() == 8);
            const auto reentered = fixture.execute("reenterStructCapture");
            BOOST_REQUIRE_MESSAGE(!reentered.fault.has_value(), reentered.fault.value_or(""));
            BOOST_TEST(reentered.integerValue == 20);
            BOOST_TEST(shared->getFieldStorage(0)[0].getIntegerValue() == 9);
            machine->pop1();
        }

        callbacks.clear();
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }

}

BOOST_AUTO_TEST_CASE(source_struct_and_empty_receiver_captures_copy_this_without_writeback) {
    NomadStringObject::createEmpty()->releaseRef();

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto* virtualMachine = &fixture.getVirtualMachine();
    std::vector<ClosureRef> callbacks;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "test.keepReceiverCapture",
        [&](VirtualMachine* active) {
            callbacks.emplace_back(active->getParameter(0).asObject<Closure>());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType()), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    fixture.addFunction(
        "main",
        "struct SourceReceiver\nnumber = 7\ntext = \"receiver\"\n"
        "fun keep\n"
        "test.keepReceiverCapture fun\nthis.number = this.number + 1\nreturn this.number\nend\n"
        "this.number = 99\nend\nend\n"
        "struct SourceEmptyReceiver\n"
        "fun keep\n"
        "test.keepReceiverCapture fun\ncopy = this\nreturn 17\nend\nend\nend\n"
        "receiver = new SourceReceiver\nreceiver.keep\nassert receiver.number == 99\n"
        "(new SourceEmptyReceiver).keep\nreturn 0"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto iteration = 0; iteration < 3; ++iteration) {
        {
            const auto outcome = fixture.execute("main");
            BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
            BOOST_REQUIRE(callbacks.size() == 2U);
            auto machine = runtime.createVirtualMachine();
            const Interpreter interpreter(*machine);
            for (auto invocation = 0; invocation < 2; ++invocation) {
                BOOST_TEST(interpreter.runFunction(*callbacks[0], {}).getValue().getIntegerValue() == 8);
                BOOST_TEST(interpreter.runFunction(*callbacks[1], {}).getValue().getIntegerValue() == 17);
            }

            BOOST_TEST(callbacks[0]->getCaptureStorage(0)[0].getIntegerValue() == 7);
            BOOST_TEST(callbacks[1]->getCaptureStorage(0).data() == nullptr);
            RuntimeValue result;
            virtualMachine->executeFunction(callbacks[0].get(), {}, result);
            BOOST_TEST(result.getIntegerValue() == 8);
            virtualMachine->executeFunction(callbacks[1].get(), {}, result);
            BOOST_TEST(result.getIntegerValue() == 17);
        }

        callbacks.clear();
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }

}

BOOST_AUTO_TEST_CASE(typed_closures_accept_complete_arguments_and_return_owned_structs_after_the_vm_is_destroyed) {
    NomadStringObject::createEmpty()->releaseRef();

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto* virtualMachine = &fixture.getVirtualMachine();
    const auto valueId = runtime.registerStruct("TypedCallbackValue");
    const auto* type = runtime.getTypeByName("TypedCallbackValue");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(valueId, "number", runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(valueId, "text", runtime.getStringType()).isValid());
    const auto emptyId = runtime.registerStruct("TypedCallbackEmpty");
    const auto* emptyType = runtime.getTypeByName("TypedCallbackEmpty");
    runtime.getTypeManager().finalizeCompositeFieldLayout(valueId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    BOOST_REQUIRE(runtime.registerNativeStructConstructor(valueId, {
        .parameters = {},
        .function = [](VirtualMachine* active) {
            active->getStorageParameter(0, 0).setIntegerValue(7);
            active->getStorageParameter(0, 1).setStringValue("callback");
        }
    }).isValid());
    BOOST_REQUIRE(runtime.registerNativeStructConstructor(emptyId, {
        .parameters = {}, .function = [](VirtualMachine*) {}
    }).isValid());
    std::vector<ClosureRef> callbacks;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "test.keepTypedCallback",
        [&](VirtualMachine* active) {
            callbacks.emplace_back(active->getParameter(0).asObject<Closure>());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({type, emptyType, runtime.getIntegerType()}, type), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "test.keepEmptyCallback",
        [&](VirtualMachine* active) {
            callbacks.emplace_back(active->getParameter(0).asObject<Closure>());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({emptyType}, emptyType), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "test.keepVoidCallback",
        [&](VirtualMachine* active) {
            callbacks.emplace_back(active->getParameter(0).asObject<Closure>());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({type}, runtime.getVoidType()), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    fixture.addFunction(
        "main",
        "captured = new TypedCallbackValue\nempty = new TypedCallbackEmpty\n"
        "test.keepTypedCallback fun value emptyArgument delta\n"
        "value.number = value.number + captured.number + delta\n"
        "value.text = \"returned\"\ncaptured.number = 99\nreturn value\nend\n"
        "test.keepEmptyCallback fun value\ncopy = empty\nreturn value\nend\n"
        "test.keepVoidCallback fun value\nvalue.number = 99\ncopy = captured\nend\n"
        "captured.number = 123\nreturn 0"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto iteration = 0; iteration < 3; ++iteration) {
        {
            std::optional<InterpreterValue> retained;
            {
                const auto outcome = fixture.execute("main");
                BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
                BOOST_REQUIRE(callbacks.size() == 3U);
                auto machine = runtime.createVirtualMachine();
                const Interpreter interpreter(*machine);
                const auto input = interpreter.construct(type->asCompositeType()->getConstructors()[0]->getId(), {});
                const InterpreterValue empty(emptyType, std::span<const RuntimeValue>{});
                const InterpreterValue delta(runtime.getIntegerType(), RuntimeValue{NomadInteger{3}});
                const std::array arguments{input, empty, delta};
                machine->pushInteger(1234);
                machine->setIntegerResult(41);
                machine->setIntegerIntermediate(43);
                retained = interpreter.runFunction(*callbacks[0], arguments);
                BOOST_TEST(retained->getStorage()[0].getIntegerValue() == 17);
                BOOST_TEST(retained->getStorage()[1].getStringValue() == "returned");
                BOOST_TEST(retained->getStorage().data() != input.getStorage().data());
                BOOST_TEST(input.getStorage()[0].getIntegerValue() == 7);
                BOOST_TEST(input.getStorage()[1].getStringValue() == "callback");
                BOOST_TEST(callbacks[0]->getCaptureStorage(0)[0].getIntegerValue() == 7);
                const auto repeated = interpreter.runFunction(*callbacks[0], arguments);
                BOOST_TEST(repeated.getStorage()[0].getIntegerValue() == 17);
                const auto emptyResult = interpreter.runFunction(*callbacks[1], {&empty, 1});
                BOOST_TEST(emptyResult.getType() == emptyType);
                BOOST_TEST(emptyResult.getStorage().data() == nullptr);
                BOOST_TEST(interpreter.runFunction(*callbacks[2], {&input, 1}).getType()->isVoid());
                BOOST_TEST(input.getStorage()[0].getIntegerValue() == 7);
                BOOST_CHECK_THROW(static_cast<void>(interpreter.runFunction(*callbacks[0], {})), std::invalid_argument);
                const std::array wrongArguments{input, delta, delta};
                BOOST_CHECK_THROW(
                    static_cast<void>(interpreter.runFunction(*callbacks[0], wrongArguments)),
                    std::invalid_argument
                );
                const auto foreignRuntimeOwner = Runtime::create();
                auto& foreignRuntime = *foreignRuntimeOwner;
                auto foreignMachine = foreignRuntime.createVirtualMachine();
                BOOST_CHECK_THROW(
                    static_cast<void>(Interpreter{*foreignMachine}.runFunction(*callbacks[0], arguments)),
                    std::invalid_argument
                );
                RuntimeValue rawResult{NomadInteger{71}};
                BOOST_CHECK_THROW(virtualMachine->executeFunction(callbacks[0].get(), {}, rawResult), std::invalid_argument);
                BOOST_TEST(rawResult.getIntegerValue() == 71);
                BOOST_CHECK_THROW(
                    virtualMachine->executeFunction(callbacks[2].get(), {RuntimeValue{NomadInteger{3}}}),
                    std::invalid_argument
                );
                BOOST_TEST(machine->getIntegerResult() == 41);
                BOOST_TEST(machine->getIntegerIntermediate() == 43);
                BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
                machine->pop1();
            }

            callbacks.clear();
            BOOST_TEST(retained->getStorage()[0].getIntegerValue() == 17);
            BOOST_TEST(retained->getStorage()[1].getStringValue() == "returned");
            BOOST_TEST(retained->getStorage()[1].getObjectValue()->getReferenceCount() == 2U);
        }

        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }

}

BOOST_AUTO_TEST_CASE(aggregate_and_scalar_callbacks_complete_after_stop_and_restore_frames) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    std::vector<ClosureRef> callbacks;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "test.keepCompletedCallback",
        [&](VirtualMachine* active) {
            callbacks.emplace_back(active->getParameter(0).asObject<Closure>());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType()), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "test.stopCallback",
        [](VirtualMachine* active) { active->stop(RuntimeValue{NomadInteger{37}}); },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    fixture.addFunction("main",
        "struct CompletedCaptureEmpty\nend\nempty = new CompletedCaptureEmpty\n"
        "test.keepCompletedCallback fun\ncopy = empty\ntest.stopCallback\nreturn 17\nend\n"
        "test.keepCompletedCallback fun\ntest.stopCallback\nreturn 17\nend\nreturn 0");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_REQUIRE(callbacks.size() == 2U);
    for (const auto initiallyRunning : {false, true}) {
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        machine->pushInteger(1234);
        for (const auto& callback : callbacks) {
            auto before = machine->captureExecutionState();
            before.running = initiallyRunning;
            machine->restoreExecutionState(before);
            machine->setIntegerResult(41);
            machine->setIntegerIntermediate(43);
            BOOST_TEST(interpreter.runFunction(*callback, {}).getValue().getIntegerValue() == 37);
            const auto after = machine->captureExecutionState();
            BOOST_TEST(after.stackIndex == before.stackIndex);
            BOOST_TEST(after.parameterIndex == before.parameterIndex);
            BOOST_TEST(after.variableIndex == before.variableIndex);
            BOOST_TEST(after.instructionIndex == before.instructionIndex);
            BOOST_TEST(after.running == before.running);
            BOOST_TEST(machine->getIntegerResult() == 41);
            BOOST_TEST(machine->getIntegerIntermediate() == 43);
            BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
            RuntimeValue rawResult;
            machine->executeFunction(callback.get(), {}, rawResult);
            BOOST_TEST(rawResult.getIntegerValue() == 37);
            BOOST_TEST(machine->captureExecutionState().stackIndex == before.stackIndex);
            BOOST_TEST(machine->isRunning() == initiallyRunning);
        }

        machine->pop1();
    }

}

BOOST_AUTO_TEST_CASE(callback_values_copy_struct_captures_and_release_them_after_failures) {
    NomadStringObject::createEmpty()->releaseRef();

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto* virtualMachine = &fixture.getVirtualMachine();
    CallbackStore store;
    registerCallbackNativeFunctions(runtime, store);
    auto failCallback = false;
    std::vector<NomadInteger> observed;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "test.observeStructEvent",
        [&](VirtualMachine* active) {
            observed.push_back(active->getIntegerParameter(0));
            if (failCallback) {
                throw NomadException("Captured event callback failed");
            }

        },
        {defParameter("value", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    fixture.addFunction(
        "main",
        "struct EventCaptureValue\nnumber = 7\ntext = \"event\"\nend\n"
        "captured = new EventCaptureValue\n"
        "test.store fun value\n"
        "captured.number = captured.number + value\ntest.observeStructEvent captured.number\nreturn 0\nend\n"
        "captured.number = 99\nreturn 0"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto iteration = 0; iteration < 3; ++iteration) {
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_REQUIRE(store.closure.get() != nullptr);
        observed.clear();
        const auto live = Runtime::getObjectCount();
        virtualMachine->executeFunction(store.closure.get(), {RuntimeValue{NomadInteger{2}}});
        virtualMachine->executeFunction(store.closure.get(), {RuntimeValue{NomadInteger{2}}});
        failCallback = true;
        BOOST_CHECK_THROW(
            virtualMachine->executeFunction(store.closure.get(), {RuntimeValue{NomadInteger{2}}}),
            NomadException
        );
        failCallback = false;
        BOOST_TEST(observed.size() == 3U);
        for (const auto value : observed) {
            BOOST_TEST(value == 9);
        }

        BOOST_TEST(store.closure->getCaptureStorage(0)[0].getIntegerValue() == 7);
        BOOST_TEST(Runtime::getObjectCount() == live);
        store.closure.reset();
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }

}

BOOST_AUTO_TEST_CASE(closure_storage_adopts_complete_slots_and_preserves_logical_empty_and_struct_captures) {
    NomadStringObject::createEmpty()->releaseRef();

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto emptyId = runtime.registerStruct("ClosureStorageEmpty");
    const auto* empty = runtime.getTypeByName("ClosureStorageEmpty");
    const auto singleId = runtime.registerStruct("ClosureStorageSingle");
    const auto* single = runtime.getTypeByName("ClosureStorageSingle");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(singleId, "number", runtime.getIntegerType()).isValid());
    const auto valueId = runtime.registerStruct("ClosureStorageValue");
    const auto* type = runtime.getTypeByName("ClosureStorageValue");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(valueId, "number", runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(valueId, "text", runtime.getStringType()).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(singleId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(valueId);
    ScriptFunction function(CallableId{}, "captureStorage", "", "");
    function.addParameter("explicit", runtime.getIntegerType(), "");
    function.createCapture(VariableId{0}, "empty", empty);
    function.createCapture(VariableId{1}, "value", type);
    function.createCapture(VariableId{2}, "single", single);
    function.createCapture(VariableId{3}, "scalar", runtime.getIntegerType());
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto index = 0; index < 3; ++index) {
        {
            std::vector<RuntimeValue> storage{
                RuntimeValue{NomadInteger{17}},
                RuntimeValue{NomadString{"owned capture"}},
                RuntimeValue{NomadInteger{23}},
                RuntimeValue{NomadInteger{29}}
            };
            const auto* address = storage.data();
            const Closure closure(&function, std::move(storage));
            BOOST_TEST(storage.empty());
            BOOST_TEST(closure.getCaptureCount() == 4U);
            BOOST_TEST(closure.getCaptureType(0) == empty);
            BOOST_TEST(closure.getCaptureStorage(0).data() == nullptr);
            BOOST_TEST(closure.getCaptureStorage(1).data() == address);
            BOOST_TEST(closure.getCaptureStorage(1).size() == 2U);
            BOOST_TEST(closure.getCaptureStorage(1)[0].getIntegerValue() == 17);
            BOOST_TEST(closure.getCaptureStorage(1)[1].getStringValue() == "owned capture");
            BOOST_TEST(closure.getCaptureStorage(2).size() == 1U);
            BOOST_TEST(closure.getCaptureStorage(2)[0].getIntegerValue() == 23);
            BOOST_TEST(closure.getCaptureType(2) == single);
            BOOST_TEST(closure.getCaptureValue(3).getIntegerValue() == 29);
            for (auto capture = NomadIndex{0}; capture < 3; ++capture) {
                BOOST_CHECK_THROW(static_cast<void>(closure.getCaptureValue(capture)), std::invalid_argument);
            }

            BOOST_CHECK_THROW(static_cast<void>(closure.getCaptureStorage(4)), std::out_of_range);
            BOOST_CHECK_THROW(static_cast<void>(closure.getCaptureValue(4)), std::out_of_range);
            BOOST_CHECK_THROW(static_cast<void>(closure.getCaptureType(4)), std::out_of_range);
        }

        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }

    ScriptFunction emptyFunction(CallableId{}, "emptyCaptureStorage", "", "");
    emptyFunction.createCapture(VariableId{0}, "empty", empty);
    auto emptyClosure = ClosureRef::adopt(new Closure(&emptyFunction));
    BOOST_TEST(emptyClosure->getCaptureCount() == 1U);
    BOOST_TEST(emptyClosure->getCaptureType(0) == empty);
    BOOST_TEST(emptyClosure->getCaptureStorage(0).data() == nullptr);
    emptyClosure.reset();
    std::vector<RuntimeValue> rejected{RuntimeValue{NomadString{"still caller owned"}}};
    BOOST_CHECK_THROW((Closure{nullptr, std::move(rejected)}), std::invalid_argument);
    BOOST_TEST(rejected.size() == 1U);
    BOOST_CHECK_THROW((Closure{&function, std::move(rejected)}), std::invalid_argument);
    BOOST_TEST(rejected.size() == 1U);
    BOOST_CHECK_THROW((Closure{&emptyFunction, std::move(rejected)}), std::invalid_argument);
    ScriptFunction invalidTypeFunction(CallableId{}, "invalidCaptureStorage", "", "");
    invalidTypeFunction.createCapture(VariableId{0}, "unresolved", nullptr);
    BOOST_CHECK_THROW((Closure{&invalidTypeFunction, std::move(rejected)}), std::invalid_argument);
    ScriptFunction voidTypeFunction(CallableId{}, "voidCaptureStorage", "", "");
    voidTypeFunction.createCapture(VariableId{0}, "invalid", runtime.getVoidType());
    BOOST_CHECK_THROW((Closure{&voidTypeFunction, std::move(rejected)}), std::invalid_argument);
    BOOST_TEST(rejected.size() == 1U);
    BOOST_TEST(rejected[0].getObjectValue()->getReferenceCount() == 1U);
    rejected[0].freeObjectValue();
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(frame_and_closure_captures_copy_complete_ranges_and_keep_empty_positions) {
    NomadStringObject::createEmpty()->releaseRef();

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto sharedId = runtime.registerClass("FrameCaptureShared", ClassMode::Closed);
    const auto* shared = runtime.getTypeByName("FrameCaptureShared")->asClassType();
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(sharedId, "number", runtime.getIntegerType()).isValid());
    const auto leafId = runtime.registerStruct("FrameCaptureLeaf");
    const auto* leaf = runtime.getTypeByName("FrameCaptureLeaf");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(leafId, "number", runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(leafId, "text", runtime.getStringType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(leafId, "shared", shared).isValid());
    const auto valueId = runtime.registerStruct("FrameCaptureValue");
    const auto* type = runtime.getTypeByName("FrameCaptureValue");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(valueId, "leaf", leaf).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(valueId, "suffix", runtime.getIntegerType()).isValid());
    const auto emptyId = runtime.registerStruct("FrameCaptureEmpty");
    const auto* empty = runtime.getTypeByName("FrameCaptureEmpty");
    runtime.getTypeManager().finalizeCompositeFieldLayout(sharedId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(valueId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    const auto parentId = runtime.registerScriptFunction(
        "captureStorageParent",
        "captures.nomad",
        ""
    );
    auto* parent = runtime.getScriptFunction(parentId);
    parent->addParameter("head", runtime.getIntegerType(), "");
    parent->addParameter("value", type, "");
    parent->addParameter("empty", empty, "");
    parent->addParameter("tail", runtime.getIntegerType(), "");
    const auto emptyVariable = parent->registerVariable("localEmpty", empty);
    const auto valueVariable = parent->registerVariable("localValue", type);
    const auto tailVariable = parent->registerVariable("localTail", runtime.getIntegerType());
    parent->setReturnType(runtime.getVoidType());
    const auto descriptorId = runtime.registerScriptFunction(
        "captureStorageDescriptor",
        "captures.nomad",
        ""
    );
    auto* descriptor = runtime.getScriptFunction(descriptorId);
    descriptor->setParentId(parentId);
    descriptor->setReturnType(runtime.getVoidType());
    descriptor->createCapture(NomadId{3}, "tail", runtime.getIntegerType());
    descriptor->createCapture(emptyVariable, "localEmpty", empty);
    descriptor->createCapture(valueVariable, "localValue", type);
    descriptor->createCapture(NomadId{2}, "empty", empty);
    descriptor->createCapture(NomadId{1}, "value", type);
    descriptor->createCapture(tailVariable, "localTail", runtime.getIntegerType());
    auto currentFrame = true;
    std::span<const RuntimeValue> localSource;
    ClosureRef closure;
    const auto probeId = runtime.registerNativeFunction(
        "test.captureStorageProbe",
        [&](VirtualMachine* active) {
            const auto savedResult = active->getResult();
            const auto savedIntermediate = active->getIntermediate();
            if (currentFrame) {
                std::vector<RuntimeValue> scratch(type->getAssignmentScratchSize());
                type->assignValue(
                    localSource.data(),
                    active->getLocalStorage(parent->getVariableOffset(valueVariable), type->getSize()).data(),
                    scratch.data()
                );
                active->getLocalStorage(parent->getVariableOffset(tailVariable), 1)[0].setIntegerValue(79);
                const InterpreterCallFrame frame(*active, *descriptor);
                const ExecutionStateGuard state(*active);
                active->enterNativeFrame();
                const auto localCapture = active->getParameterStorage(
                    descriptor->getParameterOffset(2),
                    type->getSize()
                );
                const auto parameterCapture = active->getParameterStorage(
                    descriptor->getParameterOffset(4),
                    type->getSize()
                );
                BOOST_TEST(active->getParameter(descriptor->getParameterOffset(0)).getIntegerValue() == 23);
                BOOST_TEST(active->getParameterStorage(descriptor->getParameterOffset(1), 0).data() == nullptr);
                BOOST_TEST(localCapture[0].getIntegerValue() == 31);
                BOOST_TEST(localCapture[1].getStringValue() == "local owned");
                BOOST_TEST(localCapture[3].getIntegerValue() == 47);
                BOOST_TEST(active->getParameterStorage(descriptor->getParameterOffset(3), 0).data() == nullptr);
                BOOST_TEST(parameterCapture[0].getIntegerValue() == 17);
                BOOST_TEST(parameterCapture[1].getStringValue() == "parameter owned");
                BOOST_TEST(parameterCapture[3].getIntegerValue() == 43);
                BOOST_TEST(active->getParameter(descriptor->getParameterOffset(5)).getIntegerValue() == 79);
                BOOST_TEST(localCapture[2].getObjectValue() == parameterCapture[2].getObjectValue());
                localCapture[0].setIntegerValue(83);
                parameterCapture[0].setIntegerValue(89);
                const auto originalLocal = active->getLocalStorage(
                    parent->getVariableOffset(valueVariable),
                    type->getSize()
                );
                const auto originalParameter = active->getEnclosingParameterStorage(
                    parent->getParameterOffset(1),
                    type->getSize()
                );
                BOOST_TEST(originalLocal[0].getIntegerValue() == 31);
                BOOST_TEST(originalParameter[0].getIntegerValue() == 17);
                currentFrame = false;

                return;
            }

            closure = active->createClosure(&runtime, descriptorId);
            active->getLocalStorage(parent->getVariableOffset(valueVariable), type->getSize())[0].setIntegerValue(99);
            active->getEnclosingParameterStorage(parent->getParameterOffset(1), type->getSize())[0].setIntegerValue(101);
            auto* object = static_cast<ScriptObject*>(closure->getCaptureStorage(2)[2].getObjectValue());
            object->getFieldStorage(0)[0].setIntegerValue(123);
            BOOST_TEST(active->getResult().getIntegerValue() == savedResult.getIntegerValue());
            BOOST_TEST(active->getIntermediate().getIntegerValue() == savedIntermediate.getIntegerValue());
        },
        {},
        runtime.getVoidType(),
        ""
    );
    BOOST_REQUIRE(probeId.isValid());
    const auto probe = runtime.registerInstruction(
        "test.captureCurrentStorage",
        [](VirtualMachine* active) {
            const auto* function = active->getRuntime()->getFunction(
                active->getRuntime()->getFunctionId("test.captureStorageProbe")
            )->asNativeFunction();
            function->getFn()(active);
        },
        "",
        {}
    );
    auto compiler = runtime.createCompiler();
    parent->setFunctionStart(runtime.getInstructions().size());
    compiler->addFunctionEntry(parent);
    compiler->addOpCode(probe);
    compiler->addOpCode(OpCodes::op_call_native_function);
    compiler->addId(probeId.id);
    compiler->addFunctionReturn(parent);
    parent->setFunctionEnd(runtime.getInstructions().size());
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto iteration = 0; iteration < 3; ++iteration) {
        {
            RuntimeValue object;
            object.setObjectValue(new ScriptObject(shared));
            std::array<RuntimeValue, 4> parameterValues{
                RuntimeValue{NomadInteger{17}},
                RuntimeValue{NomadString{"parameter owned"}},
                RuntimeValue{},
                RuntimeValue{NomadInteger{43}}
            };
            std::array<RuntimeValue, 4> localValues{
                RuntimeValue{NomadInteger{31}},
                RuntimeValue{NomadString{"local owned"}},
                RuntimeValue{},
                RuntimeValue{NomadInteger{47}}
            };
            parameterValues[2].copyObjectValue(object);
            localValues[2].copyObjectValue(object);
            const InterpreterValue parameter(type, parameterValues);
            const InterpreterValue local(type, localValues);
            type->freeValue(parameterValues.data());
            type->freeValue(localValues.data());
            object.freeObjectValue();
            localSource = local.getStorage();
            const std::array arguments{
                InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{19}}),
                parameter,
                InterpreterValue(empty, std::span<const RuntimeValue>{}),
                InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{23}})
            };
            auto machine = runtime.createVirtualMachine();
            machine->setIntegerResult(41);
            machine->setIntegerIntermediate(43);
            const Interpreter interpreter(*machine);
            currentFrame = true;
            BOOST_TEST(interpreter.runFunction(parentId, arguments).getType()->isVoid());
            BOOST_TEST(machine->getIntegerResult() == 41);
            BOOST_TEST(machine->getIntegerIntermediate() == 43);
            BOOST_REQUIRE(closure.get() != nullptr);
            BOOST_TEST(closure->getCaptureCount() == 6U);
            BOOST_TEST(closure->getCaptureValue(0).getIntegerValue() == 23);
            BOOST_TEST(closure->getCaptureType(1) == empty);
            BOOST_TEST(closure->getCaptureStorage(1).data() == nullptr);
            BOOST_TEST(closure->getCaptureStorage(2)[0].getIntegerValue() == 31);
            BOOST_TEST(closure->getCaptureStorage(2).size() == 4U);
            BOOST_TEST(closure->getCaptureStorage(2)[1].getStringValue() == "local owned");
            BOOST_TEST(closure->getCaptureStorage(2)[3].getIntegerValue() == 47);
            BOOST_TEST(closure->getCaptureStorage(3).data() == nullptr);
            BOOST_TEST(closure->getCaptureStorage(4)[0].getIntegerValue() == 17);
            BOOST_TEST(closure->getCaptureStorage(4)[1].getStringValue() == "parameter owned");
            BOOST_TEST(closure->getCaptureStorage(4)[3].getIntegerValue() == 43);
            BOOST_TEST(closure->getCaptureValue(5).getIntegerValue() == 79);
            BOOST_TEST(closure->getCaptureStorage(2).data() != local.getStorage().data());
            BOOST_TEST(closure->getCaptureStorage(4).data() != parameter.getStorage().data());
            BOOST_TEST(closure->getCaptureStorage(2)[2].getObjectValue() == parameter.getStorage()[2].getObjectValue());
            BOOST_TEST(static_cast<ScriptObject*>(parameter.getStorage()[2].getObjectValue())
                ->getFieldStorage(0)[0].getIntegerValue() == 123);
        }

        BOOST_TEST(closure->getCaptureStorage(2)[1].getStringValue() == "local owned");
        BOOST_TEST(closure->getCaptureStorage(2)[1].getObjectValue()->getReferenceCount() == 1U);
        closure.reset();
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }

}

BOOST_AUTO_TEST_CASE(receiver_captures_copy_borrowed_struct_storage_and_preserve_class_reference_identity) {
    NomadStringObject::createEmpty()->releaseRef();

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto valueId = runtime.registerStruct("ReceiverCaptureValue");
    const auto* type = runtime.getTypeByName("ReceiverCaptureValue");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(valueId, "number", runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(valueId, "text", runtime.getStringType()).isValid());
    const auto emptyId = runtime.registerStruct("ReceiverCaptureEmpty");
    const auto* empty = runtime.getTypeByName("ReceiverCaptureEmpty");
    const auto ownerId = runtime.registerClass("ReceiverCaptureOwner", ClassMode::Closed);
    const auto* owner = runtime.getTypeByName("ReceiverCaptureOwner")->asClassType();
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(ownerId, "number", runtime.getIntegerType()).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(valueId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(ownerId);
    ClosureRef closure;
    CallableId descriptorId;
    auto currentFrame = true;
    const auto probeId = runtime.registerNativeFunction(
        "test.captureReceiverProbe",
        [&](VirtualMachine* active) {
            const auto* descriptor = runtime.getScriptFunction(descriptorId);
            if (currentFrame) {
                const InterpreterCallFrame frame(*active, *descriptor);
                const ExecutionStateGuard state(*active);
                active->enterNativeFrame();
                const auto* receiverType = descriptor->getCaptureType(0);
                const auto captured = active->getParameterStorage(
                    descriptor->getParameterOffset(0),
                    receiverType->getSize()
                );
                if (receiverType == type) {
                    BOOST_TEST(captured[0].getIntegerValue() == 43);
                    BOOST_TEST(captured[1].getStringValue() == "receiver owned");
                } else if (receiverType == empty) {
                    BOOST_TEST(captured.data() == nullptr);
                } else {
                    BOOST_TEST(captured[0].getObjectValue() == active->getScriptReceiver());
                }

                currentFrame = false;

                return;
            }

            closure = active->createClosure(&runtime, descriptorId);
            if (closure->getCaptureType(0) == type) {
                const auto* parent = active->getCurrentCallable();
                const auto pointer = active->getEnclosingParameterStorage(
                    *parent->getCallStorageLayout().receiverOffset,
                    1
                );
                pointer[0].getStorageAddress()[0].setIntegerValue(99);
            }

        },
        {},
        runtime.getVoidType(),
        ""
    );
    BOOST_REQUIRE(probeId.isValid());
    const auto probe = runtime.registerInstruction(
        "test.captureCurrentReceiver",
        [](VirtualMachine* active) {
            const auto* function = active->getRuntime()->getFunction(
                active->getRuntime()->getFunctionId("test.captureReceiverProbe")
            )->asNativeFunction();
            function->getFn()(active);
        },
        "",
        {}
    );
    auto compiler = runtime.createCompiler();
    std::vector<CallableId> methods;
    std::vector<CallableId> descriptors;
    for (const auto* receiverType : std::array<const Type*, 3>{type, empty, owner}) {
        const auto methodId = receiverType->isStruct() ?
            runtime.registerScriptStructMethod(
                receiverType->getId(),
                "capture",
                {},
                "receiver-capture.nomad",
                ""
            ) :
            runtime.registerScriptClassMethod(
                receiverType->getId(),
                "capture",
                {},
                "receiver-capture.nomad",
                ""
            );
        BOOST_REQUIRE(methodId.isValid());
        auto* method = runtime.getScriptCallable(methodId);
        method->setReturnType(runtime.getVoidType());
        method->setFunctionStart(runtime.getInstructions().size());
        compiler->addFunctionEntry(method);
        compiler->addOpCode(probe);
        compiler->addOpCode(OpCodes::op_call_native_function);
        compiler->addId(probeId.id);
        compiler->addFunctionReturn(method);
        method->setFunctionEnd(runtime.getInstructions().size());
        methods.push_back(methodId);
        const auto id = runtime.registerScriptFunction(
            "receiverDescriptor" + receiverType->getTypeName(),
            "receiver-capture.nomad",
            ""
        );
        auto* descriptor = runtime.getScriptFunction(id);
        descriptor->setParentId(methodId);
        descriptor->setReturnType(runtime.getVoidType());
        descriptor->createReceiverCapture(receiverType);
        descriptors.push_back(id);
    }

    const auto objectsBefore = Runtime::getObjectCount();
    for (auto iteration = 0; iteration < 3; ++iteration) {
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        {
            std::array<RuntimeValue, 2> source{
                RuntimeValue{NomadInteger{43}}, RuntimeValue{NomadString{"receiver owned"}}
            };
            const InterpreterValue receiver(type, source);
            type->freeValue(source.data());
            descriptorId = descriptors[0];
            currentFrame = true;
            const auto result = interpreter.runStructMethod(receiver, methods[0], {});
            BOOST_TEST(result.receiver.getStorage()[0].getIntegerValue() == 99);
            BOOST_TEST(receiver.getStorage()[0].getIntegerValue() == 43);
            BOOST_REQUIRE(closure.get() != nullptr);
            BOOST_TEST(closure->getCaptureCount() == 1U);
            BOOST_TEST(closure->getCaptureType(0) == type);
            BOOST_TEST(closure->getCaptureStorage(0)[0].getIntegerValue() == 43);
            BOOST_TEST(closure->getCaptureStorage(0)[1].getStringValue() == "receiver owned");
        }

        closure.reset();
        descriptorId = descriptors[1];
        currentFrame = true;
        const InterpreterValue emptyReceiver(empty, std::span<const RuntimeValue>{});
        const auto emptyResult = interpreter.runStructMethod(emptyReceiver, methods[1], {});
        BOOST_TEST(emptyResult.receiver.getStorage().data() == nullptr);
        BOOST_TEST(closure->getCaptureCount() == 1U);
        BOOST_TEST(closure->getCaptureType(0) == empty);
        BOOST_TEST(closure->getCaptureStorage(0).data() == nullptr);
        closure.reset();
        {
            RuntimeValue object;
            object.setObjectValue(new ScriptObject(owner));
            const InterpreterValue receiver(owner, object);
            object.freeObjectValue();
            descriptorId = descriptors[2];
            currentFrame = true;
            BOOST_TEST(interpreter.runObjectMethod(receiver, methods[2], {}).getType()->isVoid());
            BOOST_TEST(closure->getCaptureValue(0).getObjectValue() == receiver.getValue().getObjectValue());
        }

        BOOST_TEST(closure->getCaptureValue(0).getObjectValue()->getReferenceCount() == 1U);
        closure.reset();
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }

}

BOOST_AUTO_TEST_CASE(then_is_restricted_to_the_current_function_root)
{
    for (const auto& source : std::vector<NomadString>{
        "if true\ntest.storeVoid then\nend",
        "while false\ntest.storeVoid then\nend",
        "until true\ntest.storeVoid then\nend",
        "do\ntest.storeVoid then\nend until true",
        "for value in range 1 2\ntest.storeVoid then\nend"
    }) {
        LanguageTestFixture fixture;
        CallbackStore store;
        registerCallbackNativeFunctions(fixture.getRuntime(), store);
        fixture.addFunction("main", source);
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.hasError("root"));
        }
    }
}

BOOST_AUTO_TEST_CASE(then_in_a_named_function_stops_at_its_end)
{
    LanguageTestFixture fixture;
    CallbackStore store;
    registerCallbackNativeFunctions(fixture.getRuntime(), store);
    fixture.addFunction("main",
        "fun nested\n"
        "    test.storeVoid then\n"
        "    captured = 10\n"
        "end\n"
        "nested\n"
        "return 42"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 42);
    BOOST_REQUIRE(store.closure.get() != nullptr);
    BOOST_TEST(!invokeStoredClosure(fixture.getRuntime(), fixture.getVirtualMachine(), store, {}).fault.has_value());
}

BOOST_AUTO_TEST_CASE(explicit_callback_inside_a_loop_has_a_fresh_then_root)
{
    LanguageTestFixture fixture;
    CallbackStore store;
    registerCallbackNativeFunctions(fixture.getRuntime(), store);
    fixture.addFunction("main",
        "while true\n"
        "    test.storeVoid fun\n"
        "        test.storeVoid then\n"
        "        captured = 10\n"
        "    end\n"
        "    break\n"
        "end"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(!fixture.execute("main").fault.has_value());
}

BOOST_AUTO_TEST_CASE(named_file_function_callback)
{
    LanguageTestFixture fixture;
    CallbackStore store;
    registerCallbackNativeFunctions(fixture.getRuntime(), store);
    fixture.addFunction("handler", "params value:int\nreturn value * 10");
    fixture.addFunction("main", "test.store handler");

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_REQUIRE(!fixture.execute("main").fault.has_value());

    const auto outcome = invokeStoredClosure(fixture.getRuntime(), fixture.getVirtualMachine(), store, {RuntimeValue(NomadInteger{4})});
    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 40);
}

BOOST_AUTO_TEST_CASE(named_function_callback)
{
    LanguageTestFixture fixture;
    CallbackStore store;
    registerCallbackNativeFunctions(fixture.getRuntime(), store);
    fixture.addFunction(
        "main",
        "fun afterStore value:int\n"
        "    return value + 1\n"
        "end\n"
        "test.store afterStore"
    );

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_REQUIRE(!fixture.execute("main").fault.has_value());
    BOOST_TEST(invokeStoredClosure(fixture.getRuntime(), fixture.getVirtualMachine(), store, {RuntimeValue(NomadInteger{1})}).integerValue == 2);
}

BOOST_AUTO_TEST_CASE(inline_fun_callback_captures_variables)
{
    LanguageTestFixture fixture;
    CallbackStore store;
    registerCallbackNativeFunctions(fixture.getRuntime(), store);
    fixture.addFunction(
        "main",
        "params base:int\n"
        "offset = 100\n"
        "test.store fun value\n"
        "    return value + base + offset\n"
        "end\n"
        "return offset"
    );

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    const auto mainOutcome = fixture.execute("main", {RuntimeValue(NomadInteger{20})});
    BOOST_REQUIRE(!mainOutcome.fault.has_value());
    BOOST_TEST(mainOutcome.integerValue == 100);

    const auto outcome = invokeStoredClosure(fixture.getRuntime(), fixture.getVirtualMachine(), store, {RuntimeValue(NomadInteger{3})});
    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 123);
}

BOOST_AUTO_TEST_CASE(inline_callback_passes_captured_parameter_to_function)
{
    LanguageTestFixture fixture;
    CallbackStore store;
    registerCallbackNativeFunctions(fixture.getRuntime(), store);
    fixture.addFunction("combine", "params first:int second:int\nreturn first + second");
    fixture.addFunction(
        "main",
        "params base:int\n"
        "test.store fun value\n"
        "    return combine base value\n"
        "end"
    );

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_REQUIRE(!fixture.execute("main", {RuntimeValue(NomadInteger{20})}).fault.has_value());

    const auto outcome = invokeStoredClosure(fixture.getRuntime(), fixture.getVirtualMachine(), store, {RuntimeValue(NomadInteger{3})});
    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 23);
}

BOOST_AUTO_TEST_CASE(then_callback_consumes_rest_of_function)
{
    LanguageTestFixture fixture;
    CallbackStore store;
    registerCallbackNativeFunctions(fixture.getRuntime(), store);
    fixture.addFunction(
        "main",
        "base = 7\n"
        "global.beforeThen = true\n"
        "test.store then value\n"
        "return value * base"
    );

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_REQUIRE(!fixture.execute("main").fault.has_value());

    const auto outcome = invokeStoredClosure(fixture.getRuntime(), fixture.getVirtualMachine(), store, {RuntimeValue(NomadInteger{6})});
    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 42);
}

BOOST_AUTO_TEST_CASE(void_inline_callback)
{
    LanguageTestFixture fixture;
    CallbackStore store;
    registerCallbackNativeFunctions(fixture.getRuntime(), store);
    fixture.addFunction(
        "main",
        "global.callbackRan = false\n"
        "test.storeVoid fun\n"
        "    global.callbackRan = true\n"
        "end"
    );
    fixture.addFunction("ran", "return global.callbackRan");

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_REQUIRE(!fixture.execute("main").fault.has_value());
    BOOST_TEST(fixture.execute("ran").booleanValue == false);

    BOOST_TEST(!invokeStoredClosure(fixture.getRuntime(), fixture.getVirtualMachine(), store, {}).fault.has_value());
    BOOST_TEST(fixture.execute("ran").booleanValue == true);
}

BOOST_AUTO_TEST_CASE(invalid_callbacks_are_rejected)
{
    const std::vector<std::string> sources = {
        // Unknown callback function.
        "test.store missingHandler",
        // Wrong parameter count.
        "test.store fun\n    return 1\nend",
        "test.store fun a b\n    return a\nend",
        // Wrong return type.
        "test.store fun value\n    return \"text\"\nend",
        // Missing return value.
        "test.store fun value\n    value = value\nend",
        // Named function with the wrong return type.
        "fun handler value:int\n    return 1.0\nend\ntest.store handler",
        // Missing `end`.
        "test.store fun value\n    return value",
        // Not a callback.
        "test.store 1",
        // `then` must match the callback signature too.
        "test.store then\nreturn 1",
        "test.store then value\nreturn 1.0",
    };

    for (const auto& source: sources) {
        BOOST_TEST_CONTEXT(source) {
            LanguageTestFixture fixture;
            CallbackStore store;
            registerCallbackNativeFunctions(fixture.getRuntime(), store);
            fixture.addFunction("main", source);

            BOOST_TEST(!fixture.compile());
        }
    }
}

BOOST_AUTO_TEST_CASE(callback_signature_mismatch_for_named_function)
{
    LanguageTestFixture fixture;
    CallbackStore store;
    registerCallbackNativeFunctions(fixture.getRuntime(), store);
    fixture.addFunction("handler", "params value:float\nreturn 1");
    fixture.addFunction("main", "test.store handler");

    BOOST_TEST(!fixture.compile());
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(language_events)

BOOST_AUTO_TEST_CASE(event_ids_support_registration_lookup_iteration_and_catalog_growth)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    BOOST_TEST(runtime.getDelegateId("missing") == DelegateId::INVALID);
    BOOST_TEST(runtime.getFirstDelegateId() == DelegateId::INVALID);
    for (const auto id : {DelegateId::INVALID, DelegateId{-2}, DelegateId{0}, DelegateId{NOMAD_ID_MAX}}) {
        BOOST_TEST(runtime.getDelegateDefinition(id) == nullptr);
    }

    BOOST_REQUIRE(runtime.registerHub("example", HubMode::Opened).isValid());
    const auto integerId = runtime.getTypeId("int");
    const auto id = runtime.registerDelegate("example.changed", {{"value", integerId, "int"}});
    BOOST_REQUIRE(id.isValid());
    BOOST_TEST(runtime.getFirstDelegateId() == id);
    BOOST_TEST(runtime.getDelegateId("example.changed") == id);
    const auto* definition = runtime.getDelegateDefinition(id);
    BOOST_REQUIRE(definition != nullptr);
    BOOST_TEST(definition->id == id);
    BOOST_TEST(definition->name == "example.changed");
    BOOST_REQUIRE(definition->parameters.size() == 1U);
    BOOST_TEST(definition->parameters.front().typeId == integerId);
    const auto* nameAddress = &definition->name;
    const auto* parameterAddress = &definition->parameters.front();
    BOOST_TEST(runtime.registerDelegate("example.changed", {}) == DelegateId::INVALID);
    BOOST_TEST(runtime.registerDelegate("example", {}) == DelegateId::INVALID);
    BOOST_TEST(runtime.getDelegateDefinition(DelegateId{id.id + 1}) == nullptr);

    auto lastId = id;
    for (auto index = 0; index < 64; ++index) {
        lastId = runtime.registerDelegate("additional" + std::to_string(index), {});
        BOOST_REQUIRE(lastId.isValid());
    }
    BOOST_REQUIRE(runtime.registerHub("example.child", HubMode::Opened).isValid());
    BOOST_TEST(runtime.getDelegateId("example.changed") == id);
    const auto* afterGrowth = runtime.getDelegateDefinition(id);
    BOOST_REQUIRE(afterGrowth != nullptr);
    BOOST_TEST(afterGrowth == definition);
    BOOST_TEST(&afterGrowth->name == nameAddress);
    BOOST_TEST(&afterGrowth->parameters.front() == parameterAddress);
    BOOST_TEST(afterGrowth->id == id);
    BOOST_TEST(afterGrowth->name == definition->name);
    BOOST_REQUIRE(afterGrowth->parameters.size() == 1U);
    BOOST_TEST(afterGrowth->parameters.front().name == "value");
    BOOST_TEST(afterGrowth->parameters.front().typeId == integerId);
    const auto* member = runtime.getHub(runtime.getHubId("example"))->getMember("changed");
    BOOST_REQUIRE(member != nullptr);
    const auto* event = std::get_if<DelegateId>(member);
    BOOST_REQUIRE(event != nullptr);
    BOOST_TEST(*event == id);

    auto count = NomadIndex{0};
    auto visitedId = DelegateId::INVALID;
    for (auto currentId = runtime.getFirstDelegateId(); currentId.isValid();
         currentId = runtime.getNextDelegateId(currentId)) {
        BOOST_REQUIRE(count < 65U);
        visitedId = currentId;
        ++count;
    }
    BOOST_TEST(count == 65U);
    BOOST_TEST(visitedId == lastId);
    BOOST_TEST(runtime.getNextDelegateId(lastId) == DelegateId::INVALID);
    BOOST_TEST(runtime.getDelegateDefinition(DelegateId{NOMAD_ID_MAX - 1}) == nullptr);

    const auto compiler = runtime.createCompiler();
    IdentifierDefinition identifier{};
    BOOST_TEST((compiler->getIdentifierType("example.changed", nullptr) == IdentifierType::Delegate));
    compiler->getIdentifierDefinition("example.changed", nullptr, identifier);
    BOOST_TEST((identifier.identifierType == IdentifierType::Delegate));
    BOOST_TEST(identifier.delegateId == id);
}

BOOST_AUTO_TEST_CASE(event_definition_snapshots_are_explicit_detached_copies)
{
    DelegateDefinition detached;
    const auto name = NomadString(128, 'e');
    const auto parameterName = NomadString(64, 'p');
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto integerId = runtime.getIntegerType()->getId();
        const auto id = runtime.registerDelegate(name, {{parameterName, integerId, "int"}});
        BOOST_REQUIRE(id.isValid());
        const auto* definition = runtime.getDelegateDefinition(id);
        BOOST_REQUIRE(definition != nullptr);
        detached = *definition;
        BOOST_TEST(detached.id == id);
        BOOST_TEST(detached.name == name);
        BOOST_REQUIRE(detached.parameters.size() == 1U);
        BOOST_TEST(detached.parameters.front().name == parameterName);
        detached.id = DelegateId::INVALID;
        detached.name = "detached";
        detached.parameters.front() = {"changed", TypeId::INVALID, "changedType"};
        detached.doc = "detached documentation";
        BOOST_TEST(definition->id == id);
        BOOST_TEST(definition->name == name);
        BOOST_TEST(definition->parameters.front().name == parameterName);
        BOOST_TEST(definition->parameters.front().typeId == integerId);
        BOOST_TEST(definition->parameters.front().typeName == "int");
        BOOST_TEST(definition->doc.empty());
    }

    BOOST_TEST(detached.id == DelegateId::INVALID);
    BOOST_TEST(detached.name == "detached");
    BOOST_TEST(detached.parameters.front().name == "changed");
    BOOST_TEST(detached.parameters.front().typeId == TypeId::INVALID);
    BOOST_TEST(detached.parameters.front().typeName == "changedType");
    BOOST_TEST(detached.doc == "detached documentation");
}

BOOST_AUTO_TEST_CASE(borrowed_event_parameters_survive_reentrant_type_copy)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto eventId = DelegateId::INVALID;
    const DelegateDefinition* borrowed = nullptr;
    auto copyCount = NomadIndex{0};
    const auto payloadId = runtime.registerClass<EventRegistrationCopyType>(
        "ReentrantEventPayload",
        ClassMode::Closed,
        [&] {
            ++copyCount;
            for (auto index = NomadIndex{0}; index < 128; ++index) {
                BOOST_REQUIRE(runtime.registerDelegate("duringCopy" + std::to_string(index), {}).isValid());
            }

            const auto* afterRegistration = runtime.getDelegateDefinition(eventId);
            BOOST_REQUIRE(afterRegistration != nullptr);
            BOOST_REQUIRE(afterRegistration == borrowed);
        }
    );
    BOOST_REQUIRE(payloadId.isValid());
    eventId = runtime.registerDelegate("reentrantPayload", {
        {"reference", payloadId, "ReentrantEventPayload"},
        {"number", runtime.getIntegerType()->getId(), "int"}
    });
    BOOST_REQUIRE(eventId.isValid());
    const auto* definition = runtime.getDelegateDefinition(eventId);
    BOOST_REQUIRE(definition != nullptr);
    borrowed = definition;
    const auto* parameterAddress = &definition->parameters.front();
    const std::array<RuntimeValue, 2> source{RuntimeValue{}, RuntimeValue{NomadInteger{37}}};
    std::array<RuntimeValue, 2> copied{};
    for (auto index = NomadIndex{0}; index < definition->parameters.size(); ++index) {
        const auto type = runtime.getType(definition->parameters[index].typeId);
        BOOST_REQUIRE(type.has_value());
        (*type)->copyValue(&source[index], &copied[index]);
        BOOST_TEST(&definition->parameters.front() == parameterAddress);
    }

    BOOST_TEST(copyCount == 1U);
    BOOST_TEST(copied.front().getObjectValue() == nullptr);
    BOOST_TEST(copied.back().getIntegerValue() == 37);
    BOOST_TEST(definition->name == "reentrantPayload");
    BOOST_TEST(definition->parameters.back().name == "number");
}

BOOST_AUTO_TEST_CASE(event_declaration_registers_event)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main", "delegate bespokeEvent x:int y:float z:string");

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    auto& runtime = fixture.getRuntime();
    const auto eventId = runtime.getDelegateId("bespokeEvent");
    BOOST_REQUIRE(eventId.isValid());

    const auto* event = runtime.getDelegateDefinition(eventId);
    BOOST_REQUIRE(event != nullptr);
    BOOST_REQUIRE(event->parameters.size() == 3u);
    BOOST_TEST(event->parameters[0].name == "x");
    BOOST_TEST(event->parameters[0].typeName == "int");
    BOOST_TEST(event->parameters[1].name == "y");
    BOOST_TEST(event->parameters[1].typeName == "float");
    BOOST_TEST(event->parameters[2].name == "z");
    BOOST_TEST(event->parameters[2].typeName == "string");
}

BOOST_AUTO_TEST_CASE(delegate_signatures_are_named_types_with_independent_notification_identities) {
    LanguageTestFixture fixture;
    fixture.addFunction("aConsumer",
        "foreign fun evaluate operation:Measure return float\n"
        "class Consumer\nfun accept init:EntityInit\nend\nend\n"
    );
    fixture.addFunction("zDelegates",
        "delegate EntityInit\n"
        "delegate ExplicitVoid return void\n"
        "delegate Measure x:float y:float return float\n"
        "delegate Equivalent left:float right:float return float\n"
        "delegate Different x:float y:float return int\n"
        "hub signals\ndelegate Changed value:int\nend\n"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* measure = runtime.getTypeByName("Measure");
    const auto* equivalent = runtime.getTypeByName("Equivalent");
    BOOST_REQUIRE(measure != nullptr);
    BOOST_REQUIRE(measure->asCallback() != nullptr);
    BOOST_TEST(measure->getTypeName() == "Measure");
    BOOST_TEST(measure->sameType(equivalent));
    BOOST_TEST(!measure->sameType(runtime.getTypeByName("Different")));
    BOOST_TEST(runtime.getDelegateId("Measure") != runtime.getDelegateId("Equivalent"));
    BOOST_TEST(runtime.getDelegateDefinition(runtime.getDelegateId("Measure"))->callbackType == measure);
    BOOST_TEST(runtime.getNativeFunction("evaluate")->getParameters()[0].type == measure);
    BOOST_TEST(runtime.getTypeByName("EntityInit")->asCallback()->getReturnType() == runtime.getVoidType());
    BOOST_TEST(runtime.getTypeByName("ExplicitVoid")->asCallback()->getReturnType() == runtime.getVoidType());
    const auto* hub = runtime.getHub(runtime.getHubId("signals"));
    BOOST_REQUIRE(hub != nullptr);
    const auto* member = hub->getMember("Changed");
    BOOST_REQUIRE(member != nullptr);
    BOOST_TEST(std::get<DelegateId>(*member) == runtime.getDelegateId("signals.Changed"));
}

BOOST_AUTO_TEST_CASE(signature_metadata_is_read_only_and_does_not_invoke_callbacks) {
    for (const auto* source : {
        "delegate Measure value:int return float\n"
        "fun take signature:delegate<Measure>\nend\n"
        "delegate Other value:string return float\ntake Other",
        "delegate Measure\nsignature = Measure\nsignature.name = \"changed\"",
        "delegate Measure\nsignature = Measure\nreturn signature.empty",
        "delegate Measure\nsignature = Measure\nsignature.invoke",
        "delegate Measure\nfun take signature:delegate\nend\ntake Measure.empty",
        "fun take signature:delegate<int>\nend"
    }) {
        BOOST_TEST_CONTEXT(source) {
            SystemLanguageTestFixture fixture;
            fixture.addFunction("main", source);
            BOOST_TEST(!fixture.compile());
        }
    }

    SystemLanguageTestFixture fixture;
    fixture.addFunction("main", "params signature:delegate\nreturn signature.name");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto unbound = fixture.execute("main", {RuntimeValue{}});
    BOOST_REQUIRE_MESSAGE(unbound.compiled, unbound.diagnostics);
    BOOST_REQUIRE(unbound.fault.has_value());
    BOOST_TEST(unbound.fault->find("no instance") != NomadString::npos, *unbound.fault);
}

BOOST_AUTO_TEST_CASE(signature_descriptor_defaults_and_host_values_share_canonical_metadata) {
    SystemLanguageTestFixture fixture;
    fixture.addFunction("main", "return 0");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto id = runtime.registerDelegate(
        "inspect.Measure",
        {{"value", runtime.getIntegerType()->getId(), "int"}},
        runtime.getFloatType()
    );
    BOOST_REQUIRE(id.isValid());
    const auto* selector = runtime.getDelegateSignatureType(id);
    const auto* generic = runtime.getGenericDelegateType();
    BOOST_TEST(runtime.getTypeByName("$GenericDelegate") == generic);
    BOOST_TEST(runtime.getTypeByName("delegate") == generic);
    BOOST_TEST(selector != generic);
    BOOST_TEST(selector->asCallback() == nullptr);
    BOOST_TEST(generic->asCallback() == nullptr);
    BOOST_TEST(generic->acceptsArgument(selector));
    BOOST_TEST(!generic->acceptsArgument(runtime.getTypeByName("inspect.Measure")));
    BOOST_TEST(selector->getConstructors().empty());
    BOOST_TEST(generic->getMethod("invoke") == nullptr);
    BOOST_TEST(generic->getProperty("empty") == nullptr);
    const auto canonical = runtime.getDelegateSignature(id);
    BOOST_TEST(runtime.getDelegateSignature(id).get() == canonical.get());
    RuntimeValue signature;
    const RuntimeValueGuard signatureOwner(*selector, &signature);
    selector->initValue(&signature);
    BOOST_TEST(signature.getObjectValue() == canonical.get());
    BOOST_TEST(runtime.getConstantId("$delegateSignature" + std::to_string(id.id)).isInvalid());
    const auto* object = signature.asObject<DelegateSignatureObject>();
    BOOST_TEST(object->getName() == "inspect.Measure");
    BOOST_TEST(object->getParameterCount() == 1U);
    BOOST_TEST(object->getReturnTypeName() == "float");
    const auto callback = ClosureRef::adopt(new Closure(*runtime.getTypeByName("inspect.Measure")->asCallback()));
    RuntimeValue callbackValue;
    callbackValue.setObjectValue(callback.get());
    NomadString text;
    BOOST_CHECK_THROW(generic->toString(&callbackValue, text), NomadException);
    for (auto index = 0; index < 32; ++index) {
        BOOST_REQUIRE(runtime.registerDelegate("extra" + std::to_string(index), {}).isValid());
    }

    BOOST_TEST(object->getDeclaration().id == id);
    BOOST_TEST(signature.getObjectValue() == runtime.getDelegateDefinition(id)->signature.get());
    BOOST_CHECK_THROW((void)runtime.getDelegateSignature(DelegateId::INVALID), NomadException);
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    InterpreterContext context(interpreter);
    BOOST_REQUIRE(interpreter.execute("inspect.Measure", context));
    BOOST_TEST(context.getResult()->getValue().getObjectValue() == signature.getObjectValue());
    BOOST_REQUIRE(interpreter.execute("selected = inspect.Measure", context));
    BOOST_REQUIRE(interpreter.execute("selected.name", context));
    BOOST_TEST(context.getResult()->getValue().getStringValue() == "inspect.Measure");
}

BOOST_AUTO_TEST_CASE(named_delegates_reuse_callback_arguments_return_checks_and_captures) {
    for (const auto* callback : {"add", "fun first second\nreturn first + second + offset\nend"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        fixture.getCompiler().registerPhaseHook([&runtime](CompilerContext*, const CompilationPhase phase) {
            if (phase != CompilationPhase::Completed) {
                return;
            }

            runtime.bindNativeFunction(runtime.getFunctionId("evaluate"), [&runtime](VirtualMachine* machine) {
                const auto closure = ClosureRef(machine->getParameter(0).asObject<Closure>());
                const std::array arguments{
                    InterpreterValue(runtime.getFloatType(), RuntimeValue{NomadFloat{1.5}}),
                    InterpreterValue(runtime.getFloatType(), RuntimeValue{NomadFloat{2.0}})
                };
                const auto result = Interpreter(*machine).runFunction(*closure, arguments);
                machine->setFloatResult(result.getValue().getFloatValue());
            });
        });
        fixture.addFunction("main",
            "delegate Measure x:float y:float return float\n"
            "foreign fun evaluate operation:Measure return float\n"
            "fun add first:float second:float\nreturn first + second + 4.0\nend\n"
            "offset = 4.0\nreturn evaluate " + NomadString{callback} + "\n"
        );
        const auto compiled = fixture.compile();
        BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.floatValue == 7.5);
    }

    for (const auto* source : {
        "delegate Measure value:int return float\nforeign fun consume callback:Measure\n"
            "fun incorrect value:float\nreturn value\nend\nconsume incorrect\n",
        "delegate Measure value:int return float\nforeign fun consume callback:Measure\n"
            "fun incorrect value:int\nreturn value\nend\nconsume incorrect\n",
        "private class Secret\nend\ndelegate Expose return Secret\n",
        "class Measure\nend\ndelegate Measure\n"
    }) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(source).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(recursive_delegate_signatures_do_not_loop_during_visibility_or_compatibility_checks) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "delegate First action:Second return int\n"
        "delegate Second action:First return int\n"
        "delegate Different action:Different return float\n"
        "event = 3\nreturn event\n"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* first = runtime.getTypeByName("First");
    const auto* second = runtime.getTypeByName("Second");
    BOOST_TEST(runtime.getInaccessibleType(first) == nullptr);
    BOOST_TEST(first->sameType(second));
    BOOST_TEST(!first->sameType(runtime.getTypeByName("Different")));
    const auto outcome = fixture.execute("main");
    BOOST_TEST(outcome.integerValue == 3);
}

BOOST_AUTO_TEST_CASE(invalid_event_declarations_are_rejected)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"delegate", ""},
        {"delegate dup\ndelegate dup", "already declared"},
        {"delegate bad x:unknownType", "Unknown type"},
        {"delegate bad x", ""},
        {"delegate bad x:", ""},
        {"delegate bad return", ""},
        {"delegate bad return unknownType", "Unknown type"},
        {"delegate bad value:int value:int", "already defined"},
        {"delegate bad value:void", "non-void"},
        {"delegate bad return int extra", "Expected end of line"},
        {"event former", "Unknown statement"},
    };

    for (const auto& [source, fragment]: cases) {
        BOOST_TEST_CONTEXT(source) {
            const auto errors = compileErrors(source);

            BOOST_TEST(!errors.empty());
            BOOST_TEST(errors.find(fragment) != std::string::npos, errors);
        }
    }
}

BOOST_AUTO_TEST_CASE(events_are_shared_across_functions)
{
    LanguageTestFixture fixture;
    fixture.addFunction("a", "delegate shared value:int");
    fixture.addFunction("b", "delegate shared value:int");

    BOOST_TEST(!fixture.compile());
    BOOST_TEST(fixture.hasError("already declared"), fixture.getDiagnostics());
}

BOOST_AUTO_TEST_CASE(function_discovery_matches_complete_signatures_without_executing_or_reconstructing_captures) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    SystemLanguageTestFixture fixture;
    ClosureRef captured;
    auto nativeCalls = 0;
    fixture.addFunction("main",
        "class Payload\nvalue = 0\ninit value:int\nthis.value = value\nend\nend\n"
        "delegate Query value:Payload return int\n"
        "delegate Equivalent renamed:Payload return int\n"
        "hub probe\ncalls = 0\nend\n"
        "foreign fun keep callback:Query\n"
        "foreign fun nativeMatch value:Payload return int\n"
        "fun double value:Payload\nprobe.calls = probe.calls + 1\nreturn value.value * 2\nend\n"
        "hub matching\n"
        "fun triple argument:Payload\nprobe.calls = probe.calls + 1\nreturn argument.value * 3\nend\n"
        "end\n"
        "fun wrongArgument value:int\nreturn value\nend\n"
        "fun wrongReturn value:Payload\nreturn \"wrong\"\nend\n"
        "class Methods\n"
        "offset = 1\n"
        "fun bound value:Payload\nreturn this.offset + value.value\nend\n"
        "fun receiverless value:Payload\nreturn value.value + 100\nend\n"
        "end\n"
        "fun capture offset:int\n"
        "keep fun value\nreturn value.value + offset\nend\n"
        "end\n"
        "fun select signature:delegate<Query>\nreturn signature\nend\n"
        "capture 5\n"
        "first = system.getFunctions Query\n"
        "second = system.getFunctions (select Equivalent)\n"
        "assert first.count == 3\nassert second.count == 3\n"
        "assert probe.calls == 0\n"
        "total = 0\n"
        "for callback in first\ntotal = total + (Query.invoke (new Payload 10) callback)\nend\n"
        "assert probe.calls == 3\n"
        "return total\n"
    );
    fixture.addFunction("fileEntry",
        "params argument:Payload\nprobe.calls = probe.calls + 1\nreturn argument.value * 4\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    runtime.bindNativeFunction(runtime.getFunctionId("keep"), [&captured](VirtualMachine* machine) {
        captured = ClosureRef(machine->getParameter(0).asObject<Closure>());
    });
    runtime.bindNativeFunction(runtime.getFunctionId("nativeMatch"), [&nativeCalls](VirtualMachine* machine) {
        ++nativeCalls;
        machine->setIntegerResult(1000);
    });
    const auto typesBefore = runtime.getTypeManager().getTypeCount();
    const auto callablesBefore = runtime.getCallableCount();
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 90);
    BOOST_TEST(nativeCalls == 0);
    BOOST_REQUIRE(captured != nullptr);
    BOOST_TEST(captured->getCaptureCount() == 1U);
    BOOST_TEST(runtime.getTypeManager().getTypeCount() == typesBefore);
    BOOST_TEST(runtime.getCallableCount() == callablesBefore);
}

BOOST_AUTO_TEST_CASE(closure_target_metadata_filters_file_entries_without_confusing_hubs_and_modules) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    SystemLanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Payload\nvalue = 0\ninit value:int\nthis.value = value\nend\nend\n"
        "delegate Query value:Payload return int\n"
        "hub probe\ncalls = 0\nend\n"
        "hub fixtureModule\nfun read value:Payload\nreturn value.value + 100\nend\nend\n"
        "entries = 0\nhelpers = 0\napplicationHelpers = 0\ntotal = 0\n"
        "for callback in system.getFunctions Query\n"
        "if callback.module == \"fixtureModule\"\n"
        "assert callback.fileName == \"registration.nomad\"\n"
        "if callback.isScriptEntry\n"
        "assert callback.name == \"registration\"\n"
        "assert callback.sourcePath == \"first/registration.nomad\" || callback.sourcePath == \"second/registration.nomad\"\n"
        "entries = entries + 1\ntotal = total + (Query.invoke (new Payload 10) callback)\n"
        "else\nhelpers = helpers + 1\nend\n"
        "else\n"
        "assert callback.module == \"\"\nassert callback.name == \"read\"\n"
        "assert callback.qualifiedName == \"fixtureModule.read\"\nassert callback.isScriptEntry == false\n"
        "assert callback.fileName == \"main.nomad\"\nassert callback.sourcePath == \"main.nomad\"\n"
        "applicationHelpers = applicationHelpers + 1\n"
        "end\nend\n"
        "assert entries == 2\nassert helpers == 2\nassert applicationHelpers == 1\n"
        "assert probe.calls == 2\nreturn total\n"
    );
    fixture.addSources({{
        {"$fixtureModule.first.registration", {"first-source",
            "params value:Payload\nfun firstHelper value:Payload\nreturn value.value + 1000\nend\n"
            "probe.calls = probe.calls + 1\nreturn value.value + 1\n"},
            "fixtureModule", NomadPath{"first"} / "registration.nomad"},
        {"$fixtureModule.second.registration", {"second-source",
            "params value:Payload\nfun secondHelper value:Payload\nreturn value.value + 2000\nend\n"
            "probe.calls = probe.calls + 1\nreturn value.value + 2\n"},
            "fixtureModule", NomadPath{"second"} / "registration.nomad"}
    }, {}});
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 23);
}

BOOST_AUTO_TEST_CASE(closure_metadata_is_read_only_distinct_from_signatures_and_rejects_empty_targets) {
    for (const auto* source : {
        "delegate Query\nfun inspect callback:Query\ncallback.name = \"changed\"\nend",
        "delegate Query\nsignature = Query\nreturn signature.isScriptEntry",
        "delegate Query\nfun inspect callback:Query\nreturn callback.parameterCount\nend",
        "delegate Query\nfun inspect callback:system.Closure\nend\ninspect Query.empty",
        "return new system.Closure"
    }) {
        BOOST_TEST_CONTEXT(source) {
            SystemLanguageTestFixture fixture;
            fixture.addFunction("main", source);
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(!fixture.getDiagnostics().empty());
        }
    }

    SystemLanguageTestFixture fixture;
    fixture.addFunction("main",
        "delegate Query\nfun inspect callback:Query\nreturn callback.name\nend\nreturn inspect Query.empty\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE(outcome.fault);
    BOOST_TEST(outcome.fault->find("unbound or invalid closure") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(function_discovery_snapshots_survive_the_producing_vm_and_reflect_later_compilation) {
    SystemLanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Payload\nvalue = 0\ninit value:int\nthis.value = value\nend\nend\n"
        "delegate Query value:Payload return int\n"
        "fun initial argument:Payload\nreturn argument.value * 2\nend\n"
        "fun snapshot\nreturn system.getFunctions Query\nend\n"
        "fun makePayload\nreturn new Payload 7\nend\n"
        "return 0\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    runtime.initializeScripts();
    const auto snapshotId = runtime.getScriptFunctionId("snapshot");
    auto first = [&]() {
        auto machine = runtime.createVirtualMachine();

        return Interpreter(*machine).runFunction(snapshotId, {});
    }();
    const auto* firstArray = first.getValue().asObject<Array1dObject>();
    BOOST_TEST(firstArray->getCount() == 1U);
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"later", {"later.nomad",
        "params value:Payload\nreturn value.value * 3\n"
    }}}, {}});
    BOOST_REQUIRE_MESSAGE(
        compiler->compileFunctions(&context),
        (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : "")
    );
    const auto pendingId = runtime.registerScriptFunction("pending", "pending.nomad", "");
    auto* pending = runtime.getScriptFunction(pendingId);
    BOOST_REQUIRE(pending != nullptr);
    pending->addParameter("value", runtime.getTypeByName("Payload"), "");
    pending->setReturnType(runtime.getIntegerType());
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    const auto second = interpreter.runFunction(snapshotId, {});
    const auto* secondArray = second.getValue().asObject<Array1dObject>();
    BOOST_TEST(firstArray->getCount() == 1U);
    BOOST_TEST(secondArray->getCount() == 2U);
    BOOST_TEST(firstArray != secondArray);
    const auto argument = interpreter.runFunction(runtime.getScriptFunctionId("makePayload"), {});
    const std::array arguments{argument};
    RuntimeValue value;
    const auto* callbackType = runtime.getTypeByName("Query");
    const RuntimeValueGuard guard(*callbackType, &value);
    firstArray->getValue(0, value);
    const auto result = interpreter.runFunction(*value.asObject<Closure>(), arguments);
    BOOST_TEST(result.getValue().getIntegerValue() == 14);
}

BOOST_AUTO_TEST_CASE(function_discovery_returns_typed_empty_results_and_rejects_invalid_signature_values) {
    SystemLanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Payload\nend\n"
        "delegate Missing value:Payload return bool\n"
        "delegate Other value:int return int\n"
        "fun discover signature:delegate<Missing>\nreturn system.getFunctions signature\nend\n"
        "callbacks = system.getFunctions Missing\n"
        "assert callbacks.count == 0\n"
        "for callback in callbacks\nassert false\nend\n"
        "return callbacks\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.returnTypeName == "Array1<Missing>");
    auto& runtime = fixture.getRuntime();
    const auto expectFault = [&runtime](const RuntimeValue& signature, const NomadString& expected) {
        auto machine = runtime.createVirtualMachine();
        BOOST_CHECK_EXCEPTION(
            machine->executeFunction(runtime.getScriptFunctionId("discover"), {signature}),
            NomadException,
            [&expected](const NomadException& error) {
                return NomadString{error.what()}.find(expected) != NomadString::npos;
            }
        );
    };
    expectFault(RuntimeValue{}, "bound delegate signature");
    const auto incompatible = runtime.getDelegateSignature(runtime.getDelegateId("Other"));
    RuntimeValue incompatibleValue;
    incompatibleValue.setObjectValue(incompatible.get());
    expectFault(incompatibleValue, "incompatible");
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    const auto otherId = other.registerDelegate("Foreign", {
        {"value", other.getIntegerType()->getId(), "int"}
    }, other.getIntegerType());
    const auto foreign = other.getDelegateSignature(otherId);
    RuntimeValue foreignValue;
    foreignValue.setObjectValue(foreign.get());
    expectFault(foreignValue, "another runtime");
}

BOOST_AUTO_TEST_SUITE_END()
