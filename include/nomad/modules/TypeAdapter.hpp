// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/collections/Array1dObject.hpp>

#include <nomad/script/Callable.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/Variable.hpp>

#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace nomad {

class CompositeType;
class Interpreter;
class InterpreterValue;
class Runtime;
class Type;

struct BindingField {
    NomadString name;
    NomadString type;

    [[nodiscard]] bool operator==(const BindingField&) const = default;
};

struct BindingEnum {
    NomadString name;
    std::vector<EnumValueDefinition> values;

    [[nodiscard]] bool operator==(const BindingEnum& other) const;
};

enum class BindingTypeKind {
    Class = 1,
    Struct,
};

struct BindingProperty {
    NomadString name;
    NomadString type;
    bool readable = true;
    bool writable = false;

    [[nodiscard]] bool operator==(const BindingProperty&) const = default;
};

struct BindingMethod {
    NomadString name;
    std::vector<NomadString> parameters;
    NomadString returnType;

    [[nodiscard]] bool operator==(const BindingMethod&) const = default;
};

struct BindingStorageField {
    NomadString name;
    NomadString type;
    NomadIndex offset;
    NomadIndex size;

    [[nodiscard]] bool operator==(const BindingStorageField&) const = default;
};

struct BindingStructLayout {
    NomadIndex size;
    std::vector<BindingStorageField> fields;

    [[nodiscard]] bool operator==(const BindingStructLayout&) const = default;
};

struct BindingType {
    NomadString name;
    BindingTypeKind kind = BindingTypeKind::Class;
    std::vector<BindingField> fields;
    std::vector<BindingProperty> properties;
    std::vector<BindingMethod> methods;
    std::vector<std::vector<NomadString>> constructors;
    std::vector<BindingEnum> enums{};
    std::optional<BindingStructLayout> layout{};

    [[nodiscard]] bool operator==(const BindingType&) const = default;
};

// Runtime-local metadata only. Inline struct contracts additionally require an exact physical layout.
class TypeAdapter {
public:
    struct VariableBinding {
        MemberVariableId id;
        const Type* valueType;
        NomadIndex fieldIndex;
        NomadIndex offset;
    };

    struct PropertyBinding {
        PropertyId id;
        const Type* valueType;
        CallableId getterId;
        CallableId setterId;
        bool readable;
        bool writable;
    };

    struct MethodBinding {
        CallableId id;
        bool requiresReceiver;
    };

    TypeAdapter(Runtime& runtime, BindingType contract);
    TypeAdapter(const TypeAdapter&) = delete;
    TypeAdapter& operator=(const TypeAdapter&) = delete;
    virtual ~TypeAdapter();

    [[nodiscard]] Runtime& getRuntime() const;
    [[nodiscard]] const CompositeType& getType() const;
    [[nodiscard]] const BindingType& getTypeContract() const;
    [[nodiscard]] const VariableBinding& getVariableBinding(NomadIndex slot) const;
    [[nodiscard]] const PropertyBinding& getPropertyBinding(NomadIndex slot) const;
    [[nodiscard]] const MethodBinding& getMethodBinding(NomadIndex slot) const;
    [[nodiscard]] CallableId getConstructorId(NomadIndex slot) const;
    void validateStructStorage(std::span<const RuntimeValue> storage) const;
    void validateInterpreter(const Interpreter& interpreter) const;

private:
    Runtime& m_runtime;
    BindingType m_contract;
    const CompositeType* m_type;
    std::vector<VariableBinding> m_variables;
    std::vector<PropertyBinding> m_properties;
    std::vector<MethodBinding> m_methods;
    std::vector<CallableId> m_constructors;
    std::vector<std::pair<NomadIndex, const Type*>> m_storageReferences;
};

[[nodiscard]] InterpreterValue makeBindingStringValue(const Type& type, const NomadString& text);
[[nodiscard]] InterpreterValue makeBindingArrayValue(const Type& type, const Array1dObjectRef& array);
[[nodiscard]] Array1dObjectRef getBindingArrayValue(const InterpreterValue& value);

} // namespace nomad
