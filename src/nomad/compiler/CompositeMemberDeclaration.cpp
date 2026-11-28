// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/CompositeMemberDeclaration.hpp>

#include <utility>

namespace nomad {

CallableId CompositeMemberDeclaration::getCallableId() const {

    return m_callableId;
}

void CompositeMemberDeclaration::setCallableId(const CallableId id) {
    m_callableId = id;
}

MemberVariableId CompositeMemberDeclaration::getMemberId() const {

    return m_memberId;
}

void CompositeMemberDeclaration::setMemberId(const MemberVariableId id) {
    m_memberId = id;
}

const Expression* CompositeMemberDeclaration::getInitializer() const {

    return m_initializer.get();
}

Expression* CompositeMemberDeclaration::getInitializer() {

    return m_initializer.get();
}

void CompositeMemberDeclaration::setInitializer(std::unique_ptr<Expression> initializer) {
    m_initializer = std::move(initializer);
}

CompositeMemberDeclaration::CompositeMemberDeclaration(
    const NomadIndex line,
    const NomadIndex column,
    const CompositeMemberKind kind,
    NomadString name,
    std::vector<Parameter> parameters,
    std::vector<CompositeMemberSourceLine> sourceLines
):
    AstNode(line, column),
    m_kind(kind),
    m_name(std::move(name)),
    m_parameters(std::move(parameters)),
    m_sourceLines(std::move(sourceLines))
{}

CompositeMemberKind CompositeMemberDeclaration::getKind() const {

    return m_kind;
}

const NomadString& CompositeMemberDeclaration::getName() const {

    return m_name;
}

const std::vector<Parameter>& CompositeMemberDeclaration::getParameters() const {

    return m_parameters;
}

const std::vector<CompositeMemberSourceLine>& CompositeMemberDeclaration::getSourceLines() const {

    return m_sourceLines;
}

NomadIndex CompositeMemberDeclaration::getSetterLine() const {

    return m_setterLine;
}

void CompositeMemberDeclaration::setSetterLine(const NomadIndex line) {
    m_setterLine = line;
}

} // namespace nomad
