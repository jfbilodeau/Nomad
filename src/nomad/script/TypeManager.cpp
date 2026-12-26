// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/TypeManager.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/CompositeType.hpp>
#include <nomad/script/Delegate.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/ForeignClassAnalysisType.hpp>
#include <nomad/script/StructType.hpp>

#include <algorithm>
#include <utility>

namespace nomad {

TypeManager::TypeManager(Runtime& runtime):
    m_runtime(runtime)
{}

TypeManager::~TypeManager() = default;

Runtime& TypeManager::getRuntime() const {
    return m_runtime;
}

TypeId TypeManager::registerType(std::unique_ptr<Type> type) {
    const auto belongsToRuntime = type != nullptr && type->getRuntime() == &m_runtime;
    const auto hasReservedId = belongsToRuntime && !isIdOutOfRange(type->getId().id, m_types.size());
    const auto hasUnusedId = hasReservedId && !getType(type->getId()).has_value();
    if (!hasUnusedId) {
        return TypeId::INVALID;
    }

    if (
        type->asCallback() == nullptr &&
        type->asDelegate() == nullptr &&
        getTypeId(type->getTypeName()).isValid()
    ) {
        return TypeId::INVALID;
    }

    const auto id = type->getId();
    m_types[toNomadIndex(id.id)] = std::move(type);

    return id;
}

TypeId TypeManager::registerClass(
    NomadString name,
    const ClassMode mode,
    NomadString documentation
) {
    return registerClass<ClassType>(
        std::move(name), mode, std::vector<const Type*>{}, std::move(documentation)
    );
}

bool TypeManager::canRegisterClass(const NomadString& name, const ClassMode mode) const {
    if (mode != ClassMode::Opened && mode != ClassMode::Closed) {
        return false;
    }

    return getTypeId(name).isInvalid();
}

bool TypeManager::registerNativeClassFactory(const NomadString& name, NativeClassFactory factory) {
    if (name.empty() || !factory || getTypeId(name).isValid()) {
        return false;
    }

    return m_nativeClassFactories.emplace(name, std::move(factory)).second;
}

bool TypeManager::hasNativeClassFactory(const NomadString& name) const {
    return m_nativeClassFactories.contains(name);
}

TypeId TypeManager::createNativeClass(const NomadString& name, const bool allowAnalysis) {
    const auto entry = m_nativeClassFactories.find(name);
    if (
        (entry == m_nativeClassFactories.end() && !allowAnalysis) ||
        !canRegisterClass(name, ClassMode::Closed)
    ) {
        return TypeId::INVALID;
    }

    const auto factory = entry == m_nativeClassFactories.end() ? NativeClassFactory{} : entry->second;
    const auto id = reserveTypeId();
    if (id.isInvalid()) {
        return TypeId::INVALID;
    }

    auto type = factory ?
        factory(&m_runtime, id) : std::make_unique<ForeignClassAnalysisType>(&m_runtime, id, name);
    if (type == nullptr) {
        return TypeId::INVALID;
    }

    return registerClassDescriptor(id, name, ClassMode::Closed, std::move(type));
}

void TypeManager::validateNativeClassFactories() const {
    for (const auto& type : m_types) {
        if (dynamic_cast<const ForeignClassAnalysisType*>(type.get()) != nullptr) {
            throw NomadException(
                "Foreign class '" + type->getTypeName() +
                    "' has no registered native factory; analysis-only metadata cannot execute"
            );
        }
    }
}

TypeId TypeManager::registerClassDescriptor(
    const TypeId id,
    const NomadString& name,
    const ClassMode mode,
    std::unique_ptr<ClassType> type
) {
    const auto matchesIdentity = type->getRuntime() == &m_runtime &&
        type->getId() == id && type->getTypeName() == name;
    // Descriptor construction may register other types, so recheck name availability.
    const auto canPublish = matchesIdentity && canRegisterClass(name, mode);
    const auto matchesMode = canPublish && type->isOpen() == (mode == ClassMode::Opened);
    if (!canPublish || !matchesMode) {
        return TypeId::INVALID;
    }

    return registerType(std::move(type));
}

TypeId TypeManager::registerStruct(NomadString name, NomadString documentation) {
    if (getTypeId(name).isValid()) {
        return TypeId::INVALID;
    }

    const auto id = reserveTypeId();
    if (id.isInvalid()) {
        return TypeId::INVALID;
    }

    return registerType(std::make_unique<StructType>(&m_runtime, id, std::move(name), std::move(documentation)));
}

TypeId TypeManager::reserveTypeId() {
    if (m_types.size() >= toNomadIndex(NOMAD_ID_MAX)) {
        return TypeId::INVALID;
    }

    const auto id = TypeId{toNomadId(m_types.size())};
    m_types.push_back(nullptr);

    return id;
}

TypeId TypeManager::getTypeId(const NomadString& name) const {
    for (auto index = NomadIndex{0}; index < m_types.size(); ++index) {
        if (m_types[index] != nullptr && m_types[index]->getTypeName() == name) {
            return TypeId{toNomadId(index)};
        }
    }

    for (auto index = NomadIndex{0}; index < m_types.size(); ++index) {
        if (m_types[index] != nullptr && m_types[index]->getSourceTypeName() == name) {
            return TypeId{toNomadId(index)};
        }
    }

    return TypeId::INVALID;
}

std::optional<const Type*> TypeManager::getType(const TypeId id) const {
    if (isIdOutOfRange(id.id, m_types.size())) {
        return std::nullopt;
    }
    const auto* type = m_types[toNomadIndex(id.id)].get();
    if (type == nullptr) {
        return std::nullopt;
    }
    return type;
}

const Type* TypeManager::getTypeByName(const NomadString& name) const {
    const auto type = getType(getTypeId(name));
    return type.has_value() ? *type : nullptr;
}

std::optional<NomadString> TypeManager::getParameterizedTypeName(const Type* type) const {
    for (const auto& specialization : m_typeSpecializations) {
        if (specialization.type == type) {
            return specialization.name;
        }
    }

    return std::nullopt;
}

std::vector<const Type*> TypeManager::getTypeArguments(const Type* type) const {
    if (type == nullptr) {
        return {};
    }

    if (const auto* callback = type->asCallback()) {
        std::vector<const Type*> arguments;
        if (callback->getReceiverType() != nullptr) {
            arguments.push_back(callback->getReceiverType());
        }

        for (auto index = NomadIndex{0}; index < callback->getParameterCount(); ++index) {
            arguments.push_back(callback->getParameterType(index));
        }

        arguments.push_back(callback->getReturnType());

        return arguments;
    }

    for (const auto& specialization : m_typeSpecializations) {
        if (specialization.type == type) {
            return specialization.arguments;
        }
    }

    for (const auto& specialization : m_constructorSpecializations) {
        if (specialization.type == type) {
            return specialization.arguments;
        }
    }

    return {};
}

void TypeManager::getTypes(std::vector<const Type*>& types) const {
    types.reserve(types.size() + m_types.size());
    for (const auto& type : m_types) {
        if (type != nullptr) {
            types.push_back(type.get());
        }
    }
}

NomadIndex TypeManager::getTypeCount() const {
    return m_types.size();
}

ParameterShape TypeManager::getParameterShape(const Type* type) const {
    if (type == nullptr) {
        return ParameterShape::Value;
    }

    if (type == getTypeByName(FILE_NAME_TYPE_NAME)) {
        return ParameterShape::SourceFile;
    }

    if (type == getTypeByName(FUNCTION_NAME_TYPE_NAME)) {
        return ParameterShape::SourceFunction;
    }

    if (type == getTypeByName(FUNCTION_LINE_NUMBER_TYPE_NAME)) {
        return ParameterShape::SourceLine;
    }

    if (type->asCallback() != nullptr) {
        return ParameterShape::Callback;
    }

    return ParameterShape::Value;
}

bool TypeManager::ownsType(const Type* type) const {
    const auto belongsToRuntime = type != nullptr && type->getRuntime() == &m_runtime;
    if (!belongsToRuntime) {
        return false;
    }
    // Matching IDs alone do not establish ownership of the descriptor.
    const auto registeredType = getType(type->getId());
    return registeredType == type;
}

ClassType* TypeManager::getMutableClassType(const ClassType* type) {
    if (!ownsType(type)) {
        return nullptr;
    }
    return static_cast<ClassType*>(m_types[toNomadIndex(type->getId().id)].get());
}

CompositeType* TypeManager::getMutableCompositeType(const TypeId id) {
    const auto type = getType(id);
    const auto* compositeType = type.has_value() ? (*type)->asCompositeType() : nullptr;
    if (compositeType == nullptr) {
        return nullptr;
    }
    return static_cast<CompositeType*>(m_types[toNomadIndex(id.id)].get());
}

void TypeManager::finalizeCompositeFieldLayout(const TypeId id) {
    auto* owner = getMutableCompositeType(id);
    if (owner == nullptr) {
        throw NomadException("Cannot finalize field layout: type ID does not identify a composite type");
    }
    owner->finalizeFieldLayout();
}

MemberVariableId TypeManager::registerScriptClassVariable(
    const TypeId ownerId,
    const NomadString& name,
    const Type* valueType
) {
    auto* owner = getMutableCompositeType(ownerId);
    const auto isClassOwner = owner != nullptr && owner->isClass();
    auto* classOwner = isClassOwner ? owner : nullptr;
    return registerScriptVariable(classOwner, name, valueType);
}

MemberVariableId TypeManager::registerScriptStructVariable(
    const TypeId ownerId,
    const NomadString& name,
    const Type* valueType
) {
    auto* owner = getMutableCompositeType(ownerId);
    const auto isStructOwner = owner != nullptr && owner->isStruct();
    auto* structOwner = isStructOwner ? owner : nullptr;
    return registerScriptVariable(structOwner, name, valueType);
}

MemberVariableId TypeManager::registerScriptVariable(
    CompositeType* owner,
    const NomadString& name,
    const Type* valueType
) {
    const auto hasValidValueType = owner != nullptr && ownsType(valueType) &&
        !valueType->isVoid() && !valueType->isInternal();
    if (owner == nullptr || !hasValidValueType) {
        log::error("Cannot register property '" + name + "': invalid owner or value type");
        return MemberVariableId::INVALID;
    }
    if (const auto* existing = owner->getVariable(name)) {
        const auto isMatchingStoredProperty = existing->getValueType() == valueType;
        if (isMatchingStoredProperty) {
            return existing->getId();
        }
        log::error("Cannot register property '" + name + "': conflicting definition");
        return MemberVariableId::INVALID;
    }

    return registerVariable(
        owner,
        std::make_unique<Variable>(
            getNextMemberVariableId(),
            owner,
            name,
            valueType
        )
    );
}

MemberVariableId TypeManager::registerVariable(
    CompositeType* owner,
    std::unique_ptr<Variable> variable
) {
    const auto id = getNextMemberVariableId();
    if (
        !ownsType(owner) || 
        variable == nullptr || 
        id.isInvalid() || 
        variable->getId() != id
    ) {
        log::error("Cannot register property: invalid owner, identity, or property capacity");

        return MemberVariableId::INVALID;
    }

    if (m_variables.size() == m_variables.capacity()) {
        m_variables.reserve(std::max(std::size_t{1}, m_variables.size() * 2));
    }

    auto* registered = variable.get();
    if (owner->registerVariable(*this, std::move(variable)).isInvalid()) {
        return MemberVariableId::INVALID;
    }

    m_variables.push_back(registered);

    return id;
}

MemberVariableId TypeManager::getNextMemberVariableId() const {
    if (m_variables.size() >= toNomadIndex(NOMAD_ID_MAX)) {
        return MemberVariableId::INVALID;
    }
    return MemberVariableId{toNomadId(m_variables.size())};
}

PropertyId TypeManager::registerProperty(
    CompositeType* owner,
    std::unique_ptr<Property> property
) {
    const auto id = getNextPropertyId();
    if (!ownsType(owner) || property == nullptr || id.isInvalid() || property->getId() != id) {
        log::error("Cannot register property: invalid owner, identity, or property capacity");

        return PropertyId::INVALID;
    }

    if (m_properties.size() == m_properties.capacity()) {
        m_properties.reserve(std::max(std::size_t{1}, m_properties.size() * 2));
    }

    auto* registered = property.get();
    if (owner->registerProperty(*this, std::move(property)).isInvalid()) {

        return PropertyId::INVALID;
    }

    m_properties.push_back(registered);

    return id;
}

PropertyId TypeManager::getNextPropertyId() const {
    if (m_properties.size() >= toNomadIndex(NOMAD_ID_MAX)) {

        return PropertyId::INVALID;
    }

    return PropertyId{toNomadId(m_properties.size())};
}

PropertyId TypeManager::registerHubProperty(std::unique_ptr<Property> property) {
    const auto id = getNextPropertyId();
    if (property == nullptr || property->getDeclaringHub() == nullptr ||
        id.isInvalid() || property->getId() != id) {
        log::error("Cannot register hub property: invalid owner, identity, or property capacity");

        return PropertyId::INVALID;
    }

    m_properties.reserve(m_properties.size() + 1);
    m_hubProperties.reserve(m_hubProperties.size() + 1);
    auto* registered = property.get();
    m_hubProperties.push_back(std::move(property));
    m_properties.push_back(registered);

    return id;
}

std::vector<const Variable*> TypeManager::getVariables() const {

    return {m_variables.begin(), m_variables.end()};
}

const Variable* TypeManager::getVariable(const MemberVariableId id) const {
    return isIdInRange(id.id, m_variables.size()) ? m_variables[toNomadIndex(id.id)] : nullptr;
}

Variable* TypeManager::getMutableVariable(const MemberVariableId id) {
    return isIdInRange(id.id, m_variables.size()) ? m_variables[toNomadIndex(id.id)] : nullptr;
}

const Property* TypeManager::getProperty(const PropertyId id) const {

    return isIdInRange(id.id, m_properties.size()) ? m_properties[toNomadIndex(id.id)] : nullptr;
}

Property* TypeManager::getMutableProperty(const PropertyId id) {

    return isIdInRange(id.id, m_properties.size()) ? m_properties[toNomadIndex(id.id)] : nullptr;
}

std::vector<const Property*> TypeManager::getProperties() const {
    return {m_properties.begin(), m_properties.end()};
}

const ClassType* TypeManager::getIteratorType(const Type* valueType) {
    const auto hasValidValueType = 
        ownsType(valueType) &&
         !valueType->isVoid() &&
          !valueType->isInternal();

    if (!hasValidValueType) {
        throw NomadException("Iterator value type must be a registered non-void type");
    }

    const auto* type = getParameterizedType("Iterator", {valueType});
    if (type == nullptr) {
        throw NomadException("Failed to specialize iterator type");
    }

    return static_cast<const ClassType*>(type);
}

std::optional<IterableInfo> TypeManager::getIterableInfo(const Type* sourceType) const {
    if (!ownsType(sourceType)) {
        return std::nullopt;
    }
    const auto* owner = sourceType->asClassType();
    return owner == nullptr ? std::nullopt : owner->getIterableInfo();
}

bool TypeManager::hasConstructor(const NomadString& name) const {
    for (const auto& type : m_types) {
        const auto* owner = type != nullptr ? type->asCompositeType() : nullptr;
        if (owner == nullptr) {
            continue;
        }
        const auto constructors = owner->getConstructors();
        const auto matchesName = std::ranges::any_of(constructors, [&](const auto* constructor) {
            return constructor->getClassType()->getTypeName() == name;
        });
        if (matchesName) {
            return true;
        }
    }
    return false;
}

bool TypeManager::registerNativeParameterizedConstructor(
    const NomadString& name,
    const NomadIndex argumentCount,
    ParameterizedConstructorInitializer initializer
) {
    const auto hasAvailableName = getTypeByName(name) == nullptr;
    const auto isConstructorFamily = getParameterizedConstructorArgumentCount(name).has_value();
    const auto isTypeFamily = getParameterizedTypeArgumentCount(name).has_value();
    const auto hasExistingConstructor = hasConstructor(name);
    if (!hasAvailableName || argumentCount == 0 || !initializer ||
        isConstructorFamily || isTypeFamily || hasExistingConstructor) {
        log::error("Cannot register parameterized constructor '" + name + "': invalid or duplicate definition");
        return false;
    }
    m_parameterizedConstructors.push_back({name, argumentCount, std::move(initializer)});

    return true;
}

std::optional<NomadIndex> TypeManager::getParameterizedConstructorArgumentCount(const NomadString& name) const {
    const auto registration = std::ranges::find(
        m_parameterizedConstructors, name, &ParameterizedConstructorRegistration::name
    );
    if (registration == m_parameterizedConstructors.end()) {
        return std::nullopt;
    }
    return registration->argumentCount;
}

void TypeManager::getParameterizedConstructorNames(std::vector<NomadString>& names) const {
    names.reserve(names.size() + m_parameterizedConstructors.size());
    for (const auto& registration : m_parameterizedConstructors) {
        names.push_back(registration.name);
    }
}

NomadString TypeManager::getParameterizedConstructorName(
    const NomadString& name,
    const std::vector<const Type*>& arguments
) {
    const auto registration = std::ranges::find(
        m_parameterizedConstructors, name, &ParameterizedConstructorRegistration::name
    );
    const auto hasRegisteredFamily = registration != m_parameterizedConstructors.end();
    const auto hasMatchingArity = hasRegisteredFamily && arguments.size() == registration->argumentCount;
    const auto hasValidArguments = std::ranges::all_of(arguments, [this](const auto* type) {
        return ownsType(type) && !type->isVoid() && !type->isInternal();
    });
    if (!hasMatchingArity || !hasValidArguments) {
        log::error("Cannot resolve parameterized constructor '" + name + "': invalid name or type arguments");
        return {};
    }
    auto specializedName = name + "<";
    for (auto index = NomadIndex{0}; index < arguments.size(); ++index) {
        if (index != 0) {
            specializedName += " ";
        }
        specializedName += arguments[index]->getTypeName();
    }
    specializedName += ">";
    const auto isCached = std::ranges::find(m_constructorSpecializations, specializedName, &TypeSpecialization::name) !=
        m_constructorSpecializations.end();
    if (isCached) {
        return specializedName;
    }
    // Initializers may register more families and invalidate the registration iterator.
    const auto initializer = registration->initializer;
    initializer(specializedName, arguments);
    const auto hasRegisteredConstructor = hasConstructor(specializedName);
    if (!hasRegisteredConstructor) {
        log::error("No constructors registered for '" + specializedName + "'");
        return {};
    }
    m_constructorSpecializations.push_back({specializedName, arguments, getTypeByName(specializedName)});
    return specializedName;
}

bool TypeManager::registerParameterizedType(
    const NomadString& name,
    const NomadIndex argumentCount,
    ParameterizedTypeFactory factory,
    ParameterizedTypeInitializer initializer
) {
    const auto hasAvailableName = getTypeByName(name) == nullptr;
    const auto isConstructorFamily = hasAvailableName &&
        getParameterizedConstructorArgumentCount(name).has_value();
    const auto isTypeFamily = getParameterizedTypeArgumentCount(name).has_value();
    if (!hasAvailableName || argumentCount == 0 || !factory || isConstructorFamily || isTypeFamily) {
        log::error("Cannot register parameterized type '" + name + "': invalid or duplicate definition");
        return false;
    }
    m_parameterizedTypes.push_back({name, argumentCount, std::move(factory), std::move(initializer), std::nullopt, {}});

    return true;
}

std::optional<NomadIndex> TypeManager::getParameterizedTypeArgumentCount(const NomadString& name) const {
    const auto registration = std::ranges::find(m_parameterizedTypes, name, &ParameterizedTypeRegistration::name);
    if (registration == m_parameterizedTypes.end()) {
        return std::nullopt;
    }
    return registration->argumentCount;
}

void TypeManager::getParameterizedTypeNames(std::vector<NomadString>& names) const {
    names.reserve(names.size() + m_parameterizedTypes.size());
    for (const auto& registration : m_parameterizedTypes) {
        names.push_back(registration.name);
    }
}

bool TypeManager::registerConstructorTemplate(
    const NomadString& name,
    std::vector<TemplateParameter> parameters
) {
    const auto registration = std::ranges::find(m_parameterizedTypes, name, &ParameterizedTypeRegistration::name);
    if (registration == m_parameterizedTypes.end()) {
        log::error("Cannot register constructor template '" + name + "': a registered parameterized type is required");
        return false;
    }
    if (registration->constructorTemplate) {
        log::error("Cannot register constructor template '" + name + "': duplicate definition");
        return false;
    }
    std::vector<bool> boundArguments(registration->argumentCount, false);
    for (const auto& parameter : parameters) {
        if (const auto* argument = std::get_if<TypeParameterIndex>(&parameter.type)) {
            if (argument->index >= registration->argumentCount) {
                log::error("Cannot register constructor template '" + name + "': type argument index is out of range");
                return false;
            }
            boundArguments[argument->index] = true;
        } else {
            const auto* type = std::get<const Type*>(parameter.type);
            const auto hasValidType = ownsType(type) && !type->isVoid();
            if (!hasValidType) {
                log::error("Cannot register constructor template '" + name +
                    "': parameter types must be registered and non-void");
                return false;
            }
        }
    }
    if (std::ranges::find(boundArguments, false) != boundArguments.end()) {
        log::error("Cannot register constructor template '" + name + "': every type argument must appear in the signature");
        return false;
    }
    registration->constructorTemplate = std::move(parameters);
    return true;
}

std::optional<std::vector<TemplateParameter>> TypeManager::getConstructorTemplate(const NomadString& name) const {
    const auto registration = std::ranges::find(m_parameterizedTypes, name, &ParameterizedTypeRegistration::name);
    if (registration == m_parameterizedTypes.end()) {
        return std::nullopt;
    }
    return registration->constructorTemplate;
}

ConstructorInferenceResult TypeManager::inferConstructorTypeArguments(
    const NomadString& name,
    const std::vector<const Type*>& argumentTypes
) const {
    const auto registration = std::ranges::find(m_parameterizedTypes, name, &ParameterizedTypeRegistration::name);
    const auto hasRegisteredFamily = registration != m_parameterizedTypes.end();
    const auto hasInferenceSignature = hasRegisteredFamily && registration->constructorTemplate.has_value();
    if (!hasInferenceSignature) {
        return {
            ResolveStatus::UnknownName, {},
            "No constructor inference signature is registered for '" + name + "'"
        };
    }
    const auto& parameters = *registration->constructorTemplate;
    if (argumentTypes.size() != parameters.size()) {
        return {
            ResolveStatus::NoMatchingArity, {},
            "Constructor inference for '" + name + "' expects " + std::to_string(parameters.size()) +
                " argument(s), received " + std::to_string(argumentTypes.size())
        };
    }
    std::vector<const Type*> typeArguments(registration->argumentCount, nullptr);
    for (auto index = NomadIndex{0}; index < parameters.size(); ++index) {
        const auto& parameter = parameters[index];
        const auto* argumentType = argumentTypes[index];
        const auto prefix = "Cannot infer constructor '" + name + "' from argument " +
            std::to_string(index + 1) + " ('" + parameter.name + "'): ";
        if (const auto* typeParameter = std::get_if<TypeParameterIndex>(&parameter.type)) {
            const auto hasValidType = ownsType(argumentType) && !argumentType->isVoid() && !argumentType->isInternal();
            if (!hasValidType) {
                return {
                    ResolveStatus::NoMatchingTypes, {},
                    prefix + "a registered public, non-void argument type is required; supply explicit type arguments"
                };
            }
            auto& binding = typeArguments[typeParameter->index];
            const auto hasConflictingBinding = binding != nullptr && !binding->sameType(argumentType);
            if (hasConflictingBinding) {
                return {
                    ResolveStatus::NoMatchingTypes, {},
                    prefix + "conflicting types for type parameter " + std::to_string(typeParameter->index) +
                        " ('" + binding->getTypeName() + "' and '" + argumentType->getTypeName() + "')"
                };
            }
            if (binding == nullptr) {
                binding = argumentType;
            }
        } else {
            const auto* parameterType = std::get<const Type*>(parameter.type);
            const auto shape = getParameterShape(parameterType);
            const auto isSourceParameter = shape == ParameterShape::SourceFile ||
                shape == ParameterShape::SourceFunction || shape == ParameterShape::SourceLine;
            if (argumentType == nullptr && isSourceParameter) {
                continue;
            }
            const auto hasMatchingType = ownsType(argumentType) && parameterType->sameType(argumentType);
            if (!hasMatchingType) {
                return {
                    ResolveStatus::NoMatchingTypes, {},
                    prefix + "expected exact type '" + parameterType->getTypeName() + "'"
                };
            }
        }
    }
    return {ResolveStatus::Resolved, std::move(typeArguments), {}};
}

const Type* TypeManager::getParameterizedType(
    const NomadString& name,
    const std::vector<const Type*>& arguments
) {
    const auto registration = std::ranges::find(m_parameterizedTypes, name, &ParameterizedTypeRegistration::name);
    if (registration == m_parameterizedTypes.end()) {
        log::error("Unknown parameterized type '" + name + "'");
        return nullptr;
    }
    const auto hasMatchingArity = arguments.size() == registration->argumentCount;
    const auto hasInvalidArguments = hasMatchingArity && std::ranges::any_of(arguments, [this](const Type* type) {
        const auto hasValidType = ownsType(type) && !type->isVoid() && !type->isInternal();
        return !hasValidType;
    });
    if (!hasMatchingArity || hasInvalidArguments) {
        log::error("Invalid type arguments for '" + name + "'");
        return nullptr;
    }
    for (const auto& entry : m_typeSpecializations) {
        const auto hasMatchingSpecialization = entry.name == name && entry.arguments == arguments;
        if (hasMatchingSpecialization) {
            return entry.type;
        }
    }
    // Callbacks can register more families and invalidate the registration iterator.
    const auto factory = registration->factory;
    const auto initializer = registration->initializer;
    const auto id = reserveTypeId();
    if (id.isInvalid()) {
        return nullptr;
    }

    auto type = factory(&m_runtime, id, arguments);
    const auto matchesIdentity = type != nullptr && type->getRuntime() == &m_runtime && type->getId() == id;
    const auto hasAvailableName = matchesIdentity &&
        (
            type->asCallback() != nullptr ||
            type->asDelegate() != nullptr ||
            getTypeByName(type->getTypeName()) == nullptr
        );
    if (!hasAvailableName) {
        log::error("Factory for '" + name + "' returned an invalid or duplicate type");
        return nullptr;
    }
    const auto* result = type.get();
    if (registerType(std::move(type)).isInvalid()) {
        return nullptr;
    }

    if (initializer) {
        initializer(&m_runtime, id);
    }
    m_typeSpecializations.push_back({name, arguments, result});
    return result;
}

bool TypeManager::registerMemberTemplate(
    const NomadString& family,
    const NomadString& name,
    MemberSignature signature
) {
    const auto registration = std::ranges::find(m_parameterizedTypes, family, &ParameterizedTypeRegistration::name);
    if (registration == m_parameterizedTypes.end()) {
        log::error("Cannot register member template '" + name + "': a registered parameterized type is required");
        return false;
    }
    if (registration->memberTemplates.contains(name)) {
        log::error("Cannot register member template '" + name + "': duplicate definition for '" + family + "'");
        return false;
    }
    if (signature.type != MemberType::Property && signature.type != MemberType::Method) {
        log::error("Cannot register member template '" + name + "': member must be a property or method");

        return false;
    }

    if (signature.type == MemberType::Property && !signature.parameters.empty()) {
        log::error("Cannot register member template '" + name + "': properties cannot take parameters");

        return false;
    }

    for (const auto& parameter : signature.parameters) {
        if (parameter.type != nullptr && (!ownsType(parameter.type) || parameter.type->isVoid())) {
            log::error("Cannot register member template '" + name + "': parameter types must be registered and non-void");

            return false;
        }

        if (parameter.name.empty()) {
            log::error("Cannot register member template '" + name + "': parameter name is empty");

            return false;
        }
    }

    registration->memberTemplates.emplace(name, std::move(signature));

    return true;
}

std::optional<MemberSignature> TypeManager::getMemberTemplateSignature(
    const NomadString& family,
    const NomadString& name
) const {
    const auto registration = std::ranges::find(m_parameterizedTypes, family, &ParameterizedTypeRegistration::name);
    if (registration == m_parameterizedTypes.end()) {
        return std::nullopt;
    }

    const auto member = registration->memberTemplates.find(name);
    if (member == registration->memberTemplates.end()) {
        return std::nullopt;
    }

    return member->second;
}

const OpaqueIdType* TypeManager::registerOpaqueIdType(const NomadString& name, const NomadString& doc) {
    if (getTypeByName(name) != nullptr) {
        return nullptr;
    }

    const auto id = reserveTypeId();
    if (id.isInvalid()) {
        return nullptr;
    }

    auto type = std::make_unique<OpaqueIdType>(&m_runtime, id, name, doc);
    const auto* result = type.get();
    if (registerType(std::move(type)).isInvalid()) {
        return nullptr;
    }

    return result;
}

TypeId TypeManager::createEnum(
    NomadString name,
    std::vector<EnumValueDefinition> values,
    NomadString documentation
) {
    if (getTypeByName(name) != nullptr) {
        return TypeId::INVALID;
    }
    if (values.empty()) {
        log::error("Cannot create enum '" + name + "' without values");
        return TypeId::INVALID;
    }
    for (auto index = NomadIndex{0}; index < values.size(); ++index) {
        const auto& definition = values[index];
        if (definition.name.empty()) {
            log::error("Cannot create an unnamed value in enum '" + name + "'");
            return TypeId::INVALID;
        }
        for (auto previousIndex = NomadIndex{0}; previousIndex < index; ++previousIndex) {
            const auto& previousDefinition = values[previousIndex];
            if (previousDefinition.name == definition.name) {
                log::error("Enum '" + name + "' has duplicate value name '" + definition.name + "'");
                return TypeId::INVALID;
            }
            if (previousDefinition.value == definition.value) {
                log::error("Enum '" + name + "' assigns value " + std::to_string(definition.value) + " more than once");
                return TypeId::INVALID;
            }
        }
    }
    const auto id = reserveTypeId();
    if (id.isInvalid()) {
        return TypeId::INVALID;
    }

    return registerType(std::make_unique<EnumType>(
        &m_runtime, id, std::move(name), std::move(values), std::move(documentation)
    ));
}

DelegateId TypeManager::createDelegate(
    const NomadString& name,
    const std::vector<DelegateParameter>& parameters,
    const Type* returnType,
    const ClassType* receiverType
) {
    if (returnType == nullptr) {
        returnType = getTypeByName(VOID_TYPE_NAME);
    }

    if (
        !ownsType(returnType) ||
        (
            receiverType != nullptr &&
            (
                !ownsType(receiverType) ||
                receiverType->asCallback() != nullptr ||
                receiverType->asDelegate() != nullptr
            )
        )
    ) {
        return DelegateId::INVALID;
    }

    for (const auto& parameter : parameters) {
        const auto type = getType(parameter.typeId);
        if (!type || (*type)->isVoid()) {
            return DelegateId::INVALID;
        }
    }

    return createDelegateEntry(name, parameters, returnType, receiverType);
}

DelegateId TypeManager::declareDelegate(const NomadString& name, const ClassType* receiverType) {
    if (
        receiverType != nullptr &&
        (
            !ownsType(receiverType) ||
            receiverType->asCallback() != nullptr ||
            receiverType->asDelegate() != nullptr
        )
    ) {
        return DelegateId::INVALID;
    }

    return createDelegateEntry(name, {}, nullptr, receiverType);
}

DelegateId TypeManager::createDelegateEntry(
    const NomadString& name,
    const std::vector<DelegateParameter>& parameters,
    const Type* returnType,
    const ClassType* receiverType
) {
    if (getDelegateId(name).isValid() || getTypeId(name).isValid()) {
        return DelegateId::INVALID;
    }

    const auto eventTypeId = reserveTypeId();
    const auto signatureId = reserveTypeId();
    if (eventTypeId.isInvalid() || signatureId.isInvalid()) {
        return DelegateId::INVALID;
    }

    std::vector<const Type*> parameterTypes;
    for (const auto& parameter : parameters) {
        parameterTypes.push_back(getType(parameter.typeId).value());
    }

    auto signature = std::make_unique<FunctionType>(
        &m_runtime,
        signatureId,
        parameterTypes,
        returnType,
        name,
        receiverType
    );
    const auto* callbackType = signature.get();
    const auto id = DelegateId{toNomadId(m_delegates.size())};
    auto declaration = std::make_unique<DelegateDefinition>(id, name, parameters);
    declaration->callbackType = callbackType;
    declaration->signature = DelegateSignatureObjectRef::adopt(new DelegateSignatureObject(*declaration));
    m_typeSpecializations.reserve(m_typeSpecializations.size() + 1);
    m_delegates.push_back(std::move(declaration));

    if (registerType(std::move(signature)).isInvalid()) {
        m_delegates.pop_back();

        return DelegateId::INVALID;
    }

    auto selector = std::make_unique<DelegateType>(&m_runtime, eventTypeId, m_delegates.back().get());
    const auto* signatureType = selector.get();
    TypeSpecialization specialization{"delegate", {callbackType}, signatureType};
    if (
        registerType(std::move(selector)).isInvalid()
    ) {
        m_delegates.pop_back();

        return DelegateId::INVALID;
    }

    m_delegates.back()->signatureType = signatureType;
    m_typeSpecializations.push_back(std::move(specialization));

    return id;
}

bool TypeManager::resolveDelegateSignature(
    const DelegateId id,
    const std::vector<DelegateParameter>& parameters,
    const Type* returnType,
    const ClassType* receiverType
) {
    const auto* declaration = getDelegateDefinition(id);

    if (
        declaration == nullptr ||
        declaration->callbackType == nullptr ||
        declaration->callbackType->isSignatureResolved() ||
        !ownsType(returnType) ||
        (
            receiverType != nullptr &&
            (
                !ownsType(receiverType) ||
                receiverType->asCallback() != nullptr ||
                receiverType->asDelegate() != nullptr
            )
        )
    ) {
        return false;
    }

    std::vector<const Type*> types;
    
    for (const auto& parameter : parameters) {
        const auto type = getType(parameter.typeId);
        if (!type || (*type)->isVoid()) {
            return false;
        }

        types.push_back(*type);
    }

    auto definitions = parameters;
    auto* callback = static_cast<FunctionType*>(m_types[toNomadIndex(declaration->callbackType->getId().id)].get());
    callback->resolveSignature(std::move(types), returnType, receiverType);
    m_delegates[toNomadIndex(id.id)]->parameters = std::move(definitions);

    return true;
}

DelegateId TypeManager::getDelegateId(const NomadString& name) const {
    for (const auto& event : m_delegates) {
        if (event->name == name) {

            return event->id;
        }
    }

    return DelegateId::INVALID;
}

const DelegateDefinition* TypeManager::getDelegateDefinition(const DelegateId id) const {
    if (isIdOutOfRange(id.id, m_delegates.size())) {

        return nullptr;
    }

    return m_delegates[toNomadIndex(id.id)].get();
}

DelegateId TypeManager::getFirstDelegateId() const {
    if (m_delegates.empty()) {

        return DelegateId::INVALID;
    }

    return DelegateId{0};
}

DelegateId TypeManager::getNextDelegateId(const DelegateId currentId) const {
    const auto currentIndex = toNomadIndex(currentId.id);
    if (currentIndex + 1 >= m_delegates.size()) {

        return DelegateId::INVALID;
    }

    return DelegateId{currentId.id + 1};
}

const Type* TypeManager::getCallbackType(
    const std::vector<const Type*>& parameterTypes,
    const Type* returnType
) {
    for (const auto& type : m_types) {
        const auto* callback = type != nullptr ? type->asCallback() : nullptr;
        if (callback != nullptr && callback->matchesSignature(parameterTypes, returnType)) {
            return type.get();
        }
    }
    const auto id = reserveTypeId();
    if (id.isInvalid()) {
        return nullptr;
    }

    auto type = std::make_unique<FunctionType>(&m_runtime, id, parameterTypes, returnType);
    const auto* result = type.get();
    if (registerType(std::move(type)).isInvalid()) {
        return nullptr;
    }

    return result;
}

const Type* TypeManager::getPredicateType() {
    const auto* booleanType = getTypeByName(BOOLEAN_TYPE_NAME);
    if (booleanType == nullptr) {
        throw NomadException("Predicate type requires a registered boolean type");
    }

    return getCallbackType({}, booleanType);
}

} // namespace nomad
