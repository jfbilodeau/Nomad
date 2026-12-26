// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <NativeCounterObject.hpp>

namespace nomad::test {

NativeCounterObject::NativeCounterObject(const NomadInteger value): m_value(value) {}

NomadInteger NativeCounterObject::getValue() const {
    return m_value;
}

void NativeCounterObject::setValue(const NomadInteger value) {
    m_value = value;
}

NomadInteger NativeCounterObject::advance(const NomadInteger amount) {
    m_value += amount;

    return m_value;
}

} // namespace nomad::test
