// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/script/Callable.hpp>

namespace nomad {

class NativeProperty;
class ClassType;
class CompositeType;
class Type;
class Hub;
enum class MemberVisibility;

DeclareId(PropertyId);

class Property {
public:
    Property(
        PropertyId id,
        const CompositeType* ownerType,
        NomadString name,
        const Type* valueType,
        NomadString doc = {}
    );
    Property(const Property&) = delete;
    Property& operator=(const Property&) = delete;
    virtual ~Property();

    [[nodiscard]] PropertyId getId() const;
    [[nodiscard]] const ClassType* getClassType() const;
    [[nodiscard]] const CompositeType* getOwnerType() const;
    [[nodiscard]] virtual const Hub* getDeclaringHub() const;
    [[nodiscard]] const NomadString& getName() const;
    [[nodiscard]] virtual const Type* getValueType() const;
    [[nodiscard]] const NomadString& getDoc() const;
    void setDocumentation(NomadString documentation);
    [[nodiscard]] MemberVisibility getVisibility() const;
    void setVisibility(MemberVisibility visibility);
    [[nodiscard]] MemberVisibility getSetterVisibility() const;
    void setSetterVisibility(MemberVisibility visibility);
    [[nodiscard]] virtual const NativeProperty* asNativeProperty() const;
    [[nodiscard]] virtual bool hasGetterMethod() const noexcept;
    [[nodiscard]] virtual bool hasSetterMethod() const noexcept;
    [[nodiscard]] virtual CallableId getGetterMethodId() const noexcept;
    [[nodiscard]] virtual CallableId getSetterMethodId() const noexcept;
    [[nodiscard]] virtual CallableId getGetterCallableId() const noexcept;
    [[nodiscard]] virtual CallableId getSetterCallableId() const noexcept;
    [[nodiscard]] bool hasGetterCallable() const noexcept;
    [[nodiscard]] bool hasSetterCallable() const noexcept;

protected:
    void setValueType(const Type* valueType);

private:
    const PropertyId m_id;
    const CompositeType* m_ownerType;
    NomadString m_name;
    const Type* m_valueType;
    NomadString m_doc;
    MemberVisibility m_visibility;
    MemberVisibility m_setterVisibility;
};

} // namespace nomad
