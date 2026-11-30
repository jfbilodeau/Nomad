// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/test/unit_test.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Documentation.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/json.hpp>

#include <algorithm>
#include <regex>
#include <sstream>

using namespace nomad;

BOOST_AUTO_TEST_CASE(textmate_init_is_scoped_to_constructor_headers_not_global_keywords)
{
    Runtime runtime;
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
    Runtime runtime;
    std::ostringstream output;
    generateTextMateGrammar(&runtime, output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& repository = grammar.at("repository").as_object();
    const auto& declaration = repository.at("foreignDeclarations").as_object().at("patterns").as_array()[0].as_object();
    const std::regex header{declaration.at("begin").as_string().c_str()};
    BOOST_TEST(std::regex_search(std::string("foreign fun measure amount:int return float"), header));
    BOOST_TEST(std::regex_search(std::string("    private foreign init number:int"), header));
    BOOST_TEST(!std::regex_search(std::string("native fun measure amount:int return float"), header));
    BOOST_TEST(declaration.at("end").as_string() == "$");
    const auto& property = repository.at("foreignProperties").as_object().at("patterns").as_array()[0].as_object();
    BOOST_TEST(std::regex_search(std::string("    foreign prop value:int"),
        std::regex(property.at("begin").as_string().c_str())));
    const auto& keywords = repository.at("keywords").as_object().at("patterns").as_array()[0].as_object();
    const std::regex keyword{keywords.at("match").as_string().c_str()};
    BOOST_TEST(!std::regex_search(std::string("foreign"), keyword));
    BOOST_TEST(!std::regex_search(std::string("native"), keyword));
}

BOOST_AUTO_TEST_CASE(textmate_delegate_headers_capture_type_names_without_opening_a_block) {
    Runtime runtime;
    std::ostringstream output;
    generateTextMateGrammar(&runtime, output);
    const auto grammar = boost::json::parse(output.str()).as_object();
    const auto& repository = grammar.at("repository").as_object();
    const auto& declaration = repository.at("delegates").as_object().at("patterns").as_array()[0].as_object();
    const std::regex header{declaration.at("begin").as_string().c_str()};
    BOOST_TEST(std::regex_search(std::string("delegate Measure x:float y:float return float"), header));
    BOOST_TEST(std::regex_search(std::string("    delegate EntityInit"), header));
    BOOST_TEST(!std::regex_search(std::string("event Changed value:int"), header));
    BOOST_TEST(declaration.at("end").as_string() == "$");
    const auto& keywords = repository.at("keywords").as_object().at("patterns").as_array()[0].as_object();
    const std::regex keyword{keywords.at("match").as_string().c_str()};
    BOOST_TEST(std::regex_search(std::string("delegate"), keyword));
    BOOST_TEST(!std::regex_search(std::string("event"), keyword));
}

BOOST_AUTO_TEST_CASE(textmate_struct_headers_capture_type_names_and_support_folding)
{
    Runtime runtime;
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
    Runtime runtime;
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
    Runtime runtime;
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
    Runtime runtime;

    const auto lengthId = runtime.getNativeMemberId(runtime.getStringType(), "length");
    const auto toUpperId = runtime.getNativeMemberId(runtime.getStringType(), "toUpper");

    BOOST_REQUIRE(lengthId.has_value());
    BOOST_REQUIRE(toUpperId.has_value());
    BOOST_REQUIRE((runtime.getMemberType(*lengthId) == MemberType::Property));
    BOOST_REQUIRE((runtime.getMemberType(*toUpperId) == MemberType::Method));

    const auto lengthInfo = runtime.getNativePropertyInfo(*lengthId);
    BOOST_REQUIRE(lengthInfo.has_value());
    BOOST_TEST(static_cast<bool>(lengthInfo->getFn));
    BOOST_TEST(!lengthInfo->setFn);
    BOOST_TEST(lengthInfo->valueType == runtime.getIntegerType());

    const auto* toUpper = runtime.getNativeMemberMethod(*toUpperId);
    BOOST_REQUIRE(toUpper != nullptr);
    BOOST_TEST(toUpper->getReturnType() == runtime.getStringType());
}

BOOST_AUTO_TEST_CASE(exports_string_members_to_documentation_and_textmate_grammar) {
    Runtime runtime;
    std::ostringstream documentation;
    std::ostringstream keywords;
    std::ostringstream grammar;

    generateDocumentation(&runtime, documentation);
    generateKeywords(&runtime, keywords);
    generateTextMateGrammar(&runtime, grammar);

    BOOST_TEST(documentation.str().find("## Object Members") != NomadString::npos);
    BOOST_TEST(documentation.str().find("#### `length` (*read-only property*)") != NomadString::npos);
    BOOST_TEST(documentation.str().find("#### `contains` (*method*)") != NomadString::npos);
    BOOST_TEST(documentation.str().find("## Format strings") == NomadString::npos);
    BOOST_TEST(documentation.str().find("$message") == NomadString::npos);
    BOOST_TEST(
        documentation.str().find(
            "#### `contains` (*method*)\n\n"
            "parameters:\n\n"
            "- `text:string` - The text to find\n"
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
    Runtime runtime;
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

BOOST_AUTO_TEST_CASE(compiled_length_counts_unicode_code_points) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto functionId = compileFunction(runtime, "return \"J-F \xF0\x9F\x98\x80\".length");

    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);

    BOOST_TEST(result.getIntegerValue() == 5);
}

BOOST_AUTO_TEST_CASE(compiled_to_upper_uses_unicode_casing) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto functionId = compileFunction(runtime, "return \"h\xC3\xA9llo\".toUpper");

    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);

    BOOST_TEST(result.getStringValue() == "H\xC3\x89LLO");
    runtime.getStringType()->freeValue(&result);
}

BOOST_AUTO_TEST_CASE(to_upper_does_not_modify_receiver) {
    Runtime runtime;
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
    Runtime runtime;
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

BOOST_AUTO_TEST_CASE(to_lower_uses_unicode_casing) {
    Runtime runtime;
    auto virtualMachine = runtime.createVirtualMachine();
    const auto functionId = compileFunction(runtime, "return \"H\xC3\x89LLO\".toLower");

    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);

    BOOST_TEST(result.getStringValue() == "h\xC3\xA9llo");
    runtime.getStringType()->freeValue(&result);
}

BOOST_AUTO_TEST_CASE(trim_methods_remove_locale_whitespace) {
    Runtime runtime;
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
    Runtime runtime;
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
    Runtime runtime;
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
