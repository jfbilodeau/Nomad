// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/CompilerOptions.hpp>

namespace nomad {

bool CompilerOptions::getAssertionsEnabled() const {
    return m_assertionsEnabled;
}

void CompilerOptions::setAssertionsEnabled(const bool enabled) {
    m_assertionsEnabled = enabled;
}

} // namespace nomad
