// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/HubAdapter.hpp>

#include <nomad/interpreter/InterpreterValue.hpp>

#include <nomad/script/Closure.hpp>

#include <span>

namespace nomad {

class Callable;
class VirtualMachine;

// Retains the closure, not the Runtime or adapter.
class CallbackTypeWrapper {
public:
    CallbackTypeWrapper(const HubAdapter& adapter, ClosureRef closure);
    CallbackTypeWrapper(const HubAdapter& adapter, const InterpreterValue& value);
    CallbackTypeWrapper(const CallbackTypeWrapper&) = default;
    CallbackTypeWrapper(CallbackTypeWrapper&&) noexcept = default;
    CallbackTypeWrapper& operator=(const CallbackTypeWrapper&) = default;
    CallbackTypeWrapper& operator=(CallbackTypeWrapper&&) noexcept = default;
    virtual ~CallbackTypeWrapper();

    [[nodiscard]] const HubAdapter& getAdapter() const;
    [[nodiscard]] const ClosureRef& getClosure() const;
    [[nodiscard]] InterpreterValue getValue() const;
    [[nodiscard]] InterpreterValue invoke(
        VirtualMachine& machine,
        std::span<const InterpreterValue> arguments
    ) const;

protected:
    [[nodiscard]] const Callable& getInvocationCallable() const;

private:
    const HubAdapter* m_adapter;
    ClosureRef m_closure;
};

} // namespace nomad
