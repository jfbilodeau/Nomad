// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/modules/AdapterResolution.hpp>

#include <nomad/interpreter/InterpreterValue.hpp>

#include <nomad/script/CompositeType.hpp>
#include <nomad/script/NativeProperty.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>

#include <algorithm>
#include <utility>

namespace nomad {

namespace {

[[noreturn]] void adapterError(const NomadString& message) {
    throw NomadException("Type adapter: " + message);
}

const CompositeType* resolveAdapterType(Runtime& runtime, const BindingType& contract) {
    const auto* type = runtime.getTypeByName(contract.name);
    const auto* composite = type != nullptr ? type->asCompositeType() : nullptr;
    if (composite == nullptr) {
        adapterError("missing class or struct '" + contract.name + "'");
    }

    switch (contract.kind) {
    case BindingTypeKind::Class:
        if (type->asClassType() == nullptr) {
            adapterError("expected a class for '" + contract.name + "'");
        }

        break;
    case BindingTypeKind::Struct:
        if (type->asStructType() == nullptr) {
            adapterError("expected a struct for '" + contract.name + "'");
        }

        break;
    default:
        adapterError("invalid type kind for '" + contract.name + "'");
    }

    return composite;
}

} // namespace

namespace adapter {

const Type* resolveValueType(Runtime& runtime, const NomadString& name) {
    const auto* type = runtime.getTypeByName(name);
    if (type == nullptr) {
        adapterError("missing value type '" + name + "'");
    }

    return type;
}

std::vector<const Type*> resolveParameters(Runtime& runtime, const std::vector<NomadString>& names) {
    std::vector<const Type*> types;
    types.reserve(names.size());
    for (const auto& name : names) {
        types.push_back(resolveValueType(runtime, name));
    }

    return types;
}

void requireExactParameters(const Callable& callable, const std::vector<const Type*>& types) {
    if (callable.getParameterCount() != types.size()) {
        adapterError("parameter count mismatch for '" + callable.getName() + "'");
    }

    for (auto index = NomadIndex{0}; index < types.size(); ++index) {
        if (callable.getParameters()[index].type != types[index]) {
            adapterError("parameter type mismatch for '" + callable.getName() + "'");
        }
    }
}

void requireEnums(Runtime& runtime, const std::vector<BindingEnum>& enums) {
    for (const auto& expected : enums) {
        const auto* type = runtime.getTypeByName(expected.name);
        const auto* enumeration = type != nullptr ? type->asEnum() : nullptr;
        if (enumeration == nullptr || enumeration->getValueCount() != expected.values.size()) {
            adapterError("enum mismatch for '" + expected.name + "'");
        }

        for (const auto& value : expected.values) {
            NomadInteger actual{};
            if (!enumeration->getValueByName(value.name, actual) || actual != value.value) {
                adapterError("enum mapping mismatch for '" + expected.name + "." + value.name + "'");
            }
        }
    }
}

} // namespace adapter

bool BindingEnum::operator==(const BindingEnum& other) const {
    return name == other.name && std::ranges::equal(values, other.values, [](const auto& first, const auto& second) {
        return first.name == second.name && first.value == second.value;
    });
}

TypeAdapter::TypeAdapter(Runtime& runtime, BindingType contract):
    m_runtime(runtime),
    m_contract(std::move(contract)),
    m_type(resolveAdapterType(runtime, m_contract))
{
    adapter::requireEnums(runtime, m_contract.enums);
    for (const auto& expected : m_contract.fields) {
        const auto* field = m_type->getVariable(expected.name);
        const auto* valueType = adapter::resolveValueType(runtime, expected.type);
        if (field == nullptr || field->getValueType() != valueType) {
            adapterError("stored field mismatch for '" + m_contract.name + "." + expected.name + "'");
        }

        m_variables.push_back({
            field->getId(),
            valueType,
            m_type->getFieldIndex(field->getId()),
            m_type->getFieldOffset(field->getId())
        });
    }

    for (const auto& expected : m_contract.properties) {
        const auto* property = m_type->getProperty(expected.name);
        const auto* valueType = adapter::resolveValueType(runtime, expected.type);
        if (property == nullptr || property->getValueType() != valueType) {
            adapterError("property mismatch for '" + m_contract.name + "." + expected.name + "'");
        }

        const auto* native = property->asNativeProperty();
        const auto readable = property->hasGetterCallable() ||
            (native != nullptr && native->hasGetterCallback());
        const auto writable = property->hasSetterCallable() ||
            (native != nullptr && native->hasSetterCallback());
        if ((expected.readable && !readable) || (expected.writable && !writable)) {
            adapterError("missing property accessor for '" + m_contract.name + "." + expected.name + "'");
        }

        m_properties.push_back({
            property->getId(),
            valueType,
            property->getGetterCallableId(),
            property->getSetterCallableId(),
            expected.readable,
            expected.writable
        });
    }

    for (const auto& expected : m_contract.methods) {
        const auto parameters = adapter::resolveParameters(runtime, expected.parameters);
        const auto method = runtime.resolveMethod(m_type, expected.name, parameters);
        if (!method.isResolved()) {
            adapterError(runtime.describeResolveFailure(m_contract.name + "." + expected.name, method));
        }

        const auto* callable = runtime.getMethod(method.id);
        adapter::requireExactParameters(*callable, parameters);
        if (callable->getReturnType() != adapter::resolveValueType(runtime, expected.returnType)) {
            adapterError("return type mismatch for '" + m_contract.name + "." + expected.name + "'");
        }

        m_methods.push_back({method.id, callable->getReceiverType() != nullptr});
    }

    for (const auto& expected : m_contract.constructors) {
        const auto parameters = adapter::resolveParameters(runtime, expected);
        const auto constructor = runtime.resolveConstructor(m_type, parameters);
        if (!constructor.isResolved()) {
            adapterError(runtime.describeResolveFailure(m_contract.name, constructor));
        }

        const auto* callable = runtime.getConstructor(constructor.id);
        adapter::requireExactParameters(*callable, parameters);
        if (callable->getConstructedType() != m_type) {
            adapterError("constructor produces another type for '" + m_contract.name + "'");
        }

        m_constructors.push_back(constructor.id);
    }
}

TypeAdapter::~TypeAdapter() = default;

Runtime& TypeAdapter::getRuntime() const {
    return m_runtime;
}

const CompositeType& TypeAdapter::getType() const {
    return *m_type;
}

const BindingType& TypeAdapter::getTypeContract() const {
    return m_contract;
}

const TypeAdapter::VariableBinding& TypeAdapter::getVariableBinding(const NomadIndex slot) const {
    if (slot >= m_variables.size()) {
        adapterError("variable slot out of range for '" + m_contract.name + "'");
    }

    return m_variables[slot];
}

const TypeAdapter::PropertyBinding& TypeAdapter::getPropertyBinding(const NomadIndex slot) const {
    if (slot >= m_properties.size()) {
        adapterError("property slot out of range for '" + m_contract.name + "'");
    }

    return m_properties[slot];
}

const TypeAdapter::MethodBinding& TypeAdapter::getMethodBinding(const NomadIndex slot) const {
    if (slot >= m_methods.size()) {
        adapterError("method slot out of range for '" + m_contract.name + "'");
    }

    return m_methods[slot];
}

CallableId TypeAdapter::getConstructorId(const NomadIndex slot) const {
    if (slot >= m_constructors.size()) {
        adapterError("constructor slot out of range for '" + m_contract.name + "'");
    }

    return m_constructors[slot];
}

InterpreterValue makeBindingStringValue(const Type& type, const NomadString& text) {
    if (&type != type.getRuntime()->getStringType()) {
        adapterError("string value requires the registered string type");
    }

    RuntimeValue value;
    const RuntimeValueGuard guard(type, &value);
    value.setStringValue(text);

    return InterpreterValue(&type, value);
}

} // namespace nomad
