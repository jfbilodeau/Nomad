// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/interpreter/InterpreterValue.hpp>

#include <nomad/script/Reference.hpp>

#include <span>

namespace nomad {

class Interpreter;
class NomadObject;

class ObjectTypeWrapper {
public:
    ObjectTypeWrapper(const TypeAdapter& adapter, NomadObject* object);
    ObjectTypeWrapper(const ObjectTypeWrapper&) = default;
    ObjectTypeWrapper& operator=(const ObjectTypeWrapper&) = default;
    ObjectTypeWrapper(ObjectTypeWrapper&& other) noexcept = default;
    ObjectTypeWrapper& operator=(ObjectTypeWrapper&& other) noexcept = default;
    ~ObjectTypeWrapper() = default;

    [[nodiscard]] static ObjectTypeWrapper create(
        const TypeAdapter& adapter,
        const Interpreter& interpreter,
        NomadIndex constructorSlot,
        std::span<const InterpreterValue> arguments = {}
    );
    [[nodiscard]] NomadObject* getObject() const;
    [[nodiscard]] InterpreterValue getValue(const TypeAdapter& adapter) const;
    [[nodiscard]] InterpreterValue getVariableValue(const TypeAdapter& adapter, NomadIndex slot) const;
    void setVariableValue(const TypeAdapter& adapter, NomadIndex slot, const InterpreterValue& value);
    [[nodiscard]] InterpreterValue getPropertyValue(
        const TypeAdapter& adapter,
        const Interpreter& interpreter,
        NomadIndex slot
    ) const;
    void setPropertyValue(
        const TypeAdapter& adapter,
        const Interpreter& interpreter,
        NomadIndex slot,
        const InterpreterValue& value
    );
    [[nodiscard]] InterpreterValue callMethod(
        const TypeAdapter& adapter,
        const Interpreter& interpreter,
        NomadIndex slot,
        std::span<const InterpreterValue> arguments = {}
    ) const;

protected:
    [[nodiscard]] NomadObject* getObjectOrNull() const;

private:
    void validateType(const TypeAdapter& adapter) const;
    NomadObjectRef m_object;
};

} // namespace nomad
