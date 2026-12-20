// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#pragma once

#include "../iplatformtimer.h"
#include <chrono>
#include <vector>

//------------------------------------------------------------------------
namespace VSTGUI {

//-----------------------------------------------------------------------------
//! @brief Android timer
//!
//! There is no Android run loop inside the library; the host (SDL harness or
//! the Kotlin/JNI host) pumps all registered timers from its main loop by
//! calling AndroidTimer::pump() once per frame. Timers are repeating with a
//! fixed period (same semantics as the X11 run-loop timers).
//!
//! Note: this is single-threaded (main loop) code by design; do not pump or
//! start/stop timers from other threads.
//-----------------------------------------------------------------------------
class AndroidTimer : public IPlatformTimer
{
public:
	AndroidTimer (IPlatformTimerCallback* callback);
	~AndroidTimer () noexcept override;

	bool start (uint32_t fireTime) override;
	bool stop () override;

	/** Pump all running timers (call once per frame from the host main loop). */
	static void pump ();

	bool isRunning () const { return running; }
	uint32_t getFireTime () const { return fireTime; }

private:
	IPlatformTimerCallback* callback = nullptr;
	uint32_t fireTime = 0;
	bool running = false;
	std::chrono::steady_clock::time_point nextFire;
};

//------------------------------------------------------------------------
} // VSTGUI