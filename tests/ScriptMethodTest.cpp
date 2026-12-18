// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterReceiver.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/StructType.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/String.hpp>

#include <boost/scope_exit.hpp>
#include <boost/test/unit_test.hpp>

#include <array>
#include <optional>
#include <vector>

using namespace nomad;
using namespace nomad::test;

BOOST_AUTO_TEST_SUITE(language_script_methods)

BOOST_AUTO_TEST_CASE(foreign_indexers_reuse_native_calls_and_preserve_operand_order) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    fixture.getCompiler().registerPhaseHook([&runtime](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Completed) {
            return;
        }

        const auto* type = runtime.getTypeByName("IndexedValues")->asClassType();
        runtime.bindNativeMethod(type->getNativeIndexer(1)->getterMethodId, [](VirtualMachine* machine) {
            machine->setStringResult(toString(machine->getIntegerParameter(0)));
        });
        runtime.bindNativeMethod(type->getNativeIndexer(2)->getterMethodId, [](VirtualMachine* machine) {
            machine->setIntegerResult(machine->getIntegerParameter(0) * 10 + machine->getIntegerParameter(1));
        });
    });
    fixture.addFunction("main",
        "class IndexedValues\n"
        "foreign prop [index:int]:string\n"
        "foreign prop [row:int column:int]:int\nend\n"
        "fun receiver\n"
        "global.trace = global.trace * 10 + 1\nreturn new IndexedValues\nend\n"
        "fun position value:int\n"
        "global.trace = global.trace * 10 + value\nreturn value\nend\n"
        "global.trace = 0\n"
        "assert (receiver[(position 2) (position 3)]) == 23\n"
        "assert global.trace == 132\n"
        "values = new IndexedValues\nassert values[4] == \"4\"\n"
        "return global.trace\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 132);
}

BOOST_AUTO_TEST_CASE(foreign_struct_declarations_reuse_typed_constructor_and_accessor_calls) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    fixture.getCompiler().registerPhaseHook([&runtime](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Completed) {
            return;
        }

        const auto* type = runtime.getTypeByName("NativeValue")->asStructType();
        runtime.bindNativeConstructor(type->getConstructors().front()->getId(), [](VirtualMachine* machine) {
            machine->getStorageParameter(1, 0).setIntegerValue(machine->getIntegerParameter(0));
        });
        const auto* property = type->getProperty("value");
        runtime.bindNativeMethod(property->getGetterCallableId(), [](VirtualMachine* machine) {
            machine->setIntegerResult(machine->getStorageParameter(0, 0).getIntegerValue());
        });
        runtime.bindNativeMethod(property->getSetterCallableId(), [](VirtualMachine* machine) {
            machine->getStorageParameter(1, 0).setIntegerValue(machine->getIntegerParameter(0));
        });
        runtime.bindNativeMethod(type->getMethod("advance")->getId(), [](VirtualMachine* machine) {
            auto& value = machine->getStorageParameter(1, 0);
            value.setIntegerValue(value.getIntegerValue() + machine->getIntegerParameter(0));
            machine->setIntegerResult(value.getIntegerValue());
        });
    });
    fixture.addFunction("main",
        "struct NativeValue\nstored = 0\nprivate foreign init number:int\n"
        "foreign prop value:int set\nforeign fun advance amount:int return int\n"
        "fun make number:int\nreturn new NativeValue number\nend\nend\n"
        "value = NativeValue.make 3\nassert (value.advance 2) == 5\n"
        "value.value = 7\nreturn value.value\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 7);
}

BOOST_AUTO_TEST_CASE(foreign_class_inline_setters_preserve_native_calls_and_visibility) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto values = std::array<NomadInteger, 2>{};
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Completed) {
            return;
        }

        const auto* type = runtime.getTypeByName("InlineCounter")->asClassType();
        const auto names = std::array{"value", "hidden"};
        for (auto index = NomadIndex{0}; index < names.size(); ++index) {
            const auto* property = type->getProperty(names[index]);
            BOOST_REQUIRE(property != nullptr);
            runtime.bindNativeMethod(property->getGetterCallableId(), [&, index](VirtualMachine* machine) {
                machine->setIntegerResult(values[index]);
            });
            runtime.bindNativeMethod(property->getSetterCallableId(), [&, index](VirtualMachine* machine) {
                values[index] = machine->getIntegerParameter(0);
            });
        }
    });
    fixture.addFunction("main",
        "class InlineCounter\n"
        "foreign prop value:int set\n"
        "foreign prop hidden:int private set\n"
        "fun replace amount:int\nthis.hidden = amount\nend\nend\n"
        "counter = new InlineCounter\ncounter.value = 7\ncounter.replace 9\n"
        "assert counter.hidden == 9\nreturn counter.value + counter.hidden\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 16);
    BOOST_TEST(values[0] == 7);
    BOOST_TEST(values[1] == 9);
}

BOOST_AUTO_TEST_CASE(foreign_declarations_report_invalid_syntax_and_public_type_exposure) {
    for (const auto* source : {
        "foreign class Wrong\nend\n",
        "foreign fun missing value:int return\n",
        "foreign fun duplicate value:int value:int\n",
        "foreign prop outside:int\n",
        "class Owner\nforeign prop value:void\nend\n",
        "class Owner\nforeign prop value:int set extra\nend\n",
        "class Owner\nforeign prop value:int set set\nend\n",
        "class Owner\nforeign prop value:int private\nend\n",
        "class Owner\nforeign prop value:int private set\nend\nowner = new Owner\nowner.value = 1\n",
        "class Owner\nforeign prop value:int\nset\nend\n",
        "class Owner\nforeign prop value:int\nprivate set\nend\n",
        "struct Owner\nforeign prop value:int\nset\nend\n",
        "hub owner\nforeign prop value:int\nset\nend\n",
        "hub owner\nforeign prop value:int\nprivate set\nend\n",
        "class Owner\nforeign prop value:int\nset extra\nend\n",
        "class Owner\nforeign init return int\nend\n",
        "class Owner\nforeign fun method this:int\nend\n",
        "class Owner\nprivate foreign init value:int\nend\nreturn new Owner 1\n",
        "class Owner\nforeign prop value:int\nend\nowner = new Owner\nowner.value = 1\n",
        "class Owner\nforeign prop []:int\nend\n",
        "class Owner\nforeign prop [index:int]:void\nend\n",
        "class Owner\nforeign prop [index:int]:int set\nend\n",
        "class Owner\nforeign prop [index:int]:int private set\nend\n",
        "class Owner\nforeign prop [index:int]:int\nforeign prop [other:string]:int\nend\n",
        "class Owner\nforeign prop [index:int]:int\nend\nowner = new Owner\nreturn owner[\"wrong\"]\n",
        "class Owner\nforeign prop [index:int]:int\nend\nowner = new Owner\nowner[0] = 1\n",
        "class Owner\nprivate foreign prop [index:int]:int\nend\nowner = new Owner\nreturn owner[0]\n",
        "class Owner\nforeign prop [index:int]:int\nend\nowner = new Owner\nreturn owner.getIndexedValue 0\n",
        "struct Owner\nforeign prop [index:int]:int\nend\n",
        "private class Secret\nend\nforeign fun expose value:Secret\n",
        "fun outer\nforeign fun nested\nend\n",
        "native fun former\n",
        "class Owner\nnative init\nend\n",
        "class Owner\nnative prop value:int\nend\n"
    }) {
        BOOST_TEST_CONTEXT(source) {
            const auto errors = compileErrors(source);
            BOOST_TEST(!errors.empty());
            BOOST_TEST(errors.find("Internal error") == NomadString::npos);
        }
    }
}

BOOST_AUTO_TEST_CASE(receiver_requirements_are_available_after_parsing_before_type_inference) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "evaluateReceiverScan",
        [&runtime](VirtualMachine* machine) {
            const auto callback = ClosureRef(machine->getParameter(0).asObject<Closure>());
            machine->setIntegerResult(Interpreter(*machine).runFunction(*callback, {}).getValue().getIntegerValue());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType()), "")},
        runtime.getIntegerType(), ""
    ).isValid());
    auto inspected = false;
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Resolve) {
            return;
        }

        const auto* owner = runtime.getTypeByName("ReceiverScan")->asCompositeType();
        for (const auto* name : {"constant", "literal"}) {
            const auto* method = owner->getMethod(name);
            BOOST_TEST(method->getReceiverType() == nullptr);
            BOOST_TEST(method->getReturnType() == nullptr);
        }

        for (const auto* name : {"captured", "format", "dynamic"}) {
            const auto* method = owner->getMethod(name);
            BOOST_TEST(method->getReceiverType() == owner);
            BOOST_TEST(method->getReturnType() == nullptr);
        }

        inspected = true;
    });
    fixture.addFunction("main",
        "class ReceiverScan\nvalue = 4\n"
        "fun constant\nreturn 1\nend\n"
        "fun literal\nreturn \"this is text\"\nend\n"
        "fun captured\nreturn evaluateReceiverScan fun\n"
        "return evaluateReceiverScan fun\nreturn this.value\nend\nend\nend\n"
        "fun format\nreturn $\"{this}\"\nend\n"
        "fun dynamic pattern:string\nreturn $(pattern)\nend\nend\n"
        "owner = new ReceiverScan\nreturn owner.captured\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(inspected);
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 4);
}

BOOST_AUTO_TEST_CASE(post_parse_receiver_scan_includes_statement_and_expression_children) {
    for (const auto* body : {
        "assert this.enabled\nreturn 0\n",
        "if true\nreturn 0\nelse if this.enabled\nreturn 1\nelse\nreturn 2\nend\n",
        "while this.enabled\nbreak\nend\nreturn 0\n",
        "for item in this.values\nbreak\nend\nreturn 0\n",
        "values = new int[1]\nreturn values[this.value]\n",
        "values = new int[(this.value + 1)]\nreturn values.count\n",
        "identity this.value\nreturn 0\n",
        "return identity this.value\n",
        "return -this.value\n",
        "this.value = 0\nreturn 0\n",
        "(this).value = 0\nreturn 0\n",
        "shared.width = this.value\nreturn 0\n"
    }) {
        BOOST_TEST_CONTEXT(body) {
            LanguageTestFixture fixture;
            auto& runtime = fixture.getRuntime();
            fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
                if (phase != CompilationPhase::Resolve) {
                    return;
                }

                const auto* owner = runtime.getTypeByName("ReceiverScan")->asCompositeType();
                BOOST_TEST(owner->getMethod("inspect")->getReceiverType() == owner);
                BOOST_TEST(owner->getMethod("inspect")->getReturnType() == nullptr);
                BOOST_TEST(owner->getMethod("constant")->getReceiverType() == nullptr);
            });
            fixture.addFunction("main",
                "fun identity value:int\nreturn value\nend\n"
                "hub shared\nstored = 1\nprop width shared.stored + 1\nset shared.stored = value - 1\nend\n"
                "class ReceiverScan\nvalue = 0\nenabled = true\nvalues = new int[1]\n"
                "fun constant\nreturn 0\nend\nfun inspect\n" + NomadString{body} + "end\nend\nreturn 0\n"
            );
            BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        }
    }
}

BOOST_AUTO_TEST_CASE(auto_static_methods_keep_their_owner_and_support_type_and_instance_calls) {
    for (const auto* declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        fixture.addFunction("main",
            NomadString{declaration} + " Calculator\nbase = 10\n"
            "fun add left:int right:int\nreturn left + right\nend\n"
            "fun add amount:int\nreturn this.base + amount\nend\n"
            "prop constant\nreturn 7\nend\nend\n"
            "owner = new Calculator\nassert (Calculator.add 3 4) == 7\n"
            "assert (owner.add 3 4) == 7\nassert (owner.add 2) == 12\n"
            "Calculator = new Calculator\nreturn Calculator.add 1\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 11);
        auto& runtime = fixture.getRuntime();
        const auto* owner = runtime.getTypeByName("Calculator");
        const auto staticId = runtime.resolveMethod(owner, "add", {runtime.getIntegerType(), runtime.getIntegerType()}).id;
        const auto instanceId = runtime.resolveMethod(owner, "add", {runtime.getIntegerType()}).id;
        const auto* staticMethod = runtime.getMethod(staticId);
        BOOST_REQUIRE(staticMethod != nullptr);
        BOOST_TEST(staticMethod->getClassType() == owner);
        BOOST_TEST(staticMethod->getReceiverType() == nullptr);
        BOOST_TEST(!staticMethod->getCallStorageLayout().receiverOffset.has_value());
        BOOST_TEST(runtime.getMethod(instanceId)->getReceiverType() == owner);
        BOOST_TEST(runtime.getScriptFunctionId("Calculator.add").isInvalid());
        const auto* property = owner->asCompositeType()->getProperty("constant");
        BOOST_TEST(runtime.getMethod(property->getGetterMethodId())->getReceiverType() == owner);
        BOOST_TEST(owner->asCompositeType()->getConstructors().front()->getReceiverType() == owner);
        const Interpreter interpreter(fixture.getVirtualMachine());
        const std::array arguments{
            InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{3}}),
            InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{4}})
        };
        BOOST_TEST(interpreter.runFunction(staticId, arguments).getValue().getIntegerValue() == 7);
        BOOST_CHECK_THROW((void)interpreter.runFunction(staticId, {arguments.data(), 1}), std::invalid_argument);
        BOOST_CHECK_THROW((void)interpreter.runFunction(instanceId, {arguments.data(), 1}), std::invalid_argument);
    }
}

BOOST_AUTO_TEST_CASE(auto_static_inference_counts_receiver_captures_and_preserves_dynamic_formatting) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    for (const auto* declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "evaluateStaticCapture",
            [&runtime](VirtualMachine* machine) {
                const auto callback = ClosureRef(machine->getParameter(0).asObject<Closure>());
                machine->setIntegerResult(Interpreter(*machine).runFunction(*callback, {}).getValue().getIntegerValue());
            },
            {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType()), "")},
            runtime.getIntegerType(), ""
        ).isValid());
        fixture.addFunction("main",
            NomadString{declaration} + " Counter\nprivate stored = 7\n"
            "private fun read other:Counter\nreturn other.stored\nend\n"
            "fun captured other:Counter\nreturn evaluateStaticCapture fun\nreturn Counter.read other\nend\nend\n"
            "fun boundCapture\nreturn evaluateStaticCapture fun\nreturn this.stored\nend\nend\n"
            "fun literal value:int\nreturn $\"literal this {value}\"\nend\n"
            "fun boundLiteral\nreturn $\"{this.stored}\"\nend\n"
            "fun dynamic pattern:string\nreturn $(pattern)\nend\nend\n"
            "owner = new Counter\nassert (Counter.captured owner) == 7\n"
            "assert (owner.boundCapture) == 7\nassert (Counter.literal 2) == \"literal this 2\"\n"
            "assert (owner.boundLiteral) == \"7\"\nreturn owner.dynamic \"{this.stored}\"\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.text == "7");
        const auto* owner = runtime.getTypeByName("Counter")->asCompositeType();
        for (const auto* name : {"read", "captured", "literal"}) {
            BOOST_TEST(owner->getMethod(name)->getReceiverType() == nullptr);
        }

        for (const auto* name : {"boundCapture", "boundLiteral", "dynamic"}) {
            BOOST_TEST(owner->getMethod(name)->getReceiverType() == owner);
        }
    }
}

BOOST_AUTO_TEST_CASE(auto_static_instance_calls_evaluate_once_and_retain_receivers_through_arguments_and_execution) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto liveObjectsBefore = Runtime::getObjectCount();
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeStaticReceiverLifetime",
        [&liveObjectsBefore](VirtualMachine* machine) {
            BOOST_TEST(machine->getScriptReceiver() == nullptr);
            BOOST_TEST(Runtime::getObjectCount() == liveObjectsBefore + 1);
            machine->setIntegerResult(9);
        },
        {}, runtime.getIntegerType(), ""
    ).isValid());
    fixture.addFunction("main",
        "hub trace\norder = 0\nend\n"
        "class Owner\n"
        "fun answer amount:int\nassert trace.order == 12\nreturn (observeStaticReceiverLifetime) + amount\nend\nend\n"
        "fun createOwner\ntrace.order = trace.order * 10 + 1\nreturn new Owner\nend\n"
        "fun argument\ntrace.order = trace.order * 10 + 2\nreturn 3\nend\n"
        "return createOwner.answer (argument)\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    liveObjectsBefore = Runtime::getObjectCount();
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 12);
    BOOST_TEST(Runtime::getObjectCount() == liveObjectsBefore);
}

BOOST_AUTO_TEST_CASE(auto_static_methods_return_owned_structs_through_compiled_and_interpreter_calls) {
    for (const auto* declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        fixture.addFunction("main",
            "struct Point\nx = 0\ntext = \"\"\n"
            "init number:int label:string\nthis.x = number\nthis.text = label\nend\nend\n"
            "struct Empty\nend\n" +
            NomadString{declaration} + " Factory\n"
            "fun point number:int label:string\nreturn new Point number label\nend\n"
            "fun copy value:Point\nvalue.x = value.x + 1\nreturn value\nend\n"
            "fun empty\nreturn new Empty\nend\nend\n"
            "fun forward\nreturn Factory.point 4 \"owned\"\nend\n"
            "owner = new Factory\nfirst = forward\nsecond = owner.copy first\n"
            "assert first.x == 4\nassert second.x == 5\nassert second.text == \"owned\"\n"
            "empty = Factory.empty\nreturn Factory.copy second\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const Interpreter interpreter(fixture.getVirtualMachine());
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("value = Factory.point 7 \"text\"", context));
        BOOST_REQUIRE(interpreter.execute("copy = Factory.copy value", context));
        BOOST_REQUIRE(interpreter.execute("value.x", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 7);
        BOOST_REQUIRE(interpreter.execute("copy.x", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 8);
        BOOST_REQUIRE(interpreter.execute("empty = Factory.empty", context));
        auto& runtime = fixture.getRuntime();
        const auto* pointType = runtime.getTypeByName("Point");
        const auto copyMethod = runtime.resolveMethod(runtime.getTypeByName("Factory"), "copy", {pointType});
        const InterpreterValue argument(pointType, context.getVariableStorage("value"));
        const auto copied = interpreter.runFunction(copyMethod.id, {&argument, 1});
        BOOST_TEST(argument.getStorage()[0].getIntegerValue() == 7);
        BOOST_TEST(copied.getStorage()[0].getIntegerValue() == 8);
        BOOST_TEST(copied.getStorage()[1].getStringValue() == "text");
        const auto result = interpreter.runFunction(fixture.getRuntime().getScriptFunctionId("main"), {});
        BOOST_TEST(result.getStorage()[0].getIntegerValue() == 6);
        BOOST_TEST(result.getStorage()[1].getStringValue() == "owned");
    }
}

BOOST_AUTO_TEST_CASE(auto_static_frames_retain_private_declaring_authority_without_this) {
    for (const auto* declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "inspectAutoStaticFrame",
            [](VirtualMachine* machine) {
                const auto* callable = machine->getCurrentCallable();
                BOOST_REQUIRE(callable != nullptr);
                BOOST_TEST(callable->getClassType() != nullptr);
                BOOST_TEST(callable->getReceiverType() == nullptr);
                BOOST_TEST(machine->getScriptReceiver() == nullptr);
                const Interpreter interpreter(*machine);
                InterpreterContext frame(interpreter, *callable);
                BOOST_TEST(frame.getReceiver() == nullptr);
                BOOST_REQUIRE(interpreter.execute("other.hidden", frame));
                const auto value = frame.getResult()->getValue().getIntegerValue();
                BOOST_TEST(!interpreter.execute("this.stored", frame));
                BOOST_TEST(!interpreter.execute("this.stored = 4", frame));
                machine->setIntegerResult(value);
            },
            {}, runtime.getIntegerType(), ""
        ).isValid());
        fixture.addFunction("main",
            NomadString{declaration} + " Counter\nprivate stored = 7\n"
            "private fun hidden\nreturn this.stored\nend\n"
            "fun inspect other:Counter\nreturn inspectAutoStaticFrame\nend\n"
            "fun nested\nanswer = Counter.inspect this\nreturn answer + this.stored\nend\nend\n"
            "owner = new Counter\nassert (Counter.inspect owner) == 7\nreturn owner.nested\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 14);
    }
}

BOOST_AUTO_TEST_CASE(type_qualified_calls_require_static_overloads_and_preserve_private_access_checks) {
    for (const auto* statement : {
        "return Counter.read 2\n", "return Counter.secret\n", "Counter.stored = 2\n",
        "return Counter.stored\n", "return Counter.property\n", "Counter.choose = 2\n"
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main",
            NomadString{"class Counter\nstored = 7\n"} +
            "fun read value:int\nreturn this.stored + value\nend\n"
            "private fun secret\nreturn 1\nend\n"
            "private fun choose value:int\nreturn value\nend\n"
            "fun choose value:float\nreturn value\nend\n"
            "prop property\nreturn 1\nend\nend\n" + statement
        );
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(!fixture.getDiagnostics().empty());
    }

    const auto outcome = runSource(
        "class Counter\nstored = 7\n"
        "fun choose value:int\nreturn this.stored + value\nend\n"
        "fun choose value:float\nreturn value\nend\nend\nreturn Counter.choose 2.0\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.floatValue == 2.0);
    const auto diagnostics = compileErrors(
        "class Counter\nstored = 7\n"
        "fun choose value:int\nreturn this.stored + value\nend\n"
        "fun choose value:float\nreturn value\nend\nend\nreturn Counter.choose 2\n"
    );
    BOOST_TEST(diagnostics.find("requires an instance receiver") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(shortcut_getters_and_setters_allow_inline_fun_callbacks) {
    for (const auto* declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "evaluateShortcut",
            [&runtime](VirtualMachine* machine) {
                const auto callback = ClosureRef(machine->getParameter(0).asObject<Closure>());
                machine->setIntegerResult(Interpreter(*machine).runFunction(*callback, {}).getValue().getIntegerValue());
            },
            {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType()), "")},
            runtime.getIntegerType(),
            ""
        ).isValid());
        fixture.addFunction("main",
            NomadString{declaration} + " Measure\nstored = 1\n"
            "prop width evaluateShortcut fun\nreturn this.stored + 1\nend\n"
            "set this.stored = evaluateShortcut fun\nreturn value - 1\nend\n"
            "prop next this.width + 1\nend\n"
            "owner = new Measure\nowner.width = 8\nreturn owner.next\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 9);
    }
}

BOOST_AUTO_TEST_CASE(shortcut_properties_reject_detached_setters_mixed_forms_and_invalid_bodies) {
    for (const auto* body : {
        "prop width 1\nother = 0\nset this.other = value\n",
        "prop width 1\nset\nthis.stored = value\nend\n",
        "prop width\nreturn 1\nset this.stored = value\nend\n",
        "prop width print \"void\"\n",
        "prop width stored + 1\n",
        "prop width 1\nset return value\n",
        "prop width 1\nset this.stored = \"wrong\"\n",
        "prop width 1\nprivate set this.stored = value\n"
            "fun update\nthis.width = 2\nend\n"
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main", NomadString{"class Measure\nstored = 1\n"} + body +
            "end\nowner = new Measure\nowner.width = 3\n");
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(!fixture.getDiagnostics().empty());
    }
}

BOOST_AUTO_TEST_CASE(private_member_access_is_not_granted_by_an_instance_or_a_shared_file) {
    for (const auto& declaration : {"class", "struct"}) {
        const auto definitions = NomadString{declaration} + " Counter\nprivate stored = 1\n"
            "private prop secret\nreturn this.stored\nset\nthis.stored = value\nend\n"
            "prop width\nreturn this.stored\nprivate set\nthis.stored = value\nend\n"
            "private fun hidden\nreturn this.stored\nend\n"
            "private fun choose number:int\nreturn number + 1\nend\n"
            "fun choose number:float\nreturn number + 0.5\nend\n"
            "fun callPrivate\nreturn this.choose 2\nend\nend\n";
        for (const auto* body : {
            "return owner.stored\n", "owner.stored = 7\n",
            "return owner.secret\n", "owner.secret = 7\n",
            "return owner.hidden\n", "owner.width = 7\n", "return owner.choose 1\n",
            "return $\"{owner.stored}\"\n",
            "fun steal value:Counter\nreturn value.stored\nend\nreturn steal owner\n",
            "class Outsider\ntarget = new Counter\nfun steal\nreturn this.target.hidden\nend\nend\n"
                "return (new Outsider).steal\n"
        }) {
            BOOST_TEST_CONTEXT(declaration << ": " << body) {
                LanguageTestFixture fixture;
                fixture.addFunction("main", definitions + "owner = new Counter\n" + body);
                BOOST_TEST(!fixture.compile());
                BOOST_TEST(fixture.hasError("Cannot access private"), fixture.getDiagnostics());
            }
        }

        const auto outcome = runSource(definitions +
            "owner = new Counter\nassert (owner.callPrivate) == 3\nreturn owner.choose 1.0\n");
        BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.floatValue == 1.5);
    }
}

BOOST_AUTO_TEST_CASE(interpreter_privacy_uses_lexical_frames_without_restricting_trusted_host_receivers) {
    for (const auto& declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "inspectPrivateFrame",
            [](VirtualMachine* machine) {
                const auto* callable = machine->getCurrentCallable();
                BOOST_REQUIRE(callable != nullptr);
                const Interpreter interpreter(*machine);
                InterpreterContext frame(interpreter, *callable);
                BOOST_REQUIRE(interpreter.execute("this.stored = 5", frame));
                BOOST_REQUIRE(interpreter.execute("this.width = 8", frame));
                BOOST_REQUIRE(interpreter.execute("this.hidden", frame));
                machine->setIntegerResult(frame.getResult()->getValue().getIntegerValue());
            },
            {},
            runtime.getIntegerType(),
            ""
        ).isValid());
        fixture.addFunction("main",
            NomadString{declaration} + " Counter\nprivate stored = 1\n"
            "prop width\nreturn this.stored + 1\nprivate set\nthis.stored = value - 1\nend\n"
            "private fun hidden\nreturn this.stored\nend\n"
            "fun inspect\nassert this.width == 2\nreturn inspectPrivateFrame\nend\nend\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const Interpreter interpreter(fixture.getVirtualMachine());
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("owner = new Counter", context));
        for (const auto* expression : {
            "owner.stored", "owner.stored = 19", "owner.hidden", "owner.width = 19"
        }) {
            BOOST_TEST_CONTEXT(declaration << ": " << expression) {
                BOOST_TEST(!interpreter.execute(expression, context));
                BOOST_REQUIRE(context.getFirstError().has_value());
                BOOST_TEST(context.getFirstError()->message.find("Cannot access private") != NomadString::npos);
                BOOST_REQUIRE(interpreter.execute("owner.width", context));
                BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 2);
            }
        }

        BOOST_REQUIRE(interpreter.execute("owner.inspect", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 7);
        BOOST_REQUIRE(interpreter.execute("owner.width", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 8);
        const auto* ownerType = runtime.getTypeByName("Counter")->asCompositeType();
        std::unique_ptr<InterpreterReceiver> receiver;
        if (ownerType->isClass()) {
            receiver = interpreter.createObjectReceiver(
                *ownerType->asClassType(), context.getVariableValue("owner")->getObjectValue()
            );
        } else {
            receiver = interpreter.createStructReceiver(
                *ownerType->asStructType(),
                context.getMutableVariableStorageById(context.getCallable()->getVariableId("owner")).data()
            );
        }

        BOOST_TEST(receiver->getMemberValue("stored").getValue().getIntegerValue() == 7);
        const InterpreterValue replacement(runtime.getIntegerType(), RuntimeValue{NomadInteger{19}});
        receiver->setMemberValue("width", replacement);
        BOOST_TEST(receiver->getMemberValue("width").getValue().getIntegerValue() == 19);
    }
}

BOOST_AUTO_TEST_CASE(private_constructors_keep_lexical_access_in_factories_callbacks_and_formats) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    for (const auto* declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "evaluatePrivateConstruction",
            [&runtime](VirtualMachine* machine) {
                const auto callback = ClosureRef(machine->getParameter(0).asObject<Closure>());
                const auto result = Interpreter(*machine).runFunction(*callback, {});
                machine->setIntegerResult(result.getValue().getIntegerValue());
            },
            {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType()), "")},
            runtime.getIntegerType(),
            ""
        ).isValid());
        fixture.addFunction("main",
            NomadString{declaration} + " Counter\nvalue = 1\n"
            "private init number:int\nthis.value = number\nend\n"
            "fun make number:int\nreturn new Counter number\nend\n"
            "fun fromCallback\nreturn evaluatePrivateConstruction fun\n"
            "return (new Counter 7).value\nend\nend\n"
            "fun describe\nreturn $\"value:{(new Counter 9).value}\"\nend\nend\n"
            "assert (Counter.make 3).value == 3\nassert Counter.fromCallback == 7\nreturn Counter.describe"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.text == "value:9");
    }
}

BOOST_AUTO_TEST_CASE(private_constructors_reject_external_calls_without_public_overload_fallback) {
    for (const auto* declaration : {"class", "struct"}) {
        const auto definitions = NomadString{declaration} + " Counter\nvalue = 1\n"
            "private init number:int\nend\ninit number:float\nend\nend\n";
        for (const auto* body : {
            "return new Counter 1\n",
            "fun make\nreturn new Counter 1\nend\nreturn make\n",
            "class Outsider\nfun make\nreturn new Counter 1\nend\nend\nreturn Outsider.make\n"
        }) {
            BOOST_TEST_CONTEXT(declaration << ": " << body) {
                LanguageTestFixture fixture;
                fixture.addFunction("main", definitions + body);
                BOOST_TEST(!fixture.compile());
                BOOST_TEST(fixture.hasError("Cannot access private constructor of 'Counter'"), fixture.getDiagnostics());
            }
        }

        LanguageTestFixture missingDefault;
        missingDefault.addFunction("main", definitions + "return new Counter\n");
        BOOST_TEST(!missingDefault.compile());
        BOOST_TEST(missingDefault.hasError("No overload of 'Counter' accepts 0 argument(s)"), missingDefault.getDiagnostics());
        const auto outcome = runSource(definitions + "return (new Counter 1.0).value\n");
        BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 1);
    }
}

BOOST_AUTO_TEST_CASE(interpreter_constructor_privacy_keeps_lexical_frames_and_trusted_host_invocation) {
    for (const auto* declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "inspectPrivateConstructionFrame",
            [](VirtualMachine* machine) {
                const auto* callable = machine->getCurrentCallable();
                BOOST_REQUIRE(callable != nullptr);
                const Interpreter interpreter(*machine);
                InterpreterContext frame(interpreter, *callable);
                BOOST_REQUIRE(interpreter.execute("(new Counter 5).value", frame));
                machine->setIntegerResult(frame.getResult()->getValue().getIntegerValue());
            },
            {},
            runtime.getIntegerType(),
            ""
        ).isValid());
        fixture.addFunction("main",
            NomadString{declaration} + " Counter\nvalue = 0\n"
            "private init number:int\nthis.value = number\nend\n"
            "fun inspect\nreturn inspectPrivateConstructionFrame\nend\nend\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const Interpreter interpreter(fixture.getVirtualMachine());
        InterpreterContext context(interpreter);
        BOOST_TEST(!interpreter.execute("new Counter 3", context));
        BOOST_REQUIRE(context.getFirstError().has_value());
        BOOST_TEST(context.getFirstError()->message.find("Cannot access private constructor") != NomadString::npos);
        BOOST_REQUIRE(interpreter.execute("Counter.inspect", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 5);

        const auto* type = runtime.getTypeByName("Counter");
        const auto constructor = runtime.resolveConstructor(type, {runtime.getIntegerType()});
        BOOST_REQUIRE(constructor.isResolved());
        const std::array arguments{
            InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{11}})
        };
        const auto created = interpreter.construct(constructor.id, arguments);
        context.setVariable("created", created.getType(), created.getStorage());
        BOOST_REQUIRE(interpreter.execute("created.value", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 11);
    }
}

BOOST_AUTO_TEST_CASE(present_fields_reject_external_replacement_without_granting_shared_file_access) {
    for (const auto* declaration : {"class", "open class", "struct"}) {
        const auto definitions = NomadString{declaration} + " Counter\npresent number = 1\nend\n";
        for (const auto* body : {
            "owner = new Counter\nowner.number = 7\n",
            "fun replace target:Counter\ntarget.number = 7\nend\n",
            "class Outsider\nfun replace target:Counter\ntarget.number = 7\nend\nend\n"
        }) {
            BOOST_TEST_CONTEXT(declaration << ": " << body) {
                LanguageTestFixture fixture;
                fixture.addFunction("main", definitions + body);
                BOOST_TEST(!fixture.compile());
                BOOST_TEST(fixture.hasError("Cannot assign to present field"), fixture.getDiagnostics());
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(present_fields_preserve_interpreter_assignment_privacy_and_shallow_struct_mutation) {
    for (const auto* declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "inspectPresentFrame",
            [](VirtualMachine* machine) {
                const auto* callable = machine->getCurrentCallable();
                BOOST_REQUIRE(callable != nullptr);
                const Interpreter interpreter(*machine);
                InterpreterContext frame(interpreter, *callable);
                BOOST_REQUIRE(interpreter.execute("this.number = 7", frame));
                BOOST_REQUIRE(interpreter.execute("this.number", frame));
                machine->setIntegerResult(frame.getResult()->getValue().getIntegerValue());
            },
            {},
            runtime.getIntegerType(),
            ""
        ).isValid());
        fixture.addFunction("main",
            "struct Point\nnumber = 0\nfun bump\nthis.number = this.number + 1\nend\nend\n" +
            NomadString{declaration} + " Counter\npresent number = 1\npresent point = new Point\n"
            "fun inspect\nassert this.number == 1\nreturn inspectPresentFrame\nend\nend\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const Interpreter interpreter(fixture.getVirtualMachine());
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("owner = new Counter", context));
        BOOST_TEST(!interpreter.execute("owner.number = 19", context));
        BOOST_REQUIRE(context.getFirstError().has_value());
        BOOST_TEST(context.getFirstError()->message.find("Cannot assign to present field") != NomadString::npos);
        BOOST_REQUIRE(interpreter.execute("owner.number", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 1);
        BOOST_REQUIRE(interpreter.execute("owner.inspect", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 7);
        BOOST_REQUIRE(interpreter.execute("owner.number", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 7);
        BOOST_TEST(!interpreter.execute("owner.point = new Point", context));
        BOOST_REQUIRE(interpreter.execute("owner.point.bump", context));
        BOOST_REQUIRE(interpreter.execute("owner.point.number = 9", context));
        BOOST_REQUIRE(interpreter.execute("owner.point.number", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 9);
    }
}

BOOST_AUTO_TEST_CASE(present_modifiers_only_declare_stored_fields) {
    for (const auto* source : {
        "present = 1\n",
        "fun present\nreturn 1\nend\n",
        "present number = 1\n",
        "hub shared\npresent number = 1\nend\n",
        "class Owner\npresent\nend\n",
        "class Owner\npresent fun change\nend\nend\n",
        "class Owner\npresent init\nend\nend\n",
        "class Owner\npresent prop number 1\nend\n",
        "class Owner\npresent foreign prop number:int\nend\n",
        "class Owner\nprivate present number = 1\nend\n",
        "struct Owner\npresent present number = 1\nend\n"
    }) {
        const auto errors = compileErrors(source);
        BOOST_TEST(!errors.empty());
        BOOST_TEST(errors.find("Internal error") == NomadString::npos);
    }
}

BOOST_AUTO_TEST_CASE(private_modifiers_reject_unsupported_declarations_and_malformed_setters) {
    for (const auto* body : {
        "private\n", "private fun init\nend\n",
        "private private stored = 1\n",
        "prop width\nreturn 1\nprivate set extra\nend\n",
        "prop width\nreturn 1\nprivate set\nprivate set\nend\n"
    }) {
        const auto errors = compileErrors(NomadString{"class Owner\n"} + body + "end\n");
        BOOST_TEST(!errors.empty());
        BOOST_TEST(errors.find("Internal error") == NomadString::npos);
    }

    BOOST_TEST(!compileErrors("private hub shared\nend\n").empty());
    BOOST_TEST(!compileErrors("private enum Choice\nfirst\nend\n").empty());
    BOOST_TEST(!compileErrors("hub shared\nprivate event changed\nend\n").empty());
}

BOOST_AUTO_TEST_CASE(public_signatures_and_inferred_members_cannot_expose_private_types) {
    for (const auto* declaration : {"class", "struct"}) {
        for (const auto* body : {
            "fun leak value:Secret\nreturn 0\nend\n",
            "fun leak\nreturn new Secret\nend\n",
            "class Owner\nvalue = new Secret\nend\n",
            "class Owner\nprivate value = new Secret\nprop item\nreturn this.value\nend\nend\n",
            "class Owner\ninit value:Secret\nend\nend\n",
            "class Owner\nfun accept value:Secret\nreturn 0\nend\nend\n",
            "open hub shared\nvalue = new Secret\nend\n",
            "delegate changed value:Secret\n"
        }) {
            BOOST_TEST_CONTEXT(declaration << ": " << body) {
                LanguageTestFixture fixture;
                fixture.addFunction("main", NomadString{"private "} + declaration + " Secret\nend\n" + body + "return 0\n");
                BOOST_TEST(!fixture.compile());
                BOOST_TEST(fixture.hasError("exposes private type 'Secret'"), fixture.getDiagnostics());
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(public_apis_cannot_expose_private_types_nested_in_parameterized_types) {
    for (const auto* body : {
        "fun leak values:Array1<Secret>\nreturn 0\nend\n",
        "fun leak values:Array1<Array1<Secret>>\nreturn 0\nend\n",
        "fun leak\nreturn new Secret[1]\nend\n",
        "class Owner\nvalues = new Secret[1]\nend\n"
    }) {
        BOOST_TEST_CONTEXT(body) {
            LanguageTestFixture fixture;
            fixture.addFunction("main", NomadString{"private class Secret\nend\n"} + body + "return 0\n");
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.hasError("exposes private type 'Secret'"), fixture.getDiagnostics());
        }
    }
}

BOOST_AUTO_TEST_CASE(full_properties_use_accessors_and_do_not_allocate_variable_storage) {
    for (const auto& declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        fixture.addFunction("main",
            NomadString{declaration} + " Counter\nbacking = 2.0\nreads = 0\n"
            "prop width\nthis.reads = this.reads + 1\nreturn this.backing + 1.0\n"
            "set\nvalue = value - 1.0\nthis.backing = value\nreturn\nend\n"
            "prop doubled\nreturn this.width * 2.0\nend\nend\n"
            "owner = new Counter\nowner.width = 8.0\n"
            "assert owner.backing == 7.0\nassert owner.width == 8.0\nassert owner.doubled == 16.0\n"
            "return owner.reads"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 2);
        auto& runtime = fixture.getRuntime();
        const auto* owner = runtime.getTypeByName("Counter")->asCompositeType();
        BOOST_TEST(owner->getVariables().size() == 2u);
        BOOST_TEST(owner->getProperties().size() == 2u);
        BOOST_TEST(owner->getFieldStorageSize() == 2);
        BOOST_TEST(owner->getProperty("backing") == nullptr);
        BOOST_TEST(owner->getVariable("width") == nullptr);
        const auto* width = owner->getProperty("width");
        BOOST_REQUIRE(width != nullptr);
        BOOST_TEST((runtime.getMemberType(width->getId()) == MemberType::Property));
        BOOST_TEST((runtime.getMemberType(owner->getVariable("backing")->getId()) == MemberType::Variable));
        BOOST_TEST(runtime.getMethod(width->getGetterMethodId())->getShortName() == "$width$get");
        const auto* setter = runtime.getMethod(width->getSetterMethodId());
        BOOST_TEST(setter->getShortName() == "$width$set");
        BOOST_TEST(setter->getParameters()[0].type == runtime.getFloatType());
        BOOST_TEST(setter->getReturnType() == runtime.getVoidType());
        BOOST_TEST(!owner->getProperty("doubled")->hasSetterMethod());
    }
}

BOOST_AUTO_TEST_CASE(property_getters_and_setters_enforce_return_and_member_contracts) {
    const std::array invalidBodies{
        "prop width\nend\n",
        "prop width\nreturn\nend\n",
        "prop width\nif true\nreturn 1\nend\nend\n",
        "prop width\nif true\nreturn 1\nelse\nreturn 1.0\nend\nend\n",
        "prop width\nreturn 1\nset\nreturn value\nend\n",
        "width = 1\nprop width\nreturn 1\nend\n",
        "prop width\nreturn 1\nend\nfun width\nreturn 2\nend\n",
        "fun width number:int\nreturn number\nend\nprop width\nreturn 1\nend\n",
        "prop width\nreturn 1\nend\nprop width\nreturn 2\nend\n",
        "prop width\nreturn backing\nend\n",
        "prop width\nreturn 1\nset\nvalue = \"wrong\"\nend\n",
        "prop width\nreturn 1\nset\nset\nend\n"
    };
    for (const auto& declaration : {"class", "struct"}) {
        for (const auto* body : invalidBodies) {
            const auto outcome = runSource(NomadString{declaration} + " Measure\nbacking = 1\n" + body + "end\n");
            BOOST_TEST_CONTEXT(declaration << ": " << body) {
                BOOST_TEST(!outcome.compiled);
                BOOST_TEST(!outcome.diagnostics.empty());
            }
        }
        for (const auto* assignment : {"measure.width = 1\n", "measure.readOnly = 2.0\n"}) {
            const auto outcome = runSource(
                NomadString{declaration} + " Measure\nbacking = 1.0\n"
                "prop width\nreturn this.backing\nset\nthis.backing = value\nend\n"
                "prop readOnly\nreturn this.backing + 1.0\nend\nend\n"
                "measure = new Measure\n" + assignment
            );
            BOOST_TEST(!outcome.compiled);
            BOOST_TEST(!outcome.diagnostics.empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(property_returned_structs_are_snapshots_with_explicit_whole_value_writeback) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    for (const auto& declaration : {"class", "struct"}) {
        const auto outcome = runSource(
            "struct Point\nx = 1\ntext = \"owned\"\n"
            "fun move\nthis.x = this.x + 1\nend\nend\n" +
            NomadString{declaration} + " Owner\nbacking = new Point\nwrites = 0\n"
            "prop position\nreturn this.backing\n"
            "set\nthis.writes = this.writes + 1\nthis.backing = value\nend\n"
            "prop view\nreturn this.backing\nend\nend\n"
            "owner = new Owner\ncopy = owner.position\ncopy.x = 5\n"
            "owner.position.x = 8\nowner.position.move\nowner.view.x = 9\n"
            "assert owner.backing.x == 1\nassert owner.writes == 0\n"
            "owner.position = copy\ncopy.text = \"changed\"\n"
            "assert owner.backing.x == 5\nassert owner.backing.text == \"owned\"\n"
            "assert owner.writes == 1\nreturn owner.position.x"
        );
        BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 5);
    }
}

BOOST_AUTO_TEST_CASE(interpreter_properties_borrow_stored_receivers_and_copy_returned_values) {
    for (const auto& declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        fixture.addFunction("main",
            "struct Point\nx = 2\n"
            "prop next\nthis.x = this.x + 1\nreturn this.x\nset\nthis.x = value - 1\nend\nend\n" +
            NomadString{declaration} + " Owner\nbacking = new Point\nwrites = 0\n"
            "prop position\nreturn this.backing\n"
            "set\nthis.writes = this.writes + 1\nthis.backing = value\nend\n"
            "prop width\nreturn this.backing.x\nset\nthis.backing.x = value\nend\nend\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        auto& runtime = fixture.getRuntime();
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("owner = new Owner", context));
        BOOST_REQUIRE(interpreter.execute("owner.width = 7", context));
        BOOST_REQUIRE(interpreter.execute("owner.backing.next", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 8);
        BOOST_REQUIRE(interpreter.execute("owner.position.next", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 9);
        BOOST_REQUIRE(interpreter.execute("owner.width", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 8);
        BOOST_REQUIRE(interpreter.execute("owner.position.x = 50", context));
        BOOST_REQUIRE(interpreter.execute("owner.width", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 8);
        BOOST_REQUIRE(interpreter.execute("replacement = owner.position", context));
        BOOST_REQUIRE(interpreter.execute("replacement.x = 12", context));
        BOOST_REQUIRE(interpreter.execute("owner.position = replacement", context));
        BOOST_REQUIRE(interpreter.execute("owner.width", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 12);
        BOOST_REQUIRE(interpreter.execute("owner.writes", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 1);
        const auto* ownerType = runtime.getTypeByName("Owner")->asCompositeType();
        if (ownerType->isClass()) {
            const auto* receiver = context.getVariableValue("owner");
            BOOST_REQUIRE(receiver != nullptr);
            auto bound = interpreter.createObjectReceiver(*ownerType->asClassType(), receiver->getObjectValue());
            BOOST_TEST(bound->getMemberValue("backing.next").getValue().getIntegerValue() == 13);
            BOOST_TEST(bound->getMemberValue("width").getValue().getIntegerValue() == 13);
            BOOST_TEST(bound->getMemberValue("position.next").getValue().getIntegerValue() == 14);
            BOOST_TEST(bound->getMemberValue("width").getValue().getIntegerValue() == 13);
        } else {
            auto bound = interpreter.createStructReceiver(*ownerType->asStructType(),
                context.getMutableVariableStorageById(context.getCallable()->getVariableId("owner")).data());
            BOOST_TEST(bound->getMemberValue("backing.next").getValue().getIntegerValue() == 13);
            BOOST_TEST(bound->getMemberValue("width").getValue().getIntegerValue() == 13);
            BOOST_TEST(bound->getMemberValue("position.next").getValue().getIntegerValue() == 14);
            BOOST_TEST(bound->getMemberValue("width").getValue().getIntegerValue() == 13);
        }
    }
}

BOOST_AUTO_TEST_CASE(property_accessors_preserve_receiver_and_value_captures_in_callbacks_and_formats) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto* machine = &fixture.getVirtualMachine();
    ClosureRef saved;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "evaluate",
        [&](VirtualMachine* active) {
            const auto closure = ClosureRef(active->getParameter(0).asObject<Closure>());
            const auto result = Interpreter(*active).runFunction(*closure, {});
            active->setIntegerResult(result.getValue().getIntegerValue());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType()), "")},
        runtime.getIntegerType(), ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "save",
        [&](VirtualMachine* active) {
            saved = ClosureRef(active->getParameter(0).asObject<Closure>());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getStringType()), "")},
        runtime.getVoidType(), ""
    ).isValid());
    fixture.addFunction("main",
        "class Owner\nprivate backing = 1\n"
        "prop width\nreturn evaluate then\nreturn this.backing + 1\n"
        "private set\nthis.backing = value - 1\n"
        "save fun\nreturn $\"stored {this.backing} value {value} width {this.width}\"\nend\n"
        "end\nfun changeWidth amount:int\nthis.width = amount\nend\nend\n"
        "owner = new Owner\nowner.changeWidth 8\nreturn owner.width"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto before = Runtime::getObjectCount();
    RuntimeValue result;
    machine->executeFunction(runtime.getScriptFunctionId("main"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 8);
    BOOST_REQUIRE(saved.get() != nullptr);
    RuntimeValue callbackResult;
    machine->executeFunction(saved.get(), {}, callbackResult);
    BOOST_TEST(callbackResult.getStringValue() == "stored 7 value 8 width 8");
    callbackResult.freeObjectValue();
    saved.reset();
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(overloads_resolve_by_owner_arity_and_argument_type) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    const auto outcome = runSource(
        "class Calculator\nbase = 10\n"
        "fun value\nreturn this.base\nend\n"
        "fun value number:int\nreturn this.base + number\nend\n"
        "fun value number:float\nreturn number + 0.5\nend\n"
        "fun value left:int right:int\nreturn this.base + left + right\nend\nend\n"
        "class Other\nfun value text:string\nreturn text.toUpper\nend\nend\n"
        "owner = new Calculator\nother = new Other\n"
        "assert (owner.value) == 10\nassert (owner.value 1.0) == 1.5\n"
        "assert (other.value \"text\") == \"TEXT\"\n"
        "assert ((new Calculator).value 5) == 15\n"
        "return (owner.value 2) + (owner.value 3 4)"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 29);
}

BOOST_AUTO_TEST_CASE(methods_restore_receivers_after_nested_calls_and_argument_evaluation) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    const auto outcome = runSource(
        "class Child\nvalue = 2\n"
        "fun accept number:int\nthis.value = number\nreturn this\nend\n"
        "fun read\nreturn this.value\nend\nend\n"
        "class Owner\nvalue = 7\nchild = new Child\n"
        "fun read\nreturn this.value\nend\n"
        "fun nested\nsaved = this.value\nother = this.child.accept (this.read)\n"
        "assert this.value == saved\nreturn this.value + other.read\nend\nend\n"
        "owner = new Owner\nreturn owner.nested"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 14);
}

BOOST_AUTO_TEST_CASE(compiled_interpreter_and_host_methods_preserve_parameter_copies) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Counter\nvalue = 0\n"
        "fun add amount:int\namount = amount + 1\nthis.value = this.value + amount\nreturn this.value\nend\n"
        "fun clear\nthis.value = 0\nreturn\nend\nend\n"
        "counter = new Counter\nnumber = 4\nanswer = counter.add number\nassert number == 4\nreturn answer"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 5);
    const auto* type = runtime.getTypeByName("Counter")->asClassType();
    const auto resolution = runtime.resolveMethod(type, "add", {runtime.getIntegerType()});
    BOOST_REQUIRE(resolution.isResolved());
    const auto before = Runtime::getObjectCount();
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        const auto receiver = interpreter.construct(type->getConstructors()[0]->getId(), {});
        const InterpreterValue argument(runtime.getIntegerType(), RuntimeValue{NomadInteger{4}});
        const auto result = interpreter.runObjectMethod(receiver, resolution.id, {&argument, 1});
        BOOST_TEST(argument.getValue().getIntegerValue() == 4);
        BOOST_TEST(result.getValue().getIntegerValue() == 5);
        BOOST_TEST(receiver.getValue().getObjectValue()->getReferenceCount() == 1u);
        BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
        BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, resolution.id, {})),
            std::invalid_argument);
        BOOST_CHECK_THROW(static_cast<void>(interpreter.runObjectMethod(receiver, CallableId::INVALID, {})),
            std::invalid_argument);
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("counter = new Counter", context));
        BOOST_REQUIRE(interpreter.execute("counter.add 4", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 5);
        BOOST_REQUIRE(interpreter.execute("counter.clear", context));
        BOOST_REQUIRE(interpreter.execute("counter.add 4", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 5);
    }
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(returning_a_temporary_receiver_retains_it_and_releases_final_arguments) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Box\nlabel = \"initial\"\n"
        "fun echo text:string\ntext = text.toUpper\nthis.label = text\nreturn this\nend\nend\n"
        "return (new Box).echo \"value\""
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    auto* virtualMachine = &fixture.getVirtualMachine();
    const auto before = Runtime::getObjectCount();
    for (auto attempt = 0; attempt < 2; ++attempt) {
        RuntimeValue result;
        virtualMachine->executeFunction(runtime.getScriptFunctionId("main"), {}, result);
        auto* object = result.asObject<ScriptObject>();
        BOOST_REQUIRE(object != nullptr);
        BOOST_TEST(object->getReferenceCount() == 1u);
        const auto* type = object->getClassType();
        const auto slot = type->getFieldIndex(type->getVariable("label")->getId());
        BOOST_TEST(object->getField(slot).getStringObject()->getString() == "VALUE");
        result.freeObjectValue();
        BOOST_TEST(Runtime::getObjectCount() == before);
    }
    {
        const auto* type = runtime.getTypeByName("Box")->asClassType();
        const auto method = runtime.resolveMethod(type, "echo", {runtime.getStringType()});
        BOOST_REQUIRE(method.isResolved());
        auto machine = runtime.createVirtualMachine();
        Interpreter interpreter(*machine);
        {
            const auto receiver = interpreter.construct(type->getConstructors()[0]->getId(), {});
            RuntimeValue source{NomadString{"borrowed"}};
            const InterpreterValue text(runtime.getStringType(), source);
            source.freeObjectValue();
            const auto result = interpreter.runObjectMethod(receiver, method.id, {&text, 1});
            BOOST_TEST(result.getValue().getObjectValue() == receiver.getValue().getObjectValue());
            BOOST_TEST(receiver.getValue().getObjectValue()->getReferenceCount() == 2u);
            BOOST_TEST(text.getValue().getStringValue() == "borrowed");
            BOOST_TEST(text.getValue().getObjectValue()->getReferenceCount() == 1u);
        }
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("box = new Box", context));
        BOOST_REQUIRE(interpreter.execute("text = \"borrowed\"", context));
        BOOST_REQUIRE(interpreter.execute("box.echo text", context));
        BOOST_REQUIRE(interpreter.execute("text", context));
        BOOST_TEST(context.getResult()->getValue().getStringObject()->getString() == "borrowed");
        BOOST_REQUIRE(interpreter.execute("box.label", context));
        BOOST_TEST(context.getResult()->getValue().getStringObject()->getString() == "BORROWED");
    }
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(native_method_reentry_restores_receiver_and_parameter_bindings) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    CallableId scriptMethodId;
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Parse) return;
        const auto* type = runtime.getTypeByName("Counter");
        BOOST_REQUIRE(runtime.registerNativeClassMethod(type->getId(), {
            .name = "invokeHost",
            .parameters = {{runtime.getIntegerType()->getId(), "amount", ""}},
            .returnTypeId = runtime.getIntegerType()->getId(),
            .function = [&](VirtualMachine* machine) {
                RuntimeValue borrowedReceiver;
                borrowedReceiver.setObjectValue(machine->getThis());
                const InterpreterValue receiver(
                    machine->getRuntime()->getMethod(scriptMethodId)->getClassType(), borrowedReceiver);
                const InterpreterValue argument(machine->getRuntime()->getIntegerType(), machine->getParameter(0));
                const auto result = Interpreter{*machine}.runObjectMethod(receiver, scriptMethodId, {&argument, 1});
                BOOST_TEST(machine->getThis() == receiver.getValue().getObjectValue());
                BOOST_TEST(machine->getIntegerParameter(0) == 4);
                machine->setIntegerResult(result.getValue().getIntegerValue() + machine->getIntegerParameter(0));
            }
        }).isValid());
    });
    fixture.addFunction("main",
        "class Counter\nvalue = 0\n"
        "fun add amount:int\namount = amount + 1\nthis.value = this.value + amount\nreturn this.value\nend\nend\n"
        "counter = new Counter\nreturn counter.invokeHost 4"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto resolution = runtime.resolveMethod(runtime.getTypeByName("Counter"), "add", {runtime.getIntegerType()});
    BOOST_REQUIRE(resolution.isResolved());
    scriptMethodId = resolution.id;
    const auto before = Runtime::getObjectCount();
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 9);
    {
        auto machine = runtime.createVirtualMachine();
        Interpreter interpreter(*machine);
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("counter = new Counter", context));
        BOOST_REQUIRE(interpreter.execute("counter.invokeHost 4", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 9);
    }
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(method_callbacks_and_format_expressions_capture_the_method_receiver) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto* virtualMachine = &fixture.getVirtualMachine();
    ClosureRef closure;
    const auto* callbackType = runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "save", [&](VirtualMachine* machine) {
            closure = ClosureRef(machine->getParameter(0).asObject<Closure>());
        }, {defParameter("callback", callbackType, "")}, runtime.getVoidType(), ""
    ).isValid());
    fixture.addFunction("main",
        "class Owner\nvalue = 8\nfun read\nreturn this.value\nend\n"
        "fun remember number:int\nnumber = number + 1\noffset = 3\n"
        "save fun\nreturn (this.read) + number + offset\nend\n"
        "return $\"value {this.read} number {number}\"\nend\nend\n"
        "owner = new Owner\nreturn owner.remember 4"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto before = Runtime::getObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(runtime.getScriptFunctionId("main"), {}, result);
    BOOST_TEST(result.getStringObject()->getString() == "value 8 number 5");
    result.freeObjectValue();
    BOOST_REQUIRE(closure.get() != nullptr);
    virtualMachine->executeFunction(closure.get(), {}, result);
    BOOST_TEST(result.getIntegerValue() == 16);
    closure.reset();
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(dynamic_formatting_reads_constructor_method_and_captured_receiver_frames) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto* virtualMachine = &fixture.getVirtualMachine();
    ClosureRef closure;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "save", [&](VirtualMachine* machine) {
            closure = ClosureRef(machine->getParameter(0).asObject<Closure>());
        }, {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getStringType()), "")},
        runtime.getVoidType(), ""
    ).isValid());
    fixture.addFunction("main",
        "class Counter\nprivate value = 0\n"
        "init amount:int\nlocal = amount + 1\nthis.value = local\n"
        "this.text = $(\"ctor {amount} {local} {this.value}\")\nend\n"
        "fun read amount:int\nlocal = this.value + amount\n"
        "save fun\nretained = this.value + amount\n"
        "return $(\"captured {this.value} {amount} {retained}\")\nend\n"
        "return $(\"method {amount} {local} {this.value}\")\nend\nend\n"
        "counter = new Counter 4\nassert counter.text == \"ctor 4 5 5\"\nreturn counter.read 3"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto before = Runtime::getObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(runtime.getScriptFunctionId("main"), {}, result);
    BOOST_TEST(result.getStringObject()->getString() == "method 3 8 5");
    result.freeObjectValue();
    BOOST_REQUIRE(closure.get() != nullptr);
    virtualMachine->executeFunction(closure.get(), {}, result);
    BOOST_TEST(result.getStringObject()->getString() == "captured 5 3 8");
    result.freeObjectValue();
    closure.reset();
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(frame_interpretation_reads_and_writes_constructor_and_method_bindings) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    auto constructorsSeen = 0;
    auto methodsSeen = 0;
    runtime.registerDynamicVariable("test.frame", [](VirtualMachine*, const RuntimeValue&) {},
        [&](VirtualMachine* machine, RuntimeValue& value) {
            const auto* callable = machine->getCurrentCallable();
            BOOST_REQUIRE(callable != nullptr);
            BOOST_TEST(runtime.getScriptFunction(callable->getId()) == nullptr);
            if (runtime.getConstructor(callable->getId()) != nullptr) {
                ++constructorsSeen;
            } else {
                BOOST_REQUIRE(runtime.getMethod(callable->getId()) != nullptr);
                ++methodsSeen;
            }
            const Interpreter contextEvaluator(*machine);
            InterpreterContext context(contextEvaluator, *callable);
            BOOST_TEST(context.getCallable()->getClassType() == callable->getClassType());
            BOOST_TEST(context.getCallable() != callable);
            BOOST_TEST(context.getFunction() == nullptr);
            const auto variablesBefore = callable->getVariableCount();
            const auto parametersBefore = callable->getParameterCount();
            BOOST_REQUIRE(context.getInterpreter().execute("this.value + amount + local", context));
            const auto total = context.getResult()->getValue().getIntegerValue();
            BOOST_REQUIRE(context.getInterpreter().execute("local = local + 1", context));
            BOOST_REQUIRE(context.getInterpreter().execute("amount = amount + 2", context));
            const auto assigned = context.getInterpreter().execute("this.value = this.value + 3", context);
            BOOST_REQUIRE_MESSAGE(assigned, (context.getFirstError().has_value() ? context.getFirstError()->message : "Field assignment failed"));
            BOOST_TEST(callable->getVariableCount() == variablesBefore);
            BOOST_TEST(callable->getParameterCount() == parametersBefore);
            BOOST_TEST(machine->getCurrentCallable() == callable);
            value.setStringValue(std::to_string(total));
        }, runtime.getStringType(), ""
    );
    fixture.addFunction("main",
        "class Counter\nvalue = 0\n"
        "init amount:int\nlocal = amount + 1\nthis.value = local\nthis.report = test.frame\n"
        "assert local == 6\nassert amount == 6\nend\n"
        "fun read amount:int\nlocal = this.value + amount\ntext = test.frame\n"
        "assert local == 12\nassert amount == 5\nreturn text\nend\nend\n"
        "counter = new Counter 4\nassert counter.report == \"14\"\n"
        "text = counter.read 3\nassert counter.value == 11\nreturn text"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE(!outcome.fault.has_value());
    BOOST_TEST(outcome.text == "22");
    BOOST_TEST(constructorsSeen == 1);
    BOOST_TEST(methodsSeen == 1);
}

BOOST_AUTO_TEST_CASE(invalid_method_calls_report_source_diagnostics) {
    for (const auto* body : {
        "return owner.read true", "return owner.read", "return owner.missing",
        "owner.read = 3", "return owner.clear", "return owner.read 1 2"
    }) {
        BOOST_TEST_CONTEXT(body) {
            const auto errors = compileErrors(
                NomadString("class Owner\nfun read value:int\nreturn value\nend\nfun clear\nreturn\nend\nend\n"
                    "owner = new Owner\n") + body
            );
            BOOST_TEST(!errors.empty());
            BOOST_TEST(errors.find("Internal error") == NomadString::npos);
        }
    }
}

BOOST_AUTO_TEST_CASE(interpreter_host_script_methods_return_owned_values_and_preserve_argument_copies) {
    NomadStringObject::createEmpty()->releaseRef();

    LanguageTestFixture fixture;
    fixture.addFunction("hostMethodTypes",
        "class HostMethodCounter\nvalue = 0\nlabel = \"initial\"\n"
        "fun add amount:int\namount = amount + 1\nthis.value = this.value + amount\nreturn this.value\nend\n"
        "fun clear\nthis.value = 0\nreturn\nend\n"
        "fun echo text:string\ntext = text.toUpper\nthis.label = text\nreturn this\nend\n"
        "fun readLabel\nreturn this.label\nend\nend\nreturn 0");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* type = runtime.getTypeByName("HostMethodCounter")->asClassType();
    const auto add = runtime.resolveMethod(type, "add", {runtime.getIntegerType()});
    const auto clear = runtime.resolveMethod(type, "clear", {});
    const auto echo = runtime.resolveMethod(type, "echo", {runtime.getStringType()});
    const auto readLabel = runtime.resolveMethod(type, "readLabel", {});
    BOOST_REQUIRE(add.isResolved() && clear.isResolved() && echo.isResolved() && readLabel.isResolved());
    const auto objectsBefore = Runtime::getObjectCount();
    {
        std::optional<InterpreterValue> retainedReceiver;
        std::optional<InterpreterValue> retainedText;
        {
            auto machine = runtime.createVirtualMachine();
            const Interpreter interpreter(*machine);
            const auto receiver = interpreter.construct(type->getConstructors().front()->getId(), {});
            const InterpreterValue amount(runtime.getIntegerType(), RuntimeValue{NomadInteger{4}});
            RuntimeValue savedResult{NomadString{"saved script result"}};
            RuntimeValue savedIntermediate{NomadString{"saved script intermediate"}};
            machine->pushInteger(1234);
            machine->setResult(savedResult);
            machine->setIntermediate(savedIntermediate);
            const auto added = interpreter.runObjectMethod(receiver, add.id, {&amount, 1});
            BOOST_TEST(added.getValue().getIntegerValue() == 5);
            BOOST_TEST(amount.getValue().getIntegerValue() == 4);
            RuntimeValue source{NomadString{"borrowed"}};
            const InterpreterValue text(runtime.getStringType(), source);
            source.freeObjectValue();
            retainedReceiver = interpreter.runObjectMethod(receiver, echo.id, {&text, 1});
            BOOST_TEST(retainedReceiver->getType() == type);
            BOOST_TEST(retainedReceiver->getValue().getObjectValue() == receiver.getValue().getObjectValue());
            BOOST_TEST(text.getValue().getStringValue() == "borrowed");
            retainedText = interpreter.runObjectMethod(receiver, readLabel.id, {});
            BOOST_TEST(retainedText->getValue().getStringValue() == "BORROWED");
            const auto cleared = interpreter.runObjectMethod(receiver, clear.id, {});
            BOOST_TEST(cleared.getType()->isVoid());
            BOOST_TEST(cleared.getStorage().data() == nullptr);
            const auto addedAfterClear = interpreter.runObjectMethod(receiver, add.id, {&amount, 1});
            BOOST_TEST(addedAfterClear.getValue().getIntegerValue() == 5);
            BOOST_TEST(machine->getResult().getObjectValue() == savedResult.getObjectValue());
            BOOST_TEST(machine->getIntermediate().getObjectValue() == savedIntermediate.getObjectValue());
            BOOST_TEST(savedResult.getObjectValue()->getReferenceCount() == 1U);
            BOOST_TEST(savedIntermediate.getObjectValue()->getReferenceCount() == 1U);
            BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
            machine->pop1();
            machine->setResult(RuntimeValue{});
            machine->setIntermediate(RuntimeValue{});
            savedResult.freeObjectValue();
            savedIntermediate.freeObjectValue();
        }
        BOOST_TEST(retainedReceiver->getValue().getObjectValue()->getReferenceCount() == 1U);
        BOOST_TEST(retainedText->getValue().getStringValue() == "BORROWED");
    }
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(interpreter_methods_evaluate_the_receiver_before_right_to_left_arguments) {
    LanguageTestFixture fixture;
    fixture.addFunction("methodOrderTypes",
        "class MethodOrderOwner\nfun combine left:int right:int\nreturn left * 10 + right\nend\nend\nreturn 0");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* type = runtime.getTypeByName("MethodOrderOwner")->asClassType();
    const auto constructorId = type->getConstructors().front()->getId();
    std::vector<NomadInteger> evaluations;
    BOOST_REQUIRE(runtime.registerNativeFunction("pickMethodReceiver", [&](VirtualMachine* active) {
        evaluations.push_back(1);
        active->getResult().setObjectValue(active->createScriptObject(constructorId));
    }, {}, type, "").isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction("leftMethodArgument", [&](VirtualMachine* active) {
        evaluations.push_back(2);
        active->setIntegerResult(2);
    }, {}, runtime.getIntegerType(), "").isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction("rightMethodArgument", [&](VirtualMachine* active) {
        evaluations.push_back(3);
        active->setIntegerResult(3);
    }, {}, runtime.getIntegerType(), "").isValid());
    const auto objectsBefore = Runtime::getObjectCount();
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        InterpreterContext context(interpreter);
        const auto evaluated = interpreter.execute(
            "(pickMethodReceiver).combine (leftMethodArgument) (rightMethodArgument)", context);
        BOOST_REQUIRE_MESSAGE(evaluated, (context.getFirstError().has_value() ? context.getFirstError()->message : ""));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 23);
        const std::array<NomadInteger, 3> expected{1, 3, 2};
        BOOST_CHECK_EQUAL_COLLECTIONS(evaluations.begin(), evaluations.end(), expected.begin(), expected.end());
    }
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(interpreter_and_host_object_methods_copy_struct_arguments_and_return_owned_structs) {
    NomadStringObject::createEmpty()->releaseRef();

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    CallableId emptyMethodId;
    auto frameVisits = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction("inspectObjectAggregateFrame", [&](VirtualMachine* active) {
        ++frameVisits;
        const auto* callable = active->getCurrentCallable();
        auto* object = active->getScriptReceiver();
        const Interpreter interpreter(*active);
        InterpreterContext frame(interpreter, *callable);
        BOOST_TEST(frame.getParameterStorage(0).size() == runtime.getTypeByName("ObjectMethodValue")->getSize());
        BOOST_TEST(frame.getParameterStorage(1).data() == nullptr);
        BOOST_REQUIRE_MESSAGE(interpreter.execute("local.leaf.number = 211", frame),
            (frame.getFirstError().has_value() ? frame.getFirstError()->message : ""));
        RuntimeValue receiverValue;
        receiverValue.setObjectValue(object);
        const InterpreterValue receiver(callable->getClassType(), receiverValue);
        const InterpreterValue empty(runtime.getTypeByName("ObjectMethodEmpty"), std::span<const RuntimeValue>{});
        const auto nested = interpreter.runObjectMethod(receiver, emptyMethodId, {&empty, 1});
        BOOST_TEST(nested.getType() == empty.getType());
        BOOST_TEST(nested.getStorage().data() == nullptr);
        BOOST_TEST(active->getScriptReceiver() == object);
        BOOST_TEST(active->getCurrentCallable() == callable);
        BOOST_TEST(frame.getVariableStorage("local")[0].getIntegerValue() == 211);
    }, {}, runtime.getVoidType(), "").isValid());
    fixture.addFunction("objectAggregateMethodTypes",
        "struct ObjectMethodEmpty\nend\n"
        "class ObjectMethodShared\nnumber = 5\nend\n"
        "struct ObjectMethodLeaf\nnumber = 7\ntext = \"initial\"\nshared = new ObjectMethodShared\nend\n"
        "struct ObjectMethodValue\nleaf = new ObjectMethodLeaf\nlabel = \"outer\"\nend\n"
        "class ObjectMethodOwner\nnumber = 0\nvalue = new ObjectMethodValue\n"
        "fun exchange argument:ObjectMethodValue empty:ObjectMethodEmpty delta:int\n"
        "argument.leaf.number = argument.leaf.number + delta\nargument.leaf.text = \"updated\"\n"
        "this.number = argument.leaf.number\nargument.leaf.shared.number = this.number\n"
        "local = argument\ninspectObjectAggregateFrame\nthis.value = argument\nreturn argument\nend\n"
        "fun empty value:ObjectMethodEmpty\nreturn value\nend\n"
        "fun consume argument:ObjectMethodValue\nthis.value = argument\nreturn\nend\n"
        "fun read argument:ObjectMethodValue\nreturn argument.leaf.number\nend\nend\nreturn 0");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto* owner = runtime.getTypeByName("ObjectMethodOwner")->asClassType();
    const auto* type = runtime.getTypeByName("ObjectMethodValue");
    const auto* emptyType = runtime.getTypeByName("ObjectMethodEmpty");
    const auto exchange = runtime.resolveMethod(owner, "exchange", {type, emptyType, runtime.getIntegerType()});
    const auto emptyMethod = runtime.resolveMethod(owner, "empty", {emptyType});
    const auto consume = runtime.resolveMethod(owner, "consume", {type});
    const auto read = runtime.resolveMethod(owner, "read", {type});
    BOOST_REQUIRE(exchange.isResolved() && emptyMethod.isResolved() && consume.isResolved() && read.isResolved());
    emptyMethodId = emptyMethod.id;
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto index = 0; index < 3; ++index) {
        {
            std::optional<InterpreterValue> retained;
            {
                auto machine = runtime.createVirtualMachine();
                const Interpreter interpreter(*machine);
                const auto receiver = interpreter.construct(owner->getConstructors().front()->getId(), {});
                const auto argument = interpreter.construct(type->asCompositeType()->getConstructors().front()->getId(), {});
                const InterpreterValue empty(emptyType, std::span<const RuntimeValue>{});
                const InterpreterValue delta(runtime.getIntegerType(), RuntimeValue{NomadInteger{3}});
                const std::array arguments{argument, empty, delta};
                machine->pushInteger(1234);
                machine->setIntegerResult(41);
                machine->setIntegerIntermediate(43);
                retained = interpreter.runObjectMethod(receiver, exchange.id, arguments);
                BOOST_TEST(interpreter.getVariable(argument, "leaf.number").getValue().getIntegerValue() == 7);
                BOOST_TEST(interpreter.getVariable(argument, "leaf.text").getValue().getStringValue() == "initial");
                BOOST_TEST(interpreter.getVariable(*retained, "leaf.number").getValue().getIntegerValue() == 10);
                BOOST_TEST(interpreter.getVariable(*retained, "leaf.text").getValue().getStringValue() == "updated");
                const auto shared = interpreter.getVariable(argument, "leaf.shared");
                const auto sharedReceiver = interpreter.createObjectReceiver(
                    *shared.getType()->asClassType(), shared.getValue().getObjectValue());
                BOOST_TEST(sharedReceiver->getMemberValue("number").getValue().getIntegerValue() == 10);
                const auto copied = interpreter.runObjectMethod(*owner, receiver.getValue().getObjectValue(),
                    consume.id, {&argument, 1});
                BOOST_TEST(copied.getType()->isVoid());
                BOOST_TEST(interpreter.runObjectMethod(receiver, read.id, {&argument, 1})
                    .getValue().getIntegerValue() == 7);
                const auto objectReceiver = interpreter.createObjectReceiver(*owner, receiver.getValue().getObjectValue());
                objectReceiver->setMemberValue("value.leaf.number", delta);
                BOOST_TEST(interpreter.getVariable(*retained, "leaf.number").getValue().getIntegerValue() == 10);
                BOOST_TEST(machine->getIntegerResult() == 41);
                BOOST_TEST(machine->getIntegerIntermediate() == 43);
                BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
                BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
                machine->pop1();
                InterpreterContext context(interpreter);
                BOOST_REQUIRE_MESSAGE(interpreter.execute(
                    "owner = new ObjectMethodOwner\nargument = new ObjectMethodValue\n"
                    "result = owner.exchange argument (new ObjectMethodEmpty) 5\n"
                    "owner.value.leaf.number = 99\nresult.leaf.number", context),
                    (context.getFirstError().has_value() ? context.getFirstError()->message : ""));
                BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 12);
                BOOST_TEST(interpreter.getVariable(
                    InterpreterValue(type, context.getVariableStorage("argument")), "leaf.number")
                    .getValue().getIntegerValue() == 7);
                BOOST_REQUIRE(interpreter.execute("owner.consume argument\nowner.read argument", context));
                BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 7);
                BOOST_REQUIRE(interpreter.execute("(new ObjectMethodOwner).empty (new ObjectMethodEmpty)", context));
                BOOST_TEST(context.getResult()->getType() == emptyType);
                BOOST_TEST(context.getResult()->getStorage().data() == nullptr);
                BOOST_REQUIRE(interpreter.execute(
                    "(new ObjectMethodOwner).exchange argument (new ObjectMethodEmpty) 1", context));
                BOOST_TEST(interpreter.getVariable(*context.getResult(), "leaf.number").getValue().getIntegerValue() == 8);
            }
            BOOST_TEST(retained->getStorage()[0].getIntegerValue() == 10);
            BOOST_TEST(retained->getStorage()[1].getStringValue() == "updated");
        }
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }
    BOOST_TEST(frameVisits == 9);
}

BOOST_AUTO_TEST_CASE(script_and_native_methods_restore_caller_state_after_stop) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    BOOST_REQUIRE(runtime.registerNativeFunction("stopHostMethod", [](VirtualMachine* active) {
        active->stop(RuntimeValue{NomadInteger{37}});
    }, {}, runtime.getVoidType(), "").isValid());
    fixture.addFunction("hostCompletionTypes",
        "struct HostCompletionEmpty\nend\n"
        "class HostCompletionOwner\n"
        "fun stop\nstopHostMethod\nreturn 99\nend\nend\nreturn 0");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto* owner = runtime.getTypeByName("HostCompletionOwner")->asClassType();
    const auto* emptyType = runtime.getTypeByName("HostCompletionEmpty");
    const auto scriptStop = runtime.resolveMethod(owner, "stop", {});
    const auto aggregateStop = runtime.registerNativeClassMethod(owner->getId(), {
        .name = "aggregateStop", .parameters = {{emptyType->getId(), "empty", ""}},
        .returnTypeId = emptyType->getId(),
        .function = [](VirtualMachine* active) { active->stop(RuntimeValue{NomadInteger{37}}); }
    });
    const auto scalarStop = runtime.registerNativeClassMethod(owner->getId(), {
        .name = "scalarStop", .parameters = {}, .returnTypeId = runtime.getIntegerType()->getId(),
        .function = [](VirtualMachine* active) { active->stop(RuntimeValue{NomadInteger{37}}); }
    });
    BOOST_REQUIRE(scriptStop.isResolved() && aggregateStop.isValid() && scalarStop.isValid());
    const InterpreterValue empty(emptyType, std::span<const RuntimeValue>{});
    const auto objectsBefore = Runtime::getObjectCount();
    for (const auto initiallyRunning : {false, true}) {
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        const auto receiver = interpreter.construct(owner->getConstructors().front()->getId(), {});
        machine->pushInteger(1234);
        for (const auto methodId : {scriptStop.id, aggregateStop, scalarStop}) {
            auto before = machine->captureExecutionState();
            before.running = initiallyRunning;
            machine->restoreExecutionState(before);
            machine->setIntegerResult(41);
            machine->setIntegerIntermediate(43);
            const auto arguments = methodId == aggregateStop ?
                std::span<const InterpreterValue>{&empty, 1} : std::span<const InterpreterValue>{};
            const auto result = interpreter.runObjectMethod(receiver, methodId, arguments);
            if (methodId == aggregateStop) {
                BOOST_TEST(result.getType() == emptyType);
                BOOST_TEST(result.getStorage().data() == nullptr);
            } else {
                BOOST_TEST(result.getValue().getIntegerValue() == 37);
            }

            const auto after = machine->captureExecutionState();
            BOOST_TEST(after.instructionIndex == before.instructionIndex);
            BOOST_TEST(after.stackIndex == before.stackIndex);
            BOOST_TEST(after.parameterIndex == before.parameterIndex);
            BOOST_TEST(after.variableIndex == before.variableIndex);
            BOOST_TEST(after.running == initiallyRunning);
            BOOST_TEST(after.receiver.getObjectValue() == before.receiver.getObjectValue());
            BOOST_TEST(machine->getIntegerResult() == 41);
            BOOST_TEST(machine->getIntegerIntermediate() == 43);
            BOOST_TEST(machine->peekStack(0).getIntegerValue() == 1234);
            BOOST_TEST(receiver.getValue().getObjectValue()->getReferenceCount() == 1U);
        }

        machine->pop1();
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_SUITE_END()
