# VSTGUI Android Hello World

Minimal Android Studio app proving the VSTGUI Android port end to end:
a Java `MainActivity` calls a JNI method that renders a VSTGUI scene
(gradient background, radial "knob", FreeType text) through the **Cairo
backend** into an offscreen bitmap and returns it as a PNG.

This is the Android analog of the iOS standalone test app, and it exercises
the whole platform layer built in Phase 1 of the port:

- `AndroidFactory` (resource path, font resolution, offscreen contexts)
- `Cairo::Context` / `Cairo::Bitmap` / `Cairo::Gradient` (from `platform/linux/`)
- `AndroidFont` (FreeType) + `AndroidString`
- `COffscreenContext` + `CDrawContext`

## Layout

```
android_hello/
├── build.gradle / settings.gradle     Gradle (AGP 9.5.3, Gradle 9.9.4)
├── build_native.sh                    Builds libvstguihello.so for both ABIs
├── app/
│   ├── build.gradle
│   └── src/main/
│       ├── AndroidManifest.xml
│       ├── java/com/steinberg/vstguihello/MainActivity.java
│       ├── res/layout/activity_main.xml
│       ├── assets/Fonts/DejaVuSans.ttf   (bundled font, unpacked to filesDir at runtime)
│       ├── cpp/hello_jni.cpp             JNI bridge → VSTGUI offscreen render
│       └── jniLibs/<abi>/libvstguihello.so  (prebuilt, see below)
```

## Prerequisites (already present on the dev machine)

1. **Android Studio** (snap) + SDK at `~/Android/Sdk`
   (`local.properties` points at it)
2. **NDK r27c** at `~/android-sdk/android-ndk-r27c`
3. **Cross compiled deps** at `~/android-sdk/deps/<abi>` — built with
   `~/android-sdk/build_deps.sh <abi>` (Cairo/FreeType/libpng/pixman)
4. **libvstgui.a per ABI** (built once per ABI, then only on vstgui changes):

   ```sh
   cd <vstgui4>
   # arm64 (device)
   PKG_CONFIG_PATH=~/android-sdk/deps/arm64-v8a/lib/pkgconfig \
   cmake -S vstgui -B build/android_arm64 \
     -DCMAKE_TOOLCHAIN_FILE=~/android-sdk/android-ndk-r27c/build/cmake/android.toolchain.cmake \
     -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 \
     -DCMAKE_BUILD_TYPE=Release -DVSTGUI_STANDALONE=OFF -DVSTGUI_TOOLS=OFF
   cmake --build build/android_arm64 -j

   # x86_64 (emulator) — same command with -DANDROID_ABI=x86_64 -B build/android_x64
   ```

## Building

```sh
# 1. native JNI library (after any vstgui change):
./build_native.sh          # both ABIs, or: ./build_native.sh arm64-v8a

# 2. APK:
./gradlew assembleDebug    # or just press Run in Android Studio
```

The APK lands in `app/build/outputs/apk/debug/app-debug.apk`.

## Running

- **Emulator**: the x86_64 system image (android-37) is installed; start it from
  Device Manager, then Run.
- **Device**: enable USB debugging, plug in an arm64 device, Run.

## How it works

1. `MainActivity.onCreate` unpacks `assets/Fonts/DejaVuSans.ttf` into
   `filesDir/Fonts/` and calls `nativeInit(filesDir)` — the VSTGUI
   `AndroidFactory` resolves fonts from `<resourcePath>/Fonts/<Family>.ttf`.
2. `nativeRenderHello(w, h, density)` creates a `COffscreenContext`, draws the
   scene with plain `CDrawContext` calls, and returns the bitmap as PNG bytes.
3. The PNG is decoded with `BitmapFactory` and shown in an `ImageView`.

## Next steps (per ANDROID_PORT_TODO.md)

- Phase 2: live SDL3/windowed harness instead of PNG round-trips
- Phase 3: touch input + soft keyboard
- `androidresourceinputstream` for direct APK asset loading