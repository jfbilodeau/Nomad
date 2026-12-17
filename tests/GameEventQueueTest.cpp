// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/test/unit_test.hpp>

#include "nomad/game/GameEventQueue.hpp"
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include "nomad/script/Type.hpp"

#include <memory>
#include <utility>
#include <vector>

using namespace nomad;

namespace {

const NomadString& getEventName(const GameEvent& event) {
    return std::get<GameEventTriggerEvent>(event).eventName;
}

class TrackingType final : public ValueType {
public:
    TrackingType(Runtime* runtime, TypeId id, bool& valueFreed):
        ValueType(runtime, id),
        m_valueFreed(valueFreed)
    {}

    void initValue(RuntimeValue* value) const override {
        *value = RuntimeValue{};
    }

    [[nodiscard]] NomadString getTypeName() const override {
        return "tracking";
    }

    void freeValue(RuntimeValue* /*value*/) const noexcept override {
        m_valueFreed = true;
    }

    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override {
        *destinationValue = *sourceValue;
    }

    void toString(const RuntimeValue* /*value*/, NomadString& string) const override {
        string = "tracking";
    }

private:
    bool& m_valueFreed;
};

} // namespace

BOOST_AUTO_TEST_CASE(game_event_queue_releases_only_its_reference_to_retained_closures) {
    for (const auto entity : {false, true}) {
        for (const auto processed : {false, true}) {
            auto valueFreed = false;
            const auto runtimeOwner = Runtime::create();
            auto& runtime = *runtimeOwner;
            TrackingType trackingType(&runtime, TypeId::INVALID, valueFreed);
            ScriptFunction function(CallableId{0}, "initializer", "initializer.nomad", "");
            function.createCapture(VariableId{0}, "capture", &trackingType);
            ClosureRef retained;
            {
                GameEventQueue queue;
                auto initializer = ClosureRef::adopt(new Closure(&function, std::vector<RuntimeValue>{RuntimeValue{0}}));
                retained = initializer;
                if (entity) {
                    queue.push(GameEventCreateEntity{1, 1, std::move(initializer), 0.0, 0.0, 0.0, 0.0, 0, "", {}});
                } else {
                    queue.push(GameEventCreateScene{1, "scene", std::move(initializer), {}});
                }

                queue.processFrame([processed](const GameEvent&) {
                    return processed;
                });
                BOOST_TEST(!valueFreed);
            }

            BOOST_TEST(!valueFreed);
            BOOST_TEST(retained->getCaptureCount() == 1U);
            retained.reset();
            BOOST_TEST(valueFreed);
        }
    }
}

BOOST_AUTO_TEST_CASE(game_event_queue_processes_only_start_of_frame_events)
{
    GameEventQueue queue;
    std::vector<NomadString> processedNames;

    queue.push(GameEventTriggerEvent{"first"});
    queue.processFrame([&queue, &processedNames](const GameEvent& event) {
        processedNames.push_back(getEventName(event));
        queue.push(GameEventTriggerEvent{"second"});
        return true;
    });

    BOOST_TEST(processedNames == std::vector<NomadString>{"first"});
    BOOST_TEST(queue.size() == 1U);

    queue.processFrame([&processedNames](const GameEvent& event) {
        processedNames.push_back(getEventName(event));
        return true;
    });

    BOOST_TEST(processedNames == std::vector<NomadString>({"first", "second"}));
    BOOST_TEST(queue.empty());
}

BOOST_AUTO_TEST_CASE(game_event_queue_requeues_unprocessed_events)
{
    GameEventQueue queue;
    auto processingAttempts = 0;

    queue.push(GameEventTriggerEvent{"deferred"});
    queue.processFrame([&processingAttempts](const GameEvent& /*event*/) {
        ++processingAttempts;
        return false;
    });

    BOOST_TEST(processingAttempts == 1);
    BOOST_TEST(queue.size() == 1U);

    queue.processFrame([&processingAttempts](const GameEvent& event) {
        ++processingAttempts;
        BOOST_TEST(getEventName(event) == "deferred");
        return true;
    });

    BOOST_TEST(processingAttempts == 2);
    BOOST_TEST(queue.empty());
}

BOOST_AUTO_TEST_CASE(game_event_queue_preserves_typed_event_dispatch_when_deferred)
{
    const auto runtime = Runtime::create();
    GameEventQueue queue;
    const auto eventId = DelegateId{42};
    queue.push(GameEventDispatch{DelegateDispatch{
        eventId, 3, 2, 7, 5,
        {InterpreterValue(runtime->getIntegerType(), RuntimeValue{NomadInteger{19}})}
    }});

    auto attempts = 0;
    const auto process = [&](const GameEvent& event) {
        const auto* payload = std::get_if<GameEventDispatch>(&event);
        BOOST_REQUIRE(payload != nullptr);
        const auto& dispatch = payload->dispatch;
        BOOST_TEST(dispatch.delegateId == eventId);
        BOOST_TEST(dispatch.sceneId == 3);
        BOOST_TEST(dispatch.layerId == 2);
        BOOST_TEST(dispatch.entityId == 7);
        BOOST_TEST(dispatch.mask == 5);
        BOOST_REQUIRE(dispatch.arguments.size() == 1U);
        BOOST_TEST(dispatch.arguments.front().getValue().getIntegerValue() == 19);
        return ++attempts == 2;
    };
    queue.processFrame(process);
    BOOST_TEST(queue.size() == 1U);
    queue.processFrame(process);
    BOOST_TEST(attempts == 2);
    BOOST_TEST(queue.empty());
}

BOOST_AUTO_TEST_CASE(game_event_queue_owns_typed_payloads_until_completion_failure_or_cancellation) {
    const auto runtime = Runtime::create();
    const auto* type = runtime->getStringType();
    for (auto outcome = 0; outcome < 3; ++outcome) {
        auto source = RuntimeValue{NomadString{"queued payload"}};
        const RuntimeValueGuard sourceOwner(*type, &source);
        auto* text = source.getStringObject();
        {
            GameEventQueue queue;
            {
                DelegateDispatch dispatch{
                    DelegateId{42}, 3, 2, 7, 0, {InterpreterValue(type, source)}
                };
                queue.push(GameEventDispatch{dispatch});
                queue.push(GameEventDispatch{std::move(dispatch)});
            }

            BOOST_TEST(text->getReferenceCount() == 3U);
            queue.processFrame([&](const GameEvent& event) {
                const auto& arguments = std::get<GameEventDispatch>(event).dispatch.arguments;
                BOOST_REQUIRE(arguments.size() == 1U);
                BOOST_TEST(arguments.front().getValue().getStringObject()->getString() == "queued payload");

                return false;
            });
            BOOST_TEST(text->getReferenceCount() == 3U);
            if (outcome == 1) {
                queue.processFrame([](const GameEvent&) {
                    return true;
                });
                BOOST_TEST(queue.empty());
                BOOST_TEST(text->getReferenceCount() == 1U);
            } else if (outcome == 2) {
                BOOST_CHECK_EXCEPTION(
                    queue.processFrame([](const GameEvent&) -> bool {
                        throw NomadException("Expected queued payload failure");
                    }),
                    NomadException,
                    [](const NomadException& error) {
                        return NomadString{error.what()} == "Expected queued payload failure";
                    }
                );
                BOOST_TEST(queue.size() == 1U);
                BOOST_TEST(text->getReferenceCount() == 2U);
            }
        }

        BOOST_TEST(text->getReferenceCount() == 1U);
    }
}

BOOST_AUTO_TEST_CASE(game_event_queue_preserves_fifo_order)
{
    GameEventQueue queue;
    std::vector<NomadString> processedNames;

    queue.push(GameEventTriggerEvent{"first"});
    queue.push(GameEventTriggerEvent{"second"});
    queue.push(GameEventTriggerEvent{"third"});

    queue.processFrame([&processedNames](const GameEvent& event) {
        processedNames.push_back(getEventName(event));
        return true;
    });

    BOOST_TEST(processedNames == std::vector<NomadString>({"first", "second", "third"}));
    BOOST_TEST(queue.empty());
}

BOOST_AUTO_TEST_CASE(game_event_queue_releases_queued_closure_references)
{
    auto valueFreed = false;
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    TrackingType trackingType(&runtime, TypeId::INVALID, valueFreed);
    ScriptFunction function(CallableId{0}, "function", "function.nomad", "");
    function.createCapture(VariableId{0}, "capture", &trackingType);

    {
        GameEventQueue queue;
        std::vector<RuntimeValue> captures{RuntimeValue{0}};
        auto closure = ClosureRef::adopt(new Closure(&function, std::move(captures)));

        queue.push(GameEventCreateScene{1, "scene", nullptr, std::move(closure)});

        BOOST_TEST(!valueFreed);
        BOOST_TEST(queue.size() == 1U);
    }

    BOOST_TEST(valueFreed);
}

BOOST_AUTO_TEST_CASE(game_event_queue_retains_initializer_captures_until_completion_or_cancellation) {
    for (const auto entity : {false, true}) {
        for (const auto processed : {false, true}) {
            auto valueFreed = false;
            const auto runtimeOwner = Runtime::create();
            auto& runtime = *runtimeOwner;
            TrackingType trackingType(&runtime, TypeId::INVALID, valueFreed);
            ScriptFunction function(CallableId{0}, "initializer", "initializer.nomad", "");
            function.createCapture(VariableId{0}, "capture", &trackingType);
            {
                GameEventQueue queue;
                auto initializer = ClosureRef::adopt(new Closure(&function, std::vector<RuntimeValue>{RuntimeValue{0}}));
                if (entity) {
                    queue.push(GameEventCreateEntity{1, 1, std::move(initializer), 0.0, 0.0, 0.0, 0.0, 0, "", {}});
                } else {
                    queue.push(GameEventCreateScene{1, "scene", std::move(initializer), {}});
                }

                queue.processFrame([](const GameEvent&) { return false; });
                BOOST_TEST(!valueFreed);
                if (processed) {
                    queue.processFrame([](const GameEvent&) { return true; });
                    BOOST_TEST(valueFreed);
                }
            }

            BOOST_TEST(valueFreed);
        }
    }
}
