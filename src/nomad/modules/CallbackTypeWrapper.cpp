// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/CallbackTypeWrapper.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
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

    if (m_closure == nullptr) {
        return;
    }

    if (m_closure->isEmpty()) {
        const auto* emptyType = m_closure->getEmptyType();
        if (
            emptyType->getRuntime() != &adapter.getRuntime() ||
            !type->sameType(emptyType)
        ) {
            throw NomadException("Callback wrapper: empty delegate has an incompatible type or runtime");
        }

        return;
    }

    const auto* function = m_closure->getFunction();
    if (
        adapter.getRuntime().getScriptFunction(function->getId()) != function ||
        !function->isCompiled() ||
        !m_closure->acceptsArgumentCount(type->getParameterCount()) ||
        function->getReturnType() == nullptr ||
        !type->getReturnType()->sameType(function->getReturnType())
    ) {
        throw NomadException("Callback wrapper: closure has an incompatible signature or runtime");
    }

    for (auto index = NomadIndex{0}; index < type->getParameterCount(); ++index) {
        if (!type->getParameterType(index)->sameType(function->getParameterType(toNomadId(index)))) {
            throw NomadException("Callback wrapper: closure parameter type mismatch");
        }
    }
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

InterpreterValue CallbackTypeWrapper::invoke(
    const Interpreter& interpreter,
    const std::span<const InterpreterValue> arguments
) const {
    if (interpreter.getVirtualMachine().getRuntime() != &m_adapter->getRuntime()) {
        throw NomadException("Callback wrapper: interpreter belongs to another runtime");
    }

    if (m_closure == nullptr || m_closure->isEmpty()) {
        throw NomadException("Callback wrapper: cannot invoke an unbound delegate");
    }

    std::vector<InterpreterValue> invocationArguments;
    invocationArguments.reserve(arguments.size() + 1);
    invocationArguments.push_back(getValue());
    invocationArguments.insert(invocationArguments.end(), arguments.begin(), arguments.end());

    return interpreter.runFunction(m_adapter->getFunctionId(1), invocationArguments);
}

} // namespace nomad
