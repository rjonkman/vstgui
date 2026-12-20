// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#pragma once

#include "../iplatformframe.h"
#include "../common/genericoptionmenu.h"
#include <vector>

namespace VSTGUI {

//-----------------------------------------------------------------------------
//! @brief Android platform frame
//!
//! Unlike the desktop/X11 or iOS frames, this frame does not own a native
//! window. The window is owned by the host application (the SDL3 harness or
//! the production Kotlin/JNI host), which:
//!
//! - renders the dirty rects reported via drainInvalidRects() (or by polling
//!   invalid()) by calling getFrame ()->platformDrawRect () with a
//!   COffscreenContext / Cairo::Context,
//! - injects native input via postEvent () / postTouchEvent (),
//! - pumps timers via AndroidTimer::pump ().
//-----------------------------------------------------------------------------
class AndroidFrame final : public IPlatformFrame, public IGenericOptionMenuListener
{
public:
	AndroidFrame (CFrame* frame);
	~AndroidFrame () noexcept override;

	//-------------------------------------------------------------------------
	//! @name IPlatformFrame
	//-------------------------------------------------------------------------
	//@{
	bool getGlobalPosition (CPoint& pos) const override;
	bool setSize (const CRect& newSize) override;
	bool getSize (CRect& size) const override;
	bool getCurrentMousePosition (CPoint& mousePosition) const override;
	bool getCurrentMouseButtons (CButtonState& buttons) const override;
	bool getCurrentModifiers (Modifiers& modifiers) const override;
	bool setMouseCursor (CCursorType type) override;
	bool invalidRect (const CRect& rect) override;
	bool scrollRect (const CRect& src, const CPoint& distance) override;
	bool showTooltip (const CRect& rect, const char* utf8Text) override;
	bool hideTooltip () override;
	void* getPlatformRepresentation () const override;
	SharedPointer<IPlatformTextEdit> createPlatformTextEdit (IPlatformTextEditCallback* textEdit) override;
	SharedPointer<IPlatformOptionMenu> createPlatformOptionMenu () override;
#if VSTGUI_OPENGL_SUPPORT
	SharedPointer<IPlatformOpenGLView> createPlatformOpenGLView () override;
#endif
	SharedPointer<IPlatformViewLayer> createPlatformViewLayer (
		IPlatformViewLayerDelegate* drawDelegate, IPlatformViewLayer* parentLayer = nullptr) override;
#if VSTGUI_ENABLE_DEPRECATED_METHODS
	DragResult doDrag (IDataPackage* source, const CPoint& offset, CBitmap* dragBitmap) override;
#endif
	bool doDrag (const DragDescription& dragDescription,
				const SharedPointer<IDragCallback>& callback) override;
	PlatformType getPlatformType () const override;
	void onFrameClosed () override;
	Optional<UTF8String> convertCurrentKeyEventToText () override;
	bool setupGenericOptionMenu (bool use, GenericOptionMenuTheme* theme = nullptr) override;
	//@}

	//-------------------------------------------------------------------------
	//! @name IGenericOptionMenuListener
	//-------------------------------------------------------------------------
	//@{
	void optionMenuPopupStarted () override;
	void optionMenuPopupStopped () override;
	//@}

	//-------------------------------------------------------------------------
	//! @brief Host-facing API
	//-------------------------------------------------------------------------
	CFrame* getFrame () const;

	/** Accumulated invalidated rects have been drained by the host renderer. */
	bool hasInvalid () const;
	/** Get the accumulated invalid rect (union of all invalidRect calls) and reset. */
	CRect drainInvalidRect ();
	/** Redraw the whole frame. */
	void invalidate ();

	/** Inject a (mouse/keyboard/wheel/...) event from the host into the frame. */
	void postEvent (Event& event);
	/** Inject a touch event from the host into the frame. */
	void postTouchEvent (ITouchEvent& event);

	/** Render the given frame-logical rect through the frame's view hierarchy.
	    The host-owned-window pattern: the host renders into its own surface
	    (e.g. a Cairo image surface) and presents it however it likes. */
	bool drawTo (CDrawContext* context, const CRect& rect);

	/** Host informs the frame about its current scale factor (DPI mapping). */
	void setScaleFactor (double scaleFactor);

	/** true while a CTextEdit (platform text edit) has focus -> soft keyboard. */
	bool isFocusTextEdit () const;

private:
	struct Impl;
	std::unique_ptr<Impl> pImpl;
};

//-----------------------------------------------------------------------------
} // VSTGUI