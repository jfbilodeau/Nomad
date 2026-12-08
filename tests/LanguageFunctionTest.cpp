// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>

#include <boost/test/unit_test.hpp>

#include <string>
#include <vector>

using namespace nomad;
using namespace nomad::test;

BOOST_AUTO_TEST_SUITE(language_functions)

BOOST_AUTO_TEST_CASE(function_with_parameters_returns_value)
{
    const auto outcome = runSource(
        "fun add v1:int v2:int\n"
        "    return v1 + v2\n"
        "end\n"
        "return add 10 20"
    );

    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.returnTypeName == "int");
    BOOST_TEST(outcome.integerValue == 30);
}

BOOST_AUTO_TEST_CASE(reserved_stack_slots_count_locals_and_pending_call_arguments)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "fun add v1:int v2:int\n"
        "    return v1\n"
        "end\n"
        "a = 1\n"
        "b = 2\n"
        "c = 3\n"
        "return add 10 20"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    auto& runtime = fixture.getRuntime();
    const auto* main = runtime.getScriptFunction(runtime.getScriptFunctionId("main"));
    // The call pushes its receiver before the arguments.
    BOOST_TEST(main->getReservedStackSlots() == 6);
}

BOOST_AUTO_TEST_CASE(script_frames_fault_before_running_when_reserved_slots_exceed_the_stack)
{
    std::string source;
    for (auto index = 0; index < 16; ++index) {
        source += "v" + std::to_string(index) + " = " + std::to_string(index) + "\n";
    }
    source += "return v0";

    LanguageTestFixture fixture;
    fixture.addFunction("main", source);
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    auto& runtime = fixture.getRuntime();
    const auto functionId = runtime.getScriptFunctionId("main");

    VirtualMachine constrained(&runtime, 8);
    BOOST_CHECK_THROW(constrained.executeFunction(functionId), VirtualMachineException);

    VirtualMachine roomy(&runtime);
    BOOST_CHECK_NO_THROW(roomy.executeFunction(functionId));
}

BOOST_AUTO_TEST_CASE(function_can_be_called_before_its_declaration)
{
    const auto outcome = runSource(
        "total = twice 21\n"
        "return total\n"
        "fun twice value:int\n"
        "    return value * 2\n"
        "end"
    );

    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.integerValue == 42);
}

BOOST_AUTO_TEST_CASE(function_parameters_of_each_type)
{
    const auto outcome = runSource(
        "fun describe count:int ratio:float flag:bool name:string\n"
        "    if flag\n"
        "        return $\"{name}:{count}\"\n"
        "    end\n"
        "    return name\n"
        "end\n"
        "return describe 3 0.5 true \"item\""
    );

    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.text == "item:3");
}

BOOST_AUTO_TEST_CASE(parameters_shadow_global_declarations_without_changing_qualified_lookup)
{
    const auto outcome = runSource(
        "const DEFAULT = 99\n"
        "fun first\nreturn 100\nend\n"
        "hub second\nconst OFFSET = 10\nend\n"
        "fun total first:int second:int DEFAULT:int\n"
        "return first + second + DEFAULT + second.OFFSET\nend\n"
        "return total 3 4 5\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 22);
}

BOOST_AUTO_TEST_CASE(callback_parameters_and_captures_keep_lexical_precedence_over_globals)
{
    const auto outcome = runSource(
        "hub second\nconst OFFSET = 10\nend\n"
        "fun first\nreturn 100\nend\n"
        "delegate Unary value:int return int\n"
        "fun keep operation:Unary\nreturn operation\nend\n"
        "fun captured first:int second:int\n"
        "return keep fun value\nreturn first + second + value\nend\nend\n"
        "fun named\nreturn keep fun second\nreturn second + 1\nend\nend\n"
        "return (Unary.invoke 5 (captured 3 4)) + (Unary.invoke 6 (named))\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 19);
    BOOST_TEST(outcome.leakedStrings == 0);
}

BOOST_AUTO_TEST_CASE(function_arguments_accept_expressions)
{
    const auto outcome = runSource(
        "fun add v1:int v2:int\n"
        "    return v1 + v2\n"
        "end\n"
        "a = 4\n"
        "return add (a * 2) (a - 1)"
    );

    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.integerValue == 11);
}

BOOST_AUTO_TEST_CASE(function_call_result_in_expression)
{
    const auto outcome = runSource(
        "fun three\n"
        "    return 3\n"
        "end\n"
        "return three * 2 + three"
    );

    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.integerValue == 9);
}

BOOST_AUTO_TEST_CASE(nested_function_calls)
{
    const auto outcome = runSource(
        "fun add v1:int v2:int\n"
        "    return v1 + v2\n"
        "end\n"
        "fun square value:int\n"
        "    return value * value\n"
        "end\n"
        "return square (add 1 2)"
    );

    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.integerValue == 9);
}

BOOST_AUTO_TEST_CASE(void_functions)
{
    LanguageTestFixture fixture;
    fixture.addFunction(
        "main",
        "fun noReturn\n"
        "    global.first = 1\n"
        "end\n"
        "fun emptyReturn\n"
        "    global.second = 2\n"
        "    if global.second == 2\n"
        "        return\n"
        "    end\n"
        "    global.second = 3\n"
        "end\n"
        "noReturn\n"
        "emptyReturn\n"
        "return global.first + global.second"
    );

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    const auto outcome = fixture.execute("main");
    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 3);

    BOOST_TEST(fixture.getRuntime().getFunction(fixture.getRuntime().getScriptFunctionId("noReturn"))->getReturnType()->isVoid());
}

BOOST_AUTO_TEST_CASE(void_function_cannot_be_used_as_value)
{
    const auto errors = compileErrors(
        "fun noReturn\n"
        "    a = 1\n"
        "end\n"
        "value = noReturn"
    );

    BOOST_TEST(!errors.empty());
}

BOOST_AUTO_TEST_CASE(function_variables_are_local)
{
    const auto errors = compileErrors(
        "fun setLocal\n"
        "    localValue = 1\n"
        "end\n"
        "setLocal\n"
        "return localValue"
    );

    BOOST_TEST(errors.find("Unknown identifier") != std::string::npos, errors);

    const auto callerErrors = compileErrors(
        "callerValue = 1\n"
        "fun readCaller\n"
        "    return callerValue\n"
        "end"
    );

    BOOST_TEST(!callerErrors.empty());
}

BOOST_AUTO_TEST_CASE(same_local_name_in_different_functions)
{
    const auto outcome = runSource(
        "fun first\n"
        "    value = 1\n"
        "    return value\n"
        "end\n"
        "fun second\n"
        "    value = \"text\"\n"
        "    return value\n"
        "end\n"
        "value = 2.5\n"
        "return $\"{first} {second}\""
    );

    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.text == "1 text");
}

BOOST_AUTO_TEST_CASE(recursion)
{
    const auto outcome = runSource(
        "fun countDown value:int\n"
        "    global.calls = global.calls + 1\n"
        "    if value > 0\n"
        "        countDown (value - 1)\n"
        "    end\n"
        "end\n"
        "global.calls = 0\n"
        "countDown 5\n"
        "return global.calls"
    );

    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 6);
}

BOOST_AUTO_TEST_CASE(recursive_function_with_return_value)
{
    const auto outcome = runSource(
        "fun factorial value:int\n"
        "    if value <= 1\n"
        "        return 1\n"
        "    end\n"
        "    return value * (factorial (value - 1))\n"
        "end\n"
        "return factorial 5"
    );

    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.integerValue == 120);
}

BOOST_AUTO_TEST_CASE(function_parameters)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main", "params count:int ratio:float flag:bool name:string\nreturn $\"{name} {count} {flag}\"");

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    RuntimeValue name(NomadString("n"));

    const auto outcome = fixture.execute(
        "main",
        {RuntimeValue(NomadInteger{4}), RuntimeValue(NomadFloat{0.5f}), RuntimeValue(true), name}
    );

    // The virtual machine borrows its arguments; the caller keeps ownership.
    name.freeObjectValue();

    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.text.find("n 4") == 0u, outcome.text);
}

BOOST_AUTO_TEST_CASE(functions_call_other_functions)
{
    LanguageTestFixture fixture;
    fixture.addFunction("helper", "params value:int\nreturn value + 1");
    fixture.addFunction("main", "return helper 41");

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 42);
}

BOOST_AUTO_TEST_CASE(dotted_function_names_can_be_called)
{
    LanguageTestFixture fixture;
    fixture.addFunction("entities.player.speed", "return 7");
    fixture.addFunction("main", "return entities.player.speed * 2");

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 14);
}

BOOST_AUTO_TEST_CASE(functions_are_callable_from_other_functions)
{
    LanguageTestFixture fixture;
    fixture.addFunction("library", "fun triple value:int\n    return value * 3\nend");
    fixture.addFunction("main", "return triple 5");

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 15);
}

BOOST_AUTO_TEST_CASE(invalid_calls_are_rejected)
{
    const auto prefix =
        "fun add v1:int v2:int\n"
        "    return v1 + v2\n"
        "end\n";

    const std::vector<std::string> calls = {
        "return add 1",
        "return add",
        "return add 1 2 3",
        "return add 1 2.0",
        "return add \"1\" 2",
        "return add true 2",
        "value = 1.0\nvalue = add 1 2",
    };

    for (const auto& call: calls) {
        BOOST_TEST_CONTEXT(call) {
            BOOST_TEST(!compileErrors(prefix + call).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(invalid_declarations_are_rejected)
{
    const std::vector<std::pair<std::string, std::string>> cases = {
        {"fun\nend", ""},
        {"fun missingEnd\n    a = 1", ""},
        {"fun dup a:int a:int\nend", "already defined"},
        {"fun badType a:unknownType\nend", "Unknown type"},
        {"fun missingType a\nend", ""},
        {"fun missingType a:\nend", ""},
        {"fun same\nend\nfun same\nend", ""},
        {"fun toInt value:float\nreturn value\nend", "same parameter types"},
        {"fun if\nend", ""},
        {"const NAME = 1\nfun NAME\nend", "already used"},
        {"params a:int\nparams b:int", "already has parameters"},
        {"params a:int a:int", "already defined"},
        {"params a:unknownType", "Unknown type"},
        {"params a:int\na = 1.0", ""},
    };

    for (const auto& [source, fragment]: cases) {
        BOOST_TEST_CONTEXT(source) {
            const auto errors = compileErrors(source);

            BOOST_TEST(!errors.empty());
            BOOST_TEST(errors.find(fragment) != std::string::npos, errors);
        }
    }
}

BOOST_AUTO_TEST_CASE(a_parameterless_void_function_can_overload_value_returning_native_functions)
{
    const auto outcome = runSource("fun toInt\nend\ntoInt\nreturn toInt 42.0\n");
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
}

BOOST_AUTO_TEST_CASE(function_name_cannot_shadow_function)
{
    LanguageTestFixture fixture;
    fixture.addFunction("helper", "return 1");
    fixture.addFunction("main", "fun helper\nend");

    BOOST_TEST(!fixture.compile());
    BOOST_TEST(fixture.hasError("same parameter types"), fixture.getDiagnostics());
}

BOOST_AUTO_TEST_CASE(function_return_type_must_be_consistent)
{
    const auto errors = compileErrors(
        "fun mixed value:int\n"
        "    if value > 0\n"
        "        return 1\n"
        "    end\n"
        "    return\n"
        "end"
    );

    BOOST_TEST(!errors.empty());
}

BOOST_AUTO_TEST_CASE(caller_information_annotations_preserve_value_types_and_call_site_location) {
    LanguageTestFixture fixture;
    fixture.addSources({{{
        "main",
        {"diagnostics/source-label",
            "fun inspect file:filename line:linenumber\n"
            "assert file.toUpper == \"CALLER.NOMAD\"\n"
            "return line + file.length\n"
            "end\n"
            "return inspect\n"},
        {},
        NomadPath{"nested"} / "caller.nomad"
    }}, {}});
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 17);
    auto& runtime = fixture.getRuntime();
    const auto* function = runtime.getScriptFunction(runtime.getScriptFunctionId("inspect"));
    BOOST_TEST(function->getParameterType(0) == runtime.getStringType());
    BOOST_TEST(function->getParameterType(1) == runtime.getIntegerType());
    BOOST_TEST(function->getParameters()[0].type == runtime.getTypeByName("filename"));
    BOOST_TEST(function->getParameters()[1].type == runtime.getTypeByName("linenumber"));
    BOOST_TEST(function->getParameterTypeName(0) == "filename");
    BOOST_TEST(function->getParameterTypeName(1) == "linenumber");
}

BOOST_AUTO_TEST_CASE(caller_information_annotations_work_in_entry_and_member_headers) {
    LanguageTestFixture fixture;
    fixture.addFunction("entry", "params file:filename line:linenumber\nreturn file.length + line\n");
    fixture.addFunction("main",
        "class Record\nfile = \"\"\nline = 0\n"
        "init file:filename line:linenumber\nthis.file = file\nthis.line = line\nend\n"
        "fun inspect file:filename line:linenumber\n"
        "assert file == \"main.nomad\"\nassert line > this.line\nreturn file.length + line\nend\nend\n"
        "record = new Record\nassert record.file == \"main.nomad\"\nassert record.line > 0\n"
        "assert (record.inspect) > 10\nreturn entry\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue > 10);
    BOOST_TEST(outcome.leakedStrings == 0);
}

BOOST_AUTO_TEST_CASE(caller_information_types_reserve_their_names_and_keep_concrete_scope) {
    for (const auto* source : {
        "class filename\nend",
        "class linenumber\nend",
        "delegate Query file:filename",
        "fun inspect file:filename\nend\ninspect \"manual.nomad\""
    }) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(source).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(caller_information_overloads_match_written_arguments_before_injection) {
    const auto outcome = runSource(
        "fun inspect value:int file:filename line:linenumber\n"
        "return $\"{file}:{line}:{value}\"\nend\n"
        "fun inspect file:filename value:int description:string line:linenumber\n"
        "return $\"{file}:{line}:{value}:{description}\"\nend\n"
        "fun inspect value:float\nreturn \"float\"\nend\n"
        "first = inspect 7\n"
        "second = inspect 8 \"two\"\n"
        "third = inspect 1.5\n"
        "assert first == \"main.nomad:10:7\"\n"
        "assert second == \"main.nomad:11:8:two\"\n"
        "assert third == \"float\"\nreturn 42\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    BOOST_TEST(outcome.leakedStrings == 0);
}

BOOST_AUTO_TEST_CASE(caller_information_does_not_distinguish_duplicate_visible_signatures) {
    for (const auto* source : {
        "fun inspect value:int file:filename\nend\nfun inspect value:int line:linenumber\nend",
        "fun inspect value:int\nend\nfun inspect file:filename value:int\nend",
        "class Record\ninit value:int\nend\ninit value:int file:filename\nend\nend",
        "class Record\nfun inspect value:int\nend\nfun inspect value:int file:filename\nend\nend"
    }) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(source).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(member_and_constructor_overloads_inject_the_selected_source_layout) {
    const auto outcome = runSource(
        "class Record\nvalue = 0\n"
        "init value:int file:filename\nassert file == \"main.nomad\"\nthis.value = value\nend\n"
        "init file:filename value:int description:string line:linenumber\n"
        "assert file == \"main.nomad\"\nassert line > 0\nthis.value = value + description.length\nend\n"
        "fun read offset:int file:filename\nassert file == \"main.nomad\"\nreturn this.value + offset\nend\n"
        "fun read offset:int description:string line:linenumber\n"
        "assert line > 0\nreturn this.value + offset + description.length\nend\nend\n"
        "first = new Record 20\nsecond = new Record 15 \"message\"\n"
        "assert first.value == 20\nassert second.value == 22\n"
        "assert (first.read 1) == 21\nreturn second.read 1 \"message\"\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 30);
    BOOST_TEST(outcome.leakedStrings == 0);
}

BOOST_AUTO_TEST_CASE(caller_information_values_can_be_reassigned_captured_and_returned_as_primitives) {
    const auto outcome = runSource(
        "delegate Query return int\n"
        "fun keep callback:Query\nreturn callback\nend\n"
        "fun capture file:filename line:linenumber\n"
        "file = file.toUpper\nline = line + 1\n"
        "return keep fun\nreturn file.length + line\nend\nend\n"
        "callback = capture\nreturn Query.invoke callback\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.returnTypeName == "int");
    BOOST_TEST(outcome.integerValue == 23);
}

BOOST_AUTO_TEST_SUITE_END()
