// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/NativeCallable.hpp>

#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/DeferredType.hpp>

#include <nomad/script/Runtime.hpp>

#include <algorithm>
#include <utility>

namespace nomad {

NativeFunction::NativeFunction(
    const CallableId id,
    NomadString name,
    NativeFunctionFn fn,
    std::vector<Parameter> parameters,
    const Type* returnType,
    NomadString doc,
    const bool deferSignatureValidation,
    const Location& location
):
    Function(
        id, 
        CallableSource::Native,
        std::move(name), 
        std::move(parameters), 
        returnType, 
        std::move(doc)
    ),
    m_fn(std::move(fn)),
    m_signatureResolved(
        !deferSignatureValidation && 
        dynamic_cast<const DeferredType*>(returnType) == nullptr &&
        std::ranges::none_of(getParameters(), [](const auto& parameter) {
            return dynamic_cast<const DeferredType*>(parameter.type) != nullptr;
        }
    ))
{
    setNativeSource(location);
}

const NativeFunctionFn& NativeFunction::getFn() const {
    if (!m_signatureResolved) {
        throw NomadException("Native function '" + getQualifiedName() + "' has an unresolved signature");
    }

    if (!m_fn) {
        throw NomadException("Native function '" + getQualifiedName() + "' has no bound implementation");
    }

    return m_fn;
}

bool NativeFunction::isSignatureResolved() const {
    return m_signatureResolved;
}

bool NativeFunction::hasImplementation() const noexcept {
    return static_cast<bool>(m_fn);
}

void NativeFunction::setFn(NativeFunctionFn fn) {
    if (!fn) {
        throw NomadException("Cannot bind native function '" + getQualifiedName() + "': implementation is empty");
    }

    m_fn = std::move(fn);
}

NomadString NativeFunction::getReturnTypeName() const {
    if (getReturnType() != nullptr) {
        return getReturnType()->getSourceTypeName();
    }
    return "unknown";
}

bool NativeFunction::isRegisteredType(const Type* type) const {
    if (type == nullptr || type->getRuntime() == nullptr) {
        return false;
    }

    const auto* runtime = type->getRuntime();

    return 
        runtime->getType(type->getId()) == type && 
        runtime->getNativeFunction(getId()) == this;
}

void NativeFunction::resolveParameterType(const NomadIndex index, const Type* type) {
    if (m_signatureResolved || index >= getParameterCount()) {
        throw NomadException("Cannot resolve native function '" + getQualifiedName() + "': invalid parameter target or state");
    }

    auto& parameter = getEditableParameters()[index];
    const auto* placeholder = dynamic_cast<const DeferredType*>(parameter.type);
    if (
        !isRegisteredType(type) || 
        type->isVoid() || 
        placeholder == nullptr ||
        placeholder->getTypeName() != type->getTypeName()
    ) {
        throw NomadException(
            "Cannot resolve native function '" +
            getQualifiedName() +
            "' parameter '" +
            parameter.name +
            "': invalid type or target '" +
            parameter.getTypeName() +
            "'"
        );
    }
    parameter.type = type;
}

void NativeFunction::resolveReturnType(const Type* type) {
    const auto* placeholder = dynamic_cast<const DeferredType*>(getReturnType());
    if (
        m_signatureResolved || 
        !isRegisteredType(type) || 
        (
            type->isInternal() && 
            !type->isVoid()
        ) ||
        placeholder == nullptr || 
        placeholder->getTypeName() != type->getTypeName()
    ) {
        throw NomadException(
            "Cannot resolve native function '" +
            getQualifiedName() +
            "' return type: invalid type or target '" +
            getReturnTypeName() +
            "'"
        );
    }
    setReturnType(type);
}

void NativeFunction::completeSignatureResolution() {
    if (!isRegisteredType(getReturnType()) ||
        (getReturnType()->isInternal() && !getReturnType()->isVoid()) ||
        std::ranges::any_of(getParameters(), [this](const auto& parameter) {
            return !isRegisteredType(parameter.type) || parameter.type->isVoid();
        })) {
        throw NomadException("Cannot complete native function '" + getQualifiedName() + "': unresolved or invalid signature");
    }

    NomadString error;
    if (!validateCallbackParameterOrder(getParameters(), error)) {
        throw NomadException("Cannot complete native function '" + getQualifiedName() + "': " + error);
    }

    m_signatureResolved = true;
}

NativeMethod::NativeMethod(
    const CallableId id,
    NomadString name,
    const Type* classType,
    NativeFunctionFn fn,
    std::vector<Parameter> parameters,
    const Type* returnType,
    NomadString doc,
    const Location& location
):
    Method(
        id, 
        CallableSource::Native, 
        std::move(name), 
        classType, 
        std::move(parameters), 
        returnType, 
        std::move(doc)
    ),
    m_fn(std::move(fn))
{
    setNativeSource(location);
}

NativeConstructor::NativeConstructor(
    const CallableId id,
    NomadString name,
    const Type* classType,
    const Type* createdType,
    NativeFunctionFn fn,
    std::vector<Parameter> parameters,
    NomadString doc,
    const Location& location
):
    Constructor(
        id, 
        CallableSource::Native,
        std::move(name),
        classType,
        std::move(parameters),
        classType->isStruct() ? classType->getRuntime()->getVoidType() : createdType, std::move(doc)
    ),
    m_fn(std::move(fn)),
    m_createdType(createdType)
{
    setNativeSource(location);
}

const Type* NativeConstructor::getConstructedType() const {
    return m_createdType;
}

bool NativeMethod::hasImplementation() const noexcept {
    return static_cast<bool>(m_fn);
}

const NativeFunctionFn& NativeMethod::getFn() const {
    if (!m_fn) {
        throw NomadException("Native method '" + getShortName() + "' has no bound implementation");
    }

    return m_fn;
}

void NativeMethod::setFn(NativeFunctionFn fn) {
    if (!fn) {
        throw NomadException("Cannot bind native method '" + getShortName() + "': implementation is empty");
    }

    m_fn = std::move(fn);
}

bool NativeConstructor::hasImplementation() const noexcept {
    return static_cast<bool>(m_fn);
}

const NativeFunctionFn& NativeConstructor::getFn() const {
    if (!m_fn) {
        throw NomadException("Native constructor '" + getClassType()->getTypeName() + "' has no bound implementation");
    }

    return m_fn;
}

void NativeConstructor::setFn(NativeFunctionFn fn) {
    if (!fn) {
        throw NomadException("Cannot bind native constructor '" + getClassType()->getTypeName() + "': implementation is empty");
    }

    m_fn = std::move(fn);
}

} // namespace nomad
