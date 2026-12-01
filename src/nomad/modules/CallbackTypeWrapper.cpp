// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/CallbackTypeWrapper.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <utility>

namespace nomad {

namespace {

ClosureRef retainCallback(const TypeAdapter& adapter, const InterpreterValue& value) {
    const auto* type = value.getType();
    if (
        type == nullptr ||
        type->getRuntime() != &adapter.getRuntime() ||
        type->asCallback() == nullptr ||
        !adapter.getType().sameType(type)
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

CallbackTypeWrapper::CallbackTypeWrapper(const TypeAdapter& adapter, ClosureRef closure):
    m_adapter(&adapter),
    m_closure(std::move(closure))
{
    const auto* type = adapter.getType().asCallback();
    if (type == nullptr || !type->isSignatureResolved()) {
        throw NomadException("Callback wrapper: a resolved delegate adapter is required");
    }

    if (m_closure == nullptr) {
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

CallbackTypeWrapper::CallbackTypeWrapper(const TypeAdapter& adapter, const InterpreterValue& value):
    CallbackTypeWrapper(adapter, retainCallback(adapter, value))
{}

CallbackTypeWrapper::~CallbackTypeWrapper() = default;

const TypeAdapter& CallbackTypeWrapper::getAdapter() const {
    return *m_adapter;
}

const ClosureRef& CallbackTypeWrapper::getClosure() const {
    return m_closure;
}

InterpreterValue CallbackTypeWrapper::getValue() const {
    RuntimeValue value;
    value.setObjectValue(m_closure.get());

    return InterpreterValue(&m_adapter->getType(), value);
}

InterpreterValue CallbackTypeWrapper::invoke(
    const Interpreter& interpreter,
    const std::span<const InterpreterValue> arguments
) const {
    if (interpreter.getVirtualMachine().getRuntime() != &m_adapter->getRuntime()) {
        throw NomadException("Callback wrapper: interpreter belongs to another runtime");
    }

    if (m_closure == nullptr) {
        throw NomadException("Callback wrapper: cannot invoke an unbound delegate");
    }

    return interpreter.runObjectMethod(
        *m_adapter->getType().asClassType(),
        m_closure.get(),
        m_adapter->getMethodBinding(0).id,
        arguments
    );
}

} // namespace nomad
