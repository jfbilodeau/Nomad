// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <boost/test/unit_test.hpp>

#include "nomad/game/EventRegistration.hpp"

#include <nomad/script/ScriptCallable.hpp>

using namespace nomad;

BOOST_AUTO_TEST_CASE(event_registration_replaces_and_removes_system_events)
{
    ScriptFunction first(CallableId{10}, "first", "", "");
    ScriptFunction second(CallableId{11}, "second", "", "");
    const auto firstClosure = ClosureRef::adopt(new Closure(&first));
    const auto secondClosure = ClosureRef::adopt(new Closure(&second));
    EventRegistrationManager manager;

    manager.registerSystemEvent(SystemEvent::Update, firstClosure);
    BOOST_TEST(manager.getClosureForSystemEvent(SystemEvent::Update).get() == firstClosure.get());

    manager.registerSystemEvent(SystemEvent::Update, secondClosure);
    BOOST_TEST(manager.getClosureForSystemEvent(SystemEvent::Update).get() == secondClosure.get());

    manager.unregisterSystemEvent(SystemEvent::Update);
    BOOST_TEST(manager.getClosureForSystemEvent(SystemEvent::Update).get() == nullptr);
}

BOOST_AUTO_TEST_CASE(event_registration_replaces_and_removes_user_events)
{
    ScriptFunction first(CallableId{20}, "first", "", "");
    ScriptFunction second(CallableId{21}, "second", "", "");
    const auto firstClosure = ClosureRef::adopt(new Closure(&first));
    const auto secondClosure = ClosureRef::adopt(new Closure(&second));
    EventRegistrationManager manager;

    manager.registerUserEvent("interact", firstClosure);
    BOOST_TEST(manager.getClosureForUserEvent("interact").get() == firstClosure.get());

    manager.registerUserEvent("interact", secondClosure);
    BOOST_TEST(manager.getClosureForUserEvent("interact").get() == secondClosure.get());

    manager.unregisterUserEvent("interact");
    BOOST_TEST(manager.getClosureForUserEvent("interact").get() == nullptr);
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
