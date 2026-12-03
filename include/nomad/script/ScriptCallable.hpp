// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/ScriptCallableBase.hpp>

#include <concepts>
#include <utility>
#include <vector>

namespace nomad {

template<class Base>
    requires (std::same_as<Base, Function> || std::same_as<Base, Method> || std::same_as<Base, Constructor>)
class ScriptCallable : public Base, public ScriptCallableBase {
public:
    [[nodiscard]] CallableId getId() const override { return Base::getId(); }
    [[nodiscard]] const NomadString& getName() const override { return Base::getName(); }
    [[nodiscard]] const NomadString& getShortName() const override { return Base::getShortName(); }
    [[nodiscard]] const NomadString& getQualifiedName() const override { return Base::getQualifiedName(); }
    [[nodiscard]] const NomadString& getFullName() const override { return Base::getFullName(); }
    [[nodiscard]] const NomadString& getSourceIdentity() const override { return Base::getSourceIdentity(); }
    void setDeclarationSource(
        const NomadString& sourceName,
        const NomadString& sourceIdentity,
        const NomadString& qualifiedName = {}
    ) override {
        Base::setDeclarationSource(sourceName, sourceIdentity, qualifiedName);
    }

    [[nodiscard]] const std::vector<Parameter>& getParameters() const override { return Base::getParameters(); }
    [[nodiscard]] NomadIndex getParameterCount() const override { return Base::getParameterCount(); }
    [[nodiscard]] NomadIndex getParameterOffset(const NomadId parameterId) const override {
        return Base::getParameterOffset(parameterId);
    }
    [[nodiscard]] NomadIndex getParameterStorageSize() const override { return Base::getParameterStorageSize(); }
    [[nodiscard]] CallStorageLayout getCallStorageLayout() const override { return Base::getCallStorageLayout(); }
    [[nodiscard]] CallStorageLayout getCallStorageLayout(const NomadIndex argumentSlotCount) const override {
        return Base::getCallStorageLayout(argumentSlotCount);
    }
    [[nodiscard]] const Type* getReturnType() const override { return Base::getReturnType(); }
    [[nodiscard]] const Type* getClassType() const override { return Base::getClassType(); }
    [[nodiscard]] const Type* getReceiverType() const override { return Base::getReceiverType(); }
    [[nodiscard]] MemberVisibility getVisibility() const override { return Base::getVisibility(); }
    void setVisibility(const MemberVisibility visibility) override { Base::setVisibility(visibility); }
    void setReturnType(const Type* returnType) override { Base::setReturnType(returnType); }
    [[nodiscard]] ScriptCallableBase* asScriptCallable() override { return this; }
    [[nodiscard]] const ScriptCallableBase* asScriptCallable() const override { return this; }

protected:
    template<class... Arguments>
    ScriptCallable(
        const CallableId id,
        NomadString path,
        NomadString source,
        Arguments&&... arguments
    ):
        Base(id, CallableSource::Script, std::forward<Arguments>(arguments)...),
        ScriptCallableBase(std::move(path), std::move(source))
    {
        Base::setDeclarationSource(ScriptCallableBase::getPath(), ScriptCallableBase::getPath());
    }

    [[nodiscard]] std::vector<Parameter>& getEditableParameters() override {
        return Base::getEditableParameters();
    }
};

class ScriptFunction : public ScriptCallable<Function> {
public:
    ScriptFunction(
        const CallableId id,
        NomadString name,
        NomadString path,
        NomadString source
    ):
        ScriptCallable(
            id,
            std::move(path),
            std::move(source),
            std::move(name),
            std::vector<Parameter>{},
            nullptr,
            NomadString{}
        )
    {
    }

    [[nodiscard]] ScriptFunction* asScriptFunction() override { return this; }
    [[nodiscard]] const ScriptFunction* asScriptFunction() const override { return this; }
};

class ScriptMethod final : public ScriptCallable<Method> {
public:
    ScriptMethod(
        CallableId id,
        NomadString name,
        const Type* classType,
        std::vector<Parameter> parameters,
        const Type* returnType,
        NomadString path,
        NomadString source
    );

    [[nodiscard]] const ScriptMethod* asScriptMethod() const override;
    [[nodiscard]] const Type* getReceiverType() const override;
    // Set during compilation; receiver requirements must match the emitted body.
    void setReceiverRequired(bool receiverRequired);

private:
    bool m_receiverRequired = true;
};

class ScriptConstructor final : public ScriptCallable<Constructor> {
public:
    ScriptConstructor(
        CallableId id,
        const Type* classType,
        std::vector<Parameter> parameters,
        NomadString path,
        NomadString source
    );

    [[nodiscard]] const ScriptConstructor* asScriptConstructor() const override;
    [[nodiscard]] const Type* getConstructedType() const override;
};

} // namespace nomad
