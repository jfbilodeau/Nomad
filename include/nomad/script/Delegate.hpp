// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/interpreter/InterpreterValue.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/DelegateSignatureObject.hpp>
#include <nomad/script/RuntimeValue.hpp>

#include <vector>

namespace nomad {

// Forward declarations
class FunctionType;
class DelegateType;
class Type;
class VirtualMachine;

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
    const DelegateType* signatureType = nullptr;
    DelegateSignatureObjectRef signature;
};

const NomadString DELEGATE_TYPE_NAME = "delegate";
const NomadString GENERIC_DELEGATE_TYPE_NAME = "$GenericDelegate";

class DelegateType final : public ClassType {
public:
    DelegateType(Runtime* runtime, TypeId id);
    DelegateType(Runtime* runtime, TypeId id, const DelegateDefinition* declaration);

    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getSourceTypeName() const override;
    [[nodiscard]] const ClassType* asClassType() const override;
    [[nodiscard]] const CompositeType* asCompositeType() const override;
    [[nodiscard]] const DelegateType* asDelegate() const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
    [[nodiscard]] bool acceptsArgument(const Type* argumentType) const override;
    void emitInitResult(OpCodeEmitter& emitter) const override;
    void emitInitIntermediate(OpCodeEmitter& emitter) const override;
    void emitInitFunctionVariable(OpCodeEmitter& emitter, NomadIndex offset) const override;

    [[nodiscard]] const NomadString& getDelegateName() const;
    [[nodiscard]] const DelegateDefinition* getDeclaration() const;

private:
    const DelegateDefinition* m_delegate;
};

struct DelegateDispatch {
    DelegateId delegateId;
    NomadId sceneId;
    NomadId layerId;
    NomadId entityId;
    NomadInteger mask;
    std::vector<InterpreterValue> arguments;
};

[[nodiscard]] std::vector<InterpreterValue> copyDelegateArguments(
    const VirtualMachine& machine,
    const DelegateDefinition& definition,
    NomadIndex parameterOffset
);

}
