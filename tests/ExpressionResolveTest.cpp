// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/test/unit_test.hpp>

#include <nomad/compiler/Argument.hpp>
#include <nomad/compiler/CallNode.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/SyntaxTree.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterContext.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

using namespace nomad;

BOOST_AUTO_TEST_CASE(function_call_nodes_retain_the_resolved_target_across_catalog_growth)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    auto selectedCalls = 0;
    const auto parameters = std::vector<Parameter>{defParameter("value", runtime.getIntegerType(), "")};
    runtime.registerNativeFunction("pick", [&selectedCalls](VirtualMachine* machine) {
        ++selectedCalls;
        machine->setIntegerResult(11);
    }, parameters, runtime.getIntegerType(), "");
    runtime.registerNativeFunction("pick", [](VirtualMachine* machine) {
        machine->setIntegerResult(22);
    }, {defParameter("value", runtime.getStringType(), "")}, runtime.getIntegerType(), "");

    FunctionCallExpression expression(nullptr, 1, 0, "pick");
    expression.addArgument(createExpressionArgument(1, 5, runtime.getIntegerType(),
        std::make_unique<IntegerLiteral>(nullptr, 1, 5, 1)));
    FunctionCallStatementNode statement(1, 0, "pick");
    statement.addArgument(createExpressionArgument(1, 5, runtime.getIntegerType(),
        std::make_unique<IntegerLiteral>(nullptr, 1, 5, 1)));
    BOOST_REQUIRE(expression.resolve(&context, nullptr));
    BOOST_REQUIRE(statement.resolve(&context, nullptr));

    BOOST_REQUIRE(runtime.registerNativeFunction("pick", [](VirtualMachine* machine) {
        machine->setIntegerResult(33);
    }, {defParameter("value", runtime.getFloatType(), "")}, runtime.getIntegerType(), "").isValid());

    auto machine = runtime.createVirtualMachine();
    const Interpreter evaluationEvaluator(*machine);
    InterpreterContext evaluation(evaluationEvaluator);
    const auto result = expression.evaluate(evaluation);
    BOOST_REQUIRE(!evaluation.hasError());
    BOOST_TEST(result.getValue().getIntegerValue() == 11);
    const auto statementResult = statement.evaluate(evaluation);
    BOOST_TEST(statementResult.getType()->isVoid());
    BOOST_TEST(evaluation.getResult() == nullptr);
    BOOST_TEST(!evaluation.hasError());
    BOOST_TEST(selectedCalls == 2);
}

BOOST_AUTO_TEST_CASE(expression_resolve_reports_unknown_identifier_without_throwing)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    ScriptFunction function(CallableId::INVALID, "test", "", "");
    CompilerContext context(compiler.get());

    IdentifierExpression expression(nullptr, 3, 7, "missing");

    NomadBoolean resolved = true;
    BOOST_REQUIRE_NO_THROW(resolved = expression.resolve(&context, &function));
    BOOST_TEST(!resolved);
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);

    const auto& diagnostic = context.getDiagnostics().front();
    BOOST_TEST((diagnostic.severity == CompilerDiagnosticSeverity::Error));
    BOOST_TEST(diagnostic.message == "Unknown identifier: missing");
    BOOST_TEST(diagnostic.line == 3);
    BOOST_TEST(diagnostic.column == 7);
}

BOOST_AUTO_TEST_CASE(statement_resolve_reports_errors_in_call_arguments)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    ScriptFunction function(CallableId::INVALID, "test", "", "");
    CompilerContext context(compiler.get());

    const auto nativeId = runtime.registerNativeFunction(
        "log", [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
    );
    const auto* nativeFunction = runtime.getNativeFunction(nativeId);
    BOOST_REQUIRE(nativeFunction != nullptr);

    FunctionCallStatementNode statement(1, 0, nativeFunction->getQualifiedName());
    statement.addArgument(createExpressionArgument(
        1,
        4,
        runtime.getIntegerType(),
        std::make_unique<IdentifierExpression>(nullptr, 1, 4, "missing")
    ));

    NomadBoolean resolved = true;
    BOOST_REQUIRE_NO_THROW(resolved = statement.resolve(&context, &function));
    BOOST_TEST(!resolved);
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);

    const auto error = context.getFirstError();
    BOOST_REQUIRE(error.has_value());
    BOOST_TEST(error->message == "Unknown identifier: missing");
    BOOST_TEST(error->line == 1);
    BOOST_TEST(error->column == 4);
}

BOOST_AUTO_TEST_CASE(statement_list_resolve_reports_every_failing_statement)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    ScriptFunction function(CallableId::INVALID, "test", "", "");
    CompilerContext context(compiler.get());

    StatementList statements;
    statements.addStatement(std::make_unique<AssignmentStatement>(
        0, 0, "first", std::make_unique<IdentifierExpression>(nullptr, 0, 8, "missingFirst")
    ));
    statements.addStatement(std::make_unique<AssignmentStatement>(
        1, 0, "second", std::make_unique<IdentifierExpression>(nullptr, 1, 9, "missingSecond")
    ));

    BOOST_TEST(!statements.resolve(&context, &function));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 2);
    BOOST_TEST(context.getDiagnostics()[0].message == "Unknown identifier: missingFirst");
    BOOST_TEST(context.getDiagnostics()[1].message == "Unknown identifier: missingSecond");
}

BOOST_AUTO_TEST_CASE(assignment_resolve_reports_function_variable_type_mismatch)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    ScriptFunction function(CallableId::INVALID, "test", "", "");
    function.registerVariable("score", runtime.getIntegerType());
    CompilerContext context(compiler.get());

    AssignmentStatement statement(2, 3, "score", std::make_unique<StringLiteral>(nullptr, 2, 11, "ten"));

    NomadBoolean resolved = true;
    BOOST_REQUIRE_NO_THROW(resolved = statement.resolve(&context, &function));
    BOOST_TEST(!resolved);
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);

    const auto error = context.getFirstError();
    BOOST_REQUIRE(error.has_value());
    BOOST_TEST(error->message.find("Cannot assign value of type") != NomadString::npos);
    BOOST_TEST(error->line == 2);
    BOOST_TEST(error->column == 3);
}

BOOST_AUTO_TEST_CASE(compile_functions_reports_resolve_errors_from_every_function)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{
        "broken", {"broken.nomad", "total = missing + 1"}
    }, {"other", {"other.nomad", "count = 1\ncount = alsoMissing"}}}, {}});

    bool compiled = true;
    BOOST_REQUIRE_NO_THROW(compiled = compiler->compileFunctions(&context));

    BOOST_TEST(!compiled);
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 2);
    BOOST_TEST(context.getDiagnostics()[0].message == "Unknown identifier: missing");
    BOOST_TEST(context.getDiagnostics()[0].sourceName == "broken.nomad");
    BOOST_TEST(context.getDiagnostics()[1].message == "Unknown identifier: alsoMissing");
    BOOST_TEST(context.getDiagnostics()[1].sourceName == "other.nomad");
    BOOST_TEST(context.getDiagnostics()[1].line == 2);
}

namespace {

[[nodiscard]] bool startsWith(const NomadString& text, const NomadString& prefix) {
    return text.rfind(prefix, 0) == 0;
}

} // namespace

BOOST_AUTO_TEST_CASE(compile_functions_infers_return_type_of_function_resolved_later)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{
        {"a", {"a.nomad", "total = b\nnext = total + 1"}},
        {"b", {"b.nomad", "return 42"}}
    }, {}});

    BOOST_TEST(compiler->compileFunctions(&context));
    BOOST_TEST(context.getErrorCount() == 0);
    BOOST_TEST(runtime.getScriptFunction(runtime.getScriptFunctionId("b"))->getReturnType() == runtime.getIntegerType());
}

BOOST_AUTO_TEST_CASE(compile_functions_infers_recursive_return_type_from_later_return)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"countdown", {"countdown.nomad", "value = countdown\nreturn 1"}}}, {}});

    BOOST_TEST(compiler->compileFunctions(&context));
    BOOST_TEST(context.getErrorCount() == 0);
}

BOOST_AUTO_TEST_CASE(compile_functions_infers_return_chain_declared_in_reverse_order)
{
    constexpr auto chainLength = 64;
    std::vector<ScriptSource> sources;
    for (auto index = 0; index < chainLength; ++index) {
        const auto name = "f" + std::to_string(index);
        const auto body = index + 1 < chainLength ? "return f" + std::to_string(index + 1) : std::string("return 42");

        sources.push_back({name, {name + ".nomad", body}});
    }

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {sources, {}});

    BOOST_TEST(compiler->compileFunctions(&context));
    BOOST_TEST(context.getErrorCount() == 0);
    BOOST_TEST(runtime.getScriptFunction(runtime.getScriptFunctionId("f0"))->getReturnType() == runtime.getIntegerType());
}

BOOST_AUTO_TEST_CASE(verifier_rejects_control_flow_that_joins_with_different_stack_depths)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto functionId = runtime.registerScriptFunction("unbalanced", "unbalanced.nomad", "");
    auto* function = runtime.getScriptFunction(functionId);
    function->setReturnType(runtime.getVoidType());
    auto compiler = runtime.createCompiler();

    const auto base = runtime.getInstructions().size();
    function->setFunctionStart(base);
    compiler->addOpCode(OpCodes::op_jump_if_false);
    compiler->addIndex(base + 5);
    compiler->addOpCode(OpCodes::op_push_r);
    compiler->addOpCode(OpCodes::op_jump);
    compiler->addIndex(base + 5);
    compiler->addOpCode(OpCodes::op_return);
    function->setFunctionEnd(runtime.getInstructions().size());

    BOOST_CHECK_THROW(Compiler::computeReservedStackSlots(runtime, *function), NomadBug);
}

BOOST_AUTO_TEST_CASE(compile_functions_reports_recursive_function_without_typed_return)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"loop", {"loop.nomad", "return loop"}}}, {}});

    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(startsWith(context.getDiagnostics()[0].message, "Cannot infer return type of recursive function 'loop'"));
    BOOST_TEST(context.getDiagnostics()[0].sourceName == "loop.nomad");
}

BOOST_AUTO_TEST_CASE(compile_functions_reports_return_type_mismatch_while_resolving)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"mixed", {"mixed.nomad", "if true\n    return 1\nend\nreturn true"}}}, {}});

    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(startsWith(context.getDiagnostics()[0].message, "Invalid return statement"));
    BOOST_TEST(context.getDiagnostics()[0].line == 4);
}

BOOST_AUTO_TEST_CASE(compile_functions_treats_function_without_return_as_void)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{
        {"noValue", {"noValue.nomad", "x = 1"}},
        {"user", {"user.nomad", "y = noValue"}}
    }, {}});

    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getDiagnostics()[0].message == "Function 'noValue' does not return a value");
    BOOST_TEST(runtime.getScriptFunction(runtime.getScriptFunctionId("noValue"))->getReturnType() == runtime.getVoidType());
}

BOOST_AUTO_TEST_CASE(compile_functions_reports_non_boolean_if_condition_while_resolving)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"condition", {"condition.nomad", "x = 1\nif x\nend"}}}, {}});

    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getDiagnostics()[0].message == "If statement condition must be a boolean expression");
    BOOST_TEST(context.getDiagnostics()[0].line == 2);
}

BOOST_AUTO_TEST_CASE(compile_functions_reports_format_string_errors_with_location)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"format", {"format.nomad", "x = 1\ntext = $\"value {missing}\""}}}, {}});

    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getDiagnostics()[0].message == "Unknown identifier in format string: missing");
    BOOST_TEST(context.getDiagnostics()[0].sourceName == "format.nomad");
    BOOST_TEST(context.getDiagnostics()[0].line == 2);
}

BOOST_AUTO_TEST_CASE(expression_resolve_reports_unknown_function_without_implementation_distinction)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());

    FunctionCallExpression expression(nullptr, 1, 2, "missingNativeFunction");

    BOOST_TEST(!expression.resolve(&context, nullptr));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getDiagnostics().front().message == "Unknown function 'missingNativeFunction'");
}

BOOST_AUTO_TEST_CASE(format_expression_parse_diagnostic_uses_host_source_column)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"formatSyntax", {"formatSyntax.nomad",
        "x = 1\ntext = $\"line\\n{x + (2}\""}}}, {}});

    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getFirstError()->sourceName == "formatSyntax.nomad");
    BOOST_TEST(context.getFirstError()->line == 2);
    BOOST_TEST(context.getFirstError()->message == "Expected ')'");
}

BOOST_AUTO_TEST_CASE(format_expression_empty_placeholder_uses_raw_source_offset)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"formatEmpty", {"formatEmpty.nomad",
        "x = 1\ntext = $\"line\\n{}\""}}}, {}});

    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getFirstError()->sourceName == "formatEmpty.nomad");
    BOOST_TEST(context.getFirstError()->line == 2);
    BOOST_TEST(context.getFirstError()->column == 16);
    BOOST_TEST(context.getFirstError()->message == "Empty placeholder in format string");
}

BOOST_AUTO_TEST_CASE(format_expression_infers_return_type_and_captures_before_compilation)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"formatCapture", {"formatCapture.nomad",
        "params value:int\nlocal = 2\nreturn $\"{value + local}\""}}}, {}});
    const auto hostId = runtime.getScriptFunctionId("formatCapture");

    BOOST_REQUIRE(compiler->compileFunctions(&context));
    BOOST_TEST(context.getErrorCount() == 0);

    std::vector<ScriptFunction*> functions;
    runtime.getScriptFunctions(functions);
    auto generatedCount = NomadIndex{0};
    for (const auto* function : functions) {
        if (function->getParentId() == hostId) {
            ++generatedCount;
            BOOST_TEST(function->getReturnType() == runtime.getIntegerType());
            BOOST_TEST(function->getCaptureCount() == 2);
            BOOST_TEST(function->getCaptureId("value") != NOMAD_INVALID_ID);
            BOOST_TEST(function->getCaptureId("local") != NOMAD_INVALID_ID);
        }
    }
    BOOST_TEST(generatedCount == 1);
}

BOOST_AUTO_TEST_CASE(expression_resolve_reports_unknown_function)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());

    FunctionCallExpression expression(nullptr, 1, 2, "missingFunction");

    BOOST_TEST(!expression.resolve(&context, nullptr));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);
    BOOST_TEST(context.getDiagnostics().front().message == "Unknown function 'missingFunction'");
}

BOOST_AUTO_TEST_CASE(expression_resolve_reports_invalid_binary_fold)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());

    BinaryExpression expression(
        nullptr,
        4,
        5,
        BinaryOperator::Plus,
        std::make_unique<BooleanLiteral>(nullptr, 4, 5, true),
        std::make_unique<IntegerLiteral>(nullptr, 4, 12, 1)
    );

    NomadBoolean resolved = true;
    BOOST_REQUIRE_NO_THROW(resolved = expression.resolve(&context, nullptr));
    BOOST_TEST(!resolved);
    BOOST_TEST(!expression.isParsed());
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1);

    const auto& diagnostic = context.getDiagnostics().front();
    BOOST_TEST(diagnostic.message.starts_with("Invalid binary operator '"));
    BOOST_TEST(diagnostic.line == 4);
    BOOST_TEST(diagnostic.column == 5);
}

BOOST_AUTO_TEST_CASE(expression_resolve_folds_constant_expressions)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());

    BinaryExpression expression(
        nullptr,
        0,
        0,
        BinaryOperator::Star,
        std::make_unique<IntegerLiteral>(nullptr, 0, 0, 6),
        std::make_unique<IntegerLiteral>(nullptr, 0, 0, 7)
    );

    BOOST_TEST(expression.resolve(&context, nullptr));
    BOOST_TEST(!context.hasError());
    BOOST_TEST(expression.isParsed());
    BOOST_TEST(expression.getValue().getIntegerValue() == 42);
}
