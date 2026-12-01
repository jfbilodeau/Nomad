// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/script/RuntimeValue.hpp>
#include <nomad/script/ValueType.hpp>

#include <vector>

namespace nomad {

// Forward declarations
class FunctionType;
class Type;

DeclareId(DelegateId);

struct DelegateParameter {
    NomadString name;
    TypeId typeId;
    NomadString typeName;
};

struct DelegateDefinition {
    DelegateId id;
    NomadString name;
    std::vector<DelegateParameter> parameters;
    NomadString doc;
    const FunctionType* callbackType = nullptr;
};

const NomadString DELEGATE_TYPE_NAME = "delegate";
class DelegateType final : public ValueType {
public:
    void initValue(RuntimeValue* value) const override;
    DelegateType(Runtime* runtime, TypeId id, const DelegateDefinition* declaration);

    [[nodiscard]] NomadString getTypeName() const override;
    [[nodiscard]] const DelegateType* asDelegate() const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
    [[nodiscard]] bool sameType(const Type* other) const override;

    [[nodiscard]] const NomadString& getDelegateName() const;

private:
    const DelegateDefinition* m_delegate;
};

struct DelegateDispatch {
    DelegateId delegateId;
    NomadId sceneId;
    NomadId layerId;
    NomadId entityId;
    NomadInteger mask;
    std::vector<RuntimeValue> arguments;
};

}
