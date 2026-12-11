// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/resource/Sprite.hpp>

#include <nomad/game/Game.hpp>

#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <cassert>
#include <utility>

namespace nomad {

namespace {

generated::game::Sprite createSpriteDescriptor(
    Game& game,
    const NomadString& name,
    const TextureRef& texture,
    const Rectangle& source,
    const Rectangle& frame
) {
    auto& machine = game.getVirtualMachine();
    const generated::game::Texture textureValue(machine, texture.get());
    const auto sourceValue = generated::game::Rectangle::create(
        machine,
        source.getLeft(),
        source.getTop(),
        source.getWidth(),
        source.getHeight()
    );
    const auto frameValue = generated::game::Rectangle::create(
        machine,
        frame.getLeft(),
        frame.getTop(),
        frame.getWidth(),
        frame.getHeight()
    );

    return generated::game::Sprite::create(machine, name, textureValue, sourceValue, frameValue);
}

} // namespace

Sprite::Sprite(
    Game& game,
    const NomadString& spriteName,
    const TextureRef& texture,
    const Rectangle& source,
    const Rectangle& frame
):
    m_game(game),
    m_descriptor(createSpriteDescriptor(game, spriteName, texture, source, frame))
{}

Sprite::Sprite(Game& game, const generated::game::Sprite& descriptor):
    m_game(game),
    m_descriptor(game.getVirtualMachine(), descriptor.getObject())
{}

NomadString Sprite::getName() const {
    return m_descriptor.getName(m_game.getVirtualMachine());
}

Rectangle Sprite::getSource() const {
    const auto source = m_descriptor.getSource(m_game.getVirtualMachine());

    return {source.getX(), source.getY(), source.getWidth(), source.getHeight()};
}

Rectangle Sprite::getFrame() const {
    const auto frame = m_descriptor.getFrame(m_game.getVirtualMachine());

    return {frame.getX(), frame.getY(), frame.getWidth(), frame.getHeight()};
}

const Texture* Sprite::getTexture() const {
    const auto value = m_descriptor.getTexture(m_game.getVirtualMachine());
    const auto* texture = dynamic_cast<const Texture*>(value.getObject());
    if (texture == nullptr) {
        throw ResourceException("Sprite requires a native Texture resource");
    }

    return texture;
}

const generated::game::Sprite& Sprite::getDescriptor() const {
    return m_descriptor;
}

NomadInteger Sprite::getWidth() const {
    return m_descriptor.getWidth(m_game.getVirtualMachine());
}

NomadInteger Sprite::getHeight() const {
    return m_descriptor.getHeight(m_game.getVirtualMachine());
}

///////////////////////////////////////////////////////////////////////////////
// SpriteManager
SpriteManager::SpriteManager(ResourceManager* resources):
    m_resources(resources)
{}


NomadId SpriteManager::registerSprite(
    const NomadString& spriteName,
    const TextureRef& texture,
    const Rectangle& source,
    const Rectangle& frame
) {
    auto id = toNomadId(m_sprites.size());

    m_sprites.emplace_back(
        std::make_unique<Sprite>(
            *m_resources->getGame(),
            spriteName,
            texture,
            source,
            frame
        )
    );

    return id;
}

const Sprite* SpriteManager::getSprite(const NomadId sprite_id) const {
    if (sprite_id >= static_cast<NomadId>(m_sprites.size())) {
        return nullptr;
    }

    return m_sprites[sprite_id].get();
}

const Sprite* SpriteManager::getSpriteByName(const NomadString& name) const {
    for (const auto& sprite : m_sprites) {
        if (sprite->getName() == name) {
            return sprite.get();
        }
    }

    return nullptr;
}

NomadIndex SpriteManager::getSpriteCount() const {
    return m_sprites.size();
}

void SpriteManager::getSpritesByPrefix(const NomadString& prefix, std::vector<Sprite*>& sprites) const {
    for (const auto& sprite : m_sprites) {
        if (sprite->getName().compare(0, prefix.size(), prefix) == 0) {
            sprites.push_back(sprite.get());
        }
    }
}

void SpriteManager::reserveAdditionalSprites(const NomadIndex additionalCount) {
    if (additionalCount > m_sprites.max_size() - m_sprites.size()) {
        throw ResourceException("Sprite capacity exceeds the manager limit");
    }

    m_sprites.reserve(m_sprites.size() + additionalCount);
}

void SpriteManager::commitPreparedSprites(std::vector<std::unique_ptr<Sprite>> sprites) noexcept {
    assert(m_sprites.capacity() - m_sprites.size() >= sprites.size());

    for (auto& sprite : sprites) {
        m_sprites.push_back(std::move(sprite));
    }
}

void SpriteManager::clearSprites() noexcept {
    m_sprites.clear();
}

} // nomad
