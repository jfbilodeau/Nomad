// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/IteratorObject.hpp>
#include <nomad/script/Reference.hpp>

namespace nomad {

class Array1dObject;

using Array1dObjectRef = Reference<Array1dObject>;

class ArrayIterator final : public IteratorObject {
public:
    explicit ArrayIterator(Array1dObject* array);
    ~ArrayIterator() override;

protected:
    [[nodiscard]] bool onMoveNext(RuntimeValue& value) override;

private:
    Array1dObjectRef m_array;
    NomadIndex m_next = 0;
};

using ArrayIteratorRef = Reference<ArrayIterator>;

} // namespace nomad
