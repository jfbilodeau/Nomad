// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/Type.hpp>

#include <algorithm>
#include <string>
#include <utility>

namespace nomad {

Type::Type(Runtime* runtime, const TypeId id, NomadString documentation):
    m_runtime(runtime),
    m_id(id),
    m_documentation(std::move(documentation))
{
    if (runtime == nullptr) {
        throw NomadException("A type requires an owning runtime");
    }
}

NomadString Type::getSourceTypeName() const {
    return getTypeName();
}

const Type* Type::getActualType() const {
    return this;
}

NomadIndex Type::getParameterStackValueCount() const {
    return getSize();
}

Runtime* Type::getRuntime() const {
    return m_runtime;
}

TypeId Type::getId() const {
    return m_id;
}

const NomadString& Type::getDocumentation() const {
    return m_documentation;
}

void Type::setDocumentation(NomadString documentation) {
    m_documentation = std::move(documentation);
}

void Type::freeValue(RuntimeValue* /*value*/) const noexcept {
    // Default implementation does nothing
}

NomadIndex Type::getAssignmentScratchSize() const {
    const auto size = getSize();
    return size > 1 ? size : 0;
}

void Type::assignValue(
    const RuntimeValue* sourceValue,
    RuntimeValue* destinationValue,
    RuntimeValue* scratch
) const {
    const auto size = getSize();
    if (size == 0) {
        return;
    }
    RuntimeValue localScratch;
    if (scratch == nullptr) {
        if (size > 1) {
            throw NomadException("Assignment of type '" + getTypeName() + "' requires " +
                std::to_string(size) + " scratch slots");
        }
        scratch = &localScratch;
    }
    copyValue(sourceValue, scratch);
    freeValue(destinationValue);
    std::copy_n(scratch, size, destinationValue);
    std::fill_n(scratch, size, RuntimeValue{});
}

bool Type::needsFree() const {
    return false;
}

void Type::emitInitResult(OpCodeEmitter&) const {
}

void Type::emitInitIntermediate(OpCodeEmitter&) const {
}

void Type::emitInitFunctionVariable(OpCodeEmitter&, NomadIndex) const {
}

void Type::emitCopyFunctionVariable(
    OpCodeEmitter& emitter,
    const NomadIndex sourceOffset,
    const NomadIndex destinationOffset
) const {
    if (getSize() == 0 || sourceOffset == destinationOffset) {
        return;
    }
    emitLoadFunctionVariable(emitter, sourceOffset, ExpressionTarget::Result);
    emitFreeFunctionVariable(emitter, destinationOffset);
    emitStoreFunctionVariable(emitter, destinationOffset);
}

void Type::emitAssignFunctionVariable(
    OpCodeEmitter& emitter,
    const NomadIndex sourceOffset,
    const NomadIndex destinationOffset,
    const NomadIndex scratchOffset
) const {
    if (getSize() == 0 || sourceOffset == destinationOffset) {
        return;
    }
    emitCopyFunctionVariable(emitter, sourceOffset, scratchOffset);
    emitCopyFunctionVariable(emitter, scratchOffset, destinationOffset);
    emitFreeFunctionVariable(emitter, scratchOffset);
}

void Type::emitCopyParameterToFunctionVariable(
    OpCodeEmitter& emitter,
    const NomadIndex parameterOffset,
    const NomadIndex destinationOffset
) const {
    if (getSize() == 0) {
        return;
    }
    emitLoadParameter(emitter, parameterOffset, ExpressionTarget::Result);
    emitFreeFunctionVariable(emitter, destinationOffset);
    emitStoreFunctionVariable(emitter, destinationOffset);
}

void Type::emitFreeResult(OpCodeEmitter&) const {
}

void Type::emitPushFunctionVariable(OpCodeEmitter& emitter, const NomadIndex offset) const {
    if (getSize() != 0) {
        emitLoadFunctionVariable(emitter, offset, ExpressionTarget::Stack);
    }
}

void Type::emitCopyFunctionVariableToParameter(
    OpCodeEmitter& emitter,
    const NomadIndex sourceOffset,
    const NomadIndex parameterOffset
) const {
    if (getSize() == 0) {
        return;
    }
    emitLoadFunctionVariable(emitter, sourceOffset, ExpressionTarget::Result);
    emitFreeParameter(emitter, parameterOffset);
    emitStoreParameter(emitter, parameterOffset);
}

void Type::emitFreeIntermediate(OpCodeEmitter&) const {
}

void Type::emitCopyFunctionVariableToStorageParameter(
    OpCodeEmitter& emitter,
    const NomadIndex sourceOffset,
    const NomadIndex pointerOffset,
    const NomadIndex fieldOffset
) const {
    if (getSize() == 0) {
        return;
    }
    emitLoadFunctionVariable(emitter, sourceOffset, ExpressionTarget::Result);
    emitFreeStorageParameter(emitter, pointerOffset, fieldOffset);
    emitter.addOpCode(op_storage_parameter_set);
    emitter.addIndex(pointerOffset);
    emitter.addIndex(fieldOffset);
}

void Type::emitCopyParameterToStorageParameter(
    OpCodeEmitter& emitter,
    const NomadIndex sourceOffset,
    const NomadIndex pointerOffset,
    const NomadIndex fieldOffset
) const {
    if (getSize() == 0) {
        return;
    }
    emitLoadParameter(emitter, sourceOffset, ExpressionTarget::Result);
    emitFreeStorageParameter(emitter, pointerOffset, fieldOffset);
    emitter.addOpCode(op_storage_parameter_set);
    emitter.addIndex(pointerOffset);
    emitter.addIndex(fieldOffset);
}

void Type::emitCopyStorageParameterToFunctionVariable(
    OpCodeEmitter& emitter,
    const NomadIndex pointerOffset,
    const NomadIndex fieldOffset,
    const NomadIndex destinationOffset
) const {
    if (getSize() == 0) {
        return;
    }
    emitLoadStorageParameter(emitter, pointerOffset, fieldOffset, ExpressionTarget::Result);
    emitFreeFunctionVariable(emitter, destinationOffset);
    emitStoreFunctionVariable(emitter, destinationOffset);
}

NomadIndex Type::emitLoadStorage(
    OpCodeEmitter& emitter,
    const NomadIndex offset,
    const ExpressionTarget target
) const {
    if (getSize() == 0) {
        return NOMAD_INVALID_INDEX;
    }
    switch (target) {
    case ExpressionTarget::Result:
    case ExpressionTarget::Intermediate:
        emitter.addOpCode(op_storage_load_r);
        break;
    case ExpressionTarget::Stack:
        emitter.addOpCode(op_storage_push);
        break;
    default:
        throw NomadBug("Invalid expression target for borrowed storage load");
    }
    const auto operand = emitter.addIndex(offset);
    if (target == ExpressionTarget::Intermediate) {
        emitMoveResultToIntermediate(emitter);
    }
    return operand;
}

void Type::emitFreeStorage(OpCodeEmitter&, NomadIndex) const {
}

void Type::emitInitStorage(OpCodeEmitter& emitter, const NomadIndex offset) const {
    if (getSize() != 0) {
        emitter.addOpCode(op_code_load_default_r);
        emitter.addId(getId().id);
        emitFreeStorage(emitter, offset);
        emitter.addOpCode(op_storage_set);
        emitter.addIndex(offset);
    }
}

void Type::emitCopyFunctionVariableToStorage(
    OpCodeEmitter& emitter,
    const NomadIndex sourceOffset,
    const NomadIndex destinationOffset
) const {
    if (getSize() != 0) {
        emitLoadFunctionVariable(emitter, sourceOffset, ExpressionTarget::Result);
        emitFreeStorage(emitter, destinationOffset);
        emitter.addOpCode(op_storage_set);
        emitter.addIndex(destinationOffset);
    }
}

void Type::emitCopyStorageToFunctionVariable(
    OpCodeEmitter& emitter,
    const NomadIndex sourceOffset,
    const NomadIndex destinationOffset
) const {
    if (getSize() != 0) {
        emitLoadStorage(emitter, sourceOffset, ExpressionTarget::Result);
        emitFreeFunctionVariable(emitter, destinationOffset);
        emitStoreFunctionVariable(emitter, destinationOffset);
    }
}

void Type::emitFreeStorageParameter(OpCodeEmitter&, NomadIndex, NomadIndex) const {
}

NomadIndex Type::emitLoadStorageParameter(
    OpCodeEmitter& emitter,
    const NomadIndex pointerOffset,
    const NomadIndex fieldOffset,
    const ExpressionTarget target
) const {
    if (getSize() == 0) {
        return NOMAD_INVALID_INDEX;
    }
    switch (target) {
    case ExpressionTarget::Result:
        emitter.addOpCode(op_storage_parameter_load_r);
        break;
    case ExpressionTarget::Intermediate:
        emitter.addOpCode(op_storage_parameter_load_i);
        break;
    case ExpressionTarget::Stack:
        emitter.addOpCode(op_storage_parameter_push);
        break;
    default:
        throw NomadBug("Invalid expression target for borrowed storage load");
    }
    const auto operand = emitter.addIndex(pointerOffset);
    emitter.addIndex(fieldOffset);
    return operand;
}

void Type::emitFreeStackValue(OpCodeEmitter&, NomadIndex) const {
}

void Type::emitFreeFunctionVariable(OpCodeEmitter&, NomadIndex) const {
}

NomadIndex Type::emitLoadFunctionVariable(
    OpCodeEmitter& emitter,
    const NomadIndex offset,
    const ExpressionTarget target
) const {
    switch (target) {
    case ExpressionTarget::Result:
        emitter.addOpCode(op_function_variable_get_r);
        break;
    case ExpressionTarget::Intermediate:
        emitter.addOpCode(op_function_variable_get_i);
        break;
    case ExpressionTarget::Stack:
        emitter.addOpCode(op_function_variable_push);
        break;
    default:
        throw NomadBug("Invalid expression target for local load");
    }
    return emitter.addIndex(offset);
}

NomadIndex Type::emitLoadParameter(
    OpCodeEmitter& emitter,
    const NomadIndex offset,
    const ExpressionTarget target
) const {
    switch (target) {
    case ExpressionTarget::Result:
        emitter.addOpCode(op_parameter_load_r);
        break;
    case ExpressionTarget::Intermediate:
        emitter.addOpCode(op_parameter_load_i);
        break;
    case ExpressionTarget::Stack:
        emitter.addOpCode(op_parameter_push);
        break;
    default:
        throw NomadBug("Invalid expression target for parameter load");
    }
    return emitter.addIndex(offset);
}

NomadIndex Type::emitLoadDynamicVariable(
    OpCodeEmitter& emitter,
    const NomadId variableId,
    const ExpressionTarget target
) const {
    return emitter.addLoadTarget(
        op_dynamic_variable_get_r,
        op_dynamic_variable_get_i,
        op_dynamic_variable_push,
        variableId,
        target
    );
}

NomadIndex Type::emitLoadContextVariable(
    OpCodeEmitter& emitter,
    const NomadId variableId,
    const ExpressionTarget target
) const {
    return emitter.addLoadTarget(
        op_context_variable_get_r,
        op_context_variable_get_i,
        op_context_variable_push,
        variableId,
        target
    );
}

NomadIndex Type::emitCopyResultToStack(OpCodeEmitter& emitter) const {
    return emitter.addOpCode(op_push_r);
}

void Type::emitMoveResultToIntermediate(OpCodeEmitter& emitter) const {
    emitter.addOpCode(op_copy_r_to_i);
}

void Type::emitMoveIntermediateToResult(OpCodeEmitter& emitter) const {
    emitter.addOpCode(op_copy_i_to_r);
}

void Type::emitMoveResultToStack(OpCodeEmitter& emitter) const {
    emitter.addOpCode(op_push_r);
}

NomadIndex Type::emitPushIntermediate(OpCodeEmitter& emitter) const {
    return emitter.addOpCode(op_push_i);
}

NomadIndex Type::emitPopResult(OpCodeEmitter& emitter) const {
    return emitter.addOpCode(op_pop_r);
}

NomadIndex Type::emitPopIntermediate(OpCodeEmitter& emitter) const {
    return emitter.addOpCode(op_pop_i);
}

NomadIndex Type::emitStoreParameter(OpCodeEmitter& emitter, const NomadIndex offset) const {
    emitter.addOpCode(op_parameter_set);
    return emitter.addIndex(offset);
}

NomadIndex Type::emitStoreFunctionVariable(
    OpCodeEmitter& emitter,
    const NomadIndex offset
) const {
    emitter.addOpCode(op_function_variable_set);
    return emitter.addIndex(offset);
}

NomadIndex Type::emitStoreDynamicVariable(
    OpCodeEmitter& emitter,
    const NomadId variableId
) const {
    emitter.addOpCode(op_dynamic_variable_set);
    return emitter.addId(variableId);
}

NomadIndex Type::emitStoreContextVariable(
    OpCodeEmitter& emitter,
    const NomadId variableId
) const {
    emitter.addOpCode(op_context_variable_set);
    return emitter.addId(variableId);
}

bool Type::acceptsArgument(const Type* argumentType) const {
    return sameType(argumentType);
}

bool Type::isInternal() const {
    return getSourceTypeName().starts_with(FUNCTION_INTERNAL_NAME_PREFIX);
}

NomadString Type::toString(const RuntimeValue* value) const {
    NomadString text_value;

    toString(value, text_value);

    return text_value;
}

bool Type::sameType(const Type* other) const {
    if (other == nullptr) {
        return false;
    }

    const auto* actualType = getActualType();
    const auto* otherActualType = other->getActualType();
    if (actualType != this || otherActualType != other) {
        return actualType->sameType(otherActualType);
    }

    if (other == this) {
        return true;
    }

    if (other->getTypeName() == getTypeName()) {
        return true;
    }

    return false;
}

const FunctionType* Type::asCallback() const {
    return nullptr;
}

const DelegateType * Type::asDelegate() const {
    return nullptr;
}

const EnumType* Type::asEnum() const {
    return nullptr;
}

const ClassType* Type::asClassType() const {
    return nullptr;
}

const CompositeType* Type::asCompositeType() const {
    return nullptr;
}

const StructType* Type::asStructType() const {
    return nullptr;
}

bool Type::isVoid() const {
    return false;
}

bool Type::isString() const {
    return false;
}

bool Type::isStruct() const {
    return asStructType() != nullptr;
}

bool Type::isClass() const {
    return asClassType() != nullptr;
}

bool Type::isComposite() const {
    return asCompositeType() != nullptr;
}

NomadString getTypeDisplayName(const Type* type) {
    if (type == nullptr) {
        return "<unknown>";
    }

    const auto prefix = type->asEnum() == nullptr ? NomadString{} : NomadString{"enum "};
    return prefix + type->getSourceTypeName();
}

} // namespace nomad
