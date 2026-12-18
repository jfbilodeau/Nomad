// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>
#include <nomad/script/RuntimeValue.hpp>

#include <vector>

namespace nomad {

class Type;

class ListObject final : public NomadObject {
public:
    explicit ListObject(const Type* elementType);
    ~ListObject() override;

    [[nodiscard]] const Type* getElementType() const;
    [[nodiscard]] NomadIndex getCount() const;
    [[nodiscard]] std::uint64_t getStructuralVersion() const { return m_structuralVersion; }

    NomadInteger append(const RuntimeValue& value);
    void prepend(const RuntimeValue& value);
    void insert(NomadInteger index, const RuntimeValue& value);
    [[nodiscard]] bool remove(NomadInteger index);
    [[nodiscard]] bool removeFirst();
    [[nodiscard]] bool removeLast();
    void clear();
    [[nodiscard]] const RuntimeValue& getValue(NomadInteger index) const;
    void setValue(NomadInteger index, const RuntimeValue& value);

private:
    [[nodiscard]] NomadIndex validateIndex(NomadInteger index) const;
    const Type* m_elementType;
    std::vector<RuntimeValue> m_values;
    std::uint64_t m_structuralVersion = 0;
};

using ListObjectRef = Reference<ListObject>;

} // namespace nomad
