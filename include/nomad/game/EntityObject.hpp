// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

namespace nomad {

class Entity;
class ScriptObject;

using ScriptObjectRef = Reference<ScriptObject>;

class EntityObject final : public NomadObject {
public:
    explicit EntityObject(
        Entity& entity,
        NomadId id,
        NomadFloat x,
        NomadFloat y
    );
    EntityObject(const EntityObject&) = delete;
    EntityObject& operator=(const EntityObject&) = delete;
    ~EntityObject() override;

    [[nodiscard]] Entity& getEntity() const;
    [[nodiscard]] ScriptObject* asScriptObject() noexcept override;
    [[nodiscard]] const ScriptObject* asScriptObject() const noexcept override;
    void detachEntity() noexcept;

private:
    Entity* m_entity;
    ScriptObjectRef m_storage;
};

using EntityObjectRef = Reference<EntityObject>;

} // namespace nomad
