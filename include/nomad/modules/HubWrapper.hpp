// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/HubAdapter.hpp>

#include <nomad/interpreter/InterpreterValue.hpp>

#include <span>

namespace nomad {

class Interpreter;

class HubWrapper {
public:
    HubWrapper(const HubAdapter& adapter, const Interpreter& interpreter);

    [[nodiscard]] const HubAdapter& getAdapter() const;
    [[nodiscard]] InterpreterValue getVariableValue(NomadIndex slot) const;
    void setVariableValue(NomadIndex slot, const InterpreterValue& value);
    [[nodiscard]] InterpreterValue getConstantValue(NomadIndex slot) const;
    [[nodiscard]] InterpreterValue getPropertyValue(NomadIndex slot) const;
    void setPropertyValue(NomadIndex slot, const InterpreterValue& value);
    [[nodiscard]] InterpreterValue callFunction(
        NomadIndex slot,
        std::span<const InterpreterValue> arguments = {}
    ) const;

protected:
    [[nodiscard]] const Interpreter& getInterpreter() const;

private:
    const HubAdapter& m_adapter;
    const Interpreter& m_interpreter;
};

} // namespace nomad
