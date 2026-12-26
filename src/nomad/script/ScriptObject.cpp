// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/ScriptObject.hpp>

#include <nomad/script/ClassType.hpp>

namespace nomad {

namespace {

const ClassType& requireClassType(const ClassType* type) {
    if (type == nullptr) {
        throw NomadException("Script object requires a class type");
    }

    return *type;
}

} // namespace

ScriptObject::ScriptObject(const ClassType* classType):
    m_classType(classType),
    m_fields(requireClassType(classType))
{}

ScriptObject::~ScriptObject() = default;

ScriptObject* ScriptObject::asScriptObject() noexcept {

    return this;
}

const ScriptObject* ScriptObject::asScriptObject() const noexcept {

    return this;
}

const ClassType* ScriptObject::getClassType() const {
    return m_classType;
}

NomadIndex ScriptObject::getFieldCount() const {
    return m_fields.getFieldCount();
}

const RuntimeValue& ScriptObject::getField(const NomadIndex index) const {
    return m_fields.getField(index);
}

void ScriptObject::setField(const NomadIndex index, const RuntimeValue& value) {
    m_fields.setField(index, value);
}

std::span<RuntimeValue> ScriptObject::getFieldStorage(const NomadIndex index) {
    return m_fields.getFieldStorage(index);
}

std::span<const RuntimeValue> ScriptObject::getFieldStorage(const NomadIndex index) const {
    return m_fields.getFieldStorage(index);
}

void ScriptObject::setFieldStorage(
    const NomadIndex index,
    const std::span<const RuntimeValue> value,
    const std::span<RuntimeValue> scratch
) {
    m_fields.setFieldStorage(index, value, scratch);
}

} // namespace nomad
