// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#pragma once

#include "../../itouchevent.h"

#if VSTGUI_TOUCH_EVENT_HANDLING

namespace VSTGUI {

//-----------------------------------------------------------------------------
//! @brief A concrete ITouchEvent for the Android platform layer.
//!
//! The host (SDL harness or Kotlin/JNI host) maintains the mapping between
//! native touch identifiers (SDL_FingerID / Android MotionEvent pointer ids)
//! and the ITouchEvent::Touch entries, updates the touched entries' state and
//! location, and passes the event to CFrame::platformOnTouchEvent().
//!
//! This is the Android analog of the iOS UITouchEvent (platform/mac/ios/
//! uitouchevent.h).
//-----------------------------------------------------------------------------
class AndroidTouchEvent final : public ITouchEvent
{
public:
	AndroidTouchEvent () = default;

	double getTimeStamp () const override { return currentTime; }
	/** Access the touch map for updating (same pattern as UITouchEvent). */
	ITouchEvent::TouchMap& getTouchMap () { return touches; }

	double currentTime {0};
};

} // VSTGUI

#endif // VSTGUI_TOUCH_EVENT_HANDLING