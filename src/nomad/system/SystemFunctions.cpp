// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/SystemFunctions.hpp>

#include <nomad/collections/Array1Type.hpp>
#include <nomad/collections/Array1dObject.hpp>

#include <nomad/compiler/CompilerDiagnostic.hpp>

#include <nomad/modules/ForeignBinding.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/DelegateSignatureObject.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/Float.hpp>
#include <nomad/system/Integer.hpp>
#include <nomad/system/Path.hpp>

#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>

namespace nomad {

namespace {

template<typename RegisterFunction>
void registerMathFunctions(RegisterFunction&& registerFunction) {
    registerFunction(
        "arcCosine",
        [](const NomadFloat value) {
            return std::acos(value);
        },
        {
            {"value", "The cosine, between -1.0 and 1.0."}
        },
        NomadDoc("Returns the inverse cosine in radians.")
    );
    registerFunction(
        "arcSine",
        [](const NomadFloat value) {
            return std::asin(value);
        },
        {
            {"value", "The sine, between -1.0 and 1.0."}
        },
        NomadDoc("Returns the inverse sine in radians.")
    );
    registerFunction(
        "arcTangent",
        [](const NomadFloat value) {
            return std::atan(value);
        },
        {
            {"value", "The tangent."}
        },
        NomadDoc("Returns the inverse tangent in radians.")
    );
    registerFunction(
        "atan2",
        [](const NomadFloat y, const NomadFloat x) {
            return std::atan2(y, x);
        },
        {
            {"y", "The vertical coordinate."},
            {"x", "The horizontal coordinate."}
        },
        NomadDoc("Returns the quadrant-aware angle in radians, with y before x.")
    );
    registerFunction(
        "ceiling",
        floatCeiling,
        {
            {"value", "The float to ceiling."}
        },
        NomadDoc("Ceiling a float value.")
    );
    registerFunction(
        "cosine",
        floatCosine,
        {
            {"angle", "The angle in radians."}
        },
        NomadDoc("Returns the cosine of an angle.")
    );
    registerFunction(
        "exponential",
        [](const NomadFloat value) {
            return std::exp(value);
        },
        {
            {"value", "The exponent."}
        },
        NomadDoc("Returns e raised to the supplied power.")
    );
    registerFunction(
        "floor",
        floatFloor,
        {
            {"value", "The float to floor."}
        },
        NomadDoc("Floor a float value.")
    );
    registerFunction(
        "hypotenuse",
        [](const NomadFloat x, const NomadFloat y) {
            return std::hypot(x, y);
        },
        {
            {"x", "The first perpendicular length."},
            {"y", "The second perpendicular length."}
        },
        NomadDoc("Returns the vector length without unnecessary intermediate overflow or underflow.")
    );
    registerFunction(
        "logarithm",
        [](const NomadFloat value) {
            return std::log(value);
        },
        {
            {"value", "The value whose natural logarithm is returned."}
        },
        NomadDoc("Returns the base-e logarithm.")
    );
    registerFunction(
        "logarithm10",
        [](const NomadFloat value) {
            return std::log10(value);
        },
        {
            {"value", "The value whose logarithm is returned."}
        },
        NomadDoc("Returns the base-10 logarithm.")
    );
    registerFunction(
        "maximum",
        [](const NomadFloat first, const NomadFloat second) {
            return std::fmax(first, second);
        },
        {
            {"first", "The first value."},
            {"second", "The second value."}
        },
        NomadDoc("Returns the larger float, ignoring one NaN operand.")
    );
    registerFunction(
        "minimum",
        [](const NomadFloat first, const NomadFloat second) {
            return std::fmin(first, second);
        },
        {
            {"first", "The first value."},
            {"second", "The second value."}
        },
        NomadDoc("Returns the smaller float, ignoring one NaN operand.")
    );
    registerFunction(
        "power",
        floatPower,
        {
            {"base", "The base."},
            {"exponent", "The exponent."}
        },
        NomadDoc("Raises the base to the supplied power.")
    );
    registerFunction(
        "round",
        floatRound,
        {
            {"value", "The value to round."}
        },
        NomadDoc("Rounds to the nearest integral float, with halfway values rounded away from zero.")
    );
    registerFunction(
        "sine",
        floatSin,
        {
            {"angle", "The angle in radians."}
        },
        NomadDoc("Returns the sine of an angle.")
    );
    registerFunction(
        "squareRoot",
        floatSquareRoot,
        {
            {"value", "The value whose square root is returned."}
        },
        NomadDoc("Returns the nonnegative square root.")
    );
    registerFunction(
        "tangent",
        floatTangent,
        {
            {"angle", "The angle in radians."}
        },
        NomadDoc("Returns the tangent of an angle.")
    );
    registerFunction(
        "truncate",
        [](const NomadFloat value) {
            return std::trunc(value);
        },
        {
            {"value", "The value to truncate."}
        },
        NomadDoc("Rounds toward zero, returning an integral float.")
    );
}

void registerBreakpoint(Runtime* runtime) {
    const auto id = runtime->registerNativeFunction(
        "breakpoint",
        [](const VirtualMachine* interpreter) {
            const auto instructionIndex = interpreter->getInstructionIndex();

            #if defined(__cpp_lib_breakpoint) && __cpp_lib_breakpoint >= 202202L
            std::breakpoint();
            #elif defined(_MSC_VER)
            __debugbreak();
            #elif defined(__GNUC__)
            __builtin_trap();
            #endif

            log::debug("BREAKPOINT: " + toString(instructionIndex));
        },
        {
        },
        runtime->getVoidType(),
        NomadDoc("Set a breakpoint")
    );

    if (id.isInvalid()) {
        throw NomadException("Failed to register breakpoint");
    }
}

void registerConversions(Runtime* runtime) {
    const auto stringToFloatId = runtime->registerNativeFunction(
        "toFloat",
        [](VirtualMachine* interpreter) {
            const auto* value = interpreter->getStringParameter(0)->getText();

            NomadChar* end = nullptr;
            const auto convertedValue = static_cast<NomadFloat>(std::strtod(value, &end));

            // Anything that is not a number converts to zero rather than aborting the function.
            interpreter->setFloatResult(end == value ? NomadFloat{0} : convertedValue);
        },
        {
            defParameter("value", runtime->getStringType(), NomadParamDoc("The string to convert to a float"))
        },
        runtime->getFloatType(),
        NomadDoc("Convert a string to a float. Returns 0 if the string is not a number.")
    );

    const auto integerToFloatId = runtime->registerNativeFunction(
        "toFloat",
        [](VirtualMachine* interpreter) {
            const auto value = interpreter->getIntegerParameter(0);

            const auto converted_value = integerToFloat(value);

            interpreter->setFloatResult(converted_value);
        },  // NativeFunction function
        {
            defParameter("value", runtime->getIntegerType(), NomadParamDoc("The integer to convert to a float"))
        },
        runtime->getFloatType(),
        NomadDoc("Convert an integer to a float.")
    );

    const auto floatToIntegerId = runtime->registerNativeFunction(
        "toInt",
        [](VirtualMachine* interpreter) {
            const auto value = interpreter->getFloatParameter(0);

            const auto converted_value = floatToInteger(value);

            interpreter->setIntegerResult(converted_value);
        },
        {
            defParameter("value", runtime->getFloatType(), NomadParamDoc("The float to convert to an integer"))
        },
        runtime->getIntegerType(),
        NomadDoc("Convert a float to an integer.")
    );

    const auto stringToIntegerId = runtime->registerNativeFunction(
        "toInt",
        [](VirtualMachine* interpreter) {
            const auto* value = interpreter->getStringParameter(0)->getText();

            NomadChar* end = nullptr;
            const auto convertedValue = static_cast<NomadInteger>(std::strtoll(value, &end, 10));

            // Anything that is not a number converts to zero rather than aborting the function.
            interpreter->setIntegerResult(end == value ? 0 : convertedValue);
        },
        {
            defParameter("value", runtime->getStringType(), NomadParamDoc("The string to convert to an integer"))
        },
        runtime->getIntegerType(),
        NomadDoc("Convert a string to an integer. Returns 0 if the string is not a number.")
    );

    if (
        stringToFloatId.isInvalid() ||
        integerToFloatId.isInvalid() ||
        floatToIntegerId.isInvalid() ||
        stringToIntegerId.isInvalid()
    ) {
        throw NomadException("Failed to register system conversions");
    }
}

void bindObjectCount(Runtime& runtime) {
    const auto* property = runtime.getHubProperty("system.objectCount");
    if (
        property == nullptr ||
        property->getValueType() != runtime.getIntegerType() ||
        !property->hasGetterCallable() ||
        property->hasSetterCallable()
    ) {
        throw NomadException("System module requires read-only foreign system.objectCount:int");
    }

    const auto& getter = binding::requireForeignFunction(runtime, property->getGetterCallableId());
    if (getter.getParameterCount() != 0 || getter.getReturnType() != runtime.getIntegerType()) {
        throw NomadException("System module has an incompatible getter for system.objectCount");
    }

    runtime.bindNativeFunction(getter.getId(), [](VirtualMachine* machine) {
        const auto count = Runtime::getObjectCount();
        if (!std::in_range<NomadInteger>(count)) {
            throw NomadException("Object count exceeds the maximum int value");
        }

        machine->setIntegerResult(static_cast<NomadInteger>(count));
    });
}

void bindFunctionDiscovery(Runtime& runtime) {
    const auto id = runtime.getFunctionId("system.getFunctions");
    const auto* declaration = runtime.getNativeFunctionTemplate(id);
    const TypePattern selector{NomadString{"delegate"}, {{TypeParameterIndex{0}}}};
    const TypePattern result{NomadString{"Array1"}, {{TypeParameterIndex{0}}}};
    if (
        declaration == nullptr ||
        declaration->getParameterCount() != 1 ||
        declaration->getSignature().typeParameters.size() != 1 ||
        declaration->getSignature().parameters.front() != selector ||
        declaration->getSignature().returnType != result
    ) {
        throw NomadException("System module requires foreign system.getFunctions signature:delegate<T> return Array1<T>");
    }

    runtime.bindNativeFunctionTemplate(id, [](
        const std::vector<const Type*>& typeArguments,
        const std::vector<Parameter>&,
        const Type* returnType
    ) -> NativeFunctionFn {
        const auto* signature = typeArguments.front()->asCallback();
        const auto* arrayType = dynamic_cast<const Array1Type*>(returnType);
        if (signature == nullptr || arrayType == nullptr || arrayType->getElementType() != typeArguments.front()) {
            throw NomadException("System function discovery requires a delegate signature and matching Array1 result");
        }

        return [signature, arrayType](VirtualMachine* machine) {
            auto* owningRuntime = machine->getRuntime();
            const auto* descriptor = dynamic_cast<const DelegateSignatureObject*>(machine->getParameter(0).getObjectValue());
            if (descriptor == nullptr) {
                throw NomadException("Function discovery requires a bound delegate signature");
            }

            const auto* selected = descriptor->getDeclaration().callbackType;
            if (selected == nullptr || selected->getRuntime() != owningRuntime || !signature->sameType(selected)) {
                throw NomadException("Function discovery signature belongs to another runtime or is incompatible");
            }

            std::vector<const ScriptFunction*> functions;
            std::as_const(*owningRuntime).getScriptFunctions(functions);
            std::vector<const ScriptFunction*> matches;
            for (const auto* function : functions) {
                if (!function->isCompiled() || function->getCaptureCount() != 0) {
                    continue;
                }

                std::vector<const Type*> parameters;
                parameters.reserve(function->getParameterCount());
                for (const auto& parameter : function->getParameters()) {
                    parameters.push_back(parameter.type);
                }

                if (signature->matchesSignature(parameters, function->getReturnType())) {
                    matches.push_back(function);
                }
            }

            if (matches.empty()) {
                arrayType->initValue(&machine->getResult());

                return;
            }

            if (!std::in_range<NomadInteger>(matches.size())) {
                throw NomadException("Function discovery exceeds the maximum Array1 size");
            }

            auto array = Array1dObjectRef::adopt(arrayType->createObject(static_cast<NomadInteger>(matches.size())));
            for (auto index = NomadIndex{0}; index < matches.size(); ++index) {
                const auto closure = machine->createClosure(owningRuntime, matches[index]->getId());
                RuntimeValue value;
                value.setObjectValue(closure.get());
                array->setValue(static_cast<NomadInteger>(index), value);
            }

            machine->getResult().setObjectValue(array.detach());
        };
    });
}

CallableId requireMetadataGetter(
    Runtime& runtime,
    const ClassType& owner,
    const NomadString& name,
    const Type* returnType
) {
    const auto* property = owner.getProperty(name);
    if (
        property == nullptr ||
        property->getValueType() != returnType ||
        !property->hasGetterMethod() ||
        property->hasSetterMethod()
    ) {
        throw NomadException("System module requires a read-only foreign property for " + owner.getTypeName() + "." + name);
    }

    const auto& getter = binding::requireForeignMethod(runtime, property->getGetterMethodId(), owner);
    if (getter.getParameterCount() != 0 || getter.getReturnType() != returnType) {
        throw NomadException("System module has an incompatible getter for " + owner.getTypeName() + "." + name);
    }

    return getter.getId();
}

void bindDelegateSignatureMetadata(Runtime& runtime) {
    const auto* type = runtime.getTypeByName(NomadString{DELEGATE_SIGNATURE_TYPE_NAME});
    const auto* owner = type != nullptr ? type->asClassType() : nullptr;
    if (owner == nullptr) {
        throw NomadException("System module requires the source system.DelegateSignature declaration");
    }

    const auto requireSignature = [](VirtualMachine* machine) -> const DelegateSignatureObject& {
        const auto* signature = dynamic_cast<const DelegateSignatureObject*>(machine->getThis());
        if (signature == nullptr) {
            throw NomadException("Cannot inspect an unbound or invalid delegate signature");
        }

        return *signature;
    };
    runtime.bindNativeMethod(
        requireMetadataGetter(runtime, *owner, "name", runtime.getStringType()),
        [requireSignature](VirtualMachine* machine) {
            machine->setStringResult(requireSignature(machine).getName());
        }
    );
    runtime.bindNativeMethod(
        requireMetadataGetter(runtime, *owner, "parameterCount", runtime.getIntegerType()),
        [requireSignature](VirtualMachine* machine) {
            machine->setIntegerResult(static_cast<NomadInteger>(requireSignature(machine).getParameterCount()));
        }
    );
    runtime.bindNativeMethod(
        requireMetadataGetter(runtime, *owner, "returnTypeName", runtime.getStringType()),
        [requireSignature](VirtualMachine* machine) {
            machine->setStringResult(requireSignature(machine).getReturnTypeName());
        }
    );
}

void bindClosureMetadata(Runtime& runtime) {
    const auto* type = runtime.getTypeByName(NomadString{CLOSURE_METADATA_TYPE_NAME});
    const auto* owner = type != nullptr ? type->asClassType() : nullptr;
    if (owner == nullptr) {
        throw NomadException("System module requires the source system.Closure declaration");
    }

    const auto requireFunction = [](VirtualMachine* machine) -> const ScriptFunction& {
        const auto* closure = dynamic_cast<const Closure*>(machine->getThis());
        if (closure == nullptr || closure->isEmpty()) {
            throw NomadException("Cannot inspect an unbound or invalid closure");
        }

        return *closure->getFunction();
    };
    runtime.bindNativeMethod(
        requireMetadataGetter(runtime, *owner, "name", runtime.getStringType()),
        [requireFunction](VirtualMachine* machine) {
            machine->setStringResult(requireFunction(machine).getShortName());
        }
    );
    runtime.bindNativeMethod(
        requireMetadataGetter(runtime, *owner, "qualifiedName", runtime.getStringType()),
        [requireFunction](VirtualMachine* machine) {
            machine->setStringResult(requireFunction(machine).getQualifiedName());
        }
    );
    runtime.bindNativeMethod(
        requireMetadataGetter(runtime, *owner, "module", runtime.getStringType()),
        [requireFunction](VirtualMachine* machine) {
            machine->setStringResult(requireFunction(machine).getSourceModule());
        }
    );
    runtime.bindNativeMethod(
        requireMetadataGetter(runtime, *owner, "fileName", runtime.getStringType()),
        [requireFunction](VirtualMachine* machine) {
            const auto& path = requireFunction(machine).getRelativeSourcePath();
            machine->setStringResult(pathToUtf8(pathFromUtf8(path).filename()));
        }
    );
    runtime.bindNativeMethod(
        requireMetadataGetter(runtime, *owner, "sourcePath", runtime.getStringType()),
        [requireFunction](VirtualMachine* machine) {
            machine->setStringResult(requireFunction(machine).getRelativeSourcePath());
        }
    );
    runtime.bindNativeMethod(
        requireMetadataGetter(runtime, *owner, "isScriptEntry", runtime.getBooleanType()),
        [requireFunction](VirtualMachine* machine) {
            machine->setBooleanResult(requireFunction(machine).isScriptEntry());
        }
    );
}

} // namespace

void registerSystemHubFunctions(Runtime* runtime) {
    bindObjectCount(*runtime);
    bindFunctionDiscovery(*runtime);
    bindDelegateSignatureMetadata(*runtime);
    bindClosureMetadata(*runtime);
    const auto hubId = runtime->getHubId("math");
    if (hubId.isInvalid()) {
        throw NomadException("System module requires a script-declared math hub");
    }

    registerMathFunctions([runtime](
        const NomadString& name,
        auto function,
        const std::vector<TypedParameterDefinition>& parameters,
        const NomadString&
    ) {
        using Binding = detail::TypedNativeFunctionTraits<decltype(function)>;
        const auto signature = Binding::makeParameters(*runtime, parameters, typename Binding::Indices{});
        std::vector<const Type*> argumentTypes;
        argumentTypes.reserve(signature.size());
        for (const auto& parameter : signature) {
            argumentTypes.push_back(parameter.type);
        }

        const auto qualifiedName = "math." + name;
        const auto resolution = runtime->resolveFunction(qualifiedName, argumentTypes);
        if (!resolution.isResolved()) {
            throw NomadException(describeResolveFailure(qualifiedName, resolution));
        }

        const auto* declaration = runtime->getNativeFunction(resolution.id);
        if (
            declaration == nullptr ||
            declaration->getReturnType() != detail::getTypedNativeType<typename Binding::ReturnType>(*runtime)
        ) {
            throw NomadException("System module requires a matching foreign declaration for " + qualifiedName);
        }

        runtime->bindNativeFunction(
            resolution.id,
            Binding::bind(std::move(function), typename Binding::Indices{})
        );
    });
}

void registerSystemPrimitives(Runtime* runtime) {
    registerBreakpoint(runtime);
    registerConversions(runtime);
}

} // nomad
