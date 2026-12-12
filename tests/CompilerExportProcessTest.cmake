foreach(REQUIRED IN ITEMS NOMADC NOMAD_VERSION NOMAD_TEST_ROOT)
    if(NOT DEFINED ${REQUIRED})
        message(FATAL_ERROR "${REQUIRED} is required")
    endif()
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/TestProcess.cmake")

set(PROJECT "${NOMAD_TEST_ROOT}/project with spaces")
file(MAKE_DIRECTORY "${PROJECT}/res/scripts")
file(WRITE "${PROJECT}/nomad.toml"
    "schema = 1\n[project]\nname = \"Compiler export test\"\nidentifier = \"org.nomad.exports\"\n"
    "version = \"0.1.0\"\nexecutable = \"compiler-exports\"\n"
    "[nomad]\nversion = \"${NOMAD_VERSION}\"\nmodules = [\"system\"]\n"
    "[scripts]\ndirectories = [\"res/scripts\"]\n[resources]\ndirectory = \"res\"\n")
set(SCRIPT "${PROJECT}/res/scripts/main.nomad")
file(WRITE "${SCRIPT}"
    "private class FileHidden\nvalue = 1\nend\n"
    "private struct FileState\nvalue = 1\nend\n"
    "private const fileSecret = 7\n"
    "private fun fileHelper\nreturn fileSecret\nend\n"
    "open hub fileShared\nprivate fileCounter = 0\n"
    "fun readCount\nreturn fileShared.fileCounter\nend\nend\n"
    "hub exportedHub\nprivate stored = 1\n"
    "prop doubled exportedHub.stored * 2\nset exportedHub.stored = value / 2\n"
    "prop guarded exportedHub.stored + 1\nprivate set exportedHub.stored = value - 1\n"
    "private prop hidden exportedHub.stored\nend\n"
    "struct ExportEmpty\nend\n"
    "struct ExportPoint\ntext = \"export\"\nprivate internalNumber = 1\n"
    "init number:int\nthis.number = number\nend\n"
    "fun read delta:int\nreturn this.number + delta\nend\n"
    "fun create number:int\nreturn new ExportPoint number\nend\n"
    "prop doubled\nreturn this.number * 2\nset\nthis.number = value / 2\nend\n"
    "prop guarded\nreturn this.internalNumber\nprivate set\nthis.internalNumber = value\nend\n"
    "private prop internalLabel\nreturn this.text\nend\n"
    "private fun internalRead\nreturn this.internalNumber\nend\n"
    "prop label\nreturn this.text.toUpper\nend\nend\n"
    "fun exportedStruct value:ExportPoint empty:ExportEmpty\nreturn value\nend\n"
    "fun optionalCheck\nassert false\nreturn 1\nend\n"
    "fun exportedAnswer\nreturn 42\nend\nfun otherAnswer\nreturn 1\nend\nassert false\nreturn exportedAnswer\n")

nomadRunTestCommand("Dump without executing source"
    COMMAND "${NOMADC}" dump "${PROJECT}" OUTPUT_MATCH "function exportedAnswer")
nomadRunTestCommand("Dump enabled assertions"
    COMMAND "${NOMADC}" dump "${PROJECT}" --function optionalCheck --assertions
    OUTPUT_VARIABLE ASSERTIONS_ENABLED)
nomadRunTestCommand("Dump omitted assertions"
    COMMAND "${NOMADC}" dump "${PROJECT}" --function optionalCheck --no-assertions
    OUTPUT_VARIABLE ASSERTIONS_DISABLED)
if(NOT ASSERTIONS_ENABLED MATCHES "assert" OR ASSERTIONS_DISABLED MATCHES "assert")
    message(FATAL_ERROR "Compiler assertion flags did not change emitted instructions")
endif()
nomadRunTestCommand("Check with omitted assertions"
    COMMAND "${NOMADC}" check "${PROJECT}" --no-assertions)
nomadRunTestCommand("Reject conflicting compiler assertion flags" EXPECT_FAILURE
    COMMAND "${NOMADC}" dump "${PROJECT}" --assertions --no-assertions)
nomadRunTestCommand("Dump selected function"
    COMMAND "${NOMADC}" dump "${PROJECT}" --function exportedAnswer
    OUTPUT_VARIABLE SELECTED OUTPUT_MATCH "function exportedAnswer")
if(SELECTED MATCHES "function otherAnswer")
    message(FATAL_ERROR "Selected dump included another function")
endif()

nomadRunTestCommand("Dump logical struct parameters without executing source"
    COMMAND "${NOMADC}" dump "${PROJECT}" --function exportedStruct
    OUTPUT_MATCH "function exportedStruct value:ExportPoint empty:ExportEmpty")

nomadRunTestCommand("Reject unknown dump function" EXPECT_FAILURE
    COMMAND "${NOMADC}" dump "${PROJECT}" --function missing
    OUTPUT_VARIABLE UNKNOWN_OUTPUT ERROR_VARIABLE UNKNOWN_ERROR)
if(NOT UNKNOWN_OUTPUT STREQUAL "" OR NOT UNKNOWN_ERROR MATCHES "error: Unknown function 'missing'")
    message(FATAL_ERROR "Unknown function diagnostic changed:\n${UNKNOWN_OUTPUT}\n${UNKNOWN_ERROR}")
endif()

set(DOCUMENTATION "${NOMAD_TEST_ROOT}/reference.md")
nomadRunTestCommand("Generate documentation without executing source"
    COMMAND "${NOMADC}" docs "${PROJECT}" --output "${DOCUMENTATION}")
file(READ "${DOCUMENTATION}" CONTENTS)
if(NOT CONTENTS MATCHES "exportedAnswer" OR NOT CONTENTS MATCHES "## Functions")
    message(FATAL_ERROR "Documentation did not contain the compiled API")
endif()
foreach(EXPECTED IN ITEMS
    "Constructor: `new ExportPoint number:int` -> `ExportPoint`"
    "#### `number`" "`read delta:int -> int`" "value:ExportPoint" "empty:ExportEmpty"
    "#### `doubled` (*read/write property*)" "`doubled:int`"
    "#### `guarded` (*read-only property*)" "`guarded:int`"
    "#### `label` (*read-only property*)" "`label:string`"
    "#### `create` (*auto-static method*)" "Callable through `ExportPoint.create` or an instance.")
    string(FIND "${CONTENTS}" "${EXPECTED}" POSITION)
    if(POSITION EQUAL -1)
        message(FATAL_ERROR "Documentation omitted a logical struct declaration: ${EXPECTED}")
    endif()
endforeach()
foreach(EXPECTED IN ITEMS
    "## Hub Properties"
    "### `exportedHub.doubled` (*read/write property*)"
    "### `exportedHub.guarded` (*read-only property*)")
    string(FIND "${CONTENTS}" "${EXPECTED}" POSITION)
    if(POSITION EQUAL -1)
        message(FATAL_ERROR "Documentation omitted a hub property: ${EXPECTED}")
    endif()
endforeach()
foreach(INTERNAL_ACCESSOR IN ITEMS
    "ExportPoint$doubled$get" "ExportPoint$doubled$set" "ExportPoint$label$get"
    "internalNumber" "internalLabel" "internalRead"
    "FileHidden" "FileState" "fileSecret" "fileHelper" "fileCounter"
    "exportedHub.hidden" "exportedHub$doubled$get" "exportedHub$doubled$set")
    string(FIND "${CONTENTS}" "${INTERNAL_ACCESSOR}" POSITION)
    if(NOT POSITION EQUAL -1)
        message(FATAL_ERROR "Documentation exposed a private member or internal accessor: ${INTERNAL_ACCESSOR}")
    endif()
endforeach()

set(GRAMMAR "${NOMAD_TEST_ROOT}/nomad.tmLanguage.json")
nomadRunTestCommand("Generate struct declaration grammar"
    COMMAND "${NOMADC}" textmate "${PROJECT}" --output "${GRAMMAR}")
file(READ "${GRAMMAR}" GRAMMAR_JSON)
string(JSON STRUCT_PATTERN_TYPE TYPE "${GRAMMAR_JSON}" repository structs patterns)
if(NOT STRUCT_PATTERN_TYPE STREQUAL "ARRAY")
    message(FATAL_ERROR "TextMate grammar omitted struct declaration patterns")
endif()
string(JSON PROPERTY_PATTERN_TYPE TYPE "${GRAMMAR_JSON}" repository properties patterns)
if(NOT PROPERTY_PATTERN_TYPE STREQUAL "ARRAY")
    message(FATAL_ERROR "TextMate grammar omitted property declaration patterns")
endif()
string(JSON FUNCTION_PATTERN GET "${GRAMMAR_JSON}" repository functions patterns 0 match)
foreach(EXPECTED IN ITEMS "math\\.ceiling" "math\\.floor" "system\\.exit")
    string(FIND "${FUNCTION_PATTERN}" "${EXPECTED}" POSITION)
    if(POSITION EQUAL -1)
        message(FATAL_ERROR "TextMate grammar omitted a module function: ${EXPECTED}")
    endif()
endforeach()

set(ENGINE_DOCUMENTATION "${NOMAD_TEST_ROOT}/engine-reference.md")
nomadCreateProjectlessTestDirectory(ENGINE_WORKING_DIRECTORY)
nomadRunTestCommand("Generate engine-only documentation with module declarations"
    COMMAND "${NOMADC}" docs --output "${ENGINE_DOCUMENTATION}"
    WORKING_DIRECTORY "${ENGINE_WORKING_DIRECTORY}")
file(REMOVE_RECURSE "${ENGINE_WORKING_DIRECTORY}")
file(READ "${ENGINE_DOCUMENTATION}" ENGINE_CONTENTS)
foreach(EXPECTED IN ITEMS "math.ceiling" "math.floor" "system.exit")
    string(FIND "${ENGINE_CONTENTS}" "${EXPECTED}" POSITION)
    if(POSITION EQUAL -1)
        message(FATAL_ERROR "Engine-only documentation omitted a module function: ${EXPECTED}")
    endif()
endforeach()

file(WRITE "${SCRIPT}" "return missingExportValue\n")
nomadRunTestCommand("Generate module grammar without analyzing invalid application source"
    COMMAND "${NOMADC}" textmate "${PROJECT}" --output "${GRAMMAR}")
nomadRunTestCommand("Reject dumping invalid source" EXPECT_FAILURE
    COMMAND "${NOMADC}" dump "${PROJECT}" OUTPUT_VARIABLE INVALID_OUTPUT ERROR_VARIABLE INVALID_ERROR)
if(NOT INVALID_OUTPUT STREQUAL "" OR NOT INVALID_ERROR MATCHES "missingExportValue")
    message(FATAL_ERROR "Invalid source produced partial instructions or lost diagnostics")
endif()

file(WRITE "${DOCUMENTATION}" "unchanged")
nomadRunTestCommand("Reject documenting invalid source" EXPECT_FAILURE
    COMMAND "${NOMADC}" docs "${PROJECT}" --output "${DOCUMENTATION}"
    ERROR_VARIABLE DOCUMENTATION_ERROR)
file(READ "${DOCUMENTATION}" CONTENTS)
if(NOT CONTENTS STREQUAL "unchanged" OR NOT DOCUMENTATION_ERROR MATCHES "missingExportValue")
    message(FATAL_ERROR "Failed compilation overwrote documentation or lost diagnostics")
endif()
