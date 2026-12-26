// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ClassType.hpp>

namespace nomad {

class TextureType final : public ClassType {
public:
    TextureType(Runtime* runtime, TypeId id);
};

} // namespace nomad
