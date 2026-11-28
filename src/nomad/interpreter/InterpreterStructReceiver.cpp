#include <nomad/interpreter/InterpreterStructReceiver.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterStorage.hpp>

#include <nomad/script/Property.hpp>
#include <nomad/script/StructType.hpp>

#include <stdexcept>

namespace nomad {

InterpreterStructReceiver::InterpreterStructReceiver(
    const Interpreter& interpreter,
    const StructType& type,
    RuntimeValue* storage
):
    InterpreterReceiver(interpreter, type), m_storage(storage)
{
    if (type.getSize() != 0 && storage == nullptr) {
        throw std::invalid_argument("Borrowed struct storage cannot be null");
    }
}

InterpreterValue InterpreterStructReceiver::getValue() const {
    return InterpreterValue(getType(), getType()->getSize() == 0 ? std::span<const RuntimeValue>{} :
        std::span<const RuntimeValue>{m_storage, getType()->getSize()});
}

InterpreterValue InterpreterStructReceiver::getMemberValue(const MemberReference& member) const {
    const auto* owner = getType()->asStructType();
    if (const auto* propertyId = std::get_if<PropertyId>(&member)) {
        const auto* accessor = owner->getProperty(*propertyId);
        if (accessor == nullptr) {
            throw std::invalid_argument("Property does not match the struct type");
        }

        if (accessor->getGetterMethodId().isInvalid()) {
            throw std::invalid_argument("Property '" + accessor->getName() + "' is write-only");
        }

        return getInterpreter().runStructMethod(
            *owner,
            owner->getSize() == 0 ? std::span<RuntimeValue>{} :
                std::span<RuntimeValue>{m_storage, owner->getSize()},
            accessor->getGetterMethodId(), {}
        );
    }

    const auto* variableId = std::get_if<MemberVariableId>(&member);
    const auto* variable = variableId != nullptr ? owner->getVariable(*variableId) : nullptr;
    if (variable == nullptr) {
        throw std::invalid_argument("Stored property path does not match the struct type");
    }

    const auto* type = variable->getValueType();
    return InterpreterValue(type, type->getSize() == 0 ? std::span<const RuntimeValue>{} :
        std::span<const RuntimeValue>{m_storage + owner->getFieldOffset(*variableId), type->getSize()});
}

InterpreterValue InterpreterStructReceiver::getMemberValue(const NomadStringView propertyPath) const {
    const auto separator = propertyPath.find('.');
    const auto memberId = resolveMember(propertyPath.substr(0, separator));
    if (separator == NomadStringView::npos) {

        return getMemberValue(memberId);
    }

    const auto* owner = getType()->asStructType();
    const auto* nestedType = getType()->getRuntime()->getMemberValueType(memberId)->asStructType();
    if (nestedType == nullptr) {
        throw std::invalid_argument("Stored property paths require struct owners");
    }

    if (std::holds_alternative<PropertyId>(memberId)) {
        const auto current = getMemberValue(memberId);
        InterpreterStorage temporary(nestedType, current.getStorage());
        const InterpreterStructReceiver nested(getInterpreter(), *nestedType, temporary.getMutableStorage().data());

        return nested.getMemberValue(propertyPath.substr(separator + 1));
    }

    const InterpreterStructReceiver nested(
        getInterpreter(), *nestedType,
        nestedType->getSize() == 0 ? nullptr : m_storage + owner->getFieldOffset(std::get<MemberVariableId>(memberId))
    );

    return nested.getMemberValue(propertyPath.substr(separator + 1));
}

void InterpreterStructReceiver::setMemberValue(const MemberReference& member, const InterpreterValue& value) {
    if (const auto* propertyId = std::get_if<PropertyId>(&member)) {
        const auto* property = getType()->asStructType()->getProperty(*propertyId);
        if (property == nullptr) {
            throw std::invalid_argument("Property does not match the struct type");
        }

        if (property->getSetterMethodId().isInvalid()) {
            throw std::invalid_argument("Property '" + property->getName() + "' is read-only");
        }

        static_cast<void>(callMethod(property->getSetterMethodId(), {&value, 1}));

        return;
    }

    getInterpreter().setVariable(
        *getType()->asStructType(),
        getType()->getSize() == 0 ?
             std::span<RuntimeValue>{} :
            std::span<RuntimeValue>{m_storage, getType()->getSize()},
        std::get<MemberVariableId>(member),
        value
    );
}

void InterpreterStructReceiver::setMemberValue(
    const NomadStringView propertyPath,
    const InterpreterValue& value
) {
    const auto separator = propertyPath.find('.');
    const auto memberId = resolveMember(propertyPath.substr(0, separator));
    if (separator == NomadStringView::npos) {
        setMemberValue(memberId, value);

        return;
    }

    const auto* owner = getType()->asStructType();
    const auto* nestedType = getType()->getRuntime()->getMemberValueType(memberId)->asStructType();
    if (nestedType == nullptr) {
        throw std::invalid_argument("Stored property paths require struct owners");
    }

    if (std::holds_alternative<PropertyId>(memberId)) {
        const auto current = getMemberValue(memberId);
        InterpreterStorage temporary(nestedType, current.getStorage());
        InterpreterStructReceiver nested(getInterpreter(), *nestedType, temporary.getMutableStorage().data());
        nested.setMemberValue(propertyPath.substr(separator + 1), value);
    } else {
        InterpreterStructReceiver nested(
            getInterpreter(), *nestedType,
            nestedType->getSize() == 0 ? nullptr : m_storage + owner->getFieldOffset(std::get<MemberVariableId>(memberId))
        );
        nested.setMemberValue(propertyPath.substr(separator + 1), value);
    }
}

InterpreterValue InterpreterStructReceiver::callMethod(
    const CallableId methodId,
    const std::span<const InterpreterValue> arguments
) {
    return getInterpreter().runStructMethod(*getType()->asStructType(),
        getType()->getSize() == 0 ? std::span<RuntimeValue>{} :
            std::span<RuntimeValue>{m_storage, getType()->getSize()},
        methodId, arguments);
}

} // namespace nomad
