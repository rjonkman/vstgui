#!/bin/bash
#-------------------------------------------------------------------------------
# Builds libmain.so (the SDL3 + VSTGUI standalone harness) for the VSTGUI
# Android standalone test app, and copies libSDL3.so into jniLibs.
#
# Prerequisites (one-time):
#   - NDK r27c at ~/android-sdk/android-ndk-r27c
#   - Cross compiled deps at ~/android-sdk/deps/<abi> (see ~/android-sdk/build_deps.sh)
#   - SDL3 cross compiled at ~/android-sdk/deps/<abi> (see ~/android-sdk/build_sdl.sh)
#   - libvstgui.a built for each ABI:
#       cmake -S <vstgui4>/vstgui -B <vstgui4>/build/android_arm64 \
#         -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
#         -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release \
#         -DVSTGUI_STANDALONE=OFF -DVSTGUI_TOOLS=OFF
#       (with PKG_CONFIG_PATH=~/android-sdk/deps/arm64-v8a/lib/pkgconfig)
#
# Usage: ./build_native.sh [arm64-v8a|x86_64|all]
#-------------------------------------------------------------------------------
set -e

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
VSTGUI4="$DIR/../../.."
NDK="$HOME/android-sdk/android-ndk-r27c"
DEPS="$HOME/android-sdk/deps"
TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64"
ABI="${1:-all}"

build_one ()
{
	local abi=$1 target build_dir
	case $abi in
		arm64-v8a) target=aarch64-linux-android24; build_dir="$VSTGUI4/build/android_arm64" ;;
		x86_64)    target=x86_64-linux-android24;  build_dir="$VSTGUI4/build/android_x64" ;;
		*) echo "unknown abi: $abi"; exit 1 ;;
	esac

	local libvstgui="$build_dir/Release/libs/libvstgui.a"
	if [ ! -f "$libvstgui" ]; then
		echo "ERROR: $libvstgui not found - build vstgui for $abi first (see header)"
		exit 1
	fi

	local inc="$DEPS/$abi/include"
	"$TOOLCHAIN/bin/clang++" --target=$target -std=c++17 -O2 -fPIC -shared -static-libstdc++ \
		"-I$DIR/app/src/main/cpp" \
		"-I$VSTGUI4/vstgui" \
		"-I$inc" "-I$inc/cairo" "-I$inc/pixman-1" "-I$inc/freetype2" "-I$inc/libpng16" \
		"$DIR/app/src/main/cpp/standalone.cpp" \
		"$libvstgui" \
		"$DEPS/$abi/lib/libcairo.a" \
		"$DEPS/$abi/lib/libfreetype.a" \
		"$DEPS/$abi/lib/libpng16.a" \
		"$DEPS/$abi/lib/libpixman-1.a" \
		"-L$DEPS/$abi/lib" -lSDL3 \
		-lz -lm -ldl -llog -landroid \
		-o "$DIR/app/src/main/jniLibs/$abi/libmain.so"

	cp "$DEPS/$abi/lib/libSDL3.so" "$DIR/app/src/main/jniLibs/$abi/"

	echo "built: app/src/main/jniLibs/$abi/libmain.so (+ libSDL3.so)"
}

mkdir -p "$DIR/app/src/main/jniLibs/arm64-v8a" "$DIR/app/src/main/jniLibs/x86_64"

if [ "$ABI" = "all" ]; then
	build_one arm64-v8a
	build_one x86_64
else
	build_one "$ABI"
fi