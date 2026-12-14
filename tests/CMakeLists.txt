add_executable(
    nomad_test
    ./ArrayObjectTest.cpp
    ./AudioDiscoveryTest.cpp
    ./AudioTest.cpp
    ./BindingGeneratorTest.cpp
    ./BindingTestFixture.cpp
    ./BindingTestFixture.hpp
    ./CallableCatalogTest.cpp
    ./ClassTypeTest.cpp
    ./ColorTest.cpp
    ./CompilationTest.cpp
    ./CompilerContextTest.cpp
    ./CompilerHooksTest.cpp
    ./CompilerTest.cpp
    ./DebugDrawTest.cpp
    ./DeclareIdTest.cpp
    ./DeferredNativeFunctionTest.cpp
    ./DeferredNativePropertyTest.cpp
    ./EntitySpriteAnchorTest.cpp
    ./EntityTextTest.cpp
    ./EventRegistrationCopyType.cpp
    ./EventRegistrationCopyType.hpp
    ./EventRegistrationTest.cpp
    ./ExecutionStateGuardTest.cpp
    ./ExpressionEvaluationTest.cpp
    ./ExpressionResolveTest.cpp
    ./FailingArgumentCopyType.cpp
    ./FailingArgumentCopyType.hpp
    ./FailingIteratorObject.cpp
    ./FailingIteratorObject.hpp
    ./FailingVariableContext.cpp
    ./FailingVariableContext.hpp
    ./FileSinkTest.cpp
    ./FormatStringCompilerTest.cpp
    ./GameConfigurationTest.cpp
    ./GameEventQueueTest.cpp
    ./GameStartupTest.cpp
    ./GeometryTest.cpp
    ./InterpreterReceiverTest.cpp
    ./InterpreterStorageTest.cpp
    ./InterpreterStructAssignmentTest.cpp
    ./InterpreterStructCallTest.cpp
    ./InterpreterStructMethodTest.cpp
    ./InterpreterStructPropertyTest.cpp
    ./InterpreterTest.cpp
    ./InterpreterValueTest.cpp
    ./IteratorObjectTest.cpp
    ./LanguageCallbackEventTest.cpp
    ./LanguageClassTest.cpp
    ./LanguageConstantTest.cpp
    ./LanguageContextVariableTest.cpp
    ./LanguageControlFlowTest.cpp
    ./LanguageFormatStringFunctionTest.cpp
    ./LanguageFunctionTest.cpp
    ./LanguageHubTest.cpp
    ./LanguageLexicalTest.cpp
    ./LanguageOperatorTest.cpp
    ./LanguageRegistryIdTest.cpp
    ./LanguageScriptDiscoveryTest.cpp
    ./LanguageServerTest.cpp
    ./LanguageStringLifetimeTest.cpp
    ./LanguageStructTest.cpp
    ./LanguageTestFixture.cpp
    ./LanguageTypeTest.cpp
    ./LanguageVariableIdTest.cpp
    ./LogConfigurationTest.cpp
    ./LogModuleTest.cpp
    ./LogSinkObjectTest.cpp
    ./LogTest.cpp
    ./LogTomlConfigurationTest.cpp
    ./ModuleGameTest.cpp
    ./ModuleHostTest.cpp
    ./ModuleManifestTest.cpp
    ./ModuleTestFixture.cpp
    ./ModuleTestFixture.hpp
    ./NativeCounterObject.cpp
    ./NativeMemberConflictTest.cpp
    ./NativeMemberExecutionTest.cpp
    ./NativeMemberSyntaxTest.cpp
    ./NativeMemberTest.cpp
    ./NativeStringMemberTest.cpp
    ./NomadConfigurationTest.cpp
    ./NomadObjectTest.cpp
    ./main.cpp
    ./NomadVersionTest.cpp
    ./ObjectConstructionTest.cpp
    ./OsModuleTest.cpp
    ./PackedSpriteRegistrationTest.cpp
    ./ParserTest.cpp
    ./ProgramOptionsTest.cpp
    ./ProjectConfigurationTest.cpp
    ./ProjectInitializerTest.cpp
    ./ProjectPackagerTest.cpp
    ./ReadOnlyCollectionTest.cpp
    ./RectanglePackerTest.cpp
    ./ReentrantRegistrationType.cpp
    ./ReentrantRegistrationType.hpp
    ./RuntimeTest.cpp
    ./ScriptBindingTest.cpp
    ./ScriptMethodTest.cpp
    ./ScriptObjectTest.cpp
    ./ScriptWrapperTest.cpp
    ./SourceCompilationTest.cpp
    ./SourceLoaderTest.cpp
    ./SpriteCatalogTest.cpp
    ./SpriteDiscoveryTest.cpp
    ./SpritePackerTest.cpp
    ./StatementExecutionTest.cpp
    ./StorageLocationReceiverTest.cpp
    ./StructTypeTest.cpp
    ./SystemTest.cpp
    ./TestDirectory.hpp
    ./TestDirectoryTest.cpp
    ./TestGameEntity.hpp
    ./TestModuleTest.cpp
    ./TestSystemFunctions.hpp
    ./TileMapDataTest.cpp
    ./TileMapTest.cpp
    ./TypeManagerTest.cpp
    ./TypedNativeFunctionTest.cpp
    ./TokenizerTest.cpp
    ./VariablePersistenceTest.cpp
    ./VirtualMachineStorageTest.cpp
)

target_include_directories(nomad_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Compile the retained example directly; generation is always an explicit developer action.
include("${CMAKE_CURRENT_SOURCE_DIR}/../modules/nomad-log/generated/nomad-module.cmake")
target_sources(nomad_test PRIVATE ${NOMAD_BINDING_HEADERS} ${NOMAD_BINDING_SOURCES})
target_include_directories(nomad_test PRIVATE "${NOMAD_BINDING_INCLUDE_DIRECTORY}")

include("${CMAKE_CURRENT_SOURCE_DIR}/modules/wrapper-fixture/generated/nomad-module.cmake")
target_sources(nomad_test PRIVATE ${NOMAD_BINDING_HEADERS} ${NOMAD_BINDING_SOURCES})
target_include_directories(nomad_test PRIVATE "${NOMAD_BINDING_INCLUDE_DIRECTORY}")

include("${CMAKE_CURRENT_SOURCE_DIR}/modules/foreign-fixture/generated/nomad-module.cmake")
target_sources(nomad_test PRIVATE ${NOMAD_BINDING_HEADERS} ${NOMAD_BINDING_SOURCES})
target_include_directories(nomad_test PRIVATE "${NOMAD_BINDING_INCLUDE_DIRECTORY}")

# Matches the `nomad` library so debug-only checks (e.g. the live string counter) are compiled into the tests.
target_compile_definitions(
    nomad_test
    PRIVATE
    $<$<CONFIG:Debug>:NOMAD_DEBUG>
    NOMAD_TEST_PROJECT_TEMPLATE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../templates/projects/default"
    NOMAD_TEST_FONT_FILE="${CMAKE_CURRENT_SOURCE_DIR}/projects/package-smoke/res/fonts/ProggyClean.ttf"
    NOMAD_TEST_MODULE_DIRECTORY="$<TARGET_FILE_DIR:nomad-module-fixture>"
    NOMAD_TEST_CORE_LIBRARY="$<TARGET_FILE:nomad-language>"
    NOMAD_TEST_LOG_BINDING_MODULE_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/../modules/nomad-log"
    NOMAD_TEST_GAME_BINDING_MODULE_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/../modules/nomad-game"
    NOMAD_TEST_FOREIGN_MODULE_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/modules/foreign-fixture"
    NOMAD_TEST_WRAPPER_MODULE_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/modules/wrapper-fixture"
)

add_library(nomad-module-fixture SHARED
    FixtureModuleBindings.cpp
    ModuleFixture.cpp
    NativeCounterObject.cpp
)
target_include_directories(nomad-module-fixture PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(nomad-module-fixture PROPERTIES OUTPUT_NAME "fixture.nomad")
if(WIN32)
    set_target_properties(nomad-module-fixture PROPERTIES PREFIX "")
endif()
target_link_libraries(nomad-module-fixture PRIVATE Nomad::Language)
add_dependencies(nomad_test nomad-module-fixture)

target_link_libraries(
    nomad_test
    PRIVATE
    nomad
    nomad-collections
    nomad-game
    nomad-log
    nomad-system
    Nomad::CliOptions
    archive
    Boost::nowide
    Boost::scope_exit
    Boost::unit_test_framework
)

if(NOMAD_ENABLE_SANITIZERS)
    target_link_libraries(nomad_test PRIVATE nomad_sanitizers)
endif()

nomad_copy_runtime_dependencies(nomad_test)

add_executable(nomad-value-cleanup-test ValueCleanupContractTest.cpp)
target_link_libraries(nomad-value-cleanup-test PRIVATE Nomad::Language)
nomad_copy_runtime_dependencies(nomad-value-cleanup-test)
add_dependencies(nomad_test nomad-value-cleanup-test)

add_test(NAME nomad_value_cleanup_contract
    COMMAND "${CMAKE_COMMAND}"
        "-DNOMAD_VALUE_CLEANUP_TEST=$<TARGET_FILE:nomad-value-cleanup-test>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/ValueCleanupProcessTest.cmake")
set_tests_properties(nomad_value_cleanup_contract PROPERTIES LABELS unit TIMEOUT 60)

# The remaining filter catches unassigned suites and root-level cases, including new tests.
set(NOMAD_TEST_AUDIO_FILTER "audio")
set(NOMAD_TEST_LANGUAGE_FILTER "language_*,native_*,array_objects,object_construction,callable_*,function_resolution")
set(NOMAD_TEST_BINDING_FILTER "binding_generator,script_bindings")
set(NOMAD_TEST_TOOLING_FILTER "compilation,project_*,sprite_*,audio_discovery,module_host,module_manifest,source_overlays")
set(NOMAD_TEST_GAME_STATE_FILTER "module_game/entity_*,plain_entity_*")
set(NOMAD_TEST_GAME_STORAGE_FILTER "module_game/native_entity_*,native_scene_*")
set(NOMAD_TEST_GAME_CALLBACKS_FILTER
    "module_game:!${NOMAD_TEST_GAME_STATE_FILTER}:!${NOMAD_TEST_GAME_STORAGE_FILTER}")
set(NOMAD_TEST_GAME_STARTUP_FILTER
    "game_startup,entity_text,entity_sprite_anchor,packed_sprite_registration,debug_draw")
set(NOMAD_TEST_REMAINING_FILTER
    "!${NOMAD_TEST_AUDIO_FILTER}:!${NOMAD_TEST_LANGUAGE_FILTER}:!${NOMAD_TEST_TOOLING_FILTER}:!${NOMAD_TEST_BINDING_FILTER}:!module_game:!${NOMAD_TEST_GAME_STARTUP_FILTER}")

add_test(NAME nomad_test_bindings
    COMMAND nomad_test "--run_test=${NOMAD_TEST_BINDING_FILTER}"
        --log_level=error --log_format=XML --log_sink=bindings-test-results.xml
        --report_format=XML --report_level=detailed --report_sink=nomad_test_bindings-report.xml
        --color_output=no)
set_tests_properties(nomad_test_bindings PROPERTIES LABELS unit)

foreach(GROUP IN ITEMS audio language tooling remaining game_state game_storage game_callbacks game_startup)
    string(TOUPPER "${GROUP}" GROUP_UPPER)
    add_test(NAME nomad_test_${GROUP}
        COMMAND nomad_test "--run_test=${NOMAD_TEST_${GROUP_UPPER}_FILTER}"
            --log_level=error --report_format=XML --report_level=detailed
            "--report_sink=nomad_test_${GROUP}-report.xml" --color_output=no)
    set_tests_properties(nomad_test_${GROUP} PROPERTIES LABELS unit)
endforeach()

add_test(NAME nomad_module_script_staging
    COMMAND "${CMAKE_COMMAND}"
        "-DNOMAD_MODULE_SCRIPT_STAGER=${CMAKE_SOURCE_DIR}/cmake/CopyModuleScripts.cmake"
        "-DNOMAD_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/module-script-staging/$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/ModuleScriptStagingTest.cmake")
set_tests_properties(nomad_module_script_staging PROPERTIES TIMEOUT 60)

if(TARGET nomadc)
    add_dependencies(nomad_test nomadc)
    add_test(NAME nomad_compiler_exports
        COMMAND "${CMAKE_COMMAND}"
            "-DNOMADC=$<TARGET_FILE:nomadc>"
            "-DNOMAD_VERSION=${PROJECT_VERSION}"
            "-DNOMAD_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/compiler-exports/$<CONFIG>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CompilerExportProcessTest.cmake")
    set_tests_properties(nomad_compiler_exports PROPERTIES TIMEOUT 60)
endif()

if(TARGET nomad-lsp)
    add_test(NAME nomad_lsp_process
        COMMAND "${CMAKE_COMMAND}"
            "-DNOMAD_LSP=$<TARGET_FILE:nomad-lsp>"
            "-DNOMAD_LSP_RUNTIME_DEPENDENCIES=$<JOIN:$<TARGET_RUNTIME_DLLS:nomad-lsp>,|>"
            "-DNOMAD_VERSION=${PROJECT_VERSION}"
            "-DNOMAD_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/lsp-process/$<CONFIG>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/LanguageServerProcessTest.cmake")
    set_tests_properties(nomad_lsp_process PROPERTIES TIMEOUT 60)
endif()

if(TARGET nomad-cli AND TARGET nomad-runtime)
    set(NOMAD_FOREIGN_BINDING_LIBRARY_PREFIX "${CMAKE_SHARED_LIBRARY_PREFIX}")
    if(WIN32)
        set(NOMAD_FOREIGN_BINDING_LIBRARY_PREFIX "")
    endif()

    set(NOMAD_FOREIGN_BINDING_ENVIRONMENT
        "${CMAKE_CURRENT_BINARY_DIR}/foreign-binding-build/$<CONFIG>/environment.cmake")
    file(GENERATE OUTPUT "${NOMAD_FOREIGN_BINDING_ENVIRONMENT}" CONTENT
"set(NOMAD_BINDING_CLI [==[$<TARGET_FILE:nomad-cli>]==])
set(NOMAD_BINDING_RUNTIME [==[$<TARGET_FILE:nomad-runtime>]==])
set(NOMAD_BINDING_SDK [==[$<TARGET_FILE_DIR:nomad-cli>]==])
set(NOMAD_BINDING_BUILD_COMPILER [==[${CMAKE_CXX_COMPILER}]==])
set(NOMAD_BINDING_BUILD_GENERATOR [==[${CMAKE_GENERATOR}]==])
set(NOMAD_BINDING_BUILD_PLATFORM [==[${CMAKE_GENERATOR_PLATFORM}]==])
set(NOMAD_BINDING_BUILD_TOOLSET [==[${CMAKE_GENERATOR_TOOLSET}]==])
set(NOMAD_BINDING_BUILD_CONFIGURATION [==[$<CONFIG>]==])
set(NOMAD_BINDING_BUILD_VERSION [==[${PROJECT_VERSION}]==])
set(NOMAD_BINDING_BUILD_INCLUDES [==[$<JOIN:$<TARGET_PROPERTY:nomad-language,INCLUDE_DIRECTORIES>,;>]==])
set(NOMAD_BINDING_BUILD_LIBRARY [==[$<TARGET_LINKER_FILE:nomad-language>]==])
set(NOMAD_BINDING_BUILD_LIBRARY_NAME [==[${NOMAD_FOREIGN_BINDING_LIBRARY_PREFIX}contract.nomad${CMAKE_SHARED_LIBRARY_SUFFIX}]==])
set(NOMAD_BINDING_BUILD_FIXTURE [==[${CMAKE_CURRENT_SOURCE_DIR}/ForeignBindingBuildFixture.cpp]==])
set(NOMAD_DIRECT_CONSTRUCTOR_FIXTURE [==[${CMAKE_CURRENT_SOURCE_DIR}/DirectNativeConstructorFixture.cpp]==])
set(NOMAD_DIRECT_CONSTRUCTOR_HEADER [==[${CMAKE_CURRENT_SOURCE_DIR}/DirectNativeConstructorFixture.hpp]==])
set(NOMAD_BINDING_BUILD_ROOT [==[${CMAKE_CURRENT_BINARY_DIR}/foreign-binding-build/$<CONFIG>]==])
set(NOMAD_BINDING_collections_LIBRARY [==[$<TARGET_FILE_NAME:nomad-collections>]==])
set(NOMAD_BINDING_system_LIBRARY [==[$<TARGET_FILE_NAME:nomad-system>]==])
set(NOMAD_BINDING_test_LIBRARY [==[$<TARGET_FILE_NAME:nomad-test>]==])
")
    add_test(NAME nomad_foreign_binding_build_contract
        COMMAND "${CMAKE_COMMAND}"
            "-DNOMAD_BINDING_BUILD_ENVIRONMENT=${NOMAD_FOREIGN_BINDING_ENVIRONMENT}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/ForeignBindingBuildTest.cmake")
    set_tests_properties(nomad_foreign_binding_build_contract PROPERTIES LABELS integration TIMEOUT 900)
endif()

include(IntegrationTests.cmake)
