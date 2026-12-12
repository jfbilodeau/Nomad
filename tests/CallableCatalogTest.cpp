// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/scope_exit.hpp>
#include <boost/test/unit_test.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterContext.hpp>

#include <LanguageTestFixture.hpp>

#include <nomad/Location.hpp>

#include <nomad/compiler/CallNode.hpp>
#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/CompilerDiagnostic.hpp>
#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/Callable.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/InstructionDump.hpp>
#include <nomad/script/NativeCallable.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/StructType.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/Path.hpp>
#include <nomad/system/SystemFunctions.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <span>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace nomad;
using namespace nomad::test;

BOOST_TEST_DONT_PRINT_LOG_VALUE(nomad::CallableType)
BOOST_TEST_DONT_PRINT_LOG_VALUE(nomad::ResolveStatus)

static_assert(std::is_base_of_v<ScriptCallable<Function>, ScriptFunction>);
static_assert(std::is_base_of_v<ScriptCallableBase, ScriptFunction>);
static_assert(std::is_base_of_v<ScriptCallableBase, ScriptMethod>);
static_assert(std::is_base_of_v<ScriptCallableBase, ScriptConstructor>);
static_assert(!std::is_copy_constructible_v<ScriptFunction>);
static_assert(!std::is_copy_constructible_v<ScriptMethod>);
static_assert(!std::is_copy_constructible_v<ScriptConstructor>);
static_assert(std::is_same_v<
    decltype(std::declval<const Type&>().getParameterStackValueCount()),
    NomadIndex
>);
static_assert(std::is_same_v<decltype(std::declval<const Runtime&>().getScriptCallable(CallableId{})), const ScriptCallableBase*>);
static_assert(std::is_same_v<decltype(std::declval<Runtime&>().getScriptCallable(CallableId{})), ScriptCallableBase*>);

template<typename RuntimeType>
concept CanEnumerateMutableScriptFunctions = requires(RuntimeType& runtime, std::vector<ScriptFunction*>& functions) {
    runtime.getScriptFunctions(functions);
};

static_assert(CanEnumerateMutableScriptFunctions<Runtime>);
static_assert(!CanEnumerateMutableScriptFunctions<const Runtime>);
static_assert(std::is_same_v<decltype(std::declval<const Runtime&>().getFunction(CallableId{0})), const Function*>);
static_assert(std::is_same_v<decltype(std::declval<const Runtime&>().getMethod(CallableId{0})), const Method*>);
static_assert(std::is_same_v<decltype(std::declval<const Runtime&>().getConstructor(CallableId{0})), const Constructor*>);
static_assert(std::is_same_v<decltype(std::declval<const Runtime&>().getScriptFunction(CallableId{0})), const ScriptFunction*>);
static_assert(std::is_same_v<decltype(std::declval<Runtime&>().getScriptFunction(CallableId{0})), ScriptFunction*>);

namespace {

class ScriptCallableTestType final : public ClassType {
public:
    ScriptCallableTestType(
        Runtime* runtime,
        const TypeId id,
        NomadString name,
        const ClassMode mode,
        ClassType*& descriptor,
        const NomadIndex size = 1
    ):
        ClassType(runtime, id, std::move(name), mode),
        m_size(size)
    {
        descriptor = this;
    }

    [[nodiscard]] NomadIndex getSize() const override {
        return m_size;
    }

private:
    const NomadIndex m_size;
};

CallableId registerVoidNativeFunction(
    Runtime& runtime,
    const NomadString& name,
    const std::vector<Parameter>& parameters = {}
) {
    return runtime.registerNativeFunction(
        name,
        [](VirtualMachine*) {},
        parameters,
        runtime.getVoidType(),
        NomadDoc("Test native function")
    );
}

CallableId registerNativeFunction(
    Runtime& runtime,
    const NomadString& name,
    const std::vector<Parameter>& parameters,
    const Type* returnType
) {
    return runtime.registerNativeFunction(
        name,
        [](VirtualMachine*) {},
        parameters,
        returnType,
        NomadDoc("Test native function")
    );
}

std::vector<CallableId> registerNamedNativeCallables(Runtime& runtime) {
    std::vector<CallableId> ids;
    ids.push_back(runtime.registerNativeFunction(
        "nativeNames.echo",
        [](VirtualMachine* machine) {
            machine->setIntegerResult(machine->getIntegerParameter(0));
        },
        {defParameter("value", runtime.getIntegerType(), "")},
        runtime.getIntegerType(),
        ""
    ));
    ids.push_back(runtime.registerNativeFunction(
        "nativeNames.echo",
        [](const NomadFloat value) { return value; },
        {{"value", ""}},
        ""
    ));
    const auto hub = runtime.registerHub("nativeNames", HubMode::Closed);
    BOOST_REQUIRE(hub.isValid());
    ids.push_back(runtime.registerHubNativeFunction(
        hub,
        "answer",
        [] { return NomadInteger{42}; },
        {},
        ""
    ));
    const auto type = runtime.registerClass("nativeNames.Counter", ClassMode::Closed);
    BOOST_REQUIRE(type.isValid());
    ids.push_back(runtime.registerNativeClassMethod(type, {
        .name = "advance",
        .parameters = {{runtime.getIntegerType()->getId(), "amount", ""}},
        .returnTypeId = runtime.getIntegerType()->getId(),
        .function = [](VirtualMachine* machine) {
            machine->setIntegerResult(machine->getIntegerParameter(0));
        },
        .documentation = ""
    }));
    ids.push_back(runtime.registerNativeClassConstructor(type, {
        .parameters = {},
        .function = [](VirtualMachine*) {},
        .documentation = ""
    }));

    return ids;
}

template<typename Value>
CallableId registerTemplatedNamedCallable(Runtime& runtime) {
    return runtime.registerNativeFunction(
        "nativeTemplates.echo",
        [](const Value value) { return value; },
        {{"value", ""}},
        ""
    );
}

CallableId registerNamedCallableFromLambda(Runtime& runtime) {
    const auto registerFunction = [&runtime] {
        return runtime.registerNativeFunction(
            "nativeLambda.answer",
            [] { return NomadInteger{42}; },
            {},
            ""
        );
    };

    return registerFunction();
}

} // namespace

BOOST_AUTO_TEST_SUITE(callable_catalog)

BOOST_AUTO_TEST_CASE(native_origins_normalize_msvc_and_gcc_registration_signatures) {
    const std::vector<NomadString> signatures{
        "void __cdecl host::registerBindings(class nomad::Runtime &)",
        "class nomad::CallableId __cdecl `anonymous namespace'::registerBindings<int>(class nomad::Runtime &)",
        "auto __cdecl host::registerBindings::<lambda_1>::operator ()(void) const",
        "void host::registerBindings(nomad::Runtime&)",
        "nomad::CallableId {anonymous}::registerBindings(nomad::Runtime&) [with Value = long int]",
        "host::registerBindings(nomad::Runtime&)::<lambda()>",
        "void (anonymous namespace)::registerBindings<std::vector<int>>(nomad::Runtime&)"
    };
    for (const auto& signature : signatures) {
        BOOST_TEST_CONTEXT(signature) {
            const auto runtimeOwner = Runtime::create();
            auto& runtime = *runtimeOwner;
            const Location origin(signature.c_str(), R"(C:\host\bindings.cpp)", 12, 4);
            const auto id = runtime.registerNativeFunction(
                "nativeOrigins.answer",
                [] { return NomadInteger{42}; },
                {},
                "",
                origin
            );
            BOOST_REQUIRE(id.isValid());
            BOOST_TEST(runtime.getCallable(id)->getFullName() ==
                "cpp:bindings$registerBindings$nativeOrigins.answer");
        }
    }

    BOOST_TEST(Location("", "", 0, 0).getFunctionName() == "<global>");
}

BOOST_AUTO_TEST_CASE(source_stems_use_filesystem_rules_with_utf8_and_either_separator) {
    BOOST_TEST(getSourceFileStem(R"(C:\host\math.nomad)") == "math");
    BOOST_TEST(getSourceFileStem("/host/math.nomad") == "math");
    BOOST_TEST(getSourceFileStem("catalog/math.generated.nomad") == "math.generated");
    BOOST_TEST(getSourceFileStem(".nomad") == ".nomad");
    BOOST_TEST(getSourceFileStem("catalog") == "catalog");
    BOOST_TEST(getSourceFileStem("catalog/\xC3\xA9tude.nomad") == "\xC3\xA9tude");
    BOOST_TEST(getSourceFileStem("") == "<anonymous>");
    BOOST_TEST(getSourceFileStem("catalog/") == "<anonymous>");
}

BOOST_AUTO_TEST_CASE(callable_names_distinguish_lookup_scope_from_source_and_native_origins) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto ids = registerNamedNativeCallables(runtime);
    const std::vector<NomadString> shortNames{"echo", "echo", "answer", "advance", "init"};
    const std::vector<NomadString> qualifiedNames{
        "nativeNames.echo", "nativeNames.echo", "nativeNames.answer",
        "nativeNames.Counter.advance", "nativeNames.Counter.init"
    };
    BOOST_REQUIRE(ids.size() == qualifiedNames.size());
    for (auto index = NomadIndex{0}; index < ids.size(); ++index) {
        const auto* callable = runtime.getCallable(ids[index]);
        BOOST_REQUIRE(callable != nullptr);
        BOOST_TEST(callable->getShortName() == shortNames[index]);
        BOOST_TEST(callable->getQualifiedName() == qualifiedNames[index]);
        BOOST_TEST(callable->getFullName() ==
            "cpp:CallableCatalogTest$registerNamedNativeCallables$" + qualifiedNames[index]);
        BOOST_TEST(callable->getSourceIdentity().ends_with("CallableCatalogTest.cpp"));
    }

    BOOST_TEST(ids[0] != ids[1]);
    BOOST_TEST(runtime.getCallable(ids[0])->getFullName() == runtime.getCallable(ids[1])->getFullName());
    BOOST_TEST(runtime.resolveFunction("nativeNames.echo", {runtime.getIntegerType()}).id == ids[0]);
    BOOST_TEST(runtime.resolveFunction("nativeNames.echo", {runtime.getFloatType()}).id == ids[1]);
    const auto integer = registerTemplatedNamedCallable<NomadInteger>(runtime);
    const auto floating = registerTemplatedNamedCallable<NomadFloat>(runtime);
    BOOST_REQUIRE(integer.isValid() && floating.isValid());
    BOOST_TEST(runtime.getCallable(integer)->getFullName() ==
        "cpp:CallableCatalogTest$registerTemplatedNamedCallable$nativeTemplates.echo");
    BOOST_TEST(runtime.getCallable(floating)->getFullName() == runtime.getCallable(integer)->getFullName());
    const auto fromLambda = registerNamedCallableFromLambda(runtime);
    BOOST_REQUIRE(fromLambda.isValid());
    BOOST_TEST(runtime.getCallable(fromLambda)->getFullName() ==
        "cpp:CallableCatalogTest$registerNamedCallableFromLambda$nativeLambda.answer");
}

BOOST_AUTO_TEST_CASE(source_callable_names_include_foreign_members_and_generated_accessors) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::vector<const ScriptCallableBase*> originalCallables;
    runtime.getScriptCallables(originalCallables);
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    const SourceText source{
        "editor:math",
        "hub math\n"
        "foreign fun clamp value:float minimum:float maximum:float return float\n"
        "foreign fun clamp value:int minimum:int maximum:int return int\n"
        "foreign prop current:int\nset\n"
        "fun twice value:int\nreturn value * 2\nend\n"
        "class Counter\nvalue = 0\ninit value:int\nthis.value = value\nend\n"
        "fun advance amount:int\nthis.value = this.value + amount\nreturn this.value\nend\n"
        "prop doubled this.value * 2\nend\n"
        "class Resource\nforeign init\nforeign fun release\nend\n"
        "delegate Operation value:int return int\n"
        "fun keep operation:math.Operation\nreturn operation\nend\n"
        "fun make offset:int\nreturn math.keep fun value\nreturn value + offset\nend\nend\n"
        "end\n",
        NomadPath{"catalog"} / "math.nomad"
    };
    compiler->registerSources(&context, {{{"catalog.math", source}}, {}});
    BOOST_REQUIRE_MESSAGE(
        compiler->compileFunctions(&context),
        (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : "")
    );
    const auto* integerType = runtime.getIntegerType();
    const auto clamp = runtime.resolveFunction("math.clamp", {integerType, integerType, integerType});
    BOOST_REQUIRE(clamp.isResolved());
    const auto* foreign = runtime.getCallable(clamp.id);
    BOOST_TEST(foreign->getShortName() == "clamp");
    BOOST_TEST(foreign->getQualifiedName() == "math.clamp");
    BOOST_TEST(foreign->getFullName() == "math$math.clamp");
    BOOST_TEST(foreign->getSourceIdentity() == source.getIdentity());
    runtime.bindNativeFunction(clamp.id, [](VirtualMachine* machine) { machine->setIntegerResult(1); });
    runtime.bindNativeFunction(clamp.id, [](VirtualMachine* machine) { machine->setIntegerResult(2); });
    BOOST_TEST(foreign->getFullName() == "math$math.clamp");
    BOOST_TEST(foreign->getSourceIdentity() == source.getIdentity());
    const auto* counter = runtime.getTypeByName("math.Counter")->asClassType();
    const auto method = runtime.resolveMethod(counter, "advance", {integerType});
    const auto constructor = runtime.resolveConstructor(counter, {integerType});
    BOOST_REQUIRE(method.isResolved() && constructor.isResolved());
    BOOST_TEST(runtime.getCallable(method.id)->getShortName() == "advance");
    BOOST_TEST(runtime.getCallable(method.id)->getQualifiedName() == "math.Counter.advance");
    BOOST_TEST(runtime.getCallable(method.id)->getFullName() == "math$math.Counter.advance");
    BOOST_TEST(runtime.getCallable(constructor.id)->getShortName() == "init");
    BOOST_TEST(runtime.getCallable(constructor.id)->getQualifiedName() == "math.Counter.init");
    BOOST_TEST(runtime.getCallable(constructor.id)->getFullName() == "math$math.Counter.init");
    const auto* resource = runtime.getTypeByName("math.Resource");
    const auto foreignConstructor = runtime.resolveConstructor(resource, {});
    BOOST_REQUIRE(foreignConstructor.isResolved());
    BOOST_TEST(runtime.getCallable(foreignConstructor.id)->getFullName() == "math$math.Resource.init");
    const auto release = runtime.resolveMethod(resource, "release", {});
    BOOST_REQUIRE(release.isResolved());
    BOOST_TEST(runtime.getCallable(release.id)->getFullName() == "math$math.Resource.release");
    const auto* property = counter->getProperty("doubled");
    BOOST_REQUIRE(property != nullptr);
    BOOST_TEST(runtime.getCallable(property->getGetterCallableId())->getQualifiedName() == "math.Counter.$doubled$get");
    const auto* current = runtime.getHubProperty("math.current");
    BOOST_REQUIRE(current != nullptr);
    BOOST_TEST(runtime.getCallable(current->getGetterCallableId())->getFullName() == "math$math.$current$get");
    BOOST_TEST(runtime.getCallable(current->getSetterCallableId())->getFullName() == "math$math.$current$set");
    std::vector<const ScriptCallableBase*> callables;
    runtime.getScriptCallables(callables);
    auto hasGeneratedCallback = false;
    for (const auto* callable : callables) {
        if (std::ranges::find(originalCallables, callable) != originalCallables.end()) {
            continue;
        }

        BOOST_TEST(callable->getSourceIdentity() == source.getIdentity());
        BOOST_TEST(callable->getFullName() == "math$" + callable->getQualifiedName());
        hasGeneratedCallback = hasGeneratedCallback || callable->isNested();
    }

    BOOST_TEST(hasGeneratedCallback);
}

BOOST_AUTO_TEST_CASE(same_basename_private_functions_keep_distinct_source_identity_and_visibility) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    const SourceText first{
        "editor:first",
        "private fun localValue\nreturn 11\nend\nreturn localValue\n",
        NomadPath{"first"} / "math.nomad"
    };
    const SourceText second{
        "editor:second",
        "private fun localValue\nreturn 22\nend\nreturn localValue\n",
        NomadPath{"second"} / "math.nomad"
    };
    const SourceText publicSource{
        "editor:public",
        "fun localValue\nreturn 33\nend\nreturn localValue\n",
        NomadPath{"public"} / "math.nomad"
    };
    compiler->registerSources(&context, {{{"first", first}, {"second", second}, {"publicEntry", publicSource}}, {}});
    BOOST_REQUIRE_MESSAGE(
        compiler->compileFunctions(&context),
        (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : "")
    );
    const auto* firstFunction = runtime.getCallable(runtime.getFunctionId(
        runtime.resolveDeclarationName("localValue", first.sourceName)
    ));
    const auto* secondFunction = runtime.getCallable(runtime.getFunctionId(
        runtime.resolveDeclarationName("localValue", second.sourceName)
    ));
    BOOST_REQUIRE(firstFunction != nullptr && secondFunction != nullptr);
    BOOST_TEST(firstFunction->getShortName() == "localValue");
    BOOST_TEST(firstFunction->getQualifiedName() == "localValue");
    BOOST_TEST(firstFunction->getFullName() == "math$localValue");
    BOOST_TEST(secondFunction->getFullName() == firstFunction->getFullName());
    BOOST_TEST(firstFunction->getSourceIdentity() == first.getIdentity());
    BOOST_TEST(secondFunction->getSourceIdentity() == second.getIdentity());
    BOOST_TEST(firstFunction->getId() != secondFunction->getId());
    const auto& firstKey = runtime.getFunctionLookupKey(firstFunction->getId());
    const auto& secondKey = runtime.getFunctionLookupKey(secondFunction->getId());
    BOOST_TEST(firstKey != secondKey);
    BOOST_TEST(!runtime.canAccessDeclaration(firstKey, second.sourceName));
    BOOST_TEST(runtime.canAccessDeclaration(firstKey, first.sourceName));
    BOOST_TEST(runtime.getFunctionId(firstKey) == firstFunction->getId());
    BOOST_TEST(runtime.getFunctionId(secondKey) == secondFunction->getId());
    BOOST_TEST(runtime.getFunctionLookupKey(runtime.getFunctionId("localValue")) == "localValue");
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    BOOST_TEST(interpreter.runFunction(runtime.getScriptFunctionId("first"), {}).getValue().getIntegerValue() == 11);
    BOOST_TEST(interpreter.runFunction(runtime.getScriptFunctionId("second"), {}).getValue().getIntegerValue() == 22);
    BOOST_TEST(interpreter.runFunction(runtime.getScriptFunctionId("publicEntry"), {}).getValue().getIntegerValue() == 33);
}

BOOST_AUTO_TEST_CASE(runtime_registers_member_ids_without_publishing_rejected_members) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto foreignOwnerStorage = Runtime::create();
    auto& foreign = *foreignOwnerStorage;
    auto& manager = runtime.getTypeManager();
    const auto ownerId = manager.registerClass("MemberOwner", ClassMode::Closed);
    const auto otherId = manager.registerClass("OtherOwner", ClassMode::Closed);
    auto* owner = manager.getMutableCompositeType(ownerId);
    auto* other = manager.getMutableCompositeType(otherId);
    BOOST_REQUIRE(owner != nullptr && other != nullptr);
    BOOST_REQUIRE(manager.registerScriptClassVariable(ownerId, "field", runtime.getIntegerType()).isValid());
    const auto initialCount = runtime.getCallableCount();
    BOOST_TEST(runtime.registerMethod(owner, nullptr).isInvalid());
    BOOST_TEST(runtime.registerMethod(other, std::make_unique<ScriptMethod>(
        runtime.getNextCallableId(), "wrongOwner", owner, std::vector<Parameter>{}, nullptr, "", ""
    )).isInvalid());
    BOOST_TEST(foreign.registerMethod(owner, std::make_unique<ScriptMethod>(
        foreign.getNextCallableId(), "foreign", owner, std::vector<Parameter>{}, nullptr, "", ""
    )).isInvalid());
    BOOST_TEST(runtime.registerMethod(owner, std::make_unique<ScriptMethod>(
        runtime.getNextCallableId(), "field", owner, std::vector<Parameter>{}, nullptr, "", ""
    )).isInvalid());
    BOOST_TEST(runtime.getCallableCount() == initialCount);
    BOOST_TEST(owner->getMethods().empty());
    const auto methodId = runtime.registerMethod(owner, std::make_unique<ScriptMethod>(
        runtime.getNextCallableId(), "run", owner, std::vector<Parameter>{}, nullptr, "", ""
    ));
    BOOST_REQUIRE(methodId.isValid());
    BOOST_TEST(toNomadIndex(methodId.id) == initialCount);
    BOOST_TEST(owner->getMethods().front() == runtime.getMethod(methodId));
    BOOST_TEST(runtime.registerConstructor(owner, nullptr).isInvalid());
    BOOST_TEST(runtime.registerConstructor(other, std::make_unique<ScriptConstructor>(
            runtime.getNextCallableId(), owner, std::vector<Parameter>{}, "", ""
    )).isInvalid());
    const auto constructorId = runtime.registerConstructor(owner, std::make_unique<ScriptConstructor>(
            runtime.getNextCallableId(), owner, std::vector<Parameter>{}, "", ""
    ));
    BOOST_REQUIRE(constructorId.isValid());
    BOOST_TEST(toNomadIndex(constructorId.id) == initialCount + 1);
    BOOST_TEST(owner->getConstructors().front() == runtime.getConstructor(constructorId));
    BOOST_TEST(runtime.getCallableCount() == initialCount + 2);
    BOOST_TEST(owner->getMethods().size() == 1U);
    BOOST_TEST(owner->getConstructors().size() == 1U);
}

BOOST_AUTO_TEST_CASE(physical_local_bytecode_and_host_reads_use_offsets_after_wide_storage) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto virtualMachine = runtime.createVirtualMachine();
    auto compiler = runtime.createCompiler();
    ClassType* padding = nullptr;
    BOOST_REQUIRE(runtime.registerClass<ScriptCallableTestType>(
        "Padding", ClassMode::Closed, padding, NomadIndex{3}
    ).isValid());
    const auto id = runtime.registerScriptFunction("offsetExecution", "offsets.nomad", "");
    auto* function = runtime.getScriptFunction(id);
    BOOST_REQUIRE(function != nullptr);
    function->setReturnType(runtime.getIntegerType());
    function->registerVariable("padding", padding);
    const auto number = function->registerVariable("number", runtime.getIntegerType());
    const auto text = function->registerVariable("text", runtime.getStringType());
    BOOST_TEST(number == VariableId{1});
    BOOST_TEST(function->getVariableOffset(number) == 3U);
    BOOST_TEST(function->getVariableOffset(text) == 4U);
    const auto inspect = runtime.registerNativeFunction("inspectOffsetLocals",
        [&](VirtualMachine* machine) {
            BOOST_TEST(machine->getFunctionVariableValue(number).getIntegerValue() == 42);
            BOOST_TEST(NomadString(machine->getFunctionVariableValue(text).getStringValue()) == "");
            machine->setFunctionVariableValue(number, RuntimeValue{NomadInteger{43}});
            const Interpreter contextEvaluator(*machine);
            InterpreterContext context(contextEvaluator, *function);
            BOOST_TEST(context.getVariableStorageById(number)[0].getIntegerValue() == 43);
            context.setVariable("number", runtime.getIntegerType(), RuntimeValue(NomadInteger{44}));
            BOOST_TEST(machine->getFunctionVariableValue(number).getIntegerValue() == 44);
        }, {}, runtime.getVoidType(), "");
    BOOST_REQUIRE(inspect.isValid());
    function->setFunctionStart(runtime.getInstructions().size());
    compiler->addFunctionEntry(function);
    compiler->addLoadIntegerValue(42, ExpressionTarget::Result);
    runtime.getIntegerType()->emitStoreFunctionVariable(*compiler, function->getVariableOffset(number));
    compiler->addOpCode(OpCodes::op_call_native_function);
    compiler->addId(inspect.id);
    compiler->addLoadFunctionVariable(function->getVariableOffset(number), runtime.getIntegerType(),
        ExpressionTarget::Result);
    compiler->addFunctionReturn(function);
    function->setFunctionEnd(runtime.getInstructions().size());
    RuntimeValue result;
    virtualMachine->executeFunction(id, {}, result);
    BOOST_TEST(result.getIntegerValue() == 44);
    std::ostringstream dump;
    dumpInstructions(runtime, *function, dump);
    BOOST_TEST(dump.str().find("number (1)") == NomadString::npos);
    BOOST_TEST(dump.str().find("op_function_variable_get_r") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(local_layout_metadata_is_shared_across_script_callable_categories) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto emptyId = runtime.registerStruct("EmptyLocal");
    const auto pointId = runtime.registerStruct("PointLocal");
    const auto* empty = runtime.getTypeByName("EmptyLocal")->asStructType();
    const auto* point = runtime.getTypeByName("PointLocal")->asStructType();
    for (const auto* name : {"x", "y", "z"}) {
        BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(pointId, name, runtime.getFloatType()).isValid());
    }
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(pointId);
    const auto ownerId = runtime.registerClass("LocalOwner", ClassMode::Closed);
    const auto* owner = runtime.getTypeByName("LocalOwner")->asClassType();
    BOOST_REQUIRE(ownerId.isValid());
    ScriptFunction function(CallableId{}, "locals", "locals.nomad", "");
    ScriptMethod method(CallableId{}, "locals", owner, {}, runtime.getVoidType(), "locals.nomad", "");
    ScriptConstructor constructor(CallableId{}, owner, {}, "locals.nomad", "");
    for (auto* callable : std::vector<ScriptCallableBase*>{&function, &method, &constructor}) {
        BOOST_TEST(callable->getVariableStorageSize() == 0U);
        const auto counter = callable->registerVariable("counter", runtime.getIntegerType());
        const auto marker = callable->registerVariable("marker", empty);
        const auto location = callable->registerVariable("location", point);
        const auto label = callable->registerVariable("label", runtime.getStringType());
        BOOST_TEST(counter == VariableId{0});
        BOOST_TEST(marker == VariableId{1});
        BOOST_TEST(location == VariableId{2});
        BOOST_TEST(label == VariableId{3});
        BOOST_TEST(callable->getVariableCount() == 4U);
        BOOST_TEST(callable->getVariableOffset(counter) == 0U);
        BOOST_TEST(callable->getVariableOffset(marker) == 1U);
        BOOST_TEST(callable->getVariableOffset(location) == 1U);
        BOOST_TEST(callable->getVariableOffset(label) == 4U);
        BOOST_TEST(callable->getVariableStorageSize() == 5U);
        callable->setVariableType(location, empty);
        BOOST_TEST(callable->getVariableOffset(label) == 1U);
        BOOST_TEST(callable->getVariableStorageSize() == 2U);
        BOOST_TEST(callable->getVariableId("label") == label);
        const auto scratch = callable->registerVariable("scratch", point);
        BOOST_TEST(callable->getVariableOffset(scratch) == 2U);
        BOOST_TEST(callable->getVariableStorageSize() == 5U);
        BOOST_CHECK_THROW((void)callable->getVariableOffset(VariableId::INVALID), NomadException);
        BOOST_CHECK_THROW((void)callable->getVariableOffset(VariableId{5}), NomadException);
    }
}

BOOST_AUTO_TEST_CASE(local_layout_metadata_reports_unresolved_sizes_and_overflow) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    ScriptFunction function(CallableId{}, "locals", "locals.nomad", "");
    const auto inferred = function.registerVariable("inferred", nullptr);
    const auto following = function.registerVariable("following", runtime.getIntegerType());
    BOOST_TEST(function.getVariableOffset(inferred) == 0U);
    BOOST_CHECK_THROW((void)function.getVariableOffset(following), NomadException);
    BOOST_CHECK_THROW((void)function.getVariableStorageSize(), NomadException);
    auto compiler = runtime.createCompiler();
    function.setVariableType(inferred, compiler->deferType({"UnresolvedLocal"}));
    BOOST_CHECK_THROW((void)function.getVariableStorageSize(), NomadException);
    function.setVariableType(inferred, runtime.getFloatType());
    BOOST_TEST(function.getVariableStorageSize() == 2U);
    const auto structId = runtime.registerStruct("PendingLocal");
    function.setVariableType(inferred, runtime.getTypeByName("PendingLocal"));
    BOOST_CHECK_THROW((void)function.getVariableOffset(following), NomadException);
    runtime.getTypeManager().finalizeCompositeFieldLayout(structId);
    BOOST_TEST(function.getVariableOffset(following) == 0U);
    ClassType* maximumType = nullptr;
    const auto maximum = std::numeric_limits<NomadIndex>::max();
    BOOST_REQUIRE(runtime.registerClass<ScriptCallableTestType>(
        "MaximumLocal", ClassMode::Closed, maximumType, maximum
    ).isValid());
    function.setVariableType(inferred, maximumType);
    BOOST_TEST(function.getVariableOffset(following) == maximum);
    BOOST_CHECK_THROW((void)function.getVariableStorageSize(), NomadException);
}

BOOST_AUTO_TEST_CASE(parameter_stack_widths_preserve_existing_argument_shapes)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* callbackType = runtime.getTypeManager().getCallbackType(
        {runtime.getIntegerType()}, runtime.getVoidType()
    );
    BOOST_REQUIRE(callbackType != nullptr);
    const auto singleSlotTypes = std::vector<const Type*>{
        runtime.getIntegerType(), runtime.getFloatType(), runtime.getBooleanType(),
        runtime.getStringType(), callbackType, runtime.getFileNameType(),
        runtime.getFunctionNameType(), runtime.getLineNumberType(),
        runtime.getDelegateDispatchType()
    };
    for (const auto* type : singleSlotTypes) {
        BOOST_TEST(type->getSize() == 1U);
        const auto parameter = defParameter("value", type, "");
        if (type == runtime.getDelegateDispatchType()) {
            BOOST_TEST(type->getParameterStackValueCount() == 1U);
            BOOST_CHECK_EXCEPTION(
                static_cast<void>(parameter.getStackValueCount()),
                NomadException,
                [](const auto& error) {

                    return NomadString{error.what()} ==
                        "Parameter 'value' has a call-site-dependent delegate-dispatch layout";
                }
            );
        } else {
            BOOST_TEST(parameter.getStackValueCount() == 1U);
        }
    }
    const auto eventCallback = defParameter("handler", runtime.getDelegateCallbackType(), "");
    BOOST_TEST(eventCallback.type->getSize() == 1U);
    BOOST_TEST(eventCallback.getStackValueCount() == 2U);
    const auto unresolved = defParameter("unresolved", nullptr, "");
    BOOST_CHECK_EXCEPTION(
        static_cast<void>(unresolved.getStackValueCount()),
        NomadException,
        [](const auto& error) {

            return NomadString{error.what()} ==
                "Cannot calculate parameter layout: type of 'unresolved' is unresolved";
        }
    );
}

BOOST_AUTO_TEST_CASE(event_parameter_widths_require_exact_registration_in_the_owning_runtime) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    for (auto* owner : {&runtime, &other}) {
        const auto* callback = owner->getDelegateCallbackType();
        const auto* dispatch = owner->getDelegateDispatchType();
        BOOST_TEST(callback->getParameterStackValueCount() == 2U);
        BOOST_TEST(dispatch->getParameterStackValueCount() == 1U);
        BOOST_TEST(defParameter("handler", callback, "").getStackValueCount() == 2U);
        const auto hole = owner->getTypeManager().reserveTypeId();
        for (const auto id : {callback->getId(), dispatch->getId(), hole, TypeId::INVALID}) {
            const DelegateCallbackType unpublishedCallback(owner, id);
            const DelegateDispatchType unpublishedDispatch(owner, id);
            for (const auto* type : std::vector<const Type*>{&unpublishedCallback, &unpublishedDispatch}) {
                BOOST_TEST(type->getParameterStackValueCount() == 1U);
                BOOST_TEST(defParameter("copy", type, "").getStackValueCount() == 1U);
            }
        }
    }

    TypeManager separateCatalog(runtime);
    const auto callbackId = separateCatalog.registerType(
        std::make_unique<DelegateCallbackType>(&runtime, separateCatalog.reserveTypeId())
    );
    const auto dispatchId = separateCatalog.registerType(
        std::make_unique<DelegateDispatchType>(&runtime, separateCatalog.reserveTypeId())
    );
    BOOST_REQUIRE(callbackId.isValid());
    BOOST_REQUIRE(dispatchId.isValid());
    for (const auto id : {callbackId, dispatchId}) {
        const auto* type = separateCatalog.getType(id).value();
        BOOST_TEST(defParameter("separate", type, "").getStackValueCount() == 1U);
    }
}

BOOST_AUTO_TEST_CASE(parameter_layout_preserves_logical_positions_across_callable_categories)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    ClassType* emptyType = nullptr;
    ClassType* pointType = nullptr;
    BOOST_REQUIRE(runtime.registerClass<ScriptCallableTestType>(
        "EmptyWidth", ClassMode::Closed, emptyType, NomadIndex{0}
    ).isValid());
    BOOST_REQUIRE(runtime.registerClass<ScriptCallableTestType>(
        "PointWidth", ClassMode::Closed, pointType, NomadIndex{3}
    ).isValid());
    const auto parameters = std::vector<Parameter>{
        defParameter("empty", emptyType, ""),
        defParameter("point", pointType, ""),
        defParameter("text", runtime.getStringType(), ""),
        defParameter("handler", runtime.getDelegateCallbackType(), ""),
        defParameter("lastEmpty", emptyType, ""),
        defParameter("number", runtime.getIntegerType(), "")
    };
    const auto nativeId = registerVoidNativeFunction(runtime, "layout", parameters);
    BOOST_REQUIRE(nativeId.isValid());
    ScriptMethod method(CallableId{}, "layout", pointType, parameters, runtime.getVoidType(), "layout.nomad", "");
    ScriptConstructor constructor(CallableId{}, pointType, parameters, "layout.nomad", "");
    const auto callables = std::vector<const Callable*>{
        runtime.getNativeFunction(nativeId), &method, &constructor
    };
    for (const auto* callable : callables) {
        BOOST_TEST_CONTEXT(callable->getQualifiedName()) {
            BOOST_TEST(callable->getParameterCount() == 6U);
            BOOST_TEST(callable->getParameterOffset(0) == 0U);
            BOOST_TEST(callable->getParameterOffset(1) == 0U);
            BOOST_TEST(callable->getParameterOffset(2) == 3U);
            BOOST_TEST(callable->getParameterOffset(3) == 4U);
            BOOST_TEST(callable->getParameterOffset(4) == 6U);
            BOOST_TEST(callable->getParameterOffset(5) == 6U);
            BOOST_TEST(callable->getParameterStorageSize() == 7U);
            if (const auto* script = callable->asScriptCallable()) {
                for (auto index = NomadId{0}; index < 6; ++index) {
                    BOOST_TEST(script->getParameterOffset(index) == callable->getParameterOffset(index));
                }
                BOOST_TEST(script->getParameterStorageSize() == 7U);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(hidden_call_layout_excludes_descriptors_from_explicit_parameters) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto pointId = runtime.registerStruct("HiddenPoint");
    const auto emptyId = runtime.registerStruct("HiddenEmpty");
    const auto* point = runtime.getTypeByName("HiddenPoint");
    const auto* empty = runtime.getTypeByName("HiddenEmpty");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(pointId, "number", runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(pointId, "text", runtime.getStringType()).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(pointId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    const std::vector<Parameter> parameters{
        defParameter("point", point, ""),
        defParameter("handler", runtime.getDelegateCallbackType(), ""),
        defParameter("empty", empty, ""),
        defParameter("number", runtime.getIntegerType(), "")
    };
    ScriptMethod method(CallableId{}, "layout", point, parameters, point, "layout.nomad", "");
    const auto layout = method.getCallStorageLayout();
    BOOST_TEST(layout.argumentSlotCount == 5U);
    BOOST_REQUIRE(layout.receiverOffset.has_value());
    BOOST_REQUIRE(layout.returnOffset.has_value());
    BOOST_TEST(*layout.receiverOffset == 5U);
    BOOST_TEST(*layout.returnOffset == 6U);
    BOOST_TEST(layout.stackSlotCount == 7U);
    BOOST_TEST(method.getParameterCount() == 4U);
    BOOST_TEST(method.getParameterStorageSize() == 5U);
    BOOST_TEST(method.getParameterOffset(1) == 2U);
    BOOST_TEST(method.getParameterOffset(3) == 4U);
    const ScriptCallableBase& script = method;
    BOOST_TEST(*script.getCallStorageLayout().returnOffset == 6U);
    const auto nativeId = runtime.registerNativeFunction("pointResult", [](VirtualMachine*) {},
        parameters, point, "");
    BOOST_REQUIRE(nativeId.isValid());
    const auto nativeLayout = runtime.getCallable(nativeId)->getCallStorageLayout();
    BOOST_TEST(!nativeLayout.receiverOffset.has_value());
    BOOST_TEST(*nativeLayout.returnOffset == 5U);
    BOOST_TEST(nativeLayout.stackSlotCount == 6U);
    ScriptMethod emptyMethod(CallableId{}, "empty", empty, {}, empty, "layout.nomad", "");
    const auto emptyLayout = emptyMethod.getCallStorageLayout();
    BOOST_TEST(!emptyLayout.receiverOffset.has_value());
    BOOST_TEST(!emptyLayout.returnOffset.has_value());
    BOOST_TEST(emptyLayout.stackSlotCount == 0U);
    ScriptMethod scalarMethod(CallableId{}, "scalar", point, {}, runtime.getIntegerType(), "layout.nomad", "");
    BOOST_TEST(scalarMethod.getCallStorageLayout().stackSlotCount == 1U);
    BOOST_TEST(!scalarMethod.getCallStorageLayout().returnOffset.has_value());
    const auto maximum = std::numeric_limits<NomadIndex>::max();
    BOOST_CHECK_THROW((void)method.getCallStorageLayout(maximum - 1), NomadException);
    BOOST_CHECK_THROW((void)runtime.getCallable(nativeId)->getCallStorageLayout(maximum), NomadException);
    BOOST_TEST(emptyMethod.getCallStorageLayout(maximum).stackSlotCount == maximum);
    const auto dispatchId = runtime.registerNativeFunction("dispatchResult", [](VirtualMachine*) {},
        {defParameter("dispatch", runtime.getDelegateDispatchType(), "")}, point, "");
    BOOST_REQUIRE(dispatchId.isValid());
    BOOST_CHECK_THROW((void)runtime.getCallable(dispatchId)->getCallStorageLayout(), NomadException);
    BOOST_TEST(*runtime.getCallable(dispatchId)->getCallStorageLayout(17).returnOffset == 17U);
    const auto eventId = runtime.registerDelegate("layoutPayload", {
        {"point", point->getId(), point->getTypeName()},
        {"empty", empty->getId(), empty->getTypeName()},
        {"number", runtime.getIntegerType()->getId(), "int"}
    });
    BOOST_REQUIRE(eventId.isValid());
    const auto* event = runtime.getDelegateDefinition(eventId);
    BOOST_REQUIRE(event != nullptr);
    ArgumentList arguments;
    arguments.addDelegateDispatchArgument(1, 0, runtime.getDelegateDispatchType(), *event);
    arguments.addExpressionArgument(
        1,
        1,
        point,
        std::make_unique<ConstructorExpression>(nullptr, 1, 1, "HiddenPoint", point, ArgumentList{})
    );
    arguments.addExpressionArgument(
        1,
        2,
        empty,
        std::make_unique<ConstructorExpression>(nullptr, 1, 2, "HiddenEmpty", empty, ArgumentList{})
    );
    arguments.addExpressionArgument(
        1,
        3,
        runtime.getIntegerType(),
        std::make_unique<IntegerLiteral>(nullptr, 1, 3, 7)
    );
    BOOST_TEST(runtime.getDelegateDispatchType()->getParameterStackValueCount() == 1U);
    BOOST_TEST(arguments.getArgumentCount() == 4U);
    const auto expandedLayout = runtime.getCallable(dispatchId)->getCallStorageLayout(arguments.getArgumentCount());
    BOOST_REQUIRE(expandedLayout.returnOffset.has_value());
    BOOST_TEST(*expandedLayout.returnOffset == 4U);
    BOOST_TEST(expandedLayout.stackSlotCount == 5U);
}

BOOST_AUTO_TEST_CASE(call_site_stack_counts_reject_overflow_before_layout_is_built) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    ClassType* maximumType = nullptr;
    BOOST_REQUIRE(runtime.registerClass<ScriptCallableTestType>(
        "MaximumArgumentField", ClassMode::Closed, maximumType, std::numeric_limits<NomadIndex>::max()
    ).isValid());
    const auto payloadId = runtime.registerStruct("MaximumArgumentPayload");
    BOOST_REQUIRE(payloadId.isValid());
    auto& manager = runtime.getTypeManager();
    BOOST_REQUIRE(manager.registerScriptStructVariable(payloadId, "field", maximumType).isValid());
    manager.finalizeCompositeFieldLayout(payloadId);
    const auto* payload = runtime.getType(payloadId).value();
    ArgumentList arguments;
    arguments.addExpressionArgument(
        1,
        0,
        payload,
        std::make_unique<ConstructorExpression>(
            nullptr, 1, 0, "MaximumArgumentPayload", payload, ArgumentList{}
        )
    );
    arguments.addExpressionArgument(
        1,
        1,
        runtime.getIntegerType(),
        std::make_unique<IntegerLiteral>(nullptr, 1, 1, 1)
    );
    BOOST_CHECK_EXCEPTION(
        static_cast<void>(arguments.getArgumentCount()),
        NomadException,
        [](const auto& error) {

            return NomadString{error.what()} == "Argument storage size exceeds the maximum slot count";
        }
    );
}

BOOST_AUTO_TEST_CASE(hidden_call_layout_requires_resolved_sizes_and_return_types) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    ScriptFunction function(CallableId{}, "unresolved", "layout.nomad", "");
    BOOST_CHECK_THROW((void)function.getCallStorageLayout(), NomadException);
    const auto pointId = runtime.registerStruct("UnfinalizedReturn");
    BOOST_REQUIRE(pointId.isValid());
    function.setReturnType(runtime.getTypeByName("UnfinalizedReturn"));
    BOOST_CHECK_THROW((void)function.getCallStorageLayout(), NomadException);
    auto compiler = runtime.createCompiler();
    function.setReturnType(compiler->deferType({"MissingReturn"}));
    BOOST_CHECK_THROW((void)function.getCallStorageLayout(), NomadException);
    ScriptMethod method(CallableId{}, "missingReceiver", compiler->deferType({"MissingReceiver"}), {},
        runtime.getVoidType(), "layout.nomad", "");
    BOOST_CHECK_THROW((void)method.getCallStorageLayout(), NomadException);
    function.setReturnType(runtime.getVoidType());
    function.addParameter("deferred", compiler->deferType({"MissingParameter"}), "");
    BOOST_CHECK_THROW((void)function.getCallStorageLayout(), NomadException);
}

BOOST_AUTO_TEST_CASE(parameter_layout_queries_reflect_inferred_parameters_and_appended_captures)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    ScriptFunction function(CallableId{}, "layout", "layout.nomad", "");
    const Callable& callable = function;
    const ScriptCallableBase& script = function;
    BOOST_TEST(callable.getParameterStorageSize() == 0U);
    BOOST_TEST(script.getParameterStorageSize() == 0U);
    const auto inferred = function.addParameter("inferred", nullptr, "");
    const auto following = function.addParameter("following", runtime.getIntegerType(), "");
    BOOST_TEST(callable.getParameterOffset(inferred) == 0U);
    BOOST_CHECK_THROW((void)callable.getParameterOffset(following), NomadException);
    BOOST_CHECK_THROW((void)script.getParameterStorageSize(), NomadException);

    BOOST_TEST(function.addParameter("inferred", runtime.getFloatType(), "") == inferred);
    BOOST_TEST(callable.getParameterOffset(following) == 1U);
    BOOST_TEST(script.getParameterStorageSize() == 2U);
    const auto capture = function.createCapture(VariableId{0}, "captured", runtime.getStringType());
    BOOST_TEST(capture == 0);
    BOOST_TEST(function.getCaptureCount() == 1U);
    BOOST_TEST(function.getParameterCount() == 3U);
    BOOST_TEST(script.getParameterOffset(function.getParameterId("captured")) == 2U);
    BOOST_TEST(callable.getParameterStorageSize() == 3U);
    BOOST_TEST(function.getParameterId("inferred") == inferred);
    BOOST_TEST(function.getParameterId("following") == following);
}

BOOST_AUTO_TEST_CASE(parameter_layout_reports_deferred_sizes)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    ScriptFunction function(CallableId{}, "layout", "layout.nomad", "");
    const auto deferred = function.addParameter("deferred", compiler->deferType({"Point"}), "");
    const auto following = function.addParameter("following", runtime.getIntegerType(), "");
    BOOST_TEST(function.getParameterOffset(deferred) == 0U);
    BOOST_CHECK_THROW((void)function.getParameterOffset(following), NomadException);
    BOOST_CHECK_THROW((void)function.getParameterStorageSize(), NomadException);
}

BOOST_AUTO_TEST_CASE(event_dispatch_layout_is_indeterminate_without_changing_the_signature)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto id = registerVoidNativeFunction(runtime, "dispatchLayout", {
        defParameter("value", runtime.getIntegerType(), ""),
        defParameter("handler", runtime.getDelegateCallbackType(), ""),
        defParameter("event", runtime.getDelegateDispatchType(), ""),
        defParameter("following", runtime.getIntegerType(), "")
    });
    BOOST_REQUIRE(id.isValid());
    const auto* callable = runtime.getCallable(id);
    BOOST_TEST(callable->getParameterCount() == 4U);
    BOOST_TEST(callable->getParameterOffset(0) == 0U);
    BOOST_TEST(callable->getParameterOffset(1) == 1U);
    BOOST_TEST(callable->getParameterOffset(2) == 3U);
    BOOST_CHECK_THROW((void)callable->getParameterOffset(3), NomadException);
    BOOST_CHECK_THROW((void)callable->getParameterStorageSize(), NomadException);
    BOOST_TEST(callable->getParameterCount() == 4U);
}

BOOST_AUTO_TEST_CASE(parameter_layout_checks_overflow_and_supports_zero_width_signatures)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto maximumSize = std::numeric_limits<NomadIndex>::max();
    ClassType* maximumType = nullptr;
    ClassType* emptyType = nullptr;
    BOOST_REQUIRE(runtime.registerClass<ScriptCallableTestType>(
        "MaximumWidth", ClassMode::Closed, maximumType, maximumSize
    ).isValid());
    BOOST_REQUIRE(runtime.registerClass<ScriptCallableTestType>(
        "EmptyWidth", ClassMode::Closed, emptyType, NomadIndex{0}
    ).isValid());
    ScriptFunction function(CallableId{}, "layout", "layout.nomad", "");
    const auto maximum = function.addParameter("maximum", maximumType, "");
    const auto empty = function.addParameter("empty", emptyType, "");
    BOOST_TEST(function.getParameterOffset(maximum) == 0U);
    BOOST_TEST(function.getParameterOffset(empty) == maximumSize);
    BOOST_TEST(function.getParameterStorageSize() == maximumSize);
    const auto overflow = function.addParameter("overflow", runtime.getIntegerType(), "");
    BOOST_TEST(function.getParameterOffset(overflow) == maximumSize);
    BOOST_CHECK_THROW((void)function.getParameterStorageSize(), NomadException);
    const auto following = function.addParameter("following", runtime.getIntegerType(), "");
    BOOST_CHECK_THROW((void)function.getParameterOffset(following), NomadException);

    ScriptMethod emptyMethod(CallableId{}, "empty", emptyType, {
        defParameter("first", emptyType, ""), defParameter("second", emptyType, "")
    }, runtime.getVoidType(), "layout.nomad", "");
    BOOST_TEST(emptyMethod.getParameterCount() == 2U);
    BOOST_TEST(emptyMethod.getParameterOffset(0) == 0U);
    BOOST_TEST(emptyMethod.getParameterOffset(1) == 0U);
    BOOST_TEST(emptyMethod.getParameterStorageSize() == 0U);
}

BOOST_AUTO_TEST_CASE(parameter_layout_rejects_invalid_logical_positions)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    ScriptFunction function(CallableId{}, "layout", "layout.nomad", "");
    BOOST_CHECK_THROW((void)function.getParameterOffset(0), NomadException);
    const auto first = function.addParameter("first", runtime.getIntegerType(), "");
    BOOST_TEST(function.getParameterOffset(first) == 0U);
    for (const auto id : {NomadId{-1}, NomadId{-2}, NomadId{1}, NOMAD_ID_MAX}) {
        BOOST_CHECK_THROW((void)function.getParameterOffset(id), NomadException);
    }
}

BOOST_AUTO_TEST_CASE(script_registration_binds_receiver_without_exposing_a_free_function)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto typeId = runtime.registerClass("ScriptOwner", ClassMode::Closed);
    BOOST_REQUIRE(typeId.isValid());
    const auto* owner = runtime.getTypeByName("ScriptOwner");
    const auto parameters = std::vector<Parameter>{defParameter("value", runtime.getIntegerType(), "")};
    const auto methodId = runtime.registerScriptClassMethod(typeId, "move", parameters, "owner.nomad", "");
    const auto constructorId = runtime.registerScriptClassConstructor(typeId, parameters, "owner.nomad", "");
    BOOST_REQUIRE(methodId.isValid());
    BOOST_REQUIRE(constructorId.isValid());
    for (const auto id : {methodId, constructorId}) {
        const auto* callable = runtime.getScriptCallable(id);
        BOOST_REQUIRE(callable != nullptr);
        BOOST_TEST(callable->getParameterCount() == 1u);
        BOOST_TEST(callable->getParameterId("this") == NOMAD_INVALID_ID);
        BOOST_TEST(callable->getVariableId("this").isInvalid());
        BOOST_TEST(callable->getClassType() == owner);
        BOOST_TEST(runtime.getFunction(id) == nullptr);
    }
    BOOST_TEST(runtime.getScriptFunctionId("move").isInvalid());
    BOOST_TEST(runtime.registerScriptClassMethod(typeId, "move", parameters, "owner.nomad", "").isInvalid());
    BOOST_TEST(runtime.registerScriptClassConstructor(typeId, parameters, "owner.nomad", "").isInvalid());
    BOOST_TEST(runtime.registerScriptClassMethod(runtime.getIntegerType()->getId(), "move", {}, "", "").isInvalid());
    BOOST_TEST(runtime.registerScriptClassConstructor(TypeId{}, {}, "", "").isInvalid());
    BOOST_TEST(runtime.registerScriptClassMethod(typeId, "bad",
        {defParameter("this", runtime.getIntegerType(), "")}, "", "").isInvalid());
    const auto foreignOwnerStorage = Runtime::create();
    auto& foreign = *foreignOwnerStorage;
    BOOST_TEST(runtime.registerScriptClassConstructor(typeId,
        {defParameter("value", foreign.getIntegerType(), "")}, "", "").isInvalid());
    BOOST_TEST(runtime.registerScriptClassMethod(typeId, "untyped",
        {defParameter("value", nullptr, "")}, "", "").isInvalid());
}

BOOST_AUTO_TEST_CASE(script_callable_lookup_preserves_function_and_native_categories)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto scriptId = runtime.registerScriptFunction("script", "script.nomad", "return 1");
    const auto nativeId = registerVoidNativeFunction(runtime, "native");
    BOOST_REQUIRE(scriptId.isValid());
    BOOST_REQUIRE(nativeId.isValid());
    auto* script = runtime.getScriptFunction(scriptId);
    BOOST_TEST(runtime.getScriptCallable(scriptId) == static_cast<ScriptCallableBase*>(script));
    BOOST_TEST(std::as_const(runtime).getScriptCallable(scriptId) == static_cast<const ScriptCallableBase*>(script));
    BOOST_TEST(runtime.getCallable(scriptId)->asScriptCallable() == static_cast<const ScriptCallableBase*>(script));
    BOOST_TEST(runtime.getScriptCallable(nativeId) == nullptr);
    BOOST_TEST(runtime.getCallable(nativeId)->asScriptCallable() == nullptr);
    for (const auto id : {CallableId{}, CallableId{NOMAD_ID_MAX}}) {
        BOOST_TEST(runtime.getScriptCallable(id) == nullptr);
        BOOST_TEST(std::as_const(runtime).getScriptCallable(id) == nullptr);
    }
}

BOOST_AUTO_TEST_CASE(script_member_descriptors_are_type_owned_with_shared_compilation_state)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::vector<ScriptFunction*> originalFunctions;
    runtime.getScriptFunctions(originalFunctions);
    ClassType* type = nullptr;
    BOOST_REQUIRE(runtime.registerClass<ScriptCallableTestType>(
        "Point", ClassMode::Closed, type
    ).isValid());
    BOOST_REQUIRE(type != nullptr);
    const auto parameters = std::vector<Parameter>{defParameter("value", runtime.getIntegerType(), "")};
    const auto methodId = runtime.registerMethod(type, std::make_unique<ScriptMethod>(
        runtime.getNextCallableId(), "echo", type, parameters, nullptr, "point.nomad", "return value"
    ));
    const auto constructorId = runtime.registerConstructor(type, std::make_unique<ScriptConstructor>(
        runtime.getNextCallableId(), type, parameters, "point.nomad", "this.value = value"
    ));
    BOOST_REQUIRE(methodId.isValid());
    BOOST_REQUIRE(constructorId.isValid());
    const auto* method = runtime.getMethod(methodId);
    const auto* constructor = runtime.getConstructor(constructorId);
    BOOST_REQUIRE(method != nullptr);
    BOOST_REQUIRE(constructor != nullptr);
    BOOST_TEST((method->getSource() == CallableSource::Script));
    BOOST_TEST((constructor->getSource() == CallableSource::Script));
    BOOST_TEST(method->getClassType() == type);
    BOOST_TEST(constructor->getClassType() == type);
    BOOST_TEST(constructor->getReturnType() == runtime.getVoidType());
    BOOST_TEST(constructor->getConstructedType() == type);
    BOOST_TEST(method->asNativeMethod() == nullptr);
    BOOST_TEST(constructor->asNativeConstructor() == nullptr);
    BOOST_REQUIRE(method->asScriptMethod() != nullptr);
    BOOST_REQUIRE(constructor->asScriptConstructor() != nullptr);
    BOOST_TEST(type->getMethods().front() == method);
    BOOST_TEST(type->getConstructors().front() == constructor);
    BOOST_TEST(runtime.getNativeConstructor(constructorId) == nullptr);
    BOOST_TEST(runtime.getNativeMethod(methodId) == nullptr);
    BOOST_TEST(runtime.getConstructors(type).empty());
    for (const auto* native : runtime.getConstructors()) {
        BOOST_REQUIRE(native != nullptr);
        BOOST_TEST(native->getId() != constructorId);
    }
    std::vector<ScriptFunction*> functions;
    runtime.getScriptFunctions(functions);
    BOOST_TEST(functions == originalFunctions, boost::test_tools::per_element());
    std::vector<const ScriptFunction*> readOnlyFunctions{nullptr};
    std::as_const(runtime).getScriptFunctions(readOnlyFunctions);
    BOOST_TEST(std::ranges::equal(readOnlyFunctions, originalFunctions));

    for (const auto id : {methodId, constructorId}) {
        auto* script = runtime.getScriptCallable(id);
        BOOST_REQUIRE(script != nullptr);
        BOOST_TEST(script == runtime.getCallable(id)->asScriptCallable());
        BOOST_TEST(script == std::as_const(runtime).getScriptCallable(id));
        BOOST_TEST(script->getId() == id);
        BOOST_TEST(script->getClassType() == type);
        BOOST_TEST(script->getPath() == "point.nomad");
        BOOST_TEST(!script->getSourceCode().empty());
        BOOST_TEST(script->getParameterCount() == 1u);
        BOOST_TEST(script->getParameterType(0) == runtime.getIntegerType());
        BOOST_TEST(script->getVariableId("value").isInvalid());
        BOOST_TEST(script->getParameterId("this") == NOMAD_INVALID_ID);
        BOOST_TEST(script->getVariableId("this").isInvalid());
        script->setHub("model");
        script->setSourceLineRange(3, 9);
        script->setFunctionStart(100);
        script->setFunctionEnd(120);
        BOOST_TEST(script->getHub() == "model");
        BOOST_TEST(script->getSourceStartLine() == 3u);
        BOOST_TEST(script->getSourceEndLine() == 9u);
        BOOST_TEST(script->getFunctionStart() == 100u);
        BOOST_TEST(script->getFunctionEnd() == 120u);
        BOOST_TEST(runtime.getFunction(id) == nullptr);
        BOOST_TEST(runtime.getScriptFunction(id) == nullptr);
    }

    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    auto* script = runtime.getScriptCallable(methodId);
    Tokenizer tokens(&context, "point.nomad", "return value");
    BOOST_REQUIRE(tokens.nextLine());
    auto statement = parser::parseLine(&context, script, &tokens);
    BOOST_REQUIRE(statement != nullptr);
    BOOST_REQUIRE(statement->resolve(&context, script));
    BOOST_TEST(!context.hasError());
    BOOST_TEST(script->getReturnType() == runtime.getIntegerType());
    BOOST_TEST(method->getReturnType() == runtime.getIntegerType());
    const ParserBlockScope scope(context, script, nullptr, true, true);
    BOOST_TEST(context.isFunctionRoot(script));
    {
        const auto* constructorScript = runtime.getScriptCallable(constructorId);
        const ParserBlockScope constructorScope(context, constructorScript);
        BOOST_TEST(!context.isFunctionRoot(constructorScript));
        BOOST_TEST(context.isFunctionRoot(script));
    }
    BOOST_TEST(context.isFunctionRoot(script));
}

BOOST_AUTO_TEST_CASE(unknown_name_resolves_to_invalid_callable)
{
    const auto runtimeOwner = Runtime::create();
    const auto& runtime = *runtimeOwner;

    const auto callable = runtime.getFunctionId("missing");

    BOOST_TEST(callable.isInvalid());
    BOOST_TEST(!runtime.functionExists("missing"));
    BOOST_TEST(runtime.getFunctionOverloadCount("missing") == NomadIndex{0});
}

BOOST_AUTO_TEST_CASE(native_function_is_registered_in_catalog)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto nativeFunctionId = registerVoidNativeFunction(
        runtime,
        "test.greet",
        {defParameter("name", runtime.getStringType(), NomadDoc("Name"))}
    );

    BOOST_REQUIRE(nativeFunctionId.isValid());

    const auto callable = runtime.getFunctionId("test.greet");

    BOOST_REQUIRE(callable.isValid());
    BOOST_TEST((runtime.getFunction(callable)->asNativeFunction() != nullptr));
    BOOST_TEST(callable == nativeFunctionId);
    BOOST_TEST(runtime.getCallable(callable)->getQualifiedName() == "test.greet");
    BOOST_TEST(runtime.getCallable(callable)->getParameterCount() == NomadIndex{1});
    BOOST_TEST(runtime.getCallable(callable)->getParameters()[0].name == "name");
    BOOST_TEST(runtime.getCallable(callable)->getParameters()[0].type == runtime.getStringType());
    BOOST_TEST(runtime.getCallable(callable)->getReturnType() == runtime.getVoidType());
}

BOOST_AUTO_TEST_CASE(function_is_registered_in_catalog)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto functionId = runtime.registerScriptFunction("entities.player", "entities/player.nomad", "return 1");

    BOOST_REQUIRE(functionId.isValid());

    const auto callable = runtime.getFunctionId("entities.player");

    BOOST_REQUIRE(callable.isValid());
    BOOST_TEST((runtime.getFunction(callable)->asScriptFunction() != nullptr));
    BOOST_TEST(callable == functionId);
    BOOST_TEST(runtime.getCallable(callable)->getQualifiedName() == "entities.player");
    BOOST_TEST(runtime.getCallable(callable)->getParameterCount() == NomadIndex{0});
}

// Signature changes are visible through every view of the same runtime-owned callable.
BOOST_AUTO_TEST_CASE(function_signature_is_read_live)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto functionId = runtime.registerScriptFunction("compute", "compute.nomad", "return 1");
    const auto callable = runtime.getFunctionId("compute");

    BOOST_REQUIRE(callable.isValid());
    BOOST_TEST(runtime.getCallable(callable)->getReturnType() == nullptr);

    auto* function = runtime.getScriptFunction(functionId);
    BOOST_REQUIRE(function != nullptr);

    function->addParameter("value", runtime.getIntegerType(), "Value to compute");
    function->setReturnType(runtime.getFloatType());

    BOOST_TEST(runtime.getCallable(callable)->getParameterCount() == NomadIndex{1});
    BOOST_TEST(runtime.getCallable(callable)->getParameters()[0].name == "value");
    BOOST_TEST(runtime.getCallable(callable)->getParameters()[0].type == runtime.getIntegerType());
    BOOST_TEST(runtime.getCallable(callable)->getParameters()[0].doc == "Value to compute");
    BOOST_TEST(runtime.getCallable(callable)->getReturnType() == runtime.getFloatType());
}

BOOST_AUTO_TEST_CASE(script_function_joins_function_table)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto nativeId = registerVoidNativeFunction(runtime, "test.native");
    const auto scriptId = runtime.registerScriptFunction("scripted", "scripted.nomad", "");

    BOOST_REQUIRE(scriptId.isValid());
    BOOST_TEST(scriptId != nativeId);

    const auto* function = runtime.getScriptFunction(scriptId);
    BOOST_REQUIRE(function != nullptr);
    BOOST_TEST(function->getId() == scriptId);
    BOOST_TEST(function->getQualifiedName() == "scripted");
    BOOST_TEST((function->getSource() == CallableSource::Script));
    BOOST_TEST((function->getType() == CallableType::Function));
    BOOST_TEST(runtime.getCallable(scriptId) == static_cast<const Callable*>(function));
    BOOST_TEST(runtime.getFunction(scriptId) == static_cast<const Function*>(function));
    BOOST_TEST(runtime.getScriptFunction(nativeId) == nullptr);
    BOOST_TEST(runtime.getNativeFunction(scriptId) == nullptr);
    BOOST_TEST(runtime.getFunction(nativeId)->asNativeFunction() == runtime.getNativeFunction(nativeId));
    BOOST_TEST(runtime.getFunction(nativeId)->asScriptFunction() == nullptr);
    BOOST_TEST(runtime.getFunction(scriptId)->asNativeFunction() == nullptr);
    BOOST_TEST(runtime.getFunction(scriptId)->asScriptFunction() == std::as_const(runtime).getScriptFunction(scriptId));
    BOOST_TEST(runtime.getScriptFunction(scriptId)->asScriptFunction() == runtime.getScriptFunction(scriptId));

    runtime.getScriptFunction(scriptId)->addParameter("value", runtime.getIntegerType(), "");

    BOOST_REQUIRE(function->getParameters().size() == NomadIndex{1});
    BOOST_TEST(function->getParameters()[0].name == "value");
    BOOST_TEST(function->getParameters()[0].type == runtime.getIntegerType());
    BOOST_TEST(function->getReturnType() == nullptr);

    runtime.getScriptFunction(scriptId)->setReturnType(runtime.getFloatType());
    BOOST_TEST(function->getReturnType() == runtime.getFloatType());

    const auto resolved = runtime.resolveFunction("scripted", {runtime.getIntegerType()});
    BOOST_TEST((resolved.status == ResolveStatus::Resolved));
    BOOST_TEST(resolved.id == scriptId);
}

BOOST_AUTO_TEST_CASE(catalog_separates_native_functions_from_script_functions)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto nativeId = registerVoidNativeFunction(runtime, "native.only");
    const auto scriptId = runtime.registerScriptFunction("function.only", "function.nomad", "return 1");
    BOOST_REQUIRE(nativeId.isValid());
    BOOST_REQUIRE(scriptId.isValid());

    BOOST_TEST(runtime.functionExists("native.only"));
    BOOST_TEST(runtime.getFunctionId("native.only") == nativeId);
    BOOST_TEST(runtime.getNativeFunctionId("native.only") == nativeId);
    BOOST_TEST(runtime.getScriptFunctionId("native.only").isInvalid());

    BOOST_TEST(runtime.functionExists("function.only"));
    BOOST_TEST(runtime.getFunctionId("function.only") == scriptId);
    BOOST_TEST(runtime.getScriptFunctionId("function.only") == scriptId);
    BOOST_TEST(runtime.getNativeFunctionId("function.only").isInvalid());
}

BOOST_AUTO_TEST_CASE(typed_function_views_reject_invalid_ids_and_wrong_sources)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto nativeId = registerVoidNativeFunction(runtime, "native");
    const auto scriptId = runtime.registerScriptFunction("script", "script.nomad", "return 1");
    const auto& readOnlyRuntime = std::as_const(runtime);

    BOOST_TEST(runtime.getFunction(nativeId) == static_cast<const Function*>(runtime.getNativeFunction(nativeId)));
    BOOST_TEST(runtime.getFunction(scriptId) == static_cast<const Function*>(runtime.getScriptFunction(scriptId)));
    BOOST_TEST(readOnlyRuntime.getScriptFunction(scriptId) == runtime.getScriptFunction(scriptId));
    BOOST_TEST(readOnlyRuntime.getScriptFunction(nativeId) == nullptr);
    BOOST_TEST(runtime.getScriptFunction(nativeId) == nullptr);
    BOOST_TEST(runtime.getNativeFunction(scriptId) == nullptr);

    for (const auto id : {NOMAD_INVALID_ID, NomadId{-2}, toNomadId(runtime.getCallableCount())}) {
        BOOST_TEST(runtime.getFunction(CallableId{id}) == nullptr);
        BOOST_TEST(runtime.getScriptFunction(CallableId{id}) == nullptr);
        BOOST_TEST(readOnlyRuntime.getScriptFunction(CallableId{id}) == nullptr);
        BOOST_TEST(runtime.getNativeFunction(CallableId{id}) == nullptr);
        BOOST_TEST(runtime.getMethod(CallableId{id}) == nullptr);
        BOOST_TEST(runtime.getNativeMethod(CallableId{id}) == nullptr);
        BOOST_TEST(runtime.getConstructor(CallableId{id}) == nullptr);
        BOOST_TEST(runtime.getNativeConstructor(CallableId{id}) == nullptr);
    }
}

BOOST_AUTO_TEST_CASE(script_function_views_and_state_survive_table_growth)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::vector<ScriptFunction*> originalFunctions;
    runtime.getScriptFunctions(originalFunctions);
    const auto scriptId = runtime.registerScriptFunction("script", "source.nomad", "return value");
    auto* script = runtime.getScriptFunction(scriptId);
    BOOST_REQUIRE(script != nullptr);
    const auto* function = runtime.getFunction(scriptId);
    const auto* callable = runtime.getCallable(scriptId);

    script->addParameter("value", runtime.getIntegerType(), "");
    script->setReturnType(runtime.getIntegerType());
    script->registerVariable("local", runtime.getFloatType());
    script->setSourceLineRange(2, 4);
    script->setFunctionStart(10);
    script->setFunctionEnd(20);
    const auto initialTableSize = runtime.getCallableCount();

    for (NomadIndex index = 0; index < 64; ++index) {
        BOOST_REQUIRE(registerVoidNativeFunction(runtime, "native" + std::to_string(index)).isValid());
    }

    BOOST_TEST(runtime.getCallableCount() == initialTableSize + 64);
    BOOST_TEST(runtime.getScriptFunction(scriptId) == script);
    BOOST_TEST(runtime.getFunction(scriptId) == function);
    BOOST_TEST(runtime.getCallable(scriptId) == callable);
    BOOST_TEST(runtime.getFunctionId("script") == scriptId);
    BOOST_TEST(runtime.getScriptFunctionId("script") == scriptId);
    std::vector<CallableId> scriptIds{CallableId::INVALID};
    runtime.getFunctionIds("script", scriptIds);
    BOOST_TEST(scriptIds == std::vector<CallableId>({scriptId}));
    BOOST_TEST(function->asScriptFunction() == script);
    BOOST_TEST(function->asNativeFunction() == nullptr);
    BOOST_TEST(&callable->getParameters() == &script->getParameters());
    BOOST_TEST(function->getReturnType() == runtime.getIntegerType());
    BOOST_TEST(script->getPath() == "source.nomad");
    BOOST_TEST(script->getSourceCode() == "return value");
    BOOST_TEST(script->getVariableCount() == 1U);
    BOOST_TEST(script->getVariableType(script->getVariableId("local")) == runtime.getFloatType());
    BOOST_TEST(script->getVariableId("value").isInvalid());
    BOOST_TEST(script->getParameterType(script->getParameterId("value")) == runtime.getIntegerType());
    BOOST_TEST(runtime.getScriptFunctionCount() == originalFunctions.size() + 1);
    BOOST_TEST(script->getFunctionLength() == 10U);
    BOOST_TEST(runtime.getScriptCallableAtLine("source.nomad", 3) == script);
    BOOST_TEST(runtime.getScriptCallableByStartAddress(10) == script);
    BOOST_TEST(runtime.getScriptCallableAtInstructionIndex(19) == script);
    BOOST_TEST(runtime.getScriptCallableAtInstructionIndex(20) == nullptr);

    std::vector<ScriptFunction*> scripts{nullptr};
    runtime.getScriptFunctions(scripts);
    originalFunctions.push_back(script);
    BOOST_TEST(scripts == originalFunctions, boost::test_tools::per_element());
    std::vector<const ScriptFunction*> readOnlyScripts{nullptr};
    std::as_const(runtime).getScriptFunctions(readOnlyScripts);
    BOOST_REQUIRE(readOnlyScripts.size() == scripts.size());
    BOOST_TEST(std::ranges::equal(readOnlyScripts, scripts));
}

BOOST_AUTO_TEST_CASE(duplicate_native_function_name_is_rejected)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto originalId = registerVoidNativeFunction(runtime, "duplicate");
    BOOST_REQUIRE(originalId.isValid());
    const auto nextId = runtime.getNextCallableId();

    BOOST_TEST(registerVoidNativeFunction(runtime, "duplicate").isInvalid());
    BOOST_TEST(runtime.getNextCallableId() == nextId);
    BOOST_TEST(runtime.getFunctionOverloadCount("duplicate") == NomadIndex{1});
    std::vector<CallableId> ids;
    runtime.getFunctionIds("duplicate", ids);
    BOOST_TEST(ids == std::vector<CallableId>({originalId}));
}

BOOST_AUTO_TEST_CASE(duplicate_function_name_is_rejected)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    BOOST_REQUIRE(runtime.registerScriptFunction("duplicate", "duplicate.nomad", "return 1").isValid());

    BOOST_TEST(runtime.registerScriptFunction("duplicate", "other.nomad", "return 2").isInvalid());
    BOOST_TEST(runtime.getFunctionOverloadCount("duplicate") == NomadIndex{1});
}

// A function may not shadow a native function, and vice versa: one name means one callable.
BOOST_AUTO_TEST_CASE(function_cannot_shadow_native_function)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    BOOST_REQUIRE(runtime.getNativeFunctionId("print").isValid());

    BOOST_TEST(runtime.registerScriptFunction("print", "print.nomad", "return 1").isInvalid());

    const auto callable = runtime.getFunctionId("print");

    BOOST_REQUIRE(callable.isValid());
    BOOST_TEST((runtime.getFunction(callable)->asNativeFunction() != nullptr));
}

BOOST_AUTO_TEST_CASE(native_function_cannot_shadow_function)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    BOOST_REQUIRE(runtime.registerScriptFunction("entities.player", "entities/player.nomad", "return 1").isValid());

    BOOST_TEST(registerVoidNativeFunction(runtime, "entities.player").isInvalid());

    const auto callable = runtime.getFunctionId("entities.player");

    BOOST_REQUIRE(callable.isValid());
    BOOST_TEST((runtime.getFunction(callable)->asScriptFunction() != nullptr));
}

BOOST_AUTO_TEST_CASE(overloads_are_reported_for_a_registered_name)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    std::vector<CallableId> overloads{CallableId::INVALID};
    runtime.getFunctionIds("test.single", overloads);
    BOOST_TEST(overloads.empty());
    BOOST_TEST(!runtime.functionExists("test.single"));
    const auto nativeFunctionId = registerVoidNativeFunction(runtime, "test.single");

    runtime.getFunctionIds("test.single", overloads);

    BOOST_REQUIRE(overloads.size() == 1);
    BOOST_TEST(overloads[0] == nativeFunctionId);
    BOOST_TEST((runtime.getFunction(overloads[0])->asNativeFunction() != nullptr));

    runtime.getFunctionIds("missing", overloads);
    BOOST_TEST(overloads.empty());
    BOOST_TEST(runtime.registerNativeFunction(
        "missing", {}, {}, runtime.getVoidType(), ""
    ).isInvalid());
    BOOST_TEST(!runtime.functionExists("missing"));
    const auto laterId = registerVoidNativeFunction(runtime, "missing");
    BOOST_REQUIRE(laterId.isValid());
    runtime.getFunctionIds("missing", overloads);
    BOOST_TEST(overloads == std::vector<CallableId>({laterId}));
}

///////////////////////////////////////////////////////////////////////////////
/// Overloading
///////////////////////////////////////////////////////////////////////////////
BOOST_AUTO_TEST_CASE(native_functions_can_be_overloaded_on_parameter_type)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto fromFloat = registerNativeFunction(
        runtime,
        "test.convert",
        {defParameter("value", runtime.getFloatType(), NomadDoc("Value"))},
        runtime.getIntegerType()
    );
    const auto fromString = registerNativeFunction(
        runtime,
        "test.convert",
        {defParameter("value", runtime.getStringType(), NomadDoc("Value"))},
        runtime.getIntegerType()
    );

    BOOST_REQUIRE(fromFloat.isValid());
    BOOST_REQUIRE(fromString.isValid());
    BOOST_TEST(runtime.getFunctionOverloadCount("test.convert") == NomadIndex{2});
    BOOST_TEST(runtime.functionExists("test.convert"));
    BOOST_TEST(runtime.getFunctionId("test.convert") == fromFloat);
    std::vector<CallableId> functionIds{CallableId::INVALID};
    runtime.getFunctionIds("test.convert", functionIds);
    BOOST_TEST(functionIds == std::vector<CallableId>({fromFloat, fromString}));

    const auto& catalog = std::as_const(runtime);
    NomadString error;
    BOOST_TEST(validateFunctionOverload(catalog, fromFloat, error));
    BOOST_TEST(validateFunctionOverload(catalog, fromString, error));
    BOOST_CHECK_THROW(validateFunctionOverload(catalog, CallableId::INVALID, error), NomadException);
    BOOST_TEST(canOverloadCallable(
        catalog,
        "test.convert",
        {defParameter("value", runtime.getIntegerType(), "")},
        error
    ));
    const auto& floatParameters = catalog.getFunction(fromFloat)->getParameters();
    BOOST_TEST(!canOverloadCallable(catalog, "test.convert", floatParameters, error));
    BOOST_TEST(canOverloadCallable(catalog, "test.convert", floatParameters, error, fromFloat));

    for (auto index = NomadIndex{0}; index < 128; ++index) {
        BOOST_REQUIRE(registerVoidNativeFunction(runtime, "test.growth" + std::to_string(index)).isValid());
    }

    BOOST_TEST(registerNativeFunction(
        runtime,
        "test.convert",
        {defParameter("value", runtime.getFloatType(), "")},
        runtime.getIntegerType()
    ).isInvalid());
    runtime.getFunctionIds("test.convert", functionIds);
    BOOST_TEST(functionIds == std::vector<CallableId>({fromFloat, fromString}));
    const auto fromInteger = registerNativeFunction(
        runtime,
        "test.convert",
        {defParameter("value", runtime.getIntegerType(), "")},
        runtime.getIntegerType()
    );
    BOOST_REQUIRE(fromInteger.isValid());
    runtime.getFunctionIds("test.convert", functionIds);
    BOOST_TEST(functionIds == std::vector<CallableId>({fromFloat, fromString, fromInteger}));
    BOOST_TEST(runtime.getFunctionId("test.convert") == fromFloat);

    const auto selectedFloat = runtime.resolveFunction("test.convert", {runtime.getFloatType()});
    BOOST_REQUIRE(selectedFloat.isResolved());
    BOOST_TEST(selectedFloat.id == fromFloat);

    const auto selectedString = runtime.resolveFunction("test.convert", {runtime.getStringType()});
    BOOST_REQUIRE(selectedString.isResolved());
    BOOST_TEST(selectedString.id == fromString);
}

// A `string` overload and an overload of another type are both candidates; the exact one has to win.
BOOST_AUTO_TEST_CASE(overload_selection_prefers_an_exact_match)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    registerNativeFunction(
        runtime,
        "test.pick",
        {defParameter("text", runtime.getIntegerType(), NomadDoc("Text"))},
        runtime.getIntegerType()
    );
    const auto takesString = registerNativeFunction(
        runtime,
        "test.pick",
        {defParameter("text", runtime.getStringType(), NomadDoc("Text"))},
        runtime.getIntegerType()
    );

    BOOST_REQUIRE(takesString.isValid());

    const auto selected = runtime.resolveFunction("test.pick", {runtime.getStringType()});

    BOOST_REQUIRE(selected.isResolved());
    BOOST_TEST(selected.id == takesString);
}

BOOST_AUTO_TEST_CASE(overload_resolution_reports_when_nothing_matches)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    registerNativeFunction(
        runtime,
        "test.convert",
        {defParameter("value", runtime.getFloatType(), NomadDoc("Value"))},
        runtime.getIntegerType()
    );

    const auto selected = runtime.resolveFunction("test.convert", {runtime.getBooleanType()});

    BOOST_TEST(!selected.isResolved());
    BOOST_TEST(!describeResolveFailure("test.convert", selected).empty());
}

BOOST_AUTO_TEST_CASE(overloads_can_have_different_parameter_counts)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    BOOST_REQUIRE(
        registerNativeFunction(
            runtime,
            "test.convert",
            {defParameter("value", runtime.getFloatType(), NomadDoc("Value"))},
            runtime.getIntegerType()
        ).isValid()
    );

    BOOST_TEST(
        registerNativeFunction(
            runtime,
            "test.convert",
            {
                defParameter("value", runtime.getFloatType(), NomadDoc("Value")),
                defParameter("fallback", runtime.getIntegerType(), NomadDoc("Fallback"))
            },
            runtime.getIntegerType()
        ).isValid()
    );

    BOOST_TEST(runtime.getFunctionOverloadCount("test.convert") == NomadIndex{2});
}

BOOST_AUTO_TEST_CASE(overloads_cannot_differ_only_in_source_parameters_in_either_registration_order)
{
    for (const auto sourceFirst : {false, true}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const std::vector<Parameter> sourceParameters{
            defParameter("file", runtime.getFileNameType(), ""),
            defParameter("value", runtime.getIntegerType(), "")
        };
        const std::vector<Parameter> valueParameters{
            defParameter("value", runtime.getIntegerType(), "")
        };
        const auto& first = sourceFirst ? sourceParameters : valueParameters;
        const auto& second = sourceFirst ? valueParameters : sourceParameters;
        BOOST_REQUIRE(registerNativeFunction(runtime, "test.source", first, runtime.getIntegerType()).isValid());
        BOOST_TEST(registerNativeFunction(runtime, "test.source", second, runtime.getIntegerType()).isInvalid());
        BOOST_TEST(runtime.getFunctionOverloadCount("test.source") == NomadIndex{1});
    }
}

BOOST_AUTO_TEST_CASE(source_arity_overloads_preserve_full_host_resolution_signatures) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto first = registerNativeFunction(
        runtime,
        "test.source",
        {
            defParameter("file", runtime.getFileNameType(), ""),
            defParameter("line", runtime.getLineNumberType(), "")
        },
        runtime.getIntegerType()
    );
    const auto second = registerNativeFunction(
        runtime,
        "test.source",
        {
            defParameter("file", runtime.getFileNameType(), ""),
            defParameter("value", runtime.getIntegerType(), ""),
            defParameter("line", runtime.getLineNumberType(), "")
        },
        runtime.getIntegerType()
    );
    BOOST_REQUIRE(first.isValid());
    BOOST_REQUIRE(second.isValid());
    BOOST_TEST(runtime.resolveFunction("test.source", {}).status == ResolveStatus::NoMatchingArity);
    BOOST_TEST(runtime.resolveFunction(
        "test.source",
        {runtime.getStringType(), runtime.getIntegerType()}
    ).id == first);
    BOOST_TEST(runtime.resolveFunction(
        "test.source",
        {runtime.getStringType(), runtime.getIntegerType(), runtime.getIntegerType()}
    ).id == second);
}

BOOST_AUTO_TEST_CASE(overloads_can_mix_void_and_value_returns_but_not_differ_by_return_type_alone)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    BOOST_REQUIRE(
        registerNativeFunction(
            runtime,
            "test.convert",
            {defParameter("value", runtime.getFloatType(), NomadDoc("Value"))},
            runtime.getIntegerType()
        ).isValid()
    );

    BOOST_TEST(
        registerVoidNativeFunction(
            runtime,
            "test.convert",
            {defParameter("value", runtime.getStringType(), NomadDoc("Value"))}
        ).isValid()
    );

    BOOST_TEST(registerVoidNativeFunction(
        runtime,
        "test.convert",
        {defParameter("renamed", runtime.getFloatType(), "")}
    ).isInvalid());
    BOOST_TEST(runtime.getFunctionOverloadCount("test.convert") == NomadIndex{2});
}

// A callback is parsed differently from an expression, so it cannot be part of an overload set.
BOOST_AUTO_TEST_CASE(overload_with_a_callback_parameter_is_rejected)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto* predicateType = runtime.getTypeManager().getPredicateType();

    BOOST_REQUIRE(
        registerVoidNativeFunction(
            runtime,
            "test.run",
            {defParameter("condition", predicateType, NomadDoc("Condition"))}
        ).isValid()
    );

    BOOST_TEST(
        registerVoidNativeFunction(
            runtime,
            "test.run",
            {defParameter("condition", runtime.getBooleanType(), NomadDoc("Condition"))}
        ).isInvalid()
    );

    BOOST_TEST(runtime.getFunctionOverloadCount("test.run") == NomadIndex{1});
}

BOOST_AUTO_TEST_SUITE_END()

///////////////////////////////////////////////////////////////////////////////
/// Overload resolution in compiled code
///////////////////////////////////////////////////////////////////////////////
BOOST_AUTO_TEST_SUITE(callable_overload_compilation)

namespace {

// Records which overload of `test.record` the compiled code selected.
NomadString s_selectedOverload;

void registerRecordOverloads(Runtime& runtime) {
    runtime.registerNativeFunction(
        "test.record",
        [](VirtualMachine*) { s_selectedOverload = "int"; },
        {defParameter("value", runtime.getIntegerType(), NomadDoc("Value"))},
        runtime.getVoidType(),
        NomadDoc("Record an integer")
    );

    runtime.registerNativeFunction(
        "test.record",
        [](VirtualMachine*) { s_selectedOverload = "string"; },
        {defParameter("value", runtime.getStringType(), NomadDoc("Value"))},
        runtime.getVoidType(),
        NomadDoc("Record a string")
    );
}

} // namespace

BOOST_AUTO_TEST_CASE(statement_call_selects_the_overload_matching_its_argument)
{
    {
        LanguageTestFixture fixture;
        registerRecordOverloads(fixture.getRuntime());
        fixture.addFunction("main", "test.record 1\nreturn 0");

        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

        s_selectedOverload.clear();
        const auto outcome = fixture.execute("main");

        BOOST_TEST(!outcome.fault.has_value());
        BOOST_TEST(s_selectedOverload == "int");
    }

    {
        LanguageTestFixture fixture;
        registerRecordOverloads(fixture.getRuntime());
        fixture.addFunction("main", "test.record \"text\"\nreturn 0");

        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());

        s_selectedOverload.clear();
        const auto outcome = fixture.execute("main");

        BOOST_TEST(!outcome.fault.has_value());
        BOOST_TEST(s_selectedOverload == "string");
    }
}

BOOST_AUTO_TEST_CASE(call_matching_no_overload_is_a_compile_error)
{
    LanguageTestFixture fixture;
    registerRecordOverloads(fixture.getRuntime());
    fixture.addFunction("main", "test.record 1.5\nreturn 0");

    BOOST_TEST(!fixture.compile());
    BOOST_TEST(fixture.hasError("No overload of 'test.record'"));
}

BOOST_AUTO_TEST_CASE(native_and_script_calls_share_expression_and_statement_dispatch)
{
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    LanguageTestFixture fixture;
    auto& runtime = fixture.getRuntime();
    runtime.registerNativeFunction("test.pick", [](VirtualMachine* machine) {
        machine->setIntegerResult(10);
    }, {defParameter("value", runtime.getIntegerType(), "")}, runtime.getIntegerType(), "");
    runtime.registerNativeFunction("test.pick", [](VirtualMachine* machine) {
        machine->setIntegerResult(20);
    }, {defParameter("value", runtime.getStringType(), "")}, runtime.getIntegerType(), "");
    fixture.addFunction("answer", "return test.pick \"text\"");
    fixture.addFunction("main", "test.pick 1\nanswer\nreturn (test.pick 1) + answer");

    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.integerValue == 30);
}

BOOST_AUTO_TEST_CASE(different_arity_calls_use_the_longest_signature_regardless_of_registration_order)
{
    for (const auto longestFirst : {false, true}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        for (const auto count : (longestFirst ? std::vector<int>{2, 1, 0} : std::vector<int>{0, 1, 2})) {
            std::vector<Parameter> parameters;
            for (auto index = 0; index < count; ++index) {
                parameters.push_back(defParameter("value" + std::to_string(index), runtime.getIntegerType(), ""));
            }
            BOOST_REQUIRE(runtime.registerNativeFunction(
                "test.arity",
                [count](VirtualMachine* machine) { machine->setIntegerResult(count); },
                parameters, runtime.getIntegerType(), ""
            ).isValid());
        }
        fixture.addFunction("main",
            "test.arity\n"
            "test.arity 1\n"
            "test.arity 1 2\n"
            "return (test.arity) + (test.arity 1) + (test.arity 1 2)");
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const auto result = fixture.execute("main");
        BOOST_TEST(!result.fault.has_value());
        BOOST_TEST(result.integerValue == 3);
    }
}

BOOST_AUTO_TEST_CASE(source_functions_and_hubs_share_type_and_arity_resolution_across_files) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    LanguageTestFixture fixture;
    fixture.addFunction("first",
        "open hub choices\n"
        "fun pick value:float\nreturn 1\nend\n"
        "fun pick value:int fallback:int\nreturn value + fallback\nend\n"
        "end\n"
        "fun select value:float\nreturn 1\nend\n"
        "fun select value:int fallback:int\nreturn value + fallback\nend\n"
    );
    fixture.addFunction("second",
        "open hub choices\n"
        "fun pick value:int\nreturn 10\nend\n"
        "fun pick\nreturn 100\nend\n"
        "end\n"
        "fun select value:int\nreturn 10\nend\n"
        "fun select\nreturn 100\nend\n"
    );
    fixture.addFunction("main",
        "select 3\nchoices.pick 3\n"
        "return (select) + (select 3) + (select 1.5) + (select 3 7) + "
        "(choices.pick) + (choices.pick 3) + (choices.pick 1.5) + (choices.pick 3 7)\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 242);
    auto& runtime = fixture.getRuntime();
    BOOST_TEST(runtime.getFunctionOverloadCount("select") == 4U);
    BOOST_TEST(runtime.getFunctionOverloadCount("choices.pick") == 4U);
    const auto* member = runtime.getHub(runtime.getHubId("choices"))->getMember("pick");
    BOOST_REQUIRE(member != nullptr);
    const auto* functions = std::get_if<HubFunctions>(member);
    BOOST_REQUIRE(functions != nullptr);
    BOOST_TEST(functions->ids.size() == 4U);
    const auto integer = runtime.resolveFunction("select", {runtime.getIntegerType()});
    const auto floating = runtime.resolveFunction("select", {runtime.getFloatType()});
    BOOST_REQUIRE(integer.isResolved() && floating.isResolved());
    BOOST_TEST(integer.id != floating.id);
    BOOST_TEST(runtime.getCallable(integer.id)->getQualifiedName() == "select");
    BOOST_TEST(runtime.getCallable(floating.id)->getQualifiedName() == "select");
}

BOOST_AUTO_TEST_CASE(native_and_source_implementations_can_share_an_overload_set_in_either_order) {
    for (const auto nativeFirst : {true, false}) {
        LanguageTestFixture fixture;
        auto& runtime = fixture.getRuntime();
        auto nativeId = CallableId::INVALID;
        const auto registerNative = [&] {
            nativeId = runtime.registerHubNativeFunction(
                runtime.getHubId("mixed"),
                "pick",
                [](const NomadFloat) { return NomadInteger{20}; },
                {{"value", ""}},
                ""
            );
            BOOST_REQUIRE(nativeId.isValid());
        };
        if (nativeFirst) {
            BOOST_REQUIRE(runtime.registerHub("mixed", HubMode::Opened).isValid());
            registerNative();
        } else {
            fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
                if (phase == CompilationPhase::Parse) {
                    registerNative();
                }
            });
        }

        fixture.addFunction("main",
            "open hub mixed\nfun pick value:int\nreturn value + 1\nend\nend\n"
            "return (mixed.pick 1) + (mixed.pick 1.5)\n"
        );
        BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 22);
        BOOST_TEST(runtime.getFunctionOverloadCount("mixed.pick") == 2U);
        const auto source = runtime.resolveFunction("mixed.pick", {runtime.getIntegerType()});
        BOOST_REQUIRE(source.isResolved());
        BOOST_TEST(runtime.getScriptFunctionId("mixed.pick") == source.id);
        BOOST_TEST(runtime.getNativeFunctionId("mixed.pick") == nativeId);
        BOOST_TEST(runtime.resolveFunction("mixed.pick", {runtime.getFloatType()}).id == nativeId);
        const Interpreter interpreter(fixture.getVirtualMachine());
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("mixed.pick 5", context));
        BOOST_REQUIRE(context.getResult() != nullptr);
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 6);
    }
}

BOOST_AUTO_TEST_CASE(source_overloads_select_named_callbacks_and_parameterless_receivers_by_signature) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    LanguageTestFixture fixture;
    fixture.addFunction("main",
        "class Result\nvalue = 9\nend\n"
        "delegate Unary value:int return int\n"
        "fun transform value:float\nreturn value * 2.0\nend\n"
        "fun transform value:int\nreturn value * 3\nend\n"
        "fun apply value:int operation:Unary\nreturn Unary.invoke value operation\nend\n"
        "fun result value:int\nreturn new Result\nend\n"
        "fun result\nreturn new Result\nend\n"
        "return (apply 7 transform) + result.value\n"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 30);
}

BOOST_AUTO_TEST_CASE(foreign_and_source_declarations_share_a_hub_overload_set) {
    for (const auto foreignFirst : {true, false}) {
        LanguageTestFixture fixture;
        const auto foreign = NomadString{"foreign fun pick value:float return int\n"};
        const auto source = NomadString{"fun pick value:int\nreturn value + 1\nend\n"};
        fixture.addFunction("main",
            "hub mixed\n" + (foreignFirst ? foreign + source : source + foreign) +
            "end\nreturn (mixed.pick 1) + (mixed.pick 1.5)\n"
        );
        fixture.getCompiler().registerPhaseHook([&](CompilerContext*, const CompilationPhase phase) {
            if (phase == CompilationPhase::Parse) {
                auto& runtime = fixture.getRuntime();
                const auto native = runtime.getNativeFunctionId("mixed.pick");
                BOOST_REQUIRE(native.isValid());
                runtime.bindNativeFunction(native, [](VirtualMachine* machine) {
                    machine->setIntegerResult(20);
                });
            }
        });
        const auto compiled = fixture.compile();
        BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
        const auto outcome = fixture.execute("main");
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == 22);
        auto& runtime = fixture.getRuntime();
        const auto native = runtime.getNativeFunctionId("mixed.pick");
        BOOST_TEST(runtime.getCallable(native)->getFullName() == "main$mixed.pick");
        BOOST_TEST(runtime.getFunctionOverloadCount("mixed.pick") == 2U);
    }
}

BOOST_AUTO_TEST_CASE(mixed_void_and_value_overloads_follow_call_context_and_release_discarded_results) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBeforeTest = Runtime::getObjectCount();
    BOOST_SCOPE_EXIT_ALL(&) {
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeTest);
    };

    for (const auto nativeFunctions : {false, true}) {
        for (const auto voidFirst : {false, true}) {
            auto calls = NomadInteger{0};
            LanguageTestFixture fixture;
            NomadString declarations;
            if (nativeFunctions) {
                const auto registerVoid = [&] {
                    BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
                        "pick",
                        [&](const NomadInteger value) { calls += value; },
                        {{"value", ""}},
                        ""
                    ).isValid());
                };
                const auto registerValue = [&] {
                    BOOST_REQUIRE(fixture.getRuntime().registerNativeFunction(
                        "pick",
                        [&](const NomadString& value) {
                            ++calls;

                            return value + " result";
                        },
                        {{"value", ""}},
                        ""
                    ).isValid());
                };
                if (voidFirst) {
                    registerVoid();
                    registerValue();
                } else {
                    registerValue();
                    registerVoid();
                }
            } else {
                const auto voidDeclaration = NomadString{
                    "fun pick value:int\nstate.calls = state.calls + value\nend\n"
                };
                const auto valueDeclaration = NomadString{
                    "fun pick value:string\nstate.calls = state.calls + 1\nreturn $\"{value} result\"\nend\n"
                };
                declarations = "hub state\ncalls = 0\nend\n" +
                    (voidFirst ? voidDeclaration + valueDeclaration : valueDeclaration + voidDeclaration);
            }

            fixture.addFunction("main",
                declarations +
                "pick 2\npick \"discarded\"\ntext = pick \"kept\"\n" +
                (nativeFunctions ? "" : "assert state.calls == 4\n") +
                "return text\n"
            );
            const auto compiled = fixture.compile();
            BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
            const auto outcome = fixture.execute("main");
            BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
            BOOST_TEST(outcome.text == "kept result");
            if (nativeFunctions) {
                BOOST_TEST(calls == 4);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(a_void_overload_used_as_a_value_does_not_fall_back_to_a_convertible_value_overload) {
    const auto errors = compileErrors(
        "fun pick value:int\nend\n"
        "fun pick value:string\nreturn value\nend\n"
        "return pick 1\n"
    );
    BOOST_TEST(errors.find("does not return a value") != NomadString::npos, errors);
}

BOOST_AUTO_TEST_CASE(source_overload_validation_reuses_parameter_signature_and_parser_shape_rules) {
    const std::vector<std::pair<NomadString, NomadString>> cases{
        {
            "fun pick value:int\nreturn value\nend\nfun pick renamed:int\nreturn renamed + 1\nend\n",
            "same parameter types"
        },
        {
            "fun pick value:int\nreturn value\nend\nfun pick renamed:int\nend\n",
            "same parameter types"
        },
        {
            "delegate Unary value:int return int\n"
            "fun pick operation:Unary\nreturn 1\nend\nfun pick value:int\nreturn 2\nend\n",
            "cannot take part in overloading"
        },
        {
            "fun pick value:int\nreturn 1\nend\nfun pick value:float\nreturn 2\nend\nreturn pick true\n",
            "No overload of 'pick'"
        }
    };
    for (const auto& [source, diagnostic] : cases) {
        BOOST_TEST_CONTEXT(source) {
            const auto errors = compileErrors(source);
            BOOST_TEST(errors.find(diagnostic) != NomadString::npos, errors);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()

///////////////////////////////////////////////////////////////////////////////
/// Function table and resolve*
///////////////////////////////////////////////////////////////////////////////
BOOST_AUTO_TEST_SUITE(function_resolution)

namespace {

class ResolutionObject final : public NomadObject {
};

const ClassType* registerResolutionType(Runtime& runtime, const NomadString& name) {
    const auto descriptorId = runtime.registerClass<ClassType>(name, ClassMode::Closed, std::vector<const Type*>{}, "A test object."
    );
    BOOST_REQUIRE(descriptorId.isValid());
    const auto* type = runtime.getType(descriptorId).value()->asClassType();
    return type;
}

CallableId registerResolutionConstructor(
    Runtime& runtime,
    const ClassType* type,
    const std::vector<ParameterDefinition>& parameters
) {
    return runtime.registerNativeClassConstructor(type->getId(), {
        .parameters = parameters,
        .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ResolutionObject); },
        .documentation = ""
    });
}

} // namespace

BOOST_AUTO_TEST_CASE(registered_callables_share_one_id_space)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerResolutionType(runtime, "Thing");

    const auto function = registerNativeFunction(runtime, "test.one", {}, runtime.getIntegerType());
    const auto method = runtime.registerNativeClassMethod(type->getId(), {
        .name = "size",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("int"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    });
    const auto constructor = registerResolutionConstructor(runtime, type, {});

    BOOST_REQUIRE(function.isValid() && method.isValid() && constructor.isValid());
    BOOST_REQUIRE(runtime.getCallableCount() >= NomadIndex{3});

    const auto functionResult = runtime.resolveFunction("test.one", {});
    const auto methodResult = runtime.resolveMethod(type, "size", {});
    const auto constructorResult = runtime.resolveConstructor(type, {});

    BOOST_REQUIRE(functionResult.isResolved() && methodResult.isResolved() && constructorResult.isResolved());
    BOOST_TEST(functionResult.id != methodResult.id);
    BOOST_TEST(methodResult.id != constructorResult.id);
    BOOST_TEST(functionResult.id != constructorResult.id);

    BOOST_TEST(functionResult.id == function);
    BOOST_TEST(constructorResult.id == constructor);
    BOOST_TEST(runtime.getCallable(methodResult.id)->getClassType() == type);
    BOOST_TEST(runtime.getNativeFunction(functionResult.id) != nullptr);
    BOOST_TEST(runtime.getNativeFunction(methodResult.id) == nullptr);
    BOOST_TEST(runtime.getNativeMemberMethod(method)->getId() == methodResult.id);
    BOOST_TEST(runtime.getNativeFunction(constructorResult.id) == nullptr);
    BOOST_TEST(runtime.getNativeConstructor(constructorResult.id) != nullptr);
    BOOST_TEST(runtime.getNativeConstructor(functionResult.id) == nullptr);
    BOOST_TEST(runtime.getFunction(functionResult.id) != nullptr);
    BOOST_TEST(runtime.getFunction(methodResult.id) == nullptr);
    BOOST_TEST(runtime.getFunction(constructorResult.id) == nullptr);
    BOOST_TEST(!runtime.functionExists("size"));
    BOOST_TEST(!runtime.functionExists("Thing"));
    BOOST_TEST(runtime.getFunctionId("size").isInvalid());
    BOOST_TEST(runtime.getFunctionId("Thing").isInvalid());
    std::vector<CallableId> functionIds{method, constructor};
    runtime.getFunctionIds("size", functionIds);
    BOOST_TEST(functionIds.empty());

    BOOST_TEST(runtime.getCallable(functionResult.id)->getType() == CallableType::Function);
    BOOST_TEST(runtime.getCallable(methodResult.id)->getType() == CallableType::Method);
    BOOST_TEST(runtime.getCallable(constructorResult.id)->getType() == CallableType::Constructor);
    BOOST_TEST(runtime.getCallable(functionResult.id) == runtime.getNativeFunction(functionResult.id));
    BOOST_TEST(runtime.getCallable(methodResult.id) == runtime.getNativeMethod(methodResult.id));
    BOOST_TEST(runtime.getCallable(CallableId::INVALID) == nullptr);
}

BOOST_AUTO_TEST_CASE(function_name_queries_ignore_same_named_methods_in_either_registration_order) {
    for (const auto methodFirst : {false, true}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto* owner = registerResolutionType(runtime, "FunctionNameOwner");
        const auto registerMethod = [&] {

            return runtime.registerNativeClassMethod(owner->getId(), {
                .name = "sharedName",
                .parameters = {},
                .returnTypeId = runtime.getIntegerType()->getId(),
                .function = [](VirtualMachine*) {}
            });
        };

        auto methodId = CallableId::INVALID;
        if (methodFirst) {
            methodId = registerMethod();
        }

        const auto functionId = registerNativeFunction(runtime, "sharedName", {}, runtime.getIntegerType());
        if (!methodFirst) {
            methodId = registerMethod();
        }

        BOOST_REQUIRE(methodId.isValid());
        BOOST_REQUIRE(functionId.isValid());
        BOOST_TEST(runtime.functionExists("sharedName"));
        BOOST_TEST(runtime.getFunctionId("sharedName") == functionId);
        BOOST_TEST(runtime.getNativeFunctionId("sharedName") == functionId);
        BOOST_TEST(runtime.getScriptFunctionId("sharedName").isInvalid());
        std::vector<CallableId> functionIds{methodId};
        runtime.getFunctionIds("sharedName", functionIds);
        BOOST_TEST(functionIds == std::vector<CallableId>({functionId}));
    }
}

BOOST_AUTO_TEST_CASE(constructors_belong_to_the_declaring_type)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* declaringType = registerResolutionType(runtime, "ConstructorOwner");
    const auto* createdType = registerResolutionType(runtime, "ConstructorResult");
    const auto id = runtime.registerNativeClassConstructor(declaringType->getId(), createdType->getId(), {
        .parameters = {},
        .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ResolutionObject); },
        .documentation = ""
    });
    BOOST_REQUIRE(id.isValid());
    const auto constructors = declaringType->getConstructors();
    BOOST_REQUIRE(constructors.size() == 1);
    BOOST_TEST(constructors.front() == runtime.getConstructor(id));
    BOOST_TEST(constructors.front()->getReturnType() == createdType);
    BOOST_TEST(createdType->getConstructors().empty());

    const auto duplicate = registerResolutionConstructor(runtime, declaringType, {});
    BOOST_TEST(duplicate.isInvalid());
    BOOST_TEST(declaringType->getConstructors().size() == 1);

    const auto otherRuntimeOwner = Runtime::create();
    auto& otherRuntime = *otherRuntimeOwner;
    const auto otherCallableCount = otherRuntime.getCallableCount();
    BOOST_TEST(otherRuntime.registerNativeClassConstructor(otherRuntime.getTypeId(declaringType->getTypeName()), {
        .parameters = {},
        .function = [](VirtualMachine* machine) { machine->getResult().setObjectValue(new ResolutionObject); },
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(otherRuntime.getCallableCount() == otherCallableCount);
    BOOST_TEST(declaringType->getConstructors().size() == 1);

    for (auto index = 0; index < 32; ++index) {
        BOOST_REQUIRE(registerVoidNativeFunction(runtime, "extra" + std::to_string(index)).isValid());
    }
    BOOST_TEST(runtime.getConstructor(id) == constructors.front());
    BOOST_TEST(runtime.resolveConstructor(declaringType, {}).id == id);
}

BOOST_AUTO_TEST_CASE(type_owned_constructor_factory_is_released_once)
{
    auto destructions = 0;
    auto aliveAtTypeDestruction = false;
    {
        class ConstructorOwner final : public ClassType {
        public:
            ConstructorOwner(
                Runtime* runtime,
                TypeId id,
                NomadString name,
                ClassMode mode,
                int& destructions,
                bool& alive
            ):
                ClassType(runtime, id, std::move(name), mode),
                m_destructions(destructions),
                m_alive(alive)
            {
            }

            ~ConstructorOwner() override {
                m_alive = m_destructions == 0 && getConstructors().size() == 1;
            }

        private:
            int& m_destructions;
            bool& m_alive;
        };

        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto ownerId = runtime.registerClass<ConstructorOwner>(
            "LifetimeOwner", ClassMode::Closed, destructions, aliveAtTypeDestruction
        );
        BOOST_REQUIRE(ownerId.isValid());
        const auto* type = runtime.getType(ownerId).value()->asClassType();
        auto lifetime = std::shared_ptr<int>(new int{0}, [&destructions](int* value) {
            ++destructions;
            delete value;
        });
        const auto id = runtime.registerNativeClassConstructor(type->getId(), {
            .parameters = {},
            .function = [lifetime = std::move(lifetime)](VirtualMachine* machine) {
                machine->getResult().setObjectValue(new ResolutionObject);
            },
            .documentation = ""
        });
        BOOST_REQUIRE(id.isValid());
        BOOST_TEST(destructions == 0);
    }
    BOOST_TEST(aliveAtTypeDestruction);
    BOOST_TEST(destructions == 1);
}

BOOST_AUTO_TEST_CASE(methods_belong_to_the_receiver_type)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerResolutionType(runtime, "MethodOwner");
    const auto* otherType = registerResolutionType(runtime, "OtherMethodOwner");
    const auto memberId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "update",
        .parameters = {{runtime.getTypeId("int"), "value", ""}},
        .returnTypeId = runtime.getTypeId("void"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    });
    BOOST_REQUIRE(memberId.isValid());
    const auto methods = type->getMethods();
    BOOST_REQUIRE(methods.size() == 1);
    BOOST_TEST(methods.front() == runtime.getNativeMemberMethod(memberId));
    const auto callableId = methods.front()->getId();
    BOOST_TEST(methods.front() == runtime.getMethod(callableId));
    BOOST_TEST(otherType->getMethods().empty());

    const auto overloadId = runtime.registerNativeClassMethod(otherType->getId(), {
        .name = "update",
        .parameters = {{runtime.getTypeId("float"), "value", ""}},
        .returnTypeId = runtime.getTypeId("void"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    });
    BOOST_REQUIRE(overloadId.isValid());
    BOOST_TEST(type->getMethods().size() == 1);
    BOOST_TEST(otherType->getMethods().size() == 1);
    BOOST_TEST(runtime.resolveMethod(type, "update", {runtime.getIntegerType()}).id == callableId);
    BOOST_TEST(runtime.resolveMethod(otherType, "update", {runtime.getFloatType()}).id ==
        runtime.getNativeMemberMethod(overloadId)->getId());
    BOOST_TEST(runtime.getFunctionId("update").isInvalid());

    BOOST_TEST(runtime.registerNativeClassMethod(type->getId(), {
        .name = "update",
        .parameters = {{runtime.getTypeId("int"), "value", ""}},
        .returnTypeId = runtime.getTypeId("void"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(type->getMethods().size() == 1);

    const auto otherRuntimeOwner = Runtime::create();
    auto& otherRuntime = *otherRuntimeOwner;
    const auto callableCount = otherRuntime.getCallableCount();
    BOOST_TEST(otherRuntime.registerNativeClassMethod(otherRuntime.getTypeId(type->getTypeName()), {
        .name = "update",
        .parameters = {},
        .returnTypeId = otherRuntime.getTypeId("void"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    }).isInvalid());
    BOOST_TEST(otherRuntime.getCallableCount() == callableCount);
    BOOST_TEST(type->getMethods().size() == 1);

    for (auto index = 0; index < 32; ++index) {
        BOOST_REQUIRE(runtime.registerNativeClassMethod(type->getId(), {
            .name = "extra" + std::to_string(index),
            .parameters = {},
            .returnTypeId = runtime.getTypeId("void"),
            .function = [](VirtualMachine*) {},
            .documentation = ""
        }).isValid());
    }
    BOOST_TEST(runtime.getMethod(callableId) == methods.front());
    BOOST_TEST(runtime.getNativeMemberMethod(memberId) == methods.front());
}

BOOST_AUTO_TEST_CASE(type_owned_method_callback_is_released_once)
{
    auto destructions = 0;
    auto aliveAtTypeDestruction = false;
    {
        class MethodOwner final : public ClassType {
        public:
            MethodOwner(
                Runtime* runtime,
                TypeId id,
                NomadString name,
                ClassMode mode,
                int& destructions,
                bool& alive
            ):
                ClassType(runtime, id, std::move(name), mode),
                m_destructions(destructions),
                m_alive(alive)
            {
            }

            ~MethodOwner() override {
                m_alive = m_destructions == 0 && getMethods().size() == 1;
            }

        private:
            int& m_destructions;
            bool& m_alive;
        };

        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto ownerId = runtime.registerClass<MethodOwner>(
            "MethodLifetimeOwner", ClassMode::Closed, destructions, aliveAtTypeDestruction
        );
        BOOST_REQUIRE(ownerId.isValid());
        const auto* type = runtime.getType(ownerId).value()->asClassType();
        auto lifetime = std::shared_ptr<int>(new int{0}, [&destructions](int* value) {
            ++destructions;
            delete value;
        });
        const auto memberId = runtime.registerNativeClassMethod(type->getId(), {
            .name = "update",
            .parameters = {},
            .returnTypeId = runtime.getTypeId("void"),
            .function = [lifetime = std::move(lifetime)](VirtualMachine*) {},
            .documentation = ""
        });
        BOOST_REQUIRE(memberId.isValid());
        BOOST_TEST(destructions == 0);
    }
    BOOST_TEST(aliveAtTypeDestruction);
    BOOST_TEST(destructions == 1);
}

BOOST_AUTO_TEST_CASE(category_getters_and_conversions_use_resolved_callable_ids)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerResolutionType(runtime, "Typed");
    const auto nativeId = registerNativeFunction(runtime, "native", {}, runtime.getIntegerType());
    const auto scriptId = runtime.registerScriptFunction("script", "script.nomad", "");
    const auto memberId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "size",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("int"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    });
    const auto constructorId = registerResolutionConstructor(runtime, type, {});
    const auto methodResult = runtime.resolveMethod(type, "size", {});
    const auto constructorResult = runtime.resolveConstructor(type, {});
    BOOST_REQUIRE(methodResult.isResolved());
    BOOST_REQUIRE(constructorResult.isResolved());
    BOOST_TEST(constructorResult.id == constructorId);

    const auto* method = runtime.getMethod(methodResult.id);
    const auto* constructor = runtime.getConstructor(constructorResult.id);
    BOOST_REQUIRE(method != nullptr);
    BOOST_REQUIRE(constructor != nullptr);
    BOOST_TEST(method->asNativeMethod() == runtime.getNativeMemberMethod(memberId));
    BOOST_TEST(method->asNativeMethod() == runtime.getNativeMethod(methodResult.id));
    BOOST_TEST(method->asScriptMethod() == nullptr);
    BOOST_TEST(constructor->asNativeConstructor() == runtime.getNativeConstructor(constructorId));
    BOOST_TEST(constructor->asScriptConstructor() == nullptr);

    for (const auto id : {nativeId, scriptId}) {
        BOOST_TEST(runtime.getMethod(id) == nullptr);
        BOOST_TEST(runtime.getNativeMethod(id) == nullptr);
        BOOST_TEST(runtime.getConstructor(id) == nullptr);
        BOOST_TEST(runtime.getNativeConstructor(id) == nullptr);
    }
    BOOST_TEST(runtime.getMethod(constructorId) == nullptr);
    BOOST_TEST(runtime.getNativeMethod(constructorId) == nullptr);
    BOOST_TEST(runtime.getConstructor(methodResult.id) == nullptr);
    BOOST_TEST(runtime.getNativeConstructor(methodResult.id) == nullptr);
    BOOST_TEST(runtime.getScriptFunction(methodResult.id) == nullptr);
    BOOST_TEST(runtime.getScriptFunction(constructorId) == nullptr);
    BOOST_TEST(std::as_const(runtime).getScriptFunction(methodResult.id) == nullptr);
    BOOST_TEST(std::as_const(runtime).getScriptFunction(constructorId) == nullptr);
}

BOOST_AUTO_TEST_CASE(member_method_lookup_distinguishes_member_and_callable_ids)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerResolutionType(runtime, "MemberIds");
    // Additional free functions shift callable IDs without adding native member entries.
    for (NomadIndex index = 0; index < 32; ++index) {
        BOOST_REQUIRE(registerVoidNativeFunction(runtime, "padding" + std::to_string(index)).isValid());
    }
    const auto propertyId = runtime.registerNativeClassProperty(type->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "value",
        .getter = [](VirtualMachine*, RuntimeValue&) {},
        .setter = {},
        .documentation = ""
    });
    const auto memberId = runtime.registerNativeClassMethod(type->getId(), {
        .name = "size",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("int"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    });
    BOOST_REQUIRE(propertyId.isValid());
    BOOST_REQUIRE(memberId.isValid());
    const auto* method = runtime.getNativeMemberMethod(memberId);
    BOOST_REQUIRE(method != nullptr);
    BOOST_TEST(method->getId() == memberId);
    BOOST_TEST(runtime.getNativeMethod(method->getId()) == method);
    BOOST_TEST(runtime.getMethod(method->getId()) == static_cast<const Method*>(method));
    BOOST_TEST(runtime.getNativeMemberMethod(propertyId) == nullptr);
    BOOST_TEST(runtime.getNativeMemberMethod(CallableId::INVALID) == nullptr);
    BOOST_TEST(runtime.getNativeMemberMethod(CallableId{-2}) == nullptr);
    BOOST_TEST(runtime.getNativeMemberMethod(CallableId{toNomadId(runtime.getCallableCount())}) == nullptr);
}

BOOST_AUTO_TEST_CASE(resolve_function_reports_each_failure_status)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    registerNativeFunction(
        runtime, "test.convert", {defParameter("value", runtime.getFloatType(), "")}, runtime.getIntegerType()
    );

    BOOST_TEST(runtime.resolveFunction("test.missing", {}).status == ResolveStatus::UnknownName);
    BOOST_TEST(runtime.resolveFunction("test.convert", {}).status == ResolveStatus::NoMatchingArity);
    BOOST_TEST(
        runtime.resolveFunction("test.convert", {runtime.getBooleanType()}).status == ResolveStatus::NoMatchingTypes
    );

    const auto resolved = runtime.resolveFunction("test.convert", {runtime.getFloatType()});
    BOOST_TEST(resolved.status == ResolveStatus::Resolved);
    BOOST_TEST(resolved.candidates.size() == 1u);
    BOOST_TEST(describeResolveFailure("test.convert", resolved).empty());
}

BOOST_AUTO_TEST_CASE(resolve_function_picks_between_overloads)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto fromFloat = registerNativeFunction(
        runtime, "test.convert", {defParameter("value", runtime.getFloatType(), "")}, runtime.getIntegerType()
    );
    const auto fromString = registerNativeFunction(
        runtime, "test.convert", {defParameter("value", runtime.getStringType(), "")}, runtime.getIntegerType()
    );

    const auto floatResult = runtime.resolveFunction("test.convert", {runtime.getFloatType()});
    const auto stringResult = runtime.resolveFunction("test.convert", {runtime.getStringType()});

    BOOST_REQUIRE(floatResult.isResolved() && stringResult.isResolved());
    BOOST_TEST(floatResult.id == fromFloat);
    BOOST_TEST(stringResult.id == fromString);

    // A compiler-supplied argument cannot tell the overloads apart.
    const auto wildcard = runtime.resolveFunction("test.convert", {nullptr});
    BOOST_TEST(wildcard.status == ResolveStatus::Ambiguous);
    BOOST_TEST(wildcard.candidates.size() == 2u);
    BOOST_TEST(describeResolveFailure("test.convert", wildcard).find("Ambiguous") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(resolve_callables_preserves_known_callback_constraints_while_types_are_pending)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto value = registerVoidNativeFunction(runtime, "test.value", {
        defParameter("value", runtime.getIntegerType(), "")
    });
    const auto* callback = runtime.getTypeManager().getCallbackType(
        {runtime.getIntegerType()}, runtime.getIntegerType()
    );
    const auto operation = registerVoidNativeFunction(runtime, "test.operation", {
        defParameter("operation", callback, "")
    });
    BOOST_REQUIRE(value.isValid());
    BOOST_REQUIRE(operation.isValid());
    const std::vector<OverloadArgument> pending{{
        .callbackParameterCount = 1,
        .pending = true
    }};
    BOOST_TEST(runtime.resolveCallables({value}, pending).status == ResolveStatus::NoMatchingTypes);
    BOOST_TEST(runtime.resolveCallables({operation}, pending).status == ResolveStatus::UnresolvedArguments);
}

BOOST_AUTO_TEST_CASE(source_member_registration_enforces_uniform_trailing_callback_tails) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto owner = runtime.registerClass("Receiver", ClassMode::Closed);
    const auto* step = runtime.getTypeManager().getCallbackType({runtime.getIntegerType()}, runtime.getVoidType());
    const auto* other = runtime.getTypeManager().getCallbackType({runtime.getFloatType()}, runtime.getVoidType());
    const auto first = std::vector{
        defParameter("value", runtime.getIntegerType(), ""),
        defParameter("operation", step, "")
    };
    const auto second = std::vector{
        defParameter("first", runtime.getIntegerType(), ""),
        defParameter("second", runtime.getIntegerType(), ""),
        defParameter("operation", step, "")
    };
    BOOST_REQUIRE(runtime.registerScriptClassMethod(owner, "apply", first, "test.nomad", "").isValid());
    BOOST_REQUIRE(runtime.registerScriptClassMethod(owner, "apply", second, "test.nomad", "").isValid());
    BOOST_REQUIRE(runtime.registerScriptClassConstructor(owner, first, "test.nomad", "").isValid());
    BOOST_REQUIRE(runtime.registerScriptClassConstructor(owner, second, "test.nomad", "").isValid());
    for (const auto& invalid : std::vector<std::vector<Parameter>>{
        {defParameter("value", runtime.getIntegerType(), "")},
        {defParameter("value", runtime.getIntegerType(), ""), defParameter("operation", other, "")},
        {defParameter("value", runtime.getIntegerType(), ""), defParameter("operation", step, ""),
            defParameter("completion", other, "")},
        {defParameter("operation", step, ""), defParameter("value", runtime.getIntegerType(), "")}
    }) {
        BOOST_TEST(runtime.registerScriptClassMethod(owner, "apply", invalid, "test.nomad", "").isInvalid());
        BOOST_TEST(runtime.registerScriptClassConstructor(owner, invalid, "test.nomad", "").isInvalid());
    }
}

BOOST_AUTO_TEST_CASE(native_registration_rejects_nontrailing_callbacks_before_publication) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* step = runtime.getCallbackType({runtime.getIntegerType()}, runtime.getVoidType());
    const auto* notice = runtime.getCallbackType({}, runtime.getVoidType());
    const auto classOwner = runtime.registerClass("ClassOwner", ClassMode::Closed);
    const auto structOwner = runtime.registerStruct("StructOwner");
    const auto hub = runtime.registerHub("nativeCallbacks", HubMode::Closed);
    BOOST_REQUIRE(classOwner.isValid() && structOwner.isValid() && hub.isValid());
    const auto callablesBefore = runtime.getCallableCount();
    for (const auto& parameters : std::vector<std::vector<Parameter>>{
        {defParameter("operation", step, ""), defParameter("value", runtime.getIntegerType(), "")},
        {defParameter("operation", step, ""), defParameter("value", runtime.getIntegerType(), ""),
            defParameter("completion", notice, "")}
    }) {
        BOOST_TEST(registerVoidNativeFunction(runtime, "rejectedFunction", parameters).isInvalid());
        BOOST_TEST(runtime.declareNativeFunction(
            "rejectedDeclaration", parameters, runtime.getVoidType(), ""
        ).isInvalid());
        BOOST_TEST(runtime.registerHubNativeFunction(
            hub, "rejected", [](VirtualMachine*) {}, parameters, runtime.getVoidType(), ""
        ).isInvalid());
        NativeMethodDefinition method{
            .name = "rejectedMethod",
            .returnTypeId = runtime.getVoidType()->getId(),
            .function = [](VirtualMachine*) {}
        };
        for (const auto& parameter : parameters) {
            method.parameters.push_back({parameter.type->getId(), parameter.name, ""});
        }

        const NativeConstructorDefinition constructor{
            .parameters = method.parameters,
            .function = [](VirtualMachine*) {}
        };
        BOOST_TEST(runtime.registerNativeClassMethod(classOwner, method).isInvalid());
        BOOST_TEST(runtime.registerNativeStructMethod(structOwner, method).isInvalid());
        BOOST_TEST(runtime.declareNativeMethod(classOwner, method).isInvalid());
        BOOST_TEST(runtime.declareNativeMethod(structOwner, method).isInvalid());
        BOOST_TEST(runtime.registerNativeClassConstructor(classOwner, constructor).isInvalid());
        BOOST_TEST(runtime.registerNativeStructConstructor(structOwner, constructor).isInvalid());
        BOOST_TEST(runtime.declareNativeConstructor(classOwner, constructor).isInvalid());
        BOOST_TEST(runtime.declareNativeConstructor(structOwner, constructor).isInvalid());
        BOOST_TEST(runtime.getCallableCount() == callablesBefore);
    }

    BOOST_TEST(!runtime.functionExists("rejectedFunction"));
    BOOST_TEST(!runtime.functionExists("nativeCallbacks.rejected"));
    BOOST_TEST(!runtime.getNativeMemberId(runtime.getTypeByName("ClassOwner"), "rejectedMethod").has_value());
    const auto parameters = std::vector{
        defParameter("value", runtime.getIntegerType(), ""),
        defParameter("operation", step, ""),
        defParameter("completion", notice, "")
    };
    BOOST_REQUIRE(registerVoidNativeFunction(runtime, "acceptedFunction", parameters).isValid());
    BOOST_REQUIRE(runtime.registerHubNativeFunction(
        hub, "accepted", [](VirtualMachine*) {}, parameters, runtime.getVoidType(), ""
    ).isValid());
    const NativeMethodDefinition method{
        .name = "acceptedMethod",
        .parameters = {
            {runtime.getIntegerType()->getId(), "value", ""},
            {step->getId(), "operation", ""},
            {notice->getId(), "completion", ""}
        },
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [](VirtualMachine*) {}
    };
    BOOST_REQUIRE(runtime.registerNativeClassMethod(classOwner, method).isValid());
    BOOST_REQUIRE(runtime.registerNativeStructMethod(structOwner, method).isValid());
    const NativeConstructorDefinition constructor{
        .parameters = method.parameters,
        .function = [](VirtualMachine*) {}
    };
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(classOwner, constructor).isValid());
    BOOST_REQUIRE(runtime.registerNativeStructConstructor(structOwner, constructor).isValid());
}

BOOST_AUTO_TEST_CASE(native_constructor_overloads_require_uniform_callback_tails) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* step = runtime.getCallbackType({runtime.getIntegerType()}, runtime.getVoidType());
    const auto* notice = runtime.getCallbackType({}, runtime.getVoidType());
    const auto classOwner = runtime.registerClass("ClassOwner", ClassMode::Closed);
    const auto structOwner = runtime.registerStruct("StructOwner");
    const NativeConstructorDefinition first{
        .parameters = {{runtime.getIntegerType()->getId(), "value", ""}, {step->getId(), "operation", ""}},
        .function = [](VirtualMachine*) {}
    };
    const NativeConstructorDefinition second{
        .parameters = {
            {runtime.getIntegerType()->getId(), "first", ""},
            {runtime.getIntegerType()->getId(), "second", ""},
            {step->getId(), "operation", ""}
        },
        .function = [](VirtualMachine*) {}
    };
    BOOST_REQUIRE(runtime.registerNativeClassConstructor(classOwner, first).isValid());
    BOOST_REQUIRE(runtime.registerNativeStructConstructor(structOwner, first).isValid());
    BOOST_REQUIRE(runtime.declareNativeConstructor(classOwner, second).isValid());
    BOOST_REQUIRE(runtime.declareNativeConstructor(structOwner, second).isValid());
    const auto callablesBefore = runtime.getCallableCount();
    for (auto constructor : std::vector<NativeConstructorDefinition>{
        {.parameters = {{runtime.getFloatType()->getId(), "value", ""}}},
        {.parameters = {{runtime.getFloatType()->getId(), "value", ""}, {notice->getId(), "completion", ""}}},
        {.parameters = {{step->getId(), "operation", ""}, {notice->getId(), "completion", ""}}}
    }) {
        constructor.function = [](VirtualMachine*) {};
        BOOST_TEST(runtime.registerNativeClassConstructor(classOwner, constructor).isInvalid());
        BOOST_TEST(runtime.registerNativeStructConstructor(structOwner, constructor).isInvalid());
        BOOST_TEST(runtime.declareNativeConstructor(classOwner, constructor).isInvalid());
        BOOST_TEST(runtime.declareNativeConstructor(structOwner, constructor).isInvalid());
        BOOST_TEST(runtime.getCallableCount() == callablesBefore);
    }
}

BOOST_AUTO_TEST_CASE(resolve_method_is_scoped_to_the_class_type)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* first = registerResolutionType(runtime, "First");
    const auto* second = registerResolutionType(runtime, "Second");

    BOOST_REQUIRE(
        runtime.registerNativeClassMethod(first->getId(), {
            .name = "size",
            .parameters = {},
            .returnTypeId = runtime.getTypeId("int"),
            .function = [](VirtualMachine*) {},
            .documentation = ""
        }).isValid()
    );

    BOOST_TEST(runtime.resolveMethod(first, "size", {}).isResolved());
    BOOST_TEST(runtime.resolveMethod(second, "size", {}).status == ResolveStatus::UnknownName);
    BOOST_TEST(runtime.resolveMethod(first, "size", {runtime.getIntegerType()}).status == ResolveStatus::NoMatchingArity);
    // A method is not a free function.
    BOOST_TEST(runtime.resolveFunction("size", {}).status == ResolveStatus::UnknownName);
}

BOOST_AUTO_TEST_CASE(resolve_constructor_selects_by_argument_types)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = registerResolutionType(runtime, "Thing");

    const auto empty = registerResolutionConstructor(runtime, type, {});
    const auto fromInteger = registerResolutionConstructor(
        runtime, type, {{runtime.getIntegerType()->getId(), "value", ""}}
    );
    const auto fromPair = registerResolutionConstructor(
        runtime, type,
        {{runtime.getIntegerType()->getId(), "x", ""}, {runtime.getIntegerType()->getId(), "y", ""}}
    );

    BOOST_REQUIRE(empty.isValid() && fromInteger.isValid() && fromPair.isValid());

    const auto emptyResult = runtime.resolveConstructor(type, {});
    const auto integerResult = runtime.resolveConstructor(type, {runtime.getIntegerType()});
    const auto pairResult = runtime.resolveConstructor(type, {runtime.getIntegerType(), runtime.getIntegerType()});

    BOOST_REQUIRE(emptyResult.isResolved() && integerResult.isResolved() && pairResult.isResolved());
    BOOST_TEST(emptyResult.id == empty);
    BOOST_TEST(integerResult.id == fromInteger);
    BOOST_TEST(pairResult.id == fromPair);
    const auto candidates = std::vector<CallableId>{empty, fromInteger, fromPair};
    BOOST_TEST(emptyResult.candidates == candidates);
    BOOST_TEST(integerResult.candidates == candidates);
    BOOST_TEST(pairResult.candidates == candidates);

    BOOST_TEST(runtime.resolveConstructor(type, {runtime.getStringType()}).status == ResolveStatus::NoMatchingTypes);
    BOOST_TEST(
        runtime.resolveConstructor(type, {nullptr, nullptr, nullptr}).status == ResolveStatus::NoMatchingArity
    );
    BOOST_TEST(
        runtime.resolveConstructor(registerResolutionType(runtime, "Other"), {}).status == ResolveStatus::UnknownName
    );
}

BOOST_AUTO_TEST_CASE(owner_resolution_ignores_unpublished_and_foreign_descriptors_with_colliding_ids) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto foreignOwnerStorage = Runtime::create();
    auto& foreign = *foreignOwnerStorage;
    const auto* owner = registerResolutionType(runtime, "CatalogOwner");
    const auto* publishedOwner = registerResolutionType(runtime, "PublishedOwner");
    auto* catalogOwner = runtime.getTypeManager().getMutableCompositeType(owner->getId());
    BOOST_REQUIRE(catalogOwner != nullptr);
    const auto arguments = std::vector<const Type*>{runtime.getIntegerType()};
    const auto parameters = std::vector{defParameter("value", runtime.getIntegerType(), "")};
    const auto unpublishedMethodId = runtime.getNextCallableId();
    BOOST_REQUIRE(catalogOwner->registerMethod(
        runtime.getTypeManager(),
        std::make_unique<NativeMethod>(
            unpublishedMethodId,
            "catalogMethod",
            owner,
            [](VirtualMachine*) {},
            parameters,
            runtime.getVoidType(),
            NomadString{}
        )
    ).isValid());
    const auto publishedMethodId = runtime.registerNativeClassMethod(publishedOwner->getId(), {
        .name = "catalogMethod",
        .parameters = {{runtime.getIntegerType()->getId(), "value", ""}},
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [](VirtualMachine*) {}
    });
    BOOST_REQUIRE(publishedMethodId == unpublishedMethodId);
    const auto unpublishedConstructorId = runtime.getNextCallableId();
    BOOST_REQUIRE(catalogOwner->registerConstructor(
        runtime.getTypeManager(),
        std::make_unique<NativeConstructor>(
            unpublishedConstructorId,
            owner->getTypeName(),
            owner,
            owner,
            [](VirtualMachine*) {},
            parameters,
            NomadString{}
        )
    ).isValid());
    const auto publishedConstructorId = registerResolutionConstructor(
        runtime,
        publishedOwner,
        {{runtime.getIntegerType()->getId(), "value", ""}}
    );
    BOOST_REQUIRE(publishedConstructorId == unpublishedConstructorId);
    const auto* foreignOwner = registerResolutionType(foreign, "ForeignOwner");
    const auto foreignMethodId = foreign.registerNativeClassMethod(foreignOwner->getId(), {
        .name = "catalogMethod",
        .parameters = {{foreign.getIntegerType()->getId(), "value", ""}},
        .returnTypeId = foreign.getVoidType()->getId(),
        .function = [](VirtualMachine*) {}
    });
    const auto foreignConstructorId = registerResolutionConstructor(
        foreign,
        foreignOwner,
        {{foreign.getIntegerType()->getId(), "value", ""}}
    );
    BOOST_REQUIRE(foreignMethodId == publishedMethodId);
    BOOST_REQUIRE(foreignConstructorId == publishedConstructorId);

    for (const auto& result : {
        runtime.resolveMethod(owner, "catalogMethod", arguments),
        runtime.resolveConstructor(owner, arguments),
        runtime.resolveMethod(foreignOwner, "catalogMethod", arguments),
        runtime.resolveConstructor(foreignOwner, arguments),
        runtime.resolveMethod(nullptr, "catalogMethod", arguments),
        runtime.resolveConstructor(runtime.getIntegerType(), arguments)
    }) {
        BOOST_TEST(result.status == ResolveStatus::UnknownName);
        BOOST_TEST(result.id.isInvalid());
        BOOST_TEST(result.candidates.empty());
        BOOST_TEST(result.argumentTypes == arguments);
    }

    BOOST_TEST(runtime.resolveMethod(publishedOwner, "catalogMethod", arguments).id == publishedMethodId);
    BOOST_TEST(runtime.resolveConstructor(publishedOwner, arguments).id == publishedConstructorId);
}

BOOST_AUTO_TEST_SUITE_END()
