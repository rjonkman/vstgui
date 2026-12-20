// SDL3 harness hosting the REAL eDRUMin editor UI on Android (Phase A).
//
// The eDRUMin editor (the shared "AF" UI, compiled into libedrumin_editor.a
// from the same sources as the desktop VST3 plugin) is created through the
// C entry points in edrumin_editor_api.h and hosted here in an SDL window:
//
//   Editor::open(window)      creates the CFrame + builds the whole UI
//                             (fit-scaled 640x360 design, see editor.cpp
//                             ANDROID_APP branch)
//   SDL touch (finger) events -> AndroidTouchEvent -> AndroidFrame::
//                                 postTouchEvent -> CFrame::platformOnTouchEvent
//   SDL keyboard events        -> KeyboardEvent -> AndroidFrame::postEvent
//   SDL text input (IME)       -> KeyboardEvent (character) -> CTextEdit
//   Editor::idle()             pumped once per frame (HID packets, UI
//                                 messages, frame->idle()) - on desktop this
//                                 is driven by the Win32 timer / VST3 notify()
//   AndroidTimer::pump()       platform timers (cursor blink etc.)
//
// Rendering is driven by the frame's accumulated dirty rects
// (AndroidFrame::drainInvalidRect) presented through a streaming GLES texture.
//
// Entry point: SDLActivity dlopens libedrumin_main.so and calls SDL_main(),
// which drives the SDL3 main-callback API. The activity passes its filesDir
// as argv[1] (VSTGUI resource path with the unpacked Fonts/ directory, and -
// since Phase B - the root for all AF/ED app-data paths: config, presets,
// logs) and DisplayMetrics.density as argv[2].

#define SDL_MAIN_USE_CALLBACKS
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_system.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

#include "lib/platform/platformfactory.h"
#include "lib/platform/android/androidfactory.h"
#include "lib/platform/android/androidframe.h"
#include "lib/platform/android/androidtouchevent.h"
#include "lib/platform/android/androidtimer.h"
#include "lib/platform/linux/cairobitmap.h"
#include "lib/platform/linux/cairocontext.h"
#include "lib/cframe.h"
#include "lib/cfont.h"
#include "lib/events.h"

#include "edrumin_editor_api.h"

// Debug introspection entry points (edrumin_debug.cpp) - Phase A validation.
extern "C" {
void edrumin_debug_dump_views (void* editor);
void edrumin_debug_hit_test (void* editor, float x, float y);
}

#if defined(__ANDROID__)
#include <jni.h>
#include <android/asset_manager_jni.h>
#endif

#if !VSTGUI_TOUCH_EVENT_HANDLING
#error "android_edrumin requires VSTGUI_TOUCH_EVENT_HANDLING"
#endif

using namespace VSTGUI;

namespace {

	//-----------------------------------------------------------------------------
	// Harness
	//-----------------------------------------------------------------------------
	struct Harness
	{
		SDL_Window* window {nullptr};
		SDL_Renderer* renderer {nullptr};
		SDL_Texture* texture {nullptr};

		// persistent VSTGUI render target (cairo image surface wrapped by Cairo::Context)
		SharedPointer<Cairo::Bitmap> bitmap;
		SharedPointer<Cairo::Context> context;
		int pixelWidth {0};
		int pixelHeight {0};
		double scaleFactor {1.0};
		double densityScale {0.0}; // DisplayMetrics.density passed in as argv[2]

		// the eDRUMin editor (owned by the editor library, see edrumin_editor_api.h)
		void* editor {nullptr};
		CFrame* frame {nullptr};               // borrowed: edrumin_get_frame()
		AndroidFrame* androidFrame {nullptr};  // borrowed from frame->getPlatformFrame()

		// touch state: SDL finger ids mapped to ITouchEvent touch ids
		AndroidTouchEvent touchEvent;
		std::map<uint64_t, int32_t> fingerToTouchId;
		int32_t nextTouchId {1};
		uint64_t lastTapUpNS {0};
		CPoint lastTapPos {0, 0};
		uint32_t lastTapCount {0};

		bool imeVisible {false};
		bool fullInvalidate {true};
		bool running {true};
	};

	//-----------------------------------------------------------------------------
	// SDL scancode -> VSTGUI VirtualKey (the subset meaningful for text editing)
	VirtualKey virtualKeyFromScancode (SDL_Scancode scancode)
	{
		switch (scancode)
		{
			case SDL_SCANCODE_LEFT: return VirtualKey::Left;
			case SDL_SCANCODE_RIGHT: return VirtualKey::Right;
			case SDL_SCANCODE_UP: return VirtualKey::Up;
			case SDL_SCANCODE_DOWN: return VirtualKey::Down;
			case SDL_SCANCODE_HOME: return VirtualKey::Home;
			case SDL_SCANCODE_END: return VirtualKey::End;
			case SDL_SCANCODE_PAGEUP: return VirtualKey::PageUp;
			case SDL_SCANCODE_PAGEDOWN: return VirtualKey::PageDown;
			case SDL_SCANCODE_INSERT: return VirtualKey::Insert;
			case SDL_SCANCODE_BACKSPACE: return VirtualKey::Back;
			case SDL_SCANCODE_DELETE: return VirtualKey::Delete;
			case SDL_SCANCODE_RETURN:
			case SDL_SCANCODE_RETURN2:
			case SDL_SCANCODE_KP_ENTER: return VirtualKey::Return;
			case SDL_SCANCODE_ESCAPE: return VirtualKey::Escape;
			case SDL_SCANCODE_TAB: return VirtualKey::Tab;
			case SDL_SCANCODE_SPACE: return VirtualKey::Space;
			default: return VirtualKey::None;
		}
	}

	//-----------------------------------------------------------------------------
	Modifiers modifiersFromKeymod (SDL_Keymod keymod)
	{
		Modifiers mods;
		if (keymod & (SDL_KMOD_LSHIFT | SDL_KMOD_RSHIFT)) mods.add (ModifierKey::Shift);
		if (keymod & (SDL_KMOD_LALT | SDL_KMOD_RALT)) mods.add (ModifierKey::Alt);
		if (keymod & (SDL_KMOD_LCTRL | SDL_KMOD_RCTRL)) mods.add (ModifierKey::Control);
		if (keymod & (SDL_KMOD_LGUI | SDL_KMOD_RGUI)) mods.add (ModifierKey::Super);
		return mods;
	}

	//-----------------------------------------------------------------------------
	// normalized touch coords -> logical frame points
	CPoint touchLocation (const Harness& h, float nx, float ny)
	{
		const double scale = h.densityScale > 0.0 ? h.densityScale : 1.0;
		return CPoint (nx * h.pixelWidth / scale, ny * h.pixelHeight / scale);
	}

	//-----------------------------------------------------------------------------
	void updateIme (Harness& h)
	{
		const bool want = h.androidFrame && h.androidFrame->isFocusTextEdit ();
		if (want == h.imeVisible || !h.window)
			return;
		h.imeVisible = want;
		if (want)
			SDL_StartTextInput (h.window);
		else
			SDL_StopTextInput (h.window);
	}

	//-----------------------------------------------------------------------------
	void handleFingerEvent (Harness& h, const SDL_TouchFingerEvent& e)
	{
		auto& touchMap = h.touchEvent.getTouchMap ();
		const double now = double (SDL_GetTicksNS ()) * 1e-9;
		h.touchEvent.currentTime = now;
		const CPoint location = touchLocation (h, e.x, e.y);
		{
			// Phase A debug: confirm SDL delivers fingers and log the mapped
			// logical position (moves are logged too - taps only, so low volume)
			const char* tn = "?";
			switch (e.type)
			{
				case SDL_EVENT_FINGER_DOWN: tn = "down"; break;
				case SDL_EVENT_FINGER_MOTION: tn = "move"; break;
				case SDL_EVENT_FINGER_UP: tn = "up"; break;
				case SDL_EVENT_FINGER_CANCELED: tn = "cancel"; break;
			}
			SDL_Log ("touch %s at (%.1f, %.1f)", tn, location.x, location.y);
		}

		auto postAndMaybeErase = [&] (bool erase) {
			h.androidFrame->postTouchEvent (h.touchEvent);
			if (erase)
			{
				auto it = h.fingerToTouchId.find (e.fingerID);
				if (it != h.fingerToTouchId.end ())
				{
					touchMap.erase (it->second);
					h.fingerToTouchId.erase (it);
				}
			}
			updateIme (h);
		};

		switch (e.type)
		{
			case SDL_EVENT_FINGER_DOWN:
			{
				// simple tap-count heuristic (double-tap within 400ms / 30pt)
				uint32_t taps = 1;
				if (now * 1e9 - h.lastTapUpNS < 400e6 &&
					std::abs (location.x - h.lastTapPos.x) < 30. &&
					std::abs (location.y - h.lastTapPos.y) < 30.)
					taps = h.lastTapCount + 1;
				h.lastTapCount = taps;

				const int32_t touchId = h.nextTouchId++;
				h.fingerToTouchId.emplace (e.fingerID, touchId);
				ITouchEvent::Touch t;
				t.timeStamp = now;
				t.state = ITouchEvent::kBegan;
				t.location = location;
				t.tapCount = taps;
				t.target = nullptr;
				t.targetIsSingleTouch = false;
				touchMap.emplace (touchId, t);
				postAndMaybeErase (false);
				break;
			}
			case SDL_EVENT_FINGER_MOTION:
			{
				auto it = h.fingerToTouchId.find (e.fingerID);
				if (it == h.fingerToTouchId.end ())
					break;
				auto tit = touchMap.find (it->second);
				if (tit == touchMap.end ())
					break;
				tit->second.location = location;
				tit->second.state = ITouchEvent::kMoved;
				postAndMaybeErase (false);
				break;
			}
			case SDL_EVENT_FINGER_UP:
			{
				auto it = h.fingerToTouchId.find (e.fingerID);
				if (it == h.fingerToTouchId.end ())
					break;
				auto tit = touchMap.find (it->second);
				if (tit == touchMap.end ())
					break;
				tit->second.location = location;
				tit->second.state = ITouchEvent::kEnded;
				h.lastTapUpNS = SDL_GetTicksNS ();
				h.lastTapPos = location;
				postAndMaybeErase (true);
				break;
			}
			case SDL_EVENT_FINGER_CANCELED:
			{
				auto it = h.fingerToTouchId.find (e.fingerID);
				if (it == h.fingerToTouchId.end ())
					break;
				auto tit = touchMap.find (it->second);
				if (tit == touchMap.end ())
					break;
				tit->second.location = location;
				tit->second.state = ITouchEvent::kCanceled;
				postAndMaybeErase (true);
				break;
			}
			default:
				break;
		}
	}

	//-----------------------------------------------------------------------------
	void handleKeyEvent (Harness& h, const SDL_KeyboardEvent& e)
	{
		KeyboardEvent keyEvent (e.type == SDL_EVENT_KEY_DOWN ? EventType::KeyDown
		: EventType::KeyUp);
		keyEvent.virt = virtualKeyFromScancode (e.scancode);
		keyEvent.modifiers = modifiersFromKeymod (e.mod);
		keyEvent.isRepeat = e.repeat;
		// characters arrive separately as SDL_EVENT_TEXT_INPUT
		h.androidFrame->postEvent (keyEvent);
		updateIme (h);
	}

	//-----------------------------------------------------------------------------
	// decode UTF-8 text into char32_t code points and post one KeyboardEvent
	// (character only) per code point - this is what the STB text edit consumes
	void handleTextInput (Harness& h, const char* text)
	{
		if (!text)
			return;
		const auto* p = reinterpret_cast<const uint8_t*> (text);
		while (*p)
		{
			char32_t cp = 0;
			int extra = 0;
			if (*p < 0x80)
				cp = *p++;
			else if ((*p & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80)
			{
				cp = ((*p & 0x1F) << 6) | (p[1] & 0x3F);
				extra = 1;
			}
			else if ((*p & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80)
			{
				cp = ((*p & 0x0F) << 12) | ((*p + 1 & 0x3F) << 6) | (p[2] & 0x3F);
				extra = 2;
			}
			else if ((*p & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 &&
				(p[3] & 0xC0) == 0x80)
			{
				cp = ((*p & 0x07) << 18) | ((*p + 1 & 0x3F) << 12) | ((*p + 2 & 0x3F) << 6) |
					(p[3] & 0x3F);
				extra = 3;
			}
			else
			{
				++p; // invalid byte, skip
				continue;
			}
			p += extra;

			KeyboardEvent keyEvent (EventType::KeyDown);
			keyEvent.character = cp;
			h.androidFrame->postEvent (keyEvent);
		}
	}

	//-----------------------------------------------------------------------------
	// Activate/deactivate the frame. The CFrame::platformOnActivate members are
	// protected; like the X11/iOS frames we go through the
	// IPlatformFrameCallback interface pointer.
	void setFrameActivated (Harness& h, bool state)
	{
		if (!h.frame)
			return;
		IPlatformFrameCallback* callback = h.frame;
		callback->platformOnActivate (state);
		callback->platformOnWindowActivate (state);
	}

	//-----------------------------------------------------------------------------
	// Create the eDRUMin editor at the current logical surface size and open it.
	// Mirrors the Win32 shell (DSPI/source/expression.cpp): setRect -> open.
	void createEditor (Harness& h)
	{
		h.editor = edrumin_create_editor ();
		const int w = static_cast<int> (h.pixelWidth / h.scaleFactor);
		const int ht = static_cast<int> (h.pixelHeight / h.scaleFactor);
		edrumin_set_editor_rect (h.editor, w, ht);
		edrumin_open_editor (h.editor, h.window);
		h.frame = edrumin_get_frame (h.editor);
		h.androidFrame = h.frame
			? dynamic_cast<AndroidFrame*> (h.frame->getPlatformFrame ())
			: nullptr;
		// without activation the frame defers setFocusView(); the SDL surface is
		// effectively always active here
		setFrameActivated (h, true);
		h.fullInvalidate = true;
		SDL_Log ("eDRUMin editor opened: %dx%d logical points (scaler fit %g)", w, ht,
			std::min (w / 640.0, ht / 360.0));
		// Phase A debug: dump the view tree and hit-test a coarse grid so
		// logcat shows what was actually built and where.
		edrumin_debug_dump_views (h.editor);
		for (int gy = 32; gy < ht; gy += 64)
			for (int gx = 32; gx < w; gx += 64)
				edrumin_debug_hit_test (h.editor, static_cast<float> (gx),
										static_cast<float> (gy));
	}

	//-----------------------------------------------------------------------------
	// (Re)create the cairo surface + SDL texture for the current window pixel size.
	bool recreateSurface (Harness& h)
	{
		int w = 0, height = 0;
		if (!h.window || !SDL_GetWindowSizeInPixels (h.window, &w, &height) || w <= 0 || height <= 0)
			return false;

		// density DPI -> frame scale factor (Android density = dpi / 160).
		// The activity passes the real DisplayMetrics.density as argv[2]; fall back
		// to 1.0 when unavailable.
		const double scale = h.densityScale > 0.0 ? h.densityScale : 1.0;

		h.pixelWidth = w;
		h.pixelHeight = height;
		h.scaleFactor = scale;

		h.bitmap = owned (new Cairo::Bitmap (CPoint (w, height)));
		h.bitmap->setScaleFactor (scale);
		h.context = owned (new Cairo::Context (h.bitmap.get ()));
		if (!h.context->valid ())
		{
			h.bitmap = nullptr;
			h.context = nullptr;
			return false;
		}

		if (h.texture)
		{
			SDL_DestroyTexture (h.texture);
			h.texture = nullptr;
		}
		// cairo ARGB32 is premultiplied BGRA in memory == 0xAARRGGBB on little endian
		h.texture = SDL_CreateTexture (h.renderer, SDL_PIXELFORMAT_ARGB8888,
			SDL_TEXTUREACCESS_STREAMING, w, height);
		if (!h.texture)
			return false;

		h.fullInvalidate = true;
		return true;
	}

	//-----------------------------------------------------------------------------
	// Render the frame's dirty region and upload just those pixels.
	void renderFrame (Harness& h)
	{
		if (!h.context || !h.texture || !h.frame || !h.androidFrame)
			return;

		CRect dirty;
		if (h.fullInvalidate)
		{
			dirty = CRect (0, 0, h.pixelWidth / h.scaleFactor, h.pixelHeight / h.scaleFactor);
			h.fullInvalidate = false;
		}
		else
		{
			dirty = h.androidFrame->drainInvalidRect ();
			if (dirty.isEmpty ())
				return;
#ifdef EDRUMIN_RENDER_LOG
			// Very chatty when idle (the transient-scan DSPTScrollingView
			// invalidates ~66 Hz by design); define EDRUMIN_RENDER_LOG to trace.
			SDL_Log ("renderFrame: dirty (%.0f,%.0f %.0fx%.0f)", dirty.left,
				dirty.top, dirty.getWidth (), dirty.getHeight ());
#endif
		}
		dirty.bound (CRect (0, 0, h.pixelWidth / h.scaleFactor, h.pixelHeight / h.scaleFactor));
		if (dirty.isEmpty ())
			return;

		CDrawContext& context = *h.context;
		context.beginDraw ();
		context.setClipRect (dirty);
		h.androidFrame->drawTo (&context, dirty);
		context.endDraw ();
		if (auto cr = static_cast<cairo_t*> (h.context->getCairo ()))
		{
			auto st = cairo_status (cr);
			if (st != CAIRO_STATUS_SUCCESS)
				SDL_Log ("cairo error after draw: %s", cairo_status_to_string (st));
		}

		// upload the dirty rect from the cairo surface into the GLES texture
		auto surface = static_cast<cairo_surface_t*> (h.bitmap->getSurface ());
		if (!surface || cairo_image_surface_get_format (surface) != CAIRO_FORMAT_ARGB32)
			return;
		const uint8_t* pixels = cairo_image_surface_get_data (surface);
		const int pitch = cairo_image_surface_get_stride (surface);
		if (!pixels)
			return;

		// expand to whole device pixels (outward) so no stale edges remain
		const int x1 = std::max (0, static_cast<int> (std::floor (dirty.left * h.scaleFactor)));
		const int y1 = std::max (0, static_cast<int> (std::floor (dirty.top * h.scaleFactor)));
		const int x2 = std::min (h.pixelWidth,
			static_cast<int> (std::ceil (dirty.right * h.scaleFactor)));
		const int y2 = std::min (h.pixelHeight,
			static_cast<int> (std::ceil (dirty.bottom * h.scaleFactor)));
		if (x2 <= x1 || y2 <= y1)
			return;

		SDL_Rect rect {x1, y1, x2 - x1, y2 - y1};
		if (SDL_UpdateTexture (h.texture, &rect, pixels + y1 * pitch + x1 * 4, pitch) == 0)
			SDL_Log ("SDL_UpdateTexture failed: %s", SDL_GetError ());

		const SDL_FRect dst {0, 0, static_cast<float> (h.pixelWidth),
			static_cast<float> (h.pixelHeight)};
		SDL_RenderTexture (h.renderer, h.texture, nullptr, &dst);
		SDL_RenderPresent (h.renderer);
	}

} // namespace

//-----------------------------------------------------------------------------
extern "C" SDL_AppResult SDL_AppInit (void** appstate, int argc, char* argv[])
{
	auto* h = new Harness ();

	// argv[1]: resource path (filesDir with the unpacked Fonts/ directory).
	//         Also roots all AF/ED app-data paths (config, presets, logs) -
	//         see edrumin_set_data_path() below (Phase B).
	// argv[2]: display density (DisplayMetrics.density), e.g. "2.75"
	const char* resourcePath = argc > 1 ? argv[1] : nullptr;
	if (argc > 2)
		h->densityScale = SDL_atof (argv[2]);

	// Phase B: root every AF/ED file path (eDRUMin.cfg, presets, logs, data
	// logger) under the app's private data directory. Must run before the
	// editor library resolves any path (edrumin_create_editor reads config).
	if (resourcePath)
		edrumin_set_data_path (resourcePath);

	initPlatform (nullptr);
	if (auto factory = getPlatformFactory ().asAndroidFactory ())
	{
		if (resourcePath)
			factory->setResourcePath (resourcePath);
		else
			SDL_Log ("no resource path passed - fonts may not resolve");

#if defined(__ANDROID__)
		// Set the AAssetManager so the factory can load resources (preman.png)
		// and fonts directly from the APK assets/ directory.
		if (auto env = static_cast<JNIEnv*> (SDL_GetAndroidJNIEnv ()))
		{
			if (auto activity = static_cast<jobject> (SDL_GetAndroidActivity ()))
			{
				auto activityClass = env->GetObjectClass (activity);
				auto getAssetsMethod = env->GetMethodID (
					activityClass, "getAssets", "()Landroid/content/res/AssetManager;");
				if (getAssetsMethod)
				{
					auto assetManagerObj = env->CallObjectMethod (activity, getAssetsMethod);
					if (auto am = AAssetManager_fromJava (env, assetManagerObj))
					{
						factory->setAssetManager (am);
						SDL_Log ("AAssetManager set - assets/ available for direct loading");
					}
				}
			}
		}
#endif
	}
	// global default fonts (kNormalFont & friends) - required by control
	// constructors (CParamDisplay); same as VSTGUI::init() on desktop
	CFontDesc::init ();

	// touch is handled exclusively through the finger-event -> ITouchEvent
	// path; do not let SDL also synthesize mouse events from touches
	SDL_SetHint (SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	// on Android the on-screen keyboard is not shown automatically by
	// SDL_StartTextInput() unless this hint forces it (AutoShowingScreenKeyboard)
	SDL_SetHint (SDL_HINT_ENABLE_SCREEN_KEYBOARD, "1");

	if (!SDL_Init (SDL_INIT_VIDEO))
	{
		SDL_Log ("SDL_Init failed: %s", SDL_GetError ());
		delete h;
		return SDL_APP_FAILURE;
	}

	h->window = SDL_CreateWindow ("eDRUMin", 0, 0, 0);
	if (!h->window)
	{
		SDL_Log ("SDL_CreateWindow failed: %s", SDL_GetError ());
		delete h;
		return SDL_APP_FAILURE;
	}
	h->renderer = SDL_CreateRenderer (h->window, nullptr); // GLES on Android
	if (!h->renderer)
	{
		SDL_Log ("SDL_CreateRenderer failed: %s", SDL_GetError ());
		delete h;
		return SDL_APP_FAILURE;
	}

	if (!recreateSurface (*h))
	{
		SDL_Log ("recreateSurface failed: %s", SDL_GetError ());
		delete h;
		return SDL_APP_FAILURE;
	}
	createEditor (*h);

	SDL_Log ("eDRUMin Android harness: %dx%d px @ scale %.2f (density %s)", h->pixelWidth,
		h->pixelHeight, h->scaleFactor, argc > 2 ? argv[2] : "n/a");

	*appstate = h;
	return SDL_APP_CONTINUE;
}

//-----------------------------------------------------------------------------
extern "C" SDL_AppResult SDL_AppIterate (void* appstate)
{
	auto* h = static_cast<Harness*> (appstate);

	int w = 0, height = 0;
	if (h->window && SDL_GetWindowSizeInPixels (h->window, &w, &height) &&
		(w != h->pixelWidth || height != h->pixelHeight))
	{
		if (recreateSurface (*h))
		{
			SDL_Log ("surface recreated: %dx%d", w, height);
			// fixed-landscape harness: resizes are rare (rotation is locked),
			// but keep the editor frame in sync with the surface anyway
			edrumin_resize_editor (h->editor, w / h->scaleFactor, height / h->scaleFactor);
		}
	}

	if (h->running)
	{
		AndroidTimer::pump ();         // platform timers (cursor blink etc.)
		edrumin_idle_editor (h->editor); // Editor::idle(): HID packets + UI messages + frame->idle()
		renderFrame (*h);
	}
	return SDL_APP_CONTINUE;
}

//-----------------------------------------------------------------------------
extern "C" SDL_AppResult SDL_AppEvent (void* appstate, SDL_Event* event)
{
	auto* h = static_cast<Harness*> (appstate);

	switch (event->type)
	{
		case SDL_EVENT_QUIT:
		case SDL_EVENT_TERMINATING:
			return SDL_APP_SUCCESS;

		case SDL_EVENT_FINGER_DOWN:
		case SDL_EVENT_FINGER_MOTION:
		case SDL_EVENT_FINGER_UP:
		case SDL_EVENT_FINGER_CANCELED:
			if (h->androidFrame)
				handleFingerEvent (*h, event->tfinger);
			break;

		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
			if (h->androidFrame)
				handleKeyEvent (*h, event->key);
			break;

		case SDL_EVENT_TEXT_INPUT:
			if (h->androidFrame)
				handleTextInput (*h, event->text.text);
			break;

		case SDL_EVENT_DID_ENTER_BACKGROUND:
			h->running = false;
			setFrameActivated (*h, false);
			// Phase B: Android can kill the process without warning once
			// backgrounded - flush the config while we still can.
			edrumin_flush_config ();
			break;

		case SDL_EVENT_DID_ENTER_FOREGROUND:
		case SDL_EVENT_WINDOW_RESTORED:
			// the surface may have been destroyed/recreated while suspended
			h->running = true;
			setFrameActivated (*h, true);
			h->fullInvalidate = true;
			break;

		case SDL_EVENT_LOW_MEMORY:
			h->fullInvalidate = true;
			break;

		default:
			break;
	}
	return SDL_APP_CONTINUE;
}

//-----------------------------------------------------------------------------
extern "C" void SDL_AppQuit (void* appstate, [[maybe_unused]] SDL_AppResult result)
{
	auto* h = static_cast<Harness*> (appstate);
	if (!h)
		return;
	// Phase B: full teardown - hardware shutdown sequence, config flush,
	// log close, editor destroy. Must precede surface teardown.
	edrumin_quit_app ();
	h->editor = nullptr;
	h->frame = nullptr;
	h->androidFrame = nullptr;
	h->context = nullptr;
	h->bitmap = nullptr;
	if (h->texture)
		SDL_DestroyTexture (h->texture);
	if (h->renderer)
		SDL_DestroyRenderer (h->renderer);
	if (h->window)
		SDL_DestroyWindow (h->window);
	delete h;
	CFontDesc::cleanup ();
	exitPlatform ();
}