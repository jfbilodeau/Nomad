// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Reference.hpp>

namespace nomad {

[[nodiscard]] NomadString getArraySourceTypeName(NomadStringView elementTypeName, NomadIndex dimensionCount);

class ArrayObject;

using ArrayObjectRef = Reference<ArrayObject>;

class ArrayType : public ClassType {
public:
    ArrayType(const ArrayType&) = delete;
    ArrayType& operator=(const ArrayType&) = delete;
    ~ArrayType() override;

    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getSourceTypeName() const override;
    [[nodiscard]] const Type* getElementType() const;
    [[nodiscard]] NomadIndex getDimensionCount() const;

protected:
    ArrayType(
        Runtime* runtime,
        TypeId id,
        NomadString name,
        ClassMode mode,
        const Type* elementType,
        NomadIndex dimensionCount,
        bool readOnly = false
    );
    [[nodiscard]] virtual ArrayObject* createEmptyArray() const = 0;

private:
    NomadIndex m_dimensionCount;
    mutable ArrayObjectRef m_emptyArray;
};

} // namespace nomad
