// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ClassType.hpp>

namespace nomad {

class AudioType final : public ClassType {
public:
    AudioType(Runtime* runtime, TypeId id);
};

} // namespace nomad
