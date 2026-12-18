// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/DeferredType.hpp>
#include <nomad/compiler/DeferredTypeTarget.hpp>
#include <nomad/compiler/Identifier.hpp>
#include <nomad/compiler/Operators.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/Source.hpp>
#include <nomad/compiler/StatementParsers.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/OpCode.hpp>

#include <deque>
#include <functional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nomad {

// Forward declarations
class Compiler;
enum class BuildPhase;
class Function;
class Method;
class Tokenizer;
class FunctionBuilder;

enum class BuildPhase {
    Init = 1,  // Pre-compile
    Compile,
};

enum class CompilationCallableTarget {
    Function = 1,
    Constructor,
    HubInitializer,
    VariableInitializer,
    PropertyGetter,
    PropertySetter
};

class Compiler : public OpCodeEmitter {
public:
    explicit Compiler(Runtime* runtime, std::vector<Instruction>& instructions);
    Compiler(const Compiler& other) = delete;
    ~Compiler() override;

    [[nodiscard]] Runtime* getRuntime() const;
    [[nodiscard]] NomadString getDeclarationName(CompilerContext* context, const NomadString& name) const;
    [[nodiscard]] NomadString resolveDeclarationName(
        const NomadString& name,
        const ScriptCallableBase* function
    ) const;

    // Error reporting
    [[noreturn]]
    void reportError(const NomadString& message) const;
    [[noreturn]]
    void reportError(const NomadString& message, const ScriptCallableBase* function, const Tokenizer* tokenizer) const;
    [[noreturn]]
    void reportError(const NomadString& message, const NomadString& functionName, NomadIndex line, NomadIndex column) const;
    [[noreturn]] void reportInternalError(const NomadString& message) const;

    // Statements
    void registerParseStatementFn(
        const NomadString& name,
        StatementAvailability availability,
        ParseStatementFn fn,
        PreParseStatementFn preFn = nullptr,
        StatementBlockMode blockMode = StatementBlockMode::None,
        StatementBlockFn blockFn = nullptr
    );
    [[nodiscard]] bool statementOpensBlock(const Tokenizer* tokens, NomadIndex tokenIndex) const;
    [[nodiscard]] bool isStatement(const NomadString& name) const;
    [[nodiscard]] bool getParseStatementFn(
        const NomadString& name,
        ParseStatementFn& fn,
        StatementAvailability& availability
    ) const;
    [[nodiscard]] bool getPreParseStatementFn(
        const NomadString& name,
        PreParseStatementFn& fn
    ) const;
    void getRegisteredStatements(std::vector<NomadString>& parsers) const;

    // Constant folding
    void registerUnaryOperator(UnaryOperator op, const Type* operand, const Type* result, const NomadString& opCodeName, UnaryFoldingFn fn);
    void registerBinaryOperator(BinaryOperator op, const Type* lhs, const Type* rhs, const Type* result, const NomadString& opCodeName, BinaryFoldingFn fn);
    [[nodiscard]] const Type* getUnaryOperatorResultType(UnaryOperator op, const Type* operandType) const;
    [[nodiscard]] const Type* getBinaryOperatorResultType(BinaryOperator op, const Type* lhsType, const Type* rhsType) const;
    [[nodiscard]] OpCodeId getUnaryOperatorOpCodeId(UnaryOperator op, const Type* operand) const;
    [[nodiscard]] OpCodeId getBinaryOperatorOpCodeId(BinaryOperator op, const Type* lhs, const Type* rhs) const;
    [[nodiscard]] bool foldUnary(
        UnaryOperator op,
        const Type* operandType,
        const RuntimeValue& value,
        RuntimeValue& result
    ) const;
    [[nodiscard]] bool foldBinary(
        BinaryOperator op,
        const Type* lhsType,
        const RuntimeValue& lhs,
        const Type* rhsType,
        const RuntimeValue& rhs,
        RuntimeValue& result
    ) const;

    // Identifier identification
    // Classification recognizes variable-context prefixes even when the name is not a registered member.
    IdentifierType getIdentifierType(const NomadString& name, const ScriptCallableBase* function) const;
    // Definition resolution identifies exact members; unknown context members remain Unknown.
    void getIdentifierDefinition(const NomadString& name, const ScriptCallableBase* function, IdentifierDefinition& definition) const;
    [[nodiscard]] bool checkMemberAccess(
        CompilerContext* context,
        const ScriptCallableBase* function,
        const MemberReference& member,
        const NomadString& name,
        NomadIndex line,
        NomadIndex column,
        bool assignment = false
    ) const;
    [[nodiscard]] const Variable* resolveClassField(
        CompilerContext* context,
        ScriptCallableBase* function,
        const NomadString& name,
        const Type* valueType,
        bool allowDeclaration,
        NomadIndex line,
        NomadIndex column
    );
    [[nodiscard]] const Variable* resolveObjectField(
        CompilerContext* context,
        ScriptCallableBase* function,
        const ClassType* owner,
        const NomadString& name,
        const Type* valueType,
        bool allowDeclaration,
        NomadIndex line,
        NomadIndex column
    );
    [[nodiscard]] const Variable* resolveStructField(
        CompilerContext* context,
        ScriptCallableBase* function,
        const NomadString& name,
        const Type* valueType,
        bool allowDeclaration,
        NomadIndex line,
        NomadIndex column
    );
    void recordFieldRead(MemberVariableId id);
    [[nodiscard]] bool getNativeMemberConflict(const NomadString& identifier, const Type* type,
                                                  const ScriptCallableBase* function,
                                                  NomadString& conflictingIdentifier) const;

    // Opcode generation
    [[nodiscard]] NomadIndex getOpCodeSize() const;

    NomadIndex addOpCode(OpCodeId opCode);
    NomadIndex addOpCode(const NomadString& opCodeName);
    NomadIndex addOpCode(InstructionFn opCode) override;
    void addFunctionReturn(const ScriptCallableBase* function);
    void addFunctionEntry(const ScriptCallableBase* function);
    [[nodiscard]] static NomadIndex computeReservedStackSlots(const Runtime& runtime, const ScriptCallableBase& callable);
    void addLoadReceiver(ScriptCallableBase* function, ExpressionTarget target);
    void addStoreParameter(NomadIndex offset, const Type* type);
    void addLoadVariable(MemberVariableId id);
    void addStoreVariable(MemberVariableId id);
    void addLoadProperty(PropertyId id);
    void addStoreProperty(PropertyId id);
    NomadIndex addId(NomadId id) override;
    NomadIndex addIndex(NomadIndex index) override;
    NomadIndex addInteger(NomadInteger value);
    NomadIndex addFloat(NomadFloat value);
    NomadIndex addLoadValue(const Type* type, const RuntimeValue& value, ExpressionTarget target);
    NomadIndex addLoadConstant(ConstantId constantId, ExpressionTarget target);
    NomadIndex addLoadBooleanValue(NomadBoolean value, ExpressionTarget target);
    NomadIndex addLoadFloatValue(NomadFloat value, ExpressionTarget target);
    NomadIndex addLoadIntegerValue(NomadInteger value, ExpressionTarget target);
    NomadIndex addLoadStringValue(const NomadString& value, ExpressionTarget target);
    NomadIndex addLoadFunctionVariable(NomadIndex offset, const Type* type, ExpressionTarget target);
    NomadIndex addLoadDynamicVariable(DynamicVariableId variableId, const Type* type, ExpressionTarget target);
    NomadIndex addLoadContextVariable(ContextVariableId contextVariableId, const Type* type, ExpressionTarget target);
    NomadIndex addLoadParameter(NomadIndex offset, const Type* type, ExpressionTarget target);

    NomadIndex addPushResult(const Type* type);
    // Moves a freshly computed value from the `r` register to target. String buffers are moved, not copied.
    void addMoveResult(const Type* type, ExpressionTarget target);
    void addMoveIntermediateToResult(const Type* type);
    NomadIndex addPushIntermediate(const Type* type);
    NomadIndex addPopResult(const Type* type);
    NomadIndex addPopIntermediate(const Type* type);
    NomadIndex addScriptFunctionCall(CallableId targetFunctionId, ScriptCallableBase* function, const ArgumentList* arguments);
    // Resolved free-function arguments; destination is a same-type, reserved struct local.
    // Its fields must be cleared or valid owned values for the callee's destination emitter.
    void addFunctionCallIntoLocal(
        CallableId targetFunctionId,
        ScriptCallableBase* function,
        const ArgumentList* arguments,
        VariableId destinationId
    );
    void addFunctionCallIntoReturn(
        CallableId targetFunctionId,
        ScriptCallableBase* function,
        const ArgumentList* arguments
    );
    // Borrows a resolved struct local, parameter, or enclosing method receiver.
    // Struct results require a reserved same-type destination, disjoint from the receiver and arguments.
    void addStructMethodCall(
        CallableId methodId,
        ScriptCallableBase* function,
        const ArgumentList* arguments,
        const IdentifierDefinition& receiver,
        VariableId destinationId = VariableId::INVALID
    );
    void addStructMethodCall(
        CallableId methodId,
        ScriptCallableBase* function,
        const ArgumentList* arguments,
        const StorageLocation& receiver,
        VariableId destinationId = VariableId::INVALID
    );
    void addStructMethodCallIntoReturn(
        CallableId methodId,
        ScriptCallableBase* function,
        const ArgumentList* arguments,
        const StorageLocation& receiver
    );
    // Evaluates and retains the class receiver outside the callee's storage layout.
    void addObjectMethodCallIntoLocal(
        CallableId methodId,
        ScriptCallableBase* function,
        const ArgumentList* arguments,
        Expression& receiver,
        VariableId destinationId
    );
    void addObjectMethodCallIntoReturn(
        CallableId methodId,
        ScriptCallableBase* function,
        const ArgumentList* arguments,
        Expression& receiver
    );
    // Calls a void class method with one value; struct arguments use reserved staging storage.
    void addObjectSetterCall(
        CallableId methodId,
        ScriptCallableBase* function,
        Expression& receiver,
        Expression& value,
        VariableId stagingId = VariableId::INVALID
    );
    void addStructSetterCall(
        CallableId methodId,
        ScriptCallableBase* function,
        const StorageLocation& receiver,
        Expression& value,
        VariableId stagingId = VariableId::INVALID
    );
    NomadIndex addScriptMethodCall(CallableId memberId, ScriptCallableBase* function, const ArgumentList* arguments);
    NomadIndex addScriptObjectCreation(
        CallableId constructorId,
        ScriptCallableBase* function,
        const ArgumentList* arguments
    );
    NomadIndex addNativeFunctionCall(CallableId nativeFunctionId, ScriptCallableBase* function, const ArgumentList* arguments);
    NomadIndex addNativeObjectCreation(CallableId constructorId, ScriptCallableBase* function, const ArgumentList* arguments);
    void addStructCreationIntoLocal(
        CallableId constructorId,
        ScriptCallableBase* function,
        const ArgumentList* arguments,
        VariableId destinationId
    );
    void addStructCreationIntoReturn(
        CallableId constructorId,
        ScriptCallableBase* function,
        const ArgumentList* arguments
    );
    NomadIndex addNativeMethodCall(CallableId memberId, ScriptCallableBase* function, const ArgumentList* arguments);
    // After a call returns, free the arguments still on the stack.
    void addFreeArguments(const ArgumentList* arguments);

    void setOpCode(NomadIndex index, const NomadString& opCodeName);
    void setOpCode(NomadIndex index, OpCodeId opCodeId);
    void setId(NomadIndex index, NomadId id);
    void setIndex(NomadIndex index, NomadIndex value);

    // Configure additional roots before registering snapshots. Snapshots override their backing files.
    void registerSourceRoots(std::span<const SourceRoot> roots);
    void registerObjectScriptRoots(std::span<const ObjectScriptRoot> roots);
    // Copies snapshots and immediately reports loading and registration diagnostics.
    void registerSources(CompilerContext* context, const SourceBatch& batch);
    // Parser interface: creates a function belonging to an already registered script.
    // Signature conflicts are reported during compilation.
    [[nodiscard]] CallableId createFunction(
        CompilerContext* context,
        NomadId scriptId,
        const NomadString& functionName,
        CompilationCallableTarget kind = CompilationCallableTarget::Function,
        std::vector<Parameter> parameters = {}
    );
    [[nodiscard]] NomadId getScriptId(CallableId functionId) const;
    [[nodiscard]] const ScriptSource& getScript(NomadId scriptId) const;
    void setFunctionBody(
        CallableId functionId,
        std::unique_ptr<FunctionNode> ast
    );
    void registerMemberCompilation(
        CallableId memberId,
        CallableId sourceFunctionId,
        CompilationCallableTarget kind
    );
    [[nodiscard]] const Type* getReceiverType(const ScriptCallableBase* function) const;
    [[nodiscard]] const Type* getDeclaringType(const ScriptCallableBase* function) const;
    [[nodiscard]] const Type* getTypeQualifier(
        const NomadString& name,
        const ScriptCallableBase* function
    ) const;
    [[nodiscard]] const ClassType* getObjectScriptClass(const ScriptCallableBase* function) const;
    [[nodiscard]] bool isObjectScriptInitializer(const ScriptCallableBase* function) const;
    [[nodiscard]] bool isPropertySetter(const ScriptCallableBase* function) const;
    [[nodiscard]] bool isFieldInitializer(const ScriptCallableBase* function) const;
    [[nodiscard]] CallableId ensureScriptInitializer(CompilerContext* context, NomadId scriptId);
    void registerScriptInitializer(
        CompilerContext* context,
        NomadId scriptId,
        std::unique_ptr<HubInitializerStatement> initializer
    );
    [[nodiscard]] const InterpreterValue* getHubInitialValue(const NomadString& name) const;
    // Borrows an AST node until placeholder preparation, before type inference.
    void deferFormatString(
        FormatStringLiteral* literal,
        CallableId functionId,
        NomadString sourceContent,
        NomadString hub,
        bool hubInitializer
    );
    // Hooks registered during a phase start with the next phase.
    void registerPhaseHook(std::function<void(CompilerContext*, CompilationPhase)> hook);
    [[nodiscard]] const DeferredType* deferType(TypeReference reference);
    void registerDeferredTypeTarget(std::unique_ptr<DeferredTypeTarget> target);
    void resolveDeferredTypes();
    [[nodiscard]] bool compileScripts(
        CompilerContext* context,
        CompilationTarget target = CompilationTarget::Executable
    );
    [[nodiscard]] bool compileFunctions(CompilerContext* context);
    void addScriptCallTarget(CallableId functionId);
    // Function calls used in expressions, recorded while resolving. Explains return types that cannot be inferred.
    void addFunctionCallDependency(CallableId callerFunctionId, CallableId calleeFunctionId);
    // True if calleeFunctionId leads back to callerFunctionId or to itself through recorded function calls.
    [[nodiscard]] bool isRecursiveFunctionCall(CallableId callerFunctionId, CallableId calleeFunctionId) const;
    // Records that a function contains a `return` statement. Functions without one return void.
    void addReturningFunction(CallableId functionId);
    void recordLocalRead(
        CallableId functionId,
        VariableId variableId,
        const Expression* expression
    );
    void recordLocalAssignment(
        CallableId functionId,
        VariableId variableId,
        const AssignmentStatement* statement
    );
    void linkFunctions();
    void postCompile(CompilerContext* context);
    void verifyReservedStackSlots();

    // Generate function names for internal functions
    NomadString generateFunctionName(const NomadString& generatedName, const NomadString& hostFunctionName, NomadIndex line);
    NomadString generateFunctionName(const NomadString& name, const ScriptCallableBase* function, NomadIndex line);

private:
    [[nodiscard]] IdentifierType getReservedIdentifierType(const NomadString& name) const;
    void addVariableAccess(MemberVariableId id, bool write);
    std::vector<std::unique_ptr<DeferredType>> m_deferredTypes;
    std::vector<std::unique_ptr<DeferredTypeTarget>> m_deferredTypeTargets;

    struct FunctionCompilation {
        NomadId scriptId = NOMAD_INVALID_ID;
        std::unique_ptr<FunctionNode> ast;
        ScriptCallableBase* function;
        CompilationCallableTarget kind = CompilationCallableTarget::Function;
    };

    struct ScriptCompilation {
        ScriptSource script;
        // Only exists while compileScripts() runs so lexing errors are reported once.
        std::unique_ptr<Tokenizer> tokens;

        CallableId functionId = CallableId{};
    };

    struct PendingFormatString {
        FormatStringLiteral* literal;
        CallableId functionId;
        NomadString sourceContent;
        NomadString hub;
        bool hubInitializer;
    };

    void prepareScriptInitialization(CompilerContext* context);
    void installScriptInitialValues();
    void registerScript(CompilerContext* context, const ScriptSource& script);
    void registerObjectScript(CompilerContext* context, NomadId scriptId);
    void preParseFunction(CompilerContext* context, ScriptCompilation& script, bool hubsOnly = false);
    void parseFunction(CompilerContext* context, ScriptCompilation& script);
    [[nodiscard]] bool resolveFunction(CompilerContext* context, const FunctionCompilation& function);
    // Reports functions returning a value that can reach their end without a `return`.
    void checkReturnPaths(CompilerContext* context, const FunctionCompilation& function) const;
    void inferTypes(CompilerContext* context);
    void validateFunctionOverloads(CompilerContext* context) const;
    void determineReceiverRequirements();
    void reportFieldDiagnostics(CompilerContext* context) const;
    void checkPublicTypeExposure(CompilerContext* context) const;
    [[nodiscard]] std::vector<const Type*> collectInferredTypes() const;
    void compileFunction(const FunctionCompilation& function);
    void prepareNamedReturn(const FunctionCompilation& function);
    void compileVariableInitializer(const FunctionCompilation& initializer);
    void compileConstructor(const FunctionCompilation& constructor);
    void addReceiverlessCallInstruction(const Callable* callable);
    void addMethodCallInstruction(const Method* method);

    Runtime* m_runtime;

    struct ParseStatementFnRegistration {
        PreParseStatementFn preFn;
        ParseStatementFn fn;
        StatementAvailability availability;
        StatementBlockMode blockMode;
        StatementBlockFn blockFn;
    };

    struct OpCodeRegistration {
        NomadId id;
        NomadString name;
        InstructionFn fn;
    };

    struct FunctionLink {
        CallableId functionId;
        NomadIndex callIndex;
    };

    std::unordered_map<NomadString, ParseStatementFnRegistration> m_statements;
    std::vector<OpCodeRegistration> m_opCodeRegistrations;
    std::deque<std::function<void(CompilerContext*, CompilationPhase)>> m_phaseHooks;
    std::vector<SourceRoot> m_sourceRoots;
    std::vector<ObjectScriptRoot> m_objectScriptRoots;
    bool m_sourceRootsLoaded = false;
    std::vector<ScriptCompilation> m_scripts;
    std::vector<FunctionCompilation> m_functions;
    std::vector<PendingFormatString> m_pendingFormatStrings;
    struct ExternalFieldDeclaration {
        MemberVariableId id;
        NomadString sourceName;
        NomadIndex line;
        NomadIndex column;
    };
    std::vector<ExternalFieldDeclaration> m_externalFields;
    std::unordered_set<MemberVariableId, IdHash> m_internalFields;
    std::unordered_set<MemberVariableId, IdHash> m_readFields;
    std::vector<HubInitializerStatement*> m_scriptInitializers;
    std::unordered_set<NomadString> m_hubVariableDeclarations;
    bool m_allowInitialValueLookup = false;
    CallableId m_scriptInitializerId{};
    std::vector<FunctionLink> m_functionLinks;
    std::unordered_map<CallableId, std::unordered_set<CallableId, IdHash>, IdHash> m_functionCallDependencies;
    std::unordered_set<CallableId, IdHash> m_returningFunctions;
    struct LocalAccess {
        std::unordered_set<const Expression*> reads;
        std::unordered_set<const AssignmentStatement*> assignments;
    };
    std::unordered_map<CallableId, std::unordered_map<VariableId, LocalAccess, IdHash>, IdHash> m_localAccess;
    std::vector<Instruction>& m_instructions;
};

} // nomad
