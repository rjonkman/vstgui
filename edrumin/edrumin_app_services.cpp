// ------------------------------------------------------------------------------
// eDRUMin Android app-services translation unit (Phases A + B).
//
// Mirrors DSPI/source/controller.cpp (the Linux app-services TU) minus
// libusb/ALSA/X11: defines the shared globals the editor expects, wires the
// Android HID/MIDI manager stubs through the standard createHidThread()/
// createMidiThread() startup (AF_App_Common.h), and exposes the C entry
// points used by the SDL harness (see edrumin_editor_api.h).
//
// Phase B additions: app-data paths (filesDir), config read/write, the
// device-manager threads (std::thread based), the hot-plug entry point that
// replaces WM_DEVICECHANGE, and the quit/close flow.
//
// Compile definitions (ANDROID_APP, TRIGGER, DSPT, USE_ADVANCED_HID_MANAGER,
// SCREEN_W/H, WINDOW_HEADER_HEIGHT, MINVER*) come from
// vstgui4/edrumin/CMakeLists.txt - do not redefine them here.
//
// NOTE: ED_Globals.h, AF_Version_Info.h and the *.cpp includes below are
// definition headers - they must appear in exactly ONE translation unit.
// ------------------------------------------------------------------------------

#include <android/log.h>

#include "AF/helpers/AF_DisableWarnings.h"

#include "HID/AF_FirmwareFlags.h"
volatile AF_Firmware_Flags fwf;

//SHOULD PROBABLY BE MOVED TO MEDUF
int volatile curChild = 0;
int volatile globalXtalk = 0;

#include "eDRUMin/trigger.h"
#include "ME/ME.h"
#include "AF/helpers/AF_App_Helpers.h"
#include "AF/helpers/AF_Version_Info.h"
#include "AF/helpers/AF_AppID.h"
#include "AF/helpers/AF_App_Paths.h"
#include "eDRUMin/firmware/ED_Device_Properties.h"

ExpDevMem curDevMem;
volatile ME_UpdateFlags meuf;
AF_UI_Settings uiSettings;
#include "eDRUMin/ED_Globals.h"

// THIS CONTAINS SEND_TO_DSPC (plus sendBeginEdit/sendEndEdit)
#include "eDRUMin/ED_UIDs.h"
#include "AF/controls/AF_UI_Send_To_Device.h"
#include "eDRUMin/helpers/ED_App_Paths.h"
#include "eDRUMin/controls/editor.h"
#include "eDRUMin/helpers/EDC_Helper_Functions.h"
#include "AF/helpers/AF_UniversalTools.h"

//VSTGUI EDITOR
Editor* editor = 0;

#include "AF/helpers/AF_Linux_Teensy_Tools.h"
#include "AF/helpers/AF_Linux_WindowManagement.cpp"

// Portable packet-decode layer (sleepMS + AF_HID_Threading_Common.cpp):
// provides handleHIDPackets(), startCloseProcedure(), packetCallback(), ...
#include "HID/AF_HID_Threading_linux.cpp"
#include "eDRUMin/helpers/ED_DataLogger.h"
#include "eDRUMin/helpers/ED_readWriteConfig.h"

// App services: createHidThread()/createMidiThread() + the midiOwner/hidOwner
// globals. On __ANDROID__ these instantiate ANDROID_HID_Device_Manager /
// ANDROID_MIDI_Device_Manager (Phase A stubs, Phase C fills in JNI) and start
// their std::thread manager loops. Included last, like controller.cpp.
#include "AF/helpers/AF_App_Common.h"

#define EDRUMIN_APP_TAG "EDRUMIN-APP"

// Phase A stub: no Teensy DFU without a device. Phase C will launch the
// firmware updater (AF_HID_Firmware_Updater::updateFirmware) over JNI.
void startFirmwareUpdate(int color, int deviceUsage) {
	fwf.uc = color;
	fwf.lastColor = color;
	fwf.lastUsage = deviceUsage;
	fwf.overRideDeviceUsage = deviceUsage;
}

// ------------------------------------------------------------------------------
// C entry points used by the SDL harness (edrumin_main.cpp) and, in Phase C,
// by the JNI USB layer.
// ------------------------------------------------------------------------------
extern "C" {

/// Root all AF/ED file paths (config, presets, logs, data logger) under the
/// app's private data directory. The harness passes Context.getFilesDir()
/// (argv[1]); must run before the first path is resolved (i.e. before
/// edrumin_create_editor, which reads the config).
void edrumin_set_data_path(const char* path) {
	AF_Paths::setAppDataPath(path);
	__android_log_print(ANDROID_LOG_INFO, EDRUMIN_APP_TAG,
		"app data path: %s", path ? path : "(null)");
}

/// Replacement for the Win32 WM_DEVICECHANGE hot-plug hook: the JNI USB
/// ACTION_USB_DEVICE_ATTACHED/DETACHED receiver calls this (from a Java
/// thread); the HID manager thread picks up the recount flag on its own
/// schedule and rescans. Safe to call before the manager exists.
void hidManagerHotplug() {
	if (HID_Device_Manager::instance) {
		HID_Manager::setRecount();
		__android_log_print(ANDROID_LOG_INFO, EDRUMIN_APP_TAG,
			"hotplug: HID manager recount requested");
	}
}

/// Flush the config file (eDRUMin.cfg) without shutting anything down. The
/// harness calls this when entering the background - Android can kill the
/// process without further warning.
void edrumin_flush_config() {
	writeToConfig();
	__android_log_print(ANDROID_LOG_INFO, EDRUMIN_APP_TAG,
		"config flushed");
}

/// Construct the editor. Mirrors AGainController::createView
/// (DSPI/source/controller.cpp): config first, then the device-manager
/// threads, then the editor itself.
void* edrumin_create_editor() {
	readConfig();
	createHidThread();
	createMidiThread();
	__android_log_print(ANDROID_LOG_INFO, EDRUMIN_APP_TAG,
		"device managers started (hid=%d midi=%d)",
		HID_Device_Manager::isRunning() ? 1 : 0,
		MIDI_Device_Manager::isRunning() ? 1 : 0);

	editor = new Editor(nullptr);

	// Same as AGainController::createView: tell the firmware flags which app
	// this is (device-type filtering in the firmware-update paths).
	fwf.applicationID = kEDRUMIN_ID;

	return editor;
}

void edrumin_set_editor_rect(void* ed, int width, int height) {
	auto* e = static_cast<Editor*> (ed);
	if (e)
		e->setRect(CRect(0, 0, width, height));
}

void edrumin_open_editor(void* ed, void* windowPtr) {
	auto* e = static_cast<Editor*> (ed);
	if (e)
		e->open(windowPtr);
}

void edrumin_resize_editor(void* ed, int width, int height) {
	auto* e = static_cast<Editor*> (ed);
	if (!e)
		return;
	CRect r(0, 0, width, height);
	e->setRect(r);
	e->setFrameRect(r);
}

void edrumin_idle_editor(void* ed) {
	auto* e = static_cast<Editor*> (ed);
	if (e)
		e->idle();
}

VSTGUI::CFrame* edrumin_get_frame(void* ed) {
	auto* e = static_cast<Editor*> (ed);
	return e ? e->getFrame() : nullptr;
}

void edrumin_destroy_editor(void* ed) {
	auto* e = static_cast<Editor*> (ed);
	if (!e)
		return;
	e->close();
	delete e;
	if (editor == e)
		editor = 0;
}

/// Harness-friendly teardown (replaces the Win32 quitApp()): run the
/// hardware shutdown sequence, flush the config, close the log, then destroy
/// the editor. Mirrors controller.cpp viewWillClose -> editorRemoved.
void edrumin_quit_app() {
	__android_log_print(ANDROID_LOG_INFO, EDRUMIN_APP_TAG,
		"quit: initiating shutdown");

	if (editor)
		startCloseProcedure(editor); // disconnect devices, wait for UI-device drain

	writeToConfig();
	HID_Device_Manager::finishShutdown();
	MIDI_Device_Manager::finishShutdown();
	AF_Log::close();

	edrumin_destroy_editor(editor); // null-safe: close() + delete

	__android_log_print(ANDROID_LOG_INFO, EDRUMIN_APP_TAG,
		"quit: shutdown complete");
}

/// Phase C hot-plug / bridge-ready entry point (called from JNI threads):
/// re-arm the MIDI manager sync so it rescans the android.media.midi ports
/// on its own thread. No-op until the manager thread is running -
/// createMidiThread() arms the first sync itself. Plays the same role
/// hidManagerHotplug() plays for the (stubbed) HID transport.
void edrumin_midi_resync() {
	if (MIDI_Device_Manager::isRunning()) {
		ANDROID_MIDI_Device_Manager::resync(500);
		__android_log_print(ANDROID_LOG_INFO, EDRUMIN_APP_TAG,
			"midi: resync armed");
	}
}

// ------------------------------------------------------------------------------
// Phase C: JNI bridge for android.media.midi. The Java side
// (com.audiofront.edrumin.EdruminMidiBridge) owns MidiManager enumeration and
// port lifecycle; the C++ -> Java half of the plumbing lives in
// AF/MIDI/AF_ANDROID_MIDI_Port.h and is driven by ANDROID_MIDI_Device_Manager.
// These are the Java -> C++ entry points.
// ------------------------------------------------------------------------------

/// Called once from EdruminActivity.start() after the native library is
/// loaded: captures the JVM, the bridge object and the method IDs the
/// manager thread calls, then re-arms the first sync (the Java bridge may
/// have come up after the managers started).
JNIEXPORT void JNICALL
Java_com_audiofront_edrumin_EdruminMidiBridge_nativeInit(JNIEnv* env, jclass,
														 jobject bridge) {
	androidMidiJniInit(env, bridge);
	edrumin_midi_resync();
}

/// DeviceReceiver.onSend (MidiOutputPort reader thread): queue the raw bytes
/// for the manager thread to reassemble. msg is only valid for the duration
/// of the Java call, so this copies immediately. Sysex keeps its F0...F7
/// framing as delivered by android.media.midi.
JNIEXPORT void JNICALL
Java_com_audiofront_edrumin_EdruminMidiBridge_nativeOnMidiData(JNIEnv* env,
																jclass,
																jlong handle,
																jbyteArray data,
																jint offset,
																jint length) {
	if (!data || length <= 0 || offset < 0) return;

	jint avail = env->GetArrayLength(data);
	if (offset + length > avail) length = avail - offset;
	if (length <= 0) return;

	// AF sysex messages are <= ~90 bytes on the wire; anything larger is
	// truncated (and logged) rather than crashing.
	uint8_t scratch[256];
	if (length > (jint) sizeof(scratch)) {
		__android_log_print(ANDROID_LOG_WARN, EDRUMIN_APP_TAG,
							"midi: oversized message (%d bytes), truncating",
							(int) length);
		length = (jint) sizeof(scratch);
	}

	env->GetByteArrayRegion(data, offset, length, (jbyte*) scratch);
	androidMidiPushChunk((uint64_t) handle, scratch, (int) length);
}

/// MidiManager device callback / async port-open completion (Java thread):
/// re-arm the manager sync so the rescan happens on its own thread.
JNIEXPORT void JNICALL
Java_com_audiofront_edrumin_EdruminMidiBridge_nativeOnDeviceChanged(JNIEnv*,
																	jclass) {
	edrumin_midi_resync();
}

} // extern "C"