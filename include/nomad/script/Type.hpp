// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/OpCode.hpp>
#include <nomad/script/RuntimeValue.hpp>

#include <nomad/Nomad.hpp>

namespace nomad {

DeclareId(TypeId);

class DelegateType;
class Runtime;
class FunctionType;
class EnumType;
class ClassType;
class CompositeType;
class StructType;

enum class TypeStorage {
    None = 1,  // for `void`
    Value,
    Object,
    Struct,
};

class Type {
public:
    explicit Type(Runtime* runtime, TypeId id, NomadString documentation = {});
    virtual ~Type() = default;

    [[nodiscard]] virtual NomadString getTypeName() const = 0;
    [[nodiscard]] virtual NomadString getSourceTypeName() const;
    [[nodiscard]] virtual const Type* getActualType() const;
    [[nodiscard]] virtual TypeStorage getStorage() const = 0;
    [[nodiscard]] virtual NomadIndex getSize() const = 0;
    // Fixed contribution of one parameter value; zero means no slots.
    // Event dispatch contributes its ID slot; the call site counts payload arguments separately.
    [[nodiscard]] virtual NomadIndex getParameterStackValueCount() const;
    [[nodiscard]] Runtime* getRuntime() const;
    [[nodiscard]] TypeId getId() const;
    [[nodiscard]] const NomadString& getDocumentation() const;
    void setDocumentation(NomadString documentation);
    // Storage points to getSize() contiguous RuntimeValue slots. Zero-size types access no slots.
    // Initializes cleared, unowned storage with an owned default value. Does not run script constructors.
    // On failure, releases acquired resources and clears every slot. All overrides must honor this.
    virtual void initValue(RuntimeValue* value) const = 0;
    // Releases valid owned or cleared storage; invalid runtime metadata is a fatal invariant violation.
    virtual void freeValue(RuntimeValue* value) const noexcept;
    // Copies into empty RuntimeValue storage or replaces an owned value; does not require initValue first.
    // On failure, releases destination resources and clears every slot; the previous value is not preserved.
    virtual void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const = 0;

    [[nodiscard]] NomadIndex getAssignmentScratchSize() const;
    // Copy before releasing the destination; source and destination may overlap.
    // Scratch must be cleared, contain getSize() slots, and be disjoint from source and destination.
    // Without supplied scratch, values of at most one slot use local storage.
    void assignValue(
        const RuntimeValue* sourceValue,
        RuntimeValue* destinationValue,
        RuntimeValue* scratch = nullptr
    ) const;
    // Borrows getSize() contiguous slots; nullptr is valid only for a zero-sized value.
    virtual void toString(const RuntimeValue* value, NomadString& string) const = 0;
    [[nodiscard]] NomadString toString(const RuntimeValue* value) const;

    [[nodiscard]] virtual bool needsFree() const;
    virtual void emitInitResult(OpCodeEmitter& emitter) const;
    virtual void emitInitIntermediate(OpCodeEmitter& emitter) const;
    // Initializes reserved, cleared local storage without running script initializers or constructors.
    virtual void emitInitFunctionVariable(OpCodeEmitter& emitter, NomadIndex offset) const;
    // Copies same-type local storage; ranges must be disjoint or identical. Replaces owned destinations.
    virtual void emitCopyFunctionVariable(
        OpCodeEmitter& emitter,
        NomadIndex sourceOffset,
        NomadIndex destinationOffset
    ) const;
    // Copies a same-type parameter block into disjoint reserved local storage, replacing owned fields.
    virtual void emitCopyParameterToFunctionVariable(
        OpCodeEmitter& emitter,
        NomadIndex parameterOffset,
        NomadIndex destinationOffset
    ) const;
    // Copies disjoint same-type local storage into a parameter block, replacing owned fields.
    virtual void emitCopyFunctionVariableToParameter(
        OpCodeEmitter& emitter,
        NomadIndex sourceOffset,
        NomadIndex parameterOffset
    ) const;
    // Same-type disjoint ranges; pointerOffset addresses a hidden storage-pointer parameter.
    // Destination fields must be cleared or valid owned values. These copies clobber result.
    virtual void emitCopyFunctionVariableToStorageParameter(
        OpCodeEmitter& emitter,
        NomadIndex sourceOffset,
        NomadIndex pointerOffset,
        NomadIndex fieldOffset
    ) const;
    virtual void emitCopyParameterToStorageParameter(
        OpCodeEmitter& emitter,
        NomadIndex sourceOffset,
        NomadIndex pointerOffset,
        NomadIndex fieldOffset
    ) const;
    virtual void emitCopyStorageParameterToFunctionVariable(
        OpCodeEmitter& emitter,
        NomadIndex pointerOffset,
        NomadIndex fieldOffset,
        NomadIndex destinationOffset
    ) const;
    virtual void emitFreeStorageParameter(
        OpCodeEmitter& emitter,
        NomadIndex pointerOffset,
        NomadIndex fieldOffset
    ) const;
    virtual NomadIndex emitLoadStorageParameter(
        OpCodeEmitter& emitter,
        NomadIndex pointerOffset,
        NomadIndex fieldOffset,
        ExpressionTarget target
    ) const;
    // Intermediate holds a trusted nonempty storage address. Stack loads preserve result and the address.
    virtual NomadIndex emitLoadStorage(
        OpCodeEmitter& emitter,
        NomadIndex offset,
        ExpressionTarget target
    ) const;
    virtual void emitFreeStorage(OpCodeEmitter& emitter, NomadIndex offset) const;
    virtual void emitInitStorage(OpCodeEmitter& emitter, NomadIndex offset) const;
    // Same-type disjoint ranges; copy operations preserve the address and clobber result.
    virtual void emitCopyFunctionVariableToStorage(
        OpCodeEmitter& emitter,
        NomadIndex sourceOffset,
        NomadIndex destinationOffset
    ) const;
    virtual void emitCopyStorageToFunctionVariable(
        OpCodeEmitter& emitter,
        NomadIndex sourceOffset,
        NomadIndex destinationOffset
    ) const;
    // Pushes an owned copy of reserved local storage in increasing slot order; empty values push nothing.
    virtual void emitPushFunctionVariable(OpCodeEmitter& emitter, NomadIndex offset) const;
    // Stages the complete source before replacement. Same-type scratch must be disjoint from both ranges.
    void emitAssignFunctionVariable(
        OpCodeEmitter& emitter,
        NomadIndex sourceOffset,
        NomadIndex destinationOffset,
        NomadIndex scratchOffset
    ) const;
    virtual void emitFreeResult(OpCodeEmitter& emitter) const;
    virtual void emitFreeIntermediate(OpCodeEmitter& emitter) const;
    virtual void emitFreeStackValue(OpCodeEmitter& emitter, NomadIndex offset) const;
    virtual void emitFreeFunctionVariable(
        OpCodeEmitter& emitter,
        NomadIndex variableIndex
    ) const;
    virtual void emitFreeParameter(OpCodeEmitter& emitter, NomadIndex offset) const = 0;
    virtual NomadIndex emitLoadFunctionVariable(
        OpCodeEmitter& emitter,
        NomadIndex offset,
        ExpressionTarget target
    ) const;
    virtual NomadIndex emitLoadParameter(
        OpCodeEmitter& emitter,
        NomadIndex offset,
        ExpressionTarget target
    ) const;
    virtual NomadIndex emitLoadDynamicVariable(
        OpCodeEmitter& emitter,
        NomadId variableId,
        ExpressionTarget target
    ) const;
    virtual NomadIndex emitLoadContextVariable(
        OpCodeEmitter& emitter,
        NomadId variableId,
        ExpressionTarget target
    ) const;
    virtual NomadIndex emitCopyResultToStack(OpCodeEmitter& emitter) const;
    virtual void emitMoveResultToIntermediate(OpCodeEmitter& emitter) const;
    virtual void emitMoveIntermediateToResult(OpCodeEmitter& emitter) const;
    virtual void emitMoveResultToStack(OpCodeEmitter& emitter) const;
    virtual NomadIndex emitPushIntermediate(OpCodeEmitter& emitter) const;
    virtual NomadIndex emitPopResult(OpCodeEmitter& emitter) const;
    virtual NomadIndex emitPopIntermediate(OpCodeEmitter& emitter) const;
    virtual NomadIndex emitStoreParameter(OpCodeEmitter& emitter, NomadIndex offset) const;
    virtual NomadIndex emitStoreFunctionVariable(OpCodeEmitter& emitter, NomadIndex offset) const;
    virtual NomadIndex emitStoreDynamicVariable(OpCodeEmitter& emitter, NomadId variableId) const;
    virtual NomadIndex emitStoreContextVariable(OpCodeEmitter& emitter, NomadId variableId) const;

    // Can an expression of `argumentType` be passed where a value of this type is expected?
    [[nodiscard]] virtual bool acceptsArgument(const Type* argumentType) const;

    // Types without a public source spelling cannot be named in declarations.
    [[nodiscard]] bool isInternal() const;

    // Can the type hold a value or is it void?
    [[nodiscard]] virtual bool isVoid() const;

    // Is the type a string type?
    [[nodiscard]] virtual bool isString() const;

    [[nodiscard]] bool isStruct() const;
    [[nodiscard]] bool isClass() const;
    [[nodiscard]] bool isComposite() const;

    // Determine if two types are the same
    [[nodiscard]] virtual bool sameType(const Type* other) const;

    // Return the type as a callback type or `nullptr` if it is not a callback
    [[nodiscard]] virtual const FunctionType* asCallback() const;
    [[nodiscard]] virtual const DelegateType* asDelegate() const;
    [[nodiscard]] virtual const EnumType* asEnum() const;
    [[nodiscard]] virtual const ClassType* asClassType() const;
    [[nodiscard]] virtual const CompositeType* asCompositeType() const;
    [[nodiscard]] virtual const StructType* asStructType() const;

private:
    Runtime* m_runtime;
    const TypeId m_id;
    NomadString m_documentation;
};

[[nodiscard]] NomadString getTypeDisplayName(const Type* type);

} // namespace nomad
