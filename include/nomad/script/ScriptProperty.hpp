// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Property.hpp>

namespace nomad {

class ScriptProperty final : public Property {
public:
    ScriptProperty(
        PropertyId id,
        const CompositeType* owner,
        NomadString name,
        const Method* getter,
        const Method* setter
    );

    [[nodiscard]] const Type* getValueType() const override;
    [[nodiscard]] bool hasGetterMethod() const noexcept override;
    [[nodiscard]] bool hasSetterMethod() const noexcept override;
    [[nodiscard]] CallableId getGetterMethodId() const noexcept override;
    [[nodiscard]] CallableId getSetterMethodId() const noexcept override;

private:
    const Method* m_getter;
    const Method* m_setter;
};

} // namespace nomad
