// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/ScriptProperty.hpp>

#include <utility>

namespace nomad {

ScriptProperty::ScriptProperty(
    const PropertyId id,
    const CompositeType* owner,
    NomadString name,
    const Method* getter,
    const Method* setter
):
    Property(id, owner, std::move(name), nullptr),
    m_getter(getter),
    m_setter(setter)
{
}

const Type* ScriptProperty::getValueType() const {

    return m_getter->getReturnType();
}

bool ScriptProperty::hasGetterMethod() const noexcept {

    return m_getter != nullptr;
}

bool ScriptProperty::hasSetterMethod() const noexcept {

    return m_setter != nullptr;
}

CallableId ScriptProperty::getGetterMethodId() const noexcept {

    return m_getter->getId();
}

CallableId ScriptProperty::getSetterMethodId() const noexcept {

    return m_setter != nullptr ? m_setter->getId() : CallableId::INVALID;
}

} // namespace nomad
