// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/game/resource/Sprite.hpp>

#include <memory>
#include <optional>
#include <vector>

namespace nomad {

class Game;
class ResourceManager;

///////////////////////////////////////////////////////////////////////////////
// Animation
///////////////////////////////////////////////////////////////////////////////
class Animation final {
public:
    Animation(
        Game& game,
        const NomadString& name,
        const NomadString& variant,
        const NomadString& direction,
        const std::vector<Sprite*>& frames
    );
    Animation(const Animation& other) = delete;

    [[nodiscard]] bool nameIs(const NomadString& name, const NomadString& variant, const NomadString& direction) const;
    [[nodiscard]] NomadString getName() const;
    [[nodiscard]] NomadString getVariant() const;
    [[nodiscard]] NomadString getDirection() const;
    [[nodiscard]] NomadIndex getFrameCount() const;
    [[nodiscard]] std::optional<Sprite> getFrame(NomadIndex index) const;
    [[nodiscard]] std::optional<Sprite> getLastFrame() const;
    [[nodiscard]] const generated::game::Animation& getDescriptor() const;

private:
    Game& m_game;
    generated::game::Animation m_descriptor;
};

///////////////////////////////////////////////////////////////////////////////
// AnimationManager
///////////////////////////////////////////////////////////////////////////////
class AnimationManager {
public:
    explicit AnimationManager(ResourceManager* resources);
    AnimationManager(const AnimationManager& other) = delete;
    AnimationManager(AnimationManager&& other) noexcept = delete;
    AnimationManager& operator=(const AnimationManager& other) = delete;

    NomadId registerAnimation(
        const NomadString& name,
        const NomadString& variant,
        const NomadString& direction,
        const std::vector<Sprite*>& frames
    );
    [[nodiscard]] const Animation* getAnimation(const NomadString& name, const NomadString& variant, const NomadString& direction);
    void clearAnimations() noexcept;

private:
    ResourceManager* m_resources;
    std::vector<std::unique_ptr<Animation>> m_animations;
};

} // nomad
