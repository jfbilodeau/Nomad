// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/test/unit_test.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

using namespace nomad;

BOOST_AUTO_TEST_SUITE(native_member_conflicts)

BOOST_AUTO_TEST_CASE(compiled_function_rejects_existing_qualified_identifier) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"test", {"test.nomad",
        "name.length = 10\n"
        "name = \"J-F\"\n"
        "return name"
    }}}, {}});

    BOOST_TEST(!compiler->compileFunctions(&context));
    BOOST_REQUIRE(context.getFirstError().has_value());
    BOOST_TEST(context.getFirstError()->message.find("name.length") != NomadString::npos);
    BOOST_TEST(context.getFirstError()->message.find("conflicts with an existing identifier") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(interpreter_rejects_creating_unknown_qualified_identifier) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);

    BOOST_TEST(!interpreter.getInterpreter().execute("name.length = 10", interpreter));
    BOOST_REQUIRE(interpreter.getFirstError().has_value());
    BOOST_CHECK_MESSAGE(interpreter.getFirstError()->message.find("name.length") != NomadString::npos, interpreter.getFirstError()->message);
    BOOST_CHECK_MESSAGE(interpreter.getFirstError()->message.find("Cannot assign") != NomadString::npos, interpreter.getFirstError()->message);
    BOOST_TEST(interpreter.getVariableValue("name.length") == nullptr);
    const auto succeeded = interpreter.getInterpreter().execute("name = \"J-F\"", interpreter);
    const auto diagnostic = interpreter.getFirstError() ? interpreter.getFirstError()->message : NomadString{};
    BOOST_REQUIRE_MESSAGE(succeeded, diagnostic);
}

BOOST_AUTO_TEST_CASE(unrelated_qualified_identifier_does_not_conflict) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();

    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"test", {"test.nomad",
        "name.other = 10\n"
        "name = \"J-F\"\n"
        "return name"
    }}}, {}});
    const auto functionId = runtime.getScriptFunctionId("test");

    BOOST_REQUIRE(compiler->compileFunctions(&context));

    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);
    BOOST_TEST(result.getStringValue() == "J-F");
    runtime.getStringType()->freeValue(&result);
}

BOOST_AUTO_TEST_SUITE_END()
