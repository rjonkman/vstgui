// ------------------------------------------------------------------------------
// C entry points into the eDRUMin editor library (edrumin_app_services.cpp).
//
// The SDL harness (edrumin_main.cpp) uses these to stay free of AF/eDRUMin
// headers: the Editor object is passed around as an opaque void*.
//
// Lifecycle (mirrors the Win32 shell in DSPI/source/expression.cpp and the
// VST3 controller in DSPI/source/controller.cpp):
//   edrumin_set_data_path(filesDir);     // once, before anything else
//   editor = edrumin_create_editor();    // readConfig + manager threads + Editor
//   edrumin_set_editor_rect(editor, logicalW, logicalH);
//   edrumin_open_editor(editor, windowPtr);      // SDL_Window* on Android
//   frame  = edrumin_get_frame(editor);          // borrowed CFrame*
//   ... each frame: edrumin_idle_editor(editor) ...
//   (on background: edrumin_flush_config();)
//   edrumin_quit_app();
//
// Phase C: the JNI USB layer calls hidManagerHotplug() from the
// ACTION_USB_DEVICE_ATTACHED/DETACHED broadcast receiver (the replacement
// for the Win32 WM_DEVICECHANGE hook).
// ------------------------------------------------------------------------------
#ifndef EDRUMIN_EDITOR_API_H
#define EDRUMIN_EDITOR_API_H

namespace VSTGUI
{
class CFrame;
}

extern "C" {

/// Root all AF/ED file paths (config, presets, logs, data logger) under the
/// app's private data directory (Context.getFilesDir()). Call once at startup
/// before edrumin_create_editor().
void edrumin_set_data_path(const char* path);

/// Replacement for the Win32 WM_DEVICECHANGE hot-plug hook: request an HID
/// manager rescan. Called from the JNI USB attach/detach receiver (Phase C).
void hidManagerHotplug();

/// Write the config file (eDRUMin.cfg) without shutting anything down. Safe
/// to call repeatedly; the harness calls it when entering the background.
void edrumin_flush_config();

/// Construct the editor (not opened yet): reads the config, starts the HID
/// and MIDI device-manager threads, then builds the Editor. Returns an
/// opaque Editor*.
void* edrumin_create_editor();

/// Set the logical (frame-point) editor rect before opening.
void edrumin_set_editor_rect(void* editor, int width, int height);

/// Open the editor: creates the CFrame and builds the whole UI.
/// windowPtr is the native window (SDL_Window* on Android); the Android
/// platform layer does not use it for rendering.
void edrumin_open_editor(void* editor, void* windowPtr);

/// Resize after open (fixed-landscape harness: only on surface changes).
void edrumin_resize_editor(void* editor, int width, int height);

/// Pump one idle cycle: HID packets, UI messages, frame->idle().
/// Call once per rendered frame, after AndroidTimer::pump().
void edrumin_idle_editor(void* editor);

/// The editor's CFrame (owned by the editor). Borrowed pointer.
VSTGUI::CFrame* edrumin_get_frame(void* editor);

/// Close + destroy the editor. Call before tearing down the surface.
void edrumin_destroy_editor(void* editor);

/// Full harness-friendly teardown (replaces the Win32 quitApp()): hardware
/// shutdown sequence, config flush, log close, editor destroy. Call before
/// tearing down the surface; safe when no editor was ever created.
void edrumin_quit_app();

} // extern "C"

#endif // EDRUMIN_EDITOR_API_H