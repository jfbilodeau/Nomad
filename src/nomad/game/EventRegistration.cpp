// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/EventRegistration.hpp>

#include <utility>

namespace nomad {

void EventRegistrationManager::registerSystemEvent(SystemEvent event, ClosureRef closure) {
    unregisterSystemEvent(event);

    m_registrations.emplace_back(event, std::move(closure));
}

void EventRegistrationManager::unregisterSystemEvent(SystemEvent event) {
    std::erase_if(
        m_registrations,
        [event](const EventRegistration& registration) {
            return registration.eventId == event;
        }
    );
}

ClosureRef EventRegistrationManager::getClosureForSystemEvent(const SystemEvent event) const {
    for (const auto& registration : m_registrations) {
        if (registration.eventId == event) {
            return registration.closure;
        }
    }

    return {};
}

} // nomad
