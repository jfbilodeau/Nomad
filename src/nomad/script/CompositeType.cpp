// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/CompositeType.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/script/NativeProperty.hpp>
#include <nomad/script/Runtime.hpp>

#include <algorithm>
#include <exception>
#include <limits>
#include <utility>

namespace nomad {

CompositeType::CompositeType(
    Runtime* runtime,
    TypeId id,
    NomadString name,
    const ClassMode mode,
    NomadString documentation
):
    Type(runtime, id, std::move(documentation)),
    m_name(std::move(name)),
    m_initializerName("$init"),
    m_mode(mode)
{}

CompositeType::~CompositeType() = default;

NomadString CompositeType::getTypeName() const {
    return m_name;
}

const NomadString& CompositeType::getInitializerName() const {
    return m_initializerName;
}

const Method* CompositeType::getInitializer() const {

    return getMethod(m_initializerName);
}

const CompositeType* CompositeType::asCompositeType() const {
    return this;
}

bool CompositeType::isOpen() const {
    return m_mode == ClassMode::Opened;
}

CallableId CompositeType::registerConstructor(
    const TypeManager& manager,
    std::unique_ptr<Constructor> constructor
) {
    if (
        constructor == nullptr ||
        constructor->getClassType() != this ||
        constructor->getId().isInvalid() ||
        !manager.ownsType(this)
    ) {
        log::error("Cannot register constructor: invalid owner or unassigned callable identity");
        return CallableId::INVALID;
    }

    const auto id = constructor->getId();
    m_constructors.push_back(std::move(constructor));

    return id;
}

std::vector<const Constructor*> CompositeType::getConstructors() const {
    std::vector<const Constructor*> constructors;
    constructors.reserve(m_constructors.size());
    for (const auto& constructor : m_constructors) {
        constructors.push_back(constructor.get());
    }
    return constructors;
}

CallableId CompositeType::registerMethod(
    const TypeManager& manager,
    std::unique_ptr<Method> method
) {
    if (
        method == nullptr ||
        method->getClassType() != this ||
        method->getId().isInvalid() ||
        !manager.ownsType(this) ||
        getVariable(method->getShortName()) != nullptr ||
        getProperty(method->getShortName()) != nullptr ||
        manager.getDelegateId(getTypeName() + "." + method->getShortName()).isValid()
    ) {
        log::error("Cannot register method: invalid owner or unassigned callable identity");
        return CallableId::INVALID;
    }

    const auto id = method->getId();
    m_methods.push_back(std::move(method));

    return id;
}

const Method* CompositeType::getMethod(const NomadStringView name) const {
    const auto method = std::find_if(
        m_methods.begin(),
        m_methods.end(),
        [name](const auto& candidate) {

            return candidate->getShortName() == name;
        }
    );

    return method == m_methods.end() ? nullptr : method->get();
}

std::vector<const Method*> CompositeType::getMethods() const {
    std::vector<const Method*> methods;
    methods.reserve(m_methods.size());
    for (const auto& method : m_methods) {
        methods.push_back(method.get());
    }
    return methods;
}

MemberVariableId CompositeType::registerVariable(
    const TypeManager& manager,
    std::unique_ptr<Variable> variable
) {
    const auto* valueType = variable != nullptr ? variable->getValueType() : nullptr;
    if (
        variable == nullptr ||
        variable->getOwnerType() != this ||
        variable->getId().isInvalid() ||
        !manager.ownsType(this) ||
        !manager.ownsType(valueType) ||
        valueType->isVoid() ||
        valueType->isInternal() ||
        getVariable(variable->getName()) != nullptr ||
        getProperty(variable->getName()) != nullptr ||
        getMethod(variable->getName()) != nullptr ||
        manager.getDelegateId(getTypeName() + "." + variable->getName()).isValid() ||
        m_fieldLayoutState != FieldLayoutState::Unresolved
    ) {
        log::error("Cannot register variable: invalid owner, value type, duplicate definition, or finalized layout");

        return MemberVariableId::INVALID;
    }

    const auto id = variable->getId();
    m_variables.push_back(std::move(variable));

    return id;
}

PropertyId CompositeType::registerProperty(
    const TypeManager& manager,
    std::unique_ptr<Property> property
) {
    const auto* valueType = property == nullptr ? nullptr : property->getValueType();
    const auto* native = property == nullptr ? nullptr : property->asNativeProperty();
    const auto deferred = native != nullptr && !native->isTypeResolved() &&
        valueType != nullptr && valueType->getRuntime() == getRuntime();
    const auto inferredAccessor = property != nullptr && native == nullptr &&
        property->hasGetterMethod();
    if (
        property == nullptr ||
        (native == nullptr && !inferredAccessor) ||
         property->getOwnerType() != this ||
        property->getId().isInvalid() ||
        !manager.ownsType(this) ||
        (valueType == nullptr && !inferredAccessor) ||
        (
            valueType != nullptr && !deferred && (
                valueType->isVoid() ||
                valueType->isInternal() ||
                !manager.ownsType(valueType)
            )
        ) ||
        getVariable(property->getName()) != nullptr ||
        getProperty(property->getName()) != nullptr ||
        getMethod(property->getName()) != nullptr ||
        manager.getDelegateId(getTypeName() + "." + property->getName()).isValid()
    ) {
        log::error("Cannot register property: invalid owner, value type, or duplicate definition");
        return PropertyId::INVALID;
    }
    const auto id = property->getId();
    m_properties.push_back(std::move(property));

    return id;
}

const Variable* CompositeType::getVariable(const NomadStringView name) const {
    const auto variable = std::ranges::find_if(m_variables, [name](const auto& candidate) {

        return candidate->getName() == name;
    });

    return variable != m_variables.end() ? variable->get() : nullptr;
}

const Variable* CompositeType::getVariable(const MemberVariableId id) const {
    const auto variable = std::ranges::find_if(m_variables, [id](const auto& candidate) {

        return candidate->getId() == id;
    });

    return variable != m_variables.end() ? variable->get() : nullptr;
}

const Variable* CompositeType::getVariableAt(const NomadIndex index) const {

    return m_variables.at(index).get();
}

std::vector<const Variable*> CompositeType::getVariables() const {
    std::vector<const Variable*> variables;
    for (const auto& variable : m_variables) {
        variables.push_back(variable.get());
    }

    return variables;
}

const Property* CompositeType::getProperty(const NomadStringView name) const {
    const auto property = std::ranges::find_if(m_properties, [name](const auto& candidate) {

        return candidate->getName() == name;
    });

    return property != m_properties.end() ? property->get() : nullptr;
}

const Property* CompositeType::getProperty(const PropertyId id) const {
    const auto property = std::ranges::find_if(m_properties, [id](const auto& candidate) {

        return candidate->getId() == id;
    });

    return property != m_properties.end() ? property->get() : nullptr;
}

std::vector<const Property*> CompositeType::getProperties() const {
    std::vector<const Property*> properties;
    for (const auto& property : m_properties) {
        properties.push_back(property.get());
    }

    return properties;
}

NomadIndex CompositeType::getVariableCount() const {

    return static_cast<NomadIndex>(m_variables.size());
}

NomadIndex CompositeType::getPropertyCount() const {

    return static_cast<NomadIndex>(m_properties.size());
}

NomadIndex CompositeType::getFieldIndex(const MemberVariableId id) const {
    auto index = NomadIndex{0};
    for (const auto& property : m_variables) {
        if (property->getId() == id) {
            return index;
        }
        ++index;
    }
    return NOMAD_INVALID_INDEX;
}

NomadIndex CompositeType::getFieldOffset(const MemberVariableId id) const {
    const auto* field = getVariable(id);
    if (field == nullptr) {
        throw NomadException("Cannot calculate field offset: property ID does not identify a stored field of '" +
            getTypeName() + "'");
    }

    auto offset = NomadIndex{0};
    for (const auto& property : m_variables) {
        if (property.get() == field) {
            break;
        }
        const auto size = property->getValueType()->getSize();
        if (size > std::numeric_limits<NomadIndex>::max() - offset) {
            throw NomadException("Field storage size exceeds the maximum slot count at '" + property->getName() + "'");
        }
        offset += size;
    }
    return offset;
}

NomadIndex CompositeType::getFieldStorageSize() const {
    if (isFieldLayoutFinalized()) {
        return getLayoutSize();
    }

    auto size = NomadIndex{0};
    for (const auto& property : m_variables) {
        const auto fieldSize = property->getValueType()->getSize();
        if (fieldSize > std::numeric_limits<NomadIndex>::max() - size) {
            throw NomadException("Field storage size exceeds the maximum slot count at '" + property->getName() + "'");
        }
        size += fieldSize;
    }
    return size;
}

NomadIndex CompositeType::getLayoutSize() const noexcept {
    if (!isFieldLayoutFinalized()) {
        std::terminate();
    }
    return m_fieldStorageSize;
}

std::span<const CompositeType::StoredFieldLayout> CompositeType::getFieldLayouts() const noexcept {
    if (!isFieldLayoutFinalized()) {
        std::terminate();
    }
    return m_fieldLayouts;
}

bool CompositeType::isFieldLayoutFinalized() const noexcept {
    return m_fieldLayoutState == FieldLayoutState::Finalized;
}

void CompositeType::finalizeFieldLayout() {
    if (isFieldLayoutFinalized()) {
        return;
    }
    if (m_fieldLayoutState == FieldLayoutState::Resolving) {
        throw NomadException("Inline struct field layout cycle involving '" + getTypeName() + "'");
    }

    m_fieldLayoutState = FieldLayoutState::Resolving;
    try {
        auto size = NomadIndex{0};
        std::vector<StoredFieldLayout> fields;
        fields.reserve(m_variables.size());
        for (const auto& property : m_variables) {

            const auto* type = property->getValueType();
            if (type->getStorage() == TypeStorage::Struct) {
                const auto* composite = type->asCompositeType();
                if (composite == nullptr) {
                    throw NomadException("Cannot finalize field '" + getTypeName() + "." + property->getName() +
                        "': inline struct type has no composite metadata");
                }

                getRuntime()->getTypeManager().finalizeCompositeFieldLayout(composite->getId());
            }

            const auto fieldSize = type->getSize();
            if (fieldSize > std::numeric_limits<NomadIndex>::max() - size) {
                throw NomadException("Field storage size exceeds the maximum slot count at '" + property->getName() + "'");
            }

            fields.push_back({type, size, fieldSize});
            size += fieldSize;
        }

        m_fieldLayouts = std::move(fields);
        m_fieldStorageSize = size;
        m_fieldLayoutState = FieldLayoutState::Finalized;
    } catch (...) {
        m_fieldLayoutState = FieldLayoutState::Unresolved;
        throw;
    }
}

} // namespace nomad
