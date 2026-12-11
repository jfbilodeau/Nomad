// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/GameBindings.hpp>

#include <nomad/game/resource/Animation.hpp>
#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Sprite.hpp>
#include <nomad/game/resource/SpritePacker.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/ProjectSession.hpp>

#include <TestDirectory.hpp>
#include <TestSystemFunctions.hpp>

#include <boost/test/unit_test.hpp>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <memory>
#include <span>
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

std::unique_ptr<Game> createTestGame(
    VirtualMachine& machine,
    const TestDirectory& directory,
    const std::span<const ScriptSource> overrides = {}
) {
    auto& runtime = *machine.getRuntime();
    compileSystemFunctions(runtime);
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    auto game = Game::createHeadless(&runtime, std::move(options));
    game->setVirtualMachine(machine);
    auto compiler = runtime.createCompiler();
    const auto sources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    }, overrides);
    const auto result = compileSources(sources, *compiler);
    BOOST_REQUIRE_MESSAGE(
        result.succeeded(),
        (result.diagnostics.empty() ? "" : formatDiagnostic(result.diagnostics.front()))
    );
    bindGameTypes(runtime);
    runtime.initializeScripts();

    return game;
}

} // namespace

BOOST_AUTO_TEST_SUITE(packed_sprite_registration)

BOOST_AUTO_TEST_CASE(owns_generated_textures_and_registers_page_qualified_sprites)
{
    TestDirectory directory("nomad_packed_sprite_registration");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createTestGame(machine, directory);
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
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createTestGame(machine, directory);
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
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto releases = 0;
    auto game = createTestGame(machine, directory);
    auto* textures = game->getResources()->getTextures();
    auto retained = textures->createTexture("sprites.retained#0", 8, 4);
    textures->reserveAdditionalTextures(1);
    textures->commitPreparedTextures(std::vector<TextureRef>{retained});
    const auto spriteId = game->getResources()->getSprites()->registerSprite(
        "sprites.retained.idle",
        retained,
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
    BOOST_TEST(retained->getReferenceCount() == 4U);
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
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto releases = 0;
    auto game = createTestGame(machine, directory);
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
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createTestGame(machine, directory);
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

BOOST_AUTO_TEST_CASE(source_sprite_metadata_is_shared_precise_and_retained_without_a_game)
{
    TestDirectory directory("nomad_source_sprite_metadata");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createTestGame(machine, directory);
    auto compiler = runtime.createCompiler();
    const SourceBatch sources{{{"spriteMetadata", {"sprite-metadata.nomad", R"nomad(
fun editSprite value:Sprite replacement:Texture
    value.name = "edited"
    value.source.width = 16777219
    value.frame.x = 2
    value.texture = replacement
end

fun checkRetainedSprite value:Sprite
    assert value.name == "edited"
    assert value.width == 16777219
    assert value.height == 5
    assert value.source.x == 16777217
    assert value.frame.x == 2
    assert !value.texture.valid
    assert value.texture.name == "replacement"
end
)nomad"}}}, {}};
    const auto compilation = compileSources(sources, *compiler);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    auto original = game->getResources()->getTextures()->createTexture("original", 8, 8);
    auto replacement = game->getResources()->getTextures()->createTexture("replacement", 8, 8);
    const auto id = game->getResources()->getSprites()->registerSprite(
        "original",
        original,
        Rectangle{16777217, -7, 5, 5},
        Rectangle{1, 2, 3, 4}
    );
    const auto* sprite = game->getResources()->getSprites()->getSprite(id);
    BOOST_REQUIRE(sprite != nullptr);
    const auto& savedName = sprite->getName();
    const auto& savedSource = sprite->getSource();
    const auto& savedFrame = sprite->getFrame();
    auto descriptor = sprite->getDescriptor();
    auto sourceCopy = descriptor.getSource(machine);
    sourceCopy.setWidth(9);
    BOOST_TEST(sprite->getSource().getWidth() == 5);
    VirtualMachine caller(&runtime);
    const generated::game::Texture replacementValue(caller, replacement.get());
    const std::array arguments{descriptor.toValue(caller), replacementValue.toValue(caller)};
    const Interpreter interpreter(caller);
    BOOST_CHECK_NO_THROW((void)interpreter.runFunction(
        runtime.getScriptFunctionId("editSprite"),
        arguments
    ));
    BOOST_TEST(descriptor.getObject() == sprite->getDescriptor().getObject());
    BOOST_TEST(sprite->getName() == "edited");
    BOOST_TEST(sprite->getWidth() == 16777219);
    BOOST_TEST(sprite->getHeight() == 5);
    BOOST_TEST(sprite->getSource().getLeft() == 16777217);
    BOOST_TEST(sprite->getFrame().getLeft() == 2);
    BOOST_TEST(sprite->getTexture() == replacement.get());
    BOOST_TEST(game->getResources()->getSprites()->getSpriteByName("original") == nullptr);
    BOOST_TEST(game->getResources()->getSprites()->getSpriteByName("edited") == sprite);
    BOOST_TEST(savedName == "original");
    BOOST_TEST(savedSource.getWidth() == 5);
    BOOST_TEST(savedFrame.getLeft() == 1);
    original.reset();
    replacement.reset();
    game.reset();
    BOOST_TEST(savedName == "original");
    BOOST_TEST(savedSource.getLeft() == 16777217);
    BOOST_TEST(descriptor.getSource(caller).getWidth() == 16777219);
    const auto retained = descriptor.toValue(caller);
    BOOST_CHECK_NO_THROW((void)interpreter.runFunction(
        runtime.getScriptFunctionId("checkRetainedSprite"),
        {&retained, 1}
    ));
}

BOOST_AUTO_TEST_CASE(source_animation_metadata_shares_frames_and_retains_uncatalogued_descriptors) {
    const auto objectsBefore = Runtime::getObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    {
        TestDirectory directory("nomad_source_animation_metadata");
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        VirtualMachine machine(&runtime);
        auto game = createTestGame(machine, directory);
        auto compiler = runtime.createCompiler();
        const auto compilation = compileSources({{{"animationMetadata", {"animation-metadata.nomad", R"nomad(
fun editAnimation value:Animation
    assert value.name == "original"
    assert value.variant == "idle"
    assert value.direction == "south"
    assert value.frameCount == 2
    assert value.nameIs "original" "idle" "south"
    frames = value.frames
    value.name = "edited"
    value.variant = "run"
    value.direction = "north"
    value.frames = new Sprite[1]
    value.frames[0] = frames[1]
    frames[1].name = "edited-frame"
    assert value.frames[0].name == "edited-frame"
    assert value.frameCount == 1
    return frames
end

fun checkRetainedAnimation value:Animation
    assert value.name == "edited"
    assert value.nameIs "edited" "run" "north"
    assert value.frameCount == 1
    assert value.frames[0].name == "edited-frame"
    assert value.frames[0].width == 2
    assert value.frames[0].texture.name == "animation-texture"
    assert !value.frames[0].texture.valid
end
)nomad"}}}, {}}, *compiler);
        BOOST_REQUIRE_MESSAGE(
            compilation.succeeded(),
            (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
        );
        auto texture = game->getResources()->getTextures()->createTexture("animation-texture", 4, 4);
        auto releases = 0;
        BOOST_REQUIRE(SDL_SetPointerPropertyWithCleanup(
            SDL_GetTextureProperties(texture->getSdlTexture()),
            "nomad.test.animation.texture.release",
            &releases,
            [](void*, void* value) { ++*static_cast<int*>(value); },
            nullptr
        ));
        std::unique_ptr<Animation> animation;
        {
            Sprite first(*game, "first", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
            Sprite second(*game, "second", texture, Rectangle{0, 0, 2, 2}, Rectangle{2, 0, 2, 2});
            animation = std::make_unique<Animation>(
                *game,
                "original",
                "idle",
                "south",
                std::vector<Sprite*>{&first, &second}
            );
        }

        BOOST_TEST(game->getResources()->getSprites()->getSpriteCount() == 0U);
        auto firstView = animation->getFrame(0);
        BOOST_REQUIRE(firstView.has_value());
        BOOST_TEST(firstView->getName() == "first");
        BOOST_TEST(!animation->getFrame(2).has_value());
        const auto& savedName = animation->getName();
        const auto& savedVariant = animation->getVariant();
        const auto& savedDirection = animation->getDirection();
        auto descriptor = animation->getDescriptor();
        VirtualMachine caller(&runtime);
        const Interpreter interpreter(caller);
        const auto value = descriptor.toValue(caller);
        const auto originals = getBindingArrayValue(interpreter.runFunction(
            runtime.getScriptFunctionId("editAnimation"),
            {&value, 1}
        ));
        BOOST_TEST(animation->getName() == "edited");
        BOOST_TEST(animation->getVariant() == "run");
        BOOST_TEST(animation->getDirection() == "north");
        BOOST_TEST(animation->nameIs("edited", "run", "north"));
        BOOST_TEST(!animation->nameIs("original", "idle", "south"));
        BOOST_TEST(animation->getFrameCount() == 1U);
        BOOST_TEST(originals->getCount() == 2U);
        BOOST_TEST(descriptor.getFrames(caller).get() != originals.get());
        {
            const auto frame = animation->getLastFrame();
            BOOST_REQUIRE(frame.has_value());
            BOOST_TEST(frame->getName() == "edited-frame");
            RuntimeValue original;
            const RuntimeValueGuard guard(*originals->getElementType(), &original);
            originals->getValue(1, original);
            BOOST_TEST(frame->getDescriptor().getObject() == original.getObjectValue());
        }

        const auto embedded = NomadString("changed\0tail", 12);
        descriptor.setName(caller, embedded);
        BOOST_TEST(animation->getName() == embedded);
        BOOST_TEST(animation->nameIs(embedded, "run", "north"));
        descriptor.setName(caller, "edited");
        BOOST_TEST(savedName == "original");
        BOOST_TEST(savedVariant == "idle");
        BOOST_TEST(savedDirection == "south");
        BOOST_TEST(firstView->getName() == "first");
        firstView.reset();
        texture.reset();
        animation.reset();
        BOOST_TEST(releases == 0);
        game.reset();
        BOOST_TEST(releases == 1);
        BOOST_CHECK_NO_THROW((void)interpreter.runFunction(
            runtime.getScriptFunctionId("checkRetainedAnimation"),
            {&value, 1}
        ));
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(source_animation_preserves_lazy_prefix_lookup_lexical_order_and_cache_identity) {
    TestDirectory directory("nomad_source_animation_lookup");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createTestGame(machine, directory);
    const auto texture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    auto* sprites = game->getResources()->getSprites();
    for (const auto* name : {
        "hero.idle.south.2",
        "hero.idle.south.10",
        "hero.idle.southwest.0",
        "hero.idle.south.1"
    }) {
        (void)sprites->registerSprite(name, texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    }

    auto* animations = game->getResources()->getAnimations();
    const auto* animation = animations->getAnimation("hero", "idle", "south");
    BOOST_REQUIRE(animation != nullptr);
    BOOST_TEST(animation->getFrameCount() == 3U);
    BOOST_TEST(animation->getFrame(0)->getName() == "hero.idle.south.1");
    BOOST_TEST(animation->getFrame(1)->getName() == "hero.idle.south.10");
    BOOST_TEST(animation->getFrame(2)->getName() == "hero.idle.south.2");
    (void)sprites->registerSprite(
        "hero.idle.south.0", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2}
    );
    BOOST_TEST(animations->getAnimation("hero", "idle", "south") == animation);
    BOOST_TEST(animation->getFrameCount() == 3U);
    BOOST_TEST(animations->getAnimation("hero", "missing", "south") == nullptr);
    (void)sprites->registerSprite(
        "hero.missing.south.0", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2}
    );
    const auto* recovered = animations->getAnimation("hero", "missing", "south");
    BOOST_REQUIRE(recovered != nullptr);
    BOOST_TEST(recovered->getFrameCount() == 1U);
    auto descriptor = animation->getDescriptor();
    descriptor.setName(machine, "renamed");
    descriptor.setVariant(machine, "walk");
    BOOST_TEST(animations->getAnimation("renamed", "walk", "south") == animation);
    const auto frames = descriptor.getFrames(machine);
    RuntimeValue empty;
    frames->setValue(0, empty);
    BOOST_TEST(!animation->getFrame(0).has_value());
    BOOST_TEST(animation->getFrameCount() == 3U);
}

BOOST_AUTO_TEST_CASE(prepared_sprite_batch_stays_unpublished_and_rolls_back_partial_descriptors)
{
    TestDirectory directory("nomad_prepared_sprite_batch");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto releases = 0;
    auto game = createTestGame(machine, directory);
    auto* resources = game->getResources();
    PackedSpriteGroup group;
    group.name = "sprites.staged";
    group.pages.push_back(makePage(8, 4));
    group.sprites.push_back({"sprites.staged.first", 0, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2}});
    group.sprites.push_back({"sprites.staged.second", 0, Rectangle{0, 0, 2, 2}, Rectangle{2, 0, 2, 2}});
    std::vector<PackedSpriteGroup> groups;
    groups.push_back(std::move(group));
    const auto objectsBefore = Runtime::getObjectCount();
    auto batch = resources->preparePackedSprites(groups);
    BOOST_TEST(resources->getTextures()->getTextureCount() == 0U);
    BOOST_TEST(resources->getSprites()->getSpriteCount() == 0U);
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore + 1);
    BOOST_REQUIRE(SDL_SetPointerPropertyWithCleanup(
        SDL_GetTextureProperties(batch.textures.front()->getSdlTexture()),
        "nomad.test.texture.release",
        &releases,
        [](void*, void* value) { ++*static_cast<int*>(value); },
        nullptr
    ));
    batch.sprites.back().texture.reset();
    BOOST_CHECK_THROW(resources->publishPreparedSprites(std::move(batch)), NomadException);
    BOOST_TEST(resources->getTextures()->getTextureCount() == 0U);
    BOOST_TEST(resources->getSprites()->getSpriteCount() == 0U);
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    BOOST_TEST(releases == 1);
    resources->registerPackedSprites(groups);
    BOOST_TEST(resources->getTextures()->getTextureCount() == 1U);
    BOOST_TEST(resources->getSprites()->getSpriteCount() == 2U);
}

BOOST_AUTO_TEST_CASE(source_constructor_failure_leaves_both_catalogs_unpublished)
{
    TestDirectory directory("nomad_source_sprite_constructor_failure");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    auto constructions = 0;
    auto releases = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "rejectSecondSprite",
        [&](VirtualMachine*) {
            ++constructions;
            if (constructions == 2) {
                throw NomadException("Expected source Sprite constructor failure");
            }
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    auto sources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    const auto source = std::ranges::find(sources.sources, "$game.sprite", &ScriptSource::scriptName);
    BOOST_REQUIRE(source != sources.sources.end());
    const auto body = source->source.text.find("        this.name = name");
    BOOST_REQUIRE(body != NomadString::npos);
    source->source.text.insert(body, "        rejectSecondSprite\n");
    const std::array overrides{*source};
    auto game = createTestGame(*machine, directory, overrides);
    auto* resources = game->getResources();
    PackedSpriteGroup group;
    group.name = "sprites.failed";
    group.pages.push_back(makePage(4, 2));
    group.sprites.push_back({"sprites.failed.first", 0, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2}});
    group.sprites.push_back({"sprites.failed.second", 0, Rectangle{0, 0, 2, 2}, Rectangle{2, 0, 2, 2}});
    std::vector<PackedSpriteGroup> groups;
    groups.push_back(std::move(group));
    auto batch = resources->preparePackedSprites(groups);
    const auto retained = batch.textures.front();
    BOOST_REQUIRE(SDL_SetPointerPropertyWithCleanup(
        SDL_GetTextureProperties(retained->getSdlTexture()),
        "nomad.test.texture.release",
        &releases,
        [](void*, void* value) { ++*static_cast<int*>(value); },
        nullptr
    ));
    BOOST_CHECK_EXCEPTION(
        resources->publishPreparedSprites(std::move(batch)),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("Expected source Sprite constructor failure") !=
                NomadStringView::npos;
        }
    );
    BOOST_TEST(constructions == 2);
    BOOST_TEST(resources->getSprites()->getSpriteCount() == 0U);
    BOOST_TEST(resources->getTextures()->getTextureCount() == 0U);
    game->releaseScriptState();
    machine.reset();
    game.reset();
    BOOST_TEST(!retained->getValid());
    BOOST_TEST(releases == 1);
}

BOOST_AUTO_TEST_CASE(rejects_frames_outside_the_page)
{
    TestDirectory directory("nomad_packed_sprite_registration_frame");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createTestGame(machine, directory);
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
