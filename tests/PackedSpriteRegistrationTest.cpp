// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Sprite.hpp>
#include <nomad/game/resource/SpritePacker.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/script/Runtime.hpp>

#include <TestDirectory.hpp>

#include <boost/test/unit_test.hpp>

#include <SDL3/SDL.h>

#include <vector>

using namespace nomad;
using namespace nomad::test;

namespace {

PackedSpritePage makePage(const NomadInteger width, const NomadInteger height) {
    SdlSurfacePtr surface(SDL_CreateSurface(
        static_cast<int>(width),
        static_cast<int>(height),
        SDL_PIXELFORMAT_RGBA32
    ));

    if (!surface) {
        throw std::runtime_error(SDL_GetError());
    }

    return {width, height, std::move(surface)};
}

std::unique_ptr<Game> createTestGame(Runtime& runtime, const TestDirectory& directory) {
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    return Game::createHeadless(&runtime, std::move(options));
}

} // namespace

BOOST_AUTO_TEST_SUITE(packed_sprite_registration)

BOOST_AUTO_TEST_CASE(owns_generated_textures_and_registers_page_qualified_sprites)
{
    TestDirectory directory("nomad_packed_sprite_registration");
    Runtime runtime;
    auto game = createTestGame(runtime, directory);
    std::vector<PackedSpriteGroup> groups;
    PackedSpriteGroup group;
    group.name = "sprites.player";
    group.pages.push_back(makePage(8, 4));
    group.pages.push_back(makePage(3, 6));
    group.sprites.push_back({
        "sprites.player.idle",
        0,
        Rectangle(1, 1, 6, 4),
        Rectangle(2, 0, 3, 3)
    });
    group.sprites.push_back({
        "sprites.player.walk",
        1,
        Rectangle(0, 0, 3, 6),
        Rectangle(0, 0, 3, 6)
    });
    groups.push_back(std::move(group));

    game->getResources()->registerPackedSprites(groups);
    groups.clear();

    const auto* firstTexture = game->getResources()->getTextures()->getTextureByName("sprites.player#0");
    const auto* secondTexture = game->getResources()->getTextures()->getTextureByName("sprites.player#1");
    const auto* idle = game->getResources()->getSprites()->getSpriteByName("sprites.player.idle");
    const auto* walk = game->getResources()->getSprites()->getSpriteByName("sprites.player.walk");
    BOOST_REQUIRE(firstTexture != nullptr);
    BOOST_REQUIRE(secondTexture != nullptr);
    BOOST_REQUIRE(idle != nullptr);
    BOOST_REQUIRE(walk != nullptr);
    BOOST_TEST(firstTexture->getWidth() == 8);
    BOOST_TEST(firstTexture->getHeight() == 4);
    BOOST_TEST(secondTexture->getWidth() == 3);
    BOOST_TEST(secondTexture->getHeight() == 6);
    BOOST_TEST(idle->getTexture() == firstTexture);
    BOOST_TEST(walk->getTexture() == secondTexture);
}

BOOST_AUTO_TEST_CASE(rejects_a_batch_collision_without_partial_registration)
{
    TestDirectory directory("nomad_packed_sprite_registration_collision");
    Runtime runtime;
    auto game = createTestGame(runtime, directory);
    PackedSpriteGroup existing;
    existing.name = "sprites.player";
    existing.pages.push_back(makePage(2, 2));
    existing.sprites.push_back({
        "sprites.player.idle",
        0,
        Rectangle(0, 0, 2, 2),
        Rectangle(0, 0, 2, 2)
    });
    std::vector<PackedSpriteGroup> existingGroups;
    existingGroups.push_back(std::move(existing));
    game->getResources()->registerPackedSprites(existingGroups);

    PackedSpriteGroup unique;
    unique.name = "sprites.ui";
    unique.pages.push_back(makePage(1, 1));
    unique.sprites.push_back({
        "sprites.ui.cursor",
        0,
        Rectangle(0, 0, 1, 1),
        Rectangle(0, 0, 1, 1)
    });
    PackedSpriteGroup collision;
    collision.name = "sprites.other";
    collision.pages.push_back(makePage(1, 1));
    collision.sprites.push_back({
        "Sprites.Player.Idle",
        0,
        Rectangle(0, 0, 1, 1),
        Rectangle(0, 0, 1, 1)
    });

    std::vector<PackedSpriteGroup> collidingGroups;
    collidingGroups.push_back(std::move(unique));
    collidingGroups.push_back(std::move(collision));
    BOOST_CHECK_THROW(game->getResources()->registerPackedSprites(collidingGroups), ResourceException);
    BOOST_TEST(game->getResources()->getTextures()->getTextureByName("sprites.ui#0") == nullptr);
    BOOST_TEST(game->getResources()->getSprites()->getSpriteByName("sprites.ui.cursor") == nullptr);
    BOOST_REQUIRE(game->getResources()->getSprites()->getSpriteByName("sprites.player.idle") != nullptr);
}

BOOST_AUTO_TEST_CASE(retained_catalog_texture_is_invalidated_before_its_last_reference_is_released)
{
    TestDirectory directory("nomad_packed_texture_reference");
    Runtime runtime;
    auto releases = 0;
    auto game = createTestGame(runtime, directory);
    auto* textures = game->getResources()->getTextures();
    auto retained = textures->createTexture("sprites.retained#0", 8, 4);
    textures->reserveAdditionalTextures(1);
    textures->commitPreparedTextures(std::vector<TextureRef>{retained});
    const auto spriteId = game->getResources()->getSprites()->registerSprite(
        "sprites.retained.idle",
        retained.get(),
        Rectangle{0, 0, 2, 2},
        Rectangle{0, 0, 2, 2}
    );
    BOOST_REQUIRE(spriteId != NOMAD_INVALID_ID);
    const auto* sprite = game->getResources()->getSprites()->getSpriteByName("sprites.retained.idle");
    BOOST_REQUIRE(sprite != nullptr);
    BOOST_TEST(sprite->getTexture() == retained.get());
    BOOST_TEST(textures->getTextureByName("sprites.retained#0") == retained.get());
    auto alias = retained;
    BOOST_REQUIRE(SDL_SetPointerPropertyWithCleanup(
        SDL_GetTextureProperties(retained->getSdlTexture()),
        "nomad.test.texture.release",
        &releases,
        [](void*, void* value) { ++*static_cast<int*>(value); },
        nullptr
    ));
    BOOST_TEST(retained->getValid());
    BOOST_TEST(retained->getReferenceCount() == 3U);
    game.reset();
    BOOST_TEST(releases == 1);
    BOOST_TEST(!retained->getValid());
    BOOST_TEST(!alias->getValid());
    BOOST_TEST(retained->getReferenceCount() == 2U);
    BOOST_TEST(retained->getName() == "sprites.retained#0");
    BOOST_TEST(retained->getWidth() == 8);
    BOOST_TEST(retained->getHeight() == 4);
    BOOST_CHECK_THROW((void)retained->getSdlTexture(), ResourceException);
    alias.reset();
    retained.reset();
    BOOST_TEST(releases == 1);
}

BOOST_AUTO_TEST_CASE(transient_texture_references_release_early_and_failed_creation_does_not_register)
{
    TestDirectory directory("nomad_transient_texture_reference");
    Runtime runtime;
    auto releases = 0;
    auto game = createTestGame(runtime, directory);
    auto* textures = game->getResources()->getTextures();
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto index = 0; index < 8; ++index) {
        auto texture = textures->createTexture("temporary", 3, 5);
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore + 1);
        BOOST_REQUIRE(SDL_SetPointerPropertyWithCleanup(
            SDL_GetTextureProperties(texture->getSdlTexture()),
            "nomad.test.texture.release",
            &releases,
            [](void*, void* value) { ++*static_cast<int*>(value); },
            nullptr
        ));
        auto alias = texture;
        texture.reset();
        BOOST_TEST(alias->getValid());
        BOOST_TEST(releases == index);
        alias.reset();
        BOOST_TEST(releases == index + 1);
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }

    BOOST_CHECK_THROW(
        (void)textures->registerTexture("missing.png"),
        ResourceException
    );
    BOOST_CHECK_THROW(
        (void)TextureRef::adopt(new Texture("invalid", *game, SdlTexturePtr{})),
        ResourceException
    );
    {
        auto page = makePage(2, 2);
        const auto renderer = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>(
            SDL_CreateSoftwareRenderer(page.surface.get()),
            SDL_DestroyRenderer
        );
        BOOST_REQUIRE(renderer != nullptr);
        auto texture = SdlTexturePtr(SDL_CreateTexture(
            renderer.get(), SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_STATIC, 2, 2
        ));
        BOOST_REQUIRE(texture != nullptr);
        BOOST_REQUIRE(SDL_SetPointerPropertyWithCleanup(
            SDL_GetTextureProperties(texture.get()),
            "nomad.test.texture.release",
            &releases,
            [](void*, void* value) { ++*static_cast<int*>(value); },
            nullptr
        ));
        BOOST_CHECK_EXCEPTION(
            (void)TextureRef::adopt(new Texture("wrong-owner", *game, std::move(texture))),
            ResourceException,
            [](const ResourceException& error) {
                return NomadStringView(error.what()).find("another renderer") != NomadStringView::npos;
            }
        );
    }

    BOOST_TEST(textures->getTextureCount() == 0U);
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    BOOST_TEST(releases == 9);
    game.reset();
    BOOST_TEST(releases == 9);
}

BOOST_AUTO_TEST_CASE(rejects_invalid_metadata_without_registering_textures)
{
    TestDirectory directory("nomad_packed_sprite_registration_invalid");
    Runtime runtime;
    auto game = createTestGame(runtime, directory);
    PackedSpriteGroup group;
    group.name = "sprites.player";
    group.pages.push_back(makePage(2, 2));
    group.sprites.push_back({
        "sprites.player.invalid",
        1,
        Rectangle(0, 0, 2, 2),
        Rectangle(0, 0, 2, 2)
    });

    std::vector<PackedSpriteGroup> groups;
    groups.push_back(std::move(group));
    BOOST_CHECK_THROW(game->getResources()->registerPackedSprites(groups), ResourceException);
    BOOST_TEST(game->getResources()->getTextures()->getTextureByName("sprites.player#0") == nullptr);
    BOOST_TEST(game->getResources()->getSprites()->getSpriteByName("sprites.player.invalid") == nullptr);
}

BOOST_AUTO_TEST_CASE(rejects_frames_outside_the_page)
{
    TestDirectory directory("nomad_packed_sprite_registration_frame");
    Runtime runtime;
    auto game = createTestGame(runtime, directory);
    PackedSpriteGroup group;
    group.name = "sprites.player";
    group.pages.push_back(makePage(2, 2));
    group.sprites.push_back({
        "sprites.player.invalid",
        0,
        Rectangle(0, 0, 3, 2),
        Rectangle(1, 0, 2, 2)
    });

    std::vector<PackedSpriteGroup> groups;
    groups.push_back(std::move(group));
    BOOST_CHECK_THROW(game->getResources()->registerPackedSprites(groups), ResourceException);
    BOOST_TEST(game->getResources()->getTextures()->getTextureByName("sprites.player#0") == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()
