#pragma once
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

// Only the dedicated DX12 capture opts in. Do not write to the saved graphics
// profile, move the player, or feed the camera offset back into movement.
struct TAaBenchmark
{
	static bool Requested()
	{
		static const bool requested = [] {
			const char* mode = std::getenv("TCLIENT_AA_BENCH");
			return mode && (!std::strcmp(mode,"orbit") || !std::strcmp(mode,"orbit1080")) && std::getenv("TCLIENT_FRAME_CSV") &&
				std::getenv("TCLIENT_FX_LOG") && !std::getenv("TCLIENT_WORLD_AB");
		}();
		return requested;
	}

	static bool FullHD()
	{
		static const bool fullHD = Requested() && !std::strcmp(std::getenv("TCLIENT_AA_BENCH"),"orbit1080");
		return fullHD;
	}

	using Clock = std::chrono::steady_clock;
	Clock::time_point start{};
	unsigned run = FullHD() ? 7 : 1, attempt = 0, actual = 0, map = 0;
	int us = 0;
	float x = 0, z = 0, turn = 0;
	unsigned pitch = 0, yaw = 0;
	float zoom = 0;
	bool running = false;
	static constexpr int duration = 60000000;
	unsigned Mode() const { return (run & 1) ? 1 : 2; }

	// Each resolution starts with a full warm orbit. Also isolate switches
	// and delayed GPU results with five seconds of pre-roll on each repeat.
	void Begin(unsigned mapId, float posX, float posZ, unsigned dir, unsigned tilt, float distance)
	{
		turn = 0;
		if(run > (FullHD() ? 12u : 6u)) return;
		if(running && (map != mapId || std::abs(posX-x) > 0.02f || std::abs(posZ-z) > 0.02f ||
			dir != yaw || tilt != pitch || distance != zoom))
			running = false;
		const auto now = Clock::now();
		if(!running)
		{
			++attempt;
			start = now;
			map = mapId; x = posX; z = posZ; yaw = dir; pitch = tilt; zoom = distance;
			running = true;
		}
		us = int(std::chrono::duration_cast<std::chrono::microseconds>(now-start).count()) -
			(run == 1 || run == 7 ? 20000000 : 5000000);
		turn = float(us % 20000000) / 20000000.0f;
	}

	unsigned Resolve(unsigned aa)
	{
		if(!running) return aa;
		return us < -10000000 ? 2 : Mode();
	}

	// Called once per submitted frame, including login/background frames.
	void End(bool valid)
	{
		actual = 0;
		if(!valid) running = false;
		if(running && us >= duration)
		{
			running = false;
			++run;
		}
	}
};

inline TAaBenchmark& AaBenchmark()
{
	static thread_local TAaBenchmark benchmark;
	return benchmark;
}
