// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>

#include <boost/test/unit_test.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterObjectReceiver.hpp>

#include <nomad/system/String.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/Identifier.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <array>
#include <memory>
#include <optional>
#include <stdexcept>

using namespace nomad;

namespace {

class TestObject : public NomadObject {
public:
    NomadInteger value = 4;
};

const ClassType* registerTestObject(Runtime& runtime) {
    const auto descriptorId = runtime.registerClass<ClassType>("TestObject", ClassMode::Closed);
    BOOST_REQUIRE(descriptorId.isValid());
    const auto* type = runtime.getType(descriptorId).value()->asClassType();
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {},
        .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new TestObject); },
        .documentation = ""
    }).isValid());
    BOOST_REQUIRE(runtime.registerNativeClassProperty(type->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "value",
        .getter = [](VirtualMachine* machine, RuntimeValue& result) {
            result.setIntegerValue(machine->getThisAs<TestObject>()->value);
        },
        .setter = [](VirtualMachine* machine, const RuntimeValue& value) {
            machine->getThisAs<TestObject>()->value = value.getIntegerValue();
        },
        .documentation = ""
    }).isValid());
    BOOST_REQUIRE(runtime.registerNativeClassMethod(type->getId(), {
        .name = "increment",
        .parameters = {{runtime.getTypeId("int"), "amount", ""}},
        .returnTypeId = runtime.getTypeId("int"),
        .function = [](VirtualMachine* machine) {
            auto* instance = machine->getThisAs<TestObject>();
            instance->value += machine->getIntegerParameter(0);
            machine->setIntegerResult(instance->value);
        },
        .documentation = ""
    }).isValid());
    return type;
}

CallableId compileFunction(Runtime& runtime, const NomadString& source) {
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"test", {"test.nomad", source}}}, {}});
    const auto functionId = runtime.getScriptFunctionId("test");

    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    const auto message = error.has_value() ? error->message : NomadString("Unknown compilation error");
    BOOST_REQUIRE_MESSAGE(compiled, message);
    return functionId;
}

} // namespace

BOOST_AUTO_TEST_SUITE(native_member_execution)

BOOST_AUTO_TEST_CASE(resolved_method_and_constructor_survive_catalog_growth) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* type = registerTestObject(runtime);
    auto compiler = runtime.createCompiler();
    CompilerContext compilation(compiler.get());
    auto receiver = std::make_unique<ConstructorExpression>(
        nullptr, 1, 0, "TestObject", type, ArgumentList{}
    );
    ArgumentList arguments;
    arguments.addExpressionArgument(1, 20, runtime.getIntegerType(),
        std::make_unique<IntegerLiteral>(nullptr, 1, 20, 3));
    NativeMemberExpression expression(nullptr, 1, 0, "TestObject.increment", "increment",
        std::move(receiver), std::move(arguments));
    BOOST_REQUIRE(expression.resolve(&compilation, nullptr));

    BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {{runtime.getIntegerType()->getId(), "value", ""}},
        .function = [](VirtualMachine* machine) {
            auto* object = new TestObject;
            object->value = 100;
            machine->getResult().setObjectValue(object);
        },
        .documentation = ""
    }).isValid());
    BOOST_REQUIRE(runtime.registerNativeClassMethod(runtime.getTypeId("string"), {
        .name = "increment",
        .parameters = {{runtime.getTypeId("int"), "amount", ""}},
        .returnTypeId = runtime.getTypeId("int"),
        .function = [](VirtualMachine* machine) { machine->setIntegerResult(200); },
        .documentation = ""
    }).isValid());
    for (auto index = NomadInteger{0}; index < 64; ++index) {
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "growth" + toString(index), [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
        ).isValid());
    }

    const auto liveObjects = Runtime::getObjectCount();
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter evaluationEvaluator(*machine);
        InterpreterContext evaluation(evaluationEvaluator);
        const auto result = expression.evaluate(evaluation);
        BOOST_REQUIRE(!evaluation.hasError());
        BOOST_TEST(result.getValue().getIntegerValue() == 7);
        BOOST_TEST(evaluation.getResult() == nullptr);
    }
    BOOST_TEST(Runtime::getObjectCount() == liveObjects);

    const auto functionId = compileFunction(runtime,
        "object = new TestObject\nreturn object.increment 3");
    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);
    BOOST_TEST(result.getIntegerValue() == 7);
}

BOOST_AUTO_TEST_CASE(unresolved_method_and_constructor_evaluation_reports_an_error) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    auto machine = runtime.createVirtualMachine();
    const Interpreter evaluationEvaluator(*machine);
    InterpreterContext evaluation(evaluationEvaluator);
    ConstructorExpression constructor(nullptr, 1, 0, "TestObject", type, ArgumentList{});
    BOOST_CHECK_THROW(constructor.evaluate(evaluation), AstException);
    NativeMemberExpression method(nullptr, 1, 0, "text.toUpper", "toUpper",
        std::make_unique<StringLiteral>(nullptr, 1, 0, "text"), ArgumentList{});
    BOOST_CHECK_THROW(method.evaluate(evaluation), AstException);
}

BOOST_AUTO_TEST_CASE(typed_method_borrows_the_string_receiver) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    bool called = false;
    BOOST_REQUIRE(runtime.registerNativeClassMethod(runtime.getTypeId("string"), {
        .name = "typedLength",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("int"),
        .function = [&called](VirtualMachine* virtualMachine) {
            const auto* receiver = virtualMachine->getThisAs<const NomadStringObject>();
            called = true;
            BOOST_TEST(receiver == virtualMachine->getThis());
            virtualMachine->setIntegerResult(static_cast<NomadInteger>(receiver->getLength()));
        },
        .documentation = NomadDoc("Read the string length")
    }).isValid());

    const auto functionId = compileFunction(runtime, "return \"Nomad\".typedLength");
    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);

    BOOST_TEST(called);
    BOOST_TEST(result.getIntegerValue() == 5);
}

BOOST_AUTO_TEST_CASE(typed_method_supports_a_host_defined_object) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    const auto memberId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "hostObject",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("int"),
        .function = [](VirtualMachine* virtualMachine) {
            auto* receiver = virtualMachine->getThisAs<TestObject>();
            BOOST_TEST(receiver->getReferenceCount() == 2);
            virtualMachine->setIntegerResult(42);
        },
        .documentation = NomadDoc("Test a host-defined receiver")
    });
    BOOST_REQUIRE(memberId.isValid());
    auto virtualMachine = runtime.createVirtualMachine();
    RuntimeValue receiver;
    receiver.setObjectValue(new TestObject);
    const InterpreterValue ownedReceiver(type, receiver);
    receiver.freeObjectValue();
    const auto result = Interpreter{*virtualMachine}.runObjectMethod(ownedReceiver, memberId, {});
    BOOST_TEST(result.getValue().getIntegerValue() == 42);
    BOOST_TEST(ownedReceiver.getValue().getObjectValue()->getReferenceCount() == 1);
}

BOOST_AUTO_TEST_CASE(typed_receiver_requires_an_active_method) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    BOOST_CHECK_THROW(
        virtualMachine->getThisAs<NomadStringObject>(),
        VirtualMachineException
    );
    BOOST_CHECK_THROW(virtualMachine->getThisAs<TestObject>(), VirtualMachineException);
    RuntimeValue receiver{NomadInteger{37}};
    BOOST_CHECK_THROW(
        static_cast<void>(virtualMachine->getVariableValue(
            IdentifierType::Receiver,
            NOMAD_INVALID_ID,
            receiver
        )),
        VirtualMachineException
    );
    BOOST_TEST(receiver.getIntegerValue() == 37);
}

BOOST_AUTO_TEST_CASE(object_method_borrows_instance_without_receiver_writeback) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto descriptorId = runtime.registerClass<ClassType>("TestObject", ClassMode::Closed);
    BOOST_REQUIRE(descriptorId.isValid());
    const auto* type = runtime.getType(descriptorId).value()->asClassType();
    auto* instance = new TestObject;
    const auto memberId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "checkInstance",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("int"),
        .function = [instance](VirtualMachine* machine) {
            BOOST_TEST(machine->getThis() == instance);
            BOOST_TEST(machine->getThisAs<TestObject>() == instance);
            const auto references = instance->getReferenceCount();
            RuntimeValue receiver;
            BOOST_REQUIRE(machine->getVariableValue(IdentifierType::Receiver, NOMAD_INVALID_ID, receiver));
            BOOST_TEST(receiver.getObjectValue() == instance);
            BOOST_TEST(instance->getReferenceCount() == references);
            machine->setIntegerResult(42);
        },
        .documentation = ""
    });
    BOOST_REQUIRE(memberId.isValid());
    BOOST_REQUIRE(runtime.getNativeMemberMethod(memberId) != nullptr);
    auto machine = runtime.createVirtualMachine();
    RuntimeValue receiver;
    receiver.setObjectValue(instance);
    {
        const InterpreterValue ownedReceiver(type, receiver);
        const auto result = Interpreter{*machine}.runObjectMethod(ownedReceiver, memberId, {});
        BOOST_TEST(result.getValue().getIntegerValue() == 42);
    }
    receiver.freeObjectValue();
    const InterpreterValue nullReceiver(type, receiver);
    BOOST_CHECK_THROW(static_cast<void>(Interpreter{*machine}.runObjectMethod(nullReceiver, memberId, {})),
        std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(native_registration_keeps_methods_out_of_global_function_catalog) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto descriptorId = runtime.registerClass<ClassType>("CatalogObject", ClassMode::Closed);
    BOOST_REQUIRE(descriptorId.isValid());
    const auto* type = runtime.getType(descriptorId).value()->asClassType();
    const auto first = runtime.registerNativeFunction(
        "catalog.first", [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
    );
    const auto method = runtime.registerNativeClassMethod(type->getId(), {
        .name = "catalogMethod",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("void"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    });
    const auto last = runtime.registerNativeFunction(
        "catalog.last", [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
    );
    BOOST_REQUIRE(method.isValid());
    BOOST_TEST(last.id > first.id + 1);
    BOOST_TEST((runtime.getNextNativeFunctionId(first) == last));
    BOOST_TEST(runtime.getNativeFunctionId("catalogMethod").isInvalid());
    BOOST_TEST(std::get<CallableId>(runtime.getNativeMemberId(type, "catalogMethod").value()) == method);
    const auto* methodCallable = runtime.getNativeMemberMethod(method);
    BOOST_REQUIRE(methodCallable != nullptr);
    BOOST_TEST(methodCallable->getClassType() == type);
    const auto functions = runtime.getNativeFunctions();
    NomadIndex enumerated = 0;
    for (auto id = runtime.getFirstNativeFunctionId(); id.isValid();
         id = runtime.getNextNativeFunctionId(id)) {
        const auto* function = runtime.getNativeFunction(id);
        BOOST_REQUIRE(function != nullptr);
        BOOST_TEST(function->getClassType() == nullptr);
        BOOST_TEST(function->getQualifiedName() != "catalogMethod");
        ++enumerated;
    }
    BOOST_TEST(enumerated == functions.size());
    for (const auto* function : functions) {
        BOOST_TEST(function->getClassType() == nullptr);
        BOOST_TEST(function->getQualifiedName() != "catalogMethod");
    }
    BOOST_TEST(runtime.registerNativeClassMethod(TypeId::INVALID, {
        .name = "invalid",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("void"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    }).isInvalid());
}

BOOST_AUTO_TEST_CASE(compiled_property_setter_commits_mutated_receiver) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    registerTestObject(runtime);

    const auto functionId = compileFunction(runtime,
        "object = new TestObject\nalias = object\nobject.value = \"abc\".length\nreturn alias.value");
    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);

    BOOST_TEST(result.getIntegerValue() == 3);
}

BOOST_AUTO_TEST_CASE(raw_property_callbacks_keep_registered_state_and_snapshot_copies_independent) {
    auto lastWrite = NomadInteger{0};
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    const auto propertyId = runtime.registerNativeClassProperty(type->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "statefulValue",
        .getter = [calls = NomadInteger{0}](VirtualMachine*, RuntimeValue& result) mutable {
            result.setIntegerValue(++calls);
        },
        .setter = [calls = NomadInteger{0}, &lastWrite](VirtualMachine*, const RuntimeValue& value) mutable {
            lastWrite = value.getIntegerValue() + ++calls;
        },
        .documentation = ""
    });
    BOOST_REQUIRE(propertyId.isValid());
    RuntimeValue firstReceiver;
    RuntimeValue secondReceiver;
    const RuntimeValueGuard firstOwner(*type, &firstReceiver);
    const RuntimeValueGuard secondOwner(*type, &secondReceiver);
    firstReceiver.setObjectValue(new TestObject);
    secondReceiver.setObjectValue(new TestObject);
    VirtualMachine machine(&runtime);
    VirtualMachine otherMachine(&runtime);
    RuntimeValue result;
    machine.getNativeProperty(propertyId, firstReceiver, result);
    BOOST_TEST(result.getIntegerValue() == 1);
    machine.getNativeProperty(propertyId, secondReceiver, result);
    BOOST_TEST(result.getIntegerValue() == 2);
    otherMachine.getNativeProperty(propertyId, secondReceiver, result);
    BOOST_TEST(result.getIntegerValue() == 3);
    const Interpreter interpreter(machine);
    {
        InterpreterObjectReceiver interpretedReceiver(interpreter, *type, secondReceiver.getObjectValue());
        const auto interpreted = interpretedReceiver.getMemberValue(propertyId);
        BOOST_TEST(interpreted.getValue().getIntegerValue() == 4);
        auto snapshot = runtime.getNativePropertyInfo(propertyId).value();
        snapshot.getFn(nullptr, result);
        BOOST_TEST(result.getIntegerValue() == 5);
        snapshot.getFn(nullptr, result);
        BOOST_TEST(result.getIntegerValue() == 6);
        machine.getNativeProperty(propertyId, firstReceiver, result);
        BOOST_TEST(result.getIntegerValue() == 5);
        machine.setNativeProperty(propertyId, firstReceiver, RuntimeValue{NomadInteger{10}});
        BOOST_TEST(lastWrite == 11);
        otherMachine.setNativeProperty(propertyId, secondReceiver, RuntimeValue{NomadInteger{20}});
        BOOST_TEST(lastWrite == 22);
        snapshot.setFn(nullptr, RuntimeValue{NomadInteger{30}});
        BOOST_TEST(lastWrite == 31);
        machine.setNativeProperty(propertyId, firstReceiver, RuntimeValue{NomadInteger{40}});
        BOOST_TEST(lastWrite == 43);
        const InterpreterValue assignedValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{50}});
        interpretedReceiver.setMemberValue(propertyId, assignedValue);
        BOOST_TEST(lastWrite == 54);
    }

    BOOST_TEST(firstReceiver.getObjectValue()->getReferenceCount() == 1U);
    BOOST_TEST(secondReceiver.getObjectValue()->getReferenceCount() == 1U);
}

BOOST_AUTO_TEST_CASE(raw_property_state_survives_reentry_catalog_growth_and_exceptions) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    RuntimeValue receiver;
    RuntimeValue savedReceiver;
    const RuntimeValueGuard receiverOwner(*type, &receiver);
    const RuntimeValueGuard savedOwner(*type, &savedReceiver);
    receiver.setObjectValue(new TestObject);
    savedReceiver.setObjectValue(new TestObject);
    auto propertyId = PropertyId::INVALID;
    auto reentered = false;
    auto nestedValue = NomadInteger{0};
    auto throwSetter = true;
    auto lastWrite = NomadInteger{0};
    propertyId = runtime.registerNativeClassProperty(type->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "reentrantValue",
        .getter = [
            calls = NomadInteger{0},
            &runtime,
            type,
            &propertyId,
            &receiver,
            &reentered,
            &nestedValue
        ](VirtualMachine* active, RuntimeValue& result) mutable {
            BOOST_TEST(active->getThis() == receiver.getObjectValue());
            ++calls;
            if (!reentered) {
                reentered = true;
                for (auto index = 0; index < 64; ++index) {
                    BOOST_REQUIRE(runtime.registerNativeClassProperty(type->getId(), {
                        .valueType = runtime.getIntegerType(),
                        .name = "growthValue" + std::to_string(index),
                        .getter = [](VirtualMachine*, RuntimeValue& value) { value.setIntegerValue(0); }
                    }).isValid());
                }

                RuntimeValue nested;
                active->getNativeProperty(propertyId, receiver, nested);
                nestedValue = nested.getIntegerValue();
                BOOST_TEST(active->getThis() == receiver.getObjectValue());
            }

            result.setIntegerValue(calls);
        },
        .setter = [
            calls = NomadInteger{0},
            &receiver,
            &throwSetter,
            &lastWrite
        ](VirtualMachine* active, const RuntimeValue& value) mutable {
            BOOST_TEST(active->getThis() == receiver.getObjectValue());
            lastWrite = value.getIntegerValue() + ++calls;
            if (throwSetter) {
                active->fault("Expected stateful property failure");
            }
        },
        .documentation = ""
    });
    BOOST_REQUIRE(propertyId.isValid());
    const auto* descriptor = runtime.getNativeProperty(propertyId);
    VirtualMachine machine(&runtime);
    machine.enterNativeFrame(savedReceiver);
    const auto before = machine.captureExecutionState();
    RuntimeValue result;
    machine.getNativeProperty(propertyId, receiver, result);
    BOOST_TEST(nestedValue == 2);
    BOOST_TEST(result.getIntegerValue() == 2);
    BOOST_TEST(machine.getThis() == savedReceiver.getObjectValue());
    BOOST_TEST(runtime.getNativeProperty(propertyId) == descriptor);
    machine.getNativeProperty(propertyId, receiver, result);
    BOOST_TEST(result.getIntegerValue() == 3);
    BOOST_CHECK_EXCEPTION(
        machine.setNativeProperty(propertyId, receiver, RuntimeValue{NomadInteger{10}}),
        VirtualMachineException,
        [](const auto& error) {

            return NomadString{error.what()} == "Expected stateful property failure";
        }
    );
    BOOST_TEST(lastWrite == 11);
    BOOST_TEST(machine.getThis() == savedReceiver.getObjectValue());
    throwSetter = false;
    machine.setNativeProperty(propertyId, receiver, RuntimeValue{NomadInteger{10}});
    BOOST_TEST(lastWrite == 12);
    const auto after = machine.captureExecutionState();
    BOOST_TEST(after.instructionIndex == before.instructionIndex);
    BOOST_TEST(after.stackIndex == before.stackIndex);
    BOOST_TEST(after.parameterIndex == before.parameterIndex);
    BOOST_TEST(after.variableIndex == before.variableIndex);
    BOOST_TEST(after.running == before.running);
    BOOST_TEST(after.receiver.getObjectValue() == before.receiver.getObjectValue());
    BOOST_TEST(receiver.getObjectValue()->getReferenceCount() == 1U);
    BOOST_TEST(savedReceiver.getObjectValue()->getReferenceCount() == 1U);
}

BOOST_AUTO_TEST_CASE(compiled_method_receives_receiver_and_arguments) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    registerTestObject(runtime);

    const auto functionId = compileFunction(runtime, "object = new TestObject\nreturn object.increment \"abc\".length");
    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);

    BOOST_TEST(result.getIntegerValue() == 7);
}

BOOST_AUTO_TEST_CASE(compiled_method_binding_rejects_null_receivers_from_native_functions) {
    nomad::test::LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Parse) {

            return;
        }

        const auto* type = runtime.getTypeByName("NullMethodReceiver");
        BOOST_REQUIRE(type != nullptr);
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "missingObject",
            [](VirtualMachine* active) { active->getResult().setObjectValue(nullptr); },
            {},
            type,
            ""
        ).isValid());
    });
    fixture.addFunction("main",
        "class NullMethodReceiver\nvalue = 42\nfun constant\nreturn this.value\nend\nend\n"
        "return (missingObject).constant"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    runtime.initializeScripts();
    const auto objectsBefore = Runtime::getObjectCount();
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE(outcome.fault.has_value());
    BOOST_TEST(*outcome.fault == "Object method has no instance");
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(auto_static_calls_do_not_require_a_live_instance_in_compiled_or_interpreter_source) {
    nomad::test::LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    fixture.getCompiler().registerPhaseHook([&runtime](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Parse) {
            return;
        }

        const auto* type = runtime.getTypeByName("NullStaticReceiver");
        BOOST_REQUIRE(type != nullptr);
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "missingStaticObject",
            [](VirtualMachine* machine) { machine->getResult().setObjectValue(nullptr); },
            {}, type, ""
        ).isValid());
    });
    fixture.addFunction("main",
        "class NullStaticReceiver\nfun constant\nreturn 42\nend\nend\n"
        "return missingStaticObject.constant\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    const Interpreter interpreter(fixture.getVirtualMachine());
    InterpreterContext context(interpreter);
    BOOST_REQUIRE(interpreter.execute("missingStaticObject.constant", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(compiled_properties_and_methods_mutate_parameter_instances) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    registerTestObject(runtime);

    const auto functionId = compileFunction(runtime,
        "fun change object:TestObject\n"
        " object.value = 10\n"
        " object.increment 3\n"
        "end\n"
        "object = new TestObject\nchange object\nreturn object.value");
    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);

    BOOST_TEST(result.getIntegerValue() == 13);
}

BOOST_AUTO_TEST_CASE(interpreter_executes_properties_and_methods) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    registerTestObject(runtime);

    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);
    BOOST_REQUIRE(interpreter.getInterpreter().execute("object = new TestObject", interpreter));
    BOOST_REQUIRE(interpreter.getInterpreter().execute("object.value = \"abc\".length", interpreter));
    const auto methodExecuted = interpreter.getInterpreter().execute("object.increment 3", interpreter);
    const auto error = interpreter.getFirstError();
    const auto message = error.has_value() ? error->message : NomadString("Unknown interpreter error");
    BOOST_REQUIRE_MESSAGE(methodExecuted, message);
    BOOST_REQUIRE(interpreter.getInterpreter().execute("object.value", interpreter));
    BOOST_REQUIRE(interpreter.getResult() != nullptr);

    BOOST_TEST(interpreter.getResult()->getValue().getIntegerValue() == 6);
    BOOST_CHECK_THROW(machine->getThis(), VirtualMachineException);
}

BOOST_AUTO_TEST_CASE(failed_method_preserves_object_mutations_and_restores_this) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    BOOST_REQUIRE(runtime.registerNativeClassMethod(type->getId(), {
        .name = "fail",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("void"),
        .function = [](VirtualMachine* virtualMachine) {
            virtualMachine->getThisAs<TestObject>()->value = 99;
            virtualMachine->fault("Expected failure");
        },
        .documentation = NomadDoc("Fail")
    }).isValid());

    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);
    BOOST_REQUIRE(interpreter.getInterpreter().execute("object = new TestObject", interpreter));
    BOOST_TEST(!interpreter.getInterpreter().execute("object.fail", interpreter));
    BOOST_REQUIRE(interpreter.getVariableValue("object") != nullptr);
    BOOST_TEST(static_cast<TestObject*>(interpreter.getVariableValue("object")->getObjectValue())->value == 99);
    BOOST_CHECK_THROW(machine->getThis(), VirtualMachineException);
}

BOOST_AUTO_TEST_CASE(string_indexing_handles_unicode_chains_and_precedence) {
    for (const auto& [source, expected] : std::vector<std::pair<NomadString, NomadString>>{
        {"return \"Nomad\"[1]", "o"},
        {"return \"new\"[0]", "n"},
        {"return \"[\"[0]", "["},
        {"return \"]\"[0]", "]"},
        {"return \"=\"[0]", "="},
        {"return \"a\xC3\xA9\xF0\x9F\x98\x80\"[1]", "\xC3\xA9"},
        {"return \"a\xC3\xA9\xF0\x9F\x98\x80\"[2]", "\xF0\x9F\x98\x80"},
        {"return \"e\xCC\x81\"[1]", "\xCC\x81"},
        {"return (\"nomad\".toUpper)[0]", "N"},
        {"return \"Nomad\"[1 + 2].toUpper[0]", "A"},
        {"fun name\nreturn \"Nomad\"\nend\nreturn (name)[4]", "d"},
        {"return $\"letter={\"Nomad\"[1]}\"", "letter=o"},
    }) {
        BOOST_TEST_CONTEXT(source) {
            const auto runtimeOwner = Runtime::create();
            auto& runtime = *runtimeOwner;
            auto virtualMachine = runtime.createVirtualMachine();
            const auto id = compileFunction(runtime, source);
            const auto before = Runtime::getObjectCount();
            RuntimeValue result;
            virtualMachine->executeFunction(id, {}, result);
            BOOST_TEST(result.getStringObject()->getString() == expected);
            runtime.getStringType()->freeValue(&result);
            BOOST_TEST(Runtime::getObjectCount() == before);
        }
    }
}

BOOST_AUTO_TEST_CASE(string_indexer_faults_and_interpreter_recovers) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    const auto before = Runtime::getObjectCount();
    for (const auto* source : {"\"\"[0]", "\"abc\"[-1]", "\"abc\"[3]"}) {
        BOOST_TEST(!context.getInterpreter().execute(source, context));
        BOOST_REQUIRE(context.hasError());
        BOOST_TEST(context.getFirstError()->message.find("out of bounds for size") != NomadString::npos);
        BOOST_TEST(Runtime::getObjectCount() == before);
    }
    runtime.registerNativeFunction(
        "invalidText", [](VirtualMachine* vm) { vm->setStringResult("\xFF"); }, {}, runtime.getStringType(), ""
    );
    BOOST_TEST(!context.getInterpreter().execute("(invalidText)[0]", context));
    BOOST_REQUIRE(context.hasError());
    BOOST_TEST(context.getFirstError()->message.find("UTF-8") != NomadString::npos);
    BOOST_REQUIRE(context.getInterpreter().execute("\"hello\"[1].length", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 1);
}

BOOST_AUTO_TEST_CASE(compiled_and_interpreted_indexers_keep_owner_identity_after_catalog_growth) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* type = registerTestObject(runtime);
    const auto indexerId = runtime.registerNativeClassIndexer(type->getId(), {
        .valueTypeId = runtime.getIntegerType()->getId(),
        .indexTypes = {runtime.getIntegerType()->getId()},
        .getter = [](VirtualMachine* machine) {
            machine->setIntegerResult(machine->getThisAs<TestObject>()->value + machine->getIntegerParameter(0));
        },
        .setter = [](VirtualMachine* machine) {
            machine->getThisAs<TestObject>()->value = machine->getIntegerParameter(0) + machine->getIntegerParameter(1);
        },
        .documentation = ""
    });
    BOOST_REQUIRE(indexerId.isValid());
    const auto* original = type->getNativeIndexer(1);
    BOOST_REQUIRE(original != nullptr);
    const auto functionId = compileFunction(runtime,
        "value = new TestObject\nvalue[2] = 40\nreturn value[3]");
    for (auto count = NomadIndex{2}; count <= 32; ++count) {
        BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
            .valueTypeId = runtime.getIntegerType()->getId(),
            .indexTypes = std::vector<TypeId>(count, runtime.getIntegerType()->getId()),
            .getter = [](VirtualMachine* machine) { machine->setIntegerResult(-1); },
            .setter = {},
            .documentation = ""
        }).isValid());
    }
    BOOST_TEST(type->getNativeIndexer(1) == original);
    BOOST_TEST(runtime.getNativeIndexers()[toNomadIndex(indexerId.id)] == original);
    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);
    BOOST_TEST(result.getIntegerValue() == 45);
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    BOOST_REQUIRE(context.getInterpreter().execute("value = new TestObject", context));
    BOOST_REQUIRE(context.getInterpreter().execute("value[5] = 7", context));
    BOOST_REQUIRE(context.getInterpreter().execute("value[6]", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 18);
}

BOOST_AUTO_TEST_CASE(write_only_indexer_supports_assignment_but_not_reads) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* type = registerTestObject(runtime);
    BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
        .valueTypeId = runtime.getIntegerType()->getId(),
        .indexTypes = {runtime.getIntegerType()->getId()},
        .getter = {},
        .setter = [](VirtualMachine* vm) {
            vm->getThisAs<TestObject>()->value = vm->getIntegerParameter(0) + vm->getIntegerParameter(1);
        },
        .documentation = ""
    }).isValid());
    const auto id = compileFunction(runtime, "value = new TestObject\nvalue[2] = 5\nreturn value.value");
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_TEST(result.getIntegerValue() == 7);
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    BOOST_REQUIRE(context.getInterpreter().execute("value = new TestObject", context));
    BOOST_REQUIRE(context.getInterpreter().execute("value[3] = 8", context));
    BOOST_REQUIRE(context.getInterpreter().execute("value.value", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 11);
    BOOST_TEST(!context.getInterpreter().execute("value[0]", context));
    BOOST_REQUIRE(context.hasError());
    BOOST_TEST(context.getFirstError()->message.find("write-only") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(indexer_callbacks_release_operands_and_partial_results_on_fault) {
    for (const auto* source : {"return (new TestObject)[0]", "(new TestObject)[0] = \"assigned\""}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto* type = registerTestObject(runtime);
        BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
            .valueTypeId = runtime.getStringType()->getId(),
            .indexTypes = {runtime.getIntegerType()->getId()},
            .getter = [](VirtualMachine* vm) {
                vm->setStringResult("partial");
                vm->fault("Indexer getter failed");
            },
            .setter = [](VirtualMachine* vm) {
                vm->fault("Indexer setter failed");
            },
            .documentation = ""
        }).isValid());
        const auto id = compileFunction(runtime, source);
        auto machine = runtime.createVirtualMachine();
        const auto before = Runtime::getObjectCount();
        for (auto attempt = 0; attempt < 2; ++attempt) {
            BOOST_CHECK_THROW(machine->run(runtime.getScriptFunction(id), {}), VirtualMachineException);
            BOOST_TEST(Runtime::getObjectCount() == before);
            BOOST_CHECK_THROW(machine->getThis(), VirtualMachineException);
        }
    }
}

BOOST_AUTO_TEST_CASE(interpreter_indexer_failures_release_operands_and_partial_read_results) {
    for (const auto* source : {"(new TestObject)[0]", "(new TestObject)[0] = \"assigned\""}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto* type = registerTestObject(runtime);
        auto indexerCalls = 0;
        BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
            .valueTypeId = runtime.getStringType()->getId(),
            .indexTypes = {runtime.getIntegerType()->getId()},
            .getter = [&](VirtualMachine* machine) {
                ++indexerCalls;
                machine->setStringResult("partial indexer result");
                throw NomadException("Expected interpreter indexer failure");
            },
            .setter = [&](VirtualMachine*) {
                ++indexerCalls;
                throw NomadException("Expected interpreter indexer failure");
            },
            .documentation = ""
        }).isValid());
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        InterpreterContext context(interpreter);
        const auto stringsBefore = RuntimeValue::getLiveStringCount();
        const auto objectsBefore = Runtime::getObjectCount();
        BOOST_TEST(!interpreter.execute(source, context));
        BOOST_REQUIRE(context.hasError());
        BOOST_TEST(context.getFirstError()->message.find("Expected interpreter indexer failure") != NomadString::npos);
        BOOST_TEST(context.getResult() == nullptr);
        BOOST_TEST(indexerCalls == 1);
        BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
        BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
    }
}

BOOST_AUTO_TEST_CASE(interpreter_indexers_restore_borrowed_registers_on_success_and_failure) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    auto fail = false;
    BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
        .valueTypeId = runtime.getStringType()->getId(),
        .indexTypes = {runtime.getIntegerType()->getId()},
        .getter = [&](VirtualMachine* active) {
            active->setIntegerIntermediate(73);
            active->setStringResult("indexed value");
            if (fail) {
                throw NomadException("Expected indexer register restoration failure");
            }
        }
    }).isValid());
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    InterpreterContext context(interpreter);
    RuntimeValue savedResult{NomadString{"enclosing result"}};
    const RuntimeValueGuard resultOwner(*runtime.getStringType(), &savedResult);
    RuntimeValue savedIntermediate{NomadString{"enclosing intermediate"}};
    const RuntimeValueGuard intermediateOwner(*runtime.getStringType(), &savedIntermediate);
    machine->setResult(savedResult);
    machine->setIntermediate(savedIntermediate);
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto objectsBefore = Runtime::getObjectCount();
    for (const auto formatting : {false, true}) {
        for (const auto failure : {false, true}) {
            fail = failure;
            if (formatting) {
                if (fail) {
                    BOOST_CHECK_THROW(
                        static_cast<void>(interpreter.formatString(
                            context,
                            "{(new TestObject)[0]}",
                            "indexer.nomad",
                            1,
                            1
                        )),
                        NomadException
                    );
                } else {
                    const auto formatted = interpreter.formatString(
                        context,
                        "{(new TestObject)[0]}",
                        "indexer.nomad",
                        1,
                        1
                    );
                    BOOST_TEST(formatted.text == "indexed value");
                }
            } else {
                const auto succeeded = interpreter.execute("(new TestObject)[0]", context);
                BOOST_TEST(succeeded == !fail);
                if (succeeded) {
                    BOOST_REQUIRE(context.getResult() != nullptr);
                    BOOST_TEST(context.getResult()->getValue().getStringValue() == "indexed value");
                } else {
                    BOOST_REQUIRE(context.hasError());
                    BOOST_TEST(context.getFirstError()->message.find(
                        "Expected indexer register restoration failure") != NomadString::npos);
                }
            }

            context.clearResult();
            BOOST_TEST(machine->getResult().getObjectValue() == savedResult.getObjectValue());
            BOOST_TEST(machine->getIntermediate().getObjectValue() == savedIntermediate.getObjectValue());
            BOOST_TEST(savedResult.getObjectValue()->getReferenceCount() == 1U);
            BOOST_TEST(savedIntermediate.getObjectValue()->getReferenceCount() == 1U);
            BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
            BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
        }
    }
}

BOOST_AUTO_TEST_CASE(indexers_support_object_valued_keys_and_literal_delimiters) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* type = registerTestObject(runtime);
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {{runtime.getStringType()->getId(), "text", ""}},
        .function = [](VirtualMachine* machine) {
            auto object = std::make_unique<TestObject>();
            object->value = static_cast<NomadInteger>(machine->getStringParameter(0)->getLength());
            machine->getResult().setObjectValue(object.release());
        },
        .documentation = ""
    }).isValid());
    BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
        .valueTypeId = runtime.getIntegerType()->getId(),
        .indexTypes = {runtime.getStringType()->getId()},
        .getter = [](VirtualMachine* vm) {
            BOOST_TEST(vm->getStringParameter(0)->getLength() == 1);
            vm->setIntegerResult(vm->getThisAs<TestObject>()->value);
        },
        .setter = [](VirtualMachine* vm) {
            BOOST_TEST(vm->getStringParameter(0)->getString() == "]");
            vm->getThisAs<TestObject>()->value = vm->getIntegerParameter(1);
        },
        .documentation = ""
    }).isValid());
    const auto id = compileFunction(runtime,
        "literal = new TestObject \"[\"\nassert literal.value == 1\n"
        "value = new TestObject\nvalue[\"]\"] = 9\nreturn value[\"[\"]"
    );
    const auto before = Runtime::getObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_TEST(result.getIntegerValue() == 9);
    BOOST_TEST(Runtime::getObjectCount() == before);
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_REQUIRE(context.getInterpreter().execute("literal = new TestObject \"[\"", context));
        BOOST_REQUIRE(context.getInterpreter().execute("literal.value == 1", context));
        BOOST_TEST(context.getResult()->getValue().getBooleanValue());
        BOOST_REQUIRE(context.getInterpreter().execute("value = new TestObject", context));
        BOOST_REQUIRE(context.getInterpreter().execute("value[\"]\"] = 10", context));
        BOOST_REQUIRE(context.getInterpreter().execute("value[\"=\"]", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 10);
    }
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(two_dimensional_indexers_evaluate_once_in_order_with_distinct_key_types) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* type = registerTestObject(runtime);
    NomadString calls;
    BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
        .valueTypeId = runtime.getIntegerType()->getId(),
        .indexTypes = {runtime.getStringType()->getId(), runtime.getIntegerType()->getId()},
        .getter = [&calls](VirtualMachine* machine) {
            calls += "get";
            machine->setIntegerResult(machine->getThisAs<TestObject>()->value +
                static_cast<NomadInteger>(machine->getStringParameter(0)->getLength()) + machine->getIntegerParameter(1));
        },
        .setter = [&calls](VirtualMachine* machine) {
            calls += "set";
            machine->getThisAs<TestObject>()->value = machine->getIntegerParameter(2) +
                static_cast<NomadInteger>(machine->getStringParameter(0)->getLength()) + machine->getIntegerParameter(1);
        },
        .documentation = ""
    }).isValid());
    runtime.registerNativeFunction("receiver", [&calls](VirtualMachine* machine) {
        calls += "receiver";
        machine->getResult().setObjectValue(new TestObject);
    }, {}, type, "");
    runtime.registerNativeFunction("first", [&calls](VirtualMachine* machine) {
        calls += "first";
        machine->setStringResult("key");
    }, {}, runtime.getStringType(), "");
    runtime.registerNativeFunction("second", [&calls](VirtualMachine* machine) {
        calls += "second";
        machine->setIntegerResult(2);
    }, {}, runtime.getIntegerType(), "");
    runtime.registerNativeFunction("assigned", [&calls](VirtualMachine* machine) {
        calls += "assigned";
        machine->setIntegerResult(7);
    }, {}, runtime.getIntegerType(), "");
    const auto readId = compileFunction(runtime, "return (receiver)[(first) (second)]");
    auto compiler = runtime.createCompiler();
    CompilerContext compilation(compiler.get());
    compiler->registerSources(&compilation, {{{"write", {"write.nomad",
        "(receiver)[(first) (second)] = assigned"
    }}}, {}});
    BOOST_REQUIRE(compiler->compileFunctions(&compilation));
    const auto before = Runtime::getObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(readId, {}, result);
    BOOST_TEST(result.getIntegerValue() == 9);
    BOOST_TEST(calls == "receiversecondfirstget");
    calls.clear();
    virtualMachine->executeFunction(runtime.getScriptFunctionId("write"), {}, result);
    BOOST_TEST(calls == "receiverassignedsecondfirstset");
    BOOST_TEST(Runtime::getObjectCount() == before);
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    calls.clear();
    BOOST_REQUIRE(context.getInterpreter().execute("(receiver)[(first) (second)]", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 9);
    BOOST_TEST(calls == "receiversecondfirstget");
    calls.clear();
    BOOST_REQUIRE(context.getInterpreter().execute("(receiver)[(first) (second)] = assigned", context));
    BOOST_TEST(calls == "receiverassignedsecondfirstset");
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(two_dimensional_access_permissions_are_checked_in_both_execution_modes) {
    for (const auto readOnly : {false, true}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto virtualMachine = runtime.createVirtualMachine();
        const auto* type = registerTestObject(runtime);
        const NativeFunctionFn getter = [](VirtualMachine* machine) {
            machine->setIntegerResult(machine->getThisAs<TestObject>()->value +
                machine->getIntegerParameter(0) + machine->getIntegerParameter(1));
        };
        const NativeFunctionFn setter = [](VirtualMachine* machine) {
            machine->getThisAs<TestObject>()->value =
                machine->getIntegerParameter(0) + machine->getIntegerParameter(1) + machine->getIntegerParameter(2);
        };
        BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
            .valueTypeId = runtime.getIntegerType()->getId(),
            .indexTypes = {runtime.getIntegerType()->getId(), runtime.getIntegerType()->getId()},
            .getter = readOnly ? getter : NativeFunctionFn{},
            .setter = readOnly ? NativeFunctionFn{} : setter,
            .documentation = ""
        }).isValid());
        const auto id = compileFunction(runtime, readOnly
            ? "object = new TestObject\nreturn object[1 2]"
            : "object = new TestObject\nobject[1 2] = 7\nreturn object.value");
        RuntimeValue result;
        virtualMachine->executeFunction(id, {}, result);
        BOOST_TEST(result.getIntegerValue() == (readOnly ? 7 : 10));
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_REQUIRE(context.getInterpreter().execute("object = new TestObject", context));
        BOOST_REQUIRE(context.getInterpreter().execute(readOnly ? "object[1 2]" : "object[1 2] = 7", context));
        const auto* rejected = readOnly ? "object[0 0] = 1" : "object[0 0]";
        BOOST_TEST(!context.getInterpreter().execute(rejected, context));
        BOOST_REQUIRE(context.hasError());
        BOOST_TEST(context.getFirstError()->message.find(readOnly ? "read-only" : "write-only") != NomadString::npos);
        auto compiler = runtime.createCompiler();
        CompilerContext compilation(compiler.get());
        compiler->registerSources(&compilation, {{{"rejected", {"rejected.nomad",
            NomadString("object = new TestObject\n") + rejected
        }}}, {}});
        BOOST_TEST(!compiler->compileFunctions(&compilation));
        BOOST_REQUIRE(compilation.hasError());
        BOOST_TEST(compilation.getFirstError()->message.find(readOnly ? "read-only" : "write-only") != NomadString::npos);
    }
}

BOOST_AUTO_TEST_CASE(two_dimensional_interpreter_stops_after_a_failed_index_without_leaking_operands) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    NomadString calls;
    BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
        .valueTypeId = runtime.getIntegerType()->getId(),
        .indexTypes = {runtime.getStringType()->getId(), runtime.getStringType()->getId()},
        .getter = [&calls](VirtualMachine* machine) {
            calls += "get";
            machine->setIntegerResult(1);
        },
        .setter = [&calls](VirtualMachine*) {
            calls += "set";
        },
        .documentation = ""
    }).isValid());
    runtime.registerNativeFunction("first", [&calls](VirtualMachine* machine) {
        calls += "first";
        machine->fault("First index failed");
    }, {}, runtime.getStringType(), "");
    runtime.registerNativeFunction("second", [&calls](VirtualMachine* machine) {
        calls += "second";
        machine->setStringResult("second");
    }, {}, runtime.getStringType(), "");
    runtime.registerNativeFunction("assigned", [&calls](VirtualMachine* machine) {
        calls += "assigned";
        machine->setIntegerResult(2);
    }, {}, runtime.getIntegerType(), "");
    RuntimeValue empty;
    runtime.getStringType()->initValue(&empty);
    runtime.getStringType()->freeValue(&empty);
    const auto before = Runtime::getObjectCount();
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        for (const auto* source : {
            "(new TestObject)[(first) (second)]", "(new TestObject)[(first) (second)] = assigned"
        }) {
            calls.clear();
            BOOST_TEST(!context.getInterpreter().execute(source, context));
            BOOST_REQUIRE(context.hasError());
            BOOST_TEST(context.getFirstError()->message.find("First index failed") != NomadString::npos);
            BOOST_TEST(calls == (NomadStringView(source).ends_with("assigned") ? "assignedsecondfirst" : "secondfirst"));
            BOOST_TEST(Runtime::getObjectCount() == before);
        }
    }
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(two_dimensional_indexer_faults_release_object_keys_receiver_and_partial_results) {
    for (const auto* source : {
        "return (new TestObject)[\"first\" \"second\"]",
        "(new TestObject)[\"first\" \"second\"] = \"assigned\""
    }) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto* type = registerTestObject(runtime);
        BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
            .valueTypeId = runtime.getStringType()->getId(),
            .indexTypes = {runtime.getStringType()->getId(), runtime.getStringType()->getId()},
            .getter = [](VirtualMachine* machine) {
                machine->setStringResult("partial");
                machine->fault("Getter failed");
            },
            .setter = [](VirtualMachine* machine) {
                machine->fault("Setter failed");
            },
            .documentation = ""
        }).isValid());
        const auto id = compileFunction(runtime, source);
        auto machine = runtime.createVirtualMachine();
        const auto before = Runtime::getObjectCount();
        for (auto attempt = 0; attempt < 2; ++attempt) {
            BOOST_CHECK_THROW(machine->run(runtime.getScriptFunction(id), {}), VirtualMachineException);
            BOOST_TEST(Runtime::getObjectCount() == before);
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
        }
        {
            const Interpreter contextEvaluator(*machine);
            InterpreterContext context(contextEvaluator);
            const auto* expression = NomadString(source).starts_with("return ") ? source + 7 : source;
            BOOST_TEST(!context.getInterpreter().execute(expression, context));
            BOOST_REQUIRE(context.hasError());
            BOOST_TEST(context.getFirstError()->message.find("failed") != NomadString::npos);
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
            BOOST_REQUIRE(context.getInterpreter().execute("1 + 2", context));
            BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 3);
        }
        BOOST_TEST(Runtime::getObjectCount() == before);
    }
}

BOOST_AUTO_TEST_CASE(native_property_reentry_restores_outer_receivers_on_success_and_exception) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    RuntimeValue outerReceiver;
    const RuntimeValueGuard outerGuard(*type, &outerReceiver);
    outerReceiver.setObjectValue(new TestObject);
    RuntimeValue innerReceiver;
    const RuntimeValueGuard innerGuard(*type, &innerReceiver);
    innerReceiver.setObjectValue(new TestObject);
    auto failInner = false;
    auto failOuter = false;
    const auto innerProperty = runtime.registerNativeClassProperty(type->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "innerState",
        .getter = [&](VirtualMachine* machine, RuntimeValue& result) {
            BOOST_TEST(machine->getThis() == innerReceiver.getObjectValue());
            if (failInner) {
                throw NomadException("Expected inner property failure");
            }

            result.setIntegerValue(17);
        }
    });
    BOOST_REQUIRE(innerProperty.isValid());
    const auto outerProperty = runtime.registerNativeClassProperty(type->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "outerState",
        .getter = [&](VirtualMachine* machine, RuntimeValue& result) {
            BOOST_TEST(machine->getThis() == outerReceiver.getObjectValue());
            RuntimeValue nested;
            if (failInner) {
                BOOST_CHECK_THROW(machine->getNativeProperty(innerProperty, innerReceiver, nested), NomadException);
            } else {
                machine->getNativeProperty(innerProperty, innerReceiver, nested);
                BOOST_TEST(nested.getIntegerValue() == 17);
            }

            BOOST_TEST(machine->getThis() == outerReceiver.getObjectValue());
            if (failOuter) {
                throw NomadException("Expected outer property failure");
            }

            result.setIntegerValue(41);
        }
    });
    BOOST_REQUIRE(outerProperty.isValid());
    for (const auto innerFailure : {false, true}) {
        failInner = innerFailure;
        for (const auto outerFailure : {false, true}) {
            failOuter = outerFailure;
            auto machine = runtime.createVirtualMachine();
            RuntimeValue result;
            if (failOuter) {
                BOOST_CHECK_THROW(machine->getNativeProperty(outerProperty, outerReceiver, result), NomadException);
            } else {
                machine->getNativeProperty(outerProperty, outerReceiver, result);
                BOOST_TEST(result.getIntegerValue() == 41);
            }

            BOOST_TEST(outerReceiver.getObjectValue()->getReferenceCount() == 1U);
            BOOST_TEST(innerReceiver.getObjectValue()->getReferenceCount() == 1U);
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
        }
    }
}

BOOST_AUTO_TEST_CASE(indexers_support_arbitrary_arity_and_restore_native_parameter_frames) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* type = registerTestObject(runtime);
    const auto increment = std::get<CallableId>(runtime.getNativeMemberId(type, "increment").value());
    auto* nested = new TestObject;
    RuntimeValue nestedReceiver;
    nestedReceiver.setObjectValue(nested);
    for (const auto count : {NomadIndex{1}, NomadIndex{2}, NomadIndex{3}, NomadIndex{5}, NomadIndex{8}}) {
        std::vector<TypeId> types(count, runtime.getIntegerType()->getId());
        types.back() = runtime.getStringType()->getId();
        BOOST_REQUIRE(runtime.registerNativeClassIndexer(type->getId(), {
            .valueTypeId = runtime.getIntegerType()->getId(),
            .indexTypes = types,
            .getter = [count, increment, &nestedReceiver](VirtualMachine* machine) {
                const auto* receiver = machine->getThisAs<TestObject>();
                const auto first = machine->getParameter(0);
                const InterpreterValue nested(machine->getRuntime()->getMethod(increment)->getClassType(), nestedReceiver);
                const InterpreterValue amount(machine->getRuntime()->getIntegerType(), RuntimeValue{NomadInteger{1}});
                static_cast<void>(Interpreter{*machine}.runObjectMethod(nested, increment, {&amount, 1}));
                BOOST_TEST(machine->getThisAs<TestObject>() == receiver);
                if (count > 1) {
                    BOOST_TEST(machine->getIntegerParameter(0) == first.getIntegerValue());
                }
                auto total = receiver->value;
                for (auto index = NomadIndex{0}; index + 1 < count; ++index) {
                    total += static_cast<NomadInteger>(index + 1) * machine->getIntegerParameter(index);
                }
                total += static_cast<NomadInteger>(machine->getStringParameter(count - 1)->getLength());
                machine->setIntegerResult(total);
            },
            .setter = [count](VirtualMachine* machine) {
                BOOST_TEST(machine->getStringParameter(count - 1)->getString() == "key");
                machine->getThisAs<TestObject>()->value = machine->getIntegerParameter(count);
            },
            .documentation = "Arbitrary arity"
        }).isValid());
    }
    RuntimeValue empty;
    runtime.getStringType()->initValue(&empty);
    runtime.getStringType()->freeValue(&empty);
    for (const auto count : {NomadIndex{1}, NomadIndex{2}, NomadIndex{3}, NomadIndex{5}, NomadIndex{8}}) {
        NomadString indexes;
        auto expected = NomadInteger{10};
        for (auto index = NomadIndex{0}; index + 1 < count; ++index) {
            indexes += toString(index + 1) + " ";
            expected += static_cast<NomadInteger>((index + 1) * (index + 1));
        }
        indexes += "\"key\"";
        BOOST_TEST_CONTEXT("Index count " << count) {
            const auto name = "arity" + toString(count);
            auto compiler = runtime.createCompiler();
            CompilerContext compilation(compiler.get());
            compiler->registerSources(&compilation, {{{name, {name + ".nomad",
                "object = new TestObject\nobject[" + indexes + "] = 7\nreturn object[" + indexes + "]"
            }}}, {}});
            const auto compiled = compiler->compileFunctions(&compilation);
            BOOST_REQUIRE_MESSAGE(compiled,
                (compilation.getFirstError() ? compilation.getFirstError()->message : "Compilation failed"));
            const auto before = Runtime::getObjectCount();
            RuntimeValue result;
            virtualMachine->executeFunction(runtime.getScriptFunctionId(name), {}, result);
            BOOST_TEST(result.getIntegerValue() == expected);
            BOOST_TEST(Runtime::getObjectCount() == before);
            {
                auto machine = runtime.createVirtualMachine();
                const Interpreter contextEvaluator(*machine);
                InterpreterContext context(contextEvaluator);
                BOOST_REQUIRE(context.getInterpreter().execute("object = new TestObject", context));
                BOOST_REQUIRE(context.getInterpreter().execute("object[" + indexes + "] = 7", context));
                BOOST_REQUIRE(context.getInterpreter().execute("object[" + indexes + "]", context));
                BOOST_TEST(context.getResult()->getValue().getIntegerValue() == expected);
                BOOST_TEST(!context.getInterpreter().execute("object[" + indexes + " 0]", context));
                BOOST_REQUIRE(context.getInterpreter().execute("object[" + indexes + "]", context));
                BOOST_TEST(context.getResult()->getValue().getIntegerValue() == expected);
                BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
            }
            BOOST_TEST(Runtime::getObjectCount() == before);
        }
    }
    nestedReceiver.freeObjectValue();
}

BOOST_AUTO_TEST_CASE(host_method_calls_preserve_reference_semantics_and_return_owned_values) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    const auto increment = runtime.resolveMethod(type, "increment", {runtime.getIntegerType()});
    BOOST_REQUIRE(increment.isResolved());
    const auto resetId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "reset",
        .parameters = {},
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [](VirtualMachine* active) { active->getThisAs<TestObject>()->value = 4; }
    });
    const auto selfId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "self",
        .parameters = {},
        .returnTypeId = type->getId(),
        .function = [](VirtualMachine* active) {
            auto* object = active->getThis();
            object->addRef();
            active->getResult().setObjectValue(object);
        }
    });
    const auto echoId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "echo",
        .parameters = {{runtime.getStringType()->getId(), "text", ""}},
        .returnTypeId = runtime.getStringType()->getId(),
        .function = [](VirtualMachine* active) {
            auto& argument = active->getParameterStorage(0, 1)[0];
            active->getResult().copyObjectValue(argument);
            argument.freeObjectValue();
            argument.setStringValue("changed argument");
        }
    });
    BOOST_REQUIRE(resetId.isValid() && selfId.isValid() && echoId.isValid());
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        std::optional<InterpreterValue> retainedText;
        {
            auto machine = runtime.createVirtualMachine();
            const Interpreter interpreter(*machine);
            machine->pushInteger(1234);
            machine->setIntegerResult(41);
            machine->setIntegerIntermediate(43);
            const auto receiver = interpreter.construct(type->getConstructors().front()->getId(), {});
            const InterpreterValue amount(runtime.getIntegerType(), RuntimeValue{NomadInteger{3}});
            InterpreterContext context(interpreter);
            context.setResult(runtime.getIntegerType(), RuntimeValue{NomadInteger{99}});
            const auto result = interpreter.runObjectMethod(receiver, increment.id, {&amount, 1});
            BOOST_TEST(result.getValue().getIntegerValue() == 7);
            BOOST_TEST(amount.getValue().getIntegerValue() == 3);
            BOOST_TEST(receiver.getValue().asObject<TestObject>()->value == 7);
            BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 99);
            {
                const auto returned = interpreter.runObjectMethod(receiver, selfId, {});
                BOOST_TEST(returned.getType() == type);
                BOOST_TEST(returned.getValue().getObjectValue() == receiver.getValue().getObjectValue());
                BOOST_TEST(receiver.getValue().getObjectValue()->getReferenceCount() == 2U);
            }
            BOOST_TEST(receiver.getValue().getObjectValue()->getReferenceCount() == 1U);
            RuntimeValue source{NomadString{"original argument"}};
            const InterpreterValue text(runtime.getStringType(), source);
            source.freeObjectValue();
            retainedText = interpreter.runObjectMethod(receiver, echoId, {&text, 1});
            BOOST_TEST(text.getValue().getStringValue() == "original argument");
            BOOST_TEST(retainedText->getValue().getStringValue() == "original argument");
            const auto reset = interpreter.runObjectMethod(receiver, resetId, {});
            BOOST_TEST(reset.getType()->isVoid());
            BOOST_TEST(reset.getStorage().data() == nullptr);
            BOOST_TEST(receiver.getValue().asObject<TestObject>()->value == 4);
            BOOST_TEST(machine->getIntegerResult() == 41);
            BOOST_TEST(machine->getIntegerIntermediate() == 43);
            BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
            machine->pop1();
        }
        BOOST_TEST(retainedText->getValue().getStringValue() == "original argument");
        BOOST_TEST(retainedText->getValue().getObjectValue()->getReferenceCount() == 1U);
    }
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(host_method_validation_precedes_stack_changes_and_execution) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    const auto increment = runtime.resolveMethod(type, "increment", {runtime.getIntegerType()});
    BOOST_REQUIRE(increment.isResolved());
    const auto functionId = runtime.registerNativeFunction("notAMethod", [](VirtualMachine*) {},
        {}, runtime.getVoidType(), "");
    const auto emptyId = runtime.registerStruct("HostMethodEmpty");
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    auto unsupportedCalls = 0;
    const auto structMethodId = runtime.registerNativeStructMethod(emptyId, {
        .name = "emptyMethod", .parameters = {}, .returnTypeId = runtime.getVoidType()->getId(),
        .function = [&](VirtualMachine*) { ++unsupportedCalls; }
    });
    const auto structArgumentId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "acceptEmpty", .parameters = {{emptyId, "empty", ""}},
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [&](VirtualMachine*) { ++unsupportedCalls; }
    });
    const auto structReturnId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "returnEmpty", .parameters = {}, .returnTypeId = emptyId,
        .function = [&](VirtualMachine*) { ++unsupportedCalls; }
    });
    const auto uncompiledId = runtime.registerScriptClassMethod(type->getId(), "uncompiled", {},
        "uncompiled.nomad", "return 1");
    BOOST_REQUIRE(functionId.isValid() && structMethodId.isValid() && structArgumentId.isValid() &&
        structReturnId.isValid() && uncompiledId.isValid());
    runtime.getScriptCallable(uncompiledId)->setReturnType(runtime.getIntegerType());
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    const auto receiver = interpreter.construct(type->getConstructors().front()->getId(), {});
    const InterpreterValue amount(runtime.getIntegerType(), RuntimeValue{NomadInteger{3}});
    const InterpreterValue boolean(runtime.getBooleanType(), RuntimeValue{true});
    const InterpreterValue empty(runtime.getTypeByName("HostMethodEmpty"), std::span<const RuntimeValue>{});
    const InterpreterValue nullReceiver(type, RuntimeValue{});
    const auto otherRuntimeOwner = Runtime::create();
    auto& otherRuntime = *otherRuntimeOwner;
    const InterpreterValue foreign(otherRuntime.getIntegerType(), RuntimeValue{NomadInteger{3}});
    auto moved = receiver;
    const auto movedDestination = std::move(moved);
    machine->pushInteger(1234);
    machine->setIntegerResult(41);
    machine->setIntegerIntermediate(43);
    BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, CallableId{}, {})), std::invalid_argument);
    BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, functionId, {})), std::invalid_argument);
    BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(
        receiver, type->getConstructors().front()->getId(), {})), std::invalid_argument);
    BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, increment.id, {})), std::invalid_argument);
    const std::array extraArguments{amount, amount};
    BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, increment.id, extraArguments)),
        std::invalid_argument);
    for (const auto* argument : std::array{&boolean, &foreign}) {
        BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, increment.id, {argument, 1})),
            std::invalid_argument);
    }
    const std::array<const InterpreterValue*, 3> invalidReceivers{&amount, &nullReceiver, &moved};
    for (const auto* invalid : invalidReceivers) {
        BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(*invalid, increment.id, {&amount, 1})),
            std::invalid_argument);
    }
    BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(empty, structMethodId, {})), std::invalid_argument);
    BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, structArgumentId, {&amount, 1})),
        std::invalid_argument);
    BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, structReturnId, {&empty, 1})),
        std::invalid_argument);
    BOOST_CHECK_EXCEPTION(static_cast<void>(interpreter.runObjectMethod(receiver, uncompiledId, {})), std::invalid_argument,
        [](const auto& error) { return NomadString{error.what()}.find("not compiled") != NomadString::npos; });
    BOOST_TEST(unsupportedCalls == 0);
    BOOST_TEST(receiver.getValue().asObject<TestObject>()->value == 4);
    BOOST_TEST(movedDestination.getValue().getObjectValue() == receiver.getValue().getObjectValue());
    BOOST_TEST(machine->getIntegerResult() == 41);
    BOOST_TEST(machine->getIntegerIntermediate() == 43);
    BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
    BOOST_TEST(interpreter.runObjectMethod(receiver, structArgumentId, {&empty, 1}).getType()->isVoid());
    const auto returnedEmpty = interpreter.runObjectMethod(receiver, structReturnId, {});
    BOOST_TEST(returnedEmpty.getType() == empty.getType());
    BOOST_TEST(returnedEmpty.getStorage().data() == nullptr);
    BOOST_TEST(unsupportedCalls == 2);
    const auto result = interpreter.runObjectMethod(receiver, increment.id, {&amount, 1});
    BOOST_TEST(result.getValue().getIntegerValue() == 7);
    machine->pop1();
}

BOOST_AUTO_TEST_CASE(host_method_reentry_and_failure_restore_receivers_arguments_and_registers) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    const auto increment = runtime.resolveMethod(type, "increment", {runtime.getIntegerType()});
    BOOST_REQUIRE(increment.isResolved());
    const auto nestedId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "nested", .parameters = {{runtime.getIntegerType()->getId(), "amount", ""}},
        .returnTypeId = runtime.getIntegerType()->getId(),
        .function = [&](VirtualMachine* active) {
            auto* object = active->getThis();
            RuntimeValue borrowedReceiver;
            borrowedReceiver.setObjectValue(object);
            const InterpreterValue receiver(type, borrowedReceiver);
            const InterpreterValue amount(runtime.getIntegerType(), active->getParameter(0));
            const Interpreter nested(*active);
            const auto result = nested.runObjectMethod(receiver, increment.id, {&amount, 1});
            BOOST_TEST(active->getThis() == object);
            BOOST_TEST(active->getIntegerParameter(0) == 3);
            active->setIntegerResult(result.getValue().getIntegerValue());
        }
    });
    const auto failingId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "failWithResult", .parameters = {{runtime.getStringType()->getId(), "text", ""}},
        .returnTypeId = runtime.getStringType()->getId(),
        .function = [](VirtualMachine* active) {
            active->getThisAs<TestObject>()->value = 99;
            active->setStringResult("partial method result");
            throw NomadException("Expected method failure");
        }
    });
    BOOST_REQUIRE(nestedId.isValid() && failingId.isValid());
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        const auto receiver = interpreter.construct(type->getConstructors().front()->getId(), {});
        const InterpreterValue amount(runtime.getIntegerType(), RuntimeValue{NomadInteger{3}});
        RuntimeValue source{NomadString{"argument"}};
        const InterpreterValue text(runtime.getStringType(), source);
        source.freeObjectValue();
        RuntimeValue savedResult{NomadString{"saved result"}};
        RuntimeValue savedIntermediate{NomadString{"saved intermediate"}};
        machine->setResult(savedResult);
        machine->setIntermediate(savedIntermediate);
        machine->pushInteger(1234);
        const auto result = interpreter.runObjectMethod(receiver, nestedId, {&amount, 1});
        BOOST_TEST(result.getValue().getIntegerValue() == 7);
        const auto live = RuntimeValue::getLiveStringCount();
        BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, failingId, {&text, 1})), NomadException);
        BOOST_TEST(receiver.getValue().asObject<TestObject>()->value == 99);
        BOOST_TEST(receiver.getValue().getObjectValue()->getReferenceCount() == 1U);
        BOOST_TEST(text.getValue().getObjectValue()->getReferenceCount() == 1U);
        BOOST_TEST(RuntimeValue::getLiveStringCount() == live);
        BOOST_TEST(machine->getResult().getObjectValue() == savedResult.getObjectValue());
        BOOST_TEST(machine->getIntermediate().getObjectValue() == savedIntermediate.getObjectValue());
        BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
        BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
        machine->pop1();
        machine->setResult(RuntimeValue{});
        machine->setIntermediate(RuntimeValue{});
        savedResult.freeObjectValue();
        savedIntermediate.freeObjectValue();
    }
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(typed_native_calls_restore_caller_state_on_stop_and_exceptions) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerTestObject(runtime);
    const auto emptyId = runtime.registerStruct("NativeControlEmpty");
    BOOST_REQUIRE(emptyId.isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    const auto* emptyType = runtime.getTypeByName("NativeControlEmpty");
    const InterpreterValue empty(emptyType, std::span<const RuntimeValue>{});
    auto action = 1;
    const auto callback = [&](VirtualMachine* active) {
        active->setIntegerResult(17);
        if (action == 2 || action == 4) {
            active->stop(RuntimeValue{NomadInteger{17}});
        }

        if (action >= 3) {
            throw NomadException("Expected native control failure");
        }
    };
    const auto functionId = runtime.registerNativeFunction("nativeControl", callback, {}, runtime.getIntegerType(), "");
    const auto methodId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "nativeControl", .parameters = {}, .returnTypeId = runtime.getIntegerType()->getId(),
        .function = callback
    });
    const auto aggregateFunctionId = runtime.registerNativeFunction(
        "aggregateNativeControl",
        callback,
        {defParameter("empty", emptyType, "")},
        emptyType,
        ""
    );
    const auto aggregateMethodId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "aggregateNativeControl",
        .parameters = {{emptyId, "empty", ""}},
        .returnTypeId = emptyId,
        .function = callback
    });
    BOOST_REQUIRE(
        functionId.isValid() && methodId.isValid() &&
        aggregateFunctionId.isValid() && aggregateMethodId.isValid()
    );
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    const auto receiver = interpreter.construct(type->getConstructors().front()->getId(), {});
    machine->pushInteger(1234);
    for (const auto callableId : {functionId, methodId, aggregateFunctionId, aggregateMethodId}) {
        const auto isMethod = callableId == methodId || callableId == aggregateMethodId;
        const auto aggregate = callableId == aggregateFunctionId || callableId == aggregateMethodId;
        const auto arguments = aggregate ?
            std::span<const InterpreterValue>{&empty, 1} : std::span<const InterpreterValue>{};
        for (const auto initiallyRunning : {false, true}) {
            for (action = 1; action <= 4; ++action) {
                machine->setIntegerResult(41);
                machine->setIntegerIntermediate(43);
                auto before = machine->captureExecutionState();
                before.running = initiallyRunning;
                machine->restoreExecutionState(before);
                const auto invoke = [&]() {

                    return isMethod ? interpreter.runObjectMethod(receiver, callableId, arguments) :
                        interpreter.runFunction(callableId, arguments);
                };
                if (action >= 3) {
                    BOOST_CHECK_THROW(static_cast<void>(invoke()), NomadException);
                } else {
                    const auto result = invoke();
                    if (aggregate) {
                        BOOST_TEST(result.getType() == emptyType);
                        BOOST_TEST(result.getStorage().empty());
                    } else {
                        BOOST_TEST(result.getValue().getIntegerValue() == 17);
                    }
                }

                const auto after = machine->captureExecutionState();
                BOOST_TEST(after.instructionIndex == before.instructionIndex);
                BOOST_TEST(after.stackIndex == before.stackIndex);
                BOOST_TEST(after.parameterIndex == before.parameterIndex);
                BOOST_TEST(after.variableIndex == before.variableIndex);
                BOOST_TEST(after.receiver.getObjectValue() == before.receiver.getObjectValue());
                BOOST_TEST(after.running == before.running);
                BOOST_TEST(machine->getIntegerResult() == 41);
                BOOST_TEST(machine->getIntegerIntermediate() == 43);
                BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
                BOOST_TEST(receiver.getValue().getObjectValue()->getReferenceCount() == 1U);
            }
        }
    }
    machine->stop(RuntimeValue{NomadInteger{41}});
    machine->pop1();
}

BOOST_AUTO_TEST_CASE(interpreter_native_reentry_does_not_stop_enclosing_bytecode) {
    nomad::test::LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto fail = false;
    const auto stoppedId = runtime.registerNativeFunction(
        "stopNestedNative",
        [&](VirtualMachine* active) {
            active->stop(RuntimeValue{NomadInteger{17}});
            if (fail) {
                throw NomadException("Expected nested native failure");
            }
        },
        {},
        runtime.getIntegerType(),
        ""
    );
    BOOST_REQUIRE(stoppedId.isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "reenterStoppedNative",
        [&](VirtualMachine* active) {
            const Interpreter interpreter(*active);
            if (fail) {
                BOOST_CHECK_EXCEPTION(
                    static_cast<void>(interpreter.runFunction(stoppedId, {})),
                    NomadException,
                    [](const auto& error) { return NomadString{error.what()} == "Expected nested native failure"; }
                );
            } else {
                BOOST_TEST(interpreter.runFunction(stoppedId, {}).getValue().getIntegerValue() == 17);
            }

            BOOST_TEST(active->isRunning());
            active->setIntegerResult(41);
        },
        {},
        runtime.getIntegerType(),
        ""
    ).isValid());
    fixture.addFunction("nestedNativeCompletion", "value = reenterStoppedNative\nreturn value + 1");
    fixture.addFunction("directNativeStop", "stopNestedNative\nreturn 99");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    for (const auto failure : {false, true}) {
        fail = failure;
        const auto outcome = fixture.execute("nestedNativeCompletion");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 42);
    }

    fail = false;
    const auto direct = fixture.execute("directNativeStop");
    BOOST_REQUIRE_MESSAGE(!direct.fault.has_value(), direct.fault.value_or(""));
    BOOST_TEST(direct.integerValue == 17);
}

BOOST_AUTO_TEST_SUITE_END()
