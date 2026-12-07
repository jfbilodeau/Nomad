// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/Callable.hpp>

#include <nomad/Location.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/Member.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/Type.hpp>

#include <nomad/system/Path.hpp>

#include <limits>
#include <utility>

namespace nomad {

namespace {

NomadString getQualifiedCallableName(
    const NomadString& name,
    const CallableType type,
    const Type* owner
) {
    if (owner == nullptr) {
        return name;
    }

    const auto ownerName = owner->getRuntime()->getDeclarationName(owner->getTypeName());
    if (type == CallableType::Constructor) {
        return ownerName + ".init";
    }

    const auto localName = name.starts_with(owner->getTypeName() + "$") ?
        name.substr(owner->getTypeName().size()) : name;

    return ownerName + "." + localName;
}

} // namespace

ScriptCallableBase* Callable::asScriptCallable() {
    return nullptr;
}

const ScriptCallableBase* Callable::asScriptCallable() const {
    return nullptr;
}

NomadString Callable::getParameterTypeName(const NomadIndex index) const {
    return getParameters().at(index).getSourceTypeName();
}

NomadString Callable::getReturnTypeName() const {
    const auto* type = getReturnType();

    return type != nullptr ? type->getSourceTypeName() : "unknown";
}

NomadString Parameter::getTypeName() const {
    if (type != nullptr) {
        return type->getTypeName();
    }

    return "unknown";
}

NomadString Parameter::getSourceTypeName() const {
    switch (callerInformation) {
    case CallerInformation::None:
        return type != nullptr ? type->getSourceTypeName() : "unknown";
    case CallerInformation::FileName:
        return "filename";
    case CallerInformation::LineNumber:
        return "linenumber";
    }

    throw NomadBug("Invalid caller-information annotation");
}

NomadIndex Parameter::getStackValueCount() const {
    if (type == nullptr) {
        throw NomadException("Cannot calculate parameter layout: type of '" + name + "' is unresolved");
    }

    if (
        dynamic_cast<const DelegateDispatchType*>(type) != nullptr &&
        type->getRuntime()->getType(type->getId()) == type
    ) {
        throw NomadException("Parameter '" + name + "' has a call-site-dependent delegate-dispatch layout");
    }

    return type->getParameterStackValueCount();
}

Parameter defParameter(
    const NomadString& name,
    const Type* type,
    const NomadString& doc,
    const CallerInformation callerInformation
) {
    if (
        callerInformation != CallerInformation::None &&
        (
            type == nullptr ||
            (callerInformation == CallerInformation::FileName && type != type->getRuntime()->getStringType()) ||
            (callerInformation == CallerInformation::LineNumber && type != type->getRuntime()->getIntegerType())
        )
    ) {
        throw NomadException("Caller-information parameter '" + name + "' requires its ordinary string or int value type");
    }

    return {
        name,
        type,
        doc,
        callerInformation
    };
}

TemplateParameter defTemplateParameter(
    const NomadString& name,
    std::variant<const Type*, TypeParameterIndex> type,
    const NomadString& doc
) {
    return {name, std::move(type), doc};
}

Callable::Callable(
    const CallableId id,
    const CallableType type,
    const CallableSource source,
    NomadString name,
    std::vector<Parameter> parameters,
    const Type* returnType,
    const Type* classType,
    NomadString doc
):
    m_id(id),
    m_type(type),
    m_source(source),
    m_parameters(std::move(parameters)),
    m_returnType(returnType),
    m_classType(classType),
    m_doc(std::move(doc)),
    m_visibility(MemberVisibility::Public)
{
    setQualifiedName(getQualifiedCallableName(name, m_type, m_classType));
}

Callable::~Callable() = default;

CallableId Callable::getId() const {
    return m_id;
}

const NomadString& Callable::getShortName() const {
    return m_shortName;
}

const NomadString& Callable::getQualifiedName() const {
    return m_qualifiedName;
}

const NomadString& Callable::getFullName() const {
    return m_fullName;
}

const NomadString& Callable::getSourceIdentity() const {
    return m_sourceIdentity;
}

void Callable::setQualifiedName(NomadString qualifiedName) {
    if (
        m_classType == nullptr &&
        m_declaringHub != nullptr &&
        qualifiedName.starts_with(m_declaringHub->getName() + "$")
    ) {
        qualifiedName.insert(m_declaringHub->getName().size(), ".");
    }

    if (!m_fullName.empty()) {
        m_fullName.replace(m_fullName.size() - m_qualifiedName.size(), m_qualifiedName.size(), qualifiedName);
    }

    m_qualifiedName = std::move(qualifiedName);
    const auto separator = m_classType != nullptr ?
        m_classType->getRuntime()->getDeclarationName(m_classType->getTypeName()).size() :
        m_qualifiedName.rfind('.');
    m_shortName = m_qualifiedName.substr(separator == NomadString::npos ? 0 : separator + 1);
}

void Callable::setDeclarationSource(
    const NomadString& sourceName,
    const NomadString& sourceIdentity,
    const NomadString& qualifiedName
) {
    if (!qualifiedName.empty()) {
        setQualifiedName(qualifiedName);
    }

    m_sourceIdentity = sourceIdentity;
    m_fullName = getSourceFileStem(sourceIdentity.empty() ? sourceName : sourceIdentity) + "$" + m_qualifiedName;
}

void Callable::setNativeSource(const Location& location) {
    m_sourceIdentity = location.file;
    m_fullName = "cpp:" + getSourceFileStem(m_sourceIdentity) + "$" +
        location.getFunctionName() + "$" + m_qualifiedName;
}

MemberVisibility Callable::getVisibility() const {
    return m_visibility;
}

void Callable::setVisibility(const MemberVisibility visibility) {
    m_visibility = visibility;
}

CallableType Callable::getType() const {
    return m_type;
}

CallableSource Callable::getSource() const {
    return m_source;
}

const std::vector<Parameter>& Callable::getParameters() const {
    return m_parameters;
}

NomadIndex Callable::getParameterCount() const {
    return m_parameters.size();
}

NomadIndex Callable::getParameterOffset(const NomadId parameterId) const {
    if (isIdOutOfRange(parameterId, m_parameters.size())) {
        throw NomadException("Parameter ID out of range");
    }

    auto offset = NomadIndex{0};
    for (auto index = NomadIndex{0}; index < toNomadIndex(parameterId); ++index) {
        const auto& parameter = m_parameters[index];
        const auto size = parameter.getStackValueCount();
        if (size > std::numeric_limits<NomadIndex>::max() - offset) {
            throw NomadException("Parameter storage size exceeds the maximum slot count at '" + parameter.name + "'");
        }
        offset += size;
    }
    return offset;
}

CallStorageLayout Callable::getCallStorageLayout() const {
    return getCallStorageLayout(getParameterStorageSize());
}

CallStorageLayout Callable::getCallStorageLayout(const NomadIndex argumentSlotCount) const {
    if (m_returnType == nullptr) {
        throw NomadException("Cannot calculate call storage layout: return type of '" + m_qualifiedName + "' is unresolved");
    }
    const auto returnSize = m_returnType->getSize();
    CallStorageLayout layout{argumentSlotCount, {}, {}, argumentSlotCount};
    const auto appendPointer = [&]() {
        if (layout.stackSlotCount == std::numeric_limits<NomadIndex>::max()) {
            throw NomadException("Call storage size exceeds the maximum slot count for '" + m_qualifiedName + "'");
        }
        return layout.stackSlotCount++;
    };

    if (m_type == CallableType::Method || m_type == CallableType::Constructor) {
        if (m_classType == nullptr) {
            throw NomadException("Cannot calculate call storage layout: receiver type of '" + m_qualifiedName + "' is unresolved");
        }

        const auto* receiverType = getReceiverType();
        const auto receiverSize = receiverType != nullptr ? receiverType->getSize() : 0;
        if (
            receiverType != nullptr &&
            receiverType->isStruct() && 
            receiverSize != 0
        ) {
            layout.receiverOffset = appendPointer();
        }
    }

    if (m_returnType->isStruct() && returnSize != 0) {
        layout.returnOffset = appendPointer();
    }

    return layout;
}

NomadIndex Callable::getParameterStorageSize() const {
    auto size = NomadIndex{0};

    for (const auto& parameter : m_parameters) {
        const auto parameterSize = parameter.getStackValueCount();

        if (parameterSize > std::numeric_limits<NomadIndex>::max() - size) {
            throw NomadException("Parameter storage size exceeds the maximum slot count at '" + parameter.name + "'");
        }

        size += parameterSize;
    }

    return size;
}

const Type* Callable::getReturnType() const {
    return m_returnType;
}

const Type* Callable::getClassType() const {
    return m_classType;
}

const Type* Callable::getReceiverType() const {
    return m_type == CallableType::Function ? nullptr : m_classType;
}

const Hub* Callable::getDeclaringHub() const {
    return m_declaringHub;
}

void Callable::setDeclaringHub(const Hub* hub) {
    m_declaringHub = hub;
    if (hub != nullptr && m_classType == nullptr && m_qualifiedName.starts_with(hub->getName() + "$")) {
        setQualifiedName(hub->getName() + "." + m_qualifiedName.substr(hub->getName().size()));
    }
}

const NomadString& Callable::getDoc() const {
    return m_doc;
}

void Callable::setReturnType(const Type* returnType) {
    m_returnType = returnType;
}

std::vector<Parameter>& Callable::getEditableParameters() {
    return m_parameters;
}

Function::Function(
    const CallableId id,
    const CallableSource source,
    NomadString name,
    std::vector<Parameter> parameters,
    const Type* returnType,
    NomadString doc
):
    Callable(
        id, 
        CallableType::Function, 
        source, 
        std::move(name), 
        std::move(parameters), 
        returnType, 
        nullptr, 
        std::move(doc)
    )
{
}

const NativeFunction* Function::asNativeFunction() const {
    return nullptr;
}

const NativeFunctionTemplate* Function::asNativeFunctionTemplate() const {
    return nullptr;
}

ScriptFunction* Function::asScriptFunction() {
    return nullptr;
}

const ScriptFunction* Function::asScriptFunction() const {
    return nullptr;
}

Method::Method(
    const CallableId id,
    const CallableSource source,
    NomadString name,
    const Type* classType,
    std::vector<Parameter> parameters,
    const Type* returnType,
    NomadString doc
):
    Callable(
        id, 
        CallableType::Method, 
        source, 
        std::move(name), 
        std::move(parameters),
        returnType,
        classType,
        std::move(doc)
    )
{
}

const NativeMethod* Method::asNativeMethod() const {
    return nullptr;
}

const ScriptMethod* Method::asScriptMethod() const {
    return nullptr;
}

Constructor::Constructor(
    const CallableId id,
    const CallableSource source,
    NomadString name,
    const Type* classType,
    std::vector<Parameter> parameters,
    const Type* createdType,
    NomadString doc
):
    Callable(
        id, 
        CallableType::Constructor, 
        source, 
        std::move(name), 
        std::move(parameters), 
        createdType, 
        classType, 
        std::move(doc)
    )
{
}

const NativeConstructor* Constructor::asNativeConstructor() const {
    return nullptr;
}

const ScriptConstructor* Constructor::asScriptConstructor() const {
    return nullptr;
}

} // namespace nomad
