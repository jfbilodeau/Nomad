// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/Documentation.hpp>
#include <nomad/script/NativeMember.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/OpCode.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/RuntimeValue.hpp>
#include <nomad/script/ScriptCallable.hpp>

#include <boost/container/small_vector.hpp>

#include <functional>
#include <span>
#include <vector>

namespace nomad {

class VirtualMachine;
class Runtime;
class ScriptFunction;
class ScriptMethod;
class ScriptCallableBase;
enum class IdentifierType;

class VirtualMachineException : public NomadException {
public:
    explicit VirtualMachineException(const NomadString& message) : NomadException(message) {}
};

class VirtualMachine {
public:
    explicit VirtualMachine(Runtime* runtime, NomadIndex stackSize = 1024);
    VirtualMachine(const VirtualMachine& other) = delete;
    ~VirtualMachine();

    struct ExecutionState {
        NomadIndex instructionIndex;
        NomadIndex stackIndex;
        NomadIndex parameterIndex;
        NomadIndex variableIndex;
        bool running;
        RuntimeValue receiver;
    };

    // Raw execution state borrows storage and receiver references; it does not own call values.
    // Restoring registers after a fault does not unwind bytecode-owned locals, arguments, or temporaries.
    [[nodiscard]] ExecutionState captureExecutionState() const noexcept;
    void restoreExecutionState(const ExecutionState& state) noexcept;
    // Arguments are already on the stack; their owner releases them after restoring execution state.
    void enterScriptFrame(const ScriptCallableBase& callable, const RuntimeValue& receiver = RuntimeValue{});
    void enterNativeFrame(const RuntimeValue& receiver = RuntimeValue{});
    void executeScript();

    [[nodiscard]] Runtime* getRuntime() const { return m_runtime; }

    // The host initializes shared script state through Runtime::initializeScripts before execution.
    // With returnValue, the caller receives an owned copy and must free it through the return type.
    // Without returnValue, closure results of any type are discarded without copying.
    // Explicit arguments and raw returnValue results remain scalar/reference-only.
    void executeFunction(const Closure* closure, const std::vector<RuntimeValue>& args);
    void executeFunction(const Closure* closure, const std::vector<RuntimeValue>& args, RuntimeValue& returnValue);
    void executeFunction(CallableId functionId);
    void executeFunction(CallableId functionId, const std::vector<RuntimeValue>& args);
    void executeFunction(CallableId functionId, const std::vector<RuntimeValue>& args, RuntimeValue& returnValue);

    void setFunctionVariableValue(VariableId variableId, const RuntimeValue& value);
    [[nodiscard]] const RuntimeValue& getFunctionVariableValue(VariableId variableId) const;
    // Borrows complete local slots from the active script frame; zero-sized locals use an empty view.
    [[nodiscard]] std::span<RuntimeValue> getFunctionVariableStorage(VariableId variableId);
    [[nodiscard]] std::span<const RuntimeValue> getFunctionVariableStorage(VariableId variableId) const;
    // Trusted physical ranges; nonempty views require valid storage in the intended frame.
    [[nodiscard]] std::span<RuntimeValue> getLocalStorage(NomadIndex offset, NomadIndex count);
    [[nodiscard]] std::span<const RuntimeValue> getLocalStorage(NomadIndex offset, NomadIndex count) const;
    [[nodiscard]] std::span<RuntimeValue> getParameterStorage(NomadIndex offset, NomadIndex count);
    [[nodiscard]] std::span<const RuntimeValue> getParameterStorage(NomadIndex offset, NomadIndex count) const;
    [[nodiscard]] std::span<RuntimeValue> getEnclosingParameterStorage(NomadIndex offset, NomadIndex count);
    [[nodiscard]] std::span<const RuntimeValue> getEnclosingParameterStorage(NomadIndex offset, NomadIndex count) const;
    // Trusted nonempty storage; offsets and address-slot provenance are compiler-verified.
    [[nodiscard]] RuntimeValue* getLocalAddress(NomadIndex offset) { return m_stack.data() + m_variableIndex + offset; }
    [[nodiscard]] RuntimeValue* getParameterAddress(NomadIndex distance) { return m_stack.data() + m_parameterIndex - distance; }
    [[nodiscard]] RuntimeValue* getStackAddress(NomadIndex distance) { return m_stack.data() + m_stackIndex - distance; }
    [[nodiscard]] RuntimeValue& getStorageParameter(
        NomadIndex pointerOffset,
        NomadIndex fieldOffset
    ) {
        return m_stack[m_parameterIndex - pointerOffset].getStorageAddress()[fieldOffset];
    }
    [[nodiscard]] const RuntimeValue& getStorageParameter(
        NomadIndex pointerOffset,
        NomadIndex fieldOffset
    ) const {
        return m_stack[m_parameterIndex - pointerOffset].getStorageAddress()[fieldOffset];
    }
    void pushStorageAddress(RuntimeValue* address);
    // Copies raw slots without retaining references; fails before changing the stack if the range will not fit.
    void pushStorage(std::span<const RuntimeValue> storage);
    [[nodiscard]] RuntimeValue& getStorage(const NomadIndex offset) {
        return m_intermediate.getStorageAddress()[offset];
    }

    // Borrows input values for the synchronous call; stack copies retain what they own.
    void run(
        const ScriptFunction* function,
        const std::vector<RuntimeValue>& args,
        std::span<const RuntimeValue> captures = {}
    );
    void run(const Closure& closure, std::span<const RuntimeValue> arguments);
    // Caller owns prepared argument/result slots; execution restores the enclosing frame.
    void executeClosure(const Closure& closure);
    void executeFunction(const ScriptFunction& function);
    // Compiler-verified constructor and body; arguments are owned stack copies the caller frees/pops.
    [[nodiscard]] NomadObject* createNativeObject(CallableId constructorId);
    [[nodiscard]] NomadObject* createScriptObject(CallableId constructorId);
    // Fresh destination storage; nonempty receivers also have a hidden pointer below the arguments.
    void createNativeStruct(RuntimeValue* destination, CallableId constructorId);
    void createScriptStruct(RuntimeValue* destination, CallableId constructorId);
    void stop(const RuntimeValue& result);
    [[noreturn]] void fault(const NomadString& faultMessage) const;

    // Borrows the active script frame's callable, independently of the current instruction pointer.
    [[nodiscard]] const ScriptCallableBase* getCurrentCallable() const;
    [[nodiscard]] NomadIndex getParameterIndex() const { return m_parameterIndex; }
    [[nodiscard]] NomadIndex getVariableIndex() const { return m_variableIndex; }
    // Borrows the active script's object receiver, or null for functions, auto-static methods, and struct receivers.
    [[nodiscard]] NomadObject* getScriptReceiver() const;

    void allocateScriptObject(TypeId typeId);
    void callScriptFunction(
        const ScriptCallableBase& callable,
        NomadIndex reservedStackSlots
    );
    void callScriptMethod(
        const ScriptCallableBase& callable,
        NomadIndex reservedStackSlots
    );
    void callNativeFunction(CallableId nativeFunctionId);
    void callNativeMethod(CallableId methodId);
    void returnFunction(NomadIndex variableCount);

    void getNativeProperty(PropertyId propertyId, const RuntimeValue& receiver, RuntimeValue& result);
    void setNativeProperty(PropertyId propertyId, const RuntimeValue& receiver, const RuntimeValue& value);
    void getVariable(MemberVariableId variableId, const RuntimeValue& receiver, RuntimeValue& result);
    void setVariable(MemberVariableId variableId, const RuntimeValue& receiver, const RuntimeValue& value);
    [[nodiscard]] RuntimeValue& getStoredProperty(NomadIndex offset);
    // The compiler supplies ordered, nonempty inclusive bounds; the owner remains retained by the caller.
    [[nodiscard]] RuntimeValue* getStoredPropertyAddress(
        const RuntimeValue& receiver,
        NomadIndex firstOffset,
        NomadIndex lastOffset
    );
    void callNativeIndexer(IndexerId indexerId, const RuntimeValue& receiver, bool write);
    void runNativeIndexer(
        IndexerId indexerId,
        const std::vector<RuntimeValue>& args,
        const RuntimeValue& receiver,
        bool write
    );
    [[nodiscard]] NomadObject* getThis() const;

    template<typename Object>
    [[nodiscard]] Object* getThisAs() const;

    [[nodiscard]]
    ClosureRef createClosure(
        const Runtime* runtime,
        CallableId functionId
    ) const;

    void setResult(const RuntimeValue& result) { m_result = result; }
    void setIntegerResult(NomadInteger result) { m_result.setIntegerValue(result); }
    void setFloatResult(NomadFloat result) { m_result.setFloatValue(result); }
    void setBooleanResult(NomadBoolean result) { m_result.setBooleanValue(result); }
    void setIdResult(NomadId result) { m_result.setIdValue(result); }
    void setStringResult(const NomadString& result) { m_result.setStringValue(result); }
    void setStringResult(const NomadChar* result) { m_result.setStringValue(result); }
    // Takes over the caller's reference.
    void setStringResult(NomadStringObject* result) { m_result.setObjectValue(result); }

    [[nodiscard]] const RuntimeValue& getResult() const { return m_result; }
    [[nodiscard]] RuntimeValue& getResult() { return m_result; }
    [[nodiscard]] NomadInteger getIntegerResult() const { return m_result.getIntegerValue(); }
    [[nodiscard]] NomadFloat getFloatResult() const { return m_result.getFloatValue(); }
    [[nodiscard]] NomadBoolean getBooleanResult() const { return m_result.getBooleanValue(); }
    [[nodiscard]] NomadStringObject* getStringResult() const { return m_result.getStringObject(); }

    void setIntermediate(const RuntimeValue& intermediate) { m_intermediate = intermediate; }
    void setBooleanIntermediate(const NomadBoolean intermediate) { m_intermediate.setBooleanValue(intermediate); }
    void setIntegerIntermediate(const NomadInteger intermediate) { m_intermediate.setIntegerValue(intermediate); }
    void setFloatIntermediate(const NomadFloat intermediate) { m_intermediate.setFloatValue(intermediate); }
    void setIdIntermediate(const NomadId intermediate) { m_intermediate.setIdValue(intermediate); }
    void setStringIntermediate(const NomadString& intermediate) { m_intermediate.setStringValue(intermediate); }
    void setStringIntermediate(const NomadChar* intermediate) { m_intermediate.setStringValue(intermediate); }
    // Takes over the caller's reference.
    void setStringIntermediate(NomadStringObject* intermediate) { m_intermediate.setObjectValue(intermediate); }

    [[nodiscard]] const RuntimeValue& getIntermediate() const { return m_intermediate; }
    [[nodiscard]] RuntimeValue& getIntermediate() { return m_intermediate; }
    [[nodiscard]] NomadBoolean getBooleanIntermediate() const { return m_intermediate.getBooleanValue(); }
    [[nodiscard]] NomadInteger getIntegerIntermediate() const { return m_intermediate.getIntegerValue(); }
    [[nodiscard]] NomadFloat getFloatIntermediate() const { return m_intermediate.getFloatValue(); }
    [[nodiscard]] NomadId getIdIntermediate() const { return m_intermediate.getIdValue(); }
    [[nodiscard]] NomadStringObject* getStringIntermediate() const { return m_intermediate.getStringObject(); }

    [[nodiscard]] const RuntimeValue& getParameter(const NomadIndex parameterIndex) const { return m_stack[m_parameterIndex - parameterIndex]; }
    void setParameter(NomadIndex parameterIndex, const RuntimeValue& value);
    [[nodiscard]] NomadBoolean getBooleanParameter(const NomadIndex parameterIndex) const { return m_stack[m_parameterIndex - parameterIndex].getBooleanValue(); }
    [[nodiscard]] NomadInteger getIntegerParameter(const NomadIndex parameterIndex) const { return m_stack[m_parameterIndex - parameterIndex].getIntegerValue(); }
    [[nodiscard]] NomadFloat getFloatParameter(const NomadIndex parameterIndex) const { return m_stack[m_parameterIndex - parameterIndex].getFloatValue(); }
    [[nodiscard]] NomadId getIdParameter(const NomadIndex parameterIndex) const { return m_stack[m_parameterIndex - parameterIndex].getIdValue(); }
    [[nodiscard]] CallableId getCallableIdParameter(const NomadIndex parameterIndex) const { return CallableId{m_stack[m_parameterIndex - parameterIndex].getIdValue() }; }
    [[nodiscard]] NomadStringObject* getStringParameter(const NomadIndex parameterIndex) const { return m_stack[m_parameterIndex - parameterIndex].getStringObject(); }

    // Read the active script frame, independently of any intervening native calls.
    [[nodiscard]] const RuntimeValue& getEnclosingParameter(const NomadIndex parameterIndex) const {
        return m_stack[m_variableIndex - s_scriptFrameSlotCount - 1 - parameterIndex];
    }

    void getFunctionVariableValue(const VariableId variableId, RuntimeValue& value) const { value = getFunctionVariableValue(variableId); }
    [[nodiscard]]
    const RuntimeValue& peekStack(const NomadIndex index) const { return m_stack[m_stackIndex - index]; }

    void initStringResult() { m_result.initStringValue(); }
    void initStringIntermediate() { m_intermediate.initStringValue(); }

    void freeObjectResult() { m_result.freeObjectValue(); }
    void freeObjectIntermediate() { m_intermediate.freeObjectValue(); }

    // Transfer ownership of the `r` object without touching its reference count. `r` is left null.
    void moveObjectResultToIntermediate() { m_intermediate.moveObjectValue(m_result); }
    void moveObjectResultToStack();

    void freeObjectStack(NomadIndex index);

    void pushResult();
    void pushIntermediate();
    void reserveLocals(NomadIndex count);
    void pushThis();
    void popThis();
    void moveThisToResult();
    // Compiler-verified object receiver; copying retains a reference.
    void copyThisToResult();
    void copyThisToIntermediate();
    void bindThisFromStack(NomadIndex offset);
    // Adds a reference to the `r` object and pushes it onto the stack.
    void pushObjectResult();
    // Moves the `i` object onto the stack. popObjectIntermediate() moves it back.
    void pushObjectIntermediate();

    void popResult();
    void popIntermediate();
    void popObjectResult();
    void popObjectIntermediate();

    void pushValue(const RuntimeValue& value);
    // Adds a reference to the object held by `value` and pushes it onto the stack.
    void pushObjectValue(const RuntimeValue& value);
    void pushBoolean(NomadBoolean value);
    void pushInteger(NomadInteger value);
    void pushIndex(NomadIndex value);
    void pushFloat(NomadFloat value);
    void pushId(NomadId value);
    void pushString(const NomadChar* value);
    void pushString(const NomadString& value);
    // Takes over the caller's reference.
    void pushString(NomadStringObject* value);

    void pushN(NomadIndex count);
    void pop1();
    void pop2();
    void pop3();
    void popN(NomadIndex count);
    const RuntimeValue& popValue();
    NomadIndex popIndex();

    NomadId nextId();
    NomadIndex nextIndex();
    NomadInteger nextInteger();
    NomadFloat nextFloat();

    void jump(NomadIndex index);

    // IDs and dynamic-variable readability must already be resolved by the compiler.
    bool getVariableValue(IdentifierType identifierType, NomadId variableId, RuntimeValue& value);

    [[nodiscard]] bool isRunning() const { return m_running; }

    [[nodiscard]] size_t getInstructionIndex() const { return m_instructionIndex; }

private:
    using HostArgumentTypes = boost::container::small_vector<const Type*, 4>;

    [[nodiscard]] const ScriptFunction* runFunction(
        CallableId functionId,
        const std::vector<RuntimeValue>& arguments
    );
    const ScriptFunction* runClosure(const Closure* closure, const std::vector<RuntimeValue>& args);
    void validateClosureArguments(const Closure& closure, std::span<const RuntimeValue> arguments) const;
    void discardFunctionResult(const ScriptFunction& function);
    void copyFunctionResult(const ScriptFunction& function, RuntimeValue& returnValue);

    struct NativeCallFrame {
        NomadIndex parameterIndex;
        RuntimeValue receiver;
    };

    [[nodiscard]] NativeCallFrame beginNativeCall();
    void endNativeCall(const NativeCallFrame& frame);
    [[nodiscard]] ExecutionState beginScriptRun();
    void pushHostArgument(
        const Parameter& parameter,
        const RuntimeValue& value,
        HostArgumentTypes& argumentTypes
    );
    void freeHostArguments(NomadIndex firstIndex, const HostArgumentTypes& argumentTypes);
    void initializeStructStorage(RuntimeValue* destination, const Type* type);
    void executeCreationBody(const ScriptCallableBase* callable, const RuntimeValue& receiver);
    void pushScriptFrame(CallableId callableId, NomadIndex reservedStackSlots);

    static constexpr NomadIndex s_scriptFrameSlotCount = 5;

    Runtime* m_runtime;
    NomadIndex m_instructionIndex = 0;
    const std::vector<Instruction>& m_instructions;
    RuntimeValue m_result;
    RuntimeValue m_intermediate;
    bool m_running = false;
    NomadIndex m_stackIndex = 0;
    std::vector<RuntimeValue> m_stack;
    NomadIndex m_parameterIndex = 0;
    NomadIndex m_variableIndex = 0;
    void invokeNativeMember(const std::function<void(VirtualMachine*)>& callback, const RuntimeValue& receiver);
    RuntimeValue m_this; // Borrowed receiver, except during construction until op_move_this_to_r.
};

template<typename Object>
Object* VirtualMachine::getThisAs() const {
    static_assert(std::is_base_of_v<NomadObject, Object>);
    return static_cast<Object*>(getThis());
}

} // nomad
