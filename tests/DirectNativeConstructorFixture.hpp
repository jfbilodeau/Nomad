// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ClassType.hpp>
#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

namespace nomad::test {

class DirectNativeConstructorType final : public ClassType {
public:
    DirectNativeConstructorType(Runtime* runtime, TypeId id):
        ClassType(runtime, id, "NativeCounter", ClassMode::Closed)
    {}
};

class DirectNativeConstructorFixture final : public NomadObject {
public:
    using TypeDescriptor = DirectNativeConstructorType;

    [[nodiscard]] static DirectNativeConstructorFixture* create(VirtualMachine& machine);
#if NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE == 2
    [[nodiscard]] static NomadObject* create(
        VirtualMachine& machine,
        NomadInteger value,
        const NomadString& label
    );
#elif NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE == 3
    [[nodiscard]] static DirectNativeConstructorFixture* create(
        const VirtualMachine& machine,
        NomadInteger value,
        const NomadString& label
    );
#elif NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE == 4
    [[nodiscard]] static DirectNativeConstructorFixture* create(
        VirtualMachine& machine,
        NomadInteger value,
        NomadString label
    );
#elif NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE != 1
    [[nodiscard]] static DirectNativeConstructorFixture* create(
        VirtualMachine& machine,
        NomadInteger value,
        const NomadString& label
    );
#endif

    [[nodiscard]] NomadInteger getValue(VirtualMachine& machine) const;
    [[nodiscard]] NomadString getLabel(VirtualMachine& machine) const;
    void setValue(VirtualMachine& machine, NomadInteger value);
#if NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE == 6
    [[nodiscard]] NomadInteger advance(const VirtualMachine& machine, NomadInteger amount);
#elif NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE == 7
    [[nodiscard]] NomadFloat advance(VirtualMachine& machine, NomadInteger amount);
#else
    [[nodiscard]] NomadInteger advance(VirtualMachine& machine, NomadInteger amount);
#endif

private:
    DirectNativeConstructorFixture(NomadInteger value, NomadString label);

    NomadInteger m_value;
    NomadString m_label;
};

using DirectNativeConstructorFixtureRef = Reference<DirectNativeConstructorFixture>;

} // namespace nomad::test
