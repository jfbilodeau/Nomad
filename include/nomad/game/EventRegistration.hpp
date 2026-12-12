// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Closure.hpp>

#include <functional>
#include <nomad/Nomad.hpp>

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
    User = 1000,
};

struct EventRegistration {
    SystemEvent eventId;
    ClosureRef closure;
    NomadString name;
    NomadInteger mask;
};

class EventRegistrationManager {
public:
    EventRegistrationManager() = default;
    EventRegistrationManager(const EventRegistrationManager&) = delete;
    ~EventRegistrationManager() = default;

    void registerSystemEvent(SystemEvent event, ClosureRef closure);
    void unregisterSystemEvent(SystemEvent event);
    void registerUserEvent(const NomadString& name, ClosureRef closure);
    void unregisterMaskEvent(SystemEvent event, NomadInteger mask);
    void registerMaskEvent(SystemEvent event, ClosureRef closure, NomadInteger mask);
    void unregisterUserEvent(const NomadString& name);

    [[nodiscard]]
    ClosureRef getClosureForSystemEvent(SystemEvent event) const;
    [[nodiscard]]
    ClosureRef getClosureForUserEvent(const NomadString& name) const;
    [[nodiscard]]
    ClosureRef getClosureForMaskEvent(SystemEvent event, NomadInteger mask) const;

    void enumerateRegistrations(const std::function<void(const EventRegistration&)>& callback) const;

private:
    std::vector<EventRegistration> m_registrations;
};

} // nomad
