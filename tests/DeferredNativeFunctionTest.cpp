// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/generated/log/Bindings.hpp>

#include <nomad/collections/Array1Type.hpp>
#include <nomad/collections/Array1dObject.hpp>

#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/CompilerDiagnostic.hpp>
#include <nomad/compiler/FunctionParameterTypeTarget.hpp>
#include <nomad/compiler/FunctionReturnTypeTarget.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/modules/ScriptBindings.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/Documentation.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <BindingTestFixture.hpp>
#include <LanguageTestFixture.hpp>

#include <boost/scope_exit.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <sstream>
#include <stdexcept>
#include <utility>

using namespace nomad;
using namespace nomad::test;
using namespace nomad::generated::log;

namespace {

class RecordingDeferredTypeTarget final : public DeferredTypeTarget {
public:
    RecordingDeferredTypeTarget(
        TypeReference type,
        const Type*& destination,
        int& resolutions,
        int& destructions
    ) : m_type(std::move(type)), m_destination(destination),
        m_resolutions(resolutions), m_destructions(destructions) {
    }

    ~RecordingDeferredTypeTarget() override {
        ++m_destructions;
    }

    [[nodiscard]] const TypeReference& getDeferredType() const override {
        return m_type;
    }

    [[nodiscard]] NomadString getDescription() const override {
        return "recording target";
    }

    void resolve(const Type* type) override {
        m_destination = type;
        ++m_resolutions;
    }

private:
    TypeReference m_type;
    const Type*& m_destination;
    int& m_resolutions;
    int& m_destructions;
};

} // namespace

BOOST_AUTO_TEST_SUITE(native_deferred_functions)

BOOST_AUTO_TEST_CASE(placeholders_are_compiler_owned_named_types_not_runtime_types_or_usable_values) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto* type = compiler->deferType({"Settings"});
    BOOST_TEST(type == compiler->deferType({"Settings"}));
    BOOST_TEST(type->getRuntime() == &runtime);
    BOOST_TEST(type->getId().isInvalid());
    BOOST_TEST(type->getTypeName() == "Settings");
    BOOST_TEST(runtime.getTypeByName("Settings") == nullptr);
    RuntimeValue value;
    NomadString text;
    BOOST_CHECK_THROW((void)type->getStorage(), NomadException);
    BOOST_CHECK_THROW((void)type->getSize(), NomadException);
    BOOST_CHECK_THROW((void)type->getAssignmentScratchSize(), NomadException);
    BOOST_CHECK_THROW(type->initValue(&value), NomadException);
    BOOST_CHECK_THROW(type->copyValue(&value, &value), NomadException);
    BOOST_CHECK_THROW(type->assignValue(&value, &value), NomadException);
    BOOST_TEST(noexcept(type->freeValue(&value)));
    BOOST_CHECK_THROW(type->toString(&value, text), NomadException);
    BOOST_CHECK_THROW((void)compiler->deferType({""}), NomadException);
}

BOOST_AUTO_TEST_CASE(unused_unresolved_placeholders_fail_compilation_including_analysis) {
    for (const auto target : {CompilationTarget::Executable, CompilationTarget::Analysis}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto compiler = runtime.createCompiler();
        (void)compiler->deferType({"Missing"});
        const auto result = compileSources({{{"main", {"main.nomad", "return 1"}}}, {}}, *compiler, target);
        BOOST_TEST(!result.succeeded());
        BOOST_TEST(std::ranges::any_of(result.diagnostics, [](const auto& diagnostic) {
            return diagnostic.message.find("Missing") != NomadString::npos;
        }));
    }
}

BOOST_AUTO_TEST_CASE(compiler_owns_targets_and_delivers_one_canonical_type_to_multiple_destinations) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const Type* first = nullptr;
    const Type* second = nullptr;
    auto resolutions = 0;
    auto destructions = 0;
    auto compiler = runtime.createCompiler();
    compiler->registerDeferredTypeTarget(std::make_unique<RecordingDeferredTypeTarget>(
        TypeReference{"Settings"}, first, resolutions, destructions
    ));
    compiler->registerDeferredTypeTarget(std::make_unique<RecordingDeferredTypeTarget>(
        TypeReference{"Settings"}, second, resolutions, destructions
    ));
    BOOST_TEST(resolutions == 0);
    BOOST_TEST(destructions == 0);
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"main", {"main.nomad", "class Settings\nend\nreturn 1"}}}, {}});
    BOOST_REQUIRE(compiler->compileScripts(&context));
    BOOST_TEST(first == runtime.getTypeByName("Settings"));
    BOOST_TEST(second == first);
    BOOST_TEST(resolutions == 2);
    BOOST_TEST(destructions == 2);
    compiler->resolveDeferredTypes();
    BOOST_TEST(resolutions == 2);
    BOOST_TEST(destructions == 2);
}

BOOST_AUTO_TEST_CASE(missing_target_types_fail_before_any_targets_are_applied_and_are_owned_until_teardown) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const Type* destination = nullptr;
    auto resolutions = 0;
    auto destructions = 0;
    {
        auto compiler = runtime.createCompiler();
        compiler->registerDeferredTypeTarget(std::make_unique<RecordingDeferredTypeTarget>(
            TypeReference{"int"}, destination, resolutions, destructions
        ));
        compiler->registerDeferredTypeTarget(std::make_unique<RecordingDeferredTypeTarget>(
            TypeReference{"Missing"}, destination, resolutions, destructions
        ));
        CompilerContext context(compiler.get());
        compiler->registerSources(&context, {{{"main", {"main.nomad", "return 1"}}}, {}});
        BOOST_TEST(!compiler->compileScripts(&context));
        BOOST_TEST(context.hasError());
        BOOST_TEST(resolutions == 0);
        BOOST_TEST(destination == nullptr);
        BOOST_TEST(destructions == 0);
    }
    BOOST_TEST(destructions == 2);
}

BOOST_AUTO_TEST_CASE(stable_parameter_and_return_targets_survive_callable_growth_and_check_destination_types) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto foreignOwner = Runtime::create();
    auto& foreign = *foreignOwner;
    auto compiler = runtime.createCompiler();
    const auto id = runtime.registerNativeFunction("echo", [](VirtualMachine*) {},
        {defParameter("value", compiler->deferType({"int"}), "")}, compiler->deferType({"int"}), "");
    BOOST_REQUIRE(id.isValid());
    auto parameter = std::make_unique<FunctionParameterTypeTarget>(runtime, id, 0, TypeReference{"int"});
    auto result = std::make_unique<FunctionReturnTypeTarget>(runtime, id, TypeReference{"int"});
    for (auto index = 0; index < 64; ++index) {
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "additional" + std::to_string(index), [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
        ).isValid());
    }
    BOOST_CHECK_THROW(parameter->resolve(foreign.getIntegerType()), NomadException);
    BOOST_CHECK_THROW(result->resolve(foreign.getIntegerType()), NomadException);
    BOOST_CHECK_THROW(parameter->resolve(runtime.getFloatType()), NomadException);
    BOOST_CHECK_THROW(result->resolve(runtime.getFloatType()), NomadException);
    BOOST_CHECK_THROW((void)FunctionParameterTypeTarget(runtime, id, 1, TypeReference{"int"}), NomadException);
    BOOST_CHECK_THROW((void)FunctionReturnTypeTarget(runtime, CallableId{}, TypeReference{"int"}), NomadException);
    compiler->registerDeferredTypeTarget(std::move(parameter));
    compiler->registerDeferredTypeTarget(std::move(result));
    compiler->resolveDeferredTypes();
    const auto* function = runtime.getNativeFunction(id);
    BOOST_TEST(function->isSignatureResolved());
    BOOST_TEST(function->getParameters()[0].type == runtime.getIntegerType());
    BOOST_TEST(function->getReturnType() == runtime.getIntegerType());
    BOOST_TEST(runtime.getNativeFunctionId("echo") == id);
    BOOST_CHECK_THROW(compiler->registerDeferredTypeTarget(nullptr), NomadException);
}

BOOST_AUTO_TEST_CASE(public_resolution_apis_validate_slots_types_and_completion_without_friend_access) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto foreignOwner = Runtime::create();
    auto& foreign = *foreignOwner;
    auto compiler = runtime.createCompiler();
    const auto* placeholder = compiler->deferType({"int"});
    const auto id = runtime.registerNativeFunction("echoResolved",
        [](VirtualMachine* machine) { machine->setIntegerResult(machine->getIntegerParameter(0)); },
        {
            defParameter("value", placeholder, ""),
            defParameter("enabled", runtime.getBooleanType(), "")
        },
        placeholder, "");
    BOOST_REQUIRE(id.isValid());
    auto* function = runtime.getNativeFunction(id);
    BOOST_REQUIRE(function != nullptr);
    BOOST_TEST(std::as_const(runtime).getNativeFunction(id) == function);
    BOOST_TEST(function->getReturnType() == placeholder);
    BOOST_TEST(function->getReturnTypeName() == "int");
    BOOST_TEST(runtime.getNativeFunction(CallableId{}) == nullptr);
    const auto scriptId = runtime.registerScriptFunction("scriptOnly", "script.nomad", "");
    BOOST_REQUIRE(scriptId.isValid());
    BOOST_TEST(runtime.getNativeFunction(scriptId) == nullptr);
    BOOST_CHECK_THROW(function->resolveParameterType(2, runtime.getIntegerType()), NomadException);
    BOOST_CHECK_THROW(function->resolveParameterType(1, runtime.getBooleanType()), NomadException);
    BOOST_CHECK_THROW(function->resolveParameterType(0, nullptr), NomadException);
    BOOST_CHECK_THROW(function->resolveParameterType(0, foreign.getIntegerType()), NomadException);
    BOOST_CHECK_THROW(function->resolveParameterType(0, runtime.getFloatType()), NomadException);
    BOOST_CHECK_THROW(function->resolveReturnType(nullptr), NomadException);
    BOOST_CHECK_THROW(function->resolveReturnType(foreign.getIntegerType()), NomadException);
    BOOST_CHECK_THROW(function->resolveReturnType(runtime.getFloatType()), NomadException);
    BOOST_CHECK_THROW(function->completeSignatureResolution(), NomadException);
    BOOST_CHECK_THROW(completeNativeFunctionSignatures(runtime), NomadException);
    BOOST_TEST(function->getParameters()[0].type == placeholder);
    BOOST_TEST(function->getReturnType() == placeholder);
    function->resolveParameterType(0, runtime.getIntegerType());
    BOOST_CHECK_THROW(function->completeSignatureResolution(), NomadException);
    function->resolveReturnType(runtime.getIntegerType());
    BOOST_TEST(!function->isSignatureResolved());
    BOOST_CHECK_THROW((void)function->getFn(), NomadException);
    completeNativeFunctionSignatures(runtime);
    BOOST_TEST(function->isSignatureResolved());
    BOOST_TEST(function->getReturnType() == runtime.getIntegerType());
    BOOST_TEST(function->getParameters()[0].type == runtime.getIntegerType());
    BOOST_CHECK_THROW(function->resolveParameterType(0, runtime.getIntegerType()), NomadException);
    BOOST_CHECK_THROW(function->resolveReturnType(runtime.getIntegerType()), NomadException);
    VirtualMachine machine(&runtime);
    const InterpreterValue arguments[]{
        {runtime.getIntegerType(), RuntimeValue{NomadInteger{42}}},
        {runtime.getBooleanType(), RuntimeValue{true}}
    };
    const auto result = Interpreter{machine}.runFunction(id, arguments);
    BOOST_TEST(result.getValue().getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(batch_completion_checks_all_pending_types_before_making_any_function_callable) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto* integer = compiler->deferType({"int"});
    auto calls = 0;
    const auto firstId = runtime.registerNativeFunction(
        "firstPending",
        [&](VirtualMachine*) { ++calls; },
        {defParameter("value", integer, "")},
        runtime.getVoidType(),
        ""
    );
    BOOST_REQUIRE(firstId.isValid());
    BOOST_REQUIRE(runtime.registerScriptFunction("sourceBetween", "source.nomad", "").isValid());
    const auto secondId = runtime.registerNativeFunction(
        "secondPending",
        [&](VirtualMachine*) { ++calls; },
        {defParameter("value", integer, "")},
        runtime.getVoidType(),
        ""
    );
    BOOST_REQUIRE(secondId.isValid());
    auto* first = runtime.getNativeFunction(firstId);
    auto* second = runtime.getNativeFunction(secondId);
    first->resolveParameterType(0, runtime.getIntegerType());

    BOOST_CHECK_EXCEPTION(
        completeNativeFunctionSignatures(runtime),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()} == "Native function 'secondPending' has an unresolved signature";
        }
    );
    BOOST_TEST(!first->isSignatureResolved());
    BOOST_TEST(!second->isSignatureResolved());
    BOOST_CHECK_THROW((void)first->getFn(), NomadException);
    BOOST_CHECK_THROW((void)second->getFn(), NomadException);

    second->resolveParameterType(0, runtime.getIntegerType());
    completeNativeFunctionSignatures(runtime);
    BOOST_TEST(first->isSignatureResolved());
    BOOST_TEST(second->isSignatureResolved());
    BOOST_TEST(calls == 0);

    VirtualMachine machine(&runtime);
    const InterpreterValue arguments[]{
        {runtime.getIntegerType(), RuntimeValue{NomadInteger{42}}}
    };
    const auto firstResult = Interpreter{machine}.runFunction(firstId, arguments);
    const auto secondResult = Interpreter{machine}.runFunction(secondId, arguments);
    BOOST_TEST(firstResult.getType()->isVoid());
    BOOST_TEST(secondResult.getType()->isVoid());
    BOOST_TEST(calls == 2);
}

BOOST_AUTO_TEST_CASE(deferred_callback_order_is_checked_before_any_pending_signatures_are_completed) {
    for (const auto target : {CompilationTarget::Executable, CompilationTarget::Analysis}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto compiler = runtime.createCompiler();
        const auto* action = compiler->deferType({"Action"});
        const auto* integer = compiler->deferType({"int"});
        const auto valid = runtime.registerNativeFunction(
            "validDeferred",
            [](VirtualMachine*) {},
            {defParameter("value", integer, ""), defParameter("operation", action, "")},
            runtime.getVoidType(),
            ""
        );
        const auto invalid = runtime.registerNativeFunction(
            "invalidDeferred",
            [](VirtualMachine*) {},
            {defParameter("operation", action, ""), defParameter("value", integer, "")},
            runtime.getVoidType(),
            ""
        );
        BOOST_REQUIRE(valid.isValid() && invalid.isValid());
        const auto result = compileSources(
            {{{"main", {"main.nomad", "delegate Action\nreturn 0"}}}, {}}, *compiler, target
        );
        BOOST_TEST(!result.succeeded());
        BOOST_TEST(std::ranges::any_of(result.diagnostics, [](const auto& diagnostic) {
            return diagnostic.message.find("invalidDeferred") != NomadString::npos &&
                diagnostic.message.find("Parameter 'value' cannot follow callback parameters") != NomadString::npos;
        }));
        BOOST_TEST(!runtime.getNativeFunction(valid)->isSignatureResolved());
        BOOST_TEST(!runtime.getNativeFunction(invalid)->isSignatureResolved());
        BOOST_CHECK_THROW((void)runtime.getNativeFunction(valid)->getFn(), NomadException);
        BOOST_CHECK_THROW((void)runtime.getNativeFunction(invalid)->getFn(), NomadException);
    }
}

BOOST_AUTO_TEST_CASE(explicit_native_signature_completion_cannot_bypass_callback_order_validation) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(runtime.registerDelegate("Action", {}, runtime.getVoidType()).isValid());
    const auto id = runtime.registerNativeFunction(
        "invalidOrder",
        [](VirtualMachine*) {},
        {
            defParameter("operation", compiler->deferType({"Action"}), ""),
            defParameter("value", runtime.getIntegerType(), "")
        },
        runtime.getVoidType(),
        ""
    );
    BOOST_REQUIRE(id.isValid());
    auto* function = runtime.getNativeFunction(id);
    function->resolveParameterType(0, runtime.getTypeByName("Action"));
    BOOST_CHECK_EXCEPTION(
        function->completeSignatureResolution(),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()}.find("Parameter 'value' cannot follow callback parameters") != NomadString::npos;
        }
    );
    BOOST_TEST(!function->isSignatureResolved());
    BOOST_CHECK_THROW((void)function->getFn(), NomadException);
}

BOOST_AUTO_TEST_CASE(deferred_parameters_after_known_callbacks_can_resolve_to_more_callbacks) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(runtime.registerDelegate("Action", {}, runtime.getVoidType()).isValid());
    const auto* action = runtime.getTypeByName("Action");
    auto calls = 0;
    const auto id = runtime.registerNativeFunction(
        "acceptCallbacks",
        [&](VirtualMachine*) { ++calls; },
        {
            defParameter("first", action, ""),
            defParameter("second", compiler->deferType({"Action"}), "")
        },
        runtime.getVoidType(),
        ""
    );
    BOOST_REQUIRE(id.isValid());
    BOOST_TEST(!runtime.getNativeFunction(id)->isSignatureResolved());
    compiler->resolveDeferredTypes();
    BOOST_TEST(runtime.getNativeFunction(id)->isSignatureResolved());
    VirtualMachine machine(&runtime);
    const InterpreterValue arguments[]{
        {action, RuntimeValue{}},
        {action, RuntimeValue{}}
    };
    BOOST_TEST(calls == 0);
    const auto result = Interpreter(machine).runFunction(id, arguments);
    BOOST_TEST(result.getType()->isVoid());
    BOOST_TEST(calls == 1);
}

BOOST_AUTO_TEST_CASE(generated_references_register_stable_ids_and_execute_the_script_native_cycle) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    auto compiler = runtime.createCompiler();
    const auto types = deferTypes(*compiler);
    auto calls = 0;
    const auto id = runtime.registerNativeFunction("updateConfiguration",
        [&calls](VirtualMachine* machine) {
            ++calls;
            auto settings = log_SinkConfiguration(*machine, machine->getParameter(1).getObjectValue());
            settings.setLevel(static_cast<log_Level>(machine->getIntegerParameter(0)));
            settings.setActive(machine->getBooleanParameter(2));
            auto* object = settings.getObject();
            object->addRef();
            machine->getResult().setObjectValue(object);
        },
        {
            defParameter("level", types.level, "The new level."),
            defParameter("configuration", types.sinkConfiguration, "The configuration."),
            defParameter("active", runtime.getBooleanType(), "The active state.")
        },
        types.sinkConfiguration, "Updates and returns the same script object.");
    BOOST_REQUIRE(id.isValid());
    const auto* declaration = runtime.getNativeFunction(id);
    BOOST_REQUIRE(declaration != nullptr);
    BOOST_TEST(!declaration->isSignatureResolved());
    BOOST_TEST(declaration->getParameters()[1].type == types.sinkConfiguration);
    BOOST_TEST(declaration->getParameters()[1].getTypeName() == "log.SinkConfiguration");
    BOOST_TEST(declaration->getReturnTypeName() == "log.SinkConfiguration");
    BOOST_CHECK_THROW((void)declaration->getFn(), NomadException);
    const auto unresolved = runtime.resolveFunction("updateConfiguration", {nullptr, nullptr, nullptr});
    BOOST_CHECK(unresolved.status == ResolveStatus::UnresolvedSignature);
    BOOST_TEST(describeResolveFailure("updateConfiguration", unresolved).find("unresolved") != NomadString::npos);
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    BOOST_CHECK_EXCEPTION(static_cast<void>(interpreter.runFunction(id, {})), std::invalid_argument,
        [](const auto& error) { return NomadString{error.what()}.find("unresolved signature") != NomadString::npos; });
    BOOST_TEST(calls == 0);
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    BOOST_TEST(documentation.str().find("### `updateConfiguration`") != NomadString::npos);
    BOOST_TEST(documentation.str().find("level:log.Level") != NomadString::npos);
    BOOST_TEST(documentation.str().find("configuration:log.SinkConfiguration") != NomadString::npos);
    BOOST_TEST(documentation.str().find("active:bool") != NomadString::npos);
    BOOST_TEST(documentation.str().find("`returns log.SinkConfiguration`") != NomadString::npos);
    BOOST_TEST(calls == 0);
    BOOST_TEST(!declaration->isSignatureResolved());

    const auto compilation = compileSources({{{"log.configuration", {"configuration.nomad", getLogBindingSource() +
        "\nfun exerciseDeferred\n"
        "original = new log.SinkConfiguration\n"
        "updated = updateConfiguration log.Level.Warning original false\n"
        "assert updated.level == log.Level.Warning\n"
        "assert original.active == false\n"
        "updated.active = true\n"
        "assert original.active\n"
        "return 42\n"
        "end\n"}}}, {}}, *compiler);
    BOOST_REQUIRE(compilation.succeeded());
    BOOST_TEST(runtime.getNativeFunctionId("updateConfiguration") == id);
    BOOST_TEST(runtime.getNativeFunction(id) == declaration);
    BOOST_TEST(declaration->isSignatureResolved());
    BOOST_TEST(declaration->getParameters()[1].type == runtime.getTypeByName("log.SinkConfiguration"));
    BOOST_TEST(declaration->getReturnType() == runtime.getTypeByName("log.SinkConfiguration"));
    const auto objectsBefore = Runtime::getObjectCount();
    RuntimeValue result;
    virtualMachine->executeFunction(runtime.getScriptFunctionId("exerciseDeferred"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 42);
    BOOST_TEST(calls == 1);
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);

    auto laterCompiler = runtime.createCompiler();
    const auto later = compileSources({{{"later", {"later.nomad",
        "configuration = new log.SinkConfiguration\n"
        "updated = updateConfiguration log.Level.Debug configuration true\n"
        "return updated.active\n"}}}, {}}, *laterCompiler);
    BOOST_REQUIRE(later.succeeded());
    BOOST_TEST(runtime.getFunctionOverloadCount("updateConfiguration") == 1U);
    BOOST_TEST(runtime.getNativeFunctionId("updateConfiguration") == id);
    virtualMachine->executeFunction(runtime.getScriptFunctionId("later"), {}, result);
    BOOST_TEST(result.getBooleanValue());
    BOOST_TEST(calls == 2);
}

BOOST_AUTO_TEST_CASE(hub_enum_signatures_resolve_in_analysis_without_running_callbacks_or_emitting_code) {
    auto firstCalls = 0;
    auto secondCalls = 0;
    const auto firstOwner = Runtime::create();
    auto& first = *firstOwner;
    const auto secondOwner = Runtime::create();
    auto& second = *secondOwner;
    BOOST_REQUIRE(second.createEnum("Padding", {{"Value", 1}}).isValid());
    const auto resolve = [](Runtime& runtime, int& calls) {
        auto compiler = runtime.createCompiler();
        const auto hubId = runtime.registerHub("native", HubMode::Opened);
        BOOST_REQUIRE(hubId.isValid());
        const auto id = runtime.registerHubNativeFunction(hubId, "echoLevel",
            [&calls](VirtualMachine* machine) {
                ++calls;
                machine->setIntegerResult(machine->getIntegerParameter(0));
            },
            {defParameter("level", compiler->deferType(log_LevelBinding::typeReference()), "")},
            compiler->deferType(log_LevelBinding::typeReference()), "");
        BOOST_REQUIRE(id.isValid());
        CompilerContext context(compiler.get());
        compiler->registerSources(&context, {{{"contract", {"contract.nomad", getLogBindingSource() +
            "\nfun useNativeLevel\nreturn native.echoLevel log.Level.Info\nend\n"}}}, {}});
        const auto instructionCount = runtime.getInstructions().size();
        BOOST_REQUIRE(compiler->compileScripts(&context, CompilationTarget::Analysis));
        BOOST_TEST(calls == 0);
        BOOST_TEST(runtime.getInstructions().size() == instructionCount);
        const auto* function = runtime.getNativeFunction(id);
        BOOST_REQUIRE(function != nullptr);
        BOOST_TEST(function->isSignatureResolved());
        BOOST_TEST(function->getReturnType() == runtime.getTypeByName("log.Level"));
        BOOST_TEST(function->getParameters().front().type == function->getReturnType());
        return function->getReturnType();
    };
    const auto* firstType = resolve(first, firstCalls);
    const auto* secondType = resolve(second, secondCalls);
    BOOST_TEST(firstType != secondType);
    BOOST_CHECK(firstType->getId() != secondType->getId());
}

BOOST_AUTO_TEST_CASE(script_field_initializers_can_call_deferred_natives_registered_in_parse_callbacks) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto calls = 0;
    CallableId id;
    runtime.registerCompilerSetup([&](Compiler* compiler) {
        compiler->registerPhaseHook([&, compiler](CompilerContext*, const CompilationPhase phase) {
            if (phase != CompilationPhase::Parse || id.isValid()) {
                return;
            }
            id = runtime.registerNativeFunction("defaultActive",
                [&calls](VirtualMachine* machine) {
                    ++calls;
                    machine->setBooleanResult(
                        machine->getIntegerParameter(0) == static_cast<NomadInteger>(log_Level::Info)
                    );
                },
                {defParameter("level", compiler->deferType(log_LevelBinding::typeReference()), "")},
                runtime.getBooleanType(), "");
            BOOST_REQUIRE(id.isValid());
            BOOST_TEST(!runtime.getNativeFunction(id)->isSignatureResolved());
        });
    });
    auto source = getLogBindingSource();
    const auto position = source.find("active = true");
    BOOST_REQUIRE(position != NomadString::npos);
    source.replace(position, NomadString("active = true").size(), "active = defaultActive log.Level.Info");
    compileLogBindingSource(runtime, source);
    BOOST_TEST(calls == 0);
    BOOST_TEST(runtime.getNativeFunction(id)->isSignatureResolved());
    VirtualMachine machine(&runtime);
    auto settings = log_SinkConfiguration::create(machine);
    BOOST_TEST(settings.getActive());
    BOOST_TEST(calls == 1);
}

BOOST_AUTO_TEST_CASE(missing_or_void_parameter_types_and_missing_return_types_are_diagnostics) {
    for (const auto* name : {"Missing", "void"}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto compiler = runtime.createCompiler();
        const auto id = runtime.registerNativeFunction("unresolved",
            [](VirtualMachine*) {}, {defParameter("value", compiler->deferType({name}), "")}, runtime.getVoidType(), "");
        BOOST_REQUIRE(id.isValid());
        const auto result = compileSources({{{"main", {"main.nomad", "return 1"}}}, {}}, *compiler);
        BOOST_TEST(!result.succeeded());
        BOOST_TEST(std::ranges::any_of(result.diagnostics, [name](const auto& diagnostic) {
            return diagnostic.message.find("parameter 'value'") != NomadString::npos &&
                diagnostic.message.find(name) != NomadString::npos;
        }));
        BOOST_TEST(!runtime.getNativeFunction(id)->isSignatureResolved());
        BOOST_CHECK_THROW((void)runtime.getNativeFunction(id)->getFn(), NomadException);
    }
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto id = runtime.registerNativeFunction("missingReturn", [](VirtualMachine*) {}, {},
        compiler->deferType({"Missing"}), "");
    BOOST_REQUIRE(id.isValid());
    const auto failed = compileSources({{{"failed", {"failed.nomad", "return 1"}}}, {}}, *compiler);
    BOOST_TEST(!failed.succeeded());
    BOOST_TEST(std::ranges::any_of(failed.diagnostics, [](const auto& diagnostic) {
        return diagnostic.message.find("return type") != NomadString::npos &&
            diagnostic.message.find("Missing") != NomadString::npos;
    }));
    BOOST_TEST(!runtime.getNativeFunction(id)->isSignatureResolved());
    auto recoveryCompiler = runtime.createCompiler();
    const auto recovered = compileSources({{{"recovered", {"recovered.nomad",
        "class Missing\nend\nreturn 2"}}}, {}}, *recoveryCompiler);
    BOOST_REQUIRE(recovered.succeeded());
    BOOST_TEST(runtime.getNativeFunctionId("missingReturn") == id);
    BOOST_TEST(runtime.getNativeFunction(id)->isSignatureResolved());
}

BOOST_AUTO_TEST_CASE(concrete_and_deferred_overloads_can_mix_void_and_value_returns) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    auto compiler = runtime.createCompiler();
    auto objectCalls = 0;
    const auto objectId = runtime.registerNativeFunction("choose",
        [&](VirtualMachine*) { ++objectCalls; },
        {defParameter("value", compiler->deferType({"Number"}), "")}, runtime.getVoidType(), "");
    const auto integerId = runtime.registerNativeFunction("choose",
        [](VirtualMachine* machine) { machine->setIntegerResult(machine->getIntegerParameter(0) + 1); },
        {defParameter("value", runtime.getIntegerType(), "")}, runtime.getIntegerType(), "");
    BOOST_REQUIRE(objectId.isValid());
    BOOST_REQUIRE(integerId.isValid());
    const auto result = compileSources({{{"main", {"main.nomad",
        "class Number\nend\nchoose new Number\nreturn choose 41"}}}, {}}, *compiler);
    BOOST_REQUIRE(result.succeeded());
    BOOST_TEST(runtime.resolveFunction("choose", {runtime.getTypeByName("Number")}).id == objectId);
    BOOST_TEST(runtime.resolveFunction("choose", {runtime.getIntegerType()}).id == integerId);
    RuntimeValue value;
    virtualMachine->executeFunction(runtime.getScriptFunctionId("main"), {}, value);
    BOOST_TEST(value.getIntegerValue() == 42);
    BOOST_TEST(objectCalls == 1);
}

BOOST_AUTO_TEST_CASE(overload_conflicts_are_reported_after_type_resolution) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto firstId = runtime.registerNativeFunction("conflict", [](VirtualMachine*) {},
        {defParameter("value", compiler->deferType({"int"}), "")},
        runtime.getVoidType(), "");
    const auto secondId = runtime.registerNativeFunction("conflict", [](VirtualMachine*) {},
        {defParameter("value", runtime.getIntegerType(), "")}, runtime.getIntegerType(), "");
    BOOST_REQUIRE(firstId.isValid());
    BOOST_REQUIRE(secondId.isValid());
    const auto result = compileSources({{{"main", {"main.nomad", "return 1"}}}, {}}, *compiler);
    BOOST_TEST(!result.succeeded());
    BOOST_TEST(std::ranges::any_of(result.diagnostics, [](const auto& diagnostic) {
        return diagnostic.message.find("same parameter types") != NomadString::npos;
    }));
    BOOST_CHECK_EXCEPTION(
        completeNativeFunctionSignatures(runtime),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()}.find("same parameter types") != NomadString::npos;
        }
    );
    BOOST_TEST(!runtime.getNativeFunction(firstId)->isSignatureResolved());
    BOOST_TEST(!runtime.getNativeFunction(secondId)->isSignatureResolved());
    BOOST_CHECK_THROW((void)runtime.getNativeFunction(firstId)->getFn(), NomadException);
    BOOST_CHECK_THROW((void)runtime.getNativeFunction(secondId)->getFn(), NomadException);
}

BOOST_AUTO_TEST_CASE(invalid_declarations_are_rejected_without_publishing_a_callable) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto foreignOwner = Runtime::create();
    auto& foreign = *foreignOwner;
    auto compiler = runtime.createCompiler();
    auto foreignCompiler = foreign.createCompiler();
    const NativeFunctionFn callback = [](VirtualMachine*) {};
    BOOST_CHECK_THROW((void)compiler->deferType({""}), NomadException);
    BOOST_TEST(runtime.registerNativeFunction("nullParameter", callback,
        {defParameter("value", nullptr, "")}, runtime.getVoidType(), "").isInvalid());
    BOOST_TEST(runtime.registerNativeFunction("nullReturn", callback, {}, nullptr, "").isInvalid());
    BOOST_TEST(runtime.registerNativeFunction("missingCallback", {}, {},
        compiler->deferType({"Number"}), "").isInvalid());
    BOOST_TEST(runtime.registerNativeFunction("foreignParameter", callback,
        {defParameter("value", foreignCompiler->deferType({"Number"}), "")}, runtime.getVoidType(), "").isInvalid());
    BOOST_TEST(runtime.registerNativeFunction("foreignReturn", callback, {},
        foreignCompiler->deferType({"Number"}), "").isInvalid());
    for (const auto* name : {"nullParameter", "nullReturn", "missingCallback", "foreignParameter", "foreignReturn"}) {
        BOOST_TEST(runtime.getNativeFunctionId(name).isInvalid());
    }
}

BOOST_AUTO_TEST_CASE(foreign_templates_infer_unqualified_type_variables_and_reuse_specializations) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "foreign fun echo value:Value return Value\n"
        "hub choices\nforeign fun second first:Item second:Item return Item\nend\n"
        "number = echo 40\n"
        "assert (echo \"first\") == \"first\"\n"
        "assert (echo \"second\") == \"second\"\n"
        "assert (choices.second 1 2) == 2\n"
        "return echo (number + 2)\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto echoId = runtime.getFunctionId("echo");
    const auto secondId = runtime.getFunctionId("choices.second");
    const auto* echo = runtime.getNativeFunctionTemplate(echoId);
    BOOST_REQUIRE(echo != nullptr);
    BOOST_TEST(runtime.getNativeFunction(echoId) == nullptr);
    BOOST_TEST(echo->getSpecializations().size() == 2U);
    BOOST_TEST(echo->getParameterTypeName(0) == "Value");
    BOOST_TEST(echo->getReturnTypeName() == "Value");
    auto factories = 0;
    const auto bindCopy = [&factories](const NomadIndex index) {
        return [&factories, index](
            const std::vector<const Type*>& typeArguments,
            const std::vector<Parameter>& parameters,
            const Type* returnType
        ) -> NativeFunctionFn {
            BOOST_REQUIRE(typeArguments.size() == 1U);
            BOOST_TEST(parameters[index].type == typeArguments[0]);
            BOOST_TEST(returnType == typeArguments[0]);
            ++factories;

            return [index, returnType](VirtualMachine* machine) {
                RuntimeValue result;
                returnType->copyValue(&machine->getParameter(index), &result);
                machine->setResult(result);
            };
        };
    };
    runtime.bindNativeFunctionTemplate(echoId, bindCopy(0));
    runtime.bindNativeFunctionTemplate(secondId, bindCopy(1));
    const auto nativeId = echo->getSpecialization({runtime.getIntegerType()});
    BOOST_REQUIRE(nativeId.isValid());
    BOOST_TEST(runtime.getNativeFunction(nativeId)->getReturnType() == runtime.getIntegerType());
    const auto first = fixture.execute("main");
    const auto second = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!first.fault, first.fault.value_or(""));
    BOOST_REQUIRE_MESSAGE(!second.fault, second.fault.value_or(""));
    BOOST_TEST(first.integerValue == 42);
    BOOST_TEST(second.integerValue == 42);
    BOOST_TEST(factories == 3);
    BOOST_TEST(echo->getSpecialization({runtime.getIntegerType()}) == nativeId);
}

BOOST_AUTO_TEST_CASE(foreign_templates_substitute_nested_returns_from_static_signature_selectors) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    SystemLanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    fixture.addFunction("main",
        "delegate Query value:int return int\n"
        "delegate Equivalent renamed:int return int\n"
        "foreign fun empty signature:delegate<Callback> return Callback[*]\n"
        "foreign fun nested value:Value return Array1<Value[]>\n"
        "fun select signature:delegate<Query>\nreturn signature\nend\n"
        "first = empty Query\n"
        "second = empty Equivalent\n"
        "third = nested 7\n"
        "assert first.count == 0\nassert second.count == 0\nassert third.count == 0\n"
        "return empty (select Equivalent)\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    std::vector<const Type*> selectedTypes;
    const NativeFunctionTemplateFactory factory = [&selectedTypes](
        const std::vector<const Type*>&,
        const std::vector<Parameter>&,
        const Type* returnType
    ) -> NativeFunctionFn {
        const auto* array = dynamic_cast<const Array1Type*>(returnType);
        if (array == nullptr) {
            throw NomadException("Expected a one-dimensional array specialization");
        }

        selectedTypes.push_back(array->getElementType());

        return [array](VirtualMachine* machine) {
            RuntimeValue result;
            array->initValue(&result);
            machine->setResult(result);
        };
    };
    runtime.bindNativeFunctionTemplate(runtime.getFunctionId("empty"), factory);
    runtime.bindNativeFunctionTemplate(runtime.getFunctionId("nested"), factory);
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.returnTypeName == "Array1<Query>");
    BOOST_TEST(selectedTypes.size() == 3U);
    BOOST_CHECK(std::ranges::find(selectedTypes, runtime.getTypeByName("Query")) != selectedTypes.end());
    BOOST_TEST(runtime.getNativeFunctionTemplate(runtime.getFunctionId("empty"))->getSpecializations().size() == 2U);
}

BOOST_AUTO_TEST_CASE(foreign_templates_infer_trailing_callback_types_without_changing_invocation) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "delegate Query value:int return int\n"
        "foreign fun apply signature:delegate<Callback> value:int callback:Callback return int\n"
        "fun increment value:int\nreturn value + 1\nend\n"
        "first = apply Query 40 increment\n"
        "second = apply Query 40 fun value\nreturn value + 2\nend\n"
        "assert first == 41\n"
        "return second\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    runtime.bindNativeFunctionTemplate(runtime.getFunctionId("apply"), [](
        const std::vector<const Type*>& typeArguments,
        const std::vector<Parameter>& parameters,
        const Type* returnType
    ) -> NativeFunctionFn {
        BOOST_TEST(parameters[2].type == typeArguments[0]);
        BOOST_TEST(returnType == parameters[1].type);

        return [](VirtualMachine* machine) {
            RuntimeValue result;
            machine->executeFunction(
                machine->getParameter(2).asObject<Closure>(), {machine->getParameter(1)}, result
            );
            machine->setIntegerResult(result.getIntegerValue());
        };
    });
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    BOOST_TEST(runtime.getNativeFunctionTemplate(runtime.getFunctionId("apply"))->getSpecializations().size() == 1U);
}

BOOST_AUTO_TEST_CASE(foreign_templates_infer_array_elements_through_starred_rank_annotations) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "foreign fun echo values:Element[* *] return Element[* *]\n"
        "foreign fun one values:Element[*] return Element[]\n"
        "grid = new int[2 3]\ngrid[1 2] = 42\n"
        "values = new string[2]\nvalues[1] = \"array\"\n"
        "assert (one values)[1] == \"array\"\n"
        "return (echo grid)[1 2]\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const NativeFunctionTemplateFactory factory = [](
        const std::vector<const Type*>&,
        const std::vector<Parameter>& parameters,
        const Type* returnType
    ) -> NativeFunctionFn {
        BOOST_TEST(parameters[0].type == returnType);

        return [returnType](VirtualMachine* machine) {
            RuntimeValue result;
            returnType->copyValue(&machine->getParameter(0), &result);
            machine->setResult(result);
        };
    };
    runtime.bindNativeFunctionTemplate(runtime.getFunctionId("echo"), factory);
    runtime.bindNativeFunctionTemplate(runtime.getFunctionId("one"), factory);
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    BOOST_TEST(runtime.getNativeFunctionTemplate(runtime.getFunctionId("echo"))->getReturnTypeName() == "Element[* *]");
    BOOST_TEST(runtime.getNativeFunctionTemplate(runtime.getFunctionId("one"))->getReturnTypeName() == "Element[]");
}

BOOST_AUTO_TEST_CASE(foreign_template_errors_preserve_registered_types_and_reject_conflicting_bindings) {
    for (const auto& [source, diagnostic] : std::vector<std::pair<NomadString, NomadString>>{
        {
            "foreign fun same first:Item second:Item return Item\nreturn same 1 \"wrong\"",
            "Conflicting type arguments"
        },
        {
            "class Item\nend\nforeign fun take value:Item return int\nreturn take 1",
            "Argument type mismatch"
        },
        {
            "foreign fun take value:Missing.Type",
            "Unknown type 'Missing.Type'"
        },
        {
            "foreign fun take value:Missing<Item>",
            "Unknown parameterized type 'Missing'"
        },
        {
            "foreign fun take value:Item return Other",
            "Unknown type 'Other'"
        },
        {
            "fun ordinary value:Item\nreturn value\nend",
            "Unknown type 'Item'"
        },
        {
            "delegate Query\nforeign fun wrong callback:Callback value:Value\n"
            "wrong Query.empty 1",
            "cannot follow callback parameters"
        }
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main", source);
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.hasError(diagnostic), fixture.getDiagnostics());
        }
    }
}

BOOST_AUTO_TEST_CASE(ambiguous_generic_and_concrete_overloads_do_not_execute_specialization_factories) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    const auto id = runtime.declareNativeFunctionTemplate(
        "choose", {defParameter("value", nullptr, "")},
        {{"Item"}, {{TypeParameterIndex{0}}}, {TypeParameterIndex{0}}}
    );
    BOOST_REQUIRE(id.isValid());
    auto factories = 0;
    runtime.bindNativeFunctionTemplate(id, [&factories](
        const std::vector<const Type*>&,
        const std::vector<Parameter>&,
        const Type*
    ) -> NativeFunctionFn {
        ++factories;

        return [](VirtualMachine*) {};
    });
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "choose", [](VirtualMachine*) {}, {defParameter("value", runtime.getIntegerType(), "")},
        runtime.getIntegerType(), ""
    ).isValid());
    fixture.addFunction("main", "return choose 42");
    BOOST_TEST(!fixture.compile());
    BOOST_TEST(fixture.hasError("Ambiguous call"), fixture.getDiagnostics());
    BOOST_TEST(factories == 0);
    BOOST_TEST(runtime.getNativeFunctionTemplate(id)->getSpecializations().empty());
}

BOOST_AUTO_TEST_CASE(foreign_template_binding_failures_are_explicit_and_do_not_publish_empty_factories) {
    LanguageTestFixture fixture;
    fixture.addFunction("main", "foreign fun echo value:Item return Item\nreturn echo 42");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto id = runtime.getFunctionId("echo");
    const auto* declaration = runtime.getNativeFunctionTemplate(id);
    BOOST_REQUIRE(declaration != nullptr);
    BOOST_CHECK_THROW(
        (void)Interpreter(fixture.getVirtualMachine()).runFunction(id, {}),
        std::invalid_argument
    );
    BOOST_CHECK_THROW(runtime.validateNativeBindings(), NomadException);
    BOOST_CHECK_THROW(runtime.bindNativeFunctionTemplate(CallableId::INVALID, {}), NomadException);
    BOOST_CHECK_THROW(runtime.bindNativeFunctionTemplate(id, {}), NomadException);
    BOOST_CHECK_THROW(runtime.bindNativeFunctionTemplate(id, [](
        const std::vector<const Type*>&,
        const std::vector<Parameter>&,
        const Type*
    ) { return NativeFunctionFn{}; }), NomadException);
    BOOST_TEST(!declaration->hasFactory());
    const auto nativeId = declaration->getSpecialization({runtime.getIntegerType()});
    BOOST_TEST(!runtime.getNativeFunction(nativeId)->hasImplementation());
    runtime.bindNativeFunctionTemplate(id, [](
        const std::vector<const Type*>&,
        const std::vector<Parameter>&,
        const Type*
    ) -> NativeFunctionFn {
        return [](VirtualMachine* machine) { machine->setIntegerResult(machine->getIntegerParameter(0)); };
    });
    BOOST_CHECK_NO_THROW(runtime.validateNativeBindings());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    BOOST_CHECK_THROW(runtime.specializeNativeFunctionTemplate(
        id, {other.getIntegerType()}, {defParameter("value", runtime.getIntegerType(), "")}, runtime.getIntegerType()
    ), NomadException);
    BOOST_TEST(declaration->getSpecializations().size() == 1U);
}

BOOST_AUTO_TEST_CASE(foreign_templates_preserve_automatic_caller_information_annotations) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "foreign fun echo value:Value file:filename line:linenumber return Value\n"
        "return echo 42\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    runtime.bindNativeFunctionTemplate(runtime.getFunctionId("echo"), [&runtime](
        const std::vector<const Type*>& typeArguments,
        const std::vector<Parameter>& parameters,
        const Type* returnType
    ) -> NativeFunctionFn {
        BOOST_TEST(typeArguments.size() == 1U);
        BOOST_TEST(returnType == runtime.getIntegerType());
        BOOST_TEST(parameters[1].type == runtime.getTypeByName("filename"));
        BOOST_TEST(parameters[2].type == runtime.getTypeByName("linenumber"));
        BOOST_TEST(parameters[1].type->getActualType() == runtime.getStringType());
        BOOST_TEST(parameters[2].type->getActualType() == runtime.getIntegerType());

        return [](VirtualMachine* machine) {
            BOOST_TEST(machine->getStringParameter(1)->getString() == "main.nomad");
            BOOST_TEST(machine->getIntegerParameter(2) == 2);
            machine->setIntegerResult(machine->getIntegerParameter(0));
        };
    });
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
}

BOOST_AUTO_TEST_CASE(foreign_caller_information_accepts_ordinary_host_values_and_preserves_declared_types) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "foreign fun location file:filename line:linenumber return string\n"
        "return location\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto id = runtime.getFunctionId("location");
    const auto* declaration = runtime.getNativeFunction(id);
    BOOST_REQUIRE(declaration != nullptr);
    BOOST_TEST(declaration->getParameters()[0].type == runtime.getFileNameType());
    BOOST_TEST(declaration->getParameters()[1].type == runtime.getLineNumberType());
    BOOST_TEST(runtime.getTypeId("$file").isInvalid());
    BOOST_TEST(runtime.getTypeId("$line").isInvalid());
    runtime.bindNativeFunction(id, [](VirtualMachine* machine) {
        machine->setStringResult(
            machine->getStringParameter(0)->getString() + ":" +
            std::to_string(machine->getIntegerParameter(1))
        );
    });
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.text == "main.nomad:2");
    const std::array arguments{
        InterpreterValue(runtime.getStringType(), RuntimeValue{NomadString{"host.nomad"}}),
        InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{42}})
    };
    const auto result = Interpreter(fixture.getVirtualMachine()).runFunction(id, arguments);
    BOOST_TEST(result.getValue().getStringValue() == "host.nomad:42");
}

BOOST_AUTO_TEST_CASE(foreign_template_overloads_keep_full_parameter_lists_after_source_selection) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "foreign fun echo value:Value file:filename line:linenumber return Value\n"
        "foreign fun echo file:filename value:Value description:string line:linenumber return Value\n"
        "first = echo 20\nsecond = echo 22 \"message\"\nreturn first + second\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    std::vector<CallableId> overloads;
    runtime.getFunctionIds("echo", overloads);
    BOOST_REQUIRE(overloads.size() == 2U);
    for (const auto id : overloads) {
        runtime.bindNativeFunctionTemplate(id, [&runtime](
            const std::vector<const Type*>& types,
            const std::vector<Parameter>& parameters,
            const Type* returnType
        ) -> NativeFunctionFn {
            BOOST_REQUIRE(types.size() == 1U);
            BOOST_TEST(types.front() == runtime.getIntegerType());
            BOOST_TEST(returnType == runtime.getIntegerType());
            const auto described = parameters.size() == 4;
            const auto valueIndex = described ? 1U : 0U;
            const auto fileIndex = described ? 0U : 1U;
            const auto lineIndex = described ? 3U : 2U;
            BOOST_TEST(parameters[fileIndex].type == runtime.getFileNameType());
            BOOST_TEST(parameters[lineIndex].type == runtime.getLineNumberType());

            return [valueIndex, fileIndex, lineIndex, described](VirtualMachine* machine) {
                BOOST_TEST(machine->getStringParameter(fileIndex)->getString() == "main.nomad");
                BOOST_TEST(machine->getIntegerParameter(lineIndex) == (described ? 4 : 3));
                machine->setIntegerResult(machine->getIntegerParameter(valueIndex));
            };
        });
    }

    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
}

BOOST_AUTO_TEST_SUITE_END()
