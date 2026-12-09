// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/NomadObject.hpp>

#include <nomad/script/Runtime.hpp>

#include <atomic>
#include <exception>

namespace nomad {

NomadObject::NomadObject() noexcept {
    Runtime::increaseObjectCount();
}

NomadObject::~NomadObject() {
    Runtime::decreaseObjectCount();
}

void NomadObject::addRef() noexcept {
    m_referenceCount.fetch_add(1, std::memory_order_relaxed);
}

void NomadObject::releaseRef() noexcept {
    const auto previous = m_referenceCount.fetch_sub(1, std::memory_order_acq_rel);
    if (previous == 0) {
        std::terminate();
    }
    if (previous == 1) {
        delete this;
    }
}

NomadIndex NomadObject::getReferenceCount() const noexcept {
    return m_referenceCount.load(std::memory_order_relaxed);
}

ScriptObject* NomadObject::asScriptObject() noexcept {

    return nullptr;
}

const ScriptObject* NomadObject::asScriptObject() const noexcept {

    return nullptr;
}

} // namespace nomad
