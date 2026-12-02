// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/modules/BindingWrapperGenerator.hpp>

#include <nomad/script/BaseTypes.hpp>

#include <algorithm>
#include <map>
#include <sstream>

namespace nomad::binding {

namespace {

const BindingEnum* findEnum(const BindingModel& model, const NomadString& name) {
    const auto found = std::ranges::find(model.enums, name, &BindingEnum::name);

    return found != model.enums.end() ? &*found : nullptr;
}

bool isConfiguration(const BindingModel& model, const NomadString& name) {
    return std::ranges::find(model.classes, name, &BindingClass::name) != model.classes.end();
}

const BindingWrapperType* findWrapperType(const BindingModel& model, const NomadString& name) {
    const auto found = std::ranges::find(model.types, name, &BindingWrapperType::name);

    return found != model.types.end() ? &*found : nullptr;
}

const BindingDelegate* findDelegate(const BindingModel& model, const NomadString& name) {
    const auto found = std::ranges::find(model.delegates, name, &BindingDelegate::name);

    return found != model.delegates.end() ? &*found : nullptr;
}

NomadString scopeName(const BindingModel& model) {
    return "nomad::generated::" + identifier(model.module, '-');
}

NomadString valueCppType(const BindingModel& model, const NomadString& name) {
    if (isPrimitive(name) || name == VOID_TYPE_NAME) {
        return cppType(name);
    }

    return "::" + scopeName(model) + "::" + typeIdentifier(name);
}

NomadString parameterCppType(const BindingModel& model, const NomadString& name) {
    const auto type = valueCppType(model, name);
    if (name == STRING_TYPE_NAME || (!isPrimitive(name) && findEnum(model, name) == nullptr)) {
        return "const " + type + "&";
    }

    return type;
}

NomadString parameterName(const BindingField& parameter) {
    return identifier(parameter.name, '.') + "Argument";
}

void requireValueType(const BindingModel& model, const NomadString& name, const bool allowVoid = false) {
    if (
        isPrimitive(name) ||
        (allowVoid && name == VOID_TYPE_NAME) ||
        findEnum(model, name) != nullptr ||
        isConfiguration(model, name) ||
        findDelegate(model, name) != nullptr ||
        findWrapperType(model, name) != nullptr
    ) {
        return;
    }

    generatorError("unsupported wrapper value type '" + name + "'");
}

struct CppMembers {
    std::set<NomadString> names;
    std::map<NomadString, NomadString> overloads;
    std::set<NomadString> signatures;
};

CppMembers reservedMembers(const NomadString& name) {
    return {{
        name, "bind", "create", "typeReference", "getAdapter", "getInterpreter",
        "getVariableValue", "setVariableValue", "getPropertyValue", "setPropertyValue",
        "getConstantValue", "callMethod", "callFunction", "m_bindings"
    }, {}, {}};
}

void addAccessor(
    const BindingModel& model,
    CppMembers& members,
    const std::set<NomadString>& typeNames,
    const NomadString& owner,
    const NomadString& member,
    const NomadString& type,
    const bool readable,
    const bool writable
) {
    requireValueType(model, type);
    const auto suffix = accessorSuffix(member);
    const auto add = [&](const NomadString& name) {
        if (!members.names.insert(name).second || typeNames.contains(name)) {
            generatorError("C++ accessor name collision in '" + owner + "." + member + "'");
        }
    };
    if (readable) {
        add("get" + suffix);
        if (findEnum(model, type) != nullptr) {
            add("get" + suffix + "AsInteger");
        }
    }
    if (writable) {
        add("set" + suffix);
    }
}

void addCallable(
    const BindingModel& model,
    CppMembers& members,
    const std::set<NomadString>& typeNames,
    const NomadString& owner,
    const BindingCallable& function
) {
    const auto name = identifier(function.name, '.');
    const auto previous = members.overloads.find(name);
    const auto overloaded = previous != members.overloads.end();
    if ((!overloaded && !members.names.insert(name).second) || typeNames.contains(name)) {
        generatorError("C++ method name collision in '" + owner + "." + function.name + "'");
    }
    if (overloaded && previous->second != function.name) {
        generatorError("C++ flattened method name collision in '" + owner + "." + function.name + "'");
    }
    members.overloads.emplace(name, function.name);
    requireValueType(model, function.returnType, true);
    std::set<NomadString> parameters;
    auto signature = name + "(";
    for (const auto& parameter : function.parameters) {
        requireValueType(model, parameter.type);
        signature += parameter.type + ",";
        if (!parameters.insert(parameterName(parameter)).second) {
            generatorError("C++ parameter name collision in '" + owner + "." + function.name + "'");
        }
    }
    if (!members.signatures.insert(signature + ")").second) {
        generatorError("C++ overload signature collision in '" + owner + "." + function.name + "'");
    }
}

using CppParameters = std::vector<std::pair<NomadString, NomadString>>;

CppParameters valueParameters(const BindingModel& model, const std::vector<BindingField>& parameters) {
    CppParameters result;
    for (const auto& parameter : parameters) {
        result.emplace_back(parameterCppType(model, parameter.type), parameterName(parameter));
    }

    return result;
}

CppParameters bindingParameters() {
    return {
        {"nomad::ScriptBindings&", "bindings"},
        {"const nomad::Interpreter&", "interpreter"}
    };
}

void writeSignature(
    std::ostream& output,
    const NomadString& prefix,
    const NomadString& name,
    const CppParameters& parameters,
    const NomadString& suffix,
    const NomadIndex indentation = 0
) {
    const auto indent = NomadString(indentation, ' ');
    if (parameters.empty()) {
        output << indent << prefix << name << "()" << suffix;

        return;
    }

    output << indent << prefix << name << "(\n";
    for (auto index = std::size_t{0}; index < parameters.size(); ++index) {
        output << indent << "    " << parameters[index].first << " " << parameters[index].second;
        output << (index + 1 < parameters.size() ? ",\n" : "\n");
    }
    output << indent << ")" << suffix;
}

void writeTypeNames(std::ostream& output, const std::vector<BindingField>& parameters) {
    output << "{";
    for (auto index = std::size_t{0}; index < parameters.size(); ++index) {
        output << "\"" << parameters[index].type << "\"";
        if (index + 1 < parameters.size()) {
            output << ", ";
        }
    }
    output << "}";
}

void writeFields(std::ostream& output, const std::vector<BindingField>& fields) {
    output << "        {\n";
    for (const auto& field : fields) {
        output << "            {\"" << field.name << "\", \"" << field.type << "\"},\n";
    }
    output << "        },\n";
}

void writeProperties(std::ostream& output, const std::vector<BindingProperty>& properties) {
    output << "        {\n";
    for (const auto& property : properties) {
        output << "            {\"" << property.name << "\", \"" << property.type << "\", "
            << (property.readable ? "true" : "false") << ", "
            << (property.writable ? "true" : "false") << "},\n";
    }
    output << "        },\n";
}

void writeCallables(std::ostream& output, const std::vector<BindingCallable>& functions) {
    output << "        {\n";
    for (const auto& function : functions) {
        output << "            {\"" << function.name << "\", ";
        writeTypeNames(output, function.parameters);
        output << ", \"" << function.returnType << "\"},\n";
    }
    output << "        },\n";
}

void writeEnumContracts(
    std::ostream& output,
    const BindingModel& model,
    const std::vector<NomadString>& types
) {
    std::set<NomadString> used(types.begin(), types.end());
    output << "        {\n";
    for (const auto& enumeration : model.enums) {
        if (!used.contains(enumeration.name)) {
            continue;
        }
        output << "            {\"" << enumeration.name << "\", {";
        for (const auto& value : enumeration.values) {
            output << "{\"" << value.name << "\", " << integerLiteral(value.value) << "}, ";
        }
        output << "}},\n";
    }
    output << "        }\n";
}

void appendValueNames(std::vector<NomadString>& types, const auto& values) {
    for (const auto& value : values) {
        types.push_back(value.type);
    }
}

void appendCallableNames(std::vector<NomadString>& types, const std::vector<BindingCallable>& functions) {
    for (const auto& function : functions) {
        appendValueNames(types, function.parameters);
        types.push_back(function.returnType);
    }
}

void writeTypeContract(
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadString& contractName,
    std::ostream& source
) {
    source << "namespace {\n\nconst nomad::BindingType& " << contractName << "() {\n"
        "    static const nomad::BindingType contract{\n"
        "        \"" << type.name << "\",\n"
        "        nomad::BindingTypeKind::" << (type.kind == BindingTypeKind::Struct ? "Struct" : "Class") << ",\n";
    writeFields(source, type.fields);
    writeProperties(source, type.properties);
    writeCallables(source, type.methods);
    source << "        {\n";
    for (const auto& constructor : type.constructors) {
        source << "            ";
        writeTypeNames(source, constructor);
        source << ",\n";
    }
    source << "        },\n";
    std::vector<NomadString> used;
    appendValueNames(used, type.fields);
    appendValueNames(used, type.properties);
    appendCallableNames(used, type.methods);
    for (const auto& constructor : type.constructors) {
        appendValueNames(used, constructor);
    }
    writeEnumContracts(source, model, used);
    source << "    };\n\n    return contract;\n}\n\n} // namespace\n\n";
}

void writeHubContract(
    const BindingModel& model,
    const BindingWrapperHub& hub,
    const NomadString& contractName,
    std::ostream& source
) {
    source << "namespace {\n\nconst nomad::BindingHub& " << contractName << "() {\n"
        "    static const nomad::BindingHub contract{\n        \"" << hub.name << "\",\n";
    writeFields(source, hub.variables);
    writeFields(source, hub.constants);
    writeProperties(source, hub.properties);
    writeCallables(source, hub.functions);
    std::vector<NomadString> used;
    appendValueNames(used, hub.variables);
    appendValueNames(used, hub.constants);
    appendValueNames(used, hub.properties);
    appendCallableNames(used, hub.functions);
    writeEnumContracts(source, model, used);
    source << "    };\n\n    return contract;\n}\n\n} // namespace\n\n";
}

NomadString makeArgument(
    const BindingModel& model,
    const BindingField& parameter,
    const NomadString& valueType
) {
    const auto name = parameterName(parameter);
    if (parameter.type == STRING_TYPE_NAME) {
        return "nomad::makeBindingStringValue(*" + valueType + ", " + name + ")";
    }
    if (findEnum(model, parameter.type) != nullptr) {
        return "nomad::InterpreterValue(" + valueType + ", nomad::RuntimeValue{static_cast<nomad::NomadInteger>(" +
            name + ")})";
    }
    if (isPrimitive(parameter.type)) {
        return "nomad::InterpreterValue(" + valueType + ", nomad::RuntimeValue{" + name + "})";
    }
    if (isConfiguration(model, parameter.type)) {
        return "nomad::InterpreterValue(&" + name +
            ".nomad::ScriptBindingObject::getBinding().getType(), " + name + "Value)";
    }
    if (findDelegate(model, parameter.type) != nullptr) {
        return name + ".nomad::CallbackTypeWrapper::getValue()";
    }

    const auto* wrapper = findWrapperType(model, parameter.type);
    const auto base = wrapper->kind == BindingTypeKind::Struct ? "StructTypeWrapper" : "ObjectTypeWrapper";

    return name + ".nomad::" + base + "::getValue()";
}

void writeObjectArgument(
    std::ostream& source,
    const BindingModel& model,
    const BindingField& parameter
) {
    if (!isConfiguration(model, parameter.type)) {
        return;
    }

    const auto name = parameterName(parameter);
    source << "    nomad::RuntimeValue " << name << "Value;\n"
        "    " << name << "Value.setObjectValue(" << name << ".nomad::ScriptBindingObject::getObject());\n\n";
}

void writeArguments(
    std::ostream& source,
    const BindingModel& model,
    const std::vector<BindingField>& parameters,
    const NomadString& callable,
    const NomadIndex parameterOffset = 0
) {
    if (std::ranges::any_of(parameters, [&](const BindingField& parameter) {
        return isPrimitive(parameter.type) || findEnum(model, parameter.type) != nullptr;
    })) {
        source << "    const auto* callable = " << callable << ";\n";
    }

    for (const auto& parameter : parameters) {
        writeObjectArgument(source, model, parameter);
    }

    source << "    const std::array<nomad::InterpreterValue, " << parameters.size() << "> arguments{\n";
    for (auto index = std::size_t{0}; index < parameters.size(); ++index) {
        source << "        " << makeArgument(model, parameters[index],
            "callable->getParameters()[" + std::to_string(index + parameterOffset) + "].type");
        source << (index + 1 < parameters.size() ? ",\n" : "\n");
    }
    source << "    };\n";
}

NomadString convertedResult(
    const BindingModel& model,
    const NomadString& type,
    const NomadString& value,
    const NomadString& bindings,
    const NomadString& interpreter,
    const NomadIndex indentation = 4
) {
    if (type == BOOLEAN_TYPE_NAME) {
        return value + ".getValue().getBooleanValue()";
    }
    if (type == INTEGER_TYPE_NAME) {
        return value + ".getValue().getIntegerValue()";
    }
    if (type == FLOAT_TYPE_NAME) {
        return value + ".getValue().getFloatValue()";
    }
    if (type == STRING_TYPE_NAME) {
        return value + ".getValue().getStringObject()->getString()";
    }
    if (findEnum(model, type) != nullptr) {
        return "::" + scopeName(model) + "::" + typeIdentifier(type) +
            "FromInteger(" + value + ".getValue().getIntegerValue())";
    }
    const auto cpp = valueCppType(model, type);
    const auto indent = NomadString(indentation, ' ');
    const auto argumentIndent = indent + "    ";
    if (isConfiguration(model, type)) {
        return cpp + "(\n" + argumentIndent + bindings + ",\n" + argumentIndent +
            value + ".getValue().getObjectValue()\n" + indent + ")";
    }
    if (findDelegate(model, type) != nullptr) {
        return cpp + "(\n" + argumentIndent + bindings + ",\n" +
            argumentIndent + value + "\n" + indent + ")";
    }

    if (findWrapperType(model, type)->kind == BindingTypeKind::Struct) {
        return cpp + "(\n" + argumentIndent + bindings + ",\n" + argumentIndent + interpreter +
            ",\n" + argumentIndent + value + "\n" + indent + ")";
    }

    return cpp + "(\n" + argumentIndent + bindings + ",\n" + argumentIndent + interpreter + ",\n" + argumentIndent +
        value + ".getValue().getObjectValue()\n" + indent + ")";
}

void writeAccessor(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const NomadString& owner,
    const NomadString& base,
    const NomadString& member,
    const NomadString& type,
    const NomadString& category,
    const NomadIndex slot,
    const bool readable,
    const bool writable
) {
    const auto suffix = accessorSuffix(member);
    const auto getter = "get" + suffix;
    const auto setter = "set" + suffix;
    const auto cpp = valueCppType(model, type);
    const auto position = std::to_string(slot);
    const auto fastFloat = base == "StructTypeWrapper" && category == "Variable" && type == FLOAT_TYPE_NAME;
    if (readable) {
        writeSignature(header, "[[nodiscard]] " + cpp + " ", getter, {}, " const;\n", 4);
        writeSignature(source, cpp + " ", owner + "::" + getter, {}, " const {\n");
        if (fastFloat) {
            source << "    return nomad::StructTypeWrapper::getFloat(" << position << ");\n";
        } else {
            source << "    const auto value = nomad::" << base << "::get" << category << "Value(" << position << ");\n"
                "\n    return " << convertedResult(model, type, "value", "*m_bindings", "getInterpreter()") << ";\n";
        }
        source << "}\n\n";
        if (findEnum(model, type) != nullptr) {
            writeSignature(header, "[[nodiscard]] nomad::NomadInteger ", getter + "AsInteger", {}, " const;\n", 4);
            writeSignature(source, "nomad::NomadInteger ", owner + "::" + getter + "AsInteger", {}, " const {\n");
            source << "    return nomad::" << base << "::get" << category << "Value(" << position
                << ").getValue().getIntegerValue();\n}\n\n";
        }
    }
    if (writable) {
        const BindingField parameter{"value", type};
        const CppParameters parameters{{parameterCppType(model, type), "valueArgument"}};
        writeSignature(header, "void ", setter, parameters, ";\n", 4);
        writeSignature(source, "void ", owner + "::" + setter, parameters, " {\n");
        if (fastFloat) {
            source << "    nomad::StructTypeWrapper::setFloat(" << position << ", valueArgument);\n";
        } else {
            const auto valueType = "getAdapter().get" + category + "Binding(" + position + ").valueType";
            writeObjectArgument(source, model, parameter);
            source << "    nomad::" << base << "::set" << category << "Value(\n        " << position << ",\n        "
                << makeArgument(model, parameter, valueType) << "\n    );\n";
        }
        source << "}\n\n";
        if (findEnum(model, type) != nullptr) {
            const CppParameters integerParameters{{"nomad::NomadInteger", "valueArgument"}};
            writeSignature(header, "void ", setter, integerParameters, ";\n", 4);
            writeSignature(source, "void ", owner + "::" + setter, integerParameters, " {\n");
            source << "    " << setter << "(::" << scopeName(model) << "::" << typeIdentifier(type)
                << "FromInteger(valueArgument));\n}\n\n";
        }
    }
}

void writeMethod(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const NomadString& owner,
    const NomadString& base,
    const BindingCallable& function,
    const NomadIndex slot,
    const bool hub
) {
    const auto name = identifier(function.name, '.');
    const auto cpp = valueCppType(model, function.returnType);
    const auto isStatic = !hub && function.receiverless;
    const auto returnsValue = function.returnType != VOID_TYPE_NAME;
    auto parameters = isStatic ? bindingParameters() : CppParameters{};
    const auto values = valueParameters(model, function.parameters);
    parameters.insert(parameters.end(), values.begin(), values.end());
    const auto qualifier = NomadString(hub ? " const" : "");
    writeSignature(header, (returnsValue ? "[[nodiscard]] " : "") + NomadString(isStatic ? "static " : "") +
        cpp + " ", name, parameters, qualifier + ";\n", 4);
    writeSignature(source, cpp + " ", owner + "::" + name, parameters, qualifier + " {\n");
    const auto position = std::to_string(slot);
    const auto adapter = NomadString(isStatic ? "adapter" : "getAdapter()");
    if (isStatic) {
        source << "    const auto& adapter = bind(bindings);\n";
    }
    const auto callableId = hub ? adapter + ".getFunctionId(" + position + ")" :
        adapter + ".getMethodBinding(" + position + ").id";
    if (!function.parameters.empty()) {
        writeArguments(
            source,
            model,
            function.parameters,
            adapter + ".getRuntime().getCallable(" + callableId + ")"
        );
    }
    const auto arguments = function.parameters.empty() ? "{}" : "arguments";
    const auto call = isStatic ? "interpreter.runFunction(" + callableId + ", " + arguments + ")" :
        "nomad::" + base + "::" + (hub ? "callFunction" : "callMethod") + "(" + position + ", " + arguments + ")";
    if (returnsValue) {
        source << "    const auto result = " << call << ";\n\n    return " <<
            convertedResult(model, function.returnType, "result", isStatic ? "bindings" : "*m_bindings",
                isStatic ? "interpreter" : "getInterpreter()") << ";\n";
    } else {
        source << "    (void)" << call << ";\n";
    }
    source << "}\n\n";
}

void writeConstructors(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadString& name,
    const NomadString& base
) {
    for (auto slot = NomadIndex{0}; slot < type.constructors.size(); ++slot) {
        const auto& constructor = type.constructors[slot];
        auto parameters = bindingParameters();
        const auto values = valueParameters(model, constructor);
        parameters.insert(parameters.end(), values.begin(), values.end());
        writeSignature(header, "[[nodiscard]] static " + name + " ", "create", parameters, ";\n", 4);
        writeSignature(source, name + " ", name + "::create", parameters, " {\n");
        source << "    const auto& adapter = bind(bindings);\n";
        if (!constructor.empty()) {
            writeArguments(
                source,
                model,
                constructor,
                "adapter.getRuntime().getCallable(adapter.getConstructorId(" + std::to_string(slot) + "))"
            );
        }
        source << "\n    return " << name << "(bindings, nomad::" << base
            << "::create(adapter, interpreter, " << slot << ", " << (constructor.empty() ? "{}" : "arguments")
            << "));\n}\n\n";
    }
}

void writeTypeWrapper(
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadIndex index,
    std::ostream& header,
    std::ostream& source
) {
    const auto name = typeIdentifier(type.name);
    const auto base = NomadString(type.kind == BindingTypeKind::Struct ? "StructTypeWrapper" : "ObjectTypeWrapper");
    const auto contractName = "typeContract" + std::to_string(index);
    writeTypeContract(model, type, contractName, source);
    header << "class " << name << " final : public nomad::" << base << " {\npublic:\n";
    auto parameters = bindingParameters();
    if (type.kind == BindingTypeKind::Struct) {
        for (const auto& value : CppParameters{
            {"nomad::InterpreterStorage&", "storage"},
            {"const nomad::InterpreterValue&", "value"}
        }) {
            auto receiver = parameters;
            receiver.push_back(value);
            writeSignature(header, "", name, receiver, ";\n", 4);
            writeSignature(source, "", name + "::" + name, receiver, ":\n");
            source << "    nomad::" << base << "(bind(bindings), interpreter, " << value.second << "),\n"
                "    m_bindings(&bindings)\n{}\n\n";
        }
    } else {
        parameters.emplace_back("nomad::NomadObject*", "object");
        writeSignature(header, "", name, parameters, ";\n", 4);
        writeSignature(source, "", name + "::" + name, parameters, ":\n");
        source << "    nomad::" << base << "(bind(bindings), interpreter, object),\n"
            "    m_bindings(&bindings)\n{}\n\n";
    }
    header << "    [[nodiscard]] static nomad::TypeReference typeReference();\n"
        "    [[nodiscard]] static const nomad::TypeAdapter& bind(nomad::ScriptBindings& bindings);\n";
    source << "nomad::TypeReference " << name << "::typeReference() {\n    return {\"" << type.name << "\"};\n}\n\n"
        "const nomad::TypeAdapter& " << name << "::bind(nomad::ScriptBindings& bindings) {\n"
        "    return bindings.getTypeAdapter(" << contractName << "());\n}\n\n";
    writeConstructors(header, source, model, type, name, base);
    for (auto slot = NomadIndex{0}; slot < type.fields.size(); ++slot) {
        const auto& field = type.fields[slot];
        writeAccessor(header, source, model, name, base, field.name, field.type, "Variable", slot, true, true);
    }
    for (auto slot = NomadIndex{0}; slot < type.properties.size(); ++slot) {
        const auto& property = type.properties[slot];
        writeAccessor(header, source, model, name, base, property.name, property.type, "Property",
            slot, property.readable, property.writable);
    }
    for (auto slot = NomadIndex{0}; slot < type.methods.size(); ++slot) {
        writeMethod(header, source, model, name, base, type.methods[slot], slot, false);
    }
    const CppParameters wrapperParameters{
        {"nomad::ScriptBindings&", "bindings"}, {"nomad::" + base, "wrapper"}
    };
    header << "\nprivate:\n";
    writeSignature(header, "", name, wrapperParameters, ";\n", 4);
    header << "    nomad::ScriptBindings* m_bindings;\n};\n\n";
    writeSignature(source, "", name + "::" + name, wrapperParameters, ":\n");
    source << "    nomad::" << base << "(std::move(wrapper)),\n    m_bindings(&bindings)\n{}\n\n";
}

void writeHubWrapper(
    const BindingModel& model,
    const BindingWrapperHub& hub,
    const NomadIndex index,
    std::ostream& header,
    std::ostream& source
) {
    const auto name = typeIdentifier(hub.name) + "Hub";
    const auto contractName = "hubContract" + std::to_string(index);
    writeHubContract(model, hub, contractName, source);
    header << "class " << name << " final : public nomad::HubWrapper {\npublic:\n";
    writeSignature(header, "", name, bindingParameters(), ";\n", 4);
    header << "    [[nodiscard]] static const nomad::HubAdapter& bind(nomad::ScriptBindings& bindings);\n";
    writeSignature(source, "", name + "::" + name, bindingParameters(), ":\n");
    source << "    nomad::HubWrapper(bind(bindings), interpreter),\n    m_bindings(&bindings)\n{}\n\n"
        "const nomad::HubAdapter& " << name << "::bind(nomad::ScriptBindings& bindings) {\n"
        "    return bindings.getHubAdapter(" << contractName << "());\n}\n\n";
    for (auto slot = NomadIndex{0}; slot < hub.variables.size(); ++slot) {
        const auto& variable = hub.variables[slot];
        writeAccessor(header, source, model, name, "HubWrapper", variable.name, variable.type,
            "Variable", slot, true, true);
    }
    for (auto slot = NomadIndex{0}; slot < hub.constants.size(); ++slot) {
        const auto& constant = hub.constants[slot];
        writeAccessor(header, source, model, name, "HubWrapper", constant.name, constant.type,
            "Constant", slot, true, false);
    }
    for (auto slot = NomadIndex{0}; slot < hub.properties.size(); ++slot) {
        const auto& property = hub.properties[slot];
        writeAccessor(header, source, model, name, "HubWrapper", property.name, property.type,
            "Property", slot, property.readable, property.writable);
    }
    for (auto slot = NomadIndex{0}; slot < hub.functions.size(); ++slot) {
        writeMethod(header, source, model, name, "HubWrapper", hub.functions[slot], slot, true);
    }
    header << "\nprivate:\n    nomad::ScriptBindings* m_bindings;\n};\n\n";
}

void writeDelegateWrapper(
    const BindingModel& model,
    const BindingDelegate& type,
    const NomadIndex index,
    std::ostream& header,
    std::ostream& source
) {
    const auto name = typeIdentifier(type.name);
    const auto contractName = "delegateContract" + std::to_string(index);
    auto invocationParameters = type.parameters;
    invocationParameters.insert(invocationParameters.begin(), {"callback", type.name});
    const BindingWrapperHub contract{
        type.name, {}, {{"empty", type.name}}, {},
        {{"isEmpty", {{"callback", type.name}}, BOOLEAN_TYPE_NAME},
         {"invoke", std::move(invocationParameters), type.returnType}}
    };
    writeHubContract(model, contract, contractName, source);
    header << "class " << name << " final : public nomad::CallbackTypeWrapper {\npublic:\n";
    const CppParameters emptyParameters{{"nomad::ScriptBindings&", "bindings"}};
    writeSignature(header, "explicit ", name, emptyParameters, ";\n", 4);
    writeSignature(source, "", name + "::" + name, emptyParameters, ":\n");
    source << "    " << name << "(bindings, nomad::ClosureRef{})\n{}\n\n";
    for (const auto& value : CppParameters{
        {"nomad::ClosureRef", "closure"},
        {"const nomad::InterpreterValue&", "value"}
    }) {
        auto parameters = emptyParameters;
        parameters.push_back(value);
        writeSignature(header, "", name, parameters, ";\n", 4);
        writeSignature(source, "", name + "::" + name, parameters, ":\n");
        source << "    nomad::CallbackTypeWrapper(bind(bindings), "
            << (value.second == "closure" ? "std::move(closure)" : "value") << "),\n"
            "    m_bindings(&bindings)\n{}\n\n";
    }

    header << "    [[nodiscard]] static nomad::TypeReference typeReference();\n"
        "    [[nodiscard]] static const nomad::HubAdapter& bind(nomad::ScriptBindings& bindings);\n";
    source << "nomad::TypeReference " << name << "::typeReference() {\n"
        "    return {\"" << type.name << "\"};\n}\n\n"
        "const nomad::HubAdapter& " << name << "::bind(nomad::ScriptBindings& bindings) {\n"
        "    return bindings.getHubAdapter(" << contractName << "());\n}\n\n";
    CppParameters parameters{{"const nomad::Interpreter&", "interpreter"}};
    const auto arguments = valueParameters(model, type.parameters);
    parameters.insert(parameters.end(), arguments.begin(), arguments.end());
    const auto returnsValue = type.returnType != VOID_TYPE_NAME;
    const auto cpp = valueCppType(model, type.returnType);
    writeSignature(header, (returnsValue ? "[[nodiscard]] " : "") + cpp + " ", "invoke",
        parameters, " const;\n", 4);
    writeSignature(source, cpp + " ", name + "::invoke", parameters, " const {\n");
    if (!type.parameters.empty()) {
        writeArguments(
            source,
            model,
            type.parameters,
            "getAdapter().getRuntime().getCallable(getAdapter().getFunctionId(1))",
            1
        );
    }

    const auto call = "nomad::CallbackTypeWrapper::invoke(interpreter, " +
        NomadString(type.parameters.empty() ? "{}" : "arguments") + ")";
    if (returnsValue) {
        source << "    const auto result = " << call << ";\n\n    return " <<
            convertedResult(model, type.returnType, "result", "*m_bindings", "interpreter") << ";\n";
    } else {
        source << "    (void)" << call << ";\n";
    }

    source << "}\n\n";
    header << "\nprivate:\n    nomad::ScriptBindings* m_bindings;\n};\n\n";
}

bool hasForeignBindings(const BindingWrapperType& type) {
    return !type.foreignProperties.empty() || !type.foreignMethods.empty() || !type.foreignConstructors.empty();
}

bool hasForeignBindings(const BindingWrapperHub& hub) {
    return !hub.foreignProperties.empty() || !hub.foreignFunctions.empty();
}

void writeForeignArguments(
    std::ostream& header,
    const BindingModel& model,
    const std::vector<BindingField>& parameters
) {
    const auto needsInterpreter = std::ranges::any_of(parameters, [&model](const auto& parameter) {
        return !isPrimitive(parameter.type) && findEnum(model, parameter.type) == nullptr &&
            findDelegate(model, parameter.type) == nullptr &&
            !isConfiguration(model, parameter.type);
    });
    if (needsInterpreter) {
        header << "            const nomad::Interpreter interpreter(*machine);\n";
    }

    for (auto index = NomadIndex{0}; index < parameters.size(); ++index) {
        const auto& parameter = parameters[index];
        const auto name = parameterName(parameter);
        const auto offset = "callable->getParameterOffset(" + std::to_string(index) + ")";
        if (isPrimitive(parameter.type)) {
            header << "            const auto" << (parameter.type == STRING_TYPE_NAME ? "& " : " ")
                << name << " = nomad::detail::readTypedNativeArgument<" << cppType(parameter.type)
                << ">(machine, " << offset << ");\n";
        } else if (findEnum(model, parameter.type) != nullptr) {
            header << "            const auto " << name << " = " << typeIdentifier(parameter.type)
                << "FromInteger(machine->getIntegerParameter(" << offset << "));\n";
        } else {
            const auto value = name + "Value";
            const auto* wrapper = findWrapperType(model, parameter.type);
            const auto structValue = wrapper != nullptr && wrapper->kind == BindingTypeKind::Struct;
            const auto type = "callable->getParameters()[" + std::to_string(index) + "].type";
            header << "            const nomad::InterpreterValue " << value << "(" << type << ", ";
            if (structValue) {
                header << "machine->getParameterStorage(" << offset << ", " << type << "->getSize())";
            } else {
                header << "machine->getParameter(" << offset << ")";
            }

            header << ");\n"
                << "            auto " << name << " = "
                << convertedResult(model, parameter.type, value, "*bindings", "interpreter", 12) << ";\n";
        }
    }
}

void writeForeignResult(std::ostream& header, const BindingModel& model, const NomadString& type) {
    if (isPrimitive(type)) {
        const auto category = type == BOOLEAN_TYPE_NAME ? "Boolean" :
            type == INTEGER_TYPE_NAME ? "Integer" : type == FLOAT_TYPE_NAME ? "Float" : "String";
        header << "            machine->set" << category << "Result(returnValue);\n";
    } else if (findEnum(model, type) != nullptr) {
        header << "            machine->setIntegerResult(" << typeIdentifier(type) << "ToInteger(returnValue));\n";
    } else {
        if (isConfiguration(model, type)) {
            header << "            nomad::RuntimeValue reference;\n"
                "            reference.setObjectValue(returnValue.nomad::ScriptBindingObject::getObject());\n"
                "            const nomad::InterpreterValue value(\n"
                "                &returnValue.nomad::ScriptBindingObject::getBinding().getType(), reference\n"
                "            );\n";
        } else if (findDelegate(model, type) != nullptr) {
            header << "            const auto value = returnValue.nomad::CallbackTypeWrapper::getValue();\n";
        } else {
            const auto base = findWrapperType(model, type)->kind == BindingTypeKind::Struct ?
                "StructTypeWrapper" : "ObjectTypeWrapper";
            header << "            const auto value = returnValue.nomad::" << base << "::getValue();\n";
        }

        header << "            nomad::binding::requireForeignResult(value, *callable->getReturnType());\n";
        if (findWrapperType(model, type) != nullptr && findWrapperType(model, type)->kind == BindingTypeKind::Struct) {
            header << "            if (callable->getReturnType()->getSize() != 0) {\n"
                "                callable->getReturnType()->copyValue(\n"
                "                    value.getStorage().data(),\n"
                "                    machine->getParameter(callable->getCallStorageLayout().returnOffset.value()).getStorageAddress()\n"
                "                );\n"
                "            }\n";
        } else {
            header << "            callable->getReturnType()->copyValue(&value.getValue(), &machine->getResult());\n";
        }
    }
}

void writeForeignBinder(
    std::ostream& header,
    const BindingModel& model,
    const NomadString& name,
    const BindingCallable& function,
    const NomadString& target,
    const bool hub,
    const bool constructor = false
) {
    header << "    template<" << (hub ? "" : "nomad::binding::ForeignReceiver Receiver, ")
        << "typename Function>\n"
        "        requires nomad::binding::ForeignCallback<Function, "
        << (constructor ? "Receiver*" : valueCppType(model, function.returnType));
    if (!hub && !constructor) {
        header << ", Receiver&";
    }

    for (const auto& parameter : function.parameters) {
        header << ", " << parameterCppType(model, parameter.type);
    }

    header << ">\n";
    writeSignature(header, "static void ", name, {
        {"nomad::ScriptBindings&", "bindings"}, {"Function", "function"}
    }, " {\n", 4);
    header << "        nomad::binding::requireForeignCallback(function);\n"
        "        const auto& adapter = bind(bindings);\n"
        "        auto& runtime = adapter.getRuntime();\n"
        "        const auto id = " << target << ";\n"
        "        const auto* callable = &nomad::binding::requireForeign"
        << (constructor ? "Constructor" : hub ? "Function" : "Method")
        << "(runtime, id" << (hub ? "" : ", adapter.getType()") << ");\n"
        "        runtime.bindNative" << (constructor ? "Constructor" : hub ? "Function" : "Method")
        << "(id, [bindings = &bindings, callable, function = std::move(function)](nomad::VirtualMachine* machine) mutable {\n";
    writeForeignArguments(header, model, function.parameters);
    header << (constructor ? "            auto* object = " :
        function.returnType == VOID_TYPE_NAME ? "            " : "            auto returnValue = ")
        << "std::invoke(function";
    if (!hub && !constructor) {
        header << ", *machine->getThisAs<Receiver>()";
    }

    for (const auto& parameter : function.parameters) {
        header << ", " << parameterName(parameter);
    }

    header << ");\n";
    if (constructor) {
        header << "            if (object == nullptr) {\n"
            "                throw nomad::NomadException(\"Foreign binding: constructor returned a null object\");\n"
            "            }\n\n"
            "            machine->getResult().setObjectValue(object);\n";
    } else if (function.returnType != VOID_TYPE_NAME) {
        writeForeignResult(header, model, function.returnType);
    }

    header << "        });\n"
        "    }\n\n";
}

void writeForeignProperties(
    std::ostream& header,
    const BindingModel& model,
    const std::vector<BindingProperty>& properties,
    const bool hub
) {
    for (auto slot = NomadIndex{0}; slot < properties.size(); ++slot) {
        const auto& property = properties[slot];
        const auto target = "adapter.getPropertyBinding(" + std::to_string(slot) + ")";
        if (property.readable) {
            writeForeignBinder(header, model, "bindGet" + accessorSuffix(property.name),
                {property.name, {}, property.type}, target + ".getterId", hub);
        }

        if (property.writable) {
            writeForeignBinder(header, model, "bindSet" + accessorSuffix(property.name),
                {property.name, {{"value", property.type}}, VOID_TYPE_NAME}, target + ".setterId", hub);
        }
    }
}

void writeForeignTypeBindings(
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadIndex index,
    std::ostream& header,
    std::ostream& source
) {
    if (!hasForeignBindings(type)) {
        return;
    }

    const auto name = typeIdentifier(type.name) + "ForeignBindings";
    const auto contractName = "foreignTypeContract" + std::to_string(index);
    const BindingWrapperType contract{
        type.name, type.kind, {}, type.foreignProperties, type.foreignMethods, type.foreignConstructors
    };
    writeTypeContract(model, contract, contractName, source);
    header << "class " << name << " final {\npublic:\n"
        "    [[nodiscard]] static const nomad::TypeAdapter& bind(nomad::ScriptBindings& bindings);\n\n";
    source << "const nomad::TypeAdapter& " << name << "::bind(nomad::ScriptBindings& bindings) {\n"
        "    return bindings.getTypeAdapter(" << contractName << "());\n}\n\n";
    writeForeignProperties(header, model, type.foreignProperties, false);
    for (auto slot = NomadIndex{0}; slot < type.foreignMethods.size(); ++slot) {
        const auto& method = type.foreignMethods[slot];
        writeForeignBinder(header, model, "bind" + accessorSuffix(method.name), method,
            "adapter.getMethodBinding(" + std::to_string(slot) + ").id", false);
    }

    for (auto slot = NomadIndex{0}; slot < type.foreignConstructors.size(); ++slot) {
        writeForeignBinder(header, model, "bindConstructor",
            {{}, type.foreignConstructors[slot], VOID_TYPE_NAME},
            "adapter.getConstructorId(" + std::to_string(slot) + ")", false, true);
    }

    header << "};\n\n";
}

void writeForeignHubBindings(
    const BindingModel& model,
    const BindingWrapperHub& hub,
    const NomadIndex index,
    std::ostream& header,
    std::ostream& source
) {
    if (!hasForeignBindings(hub)) {
        return;
    }

    const auto name = typeIdentifier(hub.name) + "ForeignBindings";
    const auto contractName = "foreignHubContract" + std::to_string(index);
    const BindingWrapperHub contract{hub.name, {}, {}, hub.foreignProperties, hub.foreignFunctions};
    writeHubContract(model, contract, contractName, source);
    header << "class " << name << " final {\npublic:\n"
        "    [[nodiscard]] static const nomad::HubAdapter& bind(nomad::ScriptBindings& bindings);\n\n";
    source << "const nomad::HubAdapter& " << name << "::bind(nomad::ScriptBindings& bindings) {\n"
        "    return bindings.getHubAdapter(" << contractName << "());\n}\n\n";
    writeForeignProperties(header, model, hub.foreignProperties, true);
    for (auto slot = NomadIndex{0}; slot < hub.foreignFunctions.size(); ++slot) {
        const auto& function = hub.foreignFunctions[slot];
        writeForeignBinder(header, model, "bind" + accessorSuffix(function.name), function,
            "adapter.getFunctionId(" + std::to_string(slot) + ")", true);
    }

    header << "};\n\n";
}

} // namespace

void validateWrapperModel(
    const BindingModel& model,
    const std::set<NomadString>& typeNames,
    std::set<NomadString>& names
) {
    for (const auto& type : model.delegates) {
        const auto name = typeIdentifier(type.name);
        if (
            !names.insert(name).second || name == "bind" || name == "typeReference" ||
            name == "invoke" || name == "getClosure" || name == "getValue" ||
            name == "getAdapter" || name == "m_bindings"
        ) {
            generatorError("C++ delegate wrapper name collision: '" + name + "'");
        }

        auto members = reservedMembers(name);
        addCallable(model, members, typeNames, type.name, {"invoke", type.parameters, type.returnType});
    }

    for (const auto& type : model.types) {
        const auto name = typeIdentifier(type.name);
        if (!names.insert(name).second || name == "bind" || name == "create" || name == "typeReference") {
            generatorError("C++ wrapper type name collision: '" + name + "'");
        }
        if (type.kind != BindingTypeKind::Class && type.kind != BindingTypeKind::Struct) {
            generatorError("invalid wrapper kind for '" + type.name + "'");
        }
        auto members = reservedMembers(name);
        for (const auto& field : type.fields) {
            addAccessor(model, members, typeNames, type.name, field.name, field.type, true, true);
        }
        for (const auto& property : type.properties) {
            addAccessor(model, members, typeNames, type.name, property.name, property.type,
                property.readable, property.writable);
        }
        for (const auto& method : type.methods) {
            addCallable(model, members, typeNames, type.name, method);
        }
        for (const auto& constructor : type.constructors) {
            std::set<NomadString> parameters;
            for (const auto& parameter : constructor) {
                requireValueType(model, parameter.type);
                if (!parameters.insert(parameterName(parameter)).second) {
                    generatorError("C++ constructor parameter name collision for '" + type.name + "'");
                }
            }
        }

        if (hasForeignBindings(type)) {
            const auto foreignName = name + "ForeignBindings";
            if (!names.insert(foreignName).second || type.kind != BindingTypeKind::Class) {
                generatorError("invalid or conflicting foreign class binding '" + type.name + "'");
            }

            auto foreignMembers = reservedMembers(foreignName);
            for (const auto& property : type.foreignProperties) {
                if (property.readable) {
                    addCallable(model, foreignMembers, typeNames, type.name,
                        {"bindGet" + accessorSuffix(property.name), {}, property.type});
                }

                if (property.writable) {
                    addCallable(model, foreignMembers, typeNames, type.name,
                        {"bindSet" + accessorSuffix(property.name), {{"value", property.type}}, VOID_TYPE_NAME});
                }
            }

            for (const auto& method : type.foreignMethods) {
                auto binder = method;
                binder.name = "bind" + accessorSuffix(method.name);
                addCallable(model, foreignMembers, typeNames, type.name, binder);
            }

            for (const auto& constructor : type.foreignConstructors) {
                addCallable(model, foreignMembers, typeNames, type.name,
                    {"bindConstructor", constructor, VOID_TYPE_NAME});
            }
        }
    }
    for (const auto& hub : model.hubs) {
        const auto name = typeIdentifier(hub.name) + "Hub";
        if (!names.insert(name).second) {
            generatorError("C++ hub wrapper name collision: '" + name + "'");
        }
        auto members = reservedMembers(name);
        for (const auto& variable : hub.variables) {
            addAccessor(model, members, typeNames, hub.name, variable.name, variable.type, true, true);
        }
        for (const auto& constant : hub.constants) {
            addAccessor(model, members, typeNames, hub.name, constant.name, constant.type, true, false);
        }
        for (const auto& property : hub.properties) {
            addAccessor(model, members, typeNames, hub.name, property.name, property.type,
                property.readable, property.writable);
        }
        for (const auto& function : hub.functions) {
            addCallable(model, members, typeNames, hub.name, function);
        }

        if (hasForeignBindings(hub)) {
            const auto foreignName = typeIdentifier(hub.name) + "ForeignBindings";
            if (!names.insert(foreignName).second) {
                generatorError("C++ foreign hub binding name collision: '" + foreignName + "'");
            }

            auto foreignMembers = reservedMembers(foreignName);
            for (const auto& property : hub.foreignProperties) {
                if (property.readable) {
                    addCallable(model, foreignMembers, typeNames, hub.name,
                        {"bindGet" + accessorSuffix(property.name), {}, property.type});
                }

                if (property.writable) {
                    addCallable(model, foreignMembers, typeNames, hub.name,
                        {"bindSet" + accessorSuffix(property.name), {{"value", property.type}}, VOID_TYPE_NAME});
                }
            }

            for (const auto& function : hub.foreignFunctions) {
                auto binder = function;
                binder.name = "bind" + accessorSuffix(function.name);
                addCallable(model, foreignMembers, typeNames, hub.name, binder);
            }
        }
    }
}

void renderWrapperBindings(const BindingModel& model, std::ostream& header, std::ostream& source) {
    for (auto index = NomadIndex{0}; index < model.types.size(); ++index) {
        writeTypeWrapper(model, model.types[index], index, header, source);
    }
    for (auto index = NomadIndex{0}; index < model.hubs.size(); ++index) {
        writeHubWrapper(model, model.hubs[index], index, header, source);
    }
    for (auto index = NomadIndex{0}; index < model.delegates.size(); ++index) {
        writeDelegateWrapper(model, model.delegates[index], index, header, source);
    }

    for (auto index = NomadIndex{0}; index < model.types.size(); ++index) {
        writeForeignTypeBindings(model, model.types[index], index, header, source);
    }

    for (auto index = NomadIndex{0}; index < model.hubs.size(); ++index) {
        writeForeignHubBindings(model, model.hubs[index], index, header, source);
    }
}

} // namespace nomad::binding
