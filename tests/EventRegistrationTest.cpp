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
