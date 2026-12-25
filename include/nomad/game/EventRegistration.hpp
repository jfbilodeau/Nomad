// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/script/Closure.hpp>

#include <functional>
#include <vector>

namespace nomad {

enum class SystemEvent
{
    PostUpdate = 1,
    Render,
    EnterCamera,
    ExitCamera,
};

struct EventRegistration {
    SystemEvent eventId;
    ClosureRef closure;
};

class EventRegistrationManager {
public:
    EventRegistrationManager() = default;
    EventRegistrationManager(const EventRegistrationManager&) = delete;
    ~EventRegistrationManager() = default;

    void registerSystemEvent(SystemEvent event, ClosureRef closure);
    void unregisterSystemEvent(SystemEvent event);

    [[nodiscard]]
    ClosureRef getClosureForSystemEvent(SystemEvent event) const;

private:
    std::vector<EventRegistration> m_registrations;
};

} // nomad
