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
- Shared MIDI layer: `~/OneDrive/coding/AF/MIDI/` — transport-agnostic
  `AF_MIDI_Device_Manager.h` (sync/color/syncID) + WIN/MAC/LNX port backends;
  SysEx codec in `AF/AF/helpers/AF_SysExConversionTools.h`; iOS tunnel reference in
  `AF/AF_Trash/AF_ios_MIDI_manager.{h,cpp}`
- Protocol/packet logic: `~/OneDrive/coding/AF/HID/AF_HID_Threading_Common.cpp`
- Linux reference build: `~/coding/eDRUMin_LNX` (already builds against this workspace)

**Decisions (locked 2026-12-20):**
- Reuse the shared `AF` editor code via a new `ANDROID_APP`-style build define,
  following the existing `IOS` branch pattern in `editor.h` (editor is already
  standalone-friendly: it creates its own `CFrame`, editor.cpp:165).
- **Window model: fixed landscape fullscreen, like the iOS app.** The desktop
  ratio-lock/resizable-popup machinery (`WM_WINDOWPOSCHANGING`, `WM_SIZING`,
  `guiRatio`) is not ported at all — the scene is scaled to fill the screen.
- **USB backend: USB MIDI via `android.media.midi.MidiManager`** *(REVISED
  2026-12-20 after hardware verification — supersedes the JNI/`UsbManager.bulkTransfer`
  plan)*. Verified facts: eDRUMin (`16c0:0465` BLACK / `16c0:0461` BLUE) enumerates
  as TWO interfaces — USB-MIDI Streaming (if 0, EP 0x03 OUT / 0x83 IN) + raw HID
  (if 1) — and the device firmware answers the editor protocol over the MIDI SysEx
  tunnel `F0 00 21 2B <color> … F7` including the sync-request/response discovery
  handshake (`eDRUMin/firmware/ED_Controller_MIDI.h:54`). This is exactly how the
  shipping iOS app connects (`AF_Trash/AF_ios_MIDI_manager.{h,cpp}` shims
  `HID_Manager` onto CoreMIDI). Reuse the shared, transport-agnostic
  `AF/MIDI/AF_MIDI_Device_Manager.h` + `AF_SysExConversionTools.h`; the only new
  code is an Android port backend (`AF_MIDI_In_Port` / `AF_MIDI_Out_Port`) over
  JNI → `MidiManager` — no USB permissions, no interface claims, no bulkTransfer
  threads, hot-plug via device callbacks. Raw-HID JNI is dropped: SELinux blocks
  `/dev/bus/usb` for unprivileged apps anyway, and MIDI deletes the whole
  permission/claim/endpoint problem. **Consequence (accepted): no in-app firmware
  update on Android** — DFU rides the raw-HID/HalfKay path; the desktop app remains
  the update path.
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

## Phase C — USB MIDI bridge (~1 week, medium risk)

Transport revised 2026-12-20: **USB MIDI (SysEx tunnel), not raw HID.** The
discovery/sync/multi-device logic already exists in shared C++ and ships on iOS;
only the Android port backend is new. References: `AF_Trash/AF_ios_MIDI_manager.cpp`
(SysEx tunnel + sync handshake), `AF_LNX_MIDI_Port.h` (ALSA-seq port layer),
`AF_ANDROID_MIDI_Device_Manager.h` (Phase B stub, already instantiated by
`AF_App_Common.h:34`).

- [x] Kotlin/Java JNI MIDI backend (harness app first, then the production
      shell): `MidiManager` enumeration filtered by product name ("eDRUMin" —
      the MIDI API exposes no VID/PID; device color/identity rides in the SysEx
      header byte), `openDevice` → `openPorts` (1 IN + 1 OUT per device),
      input callback → JNI → C++ (`AttachCurrentThread` pattern), send path
      C++ → JNI → `MidiOutputPort.send`. MIDI needs **no runtime permission**
      on Android.
      Done (2026-12-20): `EdruminMidiBridge.java` (Java, harness app) +
      JNI exports in `edrumin/edrumin_app_services.cpp`. API details verified
      against `android-37.0/android.jar` and AOSP sources — note the naming is
      inverted: device→app data arrives on **`MidiOutputPort`** via a
      connected `MidiReceiver.onSend()` (we never call anything on it;
      `MidiSender` has no send()); app→device bytes go out via
      **`MidiInputPort.send()`** (`MidiReceiver.send` chunks through `onSend`
      → file descriptor). `MidiDeviceInfo` exposes no VID/PID — filtered on
      `PROPERTY_PRODUCT` contains "edrumin". Ports are published to C++ as
      flat handle lists (`inCount/inHandle/outCount/outHandle`, handles are
      opaque 64-bit ids); open completions and hot-plug callbacks call
      `nativeOnDeviceChanged()` to re-arm the native sync. Started from
      `EdruminActivity.onCreate` after SDLActivity loads `libedrumin_main.so`.
- [ ] C++ side: `AF_ANDROID_MIDI_Port.{h,cpp}` implementing `AF_MIDI_In_Port` /
      `AF_MIDI_Out_Port` over the JNI bridge (pattern: `AF_LNX_MIDI_Port.h`);
      fill in the `ANDROID_MIDI_Device_Manager` stub bodies (addSources /
      addDestinations / doTaskStuff); point the eDRUMin editor transport at
      `MIDI_Device_Manager` (TRIGGER build) instead of the
      `ANDROID_HID_Device_Manager` stub. The planned `AF_ANDROID_HID_Device.{h,cpp}`
      raw-HID adapter is **no longer needed**.
- [ ] SysEx reassembly: `MidiInputPort.receive()` may split a message across reads —
      keep an F0…F7 state machine before `handleSysEx()` (iOS `handleMIDIPacket`
      is the reference). Completed packets flow into the existing path:
      `AF_HID_Threading_Common.cpp` + `trigger.h` untouched (transport-agnostic via
      `UI_Device_Manager::getPacket`).
- [ ] Hot-plug: `MidiManager` device connect/disconnect callbacks (or
      `ACTION_MIDI_DEVICE_CONNECTED/DISCONNECTED` broadcasts) → JNI → manager
      recount (replaces `WM_DEVICECHANGE`; the `hidManagerHotplug()` entry point
      from Phase B already exists).
- [ ] Latency: ~70-byte SysEx per 64-byte packet is trivial bandwidth; the iOS
      precedent says knob moves feel instant — measure on-device anyway.
- [ ] **On-device validation with real eDRUMin hardware (USB-OTG):**
      enumeration → sync handshake → live view data → control change round-trip →
      config read/write to device → firmware version display. (Two units on the
      dev Linux box already exercise the multi-device color/syncID path.)
      Partial (2026-12-20): **smoke test passed on real hardware** — Samsung
      SM-S9380 (`R5CY11VCG0A`, arm64): app installs, `EdruminActivity` launches,
      `libedrumin_main.so` loads, full editor renders landscape with the
      "Plug in your eDRUMin" overlay, MIDI bridge inits ("android midi: JNI
      bridge ready"), managers started (hid=1 midi=1), zero crashes. Full
      sync/live-data validation still pending: the eDRUMin units live on the
      dev box's USB and the phone needs OTG + the device — do both at once.
- [ ] (Deferred) BLE MIDI: unchanged — not in the first release. If added later,
      the same JNI-adapter shape applies; `AFHID_IOS.h` is the reference.

## Phase D — Firmware update & file features (~1 week)

- [x] ~~`AF_HID_Firmware_Updater` port~~ — **dropped for Android (2026-12-20)**:
      DFU rides the raw-HID/HalfKay path, which the USB-MIDI transport does not
      carry. Firmware updates remain a desktop-app responsibility (note in release
      notes). This removes the "delicate timing-sensitive bootstrap" risk entirely.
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

- **The Android MIDI port backend is the critical path — but it's a port, not a
  spike.** Transport (SysEx tunnel), discovery (sync request/response — handled by
  device firmware, `ED_Controller_MIDI.h:54`) and multi-device (color/syncID)
  logic all exist in shared C++ and ship on iOS today; only the
  `AF_MIDI_In/Out_Port` JNI layer over `MidiManager` is new. Half-day de-risk
  spike: open the eDRUMin's MIDI ports from Kotlin on a real device and complete
  one sync round-trip.
- **The emulator cannot do USB MIDI** (no passthrough) — Phase C validation always
  needs the physical device + OTG cable; schedule hardware time early.
- **The Android MIDI API filters by product name only** (no VID/PID in
  `android.media.midi`) — match on the "eDRUMin" prefix; per-device color/identity
  rides in the SysEx header byte anyway.
- **No in-app firmware update on Android** — accepted trade-off of the MIDI
  transport (desktop remains the update path).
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
- ~~Firmware update over JNI USB~~ — moot: firmware update is out of scope on
  Android with the USB-MIDI transport (see Phase D).

**Estimate: 5–8 weeks** total (A: 1–2, B: 1, C: 1, D: 0.5–1, E: 1–2), assuming one
developer and access to eDRUMin hardware + a USB-OTG test device. *(Revised
2026-12-20: Phase C shrinks — the shared MIDI manager + iOS/Linux precedent replace
the greenfield UsbManager/bulkTransfer bridge; Phase D loses the DFU port.)*