// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/HubAdapter.hpp>

#include <nomad/compiler/CompilerDiagnostic.hpp>

#include <nomad/modules/AdapterResolution.hpp>

#include <nomad/script/Hub.hpp>

#include <utility>

namespace nomad {

namespace {

[[noreturn]] void hubAdapterError(const NomadString& message) {
    throw NomadException("Hub adapter: " + message);
}

} // namespace

HubAdapter::HubAdapter(Runtime& runtime, BindingHub contract):
    m_runtime(runtime),
    m_contract(std::move(contract)),
    m_hubId(runtime.getHubId(m_contract.name))
{
    const auto* hub = runtime.getHub(m_hubId);

    if (hub == nullptr) {
        hubAdapterError("missing hub '" + m_contract.name + "'");
    }

    adapter::requireEnums(runtime, m_contract.enums);
    const auto qualify = [this](const NomadString& name) {
        return m_contract.name + "." + name;
    };

    for (const auto& expected : m_contract.variables) {
        const auto* member = hub->getMember(expected.name);
        const auto name = qualify(expected.name);
        const auto* type = adapter::resolveValueType(runtime, expected.type);

        if (
            member == nullptr ||
            !std::holds_alternative<VariableId>(*member) ||
            !runtime.isHubVariable(name)
        ) {
            hubAdapterError("missing stored variable '" + name + "'");
        }

        const auto id = runtime.getContextVariableId(name);

        if (id.isInvalid() || runtime.getContextVariableType(id) != type) {
            hubAdapterError("stored variable type mismatch for '" + name + "'");
        }

        if (type->isStruct()) {
            hubAdapterError("stored struct variables are not supported by the hub variable context");
        }

        m_variables.push_back({id, type});
    }

    for (const auto& expected : m_contract.constants) {
        const auto* member = hub->getMember(expected.name);
        const auto* id = member != nullptr ? std::get_if<ConstantId>(member) : nullptr;
        const auto* type = adapter::resolveValueType(runtime, expected.type);
        if (id == nullptr || runtime.getConstantType(*id) != type) {
            hubAdapterError("constant mismatch for '" + qualify(expected.name) + "'");
        }

        m_constants.push_back({*id, type});
    }

    for (const auto& expected : m_contract.properties) {
        const auto* member = hub->getMember(expected.name);
        const auto* id = member != nullptr ? std::get_if<PropertyId>(member) : nullptr;
        const auto* property = id != nullptr ? runtime.getProperty(*id) : nullptr;
        const auto* type = adapter::resolveValueType(runtime, expected.type);

        if (
            property == nullptr ||
            property->getDeclaringHub() != hub ||
            property->getValueType() != type ||
            (expected.readable && !property->hasGetterCallable()) ||
            (expected.writable && !property->hasSetterCallable())
        ) {
            hubAdapterError("property mismatch for '" + qualify(expected.name) + "'");
        }

        m_properties.push_back({
            *id,
            type,
            property->getGetterCallableId(),
            property->getSetterCallableId(),
            expected.readable,
            expected.writable
        });
    }

    for (const auto& expected : m_contract.functions) {
        const auto parameters = adapter::resolveParameters(runtime, expected.parameters);
        const auto name = qualify(expected.name);
        const auto resolved = runtime.resolveFunction(name, parameters);

        if (!resolved.isResolved()) {
            hubAdapterError(describeResolveFailure(name, resolved));
        }

        const auto* callable = runtime.getFunction(resolved.id);
        adapter::requireExactParameters(*callable, parameters);

        if (
            callable->getDeclaringHub() != hub ||
            callable->getReturnType() != adapter::resolveValueType(runtime, expected.returnType)
        ) {
            hubAdapterError("function signature mismatch for '" + name + "'");
        }

        m_functions.push_back(resolved.id);
    }

    for (const auto& expected : m_contract.functionTemplates) {
        const auto name = qualify(expected.name);
        std::vector<CallableId> candidates;
        runtime.getFunctionIds(name, candidates);
        auto selected = CallableId::INVALID;
        for (const auto id : candidates) {
            const auto* declaration = runtime.getNativeFunctionTemplate(id);
            if (
                declaration == nullptr ||
                declaration->getDeclaringHub() != hub ||
                declaration->getSignature().typeParameters != expected.typeParameters ||
                declaration->getReturnTypeName() != expected.returnType ||
                declaration->getParameterCount() != expected.parameters.size()
            ) {
                continue;
            }

            auto matches = true;
            for (auto index = NomadIndex{0}; index < expected.parameters.size(); ++index) {
                if (declaration->getParameterTypeName(index) != expected.parameters[index].type) {
                    matches = false;
                    break;
                }
            }

            if (!matches) {
                continue;
            }

            if (selected.isValid()) {
                hubAdapterError("ambiguous foreign function template '" + name + "'");
            }

            selected = id;
        }

        if (selected.isInvalid()) {
            hubAdapterError("foreign function template signature mismatch for '" + name + "'");
        }

        m_functionTemplates.push_back(selected);
    }
}

Runtime& HubAdapter::getRuntime() const {
    return m_runtime;
}

HubId HubAdapter::getHubId() const {
    return m_hubId;
}

const BindingHub& HubAdapter::getContract() const {
    return m_contract;
}

const HubAdapter::VariableBinding& HubAdapter::getVariableBinding(const NomadIndex slot) const {
    if (slot >= m_variables.size()) {
        hubAdapterError("variable slot out of range for '" + m_contract.name + "'");
    }

    return m_variables[slot];
}

const HubAdapter::ConstantBinding& HubAdapter::getConstantBinding(const NomadIndex slot) const {
    if (slot >= m_constants.size()) {
        hubAdapterError("constant slot out of range for '" + m_contract.name + "'");
    }

    return m_constants[slot];
}

const TypeAdapter::PropertyBinding& HubAdapter::getPropertyBinding(const NomadIndex slot) const {
    if (slot >= m_properties.size()) {
        hubAdapterError("property slot out of range for '" + m_contract.name + "'");
    }

    return m_properties[slot];
}

CallableId HubAdapter::getFunctionId(const NomadIndex slot) const {
    if (slot >= m_functions.size()) {
        hubAdapterError("function slot out of range for '" + m_contract.name + "'");
    }

    return m_functions[slot];
}

CallableId HubAdapter::getFunctionTemplateId(const NomadIndex slot) const {
    if (slot >= m_functionTemplates.size()) {
        hubAdapterError("function template slot out of range for '" + m_contract.name + "'");
    }

    return m_functionTemplates[slot];
}

} // namespace nomad
