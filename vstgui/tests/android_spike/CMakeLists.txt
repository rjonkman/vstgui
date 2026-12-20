##########################################################################################
# VSTGUI Android Port Spike (Phase 0)
# Offscreen rendering validation for the Cairo backend.
#
# Can be built standalone:
#   cmake -S vstgui/tests/android_spike -B build/android_spike -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/android_spike
# or as part of the main vstgui project (when the 'vstgui' target already exists).
##########################################################################################

cmake_minimum_required(VERSION 3.5)

if(NOT PROJECT_NAME)
    project(vstgui_android_spike)
endif()

# Keep the standalone host and tools out of a spike build
if(NOT DEFINED VSTGUI_STANDALONE)
    set(VSTGUI_STANDALONE OFF)
endif()
if(NOT DEFINED VSTGUI_TOOLS)
    set(VSTGUI_TOOLS OFF)
endif()

if(NOT TARGET vstgui)
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../.. ${CMAKE_BINARY_DIR}/vstgui)
endif()

set(target android_spike)
add_executable(${target} spike.cpp)
vstgui_set_cxx_version(${target} 17)
target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../..)
target_link_libraries(${target} vstgui)