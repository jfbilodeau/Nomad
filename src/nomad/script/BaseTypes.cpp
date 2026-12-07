// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/BaseTypes.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/Runtime.hpp>

#include <nomad/system/String.hpp>

#include <algorithm>
#include <format>
#include <utility>

namespace nomad {

///////////////////////////////////////////////////////////////////////////////
// VoidType
void VoidType::initValue(RuntimeValue* /*value*/) const {
}

NomadString VoidType::getTypeName() const {
    return VOID_TYPE_NAME;
}

TypeStorage VoidType::getStorage() const {
    return TypeStorage::None;
}

NomadIndex VoidType::getSize() const {
    return 0;
}

void VoidType::copyValue(const RuntimeValue* /*sourceValue*/, RuntimeValue* /*destinationValue*/) const {
    // Nothing to do...
}

void VoidType::toString(const RuntimeValue* /*value*/, NomadString& string) const {
    log::error("VoidType::to_string() called");
    string = "";
}

bool VoidType::isVoid() const {
    return true;
}

void VoidType::emitFreeParameter(OpCodeEmitter&, NomadIndex) const {
}

///////////////////////////////////////////////////////////////////////////////
// IdType
void IdType::initValue(RuntimeValue* value) const {
    value->setIdValue(0);
}

NomadString IdType::getTypeName() const {
    return ID_TYPE_NAME;
}

void IdType::copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const {
    destinationValue->setIdValue(sourceValue->getIdValue());
}

void IdType::toString(const RuntimeValue* value, NomadString& string) const {
    string = nomad::toString(value->getIdValue());
}

///////////////////////////////////////////////////////////////////////////////
// OpaqueIdType
OpaqueIdType::OpaqueIdType(Runtime* runtime, TypeId id, NomadString name, NomadString documentation):
    ValueType(runtime, id, std::move(documentation)),
    m_name(std::move(name))
{
}

void OpaqueIdType::initValue(RuntimeValue* value) const {
    value->setIdValue(0);
}

NomadString OpaqueIdType::getTypeName() const {
    return m_name;
}

void OpaqueIdType::copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const {
    destinationValue->setIdValue(sourceValue->getIdValue());
}

void OpaqueIdType::toString(const RuntimeValue* value, NomadString& string) const {
    string = m_name + "(" + nomad::toString(value->getIdValue()) + ")";
}

bool OpaqueIdType::sameType(const Type* other) const {
    return other == this;
}

///////////////////////////////////////////////////////////////////////////////
// FloatType
void FloatType::initValue(RuntimeValue* value) const {
    value->setFloatValue(0.0f);
}

NomadString FloatType::getTypeName() const {
    return FLOAT_TYPE_NAME;
}

void FloatType::copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const {
    destinationValue->setFloatValue(sourceValue->getFloatValue());
}

void FloatType::toString(const RuntimeValue* value, NomadString& string) const {
    string = nomad::toString(value->getFloatValue());
}

///////////////////////////////////////////////////////////////////////////////
// IntegerType
void IntegerType::initValue(RuntimeValue* value) const {
    value->setIntegerValue(0);
}

NomadString IntegerType::getTypeName() const {
    return INTEGER_TYPE_NAME;
}

void IntegerType::copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const {
    destinationValue->setIntegerValue(sourceValue->getIntegerValue());
}

void IntegerType::toString(const RuntimeValue* value, NomadString& string) const {
    string = nomad::toString(value->getIntegerValue());
}

///////////////////////////////////////////////////////////////////////////////
// BooleanType
void BooleanType::initValue(RuntimeValue* value) const {
    value->setBooleanValue(NOMAD_FALSE);
}

NomadString BooleanType::getTypeName() const {
    return BOOLEAN_TYPE_NAME;
}

void BooleanType::copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const {
    destinationValue->setIntegerValue(sourceValue->getIntegerValue());
}

void BooleanType::toString(const RuntimeValue* value, NomadString& string) const {
    auto boolean_value = value->getBooleanValue();

    string = nomad::toString(boolean_value);
}

///////////////////////////////////////////////////////////////////////////////
// BaseStringType
BaseStringType::BaseStringType(Runtime* runtime, TypeId id):
    ClassType(runtime, id, STRING_TYPE_NAME, ClassMode::Closed)
{
}

void BaseStringType::initValue(RuntimeValue* value) const {
    value->initStringValue();
}

void BaseStringType::emitInitResult(OpCodeEmitter& emitter) const {
    emitter.addOpCode(op_string_init_r);
}

void BaseStringType::emitInitIntermediate(OpCodeEmitter& emitter) const {
    emitter.addOpCode(op_string_init_i);
}

void BaseStringType::emitInitFunctionVariable(
    OpCodeEmitter& emitter,
    const NomadIndex offset
) const {
    emitInitResult(emitter);
    emitStoreFunctionVariable(emitter, offset);
}

bool BaseStringType::sameType(const Type* other) const {
    return Type::sameType(other);
}

void BaseStringType::toString(const RuntimeValue* value, NomadString& string) const {
    string = value->getStringValue();
}

bool BaseStringType::isString() const {
    return true;
}

///////////////////////////////////////////////////////////////////////////////
// StringType
NomadString StringType::getTypeName() const {
    return STRING_TYPE_NAME;
}

///////////////////////////////////////////////////////////////////////////////
// FileNameType
NomadString FileNameType::getTypeName() const {
    return FILE_NAME_TYPE_NAME;
}

const Type* FileNameType::getActualType() const {
    return getRuntime()->getStringType();
}

///////////////////////////////////////////////////////////////////////////////
// FunctionNameType
NomadString FunctionNameType::getTypeName() const {
    return FUNCTION_NAME_TYPE_NAME;
}

///////////////////////////////////////////////////////////////////////////////
// FunctionLineNumberType
void FunctionLineNumberType::initValue(RuntimeValue* value) const {
    value->setIntegerValue(0);
}

NomadString FunctionLineNumberType::getTypeName() const {
    return FUNCTION_LINE_NUMBER_TYPE_NAME;
}

const Type* FunctionLineNumberType::getActualType() const {
    return getRuntime()->getIntegerType();
}

void FunctionLineNumberType::copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const {
    destinationValue->setIntegerValue(sourceValue->getIntegerValue());
}

void FunctionLineNumberType::toString(const RuntimeValue* value, NomadString& string) const {
    string = nomad::toString(value->getIntegerValue());
}

///////////////////////////////////////////////////////////////////////////////
// FunctionReferenceType
FunctionType::FunctionType(
    Runtime* runtime,
    TypeId id,
    const std::vector<const Type*>& parameterTypes,
    const Type* returnType,
    NomadString name
):
    ClassType(runtime, id, name, ClassMode::Closed),
    m_name(std::move(name)),
    m_parameterTypes(parameterTypes),
    m_returnType(returnType)
{}

NomadString FunctionType::getTypeName() const {
    return m_name;
}

void FunctionType::toString(const RuntimeValue* value, NomadString& string) const {
    const auto* closure = value->asObject<Closure>();
    string =
        m_name +
        "(" +
        (
            closure != nullptr && !closure->isEmpty() ?
                closure->getFunction()->getQualifiedName() :
                "unbound"
        ) +
        ")";
}

NomadIndex FunctionType::getParameterCount() const {
    return m_parameterTypes.size();
}

const Type* FunctionType::getParameterType(NomadIndex index) const {
    return m_parameterTypes[index];
}

const Type* FunctionType::getReturnType() const {
    return m_returnType;
}

bool FunctionType::isSignatureResolved() const {
    return m_returnType != nullptr;
}

bool FunctionType::matchesSignature(
    const std::span<const Type* const> parameterTypes,
    const Type* returnType
) const {
    if (
        !isSignatureResolved() ||
        returnType == nullptr ||
        parameterTypes.size() != m_parameterTypes.size() ||
        !m_returnType->sameType(returnType)
    ) {
        return false;
    }

    for (auto index = NomadIndex{0}; index < parameterTypes.size(); ++index) {
        if (parameterTypes[index] == nullptr || !m_parameterTypes[index]->sameType(parameterTypes[index])) {
            return false;
        }
    }

    return true;
}

void FunctionType::resolveSignature(
    std::vector<const Type*> parameterTypes,
    const Type* returnType
) {
    if (isSignatureResolved() || returnType == nullptr) {
        throw NomadException("Cannot resolve callback signature '" + m_name + "': invalid type or state");
    }

    m_parameterTypes = std::move(parameterTypes);
    m_returnType = returnType;
}

bool FunctionType::sameType(const Type* other) const {
    std::vector<std::pair<const Type*, const Type*>> visited;
    const auto matches = [&](auto&& matches, const Type* first, const Type* second) -> bool {
        if (first == second) {
            return true;
        }

        if (first == nullptr || second == nullptr) {
            return false;
        }

        const auto* firstCallback = first->asCallback();
        const auto* secondCallback = second->asCallback();
        if (firstCallback == nullptr || secondCallback == nullptr) {
            return firstCallback == nullptr && secondCallback == nullptr && first->sameType(second);
        }

        if (
            !firstCallback->isSignatureResolved() ||
            !secondCallback->isSignatureResolved() ||
            firstCallback->getParameterCount() != secondCallback->getParameterCount()
        ) {
            return false;
        }

        const auto pair = std::pair{first, second};
        if (std::ranges::find(visited, pair) != visited.end()) {
            return true;
        }

        visited.push_back(pair);
        if (!matches(matches, firstCallback->getReturnType(), secondCallback->getReturnType())) {
            return false;
        }

        for (auto index = NomadIndex{0}; index < firstCallback->getParameterCount(); ++index) {
            if (!matches(matches, firstCallback->getParameterType(index), secondCallback->getParameterType(index))) {
                return false;
            }
        }

        return true;
    };

    return matches(matches, this, other);
}

const ClassType* FunctionType::asClassType() const {
    const auto* declaration = getRuntime()->getTypeByName(NomadString{CLOSURE_METADATA_TYPE_NAME});

    return declaration != nullptr ? declaration->asClassType() : ClassType::asClassType();
}

const CompositeType* FunctionType::asCompositeType() const {
    return asClassType();
}

const FunctionType* FunctionType::asCallback() const {
    return this;
}

///////////////////////////////////////////////////////////////////////////////
// DelegateCallbackType
void DelegateCallbackType::initValue(RuntimeValue* value) const {
    value->setIdValue(0);
}

NomadString DelegateCallbackType::getTypeName() const {
    return DELEGATE_CALLBACK_TYPE_NAME;
}

NomadIndex DelegateCallbackType::getParameterStackValueCount() const {
    if (getRuntime()->getType(getId()) != this) {

        return getSize();
    }

    return 2;
}

void DelegateCallbackType::emitFreeStackValue(OpCodeEmitter& emitter, const NomadIndex offset) const {
    if (getRuntime()->getType(getId()) == this) {
        emitter.addOpCode(op_object_free_stack);
        emitter.addIndex(offset + 1);
    }
}

void DelegateCallbackType::copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const {
    destinationValue->setIdValue(sourceValue->getIdValue());
}

void DelegateCallbackType::toString(const RuntimeValue* value, NomadString& string) const {
    string = std::format("{}({})", DELEGATE_CALLBACK_TYPE_NAME, value->getIdValue());
}

///////////////////////////////////////////////////////////////////////////////
// DelegateDispatchType
void DelegateDispatchType::initValue(RuntimeValue* value) const {
    value->setIdValue(0);
}

NomadString DelegateDispatchType::getTypeName() const {
    return DELEGATE_DISPATCH_TYPE_NAME;
}

void DelegateDispatchType::copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const {
    destinationValue->setIdValue(sourceValue->getIdValue());
}

void DelegateDispatchType::toString(const RuntimeValue* value, NomadString& string) const {
    string = std::format("{}({})", DELEGATE_DISPATCH_TYPE_NAME, value->getIdValue());
}

} // namespace nomad
