#pragma once

#include <nomad/interpreter/InterpreterValue.hpp>

#include <nomad/script/RuntimeValue.hpp>

#include <boost/container/small_vector.hpp>

#include <memory>
#include <span>

namespace nomad {

class Callable;
class Closure;
class ScriptFunction;
class Type;
class VirtualMachine;

class InterpreterCallFrame {
public:
    // Borrows receiver slots; struct constructors use their result storage.
    InterpreterCallFrame(
        VirtualMachine& machine,
        const Callable& callable,
        std::span<const InterpreterValue> arguments,
        const Type* resultType,
        RuntimeValue* receiverStorage = nullptr,
        const Closure* closure = nullptr
    );
    // Raw closure-call frames borrow the scalar result until a completed result is released.
    InterpreterCallFrame(
        VirtualMachine& machine,
        const Closure& closure,
        std::span<const RuntimeValue> arguments
    );
    // Copies native-call arguments/captures and borrows the scalar result until releaseResult transfers it.
    InterpreterCallFrame(
        VirtualMachine& machine,
        const Closure& closure,
        NomadIndex parameterOffset
    );
    InterpreterCallFrame(
        VirtualMachine& machine,
        const ScriptFunction& function
    );
    InterpreterCallFrame(const InterpreterCallFrame&) = delete;
    InterpreterCallFrame& operator=(const InterpreterCallFrame&) = delete;
    ~InterpreterCallFrame();

    // Borrows writable result slots until frame destruction; zero-sized results use nullptr.
    [[nodiscard]] RuntimeValue* getResult() const;
    [[nodiscard]] NomadIndex getResultSize() const;
    // Copies the complete result into an independent owned value.
    [[nodiscard]] InterpreterValue getResultValue() const;
    // Transfers a scalar result without copying or retaining it.
    [[nodiscard]] RuntimeValue releaseResult();

private:
    InterpreterCallFrame(
        VirtualMachine& machine,
        const Callable& callable,
        const Type* resultType,
        RuntimeValue* receiverStorage,
        NomadIndex argumentSlotCount,
        bool ownsScalarResult = true
    );

    struct ArgumentStorage {
        const Type* type;
        NomadIndex offset;
        NomadIndex size;
    };

    void copyArgument(const Type& type, std::span<const RuntimeValue> storage);
    void copyCaptures(const Closure& closure);
    void releaseArguments() noexcept;

    VirtualMachine& m_machine;
    const Type* m_resultType;
    const bool m_ownsScalarResult;
    RuntimeValue m_savedResult;
    RuntimeValue m_savedIntermediate;
    std::unique_ptr<RuntimeValue[]> m_resultStorage;
    std::span<RuntimeValue> m_argumentStorage;
    // Inline capacity counts logical arguments/captures, not their value-storage slots.
    boost::container::small_vector<ArgumentStorage, 1> m_arguments;
    NomadIndex m_argumentOffset = 0;
};

} // namespace nomad
