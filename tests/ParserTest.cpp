// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/test/unit_test.hpp>

#include <LanguageTestFixture.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/ExpressionSyntaxGraph.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterContext.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <algorithm>
#include <utility>
#include <vector>

using namespace nomad;

BOOST_TEST_DONT_PRINT_LOG_VALUE(nomad::BinaryOperator)

BOOST_AUTO_TEST_CASE(expression_syntax_preserves_grouping_signed_tokens_and_source_boundaries_until_lowering)
{
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    Tokenizer tokens(&context, "syntax.nomad", "\n  (1 + 2) * -3 ]", 1000000000);
    BOOST_REQUIRE(tokens.nextLine());
    ExpressionSyntaxGraph graph(tokens);
    const auto root = parser::parseExpressionSyntax(&context, nullptr, &tokens, graph);
    BOOST_REQUIRE(root.isValid());
    BOOST_TEST(!context.hasError());
    BOOST_TEST(tokens.is("]"));
    const auto& node = graph.getNode(root);
    const auto* product = std::get_if<BinaryExpressionSyntax>(&node.value);
    BOOST_REQUIRE(product != nullptr);
    BOOST_TEST(product->operation == BinaryOperator::Star);
    const auto* group = std::get_if<GroupExpressionSyntax>(&graph.getNode(product->left).value);
    BOOST_REQUIRE(group != nullptr);
    const auto* sum = std::get_if<BinaryExpressionSyntax>(&graph.getNode(group->expression).value);
    BOOST_REQUIRE(sum != nullptr);
    BOOST_TEST(sum->operation == BinaryOperator::Plus);
    const auto* signedLiteral = std::get_if<IntegerExpressionSyntax>(&graph.getNode(product->right).value);
    BOOST_REQUIRE(signedLiteral != nullptr);
    BOOST_TEST(signedLiteral->value == -3);
    const auto begin = tokens.getPosition(node.begin);
    const auto end = tokens.getEndPosition(node.end);
    BOOST_TEST(begin.line == 1000000001u);
    BOOST_TEST(begin.column == 3u);
    BOOST_TEST(end.line == begin.line);
    BOOST_TEST(end.column == 15u);
    const auto expression = graph.lower(root);
    BOOST_REQUIRE(expression != nullptr);
    BOOST_TEST(expression->getType() == nullptr);
    BOOST_TEST(expression->getEndLine() == end.line);
    BOOST_TEST(expression->getEndColumn() == end.column);
    BOOST_REQUIRE(expression->resolve(&context, nullptr));
    BOOST_TEST(expression->getValue().getIntegerValue() == -9);
    BOOST_CHECK_THROW(static_cast<void>(graph.lower(root)), NomadBug);
}

BOOST_AUTO_TEST_CASE(expression_syntax_capture_and_lowering_do_not_execute_nested_call_arguments)
{
    Runtime runtime;
    std::vector<NomadInteger> calls;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "syntax.record",
        [&](const NomadInteger value) {
            calls.push_back(value);

            return value;
        },
        {{"value", ""}},
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "syntax.combine",
        [](const NomadInteger first, const NomadInteger second) { return first * 10 + second; },
        {{"first", ""}, {"second", ""}},
        ""
    ).isValid());
    auto compiler = runtime.createCompiler();
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    InterpreterContext evaluation(interpreter);
    CompilerContext context(compiler.get(), {}, CompilerMode::Interpreter, &evaluation);
    Tokenizer tokens(&context, "syntax.nomad", "syntax.combine (syntax.record 1) (syntax.record 2)");
    BOOST_REQUIRE(tokens.nextLine());
    ExpressionSyntaxGraph graph(tokens);
    const auto root = parser::parseExpressionSyntax(&context, nullptr, &tokens, graph);
    BOOST_REQUIRE(root.isValid());
    BOOST_TEST(calls.empty());
    const auto* call = std::get_if<FunctionCallExpressionSyntax>(&graph.getNode(root).value);
    BOOST_REQUIRE(call != nullptr);
    BOOST_REQUIRE(call->arguments.size() == 2u);
    for (const auto& argument : call->arguments) {
        const auto* index = std::get_if<ExpressionSyntaxId>(&argument.value);
        BOOST_REQUIRE(index != nullptr);
        BOOST_TEST(std::holds_alternative<GroupExpressionSyntax>(graph.getNode(*index).value));
    }

    const auto expression = graph.lower(root);
    BOOST_TEST(calls.empty());
    BOOST_REQUIRE(expression->resolve(&context, nullptr));
    BOOST_TEST(calls.empty());
    BOOST_TEST(expression->evaluate(evaluation).getValue().getIntegerValue() == 12);
    BOOST_TEST(calls == std::vector<NomadInteger>({2, 1}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(expression_syntax_lowering_preserves_callback_and_format_preparation_identity)
{
    CompilerOptions options;
    options.setAssertionsEnabled(false);
    nomad::test::LanguageTestFixture fixture(options);
    auto& runtime = fixture.getRuntime();
    std::vector<CallableId> callbacks;
    auto preparedFormats = NomadIndex{0};
    fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
        if (phase != CompilationPhase::PrepareFormatStrings && phase != CompilationPhase::Resolve) {
            return;
        }

        std::vector<ScriptFunction*> functions;
        runtime.getScriptFunctions(functions);
        if (phase == CompilationPhase::PrepareFormatStrings) {
            for (const auto* function : functions) {
                if (
                    function->getParameterCount() == 1 &&
                    (function->getParameterName(0) == "syntaxHubValue" ||
                        function->getParameterName(0) == "syntaxAmount")
                ) {
                    callbacks.push_back(function->getId());
                }
            }
        } else {
            for (const auto* function : functions) {
                if (std::ranges::find(callbacks, function->getParentId()) != callbacks.end()) {
                    ++preparedFormats;
                }
            }
        }
    });
    fixture.addFunction("main",
        "delegate Describe value:int return string\n"
        "fun retain operation:Describe\nreturn operation\nend\n"
        "hub syntax\n"
        "description = retain fun syntaxHubValue\n"
        "assert false\nreturn $\"value={syntaxHubValue + 0}\"\nend\nend\n"
        "class Counter\nvalue = 40\n"
        "fun describe\nreturn retain fun syntaxAmount\n"
        "assert false\nreturn $\"sum={this.value + syntaxAmount}\"\nend\nend\nend\n"
        "fun hubText\nreturn Describe.invoke syntax.description 7\nend\n"
        "operation = (new Counter).describe\nreturn Describe.invoke operation 2"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    BOOST_TEST(callbacks.size() == 2u);
    BOOST_TEST(preparedFormats == 2u);
    const auto main = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!main.fault.has_value(), main.fault.value_or(""));
    BOOST_TEST(main.text == "sum=42");
    const auto hub = fixture.execute("hubText");
    BOOST_REQUIRE_MESSAGE(!hub.fault.has_value(), hub.fault.value_or(""));
    BOOST_TEST(hub.text == "value=7");
}

BOOST_AUTO_TEST_CASE(block_discovery_preserves_builtin_statement_forms) {
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    const auto checkBlockCount = [&](const NomadString& source, const NomadIndex expected) {
        BOOST_TEST_CONTEXT(source) {
            CompilerContext context(compiler.get());
            Tokenizer tokens(&context, "blocks.nomad", source);
            (void)tokens.nextLine();
            BOOST_TEST(parser::countBlockOpenings(compiler.get(), &tokens) == expected);
            BOOST_TEST(!context.hasError());
        }
    };
    checkBlockCount("", 0);
    checkBlockCount("while true", 1);
    checkBlockCount("until false", 1);
    checkBlockCount("do", 1);
    checkBlockCount("for index in range 1 2", 1);
    checkBlockCount("hub Model", 1);
    checkBlockCount("class Point", 1);
    checkBlockCount("struct Point", 1);
    checkBlockCount("enum Color", 1);
    checkBlockCount("open hub Model", 1);
    checkBlockCount("open class Point", 1);
    checkBlockCount("open struct Point", 0);
    checkBlockCount("open", 0);
    checkBlockCount("open \"class\"", 0);
    checkBlockCount("fun process", 1);
    checkBlockCount("callback = factory fun value", 1);
    checkBlockCount("invoke fun first fun second", 2);
    checkBlockCount("if predicate fun value", 2);
    checkBlockCount("if true", 1);
    checkBlockCount("if true break", 0);
    checkBlockCount("if false continue", 0);
    checkBlockCount("if \"break\" == \"continue\"", 1);
    checkBlockCount("if $\"break {value} continue\" == value", 1);
    checkBlockCount("if true # continue fun", 1);
    checkBlockCount("else if true", 0);
    checkBlockCount("invoke then value", 0);
    checkBlockCount("end", 0);
    checkBlockCount("end while true", 0);
    checkBlockCount("end until false", 0);
    checkBlockCount("end fun", 0);
    checkBlockCount("value = \"fun\"", 0);
    checkBlockCount("value = $\"fun {value} struct if\"", 0);
    checkBlockCount("\"fun\"", 0);
    checkBlockCount("# fun while class", 0);
}

BOOST_AUTO_TEST_CASE(parser_reports_expression_errors_without_throwing)
{
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    Tokenizer tokens(&context, "test.nomad", "1 + (2 * 3");

    std::unique_ptr<Expression> expression;
    BOOST_REQUIRE_NO_THROW(expression = parser::parseExpression(&context, nullptr, &tokens));

    BOOST_TEST(expression == nullptr);
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getFirstError()->message == "Expected ')'");
}

BOOST_AUTO_TEST_CASE(parser_reports_unknown_statement)
{
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    Tokenizer tokens(&context, "test.nomad", "missing 1");

    auto statement = parser::parseLine(&context, nullptr, &tokens);

    BOOST_TEST(statement == nullptr);
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getFirstError()->message == "Unknown statement, native function or function name: 'missing'");
}

BOOST_AUTO_TEST_CASE(statement_expression_parser_checks_syntax_without_resolving_or_evaluating_it)
{
    Runtime runtime;
    auto calls = 0;
    const auto valueId = runtime.registerNativeFunction("input.value", [&](VirtualMachine* machine) {
        ++calls;
        machine->setIntegerResult(17);
    }, {}, runtime.getIntegerType(), "");
    const auto voidId = runtime.registerNativeFunction("input.void", [&](VirtualMachine*) {
        ++calls;
    }, {}, runtime.getVoidType(), "");
    BOOST_REQUIRE(valueId.isValid() && voidId.isValid());
    const auto bodyId = runtime.registerScriptFunction("expressionBody", "console:parse", "");
    BOOST_REQUIRE(bodyId.isValid());
    auto* function = runtime.getScriptFunction(bodyId);
    const std::pair<NomadString, bool> cases[]{
        {"1 + 2", true},
        {"missing", true},
        {"input.value", true},
        {"input.void", true},
        {"1 +", false},
        {"1 + 2 3", false},
        {"value = input.value", false}
    };
    for (const auto& [source, expectedSuccess] : cases) {
        BOOST_TEST_CONTEXT(source) {
            auto compiler = runtime.createCompiler();
            CompilerContext context(compiler.get());
            Tokenizer tokens(&context, "console:parse", source);
            BOOST_REQUIRE(tokens.nextLine());
            const auto expression = parser::parseStatementExpression(&context, function, &tokens);
            BOOST_TEST((expression != nullptr) == expectedSuccess);
            BOOST_TEST(context.hasError() == !expectedSuccess);
            BOOST_TEST(calls == 0);
        }

    }

    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    CompilerContext otherContext(compiler.get());
    Tokenizer tokens(&otherContext, "console:other", "1 + 2");
    BOOST_CHECK_THROW(
        static_cast<void>(parser::parseStatementExpression(&context, function, &tokens)),
        NomadBug
    );
}

BOOST_AUTO_TEST_CASE(parser_recovers_after_errors_inside_blocks)
{
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    Tokenizer tokens(
        &context,
        "test.nomad",
        "if 1 == 1\n"
        "    missing 1\n"
        "    first = 1 +\n"
        "    second = 2\n"
        "end\n"
        "third = 3"
    );

    std::vector<std::unique_ptr<Statement>> statements;
    while (tokens.nextLine()) {
        statements.push_back(parser::parseLine(&context, nullptr, &tokens));
    }

    // The `if` statement is dropped, but its body and `end` are consumed so `third` still parses.
    BOOST_REQUIRE_EQUAL(statements.size(), 2);
    BOOST_TEST(statements[0] == nullptr);
    BOOST_TEST(statements[1] != nullptr);

    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 2);
    const auto diagnostics = context.getDiagnostics();
    BOOST_TEST(diagnostics[0].message == "Unknown statement, native function or function name: 'missing'");
    BOOST_TEST(diagnostics[0].line == 2);
    BOOST_TEST(diagnostics[1].message == "Unexpected end of line");
    BOOST_TEST(diagnostics[1].line == 3);
}

BOOST_AUTO_TEST_CASE(parser_reports_unclosed_blocks)
{
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    Tokenizer tokens(&context, "test.nomad", "if 1 == 1\n    first = 1");

    BOOST_REQUIRE(tokens.nextLine());
    auto statement = parser::parseLine(&context, nullptr, &tokens);

    BOOST_TEST(statement == nullptr);
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getFirstError()->message == "Unexpected end of file");
}

BOOST_AUTO_TEST_CASE(compile_functions_reports_parse_errors_with_location)
{
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"broken", {"broken.nomad", "total = 1\ntotal = (2"}}}, {}});

    bool compiled = true;
    BOOST_REQUIRE_NO_THROW(compiled = compiler->compileFunctions(&context));

    BOOST_TEST(!compiled);
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    const auto error = context.getFirstError();
    BOOST_TEST(error->message == "Expected ')'");
    BOOST_TEST(error->sourceName == "broken.nomad");
    BOOST_TEST(error->line == 2);
}

BOOST_AUTO_TEST_CASE(interpreter_context_reports_parse_errors)
{
    Runtime runtime;
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);

    BOOST_TEST(!context.getInterpreter().execute("score = (1 + 2", context));
    BOOST_REQUIRE(context.getFirstError().has_value());
    BOOST_TEST(context.getFirstError()->message == "Expected ')'");
    BOOST_TEST(context.getVariableValue("score") == nullptr);

    BOOST_TEST(!context.getInterpreter().execute("1 +", context));
    BOOST_REQUIRE(context.getFirstError().has_value());
    BOOST_TEST(context.getFirstError()->message == "Unexpected end of line");

    BOOST_TEST(context.getInterpreter().execute("score = 3", context));
    BOOST_TEST(!context.hasError());
}

BOOST_AUTO_TEST_CASE(parser_rejects_tokenizer_from_another_context)
{
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext tokenizerContext(compiler.get());
    CompilerContext parserContext(compiler.get());
    Tokenizer tokens(&tokenizerContext, "test.nomad", "score = 1");

    BOOST_CHECK_THROW((void)parser::parseLine(&parserContext, nullptr, &tokens), NomadBug);
}

BOOST_AUTO_TEST_CASE(compiler_context_reports_at_tokenizer_position)
{
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    Tokenizer tokens(&context, "test.nomad", "first = 1\nsecond = 2");

    BOOST_REQUIRE(tokens.nextLine());
    BOOST_REQUIRE(tokens.nextLine());
    (void)tokens.next();
    context.addWarning("Warning at tokenizer", &tokens);
    context.addError("Error at tokenizer", &tokens);

    BOOST_REQUIRE_EQUAL(context.getDiagnostics().size(), 2);
    for (const auto& diagnostic : context.getDiagnostics()) {
        BOOST_TEST(diagnostic.line == tokens.getLineIndex());
        BOOST_TEST(diagnostic.column == tokens.getColumnIndex());
    }
    BOOST_TEST(context.getFirstError()->message == "Error at tokenizer");
}

BOOST_AUTO_TEST_CASE(compile_functions_stops_after_pass_with_errors)
{
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    // The `fun` header is invalid, so its body must not be parsed as top-level code.
    compiler->registerSources(&context, {{
        {"broken", {"broken.nomad", "fun 1\n    total = missing\nend"}},
        {"other", {"other.nomad", "fun 2\nend"}}
    }, {}});

    BOOST_TEST(!compiler->compileFunctions(&context));

    // Both pre-parse errors are reported; the parse pass does not run.
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 2);
    BOOST_TEST(context.getDiagnostics()[0].sourceName == "broken.nomad");
    BOOST_TEST(context.getDiagnostics()[0].line == 1);
    BOOST_TEST(context.getDiagnostics()[1].sourceName == "other.nomad");
}
