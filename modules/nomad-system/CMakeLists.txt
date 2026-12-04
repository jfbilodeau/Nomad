add_library(nomad-system SHARED
    ${NOMAD_SOURCE_DIR}/nomad/system/SystemFunctions.cpp
    ${NOMAD_SOURCE_DIR}/nomad/system/SystemModule.cpp
)

nomad_configure_library_target(nomad-system)
set_target_properties(nomad-system PROPERTIES OUTPUT_NAME "system.nomad")
target_link_libraries(nomad-system PUBLIC Nomad::Language)
target_include_directories(nomad-system PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/math.nomad"
)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/scripts/math.nomad" NOMAD_MATH_SOURCE)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/MathSource.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/MathSource.hpp"
    @ONLY
)

