// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Callable.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/Variable.hpp>

#include <memory>
#include <span>
#include <vector>

namespace nomad {

class TypeManager;

enum class ClassMode {
    Opened = 1,
    Closed,
};

class CompositeType : public Type {
public:
    struct StoredFieldLayout {
        const Type* type;
        NomadIndex offset;
        NomadIndex size;
    };

    ~CompositeType() override;

    using Type::toString;
    [[nodiscard]] NomadString getTypeName() const override;
    [[nodiscard]] const NomadString& getInitializerName() const;
    [[nodiscard]] const Method* getInitializer() const;
    [[nodiscard]] const CompositeType* asCompositeType() const override;
    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] CallableId registerConstructor(
        const TypeManager& manager,
        std::unique_ptr<Constructor> constructor
    );
    [[nodiscard]] std::vector<const Constructor*> getConstructors() const;
    [[nodiscard]] CallableId registerMethod(
        const TypeManager& manager,
        std::unique_ptr<Method> method
    );
    // Borrowed first declaration with this name, or nullptr; does not select an overload.
    [[nodiscard]] const Method* getMethod(NomadStringView name) const;
    [[nodiscard]] std::vector<const Method*> getMethods() const;
    [[nodiscard]] MemberVariableId registerVariable(
        const TypeManager& manager,
        std::unique_ptr<Variable> variable
    );
    [[nodiscard]] PropertyId registerProperty(
        const TypeManager& manager,
        std::unique_ptr<Property> property
    );
    [[nodiscard]] const Variable* getVariable(NomadStringView name) const;
    [[nodiscard]] const Variable* getVariable(MemberVariableId id) const;
    [[nodiscard]] const Variable* getVariableAt(NomadIndex index) const;
    [[nodiscard]] std::vector<const Variable*> getVariables() const;
    [[nodiscard]] const Property* getProperty(NomadStringView name) const;
    [[nodiscard]] const Property* getProperty(PropertyId id) const;
    [[nodiscard]] std::vector<const Property*> getProperties() const;
    [[nodiscard]] NomadIndex getFieldIndex(MemberVariableId id) const;
    [[nodiscard]] NomadIndex getFieldOffset(MemberVariableId id) const;
    [[nodiscard]] NomadIndex getFieldStorageSize() const;
    // Runtime views require a finalized layout; violations terminate.
    [[nodiscard]] NomadIndex getLayoutSize() const noexcept;
    [[nodiscard]] std::span<const StoredFieldLayout> getFieldLayouts() const noexcept;
    [[nodiscard]] bool isFieldLayoutFinalized() const noexcept;
    void finalizeFieldLayout();
    [[nodiscard]] NomadIndex getVariableCount() const;
    [[nodiscard]] NomadIndex getPropertyCount() const;

protected:
    CompositeType(
        Runtime* runtime,
        TypeId id,
        NomadString name,
        ClassMode mode,
        NomadString documentation = {}
    );

private:
    enum class FieldLayoutState {
        Unresolved = 1,
        Resolving,
        Finalized,
    };

    NomadString m_name;
    NomadString m_initializerName;
    ClassMode m_mode;
    std::vector<std::unique_ptr<Variable>> m_variables;
    std::vector<std::unique_ptr<Property>> m_properties;
    std::vector<std::unique_ptr<Constructor>> m_constructors;
    std::vector<std::unique_ptr<Method>> m_methods;
    FieldLayoutState m_fieldLayoutState = FieldLayoutState::Unresolved;
    NomadIndex m_fieldStorageSize = 0;
    std::vector<StoredFieldLayout> m_fieldLayouts;
};

} // namespace nomad
