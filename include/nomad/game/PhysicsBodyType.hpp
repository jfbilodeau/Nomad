// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ClassType.hpp>

namespace nomad {

class PhysicsBodyType final : public ClassType {
public:
    PhysicsBodyType(Runtime* runtime, TypeId id);
};

} // namespace nomad
