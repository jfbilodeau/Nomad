// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/StructTypeWrapper.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/StructType.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <utility>
#include <vector>

namespace nomad {

namespace {

const StructType* requireStructType(const TypeAdapter& adapter, const Interpreter& interpreter) {
    if (interpreter.getVirtualMachine().getRuntime() != &adapter.getRuntime()) {
        throw NomadException("Type wrapper: interpreter belongs to another runtime");
    }

    const auto* type = adapter.getType().asStructType();
    if (type == nullptr) {
        throw NomadException("Type wrapper: struct receiver requires a struct adapter");
    }

    return type;
}

std::unique_ptr<InterpreterStorage> copyStructValue(const StructType& type, const InterpreterValue& value) {
    if (value.getType() != &type) {
        throw NomadException("Type wrapper: struct value does not match '" + type.getTypeName() + "'");
    }

    return std::make_unique<InterpreterStorage>(&type, value.getStorage());
}

} // namespace

StructTypeWrapper::StructTypeWrapper(
    const TypeAdapter& adapter,
    const Interpreter& interpreter,
    InterpreterStorage& storage
):
    m_adapter(&adapter),
    m_interpreter(&interpreter),
    m_type(requireStructType(adapter, interpreter)),
    m_storage(&storage)
{
    if (storage.getType() != m_type) {
        throw NomadException("Type wrapper: struct storage does not match '" + m_type->getTypeName() + "'");
    }
}

StructTypeWrapper::StructTypeWrapper(
    const TypeAdapter& adapter,
    const Interpreter& interpreter,
    const InterpreterValue& value
):
    m_adapter(&adapter),
    m_interpreter(&interpreter),
    m_type(requireStructType(adapter, interpreter)),
    m_ownedStorage(copyStructValue(*m_type, value)),
    m_storage(m_ownedStorage.get())
{}

StructTypeWrapper::StructTypeWrapper(StructTypeWrapper&& other) noexcept:
    m_adapter(other.m_adapter),
    m_interpreter(other.m_interpreter),
    m_type(other.m_type),
    m_ownedStorage(std::move(other.m_ownedStorage)),
    m_storage(std::exchange(other.m_storage, nullptr))
{}

StructTypeWrapper& StructTypeWrapper::operator=(StructTypeWrapper&& other) noexcept {
    if (this != &other) {
        m_adapter = other.m_adapter;
        m_interpreter = other.m_interpreter;
        m_type = other.m_type;
        m_ownedStorage = std::move(other.m_ownedStorage);
        m_storage = std::exchange(other.m_storage, nullptr);
    }

    return *this;
}

StructTypeWrapper::~StructTypeWrapper() = default;

StructTypeWrapper StructTypeWrapper::create(
    const TypeAdapter& adapter,
    const Interpreter& interpreter,
    const NomadIndex constructorSlot,
    const std::span<const InterpreterValue> arguments
) {
    (void)requireStructType(adapter, interpreter);
    const auto value = interpreter.construct(adapter.getConstructorId(constructorSlot), arguments);

    return StructTypeWrapper(adapter, interpreter, value);
}

const TypeAdapter& StructTypeWrapper::getAdapter() const {
    if (m_storage == nullptr) {
        throw NomadException("Type wrapper: access to a moved-from struct handle");
    }

    return *m_adapter;
}

const Interpreter& StructTypeWrapper::getInterpreter() const {
    (void)getAdapter();

    return *m_interpreter;
}

std::span<const RuntimeValue> StructTypeWrapper::getStorage() const {
    (void)getAdapter();

    return m_storage->getStorage();
}

InterpreterValue StructTypeWrapper::getValue() const {
    return InterpreterValue(&getAdapter().getType(), getStorage());
}

InterpreterValue StructTypeWrapper::getVariableValue(const NomadIndex slot) const {
    const auto& variable = getAdapter().getVariableBinding(slot);

    return InterpreterValue(
        variable.valueType,
        getStorage().subspan(variable.offset, variable.valueType->getSize())
    );
}

void StructTypeWrapper::setVariableValue(const NomadIndex slot, const InterpreterValue& value) {
    const auto& variable = getAdapter().getVariableBinding(slot);
    if (value.getType() != variable.valueType) {
        throw NomadException("Type wrapper: variable assignment type mismatch");
    }

    const auto source = value.getStorage();
    if (source.empty()) {
        return;
    }

    std::vector<RuntimeValue> scratch(variable.valueType->getAssignmentScratchSize());
    variable.valueType->assignValue(
        source.data(),
        m_storage->getMutableStorage().data() + variable.offset,
        scratch.empty() ? nullptr : scratch.data()
    );
}

NomadFloat StructTypeWrapper::getFloat(const NomadIndex slot) const {
    const auto& variable = getAdapter().getVariableBinding(slot);
    if (variable.valueType != getAdapter().getRuntime().getFloatType()) {
        throw NomadException("Type wrapper: variable is not a float");
    }

    return getStorage()[variable.offset].getFloatValue();
}

void StructTypeWrapper::setFloat(const NomadIndex slot, const NomadFloat value) {
    const auto& variable = getAdapter().getVariableBinding(slot);
    if (variable.valueType != getAdapter().getRuntime().getFloatType()) {
        throw NomadException("Type wrapper: variable is not a float");
    }

    m_storage->getMutableStorage()[variable.offset].setFloatValue(value);
}

InterpreterValue StructTypeWrapper::getPropertyValue(const NomadIndex slot) const {
    const auto& property = getAdapter().getPropertyBinding(slot);
    if (!property.readable || property.getterId.isInvalid()) {
        throw NomadException("Type wrapper: struct property has no readable callable accessor");
    }

    return getInterpreter().runStructMethod(
        *m_type,
        m_storage->getMutableStorage(),
        property.getterId,
        {}
    );
}

void StructTypeWrapper::setPropertyValue(const NomadIndex slot, const InterpreterValue& value) {
    const auto& property = getAdapter().getPropertyBinding(slot);
    if (!property.writable || property.setterId.isInvalid()) {
        throw NomadException("Type wrapper: struct property has no writable callable accessor");
    }

    if (value.getType() != property.valueType) {
        throw NomadException("Type wrapper: property assignment type mismatch");
    }

    (void)getInterpreter().runStructMethod(
        *m_type,
        m_storage->getMutableStorage(),
        property.setterId,
        {&value, 1}
    );
}

InterpreterValue StructTypeWrapper::callMethod(
    const NomadIndex slot,
    const std::span<const InterpreterValue> arguments
) const {
    const auto& method = getAdapter().getMethodBinding(slot);
    if (!method.requiresReceiver) {
        return getInterpreter().runFunction(method.id, arguments);
    }

    return getInterpreter().runStructMethod(*m_type, m_storage->getMutableStorage(), method.id, arguments);
}

} // namespace nomad
