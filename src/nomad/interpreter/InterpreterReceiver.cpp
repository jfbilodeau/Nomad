#include <nomad/interpreter/InterpreterReceiver.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/CompositeType.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/Type.hpp>

#include <stdexcept>

namespace nomad {

InterpreterReceiver::InterpreterReceiver(const Interpreter& interpreter, const Type& type):
    m_interpreter(interpreter), m_type(type)
{}

InterpreterReceiver::~InterpreterReceiver() = default;

const Type* InterpreterReceiver::getType() const {
    return &m_type;
}

const Interpreter& InterpreterReceiver::getInterpreter() const {
    return m_interpreter;
}

MemberReference InterpreterReceiver::resolveMember(const NomadStringView name) const {
    const auto member = m_type.getRuntime()->getMemberId(&m_type, name);
    if (!member || m_type.getRuntime()->getMemberType(*member) == MemberType::Method) {
        throw std::invalid_argument("Unknown interpreter property '" + NomadString{name} + "'");
    }

    return *member;
}

} // namespace nomad
