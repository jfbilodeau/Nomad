// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/Hub.hpp>

#include <nomad/script/VariableContext.hpp>

#include <utility>

namespace nomad {

Hub::Hub(NomadString name, const HubMode mode):
    m_name(std::move(name)),
    m_mode(mode),
    m_variables(std::make_shared<SimpleVariableContext>())
{}

Hub::~Hub() = default;

void Hub::shutdown() noexcept {}

const NomadString& Hub::getName() const {
    return m_name;
}

HubMode Hub::getMode() const {
    return m_mode;
}

const NomadString& Hub::getDocumentation() const {
    return m_documentation;
}

bool Hub::setSourceDocumentation(
    NomadString documentation,
    const NomadString& sourceIdentity,
    const NomadIndex declarationLine
) {
    if (
        m_documentationDeclarationLine != NOMAD_INVALID_INDEX &&
        (m_documentationSourceIdentity != sourceIdentity || m_documentationDeclarationLine != declarationLine)
    ) {
        return false;
    }

    m_documentation = std::move(documentation);
    m_documentationSourceIdentity = sourceIdentity;
    m_documentationDeclarationLine = declarationLine;

    return true;
}

const HubMember* Hub::getMember(const NomadString& name) const {
    const auto member = m_members.find(name);
    return member == m_members.end() ? nullptr : &member->second;
}

const std::unordered_map<NomadString, HubMember>& Hub::getMembers() const {
    return m_members;
}

} // namespace nomad
