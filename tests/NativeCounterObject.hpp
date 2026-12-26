// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NomadObject.hpp>

namespace nomad::test {

class NativeCounterObject final : public NomadObject {
public:
    explicit NativeCounterObject(NomadInteger value);
    [[nodiscard]] NomadInteger getValue() const;
    void setValue(NomadInteger value);
    [[nodiscard]] NomadInteger advance(NomadInteger amount);

private:
    NomadInteger m_value;
};

} // namespace nomad::test
