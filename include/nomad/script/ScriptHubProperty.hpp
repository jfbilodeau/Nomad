// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Property.hpp>

namespace nomad {

class ScriptHubProperty final : public Property {
public:
    ScriptHubProperty(
        PropertyId id,
        const Hub* hub,
        NomadString name,
        const Function* getter,
        const Function* setter,
        NomadString sourceName = {}
    );

    [[nodiscard]] const Hub* getDeclaringHub() const override;
    [[nodiscard]] const Type* getValueType() const override;
    [[nodiscard]] const NomadString& getSourceName() const;
    [[nodiscard]] CallableId getGetterCallableId() const noexcept override;
    [[nodiscard]] CallableId getSetterCallableId() const noexcept override;

private:
    const Hub* m_hub;
    const Function* m_getter;
    const Function* m_setter;
    NomadString m_sourceName;
};

} // namespace nomad
