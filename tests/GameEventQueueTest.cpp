// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/GameEventQueue.hpp>

#include <nomad/script/ObjectFieldStorage.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/Type.hpp>

#include <boost/test/unit_test.hpp>

#include <memory>
#include <utility>
#include <vector>

using namespace nomad;

namespace {

NomadId getRemovedSceneId(const GameEvent& event) {
    return std::get<GameEventRemoveScene>(event).sceneId;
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

BOOST_AUTO_TEST_CASE(shared_field_storage_preserves_raw_field_and_adopted_value_release_hooks) {
    auto valueFreed = false;
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto typeId = manager.reserveTypeId();
    auto tracking = std::make_unique<TrackingType>(&runtime, typeId, valueFreed);
    const auto* type = tracking.get();
    BOOST_REQUIRE(manager.registerType(std::move(tracking)).isValid());
    const auto ownerId = runtime.registerClass("TrackingFieldOwner", ClassMode::Closed);
    BOOST_REQUIRE(manager.registerScriptClassVariable(ownerId, "value", type).isValid());
    {
        const ScriptObject object(runtime.getTypeByName("TrackingFieldOwner")->asClassType());
        BOOST_TEST(object.getField(0).getIntegerValue() == 0);
    }

    BOOST_TEST(!valueFreed);
    {
        const ObjectFieldStorage adopted(
            {{type, 0, 1}},
            std::vector<RuntimeValue>{RuntimeValue{NomadInteger{7}}}
        );
        BOOST_TEST(!valueFreed);
    }

    BOOST_TEST(valueFreed);
}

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
    std::vector<NomadId> processedSceneIds;

    queue.push(GameEventRemoveScene{1});
    queue.processFrame([&queue, &processedSceneIds](const GameEvent& event) {
        processedSceneIds.push_back(getRemovedSceneId(event));
        queue.push(GameEventRemoveScene{2});

        return true;
    });

    BOOST_TEST(processedSceneIds == std::vector<NomadId>{1});
    BOOST_TEST(queue.size() == 1U);

    queue.processFrame([&processedSceneIds](const GameEvent& event) {
        processedSceneIds.push_back(getRemovedSceneId(event));

        return true;
    });

    BOOST_TEST(processedSceneIds == std::vector<NomadId>({1, 2}));
    BOOST_TEST(queue.empty());
}

BOOST_AUTO_TEST_CASE(game_event_queue_requeues_unprocessed_events)
{
    GameEventQueue queue;
    auto processingAttempts = 0;

    queue.push(GameEventRemoveScene{1});
    queue.processFrame([&processingAttempts](const GameEvent& /*event*/) {
        ++processingAttempts;
        return false;
    });

    BOOST_TEST(processingAttempts == 1);
    BOOST_TEST(queue.size() == 1U);

    queue.processFrame([&processingAttempts](const GameEvent& event) {
        ++processingAttempts;
        BOOST_TEST(getRemovedSceneId(event) == 1);

        return true;
    });

    BOOST_TEST(processingAttempts == 2);
    BOOST_TEST(queue.empty());
}

BOOST_AUTO_TEST_CASE(game_event_queue_preserves_fifo_order)
{
    GameEventQueue queue;
    std::vector<NomadId> processedSceneIds;

    queue.push(GameEventRemoveScene{1});
    queue.push(GameEventRemoveScene{2});
    queue.push(GameEventRemoveScene{3});

    queue.processFrame([&processedSceneIds](const GameEvent& event) {
        processedSceneIds.push_back(getRemovedSceneId(event));

        return true;
    });

    BOOST_TEST(processedSceneIds == std::vector<NomadId>({1, 2, 3}));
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
