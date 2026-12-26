// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/HubAdapter.hpp>

#include <nomad/interpreter/InterpreterValue.hpp>

#include <span>

namespace nomad {

class VirtualMachine;

class HubWrapper {
public:
    explicit HubWrapper(const HubAdapter& adapter);

    [[nodiscard]] const HubAdapter& getAdapter() const;
    [[nodiscard]] InterpreterValue getVariableValue(NomadIndex slot) const;
    void setVariableValue(NomadIndex slot, const InterpreterValue& value);
    [[nodiscard]] InterpreterValue getConstantValue(NomadIndex slot) const;
    [[nodiscard]] InterpreterValue getPropertyValue(VirtualMachine& machine, NomadIndex slot) const;
    void setPropertyValue(VirtualMachine& machine, NomadIndex slot, const InterpreterValue& value);
    [[nodiscard]] InterpreterValue callFunction(
        VirtualMachine& machine,
        NomadIndex slot,
        std::span<const InterpreterValue> arguments = {}
    ) const;

private:
    void validateMachine(const VirtualMachine& machine) const;
    const HubAdapter& m_adapter;
};

} // namespace nomad
