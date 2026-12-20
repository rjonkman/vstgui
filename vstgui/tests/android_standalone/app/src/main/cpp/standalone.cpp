// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

// SDL3 standalone input harness for the VSTGUI Android port (Phase 3).
//
// Builds a real CFrame with interactive views and wires native input through
// the Android platform layer:
//
//   SDL touch (finger) events  -> AndroidTouchEvent -> AndroidFrame::
//                                 postTouchEvent -> CFrame::platformOnTouchEvent
//                                 (synthesizes single-touch mouse events and
//                                 delivers multi-touch to wantsMultiTouchEvents
//                                 views)
//   SDL keyboard events        -> KeyboardEvent -> AndroidFrame::postEvent
//   SDL text input (IME)       -> KeyboardEvent (character) -> CTextEdit
//                                 (soft keyboard shown/hidden via
//                                 SDL_StartTextInput/SDL_StopTextInput)
//   timers (text cursor blink) -> AndroidTimer::pump() from the main loop
//
// Rendering is driven by the frame's accumulated dirty rects
// (AndroidFrame::drainInvalidRect) instead of the Phase-2 hand-rolled scene.
//
// Entry point: SDLActivity dlopen()s this library and calls SDL_main(), which
// drives the SDL3 main-callback API (SDL_AppInit/Iterate/Event/Quit).
// The activity passes its filesDir as argv[1]; that is the VSTGUI resource
// path where the unpacked Fonts/ directory lives, and DisplayMetrics.density
// as argv[2].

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
#include "lib/cviewcontainer.h"
#include "lib/cfont.h"
#include "lib/cgradient.h"
#include "lib/cgraphicspath.h"
#include "lib/controls/ctextedit.h"
#include "lib/events.h"

#if defined(__ANDROID__)
#include <jni.h>
#include <android/asset_manager_jni.h>
#endif

#if !VSTGUI_TOUCH_EVENT_HANDLING
#error "android_standalone requires VSTGUI_TOUCH_EVENT_HANDLING"
#endif

using namespace VSTGUI;

namespace {

	//-----------------------------------------------------------------------------
	// Scene views
	//-----------------------------------------------------------------------------

	//! root container: gradient background + title text
	class SceneView final : public CViewContainer
	{
		public:
		SceneView (const CRect& size, SharedPointer<CGradient> background,
		SharedPointer<CFontDesc> titleFont)
		: CViewContainer (size)
		, background (std::move (background))
		, titleFont (std::move (titleFont))
		{
			setTransparency (false);
		}

		void drawBackgroundRect (CDrawContext* context, const CRect& updateRect) override
		{
			const CRect full (0, 0, getViewSize ().getWidth (), getViewSize ().getHeight ());
			auto path = owned (context->createGraphicsPath ());
			path->addRect (full);
			context->fillLinearGradient (path.get (), *background, CPoint (0, 0),
			CPoint (0, full.getHeight ()));

			context->setFont (titleFont.get ());
			context->setFontColor (MakeCColor (255, 255, 255, 255));
			context->drawString ("VSTGUI Android Input",
			CRect (0, full.getHeight () * 0.04, full.getWidth (),
			full.getHeight () * 0.14),
			kCenterText);

			// NOTE: deliberately NOT calling CViewContainer::drawBackgroundRect -
			// the default (opaque black) background color would paint over the
			// gradient just drawn, since this view is non-transparent.
		}

		private:
		SharedPointer<CGradient> background;
		SharedPointer<CFontDesc> titleFont;
	};

	//-----------------------------------------------------------------------------
	//! draggable knob: validates the synthesized single-touch mouse stream
	class KnobView final : public CView
	{
		public:
		KnobView (const CRect& size, SharedPointer<CFontDesc> valueFont)
		: CView (size)
		, valueFont (std::move (valueFont))
		{
		}

		void draw (CDrawContext* context) override
		{
			// VSTGUI draws views in the parent container's coordinate space: the
			// container clips each child to its getViewSize() and applies no
			// per-child translate, so all geometry must be based on getViewSize().
			const auto& vs = getViewSize ();
			const auto w = vs.getWidth ();
			const auto h = vs.getHeight ();
			const CCoord r = std::min (w, h) * 0.36;
			const CPoint center (vs.left + r + value * (w - 2 * r), vs.top + h * 0.46);

			auto gradient = owned (CGradient::create (
				0.0, 1.0, MakeCColor (255, 210, 60, 255), MakeCColor (200, 30, 30, 255)));
			auto path = owned (context->createGraphicsPath ());
			path->addEllipse (CRect (center.x - r, center.y - r, center.x + r, center.y + r));
			context->fillRadialGradient (path.get (), *gradient, center, r);

			const CCoord rr = r * 1.18;
			auto ring = owned (context->createGraphicsPath ());
			ring->addEllipse (CRect (center.x - rr, center.y - rr, center.x + rr, center.y + rr));
			context->setLineWidth (2.5);
			context->setFrameColor (MakeCColor (255, 255, 255, dragging ? 255 : 130));
			context->drawGraphicsPath (ring.get (), CDrawContext::kPathStroked);

			char buf[32];
			std::snprintf (buf, sizeof (buf), "%d%%", static_cast<int> (value * 100.f + 0.5f));
			context->setFont (valueFont.get ());
			context->setFontColor (MakeCColor (235, 235, 245, 255));
			context->drawString (buf,
				CRect (vs.left, vs.top + h * 0.74, vs.right, vs.bottom), kCenterText);
		}

		void onMouseDownEvent (MouseDownEvent& event) override
		{
			dragging = true;
			updateFrom (event.mousePosition);
			event.consumed = true;
		}

		void onMouseMoveEvent (MouseMoveEvent& event) override
		{
			if (!dragging)
			return;
			updateFrom (event.mousePosition);
			event.consumed = true;
		}

		void onMouseUpEvent (MouseUpEvent& event) override
		{
			dragging = false;
			event.consumed = true;
		}

		void onMouseCancelEvent (MouseCancelEvent&) override { dragging = false; }

		private:
		void updateFrom (const CPoint& p)
		{
			// mouse positions arrive in the parent container's coordinate space
			// (same space as getViewSize()), so offset by the view origin.
			const auto& vs = getViewSize ();
			const auto w = vs.getWidth ();
			const CCoord r = std::min (w, vs.getHeight ()) * 0.36;
			value = std::clamp ((p.x - vs.left - r) / (w - 2 * r), 0.0, 1.0);
			invalid ();
		}

		SharedPointer<CFontDesc> valueFont;
		float value {0.5f};
		bool dragging {false};
	};

	//-----------------------------------------------------------------------------
	//! full-frame overlay showing one dot per active touch (multi-touch path)
	class TouchTraceView final : public CView
	{
		public:
		explicit TouchTraceView (const CRect& size)
		: CView (size)
		{
			// excluded from the synthesized mouse stream; receives the whole
			// ITouchEvent via CViewContainer::onTouchEvent instead
			setMouseEnabled (false);
		}

		bool wantsMultiTouchEvents () const override { return true; }

		void onTouchEvent (ITouchEvent& event) override
		{
			dots.clear ();
			for (const auto& e : event)
			{
				if (e.second.state == ITouchEvent::kEnded ||
				e.second.state == ITouchEvent::kCanceled)
				continue;
				CPoint p (e.second.location);
				frameToLocal (p);
				dots.push_back (p);
			}
			invalid ();
		}

		void draw (CDrawContext* context) override
		{
			if (dots.empty ())
			return;
			context->setFillColor (MakeCColor (110, 220, 130, 150));
			for (const auto& p : dots)
			context->drawEllipse (CRect (p.x - 16, p.y - 16, p.x + 16, p.y + 16), kDrawFilled);
		}

		private:
		std::vector<CPoint> dots;
	};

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

		// the VSTGUI scene
		SharedPointer<CFrame> frame;
		AndroidFrame* androidFrame {nullptr}; // borrowed from frame->getPlatformFrame ()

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
		IPlatformFrameCallback* callback = h.frame.get ();
		callback->platformOnActivate (state);
		callback->platformOnWindowActivate (state);
	}

	//-----------------------------------------------------------------------------
	// (Re)build the CFrame scene for the given logical size.
	void buildScene (Harness& h, CCoord width, CCoord height)
	{
		if (h.frame)
		{
			h.frame->close ();
			h.frame = nullptr;
			h.androidFrame = nullptr;
		}
		h.touchEvent = AndroidTouchEvent {};
		h.fingerToTouchId.clear ();

		const CRect size (0, 0, width, height);
		auto frame = owned (new CFrame (size, nullptr));
		h.frame = frame;

		auto background = owned (CGradient::create (
		0.0, 1.0, MakeCColor (24, 28, 48, 255), MakeCColor (96, 44, 96, 255)));
		auto titleFont = owned (new CFontDesc ("DejaVuSans", width * 0.055, 0));
		auto knobFont = owned (new CFontDesc ("DejaVuSans", width * 0.035, 0));
		auto infoFont = owned (new CFontDesc ("DejaVuSans", width * 0.026, 0));

		auto scene = owned (new SceneView (size, std::move (background), std::move (titleFont)));
		frame->addView (scene.get ());

		// draggable knob in the middle of the frame
		const CCoord knobW = width * 0.5;
		const CCoord knobH = height * 0.22;
		auto knob = owned (new KnobView (
		CRect ((width - knobW) * 0.5, height * 0.32, (width + knobW) * 0.5, height * 0.32 + knobH),
		knobFont));
		scene->addView (knob.get ());

		// text edit near the bottom (soft keyboard / IME test)
		auto textEdit = owned (new CTextEdit (
		CRect (width * 0.1, height * 0.68, width * 0.9, height * 0.68 + height * 0.055), nullptr,
		0, "tap to type"));
		textEdit->setFont (infoFont);
		textEdit->setFontColor (MakeCColor (255, 255, 255, 255));
		// CParamDisplay defaults to an opaque black back color; theme it so
		// the edit reads as an input field instead of a black rectangle.
		textEdit->setBackColor (MakeCColor (32, 27, 54, 255));
		textEdit->setFrameColor (MakeCColor (150, 130, 190, 255));
		scene->addView (textEdit.get ());

		// hint lines: the Android font backend draws via cairo_show_text (no line
		// breaking) and CMultiLineTextLabel does not render on it, so lay the
		// three hint lines out as separate single-line labels.
		const char* hints[] = {
			"drag the knob - one finger",
			"second finger shows multi-touch dots",
			"the text box opens the soft keyboard"};
		const CCoord hintTop = height * 0.78;
		const CCoord hintH = height * 0.05;
		for (int i = 0; i < 3; ++i)
		{
			auto hint = owned (new CTextLabel (
				CRect (width * 0.05, hintTop + i * hintH, width * 0.95, hintTop + (i + 1) * hintH),
				hints[i]));
			hint->setFont (infoFont);
			hint->setFontColor (MakeCColor (210, 210, 225, 255));
			hint->setTransparency (true);
			hint->setMouseEnabled (false);
			scene->addView (hint.get ());
		}

		// full-frame multi-touch overlay (last child = topmost)
		auto trace = owned (new TouchTraceView (size));
		scene->addView (trace.get ());

		frame->open (h.window, PlatformType::kAndroidSurface, nullptr);
		h.androidFrame = dynamic_cast<AndroidFrame*> (frame->getPlatformFrame ());
		// without activation the frame defers setFocusView() (CTextEdit could
		// never take focus); the SDL surface is effectively always active here
		setFrameActivated (h, true);
		h.fullInvalidate = true;
		SDL_Log ("scene rebuilt: %gx%g logical points", width, height);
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

	// argv[1]: resource path (filesDir with the unpacked Fonts/ directory)
	// argv[2]: display density (DisplayMetrics.density), e.g. "2.75"
	const char* resourcePath = argc > 1 ? argv[1] : nullptr;
	if (argc > 2)
	h->densityScale = SDL_atof (argv[2]);

	initPlatform (nullptr);
	if (auto factory = getPlatformFactory ().asAndroidFactory ())
	{
		if (resourcePath)
			factory->setResourcePath (resourcePath);
		else
			SDL_Log ("no resource path passed - fonts may not resolve");

#if defined(__ANDROID__)
		// Set the AAssetManager so the factory can load resources and fonts
		// directly from the APK assets/ directory (no unpacking needed).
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

	h->window = SDL_CreateWindow ("VSTGUI Standalone", 0, 0, 0);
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
	buildScene (*h, h->pixelWidth / h->scaleFactor, h->pixelHeight / h->scaleFactor);

	SDL_Log ("VSTGUI standalone input: %dx%d px @ scale %.2f (density %s)", h->pixelWidth,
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
			buildScene (*h, w / h->scaleFactor, height / h->scaleFactor);
		}
	}

	if (h->running)
	{
		AndroidTimer::pump (); // text cursor blink & other platform timers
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
	h->frame = nullptr;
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

