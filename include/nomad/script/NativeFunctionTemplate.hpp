// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NativeCallable.hpp>
#include <nomad/script/TypePattern.hpp>

namespace nomad {

struct NativeFunctionTemplateSignature {
    std::vector<NomadString> typeParameters;
    std::vector<TypePattern> parameters;
    TypePattern returnType;

    [[nodiscard]] bool operator==(const NativeFunctionTemplateSignature&) const = default;
};

using NativeFunctionTemplateFactory = std::function<NativeFunctionFn(
    const std::vector<const Type*>&,
    const std::vector<Parameter>&,
    const Type*
)>;

struct NativeFunctionSpecialization {
    std::vector<const Type*> typeArguments;
    CallableId id;
};

class NativeFunctionTemplate final : public Function {
public:
    NativeFunctionTemplate(
        CallableId id,
        NomadString name,
        std::vector<Parameter> parameters,
        NativeFunctionTemplateSignature signature,
        NomadString documentation,
        const Location& location = Location()
    );

    [[nodiscard]] const NativeFunctionTemplate* asNativeFunctionTemplate() const override;
    [[nodiscard]] NomadString getParameterTypeName(NomadIndex index) const override;
    [[nodiscard]] NomadString getReturnTypeName() const override;
    [[nodiscard]] const NativeFunctionTemplateSignature& getSignature() const;
    [[nodiscard]] const NativeFunctionTemplateFactory& getFactory() const;
    [[nodiscard]] bool hasFactory() const;
    void setFactory(NativeFunctionTemplateFactory factory);
    [[nodiscard]] const std::vector<NativeFunctionSpecialization>& getSpecializations() const;
    [[nodiscard]] CallableId getSpecialization(const std::vector<const Type*>& typeArguments) const;
    void prepareSpecializationStorage();
    void addSpecialization(NativeFunctionSpecialization specialization);

private:
    NativeFunctionTemplateSignature m_signature;
    NativeFunctionTemplateFactory m_factory;
    std::vector<NativeFunctionSpecialization> m_specializations;
};

} // namespace nomad
