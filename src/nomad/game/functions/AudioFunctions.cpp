// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/game/resource/Audio.hpp>
#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/ResourceManager.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Closure.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/Path.hpp>

namespace nomad {

namespace {

AudioManager::CompletionCallback createCompletionCallback(
    Game* game, const VirtualMachine* virtualMachine,
    const NomadIndex parameterIndex
) {
    auto closure = ClosureRef(virtualMachine->getParameter(parameterIndex).asObject<Closure>());
    const auto* context = game->getCurrentContext();
    const auto* scene = context->getScene();
    const auto* entity = context->getThisEntity();
    const auto sceneId = scene == nullptr ? NOMAD_INVALID_ID : scene->getId();
    const auto entityId = entity == nullptr ? NOMAD_INVALID_ID : entity->getId();

    return [game, closure = std::move(closure), sceneId, entityId] {
        auto* callbackScene =
            sceneId == NOMAD_INVALID_ID ? nullptr : game->getSceneById(sceneId);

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

        game->executeFunction(closure.get(), callbackScene, callbackEntity);
    };
}

AudioObject* getAudioObject(VirtualMachine* virtualMachine) {
    auto* audioObject = virtualMachine->getThisAs<AudioObject>();

    if (audioObject->getResource() == nullptr) {
        virtualMachine->fault("Audio resource is no longer available");
    }

    return audioObject;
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

void Game::initAudioFunctions() {
    log::debug("Initializing audio functions");

    const auto audioHubId = m_runtime->getHubId("game.audio");
    const auto musicHubId = m_runtime->getHubId("game.music");
    const auto pauseAllFunctionId = m_runtime->registerHubNativeFunction(
        audioHubId,
        "pauseAll",
        [this](VirtualMachine* virtualMachine) {
            executeAudioAction(virtualMachine, [this] {
                m_resourceManager->getAudio()->pauseAll();
            });
        },
        {},
        m_runtime->getVoidType(),
        NomadDoc("Pauses every playing sound effect.")
    );

    const auto resumeAllFunctionId = m_runtime->registerHubNativeFunction(
        audioHubId,
        "resumeAll",
        [this](VirtualMachine* virtualMachine) {
            executeAudioAction(virtualMachine, [this] {
                m_resourceManager->getAudio()->resumeAll();
            });
        },
        {},
        m_runtime->getVoidType(),
        NomadDoc("Resumes every paused sound effect.")
    );

    const auto stopAllFunctionId = m_runtime->registerHubNativeFunction(
        audioHubId,
        "stopAll",
        [this](VirtualMachine* virtualMachine) {
            executeAudioAction(virtualMachine, [this] {
                m_resourceManager->getAudio()->stopAll();
            });
        },
        {},
        m_runtime->getVoidType(),
        NomadDoc("Stops every playing or paused sound effect.")
    );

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
                createCompletionCallback(this, virtualMachine, 1)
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
        pauseAllFunctionId.isInvalid() ||
        resumeAllFunctionId.isInvalid() ||
        stopAllFunctionId.isInvalid() ||
        playMusicFunctionId.isInvalid() ||
        playMusicOnceFunctionId.isInvalid() ||
        playMusicThenFunctionId.isInvalid() ||
        pauseMusicFunctionId.isInvalid() ||
        resumeMusicFunctionId.isInvalid() ||
        stopMusicFunctionId.isInvalid()
    ) {
        raiseError("Failed to register audio and music hub functions");
    }

}

void Game::registerAudioFunctions() {
    const auto* audioType = static_cast<const ClassType*>(m_runtime->getTypeByName("Audio"));
    if (audioType == nullptr) {
        raiseError("Audio type is not registered");
    }

    const auto loadAudioFunctionId = m_runtime->registerHubNativeFunction(
        m_runtime->getHubId("game.audio"),
        "load",
        [this](VirtualMachine* virtualMachine) {
            const auto& resourceName = virtualMachine->getStringParameter(0)->getString();
            auto* audio = m_resourceManager->getAudio();

            if (!audio->isAvailable()) {
                virtualMachine->fault("Audio playback is unavailable");
            }

            executeAudioAction(virtualMachine, [&] {
                auto* object = audio->createAudioObject(resourceName);
                if (object == nullptr) {
                    virtualMachine->fault("Failed to load Audio '" + resourceName + "'");
                }
                virtualMachine->getResult().setObjectValue(object);
            });
        },
        {
            defParameter(
                "name",
                m_runtime->getStringType(),
                NomadParamDoc("The extensionless dotted name of a preloaded sound effect.")
            )
        },
        audioType,
        NomadDoc("Creates a controllable audio instance for a preloaded sound effect.")
    );
    const auto playOnceThenId = m_runtime->registerNativeClassMethod(audioType->getId(), {
        .name = "playOnceThen",
        .parameters = {{
            m_runtime->getCallbackType({}, m_runtime->getVoidType())->getId(),
            "callback",
            NomadParamDoc("Function to execute after the sound effect finishes.")
        }},
        .returnTypeId = m_runtime->getTypeId("void"),
        .function = [this](VirtualMachine* virtualMachine) {
            executeAudioAction(virtualMachine, [&] {
                getAudioObject(virtualMachine)->playOnceThen(createCompletionCallback(this, virtualMachine, 0));
            });
        },
        .documentation = NomadDoc("Plays the sound effect once and invokes a callback when it finishes.")
    });
    if (loadAudioFunctionId.isInvalid() || playOnceThenId.isInvalid()) {
        raiseError("Failed to register Audio loading and completion");
    }
}

} // namespace nomad
