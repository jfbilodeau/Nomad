// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/resource/Texture.hpp>

#include <nomad/game/Canvas.hpp>
#include <nomad/game/Game.hpp>

#include <nomad/game/resource/ResourceManager.hpp>

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cassert>
#include <utility>

namespace nomad {

namespace {

SdlTexturePtr loadImageTexture(const NomadString& fileName, Game& game) {
    const auto surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>(
        IMG_Load(fileName.c_str()),
        SDL_DestroySurface
    );
    if (surface == nullptr) {
        throw ResourceException("Failed to load image: " + fileName + "\n" + SDL_GetError());
    }

    return SdlTexturePtr(SDL_CreateTextureFromSurface(game.getCanvas()->getSdlRenderer(), surface.get()));
}

} // namespace

void SdlTextureDeleter::operator()(SDL_Texture* texture) const noexcept {
    SDL_DestroyTexture(texture);
}

Texture::Texture(const NomadString& name, const NomadString& fileName, Game& game):
    Texture(name, game, loadImageTexture(fileName, game))
{}

Texture::Texture(
    const NomadString& name,
    Game& game,
    const NomadInteger width,
    const NomadInteger height
):
    Texture(
        name,
        game,
        SdlTexturePtr(SDL_CreateTexture(
            game.getCanvas()->getSdlRenderer(),
            SDL_PIXELFORMAT_RGBA8888,
            SDL_TEXTUREACCESS_TARGET,
            static_cast<int>(width),
            static_cast<int>(height)
        ))
    )
{
    m_width = width;
    m_height = height;
}

Texture::Texture(const NomadString& name, Game& game, SdlTexturePtr texture):
    Resource(name),
    m_texture(std::move(texture))
{
    if (m_texture == nullptr) {
        throw ResourceException("Failed to create texture '" + name + "': " + SDL_GetError());
    }

    if (SDL_GetRendererFromTexture(m_texture.get()) != game.getCanvas()->getSdlRenderer()) {
        throw ResourceException("Cannot adopt texture '" + name + "' from another renderer");
    }

    initTextureSize();
    auto* manager = game.getResources()->getTextures();
    manager->registerLiveTexture(this);
    m_manager = manager;
}

Texture::~Texture() {
    if (m_manager != nullptr) {
        m_manager->unregisterLiveTexture(this);
    }

    detachManager();
}

void Texture::detachManager() noexcept {
    m_manager = nullptr;
    m_texture.reset();
    m_locked = false;
    m_pixels = nullptr;
    m_pitch = 0;
    m_pixelFormat = nullptr;
}

NomadInteger Texture::getWidth() const {
    return m_width;
}

NomadInteger Texture::getHeight() const {
    return m_height;
}

bool Texture::getValid() const noexcept {
    return m_texture != nullptr;
}

NomadString Texture::getName(VirtualMachine&) const {
    return Resource::getName();
}

NomadInteger Texture::getWidth(VirtualMachine&) const {
    return getWidth();
}

NomadInteger Texture::getHeight(VirtualMachine&) const {
    return getHeight();
}

NomadBoolean Texture::getValid(VirtualMachine&) const {
    return getValid();
}

NomadBoolean Texture::lock() {
    auto* texture = getSdlTexture();
    if (m_locked) {
        return false;
    }

    auto result = SDL_LockTexture(texture, nullptr, &m_pixels, &m_pitch);

    if (result != 0) {
        log::error("Failed to lock texture. Reason: " + NomadString(SDL_GetError()));
        return false;
    }

    m_locked = true;

    m_pixelFormat = SDL_GetPixelFormatDetails(SDL_PIXELFORMAT_RGBA8888);

    return true;
}

void Texture::unlock() {
    auto* texture = getSdlTexture();
    if (!m_locked) {
        log::warning("Calling 'unlock' on an unlocked texture");
    }

    SDL_UnlockTexture(texture);

    m_locked = false;
    m_pixels = nullptr;
    m_pitch = 0;
}

void Texture::setPixel(
    const NomadInteger x,
    const NomadInteger y,
    const Color color
) const {
    (void)getSdlTexture();
    if (!m_locked) {
        log::warning("Attempting to set pixel on an unlocked texture");
        return;
    }

    // We assume the format is SDL_PIXELFORMAT_RGBA8888
    auto pixels = static_cast<Uint32*>(m_pixels);

    Uint32 pixelColor = SDL_MapRGBA(
        m_pixelFormat,
        NULL,
        color.getRed(),
        color.getGreen(),
        color.getBlue(),
        color.getAlpha()
    );

    if (x >= 0 && x < m_width && y >= 0 && y < m_height) {
        pixels[y * (m_pitch / 4) + x] = pixelColor;
    }
}

SDL_Texture* Texture::getSdlTexture() const {
    if (!getValid()) {
        throw ResourceException("Texture '" + getName() + "' is no longer available");
    }

    return m_texture.get();
}

void Texture::initTextureSize() {
    float width = 0.0f;
    float height = 0.0f;
    if (!SDL_GetTextureSize(getSdlTexture(), &width, &height)) {
        throw ResourceException("Failed to read texture size: " + NomadString(SDL_GetError()));
    }

    m_width = static_cast<NomadInteger>(width);
    m_height = static_cast<NomadInteger>(height);
}

///////////////////////////////////////////////////////////////////////////////
// TextureManager
TextureManager::TextureManager(ResourceManager* resources):
    m_resources(resources)
{
}

TextureManager::~TextureManager() {
    for (auto* texture : m_liveTextures) {
        texture->detachManager();
    }
}

void TextureManager::registerLiveTexture(Texture* texture) {
    m_liveTextures.push_back(texture);
}

void TextureManager::unregisterLiveTexture(Texture* texture) noexcept {
    std::erase(m_liveTextures, texture);
}

NomadId TextureManager::registerTexture(const NomadString& textureName) {
    log::debug("Loading texture: " + textureName);

    const NomadString file_name = m_resources->makeResourcePath(textureName);

    auto texture_id = toNomadId(m_textures.size());

    m_textures.emplace_back(
        TextureRef::adopt(new Texture(
            textureName,
            file_name,
            *m_resources->getGame()
        ))
    );

    return texture_id;
}

const Texture* TextureManager::getTexture(NomadId textureId) const {
    const auto textureIndex = toNomadIndex(textureId);

    if (textureIndex >= m_textures.size()) {
        return nullptr;
    }

    return m_textures[textureIndex].get();
}

const Texture* TextureManager::getTextureByName(const NomadString& textureName) const {
    for (const auto& texture : m_textures) {
        if (texture->getName() == textureName) {
            return texture.get();
        }
    }

    return nullptr;
}

NomadIndex TextureManager::getTextureCount() const {
    return m_textures.size();
}

TextureRef TextureManager::createTexture(
    const NomadString& name,
    const NomadInteger width,
    const NomadInteger height
) const {
    return TextureRef::adopt(new Texture(name, *m_resources->getGame(), width, height));
}

void TextureManager::reserveAdditionalTextures(const NomadIndex additionalCount) {
    if (additionalCount > m_textures.max_size() - m_textures.size()) {
        throw ResourceException("Texture capacity exceeds the manager limit");
    }

    m_textures.reserve(m_textures.size() + additionalCount);
}

void TextureManager::commitPreparedTextures(std::vector<TextureRef> textures) noexcept {
    assert(m_textures.capacity() - m_textures.size() >= textures.size());

    for (auto& texture : textures) {
        m_textures.push_back(std::move(texture));
    }
}
} // nomad
