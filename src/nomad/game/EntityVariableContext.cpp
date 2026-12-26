// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/EntityVariableContext.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/Game.hpp>

namespace nomad {
ThisEntityVariableContext::ThisEntityVariableContext(Game* game):
    m_game(game)
{
}

NomadIndex ThisEntityVariableContext::getVariableCount() const {
    return m_thisEntityVariableMap.getVariableCount();
}

VariableId ThisEntityVariableContext::getFirstVariableId() const {
    if (m_thisEntityVariableMap.getVariableCount() > 0) {
        return VariableId{0};
    }

    return VariableId::INVALID;
}

VariableId ThisEntityVariableContext::getNextVariableId(const VariableId variableId) const {
    if (variableId.id + 1 < static_cast<NomadId>(getVariableCount())) {
        return VariableId{variableId.id + 1};
    }

    return VariableId::INVALID;
}

VariableId ThisEntityVariableContext::registerVariable(const NomadString &name, const Type *type) {
    if (!name.starts_with(THIS_ENTITY_VARIABLE_PREFIX)) {
        log::error("Unexpected variable name '" + name + "'");

        return VariableId::INVALID;
    }

    return m_thisEntityVariableMap.registerVariable(name, type);
}

const NomadString & ThisEntityVariableContext::getVariableName(const VariableId variableId) const {
    return m_thisEntityVariableMap.getVariableName(variableId);
}

VariableId ThisEntityVariableContext::getVariableId(const NomadString &name) const {
    if (name.starts_with(THIS_ENTITY_VARIABLE_PREFIX)) {
        return m_thisEntityVariableMap.getVariableId(name);
    } else {
        log::error("Unexpected variable name '" + name + "'");
        return VariableId::INVALID;
    }
}

void ThisEntityVariableContext::setVariableType(VariableId variableId, const Type *type) {
    m_thisEntityVariableMap.setVariableType(variableId, type);
}

const Type* ThisEntityVariableContext::getVariableType(const VariableId variableId) const {
    return m_thisEntityVariableMap.getVariableType(variableId);
}

void ThisEntityVariableContext::setValue(const VariableId variableId, const RuntimeValue& value) {
    const auto entity = m_game->getCurrentContext()->getThisEntity();

    if (entity) {
        entity->setVariableValue(variableId, value);
    } else {
        log::error("EntityVariableContext::set_value: No entity in current context");
    }
}

void ThisEntityVariableContext::getValue(const VariableId variableId, RuntimeValue& value) {
    const auto entity = m_game->getCurrentContext()->getThisEntity();

    if (entity) {
        entity->getVariableValue(variableId, value);
    } else {
       log::error("EntityVariableContext::set_value: No entity in current context");
    }
}

bool ThisEntityVariableContext::isWritten(const VariableId variableId) const {
    return m_thisEntityVariableMap.isWritten(variableId);
}

void ThisEntityVariableContext::setWritten(const VariableId variableId, const bool written) {
    m_thisEntityVariableMap.setWritten(variableId, written);
}

bool ThisEntityVariableContext::isRead(const VariableId variableId) const {
    return m_thisEntityVariableMap.isRead(variableId);
}

void ThisEntityVariableContext::setRead(const VariableId variableId, const bool read) {
    m_thisEntityVariableMap.setRead(variableId, read);
}

Game * ThisEntityVariableContext::getGame() const {
    return m_game;
}

const VariableMap* ThisEntityVariableContext::getThisVariableMap() const {
    return &m_thisEntityVariableMap;
}

} // nomad
