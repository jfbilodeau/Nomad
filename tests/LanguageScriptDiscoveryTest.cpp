// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>
#include <TestDirectory.hpp>

#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Closure.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/test/unit_test.hpp>

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace nomad;
using namespace nomad::test;

BOOST_AUTO_TEST_SUITE(language_script_discovery)

BOOST_AUTO_TEST_CASE(file_private_names_shadow_public_names_and_keep_same_basename_files_distinct) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "invokePrivate",
        [&runtime](VirtualMachine* machine) {
            const auto callback = machine->createClosure(&runtime, machine->getCallableIdParameter(0));
            const auto result = Interpreter(*machine).runFunction(*callback, {});
            machine->setIntegerResult(result.getValue().getIntegerValue());
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType()), "")},
        runtime.getIntegerType(),
        ""
    ).isValid());
    const auto source = [](const int value) {
        return "private class Token\nvalue = " + std::to_string(value) +
            "\nfun number\nreturn " + std::to_string(value) + "\nend\nend\n"
            "private struct State\nchild = new Token\nend\n"
            "private const offset = 2\n"
            "open hub shared\nprivate count = 0\n"
            "private fun compute\nshared.count = shared.count + 1\nreturn shared.count + offset\nend\nend\n"
            "private fun compute\nstate = new State\n"
            "return state.child.value + (shared.compute)\nend\n"
            "assert (Token.number) == " + std::to_string(value) + "\n"
            "assert (invokePrivate compute) == " + std::to_string(value + 3) + "\n"
            "return compute\n";
    };
    fixture.addSources({{
        {"first", {"editor:first", source(4), NomadPath{"first"} / "definitions.nomad"}},
        {"second", {"editor:second", source(9), NomadPath{"second"} / "definitions.nomad"}},
        {"public", {"public.nomad",
            "class Token\nvalue = 100\nend\nconst offset = 50\n"
            "fun compute\nreturn 200\nend\nreturn (new Token).value + offset + (compute)\n"}}
    }, {}});
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("first").integerValue == 8);
    BOOST_TEST(fixture.execute("second").integerValue == 13);
    BOOST_TEST(fixture.execute("public").integerValue == 350);
    const auto firstName = runtime.resolveDeclarationName("Token", "editor:first");
    const auto secondName = runtime.resolveDeclarationName("Token", "editor:second");
    BOOST_TEST(firstName != secondName);
    BOOST_TEST(firstName.find("first/definitions.nomad$Token") != NomadString::npos);
    BOOST_TEST(secondName.find("second/definitions.nomad$Token") != NomadString::npos);
    BOOST_TEST(runtime.getTypeByName(firstName) != runtime.getTypeByName(secondName));
    BOOST_TEST(!runtime.getTypeByName(firstName)->isInternal());
}

BOOST_AUTO_TEST_CASE(file_private_types_functions_constants_and_hub_variables_are_not_visible_elsewhere) {
    for (const auto* body : {
        "return hidden\n",
        "return shared.count\n",
        "return secret\n",
        "return $\"{secret}\"\n",
        "value = new Hidden\nreturn 0\n",
        "fun read value:Hidden\nreturn 0\nend\nreturn 0\n",
        "fun use value:State\nreturn 0\nend\nreturn 0\n"
    }) {
        BOOST_TEST_CONTEXT(body) {
            LanguageTestFixture fixture;
            fixture.addSources({{
                {"definitions", {"definitions.nomad",
                    "private class Hidden\nend\nprivate struct State\nvalue = 1\nend\n"
                    "private const secret = 7\nprivate fun hidden\nreturn secret\nend\n"
                    "open hub shared\nprivate count = 3\nend\n"}},
                {"consumer", {"consumer.nomad", body}}
            }, {}});
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(!fixture.getDiagnostics().empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(file_private_interpreter_lookup_uses_active_frames_not_supplied_source_labels) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "inspectFileFrame",
        [](VirtualMachine* machine) {
            const auto* callable = machine->getCurrentCallable();
            BOOST_REQUIRE(callable != nullptr);
            const Interpreter interpreter(*machine);
            InterpreterContext frame(interpreter, *callable);
            BOOST_REQUIRE(interpreter.execute("shared.count = shared.count + secret", frame));
            BOOST_REQUIRE(interpreter.execute("local = new Hidden", frame));
            BOOST_REQUIRE(interpreter.execute("hidden", frame));
            machine->setIntegerResult(frame.getResult()->getValue().getIntegerValue());
        },
        {},
        runtime.getIntegerType(),
        ""
    ).isValid());
    fixture.addFunction("main",
        "private class Hidden\nend\nprivate const secret = 4\n"
        "private fun hidden\nreturn shared.count\nend\n"
        "open hub shared\nprivate count = 1\nend\nreturn inspectFileFrame\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("main").integerValue == 5);
    const Interpreter interpreter(fixture.getVirtualMachine());
    InterpreterContext console(interpreter);
    for (const auto* expression : {"hidden", "secret", "shared.count", "new Hidden"}) {
        BOOST_TEST_CONTEXT(expression) {
            BOOST_TEST(!interpreter.execute(SourceText{"main.nomad", expression}, console));
            BOOST_TEST(console.hasError());
        }
    }
}

BOOST_AUTO_TEST_CASE(file_private_hub_reference_initializers_and_qualified_member_calls_execute_normally) {
    const auto outcome = runSource(
        "private class CounterState\nvalue = 0\nend\n"
        "private const increment = 2\n"
        "open hub counters\nprivate state = new CounterState\n"
        "private fun advance\n"
        "counters.state.value = counters.state.value + increment\nreturn counters.state.value\nend\n"
        "fun next\nreturn counters.advance\nend\nend\n"
        "assert (counters.next) == 2\nassert (counters.next) == 4\nreturn counters.next\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 6);
}

BOOST_AUTO_TEST_CASE(script_names_are_derived_from_relative_paths)
{
    TestDirectory directory("nomad_language_test_names");
    directory.write("init.nomad", "return 1");
    directory.write("entities/player.nomad", "return 2");
    directory.write("scene/play/intro.nomad", "return 3");
    directory.write("notes.txt", "this is not a function");
    directory.write("entities/readme.md", "neither is this");

    LanguageTestFixture fixture;
    fixture.addSources(loadSourcePaths(std::vector{directory.getPath()}));

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

    auto& runtime = fixture.getRuntime();
    BOOST_TEST(runtime.getScriptFunctionId("init").isValid());
    BOOST_TEST(runtime.getScriptFunctionId("entities.player").isValid());
    BOOST_TEST(runtime.getScriptFunctionId("scene.play.intro").isValid());
    BOOST_TEST(runtime.getScriptFunctionId("notes").isInvalid());
    BOOST_TEST(runtime.getScriptFunctionId("entities.readme").isInvalid());

    BOOST_TEST(fixture.execute("init").integerValue == 1);
    BOOST_TEST(fixture.execute("entities.player").integerValue == 2);
    BOOST_TEST(fixture.execute("scene.play.intro").integerValue == 3);
}

BOOST_AUTO_TEST_CASE(discovered_functions_call_each_other)
{
    TestDirectory directory("nomad_language_test_calls");
    directory.write("init.nomad", "return entities.player.speed 3");
    directory.write("entities/player/speed.nomad", "params factor:int\nreturn factor * 5");

    LanguageTestFixture fixture;
    fixture.addSources(loadSourcePaths(std::vector{directory.getPath()}));

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.execute("init").integerValue == 15);
}

BOOST_AUTO_TEST_CASE(object_script_bodies_remain_bound_while_receiver_independent_helpers_are_auto_static) {
    LanguageTestFixture fixture;
    fixture.addSources({{
        {"types", {"types.nomad", "class Entity\nprivate stored = 7\nend\n"}},
        {"entities.empty", {"entities/empty.nomad",
            "fun read target:Entity\nreturn target.stored\nend\nreturn 0\n"}, {}, {}, "Entity"},
        {"main", {"main.nomad", "owner = new Entity\nreturn Entity.read owner\n"}}
    }, {}});
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* type = runtime.getTypeByName("Entity")->asCompositeType();
    const auto initializer = runtime.resolveMethod(type, "entities.empty", {});
    BOOST_REQUIRE(initializer.isResolved());
    BOOST_TEST(runtime.getMethod(initializer.id)->getReceiverType() == type);
    BOOST_TEST(type->getMethod("read")->getReceiverType() == nullptr);
    BOOST_TEST(fixture.execute("main").integerValue == 7);
    const Interpreter interpreter(fixture.getVirtualMachine());
    BOOST_CHECK_THROW((void)interpreter.runStaticMethod(initializer.id, {}), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(object_script_roots_compile_receiver_bound_initializers_and_shared_methods) {
    TestDirectory directory("nomad_object_script_methods");
    directory.write("types.nomad", "class Entity\nend");
    directory.write("entities/player.nomad",
        "params start:int\nthis.x = start\n(this).y = 0\n"
        "fun moveHome\nthis.x = 0\nthis.y = 0\nreturn this.x + this.y\nend\n"
        "fun move amount:int\nthis.x = this.x + amount\nreturn this.x\nend\n"
        "fun move amount:float\nreturn amount + 0.5\nend\n"
        "this.move 2\nreturn $\"entity:{this.x}\"\n");
    directory.write("entities/other.nomad",
        "this.extra = 7\nfun moveOther amount:int\nthis.x = this.x + amount\nreturn this.x\nend");
    directory.write("main.nomad", "entity = new Entity\nreturn entity.move 3");

    LanguageTestFixture fixture;
    const std::vector<SourceRoot> sources{{directory.getPath()}};
    const std::vector<ObjectScriptRoot> roots{{directory.getPath() / "entities", "Entity"}};
    fixture.getCompiler().registerSourceRoots(sources);
    fixture.getCompiler().registerObjectScriptRoots(roots);
    fixture.addSources({});
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    auto& runtime = fixture.getRuntime();
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    const auto initializer = runtime.resolveMethod(type, "entities.player", {runtime.getIntegerType()});
    const auto moveHome = runtime.resolveMethod(type, "moveHome", {});
    const auto moveOther = runtime.resolveMethod(type, "moveOther", {runtime.getIntegerType()});
    BOOST_REQUIRE(initializer.isResolved());
    BOOST_REQUIRE(moveHome.isResolved());
    BOOST_REQUIRE(moveOther.isResolved());
    BOOST_TEST(runtime.getScriptFunctionId("entities.player").isInvalid());
    BOOST_TEST(runtime.getScriptFunctionId("moveHome").isInvalid());
    BOOST_TEST(fixture.execute("main").integerValue == 3);

    const Interpreter interpreter(fixture.getVirtualMachine());
    BOOST_CHECK_THROW((void)interpreter.runFunction(initializer.id, {}), std::invalid_argument);
    const auto first = interpreter.construct(type->getConstructors().front()->getId(), {});
    const auto second = interpreter.construct(type->getConstructors().front()->getId(), {});
    const InterpreterValue start(runtime.getIntegerType(), RuntimeValue{NomadInteger{11}});
    const auto result = interpreter.runObjectMethod(first, initializer.id, {&start, 1});
    BOOST_TEST(result.getValue().getStringValue() == "entity:13");
    auto firstReceiver = interpreter.createObjectReceiver(*type, first.getValue().getObjectValue());
    auto secondReceiver = interpreter.createObjectReceiver(*type, second.getValue().getObjectValue());
    BOOST_TEST(firstReceiver->getMemberValue("x").getValue().getIntegerValue() == 13);
    BOOST_TEST(secondReceiver->getMemberValue("x").getValue().getIntegerValue() == 0);
    BOOST_TEST(interpreter.runObjectMethod(first, moveOther.id, {&start, 1})
        .getValue().getIntegerValue() == 24);
    BOOST_TEST(interpreter.runObjectMethod(first, moveHome.id, {}).getValue().getIntegerValue() == 0);
    BOOST_TEST(secondReceiver->getMemberValue("x").getValue().getIntegerValue() == 0);
}

BOOST_AUTO_TEST_CASE(object_script_inline_callbacks_capture_the_live_receiver) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    std::unique_ptr<Closure> callback;
    const auto* callbackType = runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "keepCallback",
        [&](VirtualMachine* machine) {
            callback = machine->createClosure(&runtime, machine->getCallableIdParameter(0));
        },
        {defParameter("callback", callbackType, "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    fixture.addSources({{
        {"types", {"types.nomad", "class Entity\nend"}},
        {"entities.player", {"editor:player",
            "this.value = 42\nkeepCallback fun\nreturn this.value\nend"}, {}, {}, "Entity"}
    }, {}});
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    const auto initializer = runtime.resolveMethod(type, "entities.player", {});
    BOOST_REQUIRE(initializer.isResolved());
    const Interpreter interpreter(fixture.getVirtualMachine());
    const auto entity = interpreter.construct(type->getConstructors().front()->getId(), {});
    (void)interpreter.runObjectMethod(entity, initializer.id, {});
    BOOST_REQUIRE(callback != nullptr);
    auto receiver = interpreter.createObjectReceiver(*type, entity.getValue().getObjectValue());
    const InterpreterValue value(runtime.getIntegerType(), RuntimeValue{NomadInteger{49}});
    receiver->setMemberValue("value", value);
    BOOST_TEST(interpreter.runFunction(*callback, {}).getValue().getIntegerValue() == 49);
}

BOOST_AUTO_TEST_CASE(object_script_receiver_and_method_errors_preserve_class_rules) {
    struct InvalidObjectScript {
        NomadString receiver;
        NomadString body;
        NomadString otherBody;
        NomadString diagnostic;
    };
    for (const auto& scenario : std::vector<InvalidObjectScript>{
        {"Missing", "return 1", "", "public class receiver"},
        {"int", "return 1", "", "public class receiver"},
        {"Entity", "params this:Entity\nreturn 1", "", "cannot be a parameter"},
        {"Entity", "this.value = 1", "this.value = \"wrong\"", "Cannot assign type"},
        {"Entity", "this.value = 1\nhub shared\nvalue = this.value\nend", "", "cannot read the object receiver"},
        {"Entity", "this.value = 1\nfun reset\nthis.extra = 2\nend", "", "Unknown class field 'extra'"},
        {"Entity", "this.value = 1\nfun reset\nthis.value = 0\nend\nreset", "", "Unknown statement"},
        {"Entity", "fun reset\nend", "fun reset\nend", "Cannot register object script method 'reset'"}
    }) {
        BOOST_TEST_CONTEXT(scenario.body) {
            LanguageTestFixture fixture;
            fixture.addSources({{
                {"types", {"types.nomad", "class Entity\nend"}},
                {"entities.player", {"entities/player.nomad", scenario.body}, {}, {}, scenario.receiver},
                {"entities.other", {"entities/other.nomad", scenario.otherBody}, {}, {}, scenario.receiver}
            }, {}});
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.hasError(scenario.diagnostic), fixture.getDiagnostics());
        }
    }
}

BOOST_AUTO_TEST_CASE(object_scripts_and_retained_callbacks_can_use_private_receiver_members) {
    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    std::unique_ptr<Closure> callback;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "keepPrivateCallback",
        [&](VirtualMachine* machine) {
            callback = machine->createClosure(&runtime, machine->getCallableIdParameter(0));
        },
        {defParameter("callback", runtime.getTypeManager().getCallbackType({}, runtime.getIntegerType()), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    fixture.addSources({{
        {"types", {"types.nomad",
            "class Entity\nprivate stored = 3\n"
            "prop width\nreturn this.stored + 1\nprivate set\nthis.stored = value - 1\nend\n"
            "private fun advance\nthis.stored = this.stored + 1\nreturn this.stored\nend\nend"}},
        {"entities.player", {"editor:player",
            "this.width = 7\nfun reset\nthis.stored = 0\nreturn this.advance\nend\n"
            "keepPrivateCallback fun\nreturn this.stored\nend\nreturn this.width"}, {}, {}, "Entity"}
    }, {}});
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    const auto initializer = runtime.resolveMethod(type, "entities.player", {});
    const auto reset = runtime.resolveMethod(type, "reset", {});
    BOOST_REQUIRE(initializer.isResolved());
    BOOST_REQUIRE(reset.isResolved());
    const Interpreter interpreter(fixture.getVirtualMachine());
    const auto entity = interpreter.construct(type->getConstructors().front()->getId(), {});
    BOOST_TEST(interpreter.runObjectMethod(entity, initializer.id, {}).getValue().getIntegerValue() == 7);
    BOOST_REQUIRE(callback != nullptr);
    BOOST_TEST(interpreter.runFunction(*callback, {}).getValue().getIntegerValue() == 6);
    BOOST_TEST(interpreter.runObjectMethod(entity, reset.id, {}).getValue().getIntegerValue() == 1);
    BOOST_TEST(interpreter.runFunction(*callback, {}).getValue().getIntegerValue() == 1);
}

BOOST_AUTO_TEST_CASE(object_script_mappings_preserve_editor_snapshots_and_reject_conflicting_receivers) {
    TestDirectory directory("nomad_object_script_snapshots");
    directory.write("types.nomad", "class Entity\nend\nclass Other\nend");
    const auto player = directory.write("entities/player.nomad", "return missing");
    const std::vector<ScriptSource> snapshots{
        {"ignored", {"editor:player", "this.value = 7\nreturn this.value", player}}
    };
    {
        LanguageTestFixture fixture;
        const std::vector<ObjectScriptRoot> roots{{directory.getPath() / "entities", "Entity"}};
        fixture.getCompiler().registerObjectScriptRoots(roots);
        fixture.addSources(loadSourcePaths(std::vector{directory.getPath()}, snapshots));
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        auto& runtime = fixture.getRuntime();
        const auto* type = runtime.getTypeByName("Entity")->asClassType();
        const auto initializer = runtime.resolveMethod(type, "entities.player", {});
        BOOST_REQUIRE(initializer.isResolved());
        const Interpreter interpreter(fixture.getVirtualMachine());
        const auto entity = interpreter.construct(type->getConstructors().front()->getId(), {});
        BOOST_TEST(interpreter.runObjectMethod(entity, initializer.id, {}).getValue().getIntegerValue() == 7);
    }

    LanguageTestFixture fixture;
    const std::vector<ObjectScriptRoot> roots{
        {directory.getPath(), "Other"}, {directory.getPath() / "entities", "Entity"}
    };
    fixture.getCompiler().registerObjectScriptRoots(roots);
    fixture.addSources(loadSourcePaths(std::vector{directory.getPath()}, snapshots));
    BOOST_TEST(!fixture.compile());
    BOOST_TEST(fixture.hasError("conflicting receiver types"));
}

BOOST_AUTO_TEST_CASE(object_script_assignments_preserve_native_property_permissions) {
    for (const auto* body : {"return this.readOnly", "this.readOnly = 1"}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        const auto typeId = runtime.registerClass("NativeReceiver", ClassMode::Closed);
        BOOST_REQUIRE(runtime.registerNativeClassProperty(typeId, {
            .valueType = runtime.getIntegerType(),
            .name = "readOnly",
            .getter = [](VirtualMachine*, RuntimeValue& result) {
                result.setIntegerValue(42);
            },
            .setter = {}
        }).isValid());
        fixture.addSources({{
            {"objects.read", {"objects/read.nomad", body}, {}, {}, "NativeReceiver"}
        }, {}});
        if (NomadStringView(body).starts_with("this.readOnly =")) {
            BOOST_TEST(!fixture.compile());
            BOOST_TEST(fixture.hasError("read-only"), fixture.getDiagnostics());
        } else {
            BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
            const auto resolved = runtime.resolveMethod(runtime.getTypeByName("NativeReceiver"), "objects.read", {});
            BOOST_REQUIRE(resolved.isResolved());
        }
    }
}

BOOST_AUTO_TEST_CASE(compile_errors_report_source_file)
{
    TestDirectory directory("nomad_language_test_errors");
    directory.write("good.nomad", "return 1");
    directory.write("sub/bad.nomad", "a = 1\nreturn missing");

    LanguageTestFixture fixture;
    fixture.addSources(loadSourcePaths(std::vector{directory.getPath()}));

    BOOST_REQUIRE(!fixture.compile());

    const auto* error = fixture.findError("Unknown identifier");
    BOOST_REQUIRE_MESSAGE(error != nullptr, fixture.getDiagnostics());
    BOOST_TEST(error->sourceName.find("bad.nomad") != std::string::npos, error->sourceName);
    BOOST_TEST(error->line == 2u);
}

BOOST_AUTO_TEST_CASE(file_and_directory_name_collision_is_rejected)
{
    TestDirectory directory("nomad_language_test_collision");
    directory.write("scene/play/intro.nomad", "return 1");
    directory.write("scene.play.intro.nomad", "return 2");

    LanguageTestFixture fixture;
    BOOST_CHECK_NO_THROW(fixture.addSources(loadSourcePaths(std::vector{directory.getPath()})));

    // Both files map to the function name `scene.play.intro`.
    BOOST_REQUIRE(!fixture.compile());

    const auto* error = fixture.findError("scene.play.intro");
    BOOST_REQUIRE_MESSAGE(error != nullptr, fixture.getDiagnostics());
    BOOST_TEST(error->message.find("already used") != std::string::npos, error->message);
}

BOOST_AUTO_TEST_CASE(function_colliding_with_function_file_is_rejected)
{
    TestDirectory directory("nomad_language_test_function_collision");
    directory.write("scene/play/intro.nomad", "return 1");
    directory.write("init.nomad", "fun scene.play.intro\nend");

    LanguageTestFixture fixture;
    fixture.addSources(loadSourcePaths(std::vector{directory.getPath()}));

    BOOST_TEST(!fixture.compile());
}

BOOST_AUTO_TEST_CASE(symbolic_linked_directories_are_not_scanned)
{
    TestDirectory directory("nomad_language_test_symlink");
    directory.write("init.nomad", "return 1");

    std::error_code error;
    std::filesystem::create_directory_symlink(
        directory.getPath() / "missing-target",
        directory.getPath() / "linked",
        error
    );

    if (error) {
        BOOST_TEST_MESSAGE("Directory symbolic links are unavailable: " << error.message());
        return;
    }

    LanguageTestFixture fixture;
    BOOST_CHECK_NO_THROW(fixture.addSources(loadSourcePaths(std::vector{directory.getPath()})));
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    BOOST_TEST(fixture.getRuntime().getScriptFunctionId("init").isValid());
}

BOOST_AUTO_TEST_CASE(directory_depth_limit_is_preserved)
{
    TestDirectory directory("nomad_language_test_depth");
    auto relative = std::filesystem::path{};
    for (auto index = 0; index < 9; ++index) {
        relative /= "nested";
    }
    directory.write(relative / "included.nomad", "return 1");
    directory.write(relative / "nested" / "excluded.nomad", "return missing");

    const auto batch = loadSourcePaths(std::vector{directory.getPath()});
    BOOST_REQUIRE(batch.diagnostics.empty());
    BOOST_REQUIRE(batch.sources.size() == 1U);
    BOOST_TEST(batch.sources.front().scriptName.ends_with(".included"));
}

BOOST_AUTO_TEST_SUITE_END()
