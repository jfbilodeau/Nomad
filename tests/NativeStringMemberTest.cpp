// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/test/unit_test.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/core/Bindings.hpp>
#include <nomad/core/CoreModule.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Documentation.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <TestDirectory.hpp>

#include <boost/json.hpp>
#include <boost/scope_exit.hpp>

#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <tuple>
#include <utility>

using namespace nomad;

namespace {

struct NativeStringProbeMembers {
    NomadInteger getByteLength(VirtualMachine&) const;
    NomadInteger getIndexedValue(VirtualMachine&, NomadInteger) const;
    NomadBoolean getIsEmpty(VirtualMachine&) const;
    NomadBoolean contains(VirtualMachine&, const NomadString&) const;
    NomadBoolean endsWith(VirtualMachine&, const NomadString&) const;
    NomadString toLower(VirtualMachine&) const;
    NomadString trim(VirtualMachine&) const;
    NomadString trimEnd(VirtualMachine&) const;
    NomadString trimStart(VirtualMachine&) const;
};

struct MissingNativeStringLength : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = StringType;
    NomadBoolean startsWith(VirtualMachine&, const NomadString&) const;
    NomadString toUpper(VirtualMachine&) const;
};

struct WrongNativeStringLength : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = StringType;
    NomadFloat getLength(VirtualMachine&) const;
    NomadBoolean startsWith(VirtualMachine&, const NomadString&) const;
    NomadString toUpper(VirtualMachine&) const;
};

struct WrongNativeStringParameter : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = StringType;
    NomadInteger getLength(const VirtualMachine&) const;
    NomadBoolean startsWith(VirtualMachine&, const NomadString&) const;
    NomadString toUpper(VirtualMachine&) const;
};

struct WrongNativeStringDescriptor : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = ClassType;
    NomadInteger getLength(VirtualMachine&) const;
    NomadBoolean startsWith(VirtualMachine&, const NomadString&) const;
    NomadString toUpper(VirtualMachine&) const;
};

struct MissingNativeStringMethod : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = StringType;
    NomadInteger getLength(VirtualMachine&) const;
    NomadString toUpper(VirtualMachine&) const;
};

struct WrongNativeStringMethodArgument : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = StringType;
    NomadInteger getLength(VirtualMachine&) const;
    NomadBoolean startsWith(VirtualMachine&, NomadString) const;
    NomadString toUpper(VirtualMachine&) const;
};

struct WrongNativeStringMethodResult : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = StringType;
    NomadInteger getLength(VirtualMachine&) const;
    NomadInteger startsWith(VirtualMachine&, const NomadString&) const;
    NomadString toUpper(VirtualMachine&) const;
};

struct MutableNativeStringMethod : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = StringType;
    NomadInteger getLength(VirtualMachine&) const;
    NomadBoolean startsWith(VirtualMachine&, const NomadString&);
    NomadString toUpper(VirtualMachine&);
};

struct MissingNativeUppercaseResult : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = StringType;
    NomadInteger getLength(VirtualMachine&) const;
    NomadBoolean startsWith(VirtualMachine&, const NomadString&) const;
};

struct BorrowedNativeUppercaseResult : NomadObject, NativeStringProbeMembers {
    using TypeDescriptor = StringType;
    NomadInteger getLength(VirtualMachine&) const;
    NomadBoolean startsWith(VirtualMachine&, const NomadString&) const;
    const NomadString& toUpper(VirtualMachine&) const;
};

static_assert(generated::core::StringImplementation<NomadStringObject>);
static_assert(!generated::core::StringImplementation<MissingNativeStringLength>);
static_assert(!generated::core::StringImplementation<WrongNativeStringLength>);
static_assert(!generated::core::StringImplementation<WrongNativeStringParameter>);
static_assert(!generated::core::StringImplementation<WrongNativeStringDescriptor>);
static_assert(!generated::core::StringImplementation<MissingNativeStringMethod>);
static_assert(!generated::core::StringImplementation<WrongNativeStringMethodArgument>);
static_assert(!generated::core::StringImplementation<WrongNativeStringMethodResult>);
static_assert(generated::core::StringImplementation<MutableNativeStringMethod>);
static_assert(!generated::core::StringImplementation<MissingNativeUppercaseResult>);
static_assert(!generated::core::StringImplementation<BorrowedNativeUppercaseResult>);
static_assert(!std::is_default_constructible_v<Runtime>);
static_assert(std::same_as<decltype(Runtime::create()), std::unique_ptr<Runtime>>);

} // namespace

BOOST_AUTO_TEST_CASE(native_core_factory_declares_string_and_serves_multiple_module_compilers_without_files) {
    const auto sharedEmptyString = NomadStringObjectRef::adopt(NomadStringObject::createEmpty());
    const auto objectsBefore = Runtime::getObjectCount();
    {
        const nomad::test::TestDirectory directory("nomad_core_bootstrap");
        const auto previousDirectory = std::filesystem::current_path();
        BOOST_SCOPE_EXIT_ALL(&) {
            std::filesystem::current_path(previousDirectory);
        };
        std::filesystem::current_path(directory.getPath());
        auto runtime = Runtime::create();
        BOOST_REQUIRE(runtime->getStringType() != nullptr);
        BOOST_TEST(runtime->getStringType() == runtime->getTypeByName("string"));
        registerCoreModule(*runtime);
        const auto* stringType = runtime->getStringType();
        BOOST_REQUIRE(stringType != nullptr);
        BOOST_TEST(stringType->isString());
        BOOST_TEST(stringType->getRuntime() == runtime.get());
        BOOST_TEST(stringType == runtime->getTypeByName("string"));
        BOOST_TEST(stringType->asClassType()->getConstructors().empty());
        const auto callableCount = runtime->getCallableCount();
        registerCoreModule(*runtime);
        BOOST_TEST(runtime->getStringType() == stringType);
        BOOST_TEST(runtime->getCallableCount() == callableCount);
        {
            auto compiler = runtime->createCompiler();
            const auto compilation = compileSources({{{"firstModule", {"first.nomad",
                "fun measureCoreText text:string\nreturn text.length\nend"
            }, "first", "first.nomad"}}, {}}, *compiler);
            BOOST_REQUIRE_MESSAGE(
                compilation.succeeded(),
                (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
            );
        }

        {
            auto compiler = runtime->createCompiler();
            const auto compilation = compileSources({{{"secondModule", {"second.nomad",
                "fun forwardCoreText text:string\n"
                "assert \"a\".toUpper == \"A\"\n"
                "assert \"A\".toLower == \"a\"\n"
                "assert \" A \".trim == \"A\"\n"
                "assert \" A \".trimStart == \"A \"\n"
                "assert \" A \".trimEnd == \" A\"\n"
                "assert \"A\".byteLength == 1\n"
                "assert \"\".isEmpty\n"
                "assert \"Nomad\".contains \"oma\"\n"
                "assert \"Nomad\".endsWith \"ad\"\n"
                "assert text[3] == 128578\n"
                "return measureCoreText text\nend"
            }, "second", "second.nomad"}}, {}}, *compiler);
            BOOST_REQUIRE_MESSAGE(
                compilation.succeeded(),
                (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
            );
        }

        runtime->initializeScripts();
        VirtualMachine machine(runtime.get());
        const Interpreter interpreter(machine);
        const auto text = makeBindingStringValue(
            *stringType,
            NomadString("A\0", 2) + "\xC3\xA9" + "\xF0\x9F\x99\x82"
        );
        const auto result = interpreter.runFunction(
            runtime->getScriptFunctionId("forwardCoreText"),
            {&text, 1}
        );
        BOOST_TEST(result.getValue().getIntegerValue() == 4);
        const auto* native = dynamic_cast<const NomadStringObject*>(text.getValue().getObjectValue());
        BOOST_REQUIRE(native != nullptr);
        BOOST_TEST(native->getLength() == 8U);
        BOOST_TEST(native->getLength(machine) == 4);
        StringBinding binding(machine, text.getValue().getObjectValue());
        BOOST_TEST(binding.getLength(machine) == 4);
        BOOST_TEST(binding.invokeGetIndexedValue(machine, 1) == 0);
        BOOST_TEST(binding.invokeGetIndexedValue(machine, 3) == 0x1F642);
        BOOST_TEST(binding.toValue(machine).getType() == stringType);
        BOOST_TEST(std::filesystem::is_empty(directory.getPath()));
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(native_core_string_bindings_are_runtime_local_and_preserve_defaults_and_faults) {
    auto first = Runtime::create();
    auto second = Runtime::create();
    registerCoreModule(*first);
    registerCoreModule(*second);
    BOOST_TEST(first->getStringType() != second->getStringType());
    VirtualMachine machine(first.get());
    RuntimeValue empty;
    const RuntimeValueGuard emptyGuard(*first->getStringType(), &empty);
    first->getStringType()->initValue(&empty);
    BOOST_REQUIRE(empty.getObjectValue() != nullptr);
    const StringBinding value(machine, empty.getObjectValue());
    BOOST_TEST(value.getLength(machine) == 0);
    VirtualMachine other(second.get());
    BOOST_TEST(value.getLength(other) == 0);
    const auto invalid = makeBindingStringValue(*first->getStringType(), NomadString("\xFF", 1));
    const StringBinding invalidValue(machine, invalid.getValue().getObjectValue());
    BOOST_CHECK_THROW((void)invalidValue.getLength(machine), NomadException);
    VirtualMachine fresh(first.get());
    const auto fabricated = NomadObjectRef::adopt(new NomadObject);
    const StringBinding fabricatedValue(fresh, fabricated.get());
    BOOST_CHECK_THROW((void)fabricatedValue.getLength(fresh), NomadException);
}

BOOST_AUTO_TEST_CASE(native_core_starts_with_preserves_arguments_and_results_after_repeated_registration) {
    const auto sharedEmptyString = NomadStringObjectRef::adopt(NomadStringObject::createEmpty());
    const auto objectsBefore = Runtime::getObjectCount();
    for (const auto repeatRegistration : {false, true}) {
        auto runtime = Runtime::create();
        if (repeatRegistration) {
            registerCoreModule(*runtime);
        }

        auto compiler = runtime->createCompiler();
        const auto compilation = compileSources({{{"prefix", {"prefix.nomad",
            "fun checkPrefix text:string prefix:string\nreturn text.startsWith prefix\nend"
        }}}, {}}, *compiler);
        BOOST_REQUIRE_MESSAGE(
            compilation.succeeded(),
            (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
        );
        runtime->initializeScripts();
        VirtualMachine machine(runtime.get());
        const Interpreter interpreter(machine);
        const std::array cases{
            std::tuple{NomadString("Nomad"), NomadString("No"), true},
            std::tuple{NomadString("Nomad"), NomadString("nom"), false},
            std::tuple{NomadString(), NomadString(), true},
            std::tuple{NomadString(), NomadString("a"), false},
            std::tuple{NomadString("abc"), NomadString("abcd"), false},
            std::tuple{NomadString("A\0tail", 6), NomadString("A\0", 2), true},
            std::tuple{NomadString("A\0tail", 6), NomadString("A\0x", 3), false},
            std::tuple{NomadString("\xC3\xA9" "clair"), NomadString("\xC3\xA9"), true}
        };
        for (const auto& [text, prefix, expected] : cases) {
            const auto receiver = makeBindingStringValue(*runtime->getStringType(), text);
            const auto argument = makeBindingStringValue(*runtime->getStringType(), prefix);
            const std::array arguments{receiver, argument};
            const auto result = interpreter.runFunction(runtime->getScriptFunctionId("checkPrefix"), arguments);
            BOOST_TEST(result.getType() == runtime->getBooleanType());
            BOOST_TEST(result.getValue().getBooleanValue() == expected);
            if (repeatRegistration) {
                StringBinding binding(machine, receiver.getValue().getObjectValue());
                BOOST_TEST(binding.invokeStartsWith(machine, prefix) == expected);
            }
        }
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(native_core_starts_with_rejects_invalid_operands_without_retaining_arguments) {
    const auto sharedEmptyString = NomadStringObjectRef::adopt(NomadStringObject::createEmpty());
    const auto objectsBefore = Runtime::getObjectCount();
    for (const auto repeatRegistration : {false, true}) {
        auto runtime = Runtime::create();
        if (repeatRegistration) {
            registerCoreModule(*runtime);
        }

        runtime->initializeScripts();
        const auto invalid = NomadString("\xFF", 1);
        const std::array cases{
            std::pair{invalid, NomadString()},
            std::pair{NomadString(), invalid},
            std::pair{NomadString("valid"), invalid}
        };
        for (const auto& [text, prefix] : cases) {
            VirtualMachine machine(runtime.get());
            const auto receiver = makeBindingStringValue(*runtime->getStringType(), text);
            StringBinding binding(machine, receiver.getValue().getObjectValue());
            BOOST_CHECK_EXCEPTION(
                (void)binding.invokeStartsWith(machine, prefix),
                NomadException,
                [](const NomadException& exception) {
                    return NomadString(exception.what()) ==
                        "Native string member 'startsWith' requires valid UTF-8";
                }
            );
        }

        if (repeatRegistration) {
            VirtualMachine machine(runtime.get());
            const auto fabricated = NomadObjectRef::adopt(new NomadObject);
            StringBinding binding(machine, fabricated.get());
            BOOST_CHECK_THROW((void)binding.invokeStartsWith(machine, ""), NomadException);
        }
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(native_core_uppercase_results_retain_owned_text_after_receivers_and_vms_are_released) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        for (const auto repeatRegistration : {false, true}) {
            auto runtime = Runtime::create();
            if (repeatRegistration) {
                registerCoreModule(*runtime);
            }

            auto compiler = runtime->createCompiler();
            const auto compilation = compileSources({{{"uppercaseResults", {"uppercase.nomad",
                "fun uppercase text:string\nreturn text.toUpper\nend"
            }}}, {}}, *compiler);
            BOOST_REQUIRE_MESSAGE(
                compilation.succeeded(),
                (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
            );
            runtime->initializeScripts();
            std::optional<InterpreterValue> retained;
            {
                VirtualMachine machine(runtime.get());
                const Interpreter interpreter(machine);
                const std::array cases{
                    std::pair{NomadString(), NomadString()},
                    std::pair{NomadString("already UPPER"), NomadString("ALREADY UPPER")},
                    std::pair{NomadString("h\xC3\xA9llo"), NomadString("H\xC3\x89LLO")},
                    std::pair{
                        NomadString("a\0b", 3) + "\xC3\xA9",
                        NomadString("A\0B", 3) + "\xC3\x89"
                    }
                };
                for (const auto& [text, expected] : cases) {
                    for (auto iteration = 0; iteration < 3; ++iteration) {
                        const auto receiver = makeBindingStringValue(*runtime->getStringType(), text);
                        retained.emplace(interpreter.runFunction(
                            runtime->getScriptFunctionId("uppercase"),
                            {&receiver, 1}
                        ));
                        BOOST_TEST(retained->getType() == runtime->getStringType());
                        BOOST_TEST(retained->getValue().getStringObject()->getString() == expected);
                        BOOST_TEST(receiver.getValue().getStringObject()->getString() == text);
                        if (repeatRegistration) {
                            StringBinding binding(machine, receiver.getValue().getObjectValue());
                            BOOST_TEST(binding.invokeToUpper(machine) == expected);
                        }
                    }
                }
            }

            BOOST_TEST(retained->getValue().getStringObject()->getString() ==
                NomadString("A\0B", 3) + "\xC3\x89");
        }
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(native_core_uppercase_faults_preserve_the_existing_native_boundary_contract) {
    NomadStringObject::createEmpty()->releaseRef();
    const auto objectsBefore = Runtime::getObjectCount();
    for (const auto repeatRegistration : {false, true}) {
        auto runtime = Runtime::create();
        if (repeatRegistration) {
            registerCoreModule(*runtime);
        }

        {
            VirtualMachine machine(runtime.get());
            const auto invalid = makeBindingStringValue(*runtime->getStringType(), NomadString("\xFF", 1));
            StringBinding binding(machine, invalid.getValue().getObjectValue());
            BOOST_CHECK_EXCEPTION(
                (void)binding.invokeToUpper(machine),
                NomadException,
                [](const NomadException& exception) {
                    return NomadString(exception.what()) ==
                        "Native string member 'toUpper' requires valid UTF-8";
                }
            );
        }

        if (repeatRegistration) {
            VirtualMachine machine(runtime.get());
            const auto fabricated = NomadObjectRef::adopt(new NomadObject);
            StringBinding binding(machine, fabricated.get());
            BOOST_CHECK_THROW((void)binding.invokeToUpper(machine), NomadException);
        }
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(native_foreign_class_declarations_use_registered_factories_without_script_storage) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto creations = 0;
    BOOST_REQUIRE(runtime.registerNativeClassFactory("NativeInterface", [&creations](Runtime* owner, TypeId id) {
        ++creations;

        return std::make_unique<ClassType>(owner, id, "NativeInterface", ClassMode::Closed);
    }));
    BOOST_TEST(runtime.getTypeByName("NativeInterface") == nullptr);
    auto compiler = runtime.createCompiler();
    const auto compilation = compileSources({{{"nativeInterface", {"native-interface.nomad",
        "foreign class NativeInterface\nforeign prop value:int\nend"
    }}}, {}}, *compiler, CompilationTarget::Analysis);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    const auto* type = runtime.getTypeByName("NativeInterface")->asClassType();
    BOOST_TEST(creations == 1);
    BOOST_TEST(type->getVariables().empty());
    BOOST_TEST(type->getConstructors().empty());
    BOOST_TEST(type->getInitializer() == nullptr);
    BOOST_REQUIRE(type->getProperty("value") != nullptr);
    BOOST_TEST(type->getProperty("value")->getValueType() == runtime.getIntegerType());

    for (const auto& source : {
        NomadString("foreign class MissingBacking\nforeign prop value:int\nend"),
        NomadString("foreign class string\nforeign prop length:int\nend"),
        NomadString("foreign class NativeFields\nvalue = 1\nend")
    }) {
        const auto rejectedOwner = Runtime::create();
        auto& rejected = *rejectedOwner;
        BOOST_REQUIRE(rejected.registerNativeClassFactory("NativeFields", [](Runtime* owner, TypeId id) {
            return std::make_unique<ClassType>(owner, id, "NativeFields", ClassMode::Closed);
        }));
        auto rejectedCompiler = rejected.createCompiler();
        const auto rejectedCompilation = compileSources(
            {{{"rejected", {"rejected.nomad", source}}}, {}},
            *rejectedCompiler,
            CompilationTarget::Executable
        );
        BOOST_TEST(!rejectedCompilation.succeeded());
        BOOST_TEST(rejected.getTypeByName("MissingBacking") == nullptr);
        BOOST_TEST(rejected.getTypeByName("NativeFields") == nullptr);
    }
}

BOOST_AUTO_TEST_CASE(textmate_includes_native_accessor_backed_core_properties) {
    const auto runtime = Runtime::create();
    std::ostringstream output;
    generateTextMateGrammar(runtime.get(), output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& pattern = grammar.at("repository").as_object().at("nativeMembers")
        .as_object().at("patterns").as_array()[0].as_object().at("match").as_string();
    const auto members = std::regex(NomadString(pattern.c_str()).substr(NomadString("(?<=\\.)").size()));
    for (const auto* name : {"length", "byteLength", "isEmpty"}) {
        BOOST_TEST(std::regex_match(name, members));
    }
}

BOOST_AUTO_TEST_CASE(textmate_init_is_scoped_to_constructor_headers_not_global_keywords)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::ostringstream output;
    generateTextMateGrammar(&runtime, output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& repository = grammar.at("repository").as_object();
    const auto& constructor = repository.at("constructors").as_object().at("patterns").as_array()[0].as_object();
    const auto header = std::regex(constructor.at("begin").as_string().c_str());
    BOOST_TEST(std::regex_search(std::string("    init value:float"), header));
    std::cmatch captures;
    BOOST_REQUIRE(std::regex_search("    private init value:float", captures, header));
    BOOST_TEST(captures[1].str() == "private");
    BOOST_TEST(captures[2].str() == "init");
    BOOST_TEST(!std::regex_search(std::string("fun init"), header));
    BOOST_TEST(!std::regex_search(std::string("system.init"), header));
    const auto& keywords = repository.at("keywords").as_object().at("patterns").as_array()[0].as_object();
    BOOST_TEST(!std::regex_search(std::string("init"), std::regex(keywords.at("match").as_string().c_str())));
    for (const auto* name : {"classes", "structs"}) {
        const auto& memberPatterns = repository.at(name).as_object().at("patterns").as_array()[0]
            .as_object().at("patterns").as_array();
        BOOST_TEST(memberPatterns[0].as_object().at("include").as_string() == "#constructors");
    }
    for (const auto& pattern : grammar.at("patterns").as_array()) {
        BOOST_TEST(pattern.as_object().at("include").as_string() != "#constructors");
    }
    for (const auto& pattern : constructor.at("patterns").as_array()) {
        BOOST_TEST(pattern.as_object().at("include").as_string() != "#constructors");
    }
}

BOOST_AUTO_TEST_CASE(textmate_foreign_declarations_end_at_the_header_instead_of_consuming_class_end) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::ostringstream output;
    generateTextMateGrammar(&runtime, output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& repository = grammar.at("repository").as_object();
    const auto& declaration = repository.at("foreignDeclarations").as_object().at("patterns").as_array()[0].as_object();
    const std::regex header{declaration.at("begin").as_string().c_str()};
    BOOST_TEST(std::regex_search(std::string("foreign fun measure amount:int return float"), header));
    BOOST_TEST(std::regex_search(std::string("    private foreign init number:int"), header));
    BOOST_TEST(!std::regex_search(std::string("native fun measure amount:int return float"), header));
    const auto& classHeader = repository.at("classes").as_object().at("patterns").as_array()[0].as_object();
    BOOST_TEST(std::regex_match(std::string("foreign class string"),
        std::regex(classHeader.at("begin").as_string().c_str())));
    BOOST_TEST(declaration.at("end").as_string() == "$");
    const auto& property = repository.at("foreignProperties").as_object().at("patterns").as_array()[0].as_object();
    BOOST_TEST(std::regex_search(std::string("    foreign prop value:int"),
        std::regex(property.at("begin").as_string().c_str())));
    BOOST_TEST(property.at("end").as_string() == "$");
    const auto& setter = property.at("patterns").as_array()[1].as_object();
    const std::regex setterSuffix{setter.at("match").as_string().c_str()};
    std::smatch setterMatch;
    const auto publicSetter = std::string("foreign prop value:int set # Writable");
    BOOST_REQUIRE(std::regex_search(publicSetter, setterMatch, setterSuffix));
    BOOST_TEST(setterMatch[1].str().empty());
    BOOST_TEST(setterMatch[2].str() == "set");
    const auto privateSetter = std::string("foreign prop value:int private set");
    BOOST_REQUIRE(std::regex_search(privateSetter, setterMatch, setterSuffix));
    BOOST_TEST(setterMatch[1].str() == "private");
    BOOST_TEST(!std::regex_search(std::string("foreign prop value:int"), setterSuffix));
    const auto& keywords = repository.at("keywords").as_object().at("patterns").as_array()[0].as_object();
    const std::regex keyword{keywords.at("match").as_string().c_str()};
    BOOST_TEST(std::regex_search(std::string("foreign"), keyword));
    BOOST_TEST(!std::regex_search(std::string("native"), keyword));
}

BOOST_AUTO_TEST_CASE(textmate_delegate_and_message_headers_capture_type_names_without_opening_a_block) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::ostringstream output;
    generateTextMateGrammar(&runtime, output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& repository = grammar.at("repository").as_object();
    const auto& declaration = repository.at("delegates").as_object().at("patterns").as_array()[0].as_object();
    const std::regex header{declaration.at("begin").as_string().c_str()};
    BOOST_TEST(std::regex_search(std::string("delegate Measure x:float y:float return float"), header));
    BOOST_TEST(std::regex_search(std::string("    delegate EntityInit"), header));
    BOOST_TEST(std::regex_search(std::string("    message Changed value:int"), header));
    BOOST_TEST(std::regex_search(std::string("    private message OnCreate"), header));
    BOOST_TEST(!std::regex_search(std::string("    event Changed value:int"), header));
    BOOST_TEST(declaration.at("beginCaptures").as_object().at("3").as_object().at("name").as_string() ==
        "entity.name.type.nomad");
    BOOST_TEST(declaration.at("end").as_string() == "$");
    const auto& keywords = repository.at("keywords").as_object().at("patterns").as_array()[0].as_object();
    const std::regex keyword{keywords.at("match").as_string().c_str()};
    BOOST_TEST(std::regex_search(std::string("delegate"), keyword));
    BOOST_TEST(std::regex_search(std::string("message"), keyword));
    BOOST_TEST(!std::regex_search(std::string("event"), keyword));
}

BOOST_AUTO_TEST_CASE(textmate_struct_headers_capture_type_names_and_support_folding)
{
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::ostringstream output;
    generateTextMateGrammar(&runtime, output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& repository = grammar.at("repository").as_object();
    const auto& declaration = repository.at("structs").as_object().at("patterns").as_array()[0].as_object();
    const std::regex header{declaration.at("begin").as_string().c_str()};
    std::cmatch captures;
    BOOST_REQUIRE(std::regex_match("    struct model.Point # stored fields", captures, header));
    BOOST_TEST(captures[1].str() == "struct");
    BOOST_TEST(captures[2].str() == "model.Point");
    BOOST_TEST(declaration.at("beginCaptures").as_object().at("2").as_object().at("name").as_string() ==
        "entity.name.type.nomad");
    BOOST_TEST(declaration.at("end").as_string() == "^\\s*end\\b");
    BOOST_REQUIRE(std::regex_match("    private struct Hidden", captures, header));
    BOOST_TEST(captures[1].str() == "struct");
    BOOST_TEST(captures[2].str() == "Hidden");
    for (const auto* invalid : {"open struct Point", "fun struct", "point.struct", "struct Point extra"}) {
        BOOST_TEST(!std::regex_match(invalid, header));
    }
    const auto& keywords = repository.at("keywords").as_object().at("patterns").as_array()[0].as_object();
    BOOST_TEST(std::regex_match("struct", std::regex(keywords.at("match").as_string().c_str())));
    BOOST_TEST(std::regex_search("struct Point", std::regex(grammar.at("foldingStartMarker").as_string().c_str())));
    auto seenStruct = false;
    for (const auto& pattern : grammar.at("patterns").as_array()) {
        const auto& include = pattern.as_object().at("include").as_string();
        if (include == "#structs") seenStruct = true;
        if (include == "#keywords") BOOST_TEST(seenStruct);
    }
    BOOST_TEST(seenStruct);
}

BOOST_AUTO_TEST_CASE(textmate_property_blocks_highlight_names_and_keep_set_contextual) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::ostringstream output;
    generateTextMateGrammar(&runtime, output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& repository = grammar.at("repository").as_object();
    const auto& property = repository.at("properties").as_object().at("patterns").as_array()[0].as_object();
    const std::regex header{property.at("begin").as_string().c_str()};
    std::cmatch captures;
    BOOST_REQUIRE(std::regex_search("    prop width # computed", captures, header));
    BOOST_TEST(captures[2].str() == "prop");
    BOOST_TEST(captures[3].str() == "width");
    BOOST_TEST(property.at("beginCaptures").as_object().at("3").as_object().at("name").as_string() ==
        "variable.other.property.nomad");
    BOOST_REQUIRE(std::regex_search("    private prop hidden # computed", captures, header));
    BOOST_TEST(captures[1].str() == "private");
    BOOST_TEST(captures[2].str() == "prop");
    BOOST_TEST(captures[3].str() == "hidden");
    BOOST_TEST(property.at("end").as_string() == "^\\s*end\\b");
    for (const auto* invalid : {"owner.prop width", "prop width 1.0", "prop width.extra", "private prop width 1.0"}) {
        BOOST_TEST(!std::regex_search(invalid, header));
    }

    const auto& propertyPatterns = property.at("patterns").as_array();
    const auto& setter = propertyPatterns[0].as_object();
    const std::regex setterPattern{setter.at("match").as_string().c_str()};
    BOOST_REQUIRE(std::regex_search("    set # assignment", captures, setterPattern));
    BOOST_TEST(captures.str().find('#') == NomadString::npos);
    BOOST_TEST(setter.at("name").as_string() == "keyword.control.nomad");
    BOOST_REQUIRE(std::regex_search("    private set # owner-only assignment", captures, setterPattern));
    BOOST_TEST(captures.str().find('#') == NomadString::npos);
    for (const auto* invalid : {"set = 2", "value.set", "setter", "private set value = 2", "\"set\""}) {
        BOOST_TEST(!std::regex_search(invalid, setterPattern));
    }

    const auto& keywords = repository.at("keywords").as_object().at("patterns").as_array()[0].as_object();
    const std::regex keywordPattern{keywords.at("match").as_string().c_str()};
    BOOST_TEST(std::regex_match("prop", keywordPattern));
    BOOST_TEST(std::regex_match("private", keywordPattern));
    BOOST_TEST(!std::regex_match("set", keywordPattern));
    BOOST_TEST(std::regex_search("prop width", std::regex(grammar.at("foldingStartMarker").as_string().c_str())));
    BOOST_TEST(std::ranges::any_of(propertyPatterns, [](const auto& pattern) {
        const auto& entry = pattern.as_object();

        return entry.contains("include") && entry.at("include").as_string() == "#blocks";
    }));

    for (const auto* name : {"classes", "structs", "hubs"}) {
        const auto& memberPatterns = repository.at(name).as_object().at("patterns").as_array()[0]
            .as_object().at("patterns").as_array();
        BOOST_TEST(std::ranges::any_of(memberPatterns, [](const auto& pattern) {
            return pattern.as_object().at("include").as_string() == "#properties";
        }));
        BOOST_TEST(std::ranges::any_of(memberPatterns, [](const auto& pattern) {
            return pattern.as_object().at("include").as_string() == "#propertyShortcuts";
        }));
    }

    for (const auto* name : {"blocks", "constructors"}) {
        const auto& patterns = repository.at(name).as_object().at("patterns").as_array()[0]
            .as_object().at("patterns").as_array();
        for (const auto& pattern : patterns) {
            BOOST_TEST(pattern.as_object().at("include").as_string() != "#properties");
        }
    }

    for (const auto& pattern : grammar.at("patterns").as_array()) {
        BOOST_TEST(pattern.as_object().at("include").as_string() != "#properties");
    }
}

BOOST_AUTO_TEST_CASE(textmate_property_shortcuts_keep_setters_scoped_and_support_hub_bodies) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::ostringstream output;
    generateTextMateGrammar(&runtime, output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& repository = grammar.at("repository").as_object();
    const auto& shortcut = repository.at("propertyShortcuts").as_object().at("patterns").as_array()[0].as_object();
    const std::regex header{shortcut.at("begin").as_string().c_str()};
    BOOST_TEST(std::regex_search("prop width this.stored + 1", header));
    BOOST_TEST(std::regex_search("private prop width data.stored * 2", header));
    BOOST_TEST(!std::regex_search("prop width # block", header));
    const std::regex end{shortcut.at("end").as_string().c_str()};
    BOOST_TEST(!std::regex_search(" # comment", end));
    BOOST_TEST(!std::regex_search(" private set this.stored = value", end));
    BOOST_TEST(std::regex_search(" next = 1", end));
    BOOST_TEST(std::regex_search(" set = 1", end));
    const auto& hub = repository.at("hubs").as_object().at("patterns").as_array()[0].as_object();
    const std::regex hubHeader{hub.at("begin").as_string().c_str()};
    BOOST_TEST(std::regex_search("open hub settings", hubHeader));
    BOOST_TEST(std::regex_search("hub settings.graphics", hubHeader));
}

namespace {

CallableId compileFunction(Runtime& runtime, const NomadString& source) {
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{"test", {"test.nomad", source}}}, {}});
    const auto functionId = runtime.getScriptFunctionId("test");

    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    const auto message = !error.has_value() ? NomadString("Unknown compilation error") : error->message;
    BOOST_REQUIRE_MESSAGE(compiled, message);
    return functionId;
}

} // namespace

BOOST_AUTO_TEST_SUITE(native_string_members)

BOOST_AUTO_TEST_CASE(registers_immutable_string_members) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;

    const auto lengthId = runtime.getNativeMemberId(runtime.getStringType(), "length");
    const auto toUpperId = runtime.getNativeMemberId(runtime.getStringType(), "toUpper");

    BOOST_REQUIRE(lengthId.has_value());
    BOOST_REQUIRE(toUpperId.has_value());
    BOOST_REQUIRE((runtime.getMemberType(*lengthId) == MemberType::Property));
    BOOST_REQUIRE((runtime.getMemberType(*toUpperId) == MemberType::Method));

    const auto* length = runtime.getProperty(std::get<PropertyId>(*lengthId));
    BOOST_REQUIRE(length != nullptr);
    BOOST_TEST(length->hasGetterCallable());
    BOOST_TEST(!length->hasSetterCallable());
    BOOST_TEST(length->getValueType() == runtime.getIntegerType());
    BOOST_TEST(runtime.getNativeMethod(length->getGetterCallableId()) != nullptr);
    BOOST_TEST(!runtime.getNativePropertyInfo(*lengthId).has_value());

    const auto* toUpper = runtime.getNativeMemberMethod(*toUpperId);
    BOOST_REQUIRE(toUpper != nullptr);
    BOOST_TEST(toUpper->getReturnType() == runtime.getStringType());
    const auto* indexer = runtime.getNativeIndexerInfo(runtime.getNativeIndexerId(runtime.getStringType(), 1));
    BOOST_REQUIRE(indexer != nullptr);
    const auto* getter = runtime.getNativeMethod(indexer->getterMethodId);
    BOOST_REQUIRE(getter != nullptr);
    BOOST_TEST(getter->hasImplementation());
    BOOST_TEST(runtime.isPropertyAccessor(getter->getId()));
    BOOST_TEST(getter->getReturnType() == runtime.getIntegerType());
}

BOOST_AUTO_TEST_CASE(exports_string_members_to_documentation_and_textmate_grammar) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::ostringstream documentation;
    std::ostringstream keywords;
    std::ostringstream grammar;

    generateDocumentation(&runtime, documentation);
    generateKeywords(&runtime, keywords);
    generateTextMateGrammar(&runtime, grammar);

    BOOST_TEST(documentation.str().find("## Object Members") != NomadString::npos);
    BOOST_TEST(documentation.str().find("#### `length` (*read-only property*)") != NomadString::npos);
    BOOST_TEST(documentation.str().find("#### `contains` (*method*)") != NomadString::npos);
    BOOST_TEST(documentation.str().find("UTF-8 text with Unicode-aware queries and transformations.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("Number of Unicode code points. Invalid UTF-8 raises a runtime error.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("Unicode code point at a zero-based index.") != NomadString::npos);
    BOOST_TEST(documentation.str().find("## Format strings") == NomadString::npos);
    BOOST_TEST(documentation.str().find("$message") == NomadString::npos);
    BOOST_TEST(
        documentation.str().find(
            "#### `contains` (*method*)\n\n"
            "parameters:\n\n"
            "- `text:string` - Text to find. Both strings must contain valid UTF-8.\n"
        ) != NomadString::npos
    );
    BOOST_TEST(keywords.str().find("--- NativeMembers ---") != NomadString::npos);
    BOOST_TEST(keywords.str().find("toUpper") != NomadString::npos);
    BOOST_TEST(grammar.str().find("\"scopeName\":\"source.nomad\"") != NomadString::npos);
    BOOST_TEST(grammar.str().find("\"repository\"") != NomadString::npos);
    BOOST_TEST(grammar.str().find("\"support.function.member.nomad\"") != NomadString::npos);
    BOOST_TEST(grammar.str().find("trimStart") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(textmate_grammar_supports_expression_interpolation_and_format_string_operator) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    std::ostringstream output;
    generateTextMateGrammar(&runtime, output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& repository = grammar.at("repository").as_object();
    const auto& format = repository.at("formatStrings").as_object().at("patterns").as_array()[0].as_object();
    BOOST_TEST(format.at("begin").as_string() == "\\$\"");
    BOOST_TEST(format.at("end").as_string() == "\"");
    const auto& formatPatterns = format.at("patterns").as_array();
    const auto& interpolation = formatPatterns[1].as_object();
    BOOST_TEST(interpolation.at("begin").as_string() == "\\{");
    BOOST_TEST(interpolation.at("end").as_string() == "\\}");
    BOOST_TEST(interpolation.at("beginCaptures").as_object().at("0").as_object().at("name").as_string() ==
        "punctuation.section.interpolation.begin.nomad");
    BOOST_TEST(interpolation.at("endCaptures").as_object().at("0").as_object().at("name").as_string() ==
        "punctuation.section.interpolation.end.nomad");
    const auto& patterns = interpolation.at("patterns").as_array();
    BOOST_REQUIRE(patterns.size() >= 2);
    BOOST_TEST(patterns[0].as_object().at("include").as_string() == "#formatStrings");
    BOOST_TEST(patterns[1].as_object().at("include").as_string() == "#strings");
    for (const auto* name : {"formatStrings", "strings", "keywords", "numbers", "functions",
             "nativeMembers", "literals", "types", "operators"}) {
        const auto expected = NomadString{"#"} + name;
        BOOST_TEST(std::ranges::any_of(patterns, [&](const boost::json::value& pattern) {
            return pattern.as_object().at("include").as_string() == expected;
        }));
    }
    const auto& operatorPattern = repository.at("operators").as_object().at("patterns").as_array()[0].as_object();
    const std::regex operators(NomadString{operatorPattern.at("match").as_string()});
    for (const auto* symbol : {"$", "+", "-", "*", "/", "%", "^", "==", "!=", "&&", "||", "<="}) {
        BOOST_TEST(std::regex_match(symbol, operators));
    }
    BOOST_TEST(std::ranges::any_of(grammar.at("patterns").as_array(), [](const boost::json::value& pattern) {
        return pattern.as_object().at("include").as_string() == "#operators";
    }));
    const std::regex escapes(NomadString{formatPatterns[0].as_object().at("match").as_string()});
    for (const auto* escape : {"\\n", "\\r", "\\t", "\\\"", "\\\\"}) {
        BOOST_TEST(std::regex_match(escape, escapes));
    }
    BOOST_TEST(!std::regex_match("\\{", escapes));
}

BOOST_AUTO_TEST_CASE(to_upper_does_not_modify_receiver) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);

    BOOST_REQUIRE(interpreter.getInterpreter().execute("name = \"h\xC3\xA9llo\"", interpreter));
    BOOST_REQUIRE(interpreter.getInterpreter().execute("upper = name.toUpper", interpreter));
    BOOST_REQUIRE(interpreter.getVariableValue("name") != nullptr);
    BOOST_REQUIRE(interpreter.getVariableValue("upper") != nullptr);

    BOOST_TEST(interpreter.getVariableValue("name")->getStringValue() == "h\xC3\xA9llo");
    BOOST_TEST(interpreter.getVariableValue("upper")->getStringValue() == "H\xC3\x89LLO");
}

BOOST_AUTO_TEST_CASE(exposes_byte_length_and_empty_properties) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\"h\xC3\xA9\".byteLength", interpreter));
    BOOST_REQUIRE(interpreter.getResult() != nullptr);
    BOOST_TEST(interpreter.getResult()->getValue().getIntegerValue() == 3);

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\"\".isEmpty", interpreter));
    BOOST_REQUIRE(interpreter.getResult() != nullptr);
    BOOST_TEST(interpreter.getResult()->getValue().getBooleanValue());

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\"Nomad\".isEmpty", interpreter));
    BOOST_REQUIRE(interpreter.getResult() != nullptr);
    BOOST_TEST(!interpreter.getResult()->getValue().getBooleanValue());
}

BOOST_AUTO_TEST_CASE(trim_methods_remove_locale_whitespace) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\" \\tNomad\\n \".trim", interpreter));
    BOOST_TEST(interpreter.getResult()->getValue().getStringValue() == "Nomad");

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\" \\tNomad \".trimStart", interpreter));
    BOOST_TEST(interpreter.getResult()->getValue().getStringValue() == "Nomad ");

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\" Nomad\\n \".trimEnd", interpreter));
    BOOST_TEST(interpreter.getResult()->getValue().getStringValue() == " Nomad");

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\"\xC2\xA0Nomad\xE2\x80\x83\".trim", interpreter));
    BOOST_TEST(interpreter.getResult()->getValue().getStringValue() == "Nomad");
}

BOOST_AUTO_TEST_CASE(search_methods_are_case_sensitive) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\"Nomad Engine\".startsWith \"Nomad\"", interpreter));
    BOOST_TEST(interpreter.getResult()->getValue().getBooleanValue());

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\"Nomad Engine\".endsWith \"Engine\"", interpreter));
    BOOST_TEST(interpreter.getResult()->getValue().getBooleanValue());

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\"Nomad Engine\".contains \"ad En\"", interpreter));
    BOOST_TEST(interpreter.getResult()->getValue().getBooleanValue());

    BOOST_REQUIRE(interpreter.getInterpreter().execute("\"Nomad Engine\".contains \"nomad\"", interpreter));
    BOOST_TEST(!interpreter.getResult()->getValue().getBooleanValue());
}

BOOST_AUTO_TEST_CASE(string_members_reject_malformed_utf8) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);
    RuntimeValue invalidValue;
    invalidValue.setStringValue(NomadString("\xC3\x28", 2));
    interpreter.setVariable("text", runtime.getStringType(), invalidValue);
    runtime.getStringType()->freeValue(&invalidValue);

    BOOST_REQUIRE(interpreter.getInterpreter().execute("text.byteLength", interpreter));
    BOOST_TEST(interpreter.getResult()->getValue().getIntegerValue() == 2);

    BOOST_TEST(!interpreter.getInterpreter().execute("text.length", interpreter));
    BOOST_REQUIRE(interpreter.getFirstError().has_value());
    BOOST_TEST(interpreter.getFirstError()->message.find("valid UTF-8") != NomadString::npos);

    BOOST_TEST(!interpreter.getInterpreter().execute("text.toUpper", interpreter));
    BOOST_REQUIRE(interpreter.getFirstError().has_value());
    BOOST_TEST(interpreter.getFirstError()->message.find("valid UTF-8") != NomadString::npos);

    BOOST_TEST(!interpreter.getInterpreter().execute("text.trim", interpreter));
    BOOST_REQUIRE(interpreter.getFirstError().has_value());
    BOOST_TEST(interpreter.getFirstError()->message.find("valid UTF-8") != NomadString::npos);

    BOOST_TEST(!interpreter.getInterpreter().execute("\"valid\".contains text", interpreter));
    BOOST_REQUIRE(interpreter.getFirstError().has_value());
    BOOST_TEST(interpreter.getFirstError()->message.find("valid UTF-8") != NomadString::npos);
}

BOOST_AUTO_TEST_SUITE_END()
