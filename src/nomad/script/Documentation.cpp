// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/Documentation.hpp>

#include <nomad/compiler/AccessPolicy.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/Parser.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/CompositeType.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>

#include <boost/json.hpp>

#include <algorithm>
#include <set>
#include <utility>

namespace nomad {

namespace {

NomadString getDocumentedTypeName(const Runtime*, const Type* type) {
    return type ? type->getSourceTypeName() : "unknown";
}

NomadString getCallableSignature(const Runtime* runtime, const Callable& callable) {
    auto signature = callable.getType() == CallableType::Constructor ?
        callable.getClassType()->getTypeName() : callable.getShortName();
    for (const auto& parameter : callable.getParameters()) {
        signature += " " + parameter.name + ":" + getDocumentedTypeName(runtime, parameter.type);
    }
    return signature;
}

void writeParameterDocumentation(std::ostream& out, const NomadString& documentation) {
    for (const auto character : documentation) {
        out << character;
        if (character == '\n') {
            out << "  ";
        }
    }
}

struct MemberDocumentationInfo {
    MemberReference id;
    MemberType memberType;
    const Type* classType;
    NomadString name;
    NomadString signature = {};
};

std::vector<MemberDocumentationInfo> getMemberDocumentation(const Runtime* runtime, const bool includeScript) {
    std::vector<MemberReference> memberIds;
    runtime->getNativeMembers(memberIds);

    std::vector<MemberDocumentationInfo> members;
    members.reserve(memberIds.size());

    for (const auto memberId : memberIds) {
        if (!canAccessMember(*runtime, memberId)) continue;
        switch (runtime->getMemberType(memberId)) {
        case MemberType::Property: {
            if (const auto info = runtime->getNativePropertyInfo(memberId)) {
                members.emplace_back(memberId, MemberType::Property, info->classType, info->name);
            }
            break;
        }

        case MemberType::Method: {
            const auto* method = runtime->getNativeMemberMethod(memberId);
            if (method != nullptr) {
                members.emplace_back(memberId, MemberType::Method, method->getClassType(), method->getShortName(),
                    getCallableSignature(runtime, *method));
            }
            break;
        }

        case MemberType::Unknown:
        case MemberType::Variable:
            break;
        }
    }

    {
        std::vector<const Type*> types;
        runtime->getTypes(types);
        for (const auto* type : types) {
            const auto* composite = type->asCompositeType();
            if (composite == nullptr || type->isInternal()) continue;
            for (const auto* variable : composite->getVariables()) {
                if (!includeScript || !canAccessMember(*runtime, variable->getId())) continue;
                members.emplace_back(variable->getId(), MemberType::Variable, type, variable->getName());
            }
            for (const auto* property : composite->getProperties()) {
                if (
                    property->asNativeProperty() != nullptr ||
                    (!includeScript &&
                        runtime->getNativeMethod(property->getGetterCallableId()) == nullptr &&
                        runtime->getNativeMethod(property->getSetterCallableId()) == nullptr) ||
                    !canAccessMember(*runtime, property->getId())
                ) {
                    continue;
                }

                members.emplace_back(
                    property->getId(), MemberType::Property,
                    type, property->getName()
                );
            }
            for (const auto* method : composite->getMethods()) {
                if (
                    !includeScript ||
                    method->asScriptMethod() == nullptr ||
                    method->getShortName().find('$') != NomadString::npos ||
                    !canAccessMember(*runtime, method->getId())
                ) {
                    continue;
                }

                members.emplace_back(method->getId(), MemberType::Method, type, method->getShortName(),
                    getCallableSignature(runtime, *method));
            }
        }
    }

    std::ranges::sort(members, [](const auto& left, const auto& right) {
        const auto leftType = left.classType->getTypeName();
        const auto rightType = right.classType->getTypeName();
        if (leftType != rightType) return leftType < rightType;
        return left.name == right.name ? left.signature < right.signature : left.name < right.name;
    });

    return members;
}

std::vector<NomadString> getNativeMemberNames(const Runtime* runtime) {
    std::vector<NomadString> names;

    for (const auto& member : getMemberDocumentation(runtime, false)) {
        if (std::ranges::find(names, member.name) == names.end()) {
            names.push_back(member.name);
        }
    }

    std::ranges::sort(names);
    return names;
}

NomadString escapeRegularExpression(const NomadString& text) {
    constexpr std::string_view specialCharacters = R"(\.^$|()[]{}*+?)";
    NomadString escaped;
    escaped.reserve(text.size() * 2);

    for (const auto character : text) {
        if (specialCharacters.find(character) != std::string_view::npos) {
            escaped += '\\';
        }
        escaped += character;
    }

    return escaped;
}

NomadString createWordPattern(const std::vector<NomadString>& words) {
    std::set<NomadString> uniqueWords(words.begin(), words.end());
    NomadString pattern = "\\b(?:";
    auto separator = "";

    for (const auto& word : uniqueWords) {
        pattern += separator;
        pattern += escapeRegularExpression(word);
        separator = "|";
    }

    pattern += ")\\b";
    return pattern;
}

boost::json::object createInclude(const NomadString& repositoryName) {
    boost::json::object include;
    include["include"] = "#" + repositoryName;
    return include;
}

boost::json::object createMatchPattern(const NomadString& scopeName, const NomadString& match) {
    boost::json::object pattern;
    pattern["name"] = scopeName;
    pattern["match"] = match;
    return pattern;
}

boost::json::object createPatternRepositoryEntry(boost::json::object pattern) {
    boost::json::array patterns;
    patterns.push_back(std::move(pattern));

    boost::json::object entry;
    entry["patterns"] = std::move(patterns);
    return entry;
}

} // namespace

void generateDocumentation(const Runtime* runtime, std::ostream& out) {
    out << "# Nomad Engine Reference" << std::endl;
    out << std::endl;
    out << "This reference describes registered script APIs."
        << std::endl;
    out << std::endl;

    std::vector<const Hub*> hubs;
    runtime->getHubs(hubs);
    std::erase_if(hubs, [runtime](const Hub* hub) {
        return !runtime->canAccessDeclaration(hub->getName());
    });
    std::ranges::sort(hubs, {}, &Hub::getName);
    if (!hubs.empty()) {
        out << "## Hubs" << std::endl << std::endl;
        for (const auto* hub : hubs) {
            out << "### `" << hub->getName() << "`" << std::endl << std::endl;
            if (!hub->getDocumentation().empty()) {
                out << hub->getDocumentation() << std::endl << std::endl;
            }
        }
    }

    out << "## Constants" << std::endl;

    struct constantInfo {
        NomadString name;
        const Type* type;
        RuntimeValue value;
        NomadString documentation;
    };

    std::vector<constantInfo> constants;
    std::vector<const EnumType*> enums;
    std::vector<const Type*> registeredTypes;
    runtime->getTypes(registeredTypes);
    for (const auto* type : registeredTypes) {
        if (
            type->asEnum() != nullptr &&
            !type->isInternal() &&
            runtime->getInaccessibleType(type) == nullptr
        ) {
            enums.push_back(type->asEnum());
        }
    }

    auto constantId = runtime->getFirstConstantId();

    while (constantId.isValid()) {
        auto name = runtime->getConstantName(constantId);
        if (!runtime->canAccessDeclaration(name)) {
            constantId = runtime->getNextConstantId(constantId);
            continue;
        }

        auto type = runtime->getConstantType(constantId);
        RuntimeValue value;
        runtime->getConstantValue(constantId, value);

        auto enumMember = false;
        if (const auto* enumType = type->asEnum()) {
            const auto prefix = enumType->getTypeName() + ".";
            auto memberValue = NomadInteger{0};
            enumMember = name.starts_with(prefix) && enumType->getValueByName(name.substr(prefix.size()), memberValue);
        }

        if (!enumMember) {
            constants.emplace_back(
                name,
                type,
                value,
                runtime->getConstantDocumentation(constantId)
            );
        }

        constantId = runtime->getNextConstantId(constantId);
    }

    std::ranges::sort(constants, [](const constantInfo& a, const constantInfo& b) {
        return a.name < b.name;
    });

    for (const auto& constant : constants) {
        NomadString constantTextValue;

        if (constant.type == runtime->getVoidType()) {
            constantTextValue = "";
        } else if (constant.type == runtime->getBooleanType()) {
            constantTextValue = constant.value.getBooleanValue() ? "true" : "false";
        } else if (constant.type == runtime->getIntegerType()) {
            constantTextValue = std::format("{0} ({0:#0x})", constant.value.getIntegerValue());
        } else if (constant.type == runtime->getFloatType()) {
            constantTextValue = std::format("{:}", constant.value.getFloatValue());
        } else if (constant.type == runtime->getStringType()) {
            NomadString text = constant.value.getStringValue();
            NomadString escaped;

            escaped.reserve(text.size());

            for (char ch : text) {
                switch (ch) {
                    case '\\': escaped += "\\\\"; break;
                    case '\n': escaped += "\\n"; break;
                    case '\t': escaped += "\\t"; break;
                    case '\r': escaped += "\\r"; break;
                    case '\"': escaped += "\\\""; break;
                    case '\b': escaped += "\\b"; break;
                    case '\f': escaped += "\\f"; break;
                    default: {
                        escaped += ch;
                    }
                }
            }
            constantTextValue = std::format("\"{}\"", escaped);
        } else if (constant.type == runtime->getFunctionType()) {
            constantTextValue = runtime->getScriptFunction(CallableId{constant.value.getIdValue()})->getQualifiedName();
        } else if (const auto* enumType = constant.type->asEnum()) {
            constantTextValue = enumType->toString(&constant.value);
        } else {
            constantTextValue = "<unknown_type>";
        }

        out
            << "* `"
            << constant.name
            << ":"
            << constant.type->getTypeName()
            << " = "
            << constantTextValue
            << "`"
            << std::endl;
        if (!constant.documentation.empty()) {
            out << std::endl << "  ";
            writeParameterDocumentation(out, constant.documentation);
            out << std::endl << std::endl;
        }
    }

    out << std::endl;

    std::ranges::sort(enums, {}, [](const EnumType* type) {
        return type->getTypeName();
    });

    out << "## Enums" << std::endl;

    for (const auto* enumType: enums) {
        out << std::endl;
        out << "### " << enumType->getTypeName() << std::endl;
        out << std::endl;
        if (!enumType->getDocumentation().empty()) {
            out << enumType->getDocumentation() << std::endl << std::endl;
        }

        for (NomadIndex index = 0; index < enumType->getValueCount(); ++index) {
            const auto& definition = enumType->getValue(index);
            out << "* `" << enumType->getTypeName() << "." << definition.name << "`" << std::endl;
            if (!definition.doc.empty()) {
                out << std::endl << "  ";
                writeParameterDocumentation(out, definition.doc);
                out << std::endl << std::endl;
            }
        }
    }

    out << std::endl;

    enum class VariableType {
        Context,
        Dynamic,
    };

    struct VariableInfo {
        NomadString name;
        const Type* type;
        VariableType variableType;
    };

    std::vector<VariableInfo> variables;

    auto variableContextId = runtime->getFirstVariableContextId();

    while (variableContextId.isValid()) {
        auto context = runtime->getVariableContext(variableContextId);

        auto variableId = context->getFirstVariableId();

        while (variableId.isValid()) {
            auto name = context->getVariableName(variableId);
            auto type = context->getVariableType(variableId);

            if (runtime->canAccessDeclaration(name)) {
                variables.emplace_back(name, type, VariableType::Context);
            }

            variableId = context->getNextVariableId(variableId);
        }

        variableContextId = runtime->getNextVariableContextId(variableContextId);
    }

    auto dynamicVariableId = runtime->getFirstDynamicVariableId();

    while (dynamicVariableId.isValid()) {
        auto name = runtime->getDynamicVariableName(dynamicVariableId);
        auto type = runtime->getDynamicVariableType(dynamicVariableId);

        variables.emplace_back(name, type, VariableType::Dynamic);

        dynamicVariableId = runtime->getNextDynamicVariableId(dynamicVariableId);
    }

    std::ranges::sort(variables, [](const VariableInfo& a, const VariableInfo& b) {
        return a.name < b.name;
    });

    out << "## Variables" << std::endl;

    for (auto& variable: variables) {
        const NomadString variableTypeText = (variable.variableType == VariableType::Context) ? "context" : "dynamic";

        out << "- `" << variable.name << ":" << variable.type->getTypeName() << "` (" << variableTypeText << ")" << std::endl;
    }

    out << std::endl;

    generateTypeDocumentation(runtime, out);

    generateMemberDocumentation(runtime, out);

    std::vector<const Property*> hubProperties;
    for (const auto* property : runtime->getTypeManager().getProperties()) {
        if (property->getDeclaringHub() != nullptr && runtime->canAccessHubProperty(property->getId(), {})) {
            hubProperties.push_back(property);
        }
    }

    if (!hubProperties.empty()) {
        out << "## Hub Properties" << std::endl << std::endl;
        std::ranges::sort(hubProperties, {}, &Property::getName);
        for (const auto* property : hubProperties) {
            const auto writable = property->hasSetterCallable() && runtime->canAccessHubProperty(property->getId(), {}, true);
            out << "### `" << property->getName() << "` (*" << (writable ? "read/write" : "read-only")
                << " property*)" << std::endl << std::endl;
            out << "`" << property->getName() << ":" << property->getValueType()->getTypeName() << "`"
                << std::endl << std::endl;
            if (!property->getDoc().empty()) {
                out << property->getDoc() << std::endl << std::endl;
            }
        }
    }

    out << "## Functions" << std::endl;

    enum class FunctionType {
        Native,
        Script,
    };

    struct FunctionInfo {
        NomadString name;
        FunctionType functionType;
        NomadString doc;
        std::vector<Parameter> parameters;
        const Type* returnType = nullptr;
        NomadString returnDoc = {};
        std::vector<NomadString> parameterTypeNames = {};
        NomadString returnTypeName = {};
    };

    std::vector<FunctionInfo> functions;

    auto nativeFunctionId = runtime->getFirstNativeFunctionId();

    while (nativeFunctionId.isValid()) {
        const auto* nativeFunction = runtime->getNativeFunction(nativeFunctionId);
        if (
            nativeFunction != nullptr &&
            runtime->getFunctionLookupKey(nativeFunctionId).find('$') == NomadString::npos
        ) {
            functions.emplace_back(
                nativeFunction->getQualifiedName(),
                FunctionType::Native,
                nativeFunction->getDoc(),
                nativeFunction->getParameters(),
                nativeFunction->getReturnType(),
                nativeFunction->getReturnDoc()
            );
        }

        nativeFunctionId = runtime->getNextNativeFunctionId(nativeFunctionId);
    }

    std::vector<const ScriptFunction*> scriptFunctions;
    for (const auto* function : runtime->getNativeFunctionTemplates()) {
        if (!runtime->canAccessDeclaration(runtime->getFunctionLookupKey(function->getId()))) {
            continue;
        }

        FunctionInfo information{
            function->getQualifiedName(), FunctionType::Native, function->getDoc(), function->getParameters()
        };
        for (auto index = NomadIndex{0}; index < function->getParameterCount(); ++index) {
            information.parameterTypeNames.push_back(function->getParameterTypeName(index));
        }

        information.returnTypeName = function->getReturnTypeName();
        information.returnDoc = function->getReturnDoc();
        functions.push_back(std::move(information));
    }

    runtime->getScriptFunctions(scriptFunctions);

    for (auto function: scriptFunctions) {
        if (function->isNested() || function->getQualifiedName().starts_with("$") ||
            runtime->isPropertyAccessor(function->getId()) ||
            !runtime->canAccessDeclaration(runtime->getFunctionLookupKey(function->getId()))) continue;
        functions.emplace_back(
            function->getQualifiedName(),
            FunctionType::Script,
            function->getDoc(),
            function->getParameters(),
            function->getReturnType(),
            function->getReturnDoc()
        );
    }

    std::ranges::sort(functions, [](const auto& a, const auto& b) {
        return a.name < b.name;
    });

    for (const auto& function: functions) {
        out << "### `" << function.name << "`";

        const auto functionTypeText =
            function.functionType == FunctionType::Native ? "Native" : "Script";

        out << " (*" << functionTypeText << "*)" << std::endl;

        out << std::endl;

        if (function.parameters.empty()) {
            out << "No parameters." << std::endl;
            out << std::endl;
        } else {
            out << "parameters:" << std::endl;
            out << std::endl;

            for (auto index = NomadIndex{0}; index < function.parameters.size(); ++index) {
                const auto& parameter = function.parameters[index];
                const auto parameterTypeName = function.parameterTypeNames.empty() ?
                    parameter.type->getSourceTypeName() : function.parameterTypeNames[index];

                out << "- `" << parameter.name << ":" << parameterTypeName << "`";

                if (parameter.doc.empty() == false) {
                    out << " - ";
                    writeParameterDocumentation(out, parameter.doc);
                }

                out << std::endl;
            }
        }

        out << std::endl;

        const auto returnTypeName = !function.returnTypeName.empty() ? function.returnTypeName :
            (function.returnType ? function.returnType->getSourceTypeName() : runtime->getVoidType()->getTypeName());

        out << "`returns " << returnTypeName << "`" << std::endl;

        out << std::endl;

        if (!function.returnDoc.empty()) {
            out << function.returnDoc << std::endl << std::endl;
        }

        if (function.doc.empty() == false) {
            out << function.doc << std::endl;
            out << std::endl;
        }
        out << "---" << std::endl;
    }

    out << std::endl;
    //
    // out << "## Instructions" << std::endl;
    //
    // for (auto& opCode: runtime->getInstructions()) {
    //     out << "`" << opCode.name << "`" << std::endl;
    //     out << opCode.doc << std::endl;
    //     out << std::endl;
    // }

    out.flush();
}

void generateTypeDocumentation(const Runtime* runtime, std::ostream& out) {
    std::vector<const Type*> types;
    runtime->getTypes(types);

    std::vector<const Constructor*> constructors;
    for (const auto* constructor : runtime->getConstructors()) {
        constructors.push_back(constructor);
    }
    std::set<const Type*> scriptTypes;
    std::vector<const ScriptCallableBase*> scriptCallables;
    runtime->getScriptCallables(scriptCallables);
    for (const auto* callable : scriptCallables) {
        if (callable->getClassType() != nullptr) {
            scriptTypes.insert(callable->getClassType());
        }
        if (const auto* constructor = runtime->getConstructor(callable->getId())) {
            constructors.push_back(constructor);
        }
    }
    std::ranges::sort(constructors, [runtime](const auto* left, const auto* right) {
        return getCallableSignature(runtime, *left) < getCallableSignature(runtime, *right);
    });
    std::erase_if(types, [&](const Type* type) {
        if (type->isInternal() || type->asEnum() != nullptr || runtime->getInaccessibleType(type) != nullptr) {
            return true;
        }

        if (!type->getDocumentation().empty() || scriptTypes.contains(type)) {
            return false;
        }

        return std::ranges::none_of(constructors, [type](const auto* constructor) {
            return constructor->getConstructedType() == type &&
                constructor->getVisibility() == MemberVisibility::Public &&
                (!constructor->getDoc().empty() || !constructor->getReturnDoc().empty() ||
                    std::ranges::any_of(constructor->getParameters(), [](const auto& parameter) {
                        return !parameter.doc.empty();
                    }));
        });
    });
    std::ranges::sort(types, {}, &Type::getTypeName);

    if (types.empty()) {
        return;
    }

    out << "## Types" << std::endl;

    for (const auto* type : types) {
        out << std::endl;
        out << "### `" << type->getTypeName() << "`" << std::endl;
        out << std::endl;
        if (!type->getDocumentation().empty()) out << type->getDocumentation() << std::endl;
        for (const auto* candidate : constructors) {
            const auto& constructor = *candidate;
            if (
                constructor.getConstructedType() != type ||
                constructor.getVisibility() != MemberVisibility::Public
            ) {
                continue;
            }

            out << std::endl << "Constructor: `new " << getCallableSignature(runtime, constructor);
            out << "` -> `" << type->getTypeName() << "`" << std::endl;
            if (!constructor.getDoc().empty()) {
                out << std::endl << constructor.getDoc() << std::endl;
            }

            for (const auto& parameter : constructor.getParameters()) {
                if (!parameter.doc.empty()) {
                    out << std::endl << "- `" << parameter.name << "` - ";
                    writeParameterDocumentation(out, parameter.doc);
                    out << std::endl;
                }
            }

            if (!constructor.getReturnDoc().empty()) {
                out << std::endl << constructor.getReturnDoc() << std::endl;
            }
        }
    }

    out << std::endl;
}

namespace {

void writeMemberDocumentation(const Runtime* runtime, const bool includeScript, std::ostream& out) {
    out << "## Object Members" << std::endl;
    out << std::endl;
    out << (includeScript ? "Fields, properties, and methods are available on class and struct instances." :
        "Properties and methods are available on class and struct instances.") << std::endl;

    const Type* currentType = nullptr;

    for (const auto& member : getMemberDocumentation(runtime, includeScript)) {
        if (member.classType != currentType) {
            currentType = member.classType;
            out << std::endl;
            out << "### `" << currentType->getTypeName() << "`" << std::endl;
            out << std::endl;
        }

        out << "#### `" << member.name << "`";

        if (member.memberType == MemberType::Variable) {
            const auto* variable = runtime->getVariable(std::get<MemberVariableId>(member.id));
            if (variable == nullptr) {
                throw NomadException("Registered variable is unavailable");
            }

            const auto writable = canAccessMember(*runtime, member.id, nullptr, true);
            out << " (*" << (writable ? "read/write" : "read-only") << " variable*)"
                << std::endl << std::endl;
            out << "`" << member.name << ":" << getDocumentedTypeName(runtime, variable->getValueType()) << "`"
                << std::endl << std::endl;
            if (!variable->getDoc().empty()) {
                out << variable->getDoc() << std::endl << std::endl;
            }
        } else if (member.memberType == MemberType::Property) {
            const auto* property = runtime->getProperty(std::get<PropertyId>(member.id));
            if (property == nullptr) {
                throw NomadException("Registered property is unavailable");
            }

            const auto native = property->asNativeProperty() != nullptr;
            NomadString access = "read/write";
            if (!native) {
                access = property->hasSetterMethod() && canAccessMember(*runtime, member.id, nullptr, true) ?
                    "read/write" : "read-only";
            }

            if (native) {
                const auto info = runtime->getNativePropertyInfo(member.id);
                if (!info) {
                    throw NomadException("Registered native property is unavailable");
                }
                const auto canRead = static_cast<bool>(info->getFn) || info->getterMethodId.isValid();
                const auto canWrite = (static_cast<bool>(info->setFn) || info->setterMethodId.isValid()) &&
                    canAccessMember(*runtime, member.id, nullptr, true);
                access = canRead ? (canWrite ? "read/write" : "read-only") : "write-only";
            }

            out << " (*" << access << (member.memberType == MemberType::Property ? " property*)" : " variable*)")
                << std::endl;
            out << std::endl;
            out << "`" << member.name << ":" << getDocumentedTypeName(runtime, property->getValueType()) << "`"
                << std::endl;
            out << std::endl;
            if (!property->getDoc().empty()) {
                out << property->getDoc() << std::endl;
                out << std::endl;
            }
        } else {
            const auto* method = runtime->getMethod(std::get<CallableId>(member.id));
            if (method == nullptr) {
                throw NomadException("Registered method is unavailable");
            }

            out << (method->getReceiverType() == nullptr ? " (*auto-static method*)" : " (*method*)") << std::endl;
            out << std::endl;
            if (method->getReceiverType() == nullptr) {
                out << "Callable through `" << method->getClassType()->getTypeName()
                    << "." << method->getShortName() << "` or an instance." << std::endl << std::endl;
            }

            if (method->asScriptMethod() != nullptr) {
                out << "`" << getCallableSignature(runtime, *method) << " -> "
                    << getDocumentedTypeName(runtime, method->getReturnType()) << "`" << std::endl;
                out << std::endl;
            }

            if (method->getParameters().empty()) {
                out << "No parameters." << std::endl;
            } else {
                out << "parameters:" << std::endl;
                out << std::endl;

                for (const auto& parameter : method->getParameters()) {
                    out << "- `" << parameter.name << ":" << getDocumentedTypeName(runtime, parameter.type) << "`";
                    if (!parameter.doc.empty()) {
                        out << " - ";
                        writeParameterDocumentation(out, parameter.doc);
                    }
                    out << std::endl;
                }
            }

            out << std::endl;
            out << "`returns " << getDocumentedTypeName(runtime, method->getReturnType()) << "`" << std::endl;
            out << std::endl;
            if (!method->getReturnDoc().empty()) {
                out << method->getReturnDoc() << std::endl << std::endl;
            }

            if (!method->getDoc().empty()) {
                out << method->getDoc() << std::endl;
                out << std::endl;
            }
        }

        out << "---" << std::endl;
    }

    for (const auto* info : runtime->getNativeIndexers()) {
        const auto& indexer = *info;
        out << std::endl;
        out << "### `" << indexer.classType->getTypeName() << "[";
        for (auto index = NomadIndex{0}; index < indexer.indexTypes.size(); ++index) {
            if (index != 0) {
                out << " ";
            }
            out << "index";
            if (indexer.indexTypes.size() != 1) {
                out << index + 1;
            }
        }
        out << "]`" << std::endl;
        const auto access = indexer.getFn ? (indexer.setFn ? "read/write" : "read-only") : "write-only";
        out << std::endl << "*" << access << " indexer*" << std::endl;
        out << std::endl;
        for (auto index = NomadIndex{0}; index < indexer.indexTypes.size(); ++index) {
            out << "- Index";
            if (indexer.indexTypes.size() != 1) {
                out << " " << index + 1;
            }
            out << ": `" << getDocumentedTypeName(runtime, indexer.indexTypes[index]) << "`" << std::endl;
        }
        out << "- Value: `" << getDocumentedTypeName(runtime, indexer.valueType) << "`" << std::endl;
        if (!indexer.doc.empty()) {
            out << std::endl << indexer.doc << std::endl;
        }
    }
    out << std::endl;
}

} // namespace

void generateMemberDocumentation(const Runtime* runtime, std::ostream& out) {
    writeMemberDocumentation(runtime, true, out);
}

void generateNativeMemberDocumentation(const Runtime* runtime, std::ostream& out) {
    writeMemberDocumentation(runtime, false, out);
}

void generateKeywords(Runtime* runtime, std::ostream& out) {
    out << "--- Keywords ---\n";

    std::vector<KeywordDefinition> keywords;

    runtime->getKeywords(keywords);

    for (const KeywordDefinition& keyword : keywords) {
        out << keyword.keyword << "\n";
    }

    out << "--- Statements --- \n";

    auto compiler = runtime->createCompiler();
    std::vector<NomadString> statements;
    compiler->getRegisteredStatements(statements);
    std::erase(statements, "foreign");

    for (auto& statement : statements) {
        out << statement << "\n";
    }

    out << "--- Native Functions ---\n";

    const auto nativeFunctions = runtime->getNativeFunctions();

    for (const auto* nativeFunction : nativeFunctions) {
        out << nativeFunction->getQualifiedName() << "\n";
    }

    for (const auto* function : runtime->getNativeFunctionTemplates()) {
        if (runtime->canAccessDeclaration(runtime->getFunctionLookupKey(function->getId()))) {
            out << function->getQualifiedName() << "\n";
        }
    }

    out << "--- NativeMembers ---\n";

    for (const auto& name : getNativeMemberNames(runtime)) {
        out << name << "\n";
    }
}

void generateTextMateGrammar(Runtime* runtime, std::ostream& out) {
    using boost::json::array;
    using boost::json::object;

    object root;
    root["$schema"] = "https://raw.githubusercontent.com/martinring/tmlanguage/master/tmlanguage.json";
    root["name"] = "Nomad";
    root["scopeName"] = "source.nomad";
    root["fileTypes"] = array({"nomad"});

    array rootPatterns;
    for (const auto& repositoryName : {
        "comments",
        "formatStrings",
        "strings",
        "numbers",
        "classes",
        "structs",
        "hubs",
        "blocks",
        "keywords",
        "literals",
        "functions",
        "nativeMembers",
        "types",
        "operators"
    }) {
        rootPatterns.push_back(createInclude(repositoryName));
    }
    root["patterns"] = std::move(rootPatterns);

    object repository;
    repository["comments"] = createPatternRepositoryEntry(
        createMatchPattern("comment.line.number-sign.nomad", "#.*$")
    );
    repository["operators"] = createPatternRepositoryEntry(
        createMatchPattern("punctuation.operator.nomad", "[+\\-*/%=&|<>!^$]+")
    );

    object formatString;
    formatString["name"] = "string.quoted.double.format.nomad";
    formatString["begin"] = "\\$\"";
    formatString["beginCaptures"] = object({{"0", object({{"name", "punctuation.definition.string.begin.nomad"}})}});
    formatString["end"] = "\"";
    formatString["endCaptures"] = object({{"0", object({{"name", "punctuation.definition.string.end.nomad"}})}});

    array interpolationPatterns;
    for (const auto& repositoryName : {
        "formatStrings", "strings", "keywords", "numbers", "functions", "nativeMembers", "literals",
        "types", "operators"
    }) {
        interpolationPatterns.push_back(createInclude(repositoryName));
    }

    object interpolation;
    interpolation["name"] = "meta.interpolation.nomad";
    interpolation["begin"] = "\\{";
    interpolation["beginCaptures"] = object({{"0", object({{"name", "punctuation.section.interpolation.begin.nomad"}})}});
    interpolation["end"] = "\\}";
    interpolation["endCaptures"] = object({{"0", object({{"name", "punctuation.section.interpolation.end.nomad"}})}});
    interpolation["patterns"] = std::move(interpolationPatterns);

    array formatStringPatterns;
    formatStringPatterns.push_back(
        createMatchPattern("constant.character.escape.nomad", R"(\\["\\nrt])")
    );
    formatStringPatterns.push_back(std::move(interpolation));
    formatString["patterns"] = std::move(formatStringPatterns);
    repository["formatStrings"] = createPatternRepositoryEntry(std::move(formatString));

    object string;
    string["name"] = "string.quoted.double.nomad";
    string["begin"] = "\"";
    string["end"] = "\"";
    string["patterns"] = array({
        createMatchPattern("constant.character.escape.nomad", "\\\\.")
    });
    repository["strings"] = createPatternRepositoryEntry(std::move(string));

    object numbers;
    numbers["patterns"] = array({
        createMatchPattern("constant.numeric.float.nomad", "\\b\\d+\\.\\d+\\b"),
        createMatchPattern("constant.numeric.integer.nomad", "\\b\\d+\\b")
    });
    repository["numbers"] = std::move(numbers);

    std::vector<NomadString> controlWords;
    std::vector<KeywordDefinition> keywords;
    runtime->getKeywords(keywords);
    controlWords.reserve(keywords.size());
    for (const auto& keyword : keywords) {
        controlWords.push_back(keyword.keyword);
    }

    auto compiler = runtime->createCompiler();
    std::vector<NomadString> statements;
    compiler->getRegisteredStatements(statements);
    controlWords.insert(controlWords.end(), statements.begin(), statements.end());
    controlWords.push_back("bind");
    controlWords.push_back("message");
    repository["keywords"] = createPatternRepositoryEntry(
        createMatchPattern("keyword.control.nomad", createWordPattern(controlWords))
    );

    const auto ordinaryPatterns = array({
        createInclude("comments"), createInclude("formatStrings"), createInclude("strings"),
        createInclude("numbers"), createInclude("delegates"),
        createInclude("foreignDeclarations"), createInclude("foreignProperties"),
        createInclude("blocks"), createInclude("keywords"),
        createInclude("literals"), createInclude("functions"), createInclude("nativeMembers"),
        createInclude("types"), createInclude("operators")
    });
    object block;
    block["begin"] = "^\\s*(?:if\\b(?![^#\\n]*\\b(?:break|continue)\\b)|while\\b|until\\b|do\\b|for\\b)|\\bfun\\b";
    block["beginCaptures"] = object({{"0", object({{"name", "keyword.control.nomad"}})}});
    block["end"] = "^\\s*end\\b";
    block["patterns"] = ordinaryPatterns;
    repository["blocks"] = createPatternRepositoryEntry(std::move(block));

    object delegate;
    delegate["begin"] = "^\\s*(?:(private)\\s+)?(delegate|message)\\s+([A-Za-z_][A-Za-z0-9_.]*)\\b";
    delegate["beginCaptures"] = object({
        {"1", object({{"name", "keyword.control.nomad"}})},
        {"2", object({{"name", "keyword.control.nomad"}})},
        {"3", object({{"name", "entity.name.type.nomad"}})}
    });
    delegate["end"] = "$";
    delegate["patterns"] = array({
        createInclude("comments"), createInclude("types"), createInclude("keywords")
    });
    repository["delegates"] = createPatternRepositoryEntry(std::move(delegate));

    object foreignDeclaration;
    foreignDeclaration["begin"] =
        "^\\s*(?:(private)\\s+)?(foreign)\\s+(?:(fun)\\s+([A-Za-z_][A-Za-z0-9_.]*)|(init)\\b)";
    foreignDeclaration["beginCaptures"] = object({
        {"1", object({{"name", "keyword.control.nomad"}})},
        {"2", object({{"name", "keyword.control.nomad"}})},
        {"3", object({{"name", "keyword.control.nomad"}})},
        {"4", object({{"name", "entity.name.function.nomad"}})},
        {"5", object({{"name", "keyword.control.nomad"}})}
    });
    foreignDeclaration["end"] = "$";
    foreignDeclaration["patterns"] = array({
        createInclude("comments"), createInclude("types"), createInclude("keywords")
    });
    repository["foreignDeclarations"] = createPatternRepositoryEntry(std::move(foreignDeclaration));

    object foreignProperty;
    foreignProperty["begin"] = "^\\s*(?:(private)\\s+)?(foreign)\\s+(prop)\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*:";
    foreignProperty["beginCaptures"] = object({
        {"1", object({{"name", "keyword.control.nomad"}})},
        {"2", object({{"name", "keyword.control.nomad"}})},
        {"3", object({{"name", "keyword.control.nomad"}})},
        {"4", object({{"name", "variable.other.property.nomad"}})}
    });
    foreignProperty["end"] = "$";
    object foreignSetter;
    foreignSetter["match"] = "\\b(?:(private)\\s+)?(set)\\b(?=\\s*(?:#|$))";
    foreignSetter["captures"] = object({
        {"1", object({{"name", "keyword.control.nomad"}})},
        {"2", object({{"name", "keyword.control.nomad"}})}
    });
    foreignProperty["patterns"] = array({
        createInclude("comments"), foreignSetter, createInclude("types"), createInclude("keywords")
    });
    repository["foreignProperties"] = createPatternRepositoryEntry(std::move(foreignProperty));

    object constructor;
    constructor["begin"] = "^\\s*(?:(private)\\s+)?(init)\\b";
    constructor["beginCaptures"] = object({
        {"1", object({{"name", "keyword.control.nomad"}})},
        {"2", object({{"name", "keyword.control.nomad"}})}
    });
    constructor["end"] = "^\\s*end\\b";
    constructor["patterns"] = ordinaryPatterns;
    repository["constructors"] = createPatternRepositoryEntry(std::move(constructor));

    object propertyDeclaration;
    propertyDeclaration["begin"] = "^\\s*(?:(private)\\s+)?(prop)\\s+([A-Za-z_][A-Za-z0-9_]*)\\b(?=\\s*(?:#|$))";
    propertyDeclaration["beginCaptures"] = object({
        {"1", object({{"name", "keyword.control.nomad"}})},
        {"2", object({{"name", "keyword.control.nomad"}})},
        {"3", object({{"name", "variable.other.property.nomad"}})}
    });
    propertyDeclaration["end"] = "^\\s*end\\b";
    auto propertyPatterns = array({
        createMatchPattern("keyword.control.nomad", "^\\s*(?:private\\s+)?set\\b(?=\\s*(?:#|$))")
    });
    for (const auto& pattern : ordinaryPatterns) {
        propertyPatterns.push_back(pattern);
    }

    propertyDeclaration["patterns"] = std::move(propertyPatterns);
    auto shortcutProperty = propertyDeclaration;
    shortcutProperty["begin"] =
        "^\\s*(?:(private)\\s+)?(prop)\\s+([A-Za-z_][A-Za-z0-9_]*)\\b(?=\\s+[^#\\s])";
    shortcutProperty["end"] = "^(?!\\s*(?:#|$|(?:private\\s+)?set\\b(?!\\s*=)))";
    auto shortcutPatterns = array({
        createMatchPattern("keyword.control.nomad", "^\\s*(?:private\\s+)?set\\b(?=\\s+[^#\\s=])")
    });
    for (const auto& pattern : ordinaryPatterns) {
        shortcutPatterns.push_back(pattern);
    }

    shortcutProperty["patterns"] = std::move(shortcutPatterns);
    repository["propertyShortcuts"] = createPatternRepositoryEntry(std::move(shortcutProperty));
    repository["properties"] = createPatternRepositoryEntry(std::move(propertyDeclaration));

    object classDeclaration;
    classDeclaration["begin"] = "^\\s*(?:(open|private|foreign)\\s+)?(class)\\s+([A-Za-z_][A-Za-z0-9_.]*)\\s*(?:#.*)?$";
    classDeclaration["beginCaptures"] = object({
        {"1", object({{"name", "keyword.control.nomad"}})},
        {"2", object({{"name", "keyword.control.nomad"}})},
        {"3", object({{"name", "entity.name.type.nomad"}})}
    });
    classDeclaration["end"] = "^\\s*end\\b";
    auto classPatterns = array({
        createInclude("constructors"), createInclude("properties"), createInclude("propertyShortcuts")
    });
    for (const auto& pattern : ordinaryPatterns) classPatterns.push_back(pattern);
    classDeclaration["patterns"] = std::move(classPatterns);
    auto structDeclaration = classDeclaration;
    structDeclaration["begin"] = "^\\s*(?:private\\s+)?(struct)\\s+([A-Za-z_][A-Za-z0-9_.]*)\\s*(?:#.*)?$";
    structDeclaration["beginCaptures"] = object({
        {"1", object({{"name", "keyword.control.nomad"}})},
        {"2", object({{"name", "entity.name.type.nomad"}})}
    });
    repository["classes"] = createPatternRepositoryEntry(std::move(classDeclaration));
    repository["structs"] = createPatternRepositoryEntry(std::move(structDeclaration));

    object hubDeclaration;
    hubDeclaration["begin"] = "^\\s*(?:(open)\\s+)?(hub)\\s+([A-Za-z_][A-Za-z0-9_.]*)\\s*(?:#.*)?$";
    hubDeclaration["beginCaptures"] = object({
        {"1", object({{"name", "keyword.control.nomad"}})},
        {"2", object({{"name", "keyword.control.nomad"}})},
        {"3", object({{"name", "entity.name.namespace.nomad"}})}
    });
    hubDeclaration["end"] = "^\\s*end\\b";
    auto hubPatterns = array({
        createInclude("classes"), createInclude("structs"), createInclude("hubs"),
        createInclude("properties"), createInclude("propertyShortcuts")
    });
    for (const auto& pattern : ordinaryPatterns) {
        hubPatterns.push_back(pattern);
    }

    hubDeclaration["patterns"] = std::move(hubPatterns);
    repository["hubs"] = createPatternRepositoryEntry(std::move(hubDeclaration));

    repository["literals"] = createPatternRepositoryEntry(
        createMatchPattern("constant.language.boolean.nomad", createWordPattern({"true", "false"}))
    );

    std::vector<NomadString> functionNames;
    const auto nativeFunctions = runtime->getNativeFunctions();
    functionNames.reserve(nativeFunctions.size());
    for (const auto* nativeFunction : nativeFunctions) {
        functionNames.push_back(nativeFunction->getQualifiedName());
    }

    for (const auto* function : runtime->getNativeFunctionTemplates()) {
        if (runtime->canAccessDeclaration(runtime->getFunctionLookupKey(function->getId()))) {
            functionNames.push_back(function->getQualifiedName());
        }
    }

    std::vector<const ScriptFunction*> scriptFunctions;
    std::as_const(*runtime).getScriptFunctions(scriptFunctions);
    for (const auto* function : scriptFunctions) {
        if (
            !function->isNested() &&
            !function->getQualifiedName().starts_with('$') &&
            !runtime->isPropertyAccessor(function->getId()) &&
            runtime->canAccessDeclaration(runtime->getFunctionLookupKey(function->getId()))
        ) {
            functionNames.push_back(function->getQualifiedName());
        }
    }

    repository["functions"] = createPatternRepositoryEntry(
        createMatchPattern("support.function.nomad", createWordPattern(functionNames))
    );

    repository["nativeMembers"] = createPatternRepositoryEntry(
        createMatchPattern(
            "support.function.member.nomad",
            "(?<=\\.)" + createWordPattern(getNativeMemberNames(runtime))
        )
    );

    std::vector<const Type*> types;
    runtime->getTypes(types);

    std::vector<NomadString> typeNames;
    typeNames.reserve(types.size());
    for (const auto* type : types) {
        if (!type->isInternal() && runtime->getInaccessibleType(type) == nullptr) {
            typeNames.push_back(type->getSourceTypeName());
            typeNames.push_back(type->getTypeName());
        }
    }

    repository["types"] = {{"patterns", boost::json::array{
        createMatchPattern("storage.type.nomad", createWordPattern(typeNames)),
        createMatchPattern("storage.type.array.nomad", R"(\[(?:\s*\*(?:\s+\*){0,2})?\s*\])")
    }}};

    root["repository"] = std::move(repository);
    root["foldingStartMarker"] = "\\b(class|struct|fun|hub|if|else|enum|prop)\\b|^\\s*init\\b";
    root["foldingStopMarker"] = "\\bend\\b";
    out << boost::json::serialize(root) << std::endl;
}

} // namespace nomad
