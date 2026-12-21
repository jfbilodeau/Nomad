// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/collections/Array1Type.hpp>

#include <nomad/compiler/CompilerDiagnostic.hpp>

#include <nomad/modules/AdapterResolution.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterValue.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/ClassType.hpp>
#include <nomad/script/CompositeType.hpp>
#include <nomad/script/Closure.hpp>
#include <nomad/script/NativeProperty.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <algorithm>
#include <utility>

namespace nomad {

namespace {

[[noreturn]] void adapterError(const NomadString& message) {
    throw NomadException("Type adapter: " + message);
}

Array1dObject* requireArrayValue(const Type& type, NomadObject* object) {
    const auto* expected = dynamic_cast<const Array1Type*>(&type);
    if (expected == nullptr) {
        adapterError("expected a writable one-dimensional array type");
    }

    auto* array = dynamic_cast<Array1dObject*>(object);
    if (array == nullptr || array->getElementType() != expected->getElementType()) {
        adapterError("array has an incompatible element type or runtime, or is unbound");
    }

    return array;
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
        adapterError("parameter count mismatch for '" + callable.getQualifiedName() + "'");
    }

    for (auto index = NomadIndex{0}; index < types.size(); ++index) {
        if (callable.getParameters()[index].type != types[index]) {
            adapterError("parameter type mismatch for '" + callable.getQualifiedName() + "'");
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

void requireCallbackValue(const FunctionType& type, const NomadObject* object) {
    if (!type.isSignatureResolved()) {
        adapterError("delegate requires a resolved signature");
    }

    if (object == nullptr) {
        return;
    }

    const auto* closure = dynamic_cast<const Closure*>(object);
    if (closure == nullptr) {
        adapterError("delegate value does not contain a closure");
    }

    if (closure->isEmpty()) {
        const auto* emptyType = closure->getEmptyType();
        if (emptyType->getRuntime() != type.getRuntime() || !type.sameType(emptyType)) {
            adapterError("empty delegate belongs to another type or runtime");
        }

        return;
    }

    const auto* function = closure->getFunction();
    if (
        type.getRuntime()->getScriptFunction(function->getId()) != function ||
        !function->isCompiled() ||
        !closure->acceptsArgumentCount(type.getParameterCount()) ||
        function->getReturnType() == nullptr ||
        !type.getReturnType()->sameType(function->getReturnType())
    ) {
        adapterError("delegate closure has an incompatible signature or runtime");
    }

    if (const auto* receiverType = type.getReceiverType()) {
        const auto receiverCapture = function->getCaptureId("this");
        if (receiverCapture == NOMAD_INVALID_ID || closure->getCaptureType(receiverCapture) != receiverType) {
            adapterError("delegate closure has an incompatible bound receiver");
        }
    }

    for (auto index = NomadIndex{0}; index < type.getParameterCount(); ++index) {
        if (!type.getParameterType(index)->sameType(function->getParameterType(toNomadId(index)))) {
            adapterError("delegate parameter type mismatch");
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
    if (m_contract.layout.has_value()) {
        if (!m_type->isStruct() || m_type->getSize() != m_contract.layout->size) {
            adapterError("struct storage size mismatch for '" + m_contract.name + "'");
        }

        std::vector<BindingStorageField> fields;
        const auto appendLayout = [&](auto&& append, const CompositeType& owner,
            const NomadString& prefix, const NomadIndex offset) -> void {
            for (const auto* field : owner.getVariables()) {
                const auto* type = field->getValueType();
                const auto name = prefix + field->getName();
                const auto fieldOffset = offset + owner.getFieldOffset(field->getId());
                fields.push_back({name, type->getTypeName(), fieldOffset, type->getSize()});
                if (type->isStruct()) {
                    append(append, *type->asCompositeType(), name + ".", fieldOffset);
                } else if (type->getStorage() == TypeStorage::Object && !type->isString()) {
                    m_storageReferences.emplace_back(fieldOffset, type);
                }
            }
        };
        appendLayout(appendLayout, *m_type, {}, 0);
        if (fields != m_contract.layout->fields) {
            adapterError("struct field layout mismatch for '" + m_contract.name + "'");
        }
    }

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
            adapterError(describeResolveFailure(m_contract.name + "." + expected.name, method));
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
            adapterError(describeResolveFailure(m_contract.name, constructor));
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

void TypeAdapter::validateInterpreter(const Interpreter& interpreter) const {
    if (interpreter.getVirtualMachine().getRuntime() != &m_runtime) {
        adapterError("interpreter belongs to another runtime");
    }
}

void TypeAdapter::validateStructStorage(const std::span<const RuntimeValue> storage) const {
    if (!m_type->isStruct() || storage.size() != m_type->getSize()) {
        adapterError("struct storage mismatch for '" + m_contract.name + "'");
    }

    for (const auto& [offset, type] : m_storageReferences) {
        auto* object = storage[offset].getObjectValue();
        if (object == nullptr) {
            continue;
        }

        if (const auto* callback = type->asCallback()) {
            adapter::requireCallbackValue(*callback, object);
        } else if (dynamic_cast<const Array1Type*>(type) != nullptr) {
            (void)requireArrayValue(*type, object);
        } else if (const auto* script = object->asScriptObject()) {
            if (script->getClassType() != type) {
                adapterError("object field belongs to another type or runtime");
            }
        }
    }
}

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

InterpreterValue makeBindingArrayValue(const Type& type, const Array1dObjectRef& array) {
    RuntimeValue value;
    value.setObjectValue(requireArrayValue(type, array.get()));

    return InterpreterValue(&type, value);
}

Array1dObjectRef getBindingArrayValue(const InterpreterValue& value) {
    const auto* type = value.getType();
    if (type == nullptr) {
        adapterError("array value has no type");
    }

    return Array1dObjectRef(requireArrayValue(*type, value.getValue().getObjectValue()));
}

} // namespace nomad
