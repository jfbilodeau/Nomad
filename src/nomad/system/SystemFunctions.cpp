// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/system/SystemFunctions.hpp>

#include <MathSource.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/Float.hpp>
#include <nomad/system/Integer.hpp>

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

} // namespace

void registerSystemFunctions(CompilerContext* context) {
    if (context == nullptr || context->getCompiler() == nullptr) {
        throw NomadException("System function registration requires a compiler context");
    }

    registerSystemPrimitives(context->getRuntime());
    auto* compiler = context->getCompiler();
    compiler->registerSources(context, {{
        {"$system.math", {"math.nomad", detail::mathSource}, "system", NomadPath{"math.nomad"}}
    }, {}});
    compiler->registerPhaseHook([runtime = context->getRuntime(), bound = false](
        CompilerContext*,
        const CompilationPhase phase
    ) mutable {
        if (phase == CompilationPhase::Parse && !bound) {
            registerSystemHubFunctions(runtime);
            bound = true;
        }
    });
}

void registerSystemHubFunctions(Runtime* runtime) {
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
            throw NomadException(runtime->describeResolveFailure(qualifiedName, resolution));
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
