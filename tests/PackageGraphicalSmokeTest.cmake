foreach(REQUIRED IN ITEMS NOMAD_CLI NOMAD_SMOKE_PROJECT NOMAD_TEST_ROOT NOMAD_RUNTIME_SUFFIX NOMAD_PACKAGE_ARTIFACT_DIR)
    if(NOT DEFINED ${REQUIRED})
        message(FATAL_ERROR "${REQUIRED} is required")
    endif()
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/TestProcess.cmake")

function(run_success DESCRIPTION)
    nomadRunTestCommand("${DESCRIPTION}" COMMAND ${ARGN})
endfunction()

file(REMOVE_RECURSE "${NOMAD_TEST_ROOT}")
file(MAKE_DIRECTORY "${NOMAD_TEST_ROOT}")
set(PROJECT_DIRECTORY "${NOMAD_TEST_ROOT}/project")
file(COPY "${NOMAD_SMOKE_PROJECT}/" DESTINATION "${PROJECT_DIRECTORY}")
run_success("Graphical smoke project compilation" "${NOMAD_CLI}" check "${PROJECT_DIRECTORY}")
nomadRunTestCommand("Graphical smoke project packaging" TIMEOUT 120
    COMMAND "${NOMAD_CLI}" package "${PROJECT_DIRECTORY}" --force --assertions)
file(GLOB ARCHIVES "${PROJECT_DIRECTORY}/dist/nomad-package-smoke-*-0.1.0.zip")
list(LENGTH ARCHIVES ARCHIVE_COUNT)
if(NOT ARCHIVE_COUNT EQUAL 1)
    message(FATAL_ERROR "Expected exactly one graphical smoke ZIP, got: ${ARCHIVES}")
endif()
list(GET ARCHIVES 0 ARCHIVE)
set(EXTRACTED "${NOMAD_TEST_ROOT}/extracted")
file(ARCHIVE_EXTRACT INPUT "${ARCHIVE}" DESTINATION "${EXTRACTED}")
file(READ "${EXTRACTED}/nomad.toml" MANIFEST)
string(REGEX REPLACE "entry = ['\"]init['\"]" "entry = \"automated\"" AUTOMATED_MANIFEST "${MANIFEST}")
if(MANIFEST STREQUAL AUTOMATED_MANIFEST)
    message(FATAL_ERROR "Could not select automated smoke entry")
endif()
file(WRITE "${EXTRACTED}/nomad.toml" "${AUTOMATED_MANIFEST}")
nomadRunTestCommand("Graphical fixture initialization"
    COMMAND "${CMAKE_COMMAND}" -E env SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
        "${EXTRACTED}/nomad-package-smoke${NOMAD_RUNTIME_SUFFIX}"
    WORKING_DIRECTORY "${EXTRACTED}"
    OUTPUT_VARIABLE OUTPUT ERROR_VARIABLE ERROR_OUTPUT OUTPUT_MATCH "PACKAGING_SMOKE_COMPLETE"
)
if("${OUTPUT}\n${ERROR_OUTPUT}" MATCHES "\\[(ERROR|FATAL)\\]")
    message(FATAL_ERROR "Graphical fixture logged an error:\n${OUTPUT}\n${ERROR_OUTPUT}")
endif()
file(MAKE_DIRECTORY "${NOMAD_PACKAGE_ARTIFACT_DIR}")
get_filename_component(ARCHIVE_NAME "${ARCHIVE}" NAME)
file(COPY_FILE "${ARCHIVE}" "${NOMAD_PACKAGE_ARTIFACT_DIR}/${ARCHIVE_NAME}")
file(SHA256 "${ARCHIVE}" CHECKSUM)
file(WRITE "${NOMAD_PACKAGE_ARTIFACT_DIR}/SHA256SUMS.txt" "${CHECKSUM}  ${ARCHIVE_NAME}\n")
file(REMOVE_RECURSE "${NOMAD_TEST_ROOT}")
