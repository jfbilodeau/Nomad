// Copyright (c) 2025-2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>
#include <TestSystemFunctions.hpp>

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>

#include <nomad/script/Documentation.hpp>
#include <nomad/script/NativeCallable.hpp>
#include <nomad/script/ScriptCallable.hpp>

#include <nomad/system/SystemFunctions.hpp>

#include <boost/test/unit_test.hpp>

#include "nomad/system/String.hpp"
#include "nomad/system/TempHeap.hpp"
#include "nomad/system/Memory.hpp"

#include <boost/json.hpp>
#include <boost/scope_exit.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <numbers>
#include <regex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

using namespace nomad;

BOOST_AUTO_TEST_SUITE(system_math)

BOOST_AUTO_TEST_CASE(standalone_math_uses_the_callers_compiler_with_unresolved_host_types) {
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    const auto hostFunction = runtime.registerNativeFunction(
        "consumeHostValue",
        [](VirtualMachine*) {},
        {defParameter("value", compiler->deferType({"HostValue"}), "")},
        runtime.getVoidType(),
        ""
    );
    BOOST_REQUIRE(hostFunction.isValid());
    nomad::test::configureSystemCompiler(*compiler);
    BOOST_TEST(runtime.getFunctionId("math.clamp").isInvalid());
    BOOST_TEST(!runtime.getNativeFunction(hostFunction)->isSignatureResolved());
    compiler->registerSources(&context, {{{"main", {"standalone.nomad",
        "class HostValue\nend\nconsumeHostValue new HostValue\nreturn math.clamp 9 2 5\n"
    }}}, {}});
    const auto compiled = compiler->compileFunctions(&context);
    BOOST_REQUIRE_MESSAGE(compiled, (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : ""));
    const auto clamp = runtime.resolveFunction(
        "math.clamp", {runtime.getIntegerType(), runtime.getIntegerType(), runtime.getIntegerType()}
    );
    BOOST_REQUIRE(clamp.isResolved());
    BOOST_TEST(runtime.getScriptFunction(clamp.id) != nullptr);
    BOOST_TEST(runtime.getCallable(clamp.id)->getFullName() == "math$math.clamp");
    const SourceText mathFile{
        "",
        "",
        nomad::getSdkDirectory() / "modules" / "system" / "scripts" / "math.nomad"
    };
    BOOST_TEST(runtime.getCallable(clamp.id)->getSourceIdentity() == mathFile.getIdentity());
    BOOST_TEST(runtime.getNativeFunctionId("math.clamp").isInvalid());
    BOOST_TEST(runtime.getNativeFunctionId("math.hypotenuse").isValid());
    VirtualMachine machine(&runtime);
    runtime.initializeScripts();
    RuntimeValue result;
    machine.executeFunction(runtime.getScriptFunctionId("main"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 5);
    std::ostringstream grammar;
    generateTextMateGrammar(&runtime, grammar);
    const auto parsed = boost::json::parse(grammar.str());
    const auto& pattern = parsed.as_object().at("repository").as_object().at("functions")
        .as_object().at("patterns").as_array()[0].as_object().at("match").as_string();
    const std::regex functions(pattern.c_str());
    for (const auto* name : {"math.absolute", "math.clamp", "math.toDegrees", "math.toRadians", "math.hypotenuse"}) {
        BOOST_TEST(std::regex_match(NomadString{name}, functions));
    }
}

BOOST_AUTO_TEST_CASE(system_math_reads_ordinary_module_files_and_honors_source_overrides) {
    Runtime runtime;
    auto compiler = runtime.createCompiler();
    nomad::test::configureSystemCompiler(*compiler);
    CompilerContext context(compiler.get());
    const auto modules = resolveModules(getSdkDirectory() / "modules", {"system"});
    auto sources = loadSourceRoots(getModuleScriptRoots(modules));
    BOOST_REQUIRE(sources.diagnostics.empty());
    const auto math = std::ranges::find(sources.sources, "$system.math", &ScriptSource::scriptName);
    BOOST_REQUIRE(math != sources.sources.end());
    auto snapshot = *math;
    snapshot.source.sourceName = "editor:math";
    const auto constant = snapshot.source.text.find("const PI = ");
    BOOST_REQUIRE(constant != NomadString::npos);
    const auto end = snapshot.source.text.find('\n', constant);
    BOOST_REQUIRE(end != NomadString::npos);
    snapshot.source.text.replace(constant, end - constant, "const PI = 3.0");
    const SourceBatch overrides{{
        snapshot,
        {"main", {"application.nomad", "return math.toRadians 180.0\n"}}
    }, {}};
    compiler->registerSources(&context, overrides);
    const auto compiled = compiler->compileFunctions(&context);
    BOOST_REQUIRE_MESSAGE(compiled, (context.getFirstError() ? formatDiagnostic(*context.getFirstError()) : ""));
    const auto id = runtime.getScriptFunctionId("math.toRadians");
    BOOST_REQUIRE(id.isValid());
    BOOST_TEST(runtime.getScriptFunction(id)->getPath() == "editor:math");
    BOOST_TEST(runtime.getCallable(id)->getSourceIdentity() == snapshot.source.getIdentity());
    VirtualMachine machine(&runtime);
    runtime.initializeScripts();
    RuntimeValue result;
    machine.executeFunction(runtime.getScriptFunctionId("main"), {}, result);
    BOOST_TEST(result.getFloatValue() == 3.0f, boost::test_tools::tolerance(0.000001f));
}

BOOST_AUTO_TEST_CASE(common_functions_are_callable_with_float_and_integer_overloads) {
    nomad::test::SystemLanguageTestFixture fixture;
    fixture.addFunction("commonMath", R"nomad(
assert (math.absolute (-7)) == 7
assert (math.absolute (-7.5)) == 7.5
assert (math.minimum 8 3) == 3
assert (math.minimum 8.0 3.0) == 3.0
assert (math.maximum 8 3) == 8
assert (math.maximum 8.0 3.0) == 8.0
assert (math.clamp 9 2 5) == 5
assert (math.clamp (-9) 2 5) == 2
assert (math.clamp 3 2 5) == 3
assert (math.clamp 9.0 2.0 5.0) == 5.0
assert (math.clamp (-9.0) 2.0 5.0) == 2.0
assert (math.clamp 3.0 2.0 5.0) == 3.0
assert (math.squareRoot 9.0) == 3.0
assert (math.power 2.0 3.0) == 8.0
assert (math.round 2.5) == 3.0
assert (math.round (-2.5)) == -3.0
assert (math.truncate 2.9) == 2.0
assert (math.truncate (-2.9)) == -2.0
assert (math.floor (-2.1)) == -3.0
assert (math.ceiling (-2.1)) == -2.0
assert (math.absolute ((math.sine (pi / 2.0)) - 1.0)) < 0.000001
assert (math.cosine 0.0) == 1.0
assert (math.absolute ((math.tangent (pi / 4.0)) - 1.0)) < 0.000001
assert (math.absolute ((math.arcSine 1.0) - pi / 2.0)) < 0.000001
assert (math.arcCosine 1.0) == 0.0
assert (math.absolute ((math.arcTangent 1.0) - pi / 4.0)) < 0.000001
assert (math.absolute ((math.atan2 1.0 (-1.0)) - 3.0 * pi / 4.0)) < 0.000001
assert (math.absolute ((math.atan2 (-1.0) (-1.0)) + 3.0 * pi / 4.0)) < 0.000001
assert (math.logarithm 1.0) == 0.0
assert (math.logarithm10 100.0) == 2.0
assert (math.exponential 0.0) == 1.0
assert (math.absolute ((math.logarithm (math.exponential 2.0)) - 2.0)) < 0.000001
assert (math.absolute ((math.toRadians 180.0) - pi)) < 0.000001
assert (math.absolute ((math.toDegrees pi) - 180.0)) < 0.0001
return math.hypotenuse 3.0 4.0
)nomad");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("commonMath");
    BOOST_TEST(!outcome.fault.has_value());
    BOOST_TEST(outcome.returnTypeName == "float");
    BOOST_TEST(outcome.floatValue == 5.0f);
}

BOOST_AUTO_TEST_CASE(float_domains_and_vector_length_follow_numeric_contracts) {
    nomad::test::SystemLanguageTestFixture fixture;
    fixture.addFunction("mathDomains", R"nomad(
fun negativeRoot
    return math.squareRoot (-1.0)
end
fun invalidArc
    return math.arcSine 2.0
end
fun zeroLogarithm
    return math.logarithm 0.0
end
fun overflowingExponential
    return math.exponential 1000.0
end
fun length value:float
    return math.hypotenuse value value
end
fun smaller value:float
    return math.minimum value 2.0
end
fun larger value:float
    return math.maximum value 2.0
end
fun clamped value:float
    return math.clamp value 0.0 1.0
end
fun nanBound value:float
    return math.clamp 0.5 value 1.0
end
fun clampedBounds value:float minimum:float maximum:float
    return math.clamp value minimum maximum
end
fun magnitude value:float
    return math.absolute value
end
fun radians value:float
    return math.toRadians value
end
fun degrees value:float
    return math.toDegrees value
end
fun truncated value:float
    return math.truncate value
end
)nomad");
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    BOOST_TEST(std::isnan(fixture.execute("negativeRoot").floatValue));
    BOOST_TEST(std::isnan(fixture.execute("invalidArc").floatValue));
    const auto logarithm = fixture.execute("zeroLogarithm").floatValue;
    BOOST_TEST(std::isinf(logarithm));
    BOOST_TEST(std::signbit(logarithm));
    const auto exponential = fixture.execute("overflowingExponential").floatValue;
    BOOST_TEST(std::isinf(exponential));
    BOOST_TEST(!std::signbit(exponential));
    for (const auto value : {1.0e30f, 1.0e-30f}) {
        const auto length = fixture.execute("length", {RuntimeValue{value}}).floatValue;
        BOOST_TEST(std::isfinite(length));
        BOOST_TEST(length / value == 1.41421356f, boost::test_tools::tolerance(0.000001f));
    }

    const auto nan = std::numeric_limits<NomadFloat>::quiet_NaN();
    BOOST_TEST(fixture.execute("smaller", {RuntimeValue{nan}}).floatValue == 2.0f);
    BOOST_TEST(fixture.execute("larger", {RuntimeValue{nan}}).floatValue == 2.0f);
    BOOST_TEST(std::isnan(fixture.execute("clamped", {RuntimeValue{nan}}).floatValue));
    BOOST_TEST(std::isnan(fixture.execute("nanBound", {RuntimeValue{nan}}).floatValue));
    const auto infinity = std::numeric_limits<NomadFloat>::infinity();
    const auto magnitude = fixture.execute("magnitude", {RuntimeValue{-0.0f}}).floatValue;
    BOOST_TEST(magnitude == 0.0f);
    BOOST_TEST(!std::signbit(magnitude));
    BOOST_TEST(std::isnan(fixture.execute("magnitude", {RuntimeValue{nan}}).floatValue));
    BOOST_TEST(fixture.execute("magnitude", {RuntimeValue{-infinity}}).floatValue == infinity);
    const auto bounded = [&](const NomadFloat value, const NomadFloat minimum, const NomadFloat maximum) {
        const auto outcome = fixture.execute(
            "clampedBounds", {RuntimeValue{value}, RuntimeValue{minimum}, RuntimeValue{maximum}}
        );
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));

        return outcome.floatValue;
    };
    BOOST_TEST(std::isnan(bounded(0.5f, 0.0f, nan)));
    BOOST_TEST(std::isnan(bounded(0.5f, nan, nan)));
    BOOST_TEST(bounded(infinity, -1.0f, 1.0f) == 1.0f);
    BOOST_TEST(bounded(-infinity, -1.0f, 1.0f) == -1.0f);
    BOOST_TEST(bounded(infinity, -infinity, infinity) == infinity);
    BOOST_TEST(std::signbit(bounded(-0.0f, 0.0f, 1.0f)));
    BOOST_TEST(!std::signbit(bounded(0.0f, -0.0f, 1.0f)));
    for (const auto value : {0.0f, -0.0f, 1.0f, -180.0f, 1.0e30f, 1.0e-30f, infinity, -infinity}) {
        const auto radians = fixture.execute("radians", {RuntimeValue{value}}).floatValue;
        const auto degrees = fixture.execute("degrees", {RuntimeValue{value}}).floatValue;
        const auto expectedRadians = value * (std::numbers::pi_v<NomadFloat> / 180.0f);
        const auto expectedDegrees = value * (180.0f / std::numbers::pi_v<NomadFloat>);
        if (std::isfinite(value)) {
            BOOST_TEST(radians == expectedRadians, boost::test_tools::tolerance(0.000001f));
            BOOST_TEST(degrees == expectedDegrees, boost::test_tools::tolerance(0.000001f));
        } else {
            BOOST_TEST(std::isinf(radians));
            BOOST_TEST(std::isinf(degrees));
        }

        BOOST_TEST(std::signbit(radians) == std::signbit(expectedRadians));
        BOOST_TEST(std::signbit(degrees) == std::signbit(expectedDegrees));
    }

    BOOST_TEST(std::isnan(fixture.execute("radians", {RuntimeValue{nan}}).floatValue));
    BOOST_TEST(std::isnan(fixture.execute("degrees", {RuntimeValue{nan}}).floatValue));

    const auto truncated = fixture.execute("truncated", {RuntimeValue{NomadFloat{-0.25f}}}).floatValue;
    BOOST_TEST(truncated == 0.0f);
    BOOST_TEST(std::signbit(truncated));
}

BOOST_AUTO_TEST_CASE(unrepresentable_integer_magnitudes_and_reversed_bounds_report_errors) {
    nomad::test::SystemLanguageTestFixture fixture;
    fixture.addFunction("mathErrors", R"nomad(
fun integerMagnitude value:int
    return math.absolute value
end
fun integerBounds
    return math.clamp 0 2 1
end
fun floatBounds
    return math.clamp 0.0 2.0 1.0
end
)nomad");
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto magnitude = fixture.execute(
        "integerMagnitude", {RuntimeValue{std::numeric_limits<NomadInteger>::min()}}
    );
    BOOST_REQUIRE(magnitude.fault.has_value());
    BOOST_TEST(magnitude.fault->find("Assertion failed: math.absolute") != NomadString::npos);
    for (const auto* function : {"integerBounds", "floatBounds"}) {
        const auto outcome = fixture.execute(function);
        BOOST_REQUIRE(outcome.fault.has_value());
        BOOST_TEST(outcome.fault->find("Assertion failed: math.clamp") != NomadString::npos);
    }

    BOOST_TEST(fixture.execute("integerMagnitude", {RuntimeValue{NomadInteger{-7}}}).integerValue == 7);
}

BOOST_AUTO_TEST_CASE(source_integer_bounds_preserve_extreme_values_without_arithmetic_overflow) {
    nomad::test::SystemLanguageTestFixture fixture;
    fixture.addFunction("integerEdges",
        "params value:int minimum:int maximum:int\n"
        "assert (math.minimum minimum maximum) == minimum\n"
        "assert (math.maximum minimum maximum) == maximum\n"
        "assert (math.absolute (-9223372036854775807)) == 9223372036854775807\n"
        "return math.clamp value minimum maximum\n"
    );
    const auto compiled = fixture.compile();
    BOOST_REQUIRE_MESSAGE(compiled, fixture.getDiagnostics());
    const auto minimum = std::numeric_limits<NomadInteger>::min();
    const auto maximum = std::numeric_limits<NomadInteger>::max();
    for (const auto value : {minimum, NomadInteger{0}, maximum}) {
        const auto outcome = fixture.execute(
            "integerEdges", {RuntimeValue{value}, RuntimeValue{minimum}, RuntimeValue{maximum}}
        );
        BOOST_REQUIRE_MESSAGE(!outcome.fault.has_value(), outcome.fault.value_or(""));
        BOOST_TEST(outcome.integerValue == value);
    }
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_CASE(scope_exit_restores_state_on_return_and_exception) {
    auto state = 7;
    auto cleanups = 0;
    const auto execute = [&](const bool fail) {
        const auto previous = state;
        BOOST_SCOPE_EXIT_ALL(&, previous) {
            state = previous;
            ++cleanups;
        };

        state = 17;
        if (fail) {
            throw NomadException("Expected scoped state failure");
        }

        return state;
    };

    BOOST_TEST(execute(false) == 17);
    BOOST_TEST(state == 7);
    BOOST_TEST(cleanups == 1);
    BOOST_CHECK_THROW(static_cast<void>(execute(true)), NomadException);
    BOOST_TEST(state == 7);
    BOOST_TEST(cleanups == 2);
}

BOOST_AUTO_TEST_CASE(scope_exit_restores_nested_state_in_reverse_order) {
    auto state = 7;
    auto cleanups = NomadIndex{0};
    std::array<int, 2> cleanupOrder{};
    const auto restore = [&](const int previous) noexcept {
        cleanupOrder[cleanups++] = state;
        state = previous;
    };
    {
        const auto previous = state;
        BOOST_SCOPE_EXIT_ALL(&, previous) {
            restore(previous);
        };

        state = 11;
        {
            const auto innerPrevious = state;
            BOOST_SCOPE_EXIT_ALL(&, innerPrevious) {
                restore(innerPrevious);
            };

            state = 17;
        }

        BOOST_TEST(state == 11);
    }

    BOOST_TEST(state == 7);
    BOOST_TEST(cleanups == 2U);
    BOOST_TEST(cleanupOrder[0] == 17);
    BOOST_TEST(cleanupOrder[1] == 11);
}

BOOST_AUTO_TEST_CASE(string_to_string_and_basic_conversions)
{
    BOOST_TEST(toString(true) == "true");
    BOOST_TEST(toString(false) == "false");

    BOOST_TEST(toString(static_cast<NomadId>(123)) == "123");
    BOOST_TEST(toString(static_cast<NomadInteger>(-45)) == "-45");

    const NomadString fstr = toString(static_cast<NomadFloat>(1.5f));
    // parse back the float to verify numeric value rather than exact textual formatting
    float parsed = std::stof(fstr);
    BOOST_TEST(parsed == 1.5f);

    BOOST_TEST(toString(static_cast<NomadIndex>(42)) == "42");
}

BOOST_AUTO_TEST_CASE(string_trim_and_comparisons)
{
    NomadString s1 = "   hello world";
    stringLeftTrim(s1);
    BOOST_TEST(s1 == "hello world");

    NomadString s2 = "goodbye world   ";
    stringRightTrim(s2);
    BOOST_TEST(s2 == "goodbye world");

    NomadString s3 = "   surround   ";
    stringTrim(s3);
    BOOST_TEST(s3 == "surround");

    NomadString c1 = "a";
    NomadString c2 = "b";
    BOOST_TEST(stringLessThan(c1, c2));
    BOOST_TEST(stringGreaterThan(c2, c1));

    BOOST_TEST(stringEqualTo("abc", "abc"));
    BOOST_TEST(stringEqualTo(std::string("abc"), std::string("abc")));

    BOOST_TEST(stringConcatenate(std::string("x"), std::string("y")) == "xy");
}

BOOST_AUTO_TEST_CASE(string_case_conversion_and_unicode_trimming)
{
    BOOST_TEST(characterToLowerAscii('A') == 'a');
    BOOST_TEST(characterToUpperAscii('z') == 'Z');
    BOOST_TEST(stringToLowerAscii("Sprites.PlayerWalk") == "sprites.playerwalk");
    BOOST_TEST(stringToUpperAscii("Sprites.PlayerWalk") == "SPRITES.PLAYERWALK");
    BOOST_TEST(stringToLower("ÉCOLE") == "école");
    BOOST_TEST(stringToUpper("école") == "ÉCOLE");
    BOOST_TEST(isValidUtf8("Nomad"));
    BOOST_TEST(isValidUtf8("École"));
    BOOST_TEST(!isValidUtf8(NomadString("\xC3\x28", 2)));

    const NomadString unicodeWhitespace = "\xC2\xA0\xE2\x80\x83";
    BOOST_TEST(stringTrimCopy(unicodeWhitespace + "Nomad" + unicodeWhitespace) == "Nomad");
    BOOST_TEST(stringLeftTrimCopy(unicodeWhitespace + "Nomad ") == "Nomad ");
    BOOST_TEST(stringRightTrimCopy(" Nomad" + unicodeWhitespace) == " Nomad");
}

BOOST_AUTO_TEST_CASE(string_views_do_not_require_null_termination)
{
    const NomadString backing = "xxalphabetayy";
    const NomadStringView alpha(backing.data() + 2, 5);
    const NomadStringView beta(backing.data() + 7, 4);

    BOOST_TEST(stringEqualTo(alpha, "alpha"));
    BOOST_TEST(stringLessThan(alpha, beta));
    BOOST_TEST(stringConcatenate(alpha, beta) == "alphabeta");

    std::unordered_map<NomadString, NomadInteger, NomadStringHash, NomadStringEqual> values;
    values.emplace("alpha", 1);
    BOOST_TEST(values.contains(alpha));
}

BOOST_AUTO_TEST_CASE(temp_heap_split_and_create_temp_strings_and_vectors)
{
    // Ensure we start from a clean temporary heap
    resetTempHeap();

    // Test splitLines with NomadString
    NomadString text = "line1\nline2\r\nline3";
    std::vector<NomadString> out;
    splitLines(text, out);
    BOOST_TEST(out.size() == 3);
    BOOST_TEST(out[0] == "line1");
    BOOST_TEST(out[1] == "line2");
    BOOST_TEST(out[2] == "line3");

    // Test TempString overload of splitLines
    TempString t = createTempString("alpha\r\nbeta\ncharlie");
    TempStringVector tempOut;
    splitLines(t, tempOut);
    BOOST_TEST(tempOut.size() == 3);
    BOOST_TEST(tempOut[0] == "alpha");
    BOOST_TEST(tempOut[1] == "beta");
    BOOST_TEST(tempOut[2] == "charlie");

    // Test split with custom separator
    TempString csv = createTempString("a,b,c");
    TempStringVector csvOut;
    split(csv, ",", csvOut);
    BOOST_TEST(csvOut.size() == 3);
    BOOST_TEST(csvOut[0] == "a");
    BOOST_TEST(csvOut[1] == "b");
    BOOST_TEST(csvOut[2] == "c");

    const NomadString splitBacking = "xxleft::rightyy";
    const NomadStringView splitText(splitBacking.data() + 2, 11);
    TempStringVector viewOut;
    split(splitText, "::", viewOut);
    BOOST_TEST(viewOut.size() == 2);
    BOOST_TEST(viewOut[0] == "left");
    BOOST_TEST(viewOut[1] == "right");

    // Creating temporary containers should allocate from the temp heap
    auto tv = createTempVector<int>(3, 7);
    BOOST_TEST(tv.size() == 3);
    BOOST_TEST(tv[0] == 7);

    auto svec = createTempStringVector(std::vector<NomadString>{"x", "y"});
    BOOST_TEST(svec.size() == 2);
    BOOST_TEST(svec[0] == "x");

    // The temp heap should report allocated size > 0
    BOOST_TEST(getTempHeapSize() > 0);

    // Reset and ensure it goes back to 0
    resetTempHeap();
    BOOST_TEST(getTempHeapSize() == 0);
}

BOOST_AUTO_TEST_CASE(default_allocator_basic)
{
    Allocator* alloc = getDefaultAllocator();
    BOOST_TEST(alloc != nullptr);

    void* p = alloc->allocate(16);
    BOOST_TEST(p != nullptr);
    alloc->deallocate(p);

    resetTempHeap();
}

BOOST_AUTO_TEST_CASE(temp_heap_reuses_storage_after_reset)
{
    resetTempHeap();
    auto* resource = getTempBuffer();
    auto* first = resource->allocate(64, 64);
    BOOST_TEST(reinterpret_cast<std::uintptr_t>(first) % 64 == 0);

    const auto used = getTempHeapSize();
    BOOST_TEST(used >= 64);
    resource->deallocate(first, 64, 64);
    BOOST_TEST(getTempHeapSize() == used);

    resetTempHeap();
    BOOST_TEST(getTempHeapSize() == 0);
    const auto* reused = resource->allocate(64, 64);
    BOOST_TEST(reused == first);
    resetTempHeap();

    BOOST_CHECK_THROW(resource->allocate(getTempHeapMaxSize() + 1), std::bad_alloc);
    BOOST_TEST(getTempHeapSize() == 0);
}
