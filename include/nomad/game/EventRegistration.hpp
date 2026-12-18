// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/script/Closure.hpp>

#include <functional>
#include <vector>

namespace nomad {

enum class SystemEvent
{
    Update = 1,
    PostUpdate,
    Render,
    BeginCollision,
    EndCollision,
    BeginCollisionWith,
    EndCollisionWith,
    EnterCamera,
    ExitCamera,
};

struct EventRegistration {
    SystemEvent eventId;
    ClosureRef closure;
    NomadInteger mask;
};

class EventRegistrationManager {
public:
    EventRegistrationManager() = default;
    EventRegistrationManager(const EventRegistrationManager&) = delete;
    ~EventRegistrationManager() = default;

    void registerSystemEvent(SystemEvent event, ClosureRef closure);
    void unregisterSystemEvent(SystemEvent event);
    void unregisterMaskEvent(SystemEvent event, NomadInteger mask);
    void registerMaskEvent(SystemEvent event, ClosureRef closure, NomadInteger mask);

    [[nodiscard]]
    ClosureRef getClosureForSystemEvent(SystemEvent event) const;
    [[nodiscard]]
    ClosureRef getClosureForMaskEvent(SystemEvent event, NomadInteger mask) const;

    void enumerateRegistrations(const std::function<void(const EventRegistration&)>& callback) const;

private:
    std::vector<EventRegistration> m_registrations;
};

} // nomad
