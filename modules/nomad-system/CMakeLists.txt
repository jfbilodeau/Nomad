include("${CMAKE_CURRENT_SOURCE_DIR}/generated/nomad-module.cmake")

add_library(nomad-system SHARED
    ${NOMAD_SOURCE_DIR}/nomad/system/SystemFunctions.cpp
    ${NOMAD_SOURCE_DIR}/nomad/system/SystemModule.cpp
)

nomad_configure_library_target(nomad-system)
nomad_add_module_bindings(nomad-system)
set_target_properties(nomad-system PROPERTIES OUTPUT_NAME "system.nomad")
target_link_libraries(nomad-system PUBLIC Nomad::Language)
