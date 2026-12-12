// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/game/resource/Resource.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/geometry/Rectangle.hpp>

namespace nomad {

class Game;

///////////////////////////////////////////////////////////////////////////////
// Sprite
///////////////////////////////////////////////////////////////////////////////
class Sprite {
public:
    Sprite(
        Game& game,
        const NomadString& spriteName,
        const TextureRef& texture,
        const Rectangle& source,
        const Rectangle& frame
    );
    Sprite(Game& game, const generated::game::Sprite& descriptor);

    [[nodiscard]] NomadString getName() const;
    [[nodiscard]] Rectangle getSource() const;
    [[nodiscard]] Rectangle getFrame() const;
    [[nodiscard]] const Texture* getTexture() const;
    [[nodiscard]] const generated::game::Sprite& getDescriptor() const;

    [[nodiscard]] NomadInteger getWidth() const;
    [[nodiscard]] NomadInteger getHeight() const;

private:
    Game& m_game;
    generated::game::Sprite m_descriptor;
};

///////////////////////////////////////////////////////////////////////////////
// SpriteManager
///////////////////////////////////////////////////////////////////////////////
class SpriteManager {
public:
    explicit SpriteManager(ResourceManager* resources);

    [[nodiscard]] NomadId registerSprite(
        const NomadString& spriteName,
        const TextureRef& texture,
        const Rectangle& source,
        const Rectangle& frame
    );
    [[nodiscard]] const Sprite* getSprite(NomadId sprite_id) const;
    [[nodiscard]] const Sprite* getSpriteByName(const NomadString& name) const;
    [[nodiscard]] NomadIndex getSpriteCount() const;
    void getSpritesByPrefix(const NomadString& prefix, std::vector<Sprite*>& sprites) const;
    void reserveAdditionalSprites(NomadIndex additionalCount);
    void commitPreparedSprites(std::vector<std::unique_ptr<Sprite>> sprites) noexcept;
    void clearSprites() noexcept;

private:
    ResourceManager* m_resources;
    std::vector<std::unique_ptr<Sprite>> m_sprites;
};

} // namespace nomad
