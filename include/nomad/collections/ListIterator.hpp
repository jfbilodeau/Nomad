// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/IteratorObject.hpp>
#include <nomad/script/Reference.hpp>

#include <cstdint>

namespace nomad {

class ListObject;

using ListObjectRef = Reference<ListObject>;

class ListIterator final : public IteratorObject {
public:
    explicit ListIterator(ListObject* list);
    ~ListIterator() override;

protected:
    [[nodiscard]] bool onMoveNext(RuntimeValue& value) override;

private:
    ListObjectRef m_list;
    std::uint64_t m_version;
    NomadIndex m_next = 0;
};

using ListIteratorRef = Reference<ListIterator>;

} // namespace nomad
