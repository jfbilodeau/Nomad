// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/BindingGenerator.hpp>

#include <nomad/system/Path.hpp>
#include <nomad/system/ProjectSession.hpp>

#include <BindingTestFixture.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <utility>

using namespace nomad;
using namespace nomad::test;

BOOST_AUTO_TEST_SUITE(binding_generator)

BOOST_AUTO_TEST_CASE(core_foreign_string_interface_generates_direct_native_registration_and_member_calls) {
    const BindingTestFixture fixture;
    fixture.write("module.toml", "schema = 1\n[module]\nname = 'core'\n");
    fixture.setScript(
        "foreign class string\nforeign prop length:int\n"
        "foreign prop [index:int]:int\n"
        "foreign fun startsWith text:string return bool\n"
        "foreign fun toUpper return string\nend\n"
    );
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.types.size() == 1U);
    BOOST_TEST(model.types.front().name == "string");
    BOOST_TEST(model.types.front().nativeBacked);
    BOOST_TEST(model.types.front().constructors.empty());
    BOOST_REQUIRE(model.types.front().foreignProperties.size() == 1U);
    BOOST_TEST(model.types.front().foreignProperties.front().name == "length");
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("class string final") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("class stringForeignImplementation") == NomadString::npos);
    BOOST_TEST(outputs[0].content.find("concept StringImplementation") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("void registerStringType(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("typename Native::TypeDescriptor") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("void bindStringMembers(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("receiver->getLength(*machine)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("receiver->getIndexedValue(*machine, indexArgument)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("receiver->startsWith(*machine, textArgument)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("receiver->toUpper(*machine)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("machine->setStringResult(returnValue)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find(
        "nomad::NomadBoolean (Native::*)(nomad::VirtualMachine&, const nomad::NomadString&)>"
        "(&Native::startsWith)"
    ) != NomadString::npos);
    BOOST_TEST(outputs[0].content.find(
        "nomad::NomadBoolean (Native::*)(nomad::VirtualMachine&, const nomad::NomadString&) const>"
        "(&Native::startsWith)"
    ) != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("getLength(") != NomadString::npos);
    BOOST_TEST(outputs[3].content.find("stringForeignImplementation") == NomadString::npos);
    BOOST_TEST(outputs[3].content.find("#if !defined(NOMAD_EMBEDDED_BINDINGS)") != NomadString::npos);
    (void)generateModuleBindings(fixture.getOptions());
    BOOST_TEST(generateModuleBindings(fixture.getOptions()).fresh);
}

BOOST_AUTO_TEST_CASE(direct_native_constructor_bindings_require_exact_static_factories) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "foreign class NativeCounter\n"
        "foreign init\nforeign init value:int label:string\nend\n"
    );
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.types.size() == 1U);
    BOOST_TEST(model.types.front().nativeBacked);
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find(
        "static_cast<Native* (*)(nomad::VirtualMachine&)>(&Native::create)"
    ) != NomadString::npos);
    BOOST_TEST(outputs[0].content.find(
        "static_cast<Native* (*)(nomad::VirtualMachine&, nomad::NomadInteger, "
        "const nomad::NomadString&)>(&Native::create)"
    ) != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("runtime.bindNativeConstructor(id,") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("factory(*machine, valueArgument, labelArgument)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("constructor returned a null object") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("NativeCounterForeignImplementation") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(memberless_foreign_classes_generate_native_metadata_without_constructors) {
    const BindingTestFixture fixture;
    fixture.setScript("foreign class NativeHandle\nend\n");
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.types.size() == 1U);
    BOOST_TEST(model.types.front().nativeBacked);
    BOOST_TEST(model.types.front().declaresNativeType);
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("concept NativeHandleImplementation") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("void registerNativeHandleType(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("(void)NativeHandleForeignBindings::bind(runtime)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("&Native::create") == NomadString::npos);
    BOOST_TEST(outputs[0].content.find("requires {\n    };") == NomadString::npos);
    (void)generateModuleBindings(fixture.getOptions());
    BOOST_TEST(generateModuleBindings(fixture.getOptions()).fresh);
}

BOOST_AUTO_TEST_CASE(hub_singletons_own_native_implementations_and_generate_direct_calls) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "open hub sample\n"
        "foreign prop value:int set\n"
        "foreign fun increment amount:int return int\nend\n"
    );
    const auto outputs = renderModuleBindings(analyzeModuleBindings(fixture.getOptions()));
    BOOST_TEST(outputs[0].content.find("class SampleHubInstance final : public nomad::Hub") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("concept SampleHubImplementation") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("std::unique_ptr<Native> m_native") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("static SampleHubInstance& registerInstance(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("runtime.registerHub(std::move(instance))") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("nomad::Hub(\"sample\", nomad::HubMode::Opened)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("static_cast<nomad::NomadInteger (Native::*)(nomad::VirtualMachine&) const>") !=
        NomadString::npos);
    BOOST_TEST(outputs[0].content.find("receiver.getValue(*machine)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("receiver.setValue(*machine, valueArgument)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("receiver.increment(*machine, amountArgument)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("virtual nomad::NomadInteger increment(") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(generation_is_deterministic_and_preserves_unchanged_files) {
    const BindingTestFixture fixture;
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.classes.size() == 1U);
    BOOST_TEST(model.module == "test-module");
    const auto first = renderModuleBindings(model);
    const auto second = renderModuleBindings(analyzeModuleBindings(fixture.getOptions()));
    BOOST_REQUIRE(first.size() == 4U);
    BOOST_REQUIRE(second.size() == first.size());
    for (auto index = NomadIndex{0}; index < first.size(); ++index) {
        BOOST_TEST(first[index].path == second[index].path);
        BOOST_TEST(first[index].content == second[index].content);
    }
    BOOST_TEST(first[0].content.find("nomad::generated::test_module") != NomadString::npos);
    BOOST_TEST(first[0].content.find("nomad::NomadFloat getRatio") != NomadString::npos);
    BOOST_TEST(first[0].content.find("public nomad::ScriptBindingObject") != NomadString::npos);
    BOOST_TEST(first[0].content.find("#include <nomad/modules/ScriptBindingObject.hpp>") != NomadString::npos);
    BOOST_TEST(first[0].content.find("bind(nomad::Runtime& runtime)") != NomadString::npos);
    BOOST_TEST(first[0].content.find("static nomad::TypeReference typeReference()") != NomadString::npos);
    BOOST_TEST(first[0].content.find("struct DeferredTypes {\n    const nomad::Type* settings;\n}") != NomadString::npos);
    BOOST_TEST(first[0].content.find("deferTypes(nomad::Compiler& compiler)") != NomadString::npos);
    BOOST_TEST(first[1].content.find("compiler.deferType(Settings::typeReference())") != NomadString::npos);
    BOOST_TEST(first[1].content.find("Settings::typeReference().name") != NomadString::npos);
    BOOST_TEST(first[0].content.find("nomad::ScriptBindings&") == NomadString::npos);
    BOOST_TEST(first[1].content.find("runtime.getScriptBindings().getClassBinding(") != NomadString::npos);
    BOOST_TEST(first[0].content.find("ScriptBindingObject m_binding") == NomadString::npos);
    BOOST_TEST(first[1].content.find("::getObject()") == NomadString::npos);
    BOOST_TEST(first[1].content.find("nomad::ScriptBindingObject::getBoolean(0)") != NomadString::npos);
    BOOST_TEST(first[1].content.find("getBoolean(\"") == NomadString::npos);
    const auto written = generateModuleBindings(fixture.getOptions());
    BOOST_TEST(!written.fresh);
    BOOST_TEST(written.changedFiles.size() == 4U);
    BOOST_TEST(first[3].content.find("NOMAD_MODULE_EXPORT") == NomadString::npos);
    BOOST_TEST(first[3].content.find("getModuleBindings") == NomadString::npos);
    BOOST_TEST(first[3].content.find("void configureBindings(nomad::ModuleContext& context)") != NomadString::npos);
    BOOST_TEST(first[3].content.find("class Bindings final : public nomad::ModuleBindings") != NomadString::npos);
    BOOST_TEST(first[3].content.find("context.tools.setBindings(bindings)") != NomadString::npos);
    BOOST_TEST(first[1].content.find("Settings::bind(runtime)") != NomadString::npos);
    const auto header = fixture.getDirectory() / "generated" / first[0].path;
    const auto timestamp = std::filesystem::last_write_time(header);
    BOOST_TEST(generateModuleBindings(fixture.getOptions()).fresh);
    BOOST_CHECK(std::filesystem::last_write_time(header) == timestamp);
}

BOOST_AUTO_TEST_CASE(check_is_nonmutating_and_detects_missing_and_stale_outputs) {
    const BindingTestFixture fixture;
    auto options = fixture.getOptions();
    options.check = true;
    BOOST_TEST(!generateModuleBindings(options).fresh);
    BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated"));
    options.check = false;
    (void)generateModuleBindings(options);
    const auto source = NomadPath("generated") / "src" / "Bindings.cpp";
    fixture.write(source, "stale");
    std::filesystem::remove(fixture.getDirectory() / "generated" / "nomad-module.cmake");
    options.check = true;
    const auto result = generateModuleBindings(options);
    BOOST_TEST(!result.fresh);
    BOOST_TEST(result.changedFiles.size() == 2U);
    BOOST_TEST(fixture.read(source) == "stale");
    BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated" / "nomad-module.cmake"));
}

BOOST_AUTO_TEST_CASE(type_references_preserve_qualified_names_and_enum_classes) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "hub settings\n"
        "enum Mode\nFirst\nSecond\nend\n"
        "class Configuration\nmode = settings.Mode.Second\nend\n"
        "end\n"
    );
    const auto outputs = renderModuleBindings(analyzeModuleBindings(fixture.getOptions()));
    BOOST_TEST(outputs[0].content.find("enum class settings_Mode : nomad::NomadInteger") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("class settings_ModeBinding final") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find(
        "constexpr nomad::NomadInteger settings_ModeToInteger(settings_Mode value) noexcept"
    ) != NomadString::npos);
    BOOST_TEST(outputs[0].content.find(
        "constexpr settings_Mode settings_ModeFromInteger(nomad::NomadInteger value) noexcept"
    ) != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("nomad::NomadInteger getModeAsInteger() const;") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("void setMode(nomad::NomadInteger value);") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find(
        "::nomad::generated::test_module::settings_ModeFromInteger(getModeAsInteger())"
    ) != NomadString::npos);
    BOOST_TEST(outputs[1].content.find(
        "setMode(::nomad::generated::test_module::settings_ModeToInteger(value))"
    ) != NomadString::npos);
    BOOST_TEST(outputs[1].content.find(
        "nomad::TypeReference settings_ModeBinding::typeReference() {\n    return {\"settings.Mode\"};"
    ) != NomadString::npos);
    BOOST_TEST(outputs[1].content.find(
        "nomad::TypeReference settings_Configuration::typeReference() {\n    return {\"settings.Configuration\"};"
    ) != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("const nomad::Type* settingsMode;") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("const nomad::Type* settingsConfiguration;") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("compiler.deferType(settings_ModeBinding::typeReference())") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("compiler.deferType(settings_Configuration::typeReference())") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(deferred_type_members_omit_the_module_hub_and_preserve_nested_and_dependency_names) {
    const BindingModel model{
        "sample",
        {{"sample.Level", {{"Ready", 1}}}, {"dependency.Mode", {{"Default", 1}}}},
        {{"sample.nested.Settings", {}, {}}}
    };
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("const nomad::Type* level;") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("const nomad::Type* dependencyMode;") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("const nomad::Type* nestedSettings;") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(invalid_scripts_and_unsupported_values_do_not_write_outputs) {
    const BindingTestFixture fixture;
    for (const auto& script : {
        "class Settings\nvalue = unknownIdentifier\nend\n",
        "class Settings\nhandler = fun\nreturn 1\nend\nend\n"
    }) {
        fixture.setScript(script);
        BOOST_CHECK_THROW((void)generateModuleBindings(fixture.getOptions()), NomadException);
        BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated"));
    }
}

BOOST_AUTO_TEST_CASE(compiler_resolves_initializers_without_executing_them) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "fun calculate divisor:int\nreturn 1 / divisor\nend\n"
        "class Settings\nvalue = calculate 0\nend\n"
        "trigger = calculate 0\n"
    );
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.classes.size() == 1U);
    BOOST_REQUIRE(model.classes.front().fields.size() == 1U);
    BOOST_TEST(model.classes.front().fields.front().type == "int");
    BOOST_TEST(!generateModuleBindings(fixture.getOptions()).fresh);
}

BOOST_AUTO_TEST_CASE(struct_declarations_generate_inline_values_without_context_storage) {
    for (const auto* fields : {"", "number = 1\n", "number = 1\ntext = \"value\"\n"}) {
        const BindingTestFixture fixture;
        fixture.setScript(NomadString{"struct Value\n"} + fields +
            "end\nclass Settings\nactive = true\nend\n");
        const auto model = analyzeModuleBindings(fixture.getOptions());
        BOOST_REQUIRE(model.types.size() == 1U);
        BOOST_CHECK(model.types.front().kind == BindingTypeKind::Struct);
        const auto outputs = renderModuleBindings(model);
        BOOST_TEST(outputs[0].content.find("class Value final {") != NomadString::npos);
        BOOST_TEST(outputs[0].content.find("std::span<const nomad::RuntimeValue> storage") != NomadString::npos);
        BOOST_TEST(outputs[0].content.find("std::array<nomad::RuntimeValue, ") != NomadString::npos);
        BOOST_TEST(outputs[0].content.find("const nomad::InterpreterValue& value") != NomadString::npos);
        BOOST_TEST(!generateModuleBindings(fixture.getOptions()).fresh);
    }
}

BOOST_AUTO_TEST_CASE(dependency_struct_fields_generate_only_referenced_wrappers) {
    for (const auto* fields : {"", "number = 1\n", "number = 1\ntext = \"value\"\n"}) {
        const BindingTestFixture fixture;
        fixture.write("module.toml",
            "schema = 1\n[module]\nname = 'test-module'\n[nomad]\nmodules = ['dependency']\n");
        fixture.write(NomadPath("sdk") / "modules" / "dependency" / "module.toml",
            "schema = 1\n[module]\nname = 'dependency'\n");
        fixture.write(NomadPath("sdk") / "modules" / "dependency" / "scripts" / "types.nomad",
            NomadString{"hub dependency\nstruct Value\n"} + fields +
            "end\nstruct Unused\nend\nend\n");
        fixture.setScript("class Settings\nactive = true\nend\n");
        auto options = fixture.getOptions();
        options.sdkDirectory = fixture.getDirectory() / "sdk";
        const auto generated = generateModuleBindings(options);
        BOOST_REQUIRE(!generated.fresh);
        fixture.setScript("class Settings\nvalue = new dependency.Value\nend\n");
        const auto model = analyzeModuleBindings(options);
        BOOST_REQUIRE(model.types.size() == 2U);
        const auto expected = renderModuleBindings(model);
        BOOST_TEST(expected[0].content.find("dependency_Value") != NomadString::npos);
        BOOST_TEST(expected[0].content.find("dependency_Unused") == NomadString::npos);
        BOOST_TEST(!generateModuleBindings(options).fresh);
        for (const auto& output : expected) {
            BOOST_TEST(fixture.read(NomadPath("generated") / output.path) == output.content);
        }
    }
}

BOOST_AUTO_TEST_CASE(source_math_signatures_support_binding_generation_without_loading_native_modules) {
    const BindingTestFixture fixture;
    fixture.write("module.toml",
        "schema = 1\n[module]\nname = 'test-module'\n[nomad]\nmodules = ['system']\n");
    fixture.setScript(
        "class Measurements\n"
        "length = math.hypotenuse 3.0 4.0\n"
        "angle = math.atan2 1.0 0.0\n"
        "roundedDown = math.floor 2.75\n"
        "roundedUp = math.ceiling 2.75\n"
        "power = math.power 2.0 3.0\nend\n"
    );
    auto options = fixture.getOptions();
    options.sdkDirectory = getSdkDirectory();
    const auto model = analyzeModuleBindings(options);
    BOOST_REQUIRE(model.classes.size() == 1U);
    BOOST_TEST(model.classes.front().name == "Measurements");
    BOOST_REQUIRE(model.classes.front().fields.size() == 5U);
    BOOST_TEST(std::ranges::all_of(model.classes.front().fields, [](const BindingField& field) {
        return field.type == "float";
    }));
    BOOST_TEST(!generateModuleBindings(options).fresh);
}

BOOST_AUTO_TEST_CASE(cpp_keywords_flattened_names_and_accessor_collisions_are_rejected) {
    const BindingTestFixture fixture;
    for (const auto& script : {
        "class template\nend\n",
        "class Settings\nactive = true\nActive = false\nend\n",
        "class Settings\nobject = 1\nend\n",
        "class Settings\nbinding = 1\nend\n",
        "class typeReference\nend\n",
        "class DeferredTypes\nend\n",
        "class configureBindings\nend\n",
        "enum deferTypes\nFirst\nend\n",
        "class Settings\nend\nclass settings\nend\n",
        "hub one\nclass Two\nend\nend\nclass oneTwo\nend\n",
        "enum Mode\nFirst\nend\nclass ModeBinding\nend\n",
        "enum Mode\nFirst\nend\nenum ModeBinding\nFirst\nend\n",
        "enum Mode\nFirst\nend\nclass ModeToInteger\nend\n",
        "enum Mode\nFirst\nend\nenum ModeFromInteger\nFirst\nend\n",
        "enum ModeToInteger\nFirst\nend\nenum Mode\nFirst\nend\n",
        "enum Mode\nFirst\nend\nclass Settings\nmode = Mode.First\nmodeAsInteger = 1\nend\n",
        "enum Mode\nFirst\nend\nclass Settings\nMode = Mode.First\nmodeAsInteger = 1\nend\n",
        "enum getModeAsInteger\nFirst\nend\nclass Settings\nmode = getModeAsInteger.First\nend\n",
        "enum getMode\nFirst\nend\nclass Settings\nmodeBinding = 1\nend\n",
        "hub one\nclass Two\nend\nend\nclass one_Two\nend\n"
    }) {
        fixture.setScript(script);
        BOOST_CHECK_THROW((void)generateModuleBindings(fixture.getOptions()), NomadException);
    }
}

BOOST_AUTO_TEST_CASE(enum_member_keywords_are_escaped_without_changing_script_contracts) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "enum Kind\nstatic\ntemplate\ndynamic\nend\n"
        "class Settings\nkind = Kind.static\nend\n"
    );
    const auto outputs = renderModuleBindings(analyzeModuleBindings(fixture.getOptions()));
    BOOST_TEST(outputs[0].content.find("    static_ = 1LL,") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("    template_ = 2LL,") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("    dynamic = 3LL,") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("{\"static\", 1LL}") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("{\"template\", 2LL}") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(escaped_enum_member_collisions_are_rejected_before_writing) {
    const BindingTestFixture fixture;
    for (const auto* values : {"static\nstatic_\n", "static_\nstatic\n"}) {
        fixture.setScript(NomadString{"enum Kind\n"} + values + "end\n");
        BOOST_CHECK_EXCEPTION(
            (void)generateModuleBindings(fixture.getOptions()),
            NomadException,
            [](const NomadException& error) {
                return NomadString{error.what()}.find("C++ enum name collision") != NomadString::npos;
            }
        );
        BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated"));
    }
}

BOOST_AUTO_TEST_CASE(enum_integer_accessor_collisions_are_rejected_in_either_field_order) {
    const BindingEnum enumeration{"Mode", {{"First", 1}}};
    for (const auto& fields : {
        std::vector<BindingField>{{"mode", "Mode"}, {"modeAsInteger", "int"}},
        std::vector<BindingField>{{"modeAsInteger", "int"}, {"mode", "Mode"}}
    }) {
        const BindingModel model{"sample", {enumeration}, {{"Settings", fields, {enumeration}}}};
        BOOST_CHECK_THROW((void)renderModuleBindings(model), NomadException);
    }
}

BOOST_AUTO_TEST_CASE(output_overlap_and_collisions_are_validated_before_writing) {
    const BindingTestFixture fixture;
    auto options = fixture.getOptions();
    for (const auto& directory : {fixture.getDirectory(), fixture.getDirectory() / "scripts",
        fixture.getDirectory() / "scripts" / "generated", fixture.getDirectory().parent_path()}) {
        options.outputDirectory = directory;
        BOOST_CHECK_THROW((void)generateModuleBindings(options), NomadException);
    }
    options.outputDirectory.reset();
    fixture.write(NomadPath("generated") / "src" / "Bindings.cpp", "unrelated");
    BOOST_CHECK_THROW((void)generateModuleBindings(options), NomadException);
    BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated" / "include"));
    BOOST_TEST(fixture.read(NomadPath("generated") / "src" / "Bindings.cpp") == "unrelated");
    std::filesystem::remove(fixture.getDirectory() / "generated" / "src" / "Bindings.cpp");
    std::filesystem::remove(fixture.getDirectory() / "generated" / "src");
    fixture.write(NomadPath("generated") / "src", "not a directory");
    BOOST_CHECK_THROW((void)generateModuleBindings(options), NomadException);
    BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated" / "include"));
}

BOOST_AUTO_TEST_CASE(dependencies_use_only_the_explicit_sdk_script_roots) {
    const BindingTestFixture fixture;
    fixture.write("module.toml",
        "schema = 1\n[module]\nname = 'test-module'\n[nomad]\nmodules = ['dependency']\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "module.toml",
        "schema = 1\n[module]\nname = 'dependency'\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "scripts" / "types.nomad",
        "hub dependency\nenum Mode\nFirst\nSecond\nend\nclass NotSelected\nend\nend\n");
    fixture.setScript("class Settings\nmode = dependency.Mode.Second\nend\n");
    auto options = fixture.getOptions();
    BOOST_CHECK_THROW((void)analyzeModuleBindings(options), NomadException);
    options.sdkDirectory = fixture.getDirectory() / "sdk";
    const auto model = analyzeModuleBindings(options);
    BOOST_REQUIRE(model.classes.size() == 1U);
    BOOST_TEST(model.classes.front().name == "Settings");
    BOOST_REQUIRE(model.enums.size() == 1U);
    BOOST_TEST(model.enums.front().name == "dependency.Mode");
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("const nomad::Type* dependencyMode;") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("compiler.deferType(dependency_ModeBinding::typeReference())") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(retained_log_outputs_are_current) {
    BindingGenerationOptions options;
    options.moduleDirectory = getLogBindingModuleDirectory();
    options.check = true;
    BOOST_TEST(generateModuleBindings(options).fresh);
}

BOOST_AUTO_TEST_CASE(retained_game_and_class_hub_fixture_outputs_are_current) {
    BindingGenerationOptions options;
    options.moduleDirectory = pathFromUtf8(NOMAD_TEST_GAME_BINDING_MODULE_DIRECTORY);
    options.sdkDirectory = getSdkDirectory();
    options.check = true;
    BOOST_TEST(generateModuleBindings(options).fresh);
    options.moduleDirectory = pathFromUtf8(NOMAD_TEST_WRAPPER_MODULE_DIRECTORY);
    options.sdkDirectory.reset();
    BOOST_TEST(generateModuleBindings(options).fresh);
    options.moduleDirectory = pathFromUtf8(NOMAD_TEST_FOREIGN_MODULE_DIRECTORY);
    BOOST_TEST(generateModuleBindings(options).fresh);
}

BOOST_AUTO_TEST_CASE(hub_and_type_generation_exposes_private_members_without_duplicate_enum_values) {
    BindingGenerationOptions options;
    options.moduleDirectory = pathFromUtf8(NOMAD_TEST_WRAPPER_MODULE_DIRECTORY);
    const auto model = analyzeModuleBindings(options);
    BOOST_TEST(model.types.size() == 5U);
    BOOST_TEST(model.hubs.size() == 2U);
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("public nomad::HubWrapper") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("getHIDDEN") == NomadString::npos);
    BOOST_TEST(outputs[0].content.find("getHidden") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("getSecret") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("invokeInternal(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("setReadOnly") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("get_v(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("set_v(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("invokeSetVel(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("invoke_SetVel(") == NomadString::npos);
    BOOST_TEST(outputs[0].content.find("setVel(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("getMode_Ready") == NomadString::npos);
    BOOST_TEST(outputs[0].content.find("std::optional") == NomadString::npos);
    BOOST_TEST(outputs[1].content.find(".toValue(machine)") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("m_bindings") == NomadString::npos);
    BOOST_TEST(outputs[0].content.find("const nomad::Interpreter&") == NomadString::npos);
    BOOST_TEST(outputs[0].content.find("nomad::ScriptBindings&") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(private_constructors_generate_trusted_create_overloads) {
    const BindingTestFixture fixture;
    fixture.setScript("class Settings\nvalue = 1\nprivate init number:int\nthis.value = number\nend\nend\n");
    const auto privateModel = analyzeModuleBindings(fixture.getOptions());
    BOOST_TEST(privateModel.classes.empty());
    BOOST_REQUIRE(privateModel.types.size() == 1U);
    BOOST_TEST(privateModel.types.front().constructors.size() == 1U);
    const auto privateOutputs = renderModuleBindings(privateModel);
    BOOST_TEST(privateOutputs[0].content.find("public nomad::ObjectTypeWrapper") != NomadString::npos);
    BOOST_TEST(privateOutputs[0].content.find("static Settings create(") != NomadString::npos);
    BOOST_TEST(privateOutputs[1].content.find("Settings::create(") != NomadString::npos);

    fixture.setScript(
        "class Settings\nvalue = 1\n"
        "private init number:int\nend\ninit number:float\nend\nend\n"
    );
    const auto overloadedModel = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(overloadedModel.types.size() == 1U);
    const auto& constructors = overloadedModel.types.front().constructors;
    BOOST_REQUIRE(constructors.size() == 2U);
    BOOST_REQUIRE(constructors.front().size() == 1U);
    BOOST_TEST(constructors.front().front().type == "float");
    const auto overloadedOutputs = renderModuleBindings(overloadedModel);
    BOOST_TEST(overloadedOutputs[0].content.find("static Settings create(") != NomadString::npos);
    BOOST_TEST(overloadedOutputs[0].content.find("nomad::NomadFloat numberArgument") != NomadString::npos);
    BOOST_TEST(overloadedOutputs[0].content.find("nomad::NomadInteger numberArgument") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(inline_struct_generation_preserves_complete_nested_layout_and_owned_slots) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "struct Nested\nprivate text = \"private\"\nnumber = 1\nend\n"
        "struct Value\nflag = true\nprivate nested = new Nested\n"
        "amount = 0.0\nend\n"
    );
    const auto model = analyzeModuleBindings(fixture.getOptions());
    const auto value = std::ranges::find(model.types, "Value", &BindingWrapperType::name);
    BOOST_REQUIRE(value != model.types.end());
    BOOST_REQUIRE(value->layout.has_value());
    const std::vector<BindingStorageField> layout{
        {"flag", "bool", 0, 1},
        {"nested", "Nested", 1, 2},
        {"nested.text", "string", 1, 1},
        {"nested.number", "int", 2, 1},
        {"amount", "float", 3, 1}
    };
    BOOST_CHECK(value->layout->fields == layout);
    BOOST_TEST(value->referenceSlots == std::vector<NomadIndex>{1});
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("std::array<nomad::RuntimeValue, 4> m_values{}") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("public nomad::StructTypeWrapper") == NomadString::npos);
    BOOST_TEST(outputs[0].content.find("getNested") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("getText") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(invoke_names_separate_methods_from_accessors_and_keep_overloads) {
    const BindingTestFixture fixture;
    for (const auto* source : {
        "class Thing\nvalue = 1\nfun getValue\nreturn this.value\nend\nend",
        "hub api\ncount = 1\nfun getCount\nreturn api.count\nend\nend",
        "hub api\nconst VALUE = 1\nend\nclass apiHub\nend",
        "class Thing\nprivate backing = 1\nprop count this.backing\nfun setCount value:int\n"
            "this.backing = value\nend\nend"
    }) {
        fixture.setScript(source);
        if (NomadStringView{source}.find("class apiHub") != NomadStringView::npos) {
            BOOST_CHECK_EXCEPTION(
                (void)generateModuleBindings(fixture.getOptions()),
                NomadException,
                [](const NomadException& error) {
                    return NomadString(error.what()).find("collision") != NomadString::npos;
                }
            );
        } else {
            const auto outputs = renderModuleBindings(analyzeModuleBindings(fixture.getOptions()));
            BOOST_TEST(outputs[0].content.find("invoke") != NomadString::npos);
            BOOST_TEST(!generateModuleBindings(fixture.getOptions()).fresh);
        }
    }
}

BOOST_AUTO_TEST_CASE(script_only_hub_generation_supports_function_and_property_values) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "hub api\nvalue = 2\nconst START = 3\n"
        "prop computed api.value + 1\nset api.value = value - 1\n"
        "fun read amount:int\nreturn api.value + amount\nend\n"
        "fun read amount:float\nreturn amount + 0.5\nend\nend"
    );
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.hubs.size() == 1U);
    BOOST_TEST(model.hubs.front().variables.size() == 1U);
    BOOST_TEST(model.hubs.front().constants.size() == 1U);
    BOOST_TEST(model.hubs.front().functions.size() == 2U);
    BOOST_TEST(model.hubs.front().properties.front().writable);
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("class apiHub final") != NomadString::npos);
    const auto firstOverload = outputs[0].content.find("invokeRead(");
    BOOST_REQUIRE(firstOverload != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("invokeRead(", firstOverload + 1) != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("setSTART") == NomadString::npos);
    BOOST_TEST(!generateModuleBindings(fixture.getOptions()).fresh);
}

BOOST_AUTO_TEST_CASE(foreign_bindings_and_invocation_wrappers_both_expose_private_members) {
    BindingGenerationOptions options;
    options.moduleDirectory = pathFromUtf8(NOMAD_TEST_FOREIGN_MODULE_DIRECTORY);
    const auto model = analyzeModuleBindings(options);
    const auto counter = std::ranges::find(model.types, "foreignApi.Counter", &BindingWrapperType::name);
    BOOST_REQUIRE(counter != model.types.end());
    BOOST_TEST(counter->constructors.size() == 1U);
    BOOST_TEST(counter->foreignConstructors.size() == 1U);
    const auto property = std::ranges::find(counter->properties, "value", &BindingProperty::name);
    BOOST_REQUIRE(property != counter->properties.end());
    BOOST_TEST(property->writable);
    BOOST_REQUIRE(counter->foreignProperties.size() == 1U);
    BOOST_TEST(counter->foreignProperties.front().writable);
    BOOST_TEST(counter->foreignMethods.size() == 5U);
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("class foreignApi_CounterForeignBindings final") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("class foreignApiForeignBindings final") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("bindSetValue") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("static foreignApi_Counter create(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("invokeReset(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("bindGetIndexedValue(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("invokeGetIndexedValue(") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("\"$indexer1$get\"") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("foreignTypeContract") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("foreignHubContract") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(foreign_binding_helper_names_reject_collisions_without_writing) {
    const BindingTestFixture fixture;
    for (const auto* source : {
        "class Counter\nforeign prop value:int\nforeign fun getValue return int\nend\n",
        "class Counter\nforeign prop [index:int]:int\nforeign fun getIndexedValue index:int return int\nend\n",
        "class Counter\nforeign init\nend\nclass CounterForeignBindings\nend\n",
        "hub api\nforeign fun read return int\nend\nclass apiForeignBindings\nend\n"
    }) {
        BOOST_TEST_CONTEXT(source) {
            fixture.setScript(source);
            BOOST_CHECK_EXCEPTION((void)generateModuleBindings(fixture.getOptions()), NomadException,
                [](const NomadException& error) {
                    return NomadString(error.what()).find("collision") != NomadString::npos ||
                        NomadString(error.what()).find("conflicting") != NomadString::npos;
                });
            BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated"));
        }
    }
}

BOOST_AUTO_TEST_CASE(intrinsic_array_values_use_existing_native_references_without_generated_collections) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "class Sprite\nname = \"\"\nend\n"
        "class Animation\n"
        "init values:Sprite[]\nthis.frames = values\nend\n"
        "prop values this.frames\nset this.frames = value\n"
        "fun echo values:Array1<Sprite>\nreturn values\nend\nend\n"
    );
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.arrays.size() == 1U);
    BOOST_TEST(model.arrays.front().elementType == "Sprite");
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("nomad::Array1dObjectRef getFrames(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("const nomad::Array1dObjectRef&") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("class Array1_") == NomadString::npos);
    BOOST_TEST(outputs[1].content.find("nomad::makeBindingArrayValue(") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("nomad::getBindingArrayValue(") != NomadString::npos);
    BOOST_TEST(!generateModuleBindings(fixture.getOptions()).fresh);
    auto options = fixture.getOptions();
    options.check = true;
    BOOST_TEST(generateModuleBindings(options).fresh);
}

BOOST_AUTO_TEST_CASE(array_bindings_reject_unsupported_shapes_and_erased_cpp_overloads_before_writing) {
    const BindingTestFixture fixture;
    for (const auto* source : {
        "class Values\nvalues = new int[2 3]\nend\n",
        "class Values\nvalues = (new int[1]).toReadOnly\nend\n",
        "class Values\ninit values:int[][]\nthis.values = values\nend\nend\n",
        "class Values\nfun echo values:int[]\nreturn values\nend\n"
            "fun echo values:string[]\nreturn values\nend\nend\n",
        "class Values\ninit values:int[]\nend\ninit values:string[]\nend\nend\n"
    }) {
        BOOST_TEST_CONTEXT(source) {
            fixture.setScript(source);
            BOOST_CHECK_EXCEPTION(
                (void)generateModuleBindings(fixture.getOptions()),
                NomadException,
                [](const NomadException& error) {
                    const auto message = NomadStringView(error.what());

                    return message.find("one-dimensional array") != NomadStringView::npos ||
                        message.find("overload signature collision") != NomadStringView::npos;
                }
            );
            BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated"));
        }
    }
}

BOOST_AUTO_TEST_CASE(intrinsic_array_dependencies_include_only_the_referenced_element_wrapper) {
    const BindingTestFixture fixture;
    fixture.write("module.toml",
        "schema = 1\n[module]\nname = 'test-module'\n[nomad]\nmodules = ['dependency']\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "module.toml",
        "schema = 1\n[module]\nname = 'dependency'\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "scripts" / "types.nomad",
        "hub shared\nclass Sprite\nname = \"\"\nend\nclass Unused\nend\nend\n");
    fixture.setScript("class Animation\ninit frames:shared.Sprite[]\nthis.frames = frames\nend\nend\n");
    auto options = fixture.getOptions();
    options.sdkDirectory = fixture.getDirectory() / "sdk";
    const auto model = analyzeModuleBindings(options);
    BOOST_REQUIRE(model.arrays.size() == 1U);
    BOOST_TEST(model.arrays.front().elementType == "shared.Sprite");
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("class shared_Sprite final") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("shared_Unused") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(foreign_hub_only_members_are_discoverable_without_declaring_a_type) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "hub api\nforeign fun read return int\nforeign prop current:int private set\nend\n"
    );
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.hubs.size() == 1U);
    BOOST_TEST(model.hubs.front().foreignFunctions.size() == 1U);
    BOOST_REQUIRE(model.hubs.front().foreignProperties.size() == 1U);
    BOOST_TEST(model.hubs.front().foreignProperties.front().writable);
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("class apiForeignBindings final") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("bindSetCurrent") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(class_messages_generate_receiver_taking_callback_wrappers) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "class Owner\n"
        "message Measure value:int return int\n"
        "number = 40\n"
        "fun calculate value:int\nreturn this.number + value\nend\nend\n"
    );
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.delegates.size() == 1U);
    BOOST_TEST(model.delegates.front().name == "Owner.Measure");
    BOOST_TEST(model.delegates.front().parameters.size() == 2U);
    BOOST_TEST(model.delegates.front().receiverType == "Owner");
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("class Owner_Measure final : public nomad::CallbackTypeWrapper") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("nomad::CallbackTypeWrapper::invoke(machine, arguments)") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("&getInvocationCallable()") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("const nomad::BindingType& delegateContract0()") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("getTypeAdapter(delegateContract0())") != NomadString::npos);
    BOOST_TEST(!generateModuleBindings(fixture.getOptions()).fresh);
    auto options = fixture.getOptions();
    options.check = true;
    BOOST_TEST(generateModuleBindings(options).fresh);
}

BOOST_AUTO_TEST_CASE(named_and_recursive_delegate_only_modules_generate_typed_wrappers) {
    const BindingTestFixture fixture;
    fixture.setScript(
        "delegate Measure value:int return int\n"
        "delegate Recursive next:Recursive return Recursive\n"
    );
    const auto model = analyzeModuleBindings(fixture.getOptions());
    BOOST_REQUIRE(model.delegates.size() == 2U);
    BOOST_TEST(model.types.empty());
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("class Measure final : public nomad::CallbackTypeWrapper") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("nomad::VirtualMachine& machine") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("const nomad::Interpreter&") == NomadString::npos);
    BOOST_TEST(outputs[0].content.find("class Recursive final") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("nomad::CallbackTypeWrapper::invoke(machine, arguments)") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("compiler.deferType(Measure::typeReference())") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("const nomad::TypeAdapter& bind(nomad::Runtime& runtime)") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("{\"$invoke\",") != NomadString::npos);
    BOOST_TEST(outputs[1].content.find("getFunctionId(1)") == NomadString::npos);
    const auto written = generateModuleBindings(fixture.getOptions());
    BOOST_TEST(!written.fresh);
    auto options = fixture.getOptions();
    options.check = true;
    BOOST_TEST(generateModuleBindings(options).fresh);
}

BOOST_AUTO_TEST_CASE(delegate_dependencies_follow_signatures_without_emitting_unrelated_declarations) {
    const BindingTestFixture fixture;
    fixture.write("module.toml",
        "schema = 1\n[module]\nname = 'test-module'\n[nomad]\nmodules = ['dependency']\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "module.toml",
        "schema = 1\n[module]\nname = 'dependency'\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "scripts" / "types.nomad",
        "hub shared\nstruct Data\nvalue = 1\nend\n"
        "delegate Transform value:shared.Data return shared.Data\n"
        "delegate Unused\nend");
    fixture.setScript("hub api\nforeign fun echo operation:shared.Transform return shared.Transform\nend");
    auto options = fixture.getOptions();
    options.sdkDirectory = fixture.getDirectory() / "sdk";
    const auto model = analyzeModuleBindings(options);
    BOOST_REQUIRE(model.delegates.size() == 1U);
    BOOST_TEST(model.delegates.front().name == "shared.Transform");
    BOOST_REQUIRE(model.types.size() == 1U);
    BOOST_TEST(model.types.front().name == "shared.Data");
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("class shared_Transform final") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("class shared_Unused") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(delegate_wrapper_names_reject_collisions_before_writing) {
    const BindingTestFixture fixture;
    for (const auto* source : {
        "delegate invoke\n",
        "delegate Measure\nclass delegateContract0\nend",
        "hub api\ndelegate Measure\nend\nclass api_Measure\nend"
    }) {
        fixture.setScript(source);
        BOOST_CHECK_EXCEPTION(
            static_cast<void>(generateModuleBindings(fixture.getOptions())),
            NomadException,
            [](const NomadException& exception) {
                return NomadString{exception.what()}.find("collision") != NomadString::npos;
            }
        );
        BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated"));
    }
}

BOOST_AUTO_TEST_CASE(dependency_hub_extensions_generate_only_selected_members_without_initializing) {
    const BindingTestFixture fixture;
    fixture.write("module.toml",
        "schema = 1\n[module]\nname = 'test-module'\n[nomad]\nmodules = ['dependency']\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "module.toml",
        "schema = 1\n[module]\nname = 'dependency'\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "scripts" / "types.nomad",
        "open hub shared\ncount = 1\nend");
    fixture.setScript(
        "open hub shared\nmore = shared.count + 1\n"
        "fun read\nreturn shared.more\nend\nend"
    );
    auto options = fixture.getOptions();
    options.sdkDirectory = fixture.getDirectory() / "sdk";
    const auto model = analyzeModuleBindings(options);
    BOOST_REQUIRE(model.hubs.size() == 1U);
    BOOST_REQUIRE(model.hubs.front().variables.size() == 1U);
    BOOST_TEST(model.hubs.front().variables.front().name == "more");
    BOOST_TEST(model.hubs.front().functions.size() == 1U);
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("getMore") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("getCount") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(source_analysis_shares_conversions_only_with_a_system_dependency) {
    const BindingTestFixture fixture;
    fixture.write("module.toml",
        "schema = 1\n[module]\nname = 'test-module'\n[nomad]\nmodules = ['system']\n");
    fixture.write(NomadPath("sdk") / "modules" / "system" / "module.toml",
        "schema = 1\n[module]\nname = 'system'\n");
    fixture.write(NomadPath("sdk") / "modules" / "system" / "scripts" / "system.nomad",
        "open hub system\nend\n");
    fixture.setScript(
        "hub conversions\n"
        "fun integer value:float\nreturn toInt value\nend\n"
        "fun floating value:int\nreturn toFloat value\nend\nend\n"
    );
    auto options = fixture.getOptions();
    options.sdkDirectory = fixture.getDirectory() / "sdk";
    const auto model = analyzeModuleBindings(options);
    BOOST_REQUIRE(model.hubs.size() == 1U);
    BOOST_TEST(model.hubs.front().functions.size() == 2U);
    BOOST_TEST(!generateModuleBindings(options).fresh);

    fixture.write("module.toml", "schema = 1\n[module]\nname = 'test-module'\n");
    BOOST_CHECK_THROW((void)analyzeModuleBindings(options), NomadException);
}

BOOST_AUTO_TEST_CASE(imported_foreign_classes_keep_their_own_native_binding_contracts) {
    const BindingTestFixture fixture;
    fixture.write("module.toml",
        "schema = 1\n[module]\nname = 'test-module'\n[nomad]\nmodules = ['dependency']\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "module.toml",
        "schema = 1\n[module]\nname = 'dependency'\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "scripts" / "types.nomad",
        "hub dependency\nforeign class Peer\nend\nend\n");
    fixture.setScript(
        "foreign class NativeCounter\nforeign init peer:dependency.Peer\nend\n"
    );
    auto options = fixture.getOptions();
    options.sdkDirectory = fixture.getDirectory() / "sdk";
    const auto model = analyzeModuleBindings(options);
    const auto peer = std::ranges::find(model.types, "dependency.Peer", &BindingWrapperType::name);
    BOOST_REQUIRE(peer != model.types.end());
    BOOST_TEST(peer->nativeBacked);
    BOOST_TEST(!peer->declaresNativeType);
    BOOST_TEST(peer->foreignProperties.empty());
    BOOST_TEST(peer->foreignMethods.empty());
    const auto outputs = renderModuleBindings(model);
    BOOST_TEST(outputs[0].content.find("registerNativeCounterType(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("registerDependency_PeerType(") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(imported_foreign_templates_are_metadata_not_generated_bindings) {
    const BindingTestFixture fixture;
    fixture.write("module.toml",
        "schema = 1\n[module]\nname = 'test-module'\n[nomad]\nmodules = ['dependency']\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "module.toml",
        "schema = 1\n[module]\nname = 'dependency'\n");
    fixture.write(NomadPath("sdk") / "modules" / "dependency" / "scripts" / "types.nomad",
        "open hub shared\nforeign fun callbacks signature:delegate<T> return Array1<T>\nend\n");
    fixture.setScript("open hub shared\nfun read\nreturn 42\nend\nend\n");
    auto options = fixture.getOptions();
    options.sdkDirectory = fixture.getDirectory() / "sdk";
    const auto model = analyzeModuleBindings(options);
    BOOST_REQUIRE(model.hubs.size() == 1U);
    BOOST_REQUIRE(model.hubs.front().functions.size() == 1U);
    BOOST_TEST(model.hubs.front().functions.front().name == "read");
    BOOST_CHECK(model.hubs.front().foreignFunctions.empty());
    BOOST_CHECK(model.hubs.front().foreignFunctionTemplates.empty());
    fixture.setScript("open hub shared\nforeign fun own value:T return T\nend\n");
    const auto own = analyzeModuleBindings(options);
    BOOST_REQUIRE(own.hubs.size() == 1U);
    BOOST_REQUIRE(own.hubs.front().foreignFunctionTemplates.size() == 1U);
    const auto& declaration = own.hubs.front().foreignFunctionTemplates.front();
    BOOST_TEST(declaration.name == "own");
    BOOST_REQUIRE(declaration.parameters.size() == 1U);
    BOOST_TEST(declaration.parameters.front().type == "T");
    BOOST_TEST(declaration.returnType == "T");
    const auto outputs = renderModuleBindings(own);
    BOOST_TEST(outputs[0].content.find("createOwnSpecialization(") != NomadString::npos);
    BOOST_TEST(outputs[0].content.find("invokeOwn(") == NomadString::npos);
    BOOST_TEST(outputs[3].content.find("sharedForeignBindings::bindOwnFactory(") != NomadString::npos);
    BOOST_TEST(outputs[3].content.find("::bindForeignImplementations") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(unsupported_foreign_declarations_cannot_escape_implementation_contracts) {
    const BindingTestFixture fixture;
    for (const auto* source : {
        "foreign fun read return int\n",
        "private foreign fun read return int\n",
        "hub api\nprivate foreign fun read return int\nend\n",
        "struct Counter\nforeign prop value:int\nend\n",
        "private class Counter\nforeign init\nend\n"
    }) {
        BOOST_TEST_CONTEXT(source) {
            fixture.setScript(source);
            BOOST_CHECK_EXCEPTION(
                static_cast<void>(generateModuleBindings(fixture.getOptions())),
                NomadException,
                [](const NomadException& error) {
                    return NomadString{error.what()}.find("implementation contract") != NomadString::npos;
                }
            );
            BOOST_TEST(!std::filesystem::exists(fixture.getDirectory() / "generated"));
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
