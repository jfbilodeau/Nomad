// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/DelegateSignatureObject.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/Delegate.hpp>
#include <nomad/script/Type.hpp>

namespace nomad {

DelegateSignatureObject::DelegateSignatureObject(const DelegateDefinition& declaration) :
    m_declaration(declaration)
{
}

DelegateSignatureObject::~DelegateSignatureObject() = default;

const DelegateDefinition& DelegateSignatureObject::getDeclaration() const {
    return m_declaration;
}

const NomadString& DelegateSignatureObject::getName() const {
    return m_declaration.name;
}

NomadIndex DelegateSignatureObject::getParameterCount() const {
    if (m_declaration.callbackType == nullptr || !m_declaration.callbackType->isSignatureResolved()) {
        throw NomadException("Delegate signature '" + getName() + "' is unresolved");
    }

    return m_declaration.callbackType->getParameterCount();
}

NomadString DelegateSignatureObject::getReturnTypeName() const {
    if (m_declaration.callbackType == nullptr || !m_declaration.callbackType->isSignatureResolved()) {
        throw NomadException("Delegate signature '" + getName() + "' is unresolved");
    }

    return m_declaration.callbackType->getReturnType()->getSourceTypeName();
}

} // namespace nomad
