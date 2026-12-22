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

bool isArray(const BindingModel& model, const NomadString& name) {
    return std::ranges::find(model.arrays, name, &BindingArray::name) != model.arrays.end();
}

NomadString scopeName(const BindingModel& model) {
    return "nomad::generated::" + identifier(model.module, '-');
}

NomadString valueCppType(const BindingModel& model, const NomadString& name) {
    if (isPrimitive(name) || name == VOID_TYPE_NAME) {
        return cppType(name);
    }

    if (isArray(model, name)) {
        return "nomad::Array1dObjectRef";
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
        isArray(model, name) ||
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
        "getConstantValue", "callMethod", "callFunction", "toValue", "getStorage",
        "getReference", "m_values", "m_bindings"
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
    const BindingCallable& function,
    const bool invocation = true
) {
    const auto name = invocation ? "invoke" + accessorSuffix(function.name) : identifier(function.name, '.');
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
        signature += valueCppType(model, parameter.type) + ",";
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
    return {{"nomad::VirtualMachine&", "machine"}};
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

void writeCall(
    std::ostream& output,
    const NomadString& prefix,
    const NomadString& name,
    const std::vector<NomadString>& arguments
) {
    output << "    " << prefix << name << "(\n";
    for (auto index = NomadIndex{0}; index < arguments.size(); ++index) {
        output << "        " << arguments[index] << (index + 1 < arguments.size() ? ",\n" : "\n");
    }

    output << "    );\n";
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
        output << "            {\"" << (function.declarationName.empty() ? function.name : function.declarationName)
            << "\", ";
        writeTypeNames(output, function.parameters);
        output << ", \"" << function.returnType << "\"},\n";
    }
    output << "        },\n";
}

void writeEnumContracts(
    std::ostream& output,
    const BindingModel& model,
    const std::vector<NomadString>& types,
    const bool followedByLayout = false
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
    output << (followedByLayout ? "        },\n" : "        }\n");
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
    writeEnumContracts(source, model, used, type.layout.has_value());
    if (type.layout.has_value()) {
        source << "        nomad::BindingStructLayout{\n"
            "            " << type.layout->size << ",\n"
            "            {\n";
        for (const auto& field : type.layout->fields) {
            source << "                {\"" << field.name << "\", \"" << field.type << "\", "
                << field.offset << ", " << field.size << "},\n";
        }

        source << "            }\n        }\n";
    }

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
    writeEnumContracts(source, model, used, !hub.foreignFunctionTemplates.empty());
    if (!hub.foreignFunctionTemplates.empty()) {
        source << "        {\n";
        for (const auto& function : hub.foreignFunctionTemplates) {
            source << "            {\"" << function.name << "\", {";
            for (const auto& parameter : function.typeParameters) {
                source << "\"" << parameter << "\", ";
            }

            source << "}, {";
            for (const auto& parameter : function.parameters) {
                source << "{\"" << parameter.name << "\", \"" << parameter.type << "\"}, ";
            }

            source << "}, \"" << function.returnType << "\"},\n";
        }

        source << "        }\n";
    }

    source << "    };\n\n    return contract;\n}\n\n} // namespace\n\n";
}

NomadString makeArgument(
    const BindingModel& model,
    const BindingField& parameter,
    const NomadString& valueType,
    const NomadString& machine = "machine"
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
    if (isArray(model, parameter.type)) {
        return "nomad::makeBindingArrayValue(*" + valueType + ", " + name + ")";
    }

    if (isConfiguration(model, parameter.type)) {
        return "nomad::InterpreterValue(&" + name +
            ".nomad::ScriptBindingObject::getBinding().getType(), " + name + "Value)";
    }
    if (findDelegate(model, parameter.type) != nullptr) {
        return name + ".nomad::CallbackTypeWrapper::getValue()";
    }

    return name + ".toValue(" + machine + ")";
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
    const NomadIndex parameterOffset = 0,
    const NomadString& machine = "machine"
) {
    if (std::ranges::any_of(parameters, [&](const BindingField& parameter) {
        return isPrimitive(parameter.type) ||
            findEnum(model, parameter.type) != nullptr ||
            isArray(model, parameter.type);
    })) {
        source << "    const auto* callable = " << callable << ";\n";
    }

    for (const auto& parameter : parameters) {
        writeObjectArgument(source, model, parameter);
    }

    source << "    const std::array<nomad::InterpreterValue, " << parameters.size() << "> arguments{\n";
    for (auto index = std::size_t{0}; index < parameters.size(); ++index) {
        source << "        " << makeArgument(model, parameters[index],
            "callable->getParameters()[" + std::to_string(index + parameterOffset) + "].type", machine);
        source << (index + 1 < parameters.size() ? ",\n" : "\n");
    }
    source << "    };\n";
}

NomadString convertedResult(
    const BindingModel& model,
    const NomadString& type,
    const NomadString& value,
    const NomadString& machine,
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
    if (isArray(model, type)) {
        return "nomad::getBindingArrayValue(" + value + ")";
    }

    const auto cpp = valueCppType(model, type);
    const auto indent = NomadString(indentation, ' ');
    const auto argumentIndent = indent + "    ";
    if (isConfiguration(model, type)) {
        return cpp + "(\n" + argumentIndent + machine + ",\n" + argumentIndent +
            value + ".getValue().getObjectValue()\n" + indent + ")";
    }
    if (findDelegate(model, type) != nullptr) {
        return cpp + "(\n" + argumentIndent + machine + ",\n" +
            argumentIndent + value + "\n" + indent + ")";
    }

    const auto structValue = findWrapperType(model, type)->kind == BindingTypeKind::Struct;

    return cpp + "(\n" + argumentIndent + machine + ",\n" + argumentIndent +
        value + (structValue ? "" : ".getValue().getObjectValue()") + "\n" + indent + ")";
}

void writeHubAccessor(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const NomadString& owner,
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
    const auto needsMachine = category == "Property" ||
        (!isPrimitive(type) && findEnum(model, type) == nullptr);
    const auto parameters = needsMachine ? bindingParameters() : CppParameters{};
    const auto context = NomadString(category == "Property" ? "machine, " : "");
    if (readable) {
        writeSignature(header, "[[nodiscard]] " + cpp + " ", getter, parameters, " const;\n", 4);
        writeSignature(source, cpp + " ", owner + "::" + getter, parameters, " const {\n");
        source << "    const auto value = nomad::HubWrapper::get" << category << "Value(" << context << position << ");\n"
            "\n    return " << convertedResult(model, type, "value", "machine") << ";\n";
        source << "}\n\n";
        if (findEnum(model, type) != nullptr) {
            writeSignature(header, "[[nodiscard]] nomad::NomadInteger ", getter + "AsInteger", parameters, " const;\n", 4);
            writeSignature(source, "nomad::NomadInteger ", owner + "::" + getter + "AsInteger", parameters, " const {\n");
            source << "    return nomad::HubWrapper::get" << category << "Value(" << context << position
                << ").getValue().getIntegerValue();\n}\n\n";
        }
    }
    if (writable) {
        const BindingField parameter{"value", type};
        auto setterParameters = parameters;
        setterParameters.emplace_back(parameterCppType(model, type), "valueArgument");
        writeSignature(header, "void ", setter, setterParameters, ";\n", 4);
        writeSignature(source, "void ", owner + "::" + setter, setterParameters, " {\n");
        const auto valueType = "getAdapter().get" + category + "Binding(" + position + ").valueType";
        writeObjectArgument(source, model, parameter);
        source << "    nomad::HubWrapper::set" << category << "Value(\n";
        if (category == "Property") {
            source << "        machine,\n";
        }

        source << "        " << position << ",\n        "
            << makeArgument(model, parameter, valueType) << "\n    );\n";
        source << "}\n\n";
        if (findEnum(model, type) != nullptr) {
            auto integerParameters = parameters;
            integerParameters.emplace_back("nomad::NomadInteger", "valueArgument");
            writeSignature(header, "void ", setter, integerParameters, ";\n", 4);
            writeSignature(source, "void ", owner + "::" + setter, integerParameters, " {\n");
            source << "    " << setter << "(" << (needsMachine ? "machine, " : "")
                << "::" << scopeName(model) << "::" << typeIdentifier(type)
                << "FromInteger(valueArgument));\n}\n\n";
        }
    }
}

void writeHubMethod(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const NomadString& owner,
    const BindingCallable& function,
    const NomadIndex slot
) {
    const auto name = "invoke" + accessorSuffix(function.name);
    const auto cpp = valueCppType(model, function.returnType);
    const auto returnsValue = function.returnType != VOID_TYPE_NAME;
    auto parameters = bindingParameters();
    const auto values = valueParameters(model, function.parameters);
    parameters.insert(parameters.end(), values.begin(), values.end());
    const auto qualifier = NomadString(" const");
    writeSignature(header, (returnsValue ? "[[nodiscard]] " : "") +
        cpp + " ", name, parameters, qualifier + ";\n", 4);
    writeSignature(source, cpp + " ", owner + "::" + name, parameters, qualifier + " {\n");
    const auto position = std::to_string(slot);
    const auto callableId = "getAdapter().getFunctionId(" + position + ")";
    if (!function.parameters.empty()) {
        writeArguments(
            source,
            model,
            function.parameters,
            "getAdapter().getRuntime().getCallable(" + callableId + ")"
        );
    }
    const auto arguments = function.parameters.empty() ? "{}" : "arguments";
    const auto call = "nomad::HubWrapper::callFunction(machine, " + position + ", " + arguments + ")";
    if (returnsValue) {
        source << "    const auto result = " << call << ";\n\n    return " <<
            convertedResult(model, function.returnType, "result", "machine") << ";\n";
    } else {
        source << "    (void)" << call << ";\n";
    }
    source << "}\n\n";
}

void writeExplicitConstructors(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadString& name
) {
    for (auto slot = NomadIndex{0}; slot < type.constructors.size(); ++slot) {
        const auto& constructor = type.constructors[slot];
        auto parameters = bindingParameters();
        const auto values = valueParameters(model, constructor);
        parameters.insert(parameters.end(), values.begin(), values.end());
        writeSignature(header, "[[nodiscard]] static " + name + " ", "create", parameters, ";\n", 4);
        writeSignature(source, name + " ", name + "::create", parameters, " {\n");
        source << "    const auto& adapter = bind(*machine.getRuntime());\n"
            "    const nomad::Interpreter interpreter(machine);\n";
        if (!constructor.empty()) {
            writeArguments(source, model, constructor,
                "adapter.getRuntime().getCallable(adapter.getConstructorId(" + std::to_string(slot) + "))",
                0, "machine");
        }

        source << "    const auto value = interpreter.construct(adapter.getConstructorId(" << slot << "), "
            << (constructor.empty() ? "{}" : "arguments") << ");\n\n"
            "    return " << name << "(machine, value"
            << (type.kind == BindingTypeKind::Struct ? "" : ".getValue().getObjectValue()")
            << ");\n}\n\n";
    }
}

void writeExplicitMethod(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadString& owner,
    const BindingCallable& function,
    const NomadIndex slot
) {
    const auto name = "invoke" + accessorSuffix(function.name);
    const auto cpp = valueCppType(model, function.returnType);
    const auto returnsValue = function.returnType != VOID_TYPE_NAME;
    auto parameters = bindingParameters();
    const auto values = valueParameters(model, function.parameters);
    parameters.insert(parameters.end(), values.begin(), values.end());
    writeSignature(header, NomadString(returnsValue ? "[[nodiscard]] " : "") +
        (function.receiverless ? "static " : "") + cpp + " ", name, parameters, ";\n", 4);
    writeSignature(source, cpp + " ", owner + "::" + name, parameters, " {\n");
    source << "    const auto& adapter = bind(*machine.getRuntime());\n";
    if (type.kind == BindingTypeKind::Struct && !function.receiverless && !type.referenceSlots.empty()) {
        source << "    adapter.validateStructStorage(m_values);\n";
    }

    source << "    const nomad::Interpreter interpreter(machine);\n";
    const auto id = "adapter.getMethodBinding(" + std::to_string(slot) + ").id";
    if (!function.parameters.empty()) {
        writeArguments(source, model, function.parameters,
            "adapter.getRuntime().getCallable(" + id + ")", 0, "machine");
    }

    const auto arguments = function.parameters.empty() ? "{}" : "arguments";
    const auto prefix = NomadString(returnsValue ? "const auto result = " : "(void)");
    if (function.receiverless) {
        writeCall(source, prefix, "interpreter.runFunction", {id, arguments});
    } else if (type.kind == BindingTypeKind::Struct) {
        writeCall(source, prefix, "interpreter.runStructMethod",
            {"*adapter.getType().asStructType()", "m_values", id, arguments});
    } else {
        writeCall(source, prefix, "nomad::ObjectTypeWrapper::callMethod",
            {"adapter", "interpreter", std::to_string(slot), arguments});
    }

    if (returnsValue) {
        source << "\n    return "
            << convertedResult(model, function.returnType, "result", "machine") << ";\n";
    }

    source << "}\n\n";
}

void writeExplicitProperty(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadString& owner,
    const BindingProperty& property,
    const NomadIndex slot
) {
    const auto suffix = accessorSuffix(property.name);
    const auto cpp = valueCppType(model, property.type);
    const auto structValue = type.kind == BindingTypeKind::Struct;
    const auto position = std::to_string(slot);
    if (property.readable) {
        const auto qualifier = NomadString(structValue ? "" : " const");
        const auto parameters = bindingParameters();
        writeSignature(header, "[[nodiscard]] " + cpp + " ", "get" + suffix, parameters, qualifier + ";\n", 4);
        writeSignature(source, cpp + " ", owner + "::get" + suffix, parameters, qualifier + " {\n");
        source << "    const auto& adapter = bind(*machine.getRuntime());\n";
        if (structValue && !type.referenceSlots.empty()) {
            source << "    adapter.validateStructStorage(m_values);\n";
        }

        source << "    const nomad::Interpreter interpreter(machine);\n";
        if (structValue) {
            writeCall(source, "const auto value = ", "interpreter.runStructMethod",
                {"*adapter.getType().asStructType()", "m_values",
                 "adapter.getPropertyBinding(" + position + ").getterId", "{}"});
        } else {
            writeCall(source, "const auto value = ", "nomad::ObjectTypeWrapper::getPropertyValue",
                {"adapter", "interpreter", position});
        }

        source << "\n    return " << convertedResult(model, property.type, "value", "machine") << ";\n}\n\n";
        if (findEnum(model, property.type) != nullptr) {
            writeSignature(header, "[[nodiscard]] nomad::NomadInteger ", "get" + suffix + "AsInteger",
                parameters, qualifier + ";\n", 4);
            writeSignature(source, "nomad::NomadInteger ", owner + "::get" + suffix + "AsInteger",
                parameters, qualifier + " {\n");
            source << "    return " << typeIdentifier(property.type) << "ToInteger(get" << suffix
                << "(machine));\n}\n\n";
        }
    }

    if (property.writable) {
        auto parameters = bindingParameters();
        parameters.emplace_back(parameterCppType(model, property.type), "valueArgument");
        writeSignature(header, "void ", "set" + suffix, parameters, ";\n", 4);
        writeSignature(source, "void ", owner + "::set" + suffix, parameters, " {\n");
        source << "    const auto& adapter = bind(*machine.getRuntime());\n";
        if (structValue && !type.referenceSlots.empty()) {
            source << "    adapter.validateStructStorage(m_values);\n";
        }

        source << "    const nomad::Interpreter interpreter(machine);\n";
        const BindingField field{"value", property.type};
        writeObjectArgument(source, model, field);
        source << "    const auto value = " << makeArgument(model, field,
            "adapter.getPropertyBinding(" + position + ").valueType", "machine") << ";\n";
        if (structValue) {
            writeCall(source, "(void)", "interpreter.runStructMethod",
                {"*adapter.getType().asStructType()", "m_values",
                 "adapter.getPropertyBinding(" + position + ").setterId", "{&value, 1}"});
        } else {
            source << "    nomad::ObjectTypeWrapper::setPropertyValue(adapter, interpreter, " << position << ", value);\n";
        }

        source << "}\n\n";
    }
}

void writeStructField(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadString& owner,
    const BindingField& field,
    const NomadIndex slot
) {
    const auto layout = std::ranges::find(type.layout->fields, field.name, &BindingStorageField::name);
    if (layout == type.layout->fields.end()) {
        generatorError("missing storage field '" + type.name + "." + field.name + "'");
    }

    const auto suffix = accessorSuffix(field.name);
    const auto cpp = valueCppType(model, field.type);
    const auto enumeration = findEnum(model, field.type) != nullptr;
    const auto scalar = isPrimitive(field.type) || enumeration;
    const auto storage = "m_values[" + std::to_string(layout->offset) + "]";
    const auto getterParameters = scalar ? CppParameters{} : bindingParameters();
    writeSignature(header, "[[nodiscard]] " + cpp + " ", "get" + suffix, getterParameters, " const;\n", 4);
    writeSignature(source, cpp + " ", owner + "::get" + suffix, getterParameters, " const {\n");
    if (field.type == STRING_TYPE_NAME) {
        source << "    const auto* value = " << storage << ".getStringObject();\n"
            "    if (value == nullptr) {\n"
            "        throw nomad::NomadException(\"Binding value: string field is unbound or moved-from\");\n"
            "    }\n\n    return value->getString();\n";
    } else if (scalar) {
        const auto category = field.type == FLOAT_TYPE_NAME ? "Float" : field.type == BOOLEAN_TYPE_NAME ? "Boolean" : "Integer";
        const auto value = storage + ".get" + category + "Value()";
        source << "    return " << (enumeration ? typeIdentifier(field.type) + "FromInteger(" + value + ")" : value) << ";\n";
    } else {
        source << "    const auto& adapter = bind(*machine.getRuntime());\n"
            "    const nomad::InterpreterValue value(adapter.getVariableBinding(" << slot << ").valueType,\n"
            "        getStorage().subspan(" << layout->offset << ", " << layout->size << "));\n\n"
            "    return " << convertedResult(model, field.type, "value", "machine") << ";\n";
    }

    source << "}\n\n";
    auto setterParameters = getterParameters;
    setterParameters.emplace_back(parameterCppType(model, field.type), "valueArgument");
    writeSignature(header, "void ", "set" + suffix, setterParameters, ";\n", 4);
    writeSignature(source, "void ", owner + "::set" + suffix, setterParameters, " {\n");
    if (field.type == STRING_TYPE_NAME) {
        source << "    const nomad::RuntimeValue value(valueArgument);\n"
            "    " << storage << ".freeObjectValue();\n"
            "    " << storage << " = value;\n";
    } else if (scalar) {
        const auto category = field.type == FLOAT_TYPE_NAME ? "Float" : field.type == BOOLEAN_TYPE_NAME ? "Boolean" : "Integer";
        source << "    " << storage << ".set" << category << "Value("
            << (enumeration ? typeIdentifier(field.type) + "ToInteger(valueArgument)" : "valueArgument") << ");\n";
    } else {
        source << "    const auto& adapter = bind(*machine.getRuntime());\n";
        const BindingField parameter{"value", field.type};
        writeObjectArgument(source, model, parameter);
        source << "    const auto value = " << makeArgument(model, parameter,
            "adapter.getVariableBinding(" + std::to_string(slot) + ").valueType", "machine") << ";\n"
            "    std::array<nomad::RuntimeValue, " << layout->size << "> scratch{};\n"
            "    value.getType()->assignValue(value.getStorage().data(), m_values.data() + "
            << layout->offset << ", scratch.data());\n";
    }

    source << "}\n\n";
    if (enumeration) {
        writeSignature(header, "[[nodiscard]] nomad::NomadInteger ", "get" + suffix + "AsInteger", {}, " const;\n", 4);
        source << "nomad::NomadInteger " << owner << "::get" << suffix << "AsInteger() const {\n"
            "    return " << storage << ".getIntegerValue();\n}\n\n";
        const CppParameters integer{{"nomad::NomadInteger", "valueArgument"}};
        writeSignature(header, "void ", "set" + suffix, integer, ";\n", 4);
        writeSignature(source, "void ", owner + "::set" + suffix, integer, " {\n");
        source << "    " << storage << ".setIntegerValue(valueArgument);\n}\n\n";
    }
}

void writeStructValue(
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadIndex index,
    std::ostream& header,
    std::ostream& source
) {
    if (!type.layout.has_value()) {
        generatorError("missing complete struct layout for '" + type.name + "'");
    }

    const auto name = typeIdentifier(type.name);
    const auto slots = std::to_string(type.layout->size);
    const auto contractName = "typeContract" + std::to_string(index);
    writeTypeContract(model, type, contractName, source);
    header << "class " << name << " final {\npublic:\n";
    if (type.referenceSlots.empty()) {
        header << "    " << name << "() = default;\n";
    } else {
        header << "    " << name << "(const " << name << "& other) noexcept;\n"
            "    " << name << "(" << name << "&& other) noexcept;\n"
            "    " << name << "& operator=(const " << name << "& other) noexcept;\n"
            "    " << name << "& operator=(" << name << "&& other) noexcept;\n"
            "    ~" << name << "();\n";
        source << name << "::" << name << "(const " << name << "& other) noexcept:\n"
            "    m_values(other.m_values)\n{\n";
        for (const auto offset : type.referenceSlots) {
            source << "    nomad::addRef(m_values[" << offset << "].getObjectValue());\n";
        }

        source << "}\n\n" << name << "::" << name << "(" << name << "&& other) noexcept:\n"
            "    m_values(std::exchange(other.m_values, std::array<nomad::RuntimeValue, " << slots << ">{}))\n{}\n\n"
            << name << "& " << name << "::operator=(const " << name << "& other) noexcept {\n"
            "    if (this != &other) {\n        " << name << " copy(other);\n"
            "        m_values.swap(copy.m_values);\n    }\n\n    return *this;\n}\n\n"
            << name << "& " << name << "::operator=(" << name << "&& other) noexcept {\n"
            "    if (this != &other) {\n";
        for (const auto offset : type.referenceSlots) {
            source << "        m_values[" << offset << "].freeObjectValue();\n";
        }

        source << "\n        m_values = std::exchange(other.m_values, std::array<nomad::RuntimeValue, "
            << slots << ">{});\n    }\n\n    return *this;\n}\n\n"
            << name << "::~" << name << "() {\n";
        for (const auto offset : type.referenceSlots) {
            source << "    m_values[" << offset << "].freeObjectValue();\n";
        }

        source << "}\n\n";
    }

    for (const auto& value : CppParameters{
        {"const nomad::InterpreterValue&", "value"},
        {"std::span<const nomad::RuntimeValue>", "storage"}
    }) {
        auto parameters = bindingParameters();
        parameters.push_back(value);
        writeSignature(header, "", name, parameters, ";\n", 4);
        writeSignature(source, "", name + "::" + name, parameters, " {\n");
        source << "    const auto& adapter = bind(*machine.getRuntime());\n";
        if (value.second == "value") {
            source << "    if (value.getType() != &adapter.getType()) {\n"
                "        throw nomad::NomadException(\"Binding value: struct belongs to another type or runtime\");\n"
                "    }\n\n    const auto storage = value.getStorage();\n";
        }

        source << "    adapter.validateStructStorage(storage);\n";
        if (type.layout->size != 0) {
            source << "    std::copy(storage.begin(), storage.end(), m_values.begin());\n";
        }

        for (const auto offset : type.referenceSlots) {
            source << "    nomad::addRef(m_values[" << offset << "].getObjectValue());\n";
        }

        source << "}\n\n";
    }

    header << "    [[nodiscard]] static nomad::TypeReference typeReference();\n"
        "    [[nodiscard]] static const nomad::TypeAdapter& bind(nomad::Runtime& runtime);\n"
        "    [[nodiscard]] nomad::InterpreterValue toValue(nomad::VirtualMachine& machine) const;\n"
        "    [[nodiscard]] std::span<const nomad::RuntimeValue> getStorage() const noexcept;\n"
        "    [[nodiscard]] nomad::RuntimeValue* getReference() noexcept;\n"
        "    [[nodiscard]] const nomad::RuntimeValue* getReference() const noexcept;\n";
    source << "nomad::TypeReference " << name << "::typeReference() {\n    return {\"" << type.name << "\"};\n}\n\n"
        "const nomad::TypeAdapter& " << name << "::bind(nomad::Runtime& runtime) {\n"
        "    return runtime.getScriptBindings().getTypeAdapter(" << contractName << "());\n}\n\n"
        "nomad::InterpreterValue " << name << "::toValue(nomad::VirtualMachine& machine) const {\n"
        "    const auto& adapter = bind(*machine.getRuntime());\n"
        "    adapter.validateStructStorage(m_values);\n\n"
        "    return nomad::InterpreterValue(&adapter.getType(), m_values);\n}\n\n"
        "std::span<const nomad::RuntimeValue> " << name << "::getStorage() const noexcept {\n"
        "    return m_values;\n}\n\n"
        "nomad::RuntimeValue* " << name << "::getReference() noexcept {\n    return m_values.data();\n}\n\n"
        "const nomad::RuntimeValue* " << name << "::getReference() const noexcept {\n    return m_values.data();\n}\n\n";
    writeExplicitConstructors(header, source, model, type, name);
    for (auto slot = NomadIndex{0}; slot < type.fields.size(); ++slot) {
        writeStructField(header, source, model, type, name, type.fields[slot], slot);
    }

    for (auto slot = NomadIndex{0}; slot < type.properties.size(); ++slot) {
        writeExplicitProperty(header, source, model, type, name, type.properties[slot], slot);
    }

    for (auto slot = NomadIndex{0}; slot < type.methods.size(); ++slot) {
        writeExplicitMethod(header, source, model, type, name, type.methods[slot], slot);
    }

    header << "\nprivate:\n    std::array<nomad::RuntimeValue, " << slots << "> m_values{};\n};\n\n";
}

void writeObjectField(
    std::ostream& header,
    std::ostream& source,
    const BindingModel& model,
    const NomadString& owner,
    const BindingField& field,
    const NomadIndex slot
) {
    const auto suffix = accessorSuffix(field.name);
    const auto cpp = valueCppType(model, field.type);
    const auto position = std::to_string(slot);
    const auto parameters = bindingParameters();
    writeSignature(header, "[[nodiscard]] " + cpp + " ", "get" + suffix, parameters, " const;\n", 4);
    writeSignature(source, cpp + " ", owner + "::get" + suffix, parameters, " const {\n");
    source << "    const auto value = nomad::ObjectTypeWrapper::getVariableValue(bind(*machine.getRuntime()), " << position << ");\n\n"
        "    return " << convertedResult(model, field.type, "value", "machine") << ";\n}\n\n";
    auto setter = parameters;
    setter.emplace_back(parameterCppType(model, field.type), "valueArgument");
    writeSignature(header, "void ", "set" + suffix, setter, ";\n", 4);
    writeSignature(source, "void ", owner + "::set" + suffix, setter, " {\n");
    source << "    const auto& adapter = bind(*machine.getRuntime());\n";
    const BindingField parameter{"value", field.type};
    writeObjectArgument(source, model, parameter);
    source << "    const auto value = " << makeArgument(model, parameter,
        "adapter.getVariableBinding(" + position + ").valueType", "machine") << ";\n"
        "    nomad::ObjectTypeWrapper::setVariableValue(adapter, " << position << ", value);\n}\n\n";
    if (findEnum(model, field.type) != nullptr) {
        writeSignature(header, "[[nodiscard]] nomad::NomadInteger ", "get" + suffix + "AsInteger",
            parameters, " const;\n", 4);
        writeSignature(source, "nomad::NomadInteger ", owner + "::get" + suffix + "AsInteger",
            parameters, " const {\n");
        source << "    return " << typeIdentifier(field.type) << "ToInteger(get" << suffix << "(machine));\n}\n\n";
        auto integer = parameters;
        integer.emplace_back("nomad::NomadInteger", "valueArgument");
        writeSignature(header, "void ", "set" + suffix, integer, ";\n", 4);
        writeSignature(source, "void ", owner + "::set" + suffix, integer, " {\n");
        source << "    set" << suffix << "(machine, " << typeIdentifier(field.type) << "FromInteger(valueArgument));\n}\n\n";
    }
}

void writeTypeWrapper(
    const BindingModel& model,
    const BindingWrapperType& type,
    const NomadIndex index,
    std::ostream& header,
    std::ostream& source
) {
    if (type.kind == BindingTypeKind::Struct) {
        writeStructValue(model, type, index, header, source);

        return;
    }

    const auto name = typeIdentifier(type.name);
    const auto contractName = "typeContract" + std::to_string(index);
    writeTypeContract(model, type, contractName, source);
    header << "class " << name << " final : public nomad::ObjectTypeWrapper {\npublic:\n";
    auto parameters = bindingParameters();
    parameters.emplace_back("nomad::NomadObject*", "object");
    writeSignature(header, "", name, parameters, ";\n", 4);
    writeSignature(source, "", name + "::" + name, parameters, ":\n");
    source << "    nomad::ObjectTypeWrapper(bind(*machine.getRuntime()), object)\n{}\n\n";
    header << "    [[nodiscard]] static nomad::TypeReference typeReference();\n"
        "    [[nodiscard]] static const nomad::TypeAdapter& bind(nomad::Runtime& runtime);\n"
        "    [[nodiscard]] nomad::InterpreterValue toValue(nomad::VirtualMachine& machine) const;\n";
    source << "nomad::TypeReference " << name << "::typeReference() {\n    return {\"" << type.name << "\"};\n}\n\n"
        "const nomad::TypeAdapter& " << name << "::bind(nomad::Runtime& runtime) {\n"
        "    return runtime.getScriptBindings().getTypeAdapter(" << contractName << "());\n}\n\n"
        "nomad::InterpreterValue " << name << "::toValue(nomad::VirtualMachine& machine) const {\n"
        "    return nomad::ObjectTypeWrapper::getValue(bind(*machine.getRuntime()));\n}\n\n";
    writeExplicitConstructors(header, source, model, type, name);
    for (auto slot = NomadIndex{0}; slot < type.fields.size(); ++slot) {
        const auto& field = type.fields[slot];
        writeObjectField(header, source, model, name, field, slot);
    }
    for (auto slot = NomadIndex{0}; slot < type.properties.size(); ++slot) {
        const auto& property = type.properties[slot];
        writeExplicitProperty(header, source, model, type, name, property, slot);
    }
    for (auto slot = NomadIndex{0}; slot < type.methods.size(); ++slot) {
        writeExplicitMethod(header, source, model, type, name, type.methods[slot], slot);
    }
    header << "};\n\n";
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
    header << "    [[nodiscard]] static const nomad::HubAdapter& bind(nomad::Runtime& runtime);\n";
    writeSignature(source, "", name + "::" + name, bindingParameters(), ":\n");
    source << "    nomad::HubWrapper(bind(*machine.getRuntime()))\n{}\n\n"
        "const nomad::HubAdapter& " << name << "::bind(nomad::Runtime& runtime) {\n"
        "    return runtime.getScriptBindings().getHubAdapter(" << contractName << "());\n}\n\n";
    for (auto slot = NomadIndex{0}; slot < hub.variables.size(); ++slot) {
        const auto& variable = hub.variables[slot];
        writeHubAccessor(header, source, model, name, variable.name, variable.type,
            "Variable", slot, true, true);
    }
    for (auto slot = NomadIndex{0}; slot < hub.constants.size(); ++slot) {
        const auto& constant = hub.constants[slot];
        writeHubAccessor(header, source, model, name, constant.name, constant.type,
            "Constant", slot, true, false);
    }
    for (auto slot = NomadIndex{0}; slot < hub.properties.size(); ++slot) {
        const auto& property = hub.properties[slot];
        writeHubAccessor(header, source, model, name, property.name, property.type,
            "Property", slot, property.readable, property.writable);
    }
    for (auto slot = NomadIndex{0}; slot < hub.functions.size(); ++slot) {
        writeHubMethod(header, source, model, name, hub.functions[slot], slot);
    }
    header << "};\n\n";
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
    invocationParameters.push_back({"callback", type.name});
    BindingWrapperHub contract{
        type.name, {}, {{"empty", type.name}}, {},
        {{"isEmpty", {{"callback", type.name}}, BOOLEAN_TYPE_NAME},
         {"invoke", std::move(invocationParameters), type.returnType}}
    };
    if (!type.receiverType.empty()) {
        contract.functions.pop_back();
    }

    writeHubContract(model, contract, contractName, source);
    header << "class " << name << " final : public nomad::CallbackTypeWrapper {\npublic:\n";
    const auto emptyParameters = bindingParameters();
    writeSignature(header, "explicit ", name, emptyParameters, ";\n", 4);
    writeSignature(source, "", name + "::" + name, emptyParameters, ":\n");
    source << "    " << name << "(machine, nomad::ClosureRef{})\n{}\n\n";
    for (const auto& value : CppParameters{
        {"nomad::ClosureRef", "closure"},
        {"const nomad::InterpreterValue&", "value"}
    }) {
        auto parameters = emptyParameters;
        parameters.push_back(value);
        writeSignature(header, "", name, parameters, ";\n", 4);
        writeSignature(source, "", name + "::" + name, parameters, ":\n");
        source << "    nomad::CallbackTypeWrapper(bind(*machine.getRuntime()), "
            << (value.second == "closure" ? "std::move(closure)" : "value") << ")\n{}\n\n";
    }

    header << "    [[nodiscard]] static nomad::TypeReference typeReference();\n"
        "    [[nodiscard]] static const nomad::HubAdapter& bind(nomad::Runtime& runtime);\n";
    source << "nomad::TypeReference " << name << "::typeReference() {\n"
        "    return {\"" << type.name << "\"};\n}\n\n"
        "const nomad::HubAdapter& " << name << "::bind(nomad::Runtime& runtime) {\n"
        "    return runtime.getScriptBindings().getHubAdapter(" << contractName << "());\n}\n\n";
    auto parameters = bindingParameters();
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
            type.receiverType.empty() ?
                "getAdapter().getRuntime().getCallable(getAdapter().getFunctionId(1))" :
                "&getInvocationCallable()"
        );
    }

    const auto call = "nomad::CallbackTypeWrapper::invoke(machine, " +
        NomadString(type.parameters.empty() ? "{}" : "arguments") + ")";
    if (returnsValue) {
        source << "    const auto result = " << call << ";\n\n    return " <<
            convertedResult(model, type.returnType, "result", "machine") << ";\n";
    } else {
        source << "    (void)" << call << ";\n";
    }

    source << "}\n\n";
    header << "};\n\n";
}

bool hasForeignBindings(const BindingWrapperType& type) {
    return type.declaresNativeType ||
        !type.foreignProperties.empty() || !type.foreignMethods.empty() || !type.foreignConstructors.empty();
}

bool hasForeignBindings(const BindingWrapperHub& hub) {
    return !hub.foreignProperties.empty() || !hub.foreignFunctions.empty() || !hub.foreignFunctionTemplates.empty();
}

void writeForeignArguments(
    std::ostream& header,
    const BindingModel& model,
    const std::vector<BindingField>& parameters
) {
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
                << convertedResult(model, parameter.type, value, "*machine", 12) << ";\n";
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
        } else if (isArray(model, type)) {
            header << "            const auto value = nomad::makeBindingArrayValue("
                "*callable->getReturnType(), returnValue);\n";
        } else {
            header << "            const auto value = returnValue.toValue(*machine);\n";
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
            header << "            nomad::RuntimeValue result;\n"
                "            callable->getReturnType()->copyValue(&value.getValue(), &result);\n"
                "            machine->setResult(result);\n";
        }
    }
}

void writeForeignConstructorResult(std::ostream& output) {
    output << "            if (object == nullptr) {\n"
        "                throw nomad::NomadException(\"Foreign binding: constructor returned a null object\");\n"
        "            }\n\n"
        "            machine->getResult().setObjectValue(object);\n";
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
        {"nomad::Runtime&", "runtime"}, {"Function", "function"}
    }, " {\n", 4);
    header << "        nomad::binding::requireForeignCallback(function);\n"
        "        const auto& adapter = bind(runtime);\n"
        "        const auto id = " << target << ";\n"
        "        const auto* callable = &nomad::binding::requireForeign"
        << (constructor ? "Constructor" : hub ? "Function" : "Method")
        << "(runtime, id" << (hub ? "" : ", adapter.getType()") << ");\n"
        "        runtime.bindNative" << (constructor ? "Constructor" : hub ? "Function" : "Method")
        << "(id, [callable, function = std::move(function)](nomad::VirtualMachine* machine) mutable {\n";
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
        writeForeignConstructorResult(header);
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

void writeDirectNativeBindings(
    const BindingModel& model,
    const BindingWrapperType& type,
    std::ostream& header
) {
    enum class ReceiverMode {
        Constant = 1,
        Mutable,
        Either
    };

    struct MemberBinding {
        BindingCallable function;
        NomadString target;
        ReceiverMode receiverMode;
    };
    std::vector<MemberBinding> members;
    for (auto slot = NomadIndex{0}; slot < type.foreignProperties.size(); ++slot) {
        const auto& property = type.foreignProperties[slot];
        const auto target = "adapter.getPropertyBinding(" + std::to_string(slot) + ")";
        if (property.readable) {
            members.push_back({
                {"get" + accessorSuffix(property.name), {}, property.type},
                target + ".getterId",
                ReceiverMode::Constant
            });
        }

        if (property.writable) {
            members.push_back({
                {"set" + accessorSuffix(property.name), {{"value", property.type}}, VOID_TYPE_NAME},
                target + ".setterId",
                ReceiverMode::Mutable
            });
        }
    }

    for (auto slot = NomadIndex{0}; slot < type.foreignMethods.size(); ++slot) {
        members.push_back({
            type.foreignMethods[slot],
            "adapter.getMethodBinding(" + std::to_string(slot) + ").id",
            ReceiverMode::Either
        });
    }

    const auto name = typeIdentifier(type.name);
    const auto suffix = accessorSuffix(name);
    const auto conceptName = suffix + "Implementation";
    const auto hasCallableMembers = !type.foreignConstructors.empty() || !members.empty();
    const auto constructorSignature = [&](const std::vector<BindingField>& parameters) {
        auto signature = NomadString{"Native* (*)(nomad::VirtualMachine&"};
        for (const auto& parameter : parameters) {
            signature += ", " + parameterCppType(model, parameter.type);
        }

        return signature + ")";
    };
    header << "template<typename Native>\n"
        "concept " << conceptName << " =\n"
        "    nomad::binding::ForeignReceiver<Native> &&\n"
        "    std::derived_from<typename Native::TypeDescriptor, nomad::ClassType> &&\n"
        "    std::constructible_from<typename Native::TypeDescriptor, nomad::Runtime*, nomad::TypeId>";
    if (hasCallableMembers) {
        header << " &&\n    requires {\n";
    }
    for (const auto& constructor : type.foreignConstructors) {
        header << "        static_cast<" << constructorSignature(constructor) << ">(&Native::create);\n";
    }

    for (const auto& member : members) {
        const auto& function = member.function;
        auto signature = valueCppType(model, function.returnType) + " (Native::*)(nomad::VirtualMachine&";
        for (const auto& parameter : function.parameters) {
            signature += ", " + parameterCppType(model, parameter.type);
        }

        signature += ")";
        const auto method = ">(&Native::" + function.name + ");";
        if (member.receiverMode == ReceiverMode::Either) {
            header << "        requires (\n"
                "            requires { static_cast<" << signature << method << " } ||\n"
                "            requires { static_cast<" << signature << " const" << method << " }\n"
                "        );\n";
        } else {
            header << "        static_cast<" << signature
                << (member.receiverMode == ReceiverMode::Constant ? " const" : "") << method << "\n";
        }
    }

    header << (hasCallableMembers ? "    };\n\n" : ";\n\n")
        << "template<" << conceptName << " Native>\n"
        "void register" << suffix << "Type(nomad::Runtime& runtime) {\n"
        "    if (!runtime.registerNativeClassFactory(" << name << "::typeReference().name,\n"
        "        [](nomad::Runtime* owner, nomad::TypeId id) {\n"
        "            return std::make_unique<typename Native::TypeDescriptor>(owner, id);\n"
        "        }\n"
        "    )) {\n"
        "        throw nomad::NomadException(\"Foreign binding: cannot register native backing for "
        << type.name << "\");\n"
        "    }\n"
        "}\n\n"
        "template<" << conceptName << " Native>\n"
        "void bind" << suffix << "Members(nomad::Runtime& runtime) {\n";
    if (hasCallableMembers) {
        header << "    const auto& adapter = " << name << "ForeignBindings::bind(runtime);\n";
    } else {
        header << "    (void)" << name << "ForeignBindings::bind(runtime);\n";
    }
    for (auto slot = NomadIndex{0}; slot < type.foreignConstructors.size(); ++slot) {
        const auto& constructor = type.foreignConstructors[slot];
        header << "    {\n"
            "        const auto id = adapter.getConstructorId(" << slot << ");\n"
            "        const auto* callable = &nomad::binding::requireForeignConstructor(runtime, id, adapter.getType());\n"
            "        runtime.bindNativeConstructor(id, [callable](nomad::VirtualMachine* machine) {\n";
        writeForeignArguments(header, model, constructor);
        header << "            const auto factory = static_cast<" << constructorSignature(constructor)
            << ">(&Native::create);\n"
            "            auto* object = factory(*machine";
        for (const auto& parameter : constructor) {
            header << ", " << parameterName(parameter);
        }

        header << ");\n";
        writeForeignConstructorResult(header);
        header << "        });\n    }\n\n";
    }

    for (const auto& member : members) {
        const auto& function = member.function;
        header << "    {\n"
            "        const auto id = " << member.target << ";\n"
            "        const auto* callable = &nomad::binding::requireForeignMethod(runtime, id, adapter.getType());\n"
            "        runtime.bindNativeMethod(id, [callable](nomad::VirtualMachine* machine) {\n"
            "            " << (member.receiverMode == ReceiverMode::Constant ? "const " : "")
            << "auto* receiver = dynamic_cast<Native*>(machine->getThis());\n"
            "            if (receiver == nullptr) {\n"
            "                throw nomad::NomadException(\"Foreign binding: incompatible native receiver for "
            << type.name << "\");\n"
            "            }\n\n";
        writeForeignArguments(header, model, function.parameters);
        header << (function.returnType == VOID_TYPE_NAME ? "            " : "            auto returnValue = ")
            << "receiver->" << function.name << "(*machine";
        for (const auto& parameter : function.parameters) {
            header << ", " << parameterName(parameter);
        }

        header << ");\n";
        if (function.returnType != VOID_TYPE_NAME) {
            writeForeignResult(header, model, function.returnType);
        }

        header << "        });\n    }\n\n";
    }

    header << "}\n\n";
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
        "    [[nodiscard]] static const nomad::TypeAdapter& bind(nomad::Runtime& runtime);\n\n";
    source << "const nomad::TypeAdapter& " << name << "::bind(nomad::Runtime& runtime) {\n"
        "    return runtime.getScriptBindings().getTypeAdapter(" << contractName << "());\n}\n\n";
    if (type.nativeBacked) {
        header << "};\n\n";
        writeDirectNativeBindings(model, type, header);

        return;
    }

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
    const BindingWrapperHub contract{
        hub.name, {}, {}, hub.foreignProperties, hub.foreignFunctions, {}, {}, hub.foreignFunctionTemplates
    };
    writeHubContract(model, contract, contractName, source);
    header << "class " << name << " final {\npublic:\n"
        "    [[nodiscard]] static const nomad::HubAdapter& bind(nomad::Runtime& runtime);\n\n";
    source << "const nomad::HubAdapter& " << name << "::bind(nomad::Runtime& runtime) {\n"
        "    return runtime.getScriptBindings().getHubAdapter(" << contractName << "());\n}\n\n";
    writeForeignProperties(header, model, hub.foreignProperties, true);
    for (auto slot = NomadIndex{0}; slot < hub.foreignFunctions.size(); ++slot) {
        const auto& function = hub.foreignFunctions[slot];
        writeForeignBinder(header, model, "bind" + accessorSuffix(function.name), function,
            "adapter.getFunctionId(" + std::to_string(slot) + ")", true);
    }

    for (auto slot = NomadIndex{0}; slot < hub.foreignFunctionTemplates.size(); ++slot) {
        const auto& function = hub.foreignFunctionTemplates[slot];
        header << "    template<typename Function>\n"
            "        requires nomad::binding::ForeignCallback<Function, nomad::NativeFunctionFn, "
            "const std::vector<const nomad::Type*>&, const std::vector<nomad::Parameter>&, const nomad::Type*>\n";
        writeSignature(header, "static void ", "bind" + accessorSuffix(function.name) + "Factory",
            {{"nomad::Runtime&", "runtime"}, {"Function", "function"}}, " {\n", 4);
        header << "        nomad::binding::requireForeignCallback(function);\n"
            "        runtime.bindNativeFunctionTemplate(\n"
            "            bind(runtime).getFunctionTemplateId(" << slot << "),\n"
            "            std::move(function)\n"
            "        );\n    }\n\n";
    }

    header << "};\n\n";
}

void writeHubInstance(
    const BindingModel& model,
    const BindingWrapperHub& hub,
    std::ostream& header
) {
    const auto prefix = accessorSuffix(typeIdentifier(hub.name));
    const auto name = prefix + "HubInstance";
    const auto conceptName = prefix + "HubImplementation";
    struct MemberBinding {
        BindingCallable function;
        NomadString target;
        bool constant;
        bool acceptsConstant = false;
    };
    std::vector<MemberBinding> members;
    for (auto slot = NomadIndex{0}; slot < hub.foreignProperties.size(); ++slot) {
        const auto& property = hub.foreignProperties[slot];
        const auto target = "adapter.getPropertyBinding(" + std::to_string(slot) + ")";
        if (property.readable) {
            members.push_back({
                {"get" + accessorSuffix(property.name), {}, property.type},
                target + ".getterId",
                true
            });
        }

        if (property.writable) {
            members.push_back({
                {"set" + accessorSuffix(property.name), {{"value", property.type}}, VOID_TYPE_NAME},
                target + ".setterId",
                false
            });
        }
    }

    for (auto slot = NomadIndex{0}; slot < hub.foreignFunctions.size(); ++slot) {
        members.push_back({
            hub.foreignFunctions[slot],
            "adapter.getFunctionId(" + std::to_string(slot) + ")",
            false,
            true
        });
    }

    header << "template<typename Native>\n"
        "concept " << conceptName << " = std::destructible<Native>";
    const auto hasSignatures = !members.empty() || !hub.foreignFunctionTemplates.empty();
    if (hasSignatures) {
        header << " &&\n    requires {\n";
    }

    for (const auto& member : members) {
        const auto& function = member.function;
        auto signature = valueCppType(model, function.returnType) + " (Native::*)(nomad::VirtualMachine&";
        for (const auto& parameter : function.parameters) {
            signature += ", " + parameterCppType(model, parameter.type);
        }

        signature += ")";
        const auto method = ">(&Native::" + function.name + ");";
        if (member.acceptsConstant) {
            header << "        requires (\n"
                "            requires { static_cast<" << signature << method << " } ||\n"
                "            requires { static_cast<" << signature << " const" << method << " }\n"
                "        );\n";
        } else {
            header << "        static_cast<" << signature << (member.constant ? " const" : "") << method << "\n";
        }
    }

    for (const auto& function : hub.foreignFunctionTemplates) {
        header << "        static_cast<nomad::NativeFunctionFn (Native::*)("
            "const std::vector<const nomad::Type*>&, const std::vector<nomad::Parameter>&, const nomad::Type*)>"
            "(&Native::create" << accessorSuffix(function.name) << "Specialization);\n";
    }

    header << (hasSignatures ? "    };\n\n" : ";\n\n")
        << "template<" << conceptName << " Native>\n"
        "class " << name << " final : public nomad::Hub {\npublic:\n"
        "    [[nodiscard]] static " << name << "& getInstance(nomad::Runtime& runtime) {\n"
        "        auto* instance = dynamic_cast<" << name
        << "*>(runtime.getMutableHub(runtime.getHubId(\"" << hub.name << "\")));\n"
        "        if (instance == nullptr) {\n"
        "            throw nomad::NomadException(\"Hub singleton '" << hub.name
        << "' has no registered native adapter\");\n"
        "        }\n\n"
        "        return *instance;\n"
        "    }\n\n"
        "    template<typename Factory>\n"
        "        requires std::invocable<Factory&> &&\n"
        "            std::same_as<std::invoke_result_t<Factory&>, std::unique_ptr<Native>>\n"
        "    [[nodiscard]] static " << name << "& registerInstance(nomad::Runtime& runtime, Factory factory) {\n"
        "        if (runtime.getHubId(\"" << hub.name << "\").isValid()) {\n"
        "            auto& instance = getInstance(runtime);\n"
        "            (void)instance.getNative();\n\n"
        "            return instance;\n"
        "        }\n\n"
        "        auto instance = std::unique_ptr<" << name << ">(new " << name << ");\n"
        "        auto* result = instance.get();\n"
        "        if (runtime.registerHub(std::move(instance)).isInvalid()) {\n"
        "            throw nomad::NomadException(\"Cannot register hub singleton '" << hub.name << "'\");\n"
        "        }\n\n"
        "        result->m_native = std::invoke(factory);\n"
        "        (void)result->getNative();\n\n"
        "        return *result;\n"
        "    }\n\n"
        "    [[nodiscard]] Native& getNative() {\n"
        "        if (m_native == nullptr) {\n"
        "            throw nomad::NomadException(\"Hub singleton '" << hub.name
        << "' has no active native implementation\");\n"
        "        }\n\n"
        "        return *m_native;\n"
        "    }\n\n"
        "    void shutdown() noexcept override {\n"
        "        m_native.reset();\n"
        "    }\n\n"
        "private:\n"
        "    " << name << "(): nomad::Hub(\"" << hub.name << "\", nomad::HubMode::Opened) {}\n\n"
        "    std::unique_ptr<Native> m_native;\n"
        "};\n\n"
        "template<" << conceptName << " Native>\n"
        "void bind" << prefix << "HubMembers(nomad::Runtime& runtime) {\n";
    if (hasForeignBindings(hub)) {
        header << "    const auto& adapter = " << typeIdentifier(hub.name) << "ForeignBindings::bind(runtime);\n";
    } else {
        header << "    (void)" << typeIdentifier(hub.name) << "Hub::bind(runtime);\n";
    }

    for (const auto& member : members) {
        const auto& function = member.function;
        header << "    {\n"
            "        const auto id = " << member.target << ";\n"
            "        const auto* callable = &nomad::binding::requireForeignFunction(runtime, id);\n"
            "        runtime.bindNativeFunction(id, [callable](nomad::VirtualMachine* machine) {\n"
            "            " << (member.constant ? "const " : "") << "auto& receiver = "
            << name << "<Native>::getInstance(*machine->getRuntime()).getNative();\n";
        writeForeignArguments(header, model, function.parameters);
        header << (function.returnType == VOID_TYPE_NAME ? "            " : "            auto returnValue = ")
            << "receiver." << function.name << "(*machine";
        for (const auto& parameter : function.parameters) {
            header << ", " << parameterName(parameter);
        }

        header << ");\n";
        if (function.returnType != VOID_TYPE_NAME) {
            writeForeignResult(header, model, function.returnType);
        }

        header << "        });\n    }\n\n";
    }

    for (auto slot = NomadIndex{0}; slot < hub.foreignFunctionTemplates.size(); ++slot) {
        const auto& function = hub.foreignFunctionTemplates[slot];
        header << "    runtime.bindNativeFunctionTemplate(adapter.getFunctionTemplateId(" << slot << "),\n"
            "        [&runtime](const std::vector<const nomad::Type*>& arguments,\n"
            "            const std::vector<nomad::Parameter>& parameters, const nomad::Type* returnType) {\n"
            "            return " << name << "<Native>::getInstance(runtime).getNative().create"
            << accessorSuffix(function.name) << "Specialization(arguments, parameters, returnType);\n"
            "        }\n    );\n";
    }

    header << "}\n\n";
}

void writeRequiredImplementation(
    const BindingModel& model,
    const NomadString& owner,
    const BindingCallable& function,
    const NomadString& target,
    const bool hub,
    const bool constructor,
    std::ostream& header,
    std::ostream& moduleSource
) {
    const auto name = function.name;
    const auto result = constructor ? "nomad::NomadObject*" : valueCppType(model, function.returnType);
    CppParameters parameters{{"nomad::VirtualMachine&", "machine"}};
    if (!hub && !constructor) {
        parameters.emplace_back("const " + typeIdentifier(owner) + "&", "receiver");
    }

    const auto arguments = valueParameters(model, function.parameters);
    parameters.insert(parameters.end(), arguments.begin(), arguments.end());
    writeSignature(header, "static " + NomadString(result) + " ", name, parameters, ";\n", 4);
    moduleSource << "    {\n"
        "        const auto& adapter = " << typeIdentifier(owner) << "ForeignBindings::bind(runtime);\n"
        "        const auto id = " << target << ";\n"
        "        const auto* callable = &nomad::binding::requireForeign"
        << (constructor ? "Constructor" : hub ? "Function" : "Method")
        << "(runtime, id" << (hub ? "" : ", adapter.getType()") << ");\n"
        "        runtime.bindNative" << (constructor ? "Constructor" : hub ? "Function" : "Method")
        << "(id, [callable](nomad::VirtualMachine* machine) {\n";
    writeForeignArguments(moduleSource, model, function.parameters);
    if (!hub && !constructor) {
        moduleSource << "            const " << typeIdentifier(owner) << " receiver(*machine, machine->getThis());\n";
    }

    moduleSource << (constructor ? "            auto* object = " :
        function.returnType == VOID_TYPE_NAME ? "            " : "            auto returnValue = ")
        << typeIdentifier(owner) << "ForeignImplementation::" << name << "(*machine";
    if (!hub && !constructor) {
        moduleSource << ", receiver";
    }

    for (const auto& parameter : function.parameters) {
        moduleSource << ", " << parameterName(parameter);
    }

    moduleSource << ");\n";
    if (constructor) {
        writeForeignConstructorResult(moduleSource);
    } else if (function.returnType != VOID_TYPE_NAME) {
        writeForeignResult(moduleSource, model, function.returnType);
    }

    moduleSource << "        });\n    }\n\n";
}

void writeRequiredProperties(
    const BindingModel& model,
    const NomadString& owner,
    const std::vector<BindingProperty>& properties,
    const bool hub,
    std::ostream& header,
    std::ostream& moduleSource
) {
    for (auto slot = NomadIndex{0}; slot < properties.size(); ++slot) {
        const auto& property = properties[slot];
        const auto target = "adapter.getPropertyBinding(" + std::to_string(slot) + ")";
        if (property.readable) {
            writeRequiredImplementation(model, owner,
                {"get" + accessorSuffix(property.name), {}, property.type},
                target + ".getterId", hub, false, header, moduleSource);
        }

        if (property.writable) {
            writeRequiredImplementation(model, owner,
                {"set" + accessorSuffix(property.name), {{"value", property.type}}, VOID_TYPE_NAME},
                target + ".setterId", hub, false, header, moduleSource);
        }
    }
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
        addCallable(model, members, typeNames, type.name, {"invoke", type.parameters, type.returnType}, false);
    }

    for (const auto& type : model.types) {
        const auto name = typeIdentifier(type.name);
        if (!names.insert(name).second || name == "bind" || name == "create" || name == "typeReference") {
            generatorError("C++ wrapper type name collision: '" + name + "'");
        }
        if (type.kind != BindingTypeKind::Class && type.kind != BindingTypeKind::Struct) {
            generatorError("invalid wrapper kind for '" + type.name + "'");
        }
        if (type.nativeBacked) {
            if (type.kind != BindingTypeKind::Class) {
                generatorError("direct native bindings require a class type");
            }

            const auto suffix = accessorSuffix(name);
            for (const auto& generated : {
                suffix + "Implementation", "register" + suffix + "Type", "bind" + suffix + "Members"
            }) {
                if (!names.insert(generated).second) {
                    generatorError("C++ direct native binding name collision: '" + generated + "'");
                }
            }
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
        std::set<NomadString> constructors;
        for (const auto& constructor : type.constructors) {
            std::set<NomadString> parameters;
            NomadString signature;
            for (const auto& parameter : constructor) {
                requireValueType(model, parameter.type);
                signature += valueCppType(model, parameter.type) + ",";
                if (!parameters.insert(parameterName(parameter)).second) {
                    generatorError("C++ constructor parameter name collision for '" + type.name + "'");
                }
            }

            if (!constructors.insert(signature).second) {
                generatorError("C++ constructor overload signature collision for '" + type.name + "'");
            }
        }

        if (hasForeignBindings(type)) {
            const auto foreignName = name + "ForeignBindings";
            if (
                !names.insert(foreignName).second ||
                (!type.nativeBacked && !names.insert(name + "ForeignImplementation").second) ||
                type.kind != BindingTypeKind::Class
            ) {
                generatorError("invalid or conflicting foreign class binding '" + type.name + "'");
            }

            if (type.nativeBacked) {
                continue;
            }

            auto foreignMembers = reservedMembers(foreignName);
            for (const auto& property : type.foreignProperties) {
                if (property.readable) {
                    addCallable(model, foreignMembers, typeNames, type.name,
                        {"bindGet" + accessorSuffix(property.name), {}, property.type}, false);
                }

                if (property.writable) {
                    addCallable(model, foreignMembers, typeNames, type.name,
                        {"bindSet" + accessorSuffix(property.name), {{"value", property.type}}, VOID_TYPE_NAME}, false);
                }
            }

            for (const auto& method : type.foreignMethods) {
                auto binder = method;
                binder.name = "bind" + accessorSuffix(method.name);
                addCallable(model, foreignMembers, typeNames, type.name, binder, false);
            }

            for (const auto& constructor : type.foreignConstructors) {
                addCallable(model, foreignMembers, typeNames, type.name,
                    {"bindConstructor", constructor, VOID_TYPE_NAME}, false);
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

        const auto instanceName = accessorSuffix(typeIdentifier(hub.name)) + "HubInstance";
        const auto instancePrefix = accessorSuffix(typeIdentifier(hub.name));
        if (
            !names.insert(instanceName).second ||
            !names.insert(instancePrefix + "HubImplementation").second ||
            !names.insert("bind" + instancePrefix + "HubMembers").second
        ) {
            generatorError("C++ hub singleton name collision: '" + instanceName + "'");
        }

        auto instanceMembers = reservedMembers(instanceName);
        instanceMembers.names.insert("getInstance");
        instanceMembers.names.insert("registerInstance");
        for (const auto& property : hub.foreignProperties) {
            addAccessor(
                model, instanceMembers, typeNames, hub.name,
                property.name, property.type, property.readable, property.writable
            );
        }

        for (const auto& function : hub.foreignFunctions) {
            addCallable(model, instanceMembers, typeNames, hub.name, function, false);
        }

        if (hasForeignBindings(hub)) {
            const auto foreignName = typeIdentifier(hub.name) + "ForeignBindings";
            if (
                !names.insert(foreignName).second ||
                !names.insert(typeIdentifier(hub.name) + "ForeignImplementation").second
            ) {
                generatorError("C++ foreign hub binding name collision: '" + foreignName + "'");
            }

            auto foreignMembers = reservedMembers(foreignName);
            for (const auto& property : hub.foreignProperties) {
                if (property.readable) {
                    addCallable(model, foreignMembers, typeNames, hub.name,
                        {"bindGet" + accessorSuffix(property.name), {}, property.type}, false);
                }

                if (property.writable) {
                    addCallable(model, foreignMembers, typeNames, hub.name,
                        {"bindSet" + accessorSuffix(property.name), {{"value", property.type}}, VOID_TYPE_NAME}, false);
                }
            }

            for (const auto& function : hub.foreignFunctions) {
                auto binder = function;
                binder.name = "bind" + accessorSuffix(function.name);
                addCallable(model, foreignMembers, typeNames, hub.name, binder, false);
            }

            for (const auto& function : hub.foreignFunctionTemplates) {
                const auto binder = "bind" + accessorSuffix(function.name) + "Factory";
                if (!foreignMembers.names.insert(binder).second || typeNames.contains(binder)) {
                    generatorError("C++ foreign template factory name collision in '" + hub.name + "." + function.name + "'");
                }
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
        writeHubInstance(model, model.hubs[index], header);
    }
}

void renderForeignImplementations(const BindingModel& model, std::ostream& header, std::ostream& moduleSource) {
    moduleSource << "void bindForeignImplementations(nomad::Runtime& runtime) {\n";
    for (const auto& type : model.types) {
        if (!hasForeignBindings(type) || type.nativeBacked) {
            continue;
        }

        header << "class " << typeIdentifier(type.name) << "ForeignImplementation final {\npublic:\n";
        writeRequiredProperties(model, type.name, type.foreignProperties, false, header, moduleSource);
        for (auto slot = NomadIndex{0}; slot < type.foreignMethods.size(); ++slot) {
            auto method = type.foreignMethods[slot];
            method.name = "invoke" + accessorSuffix(method.name);
            if (method.name == typeIdentifier(type.name) + "ForeignImplementation") {
                generatorError("C++ foreign implementation member name collision for '" + type.name + "'");
            }

            writeRequiredImplementation(model, type.name, method,
                "adapter.getMethodBinding(" + std::to_string(slot) + ").id", false, false, header, moduleSource);
        }

        for (auto slot = NomadIndex{0}; slot < type.foreignConstructors.size(); ++slot) {
            writeRequiredImplementation(model, type.name,
                {"construct", type.foreignConstructors[slot], VOID_TYPE_NAME},
                "adapter.getConstructorId(" + std::to_string(slot) + ")", false, true, header, moduleSource);
        }

        header << "};\n\n";
    }

    for (const auto& hub : model.hubs) {
        if (!hasForeignBindings(hub)) {
            continue;
        }

        header << "class " << typeIdentifier(hub.name) << "ForeignImplementation final {\npublic:\n";
        writeRequiredProperties(model, hub.name, hub.foreignProperties, true, header, moduleSource);
        for (auto slot = NomadIndex{0}; slot < hub.foreignFunctions.size(); ++slot) {
            auto function = hub.foreignFunctions[slot];
            function.name = "invoke" + accessorSuffix(function.name);
            if (function.name == typeIdentifier(hub.name) + "ForeignImplementation") {
                generatorError("C++ foreign implementation member name collision for '" + hub.name + "'");
            }

            writeRequiredImplementation(model, hub.name, function,
                "adapter.getFunctionId(" + std::to_string(slot) + ")", true, false, header, moduleSource);
        }

        for (auto slot = NomadIndex{0}; slot < hub.foreignFunctionTemplates.size(); ++slot) {
            const auto& function = hub.foreignFunctionTemplates[slot];
            const auto name = "create" + accessorSuffix(function.name) + "Specialization";
            writeSignature(header, "static nomad::NativeFunctionFn ", name, {
                {"const std::vector<const nomad::Type*>&", "typeArguments"},
                {"const std::vector<nomad::Parameter>&", "parameters"},
                {"const nomad::Type*", "returnType"}
            }, ";\n", 4);
            moduleSource << "    " << typeIdentifier(hub.name) << "ForeignBindings::bind"
                << accessorSuffix(function.name) << "Factory(runtime, &"
                << typeIdentifier(hub.name) << "ForeignImplementation::" << name << ");\n\n";
        }

        header << "};\n\n";
    }

    moduleSource << "}\n\n";
}

} // namespace nomad::binding
