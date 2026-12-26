// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/ObjectFieldStorage.hpp>

#include <stdexcept>
#include <utility>

namespace nomad {

ObjectFieldStorage::ObjectFieldStorage(const CompositeType& type) {
    const auto variables = type.getVariables();
    m_fields.reserve(variables.size());
    for (const auto* variable : variables) {
        const auto* valueType = variable->getValueType();
        m_fields.push_back({valueType, type.getFieldOffset(variable->getId()), valueType->getSize()});
    }

    m_values.resize(type.getFieldStorageSize());
}

ObjectFieldStorage::ObjectFieldStorage(
    std::vector<CompositeType::StoredFieldLayout> fields,
    std::vector<RuntimeValue>&& values
):
    m_fields(std::move(fields)),
    m_adoptedValues(true)
{
    auto offset = NomadIndex{0};
    for (const auto& field : m_fields) {
        if (
            field.type == nullptr ||
            field.type->isVoid() ||
            field.offset != offset ||
            field.size != field.type->getSize() ||
            field.size > values.size() - offset
        ) {
            throw std::invalid_argument("Object field storage does not match its layout");
        }

        offset += field.size;
    }

    if (offset != values.size()) {
        throw std::invalid_argument("Object field storage does not match its layout");
    }

    m_values = std::move(values);
}

ObjectFieldStorage::~ObjectFieldStorage() {
    for (const auto& field : m_fields) {
        // Adopted values complete every type's release hook, including non-resource values.
        if (field.size != 0 && (m_adoptedValues || field.type->needsFree())) {
            field.type->freeValue(m_values.data() + field.offset);
        }
    }
}

NomadIndex ObjectFieldStorage::getFieldCount() const {
    return m_fields.size();
}

NomadIndex ObjectFieldStorage::getStorageSize() const {
    return m_values.size();
}

const Type* ObjectFieldStorage::getFieldType(const NomadIndex index) const {
    validateFieldAccess(index);

    return m_fields[index].type;
}

const RuntimeValue& ObjectFieldStorage::getField(const NomadIndex index) const {
    validateSingleSlotFieldAccess(index);

    return m_values[m_fields[index].offset];
}

void ObjectFieldStorage::setField(const NomadIndex index, const RuntimeValue& value) {
    validateSingleSlotFieldAccess(index);
    const auto& field = m_fields[index];
    field.type->assignValue(&value, m_values.data() + field.offset);
}

std::span<RuntimeValue> ObjectFieldStorage::getFieldStorage(const NomadIndex index) {
    validateFieldAccess(index);
    const auto& field = m_fields[index];
    if (field.size == 0) {
        return {};
    }

    return std::span<RuntimeValue>(m_values).subspan(field.offset, field.size);
}

std::span<const RuntimeValue> ObjectFieldStorage::getFieldStorage(const NomadIndex index) const {
    validateFieldAccess(index);
    const auto& field = m_fields[index];
    if (field.size == 0) {
        return {};
    }

    return std::span<const RuntimeValue>(m_values).subspan(field.offset, field.size);
}

void ObjectFieldStorage::setFieldStorage(
    const NomadIndex index,
    const std::span<const RuntimeValue> value,
    const std::span<RuntimeValue> scratch
) {
    validateFieldAccess(index);
    const auto& field = m_fields[index];
    if (value.size() != field.size) {
        throw NomadException("Script object field source storage has an incorrect slot count");
    }

    const auto scratchSize = field.type->getAssignmentScratchSize();
    if (scratch.size() < scratchSize) {
        throw NomadException("Script object field assignment has insufficient scratch storage");
    }

    const auto destination = getFieldStorage(index);
    field.type->assignValue(value.data(), destination.data(), scratch.empty() ? nullptr : scratch.data());
}

void ObjectFieldStorage::validateFieldAccess(const NomadIndex index) const {
    if (index >= m_fields.size()) {
        throw NomadException("Script object field index is out of bounds");
    }
}

void ObjectFieldStorage::validateSingleSlotFieldAccess(const NomadIndex index) const {
    validateFieldAccess(index);
    const auto& field = m_fields[index];
    if (field.size != 1 || field.type->getStorage() == TypeStorage::Struct) {
        throw NomadException("Script object field requires the field storage API");
    }
}

} // namespace nomad
