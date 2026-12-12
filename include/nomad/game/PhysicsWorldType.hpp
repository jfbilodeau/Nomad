// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ClassType.hpp>

namespace nomad {

class PhysicsWorldType final : public ClassType {
public:
    PhysicsWorldType(Runtime* runtime, TypeId id);
};

} // namespace nomad
