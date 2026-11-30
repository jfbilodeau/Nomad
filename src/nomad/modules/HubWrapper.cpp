// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/HubWrapper.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

HubWrapper::HubWrapper(const HubAdapter& adapter, const Interpreter& interpreter):
    m_adapter(adapter),
    m_interpreter(interpreter)
{
    if (interpreter.getVirtualMachine().getRuntime() != &adapter.getRuntime()) {
        throw NomadException("Hub wrapper: interpreter belongs to another runtime");
    }
}

const HubAdapter& HubWrapper::getAdapter() const {
    return m_adapter;
}

const Interpreter& HubWrapper::getInterpreter() const {
    return m_interpreter;
}

InterpreterValue HubWrapper::getVariableValue(const NomadIndex slot) const {
    const auto& variable = m_adapter.getVariableBinding(slot);
    RuntimeValue value;
    // Hub context getters borrow their stored values.
    m_adapter.getRuntime().getContextVariableValue(variable.id, value);

    return InterpreterValue(variable.valueType, value);
}

void HubWrapper::setVariableValue(const NomadIndex slot, const InterpreterValue& value) {
    const auto& variable = m_adapter.getVariableBinding(slot);
    if (value.getType() != variable.valueType) {
        throw NomadException("Hub wrapper: variable assignment type mismatch");
    }

    m_adapter.getRuntime().setContextVariableValue(variable.id, value.getValue());
}

InterpreterValue HubWrapper::getConstantValue(const NomadIndex slot) const {
    const auto& constant = m_adapter.getConstantBinding(slot);
    RuntimeValue value;
    m_adapter.getRuntime().getConstantValue(constant.id, value);

    return InterpreterValue(constant.valueType, value);
}

InterpreterValue HubWrapper::getPropertyValue(const NomadIndex slot) const {
    const auto& property = m_adapter.getPropertyBinding(slot);
    if (!property.readable || property.getterId.isInvalid()) {
        throw NomadException("Hub wrapper: property is not readable through this adapter");
    }

    return m_interpreter.runFunction(property.getterId, {});
}

void HubWrapper::setPropertyValue(const NomadIndex slot, const InterpreterValue& value) {
    const auto& property = m_adapter.getPropertyBinding(slot);
    if (!property.writable || property.setterId.isInvalid()) {
        throw NomadException("Hub wrapper: property is not writable through this adapter");
    }

    if (value.getType() != property.valueType) {
        throw NomadException("Hub wrapper: property assignment type mismatch");
    }

    (void)m_interpreter.runFunction(property.setterId, {&value, 1});
}

InterpreterValue HubWrapper::callFunction(
    const NomadIndex slot,
    const std::span<const InterpreterValue> arguments
) const {
    return m_interpreter.runFunction(m_adapter.getFunctionId(slot), arguments);
}

} // namespace nomad
