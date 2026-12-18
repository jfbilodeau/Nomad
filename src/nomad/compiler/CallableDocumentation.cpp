// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/CallableDocumentation.hpp>

#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/Runtime.hpp>

#include <algorithm>
#include <span>
#include <utility>

namespace nomad {

namespace {

NomadStringView trimDocumentationLabel(NomadStringView text) {
    const auto first = text.find_first_not_of(" \t");
    if (first == NomadStringView::npos) {
        return {};
    }

    const auto last = text.find_last_not_of(" \t");

    return text.substr(first, last - first + 1);
}

NomadString joinDocumentationLines(std::span<const NomadStringView> lines) {
    while (!lines.empty() && trimDocumentationLabel(lines.front()).empty()) {
        lines = lines.subspan(1);
    }

    while (!lines.empty() && trimDocumentationLabel(lines.back()).empty()) {
        lines = lines.first(lines.size() - 1);
    }

    auto text = NomadString{};
    for (auto index = NomadIndex{0}; index < lines.size(); ++index) {
        if (index != 0) {
            text += '\n';
        }

        text += lines[index];
    }

    return text;
}

} // namespace

std::optional<NomadString> getDeclarationDocumentation(
    const Tokenizer& source,
    const NomadIndex declarationLine
) {
    const auto lines = source.getDocumentationLines(declarationLine);
    if (lines.empty()) {
        return std::nullopt;
    }

    return joinDocumentationLines(lines);
}

bool parseCallableDocumentation(
    CompilerContext& context,
    const Tokenizer& source,
    const NomadIndex declarationLine,
    const CallableId callableId
) {
    const auto lines = source.getDocumentationLines(declarationLine);
    if (lines.empty()) {
        return true;
    }

    auto* runtime = context.getRuntime();
    const auto* callable = runtime->getCallable(callableId);
    if (callable == nullptr) {
        throw NomadBug("Documentation requires a registered callable");
    }

    const auto& parameters = callable->getParameters();
    auto separator = lines.size();
    const auto firstLine = declarationLine - lines.size();
    for (auto index = NomadIndex{0}; index < lines.size(); ++index) {
        if (trimDocumentationLabel(lines[index]) == "---") {
            if (separator != lines.size()) {
                context.addError(
                    "Callable documentation allows only one '---' separator",
                    source.getSourceName(),
                    firstLine + index,
                    1
                );

                return false;
            }

            separator = index;
        }
    }

    const auto documentationLines = std::span<const NomadStringView>(lines);
    const auto body = documentationLines.subspan(separator == lines.size() ? separator : separator + 1);
    auto parameterLines = std::vector<std::vector<NomadStringView>>(parameters.size());
    auto documented = std::vector<bool>(parameters.size(), false);
    auto returnLines = std::vector<NomadStringView>{};
    auto currentParameter = NOMAD_INVALID_INDEX;
    auto returnStarted = parameters.empty();
    for (const auto line : body) {
        if (returnStarted) {
            returnLines.push_back(line);

            continue;
        }

        if (trimDocumentationLabel(line).empty()) {
            if (currentParameter != NOMAD_INVALID_INDEX) {
                parameterLines[currentParameter].push_back(line);
            }

            continue;
        }

        const auto indented = line.starts_with(' ') || line.starts_with('\t');
        if (!indented && (line.starts_with("- ") || line.starts_with("-\t"))) {
            const auto colon = line.find(':');
            if (colon != NomadStringView::npos) {
                const auto name = trimDocumentationLabel(line.substr(1, colon - 1));
                const auto parameter = std::ranges::find(parameters, name, &Parameter::name);
                if (parameter == parameters.end()) {
                    context.addError(
                        "Unknown parameter '" + NomadString(name) + "' in callable documentation",
                        source.getSourceName(),
                        declarationLine,
                        1
                    );

                    return false;
                }

                currentParameter = static_cast<NomadIndex>(parameter - parameters.begin());
                if (documented[currentParameter]) {
                    context.addError(
                        "Duplicate documentation for parameter '" + NomadString(name) + "'",
                        source.getSourceName(),
                        declarationLine,
                        1
                    );

                    return false;
                }

                documented[currentParameter] = true;
                auto description = line.substr(colon + 1);
                const auto first = description.find_first_not_of(" \t");
                description = first == NomadStringView::npos ? NomadStringView{} : description.substr(first);
                parameterLines[currentParameter].push_back(description);

                continue;
            }
        }

        if (indented && currentParameter != NOMAD_INVALID_INDEX) {
            parameterLines[currentParameter].push_back(line);
        } else {
            returnStarted = true;
            returnLines.push_back(line);
        }
    }

    auto parameterDocumentation = std::vector<NomadString>(parameters.size());
    for (auto index = NomadIndex{0}; index < parameters.size(); ++index) {
        parameterDocumentation[index] = joinDocumentationLines(parameterLines[index]);
    }

    runtime->setCallableDocumentation(
        callableId,
        joinDocumentationLines(documentationLines.first(separator)),
        std::move(parameterDocumentation),
        joinDocumentationLines(returnLines)
    );

    return true;
}

} // namespace nomad
