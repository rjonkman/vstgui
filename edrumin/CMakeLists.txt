# ------------------------------------------------------------------------------
# eDRUMin editor for Android - Phase A
#
# Builds the shared eDRUMin editor (the "AF" UI, same sources as the Linux VST3
# plugin build in public.sdk/samples/vst/eDRUMin) as a static library for
# Android, plus the SDL3 harness shared library that hosts it.
#
# Configure per ABI with the NDK toolchain (see
# vstgui4/vstgui/tests/android_edrumin/build_native.sh):
#   cmake -S vstgui4/edrumin -B vstgui4/build/android_edrumin_x86_64 \
#     -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
#     -DANDROID_ABI=x86_64 -DANDROID_PLATFORM=android-24 \
#     -DCMAKE_BUILD_TYPE=Release \
#     -DVSTGUI_LIB=<vstgui4>/build/android_x64/Release/libs/libvstgui.a \
#     -DANDROID_DEPS=<sdk>/deps/x86_64
#
# Cache knobs:
#   AF_ROOT      - root of the AF source tree   (default ~/OneDrive/coding/AF)
#   DSPI_ROOT    - root of the DSPI app sources (default ~/OneDrive/coding/DSPI/source)
#   VSTGUI_LIB   - prebuilt libvstgui.a for this ABI (required)
#   ANDROID_DEPS - cross-compiled deps dir (cairo/freetype/png/pixman/SDL3)
# ------------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.16)
project(edrumin_android VERSION 1.0 DESCRIPTION "eDRUMin editor for Android")

if(NOT ANDROID)
    message(FATAL_ERROR "This target cross-compiles for Android; pass the NDK toolchain file")
endif()

set(AF_ROOT "$ENV{HOME}/OneDrive/coding/AF" CACHE PATH "AF source tree root")
set(DSPI_ROOT "$ENV{HOME}/OneDrive/coding/DSPI/source" CACHE PATH "DSPI source root")
set(ANDROID_DEPS "$ENV{HOME}/android-sdk/deps/${ANDROID_ABI}" CACHE PATH "Cross-compiled deps dir for this ABI")
set(VSTGUI_LIB "" CACHE FILEPATH "Prebuilt libvstgui.a for this ABI")

get_filename_component(VSTGUI4_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

if(NOT VSTGUI_LIB OR NOT EXISTS "${VSTGUI_LIB}")
    message(FATAL_ERROR "VSTGUI_LIB not set or missing - point it at the prebuilt libvstgui.a for ${ANDROID_ABI}")
endif()

# The static editor lib is linked into a shared library -> position independent code.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ------------------------------------------------------------------------------
# Sources: same list as the desktop VST3 plugin build, minus the VST3 controller
# (cids/controller/entry/paramids/processor) and the Win32/Linux app shells.
# ------------------------------------------------------------------------------
set(edrumin_editor_sources
    ${AF_ROOT}/AF/helpers/blowfish.cpp
    ${AF_ROOT}/eDRUMin/controls/editor.cpp
    ${AF_ROOT}/eDRUMin/controls/processBuff.cpp
    ${AF_ROOT}/eDRUMin/controls/NoteViewManager.cpp
    ${AF_ROOT}/eDRUMin/controls/ED_Gain_Controls.cpp
    ${AF_ROOT}/eDRUMin/controls/Recipe_Manager/recipeContainer.cpp
    ${AF_ROOT}/eDRUMin/controls/Pedal_Editor/pedalEditor.cpp
    ${AF_ROOT}/AF/controls/AFControlCore.cpp
    ${AF_ROOT}/AF/controls/AFControls.cpp
    ${AF_ROOT}/AF/controls/AFDrawTools.cpp
    ${AF_ROOT}/AF/controls/AFGUIBasics.cpp
    ${AF_ROOT}/eDRUMin/controls/AF_ED_Controls.cpp
    ${AF_ROOT}/AF/controls/AFPathContainer.cpp
    ${AF_ROOT}/AF/helpers/AF_md5.cpp
    ${AF_ROOT}/AF/helpers/AF_Base64.cpp
    # Android app-services TU: globals, HID stub wiring, C entry points
    ${CMAKE_CURRENT_LIST_DIR}/edrumin_app_services.cpp
    # Debug introspection TU (view-tree dump + hit test logging for the harness)
    ${CMAKE_CURRENT_LIST_DIR}/edrumin_debug.cpp
)

add_library(edrumin_editor STATIC ${edrumin_editor_sources})

# Definitions mirror DSPI/source/controller.cpp (TRIGGER/DSPT/SCREEN_* etc.)
# plus the Android port flag. PUBLIC so the harness TU sees the same macros.
target_compile_definitions(edrumin_editor PUBLIC
    ANDROID_APP
    TRIGGER
    DSPT
    USE_ADVANCED_HID_MANAGER
    SCREEN_W=640
    SCREEN_H=360
    WINDOW_HEADER_HEIGHT=3
    MINVER1=1
    MINVER2=0
    MINVER3=1
    MINVER4=4
)

target_include_directories(edrumin_editor PUBLIC
    ${VSTGUI4_ROOT}
    ${VSTGUI4_ROOT}/vstgui
    ${AF_ROOT}
    ${DSPI_ROOT}
)

target_compile_features(edrumin_editor PUBLIC cxx_std_17)

# Cross-compiled dep headers (cairo/freetype/png/pixman). AF sources do not
# include cairo directly, but platform headers in the include chain may.
target_include_directories(edrumin_editor PRIVATE
    ${ANDROID_DEPS}/include
    ${ANDROID_DEPS}/include/cairo
    ${ANDROID_DEPS}/include/pixman-1
    ${ANDROID_DEPS}/include/freetype2
    ${ANDROID_DEPS}/include/libpng16
)

# Version/FW macros, same precompiled header as the desktop plugin build.
target_precompile_headers(edrumin_editor PRIVATE ${AF_ROOT}/eDRUMin/helpers/ED_header.h)

# ------------------------------------------------------------------------------
# SDL3 harness shared library (loaded by SDLActivity via dlopen -> SDL_main).
# Sources live in the test app tree: vstgui4/vstgui/tests/android_edrumin
# ------------------------------------------------------------------------------
set(edrumin_main_sources
    ${VSTGUI4_ROOT}/vstgui/tests/android_edrumin/app/src/main/cpp/edrumin_main.cpp
)

add_library(edrumin_main SHARED ${edrumin_main_sources})

target_include_directories(edrumin_main PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}          # edrumin_editor_api.h
    ${ANDROID_DEPS}/include            # SDL3
    ${ANDROID_DEPS}/include/cairo
    ${ANDROID_DEPS}/include/pixman-1
    ${ANDROID_DEPS}/include/freetype2
    ${ANDROID_DEPS}/include/libpng16
)

# Link order matters: editor lib -> vstgui -> cairo stack -> SDL3 -> system.
target_link_directories(edrumin_main PRIVATE ${ANDROID_DEPS}/lib)
target_link_libraries(edrumin_main PRIVATE
    edrumin_editor
    ${VSTGUI_LIB}
    ${ANDROID_DEPS}/lib/libcairo.a
    ${ANDROID_DEPS}/lib/libfreetype.a
    ${ANDROID_DEPS}/lib/libpng16.a
    ${ANDROID_DEPS}/lib/libpixman-1.a
    SDL3
    z m dl log android
)