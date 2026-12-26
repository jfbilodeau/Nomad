#include <nomad/interpreter/InterpreterCallFrame.hpp>

#include <nomad/script/Callable.hpp>
#include <nomad/script/Closure.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <limits>
#include <stdexcept>

namespace nomad {

namespace {

NomadIndex addArgumentSlots(const NomadIndex count, const NomadIndex added) {
    if (added > std::numeric_limits<NomadIndex>::max() - count) {
        throw NomadException("Argument storage size exceeds the maximum slot count");
    }

    return count + added;
}

NomadIndex getCaptureSlotCount(const ScriptFunction& function) {
    auto count = NomadIndex{0};
    for (const auto& capture : function.getCaptures()) {
        count = addArgumentSlots(count, capture.type->getSize());
    }

    return count;
}

NomadIndex getCaptureSlotCount(const Closure& closure) {
    auto count = NomadIndex{0};
    for (auto index = NomadIndex{0}; index < closure.getCaptureCount(); ++index) {
        count = addArgumentSlots(count, closure.getCaptureStorage(index).size());
    }

    return count;
}

NomadIndex getArgumentSlotCount(
    const std::span<const InterpreterValue> arguments,
    const Closure* closure
) {
    auto count = closure == nullptr ? NomadIndex{0} : getCaptureSlotCount(*closure);
    for (const auto& argument : arguments) {
        count = addArgumentSlots(count, argument.getStorage().size());
    }

    return count;
}

} // namespace

InterpreterCallFrame::InterpreterCallFrame(
    VirtualMachine& machine,
    const ScriptFunction& function
):
    InterpreterCallFrame(machine, function, function.getReturnType(), nullptr, getCaptureSlotCount(function))
{
    const auto& captures = function.getCaptures();
    const auto* parent = machine.getCurrentCallable();
    if (
        function.getParameterCount() != captures.size() ||
        (!captures.empty() && (parent == nullptr || function.getParentId() != parent->getId()))
    ) {
        throw NomadBug("Compiled frame invocation requires captures from the active parent and no explicit arguments");
    }

    for (auto index = captures.size(); index > 0; --index) {
        const auto& capture = captures[index - 1];
        const auto size = capture.type->getSize();
        switch (capture.source) {
            case CaptureSource::Variable:
                copyArgument(
                    *capture.type,
                    machine.getFunctionVariableStorage(capture.variableId)
                );
                break;

            case CaptureSource::Parameter:
                copyArgument(
                    *capture.type,
                    machine.getParameterStorage(parent->getParameterOffset(capture.parameterId), size)
                );
                break;

            case CaptureSource::Receiver:
                if (capture.type->isStruct()) {
                    std::span<const RuntimeValue> storage;
                    if (size != 0) {
                        const auto layout = parent->getCallStorageLayout();
                        const auto pointer = machine.getParameterStorage(*layout.receiverOffset, 1);
                        storage = {pointer[0].getStorageAddress(), size};
                    }

                    copyArgument(*capture.type, storage);
                } else {
                    RuntimeValue receiver;
                    receiver.setObjectValue(machine.getScriptReceiver());
                    copyArgument(*capture.type, std::span<const RuntimeValue>{&receiver, 1});
                }

                break;

            default:
                throw NomadBug("Invalid frame capture source");
        }

    }

}

InterpreterCallFrame::InterpreterCallFrame(
    VirtualMachine& machine,
    const Callable& callable,
    const std::span<const InterpreterValue> arguments,
    const Type* resultType,
    RuntimeValue* receiverStorage,
    const Closure* closure
):
    InterpreterCallFrame(
        machine,
        callable,
        resultType,
        receiverStorage,
        getArgumentSlotCount(arguments, closure)
    )
{
    const auto captureCount = closure != nullptr ? closure->getCaptureCount() : 0;
    if (arguments.size() + captureCount != callable.getParameterCount()) {
        throw NomadBug("Interpreter call argument count does not match the callable");
    }

    if (closure != nullptr) {
        copyCaptures(*closure);
    }

    for (auto index = arguments.size(); index > 0; --index) {
        const auto& argument = arguments[index - 1];
        copyArgument(*argument.getType(), argument.getStorage());
    }

}

InterpreterCallFrame::InterpreterCallFrame(
    VirtualMachine& machine,
    const Closure& closure,
    const std::span<const RuntimeValue> arguments
):
    InterpreterCallFrame(
        machine,
        *closure.getFunction(),
        closure.getFunction()->getReturnType(),
        nullptr,
        addArgumentSlots(arguments.size(), getCaptureSlotCount(closure)),
        false
    )
{
    const auto* function = closure.getFunction();
    if (arguments.size() + closure.getCaptureCount() != function->getParameterCount()) {
        throw NomadBug("Interpreter call argument count does not match the callable");
    }

    copyCaptures(closure);
    for (auto index = arguments.size(); index > 0; --index) {
        copyArgument(
            *function->getParameterType(toNomadId(index - 1)),
            std::span<const RuntimeValue>{&arguments[index - 1], 1}
        );
    }

}

InterpreterCallFrame::InterpreterCallFrame(
    VirtualMachine& machine,
    const Callable& callable,
    const Type* resultType,
    RuntimeValue* receiverStorage,
    const NomadIndex argumentSlotCount,
    const bool ownsScalarResult
):
    m_machine(machine),
    m_resultType(resultType),
    m_ownsScalarResult(ownsScalarResult),
    m_savedResult(machine.getResult()),
    m_savedIntermediate(machine.getIntermediate())
{
    const auto layout = callable.getCallStorageLayout(argumentSlotCount);
    if (m_resultType->isStruct()) {
        const auto size = m_resultType->getSize();
        if (size != 0) {
            m_resultStorage = std::make_unique<RuntimeValue[]>(size);
        }
    }

    if (
        layout.receiverOffset.has_value() &&
        callable.getType() == CallableType::Method &&
        receiverStorage == nullptr
    ) {
        throw NomadBug("Struct method frame requires borrowed receiver storage");
    }

    m_arguments.reserve(callable.getParameterCount());
    m_machine.reserveLocals(layout.stackSlotCount);
    if (layout.stackSlotCount != 0) {
        m_argumentStorage = {
            m_machine.getStackAddress(layout.stackSlotCount - 1),
            layout.stackSlotCount
        };
    }

    if (layout.returnOffset.has_value()) {
        m_argumentStorage[layout.stackSlotCount - 1 - *layout.returnOffset].setStorageAddress(
            getResult()
        );
    }

    if (layout.receiverOffset.has_value()) {
        m_argumentStorage[layout.stackSlotCount - 1 - *layout.receiverOffset].setStorageAddress(
            receiverStorage != nullptr ? receiverStorage : getResult()
        );
    }

    m_argumentOffset = layout.stackSlotCount - layout.argumentSlotCount;
    m_machine.setResult(RuntimeValue{});
    m_machine.setIntermediate(RuntimeValue{});
}

InterpreterCallFrame::InterpreterCallFrame(
    VirtualMachine& machine,
    const Closure& closure,
    const NomadIndex parameterOffset
):
    InterpreterCallFrame(
        machine,
        *closure.getFunction(),
        closure.getFunction()->getReturnType(),
        nullptr,
        closure.getFunction()->getParameterStorageSize(),
        false
    )
{
    copyCaptures(closure);
    const auto* function = closure.getFunction();
    const auto explicitCount = function->getParameterCount() - closure.getCaptureCount();
    for (auto index = explicitCount; index > 0; --index) {
        const auto* type = function->getParameterType(toNomadId(index - 1));
        copyArgument(
            *type,
            machine.getParameterStorage(
                parameterOffset + function->getParameterOffset(toNomadId(index - 1)),
                type->getSize()
            )
        );
    }
}

InterpreterCallFrame::~InterpreterCallFrame() {
    if (m_resultType->isStruct()) {
        if (m_resultStorage != nullptr) {
            m_resultType->freeValue(m_resultStorage.get());
        }
    } else if (m_ownsScalarResult) {
        m_resultType->freeValue(&m_machine.getResult());
    }

    releaseArguments();
    m_machine.setResult(m_savedResult);
    m_machine.setIntermediate(m_savedIntermediate);
}

RuntimeValue* InterpreterCallFrame::getResult() const {
    if (getResultSize() == 0) {
        return nullptr;
    }

    return m_resultType->isStruct() ? m_resultStorage.get() : &m_machine.getResult();
}

NomadIndex InterpreterCallFrame::getResultSize() const {

    return m_resultType->getSize();
}

InterpreterValue InterpreterCallFrame::getResultValue() const {

    return InterpreterValue(m_resultType, std::span<const RuntimeValue>{getResult(), getResultSize()});
}

RuntimeValue InterpreterCallFrame::releaseResult() {
    if (m_resultType->isStruct()) {
        throw std::invalid_argument("Raw call results require scalar or reference storage");
    }

    const auto result = m_machine.getResult();
    m_machine.setResult(RuntimeValue{});

    return result;
}

void InterpreterCallFrame::copyArgument(
    const Type& type,
    const std::span<const RuntimeValue> storage
) {
    if (
        storage.size() != type.getSize() ||
        m_argumentOffset > m_argumentStorage.size() ||
        storage.size() > m_argumentStorage.size() - m_argumentOffset
    ) {
        throw NomadBug("Interpreter call argument storage does not match the callable");
    }

    m_arguments.push_back({&type, m_argumentOffset, storage.size()});
    if (!storage.empty()) {
        type.copyValue(storage.data(), m_argumentStorage.data() + m_argumentOffset);
    }

    m_argumentOffset += storage.size();
}

void InterpreterCallFrame::copyCaptures(const Closure& closure) {
    for (auto index = closure.getCaptureCount(); index > 0; --index) {
        copyArgument(
            *closure.getCaptureType(index - 1),
            closure.getCaptureStorage(index - 1)
        );
    }

}

void InterpreterCallFrame::releaseArguments() noexcept {
    for (const auto& argument : m_arguments) {
        if (argument.size != 0) {
            argument.type->freeValue(m_argumentStorage.data() + argument.offset);
        }
    }

    m_machine.popN(m_argumentStorage.size());
}

} // namespace nomad
