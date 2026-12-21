# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

# Add this line to disable the specific warning
add_compile_options(-Wno-missing-field-initializers)

# Expose shared Deskbot-2 portable components (deskbot_eyes, deskbot_motion)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
idf_build_set_property(MINIMAL_BUILD ON)

set(PROJECT_VER "2.6.0")
if(DEFINED NEMO_BUILD_NUMBER)
    string(LENGTH "${NEMO_BUILD_NUMBER}" NEMO_BUILD_LENGTH)
    if(NOT NEMO_BUILD_NUMBER MATCHES "^[1-9][0-9]*$" OR NEMO_BUILD_LENGTH GREATER 9)
        message(FATAL_ERROR "Invalid Nemo build number")
    endif()
    set(PROJECT_VER "2.6.0-nemo.${NEMO_BUILD_NUMBER}")
endif()
project(xiaozhi)
