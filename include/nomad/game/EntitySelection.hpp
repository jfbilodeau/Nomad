// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/collections/Array1dObject.hpp>

#include <nomad/game/EntityObject.hpp>

#include <span>

namespace nomad {

class VirtualMachine;

namespace generated::game {
class game_SelectPredicate;
}

[[nodiscard]] Array1dObjectRef selectEntities(
    VirtualMachine& machine,
    const generated::game::game_SelectPredicate& predicate,
    std::span<const EntityObjectRef> candidates
);

} // namespace nomad
