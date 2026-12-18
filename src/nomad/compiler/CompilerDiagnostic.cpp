// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/CompilerDiagnostic.hpp>

#include <nomad/script/FunctionResolution.hpp>
#include <nomad/script/Type.hpp>

#include <ostream>
#include <sstream>

namespace nomad {

void formatDiagnostic(const CompilerDiagnostic& diagnostic, std::ostream& stream) {
    stream << diagnostic.sourceName;
    if (diagnostic.line != NOMAD_INVALID_INDEX) {
        stream << ':' << std::to_string(diagnostic.line);
        if (diagnostic.column != NOMAD_INVALID_INDEX) {
            stream << ':' << std::to_string(diagnostic.column);
        }
    }
    if (!diagnostic.sourceName.empty() || diagnostic.line != NOMAD_INVALID_INDEX) {
        stream << ": ";
    }
    stream << (diagnostic.severity == CompilerDiagnosticSeverity::Error ? "error" : "warning")
        << ": " << diagnostic.message;
}

NomadString formatDiagnostic(const CompilerDiagnostic& diagnostic) {
    std::ostringstream stream;
    formatDiagnostic(diagnostic, stream);
    return stream.str();
}

NomadString describeResolveFailure(const NomadString& name, const ResolveResult& result) {
    if (!result.error.empty()) {
        return result.error;
    }

    NomadString argumentList;

    for (const auto* argumentType : result.argumentTypes) {
        if (argumentType == nullptr) {
            continue;
        }

        if (!argumentList.empty()) {
            argumentList += ", ";
        }

        argumentList += getTypeDisplayName(argumentType);
    }

    switch (result.status) {
    case ResolveStatus::Resolved:
        return {};
    case ResolveStatus::UnknownName:
        return "Unknown function '" + name + "'";
    case ResolveStatus::NoMatchingArity:
        return "No overload of '" + name + "' accepts " + std::to_string(result.argumentTypes.size()) + " argument(s)";
    case ResolveStatus::NoMatchingTypes:
        return "No overload of '" + name + "' accepts arguments (" + argumentList + ")";
    case ResolveStatus::Ambiguous:
        return "Ambiguous call to '" + name + "' with arguments (" + argumentList + ")";
    case ResolveStatus::UnresolvedSignature:
        return "Native function '" + name + "' has an unresolved signature";
    case ResolveStatus::UnresolvedArguments:
        return "Cannot determine argument types for '" + name + "'";
    }

    return {};
}

} // namespace nomad
