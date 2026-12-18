// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/script/Runtime.hpp>

namespace nomad {

struct BindingFunctionTemplate {
    NomadString name;
    std::vector<NomadString> typeParameters;
    std::vector<BindingField> parameters;
    NomadString returnType;

    [[nodiscard]] bool operator==(const BindingFunctionTemplate&) const = default;
};

struct BindingHub {
    NomadString name;
    std::vector<BindingField> variables;
    std::vector<BindingField> constants;
    std::vector<BindingProperty> properties;
    std::vector<BindingMethod> functions;
    std::vector<BindingEnum> enums{};
    std::vector<BindingFunctionTemplate> functionTemplates{};

    [[nodiscard]] bool operator==(const BindingHub&) const = default;
};

class HubAdapter final {
public:
    struct VariableBinding {
        ContextVariableId id;
        const Type* valueType;
    };

    struct ConstantBinding {
        ConstantId id;
        const Type* valueType;
    };

    HubAdapter(Runtime& runtime, BindingHub contract);
    HubAdapter(const HubAdapter&) = delete;
    HubAdapter& operator=(const HubAdapter&) = delete;

    [[nodiscard]] Runtime& getRuntime() const;
    [[nodiscard]] HubId getHubId() const;
    [[nodiscard]] const BindingHub& getContract() const;
    [[nodiscard]] const VariableBinding& getVariableBinding(NomadIndex slot) const;
    [[nodiscard]] const ConstantBinding& getConstantBinding(NomadIndex slot) const;
    [[nodiscard]] const TypeAdapter::PropertyBinding& getPropertyBinding(NomadIndex slot) const;
    [[nodiscard]] CallableId getFunctionId(NomadIndex slot) const;
    [[nodiscard]] CallableId getFunctionTemplateId(NomadIndex slot) const;

private:
    Runtime& m_runtime;
    BindingHub m_contract;
    HubId m_hubId;
    std::vector<VariableBinding> m_variables;
    std::vector<ConstantBinding> m_constants;
    std::vector<TypeAdapter::PropertyBinding> m_properties;
    std::vector<CallableId> m_functions;
    std::vector<CallableId> m_functionTemplates;
};

} // namespace nomad
