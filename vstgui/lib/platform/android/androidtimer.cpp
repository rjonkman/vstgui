// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

#include "androidtimer.h"

//------------------------------------------------------------------------
namespace VSTGUI {
namespace {

std::vector<AndroidTimer*>& runningTimers ()
{
	static std::vector<AndroidTimer*> timers;
	return timers;
}

} //anon namespace

//------------------------------------------------------------------------
AndroidTimer::AndroidTimer (IPlatformTimerCallback* _callback) : callback (_callback) {}

//------------------------------------------------------------------------
AndroidTimer::~AndroidTimer () noexcept
{
	stop ();
}

//------------------------------------------------------------------------
bool AndroidTimer::start (uint32_t _fireTime)
{
	if (running)
		stop ();
	fireTime = _fireTime;
	nextFire = std::chrono::steady_clock::now () + std::chrono::milliseconds (fireTime);
	runningTimers ().push_back (this);
	running = true;
	return true;
}

//------------------------------------------------------------------------
bool AndroidTimer::stop ()
{
	if (!running)
		return false;
	running = false;
	auto& timers = runningTimers ();
	for (auto it = timers.begin (); it != timers.end (); ++it)
	{
		if (*it == this)
		{
			timers.erase (it);
			break;
		}
	}
	return true;
}

//------------------------------------------------------------------------
void AndroidTimer::pump ()
{
	auto now = std::chrono::steady_clock::now ();
	// iterate over a snapshot: a timer callback may stop/start other timers
	// (or even itself), which mutates the registry mid-iteration.
	auto timers = runningTimers ();
	for (auto* timer : timers)
	{
		if (!timer->running || timer->nextFire > now)
			continue;
		timer->nextFire = now + std::chrono::milliseconds (timer->fireTime);
		if (timer->callback)
			timer->callback->fire ();
	}
}

//------------------------------------------------------------------------
} // VSTGUI