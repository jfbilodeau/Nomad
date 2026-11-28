#include <nomad/interpreter/InterpreterObjectReceiver.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterStorage.hpp>
#include <nomad/interpreter/InterpreterStructReceiver.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/NativeProperty.hpp>
#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/StructType.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <stdexcept>
#include <vector>

namespace nomad {

InterpreterObjectReceiver::InterpreterObjectReceiver(
    const Interpreter& interpreter,
    const ClassType& type,
    NomadObject* object
):
    InterpreterReceiver(interpreter, type),
    m_object(object)
{
    nomad::addRef(m_object);
}

InterpreterObjectReceiver::~InterpreterObjectReceiver() {
    nomad::releaseRef(m_object);
}

InterpreterValue InterpreterObjectReceiver::getValue() const {
    RuntimeValue value;
    value.setObjectValue(m_object);
    return InterpreterValue(getType(), value);
}

InterpreterValue InterpreterObjectReceiver::getMemberValue(const MemberReference& member) const {
    auto* runtime = getType()->getRuntime();
    if (const auto* propertyId = std::get_if<PropertyId>(&member)) {
        const auto* property = runtime->getProperty(*propertyId);
        if (property == nullptr) {
            throw std::invalid_argument("Invalid interpreter property getter");
        }

        if (property->hasGetterMethod()) {

            return getInterpreter().runObjectMethod(
                *getType()->asClassType(), m_object, property->getGetterMethodId(), {}
            );
        }

        if (property->hasSetterMethod()) {
            throw std::invalid_argument("Property '" + property->getName() + "' is write-only");
        }

        if (property->getValueType()->isStruct()) {
            throw std::invalid_argument("Struct properties require a getter method");
        }

        RuntimeValue receiver;
        receiver.setObjectValue(m_object);
        RuntimeValue result;
        const RuntimeValueGuard guard(*property->getValueType(), &result);
        getInterpreter().getVirtualMachine().getNativeProperty(*propertyId, receiver, result);

        return InterpreterValue(property->getValueType(), result);
    }

    const auto* variableId = std::get_if<MemberVariableId>(&member);
    const auto* variable = variableId != nullptr ? runtime->getVariable(*variableId) : nullptr;
    if (variable == nullptr) {
        throw std::invalid_argument("Invalid interpreter variable getter");
    }

    const auto* type = variable->getValueType();
    if (type->isStruct()) {
        const auto* object = m_object != nullptr ? m_object->asScriptObject() : nullptr;
        if (object == nullptr || object->getClassType() != variable->getOwnerType()) {
            getInterpreter().getVirtualMachine().fault("Stored property receiver has no matching field storage");
        }

        return InterpreterValue(type, object->getFieldStorage(
            variable->getOwnerType()->getFieldIndex(*variableId)));
    }
    RuntimeValue receiver;
    receiver.setObjectValue(m_object);
    RuntimeValue result;
    const RuntimeValueGuard guard(*type, &result);
    getInterpreter().getVirtualMachine().getVariable(*variableId, receiver, result);

    return InterpreterValue(type, result);
}

InterpreterValue InterpreterObjectReceiver::getMemberValue(const NomadStringView propertyPath) const {
    const auto separator = propertyPath.find('.');
    const auto memberId = resolveMember(propertyPath.substr(0, separator));
    if (separator == NomadStringView::npos) {

        return getMemberValue(memberId);
    }

    const auto* type = getType()->getRuntime()->getMemberValueType(memberId)->asStructType();
    if (type == nullptr) {
        throw std::invalid_argument("Stored property paths require struct owners");
    }

    if (std::holds_alternative<PropertyId>(memberId)) {
        const auto current = getMemberValue(memberId);
        InterpreterStorage temporary(type, current.getStorage());
        const InterpreterStructReceiver nested(getInterpreter(), *type, temporary.getMutableStorage().data());

        return nested.getMemberValue(propertyPath.substr(separator + 1));
    }

    auto* object = m_object != nullptr ? m_object->asScriptObject() : nullptr;
    if (object == nullptr || object->getClassType() != getType()) {
        getInterpreter().getVirtualMachine().fault("Stored property receiver has no matching field storage");
    }

    const InterpreterStructReceiver nested(
        getInterpreter(), *type,
        object->getFieldStorage(getType()->asClassType()->getFieldIndex(std::get<MemberVariableId>(memberId))).data()
    );

    return nested.getMemberValue(propertyPath.substr(separator + 1));
}

void InterpreterObjectReceiver::setMemberValue(const MemberReference& member, const InterpreterValue& value) {
    auto* runtime = getType()->getRuntime();
    if (const auto* propertyId = std::get_if<PropertyId>(&member)) {
        const auto* property = runtime->getProperty(*propertyId);
        if (property == nullptr) {
            throw std::invalid_argument("Invalid interpreter property setter");
        }

        if (property->hasSetterMethod()) {
            static_cast<void>(getInterpreter().runObjectMethod(
                *getType()->asClassType(), m_object, property->getSetterMethodId(), {&value, 1}));

            return;
        }

        if (property->hasGetterMethod()) {
            throw std::invalid_argument("Property '" + property->getName() + "' is read-only");
        }

        RuntimeValue receiver;
        receiver.setObjectValue(m_object);
        getInterpreter().getVirtualMachine().setNativeProperty(*propertyId, receiver, value.getValue());

        return;
    }

    const auto* variableId = std::get_if<MemberVariableId>(&member);
    const auto* variable = variableId != nullptr ? runtime->getVariable(*variableId) : nullptr;
    if (variable == nullptr) {
        throw std::invalid_argument("Invalid interpreter variable setter");
    }

    const auto* type = variable->getValueType();
    if (type->isStruct()) {
        auto* object = m_object != nullptr ? m_object->asScriptObject() : nullptr;
        if (object == nullptr || object->getClassType() != variable->getOwnerType()) {
            getInterpreter().getVirtualMachine().fault("Stored property receiver has no matching field storage");
        }
        if (type != value.getType()) {
            throw std::invalid_argument("Stored property assignment requires a matching value type");
        }
        std::vector<RuntimeValue> scratch(type->getAssignmentScratchSize());
        object->setFieldStorage(variable->getOwnerType()->getFieldIndex(*variableId), value.getStorage(), scratch);
        return;
    }
    RuntimeValue receiver;
    receiver.setObjectValue(m_object);
    getInterpreter().getVirtualMachine().setVariable(*variableId, receiver, value.getValue());
}

InterpreterValue InterpreterObjectReceiver::callMethod(
    const CallableId methodId,
    const std::span<const InterpreterValue> arguments
) {
    return getInterpreter().runObjectMethod(*getType()->asClassType(), m_object, methodId, arguments);
}

void InterpreterObjectReceiver::setMemberValue(
    const NomadStringView propertyPath,
    const InterpreterValue& value
) {
    const auto separator = propertyPath.find('.');
    const auto propertyId = resolveMember(propertyPath.substr(0, separator));
    if (separator == NomadStringView::npos) {
        setMemberValue(propertyId, value);
        return;
    }
    const auto* type = getType()->getRuntime()->getMemberValueType(propertyId)->asStructType();
    if (type == nullptr) {
        throw std::invalid_argument("Stored property paths require struct owners");
    }
    if (std::holds_alternative<PropertyId>(propertyId)) {
            const auto current = getMemberValue(propertyId);
            InterpreterStorage temporary(type, current.getStorage());
            InterpreterStructReceiver nested(getInterpreter(), *type, temporary.getMutableStorage().data());
            nested.setMemberValue(propertyPath.substr(separator + 1), value);
            return;
    }
    auto* object = m_object != nullptr ? m_object->asScriptObject() : nullptr;
    if (object == nullptr || object->getClassType() != getType()) {
        getInterpreter().getVirtualMachine().fault("Stored property receiver has no matching field storage");
    }
    InterpreterStructReceiver nested(
        getInterpreter(), *type,
        object->getFieldStorage(getType()->asClassType()->getFieldIndex(std::get<MemberVariableId>(propertyId))).data()
    );
    nested.setMemberValue(propertyPath.substr(separator + 1), value);
}

} // namespace nomad
