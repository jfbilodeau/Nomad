// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/Scene.hpp>
#include <nomad/game/SceneObject.hpp>

#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/ResourceManager.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/NativeFunction.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <utility>

namespace nomad {

void Game::initGameFunctions() {
    log::debug("Initializing game functions");

    const auto hubId = m_runtime->getHubId("game");
    const auto currentSceneId = m_runtime->registerHubNativeFunction(
        hubId,
        "scene",
        [this](VirtualMachine* machine) {
            auto* scene = getCurrentContext()->getScene();
            if (scene == nullptr) {
                machine->fault("There is no current scene");
            }

            auto* object = scene->getSceneObject();
            object->addRef();
            machine->getResult().setObjectValue(object);
        },
        {},
        m_runtime->getTypeByName("game.Scene"),
        NomadDoc("Returns the current scene. Raises a runtime error outside a scene context.")
    );

    const auto createSceneId = m_runtime->registerHubNativeFunction(
        hubId,
        "createScene",
        [this](VirtualMachine* interpreter) {
            auto initClosure = ClosureRef(interpreter->getParameter(0).asObject<Closure>());
            if (initClosure == nullptr) {
                interpreter->fault("Scene initializer is unbound");
            }

            const auto& functionName = initClosure->getFunction()->getQualifiedName();
            const auto sceneId = createScene(functionName, std::move(initClosure));

            interpreter->setIdResult(sceneId);
        }, {
            defParameter(
                "function",
                m_runtime->getCallbackType({}, m_runtime->getVoidType()),
                NomadParamDoc("The function to execute to initialize the scene. Return the scene id.")
            )
        },
        m_runtime->getIntegerType(),
        NomadDoc("Creates a new scene.")
    );

    const auto createSceneByNameId = m_runtime->registerHubNativeFunction(
        hubId,
        "createSceneByName",
        [this](VirtualMachine* interpreter) {
            const auto& functionName = interpreter->getStringParameter(0)->getString();

            const auto functionId = getFunctionId(functionName);

            if (functionId.isInvalid()) {
                log::error("Function for scene '" + functionName + "' not found");
                return;
            }

            auto initClosure = interpreter->createClosure(m_runtime, functionId);
            const auto sceneId = createScene(functionName, std::move(initClosure));

            interpreter->setIdResult(sceneId);
        }, {
            defParameter(
                "functionName", m_runtime->getStringType(),
                NomadParamDoc("Name of the function to execute to initialize the scene. Return the scene id.")
            )
        },
        m_runtime->getIntegerType(),
        NomadDoc("Creates a new scene.")
    );

    const auto createSceneByNameThenId = m_runtime->registerHubNativeFunction(
        hubId,
        "createSceneByNameThen",
        [this](VirtualMachine* interpreter) {
            const auto& functionName = interpreter->getStringParameter(0)->getString();
            auto postCreateClosure = ClosureRef(interpreter->getParameter(1).asObject<Closure>());

            const auto functionId = getFunctionId(functionName);

            if (functionId.isInvalid()) {
                log::error("Function for scene '" + functionName + "' not found");
                return;
            }

            auto initClosure = interpreter->createClosure(m_runtime, functionId);
            const auto sceneId = createScene(functionName, std::move(initClosure), std::move(postCreateClosure));

            interpreter->setIdResult(sceneId);
        },
        {
            defParameter(
                "functionName",
                m_runtime->getStringType(),
                NomadParamDoc("Name of the function to execute to initialize the scene.")
            ),
            defParameter(
                "postCreateFunction",
                m_runtime->getCallbackType({}, m_runtime->getVoidType()),
                NomadParamDoc("Function to execute once the scene is created.")
            )
        },
        m_runtime->getIntegerType(),
        NomadDoc("Creates a new scene and execute a function once the scene is created. Returns the scene id.")
    );

    const auto createSceneThenId = m_runtime->registerHubNativeFunction(
        hubId,
        "createSceneThen",
        [this](VirtualMachine* interpreter) {
            auto initClosure = ClosureRef(interpreter->getParameter(0).asObject<Closure>());
            auto postCreateClosure = ClosureRef(interpreter->getParameter(1).asObject<Closure>());
            if (initClosure == nullptr) {
                interpreter->fault("Scene initializer is unbound");
            }

            const auto& functionName = initClosure->getFunction()->getQualifiedName();
            const auto sceneId = createScene(functionName, std::move(initClosure), std::move(postCreateClosure));

            interpreter->setIdResult(sceneId);
        },
        {
            defParameter(
                "function", m_runtime->getCallbackType({}, m_runtime->getVoidType()),
                NomadParamDoc("The function to execute to initialize the scene.")
            ),
            defParameter(
                "postCreateFunction", m_runtime->getCallbackType({}, m_runtime->getVoidType()),
                NomadParamDoc("Function to execute once the scene is created.")
            )
        },
        m_runtime->getIntegerType(),
        NomadDoc("Creates a new scene and execute a function once the scene is created. Returns the scene id.")
    );

    const auto isInSceneId = m_runtime->registerHubNativeFunction(
        hubId,
        "isInScene",
        [this](VirtualMachine* interpreter) {

            const auto currentContext = getCurrentContext();

            if (currentContext == nullptr) {
                interpreter->setBooleanResult(false);
                return;
            }

            const auto currentScene = currentContext->getScene();

            interpreter->setBooleanResult(currentScene != nullptr);
        },
        { },
        m_runtime->getBooleanType(),
        NomadDoc("Returns true if this function is executing in a scene.")
    );

    const auto loadImageId = m_runtime->registerHubNativeFunction(
        hubId,
        "loadImage",
        [this](VirtualMachine* interpreter) {
            const auto& textureName = interpreter->getStringParameter(0)->getString();

            const auto textureFileName = textureName + ".png";

            const auto textureId = m_resourceManager->getTextures()->registerTexture(textureFileName);

            interpreter->setIdResult(textureId);
        }, {
            defParameter("imageName", m_runtime->getStringType(), NomadParamDoc("Name of the image to load.")),
        },
        m_runtime->getIntegerType(),
        NomadDoc("Loads a font from a file.")
    );

    const auto triggerId = m_runtime->registerHubNativeFunction(
        hubId,
        "trigger",
        [this](VirtualMachine* interpreter) {
            const auto eventId = DelegateId{interpreter->getIdParameter(0)};

            std::vector<RuntimeValue> args;

            const auto* event = m_runtime->getDelegateDefinition(eventId);

            if (!event) {
                log::error(NomadString("Invalid event id for game.trigger: ") + toString(eventId.id));
                return;
            }

            for (std::size_t i = 0; i < event->parameters.size(); ++i) {
                const auto& parameter = event->parameters[i];

                const auto type = m_runtime->getType(parameter.typeId);

                RuntimeValue value;

                if (type) {
                    (*type)->copyValue(&interpreter->peekStack(static_cast<NomadIndex>(i) + 1), &value);
                } else {
                    log::error("Invalid type id for event parameter: " + toString(parameter.typeId.id));
                }

                args.emplace_back(value);
            }

            dispatchEvent(DelegateDispatch {
                eventId,
                NOMAD_INVALID_ID,
                NOMAD_INVALID_ID,
                NOMAD_INVALID_ID,
                0,
                std::move(args),
            });
        }, {
            defParameter("event", m_runtime->getDelegateDispatchType(), NomadParamDoc("The event to dispatch (trigger).")),
        },
        m_runtime->getVoidType(),
        NomadDoc("Trigger a global event.")
    );

    if (
        currentSceneId.isInvalid() ||
        createSceneId.isInvalid() ||
        createSceneByNameId.isInvalid() ||
        createSceneByNameThenId.isInvalid() ||
        createSceneThenId.isInvalid() ||
        isInSceneId.isInvalid() ||
        loadImageId.isInvalid() ||
        triggerId.isInvalid()
    ) {
        raiseError("Failed to register game hub functions");
    }

}

void Game::initGameFontFunctions() {
    const auto* fontType = m_runtime->getTypeByName("Font");
    if (fontType == nullptr) {
        raiseError("Font type is not registered");
    }

    const auto loadFontId = m_runtime->registerHubNativeFunction(
        m_runtime->getHubId("game"),
        "loadFont",
        [this](VirtualMachine* interpreter) {
            const auto& fontName = interpreter->getStringParameter(0)->getString();
            const auto fontSize = interpreter->getIntegerParameter(1);

            auto* font = m_resourceManager->getFonts()->registerFont(fontName, static_cast<NomadFloat>(fontSize));
            interpreter->getResult().setObjectValue(font);
        }, {
            defParameter("fontName", m_runtime->getStringType(), NomadParamDoc("Name of the font to load.")),
            defParameter("fontSize", m_runtime->getIntegerType(), NomadParamDoc("Size of the font in point to load.")),
        },
        fontType,
        NomadDoc("Loads a font from a file and returns a Font object.")
    );
    if (loadFontId.isInvalid()) {
        raiseError("Failed to register game.loadFont");
    }
}

} // namespace nomad
