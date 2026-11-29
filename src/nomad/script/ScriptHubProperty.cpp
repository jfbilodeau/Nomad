// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#include <nomad/script/ScriptHubProperty.hpp>

#include <utility>

namespace nomad {

ScriptHubProperty::ScriptHubProperty(
    const PropertyId id,
    const Hub* hub,
    NomadString name,
    const Function* getter,
    const Function* setter
):
    Property(id, nullptr, std::move(name), nullptr),
    m_hub(hub),
    m_getter(getter),
    m_setter(setter)
{
}

const Hub* ScriptHubProperty::getDeclaringHub() const {
    return m_hub;
}

const Type* ScriptHubProperty::getValueType() const {
    return m_getter->getReturnType();
}

CallableId ScriptHubProperty::getGetterCallableId() const noexcept {
    return m_getter->getId();
}

CallableId ScriptHubProperty::getSetterCallableId() const noexcept {
    return m_setter != nullptr ? m_setter->getId() : CallableId::INVALID;
}

} // namespace nomad
