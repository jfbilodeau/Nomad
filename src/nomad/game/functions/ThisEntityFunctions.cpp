// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/Game.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Sprite.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

namespace nomad {

#define VARIABLE_NAME_PREFIX "this"

#define BEGIN_ENTITY_FUNCTION(FUNCTION_NAME) \
    { \
        constexpr const char* ENTITY_FUNCTION_NAME = "this." #FUNCTION_NAME; \
        m_runtime->registerNativeFunction( \
            ENTITY_FUNCTION_NAME, \

#define END_ENTITY_FUNCTION() \
        ); \
    }

#define BEGIN_ENTITY_BLOCK() \
    auto entity = getCurrentContext()->getThisEntity(); \
    if (entity == nullptr) { \
        log::warning(std::format("Cannot call {} without an entity", ENTITY_FUNCTION_NAME));  \
        return; \
    }

#define END_ENTITY_BLOCK()

#define BEGIN_SINGLE_ENTITY_BLOCK() \
    auto entity = getCurrentContext()->getThisEntity(); \
    if (entity != nullptr) { \

#define END_SINGLE_ENTITY_BLOCK(defaultValue) \
    } else { \
        log::warning(NomadString("Cannot call ") + ENTITY_FUNCTION_NAME + " without an entity"); \
        interpreter->setResult(RuntimeValue(defaultValue)); \
    }


void Game::initThisEntityAnimationFunctions() {
    const auto* completionType = m_runtime->getTypeByName("Entity.AnimationEndMessage");
    if (completionType == nullptr) {
        throw GameException("Entity animation functions require Entity.AnimationEndMessage");
    }

    BEGIN_ENTITY_FUNCTION(playAnimation)
        [this, ENTITY_FUNCTION_NAME](VirtualMachine* interpreter) {
            const auto& variant = interpreter->getStringParameter(0)->getString();
            const auto duration = interpreter->getIntegerParameter(1);
            const auto repeat = interpreter->getBooleanParameter(2);
            const auto reverse = interpreter->getBooleanParameter(3);

            BEGIN_ENTITY_BLOCK()

            entity->playAnimation(variant, duration, repeat, reverse);

            END_ENTITY_BLOCK()
        },
        {
            defParameter("variant", m_runtime->getStringType(), NomadParamDoc("Animation variant to play.")),
            defParameter("duration", m_runtime->getIntegerType(), NomadParamDoc("Number of updates per animation frame.")),
            defParameter("repeat", m_runtime->getBooleanType(), NomadParamDoc("Whether playback repeats.")),
            defParameter("reverse", m_runtime->getBooleanType(), NomadParamDoc("Whether frames play in reverse order."))
        },
        m_runtime->getVoidType(),
        NomadDoc("Plays an animation on this entity without a completion handler.")
    END_ENTITY_FUNCTION()

    BEGIN_ENTITY_FUNCTION(playAnimationAndThen)
        [this, ENTITY_FUNCTION_NAME](VirtualMachine* interpreter) {
            const auto& variant = interpreter->getStringParameter(0)->getString();
            const auto duration = interpreter->getIntegerParameter(1);
            const auto repeat = interpreter->getBooleanParameter(2);
            const auto reverse = interpreter->getBooleanParameter(3);
            const auto closure = ClosureRef(interpreter->getParameter(4).asObject<Closure>());

            BEGIN_ENTITY_BLOCK()

            entity->playAnimation(variant, duration, repeat, reverse, closure);

            END_ENTITY_BLOCK()
        },
        {
            defParameter("variant", m_runtime->getStringType(), NomadParamDoc("Animation variant to play.")),
            defParameter("duration", m_runtime->getIntegerType(), NomadParamDoc("Number of updates per animation frame.")),
            defParameter("repeat", m_runtime->getBooleanType(), NomadParamDoc("Whether playback repeats.")),
            defParameter("reverse", m_runtime->getBooleanType(), NomadParamDoc("Whether frames play in reverse order.")),
            defParameter("callback", completionType, NomadParamDoc("Message invoked with this entity as this after each cycle."))
        },
        m_runtime->getVoidType(),
        NomadDoc("Plays an animation on this entity and calls a handler when each cycle completes.")
    END_ENTITY_FUNCTION()
}

void Game::initThisEntityBodyFunctions() {
#include <nomad/game/functions/_EntityBodyFunctions.inl>
}

void Game::initThisEntityFontFunctions() {
#include <nomad/game/functions/_EntityFontFunctions.inl>
}

void Game::initThisEntityMovementFunctions() {
    const auto* arrivalType = m_runtime->getTypeByName("Entity.ArrivalMessage");
    if (arrivalType == nullptr) {
        throw GameException("Entity movement functions require Entity.ArrivalMessage");
    }

    BEGIN_ENTITY_FUNCTION(moveTo)
        [this, ENTITY_FUNCTION_NAME](const VirtualMachine* interpreter) {
            const auto x = interpreter->getFloatParameter(0);
            const auto y = interpreter->getFloatParameter(1);
            const auto speed = interpreter->getFloatParameter(2);

            BEGIN_ENTITY_BLOCK()

            entity->moveTo(x, y, speed);

            END_ENTITY_BLOCK()
        },
        {
            defParameter("x", m_runtime->getFloatType(), NomadParamDoc("Destination x coordinate.")),
            defParameter("y", m_runtime->getFloatType(), NomadParamDoc("Destination y coordinate.")),
            defParameter("speed", m_runtime->getFloatType(), NomadParamDoc("Movement speed in pixels per second."))
        },
        m_runtime->getVoidType(),
        NomadDoc("Moves this entity to a destination.")
    END_ENTITY_FUNCTION()

    BEGIN_ENTITY_FUNCTION(moveToThen)
        [this, ENTITY_FUNCTION_NAME](VirtualMachine* interpreter) {
            const auto x = interpreter->getFloatParameter(0);
            const auto y = interpreter->getFloatParameter(1);
            const auto speed = interpreter->getFloatParameter(2);
            const auto closure = ClosureRef(interpreter->getParameter(3).asObject<Closure>());

            BEGIN_ENTITY_BLOCK()

            entity->moveTo(x, y, speed, closure);

            END_ENTITY_BLOCK()
        },
        {
            defParameter("x", m_runtime->getFloatType(), NomadParamDoc("Destination x coordinate.")),
            defParameter("y", m_runtime->getFloatType(), NomadParamDoc("Destination y coordinate.")),
            defParameter("speed", m_runtime->getFloatType(), NomadParamDoc("Movement speed in pixels per second.")),
            defParameter("callback", arrivalType, NomadParamDoc("Message invoked with the arriving entity as this."))
        },
        m_runtime->getVoidType(),
        NomadDoc("Moves this entity to a destination and calls a handler on arrival.")
    END_ENTITY_FUNCTION()
}

void Game::initThisEntityFunctions() {
    log::debug("Initializing this entity functions");

#include "_EntityFunctions.inl"

    // Custom nativeFunctions
    m_runtime->registerNativeFunction(
        "this.pauseOthers",
        [this](VirtualMachine * /*interpreter*/) {
            auto context = getCurrentContext();

            auto entity = context->getThisEntity();
            auto scene = context->getScene();

            if (entity == nullptr) {
                log::info("{this.pauseOthers}: No entity in current context");

                return;
            }

            if (scene == nullptr) {
                log::info("{this.pauseOthers} No scene in current context");

                return;
            }

            scene->pauseOtherEntities(entity);
        },
        {},
        m_runtime->getVoidType(),
        NomadDoc("Pauses all other entities in the scene except `this`.")
        );
}
} // namespace nomad
