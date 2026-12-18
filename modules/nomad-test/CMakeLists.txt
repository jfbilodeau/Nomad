add_library(nomad-test SHARED
    ${NOMAD_SOURCE_DIR}/nomad/test/TestModule.cpp
)

nomad_configure_library_target(nomad-test)
set_target_properties(nomad-test PROPERTIES OUTPUT_NAME "test.nomad")
target_link_libraries(nomad-test PRIVATE Nomad::Language)
