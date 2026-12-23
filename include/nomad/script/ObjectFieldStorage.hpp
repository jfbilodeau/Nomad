// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/CompositeType.hpp>

#include <span>
#include <vector>

namespace nomad {

class ObjectFieldStorage final {
public:
    ObjectFieldStorage() = default;
    explicit ObjectFieldStorage(const CompositeType& type);
    // Validation precedes adoption; rejected values remain caller-owned.
    ObjectFieldStorage(
        std::vector<CompositeType::StoredFieldLayout> fields,
        std::vector<RuntimeValue>&& values
    );
    ObjectFieldStorage(const ObjectFieldStorage&) = delete;
    ObjectFieldStorage& operator=(const ObjectFieldStorage&) = delete;
    ~ObjectFieldStorage();

    [[nodiscard]] NomadIndex getFieldCount() const;
    [[nodiscard]] NomadIndex getStorageSize() const;
    [[nodiscard]] const Type* getFieldType(NomadIndex index) const;
    [[nodiscard]] const RuntimeValue& getField(NomadIndex index) const;
    void setField(NomadIndex index, const RuntimeValue& value);
    [[nodiscard]] RuntimeValue& getStorageValue(NomadIndex offset) { return m_values.data()[offset]; }
    [[nodiscard]] const RuntimeValue& getStorageValue(NomadIndex offset) const { return m_values.data()[offset]; }
    [[nodiscard]] std::span<RuntimeValue> getFieldStorage(NomadIndex index);
    [[nodiscard]] std::span<const RuntimeValue> getFieldStorage(NomadIndex index) const;
    void setFieldStorage(
        NomadIndex index,
        std::span<const RuntimeValue> value,
        std::span<RuntimeValue> scratch = {}
    );

private:
    void validateFieldAccess(NomadIndex index) const;
    void validateSingleSlotFieldAccess(NomadIndex index) const;

    std::vector<CompositeType::StoredFieldLayout> m_fields;
    std::vector<RuntimeValue> m_values;
    bool m_adoptedValues = false;
};

} // namespace nomad
