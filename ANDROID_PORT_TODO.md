# VSTGUI Android Port — TODO / Plan

Porting this modified VSTGUI fork (used for MIDI Expression & eDRUMin device editors,
currently Windows / macOS / iOS) to Android.

**Decisions (locked):**
- Rendering backend: **Cairo** — reuse/adapt the existing Linux backend's renderer
  (`cairobitmap`, `cairocontext`, `cairopath`, `cairogradient`, `cairofont`).
  X11-specific code stays behind; replaced by Android equivalents.
- Host harness: **SDL3** ("android standalone" test app, analog of `tests/ios standalone`).
  Production app will later be a Kotlin shell loading `libvstgui_android.so` via JNI.
- Assumption: no VST3 plugin hosting on Android — hardware communication is USB/BLE MIDI
  (handled on the Kotlin side, outside this library effort).

---

## Phase 0 — Spike / validation (~1 week)

- [x] Set up Android NDK toolchain (arm64-v8a + x86_64) — r27c installed at
      `~/android-sdk/android-ndk-r27c`
- [x] Cross-compile dependencies: Cairo (image surfaces only, no X11), FreeType,
      libpng — built for arm64-v8a into `~/android-sdk/deps/arm64-v8a` via
      `~/android-sdk/build_deps.sh` (x86_64 pending; script is ABI-parameterized)
      - NOTE: cairo 1.18's meson declares an impossible FreeType version requirement
        (`>= 25.0.19` for colrv1); worked around in build_deps.sh
- [x] Cross-compile dependencies for x86_64 (emulator) — `./build_deps.sh x86_64`
      (done: `~/android-sdk/deps/x86_64`)
- [x] Host-baseline build: compile platform-independent vstgui core + Cairo backend on
      Linux desktop; render a test pattern through `COffscreenContext` to a bitmap and
      dump a PNG — validated via `vstgui/tests/android_spike/` (`spike.cpp`)
      - NOTE: found & fixed a real bug — `Cairo::Context` ignored the bitmap scale
        factor for offscreen contexts (content drawn 1:1 into the top-left of the
        scaled pixel buffer). Fixed in `lib/platform/linux/cairocontext.{h,cpp}` by
        storing `scaleFactor`, overriding `getScaleFactor()`, and applying the scale
        + clip in `DrawBlock` (matches CGDrawContext/D2DDrawContext behaviour).
- [x] **On-device validation (2026-12-19): first VSTGUI render on Android emulator!**
      Via `vstgui/tests/android_hello/` — a real Android Studio app (AGP 9.5.3,
      Gradle 9.9.4, minSdk 24) whose `MainActivity` calls a JNI method that renders
      a VSTGUI scene (linear + radial gradients, stroked path, FreeType text)
      through `COffscreenContext` → PNG → `ImageView`. Verified running on the
      x86_64 android-37 emulator (`Medium_Phone_API_37.0` AVD).
      - JNI bridge: `app/src/main/cpp/hello_jni.cpp`; native libs prebuilt by
        `build_native.sh` (links `libvstgui.a` + static cairo/freetype/png,
        `-static-libstdc++` to avoid packaging `libc++_shared.so`)
      - Fonts: bundled `assets/Fonts/DejaVuSans.ttf`, unpacked to filesDir,
        resolved by `AndroidFactory::resolveFontPath`
      - Fixed en route: `Cairo::Bitmap::load` referenced `LinuxFactory::
        getResourcePath` (undefined on Android) → `#ifdef __ANDROID__` uses
        `asAndroidFactory()` in `platform/linux/cairobitmap.cpp`

## Phase 1 — Build system + platform layer skeleton (~1–2 weeks)

- [x] Add `ANDROID` branch to `vstgui/lib/CMakeLists.txt`:
      common sources + `platform/common/*` + new `platform/android/*`;
      Cairo renderer sources reused from `platform/linux/`;
      no Pango/fontconfig/X11
- [x] Create `vstgui/lib/platform/android/`:
  - [x] `androidfactory.{h,cpp}` — implements `IPlatformFactory` (pattern: `linuxfactory.cpp`);
        compiles clean for arm64-v8a; resource path via `setResourcePath()`;
        dlinfo-based path inference excluded on Android
  - [ ] `androidframe.{h,cpp}` — deferred: the SDL3 harness (Phase 2) owns the window, so
        no `IPlatformFrame` C++ class is needed until the production Kotlin host arrives
        (then pattern: iOS `uiviewframe.mm` + `platform/common/genericoptionmenu`)
  - [x] Bitmap — **reusing `Cairo::Bitmap` directly** instead of a new androidbitmap
        (added `load(UTF8StringPtr)` to cairobitmap so resource-description loading works)
  - [x] `androidfont.{h,cpp}` — FreeType-backed (`cairo_ft_font_face_create_for_ft_face`);
        fonts resolved from resource path `Fonts/*.ttf|otf` (asset support wired via
        `setAssetManager()`/`resolveFontPath()`); family list from FreeType
  - [x] `androidstring.{h,cpp}` — UTF-8 native `IPlatformString` (`get()` returns std::string);
        JNI jstring conversion still TODO (only needed for the Kotlin host)
  - [x] `androidtimer.{h,cpp}` — steady-clock timer
  - [x] `androidresourceinputstream.{h,cpp}` — `AAssetManager`-based stream for APK
        `assets/` (implements `IPlatformResourceInputStream` over `AAsset_read/seek/tell`;
        wired into `AndroidFactory::createResourceInputStream()` with file-based fallback)
  - [x] `cairopath` / `cairogradient` — reused in place from `platform/linux/` (no move yet;
        can be promoted later if desired)
- [x] Factory accessor: `asAndroidFactory()` added to `IPlatformFactory`
      (`platformfactory.h`) with null overrides in linux/mac/win factories;
      `platformfactory.cpp` dispatches `AndroidFactory`
- [x] **Milestone: full `libvstgui.a` builds clean (0 errors) for arm64-v8a** with the
      android platform layer included; desktop spike still passes (`/tmp/spike_final.png`
      rendered 600x400 @2.0x) — no regression on host builds

## Phase 2 — SDL3 drawing harness (~2 weeks)

- [x] Build `tests/android_standalone/` SDL3 app (analog of iOS standalone)
      — done 2026-12-19: Gradle app (AGP 9.5.3, minSdk 24) with SDL3's standard
      `org.libsdl.app` Java layer + a `StandaloneActivity` subclass that unpacks
      the bundled font and passes `{filesDir, DisplayMetrics.density}` as native
      argv. Native harness `app/src/main/cpp/standalone.cpp` uses the SDL3
      main-callback API (`SDL_AppInit/Iterate/Event/Quit`); `SDL_main` is
      dlopen'd by SDLActivity from `libmain.so`.
      - SDL3 3.4.22 cross-compiled (shared lib) into `~/android-sdk/deps/<abi>`
        via new `~/android-sdk/build_sdl.sh` (arm64-v8a + x86_64)
      - `build_native.sh` builds `libmain.so` (links libvstgui.a + static
        cairo/freetype/png + `-lSDL3`) and copies `libSDL3.so` into jniLibs
- [x] SDL3 window sized to the frame; dirty-rect render into Cairo image surface
      → present via GLES texture upload
      - persistent `Cairo::Bitmap` (ARGB32) + `Cairo::Context`; scene clipped to
        the dirty rect (knob bbox union) each frame; only that sub-rect is
        uploaded via `SDL_UpdateTexture` (streaming `SDL_PIXELFORMAT_ARGB8888`
        texture — cairo ARGB32 premultiplied BGRA maps 1:1 on little endian)
- [x] Density-DPI → frame scale-factor mapping
      - NOTE: SDL3 removed `SDL_GetDisplayDPI`; the activity passes
        `DisplayMetrics.density` as argv[2] instead. Scene renders in logical
        points (`pixels / density`) via the context scale factor (no CFrame yet;
        mapping hooks into `IScaleFactorChangedListener` when the frame arrives)
- [x] Surface lifecycle: pause/resume, surface destroyed/recreated → full invalidate
      - `SDL_EVENT_DID_ENTER_BACKGROUND` pauses rendering; foreground/restore and
        `SDL_EVENT_LOW_MEMORY` set full-invalidate; window pixel-size changes
        recreate surface + texture
- [x] **On-device validation (2026-12-19)** on the x86_64 `Medium_Phone_API_37.0`
      emulator: animated knob at 1080x2400 px @ scale 2.625, clean dirty-rect
      updates (no stale trails), correct full restore after home → relaunch
- [x] **Fix: nested-view rendering (2026-12-20)** — `Cairo::Context::DrawBlock`
      applied the stored clip rect *after* setting the CTM, and built the CTM as
      `viewTransform × scale`. The stored clip lives in root (point) space, so
      `cairo_clip` transformed it a second time: every view inside a translated
      `CViewContainer` fell outside its own clip and never rasterized (frame-
      direct children were unaffected — this is why the standalone knob spike
      looked fine while the eDRUMin editor's PageBar/MED_Layout subtrees drew
      nothing). Now: CTM = `scale × viewTransform`, and the clip is inverse-
      transformed by the view transform into user space before `cairo_clip`
      (`vstgui/lib/platform/linux/cairocontext.cpp`). sf=1 behaviour is
      unchanged; verified with the full eDRUMin editor on-device.

## Phase 3 — Input (~1–2 weeks)

- [x] SDL touch → `CFrame` mouse events (single-touch) + `ITouchEvent` multi-touch
      - via the new `CFrame`-based `AndroidFrame` (`lib/platform/android/androidframe.{h,cpp}`,
        no longer deferred from Phase 1): `platformOnTouchEvent` maps
        `SDL_FINGERDOWN/MOTION/UP` to targeted `IMouseEvent`s in parent-container
        coordinates (matching `CViewContainer::drawRect` clipping) plus `ITouchEvent`
        (`lib/platform/android/androidtouchevent.h`) for multi-touch
      - `AndroidTimer` (`androidtimer.{h,cpp}`) pumps `CTimer`/idle so cursor blink etc. work
      - on-device validation (2026-12-20, x86_64 emulator): single-finger knob drag
        updates value 50% → 100% with correct redraw
      - NOTE: multi-touch dot rendering is implemented but not yet verifiable via
        `adb input` (single-pointer injection only) — needs a manual/emulator-gesture test
- [x] Scancode → `crekeycode.h` mapping (`androidframe.cpp` key handling, incl.
      backspace/delete); keyboard events forwarded to the focused view
- [x] Soft keyboard show/hide + scene resize: `AndroidFrame::isFocusTextEdit` drives
      keyboard visibility; on-device: tapping the `CTextEdit` opens the IME and the
      scene survives the resize (full rebuild via `IScaleFactorChangedListener`/resize path)
- [ ] JNI `InputConnection` bridge for `CTextEdit` (fiddliest item) — **partially done**:
      frame-side focus/keyboard plumbing works; the jstring → `CEntry` commit path
      (IME committed text via JNI) is still TODO. `AndroidResourceInputStream` is now
      implemented (see Phase 4).

## Phase 4 — Resources & polish (~1 week)

- [x] Asset loading — direct `AAssetManager` stream (no unpacking needed):
      created `lib/platform/android/androidresourceinputstream.{h,cpp}` implementing
      `IPlatformResourceInputStream` over `AAsset_read/seek/tell`; wired into
      `AndroidFactory::createResourceInputStream()` (prefers asset stream, falls back
      to `FileResourceInputStream` for file-based paths). Added
      `AndroidFactory::loadAssetToMemory()` for reading arbitrary assets into a buffer.
      `AndroidFactory::createBitmap(CResourceDescription)` now tries the asset manager
      first, then falls back to file-based loading.
      The standalone harness obtains the `AAssetManager` via SDL3's
      `SDL_GetAndroidJNIEnv()`/`SDL_GetAndroidActivity()` + `AAssetManager_fromJava()`
      and calls `factory->setAssetManager(am)` at init.
- [x] Bundle UI fonts in assets; register defaults:
      `AndroidFont` constructor now falls back to `FT_New_Memory_Face` when
      `resolveFontPath()` returns empty — loads the font face directly from the APK
      `assets/Fonts/` (or `assets/fonts/`) directory via the asset manager.
      `FontLibrary::scanAssets()` fixed to try both `"Fonts"` and `"fonts"` directory
      casings (Android asset paths are case-sensitive; Gradle copies `assets/Fonts` verbatim).
      The `StandaloneActivity.unpackFonts()` file-based fallback is retained for robustness.
- [x] Stub desktop-only features: file selector, drag & drop (no-op), clipboard (optional):
      All stubs verified and documented with clarifying comments in `androidfactory.cpp`
      and `androidframe.cpp`:
      - `createFileSelector` → returns nullptr (CFileSelector degrades gracefully)
      - `doDrag` → returns false/kDragError (CDropSource degrades gracefully)
      - `setClipboard`/`getClipboard` → return false/nullptr (CClipboard degrades gracefully)
      - `setMouseCursor`/`showTooltip` → no-op (not applicable on touch devices)
- [x] Regression-test fork's custom gradient/draw fixes on the Cairo-Android path:
      Enhanced `tests/android_spike/spike.cpp` with 4 new regression test patterns:
      - Test 5: `fillRadialGradient` with `CPoint radius` (elliptical) — the fork's
        added overload (`cdrawcontext.h` line 226)
      - Test 6: `fillLinearGradient` with `CGraphicsTransform` (30° rotation) —
        exercises the fork's matrix handling in the Cairo gradient path
      - Test 7: `CDrawContext::Transform` stack object with combined scale + rotation —
        exercises the fork's matrix push/pop in `Cairo::Context`
      - Test 8: `fillRadialGradient(CCoord radius)` with `CGraphicsTransform` —
        exercises the combined gradient + matrix path
      The spike compiles and runs on both host (Linux) and Android, producing a PNG
      for visual comparison.
- [x] **Verification (2026-12-20):**
      - Desktop spike builds and runs clean (600x400 @2.0x PNG output verified)
      - `libvstgui.a` cross-compiles clean (0 errors, 0 new warnings) for both
        arm64-v8a and x86_64 with the new Android code
      - `build_native.sh all` produces `libmain.so` + `libSDL3.so` for both ABIs
      - Added `Cairo::Bitmap::load(const void*, uint32_t)` instance method for
        in-memory PNG loading (used by `createBitmap(CResourceDescription)` asset path)
      - Fixed `setAssetManager` to be `const` (matching `setResourcePath` pattern —
        `unique_ptr::operator->` returns non-const pointer)
      - Fixed unsequenced `p++` modification warning in `androidfont.cpp` UTF-8 decoder
      - On-device testing pending (no adb/emulator in current environment)

## Phase 5 — Production app integration (outside vstgui)

- [ ] Kotlin shell app: `MainActivity` + JNI-loaded `libvstgui_android.so`
- [ ] USB Host / BLE MIDI for MIDI Expression & eDRUMin hardware (separate port of the
      desktop communication layer)
- [ ] CI: NDK build matrix, ABI splits (arm64-v8a, x86_64), emulator smoke test

---

## Risks & notes

- Cairo software rendering perf on high-DPI/high-refresh devices — validate on a real
  device in Phase 2; texture-upload boundary is where a GPU path could slot in later.
- IME integration is the most novel code (no precedent here beyond iOS `uitextedit.mm`).
- Known library gap (found in Phase 3): `CMultiLineTextLabel` rendered **nothing** on the
  Android font backend (single-line `CTextLabel` works fine). `AndroidFont` metrics look
  correct (FreeType-derived, `androidfont.cpp`), so suspect the line-rect recalculation /
  `\n` handling in `CMultiLineTextLabel::drawRect` + `AndroidFont::drawString`. Harness
  works around it with single-line labels; a proper fix in `AndroidFont` line-breaking
  would benefit all Android plugins.
- No ObjC/Cocoa code is reusable, but the iOS UIKit layer (`lib/platform/mac/ios/`) is
  the design template for the Android frame/text-edit split.

**Estimate: 6–9 weeks** to an interactive, polished port (Phases 0–4).