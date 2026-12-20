# eDRUMin Control — Android App Port TODO / Plan

Porting the **eDRUMin Control** desktop application (Win32 shell `DSPI/source/expression.cpp`
+ shared `AF/` editor & device code) to Android, on top of the completed VSTGUI
Android platform layer (see `ANDROID_PORT_TODO.md`, Phases 0–4 done).

**Source locations (verified 2026-12-20):**
- VSTGUI fork (Android-ready): `/home/rjonkman/coding/VST_3.7.5/vst3sdk/vstgui4`
  — *this* is the vstgui the Linux (and therefore Android) builds use, not the
  Windows VSTGUI folder.
- App shell (Win32): `~/OneDrive/coding/DSPI/source/expression.cpp`
- Shared editor: `~/OneDrive/coding/AF/eDRUMin/controls/editor.{h,cpp}` (~2700 lines)
- Shared device/HID layer: `~/OneDrive/coding/AF/HID/` (WIN / MAC / LNX / IOS backends)
- Protocol/packet logic: `~/OneDrive/coding/AF/HID/AF_HID_Threading_Common.cpp`
- Linux reference build: `~/coding/eDRUMin_LNX` (already builds against this workspace)

**Decisions (locked 2026-12-20):**
- Reuse the shared `AF` editor code via a new `ANDROID_APP`-style build define,
  following the existing `IOS` branch pattern in `editor.h` (editor is already
  standalone-friendly: it creates its own `CFrame`, editor.cpp:165).
- **Window model: fixed landscape fullscreen, like the iOS app.** The desktop
  ratio-lock/resizable-popup machinery (`WM_WINDOWPOSCHANGING`, `WM_SIZING`,
  `guiRatio`) is not ported at all — the scene is scaled to fill the screen.
- **USB backend: JNI bridge to the Android USB Host API** (Kotlin `UsbManager` +
  `UsbDeviceConnection.bulkTransfer`) implementing a new `ANDROID` backend of the
  existing `HID_Device` / `HID_Device_Manager` interfaces. Do *not* reuse the
  Linux libusb backend on Android — direct `/dev/bus/usb` access is blocked by
  SELinux for unprivileged apps; the permission grant lives in the Java layer.
  NOTE: eDRUMin speaks raw USB HID (vendor interface, interrupt transfers) —
  `UsbDeviceConnection` can claim *any* interface after user permission, so the
  raw-HID protocol is portable as-is. USB-MIDI-class devices (MIDI Expression)
  are additionally supported natively via `android.midi.MidiManager`.
- **USB first; BLE MIDI deferred** to a later release (revisit when hardware
  supports it; `AFHID_IOS.h` is the reference if/when ported).
- **Presentation: keep SDL3** (proven in `tests/android_standalone`). At 640x360
  logical the bottleneck is Cairo software rasterization, not presentation —
  dirty-rect → GLES texture upload is already validated on-device. An
  `ANativeWindow`/`SurfaceView` frame would repeat the same GLES work; revisit
  only if profiling shows presentation overhead.
- Dev harness first: extend `vstgui/tests/android_standalone` (SDL3) to host the
  real `Editor`; production Kotlin shell afterwards (mirrors
  `ANDROID_PORT_TODO.md` Phase 5).
- Config / presets / logs persist under the app's `filesDir` (config code already
  uses plain `std::ifstream/ofstream` — only paths change).
- **eDRUMin Control and MIDI Expression ship as separate apps.** The shared
  `AF` layers still serve both; MEC becomes its own later port (its own
  `Editor` subclass + assets), not part of this plan.

---

## Phase A — Editor UI on device, no hardware (~1–2 weeks)

Goal: the real eDRUMin Control UI renders and is interactive on the emulator,
driven by default/loopback device state, with zero USB code.

- [x] Create a CMake static-lib target (`libedrumin_editor.a` or similar) compiled
      with `ANDROID` + an `ANDROID_APP` define:
      `AF/eDRUMin/controls/*` + needed `AF/AF/controls/*` + `trigger.{h,cpp}` +
      `ME/ME.h` deps, against this workspace's vstgui (`vstgui/lib/CMakeLists.txt`
      ANDROID branch already builds `libvstgui.a`).
      Done via `tests/android_edrumin` (+ `edrumin/edrumin_debug.cpp`); note
      `build_native.sh` links a **prebuilt** `libvstgui.a`, so after touching
      `vstgui/lib/*` rebuild it first: `make vstgui` in `build/android_x64`
      **and** `build/android_arm64`, then `./build_native.sh <abi>`
      (`x86_64` / `arm64-v8a`), then gradle.
- [x] Add the `ANDROID_APP` branch to `editor.h` / `editor.cpp` (pattern: the
      existing `IOS` branch — own `CFrame`, no VST3 hosting, no Win32 frame code).
- [x] Fix compile blockers from Win32 leakage (small, guarded):
      `ED_editor_defines.h:45`, `ED_editor_externs.h:106`, `AF_ED_Scope.h:327/559`
      and any transitive `windows.h` includes; stub Win32-only helpers
      (data logger file paths, `AF_Win32_*` includes) behind the new define.
- [x] Host `Editor` from the SDL3 harness (`tests/android_standalone` or a new
      `tests/android_edrumin`): 640x360 logical size (SCREEN_W/H from
      expression.cpp) × density scale factor; port the `scaler` logic from
      `InitInstance()`.
      Harness runs at 914x411 logical, densityScale ≈ 2.625 on the emulator.
- [ ] Bundle UI assets (fonts already solved; SVG_PATHS.h, images) into
      `assets/`, resolved through `AndroidFactory` asset stream (Phase 4 work).
      SVG rendering verified working (manual-button icon, PageBar SVG buttons).
- [ ] Audit the UI against the known library gap: `CMultiLineTextLabel` renders
      nothing on `AndroidFont` — the editor uses multi-line labels; fix or
      work around before UI sign-off (see Risks).
- [x] **On-device validation (render + touch):** full editor view tree renders
      on the x86_64 emulator (verified 2026-12-20): PageBar/MED_Layout/header/
      overlay all paint at correct positions; touch pipeline proven end-to-end
      (DOWN → `findSingleTouchEventTarget` → `AFSVG_Button` dispatched,
      consumed=1). The "Plug in your eDRUMin" overlay
      (`TrickyMovableTextLabel`, `Editor::showNoConnect()`) correctly covers the
      frame and swallows input while no device is attached — expected Phase A
      state; knob/slider/tab interaction still to validate once a device state
      source exists.
      Fixed along the way: `Cairo::Context` `DrawBlock` applied the clip rect
      *after* setting the CTM and with `CTM = viewTransform × scale` — the
      double-transformed clip made **every view inside a translated container
      invisible** (frame-direct children were unaffected). Now builds
      `CTM = scale × viewTransform` and inverse-transforms the stored (root-
      point-space) clip into user space before `cairo_clip`
      (`vstgui/lib/platform/linux/cairocontext.cpp`).
      Idle CPU note: `DSPTScrollingView` (transient-scan display,
      `ED_Transient_Scan_Controls.cpp`) starts a ~66 Hz scroll timer on first
      draw and never stops — by design (same on desktop), not a port bug.
- [ ] **On-device validation (interaction):** full editor navigable on the
      x86_64 emulator (device-select screen with no device attached → sensible
      empty state; knob/slider/tab interaction via existing SDL touch mapping).

## Phase B — App services layer (~1 week)

Replace the Win32 app-services around the editor (the non-UI half of
`expression.cpp`):

- [x] Paths: `AF_App_Paths` / `ED_App_Paths` → app `filesDir` (passed from the
      harness/Kotlin shell like the font path today); `readConfig()`/`writeConfig()`
      (`ED_readWriteConfig.h`) work unchanged once paths resolve.
      Done: `AF_Paths::setAppDataPath()` (`__ANDROID__` arm in `AF_App_Paths.h`)
      seeds the path cache from argv[1] (`edrumin_set_data_path`); everything
      derives from `getAudiofrontPath()`. `i_copyLogToDesktop()` and
      `ED_DataLogger.h` separators fixed for POSIX; `i_getDesktopPath()` returns
      the app data dir. `intToString()`/`float2String()` FORTIFY fixes
      (declared-size mismatch aborted on bionic). Verified on emulator:
      `files/eDRUMin/eDRUMin.cfg` written/read, no `/.AudioFront` attempts.
- [x] Timers: `AF_Win32_mmTimer` / multimedia timer → `AndroidTimer` (already
      exists in the vstgui layer); verify `startIdleTimer()` semantics (UI refresh
      cadence) under `CTimer` pumping.
      No port needed: `AF_Win32_mmTimer.h` is Win32-TU-only; the 10 ms
      `SetTimer → editor->idle()` is replaced by the harness's per-frame
      `edrumin_idle_editor()` + `AndroidTimer::pump()`. `AF_ElapsedMillis` is
      `std::chrono`; `meuf.idleTimerIsRunning` has no live consumers.
- [x] Threading: `createMidiThread()` / `createHidThread()` → the Linux threading
      variant (`AF_HID_Threading_linux.cpp` + `std::thread`) as the base; audit
      for Win32 handles/critical sections in the common code path.
      Done: `AF_App_Common.h` gained `__ANDROID__` arms selecting
      `ANDROID_HID_Device_Manager` / `ANDROID_MIDI_Device_Manager` (Phase A stubs,
      started paused) before the `__linux__` fallback; `edrumin_create_editor()`
      now mirrors `controller.cpp`: `readConfig()` → `createHidThread()` →
      `createMidiThread()` → editor. Verified: "device managers started
      (hid=1 midi=1)".
- [x] Window-behaviour replacements: **none needed** — fixed landscape fullscreen
      (locked decision); the `WM_WINDOWPOSCHANGING`/`guiRatio` ratio-lock logic is
      simply not ported. `WM_DEVICECHANGE` hot-plug hook → exposed as a C entry
      point `hidManagerHotplug()` for the JNI layer to call (Phase C).
      Done: `hidManagerHotplug()` sets the manager recount flag (null-safe
      before the manager exists); JNI caller lands in Phase C.
- [x] Data logger (`ED_DataLogger.h`) → writes under `filesDir`; verify formats.
      Done: POSIX separator fix (`/ED_DATA.hex`); output roots at the app data
      dir via the single path hook. Format verification pends real-device
      capture (Phase C hardware).
- [x] Quit/close flow: `startCloseProcedure` / `quitApp` → harness-friendly
      teardown (pause thread joins, config flush on background).
      Done: `edrumin_quit_app()` (`startCloseProcedure` → `writeToConfig` →
      HID/MIDI `finishShutdown()` → `AF_Log::close()` → editor destroy) called
      from `SDL_AppQuit`; `edrumin_flush_config()` on
      `SDL_EVENT_DID_ENTER_BACKGROUND`. Activity registers an
      `OnBackInvokedCallback` (API 33+) so back reaches the native shutdown.
      Verified on emulator: background flush writes the cfg; back → quit logs
      complete, process exits, zero crashes.

## Phase C — USB hardware bridge (~2 weeks, highest risk)

- [ ] Kotlin side (in the harness app first, then the production shell):
      - `UsbManager` permission request flow (intent filter for eDRUMin/ME VID/PIDs
        in `device_filter.xml`), interface claim matching the desktop layer's
        expectations (`AF_LNX_HID_Device.h` endpoint layout as reference).
      - Transfer worker threads calling `bulkTransfer()`; results delivered to
        native via JNI (`CallVoidMethod`/`AttachCurrentThread` pattern).
      - `ACTION_USB_DEVICE_ATTACHED/DETACHED` broadcast → JNI → C++
        `HID_Manager::setRecount()` (the `WM_DEVICECHANGE` replacement).
- [ ] C++ side: new `AF_ANDROID_HID_Device.{h,cpp}` + `AF_ANDROID_Device_Manager`
      implementing the existing virtuals (`rawhid_send`, `rawhid_recv`,
      `updateConnectedDevices`, `open`, HalfKay fns) — thin adapter over the JNI
      bridge; `AF_HID_Device_Manager.h` gains an `#elif defined(__ANDROID__)` arm
      (pattern: the LNX/MAC/WIN arms).
- [ ] Packet handling untouched: `AF_HID_Threading_Common.cpp` + `trigger.h`
      protocol code reused as-is (that's the point of the abstraction).
- [ ] Latency: batch JNI crossings (queue N packets per call) — per-packet JNI is
      acceptable for control data but measure; target: knob moves feel instant.
- [ ] **On-device validation with real eDRUMin hardware (USB-OTG):**
      enumeration → live view data → control change round-trip → config
      read/write to device → firmware version display.
- [ ] (Deferred) BLE MIDI: not in the first release (locked decision). If added
      later: Kotlin `BluetoothLeMidi` bridge, same JNI-adapter shape as the USB
      work; `AFHID_IOS.h` is the desktop-reference.

## Phase D — Firmware update & file features (~1 week)

- [ ] `AF_HID_Firmware_Updater` port: the Teensy reboot dance is Win32-only
      (`AF_Win32_Teensy_Tools`) — Android equivalent: close/reopen USB interface
      with delays driven by `AndroidTimer`; validate DFU against a real device.
- [ ] File-based features (kit/recipe save/load, `AF_USB_Flash_Drive` — N/A on
      Android, remove/hide): route through app storage or SAF via a small JNI
      helper; `createFileSelector` stub in `AndroidFactory` may need a real
      implementation if user-visible file picking is required (SAF intent bridge).
- [ ] Version-warning / update-check network paths (if any) — stub or port.

## Phase E — Production shell & release (~1–2 weeks)

Closes `ANDROID_PORT_TODO.md` Phase 5:

- [ ] Kotlin shell app: `MainActivity` + `libedrumin_android.so` via JNI, using
      the proven SDL3 presentation path (locked decision); landscape-locked
      fullscreen immersive mode (`WindowInsetsController`, hide nav/status bars
      like the iOS app).
- [ ] Finish the remaining vstgui library item: IME `jstring → CEntry` commit path
      for `CTextEdit` (needed if the editor has text inputs, e.g. name fields).
- [ ] App polish: manifest, icons, tablet layouts (editor is 640x360 logical —
      scale-to-fill fullscreen per the iOS-app precedent).
- [ ] Perf validation on a real high-DPI device (Cairo software rendering;
      the editor is far denser than the knob test scene — expect to profile
      `DrawBlock`/dirty-rect behaviour with the full editor).
- [ ] CI: NDK build matrix (arm64-v8a + x86_64), emulator smoke test, ABI splits.
- [ ] (Out of scope here) MIDI Expression (MEC): separate app (locked decision);
      its own later port reusing the same `AF` layers — a different `Editor`
      subclass + assets, not a new platform port.

---

## Risks & notes

- **USB/JNI bridge is the critical path.** Everything else is proven technology
  (Linux backend exists, editor has an iOS standalone precedent, vstgui layer is
  done). Start the Phase C enumeration spike early if hardware is available — a
  half-day spike (claim interface + one bulkTransfer from Kotlin) de-risks the
  whole plan.
- **Hidden Win32 dependencies in shared AF code**: `editor.cpp` has scattered
  `_WIN32`/`IOS` guards; expect a few dozen small fixes. Keep them behind the
  new `ANDROID_APP` define so desktop builds don't regress.
- **`CMultiLineTextLabel` gap** (known vstgui issue from Phase 3) will almost
  certainly bite the real editor UI — budget the `AndroidFont` line-break fix.
- **Thread model**: JNI callbacks arrive on Java threads; the desktop HID threads
  use Win32 primitives on Windows but the Linux variant is pthread-based — prefer
  extending the Linux variant rather than the Windows one.
- **Window model differs**: desktop is a freely-resizable ratio-locked popup;
  Android is fixed landscape fullscreen (locked) — this resolves the
  `WM_WINDOWPOSCHANGING`/`WM_SIZING` complexity entirely; `CFrame` + scale
  factor handles the 640x360 → screen mapping.
- **Firmware update over JNI USB** is delicate (timing-sensitive bootstrap
  protocol); the Win32 code can't be trusted as a timing reference — validate
  against real hardware early in Phase D.

**Estimate: 6–9 weeks** total (A: 1–2, B: 1, C: 2, D: 1, E: 1–2), assuming one
developer and access to eDRUMin hardware + a USB-OTG test device.