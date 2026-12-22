// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/CallbackTypeWrapper.hpp>

#include <nomad/modules/AdapterResolution.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <utility>
#include <vector>

namespace nomad {

namespace {

ClosureRef retainCallback(const HubAdapter& adapter, const InterpreterValue& value) {
    const auto* type = value.getType();
    if (
        type == nullptr ||
        type->getRuntime() != &adapter.getRuntime() ||
        type->asCallback() == nullptr ||
        !adapter.getConstantBinding(0).valueType->sameType(type)
    ) {
        throw NomadException("Callback wrapper: value has an incompatible type or runtime");
    }

    auto* object = value.getValue().getObjectValue();
    auto* closure = dynamic_cast<Closure*>(object);
    if (object != nullptr && closure == nullptr) {
        throw NomadException("Callback wrapper: value is not a closure");
    }

    return ClosureRef(closure);
}

} // namespace

CallbackTypeWrapper::CallbackTypeWrapper(const HubAdapter& adapter, ClosureRef closure):
    m_adapter(&adapter),
    m_closure(std::move(closure))
{
    const auto* type = adapter.getConstantBinding(0).valueType->asCallback();
    if (type == nullptr || !type->isSignatureResolved()) {
        throw NomadException("Callback wrapper: a resolved delegate adapter is required");
    }

    adapter::requireCallbackValue(*type, m_closure.get());
}

CallbackTypeWrapper::CallbackTypeWrapper(const HubAdapter& adapter, const InterpreterValue& value):
    CallbackTypeWrapper(adapter, retainCallback(adapter, value))
{}

CallbackTypeWrapper::~CallbackTypeWrapper() = default;

const HubAdapter& CallbackTypeWrapper::getAdapter() const {
    return *m_adapter;
}

const ClosureRef& CallbackTypeWrapper::getClosure() const {
    return m_closure;
}

InterpreterValue CallbackTypeWrapper::getValue() const {
    RuntimeValue value;
    value.setObjectValue(m_closure.get());

    return InterpreterValue(m_adapter->getConstantBinding(0).valueType, value);
}

const Callable& CallbackTypeWrapper::getInvocationCallable() const {
    const auto* type = m_adapter->getConstantBinding(0).valueType->asCallback();
    if (type->getReceiverType() != nullptr) {
        const auto* method = type->getMethod("invoke");
        if (method == nullptr) {
            throw NomadException("Callback wrapper: missing message invocation method");
        }

        return *method;
    }

    return *m_adapter->getRuntime().getCallable(m_adapter->getFunctionId(1));
}

InterpreterValue CallbackTypeWrapper::invoke(
    VirtualMachine& machine,
    const std::span<const InterpreterValue> arguments
) const {
    if (machine.getRuntime() != &m_adapter->getRuntime()) {
        throw NomadException("Callback wrapper: virtual machine belongs to another runtime");
    }

    if (m_closure == nullptr || m_closure->isEmpty()) {
        throw NomadException("Callback wrapper: cannot invoke an unbound delegate");
    }

    const auto* type = m_adapter->getConstantBinding(0).valueType->asCallback();
    if (type->getReceiverType() != nullptr) {
        return Interpreter(machine).runObjectMethod(getValue(), getInvocationCallable().getId(), arguments);
    }

    std::vector<InterpreterValue> invocationArguments;
    invocationArguments.reserve(arguments.size() + 1);
    invocationArguments.insert(invocationArguments.end(), arguments.begin(), arguments.end());
    invocationArguments.push_back(getValue());

    return Interpreter(machine).runFunction(m_adapter->getFunctionId(1), invocationArguments);
}

} // namespace nomad
