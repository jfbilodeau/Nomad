// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/compiler/Operators.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/Callable.hpp>
#include <nomad/script/Delegate.hpp>
#include <nomad/script/Documentation.hpp>
#include <nomad/script/DynamicVariable.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/FunctionResolution.hpp>
#include <nomad/script/IteratorObject.hpp>
#include <nomad/script/Member.hpp>
#include <nomad/script/NativeCallable.hpp>
#include <nomad/script/NativeFunctionTemplate.hpp>
#include <nomad/script/NativeMember.hpp>
#include <nomad/script/OpCode.hpp>
#include <nomad/script/Reference.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/TypeManager.hpp>
#include <nomad/script/TypedNativeFunction.hpp>
#include <nomad/script/VariableContext.hpp>

#include <atomic>
#include <concepts>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace nomad {


// Forward declarations
class Compiler;
class FormatString;
class Hub;
class VirtualMachine;
class NomadStringObject;
class Parser;
class ScriptBindings;
class FunctionBuilder;
class Tokenizer;
class Type;
class ClassType;
class EnumType;
struct EnumValueDefinition;
struct BindingGenerationOptions;
struct BindingModel;

using NomadStringObjectRef = Reference<NomadStringObject>;

DeclareId(ConstantId);
DeclareId(FormatStringId);
DeclareId(HubId);
DeclareId(KeywordId);
DeclareId(StringId);

enum class HubMode {
    Opened = 1,
    Closed
};

struct HubFunctions {
    std::vector<CallableId> ids;
};

struct HubTypeFamily {
    NomadIndex argumentCount;
};

using HubMember = std::variant<
    VariableId, 
    HubFunctions, 
    ConstantId, 
    const Type*, 
    DelegateId, 
    DynamicVariableId, 
    HubTypeFamily, 
    PropertyId
>;

struct KeywordDefinition {
    NomadString keyword;
    NomadDocField;
};

class Runtime {
private:
    [[nodiscard]] HubId registerHubEntry(
        const NomadString& name,
        HubMode mode,
        std::unique_ptr<Hub> hub
    );

    struct DynamicVariableRegistration {
        NomadString name;
        const Type* type;
        DynamicVariableSetFn setFn;
        DynamicVariableGetFn getFn;
        NomadDocField;
    };

    struct ContextVariable {
        VariableContextId contextId;
        VariableId localVariableId;
    };

    struct VariableContextRegistration {
        VariableContextId id;
        NomadString name;
        NomadString prefix;
        std::shared_ptr<VariableContext> context;
    };

public:
    [[nodiscard]] static std::unique_ptr<Runtime> create();
    Runtime(const Runtime&) = delete;
    ~Runtime();

    // Number of live NomadObject instances across all runtimes.
    [[nodiscard]] static NomadIndex getObjectCount() noexcept;
    static void increaseObjectCount() noexcept;
    static void decreaseObjectCount() noexcept;

    [[nodiscard]] ScriptBindings& getScriptBindings();

    // Generate opcodes that are easier to debug
    // ie: replace op_load_constant with op_load_value
    void setDebug(bool debug);
    [[nodiscard]] bool isDebug() const;

    [[nodiscard]] NomadString registerPrivateDeclarationName(
        const NomadString& name,
        const NomadString& sourceName,
        const NomadString& sourceIdentity
    );
    [[nodiscard]] NomadString resolveDeclarationName(
        const NomadString& name,
        const NomadString& sourceName
    ) const;
    [[nodiscard]] NomadString getDeclarationName(const NomadString& registeredName) const;
    [[nodiscard]] bool canAccessDeclaration(
        const NomadString& registeredName,
        const NomadString& sourceName = {},
        const Type* declaringType = nullptr
    ) const;
    [[nodiscard]] const Type* getInaccessibleType(
        const Type* type,
        const NomadString& sourceName = {},
        const Type* declaringType = nullptr
    ) const;

    // Instructions
    [[nodiscard]] const std::vector<Instruction>& getInstructions() const;

    [[nodiscard]] HubId registerHub(const NomadString& name, HubMode mode);
    [[nodiscard]] HubId registerHub(std::unique_ptr<Hub> hub);
    [[nodiscard]] Hub* getMutableHub(HubId id);
    [[nodiscard]] TypeId registerHubClass(
        HubId hubId,
        NomadString name,
        ClassMode mode,
        NomadString documentation = {}
    );
    template<std::derived_from<ClassType> Descriptor, typename... Arguments>
    [[nodiscard]] TypeId registerHubClass(
        HubId hubId,
        NomadString name,
        ClassMode mode,
        Arguments&&... arguments
    ) {
        const auto qualifiedName = qualifyHubMemberName(hubId, name);
        if (!qualifiedName) {
            return TypeId::INVALID;
        }
        return registerClass<Descriptor>(*qualifiedName, mode, std::forward<Arguments>(arguments)...);
    }
    [[nodiscard]] ConstantId registerHubConstant(
        HubId hubId,
        const NomadString& name,
        const RuntimeValue& value,
        const Type* type,
        NomadString documentation = {}
    );
    [[nodiscard]] TypeId registerHubEnum(
        HubId hubId,
        NomadString name,
        std::vector<EnumValueDefinition> values,
        NomadString documentation = {}
    );
    [[nodiscard]] CallableId registerHubNativeFunction(
        HubId hubId,
        const NomadString& name,
        NativeFunctionFn function,
        const std::vector<Parameter>& parameters,
        const Type* returnType,
        NomadDocArg,
        const Location& location = Location()
    );
    template<detail::TypedNativeFunction Function>
    [[nodiscard]] CallableId registerHubNativeFunction(
        HubId hubId,
        const NomadString& name,
        Function function,
        const std::vector<TypedParameterDefinition>& parameters,
        NomadDocArg,
        const Location& location = Location()
    ) {
        const auto qualifiedName = qualifyHubMemberName(hubId, name);
        if (!qualifiedName) {
            return CallableId::INVALID;
        }

        using Binding = detail::TypedNativeFunctionTraits<Function>;
        if (parameters.size() != Binding::parameterCount) {
            log::error("Cannot register typed native function '" + *qualifiedName + "': incorrect parameter definition count");

            return CallableId::INVALID;
        }

        if constexpr (std::is_pointer_v<Function>) {
            if (function == nullptr) {
                log::error("Cannot register typed native function '" + *qualifiedName + "': null function");

                return CallableId::INVALID;
            }
        }

        for (const auto& parameter : parameters) {
            if (parameter.name.empty()) {
                log::error("Cannot register typed native function '" + *qualifiedName + "': empty parameter name");

                return CallableId::INVALID;
            }
        }

        return registerHubNativeFunction(
            hubId,
            name,
            Binding::bind(std::move(function), typename Binding::Indices{}),
            Binding::makeParameters(*this, parameters, typename Binding::Indices{}),
            detail::getTypedNativeType<typename Binding::ReturnType>(*this),
            doc,
            location
        );
    }
    [[nodiscard]] CallableId registerHubScriptFunction(
        HubId hubId,
        const NomadString& name,
        const NomadString& path,
        const NomadString& source
    );
    [[nodiscard]] bool isHub(const NomadString& name) const;
    [[nodiscard]] HubId getHubId(const NomadString& name) const;
    [[nodiscard]] const Hub* getHub(HubId id) const;
    void getHubs(std::vector<const Hub*>& hubs) const;
    [[nodiscard]] NomadString getContainingHub(const NomadString& name) const;
    [[nodiscard]] ContextVariableId registerHubVariable(const NomadString& name);
    [[nodiscard]] ContextVariableId registerHubVariable(HubId hubId, const NomadString& name);
    [[nodiscard]] bool isHubVariable(const NomadString& name) const;
    void setScriptInitializer(CallableId functionId);
    void initializeScripts();

    // Types
    // Public declarations coordinate catalog registration and hubs publication.
    [[nodiscard]] TypeId registerClass(
        NomadString name,
        ClassMode mode,
        NomadString documentation = {}
    );
    template<std::derived_from<ClassType> Descriptor, typename... Arguments>
    [[nodiscard]] TypeId registerClass(
        NomadString name,
        ClassMode mode,
        Arguments&&... arguments
    ) {
        if (!canRegisterClass(name, mode)) {
            return TypeId::INVALID;
        }

        const auto id = m_typeManager.reserveTypeId();
        if (id.isInvalid()) {
            return TypeId::INVALID;
        }

        auto type = std::make_unique<Descriptor>(
            this, id, name, mode, std::forward<Arguments>(arguments)...
        );

        return publishClass(id, name, mode, std::move(type));
    }
    [[nodiscard]] TypeId registerStruct(NomadString name, NomadString documentation = {});
    using NativeClassFactory = TypeManager::NativeClassFactory;
    bool registerNativeClassFactory(const NomadString& name, NativeClassFactory factory);
    [[nodiscard]] TypeId createNativeClass(const NomadString& name, bool allowAnalysis = false);
    [[nodiscard]] TypeId registerType(std::unique_ptr<Type> type);
    [[nodiscard]] const OpaqueIdType* registerOpaqueIdType(const NomadString& name, NomadDocArg);
    [[nodiscard]] TypeId createEnum(
        NomadString name,
        std::vector<EnumValueDefinition> values,
        NomadString documentation = {}
    );
    using ParameterizedConstructorInitializer = TypeManager::ParameterizedConstructorInitializer;
    bool registerNativeParameterizedConstructor(
        const NomadString& name,
        NomadIndex argumentCount,
        ParameterizedConstructorInitializer initializer
    );
    using ParameterizedTypeFactory = TypeManager::ParameterizedTypeFactory;
    using ParameterizedTypeInitializer = TypeManager::ParameterizedTypeInitializer;
    bool registerParameterizedType(
        const NomadString& name,
        NomadIndex argumentCount,
        ParameterizedTypeFactory factory,
        ParameterizedTypeInitializer initializer = {}
    );
    [[nodiscard]] TypeId getTypeId(const NomadString& typeName) const;
    [[nodiscard]] TypeManager& getTypeManager();
    [[nodiscard]] const TypeManager& getTypeManager() const;
    // Checks hub-name and member availability without logging.
    [[nodiscard]] bool canRegisterTypeName(const NomadString& name) const;
    void publishTypeHub(const Type& type);
    void publishTypeFamilyHub(const NomadString& name, NomadIndex argumentCount);
    [[nodiscard]] std::optional<const Type*> getType(TypeId id) const;
    [[nodiscard]] const Type* getTypeByName(const NomadString& name) const;
    void getTypes(std::vector<const Type*>& types) const;
    void registerEnumOperators(const EnumType* type);

    // Null unless `functionId` identifies a constructor.
    [[nodiscard]] const NativeConstructor* getNativeConstructor(CallableId functionId) const;
    // Requires an ID already resolved by the compiler; performs no validation.
    [[nodiscard]] const NativeConstructor& getUncheckedNativeConstructor(const CallableId functionId) const {
        return *static_cast<const NativeConstructor*>(m_callables[toNomadIndex(functionId.id)]);
    }
    [[nodiscard]] std::vector<const NativeConstructor*> getConstructors() const;
    [[nodiscard]] std::vector<const NativeConstructor*> getConstructors(const Type* classType) const;

    // Member declarations
    // Publishes compatible family parsing signatures without creating a specialization.
    bool registerMemberTemplate(
        const NomadString& family,
        const NomadString& name,
        MemberType type,
        const std::vector<TemplateParameter>& parameters = {}
    );
    [[nodiscard]] std::optional<MemberSignature> getMemberSignature(const NomadString& name) const;

    // Member registration
    void registerNativeClassIterable(
        TypeId ownerId,
        NativeInterableDefinition definition,
        const Location& location = Location()
    );
    [[nodiscard]] IndexerId registerNativeClassIndexer(TypeId ownerId, NativeIndexerDefinition definition);
    [[nodiscard]] CallableId registerNativeClassMethod(
        TypeId ownerId,
        NativeMethodDefinition definition,
        const Location& location = Location()
    );
    [[nodiscard]] CallableId registerNativeStructMethod(
        TypeId ownerId,
        NativeMethodDefinition definition,
        const Location& location = Location()
    );
    [[nodiscard]] CallableId declareNativeMethod(
        TypeId ownerId,
        NativeMethodDefinition definition,
        const Location& location = Location()
    );
    void bindNativeMethod(CallableId id, NativeFunctionFn function);
    [[nodiscard]] CallableId declareNativeConstructor(
        TypeId ownerId,
        NativeConstructorDefinition definition,
        const Location& location = Location()
    );
    void bindNativeConstructor(CallableId id, NativeFunctionFn function);
    [[nodiscard]] CallableId registerNativeClassConstructor(
        TypeId ownerId,
        NativeConstructorDefinition definition,
        const Location& location = Location()
    );
    [[nodiscard]] CallableId registerNativeClassConstructor(
        TypeId ownerId,
        TypeId createdTypeId,
        NativeConstructorDefinition definition,
        const Location& location = Location()
    );
    [[nodiscard]] CallableId registerNativeStructConstructor(
        TypeId ownerId,
        NativeConstructorDefinition definition,
        const Location& location = Location()
    );
    [[nodiscard]] CallableId registerScriptClassMethod(
        TypeId ownerId,
        NomadString name,
        std::vector<Parameter> parameters,
        NomadString path,
        NomadString source
    );
    [[nodiscard]] CallableId registerScriptStructMethod(
        TypeId ownerId,
        NomadString name,
        std::vector<Parameter> parameters,
        NomadString path,
        NomadString source
    );
    [[nodiscard]] CallableId registerScriptClassConstructor(
        TypeId ownerId,
        std::vector<Parameter> parameters,
        NomadString path,
        NomadString source
    );
    [[nodiscard]] CallableId registerScriptStructConstructor(
        TypeId ownerId,
        std::vector<Parameter> parameters,
        NomadString path,
        NomadString source
    );
    [[nodiscard]] PropertyId registerNativeClassProperty(
        TypeId ownerId,
        NativePropertyDefinition definition
    );
    [[nodiscard]] PropertyId registerAccessorProperty(
        TypeId ownerId,
        NomadString name,
        CallableId getterId,
        CallableId setterId = CallableId::INVALID
    );
    [[nodiscard]] PropertyId registerScriptHubProperty(
        const NomadString& name,
        const NomadString& path,
        const NomadString& source,
        bool hasSetter
    );
    [[nodiscard]] PropertyId registerHubAccessorProperty(
        const NomadString& name,
        CallableId getterId,
        CallableId setterId,
        NomadString sourceName
    );
    [[nodiscard]] const Property* getHubProperty(const NomadString& name) const;
    [[nodiscard]] bool canAccessHubProperty(
        PropertyId id,
        const NomadString& sourceName,
        bool assignment = false
    ) const;
    [[nodiscard]] bool isPropertyAccessor(CallableId id) const;

    // Native members
    [[nodiscard]] IndexerId getNativeIndexerId(const Type* classType, NomadIndex indexCount) const;
    [[nodiscard]] IndexerId catalogNativeIndexer(const NativeIndexerInfo* info);
    // Borrows type-owned metadata until runtime destruction; null for an invalid or unregistered ID.
    [[nodiscard]] const NativeIndexerInfo* getNativeIndexerInfo(IndexerId indexerId) const;
    [[nodiscard]] const std::vector<const NativeIndexerInfo*>& getNativeIndexers() const;

    void setVariableHasExplicitInitializer(MemberVariableId id, bool hasExplicitInitializer);
    [[nodiscard]] const Variable* getVariable(MemberVariableId id) const;
    [[nodiscard]] const Property* getProperty(PropertyId id) const;
    [[nodiscard]] const NativeProperty* getNativeProperty(PropertyId id) const;
    [[nodiscard]] NativeProperty* getMutableNativeProperty(PropertyId id);
    // Indexes an already registered native property for native-member lookup.
    void catalogNativeProperty(PropertyId id);
    [[nodiscard]] std::optional<MemberReference> getMemberId(const Type* owner, NomadStringView name) const;
    [[nodiscard]] const Type* getMemberValueType(const MemberReference& member) const;
    void catalogNativeMethod(CallableId id);
    [[nodiscard]] bool canRegisterNativeMember(
        const Type* classType,
        const NomadString& name,
        MemberType type,
        const std::vector<Parameter>& parameters,
        NomadString& error
    ) const;
    void validateNativePropertyTypes();
    // First matching native member for this owner/name, or nullopt; does not select an overload.
    [[nodiscard]] std::optional<MemberReference> getNativeMemberId(
        const Type* classType,
        const NomadString& name
    ) const;
    [[nodiscard]] MemberType getMemberType(const MemberReference& member) const;
    [[nodiscard]] std::optional<NativePropertyInfo> getNativePropertyInfo(const MemberReference& member) const;
    [[nodiscard]] const NativeMethod* getNativeMemberMethod(const MemberReference& member) const;
    void getNativeMembers(const Type* classType, std::vector<MemberReference>& members) const;
    void getNativeMembers(std::vector<MemberReference>& members) const;
    void getNativeMemberOverloads(const NomadString& name, std::vector<MemberReference>& overloads) const;
    [[nodiscard]] NomadIndex getNativeMemberOverloadCount(const NomadString& name) const;

    // Convenience type access:
    [[nodiscard]] const Type* getVoidType() const;
    [[nodiscard]] const Type* getBooleanType() const;
    [[nodiscard]] const Type* getIntegerType() const;
    [[nodiscard]] const Type* getFloatType() const;
    [[nodiscard]] const Type* getStringType() const;
    [[nodiscard]] const Type* getFunctionType() const;
    [[nodiscard]] const Type* getFileNameType() const;
    [[nodiscard]] const Type* getFunctionNameType() const;
    [[nodiscard]] const Type* getLineNumberType() const;

    void registerUnaryOperator(UnaryOperator op, const Type* operand, const Type* result, const NomadString& opCodeName, UnaryFoldingFn fn);
    void registerBinaryOperator(BinaryOperator op, const Type* lhs, const Type* rhs, const Type* result, const NomadString& opCodeName, BinaryFoldingFn fn);
    [[nodiscard]] const Type* getUnaryOperatorResultType(UnaryOperator op, const Type* operandType) const;
    [[nodiscard]] const Type* getBinaryOperatorResultType(BinaryOperator op, const Type* lhsType, const Type* rhsType) const;
    [[nodiscard]] OpCodeId getUnaryOperatorOpCodeId(UnaryOperator op, const Type* operand) const;
    [[nodiscard]] OpCodeId getBinaryOperatorOpCodeId(BinaryOperator op, const Type* lhs, const Type* rhs) const;
    [[nodiscard]] bool foldUnary(UnaryOperator op, const Type* operandType, const RuntimeValue& value, RuntimeValue& result) const;
    [[nodiscard]] bool foldBinary(BinaryOperator op, const Type* lhsType, const RuntimeValue& lhs, const Type* rhsType, const RuntimeValue& rhs, RuntimeValue& result) const;

    // OpCodes
    OpCodeId registerInstruction(const NomadString& name, InstructionFn fn, NomadDocArg, std::vector<Operand> operands, StackEffect stackEffect = {});
    [[nodiscard]] OpCodeId getInstructionId(const NomadString& name) const;
    [[nodiscard]] OpCodeId getInstructionId(InstructionFn fn) const;
    // Returns nullptr for an invalid or unregistered ID without logging.
    [[nodiscard]] InstructionFn getInstructionFn(OpCodeId id) const;
    // Metadata getters throw NomadException for invalid or unregistered IDs without logging.
    [[nodiscard]] const NomadString& getInstructionName(OpCodeId id) const;
    [[nodiscard]] const std::vector<Operand>& getInstructionOperands(OpCodeId id) const;
    [[nodiscard]] const StackEffect& getInstructionStackEffect(OpCodeId id) const;

    CallableId registerNativeFunction(
        const NomadString& name, 
        NativeFunctionFn nativeFunction_fn, 
        const std::vector<Parameter>& parameters, 
        const Type* returnType, 
        NomadDocArg,
        const Location& location = Location()
    );
    [[nodiscard]] CallableId declareNativeFunction(
        const NomadString& name,
        const std::vector<Parameter>& parameters,
        const Type* returnType,
        const NomadString& documentation = {},
        const Location& location = Location()
    );
    void bindNativeFunction(CallableId id, NativeFunctionFn function);
    [[nodiscard]] CallableId declareNativeFunctionTemplate(
        const NomadString& name,
        const std::vector<Parameter>& parameters,
        NativeFunctionTemplateSignature signature,
        const NomadString& documentation = {},
        const Location& location = Location()
    );
    [[nodiscard]] const NativeFunctionTemplate* getNativeFunctionTemplate(CallableId id) const;
    [[nodiscard]] std::vector<const NativeFunctionTemplate*> getNativeFunctionTemplates() const;
    void bindNativeFunctionTemplate(CallableId id, NativeFunctionTemplateFactory factory);
    [[nodiscard]] CallableId specializeNativeFunctionTemplate(
        CallableId id,
        const std::vector<const Type*>& typeArguments,
        const std::vector<Parameter>& parameters,
        const Type* returnType
    );
    void validateNativeBindings() const;
    template<detail::TypedNativeFunction Function>
    [[nodiscard]] CallableId registerNativeFunction(
        const NomadString& name,
        Function function,
        const std::vector<TypedParameterDefinition>& parameters,
        NomadDocArg,
        const Location& location = Location()
    ) {
        using Binding = detail::TypedNativeFunctionTraits<Function>;
        if (parameters.size() != Binding::parameterCount) {
            log::error("Cannot register typed native function '" + name + "': incorrect parameter definition count");
            return CallableId::INVALID;
        }
        if constexpr (std::is_pointer_v<Function>) {
            if (function == nullptr) {
                log::error("Cannot register typed native function '" + name + "': null function");
                return CallableId::INVALID;
            }
        }
        for (const auto& parameter : parameters) {
            if (parameter.name.empty()) {
                log::error("Cannot register typed native function '" + name + "': empty parameter name");
                return CallableId::INVALID;
            }
        }
        return registerNativeFunction(
            name,
            Binding::bind(std::move(function), typename Binding::Indices{}),
            Binding::makeParameters(*this, parameters, typename Binding::Indices{}),
            detail::getTypedNativeType<typename Binding::ReturnType>(*this),
            doc,
            location
        );
    }
    [[nodiscard]] CallableId getNativeFunctionId(const NomadString& name) const;

    // Null unless `functionId` identifies a native function.
    [[nodiscard]] const NativeFunction* getNativeFunction(CallableId functionId) const;
    // Requires an ID already resolved by the compiler; performs no validation.
    [[nodiscard]] const NativeFunction& getUncheckedNativeFunction(const CallableId functionId) const {
        return *static_cast<const NativeFunction*>(m_callables[toNomadIndex(functionId.id)]);
    }
    [[nodiscard]] NativeFunction* getNativeFunction(CallableId functionId);
    [[nodiscard]] const NativeFunction* getNativeFunction(const NomadString& name) const;
    [[nodiscard]] std::vector<const NativeFunction*> getNativeFunctions() const;

    [[nodiscard]] CallableId getFirstNativeFunctionId() const;
    [[nodiscard]] CallableId getNextNativeFunctionId(CallableId currentId) const;

    // Callables
    // Unified catalog of free functions. Native functions and compiled functions are
    // registered here under one namespace, so a name resolves the same way regardless of how it is implemented.
    // Signatures are read live from the callable because a script function's parameters and return type are
    // only known once it has been pre-parsed and its return type inferred.
    // Tests for a registered native or script free function without selecting an overload.
    [[nodiscard]] bool functionExists(const NomadString& name) const;
    // First free-function overload, for signature-driven parsing; not an overload selection.
    [[nodiscard]] CallableId getFunctionId(const NomadString& name) const;
    // Every free function registered under `name`. Holds more than one entry when the name is overloaded.
    void getFunctionIds(const NomadString& name, std::vector<CallableId>& ids) const;
    // Registration/inspection index key, including file-private and generated declaration scopes.
    [[nodiscard]] const NomadString& getFunctionLookupKey(CallableId id) const;
    [[nodiscard]] NomadIndex getFunctionOverloadCount(const NomadString& name) const;
    [[nodiscard]] ParameterShape getParameterShape(const Type* type) const;
    // The ID the next published callable receives; invalid when the callable table is full.
    [[nodiscard]] CallableId getNextCallableId() const;
    [[nodiscard]] CallableId registerMethod(
        CompositeType* owner,
        std::unique_ptr<Method> method
    );
    [[nodiscard]] CallableId registerConstructor(
        CompositeType* owner,
        std::unique_ptr<Constructor> constructor
    );
    // Callable table
    // Every function, method and constructor shares this ID space. Native member IDs are separate.
    [[nodiscard]] const Callable* getCallable(CallableId functionId) const;
    void setCallableVisibility(CallableId id, MemberVisibility visibility);
    void setCallableDocumentation(
        CallableId id,
        NomadString description,
        std::vector<NomadString> parameterDescriptions,
        NomadString returnDescription
    );
    void setCallableDeclarationSource(
        CallableId id,
        const NomadString& sourceName,
        const NomadString& sourceIdentity,
        const NomadString& qualifiedName = {}
    );
    // Null unless `functionId` identifies a free function, native or script.
    [[nodiscard]] const Function* getFunction(CallableId functionId) const;
    // All category getters take callable-table IDs, not native member IDs.
    [[nodiscard]] const Method* getMethod(CallableId callableId) const;
    [[nodiscard]] const Constructor* getConstructor(CallableId callableId) const;
    [[nodiscard]] const NativeMethod* getNativeMethod(CallableId callableId) const;
    // Requires an ID already resolved by the compiler; performs no validation.
    [[nodiscard]] const NativeMethod& getUncheckedNativeMethod(const CallableId callableId) const {
        return *static_cast<const NativeMethod*>(m_callables[toNomadIndex(callableId.id)]);
    }
    // Counts all registered functions, methods, and constructors, regardless of source.
    [[nodiscard]] NomadIndex getCallableCount() const;
    // `argumentTypes` is indexed by parameter and holds `nullptr` for parameters the compiler supplies. An overload
    // matching every argument exactly wins over one that merely accepts them.
    [[nodiscard]] ResolveResult resolveCallables(
        std::vector<CallableId> candidates,
        const std::vector<OverloadArgument>& arguments
    ) const;
    [[nodiscard]] ResolveResult resolveFunction(
        const NomadString& name,
        const std::vector<const Type*>& argumentTypes
    ) const;
    [[nodiscard]] ResolveResult resolveMethod(
        const Type* classType,
        const NomadString& name,
        const std::vector<const Type*>& argumentTypes
    ) const;
    // Resolves the descriptor's own members without its source-facing type projection.
    [[nodiscard]] ResolveResult resolveMethod(
        const CompositeType& owner,
        const NomadString& name,
        const std::vector<const Type*>& argumentTypes
    ) const;
    // `classType` is the class being constructed.
    [[nodiscard]] ResolveResult resolveConstructor(
        const Type* classType,
        const std::vector<const Type*>& argumentTypes
    ) const;
    // Keywords
    KeywordId registerKeyword(const NomadString& keyword, NomadDocArg);
    [[nodiscard]] KeywordId getKeywordId(const NomadString& keyword) const;
    void getKeywords(std::vector<KeywordDefinition>& keywords) const;

    // Constants
    ConstantId registerConstant(
        const NomadString& name,
        const RuntimeValue& value,
        const Type* type,
        NomadString documentation = {}
    );
    // Borrows the constant's value. The runtime retains ownership, so callers must not free the
    // returned value; copy it with `Type::copyValue` first if they need to own it.
    // Invalid IDs throw NomadException without changing the output or logging.
    void getConstantValue(ConstantId id, RuntimeValue& value) const;
    // Requires a compiler-resolved ID; the same borrowed-value contract applies without validation.
    void getUncheckedConstantValue(const ConstantId id, RuntimeValue& value) const {
        value = m_constants[toNomadIndex(id.id)].value;
    }
    [[nodiscard]] ConstantId getConstantId(const NomadString& name) const;
    // Throws NomadException for invalid or unregistered IDs without logging.
    [[nodiscard]] const NomadString& getConstantName(ConstantId id) const;
    [[nodiscard]] const NomadString& getConstantDocumentation(ConstantId id) const;
    // Returns nullptr for an invalid or unregistered ID without logging.
    [[nodiscard]] const Type* getConstantType(ConstantId id) const;
    // Requires an ID already resolved by the compiler; performs no validation.
    [[nodiscard]] const Type* getUncheckedConstantType(const ConstantId id) const {
        return m_constantsMap.getVariableType(VariableId{id.id});
    }
    [[nodiscard]] ConstantId getFirstConstantId() const;
    [[nodiscard]] ConstantId getNextConstantId(ConstantId currentId) const;

    // Delegates
    [[nodiscard]] const Type* getCallbackType(
        const std::vector<const Type*>& parameterTypes,
        const Type* returnType
    );
    [[nodiscard]] const Constructor* getCallbackConstructor(const FunctionType* type);
    DelegateId registerDelegate(
        const NomadString& name,
        const std::vector<DelegateParameter>& parameterTypes,
        const Type* returnType = nullptr,
        const ClassType* receiverType = nullptr
    );
    [[nodiscard]] DelegateId declareDelegate(
        const NomadString& name,
        const ClassType* receiverType = nullptr
    );
    bool resolveDelegateSignature(
        DelegateId id,
        const std::vector<DelegateParameter>& parameters,
        const Type* returnType,
        const ClassType* receiverType = nullptr
    );
    [[nodiscard]] DelegateId getDelegateId(const NomadString& name) const;
    // Borrows read-only metadata until Runtime destruction, including across delegate registration.
    // Invalid or unregistered IDs return nullptr without logging.
    [[nodiscard]] const DelegateDefinition* getDelegateDefinition(DelegateId id) const;
    [[nodiscard]] const DelegateType* getGenericDelegateType() const;
    [[nodiscard]] const DelegateType* getDelegateSignatureType(DelegateId id) const;
    [[nodiscard]] DelegateSignatureObjectRef getDelegateSignature(DelegateId id) const;
    [[nodiscard]] DelegateId getFirstDelegateId() const;
    [[nodiscard]] DelegateId getNextDelegateId(DelegateId currentId) const;

    // Static strings
    // String literals and automatic filename/$function arguments are registered during compilation only. `$stringref`
    // values point directly into this table, so it must not grow or change once functions start executing.
    StringId registerString(const NomadString& string);
    [[nodiscard]] StringId getStringId(const NomadString& string) const;
    // Borrowed objects; invalid IDs or missing names return nullptr without logging.
    [[nodiscard]] NomadStringObject* getString(StringId stringId) const;
    [[nodiscard]] NomadStringObject* getStringByName(const NomadString& name) const;

    // Format strings
    FormatStringId registerFormatString(const NomadString& formatString, CallableId functionId);
    [[nodiscard]] FormatString* getFormatString(FormatStringId id);
    [[nodiscard]] const FormatString* getFormatString(FormatStringId id) const;
    [[nodiscard]] FormatStringId getFormatStringId(const NomadString& formatString, CallableId functionId) const;

    // Dynamic variables
    DynamicVariableId registerDynamicVariable(
        const NomadString& name,
        DynamicVariableSetFn setFn,
        DynamicVariableGetFn getFn,
        const Type* type,
        NomadDocArg
    );
    [[nodiscard]] DynamicVariableId getDynamicVariableId(const NomadString& name) const;
    // Invalid IDs throw for names, return nullptr for types, and false for capabilities.
    // These metadata queries do not log.
    [[nodiscard]] NomadString getDynamicVariableName(DynamicVariableId id) const;
    [[nodiscard]] const Type* getDynamicVariableType(DynamicVariableId id) const;
    [[nodiscard]] bool canSetDynamicVariable(DynamicVariableId id) const;
    [[nodiscard]] bool canGetDynamicVariable(DynamicVariableId id) const;
    // Host dispatch throws NomadException for invalid IDs or absent callbacks without logging.
    // Callback exceptions and side effects propagate unchanged.
    void setDynamicVariable(VirtualMachine* interpreter, DynamicVariableId id, const RuntimeValue& value);
    // Rejected reads leave the output unchanged before a callback is invoked.
    void getDynamicVariableValue(VirtualMachine* interpreter, DynamicVariableId id, RuntimeValue& value) const;
    // Requires a compiler-resolved ID with a setter; performs no validation.
    void setUncheckedDynamicVariable(
        VirtualMachine* machine,
        const DynamicVariableId id,
        const RuntimeValue& value
    ) {
        m_dynamicVariables[toNomadIndex(id.id)].setFn(machine, value);
    }
    // Requires a compiler-resolved ID with a getter; performs no validation.
    void getUncheckedDynamicVariableValue(
        VirtualMachine* machine,
        const DynamicVariableId id,
        RuntimeValue& value
    ) const {
        m_dynamicVariables[toNomadIndex(id.id)].getFn(machine, value);
    }
    // Releases the temporary even when the setter throws.
    void setStringDynamicVariable(VirtualMachine* interpreter, DynamicVariableId id, const NomadString& value);


    [[nodiscard]] DynamicVariableId getFirstDynamicVariableId() const;
    [[nodiscard]] DynamicVariableId getNextDynamicVariableId(DynamicVariableId currentId) const;

    // Variable contexts
    VariableContextId registerVariableContext(
        const NomadString& name,
        const NomadString& prefix,
        std::unique_ptr<VariableContext> context
    );
    [[nodiscard]] VariableContextId getContextId(const NomadString& name) const;
    ContextVariableId registerContextVariable(VariableContextId contextId, const NomadString& variableName, const Type* type);
    ContextVariableId registerOrUpdateContextVariable(const NomadString& variableName, const Type* type);
    // Borrows a mutable context even from a const Runtime; its values and metadata are not frozen.
    [[nodiscard]] VariableContext* getVariableContext(VariableContextId contextId) const;
    // Throws NomadException for invalid or unregistered IDs without logging.
    [[nodiscard]] NomadString getContextName(VariableContextId id) const;
    ContextVariableId getContextVariableId(const NomadString& variableName);
    [[nodiscard]] VariableContextId getVariableContextIdByPrefix(const NomadString& variableName) const;
    [[nodiscard]] NomadString getContextVariableName(ContextVariableId contextVariableId) const;
    [[nodiscard]] const Type* getContextVariableType(ContextVariableId contextVariableId) const;
    // Const context dispatch intentionally permits live value and read/write-tracking changes.
    void setContextVariableWritten(ContextVariableId contextVariableId, bool written) const;
    void setContextVariableRead(ContextVariableId contextVariableId, bool read) const;
    void setContextVariableValue(ContextVariableId contextVariableId, const RuntimeValue& value) const;
    void getContextVariableValue(ContextVariableId contextVariableId, RuntimeValue& value) const;
    // Releases the temporary even when the context throws; retained values remain context-owned.
    void setStringContextVariableValue(ContextVariableId contextVariableId, const NomadString& value) const;
    void getStringContextVariableValue(ContextVariableId contextVariableId, NomadString& value) const;

    [[nodiscard]] VariableContextId getFirstVariableContextId() const;
    [[nodiscard]] VariableContextId getNextVariableContextId(VariableContextId currentId) const;

    // Script functions. Enumeration and source/bytecode lookups exclude native callables.
    CallableId registerScriptFunction(const NomadString& name, const NomadString& path, const NomadString& source);
    [[nodiscard]] CallableId registerScriptFunction(
        const NomadString& name,
        const NomadString& path,
        const NomadString& source,
        std::vector<Parameter> parameters
    );
    [[nodiscard]] CallableId getScriptFunctionId(const NomadString& name) const;
    // Null unless `functionId` identifies a script function.
    [[nodiscard]] ScriptFunction* getScriptFunction(CallableId functionId);
    [[nodiscard]] const ScriptFunction* getScriptFunction(CallableId functionId) const;
    [[nodiscard]] ScriptCallableBase* getScriptCallable(CallableId callableId);
    [[nodiscard]] const ScriptCallableBase* getScriptCallable(CallableId callableId) const;
    [[nodiscard]] std::optional<NomadString> getScriptFunctionName(CallableId functionId) const;
    [[nodiscard]] NomadIndex getScriptFunctionCount() const;
    void getScriptFunctions(std::vector<ScriptFunction*>& functions);
    void getScriptFunctions(std::vector<const ScriptFunction*>& functions) const;
    [[nodiscard]] const ScriptCallableBase* getScriptCallableAtLine(
        const NomadString& sourceName,
        NomadIndex line
    ) const;
    [[nodiscard]] const ScriptCallableBase* getScriptCallableByStartAddress(NomadIndex startAddress) const;
    [[nodiscard]] const ScriptCallableBase* getScriptCallableAtInstructionIndex(NomadIndex instructionIndex) const;
    void getScriptCallables(std::vector<const ScriptCallableBase*>& callables) const;

    std::unique_ptr<Compiler> createCompiler();
    void registerCompilerSetup(std::function<void(Compiler*)> setup);

    std::unique_ptr<VirtualMachine> createVirtualMachine();

private:
    Runtime();
    void initializeStringMembers();
    friend void registerCoreModule(Runtime& runtime);
    friend BindingModel analyzeModuleBindings(const BindingGenerationOptions& options);
    bool m_coreModuleRegistered = false;

    static std::atomic<NomadIndex> s_objectCount;

    struct PrivateDeclarationName {
        NomadString name;
        NomadString sourceName;
        NomadString registeredName;
    };
    std::vector<PrivateDeclarationName> m_privateDeclarationNames;

    // Nested types
    struct UnaryOperatorRegistration {
        UnaryOperator op;
        const Type* operand;
        const Type* result;
        OpCodeId opCodeId;
        UnaryFoldingFn fn;
    };

    struct BinaryOperatorRegistration {
        BinaryOperator op;
        const Type* lhs;
        const Type* rhs;
        const Type* result;
        OpCodeId opCodeId;
        BinaryFoldingFn fn;
    };

    struct FormatStringRegistration {
        FormatStringId id;
        CallableId functionId;
        std::unique_ptr<FormatString> formatString;
    };

    struct TypeFamilyNamespace {
        NomadString name;
        NomadIndex argumentCount;
    };

    struct MemberTemplateSignatureRegistration {
        NomadIndex familyIndex;
        NomadString familyName;
    };

    enum class ScriptInitializationState {
        Pending = 1,
        Running,
        Complete,
        Failed
    };

    struct ScriptInitialization {
        CallableId functionId = CallableId{};
        ScriptInitializationState state = ScriptInitializationState::Pending;
        NomadString error;
    };

    // Callable registration and resolution
    [[nodiscard]] CallableId registerNativeConstructor(
        CompositeType* owner,
        const Type* createdType,
        NativeConstructorDefinition definition,
        const Location& location,
        bool declarationOnly = false
    );
    [[nodiscard]] CallableId registerNativeMethod(
        CompositeType* owner,
        NativeMethodDefinition definition,
        const Location& location,
        bool declarationOnly = false
    );
    [[nodiscard]] CallableId registerScriptConstructor(
        CompositeType* owner,
        std::vector<Parameter> parameters,
        NomadString path,
        NomadString source
    );
    [[nodiscard]] CallableId registerScriptMethod(
        CompositeType* owner,
        NomadString name,
        std::vector<Parameter> parameters,
        NomadString path,
        NomadString source
    );
    CallableId registerNativeFunctionEntry(
        const NomadString& name,
        NativeFunctionFn function,
        const std::vector<Parameter>& parameters,
        const Type* returnType,
        const NomadString& doc,
        bool declarationOnly = false,
        const Location& location = Location()
    );
    CallableId addCallableToTable(const NomadString& lookupKey, std::unique_ptr<Function> function);
    void appendNativeMember(const NomadString& name, MemberReference member);
    [[nodiscard]] ResolveResult resolveAmong(
        std::vector<CallableId> candidates,
        const std::vector<const Type*>& argumentTypes
    ) const;
    // Type and member validation
    [[nodiscard]] bool ownsType(const Type* type) const;
    [[nodiscard]] bool canRegisterClass(const NomadString& name, ClassMode mode) const;
    [[nodiscard]] bool canPublishTypeNamespace(const Type& type) const;
    [[nodiscard]] TypeId publishClass(
        TypeId id,
        const NomadString& name,
        ClassMode mode,
        std::unique_ptr<ClassType> type
    );
    // Hub registration
    [[nodiscard]] std::optional<NomadString> qualifyHubMemberName(HubId hubId, const NomadString& name) const;
    void addHubMember(
        std::unordered_map<NomadString, HubMember>& members,
        const NomadString& name,
        HubMember member
    );
    void registerHubMember(const NomadString& name, HubMember member);
    [[nodiscard]] bool canRegisterHubMember(const NomadString& name, bool function = false) const;
    [[nodiscard]] const Hub* getHubVariableOwner(const NomadString& name) const;
    void rebuildHubMembers();
    [[nodiscard]] CallableId registerScriptFunctionEntry(
        const NomadString& name,
        const NomadString& path,
        const NomadString& source,
        const Hub* declaringHub,
        bool publish,
        std::vector<Parameter> parameters = {}
    );

    // Context variables
    ContextVariableId internContextVariable(VariableContextId contextId, VariableId localVariableId);
    [[nodiscard]] const ContextVariable* getContextVariable(ContextVariableId contextVariableId) const;

    // Instruction registration
    void registerDefaultInstructions();

    // Data members
    std::vector<Instruction> m_instructions;
    std::vector<OpCodeDefinition> m_opCodes;
    TypeManager m_typeManager;
    std::unique_ptr<ScriptBindings> m_scriptBindings;
    // These views borrow their descriptors from m_typeManager.
    const Type* m_voidType = nullptr;
    const Type* m_booleanType = nullptr;
    const Type* m_integerType = nullptr;
    const Type* m_floatType = nullptr;
    const Type* m_stringType = nullptr;
    const Type* m_fileNameType = nullptr;
    const Type* m_functionNameType = nullptr;
    const Type* m_lineNumberType = nullptr;
    const DelegateType* m_genericDelegateType = nullptr;
    std::vector<const Type*> m_hubTypes;
    std::vector<TypeFamilyNamespace> m_hubTypeFamilies;
    std::vector<DelegateId> m_hubDelegates;
    std::vector<UnaryOperatorRegistration> m_unaryOperators;
    std::vector<BinaryOperatorRegistration> m_binaryOperators;
    std::vector<std::unique_ptr<Function>> m_functions;
    std::vector<Callable*> m_callables;
    std::unordered_map<NomadString, std::vector<CallableId>> m_functionIdsByName;
    std::vector<KeywordDefinition> m_keywords;
    struct ConstantRegistration {
        RuntimeValue value;
        NomadString documentation;
    };

    VariableMap m_constantsMap;
    std::vector<ConstantRegistration> m_constants;
    // Compile-time only; see `registerString`.
    std::vector<NomadStringObjectRef> m_strings;
    std::vector<DynamicVariableRegistration> m_dynamicVariables;
    std::vector<VariableContextRegistration> m_variables;
    std::vector<ContextVariable> m_contextVariables;
    std::vector<FormatStringRegistration> m_formatStrings;
    std::vector<MemberReference> m_nativeMembers;
    std::vector<std::unique_ptr<Hub>> m_hubs;
    ScriptInitialization m_scriptInitialization;
    std::vector<const NativeIndexerInfo*> m_nativeIndexers;
    std::unordered_map<NomadString, std::vector<MemberReference>> m_nativeMembersByName;
    std::unordered_map<NomadString, MemberTemplateSignatureRegistration> m_memberTemplateSignatures;
    bool m_debug = false;
    std::vector<std::function<void(Compiler*)>> m_compilerSetups;
};
} // namespace nomad
