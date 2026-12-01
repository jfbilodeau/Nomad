// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Runtime.hpp>

namespace nomad {

// Ids for variables types used in opcodes.
constexpr NomadId VARIABLE_TYPE_CONSTANT = -1;
constexpr NomadId VARIABLE_TYPE_DYNAMIC = -2;
constexpr NomadId VARIABLE_TYPE_FUNCTION = -3;

enum class IdentifierType {
    Unknown = 1,
    Keyword,
    Statement,
    NativeFunction,
    ScriptFunction,
    Delegate,
    Constant,
    DynamicVariable,
    ContextVariable,
    HubProperty,
    FunctionVariable,
    Parameter,
    Receiver,
};

struct IdentifierDefinition {
    IdentifierType identifierType = IdentifierType::Unknown;
    const Type* valueType = nullptr;
    union {
        CallableId nativeFunctionId = CallableId{};
        DelegateId delegateId;
        VariableId variableId;
        NomadId parameterId;
        ConstantId constantId;
        DynamicVariableId dynamicVariableId;
        ContextVariableId contextVariableId;
        PropertyId propertyId;
        CallableId functionId;
    };
};

}
