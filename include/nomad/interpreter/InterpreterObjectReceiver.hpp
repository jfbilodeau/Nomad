// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/interpreter/InterpreterReceiver.hpp>

#include <nomad/script/Reference.hpp>

namespace nomad {

class ClassType;
class NomadObject;

class InterpreterObjectReceiver final : public InterpreterReceiver {
public:
    // Retains a non-null object; the interpreter must outlive this wrapper.
    InterpreterObjectReceiver(
        const Interpreter& interpreter,
        const ClassType& type,
        NomadObject* object
    );
    ~InterpreterObjectReceiver() override;

    [[nodiscard]] InterpreterValue getValue() const override;
    [[nodiscard]] InterpreterValue getMemberValue(const MemberReference& member) const override;
    [[nodiscard]] InterpreterValue getMemberValue(NomadStringView propertyPath) const override;
    void setMemberValue(const MemberReference& member, const InterpreterValue& value) override;
    void setMemberValue(NomadStringView propertyPath, const InterpreterValue& value) override;
    [[nodiscard]] InterpreterValue callMethod(
        CallableId methodId,
        std::span<const InterpreterValue> arguments
    ) override;

private:
    Reference<NomadObject> m_object;
};

} // namespace nomad
