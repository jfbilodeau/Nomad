// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/Closure.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/ScriptCallable.hpp>

#include <stdexcept>
#include <utility>

namespace nomad {

namespace {

std::vector<CompositeType::StoredFieldLayout> createCaptureLayout(
    const ScriptFunction* function,
    const NomadIndex storageSize
) {
    if (function == nullptr) {
        throw std::invalid_argument("Closure requires a script function");
    }

    std::vector<CompositeType::StoredFieldLayout> fields;
    fields.reserve(function->getCaptureCount());
    auto offset = NomadIndex{0};
    for (const auto& capture : function->getCaptures()) {
        if (capture.type == nullptr || capture.type->isVoid()) {
            throw std::invalid_argument("Closure captures require resolved non-void types");
        }

        const auto size = capture.type->getSize();
        if (size > storageSize - offset) {
            throw std::invalid_argument("Closure storage does not match its capture layout");
        }

        fields.push_back({capture.type, offset, size});
        offset += size;
    }

    if (offset != storageSize) {
        throw std::invalid_argument("Closure storage does not match its capture layout");
    }

    return fields;
}

} // namespace

Closure::Closure(const FunctionType& emptyType):
    m_emptyType(&emptyType)
{
    if (!emptyType.isSignatureResolved()) {
        throw std::invalid_argument("Empty closure requires a resolved delegate type");
    }
}

Closure::Closure(
    const ScriptFunction* function,
    std::vector<RuntimeValue>&& captures
):
    m_function(function),
    m_fields(createCaptureLayout(function, captures.size()), std::move(captures))
{}

Closure::~Closure() = default;

const ScriptFunction* Closure::getFunction() const {
    if (isEmpty()) {
        throw NomadException("Cannot invoke an empty delegate");
    }

    return m_function;
}

bool Closure::isEmpty() const {
    return m_function == nullptr;
}

const FunctionType* Closure::getEmptyType() const {
    return m_emptyType;
}

NomadIndex Closure::getCaptureCount() const {

    return m_fields.getFieldCount();
}

bool Closure::acceptsArgumentCount(const NomadIndex argumentCount) const {
    if (isEmpty()) {
        return false;
    }

    const auto parameterCount = m_function->getParameterCount();
    const auto captureCount = getCaptureCount();

    return
        captureCount == m_function->getCaptureCount() &&
        captureCount <= parameterCount &&
        argumentCount == parameterCount - captureCount;
}

const RuntimeValue& Closure::getCaptureValue(
    const NomadIndex captureIndex
) const {
    const auto* type = getCaptureType(captureIndex);
    
    if (type->isStruct() || type->getSize() != 1) {
        throw std::invalid_argument(
            "Capture value requires scalar storage; use getCaptureStorage for structs"
        );
    }

    return getCaptureStorage(captureIndex)[0];
}

std::span<const RuntimeValue> Closure::getCaptureStorage(
    const NomadIndex captureIndex
) const {
    if (captureIndex >= getCaptureCount()) {
        throw std::out_of_range("Closure capture index is out of range");
    }

    return m_fields.getFieldStorage(captureIndex);
}

const Type* Closure::getCaptureType(const NomadIndex captureIndex) const {
    if (captureIndex >= getCaptureCount()) {
        throw std::out_of_range("Closure capture index is out of range");
    }

    return m_fields.getFieldType(captureIndex);
}

} // namespace nomad
