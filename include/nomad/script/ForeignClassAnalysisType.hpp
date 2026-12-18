// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ClassType.hpp>

namespace nomad {

class ForeignClassAnalysisType final : public ClassType {
public:
    ForeignClassAnalysisType(Runtime* runtime, TypeId id, NomadString name);
};

} // namespace nomad
