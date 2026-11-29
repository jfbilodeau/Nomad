// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/EnumType.hpp>

namespace nomad {

class VirtualMachine;

struct BindingEnum {
    NomadString name;
    std::vector<EnumValueDefinition> values;

    [[nodiscard]] bool operator==(const BindingEnum& other) const;
};

struct BindingClass {
    NomadString name;
    std::vector<BindingField> fields;
    std::vector<BindingEnum> enums;

    [[nodiscard]] bool operator==(const BindingClass&) const = default;
};

enum class BindingValueKind {
    Boolean = 1,
    Integer,
    Float,
    String,
};

[[nodiscard]] bool isScriptBindingClass(const ClassType& type);

// Helper-owned, immutable resolution of one contract. Slots follow contract field order,
// independently of the runtime's property IDs or the script's field order.
class ScriptClassBinding final : public TypeAdapter {
public:
    ScriptClassBinding(const ScriptClassBinding&) = delete;
    ScriptClassBinding& operator=(const ScriptClassBinding&) = delete;

    [[nodiscard]] const BindingClass& getContract() const;
    [[nodiscard]] const ClassType* getClassType() const;
    [[nodiscard]] MemberVariableId getMemberId(NomadIndex slot) const;
    [[nodiscard]] NomadIndex getFieldIndex(NomadIndex slot, BindingValueKind kind) const;
    [[nodiscard]] NomadObject* construct(VirtualMachine& machine) const;

private:
    friend class ScriptBindings;
    ScriptClassBinding(Runtime& runtime, const BindingClass& contract);

    BindingClass m_contract;
    const ClassType* m_classType;
    std::vector<BindingValueKind> m_valueKinds;
};

} // namespace nomad
