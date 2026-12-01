// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <HostAllocatedObject.hpp>

namespace nomad::test {

HostAllocatedObject::HostAllocatedObject(const ClassType& type, HostAllocationCounts& counts):
    ScriptObject(&type),
    m_counts(counts),
    m_payload(std::make_unique<NomadInteger>(41))
{
    ++m_counts.created;
}

HostAllocatedObject::~HostAllocatedObject() {
    ++m_counts.destroyed;
}

NomadInteger HostAllocatedObject::getPayloadValue() const {
    return *m_payload;
}

} // namespace nomad::test
