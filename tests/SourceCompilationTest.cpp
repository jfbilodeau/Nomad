// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/game/Alignment.hpp>
#include <nomad/game/BodyType.hpp>
#include <nomad/game/Cardinal.hpp>
#include <nomad/game/Game.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/ClassType.hpp>
#include <nomad/script/Documentation.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/InstructionDump.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/StructType.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/ProjectSession.hpp>

#include <TestDirectory.hpp>
#include <TestSystemFunctions.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <sstream>
#include <utility>

using namespace nomad;
using namespace nomad::test;

BOOST_AUTO_TEST_SUITE(compilation)

BOOST_AUTO_TEST_CASE(analysis_resolves_foreign_classes_without_native_factories_or_instances) {
    auto runtime = Runtime::create();
    const auto objectsBefore = Runtime::getObjectCount();
    const SourceBatch batch{{{"foreignAnalysis", {"editor:foreign",
        "foreign class NativeCounter\n"
        "foreign init initial:int\n"
        "foreign prop value:int\n"
        "foreign prop peer:NativePeer\n"
        "foreign prop [index:int]:string\n"
        "foreign fun read other:NativePeer return int\nend\n"
        "foreign class NativePeer\nend\n"
        "counter = new NativeCounter 1\nreturn counter.value\n"
    }}}, {}};
    auto compiler = runtime->createCompiler();
    const auto result = compileSources(batch, *compiler, CompilationTarget::Analysis);
    BOOST_REQUIRE_MESSAGE(
        result.succeeded(),
        (result.diagnostics.empty() ? "" : formatDiagnostic(result.diagnostics.front()))
    );
    const auto* counter = runtime->getTypeByName("NativeCounter")->asClassType();
    const auto* peer = runtime->getTypeByName("NativePeer");
    BOOST_REQUIRE(counter != nullptr);
    BOOST_REQUIRE(peer != nullptr);
    BOOST_TEST(!runtime->getTypeManager().hasNativeClassFactory("NativeCounter"));
    BOOST_TEST(counter->getProperty("peer")->getValueType() == peer);
    BOOST_TEST(counter->getMethod("read")->getReturnType() == runtime->getIntegerType());
    BOOST_REQUIRE(counter->getConstructors().size() == 1U);
    BOOST_TEST(counter->getNativeIndexer(1)->valueType == runtime->getStringType());
    const auto* function = runtime->getScriptFunction(runtime->getScriptFunctionId("foreignAnalysis"));
    BOOST_TEST(function->getReturnType() == runtime->getIntegerType());
    BOOST_TEST(!function->isCompiled());
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    BOOST_CHECK_EXCEPTION(runtime->initializeScripts(), NomadException, [](const auto& error) {
        return NomadString(error.what()).find("native factory") != NomadString::npos;
    });

    auto executableCompiler = runtime->createCompiler();
    const auto executable = compileSources(
        {{{"executable", {"exec.nomad", "return 1"}}}, {}},
        *executableCompiler
    );
    BOOST_TEST(!executable.succeeded());
    BOOST_TEST(std::ranges::any_of(executable.diagnostics, [](const auto& diagnostic) {
        return diagnostic.message.find("native factory") != NomadString::npos;
    }));
}

BOOST_AUTO_TEST_CASE(analysis_uses_registered_native_descriptors_instead_of_source_only_metadata) {
    auto runtime = Runtime::create();
    const ClassType* descriptor = nullptr;
    BOOST_REQUIRE(runtime->registerNativeClassFactory("NativeCounter", [&](Runtime* owner, const TypeId id) {
        auto type = std::make_unique<ClassType>(owner, id, "NativeCounter", ClassMode::Closed);
        descriptor = type.get();

        return type;
    }));
    auto compiler = runtime->createCompiler();
    const auto result = compileSources(
        {{{"interface", {"native.nomad", "foreign class NativeCounter\nend\n"}}}, {}},
        *compiler,
        CompilationTarget::Analysis
    );
    BOOST_REQUIRE(result.succeeded());
    BOOST_REQUIRE(descriptor != nullptr);
    BOOST_TEST(runtime->getTypeByName("NativeCounter") == descriptor);
    BOOST_CHECK_NO_THROW(runtime->validateNativeBindings());
    auto executableCompiler = runtime->createCompiler();
    BOOST_TEST(compileSources(
        {{{"executable", {"exec.nomad", "return 1"}}}, {}},
        *executableCompiler
    ).succeeded());
}

BOOST_AUTO_TEST_CASE(analysis_does_not_replace_a_failing_registered_native_factory) {
    auto runtime = Runtime::create();
    auto calls = 0;
    BOOST_REQUIRE(runtime->registerNativeClassFactory("NativeCounter", [&](Runtime*, TypeId) {
        ++calls;

        return std::unique_ptr<ClassType>{};
    }));
    auto compiler = runtime->createCompiler();
    const auto result = compileSources(
        {{{"interface", {"native.nomad", "foreign class NativeCounter\nend\n"}}}, {}},
        *compiler,
        CompilationTarget::Analysis
    );
    BOOST_TEST(!result.succeeded());
    BOOST_TEST(calls == 1);
    BOOST_TEST(runtime->getTypeByName("NativeCounter") == nullptr);
}

BOOST_AUTO_TEST_CASE(checks_named_in_memory_sources_without_reading_files)
{
    const SourceBatch batch{{
        {"init", {"untitled:init", "return helpers.answer"}},
        {"helpers.answer", {"untitled:answer", "return 42"}}
    }, {}};
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(batch, *compiler);

    BOOST_REQUIRE(result.succeeded());
    BOOST_TEST(runtime.getScriptFunctionId("helpers.answer").isValid());
    BOOST_TEST(runtime.getScriptFunction(runtime.getScriptFunctionId("init"))->getPath() == "untitled:init");
}

BOOST_AUTO_TEST_CASE(checks_editor_text_instead_of_disk_contents)
{
    TestDirectory directory("nomad_compilation_test_overlay");
    const auto file = directory.write("answer.nomad", "return missing");
    auto batch = loadSourcePaths(std::vector{directory.getPath()});
    BOOST_REQUIRE(batch.diagnostics.empty());
    BOOST_REQUIRE(batch.sources.size() == 1U);
    BOOST_TEST(batch.sources.front().source.sourceName == file.generic_string());
    BOOST_REQUIRE(batch.sources.front().source.filePath.has_value());
    BOOST_TEST(*batch.sources.front().source.filePath == file);
    batch.sources.front().source.text = "return 42";

    const auto editorRuntimeOwner = Runtime::create();
    auto& editorRuntime = *editorRuntimeOwner;
    auto editorCompiler = editorRuntime.createCompiler();
    BOOST_TEST(compileSources(batch, *editorCompiler).succeeded());
    const auto diskRuntimeOwner = Runtime::create();
    auto& diskRuntime = *diskRuntimeOwner;
    auto diskCompiler = diskRuntime.createCompiler();
    BOOST_TEST(!compileSources(loadSourcePaths(std::vector{file}), *diskCompiler).succeeded());
}

BOOST_AUTO_TEST_CASE(runtime_retains_function_source_ranges_after_compilation)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    runtime.registerNativeFunction(
        "test.accept",
        [](VirtualMachine*) {},
        {defParameter("callback", runtime.getTypeManager().getCallbackType({runtime.getIntegerType()}, runtime.getIntegerType()), "")},
        runtime.getVoidType(),
        ""
    );
    const SourceBatch batch{{
        {"main", {"editor:main",
            "fun outer title:string\n"
            "offset = 42\n"
            "test.accept fun value\n"
            "return value + offset\n"
            "end\n"
            "end\n"
            "result = 1"}},
        {"other", {"editor:other", "return 42"}}
    }, {}};

    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources(batch, *compiler).succeeded());
    const auto* main = runtime.getScriptFunction(runtime.getScriptFunctionId("main"));
    const auto* outer = runtime.getScriptFunction(runtime.getScriptFunctionId("outer"));
    const auto* callback = runtime.getScriptCallableAtLine("editor:main", 4);
    BOOST_REQUIRE(callback != nullptr);
    BOOST_TEST(callback->getParentId() == outer->getId());
    BOOST_TEST(outer->getSourceStartLine() == 1U);
    BOOST_TEST(outer->getSourceEndLine() == 6U);
    BOOST_TEST(callback->getSourceStartLine() == 3U);
    BOOST_TEST(callback->getSourceEndLine() == 5U);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:main", 1) == outer);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:main", 2) == outer);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:main", 3) == callback);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:main", 5) == callback);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:main", 6) == outer);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:main", 7) == main);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:main", 8) == nullptr);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:missing", 1) == nullptr);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:other", 1) ==
        runtime.getScriptFunction(runtime.getScriptFunctionId("other")));
}

BOOST_AUTO_TEST_CASE(runtime_looks_up_script_members_and_nested_callbacks_by_source_and_bytecode)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto sourceIdentity = NomadString{"editor:members"};
    runtime.registerNativeFunction("accept", [](VirtualMachine*) {},
        {defParameter("callback", runtime.getTypeManager().getCallbackType({runtime.getIntegerType()}, runtime.getIntegerType()), "")},
        runtime.getVoidType(), "");
    const SourceBatch batch{{{"main", {"editor:members",
        "class Counter\n"
        "value = 0\n"
        "init amount:int\n"
        "local = amount + 1\n"
        "this.value = local\n"
        "end\n"
        "fun read delta:int\n"
        "local = this.value + delta\n"
        "accept fun value\n"
        "return value + local\n"
        "end\n"
        "return local\n"
        "end\n"
        "fun read delta:float\n"
        "return delta + 0.5\n"
        "end\n"
        "end\n"
        "counter = new Counter 4\n"
        "return counter.read 1"}}}, {}};
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources(batch, *compiler).succeeded());
    const auto* main = runtime.getScriptFunction(runtime.getScriptFunctionId("main"));
    const auto* constructor = runtime.getScriptCallableAtLine("editor:members", 4);
    const auto* method = runtime.getScriptCallableAtLine("editor:members", 8);
    const auto* callback = runtime.getScriptCallableAtLine("editor:members", 10);
    const auto* overload = runtime.getScriptCallableAtLine("editor:members", 15);
    BOOST_REQUIRE(constructor != nullptr);
    BOOST_REQUIRE(method != nullptr);
    BOOST_REQUIRE(callback != nullptr);
    BOOST_REQUIRE(overload != nullptr);
    BOOST_TEST(runtime.getConstructor(constructor->getId()) != nullptr);
    BOOST_TEST(runtime.getMethod(method->getId()) != nullptr);
    BOOST_TEST(runtime.getMethod(overload->getId()) != nullptr);
    BOOST_TEST(method != overload);
    BOOST_TEST(callback->getParentId() == method->getId());
    BOOST_TEST(constructor->getSourceStartLine() == 3U);
    BOOST_TEST(constructor->getSourceEndLine() == 6U);
    BOOST_TEST(method->getSourceStartLine() == 7U);
    BOOST_TEST(method->getSourceEndLine() == 13U);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:members", 19) == main);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:members", 0) == nullptr);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:members", NOMAD_INVALID_INDEX) == nullptr);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:missing", 8) == nullptr);
    BOOST_TEST(runtime.getScriptCallableAtLine("editor:members", 8) == method);
    const auto* methodStart = runtime.getScriptCallableByStartAddress(method->getFunctionStart());
    BOOST_REQUIRE(methodStart != nullptr);
    BOOST_TEST(runtime.getFunction(methodStart->getId()) == nullptr);
    std::vector<const ScriptCallableBase*> callables{nullptr};
    runtime.getScriptCallables(callables);
    std::erase_if(callables, [&sourceIdentity](const auto* callable) {
        return callable->getSourceIdentity() != sourceIdentity;
    });
    BOOST_TEST(callables.size() == 6U);
    for (const auto* callable : callables) {
        BOOST_REQUIRE(callable != nullptr);
        const auto start = callable->getFunctionStart();
        const auto end = callable->getFunctionEnd();
        BOOST_TEST(runtime.getScriptCallableByStartAddress(start) == callable);
        BOOST_TEST(runtime.getScriptCallableAtInstructionIndex(start) == callable);
        BOOST_TEST(runtime.getScriptCallableAtInstructionIndex(end - 1) == callable);
        BOOST_TEST(runtime.getScriptCallableAtInstructionIndex(end) != callable);
        if (end - start > 1) {
            BOOST_TEST(runtime.getScriptCallableByStartAddress(start + 1) == nullptr);
        }
    }
    BOOST_TEST(runtime.getScriptCallableAtInstructionIndex(NOMAD_INVALID_INDEX) == nullptr);
    BOOST_TEST(runtime.getScriptCallableByStartAddress(NOMAD_INVALID_INDEX) == nullptr);
    runtime.getScriptCallables(callables);
    std::erase_if(callables, [&sourceIdentity](const auto* callable) {
        return callable->getSourceIdentity() != sourceIdentity;
    });
    BOOST_TEST(callables.size() == 6U);
}

BOOST_AUTO_TEST_CASE(runtime_retains_member_source_ranges_without_compiled_bytecode)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const SourceBatch batch{{{"main", {"editor:members",
        "class Counter\nfun broken amount:int\nreturn missing\nend\nend"}}}, {}};
    auto compiler = runtime.createCompiler();
    BOOST_TEST(!compileSources(batch, *compiler).succeeded());
    const auto* method = runtime.getScriptCallableAtLine("editor:members", 3);
    BOOST_REQUIRE(method != nullptr);
    BOOST_TEST(runtime.getMethod(method->getId()) != nullptr);
    BOOST_TEST(method->getSourceStartLine() == 2U);
    BOOST_TEST(method->getSourceEndLine() == 4U);
    BOOST_TEST(method->getFunctionStart() == NOMAD_INVALID_INDEX);
    BOOST_TEST(runtime.getScriptCallableByStartAddress(NOMAD_INVALID_INDEX) == nullptr);
    BOOST_TEST(runtime.getScriptCallableAtInstructionIndex(0) == nullptr);
}

BOOST_AUTO_TEST_CASE(runtime_retains_function_source_ranges_after_type_errors)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const SourceBatch batch{{{"main", {"editor:main",
        "fun broken\nreturn missing\nend"}}}, {}};

    auto compiler = runtime.createCompiler();
    BOOST_TEST(!compileSources(batch, *compiler).succeeded());
    const auto* function = runtime.getScriptCallableAtLine("editor:main", 2);
    BOOST_REQUIRE(function != nullptr);
    BOOST_TEST(function->getQualifiedName() == "broken");
    BOOST_TEST(function->getSourceStartLine() == 1U);
    BOOST_TEST(function->getSourceEndLine() == 3U);
}

BOOST_AUTO_TEST_CASE(backing_path_is_metadata_not_a_compilation_input)
{
    TestDirectory directory("nomad_compilation_test_backing_path");
    const auto missing = directory.getPath() / "not-created.nomad";
    const SourceBatch batch{{{"answer", {"editor:answer", "return 42", missing}}}, {}};

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_TEST(compileSources(batch, *compiler).succeeded());
    BOOST_TEST(!std::filesystem::exists(missing));
}

BOOST_AUTO_TEST_CASE(in_memory_diagnostics_keep_source_names_and_locations)
{
    const SourceBatch batch{{{"broken", {"untitled:broken", "value = 1\nreturn missing"}}}, {}};
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(batch, *compiler);

    BOOST_TEST(!result.succeeded());
    BOOST_REQUIRE(!result.diagnostics.empty());
    BOOST_TEST(result.diagnostics.front().sourceName == "untitled:broken");
    BOOST_TEST(result.diagnostics.front().line == 2U);
    BOOST_TEST(result.diagnostics.front().column != NOMAD_INVALID_INDEX);
}

BOOST_AUTO_TEST_CASE(batch_loading_errors_prevent_compilation)
{
    const SourceBatch batch{
        {{"broken", {"untitled:broken", "return missing"}}},
        {{CompilerDiagnosticSeverity::Error, "Could not load dependency", "untitled:dependency", 3, 4}}
    };
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(batch, *compiler);

    BOOST_TEST(!result.succeeded());
    BOOST_TEST(result.errorCount == 1U);
    BOOST_REQUIRE(result.diagnostics.size() == 1U);
    BOOST_TEST(result.diagnostics.front().message == "Could not load dependency");
    BOOST_TEST(result.diagnostics.front().sourceName == "untitled:dependency");
    BOOST_TEST(result.diagnostics.front().line == 3U);
    BOOST_TEST(result.diagnostics.front().column == 4U);
}

BOOST_AUTO_TEST_CASE(batch_loading_warnings_allow_compilation)
{
    const SourceBatch batch{
        {{"answer", {"untitled:answer", "return 42"}}},
        {{CompilerDiagnosticSeverity::Warning, "Source warning", "untitled:answer", 1, 1}}
    };
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(batch, *compiler);

    BOOST_TEST(result.succeeded());
    BOOST_TEST(result.warningCount == 1U);
    BOOST_REQUIRE(result.diagnostics.size() == 1U);
    BOOST_TEST(result.diagnostics.front().sourceName == "untitled:answer");
}

BOOST_AUTO_TEST_CASE(in_memory_function_name_collisions_are_rejected)
{
    const SourceBatch batch{{
        {"answer", {"untitled:first", "return 1"}},
        {"answer", {"untitled:second", "return 2"}}
    }, {}};
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(batch, *compiler);

    BOOST_TEST(!result.succeeded());
    BOOST_REQUIRE(result.diagnostics.size() == 1U);
    BOOST_TEST(result.diagnostics.front().sourceName == "untitled:second");
    BOOST_TEST(result.diagnostics.front().message.find("already used") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(filesystem_adapter_retains_loading_errors_and_valid_sources)
{
    TestDirectory directory("nomad_compilation_test_load_errors");
    const auto valid = directory.write("answer.nomad", "return 42");
    const auto invalid = directory.write("notes.txt", "not a script");
    const auto missing = directory.getPath() / "missing.nomad";
    const auto batch = loadSourcePaths(std::vector{missing, valid, invalid});

    BOOST_REQUIRE(batch.sources.size() == 1U);
    BOOST_TEST(batch.sources.front().scriptName == "answer");
    BOOST_TEST(batch.sources.front().source.text == "return 42");
    BOOST_REQUIRE(batch.diagnostics.size() == 2U);
    BOOST_TEST(batch.diagnostics[0].sourceName == missing.generic_string());
    BOOST_TEST(batch.diagnostics[1].sourceName == invalid.generic_string());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_TEST(!compileSources(batch, *compiler).succeeded());
}

BOOST_AUTO_TEST_CASE(filesystem_adapter_returns_deterministically_ordered_snapshots)
{
    TestDirectory directory("nomad_compilation_test_load_order");
    directory.write("z.nomad", "return 3");
    directory.write("a.nomad", "return 1");
    directory.write("nested/b.nomad", "return 2");
    const auto batch = loadSourcePaths(std::vector{directory.getPath()});

    BOOST_REQUIRE(batch.diagnostics.empty());
    BOOST_REQUIRE(batch.sources.size() == 3U);
    BOOST_TEST(batch.sources[0].scriptName == "a");
    BOOST_TEST(batch.sources[1].scriptName == "nested.b");
    BOOST_TEST(batch.sources[2].scriptName == "z");
}

BOOST_AUTO_TEST_CASE(checks_a_single_source_file)
{
    TestDirectory directory("nomad_compilation_test_single");
    const auto source = directory.write("answer.nomad", "return 42");

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(loadSourcePaths(std::vector{source}), *compiler);

    BOOST_TEST(result.succeeded());
    BOOST_TEST(result.errorCount == 0U);
    BOOST_TEST(result.diagnostics.empty());
}

BOOST_AUTO_TEST_CASE(checks_source_files_recursively)
{
    TestDirectory directory("nomad_compilation_test_directory");
    directory.write("init.nomad", "return functions.answer");
    directory.write("functions/answer.nomad", "return 42");

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(loadSourcePaths(std::vector{directory.getPath()}), *compiler);

    BOOST_TEST(result.succeeded());
    BOOST_TEST(result.errorCount == 0U);
}

BOOST_AUTO_TEST_CASE(checks_multiple_script_roots_in_one_compilation)
{
    TestDirectory directory("nomad_compilation_test_multiple_roots");
    const auto scripts = directory.write("scripts/init.nomad", "return helpers.answer").parent_path();
    const auto mods = directory.write("mods/helpers/answer.nomad", "return 42").parent_path().parent_path();

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(loadSourcePaths(std::vector{scripts, mods}), *compiler);

    BOOST_TEST(result.succeeded());
    BOOST_TEST(result.errorCount == 0U);
}

BOOST_AUTO_TEST_CASE(reports_compiler_diagnostics_without_executing_source)
{
    TestDirectory directory("nomad_compilation_test_diagnostic");
    const auto source = directory.write("broken.nomad", "return missing");

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(loadSourcePaths(std::vector{source}), *compiler);

    BOOST_TEST(!result.succeeded());
    BOOST_TEST(result.errorCount == 1U);
    BOOST_REQUIRE(!result.diagnostics.empty());
    BOOST_TEST(result.diagnostics.front().sourceName == source.generic_string());
    BOOST_TEST(result.diagnostics.front().message.find("Unknown identifier") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(reports_missing_paths)
{
    TestDirectory directory("nomad_compilation_test_missing");
    const auto missing = directory.getPath() / "missing.nomad";

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(loadSourcePaths(std::vector{missing}), *compiler);

    BOOST_TEST(!result.succeeded());
    BOOST_TEST(result.errorCount == 1U);
    BOOST_REQUIRE(!result.diagnostics.empty());
    BOOST_TEST(result.diagnostics.front().message == "Path does not exist");
}

BOOST_AUTO_TEST_CASE(dumps_generated_instructions_without_executing_source)
{
    TestDirectory directory("nomad_compilation_test_dump");
    const auto source = directory.write("answer.nomad", "return 42");

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources(loadSourcePaths(std::vector{source}), *compiler).succeeded());
    std::ostringstream instructions;
    dumpInstructions(runtime, instructions);
    BOOST_TEST(instructions.str().find("function answer") != NomadString::npos);
    BOOST_TEST(instructions.str().find("return") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(dumps_script_constructors_methods_and_their_call_targets)
{
    TestDirectory directory("nomad_compilation_test_dump_members");
    const auto source = directory.write("members.nomad",
        "class Counter\nvalue = 0\n"
        "init amount:int\nthis.value = amount\nend\n"
        "fun read\nreturn this.value\nend\nend\n"
        "counter = new Counter 4\nreturn counter.read"
    );
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources(loadSourcePaths(std::vector{source}), *compiler).succeeded());
    std::ostringstream instructions;
    dumpInstructions(runtime, instructions);
    BOOST_TEST(instructions.str().find("constructor Counter amount:int") != NomadString::npos);
    BOOST_TEST(instructions.str().find("method Counter.read") != NomadString::npos);
    BOOST_TEST(instructions.str().find("method Counter.$init") != NomadString::npos);
    BOOST_TEST(instructions.str().find("create_script_object") != NomadString::npos);
    BOOST_TEST(instructions.str().find("Counter (" + std::to_string(
        runtime.getTypeByName("Counter")->asClassType()->getConstructors()[0]->getId().id) + ")") != NomadString::npos);
    BOOST_TEST(instructions.str().find("call_script_method") != NomadString::npos);
    BOOST_TEST(instructions.str().find("Counter.read (") != NomadString::npos);
    BOOST_TEST(instructions.str().find("Unknown") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(dumps_only_the_selected_function)
{
    TestDirectory directory("nomad_compilation_test_dump_selected");
    directory.write("first.nomad", "return 1");
    directory.write("second.nomad", "return 2");

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources(loadSourcePaths(std::vector{directory.getPath()}), *compiler).succeeded());
    const auto* function = runtime.getScriptFunction(runtime.getScriptFunctionId("second"));
    BOOST_REQUIRE(function != nullptr);
    std::ostringstream instructions;
    dumpInstructions(runtime, *function, instructions);
    BOOST_TEST(instructions.str().find("function second") != NomadString::npos);
    BOOST_TEST(instructions.str().find("function first") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(generates_documentation_without_executing_source)
{
    TestDirectory directory("nomad_compilation_test_documentation");
    const auto source = directory.write(
        "answer.nomad",
        "enum State\n"
        "    idle\n"
        "    walking\n"
        "end\n"
        "const ANSWER = 42\n"
        "return ANSWER"
    );

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources(loadSourcePaths(std::vector{source}), *compiler).succeeded());
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    BOOST_TEST(documentation.str().find("# Nomad") != NomadString::npos);
    BOOST_TEST(documentation.str().find("## Enums") != NomadString::npos);
    BOOST_TEST(documentation.str().find("## Debugging") == NomadString::npos);
    BOOST_TEST(documentation.str().find("## Object Members") != NomadString::npos);
    BOOST_TEST(documentation.str().find("## Functions") != NomadString::npos);
    BOOST_TEST(documentation.str().find("[Constants](#constants)") == NomadString::npos);
    BOOST_TEST(documentation.str().find("[Debugging](#debugging)") == NomadString::npos);
    BOOST_TEST(documentation.str().find("### `string`") != NomadString::npos);
    BOOST_TEST(documentation.str().find("#### `length` (*read-only property*)") != NomadString::npos);
    BOOST_TEST(documentation.str().find("#### `toUpper` (*method*)") != NomadString::npos);
    BOOST_TEST(documentation.str().find("### State") != NomadString::npos);
    BOOST_TEST(documentation.str().find("* `State.idle`") != NomadString::npos);
    BOOST_TEST(documentation.str().find("* `State.walking`") != NomadString::npos);
    BOOST_TEST(documentation.str().find("State.idle:State") == NomadString::npos);
    BOOST_TEST(documentation.str().find("ANSWER:int = 42") != NomadString::npos);
    BOOST_TEST(documentation.str().find("[Instructions](#instructions)") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(source_callable_documentation_preserves_markdown_and_named_sections) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const SourceBatch sources{{{"documentedEntry", {"documentation.nomad",
        "## Adds **two values**.\n"
        "## The description continues.\n"
        "##\n"
        "## A second _paragraph_.\n"
        "## ---\n"
        "## - first: The first _value_.\n"
        "##   It can continue on another line.\n"
        "##   - second: Nested detail, not another parameter.\n"
        "##\n"
        "##   Or another paragraph.\n"
        "##\n"
        "## - second :The second value.\n"
        "##\n"
        "##\n"
        "## The **sum**.\n"
        "##\n"
        "## Return text can have paragraphs too.\n"
        "fun documentedSum first:int second:int\nreturn first + second\nend\n"
        "## Reads the answer.\n"
        "## ---\n"
        "## The answer is **42**.\n"
        "##\n"
        "## - answer: Return Markdown, not a parameter.\n"
        "fun documentedAnswer\nreturn 42\nend\n"
        "## Returns the supplied value.\n"
        "## ---\n"
        "## The unchanged value.\n"
        "fun returnsOnly value:int\nreturn value\nend\n"
        "## Describes the result with a list.\n"
        "## ---\n"
        "## - The returned value.\n"
        "## - value: Still return Markdown, not parameter help.\n"
        "fun returnList value:int\nreturn value\nend\n"
        "## Copies a value.\n"
        "fun describedOnly value:int\nreturn value\nend\n"
        "## This block is detached.\n"
        "\n"
        "fun undocumented\nreturn 0\nend\n"
        "## This is interrupted by an ordinary comment.\n"
        "# Ordinary comment.\n"
        "fun ordinaryComment\nreturn 0\nend\n"
        "return documentedSum 20 22\n"
    }}}, {}};
    const auto compilation = compileSources(sources, *compiler);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    const auto* sum = runtime.getScriptFunction(runtime.getScriptFunctionId("documentedSum"));
    BOOST_REQUIRE(sum != nullptr);
    BOOST_TEST(sum->getDoc() == "Adds **two values**.\nThe description continues.\n\nA second _paragraph_.");
    BOOST_TEST(sum->getParameters()[0].doc ==
        "The first _value_.\n  It can continue on another line.\n"
        "  - second: Nested detail, not another parameter.\n\n  Or another paragraph.");
    BOOST_TEST(sum->getParameters()[1].doc == "The second value.");
    BOOST_TEST(sum->getReturnDoc() == "The **sum**.\n\nReturn text can have paragraphs too.");
    const auto* answer = runtime.getScriptFunction(runtime.getScriptFunctionId("documentedAnswer"));
    BOOST_TEST(answer->getDoc() == "Reads the answer.");
    BOOST_TEST(answer->getReturnDoc() ==
        "The answer is **42**.\n\n- answer: Return Markdown, not a parameter.");
    const auto* returnsOnly = runtime.getScriptFunction(runtime.getScriptFunctionId("returnsOnly"));
    BOOST_TEST(returnsOnly->getParameters()[0].doc.empty());
    BOOST_TEST(returnsOnly->getReturnDoc() == "The unchanged value.");
    const auto* returnList = runtime.getScriptFunction(runtime.getScriptFunctionId("returnList"));
    BOOST_TEST(returnList->getParameters()[0].doc.empty());
    BOOST_TEST(returnList->getReturnDoc() ==
        "- The returned value.\n- value: Still return Markdown, not parameter help.");
    const auto* described = runtime.getScriptFunction(runtime.getScriptFunctionId("describedOnly"));
    BOOST_TEST(described->getDoc() == "Copies a value.");
    BOOST_TEST(described->getParameters()[0].doc.empty());
    BOOST_TEST(described->getReturnDoc().empty());
    BOOST_TEST(runtime.getScriptFunction(runtime.getScriptFunctionId("undocumented"))->getDoc().empty());
    BOOST_TEST(runtime.getScriptFunction(runtime.getScriptFunctionId("ordinaryComment"))->getDoc().empty());
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    BOOST_TEST(documentation.str().find(sum->getDoc()) != NomadString::npos);
    BOOST_TEST(documentation.str().find(sum->getReturnDoc()) != NomadString::npos);
    BOOST_TEST(documentation.str().find("- `second:int` - The second value.") != NomadString::npos);
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    RuntimeValue result;
    machine.executeFunction(runtime.getScriptFunctionId("documentedEntry"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(source_and_foreign_members_share_callable_documentation) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const SourceBatch sources{{{"memberDocumentation", {"members.nomad",
        "class Counter\n"
        "## Creates a counter.\n## ---\n## - initial: Initial value.\n"
        "init initial:int\nend\n"
        "## Reads a **class** value.\n## ---\n## - amount: Value to read.\n"
        "## The class result.\n"
        "fun read amount:int\nreturn amount\nend\nend\n"
        "struct Snapshot\n"
        "## Creates a snapshot.\n## ---\n## - initial :Initial value.\n"
        "init initial:int\nend\n"
        "## Reads a **struct** value.\n## ---\n## - amount: Value to read.\n"
        "##\n## The struct result.\n"
        "fun read amount:int\nreturn amount\nend\nend\n"
        "foreign class NativeCounter\n"
        "## Creates a native counter.\n## ---\n## - initial: Initial native value.\n"
        "foreign init initial:int\n"
        "## Reads a **native** value.\n## ---\n## - amount: Native value to read.\n"
        "## The native result.\n"
        "foreign fun read amount:int return int\nend\n"
        "hub documentedApi\n"
        "## Keeps a generic value.\n## ---\n## - value: The value to keep.\n"
        "##\n## The unchanged value.\n"
        "foreign fun keep value:T return T\nend\n"
        "value = documentedApi.keep 42\n"
    }}}, {}};
    const auto compilation = compileSources(sources, *compiler, CompilationTarget::Analysis);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    for (const auto* name : {"Counter", "Snapshot", "NativeCounter"}) {
        const auto* type = runtime.getTypeByName(name)->asCompositeType();
        BOOST_REQUIRE(type != nullptr);
        const auto constructors = type->getConstructors();
        BOOST_REQUIRE(constructors.size() == 1U);
        BOOST_TEST(!constructors[0]->getDoc().empty());
        BOOST_TEST(!constructors[0]->getParameters()[0].doc.empty());
        const auto* method = type->getMethod("read");
        BOOST_REQUIRE(method != nullptr);
        BOOST_TEST(!method->getDoc().empty());
        BOOST_TEST(!method->getParameters()[0].doc.empty());
        BOOST_TEST(!method->getReturnDoc().empty());
    }

    const auto declarations = runtime.getNativeFunctionTemplates();
    const auto declaration = std::ranges::find_if(declarations, [](const auto* candidate) {
        return candidate->getQualifiedName() == "documentedApi.keep";
    });
    BOOST_REQUIRE(declaration != declarations.end());
    BOOST_TEST((*declaration)->getDoc() == "Keeps a generic value.");
    BOOST_TEST((*declaration)->getParameters()[0].doc == "The value to keep.");
    BOOST_TEST((*declaration)->getReturnDoc() == "The unchanged value.");
    const auto& specializations = (*declaration)->getSpecializations();
    BOOST_REQUIRE(specializations.size() == 1U);
    const auto* specialization = runtime.getCallable(specializations[0].id);
    BOOST_TEST(specialization->getDoc() == (*declaration)->getDoc());
    BOOST_TEST(specialization->getParameters()[0].doc == (*declaration)->getParameters()[0].doc);
    BOOST_TEST(specialization->getReturnDoc() == (*declaration)->getReturnDoc());
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    BOOST_TEST(documentation.str().find("Creates a counter.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("Creates a snapshot.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("Creates a native counter.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("The class result.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("The struct result.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("The native result.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("The unchanged value.") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(callable_documentation_reports_invalid_sections) {
    for (const auto* source : {
        "## Description.\n## ---\n## Result.\n## ---\n## Extra.\nfun answer\nreturn 42\nend\n",
        "## Description.\n## ---\n## - missing: Not a parameter.\nfun read value:int\nreturn value\nend\n",
        "## Description.\n## ---\n## - value: First.\n## - value: Duplicate.\nfun read value:int\nreturn value\nend\n"
    }) {
        const auto runtimeOwner = Runtime::create();
        auto compiler = runtimeOwner->createCompiler();
        const auto compilation = compileSources(
            SourceBatch{{{"invalidDocumentation", {"invalid-documentation.nomad", source}}}, {}},
            *compiler
        );
        BOOST_TEST(!compilation.succeeded());
        BOOST_REQUIRE(!compilation.diagnostics.empty());
        BOOST_TEST(compilation.diagnostics.front().sourceName == "invalid-documentation.nomad");
        BOOST_TEST(compilation.diagnostics.front().message.find("documentation") != NomadString::npos);
    }
}

BOOST_AUTO_TEST_CASE(source_hub_documentation_preserves_markdown_extensions_and_execution) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const SourceBatch sources{{{"hubDocumentation", {"hub-documentation.nomad",
        "## A **documented** hub.\n##\n## A second _paragraph_.\n"
        "open hub documentedHub\nfun answer\nreturn 42\nend\nend\n"
        "# Ordinary comments are allowed on extensions.\n"
        "open hub documentedHub\nfun extra\nreturn 1\nend\nend\n"
        "## A nested service.\nhub documentedHub.nested\nend\n"
        "## Detached documentation.\n\nhub undocumentedHub\nend\n"
        "return documentedHub.answer\n"
    }}}, {}};
    const auto compilation = compileSources(sources, *compiler);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    BOOST_TEST(runtime.getHub(runtime.getHubId("documentedHub"))->getDocumentation() ==
        "A **documented** hub.\n\nA second _paragraph_.");
    BOOST_TEST(runtime.getHub(runtime.getHubId("documentedHub.nested"))->getDocumentation() ==
        "A nested service.");
    BOOST_TEST(runtime.getHub(runtime.getHubId("undocumentedHub"))->getDocumentation().empty());
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    BOOST_TEST(documentation.str().find("## Hubs\n\n") != NomadString::npos);
    BOOST_TEST(documentation.str().find("### `documentedHub`\n\nA **documented** hub.\n\nA second _paragraph_.") !=
        NomadString::npos);
    BOOST_TEST(documentation.str().find("### `documentedHub.nested`\n\nA nested service.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("Detached documentation.") == NomadString::npos);
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    RuntimeValue result;
    machine.executeFunction(runtime.getScriptFunctionId("hubDocumentation"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(repeated_documented_hubs_and_classes_are_compile_errors_even_with_identical_text) {
    for (const auto* declaration : {"open hub", "open class"}) {
        for (const auto* secondDescription : {"First description.", "Different description."}) {
            for (const auto separateSources : {false, true}) {
                const auto runtimeOwner = Runtime::create();
                auto compiler = runtimeOwner->createCompiler();
                const auto first = "## First description.\n" + NomadString(declaration) + " Shared\nend\n";
                const auto second = "## " + NomadString(secondDescription) + "\n" + declaration + " Shared\nend\n";
                SourceBatch sources;
                sources.sources.push_back({"first", {"first.nomad", first + (separateSources ? "" : second)}});
                if (separateSources) {
                    sources.sources.push_back({"second", {"second.nomad", second}});
                }

                const auto compilation = compileSources(sources, *compiler);
                BOOST_TEST(!compilation.succeeded());
                BOOST_REQUIRE(!compilation.diagnostics.empty());
                if (NomadStringView(declaration) == "open hub") {
                    const auto duplicate = std::ranges::find_if(compilation.diagnostics, [](const auto& diagnostic) {
                        return diagnostic.message.find("documentation may only be declared once") != NomadString::npos;
                    });
                    BOOST_REQUIRE(duplicate != compilation.diagnostics.end());
                    BOOST_TEST(duplicate->sourceName == (separateSources ? "second.nomad" : "first.nomad"));
                    BOOST_TEST(duplicate->line == (separateSources ? 2U : 5U));
                } else {
                    BOOST_TEST(std::ranges::any_of(compilation.diagnostics, [](const auto& diagnostic) {
                        return diagnostic.message.find("Cannot declare class 'Shared'") != NomadString::npos;
                    }));
                }
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(hub_documentation_ownership_survives_additional_compilers_and_empty_blocks_count) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    {
        auto compiler = runtime.createCompiler();
        const auto compilation = compileSources(
            SourceBatch{{{"owner", {"owner.nomad", "##\nopen hub sharedDocumentation\nend\n"}}}, {}},
            *compiler
        );
        BOOST_REQUIRE(compilation.succeeded());
    }

    {
        auto compiler = runtime.createCompiler();
        const auto compilation = compileSources(
            SourceBatch{{{"extension", {"extension.nomad",
                "# This is not a second documentation block.\nopen hub sharedDocumentation\nend\n"
            }}}, {}},
            *compiler
        );
        BOOST_REQUIRE(compilation.succeeded());
    }

    auto compiler = runtime.createCompiler();
    const auto compilation = compileSources(
        SourceBatch{{{"duplicate", {"duplicate.nomad",
            "## A second documentation block.\nopen hub sharedDocumentation\nend\n"
        }}}, {}},
        *compiler,
        CompilationTarget::Analysis
    );
    BOOST_TEST(!compilation.succeeded());
    BOOST_TEST(std::ranges::any_of(compilation.diagnostics, [](const auto& diagnostic) {
        return diagnostic.message.find("documentation may only be declared once") != NomadString::npos;
    }));
    BOOST_TEST(runtime.getHub(runtime.getHubId("sharedDocumentation"))->getDocumentation().empty());
}

BOOST_AUTO_TEST_CASE(source_constant_and_enum_documentation_preserves_markdown_visibility_and_values) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const SourceBatch sources{{{"valueDocumentation", {"value-documentation.nomad",
        "## A global **answer**.\n##\n## Constant paragraph.\nconst DOCUMENTED_ANSWER = 40\n"
        "## Execution _states_.\n##\n## Enum paragraph.\nenum DocumentedState\n"
        "## Ready for **execution**.\n##\n## Value paragraph.\nReady\n"
        "# No documentation on this value.\nBusy\nend\n"
        "hub documentedValues\n"
        "## The additional _amount_.\nconst EXTRA = 2\n"
        "## The selected **state**.\nconst DEFAULT = DocumentedState.Ready\n"
        "## This private constant must not be published.\nprivate const HIDDEN = 99\n"
        "## Hub-local choices.\nenum Choice\n"
        "## First hub choice.\nFirst\nSecond\nend\nend\n"
        "## Detached constant help.\n\nconst UNDOCUMENTED = 1\n"
        "## Detached enum help.\n# Association ends here.\nenum UndocumentedEnum\n"
        "## Detached value help.\n\nPlain\nend\n"
        "assert documentedValues.DEFAULT == DocumentedState.Ready\n"
        "return DOCUMENTED_ANSWER + documentedValues.EXTRA\n"
    }}}, {}};
    const auto compilation = compileSources(sources, *compiler);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    BOOST_TEST(runtime.getConstantDocumentation(runtime.getConstantId("DOCUMENTED_ANSWER")) ==
        "A global **answer**.\n\nConstant paragraph.");
    BOOST_TEST(runtime.getConstantDocumentation(runtime.getConstantId("documentedValues.EXTRA")) ==
        "The additional _amount_.");
    const auto* state = runtime.getTypeByName("DocumentedState")->asEnum();
    BOOST_REQUIRE(state != nullptr);
    BOOST_TEST(state->getDocumentation() == "Execution _states_.\n\nEnum paragraph.");
    BOOST_TEST(state->getValue(0).doc == "Ready for **execution**.\n\nValue paragraph.");
    BOOST_TEST(runtime.getConstantDocumentation(runtime.getConstantId("DocumentedState.Ready")) ==
        state->getValue(0).doc);
    BOOST_TEST(state->getValue(1).doc.empty());
    BOOST_TEST(runtime.getConstantDocumentation(runtime.getConstantId("UNDOCUMENTED")).empty());
    BOOST_TEST(runtime.getTypeByName("UndocumentedEnum")->getDocumentation().empty());
    BOOST_TEST(runtime.getConstantDocumentation(runtime.getConstantId("UndocumentedEnum.Plain")).empty());
    BOOST_TEST(runtime.getTypeByName("documentedValues.Choice")->getDocumentation() == "Hub-local choices.");
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    const auto reference = documentation.str();
    for (const auto* text : {
        "A global **answer**.", "Constant paragraph.", "The additional _amount_.",
        "Execution _states_.", "Enum paragraph.", "Ready for **execution**.", "Value paragraph.",
        "The selected **state**.", "Hub-local choices.", "First hub choice.",
        "documentedValues.DEFAULT:DocumentedState = Ready"
    }) {
        BOOST_TEST(reference.find(text) != NomadString::npos);
    }

    BOOST_TEST(reference.find("Execution _states_.") == reference.rfind("Execution _states_."));
    for (const auto* text : {
        "This private constant must not be published.", "Detached constant help.",
        "Detached enum help.", "Detached value help."
    }) {
        BOOST_TEST(reference.find(text) == NomadString::npos);
    }

    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    RuntimeValue result;
    machine.executeFunction(runtime.getScriptFunctionId("valueDocumentation"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(native_constant_and_enum_descriptions_share_the_public_reference_and_catalog) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto hubId = runtime.registerHub("nativeDocumented", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    BOOST_REQUIRE(runtime.registerConstant(
        "NATIVE_ANSWER",
        RuntimeValue{NomadInteger{42}},
        runtime.getIntegerType(),
        "Native **constant** help."
    ).isValid());
    BOOST_REQUIRE(runtime.registerHubConstant(
        hubId,
        "LIMIT",
        RuntimeValue{NomadInteger{8}},
        runtime.getIntegerType(),
        "Native hub _limit_."
    ).isValid());
    const auto enumId = runtime.registerHubEnum(
        hubId,
        "State",
        {{"Ready", 1, "Native ready **state**."}, {"Busy", 2}},
        "Native enum description."
    );
    BOOST_REQUIRE(enumId.isValid());
    const auto* type = runtime.getType(enumId).value()->asEnum();
    BOOST_REQUIRE(type != nullptr);
    BOOST_TEST(runtime.getConstantDocumentation(runtime.getConstantId("nativeDocumented.State.Ready")) ==
        type->getValue(0).doc);
    BOOST_CHECK_THROW((void)runtime.getConstantDocumentation(ConstantId::INVALID), NomadException);
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    const auto reference = documentation.str();
    for (const auto* text : {
        "Native **constant** help.", "Native hub _limit_.", "Native enum description.", "Native ready **state**."
    }) {
        BOOST_TEST(reference.find(text) != NomadString::npos);
    }

    BOOST_TEST(reference.find("Native enum description.") == reference.rfind("Native enum description."));
}

BOOST_AUTO_TEST_CASE(source_type_and_property_documentation_preserves_markdown_and_execution) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const SourceBatch sources{{{"typeDocumentation", {"type-documentation.nomad",
        "## A **counter**.\n##\n## A second _paragraph_.\n"
        "class DocumentedCounter\n"
        "## The stored **counter**.\n##\n## A field paragraph.\npresent stored = 0\n"
        "## Internal field documentation must stay private.\nprivate internal = 0\n"
        "## This field documentation is detached.\n# An ordinary comment breaks association.\nundocumented = 0\n"
        "## The current **amount**.\n##\n## Changes update the counter.\n"
        "prop amount this.stored\nset this.stored = value\n"
        "## Internal documentation must stay private.\n"
        "private prop hidden 0\nend\n"
        "## A value snapshot.\nstruct DocumentedSnapshot\n"
        "## The stored _snapshot_.\npresent stored = 0\n"
        "## The snapshot _amount_.\nprop amount this.stored\nset this.stored = value\nend\n"
        "hub documentedProperties\n"
        "## The shared answer.\n##\n## A hub property paragraph.\n"
        "prop answer 10\nend\n"
        "## This type documentation is detached.\n\nclass UndocumentedType\nend\n"
        "counter = new DocumentedCounter\ncounter.amount = 10\n"
        "snapshot = new DocumentedSnapshot\nsnapshot.amount = 22\n"
        "return counter.amount + snapshot.amount + documentedProperties.answer\n"
    }}}, {}};
    const auto compilation = compileSources(sources, *compiler);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    const auto* counter = runtime.getTypeByName("DocumentedCounter")->asClassType();
    const auto* snapshot = runtime.getTypeByName("DocumentedSnapshot")->asStructType();
    BOOST_REQUIRE(counter != nullptr);
    BOOST_REQUIRE(snapshot != nullptr);
    BOOST_TEST(counter->getDocumentation() == "A **counter**.\n\nA second _paragraph_.");
    BOOST_TEST(counter->getVariable("stored")->getDoc() == "The stored **counter**.\n\nA field paragraph.");
    BOOST_TEST(counter->getVariable("undocumented")->getDoc().empty());
    BOOST_TEST(counter->getProperty("amount")->getDoc() ==
        "The current **amount**.\n\nChanges update the counter.");
    BOOST_TEST(snapshot->getDocumentation() == "A value snapshot.");
    BOOST_TEST(snapshot->getVariable("stored")->getDoc() == "The stored _snapshot_.");
    BOOST_TEST(snapshot->getProperty("amount")->getDoc() == "The snapshot _amount_.");
    BOOST_TEST(runtime.getHubProperty("documentedProperties.answer")->getDoc() ==
        "The shared answer.\n\nA hub property paragraph.");
    BOOST_TEST(runtime.getTypeByName("UndocumentedType")->getDocumentation().empty());
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    for (const auto* text : {
        "A **counter**.", "A second _paragraph_.", "The current **amount**.",
        "The snapshot _amount_.", "The shared answer.", "A hub property paragraph.",
        "The stored **counter**.", "A field paragraph.", "The stored _snapshot_."
    }) {
        BOOST_TEST(documentation.str().find(text) != NomadString::npos);
    }

    BOOST_TEST(documentation.str().find("Internal documentation must stay private.") == NomadString::npos);
    BOOST_TEST(documentation.str().find("Internal field documentation must stay private.") == NomadString::npos);
    BOOST_TEST(documentation.str().find("This field documentation is detached.") == NomadString::npos);
    BOOST_TEST(documentation.str().find("#### `stored` (*read-only variable*)") != NomadString::npos);
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    RuntimeValue result;
    machine.executeFunction(runtime.getScriptFunctionId("typeDocumentation"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(source_foreign_documentation_replaces_native_defaults_without_replacing_types) {
    for (const auto withFactory : {false, true}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto constructed = 0;
        if (withFactory) {
            for (const auto* name : {"DocumentedNative", "NativeFallback"}) {
                BOOST_REQUIRE(runtime.registerNativeClassFactory(name, [name, &constructed](Runtime* owner, TypeId id) {
                    ++constructed;

                    return std::make_unique<ClassType>(
                        owner,
                        id,
                        name,
                        ClassMode::Closed,
                        std::vector<const Type*>{},
                        "Native default documentation."
                    );
                }));
            }
        }

        auto compiler = runtime.createCompiler();
        const SourceBatch sources{{{"foreignDocumentation", {"foreign-documentation.nomad",
            "## A **native** interface.\n##\n## Source-owned type help.\n"
            "foreign class DocumentedNative\n"
            "## The writable _number_.\nforeign prop number:int set\n"
            "## Reads an indexed integer.\nforeign prop [index:int]:int\nend\n"
            "foreign class NativeFallback\nend\n"
            "hub foreignProperties\n"
            "## The current native value.\nforeign prop current:int set\nend\n"
        }}}, {}};
        const auto compilation = compileSources(sources, *compiler, CompilationTarget::Analysis);
        BOOST_REQUIRE_MESSAGE(
            compilation.succeeded(),
            (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
        );
        const auto* native = runtime.getTypeByName("DocumentedNative")->asClassType();
        BOOST_REQUIRE(native != nullptr);
        BOOST_TEST(constructed == (withFactory ? 2 : 0));
        BOOST_TEST(native->getDocumentation() == "A **native** interface.\n\nSource-owned type help.");
        BOOST_TEST(native->getProperty("number")->getDoc() == "The writable _number_.");
        const auto* indexer = native->getNativeIndexer(1);
        BOOST_REQUIRE(indexer != nullptr);
        BOOST_TEST(indexer->doc == "Reads an indexed integer.");
        BOOST_TEST(runtime.getCallable(indexer->getterMethodId)->getDoc() == indexer->doc);
        BOOST_TEST(runtime.getTypeByName("NativeFallback")->getDocumentation() ==
            (withFactory ? "Native default documentation." : ""));
        BOOST_TEST(runtime.getHubProperty("foreignProperties.current")->getDoc() == "The current native value.");
        std::ostringstream documentation;
        generateDocumentation(&runtime, documentation);
        for (const auto* text : {
            "A **native** interface.", "Source-owned type help.", "The writable _number_.",
            "Reads an indexed integer.", "The current native value."
        }) {
            BOOST_TEST(documentation.str().find(text) != NomadString::npos);
        }
    }
}

BOOST_AUTO_TEST_CASE(documentation_uses_the_configured_compiler_roots_hooks_and_deferred_types)
{
    TestDirectory directory("nomad_compilation_test_configured_documentation");
    const auto declarations = directory.write("module/types.nomad", "class Settings\nend\n");
    const auto source = directory.write("application.nomad", "return 42");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    compiler->registerSourceRoots(std::vector<SourceRoot>{{declarations.parent_path(), "sample", true}});
    const auto id = runtime.registerNativeFunction("configure", [](VirtualMachine*) {},
        {defParameter("settings", compiler->deferType({"Settings"}), "")}, runtime.getVoidType(), "");
    BOOST_REQUIRE(id.isValid());
    auto configured = false;
    compiler->registerPhaseHook([&](CompilerContext* context, const CompilationPhase phase) {
        BOOST_TEST(context->getCompiler() == compiler.get());
        if (phase == CompilationPhase::Configure) {
            configured = true;
        }
    });

    BOOST_REQUIRE(compileSources(loadSourcePaths(std::vector{source}), *compiler).succeeded());
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    BOOST_TEST(configured);
    BOOST_TEST(runtime.getScriptFunctionId("$sample.types").isValid());
    BOOST_TEST(runtime.getNativeFunction(id)->isSignatureResolved());
    BOOST_TEST(documentation.str().find("settings:Settings") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(generates_script_class_fields_constructors_and_method_overloads_without_execution)
{
    TestDirectory directory("nomad_compilation_test_class_reference");
    const auto source = directory.write("classes.nomad",
        "class Counter\nlabel = \"counter\"\n"
        "init value:int\nprobe\nthis.value = value\nend\n"
        "init text:string\nprobe\nthis.value = text.length\nend\n"
        "fun read\nreturn this.value\nend\n"
        "fun read delta:int\nreturn this.value + delta\nend\n"
        "fun read delta:float\nreturn delta + 0.5\nend\n"
        "fun clear\nthis.value = 0\nreturn\nend\n"
        "fun formatted\nreturn $\"value {this.value}\"\nend\nend\n"
        "class Empty\nend\n"
        "hub model\ncounter = new Counter 3\nclass Point\nx = 0\nend\nend\n"
        "probe\nreturn 0"
    );
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto callbackCalls = 0;
    runtime.registerNativeFunction("probe", [&](VirtualMachine*) { ++callbackCalls; },
        {}, runtime.getVoidType(), "");
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(loadSourcePaths(std::vector{source}), *compiler);
    BOOST_REQUIRE_MESSAGE(result.succeeded(),
        (result.diagnostics.empty() ? "" : result.diagnostics.front().message));
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    BOOST_TEST(callbackCalls == 0);
    const auto typesStart = documentation.str().find("## Types\n");
    const auto membersStart = documentation.str().find("## Object Members\n");
    const auto functionsStart = documentation.str().find("## Functions\n");
    BOOST_REQUIRE(typesStart != NomadString::npos);
    BOOST_REQUIRE(membersStart != NomadString::npos);
    BOOST_REQUIRE(functionsStart != NomadString::npos);
    const auto types = documentation.str().substr(typesStart, membersStart - typesStart);
    BOOST_TEST(types.find("### `Counter`") != NomadString::npos);
    BOOST_TEST(types.find("### `Empty`") != NomadString::npos);
    BOOST_TEST(types.find("### `model.Point`") != NomadString::npos);
    BOOST_TEST(types.find("Constructor: `new Counter value:int` -> `Counter`") != NomadString::npos);
    BOOST_TEST(types.find("Constructor: `new Counter text:string` -> `Counter`") != NomadString::npos);
    BOOST_TEST(types.find("Constructor: `new Counter`") == NomadString::npos);
    BOOST_TEST(types.find("Constructor: `new Empty` -> `Empty`") != NomadString::npos);
    BOOST_TEST(types.find("Constructor: `new model.Point` -> `model.Point`") != NomadString::npos);
    const auto members = documentation.str().substr(membersStart, functionsStart - membersStart);
    const auto counterStart = members.find("### `Counter`");
    BOOST_REQUIRE(counterStart != NomadString::npos);
    const auto counterEnd = members.find("\n### `", counterStart + 1);
    BOOST_REQUIRE(counterEnd != NomadString::npos);
    const auto counter = members.substr(counterStart, counterEnd - counterStart);
    BOOST_TEST(counter.find("#### `label` (*read/write variable*)\n\n`label:string`") != NomadString::npos);
    BOOST_TEST(counter.find("#### `value` (*read/write variable*)\n\n`value:int`") != NomadString::npos);
    BOOST_TEST(counter.find("`read -> int`") != NomadString::npos);
    BOOST_TEST(counter.find("`read delta:int -> int`") != NomadString::npos);
    BOOST_TEST(counter.find("`read delta:float -> float`") != NomadString::npos);
    BOOST_TEST(counter.find("`clear -> void`") != NomadString::npos);
    BOOST_TEST(counter.find("`formatted -> string`") != NomadString::npos);
    BOOST_TEST(counter.find("`read -> int`") < counter.find("`read delta:float -> float`"));
    BOOST_TEST(counter.find("`read delta:float -> float`") < counter.find("`read delta:int -> int`"));
    BOOST_TEST(counter.find("- `this:") == NomadString::npos);
    BOOST_TEST(documentation.str().find("$init") == NomadString::npos);
    std::vector<ScriptFunction*> functions;
    runtime.getScriptFunctions(functions);
    auto nestedFunctions = 0;
    for (const auto* function : functions) {
        if (!function->isNested()) continue;
        ++nestedFunctions;
        BOOST_TEST(documentation.str().find("### `" + function->getQualifiedName() + "`") == NomadString::npos);
    }
    BOOST_TEST(nestedFunctions > 0);
    BOOST_TEST(members.find("#### `length` (*read-only property*)") != NomadString::npos);
    BOOST_TEST(members.find("#### `toUpper` (*method*)") != NomadString::npos);
    std::ostringstream genericMembers;
    generateMemberDocumentation(&runtime, genericMembers);
    BOOST_TEST(genericMembers.str() == members);
    std::ostringstream nativeMembers;
    generateNativeMemberDocumentation(&runtime, nativeMembers);
    BOOST_TEST(nativeMembers.str().find("### `Counter`") == NomadString::npos);
    BOOST_TEST(nativeMembers.str().find("### `model.Point`") == NomadString::npos);
    BOOST_TEST(nativeMembers.str().find("#### `length` (*read-only property*)") != NomadString::npos);
    BOOST_TEST(callbackCalls == 0);
}

BOOST_AUTO_TEST_CASE(generated_documentation_omits_private_class_and_struct_constructors) {
    TestDirectory directory("nomad_compilation_private_constructors");
    const auto source = directory.write("constructors.nomad",
        "class Reference\nprivate init secret:int\nend\nend\n"
        "struct Value\nprivate init secret:int\nend\ninit label:string\nend\nend\n"
    );
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(loadSourcePaths(std::vector{source}), *compiler);
    BOOST_REQUIRE_MESSAGE(result.succeeded(),
        (result.diagnostics.empty() ? "" : result.diagnostics.front().message));
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    const auto text = documentation.str();
    BOOST_TEST(text.find("### `Reference`") != NomadString::npos);
    BOOST_TEST(text.find("Constructor: `new Reference") == NomadString::npos);
    BOOST_TEST(text.find("Constructor: `new Value label:string`") != NomadString::npos);
    BOOST_TEST(text.find("secret:int") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(generates_struct_fields_and_logical_signatures_without_execution)
{
    TestDirectory directory("nomad_compilation_test_struct_reference");
    const auto source = directory.write("structs.nomad",
        "hub model\n"
        "struct Empty\ninit\nprobe\nend\nend\n"
        "struct Leaf\ntext = \"reference\"\n"
        "init number:int\nprobe\nthis.number = number\nend\n"
        "init text:string\nprobe\nthis.number = text.length\nthis.text = text\nend\n"
        "fun read delta:int\nreturn this.number + delta\nend\n"
        "fun read suffix:string\nreturn $\"{this.text}{suffix}\"\nend\n"
        "fun copy value:model.Leaf empty:model.Empty\nreturn value\nend\n"
        "fun clear\nreturn\nend\nend\n"
        "struct Container\nempty = new model.Empty\nleaf = new model.Leaf 3\nend\nend\n"
        "fun consume value:model.Container empty:model.Empty\nreturn value\nend\n"
        "probe\nreturn 0");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto hostType = runtime.registerStruct("HostDocumented", "A host-registered struct.");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(hostType, "hostNumber", runtime.getIntegerType()).isValid());
    auto callbackCalls = 0;
    runtime.registerNativeFunction("probe", [&](VirtualMachine*) { ++callbackCalls; },
        {}, runtime.getVoidType(), "");
    auto compiler = runtime.createCompiler();
    const auto result = compileSources(loadSourcePaths(std::vector{source}), *compiler);
    BOOST_REQUIRE_MESSAGE(result.succeeded(),
        (result.diagnostics.empty() ? "" : result.diagnostics.front().message));
    std::ostringstream documentation;
    generateDocumentation(&runtime, documentation);
    const auto text = documentation.str();
    for (const auto* expected : {
        "### `HostDocumented`", "A host-registered struct.",
        "Constructor: `new model.Empty` -> `model.Empty`",
        "Constructor: `new model.Leaf number:int` -> `model.Leaf`",
        "Constructor: `new model.Leaf text:string` -> `model.Leaf`",
        "Constructor: `new model.Container` -> `model.Container`",
        "#### `hostNumber` (*read/write variable*)\n\n`hostNumber:int`",
        "#### `empty` (*read/write variable*)\n\n`empty:model.Empty`",
        "#### `leaf` (*read/write variable*)\n\n`leaf:model.Leaf`",
        "#### `number` (*read/write variable*)\n\n`number:int`",
        "#### `text` (*read/write variable*)\n\n`text:string`",
        "`read delta:int -> int`", "`read suffix:string -> string`",
        "`copy value:model.Leaf empty:model.Empty -> model.Leaf`", "`clear -> void`",
        "- `value:model.Container`", "- `empty:model.Empty`", "`returns model.Container`"
    }) {
        BOOST_TEST_CONTEXT(expected) {
            BOOST_TEST(text.find(expected) != NomadString::npos);
        }
    }
    BOOST_TEST(text.find("`read delta:int -> int`") < text.find("`read suffix:string -> string`"));
    BOOST_TEST(text.find("$init") == NomadString::npos);
    BOOST_TEST(text.find("$return") == NomadString::npos);
    BOOST_TEST(text.find("- `this:") == NomadString::npos);
    std::ostringstream nativeMembers;
    generateNativeMemberDocumentation(&runtime, nativeMembers);
    BOOST_TEST(nativeMembers.str().find("### `model.Leaf`") == NomadString::npos);
    BOOST_TEST(nativeMembers.str().find("### `model.Container`") == NomadString::npos);
    BOOST_TEST(callbackCalls == 0);
}

BOOST_AUTO_TEST_CASE(class_reference_overloads_have_deterministic_order)
{
    TestDirectory directory("nomad_compilation_test_class_reference_order");
    const NomadString integer =
        "init amount:int\nthis.value = amount\nend\n"
        "fun read amount:int\nreturn this.value + amount\nend\n";
    const NomadString other =
        "init text:string\nthis.value = text.length\nend\n"
        "fun read amount:float\nreturn amount + 0.5\nend\n";
    NomadString expected;
    for (const auto reversed : {false, true}) {
        const auto source = directory.write("classes.nomad",
            "class Counter\nvalue = 1\n" + (reversed ? other + integer : integer + other) + "end");
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto compiler = runtime.createCompiler();
        BOOST_REQUIRE(compileSources(loadSourcePaths(std::vector{source}), *compiler).succeeded());
        std::ostringstream documentation;
        generateDocumentation(&runtime, documentation);
        if (reversed) {
            BOOST_TEST(documentation.str() == expected);
        } else {
            expected = documentation.str();
        }
    }
}

BOOST_AUTO_TEST_CASE(headless_game_exposes_the_engine_api_to_the_compiler)
{
    TestDirectory directory("nomad_compilation_test_headless");
    directory.write(
        "start.nomad",
        "game.window.setTitle \"Nomad\"\n"
        "sound = game.loadAudio \"audio.hit\"\n"
        "font = game.loadFont \"font.ttf\" 16\n"
        "image = game.loadImage \"image\"\n"
        "this.text.font = font\n"
        "this.setText font \"Nomad\"\n"
        "this.text.alignment = alignment.topLeft\n"
        "fun configureBody target:Entity\ntarget.setCircleBody body.dynamic 1.0\nend\n"
        "return cardinal.north == cardinal.north\n"
    );

    // A bare runtime knows only the language built-ins, so the engine symbols are unresolved.
    const auto bareRuntimeOwner = Runtime::create();
    auto& bareRuntime = *bareRuntimeOwner;
    auto bareCompiler = bareRuntime.createCompiler();
    const auto withoutEngine = compileSources(loadSourcePaths(std::vector{directory.getPath()}), *bareCompiler);
    BOOST_TEST(!withoutEngine.succeeded());

    GameOptions options;
    options.resourcePath = directory.getPath().generic_string();

    const auto gameRuntimeOwner = Runtime::create();
    auto& gameRuntime = *gameRuntimeOwner;
    auto game = Game::createHeadless(&gameRuntime, std::move(options));
    auto* runtime = game->getRuntime();
    BOOST_TEST(runtime->getTypeByName("body") == nullptr);
    BOOST_TEST(runtime->getNativeFunction("this.body.circle") == nullptr);
    auto bodySources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    std::erase_if(bodySources.sources, [](const ScriptSource& source) {
        return source.scriptName != "$game.audio" && source.scriptName != "$game.body" &&
            source.scriptName != "$game.color" &&
            source.scriptName != "$game.entity" && source.scriptName != "$game.selectPredicate" &&
            source.scriptName != "$game.point" && source.scriptName != "$game.pointF" &&
            source.scriptName != "$game.rectangle" && source.scriptName != "$game.rectangleF" &&
            source.scriptName != "$game.font" &&
            source.scriptName != "$game.game" && source.scriptName != "$game.image" &&
            source.scriptName != "$game.scene" &&
            source.scriptName != "$game.entityCallback";
    });
    auto declarationCompiler = runtime->createCompiler();
    configureSystemCompiler(*declarationCompiler);
    const auto declarations = compileSources(bodySources, *declarationCompiler);
    BOOST_REQUIRE_MESSAGE(
        declarations.succeeded(),
        (declarations.diagnostics.empty() ? "" : formatDiagnostic(declarations.diagnostics.front()))
    );
    game->registerBodyFunctions();
    game->registerFontFunctions();

    // The dummy drivers still produce a real renderer, so the engine is fully constructed.
    BOOST_TEST(game->getCanvas() != nullptr);
    BOOST_TEST(game->getResources() != nullptr);

    const auto* alignmentType = runtime->getTypeByName("alignment")->asEnum();
    const auto* horizontalAlignmentType = runtime->getTypeByName("horizontalAlignment")->asEnum();
    const auto* verticalAlignmentType = runtime->getTypeByName("verticalAlignment")->asEnum();
    const auto* bodyType = runtime->getTypeByName("body")->asEnum();
    const auto* cardinalType = runtime->getTypeByName("cardinal")->asEnum();
    const auto* fontType = runtime->getTypeByName("Font");
    BOOST_REQUIRE(alignmentType != nullptr);
    BOOST_REQUIRE(horizontalAlignmentType != nullptr);
    BOOST_REQUIRE(verticalAlignmentType != nullptr);
    BOOST_REQUIRE(bodyType != nullptr);
    BOOST_REQUIRE(cardinalType != nullptr);
    BOOST_REQUIRE(fontType != nullptr);
    BOOST_TEST(runtime->getTypeByName("font") == nullptr);
    BOOST_TEST(runtime->getTypeByName("audio") == nullptr);
    BOOST_TEST(fontType->getDocumentation() == "A font at a specific point size for displaying text.");
    BOOST_TEST(alignmentType->getValueCount() == 9U);
    BOOST_TEST(horizontalAlignmentType->getValueCount() == 3U);
    BOOST_TEST(verticalAlignmentType->getValueCount() == 3U);
    BOOST_TEST(bodyType->getValueCount() == 3U);
    BOOST_TEST(cardinalType->getValueCount() == 4U);

    NomadInteger enumValue = 0;
    BOOST_REQUIRE(alignmentType->getValueByName("topLeft", enumValue));
    BOOST_TEST(enumValue == static_cast<NomadInteger>(Alignment::TopLeft));
    BOOST_REQUIRE(bodyType->getValueByName("dynamic", enumValue));
    BOOST_TEST(enumValue == static_cast<NomadInteger>(BodyType::Dynamic));
    BOOST_REQUIRE(cardinalType->getValueByName("east", enumValue));
    BOOST_TEST(enumValue == static_cast<NomadInteger>(Cardinal::East));

    const auto* entityType = runtime->getTypeByName("Entity")->asClassType();
    BOOST_REQUIRE(entityType != nullptr);
    const auto* circleBody = entityType->getMethod("setCircleBody");
    const auto* rectangleBody = entityType->getMethod("setRectangleBody");
    const auto* thisSetText = runtime->getNativeFunction("this.setText");
    const auto* otherSetText = runtime->getNativeFunction("other.setText");
    const auto* loadFont = runtime->getNativeFunction("game.loadFont");
    BOOST_TEST(runtime->getNativeFunction("this.body.circle") == nullptr);
    BOOST_TEST(runtime->getNativeFunction("other.body.rectangle") == nullptr);
    BOOST_REQUIRE(circleBody != nullptr);
    BOOST_REQUIRE(rectangleBody != nullptr);
    BOOST_REQUIRE(thisSetText != nullptr);
    BOOST_REQUIRE(otherSetText != nullptr);
    BOOST_REQUIRE(loadFont != nullptr);
    BOOST_REQUIRE(!circleBody->getParameters().empty());
    BOOST_REQUIRE(!rectangleBody->getParameters().empty());
    BOOST_REQUIRE(!thisSetText->getParameters().empty());
    BOOST_REQUIRE(!otherSetText->getParameters().empty());
    BOOST_TEST(circleBody->getParameters()[0].type == bodyType);
    BOOST_TEST(rectangleBody->getParameters()[0].type == bodyType);
    BOOST_TEST(thisSetText->getParameters()[0].type == fontType);
    BOOST_TEST(otherSetText->getParameters()[0].type == fontType);
    BOOST_TEST(loadFont->getReturnType() == fontType);

    const auto thisAlignmentId = runtime->getDynamicVariableId("this.text.alignment");
    const auto otherAlignmentId = runtime->getDynamicVariableId("other.text.alignment");
    const auto thisFontId = runtime->getDynamicVariableId("this.text.font");
    const auto otherFontId = runtime->getDynamicVariableId("other.text.font");
    const auto* debugDrawVisible = runtime->getHubProperty("game.debug.draw");
    BOOST_REQUIRE(thisAlignmentId.isValid());
    BOOST_REQUIRE(otherAlignmentId.isValid());
    BOOST_REQUIRE(thisFontId.isValid());
    BOOST_REQUIRE(otherFontId.isValid());
    BOOST_REQUIRE(debugDrawVisible != nullptr);
    BOOST_TEST(runtime->getHubProperty(DEBUG_DRAW_VISIBLE_VARIABLE) == nullptr);
    BOOST_TEST(runtime->getDynamicVariableId(DEBUG_DRAW_VISIBLE_VARIABLE).isInvalid());
    BOOST_TEST(runtime->getDynamicVariableType(thisAlignmentId) == alignmentType);
    BOOST_TEST(runtime->getDynamicVariableType(otherAlignmentId) == alignmentType);
    BOOST_TEST(runtime->getDynamicVariableType(thisFontId) == fontType);
    BOOST_TEST(runtime->getDynamicVariableType(otherFontId) == fontType);
    BOOST_TEST(debugDrawVisible->getValueType() == runtime->getBooleanType());
    BOOST_TEST(!game->isDebugDrawVisible());
    game->setDebugDrawVisible(true);
    BOOST_TEST(game->isDebugDrawVisible());

    auto compiler = runtime->createCompiler();
    const auto result = compileSources(loadSourcePaths(std::vector{directory.getPath()}), *compiler);

    for (const auto& diagnostic : result.diagnostics) {
        BOOST_TEST_MESSAGE(formatDiagnostic(diagnostic));
    }

    BOOST_TEST(result.succeeded());
    BOOST_TEST(result.errorCount == 0U);

    const auto invalidFont = directory.write("invalid-font.nomad", "this.text.font = 1\n");
    auto invalidFontCompiler = runtime->createCompiler();
    const auto invalidFontResult = compileSources(loadSourcePaths(std::vector{invalidFont}), *invalidFontCompiler);
    BOOST_TEST(!invalidFontResult.succeeded());
    BOOST_TEST(invalidFontResult.errorCount > 0U);
}

BOOST_AUTO_TEST_SUITE_END()
