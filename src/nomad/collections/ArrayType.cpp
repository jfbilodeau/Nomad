// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/collections/ArrayType.hpp>

#include <nomad/collections/ArrayObject.hpp>

namespace nomad {

ArrayType::ArrayType(
    Runtime* runtime,
    TypeId id,
    NomadString name,
    const ClassMode mode,
    const Type* elementType,
    const NomadIndex dimensionCount,
    const bool readOnly
):
    ClassType(
        runtime, id, std::move(name), mode,
        {elementType},
        readOnly ? "A read-only fixed-size array." :
            "A fixed-size array. Explicit construction requires one positive int size per dimension."
    ),
    m_dimensionCount(dimensionCount)
{
    if (elementType == nullptr || elementType->isVoid() || elementType->isInternal()) {
        throw NomadException("Array element type must be a public, non-void type");
    }
    if (dimensionCount < 1 || dimensionCount > 3) {
        throw NomadException("Array dimension count must be between 1 and 3");
    }
}

ArrayType::~ArrayType() = default;

void ArrayType::initValue(RuntimeValue* value) const {
    if (m_emptyArray == nullptr) {
        m_emptyArray = Reference<ArrayObject>::adopt(createEmptyArray());
    }
    addRef(m_emptyArray.get());
    value->setObjectValue(m_emptyArray.get());
}

const Type* ArrayType::getElementType() const {
    return getTypeArguments()[0];
}

NomadIndex ArrayType::getDimensionCount() const {
    return m_dimensionCount;
}

} // namespace nomad
