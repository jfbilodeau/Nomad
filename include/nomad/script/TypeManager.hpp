// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/ClassType.hpp>
#include <nomad/script/Delegate.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/FunctionResolution.hpp>
#include <nomad/script/Member.hpp>
#include <nomad/script/NativeMember.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/Variable.hpp>

#include <concepts>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace nomad {

class TypeManager {
public:
    explicit TypeManager(Runtime& runtime);
    ~TypeManager();
    TypeManager(const TypeManager&) = delete;
    TypeManager& operator=(const TypeManager&) = delete;
    TypeManager(TypeManager&&) = delete;
    TypeManager& operator=(TypeManager&&) = delete;

    [[nodiscard]] Runtime& getRuntime() const;
    // Catalog-only registration: names are opaque and namespace members are not published.
    [[nodiscard]] TypeId registerClass(
        NomadString name,
        ClassMode mode,
        NomadString documentation = {}
    );
    using NativeClassFactory = std::function<std::unique_ptr<ClassType>(Runtime*, TypeId)>;
    bool registerNativeClassFactory(const NomadString& name, NativeClassFactory factory);
    [[nodiscard]] bool hasNativeClassFactory(const NomadString& name) const;
    [[nodiscard]] TypeId createNativeClass(const NomadString& name, bool allowAnalysis = false);
    void validateNativeClassFactories() const;
    template<std::derived_from<ClassType> Descriptor, typename... Arguments>
    [[nodiscard]] TypeId registerClass(
        NomadString name,
        ClassMode mode,
        Arguments&&... arguments
    ) {
        if (!canRegisterClass(name, mode)) {
            return TypeId::INVALID;
        }

        const auto id = reserveTypeId();
        if (id.isInvalid()) {
            return TypeId::INVALID;
        }

        auto type = std::make_unique<Descriptor>(
            &m_runtime, id, name, mode, std::forward<Arguments>(arguments)...
        );

        return registerClassDescriptor(id, name, mode, std::move(type));
    }
    [[nodiscard]] TypeId registerStruct(NomadString name, NomadString documentation = {});
    // Invalid ownership, IDs, or duplicate nominal names return INVALID without logging.
    [[nodiscard]] TypeId registerType(std::unique_ptr<Type> type);
    [[nodiscard]] const OpaqueIdType* registerOpaqueIdType(const NomadString& name, NomadDocArg);
    [[nodiscard]] TypeId createEnum(
        NomadString name,
        std::vector<EnumValueDefinition> values,
        NomadString documentation = {}
    );
    // Catalog-only declaration/signature creation; duplicate names return INVALID without logging.
    [[nodiscard]] DelegateId createDelegate(
        const NomadString& name,
        const std::vector<DelegateParameter>& parameters,
        const Type* returnType = nullptr,
        const ClassType* receiverType = nullptr
    );
    [[nodiscard]] DelegateId declareDelegate(
        const NomadString& name,
        const ClassType* receiverType = nullptr
    );
    bool resolveDelegateSignature(
        DelegateId id,
        const std::vector<DelegateParameter>& parameters,
        const Type* returnType,
        const ClassType* receiverType = nullptr
    );
    [[nodiscard]] DelegateId getDelegateId(const NomadString& name) const;
    // Borrows stable read-only metadata until catalog destruction; invalid or missing IDs return nullptr.
    [[nodiscard]] const DelegateDefinition* getDelegateDefinition(DelegateId id) const;
    [[nodiscard]] DelegateId getFirstDelegateId() const;
    [[nodiscard]] DelegateId getNextDelegateId(DelegateId currentId) const;
    [[nodiscard]] const Type* getCallbackType(
        const std::vector<const Type*>& parameterTypes,
        const Type* returnType
    );
    [[nodiscard]] const Type* getPredicateType();
    using ParameterizedConstructorInitializer =
        std::function<void(const NomadString&, const std::vector<const Type*>&)>;
    bool registerNativeParameterizedConstructor(
        const NomadString& name,
        NomadIndex argumentCount,
        ParameterizedConstructorInitializer initializer
    );
    [[nodiscard]] std::optional<NomadIndex> getParameterizedConstructorArgumentCount(const NomadString& name) const;
    void getParameterizedConstructorNames(std::vector<NomadString>& names) const;
    [[nodiscard]] NomadString getParameterizedConstructorName(
        const NomadString& name,
        const std::vector<const Type*>& arguments
    );
    using ParameterizedTypeFactory =
        std::function<std::unique_ptr<Type>(Runtime*, TypeId, const std::vector<const Type*>&)>;
    using ParameterizedTypeInitializer = std::function<void(Runtime*, TypeId)>;
    bool registerParameterizedType(
        const NomadString& name,
        NomadIndex argumentCount,
        ParameterizedTypeFactory factory,
        ParameterizedTypeInitializer initializer = {}
    );
    [[nodiscard]] std::optional<NomadIndex> getParameterizedTypeArgumentCount(const NomadString& name) const;
    void getParameterizedTypeNames(std::vector<NomadString>& names) const;
    [[nodiscard]] const Type* getParameterizedType(
        const NomadString& name,
        const std::vector<const Type*>& arguments
    );
    bool registerConstructorTemplate(const NomadString& name, std::vector<TemplateParameter> parameters);
    [[nodiscard]] std::optional<std::vector<TemplateParameter>> getConstructorTemplate(const NomadString& name) const;
    [[nodiscard]] ConstructorInferenceResult inferConstructorTypeArguments(
        const NomadString& name,
        const std::vector<const Type*>& argumentTypes
    ) const;
    // Catalog-only signature registration; nullptr parameter types represent generic values.
    bool registerMemberTemplate(
        const NomadString& family,
        const NomadString& name,
        MemberSignature signature
    );
    // Returns a family-specific metadata snapshot; no Runtime parser signature is published.
    [[nodiscard]] std::optional<MemberSignature> getMemberTemplateSignature(
        const NomadString& family,
        const NomadString& name
    ) const;
    [[nodiscard]] TypeId getTypeId(const NomadString& name) const;
    [[nodiscard]] std::optional<const Type*> getType(TypeId id) const;
    [[nodiscard]] const Type* getTypeByName(const NomadString& name) const;
    [[nodiscard]] std::vector<const Type*> getTypeArguments(const Type* type) const;
    [[nodiscard]] std::optional<NomadString> getParameterizedTypeName(const Type* type) const;
    void getTypes(std::vector<const Type*>& types) const;
    [[nodiscard]] NomadIndex getTypeCount() const;
    [[nodiscard]] ParameterShape getParameterShape(const Type* type) const;
    [[nodiscard]] bool ownsType(const Type* type) const;
    [[nodiscard]] ClassType* getMutableClassType(const ClassType* type);
    [[nodiscard]] CompositeType* getMutableCompositeType(TypeId id);
    void finalizeCompositeFieldLayout(TypeId id);
    [[nodiscard]] const ClassType* getIteratorType(const Type* valueType);
    [[nodiscard]] std::optional<IterableInfo> getIterableInfo(const Type* sourceType) const;
    [[nodiscard]] MemberVariableId registerScriptClassVariable(
        TypeId ownerId,
        const NomadString& name,
        const Type* valueType
    );
    [[nodiscard]] MemberVariableId registerScriptStructVariable(
        TypeId ownerId,
        const NomadString& name,
        const Type* valueType
    );
    [[nodiscard]] MemberVariableId registerVariable(
        CompositeType* owner,
        std::unique_ptr<Variable> variable
    );
    [[nodiscard]] PropertyId registerProperty(
        CompositeType* owner,
        std::unique_ptr<Property> property
    );
    [[nodiscard]] MemberVariableId getNextMemberVariableId() const;
    [[nodiscard]] PropertyId getNextPropertyId() const;
    [[nodiscard]] PropertyId registerHubProperty(std::unique_ptr<Property> property);
    [[nodiscard]] const Variable* getVariable(MemberVariableId id) const;
    [[nodiscard]] Variable* getMutableVariable(MemberVariableId id);
    [[nodiscard]] const Property* getProperty(PropertyId id) const;
    [[nodiscard]] Property* getMutableProperty(PropertyId id);
    [[nodiscard]] std::vector<const Variable*> getVariables() const;
    [[nodiscard]] std::vector<const Property*> getProperties() const;

    // Reserves an unused catalog slot; invalid when the type ID space is exhausted.
    [[nodiscard]] TypeId reserveTypeId();

private:
    struct ParameterizedConstructorRegistration {
        NomadString name;
        NomadIndex argumentCount;
        ParameterizedConstructorInitializer initializer;
    };

    struct ParameterizedTypeRegistration {
        NomadString name;
        NomadIndex argumentCount;
        ParameterizedTypeFactory factory;
        ParameterizedTypeInitializer initializer;
        std::optional<std::vector<TemplateParameter>> constructorTemplate;
        std::unordered_map<NomadString, MemberSignature> memberTemplates;
    };

    struct TypeSpecialization {
        NomadString name;
        std::vector<const Type*> arguments;
        const Type* type;
    };

    [[nodiscard]] bool canRegisterClass(const NomadString& name, ClassMode mode) const;
    [[nodiscard]] bool hasConstructor(const NomadString& name) const;
    [[nodiscard]] DelegateId createDelegateEntry(
        const NomadString& name,
        const std::vector<DelegateParameter>& parameters,
        const Type* returnType,
        const ClassType* receiverType = nullptr
    );
    [[nodiscard]] TypeId registerClassDescriptor(
        TypeId id,
        const NomadString& name,
        ClassMode mode,
        std::unique_ptr<ClassType> type
    );
    [[nodiscard]] MemberVariableId registerScriptVariable(
        CompositeType* owner,
        const NomadString& name,
        const Type* valueType
    );
    Runtime& m_runtime;
    std::vector<std::unique_ptr<Type>> m_types;
    std::unordered_map<NomadString, NativeClassFactory> m_nativeClassFactories;
    std::vector<std::unique_ptr<DelegateDefinition>> m_delegates;
    std::vector<Variable*> m_variables;
    std::vector<Property*> m_properties;
    std::vector<std::unique_ptr<Property>> m_hubProperties;
    std::vector<ParameterizedTypeRegistration> m_parameterizedTypes;
    std::vector<TypeSpecialization> m_typeSpecializations;
    std::vector<ParameterizedConstructorRegistration> m_parameterizedConstructors;
    std::vector<TypeSpecialization> m_constructorSpecializations;
};

} // namespace nomad
