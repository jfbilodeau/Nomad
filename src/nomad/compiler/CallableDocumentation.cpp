// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/CallableDocumentation.hpp>

#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/Runtime.hpp>

#include <algorithm>
#include <array>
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
    const auto returnSection = parameters.empty() ? NomadIndex{1} : NomadIndex{2};
    auto sections = std::array<std::vector<NomadStringView>, 3>{};
    auto section = NomadIndex{0};
    const auto firstLine = declarationLine - lines.size();
    for (auto index = NomadIndex{0}; index < lines.size(); ++index) {
        if (trimDocumentationLabel(lines[index]) == "---") {
            if (section == returnSection) {
                context.addError(
                    "Too many callable documentation sections",
                    source.getSourceName(),
                    firstLine + index,
                    1
                );

                return false;
            }

            ++section;
        } else {
            sections[section].push_back(lines[index]);
        }
    }

    auto parameterDocumentation = std::vector<NomadString>(parameters.size());
    if (!parameters.empty()) {
        auto parameterLines = std::vector<std::vector<NomadStringView>>(parameters.size());
        auto documented = std::vector<bool>(parameters.size(), false);
        auto currentParameter = NOMAD_INVALID_INDEX;
        for (const auto line : sections[1]) {
            const auto colon = line.find(':');
            if (colon != NomadStringView::npos) {
                const auto name = trimDocumentationLabel(line.substr(0, colon));
                const auto parameter = std::ranges::find(parameters, name, &Parameter::name);
                if (parameter != parameters.end()) {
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

            if (currentParameter == NOMAD_INVALID_INDEX) {
                if (!trimDocumentationLabel(line).empty()) {
                    context.addError(
                        "Parameter documentation must begin with a declared parameter name followed by ':'",
                        source.getSourceName(),
                        declarationLine,
                        1
                    );

                    return false;
                }
            } else {
                parameterLines[currentParameter].push_back(line);
            }
        }

        for (auto index = NomadIndex{0}; index < parameters.size(); ++index) {
            parameterDocumentation[index] = joinDocumentationLines(parameterLines[index]);
        }
    }

    runtime->setCallableDocumentation(
        callableId,
        joinDocumentationLines(sections[0]),
        std::move(parameterDocumentation),
        joinDocumentationLines(sections[returnSection])
    );

    return true;
}

} // namespace nomad
