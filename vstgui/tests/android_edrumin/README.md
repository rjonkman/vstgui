# eDRUMin Android harness (Phase A)

SDL3 test app hosting the **real eDRUMin editor UI** (the shared "AF" sources,
same as the desktop VST3 plugin) on Android. No USB/HID device access in
Phase A — the device manager is a no-op stub
(`AF/HID/AF_ANDROID_Device_Manager.h`), so the app renders and reacts to touch
but never talks to hardware.

## Layout

- `app/src/main/cpp/edrumin_main.cpp` — SDL3 harness (window, touch/IME
  injection, dirty-rect rendering). Built by the CMake project below into
  `libedrumin_main.so`.
- `app/src/main/java/com/audiofront/edrumin/EdruminActivity.java` — SDLActivity
  subclass: passes `filesDir` + display density as argv, unpacks fonts.
- `app/src/main/assets/` — `Fonts/` (Arial.ttf ← Liberation Sans, Courier New.ttf
  ← DejaVu Sans Mono — AF requests these family names and AndroidFont resolves
  families by file name) and `preman.png` (3.8 MB, from AF resources).
- Native code is NOT built by gradle. It is built by the CMake project in
  `vstgui4/edrumin/` (see `../../../edrumin/CMakeLists.txt`), which compiles
  the AF editor sources + the harness against the prebuilt `libvstgui.a` and
  the cross-compiled deps in `$HOME/android-sdk/deps/<abi>`.

## Build

```sh
# 1. Native libs (both ABIs, or pass x86_64 / arm64-v8a)
./build_native.sh

# 2. APK
./gradlew assembleDebug
```

`build_native.sh` requires:
- NDK r27c (`$HOME/android-sdk/android-ndk-r27c`, override with `NDK_ROOT`)
- prebuilt `libvstgui.a` per ABI (`vstgui4/build/android_x64/Release/libs`,
  `vstgui4/build/android_arm64/Release/libs`)
- cmake + ninja (uses `$HOME/android-sdk/tools/ninja`)

## Run

```sh
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n com.audiofront.edrumin/.EdruminActivity
adb logcat -s "SDL" "EdruminActivity"
```

## Known Phase A gaps

- No USB: `ANDROID_HID_Device_Manager` is a stub; the UI opens with no devices.
- `preman.png` is 3.8 MB — consider recompressing later.
- Fonts: `CMultiLineTextLabel` rendering on `AndroidFont` still needs
  verification (known blank-render gap in the Android platform layer).