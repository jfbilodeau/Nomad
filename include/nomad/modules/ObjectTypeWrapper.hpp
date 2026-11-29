// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/interpreter/InterpreterValue.hpp>

#include <memory>
#include <span>

namespace nomad {

class Interpreter;
class InterpreterObjectReceiver;
class NomadObject;

class ObjectTypeWrapper {
public:
    ObjectTypeWrapper(const TypeAdapter& adapter, const Interpreter& interpreter, NomadObject* object);
    ObjectTypeWrapper(const ObjectTypeWrapper&) = delete;
    ObjectTypeWrapper& operator=(const ObjectTypeWrapper&) = delete;
    ObjectTypeWrapper(ObjectTypeWrapper&& other) noexcept;
    ObjectTypeWrapper& operator=(ObjectTypeWrapper&& other) noexcept;
    virtual ~ObjectTypeWrapper();

    [[nodiscard]] static ObjectTypeWrapper create(
        const TypeAdapter& adapter,
        const Interpreter& interpreter,
        NomadIndex constructorSlot,
        std::span<const InterpreterValue> arguments = {}
    );
    [[nodiscard]] const TypeAdapter& getAdapter() const;
    [[nodiscard]] NomadObject* getObject() const;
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

private:
    const TypeAdapter* m_adapter;
    const Interpreter* m_interpreter;
    NomadObject* m_object;
    std::unique_ptr<InterpreterObjectReceiver> m_receiver;
};

} // namespace nomad
