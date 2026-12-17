// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>
#include <nomad/log/Logger.hpp>

#include <nomad/geometry/Point.hpp>
#include <nomad/geometry/PointF.hpp>

#include <nomad/game/Color.hpp>
#include <nomad/game/GameEvent.hpp>
#include <nomad/game/GameEventQueue.hpp>
#include <nomad/game/GameExecutionContext.hpp>
#include <nomad/game/GameOptions.hpp>
#include <nomad/game/InputManager.hpp>

#include <nomad/script/Callable.hpp>
#include <nomad/script/Closure.hpp>
#include <nomad/script/Reference.hpp>
#include <nomad/script/RuntimeValue.hpp>
#include <nomad/script/Variable.hpp>

#include <SDL3/SDL.h>

#include <array>
#include <functional>
#include <memory>
#include <span>

namespace nomad {

// Forward declarations
class Array1dObject;
class DebugConsole;
class Canvas;
class ThisEntityVariableContext;
class InputManager;
class Runtime;
class Resource;
class ResourceManager;
class Scene;
class ScriptFunction;
class Interpreter;
class VirtualMachine;
class WindowObject;
struct PreparedSpriteBatch;

using WindowObjectRef = Reference<WindowObject>;
using Array1dObjectRef = Reference<Array1dObject>;

namespace generated::game {
class Audio;
class Font;
class Image;
class game_Scene;
class game_SceneCallback;
class game_SelectPredicate;
}

class GameException final : public NomadException {
public:
    explicit GameException(const NomadString& message) : NomadException(message) {}
};

constexpr NomadFloat DEBUG_CONSOLE_MINIMUM_SCALE = 0.8f;
constexpr NomadFloat DEBUG_CONSOLE_MAXIMUM_SCALE = 2.0f;
constexpr NomadFloat DEBUG_CONSOLE_DEFAULT_SCALE = 1.25f;

const NomadString DEBUG_CONSOLE_VISIBLE_VARIABLE = "game.debug.console.visible";
const NomadString DEBUG_CONSOLE_SCALE_VARIABLE = "game.debug.console.scale";
// Keep the persisted key; the script property is game.debug.draw.
const NomadString DEBUG_DRAW_VISIBLE_VARIABLE = "game.debug.draw.visible";

class Game {
public:
    // Creates a fully initialized engine against SDL's dummy video and audio drivers: no display
    // server or visible window, but a valid window, renderer and canvas. Script-declared APIs
    // require their module sources and the corresponding binding phase.
    [[nodiscard]] static std::unique_ptr<Game> createHeadless(Runtime* runtime, GameOptions options);

    [[nodiscard]] static std::unique_ptr<Game> createForRuntime(
        Runtime* runtime,
        GameOptions options,
        bool headless
    );

    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;
    ~Game();

    [[nodiscard]] Runtime* getRuntime() const;
    [[nodiscard]] const Interpreter& getInterpreter() const;
    [[nodiscard]] VirtualMachine& getVirtualMachine() const;
    void setVirtualMachine(VirtualMachine& machine);
    void registerBodyFunctions();
    void registerFontFunctions();
    [[nodiscard]] std::function<void()> createAudioCompletionCallback(ClosureRef closure);
    [[nodiscard]] generated::game::Audio loadAudio(
        VirtualMachine& machine,
        const NomadString& audioName
    );
    [[nodiscard]] generated::game::Font loadFont(
        VirtualMachine& machine,
        const NomadString& fontName,
        NomadInteger fontSize
    );
    [[nodiscard]] generated::game::Image loadImage(
        VirtualMachine& machine,
        const NomadString& imageName
    );
    [[nodiscard]] Canvas* getCanvas() const;
    [[nodiscard]] ResourceManager* getResources() const;

    [[nodiscard]] NomadFloat getVolume(VirtualMachine& machine) const;
    void setVolume(VirtualMachine& machine, NomadFloat volume);

    void setDebug(bool debug);
    [[nodiscard]] bool isDebug() const;

    [[nodiscard]] const VariableMap* getSceneVariables() const;
    [[nodiscard]] const VariableMap* getEntityVariables() const;

    void setWindowSize(NomadInteger width, NomadInteger height);
    [[nodiscard]] const Point& getWindowSize() const;

    void centerWindow() const;

    void setResolution(NomadInteger width, NomadInteger height);
    [[nodiscard]] const Point& getResolution() const;

    void setFps(NomadIndex fps);
    [[nodiscard]]
    NomadIndex getFps() const;

    [[nodiscard]] const NomadString& getOrganization() const;
    void setOrganization(const NomadString& organization);
    [[nodiscard]] NomadString getOrganization(VirtualMachine& machine) const;
    void setOrganization(VirtualMachine& machine, const NomadString& organization);

    [[nodiscard]] const NomadString& getName() const;
    void setName(const NomadString& name);
    [[nodiscard]] NomadString getName(VirtualMachine& machine) const;
    void setName(VirtualMachine& machine, const NomadString& name);

    [[nodiscard]] NomadString getResourcePath() const;
    [[nodiscard]] NomadString getStatePath() const;
    [[nodiscard]] NomadString getSavePath() const;
    [[nodiscard]] NomadString getSettingsPath() const;

    [[nodiscard]] NomadString makeResourcePath(const NomadString& resourceName) const;
    [[nodiscard]] NomadString makeStatePath(const NomadString& stateName) const;
    [[nodiscard]] NomadString makeSavePath(const NomadString& saveName) const;
    [[nodiscard]] NomadString makeSettingsPath(const NomadString& settingsName) const;

    [[nodiscard]] bool fileExists(const NomadString& fileName) const;
    void deleteFile(const NomadString& fileName) const;

    // Debug settings. Changes are saved to `debug.json` automatically.
    void setDebugConsoleVisible(bool visible);
    [[nodiscard]] bool isDebugConsoleVisible() const;
    [[nodiscard]] bool getDebugConsoleVisible(VirtualMachine& machine);
    void setDebugConsoleScale(NomadFloat scale);
    [[nodiscard]] NomadFloat getDebugConsoleScale() const;
    [[nodiscard]] NomadFloat getDebugConsoleScale(VirtualMachine& machine);
    void setDebugDrawVisible(bool visible);
    [[nodiscard]] bool isDebugDrawVisible() const;
    [[nodiscard]] bool getDebugDrawVisible(VirtualMachine& machine);

    void run();
    void quit();
    void loadSprites();
    void executeEntry();
    void onEntryExecuted();
    void releaseScriptState();
    void setExitHandler(
        std::function<void()> requestExit,
        std::function<bool()> pollExit
    );

    [[nodiscard]] uint64_t getUpdateDuration() const;
    [[nodiscard]] uint64_t getRenderDuration() const;

    [[nodiscard]] CallableId getFunctionId(const NomadString& functionName) const;
    void executeFunction(CallableId functionId, Scene* scene, Entity* thisEntity, Entity* otherEntity = nullptr);
    void executeFunction(CallableId functionId, Scene* scene, Entity* entity, const std::vector<RuntimeValue>& args, RuntimeValue& returnValue);
    void executeFunction(CallableId functionId, Scene* scene, Entity* entity, const std::vector<Entity*>& others, const std::vector<RuntimeValue>& args);
    void executeFunction(CallableId functionId, Scene* scene, Entity* entity, const std::vector<Entity*>& others, const std::vector<RuntimeValue>& args, RuntimeValue& returnValue);
    void executeFunction(const Closure* closure, Scene* scene, Entity* entity, const std::vector<Entity*>& others = {}, const std::vector<RuntimeValue>& args = {});
    void executeFunction(
        const Closure& closure,
        Scene* scene,
        Entity* entity,
        std::span<const InterpreterValue> arguments
    );
    // The caller owns the copy placed in `returnValue` and must free it through the function's return type.
    void executeFunction(const Closure* closure, Scene* scene, Entity* entity, const std::vector<Entity*>& others, const std::vector<RuntimeValue>& args, RuntimeValue& returnValue);

    [[nodiscard]] Array1dObjectRef select(
        VirtualMachine& machine,
        const generated::game::game_SelectPredicate& predicate
    );

    NomadId createScene(
        const NomadString& sceneName,
        ClosureRef initClosure,
        ClosureRef postCreateClosure = nullptr
    );
    [[nodiscard]] NomadInteger createSceneByNameThen(
        VirtualMachine& machine,
        const NomadString& functionName,
        const generated::game::game_SceneCallback& postCreateFunction
    );
    [[nodiscard]] NomadInteger createSceneThen(
        VirtualMachine& machine,
        const generated::game::game_SceneCallback& function,
        const generated::game::game_SceneCallback& postCreateFunction
    );
    void removeScene(const Scene* scene);
    [[nodiscard]] Scene* getSceneById(NomadId id) const;
    [[nodiscard]] Scene* getSceneByName(const NomadString& name) const;
    void forEachScene(const std::function<void(Scene*)>& callback) const;

    NomadId addEntityToScene(
        NomadId sceneId,
        ClosureRef initClosure,
        NomadFloat x,
        NomadFloat y,
        NomadFloat width,
        NomadFloat height,
        NomadInteger layer,
        const NomadString& text,
        ClosureRef postCreateClosure = nullptr
    );
    void removeEntityFromScene(NomadId sceneId, NomadId entityId);

    void dispatchEvent(DelegateDispatch dispatch);
    void triggerEvent(const NomadString& eventName);
    void triggerSceneEvent(NomadId sceneId, const NomadString& eventName);
    void triggerSceneLayerEvent(NomadId sceneId, NomadInteger layerNumber, const NomadString& eventName);
    void triggerEntityEvent(NomadId sceneId, NomadId entityId, const NomadString& eventName, std::vector<RuntimeValue> args = {});
    void triggerEntityEvent(
        DelegateId eventId,
        NomadId sceneId,
        NomadId entityId,
        std::vector<RuntimeValue> args
    );
    void scheduleEntityEvent(NomadId sceneId, NomadId entityId, NomadInteger frameCount, NomadBoolean repeat, const NomadString& eventName);
    void scheduleEntityCallback(NomadId sceneId, NomadId entityId, NomadInteger frameCount, NomadBoolean repeat, ClosureRef callback);

    [[nodiscard]] bool running() const;
    [[nodiscard]] bool isPaused() const;

    void pause();
    void resume();

    [[nodiscard]] NomadInteger getTicks() const;

    void setClearColor(const Color& color);
    [[nodiscard]] const Color& getClearColor() const;
    void setClearColor(VirtualMachine& machine, NomadInteger color);
    [[nodiscard]] NomadInteger getClearColor(VirtualMachine& machine) const;

    [[nodiscard]] GameExecutionContext* getCurrentContext();
    [[nodiscard]] const GameExecutionContext* getCurrentContext() const;
    [[nodiscard]] bool isInScene(VirtualMachine& machine) const;
    [[nodiscard]] generated::game::game_Scene scene(VirtualMachine& machine);

    void setLanguage(const NomadString& languageCode);
    [[nodiscard]] const NomadString& getLanguage() const;
    NomadString& getText(const NomadString& key, NomadString& text) const;

    [[noreturn]] void raiseError(const NomadString& message);

private:
    explicit Game(GameOptions options);

    void initialize();
    void initializeHeadless();

    void initEngine();
    void initSdl();
    void initSdlHeadless();
    void showSplashImage();
    void initSdlTtf();
    void initResourcePath();
    void initText() const;
    [[nodiscard]] bool tryInitText() const;
    void initRuntime();
    void initWindowCallbacks();

    void initObjects();

    void initEvents() const;

    void initEnums();
    void initConstants() const;

    void initFunctions();
    void initGameFunctions();
    void initGameFontFunctions();
    void initInputFunctions();
    void initOtherEntityBodyFunctions();
    void initOtherEntityFontFunctions();
    void initOtherEntityFunctions();
    void initSceneFunctions();
    void initThisEntityBodyFunctions();
    void initThisEntityFontFunctions();
    void initThisEntityFunctions();
    void initWindowFunctions();
    void initWindowProperties();
    void setWindowTitle(const NomadString& title);
    void initVariableContext();
    void initResourceManager();

    // Init dynamic variables
    void initDynamicVariables();
    void initInputDynamicVariables();
    void initOtherDynamicVariables();
    void initOtherFontDynamicVariables();
    void initThisDynamicVariables();
    void initThisFontDynamicVariables();

    void initDebugConsole();

    [[nodiscard]] NomadString getDebugSettingsFilePath() const;
    void ensureDebugSettingsLoaded();
    void loadDebugSettings();
    void saveDebugSettings() const;
    void applyDebugConsoleVisible(bool visible);
    void applyDebugConsoleScale(NomadFloat scale);
    void applyDebugDrawVisible(bool visible);

    void createPathToFile(const NomadString& fileName) const;
    void loadTextIntoConst(const NomadString& languageCode) const;

    [[nodiscard]] NomadIndex loadAudio();
    [[nodiscard]] PreparedSpriteBatch prepareSprites();

    void render(Canvas* canvas) const;
    void update();

    void processGameEvents();
    [[nodiscard]]
    bool processGameEventCreateScene(const GameEventCreateScene& event);
    [[nodiscard]]
    bool processGameEventRemoveScene(const GameEventRemoveScene& event);
    [[nodiscard]]
    bool processGameEventCreateEntity(const GameEventCreateEntity& event);
    [[nodiscard]]
    bool processGameDispatchEvent(const GameEventDispatch& event) const;
    [[nodiscard]]
    bool processGameEventTriggerEvent(const GameEventTriggerEvent& event) const;
    [[nodiscard]]
    bool processGameEventRemoveEntity(const GameEventRemoveEntity& event) const;
    [[nodiscard]]
    bool processGameEventTriggerSceneEvent(const GameEventTriggerSceneEvent& event) const;
    [[nodiscard]]
    bool processGameEventTriggerSceneLayerEvent(const GameEventTriggerSceneLayerEvent& event) const;
    [[nodiscard]]
    bool processGameEventTriggerEntityEvent(const GameEventTriggerEntityEvent& event) const;
    [[nodiscard]]
    bool processGameEventTriggerEntityCallback(const GameEventTriggerEntityCallback& event);

    void processInput(SDL_KeyboardEvent& event);
    [[nodiscard]] bool processSystemInput(const SDL_KeyboardEvent& event);
    void processInput(SDL_MouseButtonEvent& event);
    void processInput(SDL_GamepadButtonEvent& event) const;
    void dispatchInputEvent(const InputEvent& event) const;
    void executeWindowCallback(const ClosureRef& callback, const std::vector<RuntimeValue>& args = {});

    [[nodiscard]] NomadId getNextSceneId();
    // The current scene being processed
    [[nodiscard]] Scene* getCurrentScene() const;

    NomadString m_title = "Nomad";
    Point m_resolution = {800, 600};
    Point m_windowSize = m_resolution;
    NomadInteger m_fps = 30;

    const VariableMap* m_sceneVariableMap = nullptr;
    const VariableMap* m_thisEntityVariableMap = nullptr;
    const VariableMap* m_otherEntityVariableMap = nullptr;

    bool m_debugSettingsLoaded = false;
    bool m_debugConsoleVisible = false;
    NomadFloat m_debugConsoleScale = DEBUG_CONSOLE_DEFAULT_SCALE;
    bool m_debugDrawVisible = false;

    PointF m_mousePosition;
    struct MouseButtonState {
        bool pressed = false;
        bool held = false;
        bool released = false;
    };
    std::array<MouseButtonState, 5> m_mouseButtonState = {
        MouseButtonState{},
        MouseButtonState{},
        MouseButtonState{},
    };

    PointF m_mouseLastPosition;
    std::unique_ptr<ResourceManager> m_resourceManager;

    NomadId m_sceneIdCounter = 0;
    std::vector<std::unique_ptr<Scene>> m_scenes;

    NomadString m_organization;
    NomadString m_name;

    GameOptions m_options;
    bool m_running = false;
    bool m_paused = false;
    std::function<void()> m_requestExit;
    std::function<bool()> m_pollExit;

    SDL_Window* m_window = nullptr;
    WindowObjectRef m_windowObject;
    SDL_Renderer* m_renderer = nullptr;
    bool m_sdlTtfInitialized = false;
    std::unique_ptr<Canvas> m_canvas;
    Color m_clearColor = Colors::White;
    // Using shared pointers for window event closures to allows closures to be replaced in the event handler.
    ClosureRef m_onWindowResize;
    ClosureRef m_onWindowMove;
    ClosureRef m_onWindowGainFocus;
    ClosureRef m_onWindowLoseFocus;
    ClosureRef m_onWindowMaximize;
    ClosureRef m_onWindowMinimize;
    ClosureRef m_onWindowRestore;
    ClosureRef m_onWindowClose;

    // Performance
    NomadInteger m_currentFrame = 0;
    uint64_t m_renderDuration = 0;
    uint64_t m_updateDuration = 0;

    InputManager* m_inputManager = nullptr;

    std::unique_ptr<DebugConsole> m_debugConsole;

    Runtime* m_runtime = nullptr;
    VirtualMachine* m_virtualMachine = nullptr;
    std::unique_ptr<Interpreter> m_interpreter;
    GameExecutionContext m_currentContext;

    NomadString m_language = "en";

    GameEventQueue m_eventQueue;
};

} // nomad
