// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/Property.hpp>

#include <nomad/script/CompositeType.hpp>
#include <nomad/script/Member.hpp>

#include <utility>

namespace nomad {

Property::Property(
    PropertyId id,
    const CompositeType* ownerType,
    NomadString name,
    const Type* valueType,
    NomadString doc
):
    m_id(id),
    m_ownerType(ownerType),
    m_name(std::move(name)),
    m_valueType(valueType),
    m_doc(std::move(doc)),
    m_visibility(MemberVisibility::Public),
    m_setterVisibility(MemberVisibility::Public)
{}

Property::~Property() = default;

PropertyId Property::getId() const {
    return m_id;
}

const ClassType* Property::getClassType() const {
    return m_ownerType != nullptr ? m_ownerType->asClassType() : nullptr;
}

const CompositeType* Property::getOwnerType() const {
    return m_ownerType;
}

const Hub* Property::getDeclaringHub() const {
    return nullptr;
}

CallableId Property::getGetterCallableId() const noexcept {
    return getGetterMethodId();
}

CallableId Property::getSetterCallableId() const noexcept {
    return getSetterMethodId();
}

bool Property::hasGetterCallable() const noexcept {
    return getGetterCallableId().isValid();
}

bool Property::hasSetterCallable() const noexcept {
    return getSetterCallableId().isValid();
}

const NomadString& Property::getName() const {
    return m_name;
}

const Type* Property::getValueType() const {
    return m_valueType;
}

void Property::setValueType(const Type* valueType) {
    m_valueType = valueType;
}

const NomadString& Property::getDoc() const {
    return m_doc;
}

void Property::setDocumentation(NomadString documentation) {
    m_doc = std::move(documentation);
}

MemberVisibility Property::getVisibility() const {
    return m_visibility;
}

void Property::setVisibility(const MemberVisibility visibility) {
    m_visibility = visibility;
}

MemberVisibility Property::getSetterVisibility() const {
    return m_visibility == MemberVisibility::Private ? m_visibility : m_setterVisibility;
}

void Property::setSetterVisibility(const MemberVisibility visibility) {
    m_setterVisibility = visibility;
}

const NativeProperty* Property::asNativeProperty() const {
    return nullptr;
}

bool Property::hasGetterMethod() const noexcept {

    return getGetterMethodId().isValid();
}

bool Property::hasSetterMethod() const noexcept {

    return getSetterMethodId().isValid();
}

CallableId Property::getGetterMethodId() const noexcept {

    return CallableId::INVALID;
}

CallableId Property::getSetterMethodId() const noexcept {

    return CallableId::INVALID;
}

} // namespace nomad
