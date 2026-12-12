// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/SystemFunctions.hpp>

#include <nomad/collections/Array1Type.hpp>
#include <nomad/collections/Array1dObject.hpp>

#include <nomad/generated/system/Bindings.hpp>

#include <nomad/script/Closure.hpp>
#include <nomad/script/DelegateSignatureObject.hpp>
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

const DelegateSignatureObject& requireSignature(
    const generated::system::system_DelegateSignature& receiver
) {
    const auto* signature = dynamic_cast<const DelegateSignatureObject*>(receiver.getObject());
    if (signature == nullptr) {
        throw NomadException("Cannot inspect an unbound or invalid delegate signature");
    }

    return *signature;
}

const ScriptFunction& requireClosureFunction(const generated::system::system_Closure& receiver) {
    const auto* closure = dynamic_cast<const Closure*>(receiver.getObject());
    if (closure == nullptr || closure->isEmpty()) {
        throw NomadException("Cannot inspect an unbound or invalid closure");
    }

    return *closure->getFunction();
}

} // namespace

void registerSystemHubFunctions(Runtime* runtime) {
    generated::system::bindForeignImplementations(*runtime);
}

void registerSystemPrimitives(Runtime* runtime) {
    registerBreakpoint(runtime);
    registerConversions(runtime);
}

namespace generated::system {

NomadFloat mathForeignImplementation::invokeArcCosine(VirtualMachine&, const NomadFloat value) {
    return std::acos(value);
}

NomadFloat mathForeignImplementation::invokeArcSine(VirtualMachine&, const NomadFloat value) {
    return std::asin(value);
}

NomadFloat mathForeignImplementation::invokeArcTangent(VirtualMachine&, const NomadFloat value) {
    return std::atan(value);
}

NomadFloat mathForeignImplementation::invokeAtan2(
    VirtualMachine&,
    const NomadFloat y,
    const NomadFloat x
) {
    return std::atan2(y, x);
}

NomadFloat mathForeignImplementation::invokeCeiling(VirtualMachine&, const NomadFloat value) {
    return floatCeiling(value);
}

NomadFloat mathForeignImplementation::invokeCosine(VirtualMachine&, const NomadFloat angle) {
    return floatCosine(angle);
}

NomadFloat mathForeignImplementation::invokeExponential(VirtualMachine&, const NomadFloat value) {
    return std::exp(value);
}

NomadFloat mathForeignImplementation::invokeFloor(VirtualMachine&, const NomadFloat value) {
    return floatFloor(value);
}

NomadFloat mathForeignImplementation::invokeHypotenuse(
    VirtualMachine&,
    const NomadFloat x,
    const NomadFloat y
) {
    return std::hypot(x, y);
}

NomadFloat mathForeignImplementation::invokeLogarithm(VirtualMachine&, const NomadFloat value) {
    return std::log(value);
}

NomadFloat mathForeignImplementation::invokeLogarithm10(VirtualMachine&, const NomadFloat value) {
    return std::log10(value);
}

NomadFloat mathForeignImplementation::invokeMaximum(
    VirtualMachine&,
    const NomadFloat first,
    const NomadFloat second
) {
    return std::fmax(first, second);
}

NomadFloat mathForeignImplementation::invokeMinimum(
    VirtualMachine&,
    const NomadFloat first,
    const NomadFloat second
) {
    return std::fmin(first, second);
}

NomadFloat mathForeignImplementation::invokePower(
    VirtualMachine&,
    const NomadFloat base,
    const NomadFloat exponent
) {
    return floatPower(base, exponent);
}

NomadFloat mathForeignImplementation::invokeRound(VirtualMachine&, const NomadFloat value) {
    return floatRound(value);
}

NomadFloat mathForeignImplementation::invokeSine(VirtualMachine&, const NomadFloat angle) {
    return floatSin(angle);
}

NomadFloat mathForeignImplementation::invokeSquareRoot(VirtualMachine&, const NomadFloat value) {
    return floatSquareRoot(value);
}

NomadFloat mathForeignImplementation::invokeTangent(VirtualMachine&, const NomadFloat angle) {
    return floatTangent(angle);
}

NomadFloat mathForeignImplementation::invokeTruncate(VirtualMachine&, const NomadFloat value) {
    return std::trunc(value);
}

NomadInteger systemForeignImplementation::getObjectCount(VirtualMachine&) {
    const auto count = Runtime::getObjectCount();
    if (!std::in_range<NomadInteger>(count)) {
        throw NomadException("Object count exceeds the maximum int value");
    }

    return static_cast<NomadInteger>(count);
}

NativeFunctionFn systemForeignImplementation::createGetFunctionsSpecialization(
    const std::vector<const Type*>& typeArguments,
    const std::vector<Parameter>&,
    const Type* returnType
) {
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
}

NomadString system_DelegateSignatureForeignImplementation::getName(
    VirtualMachine&,
    const system_DelegateSignature& receiver
) {
    return requireSignature(receiver).getName();
}

NomadInteger system_DelegateSignatureForeignImplementation::getParameterCount(
    VirtualMachine&,
    const system_DelegateSignature& receiver
) {
    return static_cast<NomadInteger>(requireSignature(receiver).getParameterCount());
}

NomadString system_DelegateSignatureForeignImplementation::getReturnTypeName(
    VirtualMachine&,
    const system_DelegateSignature& receiver
) {
    return requireSignature(receiver).getReturnTypeName();
}

NomadString system_ClosureForeignImplementation::getName(
    VirtualMachine&,
    const system_Closure& receiver
) {
    return requireClosureFunction(receiver).getShortName();
}

NomadString system_ClosureForeignImplementation::getQualifiedName(
    VirtualMachine&,
    const system_Closure& receiver
) {
    return requireClosureFunction(receiver).getQualifiedName();
}

NomadString system_ClosureForeignImplementation::getModule(
    VirtualMachine&,
    const system_Closure& receiver
) {
    return requireClosureFunction(receiver).getSourceModule();
}

NomadString system_ClosureForeignImplementation::getFileName(
    VirtualMachine&,
    const system_Closure& receiver
) {
    const auto& path = requireClosureFunction(receiver).getRelativeSourcePath();

    return pathToUtf8(pathFromUtf8(path).filename());
}

NomadString system_ClosureForeignImplementation::getSourcePath(
    VirtualMachine&,
    const system_Closure& receiver
) {
    return requireClosureFunction(receiver).getRelativeSourcePath();
}

NomadBoolean system_ClosureForeignImplementation::getIsScriptEntry(
    VirtualMachine&,
    const system_Closure& receiver
) {
    return requireClosureFunction(receiver).isScriptEntry();
}

} // namespace generated::system

} // namespace nomad
