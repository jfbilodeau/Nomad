// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/test/unit_test.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/SyntaxTree.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>

#include <stdexcept>

using namespace nomad;

namespace {

enum class InitializerFailure {
    None = 1,
    AstError,
    UnexpectedException
};

class InitializerContextExpression final : public Expression {
public:
    InitializerContextExpression(CompilerContext& expectedContext, const InitializerFailure failure):
        Expression(nullptr, 4, 7),
        m_expectedContext(expectedContext),
        m_failure(failure)
    {}

protected:
    void onResolve(CompilerContext* context, ScriptCallableBase*) override {
        BOOST_TEST(context == &m_expectedContext);
        BOOST_TEST(context->isHubInitializer());
        BOOST_TEST(context->getHub() == "owner");
        context->addWarning("Initializer warning");
        if (m_failure == InitializerFailure::AstError) {
            throw AstException("Initializer error", 4, 7);
        }

        if (m_failure == InitializerFailure::UnexpectedException) {
            throw std::runtime_error("Initializer exception");
        }

        setType(context->getRuntime()->getIntegerType());
    }

    void onCompile(Compiler*, ScriptCallableBase*, ExpressionTarget) override {
        throw NomadBug("Initializer resolution test expression must not be compiled");
    }

private:
    CompilerContext& m_expectedContext;
    InitializerFailure m_failure;
};

} // namespace

BOOST_AUTO_TEST_CASE(hub_initializer_resolution_reuses_context_and_restores_scope_after_errors)
{
    for (const auto previousInitializer : {false, true}) {
        for (const auto failure : {
            InitializerFailure::None, InitializerFailure::AstError, InitializerFailure::UnexpectedException
        }) {
            const auto runtimeOwner = Runtime::create();
            auto& runtime = *runtimeOwner;
            const auto compiler = runtime.createCompiler();
            CompilerOptions options;
            options.setAssertionsEnabled(false);
            CompilerContext context(compiler.get(), options, CompilerMode::Script, nullptr, previousInitializer);
            context.setHub("outer");
            context.setSource("caller.nomad", "caller-identity");
            context.addWarning("Existing warning");
            const auto hubId = runtime.registerHub("owner", HubMode::Opened);
            BOOST_REQUIRE(hubId.isValid());
            BOOST_REQUIRE(runtime.registerHubVariable(hubId, "value").isValid());
            const auto functionId = runtime.registerScriptFunction("source", "owner.nomad", "");
            auto* function = runtime.getScriptFunction(functionId);
            BOOST_REQUIRE(function != nullptr);
            HubInitializerStatement statement(
                4,
                7,
                "owner.value",
                std::make_unique<InitializerContextExpression>(context, failure),
                function,
                "owner"
            );

            if (failure == InitializerFailure::UnexpectedException) {
                BOOST_CHECK_THROW((void)statement.resolve(&context, function), std::runtime_error);
            } else {
                BOOST_TEST(statement.resolve(&context, function) == (failure == InitializerFailure::None));
            }

            BOOST_TEST(context.getHub() == "outer");
            BOOST_TEST(context.isHubInitializer() == previousInitializer);
            BOOST_TEST(context.getSourceName() == "caller.nomad");
            BOOST_TEST(context.getSourceIdentity() == "caller-identity");
            BOOST_TEST(!context.getOptions().getAssertionsEnabled());
            BOOST_REQUIRE(context.getWarningCount() == 2U);
            BOOST_TEST(context.getDiagnostics()[0].message == "Existing warning");
            BOOST_TEST(context.getDiagnostics()[1].message == "Initializer warning");
            BOOST_TEST(context.getErrorCount() == (failure == InitializerFailure::AstError ? 1U : 0U));
            if (failure == InitializerFailure::AstError) {
                BOOST_REQUIRE(context.getFirstError().has_value());
                BOOST_TEST(context.getFirstError()->message == "Initializer error");
                BOOST_TEST(context.getFirstError()->sourceName == "owner.nomad");
                BOOST_TEST(context.getFirstError()->line == 4U);
                BOOST_TEST(context.getFirstError()->column == 7U);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(compiler_context_imports_owned_diagnostics_with_counts_and_locations)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    std::vector<CompilerDiagnostic> diagnostics{
        {CompilerDiagnosticSeverity::Warning, "Loading warning", "first.nomad", 2, 3},
        {CompilerDiagnosticSeverity::Error, "Loading error", "second.nomad", 4, 5,
            CompilerDiagnosticCode::UnknownIdentifier, "missing"}
    };
    context.addDiagnostics(diagnostics);
    diagnostics.clear();

    BOOST_TEST(context.getWarningCount() == 1U);
    BOOST_TEST(context.getErrorCount() == 1U);
    BOOST_REQUIRE(context.getDiagnostics().size() == 2U);
    BOOST_TEST(context.getDiagnostics()[0].message == "Loading warning");
    BOOST_TEST(context.getDiagnostics()[0].sourceName == "first.nomad");
    BOOST_TEST(context.getDiagnostics()[0].line == 2U);
    BOOST_TEST(context.getDiagnostics()[0].column == 3U);
    BOOST_TEST(context.getFirstError()->message == "Loading error");
    BOOST_TEST(context.getFirstError()->sourceName == "second.nomad");
    BOOST_TEST(context.getFirstError()->line == 4U);
    BOOST_TEST(context.getFirstError()->column == 5U);
    BOOST_CHECK(context.getFirstError()->code == CompilerDiagnosticCode::UnknownIdentifier);
    BOOST_TEST(context.getFirstError()->subject == "missing");
    context.clearDiagnostics();
    BOOST_TEST(!context.hasError());
    BOOST_TEST(!context.hasWarning());
}

BOOST_AUTO_TEST_CASE(compiler_context_starts_without_diagnostics)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto compiler = runtime.createCompiler();
    const CompilerContext context(compiler.get());

    BOOST_TEST(context.getCompiler() == compiler.get());
    BOOST_TEST(context.getRuntime() == &runtime);
    BOOST_TEST(!context.hasError());
    BOOST_TEST(!context.hasWarning());
    BOOST_TEST(context.getDiagnostics().empty());
}

BOOST_AUTO_TEST_CASE(compiler_context_records_errors_and_warnings_in_order)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());

    context.addWarning("Unused variable 'bonus'", "test.nomad", 2, 5);
    context.addError("Unknown identifier: missing", "other.nomad", 3, 1);
    context.addError("Missing location");

    BOOST_TEST(context.hasError());
    BOOST_TEST(context.hasWarning());
    BOOST_TEST(context.getErrorCount() == 2);
    BOOST_TEST(context.getWarningCount() == 1);

    const auto diagnostics = context.getDiagnostics();
    BOOST_REQUIRE(diagnostics.size() == 3);

    BOOST_TEST((diagnostics[0].severity == CompilerDiagnosticSeverity::Warning));
    BOOST_TEST(diagnostics[0].message == "Unused variable 'bonus'");
    BOOST_TEST(diagnostics[0].sourceName == "test.nomad");
    BOOST_TEST(diagnostics[0].line == 2);
    BOOST_TEST(diagnostics[0].column == 5);

    BOOST_TEST((diagnostics[1].severity == CompilerDiagnosticSeverity::Error));
    BOOST_CHECK(diagnostics[1].code == CompilerDiagnosticCode::General);
    BOOST_TEST(diagnostics[1].subject.empty());
    BOOST_TEST(diagnostics[1].message == "Unknown identifier: missing");
    BOOST_TEST(diagnostics[1].sourceName == "other.nomad");
    BOOST_TEST(diagnostics[1].line == 3);
    BOOST_TEST(diagnostics[1].column == 1);

    BOOST_TEST((diagnostics[2].severity == CompilerDiagnosticSeverity::Error));
    BOOST_TEST(diagnostics[2].line == NOMAD_INVALID_INDEX);
    BOOST_TEST(diagnostics[2].column == NOMAD_INVALID_INDEX);
}

BOOST_AUTO_TEST_CASE(unknown_identifier_resolution_reports_structured_metadata_without_changing_text)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    Tokenizer tokens(&context, "unknown.nomad", "missing", 7);
    BOOST_REQUIRE(tokens.nextLine());
    const auto expression = parser::parseExpression(&context, nullptr, &tokens);
    BOOST_REQUIRE(expression != nullptr);
    BOOST_TEST(!expression->resolve(&context, nullptr));
    BOOST_REQUIRE_EQUAL(context.getErrorCount(), 1U);
    const auto error = context.getFirstError();
    BOOST_REQUIRE(error.has_value());
    BOOST_CHECK(error->code == CompilerDiagnosticCode::UnknownIdentifier);
    BOOST_TEST(error->subject == "missing");
    BOOST_TEST(error->message == "Unknown identifier: missing");
    BOOST_TEST(error->sourceName.empty());
    BOOST_TEST(error->line == 7U);

    CompilerContext copied(compiler.get());
    auto diagnostic = *error;
    diagnostic.message = "An independently worded error";
    copied.addDiagnostic(diagnostic);
    diagnostic.subject = "changed";
    BOOST_TEST(copied.getErrorCount() == 1U);
    BOOST_TEST(copied.getWarningCount() == 0U);
    BOOST_REQUIRE(copied.getFirstError().has_value());
    BOOST_CHECK(copied.getFirstError()->code == CompilerDiagnosticCode::UnknownIdentifier);
    BOOST_TEST(copied.getFirstError()->subject == "missing");
    BOOST_TEST(copied.getFirstError()->message == "An independently worded error");
}

BOOST_AUTO_TEST_CASE(compiler_context_warnings_do_not_count_as_errors)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());

    context.addWarning("Just a warning");

    BOOST_TEST(context.hasWarning());
    BOOST_TEST(!context.hasError());
    BOOST_TEST(context.getDiagnostics()[0].sourceName.empty());
}

BOOST_AUTO_TEST_CASE(compiler_context_copies_string_view_diagnostics)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    NomadString messageBacking = "xxview messageyy";
    NomadString sourceBacking = "xxsource.nomadyy";

    context.addError(
        NomadStringView(messageBacking.data() + 2, 12),
        NomadStringView(sourceBacking.data() + 2, 12),
        4,
        2
    );
    messageBacking.assign(messageBacking.size(), 'x');
    sourceBacking.assign(sourceBacking.size(), 'x');

    const auto diagnostics = context.getDiagnostics();
    BOOST_REQUIRE(diagnostics.size() == 1);
    BOOST_TEST(diagnostics[0].message == "view message");
    BOOST_TEST(diagnostics[0].sourceName == "source.nomad");
}

BOOST_AUTO_TEST_CASE(compiler_context_clears_diagnostics)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());

    context.addWarning("Warning");
    context.addError("Error");
    context.clearDiagnostics();

    BOOST_TEST(!context.hasError());
    BOOST_TEST(!context.hasWarning());
    BOOST_TEST(context.getErrorCount() == 0);
    BOOST_TEST(context.getWarningCount() == 0);
    BOOST_TEST(context.getDiagnostics().empty());
}

BOOST_AUTO_TEST_CASE(compiler_context_requires_compiler)
{
    BOOST_CHECK_THROW(CompilerContext(nullptr), NomadBug);
}

BOOST_AUTO_TEST_CASE(compiler_context_formats_diagnostics)
{
    const CompilerDiagnostic located{CompilerDiagnosticSeverity::Error, "Unknown identifier: missing", "scripts/main.nomad", 3, 7};
    const CompilerDiagnostic lineOnly{CompilerDiagnosticSeverity::Warning, "Unused", "scripts/main.nomad", 4, NOMAD_INVALID_INDEX};
    const CompilerDiagnostic unlocated{CompilerDiagnosticSeverity::Error, "Failed", "", NOMAD_INVALID_INDEX, NOMAD_INVALID_INDEX};

    BOOST_TEST(formatDiagnostic(located) == "scripts/main.nomad:3:7: error: Unknown identifier: missing");
    BOOST_TEST(formatDiagnostic(lineOnly) == "scripts/main.nomad:4: warning: Unused");
    BOOST_TEST(formatDiagnostic(unlocated) == "error: Failed");
}
