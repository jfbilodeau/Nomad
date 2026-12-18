// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NomadObject.hpp>

#include <concepts>
#include <cstddef>
#include <utility>

namespace nomad {

// Object may be forward-declared, but its NomadObject inheritance must be visible when references are used.
template<typename Object>
class Reference {
public:
    Reference() noexcept = default;
    Reference(std::nullptr_t) noexcept {}

    explicit Reference(Object* object) noexcept:
        m_object(object)
    {
        nomad::addRef(m_object);
    }

    Reference(const Reference& other) noexcept:
        Reference(other.m_object)
    {}

    Reference(Reference&& other) noexcept:
        m_object(other.detach())
    {}

    template<typename Other>
        requires std::convertible_to<Other*, Object*>
    Reference(const Reference<Other>& other) noexcept:
        Reference(other.get())
    {}

    template<typename Other>
        requires std::convertible_to<Other*, Object*>
    Reference(Reference<Other>&& other) noexcept:
        m_object(other.detach())
    {}

    ~Reference() noexcept {
        nomad::releaseRef(m_object);
    }

    Reference& operator=(const Reference& other) noexcept {
        reset(other.m_object);

        return *this;
    }

    Reference& operator=(Reference&& other) noexcept {
        auto replacement = Reference(std::move(other));
        swap(replacement);

        return *this;
    }

    [[nodiscard]] static Reference adopt(Object* object) noexcept {
        auto reference = Reference{};
        reference.m_object = object;

        return reference;
    }

    [[nodiscard]] Object* get() const noexcept {
        return m_object;
    }

    [[nodiscard]] Object* detach() noexcept {
        return std::exchange(m_object, nullptr);
    }

    void reset(Object* object = nullptr) noexcept {
        auto replacement = Reference(object);
        swap(replacement);
    }

    void swap(Reference& other) noexcept {
        std::swap(m_object, other.m_object);
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return m_object != nullptr;
    }

    [[nodiscard]] Object& operator*() const noexcept {
        return *m_object;
    }

    [[nodiscard]] Object* operator->() const noexcept {
        return m_object;
    }

    [[nodiscard]] bool operator==(const Reference& other) const noexcept = default;

    [[nodiscard]] bool operator==(std::nullptr_t) const noexcept {
        return m_object == nullptr;
    }

private:
    Object* m_object = nullptr;
};

} // namespace nomad
