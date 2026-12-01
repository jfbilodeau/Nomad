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

void EventRegistrationManager::registerUserEvent(const NomadString &name, ClosureRef closure) {
    unregisterUserEvent(name);

    m_registrations.emplace_back(SystemEvent::User, std::move(closure), name);
}

void EventRegistrationManager::unregisterUserEvent(const NomadString &name) {
    std::erase_if(
        m_registrations,
        [name](const EventRegistration& registration) {
            return registration.eventId == SystemEvent::User && registration.name == name;
        }
    );
}

ClosureRef EventRegistrationManager::getClosureForSystemEvent(const SystemEvent event) const {
    for (const auto& registration : m_registrations) {
        if (registration.eventId == event && registration.mask == 0) {
            return registration.closure;
        }
    }

    return {};
}

ClosureRef EventRegistrationManager::getClosureForUserEvent(const NomadString &name) const {
    for (const auto& registration : m_registrations) {
        if (registration.eventId == SystemEvent::User && registration.name == name) {
            return registration.closure;
        }
    }

    return {};
}

ClosureRef EventRegistrationManager::getClosureForMaskEvent(SystemEvent event, NomadInteger mask) const {
    for (const auto& registration : m_registrations) {
        if (registration.eventId == event && registration.mask == mask) {
            return registration.closure;
        }
    }

    return {};
}

void EventRegistrationManager::registerMaskEvent(SystemEvent event, ClosureRef closure, NomadInteger mask) {
    unregisterMaskEvent(event, mask);

    m_registrations.emplace_back(event, std::move(closure), NOMAD_EMPTY_STRING, mask);
}

void EventRegistrationManager::unregisterMaskEvent(SystemEvent event, NomadInteger mask) {
    std::erase_if(
        m_registrations,
        [event, mask](const EventRegistration& registration) {
            return registration.eventId == event && registration.mask == mask;
        }
    );
}

void EventRegistrationManager::enumerateRegistrations(const std::function<void(const EventRegistration &)> &callback) const {
    for (const auto& registration : m_registrations) {
        callback(registration);
    }
}

} // nomad
