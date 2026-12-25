// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace nomad;
using namespace nomad::test;

BOOST_AUTO_TEST_SUITE(language_types)

BOOST_AUTO_TEST_CASE(type_lookup_uses_strong_ids)
{
    static_assert(std::is_same_v<
        decltype(std::declval<const Runtime&>().getTypeId("int")), TypeId
    >);
    static_assert(!std::is_convertible_v<NomadId, TypeId>);
    static_assert(!std::is_convertible_v<TypeId, NomadId>);
    static_assert(!std::is_invocable_v<decltype(&Runtime::getType), const Runtime&, NomadId>);
    static_assert(std::is_same_v<decltype(DelegateParameter{}.typeId), TypeId>);

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto integerId = runtime.getIntegerType()->getId();
    BOOST_REQUIRE(integerId.id != NOMAD_INVALID_ID);
    const auto integerType = runtime.getType(integerId);
    BOOST_REQUIRE(integerType.has_value());
    BOOST_TEST(*integerType == runtime.getIntegerType());
    BOOST_TEST(runtime.getTypeId("MissingType").id == NOMAD_INVALID_ID);
    BOOST_TEST(!runtime.getType(TypeId{}).has_value());
    BOOST_TEST(!runtime.getType(TypeId{-2}).has_value());
    BOOST_TEST(!runtime.getType(TypeId{NOMAD_ID_MAX}).has_value());
    BOOST_TEST(!runtime.getType(TypeId{NOMAD_ID_MAX - 1}).has_value());

    const auto eventId = runtime.registerDelegate(
        "typedEvent", {{"value", integerId, "int"}}
    );
    BOOST_REQUIRE(eventId.isValid());
    const auto* event = runtime.getDelegateDefinition(eventId);
    BOOST_REQUIRE(event != nullptr);
    BOOST_REQUIRE(event->parameters.size() == 1);
    BOOST_TEST(event->parameters.front().typeId.id == integerId.id);
    BOOST_TEST(*runtime.getType(event->parameters.front().typeId) == runtime.getIntegerType());

    BOOST_REQUIRE(runtime.registerClass("AddedType", ClassMode::Closed).isValid());
    BOOST_TEST(*runtime.getType(integerId) == runtime.getIntegerType());
    const auto addedId = runtime.getTypeId("AddedType");
    BOOST_TEST(addedId.id != integerId.id);
    BOOST_TEST(*runtime.getType(addedId) == runtime.getTypeByName("AddedType"));
}

BOOST_AUTO_TEST_CASE(fixed_type_getters_preserve_per_runtime_identity_through_registration)
{
    constexpr auto getters = std::array{
        &Runtime::getVoidType, &Runtime::getBooleanType, &Runtime::getIntegerType, &Runtime::getFloatType,
        &Runtime::getStringType, &Runtime::getFileNameType, &Runtime::getFunctionNameType,
        &Runtime::getLineNumberType
    };
    const auto names = std::array{
        VOID_TYPE_NAME, BOOLEAN_TYPE_NAME, INTEGER_TYPE_NAME, FLOAT_TYPE_NAME, STRING_TYPE_NAME,
        FILE_NAME_TYPE_NAME, FUNCTION_NAME_TYPE_NAME, FUNCTION_LINE_NUMBER_TYPE_NAME
    };
    const auto firstRuntimeOwner = Runtime::create();
    auto& firstRuntime = *firstRuntimeOwner;
    const auto secondRuntimeOwner = Runtime::create();
    auto& secondRuntime = *secondRuntimeOwner;
    std::array<const Type*, getters.size()> original{};
    for (auto index = NomadIndex{0}; index < getters.size(); ++index) {
        const auto* first = (firstRuntime.*getters[index])();
        const auto* second = (secondRuntime.*getters[index])();
        BOOST_REQUIRE(first != nullptr);
        BOOST_REQUIRE(second != nullptr);
        original[index] = first;
        BOOST_TEST(first != second);
        BOOST_TEST(first->getRuntime() == &firstRuntime);
        BOOST_TEST(second->getRuntime() == &secondRuntime);
        BOOST_TEST(first->getTypeName() == names[index]);
        BOOST_TEST(second->getTypeName() == names[index]);
        BOOST_TEST(firstRuntime.getTypeByName(names[index]) == first);
        BOOST_TEST(secondRuntime.getTypeByName(names[index]) == second);
        BOOST_TEST(firstRuntime.getType(first->getId()).value() == first);
        BOOST_TEST(secondRuntime.getType(second->getId()).value() == second);
    }

    for (auto index = NomadIndex{0}; index < 64; ++index) {
        BOOST_REQUIRE(firstRuntime.registerClass(
            "views.Added" + std::to_string(index),
            ClassMode::Closed
        ).isValid());
    }

    BOOST_REQUIRE(firstRuntime.registerHub("views", HubMode::Opened).isValid());
    BOOST_REQUIRE(firstRuntime.getTypeManager().getCallbackType({original[2]}, original[0]) != nullptr);
    for (auto index = NomadIndex{0}; index < getters.size(); ++index) {
        const auto* first = (firstRuntime.*getters[index])();
        const auto* second = (secondRuntime.*getters[index])();
        BOOST_REQUIRE(first != nullptr);
        BOOST_REQUIRE(second != nullptr);
        BOOST_TEST(first == original[index]);
        BOOST_TEST(firstRuntime.getTypeByName(names[index]) == original[index]);
        BOOST_TEST(firstRuntime.getType(original[index]->getId()).value() == original[index]);
        BOOST_TEST(secondRuntime.getTypeByName(names[index]) == second);
        BOOST_TEST(second->getRuntime() == &secondRuntime);
    }
}

BOOST_AUTO_TEST_CASE(types_report_their_runtime_storage_category)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const EnumType enumType(&runtime, TypeId::INVALID, "State", {{"idle", 1}});

    BOOST_TEST(static_cast<int>(runtime.getVoidType()->getStorage()) == static_cast<int>(TypeStorage::None));
    BOOST_TEST(static_cast<int>(runtime.getIntegerType()->getStorage()) == static_cast<int>(TypeStorage::Value));
    BOOST_TEST(static_cast<int>(runtime.getFloatType()->getStorage()) == static_cast<int>(TypeStorage::Value));
    BOOST_TEST(static_cast<int>(runtime.getBooleanType()->getStorage()) == static_cast<int>(TypeStorage::Value));
    BOOST_TEST(static_cast<int>(enumType.getStorage()) == static_cast<int>(TypeStorage::Value));
    BOOST_TEST(static_cast<int>(runtime.getStringType()->getStorage()) == static_cast<int>(TypeStorage::Object));
}

BOOST_AUTO_TEST_CASE(types_report_their_size_in_runtime_value_slots)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    BOOST_REQUIRE(runtime.createEnum("State", {{"idle", 1}}).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().getCallbackType(
        {runtime.getIntegerType(), runtime.getFloatType()}, runtime.getVoidType()
    ) != nullptr);

    auto types = std::vector<const Type*>{};
    runtime.getTypes(types);
    BOOST_REQUIRE(!types.empty());
    BOOST_TEST(runtime.getVoidType()->getSize() == 0u);

    for (const auto* type : types) {
        BOOST_TEST_CONTEXT(type->getTypeName()) {
            const auto expectedSize = type == runtime.getVoidType() ? NomadIndex{0} : NomadIndex{1};
            BOOST_TEST(type->getSize() == expectedSize);
        }
    }
}

BOOST_AUTO_TEST_CASE(class_value_size_is_independent_of_its_field_count)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto typeId = runtime.registerClass("Point", ClassMode::Closed);
    BOOST_REQUIRE(typeId.isValid());
    const auto* type = runtime.getType(typeId).value();
    BOOST_TEST(type->getSize() == 1u);
    BOOST_TEST(type->asClassType()->getVariableCount() == 0u);

    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(typeId, "x", runtime.getFloatType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(typeId, "y", runtime.getFloatType()).isValid());
    BOOST_TEST(type->asClassType()->getVariableCount() == 2u);
    BOOST_TEST(type->getSize() == 1u);
}

BOOST_AUTO_TEST_CASE(compiled_variables_cannot_change_type)
{
    const std::vector<std::string> sources = {
        "value = 10\nvalue = 1.0",
        "value = 10\nvalue = \"text\"",
        "value = 10\nvalue = true",
        "value = 1.0\nvalue = 1",
        "value = \"text\"\nvalue = 1",
        "value = true\nvalue = 0",
        "global.typed = 10\nglobal.typed = \"text\"",
    };

    for (const auto& source: sources) {
        BOOST_TEST_CONTEXT(source) {
            const auto errors = compileErrors(source);

            BOOST_TEST(!errors.empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(unknown_identifier_is_rejected)
{
    const auto errors = compileErrors("return missing");

    BOOST_TEST(errors.find("Unknown identifier") != std::string::npos, errors);
}

BOOST_AUTO_TEST_CASE(implicit_conversions_are_rejected)
{
    const std::vector<std::string> expressions = {
        "1.2 + 3",
        "3 + 1.2",
        "10 > \"20\"",
        "true == 1",
        "1 == 1.0",
        "\"a\" + 1",
        "true + 1",
    };

    for (const auto& expression: expressions) {
        BOOST_TEST_CONTEXT(expression) {
            BOOST_TEST(!compileErrors("return " + expression).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(if_condition_is_not_converted_to_bool)
{
    for (const auto* condition: {"1", "0", "1.0", "\"true\""}) {
        BOOST_TEST_CONTEXT(condition) {
            const auto errors = compileErrors(std::string("if ") + condition + "\n    a = 1\nend");

            BOOST_TEST(errors.find("must be a boolean") != std::string::npos, errors);
        }
    }
}

BOOST_AUTO_TEST_CASE(conversion_nativeFunctions_reject_wrong_argument_types)
{
    BOOST_TEST(!compileErrors("return toFloat 1.0").empty());
    BOOST_TEST(!compileErrors("return toInt 1").empty());
    BOOST_TEST(!compileErrors("return toInt true").empty());
}

BOOST_AUTO_TEST_CASE(enums_assign_sequential_values_starting_at_one)
{
    LanguageTestFixture fixture;
    fixture.addFunction(
        "main",
        "enum State\n"
        "    idle\n"
        "    walking\n"
        "    jumping\n"
        "end\n"
        "return State.walking"
    );

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    const auto* stateType = fixture.getRuntime().getTypeByName("State")->asEnum();
    BOOST_REQUIRE(stateType != nullptr);
    BOOST_TEST(stateType->getValueCount() == 3U);
    BOOST_TEST(stateType->getValue(0).value == 1);
    BOOST_TEST(stateType->getValue(1).value == 2);
    BOOST_TEST(stateType->getValue(2).value == 3);

    const auto outcome = fixture.execute("main");
    BOOST_TEST(outcome.returnTypeName == "State");
    BOOST_TEST(outcome.text == "walking");
}

BOOST_AUTO_TEST_CASE(enum_types_reject_integers_other_enums_and_arithmetic)
{
    const NomadString declarations =
        "enum State\n"
        "    idle\n"
        "    walking\n"
        "end\n"
        "enum Direction\n"
        "    left\n"
        "    right\n"
        "end\n";
    const std::vector<NomadString> statements = {
        "state = State.idle\nstate = 1",
        "state = State.idle\nstate = Direction.left",
        "return State.idle == 1",
        "return State.idle == Direction.left",
        "return State.idle + State.walking",
        "return toInt State.idle",
    };

    for (const auto& statement: statements) {
        BOOST_TEST_CONTEXT(statement) {
            BOOST_TEST(!compileErrors(declarations + statement).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(numbered_enums_preserve_exact_values_and_infer_successors)
{
    LanguageTestFixture fixture;
    fixture.addFunction(
        "main",
        "enum State\n"
        "    idle\n"
        "    ## Moves forward.\n"
        "    walking = 0x11\n"
        "    running\n"
        "    backwards = -3\n"
        "    stillBackwards\n"
        "    zero = 0\n"
        "    minimum = -9223372036854775808\n"
        "    afterMinimum\n"
        "    maximum = 9223372036854775807\n"
        "end\n"
        "return State.maximum"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto* stateType = fixture.getRuntime().getTypeByName("State")->asEnum();
    BOOST_REQUIRE(stateType != nullptr);
    const std::vector<NomadInteger> expected{
        1, 17, 18, -3, -2, 0,
        std::numeric_limits<NomadInteger>::min(),
        std::numeric_limits<NomadInteger>::min() + 1,
        std::numeric_limits<NomadInteger>::max()
    };
    BOOST_REQUIRE(stateType->getValueCount() == expected.size());
    for (auto index = NomadIndex{0}; index < expected.size(); ++index) {
        BOOST_TEST(stateType->getValue(index).value == expected[index]);
    }

    BOOST_TEST(stateType->getValue(1).doc == "Moves forward.");
    const auto outcome = fixture.execute("main");
    BOOST_TEST(outcome.returnTypeName == "State");
    BOOST_TEST(outcome.text == "maximum");
}

BOOST_AUTO_TEST_CASE(enum_defaults_use_one_even_without_a_matching_named_value)
{
    SystemLanguageTestFixture fixture;
    fixture.addFunction(
        "defaults",
        "enum State\nonly = 17\nend\n"
        "class Holder\nstate:State\nend\n"
        "struct Inner\nstate:State\nend\n"
        "struct Outer\ninner:Inner\nend\n"
        "fun classDefault\nholder = new Holder\nreturn holder.state\nend\n"
        "fun structDefault\nvalue = new Inner\nreturn value.state\nend\n"
        "fun nestedDefault\nvalue = new Outer\nreturn value.inner.state\nend\n"
        "fun arrayDefault\nvalues = new State[2]\nreturn values[1]\nend\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    runtime.initializeScripts();
    const auto* stateType = runtime.getTypeByName("State");
    RuntimeValue value;
    stateType->initValue(&value);
    BOOST_TEST(value.getIntegerValue() == 1);
    const Interpreter interpreter(fixture.getVirtualMachine());
    for (const auto* name : {"classDefault", "structDefault", "nestedDefault", "arrayDefault"}) {
        BOOST_TEST_CONTEXT(name) {
            const auto result = interpreter.runFunction(runtime.getScriptFunctionId(name), {});
            BOOST_TEST(result.getType() == stateType);
            BOOST_TEST(result.getValue().getIntegerValue() == 1);
        }
    }
}

BOOST_AUTO_TEST_CASE(enum_type_diagnostics_include_the_enum_name)
{
    const NomadString declaration =
        "enum State\n"
        "    idle\n"
        "    walking\n"
        "end\n";

    const auto argumentErrors = compileErrors(declaration + "return toFloat State.idle");
    BOOST_TEST(
        argumentErrors.find("No overload of 'toFloat' accepts arguments (enum State)") != NomadString::npos,
        argumentErrors
    );

    const auto operatorErrors = compileErrors(declaration + "return 1 == State.idle");
    BOOST_TEST(
        operatorErrors.find("Invalid binary operator '==' for int and enum State") != NomadString::npos,
        operatorErrors
    );

    const auto assignmentErrors = compileErrors(declaration + "state = State.idle\nstate = 1");
    BOOST_TEST(
        assignmentErrors.find("value of type 'int' to variable 'state' of type 'enum State'") != NomadString::npos,
        assignmentErrors
    );
}

BOOST_AUTO_TEST_CASE(invalid_enum_declarations_are_rejected)
{
    const std::vector<std::pair<NomadString, NomadString>> cases = {
        {"enum Empty\nend", "must declare at least one value"},
        {"enum MissingEnd\n    value", "expected 'end'"},
        {"enum Duplicate\n    value\n    value\nend", "already contains value"},
        {"enum Extra token\n    value\nend", "Unexpected token after enum name"},
        {"enum ValueExtra\n    value extra\nend", "Unexpected token after enum value"},
        {"enum SameNumbers\n    first = 1\n    second = 1\nend", "assigns value 1 more than once"},
        {"enum SameInferredNumber\n    first = 1\n    second = 0\n    third\nend", "assigns value 1 more than once"},
        {
            "enum TooLarge\n    first = 9223372036854775807\n    second\nend",
            "exceeds the int range"
        },
        {"enum int\n    value\nend", "already defined"},
        {"enum enum\n    value\nend", "already defined"},
        {
            "enum DuplicateType\n    first\nend\n"
            "enum DuplicateType\n    second\nend",
            "already defined"
        },
    };

    for (const auto& [source, fragment]: cases) {
        BOOST_TEST_CONTEXT(source) {
            const auto errors = compileErrors(source);
            BOOST_TEST(errors.find(fragment) != NomadString::npos, errors);
        }
    }
}

BOOST_AUTO_TEST_CASE(enum_numbering_rejects_non_integer_literals_and_out_of_range_numbers)
{
    for (const auto* initializer : {
        "", "1.5", "true", "\"one\"", "missing", "1 + 2",
        "9223372036854775808", "-9223372036854775809"
    }) {
        BOOST_TEST_CONTEXT(initializer) {
            BOOST_TEST(!compileErrors(
                NomadString{"enum State\nvalue = "} + initializer + "\nend"
            ).empty());
        }
    }

    BOOST_TEST(compileErrors(
        "enum State\nmaximum = 9223372036854775807\nminimum = -9223372036854775808\nend"
    ).empty());
}

BOOST_AUTO_TEST_CASE(invalid_constants_are_rejected)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"const A = 1\nconst A = 2", "already defined"},
        {"const A = 1\nA = 2", ""},
        {"const pi = 3.0", ""},
        {"const A = missing", "Unknown constant"},
        {"const A =", ""},
        {"const = 1", ""},
        {"const A = 1 + 1.0", ""},
        {"x = 1\nconst A = x", ""},
    };

    for (const auto& [source, fragment]: cases) {
        BOOST_TEST_CONTEXT(source) {
            const auto errors = compileErrors(source);

            BOOST_TEST(!errors.empty());
            BOOST_TEST(errors.find(fragment) != std::string::npos, errors);
        }
    }
}

BOOST_AUTO_TEST_CASE(context_variables_reject_conflicting_types_across_functions)
{
    LanguageTestFixture fixture;
    fixture.addFunction("first", "global.shared = 1");
    fixture.addFunction("second", "global.shared = \"text\"");

    BOOST_TEST(!fixture.compile());
}

BOOST_AUTO_TEST_CASE(interpreter_locals_can_change_type)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);

    BOOST_REQUIRE(interpreter.getInterpreter().execute("value = 10", interpreter));
    BOOST_TEST(interpreter.getVariableType("value") == runtime.getIntegerType());

    BOOST_REQUIRE_MESSAGE(
        interpreter.getInterpreter().execute("value = \"text\"", interpreter),
        (interpreter.getFirstError() ? interpreter.getFirstError()->message : NomadString{})
    );
    BOOST_TEST(interpreter.getVariableType("value") == runtime.getStringType());
    BOOST_TEST(NomadString(interpreter.getVariableValue("value")->getStringValue()) == "text");

    BOOST_REQUIRE(interpreter.getInterpreter().execute("value = 1.5", interpreter));
    BOOST_TEST(interpreter.getVariableType("value") == runtime.getFloatType());
}

BOOST_AUTO_TEST_CASE(interpreter_context_variables_keep_their_type)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);

    BOOST_REQUIRE(interpreter.getInterpreter().execute("global.interpreterTyped = 10", interpreter));
    BOOST_TEST(!interpreter.getInterpreter().execute("global.interpreterTyped = \"text\"", interpreter));
    BOOST_TEST(interpreter.hasError());
}

BOOST_AUTO_TEST_CASE(array_rank_annotations_and_construction_reuse_existing_array_types) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "fun sum values:int[]\n"
        "total = 0\nfor value in values\ntotal = total + value\nend\nreturn total\nend\n"
        "fun starred values:int[*]\nreturn sum values\nend\n"
        "fun gridValue values:string[* *]\nreturn values[1 2]\nend\n"
        "fun volumeValue values:float[* * *]\nreturn values[1 2 3]\nend\n"
        "numbers = new int[3]\nnumbers[1] = 42\n"
        "grid = new string[2 3]\ngrid[1 2] = \"array\"\n"
        "volume = new float[2 3 4]\nvolume[1 2 3] = 1.5\n"
        "canonical = new Array1<int> 2\ncanonical[0] = 7\n"
        "assert (sum canonical) == 7\n"
        "assert (gridValue grid) == \"array\"\nassert (volumeValue volume) == 1.5\n"
        "return starred numbers\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    auto& runtime = fixture.getRuntime();
    const auto* first = runtime.getScriptFunction(runtime.getScriptFunctionId("sum"))->getParameterType(0);
    const auto* equivalent = runtime.getScriptFunction(runtime.getScriptFunctionId("starred"))->getParameterType(0);
    BOOST_TEST(first == equivalent);
    BOOST_TEST(first == runtime.getTypeByName("Array1<int>"));
    BOOST_TEST(first->getSourceTypeName() == "int[]");
    BOOST_TEST(runtime.getScriptFunction(runtime.getScriptFunctionId("gridValue"))->getParameterType(0)->getSourceTypeName() ==
        "string[* *]");
}

BOOST_AUTO_TEST_CASE(array_rank_syntax_rejects_invalid_markers_dimensions_and_element_types) {
    for (const auto& [source, diagnostic] : std::vector<std::pair<NomadString, NomadString>>{
        {"fun use values:int[2]\nend", "Array annotations require"},
        {"fun use values:int[* * * *]\nend", "Array annotations require"},
        {"values = new int[]", "one to three dimension expressions"},
        {"values = new int[1 2 3 4]", "one to three dimension expressions"},
        {"values = new int[1.5]", "No overload"},
        {"values = new Array<int> 2", "No registered constructor named 'Array'"},
        {
            "fun accept values:int[* *]\nreturn values.count\nend\n"
            "values = new int[3]\naccept values",
            "Expected int[* *] but got int[]"
        },
        {"values = new int[1", "Expected ']'"},
        {"struct Point\nend\nvalues = new Point[2]", "Invalid type argument 'Point'"},
        {"foreign fun use values:int[]\nforeign fun use values:int[*]", "Cannot declare foreign callable 'use'"}
    }) {
        BOOST_TEST_CONTEXT(source) {
            const auto errors = compileErrors(source);
            BOOST_TEST(errors.find(diagnostic) != NomadString::npos, errors);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
