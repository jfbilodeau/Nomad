// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/CallbackTypeWrapper.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/CompositeType.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

namespace {

const TypeAdapter& requireCallbackAdapter(const TypeAdapter& adapter) {
    const auto* type = adapter.getType().asCallback();
    if (type == nullptr || !type->isSignatureResolved()) {
        throw NomadException("Callback wrapper: a resolved callable adapter is required");
    }

    return adapter;
}

NomadObject* requireCallbackObject(const TypeAdapter& adapter, const InterpreterValue& value) {
    const auto* type = value.getType();
    if (
        type == nullptr ||
        type->getRuntime() != &adapter.getRuntime() ||
        type->asCallback() == nullptr ||
        !adapter.getType().sameType(type)
    ) {
        throw NomadException("Callback wrapper: value has an incompatible type or runtime");
    }

    return value.getValue().getObjectValue();
}

} // namespace

CallbackTypeWrapper::CallbackTypeWrapper(const TypeAdapter& adapter, ClosureRef closure):
    ObjectTypeWrapper(requireCallbackAdapter(adapter), closure.get()),
    m_adapter(&adapter)
{}

CallbackTypeWrapper::CallbackTypeWrapper(const TypeAdapter& adapter, const InterpreterValue& value):
    ObjectTypeWrapper(requireCallbackAdapter(adapter), requireCallbackObject(adapter, value)),
    m_adapter(&adapter)
{}

CallbackTypeWrapper::~CallbackTypeWrapper() = default;

const TypeAdapter& CallbackTypeWrapper::getAdapter() const {
    return *m_adapter;
}

NomadObject* CallbackTypeWrapper::getObject() const {
    return getObjectOrNull();
}

ClosureRef CallbackTypeWrapper::getClosure() const {
    return ClosureRef(static_cast<Closure*>(getObject()));
}

InterpreterValue CallbackTypeWrapper::getValue() const {
    return ObjectTypeWrapper::getValue(*m_adapter);
}

const Callable& CallbackTypeWrapper::getInvocationCallable() const {
    return *m_adapter->getRuntime().getCallable(m_adapter->getMethodBinding(0).id);
}

InterpreterValue CallbackTypeWrapper::invoke(
    VirtualMachine& machine,
    const std::span<const InterpreterValue> arguments
) const {
    if (machine.getRuntime() != &m_adapter->getRuntime()) {
        throw NomadException("Callback wrapper: virtual machine belongs to another runtime");
    }

    const auto* closure = static_cast<Closure*>(getObject());
    if (closure == nullptr || closure->isEmpty()) {
        throw NomadException("Callback wrapper: cannot invoke an unbound delegate");
    }

    return ObjectTypeWrapper::callMethod(*m_adapter, Interpreter(machine), 0, arguments);
}

} // namespace nomad
