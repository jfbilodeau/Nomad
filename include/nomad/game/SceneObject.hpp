// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

namespace nomad {

class Scene;
class ScriptObject;

using ScriptObjectRef = Reference<ScriptObject>;

class SceneObject final : public NomadObject {
public:
    explicit SceneObject(Scene& scene, NomadId id);
    SceneObject(const SceneObject&) = delete;
    SceneObject& operator=(const SceneObject&) = delete;
    ~SceneObject() override;

    [[nodiscard]] Scene& getScene() const;
    [[nodiscard]] ScriptObject* asScriptObject() noexcept override;
    [[nodiscard]] const ScriptObject* asScriptObject() const noexcept override;
    void detachScene() noexcept;

private:
    Scene* m_scene;
    ScriptObjectRef m_storage;
};

using SceneObjectRef = Reference<SceneObject>;

} // namespace nomad
