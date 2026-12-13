cmake_minimum_required(VERSION 3.30)

include("${NOMAD_BINDING_BUILD_ENVIRONMENT}")
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef identifier)
set(workspace "${NOMAD_BINDING_BUILD_ROOT}/case-${identifier}")
file(MAKE_DIRECTORY "${workspace}/module/scripts")
file(COPY "${NOMAD_BINDING_BUILD_ENVIRONMENT}" DESTINATION "${workspace}")
configure_file("${NOMAD_BINDING_BUILD_FIXTURE}" "${workspace}/implementation.cpp" COPYONLY)
configure_file("${NOMAD_DIRECT_CONSTRUCTOR_FIXTURE}" "${workspace}/DirectNativeConstructorFixture.cpp" COPYONLY)
configure_file("${NOMAD_DIRECT_CONSTRUCTOR_HEADER}" "${workspace}/DirectNativeConstructorFixture.hpp" COPYONLY)
set(direct_constructor_failure_case 0)

function(check_command description expectation)
    execute_process(
        COMMAND ${ARGN}
        WORKING_DIRECTORY "${workspace}"
        RESULT_VARIABLE status
        OUTPUT_VARIABLE output
        ERROR_VARIABLE errors
        TIMEOUT 180
    )
    string(APPEND output "\n${errors}")
    if(expectation STREQUAL "pass")
        if(NOT "${status}" STREQUAL "0")
            message(FATAL_ERROR "${description} failed (${status}):\n${output}")
        endif()
    elseif("${status}" STREQUAL "0")
        message(FATAL_ERROR "${description} unexpectedly succeeded:\n${output}")
    endif()
    set(last_output "${output}" PARENT_SCOPE)
    if(expectation STREQUAL "pass")
        message(STATUS "${description}: passed")
    else()
        message(STATUS "${description}: failed as expected")
    endif()

endfunction()

function(generate_bindings)
    check_command("Generate contracts" pass "${NOMAD_BINDING_CLI}" generate-bindings module)
endfunction()

function(configure_fixture failure_case)
    set(platform)
    if(NOMAD_BINDING_BUILD_PLATFORM)
        list(APPEND platform -A "${NOMAD_BINDING_BUILD_PLATFORM}")
    endif()
    if(NOMAD_BINDING_BUILD_TOOLSET)
        list(APPEND platform -T "${NOMAD_BINDING_BUILD_TOOLSET}")
    endif()
    check_command("Configure fixture ${failure_case}" pass "${CMAKE_COMMAND}"
        -S "${workspace}" -B "${workspace}/build"
        -G "${NOMAD_BINDING_BUILD_GENERATOR}" ${platform}
        "-DCMAKE_CXX_COMPILER=${NOMAD_BINDING_BUILD_COMPILER}"
        "-DCMAKE_BUILD_TYPE=${NOMAD_BINDING_BUILD_CONFIGURATION}"
        "-DNOMAD_BINDING_FAILURE_CASE=${failure_case}"
        "-DNOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE=${direct_constructor_failure_case}")
endfunction()

function(build_fixture description expectation)
    check_command("${description}" "${expectation}" "${CMAKE_COMMAND}"
        --build "${workspace}/build" --config "${NOMAD_BINDING_BUILD_CONFIGURATION}" --parallel 2)
    set(last_output "${last_output}" PARENT_SCOPE)
endfunction()

file(WRITE "${workspace}/module/module.toml" "schema = 1\n[module]\nname = 'contract'\n")
set(source [=[open hub api
    class Counter
        foreign init value:int
        foreign prop value:int
        set
        foreign prop [index:int]:string
        foreign fun increment amount:int return int
    end
    foreign prop current:int
    foreign fun transform value:int return int
    foreign fun transform value:string return string
    foreign fun echoCounter value:api.Counter marker:int return api.Counter
    foreign fun echoArray values:int[] marker:int return int[]
    foreign fun echo value:T return T
end
]=])
file(WRITE "${workspace}/module/scripts/api.nomad" "${source}")
file(MAKE_DIRECTORY "${workspace}/direct/scripts")
file(WRITE "${workspace}/direct/module.toml" "schema = 1\n[module]\nname = 'direct-constructor'\n")
file(WRITE "${workspace}/direct/scripts/counter.nomad" [=[
foreign class NativeCounter
    foreign init
    foreign init value:int label:string
    foreign prop value:int
    foreign prop label:string
end

fun makeNativeCounter value:int label:string
    return new NativeCounter value label
end

open hub ownedCounter
    initializations = 0
    initialized = ownedCounter.initialize
    fun initialize
        ownedCounter.initializations = ownedCounter.initializations + 1
        return 1
    end
    foreign prop value:int
    set
    foreign fun advance amount:int return int
end
]=])
file(WRITE "${workspace}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.30)
project(ForeignBindingContract LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
include("${CMAKE_CURRENT_SOURCE_DIR}/environment.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/module/generated/nomad-module.cmake")
add_library(contract SHARED implementation.cpp)
nomad_add_module_bindings(contract)
target_include_directories(contract PRIVATE ${NOMAD_BINDING_BUILD_INCLUDES})
target_link_libraries(contract PRIVATE "${NOMAD_BINDING_BUILD_LIBRARY}")
target_compile_definitions(contract PRIVATE
    BOOST_ALL_NO_LIB
    NOMAD_BINDING_FAILURE_CASE=${NOMAD_BINDING_FAILURE_CASE}
    $<$<CONFIG:Debug>:NOMAD_DEBUG>)
set_target_properties(contract PROPERTIES
    OUTPUT_NAME contract.nomad
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/module/$<0:>"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/module/$<0:>")
if(WIN32)
    set_target_properties(contract PROPERTIES PREFIX "")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/direct/generated/nomad-module.cmake")
    include("${CMAKE_CURRENT_SOURCE_DIR}/direct/generated/nomad-module.cmake")
    add_executable(direct-constructor-poc EXCLUDE_FROM_ALL
        DirectNativeConstructorFixture.cpp ${NOMAD_BINDING_HEADERS} ${NOMAD_BINDING_SOURCES})
    target_include_directories(direct-constructor-poc PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}" "${NOMAD_BINDING_INCLUDE_DIRECTORY}"
        ${NOMAD_BINDING_BUILD_INCLUDES})
    target_link_libraries(direct-constructor-poc PRIVATE "${NOMAD_BINDING_BUILD_LIBRARY}")
    target_compile_definitions(direct-constructor-poc PRIVATE
        BOOST_ALL_NO_LIB NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE=${NOMAD_DIRECT_CONSTRUCTOR_FAILURE_CASE}
        $<$<CONFIG:Debug>:NOMAD_DEBUG>)
    set_target_properties(direct-constructor-poc PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/direct/$<0:>")
endif()
]=])

generate_bindings()
configure_fixture(0)
build_fixture("Complete native implementation" pass)

set(sdk "${workspace}/sdk")
file(MAKE_DIRECTORY "${sdk}/modules/contract")
file(COPY "${NOMAD_BINDING_CLI}" "${NOMAD_BINDING_RUNTIME}" DESTINATION "${sdk}")
file(COPY "${workspace}/module/module.toml" "${workspace}/module/scripts"
    DESTINATION "${sdk}/modules/contract")
file(COPY "${workspace}/build/module/${NOMAD_BINDING_BUILD_LIBRARY_NAME}"
    DESTINATION "${sdk}/modules/contract")
foreach(module IN ITEMS collections system test)
    file(MAKE_DIRECTORY "${sdk}/modules/${module}")
    file(COPY "${NOMAD_BINDING_SDK}/modules/${module}/module.toml"
        "${NOMAD_BINDING_SDK}/modules/${module}/${NOMAD_BINDING_${module}_LIBRARY}"
        DESTINATION "${sdk}/modules/${module}")
    if(EXISTS "${NOMAD_BINDING_SDK}/modules/${module}/scripts")
        file(COPY "${NOMAD_BINDING_SDK}/modules/${module}/scripts"
            DESTINATION "${sdk}/modules/${module}")
    endif()

endforeach()
file(MAKE_DIRECTORY "${workspace}/project/scripts" "${workspace}/project/tests")
string(CONFIGURE [=[
schema = 1
[project]
name = "Generated foreign contract"
identifier = "org.nomad.foreign-contract"
version = "0.1.0"
executable = "foreign-contract"
[nomad]
version = "@NOMAD_BINDING_BUILD_VERSION@"
modules = ["contract"]
[scripts]
directories = ["scripts"]
]=] project_manifest @ONLY)
file(WRITE "${workspace}/project/nomad.toml" "${project_manifest}")
file(WRITE "${workspace}/project/tests/contract.nomad" [=[
it "automatically binds every native contract entry" fun
    expect api.current == 41
    expect (api.transform 4) == 5
    expect (api.transform "text") == "text"
    counter = new api.Counter 10
    expect counter.value == 10
    expect counter[2] == "12"
    counter.value = 20
    alias = api.echoCounter counter -1
    alias.value = 21
    expect counter.value == 21
    expect (counter.increment 2) == 23
    expect (api.echo 7) == 7
    expect (api.echo "generic") == "generic"
    values = new int[1]
    values[0] = 7
    arrayAlias = api.echoArray values -1
    arrayAlias[0] = 9
    expect values[0] == 9
    expect arrayAlias.count == 1
end
]=])
get_filename_component(manager "${NOMAD_BINDING_CLI}" NAME)
if(WIN32)
    set(environment --modify "PATH=path_list_prepend:${NOMAD_BINDING_SDK}")
else()
    set(environment
        --modify "LD_LIBRARY_PATH=path_list_prepend:${NOMAD_BINDING_SDK}"
        --modify "DYLD_LIBRARY_PATH=path_list_prepend:${NOMAD_BINDING_SDK}")
endif()
check_command("Ordinary Nomad runtime uses automatic bindings" pass "${CMAKE_COMMAND}" -E env
    ${environment} -- "${sdk}/${manager}" test "${workspace}/project")
if(NOT last_output MATCHES "Tests: 1; passed: 1; failed: 0; expectations: 11; failed expectations: 0")
    message(FATAL_ERROR "Unexpected Nomad contract results:\n${last_output}")
endif()

string(REPLACE "foreign prop current:int" "foreign prop current:float" incompatible_source "${source}")
file(WRITE "${sdk}/modules/contract/scripts/api.nomad" "${incompatible_source}")
check_command("Changed runtime source is rejected by shared contracts" fail "${CMAKE_COMMAND}" -E env
    ${environment} -- "${sdk}/${manager}" test "${workspace}/project")
if(NOT last_output MATCHES "property mismatch" OR last_output MATCHES "Tests:")
    message(FATAL_ERROR "Runtime contract mismatch failed for the wrong reason:\n${last_output}")
endif()
file(WRITE "${sdk}/modules/contract/scripts/api.nomad" "${source}")

file(APPEND "${workspace}/module/generated/include/nomad/generated/contract/Bindings.hpp" "\n")
build_fixture("Changed generated header rejects stale contracts" fail)
if(NOT last_output MATCHES "Generated bindings are stale")
    message(FATAL_ERROR "Generated-file freshness failed for the wrong reason:\n${last_output}")
endif()
generate_bindings()
string(REPLACE "\n" "\r\n" crlf_source "${source}")
file(WRITE "${workspace}/module/scripts/api.nomad" "${crlf_source}")
build_fixture("CRLF source preserves current contracts" pass)
file(WRITE "${workspace}/module/scripts/api.nomad" "${source}")

file(APPEND "${workspace}/module/scripts/api.nomad" "\n")
build_fixture("Changed source rejects stale contracts" fail)
if(NOT last_output MATCHES "Generated bindings are stale")
    message(FATAL_ERROR "Source freshness failed for the wrong reason:\n${last_output}")
endif()
file(WRITE "${workspace}/module/scripts/api.nomad" "${source}")
file(WRITE "${workspace}/module/scripts/additional.nomad"
    "open hub api\nforeign fun unimplemented return int\nend\n")
build_fixture("New source rejects stale contracts" fail)
if(NOT last_output MATCHES "script inventory changed")
    message(FATAL_ERROR "Source inventory failed for the wrong reason:\n${last_output}")
endif()
generate_bindings()
build_fixture("Regenerated new declaration requires its implementation" fail)
if(NOT last_output MATCHES "invokeUnimplemented")
    message(FATAL_ERROR "New declaration failed for the wrong reason:\n${last_output}")
endif()
file(REMOVE "${workspace}/module/scripts/additional.nomad")
build_fixture("Removed source rejects stale contracts" fail)
if(NOT last_output MATCHES "script inventory changed")
    message(FATAL_ERROR "Removed-source inventory failed for the wrong reason:\n${last_output}")
endif()
generate_bindings()

foreach(failure_case RANGE 1 14)
    configure_fixture("${failure_case}")
    build_fixture("Reject incomplete or incompatible implementation ${failure_case}" fail)
    if(failure_case EQUAL 1)
        set(symbols getCurrent getValue)
    elseif(failure_case EQUAL 2)
        set(symbols setValue)
    elseif(failure_case EQUAL 3)
        set(symbols construct)
    elseif(failure_case EQUAL 4)
        set(symbols createEchoSpecialization)
    elseif(failure_case EQUAL 5 OR failure_case EQUAL 6)
        set(symbols invokeTransform)
    elseif(failure_case EQUAL 7)
        set(symbols invokeIncrement)
    elseif(failure_case EQUAL 8 OR failure_case EQUAL 9 OR failure_case EQUAL 11 OR failure_case EQUAL 12)
        set(symbols bindStringMembers)
    elseif(failure_case EQUAL 13)
        set(symbols startsWith)
    elseif(failure_case EQUAL 14)
        set(symbols invokeGetIndexedValue)
    else()
        set(symbols getLength)
    endif()
    foreach(symbol IN LISTS symbols)
        if(NOT last_output MATCHES "${symbol}")
            message(FATAL_ERROR "Missing expected ${symbol} failure:\n${last_output}")
        endif()
    endforeach()
    if(failure_case EQUAL 8 OR failure_case EQUAL 9 OR failure_case EQUAL 11 OR failure_case EQUAL 12)
        if(NOT last_output MATCHES "StringImplementation|constraints|constraint|no matching|no instance")
            message(FATAL_ERROR "Direct native signature failed for the wrong reason:\n${last_output}")
        endif()
    elseif(failure_case EQUAL 6)
        if(NOT last_output MATCHES "C2556|C2511|C2371|return type|no declaration matches|does not match|not match|ambiguating")
            message(FATAL_ERROR "Wrong signature did not produce a compilation diagnostic:\n${last_output}")
        endif()
    elseif(NOT last_output MATCHES "LNK20[01][19]|undefined reference|undefined symbol")
        message(FATAL_ERROR "Missing definition did not produce a link diagnostic:\n${last_output}")
    endif()
endforeach()

configure_fixture(0)
build_fixture("Complete implementation recovers after failures" pass)

set(executable_suffix)
if(WIN32)
    set(executable_suffix ".exe")
endif()
check_command("Generate native-backed constructors from source" pass
    "${NOMAD_BINDING_CLI}" generate-bindings "${workspace}/direct")
check_command("Native-backed source bindings are current" pass
    "${NOMAD_BINDING_CLI}" generate-bindings "${workspace}/direct" --check)
configure_fixture(0)
check_command("Build direct-native constructor POC" pass "${CMAKE_COMMAND}"
    --build "${workspace}/build" --config "${NOMAD_BINDING_BUILD_CONFIGURATION}"
    --target direct-constructor-poc --parallel 2)
check_command("Run direct-native constructor POC" pass "${CMAKE_COMMAND}" -E env
    ${environment} -- "${workspace}/build/direct/direct-constructor-poc${executable_suffix}"
    "${workspace}/direct")

foreach(direct_constructor_failure_case RANGE 1 7)
    configure_fixture(0)
    check_command("Reject direct-native constructor implementation ${direct_constructor_failure_case}" fail
        "${CMAKE_COMMAND}" --build "${workspace}/build" --config "${NOMAD_BINDING_BUILD_CONFIGURATION}"
        --target direct-constructor-poc --parallel 2)
    if(direct_constructor_failure_case EQUAL 5)
        if(NOT last_output MATCHES "create" OR
            NOT last_output MATCHES "LNK20[01][19]|undefined reference|undefined symbol")
            message(FATAL_ERROR "Missing native factory did not fail linking:\n${last_output}")
        endif()
    elseif(NOT last_output MATCHES "NativeCounterImplementation|OwnedCounterHubImplementation|constraints|constraint|no matching|no instance")
        message(FATAL_ERROR "Native factory signature failed for the wrong reason:\n${last_output}")
    endif()
endforeach()

set(direct_constructor_failure_case 0)
configure_fixture(0)
check_command("Recover direct-native constructor POC" pass "${CMAKE_COMMAND}"
    --build "${workspace}/build" --config "${NOMAD_BINDING_BUILD_CONFIGURATION}"
    --target direct-constructor-poc --parallel 2)
check_command("Re-run direct-native constructor POC" pass "${CMAKE_COMMAND}" -E env
    ${environment} -- "${workspace}/build/direct/direct-constructor-poc${executable_suffix}"
    "${workspace}/direct")
file(REMOVE_RECURSE "${workspace}")
message(STATUS "Foreign implementation build contracts passed.")
