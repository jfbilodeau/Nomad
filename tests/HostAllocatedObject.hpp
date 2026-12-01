// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ScriptObject.hpp>

#include <memory>

namespace nomad::test {

struct HostAllocationCounts {
    NomadIndex created = 0;
    NomadIndex destroyed = 0;
};

class HostAllocatedObject final : public ScriptObject {
public:
    HostAllocatedObject(const ClassType& type, HostAllocationCounts& counts);
    HostAllocatedObject(const HostAllocatedObject&) = delete;
    HostAllocatedObject& operator=(const HostAllocatedObject&) = delete;
    ~HostAllocatedObject() override;

    [[nodiscard]] NomadInteger getPayloadValue() const;

private:
    HostAllocationCounts& m_counts;
    std::unique_ptr<NomadInteger> m_payload;
};

using HostAllocatedObjectRef = Reference<HostAllocatedObject>;

} // namespace nomad::test
