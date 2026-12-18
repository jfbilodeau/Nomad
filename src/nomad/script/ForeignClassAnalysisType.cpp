// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/ForeignClassAnalysisType.hpp>

#include <utility>

namespace nomad {

ForeignClassAnalysisType::ForeignClassAnalysisType(
    Runtime* runtime,
    const TypeId id,
    NomadString name
):
    ClassType(runtime, id, std::move(name), ClassMode::Closed)
{}

} // namespace nomad
