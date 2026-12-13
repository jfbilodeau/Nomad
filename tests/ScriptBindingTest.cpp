// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/generated/game/Bindings.hpp>
#include <nomad/generated/log/Bindings.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/GameBindings.hpp>
#include <nomad/game/PhysicsBody.hpp>
#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/modules/ObjectTypeWrapper.hpp>
#include <nomad/modules/ScriptBindings.hpp>
#include <nomad/modules/StructTypeWrapper.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/ProjectSession.hpp>
#include <nomad/system/SystemFunctions.hpp>

#include <BindingTestFixture.hpp>
#include <TestDirectory.hpp>
#include <TestGameGeometry.hpp>
#include <TestSystemFunctions.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

using namespace nomad;
using namespace nomad::test;
using namespace nomad::generated::log;

BOOST_AUTO_TEST_SUITE(script_bindings)

static_assert(std::is_base_of_v<ScriptBindingObject, log_SinkConfiguration>);
static_assert(std::is_base_of_v<ScriptBindingObject, log_FileSinkConfiguration>);
static_assert(std::is_enum_v<log_Level>);
static_assert(std::is_enum_v<log_FileRotationMode>);
static_assert(std::is_enum_v<log_DeliveryMode>);
static_assert(log_LevelToInteger(log_Level::Info) == 2);
static_assert(log_FileRotationModeToInteger(log_FileRotationMode::Size) == 2);
static_assert(log_DeliveryModeToInteger(log_DeliveryMode::Buffered) == 1);
static_assert(log_LevelToInteger(log_LevelFromInteger(std::numeric_limits<NomadInteger>::min())) ==
    std::numeric_limits<NomadInteger>::min());
static_assert(log_FileRotationModeToInteger(
    log_FileRotationModeFromInteger(std::numeric_limits<NomadInteger>::max())) ==
    std::numeric_limits<NomadInteger>::max());
static_assert(log_DeliveryModeToInteger(log_DeliveryModeFromInteger(-1)) == -1);
static_assert(noexcept(log_LevelToInteger(log_Level::Info)));
static_assert(noexcept(log_LevelFromInteger(0)));
static_assert(sizeof(generated::game::PointF) == 2 * sizeof(RuntimeValue));
static_assert(sizeof(generated::game::RectangleF) == 4 * sizeof(RuntimeValue));
static_assert(sizeof(generated::game::Point) == 2 * sizeof(RuntimeValue));
static_assert(sizeof(generated::game::Rectangle) == 4 * sizeof(RuntimeValue));
static_assert(std::is_same_v<decltype(std::declval<generated::game::Point>().getX()), NomadInteger>);
static_assert(std::is_same_v<decltype(std::declval<generated::game::PointF>().getX()), NomadFloat>);
static_assert(std::is_standard_layout_v<generated::game::PointF>);
static_assert(std::is_standard_layout_v<generated::game::RectangleF>);
static_assert(std::is_trivially_copyable_v<generated::game::PointF>);
static_assert(std::is_trivially_copyable_v<generated::game::RectangleF>);
static_assert(sizeof(ObjectTypeWrapper) == sizeof(NomadObjectRef));
static_assert(generated::game::ImageImplementation<::nomad::Texture>);
static_assert(generated::game::PhysicsWorldImplementation<::nomad::PhysicsWorld>);
static_assert(generated::game::PhysicsBodyImplementation<::nomad::PhysicsBody>);
static_assert(generated::game::FontImplementation<::nomad::FontObject>);
static_assert(generated::game::AudioImplementation<::nomad::AudioObject>);
static_assert(generated::game::GameHubImplementation<Game>);

BOOST_AUTO_TEST_CASE(type_references_are_available_without_a_runtime_and_own_their_names) {
    const auto sinkReference = log_SinkConfiguration::typeReference();
    const auto fileReference = log_FileSinkConfiguration::typeReference();
    const auto levelReference = log_LevelBinding::typeReference();
    const auto rotationReference = log_FileRotationModeBinding::typeReference();
    const auto deliveryReference = log_DeliveryModeBinding::typeReference();
    BOOST_TEST(sinkReference.name == "log.SinkConfiguration");
    BOOST_TEST(fileReference.name == "log.FileSinkConfiguration");
    BOOST_TEST(levelReference.name == "log.Level");
    BOOST_TEST(rotationReference.name == "log.FileRotationMode");
    BOOST_TEST(deliveryReference.name == "log.DeliveryMode");
    auto copy = fileReference;
    BOOST_CHECK(copy == fileReference);
    copy.name = "different.Type";
    BOOST_TEST(fileReference.name == "log.FileSinkConfiguration");
    BOOST_TEST(log_FileSinkConfiguration::typeReference().name == fileReference.name);
    BOOST_CHECK(copy != fileReference);
}

BOOST_AUTO_TEST_CASE(generated_deferred_types_are_compiler_local_reusable_and_cover_all_binding_types) {
    const auto firstOwner = Runtime::create();
    auto& first = *firstOwner;
    const auto secondOwner = Runtime::create();
    auto& second = *secondOwner;
    auto firstCompiler = first.createCompiler();
    auto secondCompiler = second.createCompiler();
    const auto types = deferTypes(*firstCompiler);
    const auto repeated = deferTypes(*firstCompiler);
    const auto other = deferTypes(*secondCompiler);
    const std::pair<const Type*, NomadString> declarations[]{
        {types.deliveryMode, "log.DeliveryMode"},
        {types.fileRotationMode, "log.FileRotationMode"},
        {types.level, "log.Level"},
        {types.fileSinkConfiguration, "log.FileSinkConfiguration"},
        {types.sinkConfiguration, "log.SinkConfiguration"}
    };
    for (const auto& [type, name] : declarations) {
        BOOST_REQUIRE(type != nullptr);
        BOOST_TEST(type->getTypeName() == name);
        BOOST_TEST(type->getRuntime() == &first);
        BOOST_TEST(type->getId().isInvalid());
        BOOST_TEST(first.getTypeByName(name) == nullptr);
        BOOST_TEST(type == firstCompiler->deferType({name}));
    }
    BOOST_TEST(types.deliveryMode == repeated.deliveryMode);
    BOOST_TEST(types.fileRotationMode == repeated.fileRotationMode);
    BOOST_TEST(types.level == repeated.level);
    BOOST_TEST(types.fileSinkConfiguration == repeated.fileSinkConfiguration);
    BOOST_TEST(types.sinkConfiguration == repeated.sinkConfiguration);
    BOOST_TEST(types.level != other.level);
    BOOST_TEST(types.sinkConfiguration != other.sinkConfiguration);
    BOOST_TEST(other.level->getRuntime() == &second);
    const auto result = compileSources({{{"log.configuration", {"configuration.nomad", getLogBindingSource()}}}, {}},
        *firstCompiler, CompilationTarget::Analysis);
    BOOST_REQUIRE(result.succeeded());
}

BOOST_AUTO_TEST_CASE(actual_generated_log_cpp_constructs_and_reads_and_writes_stored_fields) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileLogBindingSource(runtime);
    VirtualMachine machine(&runtime);
    const auto before = Runtime::getObjectCount();
    {
        auto configuration = log_FileSinkConfiguration::create(machine);
        BOOST_TEST(configuration.getActive());
        BOOST_TEST(configuration.getDirectory() == "logs");
        BOOST_TEST(configuration.getName() == "application");
        BOOST_CHECK(configuration.getLevel() == log_Level::Info);
        BOOST_CHECK(configuration.getRotationMode() == log_FileRotationMode::Size);
        BOOST_TEST(configuration.getRotateAtStartup());
        BOOST_TEST(configuration.getMaxFiles() == 10);
        BOOST_TEST(configuration.getMaxSizeBytes() == 10485760);
        configuration.setActive(false);
        configuration.setDirectory("other");
        configuration.setName(NomadString("embedded\0name", 13));
        configuration.setLevel(log_Level::Warning);
        configuration.setRotationMode(log_FileRotationMode::None);
        configuration.setRotateAtStartup(false);
        configuration.setMaxFiles(4);
        configuration.setMaxSizeBytes(120);
        BOOST_TEST(!configuration.getActive());
        BOOST_TEST(configuration.getDirectory() == "other");
        BOOST_TEST(configuration.getName() == NomadString("embedded\0name", 13));
        BOOST_CHECK(configuration.getLevel() == log_Level::Warning);
        BOOST_CHECK(configuration.getRotationMode() == log_FileRotationMode::None);
        BOOST_TEST(!configuration.getRotateAtStartup());
        BOOST_TEST(configuration.getMaxFiles() == 4);
        BOOST_TEST(configuration.getMaxSizeBytes() == 120);
        auto* object = dynamic_cast<ScriptObject*>(configuration.getObject());
        BOOST_REQUIRE(object != nullptr);
        const auto* nameField = object->getClassType()->getVariable("name");
        BOOST_TEST(object->getField(
            object->getClassType()->getFieldIndex(nameField->getId())
        ).getObjectValue()->getReferenceCount() == 1U);
        const auto* field = object->getClassType()->getVariable("maxFiles");
        BOOST_TEST(object->getField(object->getClassType()->getFieldIndex(field->getId())).getIntegerValue() == 4);
        object->setField(object->getClassType()->getFieldIndex(field->getId()), RuntimeValue(NomadInteger{7}));
        BOOST_TEST(configuration.getMaxFiles() == 7);
        auto sink = log_SinkConfiguration::create(machine);
        BOOST_TEST(sink.getActive());
        BOOST_CHECK(sink.getLevel() == log_Level::Info);
    }
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(handles_retain_receivers_copy_and_move_without_transferring_runtime_ownership) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileLogBindingSource(runtime);
    VirtualMachine machine(&runtime);
    const auto before = Runtime::getObjectCount();
    {
        auto first = log_SinkConfiguration::create(machine);
        BOOST_TEST(first.getObject()->getReferenceCount() == 1U);
        {
            auto copy = first;
            BOOST_TEST(first.getObject()->getReferenceCount() == 2U);
            copy.setActive(false);
            BOOST_TEST(!first.getActive());
            auto moved = std::move(copy);
            BOOST_CHECK_THROW((void)copy.getActive(), NomadException);
            BOOST_TEST(moved.getObject()->getReferenceCount() == 2U);
            auto wrapped = log_SinkConfiguration(machine, first.getObject());
            BOOST_TEST(wrapped.getObject()->getReferenceCount() == 3U);
            wrapped = first;
            moved = std::move(wrapped);
            BOOST_TEST(moved.getObject()->getReferenceCount() == 2U);
        }
        BOOST_TEST(first.getObject()->getReferenceCount() == 1U);
        BOOST_TEST(&first.getRuntime() == &runtime);
    }
    BOOST_TEST(Runtime::getObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(runtime_local_ids_and_wrong_runtime_receiver_and_machine_are_checked) {
    const auto firstOwner = Runtime::create();
    auto& first = *firstOwner;
    const auto secondOwner = Runtime::create();
    auto& second = *secondOwner;
    BOOST_TEST(&first.getScriptBindings() != &second.getScriptBindings());
    BOOST_REQUIRE(second.createEnum("Padding", {{"Value", 1}}).isValid());
    auto secondCompiler = second.createCompiler();
    BOOST_REQUIRE(compileSources({{{"padding", {"padding.nomad",
        "class PaddingClass\nvalue = 1\nend\n"}}}, {}}, *secondCompiler).succeeded());
    compileLogBindingSource(first);
    auto reordered = getLogBindingSource();
    const auto original = NomadString("        active = true\n        level = log.Level.Info");
    const auto position = reordered.find(original);
    BOOST_REQUIRE(position != NomadString::npos);
    reordered.replace(position, original.size(), "        level = log.Level.Info\n        active = true");
    compileLogBindingSource(second, reordered);
    BOOST_CHECK(first.getTypeByName("log.SinkConfiguration")->getId() !=
        second.getTypeByName("log.SinkConfiguration")->getId());
    VirtualMachine firstMachine(&first);
    VirtualMachine secondMachine(&second);
    auto firstObject = log_SinkConfiguration::create(firstMachine);
    auto secondObject = log_SinkConfiguration::create(secondMachine);
    BOOST_TEST(&firstObject.getBinding() == &log_SinkConfiguration::bind(first));
    BOOST_TEST(&secondObject.getBinding() == &log_SinkConfiguration::bind(second));
    BOOST_TEST(&firstObject.getBinding() != &secondObject.getBinding());
    BOOST_CHECK(firstObject.getBinding().getMemberId(0) != secondObject.getBinding().getMemberId(0));
    BOOST_TEST(firstObject.getBinding().getFieldIndex(0, BindingValueKind::Boolean) !=
        secondObject.getBinding().getFieldIndex(0, BindingValueKind::Boolean));
    BOOST_CHECK(firstObject.getLevel() == secondObject.getLevel());
    secondObject.setActive(false);
    secondObject.setLevel(log_Level::Critical);
    BOOST_TEST(firstObject.getActive());
    BOOST_TEST(!secondObject.getActive());
    BOOST_CHECK(secondObject.getLevel() == log_Level::Critical);
    BOOST_CHECK_THROW(log_SinkConfiguration(secondMachine, firstObject.getObject()), NomadException);
    BOOST_TEST(&log_SinkConfiguration::create(secondMachine).getBinding() == &secondObject.getBinding());
    BOOST_CHECK_THROW(log_FileSinkConfiguration(firstMachine, firstObject.getObject()), NomadException);
    BOOST_CHECK_THROW(log_SinkConfiguration(firstMachine, nullptr), NomadException);
    auto* text = NomadStringObject::create("wrong receiver");
    BOOST_CHECK_THROW(log_SinkConfiguration(firstMachine, text), NomadException);
    text->releaseRef();
}

BOOST_AUTO_TEST_CASE(contract_rejects_missing_classes_wrong_field_types_and_enum_mappings) {
    const auto emptyOwner = Runtime::create();
    auto& empty = *emptyOwner;
    BOOST_CHECK_THROW((void)log_SinkConfiguration::bind(empty), NomadException);
    VirtualMachine emptyMachine(&empty);
    BOOST_CHECK_THROW((void)log_SinkConfiguration::create(emptyMachine), NomadException);
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto source = getLogBindingSource();
        const auto position = source.find("active = true");
        BOOST_REQUIRE(position != NomadString::npos);
        source.replace(position, NomadString("active = true").size(), "active = 1");
        compileLogBindingSource(runtime, source);
        VirtualMachine machine(&runtime);
        BOOST_CHECK_THROW((void)log_SinkConfiguration::create(machine), NomadException);
    }
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto source = getLogBindingSource();
        const auto position = source.find("        Debug\n        Info");
        BOOST_REQUIRE(position != NomadString::npos);
        source.replace(position, NomadString("        Debug\n        Info").size(), "        Info\n        Debug");
        compileLogBindingSource(runtime, source);
        VirtualMachine machine(&runtime);
        BOOST_CHECK_THROW((void)log_SinkConfiguration::create(machine), NomadException);
    }
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto source = getLogBindingSource();
        const auto declaration = NomadString("    class SinkConfiguration\n");
        const auto position = source.find(declaration);
        BOOST_REQUIRE(position != NomadString::npos);
        source.insert(position + declaration.size(), "        fun bindingMethod\nreturn 1\nend\n");
        compileLogBindingSource(runtime, source);
        const auto* type = runtime.getTypeByName("log.SinkConfiguration")->asClassType();
        BOOST_TEST(!isScriptBindingClass(*type));
        VirtualMachine machine(&runtime);
        BOOST_CHECK_THROW((void)log_SinkConfiguration::create(machine), NomadException);
    }
}

BOOST_AUTO_TEST_CASE(enum_accessors_round_trip_named_and_unnamed_values_without_validation) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileLogBindingSource(runtime);
    VirtualMachine machine(&runtime);
    auto configuration = log_SinkConfiguration::create(machine);
    auto fileConfiguration = log_FileSinkConfiguration::create(machine);
    for (const auto value : {
        std::numeric_limits<NomadInteger>::min(), NomadInteger{-1}, NomadInteger{0},
        NomadInteger{2}, NomadInteger{999}, std::numeric_limits<NomadInteger>::max()
    }) {
        BOOST_TEST(log_LevelToInteger(log_LevelFromInteger(value)) == value);
        BOOST_TEST(log_FileRotationModeToInteger(log_FileRotationModeFromInteger(value)) == value);
        BOOST_TEST(log_DeliveryModeToInteger(log_DeliveryModeFromInteger(value)) == value);
        configuration.setLevel(value);
        BOOST_TEST(configuration.getLevelAsInteger() == value);
        BOOST_CHECK(configuration.getLevel() == log_LevelFromInteger(value));
        configuration.setLevel(log_LevelFromInteger(value));
        BOOST_TEST(configuration.getLevelAsInteger() == value);
        fileConfiguration.setLevel(value);
        BOOST_TEST(fileConfiguration.getLevelAsInteger() == value);
        BOOST_CHECK(fileConfiguration.getLevel() == log_LevelFromInteger(value));
        fileConfiguration.setLevel(log_LevelFromInteger(value));
        BOOST_TEST(fileConfiguration.getLevelAsInteger() == value);
        fileConfiguration.setRotationMode(value);
        BOOST_TEST(fileConfiguration.getRotationModeAsInteger() == value);
        BOOST_CHECK(fileConfiguration.getRotationMode() == log_FileRotationModeFromInteger(value));
        fileConfiguration.setRotationMode(log_FileRotationModeFromInteger(value));
        BOOST_TEST(fileConfiguration.getRotationModeAsInteger() == value);
    }
    auto* object = dynamic_cast<ScriptObject*>(configuration.getObject());
    const auto* field = object->getClassType()->getVariable("level");
    object->setField(object->getClassType()->getFieldIndex(field->getId()), RuntimeValue(NomadInteger{999}));
    BOOST_TEST(configuration.getLevelAsInteger() == 999);
    BOOST_CHECK(configuration.getLevel() == log_LevelFromInteger(999));
}

BOOST_AUTO_TEST_CASE(normal_class_initializers_run_once_per_construction_not_during_compilation_or_wrapping) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto calls = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction("bindingDefault", [&calls](VirtualMachine* machine) {
        ++calls;
        machine->setBooleanResult(true);
    }, {}, runtime.getBooleanType(), "").isValid());
    auto source = getLogBindingSource();
    const auto position = source.find("active = true");
    BOOST_REQUIRE(position != NomadString::npos);
    source.replace(position, NomadString("active = true").size(), "active = bindingDefault");
    compileLogBindingSource(runtime, source);
    BOOST_TEST(calls == 0);
    VirtualMachine machine(&runtime);
    auto first = log_SinkConfiguration::create(machine);
    BOOST_TEST(calls == 1);
    auto wrapped = log_SinkConfiguration(machine, first.getObject());
    auto copied = wrapped;
    BOOST_TEST(copied.getActive());
    BOOST_TEST(calls == 1);
    auto second = log_SinkConfiguration::create(machine);
    BOOST_TEST(second.getActive());
    BOOST_TEST(calls == 2);
}

BOOST_AUTO_TEST_CASE(reusable_support_checks_access_types_and_float_storage) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& bindings = runtime.getScriptBindings();
    auto compiler = runtime.createCompiler();
    const auto result = compileSources({{{"settings", {"settings.nomad",
        "class Settings\nratio = 1.5\nname = \"hello\"\nend\n"}}}, {}}, *compiler);
    BOOST_REQUIRE(result.succeeded());
    VirtualMachine machine(&runtime);
    const BindingClass contract{"Settings", {{"ratio", "float"}, {"name", "string"}}, {}};
    auto settings = ScriptBindingObject::construct(bindings, machine, contract);
    BOOST_TEST(settings.getFloat(0) == 1.5F);
    settings.setFloat(0, 2.5F);
    BOOST_TEST(settings.getFloat(0) == 2.5F);
    BOOST_CHECK_THROW((void)settings.getInteger(0), NomadException);
    BOOST_CHECK_THROW(settings.setBoolean(1, true), NomadException);
    BOOST_CHECK_THROW(settings.setFloat(2, 3.0F), NomadException);
}

BOOST_AUTO_TEST_CASE(resolved_bindings_are_shared_and_keep_stable_slots_without_freezing_classes) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileLogBindingSource(runtime);
    VirtualMachine machine(&runtime);
    const auto& binding = log_SinkConfiguration::bind(runtime);
    BOOST_TEST(&log_SinkConfiguration::bind(runtime) == &binding);
    const auto activeId = binding.getMemberId(0);
    const auto activeIndex = binding.getFieldIndex(0, BindingValueKind::Boolean);
    auto first = log_SinkConfiguration::create(machine);
    auto second = log_SinkConfiguration::create(machine);
    auto wrapped = log_SinkConfiguration(machine, first.getObject());
    BOOST_TEST(&first.getBinding() == &binding);
    BOOST_TEST(&second.getBinding() == &binding);
    BOOST_TEST(&wrapped.getBinding() == &binding);

    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(
        binding.getClassType()->getId(), "extension", runtime.getIntegerType()
    ).isValid());
    BOOST_TEST(binding.getMemberId(0) == activeId);
    BOOST_TEST(binding.getFieldIndex(0, BindingValueKind::Boolean) == activeIndex);
    for (auto index = 0; index < 10; ++index) {
        first.setActive(index % 2 == 0);
        BOOST_TEST(wrapped.getActive() == (index % 2 == 0));
        BOOST_CHECK(second.getLevel() == log_Level::Info);
    }
    auto wrappedAfterExtension = log_SinkConfiguration(machine, first.getObject());
    BOOST_TEST(&wrappedAfterExtension.getBinding() == &binding);
    BOOST_TEST(wrappedAfterExtension.getActive() == first.getActive());
}

BOOST_AUTO_TEST_CASE(struct_fields_are_rejected_without_poisoning_scalar_binding_contracts) {
    for (const auto* fields : {"", "number = 1\n", "number = 1\ntext = \"value\"\n"}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto& bindings = runtime.getScriptBindings();
        auto compiler = runtime.createCompiler();
        const auto source = NomadString{"struct Value\n"} + fields +
            "end\nclass Settings\nvalue = new Value\nend\nclass ScalarSettings\ncount = 3\nend\n";
        const auto result = compileSources({{{"settings", {"settings.nomad", source}}}, {}}, *compiler);
        BOOST_REQUIRE(result.succeeded());
        const BindingClass unsupported{"Settings", {{"value", "Value"}}, {}};
        BOOST_CHECK_EXCEPTION(
            (void)bindings.getClassBinding(unsupported),
            NomadException,
            [](const NomadException& exception) {
                return NomadString{exception.what()}.find("unsupported field type for 'value'") != NomadString::npos;
            }
        );
        VirtualMachine machine(&runtime);
        const BindingClass supported{"ScalarSettings", {{"count", "int"}}, {}};
        auto settings = ScriptBindingObject::construct(bindings, machine, supported);
        BOOST_TEST(settings.getInteger(0) == 3);
        settings.setInteger(0, 7);
        BOOST_TEST(settings.getInteger(0) == 7);
        BOOST_TEST(&settings.getBinding() == &bindings.getClassBinding(supported));
    }
}

BOOST_AUTO_TEST_CASE(helper_owns_contract_snapshots_and_failed_bindings_do_not_poison_the_cache) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& bindings = runtime.getScriptBindings();
    BOOST_TEST(&bindings.getRuntime() == &runtime);
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources({{{"settings", {"settings.nomad",
        "class Settings\ncount = 3\nend\n"}}}, {}}, *compiler).succeeded());
    const auto& binding = bindings.getClassBinding(BindingClass{"Settings", {{"count", "int"}}, {}});
    const BindingClass sameContract{"Settings", {{"count", "int"}}, {}};
    BOOST_TEST(&bindings.getClassBinding(sameContract) == &binding);
    BOOST_CHECK_THROW((void)bindings.getClassBinding(
        BindingClass{"Settings", {{"count", "bool"}}, {}}
    ), NomadException);
    BOOST_TEST(&bindings.getClassBinding(sameContract) == &binding);
    VirtualMachine machine(&runtime);
    auto settings = ScriptBindingObject::construct(binding, machine);
    BOOST_TEST(settings.getInteger(0) == 3);
    settings.setInteger(0, 7);
    BOOST_TEST(settings.getInteger(0) == 7);
}

BOOST_AUTO_TEST_CASE(runtime_owns_one_cache_shared_by_host_scopes_and_virtual_machines) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& bindings = runtime.getScriptBindings();
    compileLogBindingSource(runtime);
    VirtualMachine machine(&runtime);
    const auto& binding = log_SinkConfiguration::bind(runtime);
    auto settings = log_SinkConfiguration::create(machine);
    {
        VirtualMachine otherMachine(&runtime);
        const auto& otherBinding = log_SinkConfiguration::bind(*otherMachine.getRuntime());
        BOOST_TEST(&otherBinding == &binding);
        BOOST_TEST(&otherMachine.getRuntime()->getScriptBindings() == &bindings);
        BOOST_TEST(&otherBinding.getRuntime() == &runtime);
        auto otherSettings = log_SinkConfiguration::create(otherMachine);
        otherSettings.setActive(false);
        BOOST_TEST(settings.getActive());
        BOOST_TEST(!otherSettings.getActive());
        auto fileSettings = log_FileSinkConfiguration::create(otherMachine);
        BOOST_TEST(fileSettings.getDirectory() == "logs");
        BOOST_TEST(&log_SinkConfiguration::bind(runtime) == &otherBinding);
        BOOST_TEST(!otherSettings.getActive());
    }
    BOOST_TEST(&log_SinkConfiguration::bind(runtime) == &binding);
    settings.setActive(false);
    BOOST_TEST(!settings.getActive());
    {
        auto wrapped = log_SinkConfiguration(machine, settings.getObject());
        wrapped.setActive(true);
    }
    BOOST_TEST(settings.getActive());
}

BOOST_AUTO_TEST_CASE(game_type_bindings_construct_resources_without_a_game_or_binding_vm) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileSystemFunctions(runtime);
    generated::game::registerImageType<::nomad::Texture>(runtime);
    generated::game::registerPhysicsWorldType<::nomad::PhysicsWorld>(runtime);
    generated::game::registerPhysicsBodyType<::nomad::PhysicsBody>(runtime);
    generated::game::registerFontType<::nomad::FontObject>(runtime);
    generated::game::registerAudioType<::nomad::AudioObject>(runtime);
    auto compiler = runtime.createCompiler();
    const auto sources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    const auto compilation = compileSources(sources, *compiler);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    bindGameTypes(runtime);
    BOOST_CHECK_NO_THROW(runtime.initializeScripts());
    VirtualMachine machine(&runtime);
    const auto* type = runtime.getTypeByName("PhysicsWorld")->asClassType();
    BOOST_REQUIRE(dynamic_cast<const PhysicsWorldType*>(type) != nullptr);
    const auto objectsBefore = Runtime::getObjectCount();
    for (const auto invalid : {
        std::numeric_limits<NomadFloat>::quiet_NaN(),
        std::numeric_limits<NomadFloat>::infinity()
    }) {
        BOOST_CHECK_THROW((void)generated::game::PhysicsWorld::create(machine, invalid, 0.0f), NomadException);
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }

    const auto* bodyType = runtime.getTypeByName("PhysicsBody")->asClassType();
    BOOST_REQUIRE(dynamic_cast<const PhysicsBodyType*>(bodyType) != nullptr);
    {
        const auto fabricated = NomadObjectRef::adopt(new NomadObject);
        const generated::game::PhysicsWorld invalidWorld(machine, fabricated.get());
        BOOST_CHECK_THROW(
            (void)generated::game::PhysicsBody::create(machine, invalidWorld, generated::game::body::dynamic),
            NomadException
        );
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    auto world = generated::game::PhysicsWorld::create(machine, 0.0f, 0.0f);
    BOOST_TEST(world.getObject()->getReferenceCount() == 1U);
    const auto objectsWithWorld = Runtime::getObjectCount();
    BOOST_CHECK_THROW(
        (void)generated::game::PhysicsBody::create(machine, world, generated::game::bodyFromInteger(0)),
        NomadException
    );
    BOOST_TEST(Runtime::getObjectCount() == objectsWithWorld);
    BOOST_TEST(world.getObject()->getReferenceCount() == 1U);
    auto body = generated::game::PhysicsBody::create(machine, world, generated::game::body::dynamic);
    BOOST_TEST(body.getObject()->getReferenceCount() == 1U);
    BOOST_TEST(world.getObject()->getReferenceCount() == 2U);
    const auto circleToken = body.invokeAddCircle(
        machine,
        generated::game::PointF::create(machine, -1.0f, 2.0f),
        3.0f,
        4,
        -1,
        false
    );
    const auto rectangleToken = body.invokeAddRectangle(
        machine,
        generated::game::RectangleF::create(machine, 2.0f, 3.0f, 4.0f, 6.0f),
        8,
        2,
        true
    );
    const auto circleId = getPhysicsShapeId(circleToken);
    const auto rectangleId = getPhysicsShapeId(rectangleToken);
    const auto circle = b2Shape_GetCircle(circleId);
    const auto rectangle = b2Shape_GetPolygon(rectangleId);
    BOOST_TEST(circle.center.x == -1.0f);
    BOOST_TEST(circle.center.y == 2.0f);
    BOOST_TEST(circle.radius == 3.0f);
    BOOST_TEST(rectangle.centroid.x == 4.0f);
    BOOST_TEST(rectangle.centroid.y == 6.0f);
    BOOST_TEST(b2Shape_GetFilter(circleId).categoryBits == 4U);
    BOOST_TEST(b2Shape_GetFilter(rectangleId).maskBits == 2U);
    BOOST_TEST(!b2Shape_IsSensor(circleId));
    BOOST_TEST(b2Shape_IsSensor(rectangleId));
    body.invokeSetContactEvents(machine, circleToken, true);
    BOOST_TEST(b2Shape_AreContactEventsEnabled(circleId));
    BOOST_CHECK_THROW(body.invokeSetContactEvents(machine, 0, true), NomadException);
    body.invokeSetTransform(machine, 0.0f, -2.0f, 0.25f);
    const auto expectedAngle = b2Rot_GetAngle(b2MakeRot(0.25f));
    BOOST_TEST(body.getAngle(machine) == expectedAngle, boost::test_tools::tolerance(0.0001f));
    body.invokeSetVelocity(machine, 2.0f, 0.0f);
    world.invokeStep(machine, 0.5f);
    BOOST_TEST(body.getX(machine) == 1.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(body.getY(machine) == -2.0f, boost::test_tools::tolerance(0.001f));
    body.invokeDestroy(machine);
    BOOST_TEST(!body.getValid(machine));
    BOOST_TEST(!b2Shape_IsValid(circleId));
    BOOST_TEST(!b2Shape_IsValid(rectangleId));
    BOOST_TEST(world.getObject()->getReferenceCount() == 1U);
    BOOST_CHECK_NO_THROW(body.invokeDestroy(machine));
    world.invokeDestroy(machine);
    BOOST_CHECK_THROW(
        (void)generated::game::PhysicsBody::create(machine, world, generated::game::body::dynamic),
        NomadException
    );
}

BOOST_AUTO_TEST_CASE(source_image_references_share_native_identity_and_survive_game_shutdown) {
    const TestDirectory directory("nomad_source_texture_reference");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileSystemFunctions(runtime);
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    auto game = Game::createHeadless(&runtime, options);
    BOOST_TEST(runtime.getTypeManager().hasNativeClassFactory("Image"));
    BOOST_TEST(runtime.getTypeByName("Image") == nullptr);
    BOOST_TEST(!runtime.getTypeManager().hasNativeClassFactory("Texture"));
    auto compiler = runtime.createCompiler();
    auto sources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    sources.sources.push_back({"observeTexture", {"observe-texture.nomad", R"nomad(
fun keepTexture value:Image
    return value
end

fun checkTexture value:Image expectedValid:bool
    assert value.name == "source-texture"
    assert value.width == 3
    assert value.height == 5
    assert value.valid == expectedValid
end
)nomad"}});
    const auto compilation = compileSources(sources, *compiler);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    bindGameTypes(runtime);
    const auto* type = runtime.getTypeByName("Image")->asClassType();
    BOOST_TEST(runtime.getTypeByName("Texture") == nullptr);
    BOOST_REQUIRE(dynamic_cast<const TextureType*>(type) != nullptr);
    BOOST_TEST(type->getConstructors().empty());
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    game->setVirtualMachine(machine);
    auto native = game->getResources()->getTextures()->createTexture("source-texture", 3, 5);
    generated::game::Image texture(machine, native.get());
    const Interpreter interpreter(machine);
    const auto value = texture.toValue(machine);
    const auto retained = interpreter.runFunction(
        runtime.getScriptFunctionId("keepTexture"),
        {&value, 1}
    );
    BOOST_TEST(retained.getValue().getObjectValue() == native.get());
    BOOST_TEST(texture.getName(machine) == "source-texture");
    BOOST_TEST(texture.getWidth(machine) == 3);
    BOOST_TEST(texture.getHeight(machine) == 5);
    BOOST_TEST(texture.getValid(machine));
    {
        const InterpreterValue expected(runtime.getBooleanType(), RuntimeValue{true});
        const std::array arguments{value, expected};
        BOOST_CHECK_NO_THROW((void)interpreter.runFunction(
            runtime.getScriptFunctionId("checkTexture"),
            arguments
        ));
    }

    VirtualMachine otherMachine(&runtime);
    const generated::game::Image alias(otherMachine, retained.getValue().getObjectValue());
    native.reset();
    game.reset();
    BOOST_TEST(!texture.getValid(machine));
    BOOST_TEST(!alias.getValid(otherMachine));
    BOOST_TEST(alias.getName(otherMachine) == "source-texture");
    BOOST_TEST(alias.getWidth(otherMachine) == 3);
    BOOST_TEST(alias.getHeight(otherMachine) == 5);
    {
        const InterpreterValue expected(runtime.getBooleanType(), RuntimeValue{false});
        const std::array arguments{retained, expected};
        BOOST_CHECK_NO_THROW((void)interpreter.runFunction(
            runtime.getScriptFunctionId("checkTexture"),
            arguments
        ));
    }

    const auto fabricated = NomadObjectRef::adopt(new NomadObject);
    const generated::game::Image invalid(machine, fabricated.get());
    BOOST_CHECK_EXCEPTION(
        (void)invalid.getValid(machine),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("incompatible native receiver for Image") != NomadStringView::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(inline_geometry_values_share_adapters_but_own_independent_slot_arrays) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileGameGeometry(runtime);
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    const auto& pointAdapter = generated::game::PointF::bind(runtime);
    const auto& rectangleAdapter = generated::game::RectangleF::bind(runtime);
    BOOST_TEST(&generated::game::PointF::bind(runtime) == &pointAdapter);
    BOOST_TEST(&generated::game::RectangleF::bind(runtime) == &rectangleAdapter);
    auto origin = generated::game::PointF::create(machine);
    BOOST_TEST(origin.getX() == 0.0f);
    BOOST_TEST(origin.getY() == 0.0f);
    auto point = generated::game::PointF::create(machine, 2.0f, -3.0f);
    point.invokeMove(machine, 4.0f, 5.0f);
    BOOST_TEST(point.getX() == 6.0f);
    BOOST_TEST(point.getY() == 2.0f);
    InterpreterStorage live(point.toValue(machine).getType(), point.getStorage());
    generated::game::PointF first(machine, live.getStorage());
    generated::game::PointF alias = first;
    first.setX(30.0f);
    alias.invokeMove(machine, -2.0f, 3.0f);
    BOOST_TEST(first.getX() == 30.0f);
    BOOST_TEST(first.getY() == 2.0f);
    BOOST_TEST(alias.getX() == 4.0f);
    BOOST_TEST(alias.getY() == 5.0f);
    BOOST_TEST(point.getX() == 6.0f);
    BOOST_TEST(live.getStorage()[0].getFloatValue() == 6.0f);
    generated::game::PointF snapshot(machine, first.toValue(machine));
    snapshot.setY(-10.0f);
    BOOST_TEST(alias.getY() == 5.0f);
    const auto* address = snapshot.getStorage().data();
    auto moved = std::move(snapshot);
    BOOST_TEST(moved.getStorage().data() != address);
    BOOST_TEST(moved.getY() == -10.0f);
    BOOST_TEST(snapshot.getY() == -10.0f);
    BOOST_TEST(moved.getReference() == moved.getStorage().data());

    std::optional<generated::game::PointF> retainedSize;
    {
        auto rectangle = generated::game::RectangleF::create(machine, -4.0f, 2.0f, 8.0f, 6.0f);
        rectangle.invokeMove(machine, 3.0f, -5.0f);
        BOOST_TEST(rectangle.getLeft(machine) == -1.0f);
        BOOST_TEST(rectangle.getTop(machine) == -3.0f);
        BOOST_TEST(rectangle.getRight(machine) == 7.0f);
        BOOST_TEST(rectangle.getBottom(machine) == 3.0f);
        auto corner = rectangle.getTopLeft(machine);
        BOOST_TEST(corner.getX() == -1.0f);
        BOOST_TEST(corner.getY() == -3.0f);
        corner.setX(200.0f);
        BOOST_TEST(rectangle.getX() == -1.0f);
        retainedSize.emplace(rectangle.getSize(machine));
        rectangle.setWidth(-8.0f);
        rectangle.setHeight(0.0f);
        BOOST_TEST(rectangle.getRight(machine) == -9.0f);
        BOOST_TEST(rectangle.getBottom(machine) == -3.0f);
        BOOST_TEST(retainedSize->getX() == 8.0f);
        BOOST_TEST(retainedSize->getY() == 6.0f);
    }

    BOOST_TEST(retainedSize->getX() == 8.0f);
    auto empty = generated::game::RectangleF::create(machine);
    BOOST_TEST(empty.getRight(machine) == 0.0f);
    BOOST_TEST(empty.getBottom(machine) == 0.0f);
}

BOOST_AUTO_TEST_CASE(integer_geometry_bindings_preserve_full_width_values_and_typed_snapshots) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileGameGeometry(runtime);
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    constexpr NomadInteger coordinate = 16777217;
    auto point = generated::game::Point::create(machine, coordinate, NomadInteger{-3});
    BOOST_TEST(point.toValue(machine).getType()->getTypeName() == "Point");
    point.invokeMove(machine, NomadInteger{2}, NomadInteger{4});
    BOOST_TEST(point.getX() == 16777219);
    BOOST_TEST(point.getY() == 1);
    auto rectangle = generated::game::Rectangle::create(
        machine,
        coordinate,
        NomadInteger{-7},
        NomadInteger{5},
        NomadInteger{-2}
    );
    BOOST_TEST(rectangle.getRight(machine) == 16777222);
    BOOST_TEST(rectangle.getBottom(machine) == -9);
    auto corner = rectangle.getTopLeft(machine);
    BOOST_TEST(corner.toValue(machine).getType()->getTypeName() == "Point");
    BOOST_TEST(corner.getX() == coordinate);
    corner.setX(0);
    BOOST_TEST(rectangle.getX() == coordinate);
    auto size = rectangle.getSize(machine);
    BOOST_TEST(size.getX() == 5);
    BOOST_TEST(size.getY() == -2);
    rectangle.setWidth(9);
    BOOST_TEST(size.getX() == 5);
    BOOST_TEST(rectangle.getRight(machine) == 16777226);
    auto fractional = generated::game::PointF::create(machine, 1.25f, -2.75f);
    fractional.invokeMove(machine, 0.5f, 0.25f);
    BOOST_TEST(fractional.getX() == 1.75f);
    BOOST_TEST(fractional.getY() == -2.5f);
    BOOST_TEST(fractional.toValue(machine).getType()->getTypeName() == "PointF");
}

BOOST_AUTO_TEST_CASE(inline_geometry_executes_nomad_properties_without_duplicate_cpp_behavior) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto sources = loadGameGeometrySources();
    for (auto& script : sources.sources) {
        if (script.scriptName == "$game.rectangleF") {
            const auto right = script.source.text.find("prop right this.x + this.width");
            BOOST_REQUIRE(right != NomadString::npos);
            script.source.text.replace(right, NomadString("prop right this.x + this.width").size(),
                "prop right this.x + this.width + 11.0");
        }
    }

    auto compiler = runtime.createCompiler();
    const auto result = compileSources(sources, *compiler);
    BOOST_REQUIRE(result.succeeded());
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    const auto objectsBefore = Runtime::getObjectCount();
    {
        auto rectangle = generated::game::RectangleF::create(machine, 2.0f, 3.0f, 5.0f, 7.0f);
        BOOST_TEST(rectangle.getX() == 2.0f);
        BOOST_TEST(rectangle.getRight(machine) == 18.0f);
        rectangle.setX(10.0f);
        rectangle.invokeMove(machine, -1.0f, 4.0f);
        BOOST_TEST(rectangle.getRight(machine) == 25.0f);
        auto size = rectangle.getSize(machine);
        BOOST_TEST(size.getX() == 5.0f);
        BOOST_TEST(size.getY() == 7.0f);
        size.invokeMove(machine, 2.0f, -4.0f);
        BOOST_TEST(size.getX() == 7.0f);
        BOOST_TEST(rectangle.getWidth() == 5.0f);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(type_adapter_cache_reuses_legacy_bindings_and_rejects_inexact_contracts) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& bindings = runtime.getScriptBindings();
    compileLogBindingSource(runtime);
    const auto& legacy = log_SinkConfiguration::bind(runtime);
    BOOST_TEST(&bindings.getTypeAdapter(legacy.getTypeContract()) == static_cast<const TypeAdapter*>(&legacy));
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources({{{"adapted", {"adapted.nomad",
        "class Adapted\nnumber = 0.0\ninit value:float\nthis.number = value\nend\n"
        "prop doubled this.number * 2.0\n"
        "fun add value:float\nthis.number = this.number + value\nreturn this.number\nend\nend"}}}, {}},
        *compiler).succeeded());
    const BindingType contract{
        "Adapted", BindingTypeKind::Class,
        {{"number", "float"}}, {{"doubled", "float"}},
        {{"add", {"float"}, "float"}}, {{"float"}}
    };
    const auto& adapter = bindings.getTypeAdapter(contract);
    auto changed = contract;
    changed.methods[0].parameters = {"int"};
    BOOST_CHECK_THROW((void)bindings.getTypeAdapter(changed), NomadException);
    changed = contract;
    changed.constructors = {{"int"}};
    BOOST_CHECK_THROW((void)bindings.getTypeAdapter(changed), NomadException);
    changed = contract;
    changed.properties[0].writable = true;
    BOOST_CHECK_THROW((void)bindings.getTypeAdapter(changed), NomadException);
    changed = contract;
    changed.fields[0].name = "doubled";
    BOOST_CHECK_THROW((void)bindings.getTypeAdapter(changed), NomadException);
    BOOST_TEST(&bindings.getTypeAdapter(contract) == &adapter);

    const auto otherRuntimeOwner = Runtime::create();
    auto& otherRuntime = *otherRuntimeOwner;
    compileGameGeometry(otherRuntime);
    compileGameGeometry(runtime);
    VirtualMachine machine(&runtime);
    VirtualMachine otherMachine(&otherRuntime);
    BOOST_TEST(&generated::game::PointF::bind(runtime) != &generated::game::PointF::bind(otherRuntime));
    auto point = generated::game::PointF::create(machine);
    BOOST_CHECK_THROW((void)generated::game::PointF(otherMachine, point.toValue(machine)), NomadException);
    auto rectangle = generated::game::RectangleF::create(machine);
    InterpreterStorage wrong(rectangle.toValue(machine).getType(), rectangle.getStorage());
    BOOST_CHECK_THROW(generated::game::PointF(machine, wrong.getStorage()), NomadException);
}

BOOST_AUTO_TEST_CASE(object_wrappers_support_script_and_native_receivers_without_shadow_fields) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources({{{"objects", {"objects.nomad",
        "class Counter\nnumber = 0\ninit value:int\nthis.number = value\nend\n"
        "prop doubled this.number * 2\nprivate set this.number = value / 2\n"
        "fun add value:int\nthis.number = this.number + value\nreturn this.number\nend\n"
        "fun add value:string\nreturn value\nend\nfun answer\nreturn 42\nend\nend\n"
        "class Other\nend"}}}, {}}, *compiler).succeeded());
    runtime.initializeScripts();
    auto& bindings = runtime.getScriptBindings();
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    const BindingType contract{
        "Counter", BindingTypeKind::Class, {{"number", "int"}},
        {{"doubled", "int", true, true}},
        {{"add", {"int"}, "int"}, {"answer", {}, "int"}}, {{"int"}}
    };
    const auto& adapter = bindings.getTypeAdapter(contract);
    const InterpreterValue initial(runtime.getIntegerType(), RuntimeValue{NomadInteger{7}});
    auto counter = ObjectTypeWrapper::create(adapter, interpreter, 0, {&initial, 1});
    ObjectTypeWrapper alias(adapter, counter.getObject());
    BOOST_TEST(alias.getPropertyValue(adapter, interpreter, 0).getValue().getIntegerValue() == 14);
    const InterpreterValue doubled(runtime.getIntegerType(), RuntimeValue{NomadInteger{30}});
    alias.setPropertyValue(adapter, interpreter, 0, doubled);
    BOOST_TEST(counter.getVariableValue(adapter, 0).getValue().getIntegerValue() == 15);
    const InterpreterValue delta(runtime.getIntegerType(), RuntimeValue{NomadInteger{3}});
    BOOST_TEST(counter.callMethod(adapter, interpreter, 0, {&delta, 1}).getValue().getIntegerValue() == 18);
    BOOST_TEST(alias.callMethod(adapter, interpreter, 1).getValue().getIntegerValue() == 42);
    const auto otherId = runtime.resolveConstructor(runtime.getTypeByName("Other"), {}).id;
    const auto other = interpreter.construct(otherId, {});
    BOOST_CHECK_THROW(ObjectTypeWrapper(adapter, other.getValue().getObjectValue()), NomadException);
    auto moved = std::move(counter);
    BOOST_TEST(moved.getPropertyValue(adapter, interpreter, 0).getValue().getIntegerValue() == 36);
    BOOST_CHECK_THROW((void)counter.getObject(), NomadException);

    class NativeCounter final : public NomadObject {
    public:
        NomadInteger number = 4;
    };
    const auto nativeTypeId = runtime.registerClass("NativeCounter", ClassMode::Closed);
    BOOST_REQUIRE(nativeTypeId.isValid());
    BOOST_REQUIRE(runtime.registerNativeClassProperty(nativeTypeId, {
        .valueType = runtime.getIntegerType(),
        .name = "number",
        .getter = [](VirtualMachine* active, RuntimeValue& value) {
            value.setIntegerValue(active->getThisAs<NativeCounter>()->number);
        },
        .setter = [](VirtualMachine* active, const RuntimeValue& value) {
            active->getThisAs<NativeCounter>()->number = value.getIntegerValue();
        }
    }).isValid());
    BOOST_REQUIRE(runtime.registerNativeClassMethod(nativeTypeId, {
        .name = "add",
        .parameters = {{runtime.getIntegerType()->getId(), "value", ""}},
        .returnTypeId = runtime.getIntegerType()->getId(),
        .function = [](VirtualMachine* active) {
            auto* object = active->getThisAs<NativeCounter>();
            object->number += active->getIntegerParameter(0);
            active->setIntegerResult(object->number);
        }
    }).isValid());
    const BindingType nativeContract{
        "NativeCounter", BindingTypeKind::Class, {},
        {{"number", "int", true, true}}, {{"add", {"int"}, "int"}}, {}
    };
    auto object = std::unique_ptr<NativeCounter, decltype(&nomad::releaseRef)>(
        new NativeCounter, nomad::releaseRef
    );
    const auto& nativeAdapter = bindings.getTypeAdapter(nativeContract);
    ObjectTypeWrapper native(nativeAdapter, object.get());
    native.setPropertyValue(nativeAdapter, interpreter, 0, initial);
    BOOST_TEST(native.callMethod(nativeAdapter, interpreter, 0, {&delta, 1}).getValue().getIntegerValue() == 10);
    BOOST_TEST(native.getPropertyValue(nativeAdapter, interpreter, 0).getValue().getIntegerValue() == 10);
    BOOST_TEST(object->number == 10);
}

BOOST_AUTO_TEST_CASE(object_wrappers_assign_multislot_fields_with_owned_values) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources({{{"fields", {"fields.nomad",
        "struct Payload\nname = \"initial\"\nnumber = 3\nend\n"
        "class Container\nprivate payload = new Payload\nend\n"
        "fun replacement\npayload = new Payload\n"
        "payload.name = \"changed\"\npayload.number = 42\nreturn payload\nend"}}}, {}},
        *compiler).succeeded());
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    const BindingType contract{
        "Container", BindingTypeKind::Class, {{"payload", "Payload"}}, {}, {}, {{}}
    };
    const auto& adapter = runtime.getScriptBindings().getTypeAdapter(contract);
    auto container = ObjectTypeWrapper::create(adapter, interpreter, 0);
    const auto original = container.getVariableValue(adapter, 0);
    const auto replacement = interpreter.runFunction(runtime.getScriptFunctionId("replacement"), {});
    container.setVariableValue(adapter, 0, replacement);
    const auto changed = container.getVariableValue(adapter, 0);
    BOOST_TEST(changed.getStorage()[0].getStringValue() == "changed");
    BOOST_TEST(changed.getStorage()[1].getIntegerValue() == 42);
    BOOST_TEST(original.getStorage()[0].getStringValue() == "initial");
    BOOST_TEST(original.getStorage()[1].getIntegerValue() == 3);
    container.setVariableValue(adapter, 0, original);
    BOOST_TEST(container.getVariableValue(adapter, 0).getStorage()[0].getStringValue() == "initial");
    BOOST_TEST(changed.getStorage()[0].getStringValue() == "changed");
}

BOOST_AUTO_TEST_CASE(struct_wrappers_preserve_accessor_setters_and_empty_value_storage) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto compiler = runtime.createCompiler();
    BOOST_REQUIRE(compileSources({{{"values", {"values.nomad",
        "struct State\nname = \"initial\"\nnumber = 3\n"
        "prop label this.name\nset this.name = value\nend\n"
        "struct Empty\nprop answer 42\nend"}}}, {}}, *compiler).succeeded());
    runtime.initializeScripts();
    auto& bindings = runtime.getScriptBindings();
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    const BindingType stateContract{
        "State", BindingTypeKind::Struct, {{"name", "string"}, {"number", "int"}},
        {{"label", "string", true, true}}, {}, {{}}
    };
    auto state = StructTypeWrapper::create(bindings.getTypeAdapter(stateContract), interpreter, 0);
    RuntimeValue textValue;
    const RuntimeValueGuard textGuard(*runtime.getStringType(), &textValue);
    textValue.setStringValue("changed");
    const InterpreterValue text(runtime.getStringType(), textValue);
    state.setPropertyValue(0, text);
    BOOST_TEST(state.getVariableValue(0).getValue().getStringValue() == "changed");
    const InterpreterValue number(runtime.getIntegerType(), RuntimeValue{NomadInteger{21}});
    state.setVariableValue(1, number);
    BOOST_TEST(state.getVariableValue(1).getValue().getIntegerValue() == 21);
    BOOST_CHECK_THROW(state.setVariableValue(0, number), NomadException);
    const BindingType emptyContract{
        "Empty", BindingTypeKind::Struct, {}, {{"answer", "int"}}, {}, {{}}
    };
    auto empty = StructTypeWrapper::create(bindings.getTypeAdapter(emptyContract), interpreter, 0);
    BOOST_TEST(empty.getStorage().empty());
    BOOST_TEST(empty.getPropertyValue(0).getValue().getIntegerValue() == 42);
}

BOOST_AUTO_TEST_SUITE_END()
