// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/ScriptBindings.hpp>

#include <utility>

namespace nomad {

ScriptBindings::ScriptBindings(Runtime& runtime) : m_runtime(&runtime) {
}

Runtime& ScriptBindings::getRuntime() const {
    return *m_runtime;
}

const ScriptClassBinding& ScriptBindings::getClassBinding(const BindingClass& contract) {
    for (const auto& adapter : m_typeAdapters) {
        const auto* binding = dynamic_cast<const ScriptClassBinding*>(adapter.get());
        if (binding != nullptr && binding->getContract() == contract) {
            return *binding;
        }
    }

    auto binding = std::unique_ptr<ScriptClassBinding>(new ScriptClassBinding(*m_runtime, contract));
    const auto& result = *binding;
    m_typeAdapters.push_back(std::move(binding));

    return result;
}

const TypeAdapter& ScriptBindings::getTypeAdapter(const BindingType& contract) {
    for (const auto& adapter : m_typeAdapters) {
        if (adapter->getTypeContract() == contract) {
            return *adapter;
        }
    }

    auto adapter = std::make_unique<TypeAdapter>(*m_runtime, contract);
    const auto& result = *adapter;
    m_typeAdapters.push_back(std::move(adapter));

    return result;
}

const HubAdapter& ScriptBindings::getHubAdapter(const BindingHub& contract) {
    for (const auto& adapter : m_hubAdapters) {
        if (adapter->getContract() == contract) {
            return *adapter;
        }
    }

    auto adapter = std::make_unique<HubAdapter>(*m_runtime, contract);
    const auto& result = *adapter;
    m_hubAdapters.push_back(std::move(adapter));

    return result;
}

} // namespace nomad
