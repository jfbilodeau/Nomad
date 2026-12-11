// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>

#include <nomad/compiler/Compiler.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/OpCode.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/scope_exit.hpp>
#include <boost/test/unit_test.hpp>

#include <cmath>
#include <string>
#include <type_traits>
#include <vector>

using namespace nomad;
using namespace nomad::test;

static_assert(std::is_same_v<decltype(OpCodeDefinition{}.id), OpCodeId>);
static_assert(!std::is_convertible_v<NomadId, OpCodeId>);
static_assert(!std::is_convertible_v<OpCodeId, NomadId>);
static_assert(!std::is_convertible_v<OpCodeId, CallableId>);
static_assert(!std::is_convertible_v<OpCodeId, MemberVariableId>);
static_assert(!std::is_convertible_v<OpCodeId, IndexerId>);

namespace {

// Executes `lhs op rhs` with operands passed as function parameters so the compiler cannot fold the expression.
FunctionOutcome runWithParameters(
    const std::string& typeName,
    const std::string& op,
    const RuntimeValue& lhs,
    const RuntimeValue& rhs
) {
    LanguageTestFixture fixture;
    fixture.addFunction("main", "params lhs:" + typeName + " rhs:" + typeName + "\nreturn lhs " + op + " rhs");

    if (!fixture.compile()) {
        FunctionOutcome outcome;
        outcome.diagnostics = fixture.getDiagnostics();

        return outcome;
    }

    return fixture.execute("main", {lhs, rhs});
}

} // namespace

BOOST_AUTO_TEST_SUITE(language_operators)

BOOST_AUTO_TEST_CASE(negative_zero_float_literal_keeps_its_sign)
{
    const auto literal = runExpression("-0.0");
    BOOST_REQUIRE(literal.compiled);
    BOOST_TEST(std::signbit(literal.floatValue));
}

BOOST_AUTO_TEST_CASE(opcode_ids_support_registration_lookup_and_catalog_growth)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const InstructionFn callback = [](VirtualMachine* virtualMachine) {
        virtualMachine->setIntegerResult(17);
    };
    const InstructionFn unknownCallback = [](VirtualMachine* virtualMachine) {
        virtualMachine->setIntegerResult(29);
    };
    VirtualMachine virtualMachine(&runtime);
    callback(&virtualMachine);
    BOOST_TEST(virtualMachine.getIntegerResult() == 17);
    unknownCallback(&virtualMachine);
    BOOST_TEST(virtualMachine.getIntegerResult() == 29);
    const auto id = runtime.registerInstruction("test.opcode", callback, "", {Operand::Integer});
    BOOST_REQUIRE(id.isValid());
    BOOST_TEST(runtime.getInstructionId("test.opcode") == id);
    BOOST_TEST(runtime.getInstructionId(callback) == id);
    BOOST_TEST(runtime.getInstructionFn(id) == callback);
    BOOST_TEST(runtime.getInstructionName(id) == "test.opcode");
    BOOST_REQUIRE(runtime.getInstructionOperands(id).size() == 1u);
    BOOST_TEST((runtime.getInstructionOperands(id).front() == Operand::Integer));
    BOOST_TEST(runtime.getInstructionId("test.missing") == OpCodeId::INVALID);
    BOOST_TEST(runtime.getInstructionId(unknownCallback) == OpCodeId::INVALID);
    BOOST_TEST(runtime.registerInstruction("test.opcode", unknownCallback, "", {}) == id);
    BOOST_TEST(runtime.getInstructionFn(id) == callback);

    for (auto index = 0; index < 64; ++index) {
        BOOST_REQUIRE(runtime.registerInstruction("test.extra" + std::to_string(index),
            unknownCallback, "", {}).isValid());
    }
    BOOST_TEST(runtime.getInstructionId("test.opcode") == id);
    BOOST_TEST(runtime.getInstructionId(callback) == id);
    BOOST_TEST(runtime.getInstructionFn(id) == callback);

    auto compiler = runtime.createCompiler();
    const auto position = compiler->addOpCode(id);
    BOOST_TEST(runtime.getInstructions()[position].fn == callback);
    const auto stopId = runtime.getInstructionId(OpCodes::op_stop);
    BOOST_REQUIRE(stopId.isValid());
    compiler->setOpCode(position, stopId);
    BOOST_TEST(runtime.getInstructions()[position].fn == runtime.getInstructionFn(stopId));
    BOOST_TEST(compiler->getUnaryOperatorOpCodeId(UnaryOperator::Minus, runtime.getIntegerType()) ==
        runtime.getInstructionId(OpCodes::op_integer_negate));
    BOOST_TEST(compiler->getBinaryOperatorOpCodeId(BinaryOperator::Plus,
        runtime.getIntegerType(), runtime.getIntegerType()) == runtime.getInstructionId(OpCodes::op_integer_add));
    BOOST_TEST(runtime.getUnaryOperatorOpCodeId(UnaryOperator::Unknown, runtime.getIntegerType()).isInvalid());
    BOOST_TEST(runtime.getBinaryOperatorOpCodeId(BinaryOperator::Plus, nullptr, runtime.getIntegerType()).isInvalid());
    BOOST_TEST(runtime.getBinaryOperatorOpCodeId(BinaryOperator::Unknown,
        runtime.getIntegerType(), runtime.getIntegerType()).isInvalid());
}

BOOST_AUTO_TEST_CASE(binary_operands_evaluate_left_first_in_compiled_and_interpreted_expressions)
{
    const std::vector<std::pair<NomadString, NomadString>> cases{
        {"(test.left) - (test.right)", "5"},
        {"(leftScript) - (rightScript)", "5"},
        {"test.leftValue - test.rightValue", "5"},
        {"(test.left) / (test.right)", "2"},
        {"(test.left) > (test.right)", "true"},
        {"((test.left) - (test.right)) * (test.right)", "15"},
    };
    for (const auto& [expression, expected] : cases) {
        BOOST_TEST_CONTEXT(expression) {
            LanguageTestFixture fixture;
            auto& runtime = fixture.getRuntime();
            std::vector<NomadInteger> order;
            runtime.registerNativeFunction("test.left", [&](VirtualMachine* machine) {
                order.push_back(1);
                machine->setIntegerResult(8);
            }, {}, runtime.getIntegerType(), NomadDoc("Left operand"));
            runtime.registerNativeFunction("test.right", [&](VirtualMachine* machine) {
                order.push_back(2);
                machine->setIntegerResult(3);
            }, {}, runtime.getIntegerType(), NomadDoc("Right operand"));
            runtime.registerDynamicVariable("test.leftValue", {},
                [&](VirtualMachine*, RuntimeValue& value) {
                    order.push_back(1);
                    value.setIntegerValue(8);
                }, runtime.getIntegerType(), NomadDoc("Left value"));
            runtime.registerDynamicVariable("test.rightValue", {},
                [&](VirtualMachine*, RuntimeValue& value) {
                    order.push_back(2);
                    value.setIntegerValue(3);
                }, runtime.getIntegerType(), NomadDoc("Right value"));
            fixture.addFunction("leftScript", "return test.left");
            fixture.addFunction("rightScript", "return test.right");
            fixture.addFunction("main", "return " + expression);
            fixture.addFunction("formatted", "return $\"value={" + expression + "}\"");
            BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
            const std::vector<NomadInteger> expectedOrder = expression.starts_with("((")
                ? std::vector<NomadInteger>{1, 2, 2} : std::vector<NomadInteger>{1, 2};
            for (const auto* function : {"main", "formatted"}) {
                order.clear();
                const auto outcome = fixture.execute(function);
                BOOST_REQUIRE(!outcome.fault.has_value());
                BOOST_TEST(outcome.text == (NomadString{function} == "main" ? expected : "value=" + expected));
                BOOST_TEST(order == expectedOrder, boost::test_tools::per_element());
            }
            order.clear();
            auto machine = runtime.createVirtualMachine();
            const Interpreter contextEvaluator(*machine);
            InterpreterContext context(contextEvaluator);
            BOOST_REQUIRE(context.getInterpreter().execute(expression, context));
            BOOST_TEST(context.getResult()->getType()->toString(context.getResult()->getStorage().data()) == expected);
            BOOST_TEST(order == expectedOrder, boost::test_tools::per_element());
        }
    }
}

BOOST_AUTO_TEST_CASE(string_operands_evaluate_left_first_and_snapshot_before_right_side_effects)
{
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    for (const auto* operation : {"==", "!="}) {
        BOOST_TEST_CONTEXT(operation) {
            LanguageTestFixture fixture;
            auto& runtime = fixture.getRuntime();
            std::vector<NomadInteger> order;
            runtime.registerNativeFunction("test.leftText", [&](VirtualMachine* machine) {
                order.push_back(1);
                machine->setStringResult("before");
            }, {}, runtime.getStringType(), NomadDoc("Left string"));
            runtime.registerNativeFunction("test.rightText", [&](VirtualMachine* machine) {
                order.push_back(2);
                machine->setStringResult("before");
            }, {}, runtime.getStringType(), NomadDoc("Right string"));
            runtime.registerNativeFunction("test.replaceLocal", [&](VirtualMachine* machine) {
                auto previous = machine->getFunctionVariableValue(VariableId{0});
                runtime.getStringType()->freeValue(&previous);
                RuntimeValue replacement;
                replacement.setStringValue("after");
                machine->setFunctionVariableValue(VariableId{0}, replacement);
                machine->setStringResult("before");
            }, {}, runtime.getStringType(), NomadDoc("Replace the left local"));
            const auto expression = NomadString{"(test.leftText) "} + operation + " (test.rightText)";
            fixture.addFunction("main", "return " + expression);
            fixture.addFunction("snapshot", NomadString{"text = \"before\"\nreturn text "} +
                operation + " (test.replaceLocal)");
            BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
            const auto expected = NomadString{operation} == "==";
            const auto outcome = fixture.execute("main");
            BOOST_REQUIRE(!outcome.fault.has_value());
            BOOST_TEST(outcome.booleanValue == expected);
            const std::vector<NomadInteger> expectedOrder{1, 2};
            BOOST_TEST(order == expectedOrder, boost::test_tools::per_element());
            const auto snapshot = fixture.execute("snapshot");
            BOOST_REQUIRE(!snapshot.fault.has_value());
            BOOST_TEST(snapshot.booleanValue == expected);
            order.clear();
            auto machine = runtime.createVirtualMachine();
            const Interpreter contextEvaluator(*machine);
            InterpreterContext context(contextEvaluator);
            BOOST_REQUIRE(context.getInterpreter().execute(expression, context));
            BOOST_TEST(context.getResult()->getValue().getBooleanValue() == expected);
            BOOST_TEST(order == expectedOrder, boost::test_tools::per_element());
        }
    }
}

BOOST_AUTO_TEST_CASE(string_equality_with_parameters)
{
    RuntimeValue same;
    same.setStringValue("same");
    RuntimeValue other;
    other.setStringValue("other");

    const auto equal = runWithParameters("string", "==", same, same);
    BOOST_REQUIRE_MESSAGE(equal.compiled, equal.diagnostics);
    BOOST_TEST(equal.booleanValue == true);

    const auto notEqual = runWithParameters("string", "!=", same, other);
    BOOST_REQUIRE_MESSAGE(notEqual.compiled, notEqual.diagnostics);
    BOOST_TEST(notEqual.booleanValue == true);

    same.freeObjectValue();
    other.freeObjectValue();
}

BOOST_AUTO_TEST_CASE(compiled_instructions_match_registered_operands)
{
    LanguageTestFixture fixture;
    // Non-terminal right operands are compiled into `i`, which emits `op_copy_r_to_i`.
    fixture.addFunction(
        "main",
        "params a:bool b:bool c:int d:int\n"
        "flag = true == (a && b)\n"
        "total = c + (c * d)\n"
        "if flag\n"
        "    return total\n"
        "end\n"
        "return d"
    );

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    const auto& runtime = fixture.getRuntime();
    const auto& instructions = runtime.getInstructions();
    const auto copyResultId = runtime.getInstructionId(OpCodes::op_copy_r_to_i);
    auto copyResultCount = 0;

    // Walking the stream by registered operand counts must land on an opcode after every instruction's operands.
    NomadIndex index = 0;
    while (index < instructions.size()) {
        const auto instructionId = runtime.getInstructionId(instructions[index].fn);
        BOOST_REQUIRE_MESSAGE(instructionId.isValid(), "No opcode at index " << index);

        if (instructionId == copyResultId) {
            copyResultCount++;
        }

        const auto operandCount = runtime.getInstructionOperands(instructionId).size();

        for (NomadIndex operand = 1; operand <= operandCount; ++operand) {
            BOOST_REQUIRE(index + operand < instructions.size());
            BOOST_TEST_CONTEXT(runtime.getInstructionName(instructionId) << " at " << index) {
                BOOST_TEST(runtime.getInstructionId(instructions[index + operand].fn).isInvalid());
            }
        }

        index += 1 + operandCount;
    }

    BOOST_TEST(copyResultCount >= 2);
}

BOOST_AUTO_TEST_CASE(invalid_operand_types_are_rejected)
{
    const std::vector<std::string> expressions = {
        // Modulo and bitwise are integer only.
        "7.0 % 2.0",
        "6.0 & 3.0",
        "6.0 | 3.0",
        "6.0 ^ 3.0",
        "true & false",
        "true | false",
        "true ^ false",
        // Arithmetic is numeric only.
        "true + false",
        "true - false",
        "true * false",
        "true / false",
        "\"a\" + \"b\"",
        "\"a\" - \"b\"",
        "\"a\" * \"b\"",
        // Strings only support equality.
        "\"a\" < \"b\"",
        "\"a\" >= \"b\"",
        "\"a\" == 1",
        "1 != \"a\"",
        // Ordering is numeric only.
        "true < false",
        "true >= false",
        // Logical operators are boolean only.
        "1 && 0",
        "1 || 0",
        "1.0 && 0.0",
        "\"a\" && \"b\"",
        // Mixed operand types.
        "1 + 1.0",
        "1.0 * 2",
        "1 == 1.0",
        "1 < 1.0",
        "true == 1",
        "1 & true",
        // Unary operators.
        "!1",
        "!1.0",
        "!\"text\"",
        "-true",
        "-\"text\"",
        "sin 1",
        "cos true",
        "tan \"text\"",
    };

    for (const auto& expression: expressions) {
        BOOST_TEST_CONTEXT(expression) {
            BOOST_TEST(!compileErrors("return " + expression).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(invalid_operand_types_are_rejected_for_variables)
{
    const std::vector<std::string> sources = {
        "a = 1\nb = 1.0\nreturn a + b",
        "a = 1.0\nb = 2.0\nreturn a % b",
        "a = true\nb = false\nreturn a + b",
        "a = \"x\"\nb = \"y\"\nreturn a + b",
        "a = 1\nreturn !a",
        "a = true\nreturn -a",
    };

    for (const auto& source: sources) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(source).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(malformed_expressions_are_rejected)
{
    const std::vector<std::string> sources = {
        "return 1 +",
        "return * 2",
        "return (1 + 2",
        "return 1 + 2)",
        "return ()",
        "return 1 2",
        "return 1 * * 2",
        "a =",
        "= 1",
        "return 1 == == 1",
    };

    for (const auto& source: sources) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(source).empty());
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
