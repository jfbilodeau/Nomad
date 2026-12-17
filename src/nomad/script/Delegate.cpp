// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/Delegate.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/String.hpp>

namespace nomad {

DelegateType::DelegateType(Runtime* runtime, const TypeId id) :
    ClassType(runtime, id, GENERIC_DELEGATE_TYPE_NAME, ClassMode::Closed),
    m_delegate(nullptr)
{
}

DelegateType::DelegateType(Runtime* runtime, const TypeId id, const DelegateDefinition* declaration) :
    ClassType(
        runtime,
        id,
        "delegate<" + declaration->name + ">",
        ClassMode::Closed,
        {declaration->callbackType}
    ),
    m_delegate(declaration)
{
}

void DelegateType::initValue(RuntimeValue* value) const {
    RuntimeValue source;
    source.setObjectValue(m_delegate != nullptr ? m_delegate->signature.get() : nullptr);
    value->copyObjectValue(source);
}

NomadString DelegateType::getSourceTypeName() const {
    return m_delegate != nullptr ? getTypeName() : DELEGATE_TYPE_NAME;
}

const ClassType* DelegateType::asClassType() const {
    const auto* declaration = getRuntime()->getTypeByName(NomadString{DELEGATE_SIGNATURE_TYPE_NAME});

    return declaration != nullptr ? declaration->asClassType() : nullptr;
}

const CompositeType* DelegateType::asCompositeType() const {
    return asClassType();
}

const DelegateType* DelegateType::asDelegate() const {

    return this;
}

void DelegateType::toString(const RuntimeValue* value, NomadString& string) const {
    const auto* object = value->getObjectValue();
    if (object == nullptr) {
        string = "unbound delegate";

        return;
    }

    const auto* signature = dynamic_cast<const DelegateSignatureObject*>(object);
    if (signature == nullptr) {
        throw NomadException("Value is not a delegate signature descriptor");
    }

    const auto& declaration = signature->getDeclaration();
    string = declaration.name;
    if (!declaration.parameters.empty()) {
        string += " ";

        for (const auto& parameterType : declaration.parameters) {
            string += parameterType.name;
            string += ":";
            string += parameterType.typeName;
        }
    }
}

bool DelegateType::acceptsArgument(const Type* argumentType) const {
    const auto* selector = argumentType != nullptr ? argumentType->asDelegate() : nullptr;
    if (selector == nullptr) {
        return false;
    }

    return m_delegate == nullptr ||
        (
            selector->m_delegate != nullptr &&
            m_delegate->callbackType->sameType(selector->m_delegate->callbackType)
        );
}

void DelegateType::emitInitResult(OpCodeEmitter& emitter) const {
    if (m_delegate == nullptr) {
        ClassType::emitInitResult(emitter);

        return;
    }

    emitter.addOpCode(op_code_load_default_r);
    emitter.addId(getId().id);
}

void DelegateType::emitInitIntermediate(OpCodeEmitter& emitter) const {
    if (m_delegate == nullptr) {
        ClassType::emitInitIntermediate(emitter);

        return;
    }

    emitInitResult(emitter);
    emitMoveResultToIntermediate(emitter);
}

void DelegateType::emitInitFunctionVariable(OpCodeEmitter& emitter, const NomadIndex offset) const {
    emitInitResult(emitter);
    emitStoreFunctionVariable(emitter, offset);
}

const NomadString& DelegateType::getDelegateName() const {
    if (m_delegate == nullptr) {
        throw NomadException("Generic delegate type has no selected signature");
    }

    return m_delegate->name;
}

const DelegateDefinition* DelegateType::getDeclaration() const {
    return m_delegate;
}

std::vector<InterpreterValue> copyDelegateArguments(
    const VirtualMachine& machine,
    const DelegateDefinition& definition,
    NomadIndex parameterOffset
) {
    std::vector<InterpreterValue> arguments;
    arguments.reserve(definition.parameters.size());
    for (const auto& parameter : definition.parameters) {
        const auto type = machine.getRuntime()->getType(parameter.typeId);
        if (!type) {
            machine.fault("Invalid type id for event parameter: " + toString(parameter.typeId.id));
        }

        const auto size = (*type)->getSize();
        arguments.emplace_back(*type, machine.getParameterStorage(parameterOffset, size));
        parameterOffset += size;
    }

    return arguments;
}

} // namespace nomad
