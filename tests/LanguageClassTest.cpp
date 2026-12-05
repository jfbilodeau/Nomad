// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>

#include <nomad/compiler/ClassDeclaration.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/InstructionDump.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/VariableContext.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/test/unit_test.hpp>

#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace nomad;
using namespace nomad::test;

namespace {

bool prepareMembers(CompilerContext& context, Tokenizer& tokens, ScriptCallableBase* function) {
    tokens.reset();
    if (!tokens.nextLine()) return false;
    auto statement = tokens.next().textValue;
    if (statement == "open") tokens.next();
    const auto valid = preParseClassStatement(&context, function, &tokens, PreParsePhase::Signatures);
    tokens.reset();
    return valid && tokens.nextLine();
}

void registerCallbackTestFunctions(Runtime& runtime) {
    const auto* callbackType = runtime.getTypeManager().getCallbackType({runtime.getIntegerType()}, runtime.getIntegerType());
    for (const auto* name : {"factory", "invoke"}) {
        BOOST_REQUIRE(runtime.registerNativeFunction(
            name, [](VirtualMachine*) {}, {defParameter("callback", callbackType, "")},
            runtime.getIntegerType(), ""
        ).isValid());
    }
}

} // namespace

BOOST_AUTO_TEST_SUITE(language_classes)

BOOST_AUTO_TEST_CASE(init_is_contextual_not_a_globally_reserved_identifier)
{
    const Runtime runtime;
    BOOST_TEST(runtime.getKeywordId("init").isInvalid());
    BOOST_TEST(runSource("init = 42\nreturn init").integerValue == 42);
    BOOST_TEST(runSource("fun init value:int\nreturn value\nend\nreturn init 42").integerValue == 42);
    BOOST_TEST(runSource("hub example\ninit = 42\nend\nreturn example.init").integerValue == 42);
    BOOST_TEST(!compileErrors("class Point\nfun init\nend\nend").empty());
    BOOST_TEST(!compileErrors("class Point\ninit = 42\nend").empty());
}

BOOST_AUTO_TEST_CASE(class_struct_fields_are_readable_through_temporary_receivers)
{
    const auto member = runSource(
        "struct Point\nnumber = 4\nend\n"
        "class Box\npoint = new Point\nend\n"
        "return (new Box).point.number");
    BOOST_REQUIRE(member.compiled);
    BOOST_REQUIRE(!member.fault.has_value());
    BOOST_TEST(member.integerValue == 4);

    const auto fromCall = runSource(
        "struct Point\nnumber = 4\nend\n"
        "class Box\npoint = new Point\nend\n"
        "fun makeBox\nreturn new Box\nend\n"
        "return (makeBox).point.number");
    BOOST_REQUIRE(fromCall.compiled);
    BOOST_REQUIRE(!fromCall.fault.has_value());
    BOOST_TEST(fromCall.integerValue == 4);

    const auto whole = runSource(
        "struct Point\nnumber = 4\nend\n"
        "class Box\npoint = new Point\nend\n"
        "copy = (new Box).point\n"
        "return copy.number");
    BOOST_REQUIRE_MESSAGE(whole.compiled, whole.diagnostics);
    BOOST_REQUIRE_MESSAGE(!whole.fault.has_value(), whole.fault.value_or(""));
    BOOST_TEST(whole.integerValue == 4);
}

BOOST_AUTO_TEST_CASE(lexical_receivers_take_precedence_over_matching_dotted_functions_and_constants)
{
    for (const auto* declaration : {"class", "struct"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        auto nativeCalls = 0;
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "this.read",
            [&](const NomadInteger value) {
                ++nativeCalls;

                return value + 100;
            },
            {{"value", ""}},
            NomadDoc("")
        ).isValid());
        BOOST_REQUIRE(runtime.registerConstant(
            "this.number", RuntimeValue{NomadInteger{999}}, runtime.getIntegerType()
        ).isValid());
        fixture.addFunction("main",
            NomadString{declaration} + " Receiver\nnumber = 7\n"
            "fun read first:int second:int\nreturn this.number + first + second\nend\n"
            "fun invoke\nthis.read 1 2\nreturn this.read 3 4\nend\nend\n"
            "fun ambient\nreturn this.read 4\nend\n"
            "receiver = new Receiver\nresult = receiver.invoke\nreturn result + ambient\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 118);
        BOOST_TEST(nativeCalls == 1);
    }
}

BOOST_AUTO_TEST_CASE(overloaded_members_bind_callbacks_at_each_signatures_argument_position)
{
    const NomadString coordinates =
        "fun apply first:int second:int operation:Step\n"
        "return Step.invoke (first + second) operation\nend\n";
    const NomadString point =
        "fun apply point:Point operation:Step\n"
        "return Step.invoke point.value operation\nend\n";
    for (const auto* declaration : {"class", "struct"}) {
        for (const auto reversed : {false, true}) {
            LanguageTestFixture fixture;
            fixture.addFunction("main",
                "delegate Step value:int return int\n"
                "struct Point\nvalue = 41\nend\n" +
                NomadString{declaration} + " Receiver\n" +
                (reversed ? point + coordinates : coordinates + point) + "end\n"
                "fun increment value:int\nreturn value + 1\nend\n"
                "fun retain operation:Step\nreturn operation\nend\n"
                "receiver = new Receiver\npoint = new Point\n"
                "assert (receiver.apply point increment) == 42\n"
                "assert (receiver.apply 20 21 increment) == 42\n"
                "first = receiver.apply point fun number\nreturn number + 3\nend\n"
                "assert first == 44\n"
                "second = receiver.apply 20 21 fun number\nreturn number + 4\nend\n"
                "assert second == 45\n"
                "offset = 5\n"
                "saved = retain fun number\nreturn number + offset\nend\n"
                "assert (receiver.apply point saved) == 46\n"
                "return receiver.apply point then number\nreturn number + 6\n"
            );
            const auto compiled = fixture.compile();
            BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
            const auto outcome = fixture.execute("main");
            BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
            BOOST_TEST(outcome.integerValue == 47);
        }
    }
}

BOOST_AUTO_TEST_CASE(shared_callback_parameters_support_pending_value_types_and_receiver_capture)
{
    LanguageTestFixture fixture;
    fixture.addFunction("a",
        "delegate NumberStep value:int return int\n"
        "class Receiver\nincrement = 2\n"
        "fun apply marker:int operation:NumberStep\nreturn NumberStep.invoke marker operation\nend\n"
        "fun apply marker:string operation:NumberStep\nreturn NumberStep.invoke 100 operation\nend\n"
        "fun calculate\n"
        "return this.apply (inferred) fun number\nreturn number + this.increment\nend\n"
        "end\nend\n"
        "receiver = new Receiver\nreturn receiver.calculate"
    );
    fixture.addFunction("z", "fun inferred\nreturn 40\nend");
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("a");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    auto& runtime = fixture.getRuntime();
    const auto* receiver = runtime.getTypeByName("Receiver")->asClassType();
    const auto* method = receiver->getMethod("calculate");
    BOOST_REQUIRE(method != nullptr);
    std::vector<ScriptFunction*> functions;
    runtime.getScriptFunctions(functions);
    auto callbacks = NomadIndex{0};
    for (const auto* function : functions) {
        if (function->getParentId() == method->getId()) {
            ++callbacks;
            BOOST_TEST(function->getParameterType(0) == runtime.getIntegerType());
        }
    }

    BOOST_TEST(callbacks == 1u);
}

BOOST_AUTO_TEST_CASE(overloaded_members_reject_different_callback_return_signatures)
{
    for (const auto* declaration : {"class", "struct"}) {
        for (const auto* kind : {"init", "fun apply"}) {
            const auto number = NomadString{kind} + " operation:NumberStep\nend\n";
            const auto text = NomadString{kind} + " operation:TextStep\nend\n";
            for (const auto reversed : {false, true}) {
                LanguageTestFixture fixture;
                fixture.addFunction("main",
                    "delegate NumberStep input:int return int\n"
                    "delegate TextStep input:int return string\n" +
                    NomadString{declaration} + " Receiver\n" +
                    (reversed ? text + number : number + text) + "end"
                );
                BOOST_TEST(!fixture.compile());
                BOOST_TEST(fixture.hasError("Overloads must have identical trailing callback parameters"));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(overloaded_members_reject_different_callback_input_signatures)
{
    for (const auto* declaration : {"class", "struct"}) {
        for (const auto* kind : {"init", "fun apply"}) {
            const auto integer = NomadString{kind} + " operation:IntegerStep\nend\n";
            const auto floating = NomadString{kind} + " operation:FloatStep\nend\n";
            for (const auto reversed : {false, true}) {
                LanguageTestFixture fixture;
                fixture.addFunction("main",
                    "delegate IntegerStep input:int return int\n"
                    "delegate FloatStep input:float return int\n" +
                    NomadString{declaration} + " Receiver\n" +
                    (reversed ? floating + integer : integer + floating) + "end"
                );
                BOOST_TEST(!fixture.compile());
                BOOST_TEST(fixture.hasError("Overloads must have identical trailing callback parameters"));
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(overlapping_value_and_callback_positions_use_bare_callable_references)
{
    for (const auto* arguments : {"20 (increment 20) increment", "20 increment 20 increment"}) {
        LanguageTestFixture fixture;
        fixture.addFunction("main",
            "delegate Step value:int return int\n"
            "struct Point\nvalue = 41\nend\n"
            "class Receiver\n"
            "fun apply first:int second:int operation:Step\n"
            "return Step.invoke (first + second) operation\nend\n"
            "fun apply point:Point operation:Step\nreturn Step.invoke point.value operation\nend\nend\n"
            "fun increment value:int\nreturn value + 1\nend\n"
            "receiver = new Receiver\nreturn receiver.apply " + NomadString{arguments}
        );
        if (NomadStringView{arguments}.find('(') == NomadStringView::npos) {
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.hasError("No overload of 'receiver.apply' accepts 4 argument(s)"));
        } else {
            BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
            const auto outcome = fixture.execute("main");
            BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
            BOOST_TEST(outcome.integerValue == 42);
        }
    }
}

BOOST_AUTO_TEST_CASE(overloaded_members_require_identical_callback_tail_presence_count_and_order)
{
    const auto signatures = std::vector<std::pair<NomadString, NomadString>>{
        {"value:int", "value:int operation:Step"},
        {"operation:Step", "operation:Step notice:Notice"},
        {"operation:Step notice:Notice", "notice:Notice operation:Step"}
    };
    for (const auto* declaration : {"class", "struct"}) {
        for (const auto* kind : {"init", "fun apply"}) {
            for (const auto& [firstParameters, secondParameters] : signatures) {
                const auto first = NomadString{kind} + " " + firstParameters + "\nend\n";
                const auto second = NomadString{kind} + " " + secondParameters + "\nend\n";
                for (const auto reversed : {false, true}) {
                    LanguageTestFixture fixture;
                    fixture.addFunction("main",
                        "delegate Step input:int return int\n"
                        "delegate Notice\n" +
                        NomadString{declaration} + " Receiver\n" +
                        (reversed ? second + first : first + second) + "end"
                    );
                    BOOST_TEST(!fixture.compile());
                    BOOST_TEST(fixture.hasError("Overloads must have identical trailing callback parameters"));
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(source_signatures_require_a_contiguous_trailing_callback_block) {
    for (const auto* declaration : {
        "fun invalid operation:Step value:int\nend",
        "fun invalid first:Step value:int second:Step\nend",
        "hub example\nfun invalid operation:Step value:int\nend\nend",
        "class Receiver\nfun invalid operation:Step value:int\nend\nend",
        "struct Receiver\nfun invalid operation:Step value:int\nend\nend",
        "class Receiver\ninit operation:Step value:int\nend\nend",
        "struct Receiver\ninit operation:Step value:int\nend\nend",
        "delegate Invalid operation:Step value:int",
        "foreign fun invalid operation:Step value:int"
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main", "delegate Step\n" + NomadString{declaration});
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(fixture.hasError("cannot follow callback parameters"));
    }
}

BOOST_AUTO_TEST_CASE(overloaded_methods_and_constructors_share_multiple_trailing_callbacks) {
    for (const auto* declaration : {"class", "struct"}) {
        for (const auto* argument : {
            "increment completed",
            "fun input\nreturn input + 1\nend completed",
            "increment fun\nrecord\nend",
            "increment then\nrecord"
        }) {
            LanguageTestFixture fixture;
            auto completions = 0;
            BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
                "record", [&] { ++completions; }, {}, ""
            ).isValid());
            fixture.addFunction("main",
                "delegate Step input:int return int\n"
                "delegate Notice\n" +
                NomadString{declaration} + " Receiver\n"
                "init value:int operation:Step notice:Notice\n"
                "this.value = Step.invoke value operation\nNotice.invoke notice\nend\n"
                "init first:int second:int operation:Step notice:Notice\n"
                "this.value = Step.invoke (first + second) operation\nNotice.invoke notice\nend\n"
                "fun apply value:int operation:Step notice:Notice\n"
                "Notice.invoke notice\nreturn Step.invoke value operation\nend\n"
                "fun apply first:int second:int operation:Step notice:Notice\n"
                "Notice.invoke notice\nreturn Step.invoke (first + second) operation\nend\nend\n"
                "fun increment value:int\nreturn value + 1\nend\n"
                "fun completed\nrecord\nend\n"
                "receiver = new Receiver 20 (increment 20) increment completed\n"
                "return receiver.apply 20 (increment 20) " + argument
            );
            BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
            BOOST_TEST(completions == 0);
            const auto outcome = fixture.execute("main");
            BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
            BOOST_TEST(outcome.integerValue == 42);
            BOOST_TEST(completions == 2);
        }
    }
}

BOOST_AUTO_TEST_CASE(callback_arguments_do_not_implicitly_bind_supplied_function_arguments) {
    for (const auto* argument : {"increment 1", "(increment 1)", "1"}) {
        LanguageTestFixture fixture;
        fixture.addFunction("main",
            "delegate Step input:int return int\n"
            "class Receiver\nfun apply operation:Step\nreturn Step.invoke 41 operation\nend\nend\n"
            "fun increment value:int\nreturn value + 1\nend\n"
            "receiver = new Receiver\nreturn receiver.apply " + NomadString{argument}
        );
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(!fixture.getDiagnostics().empty());
    }
}

BOOST_AUTO_TEST_CASE(inline_callback_headers_follow_the_source_parameter_order_rule) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    const auto* notice = runtime.getTypeManager().getCallbackType({}, runtime.getVoidType());
    const auto* operation = runtime.getTypeManager().getCallbackType(
        {notice, runtime.getIntegerType()}, runtime.getVoidType()
    );
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "consume", [](VirtualMachine*) {}, {defParameter("operation", operation, "")}, runtime.getVoidType(), ""
    ).isValid());
    fixture.addFunction("main", "consume fun notice value\nend");
    BOOST_TEST(!fixture.compile());
    BOOST_TEST(fixture.hasError("cannot follow callback parameters"));
}

BOOST_AUTO_TEST_CASE(deferred_callback_binding_excludes_hidden_captures_from_parameter_order_validation) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "delegate Notice\n"
        "delegate Operation input:int notice:Notice return int\n"
        "class Receiver\n"
        "fun apply value:int operation:Operation\nreturn Operation.invoke value Notice.empty operation\nend\n"
        "fun apply first:int second:int operation:Operation\n"
        "return Operation.invoke (first + second) Notice.empty operation\nend\nend\n"
        "offset = 1\nreceiver = new Receiver\n"
        "return receiver.apply 20 fun input notice\nreturn input + offset\nend"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 21);
}

BOOST_AUTO_TEST_CASE(overloaded_members_evaluate_nested_value_calls_once_with_trailing_callbacks)
{
    for (const auto depth : {2, 24}) {
        LanguageTestFixture fixture;
        std::vector<NomadInteger> evaluations;
        BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
            "record",
            [&](const NomadInteger value) {
                evaluations.push_back(value);

                return value;
            },
            {{"value", ""}},
            ""
        ).isValid());
        NomadString nested;
        for (auto index = 0; index < depth; ++index) {
            nested += "increment ";
        }

        fixture.addFunction("a",
            "delegate Step value:int return int\n"
            "struct Point\nvalue = 41\nend\n"
            "class Receiver\n"
            "fun apply first:int second:int operation:Step\nreturn Step.invoke (first + second) operation\nend\n"
            "fun apply point:Point operation:Step\nreturn Step.invoke point.value operation\nend\nend\n"
            "fun increment value:int\nreturn value + 1\nend\n"
            "receiver = new Receiver\nreturn receiver.apply (inferred) (" + nested + "(record 18)) increment"
        );
        fixture.addFunction("z", "fun inferred\nreturn record 20\nend");
        const auto compiled = fixture.compile();
        BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
        BOOST_TEST(evaluations.empty());
        const auto outcome = fixture.execute("a");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == depth + 39);
        BOOST_TEST(evaluations == std::vector<NomadInteger>({18, 20}), boost::test_tools::per_element());
    }
}

BOOST_AUTO_TEST_CASE(overloaded_members_reject_incomplete_value_calls_and_register_inline_callbacks_once)
{
    for (const auto* invocation : {"receiver.selectThen nativeIncrement", "receiver.only nativeIncrement"}) {
        LanguageTestFixture fixture;
        auto executions = 0;
        BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
            "nativeIncrement",
            [&](const NomadInteger value) {
                ++executions;

                return value + 1;
            },
            {{"value", ""}},
            ""
        ).isValid());
        fixture.addFunction("main",
            "delegate Step value:int return int\n"
            "class Receiver\n"
            "fun selectThen value:int operation:Step\nreturn Step.invoke value operation\nend\n"
            "fun only value:int\nreturn value\nend\nend\n"
            "receiver = new Receiver\nreturn " + NomadString{invocation}
        );
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(!fixture.getDiagnostics().empty());
        BOOST_TEST(executions == 0);
    }

    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "delegate Step value:int return int\n"
        "struct Point\nvalue = 41\nend\n"
        "class Receiver\n"
        "fun apply first:int second:int operation:Step\nreturn Step.invoke (first + second) operation\nend\n"
        "fun apply point:Point operation:Step\nreturn Step.invoke point.value operation\nend\nend\n"
        "fun increment value:int\nreturn value + 1\nend\n"
        "receiver = new Receiver\nreturn receiver.apply 20 (increment 20) fun arrived\nreturn arrived + 1\nend"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    std::vector<ScriptFunction*> functions;
    fixture.getRuntime().getScriptFunctions(functions);
    auto callbacks = 0;
    for (const auto* function : functions) {
        if (function->getParameterCount() > 0 && function->getParameterName(0) == "arrived") {
            ++callbacks;
        }
    }

    BOOST_TEST(callbacks == 1);
}

BOOST_AUTO_TEST_CASE(callback_arguments_accept_dotted_closure_values_and_parenthesized_factories) {
    for (const auto* declaration : {"class", "struct"}) {
        for (const auto* callback : {
            "source.operation",
            "source.callback",
            "source.getDelegate 1 2 3",
            "(getDelegate 1 2 3)",
            "(source.getDelegate 1 2 3)"
        }) {
            LanguageTestFixture fixture;
            auto factories = 0;
            auto executions = 0;
            BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
                "markFactory", [&] { ++factories; }, {}, ""
            ).isValid());
            BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
                "markExecution", [&] { ++executions; }, {}, ""
            ).isValid());
            fixture.addFunction("main",
                "delegate Step value:int return int\n"
                "fun retain operation:Step\nreturn operation\nend\n"
                "fun increment value:int\nmarkExecution\nreturn value + 1\nend\n"
                "fun getDelegate first:int second:int third:int\n"
                "markFactory\nreturn retain fun value\nmarkExecution\nreturn value + 1\nend\nend\n"
                "class Source\n"
                "init operation:Step\nthis.operation = operation\nend\n"
                "prop callback this.operation\n"
                "fun getDelegate first:int second:int third:int\nmarkFactory\nreturn this.operation\nend\nend\n" +
                NomadString{declaration} + " Receiver\n"
                "fun apply value:int operation:Step\nreturn Step.invoke value operation\nend\n"
                "fun apply first:int second:int operation:Step\n"
                "return Step.invoke (first + second) operation\nend\nend\n"
                "source = new Source increment\nreceiver = new Receiver\n"
                "return receiver.apply 41 " + callback
            );
            BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
            BOOST_TEST(factories == 0);
            BOOST_TEST(executions == 0);
            const auto outcome = fixture.execute("main");
            BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
            BOOST_TEST(outcome.integerValue == 42);
            BOOST_TEST(factories == (NomadStringView{callback}.find("getDelegate") != NomadStringView::npos ? 1 : 0));
            BOOST_TEST(executions == 1);
        }
    }
}

BOOST_AUTO_TEST_CASE(bare_callback_factory_arguments_fail_outer_call_overload_lookup) {
    for (const auto* invocation : {
        "receiver.apply 41 getDelegate 1 2 3",
        "new Receiver 41 getDelegate 1 2 3",
        "apply 41 getDelegate 1 2 3",
        "examples.apply 41 getDelegate 1 2 3"
    }) {
        for (const auto expression : {false, true}) {
            LanguageTestFixture fixture;
            auto factories = 0;
            BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
                "markFactory", [&] { ++factories; }, {}, ""
            ).isValid());
            fixture.addFunction("main",
                "delegate Step value:int return int\n"
                "fun retain operation:Step\nreturn operation\nend\n"
                "fun getDelegate first:int second:int third:int\n"
                "markFactory\nreturn retain fun value\nreturn value + 1\nend\nend\n"
                "fun apply value:int operation:Step\nreturn Step.invoke value operation\nend\n"
                "hub examples\nfun apply value:int operation:Step\nreturn Step.invoke value operation\nend\nend\n"
                "class Receiver\n"
                "init value:int operation:Step\nthis.value = Step.invoke value operation\nend\n"
                "fun apply value:int operation:Step\nreturn Step.invoke value operation\nend\n"
                "fun apply first:int second:int operation:Step\n"
                "return Step.invoke (first + second) operation\nend\nend\n"
                "receiver = new Receiver 0 Step.empty\n" +
                NomadString(expression ? "return (" : NomadStringView{invocation}.starts_with("new ") ? "result = " : "") +
                invocation + (expression ? ")" : "")
            );
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.hasError("accepts 5 argument(s)"));
            BOOST_TEST(!fixture.hasError("Unexpected token"));
            BOOST_TEST(!fixture.hasError("Unknown callback function"));
            BOOST_TEST(factories == 0);
        }
    }
}

BOOST_AUTO_TEST_CASE(callback_expression_types_and_bare_parameterless_factory_names_are_not_interchangeable) {
    for (const auto* callback : {"(getDelegate)", "getDelegate", "(40 + 1)", "(source.number)", "source.number"}) {
        LanguageTestFixture fixture;
        fixture.addFunction("main",
            "delegate Step value:int return int\n"
            "fun retain operation:Step\nreturn operation\nend\n"
            "fun getDelegate\nreturn retain fun value\nreturn value + 1\nend\nend\n"
            "class Source\nnumber = 41\nend\n"
            "class Receiver\nfun apply value:int operation:Step\nreturn Step.invoke value operation\nend\nend\n"
            "receiver = new Receiver\nsource = new Source\nreturn receiver.apply 41 " + NomadString{callback}
        );
        if (NomadStringView{callback} == "(getDelegate)") {
            BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
            const auto outcome = fixture.execute("main");
            BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
            BOOST_TEST(outcome.integerValue == 42);
        } else {
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(!fixture.getDiagnostics().empty());
            BOOST_TEST(!fixture.hasError("parenthes"));
        }
    }
}

BOOST_AUTO_TEST_CASE(callback_boundaries_preserve_nested_calls_in_ordinary_value_positions) {
    const auto outcome = runSource(
        "delegate Step value:int return int\n"
        "fun increment value:int\nreturn value + 1\nend\n"
        "fun total first:int second:int\nreturn first + second\nend\n"
        "class Receiver\n"
        "fun calculateWithStep first:int second:int operation:Step\n"
        "return Step.invoke (first + second) operation\nend\nend\n"
        "receiver = new Receiver\n"
        "assert (receiver.calculateWithStep increment 20 20 increment) == 42\n"
        "return total receiver.calculateWithStep 40 1 increment 0"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
}

BOOST_AUTO_TEST_CASE(overloaded_value_calls_preserve_compiler_supplied_source_arguments)
{
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    NomadString file;
    NomadString function;
    auto line = NomadInteger{0};
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "location",
        [&](VirtualMachine* machine) {
            file = machine->getStringParameter(0)->getString();
            function = machine->getStringParameter(1)->getString();
            line = machine->getIntegerParameter(2);
            machine->setIntegerResult(42);
        },
        {
            defParameter("file", runtime.getFileNameType(), ""),
            defParameter("function", runtime.getFunctionNameType(), ""),
            defParameter("line", runtime.getLineNumberType(), "")
        },
        runtime.getIntegerType(),
        ""
    ).isValid());
    fixture.addFunction("main",
        "delegate Number return int\n"
        "class Receiver\n"
        "fun select value:int\nreturn value\nend\n"
        "fun select value:float\nreturn value\nend\nend\n"
        "receiver = new Receiver\nreturn receiver.select location"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    BOOST_TEST(file == "main.nomad");
    BOOST_TEST(function == "main");
    BOOST_TEST(line == 11);
}

BOOST_AUTO_TEST_CASE(empty_declarations_publish_closed_and_open_class_types)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Closed\n# Empty body.\nend\n"
        "open class Opened\n\nend\nreturn 42"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* closed = runtime.getTypeByName("Closed")->asClassType();
    const auto* opened = runtime.getTypeByName("Opened")->asClassType();
    BOOST_REQUIRE(closed != nullptr);
    BOOST_REQUIRE(opened != nullptr);
    BOOST_TEST(!closed->isOpen());
    BOOST_TEST(opened->isOpen());
    BOOST_TEST(closed->getId() == runtime.getTypeId("Closed"));
    BOOST_REQUIRE(closed->getConstructors().size() == 1u);
    BOOST_TEST(closed->getConstructors()[0]->getParameters().empty());
    BOOST_REQUIRE(opened->getMethods().size() == 1u);
    BOOST_TEST(opened->getMethods()[0]->getShortName() == "$init");
    BOOST_TEST(closed->getVariables().empty());
    BOOST_TEST(fixture.execute("main").integerValue == 42);

    auto* compiler = &fixture.getCompiler();
    CompilerContext context(compiler);
    Tokenizer tokens(&context, "ast.nomad", "class Closed\nend");
    BOOST_REQUIRE(tokens.nextLine());
    const auto statement = parser::parseLine(&context, runtime.getScriptFunction(runtime.getScriptFunctionId("main")), &tokens);
    const auto* declaration = dynamic_cast<const ClassDeclaration*>(statement.get());
    BOOST_REQUIRE(declaration != nullptr);
    BOOST_TEST(declaration->isDeclaration());
    BOOST_TEST(declaration->getType() == closed);
    BOOST_TEST(!context.hasError());
}

BOOST_AUTO_TEST_CASE(class_symbols_are_available_before_cross_file_signatures)
{
    for (const auto reversed : {false, true}) {
        LanguageTestFixture fixture;
        fixture.addFunction(reversed ? "z" : "a",
            "fun identity value:model.Point\nreturn value\nend"
        );
        fixture.addFunction(reversed ? "a" : "z",
            "hub model\nclass Point\nend\nend"
        );
        fixture.addFunction("main", "return 42");
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        auto& runtime = fixture.getRuntime();
        const auto* type = runtime.getTypeByName("model.Point");
        BOOST_REQUIRE(type != nullptr);
        const auto* identity = runtime.getScriptFunction(runtime.getScriptFunctionId("identity"));
        BOOST_REQUIRE(identity != nullptr);
        BOOST_TEST(identity->getParameterType(0) == type);
        BOOST_TEST(identity->getReturnType() == type);
        const auto* hub = runtime.getHub(runtime.getHubId("model"));
        BOOST_REQUIRE(hub != nullptr);
        BOOST_REQUIRE(hub->getMember("Point") != nullptr);
        BOOST_TEST(std::get<const Type*>(*hub->getMember("Point")) == type);
    }
}

BOOST_AUTO_TEST_CASE(nested_hubs_prefix_class_names_without_implicit_type_lookup)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "hub game\nhub model\nopen class Point\nend\n"
        "fun identity value:game.model.Point\nreturn value\nend\nend\nend"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto* type = fixture.getRuntime().getTypeByName("game.model.Point")->asClassType();
    BOOST_REQUIRE(type != nullptr);
    BOOST_TEST(type->isOpen());
    BOOST_TEST(fixture.getRuntime().getTypeByName("Point") == nullptr);
    BOOST_TEST(!compileErrors("hub game\nclass Point\nend\nfun identity value:Point\nreturn value\nend\nend").empty());
}

BOOST_AUTO_TEST_CASE(duplicate_classes_are_rejected_even_when_open)
{
    for (const auto* first : {"class Point", "open class Point"}) {
        for (const auto* second : {"class Point", "open class Point"}) {
            LanguageTestFixture fixture;
            fixture.addFunction("a", NomadString(first) + "\nend");
            fixture.addFunction("b", NomadString(second) + "\nend");
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.hasError("Cannot declare class 'Point'"));
        }
    }
    LanguageTestFixture fixture;
    BOOST_REQUIRE(fixture.getRuntime().registerClass("Point", ClassMode::Closed).isValid());
    fixture.addFunction("main", "class Point\nend");
    BOOST_TEST(!fixture.compile());
}

BOOST_AUTO_TEST_CASE(invalid_class_definitions_report_source_errors)
{
    for (const auto* source : {
        "class", "class Point", "class 123\nend", "class Point trailing\nend",
        "class open\nend", "class int\nend", "class Point\nend trailing",
        "class Point\nclass Nested\nend\nend",
        "fun inner\nclass Point\nend\nend", "if true\nopen class Point\nend\nend",
        "hub Point\nend\nclass Point\nend", "class Point\nend\nhub Point\nend",
        "const Point = 1\nclass Point\nend", "class Point\nend\nconst Point = 1",
        "fun Point\nend\nclass Point\nend", "class Point\nend\nfun Point\nend",
        "closed class Point\nend"
    }) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(source).empty());
        }
    }
    LanguageTestFixture fixture;
    fixture.addFunction("main", "class Point\nfun move this:int\nend\nend");
    BOOST_TEST(!fixture.compile());
    const auto* diagnostic = fixture.findError("'this' names the class receiver");
    BOOST_REQUIRE(diagnostic != nullptr);
    BOOST_TEST(diagnostic->sourceName == "main.nomad");
    BOOST_TEST(diagnostic->line == 2u);
    BOOST_TEST(fixture.getRuntime().getTypeByName("Point") != nullptr);
}

BOOST_AUTO_TEST_CASE(member_declarations_retain_typed_headers_initializers_and_bodies)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main", "return");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    BOOST_REQUIRE(runtime.registerClass("Point", ClassMode::Closed).isValid());
    auto* compiler = &fixture.getCompiler();
    CompilerContext context(compiler);
    std::unique_ptr<Statement> statement;
    {
        Tokenizer tokens(&context, "members.nomad",
            "class Point\n"
            "    name = \"point\"\n"
            "    scores = 1 + 10\n"
            "    init\n"
            "        x = 0.0\n"
            "    end\n"
            "    init x:float y:float\n"
            "        copyX = x\n"
            "        copyY = y\n"
            "    end\n"
            "    fun move target:Point\n"
            "        copy = target\n"
            "    end\n"
            "end\n"
            "return 42"
        );
        BOOST_REQUIRE(prepareMembers(context, tokens, runtime.getScriptCallable(runtime.getScriptFunctionId("main"))));
        statement = parser::parseLine(&context, runtime.getScriptFunction(runtime.getScriptFunctionId("main")), &tokens);
        BOOST_REQUIRE_MESSAGE(statement != nullptr,
            (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : "Missing class AST"));
        BOOST_TEST(!context.hasError());
        BOOST_TEST(tokens.getLineIndex() == 14u);
        BOOST_REQUIRE(tokens.nextLine());
        BOOST_TEST(tokens.is("return"));
    }
    const auto* declaration = dynamic_cast<const ClassDeclaration*>(statement.get());
    BOOST_REQUIRE(declaration != nullptr);
    const auto& members = declaration->getMembers();
    BOOST_REQUIRE(members.size() == 5u);
    BOOST_TEST((members[0]->getKind() == CompositeMemberKind::Variable));
    BOOST_TEST(members[0]->getName() == "name");
    BOOST_TEST(members[0]->getLine() == 2u);
    BOOST_TEST(members[0]->getColumn() == 5u);
    const auto& initializer = members[0]->getSourceLines();
    BOOST_REQUIRE(initializer.size() == 1u);
    BOOST_TEST(initializer[0].line == 2u);
    BOOST_REQUIRE(initializer[0].tokens.size() == 1u);
    BOOST_TEST((initializer[0].tokens[0].type == TokenType::String));
    BOOST_TEST(initializer[0].tokens[0].textValue == "point");
    BOOST_TEST(initializer[0].tokens[0].column == 12u);
    BOOST_REQUIRE(members[1]->getSourceLines()[0].tokens.size() == 3u);
    BOOST_TEST(members[1]->getSourceLines()[0].tokens[2].integerValue == 10);
    BOOST_TEST((members[2]->getKind() == CompositeMemberKind::Constructor));
    BOOST_TEST(members[2]->getParameters().empty());
    BOOST_REQUIRE(members[2]->getSourceLines().size() == 1u);
    BOOST_TEST(members[2]->getSourceLines()[0].tokens[2].floatValue == 0.0f);
    BOOST_TEST(members[2]->getEndLine() == 6u);
    BOOST_REQUIRE(members[3]->getParameters().size() == 2u);
    BOOST_TEST(members[3]->getParameters()[0].name == "x");
    BOOST_TEST(members[3]->getParameters()[1].name == "y");
    BOOST_TEST(members[3]->getParameters()[0].type == runtime.getFloatType());
    BOOST_TEST((members[4]->getKind() == CompositeMemberKind::Method));
    BOOST_TEST(members[4]->getName() == "move");
    BOOST_REQUIRE(members[4]->getParameters().size() == 1u);
    BOOST_TEST(members[4]->getParameters()[0].type == declaration->getType());
    BOOST_TEST(declaration->getType()->getConstructors().size() == 2u);
    BOOST_TEST(declaration->getType()->getMethods().size() == 2u);
    BOOST_REQUIRE(members[0]->getInitializer() != nullptr);
    BOOST_TEST(members[2]->getCallableId().isValid());
    BOOST_TEST(declaration->getType()->getVariables().empty());
    BOOST_TEST(runtime.getScriptFunctionId("move").isInvalid());
    BOOST_TEST(runtime.getScriptFunctionId("init").isInvalid());
}

BOOST_AUTO_TEST_CASE(member_source_scanning_balances_blocks_callbacks_and_loop_closers)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main", "open class Point\nend");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    registerCallbackTestFunctions(runtime);
    auto* compiler = &fixture.getCompiler();
    CompilerContext context(compiler);
    Tokenizer tokens(&context, "blocks.nomad",
        "open class Point\n"
        "callback = factory fun value\nreturn value\nend\n"
        "fun process\n"
        "\n"
        "while true\n"
        "if true break\n"
        "if false continue\n"
        "if true\nvalue = \"end\"\nelse if false\nvalue = \"fun\"\nend\n"
        "end\n"
        "do\nvalue = 1\nend until true\n"
        "for index in range 1 2\nvalue = index\nend\n"
        "invoke fun item\nif true\nreturn item\nend\nend\n"
        "invoke then item\nreturn item\n"
        "end\n"
        "last = 42\n"
        "end\n"
        "return 7"
    );
    BOOST_REQUIRE(prepareMembers(context, tokens, runtime.getScriptCallable(runtime.getScriptFunctionId("main"))));
    const auto statement = parser::parseLine(&context, runtime.getScriptFunction(runtime.getScriptFunctionId("main")), &tokens);
    const auto* declaration = dynamic_cast<const ClassDeclaration*>(statement.get());
    BOOST_REQUIRE_MESSAGE(declaration != nullptr,
        (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : "Missing class AST"));
    BOOST_TEST(!context.hasError());
    const auto& members = declaration->getMembers();
    BOOST_REQUIRE(members.size() == 3u);
    BOOST_REQUIRE(members[0]->getSourceLines().size() == 3u);
    BOOST_TEST(members[0]->getSourceLines().back().tokens[0].textValue == "end");
    BOOST_TEST(members[1]->getSourceLines().front().line == 7u);
    BOOST_TEST(members[1]->getSourceLines().front().tokens[0].textValue == "while");
    BOOST_TEST(members[1]->getSourceLines().back().tokens[0].textValue == "return");
    BOOST_TEST(members[2]->getName() == "last");
    BOOST_REQUIRE(tokens.nextLine());
    BOOST_TEST(tokens.is("return"));
}

BOOST_AUTO_TEST_CASE(member_overloads_register_distinct_parameter_types_on_the_class)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main", "return");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    BOOST_REQUIRE(runtime.registerClass("Point", ClassMode::Closed).isValid());
    auto* compiler = &fixture.getCompiler();
    CompilerContext context(compiler);
    Tokenizer tokens(&context, "overloads.nomad",
        "class Point\n"
        "init value:int\nend\ninit value:float\nend\n"
        "fun move value:int\nend\nfun move value:float\nend\n"
        "end"
    );
    BOOST_REQUIRE(prepareMembers(context, tokens, runtime.getScriptCallable(runtime.getScriptFunctionId("main"))));
    const auto statement = parser::parseLine(&context, runtime.getScriptFunction(runtime.getScriptFunctionId("main")), &tokens);
    const auto* declaration = dynamic_cast<const ClassDeclaration*>(statement.get());
    BOOST_REQUIRE(declaration != nullptr);
    BOOST_TEST(!context.hasError());
    const auto& members = declaration->getMembers();
    BOOST_REQUIRE(members.size() == 4u);
    for (auto index = NomadIndex{0}; index < members.size(); ++index) {
        BOOST_REQUIRE(members[index]->getParameters().size() == 1u);
        BOOST_TEST(members[index]->getParameters()[0].type ==
            (index % 2 == 0 ? runtime.getIntegerType() : runtime.getFloatType()));
        BOOST_TEST(members[index]->getSourceLines().empty());
    }
    BOOST_TEST(declaration->getType()->getConstructors().size() == 2u);
    BOOST_TEST(declaration->getType()->getMethods().size() == 3u);
}

BOOST_AUTO_TEST_CASE(class_parameter_types_are_resolved_after_all_class_symbols_are_published)
{
    for (const auto reversed : {false, true}) {
        LanguageTestFixture fixture;
        fixture.addFunction(reversed ? "z" : "a",
            "hub model\nclass First\ninit value:model.Second\nend\n"
            "fun accept value:model.Second\nend\nend\nend"
        );
        fixture.addFunction(reversed ? "a" : "z", "hub other\nclass Second\nend\nend\nhub model.Second\nend");
        // A dotted namespace does not provide a type for the signature.
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(fixture.hasError("Unknown type 'model.Second'"));

        LanguageTestFixture validTypes;
        validTypes.addFunction(reversed ? "z" : "a",
            "open hub model\nclass First\ninit value:model.Second\nend\n"
            "fun accept value:model.Second\nend\nend\nend"
        );
        validTypes.addFunction(reversed ? "a" : "z", "open hub model\nclass Second\nend\nend");
        BOOST_REQUIRE_MESSAGE(validTypes.compile(), validTypes.getDiagnostics());
        BOOST_TEST(!validTypes.hasError("Unknown type"));
        BOOST_TEST(validTypes.getRuntime().getScriptFunctionId("model.accept").isInvalid());
    }
}

BOOST_AUTO_TEST_CASE(invalid_member_headers_duplicates_and_unclosed_bodies_are_rejected)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main", "class Point\nend");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    for (const auto* body : {
        "value =", "value", "other.value = 1", "fun open\nend", "fun other.move\nend",
        "\"init\"\nend", "\"fun\" move\nend", "\"field\" = 1",
        "fun move value\nend", "init value:Missing\nend", "init value:int value:int\nend",
        "fun move open:int\nend", "value = 1\nvalue = 2",
        "fun move x:int\nend\nfun move y:int\nend",
        "init x:int\nend\ninit y:int\nend",
        "value = 1\nfun value\nend", "fun value\nend\nvalue = 1",
        "fun move\nif true\nend", "callback = factory fun item", "init\nend trailing"
    }) {
        BOOST_TEST_CONTEXT(body) {
            auto compiler = runtime.createCompiler();
            CompilerContext context(compiler.get());
            Tokenizer tokens(&context, "invalid-members.nomad", NomadString("class Point\n") + body + "\nend");
            BOOST_REQUIRE(tokens.nextLine());
            const auto statement = parser::parseLine(
                &context, runtime.getScriptFunction(runtime.getScriptFunctionId("main")), &tokens
            );
            BOOST_TEST(statement == nullptr);
            BOOST_TEST(context.hasError());
        }
    }
    BOOST_TEST(!compileErrors("hub model\nclass Point\nend\nclass Other\ninit value:Point\nend\nend\nend").empty());
}

BOOST_AUTO_TEST_CASE(class_declarations_are_not_supported_by_the_interpreter)
{
    for (const auto* source : {"class Point\nend", "open class Point\nend"}) {
        Runtime runtime;
        auto machine = runtime.createVirtualMachine();
        const Interpreter contextEvaluator(*machine);
        InterpreterContext context(contextEvaluator);
        BOOST_TEST(!context.getInterpreter().execute(source, context));
        BOOST_TEST(context.hasError());
        BOOST_TEST(runtime.getTypeByName("Point") == nullptr);
    }
}

BOOST_AUTO_TEST_CASE(member_signatures_precede_body_parsing_and_receiver_types_are_inferred)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Point\n"
        "value = 1.0\n"
        "init value:float\ncopy = value\nreturn\nend\n"
        "fun identity\nreturn this\nend\n"
        "fun echo value:int\ncopy = value\nreturn copy\nend\n"
        "end"
    );
    auto sawSignatures = false;
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Parse) return;
        const auto* type = fixture.getRuntime().getTypeByName("Point")->asClassType();
        BOOST_REQUIRE(type != nullptr);
        BOOST_TEST(type->getConstructors().size() == 1u);
        BOOST_TEST(type->getMethods().size() == 3u);
        sawSignatures = true;
    });
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(sawSignatures);
    BOOST_TEST(!fixture.hasError("Missing `return`"));
    BOOST_TEST(!fixture.hasError("Unknown identifier"));
    auto& runtime = fixture.getRuntime();
    const auto* type = runtime.getTypeByName("Point")->asClassType();
    for (const auto* method : type->getMethods()) {
        const auto* callable = runtime.getScriptCallable(method->getId());
        BOOST_REQUIRE(callable != nullptr);
        BOOST_TEST(callable->getVariableId("this").isInvalid());
        BOOST_TEST(callable->getClassType() == type);
        BOOST_TEST(callable->getParameterId("this") == NOMAD_INVALID_ID);
        BOOST_TEST(runtime.getScriptFunction(method->getId()) == nullptr);
        if (method->getShortName() == "identity") BOOST_TEST(method->getReturnType() == type);
        if (method->getShortName() == "echo") BOOST_TEST(method->getReturnType() == runtime.getIntegerType());
    }
    BOOST_TEST(runtime.getScriptFunctionId("echo").isInvalid());
    BOOST_TEST(runtime.getScriptFunctionId("Point.echo").isInvalid());
}

BOOST_AUTO_TEST_CASE(member_bodies_and_initializers_report_ordinary_source_errors)
{
    for (const auto* source : {
        "class Point\nvalue = 1 +\nend",
        "class Point\nfun move\nreturn 1 +\nend\nend",
        "class Point\nfun move\nreturn missing\nend\nend",
        "class Point\nfun move\nif true\nreturn 1\nend\nend\nend",
        "class Point\ninit\nreturn 1\nend\nend",
        "class Point\nfun move this:int\nend\nend",
        "class Point\nfun move\nparams this:Point\nend\nend",
        "class Point\nfun move\nthis = 1\nend\nend",
        "class Point\nfun move\nthis.value = 1\nend\nend",
        "class Point\nfun move\nreturn this.value\nend\nend",
        "class Point\nfun move\nreturn this.move()\nend\nend"
    }) {
        BOOST_TEST_CONTEXT(source) {
            LanguageTestFixture fixture;
            fixture.addFunction("main", source);
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.getErrorCount() > 0u);
            BOOST_TEST(!fixture.hasError("Internal error"));
        }
    }
    LanguageTestFixture fixture;
    fixture.addFunction("main", "class Point\nfun move\nreturn missing\nend\nend");
    BOOST_TEST(!fixture.compile());
    const auto* diagnostic = fixture.findError("Unknown identifier: missing");
    BOOST_REQUIRE(diagnostic != nullptr);
    BOOST_TEST(diagnostic->sourceName == "main.nomad");
    BOOST_TEST(diagnostic->line == 3u);
}

BOOST_AUTO_TEST_CASE(bare_member_names_remain_locals_and_initializers_resolve_normally)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Point\nvalue = 1.0\nfun move\nvalue = 2\nreturn value\nend\nend"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto* type = fixture.getRuntime().getTypeByName("Point")->asClassType();
    for (const auto* method : type->getMethods()) {
        if (method->getShortName() == "move") {
            const auto* callable = fixture.getRuntime().getScriptCallable(method->getId());
            BOOST_TEST(method->getReturnType() == fixture.getRuntime().getIntegerType());
            BOOST_TEST(callable->getVariableType(callable->getVariableId("value")) ==
                fixture.getRuntime().getIntegerType());
        }
    }
    LanguageTestFixture invalidInitializer;
    invalidInitializer.addFunction("main", "class Point\nvalue = missing\nend");
    BOOST_TEST(!invalidInitializer.compile());
    BOOST_TEST(invalidInitializer.hasError("Unknown identifier: missing"));
}

BOOST_AUTO_TEST_CASE(class_fields_are_discovered_across_branches_and_constructor_overloads)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Point\n"
        "name = \"point\"\n"
        "fun read\nreturn this.x\nend\n"
        "init enabled:bool\n"
        "if enabled\nthis.x = 1.0\nelse\nthis.y = 2\nend\n"
        "end\n"
        "init value:float\nthis.x = value\nthis.label = this.name\nend\n"
        "fun update value:float\nthis.x = value\nx = 42\nreturn x\nend\n"
        "end"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* type = runtime.getTypeByName("Point")->asClassType();
    BOOST_REQUIRE(type != nullptr);
    BOOST_REQUIRE(type->getVariables().size() == 4u);
    for (const auto* name : {"name", "x", "y", "label"}) {
        BOOST_REQUIRE(type->getVariable(name) != nullptr);
        BOOST_TEST(runtime.getVariable(type->getVariable(name)->getId()) == type->getVariable(name));
    }
    BOOST_TEST(type->getVariable("x")->getValueType() == runtime.getFloatType());
    BOOST_TEST(type->getVariable("y")->getValueType() == runtime.getIntegerType());
    BOOST_TEST(type->getVariable("label")->getValueType() == runtime.getStringType());
    for (const auto* method : type->getMethods()) {
        if (method->getShortName() == "read") {
            BOOST_TEST(method->getReturnType() == runtime.getFloatType());
        }
        if (method->getShortName() == "update") {
            BOOST_TEST(method->getReturnType() == runtime.getIntegerType());
            const auto* callable = runtime.getScriptCallable(method->getId());
            BOOST_TEST(callable->getVariableId("this.x").isInvalid());
        }
    }
}

BOOST_AUTO_TEST_CASE(field_inference_resolves_initializer_calls_and_constructor_dependencies)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Chain\n"
        "first = secondValue\nsecond = thirdValue\nthird = fourthValue\n"
        "fourth = fifthValue\nfifth = sixthValue\nsixth = 42\n"
        "init\nthis.seventh = this.first\nend\n"
        "end\n"
        "fun secondValue\nreturn thirdValue\nend\n"
        "fun thirdValue\nreturn fourthValue\nend\n"
        "fun fourthValue\nreturn fifthValue\nend\n"
        "fun fifthValue\nreturn sixthValue\nend\n"
        "fun sixthValue\nreturn 42\nend"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto* type = fixture.getRuntime().getTypeByName("Chain")->asClassType();
    BOOST_REQUIRE(type->getVariables().size() == 7u);
    for (const auto* name : {"first", "second", "third", "fourth", "fifth", "sixth"}) {
        BOOST_TEST(type->getVariable(name)->hasExplicitInitializer());
    }
    BOOST_TEST(!type->getVariable("seventh")->hasExplicitInitializer());
    for (const auto* property : type->getVariables()) {
        BOOST_TEST(property->getValueType() == fixture.getRuntime().getIntegerType());
    }
}

BOOST_AUTO_TEST_CASE(class_fields_report_conflicts_unknown_reads_and_method_only_declarations)
{
    for (const auto* source : {
        "class Point\nvalue = 1\ninit\nthis.value = \"wrong\"\nend\nend",
        "class Point\ninit enabled:bool\nif enabled\nthis.x = 1\nelse\nthis.x = 1.0\nend\nend\nend",
        "class Point\ninit value:int\nthis.x = value\nend\ninit value:float\nthis.x = value\nend\nend"
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main", source);
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(fixture.hasError("Cannot assign type"));
    }
    for (const auto* source : {
        "class Point\nfun x\nend\ninit\nthis.x = 1\nend\nend",
        "class Point\ninit\nthis.x = 1\nend\nfun x\nend\nend"
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main", source);
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(fixture.hasError("conflicts with a method"));
    }
    for (const auto* source : {
        "class Point\nfun read\nreturn this.missing\nend\nend",
        "open class Point\nfun write\nthis.missing = 1\nend\nend"
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main", source);
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(fixture.hasError("Unknown class field"));
    }
}

BOOST_AUTO_TEST_CASE(field_initializers_reject_receiver_reads_captures_and_format_expressions)
{
    for (const auto* source : {
        "class Point\nfirst = 1\nsecond = this.first\nend",
        "class Point\nvalue = this\nend",
        "class Point\nvalue = $\"{this}\"\nend",
        "class Point\nvalue = $\"{this.value + 1}\"\nend",
        "class Point\nvalue = factory fun item\nreturn this.value\nend\nend",
        "class Point\nvalue = factory fun item\nthis.value = item\nreturn item\nend\nend"
    }) {
        LanguageTestFixture fixture;
        registerCallbackTestFunctions(fixture.getRuntime());
        fixture.addFunction("main", source);
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.hasError("Field initializers cannot use or capture 'this'"));
        }
    }
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "const v1 = 23\nclass Point\nv1 = 10\nv2 = v1\nend\nreturn new Point"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    RuntimeValue result;
    fixture.getVirtualMachine().executeFunction(fixture.getRuntime().getScriptFunctionId("main"), {}, result);
    auto* object = result.asObject<ScriptObject>();
    BOOST_TEST(object->getField(0).getIntegerValue() == 10);
    BOOST_TEST(object->getField(1).getIntegerValue() == 23);
    result.freeObjectValue();
}

BOOST_AUTO_TEST_CASE(field_slots_are_owner_local_stable_and_distinct_from_catalog_ids)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class First\nx = 1\ny = \"two\"\nend\n"
        "class Second\nx = true\nend"
    );
    BOOST_TEST(fixture.compile());
    auto& runtime = fixture.getRuntime();
    const auto* first = runtime.getTypeByName("First")->asClassType();
    const auto* second = runtime.getTypeByName("Second")->asClassType();
    BOOST_REQUIRE(first->getVariable("x") != nullptr);
    BOOST_REQUIRE(first->getVariable("y") != nullptr);
    BOOST_REQUIRE(second->getVariable("x") != nullptr);
    const auto firstId = first->getVariable("x")->getId();
    const auto secondId = second->getVariable("x")->getId();
    BOOST_TEST(firstId != secondId);
    BOOST_TEST(first->getFieldIndex(firstId) == 0u);
    BOOST_TEST(second->getFieldIndex(secondId) == 0u);
    BOOST_TEST(first->getFieldIndex(first->getVariable("y")->getId()) == 1u);
    BOOST_TEST(first->getFieldIndex(secondId) == NOMAD_INVALID_INDEX);
    BOOST_TEST(first->getFieldIndex(MemberVariableId{}) == NOMAD_INVALID_INDEX);
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(first->getId(), "x", runtime.getIntegerType()) == firstId);
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(first->getId(), "later", runtime.getBooleanType()).isValid());
    BOOST_TEST(first->getFieldIndex(firstId) == 0u);
    BOOST_TEST(first->getFieldIndex(first->getVariable("later")->getId()) == 2u);
    const auto nativeId = runtime.registerNativeClassProperty(first->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "nativeValue",
        .getter = [](VirtualMachine*, RuntimeValue& value) { value = RuntimeValue{NomadInteger{1}}; },
        .setter = {},
        .documentation = ""
    });
    BOOST_REQUIRE(nativeId.isValid());
    BOOST_TEST(first->getVariable("nativeValue") == nullptr);
    const auto lastId = runtime.getTypeManager().registerScriptClassVariable(first->getId(), "last", runtime.getBooleanType());
    BOOST_REQUIRE(lastId.isValid());
    BOOST_TEST(first->getFieldIndex(lastId) == 3u);
}

BOOST_AUTO_TEST_CASE(explicit_field_declarations_link_to_property_metadata)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main", "class Point\nend");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    auto* function = runtime.getScriptCallable(runtime.getScriptFunctionId("main"));
    CompilerContext context(&fixture.getCompiler());
    Tokenizer tokens(&context, "fields.nomad", "class Point\nx = 42\nend");
    BOOST_REQUIRE(prepareMembers(context, tokens, function));
    const auto statement = parser::parseLine(&context, function, &tokens);
    const auto* declaration = dynamic_cast<const ClassDeclaration*>(statement.get());
    BOOST_REQUIRE(declaration != nullptr);
    BOOST_TEST(statement->resolve(&context, function));
    const auto* property = declaration->getType()->getVariable("x");
    BOOST_REQUIRE(property != nullptr);
    BOOST_TEST(declaration->getMembers()[0]->getMemberId() == property->getId());
    BOOST_TEST(property->getValueType() == runtime.getIntegerType());
}

BOOST_AUTO_TEST_CASE(field_reads_and_writes_capture_this_without_native_member_name_interference)
{
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    registerCallbackTestFunctions(runtime);
    const auto otherId = runtime.registerClass("Other", ClassMode::Closed);
    BOOST_REQUIRE(otherId.isValid());
    BOOST_REQUIRE(runtime.registerNativeClassProperty(otherId, {
        .valueType = runtime.getFloatType(),
        .name = "value",
        .getter = [](VirtualMachine*, RuntimeValue& value) { value = RuntimeValue{NomadFloat{1.0}}; },
        .setter = {},
        .documentation = ""
    }).isValid());
    fixture.addFunction("main",
        "class Point\nvalue = 1\n"
        "fun callback\nresult = factory fun item\nthis.value = item\nreturn this.value\nend\nreturn result\nend\n"
        "fun describe\nreturn $\"value {this.value}\"\nend\nend"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto* type = runtime.getTypeByName("Point")->asClassType();
    BOOST_REQUIRE(type->getVariable("value") != nullptr);
    BOOST_TEST(type->getVariable("value")->getValueType() == runtime.getIntegerType());
    auto foundCapture = false;
    std::vector<ScriptFunction*> functions;
    runtime.getScriptFunctions(functions);
    for (const auto* function : functions) {
        if (function->getCaptureId("this") != NOMAD_INVALID_ID) {
            BOOST_TEST(function->getCaptureType(function->getCaptureId("this")) == type);
            BOOST_TEST(function->getVariableId("this.value").isInvalid());
            foundCapture = true;
        }
    }
    BOOST_TEST(foundCapture);
}

BOOST_AUTO_TEST_CASE(member_callbacks_capture_this_and_format_placeholders_use_member_scope)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Point\n"
        "fun describe value:int\nreturn $\"value {value}\"\nend\n"
        "fun callback\nresult = receiverFactory fun\nreturn this\nend\nreturn result\nend\n"
        "end"
    );
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Parse) return;
        auto& runtime = fixture.getRuntime();
        const auto* type = runtime.getTypeByName("Point");
        const auto* callback = runtime.getTypeManager().getCallbackType({}, type);
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "receiverFactory", [](VirtualMachine*) {}, {defParameter("callback", callback, "")}, type, ""
        ).isValid());
    });
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(!fixture.hasError("Unknown identifier"));
    BOOST_TEST(!fixture.hasError("Callback return type"));
    auto& runtime = fixture.getRuntime();
    const auto* type = runtime.getTypeByName("Point")->asClassType();
    CallableId callbackMethod;
    for (const auto* method : type->getMethods()) {
        if (method->getShortName() == "describe") BOOST_TEST(method->getReturnType() == runtime.getStringType());
        if (method->getShortName() == "callback") {
            BOOST_TEST(method->getReturnType() == type);
            callbackMethod = method->getId();
        }
    }
    auto foundCapture = false;
    std::vector<ScriptFunction*> functions;
    runtime.getScriptFunctions(functions);
    for (const auto* function : functions) {
        if (function->getParentId() == callbackMethod) {
            BOOST_TEST(function->getCaptureId("this") != NOMAD_INVALID_ID);
            BOOST_TEST(function->getCaptureType(function->getCaptureId("this")) == type);
            foundCapture = true;
        }
    }
    BOOST_TEST(foundCapture);
}

BOOST_AUTO_TEST_CASE(member_bodies_use_registered_declaration_pre_parsers)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Point\nfun calculate\nconst answer = 42\nreturn answer\nend\nend"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(!fixture.hasError("Unknown identifier"));
    const auto* type = fixture.getRuntime().getTypeByName("Point")->asClassType();
    BOOST_REQUIRE(type->getMethods().size() == 2u);
    BOOST_TEST(type->getMethods()[0]->getReturnType() == fixture.getRuntime().getIntegerType());
}

BOOST_AUTO_TEST_CASE(class_receiver_never_falls_back_to_entity_context_variables)
{
    for (const auto* body : {"return this.value", "this.value = 2"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        const auto contextId = runtime.registerVariableContext(
            "entity", "this.", std::make_unique<SimpleVariableContext>()
        );
        BOOST_REQUIRE(contextId.isValid());
        const auto variableId = runtime.registerContextVariable(contextId, "this.value", runtime.getIntegerType());
        BOOST_REQUIRE(variableId.isValid());
        fixture.addFunction("main", NomadString("class Point\nfun move\n") + body + "\nend\nend");
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(fixture.hasError("Unknown class field 'value'"));
        const auto localId = runtime.getVariableContext(contextId)->getFirstVariableId();
        BOOST_TEST(!runtime.getVariableContext(contextId)->isRead(localId));
        BOOST_TEST(!runtime.getVariableContext(contextId)->isWritten(localId));
    }
}

BOOST_AUTO_TEST_CASE(external_open_class_fields_are_shared_across_functions_and_aliases)
{
    for (const auto reversed : {false, true}) {
        LanguageTestFixture fixture;
        fixture.addFunction("types", "open class Point\nend");
        fixture.addFunction(reversed ? "a" : "z",
            "fun write point:Point enabled:bool\nalias = point\nif enabled\nalias.extra = 42\nend\nend"
        );
        fixture.addFunction(reversed ? "z" : "a",
            "fun read point:Point\nreturn point.extra\nend"
        );
        CompilerContext context(&fixture.getCompiler());
        BOOST_TEST(fixture.getCompiler().compileScripts(&context));
        BOOST_TEST(context.getWarningCount() == 0u);
        const auto* type = fixture.getRuntime().getTypeByName("Point")->asClassType();
        BOOST_REQUIRE(type->getVariable("extra") != nullptr);
        BOOST_TEST(type->getVariable("extra")->getValueType() == fixture.getRuntime().getIntegerType());
        const auto* read = fixture.getRuntime().getScriptFunction(fixture.getRuntime().getScriptFunctionId("read"));
        BOOST_REQUIRE(read != nullptr);
        BOOST_TEST(read->getReturnType() == fixture.getRuntime().getIntegerType());
        const auto* write = fixture.getRuntime().getScriptFunction(fixture.getRuntime().getScriptFunctionId("write"));
        BOOST_REQUIRE(write != nullptr);
        BOOST_TEST(write->getVariableId("alias.extra").isInvalid());
        BOOST_TEST(context.getErrorCount() == 0u);
    }
}

BOOST_AUTO_TEST_CASE(external_field_inference_is_stable_across_variable_context_counts)
{
    for (const auto contextCount : {NomadIndex{0}, NomadIndex{5}}) {
        LanguageTestFixture fixture;
        for (auto contextIndex = NomadIndex{0}; contextIndex < contextCount; ++contextIndex) {
            const auto contextName = "extra" + std::to_string(contextIndex);
            BOOST_REQUIRE(fixture.getRuntime().registerVariableContext(
                contextName, contextName + ".", std::make_unique<SimpleVariableContext>()
            ).isValid());
        }

        fixture.addFunction("types", "open class Point\nend");
        fixture.addFunction("aRead", "fun read point:Point\nreturn point.extra\nend");
        fixture.addFunction("zWrite", "fun write point:Point\npoint.extra = inferredValue\nend");
        fixture.addFunction("zzValue", "fun inferredValue\nreturn 42\nend");

        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

        const auto* type = fixture.getRuntime().getTypeByName("Point")->asClassType();
        BOOST_REQUIRE(type->getVariable("extra") != nullptr);
        BOOST_TEST(type->getVariable("extra")->getValueType() == fixture.getRuntime().getIntegerType());
        const auto* read = fixture.getRuntime().getScriptFunction(fixture.getRuntime().getScriptFunctionId("read"));
        BOOST_REQUIRE(read != nullptr);
        BOOST_TEST(read->getReturnType() == fixture.getRuntime().getIntegerType());
    }
}

BOOST_AUTO_TEST_CASE(unread_external_fields_warn_once_at_the_introducing_assignment)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "open class Point\nend\n"
        "fun write point:Point\npoint.extra = 1\npoint.extra = 2\nend"
    );
    CompilerContext context(&fixture.getCompiler());
    BOOST_TEST(fixture.getCompiler().compileScripts(&context));
    BOOST_TEST(context.getWarningCount() == 1u);
    const CompilerDiagnostic* warning = nullptr;
    for (const auto& diagnostic : context.getDiagnostics()) {
        if (diagnostic.severity == CompilerDiagnosticSeverity::Warning) warning = &diagnostic;
    }
    BOOST_REQUIRE(warning != nullptr);
    BOOST_TEST(warning->message == "Externally introduced field 'Point.extra' is assigned but never read");
    BOOST_TEST(warning->sourceName == "main.nomad");
    BOOST_TEST(warning->line == 4u);
    BOOST_TEST(warning->column == 1u);
}

BOOST_AUTO_TEST_CASE(external_reads_of_never_declared_fields_are_errors_not_declarations)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "open class Point\nend\nfun read point:Point\nreturn point.missing\nend"
    );
    BOOST_TEST(!fixture.compile());
    const auto* error = fixture.findError("Unknown class field 'missing'");
    BOOST_REQUIRE(error != nullptr);
    BOOST_TEST(error->sourceName == "main.nomad");
    BOOST_TEST(error->line == 4u);
    BOOST_TEST(fixture.getRuntime().getTypeByName("Point")->asClassType()->getVariables().empty());
}

BOOST_AUTO_TEST_CASE(external_class_fields_reject_closed_types_conflicting_types_and_methods)
{
    for (const auto* source : {
        "class Point\nend\nfun write point:Point\npoint.extra = 1\nend",
        "open class Point\nend\nfun write point:Point\npoint.extra = 1\npoint.extra = \"wrong\"\nend",
        "open class Point\nfun extra\nend\nend\nfun write point:Point\npoint.extra = 1\nend"
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main", source);
        BOOST_TEST(!fixture.compile());
        BOOST_TEST((fixture.hasError("Unknown class field") || fixture.hasError("Cannot assign type") ||
            fixture.hasError("Cannot assign to method")));
    }
}

BOOST_AUTO_TEST_CASE(internal_declarations_and_reads_do_not_produce_external_unused_warnings)
{
    for (const auto& source : std::vector<NomadString>{
        "class Point\nvalue = 1\nend\nfun write point:Point\npoint.value = 2\nend",
        "open class Point\nfun read\nreturn this.extra\nend\nend\n"
            "fun write point:Point\npoint.extra = 1\nend",
        "open class Point\nend\nfun read point:Point\nreturn $\"value {point.extra}\"\nend\n"
            "fun write point:Point\npoint.extra = 1\nend"
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main", source);
        CompilerContext context(&fixture.getCompiler());
        const auto compiled = fixture.getCompiler().compileScripts(&context);
        BOOST_TEST(compiled);
        BOOST_TEST(context.getWarningCount() == 0u);
        for (const auto& diagnostic : context.getDiagnostics()) {
            BOOST_TEST(diagnostic.message.find("Unknown class field") == NomadString::npos);
        }
    }
}

BOOST_AUTO_TEST_CASE(external_fields_work_on_native_open_types_and_preserve_native_properties)
{
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    const auto id = runtime.registerClass("Host", ClassMode::Opened);
    BOOST_REQUIRE(id.isValid());
    BOOST_REQUIRE(runtime.registerNativeClassProperty(id, {
        .valueType = runtime.getIntegerType(),
        .name = "nativeValue",
        .getter = [](VirtualMachine*, RuntimeValue& value) { value = RuntimeValue{NomadInteger{1}}; },
        .setter = {},
        .documentation = ""
    }).isValid());
    fixture.addFunction("main",
        "fun use host:Host\nhost.extra = 1\nreturn host.extra + host.nativeValue\nend"
    );
    CompilerContext context(&fixture.getCompiler());
    BOOST_TEST(fixture.getCompiler().compileScripts(&context));
    BOOST_TEST(context.getWarningCount() == 0u);
    BOOST_TEST(context.getErrorCount() == 0u);
    const auto* type = runtime.getTypeByName("Host")->asClassType();
    BOOST_REQUIRE(type->getVariable("extra") != nullptr);
    BOOST_TEST(type->getFieldIndex(type->getVariable("extra")->getId()) == 0u);
    BOOST_TEST(type->getVariable("nativeValue") == nullptr);
}

BOOST_AUTO_TEST_CASE(external_fields_resolve_nested_receivers_and_captured_aliases)
{
    LanguageTestFixture fixture;
    registerCallbackTestFunctions(fixture.getRuntime());
    fixture.addFunction("main",
        "open class Inner\nend\nclass Outer\nend\n"
        "fun callback point:Inner\n"
        "result = factory fun item\npoint.extra = item\nreturn point.extra\nend\nreturn result\nend\n"
        "fun nested outer:Outer inner:Inner\nreturn outer.inner.extra\nend"
    );
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::Parse) return;
        auto& runtime = fixture.getRuntime();
        BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(
            runtime.getTypeByName("Outer")->getId(), "inner", runtime.getTypeByName("Inner")
        ).isValid());
    });
    CompilerContext context(&fixture.getCompiler());
    BOOST_TEST(fixture.getCompiler().compileScripts(&context));
    BOOST_TEST(context.getWarningCount() == 0u);
    const auto* type = fixture.getRuntime().getTypeByName("Inner")->asClassType();
    BOOST_REQUIRE(type->getVariable("extra") != nullptr);
    BOOST_TEST(context.getErrorCount() == 0u);
}

BOOST_AUTO_TEST_CASE(open_hubs_still_reject_external_member_introduction)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main", "open hub test\nv1 = 1\nend\ntest.v2 = 2");
    BOOST_TEST(!fixture.compile());
    BOOST_TEST(fixture.hasError("Hub members must be declared inside a hub block"));
}

BOOST_AUTO_TEST_CASE(stored_fields_are_not_parsed_as_other_types_native_methods)
{
    for (const auto sourceParameter : {false, true}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        const auto id = runtime.registerClass("Other", ClassMode::Closed);
        BOOST_REQUIRE(id.isValid());
        BOOST_REQUIRE(runtime.registerNativeClassMethod(id, {
            .name = "extra",
            .parameters = {{
                sourceParameter ? runtime.getLineNumberType()->getId() : runtime.getIntegerType()->getId(), "value", ""
            }},
            .returnTypeId = runtime.getIntegerType()->getId(),
            .function = [](VirtualMachine* machine) { machine->setIntegerResult(1); },
            .documentation = ""
        }).isValid());
        fixture.addFunction("main",
            "open class Point\nend\n"
            "fun read point:Point\nalias = point\nalias.extra = 42\nreturn alias.extra\nend"
        );
        CompilerContext context(&fixture.getCompiler());
        BOOST_TEST(fixture.getCompiler().compileScripts(&context));
        BOOST_TEST(context.getWarningCount() == 0u);
        BOOST_TEST(context.getErrorCount() == 0u);
        const auto* read = runtime.getScriptFunction(runtime.getScriptFunctionId("read"));
        BOOST_REQUIRE(read != nullptr);
        BOOST_TEST(read->getReturnType() == runtime.getIntegerType());
    }
}

BOOST_AUTO_TEST_CASE(missing_native_method_arguments_still_report_source_errors)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main", "value = \"text\"\nreturn value.contains");
    BOOST_TEST(!fixture.compile());
    BOOST_REQUIRE(fixture.hasError("No overload of 'value.contains' accepts 0 argument(s)"));
    BOOST_TEST(!fixture.hasError("Internal error"));
}

BOOST_AUTO_TEST_CASE(stored_property_opcodes_preserve_initializer_assignment_and_receiver_ownership) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Child\nnumber = 2\nlabel = \"child\"\nend\n"
        "class Owner\nnumber = 1\nlabel = \"owner\"\nchild = new Child\n"
        "init number:int\nthis.number = number\nend\nend\n"
        "fun replace owner:Owner\nowner.child = new Child\nreturn \"replacement\"\nend\n"
        "owner = new Owner 17\nowner.number = owner.number + owner.child.number\n"
        "owner.label = owner.label\nowner.child = owner.child\n"
        "owner.label = replace owner\nreturn owner.label");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    std::ostringstream dump;
    dumpInstructions(runtime, dump);
    for (const auto& name : {OpCodes::op_stored_property_load_r, OpCodes::op_stored_property_set,
        OpCodes::op_object_stored_property_load_r, OpCodes::op_object_stored_property_set}) {
        BOOST_TEST(dump.str().find(name) != NomadString::npos);
    }
    BOOST_TEST(dump.str().find(OpCodes::op_native_property_get) == NomadString::npos);
    BOOST_TEST(dump.str().find(OpCodes::op_native_property_set) == NomadString::npos);
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto objectsBefore = NomadObject::getLiveObjectCount();
    for (auto index = 0; index < 3; ++index) {
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE(!outcome.fault.has_value());
        BOOST_TEST(outcome.text == "replacement");
        BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
        BOOST_TEST(NomadObject::getLiveObjectCount() == objectsBefore);
    }
}

BOOST_AUTO_TEST_SUITE_END()
