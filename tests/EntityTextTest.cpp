// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <TestDirectory.hpp>
#include <TestGameEntity.hpp>
#include <TestSystemFunctions.hpp>
#include <TestGameGeometry.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/game/Alignment.hpp>
#include <nomad/game/Canvas.hpp>
#include <nomad/game/Entity.hpp>
#include <nomad/game/EntityObject.hpp>
#include <nomad/game/Game.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/geometry/RectangleF.hpp>

#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/Font.hpp>
#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Reference.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/ProjectSession.hpp>
#include <nomad/system/SystemFunctions.hpp>

#include <SDL3/SDL.h>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

using namespace nomad;
using namespace nomad::test;

namespace {

struct PixelBounds {
    int left;
    int top;
    int right = -1;
    int bottom = -1;
};

PixelBounds readTextBounds(Canvas* canvas) {
    const auto surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>(
        SDL_RenderReadPixels(canvas->getSdlRenderer(), nullptr), SDL_DestroySurface);
    BOOST_REQUIRE_MESSAGE(surface, SDL_GetError());
    auto bounds = PixelBounds{surface->w, surface->h};
    for (auto y = 0; y < surface->h; ++y) {
        for (auto x = 0; x < surface->w; ++x) {
            Uint8 red, green, blue, alpha;
            if (!SDL_ReadSurfacePixel(surface.get(), x, y, &red, &green, &blue, &alpha)) {
                BOOST_FAIL(SDL_GetError());
            }
            if (red != 0 || green != 0 || blue != 0) {
                bounds.left = std::min(bounds.left, x);
                bounds.top = std::min(bounds.top, y);
                bounds.right = std::max(bounds.right, x);
                bounds.bottom = std::max(bounds.bottom, y);
            }
        }
    }
    BOOST_REQUIRE_MESSAGE(bounds.right >= 0, "Text must produce visible pixels");
    return bounds;
}

} // namespace

BOOST_AUTO_TEST_SUITE(entity_text)

BOOST_AUTO_TEST_CASE(entity_keeps_font_alive_until_cleared)
{
    TestDirectory directory("nomad_font_reference_lifetime");
    std::filesystem::copy_file(NOMAD_TEST_FONT_FILE, directory.getPath() / "font.ttf");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileSystemFunctions(runtime);
    VirtualMachine machine(&runtime);
    auto game = Game::createHeadless(&runtime, options);
    game->setVirtualMachine(machine);
    auto* fonts = game->getResources()->getFonts();
    compileGameGeometry(*game->getRuntime());
    compileGameEntity(runtime);
    game->getRuntime()->initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0, 0, 1);
    const auto liveObjects = Runtime::getObjectCount();
    auto* font = fonts->registerFont("font.ttf", 13.0f);
    BOOST_REQUIRE(font != nullptr);
    entity.setFont(font);
    BOOST_TEST(font->getReferenceCount() == 2U);
    releaseRef(font);
    BOOST_TEST(entity.getFont() == font);
    BOOST_TEST(font->getReferenceCount() == 1U);
    bindGameEntityMembers(runtime);
    {
        generated::game::Entity handle(machine, entity.getEntityObject());
        const generated::game::Font reference(machine, font);
        handle.setTextFont(machine, reference);
        const auto readback = handle.getTextFont(machine);
        BOOST_TEST(readback.getObject() == font);
    }

    BOOST_TEST(font->getReferenceCount() == 1U);
    entity.setFont(font);
    BOOST_TEST(font->getReferenceCount() == 1U);
    entity.setFont(nullptr);
    BOOST_TEST(Runtime::getObjectCount() == liveObjects);
}

BOOST_AUTO_TEST_CASE(font_reference_can_be_released_after_manager_shutdown)
{
    TestDirectory directory("nomad_font_manager_shutdown");
    std::filesystem::copy_file(NOMAD_TEST_FONT_FILE, directory.getPath() / "font.ttf");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& hub = generated::game::GameHubInstance<Game>::registerInstance(runtime, [&] {
        return Game::createHeadless(&runtime, options);
    });
    auto* game = &hub.getNative();
    BOOST_TEST(runtime.getTypeByName("Font") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("game.loadFont") == nullptr);
    const auto hubId = runtime.getHubId("game");
    BOOST_TEST(&hub == runtime.getHub(hubId));
    auto recreated = false;
    BOOST_TEST(&generated::game::GameHubInstance<Game>::registerInstance(runtime, [&] {
        recreated = true;

        return std::unique_ptr<Game>{};
    }) == &hub);
    BOOST_TEST(!recreated);
    auto compiler = runtime.createCompiler();
    configureSystemCompiler(*compiler);
    compiler->registerPhaseHook([game](CompilerContext* context, const CompilationPhase phase) {
        if (phase == CompilationPhase::Parse && !context->hasError()) {
            generated::game::bindAudioMembers<AudioObject>(*context->getRuntime());
            generated::game::bindImageMembers<Texture>(*context->getRuntime());
            game->registerFontFunctions();
        }
    });
    auto sources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    std::erase_if(sources.sources, [](const auto& source) {
        return source.scriptName != "$game.audio" && source.scriptName != "$game.body" &&
            source.scriptName != "$game.color" && source.scriptName != "$game.entity" &&
            source.scriptName != "$game.selectPredicate" &&
            source.scriptName != "$game.point" && source.scriptName != "$game.pointF" &&
            source.scriptName != "$game.rectangle" && source.scriptName != "$game.rectangleF" &&
            source.scriptName != "$game.font" &&
            source.scriptName != "$game.game" && source.scriptName != "$game.image" &&
            source.scriptName != "$game.scene" &&
            source.scriptName != "$game.entityCallback";
    });
    sources.sources.push_back({"fontReference", {"font-reference.nomad",
        "fun loadFontReference\nreturn game.loadFont \"font.ttf\" 13\nend\n"
    }});
    const auto compilation = compileSources(sources, *compiler);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    BOOST_TEST(runtime.getHub(hubId) == &hub);
    const auto* type = runtime.getTypeByName("Font")->asClassType();
    BOOST_REQUIRE(dynamic_cast<const FontType*>(type) != nullptr);
    BOOST_TEST(type->getConstructors().empty());
    BOOST_TEST(type->getMethods().empty());
    BOOST_TEST(type->getProperties().empty());
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    const Interpreter interpreter(machine);
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("loadFontReference"), {});
    auto* font = dynamic_cast<FontObject*>(value.getValue().getObjectValue());
    BOOST_REQUIRE(font != nullptr);
    const generated::game::Font retained(machine, font);
    BOOST_TEST(retained.toValue(machine).getValue().getObjectValue() == font);
    hub.shutdown();
    BOOST_CHECK_NO_THROW(hub.shutdown());
    BOOST_TEST(font->getTtfFont() == nullptr);
    BOOST_TEST(font->getName() == "font.ttf");
    BOOST_TEST(font->getPointSize() == 13.0f);
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.runFunction(runtime.getScriptFunctionId("loadFontReference"), {}),
        NomadException,
        [](const auto& error) {
            return NomadString(error.what()).find("has no active native implementation") != NomadString::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(all_alignments_place_text_on_expected_sides_with_single_offsets)
{
    TestDirectory directory("nomad_entity_text_alignment");
    std::filesystem::copy_file(NOMAD_TEST_FONT_FILE, directory.getPath() / "font.ttf");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileSystemFunctions(runtime);
    VirtualMachine machine(&runtime);
    auto game = Game::createHeadless(&runtime, options);
    game->setVirtualMachine(machine);
    auto* canvas = game->getCanvas();
    auto* font = game->getResources()->getFonts()->registerFont("font.ttf", 13.0f);
    const auto fontReference = FontObjectRef::adopt(font);
    const auto white = Color{255, 255, 255, 255};
    const auto black = Color{0, 0, 0, 255};
    const auto texture = font->generateTexture(canvas, "Anchor", white, HorizontalAlignment::Left, 0, 0, 1.0f);
    const auto width = static_cast<Coord>(texture->getWidth());
    const auto height = static_cast<Coord>(texture->getHeight());
    canvas->clear(black);
    canvas->renderTexture(texture.get(), {0, 0, width, height}, {0, 0, width, height});
    const auto reference = readTextBounds(canvas);

    compileGameGeometry(*game->getRuntime());
    compileGameEntity(runtime);
    game->getRuntime()->initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(
        scene,
        game->getEntityVariables(),
        1,
        200.0f,
        150.0f,
        1
    );
    entity.setFont(font);
    entity.setTextColor(white);
    entity.setText("Anchor");
    const auto horizontal = std::array{
        HorizontalAlignment::Left, HorizontalAlignment::Middle, HorizontalAlignment::Right};
    const auto vertical = std::array{
        VerticalAlignment::Top, VerticalAlignment::Center, VerticalAlignment::Bottom};
    const auto alignments = std::array{
        Alignment::TopLeft, Alignment::TopMiddle, Alignment::TopRight,
        Alignment::CenterLeft, Alignment::CenterMiddle, Alignment::CenterRight,
        Alignment::BottomLeft, Alignment::BottomMiddle, Alignment::BottomRight};

    for (auto row = 0U; row < vertical.size(); ++row) {
        for (auto column = 0U; column < horizontal.size(); ++column) {
            const auto alignment = alignments[row * horizontal.size() + column];
            BOOST_TEST(static_cast<int>(getAlignment(horizontal[column], vertical[row])) ==
                static_cast<int>(alignment));
            BOOST_TEST(static_cast<int>(getHorizontalAlignment(alignment)) ==
                static_cast<int>(horizontal[column]));
            BOOST_TEST(static_cast<int>(getVerticalAlignment(alignment)) ==
                static_cast<int>(vertical[row]));
            entity.setTextAlignment(alignment);
            for (const auto offset : std::array{PointF{0, 0}, PointF{17, -9}}) {
                entity.setTextPosition(offset);
                canvas->clear(black);
                entity.render(canvas);
                const auto bounds = readTextBounds(canvas);
                const auto expectedX = static_cast<int>(std::round(
                    200 + offset.getX() - width * static_cast<Coord>(2 - column) / 2));
                const auto expectedY = static_cast<int>(std::round(
                    150 + offset.getY() - height * static_cast<Coord>(2 - row) / 2));
                BOOST_TEST(bounds.left == expectedX + reference.left);
                BOOST_TEST(bounds.top == expectedY + reference.top);
                BOOST_TEST(bounds.right == expectedX + reference.right);
                BOOST_TEST(bounds.bottom == expectedY + reference.bottom);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(text_texture_references_keep_metadata_but_not_game_resources_alive)
{
    TestDirectory directory("nomad_text_texture_manager_shutdown");
    std::filesystem::copy_file(NOMAD_TEST_FONT_FILE, directory.getPath() / "font.ttf");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto releases = 0;
    auto game = Game::createHeadless(&runtime, options);
    const auto font = FontObjectRef::adopt(
        game->getResources()->getFonts()->registerFont("font.ttf", 13.0f)
    );
    const auto color = Color{255, 255, 255, 255};
    auto text = font->generateTexture(
        game->getCanvas(), "Retained text", color, HorizontalAlignment::Left, 0, 0, 1.0f
    );
    auto empty = font->generateTexture(
        game->getCanvas(), "", color, HorizontalAlignment::Left, 0, 0, 1.0f
    );
    const auto width = text->getWidth();
    const auto height = text->getHeight();
    BOOST_TEST(width > 0);
    BOOST_TEST(height > 0);
    BOOST_TEST(text->getValid());
    BOOST_TEST(empty->getValid());
    for (const auto* texture : {text.get(), empty.get()}) {
        BOOST_REQUIRE(SDL_SetPointerPropertyWithCleanup(
            SDL_GetTextureProperties(texture->getSdlTexture()),
            "nomad.test.texture.release",
            &releases,
            [](void*, void* value) { ++*static_cast<int*>(value); },
            nullptr
        ));
    }

    game.reset();
    BOOST_TEST(releases == 2);
    BOOST_TEST(!text->getValid());
    BOOST_TEST(!empty->getValid());
    BOOST_TEST(text->getName() == "Retained text");
    BOOST_TEST(text->getWidth() == width);
    BOOST_TEST(text->getHeight() == height);
    BOOST_TEST(empty->getWidth() == 1);
    BOOST_TEST(empty->getHeight() == 1);
    BOOST_CHECK_THROW((void)text->getSdlTexture(), ResourceException);
    BOOST_CHECK_THROW((void)text->lock(), ResourceException);
    BOOST_CHECK_THROW(text->unlock(), ResourceException);
    BOOST_CHECK_THROW(text->setPixel(0, 0, color), ResourceException);
    text.reset();
    empty.reset();
    BOOST_TEST(releases == 2);
}

BOOST_AUTO_TEST_CASE(fixed_width_text_applies_horizontal_alignment)
{
    TestDirectory directory("nomad_entity_text_horizontal_alignment");
    std::filesystem::copy_file(NOMAD_TEST_FONT_FILE, directory.getPath() / "font.ttf");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = Game::createHeadless(&runtime, options);
    auto* canvas = game->getCanvas();
    auto* font = game->getResources()->getFonts()->registerFont("font.ttf", 13.0f);
    const auto fontReference = FontObjectRef::adopt(font);
    const auto white = Color{255, 255, 255, 255};
    const auto black = Color{0, 0, 0, 255};
    constexpr NomadInteger textureWidth = 100;

    const auto referenceTexture = font->generateTexture(
        canvas, "Aligned", white, HorizontalAlignment::Left, 0, 0, 1.0f
    );
    const auto referenceWidth = static_cast<Coord>(referenceTexture->getWidth());
    const auto referenceHeight = static_cast<Coord>(referenceTexture->getHeight());
    canvas->clear(black);
    canvas->renderTexture(
        referenceTexture.get(),
        {0, 0, referenceWidth, referenceHeight},
        {0, 0, referenceWidth, referenceHeight}
    );
    const auto reference = readTextBounds(canvas);

    const auto alignments = std::array{
        HorizontalAlignment::Left,
        HorizontalAlignment::Middle,
        HorizontalAlignment::Right
    };

    for (auto index = 0U; index < alignments.size(); ++index) {
        const auto texture = font->generateTexture(
            canvas, "Aligned", white, alignments[index], textureWidth, 0, 1.0f
        );
        const auto textureHeight = static_cast<Coord>(texture->getHeight());
        canvas->clear(black);
        canvas->renderTexture(
            texture.get(),
            {0, 0, textureWidth, textureHeight},
            {0, 0, textureWidth, textureHeight}
        );
        const auto bounds = readTextBounds(canvas);
        const auto expectedX = static_cast<int>(
            (textureWidth - static_cast<NomadInteger>(referenceWidth)) * index / 2
        );
        BOOST_TEST(bounds.left == expectedX + reference.left);
        BOOST_TEST(bounds.right == expectedX + reference.right);
    }
}

BOOST_AUTO_TEST_CASE(changing_alignment_refreshes_fixed_width_text_layout)
{
    TestDirectory directory("nomad_entity_text_alignment_changes");
    std::filesystem::copy_file(NOMAD_TEST_FONT_FILE, directory.getPath() / "font.ttf");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileSystemFunctions(runtime);
    VirtualMachine machine(&runtime);
    auto game = Game::createHeadless(&runtime, options);
    game->setVirtualMachine(machine);
    auto* canvas = game->getCanvas();
    auto* font = game->getResources()->getFonts()->registerFont("font.ttf", 13.0f);
    const auto fontReference = FontObjectRef::adopt(font);
    const auto white = Color{255, 255, 255, 255};
    const auto black = Color{0, 0, 0, 255};
    constexpr NomadInteger textureWidth = 100;

    compileGameGeometry(*game->getRuntime());
    compileGameEntity(runtime);
    game->getRuntime()->initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(
        scene,
        game->getEntityVariables(),
        1,
        200.0f,
        150.0f,
        1
    );
    entity.setFont(font);
    entity.setTextColor(white);
    entity.setText("Aligned");
    entity.setTextLineSpacing(1.0f);
    entity.setTextWidth(textureWidth);
    entity.setTextPosition(17, -9);

    const auto alignments = std::array{
        Alignment::TopLeft, Alignment::CenterMiddle, Alignment::BottomRight,
        Alignment::TopLeft};
    const auto horizontalOffsets = std::array<NomadInteger, 4>{
        textureWidth, textureWidth / 2, 0, textureWidth};

    for (auto index = 0U; index < alignments.size(); ++index) {
        const auto alignment = alignments[index];
        const auto texture = font->generateTexture(
            canvas, "Aligned", white, getHorizontalAlignment(alignment), textureWidth, 0, 1.0f
        );
        const auto height = static_cast<Coord>(texture->getHeight());
        canvas->clear(black);
        canvas->renderTexture(texture.get(), {0, 0, textureWidth, height}, {0, 0, textureWidth, height});
        const auto reference = readTextBounds(canvas);

        entity.setTextAlignment(alignment);
        canvas->clear(black);
        entity.render(canvas);
        const auto bounds = readTextBounds(canvas);
        const auto expectedX = 217 - horizontalOffsets[index];
        const auto expectedY = static_cast<int>(std::round(
            141 - (index == 0 || index == 3 ? height : index == 1 ? height / 2 : 0)));
        BOOST_TEST(bounds.left == expectedX + reference.left);
        BOOST_TEST(bounds.top == expectedY + reference.top);
        BOOST_TEST(bounds.right == expectedX + reference.right);
        BOOST_TEST(bounds.bottom == expectedY + reference.bottom);
    }
}

BOOST_AUTO_TEST_SUITE_END()
