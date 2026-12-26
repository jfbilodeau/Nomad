// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ClassType.hpp>

namespace nomad {

class FontType final : public ClassType {
public:
    FontType(Runtime* runtime, TypeId id);
};

} // namespace nomad
