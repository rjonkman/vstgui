#!/usr/bin/env bash
# ------------------------------------------------------------------------------
# Build libedrumin_main.so (the eDRUMin Android editor harness) for Android.
#
# The heavy lifting is done by the CMake project in vstgui4/edrumin, which
# builds:
#   - libedrumin_editor.a : the shared eDRUMin editor (AF UI) for Android
#   - libedrumin_main.so  : the SDL3 harness that hosts it
# linking the prebuilt libvstgui.a + cross-compiled deps (cairo, freetype,
# libpng16, pixman, SDL3).
#
# This script configures/builds both ABIs and copies the resulting .so files
# into the gradle app's jniLibs so ./gradlew assembleDebug can package them.
#
# Prerequisites:
#   - NDK r27c at $NDK_ROOT (or override below)
#   - Prebuilt libvstgui.a for each ABI (built from vstgui/CMakeLists.txt
#     with the same deps; see build/android_x64/Release/libs)
#   - cmake, ninja
#
# Usage:
#   ./build_native.sh            # build both ABIs
#   ./build_native.sh x86_64     # build one ABI
# ------------------------------------------------------------------------------
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP_DIR="$SCRIPT_DIR/app"
JNI_LIBS="$APP_DIR/src/main/jniLibs"

# ------------------------------------------------------------------------------
# Paths
# ------------------------------------------------------------------------------
NDK_ROOT="${NDK_ROOT:-$HOME/android-sdk/android-ndk-r27c}"
VSTGUI4_ROOT="$(cd "$SCRIPT_DIR/../../.." && pwd)"          # .../vstgui4
VSTGUI_ROOT="$SCRIPT_DIR/../../"                            # .../vstgui4/vstgui
EDRUMIN_CMAKE="$VSTGUI4_ROOT/edrumin/CMakeLists.txt"
AF_ROOT="${AF_ROOT:-$HOME/OneDrive/coding/AF}"
DSPI_ROOT="${DSPI_ROOT:-$HOME/OneDrive/coding/DSPI/source}"
SDK_ROOT="${SDK_ROOT:-$HOME/android-sdk}"

# Prebuilt libvstgui.a per ABI (built by the vstgui cmake project)
libvstgui_for_abi () {
    case "$1" in
        x86_64)  echo "$VSTGUI4_ROOT/build/android_x64/Release/libs/libvstgui.a" ;;
        arm64-v8a) echo "$VSTGUI4_ROOT/build/android_arm64/Release/libs/libvstgui.a" ;;
        *) echo "" ;;
    esac
}

TOOLS="$SDK_ROOT/tools"
NINJA="${TOOLS}/ninja"
[ -x "$NINJA" ] || NINJA="$(command -v ninja)"
CMAKE="${CMAKE:-cmake}"

ABI_FILTER="${1:-}"
ABIS=()
if [ -n "$ABI_FILTER" ]; then
    ABIS+=("$ABI_FILTER")
else
    ABIS+=("x86_64" "arm64-v8a")
fi

if [ ! -d "$NDK_ROOT" ]; then
    echo "NDK not found at $NDK_ROOT (set NDK_ROOT)" >&2
    exit 1
fi
TOOLCHAIN="$NDK_ROOT/build/cmake/android.toolchain.cmake"

# ------------------------------------------------------------------------------
for ABI in "${ABIS[@]}"; do
    echo ""
    echo "=================================================================="
    echo " Building $ABI"
    echo "=================================================================="

    VSTGUI_LIB="$(libvstgui_for_abi "$ABI")"
    if [ -z "$VSTGUI_LIB" ] || [ ! -f "$VSTGUI_LIB" ]; then
        echo "libvstgui.a for $ABI not found - build vstgui first:" >&2
        echo "  cmake -S $VSTGUI_ROOT -B $VSTGUI4_ROOT/build/<dir> \\ ..." >&2
        exit 1
    fi
    DEPS="$SDK_ROOT/deps/$ABI"
    if [ ! -d "$DEPS/lib" ]; then
        echo "deps for $ABI not found at $DEPS" >&2
        exit 1
    fi

    # x86_64 host ninja lives in the SDK tools dir
    BUILD_DIR="$VSTGUI4_ROOT/build/android_edrumin_${ABI//-/_}"
    "$CMAKE" -S "$VSTGUI4_ROOT/edrumin" -B "$BUILD_DIR" \
        -G Ninja \
        -DCMAKE_MAKE_PROGRAM="$NINJA" \
        -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
        -DANDROID_ABI="$ABI" \
        -DANDROID_PLATFORM=android-24 \
        -DCMAKE_BUILD_TYPE=Release \
        -DAF_ROOT="$AF_ROOT" \
        -DDSPI_ROOT="$DSPI_ROOT" \
        -DVSTGUI_LIB="$VSTGUI_LIB" \
        -DANDROID_DEPS="$DEPS"

    "$CMAKE" --build "$BUILD_DIR" -j "$(nproc)"

    # Deploy the harness .so into the gradle app
    mkdir -p "$JNI_LIBS/$ABI"
    cp -v "$BUILD_DIR/libedrumin_main.so" "$JNI_LIBS/$ABI/"
    # SDL3 is a shared lib dependency of the harness -> ship it alongside
    cp -v "$DEPS/lib/libSDL3.so" "$JNI_LIBS/$ABI/"
done

echo ""
echo "Native libs deployed. Now build the APK with gradle:"
echo "  cd $SCRIPT_DIR && ./gradlew assembleDebug"