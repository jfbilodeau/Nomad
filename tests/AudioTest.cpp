// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/EntityObject.hpp>
#include <nomad/game/Game.hpp>
#include <nomad/game/GameBindings.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/game/resource/Audio.hpp>
#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/ResourceManager.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/log/Logger.hpp>
#include <nomad/log/MemorySink.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Reference.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/ModuleHost.hpp>
#include <nomad/system/Path.hpp>
#include <nomad/system/ProjectSession.hpp>
#include <nomad/system/SystemFunctions.hpp>

#include <TestDirectory.hpp>
#include <TestSystemFunctions.hpp>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

using namespace nomad;
using namespace nomad::test;

namespace {

void appendLittleEndian(std::string& data, const std::uint32_t value, const std::size_t size) {
    for (std::size_t index = 0; index < size; ++index) {
        data.push_back(static_cast<char>((value >> (index * 8)) & 0xff));
    }
}

std::string makeWaveFile() {
    constexpr std::uint32_t sampleRate = 8000;
    constexpr std::uint32_t sampleCount = 800;
    std::string data;
    data.reserve(44 + sampleCount);
    data += "RIFF";
    appendLittleEndian(data, 36 + sampleCount, 4);
    data += "WAVEfmt ";
    appendLittleEndian(data, 16, 4);
    appendLittleEndian(data, 1, 2);
    appendLittleEndian(data, 1, 2);
    appendLittleEndian(data, sampleRate, 4);
    appendLittleEndian(data, sampleRate, 4);
    appendLittleEndian(data, 1, 2);
    appendLittleEndian(data, 8, 2);
    data += "data";
    appendLittleEndian(data, sampleCount, 4);
    data.append(sampleCount, static_cast<char>(128));
    return data;
}

std::unique_ptr<Game> createHeadlessGame(Runtime& runtime, const TestDirectory& directory) {
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    return Game::createHeadless(&runtime, std::move(options));
}

Game* createAudioGame(VirtualMachine& machine, GameOptions options) {
    auto& runtime = *machine.getRuntime();
    compileSystemFunctions(runtime);
    auto& hub = generated::game::GameHubInstance<Game>::registerInstance(runtime, [&] {
        return Game::createForRuntime(&runtime, options, false);
    });
    auto* game = &hub.getNative();
    const std::vector<NomadPath> paths{pathFromUtf8(options.resourcePath) / "scripts"};
    auto compiler = runtime.createCompiler();
    compiler->registerSourceRoots(std::vector{
        SourceRoot{getSdkDirectory() / "modules" / "game" / "scripts", "game"}
    });
    compiler->registerPhaseHook([](CompilerContext* context, const CompilationPhase phase) {
        if (phase == CompilationPhase::Parse && !context->hasError()) {
            generated::game::bindAudioMembers<AudioObject>(*context->getRuntime());
        }
    });
    const auto result = compileSources(loadSourcePaths(paths), *compiler);
    if (!result.succeeded()) {
        NomadString message = "Failed to compile audio test scripts";
        for (const auto& diagnostic : result.diagnostics) {
            message += "\n" + formatDiagnostic(diagnostic);
        }

        throw GameException(message);
    }

    bindGameTypes(runtime);
    game->setVirtualMachine(machine);
    game->loadSprites();
    runtime.initializeScripts();
    game->executeEntry();
    game->onEntryExecuted();
    return game;
}

template<typename Predicate>
bool waitForAudioCallback(AudioManager* audio, Predicate&& predicate) {
    constexpr auto timeoutMilliseconds = 1000U;
    constexpr auto pollMilliseconds = 10U;

    for (auto elapsed = 0U; elapsed < timeoutMilliseconds; elapsed += pollMilliseconds) {
        SDL_Delay(pollMilliseconds);
        audio->processCallbacks();

        if (predicate()) {
            return true;
        }
    }

    return false;
}

class ScopedLogCapture final {
public:
    ScopedLogCapture() {
        m_sinkId = log::createMemorySink();
    }

    ScopedLogCapture(const ScopedLogCapture&) = delete;
    ScopedLogCapture& operator=(const ScopedLogCapture&) = delete;

    ~ScopedLogCapture() {
        log::removeSink(m_sinkId);
    }

    [[nodiscard]] const std::vector<LogEntry>& getEntries() const {
        return static_cast<MemorySink*>(log::getSink(m_sinkId))->getEntries();
    }

private:
    LogSinkId m_sinkId;
};

class AudioDriverHintReset final {
public:
    AudioDriverHintReset() = default;
    AudioDriverHintReset(const AudioDriverHintReset&) = delete;
    AudioDriverHintReset& operator=(const AudioDriverHintReset&) = delete;

    ~AudioDriverHintReset() {
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    }
};

} // namespace

BOOST_AUTO_TEST_SUITE(audio)

BOOST_AUTO_TEST_CASE(game_startup_preloads_configured_audio_roots)
{
    TestDirectory directory("nomad_audio_game_preload");
    directory.write("sounds/hit.wav", makeWaveFile());
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write("scripts/main.nomad", "");
    std::filesystem::create_directories(directory.getPath() / "mods");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");

    GameOptions options;
    options.resourcePath = directory.getPath().string();
    options.audio.directories = std::vector<NomadPath>{"sounds"};
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createAudioGame(machine, std::move(options));
    auto* audio = game->getResources()->getAudio();

    BOOST_REQUIRE(audio->isAvailable());
    BOOST_TEST(audio->getResourceCount() == 1U);
    BOOST_TEST(audio->getResourceByName("sounds.hit") != nullptr);
}

BOOST_AUTO_TEST_CASE(game_scripts_control_preloaded_audio_instances)
{
    TestDirectory directory("nomad_audio_script_api");
    directory.write("audio/hit.wav", makeWaveFile());
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write(
        "scripts/main.nomad",
        "fun audioFinished\n"
        " game.volume = 0.7\n"
        "end\n"
        "fun adjust sound:Audio\n"
        " sound.volume = (toFloat \"a\".length) / 4.0\n"
        "end\n"
        "sound = game.loadAudio \"audio.hit\"\n"
        "alias = sound\n"
        "game.volume = 0.8\n"
        "game.audio.volume = 0.5\n"
        "adjust sound\n"
        "assert alias.volume == 0.25\n"
        "sound.play\n"
        "assert !sound.looping\n"
        "sound.playLoop\n"
        "sound.playOnceThen audioFinished\n"
        "sound.pause\n"
        "sound.resume\n"
        "game.audio.pauseAll\n"
        "game.audio.resumeAll\n"
        "game.audio.stopAll\n"
        "assert sound.volume == 0.25\n"
        "assert !sound.playing\n"
        "assert !sound.paused\n"
    );
    std::filesystem::create_directories(directory.getPath() / "mods");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");

    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createAudioGame(machine, std::move(options));
    auto* audio = game->getResources()->getAudio();
    const auto* audioType = game->getRuntime()->getTypeByName("Audio");

    BOOST_REQUIRE(audioType != nullptr);
    BOOST_TEST(dynamic_cast<const AudioType*>(audioType) != nullptr);
    BOOST_TEST(audioType->asClassType()->getConstructors().empty());
    BOOST_TEST(
        audioType->getDocumentation() ==
        "A sound effect that can be played, paused, resumed, stopped, looped, and adjusted independently."
    );
    BOOST_TEST(audio->getMasterVolume() == 0.8, boost::test_tools::tolerance(0.001));
    BOOST_TEST(audio->getVolume() == 0.5, boost::test_tools::tolerance(0.001));
    BOOST_TEST(audio->getAudioObjectCount() == 0U);
}

BOOST_AUTO_TEST_CASE(source_sound_effect_controls_operate_on_existing_tracks_and_survive_caller_teardown) {
    const TestDirectory directory("nomad_source_sound_effect_controls");
    directory.write("audio/hit.wav", makeWaveFile());
    directory.write("music/theme.wav", makeWaveFile());
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write("scripts/main.nomad",
        "fun verifyCompiledAudioControls\n"
        "first = game.loadAudio \"audio.hit\"\nsecond = game.loadAudio \"audio.hit\"\n"
        "first.playLoop\nsecond.playLoop\ngame.music.play \"music.theme\"\n"
        "game.audio.pauseAll\nassert first.paused\nassert second.paused\n"
        "assert game.music.playing\nassert !game.music.paused\n"
        "game.audio.resumeAll\nassert first.playing\nassert second.playing\n"
        "assert !first.paused\nassert !second.paused\n"
        "game.audio.stopAll\nassert !first.playing\nassert !second.playing\n"
        "assert !first.paused\nassert !second.paused\n"
        "assert game.music.playing\nassert !game.music.paused\ngame.music.stop\n"
        "return true\nend\n"
        "hub audioControlsStartup\nready = verifyCompiledAudioControls\nend\n"
        "assert audioControlsStartup.ready\n"
    );
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto* game = createAudioGame(machine, std::move(options));
    auto* audio = game->getResources()->getAudio();
    const auto first = AudioObjectRef::adopt(audio->createAudioObject("audio.hit"));
    const auto second = AudioObjectRef::adopt(audio->createAudioObject("audio.hit"));
    BOOST_REQUIRE(first != nullptr);
    BOOST_REQUIRE(second != nullptr);
    first->playLoop();
    second->playLoop();
    {
        VirtualMachine caller(&runtime);
        const Interpreter interpreter(caller);
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("game.audio.pauseAll", context));
        BOOST_TEST(first->isPaused());
        BOOST_TEST(second->isPaused());
        BOOST_REQUIRE(interpreter.execute("game.audio.resumeAll", context));
        BOOST_TEST(!first->isPaused());
        BOOST_TEST(!second->isPaused());
    }

    const generated::game::game_audioHub bindings(machine);
    bindings.invokePauseAll(machine);
    BOOST_TEST(first->isPaused());
    BOOST_TEST(second->isPaused());
    bindings.invokeResumeAll(machine);
    BOOST_TEST(first->isPlaying());
    BOOST_TEST(second->isPlaying());
    bindings.invokeStopAll(machine);
    BOOST_TEST(!first->isPlaying());
    BOOST_TEST(!second->isPlaying());
    BOOST_TEST(!first->isPaused());
    BOOST_TEST(!second->isPaused());
    generated::game::GameHubInstance<Game>::getInstance(runtime).shutdown();
    BOOST_CHECK_THROW(bindings.invokePauseAll(machine), NomadException);
    BOOST_CHECK_THROW(bindings.invokeResumeAll(machine), NomadException);
    BOOST_CHECK_THROW(bindings.invokeStopAll(machine), NomadException);
}

BOOST_AUTO_TEST_CASE(source_game_volume_shares_native_state_and_preserves_clamping) {
    const TestDirectory directory("nomad_source_game_volume");
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write("scripts/main.nomad",
        "hub volumeTest\ninitial = game.volume\nend\n"
        "assert volumeTest.initial == 1.0\n"
        "game.volume = -0.5\nassert game.volume == 0.0\n"
        "game.volume = 1.5\nassert game.volume == 1.0\n"
    );
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    options.audio.directories = std::vector<NomadPath>{};
    options.sprites.directories = std::vector<NomadPath>{};
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto* game = createAudioGame(machine, std::move(options));
    auto* audio = game->getResources()->getAudio();
    BOOST_TEST(audio->getMasterVolume() == 1.0);

    const Interpreter interpreter(machine);
    InterpreterContext context(interpreter);
    audio->setMasterVolume(0.375);
    BOOST_REQUIRE(interpreter.execute("game.volume", context));
    BOOST_TEST(context.getResult()->getValue().getFloatValue() == 0.375);
    BOOST_REQUIRE(interpreter.execute("game.volume = 0.625", context));
    BOOST_TEST(audio->getMasterVolume() == 0.625);
    BOOST_REQUIRE(interpreter.execute("game.volume", context));
    BOOST_TEST(context.getResult()->getValue().getFloatValue() == 0.625);

    generated::game::GameHubInstance<Game>::getInstance(runtime).shutdown();
    BOOST_TEST(!interpreter.execute("game.volume", context));
    BOOST_REQUIRE(context.getFirstError().has_value());
}

BOOST_AUTO_TEST_CASE(source_sound_effect_settings_share_existing_manager_without_retaining_the_caller) {
    const TestDirectory directory("nomad_source_sound_effect_settings");
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write("scripts/main.nomad",
        "hub soundSettingsStartup\n"
        "volume = game.audio.volume\nautomaticPause = game.audio.pauseAutomatically\nend\n"
        "assert soundSettingsStartup.volume == 1.0\nassert soundSettingsStartup.automaticPause\n"
        "game.audio.volume = -0.5\nassert game.audio.volume == 0.0\n"
        "game.audio.volume = 1.5\nassert game.audio.volume == 1.0\n"
        "game.audio.volume = 0.25\ngame.audio.pauseAutomatically = false\n"
        "assert !game.audio.pauseAutomatically\n"
    );
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    options.audio.directories = std::vector<NomadPath>{};
    options.sprites.directories = std::vector<NomadPath>{};
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto* game = createAudioGame(machine, std::move(options));
    auto* audio = game->getResources()->getAudio();
    BOOST_TEST(audio->getVolume() == 0.25);
    BOOST_TEST(!audio->getAudioPauseAutomatically());
    audio->setVolume(0.375);
    audio->setAudioPauseAutomatically(true);
    {
        VirtualMachine caller(&runtime);
        const Interpreter interpreter(caller);
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("game.audio.volume", context));
        BOOST_TEST(context.getResult()->getValue().getFloatValue() == 0.375);
        BOOST_REQUIRE(interpreter.execute("game.audio.pauseAutomatically", context));
        BOOST_TEST(context.getResult()->getValue().getBooleanValue());
        BOOST_REQUIRE(interpreter.execute("game.audio.volume = 0.625", context));
        BOOST_REQUIRE(interpreter.execute("game.audio.pauseAutomatically = false", context));
    }

    BOOST_TEST(audio->getVolume() == 0.625);
    BOOST_TEST(!audio->getAudioPauseAutomatically());
    BOOST_TEST(audio->getMasterVolume() == 1.0);
    BOOST_TEST(audio->getMusicVolume() == 1.0);
    BOOST_TEST(audio->getMusicPauseAutomatically());
    generated::game::game_audioHub bindings(machine);
    BOOST_TEST(bindings.getVolume(machine) == 0.625);
    BOOST_TEST(!bindings.getPauseAutomatically(machine));
    generated::game::GameHubInstance<Game>::getInstance(runtime).shutdown();
    BOOST_CHECK_THROW((void)bindings.getVolume(machine), NomadException);
    BOOST_CHECK_THROW(bindings.setPauseAutomatically(machine, true), NomadException);
}

BOOST_AUTO_TEST_CASE(generated_audio_completion_retains_closures_without_the_caller_machine) {
    const TestDirectory directory("nomad_audio_generated_completion");
    directory.write("audio/hit.wav", makeWaveFile());
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write("scripts/main.nomad",
        "fun audioCompleted\nobserveAudioCompletion\nend\n"
        "fun loadAudioReference\nreturn game.loadAudio \"audio.hit\"\nend\n"
    );
    std::filesystem::create_directories(directory.getPath() / "mods");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto completed = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeAudioCompletion",
        [&machine, &completed](VirtualMachine* active) {
            BOOST_TEST(active == &machine);
            ++completed;
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    auto* game = createAudioGame(machine, std::move(options));
    auto* audio = game->getResources()->getAudio();
    const Interpreter interpreter(machine);
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("loadAudioReference"), {});
    auto* object = dynamic_cast<AudioObject*>(value.getValue().getObjectValue());
    BOOST_REQUIRE(object != nullptr);
    generated::game::Audio sound(machine, object);
    const auto* method = runtime.getTypeByName("Audio")->asClassType()->getMethod("playOnceThen");
    BOOST_REQUIRE(method != nullptr);
    BOOST_TEST(method->getParameters()[0].type == runtime.getTypeByName("AudioCompletion"));
    BOOST_TEST(method->getDoc() ==
        "Plays the sound effect once and invokes the callback when it finishes naturally.");
    const auto callbackId = runtime.getScriptFunctionId("audioCompleted");
    {
        VirtualMachine caller(&runtime);
        const generated::game::AudioCompletion callback(caller, caller.createClosure(&runtime, callbackId));
        sound.invokePlayOnceThen(caller, callback);
    }

    BOOST_REQUIRE(waitForAudioCallback(audio, [&completed] { return completed == 1; }));
    audio->processCallbacks();
    BOOST_TEST(completed == 1);
    const generated::game::AudioCompletion callback(machine, machine.createClosure(&runtime, callbackId));
    const auto referencesBefore = callback.getClosure()->getReferenceCount();
    sound.invokePlayOnceThen(machine, callback);
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore + 1);
    sound.invokeStop(machine);
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore);
    SDL_Delay(150);
    audio->processCallbacks();
    BOOST_TEST(completed == 1);
    sound.invokePlayOnceThen(machine, callback);
    sound.invokePlay(machine);
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore);
    SDL_Delay(150);
    audio->processCallbacks();
    BOOST_TEST(completed == 1);
    sound.invokePlayOnceThen(machine, callback);
    generated::game::GameHubInstance<Game>::getInstance(runtime).shutdown();
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore);
    BOOST_TEST(object->getResource() == nullptr);
    BOOST_CHECK_EXCEPTION(
        sound.invokePlayOnceThen(machine, callback),
        NomadException,
        [](const auto& error) {
            return NomadString(error.what()).find("Audio resource is no longer available") != NomadString::npos;
        }
    );
    BOOST_TEST(completed == 1);
}

BOOST_AUTO_TEST_CASE(source_audio_completion_restores_context_and_skips_removed_targets) {
    for (const auto* mode : {"alive", "entity-removed", "scene-removed"}) {
        BOOST_TEST_CONTEXT(mode) {
            const TestDirectory directory("nomad_audio_completion_context");
            directory.write("audio/hit.wav", makeWaveFile());
            directory.write("text/text.csv", "key,en\ntitle,Test\n");
            directory.write("scripts/main.nomad",
                "fun emptyScene target:Scene\nend\n"
                "fun loadAudioReference\nreturn game.loadAudio \"audio.hit\"\nend\n"
                "fun beginAudioCompletion sound:Audio entity:Entity\n"
                "label = $\"{entity.name}\"\n"
                "sound.playOnceThen fun\n"
                "assert label == \"listener\"\n"
                "assert game.isInScene\n"
                "assert entity.name == \"listener\"\n"
                "observeCompletionContext\n"
                "end\nend\n"
            );
            std::filesystem::create_directories(directory.getPath() / "mods");
            SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
            SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
            GameOptions options;
            options.resourcePath = directory.getPath().string();
            const auto runtimeOwner = Runtime::create();
            auto& runtime = *runtimeOwner;
            VirtualMachine machine(&runtime);
            Game* game = nullptr;
            Scene* expectedScene = nullptr;
            Entity* expectedEntity = nullptr;
            auto completed = 0;
            BOOST_REQUIRE(runtime.registerNativeFunction(
                "observeCompletionContext",
                [&](VirtualMachine* active) {
                    BOOST_TEST(active == &machine);
                    BOOST_TEST(game->getCurrentContext()->getScene() == expectedScene);
                    BOOST_TEST(game->getCurrentContext()->getThisEntity() == expectedEntity);
                    ++completed;
                },
                {},
                runtime.getVoidType(),
                ""
            ).isValid());
            game = createAudioGame(machine, std::move(options));
            const auto sceneId = game->createScene(
                "completion",
                machine.createClosure(&runtime, runtime.getScriptFunctionId("emptyScene"))
            );
            auto polls = 0;
            game->setExitHandler({}, [&] {
                return ++polls > 16 || game->getSceneById(sceneId) != nullptr;
            });
            game->run();
            auto* scene = game->getSceneById(sceneId);
            BOOST_REQUIRE(scene != nullptr);
            auto entity = std::make_unique<Entity>(
                *scene, game->getEntityVariables(), scene->generateEntityId(), 37.0f, 42.0f, 0
            );
            entity->setName("listener");
            expectedScene = scene;
            expectedEntity = entity.get();
            scene->addEntity(std::move(entity));
            auto* audio = game->getResources()->getAudio();
            const Interpreter interpreter(machine);
            const auto value = interpreter.runFunction(runtime.getScriptFunctionId("loadAudioReference"), {});
            auto* object = dynamic_cast<AudioObject*>(value.getValue().getObjectValue());
            BOOST_REQUIRE(object != nullptr);
            generated::game::Audio sound(machine, object);
            ScopedLogCapture logCapture;
            RuntimeValue argument;
            argument.setObjectValue(object);
            RuntimeValue receiver;
            receiver.setObjectValue(expectedEntity->getEntityObject());
            game->executeFunction(
                runtime.getScriptFunctionId("beginAudioCompletion"),
                scene,
                expectedEntity,
                std::vector<RuntimeValue>{argument, receiver}
            );
            game->getCurrentContext()->reset(nullptr, nullptr);
            if (NomadStringView(mode) == "alive") {
                BOOST_REQUIRE(waitForAudioCallback(audio, [&completed] { return completed == 1; }));
                BOOST_TEST(completed == 1);
            } else {
                sound.invokePause(machine);
                const auto removeScene = NomadStringView(mode) == "scene-removed";
                if (removeScene) {
                    game->removeScene(scene);
                    polls = 0;
                    game->setExitHandler({}, [&] {
                        return ++polls > 16 || game->getSceneById(sceneId) == nullptr;
                    });
                    game->run();
                    BOOST_REQUIRE(game->getSceneById(sceneId) == nullptr);
                    expectedScene = nullptr;
                } else {
                    scene->removeEntity(expectedEntity);
                }

                expectedEntity = nullptr;
                sound.invokeResume(machine);
                const auto warning = removeScene ?
                    "Audio completion callback scene no longer exists" :
                    "Audio completion callback entity no longer exists";
                BOOST_REQUIRE(waitForAudioCallback(audio, [&] {
                    log::flush();

                    return std::ranges::any_of(logCapture.getEntries(), [&](const auto& entry) {
                        return entry.level == LogLevel::Warning &&
                            entry.message.find(warning) != NomadString::npos;
                    });
                }));
                BOOST_TEST(completed == 0);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(source_music_properties_share_existing_state_without_retaining_the_caller) {
    const TestDirectory directory("nomad_source_music_properties");
    directory.write("music/theme.wav", makeWaveFile());
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write("scripts/main.nomad",
        "hub musicSettingsStartup\n"
        "volume = game.music.volume\nautomaticPause = game.music.pauseAutomatically\n"
        "playing = game.music.playing\npaused = game.music.paused\nlooping = game.music.looping\nend\n"
        "assert musicSettingsStartup.volume == 1.0\nassert musicSettingsStartup.automaticPause\n"
        "assert !musicSettingsStartup.playing\nassert !musicSettingsStartup.paused\n"
        "assert !musicSettingsStartup.looping\n"
        "game.music.volume = -0.5\nassert game.music.volume == 0.0\n"
        "game.music.volume = 1.5\nassert game.music.volume == 1.0\n"
        "game.music.volume = 0.25\ngame.music.pauseAutomatically = false\n"
        "assert !game.music.pauseAutomatically\n"
    );
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto* game = createAudioGame(machine, std::move(options));
    auto* audio = game->getResources()->getAudio();
    BOOST_TEST(audio->getMusicVolume() == 0.25);
    BOOST_TEST(!audio->getMusicPauseAutomatically());
    audio->setMusicVolume(0.375);
    audio->setMusicPauseAutomatically(true);
    BOOST_REQUIRE(audio->playMusic(directory.getPath(), "music.theme", true));
    {
        VirtualMachine caller(&runtime);
        const Interpreter interpreter(caller);
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("game.music.volume", context));
        BOOST_TEST(context.getResult()->getValue().getFloatValue() == 0.375);
        BOOST_REQUIRE(interpreter.execute("game.music.pauseAutomatically", context));
        BOOST_TEST(context.getResult()->getValue().getBooleanValue());
        BOOST_REQUIRE(interpreter.execute("game.music.playing", context));
        BOOST_TEST(context.getResult()->getValue().getBooleanValue());
        BOOST_REQUIRE(interpreter.execute("game.music.looping", context));
        BOOST_TEST(context.getResult()->getValue().getBooleanValue());
        audio->pauseMusic();
        BOOST_REQUIRE(interpreter.execute("game.music.paused", context));
        BOOST_TEST(context.getResult()->getValue().getBooleanValue());
        audio->resumeMusic();
        BOOST_REQUIRE(interpreter.execute("game.music.paused", context));
        BOOST_TEST(!context.getResult()->getValue().getBooleanValue());
        BOOST_REQUIRE(interpreter.execute("game.music.volume = 0.625", context));
        BOOST_REQUIRE(interpreter.execute("game.music.pauseAutomatically = false", context));
    }

    BOOST_TEST(audio->getMusicVolume() == 0.625);
    BOOST_TEST(!audio->getMusicPauseAutomatically());
    BOOST_TEST(audio->getVolume() == 1.0);
    BOOST_TEST(audio->getMasterVolume() == 1.0);
    BOOST_TEST(audio->getAudioPauseAutomatically());
    const generated::game::game_musicHub bindings(machine);
    BOOST_TEST(bindings.getVolume(machine) == 0.625);
    BOOST_TEST(bindings.getPlaying(machine));
    BOOST_TEST(bindings.getLooping(machine));
    audio->stopMusic();
    BOOST_TEST(!bindings.getPlaying(machine));
    BOOST_TEST(!bindings.getPaused(machine));
    BOOST_TEST(!bindings.getLooping(machine));
    generated::game::GameHubInstance<Game>::getInstance(runtime).shutdown();
    BOOST_CHECK_THROW((void)bindings.getPlaying(machine), NomadException);
}

BOOST_AUTO_TEST_CASE(source_music_playback_state_properties_reject_assignment) {
    const TestDirectory directory("nomad_source_music_read_only");
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    const auto modules = resolveModules(getSdkDirectory() / "modules", {"game"});
    for (const auto* name : {"playing", "paused", "looping"}) {
        const auto configuration = NomadConfiguration::parse("[resources]\ndirectory = '.'\n");
        const auto host = ModuleHost::create(
            configuration,
            directory.getPath(),
            modules,
            {},
            ModuleMode::Analysis
        );
        const auto qualifiedName = "game.music." + NomadString(name);
        const auto compilation = host->compileSources(
            SourceBatch{{{"writeMusicState", {"write-music-state.nomad", qualifiedName + " = true\n"}}}, {}},
            CompilationTarget::Analysis
        );
        BOOST_TEST(!compilation.succeeded());
        BOOST_TEST(std::ranges::any_of(compilation.diagnostics, [&](const auto& diagnostic) {
            return diagnostic.message.find(qualifiedName) != NomadString::npos &&
                diagnostic.message.find("read-only") != NomadString::npos;
        }));
    }
}

BOOST_AUTO_TEST_CASE(source_music_controls_reuse_completion_capture_without_retaining_the_caller) {
    const TestDirectory directory("nomad_source_music_controls");
    directory.write("audio/hit.wav", makeWaveFile());
    directory.write("music/theme.wav", makeWaveFile());
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write("scripts/main.nomad",
        "fun musicCompleted\nobserveMusicCompletion\nend\n"
    );
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto completed = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeMusicCompletion",
        [&machine, &completed](VirtualMachine* active) {
            BOOST_TEST(active == &machine);
            ++completed;
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    auto* game = createAudioGame(machine, std::move(options));
    auto* audio = game->getResources()->getAudio();
    const generated::game::game_musicHub bindings(machine);
    const auto callbackId = runtime.getScriptFunctionId("musicCompleted");
    {
        VirtualMachine caller(&runtime);
        const generated::game::AudioCompletion callback(caller, caller.createClosure(&runtime, callbackId));
        bindings.invokePlayThen(caller, "music.theme", callback);
    }

    BOOST_REQUIRE(waitForAudioCallback(audio, [&completed] { return completed == 1; }));
    audio->processCallbacks();
    BOOST_TEST(completed == 1);
    const auto effect = AudioObjectRef::adopt(audio->createAudioObject("audio.hit"));
    BOOST_REQUIRE(effect != nullptr);
    effect->playLoop();
    const generated::game::AudioCompletion callback(machine, machine.createClosure(&runtime, callbackId));
    const auto referencesBefore = callback.getClosure()->getReferenceCount();
    bindings.invokePlayThen(machine, "music.theme", callback);
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore + 1);
    bindings.invokePlay(machine, "music.theme");
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore);
    BOOST_TEST(bindings.getLooping(machine));
    {
        VirtualMachine caller(&runtime);
        const Interpreter interpreter(caller);
        InterpreterContext context(interpreter);
        BOOST_REQUIRE(interpreter.execute("game.music.pause", context));
        BOOST_TEST(audio->isMusicPaused());
        BOOST_TEST(effect->isPlaying());
        BOOST_TEST(!effect->isPaused());
    }

    bindings.invokeResume(machine);
    BOOST_TEST(!bindings.getPaused(machine));
    bindings.invokePlayOnce(machine, "music.theme");
    BOOST_TEST(!bindings.getLooping(machine));
    bindings.invokePlayThen(machine, "music.theme", callback);
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore + 1);
    bindings.invokeStop(machine);
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore);
    BOOST_TEST(!bindings.getPlaying(machine));
    BOOST_TEST(effect->isPlaying());
    SDL_Delay(150);
    audio->processCallbacks();
    BOOST_TEST(completed == 1);
    bindings.invokePlayThen(machine, "music.theme", callback);
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore + 1);
    generated::game::GameHubInstance<Game>::getInstance(runtime).shutdown();
    BOOST_TEST(callback.getClosure()->getReferenceCount() == referencesBefore);
    BOOST_CHECK_THROW(bindings.invokePlay(machine, "music.theme"), NomadException);
    BOOST_CHECK_THROW(bindings.invokePlayOnce(machine, "music.theme"), NomadException);
    BOOST_CHECK_THROW(bindings.invokePlayThen(machine, "music.theme", callback), NomadException);
    BOOST_CHECK_THROW(bindings.invokePause(machine), NomadException);
    BOOST_CHECK_THROW(bindings.invokeResume(machine), NomadException);
    BOOST_CHECK_THROW(bindings.invokeStop(machine), NomadException);
}

BOOST_AUTO_TEST_CASE(game_scripts_control_streamed_music)
{
    TestDirectory directory("nomad_music_script_api");
    directory.write("music/theme.wav", makeWaveFile());
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write(
        "scripts/main.nomad",
        "fun musicFinished\n"
        " game.volume = 0.7\n"
        "end\n"
        "game.music.volume = 0.4\n"
        "game.audio.pauseAutomatically = false\n"
        "game.music.pauseAutomatically = false\n"
        "assert !game.music.playing\nassert !game.music.paused\nassert !game.music.looping\n"
        "game.music.play \"music.theme\"\n"
        "assert game.music.playing\nassert !game.music.paused\nassert game.music.looping\n"
        "game.music.pause\n"
        "assert game.music.paused\n"
        "game.music.resume\n"
        "assert !game.music.paused\n"
        "game.music.playOnce \"music.theme\"\n"
        "assert !game.music.looping\n"
        "game.music.playThen \"music.theme\" musicFinished\n"
        "assert !game.music.looping\n"
        "game.music.stop\n"
        "assert !game.music.playing\nassert !game.music.paused\nassert !game.music.looping\n"
    );
    std::filesystem::create_directories(directory.getPath() / "mods");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");

    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createAudioGame(machine, std::move(options));
    const auto* audio = game->getResources()->getAudio();

    BOOST_TEST(audio->getMusicVolume() == 0.4, boost::test_tools::tolerance(0.001));
    BOOST_TEST(!audio->getAudioPauseAutomatically());
    BOOST_TEST(!audio->getMusicPauseAutomatically());
    BOOST_TEST(!audio->isMusicPlaying());
    BOOST_TEST(!audio->isMusicPaused());
}

BOOST_AUTO_TEST_CASE(game_scripts_log_invalid_audio_volume)
{
    TestDirectory directory("nomad_audio_script_volume");
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write("scripts/main.nomad", "game.audio.volume = 1.5\n");
    std::filesystem::create_directories(directory.getPath() / "mods");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");

    GameOptions options;
    options.resourcePath = directory.getPath().string();

    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto game = createAudioGame(machine, std::move(options));
    BOOST_TEST(game->getResources()->getAudio()->getVolume() == 1.0);
}

BOOST_AUTO_TEST_CASE(game_load_audio_faults_when_playback_is_unavailable)
{
    TestDirectory directory("nomad_audio_script_unavailable");
    directory.write("audio/hit.wav", makeWaveFile());
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write(
        "scripts/main.nomad",
        "sound = game.loadAudio \"audio.hit\"\n"
        "game.volume = 0.5\n"
    );
    std::filesystem::create_directories(directory.getPath() / "mods");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "nomad-invalid-audio-driver");
    AudioDriverHintReset hintReset;
    ScopedLogCapture logCapture;

    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    BOOST_CHECK_EXCEPTION(
        (void)createAudioGame(machine, std::move(options)),
        GameException,
        [](const GameException& error) {
            return NomadString(error.what()).find("Audio playback is unavailable") != NomadString::npos;
        }
    );
    BOOST_TEST(std::ranges::any_of(logCapture.getEntries(), [](const LogEntry& entry) {
        return entry.level == LogLevel::Warning &&
            entry.message.find("Audio playback is unavailable") != NomadString::npos;
    }));
}

BOOST_AUTO_TEST_CASE(game_load_audio_preserves_references_errors_and_shutdown) {
    const TestDirectory directory("nomad_game_audio_factory");
    directory.write("audio/hit.wav", makeWaveFile());
    directory.write("text/text.csv", "key,en\ntitle,Test\n");
    directory.write("scripts/main.nomad",
        "fun loadAudioReference\nreturn game.loadAudio \"audio.hit\"\nend\n"
        "fun loadMissingAudioReference\nreturn game.loadAudio \"audio.missing\"\nend\n"
    );
    std::filesystem::create_directories(directory.getPath() / "mods");
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    VirtualMachine machine(&runtime);
    auto* game = createAudioGame(machine, std::move(options));
    auto* audio = game->getResources()->getAudio();
    BOOST_REQUIRE(audio->isAvailable());
    BOOST_TEST(runtime.getNativeFunction("game.audio.load") == nullptr);
    const Interpreter interpreter(machine);
    const auto loadAudio = runtime.getScriptFunctionId("loadAudioReference");
    const auto first = interpreter.runFunction(loadAudio, {});
    auto* object = dynamic_cast<AudioObject*>(first.getValue().getObjectValue());
    BOOST_REQUIRE(object != nullptr);
    BOOST_TEST(object->getResource() == audio->getResourceByName("audio.hit"));
    auto retained = generated::game::Audio(machine, object);
    const auto alias = retained;
    retained.setVolume(machine, 0.25f);
    BOOST_TEST(alias.getVolume(machine) == 0.25f);
    BOOST_TEST(alias.toValue(machine).getValue().getObjectValue() == object);
    const generated::game::gameHub bindings(machine);
    const auto second = bindings.invokeLoadAudio(machine, "audio.hit");
    BOOST_TEST(second.toValue(machine).getValue().getObjectValue() != object);
    BOOST_TEST(audio->getAudioObjectCount() == 2U);
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.runFunction(runtime.getScriptFunctionId("loadMissingAudioReference"), {}),
        NomadException,
        [](const auto& error) {
            return NomadString(error.what()).find("Failed to load Audio 'audio.missing'") != NomadString::npos;
        }
    );
    BOOST_TEST(audio->getAudioObjectCount() == 2U);
    {
        const auto recovered = interpreter.runFunction(loadAudio, {});
        BOOST_TEST(recovered.getValue().getObjectValue() != object);
        BOOST_TEST(audio->getAudioObjectCount() == 3U);
    }

    BOOST_TEST(audio->getAudioObjectCount() == 2U);
    generated::game::GameHubInstance<Game>::getInstance(runtime).shutdown();
    BOOST_TEST(object->getResource() == nullptr);
    BOOST_CHECK_EXCEPTION(
        (void)alias.getPlaying(machine),
        NomadException,
        [](const auto& error) {
            return NomadString(error.what()).find("Audio resource is no longer available") != NomadString::npos;
        }
    );
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.runFunction(loadAudio, {}),
        NomadException,
        [](const auto& error) {
            return NomadString(error.what()).find("has no active native implementation") != NomadString::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(preloads_and_finds_discovered_audio_resources)
{
    TestDirectory directory("nomad_audio_preload");
    directory.write("audio/hit.wav", makeWaveFile());
    directory.write("audio/player/jump.WAV", makeWaveFile());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();

    BOOST_REQUIRE(audio->isAvailable());
    BOOST_TEST(audio->loadAudioRoots(directory.getPath(), {"audio"}, true) == 2U);
    BOOST_TEST(audio->getResourceCount() == 2U);

    const auto hitId = audio->getResourceId("audio.hit");
    BOOST_REQUIRE(hitId != NOMAD_INVALID_ID);
    BOOST_REQUIRE(audio->getResource(hitId) != nullptr);
    BOOST_TEST(audio->getResource(hitId)->getName() == "audio.hit");
    BOOST_TEST(audio->getResourceByName("audio.hit") == audio->getResource(hitId));
    BOOST_TEST(audio->getResourceByName("audio.missing") == nullptr);
}

BOOST_AUTO_TEST_CASE(rejects_decode_failures_without_partial_registration)
{
    TestDirectory directory("nomad_audio_preload_failure");
    directory.write("audio/good.wav", makeWaveFile());
    directory.write("audio/invalid.wav", "not a wave file");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();

    BOOST_REQUIRE(audio->isAvailable());
    BOOST_TEST(audio->loadAudioRoots(directory.getPath(), {"audio"}, true) == 0U);
    BOOST_TEST(audio->getResourceCount() == 0U);
}

BOOST_AUTO_TEST_CASE(audio_objects_control_one_reusable_track)
{
    TestDirectory directory("nomad_audio_object");
    directory.write("audio/hit.wav", makeWaveFile());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();

    BOOST_REQUIRE(audio->isAvailable());
    BOOST_REQUIRE(audio->loadAudioRoots(directory.getPath(), {"audio"}, true) == 1U);
    auto* object = audio->createAudioObject("audio.hit");
    const auto objectReference = AudioObjectRef::adopt(object);

    BOOST_REQUIRE(object != nullptr);
    BOOST_TEST(audio->getAudioObjectCount() == 1U);
    BOOST_TEST(object->getResource() == audio->getResourceByName("audio.hit"));
    BOOST_TEST(object->getVolume() == 1.0, boost::test_tools::tolerance(0.001));

    object->setVolume(0.5);
    BOOST_TEST(object->getVolume() == 0.5, boost::test_tools::tolerance(0.001));
    object->setVolume(-0.1);
    BOOST_TEST(object->getVolume() == 0.0, boost::test_tools::tolerance(0.001));
    object->setVolume(1.1);
    BOOST_TEST(object->getVolume() == 1.0, boost::test_tools::tolerance(0.001));

    object->playLoop();
    BOOST_TEST(object->isPlaying());
    BOOST_TEST(object->isLooping());

    object->pause();
    BOOST_TEST(object->isPaused());
    BOOST_TEST(!object->isPlaying());

    object->resume();
    BOOST_TEST(object->isPlaying());

    object->playOnce();
    BOOST_TEST(!object->isLooping());
    BOOST_TEST(audio->getAudioObjectCount() == 1U);

    object->stop();
    BOOST_TEST(!object->isPlaying());
    BOOST_TEST(!object->isPaused());
}

BOOST_AUTO_TEST_CASE(audio_last_reference_unregisters_and_cancels_playback)
{
    TestDirectory directory("nomad_audio_reference_lifetime");
    directory.write("audio/hit.wav", makeWaveFile());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();
    BOOST_REQUIRE(audio->loadAudioRoots(directory.getPath(), {"audio"}, true) == 1U);
    auto* object = audio->createAudioObject("audio.hit");
    BOOST_REQUIRE(object != nullptr);
    bool called = false;
    object->playOnceThen([&] { called = true; });
    addRef(object);
    releaseRef(object);
    BOOST_TEST(audio->getAudioObjectCount() == 1U);
    releaseRef(object);
    BOOST_TEST(audio->getAudioObjectCount() == 0U);
    audio->pauseAll();
    audio->resumeAll();
    audio->stopAll();
    audio->pauseAutomatically();
    audio->resumeAutomatically();
    audio->processCallbacks();
    BOOST_TEST(!called);
}

BOOST_AUTO_TEST_CASE(audio_reference_can_be_released_after_manager_shutdown)
{
    TestDirectory directory("nomad_audio_manager_shutdown");
    directory.write("audio/hit.wav", makeWaveFile());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto compiler = runtime.createCompiler();
    const auto compilation = compileSources(loadSourcePaths(std::vector<NomadPath>{
        getSdkDirectory() / "modules" / "game" / "scripts" / "audio.nomad"
    }), *compiler);
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    generated::game::bindAudioMembers<AudioObject>(runtime);
    auto* audio = game->getResources()->getAudio();
    BOOST_REQUIRE(audio->loadAudioRoots(directory.getPath(), {"audio"}, true) == 1U);
    auto* object = audio->createAudioObject("audio.hit");
    BOOST_REQUIRE(object != nullptr);
    VirtualMachine machine(&runtime);
    generated::game::Audio value(machine, object);
    value.setVolume(machine, 0.5f);
    BOOST_TEST(value.getVolume(machine) == 0.5f);
    value.invokePlayLoop(machine);
    BOOST_TEST(value.getLooping(machine));
    object->playLoop();
    game.reset();
    BOOST_TEST(object->getResource() == nullptr);
    BOOST_TEST(!object->isPlaying());
    BOOST_CHECK_EXCEPTION((void)value.getVolume(machine), NomadException, [](const auto& error) {
        return NomadString(error.what()).find("Audio resource is no longer available") != NomadString::npos;
    });
    BOOST_CHECK_THROW((void)value.getPlaying(machine), NomadException);
    BOOST_CHECK_THROW(value.invokePlay(machine), NomadException);
    BOOST_CHECK_THROW(value.invokeStop(machine), NomadException);
    releaseRef(object);
}

BOOST_AUTO_TEST_CASE(audio_registry_tracks_only_surviving_instances)
{
    TestDirectory directory("nomad_audio_live_registry");
    directory.write("audio/hit.wav", makeWaveFile());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();
    BOOST_REQUIRE(audio->loadAudioRoots(directory.getPath(), {"audio"}, true) == 1U);
    auto* first = audio->createAudioObject("audio.hit");
    auto* second = audio->createAudioObject("audio.hit");
    BOOST_REQUIRE(first != nullptr);
    BOOST_REQUIRE(second != nullptr);
    BOOST_TEST(first != second);
    releaseRef(first);
    BOOST_TEST(audio->getAudioObjectCount() == 1U);
    second->playLoop();
    audio->pauseAll();
    BOOST_TEST(second->isPaused());
    audio->resumeAll();
    BOOST_TEST(second->isPlaying());
    releaseRef(second);
    BOOST_TEST(audio->getAudioObjectCount() == 0U);
    for (auto index = 0; index < 32; ++index) {
        auto* object = audio->createAudioObject("audio.hit");
        BOOST_REQUIRE(object != nullptr);
        releaseRef(object);
    }
    BOOST_TEST(audio->getAudioObjectCount() == 0U);
}

BOOST_AUTO_TEST_CASE(audio_manager_controls_all_tracks_and_master_volume)
{
    TestDirectory directory("nomad_audio_global_controls");
    directory.write("audio/first.wav", makeWaveFile());
    directory.write("audio/second.wav", makeWaveFile());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();

    BOOST_REQUIRE(audio->isAvailable());
    BOOST_REQUIRE(audio->loadAudioRoots(directory.getPath(), {"audio"}, true) == 2U);
    auto* first = audio->createAudioObject("audio.first");
    const auto firstReference = AudioObjectRef::adopt(first);
    auto* second = audio->createAudioObject("audio.second");
    const auto secondReference = AudioObjectRef::adopt(second);
    BOOST_REQUIRE(first != nullptr);
    BOOST_REQUIRE(second != nullptr);

    audio->setMasterVolume(0.75);
    BOOST_TEST(audio->getMasterVolume() == 0.75, boost::test_tools::tolerance(0.001));
    audio->setMasterVolume(-0.1);
    BOOST_TEST(audio->getMasterVolume() == 0.0, boost::test_tools::tolerance(0.001));
    audio->setMasterVolume(1.1);
    BOOST_TEST(audio->getMasterVolume() == 1.0, boost::test_tools::tolerance(0.001));

    audio->setVolume(0.5);
    BOOST_TEST(audio->getVolume() == 0.5, boost::test_tools::tolerance(0.001));

    first->playLoop();
    second->playLoop();
    audio->pauseAll();
    BOOST_TEST(first->isPaused());
    BOOST_TEST(second->isPaused());

    audio->resumeAll();
    BOOST_TEST(first->isPlaying());
    BOOST_TEST(second->isPlaying());

    audio->stopAll();
    BOOST_TEST(!first->isPlaying());
    BOOST_TEST(!second->isPlaying());
}

BOOST_AUTO_TEST_CASE(audio_manager_streams_music_on_a_separate_track)
{
    TestDirectory directory("nomad_music_stream");
    directory.write("music/theme.wav", makeWaveFile());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();

    BOOST_REQUIRE(audio->isAvailable());
    BOOST_REQUIRE(audio->playMusic(directory.getPath(), "music.theme", true));
    BOOST_TEST(audio->isMusicPlaying());
    BOOST_TEST(audio->isMusicLooping());
    SDL_Delay(150);
    audio->processCallbacks();
    BOOST_TEST(audio->isMusicPlaying());

    audio->pauseAll();
    BOOST_TEST(audio->isMusicPlaying());

    audio->pauseMusic();
    BOOST_TEST(audio->isMusicPaused());
    BOOST_TEST(!audio->isMusicPlaying());

    audio->resumeMusic();
    BOOST_TEST(audio->isMusicPlaying());

    audio->setMusicVolume(0.25);
    BOOST_TEST(audio->getMusicVolume() == 0.25, boost::test_tools::tolerance(0.001));
    audio->setMusicVolume(-0.1);
    BOOST_TEST(audio->getMusicVolume() == 0.0, boost::test_tools::tolerance(0.001));
    audio->setMusicVolume(1.1);
    BOOST_TEST(audio->getMusicVolume() == 1.0, boost::test_tools::tolerance(0.001));

    BOOST_REQUIRE(audio->playMusic(directory.getPath(), "music.theme", false));
    BOOST_TEST(audio->isMusicPlaying());
    BOOST_TEST(!audio->isMusicLooping());

    audio->stopMusic();
    BOOST_TEST(!audio->isMusicPlaying());
    BOOST_TEST(!audio->isMusicPaused());
    BOOST_TEST(!audio->playMusic(directory.getPath(), "music.missing", true));
}

BOOST_AUTO_TEST_CASE(audio_completion_callbacks_run_after_playback_and_cancel_on_stop)
{
    TestDirectory directory("nomad_audio_completion");
    directory.write("audio/hit.wav", makeWaveFile());
    directory.write("music/theme.wav", makeWaveFile());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();

    BOOST_REQUIRE(audio->loadAudioRoots(directory.getPath(), {"audio"}, true) == 1U);
    auto* object = audio->createAudioObject("audio.hit");
    const auto objectReference = AudioObjectRef::adopt(object);
    BOOST_REQUIRE(object != nullptr);

    auto soundCompleted = false;
    object->playOnceThen([&soundCompleted] {
        soundCompleted = true;
    });
    BOOST_TEST(waitForAudioCallback(audio, [&soundCompleted] {
        return soundCompleted;
    }));

    auto canceledSoundCompleted = false;
    object->playOnceThen([&canceledSoundCompleted] {
        canceledSoundCompleted = true;
    });
    object->stop();
    SDL_Delay(150);
    audio->processCallbacks();
    BOOST_TEST(!canceledSoundCompleted);

    auto musicCompleted = false;
    BOOST_REQUIRE(audio->playMusic(
        directory.getPath(),
        "music.theme",
        false,
        [&musicCompleted] {
            musicCompleted = true;
        }
    ));
    BOOST_TEST(waitForAudioCallback(audio, [&musicCompleted] {
        return musicCompleted;
    }));

    auto canceledMusicCompleted = false;
    BOOST_REQUIRE(audio->playMusic(
        directory.getPath(),
        "music.theme",
        false,
        [&canceledMusicCompleted] {
            canceledMusicCompleted = true;
        }
    ));
    audio->stopMusic();
    SDL_Delay(150);
    audio->processCallbacks();
    BOOST_TEST(!canceledMusicCompleted);
}

BOOST_AUTO_TEST_CASE(game_pause_automatically_controls_configured_audio_categories)
{
    TestDirectory directory("nomad_audio_automatic_pause");
    directory.write("audio/hit.wav", makeWaveFile());
    directory.write("music/theme.wav", makeWaveFile());
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();

    BOOST_REQUIRE(audio->loadAudioRoots(directory.getPath(), {"audio"}, true) == 1U);
    auto* object = audio->createAudioObject("audio.hit");
    const auto objectReference = AudioObjectRef::adopt(object);
    BOOST_REQUIRE(object != nullptr);
    object->playLoop();
    BOOST_REQUIRE(audio->playMusic(directory.getPath(), "music.theme", true));

    game->pause();
    BOOST_TEST(object->isPaused());
    BOOST_TEST(audio->isMusicPaused());

    game->resume();
    BOOST_TEST(object->isPlaying());
    BOOST_TEST(audio->isMusicPlaying());

    audio->setAudioPauseAutomatically(false);
    audio->setMusicPauseAutomatically(false);
    game->pause();
    BOOST_TEST(object->isPlaying());
    BOOST_TEST(audio->isMusicPlaying());
    game->resume();

    object->pause();
    audio->setAudioPauseAutomatically(true);
    game->pause();
    game->resume();
    BOOST_TEST(object->isPaused());
}

BOOST_AUTO_TEST_CASE(rejects_unknown_resources_and_invalid_object_ids)
{
    TestDirectory directory("nomad_audio_invalid_ids");
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto game = createHeadlessGame(runtime, directory);
    auto* audio = game->getResources()->getAudio();

    BOOST_REQUIRE(audio->isAvailable());
    BOOST_TEST(audio->createAudioObject("audio.missing") == nullptr);
    BOOST_TEST(audio->createAudioObject(NOMAD_INVALID_ID) == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()
