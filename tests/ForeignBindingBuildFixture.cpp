// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/generated/contract/Bindings.hpp>

#include <nomad/core/Bindings.hpp>

#include <nomad/script/NomadStringObject.hpp>

#include <nomad/system/Module.hpp>
#include <nomad/system/String.hpp>

namespace {

class CounterObject final : public nomad::NomadObject {
public:
    explicit CounterObject(const nomad::NomadInteger value): m_value(value) {}

    nomad::NomadInteger m_value;
};

using CounterObjectRef = nomad::Reference<CounterObject>;

#if NOMAD_BINDING_FAILURE_CASE >= 8
class DirectStringObject final : public nomad::NomadObject {
public:
    using TypeDescriptor = nomad::StringType;
    nomad::NomadInteger getByteLength(nomad::VirtualMachine&) const { return 0; }
    nomad::NomadInteger getIndexedValue(nomad::VirtualMachine&, nomad::NomadInteger) const { return 0; }
    nomad::NomadBoolean getIsEmpty(nomad::VirtualMachine&) const { return true; }
    nomad::NomadBoolean contains(nomad::VirtualMachine&, const nomad::NomadString&) const { return false; }
    nomad::NomadBoolean endsWith(nomad::VirtualMachine&, const nomad::NomadString&) const { return false; }
    nomad::NomadString toLower(nomad::VirtualMachine&) const { return {}; }
    nomad::NomadString trim(nomad::VirtualMachine&) const { return {}; }
    nomad::NomadString trimEnd(nomad::VirtualMachine&) const { return {}; }
    nomad::NomadString trimStart(nomad::VirtualMachine&) const { return {}; }
#if NOMAD_BINDING_FAILURE_CASE == 9
    nomad::NomadFloat getLength(nomad::VirtualMachine&) const;
#elif NOMAD_BINDING_FAILURE_CASE == 10
    nomad::NomadInteger getLength(nomad::VirtualMachine&) const;
#elif NOMAD_BINDING_FAILURE_CASE >= 11
    nomad::NomadInteger getLength(nomad::VirtualMachine&) const { return 0; }
#endif
#if NOMAD_BINDING_FAILURE_CASE == 12
    nomad::NomadBoolean startsWith(nomad::VirtualMachine&, nomad::NomadString) const { return false; }
#elif NOMAD_BINDING_FAILURE_CASE == 13
    nomad::NomadBoolean startsWith(nomad::VirtualMachine&, const nomad::NomadString&) const;
#elif NOMAD_BINDING_FAILURE_CASE != 11
    nomad::NomadBoolean startsWith(nomad::VirtualMachine&, const nomad::NomadString&) const { return false; }
#endif
    nomad::NomadString toUpper(nomad::VirtualMachine&) const { return {}; }
};
#else
using DirectStringObject = nomad::NomadStringObject;
#endif

} // namespace

namespace nomad::generated::contract {

#if NOMAD_BINDING_FAILURE_CASE != 1
NomadInteger apiForeignImplementation::getCurrent(VirtualMachine&) {
    return 41;
}

NomadInteger api_CounterForeignImplementation::getValue(VirtualMachine&, const api_Counter& receiver) {
    return static_cast<CounterObject*>(receiver.getObject())->m_value;
}
#endif

#if NOMAD_BINDING_FAILURE_CASE != 2
void api_CounterForeignImplementation::setValue(
    VirtualMachine&,
    const api_Counter& receiver,
    const NomadInteger value
) {
    static_cast<CounterObject*>(receiver.getObject())->m_value = value;
}
#endif

#if NOMAD_BINDING_FAILURE_CASE != 3
NomadObject* api_CounterForeignImplementation::construct(VirtualMachine&, const NomadInteger value) {
    return new CounterObject(value);
}
#endif

#if NOMAD_BINDING_FAILURE_CASE != 4
NativeFunctionFn apiForeignImplementation::createEchoSpecialization(
    const std::vector<const Type*>&,
    const std::vector<Parameter>&,
    const Type* returnType
) {
    if (returnType->isStruct()) {
        throw NomadException("Build fixture echo requires a scalar or reference value");
    }

    return [returnType](VirtualMachine* machine) {
        RuntimeValue result;
        returnType->copyValue(&machine->getParameter(0), &result);
        machine->setResult(result);
    };
}
#endif

api_Counter apiForeignImplementation::invokeEchoCounter(
    VirtualMachine&,
    const api_Counter& value,
    const NomadInteger
) {
    return value;
}

#if NOMAD_BINDING_FAILURE_CASE != 14
NomadString api_CounterForeignImplementation::invokeGetIndexedValue(
    VirtualMachine&,
    const api_Counter& receiver,
    const NomadInteger index
) {
    return toString(static_cast<CounterObject*>(receiver.getObject())->m_value + index);
}
#endif

Array1dObjectRef apiForeignImplementation::invokeEchoArray(
    VirtualMachine&,
    const Array1dObjectRef& values,
    const NomadInteger
) {
    return values;
}

#if NOMAD_BINDING_FAILURE_CASE != 5
NomadString apiForeignImplementation::invokeTransform(VirtualMachine&, const NomadString& value) {
    return value;
}
#endif

#if NOMAD_BINDING_FAILURE_CASE == 6
NomadFloat apiForeignImplementation::invokeTransform(VirtualMachine&, const NomadInteger value) {
    return static_cast<NomadFloat>(value);
}
#else
NomadInteger apiForeignImplementation::invokeTransform(VirtualMachine&, const NomadInteger value) {
    return value + 1;
}
#endif

#if NOMAD_BINDING_FAILURE_CASE != 7
NomadInteger api_CounterForeignImplementation::invokeIncrement(
    VirtualMachine&,
    const api_Counter& receiver,
    const NomadInteger amount
) {
    auto& value = static_cast<CounterObject*>(receiver.getObject())->m_value;
    value += amount;

    return value;
}
#endif

} // namespace nomad::generated::contract

NOMAD_MODULE_EXPORT void bindDirectStringFixture(nomad::Runtime& runtime) {
    nomad::generated::core::bindStringMembers<DirectStringObject>(runtime);
}

NOMAD_MODULE_EXPORT void configureModule(nomad::ModuleContext* context, nomad::ModuleCallbacks*) {
    nomad::generated::contract::configureBindings(*context);
}
