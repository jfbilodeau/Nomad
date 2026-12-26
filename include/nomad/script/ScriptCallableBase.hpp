// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/log/Logger.hpp>

#include <nomad/script/Callable.hpp>
#include <nomad/script/Variable.hpp>

#include <utility>
#include <vector>

namespace nomad {

enum class CaptureSource {
    Variable = 1,
    Parameter,
    Receiver,
};

struct Capture {
    NomadString name;
    union {
        VariableId variableId = VariableId::INVALID;
        NomadId parameterId;
    };
    const Type* type = nullptr;
    CaptureSource source = CaptureSource::Variable;
};

class ScriptCallableBase {
public:
    ScriptCallableBase(const ScriptCallableBase&) = delete;
    ScriptCallableBase& operator=(const ScriptCallableBase&) = delete;
    virtual ~ScriptCallableBase();

    [[nodiscard]] virtual CallableId getId() const = 0;
    [[nodiscard]] virtual const NomadString& getShortName() const = 0;
    [[nodiscard]] virtual const NomadString& getQualifiedName() const = 0;
    [[nodiscard]] virtual const NomadString& getFullName() const = 0;
    [[nodiscard]] virtual const NomadString& getSourceIdentity() const = 0;
    virtual void setDeclarationSource(
        const NomadString& sourceName,
        const NomadString& sourceIdentity,
        const NomadString& qualifiedName = {}
    ) = 0;
    [[nodiscard]] virtual const std::vector<Parameter>& getParameters() const = 0;
    [[nodiscard]] virtual NomadIndex getParameterCount() const = 0;
    [[nodiscard]] virtual NomadIndex getParameterOffset(NomadId parameterId) const = 0;
    [[nodiscard]] virtual NomadIndex getParameterStorageSize() const = 0;
    [[nodiscard]] virtual CallStorageLayout getCallStorageLayout() const = 0;
    [[nodiscard]] virtual CallStorageLayout getCallStorageLayout(NomadIndex argumentSlotCount) const = 0;
    [[nodiscard]] virtual const Type* getReturnType() const = 0;
    [[nodiscard]] virtual const Type* getClassType() const = 0;
    [[nodiscard]] virtual const Type* getReceiverType() const = 0;
    [[nodiscard]] virtual MemberVisibility getVisibility() const = 0;
    virtual void setVisibility(MemberVisibility visibility) = 0;
    virtual void setReturnType(const Type* returnType) = 0;

    [[nodiscard]] const NomadString& getPath() const;
    [[nodiscard]] const NomadString& getSourceCode() const;
    [[nodiscard]] const NomadString& getSourceModule() const;
    [[nodiscard]] const NomadString& getRelativeSourcePath() const;
    void setSourceProvenance(NomadString module, NomadString relativePath);
    [[nodiscard]] bool isScriptEntry() const { return m_scriptEntry; }
    void setScriptEntry(const bool scriptEntry) { m_scriptEntry = scriptEntry; }
    [[nodiscard]] const NomadString& getHub() const;
    void setHub(NomadString hub) { m_hub = std::move(hub); }

    void setSourceLineRange(const NomadIndex startLine, const NomadIndex endLine) {
        m_sourceStartLine = startLine;
        m_sourceEndLine = endLine;
    }

    [[nodiscard]] NomadIndex getSourceStartLine() const;
    [[nodiscard]] NomadIndex getSourceEndLine() const;

    NomadId addParameter(
        const NomadString& parameterName,
        const Type* type,
        const NomadString& doc
    ) {
        auto parameterId = getParameterId(parameterName);
        auto& parameters = this->getEditableParameters();

        if (parameterId == NOMAD_INVALID_ID) {
            parameterId = toNomadId(parameters.size());
            parameters.push_back(defParameter(parameterName, type, doc));
        } else {
            auto& existing = parameters[toNomadIndex(parameterId)];
            if (existing.type == nullptr) {
                existing.type = type;
            } else if (type != nullptr && existing.type != type) {
                log::error(
                    "Redefining variable `" + parameterName + "` from `" + existing.type->getTypeName() +
                    "` to `" + type->getTypeName() + "`. Ignoring"
                );
            }
        }

        return parameterId;
    }

    [[nodiscard]] NomadId getParameterId(const NomadString& parameterName) const;
    [[nodiscard]] const NomadString& getParameterName(NomadId parameterId) const;
    [[nodiscard]] const Type* getParameterType(NomadId parameterId) const;
    [[nodiscard]] const Type* getCallbackReceiverType() const { return m_callbackReceiverType; }
    [[nodiscard]] bool isCallbackSignaturePending() const { return m_callbackSignaturePending; }
    void setCallbackSignaturePending(const bool pending) { m_callbackSignaturePending = pending; }
    void setCallbackReceiverType(const Type* type) {
        if (m_callbackReceiverType == type) {
            return;
        }

        if (m_callbackReceiverType != nullptr || getParameterId("this") != NOMAD_INVALID_ID) {
            throw NomadBug("Cannot replace a callback receiver parameter");
        }

        auto& parameters = getEditableParameters();
        parameters.insert(parameters.begin(), defParameter("this", type, ""));
        m_callbackReceiverType = type;
    }

    NomadId createCapture(
        const VariableId variableId,
        const NomadString& name,
        const Type* type
    ) {
        Capture capture;
        capture.name = name;
        capture.variableId = variableId;
        capture.type = type;
        return registerCapture(capture);
    }

    NomadId createCapture(
        const NomadId parameterId,
        const NomadString& name,
        const Type* type
    ) {
        Capture capture;
        capture.name = name;
        capture.parameterId = parameterId;
        capture.type = type;
        capture.source = CaptureSource::Parameter;
        return registerCapture(capture);
    }

    NomadId flagParameterAsCaptured(
        const NomadId parameterId,
        const NomadString& parameterName,
        const Type* parameterType
    ) {
        return createCapture(parameterId, parameterName, parameterType);
    }

    NomadId createReceiverCapture(const Type* type) {
        Capture capture;
        capture.name = "this";
        capture.type = type;
        capture.source = CaptureSource::Receiver;
        return registerCapture(capture);
    }

    NomadId flagVariableAsCaptured(
        const VariableId variableId,
        const NomadString& variableName,
        const Type* variableType
    ) {
        return createCapture(variableId, variableName, variableType);
    }

    [[nodiscard]] NomadId getCaptureId(const NomadString& name) const;
    [[nodiscard]] NomadId getCaptureParameterId(NomadId captureId) const;
    [[nodiscard]] const Type* getCaptureType(NomadId captureId) const;

    [[nodiscard]] bool isCaptured(const VariableId variableId) const {
        for (const auto& capture : m_captures) {
            if (capture.source == CaptureSource::Variable && capture.variableId == variableId) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool isCaptured(const NomadId parameterId) const {
        for (const auto& capture : m_captures) {
            if (capture.source == CaptureSource::Parameter && capture.parameterId == parameterId) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] NomadIndex getCaptureCount() const;
    [[nodiscard]] const std::vector<Capture>& getCaptures() const;

    void setParentId(const CallableId parentId) { m_parentId = parentId; }
    [[nodiscard]] CallableId getParentId() const;
    [[nodiscard]] NomadIndex isNested() const { return m_parentId != CallableId{}; }

    VariableId registerVariable(const NomadString& variableName, const Type* type) {
        const auto variableId = getVariableId(variableName);
        if (variableId.isValid()) {
            const auto* currentType = getVariableType(variableId);
            if (currentType == nullptr) {
                setVariableType(variableId, type);
            } else if (type != nullptr && currentType != type) {
                throw NomadException("Internal error: Variable '" + variableName + "' already exists with a different type");
            }
            return variableId;
        }
        return m_variables.registerVariable(variableName, type);
    }

    [[nodiscard]] VariableId getVariableId(const NomadString& variableName) const;
    [[nodiscard]] const NomadString& getVariableName(VariableId variableId) const;

    void setVariableType(const VariableId variableId, const Type* type) {
        m_variables.setVariableType(variableId, type);
    }

    [[nodiscard]] const Type* getVariableType(VariableId variableId) const;

    [[nodiscard]] NomadIndex getVariableCount() const;
    [[nodiscard]] NomadIndex getVariableOffset(VariableId variableId) const;
    [[nodiscard]] NomadIndex getVariableStorageSize() const;
    [[nodiscard]] bool isVariableStoredLocally(VariableId variableId) const;
    [[nodiscard]] VariableId getNamedReturnVariable() const;
    // Compiler-selected candidate and redundant assignment/return staging retain logical IDs only.
    void setNamedReturnVariable(
        VariableId variableId,
        VariableId assignmentStaging,
        VariableId returnStaging
    );

    [[nodiscard]] NomadString getVisibleVariableName(VariableId variableId) const;

    void setFunctionStart(const NomadIndex functionStartIndex) { m_functionStartIndex = functionStartIndex; }
    [[nodiscard]] NomadIndex getFunctionStart() const;
    void setFunctionEnd(const NomadIndex functionEndIndex) { m_functionEndIndex = functionEndIndex; }
    [[nodiscard]] NomadIndex getFunctionEnd() const;
    [[nodiscard]] bool isCompiled() const noexcept;
    [[nodiscard]] NomadIndex getFunctionLength() const;
    void setReservedStackSlots(const NomadIndex slots) { m_reservedStackSlots = slots; }
    [[nodiscard]] NomadIndex getReservedStackSlots() const;

protected:
    ScriptCallableBase(
        NomadString path,
        NomadString source
    );

    [[nodiscard]] virtual std::vector<Parameter>& getEditableParameters() = 0;

private:
    struct NamedReturnVariables {
        VariableId candidate = VariableId::INVALID;
        VariableId assignmentStaging = VariableId::INVALID;
        VariableId returnStaging = VariableId::INVALID;
    };

    NomadId registerCapture(const Capture& capture) {
        const auto& name = capture.name;
        const auto existingCaptureId = getCaptureId(name);
        if (existingCaptureId != NOMAD_INVALID_ID) {
            auto& existing = m_captures[toNomadIndex(existingCaptureId)];
            if (existing.source != capture.source) {
                throw NomadBug("Internal error: Capture '" + name + "' has a different source than expected");
            }
            const auto sameId = capture.source == CaptureSource::Receiver ||
                (capture.source == CaptureSource::Variable ?
                    existing.variableId == capture.variableId : existing.parameterId == capture.parameterId);
            if (!sameId) {
                throw NomadBug("Internal error: Capture '" + name + "' has a different id than expected");
            }
            if (existing.type == nullptr && capture.type != nullptr) {
                // Binding can discover a parsed receiver capture's type during inference.
                existing.type = capture.type;
                addParameter(name, capture.type, "");
            } else if (existing.type != capture.type) {
                throw NomadBug("Internal error: Capture '" + name + "' has a different type than expected");
            }
            return existingCaptureId;
        }
        if (getVariableId(name).isValid()) {
            throw NomadBug("Internal error: Capture '" + name + "' is already registered as a variable");
        }
        if (getParameterId(name) != NOMAD_INVALID_ID) {
            throw NomadBug("Internal error: Capture '" + name + "' is already registered as a parameter");
        }
        m_captures.push_back(capture);
        addParameter(name, capture.type, "");
        return toNomadId(m_captures.size() - 1);
    }

    NomadString m_path;
    NomadString m_source;
    NomadString m_sourceModule;
    NomadString m_relativeSourcePath;
    bool m_scriptEntry = false;
    NomadString m_hub;
    NomadIndex m_sourceStartLine = NOMAD_INVALID_INDEX;
    NomadIndex m_sourceEndLine = NOMAD_INVALID_INDEX;
    NomadIndex m_functionStartIndex = NOMAD_INVALID_INDEX;
    NomadIndex m_functionEndIndex = NOMAD_INVALID_INDEX;
    NomadIndex m_reservedStackSlots = 0;
    VariableMap m_variables;
    NamedReturnVariables m_returnVariables;
    std::vector<Capture> m_captures;
    const Type* m_callbackReceiverType = nullptr;
    bool m_callbackSignaturePending = false;
    CallableId m_parentId = CallableId{};
};

} // namespace nomad
