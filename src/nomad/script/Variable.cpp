// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/Variable.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/script/CompositeType.hpp>
#include <nomad/script/Member.hpp>

#include <nomad/system/String.hpp>

#include <limits>
#include <utility>

namespace nomad {

Variable::Variable(
    const MemberVariableId id,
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
{
}

MemberVariableId Variable::getId() const {

    return m_id;
}

const ClassType* Variable::getClassType() const {

    return m_ownerType != nullptr ? m_ownerType->asClassType() : nullptr;
}

const CompositeType* Variable::getOwnerType() const {

    return m_ownerType;
}

const NomadString& Variable::getName() const {

    return m_name;
}

const Type* Variable::getValueType() const {

    return m_valueType;
}

const NomadString& Variable::getDoc() const {

    return m_doc;
}

void Variable::setDocumentation(NomadString documentation) {
    m_doc = std::move(documentation);
}

bool Variable::hasExplicitInitializer() const {

    return m_hasExplicitInitializer;
}

MemberVisibility Variable::getVisibility() const {
    return m_visibility;
}

void Variable::setVisibility(const MemberVisibility visibility) {
    m_visibility = visibility;
}

MemberVisibility Variable::getSetterVisibility() const {
    return m_visibility == MemberVisibility::Private ? m_visibility : m_setterVisibility;
}

void Variable::setSetterVisibility(const MemberVisibility visibility) {
    m_setterVisibility = visibility;
}

void Variable::setHasExplicitInitializer(const bool hasExplicitInitializer) {
    m_hasExplicitInitializer = hasExplicitInitializer;
}

VariableDefinition::VariableDefinition(const NomadString& name, const Type* type):
    m_name(name),
    m_type(type)
{}

const NomadString& VariableDefinition::getName() const {
    return m_name;
}

void VariableDefinition::setType(const Type* type) {
    m_type = type;
}

const Type* VariableDefinition::getType() const {
    return m_type;
}

bool VariableDefinition::isWritten() const {
    return m_isWritten;
}

void VariableDefinition::setWritten(const bool written) {
    m_isWritten = written;
}

bool VariableDefinition::isRead() const {
    return m_isRead;
}

void VariableDefinition::setRead(const bool read) {
    m_isRead = read;
}

VariableId VariableMap::registerVariable(const NomadString& name, const Type* type) {
    auto variableId = getVariableId(name);

    if (variableId.isInvalid()) {
        variableId = VariableId{toNomadId(m_variables.size())};
        m_variables.emplace_back(name, type);
    } else {
        const auto existingType = getVariableType(variableId);

        if (existingType == nullptr) {
            setVariableType(variableId, type);
        } else if (type != nullptr && existingType != type) {
            const auto& originalType = existingType->getTypeName();
            const auto& newType = type->getTypeName();

            log::error("Redefining variable `" + name + "` from `" + originalType + "` to `" + newType + "`. Ignoring");
        }
    }

    return variableId;
}

VariableId VariableMap::getVariableId(const NomadString& name) const {
    for (NomadIndex i = 0; i < m_variables.size(); ++i) {
        if (m_variables[i].getName() == name) {
            return VariableId{toNomadId(i)};
        }
    }

    return VariableId::INVALID;
}

const NomadString& VariableMap::getVariableName(const VariableId variableId) const {
    return m_variables[toNomadIndex(variableId.id)].getName();
}

void VariableMap::setVariableType(const VariableId variableId, const Type* type) {
    m_variables[toNomadIndex(variableId.id)].setType(type);
}

const Type* VariableMap::getVariableType(const VariableId variableId) const {
    return m_variables[toNomadIndex(variableId.id)].getType();
}

NomadIndex VariableMap::getVariableCount() const {
    return m_variables.size();
}

NomadIndex VariableMap::getVariableOffset(const VariableId variableId) const {
    if (isIdOutOfRange(variableId.id, m_variables.size())) {
        throw NomadException("Variable ID out of range");
    }

    auto offset = NomadIndex{0};
    for (auto index = NomadIndex{0}; index < toNomadIndex(variableId.id); ++index) {
        const auto& variable = m_variables[index];
        const auto* type = variable.getType();
        if (type == nullptr) {
            throw NomadException("Cannot calculate variable layout: type of '" + variable.getName() + "' is unresolved");
        }
        const auto size = type->getSize();
        if (size > std::numeric_limits<NomadIndex>::max() - offset) {
            throw NomadException("Variable storage size exceeds the maximum slot count at '" + variable.getName() + "'");
        }
        offset += size;
    }
    return offset;
}

NomadIndex VariableMap::getStorageSize() const {
    auto size = NomadIndex{0};
    for (const auto& variable : m_variables) {
        const auto* type = variable.getType();
        if (type == nullptr) {
            throw NomadException("Cannot calculate variable layout: type of '" + variable.getName() + "' is unresolved");
        }
        const auto variableSize = type->getSize();
        if (variableSize > std::numeric_limits<NomadIndex>::max() - size) {
            throw NomadException("Variable storage size exceeds the maximum slot count at '" + variable.getName() + "'");
        }
        size += variableSize;
    }
    return size;
}

bool VariableMap::isWritten(const VariableId variableId) const {
    return m_variables[toNomadIndex(variableId.id)].isWritten();
}

void VariableMap::setWritten(const VariableId variableId, const bool written) {
    m_variables[toNomadIndex(variableId.id)].setWritten(written);
}

bool VariableMap::isRead(const VariableId variableId) const {
    return m_variables[toNomadIndex(variableId.id)].isRead();
}

void VariableMap::setRead(const VariableId variableId, const bool read) {
    m_variables[toNomadIndex(variableId.id)].setRead(read);
}

VariableList::VariableList(const VariableMap* variableMap):
    m_variableMap(*variableMap) {
    m_variableValues.resize(m_variableMap.getVariableCount());

    for (NomadIndex i = 0; i < m_variableMap.getVariableCount(); ++i) {
        const auto variableId = VariableId{toNomadId(i)};
        const auto type = m_variableMap.getVariableType(variableId);

        if (type != nullptr) {
            type->initValue(&m_variableValues[i]);
        } else {
            log::warning("Initializing variable ID " + toString(variableId.id) + " with null type" );
        }
    }
}

VariableList::~VariableList() {
    for (NomadIndex i = 0; i < m_variableMap.getVariableCount(); ++i) {
        const auto variableId = VariableId{toNomadId(i)};

        auto type = m_variableMap.getVariableType(variableId);

        type->freeValue(&m_variableValues[i]);
    }
}

VariableId VariableList::getVariableId(const NomadString& name) const {
    return m_variableMap.getVariableId(name);
}

const NomadString& VariableList::getVariableName(VariableId variableId) const {
    return m_variableMap.getVariableName(variableId);
}

const Type* VariableList::getVariableType(VariableId variableId) const {
    return m_variableMap.getVariableType(variableId);
}

NomadIndex VariableList::getVariableCount() const {
    return m_variableMap.getVariableCount();
}

RuntimeValue* VariableList::setVariableValue(const VariableId variableId, const RuntimeValue& value) {
    if (isIdOutOfRange(variableId.id, m_variableValues.size())) {
        return nullptr;
    }

    setUncheckedVariableValue(variableId, value);

    return &m_variableValues[toNomadIndex(variableId.id)];
}

const RuntimeValue* VariableList::getVariableValue(const VariableId variableId) const {
    if (isIdOutOfRange(variableId.id, m_variableValues.size())) {
        return nullptr;
    }

    return &getUncheckedVariableValue(variableId);
}

} // nomad
