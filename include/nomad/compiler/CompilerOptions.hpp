// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

namespace nomad {

class CompilerOptions {
public:
    [[nodiscard]] bool getAssertionsEnabled() const;
    void setAssertionsEnabled(bool enabled);

private:
    bool m_assertionsEnabled = true;
};

} // namespace nomad
