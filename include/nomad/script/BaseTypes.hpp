// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ClassType.hpp>
#include <nomad/script/ValueType.hpp>

#include <span>
#include <vector>

namespace nomad {

const NomadString VOID_TYPE_NAME = "void";
class VoidType final : public Type {
public:
    using Type::Type;
    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getTypeName() const override;
    [[nodiscard]] TypeStorage getStorage() const override;
    [[nodiscard]] NomadIndex getSize() const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;

    [[nodiscard]] bool isVoid() const override;
    void emitFreeParameter(OpCodeEmitter& emitter, NomadIndex offset) const override;
};

const NomadString ID_TYPE_NAME = "id";
class IdType final : public ValueType {
public:
    using ValueType::ValueType;
    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getTypeName() const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
};

class OpaqueIdType final : public ValueType {
public:
    void initValue(RuntimeValue* value) const override;
    OpaqueIdType(Runtime* runtime, TypeId id, NomadString name, NomadString documentation);

    using Type::toString;

    [[nodiscard]] NomadString getTypeName() const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
    [[nodiscard]] bool sameType(const Type* other) const override;

private:
    NomadString m_name;
};

const NomadString INTEGER_TYPE_NAME = "int";
class IntegerType final : public ValueType {
public:
    using ValueType::ValueType;
    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getTypeName() const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
};

const NomadString FLOAT_TYPE_NAME = "float";
class FloatType final : public ValueType {
public:
    using ValueType::ValueType;
    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getTypeName() const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
};

const NomadString BOOLEAN_TYPE_NAME = "bool";
const NomadString BOOLEAN_TRUE_STRING = "true";
const NomadString BOOLEAN_FALSE_STRING = "false";
class BooleanType final : public ValueType {
public:
    using ValueType::ValueType;
    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getTypeName() const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
};

class BaseStringType : public ClassType {
public:
    explicit BaseStringType(Runtime* runtime, TypeId id);

    using Type::toString;
    void initValue(RuntimeValue* value) const override;
    void emitInitResult(OpCodeEmitter& emitter) const override;
    void emitInitIntermediate(OpCodeEmitter& emitter) const override;
    void emitInitFunctionVariable(OpCodeEmitter& emitter, NomadIndex offset) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
    [[nodiscard]] bool sameType(const Type* other) const override;
    [[nodiscard]]
    bool isString() const final;
};

const NomadString STRING_TYPE_NAME = "string";
class StringType final : public BaseStringType {
public:
    using BaseStringType::BaseStringType;
    [[nodiscard]] NomadString getTypeName() const override;
};

// Source-information types

const NomadString FILE_NAME_TYPE_NAME = "filename";
class FileNameType final : public BaseStringType {
public:
    using BaseStringType::BaseStringType;
    [[nodiscard]] NomadString getTypeName() const override;
    [[nodiscard]] const Type* getActualType() const override;
};

// Hidden parameter: the compiler passes the calling function's name.
const NomadString FUNCTION_NAME_TYPE_NAME = "$function";
class FunctionNameType final : public BaseStringType {
public:
    using BaseStringType::BaseStringType;
    [[nodiscard]] NomadString getTypeName() const override;
};

const NomadString FUNCTION_LINE_NUMBER_TYPE_NAME = "linenumber";
class FunctionLineNumberType final : public ValueType {
public:
    using ValueType::ValueType;
    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getTypeName() const override;
    [[nodiscard]] const Type* getActualType() const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
};

const NomadString FUNCTION_TYPE_NAME = "callback";
class FunctionType final : public ClassType {
public:
    FunctionType(
        Runtime* runtime,
        TypeId id,
        const std::vector<const Type*>& parameterTypes,
        const Type* returnType,
        NomadString name = FUNCTION_TYPE_NAME
    );

    [[nodiscard]] NomadString getTypeName() const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
    [[nodiscard]] bool sameType(const Type* other) const override;

    [[nodiscard]] NomadIndex getParameterCount() const;
    [[nodiscard]] const Type* getParameterType(NomadIndex index) const;
    [[nodiscard]] const Type* getReturnType() const;
    [[nodiscard]] bool isSignatureResolved() const;
    [[nodiscard]] bool matchesSignature(
        std::span<const Type* const> parameterTypes,
        const Type* returnType
    ) const;
    void resolveSignature(
        std::vector<const Type*> parameterTypes,
        const Type* returnType
    );

    [[nodiscard]] const ClassType* asClassType() const override;
    [[nodiscard]] const CompositeType* asCompositeType() const override;
    [[nodiscard]] const FunctionType* asCallback() const override;

private:
    NomadString m_name;
    std::vector<const Type*> m_parameterTypes;
    const Type* m_returnType;
};

const NomadString DELEGATE_CALLBACK_TYPE_NAME = "$DelegateCallback";
class DelegateCallbackType final : public ValueType {
public:
    using ValueType::ValueType;
    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getTypeName() const override;
    [[nodiscard]] NomadIndex getParameterStackValueCount() const override;
    void emitFreeStackValue(OpCodeEmitter& emitter, NomadIndex offset) const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
};

const NomadString DELEGATE_DISPATCH_TYPE_NAME = "dispatch";
class DelegateDispatchType final : public ValueType {
public:
    using ValueType::ValueType;
    void initValue(RuntimeValue* value) const override;
    [[nodiscard]] NomadString getTypeName() const override;
    void copyValue(const RuntimeValue* sourceValue, RuntimeValue* destinationValue) const override;
    void toString(const RuntimeValue* value, NomadString& string) const override;
};

} // nomad
