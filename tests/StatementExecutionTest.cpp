// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/test/unit_test.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/LoopStatement.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/SyntaxTree.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

using namespace nomad;

namespace {

class ExecutableTestStatement : public Statement {
public:
    ExecutableTestStatement():
        Statement(0, 0)
    {
    }

protected:
    [[nodiscard]] InterpreterValue onEvaluate(InterpreterContext& context) const override {
        return InterpreterValue(context.getRuntime()->getVoidType(), RuntimeValue{});
    }
};

std::unique_ptr<Statement> parseExecutableTestStatement(
    CompilerContext* /*context*/,
    ScriptCallableBase* /*function*/,
    Tokenizer* /*tokens*/
) {
    return std::make_unique<ExecutableTestStatement>();
}

std::vector<PreParsePhase> preParsePhases;

bool preParseTestStatement(CompilerContext*, ScriptCallableBase*, Tokenizer*, const PreParsePhase phase) {
    preParsePhases.push_back(phase);
    return true;
}

template<typename Node>
void resolveForInterpreter(Compiler* compiler, Node& node) {
    CompilerContext compilerContext(compiler, {}, CompilerMode::Interpreter);
    BOOST_REQUIRE(node.resolve(&compilerContext, nullptr));
}

} // namespace

BOOST_AUTO_TEST_CASE(statement_execution_assigns_interpreter_local_variables)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext compilerContextForStatements(compiler.get(), {}, CompilerMode::Interpreter);
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    StatementList statements;
    context.setResult(runtime.getIntegerType(), RuntimeValue{NomadInteger{99}});

    statements.addStatement(std::make_unique<AssignmentStatement>(
        0,
        0,
        "score",
        std::make_unique<BinaryExpression>(
            nullptr,
            0,
            0,
            BinaryOperator::Plus,
            std::make_unique<IntegerLiteral>(nullptr, 0, 0, 12),
            std::make_unique<IntegerLiteral>(nullptr, 0, 0, 5)
        )
    ));

    BOOST_REQUIRE(statements.resolve(&compilerContextForStatements, nullptr));
    const auto result = statements.evaluate(context);

    const auto* score = context.getVariableValue("score");
    BOOST_REQUIRE(score != nullptr);
    BOOST_TEST(context.getVariableType("score") == runtime.getIntegerType());
    BOOST_TEST(score->getIntegerValue() == 17);
    BOOST_TEST(result.getType() == runtime.getIntegerType());
    BOOST_TEST(result.getValue().getIntegerValue() == 17);
    BOOST_REQUIRE(context.getResult() != nullptr);
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 99);
}

BOOST_AUTO_TEST_CASE(statement_execution_allows_assignment_type_changes)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    context.setVariable("score", runtime.getIntegerType(), RuntimeValue{NomadInteger{12}});

    AssignmentStatement assignment(
        0,
        0,
        "score",
        std::make_unique<BooleanLiteral>(nullptr, 0, 0, true)
    );

    resolveForInterpreter(compiler.get(), assignment);
    const auto result = assignment.evaluate(context);
    BOOST_TEST(result.getValue().getBooleanValue());

    const auto* score = context.getVariableValue("score");
    BOOST_REQUIRE(score != nullptr);
    BOOST_TEST(context.getVariableType("score") == runtime.getBooleanType());
    BOOST_TEST(score->getBooleanValue());
}

BOOST_AUTO_TEST_CASE(statement_evaluation_defaults_to_unsupported)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    compiler->registerParseStatementFn(
        "supported", 
        StatementAvailability::Both, 
        parseExecutableTestStatement
    );

    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    CompilerContext supportedTokenizerContext(compiler.get(), {}, CompilerMode::Interpreter);
    Tokenizer supportedTokenizer(&supportedTokenizerContext, "test.nomad", "supported");
    auto supported = parser::parseStatement(&supportedTokenizerContext, nullptr, &supportedTokenizer);
    BOOST_REQUIRE(supported != nullptr);
    BOOST_CHECK_NO_THROW(supported->evaluate(context));

    Statement unsupported(0, 0);
    BOOST_CHECK_THROW(unsupported.evaluate(context), AstException);
    BOOST_TEST(context.getResult() == nullptr);
}

BOOST_AUTO_TEST_CASE(statement_availability_is_enforced_from_registration)
{
    for (const auto availability : {
        StatementAvailability::Compiler, StatementAvailability::Interpreter, StatementAvailability::Both
    }) {
        for (const auto mode : {CompilerMode::Script, CompilerMode::Interpreter}) {
            const auto runtimeOwner = Runtime::create();
            auto& runtime = *runtimeOwner;
            auto compiler = runtime.createCompiler();
            compiler->registerParseStatementFn("custom", availability, parseExecutableTestStatement);
            CompilerContext context(compiler.get(), {}, mode);
            Tokenizer tokens(&context, "availability.nomad", "custom");
            const auto statement = parser::parseStatement(&context, nullptr, &tokens);
            const auto allowed = availability == StatementAvailability::Both ||
                (mode == CompilerMode::Script && availability == StatementAvailability::Compiler) ||
                (mode == CompilerMode::Interpreter && availability == StatementAvailability::Interpreter);
            BOOST_TEST((statement != nullptr) == allowed);
            BOOST_TEST(context.hasError() == !allowed);
        }
    }
}

BOOST_AUTO_TEST_CASE(block_discovery_uses_custom_statement_registrations) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    compiler->registerParseStatementFn("ordinary", StatementAvailability::Both, parseExecutableTestStatement);
    compiler->registerParseStatementFn(
        "section",
        StatementAvailability::Compiler,
        parseExecutableTestStatement,
        nullptr,
        StatementBlockMode::Statement
    );
    compiler->registerParseStatementFn(
        "callback",
        StatementAvailability::Compiler,
        parseExecutableTestStatement,
        nullptr,
        StatementBlockMode::Inline
    );
    compiler->registerParseStatementFn(
        "conditional",
        StatementAvailability::Compiler,
        parseExecutableTestStatement,
        nullptr,
        StatementBlockMode::Statement,
        [](const Tokenizer* tokens) {
            return tokens->getTokenCount() > 1 && tokens->getTokenAt(1) == "enabled";
        }
    );
    CompilerContext context(compiler.get());
    const auto checkBlockCount = [&](const NomadString& source, const NomadIndex expected) {
        BOOST_TEST_CONTEXT(source) {
            Tokenizer tokens(&context, "registration.nomad", source);
            BOOST_REQUIRE(tokens.nextLine());
            BOOST_TEST(parser::countBlockOpenings(compiler.get(), &tokens) == expected);
            BOOST_TEST(!context.hasError());
        }
    };
    checkBlockCount("ordinary", 0);
    checkBlockCount("unknown", 0);
    checkBlockCount("section", 1);
    checkBlockCount("value = section", 0);
    checkBlockCount("value = callback callback", 2);
    checkBlockCount("section callback", 2);
    checkBlockCount("conditional enabled", 1);
    checkBlockCount("conditional disabled", 0);
    checkBlockCount("value = conditional enabled", 0);
    checkBlockCount("value = \"callback\"", 0);
}

BOOST_AUTO_TEST_CASE(custom_registered_blocks_preserve_function_source_boundaries) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    compiler->registerParseStatementFn(
        "section",
        StatementAvailability::Compiler,
        parseDoStatement,
        nullptr,
        StatementBlockMode::Statement
    );
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"main", {"blocks.nomad",
        "fun outer\n"
        "section\n"
        "value = 3\n"
        "end until true\n"
        "return value\n"
        "end\n"
        "fun sibling\n"
        "return 7\n"
        "end"
    }}}, {}});
    BOOST_REQUIRE_MESSAGE(compiler->compileFunctions(&context),
        (context.getFirstError() ? context.getFirstError()->message : "Compilation failed"));
    BOOST_TEST(runtime.getScriptFunctionId("outer").isValid());
    BOOST_TEST(runtime.getScriptFunctionId("sibling").isValid());
}

BOOST_AUTO_TEST_CASE(statement_pre_parser_receives_both_phases_without_separate_callbacks)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    preParsePhases.clear();
    compiler->registerParseStatementFn("custom", StatementAvailability::Both, parseExecutableTestStatement,
                                       preParseTestStatement);
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"main", {"phases.nomad", "custom"}}}, {}});
    BOOST_REQUIRE(compiler->compileFunctions(&context));
    BOOST_REQUIRE(preParsePhases.size() == 2u);
    BOOST_TEST((preParsePhases[0] == PreParsePhase::Declarations));
    BOOST_TEST((preParsePhases[1] == PreParsePhase::Signatures));
    preParsePhases.clear();
}

BOOST_AUTO_TEST_CASE(interpreter_only_statements_do_not_run_compiler_pre_parsers)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    preParsePhases.clear();
    compiler->registerParseStatementFn("custom", StatementAvailability::Interpreter, parseExecutableTestStatement,
                                       preParseTestStatement);
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"main", {"phases.nomad", "custom"}}}, {}});
    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_TEST(context.hasError());
    BOOST_TEST(preParsePhases.empty());
}

BOOST_AUTO_TEST_CASE(statement_execution_calls_compiled_functions_with_interpreter_arguments)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext compileContext(compiler.get());
    compiler->registerSources(&compileContext, {{{"incrementScore", {"incrementScore.nomad",
        "params value:int\nreturn value + 1"}}}, {}});
    BOOST_REQUIRE(compiler->compileFunctions(&compileContext));

    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);

    CompilerContext tokenizerContext(compiler.get(), {}, CompilerMode::Interpreter);
    Tokenizer tokenizer(&tokenizerContext, "test.nomad", "incrementScore 17");
    auto statement = parser::parseLine(&tokenizerContext, nullptr, &tokenizer);
    BOOST_REQUIRE(statement != nullptr);
    resolveForInterpreter(compiler.get(), *statement);
    const auto result = statement->evaluate(context);
    BOOST_TEST(result.getType()->isVoid());
    BOOST_TEST(context.getResult() == nullptr);

    context.setVariable("score", runtime.getIntegerType(), RuntimeValue{NomadInteger{17}});
    BOOST_REQUIRE(context.getInterpreter().execute("incrementScore score", context));
    BOOST_REQUIRE(context.getResult() != nullptr);
    BOOST_TEST(context.getResult()->getType() == runtime.getIntegerType());
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 18);
}

BOOST_AUTO_TEST_CASE(expression_statement_evaluates_and_compiles)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    auto statement = std::make_unique<ExpressionStatement>(
        0,
        0,
        std::make_unique<IntegerLiteral>(nullptr, 0, 0, 10)
    );

    resolveForInterpreter(compiler.get(), *statement);
    const auto result = statement->evaluate(context);
    BOOST_TEST(result.getValue().getIntegerValue() == 10);
    BOOST_CHECK_NO_THROW(statement->compile(compiler.get(), nullptr));
}

BOOST_AUTO_TEST_CASE(expression_execution_calls_registered_nativeFunctions_without_compiling_input)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    runtime.registerNativeFunction(
        "identity",
        [](VirtualMachine* interpreter) {
            interpreter->setStringResult(interpreter->getStringParameter(0)->getString());
        },
        {
            defParameter("value", runtime.getStringType(), NomadParamDoc("Value to return"))
        },
        runtime.getStringType(),
        NomadDoc("Return the provided string")
    );
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);

    CompilerContext tokenizerContext(compiler.get(), {}, CompilerMode::Interpreter);
    Tokenizer tokenizer(&tokenizerContext, "test.nomad", "identity \"console\"");
    auto expression = parser::parseExpression(&tokenizerContext, nullptr, &tokenizer);
    resolveForInterpreter(compiler.get(), *expression);
    const auto result = expression->evaluate(context);
    BOOST_TEST(result.getType() == runtime.getStringType());
    BOOST_TEST(result.getValue().getStringValue() == "console");
    BOOST_TEST(context.getResult() == nullptr);
    BOOST_TEST(!context.hasError());
}

BOOST_AUTO_TEST_CASE(statement_execution_calls_registered_void_nativeFunctions)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    NomadInteger calledValue = 0;
    runtime.registerNativeFunction(
        "remember",
        [&calledValue](VirtualMachine* interpreter) {
            calledValue = interpreter->getIntegerParameter(0);
        },
        {
            defParameter("value", runtime.getIntegerType(), NomadParamDoc("Value to remember"))
        },
        runtime.getVoidType(),
        NomadDoc("Remember an integer")
    );
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);

    CompilerContext tokenizerContext(compiler.get(), {}, CompilerMode::Interpreter);
    Tokenizer tokenizer(&tokenizerContext, "test.nomad", "remember 42");
    auto statement = parser::parseLine(&tokenizerContext, nullptr, &tokenizer);
    BOOST_REQUIRE(statement != nullptr);
    resolveForInterpreter(compiler.get(), *statement);
    const auto result = statement->evaluate(context);

    BOOST_TEST(calledValue == 42);
    BOOST_TEST(result.getType()->isVoid());
    BOOST_TEST(!context.hasError());
}

BOOST_AUTO_TEST_CASE(native_function_expression_faults_propagate_but_execute_reports_them_through_context)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    runtime.registerNativeFunction(
        "fail",
        [](VirtualMachine* interpreter) {
            interpreter->fault("NativeFunction failed");
        },
        {},
        runtime.getIntegerType(),
        NomadDoc("Fail for testing")
    );
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);

    CompilerContext tokenizerContext(compiler.get(), {}, CompilerMode::Interpreter);
    Tokenizer tokenizer(&tokenizerContext, "test.nomad", "fail");
    auto expression = parser::parseExpression(&tokenizerContext, nullptr, &tokenizer);
    resolveForInterpreter(compiler.get(), *expression);
    BOOST_CHECK_THROW(expression->evaluate(context), VirtualMachineException);
    BOOST_TEST(context.getResult() == nullptr);
    BOOST_TEST(!context.getInterpreter().execute("fail", context));

    BOOST_TEST(context.hasError());
    BOOST_REQUIRE(context.getFirstError().has_value());
    BOOST_TEST(context.getFirstError()->message == "NativeFunction failed");
    BOOST_TEST(context.getResult() == nullptr);
}

BOOST_AUTO_TEST_CASE(nativeFunction_execution_accepts_named_compiled_callback_functions)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext compileContext(compiler.get());
    compiler->registerSources(&compileContext, {{{"callbackFunction", {"callbackFunction.nomad",
        "params value:int\nreturn value"}}}, {}});
    const auto callbackFunctionId = runtime.getScriptFunctionId("callbackFunction");
    BOOST_REQUIRE(compiler->compileFunctions(&compileContext));

    const auto* callbackType = runtime.getTypeManager().getCallbackType(
        {runtime.getIntegerType()},
        runtime.getIntegerType()
    );
    CallableId receivedCallbackId = CallableId::INVALID;
    runtime.registerNativeFunction(
        "acceptCallback",
        [&receivedCallbackId](VirtualMachine* interpreter) {
            receivedCallbackId = interpreter->getParameter(0).asObject<Closure>()->getFunction()->getId();
        },
        {
            defParameter("callback", callbackType, NomadParamDoc("Callback to accept"))
        },
        runtime.getVoidType(),
        NomadDoc("Accept a callback")
    );
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);

    BOOST_TEST(context.getInterpreter().execute("acceptCallback callbackFunction", context));
    BOOST_TEST((receivedCallbackId == callbackFunctionId));
    BOOST_REQUIRE(context.getResult() != nullptr);
    BOOST_TEST(context.getResult()->getType()->isVoid());
    BOOST_TEST(!context.hasError());

    BOOST_TEST(!context.getInterpreter().execute("acceptCallback fun", context));
    BOOST_REQUIRE(context.getFirstError().has_value());
    BOOST_TEST(context.getFirstError()->message == "Inline `fun` callbacks are not supported by the interpreter");
    BOOST_TEST((receivedCallbackId == callbackFunctionId));

    BOOST_TEST(!context.getInterpreter().execute("acceptCallback then", context));
    BOOST_REQUIRE(context.getFirstError().has_value());
    BOOST_TEST(context.getFirstError()->message == "Inline `then` callbacks are not supported by the interpreter");
    BOOST_TEST((receivedCallbackId == callbackFunctionId));
}

BOOST_AUTO_TEST_CASE(callback_argument_rejects_uncompiled_inline_callback_functions)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext compilation(compiler.get());
    compiler->registerSources(&compilation, {{{"uncompiledCallback", {"uncompiledCallback.nomad",
        "params value:int\nreturn value"}}}, {}});
    const auto callbackFunctionId = runtime.getScriptFunctionId("uncompiledCallback");
    BOOST_REQUIRE(callbackFunctionId.isValid());
    const auto* callbackType = runtime.getTypeManager().getCallbackType(
        {runtime.getIntegerType()},
        runtime.getIntegerType()
    );
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    auto argument = createCallbackArgument(0, 0, callbackType, callbackFunctionId);

    BOOST_CHECK_THROW(static_cast<void>(argument->evaluate(context)), AstException);
}
