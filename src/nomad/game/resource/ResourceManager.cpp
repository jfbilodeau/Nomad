// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/resource/ResourceManager.hpp>

#include <nomad/game/resource/Animation.hpp>
#include <nomad/game/resource/Audio.hpp>
#include <nomad/game/resource/Font.hpp>
#include <nomad/game/resource/Sprite.hpp>
#include <nomad/game/resource/SpriteCatalog.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/game/Canvas.hpp>
#include <nomad/game/Game.hpp>

#include <nomad/system/Path.hpp>
#include <nomad/system/String.hpp>

#include <filesystem>
#include <iterator>
#include <set>

namespace nomad {

namespace {

void validateFrame(
    const PackedSpriteDefinition& sprite,
    const PackedSpritePage& page
) {
    if (
        sprite.source.getLeft() < 0 ||
        sprite.source.getTop() < 0 ||
        sprite.source.getWidth() <= 0 ||
        sprite.source.getHeight() <= 0 ||
        sprite.frame.getLeft() < 0 ||
        sprite.frame.getTop() < 0 ||
        sprite.frame.getWidth() <= 0 ||
        sprite.frame.getHeight() <= 0 ||
        sprite.source.getLeft() + sprite.frame.getWidth() > sprite.source.getWidth() ||
        sprite.source.getTop() + sprite.frame.getHeight() > sprite.source.getHeight() ||
        sprite.frame.getRight() > page.width ||
        sprite.frame.getBottom() > page.height
    ) {
        throw ResourceException("Packed sprite has invalid rectangles: '" + sprite.name + "'");
    }
}

} // namespace

ResourceManager::ResourceManager(Game* game, const NomadString& basePath) :
    m_game(game),
    m_animations(this),
    m_fonts(this),
    m_sprites(this),
    m_textures(this)
{
    if (basePath.empty() == false) {
        // Make sure base_path does not end with a path separator.
        if (basePath.back() == '\\' || basePath.back() == '/') {
            m_basePath = basePath.substr(0, basePath.size() - 1);
        } else {
            m_basePath = basePath;
        }
    }
}

ResourceManager::~ResourceManager() {
}

Game* ResourceManager::getGame() const {
    return m_game;
}

const NomadString& ResourceManager::getBasePath() const {
    return m_basePath;
}

NomadString ResourceManager::makeResourcePath(const NomadString& resourceName) const {
    auto file_name = m_basePath + "/" + resourceName;

    // Adjust path for Windows.
    if constexpr (std::filesystem::path::preferred_separator == '\\') {
        std::replace(file_name.begin(), file_name.end(), '/', '\\');
    }

    return file_name;
}

AnimationManager* ResourceManager::getAnimations() {
    return &m_animations;
}

AudioManager* ResourceManager::getAudio() {
    return &m_audio;
}

FontManager* ResourceManager::getFonts() {
    return &m_fonts;
}

SpriteManager* ResourceManager::getSprites() {
    return &m_sprites;
}

TextManager* ResourceManager::getText() {
    return &m_text;
}

TextureManager* ResourceManager::getTextures() {
    return &m_textures;
}

PreparedSpriteBatch ResourceManager::prepareSpriteRoots(
    const std::vector<NomadPath>& directories,
    const bool directoriesExplicitlyConfigured,
    const NomadInteger maxTextureSize,
    const NomadInteger padding,
    const bool missingDirectoriesAllowed
) {
    std::vector<PackedSpriteGroup> groups;
    std::set<NomadString> groupNames;
    std::set<NomadString> spriteNames;
    const auto resourcePath = pathFromUtf8(m_basePath);
    const auto directoryRequired =
        directoriesExplicitlyConfigured && !missingDirectoriesAllowed;

    for (const auto& directory : directories) {
        auto rootGroups = loadSpriteRoot(
            resourcePath,
            directory,
            directoryRequired,
            maxTextureSize,
            padding
        );

        for (const auto& group : rootGroups) {
            if (!groupNames.insert(stringToLowerAscii(group.name)).second) {
                throw SpriteCatalogException(
                    "Sprite group name collision across configured roots: '" + group.name + "'"
                );
            }

            for (const auto& sprite : group.sprites) {
                if (!spriteNames.insert(stringToLowerAscii(sprite.name)).second) {
                    throw SpriteCatalogException(
                        "Sprite resource name collision across configured roots: '" +
                        sprite.name + "'"
                    );
                }
            }
        }

        groups.insert(
            groups.end(),
            std::make_move_iterator(rootGroups.begin()),
            std::make_move_iterator(rootGroups.end())
        );
    }

    return preparePackedSprites(groups);
}

PreparedSpriteBatch ResourceManager::preparePackedSprites(const std::vector<PackedSpriteGroup>& groups) {
    std::set<NomadString> textureNames;
    std::set<NomadString> spriteNames;
    NomadIndex textureCount = 0;
    NomadIndex spriteCount = 0;

    for (const auto& group : groups) {
        if (group.name.empty()) {
            throw ResourceException("Packed sprite group name must not be empty");
        }

        textureCount += group.pages.size();
        spriteCount += group.sprites.size();

        for (NomadIndex pageIndex = 0; pageIndex < group.pages.size(); ++pageIndex) {
            const auto& page = group.pages[pageIndex];
            const auto textureName = makePackedSpritePageName(group.name, pageIndex);

            if (!textureNames.insert(stringToLowerAscii(textureName)).second) {
                throw ResourceException("Packed texture name is already registered: '" + textureName + "'");
            }
            if (
                !page.surface ||
                page.width <= 0 ||
                page.height <= 0 ||
                page.surface->w != page.width ||
                page.surface->h != page.height
            ) {
                throw ResourceException("Packed texture page is invalid: '" + textureName + "'");
            }
        }

        for (const auto& sprite : group.sprites) {
            if (sprite.name.empty()) {
                throw ResourceException("Packed sprite name must not be empty");
            }
            if (!spriteNames.insert(stringToLowerAscii(sprite.name)).second) {
                throw ResourceException("Packed sprite name is already registered: '" + sprite.name + "'");
            }
            if (sprite.page >= group.pages.size()) {
                throw ResourceException("Packed sprite references an invalid texture page: '" + sprite.name + "'");
            }

            validateFrame(sprite, group.pages[sprite.page]);
        }
    }

    PreparedSpriteBatch batch;
    batch.textures.reserve(textureCount);
    batch.sprites.reserve(spriteCount);
    auto* renderer = m_game->getCanvas()->getSdlRenderer();

    for (const auto& group : groups) {
        const auto textureOffset = batch.textures.size();

        for (NomadIndex pageIndex = 0; pageIndex < group.pages.size(); ++pageIndex) {
            const auto& page = group.pages[pageIndex];
            const auto textureName = makePackedSpritePageName(group.name, pageIndex);
            auto sdlTexture = SdlTexturePtr(SDL_CreateTextureFromSurface(renderer, page.surface.get()));

            if (sdlTexture == nullptr) {
                throw ResourceException(
                    "Failed to create packed texture '" + textureName + "': " + SDL_GetError()
                );
            }

            auto texture = TextureRef::adopt(new Texture(textureName, *m_game, std::move(sdlTexture)));
            batch.textures.push_back(std::move(texture));
        }

        for (const auto& sprite : group.sprites) {
            batch.sprites.push_back({
                sprite.name,
                batch.textures[textureOffset + sprite.page],
                sprite.source,
                sprite.frame
            });
        }
    }

    return batch;
}

void ResourceManager::publishPreparedSprites(PreparedSpriteBatch batch) {
    std::set<NomadString> textureNames;
    std::set<NomadString> spriteNames;
    for (auto index = NomadIndex{0}; index < m_textures.getTextureCount(); ++index) {
        textureNames.insert(stringToLowerAscii(m_textures.getTexture(toNomadId(index))->getName()));
    }

    for (auto index = NomadIndex{0}; index < m_sprites.getSpriteCount(); ++index) {
        spriteNames.insert(stringToLowerAscii(m_sprites.getSprite(toNomadId(index))->getName()));
    }

    for (const auto& texture : batch.textures) {
        if (!textureNames.insert(stringToLowerAscii(texture->getName())).second) {
            throw ResourceException("Packed texture name is already registered: '" + texture->getName() + "'");
        }
    }

    for (const auto& sprite : batch.sprites) {
        if (!spriteNames.insert(stringToLowerAscii(sprite.name)).second) {
            throw ResourceException("Packed sprite name is already registered: '" + sprite.name + "'");
        }
    }

    std::vector<std::unique_ptr<Sprite>> sprites;
    sprites.reserve(batch.sprites.size());
    for (const auto& sprite : batch.sprites) {
        sprites.push_back(std::make_unique<Sprite>(
            *m_game,
            sprite.name,
            sprite.texture,
            sprite.source,
            sprite.frame
        ));
    }

    m_textures.reserveAdditionalTextures(batch.textures.size());
    m_sprites.reserveAdditionalSprites(sprites.size());
    m_textures.commitPreparedTextures(std::move(batch.textures));
    m_sprites.commitPreparedSprites(std::move(sprites));
}

void ResourceManager::registerPackedSprites(const std::vector<PackedSpriteGroup>& groups) {
    publishPreparedSprites(preparePackedSprites(groups));
}

void ResourceManager::releaseScriptState() noexcept {
    m_animations.clearAnimations();
    m_sprites.clearSprites();
}

NomadString ResourceManager::makeResourceName(const NomadString& basePath, const NomadString& fileName) {
    return basePath + "/" + fileName;
}

} // nomad
