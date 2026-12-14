#pragma once
#include <cstdlib>
#include <cstring>

// Opt-in live-world regression. Each transition goes through the same
// command queue as the resolution menu. Never change the saved AA choice.
struct TResizeCheck
{
	static bool Requested()
	{
		static const bool requested = [] {
			const char* mode = std::getenv("TCLIENT_RESIZE_CHECK");
			return mode && !std::strcmp(mode,"1") && std::getenv("TCLIENT_FRAME_CSV") &&
				std::getenv("TCLIENT_BGFX_LOG") && !std::getenv("TCLIENT_AA_BENCH") &&
				!std::getenv("TCLIENT_WORLD_AB");
		}();
		return requested;
	}

	unsigned step = 0, frames = 0, start = 0, since = 0;
	bool advance = false, done = false, layout = false, failed = false;
	unsigned Width(unsigned offset = 0) const { return (step + offset) % 2 ? 1920 : 3440; }
	unsigned Height(unsigned offset = 0) const { return (step + offset) % 2 ? 1080 : 1440; }
	unsigned AA() const { return step == 1 || step == 2 ? 1 : 2; }

	// Arm the next request only after the current size rendered successfully
	// for several seconds. The game consumes it during the next world frame.
	bool Sample(unsigned now, bool foregroundWorld, bool valid)
	{
		if(done || advance) return false;
		if(!foregroundWorld)
		{
			frames = since = 0;
			return false;
		}
		if(!since) since = now;
		if(now - since >= 20000)
		{
			done = failed = true;
			advance = step % 2 != 0;
			return true;
		}
		if(!valid)
		{
			frames = 0;
			return false;
		}
		if(!frames) start = now;
		if(++frames < 30 || now - start < (step ? 3000u : 6000u)) return false;
		done = step == 4;
		advance = !done;
		since = 0;
		return true;
	}
};

inline TResizeCheck& ResizeCheck()
{
	static thread_local TResizeCheck check;
	return check;
}
