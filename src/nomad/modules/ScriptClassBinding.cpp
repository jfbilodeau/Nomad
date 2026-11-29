// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/ScriptClassBinding.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <algorithm>

namespace nomad {

namespace {

[[noreturn]] void bindingError(const NomadString& message) {
    throw NomadException("Script binding contract: " + message);
}

BindingType typeContract(Runtime& runtime, const BindingClass& contract) {
    const auto* type = runtime.getTypeByName(contract.name);
    const auto* classType = type != nullptr ? type->asClassType() : nullptr;
    if (
        classType == nullptr ||
        classType->getVariables().size() != contract.fields.size() ||
        !isScriptBindingClass(*classType)
    ) {
        bindingError("class shape mismatch for '" + contract.name + "'");
    }

    return {contract.name, BindingTypeKind::Class, contract.fields, {}, {}, {{}}};
}

} // namespace

bool BindingEnum::operator==(const BindingEnum& other) const {
    return name == other.name && std::ranges::equal(values, other.values, [](const auto& first, const auto& second) {
        return first.name == second.name && first.value == second.value;
    });
}

bool isScriptBindingClass(const ClassType& type) {
    if (!type.getTypeArguments().empty() || !type.getNativeIndexers().empty() || type.getIterableInfo()) {
        return false;
    }
    const auto constructors = type.getConstructors();
    if (constructors.size() != 1 || constructors.front()->asScriptConstructor() == nullptr ||
        constructors.front()->getParameterCount() != 0 || constructors.front()->getConstructedType() != &type) {
        return false;
    }
    // Every ordinary script class has one compiler-owned field initializer method.
    const auto methods = type.getMethods();
    return methods.size() == 1 && methods.front()->getName() == type.getInitializerName() &&
        methods.front()->asScriptMethod() != nullptr && methods.front()->getParameterCount() == 0 &&
        methods.front()->getReturnType() != nullptr && methods.front()->getReturnType()->isVoid() &&
        methods.front()->getClassType() == &type;
}

ScriptClassBinding::ScriptClassBinding(Runtime& runtime, const BindingClass& contract) :
    TypeAdapter(runtime, typeContract(runtime, contract)),
    m_contract(contract),
    m_classType(getType().asClassType()) {
    for (const auto& expected : contract.enums) {
        const auto* enumType = runtime.getTypeByName(expected.name);
        const auto* enumeration = enumType == nullptr ? nullptr : enumType->asEnum();
        if (enumeration == nullptr || enumeration->getValueCount() != expected.values.size()) {
            bindingError("enum mismatch for '" + expected.name + "'");
        }
        for (const auto& value : expected.values) {
            NomadInteger actual{};
            if (!enumeration->getValueByName(value.name, actual) || actual != value.value) {
                bindingError("enum mapping mismatch for '" + expected.name + "." + value.name + "'");
            }
        }
    }
    for (auto slot = NomadIndex{0}; slot < contract.fields.size(); ++slot) {
        const auto& expected = contract.fields[slot];
        const auto* fieldType = getVariableBinding(slot).valueType;
        const auto* enumeration = fieldType->asEnum();
        auto kind = BindingValueKind::Integer;
        if (fieldType == runtime.getBooleanType()) {
            kind = BindingValueKind::Boolean;
        } else if (fieldType == runtime.getFloatType()) {
            kind = BindingValueKind::Float;
        } else if (fieldType == runtime.getStringType()) {
            kind = BindingValueKind::String;
        } else if (enumeration != nullptr) {
            if (std::ranges::none_of(contract.enums, [&](const auto& expectedEnum) {
                return expectedEnum.name == enumeration->getTypeName();
            })) {
                bindingError("unsupported field type for '" + expected.name + "'");
            }
        } else if (fieldType != runtime.getIntegerType()) {
            bindingError("unsupported field type for '" + expected.name + "'");
        }
        m_valueKinds.push_back(kind);
    }
}

const BindingClass& ScriptClassBinding::getContract() const {
    return m_contract;
}

const ClassType* ScriptClassBinding::getClassType() const {
    return m_classType;
}

MemberVariableId ScriptClassBinding::getMemberId(NomadIndex slot) const {
    return getVariableBinding(slot).id;
}

NomadIndex ScriptClassBinding::getFieldIndex(NomadIndex slot, BindingValueKind kind) const {
    const auto& field = getVariableBinding(slot);
    if (m_valueKinds[slot] != kind) {
        bindingError("wrong access type for '" + m_contract.name + "." + m_contract.fields[slot].name + "'");
    }

    return field.fieldIndex;
}

NomadObject* ScriptClassBinding::construct(VirtualMachine& machine) const {
    if (machine.getRuntime() != &getRuntime()) {
        bindingError("virtual machine belongs to another runtime");
    }

    return machine.createScriptObject(getConstructorId(0));
}

} // namespace nomad
