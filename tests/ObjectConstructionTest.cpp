// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <FailingArgumentCopyType.hpp>
#include <HostAllocatedObject.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/scope_exit.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <initializer_list>
#include <stdexcept>
#include <utility>

using namespace nomad;
using namespace nomad::test;

namespace {

class ConstructedObject final : public NomadObject {
};

const ClassType* registerClass(Runtime& runtime, const NomadString& name) {
    const auto descriptorId = runtime.registerClass<ClassType>(name, ClassMode::Closed, std::vector<const Type*>{}, "A constructed object."
    );
    BOOST_REQUIRE(descriptorId.isValid());
    const auto* type = runtime.getType(descriptorId).value()->asClassType();
    return type;
}

CallableId compileConstruction(Runtime& runtime, const NomadString& source, const NomadString& name = "main") {
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{name, {name + ".nomad", source}}}, {}});
    const auto compiled = compiler->compileFunctions(&context);
    BOOST_REQUIRE_MESSAGE(compiled, (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : "Compilation failed"));
    return runtime.getScriptFunctionId(name);
}

std::vector<NomadString> callSequence(const Runtime& runtime, const ScriptCallableBase* function) {
    std::vector<NomadString> sequence;
    for (auto index = function->getFunctionStart(); index < function->getFunctionEnd();) {
        const auto id = runtime.getInstructionId(runtime.getInstructions()[index].fn);
        BOOST_REQUIRE(id.isValid());
        const auto& name = runtime.getInstructionName(id);
        if (name == OpCodes::op_call_native_function) {
            sequence.push_back(OpCodes::op_call_script_function);
        } else if (name == OpCodes::op_call_native_method) {
            sequence.push_back(OpCodes::op_call_script_method);
        } else if (name == OpCodes::op_create_native_object) {
            sequence.push_back(OpCodes::op_create_script_object);
        } else {
            sequence.push_back(name);
        }
        index += 1 + runtime.getInstructionOperands(id).size();
        BOOST_REQUIRE(index <= function->getFunctionEnd());
    }
    return sequence;
}

NomadObject* createTestObject(
    VirtualMachine& machine,
    const CallableId constructorId,
    const std::initializer_list<RuntimeValue> arguments
) {
    const auto* constructor = machine.getRuntime()->getConstructor(constructorId);
    BOOST_REQUIRE(constructor != nullptr);
    BOOST_REQUIRE(constructor->getParameterCount() == arguments.size());
    const auto& parameters = constructor->getParameters();
    auto pushed = NomadIndex{0};
    const auto releaseArguments = [&]() {
        for (auto index = arguments.size() - pushed; index < arguments.size(); ++index) {
            auto value = machine.popValue();
            parameters[index].type->freeValue(&value);
        }
    };
    BOOST_SCOPE_EXIT_ALL(&) {
        releaseArguments();
    };

    auto argument = arguments.end();
    while (argument != arguments.begin()) {
        --argument;
        const auto* type = parameters[arguments.size() - pushed - 1].type;
        RuntimeValue copy;
        RuntimeValueGuard copyGuard(*type, &copy);
        type->copyValue(argument, &copy);
        machine.pushValue(copy);
        ++pushed;
        copyGuard.release();
    }

    return constructor->asNativeConstructor() != nullptr
        ? machine.createNativeObject(constructorId) : machine.createScriptObject(constructorId);
}

} // namespace

BOOST_AUTO_TEST_SUITE(object_construction)

BOOST_AUTO_TEST_CASE(host_allocated_script_objects_share_identity_and_normal_initialization) {
    HostAllocationCounts counts;
    std::vector<NomadString> sequence;
    Runtime runtime;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "initialHostValue",
        [&sequence](VirtualMachine* active) {
            sequence.push_back("field");
            active->setIntegerResult(5);
        },
        {},
        runtime.getIntegerType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordHostConstructor",
        [&sequence](VirtualMachine* active) {
            BOOST_REQUIRE(dynamic_cast<HostAllocatedObject*>(active->getScriptReceiver()) != nullptr);
            sequence.push_back("constructor");
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    const auto* callbackType = runtime.getCallbackType({}, runtime.getIntegerType());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "keepHostCallback",
        [](VirtualMachine* active) {
            active->getResult().copyObjectValue(active->getParameter(0));
        },
        {defParameter("callback", callbackType, "")},
        callbackType,
        ""
    ).isValid());
    const auto main = compileConstruction(
        runtime,
        "class HostedCounter\nvalue = initialHostValue\n"
        "init value:int\nassert this.later == 0\nthis.value = value\nrecordHostConstructor\nend\n"
        "private init label:string\nthis.value = label.length\nthis.later = 7\nrecordHostConstructor\nend\n"
        "foreign fun readPayload return int\n"
        "fun fromText label:string\nreturn new HostedCounter label\nend\n"
        "fun callback\nreturn keepHostCallback fun\nreturn this.value\nend\nend\nend\n"
        "return new HostedCounter 13"
    );
    const auto* type = runtime.getTypeByName("HostedCounter")->asClassType();
    BOOST_REQUIRE(type != nullptr);
    BOOST_TEST(sequence.empty());
    runtime.bindClassAllocator(type->getId(), [&](const ClassType& allocatedType) -> ScriptObjectRef {
        sequence.push_back("allocate");

        return HostAllocatedObjectRef::adopt(new HostAllocatedObject(allocatedType, counts));
    });
    const auto read = runtime.resolveMethod(type, "readPayload", {});
    BOOST_REQUIRE(read.isResolved());
    runtime.bindNativeMethod(read.id, [](VirtualMachine* active) {
        auto* object = active->getThisAs<HostAllocatedObject>();
        BOOST_TEST(object->asScriptObject() == object);
        active->setIntegerResult(object->getPayloadValue());
    });
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    runtime.initializeScripts();
    BOOST_TEST(sequence.empty());
    {
        const auto created = interpreter.runFunction(main, {});
        auto* object = dynamic_cast<HostAllocatedObject*>(created.getValue().getObjectValue());
        BOOST_REQUIRE(object != nullptr);
        BOOST_TEST(object->getClassType() == type);
        BOOST_TEST(sequence == std::vector<NomadString>({"allocate", "field", "constructor"}));
        BOOST_TEST(object->getField(type->getFieldIndex(type->getVariable("value")->getId())).getIntegerValue() == 13);
        BOOST_TEST(interpreter.runObjectMethod(created, read.id, {}).getValue().getIntegerValue() == 41);
        const auto callback = runtime.resolveMethod(type, "callback", {});
        BOOST_REQUIRE(callback.isResolved());
        const auto captured = interpreter.runObjectMethod(created, callback.id, {});
        const auto* closure = captured.getValue().asObject<Closure>();
        BOOST_TEST(closure->getCaptureValue(0).getObjectValue() == object);
        BOOST_TEST(interpreter.runFunction(*closure, {}).getValue().getIntegerValue() == 13);
        const auto constructor = runtime.resolveConstructor(type, {runtime.getIntegerType()});
        BOOST_REQUIRE(constructor.isResolved());
        const InterpreterValue argument(runtime.getIntegerType(), RuntimeValue{NomadInteger{21}});
        const auto hostCreated = interpreter.construct(constructor.id, {&argument, 1});
        BOOST_REQUIRE(dynamic_cast<HostAllocatedObject*>(hostCreated.getValue().getObjectValue()) != nullptr);
        const auto privateConstructor = runtime.resolveConstructor(type, {runtime.getStringType()});
        BOOST_REQUIRE(privateConstructor.isResolved());
        const auto text = makeBindingStringValue(*runtime.getStringType(), "host");
        const auto privateCreated = interpreter.construct(privateConstructor.id, {&text, 1});
        BOOST_REQUIRE(dynamic_cast<HostAllocatedObject*>(privateCreated.getValue().getObjectValue()) != nullptr);
        const auto factory = runtime.resolveMethod(type, "fromText", {runtime.getStringType()});
        BOOST_REQUIRE(factory.isResolved());
        const auto lexicalCreated = interpreter.runFunction(factory.id, {&text, 1});
        BOOST_REQUIRE(dynamic_cast<HostAllocatedObject*>(lexicalCreated.getValue().getObjectValue()) != nullptr);
        BOOST_TEST(counts.created == 4U);
        BOOST_TEST(std::ranges::count(sequence, NomadString{"field"}) == 4);
        BOOST_TEST(std::ranges::count(sequence, NomadString{"constructor"}) == 4);
    }

    BOOST_TEST(counts.destroyed == counts.created);
    auto compiler = runtime.createCompiler();
    CompilerContext rejected(compiler.get());
    compiler->registerSources(&rejected, {{{"forbiddenHostedConstruction", {
        "forbidden.nomad", "return new HostedCounter \"hidden\""
    }}}, {}});
    BOOST_TEST(!compiler->compileFunctions(&rejected));
    BOOST_REQUIRE(rejected.getFirstError().has_value());
    BOOST_TEST(rejected.getFirstError()->message.find("private") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(host_allocators_reject_invalid_bindings_and_results_without_fallback) {
    HostAllocationCounts counts;
    Runtime runtime;
    auto failConstructor = false;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "maybeFailHostConstructor",
        [&failConstructor](VirtualMachine*) {
            if (failConstructor) {
                throw NomadException("Expected host-backed constructor failure");
            }
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compileConstruction(
        runtime,
        "open class Allocated\ntext = \"owned\"\ninit\nmaybeFailHostConstructor\nend\nend\n"
        "class Other\nend\nreturn 0"
    );
    const auto* type = runtime.getTypeByName("Allocated")->asClassType();
    const auto* other = runtime.getTypeByName("Other")->asClassType();
    const auto constructor = runtime.resolveConstructor(type, {});
    BOOST_REQUIRE(constructor.isResolved());
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    runtime.initializeScripts();
    BOOST_CHECK_THROW(runtime.bindClassAllocator(TypeId::INVALID, {}), NomadException);
    BOOST_CHECK_THROW(runtime.bindClassAllocator(runtime.getIntegerType()->getId(), {}), NomadException);
    BOOST_CHECK_THROW(runtime.bindClassAllocator(type->getId(), {}), NomadException);
    runtime.bindClassAllocator(type->getId(), [](const ClassType&) { return ScriptObjectRef{}; });
    BOOST_CHECK_THROW((void)interpreter.construct(constructor.id, {}), NomadException);
    runtime.bindClassAllocator(type->getId(), [other](const ClassType&) {
        return ScriptObjectRef::adopt(new ScriptObject(other));
    });
    BOOST_CHECK_THROW((void)interpreter.construct(constructor.id, {}), NomadException);
    Runtime foreignRuntime;
    compileConstruction(foreignRuntime, "class ForeignAllocated\nend\nreturn 0");
    const auto* foreign = foreignRuntime.getTypeByName("ForeignAllocated")->asClassType();
    BOOST_CHECK_THROW((void)runtime.allocateScriptObject(*foreign), NomadException);
    runtime.bindClassAllocator(type->getId(), [foreign](const ClassType&) {
        return ScriptObjectRef::adopt(new ScriptObject(foreign));
    });
    BOOST_CHECK_THROW((void)interpreter.construct(constructor.id, {}), NomadException);
    runtime.bindClassAllocator(type->getId(), [](const ClassType&) -> ScriptObjectRef {
        throw NomadException("Expected allocator failure");
    });
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.construct(constructor.id, {}),
        NomadException,
        [](const NomadException& exception) {
            return NomadString{exception.what()} == "Expected allocator failure";
        }
    );
    runtime.bindClassAllocator(type->getId(), [&](const ClassType& allocatedType) -> ScriptObjectRef {
        return HostAllocatedObjectRef::adopt(new HostAllocatedObject(allocatedType, counts));
    });
    const auto objectsBefore = NomadObject::getLiveObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    failConstructor = true;
    BOOST_CHECK_THROW((void)interpreter.construct(constructor.id, {}), NomadException);
    BOOST_TEST(counts.created == 1U);
    BOOST_TEST(counts.destroyed == 1U);
    BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
    failConstructor = false;
    {
        const auto successful = interpreter.construct(constructor.id, {});
        BOOST_REQUIRE(dynamic_cast<HostAllocatedObject*>(successful.getValue().getObjectValue()) != nullptr);
    }

    BOOST_TEST(counts.destroyed == counts.created);
    auto stale = ScriptObjectRef::adopt(new ScriptObject(type));
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(
        type->getId(), "added", runtime.getIntegerType()
    ).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(type->getId());
    runtime.bindClassAllocator(type->getId(), [&](const ClassType&) {
        return std::move(stale);
    });
    BOOST_CHECK_THROW((void)runtime.allocateScriptObject(*type), NomadException);
}

BOOST_AUTO_TEST_CASE(host_allocator_rebinding_preserves_mutable_state_between_calls) {
    HostAllocationCounts counts;
    std::vector<NomadIndex> calls;
    Runtime runtime;
    compileConstruction(runtime, "class Allocated\nend\nreturn 0");
    const auto* type = runtime.getTypeByName("Allocated")->asClassType();
    runtime.bindClassAllocator(type->getId(),
        [&, callCount = NomadIndex{0}](const ClassType& allocatedType) mutable -> ScriptObjectRef {
            calls.push_back(++callCount);

            return HostAllocatedObjectRef::adopt(new HostAllocatedObject(allocatedType, counts));
        });
    BOOST_CHECK_THROW(runtime.bindClassAllocator(type->getId(), {}), NomadException);
    {
        const auto first = runtime.allocateScriptObject(*type);
        const auto second = runtime.allocateScriptObject(*type);
        BOOST_TEST(calls == std::vector<NomadIndex>({1, 2}));
    }

    runtime.bindClassAllocator(
        type->getId(),
        [&, callCount = NomadIndex{2}](const ClassType& allocatedType) mutable -> ScriptObjectRef {
            calls.push_back(++callCount);

            return HostAllocatedObjectRef::adopt(new HostAllocatedObject(allocatedType, counts));
        }
    );
    {
        const auto first = runtime.allocateScriptObject(*type);
        const auto second = runtime.allocateScriptObject(*type);
        BOOST_TEST(calls == std::vector<NomadIndex>({1, 2, 3, 4}));
    }

    BOOST_TEST(counts.destroyed == 4U);
}

BOOST_AUTO_TEST_CASE(host_allocator_rebinding_is_rejected_until_recursive_allocations_finish) {
    HostAllocationCounts counts;
    Runtime runtime;
    compileConstruction(runtime, "class Allocated\nend\nclass Other\nend\nreturn 0");
    const auto* type = runtime.getTypeByName("Allocated")->asClassType();
    const auto* other = runtime.getTypeByName("Other")->asClassType();
    auto allocateNested = true;
    auto rebindAttempts = NomadIndex{0};
    const auto replacement = [&](const ClassType& allocatedType) -> ScriptObjectRef {
        return HostAllocatedObjectRef::adopt(new HostAllocatedObject(allocatedType, counts));
    };
    const auto rejectsActiveAllocator = [](const NomadException& exception) {
        return NomadString{exception.what()}.find("while it is executing") != NomadString::npos;
    };
    runtime.bindClassAllocator(type->getId(), [&](const ClassType& allocatedType) -> ScriptObjectRef {
        if (allocateNested) {
            allocateNested = false;
            const auto nested = runtime.allocateScriptObject(allocatedType);
        }

        ++rebindAttempts;
        BOOST_CHECK_EXCEPTION(
            runtime.bindClassAllocator(type->getId(), replacement),
            NomadException,
            rejectsActiveAllocator
        );
        runtime.bindClassAllocator(other->getId(), replacement);

        return replacement(allocatedType);
    });
    {
        const auto first = runtime.allocateScriptObject(*type);
        const auto second = runtime.allocateScriptObject(*type);
        BOOST_TEST(rebindAttempts == 3U);
    }

    BOOST_TEST(counts.destroyed == 3U);
    runtime.bindClassAllocator(type->getId(), [&](const ClassType& allocatedType) -> ScriptObjectRef {
        runtime.bindClassAllocator(type->getId(), replacement);

        return replacement(allocatedType);
    });
    BOOST_CHECK_EXCEPTION(
        (void)runtime.allocateScriptObject(*type),
        NomadException,
        rejectsActiveAllocator
    );
    runtime.bindClassAllocator(type->getId(), replacement);
    {
        const auto allocated = runtime.allocateScriptObject(*type);
        const auto otherAllocated = runtime.allocateScriptObject(*other);
        BOOST_TEST(counts.created == 5U);
    }

    BOOST_TEST(counts.destroyed == counts.created);
}

BOOST_AUTO_TEST_CASE(host_allocator_captures_release_before_type_metadata) {
    const auto objectsBefore = NomadObject::getLiveObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    {
        Runtime runtime;
        compileConstruction(
            runtime,
            "class Captured\ntext = \"retained\"\nend\nclass Allocated\nend\nreturn 0"
        );
        const auto* capturedType = runtime.getTypeByName("Captured")->asClassType();
        const auto* allocatedType = runtime.getTypeByName("Allocated")->asClassType();
        const auto constructor = runtime.resolveConstructor(capturedType, {});
        BOOST_REQUIRE(constructor.isResolved());
        auto machine = runtime.createVirtualMachine();
        const Interpreter interpreter(*machine);
        runtime.initializeScripts();
        const auto captured = interpreter.construct(constructor.id, {});
        runtime.bindClassAllocator(
            allocatedType->getId(),
            [retained = ScriptObjectRef(captured.getValue().asObject<ScriptObject>())](
                const ClassType& type
            ) {
                BOOST_REQUIRE(retained->getClassType()->getVariable("text") != nullptr);

                return ScriptObjectRef::adopt(new ScriptObject(&type));
            }
        );
        const auto allocated = runtime.allocateScriptObject(*allocatedType);
    }

    BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(call_opcodes_have_specialized_operands) {
    Runtime runtime;
    for (const auto& name : {OpCodes::op_call_script_function, OpCodes::op_call_script_method}) {
        const auto id = runtime.getInstructionId(name);
        BOOST_REQUIRE(id.isValid());
        const auto operands = runtime.getInstructionOperands(id);
        BOOST_REQUIRE(operands.size() == 2u);
        BOOST_CHECK(operands[0] == Operand::Callable);
        BOOST_CHECK(operands[1] == Operand::Index);
    }
    const auto constructorId = runtime.getInstructionId(OpCodes::op_create_script_object);
    BOOST_REQUIRE(constructorId.isValid());
    const auto operands = runtime.getInstructionOperands(constructorId);
    BOOST_REQUIRE(operands.size() == 1u);
    BOOST_CHECK(operands[0] == Operand::Callable);
    for (const auto& name : {
        OpCodes::op_call_native_function, OpCodes::op_call_native_method, OpCodes::op_create_native_object
    }) {
        const auto id = runtime.getInstructionId(name);
        BOOST_REQUIRE(id.isValid());
        const auto nativeOperands = runtime.getInstructionOperands(id);
        BOOST_REQUIRE(nativeOperands.size() == 1u);
        BOOST_CHECK(nativeOperands[0] ==
            (name == OpCodes::op_call_native_function ? Operand::NativeFunction :
                name == OpCodes::op_create_native_object ? Operand::Callable : Operand::Id));
    }
    for (const auto& name : {OpCodes::op_create_native_struct, OpCodes::op_create_script_struct}) {
        const auto id = runtime.getInstructionId(name);
        BOOST_REQUIRE(id.isValid());
        const auto structOperands = runtime.getInstructionOperands(id);
        BOOST_REQUIRE(structOperands.size() == 2U);
        BOOST_CHECK(structOperands[0] == Operand::Callable);
        BOOST_CHECK(structOperands[1] == Operand::Index);
    }
}

BOOST_AUTO_TEST_CASE(native_and_script_calls_share_argument_and_construction_bytecode) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "nativeEcho", [](VirtualMachine* machine) {
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
            BOOST_TEST(machine->peekStack(0).getObjectValue() == machine->getStringParameter(0));
            machine->getResult().copyObjectValue(machine->getParameter(0));
        }, {defParameter("text", runtime.getStringType(), "")}, runtime.getStringType(), ""
    ).isValid());
    const auto* nativeType = registerClass(runtime, "NativeOwner");
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(nativeType->getId(), {
        .parameters = {{runtime.getStringType()->getId(), "text", ""}},
        .function = [](VirtualMachine* machine) {
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
            BOOST_TEST(NomadString(machine->peekStack(0).getStringValue()) == "value");
            machine->getResult().setObjectValue(new ConstructedObject);
        }
    }).isValid());
    BOOST_REQUIRE(runtime.registerNativeClassMethod(nativeType->getId(), {
        .name = "echo",
        .parameters = {{runtime.getStringType()->getId(), "text", ""}},
        .returnTypeId = runtime.getStringType()->getId(),
        .function = [](VirtualMachine* machine) {
            machine->getResult().copyObjectValue(machine->getParameter(0));
        }
    }).isValid());
    compileConstruction(runtime,
        "class ScriptOwner\ninit text:string\nthis.text = text\nend\n"
        "fun echo text:string\nassert this.text == \"value\"\nreturn text\nend\nend\n"
        "fun scriptEcho text:string\nreturn text\nend\n"
        "fun callScript\nreturn scriptEcho \"value\"\nend\n"
        "fun callNative\nreturn nativeEcho \"value\"\nend\n"
        "fun newScript\nreturn new ScriptOwner \"value\"\nend\n"
        "fun newNative\nreturn new NativeOwner \"value\"\nend\n"
        "fun methodScript\nowner = new ScriptOwner \"value\"\nreturn owner.echo \"text\"\nend\n"
        "fun methodNative\nowner = new NativeOwner \"value\"\nreturn owner.echo \"text\"\nend"
    );
    for (const auto& names : {
        std::pair{"callScript", "callNative"}, std::pair{"newScript", "newNative"},
        std::pair{"methodScript", "methodNative"}
    }) {
        const auto* script = runtime.getScriptFunction(runtime.getScriptFunctionId(names.first));
        const auto* native = runtime.getScriptFunction(runtime.getScriptFunctionId(names.second));
        BOOST_TEST(callSequence(runtime, script) == callSequence(runtime, native), boost::test_tools::per_element());
    }
    const auto before = NomadObject::getLiveObjectCount();
    for (const auto* name : {"callScript", "callNative", "newScript", "newNative", "methodScript", "methodNative"}) {
        RuntimeValue result;
        virtualMachine->executeFunction(runtime.getScriptFunctionId(name), {}, result);
        BOOST_REQUIRE(result.getObjectValue() != nullptr);
        result.freeObjectValue();
        BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    }
    for (const auto* name : {"op_call_function", "op_call_method", "op_native_method_call"}) {
        BOOST_TEST(runtime.getInstructionId(name).isInvalid());
    }
}

BOOST_AUTO_TEST_CASE(script_construction_bytecode_uses_linked_calls_and_ordinary_returns) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto id = compileConstruction(runtime,
        "hub model\nclass Point\nvalue = 10\n"
        "init value:int\nthis.value = value\nend\nend\nend\n"
        "return new model.Point 42"
    );
    const auto* type = runtime.getTypeByName("model.Point")->asClassType();
    BOOST_TEST(type->getInitializerName() == "model.Point$init");
    const auto* constructor = type->getConstructors()[0]->asScriptCallable();
    BOOST_REQUIRE(constructor != nullptr);
    BOOST_TEST(constructor->getReturnType() == runtime.getVoidType());
    const auto start = constructor->getFunctionStart();
    const auto& instructions = runtime.getInstructions();
    BOOST_TEST(runtime.getInstructionId("op_function_enter").isInvalid());
    BOOST_TEST(constructor->getVariableId("this").isInvalid());
    BOOST_TEST(constructor->getVariableId("value").isInvalid());
    BOOST_TEST(instructions[start].fn ==
        runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_push_this)));
    BOOST_TEST(instructions[start + 1].fn ==
        runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_call_script_method)));
    const auto* initializer = type->getMethods()[0]->asScriptCallable();
    BOOST_REQUIRE(initializer != nullptr);
    BOOST_TEST(initializer->getName() == type->getInitializerName());
    BOOST_TEST(initializer->getClassType() == type);
    BOOST_TEST(instructions[start + 2].value.getIdValue() == initializer->getId().id);
    BOOST_TEST(constructor->getVariableCount() == 0u);
    BOOST_TEST(instructions[constructor->getFunctionEnd() - 1].fn ==
        runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_return)));
    const auto* main = runtime.getScriptFunction(id);
    auto foundConstructorCall = false;
    const auto callInstruction = runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_create_script_object));
    for (auto index = main->getFunctionStart(); index < main->getFunctionEnd(); ++index) {
        if (instructions[index].fn == callInstruction) {
            BOOST_TEST(instructions[index + 1].value.getIdValue() == constructor->getId().id);
            BOOST_TEST(instructions[index + 2].fn ==
                runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_pop_1)));
            BOOST_TEST(instructions[index + 3].fn ==
                runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_pop_this)));
            foundConstructorCall = true;
        }
    }
    BOOST_TEST(foundConstructorCall);
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    auto* object = dynamic_cast<ScriptObject*>(result.getObjectValue());
    BOOST_REQUIRE(object != nullptr);
    BOOST_TEST(object->getField(0).getIntegerValue() == 42);
    BOOST_TEST(object->getReferenceCount() == 1u);
    result.freeObjectValue();
}

BOOST_AUTO_TEST_CASE(script_returns_select_compact_opcodes_and_release_owned_locals_once) {
    const auto returnNames = std::vector<NomadString>{
        OpCodes::op_return, OpCodes::op_return_1, OpCodes::op_return_2,
        OpCodes::op_return_3, OpCodes::op_return_n
    };
    for (auto localCount = NomadIndex{0}; localCount < returnNames.size(); ++localCount) {
        BOOST_TEST_CONTEXT("Local count: " << localCount) {
            Runtime runtime;
            auto virtualMachine = runtime.createVirtualMachine();
            const auto* type = registerClass(runtime, "LocalObject");
            RuntimeValue owner;
            owner.setObjectValue(new ConstructedObject());
            BOOST_REQUIRE(runtime.registerNativeFunction(
                "makeLocal", [&owner](VirtualMachine* machine) {
                    owner.getObjectValue()->addRef();
                    machine->setResult(owner);
                }, {}, type, ""
            ).isValid());
            auto source = NomadString{"fun target\n"};
            for (auto index = NomadIndex{0}; index < localCount; ++index) {
                source += "local" + std::to_string(index) + " = makeLocal\n";
            }
            source += "return 23\nend\nreturn target";
            const auto id = compileConstruction(runtime, source);
            const auto* target = runtime.getScriptFunction(runtime.getScriptFunctionId("target"));
            BOOST_REQUIRE(target != nullptr);
            BOOST_TEST(target->getVariableCount() == localCount);
            const auto instructionId = runtime.getInstructionId(returnNames[localCount]);
            const auto returnIndex = target->getFunctionEnd() - (localCount < 4 ? 1 : 2);
            BOOST_TEST(runtime.getInstructions()[returnIndex].fn == runtime.getInstructionFn(instructionId));
            BOOST_TEST(runtime.getInstructionOperands(instructionId).size() == (localCount < 4 ? 0u : 1u));
            if (localCount == 4) {
                BOOST_TEST(runtime.getInstructions()[returnIndex + 1].value.getIndexValue() == localCount);
            }
            const auto before = NomadObject::getLiveObjectCount();
            RuntimeValue result;
            for (auto attempt = 0; attempt < 2; ++attempt) {
                virtualMachine->executeFunction(id, {}, result);
                BOOST_TEST(result.getIntegerValue() == 23);
                BOOST_TEST(owner.getObjectValue()->getReferenceCount() == 1u);
                BOOST_TEST(NomadObject::getLiveObjectCount() == before);
            }
            owner.freeObjectValue();
        }
    }
}

BOOST_AUTO_TEST_CASE(nested_script_calls_restore_parameter_local_and_receiver_frames) {
    Runtime runtime;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "checkParameter", [](VirtualMachine* machine) {
            BOOST_TEST(machine->getEnclosingParameter(0).getIntegerValue() == machine->getIntegerParameter(0));
        }, {defParameter("expected", runtime.getIntegerType(), "")}, runtime.getVoidType(), ""
    ).isValid());
    const auto id = compileConstruction(runtime,
        "fun leaf value:int\n"
        "name = \"leaf\"\nassert name == \"leaf\"\ncheckParameter value\nreturn value + 1\nend\n"
        "fun middle value:int\n"
        "saved = value + 10\nreturned = leaf (value + 1)\n"
        "checkParameter value\nassert saved == value + 10\nreturn returned + saved\nend\n"
        "class Child\ninit value:int\n"
        "this.value = middle value\ncheckParameter value\nthis.after = value\nend\nend\n"
        "class Owner\ninit value:int\n"
        "this.before = value\nsaved = middle value\nchild = new Child (value + 1)\n"
        "this.child = child\nthis.value = saved + middle value\n"
        "checkParameter value\nthis.after = value\nend\nend\n"
        "owner = new Owner 20\n"
        "assert owner.before == 20\nassert owner.after == 20\n"
        "assert owner.child.after == 21\nreturn owner.value + owner.child.value"
    );
    const auto before = NomadObject::getLiveObjectCount();
    auto machine = runtime.createVirtualMachine();
    for (auto attempt = 0; attempt < 2; ++attempt) {
        machine->run(runtime.getScriptFunction(id), {});
        BOOST_TEST(machine->getIntegerResult() == 158);
        BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
        BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    }
}

BOOST_AUTO_TEST_CASE(nested_script_constructor_fault_is_fatal_and_preserves_the_original_exception) {
    Runtime runtime;
    auto failureCalls = 0;
    auto continuedCalls = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "fail", [&](VirtualMachine*) {
            ++failureCalls;
            throw NomadException("Nested initializer failed");
        },
        {}, runtime.getIntegerType(), ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "continued", [&](VirtualMachine*) { ++continuedCalls; },
        {}, runtime.getVoidType(), ""
    ).isValid());
    const auto id = compileConstruction(runtime,
        "class Broken\nvalue = fail\ninit name:string\nthis.name = name\nend\nend\n"
        "class Owner\nname = \"owner\"\ninit name:string\nthis.name = name\n"
        "child = new Broken (name.toUpper)\nend\nend\n"
        "fun construct name:string\nreturn new Owner name\nend\n"
        "result = construct (\"temporary\".toUpper)\ncontinued\nreturn result"
    );
    auto machine = runtime.createVirtualMachine();
    BOOST_CHECK_EXCEPTION(machine->run(runtime.getScriptFunction(id), {}), NomadException,
        [](const NomadException& exception) {
            return NomadString(exception.what()) == "Nested initializer failed";
        });
    BOOST_TEST(failureCalls == 1);
    BOOST_TEST(continuedCalls == 0);
}

BOOST_AUTO_TEST_CASE(script_construction_orders_defaults_initializers_and_overloaded_bodies) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    auto calls = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "nextValue", [&](VirtualMachine* machine) { machine->setIntegerResult(++calls); },
        {}, runtime.getIntegerType(), ""
    ).isValid());
    const auto id = compileConstruction(runtime,
        "class Child\nvalue = 1\nend\n"
        "class Point\n"
        "value = nextValue\nchild = new Child\n"
        "init\nthis.value = this.value + 10\nend\n"
        "init value:int\nthis.value = value\nvalue = 99\nthis.child.value = 7\nend\n"
        "init enabled:bool\nif enabled\nthis.conditional = 42\nend\nreturn\nend\n"
        "end\n"
        "first = new Point\nsecond = new Point 25\nthird = new Point false\n"
        "assert first.value == 11\nassert second.value == 25\n"
        "assert third.value == 3\nassert third.conditional == 0\n"
        "assert first.child.value == 1\nassert second.child.value == 7\n"
        "alias = second\nalias.value = 50\nassert second.value == 50\n"
        "return first.child.value + second.child.value"
    );
    BOOST_TEST(calls == 0);
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_TEST(result.getIntegerValue() == 8);
    BOOST_TEST(calls == 3);
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(receiver_captures_survive_native_reentry_and_outlive_the_constructor) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    ClosureRef closure;
    const auto* callbackType = runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "saveCallback", [&](VirtualMachine* machine) {
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
            const auto callback = ClosureRef(machine->getParameter(0).asObject<Closure>());
            machine->run(runtime.getScriptFunction(runtime.getScriptFunctionId("helper")), {});
            closure = callback;
        }, {defParameter("callback", callbackType, "")}, runtime.getVoidType(), ""
    ).isValid());
    const auto id = compileConstruction(runtime,
        "class Owner\nvalue = 17\ninit\nsaveCallback fun\nreturn this.value\nend\nend\nend\n"
        "fun helper\nreturn 5\nend\nowner = new Owner\nreturn 0"
    );
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_REQUIRE(closure.get() != nullptr);
    BOOST_TEST(closure->getCaptureCount() == 1u);
    BOOST_TEST(closure->getCaptureValue(0).getObjectValue()->getReferenceCount() == 1u);
    virtualMachine->executeFunction(closure.get(), {}, result);
    BOOST_TEST(result.getIntegerValue() == 17);
    closure.reset();
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(native_methods_capture_the_enclosing_receiver_not_the_bound_native_receiver) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    ClosureRef closure;
    const auto* callbackType = runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType());
    const auto* sinkType = registerClass(runtime, "Sink");
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(sinkType->getId(), {
        .parameters = {},
        .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); }
    }).isValid());
    BOOST_REQUIRE(runtime.registerNativeClassMethod(sinkType->getId(), {
        .name = "save",
        .parameters = {{callbackType->getId(), "callback", ""}},
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [&](VirtualMachine* machine) {
            auto* nativeReceiver = machine->getThisAs<ConstructedObject>();
            BOOST_REQUIRE(nativeReceiver != nullptr);
            const auto callback = ClosureRef(machine->getParameter(0).asObject<Closure>());
            BOOST_TEST(machine->peekStack(0).getObjectValue() == callback.get());
            machine->run(runtime.getScriptFunction(runtime.getScriptFunctionId("helper")), {});
            BOOST_TEST(machine->getThis() == nativeReceiver);
            closure = callback;
        }
    }).isValid());
    const auto id = compileConstruction(runtime,
        "class Owner\nvalue = 29\ninit\nsink = new Sink\n"
        "sink.save fun\nreturn this.value\nend\nend\nend\n"
        "fun helper\nreturn 5\nend\nowner = new Owner\nreturn 0"
    );
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_REQUIRE(closure.get() != nullptr);
    BOOST_TEST(closure->getCaptureValue(0).asObject<ScriptObject>()->getClassType()->getTypeName() == "Owner");
    BOOST_TEST(closure->getCaptureValue(0).getObjectValue()->getReferenceCount() == 1u);
    virtualMachine->executeFunction(closure.get(), {}, result);
    BOOST_TEST(result.getIntegerValue() == 29);
    closure.reset();
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(host_arguments_remain_borrowed_while_script_parameter_slots_are_reassigned) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    compileConstruction(runtime,
        "class Item\nvalue = 7\nend\n"
        "fun mutate number:int text:string item:Item\n"
        "number = number + 1\ntext = text.toUpper\nitem = new Item\nreturn text\nend"
    );
    const auto* function = runtime.getScriptFunction(runtime.getScriptFunctionId("mutate"));
    BOOST_TEST(function->getParameterCount() == 3u);
    BOOST_TEST(function->getVariableCount() == 0u);
    const auto* type = runtime.getTypeByName("Item")->asClassType();
    auto machine = runtime.createVirtualMachine();
    RuntimeValue item;
    item.setObjectValue(machine->createScriptObject(type->getConstructors()[0]->getId()));
    RuntimeValue text;
    text.setStringValue("original");
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(function->getId(), {RuntimeValue{NomadInteger{5}}, text, item}, result);
    BOOST_TEST(NomadString(text.getStringValue()) == "original");
    BOOST_TEST(text.getObjectValue()->getReferenceCount() == 1u);
    BOOST_TEST(item.getObjectValue()->getReferenceCount() == 1u);
    BOOST_TEST(item.asObject<ScriptObject>()->getField(0).getIntegerValue() == 7);
    BOOST_TEST(NomadString(result.getStringValue()) == "ORIGINAL");
    result.freeObjectValue();
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    text.freeObjectValue();
    item.freeObjectValue();
}

BOOST_AUTO_TEST_CASE(script_callback_capture_survives_nested_native_calls_and_reentry) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    ClosureRef closure;
    const auto* callbackType = runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType());
    const auto relayId = runtime.registerNativeFunction(
        "relay", [&](VirtualMachine* machine) {
            const auto callback = ClosureRef(machine->getParameter(0).asObject<Closure>());
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
            machine->run(runtime.getScriptFunction(runtime.getScriptFunctionId("helper")), {});
            BOOST_TEST(machine->getEnclosingParameter(0).getIntegerValue() == 24);
            closure = callback;
        }, {defParameter("callback", callbackType, "")}, runtime.getVoidType(), ""
    );
    BOOST_REQUIRE(relayId.isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "save", [&](VirtualMachine* machine) {
            const auto callback = machine->getParameter(0);
            const InterpreterValue argument(callbackType, callback);
            static_cast<void>(Interpreter{*machine}.runFunction(relayId, {&argument, 1}));
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
        }, {defParameter("callback", callbackType, "")}, runtime.getVoidType(), ""
    ).isValid());
    const auto id = compileConstruction(runtime,
        "class Owner\nvalue = 7\ninit value:int\n"
        "value = value + 1\noffset = 10\nsave fun\n"
        "return this.value + value + offset\nend\nend\nend\n"
        "fun helper\nreturn 5\nend\nowner = new Owner 23\nreturn 0"
    );
    const auto before = NomadObject::getLiveObjectCount();
    for (auto attempt = 0; attempt < 2; ++attempt) {
        RuntimeValue result;
        virtualMachine->executeFunction(id, {}, result);
        BOOST_REQUIRE(closure.get() != nullptr);
        BOOST_TEST(closure->getCaptureCount() == 3u);
        virtualMachine->executeFunction(closure.get(), {}, result);
        BOOST_TEST(result.getIntegerValue() == 41);
        closure.reset();
        BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    }
}

BOOST_AUTO_TEST_CASE(script_construction_returns_the_instance_after_early_return_and_retains_arguments) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto id = compileConstruction(runtime,
        "class Label\n"
        "name = \"default\"\n"
        "init name:string\nthis.name = name\nif name == \"supplied\"\nreturn\nend\nthis.name = \"other\"\nend\n"
        "end\nreturn new Label \"supplied\""
    );
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    auto* object = dynamic_cast<ScriptObject*>(result.getObjectValue());
    BOOST_REQUIRE(object != nullptr);
    BOOST_TEST(object->getReferenceCount() == 1u);
    BOOST_TEST(NomadString(object->getField(0).getStringValue()) == "supplied");
    result.freeObjectValue();
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(interpreter_constructs_compiled_classes_and_uses_shared_overload_resolution) {
    Runtime runtime;
    static_cast<void>(compileConstruction(runtime,
        "class Point\nvalue = 1\n"
        "init value:int\nthis.value = value\nend\n"
        "init value:float\nthis.value = 20\nend\nend\n"
        "class Empty\nend"
    ));
    const auto before = NomadObject::getLiveObjectCount();
    {
        auto machine = runtime.createVirtualMachine();
        Interpreter interpreter(*machine);
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("point = new Point 7", context));
        BOOST_REQUIRE(interpreter.execute("point.value", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 7);
        BOOST_REQUIRE(interpreter.execute("point = new Point 1.0", context));
        BOOST_REQUIRE(interpreter.execute("point.value", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 20);
        BOOST_TEST(!interpreter.execute("new Point", context));
        BOOST_TEST(!interpreter.execute("new Point true", context));
        BOOST_REQUIRE(interpreter.execute("new Empty", context));
        BOOST_REQUIRE(context.getResult() != nullptr);
        BOOST_TEST(context.getResult()->getType() == runtime.getTypeByName("Empty"));
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(void_constructor_exit_transfers_instance_and_releases_nested_locals) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto id = compileConstruction(runtime,
        "class Child\nvalue = 5\nend\n"
        "class Owner\nvalue = 1\ninit early:bool\n"
        "child = new Child\nthis.child = child\n"
        "if early\nreturn\nend\nthis.value = 77\nend\nend\n"
        "first = new Owner true\nsecond = new Owner false\n"
        "assert first.value == 1\nassert second.value == 77\n"
        "assert first.child.value == 5\nassert second.child.value == 5\n"
        "return second"
    );
    const auto* type = runtime.getTypeByName("Owner")->asClassType();
    const auto* constructor = type->getConstructors()[0];
    BOOST_TEST(constructor->getReturnType() == runtime.getVoidType());
    BOOST_TEST(constructor->getConstructedType() == type);
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_REQUIRE(result.getObjectValue() != nullptr);
    BOOST_TEST(result.getObjectValue()->getReferenceCount() == 1u);
    BOOST_TEST(NomadObject::getLiveObjectCount() == before + 2);
    result.freeObjectValue();
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);

    auto machine = runtime.createVirtualMachine();
    for (const auto early : {true, false}) {
        machine->setIntegerResult(41);
        machine->setIntegerIntermediate(42);
        auto* object = createTestObject(*machine, constructor->getId(), {RuntimeValue{early}});
        BOOST_REQUIRE(object != nullptr);
        BOOST_TEST(object->getReferenceCount() == 1u);
        BOOST_TEST(NomadObject::getLiveObjectCount() == before + 2);
        BOOST_TEST(machine->getResult().getIntegerValue() == 41);
        BOOST_TEST(machine->getIntermediate().getIntegerValue() == 42);
        BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
        object->releaseRef();
        BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    }
}

BOOST_AUTO_TEST_CASE(constructor_arguments_use_the_outer_receiver_before_allocating_nested_instances) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto id = compileConstruction(runtime,
        "class Child\ninit value:int\nthis.value = value\nend\nend\n"
        "class Owner\nvalue = 42\n"
        "init\n"
        "this.child = new Child this.value\n"
        "other = new Child this.child.value\n"
        "this.value = this.value + other.value\n"
        "end\nend\n"
        "owner = new Owner\nreturn owner.value + owner.child.value"
    );
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_TEST(result.getIntegerValue() == 126);
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_REQUIRE(context.getInterpreter().execute("owner = new Owner", context));
        BOOST_REQUIRE(context.getInterpreter().execute("owner.value + owner.child.value", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 126);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(script_constructor_fault_terminates_compiled_host_and_interpreter_execution) {
    for (auto entry = 0; entry < 3; ++entry) {
        BOOST_TEST_CONTEXT("Entry point " << entry) {
            Runtime runtime;
            auto virtualMachine = runtime.createVirtualMachine();
            auto failureCalls = 0;
            auto continuedCalls = 0;
            BOOST_REQUIRE(runtime.registerNativeFunction(
                "fail", [&](VirtualMachine* machine) {
                    ++failureCalls;
                    machine->fault("Constructor failed");
                }, {}, runtime.getVoidType(), ""
            ).isValid());
            BOOST_REQUIRE(runtime.registerNativeFunction(
                "continued", [&](VirtualMachine*) { ++continuedCalls; },
                {}, runtime.getVoidType(), ""
            ).isValid());
            const auto id = compileConstruction(runtime,
                "class Child\nend\n"
                "class Owner\nchild = new Child\n"
                "init name:string enabled:bool\nthis.name = name\nif enabled\nfail\nend\ncontinued\nend\n"
                "end\nreturn new Owner \"owned\" true"
            );
            if (entry == 0) {
                RuntimeValue result;
                BOOST_CHECK_EXCEPTION(virtualMachine->executeFunction(id, {}, result), VirtualMachineException,
                    [](const VirtualMachineException& exception) {
                        return NomadString(exception.what()) == "Constructor failed";
                    });
            } else {
                auto machine = runtime.createVirtualMachine();
                if (entry == 1) {
                    const auto resolved = runtime.resolveConstructor(runtime.getTypeByName("Owner"),
                        {runtime.getStringType(), runtime.getBooleanType()});
                    BOOST_REQUIRE(resolved.isResolved());
                    RuntimeValue name;
                    name.setStringValue("host");
                    BOOST_CHECK_EXCEPTION(
                        static_cast<void>(createTestObject(*machine, resolved.id, {name, RuntimeValue{true}})),
                        VirtualMachineException, [](const VirtualMachineException& exception) {
                            return NomadString(exception.what()) == "Constructor failed";
                        });
                    name.freeObjectValue();
                } else {
                    const Interpreter contextEvaluator(*machine);
                    InterpreterContext context(contextEvaluator);
                    BOOST_TEST(!context.getInterpreter().execute("new Owner \"failed\" true", context));
                    BOOST_REQUIRE(context.getFirstError().has_value());
                    BOOST_TEST(context.getFirstError()->message == "Constructor failed");
                    BOOST_TEST(context.getResult() == nullptr);
                }
            }
            BOOST_TEST(failureCalls == 1);
            BOOST_TEST(continuedCalls == 0);
        }
    }
}

BOOST_AUTO_TEST_CASE(script_constructor_defaults_are_synthesized_only_without_source_init) {
    for (const auto* source : {
        "class Point\ninit value:int\nend\nend\nreturn new Point",
        "class Point\ninit value:int\nend\nend\nreturn new Point true"
    }) {
        Runtime runtime;
        auto compiler = runtime.createCompiler();
        CompilerContext context(compiler.get());
        compiler->registerSources(&context, {{{"main", {"main.nomad", source}}}, {}});
        BOOST_TEST(!compiler->compileFunctions(&context));
        BOOST_TEST(context.hasError());
        const auto* type = runtime.getTypeByName("Point")->asClassType();
        BOOST_REQUIRE(type != nullptr);
        BOOST_REQUIRE(type->getConstructors().size() == 1u);
        BOOST_TEST(type->getConstructors()[0]->getParameters().size() == 1u);
    }
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto id = compileConstruction(runtime, "class Empty\nend\nreturn new Empty");
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_REQUIRE(result.getObjectValue() != nullptr);
    BOOST_TEST(result.getObjectValue()->getReferenceCount() == 1u);
    result.freeObjectValue();
}

BOOST_AUTO_TEST_CASE(script_construction_resolves_hub_types_across_files_in_either_order) {
    for (const auto reversed : {false, true}) {
        Runtime runtime;
        auto virtualMachine = runtime.createVirtualMachine();
        auto compiler = runtime.createCompiler();
        CompilerContext context(compiler.get());
        compiler->registerSources(&context, {{
            {reversed ? "a" : "z", {"types.nomad",
                "hub model\nclass Value\nvalue = 42\nend\n"
                "class Box\ninit value:model.Value\nthis.value = value\nend\nend\nend"}},
            {reversed ? "z" : "a", {"use.nomad",
                "box = new model.Box (new model.Value)\nreturn box.value.value"}}
        }, {}});
        const auto compiled = compiler->compileFunctions(&context);
        BOOST_REQUIRE_MESSAGE(compiled,
            (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : "Compilation failed"));
        const auto before = NomadObject::getLiveObjectCount();
        RuntimeValue result;
        virtualMachine->executeFunction(runtime.getScriptFunctionId(reversed ? "z" : "a"), {}, result);
        BOOST_TEST(result.getIntegerValue() == 42);
        BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    }
}

BOOST_AUTO_TEST_CASE(add_constructor_resolves_ids_and_owns_metadata_and_callback) {
    Runtime runtime;
    const auto* type = registerClass(runtime, "DefinitionObject");
    auto callbackCalls = 0;
    NomadInteger argument = 0;
    NativeConstructorDefinition definition{
        .parameters = {{runtime.getIntegerType()->getId(), "value", "Input value."}},
        .function = [&](VirtualMachine* machine) {
            ++callbackCalls;
            argument = machine->getIntegerParameter(0);
            machine->getResult().setObjectValue(new ConstructedObject);
        },
        .documentation = "Creates a definition object."
    };
    const auto id = runtime.registerNativeClassConstructor(type->getId(), definition);
    BOOST_REQUIRE(id.isValid());
    definition.parameters.clear();
    definition.function = {};
    definition.documentation = "Changed.";

    const auto* constructor = runtime.getNativeConstructor(id);
    BOOST_REQUIRE(constructor != nullptr);
    BOOST_TEST(constructor->getId() == id);
    BOOST_TEST(constructor->getName() == "DefinitionObject");
    BOOST_TEST(constructor->getClassType() == type);
    BOOST_TEST(constructor->getReturnType() == type);
    BOOST_TEST(constructor->getDoc() == "Creates a definition object.");
    BOOST_REQUIRE(constructor->getParameters().size() == 1u);
    BOOST_TEST(constructor->getParameters()[0].type == runtime.getIntegerType());
    BOOST_TEST(constructor->getParameters()[0].name == "value");
    BOOST_TEST(constructor->getParameters()[0].doc == "Input value.");
    BOOST_TEST(runtime.getConstructor(id) == constructor);
    BOOST_REQUIRE(type->getConstructors().size() == 1u);
    BOOST_TEST(type->getConstructors()[0] == constructor);
    BOOST_REQUIRE(runtime.getConstructors(type).size() == 1u);
    BOOST_TEST(runtime.getConstructors(type)[0] == constructor);
    BOOST_TEST(callbackCalls == 0);

    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    BOOST_REQUIRE(context.getInterpreter().execute("new DefinitionObject 23", context));
    BOOST_TEST(callbackCalls == 1);
    BOOST_TEST(argument == 23);
    BOOST_REQUIRE(context.getResult() != nullptr);
    BOOST_TEST(context.getResult()->getType() == type);
    BOOST_TEST(context.getResult()->getValue().getObjectValue() != nullptr);
}

BOOST_AUTO_TEST_CASE(add_constructor_preserves_distinct_created_types_and_shared_overload_rules) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* owner = registerClass(runtime, "DefinitionFactory");
    const auto* createdType = registerClass(runtime, "DefinitionResult");
    const auto callback = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); };
    const auto id = runtime.registerNativeClassConstructor(owner->getId(), createdType->getId(), {
        .parameters = {},
        .function = callback,
        .documentation = "Creates a different class type."
    });
    BOOST_REQUIRE(id.isValid());
    const auto* constructor = runtime.getNativeConstructor(id);
    BOOST_REQUIRE(constructor != nullptr);
    BOOST_TEST(constructor->getClassType() == owner);
    BOOST_TEST(constructor->getReturnType() == createdType);
    BOOST_TEST(constructor->getConstructedType() == createdType);
    BOOST_REQUIRE(owner->getConstructors().size() == 1u);
    BOOST_TEST(owner->getConstructors()[0] == constructor);
    BOOST_TEST(createdType->getConstructors().empty());
    BOOST_TEST(runtime.getConstructors(createdType).empty());
    BOOST_TEST(runtime.registerNativeClassConstructor(owner->getId(), {
        .parameters = {},
        .function = callback,
        .documentation = ""
    }).isInvalid());
    const auto parameters = std::vector<ParameterDefinition>{{runtime.getIntegerType()->getId(), "value", ""}};
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(owner->getId(), {
        .parameters = parameters,
        .function = callback,
        .documentation = ""
    }).isValid());
    BOOST_TEST(runtime.registerNativeClassConstructor(owner->getId(), createdType->getId(), {
        .parameters = {{runtime.getIntegerType()->getId(), "renamed", ""}},
        .function = callback,
        .documentation = ""
    }).isInvalid());
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(owner->getId(), {
        .parameters = {{runtime.getFloatType()->getId(), "value", ""}},
        .function = callback,
        .documentation = ""
    }).isValid());
    BOOST_TEST(owner->getConstructors().size() == 3u);
    BOOST_TEST(runtime.resolveConstructor(owner, {}).id == id);

    const auto functionId = compileConstruction(runtime, "return new DefinitionFactory");
    BOOST_TEST(runtime.getFunction(functionId)->getReturnType() == createdType);
    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);
    BOOST_REQUIRE(result.getObjectValue() != nullptr);
    createdType->freeValue(&result);

    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    BOOST_REQUIRE(context.getInterpreter().execute("new DefinitionFactory", context));
    BOOST_TEST(context.getResult()->getType() == createdType);
}

BOOST_AUTO_TEST_CASE(add_constructor_rejects_invalid_definitions_without_partial_publication) {
    Runtime runtime;
    const auto* type = registerClass(runtime, "InvalidDefinitionObject");
    const auto callback = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); };
    const auto originalCount = runtime.getCallableCount();
    const auto originalConstructors = runtime.getConstructors().size();
    const NativeConstructorDefinition definition{{}, callback, ""};
    for (const auto invalid : {
        TypeId::INVALID, TypeId{NOMAD_ID_MAX}, runtime.getIntegerType()->getId(),
        runtime.getVoidType()->getId()
    }) {
        BOOST_TEST(runtime.registerNativeClassConstructor(invalid, definition).isInvalid());
        BOOST_TEST(runtime.registerNativeClassConstructor(invalid, type->getId(), definition).isInvalid());
        BOOST_TEST(runtime.registerNativeClassConstructor(type->getId(), invalid, definition).isInvalid());
    }
    for (const auto invalid : {TypeId::INVALID, TypeId{NOMAD_ID_MAX}, runtime.getVoidType()->getId()}) {
        BOOST_TEST(runtime.registerNativeClassConstructor(type->getId(), {
            .parameters = {
                {runtime.getIntegerType()->getId(), "valid", ""},
                {invalid, "invalid", ""}
            },
            .function = callback,
            .documentation = ""
        }).isInvalid());
    }
    BOOST_TEST(runtime.registerNativeClassConstructor(type->getId(), {}).isInvalid());
    BOOST_TEST(runtime.getCallableCount() == originalCount);
    BOOST_TEST(runtime.getConstructors().size() == originalConstructors);
    BOOST_TEST(type->getConstructors().empty());
    BOOST_TEST((runtime.resolveConstructor(type, {}).status == ResolveStatus::UnknownName));
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), definition).isValid());
}

BOOST_AUTO_TEST_CASE(add_constructor_preserves_compiler_supplied_parameters) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* type = registerClass(runtime, "DefinitionLocated");
    NomadInteger line = 0;
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {{runtime.getLineNumberType()->getId(), "line", "Source line."}},
        .function = [&](VirtualMachine* machine) {
            line = machine->getIntegerParameter(0);
            machine->getResult().setObjectValue(new ConstructedObject);
        },
        .documentation = ""
    }).isValid());
    const auto functionId = compileConstruction(runtime, "\nreturn new DefinitionLocated");
    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);
    BOOST_TEST(line == 2);
    type->freeValue(&result);
}

BOOST_AUTO_TEST_CASE(inferred_constructors_resolve_execute_and_reuse_specializations) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    auto specializations = NomadIndex{0};
    auto constructions = NomadIndex{0};
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Box", 1,
        [&](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            ++specializations;
            return std::make_unique<ClassType>(owningRuntime, id, "Box<" + arguments[0]->getTypeName() + ">", ClassMode::Closed, arguments);
        },
        [&](Runtime* owningRuntime, const TypeId id) {
            const auto* type = owningRuntime->getType(id).value();
            const auto* classType = static_cast<const ClassType*>(type);
            const auto* elementType = classType->getTypeArguments()[0];
            BOOST_REQUIRE(runtime.registerNativeClassConstructor(classType->getId(), {
                .parameters = {{elementType->getId(), "value", ""}},
                .function = [&](VirtualMachine* machine) {
                    ++constructions;
                    machine->getResult().setObjectValue(new ConstructedObject);
                },
                .documentation = ""
            }).isValid());
        }
    ));
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Box", {defTemplateParameter("value", TypeParameterIndex{0}, "")}
    ));
    auto caseIndex = NomadIndex{0};
    for (const auto& [source, expected] : std::vector<std::pair<NomadString, NomadString>>{
        {"new Box 42", "Box<int>"},
        {"new Box true", "Box<bool>"},
        {"new Box \"text\"", "Box<string>"},
        {"new Box new Box 42", "Box<Box<int>>"},
        {"new Box<int> 42", "Box<int>"}
    }) {
        BOOST_TEST_CONTEXT(source) {
            const auto id = compileConstruction(runtime, "return " + source, "case" + std::to_string(caseIndex++));
            const auto* expectedType = runtime.getTypeByName(expected);
            BOOST_REQUIRE(expectedType != nullptr);
            BOOST_TEST(runtime.getScriptFunction(id)->getReturnType() == expectedType);
            const auto before = NomadObject::getLiveObjectCount();
            RuntimeValue result;
            virtualMachine->executeFunction(id, {}, result);
            BOOST_REQUIRE(result.getObjectValue() != nullptr);
            expectedType->freeValue(&result);
            {
                auto machine = runtime.createVirtualMachine();
                const Interpreter contextEvaluator(*machine);
                InterpreterContext context(contextEvaluator);
                BOOST_REQUIRE(context.getInterpreter().execute(source, context));
                BOOST_TEST(context.getResult()->getType() == expectedType);
            }
            BOOST_TEST(NomadObject::getLiveObjectCount() == before);
        }
    }
    const auto id = compileConstruction(runtime,
        "fun makeNumber\n"
        "    return 42\n"
        "end\n"
        "number = makeNumber\n"
        "return new Box number"
    );
    BOOST_TEST(runtime.getScriptFunction(id)->getReturnType() == runtime.getTypeByName("Box<int>"));
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_REQUIRE(context.getInterpreter().execute("number = 42", context));
        BOOST_REQUIRE(context.getInterpreter().execute("new Box number", context));
        BOOST_TEST(context.getResult()->getType() == runtime.getTypeByName("Box<int>"));
    }
    BOOST_TEST(specializations == 4u);
    BOOST_TEST(constructions == 13u);
}

BOOST_AUTO_TEST_CASE(inferred_constructors_validate_bindings_and_concrete_constructor_signatures) {
    Runtime runtime;
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Same", 1,
        [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            return std::make_unique<ClassType>(owningRuntime, id, "Same<" + arguments[0]->getTypeName() + ">", ClassMode::Closed, arguments);
        },
        [&](Runtime* owningRuntime, const TypeId id) {
            const auto* type = owningRuntime->getType(id).value();
            const auto* classType = static_cast<const ClassType*>(type);
            const auto* valueType = classType->getTypeArguments()[0];
            BOOST_REQUIRE(runtime.registerNativeClassConstructor(classType->getId(), {
                .parameters = {{valueType->getId(), "first", ""}, {valueType->getId(), "second", ""}},
                .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); },
                .documentation = ""
            }).isValid());
        }
    ));
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Same",
        {
            defTemplateParameter("first", TypeParameterIndex{0}, ""),
            defTemplateParameter("second", TypeParameterIndex{0}, "")
        }
    ));
    auto caseIndex = NomadIndex{0};
    for (const auto* source : {
        "new Same 1 \"text\"", "new Same 1", "new Same 1 2 3",
        "new Same missing 1", "new Same<void> 1 2"
    }) {
        BOOST_TEST_CONTEXT(source) {
            auto compiler = runtime.createCompiler();
            CompilerContext context(compiler.get());
            const auto name = "rejected" + std::to_string(caseIndex++);
            compiler->registerSources(&context, {{{name, {name + ".nomad", "return " + NomadString(source)}}}, {}});
            BOOST_TEST(!compiler->compileFunctions(&context));
            BOOST_REQUIRE(context.getFirstError().has_value());
            auto machine = runtime.createVirtualMachine();
            const Interpreter evaluationEvaluator(*machine);
            InterpreterContext evaluation(evaluationEvaluator);
            BOOST_TEST(!evaluation.getInterpreter().execute(source, evaluation));
            BOOST_TEST(evaluation.hasError());
        }
    }
    BOOST_TEST(runtime.getTypeByName("Same<int>") == nullptr);
    const auto id = compileConstruction(runtime, "return new Same 1 2");
    BOOST_TEST(runtime.getScriptFunction(id)->getReturnType() == runtime.getTypeByName("Same<int>"));
}

BOOST_AUTO_TEST_CASE(inferred_constructor_arguments_match_compiled_evaluation_order) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    std::vector<NomadInteger> markers;
    runtime.registerNativeFunction(
        "mark",
        [&](VirtualMachine* machine) {
            const auto value = machine->getIntegerParameter(0);
            markers.push_back(value);
            machine->setIntegerResult(value);
        },
        {defParameter("value", runtime.getIntegerType(), "")}, runtime.getIntegerType(), ""
    );
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Pair", 2,
        [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            return std::make_unique<ClassType>(owningRuntime, id, "Pair<int int>", ClassMode::Closed, arguments);
        },
        [&](Runtime* owningRuntime, const TypeId id) {
            const auto* type = owningRuntime->getType(id).value();
            const auto* classType = static_cast<const ClassType*>(type);
            BOOST_REQUIRE(runtime.registerNativeClassConstructor(classType->getId(), {
                .parameters = {{runtime.getIntegerType()->getId(), "first", ""}, {runtime.getIntegerType()->getId(), "second", ""}},
                .function = [](VirtualMachine* machine) {
                    BOOST_TEST(machine->getIntegerParameter(0) == 1);
                    BOOST_TEST(machine->getIntegerParameter(1) == 2);
                    machine->getResult().setObjectValue(new ConstructedObject);
                },
                .documentation = ""
            }).isValid());
        }
    ));
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Pair",
        {defTemplateParameter("first", TypeParameterIndex{0}, ""), defTemplateParameter("second", TypeParameterIndex{1}, "")}
    ));
    const auto id = compileConstruction(runtime, "return new Pair (mark 1) (mark 2)");
    BOOST_TEST(markers.empty());
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    result.freeObjectValue();
    BOOST_REQUIRE(markers.size() == 2u);
    BOOST_TEST(markers[0] == 2);
    BOOST_TEST(markers[1] == 1);
    markers.clear();
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    BOOST_REQUIRE(context.getInterpreter().execute("new Pair (mark 1) (mark 2)", context));
    BOOST_REQUIRE(markers.size() == 2u);
    BOOST_TEST(markers[0] == 2);
    BOOST_TEST(markers[1] == 1);
}

BOOST_AUTO_TEST_CASE(inferred_constructors_require_a_matching_specialized_constructor) {
    for (const auto registerConstructor : {false, true}) {
        Runtime runtime;
        BOOST_REQUIRE(runtime.registerParameterizedType(
            "Box", 1,
            [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
                return std::make_unique<ClassType>(owningRuntime, id, "Box<int>", ClassMode::Closed, arguments);
            },
            [&](Runtime* owningRuntime, const TypeId id) {
            const auto* type = owningRuntime->getType(id).value();
                if (registerConstructor) {
                    BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), {
                        .parameters = {{runtime.getStringType()->getId(), "value", ""}},
                        .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); },
                        .documentation = ""
                    }).isValid());
                }
            }
        ));
        BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
            "Box", {defTemplateParameter("value", TypeParameterIndex{0}, "")}
        ));
        auto compiler = runtime.createCompiler();
        CompilerContext context(compiler.get());
        compiler->registerSources(&context, {{{"main", {"main.nomad", "return new Box 42"}}}, {}});
        BOOST_TEST(!compiler->compileFunctions(&context));
        BOOST_REQUIRE(context.getFirstError().has_value());
        auto machine = runtime.createVirtualMachine();
        const Interpreter evaluationEvaluator(*machine);
        InterpreterContext evaluation(evaluationEvaluator);
        BOOST_TEST(!evaluation.getInterpreter().execute("new Box 42", evaluation));
        BOOST_TEST(evaluation.hasError());
    }
}

BOOST_AUTO_TEST_CASE(inferred_constructors_parse_from_signatures_without_specializing) {
    Runtime runtime;
    auto factoryCalls = NomadIndex{0};
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Pair", 2,
        [&factoryCalls](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            ++factoryCalls;
            return std::make_unique<ClassType>(owningRuntime, id, "Pair", ClassMode::Closed, arguments);
        }
    ));
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Pair",
        {
            defTemplateParameter("key", TypeParameterIndex{0}, ""),
            defTemplateParameter("value", TypeParameterIndex{1}, "")
        }
    ));
    for (const auto* source : {
        "new Pair \"key\" 1", "new Pair 123 true", "new Pair name value",
        "new Pair \"outer\" new Pair \"inner\" 42",
        "new Pair (1 + 2) (3 * 4)", "(new Pair \"key\" 1)", "(new Pair \"key\" 1)[0]"
    }) {
        BOOST_TEST_CONTEXT(source) {
            auto compiler = runtime.createCompiler();
            CompilerContext context(compiler.get());
            Tokenizer tokens(&context, "test.nomad", source);
            auto expression = parser::parseExpression(&context, nullptr, &tokens);
            BOOST_REQUIRE(expression != nullptr);
            BOOST_TEST(!context.hasError());
            BOOST_TEST(tokens.endOfLine());
        }
    }
    for (const auto* boundary : {")", "]", "extra"}) {
        auto compiler = runtime.createCompiler();
        CompilerContext context(compiler.get());
        Tokenizer tokens(&context, "test.nomad", "new Pair \"key\" 1 " + NomadString(boundary));
        auto expression = parser::parseNewExpression(&context, nullptr, &tokens, nullptr);
        BOOST_REQUIRE(expression != nullptr);
        BOOST_TEST(tokens.is(boundary));
        BOOST_TEST(!context.hasError());
    }
    BOOST_TEST(factoryCalls == 0u);
    BOOST_TEST(runtime.getConstructors().empty());
}

BOOST_AUTO_TEST_CASE(inferred_constructor_parsing_reports_missing_arguments_and_signatures) {
    Runtime runtime;
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Pair", 2, [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            return std::make_unique<ClassType>(owningRuntime, id, "Pair", ClassMode::Closed, arguments);
        }
    ));
    auto compiler = runtime.createCompiler();
    {
        CompilerContext context(compiler.get());
        Tokenizer tokens(&context, "test.nomad", "new Pair \"key\" 1");
        BOOST_TEST(parser::parseExpression(&context, nullptr, &tokens) == nullptr);
        BOOST_REQUIRE(context.getFirstError().has_value());
        BOOST_TEST(context.getFirstError()->message.find("no inference signature") != NomadString::npos);
    }
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Pair",
        {
            defTemplateParameter("key", TypeParameterIndex{0}, ""),
            defTemplateParameter("value", TypeParameterIndex{1}, "")
        }
    ));
    for (const auto* source : {"new Pair", "new Pair \"key\"", "new Pair \"key\" )", "new Pair \"key\" ]"}) {
        CompilerContext context(compiler.get());
        Tokenizer tokens(&context, "test.nomad", source);
        BOOST_TEST(parser::parseExpression(&context, nullptr, &tokens) == nullptr);
        BOOST_REQUIRE(context.getFirstError().has_value());
        BOOST_TEST(context.getFirstError()->message.find("Expected arguments for") != NomadString::npos);
    }
}

BOOST_AUTO_TEST_CASE(inferred_constructor_parsing_reuses_concrete_and_hidden_parameter_shapes) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    auto calls = NomadIndex{0};
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Located", 1, [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            return std::make_unique<ClassType>(owningRuntime, id, "Located<" + arguments[0]->getTypeName() + ">", ClassMode::Closed, arguments
            );
        },
        [&](Runtime* owningRuntime, const TypeId id) {
            const auto* type = owningRuntime->getType(id).value();
            const auto* classType = static_cast<const ClassType*>(type);
            BOOST_REQUIRE(runtime.registerNativeClassConstructor(classType->getId(), {
                .parameters = {
                    {runtime.getFileNameType()->getId(), "file", ""},
                    {classType->getTypeArguments()[0]->getId(), "value", ""},
                    {runtime.getBooleanType()->getId(), "enabled", ""},
                    {runtime.getFunctionNameType()->getId(), "function", ""},
                    {runtime.getLineNumberType()->getId(), "line", ""}
                },
                .function = [&](VirtualMachine* machine) {
                    BOOST_TEST(machine->getStringParameter(1)->getString() == "value");
                    BOOST_TEST(machine->getBooleanParameter(2));
                    ++calls;
                    machine->getResult().setObjectValue(new ConstructedObject);
                },
                .documentation = ""
            }).isValid());
        }
    ));
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Located",
        {
            defTemplateParameter("file", runtime.getFileNameType(), ""),
            defTemplateParameter("value", TypeParameterIndex{0}, ""),
            defTemplateParameter("enabled", runtime.getBooleanType(), ""),
            defTemplateParameter("function", runtime.getFunctionNameType(), ""),
            defTemplateParameter("line", runtime.getLineNumberType(), "")
        }
    ));
    const auto id = compileConstruction(runtime, "return 0");
    auto* function = runtime.getScriptFunction(id);
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    Tokenizer tokens(&context, "test.nomad", "new Located \"value\" true");
    auto expression = parser::parseExpression(&context, function, &tokens);
    BOOST_REQUIRE(expression != nullptr);
    BOOST_TEST(tokens.endOfLine());
    BOOST_TEST(!context.hasError());
    BOOST_TEST(runtime.getTypeByName("Located<string>") == nullptr);
    const auto inferredId = compileConstruction(runtime, "return new Located \"value\" true", "located");
    RuntimeValue result;
    virtualMachine->executeFunction(inferredId, {}, result);
    result.freeObjectValue();
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter evaluationEvaluator(*machine);
        InterpreterContext evaluation(evaluationEvaluator);
        BOOST_REQUIRE(evaluation.getInterpreter().execute("new Located \"value\" true", evaluation));
        BOOST_TEST(evaluation.getResult()->getType() == runtime.getTypeByName("Located<string>"));
    }
    BOOST_TEST(calls == 2u);
}

BOOST_AUTO_TEST_CASE(constructor_templates_store_generic_and_concrete_parameters_without_specializing) {
    Runtime runtime;
    auto factoryCalls = NomadIndex{0};
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Example", 2,
        [&factoryCalls](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            ++factoryCalls;
            return std::make_unique<ClassType>(owningRuntime, id, "Example", ClassMode::Closed, arguments);
        }
    ));
    BOOST_TEST(!runtime.getTypeManager().getConstructorTemplate("Missing").has_value());
    BOOST_TEST(!runtime.getTypeManager().getConstructorTemplate("Example").has_value());
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Example",
        {
            defTemplateParameter("key", TypeParameterIndex{0}, "The key."),
            defTemplateParameter("value", TypeParameterIndex{1}, "The value."),
            defTemplateParameter("sameKey", TypeParameterIndex{0}, ""),
            defTemplateParameter("enabled", runtime.getBooleanType(), "Whether enabled."),
            defTemplateParameter("file", runtime.getFileNameType(), "")
        }
    ));
    auto signature = runtime.getTypeManager().getConstructorTemplate("Example");
    BOOST_REQUIRE(signature.has_value());
    BOOST_REQUIRE(signature->size() == 5u);
    BOOST_TEST((*signature)[0].name == "key");
    BOOST_TEST((*signature)[0].doc == "The key.");
    BOOST_TEST(std::get<TypeParameterIndex>((*signature)[0].type).index == 0u);
    BOOST_TEST(std::get<TypeParameterIndex>((*signature)[1].type).index == 1u);
    BOOST_TEST(std::get<TypeParameterIndex>((*signature)[2].type).index == 0u);
    BOOST_TEST(std::get<const Type*>((*signature)[3].type) == runtime.getBooleanType());
    BOOST_TEST(std::get<const Type*>((*signature)[4].type) == runtime.getFileNameType());
    signature->clear();
    BOOST_TEST(runtime.getTypeManager().getConstructorTemplate("Example")->size() == 5u);
    BOOST_TEST(factoryCalls == 0u);
    BOOST_TEST(runtime.getTypeByName("Example") == nullptr);
}

BOOST_AUTO_TEST_CASE(constructor_templates_reject_invalid_definitions_without_reserving_signature) {
    Runtime runtime;
    Runtime other;
    const auto factory = [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
        return std::make_unique<ClassType>(owningRuntime, id, "Example", ClassMode::Closed, arguments);
    };
    BOOST_REQUIRE(runtime.registerParameterizedType("Example", 2, factory));
    BOOST_TEST(!runtime.getTypeManager().registerConstructorTemplate(
        "Missing", {defTemplateParameter("value", TypeParameterIndex{0}, "")}
    ));
    BOOST_TEST(!runtime.getTypeManager().registerConstructorTemplate("Example", {}));
    for (const auto& parameters : std::vector<std::vector<TemplateParameter>>{
        {defTemplateParameter("value", TypeParameterIndex{0}, "")},
        {defTemplateParameter("key", TypeParameterIndex{0}, ""), defTemplateParameter("value", TypeParameterIndex{2}, "")},
        {
            defTemplateParameter("key", TypeParameterIndex{0}, ""),
            defTemplateParameter("value", TypeParameterIndex{1}, ""),
            defTemplateParameter("invalid", static_cast<const Type*>(nullptr), "")
        },
        {
            defTemplateParameter("key", TypeParameterIndex{0}, ""),
            defTemplateParameter("value", TypeParameterIndex{1}, ""),
            defTemplateParameter("invalid", runtime.getVoidType(), "")
        },
        {
            defTemplateParameter("key", TypeParameterIndex{0}, ""),
            defTemplateParameter("value", TypeParameterIndex{1}, ""),
            defTemplateParameter("invalid", other.getIntegerType(), "")
        }
    }) {
        BOOST_TEST(!runtime.getTypeManager().registerConstructorTemplate("Example", parameters));
        BOOST_TEST(!runtime.getTypeManager().getConstructorTemplate("Example").has_value());
    }
    BOOST_REQUIRE(runtime.registerNativeParameterizedConstructor(
        "Alias", 1, [](const NomadString&, const std::vector<const Type*>&) {}
    ));
    BOOST_TEST(!runtime.getTypeManager().registerConstructorTemplate(
        "Alias", {defTemplateParameter("value", TypeParameterIndex{0}, "")}
    ));
    registerClass(runtime, "Concrete");
    BOOST_TEST(!runtime.getTypeManager().registerConstructorTemplate(
        "Concrete", {defTemplateParameter("value", TypeParameterIndex{0}, "")}
    ));
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Example",
        {defTemplateParameter("key", TypeParameterIndex{0}, ""), defTemplateParameter("value", TypeParameterIndex{1}, "")}
    ));
    BOOST_TEST(!runtime.getTypeManager().registerConstructorTemplate(
        "Example",
        {defTemplateParameter("value", TypeParameterIndex{1}, ""), defTemplateParameter("key", TypeParameterIndex{0}, "")}
    ));
    const auto signature = runtime.getTypeManager().getConstructorTemplate("Example");
    BOOST_REQUIRE(signature.has_value());
    BOOST_TEST((*signature)[0].name == "key");
    BOOST_TEST(std::get<TypeParameterIndex>((*signature)[0].type).index == 0u);
}

BOOST_AUTO_TEST_CASE(constructor_template_registration_preserves_explicit_construction) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    auto calls = NomadIndex{0};
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Box", 1,
        [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            const auto* elementType = arguments[0];
            return std::make_unique<ClassType>(owningRuntime, id, "Box<" + elementType->getTypeName() + ">", ClassMode::Closed, arguments);
        },
        [&](Runtime* owningRuntime, const TypeId id) {
            const auto* type = owningRuntime->getType(id).value();
            const auto* classType = static_cast<const ClassType*>(type);
            const auto* elementType = classType->getTypeArguments()[0];
            BOOST_REQUIRE(runtime.registerNativeClassConstructor(classType->getId(), {
                .parameters = {{elementType->getId(), "value", ""}},
                .function = [&](VirtualMachine* machine) {
                    BOOST_TEST(machine->getIntegerParameter(0) == 42);
                    ++calls;
                    machine->getResult().setObjectValue(new ConstructedObject);
                },
                .documentation = ""
            }).isValid());
        }
    ));
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Box", {defTemplateParameter("value", TypeParameterIndex{0}, "")}
    ));
    const auto id = compileConstruction(runtime, "return new Box<int> 42");
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    result.freeObjectValue();
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_REQUIRE(context.getInterpreter().execute("new Box<int> 42", context));
    }
    BOOST_TEST(calls == 2u);
}

BOOST_AUTO_TEST_CASE(constructor_inference_binds_static_types_without_creating_specializations) {
    Runtime runtime;
    auto factoryCalls = NomadIndex{0};
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Pair", 2,
        [&factoryCalls](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            ++factoryCalls;
            return std::make_unique<ClassType>(owningRuntime, id, "Pair", ClassMode::Closed, arguments);
        }
    ));
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Pair",
        {
            defTemplateParameter("key", TypeParameterIndex{0}, ""),
            defTemplateParameter("value", TypeParameterIndex{1}, "")
        }
    ));
    for (const auto& argumentTypes : std::vector<std::vector<const Type*>>{
        {runtime.getStringType(), runtime.getIntegerType()},
        {runtime.getIntegerType(), runtime.getBooleanType()},
        {runtime.getBooleanType(), runtime.getFloatType()}
    }) {
        const auto result = runtime.getTypeManager().inferConstructorTypeArguments("Pair", argumentTypes);
        BOOST_REQUIRE(result.isResolved());
        BOOST_CHECK(result.status == ResolveStatus::Resolved);
        BOOST_TEST(result.error.empty());
        BOOST_REQUIRE(result.typeArguments.size() == 2u);
        BOOST_TEST(result.typeArguments[0] == argumentTypes[0]);
        BOOST_TEST(result.typeArguments[1] == argumentTypes[1]);
    }
    const auto* nested = registerClass(runtime, "List<int>");
    const auto result = runtime.getTypeManager().inferConstructorTypeArguments("Pair", {runtime.getStringType(), nested});
    BOOST_REQUIRE(result.isResolved());
    BOOST_TEST(result.typeArguments[1] == nested);
    BOOST_TEST(factoryCalls == 0u);
    BOOST_TEST(runtime.getConstructors().empty());
    BOOST_TEST(runtime.getTypeByName("Pair<string int>") == nullptr);
}

BOOST_AUTO_TEST_CASE(constructor_inference_supports_reordered_repeated_and_concrete_parameters) {
    Runtime runtime;
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Example", 2, [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            return std::make_unique<ClassType>(owningRuntime, id, "Example", ClassMode::Closed, arguments);
        }
    ));
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Example",
        {
            defTemplateParameter("value", TypeParameterIndex{1}, ""),
            defTemplateParameter("key", TypeParameterIndex{0}, ""),
            defTemplateParameter("sameValue", TypeParameterIndex{1}, ""),
            defTemplateParameter("enabled", runtime.getBooleanType(), ""),
            defTemplateParameter("file", runtime.getFileNameType(), ""),
            defTemplateParameter("function", runtime.getFunctionNameType(), ""),
            defTemplateParameter("line", runtime.getLineNumberType(), "")
        }
    ));
    const auto result = runtime.getTypeManager().inferConstructorTypeArguments(
        "Example",
        {
            runtime.getIntegerType(), runtime.getStringType(), runtime.getIntegerType(),
            runtime.getBooleanType(), nullptr, nullptr, nullptr
        }
    );
    BOOST_REQUIRE(result.isResolved());
    BOOST_REQUIRE(result.typeArguments.size() == 2u);
    BOOST_TEST(result.typeArguments[0] == runtime.getStringType());
    BOOST_TEST(result.typeArguments[1] == runtime.getIntegerType());
}

BOOST_AUTO_TEST_CASE(constructor_inference_reports_failures_without_partial_bindings) {
    Runtime runtime;
    Runtime other;
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "Example", 1, [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            return std::make_unique<ClassType>(owningRuntime, id, "Example", ClassMode::Closed, arguments);
        }
    ));
    const auto unknown = runtime.getTypeManager().inferConstructorTypeArguments("Missing", {});
    BOOST_CHECK(unknown.status == ResolveStatus::UnknownName);
    BOOST_TEST(!unknown.isResolved());
    BOOST_TEST(unknown.typeArguments.empty());
    BOOST_TEST(unknown.error.find("Missing") != NomadString::npos);
    const auto missingSignature = runtime.getTypeManager().inferConstructorTypeArguments("Example", {});
    BOOST_CHECK(missingSignature.status == ResolveStatus::UnknownName);
    BOOST_TEST(!missingSignature.error.empty());
    BOOST_REQUIRE(runtime.getTypeManager().registerConstructorTemplate(
        "Example",
        {
            defTemplateParameter("first", TypeParameterIndex{0}, ""),
            defTemplateParameter("second", TypeParameterIndex{0}, ""),
            defTemplateParameter("number", runtime.getIntegerType(), "")
        }
    ));
    for (const auto& argumentTypes : std::vector<std::vector<const Type*>>{
        {}, {runtime.getIntegerType()},
        {runtime.getIntegerType(), runtime.getIntegerType(), runtime.getIntegerType(), runtime.getIntegerType()}
    }) {
        const auto result = runtime.getTypeManager().inferConstructorTypeArguments("Example", argumentTypes);
        BOOST_CHECK(result.status == ResolveStatus::NoMatchingArity);
        BOOST_TEST(!result.isResolved());
        BOOST_TEST(result.typeArguments.empty());
        BOOST_TEST(result.error.find("expects 3 argument(s)") != NomadString::npos);
    }
    for (const auto* invalid : {
        static_cast<const Type*>(nullptr), static_cast<const Type*>(runtime.getVoidType()),
        runtime.getFileNameType(), static_cast<const Type*>(other.getIntegerType())
    }) {
        const auto result = runtime.getTypeManager().inferConstructorTypeArguments(
            "Example", {runtime.getIntegerType(), invalid, runtime.getIntegerType()}
        );
        BOOST_CHECK(result.status == ResolveStatus::NoMatchingTypes);
        BOOST_TEST(result.typeArguments.empty());
        BOOST_TEST(result.error.find("argument 2 ('second')") != NomadString::npos);
        BOOST_TEST(result.error.find("explicit type arguments") != NomadString::npos);
    }
    const auto conflict = runtime.getTypeManager().inferConstructorTypeArguments(
        "Example", {runtime.getIntegerType(), runtime.getFloatType(), runtime.getIntegerType()}
    );
    BOOST_CHECK(conflict.status == ResolveStatus::NoMatchingTypes);
    BOOST_TEST(conflict.typeArguments.empty());
    BOOST_TEST(conflict.error.find("conflicting types for type parameter 0") != NomadString::npos);
    BOOST_TEST(conflict.error.find("'int'") != NomadString::npos);
    BOOST_TEST(conflict.error.find("'float'") != NomadString::npos);
    for (const auto* incompatible : {
        static_cast<const Type*>(nullptr), static_cast<const Type*>(runtime.getFloatType()),
        static_cast<const Type*>(other.getIntegerType())
    }) {
        const auto result = runtime.getTypeManager().inferConstructorTypeArguments(
            "Example", {runtime.getIntegerType(), runtime.getIntegerType(), incompatible}
        );
        BOOST_CHECK(result.status == ResolveStatus::NoMatchingTypes);
        BOOST_TEST(result.typeArguments.empty());
        BOOST_TEST(result.error.find("argument 3 ('number')") != NomadString::npos);
        BOOST_TEST(result.error.find("expected exact type 'int'") != NomadString::npos);
    }
    const auto recovered = runtime.getTypeManager().inferConstructorTypeArguments(
        "Example", {runtime.getIntegerType(), runtime.getIntegerType(), runtime.getIntegerType()}
    );
    BOOST_REQUIRE(recovered.isResolved());
    BOOST_REQUIRE(recovered.typeArguments.size() == 1u);
    BOOST_TEST(recovered.typeArguments[0] == runtime.getIntegerType());
}

BOOST_AUTO_TEST_CASE(constructors_accept_heterogeneous_arguments_and_type_specific_zero_values) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    auto calls = NomadIndex{0};
    const auto* type = registerClass(runtime, "Example");
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {
            {runtime.getIntegerType()->getId(), "number", ""},
            {runtime.getStringType()->getId(), "text", ""},
            {runtime.getBooleanType()->getId(), "enabled", ""}
        },
        .function = [&calls](VirtualMachine* machine) {
            BOOST_TEST(machine->getIntegerParameter(0) == 0);
            BOOST_TEST(machine->getStringParameter(1)->getString() == "hello");
            BOOST_TEST(machine->getBooleanParameter(2));
            ++calls;
            machine->getResult().setObjectValue(new ConstructedObject);
        },
        .documentation = ""
    }).isValid());
    const auto id = compileConstruction(runtime, "return new Example 0 \"hello\" true");
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_REQUIRE(result.getObjectValue() != nullptr);
    result.freeObjectValue();
    BOOST_TEST(calls == 1u);
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_REQUIRE(context.getInterpreter().execute("new Example 0 \"hello\" true", context));
        BOOST_TEST(calls == 2u);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(constructor_faults_and_null_results_do_not_unwind_bytecode_arguments) {
    for (const auto returnsNull : {false, true}) {
        Runtime runtime;
        const auto* type = registerClass(runtime, "Example");
        RuntimeValue* failedArgument = nullptr;
        BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), {
            .parameters = {{runtime.getStringType()->getId(), "text", ""}},
            .function = [&](VirtualMachine* active) {
                failedArgument = active->getParameterStorage(0, 1).data();
                if (returnsNull) {
                    return;
                }

                throw NomadException("Constructor failed");
            },
            .documentation = ""
        }).isValid());
        const auto id = compileConstruction(runtime, "return new Example (\"hello\".toUpper)");
        const auto before = NomadObject::getLiveObjectCount();
        for (auto attempt = 0; attempt < 2; ++attempt) {
            auto machine = runtime.createVirtualMachine();
            failedArgument = nullptr;
            if (returnsNull) {
                BOOST_CHECK_THROW(machine->run(runtime.getScriptFunction(id), {}), VirtualMachineException);
            } else {
                BOOST_CHECK_THROW(machine->run(runtime.getScriptFunction(id), {}), NomadException);
            }

            BOOST_REQUIRE(failedArgument != nullptr);
            BOOST_TEST(failedArgument->getStringValue() == "HELLO");
            BOOST_TEST(failedArgument->getObjectValue()->getReferenceCount() == 1U);
            // Fatal execution leaves bytecode arguments behind; reclaim this test's abandoned slot.
            runtime.getStringType()->freeValue(failedArgument);
            BOOST_TEST(NomadObject::getLiveObjectCount() == before);
        }

        {
            auto machine = runtime.createVirtualMachine();
            const Interpreter contextEvaluator(*machine);
            InterpreterContext context(contextEvaluator);
            BOOST_TEST(!context.getInterpreter().execute("new Example (\"hello\".toUpper)", context));
            BOOST_REQUIRE(context.getFirstError().has_value());
        }
        BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    }
}

BOOST_AUTO_TEST_CASE(parameterless_constructors_are_explicitly_registered) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* type = registerClass(runtime, "Plain");
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {},
        .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); },
        .documentation = ""
    }).isValid());
    const auto id = compileConstruction(runtime, "return new Plain");
    const auto start = runtime.getScriptFunction(id)->getFunctionStart();
    BOOST_TEST(runtime.getInstructions()[start].fn ==
        runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_push_this)));
    BOOST_TEST(runtime.getInstructions()[start + 1].fn ==
        runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_create_native_object)));
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_REQUIRE(result.getObjectValue() != nullptr);
}

BOOST_AUTO_TEST_CASE(native_constructor_host_calls_preserve_registers_and_borrow_arguments) {
    Runtime runtime;
    const auto* type = registerClass(runtime, "HostObject");
    auto calls = 0;
    const auto constructorId = runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {
            {runtime.getStringType()->getId(), "text", ""},
            {runtime.getIntegerType()->getId(), "number", ""}
        },
        .function = [&](VirtualMachine* machine) {
            BOOST_TEST(machine->getStringParameter(0)->getString() == "owned");
            BOOST_TEST(machine->getIntegerParameter(1) == 23);
            ++calls;
            machine->setIntegerIntermediate(99);
            machine->getResult().setObjectValue(new ConstructedObject);
        },
        .documentation = ""
    });
    BOOST_REQUIRE(constructorId.isValid());
    auto machine = runtime.createVirtualMachine();
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue text;
    text.setStringValue("owned");
    machine->setIntegerResult(41);
    machine->setIntegerIntermediate(42);
    auto* object = createTestObject(*machine, constructorId, {text, RuntimeValue{NomadInteger{23}}});
    BOOST_REQUIRE(object != nullptr);
    BOOST_TEST(object->getReferenceCount() == 1u);
    BOOST_TEST(text.getStringObject()->getReferenceCount() == 1u);
    BOOST_TEST(machine->getIntegerResult() == 41);
    BOOST_TEST(machine->getIntegerIntermediate() == 42);
    BOOST_TEST(calls == 1);
    BOOST_TEST(machine->getIntegerResult() == 41);
    object->releaseRef();
    runtime.getStringType()->freeValue(&text);
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(host_constructor_arguments_release_every_partial_copy_and_callback_failure) {
    auto copyCount = NomadIndex{0};
    auto failCopyAt = NomadIndex{0};
    Runtime runtime;
    const auto argumentId = runtime.registerClass<nomad::test::FailingArgumentCopyType>(
        "ConstructorArgument", ClassMode::Closed, copyCount, failCopyAt
    );
    BOOST_REQUIRE(argumentId.isValid());
    const auto* argumentType = runtime.getType(argumentId).value();
    const auto* owner = registerClass(runtime, "GuardedHostConstructor");
    auto failCallback = false;
    auto callbackCalls = 0;
    RuntimeValue first;
    const RuntimeValueGuard firstGuard(*argumentType, &first);
    first.setObjectValue(new NomadObject);
    RuntimeValue second;
    const RuntimeValueGuard secondGuard(*argumentType, &second);
    second.setObjectValue(new NomadObject);
    RuntimeValue third;
    const RuntimeValueGuard thirdGuard(*argumentType, &third);
    third.setObjectValue(new NomadObject);
    const auto constructorId = runtime.registerNativeClassConstructor(owner->getId(), {
        .parameters = {
            {argumentId, "first", ""},
            {argumentId, "second", ""},
            {argumentId, "third", ""}
        },
        .function = [&](VirtualMachine* active) {
            ++callbackCalls;
            BOOST_TEST(active->getParameter(0).getObjectValue() == first.getObjectValue());
            BOOST_TEST(active->getParameter(1).getObjectValue() == second.getObjectValue());
            BOOST_TEST(active->getParameter(2).getObjectValue() == third.getObjectValue());
            BOOST_TEST(first.getObjectValue()->getReferenceCount() == 2U);
            BOOST_TEST(second.getObjectValue()->getReferenceCount() == 2U);
            BOOST_TEST(third.getObjectValue()->getReferenceCount() == 2U);
            active->getResult().setObjectValue(new ConstructedObject);
            if (failCallback) {
                throw NomadException("Expected guarded host construction failure");
            }
        },
        .documentation = ""
    });
    BOOST_REQUIRE(constructorId.isValid());
    for (auto failure = NomadIndex{0}; failure <= 4; ++failure) {
        copyCount = 0;
        failCopyAt = failure < 4 ? failure : 0;
        failCallback = failure == 4;
        callbackCalls = 0;
        auto machine = runtime.createVirtualMachine();
        machine->pushInteger(29);
        const auto before = machine->captureExecutionState();
        const auto objectsBefore = NomadObject::getLiveObjectCount();
        if (failure == 0) {
            auto* object = createTestObject(*machine, constructorId, {first, second, third});
            BOOST_REQUIRE(object != nullptr);
            BOOST_TEST(object->getReferenceCount() == 1U);
            object->releaseRef();
        } else {
            BOOST_CHECK_THROW(
                static_cast<void>(createTestObject(*machine, constructorId, {first, second, third})),
                NomadException
            );
        }

        BOOST_TEST(copyCount == (failCopyAt == 0 ? NomadIndex{3} : failCopyAt));
        BOOST_TEST(callbackCalls == (failCopyAt == 0 ? 1 : 0));
        const auto after = machine->captureExecutionState();
        BOOST_TEST(after.stackIndex == before.stackIndex);
        BOOST_TEST(after.parameterIndex == before.parameterIndex);
        BOOST_TEST(after.variableIndex == before.variableIndex);
        BOOST_TEST(machine->peekStack(0).getIntegerValue() == 29);
        BOOST_TEST(first.getObjectValue()->getReferenceCount() == 1U);
        BOOST_TEST(second.getObjectValue()->getReferenceCount() == 1U);
        BOOST_TEST(third.getObjectValue()->getReferenceCount() == 1U);
        BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
    }
}

BOOST_AUTO_TEST_CASE(host_script_construction_preserves_native_method_context_and_borrowed_arguments) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* childType = registerClass(runtime, "NativeChild");
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(childType->getId(), {
        .parameters = {{runtime.getStringType()->getId(), "text", ""}},
        .function = [](VirtualMachine* machine) {
            BOOST_TEST(machine->getStringParameter(0)->getString() == "BORROWED");
            BOOST_CHECK_THROW(static_cast<void>(machine->getThis()), VirtualMachineException);
            machine->getResult().setObjectValue(new ConstructedObject);
        }
    }).isValid());
    const auto* receiverType = registerClass(runtime, "HostReceiver");
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(receiverType->getId(), {
        .parameters = {},
        .function = [](VirtualMachine* machine) {
            machine->getResult().setObjectValue(new ConstructedObject);
        }
    }).isValid());
    CallableId constructorId;
    auto calls = 0;
    BOOST_REQUIRE(runtime.registerNativeClassMethod(receiverType->getId(), {
        .name = "construct",
        .parameters = {{runtime.getStringType()->getId(), "text", ""}},
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [&](VirtualMachine* machine) {
            auto* receiver = machine->getThis();
            auto* text = machine->getStringParameter(0);
            const auto references = text->getReferenceCount();
            const auto before = NomadObject::getLiveObjectCount();
            machine->setIntegerResult(41);
            machine->setIntegerIntermediate(42);
            auto* object = static_cast<ScriptObject*>(createTestObject(
                *machine, constructorId, {machine->getParameter(0)}
            ));
            BOOST_REQUIRE(object != nullptr);
            BOOST_TEST(object->getReferenceCount() == 1u);
            for (const auto* name : {"text", "after"}) {
                const auto* type = object->getClassType();
                const auto slot = type->getFieldIndex(type->getVariable(name)->getId());
                BOOST_TEST(object->getField(slot).getStringObject()->getString() == "BORROWED");
            }
            BOOST_TEST(machine->getThis() == receiver);
            BOOST_TEST(machine->getStringParameter(0) == text);
            BOOST_TEST(text->getString() == "borrowed");
            BOOST_TEST(text->getReferenceCount() == references);
            BOOST_TEST(machine->getIntegerResult() == 41);
            BOOST_TEST(machine->getIntegerIntermediate() == 42);
            object->releaseRef();
            BOOST_TEST(NomadObject::getLiveObjectCount() == before);
            ++calls;
        }
    }).isValid());
    const auto id = compileConstruction(runtime,
        "class ScriptOwned\ninit text:string\n"
        "text = text.toUpper\nthis.text = text\n"
        "this.child = new NativeChild text\nthis.after = text\nend\nend\n"
        "receiver = new HostReceiver\nreceiver.construct \"borrowed\"\nreturn 0"
    );
    constructorId = runtime.getTypeByName("ScriptOwned")->asClassType()->getConstructors()[0]->getId();
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_TEST(calls == 1);
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_REQUIRE(context.getInterpreter().execute("receiver = new HostReceiver", context));
        BOOST_REQUIRE(context.getInterpreter().execute("receiver.construct \"borrowed\"", context));
        BOOST_TEST(calls == 2);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(native_constructor_failure_releases_published_result_and_recovers) {
    Runtime runtime;
    const auto* type = registerClass(runtime, "Fallible");
    const auto constructorId = runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {{runtime.getBooleanType()->getId(), "fail", ""}},
        .function = [](VirtualMachine* machine) {
            machine->getResult().setObjectValue(new ConstructedObject);
            if (machine->getBooleanParameter(0)) {
                throw NomadException("Failed after allocation");
            }
        },
        .documentation = ""
    });
    BOOST_REQUIRE(constructorId.isValid());
    const auto id = compileConstruction(runtime, "return new Fallible true");
    const auto before = NomadObject::getLiveObjectCount();
    auto machine = runtime.createVirtualMachine();
    BOOST_CHECK_THROW(machine->run(runtime.getScriptFunction(id), {}), NomadException);
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    machine->setIntegerResult(41);
    machine->setIntegerIntermediate(42);
    BOOST_CHECK_THROW(
        static_cast<void>(createTestObject(*machine, constructorId, {RuntimeValue{true}})), NomadException
    );
    BOOST_TEST(machine->getIntegerResult() == 41);
    BOOST_TEST(machine->getIntegerIntermediate() == 42);
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    {
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_TEST(!context.getInterpreter().execute("new Fallible true", context));
        BOOST_TEST(NomadObject::getLiveObjectCount() == before);
        BOOST_REQUIRE(context.getInterpreter().execute("new Fallible false", context));
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(native_constructor_reentry_restores_the_stack_parameter_frame) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* innerType = registerClass(runtime, "InnerNative");
    const auto innerId = runtime.registerNativeClassConstructor(innerType->getId(), {
        .parameters = {{runtime.getIntegerType()->getId(), "value", ""}},
        .function = [](VirtualMachine* machine) {
            BOOST_TEST(machine->getIntegerParameter(0) == 99);
            machine->getResult().setObjectValue(new ConstructedObject);
        },
        .documentation = ""
    });
    BOOST_REQUIRE(innerId.isValid());
    const auto* outerType = registerClass(runtime, "OuterNative");
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(outerType->getId(), {
        .parameters = {{runtime.getStringType()->getId(), "value", ""}},
        .function = [innerId](VirtualMachine* machine) {
            BOOST_TEST(machine->getStringParameter(0)->getString() == "outer");
            auto* inner = createTestObject(*machine, innerId, {RuntimeValue{NomadInteger{99}}});
            inner->releaseRef();
            BOOST_TEST(machine->getStringParameter(0)->getString() == "outer");
            machine->getResult().setObjectValue(new ConstructedObject);
        },
        .documentation = ""
    }).isValid());
    const auto id = compileConstruction(runtime, "return new OuterNative (\"outer\".toLower)");
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    result.freeObjectValue();
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_REQUIRE(context.getInterpreter().execute("new OuterNative (\"outer\".toLower)", context));
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(source_parameters_are_supplied_by_the_compiler) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* type = registerClass(runtime, "Located");
    NomadString file;
    NomadString functionName;
    NomadInteger line = 0;
    NomadInteger number = 0;
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {
            {runtime.getFileNameType()->getId(), "file", ""},
            {runtime.getIntegerType()->getId(), "number", ""},
            {runtime.getFunctionNameType()->getId(), "function", ""},
            {runtime.getLineNumberType()->getId(), "line", ""}
        },
        .function = [&](VirtualMachine* machine) {
            file = machine->getStringParameter(0)->getString();
            number = machine->getIntegerParameter(1);
            functionName = machine->getStringParameter(2)->getString();
            line = machine->getIntegerParameter(3);
            machine->getResult().setObjectValue(new ConstructedObject);
        },
        .documentation = ""
    }).isValid());

    const auto id = compileConstruction(runtime, "\nreturn new Located 42");
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_REQUIRE(result.getObjectValue() != nullptr);
    result.freeObjectValue();
    BOOST_TEST(file == "main.nomad");
    BOOST_TEST(number == 42);
    BOOST_TEST(functionName == "main");
    BOOST_TEST(line == 2);

    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    BOOST_TEST(context.getInterpreter().execute("new Located 7", context));
    BOOST_TEST(number == 7);

    auto compiler = runtime.createCompiler();
    CompilerContext compilerContext(compiler.get());
    compiler->registerSources(&compilerContext, {{{"invalid", {"invalid.nomad", "return new Located 1 2"}}}, {}});
    BOOST_TEST(!compiler->compileFunctions(&compilerContext));
}

BOOST_AUTO_TEST_CASE(registration_rejects_collisions_invalid_types_and_missing_factories) {
    Runtime runtime;
    const auto* type = registerClass(runtime, "Example");
    const auto* otherType = registerClass(runtime, "Other");
    const auto callback = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); };
    const auto parameters = std::vector<ParameterDefinition>{{runtime.getIntegerType()->getId(), "value", ""}};
    const auto id = runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = parameters,
        .function = callback,
        .documentation = ""
    });
    BOOST_REQUIRE(id.isValid());
    BOOST_TEST(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = parameters,
        .function = callback,
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(runtime.registerNativeClassConstructor(type->getId(), otherType->getId(), {
        .parameters = parameters,
        .function = callback,
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {{runtime.getIntegerType()->getId(), "renamed", ""}},
        .function = callback,
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {{TypeId{NOMAD_ID_MAX}, "value", ""}},
        .function = callback,
        .documentation = ""
    }).isInvalid());
    for (const auto invalid : {runtime.getVoidType()->getId(), TypeId::INVALID}) {
        BOOST_TEST(runtime.registerNativeClassConstructor(otherType->getId(), {
            .parameters = {{invalid, "value", ""}},
            .function = callback,
            .documentation = ""
        }).isInvalid());
    }
    BOOST_TEST(runtime.registerNativeClassConstructor(TypeId::INVALID, {
        .parameters = {},
        .function = callback,
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(runtime.registerNativeClassConstructor(runtime.getTypeId("MissingOwner"), {
        .parameters = {},
        .function = callback,
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(runtime.registerNativeClassConstructor(type->getId(), runtime.getTypeId("MissingCreatedType"), {
        .parameters = {},
        .function = callback,
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = {},
        .function = {},
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(runtime.getConstructors().size() == 1u);
    const auto* constructor = runtime.getConstructor(id);
    BOOST_REQUIRE(constructor != nullptr);
    BOOST_TEST(constructor->getReturnType() == type);
    BOOST_TEST(runtime.getConstructor(CallableId::INVALID) == nullptr);
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"invalid", {"invalid.nomad", "return new Example true"}}}, {}});
    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_REQUIRE(context.getFirstError().has_value());
    BOOST_TEST(context.getFirstError()->sourceName == "invalid.nomad");
    BOOST_TEST(context.getFirstError()->message.find("No overload of 'Example'") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(overloads_select_by_argument_types_and_count_with_distinct_return_types) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto* singleType = registerClass(runtime, "Single");
    const auto* pairType = registerClass(runtime, "Pair");
    const auto* textType = registerClass(runtime, "Text");
    const auto* emptyType = registerClass(runtime, "Empty");
    const auto* exampleType = registerClass(runtime, "Example");
    NomadString calls;
    const auto registerFactory = [&](const std::vector<ParameterDefinition>& parameters,
                                     const ClassType* type, const NomadString& marker) {
        BOOST_REQUIRE(runtime.registerNativeClassConstructor(exampleType->getId(), type->getId(), {
            .parameters = parameters,
            .function = [&calls, marker](VirtualMachine* machine) {
                calls += marker;
                machine->getResult().setObjectValue(new ConstructedObject);
            },
            .documentation = ""
        }).isValid());
    };
    registerFactory({}, emptyType, "E");
    registerFactory({{runtime.getIntegerType()->getId(), "value", ""}}, singleType, "I");
    registerFactory(
        {{runtime.getIntegerType()->getId(), "first", ""}, {runtime.getIntegerType()->getId(), "second", ""}},
        pairType, "P"
    );
    registerFactory({{runtime.getStringType()->getId(), "value", ""}}, textType, "S");
    runtime.registerNativeFunction(
        "consume",
        [](VirtualMachine* machine) { machine->setIntegerResult(machine->getIntegerParameter(1)); },
        {defParameter("object", singleType, ""), defParameter("value", runtime.getIntegerType(), "")},
        runtime.getIntegerType(), ""
    );
    const auto id = compileConstruction(runtime,
        "empty = (new Example)\n"
        "single = (new Example 1)\n"
        "pair = new Example 1 2\n"
        "text = new Example \"hello\"\n"
        "assert (consume (new Example 1) 2) == 2\n"
        "return pair"
    );
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    result.freeObjectValue();
    BOOST_TEST(calls == "EIPSI");
    {
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        for (const auto* source : {"new Example", "(new Example 1)", "new Example 1 2", "new Example \"hello\""}) {
            BOOST_REQUIRE(context.getInterpreter().execute(source, context));
        }
        BOOST_TEST(context.getResult()->getType() == textType);
        BOOST_REQUIRE(context.getInterpreter().execute("new Example 1 2", context));
        BOOST_TEST(context.getResult()->getType() == pairType);
        BOOST_REQUIRE(context.getInterpreter().execute("(new Example 1)", context));
        BOOST_TEST(context.getResult()->getType() == singleType);
        BOOST_REQUIRE(context.getInterpreter().execute("consume (new Example 1) 2", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 2);
        BOOST_TEST(!context.getInterpreter().execute("new Example true", context));
        BOOST_TEST(!context.getInterpreter().execute("new Example 1 true", context));
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(parameterized_constructor_registration_validates_and_reuses_specializations) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    Runtime other;
    auto calls = NomadIndex{0};
    const auto initializer = [&](const NomadString& name, const std::vector<const Type*>& arguments) {
        ++calls;
        const auto* classType = registerClass(runtime, name);
        BOOST_REQUIRE(runtime.registerNativeClassConstructor(classType->getId(), {
            .parameters = {{arguments[0]->getId(), "value", ""}},
            .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); },
            .documentation = ""
        }).isValid());
    };
    BOOST_TEST(!runtime.registerNativeParameterizedConstructor("", 1, initializer));
    BOOST_TEST(!runtime.registerNativeParameterizedConstructor("Create", 0, initializer));
    BOOST_TEST(!runtime.registerNativeParameterizedConstructor("Create", 1, {}));
    BOOST_TEST(!runtime.registerNativeParameterizedConstructor("int", 1, initializer));
    BOOST_REQUIRE(runtime.registerNativeParameterizedConstructor("Create", 1, initializer));
    BOOST_TEST(!runtime.registerNativeParameterizedConstructor("Create", 1, initializer));
    BOOST_TEST(runtime.registerNativeClassConstructor(registerClass(runtime, "Create")->getId(), {
        .parameters = {},
        .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); },
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(!runtime.registerParameterizedType("Create", 1, [](Runtime* owningRuntime, TypeId id, const auto&) {
        return std::make_unique<ClassType>(owningRuntime, id, "Collision", ClassMode::Closed);
    }));
    BOOST_TEST(!runtime.getTypeManager().getParameterizedConstructorArgumentCount("Missing").has_value());
    BOOST_REQUIRE(runtime.getTypeManager().getParameterizedConstructorArgumentCount("Create").has_value());
    BOOST_TEST(*runtime.getTypeManager().getParameterizedConstructorArgumentCount("Create") == 1u);
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorName("Create", {runtime.getIntegerType()}) == "Create<int>");
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorName("Create", {runtime.getIntegerType()}) == "Create<int>");
    BOOST_TEST(calls == 1u);
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorName("Create", {other.getIntegerType()}).empty());
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorName("Create", {}).empty());
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorName("Create", {runtime.getVoidType()}).empty());
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorName("Create", {nullptr}).empty());
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorName("Missing", {runtime.getIntegerType()}).empty());
    BOOST_TEST(calls == 1u);
    const auto id = compileConstruction(runtime, "return new Create<int> 42");
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    result.freeObjectValue();
    BOOST_TEST(calls == 1u);
}

BOOST_AUTO_TEST_CASE(failed_parameterized_initialization_is_not_cached_as_success) {
    Runtime runtime;
    auto attempts = 0;
    BOOST_REQUIRE(runtime.registerNativeParameterizedConstructor(
        "Create", 1,
        [&](const NomadString& name, const std::vector<const Type*>&) {
            if (attempts++ == 0) {
                BOOST_REQUIRE(runtime.registerNativeClassConstructor(registerClass(runtime, name)->getId(), {
                    .parameters = {},
                    .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ConstructedObject); },
                    .documentation = ""
                }).isValid());
            }
            throw NomadException("Initialization failed");
        }
    ));
    for (auto attempt = 0; attempt < 2; ++attempt) {
        BOOST_CHECK_THROW(
            static_cast<void>(runtime.getTypeManager().getParameterizedConstructorName("Create", {runtime.getIntegerType()})),
            NomadException
        );
    }
    BOOST_TEST(attempts == 2);
}

BOOST_AUTO_TEST_SUITE_END()
