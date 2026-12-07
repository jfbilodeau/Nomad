// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/NativeFunctionTemplate.hpp>

#include <utility>

namespace nomad {

NativeFunctionTemplate::NativeFunctionTemplate(
    const CallableId id,
    NomadString name,
    std::vector<Parameter> parameters,
    NativeFunctionTemplateSignature signature,
    NomadString documentation,
    const Location& location
) :
    Function(
        id,
        CallableSource::Native,
        std::move(name),
        std::move(parameters),
        signature.returnType.getConcreteType(),
        std::move(documentation)
    ),
    m_signature(std::move(signature))
{
    setNativeSource(location);
}

const NativeFunctionTemplate* NativeFunctionTemplate::asNativeFunctionTemplate() const {
    return this;
}

NomadString NativeFunctionTemplate::getParameterTypeName(const NomadIndex index) const {
    const auto& parameter = getParameters().at(index);
    if (parameter.callerInformation != CallerInformation::None) {
        return parameter.getSourceTypeName();
    }

    return m_signature.parameters.at(index).getTypeName(m_signature.typeParameters);
}

NomadString NativeFunctionTemplate::getReturnTypeName() const {
    return m_signature.returnType.getTypeName(m_signature.typeParameters);
}

const NativeFunctionTemplateSignature& NativeFunctionTemplate::getSignature() const {
    return m_signature;
}

const NativeFunctionTemplateFactory& NativeFunctionTemplate::getFactory() const {
    return m_factory;
}

bool NativeFunctionTemplate::hasFactory() const {
    return static_cast<bool>(m_factory);
}

void NativeFunctionTemplate::setFactory(NativeFunctionTemplateFactory factory) {
    if (!factory) {
        throw NomadException("Cannot bind foreign function template '" + getQualifiedName() + "': factory is empty");
    }

    m_factory = std::move(factory);
}

const std::vector<NativeFunctionSpecialization>& NativeFunctionTemplate::getSpecializations() const {
    return m_specializations;
}

CallableId NativeFunctionTemplate::getSpecialization(const std::vector<const Type*>& typeArguments) const {
    for (const auto& specialization : m_specializations) {
        if (specialization.typeArguments == typeArguments) {
            return specialization.id;
        }
    }

    return CallableId::INVALID;
}

void NativeFunctionTemplate::prepareSpecializationStorage() {
    m_specializations.reserve(m_specializations.size() + 1);
}

void NativeFunctionTemplate::addSpecialization(NativeFunctionSpecialization specialization) {
    m_specializations.push_back(std::move(specialization));
}

} // namespace nomad
