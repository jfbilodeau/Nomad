// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <ModuleTestFixture.hpp>

#include <nomad/compiler/CompilerDiagnostic.hpp>

#include <nomad/system/ProjectSession.hpp>

#include <boost/io/ios_state.hpp>
#include <boost/test/unit_test.hpp>

#include <iostream>
#include <sstream>

using namespace nomad;
using namespace nomad::test;

BOOST_AUTO_TEST_SUITE(test_module)

BOOST_AUTO_TEST_CASE(registration_completes_before_captured_cases_execute) {
    ModuleTestFixture fixture;
    auto& host = fixture.start(
        resolveModules(getSdkDirectory() / "modules", {"test"}),
        ModuleMode::Application
    );
    const auto compilation = host.compileSources({{
        {"first", {"first.nomad",
            "value = 7\n"
            "it \"retains captured values\" fun\n"
            "expect test.count == 2\nexpect value == 7\nend\n"
            "fun notAnEntry\nassert false\nend\n"
        }},
        {"second", {"second.nomad",
            "it \"executes the next registered case\" fun\nexpect true \"description\"\nend\n"
        }}
    }, {}});
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    std::ostringstream output;
    const boost::io::ios_rdbuf_saver restoreOutput(std::cout);
    std::cout.rdbuf(output.rdbuf());
    BOOST_TEST(host.run() == 0);
    BOOST_TEST(output.str().find("PASS retains captured values") != NomadString::npos);
    BOOST_TEST(output.str().find("PASS executes the next registered case") != NomadString::npos);
    BOOST_TEST(output.str().find(
        "Tests: 2; passed: 2; failed: 0; expectations: 3; failed expectations: 0"
    ) != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(expectations_report_original_locations_and_continue_without_assertions) {
    ModuleTestFixture fixture;
    auto& host = fixture.start(
        resolveModules(getSdkDirectory() / "modules", {"test"}),
        ModuleMode::Application,
        NomadConfiguration::parse("[compiler]\nassertions = false\n")
    );
    const auto compilation = host.compileSources({{{
        "checks", {"checks.nomad",
            "expect false \"registration\"\n"
            "it \"continues after a failed expectation\" fun\n"
            "expect false \"case failure\"\n"
            "print \"AFTER_EXPECTATION\"\nend\n"
            "it \"runs later cases after a failure\" fun\nexpect true\nend\n"
        }
    }}, {}});
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    std::ostringstream output;
    const boost::io::ios_rdbuf_saver restoreOutput(std::cout);
    std::cout.rdbuf(output.rdbuf());
    BOOST_TEST(host.run() == 1);
    BOOST_TEST(output.str().find("checks.nomad:1: FAIL <suite>: registration") != NomadString::npos);
    BOOST_TEST(output.str().find(
        "checks.nomad:3: FAIL continues after a failed expectation: case failure"
    ) != NomadString::npos);
    BOOST_TEST(output.str().find("AFTER_EXPECTATION") != NomadString::npos);
    BOOST_TEST(output.str().find("PASS runs later cases after a failure") != NomadString::npos);
    BOOST_TEST(output.str().find(
        "Tests: 2; passed: 1; failed: 1; expectations: 3; failed expectations: 2"
    ) != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(empty_suites_fail_without_registering_module_entries) {
    ModuleTestFixture fixture;
    auto& host = fixture.start(
        resolveModules(getSdkDirectory() / "modules", {"test"}),
        ModuleMode::Application
    );
    const auto compilation = host.compileSources({});
    BOOST_REQUIRE_MESSAGE(
        compilation.succeeded(),
        (compilation.diagnostics.empty() ? "" : formatDiagnostic(compilation.diagnostics.front()))
    );
    std::ostringstream output;
    const boost::io::ios_rdbuf_saver restoreOutput(std::cout);
    std::cout.rdbuf(output.rdbuf());
    BOOST_TEST(host.run() == 1);
    BOOST_TEST(output.str().find("No tests registered.") != NomadString::npos);
}

BOOST_AUTO_TEST_SUITE_END()
