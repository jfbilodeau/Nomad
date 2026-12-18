// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Location.hpp>

#include <nomad/script/Callable.hpp>
#include <nomad/script/RuntimeValue.hpp>

#include <functional>

namespace nomad {

class NomadObject;
class VirtualMachine;

using NativeFunctionFn = std::function<void(VirtualMachine*)>;

class NativeFunction : public Function {
public:
    NativeFunction(
        CallableId id,
        NomadString name,
        NativeFunctionFn fn,
        std::vector<Parameter> parameters,
        const Type* returnType,
        NomadString doc,
        bool deferSignatureValidation = false,
        const Location& location = Location()
    );

    [[nodiscard]] const NativeFunction* asNativeFunction() const override { return this; }
    [[nodiscard]] const NativeFunctionFn& getFn() const;
    [[nodiscard]] bool hasImplementation() const noexcept;
    void setFn(NativeFunctionFn fn);
    [[nodiscard]] bool isSignatureResolved() const;
    [[nodiscard]] NomadString getReturnTypeName() const override;
    void resolveParameterType(NomadIndex index, const Type* type);
    void resolveReturnType(const Type* type);
    void completeSignatureResolution();

private:
    [[nodiscard]] bool isRegisteredType(const Type* type) const;

    NativeFunctionFn m_fn;
    bool m_signatureResolved;
};

class NativeMethod : public Method {
public:
    NativeMethod(
        CallableId id,
        NomadString name,
        const Type* classType,
        NativeFunctionFn fn,
        std::vector<Parameter> parameters,
        const Type* returnType,
        NomadString doc,
        const Location& location = Location()
    );

    [[nodiscard]] const NativeMethod* asNativeMethod() const override { return this; }
    [[nodiscard]] const NativeFunctionFn& getFn() const;
    [[nodiscard]] bool hasImplementation() const noexcept;
    void setFn(NativeFunctionFn fn);

private:
    NativeFunctionFn m_fn;
};

class NativeConstructor : public Constructor {
public:
    NativeConstructor(
        CallableId id,
        NomadString name,
        const Type* classType,
        const Type* createdType,
        NativeFunctionFn fn,
        std::vector<Parameter> parameters,
        NomadString doc,
        const Location& location = Location()
    );

    [[nodiscard]] const NativeConstructor* asNativeConstructor() const override { return this; }
    [[nodiscard]] const Type* getConstructedType() const override;
    [[nodiscard]] const NativeFunctionFn& getFn() const;
    [[nodiscard]] bool hasImplementation() const noexcept;
    void setFn(NativeFunctionFn fn);

private:
    NativeFunctionFn m_fn;
    const Type* m_createdType;
};

} // namespace nomad
