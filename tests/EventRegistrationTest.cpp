// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/EventRegistration.hpp>

#include <nomad/script/ScriptCallable.hpp>

#include <boost/test/unit_test.hpp>

using namespace nomad;

BOOST_AUTO_TEST_CASE(event_registration_replaces_and_removes_system_events)
{
    ScriptFunction first(CallableId{10}, "first", "", "");
    ScriptFunction second(CallableId{11}, "second", "", "");
    const auto firstClosure = ClosureRef::adopt(new Closure(&first));
    const auto secondClosure = ClosureRef::adopt(new Closure(&second));
    EventRegistrationManager manager;

    manager.registerSystemEvent(SystemEvent::EnterCamera, firstClosure);
    BOOST_TEST(manager.getClosureForSystemEvent(SystemEvent::EnterCamera).get() == firstClosure.get());

    manager.registerSystemEvent(SystemEvent::EnterCamera, secondClosure);
    BOOST_TEST(manager.getClosureForSystemEvent(SystemEvent::EnterCamera).get() == secondClosure.get());

    manager.unregisterSystemEvent(SystemEvent::EnterCamera);
    BOOST_TEST(manager.getClosureForSystemEvent(SystemEvent::EnterCamera).get() == nullptr);
}

BOOST_AUTO_TEST_CASE(event_registration_removes_only_the_requested_mask_event)
{
    ScriptFunction first(CallableId{30}, "first", "", "");
    ScriptFunction second(CallableId{31}, "second", "", "");
    const auto firstClosure = ClosureRef::adopt(new Closure(&first));
    const auto secondClosure = ClosureRef::adopt(new Closure(&second));
    EventRegistrationManager manager;

    manager.registerMaskEvent(SystemEvent::BeginCollision, firstClosure, 1);
    manager.registerMaskEvent(SystemEvent::BeginCollision, secondClosure, 2);

    manager.unregisterMaskEvent(SystemEvent::BeginCollision, 1);

    BOOST_TEST(manager.getClosureForMaskEvent(SystemEvent::BeginCollision, 1).get() == nullptr);
    BOOST_TEST(manager.getClosureForMaskEvent(SystemEvent::BeginCollision, 2).get() == secondClosure.get());
}
