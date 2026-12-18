// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/game/resource/Resource.hpp>
#include <nomad/game/resource/TextureType.hpp>

#include <nomad/game/Color.hpp>

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

#include <memory>
#include <vector>

// Static forward declaration
struct SDL_Texture;

namespace nomad {

// Nomad forward declaration
class Game;
class ResourceManager;
class TextureManager;
class VirtualMachine;

struct SdlTextureDeleter {
    void operator()(SDL_Texture* texture) const noexcept;
};

using SdlTexturePtr = std::unique_ptr<SDL_Texture, SdlTextureDeleter>;

///////////////////////////////////////////////////////////////////////////////
// Texture
///////////////////////////////////////////////////////////////////////////////
class Texture : public Resource, public NomadObject {
public:
    using TypeDescriptor = TextureType;
    using Resource::getName;

    Texture(const NomadString& name, const NomadString& fileName, Game& game);
    Texture(
        const NomadString& name,
        Game& game,
        NomadInteger width,
        NomadInteger height
    );
    Texture(const NomadString& name, Game& game, SdlTexturePtr texture);
    Texture(const Texture& other) = delete;
    ~Texture() override;

    [[nodiscard]] NomadInteger getWidth() const;
    [[nodiscard]] NomadInteger getHeight() const;
    [[nodiscard]] bool getValid() const noexcept;
    [[nodiscard]] NomadString getName(VirtualMachine& machine) const;
    [[nodiscard]] NomadInteger getWidth(VirtualMachine& machine) const;
    [[nodiscard]] NomadInteger getHeight(VirtualMachine& machine) const;
    [[nodiscard]] NomadBoolean getValid(VirtualMachine& machine) const;

    // Lock the texture to access its pixels
    [[nodiscard]] NomadBoolean lock();
    void unlock();

    // Get the texture pixels
    void setPixel(NomadInteger x, NomadInteger y, Color color) const;

    [[nodiscard]] SDL_Texture* getSdlTexture() const;

private:
    friend class TextureManager;

    void detachManager() noexcept;
    void initTextureSize();

    TextureManager* m_manager = nullptr;
    SdlTexturePtr m_texture;
    NomadBoolean m_locked = false;
    void* m_pixels = nullptr;
    int m_pitch = 0;
    const SDL_PixelFormatDetails* m_pixelFormat = nullptr;
    NomadInteger m_width = 0;
    NomadInteger m_height = 0;
};

using TextureRef = Reference<Texture>;

///////////////////////////////////////////////////////////////////////////////
// TextureManager
///////////////////////////////////////////////////////////////////////////////
class TextureManager {
public:
    explicit TextureManager(ResourceManager* resources);
    TextureManager(const TextureManager&) = delete;
    TextureManager& operator=(const TextureManager&) = delete;
    TextureManager(TextureManager&&) = delete;
    TextureManager& operator=(TextureManager&&) = delete;
    ~TextureManager();

    [[nodiscard]] TextureRef registerTexture(const NomadString& textureName);
    [[nodiscard]] const Texture* getTexture(NomadId textureId) const;
    [[nodiscard]] const Texture* getTextureByName(const NomadString& textureName) const;
    [[nodiscard]] NomadIndex getTextureCount() const;
    [[nodiscard]] TextureRef createTexture(
        const NomadString& name,
        NomadInteger width,
        NomadInteger height
    ) const;
    void reserveAdditionalTextures(NomadIndex additionalCount);
    void commitPreparedTextures(std::vector<TextureRef> textures) noexcept;

private:
    friend class Texture;

    void registerLiveTexture(Texture* texture);
    void unregisterLiveTexture(Texture* texture) noexcept;

    ResourceManager* m_resources;
    std::vector<TextureRef> m_textures;
    // Non-owning instances include both catalog and transient text textures.
    std::vector<Texture*> m_liveTextures;
};

} // nomad
