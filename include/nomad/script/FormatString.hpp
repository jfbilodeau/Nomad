// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/compiler/Identifier.hpp>

#include <nomad/script/Delegate.hpp>
#include <nomad/script/Variable.hpp>

#include <nomad/Nomad.hpp>

#include <vector>

namespace nomad {

// Forward declarations
class VirtualMachine;

struct DynamicFormatDiagnostic {
    NomadString message;
    NomadString sourceName;
    NomadIndex line;
    NomadIndex column;
    NomadIndex offset;
    NomadIndex length;
};

struct DynamicFormatResult {
    NomadString text;
    std::vector<DynamicFormatDiagnostic> diagnostics;
};

class FormatString {
    enum class SegmentType {
        Literal = 1,
        Variable,
        Expression,
        DelegateSignature,
    };

    struct Segment {
        SegmentType type;
        IdentifierType variableType;
        const Type* valueType;
        NomadId variableId;
        CallableId functionId;
        NomadString value;
        DelegateId delegateId = DelegateId::INVALID;
    };

public:
    explicit FormatString(const NomadString& formatString, CallableId functionId);
    ~FormatString();

    [[nodiscard]] const NomadString& getFormatString() const {
        return m_formatString;
    }

    [[nodiscard]] CallableId getFunctionId() const {
        return m_functionId;
    }

    void addLiteral(const NomadString& literal);
    void addVariable(IdentifierType identifierType, const Type* valueType, NomadId variableId);
    void addFunction(const Type* valueType, CallableId functionId);
    void addExpression(const Type* valueType, CallableId functionId);
    void addDelegateSignature(const Type* valueType, DelegateId delegateId);

    NomadString format(VirtualMachine* interpreter) const;

private:
    NomadString m_formatString;
    CallableId m_functionId;
    std::vector<Segment> m_segments;
};

} // nomad
