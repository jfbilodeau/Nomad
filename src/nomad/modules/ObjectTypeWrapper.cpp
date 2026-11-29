// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/ObjectTypeWrapper.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <utility>

namespace nomad {

namespace {

const ClassType& requireObjectType(const TypeAdapter& adapter, const Interpreter& interpreter) {
    if (interpreter.getVirtualMachine().getRuntime() != &adapter.getRuntime()) {
        throw NomadException("Type wrapper: interpreter belongs to another runtime");
    }

    const auto* type = adapter.getType().asClassType();
    if (type == nullptr) {
        throw NomadException("Type wrapper: object receiver requires a class adapter");
    }

    return *type;
}

} // namespace

ObjectTypeWrapper::ObjectTypeWrapper(
    const TypeAdapter& adapter,
    const Interpreter& interpreter,
    NomadObject* object
):
    m_adapter(&adapter),
    m_interpreter(&interpreter),
    m_object(object)
{
    const auto& type = requireObjectType(adapter, interpreter);
    if (object == nullptr) {
        throw NomadException("Type wrapper: object receiver cannot be null");
    }

    const auto* storage = object->asScriptObject();
    if (storage != nullptr && storage->getClassType() != &type) {
        throw NomadException("Type wrapper: object receiver does not match '" + type.getTypeName() + "'");
    }

    m_receiver = interpreter.createObjectReceiver(type, object);
}

ObjectTypeWrapper::ObjectTypeWrapper(ObjectTypeWrapper&& other) noexcept = default;
ObjectTypeWrapper& ObjectTypeWrapper::operator=(ObjectTypeWrapper&& other) noexcept = default;
ObjectTypeWrapper::~ObjectTypeWrapper() = default;

ObjectTypeWrapper ObjectTypeWrapper::create(
    const TypeAdapter& adapter,
    const Interpreter& interpreter,
    const NomadIndex constructorSlot,
    const std::span<const InterpreterValue> arguments
) {
    (void)requireObjectType(adapter, interpreter);
    const auto value = interpreter.construct(adapter.getConstructorId(constructorSlot), arguments);

    return ObjectTypeWrapper(adapter, interpreter, value.getValue().getObjectValue());
}

const TypeAdapter& ObjectTypeWrapper::getAdapter() const {
    if (m_receiver == nullptr) {
        throw NomadException("Type wrapper: access to a moved-from object handle");
    }

    return *m_adapter;
}

const Interpreter& ObjectTypeWrapper::getInterpreter() const {
    (void)getAdapter();

    return *m_interpreter;
}

NomadObject* ObjectTypeWrapper::getObject() const {
    (void)getAdapter();

    return m_object;
}

InterpreterValue ObjectTypeWrapper::getValue() const {
    (void)getAdapter();

    return m_receiver->getValue();
}

InterpreterValue ObjectTypeWrapper::getVariableValue(const NomadIndex slot) const {
    const auto& variable = getAdapter().getVariableBinding(slot);

    return m_receiver->getMemberValue(MemberReference{variable.id});
}

void ObjectTypeWrapper::setVariableValue(const NomadIndex slot, const InterpreterValue& value) {
    const auto& variable = getAdapter().getVariableBinding(slot);
    if (value.getType() != variable.valueType) {
        throw NomadException("Type wrapper: variable assignment type mismatch");
    }

    m_receiver->setMemberValue(MemberReference{variable.id}, value);
}

InterpreterValue ObjectTypeWrapper::getPropertyValue(const NomadIndex slot) const {
    const auto& property = getAdapter().getPropertyBinding(slot);
    if (!property.readable) {
        throw NomadException("Type wrapper: property is not readable through this adapter");
    }

    if (property.getterId.isValid()) {
        return getInterpreter().runObjectMethod(
            *getAdapter().getType().asClassType(),
            getObject(),
            property.getterId,
            {}
        );
    }

    return m_receiver->getMemberValue(MemberReference{property.id});
}

void ObjectTypeWrapper::setPropertyValue(const NomadIndex slot, const InterpreterValue& value) {
    const auto& property = getAdapter().getPropertyBinding(slot);
    if (!property.writable) {
        throw NomadException("Type wrapper: property is not writable through this adapter");
    }

    if (value.getType() != property.valueType) {
        throw NomadException("Type wrapper: property assignment type mismatch");
    }

    if (property.setterId.isValid()) {
        (void)getInterpreter().runObjectMethod(
            *getAdapter().getType().asClassType(),
            getObject(),
            property.setterId,
            {&value, 1}
        );

        return;
    }

    m_receiver->setMemberValue(MemberReference{property.id}, value);
}

InterpreterValue ObjectTypeWrapper::callMethod(
    const NomadIndex slot,
    const std::span<const InterpreterValue> arguments
) const {
    const auto& method = getAdapter().getMethodBinding(slot);
    if (!method.requiresReceiver) {
        return getInterpreter().runFunction(method.id, arguments);
    }

    return m_receiver->callMethod(method.id, arguments);
}

} // namespace nomad
