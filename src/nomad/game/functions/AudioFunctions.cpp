// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/GameBindings.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/game/resource/Audio.hpp>
#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/ResourceManager.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/Path.hpp>

#include <utility>

namespace nomad {

namespace {

AudioManager& getGameAudio(VirtualMachine& machine) {
    auto& game = generated::game::GameHubInstance<Game>::getInstance(*machine.getRuntime()).getNative();

    return *game.getResources()->getAudio();
}

template<typename Fn>
void executeAudioAction(VirtualMachine* virtualMachine, Fn&& action) {
    try {
        action();
    } catch (const AudioException& error) {
        virtualMachine->fault(error.what());
    }
}

} // namespace

void bindGameAudioHub(Runtime& runtime) {
    const auto* volume = runtime.getHubProperty("game.audio.volume");
    const auto* pauseAutomatically = runtime.getHubProperty("game.audio.pauseAutomatically");
    const auto pauseAllId = runtime.getNativeFunctionId("game.audio.pauseAll");
    const auto resumeAllId = runtime.getNativeFunctionId("game.audio.resumeAll");
    const auto stopAllId = runtime.getNativeFunctionId("game.audio.stopAll");
    if (
        volume == nullptr ||
        pauseAutomatically == nullptr ||
        pauseAllId.isInvalid() ||
        resumeAllId.isInvalid() ||
        stopAllId.isInvalid()
    ) {
        throw GameException("Sound-effect bindings require script-declared game.audio properties and controls");
    }

    runtime.bindNativeFunction(volume->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setFloatResult(getGameAudio(*machine).getVolume());
    });
    runtime.bindNativeFunction(volume->getSetterCallableId(), [](VirtualMachine* machine) {
        executeAudioAction(machine, [machine] {
            getGameAudio(*machine).setVolume(machine->getFloatParameter(0));
        });
    });
    runtime.bindNativeFunction(pauseAutomatically->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setBooleanResult(getGameAudio(*machine).getAudioPauseAutomatically());
    });
    runtime.bindNativeFunction(pauseAutomatically->getSetterCallableId(), [](VirtualMachine* machine) {
        getGameAudio(*machine).setAudioPauseAutomatically(machine->getBooleanParameter(0));
    });
    runtime.bindNativeFunction(pauseAllId, [](VirtualMachine* machine) {
        executeAudioAction(machine, [machine] {
            getGameAudio(*machine).pauseAll();
        });
    });
    runtime.bindNativeFunction(resumeAllId, [](VirtualMachine* machine) {
        executeAudioAction(machine, [machine] {
            getGameAudio(*machine).resumeAll();
        });
    });
    runtime.bindNativeFunction(stopAllId, [](VirtualMachine* machine) {
        executeAudioAction(machine, [machine] {
            getGameAudio(*machine).stopAll();
        });
    });
}

void bindGameMusicHub(Runtime& runtime) {
    const auto* volume = runtime.getHubProperty("game.music.volume");
    const auto* pauseAutomatically = runtime.getHubProperty("game.music.pauseAutomatically");
    const auto* playing = runtime.getHubProperty("game.music.playing");
    const auto* paused = runtime.getHubProperty("game.music.paused");
    const auto* looping = runtime.getHubProperty("game.music.looping");
    if (
        volume == nullptr ||
        pauseAutomatically == nullptr ||
        playing == nullptr ||
        paused == nullptr ||
        looping == nullptr
    ) {
        throw GameException("Music bindings require script-declared game.music properties");
    }

    runtime.bindNativeFunction(volume->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setFloatResult(getGameAudio(*machine).getMusicVolume());
    });
    runtime.bindNativeFunction(volume->getSetterCallableId(), [](VirtualMachine* machine) {
        getGameAudio(*machine).setMusicVolume(machine->getFloatParameter(0));
    });
    runtime.bindNativeFunction(pauseAutomatically->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setBooleanResult(getGameAudio(*machine).getMusicPauseAutomatically());
    });
    runtime.bindNativeFunction(pauseAutomatically->getSetterCallableId(), [](VirtualMachine* machine) {
        getGameAudio(*machine).setMusicPauseAutomatically(machine->getBooleanParameter(0));
    });
    runtime.bindNativeFunction(playing->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setBooleanResult(getGameAudio(*machine).isMusicPlaying());
    });
    runtime.bindNativeFunction(paused->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setBooleanResult(getGameAudio(*machine).isMusicPaused());
    });
    runtime.bindNativeFunction(looping->getGetterCallableId(), [](VirtualMachine* machine) {
        machine->setBooleanResult(getGameAudio(*machine).isMusicLooping());
    });
}

NomadFloat Game::getVolume(VirtualMachine&) const {
    return m_resourceManager->getAudio()->getMasterVolume();
}

void Game::setVolume(VirtualMachine& machine, const NomadFloat volume) {
    executeAudioAction(&machine, [this, volume] {
        m_resourceManager->getAudio()->setMasterVolume(volume);
    });
}

std::function<void()> Game::createAudioCompletionCallback(ClosureRef closure) {
    const auto* context = getCurrentContext();
    const auto* scene = context->getScene();
    const auto* entity = context->getThisEntity();
    const auto sceneId = scene == nullptr ? NOMAD_INVALID_ID : scene->getId();
    const auto entityId = entity == nullptr ? NOMAD_INVALID_ID : entity->getId();

    return [this, closure = std::move(closure), sceneId, entityId] {
        auto* callbackScene =
            sceneId == NOMAD_INVALID_ID ? nullptr : getSceneById(sceneId);

        if (sceneId != NOMAD_INVALID_ID && callbackScene == nullptr) {
            log::warning("Audio completion callback scene no longer exists");
            return;
        }

        auto* callbackEntity =
            entityId == NOMAD_INVALID_ID || callbackScene == nullptr
                ? nullptr
                : callbackScene->getEntityById(entityId);

        if (entityId != NOMAD_INVALID_ID && callbackEntity == nullptr) {
            log::warning("Audio completion callback entity no longer exists");
            return;
        }

        executeFunction(closure.get(), callbackScene, callbackEntity);
    };
}

void Game::initAudioFunctions() {
    log::debug("Initializing audio functions");

    const auto musicHubId = m_runtime->getHubId("game.music");
    const auto playMusicFunctionId = m_runtime->registerHubNativeFunction(
        musicHubId,
        "play",
        [this](const VirtualMachine* virtualMachine) {
            const auto& resourceName = virtualMachine->getStringParameter(0)->getString();
            (void)m_resourceManager->getAudio()->playMusic(
                pathFromUtf8(m_options.resourcePath),
                resourceName,
                true
            );
        },
        {
            defParameter(
                "name",
                m_runtime->getStringType(),
                NomadParamDoc("The extensionless dotted name of a streamed music resource.")
            )
        },
        m_runtime->getVoidType(),
        NomadDoc("Streams and repeatedly plays a music resource from the music directory.")
    );

    const auto playMusicOnceFunctionId = m_runtime->registerHubNativeFunction(
        musicHubId,
        "playOnce",
        [this](VirtualMachine* virtualMachine) {
            const auto& resourceName = virtualMachine->getStringParameter(0)->getString();
            (void)m_resourceManager->getAudio()->playMusic(
                pathFromUtf8(m_options.resourcePath),
                resourceName,
                false
            );
        },
        {
            defParameter(
                "name",
                m_runtime->getStringType(),
                NomadParamDoc("The extensionless dotted name of a streamed music resource.")
            )
        },
        m_runtime->getVoidType(),
        NomadDoc("Streams and plays a music resource once from the music directory.")
    );

    const auto playMusicThenFunctionId = m_runtime->registerHubNativeFunction(
        musicHubId,
        "playThen",
        [this](VirtualMachine* virtualMachine) {
            const auto& resourceName = virtualMachine->getStringParameter(0)->getString();
            (void)m_resourceManager->getAudio()->playMusic(
                pathFromUtf8(m_options.resourcePath),
                resourceName,
                false,
                createAudioCompletionCallback(
                    ClosureRef(virtualMachine->getParameter(1).asObject<Closure>())
                )
            );
        },
        {
            defParameter(
                "name",
                m_runtime->getStringType(),
                NomadParamDoc("The extensionless dotted name of a streamed music resource.")
            ),
            defParameter(
                "callback",
                m_runtime->getCallbackType({}, m_runtime->getVoidType()),
                NomadParamDoc("Function to execute after the music finishes.")
            )
        },
        m_runtime->getVoidType(),
        NomadDoc("Streams a music resource once and invokes a callback when it finishes.")
    );

    const auto pauseMusicFunctionId = m_runtime->registerHubNativeFunction(
        musicHubId,
        "pause",
        [this](VirtualMachine* /*virtualMachine*/) {
            m_resourceManager->getAudio()->pauseMusic();
        },
        {},
        m_runtime->getVoidType(),
        NomadDoc("Pauses the current music track.")
    );

    const auto resumeMusicFunctionId = m_runtime->registerHubNativeFunction(
        musicHubId,
        "resume",
        [this](VirtualMachine* /*virtualMachine*/) {
            m_resourceManager->getAudio()->resumeMusic();
        },
        {},
        m_runtime->getVoidType(),
        NomadDoc("Resumes the paused music track.")
    );

    const auto stopMusicFunctionId = m_runtime->registerHubNativeFunction(
        musicHubId,
        "stop",
        [this](VirtualMachine* /*virtualMachine*/) {
            m_resourceManager->getAudio()->stopMusic();
        },
        {},
        m_runtime->getVoidType(),
        NomadDoc("Stops the current music track and releases its stream.")
    );

    if (
        playMusicFunctionId.isInvalid() ||
        playMusicOnceFunctionId.isInvalid() ||
        playMusicThenFunctionId.isInvalid() ||
        pauseMusicFunctionId.isInvalid() ||
        resumeMusicFunctionId.isInvalid() ||
        stopMusicFunctionId.isInvalid()
    ) {
        raiseError("Failed to register music hub functions");
    }

}

generated::game::Audio Game::loadAudio(
    VirtualMachine& machine,
    const NomadString& audioName
) {
    if (machine.getRuntime() != m_runtime) {
        throw GameException("Game hub requires a caller from its Runtime");
    }

    auto* audio = m_resourceManager->getAudio();
    if (!audio->isAvailable()) {
        machine.fault("Audio playback is unavailable");
    }

    auto object = AudioObjectRef{};
    executeAudioAction(&machine, [&] {
        object = AudioObjectRef::adopt(audio->createAudioObject(audioName));
        if (object == nullptr) {
            machine.fault("Failed to load Audio '" + audioName + "'");
        }
    });

    return generated::game::Audio(machine, object.get());
}

} // namespace nomad
