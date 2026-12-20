// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#include "androidframe.h"

#include "../../cframe.h"
#include "../common/generictextedit.h"
#include "../../controls/ctextedit.h"
#include "../iplatformopenglview.h"
#include "../iplatformviewlayer.h"

#include <android/log.h>

//------------------------------------------------------------------------
namespace VSTGUI {

//-----------------------------------------------------------------------------
struct AndroidFrame::Impl
{
	CPoint mousePosition {0, 0};
	CButtonState mouseButtons {};
	Modifiers modifiers {};
	CRect size;
	CRect invalidRect;
	bool hasInvalid {false};
	bool useGenericOptionMenu {true};
	std::unique_ptr<GenericOptionMenuTheme> genericOptionMenuTheme;
};

//-----------------------------------------------------------------------------
AndroidFrame::AndroidFrame (CFrame* frame)
: IPlatformFrame (frame)
, pImpl (std::make_unique<Impl> ())
{
	pImpl->size = frame->getViewSize ();
}

//-----------------------------------------------------------------------------
AndroidFrame::~AndroidFrame () noexcept = default;

//-----------------------------------------------------------------------------
CFrame* AndroidFrame::getFrame () const
{
	return dynamic_cast<CFrame*> (frame);
}

//-----------------------------------------------------------------------------
bool AndroidFrame::getGlobalPosition (CPoint& pos) const
{
	pos = CPoint (0, 0); // the host window position is not known to the library
	return true;
}

//-----------------------------------------------------------------------------
bool AndroidFrame::setSize (const CRect& newSize)
{
	pImpl->size = newSize;
	return true;
}

//-----------------------------------------------------------------------------
bool AndroidFrame::getSize (CRect& size) const
{
	size = pImpl->size;
	return true;
}

//-----------------------------------------------------------------------------
bool AndroidFrame::getCurrentMousePosition (CPoint& mousePosition) const
{
	mousePosition = pImpl->mousePosition;
	return true;
}

//-----------------------------------------------------------------------------
bool AndroidFrame::getCurrentMouseButtons (CButtonState& buttons) const
{
	buttons = pImpl->mouseButtons;
	return true;
}

//-----------------------------------------------------------------------------
bool AndroidFrame::getCurrentModifiers (Modifiers& modifiers) const
{
	modifiers = pImpl->modifiers;
	return true;
}

//-----------------------------------------------------------------------------
bool AndroidFrame::setMouseCursor (CCursorType)
{
	return true; // cursors are a no-op on touch devices
}

//-----------------------------------------------------------------------------
bool AndroidFrame::invalidRect (const CRect& rect)
{
	CRect _rect (rect);
	_rect.makeIntegral ();
	auto& u = pImpl->invalidRect;
	if (!pImpl->hasInvalid)
	u = _rect;
	else
	{
		u.left = std::min (u.left, _rect.left);
		u.top = std::min (u.top, _rect.top);
		u.right = std::max (u.right, _rect.right);
		u.bottom = std::max (u.bottom, _rect.bottom);
	}
	pImpl->hasInvalid = true;
	return true;
}

//-----------------------------------------------------------------------------
bool AndroidFrame::scrollRect (const CRect&, const CPoint&)
{
	return false; // not supported; caller falls back to invalidation
}

//-----------------------------------------------------------------------------
bool AndroidFrame::showTooltip (const CRect&, const char*)
{
	return false; // no tooltips on Android
}

//-----------------------------------------------------------------------------
bool AndroidFrame::hideTooltip ()
{
	return true;
}

//-----------------------------------------------------------------------------
void* AndroidFrame::getPlatformRepresentation () const
{
	return const_cast<AndroidFrame*> (this);
}

//-----------------------------------------------------------------------------
SharedPointer<IPlatformTextEdit>
AndroidFrame::createPlatformTextEdit (IPlatformTextEditCallback* textEdit)
{
	return makeOwned<GenericTextEdit> (textEdit);
}

//-----------------------------------------------------------------------------
SharedPointer<IPlatformOptionMenu> AndroidFrame::createPlatformOptionMenu ()
{
	if (!pImpl->useGenericOptionMenu)
	return nullptr;
	GenericOptionMenuTheme theme;
	if (pImpl->genericOptionMenuTheme)
	theme = *pImpl->genericOptionMenuTheme.get ();
	auto optionMenu = makeOwned<GenericOptionMenu> (
	getFrame (), MouseEventButtonState (MouseButton::Left), theme);
	optionMenu->setListener (this);
	return optionMenu;
}

#if VSTGUI_OPENGL_SUPPORT
//-----------------------------------------------------------------------------
SharedPointer<IPlatformOpenGLView> AndroidFrame::createPlatformOpenGLView ()
{
	return nullptr; // not supported
}
#endif

//-----------------------------------------------------------------------------
SharedPointer<IPlatformViewLayer> AndroidFrame::createPlatformViewLayer (
IPlatformViewLayerDelegate*, IPlatformViewLayer*)
{
	return nullptr; // optional
}

#if VSTGUI_ENABLE_DEPRECATED_METHODS
//-----------------------------------------------------------------------------
DragResult AndroidFrame::doDrag (IDataPackage*, const CPoint&, CBitmap*)
{
	return kDragError;
}
#endif

//-----------------------------------------------------------------------------
bool AndroidFrame::doDrag (const DragDescription&, const SharedPointer<IDragCallback>&)
{
	return false; // drag & drop not supported
}

//-----------------------------------------------------------------------------
PlatformType AndroidFrame::getPlatformType () const
{
	return PlatformType::kAndroidSurface;
}

//-----------------------------------------------------------------------------
void AndroidFrame::onFrameClosed ()
{
	// nothing to tear down; the host drops its SharedPointer<IPlatformFrame>
}

//-----------------------------------------------------------------------------
Optional<UTF8String> AndroidFrame::convertCurrentKeyEventToText ()
{
	// the host delivers text directly as character events (SDL_EVENT_TEXT_INPUT
	// / JNI InputConnection commitText), no conversion needed here
	return {};
}

//-----------------------------------------------------------------------------
bool AndroidFrame::setupGenericOptionMenu (bool use, GenericOptionMenuTheme* theme)
{
	pImpl->useGenericOptionMenu = use;
	if (theme)
	pImpl->genericOptionMenuTheme =
	std::unique_ptr<GenericOptionMenuTheme> (new GenericOptionMenuTheme (*theme));
	else
	pImpl->genericOptionMenuTheme = nullptr;
	return true;
}

//-----------------------------------------------------------------------------
void AndroidFrame::optionMenuPopupStarted () {}

//-----------------------------------------------------------------------------
void AndroidFrame::optionMenuPopupStopped ()
{
	invalidate ();
}

//-----------------------------------------------------------------------------
bool AndroidFrame::hasInvalid () const
{
	return pImpl->hasInvalid;
}

//-----------------------------------------------------------------------------
CRect AndroidFrame::drainInvalidRect ()
{
	auto r = pImpl->invalidRect;
	pImpl->invalidRect = CRect ();
	pImpl->hasInvalid = false;
	return r;
}

//-----------------------------------------------------------------------------
void AndroidFrame::invalidate ()
{
	auto cFrame = getFrame ();
	invalidRect (CRect (0, 0, cFrame->getWidth (), cFrame->getHeight ()));
}

//-----------------------------------------------------------------------------
namespace {

	CButtonState toButtonState (const MouseEventButtonState& b)
	{
		int32_t s = 0;
		if (b.has (MouseButton::Left))
		s |= kLButton;
		if (b.has (MouseButton::Middle))
		s |= kMButton;
		if (b.has (MouseButton::Right))
		s |= kRButton;
		if (b.has (MouseButton::Fourth))
		s |= kButton4;
		if (b.has (MouseButton::Fifth))
		s |= kButton5;
		return CButtonState (s);
	}

} // anon namespace

//-----------------------------------------------------------------------------
void AndroidFrame::postEvent (Event& event)
{
	switch (event.type)
	{
		case EventType::MouseDown:
		{
			auto& e = static_cast<MouseDownEvent&> (event);
			pImpl->mousePosition = e.mousePosition;
			pImpl->mouseButtons =
			  CButtonState (pImpl->mouseButtons () | toButtonState (e.buttonState) ());
			break;
		}
		case EventType::MouseUp:
		{
			auto& e = static_cast<MouseUpEvent&> (event);
			pImpl->mousePosition = e.mousePosition;
			pImpl->mouseButtons =
			  CButtonState (pImpl->mouseButtons () & ~toButtonState (e.buttonState) ());
			break;
		}
		case EventType::MouseMove:
		{
			auto& e = static_cast<MouseMoveEvent&> (event);
			pImpl->mousePosition = e.mousePosition;
			break;
		}
		default:
		break;
	}
	frame->platformOnEvent (event);
}

//-----------------------------------------------------------------------------
void AndroidFrame::postTouchEvent (ITouchEvent& event)
{
	#if VSTGUI_TOUCH_EVENT_HANDLING
	for (const auto& e : event)
		__android_log_print (ANDROID_LOG_INFO, "EDRUMIN-DBG",
			"postTouchEvent: id=%d state=%d loc=(%.1f,%.1f) target=%s taps=%u",
			e.first, static_cast<int> (e.second.state), e.second.location.x,
			e.second.location.y, e.second.target ? "set" : "null",
			e.second.tapCount);
	frame->platformOnTouchEvent (event);
	#endif
}

//-----------------------------------------------------------------------------
bool AndroidFrame::drawTo (CDrawContext* context, const CRect& rect)
{
	return frame->platformDrawRect (context, rect);
}

//-----------------------------------------------------------------------------
void AndroidFrame::setScaleFactor (double scaleFactor)
{
	frame->platformScaleFactorChanged (scaleFactor);
}

//-----------------------------------------------------------------------------
bool AndroidFrame::isFocusTextEdit () const
{
	auto cFrame = getFrame ();
	if (auto focusView = cFrame->getFocusView ())
	return dynamic_cast<CTextEdit*> (focusView) != nullptr;
	return false;
}

//-----------------------------------------------------------------------------
} // VSTGUI
