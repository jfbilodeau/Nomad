// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/CompositeDeclaration.hpp>

#include <utility>

namespace nomad {

CompositeDeclaration::CompositeDeclaration(
    const NomadIndex line,
    const NomadIndex column,
    const CompositeType* type,
    std::vector<std::unique_ptr<CompositeMemberDeclaration>> members
):
    Statement(line, column),
    m_type(type),
    m_members(std::move(members))
{
}

const CompositeType* CompositeDeclaration::getCompositeType() const {

    return m_type;
}

const std::vector<std::unique_ptr<CompositeMemberDeclaration>>& CompositeDeclaration::getMembers() const {

    return m_members;
}

NomadBoolean CompositeDeclaration::isDeclaration() const {

    return true;
}

} // namespace nomad
