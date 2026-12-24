// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/game/Canvas.hpp>
#include <nomad/game/Color.hpp>
#include <nomad/game/Entity.hpp>
#include <nomad/game/EntityObject.hpp>
#include <nomad/game/Game.hpp>
#include <nomad/game/GameBindings.hpp>
#include <nomad/game/Scene.hpp>
#include <nomad/game/SceneObject.hpp>
#include <nomad/game/VariablePersistence.hpp>
#include <nomad/game/WindowObject.hpp>

#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Sprite.hpp>
#include <nomad/game/resource/SpriteCatalog.hpp>
#include <nomad/game/resource/SpriteDiscovery.hpp>
#include <nomad/game/resource/SpritePacker.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/modules/TypeAdapter.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/NativeCallable.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/ModuleHost.hpp>
#include <nomad/system/Path.hpp>
#include <nomad/system/ProjectSession.hpp>
#include <nomad/system/SystemFunctions.hpp>

#include <TestDirectory.hpp>
#include <TestSystemFunctions.hpp>

#include <boost/json.hpp>
#include <boost/scope_exit.hpp>
#include <boost/test/unit_test.hpp>

#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

using namespace nomad;
using namespace nomad::test;

namespace {

void writePng(const TestDirectory& directory, const NomadPath& relativePath) {
    const auto path = directory.getPath() / relativePath;
    std::filesystem::create_directories(path.parent_path());
    SdlSurfacePtr surface(SDL_CreateSurface(2, 2, SDL_PIXELFORMAT_RGBA32));

    if (!surface) {
        throw std::runtime_error(SDL_GetError());
    }
    if (!SDL_FillSurfaceRect(surface.get(), nullptr, SDL_MapSurfaceRGBA(surface.get(), 255, 0, 0, 255))) {
        throw std::runtime_error(SDL_GetError());
    }
    if (!IMG_SavePNG(surface.get(), pathToUtf8(path).c_str())) {
        throw std::runtime_error(SDL_GetError());
    }
}

GameOptions makeOptions(const TestDirectory& directory) {
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    return options;
}

void writeTextCatalogue(const TestDirectory& directory) {
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    std::filesystem::create_directories(directory.getPath() / "mods");
}

void selectDummyDrivers() {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
}

std::unique_ptr<ModuleHost> createGameHost(
    const TestDirectory& directory,
    NomadConfiguration configuration = {}
) {
    configuration.setString("resources.directory", ".");
    return ModuleHost::create(
        std::move(configuration), directory.getPath(),
        resolveModules(getSdkDirectory() / "modules", {"game"}),
        {}, ModuleMode::Application
    );
}

Game* createPreparedGame(
    VirtualMachine& machine,
    const GameOptions& options
) {
    auto& runtime = *machine.getRuntime();
    compileSystemFunctions(runtime);
    auto& hub = generated::game::GameHubInstance<Game>::registerInstance(runtime, [&] {
        return Game::createForRuntime(&runtime, options, false);
    });
    auto* game = &hub.getNative();
    game->setVirtualMachine(machine);
    const std::vector<NomadPath> paths{pathFromUtf8(options.resourcePath) / "scripts"};
    auto compiler = runtime.createCompiler();
    compiler->registerSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    compiler->registerPhaseHook([game](CompilerContext* context, const CompilationPhase phase) {
        if (phase == CompilationPhase::Parse && !context->hasError()) {
            game->registerFontFunctions();
        }
    });
    const auto result = compileSources(loadSourcePaths(paths), *compiler);
    if (!result.succeeded()) {
        NomadString message = "Failed to compile functions";
        for (const auto& diagnostic : result.diagnostics) {
            message += "\n" + formatDiagnostic(diagnostic);
        }

        throw GameException(message);
    }

    bindGameTypes(runtime);
    game->loadSprites();

    return game;
}

} // namespace

BOOST_AUTO_TEST_SUITE(game_startup)

BOOST_AUTO_TEST_CASE(game_hub_owns_native_resources_until_runtime_teardown) {
    const TestDirectory directory("nomad_game_hub_teardown");
    const auto objectsBefore = Runtime::getObjectCount();
    auto runtime = Runtime::create();
    auto& hub = generated::game::GameHubInstance<Game>::registerInstance(*runtime, [&] {
        return Game::createHeadless(runtime.get(), makeOptions(directory));
    });
    auto texture = hub.getNative().getResources()->getTextures()->createTexture("owned-hub", 2, 3);
    BOOST_TEST(texture->getValid());
    runtime.reset();
    BOOST_TEST(!texture->getValid());
    BOOST_TEST(texture->getName() == "owned-hub");
    texture.reset();
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(source_game_image_loader_returns_native_images_and_recovers_after_failure) {
    const TestDirectory directory("nomad_source_game_image_loader");
    writeTextCatalogue(directory);
    writePng(directory, "images/icon.png");
    directory.write("scripts/main.nomad",
        "fun loadImageReference\n"
        "first = game.loadImage \"images/icon\"\n"
        "alias = first\n"
        "second = game.loadImage \"images/icon\"\n"
        "assert first.name == \"images/icon.png\"\n"
        "assert alias.width == 2\n"
        "assert alias.height == 2\n"
        "assert first.valid\n"
        "assert second.valid\n"
        "return alias\n"
        "end\n"
        "fun loadMissingImageReference\n"
        "return game.loadImage \"images/missing\"\n"
        "end\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto* runtime = host->getRuntime();
    BOOST_TEST(runtime->getNativeFunction("game.loadImage") == nullptr);
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    runtime->initializeScripts();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(*runtime);
    auto& game = hub.getNative();
    auto* textures = game.getResources()->getTextures();
    const auto texturesBefore = textures->getTextureCount();
    const Interpreter interpreter(*host->getVirtualMachine());
    const auto loadImage = runtime->getScriptFunctionId("loadImageReference");
    const auto image = interpreter.runFunction(loadImage, {});
    BOOST_TEST(image.getType() == runtime->getTypeByName("Image"));
    BOOST_TEST(textures->getTextureCount() == texturesBefore + 2);
    auto* texture = dynamic_cast<Texture*>(image.getValue().getObjectValue());
    BOOST_REQUIRE(texture != nullptr);
    BOOST_TEST(texture == textures->getTexture(toNomadId(texturesBefore)));
    BOOST_TEST(texture != textures->getTexture(toNomadId(texturesBefore + 1)));
    BOOST_TEST(texture->getName() == "images/icon.png");
    BOOST_TEST(texture->getWidth() == 2);
    BOOST_TEST(texture->getHeight() == 2);
    BOOST_TEST(texture->getValid());
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.runFunction(runtime->getScriptFunctionId("loadMissingImageReference"), {}),
        NomadException,
        [](const auto& error) {
            return NomadString(error.what()).find("Failed to load image:") != NomadString::npos &&
                NomadString(error.what()).find("missing.png") != NomadString::npos;
        }
    );
    BOOST_TEST(textures->getTextureCount() == texturesBefore + 2);
    const auto recovered = interpreter.runFunction(loadImage, {});
    BOOST_TEST(recovered.getType() == runtime->getTypeByName("Image"));
    BOOST_TEST(recovered.getValue().getObjectValue() != texture);
    BOOST_TEST(textures->getTextureCount() == texturesBefore + 4);
    const generated::game::gameHub bindings(*host->getVirtualMachine());
    const auto direct = bindings.invokeLoadImage(*host->getVirtualMachine(), "images/icon");
    BOOST_TEST(direct.toValue(*host->getVirtualMachine()).getValue().getObjectValue() ==
        textures->getTexture(toNomadId(texturesBefore + 4)));
    BOOST_TEST(textures->getTextureCount() == texturesBefore + 5);
    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
    BOOST_TEST(!texture->getValid());
    BOOST_TEST(texture->getName() == "images/icon.png");
    BOOST_TEST(texture->getWidth() == 2);
    BOOST_TEST(texture->getHeight() == 2);
    BOOST_TEST(!direct.getValid(*host->getVirtualMachine()));
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.runFunction(loadImage, {}),
        NomadException,
        [](const auto& error) {
            return NomadString(error.what()).find("has no active native implementation") != NomadString::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(source_scene_interface_preserves_reference_identity_and_native_receivers) {
    const TestDirectory directory("nomad_source_scene_interface");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "fun captureScene target:Scene\nreturn target\nend\n"
        "fun pauseScene target:Scene\ntarget.pauseAll\nend\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto& runtime = *host->getRuntime();
    BOOST_TEST(runtime.getTypeByName("Scene") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("game.scene") == nullptr);
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    const auto* type = runtime.getTypeByName("Scene")->asClassType();
    BOOST_REQUIRE(type != nullptr);
    BOOST_TEST(runtime.getTypeByName("game.Scene") == nullptr);
    BOOST_TEST(runtime.getTypeByName("game.Entity") == nullptr);
    BOOST_TEST(runtime.getTypeByName("Entity.CreationCallback") == nullptr);
    BOOST_TEST(runtime.getTypeByName("game.Entity.CreationCallback") == nullptr);
    for (const auto* previousName : {
        "Entity.CreationMessage",
        "Entity.UpdateCallback",
        "Entity.ArrivalMessage",
        "Entity.AnimationEndMessage",
        "Scene.CreationMessage",
        "Scene.UpdateCallback"
    }) {
        BOOST_TEST(runtime.getTypeByName(previousName) == nullptr);
    }

    const auto* entityType = runtime.getTypeByName("Entity");
    BOOST_REQUIRE(entityType != nullptr);
    const auto* creationType = runtime.getTypeByName("Entity.OnCreation");
    BOOST_REQUIRE(creationType != nullptr);
    BOOST_REQUIRE(creationType->asCallback() != nullptr);
    BOOST_TEST(creationType->asCallback()->getReceiverType() == entityType);
    const auto* gameHub = runtime.getHub(runtime.getHubId("game"));
    BOOST_REQUIRE(gameHub != nullptr);
    BOOST_TEST(gameHub->getMember("Scene") == nullptr);
    BOOST_TEST(gameHub->getMember("Entity") == nullptr);
    BOOST_TEST(gameHub->getMember("entity") == nullptr);
    BOOST_TEST(gameHub->getMember("scene") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("game.entity") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("game.scene") == nullptr);
    BOOST_TEST(runtime.getTypeByName("game.SceneCallback") == nullptr);
    for (const auto* name : {
        "this.body.circle", "this.body.none", "this.body.rectangle",
        "other.body.circle", "other.body.none", "other.body.rectangle",
        "this.velocity.set", "this.velocity.clear",
        "other.velocity.set", "other.velocity.clear",
        "this.setSpriteAnchor", "other.setSpriteAnchor",
        "this.moveTo", "this.moveToThen",
        "this.playAnimation", "this.playAnimationAndThen"
    }) {
        BOOST_TEST(runtime.getFunctionId(name).isInvalid());
    }

    BOOST_TEST(type->getDocumentation() ==
        "A reference to an existing scene.\nReferences become unavailable when the scene is removed.");
    const auto* createEntity = type->getMethod("createEntity");
    BOOST_REQUIRE(createEntity != nullptr);
    BOOST_TEST(createEntity->getParameters().back().type == runtime.getTypeByName("Entity.OnCreation"));
    runtime.initializeScripts();
    auto& machine = *host->getVirtualMachine();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    game.setVirtualMachine(machine);
    const Interpreter interpreter(machine);
    const auto capture = runtime.getScriptFunctionId("captureScene");
    {
        Scene first(&game, 1);
        Scene second(&game, 2);
        first.addEntity(std::make_unique<Entity>(first, game.getEntityVariables(), 1, 0.0, 0.0, 0));
        second.addEntity(std::make_unique<Entity>(second, game.getEntityVariables(), 1, 0.0, 0.0, 0));
        game.getCurrentContext()->reset(&first, nullptr);
        const generated::game::Scene firstHandle(machine, first.getSceneObject());
        const auto argument = firstHandle.toValue(machine);
        const auto reference = interpreter.runFunction(capture, {&argument, 1});
        auto alias = firstHandle;
        BOOST_TEST(reference.getValue().getObjectValue() == first.getSceneObject());
        BOOST_TEST(alias.getObject() == reference.getValue().getObjectValue());
        game.getCurrentContext()->reset(&second, nullptr);
        const generated::game::Scene other(machine, second.getSceneObject());
        BOOST_TEST(other.getObject() == second.getSceneObject());
        BOOST_TEST(other.getObject() != alias.getObject());
        alias.invokePauseAll(machine);
        BOOST_TEST(first.getEntityById(1)->isPaused());
        BOOST_TEST(!second.getEntityById(1)->isPaused());
        alias.invokeUnpauseAll(machine);
        BOOST_TEST(!first.getEntityById(1)->isPaused());
        (void)interpreter.runFunction(runtime.getScriptFunctionId("pauseScene"), {&reference, 1});
        BOOST_TEST(first.getEntityById(1)->isPaused());
        BOOST_TEST(!second.getEntityById(1)->isPaused());
        BOOST_TEST(game.getCurrentContext()->getScene() == &second);
    }

    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
}

BOOST_AUTO_TEST_CASE(source_scene_scalar_properties_share_native_state_and_target_their_receiver) {
    const TestDirectory directory("nomad_source_scene_scalars");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "fun changeSceneScalars target:Scene\n"
        "snapshot = target.name\ntarget.name = \"compiled scene\"\n"
        "target.z = 17\ntarget.tint = new Color (color.rgba 17 34 51 68)\n"
        "assert snapshot == \"native scene\"\nassert target.name == \"compiled scene\"\n"
        "assert target.z == 17\nassert target.tint.value == 0x11223344\n"
        "tintSnapshot = target.tint\ntarget.tint.red = 85\n"
        "assert tintSnapshot.value == 0x11223344\nassert target.tint.value == 0x55223344\n"
        "scene.name = \"custom context value\"\n"
        "assert scene.name == \"custom context value\"\nassert target.name == \"compiled scene\"\nend\n"
        "fun readSceneOrder target:Scene\nreturn target.z\nend\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto& runtime = *host->getRuntime();
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    for (const auto* name : {"scene.name", "scene.tint", "scene.z"}) {
        BOOST_TEST(runtime.getDynamicVariableId(name).isInvalid());
    }

    runtime.initializeScripts();
    auto& machine = *host->getVirtualMachine();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    game.setVirtualMachine(machine);
    const Interpreter interpreter(machine);
    {
        auto first = std::make_unique<Scene>(&game, 1);
        Scene second(&game, 2);
        first->setName("native scene");
        second.setName("ambient scene");
        second.setZ(-7);
        game.getCurrentContext()->reset(&second, nullptr);
        generated::game::Scene target(machine, first->getSceneObject());
        const auto reference = target.toValue(machine);
        (void)interpreter.runFunction(runtime.getScriptFunctionId("changeSceneScalars"), {&reference, 1});
        BOOST_TEST(first->getName() == "compiled scene");
        BOOST_TEST(first->getZ() == 17);
        BOOST_TEST(first->getTint().rgba == 0x55223344U);
        BOOST_TEST(second.getName() == "ambient scene");
        BOOST_TEST(second.getZ() == -7);
        BOOST_TEST(second.getTint().rgba == 0U);
        BOOST_TEST(game.getCurrentContext()->getScene() == &second);

        first->setName("native update");
        first->setZ(-23);
        first->setTint(Color{Rgba{0x89abcdef}});
        InterpreterContext context(interpreter);
        context.setVariable("target", runtime.getTypeByName("Scene"), reference.getValue());
        const auto otherReference = generated::game::Scene(machine, second.getSceneObject()).toValue(machine);
        context.setVariable("alternate", runtime.getTypeByName("Scene"), otherReference.getValue());
        BOOST_REQUIRE(interpreter.execute("target.name", context));
        BOOST_TEST(context.getResult()->getValue().getStringValue() == "native update");
        BOOST_REQUIRE(interpreter.execute("target.z", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == -23);
        BOOST_REQUIRE(interpreter.execute("target.tint.value", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == NomadInteger{0x89abcdef});
        BOOST_REQUIRE(interpreter.execute("target.tint.green = 0x155", context));
        BOOST_TEST(first->getTint().rgba == 0x8955cdefU);
        BOOST_REQUIRE(interpreter.execute("target.name = \"\"", context));
        BOOST_TEST(first->getName().empty());
        BOOST_REQUIRE(interpreter.execute("alternate.name", context));
        BOOST_TEST(context.getResult()->getValue().getStringValue() == "ambient scene");
        BOOST_REQUIRE(interpreter.execute("alternate.z = 5", context));
        BOOST_TEST(second.getZ() == 5);
        BOOST_TEST(first->getZ() == -23);
        BOOST_REQUIRE(interpreter.execute("alternate.tint = new Color (color.rgba 1 2 3 4)", context));
        BOOST_TEST(second.getTint().rgba == 0x01020304U);
        target.setTint(machine, generated::game::Color::create(machine, -1));
        BOOST_TEST(target.getTint(machine).getValue(machine) == 0xffffffff);
        auto tintCopy = target.getTint(machine);
        tintCopy.setRed(machine, 0);
        BOOST_TEST(first->getTint().rgba == 0xffffffffU);
        target.setTint(machine, tintCopy);
        BOOST_TEST(first->getTint().rgba == 0x00ffffffU);
        target.setTint(machine, generated::game::Color::create(
            machine,
            NomadInteger{0x100000000} + NomadInteger{0x55667788}
        ));
        BOOST_TEST(first->getTint().rgba == 0x55667788U);
        target.setZ(machine, std::numeric_limits<NomadInteger>::min());
        BOOST_TEST(first->getZ() == std::numeric_limits<NomadInteger>::min());
        target.setZ(machine, std::numeric_limits<NomadInteger>::max());
        BOOST_TEST(target.getZ(machine) == std::numeric_limits<NomadInteger>::max());
        game.getCurrentContext()->reset(nullptr, nullptr);
        BOOST_TEST(interpreter.runFunction(
            runtime.getScriptFunctionId("readSceneOrder"),
            {&reference, 1}
        ).getValue().getIntegerValue() == std::numeric_limits<NomadInteger>::max());
        BOOST_TEST(target.getName(machine).empty());
        first.reset();
        BOOST_CHECK_THROW((void)target.getName(machine), NomadException);
        BOOST_CHECK_THROW(target.setZ(machine, 0), NomadException);
        BOOST_CHECK_THROW((void)target.getTint(machine), NomadException);
    }

    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
}

BOOST_AUTO_TEST_CASE(source_scene_tilemap_dimensions_share_loading_storage_and_receiver_state) {
    const TestDirectory directory("nomad_source_scene_tilemap");
    writeTextCatalogue(directory);
    writePng(directory, "tiles.png");
    directory.write("wide.tmj", R"({
        "width": 3, "height": 2, "tilewidth": 2, "tileheight": 1,
        "tilesets": [{
            "firstgid": 1, "tilecount": 2,
            "tiles": [
                {"id": 0, "properties": [{"name": "mask", "value": 1}]},
                {"id": 1, "properties": [{"name": "mask", "value": 2}]}
            ]
        }],
        "layers": [{"name": "layer-0-tiles", "data": [1, 2, 0, 2, 1, 1]}]
    })");
    directory.write("tall.tmj", R"({
        "width": 2, "height": 3, "tilewidth": 1, "tileheight": 2,
        "tilesets": [{
            "firstgid": 1, "tilecount": 2,
            "tiles": [
                {"id": 0, "properties": [{"name": "mask", "value": 1}]},
                {"id": 1, "properties": [{"name": "mask", "value": 2}]}
            ]
        }],
        "layers": [{"name": "layer-0-tiles", "data": [1, 2, 0, 1, 2, 0]}]
    })");
    directory.write("invalid.tmj",
        R"({"width": 0, "height": 1, "tilewidth": 1, "tileheight": 2})"
    );
    directory.write("scripts/main.nomad",
        "fun inspectMap target:Scene\n"
        "assert target.tileMapWidth == 3\nassert target.tileMapHeight == 2\n"
        "assert target.tileMapWidthInPixels == 6\nassert target.tileMapHeightInPixels == 2\n"
        "scene.tilemap.width = 999\nassert scene.tilemap.width == 999\n"
        "assert target.tileMapWidth == 3\nend\n"
        "fun mapPixelWidth target:Scene\nreturn target.tileMapWidthInPixels\nend\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory, NomadConfiguration::parse(
        "[game]\ndebug = false\n[window]\nresolution = [8, 8]\nsize = [8, 8]\n"
    ));
    auto& runtime = *host->getRuntime();
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    for (const auto* name : {
        "scene.tilemap.width", "scene.tilemap.height",
        "scene.tilemap.width.pixel", "scene.tilemap.height.pixel"
    }) {
        BOOST_TEST(runtime.getDynamicVariableId(name).isInvalid());
    }

    BOOST_TEST(runtime.getDynamicVariableId("select.count").isInvalid());
    runtime.initializeScripts();
    auto& machine = *host->getVirtualMachine();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    game.setVirtualMachine(machine);
    const Interpreter interpreter(machine);
    {
        const auto texture = game.getResources()->getTextures()->registerTexture("tiles.png");
        auto first = std::make_unique<Scene>(&game, 1);
        Scene second(&game, 2);
        generated::game::Scene target(machine, first->getSceneObject());
        BOOST_TEST(target.getTileMapWidth(machine) == 0);
        BOOST_TEST(target.getTileMapHeight(machine) == 0);
        BOOST_TEST(target.getTileMapWidthInPixels(machine) == 0);
        BOOST_TEST(target.getTileMapHeightInPixels(machine) == 0);
        game.getCurrentContext()->reset(&second, nullptr);
        target.invokeLoadMap(machine, "wide", "tiles");
        const auto reference = target.toValue(machine);
        (void)interpreter.runFunction(runtime.getScriptFunctionId("inspectMap"), {&reference, 1});
        BOOST_TEST(game.getCurrentContext()->getScene() == &second);
        BOOST_TEST(first->getTileWidth() == 2);
        BOOST_TEST(first->getTileHeight() == 1);
        BOOST_TEST(second.getTileMapWidth() == 0);
        BOOST_TEST(second.getTileMapHeight() == 0);
        BOOST_TEST(first->getTileId(0, 1, 0) == 2U);
        BOOST_TEST(first->getTileMask(0, 1, 0) == 2);
        BOOST_TEST(first->getMaskAtLocation(0, PointF{3.0f, 0.0f}) == 2);
        std::vector<NomadInteger> masks;
        first->processGroundTilesAt(0, Rectangle{0, 0, 6, 2}, [&masks](const TileInformation& tile) {
            masks.push_back(tile.mask);
        });
        BOOST_TEST(masks == std::vector<NomadInteger>({1, 2, 0, 2, 1, 1}), boost::test_tools::per_element());
        first->update(&game);

        first->setTileId(0, 2, 0, 2);
        first->setTileMapSize(4, 3);
        BOOST_TEST(target.getTileMapWidth(machine) == 4);
        BOOST_TEST(target.getTileMapHeight(machine) == 3);
        BOOST_TEST(target.getTileMapWidthInPixels(machine) == 8);
        BOOST_TEST(target.getTileMapHeightInPixels(machine) == 3);
        BOOST_TEST(first->getTileId(0, 2, 0) == 2U);
        BOOST_TEST(first->getTileId(0, 0, 1) == 2U);
        BOOST_TEST(first->getTileId(0, 3, 2) == 0U);
        first->setTileMapSize(2, 1);
        BOOST_TEST(target.getTileMapWidthInPixels(machine) == 4);
        BOOST_TEST(target.getTileMapHeightInPixels(machine) == 1);
        BOOST_TEST(first->getTileId(0, 1, 0) == 2U);
        BOOST_TEST(first->getTileId(0, 2, 0) == 0U);
        target.invokeLoadMap(machine, "tall", "tiles");
        BOOST_TEST(first->getTileMapWidth() == 2);
        BOOST_TEST(first->getTileMapHeight() == 3);
        BOOST_TEST(target.getTileMapWidthInPixels(machine) == 2);
        BOOST_TEST(target.getTileMapHeightInPixels(machine) == 6);
        BOOST_TEST(first->getMaskAtLocation(0, PointF{0.0f, 4.0f}) == 2);
        for (const auto* mapName : {"missing", "invalid"}) {
            target.invokeLoadMap(machine, mapName, "tiles");
            BOOST_TEST(first->getTileMapWidth() == 2);
            BOOST_TEST(first->getTileMapHeight() == 3);
            BOOST_TEST(first->getTileId(0, 0, 2) == 2U);
            BOOST_TEST(target.getTileMapWidthInPixels(machine) == 2);
            BOOST_TEST(target.getTileMapHeightInPixels(machine) == 6);
        }

        first->initTileSet(texture.get(), 0, 1, 1, {});
        BOOST_TEST(first->getTileWidth() == 1);
        BOOST_TEST(first->getTileHeight() == 2);
        first->setCameraPosition(4.0f, 4.0f);
        auto* canvas = game.getCanvas();
        canvas->clear(Colors::Black);
        first->render(canvas);
        const SdlSurfacePtr pixels(SDL_RenderReadPixels(canvas->getSdlRenderer(), nullptr));
        BOOST_REQUIRE_MESSAGE(pixels != nullptr, SDL_GetError());
        for (const auto& pixel : {
            std::array{0, 0, 255}, std::array{1, 3, 255}, std::array{0, 3, 0},
            std::array{0, 5, 255}, std::array{1, 5, 0}, std::array{2, 0, 0}, std::array{0, 6, 0}
        }) {
            Uint8 red, green, blue, alpha;
            BOOST_REQUIRE(SDL_ReadSurfacePixel(pixels.get(), pixel[0], pixel[1], &red, &green, &blue, &alpha));
            BOOST_TEST(static_cast<int>(red) == pixel[2]);
            BOOST_TEST(green == 0);
            BOOST_TEST(blue == 0);
        }

        InterpreterContext context(interpreter);
        context.setVariable("target", runtime.getTypeByName("Scene"), reference.getValue());
        const auto otherReference = generated::game::Scene(machine, second.getSceneObject()).toValue(machine);
        context.setVariable("alternate", runtime.getTypeByName("Scene"), otherReference.getValue());
        BOOST_REQUIRE(interpreter.execute("target.tileMapHeightInPixels", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 6);
        BOOST_REQUIRE(interpreter.execute("alternate.tileMapWidth", context));
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 0);
        BOOST_TEST(!interpreter.execute("target.tileMapWidth = 9", context));
        BOOST_REQUIRE(context.getFirstError().has_value());
        BOOST_TEST(context.getFirstError()->message.find("Cannot assign to present field") != NomadString::npos);
        BOOST_TEST(!interpreter.execute("target.tileMapWidthInPixels = 9", context));
        game.getCurrentContext()->reset(nullptr, nullptr);
        BOOST_TEST(interpreter.runFunction(
            runtime.getScriptFunctionId("mapPixelWidth"),
            {&reference, 1}
        ).getValue().getIntegerValue() == 2);
        BOOST_TEST(target.getTileMapWidth(machine) == 2);
        first.reset();
        BOOST_CHECK_THROW((void)target.getTileMapWidth(machine), NomadException);
        BOOST_CHECK_THROW((void)target.getTileMapHeightInPixels(machine), NomadException);
    }

    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
}

BOOST_AUTO_TEST_CASE(source_scene_camera_members_preserve_native_state_following_and_receivers) {
    const TestDirectory directory("nomad_source_scene_camera");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "fun writeSceneCamera target:Scene\n"
        "target.cameraX = 4.5\nassert target.cameraY == 2.5\n"
        "target.cameraY = -8.25\nassert target.cameraX == 4.5\n"
        "target.setCameraPosition 12.5 13.5\n"
        "assert target.cameraX == 12.5\nassert target.cameraY == 13.5\nend\n"
        "fun followSceneCamera target:Scene\ntarget.cameraFollow 17\nend\n"
        "fun stopFollowingSceneCamera target:Scene\ntarget.cameraFollow system.INVALID_ID\nend\n"
        "fun readCameraX target:Scene\nreturn target.cameraX\nend\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto& runtime = *host->getRuntime();
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    runtime.initializeScripts();
    auto& machine = *host->getVirtualMachine();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    game.setVirtualMachine(machine);
    const Interpreter interpreter(machine);
    {
        auto first = std::make_unique<Scene>(&game, 1);
        Scene second(&game, 2);
        first->setCameraPosition(-1.5f, 2.5f);
        second.setCameraPosition(100.0f, 200.0f);
        game.getCurrentContext()->reset(&second, nullptr);
        generated::game::Scene target(machine, first->getSceneObject());
        const auto reference = target.toValue(machine);
        (void)interpreter.runFunction(
            runtime.getScriptFunctionId("writeSceneCamera"),
            {&reference, 1}
        );
        BOOST_TEST(first->getCameraX() == 12.5f);
        BOOST_TEST(first->getCameraY() == 13.5f);
        BOOST_TEST(second.getCameraX() == 100.0f);
        BOOST_TEST(second.getCameraY() == 200.0f);
        BOOST_TEST(game.getCurrentContext()->getScene() == &second);

        InterpreterContext context(interpreter);
        context.setVariable("target", runtime.getTypeByName("Scene"), reference.getValue());
        first->setCameraX(-20.5f);
        BOOST_REQUIRE(interpreter.execute("target.cameraX", context));
        BOOST_TEST(context.getResult()->getValue().getFloatValue() == -20.5f);
        first->addEntity(std::make_unique<Entity>(
            *first,
            game.getEntityVariables(),
            17,
            60.0f,
            70.0f,
            0
        ));
        (void)interpreter.runFunction(
            runtime.getScriptFunctionId("followSceneCamera"),
            {&reference, 1}
        );
        BOOST_TEST(first->getCameraX() == -20.5f);
        BOOST_TEST(first->getCameraY() == 13.5f);
        BOOST_TEST(game.getCurrentContext()->getScene() == &second);
        first->update(&game);
        BOOST_TEST(target.getCameraX(machine) == 60.0f);
        BOOST_TEST(target.getCameraY(machine) == 70.0f);

        first->getEntityById(17)->setX(80.0f);
        first->getEntityById(17)->setY(90.0f);
        first->setCameraPosition(PointF{-30.0f, -40.0f});
        first->update(&game);
        BOOST_TEST(target.getCameraX(machine) == 80.0f);
        BOOST_TEST(target.getCameraY(machine) == 90.0f);
        (void)interpreter.runFunction(
            runtime.getScriptFunctionId("stopFollowingSceneCamera"),
            {&reference, 1}
        );
        first->getEntityById(17)->setX(85.0f);
        first->getEntityById(17)->setY(95.0f);
        first->update(&game);
        BOOST_TEST(first->getCameraX() == 80.0f);
        BOOST_TEST(first->getCameraY() == 90.0f);
        target.invokeCameraFollow(machine, 17);
        BOOST_REQUIRE(interpreter.execute("target.cameraX = 9.5", context));
        first->update(&game);
        BOOST_TEST(first->getCameraX() == 9.5f);
        BOOST_TEST(first->getCameraY() == 90.0f);
        target.invokeCameraFollow(machine, 17);
        BOOST_REQUIRE(interpreter.execute("target.cameraY = -2.5", context));
        first->update(&game);
        BOOST_TEST(first->getCameraX() == 9.5f);
        BOOST_TEST(first->getCameraY() == -2.5f);
        target.invokeCameraFollow(machine, 17);
        target.invokeSetCameraPosition(machine, 25.0f, 35.0f);
        first->getEntityById(17)->setX(100.0f);
        first->getEntityById(17)->setY(110.0f);
        first->update(&game);
        BOOST_TEST(first->getCameraX() == 25.0f);
        BOOST_TEST(first->getCameraY() == 35.0f);

        target.invokeCameraFollow(machine, 17);
        first->update(&game);
        BOOST_TEST(first->getCameraX() == 100.0f);
        BOOST_TEST(first->getCameraY() == 110.0f);
        first->removeEntity(first->getEntityById(17));
        first->update(&game);
        first->addEntity(std::make_unique<Entity>(
            *first,
            game.getEntityVariables(),
            17,
            200.0f,
            210.0f,
            0
        ));
        first->update(&game);
        BOOST_TEST(first->getCameraX() == 100.0f);
        BOOST_TEST(first->getCameraY() == 110.0f);
        target.invokeCameraFollow(machine, 99);
        first->update(&game);
        first->addEntity(std::make_unique<Entity>(
            *first,
            game.getEntityVariables(),
            99,
            300.0f,
            310.0f,
            0
        ));
        first->update(&game);
        BOOST_TEST(first->getCameraX() == 100.0f);
        BOOST_TEST(first->getCameraY() == 110.0f);

        game.getCurrentContext()->reset(&second, nullptr);
        const auto otherReference = generated::game::Scene(machine, second.getSceneObject()).toValue(machine);
        context.setVariable("alternate", runtime.getTypeByName("Scene"), otherReference.getValue());
        BOOST_REQUIRE(interpreter.execute("alternate.cameraX", context));
        BOOST_TEST(context.getResult()->getValue().getFloatValue() == 100.0f);
        BOOST_REQUIRE(interpreter.execute("alternate.cameraY = -44.5", context));
        BOOST_TEST(second.getCameraY() == -44.5f);
        BOOST_TEST(first->getCameraY() == 110.0f);
        game.getCurrentContext()->reset(nullptr, nullptr);
        BOOST_TEST(interpreter.runFunction(
            runtime.getScriptFunctionId("readCameraX"),
            {&reference, 1}
        ).getValue().getFloatValue() == 100.0f);
        BOOST_TEST(target.getCameraX(machine) == 100.0f);
        first.reset();
        BOOST_CHECK_THROW((void)target.getCameraX(machine), NomadException);
        BOOST_CHECK_THROW(target.setCameraY(machine, 0.0f), NomadException);
        BOOST_CHECK_THROW(target.invokeCameraFollow(machine, 17), NomadException);
        BOOST_CHECK_THROW(target.invokeSetCameraPosition(machine, 0.0f, 0.0f), NomadException);
    }

    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
}

BOOST_AUTO_TEST_CASE(source_scene_interface_does_not_allow_direct_scene_construction) {
    const TestDirectory directory("nomad_source_scene_private_constructor");
    writeTextCatalogue(directory);
    const auto configuration = NomadConfiguration::parse("[resources]\ndirectory = '.'\n");
    const auto host = ModuleHost::create(
        configuration,
        directory.getPath(),
        resolveModules(getSdkDirectory() / "modules", {"game"}),
        {},
        ModuleMode::Analysis
    );
    const auto compilation = host->compileSources(
        SourceBatch{{{"constructScene", {"construct-scene.nomad", "return new Scene 1\n"}}}, {}},
        CompilationTarget::Analysis
    );
    BOOST_TEST(!compilation.succeeded());
    BOOST_TEST(std::ranges::any_of(compilation.diagnostics, [](const auto& diagnostic) {
        return diagnostic.message.find("private") != NomadString::npos &&
            diagnostic.message.find("Scene") != NomadString::npos;
    }));
}

BOOST_AUTO_TEST_CASE(source_entity_update_callbacks_preserve_update_phases_and_host_execution) {
    const TestDirectory directory("nomad_source_entity_update");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad", R"nomad(
fun installEntityUpdate target:Entity label:string
    target.onUpdate fun
        assert this.id == target.id
        this.name = label
        observeEntityPhase 2 label
    end
    label = "changed after registration"
end
fun beforeEntityUpdate
    observeEntityPhase 1 "before"
end
fun afterEntityUpdate
    observeEntityPhase 3 "after"
end
fun entityReference target:Entity
    return target
end
fun clearEntityUpdate target:Entity
    target.onUpdate Entity.OnUpdate.empty
end
)nomad");
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto& runtime = *host->getRuntime();
    auto* machine = host->getVirtualMachine();
    auto& game = generated::game::GameHubInstance<Game>::getInstance(runtime).getNative();
    Scene* updatedScene = nullptr;
    Entity* updatedEntity = nullptr;
    auto expectedX = NomadFloat{0.0f};
    std::vector<NomadInteger> stages;
    std::vector<NomadInteger> frames;
    std::vector<NomadString> labels;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeEntityPhase",
        [&](VirtualMachine* active) {
            BOOST_TEST(active == machine);
            BOOST_TEST(game.getCurrentContext()->getScene() == updatedScene);
            BOOST_TEST(game.getCurrentContext()->getThisEntity() == updatedEntity);
            BOOST_TEST(game.getCurrentContext()->getOtherEntities().empty());
            BOOST_TEST(updatedEntity->getX() == expectedX);
            stages.push_back(active->getIntegerParameter(0));
            frames.push_back(updatedScene->getFrameNumber());
            labels.push_back(active->getStringParameter(1)->getString());
        },
        {
            defParameter("stage", runtime.getIntegerType(), ""),
            defParameter("label", runtime.getStringType(), "")
        },
        runtime.getVoidType(),
        ""
    ).isValid());
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    const auto* method = type->getMethod("onUpdate");
    BOOST_REQUIRE(method != nullptr);
    BOOST_REQUIRE(method->asScriptMethod() != nullptr);
    BOOST_REQUIRE(method->getParameters().size() == 1U);
    BOOST_TEST(method->getParameters()[0].type == runtime.getTypeByName("Entity.OnUpdate"));
    BOOST_TEST(runtime.getNativeFunctionId("this.onUpdate").isInvalid());
    BOOST_TEST(runtime.getNativeFunctionId("other.onUpdate").isInvalid());
    runtime.initializeScripts();
    game.setVirtualMachine(*machine);
    {
        auto first = std::make_unique<Scene>(&game, 1);
        Scene second(&game, 2);
        first->addEntity(std::make_unique<Entity>(
            *first,
            game.getEntityVariables(),
            7,
            0.0f,
            0.0f,
            0
        ));
        Entity secondEntity(second, game.getEntityVariables(), 7, 0.0f, 0.0f, 0);
        updatedScene = first.get();
        updatedEntity = first->getEntityById(7);
        updatedEntity->setVelocity(1.0f, 0.0f);
        updatedEntity->addSystemBeforeUpdate(
            "before",
            machine->createClosure(&runtime, runtime.getScriptFunctionId("beforeEntityUpdate"))
        );
        updatedEntity->addSystemAfterUpdate(
            "after",
            machine->createClosure(&runtime, runtime.getScriptFunctionId("afterEntityUpdate"))
        );
        BOOST_TEST(updatedEntity->getOnUpdate().get() == nullptr);
        game.getCurrentContext()->reset(&second, &secondEntity);
        game.getCurrentContext()->addOtherEntity(updatedEntity);
        {
            VirtualMachine caller(&runtime);
            const Interpreter interpreter(caller);
            const auto ambient = generated::game::Entity(caller, secondEntity.getEntityObject()).toValue(caller);
            const auto current = interpreter.runFunction(
                runtime.getScriptFunctionId("entityReference"),
                {&ambient, 1}
            );
            const auto alias = interpreter.runFunction(
                runtime.getScriptFunctionId("entityReference"),
                {&ambient, 1}
            );
            BOOST_TEST(current.getValue().getObjectValue() == secondEntity.getEntityObject());
            BOOST_TEST(alias.getValue().getObjectValue() == current.getValue().getObjectValue());
            const generated::game::Entity target(caller, updatedEntity->getEntityObject());
            const std::array arguments{
                target.toValue(caller),
                makeBindingStringValue(*runtime.getStringType(), "registration snapshot")
            };
            (void)interpreter.runFunction(runtime.getScriptFunctionId("installEntityUpdate"), arguments);
        }

        BOOST_TEST(game.getCurrentContext()->getScene() == &second);
        BOOST_TEST(game.getCurrentContext()->getThisEntity() == &secondEntity);
        BOOST_TEST(game.getCurrentContext()->getFirstOtherEntity() == updatedEntity);
        BOOST_TEST(secondEntity.getOnUpdate().get() == nullptr);
        first->update(&game);
        BOOST_TEST(updatedEntity->getX() == 1.0f);
        BOOST_TEST(updatedEntity->getName() == "registration snapshot");
        BOOST_TEST(secondEntity.getName() != "registration snapshot");
        expectedX = 1.0f;
        first->update(&game);
        BOOST_TEST(updatedEntity->getX() == 2.0f);
        BOOST_TEST(stages == std::vector<NomadInteger>({1, 2, 3, 1, 2, 3}), boost::test_tools::per_element());
        BOOST_TEST(frames == std::vector<NomadInteger>({0, 0, 0, 1, 1, 1}), boost::test_tools::per_element());
        BOOST_TEST(labels == std::vector<NomadString>({
            "before", "registration snapshot", "after", "before", "registration snapshot", "after"
        }), boost::test_tools::per_element());
        stages.clear();
        updatedEntity->pause();
        first->update(&game);
        BOOST_TEST(stages.empty());
        updatedEntity->unpause();
        generated::game::Entity retained(*machine, updatedEntity->getEntityObject());
        const Interpreter interpreter(*machine);
        const auto reference = retained.toValue(*machine);
        (void)interpreter.runFunction(runtime.getScriptFunctionId("clearEntityUpdate"), {&reference, 1});
        BOOST_TEST(updatedEntity->getOnUpdate().get() == nullptr);
        expectedX = updatedEntity->getX();
        first->update(&game);
        BOOST_TEST(stages == std::vector<NomadInteger>({1, 3}), boost::test_tools::per_element());
        for (auto* contextScene : {static_cast<Scene*>(nullptr), &second}) {
            game.getCurrentContext()->reset(contextScene, nullptr);
            BOOST_TEST(interpreter.runFunction(
                runtime.getScriptFunctionId("entityReference"),
                {&reference, 1}
            ).getValue().getObjectValue() == updatedEntity->getEntityObject());
        }

        first.reset();
        const generated::game::Entity_OnUpdate empty(*machine);
        BOOST_CHECK_THROW(retained.invokeOnUpdate(*machine, empty), NomadException);
    }

    game.getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(source_scene_lifecycle_callbacks_preserve_update_phases_and_host_execution) {
    const TestDirectory directory("nomad_source_scene_lifecycle");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad", R"nomad(
fun installSceneLifecycle target:Scene label:string
    target.onUpdate fun
        assert this.id == target.id
        observeScenePhase 1 label
    end
    target.onPostUpdate fun
        assert this.id == target.id
        observeScenePhase 3 label
    end
    label = "changed after registration"
end
fun entityLifecycleStep
    return retainEntityLifecycleStep fun
        observeScenePhase 2 "entity"
    end
end
fun retainEntityLifecycleStep callback:Entity.OnUpdate
    return callback
end
fun disablePostLifecycle target:Scene
    target.onPostUpdate Scene.OnUpdate.empty
end
fun changeSceneLifecycle target:Scene
    target.onUpdate Scene.OnUpdate.empty
end
)nomad");
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto& runtime = *host->getRuntime();
    auto* machine = host->getVirtualMachine();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    Scene* updatedScene = nullptr;
    Entity* updatedEntity = nullptr;
    std::vector<NomadInteger> stages;
    std::vector<NomadInteger> frames;
    std::vector<NomadString> labels;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeScenePhase",
        [&](VirtualMachine* active) {
            const auto stage = active->getIntegerParameter(0);
            BOOST_TEST(active == machine);
            BOOST_TEST(game.getCurrentContext()->getScene() == updatedScene);
            BOOST_TEST(game.getCurrentContext()->getThisEntity() == (stage == 2 ? updatedEntity : nullptr));
            BOOST_TEST(game.getCurrentContext()->getOtherEntities().empty());
            const auto afterPhysics = stage == 3;
            const auto expectedX = static_cast<NomadFloat>(updatedScene->getFrameNumber() + (afterPhysics ? 1 : 0));
            BOOST_TEST(updatedEntity->getX() == expectedX);
            if (afterPhysics) {
                BOOST_TEST(updatedScene->getCameraX() == updatedEntity->getX());
            }

            stages.push_back(stage);
            frames.push_back(updatedScene->getFrameNumber());
            labels.push_back(active->getStringParameter(1)->getString());
        },
        {
            defParameter("stage", runtime.getIntegerType(), ""),
            defParameter("label", runtime.getStringType(), "")
        },
        runtime.getVoidType(),
        ""
    ).isValid());
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    const auto* type = runtime.getTypeByName("Scene")->asClassType();
    for (const auto* name : {"onUpdate", "onPostUpdate"}) {
        const auto* method = type->getMethod(name);
        BOOST_REQUIRE(method != nullptr);
        BOOST_REQUIRE(method->asScriptMethod() != nullptr);
        BOOST_REQUIRE(method->getParameters().size() == 1U);
        BOOST_TEST(method->getParameters()[0].type == runtime.getTypeByName("Scene.OnUpdate"));
    }

    BOOST_TEST(runtime.getNativeFunctionId("scene.onUpdate").isInvalid());
    BOOST_TEST(runtime.getNativeFunctionId("scene.onPostUpdate").isInvalid());
    for (const auto* name : {
        "scene.on", "scene.queue", "scene.trigger", "scene.trigger.layer", "game.trigger",
        "this.on", "other.on", "this.trigger", "other.trigger", "this.onUpdate", "other.onUpdate",
        "this.oldon", "other.oldon", "this.oldtrigger", "other.oldtrigger"
    }) {
        BOOST_TEST(runtime.getNativeFunctionId(name).isInvalid());
    }

    runtime.initializeScripts();
    game.setVirtualMachine(*machine);
    {
        auto first = std::make_unique<Scene>(&game, 1);
        Scene second(&game, 2);
        first->addEntity(std::make_unique<Entity>(
            *first,
            game.getEntityVariables(),
            1,
            0.0f,
            0.0f,
            0
        ));
        updatedScene = first.get();
        updatedEntity = first->getEntityById(1);
        updatedEntity->setVelocity(1.0f, 0.0f);
        const auto entityStep = Interpreter(*machine).runFunction(
            runtime.getScriptFunctionId("entityLifecycleStep"), {}
        );
        updatedEntity->setOnUpdate(ClosureRef(entityStep.getValue().asObject<Closure>()));
        first->cameraStartFollowEntity(1);
        BOOST_TEST(first->getOnUpdateCallback().get() == nullptr);
        BOOST_TEST(first->getOnPostUpdateCallback().get() == nullptr);
        game.getCurrentContext()->reset(&second, nullptr);
        game.getCurrentContext()->addOtherEntity(updatedEntity);
        {
            VirtualMachine caller(&runtime);
            const generated::game::Scene target(caller, first->getSceneObject());
            const std::array arguments{
                target.toValue(caller),
                makeBindingStringValue(*runtime.getStringType(), "registration snapshot")
            };
            const Interpreter interpreter(caller);
            (void)interpreter.runFunction(runtime.getScriptFunctionId("installSceneLifecycle"), arguments);
        }

        BOOST_TEST(game.getCurrentContext()->getScene() == &second);
        BOOST_TEST(game.getCurrentContext()->getFirstOtherEntity() == updatedEntity);
        BOOST_TEST(second.getOnUpdateCallback().get() == nullptr);
        BOOST_TEST(second.getOnPostUpdateCallback().get() == nullptr);
        first->update(&game);
        first->update(&game);
        BOOST_TEST(stages == std::vector<NomadInteger>({1, 2, 3, 1, 2, 3}), boost::test_tools::per_element());
        BOOST_TEST(frames == std::vector<NomadInteger>({0, 0, 0, 1, 1, 1}), boost::test_tools::per_element());
        BOOST_TEST(labels == std::vector<NomadString>({
            "registration snapshot", "entity", "registration snapshot",
            "registration snapshot", "entity", "registration snapshot"
        }), boost::test_tools::per_element());
        BOOST_TEST(first->getFrameNumber() == 2);
        BOOST_TEST(game.getCurrentContext()->getScene() == first.get());
        BOOST_TEST(game.getCurrentContext()->getThisEntity() == nullptr);
        BOOST_TEST(game.getCurrentContext()->getOtherEntities().empty());
        first->clearUpdate();
        generated::game::Scene target(*machine, first->getSceneObject());
        const auto reference = target.toValue(*machine);
        const Interpreter interpreter(*machine);
        (void)interpreter.runFunction(runtime.getScriptFunctionId("disablePostLifecycle"), {&reference, 1});
        BOOST_TEST(first->getOnUpdateCallback().get() == nullptr);
        BOOST_TEST(first->getOnPostUpdateCallback().get() == nullptr);
        stages.clear();
        first->update(&game);
        BOOST_TEST(stages == std::vector<NomadInteger>({2}), boost::test_tools::per_element());
        game.getCurrentContext()->reset(nullptr, nullptr);
        (void)interpreter.runFunction(runtime.getScriptFunctionId("changeSceneLifecycle"), {&reference, 1});
        first.reset();
        const generated::game::Scene_OnUpdate empty(*machine);
        BOOST_CHECK_THROW(target.invokeOnUpdate(*machine, empty), NomadException);
        BOOST_CHECK_THROW(target.invokeOnPostUpdate(*machine, empty), NomadException);
    }

    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
}

BOOST_AUTO_TEST_CASE(source_scene_creation_preserves_queued_callbacks_and_host_execution) {
    const TestDirectory directory("nomad_source_scene_creation");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "fun keepSceneCreation callback:Scene.OnCreation\nreturn callback\nend\n"
        "fun initializeCreatedScene\n"
        "return keepSceneCreation fun\n"
        "assert game.isInScene\nthis.z = 17\nobserveSceneCreation 1\nend\nend\n"
        "fun afterCreatedScene\n"
        "return keepSceneCreation fun\n"
        "assert game.isInScene\nassert this.z == 17\n"
        "observeSceneCreation 2\nsystem.exit\nend\nend\n"
        "fun createWithEmptyInitializer\nreturn game.createScene Scene.OnCreation.empty\nend\n"
        "fun createThenWithEmptyInitializer\n"
        "return game.createSceneThen Scene.OnCreation.empty Scene.OnCreation.empty\nend\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory, NomadConfiguration::parse("[game]\ndebug = false\n"));
    auto& runtime = *host->getRuntime();
    auto* machine = host->getVirtualMachine();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    BOOST_TEST(runtime.getNativeFunction("game.createScene") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("game.createSceneThen") == nullptr);
    auto observed = std::vector<NomadInteger>{};
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeSceneCreation",
        [machine, &observed](VirtualMachine* active) {
            BOOST_TEST(active == machine);
            observed.push_back(active->getIntegerParameter(0));
        },
        {defParameter("stage", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    const auto* createScene = runtime.getScriptFunction(runtime.getScriptFunctionId("game.createScene"));
    const auto* createSceneThen = runtime.getNativeFunction("game.createSceneThen");
    BOOST_REQUIRE(createScene != nullptr);
    BOOST_TEST(runtime.getNativeFunction("game.createScene") == nullptr);
    BOOST_REQUIRE(createSceneThen != nullptr);
    BOOST_TEST(createScene->getReturnType() == runtime.getIntegerType());
    BOOST_REQUIRE(createScene->getParameters().size() == 1U);
    BOOST_REQUIRE(createSceneThen->getParameters().size() == 2U);
    BOOST_TEST(createScene->getParameters()[0].type == runtime.getTypeByName("Scene.OnCreation"));
    BOOST_TEST(createSceneThen->getParameters()[0].type == runtime.getTypeByName("Scene.OnCreation"));
    BOOST_TEST(createSceneThen->getParameters()[1].type == runtime.getTypeByName("Scene.OnCreation"));
    runtime.initializeScripts();
    const generated::game::gameHub bindings(*machine);
    const generated::game::Scene_OnCreation unbound(*machine);
    const auto reportsUnbound = [](const NomadException& error) {
        return NomadStringView(error.what()).find("Scene initializer is unbound") != NomadStringView::npos;
    };
    BOOST_CHECK_EXCEPTION((void)bindings.invokeCreateScene(*machine, unbound), NomadException, reportsUnbound);
    BOOST_CHECK_EXCEPTION(
        (void)bindings.invokeCreateSceneThen(*machine, unbound, unbound),
        NomadException,
        reportsUnbound
    );
    const Interpreter interpreter(*machine);
    for (const auto* name : {"createWithEmptyInitializer", "createThenWithEmptyInitializer"}) {
        BOOST_CHECK_EXCEPTION(
            (void)interpreter.runFunction(runtime.getScriptFunctionId(name), {}),
            NomadException,
            reportsUnbound
        );
    }

    ClosureRef initializerClosure;
    ClosureRef postCreateClosure;
    auto firstId = NOMAD_INVALID_ID;
    auto secondId = NOMAD_INVALID_ID;
    {
        VirtualMachine caller(&runtime);
        const Interpreter callerInterpreter(caller);
        const auto initializerValue = callerInterpreter.runFunction(
            runtime.getScriptFunctionId("initializeCreatedScene"),
            {}
        );
        const auto postCreateValue = callerInterpreter.runFunction(
            runtime.getScriptFunctionId("afterCreatedScene"),
            {}
        );
        initializerClosure = ClosureRef(initializerValue.getValue().asObject<Closure>());
        postCreateClosure = ClosureRef(postCreateValue.getValue().asObject<Closure>());
        const generated::game::Scene_OnCreation initializer(caller, initializerClosure);
        const generated::game::Scene_OnCreation postCreate(caller, postCreateClosure);
        firstId = toNomadId(bindings.invokeCreateScene(caller, initializer));
        secondId = toNomadId(bindings.invokeCreateSceneThen(caller, initializer, postCreate));
    }

    BOOST_TEST(firstId != secondId);
    BOOST_TEST(game.getSceneById(firstId) == nullptr);
    BOOST_TEST(game.getSceneById(secondId) == nullptr);
    BOOST_TEST(observed.empty());
    BOOST_TEST(initializerClosure->getReferenceCount() == 3);
    BOOST_TEST(postCreateClosure->getReferenceCount() == 2);
    auto pollCount = 0;
    game.setExitHandler(
        [&host] { host->requestExit(); },
        [&host, &pollCount] { return host->pollExit() || ++pollCount > 32; }
    );
    BOOST_TEST(host->run() == 0);
    BOOST_TEST(observed == std::vector<NomadInteger>({1, 1, 2}), boost::test_tools::per_element());
    BOOST_REQUIRE(game.getSceneById(firstId) != nullptr);
    BOOST_REQUIRE(game.getSceneById(secondId) != nullptr);
    BOOST_TEST(game.getSceneById(firstId)->getZ() == 17);
    BOOST_TEST(game.getSceneById(secondId)->getZ() == 17);
    generated::game::Scene firstScene(*machine, game.getSceneById(firstId)->getSceneObject());
    firstScene.setName(*machine, "renamed scene");
    BOOST_TEST(game.getSceneByName("renamed scene") == game.getSceneById(firstId));
    firstScene.setZ(*machine, -17);
    BOOST_TEST(game.getSceneById(firstId)->getZ() == -17);
    BOOST_TEST(game.getSceneById(secondId)->getZ() == 17);
    BOOST_TEST(initializerClosure->getReferenceCount() == 1);
    BOOST_TEST(postCreateClosure->getReferenceCount() == 1);
    auto sceneCount = NomadIndex{0};
    game.forEachScene([&sceneCount](Scene*) { ++sceneCount; });
    BOOST_TEST(sceneCount == 2U);
    const generated::game::Scene_OnCreation initializer(*machine, initializerClosure);
    hub.shutdown();
    BOOST_CHECK_THROW((void)bindings.invokeCreateScene(*machine, initializer), NomadException);
}

BOOST_AUTO_TEST_CASE(source_named_scene_creation_preserves_exact_lookup_and_queued_context) {
    const TestDirectory directory("nomad_source_named_scene_creation");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "fun initializeNamedScene target:Scene\n"
        "assert game.isInScene\ntarget.z = 22\nobserveNamedSceneCreation 2\nend\n"
        "fun initializeNamedScene value:int\nobserveNamedSceneCreation value\nend\n"
        "private fun initializePrivateScene target:Scene\n"
        "assert game.isInScene\ntarget.z = 33\nobserveNamedSceneCreation 3\nsystem.exit\nend\n"
        "fun requiresArgument value:int\nobserveNamedSceneCreation value\nend\n"
        "fun missingSceneArgument\nend\n"
        "fun wrongSceneResult target:Scene\nreturn target\nend\n"
        "fun enqueueNamedScene label:string\n"
        "return game.createSceneByNameThen \"initializeNamedScene\" fun\n"
        "assert game.isInScene\nassert this.z == 22\n"
        "game.name = label\nobserveNamedSceneCreation 4\nend\nend\n"
    );
    directory.write("scripts/scenes/named.nomad",
        "params target:Scene\nassert game.isInScene\ntarget.z = 11\nobserveNamedSceneCreation 1\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory, NomadConfiguration::parse("[game]\ndebug = false\n"));
    auto& runtime = *host->getRuntime();
    auto* machine = host->getVirtualMachine();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    BOOST_TEST(runtime.getNativeFunction("game.createSceneByName") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("game.createSceneByNameThen") == nullptr);
    auto observed = std::vector<NomadInteger>{};
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeNamedSceneCreation",
        [machine, &observed](VirtualMachine* active) {
            BOOST_TEST(active == machine);
            observed.push_back(active->getIntegerParameter(0));
        },
        {defParameter("stage", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    const auto* named = runtime.getScriptFunction(runtime.getScriptFunctionId("game.createSceneByName"));
    BOOST_REQUIRE(named != nullptr);
    BOOST_TEST(runtime.getNativeFunction("game.createSceneByName") == nullptr);
    const auto* namedThen = runtime.getNativeFunction("game.createSceneByNameThen");
    BOOST_REQUIRE(namedThen != nullptr);
    BOOST_REQUIRE(namedThen->getParameters().size() == 2U);
    BOOST_TEST(namedThen->getParameters()[0].type == runtime.getStringType());
    BOOST_TEST(namedThen->getParameters()[1].type == runtime.getTypeByName("Scene.OnCreation"));
    runtime.initializeScripts();
    const generated::game::gameHub bindings(*machine);
    const generated::game::Scene_OnCreation empty(*machine);
    const auto reportsMissing = [](const NomadException& error) {
        return NomadStringView(error.what()).find("Scene initializer function 'missing.namedScene' not found or incompatible") !=
            NomadStringView::npos;
    };
    BOOST_CHECK_EXCEPTION(
        (void)bindings.invokeCreateSceneByName(*machine, "missing.namedScene"),
        NomadException,
        reportsMissing
    );
    BOOST_CHECK_EXCEPTION(
        (void)bindings.invokeCreateSceneByNameThen(*machine, "missing.namedScene", empty),
        NomadException,
        reportsMissing
    );
    std::vector<ScriptFunction*> functions;
    runtime.getScriptFunctions(functions);
    const auto privateFunction = std::ranges::find_if(functions, [](const auto* function) {
        return function->getQualifiedName() == "initializePrivateScene";
    });
    BOOST_REQUIRE(privateFunction != functions.end());
    const auto privateKey = runtime.getFunctionLookupKey((*privateFunction)->getId());
    BOOST_TEST(runtime.getScriptFunctionId("initializePrivateScene").isInvalid());
    BOOST_CHECK_THROW((void)bindings.invokeCreateSceneByName(*machine, "initializePrivateScene"), NomadException);
    const auto firstId = toNomadId(bindings.invokeCreateSceneByName(*machine, "scenes.named"));
    auto secondId = NOMAD_INVALID_ID;
    {
        VirtualMachine caller(&runtime);
        const Interpreter interpreter(caller);
        const auto arguments = std::vector<InterpreterValue>{
            makeBindingStringValue(*runtime.getStringType(), "captured post-create")
        };
        secondId = toNomadId(interpreter.runFunction(
            runtime.getScriptFunctionId("enqueueNamedScene"),
            arguments
        ).getValue().getIntegerValue());
    }

    const auto thirdId = toNomadId(bindings.invokeCreateSceneByName(*machine, privateKey));
    BOOST_TEST(firstId != secondId);
    BOOST_TEST(secondId != thirdId);
    BOOST_TEST(game.getSceneById(firstId) == nullptr);
    BOOST_TEST(game.getSceneById(secondId) == nullptr);
    BOOST_TEST(game.getSceneById(thirdId) == nullptr);
    BOOST_TEST(observed.empty());
    auto pollCount = 0;
    game.setExitHandler(
        [&host] { host->requestExit(); },
        [&host, &pollCount] { return host->pollExit() || ++pollCount > 32; }
    );
    BOOST_TEST(host->run() == 0);
    BOOST_TEST(observed == std::vector<NomadInteger>({1, 2, 4, 3}), boost::test_tools::per_element());
    BOOST_REQUIRE(game.getSceneById(firstId) != nullptr);
    BOOST_REQUIRE(game.getSceneById(secondId) != nullptr);
    BOOST_REQUIRE(game.getSceneById(thirdId) != nullptr);
    BOOST_TEST(game.getSceneById(firstId)->getName() == "scenes.named");
    BOOST_TEST(game.getSceneById(secondId)->getName() == "initializeNamedScene");
    BOOST_TEST(game.getSceneById(thirdId)->getName() == privateKey);
    BOOST_TEST(game.getSceneById(firstId)->getZ() == 11);
    BOOST_TEST(game.getSceneById(secondId)->getZ() == 22);
    BOOST_TEST(game.getSceneById(thirdId)->getZ() == 33);
    BOOST_TEST(game.getName() == "captured post-create");
    auto sceneCount = NomadIndex{0};
    game.forEachScene([&sceneCount](Scene*) { ++sceneCount; });
    BOOST_TEST(sceneCount == 3U);
    for (const auto* name : {"requiresArgument", "missingSceneArgument", "wrongSceneResult"}) {
        BOOST_CHECK_EXCEPTION(
            (void)bindings.invokeCreateSceneByName(*machine, name),
            NomadException,
            [](const NomadException& error) {
                return NomadStringView(error.what()).find("expected a void function taking one Scene argument") !=
                    NomadStringView::npos;
            }
        );
    }

    hub.shutdown();
    BOOST_CHECK_THROW((void)bindings.invokeCreateSceneByName(*machine, "scenes.named"), NomadException);
    BOOST_CHECK_THROW(
        (void)bindings.invokeCreateSceneByNameThen(*machine, "initializeNamedScene", empty),
        NomadException
    );
}

BOOST_AUTO_TEST_CASE(source_scene_query_uses_the_existing_game_context_without_retaining_the_caller) {
    const TestDirectory directory("nomad_source_scene_query");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "hub sceneQueryStartup\ninitial = game.isInScene\nend\n"
        "fun nestedSceneQuery\nreturn game.isInScene\nend\n"
        "fun querySceneContext\n"
        "assert !sceneQueryStartup.initial\nreturn nestedSceneQuery\nend\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto& runtime = *host->getRuntime();
    BOOST_TEST(runtime.getNativeFunction("game.isInScene") == nullptr);
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    const auto* query = runtime.getNativeFunction("game.isInScene");
    BOOST_REQUIRE(query != nullptr);
    BOOST_TEST(query->getParameters().empty());
    BOOST_TEST(query->getReturnType() == runtime.getBooleanType());
    runtime.initializeScripts();
    auto& machine = *host->getVirtualMachine();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    game.setVirtualMachine(machine);
    const generated::game::gameHub bindings(machine);
    const Interpreter interpreter(machine);
    const auto functionId = runtime.getScriptFunctionId("querySceneContext");
    BOOST_TEST(!interpreter.runFunction(functionId, {}).getValue().getBooleanValue());
    BOOST_TEST(!bindings.invokeIsInScene(machine));
    const auto arguments = std::vector<RuntimeValue>{};
    RuntimeValue result;
    {
        Scene scene(&game, 1);
        game.executeFunction(functionId, &scene, nullptr, arguments, result);
        BOOST_TEST(result.getBooleanValue());
        {
            VirtualMachine caller(&runtime);
            const Interpreter callerInterpreter(caller);
            InterpreterContext context(callerInterpreter);
            BOOST_REQUIRE(callerInterpreter.execute("game.isInScene", context));
            BOOST_TEST(context.getResult()->getValue().getBooleanValue());
        }

        BOOST_TEST(bindings.invokeIsInScene(machine));
        game.executeFunction(functionId, nullptr, nullptr, arguments, result);
        BOOST_TEST(!result.getBooleanValue());
        BOOST_TEST(!bindings.invokeIsInScene(machine));
        game.executeFunction(functionId, &scene, nullptr, arguments, result);
        BOOST_TEST(result.getBooleanValue());
    }

    BOOST_TEST(!bindings.invokeIsInScene(machine));
    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
    BOOST_CHECK_THROW((void)bindings.invokeIsInScene(machine), NomadException);
}

BOOST_AUTO_TEST_CASE(source_game_clear_color_preserves_packed_conversion_and_native_state) {
    const TestDirectory directory("nomad_source_game_clear_color");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "fun initializeClearColor\n"
        "game.clearColor = color.rgba 17 34 51 68\nreturn game.clearColor\nend\n"
        "hub clearColorStartup\ncolor = initializeClearColor\nend\n"
        "fun checkClearColorConversion\n"
        "assert clearColorStartup.color == 287454020\n"
        "snapshot = game.clearColor\n"
        "game.clearColor = -1\nassert game.clearColor == 4294967295\n"
        "assert snapshot == 287454020\n"
        "game.clearColor = 4294967296 + 287454020\n"
        "assert game.clearColor == 287454020\nend\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto& runtime = *host->getRuntime();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    const auto originalColor = game.getClearColor().rgba;
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    BOOST_TEST(game.getClearColor().rgba == originalColor);
    runtime.initializeScripts();
    BOOST_TEST(game.getClearColor().rgba == 0x11223344U);
    auto& machine = *host->getVirtualMachine();
    const Interpreter interpreter(machine);
    (void)interpreter.runFunction(runtime.getScriptFunctionId("checkClearColorConversion"), {});
    BOOST_TEST(game.getClearColor().rgba == 0x11223344U);

    game.setClearColor(Color{Rgba{0x89abcdef}});
    InterpreterContext context(interpreter);
    BOOST_REQUIRE(interpreter.execute("game.clearColor", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == NomadInteger{0x89abcdef});
    BOOST_REQUIRE(interpreter.execute("game.clearColor = color.rgba 1 2 3 4", context));
    BOOST_TEST(game.getClearColor().rgba == 0x01020304U);

    generated::game::gameHub bindings(machine);
    bindings.setClearColor(machine, NomadInteger{0x100000000} + NomadInteger{0x55667788});
    BOOST_TEST(game.getClearColor().rgba == 0x55667788U);
    BOOST_TEST(bindings.getClearColor(machine) == 0x55667788);
    bindings.setClearColor(machine, 0);
    BOOST_TEST(game.getClearColor().rgba == 0U);
    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
    BOOST_CHECK_THROW((void)bindings.getClearColor(machine), NomadException);
    BOOST_CHECK_THROW(bindings.setClearColor(machine, 0), NomadException);
}

BOOST_AUTO_TEST_CASE(source_debug_properties_preserve_lazy_persistence_and_native_state) {
    const TestDirectory directory("nomad_source_debug_settings");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "hub debugStartup\n"
        "consoleVisible = game.debug.console.visible\n"
        "consoleScale = game.debug.console.scale\n"
        "drawVisible = game.debug.draw\nend\n"
        "fun changeDebugSettings\n"
        "assert !debugStartup.consoleVisible\nassert debugStartup.consoleScale == 1.25\n"
        "assert !debugStartup.drawVisible\n"
        "assert game.debug.console.visible\nassert game.debug.console.scale == 1.75\n"
        "assert game.debug.draw\n"
        "game.debug.console.visible = false\ngame.debug.draw = false\n"
        "game.debug.console.scale = 0.1\n"
        "assert game.debug.console.scale > 0.7999999\nassert game.debug.console.scale < 0.8000001\n"
        "game.debug.console.scale = 3.0\nassert game.debug.console.scale == 2.0\nend\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory, NomadConfiguration::parse("[game]\ndebug = false\n"));
    auto& runtime = *host->getRuntime();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    BOOST_TEST(runtime.getHubId("game.debug").isInvalid());
    BOOST_TEST(runtime.getHubId("game.debug.console").isInvalid());
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    for (const auto* name : {"game.debug", "game.debug.console"}) {
        const auto* debugHub = runtime.getHub(runtime.getHubId(name));
        BOOST_REQUIRE(debugHub != nullptr);
        BOOST_TEST((debugHub->getMode() == HubMode::Closed));
    }

    BOOST_TEST(runtime.getHubId("game.debug.draw").isInvalid());
    runtime.initializeScripts();
    const auto identity = pathToUtf8(directory.getPath().filename());
    game.setOrganization(identity);
    game.setName(identity + "-state");
    const auto statePath = game.getStatePath();
    BOOST_REQUIRE(!statePath.empty());
    const auto stateDirectory = pathFromUtf8(statePath).parent_path();
    const auto organizationDirectory = stateDirectory.parent_path();
    BOOST_SCOPE_EXIT_ALL(&) {
        std::error_code error;
        std::filesystem::remove(stateDirectory / "debug.json", error);
        BOOST_CHECK_MESSAGE(!error, error.message());
        std::filesystem::remove(stateDirectory / "debug.json.tmp", error);
        BOOST_CHECK_MESSAGE(!error, error.message());
        std::filesystem::remove(stateDirectory, error);
        BOOST_CHECK_MESSAGE(!error, error.message());
        if (organizationDirectory.filename() == pathFromUtf8(identity)) {
            std::filesystem::remove(organizationDirectory, error);
            BOOST_CHECK_MESSAGE(!error, error.message());
        }
    };
    const auto settingsPath = pathToUtf8(stateDirectory / "debug.json");
    const boost::json::object originalSettings{
        {DEBUG_CONSOLE_VISIBLE_VARIABLE, true},
        {DEBUG_CONSOLE_SCALE_VARIABLE, 1.75},
        {DEBUG_DRAW_VISIBLE_VARIABLE, true}
    };
    BOOST_REQUIRE(writeJsonFile(settingsPath, originalSettings));
    BOOST_TEST(!game.isDebugConsoleVisible());
    BOOST_TEST(game.getDebugConsoleScale() == DEBUG_CONSOLE_DEFAULT_SCALE);
    BOOST_TEST(!game.isDebugDrawVisible());
    auto& machine = *host->getVirtualMachine();
    {
        VirtualMachine caller(&runtime);
        const Interpreter interpreter(caller);
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("game.debug.console.visible", context));
        BOOST_TEST(context.getResult()->getValue().getBooleanValue());
        BOOST_REQUIRE(interpreter.execute("game.debug.console.scale", context));
        BOOST_TEST(context.getResult()->getValue().getFloatValue() == 1.75);
        BOOST_REQUIRE(interpreter.execute("game.debug.draw", context));
        BOOST_TEST(context.getResult()->getValue().getBooleanValue());
    }

    BOOST_TEST(game.isDebugConsoleVisible());
    BOOST_TEST(game.isDebugDrawVisible());
    const Interpreter interpreter(machine);
    (void)interpreter.runFunction(runtime.getScriptFunctionId("changeDebugSettings"), {});
    BOOST_TEST(!game.isDebugConsoleVisible());
    BOOST_TEST(game.getDebugConsoleScale() == DEBUG_CONSOLE_MAXIMUM_SCALE);
    BOOST_TEST(!game.isDebugDrawVisible());
    const auto saved = readJsonFile(settingsPath);
    BOOST_REQUIRE(saved.has_value());
    BOOST_TEST(saved->size() == 3U);
    BOOST_TEST(!saved->at(DEBUG_CONSOLE_VISIBLE_VARIABLE).as_bool());
    BOOST_TEST(saved->at(DEBUG_CONSOLE_SCALE_VARIABLE).to_number<NomadFloat>() == DEBUG_CONSOLE_MAXIMUM_SCALE);
    BOOST_TEST(!saved->at(DEBUG_DRAW_VISIBLE_VARIABLE).as_bool());
    BOOST_TEST(!saved->contains("game.debug.draw"));
    generated::game::game_debug_consoleHub console(machine);
    console.setScale(machine, std::numeric_limits<NomadFloat>::quiet_NaN());
    BOOST_TEST(console.getScale(machine) == DEBUG_CONSOLE_MAXIMUM_SCALE);
    console.setScale(machine, std::numeric_limits<NomadFloat>::infinity());
    BOOST_TEST(console.getScale(machine) == DEBUG_CONSOLE_MAXIMUM_SCALE);
    generated::game::game_debugHub debug(machine);
    debug.setDraw(machine, true);
    BOOST_TEST(game.isDebugDrawVisible());
    BOOST_TEST(!game.isDebug());
    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
    BOOST_CHECK_THROW((void)console.getVisible(machine), NomadException);
    BOOST_CHECK_THROW(console.setScale(machine, 1.0), NomadException);
    BOOST_CHECK_THROW(debug.setDraw(machine, false), NomadException);
}

BOOST_AUTO_TEST_CASE(closed_debug_hubs_reject_extensions) {
    const TestDirectory directory("nomad_closed_debug_hubs");
    writeTextCatalogue(directory);
    const auto modules = resolveModules(getSdkDirectory() / "modules", {"game"});
    for (const auto* name : {"game.debug", "game.debug.console"}) {
        const auto configuration = NomadConfiguration::parse("[resources]\ndirectory = '.'\n");
        const auto host = ModuleHost::create(
            configuration,
            directory.getPath(),
            modules,
            {},
            ModuleMode::Analysis
        );
        const auto source = "open hub " + NomadString(name) + "\nextra = true\nend\n";
        const auto compilation = host->compileSources(
            SourceBatch{{{"extendDebug", {"extend-debug.nomad", source}}}, {}},
            CompilationTarget::Analysis
        );
        BOOST_TEST(!compilation.succeeded());
        const auto expected = "Cannot declare hub '" + NomadString(name) + "'";
        BOOST_TEST(std::ranges::any_of(compilation.diagnostics, [&](const auto& diagnostic) {
            return diagnostic.message.find(expected) != NomadString::npos;
        }));
    }
}

BOOST_AUTO_TEST_CASE(source_game_identity_properties_share_native_state_and_preserve_values) {
    const TestDirectory directory("nomad_source_game_identity");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "fun initializeIdentity\n"
        "game.name = \"Initialized\"\ngame.organization = \"Source organization\"\n"
        "return game.name\nend\n"
        "hub identityStartup\nname = initializeIdentity\norganization = game.organization\nend\n"
        "fun updateIdentity\n"
        "assert identityStartup.name == \"Initialized\"\n"
        "assert identityStartup.organization == \"Source organization\"\n"
        "savedName = game.name\nsavedOrganization = game.organization\n"
        "game.name = \"Compiled\"\ngame.organization = \"Compiled organization\"\n"
        "assert savedName == \"Initialized\"\nassert savedOrganization == \"Source organization\"\n"
        "assert game.name == \"Compiled\"\nassert game.organization == \"Compiled organization\"\nend\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto& runtime = *host->getRuntime();
    auto& hub = generated::game::GameHubInstance<Game>::getInstance(runtime);
    auto& game = hub.getNative();
    const auto compilation = host->compileProject();
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    BOOST_TEST(game.getName().empty());
    BOOST_TEST(game.getOrganization().empty());
    runtime.initializeScripts();
    BOOST_TEST(game.getName() == "Initialized");
    BOOST_TEST(game.getOrganization() == "Source organization");
    auto& machine = *host->getVirtualMachine();
    const Interpreter interpreter(machine);
    (void)interpreter.runFunction(runtime.getScriptFunctionId("updateIdentity"), {});
    BOOST_TEST(game.getName() == "Compiled");
    BOOST_TEST(game.getOrganization() == "Compiled organization");

    game.setName("Native");
    game.setOrganization("Native organization");
    InterpreterContext context(interpreter);
    BOOST_REQUIRE(interpreter.execute("game.name", context));
    BOOST_TEST(context.getResult()->getValue().getStringValue() == "Native");
    BOOST_REQUIRE(interpreter.execute("game.organization", context));
    BOOST_TEST(context.getResult()->getValue().getStringValue() == "Native organization");
    BOOST_REQUIRE(interpreter.execute("game.name = \"\"", context));
    BOOST_REQUIRE(interpreter.execute("game.organization = \"\"", context));
    BOOST_TEST(game.getName().empty());
    BOOST_TEST(game.getOrganization().empty());

    generated::game::gameHub bindings(machine);
    const auto embeddedName = NomadString("native\0name", 11);
    const auto embeddedOrganization = NomadString("native\0organization", 19);
    bindings.setName(machine, embeddedName);
    bindings.setOrganization(machine, embeddedOrganization);
    BOOST_TEST(game.getName() == embeddedName);
    BOOST_TEST(game.getOrganization() == embeddedOrganization);
    BOOST_TEST(bindings.getName(machine) == embeddedName);
    BOOST_TEST(bindings.getOrganization(machine) == embeddedOrganization);
    host->requestExit();
    BOOST_TEST(host->pollExit());
    hub.shutdown();
    BOOST_CHECK_THROW((void)bindings.getName(machine), NomadException);
    BOOST_CHECK_THROW(bindings.setOrganization(machine, "Unavailable"), NomadException);
}

BOOST_AUTO_TEST_CASE(game_borrows_the_host_machine_without_owning_its_lifetime) {
    TestDirectory directory("nomad_game_host_machine");
    GameOptions options = makeOptions(directory);
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto compiler = runtime.createCompiler();
    auto game = Game::createHeadless(&runtime, options);
    BOOST_CHECK_THROW((void)game->getInterpreter(), GameException);
    BOOST_CHECK_THROW((void)game->getVirtualMachine(), GameException);
    const auto otherRuntimeOwner = Runtime::create();
    auto& otherRuntime = *otherRuntimeOwner;
    VirtualMachine otherMachine(&otherRuntime);
    BOOST_CHECK_THROW(game->setVirtualMachine(otherMachine), GameException);
    game->setVirtualMachine(machine);
    BOOST_TEST(&game->getVirtualMachine() == &machine);
    BOOST_CHECK_NO_THROW(game->setVirtualMachine(machine));
    const auto compiled = compileSources(SourceBatch{{{"answer", {"answer.nomad", "return 42\n"}}}, {}}, *compiler);
    BOOST_REQUIRE(compiled.succeeded());
    game.reset();
    runtime.initializeScripts();
    RuntimeValue result;
    machine.executeFunction(runtime.getScriptFunctionId("answer"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(game_attaches_the_host_machine_before_initializers_and_uses_it_for_entry) {
    TestDirectory directory("nomad_game_host_machine_phases");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "hub startup\nready = observeGameMachine\nend\n"
        "assert startup.ready\nassert observeGameMachine\nsystem.exit\n"
    );
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto* machine = host->getVirtualMachine();
    BOOST_REQUIRE(machine != nullptr);
    auto* runtime = host->getRuntime();
    RuntimeValue window;
    runtime->getConstantValue(runtime->getConstantId("game.window"), window);
    auto& game = window.asObject<WindowObject>()->getGame();
    BOOST_CHECK_THROW((void)game.getInterpreter(), GameException);
    auto observed = 0;
    BOOST_REQUIRE(runtime->registerNativeFunction(
        "observeGameMachine",
        [&game, machine, &observed](VirtualMachine* active) {
            BOOST_TEST(&game.getInterpreter().getVirtualMachine() == machine);
            if (++observed == 2) {
                BOOST_TEST(active == machine);
            }

            active->setBooleanResult(true);
        },
        {},
        runtime->getBooleanType(),
        ""
    ).isValid());
    BOOST_REQUIRE(host->compileProject().succeeded());
    BOOST_TEST(observed == 0);
    BOOST_CHECK_THROW((void)game.getVirtualMachine(), GameException);
    BOOST_TEST(host->run() == 0);
    BOOST_TEST(observed == 2);
}

BOOST_AUTO_TEST_CASE(analysis_configures_the_game_api_without_an_application_machine) {
    TestDirectory directory("nomad_game_analysis_without_machine");
    auto configuration = NomadConfiguration::parse(
        "[text]\ndirectories = []\n[audio]\ndirectories = []\n[sprites]\ndirectories = []\n"
    );
    auto host = ModuleHost::create(configuration, directory.getPath(),
        resolveModules(getSdkDirectory() / "modules", {"game"}), {}, ModuleMode::Analysis);
    BOOST_TEST(host->getVirtualMachine() == nullptr);
    auto* runtime = host->getRuntime();
    RuntimeValue window;
    runtime->getConstantValue(runtime->getConstantId("game.window"), window);
    auto& game = window.asObject<WindowObject>()->getGame();
    const auto compiled = host->compileSources(SourceBatch{{{"main", {"main.nomad",
        "assert game.window.width > 0\nreturn new RectangleF\n"}}}, {}}, CompilationTarget::Analysis);
    BOOST_REQUIRE(compiled.succeeded());
    BOOST_CHECK_THROW((void)game.getInterpreter(), GameException);
    BOOST_CHECK_THROW((void)host->run(), ModuleException);
}

BOOST_AUTO_TEST_CASE(debug_startup_preserves_log_levels_without_the_log_module) {
    TestDirectory directory("nomad_game_independent_log_level");
    writeTextCatalogue(directory);
    auto& logger = log::getLogger();
    const auto previousLevel = logger.getLogLevel();

    for (const auto headless : {false, true}) {
        for (const auto debug : {false, true}) {
            for (const auto level : {LogLevel::Info, LogLevel::Warning}) {
                selectDummyDrivers();
                logger.setLogLevel(level);
                auto options = makeOptions(directory);
                options.debug = debug;
                const auto runtimeOwner = Runtime::create();
                auto& runtime = *runtimeOwner;
                auto game = Game::createForRuntime(&runtime, options, headless);

                if (!headless) {
                    BOOST_REQUIRE_EQUAL(SDL_GetCurrentVideoDriver(), "dummy");
                }
                BOOST_TEST(game->isDebug() == debug);
                BOOST_TEST((logger.getLogLevel() == level));
            }
        }
    }

    logger.setLogLevel(previousLevel);
}

BOOST_AUTO_TEST_CASE(debug_startup_preserves_default_and_explicit_log_levels_in_either_module_order) {
    TestDirectory directory("nomad_game_log_level");
    writeTextCatalogue(directory);
    auto& logger = log::getLogger();
    const auto previousLevel = logger.getLogLevel();
    const auto previousDeliveryMode = logger.getDeliveryMode();
    for (const auto explicitLevel : {false, true}) {
        auto configuration = NomadConfiguration::parse(
            "[game]\ndebug = true\n[resources]\ndirectory = '.'\n"
            "[log]\nsinks = []\n"
        );
        if (explicitLevel) {
            configuration.setString("log.level", "warning");
        }
        const auto expectedLevel = explicitLevel ? LogLevel::Warning : LogLevel::Info;
        for (const auto& names : {
            std::vector<NomadString>{"log", "game"}, std::vector<NomadString>{"game", "log"}
        }) {
            selectDummyDrivers();
            const auto host = ModuleHost::create(
                configuration, directory.getPath(), resolveModules(getSdkDirectory() / "modules", names),
                {}, ModuleMode::Application
            );
            BOOST_REQUIRE_EQUAL(SDL_GetCurrentVideoDriver(), "dummy");
            BOOST_TEST((logger.getLogLevel() == expectedLevel));
        }
    }
    logger.setLogLevel(previousLevel);
    logger.setDeliveryMode(previousDeliveryMode);
}

BOOST_AUTO_TEST_CASE(displays_the_configured_splash_at_the_configured_resolution)
{
    TestDirectory directory("nomad_game_startup_splash");
    writeTextCatalogue(directory);
    writePng(directory, "splash.png");
    directory.write("scripts/main.nomad",
        "assert game.window.resolution.width == 1280\nassert game.window.resolution.height == 720\n"
        "assert game.window.width == 1600\nassert game.window.height == 900\nsystem.exit\n");
    selectDummyDrivers();

    const auto configuration = NomadConfiguration::parse(
        "[window]\ntitle = 'Configured title'\nresolution = [1280, 720]\n"
        "size = [1600, 900]\nsplash-image = 'splash.png'\n"
    );
    const auto host = createGameHost(directory, configuration);
    BOOST_REQUIRE(host->compileProject().succeeded());
    BOOST_TEST(host->run() == 0);
}

BOOST_AUTO_TEST_CASE(uses_resolution_as_window_size_when_size_is_unconfigured)
{
    TestDirectory directory("nomad_game_startup_resolution_size");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "assert game.window.resolution.width == 1024\nassert game.window.resolution.height == 576\n"
        "assert game.window.width == 1024\nassert game.window.height == 576\nsystem.exit\n");
    selectDummyDrivers();

    const auto host = createGameHost(directory, NomadConfiguration::parse("[window]\nresolution = [1024, 576]\n"));
    BOOST_REQUIRE(host->compileProject().succeeded());
    BOOST_TEST(host->run() == 0);
}

BOOST_AUTO_TEST_CASE(prepares_sprites_before_direct_entry_execution)
{
    TestDirectory directory("nomad_game_startup_sprites");
    writeTextCatalogue(directory);
    writePng(directory, "sprites/player.png");
    directory.write("scripts/main.nomad", "game.name = \"Initialized\"\n");
    selectDummyDrivers();

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createPreparedGame(machine, makeOptions(directory));

    const auto* sprite = game->getResources()->getSprites()->getSpriteByName("sprites.player");
    BOOST_REQUIRE(sprite != nullptr);
    runtime.initializeScripts();
    game->executeEntry();
    BOOST_TEST(game->getName() == "Initialized");
}

BOOST_AUTO_TEST_CASE(loads_compiled_sprite_catalog_instead_of_raw_pngs)
{
    TestDirectory directory("nomad_game_startup_compiled_sprites");
    writeTextCatalogue(directory);
    writePng(directory, "sprites/core.png");
    const auto sources = discoverSpriteSources(directory.getPath(), {"sprites"}, true);
    const auto groups = packSpriteGroups(sources, 64, 1);
    writeSpriteCatalog(directory.getPath() / "sprites", groups);
    writePng(directory, "sprites/ignored.png");
    writePng(directory, "mod/sprites/community.png");
    directory.write("scripts/main.nomad", "game.name = \"Compiled sprites\"\n");
    selectDummyDrivers();

    auto options = makeOptions(directory);
    options.sprites.directories = std::vector<NomadPath>{"sprites", "mod/sprites"};
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createPreparedGame(machine, options);

    BOOST_TEST(game->getResources()->getSprites()->getSpriteByName("sprites.core") != nullptr);
    BOOST_TEST(game->getResources()->getSprites()->getSpriteByName("sprites.ignored") == nullptr);
    BOOST_TEST(
        game->getResources()->getSprites()->getSpriteByName("mod.sprites.community") != nullptr
    );
    runtime.initializeScripts();
    game->executeEntry();
    BOOST_TEST(game->getName() == "Compiled sprites");
}

BOOST_AUTO_TEST_CASE(compilation_failure_does_not_load_or_publish_sprites)
{
    TestDirectory directory("nomad_game_startup_script_failure");
    writeTextCatalogue(directory);
    writePng(directory, "sprites/player.png");
    directory.write("scripts/main.nomad", "this is not valid Nomad code\n");
    selectDummyDrivers();

    const auto host = createGameHost(directory);
    const auto result = host->compileProject();
    BOOST_TEST(!result.succeeded());
    BOOST_TEST(!result.diagnostics.empty());
    RuntimeValue window;
    host->getRuntime()->getConstantValue(host->getRuntime()->getConstantId("game.window"), window);
    auto& game = window.asObject<WindowObject>()->getGame();
    BOOST_TEST(game.getResources()->getSprites()->getSpriteCount() == 0U);
    BOOST_TEST(game.getResources()->getTextures()->getTextureCount() == 0U);
    BOOST_CHECK_THROW((void)host->run(), ModuleException);
}

BOOST_AUTO_TEST_CASE(publishes_source_sprites_after_compilation_and_before_application_initializers)
{
    TestDirectory directory("nomad_source_sprite_publication");
    writeTextCatalogue(directory);
    writePng(directory, "sprites/first.png");
    writePng(directory, "sprites/second.png");
    directory.write("scripts/main.nomad",
        "hub publicationState\nready = markSpriteApplicationInitialization\nend\nsystem.exit\n");
    selectDummyDrivers();
    const auto host = createGameHost(directory);
    auto& runtime = *host->getRuntime();
    auto& game = generated::game::GameHubInstance<Game>::getInstance(runtime).getNative();
    auto* resources = game.getResources();
    const auto mainThread = std::this_thread::get_id();
    auto compilationFinished = false;
    auto applicationInitialized = false;
    auto constructions = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeSpritePublication",
        [&](VirtualMachine* active) {
            ++constructions;
            BOOST_TEST(active == host->getVirtualMachine());
            BOOST_TEST(std::this_thread::get_id() == mainThread);
            BOOST_TEST(compilationFinished);
            BOOST_TEST(!applicationInitialized);
            BOOST_TEST(resources->getSprites()->getSpriteCount() == 0U);
            BOOST_TEST(resources->getTextures()->getTextureCount() == 0U);
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "markSpriteApplicationInitialization",
        [&] {
            applicationInitialized = true;
            BOOST_TEST(resources->getSprites()->getSpriteCount() == 2U);
            BOOST_TEST(resources->getTextures()->getTextureCount() == 1U);

            return true;
        },
        {},
        ""
    ).isValid());
    auto sources = loadSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"},
        SourceRoot{directory.getPath() / "scripts"}
    });
    const auto sprite = std::ranges::find(sources.sources, "$game.sprite", &ScriptSource::scriptName);
    BOOST_REQUIRE(sprite != sources.sources.end());
    const auto body = sprite->source.text.find("        this.name = name");
    BOOST_REQUIRE(body != NomadString::npos);
    sprite->source.text.insert(body, "        observeSpritePublication\n");
    const auto result = host->compileSources(sources);
    compilationFinished = true;
    BOOST_REQUIRE_MESSAGE(
        result.succeeded(),
        (result.diagnostics.empty() ? "" : formatDiagnostic(result.diagnostics.front()))
    );
    BOOST_TEST(constructions == 0);
    BOOST_TEST(!applicationInitialized);
    BOOST_TEST(resources->getSprites()->getSpriteCount() == 0U);
    BOOST_TEST(host->run() == 0);
    BOOST_TEST(constructions == 2);
    BOOST_TEST(applicationInitialized);
    BOOST_TEST(resources->getSprites()->getSpriteCount() == 2U);
}

BOOST_AUTO_TEST_CASE(reports_sprite_failure_after_successful_script_compilation)
{
    TestDirectory directory("nomad_game_startup_sprite_failure");
    writeTextCatalogue(directory);
    directory.write("sprites/player.png", "not a PNG");
    directory.write("scripts/main.nomad", "print \"compiled\"\n");
    selectDummyDrivers();

    const auto host = createGameHost(directory);
    BOOST_REQUIRE(host->compileProject().succeeded());
    BOOST_CHECK_EXCEPTION(
        (void)host->run(),
        ModuleException,
        [](const ModuleException& error) {
            return NomadString(error.what()).find("Failed to load image for sprite") != NomadString::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(compilation_errors_are_reported_before_sprite_loading)
{
    TestDirectory directory("nomad_game_startup_combined_failure");
    writeTextCatalogue(directory);
    directory.write("sprites/player.png", "not a PNG");
    directory.write("scripts/main.nomad", "this is not valid Nomad code\n");
    selectDummyDrivers();

    const auto host = createGameHost(directory);
    const auto compilation = host->compileProject();
    BOOST_TEST(!compilation.succeeded());
    BOOST_TEST(!compilation.diagnostics.empty());
    BOOST_CHECK_EXCEPTION(
        (void)host->run(),
        ModuleException,
        [](const ModuleException& error) {
            return NomadStringView(error.what()).find("after script compilation failed") != NomadStringView::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(executes_an_explicitly_configured_init_entry)
{
    TestDirectory directory("nomad_game_startup_custom_entry");
    writeTextCatalogue(directory);
    directory.write("scripts/init.nomad", "game.name = \"Custom entry\"\nassert game.name == \"Custom entry\"\nsystem.exit\n");
    directory.write("scripts/main.nomad", "assert false\n");
    selectDummyDrivers();

    const auto host = createGameHost(directory, NomadConfiguration::parse("[game]\nentry = 'init'\n"));
    BOOST_REQUIRE(host->compileProject().succeeded());
    BOOST_TEST(host->run() == 0);
}

BOOST_AUTO_TEST_CASE(host_initializes_hub_values_before_the_game_entry)
{
    TestDirectory directory("nomad_game_startup_hubs");
    writeTextCatalogue(directory);
    directory.write("scripts/main.nomad",
        "fun initialTitle\nreturn \"Initialized\"\nend\n"
        "hub startup\ntitle = initialTitle\nend\n"
        "assert startup.title == \"Initialized\"\ngame.name = startup.title\n"
        "assert game.name == \"Initialized\"\nsystem.exit\n");
    selectDummyDrivers();

    const auto host = createGameHost(directory);
    BOOST_REQUIRE(host->compileProject().succeeded());
    BOOST_TEST(host->run() == 0);
}

BOOST_AUTO_TEST_SUITE_END()
