// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/ScriptCallableBase.hpp>

#include <initializer_list>
#include <utility>

namespace nomad {

ScriptCallableBase::ScriptCallableBase(NomadString path, NomadString source):
    m_path(std::move(path)),
    m_source(std::move(source)),
    m_relativeSourcePath(m_path)
{}

ScriptCallableBase::~ScriptCallableBase() = default;

const NomadString& ScriptCallableBase::getPath() const {
    return m_path;
}

const NomadString& ScriptCallableBase::getSourceCode() const {
    return m_source;
}

const NomadString& ScriptCallableBase::getSourceModule() const {
    return m_sourceModule;
}

const NomadString& ScriptCallableBase::getRelativeSourcePath() const {
    return m_relativeSourcePath;
}

void ScriptCallableBase::setSourceProvenance(NomadString module, NomadString relativePath) {
    m_sourceModule = std::move(module);
    m_relativeSourcePath = std::move(relativePath);
}

const NomadString& ScriptCallableBase::getHub() const {
    return m_hub;
}

NomadIndex ScriptCallableBase::getSourceStartLine() const {
    return m_sourceStartLine;
}

NomadIndex ScriptCallableBase::getSourceEndLine() const {
    return m_sourceEndLine;
}

NomadId ScriptCallableBase::getParameterId(const NomadString& parameterName) const {
    const auto& parameters = this->getParameters();
    for (auto index = NomadIndex{0}; index < parameters.size(); ++index) {
        if (parameters[index].name == parameterName) {
            return toNomadId(index);
        }
    }

    return NOMAD_INVALID_ID;
}

const NomadString& ScriptCallableBase::getParameterName(const NomadId parameterId) const {
    return this->getParameters()[toNomadIndex(parameterId)].name;
}

const Type* ScriptCallableBase::getParameterType(const NomadId parameterId) const {
    const auto* type = this->getParameters()[toNomadIndex(parameterId)].type;

    return type != nullptr ? type->getActualType() : nullptr;
}

NomadId ScriptCallableBase::getCaptureId(const NomadString& name) const {
    for (auto index = NomadIndex{0}; index < m_captures.size(); ++index) {
        if (m_captures[index].name == name) {
            return toNomadId(index);
        }
    }

    return NOMAD_INVALID_ID;
}

NomadId ScriptCallableBase::getCaptureParameterId(const NomadId captureId) const {
    const auto parameterCount = toNomadId(this->getParameterCount());
    if (captureId < 0 || captureId >= parameterCount) {
        return NOMAD_INVALID_ID;
    }

    return parameterCount + captureId;
}

const Type* ScriptCallableBase::getCaptureType(const NomadId captureId) const {
    const auto index = toNomadIndex(captureId);

    return index < m_captures.size() ? m_captures[index].type : nullptr;
}

NomadIndex ScriptCallableBase::getCaptureCount() const {
    return m_captures.size();
}

const std::vector<Capture>& ScriptCallableBase::getCaptures() const {
    return m_captures;
}

CallableId ScriptCallableBase::getParentId() const {
    return m_parentId;
}

VariableId ScriptCallableBase::getVariableId(const NomadString& variableName) const {
    return m_variables.getVariableId(variableName);
}

const NomadString& ScriptCallableBase::getVariableName(const VariableId variableId) const {
    return m_variables.getVariableName(variableId);
}

const Type* ScriptCallableBase::getVariableType(const VariableId variableId) const {
    return m_variables.getVariableType(variableId);
}

NomadIndex ScriptCallableBase::getVariableCount() const {
    return m_variables.getVariableCount();
}

NomadString ScriptCallableBase::getVisibleVariableName(const VariableId variableId) const {
    const auto& storageName = getVariableName(variableId);

    return storageName.find('@') == NomadString::npos && !storageName.starts_with("$") ?
        storageName : NomadString{};
}

NomadIndex ScriptCallableBase::getFunctionStart() const {
    return m_functionStartIndex;
}

NomadIndex ScriptCallableBase::getFunctionEnd() const {
    return m_functionEndIndex;
}

NomadIndex ScriptCallableBase::getFunctionLength() const {
    return m_functionEndIndex - m_functionStartIndex;
}

NomadIndex ScriptCallableBase::getReservedStackSlots() const {
    return m_reservedStackSlots;
}

bool ScriptCallableBase::isCompiled() const noexcept {
    return 
        m_functionStartIndex != NOMAD_INVALID_INDEX &&
        m_functionEndIndex != NOMAD_INVALID_INDEX &&
        m_functionStartIndex < m_functionEndIndex;
}

bool ScriptCallableBase::isVariableStoredLocally(const VariableId variableId) const {
    return 
        variableId.isInvalid() || (
            variableId != m_returnVariables.candidate &&
            variableId != m_returnVariables.assignmentStaging &&
            variableId != m_returnVariables.returnStaging
        );
}

VariableId ScriptCallableBase::getNamedReturnVariable() const {
    return m_returnVariables.candidate;
}

void ScriptCallableBase::setNamedReturnVariable(
    const VariableId variableId,
    const VariableId assignmentStaging,
    const VariableId returnStaging
) {
    m_returnVariables = {
        .candidate = variableId,
        .assignmentStaging = assignmentStaging,
        .returnStaging = returnStaging
    };
}

NomadIndex ScriptCallableBase::getVariableOffset(const VariableId variableId) const {
    if (!isVariableStoredLocally(variableId)) {
        throw NomadBug("Return-backed or elided variables have no physical local offset");
    }
    auto offset = m_variables.getVariableOffset(variableId);
    for (const auto excluded : {
        m_returnVariables.candidate,
        m_returnVariables.assignmentStaging,
        m_returnVariables.returnStaging
    }) {
        if (excluded.isValid() && excluded.id < variableId.id) {
            offset -= m_variables.getVariableType(excluded)->getSize();
        }
    }
    return offset;
}

NomadIndex ScriptCallableBase::getVariableStorageSize() const {
    auto size = m_variables.getStorageSize();
    for (const auto excluded : {
        m_returnVariables.candidate,
        m_returnVariables.assignmentStaging,
        m_returnVariables.returnStaging
    }) {
        if (excluded.isValid()) {
            size -= m_variables.getVariableType(excluded)->getSize();
        }
    }
    return size;
}

} // namespace nomad
