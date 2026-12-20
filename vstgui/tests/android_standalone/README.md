# VSTGUI Android Standalone (SDL3 harness) — Phase 2 test app

Analog of `tests/ios standalone` for Android: an SDL3 app that renders an
animated VSTGUI scene through the Cairo backend and presents it on a real
window via a streaming GLES texture.

## What it validates

- **SDL3 window** owned by the harness (no `IPlatformFrame` needed yet)
- **Dirty-rect rendering**: only the moving knob's bounding box is re-rendered
  into the persistent Cairo ARGB32 image surface each frame, and only those
  pixels are uploaded to the GLES texture (`SDL_UpdateTexture` with a sub-rect)
- **Density → scale factor mapping**: the activity passes
  `DisplayMetrics.density` as `argv[2]`; the harness renders in logical points
  (`pixels / density`) through `Cairo::Context`'s scale factor
- **Surface lifecycle**: window resize recreates the surface + texture;
  background/foreground transitions and low-memory events trigger a full
  invalidate; rendering is paused while in the background

## Layout

- `app/src/main/cpp/standalone.cpp` — the harness (SDL3 main-callback API:
  `SDL_AppInit/Iterate/Event/Quit`; entry `SDL_main` is dlopen'd by SDLActivity)
- `app/src/main/java/.../StandaloneActivity.java` — SDLActivity subclass;
  unpacks `assets/Fonts/DejaVuSans.ttf` to filesDir and passes
  `{filesDir, density}` as native argv
- `app/src/main/java/org/libsdl/app/` — SDL3's standard Android Java layer
  (from the SDL3 release, unmodified)

## Build

One-time prerequisites (see `~/android-sdk/build_deps.sh` and
`~/android-sdk/build_sdl.sh`): NDK r27c, cairo/freetype/png per ABI, SDL3 per
ABI, and `libvstgui.a` per ABI (see `build_native.sh` header for the cmake
invocation).

```sh
./build_native.sh all        # builds libmain.so + copies libSDL3.so into jniLibs
JAVA_HOME=<jdk17> ./gradlew assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n com.steinberg.vstguistandalone/.StandaloneActivity
```

Verified 2026-12-19 on the x86_64 `Medium_Phone_API_37.0` emulator: animated
knob at 1080x2400 px @ scale 2.625, clean dirty-rect updates, correct
recovery after background/foreground cycling.

## Notes / limitations

- SDL3 (3.4.x) removed `SDL_GetDisplayDPI`, so the density comes from Java
  (`getArguments()`), not from SDL.
- Cairo ARGB32 (premultiplied BGRA in memory) maps directly onto
  `SDL_PIXELFORMAT_ARGB8888` on little-endian; the scene is fully opaque so
  premultiplication is a non-issue.
- No input handling yet — that's Phase 3.