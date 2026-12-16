// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/EntitySelection.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/script/VirtualMachine.hpp>

#include <utility>
#include <vector>

namespace nomad {

Array1dObjectRef selectEntities(
    VirtualMachine& machine,
    const generated::game::game_SelectPredicate& predicate,
    const std::span<const EntityObjectRef> candidates
) {
    const auto& closure = predicate.getClosure();
    if (closure == nullptr || closure->isEmpty()) {
        machine.fault("Selection predicate is unbound");
    }

    std::vector<EntityObject*> matches;
    for (const auto& candidate : candidates) {
        const generated::game::game_Entity entity(machine, candidate.get());
        if (predicate.invoke(machine, entity)) {
            matches.push_back(candidate.get());
        }
    }

    if (!std::in_range<NomadInteger>(matches.size())) {
        machine.fault("Selection result exceeds the maximum array size");
    }

    const auto& elementType = generated::game::game_Entity::bind(*machine.getRuntime()).getType();
    auto result = Array1dObjectRef::adopt(new Array1dObject(
        &elementType,
        static_cast<NomadInteger>(matches.size())
    ));
    for (auto index = NomadIndex{0}; index < matches.size(); ++index) {
        RuntimeValue value;
        value.setObjectValue(matches[index]);
        result->setValue(static_cast<NomadInteger>(index), value);
    }

    return result;
}

} // namespace nomad
