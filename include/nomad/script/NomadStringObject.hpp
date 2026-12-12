// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

namespace nomad {

class StringType;
class VirtualMachine;

class NomadStringObject final : public NomadObject {
public:
    using TypeDescriptor = StringType;

    // The returned object has one reference. Empty strings share a single instance.
    [[nodiscard]] static NomadStringObject* create(NomadStringView text);
    [[nodiscard]] static NomadStringObject* create(const NomadChar* text);
    [[nodiscard]] static NomadStringObject* create(const NomadString& text);

    // Returns a new reference to the shared empty string.
    [[nodiscard]] static NomadStringObject* createEmpty();

    [[nodiscard]] const NomadChar* getText() const noexcept { return m_text.c_str(); }
    [[nodiscard]] NomadIndex getLength() const noexcept { return m_text.size(); }
    [[nodiscard]] NomadInteger getByteLength(VirtualMachine& machine) const;
    [[nodiscard]] NomadInteger getIndexedValue(VirtualMachine& machine, NomadInteger index) const;
    [[nodiscard]] NomadBoolean getIsEmpty(VirtualMachine& machine) const;
    [[nodiscard]] NomadInteger getLength(VirtualMachine& machine) const;
    [[nodiscard]] NomadBoolean contains(VirtualMachine& machine, const NomadString& text) const;
    [[nodiscard]] NomadBoolean endsWith(VirtualMachine& machine, const NomadString& text) const;
    [[nodiscard]] NomadBoolean startsWith(VirtualMachine& machine, const NomadString& text) const;
    [[nodiscard]] NomadString toLower(VirtualMachine& machine) const;
    [[nodiscard]] NomadString toUpper(VirtualMachine& machine) const;
    [[nodiscard]] NomadString trim(VirtualMachine& machine) const;
    [[nodiscard]] NomadString trimEnd(VirtualMachine& machine) const;
    [[nodiscard]] NomadString trimStart(VirtualMachine& machine) const;
    [[nodiscard]] NomadStringView getView() const noexcept { return m_text; }
    [[nodiscard]] const NomadString& getString() const noexcept { return m_text; }

private:
    explicit NomadStringObject(NomadString text);
    ~NomadStringObject() override = default;

    NomadString m_text;
};

using NomadStringObjectRef = Reference<NomadStringObject>;

} // namespace nomad
