// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/HubAdapter.hpp>
#include <nomad/modules/ScriptClassBinding.hpp>

#include <optional>

namespace nomad {

struct BindingCallable {
    NomadString name;
    std::vector<BindingField> parameters;
    NomadString returnType;
    bool receiverless = false;
    NomadString declarationName{};
};

struct BindingWrapperType {
    NomadString name;
    BindingTypeKind kind;
    std::vector<BindingField> fields;
    std::vector<BindingProperty> properties;
    std::vector<BindingCallable> methods;
    std::vector<std::vector<BindingField>> constructors;
    std::vector<BindingProperty> foreignProperties{};
    std::vector<BindingCallable> foreignMethods{};
    std::vector<std::vector<BindingField>> foreignConstructors{};
    std::optional<BindingStructLayout> layout{};
    std::vector<NomadIndex> referenceSlots{};
    bool nativeBacked = false;
    bool declaresNativeType = false;
};

struct BindingWrapperHub {
    NomadString name;
    std::vector<BindingField> variables;
    std::vector<BindingField> constants;
    std::vector<BindingProperty> properties;
    std::vector<BindingCallable> functions;
    std::vector<BindingProperty> foreignProperties{};
    std::vector<BindingCallable> foreignFunctions{};
    std::vector<BindingFunctionTemplate> foreignFunctionTemplates{};
};

struct BindingDelegate {
    NomadString name;
    std::vector<BindingField> parameters;
    NomadString returnType;
    NomadString receiverType{};
};

struct BindingSourceFile {
    NomadString path;
    NomadString checksum;
};

struct BindingArray {
    NomadString name;
    NomadString elementType;
};

struct BindingModel {
    NomadString module;
    std::vector<BindingEnum> enums;
    std::vector<BindingClass> classes;
    std::vector<BindingWrapperType> types{};
    std::vector<BindingWrapperHub> hubs{};
    std::vector<BindingDelegate> delegates{};
    NomadString sourceDirectory{};
    std::vector<BindingSourceFile> sourceFiles{};
    std::vector<BindingArray> arrays{};
};

struct BindingOutput {
    NomadPath path;
    NomadString content;
};

struct BindingGenerationOptions {
    NomadPath moduleDirectory;
    std::optional<NomadPath> outputDirectory;
    std::optional<NomadPath> sdkDirectory;
    bool check = false;
};

struct BindingGenerationResult {
    bool fresh = true;
    std::vector<NomadPath> changedFiles;
};

[[nodiscard]] BindingModel analyzeModuleBindings(const BindingGenerationOptions& options);
[[nodiscard]] std::vector<BindingOutput> renderModuleBindings(const BindingModel& model);
[[nodiscard]] BindingGenerationResult generateModuleBindings(const BindingGenerationOptions& options);

} // namespace nomad
