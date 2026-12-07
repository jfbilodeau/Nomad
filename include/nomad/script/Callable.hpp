// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/script/Documentation.hpp>

#include <optional>
#include <variant>
#include <vector>

namespace nomad {

DeclareId(CallableId);

enum class MemberVisibility;

class NativeConstructor;
class NativeFunction;
class NativeFunctionTemplate;
class NativeMethod;
class ScriptConstructor;
class ScriptCallableBase;
class ScriptFunction;
class ScriptMethod;
class Runtime;
class Type;
class Hub;
struct Location;

enum class CallerInformation {
    None = 1,
    FileName,
    LineNumber
};

struct Parameter {
    NomadString name;
    const Type* type;
    NomadDocField;
    CallerInformation callerInformation = CallerInformation::None;

    [[nodiscard]] NomadString getTypeName() const;
    [[nodiscard]] NomadString getSourceTypeName() const;
    // Signature-only width; delegate dispatch requires the expanded call-site arguments.
    [[nodiscard]] NomadIndex getStackValueCount() const;
};

Parameter defParameter(
    const NomadString& name,
    const Type* type,
    NomadDocArg,
    CallerInformation callerInformation = CallerInformation::None
);

struct TypeParameterIndex {
    NomadIndex index;

    [[nodiscard]] bool operator==(const TypeParameterIndex&) const = default;
};

struct TemplateParameter {
    NomadString name;
    std::variant<const Type*, TypeParameterIndex> type;
    NomadDocField;
};

struct CallStorageLayout {
    NomadIndex argumentSlotCount;
    std::optional<NomadIndex> receiverOffset;
    std::optional<NomadIndex> returnOffset;
    NomadIndex stackSlotCount;
};

TemplateParameter defTemplateParameter(
    const NomadString& name,
    std::variant<const Type*, TypeParameterIndex> type,
    NomadDocArg
);

enum class CallableType {
    Function = 1,
    Method,
    Constructor,
};

enum class CallableSource {
    Script = 1, // Compiled from Nomad source.
    Native,     // Implemented in C++ and registered by the host.
};

// Root of everything that can be called, whatever its kind or source. All callables share one ID space in `Runtime`'s
// catalog; ownership belongs to Runtime for free functions and to the class type for constructors and methods.
class Callable {
public:
    Callable(const Callable&) = delete;
    Callable& operator=(const Callable&) = delete;
    virtual ~Callable();

    [[nodiscard]] CallableId getId() const;
    [[nodiscard]] const NomadString& getShortName() const;
    [[nodiscard]] const NomadString& getQualifiedName() const;
    [[nodiscard]] const NomadString& getFullName() const;
    [[nodiscard]] const NomadString& getSourceIdentity() const;
    void setDeclarationSource(
        const NomadString& sourceName,
        const NomadString& sourceIdentity,
        const NomadString& qualifiedName = {}
    );
    [[nodiscard]] CallableType getType() const;
    [[nodiscard]] CallableSource getSource() const;
    [[nodiscard]] const std::vector<Parameter>& getParameters() const;
    [[nodiscard]] NomadIndex getParameterCount() const;
    [[nodiscard]] virtual NomadString getParameterTypeName(NomadIndex index) const;
    [[nodiscard]] NomadIndex getParameterOffset(NomadId parameterId) const;
    [[nodiscard]] NomadIndex getParameterStorageSize() const;
    // Compiler metadata only; explicit parameter layout excludes hidden storage pointers.
    [[nodiscard]] CallStorageLayout getCallStorageLayout() const;
    // Use resolved call-site widths for specialized arguments such as delegate dispatch.
    [[nodiscard]] CallStorageLayout getCallStorageLayout(NomadIndex argumentSlotCount) const;
    // The type of the value the callable yields; void when it yields nothing.
    [[nodiscard]] const Type* getReturnType() const;
    [[nodiscard]] virtual NomadString getReturnTypeName() const;
    // Method: the declaring type. Constructor: the declaring class, which may differ from the constructed type
    // for native factories (e.g. `Array` creating `Array1<int>`). Null for functions.
    [[nodiscard]] const Type* getClassType() const;
    // Null for functions and auto-static methods; declaring ownership is unchanged.
    [[nodiscard]] virtual const Type* getReceiverType() const;
    [[nodiscard]] const Hub* getDeclaringHub() const;
    void setDeclaringHub(const Hub* hub);
    [[nodiscard]] const NomadString& getDoc() const;
    [[nodiscard]] MemberVisibility getVisibility() const;
    void setVisibility(MemberVisibility visibility);
    [[nodiscard]] virtual ScriptCallableBase* asScriptCallable();
    [[nodiscard]] virtual const ScriptCallableBase* asScriptCallable() const;

protected:
    Callable(
        CallableId id,
        CallableType type,
        CallableSource source,
        NomadString name,
        std::vector<Parameter> parameters,
        const Type* returnType,
        const Type* classType,
        NomadString doc
    );

    void setReturnType(const Type* returnType);
    void setNativeSource(const Location& location);
    [[nodiscard]] std::vector<Parameter>& getEditableParameters();

private:
    void setQualifiedName(NomadString qualifiedName);

    const CallableId m_id;
    NomadString m_shortName;
    NomadString m_qualifiedName;
    NomadString m_fullName;
    NomadString m_sourceIdentity;
    CallableType m_type;
    CallableSource m_source;
    std::vector<Parameter> m_parameters;
    const Type* m_returnType;
    const Type* m_classType;
    NomadString m_doc;
    MemberVisibility m_visibility;
    const Hub* m_declaringHub = nullptr;
};

// A callable that does not need a receiver.
class Function : public Callable {
public:
    [[nodiscard]] virtual const NativeFunction* asNativeFunction() const;
    [[nodiscard]] virtual const NativeFunctionTemplate* asNativeFunctionTemplate() const;
    [[nodiscard]] virtual ScriptFunction* asScriptFunction();
    [[nodiscard]] virtual const ScriptFunction* asScriptFunction() const;

protected:
    Function(
        CallableId id,
        const CallableSource source,
        NomadString name,
        std::vector<Parameter> parameters,
        const Type* returnType,
        NomadString doc
    );
};

// A callable invoked on an object of `classType`.
class Method : public Callable {
public:
    [[nodiscard]] virtual const NativeMethod* asNativeMethod() const;
    [[nodiscard]] virtual const ScriptMethod* asScriptMethod() const;

protected:
    Method(
        CallableId id,
        const CallableSource source,
        NomadString name,
        const Type* classType,
        std::vector<Parameter> parameters,
        const Type* returnType,
        NomadString doc
    );
};

// Creates an object. The name is the one of the class being constructed.
class Constructor : public Callable {
public:
    // The type of a `new` expression; script constructor callables themselves return void.
    [[nodiscard]] virtual const Type* getConstructedType() const = 0;
    [[nodiscard]] virtual const NativeConstructor* asNativeConstructor() const;
    [[nodiscard]] virtual const ScriptConstructor* asScriptConstructor() const;

protected:
    Constructor(
        CallableId id,
        const CallableSource source,
        NomadString name,
        const Type* classType,
        std::vector<Parameter> parameters,
        const Type* createdType,
        NomadString doc
    );
};

} // nomad
