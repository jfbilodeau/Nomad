// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/EntityObject.hpp>

#include <nomad/generated/game/Bindings.hpp>

namespace nomad {

namespace {

Entity& getEntity(const NomadObject& object) {
    const auto* reference = dynamic_cast<const EntityObject*>(&object);
    if (reference == nullptr) {
        throw NomadException("Entity geometry requires a scene-created entity reference");
    }

    return reference->getEntity();
}

} // namespace

void Game::bindEntityProperties() {
    using Bindings = generated::game::game_EntityForeignBindings;
    Bindings::bindGetHeight<NomadObject>(*m_runtime, [](const NomadObject& object) {
        return getEntity(object).getHeight();
    });
    Bindings::bindSetHeight<NomadObject>(*m_runtime, [](NomadObject& object, const NomadFloat value) {
        getEntity(object).setHeight(value);
    });
    Bindings::bindGetWidth<NomadObject>(*m_runtime, [](const NomadObject& object) {
        return getEntity(object).getWidth();
    });
    Bindings::bindSetWidth<NomadObject>(*m_runtime, [](NomadObject& object, const NomadFloat value) {
        getEntity(object).setWidth(value);
    });
    Bindings::bindGetX<NomadObject>(*m_runtime, [](const NomadObject& object) {
        return getEntity(object).getX();
    });
    Bindings::bindSetX<NomadObject>(*m_runtime, [](NomadObject& object, const NomadFloat value) {
        getEntity(object).setX(value);
    });
    Bindings::bindGetY<NomadObject>(*m_runtime, [](const NomadObject& object) {
        return getEntity(object).getY();
    });
    Bindings::bindSetY<NomadObject>(*m_runtime, [](NomadObject& object, const NomadFloat value) {
        getEntity(object).setY(value);
    });
}

} // namespace nomad
