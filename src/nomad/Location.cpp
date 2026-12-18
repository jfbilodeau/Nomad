// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/Location.hpp>

namespace nomad {

NomadString Location::getFunctionName() const {
    const auto signature = NomadStringView{function};
    auto end = signature.size();
    auto templateDepth = NomadIndex{0};
    for (auto index = NomadIndex{0}; index < signature.size(); ++index) {
        if (templateDepth == 0 && signature.substr(index).starts_with("::<")) {
            end = index;
            break;
        }

        if (signature[index] == '<') {
            ++templateDepth;
        } else if (signature[index] == '>' && templateDepth != 0) {
            --templateDepth;
        } else if (signature[index] == '(' && templateDepth == 0) {
            constexpr auto anonymousNamespace = NomadStringView{"(anonymous namespace)"};
            if (signature.substr(index).starts_with(anonymousNamespace)) {
                index += anonymousNamespace.size() - 1;
                continue;
            }

            end = index;
            break;
        }
    }

    NomadString name;
    templateDepth = 0;
    for (const auto character : signature.substr(0, end)) {
        if (character == '<') {
            ++templateDepth;
        } else if (character == '>' && templateDepth != 0) {
            --templateDepth;
        } else if (templateDepth == 0) {
            name += character;
        }
    }

    const auto scope = name.rfind("::");
    if (scope != NomadString::npos) {
        name.erase(0, scope + 2);
    }

    const auto space = name.find_last_of(" \t");
    if (space != NomadString::npos) {
        name.erase(0, space + 1);
    }

    return name.empty() ? "<global>" : name;
}

} // namespace nomad
