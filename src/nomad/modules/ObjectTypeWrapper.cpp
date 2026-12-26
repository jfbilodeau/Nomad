// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/ObjectTypeWrapper.hpp>

#include <nomad/modules/AdapterResolution.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterObjectReceiver.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <vector>

namespace nomad {

ObjectTypeWrapper::ObjectTypeWrapper(const TypeAdapter& adapter, NomadObject* object):
    m_object(object)
{
    validateType(adapter);
}

void ObjectTypeWrapper::validateType(const TypeAdapter& adapter) const {
    const auto* type = dynamic_cast<const ClassType*>(&adapter.getType());
    if (type == nullptr) {
        throw NomadException("Type wrapper: object receiver requires a class adapter");
    }

    if (const auto* callback = type->asCallback()) {
        adapter::requireCallbackValue(*callback, m_object.get());

        return;
    }

    const auto* storage = getObject()->asScriptObject();
    if (storage != nullptr && storage->getClassType() != type) {
        throw NomadException("Type wrapper: object receiver does not match '" + type->getTypeName() + "'");
    }
}

ObjectTypeWrapper ObjectTypeWrapper::create(
    const TypeAdapter& adapter,
    const Interpreter& interpreter,
    const NomadIndex constructorSlot,
    const std::span<const InterpreterValue> arguments
) {
    if (adapter.getType().asClassType() == nullptr) {
        throw NomadException("Type wrapper: object receiver requires a class adapter");
    }

    adapter.validateInterpreter(interpreter);
    const auto value = interpreter.construct(adapter.getConstructorId(constructorSlot), arguments);

    return ObjectTypeWrapper(adapter, value.getValue().getObjectValue());
}

NomadObject* ObjectTypeWrapper::getObject() const {
    if (m_object == nullptr) {
        throw NomadException("Type wrapper: object receiver cannot be null or moved-from");
    }

    return m_object.get();
}

NomadObject* ObjectTypeWrapper::getObjectOrNull() const {
    return m_object.get();
}

InterpreterValue ObjectTypeWrapper::getValue(const TypeAdapter& adapter) const {
    validateType(adapter);
    RuntimeValue value;
    value.setObjectValue(m_object.get());

    return InterpreterValue(&adapter.getType(), value);
}

InterpreterValue ObjectTypeWrapper::getVariableValue(const TypeAdapter& adapter, const NomadIndex slot) const {
    validateType(adapter);
    const auto& variable = adapter.getVariableBinding(slot);
    const auto* storage = getObject()->asScriptObject();
    if (storage == nullptr) {
        throw NomadException("Type wrapper: object receiver has no field storage");
    }

    return InterpreterValue(variable.valueType, storage->getFieldStorage(variable.fieldIndex));
}

void ObjectTypeWrapper::setVariableValue(
    const TypeAdapter& adapter,
    const NomadIndex slot,
    const InterpreterValue& value
) {
    validateType(adapter);
    const auto& variable = adapter.getVariableBinding(slot);
    if (value.getType() != variable.valueType) {
        throw NomadException("Type wrapper: variable assignment type mismatch");
    }

    auto* storage = getObject()->asScriptObject();
    if (storage == nullptr) {
        throw NomadException("Type wrapper: object receiver has no field storage");
    }

    std::vector<RuntimeValue> scratch(variable.valueType->getAssignmentScratchSize());
    storage->setFieldStorage(variable.fieldIndex, value.getStorage(), scratch);
}

InterpreterValue ObjectTypeWrapper::getPropertyValue(
    const TypeAdapter& adapter,
    const Interpreter& interpreter,
    const NomadIndex slot
) const {
    validateType(adapter);
    adapter.validateInterpreter(interpreter);
    const auto& property = adapter.getPropertyBinding(slot);
    if (!property.readable) {
        throw NomadException("Type wrapper: property is not readable through this adapter");
    }

    const InterpreterObjectReceiver receiver(interpreter, *adapter.getType().asClassType(), getObject());

    return receiver.getMemberValue(MemberReference{property.id});
}

void ObjectTypeWrapper::setPropertyValue(
    const TypeAdapter& adapter,
    const Interpreter& interpreter,
    const NomadIndex slot,
    const InterpreterValue& value
) {
    validateType(adapter);
    adapter.validateInterpreter(interpreter);
    const auto& property = adapter.getPropertyBinding(slot);
    if (!property.writable || value.getType() != property.valueType) {
        throw NomadException("Type wrapper: property is not writable or has a mismatched value type");
    }

    InterpreterObjectReceiver receiver(interpreter, *adapter.getType().asClassType(), getObject());
    receiver.setMemberValue(MemberReference{property.id}, value);
}

InterpreterValue ObjectTypeWrapper::callMethod(
    const TypeAdapter& adapter,
    const Interpreter& interpreter,
    const NomadIndex slot,
    const std::span<const InterpreterValue> arguments
) const {
    validateType(adapter);
    adapter.validateInterpreter(interpreter);
    const auto& method = adapter.getMethodBinding(slot);
    if (!method.requiresReceiver) {
        return interpreter.runFunction(method.id, arguments);
    }

    return interpreter.runObjectMethod(getValue(adapter), method.id, arguments);
}

} // namespace nomad
