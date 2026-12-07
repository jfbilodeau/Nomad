// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/lsp/SignatureHelp.hpp>

#include <nomad/compiler/AccessPolicy.hpp>
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/NativeDeclaration.hpp>
#include <nomad/compiler/Parser.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/script/CompositeType.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>

#include <boost/json.hpp>

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

namespace nomad {
namespace {

namespace json = boost::json;

bool isSourceParameter(const Runtime& runtime, const Parameter& parameter) {
    const auto shape = runtime.getParameterShape(parameter);
    return shape == ParameterShape::SourceFile || shape == ParameterShape::SourceFunction ||
        shape == ParameterShape::SourceLine;
}

std::vector<const Parameter*> visibleParameters(const Runtime& runtime, const Callable& callable) {
    std::vector<const Parameter*> parameters;
    for (const auto& parameter : callable.getParameters()) {
        if (!isSourceParameter(runtime, parameter)) parameters.push_back(&parameter);
    }
    return parameters;
}

NomadString typeName(const Type* type) {
    return type ? type->getRuntime()->getDeclarationName(type->getSourceTypeName()) : "unknown";
}

NomadString callableLabel(const Runtime& runtime, const Callable& callable) {
    auto label = callable.getQualifiedName();
    if (callable.getType() == CallableType::Constructor) {
        label = "new " + runtime.getDeclarationName(callable.getClassType()->getTypeName());
    }
    for (auto index = NomadIndex{0}; index < callable.getParameterCount(); ++index) {
        const auto& parameter = callable.getParameters()[index];
        if (isSourceParameter(runtime, parameter)) {
            continue;
        }

        label += " " + parameter.name + ":" + runtime.getDeclarationName(callable.getParameterTypeName(index));
    }

    const auto* constructor = runtime.getConstructor(callable.getId());

    return label + " -> " + (constructor ? typeName(constructor->getConstructedType()) :
        runtime.getDeclarationName(callable.getReturnTypeName()));
}

std::vector<const Callable*> findCallables(
    Runtime& runtime,
    CompilerContext& context,
    Tokenizer& tokens,
    const ScriptCallableBase* scope,
    const Type* declaringType,
    const std::function<const Type*(const NomadString&)>& findValueType
) {
    std::vector<const Callable*> callables;
    const auto name = tokens.next().textValue;
    if (name == "new") {
        if (!tokens.is(TokenType::Identifier)) return {};
        const Type* type = nullptr;
        const auto constructorName = tokens.currentToken().textValue;
        if (const auto count = runtime.getTypeManager().getParameterizedConstructorArgumentCount(constructorName)) {
            tokens.next();
            if (!tokens.expect("<")) return {};
            std::vector<const Type*> arguments;
            while (!tokens.endOfLine() && !tokens.is(">")) {
                const auto* argument = parser::parseType(&context, &tokens);
                if (argument == nullptr) return {};
                arguments.push_back(argument);
            }
            if (!tokens.expect(">") || arguments.size() != *count) return {};
            const auto specializedName =
                runtime.getTypeManager().getParameterizedConstructorName(constructorName, arguments);
            type = runtime.getTypeManager().getTypeByName(specializedName);
        } else {
            type = parser::parseTypeBase(&context, &tokens);
        }

        if (type != nullptr && tokens.is("[")) {
            if (type->isVoid() || type->isInternal() || type->isStruct()) {
                return {};
            }

            tokens.next();
            for (auto rank = NomadIndex{1}; rank <= 3; ++rank) {
                const auto* arrayType = runtime.getTypeManager().getParameterizedType(
                    "Array" + std::to_string(rank), {type}
                );
                if (arrayType == nullptr) {
                    return {};
                }

                for (const auto* constructor : arrayType->asCompositeType()->getConstructors()) {
                    callables.push_back(constructor);
                }
            }

        } else {
            const auto* composite = type ? type->asCompositeType() : nullptr;
            if (composite == nullptr) return {};
            for (const auto* constructor : composite->getConstructors()) {
                if (canAccessConstructor(
                    runtime,
                    constructor->getId(),
                    declaringType,
                    context.getSourceName()
                )) {
                    callables.push_back(constructor);
                }
            }
        }

    } else {
        std::vector<CallableId> overloads;
        runtime.getFunctionIds(runtime.resolveDeclarationName(name, context.getSourceName()), overloads);
        for (const auto id : overloads) {
            callables.push_back(runtime.getFunction(id));
        }

        if (callables.empty()) {
            const auto separator = name.rfind('.');
            if (separator == NomadString::npos) return {};
            const auto qualifier = name.substr(0, separator);
            const auto* typeQualifier = context.getCompiler()->getTypeQualifier(qualifier, scope);
            const auto* receiver = typeQualifier != nullptr ? typeQualifier : findValueType(qualifier);
            const auto member = name.substr(separator + 1);

            for (auto index = NomadIndex{0}; index < runtime.getCallableCount(); ++index) {
                const auto* method = runtime.getMethod(CallableId{toNomadId(index)});
                if (
                    method == nullptr ||
                    method->getClassType() != receiver ||
                    method->getShortName() != member ||
                    !canAccessMember(
                        runtime,
                        method->getId(),
                        declaringType,
                        false,
                        context.getSourceName()
                    )
                ) {
                    continue;
                }

                if (
                    typeQualifier != nullptr && 
                    method->getReceiverType() != nullptr
                ) {
                    continue;
                }

                const auto* composite = receiver->asCompositeType();
                if (composite != nullptr && member == composite->getInitializerName()) {
                    continue;
                }
                callables.push_back(method);
            }
        }
    }
    std::ranges::sort(callables, [&runtime](const auto* left, const auto* right) {
        return callableLabel(runtime, *left) < callableLabel(runtime, *right);
    });
    return callables;
}

json::value describeSignatures(
    const Runtime& runtime,
    const std::vector<const Callable*>& callables,
    const std::vector<const Type*>& argumentTypes,
    const std::size_t activeParameter
) {
    json::array signatures;
    auto selected = std::size_t{0};
    auto bestScore = std::numeric_limits<std::size_t>::max();
    for (const auto* callable : callables) {
        const auto parameters = visibleParameters(runtime, *callable);
        json::array parameterInformation;
        auto score = std::size_t{0};
        auto compatible = parameters.size() > activeParameter || parameters.empty();

        for (auto index = std::size_t{0}; index < parameters.size(); ++index) {
            const auto* parameter = parameters[index];
            const auto parameterIndex = static_cast<NomadIndex>(parameter - callable->getParameters().data());
            parameterInformation.push_back(json::object{
                {"label", parameter->name + ":" + runtime.getDeclarationName(callable->getParameterTypeName(parameterIndex))},
                {"documentation", {{"kind", "markdown"}, {"value", parameter->doc}}}
            });

            if (index >= argumentTypes.size() || argumentTypes[index] == nullptr || parameter->type == nullptr) {
                continue;
            }

            if (parameter->type != argumentTypes[index]) {
                if (!parameter->type->acceptsArgument(argumentTypes[index])) compatible = false;
                ++score;
            }
        }

        if (compatible && score < bestScore) {
            selected = signatures.size();
            bestScore = score;
        }

        auto documentation = callable->getDoc();

        if (const auto* script = callable->asScriptCallable()) {
            documentation = "Defined in `" + script->getPath() + "`.";
        }

        json::object signature{
            {"label", callableLabel(runtime, *callable)},
            {"documentation", {{"kind", "markdown"}, {"value", documentation}}},
            {"parameters", std::move(parameterInformation)}
        };

        if (!parameters.empty()) {
            signature["activeParameter"] = std::min(activeParameter, parameters.size() - 1);
        }
        
        signatures.push_back(std::move(signature));
    }
    json::object result{{"signatures", std::move(signatures)}, {"activeSignature", selected}};
    const auto selectedParameters = visibleParameters(runtime, *callables[selected]);
    if (!selectedParameters.empty()) result["activeParameter"] = std::min(activeParameter, selectedParameters.size() - 1);
    return result;
}

} // namespace

json::value createSignatureHelp(
    Runtime& runtime,
    const NomadString& sourceName,
    const NomadIndex line,
    const NomadString& linePrefix,
    const std::function<const Type*(const NomadString&)>& findValueType
) {
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get(), {}, CompilerMode::Interpreter);
    context.setSource(sourceName, sourceName);
    const auto* enclosingCallable = runtime.getScriptCallableAtLine(sourceName, line);
    const auto* declaringType = compiler->getDeclaringType(enclosingCallable);
    if (enclosingCallable != nullptr) {
        context.setHub(enclosingCallable->getHub());
    }
    Tokenizer source(&context, sourceName, linePrefix);
    if (!source.nextLine() || context.hasError()) return nullptr;
    if (isNativeDeclaration(&source)) {
        return nullptr;
    }

    for (const auto* declaration : {"fun", "init", "class", "struct", "open", "hub", "enum", "const", "delegate", "end", "private"}) {
        if (source.is(declaration)) return nullptr;
    }
    const auto* receiver = findValueType("this");
    std::unique_ptr<ScriptCallableBase> scope;
    if (declaringType != nullptr) {
        auto method = std::make_unique<ScriptMethod>(CallableId{}, "$signature", declaringType, std::vector<Parameter>{},
            runtime.getVoidType(), sourceName, "");
        method->setReceiverRequired(receiver != nullptr);
        scope = std::move(method);
    } else {
        scope = std::make_unique<ScriptFunction>(CallableId{}, "$signature", sourceName, "");
    }
    scope->setHub(context.getHub());
    for (auto* enclosing = enclosingCallable; enclosing != nullptr;
        enclosing = runtime.getScriptCallable(enclosing->getParentId())) {
        const auto addLocal = [&](const NomadString& name, const Type* type) {
            if (
                name == "this" || 
                name.find('@') != NomadString::npos || 
                type == nullptr ||
                scope->getVariableId(name).isValid()
            ) {
                return;
            }

            scope->registerVariable(name, type);
        };

        for (auto index = NomadIndex{0}; index < enclosing->getVariableCount(); ++index) {
            const auto id = VariableId{toNomadId(index)};
            addLocal(enclosing->getVisibleVariableName(id), enclosing->getVariableType(id));
        }

        for (const auto& parameter : enclosing->getParameters()) {
            addLocal(parameter.name, parameter.type);
        }
    }

    for (auto index = NomadIndex{0}; index < source.getTokenCount(); ++index) {
        const auto& name = source.getTokenAt(index);
        if (source.getTokenTypeAt(index) == TokenType::Identifier && name != "this" &&
            name.find('.') == NomadString::npos) {
            if (const auto* type = findValueType(name);
                type != nullptr && compiler->getTypeQualifier(name, scope.get()) == nullptr) {
                scope->registerVariable(name, type);
            }
        }
    }
    std::vector<std::pair<NomadIndex, std::vector<const Callable*>>> callSites;
    for (auto index = NomadIndex{0}; index < source.getTokenCount(); ++index) {
        if (source.getTokenAt(index) == "fun" || source.getTokenAt(index) == "then") return nullptr;
        if (source.getTokenTypeAt(index) != TokenType::Identifier) continue;
        context.clearDiagnostics();
        Tokenizer tokens(&context, sourceName, linePrefix);
        if (!tokens.nextLine()) continue;
        for (auto skipped = NomadIndex{0}; skipped < index; ++skipped) tokens.next();
        auto callables = findCallables(runtime, context, tokens, scope.get(), declaringType, findValueType);
        if (callables.empty()) {
            const auto& name = source.getTokenAt(index);
            if (findValueType(name) == nullptr && runtime.getTypeByName(name) == nullptr &&
                parser::isNativeMemberCandidate(compiler.get(), scope.get(), name)) return nullptr;
            continue;
        }
        // These shapes can create script bodies or consume event-specific arguments.
        // Reject them before parsing even an enclosing expression.
        for (const auto* callable : callables) {
            for (const auto* parameter : visibleParameters(runtime, *callable)) {
                if (runtime.getParameterShape(*parameter) != ParameterShape::Value) return nullptr;
            }
        }
        callSites.emplace_back(tokens.getColumnIndex(), std::move(callables));
    }
    json::value result;
    const auto trailingSpace = !linePrefix.empty() && (linePrefix.back() == ' ' || linePrefix.back() == '\t');
    for (const auto& [argumentColumn, callables] : callSites) {
        context.clearDiagnostics();
        Tokenizer tokens(&context, sourceName, linePrefix);
        if (!tokens.nextLine()) continue;
        while (!tokens.endOfLine() && tokens.getColumnIndex() != argumentColumn) tokens.next();
        std::vector<const Parameter*> shape;
        for (const auto* callable : callables) {
            auto parameters = visibleParameters(runtime, *callable);
            if (parameters.size() > shape.size()) shape = std::move(parameters);
        }
        std::vector<const Type*> argumentTypes;
        auto activeParameter = std::size_t{0};
        while (!tokens.endOfLine() && activeParameter < shape.size()) {
            if (tokens.is(")") || tokens.is("]")) break;
            const auto* parameter = shape[activeParameter];
            ArgumentList arguments;
            if (!parser::parseCallableArguments(&context, scope.get(), &tokens,
                std::vector<Parameter>{*parameter}, &arguments)) break;
            const auto& argument = arguments.getArguments().front();
            argumentTypes.push_back(argument->resolveOverloadType(&context, scope.get()));
            context.clearDiagnostics();
            if (!tokens.endOfLine() || trailingSpace) ++activeParameter;
        }
        // A closing delimiter or remaining tokens put the cursor outside this call.
        if (!tokens.endOfLine()) continue;
        if (!result.is_null() && activeParameter >= shape.size() && trailingSpace) continue;
        result = describeSignatures(runtime, callables, argumentTypes, activeParameter);
    }
    return result;
}

} // namespace nomad
