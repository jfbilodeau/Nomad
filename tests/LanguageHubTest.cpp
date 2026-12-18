// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/log/Logger.hpp>
#include <nomad/log/MemorySink.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/RangeType.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/scope_exit.hpp>
#include <boost/test/unit_test.hpp>

#include <array>
#include <memory>
#include <type_traits>

using namespace nomad;
using namespace nomad::test;

static_assert(!std::is_convertible_v<NomadId, HubId>);
static_assert(!std::is_convertible_v<HubId, NomadId>);
static_assert(!std::is_convertible_v<CallableId, HubId>);
static_assert(!std::is_convertible_v<HubId, CallableId>);
static_assert(!std::is_invocable_v<decltype(&Runtime::getHub), Runtime&, CallableId>);
static_assert(std::is_same_v<std::variant_alternative_t<0, HubMember>, VariableId>);
static_assert(std::is_same_v<std::variant_alternative_t<1, HubMember>, HubFunctions>);
static_assert(std::is_same_v<std::variant_alternative_t<2, HubMember>, ConstantId>);
static_assert(std::is_same_v<std::variant_alternative_t<3, HubMember>, const Type*>);
static_assert(std::is_same_v<std::variant_alternative_t<4, HubMember>, DelegateId>);
static_assert(std::is_same_v<std::variant_alternative_t<5, HubMember>, DynamicVariableId>);
static_assert(std::is_same_v<std::variant_alternative_t<6, HubMember>, HubTypeFamily>);

BOOST_AUTO_TEST_SUITE(language_hubs)

BOOST_AUTO_TEST_CASE(native_hub_instances_share_source_storage_and_initialize_once) {
    auto destructions = 0;
    {
        class NativeHub final : public Hub {
        public:
            explicit NativeHub(int& destructions):
                Hub("nativeHub", HubMode::Opened),
                m_destructions(destructions)
            {}

            ~NativeHub() override {
                ++m_destructions;
            }

        private:
            int& m_destructions;
        };

        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        auto instance = std::make_unique<NativeHub>(destructions);
        const auto* observer = instance.get();
        const auto id = runtime.registerHub(std::move(instance));
        BOOST_REQUIRE(id.isValid());
        BOOST_TEST(runtime.registerHub("nativeHub", HubMode::Opened) == id);
        BOOST_TEST(runtime.getHub(id) == observer);
        BOOST_TEST(runtime.registerHub(std::make_unique<NativeHub>(destructions)).isInvalid());
        BOOST_TEST(destructions == 1);
        BOOST_TEST(runtime.getHub(id) == observer);
        auto initializations = 0;
        BOOST_REQUIRE(runtime.registerNativeFunction(
            "initializeNativeHub", [&] {
                ++initializations;

                return NomadInteger{41};
            }, {}, ""
        ).isValid());
        fixture.addSources({{
            {"first", {"first.nomad", "open hub nativeHub\nvalue = initializeNativeHub\nend\n"}},
            {"second", {"second.nomad", "open hub nativeHub\nother = 1\nend\n"}}
        }, {}});
        fixture.addFunction("main", "nativeHub.value = nativeHub.value + nativeHub.other\nreturn nativeHub.value\n");
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        BOOST_TEST(initializations == 0);
        BOOST_TEST(runtime.getHub(id) == observer);
        BOOST_TEST(std::holds_alternative<VariableId>(*observer->getMember("value")));
        const auto first = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!first.fault.has_value(), first.fault.value_or(""));
        BOOST_TEST(first.integerValue == 42);
        BOOST_CHECK_NO_THROW(runtime.initializeScripts());
        const auto second = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!second.fault.has_value(), second.fault.value_or(""));
        BOOST_TEST(second.integerValue == 43);
        BOOST_TEST(initializations == 1);
        auto otherRuntime = Runtime::create();
        const auto otherId = otherRuntime->registerHub("nativeHub", HubMode::Opened);
        BOOST_REQUIRE(otherId.isValid());
        BOOST_TEST(otherRuntime->getHub(otherId) != observer);
    }

    BOOST_TEST(destructions == 2);
}

BOOST_AUTO_TEST_CASE(hub_properties_use_receiverless_owned_accessors_without_variable_storage) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "hub measure\nprivate stored = 1\nreads = 0\nwrites = 0\n"
        "prop width\nmeasure.reads = measure.reads + 1\nreturn measure.stored + 1\n"
        "set\nmeasure.writes = measure.writes + 1\nmeasure.stored = value - 1\nend\n"
        "prop doubled measure.width * 2\nend\n"
        "measure.width = 8\nassert measure.width == 8\nassert measure.doubled == 16\n"
        "return measure.reads + measure.writes\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 3);
    auto& runtime = fixture.getRuntime();
    const auto* hub = runtime.getHub(runtime.getHubId("measure"));
    const auto* property = runtime.getHubProperty("measure.width");
    BOOST_REQUIRE(property != nullptr);
    BOOST_TEST(std::holds_alternative<PropertyId>(*hub->getMember("width")));
    BOOST_TEST(runtime.getContextVariableId("measure.width").isInvalid());
    BOOST_TEST(runtime.getScriptFunctionId("measure.width").isInvalid());
    BOOST_TEST(!property->hasGetterMethod());
    BOOST_TEST(property->hasGetterCallable());
    const auto* getter = runtime.getFunction(property->getGetterCallableId());
    BOOST_TEST(getter->getQualifiedName() == "measure.$width$get");
    BOOST_TEST(getter->getClassType() == nullptr);
    BOOST_TEST(getter->getReceiverType() == nullptr);
    BOOST_TEST(getter->getDeclaringHub() == hub);
    BOOST_TEST(runtime.getFunction(property->getSetterCallableId())->getQualifiedName() == "measure.$width$set");
}

BOOST_AUTO_TEST_CASE(hub_properties_return_struct_snapshots_and_set_whole_values_in_compiler_and_interpreter) {
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "struct Point\nx = 1\ntext = \"owned\"\nfun move\nthis.x = 9\nend\nend\n"
        "class State\npoint = new Point\nend\n"
        "hub data\nprivate state = new State\nwrites = 0\n"
        "prop position data.state.point\n"
        "set data.state.point = value\n"
        "prop view data.state.point\nend\n"
        "data.position.x = 7\ndata.view.move\ncopy = data.position\ncopy.x = 8\n"
        "assert data.position.x == 1\ndata.position = copy\ncopy.text = \"other\"\n"
        "assert data.position.text == \"owned\"\nreturn data.position.x\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 8);
    const Interpreter interpreter(fixture.getVirtualMachine());
    InterpreterContext context(interpreter);
    BOOST_REQUIRE(interpreter.execute("data.position.x = 20", context));
    BOOST_REQUIRE(interpreter.execute("data.position.x", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 8);
    BOOST_REQUIRE(interpreter.execute("replacement = data.position", context));
    BOOST_REQUIRE(interpreter.execute("replacement.x = 12", context));
    BOOST_REQUIRE(interpreter.execute("data.position = replacement", context));
    BOOST_REQUIRE(interpreter.execute("data.position.x", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 12);
}

BOOST_AUTO_TEST_CASE(hub_property_privacy_and_private_setters_are_file_scoped) {
    for (const auto* body : {"return data.hidden\n", "data.width = 9\nreturn 0\n"}) {
        LanguageTestFixture fixture;
        fixture.addSources({{
            {"definitions", {"definitions.nomad",
                "hub data\nprivate stored = 1\n"
                "private prop hidden data.stored\n"
                "prop width data.stored + 1\nprivate set data.stored = value - 1\n"
                "fun change amount:int\ndata.width = amount\nend\nend\n"}},
            {"consumer", {"consumer.nomad", body}}
        }, {}});
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(!fixture.getDiagnostics().empty());
    }

    const auto outcome = runSource(
        "hub data\nprivate stored = 1\n"
        "private prop hidden data.stored\nset data.stored = value\n"
        "prop width data.hidden + 1\nprivate set data.hidden = value - 1\n"
        "fun change amount:int\ndata.width = amount\nend\nend\n"
        "data.change 8\nreturn data.width\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 8);
}

BOOST_AUTO_TEST_CASE(hub_property_contracts_reject_conflicts_read_only_writes_and_private_type_exposure) {
    for (const auto* source : {
        "hub data\nwidth = 1\nprop width 2\nend\n",
        "hub data\nprop width 1\nprop width 2\nend\n",
        "hub data\nprop width 1\nfun width\nreturn 2\nend\nend\n",
        "hub data\nprop width 1\nend\ndata.width = 2\n",
        "hub data\nprop width\nreturn\nend\nend\n",
        "hub data\nstored = 1\nprop width data.stored\nset data.stored = value\nend\ndata.width = \"wrong\"\n",
        "private class Secret\nend\nhub data\nprop secret new Secret\nend\n"
    }) {
        BOOST_TEST_CONTEXT(source) {
            const auto diagnostics = compileErrors(source);
            BOOST_TEST(!diagnostics.empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(invalid_hub_owners_share_one_qualification_diagnostic) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& logger = log::getLogger();
    logger.flush();
    const auto previousLevel = logger.getLogLevel();
    MemorySinkConfiguration sinkConfiguration;
    sinkConfiguration.level = LogLevel::Debug;
    const auto sinkId = logger.createMemorySink(sinkConfiguration);
    BOOST_SCOPE_EXIT_ALL(&) {
        logger.removeSink(sinkId);
        logger.setLogLevel(previousLevel);
    };

    logger.setLogLevel(LogLevel::Debug);
    auto* sink = static_cast<MemorySink*>(logger.getSink(sinkId));
    BOOST_REQUIRE(sink != nullptr);
    for (const auto invalidId : {HubId::INVALID, HubId{-2}, HubId{NOMAD_ID_MAX}}) {
        BOOST_TEST(runtime.registerHubConstant(invalidId, "answer", RuntimeValue{}, nullptr).isInvalid());
        BOOST_TEST(runtime.registerHubEnum(invalidId, "answer", {}).isInvalid());
        BOOST_TEST(runtime.registerHubNativeFunction(
            invalidId, "answer", {}, {}, nullptr, ""
        ).isInvalid());
    }

    logger.flush();
    BOOST_REQUIRE(sink->getEntries().size() == 9U);
    for (const auto& entry : sink->getEntries()) {
        BOOST_TEST((entry.level == LogLevel::Error));
        BOOST_TEST(
            entry.message.find("Cannot register hub member 'answer': invalid hub") != NomadString::npos
        );
    }
}

BOOST_AUTO_TEST_CASE(namespace_conflict_checks_do_not_log_and_registration_reports_once) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto hubId = runtime.registerHub("conflicts", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    BOOST_REQUIRE(runtime.registerHubConstant(
        hubId, "taken", RuntimeValue{NomadInteger{42}}, runtime.getIntegerType()
    ).isValid());
    BOOST_REQUIRE(runtime.registerHub("conflicts@host", HubMode::Opened).isValid());
    auto& logger = log::getLogger();
    logger.flush();
    const auto previousLevel = logger.getLogLevel();
    MemorySinkConfiguration sinkConfiguration;
    sinkConfiguration.level = LogLevel::Debug;
    const auto sinkId = logger.createMemorySink(sinkConfiguration);
    BOOST_SCOPE_EXIT_ALL(&) {
        logger.removeSink(sinkId);
        logger.setLogLevel(previousLevel);
    };

    logger.setLogLevel(LogLevel::Debug);
    auto* sink = static_cast<MemorySink*>(logger.getSink(sinkId));
    BOOST_REQUIRE(sink != nullptr);
    BOOST_TEST(!runtime.canRegisterTypeName("conflicts"));
    BOOST_TEST(!runtime.canRegisterTypeName("conflicts.taken"));
    BOOST_TEST(!runtime.canRegisterTypeName("conflicts@host"));
    BOOST_TEST(runtime.canRegisterTypeName("conflicts.generated@internal"));
    logger.flush();
    BOOST_TEST(sink->getEntries().empty());
    sink->clear();

    BOOST_TEST(runtime.registerNativeFunction(
        "conflicts.taken", [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
    ).isInvalid());
    BOOST_TEST(runtime.registerScriptFunction("conflicts.taken", "", "").isInvalid());
    BOOST_TEST(runtime.registerConstant(
        "conflicts.taken", RuntimeValue{NomadInteger{7}}, runtime.getIntegerType()
    ).isInvalid());
    BOOST_TEST(runtime.registerDelegate("conflicts.taken", {}).isInvalid());
    BOOST_TEST(runtime.registerDynamicVariable(
        "conflicts.taken", {}, {}, runtime.getIntegerType(), ""
    ).isInvalid());
    BOOST_TEST(runtime.registerHubVariable("conflicts.taken").isInvalid());
    logger.flush();
    const std::array expectedMessages{
        "Cannot register function 'conflicts.taken': name is reserved by a hub",
        "Function registration failed for 'conflicts.taken' due to hub name conflict.",
        "Cannot register constant 'conflicts.taken': name is reserved by a hub",
        "Cannot register delegate 'conflicts.taken': name is reserved by a hub",
        "Cannot register dynamic variable 'conflicts.taken': name is reserved by a hub declaration",
        "Cannot register hub variable 'conflicts.taken': missing hub or conflicting declaration"
    };
    BOOST_REQUIRE(sink->getEntries().size() == expectedMessages.size());
    for (auto index = NomadIndex{0}; index < expectedMessages.size(); ++index) {
        const auto& entry = sink->getEntries()[index];
        BOOST_TEST((entry.level == LogLevel::Error));
        BOOST_TEST(entry.message.find(expectedMessages[index]) != NomadString::npos);
    }

    sink->clear();
    const auto typeId = runtime.getTypeManager().reserveTypeId();
    ClassType type(&runtime, typeId, "conflicts.taken", ClassMode::Closed);
    BOOST_CHECK_THROW(runtime.publishTypeHub(type), NomadException);
    logger.flush();
    BOOST_TEST(sink->getEntries().empty());
}

BOOST_AUTO_TEST_CASE(native_free_functions_do_not_join_hubs_before_or_after_hub_registration) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto beforeId = runtime.registerNativeFunction(
        "explicit.child.before",
        [](VirtualMachine* machine) { machine->setIntegerResult(17); },
        {},
        runtime.getIntegerType(),
        ""
    );
    BOOST_REQUIRE(beforeId.isValid());
    const auto parentId = runtime.registerHub("explicit", HubMode::Opened);
    BOOST_REQUIRE(parentId.isValid());
    const auto* parent = runtime.getHub(parentId);
    BOOST_TEST(parent->getMember("child.before") == nullptr);
    const auto afterId = runtime.registerNativeFunction(
        "explicit.child.after",
        [] { return NomadInteger{23}; },
        {},
        NomadDoc("")
    );
    BOOST_REQUIRE(afterId.isValid());
    BOOST_TEST(parent->getMember("child.after") == nullptr);
    const auto childId = runtime.registerHub("explicit.child", HubMode::Opened);
    BOOST_REQUIRE(childId.isValid());
    const auto* child = runtime.getHub(childId);
    BOOST_TEST(child->getMember("before") == nullptr);
    BOOST_TEST(child->getMember("after") == nullptr);
    BOOST_REQUIRE(runtime.registerHub("unrelated", HubMode::Opened).isValid());
    BOOST_TEST(parent->getMembers().empty());
    BOOST_TEST(child->getMembers().empty());
    BOOST_TEST(runtime.getNativeFunctionId("explicit.child.before") == beforeId);
    BOOST_TEST(runtime.getNativeFunctionId("explicit.child.after") == afterId);
    BOOST_TEST(runtime.getNativeFunction(beforeId)->getClassType() == nullptr);
    BOOST_TEST(runtime.getNativeFunction(afterId)->getClassType() == nullptr);
}

BOOST_AUTO_TEST_CASE(native_hub_functions_keep_the_explicit_owner_when_nested_hubs_are_registered) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    const auto parentId = runtime.registerHub("owned", HubMode::Opened);
    BOOST_REQUIRE(parentId.isValid());
    const auto firstId = runtime.registerHubNativeFunction(
        parentId,
        "child.answer",
        [](VirtualMachine* machine) { machine->setIntegerResult(40); },
        {},
        runtime.getIntegerType(),
        ""
    );
    BOOST_REQUIRE(firstId.isValid());
    const auto childId = runtime.registerHub("owned.child", HubMode::Opened);
    BOOST_REQUIRE(childId.isValid());
    const auto secondId = runtime.registerHubNativeFunction(
        parentId,
        "child.answer",
        [](NomadInteger value) { return value; },
        {{"value", ""}},
        NomadDoc("")
    );
    BOOST_REQUIRE(secondId.isValid());
    const auto childFunctionId = runtime.registerHubNativeFunction(
        childId,
        "local",
        [] { return NomadInteger{3}; },
        {},
        NomadDoc("")
    );
    BOOST_REQUIRE(childFunctionId.isValid());
    BOOST_REQUIRE(runtime.registerHub("owned.sibling", HubMode::Opened).isValid());
    const auto* parent = runtime.getHub(parentId);
    const auto* child = runtime.getHub(childId);
    const auto* member = parent->getMember("child.answer");
    BOOST_REQUIRE(member != nullptr);
    const auto* functions = std::get_if<HubFunctions>(member);
    BOOST_REQUIRE(functions != nullptr);
    BOOST_REQUIRE(functions->ids.size() == 2U);
    BOOST_TEST(functions->ids[0] == firstId);
    BOOST_TEST(functions->ids[1] == secondId);
    BOOST_TEST(child->getMember("answer") == nullptr);
    BOOST_REQUIRE(child->getMember("local") != nullptr);
    BOOST_TEST(std::get<HubFunctions>(*child->getMember("local")).ids.front() == childFunctionId);
    const auto functionCount = runtime.getCallableCount();
    BOOST_TEST(runtime.registerHubNativeFunction(
        parentId,
        "child.answer",
        [] { return NomadInteger{99}; },
        {},
        NomadDoc("")
    ).isInvalid());
    BOOST_TEST(runtime.getCallableCount() == functionCount);
    BOOST_TEST(std::get<HubFunctions>(*parent->getMember("child.answer")).ids.size() == 2U);
    fixture.addFunction(
        "main",
        "first = owned.child.answer\nsecond = owned.child.answer 2\nreturn first + second"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 42);
}

BOOST_AUTO_TEST_CASE(hub_script_functions_share_the_runtime_callable_catalog)
{
    for (const auto mode : {HubMode::Opened, HubMode::Closed}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto hubId = runtime.registerHub("example.child", mode);
        BOOST_REQUIRE(hubId.isValid());
        const auto id = runtime.registerHubScriptFunction(hubId, "answer", "answer.nomad", "return 42");
        BOOST_REQUIRE(id.isValid());
        auto* script = runtime.getScriptFunction(id);
        BOOST_REQUIRE(script != nullptr);
        BOOST_TEST(script->getQualifiedName() == "example.child.answer");
        BOOST_TEST(script->getPath() == "answer.nomad");
        BOOST_TEST(script->getSourceCode() == "return 42");
        BOOST_TEST(script->getFunctionStart() == NOMAD_INVALID_INDEX);
        BOOST_TEST(runtime.getScriptFunctionId("example.child.answer") == id);
        BOOST_TEST(runtime.getScriptFunctionId("answer").isInvalid());
        BOOST_TEST(runtime.getNativeFunction(id) == nullptr);
        BOOST_TEST(runtime.getCallable(id) == script);
        const auto* member = runtime.getHub(hubId)->getMember("answer");
        BOOST_REQUIRE(member != nullptr);
        const auto* functions = std::get_if<HubFunctions>(member);
        BOOST_REQUIRE(functions != nullptr);
        BOOST_REQUIRE_EQUAL(functions->ids.size(), 1U);
        BOOST_TEST(functions->ids.front() == id);
        script->addParameter("value", runtime.getIntegerType(), "");
        script->setReturnType(runtime.getIntegerType());
        BOOST_TEST(runtime.getFunction(id)->getParameterCount() == 1U);
        BOOST_TEST(runtime.getCallable(id)->getReturnType() == runtime.getIntegerType());
        BOOST_REQUIRE(runtime.registerHub("example.other", HubMode::Opened).isValid());
        BOOST_TEST(runtime.getScriptFunction(id) == script);
        BOOST_TEST(std::get<HubFunctions>(*runtime.getHub(hubId)->getMember("answer")).ids.front() == id);
    }
}

BOOST_AUTO_TEST_CASE(hub_script_function_validation_rejects_conflicts_without_publishing_callables)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto hubId = runtime.registerHub("example", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    const auto count = runtime.getCallableCount();
    for (const auto invalidId : {HubId::INVALID, HubId{-2}, HubId{NOMAD_ID_MAX}}) {
        BOOST_TEST(runtime.registerHubScriptFunction(invalidId, "answer", "answer.nomad", "").isInvalid());
    }
    BOOST_TEST(runtime.getHub(hubId)->getMembers().empty());
    BOOST_TEST(runtime.getCallableCount() == count);
    BOOST_REQUIRE(runtime.registerHubConstant(hubId, "constant", RuntimeValue(NomadInteger{1}),
        runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.registerHubClass(hubId, "Class", ClassMode::Closed).isValid());
    BOOST_REQUIRE(runtime.registerHubEnum(hubId, "State", {{"Ready", 1}}).isValid());
    BOOST_REQUIRE(runtime.registerHubVariable(hubId, "variable").isValid());
    BOOST_REQUIRE(runtime.registerHubNativeFunction(
        hubId, "native", [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
    ).isValid());
    const auto id = runtime.registerHubScriptFunction(hubId, "answer", "answer.nomad", "return 42");
    BOOST_REQUIRE(id.isValid());
    BOOST_REQUIRE(runtime.registerHub("example.child", HubMode::Opened).isValid());
    const auto functionCount = runtime.getCallableCount();
    const auto memberCount = runtime.getHub(hubId)->getMembers().size();
    for (const auto* name : {"constant", "Class", "State", "variable", "native", "answer", "child"}) {
        BOOST_TEST(runtime.registerHubScriptFunction(hubId, name, "replacement.nomad", "return 0").isInvalid());
    }
    BOOST_TEST(runtime.registerScriptFunction("example.answer", "replacement.nomad", "return 0").isInvalid());
    BOOST_TEST(runtime.getCallableCount() == functionCount);
    BOOST_TEST(runtime.getHub(hubId)->getMembers().size() == memberCount);
    BOOST_TEST(runtime.getScriptFunction(id)->getSourceCode() == "return 42");
    BOOST_TEST(runtime.getScriptFunction(id)->getPath() == "answer.nomad");
}

BOOST_AUTO_TEST_CASE(host_hub_registration_does_not_validate_member_identifier_syntax)
{
    for (const auto* name : {"", "qualified.name", "name@hidden", "1name", "bad name"}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto scriptHub = runtime.registerHub("scripts", HubMode::Closed);
        const auto nativeHub = runtime.registerHub("natives", HubMode::Closed);
        const auto variableHub = runtime.registerHub("variables", HubMode::Closed);
        const auto classHub = runtime.registerHub("classes", HubMode::Closed);
        const auto enumHub = runtime.registerHub("enums", HubMode::Closed);
        const auto constantHub = runtime.registerHub("constants", HubMode::Closed);
        const auto scriptId = runtime.registerHubScriptFunction(scriptHub, name, "host.nomad", "");
        const auto nativeId = runtime.registerHubNativeFunction(
            nativeHub, name, [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
        );
        const auto variableId = runtime.registerHubVariable(variableHub, name);
        const auto classId = runtime.registerHubClass(classHub, name, ClassMode::Closed);
        const auto enumId = runtime.registerHubEnum(enumHub, name, {{"Ready", 1}});
        const auto constantId = runtime.registerHubConstant(
            constantHub, name, RuntimeValue(NomadInteger{42}), runtime.getIntegerType()
        );
        BOOST_REQUIRE(scriptId.isValid() && nativeId.isValid() && variableId.isValid());
        BOOST_REQUIRE(classId.isValid() && enumId.isValid() && constantId.isValid());
        BOOST_TEST(runtime.getScriptFunction(scriptId)->getQualifiedName() == "scripts." + NomadString(name));
        BOOST_TEST(runtime.getNativeFunction(nativeId)->getQualifiedName() == "natives." + NomadString(name));
        BOOST_TEST(runtime.getTypeByName("classes." + NomadString(name)) != nullptr);
        BOOST_TEST(runtime.getTypeByName("enums." + NomadString(name)) != nullptr);
        BOOST_TEST(runtime.getConstantId("constants." + NomadString(name)) == constantId);
    }
    for (const auto* name : {"qualified.name", "name@hidden", "1name", "bad name"}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto hubId = runtime.registerHub("example", HubMode::Closed);
        BOOST_REQUIRE(runtime.registerHubEnum(hubId, "State", {{name, 1}}).isValid());
        BOOST_TEST(runtime.getConstantId("example.State." + NomadString(name)).isValid());
    }
}

BOOST_AUTO_TEST_CASE(hub_variable_ids_share_existing_storage_and_script_type_resolution)
{
    for (const auto mode : {HubMode::Opened, HubMode::Closed}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        const auto hubId = runtime.registerHub("example.child", mode);
        BOOST_REQUIRE(hubId.isValid());
        const auto id = runtime.registerHubVariable(hubId, "value");
        BOOST_REQUIRE(id.isValid());
        BOOST_TEST(runtime.getContextVariableId("example.child.value") == id);
        BOOST_TEST(runtime.getContextVariableName(id) == "example.child.value");
        BOOST_TEST(runtime.getContextVariableType(id) == nullptr);
        const auto* member = runtime.getHub(hubId)->getMember("value");
        BOOST_REQUIRE(member != nullptr);
        BOOST_TEST(std::holds_alternative<VariableId>(*member));
        const auto localId = std::get<VariableId>(*member);
        BOOST_TEST(runtime.registerHubVariable("example.child.value").isInvalid());
        BOOST_TEST(runtime.registerHubVariable(hubId, "value").isInvalid());
        fixture.addFunction("main",
            "fun initialize\nexample.child.value = 40\nend\n"
            "example.child.value = example.child.value + 2\nreturn example.child.value");
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        runtime.setScriptInitializer(runtime.getScriptFunctionId("initialize"));
        BOOST_TEST(runtime.getContextVariableType(id) == runtime.getIntegerType());
        BOOST_TEST(runtime.getContextVariableId("example.child.value") == id);
        BOOST_TEST(std::get<VariableId>(*runtime.getHub(hubId)->getMember("value")) == localId);
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 42);
        RuntimeValue value;
        runtime.getContextVariableValue(id, value);
        BOOST_TEST(value.getIntegerValue() == 42);
        BOOST_TEST(runtime.registerHubVariable(hubId, "afterStartup").isInvalid());
        BOOST_TEST(runtime.getHub(hubId)->getMember("afterStartup") == nullptr);
    }
}

BOOST_AUTO_TEST_CASE(hub_variable_validation_preserves_existing_members_and_contexts)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto hubId = runtime.registerHub("example", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    for (const auto invalidId : {HubId::INVALID, HubId{-2}, HubId{NOMAD_ID_MAX}}) {
        BOOST_TEST(runtime.registerHubVariable(invalidId, "value").isInvalid());
    }
    BOOST_TEST(runtime.getHub(hubId)->getMembers().empty());
    BOOST_TEST(runtime.getVariableContextIdByPrefix("$hub.example.value").isInvalid());
    BOOST_REQUIRE(runtime.registerHubConstant(hubId, "constant", RuntimeValue(NomadInteger{1}),
        runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.registerHubClass(hubId, "Class", ClassMode::Closed).isValid());
    BOOST_REQUIRE(runtime.registerHubEnum(hubId, "State", {{"Ready", 1}}).isValid());
    BOOST_REQUIRE(runtime.registerHubNativeFunction(
        hubId, "function", [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerHub("example.child", HubMode::Opened).isValid());
    const auto count = runtime.getHub(hubId)->getMembers().size();
    for (const auto* name : {"constant", "Class", "State", "function", "child"}) {
        BOOST_TEST(runtime.registerHubVariable(hubId, name).isInvalid());
    }
    BOOST_TEST(runtime.getHub(hubId)->getMembers().size() == count);
    const auto id = runtime.registerHubVariable(hubId, "value");
    BOOST_REQUIRE(id.isValid());
    BOOST_TEST(runtime.getContextVariableId("example.value") == id);
}

BOOST_AUTO_TEST_CASE(hub_classes_use_local_names_and_preserve_class_modes)
{
    for (const auto hubMode : {HubMode::Opened, HubMode::Closed}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        const auto hubId = runtime.registerHub("example.child", hubMode);
        BOOST_REQUIRE(hubId.isValid());
        const auto classId = runtime.registerHubClass(hubId, "Point", ClassMode::Closed, "A point.");
        BOOST_REQUIRE(classId.isValid());
        const auto* type = runtime.getType(classId).value()->asClassType();
        BOOST_REQUIRE(type != nullptr);
        BOOST_TEST(type->getTypeName() == "example.child.Point");
        BOOST_TEST(type->getDocumentation() == "A point.");
        BOOST_TEST(!type->isOpen());
        BOOST_TEST(type->getRuntime() == &runtime);
        BOOST_TEST(runtime.getTypeByName("Point") == nullptr);
        const auto* member = runtime.getHub(hubId)->getMember("Point");
        BOOST_REQUIRE(member != nullptr);
        BOOST_TEST(std::get<const Type*>(*member) == type);
        BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(classId, "value", runtime.getIntegerType()).isValid());
        BOOST_REQUIRE(runtime.registerNativeClassConstructor(classId, {
            .parameters = {},
            .function = [type](VirtualMachine* machine) {
                machine->getResult().setObjectValue(new ScriptObject(type));
            },
            .documentation = ""
        }).isValid());
        fixture.addFunction("main",
            "point = new example.child.Point\npoint.value = 42\nreturn point.value");
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        BOOST_TEST(fixture.execute("main").integerValue == 42);
    }
    for (const auto mode : {ClassMode::Opened, ClassMode::Closed}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        const auto hubId = runtime.registerHub("example", HubMode::Opened);
        BOOST_REQUIRE(hubId.isValid());
        const auto classId = runtime.registerHubClass(hubId, "Point", mode);
        BOOST_REQUIRE(classId.isValid());
        BOOST_TEST(runtime.getType(classId).value()->asClassType()->isOpen() == (mode == ClassMode::Opened));
        fixture.addFunction("main", "fun update point:example.Point\npoint.extra = 42\nend");
        const auto compiled = fixture.compile();
        BOOST_TEST_CONTEXT(fixture.getDiagnostics()) {
            BOOST_TEST(compiled == (mode == ClassMode::Opened));
        }
    }
}

BOOST_AUTO_TEST_CASE(hub_class_registration_supports_specialized_descriptors)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto hubId = runtime.registerHub("example", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    const auto classId = runtime.registerHubClass<RangeType>(hubId, "Range", ClassMode::Closed);
    BOOST_REQUIRE(classId.isValid());
    const auto* type = runtime.getType(classId).value();
    BOOST_TEST(dynamic_cast<const RangeType*>(type) != nullptr);
    BOOST_TEST(type->getTypeName() == "example.Range");
    const auto genericId = runtime.registerHubClass<ClassType>(
        hubId, "Generic", ClassMode::Opened, std::vector<const Type*>{runtime.getIntegerType()}, "Generic class."
    );
    BOOST_REQUIRE(genericId.isValid());
    const auto* generic = runtime.getType(genericId).value()->asClassType();
    BOOST_REQUIRE(generic != nullptr);
    BOOST_TEST(generic->getDocumentation() == "Generic class.");
    BOOST_TEST(generic->isOpen());
    BOOST_REQUIRE_EQUAL(generic->getTypeArguments().size(), 1U);
    BOOST_TEST(generic->getTypeArguments().front() == runtime.getIntegerType());
}

BOOST_AUTO_TEST_CASE(hub_class_validation_does_not_publish_partial_registrations)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto hubId = runtime.registerHub("example", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    const auto reject = [&](const HubId ownerId, const NomadString& name, const ClassMode mode) {
        BOOST_TEST(runtime.registerHubClass(ownerId, name, mode).isInvalid());
        BOOST_TEST(runtime.registerHubClass<RangeType>(ownerId, name, mode).isInvalid());
    };
    for (const auto invalidId : {HubId::INVALID, HubId{-2}, HubId{NOMAD_ID_MAX}}) {
        reject(invalidId, "Point", ClassMode::Closed);
    }
    reject(hubId, "Point", static_cast<ClassMode>(0));
    BOOST_TEST(runtime.getHub(hubId)->getMembers().empty());
    BOOST_TEST(runtime.getTypeByName("example.Point") == nullptr);
    BOOST_REQUIRE(runtime.registerHubConstant(hubId, "constant", RuntimeValue(NomadInteger{1}),
        runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.registerHubEnum(hubId, "State", {{"Ready", 1}}).isValid());
    BOOST_REQUIRE(runtime.registerHubVariable("example.variable").isValid());
    const auto classId = runtime.registerHubClass(hubId, "Point", ClassMode::Closed, "Original.");
    BOOST_REQUIRE(classId.isValid());
    BOOST_REQUIRE(runtime.registerHubNativeFunction(
        hubId, "function", [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerHub("example.child", HubMode::Opened).isValid());
    const auto count = runtime.getHub(hubId)->getMembers().size();
    for (const auto* name : {"constant", "State", "variable", "Point", "function", "child"}) {
        reject(hubId, name, ClassMode::Opened);
    }
    BOOST_TEST(runtime.getHub(hubId)->getMembers().size() == count);
    BOOST_TEST(runtime.getTypeId("example.Point") == classId);
    BOOST_TEST(runtime.getType(classId).value()->getDocumentation() == "Original.");
}

BOOST_AUTO_TEST_CASE(hub_enums_and_constants_use_local_names_and_typed_script_values)
{
    for (const auto mode : {HubMode::Opened, HubMode::Closed}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        const auto hubId = runtime.registerHub("example.child", mode);
        BOOST_REQUIRE(hubId.isValid());
        const auto enumId = runtime.registerHubEnum(hubId, "State", {{"Ready", 1}, {"Done", 2}}, "Task state.");
        BOOST_REQUIRE(enumId.isValid());
        const auto* type = runtime.getType(enumId).value();
        BOOST_TEST(type->getTypeName() == "example.child.State");
        BOOST_TEST(type->getDocumentation() == "Task state.");
        const auto constantId = runtime.registerHubConstant(hubId, "state", RuntimeValue(NomadInteger{2}), type);
        BOOST_REQUIRE(constantId.isValid());
        BOOST_TEST(runtime.getConstantId("example.child.state") == constantId);
        BOOST_TEST(runtime.getConstantType(constantId) == type);
        BOOST_TEST(runtime.getConstantId("state").isInvalid());
        BOOST_TEST(runtime.getTypeByName("State") == nullptr);
        const auto* hub = runtime.getHub(hubId);
        BOOST_REQUIRE(hub->getMember("State") != nullptr);
        BOOST_TEST(std::get<const Type*>(*hub->getMember("State")) == type);
        BOOST_REQUIRE(hub->getMember("State.Ready") != nullptr);
        const auto readyId = std::get<ConstantId>(*hub->getMember("State.Ready"));
        BOOST_TEST(runtime.getConstantType(readyId) == type);
        RuntimeValue ready;
        runtime.getConstantValue(readyId, ready);
        BOOST_TEST(ready.getIntegerValue() == 1);
        BOOST_REQUIRE(hub->getMember("state") != nullptr);
        BOOST_TEST(std::get<ConstantId>(*hub->getMember("state")) == constantId);
        fixture.addFunction("main", "return example.child.state == example.child.State.Done");
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        BOOST_TEST(fixture.execute("main").booleanValue);
    }
}

BOOST_AUTO_TEST_CASE(hub_enum_and_constant_validation_preserves_existing_members)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto otherRuntimeOwner = Runtime::create();
    auto& otherRuntime = *otherRuntimeOwner;
    const auto hubId = runtime.registerHub("example", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    const auto value = RuntimeValue(NomadInteger{42});
    for (const auto invalidId : {HubId::INVALID, HubId{-2}, HubId{NOMAD_ID_MAX}}) {
        BOOST_TEST(runtime.registerHubConstant(invalidId, "value", value, runtime.getIntegerType()).isInvalid());
        BOOST_TEST(runtime.registerHubEnum(invalidId, "State", {{"Ready", 1}}).isInvalid());
    }
    for (const auto* type : {
        static_cast<const Type*>(nullptr), otherRuntime.getIntegerType(), runtime.getVoidType(), runtime.getFunctionNameType()
    }) {
        BOOST_TEST(runtime.registerHubConstant(hubId, "value", value, type).isInvalid());
    }
    BOOST_TEST(runtime.getHub(hubId)->getMembers().empty());
    BOOST_TEST(runtime.getConstantId("example.value").isInvalid());
    BOOST_TEST(runtime.getTypeByName("example.State") == nullptr);

    const auto constantId = runtime.registerHubConstant(hubId, "constant", value, runtime.getIntegerType());
    BOOST_REQUIRE(constantId.isValid());
    BOOST_REQUIRE(runtime.registerHubEnum(hubId, "State", {{"Ready", 1}}).isValid());
    BOOST_REQUIRE(runtime.registerHubVariable("example.variable").isValid());
    BOOST_REQUIRE(runtime.registerClass("example.Class", ClassMode::Closed).isValid());
    BOOST_REQUIRE(runtime.registerHubNativeFunction(
        hubId, "function", [](VirtualMachine*) {}, {}, runtime.getVoidType(), ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerHub("example.child", HubMode::Opened).isValid());
    const auto memberCount = runtime.getHub(hubId)->getMembers().size();
    for (const auto* name : {"constant", "State", "variable", "Class", "function", "child"}) {
        BOOST_TEST(runtime.registerHubConstant(hubId, name, value, runtime.getIntegerType()).isInvalid());
        BOOST_TEST(runtime.registerHubEnum(hubId, name, {{"First", 1}}).isInvalid());
    }
    BOOST_TEST(runtime.getHub(hubId)->getMembers().size() == memberCount);
    RuntimeValue retained;
    runtime.getConstantValue(constantId, retained);
    BOOST_TEST(retained.getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(hub_enums_reject_invalid_values_without_publishing_a_type_or_constants)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto hubId = runtime.registerHub("example", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    for (const auto& values : std::vector<std::vector<EnumValueDefinition>>{
        {}, {{"", 1}},
        {{"First", 1}, {"First", 2}}, {{"First", 1}, {"Second", 1}}
    }) {
        BOOST_TEST(runtime.registerHubEnum(hubId, "State", values).isInvalid());
        BOOST_TEST(runtime.getTypeByName("example.State") == nullptr);
        BOOST_TEST(runtime.getHub(hubId)->getMembers().empty());
        BOOST_TEST(runtime.getConstantId("example.State.First").isInvalid());
    }
    const auto reservedId = runtime.registerConstant(
        "example.State.Reserved", RuntimeValue(NomadInteger{42}), runtime.getIntegerType()
    );
    BOOST_REQUIRE(reservedId.isValid());
    BOOST_TEST(runtime.registerHubEnum(hubId, "State", {{"First", 1}, {"Reserved", 2}}).isInvalid());
    BOOST_TEST(runtime.getTypeByName("example.State") == nullptr);
    BOOST_TEST(runtime.getConstantId("example.State.First").isInvalid());
    BOOST_TEST(runtime.getConstantId("example.State.Reserved") == reservedId);
}

BOOST_AUTO_TEST_CASE(hub_constants_retain_object_values_without_taking_the_callers_reference)
{
    const auto before = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto hubId = runtime.registerHub("example", HubMode::Opened);
        BOOST_REQUIRE(hubId.isValid());
        RuntimeValue value(NomadString{"retained text"});
        const auto constantId = runtime.registerHubConstant(hubId, "text", value, runtime.getStringType());
        BOOST_REQUIRE(constantId.isValid());
        BOOST_TEST(value.getObjectValue()->getReferenceCount() == 2U);
        BOOST_TEST(runtime.registerHubConstant(hubId, "text", value, runtime.getStringType()).isInvalid());
        BOOST_TEST(value.getObjectValue()->getReferenceCount() == 2U);
        value.freeObjectValue();
        RuntimeValue retained;
        runtime.getConstantValue(constantId, retained);
        BOOST_TEST(retained.getStringObject()->getString() == "retained text");
        BOOST_TEST(retained.getObjectValue()->getReferenceCount() == 1U);
    }
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(direct_and_hub_constants_retain_class_references)
{
    const auto before = Runtime::getObjectCount();
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto hubId = runtime.registerHub("example", HubMode::Opened);
        BOOST_REQUIRE(hubId.isValid());
        auto& manager = runtime.getTypeManager();
        const auto typeId = manager.registerClass("ConstantObject", ClassMode::Closed);
        BOOST_REQUIRE(typeId.isValid());
        manager.finalizeCompositeFieldLayout(typeId);
        const auto* type = manager.getType(typeId).value()->asClassType();
        BOOST_REQUIRE(type != nullptr);
        RuntimeValue value;
        value.setObjectValue(new ScriptObject(type));
        const auto directId = runtime.registerConstant("example.direct", value, type);
        const auto scopedId = runtime.registerHubConstant(hubId, "scoped", value, type);
        BOOST_REQUIRE(directId.isValid());
        BOOST_REQUIRE(scopedId.isValid());
        BOOST_TEST(value.getObjectValue()->getReferenceCount() == 3U);
        value.freeObjectValue();

        RuntimeValue direct;
        RuntimeValue scoped;
        runtime.getConstantValue(directId, direct);
        runtime.getConstantValue(scopedId, scoped);
        BOOST_TEST(direct.getObjectValue() == scoped.getObjectValue());
        BOOST_TEST(direct.getObjectValue()->getReferenceCount() == 2U);
        BOOST_TEST(runtime.getConstantType(directId) == type);
        BOOST_TEST(runtime.getConstantType(scopedId) == type);
    }
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(hub_native_functions_use_local_names_and_shared_overload_resolution)
{
    for (const auto mode : {HubMode::Opened, HubMode::Closed}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        const auto hubId = runtime.registerHub("example.child", mode);
        BOOST_REQUIRE(hubId.isValid());
        const auto first = runtime.registerHubNativeFunction(
            hubId, "answer", [](VirtualMachine* machine) { machine->setIntegerResult(40); },
            {}, runtime.getIntegerType(), "Returns forty."
        );
        BOOST_REQUIRE(first.isValid());
        const auto second = runtime.registerHubNativeFunction(
            hubId,
            "answer",
            [](VirtualMachine* machine) { machine->setIntegerResult(machine->getIntegerParameter(0)); },
            {defParameter("value", runtime.getIntegerType(), "")}, runtime.getIntegerType(), ""
        );
        BOOST_REQUIRE(second.isValid());
        BOOST_TEST(runtime.registerHubNativeFunction(
            hubId, "answer", [](VirtualMachine*) {}, {}, runtime.getIntegerType(), ""
        ).isInvalid());
        const auto* member = runtime.getHub(hubId)->getMember("answer");
        BOOST_REQUIRE(member != nullptr);
        const auto* functions = std::get_if<HubFunctions>(member);
        BOOST_REQUIRE(functions != nullptr);
        BOOST_REQUIRE_EQUAL(functions->ids.size(), 2U);
        BOOST_TEST(functions->ids[0] == first);
        BOOST_TEST(functions->ids[1] == second);
        BOOST_TEST(runtime.getNativeFunction(first)->getQualifiedName() == "example.child.answer");
        BOOST_TEST(runtime.getNativeFunction(first)->getDoc() == "Returns forty.");
        BOOST_TEST(runtime.getNativeFunctionId("example.child.answer") == first);
        BOOST_TEST(runtime.getNativeFunctionId("answer").isInvalid());
        fixture.addFunction("main",
            "first = example.child.answer\nsecond = example.child.answer 2\nreturn first + second");
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        BOOST_TEST(fixture.execute("main").integerValue == 42);
    }
}

BOOST_AUTO_TEST_CASE(hub_native_function_validation_does_not_publish_partial_registrations)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto otherRuntimeOwner = Runtime::create();
    auto& otherRuntime = *otherRuntimeOwner;
    const auto nativeFunctionCount = runtime.getNativeFunctions().size();
    const auto hubId = runtime.registerHub("example", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    const auto callback = [](VirtualMachine*) {};
    for (const auto invalidId : {HubId::INVALID, HubId{-2}, HubId{NOMAD_ID_MAX}}) {
        BOOST_TEST(runtime.registerHubNativeFunction(
            invalidId, "answer", callback, {}, runtime.getVoidType(), ""
        ).isInvalid());
    }
    const auto* hub = runtime.getHub(hubId);
    BOOST_TEST(runtime.registerHubNativeFunction(
        hubId, "answer", {}, {}, runtime.getVoidType(), ""
    ).isInvalid());
    for (const auto* returnType : {static_cast<const Type*>(nullptr), otherRuntime.getIntegerType(), runtime.getFunctionNameType()}) {
        BOOST_TEST(runtime.registerHubNativeFunction(
            hubId, "answer", callback, {}, returnType, ""
        ).isInvalid());
    }
    for (const auto& parameter : {
        defParameter("", runtime.getIntegerType(), ""),
        defParameter("value", nullptr, ""),
        defParameter("value", runtime.getVoidType(), ""),
        defParameter("value", otherRuntime.getIntegerType(), "")
    }) {
        BOOST_TEST(runtime.registerHubNativeFunction(
            hubId, "answer", callback, {parameter}, runtime.getVoidType(), ""
        ).isInvalid());
    }
    BOOST_TEST(hub->getMembers().empty());
    BOOST_TEST(runtime.getNativeFunctionId("example.answer").isInvalid());
    BOOST_TEST(runtime.getNativeFunctions().size() == nativeFunctionCount);

    BOOST_REQUIRE(runtime.registerConstant("example.constant", RuntimeValue(NomadInteger{1}),
        runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.registerHubVariable("example.variable").isValid());
    BOOST_REQUIRE(runtime.registerClass("example.Class", ClassMode::Closed).isValid());
    BOOST_REQUIRE(runtime.createEnum("example.State", {{"Ready", 1}}).isValid());
    BOOST_REQUIRE(runtime.registerHub("example.child", HubMode::Opened).isValid());
    for (const auto* name : {"constant", "variable", "Class", "State", "child"}) {
        BOOST_TEST(runtime.registerHubNativeFunction(
            hubId, name, callback, {}, runtime.getVoidType(), ""
        ).isInvalid());
        BOOST_TEST(runtime.getNativeFunctionId("example." + NomadString(name)).isInvalid());
    }
    BOOST_TEST(runtime.getNativeFunctions().size() == nativeFunctionCount);
}

BOOST_AUTO_TEST_CASE(hub_native_functions_preserve_hidden_caller_source_parameters)
{
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    const auto hubId = runtime.registerHub("example", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    NomadString file;
    NomadString function;
    NomadString message;
    NomadInteger line = 0;
    BOOST_REQUIRE(runtime.registerHubNativeFunction(
        hubId, "record", [&](VirtualMachine* machine) {
            file = machine->getStringParameter(0)->getString();
            function = machine->getStringParameter(1)->getString();
            line = machine->getIntegerParameter(2);
            message = machine->getStringParameter(3)->getString();
        },
        {
            defParameter("file", runtime.getFileNameType(), ""),
            defParameter("$function", runtime.getFunctionNameType(), ""),
            defParameter("line", runtime.getLineNumberType(), ""),
            defParameter("message", runtime.getStringType(), "")
        }, runtime.getVoidType(), ""
    ).isValid());
    fixture.addSources({{{"main", {"caller.nomad", "\nexample.record \"recorded\"\nreturn 42"}}}, {}});
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 42);
    BOOST_TEST(file == "caller.nomad");
    BOOST_TEST(function == "main");
    BOOST_TEST(line == 2);
    BOOST_TEST(message == "recorded");
}

BOOST_AUTO_TEST_CASE(declaration_modes_are_consistent_across_files_in_either_order)
{
    for (const auto& modes : {
        std::pair{"hub ", "hub "},
        std::pair{"hub ", "open hub "},
        std::pair{"open hub ", "hub "}
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("b", NomadString(modes.second) + "example\nsecond = 2\nend");
        fixture.addFunction("a", NomadString(modes.first) + "example\nfirst = 1\nend");
        BOOST_TEST(!fixture.compile());
        BOOST_TEST(fixture.hasError("Cannot declare hub 'example'"));
    }
    LanguageTestFixture fixture;
    fixture.addFunction("b", "open hub example\nsecond = 2\nend");
    fixture.addFunction("a", "open hub example\nfirst = 1\nend");
    fixture.addFunction("main", "example.first = 10\nreturn example.first + example.second");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 12);
}

BOOST_AUTO_TEST_CASE(host_modes_control_script_extension_without_changing_mutability)
{
    for (const auto mode : {HubMode::Opened, HubMode::Closed}) {
        for (const auto* declaration : {"hub example", "open hub example"}) {
            LanguageTestFixture fixture;
            BOOST_REQUIRE(fixture.getRuntime().registerHub("example", mode).isValid());
            fixture.addFunction("main", NomadString(declaration) + "\nvalue = 42\nend");
            const auto allowed = mode == HubMode::Opened && NomadStringView(declaration).starts_with("open");
            BOOST_TEST(fixture.compile() == allowed);
        }
    }
    const auto outcome = runSource("hub example\nvalue = 1\nend\nexample.value = 42\nreturn example.value");
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.integerValue == 42);
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    BOOST_TEST(runtime.registerHub("invalid", static_cast<HubMode>(0)).isInvalid());
    BOOST_TEST(!runtime.isHub("invalid"));
    BOOST_REQUIRE(runtime.registerHub("closed", HubMode::Closed).isValid());
    BOOST_TEST(runtime.registerHub("closed", HubMode::Closed).isInvalid());
    BOOST_TEST(runtime.registerHub("closed", HubMode::Opened).isInvalid());
}

BOOST_AUTO_TEST_CASE(dotted_and_nested_namespaces_have_independent_modes)
{
    for (const auto* source : {
        "hub game.audio\nvolume = 1\nend\nhub game\nvalue = 2\nend\nreturn game.audio.volume + game.value",
        "hub game\nvalue = 2\nhub audio\nvolume = 1\nend\nend\nreturn game.audio.volume + game.value"
    }) {
        LanguageTestFixture fixture;
        fixture.addFunction("main", source);
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        BOOST_TEST(fixture.execute("main").integerValue == 3);
        const auto& runtime = fixture.getRuntime();
        BOOST_TEST(runtime.getHub(runtime.getHubId("game"))->getMember("audio") == nullptr);
    }
    LanguageTestFixture fixture;
    fixture.addFunction("main", "hub game.audio\nvolume = 1\nend\nreturn game.audio.volume");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(!fixture.getRuntime().isHub("game"));
    BOOST_TEST(fixture.execute("main").integerValue == 1);
    BOOST_TEST(!compileErrors(
        "open hub game\nhub audio\nend\nend\nhub game.audio\nend"
    ).empty());
}

BOOST_AUTO_TEST_CASE(hub_references_require_qualification_in_every_context)
{
    for (const auto* source : {
        "hub game\nconst value = 1\ncopy = value\nend",
        "hub game\nconst value = 1\nfun read\nreturn value\nend\nend",
        "hub game\nfun first\nreturn 1\nend\nfun second\nreturn first\nend\nend",
        "hub game\nenum State\nReady\nend\nfun read value:State\nreturn value\nend\nend",
        "hub game\nconst value = 1\nhub audio\ncopy = value\nend\nend",
        "open hub game\nend\ngame.missing = 1",
        "fun read\nopen hub game\nend\nend",
        "if true\nopen hub game\nend\nend"
    }) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(source).empty());
        }
    }
    const auto outcome = runSource(
        "argument = 10\nhub game\nconst value = 1\ncopy = game.value\n"
        "fun read value:int\nlocal = value\nreturn local + game.copy\nend\nend\n"
        "return game.read argument"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.integerValue == 11);
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    BOOST_TEST(!context.getInterpreter().execute("open hub game\nend", context));
    BOOST_TEST(!runtime.isHub("game"));
}

BOOST_AUTO_TEST_CASE(open_is_reserved_and_requires_a_supported_declaration)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    BOOST_TEST(runtime.getKeywordId("open").isValid());
    auto compiler = runtime.createCompiler();
    ParseStatementFn parser;
    StatementAvailability availability;
    BOOST_REQUIRE(compiler->getParseStatementFn("hub", parser, availability));
    BOOST_TEST(parser != nullptr);
    BOOST_TEST((availability == StatementAvailability::Compiler));
    BOOST_REQUIRE(compiler->getParseStatementFn("open", parser, availability));
    BOOST_TEST(parser != nullptr);
    BOOST_TEST((availability == StatementAvailability::Compiler));
    PreParseStatementFn preParser;
    for (const auto* name : {"hub", "open"}) {
        BOOST_REQUIRE(compiler->getPreParseStatementFn(name, preParser));
        BOOST_TEST(preParser != nullptr);
    }
    for (const auto* source : {
        "open = 10", "const open = 10", "fun open\nend", "fun read open:int\nend",
        "hub example\nconst open = 10\nend",
        "open", "open example\nend", "open hub", "open hub example trailing\nend"
    }) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!compileErrors(source).empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(hub_ids_support_independent_namespaces_and_catalog_growth)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    BOOST_TEST(runtime.getHubId("missing") == HubId::INVALID);
    BOOST_TEST(runtime.getHub(HubId::INVALID) == nullptr);
    BOOST_TEST(runtime.getHub(HubId{-2}) == nullptr);
    BOOST_TEST(runtime.getHub(HubId{NOMAD_ID_MAX}) == nullptr);
    BOOST_TEST(runtime.getHub(HubId{999999}) == nullptr);

    const auto registeredId = runtime.registerHub("example.child", HubMode::Opened);
    BOOST_REQUIRE(registeredId.isValid());
    BOOST_TEST(runtime.getHubId("example") == HubId::INVALID);
    BOOST_REQUIRE(runtime.registerHub("example", HubMode::Closed).isValid());
    const auto parentId = runtime.getHubId("example");
    const auto childId = runtime.getHubId("example.child");
    BOOST_TEST(registeredId == childId);
    BOOST_REQUIRE(parentId.isValid());
    BOOST_REQUIRE(childId.isValid());
    BOOST_TEST(parentId != childId);
    const auto* parent = runtime.getHub(parentId);
    const auto* child = runtime.getHub(childId);
    BOOST_REQUIRE(parent != nullptr);
    BOOST_REQUIRE(child != nullptr);
    BOOST_TEST((parent->getMode() == HubMode::Closed));
    BOOST_TEST((child->getMode() == HubMode::Opened));

    BOOST_TEST(runtime.registerHub("example.child", HubMode::Opened) == childId);
    for (auto index = 0; index < 64; ++index) {
        BOOST_REQUIRE(runtime.registerHub("additional" + std::to_string(index), HubMode::Opened).isValid());
    }

    BOOST_TEST(runtime.getHubId("example") == parentId);
    BOOST_TEST(runtime.getHubId("example.child") == childId);
    BOOST_TEST(runtime.getHub(parentId) == parent);
    BOOST_TEST(runtime.getHub(childId) == child);
    BOOST_TEST(parent->getMember("child") == nullptr);
}

BOOST_AUTO_TEST_CASE(native_registration_is_idempotent_and_reserves_names)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    BOOST_REQUIRE(runtime.registerHub("example", HubMode::Opened).isValid());
    BOOST_REQUIRE(runtime.registerHub("example", HubMode::Opened).isValid());
    BOOST_REQUIRE(runtime.registerHub("example.inner", HubMode::Opened).isValid());
    BOOST_TEST(runtime.isHub("example.inner"));
    BOOST_TEST(runtime.registerConstant("example", RuntimeValue(NomadInteger{1}), runtime.getIntegerType()).isInvalid());
    BOOST_REQUIRE(runtime.registerConstant("occupied", RuntimeValue(NomadInteger{1}), runtime.getIntegerType()).isValid());
    BOOST_TEST(runtime.registerHub("occupied", HubMode::Opened) == HubId::INVALID);
    BOOST_TEST(!runtime.isHub("occupied"));
    BOOST_TEST(runtime.registerHub("", HubMode::Opened) == HubId::INVALID);
    BOOST_TEST(runtime.registerHub(".invalid", HubMode::Opened) == HubId::INVALID);
    BOOST_TEST(runtime.registerHub("invalid.", HubMode::Opened) == HubId::INVALID);
    BOOST_TEST(runtime.registerHub("invalid..name", HubMode::Opened) == HubId::INVALID);
    BOOST_TEST(!runtime.isHub("invalid"));
}

BOOST_AUTO_TEST_CASE(native_hub_names_are_not_restricted_to_script_identifiers)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    for (const auto* name : {"fun", "123", "with spaces", "with-hyphens", "9 host.child-name"}) {
        const auto id = runtime.registerHub(name, HubMode::Opened);
        BOOST_REQUIRE(id.isValid());
        BOOST_TEST(runtime.registerHub(name, HubMode::Opened) == id);
        BOOST_TEST(runtime.getHubId(name) == id);
        const auto* hub = runtime.getHub(id);
        BOOST_REQUIRE(hub != nullptr);
        BOOST_TEST(hub->getName() == name);
    }
    const auto parentId = runtime.getHubId("9 host");
    BOOST_TEST(parentId == HubId::INVALID);
    const auto childId = runtime.getHubId("9 host.child-name");
    BOOST_REQUIRE(childId.isValid());
    BOOST_TEST((runtime.getHub(childId)->getMode() == HubMode::Opened));
}

BOOST_AUTO_TEST_CASE(script_hub_names_require_identifier_tokens)
{
    for (const auto* name : {"123", "example.123", "example.1child", "with spaces", "with-hyphens"}) {
        BOOST_TEST(!compileErrors(NomadString("hub ") + name + "\nend").empty());
    }
    for (const auto* name : {"fun", "example.fun", "reservedword", "example.reservedword", "example._child2"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        BOOST_REQUIRE(runtime.registerKeyword("reservedword", NomadDoc("Test keyword.")).isValid());
        BOOST_REQUIRE(runtime.registerHub(name, HubMode::Opened).isValid());
        fixture.addFunction("main", NomadString("open hub ") + name + "\nend");
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    }
}

BOOST_AUTO_TEST_CASE(hub_qualified_dynamic_variables_remain_readable_and_writable)
{
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    NomadFloat volume = 0.25f;

    BOOST_REQUIRE(runtime.registerHub("game", HubMode::Opened).isValid());
    BOOST_REQUIRE(runtime.registerDynamicVariable(
        "game.volume",
        [&volume](VirtualMachine*, const RuntimeValue& value) {
            volume = value.getFloatValue();
        },
        [&volume](VirtualMachine*, RuntimeValue& value) {
            value.setFloatValue(volume);
        },
        runtime.getFloatType(),
        NomadDoc("Test game volume.")
    ).isValid());

    fixture.addFunction("main", "game.volume = 0.75\nreturn game.volume");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.floatValue == 0.75f);
    BOOST_TEST(volume == 0.75f);

    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    BOOST_TEST(context.getInterpreter().execute("game.volume = 0.5", context));
    BOOST_TEST(volume == 0.5f);
    BOOST_TEST(!context.getInterpreter().execute("game.volume = \"wrong\"", context));
    BOOST_TEST(context.hasError());
    BOOST_TEST(volume == 0.5f);
}

BOOST_AUTO_TEST_CASE(hub_qualified_read_only_dynamic_variables_remain_unwritable)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    BOOST_REQUIRE(runtime.registerHub("game", HubMode::Opened).isValid());
    BOOST_REQUIRE(runtime.registerDynamicVariable(
        "game.frame",
        nullptr,
        [](VirtualMachine*, RuntimeValue& value) {
            value.setIntegerValue(42);
        },
        runtime.getIntegerType(),
        NomadDoc("Test read-only game frame.")
    ).isValid());

    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);

    BOOST_TEST(context.getInterpreter().execute("game.frame = 10", context) == false);
    BOOST_TEST(context.hasError());
}

BOOST_AUTO_TEST_CASE(hub_qualified_unknown_members_remain_undeclarable_by_assignment)
{
    LanguageTestFixture fixture;
    BOOST_REQUIRE(fixture.getRuntime().registerHub("game", HubMode::Opened).isValid());

    fixture.addFunction("main", "game.unknown = 10");
    BOOST_TEST(!fixture.compile());
    BOOST_TEST(fixture.hasError("Hub members must be declared inside a hub block"));
}

BOOST_AUTO_TEST_CASE(variables_initialize_before_any_entry_and_persist)
{
    LanguageTestFixture fixture;
    fixture.addFunction("declarations",
        "hub example\n"
        "    x = 10\n"
        "    name = \"test\"\n"
        "    fun increment\n"
        "        example.x = example.x + 1\n"
        "        return example.x\n"
        "    end\n"
        "end");
    fixture.addFunction("main", "return example.increment");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 11);
    BOOST_TEST(fixture.execute("main").integerValue == 12);
    BOOST_TEST(fixture.execute("example.increment").integerValue == 13);
    RuntimeValue name;
    fixture.getRuntime().getContextVariableValue(fixture.getRuntime().getContextVariableId("example.name"), name);
    BOOST_TEST(name.getStringValue() == "test");
}

BOOST_AUTO_TEST_CASE(initializers_execute_once_in_declaration_order)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "hub example\nfirst = 10\nsecond = example.first + 2\nend\n"
        "example.first = example.first + 1\n"
        "return example.first + example.second");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 23);
    BOOST_TEST(fixture.execute("main").integerValue == 24);
}

BOOST_AUTO_TEST_CASE(declarations_are_required_and_duplicate_members_are_errors)
{
    BOOST_TEST(!compileErrors("hub example\nend\nexample.missing = 1").empty());
    BOOST_TEST(!compileErrors("hub example\nend\nexample.length = 1").empty());
    BOOST_TEST(!compileErrors("hub example\nx = 1\nend\nhub example\nx = 2\nend").empty());
    BOOST_TEST(!compileErrors("hub example\nx = 1\nend\nhub example\nfun x\nend\nend").empty());
    BOOST_TEST(!compileErrors("hub example\nend\nexample = 1").empty());
    BOOST_TEST(!compileErrors("hub example\nend\nconst example = 1").empty());
    BOOST_TEST(!compileErrors("hub example\nend\nfun example\nend").empty());
    BOOST_TEST(!compileErrors("hub example\nx = 1\nend\nexample.x = \"wrong\"").empty());
    BOOST_TEST(!compileErrors("hub example\nx = 1\ny = x\nend").empty());
}

BOOST_AUTO_TEST_CASE(malformed_or_misplaced_hubs_are_errors)
{
    BOOST_TEST(!compileErrors("hub example\nx = 1").empty());
    BOOST_TEST(!compileErrors("hub example trailing\nend").empty());
    BOOST_TEST(!compileErrors("hub example\nreturn 1\nend").empty());
    BOOST_TEST(!compileErrors("fun inner\nhub example\nend\nend").empty());
    BOOST_TEST(!compileErrors("if true\nhub example\nend\nend").empty());
}

BOOST_AUTO_TEST_CASE(native_hubs_can_be_extended_by_scripts)
{
    LanguageTestFixture fixture;
    BOOST_REQUIRE(fixture.getRuntime().registerHub("example", HubMode::Opened).isValid());
    BOOST_REQUIRE(fixture.getRuntime().registerConstant(
        "example.nativeValue", RuntimeValue(NomadInteger{40}), fixture.getRuntime().getIntegerType()
    ).isValid());
    fixture.addFunction("main", "open hub example\nextra = 2\nend\nreturn example.nativeValue + example.extra");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 42);
}

BOOST_AUTO_TEST_CASE(hub_objects_index_members_without_duplicating_callable_ownership)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    BOOST_REQUIRE(runtime.registerHub("example", HubMode::Opened).isValid());
    const auto id = runtime.getHubId("example");
    const auto* hub = runtime.getHub(id);
    BOOST_REQUIRE(hub != nullptr);
    BOOST_REQUIRE(runtime.registerHub("example", HubMode::Opened).isValid());
    BOOST_TEST(runtime.getHub(id) == hub);
    const auto functionId = runtime.registerHubNativeFunction(
        id, "answer", [](VirtualMachine* machine) { machine->setIntegerResult(42); },
        {}, runtime.getIntegerType(), ""
    );
    BOOST_REQUIRE(functionId.isValid());
    const auto overloadId = runtime.registerHubNativeFunction(
        id, "answer", [](VirtualMachine* machine) { machine->setIntegerResult(machine->getIntegerParameter(0)); },
        {defParameter("value", runtime.getIntegerType(), "")}, runtime.getIntegerType(), ""
    );
    BOOST_REQUIRE(overloadId.isValid());
    const auto* member = hub->getMember("answer");
    BOOST_REQUIRE(member != nullptr);
    const auto* functions = std::get_if<HubFunctions>(member);
    BOOST_REQUIRE(functions != nullptr);
    BOOST_REQUIRE(functions->ids.size() == 2U);
    BOOST_TEST((functions->ids[0] == functionId));
    BOOST_TEST((functions->ids[1] == overloadId));
    BOOST_TEST(runtime.getFunction(functions->ids[0])->getQualifiedName() == "example.answer");
    BOOST_REQUIRE(runtime.createEnum("example.State", {{"Ready", 1}}).isValid());
    BOOST_REQUIRE(hub->getMember("State") != nullptr);
    BOOST_TEST(std::get<const Type*>(*hub->getMember("State")) == runtime.getTypeByName("example.State"));
    BOOST_REQUIRE(hub->getMember("State.Ready") != nullptr);
    BOOST_TEST(std::holds_alternative<ConstantId>(*hub->getMember("State.Ready")));
    BOOST_REQUIRE(runtime.registerDelegate("example.changed", {}).isValid());
    BOOST_REQUIRE(hub->getMember("changed") != nullptr);
    BOOST_TEST(std::holds_alternative<DelegateId>(*hub->getMember("changed")));
    BOOST_REQUIRE(runtime.registerHub("example.child", HubMode::Opened).isValid());
    const auto childId = runtime.getHubId("example.child");
    BOOST_REQUIRE(runtime.getHub(childId) != nullptr);
    BOOST_TEST(hub->getMember("child") == nullptr);
}

BOOST_AUTO_TEST_CASE(explicit_hubs_adopt_existing_qualified_native_registrations)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto constantId = runtime.registerConstant(
        "example.child.value", RuntimeValue(NomadInteger{42}), runtime.getIntegerType()
    );
    BOOST_REQUIRE(constantId.isValid());
    BOOST_REQUIRE(runtime.registerHub("example", HubMode::Opened).isValid());
    const auto* parent = runtime.getHub(runtime.getHubId("example"));
    BOOST_REQUIRE(parent->getMember("child.value") != nullptr);
    BOOST_REQUIRE(runtime.registerHub("example.child", HubMode::Opened).isValid());
    BOOST_TEST(parent->getMember("child.value") == nullptr);
    const auto* child = runtime.getHub(runtime.getHubId("example.child"));
    BOOST_REQUIRE(child->getMember("value") != nullptr);
    BOOST_TEST(std::get<ConstantId>(*child->getMember("value")) == constantId);
}

BOOST_AUTO_TEST_CASE(failed_hub_rebuild_rolls_back_without_changing_existing_catalogs)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto stableId = runtime.registerHub("stable", HubMode::Opened);
    BOOST_REQUIRE(stableId.isValid());
    const auto* stable = runtime.getHub(stableId);
    const auto retainedId = runtime.registerHubConstant(
        stableId, "retained", RuntimeValue{NomadInteger{7}}, runtime.getIntegerType()
    );
    BOOST_REQUIRE(retainedId.isValid());
    const auto constantId = runtime.registerConstant(
        "example.child.conflict", RuntimeValue{NomadInteger{42}}, runtime.getIntegerType()
    );
    const auto dynamicId = runtime.registerDynamicVariable(
        "example.child.conflict", nullptr,
        [](VirtualMachine*, RuntimeValue& value) { value.setIntegerValue(43); },
        runtime.getIntegerType(), ""
    );
    BOOST_REQUIRE(constantId.isValid());
    BOOST_REQUIRE(dynamicId.isValid());

    BOOST_TEST(runtime.registerHub("example.child", HubMode::Opened).isInvalid());
    BOOST_TEST(runtime.getHubId("example.child").isInvalid());
    BOOST_TEST(runtime.getHub(stableId) == stable);
    BOOST_REQUIRE(stable->getMember("retained") != nullptr);
    BOOST_TEST(std::get<ConstantId>(*stable->getMember("retained")) == retainedId);
    BOOST_TEST(stable->getMembers().size() == 1U);
    BOOST_TEST(runtime.getConstantId("example.child.conflict") == constantId);
    BOOST_TEST(runtime.getDynamicVariableId("example.child.conflict") == dynamicId);
    RuntimeValue retained;
    runtime.getConstantValue(constantId, retained);
    BOOST_TEST(retained.getIntegerValue() == 42);
    BOOST_TEST(runtime.registerHub("valid", HubMode::Opened).id == stableId.id + 1);
}

BOOST_AUTO_TEST_CASE(rebuilding_hubs_preserves_native_member_values_and_overloads)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto constantId = runtime.registerConstant(
        "example.child.answer", RuntimeValue(NomadInteger{42}), runtime.getIntegerType()
    );
    const auto typeId = runtime.createEnum("example.child.State", {{"Ready", 1}});
    BOOST_REQUIRE(typeId.isValid());
    const auto* type = runtime.getType(typeId).value();
    const auto eventId = runtime.registerDelegate("example.child.changed", {});
    const auto dynamicVariableId = runtime.registerDynamicVariable(
        "example.child.current", nullptr,
        [](VirtualMachine*, RuntimeValue& value) { value.setIntegerValue(42); },
        runtime.getIntegerType(), ""
    );
    const auto parentId = runtime.registerHub("example", HubMode::Opened);
    BOOST_REQUIRE(parentId.isValid());
    const auto functionId = runtime.registerHubNativeFunction(
        parentId, "child.read", [](VirtualMachine* machine) { machine->setIntegerResult(42); },
        {}, runtime.getIntegerType(), ""
    );
    const auto overloadId = runtime.registerHubNativeFunction(
        parentId,
        "child.read",
        [](VirtualMachine* machine) { machine->setIntegerResult(machine->getIntegerParameter(0)); },
        {defParameter("value", runtime.getIntegerType(), "")}, runtime.getIntegerType(), ""
    );
    BOOST_REQUIRE(constantId.isValid());
    BOOST_REQUIRE(type != nullptr);
    BOOST_REQUIRE(eventId.isValid());
    BOOST_REQUIRE(dynamicVariableId.isValid());
    BOOST_REQUIRE(functionId.isValid());
    BOOST_REQUIRE(overloadId.isValid());
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "example.child.Box", 1, [](Runtime* owningRuntime, TypeId id, const std::vector<const Type*>& arguments) {
            return std::make_unique<ClassType>(owningRuntime, id, "example.child.Box<" + arguments[0]->getTypeName() + ">", ClassMode::Closed, arguments
            );
        }
    ));

    const auto* parent = runtime.getHub(parentId);
    const auto verifyMembers = [&](const Hub* hub, const NomadString& prefix) {
        const auto requireMember = [&](const NomadString& name) {
            const auto* member = hub->getMember(prefix + name);
            BOOST_REQUIRE(member != nullptr);
            return member;
        };
        BOOST_TEST(std::get<ConstantId>(*requireMember("answer")) == constantId);
        BOOST_TEST(std::get<const Type*>(*requireMember("State")) == type);
        BOOST_TEST(std::get<DelegateId>(*requireMember("changed")) == eventId);
        BOOST_TEST(std::get<DynamicVariableId>(*requireMember("current")) == dynamicVariableId);
        BOOST_TEST(std::get<HubTypeFamily>(*requireMember("Box")).argumentCount == 1U);
    };
    verifyMembers(parent, "child.");
    const auto* nativeMember = parent->getMember("child.read");
    BOOST_REQUIRE(nativeMember != nullptr);
    const auto& functions = std::get<HubFunctions>(*nativeMember).ids;
    BOOST_REQUIRE(functions.size() == 2U);
    BOOST_TEST(functions[0] == functionId);
    BOOST_TEST(functions[1] == overloadId);

    const auto childId = runtime.registerHub("example.child", HubMode::Opened);
    BOOST_REQUIRE(childId.isValid());
    BOOST_TEST(parent->getMember("child.answer") == nullptr);
    BOOST_TEST(parent->getMember("child") == nullptr);
    const auto* child = runtime.getHub(childId);
    verifyMembers(child, "");
    BOOST_TEST(child->getMember("read") == nullptr);
    BOOST_REQUIRE(parent->getMember("child.read") != nullptr);
    BOOST_TEST(std::get<HubFunctions>(*parent->getMember("child.read")).ids[0] == functionId);
    BOOST_TEST(std::get<HubFunctions>(*parent->getMember("child.read")).ids[1] == overloadId);

    BOOST_TEST(runtime.registerHub("example.child.answer", HubMode::Opened) == HubId::INVALID);
    BOOST_TEST(!runtime.isHub("example.child.answer"));
    BOOST_TEST(!runtime.isHub("example.child.answer.nested"));
    BOOST_TEST(runtime.getHub(parentId) == parent);
    BOOST_TEST(runtime.getHub(childId) == child);
    verifyMembers(child, "");
    BOOST_TEST(runtime.registerHub("example.child", HubMode::Opened) == childId);
    BOOST_REQUIRE(runtime.registerHub("unrelated", HubMode::Opened).isValid());
    verifyMembers(child, "");
}

BOOST_AUTO_TEST_CASE(initialization_is_explicit_and_independent_of_compiler_lifetime)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    auto secondVirtualMachine = runtime.createVirtualMachine();
    auto calls = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "initialValue", [&calls](VirtualMachine* machine) { ++calls; machine->setIntegerResult(42); },
        {}, runtime.getIntegerType(), ""
    ).isValid());
    {
        auto compiler = runtime.createCompiler();
        CompilerContext context(compiler.get());
        compiler->registerSources(&context, {{
            {"main", {"main.nomad", "hub example\nx = initialValue\nend\nreturn example.x"}},
            {"noop", {"noop.nomad", "return 1"}}
        }, {}});
        compiler->registerPhaseHook([&](CompilerContext*, CompilationPhase) { BOOST_TEST(calls == 0); });
        BOOST_REQUIRE_MESSAGE(compiler->compileScripts(&context),
            (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : "Compilation failed"));
    }
    BOOST_TEST(calls == 0);
    virtualMachine->executeFunction(runtime.getScriptFunctionId("noop"));
    BOOST_TEST(virtualMachine->getIntegerResult() == 1);
    RuntimeValue secondResult{NomadInteger{19}};
    secondVirtualMachine->executeFunction(runtime.getScriptFunctionId("noop"), {}, secondResult);
    BOOST_TEST(secondResult.getIntegerValue() == 1);
    auto machine = runtime.createVirtualMachine();
    machine->run(runtime.getScriptFunction(runtime.getScriptFunctionId("noop")), {});
    BOOST_TEST(machine->getIntegerResult() == 1);
    BOOST_TEST(calls == 0);
    runtime.initializeScripts();
    runtime.initializeScripts();
    BOOST_TEST(calls == 1);
    RuntimeValue result;
    virtualMachine->executeFunction(runtime.getScriptFunctionId("main"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 42);
    secondVirtualMachine->executeFunction(runtime.getScriptFunctionId("main"), {}, secondResult);
    BOOST_TEST(secondResult.getIntegerValue() == 42);
    BOOST_TEST(calls == 1);
    const auto* hub = runtime.getHub(runtime.getHubId("example"));
    BOOST_REQUIRE(hub != nullptr);
    BOOST_REQUIRE(hub->getMember("x") != nullptr);
    BOOST_TEST(std::holds_alternative<VariableId>(*hub->getMember("x")));
    BOOST_TEST(hub->getMembers().size() == 1U);
}

BOOST_AUTO_TEST_CASE(analysis_resolves_members_without_installing_or_executing_initializers)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{
        {"main", {"main.nomad", "hub example\nvalue = 42\nend\nreturn example.value"}}
    }, {}});
    const auto instructionCount = runtime.getInstructions().size();
    BOOST_REQUIRE(compiler->compileScripts(&context, CompilationTarget::Analysis));
    BOOST_TEST(runtime.getInstructions().size() == instructionCount);
    BOOST_TEST(runtime.getContextVariableType(runtime.getContextVariableId("example.value")) == runtime.getIntegerType());
    BOOST_CHECK_THROW(runtime.initializeScripts(), VirtualMachineException);
}

BOOST_AUTO_TEST_CASE(static_values_are_installed_without_executable_assignments)
{
    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "hub example\nx = 10\ny = example.x + 2\nname = \"test\"\nend\n"
        "example.x = example.x + 1\nreturn example.x + example.y");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* initializer = runtime.getScriptFunction(runtime.getScriptFunctionId("$init"));
    BOOST_REQUIRE(initializer != nullptr);
    BOOST_TEST(initializer->getFunctionEnd() - initializer->getFunctionStart() == 1U);
    const auto start = initializer->getFunctionStart();
    BOOST_TEST(runtime.getInstructions()[start].fn ==
        runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_return)));
    std::vector<const ScriptFunction*> functions;
    std::as_const(runtime).getScriptFunctions(functions);
    BOOST_TEST(std::ranges::count_if(functions, [](const auto* function) {
        return function->getPath() == "main.nomad";
    }) == 2U);
    RuntimeValue value;
    runtime.getContextVariableValue(runtime.getContextVariableId("example.y"), value);
    BOOST_TEST(value.getIntegerValue() == 12);
    BOOST_TEST(fixture.execute("main").integerValue == 23);
    BOOST_TEST(fixture.execute("main").integerValue == 24);
}

BOOST_AUTO_TEST_CASE(runtime_initializers_follow_script_names_not_registration_order)
{
    LanguageTestFixture fixture;
    fixture.addFunction("b", "open hub example\nb = initVar\na = 1\nend");
    fixture.addFunction("a",
        "fun initVar\nexample.a = example.a + 1\nreturn example.a\nend\n"
        "open hub example\nc = initVar\nend");
    fixture.addFunction("main", "assert example.a == 3\nreturn example.b * 10 + example.c");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 32);
    BOOST_TEST(fixture.execute("main").integerValue == 32);
}

BOOST_AUTO_TEST_CASE(runtime_dependent_strings_have_initialized_empty_storage)
{
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "readLater",
        [](VirtualMachine* machine) {
            RuntimeValue value;
            auto* runtime = machine->getRuntime();
            runtime->getContextVariableValue(runtime->getContextVariableId("example.later"), value);
            BOOST_REQUIRE(value.getObjectValue() != nullptr);
            machine->setStringResult(value.getStringValue());
        },
        {}, runtime.getStringType(), ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "initialText", [](VirtualMachine* machine) { machine->setStringResult("ready"); },
        {}, runtime.getStringType(), ""
    ).isValid());
    fixture.addFunction("main",
        "hub example\nfirst = readLater\nlater = initialText\nend\n"
        "assert example.later == \"ready\"\nreturn example.first");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").text.empty());
}

BOOST_AUTO_TEST_CASE(initializer_type_cycles_and_void_values_are_compile_errors)
{
    BOOST_TEST(!compileErrors(
        "hub example\na = initA\nend\nfun initA\nreturn example.a + 1\nend"
    ).empty());
    BOOST_TEST(!compileErrors("fun noValue\nend\nhub example\na = noValue\nend").empty());
}

BOOST_AUTO_TEST_CASE(hub_variable_reads_are_qualified_and_locals_still_shadow_them)
{
    const auto outcome = runSource(
        "hub example\na = 2\nfun read a:int\nreturn a + example.a\nend\nend\n"
        "return example.read 1");
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_TEST(outcome.integerValue == 3);
    BOOST_TEST(!compileErrors("hub example\na = 2\nfun read\nreturn a\nend\nend").empty());
    BOOST_TEST(!compileErrors("a = 1\nhub example\nb = a\nend").empty());
    BOOST_TEST(!compileErrors("a = 1\nhub example\nb = $\"{a}\"\nend").empty());
    BOOST_TEST(!compileErrors("a = 1\nhub example\nb = $\"{a + 1}\"\nend").empty());
}

BOOST_AUTO_TEST_CASE(initializer_callbacks_keep_function_scope_and_retained_nested_captures)
{
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    LanguageTestFixture fixture;
    fixture.addFunction("signatures",
        "delegate Measure value:int return string\n"
        "delegate Factory offset:int return Measure\n"
    );
    const auto keepDeclarations = NomadString{R"nomad(
private fun keep operation:Measure
    return operation
end
private fun keepFactory operation:Factory
    return operation
end
)nomad"};
    fixture.addFunction("firstSource", keepDeclarations + R"nomad(
hub first
    private const label = "first"
    const base = 10
    factory = keepFactory fun offset
        first.calls = first.calls + 1
        increment = offset + first.base
        return keep fun value
            return $"{first.label}:{increment + value}"
        end
    end
    calls = 0
end
)nomad");
    fixture.addFunction("secondSource", keepDeclarations + R"nomad(
hub second
    private const label = "second"
    const base = 20
    factory = keepFactory fun offset
        second.calls = second.calls + 1
        increment = offset + second.base
        return keep fun value
            return $"{second.label}:{increment + value}"
        end
    end
    calls = 0
end
)nomad");
    fixture.addFunction("main", R"nomad(
assert first.calls == 0
assert second.calls == 0
firstOperation = Factory.invoke 2 first.factory
secondOperation = Factory.invoke 3 second.factory
assert first.calls == 1
assert second.calls == 1
return $"{Measure.invoke 1 firstOperation}/{Measure.invoke 2 secondOperation}"
)nomad");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.text == "first:13/second:25");
}

BOOST_AUTO_TEST_CASE(initializer_callbacks_reject_entry_frame_captures_with_source_diagnostics)
{
    struct CaptureCase {
        NomadString prefix;
        NomadString identifier;
        NomadIndex line;
    };
    const CaptureCase cases[]{
        {"entryValue = 7\n", "entryValue", 8},
        {"params entryParameter:int\n", "entryParameter", 8},
        {"", "missingBodyValue", 7}
    };
    for (const auto& test : cases) {
        LanguageTestFixture fixture;
        fixture.addFunction("initializers",
            "delegate Read return int\n"
            "fun keep operation:Read\nreturn operation\nend\n" +
            test.prefix +
            "hub state\noperation = keep fun\nreturn " + test.identifier + "\nend\nend\n"
        );
        BOOST_TEST(!fixture.compile());
        const auto* error = fixture.findError("Unknown identifier: " + test.identifier);
        BOOST_REQUIRE_MESSAGE(error != nullptr, fixture.getDiagnostics());
        BOOST_TEST(error->sourceName == "initializers.nomad");
        BOOST_TEST(error->line == test.line);
    }

    LanguageTestFixture fixture;
    fixture.addFunction("types",
        "delegate Read return int\n"
        "fun keep operation:Read\nreturn operation\nend\n"
        "class Owner\nvalue = 7\nend\n"
    );
    const auto object = ScriptSource{
        .scriptName = "object",
        .source = {"object.nomad",
            "hub state\noperation = keep fun\nreturn this.value\nend\nend\n"},
        .receiverTypeName = "Owner"
    };
    fixture.addSources({{object}, {}});
    BOOST_TEST(!fixture.compile());
    const auto* error = fixture.findError("this");
    BOOST_REQUIRE_MESSAGE(error != nullptr, fixture.getDiagnostics());
    BOOST_TEST(error->sourceName == "object.nomad");
    BOOST_TEST(error->line == 3U);
}

BOOST_AUTO_TEST_CASE(duplicate_initializers_across_scripts_are_errors)
{
    LanguageTestFixture fixture;
    fixture.addFunction("a", "open hub example\nx = 10\nend");
    fixture.addFunction("b", "open hub example\ny = 11\nx = 10\nend");
    BOOST_TEST(!fixture.compile());
    BOOST_TEST(fixture.getDiagnostics().find("more than one initializer") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(initializer_diagnostics_keep_the_original_source)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{
        {"a", {"a.nomad", "hub first\nvalue = 10\nend"}},
        {"b", {"b.nomad", "hub second\nvalue = missingValue\nend"}}
    }, {}});
    BOOST_TEST(!compiler->compileScripts(&context));
    BOOST_REQUIRE(context.getFirstError().has_value());
    BOOST_TEST(context.getFirstError()->sourceName == "b.nomad");
    BOOST_TEST(context.getFirstError()->line == 2U);
}

BOOST_AUTO_TEST_CASE(embedding_initializes_before_executing_functions)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{
        {"main", {"main.nomad",
            "fun calculate\nreturn 42\nend\nhub example\nvalue = calculate\nend\n"
            "assert example.value == 42\nexample.value = example.value + 1"}}
    }, {}});
    BOOST_REQUIRE(compiler->compileScripts(&context));
    compiler.reset();
    runtime.initializeScripts();
    virtualMachine->executeFunction(runtime.getScriptFunctionId("main"));
    RuntimeValue value;
    runtime.getContextVariableValue(runtime.getContextVariableId("example.value"), value);
    BOOST_TEST(value.getIntegerValue() == 43);
}

BOOST_AUTO_TEST_SUITE_END()
