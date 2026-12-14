// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#include <FixtureModuleBindings.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <fstream>
#include <utility>

namespace nomad::test {

FixtureModuleBindings::FixtureModuleBindings(NomadPath directory, NomadString failure) :
    m_directory(std::move(directory)),
    m_failure(std::move(failure)) {
}

void FixtureModuleBindings::bindImplementations(Runtime& runtime) {
    record("bind");
    if (m_failure == "bind") {
        throw NomadException("Requested implementation binding failure");
    }

    const auto id = runtime.getFunctionId("fixture.boundValue");
    if (id.isInvalid()) {
        throw NomadException("Fixture bindings require source declarations");
    }

    runtime.bindNativeFunction(id, [this](VirtualMachine* machine) {
        record("binding-invoked");
        machine->setIntegerResult(42);
    });
}

void FixtureModuleBindings::registerBindings(Runtime&) {
    record("validate");
    if (m_failure == "validate") {
        throw NomadException("Requested binding validation failure");
    }
}

void FixtureModuleBindings::releaseBindings() noexcept {
    try {
        record("release");
    } catch (const std::exception& error) {
        log::error(error.what());
    }
}

void FixtureModuleBindings::record(const NomadStringView event) const {
    std::ofstream stream(m_directory / "module-events.txt", std::ios::app);
    if (!(stream << event << '\n')) {
        throw NomadException("Failed to record module fixture binding event");
    }
}

} // namespace nomad::test
