// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

namespace nomad {

struct DelegateDefinition;

inline constexpr NomadStringView DELEGATE_SIGNATURE_TYPE_NAME = "system.DelegateSignature";

// Borrows a signature declaration; references must not outlive its Runtime.
class DelegateSignatureObject final : public NomadObject {
public:
    explicit DelegateSignatureObject(const DelegateDefinition& declaration);
    DelegateSignatureObject(const DelegateSignatureObject&) = delete;
    DelegateSignatureObject& operator=(const DelegateSignatureObject&) = delete;
    ~DelegateSignatureObject() override;

    [[nodiscard]] const DelegateDefinition& getDeclaration() const;
    [[nodiscard]] const NomadString& getName() const;
    [[nodiscard]] NomadIndex getParameterCount() const;
    [[nodiscard]] NomadString getReturnTypeName() const;

private:
    const DelegateDefinition& m_declaration;
};

using DelegateSignatureObjectRef = Reference<DelegateSignatureObject>;

} // namespace nomad
