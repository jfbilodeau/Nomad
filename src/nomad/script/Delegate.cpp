// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/Delegate.hpp>

namespace nomad {

DelegateType::DelegateType(Runtime* runtime, TypeId id, const DelegateDefinition* declaration):
    ValueType(runtime, id),
    m_delegate(declaration)
{}

void DelegateType::initValue(RuntimeValue* value) const {
    value->setIdValue(0);
}

NomadString DelegateType::getTypeName() const {
    return DELEGATE_TYPE_NAME;
}

const DelegateType* DelegateType::asDelegate() const {

    return this;
}

void DelegateType::copyValue(const RuntimeValue *sourceValue, RuntimeValue *destinationValue) const {
    destinationValue->setIdValue(sourceValue->getIdValue());
}

void DelegateType::toString(const RuntimeValue* /*value*/, NomadString &string) const {
    string = m_delegate->name;

    if (m_delegate->parameters.empty() == false) {
        string += " ";

        for (const auto& parameterType : m_delegate->parameters) {
            string += parameterType.name;
            string += ":";
            string += parameterType.typeName;
        }
    }
}

bool DelegateType::sameType(const Type *other) const {
    return other == this;
}

const NomadString & DelegateType::getDelegateName() const {
    return m_delegate->name;
}

} // namespace nomad
