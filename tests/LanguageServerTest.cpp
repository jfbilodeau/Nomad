// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/lsp/LanguageServer.hpp>

#include <nomad/system/Path.hpp>

#include <TestDirectory.hpp>

#include <boost/json.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstdint>
#include <set>
#include <sstream>
#include <tuple>
#include <utility>
#include <vector>

using namespace nomad;
using namespace nomad::test;
namespace json = boost::json;

namespace {

NomadString frame(const json::object& message) {
    const auto body = json::serialize(message);
    return "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

std::vector<json::object> responses(const NomadString& text) {
    std::vector<json::object> result;
    auto offset = std::size_t{0};
    while (offset < text.size()) {
        const auto end = text.find("\r\n\r\n", offset);
        BOOST_REQUIRE(end != NomadString::npos);
        BOOST_REQUIRE(text.substr(offset).starts_with("Content-Length: "));
        const auto length = std::stoull(text.substr(offset + 16, end - offset - 16));
        offset = end + 4;
        BOOST_REQUIRE(length <= text.size() - offset);
        result.push_back(json::parse(text.substr(offset, length)).as_object());
        offset += length;
    }
    return result;
}

NomadString uriFor(const NomadPath& path) {
    auto text = pathToGenericUtf8(path);
    if (!text.starts_with('/')) text.insert(0, "/");
    NomadString result = "file://";
    for (const auto character : text) {
        if (character == ' ') result += "%20";
        else result += character;
    }
    return result;
}

NomadString start() {
    return frame({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", json::object{}}}) +
        frame({{"jsonrpc", "2.0"}, {"method", "initialized"}, {"params", json::object{}}});
}

NomadString finish() {
    return frame({{"jsonrpc", "2.0"}, {"id", 2}, {"method", "shutdown"}}) +
        frame({{"jsonrpc", "2.0"}, {"method", "exit"}});
}

json::object openDocument(
    const NomadString& uri,
    const NomadString& text,
    const int version = 1
) {
    return {{"jsonrpc", "2.0"}, {"method", "textDocument/didOpen"},
        {"params", {{"textDocument", {
            {"uri", uri}, {"languageId", "nomad"}, {"version", version}, {"text", text}
        }}}}};
}

NomadString symbolRequest(
    const int id,
    const char* method,
    const NomadString& uri,
    const NomadString& source,
    const NomadString& word,
    const std::size_t offset
) {
    auto index = source.find(word);
    BOOST_REQUIRE(index != NomadString::npos);
    index += offset;
    BOOST_REQUIRE(index <= source.size());
    const auto line = std::count(source.begin(), source.begin() + static_cast<std::ptrdiff_t>(index), '\n');
    const auto newline = index == 0 ? NomadString::npos : source.rfind('\n', index - 1);
    auto character = std::size_t{0};
    for (auto byte = newline == NomadString::npos ? std::size_t{0} : newline + 1; byte < index; ++byte) {
        const auto value = static_cast<unsigned char>(source[byte]);
        if (value >= 0xF0) character += 2;
        else if (value < 0x80 || value >= 0xC0) ++character;
    }
    return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", method},
        {"params", {{"textDocument", {{"uri", uri}}},
            {"position", {{"line", line}, {"character", character}}}}}});
}

} // namespace

BOOST_AUTO_TEST_SUITE(language_server)

BOOST_AUTO_TEST_CASE(auto_static_method_tooling_distinguishes_type_qualification_and_lexical_privacy) {
    TestDirectory directory("nomad_lsp_auto_static");
    const auto uri = uriFor(directory.getPath() / "methods.nomad");
    for (const auto* declaration : {"class", "struct"}) {
        const auto source = NomadString{declaration} + " Counter\nprivate stored = 7\n"
            "private fun hidden value:int\nreturn value + 1\nend\n"
            "fun choose value:int\nreturn value + 1\nend\n"
            "fun choose text:string\nreturn $\"{this.stored}{text}\"\nend\n"
            "fun inspect value:int\nreturn Counter.hidden value\nend\n"
            "fun read\nreturn this.stored\nend\nprop width this.stored + 1\nend\n"
            "counter = new Counter\ntypeResult = Counter.choose 2\n"
            "instanceResult = counter.choose \"text\"\nreturn typeResult\n";
        const auto query = [&](const int id, const char* method, const NomadString& word, const std::size_t offset) {
            return symbolRequest(id, method, uri, source, word, offset);
        };
        std::istringstream input(start() + frame(openDocument(uri, source)) +
            query(10, "textDocument/completion", "Counter.choose 2", 8) +
            query(11, "textDocument/completion", "counter.choose \"text\"", 8) +
            query(12, "textDocument/hover", "Counter.choose 2", 10) +
            query(13, "textDocument/signatureHelp", "Counter.choose 2", 16) +
            query(14, "textDocument/signatureHelp", "counter.choose \"text\"", 15) +
            query(15, "textDocument/completion", "Counter.hidden value", 8) +
            query(16, "textDocument/signatureHelp", "Counter.hidden value", 15) + finish());
        std::ostringstream output;
        std::ostringstream errors;
        BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
        BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
        std::map<std::int64_t, json::object> replies;
        for (const auto& message : responses(output.str())) {
            if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
        }

        for (const auto id : {10, 11, 15}) {
            std::set<NomadString> names;
            auto choices = std::size_t{0};
            for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
                const auto& candidate = item.as_object();
                names.emplace(candidate.at("label").as_string());
                if (candidate.at("label").as_string() == "choose") {
                    ++choices;
                }
            }

            BOOST_TEST(names.contains("choose"));
            BOOST_TEST(names.contains("read") == (id == 11));
            BOOST_TEST(names.contains("width") == (id == 11));
            BOOST_TEST(names.contains("hidden") == (id == 15));
            BOOST_TEST(!names.contains("stored"));
            BOOST_TEST(choices == (id == 11 ? 2u : 1u));
        }

        const auto hover = json::serialize(replies.at(12).at("result"));
        BOOST_TEST(hover.find("Counter.choose value:int") != NomadString::npos);
        BOOST_TEST(hover.find("Counter.choose text:string") == NomadString::npos);
        BOOST_TEST(hover.find("Auto-static") != NomadString::npos);
        for (const auto id : {13, 14, 16}) {
            const auto& signatures = replies.at(id).at("result").as_object().at("signatures").as_array();
            BOOST_TEST(signatures.size() == (id == 14 ? 2u : 1u));
        }
    }
}

BOOST_AUTO_TEST_CASE(file_private_completion_hover_and_signature_help_are_source_scoped) {
    TestDirectory directory("nomad_lsp_file_private");
    directory.write("nomad.toml", R"(schema = 1
[project]
name = "File privacy"
identifier = "org.nomad.file-privacy"
version = "0.1.0"
executable = "file-privacy"
[nomad]
version = "0.1.0"
modules = ["system"]
[scripts]
directories = ["res/scripts"]
[resources]
directory = "res"
)");
    const NomadString definitions =
        "private class Hidden\nvalue = 7\nend\n"
        "private const secret = 2\n"
        "private fun helper amount:int\nreturn amount + secret\nend\n"
        "open hub shared\nprivate counter = 1\n"
        "prop doubled shared.counter * 2\nset shared.counter = value / 2\n"
        "prop guarded shared.counter + 1\nprivate set shared.counter = value - 1\n"
        "private prop hidden shared.counter\n"
        "fun read\nreturn shared.counter\nend\nend\n"
        "owner = new Hidden\nanswer = helper secret\nreturn owner.value + answer\n";
    const NomadString consumer =
        "value = shared.read\ndoubled = shared.doubled\nhelper = 11\nsecret = 12\nHidden = 13\n"
        "return helper + secret + Hidden + value\n";
    const auto definitionsUri = uriFor(directory.write("res/scripts/definitions.nomad", definitions));
    const auto consumerUri = uriFor(directory.write("res/scripts/consumer.nomad", consumer));
    std::istringstream input(start() +
        frame(openDocument(definitionsUri, definitions)) + frame(openDocument(consumerUri, consumer)) +
        symbolRequest(10, "textDocument/completion", definitionsUri, definitions, "owner = new Hidden", 0) +
        symbolRequest(11, "textDocument/completion", consumerUri, consumer, "value = shared.read", 0) +
        symbolRequest(12, "textDocument/completion", definitionsUri, definitions, "shared.counter", 7) +
        symbolRequest(13, "textDocument/completion", consumerUri, consumer, "shared.read", 7) +
        symbolRequest(14, "textDocument/signatureHelp", definitionsUri, definitions, "helper secret", 7) +
        symbolRequest(15, "textDocument/signatureHelp", consumerUri, consumer, "helper = 11", 7) +
        symbolRequest(16, "textDocument/hover", definitionsUri, definitions, "new Hidden", 6) +
        symbolRequest(17, "textDocument/hover", consumerUri, consumer, "Hidden = 13", 3) +
        symbolRequest(18, "textDocument/signatureHelp", definitionsUri, definitions, "new Hidden", 10) +
        symbolRequest(19, "textDocument/completion", definitionsUri, definitions, "new Hidden", 5) +
        symbolRequest(20, "textDocument/completion", consumerUri, consumer, "Hidden = 13", 1) +
        symbolRequest(21, "textDocument/completion", definitionsUri, definitions, "helper secret", 8) +
        symbolRequest(22, "textDocument/completion", consumerUri, consumer, "secret = 12", 1) +
        symbolRequest(23, "textDocument/hover", consumerUri, consumer, "shared.doubled", 10) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }

    for (const auto id : {10, 11}) {
        std::map<NomadString, std::int64_t> kinds;
        for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
            const auto& symbol = item.as_object();
            const NomadString name{symbol.at("label").as_string()};
            BOOST_TEST(name.find('$') == NomadString::npos);
            kinds.emplace(name, symbol.at("kind").as_int64());
        }

        BOOST_REQUIRE(kinds.contains("helper"));
        BOOST_TEST(kinds.at("helper") == (id == 10 ? 3 : 6));
    }

    for (const auto id : {19, 20, 21, 22}) {
        std::map<NomadString, std::int64_t> kinds;
        for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
            const auto& symbol = item.as_object();
            kinds.emplace(symbol.at("label").as_string(), symbol.at("kind").as_int64());
        }

        const auto name = id <= 20 ? "Hidden" : "secret";
        BOOST_REQUIRE_MESSAGE(
            kinds.contains(name), "Completion request " + std::to_string(id) + ": " + json::serialize(replies.at(id))
        );
        BOOST_TEST(kinds.at(name) == (id == 19 ? 7 : id == 21 ? 21 : 6));
    }

    for (const auto id : {12, 13}) {
        std::set<NomadString> names;
        for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
            const auto& candidate = item.as_object();
            const NomadString name{candidate.at("label").as_string()};
            names.emplace(name);
            BOOST_TEST(name.find('$') == NomadString::npos);
            if (name == "shared.doubled") {
                BOOST_TEST(candidate.at("kind").as_int64() == 10);
            }
        }

        BOOST_TEST(names.contains("shared.read"));
        BOOST_TEST(names.contains("shared.counter") == (id == 12));
        BOOST_TEST(names.contains("shared.doubled"));
        BOOST_TEST(names.contains("shared.guarded"));
        BOOST_TEST(names.contains("shared.hidden") == (id == 12));
    }

    const auto& signatures = replies.at(14).at("result").as_object().at("signatures").as_array();
    BOOST_REQUIRE(signatures.size() == 1u);
    BOOST_TEST(signatures[0].as_object().at("label").as_string() == "helper amount:int -> int");
    BOOST_TEST(replies.at(15).at("result").is_null());
    BOOST_TEST(json::serialize(replies.at(16).at("result")).find("Hidden") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(17).at("result")).find("Hidden:int") != NomadString::npos);
    const auto& constructors = replies.at(18).at("result").as_object().at("signatures").as_array();
    BOOST_REQUIRE(constructors.size() == 1u);
    BOOST_TEST(constructors[0].as_object().at("label").as_string() == "new Hidden -> Hidden");
    BOOST_TEST(json::serialize(replies.at(23).at("result")).find("shared.doubled:int") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(private_member_completion_hover_and_signatures_use_the_lexical_owner) {
    TestDirectory directory("nomad_lsp_private_members");
    const auto uri = uriFor(directory.getPath() / "members.nomad");
    for (const auto* declaration : {"class", "struct"}) {
        BOOST_TEST_CONTEXT(declaration) {
            const auto source = NomadString{declaration} + " Counter\nprivate stored = 1\n"
                "## The published identity.\npresent identity = 3\n"
                "prop width\nreturn this.stored + 1\nprivate set\nthis.stored = value - 1\nend\n"
                "private prop secret\nreturn this.stored\nend\n"
                "private fun read number:int\nreturn this.stored + number\nend\n"
                "fun read text:string\nreturn text\nend\n"
                "fun inspect\nsaved = this.stored\nreturn this.read 1\nend\nend\n"
                "counter = new Counter\nvisible = counter.width\nidentity = counter.identity\n"
                "text = counter.read \"visible\"\n"
                "blockedValue = counter.stored\nblockedProperty = counter.secret\n";
            const auto query = [&](const int id, const char* method, const NomadString& word, const std::size_t offset) {
                return symbolRequest(id, method, uri, source, word, offset);
            };
            std::istringstream input(start() + frame(openDocument(uri, source)) +
                query(10, "textDocument/completion", "counter.width", 8) +
                query(11, "textDocument/hover", "counter.stored", 10) +
                query(12, "textDocument/hover", "counter.secret", 10) +
                query(13, "textDocument/hover", "counter.read \"visible\"", 10) +
                query(14, "textDocument/signatureHelp", "counter.read \"visible\"", 13) +
                query(15, "textDocument/completion", "saved = this.stored", 13) +
                query(16, "textDocument/signatureHelp", "this.read 1", 10) +
                query(17, "textDocument/hover", "this.stored = value - 1", 7) +
                query(18, "textDocument/completion", "return this.stored\n", 12) +
                query(19, "textDocument/hover", "counter.identity", 10) + finish());
            std::ostringstream output;
            std::ostringstream errors;
            BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
            BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
            std::map<std::int64_t, json::object> replies;
            for (const auto& message : responses(output.str())) {
                if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
            }

            for (const auto id : {10, 15, 18}) {
                std::set<NomadString> names;
                std::set<NomadString> readSignatures;
                for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
                    const auto& symbol = item.as_object();
                    names.emplace(symbol.at("label").as_string());
                    if (symbol.at("label").as_string() == "read") {
                        readSignatures.emplace(symbol.at("detail").as_string());
                    }
                }

                BOOST_TEST(names.contains("width"));
                BOOST_TEST(names.contains("identity"));
                BOOST_TEST(names.contains("stored") == (id != 10));
                BOOST_TEST(names.contains("secret") == (id != 10));
                BOOST_TEST(readSignatures.contains("Counter.read text:string -> string"));
                BOOST_TEST(readSignatures.contains("Counter.read number:int -> int") == (id != 10));
            }

            BOOST_TEST(replies.at(11).at("result").is_null());
            BOOST_TEST(replies.at(12).at("result").is_null());
            const auto publicHover = json::serialize(replies.at(13).at("result"));
            BOOST_TEST(publicHover.find("Counter.read text:string -> string") != NomadString::npos);
            BOOST_TEST(publicHover.find("Counter.read number:int") == NomadString::npos);
            BOOST_TEST(!replies.at(17).at("result").is_null());
            const auto presentHover = json::serialize(replies.at(19).at("result"));
            BOOST_TEST(presentHover.find("present Counter.identity:int") != NomadString::npos);
            BOOST_TEST(presentHover.find("The published identity.") != NomadString::npos);
            const auto& publicSignatures = replies.at(14).at("result").as_object().at("signatures").as_array();
            BOOST_REQUIRE(publicSignatures.size() == 1u);
            BOOST_TEST(publicSignatures[0].as_object().at("label").as_string() == "Counter.read text:string -> string");
            const auto& internalSignatures = replies.at(16).at("result").as_object().at("signatures").as_array();
            BOOST_TEST(internalSignatures.size() == 2u);
        }
    }
}

BOOST_AUTO_TEST_CASE(private_constructor_signatures_are_visible_only_in_the_declaring_scope) {
    TestDirectory directory("nomad_lsp_private_constructors");
    const auto uri = uriFor(directory.getPath() / "constructors.nomad");
    for (const auto* declaration : {"class", "struct"}) {
        BOOST_TEST_CONTEXT(declaration) {
            const auto source = NomadString{declaration} + " Counter\n"
                "private init number:int\nend\ninit text:string\nend\n"
                "fun make\nreturn new Counter 1\nend\nend\n"
                "outside = new Counter \"visible\"\n";
            std::istringstream input(start() + frame(openDocument(uri, source)) +
                symbolRequest(10, "textDocument/signatureHelp", uri, source, "new Counter \"visible\"", 12) +
                symbolRequest(11, "textDocument/signatureHelp", uri, source, "return new Counter 1", 19) +
                finish());
            std::ostringstream output;
            std::ostringstream errors;
            BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
            BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
            std::map<std::int64_t, json::object> replies;
            for (const auto& message : responses(output.str())) {
                if (message.contains("id")) {
                    replies.emplace(message.at("id").as_int64(), message);
                }
            }

            const auto& publicSignatures = replies.at(10).at("result").as_object().at("signatures").as_array();
            BOOST_REQUIRE(publicSignatures.size() == 1U);
            BOOST_TEST(publicSignatures[0].as_object().at("label").as_string() == "new Counter text:string -> Counter");
            const auto& internalSignatures = replies.at(11).at("result").as_object().at("signatures").as_array();
            BOOST_TEST(internalSignatures.size() == 2U);
        }
    }
}

BOOST_AUTO_TEST_CASE(source_foreign_signatures_and_properties_are_available_without_cpp_bindings) {
    TestDirectory directory("nomad_lsp_foreign_declarations");
    const auto uri = uriFor(directory.getPath() / "foreign.nomad");
    const NomadString source =
        "## Measures **amount**.\n## ---\n## - amount :The _input_.\n"
        "##\n## The measured result.\n"
        "foreign fun measure amount:int return float\n"
        "foreign class Counter\nforeign init number:int\nforeign prop value:int set\n"
        "## Reads a native value.\n## ---\n## - amount: The native input.\n"
        "## The native result.\n"
        "foreign fun read amount:int return int\nend\n"
        "counter = new Counter 1\nmeasured = measure 4\n"
        "result = counter.read 3\nvisible = counter.value\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/signatureHelp", uri, source, "measure 4", 8) +
        symbolRequest(11, "textDocument/signatureHelp", uri, source, "counter.read 3", 13) +
        symbolRequest(12, "textDocument/hover", uri, source, "counter.value", 10) +
        symbolRequest(13, "textDocument/signatureHelp", uri, source, "foreign fun measure", 19) +
        symbolRequest(14, "textDocument/completion", uri, source, "counter.value", 9) +
        symbolRequest(15, "textDocument/hover", uri, source, "measure 4", 3) +
        symbolRequest(16, "textDocument/hover", uri, source, "counter.read 3", 10) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) {
            replies.emplace(message.at("id").as_int64(), message);
        }
    }

    const auto& function = replies.at(10).at("result").as_object().at("signatures").as_array();
    BOOST_REQUIRE(function.size() == 1U);
    BOOST_TEST(function[0].as_object().at("label").as_string() == "measure amount:int -> float");
    BOOST_TEST(function[0].as_object().at("documentation").as_object().at("value").as_string() ==
        "Measures **amount**.\n\n**Returns**\n\nThe measured result.");
    BOOST_TEST(function[0].as_object().at("parameters").as_array()[0].as_object()
        .at("documentation").as_object().at("value").as_string() == "The _input_.");
    const auto& method = replies.at(11).at("result").as_object().at("signatures").as_array();
    BOOST_REQUIRE(method.size() == 1U);
    BOOST_TEST(method[0].as_object().at("label").as_string() == "Counter.read amount:int -> int");
    BOOST_TEST(method[0].as_object().at("documentation").as_object().at("value").as_string() ==
        "Reads a native value.\n\n**Returns**\n\nThe native result.");
    BOOST_TEST(json::serialize(replies.at(12).at("result")).find("Counter.value:int") != NomadString::npos);
    BOOST_TEST(replies.at(13).at("result").is_null());
    const auto& completions = replies.at(14).at("result").as_object().at("items").as_array();
    BOOST_REQUIRE(completions.size() == 1U);
    BOOST_TEST(completions[0].as_object().at("label").as_string() == "value");
    const auto functionHover = json::serialize(replies.at(15).at("result"));
    BOOST_TEST(functionHover.find("Measures **amount**.") != NomadString::npos);
    BOOST_TEST(functionHover.find("The _input_.") != NomadString::npos);
    BOOST_TEST(functionHover.find("The measured result.") != NomadString::npos);
    const auto methodHover = json::serialize(replies.at(16).at("result"));
    BOOST_TEST(methodHover.find("Reads a native value.") != NomadString::npos);
    BOOST_TEST(methodHover.find("The native input.") != NomadString::npos);
    BOOST_TEST(methodHover.find("The native result.") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(script_callable_documentation_appears_in_hover_and_signature_help) {
    const TestDirectory directory("nomad_lsp_source_documentation");
    const auto uri = uriFor(directory.getPath() / "documented.nomad");
    const NomadString source =
        "## Echoes **a value**.\n##\n## Another paragraph.\n"
        "## ---\n## - value: The _input_.\n##\n## The echoed result.\n"
        "fun documentedEcho value:int\nreturn value\nend\n"
        "class Reader\n"
        "## Reads a script value.\n## ---\n## - value :The script input.\n"
        "## The script result.\n"
        "fun read value:int\nreturn value\nend\nend\n"
        "result = documentedEcho 4\nreader = new Reader\nvalue = reader.read 5\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/hover", uri, source, "result = documentedEcho 4", 12) +
        symbolRequest(11, "textDocument/signatureHelp", uri, source, "result = documentedEcho 4", 24) +
        symbolRequest(12, "textDocument/hover", uri, source, "reader.read 5", 10) +
        symbolRequest(13, "textDocument/signatureHelp", uri, source, "reader.read 5", 13) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) {
            replies.emplace(message.at("id").as_int64(), message);
        }
    }

    const auto functionHover = json::serialize(replies.at(10).at("result"));
    BOOST_TEST(functionHover.find("Echoes **a value**.") != NomadString::npos);
    BOOST_TEST(functionHover.find("The _input_.") != NomadString::npos);
    BOOST_TEST(functionHover.find("The echoed result.") != NomadString::npos);
    const auto& function = replies.at(11).at("result").as_object().at("signatures").as_array()[0].as_object();
    BOOST_TEST(function.at("documentation").as_object().at("value").as_string() ==
        "Echoes **a value**.\n\nAnother paragraph.\n\n**Returns**\n\nThe echoed result.");
    BOOST_TEST(function.at("parameters").as_array()[0].as_object()
        .at("documentation").as_object().at("value").as_string() == "The _input_.");
    const auto methodHover = json::serialize(replies.at(12).at("result"));
    BOOST_TEST(methodHover.find("Reads a script value.") != NomadString::npos);
    BOOST_TEST(methodHover.find("The script input.") != NomadString::npos);
    BOOST_TEST(methodHover.find("The script result.") != NomadString::npos);
    const auto& method = replies.at(13).at("result").as_object().at("signatures").as_array()[0].as_object();
    BOOST_TEST(method.at("documentation").as_object().at("value").as_string() ==
        "Reads a script value.\n\n**Returns**\n\nThe script result.");
}

BOOST_AUTO_TEST_CASE(source_type_and_property_documentation_appears_in_hover) {
    const TestDirectory directory("nomad_lsp_type_property_documentation");
    const auto uri = uriFor(directory.getPath() / "documented-types.nomad");
    const NomadString source =
        "## A **script** counter.\n##\n## Type paragraph.\n"
        "class DocumentedCounter\n"
        "## The current _value_.\nprop value 4\nend\n"
        "## A native interface.\n"
        "foreign class DocumentedNative\nforeign init\n"
        "## The native **value**.\nforeign prop value:int set\nend\n"
        "hub documentedProperties\n"
        "## The shared _answer_.\nforeign prop answer:int\nend\n"
        "counter = new DocumentedCounter\nvalue = counter.value\n"
        "native = new DocumentedNative\nnativeValue = native.value\n"
        "answer = documentedProperties.answer\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/hover", uri, source, "new DocumentedCounter", 8) +
        symbolRequest(11, "textDocument/hover", uri, source, "counter.value", 10) +
        symbolRequest(12, "textDocument/hover", uri, source, "new DocumentedNative", 8) +
        symbolRequest(13, "textDocument/hover", uri, source, "native.value", 9) +
        symbolRequest(14, "textDocument/hover", uri, source, "documentedProperties.answer", 23) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) {
            replies.emplace(message.at("id").as_int64(), message);
        }
    }

    BOOST_TEST(json::serialize(replies.at(10).at("result")).find("A **script** counter.") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(10).at("result")).find("Type paragraph.") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(11).at("result")).find("The current _value_.") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(12).at("result")).find("A native interface.") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(13).at("result")).find("The native **value**.") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(14).at("result")).find("The shared _answer_.") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(constant_and_enum_documentation_appears_in_hover_and_completion) {
    const TestDirectory directory("nomad_lsp_constant_enum_documentation");
    const auto uri = uriFor(directory.getPath() / "documented-values.nomad");
    const NomadString source =
        "## A **global** answer.\n##\n## Global paragraph.\nconst DOCUMENTED_ANSWER = 42\n"
        "hub documentedColors\n"
        "## Opaque _brown_.\nconst BROWN = 0xAA5500FF\n"
        "## Available **shades**.\nenum Shade\n"
        "## The _light_ shade.\nLight\n"
        "## The **dark** shade.\nDark\nend\n"
        "## The default _shade_.\nconst DEFAULT = documentedColors.Shade.Light\nend\n"
        "fun inspect shade:documentedColors.Shade\nreturn shade\nend\n"
        "answer = DOCUMENTED_ANSWER\nbrown = documentedColors.BROWN\n"
        "shade = documentedColors.Shade.Dark\ndefaultShade = documentedColors.DEFAULT\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/hover", uri, source, "answer = DOCUMENTED_ANSWER", 12) +
        symbolRequest(11, "textDocument/hover", uri, source, "documentedColors.BROWN", 18) +
        symbolRequest(12, "textDocument/hover", uri, source, "shade:documentedColors.Shade", 12) +
        symbolRequest(13, "textDocument/hover", uri, source, "documentedColors.Shade.Dark", 23) +
        symbolRequest(14, "textDocument/hover", uri, source, "documentedColors.DEFAULT", 18) +
        symbolRequest(15, "textDocument/completion", uri, source, "documentedColors.BROWN", 17) +
        symbolRequest(16, "textDocument/completion", uri, source, "documentedColors.Shade.Dark", 23) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) {
            replies.emplace(message.at("id").as_int64(), message);
        }
    }

    for (const auto& [id, text] : std::vector<std::pair<std::int64_t, NomadStringView>>{
        {10, "A **global** answer."}, {11, "Opaque _brown_."}, {12, "Available **shades**."},
        {13, "The **dark** shade."}, {14, "The default _shade_."}
    }) {
        BOOST_TEST(json::serialize(replies.at(id).at("result")).find(text) != NomadString::npos);
    }

    BOOST_TEST(json::serialize(replies.at(10).at("result")).find("Global paragraph.") != NomadString::npos);
    for (const auto& [id, name, text] : std::vector<std::tuple<std::int64_t, NomadStringView, NomadStringView>>{
        {15, "documentedColors.BROWN", "Opaque _brown_."},
        {15, "documentedColors.Shade", "Available **shades**."},
        {16, "documentedColors.Shade.Dark", "The **dark** shade."}
    }) {
        const auto& items = replies.at(id).at("result").as_object().at("items").as_array();
        const auto item = std::ranges::find_if(items, [name](const auto& value) {
            return value.as_object().at("label").as_string() == name;
        });
        BOOST_REQUIRE(item != items.end());
        BOOST_TEST(json::serialize(item->as_object().at("documentation")).find(text) != NomadString::npos);
    }
}

BOOST_AUTO_TEST_CASE(hub_documentation_appears_in_namespace_hover_and_completion_including_empty_hubs) {
    const TestDirectory directory("nomad_lsp_hub_documentation");
    const auto uri = uriFor(directory.getPath() / "documented-hubs.nomad");
    const NomadString source =
        "## Root **services**.\nopen hub services\nend\n"
        "# An undocumented extension.\nopen hub services\nend\n"
        "## Audio _controls_.\nhub services.audio\nend\n"
        "## An empty service.\nhub emptyService\nend\n"
        "serv";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/hover", uri, source, "hub services\n", 6) +
        symbolRequest(11, "textDocument/hover", uri, source, "hub services.audio", 10) +
        symbolRequest(12, "textDocument/hover", uri, source, "hub emptyService", 6) +
        symbolRequest(13, "textDocument/completion", uri, source, "\nserv", 5) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) {
            replies.emplace(message.at("id").as_int64(), message);
        }
    }

    BOOST_TEST(json::serialize(replies.at(10).at("result")).find("Root **services**.") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(11).at("result")).find("Audio _controls_.") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(12).at("result")).find("An empty service.") != NomadString::npos);
    const auto& items = replies.at(13).at("result").as_object().at("items").as_array();
    for (const auto* name : {"services.", "services.audio."}) {
        const auto item = std::ranges::find_if(items, [name](const auto& value) {
            return value.as_object().at("label").as_string() == name;
        });
        BOOST_REQUIRE(item != items.end());
        const auto help = json::serialize(item->as_object().at("documentation"));
        BOOST_TEST(help.find(NomadStringView(name) == "services." ? "Root **services**." : "Audio _controls_.") !=
            NomadString::npos);
    }
}

BOOST_AUTO_TEST_CASE(named_delegate_hover_exposes_the_signature_in_declarations_and_annotations) {
    TestDirectory directory("nomad_lsp_delegate_declarations");
    const auto uri = uriFor(directory.getPath() / "delegates.nomad");
    const NomadString source =
        "delegate Measure x:float y:float return float\n"
        "foreign fun evaluate operation:Measure return float\n"
        "fun inspect signature:delegate\nreturn 0\nend\ninspect Measure\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/hover", uri, source, "Measure x", 2) +
        symbolRequest(11, "textDocument/hover", uri, source, "operation:Measure", 12) +
        symbolRequest(12, "textDocument/signatureHelp", uri, source, "delegate Measure", 16) +
        symbolRequest(13, "textDocument/hover", uri, source, "fun inspect", 5) +
        symbolRequest(14, "textDocument/signatureHelp", uri, source, "inspect Measure", 8) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) {
            replies.emplace(message.at("id").as_int64(), message);
        }
    }

    for (const auto id : {10, 11}) {
        BOOST_TEST(json::serialize(replies.at(id).at("result")).find(
            "delegate Measure x:float y:float return float") != NomadString::npos);
    }

    BOOST_TEST(replies.at(12).at("result").is_null());
    const auto signatureHover = json::serialize(replies.at(13).at("result"));
    BOOST_TEST(signatureHover.find("inspect signature:delegate") != NomadString::npos);
    BOOST_TEST(signatureHover.find("$GenericDelegate") == NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(14).at("result")).find("signature:delegate") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(closure_metadata_completion_keeps_named_delegate_declarations_and_target_properties_distinct) {
    TestDirectory directory("nomad_lsp_closure_metadata");
    const auto uri = uriFor(directory.getPath() / "callbacks.nomad");
    const NomadString source =
        "delegate Query value:int return int\n"
        "fun inspect callback:Query\nreturn callback.sourcePath\nend\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/hover", uri, source, "Query value", 2) +
        symbolRequest(11, "textDocument/hover", uri, source, "callback.sourcePath", 12) +
        symbolRequest(12, "textDocument/completion", uri, source, "callback.sourcePath", 9) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }

    BOOST_TEST(json::serialize(replies.at(10).at("result")).find(
        "delegate Query value:int return int") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(11).at("result")).find(".sourcePath:string") != NomadString::npos);
    std::set<NomadString> names;
    for (const auto& item : replies.at(12).at("result").as_object().at("items").as_array()) {
        names.emplace(item.as_object().at("label").as_string());
    }

    BOOST_TEST(names.contains("name"));
    BOOST_TEST(names.contains("sourcePath"));
    BOOST_TEST(names.contains("isScriptEntry"));
    BOOST_TEST(!names.contains("parameterCount"));
}

BOOST_AUTO_TEST_CASE(caller_information_annotations_keep_signature_help_arguments_implicit) {
    TestDirectory directory("nomad_lsp_caller_information");
    const auto uri = uriFor(directory.getPath() / "locations.nomad");
    const NomadString source =
        "fun inspect value:int file:filename line:linenumber\nreturn file.length + line + value\nend\n"
        "inspect 7\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/hover", uri, source, "fun inspect", 6) +
        symbolRequest(11, "textDocument/signatureHelp", uri, source, "inspect 7", 9) +
        symbolRequest(12, "textDocument/hover", uri, source, "file.length", 7) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }

    const auto hover = json::serialize(replies.at(10).at("result"));
    BOOST_TEST(hover.find("file:filename line:linenumber") != NomadString::npos);
    const auto& signatures = replies.at(11).at("result").as_object().at("signatures").as_array();
    BOOST_REQUIRE_EQUAL(signatures.size(), 1U);
    BOOST_TEST(signatures.front().as_object().at("label").as_string() == "inspect value:int -> int");
    BOOST_TEST(json::serialize(replies.at(12).at("result")).find("string.length:int") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(foreign_template_signature_help_preserves_type_parameter_names) {
    TestDirectory directory("nomad_lsp_foreign_templates");
    const auto uri = uriFor(directory.getPath() / "templates.nomad");
    const NomadString source =
        "foreign fun echo value:Element return Element\n"
        "number = echo 1\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/hover", uri, source, "echo value", 2) +
        symbolRequest(11, "textDocument/signatureHelp", uri, source, "echo 1", 6) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) {
            replies.emplace(message.at("id").as_int64(), message);
        }
    }

    const auto hover = json::serialize(replies.at(10).at("result"));
    const auto signature = json::serialize(replies.at(11).at("result"));
    BOOST_TEST(hover.find("value:Element") != NomadString::npos);
    BOOST_TEST(signature.find("echo value:Element -> Element") != NomadString::npos);
    BOOST_TEST(signature.find("value:unknown") == NomadString::npos);
}

BOOST_AUTO_TEST_CASE(array_annotations_use_rank_spelling_in_signature_help) {
    TestDirectory directory("nomad_lsp_array_annotations");
    const auto uri = uriFor(directory.getPath() / "arrays.nomad");
    const NomadString source =
        "foreign fun process values:int[* *] return int[]\n"
        "grid = new int[2 3]\nprocess grid\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/signatureHelp", uri, source, "process grid", 12) +
        symbolRequest(11, "textDocument/signatureHelp", uri, source, "new int[2 3]", 10) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }

    const auto signature = json::serialize(replies.at(10).at("result"));
    BOOST_TEST(signature.find("process values:int[* *] -> int[]") != NomadString::npos);
    const auto& constructor = replies.at(11).at("result").as_object();
    const auto& signatures = constructor.at("signatures").as_array();
    BOOST_REQUIRE_EQUAL(signatures.size(), 3U);
    const auto& selected = signatures[constructor.at("activeSignature").as_int64()].as_object();
    BOOST_TEST(selected.at("label").as_string() == "new Array2<int> size1:int size2:int -> int[* *]");
    BOOST_TEST(constructor.at("activeParameter").as_int64() == 1);
}

BOOST_AUTO_TEST_CASE(init_completion_and_hover_are_limited_to_composite_member_headers)
{
    TestDirectory directory("nomad_lsp_contextual_init");
    const auto uri = uriFor(directory.getPath() / "point.nomad");
    const auto query = [&](const int id, const char* method, const int line, const int character) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", method},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", line}, {"character", character}}}}}});
    };
    for (const auto* declaration : {"open class Point", "struct Point"}) {
        BOOST_TEST_CONTEXT(declaration) {
            const auto text = NomadString{"hub model\n"} + declaration + "\n"
                "ini\n"
                "init value:float\n"
                "ini\n"
                "if true\nini\nend\n"
                "end\n"
                "fun move\nini\nend\n"
                "ini\n"
                "end\nend\n"
                "ini\n";
            std::istringstream input(start() + frame(openDocument(uri, text)) +
                query(10, "textDocument/completion", 2, 3) +
                query(11, "textDocument/hover", 3, 2) +
                query(12, "textDocument/completion", 4, 3) +
                query(13, "textDocument/completion", 6, 3) +
                query(14, "textDocument/completion", 10, 3) +
                query(15, "textDocument/completion", 12, 3) +
                query(16, "textDocument/completion", 15, 3) +
                query(17, "textDocument/completion", 3, 5) + finish());
            std::ostringstream output;
            std::ostringstream errors;
            BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
            std::map<std::int64_t, json::object> replies;
            for (const auto& message : responses(output.str())) {
                if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
            }
            for (const auto id : {10, 15}) {
                const auto& items = replies.at(id).at("result").as_object().at("items").as_array();
                BOOST_REQUIRE(items.size() == 1u);
                BOOST_TEST(items.front().as_object().at("label").as_string() == "init");
                BOOST_TEST(items.front().as_object().at("kind").as_int64() == 14);
            }
            BOOST_TEST(!replies.at(11).at("result").is_null());
            for (const auto id : {12, 13, 14, 16}) {
                BOOST_TEST(replies.at(id).at("result").as_object().at("items").as_array().empty());
            }
            for (const auto& item : replies.at(17).at("result").as_object().at("items").as_array()) {
                BOOST_TEST(item.as_object().at("label").as_string() != "init");
            }
            BOOST_TEST(errors.str().empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(array_shape_properties_display_source_types_and_keep_chained_completion) {
    TestDirectory directory("nomad_lsp_array_shape");
    const auto uri = uriFor(directory.getPath() / "arrays.nomad");
    const NomadString source =
        "fun inspect values:ReadOnlyArray1<int>\nreturn values.shape\nend\n"
        "grid = new int[2 0 3]\ndimensions = grid.shape\nsize = grid.count\n"
        "snapshot = grid.toReadOnly\ncopied = snapshot.shape\nrank = grid.shape.count\n";
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        symbolRequest(10, "textDocument/hover", uri, source, "values.shape", 9) +
        symbolRequest(11, "textDocument/hover", uri, source, "grid.count", 8) +
        symbolRequest(12, "textDocument/hover", uri, source, "snapshot.shape", 11) +
        symbolRequest(13, "textDocument/completion", uri, source, "grid.shape.count", 11) +
        finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }

    for (const auto id : {10, 12}) {
        const auto hover = json::serialize(replies.at(id).at("result"));
        BOOST_TEST(hover.find(".shape:int[]") != NomadString::npos);
    }

    const auto countHover = json::serialize(replies.at(11).at("result"));
    BOOST_TEST(countHover.find("int[* * *].count:int") != NomadString::npos);
    std::set<NomadString> names;
    for (const auto& item : replies.at(13).at("result").as_object().at("items").as_array()) {
        names.emplace(item.as_object().at("label").as_string());
    }

    BOOST_TEST(names.contains("count"));
    BOOST_TEST(!names.contains("length"));
    BOOST_TEST(names.contains("shape"));
}

BOOST_AUTO_TEST_CASE(struct_members_and_signatures_preserve_logical_types_and_receiver_scopes)
{
    TestDirectory directory("nomad_lsp_struct_members");
    const auto uri = uriFor(directory.getPath() / "structs.nomad");
    const NomadString source =
        "hub model\nstruct Empty\nend\n"
        "struct Point\nlabel = \"point\"\nnumber = 0\n"
        "init number:int label:string\nthis.number = number\nthis.label = label\nend\n"
        "init label:string\nthis.number = label.length\nthis.label = label\nend\n"
        "fun read delta:int\nlocal = this.number + delta\nreturn local\nend\n"
        "fun read suffix:string\nreturn $\"{this.label}{suffix}\"\nend\n"
        "fun accept other:model.Point empty:model.Empty\nreturn other.number\nend\nend\n"
        "struct Outer\npoint = new model.Point 3 \"nested\"\nend\nend\n"
        "class Other\notherOnly = true\nfun read amount:float\nreturn amount\nend\nend\n"
        "fun makePoint\ncandidate = new model.Point 4 \"candidate\"\nreturn candidate\nend\n"
        "point = new model.Point 2 \"position\"\nouter = new model.Outer\nempty = new model.Empty\n"
        "number = point.read 3\ntext = point.read \"x\"\n"
        "accepted = point.accept point empty\nnested = outer.point.read 2\nreturn point.number";
    const auto diagnostics = analyzeLanguageDocuments({{uri, {source, 1}}});
    BOOST_REQUIRE_MESSAGE(diagnostics.empty(), (diagnostics.empty() ? "" : json::serialize(diagnostics.begin()->second)));
    const auto query = [&](const int id, const char* method, const NomadString& word, const std::size_t offset) {
        return symbolRequest(id, method, uri, source, word, offset);
    };
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        query(10, "textDocument/completion", "point.read 3", 6) +
        query(11, "textDocument/hover", "point.read 3", 8) +
        query(12, "textDocument/hover", "point.number", 8) +
        query(13, "textDocument/completion", "outer.point.read 2", 12) +
        query(14, "textDocument/signatureHelp", "point.read 3", NomadString{"point.read 3"}.size()) +
        query(15, "textDocument/signatureHelp", "new model.Point 2 ", NomadString{"new model.Point 2 "}.size()) +
        query(16, "textDocument/signatureHelp", "point.accept point ", NomadString{"point.accept point "}.size()) +
        query(17, "textDocument/completion", "this.number = number", 5) +
        query(18, "textDocument/hover", "return local", 10) +
        query(19, "textDocument/completion", "new model.Point 2 ", NomadString{"new model.Point"}.size()) +
        query(20, "textDocument/signatureHelp", "new model.Empty", NomadString{"new model.Empty"}.size()) +
        query(21, "textDocument/hover", "candidate = new", 3) +
        query(22, "textDocument/completion", "return candidate", 7) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    const std::set<NomadString> expectedMethods{
        "model.Point.read delta:int -> int", "model.Point.read suffix:string -> string"
    };
    for (const auto id : {10, 13, 17}) {
        std::set<NomadString> names;
        std::set<NomadString> methods;
        for (const auto& value : replies.at(id).at("result").as_object().at("items").as_array()) {
            const auto& item = value.as_object();
            const NomadString name{item.at("label").as_string()};
            names.insert(name);
            BOOST_TEST(name.find('$') == NomadString::npos);
            if (name == "read") methods.emplace(item.at("detail").as_string());
        }
        BOOST_TEST(methods == expectedMethods, boost::test_tools::per_element());
        BOOST_TEST(names.contains("number"));
        BOOST_TEST(names.contains("label"));
        BOOST_TEST(!names.contains("otherOnly"));
        BOOST_TEST(!names.contains("init"));
    }
    const auto hover = json::serialize(replies.at(11).at("result"));
    for (const auto& method : expectedMethods) BOOST_TEST(hover.find(method) != NomadString::npos);
    BOOST_TEST(hover.find("Other.read") == NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(12).at("result")).find("model.Point.number:int") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(18).at("result")).find("local:int") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(21).at("result")).find("candidate:model.Point") != NomadString::npos);
    for (const auto id : {14, 15}) {
        BOOST_REQUIRE_MESSAGE(replies.at(id).at("result").is_object(), json::serialize(replies.at(id)));
        const auto& result = replies.at(id).at("result").as_object();
        const auto& signatures = result.at("signatures").as_array();
        BOOST_REQUIRE(signatures.size() == 2U);
        for (const auto& signature : signatures) {
            const NomadString label{signature.as_object().at("label").as_string()};
            BOOST_TEST(label.starts_with(id == 14 ? "model.Point.read " : "new model.Point "));
            BOOST_TEST(label.find('$') == NomadString::npos);
        }
        BOOST_TEST(result.at("activeParameter").as_int64() == (id == 14 ? 0 : 1));
    }
    const auto& accepted = replies.at(16).at("result").as_object();
    BOOST_TEST(accepted.at("activeParameter").as_int64() == 1);
    const auto& parameters = accepted.at("signatures").as_array().front().as_object().at("parameters").as_array();
    BOOST_REQUIRE(parameters.size() == 2U);
    BOOST_TEST(parameters[0].as_object().at("label").as_string() == "other:model.Point");
    BOOST_TEST(parameters[1].as_object().at("label").as_string() == "empty:model.Empty");
    auto foundType = false;
    for (const auto& value : replies.at(19).at("result").as_object().at("items").as_array()) {
        const auto& item = value.as_object();
        if (item.at("label").as_string() == "model.Point") {
            foundType = true;
            BOOST_TEST(item.at("kind").as_int64() == 22);
        }
    }
    BOOST_TEST(foundType);
    const auto& empty = replies.at(20).at("result").as_object();
    const auto& emptySignature = empty.at("signatures").as_array().front().as_object();
    BOOST_TEST(emptySignature.at("label").as_string() == "new model.Empty -> model.Empty");
    BOOST_TEST(emptySignature.at("parameters").as_array().empty());
    BOOST_TEST(!empty.contains("activeParameter"));
    auto foundCandidate = false;
    for (const auto& value : replies.at(22).at("result").as_object().at("items").as_array()) {
        const auto& item = value.as_object();
        const NomadString name{item.at("label").as_string()};
        BOOST_TEST(name.find('$') == NomadString::npos);
        BOOST_TEST(name.find('@') == NomadString::npos);
        if (name == "candidate") foundCandidate = true;
    }
    BOOST_TEST(foundCandidate);
}

BOOST_AUTO_TEST_CASE(initializes_full_sync_utf16_and_shutdown)
{
    std::istringstream input(start() + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    const auto messages = responses(output.str());
    BOOST_REQUIRE(messages.size() == 2U);
    const auto& capabilities = messages[0].at("result").as_object().at("capabilities").as_object();
    BOOST_TEST(capabilities.at("positionEncoding").as_string() == "utf-16");
    const auto& signatureHelp = capabilities.at("signatureHelpProvider").as_object();
    BOOST_TEST(signatureHelp.at("triggerCharacters").as_array().front().as_string() == " ");
    BOOST_TEST(capabilities.at("textDocumentSync").as_object().at("change").as_int64() == 1);
    BOOST_TEST(messages[1].at("result").is_null());
    BOOST_TEST(errors.str().empty());
}

BOOST_AUTO_TEST_CASE(signature_help_tracks_expression_arguments_and_nested_calls)
{
    TestDirectory directory("nomad_lsp_signature_expressions");
    const auto uri = uriFor(directory.getPath() / "calls.nomad");
    const NomadString source =
        "fun combine first:int second:int third:int\nreturn first + second + third\nend\n"
        "fun increment value:int\nreturn value + 1\nend\n"
        "fun join first:string second:string\nreturn $\"{first}{second}\"\nend\n"
        "total = combine 1 + 2 (increment 3) 4\n"
        "nested = combine increment 5 6 7\n"
        "words = join \"one two\" \"three\"\n"
        "unicode = join \"\xF0\x9F\x8C\x8D\" \"world\"\n"
        "unfinished = combine (1 + 2) 3 4\n"
        "# combine 1 \n"
        "text = \"combine 1 \"\n"
        "# unknown.read 1\n"
        "closed = (increment 1)\n";
    const auto diagnostics = analyzeLanguageDocuments({{uri, {source, 1}}});
    BOOST_REQUIRE_MESSAGE(diagnostics.empty(), (diagnostics.empty() ? "" : json::serialize(diagnostics.begin()->second)));
    const auto inlineSource = source + "inline = combine 1 fun\n";
    const auto change = json::object{{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
        {"params", {{"textDocument", {{"uri", uri}, {"version", 2}}},
            {"contentChanges", json::array{json::object{{"text", inlineSource}}}}}}};
    const auto query = [&](const int id, const NomadString& word, const std::size_t offset) {
        return symbolRequest(id, "textDocument/signatureHelp", uri, source, word, offset);
    };
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        query(10, "combine 1 + 2", 8) +
        query(11, "combine 1 + 2", 12) +
        query(12, "combine 1 + 2 ", 14) +
        query(13, "combine 1 + 2 (increment ", 25) +
        query(14, "combine 1 + 2 (increment 3) ", 28) +
        query(15, "increment 5 6", 12) +
        query(16, "increment 5 6", 11) +
        query(17, "join \"one two\" ", 15) +
        query(18, "join \"\xF0\x9F\x8C\x8D\" ", 12) +
        query(19, "unfinished = combine (1 +", 25) +
        query(20, "# combine 1 ", 12) +
        query(21, "\"combine 1 \"", 10) +
        query(22, "unknown.read 1", 14) +
        query(23, "fun combine", 11) +
        query(24, "closed = (increment 1)", 22) +
        frame(change) + symbolRequest(25, "textDocument/signatureHelp", uri, inlineSource, "inline = combine 1 fun", 22) +
        frame({{"jsonrpc", "2.0"}, {"id", 26}, {"method", "textDocument/signatureHelp"},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", 12}, {"character", 17}}}}}}) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    for (const auto id : {10, 11, 12, 14, 15, 19}) {
        const auto& result = replies.at(id).at("result").as_object();
        const auto& signatures = result.at("signatures").as_array();
        BOOST_REQUIRE(signatures.size() == 1u);
        BOOST_TEST(signatures.front().as_object().at("label").as_string() ==
            "combine first:int second:int third:int -> int");
        const auto expected = id == 12 || id == 15 ? 1 : id == 14 ? 2 : 0;
        BOOST_TEST(result.at("activeParameter").as_int64() == expected);
    }
    for (const auto id : {13, 16}) {
        const auto& result = replies.at(id).at("result").as_object();
        BOOST_TEST(result.at("signatures").as_array().front().as_object().at("label").as_string() ==
            "increment value:int -> int");
        BOOST_TEST(result.at("activeParameter").as_int64() == 0);
    }
    for (const auto id : {17, 18}) {
        BOOST_TEST(replies.at(id).at("result").as_object().at("activeParameter").as_int64() == 1);
    }
    for (const auto id : {20, 21, 22, 23, 24, 25}) BOOST_TEST(replies.at(id).at("result").is_null());
    BOOST_TEST(replies.at(26).at("error").as_object().at("code").as_int64() == -32602);
    BOOST_TEST(errors.str().find("Position splits a UTF-16 character") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(signature_help_lists_overloads_and_filters_member_receivers)
{
    TestDirectory directory("nomad_lsp_signature_overloads");
    const auto uri = uriFor(directory.getPath() / "members.nomad");
    const NomadString source =
        "fun chooseTyped value:string\nreturn value\nend\n"
        "hub model\nclass Widget\n"
        "init number:int label:string\nthis.value = number\nthis.label = label\nend\n"
        "init label:string\nthis.label = label\nend\n"
        "fun read amount:int suffix:string\nreturn this.value + amount\nend\n"
        "fun read amount:string suffix:string\nreturn $\"{amount}{suffix}\"\nend\n"
        "fun inspect\nreturn this.read 1 \"x\"\nend\nend\nend\n"
        "class Other\nfun read amount:float\nreturn amount\nend\nend\n"
        "class Owner\nchild = new model.Widget 1 \"first\"\nend\n"
        "widget = new model.Widget 2 \"second\"\nowner = new Owner\n"
        "readValue = owner.child.read 3 \"third\"\n"
        "text = \" hello \"\ntrimmed = text.trim\n"
        "converted = toFloat \"2\"\n"
        "sequence = range 1 4 2\n"
        "print \"message\"\n"
        "selected = chooseTyped \"text\"\n";
    const auto diagnostics = analyzeLanguageDocuments({{uri, {source, 1}}});
    BOOST_REQUIRE_MESSAGE(diagnostics.empty(), (diagnostics.empty() ? "" : json::serialize(diagnostics.begin()->second)));
    const auto unknownSource = source + "unknown.read 1\n";
    const auto change = json::object{{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
        {"params", {{"textDocument", {{"uri", uri}, {"version", 2}}},
            {"contentChanges", json::array{json::object{{"text", unknownSource}}}}}}};
    const auto query = [&](const int id, const NomadString& word, const std::size_t offset) {
        return symbolRequest(id, "textDocument/signatureHelp", uri, source, word, offset);
    };
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        query(10, "owner.child.read 3 ", 19) +
        query(11, "this.read 1 ", 12) +
        query(12, "widget = new model.Widget 2 ", 28) +
        query(13, "text.trim", 9) +
        query(14, "toFloat \"2\"", 11) +
        query(15, "range 1 4 ", 10) +
        query(16, "print \"message\"", 15) +
        query(18, "chooseTyped \"text\"", 18) + frame(change) +
        symbolRequest(17, "textDocument/signatureHelp", uri, unknownSource, "unknown.read 1", 14) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    for (const auto id : {10, 11, 12, 13, 14, 15, 16, 18}) {
        BOOST_REQUIRE_MESSAGE(replies.at(id).at("result").is_object(), json::serialize(replies.at(id)));
    }
    for (const auto id : {10, 11}) {
        const auto& result = replies.at(id).at("result").as_object();
        const auto& signatures = result.at("signatures").as_array();
        BOOST_REQUIRE(signatures.size() == 2u);
        BOOST_TEST(result.at("activeParameter").as_int64() == 1);
        for (const auto& signature : signatures) {
            const auto label = NomadString(signature.as_object().at("label").as_string());
            BOOST_TEST(label.starts_with("model.Widget.read "));
            BOOST_TEST(label.find("$init") == NomadString::npos);
            BOOST_TEST(label.find("Other") == NomadString::npos);
        }
        const auto selected = result.at("activeSignature").as_int64();
        BOOST_TEST(NomadString(signatures[static_cast<std::size_t>(selected)].as_object().at("label").as_string())
            .find("amount:int") != NomadString::npos);
    }
    const auto& constructors = replies.at(12).at("result").as_object();
    BOOST_REQUIRE(constructors.at("signatures").as_array().size() == 2u);
    BOOST_TEST(constructors.at("activeParameter").as_int64() == 1);
    for (const auto& signature : constructors.at("signatures").as_array()) {
        const auto label = NomadString(signature.as_object().at("label").as_string());
        BOOST_TEST(label.starts_with("new model.Widget "));
        BOOST_TEST(label.ends_with(" -> model.Widget"));
    }
    const auto& trim = replies.at(13).at("result").as_object();
    BOOST_TEST(trim.at("signatures").as_array().front().as_object().at("label").as_string() == "string.trim -> string");
    BOOST_TEST(!trim.contains("activeParameter"));
    const auto& convert = replies.at(14).at("result").as_object();
    BOOST_REQUIRE(convert.at("signatures").as_array().size() == 2u);
    BOOST_TEST(NomadString(convert.at("signatures").as_array()[
        static_cast<std::size_t>(convert.at("activeSignature").as_int64())].as_object().at("label").as_string())
        .find("value:string") != NomadString::npos);
    const auto& range = replies.at(15).at("result").as_object();
    BOOST_REQUIRE(range.at("signatures").as_array().size() == 3u);
    BOOST_TEST(range.at("activeParameter").as_int64() == 2);
    const auto log = json::serialize(replies.at(16).at("result"));
    BOOST_TEST(log.find("message:string") != NomadString::npos);
    BOOST_TEST(log.find("$file") == NomadString::npos);
    BOOST_TEST(log.find("$line") == NomadString::npos);
    BOOST_TEST(log.find("$function") == NomadString::npos);
    const auto& message = replies.at(16).at("result").as_object().at("signatures").as_array().front().as_object()
        .at("parameters").as_array().front().as_object();
    BOOST_TEST(!message.at("documentation").as_object().at("value").as_string().empty());
    BOOST_TEST(replies.at(17).at("result").is_null());
    const auto& scriptOverloads = replies.at(18).at("result").as_object();
    BOOST_REQUIRE(scriptOverloads.at("signatures").as_array().size() == 1u);
    BOOST_TEST(NomadString(scriptOverloads.at("signatures").as_array()[
        static_cast<std::size_t>(scriptOverloads.at("activeSignature").as_int64())].as_object().at("label").as_string())
        .find("value:string") != NomadString::npos);
    BOOST_TEST(errors.str().empty());
}

BOOST_AUTO_TEST_CASE(signature_help_refreshes_project_buffers_and_supports_native_constructors)
{
    TestDirectory directory("nomad_lsp_signature_project");
    directory.write("nomad.toml", R"(schema = 1
[project]
name = "LSP signature help"
identifier = "org.nomad.signatures"
version = "0.1.0"
executable = "signatures"
[game]
entry = "main"
[nomad]
version = "0.1.0"
modules = ["system", "collections"]
[scripts]
directories = ["scripts"]
[resources]
directory = "res"
)");
    const auto libraryUri = uriFor(directory.write("scripts/library.nomad",
        "fun choose first:int second:int\nreturn first + second\nend"));
    const auto uri = uriFor(directory.write("scripts/main.nomad", ""));
    const NomadString source =
        "array = new int[3]\n"
        "list = new List<string>\n"
        "choice = choose \n"
        "# unknown.member 1\n";
    const auto request = [&](const int id, const NomadString& word, const std::size_t offset) {
        return symbolRequest(id, "textDocument/signatureHelp", uri, source, word, offset);
    };
    const auto change = json::object{{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
        {"params", {{"textDocument", {{"uri", libraryUri}, {"version", 2}}},
            {"contentChanges", json::array{json::object{
                {"text", "fun choose title:string\nreturn title\nend"}}}}}}};
    auto updatedSource = source;
    updatedSource.replace(updatedSource.find("choice = choose "), 16, "choice = choose 1 ");
    const auto changeMain = json::object{{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
        {"params", {{"textDocument", {{"uri", uri}, {"version", 2}}},
            {"contentChanges", json::array{json::object{{"text", updatedSource}}}}}}};
    const auto position = [&](const int id, const int line, const int character) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", "textDocument/signatureHelp"},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", line}, {"character", character}}}}}});
    };
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        frame(openDocument(libraryUri, "fun choose first:int second:int\nreturn first + second\nend")) +
        request(10, "new int[", 8) +
        request(11, "new List<string>", 16) +
        request(12, "choose ", 7) + frame(change) +
        request(13, "choose ", 7) +
        frame({{"jsonrpc", "2.0"}, {"method", "textDocument/didClose"},
            {"params", {{"textDocument", {{"uri", libraryUri}}}}}}) +
        request(14, "choose ", 7) + frame(changeMain) +
        symbolRequest(19, "textDocument/signatureHelp", uri, updatedSource, "choose 1 ", 9) +
        request(15, "unknown.member 1", 16) +
        position(16, 20, 0) + position(17, 0, 100) + position(18, 0, -1) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    const auto& array = replies.at(10).at("result").as_object().at("signatures").as_array();
    BOOST_REQUIRE(array.size() == 3u);
    const std::vector<NomadString> arrayLabels{
        "new Array1<int> size:int -> int[]",
        "new Array2<int> size1:int size2:int -> int[* *]",
        "new Array3<int> size1:int size2:int size3:int -> int[* * *]"
    };
    for (auto index = std::size_t{0}; index < array.size(); ++index) {
        BOOST_TEST(array[index].as_object().at("label").as_string() == arrayLabels[index]);
    }
    const auto& list = replies.at(11).at("result").as_object();
    BOOST_REQUIRE(list.at("signatures").as_array().size() == 1u);
    BOOST_TEST(list.at("signatures").as_array().front().as_object().at("label").as_string() ==
        "new List<string> -> List<string>");
    BOOST_TEST(!list.contains("activeParameter"));
    for (const auto id : {12, 14}) {
        BOOST_TEST(replies.at(id).at("result").as_object().at("signatures").as_array().front().as_object()
            .at("parameters").as_array().size() == 2u);
    }
    BOOST_TEST(replies.at(13).at("result").as_object().at("signatures").as_array().front().as_object()
        .at("parameters").as_array().size() == 1u);
    BOOST_TEST(json::serialize(replies.at(13).at("result")).find("title:string") != NomadString::npos);
    BOOST_TEST(replies.at(15).at("result").is_null());
    BOOST_TEST(replies.at(19).at("result").as_object().at("activeParameter").as_int64() == 1);
    for (const auto id : {16, 17, 18}) {
        BOOST_TEST(replies.at(id).at("error").as_object().at("code").as_int64() == -32602);
    }
    BOOST_TEST(errors.str().find("Line is outside document") != NomadString::npos);
    BOOST_TEST(errors.str().find("Character is outside document") != NomadString::npos);
    BOOST_TEST(errors.str().find("Negative document position") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(synchronizes_unsaved_changes_and_clears_closed_documents)
{
    TestDirectory directory("nomad_lsp_protocol");
    const auto uri = uriFor(directory.getPath() / "answer.nomad");
    const auto change = json::object{{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
        {"params", {{"textDocument", {{"uri", uri}, {"version", 2}}},
            {"contentChanges", json::array{json::object{{"text", "return 42"}}}}}}};
    const auto close = json::object{{"jsonrpc", "2.0"}, {"method", "textDocument/didClose"},
        {"params", {{"textDocument", {{"uri", uri}}}}}};
    std::istringstream input(start() + frame(openDocument(uri, "return missing")) +
        frame(change) + frame(close) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, analyzeLanguageDocuments) == 0);
    const auto messages = responses(output.str());
    BOOST_REQUIRE(messages.size() == 5U);
    const auto& first = messages[1].at("params").as_object();
    BOOST_TEST(first.at("uri").as_string() == uri);
    BOOST_TEST(first.at("version").as_int64() == 1);
    BOOST_REQUIRE(first.at("diagnostics").as_array().size() == 1U);
    BOOST_TEST(messages[2].at("params").as_object().at("version").as_int64() == 2);
    BOOST_TEST(messages[2].at("params").as_object().at("diagnostics").as_array().empty());
    BOOST_TEST(messages[3].at("params").as_object().at("diagnostics").as_array().empty());
    BOOST_TEST(errors.str().empty());
}

BOOST_AUTO_TEST_CASE(rejects_stale_versions_and_incremental_changes_without_mutating_text)
{
    TestDirectory directory("nomad_lsp_versions");
    const auto uri = uriFor(directory.getPath() / "answer.nomad");
    const auto stale = json::object{{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
        {"params", {{"textDocument", {{"uri", uri}, {"version", 1}}},
            {"contentChanges", json::array{json::object{{"text", "return 2"}}}}}}};
    const auto incremental = json::object{{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
        {"params", {{"textDocument", {{"uri", uri}, {"version", 2}}},
            {"contentChanges", json::array{json::object{{"range", json::object{}}, {"text", "return 3"}}}}}}};
    auto calls = 0;
    const LanguageAnalyzer analyzer = [&](const LanguageDocuments& documents) {
        ++calls;
        BOOST_TEST(documents.at(uri).text == "return 1");
        return LanguageDiagnostics{};
    };
    std::istringstream input(start() + frame(openDocument(uri, "return 1")) +
        frame(stale) + frame(incremental) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, analyzer) == 0);
    BOOST_TEST(calls == 1);
    BOOST_TEST(errors.str().find("version must increase") != NomadString::npos);
    BOOST_TEST(errors.str().find("Full text changes required") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(reports_protocol_errors_and_unknown_requests)
{
    std::istringstream input(
        "Content-Length: 1\r\n\r\n{" +
        frame({{"jsonrpc", "2.0"}, {"id", 10}, {"method", "unknown"}}) +
        start() + frame({{"jsonrpc", "2.0"}, {"id", 11}, {"method", "unknown"}}) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    const auto messages = responses(output.str());
    BOOST_REQUIRE(messages.size() == 5U);
    BOOST_TEST(messages[0].at("error").as_object().at("code").as_int64() == -32700);
    BOOST_TEST(messages[1].at("error").as_object().at("code").as_int64() == -32002);
    BOOST_TEST(messages[3].at("error").as_object().at("code").as_int64() == -32601);
}

BOOST_AUTO_TEST_CASE(transport_rejects_bad_lengths_truncation_and_exit_without_shutdown)
{
    for (const auto* message : {
        "Content-Length: -1\r\n\r\n",
        "Content-Length: 16777217\r\n\r\n",
        "Content-Length: 2\r\nContent-Length: 2\r\n\r\n{}",
        "Content-Length: 20\r\n\r\n{}",
        "Content-Type: application/json\r\n\r\n{}"
    }) {
        std::istringstream input(message);
        std::ostringstream output;
        std::ostringstream errors;
        BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 1);
        BOOST_TEST(!errors.str().empty());
    }
    std::istringstream input(frame({{"jsonrpc", "2.0"}, {"method", "exit"}}));
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 1);
}

BOOST_AUTO_TEST_CASE(analysis_failures_are_visible_and_do_not_look_successful)
{
    TestDirectory directory("nomad_lsp_failure");
    const auto uri = uriFor(directory.getPath() / "answer.nomad");
    std::istringstream input(start() + frame(openDocument(uri, "return 1")) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    const LanguageAnalyzer analyzer = [](const auto&) -> LanguageDiagnostics {
        throw std::runtime_error("Analysis failed deliberately");
    };
    BOOST_TEST(runLanguageServer(input, output, errors, analyzer) == 0);
    const auto messages = responses(output.str());
    BOOST_REQUIRE(messages.size() == 4U);
    BOOST_TEST(messages[1].at("method").as_string() == "window/showMessage");
    BOOST_TEST(messages[2].at("params").as_object().at("diagnostics").as_array().size() == 1U);
    BOOST_TEST(errors.str().find("Analysis failed deliberately") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(converts_utf8_columns_to_utf16_with_crlf)
{
    TestDirectory directory("nomad_lsp_utf16");
    const auto uri = uriFor(directory.getPath() / "unicode name.nomad");
    const auto text = NomadString("value = 1\r\ntext = \"") + "\xF0\x9F\x98\x80" + "\" + @";
    const auto diagnostics = analyzeLanguageDocuments({{uri, {text, 1}}});
    BOOST_REQUIRE(diagnostics.contains(uri));
    const auto& values = diagnostics.at(uri);
    BOOST_REQUIRE(values.size() == 1U);
    const auto& position = values[0].as_object().at("range").as_object().at("start").as_object();
    BOOST_TEST(position.at("line").as_uint64() == 1U);
    BOOST_TEST(position.at("character").as_uint64() == 14U);
}

BOOST_AUTO_TEST_CASE(diagnostics_without_columns_start_at_the_beginning_of_the_line)
{
    TestDirectory directory("nomad_lsp_line_only");
    const auto uri = uriFor(directory.getPath() / "answer.nomad");
    const auto diagnostics = analyzeLanguageDocuments({{uri, {"value = 1\nreturn missing", 1}}});
    BOOST_REQUIRE(diagnostics.contains(uri));
    BOOST_REQUIRE(diagnostics.at(uri).size() == 1U);
    const auto& position = diagnostics.at(uri)[0].as_object().at("range").as_object().at("start").as_object();
    BOOST_TEST(position.at("line").as_uint64() == 1U);
    BOOST_TEST(position.at("character").as_uint64() == 0U);
}

BOOST_AUTO_TEST_CASE(project_analysis_uses_disk_and_multiple_unsaved_buffers)
{
    TestDirectory directory("nomad_lsp_project");
    directory.write("nomad.toml", R"(schema = 1
[project]
name = "LSP test"
identifier = "org.nomad.lsp"
version = "0.1.0"
executable = "lsp-test"
[game]
entry = "init"
[nomad]
version = "0.1.0"
modules = ["game"]
[resources]
directory = "res"
[scripts]
directories = ["res/scripts", "res/mods"]
)");
    const auto init = directory.write("res/scripts/init.nomad", "value = helpers.answer\nprint \"ready\"");
    const auto answer = directory.write("res/mods/helpers/answer.nomad", "return missing");
    const auto initUri = uriFor(init);
    const auto answerUri = uriFor(answer);
    LanguageDocuments documents{{initUri, {"value = helpers.answer\nprint \"ready\"", 1}}};
    const auto diskErrors = analyzeLanguageDocuments(documents);
    BOOST_TEST(!diskErrors.empty());
    documents[answerUri] = {"return 42", 2};
    BOOST_TEST(analyzeLanguageDocuments(documents).empty());
    documents[answerUri] = {"return unknown", 3};
    const auto editorErrors = analyzeLanguageDocuments(documents);
    BOOST_REQUIRE(editorErrors.contains(answerUri));
    BOOST_REQUIRE(!editorErrors.at(answerUri).empty());
}

BOOST_AUTO_TEST_CASE(completion_and_hover_use_api_metadata_on_incomplete_unsaved_text)
{
    TestDirectory directory("nomad_lsp_completion");
    const auto uri = uriFor(directory.getPath() / "answer.nomad");
    const auto text = NomadString("math.fl\r\nprint \"") + "\xF0\x9F\x98\x80" +
        "\"\r\nvalue = \"" + "\xF0\x9F\x98\x80" +
        "\" + toFloat 1\r\n# math.fl\r\ntext = \"math.fl\"\r\nunknown";
    const auto query = [&](const int id, const char* method, const int line, const int character) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", method},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", line}, {"character", character}}}}}});
    };
    const auto change = json::object{{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
        {"params", {{"textDocument", {{"uri", uri}, {"version", 2}}},
            {"contentChanges", json::array{json::object{{"text", "math.ce"}}}}}}};
    std::istringstream input(start() + frame(openDocument(uri, text)) +
        query(10, "textDocument/completion", 0, 7) +
        query(11, "textDocument/hover", 2, 19) +
        query(12, "textDocument/completion", 3, 9) +
        query(13, "textDocument/hover", 4, 12) +
        query(14, "textDocument/hover", 5, 3) +
        query(15, "textDocument/hover", 1, 4) +
        query(16, "textDocument/completion", 0, 100) +
        query(18, "textDocument/completion", 0, 0) +
        frame(change) + query(17, "textDocument/completion", 0, 7) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    const auto messages = responses(output.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : messages) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    const auto& capabilities = replies.at(1).at("result").as_object().at("capabilities").as_object();
    BOOST_TEST(capabilities.at("hoverProvider").as_bool());
    BOOST_TEST(capabilities.contains("completionProvider"));
    const auto& items = replies.at(10).at("result").as_object().at("items").as_array();
    BOOST_REQUIRE(items.size() == 1U);
    const auto& item = items[0].as_object();
    BOOST_TEST(item.at("label").as_string() == "math.floor");
    BOOST_TEST(!item.at("documentation").as_object().at("value").as_string().empty());
    const auto& edit = item.at("textEdit").as_object();
    BOOST_TEST(edit.at("newText").as_string() == "math.floor");
    BOOST_TEST(edit.at("range").as_object().at("start").as_object().at("character").as_int64() == 0);
    BOOST_TEST(edit.at("range").as_object().at("end").as_object().at("character").as_int64() == 7);
    const auto& hover = replies.at(11).at("result").as_object();
    const auto markdown = NomadString(hover.at("contents").as_object().at("value").as_string());
    BOOST_TEST(markdown.find("toFloat") != NomadString::npos);
    BOOST_TEST(markdown.find("---") != NomadString::npos);
    BOOST_TEST(hover.at("range").as_object().at("start").as_object().at("character").as_int64() == 15);
    BOOST_TEST(hover.at("range").as_object().at("end").as_object().at("character").as_int64() == 22);
    std::set<NomadString> labels;
    for (const auto& value : replies.at(18).at("result").as_object().at("items").as_array()) {
        labels.insert(NomadString(value.as_object().at("label").as_string()));
    }
    BOOST_TEST(labels.contains("if"));
    BOOST_TEST(!labels.contains("int"));
    BOOST_TEST(!labels.contains("game.createScene"));
    BOOST_TEST(replies.at(12).at("result").as_object().at("items").as_array().empty());
    BOOST_TEST(replies.at(13).at("result").is_null());
    BOOST_TEST(replies.at(14).at("result").is_null());
    const auto logDocumentation = json::serialize(replies.at(15).at("result"));
    BOOST_TEST(logDocumentation.find("$file") == NomadString::npos);
    BOOST_TEST(logDocumentation.find("$line") == NomadString::npos);
    BOOST_TEST(replies.at(16).at("error").as_object().at("code").as_int64() == -32602);
    const auto& updated = replies.at(17).at("result").as_object().at("items").as_array();
    BOOST_REQUIRE(updated.size() == 1U);
    BOOST_TEST(updated[0].as_object().at("label").as_string() == "math.ceiling");
}

BOOST_AUTO_TEST_CASE(project_completion_includes_engine_api_without_compiling_the_script)
{
    TestDirectory directory("nomad_lsp_engine_completion");
    directory.write("nomad.toml", R"(schema = 1
[project]
name = "LSP completion"
identifier = "org.nomad.completion"
version = "0.1.0"
executable = "completion"
[game]
entry = "init"
[nomad]
version = "0.1.0"
modules = ["game"]
[scripts]
directories = ["res/scripts"]
[resources]
directory = "res"
)");
    const auto uri = uriFor(directory.write("res/scripts/init.nomad", "game."));
    const auto request = [&](const int id, const char* method, const int character) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", method},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", 0}, {"character", character}}}}}});
    };
    std::istringstream input(start() + frame(openDocument(uri, "game.createScene")) +
        request(10, "textDocument/completion", 5) + request(11, "textDocument/hover", 8) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    const auto messages = responses(output.str());
    BOOST_REQUIRE(messages.size() == 5U);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    const auto& items = messages[2].at("result").as_object().at("items").as_array();
    BOOST_REQUIRE(!items.empty());
    for (const auto& item : items) {
        BOOST_TEST(NomadString(item.as_object().at("label").as_string()).starts_with("game."));
        BOOST_TEST(item.as_object().at("textEdit").as_object().at("range").as_object()
            .at("end").as_object().at("character").as_int64() == 16);
    }
    const auto hoverText = json::serialize(messages[3].at("result"));
    BOOST_TEST(hoverText.find("game.createScene") != NomadString::npos);
    BOOST_TEST(errors.str().empty());
}

BOOST_AUTO_TEST_CASE(project_analysis_and_completion_respect_configured_modules)
{
    TestDirectory directory("nomad_lsp_system_project");
    directory.write("nomad.toml", R"(schema = 1
[project]
name = "System project"
identifier = "org.nomad.system-project"
version = "0.1.0"
executable = "system-project"
[nomad]
version = "0.1.0"
modules = ["system"]
[scripts]
directories = ["res/scripts"]
[resources]
directory = "res"
)");
    const auto valid = NomadString("value = math.floor 1.5\nprint \"ready\"\nreturn value");
    const auto uri = uriFor(directory.write("res/scripts/init.nomad", valid));
    BOOST_TEST(analyzeLanguageDocuments({{uri, {valid, 1}}}).empty());
    const auto diagnostics = analyzeLanguageDocuments({{uri, {"game.createScene", 2}}});
    BOOST_REQUIRE(diagnostics.contains(uri));
    BOOST_TEST(!diagnostics.at(uri).empty());
    const auto query = [&](const int id, const int line, const int character) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", "textDocument/completion"},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", line}, {"character", character}}}}}});
    };
    std::istringstream input(start() + frame(openDocument(uri, "game.\nmath.fl")) +
        query(10, 0, 5) + query(11, 1, 7) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    // Unknown receivers retain native candidates, but must not expose unconfigured game APIs.
    for (const auto& item : replies.at(10).at("result").as_object().at("items").as_array()) {
        const auto& candidate = item.as_object();
        BOOST_TEST(!NomadString(candidate.at("label").as_string()).starts_with("game."));
        const auto kind = candidate.at("kind").as_int64();
        BOOST_TEST((kind == 2 || kind == 10));
    }
    const auto& items = replies.at(11).at("result").as_object().at("items").as_array();
    BOOST_REQUIRE(items.size() == 1U);
    BOOST_TEST(items[0].as_object().at("label").as_string() == "math.floor");
}

BOOST_AUTO_TEST_CASE(project_symbols_follow_disk_editor_changes_and_close)
{
    TestDirectory directory("nomad_lsp_project_symbols");
    directory.write("nomad.toml", R"(schema = 1
[project]
name = "Project symbols"
identifier = "org.nomad.symbols"
version = "0.1.0"
executable = "symbols"
[game]
entry = "init"
[nomad]
version = "0.1.0"
modules = ["game"]
[scripts]
directories = ["res/scripts"]
[resources]
directory = "res"
)");
    const auto initUri = uriFor(directory.write("res/scripts/init.nomad", "print \"ready\""));
    const auto libraryUri = uriFor(directory.write("res/scripts/helpers/library.nomad",
        "fun doubleValue value:int\nreturn value * 2\nend"));
    const auto request = [&](const int id, const char* method, const int character) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", method},
            {"params", {{"textDocument", {{"uri", initUri}}},
                {"position", {{"line", 0}, {"character", character}}}}}});
    };
    const auto change = [&](const NomadString& uri, const int version, const NomadString& text) {
        return frame({{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
            {"params", {{"textDocument", {{"uri", uri}, {"version", version}}},
                {"contentChanges", json::array{json::object{{"text", text}}}}}}});
    };
    std::istringstream input(start() + frame(openDocument(initUri, "doubleValue")) +
        request(10, "textDocument/completion", 0) + request(11, "textDocument/hover", 4) +
        frame(openDocument(libraryUri, "fun tripleValue value:int\nreturn value * 3\nend")) +
        request(12, "textDocument/completion", 0) +
        change(libraryUri, 2, "fun quadrupleValue value:int\nreturn value * 4\nend") +
        request(13, "textDocument/completion", 0) +
        frame({{"jsonrpc", "2.0"}, {"method", "textDocument/didClose"},
            {"params", {{"textDocument", {{"uri", libraryUri}}}}}}) +
        request(14, "textDocument/completion", 0) +
        change(initUri, 2, "helpers.lib") + request(15, "textDocument/completion", 11) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    const auto labels = [&](const int id) {
        std::set<NomadString> names;
        for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
            names.emplace(item.as_object().at("label").as_string());
        }
        return names;
    };
    BOOST_TEST(labels(10).contains("doubleValue"));
    BOOST_TEST(labels(10).contains("helpers.library"));
    const auto hover = json::serialize(replies.at(11).at("result"));
    BOOST_TEST(hover.find("value:int") != NomadString::npos);
    BOOST_TEST(hover.find("Defined in") != NomadString::npos);
    BOOST_TEST(labels(12).contains("tripleValue"));
    BOOST_TEST(!labels(12).contains("doubleValue"));
    BOOST_TEST(labels(13).contains("quadrupleValue"));
    BOOST_TEST(!labels(13).contains("tripleValue"));
    BOOST_TEST(labels(14).contains("doubleValue"));
    BOOST_TEST(!labels(14).contains("quadrupleValue"));
    BOOST_TEST(labels(15).contains("helpers.library"));
}

BOOST_AUTO_TEST_CASE(class_member_scopes_expose_parameters_locals_and_receiver)
{
    TestDirectory directory("nomad_lsp_member_scopes");
    const auto uri = uriFor(directory.getPath() / "counter.nomad");
    const auto text =
        "class Counter\nvalue = 0\n"
        "init amount:int\nlocal = amount + 1\nthis.value = local\nreceiver = this\nend\n"
        "fun read delta:int\nresult = this.value + delta\nreturn result\nend\nend\n"
        "counter = new Counter 4\nreturn counter.read 3";
    const auto query = [&](const int id, const char* method, const int line, const int character) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", method},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", line}, {"character", character}}}}}});
    };
    std::istringstream input(start() + frame(openDocument(uri, text)) +
        query(10, "textDocument/completion", 4, 0) +
        query(11, "textDocument/completion", 9, 0) +
        query(12, "textDocument/hover", 3, 10) +
        query(13, "textDocument/hover", 8, 24) +
        query(14, "textDocument/hover", 5, 12) +
        query(15, "textDocument/completion", 13, 0) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    const auto labels = [&](const int id) {
        std::set<NomadString> names;
        for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
            names.emplace(item.as_object().at("label").as_string());
        }
        return names;
    };
    BOOST_TEST(labels(10).contains("amount"));
    BOOST_TEST(labels(10).contains("local"));
    BOOST_TEST(labels(10).contains("this"));
    BOOST_TEST(!labels(10).contains("delta"));
    BOOST_TEST(labels(11).contains("delta"));
    BOOST_TEST(labels(11).contains("result"));
    BOOST_TEST(labels(11).contains("this"));
    BOOST_TEST(!labels(11).contains("amount"));
    BOOST_TEST(!labels(15).contains("this"));
    BOOST_TEST(!labels(15).contains("delta"));
    BOOST_TEST(json::serialize(replies.at(12).at("result")).find("amount:int") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(13).at("result")).find("delta:int") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(14).at("result")).find("this:Counter") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(script_member_completion_filters_owners_and_hover_lists_all_overloads)
{
    TestDirectory directory("nomad_lsp_script_members");
    const auto uri = uriFor(directory.getPath() / "members.nomad");
    const NomadString source =
        "class Counter\nlabel = \"counter\"\n"
        "init number:int\nthis.value = number\nend\n"
        "fun read\nreturn this.value\nend\n"
        "fun read delta:int\nreturn this.value + delta\nend\n"
        "fun read suffix:string\nreturn $\"{this.label}{suffix}\"\nend\n"
        "prop doubled\nreturn this.value * 2\nset\nthis.value = value / 2\nend\nend\n"
        "class Other\notherOnly = true\n"
        "fun read factor:float\nreturn factor + 0.5\nend\nend\n"
        "class Owner\nchild = new Counter 2\nend\n"
        "counter = new Counter 4\nother = new Other\nowner = new Owner\n"
        "text = counter.label\ntrimmed = counter.label.trim\n"
        "nested = owner.child.read\nreadValue = counter.read\notherValue = other.read 1.0\n"
        "return counter.value";
    const auto diagnostics = analyzeLanguageDocuments({{uri, {source, 1}}});
    BOOST_REQUIRE_MESSAGE(diagnostics.empty(), (diagnostics.empty() ? "" : json::serialize(diagnostics.begin()->second)));
    const auto query = [&](const int id, const char* method, const NomadString& word, const std::size_t offset) {
        return symbolRequest(id, method, uri, source, word, offset);
    };
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        query(10, "textDocument/completion", "counter.read", 8) +
        query(11, "textDocument/hover", "counter.read", 10) +
        query(12, "textDocument/hover", "counter.label\n", 10) +
        query(13, "textDocument/completion", "owner.child.read", 12) +
        query(14, "textDocument/completion", "counter.label.trim", 14) +
        query(15, "textDocument/completion", "this.value = number", 5) +
        query(16, "textDocument/hover", "this.value = number", 7) +
        query(17, "textDocument/completion", "counter = new Counter", 0) +
        query(18, "textDocument/hover", "other.read 1.0", 8) +
        query(19, "textDocument/completion", "other.read 1.0", 6) +
        query(20, "textDocument/hover", "counter.value", 10) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    const std::set<NomadString> signatures{
        "Counter.read -> int", "Counter.read delta:int -> int", "Counter.read suffix:string -> string"
    };
    for (const auto id : {10, 13, 15}) {
        std::set<NomadString> methodDetails;
        std::set<NomadString> names;
        const auto receiver = id == 10 ? NomadString{"counter"} : id == 13 ? NomadString{"owner.child"} : NomadString{"this"};
        for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
            const auto& candidate = item.as_object();
            const NomadString name{candidate.at("label").as_string()};
            names.insert(name);
            BOOST_TEST(name.find('$') == NomadString::npos);
            BOOST_TEST(candidate.at("textEdit").as_object().at("newText").as_string() == receiver + "." + name);
            BOOST_TEST(candidate.at("filterText").as_string() == receiver + "." + name);
            if (name == "read") {
                BOOST_TEST(candidate.at("kind").as_int64() == 2);
                methodDetails.emplace(candidate.at("detail").as_string());
            }
            if (name == "value") {
                BOOST_TEST(candidate.at("kind").as_int64() == 6);
                BOOST_TEST(candidate.at("detail").as_string() == "Counter.value:int");
            }
            if (name == "doubled") {
                BOOST_TEST(candidate.at("kind").as_int64() == 10);
                BOOST_TEST(candidate.at("detail").as_string() == "Counter.doubled:int");
            }
        }
        BOOST_TEST(methodDetails == signatures, boost::test_tools::per_element());
        BOOST_TEST(names.contains("value"));
        BOOST_TEST(names.contains("doubled"));
        BOOST_TEST(names.contains("label"));
        BOOST_TEST(!names.contains("otherOnly"));
        BOOST_TEST(!names.contains("trim"));
        BOOST_TEST(!names.contains("init"));
    }
    const auto hover = json::serialize(replies.at(11).at("result"));
    for (const auto& signature : signatures) BOOST_TEST(hover.find(signature) != NomadString::npos);
    BOOST_TEST(hover.find("Other.read") == NomadString::npos);
    BOOST_TEST(hover.find("Defined in") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(12).at("result")).find("Counter.label:string") != NomadString::npos);
    for (const auto id : {16, 20}) {
        BOOST_TEST(json::serialize(replies.at(id).at("result")).find("Counter.value:int") != NomadString::npos);
    }
    auto trimFound = false;
    for (const auto& item : replies.at(14).at("result").as_object().at("items").as_array()) {
        const auto& candidate = item.as_object();
        BOOST_TEST(NomadString(candidate.at("detail").as_string()).starts_with("string."));
        if (candidate.at("label").as_string() == "trim") trimFound = true;
    }
    BOOST_TEST(trimFound);
    for (const auto& item : replies.at(17).at("result").as_object().at("items").as_array()) {
        const auto& name = item.as_object().at("label").as_string();
        BOOST_TEST(name != "value");
        BOOST_TEST(name != "label");
        BOOST_TEST(name != "read");
    }
    const auto otherHover = json::serialize(replies.at(18).at("result"));
    BOOST_TEST(otherHover.find("Other.read factor:float -> float") != NomadString::npos);
    BOOST_TEST(otherHover.find("Counter.read") == NomadString::npos);
    for (const auto& item : replies.at(19).at("result").as_object().at("items").as_array()) {
        BOOST_TEST(NomadString(item.as_object().at("detail").as_string()).starts_with("Other."));
    }
}

BOOST_AUTO_TEST_CASE(script_member_recovery_keeps_overloads_and_refreshes_unsaved_definitions)
{
    TestDirectory directory("nomad_lsp_script_member_recovery");
    const auto uri = uriFor(directory.getPath() / "members.nomad");
    const NomadString original =
        "class Counter\nvalue = 2\n"
        "fun read\nreturn this.value\nend\n"
        "fun read amount:int\nreturn this.value + amount\nend\nend\n"
        "counter = new Counter\ncounter.";
    const NomadString edited =
        "class Counter\nlabel = \"updated\"\n"
        "fun read text:string\nreturn $\"{this.label}{text}\"\nend\n"
        "fun read first:string second:string\nreturn $\"{this.label}{first}{second}\"\nend\nend\n"
        "counter = new Counter\ncounter.";
    const auto change = [&](const NomadString& source, const int version) {
        return frame({{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
            {"params", {{"textDocument", {{"uri", uri}, {"version", version}}},
                {"contentChanges", json::array{json::object{{"text", source}}}}}}});
    };
    const auto valid = edited.substr(0, edited.size() - 8) + "result = counter.read \"x\"";
    const NomadString unresolved = "class Broken\nfun read amount:int\nreturn this.read amount\nend\nend";
    const auto unknown = original.substr(0, original.size() - 8) + "missing.read 1";
    std::istringstream input(start() + frame(openDocument(uri, original)) +
        symbolRequest(10, "textDocument/completion", uri, original, "counter.", 8) +
        change(edited, 2) + symbolRequest(11, "textDocument/completion", uri, edited, "counter.", 8) +
        change(valid, 3) + symbolRequest(12, "textDocument/hover", uri, valid, "counter.read", 10) +
        change(unresolved, 4) + symbolRequest(13, "textDocument/hover", uri, unresolved, "this.read", 7) +
        change(unknown, 5) + symbolRequest(14, "textDocument/completion", uri, unknown, "missing.read", 8) +
        symbolRequest(15, "textDocument/hover", uri, unknown, "missing.read", 10) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    for (const auto id : {10, 11}) {
        auto methods = 0;
        auto fieldFound = false;
        for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
            const auto& candidate = item.as_object();
            const NomadString name{candidate.at("label").as_string()};
            const NomadString detail{candidate.at("detail").as_string()};
            BOOST_TEST(name.find('$') == NomadString::npos);
            if (name == "read") {
                ++methods;
                BOOST_TEST(detail.ends_with(id == 10 ? " -> int" : " -> string"));
            } else {
                BOOST_TEST(name == (id == 10 ? "value" : "label"));
                BOOST_TEST(detail == (id == 10 ? "Counter.value:int" : "Counter.label:string"));
                fieldFound = true;
            }
        }
        BOOST_TEST(methods == 2);
        BOOST_TEST(fieldFound);
    }
    const auto hover = json::serialize(replies.at(12).at("result"));
    BOOST_TEST(hover.find("Counter.read text:string -> string") != NomadString::npos);
    BOOST_TEST(hover.find("Counter.read first:string second:string -> string") != NomadString::npos);
    BOOST_TEST(hover.find("amount:int") == NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(13).at("result")).find("Broken.read amount:int -> unknown") != NomadString::npos);
    auto unknownMethods = 0;
    for (const auto& item : replies.at(14).at("result").as_object().at("items").as_array()) {
        if (NomadString(item.as_object().at("detail").as_string()).starts_with("Counter.read")) ++unknownMethods;
    }
    BOOST_TEST(unknownMethods == 2);
    BOOST_TEST(replies.at(15).at("result").is_null());
}

BOOST_AUTO_TEST_CASE(project_script_member_catalog_tracks_qualified_types_and_other_open_buffers)
{
    TestDirectory directory("nomad_lsp_project_class_members");
    directory.write("nomad.toml", R"(schema = 1
[project]
name = "Class members"
identifier = "org.nomad.class-members"
version = "0.1.0"
executable = "members"
[nomad]
version = "0.1.0"
modules = ["system"]
[scripts]
directories = ["res/scripts"]
[resources]
directory = "res"
)");
    const auto libraryUri = uriFor(directory.write("res/scripts/types.nomad",
        "hub model\nclass Record\nname = \"disk\"\nfun describe\nreturn this.name\nend\nend\nend"));
    const NomadString source = "record = new model.Record\nrecord.";
    const auto uri = uriFor(directory.write("res/scripts/main.nomad", source));
    const NomadString edited =
        "hub model\nclass Record\nscore = 5\nfun describe amount:int\nreturn this.score + amount\nend\nend\nend";
    const auto query = [&](const int id) {
        return symbolRequest(id, "textDocument/completion", uri, source, "record.", 7);
    };
    std::istringstream input(start() + frame(openDocument(uri, source)) + query(10) +
        frame(openDocument(libraryUri, edited)) + query(11) +
        frame({{"jsonrpc", "2.0"}, {"method", "textDocument/didClose"},
            {"params", {{"textDocument", {{"uri", libraryUri}}}}}}) + query(12) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    auto replies = 0;
    for (const auto& message : responses(output.str())) {
        if (!message.contains("id") || message.at("id").as_int64() < 10) continue;
        const auto editedBuffer = message.at("id").as_int64() == 11;
        std::set<NomadString> details;
        for (const auto& item : message.at("result").as_object().at("items").as_array()) {
            details.emplace(item.as_object().at("detail").as_string());
        }
        BOOST_TEST(details.size() == 2U);
        BOOST_TEST(details.contains(editedBuffer ? "model.Record.score:int" : "model.Record.name:string"));
        BOOST_TEST(details.contains(editedBuffer ? "model.Record.describe amount:int -> int" : "model.Record.describe -> string"));
        ++replies;
    }
    BOOST_TEST(replies == 3);
}

BOOST_AUTO_TEST_CASE(standalone_symbols_remain_isolated_between_documents)
{
    TestDirectory directory("nomad_lsp_standalone_symbols");
    const auto firstUri = uriFor(directory.getPath() / "first.nomad");
    const auto secondUri = uriFor(directory.getPath() / "second.nomad");
    const auto request = [&](const int id, const NomadString& uri) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", "textDocument/completion"},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", 0}, {"character", 0}}}}}});
    };
    std::istringstream input(start() +
        frame(openDocument(firstUri, "fun firstFunction count:int\nreturn count\nend\nunknown")) +
        frame(openDocument(secondUri, "fun secondFunction\nend")) +
        request(10, firstUri) + request(11, secondUri) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    for (const auto& message : responses(output.str())) {
        if (!message.contains("id") || message.at("id").as_int64() < 10) continue;
        const auto first = message.at("id").as_int64() == 10;
        const auto serialized = json::serialize(message.at("result"));
        BOOST_TEST(serialized.find(first ? "firstFunction" : "secondFunction") != NomadString::npos);
        BOOST_TEST(serialized.find(first ? "secondFunction" : "firstFunction") == NomadString::npos);
    }
}

BOOST_AUTO_TEST_CASE(completion_includes_variables_namespaces_and_native_candidates)
{
    TestDirectory directory("nomad_lsp_member_suggestions");
    directory.write("nomad.toml", R"(schema = 1
[project]
name = "Member suggestions"
identifier = "org.nomad.members"
version = "0.1.0"
executable = "members"
[game]
entry = "init"
[nomad]
version = "0.1.0"
modules = ["game"]
[scripts]
directories = ["res/scripts"]
[resources]
directory = "res"
)");
    const auto uri = uriFor(directory.write("res/scripts/init.nomad", ""));
    const auto text = NomadString("\nthis.\nvalue.tr\nali\nthis.name.\nthis.name.tr");
    NomadString requests;
    const std::vector<int> characters{0, 5, 8, 3, 10, 12};
    for (auto line = 0; line < 6; ++line) {
        const auto character = characters[static_cast<std::size_t>(line)];
        requests += frame({{"jsonrpc", "2.0"}, {"id", 10 + line}, {"method", "textDocument/completion"},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", line}, {"character", character}}}}}});
    }
    std::istringstream input(start() + frame(openDocument(uri, text)) + requests + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::array> results;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id") && message.at("id").as_int64() >= 10) {
            results.emplace(message.at("id").as_int64(),
                message.at("result").as_object().at("items").as_array());
        }
    }
    std::set<NomadString> blankLabels;
    for (const auto& item : results.at(10)) blankLabels.emplace(item.as_object().at("label").as_string());
    BOOST_TEST(blankLabels.contains("game."));
    BOOST_TEST(blankLabels.contains("this."));
    BOOST_TEST(!blankLabels.contains("alignment"));
    auto variableFound = false;
    for (const auto& item : results.at(11)) {
        const auto& value = item.as_object();
        if (value.at("kind").as_int64() == 6) {
            variableFound = true;
            BOOST_TEST(NomadString(value.at("label").as_string()).starts_with("this."));
            BOOST_TEST(blankLabels.contains(NomadString(value.at("label").as_string())));
        }
    }
    BOOST_TEST(variableFound);
    auto trimFound = false;
    for (const auto& item : results.at(12)) {
        const auto& value = item.as_object();
        if (value.at("label").as_string() == "trim") {
            trimFound = true;
            BOOST_TEST(value.at("textEdit").as_object().at("newText").as_string() == "value.trim");
            BOOST_TEST(value.at("filterText").as_string() == "value.trim");
            BOOST_TEST(NomadString(value.at("detail").as_string()).starts_with("string.trim"));
        }
    }
    BOOST_TEST(trimFound);
    BOOST_REQUIRE(!results.at(13).empty());
    BOOST_TEST(results.at(13)[0].as_object().at("label").as_string() == "alignment");
    for (const auto id : {14, 15}) {
        BOOST_REQUIRE(!results.at(id).empty());
        auto nameTrimFound = false;
        for (const auto& item : results.at(id)) {
            const auto& value = item.as_object();
            const auto replacement = NomadString(value.at("textEdit").as_object().at("newText").as_string());
            BOOST_TEST(replacement.starts_with("this.name."));
            BOOST_TEST(value.at("filterText").as_string() == replacement);
            if (value.at("label").as_string() == "trim") nameTrimFound = true;
        }
        BOOST_TEST(nameTrimFound);
    }
}

BOOST_AUTO_TEST_CASE(loop_completion_shows_ordinary_bindings_but_not_hidden_iterators)
{
    TestDirectory directory("nomad_lsp_loop_scope");
    const auto uri = uriFor(directory.getPath() / "loops.nomad");
    const NomadString source =
        "total = 0\n"
        "for value in range 1 4\n"
        "    total = total + value\n"
        "end\n"
        "total = total + 1";
    const auto query = [&](const int id, const int line) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", "textDocument/completion"},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", line}, {"character", 0}}}}}});
    };
    std::istringstream input(start() + frame(openDocument(uri, source)) +
        query(10, 2) + query(11, 4) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    for (const auto& message : responses(output.str())) {
        if (!message.contains("id")) continue;
        const auto id = message.at("id").as_int64();
        if (id != 10 && id != 11) continue;
        auto found = false;
        for (const auto& item : message.at("result").as_object().at("items").as_array()) {
            const NomadString name{item.as_object().at("label").as_string()};
            BOOST_TEST(name.find('@') == NomadString::npos);
            if (name == "value") found = true;
        }
        BOOST_TEST(found);
    }
}

BOOST_AUTO_TEST_CASE(local_completion_uses_compiler_scope_and_types_on_an_incomplete_line)
{
    TestDirectory directory("nomad_lsp_local_symbols");
    const auto uri = uriFor(directory.getPath() / "locals.nomad");
    const auto text = NomadString(
        "fun first title:string\n"
        "name = title\n"
        "count = 42\n"
        "name.\n"
        "end\n"
        "fun second other:int\n"
        "value = other + 1\n"
        "end");
    const auto query = [&](const int id, const char* method, const int line, const int character) {
        return frame({{"jsonrpc", "2.0"}, {"id", id}, {"method", method},
            {"params", {{"textDocument", {{"uri", uri}}},
                {"position", {{"line", line}, {"character", character}}}}}});
    };
    const auto change = [&](const int version, const NomadString& source) {
        return frame({{"jsonrpc", "2.0"}, {"method", "textDocument/didChange"},
            {"params", {{"textDocument", {{"uri", uri}, {"version", version}}},
                {"contentChanges", json::array{json::object{{"text", source}}}}}}});
    };
    const auto valid = NomadString(
        "fun first title:string\n"
        "name = title\n"
        "count = 42\n"
        "name = name.trim\n"
        "end\n"
        "fun second other:int\n"
        "value = other + 1\n"
        "end");
    std::istringstream input(start() + frame(openDocument(uri, text)) +
        query(10, "textDocument/completion", 3, 5) +
        change(2, valid) + query(11, "textDocument/completion", 3, 0) +
        query(12, "textDocument/hover", 3, 2) + query(13, "textDocument/hover", 3, 14) +
        query(14, "textDocument/completion", 6, 0) +
        change(3, "fun first title:string\ncount = 42\ncount.\nend") +
        query(16, "textDocument/completion", 2, 6) +
        change(4, "fun first title:string\ntitle.\nend") +
        query(17, "textDocument/completion", 1, 6) +
        change(5, "name = \"Nomad\"\nname.length.\n") +
        query(18, "textDocument/completion", 1, 12) +
        change(6, "name = \"Nomad\"\ncount = name.length\n") +
        query(19, "textDocument/hover", 1, 16) +
        change(7, "name = 42\nname.\n") +
        query(20, "textDocument/completion", 1, 5) +
        change(8, valid) + query(21, "textDocument/completion", 0, 12) + finish());
    std::ostringstream output;
    std::ostringstream errors;
    BOOST_TEST(runLanguageServer(input, output, errors, [](const auto&) { return LanguageDiagnostics{}; }) == 0);
    BOOST_REQUIRE_MESSAGE(errors.str().empty(), errors.str());
    std::map<std::int64_t, json::object> replies;
    for (const auto& message : responses(output.str())) {
        if (message.contains("id")) replies.emplace(message.at("id").as_int64(), message);
    }
    const auto labels = [&](const int id) {
        std::set<NomadString> names;
        for (const auto& item : replies.at(id).at("result").as_object().at("items").as_array()) {
            names.emplace(item.as_object().at("label").as_string());
        }
        return names;
    };
    BOOST_TEST(labels(10).contains("trim"));
    BOOST_TEST(labels(10).contains("length"));
    BOOST_TEST(!labels(10).contains("play"));
    BOOST_TEST(labels(11).contains("name"));
    BOOST_TEST(labels(11).contains("count"));
    BOOST_TEST(labels(11).contains("title"));
    BOOST_TEST(!labels(11).contains("other"));
    BOOST_TEST(labels(14).contains("other"));
    BOOST_TEST(!labels(14).contains("name"));
    BOOST_TEST(!labels(14).contains("title"));
    BOOST_TEST(json::serialize(replies.at(12).at("result")).find("name:string") != NomadString::npos);
    BOOST_TEST(json::serialize(replies.at(13).at("result")).find("string.trim") != NomadString::npos);
    BOOST_TEST(!labels(16).contains("trim"));
    BOOST_TEST(labels(17).contains("trim"));
    BOOST_TEST(!labels(17).contains("play"));
    BOOST_TEST(!labels(18).contains("trim"));
    BOOST_TEST(json::serialize(replies.at(19).at("result")).find("string.length:int") != NomadString::npos);
    BOOST_TEST(!labels(20).contains("trim"));
    BOOST_TEST(labels(21).contains("title"));
}

BOOST_AUTO_TEST_SUITE_END()
