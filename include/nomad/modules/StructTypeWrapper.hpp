// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/interpreter/InterpreterStorage.hpp>
#include <nomad/interpreter/InterpreterValue.hpp>

#include <memory>
#include <span>

namespace nomad {

class Interpreter;
class StructType;

class StructTypeWrapper {
public:
    // Borrows live storage, or owns a copy of a value, respectively.
    StructTypeWrapper(
        const TypeAdapter& adapter,
        const Interpreter& interpreter,
        InterpreterStorage& storage
    );
    StructTypeWrapper(
        const TypeAdapter& adapter,
        const Interpreter& interpreter,
        const InterpreterValue& value
    );
    StructTypeWrapper(const StructTypeWrapper&) = delete;
    StructTypeWrapper& operator=(const StructTypeWrapper&) = delete;
    StructTypeWrapper(StructTypeWrapper&& other) noexcept;
    StructTypeWrapper& operator=(StructTypeWrapper&& other) noexcept;
    virtual ~StructTypeWrapper();

    [[nodiscard]] static StructTypeWrapper create(
        const TypeAdapter& adapter,
        const Interpreter& interpreter,
        NomadIndex constructorSlot,
        std::span<const InterpreterValue> arguments = {}
    );
    [[nodiscard]] const TypeAdapter& getAdapter() const;
    [[nodiscard]] std::span<const RuntimeValue> getStorage() const;
    [[nodiscard]] InterpreterValue getValue() const;
    [[nodiscard]] InterpreterValue getVariableValue(NomadIndex slot) const;
    void setVariableValue(NomadIndex slot, const InterpreterValue& value);
    [[nodiscard]] InterpreterValue getPropertyValue(NomadIndex slot) const;
    void setPropertyValue(NomadIndex slot, const InterpreterValue& value);
    [[nodiscard]] InterpreterValue callMethod(
        NomadIndex slot,
        std::span<const InterpreterValue> arguments = {}
    ) const;

protected:
    [[nodiscard]] const Interpreter& getInterpreter() const;
    [[nodiscard]] NomadFloat getFloat(NomadIndex slot) const;
    void setFloat(NomadIndex slot, NomadFloat value);

private:
    const TypeAdapter* m_adapter;
    const Interpreter* m_interpreter;
    const StructType* m_type;
    std::unique_ptr<InterpreterStorage> m_ownedStorage;
    InterpreterStorage* m_storage;
};

} // namespace nomad
