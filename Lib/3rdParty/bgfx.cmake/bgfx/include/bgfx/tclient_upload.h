#pragma once
#include <stdint.h>

// 4Dev uses single-threaded bgfx. Diagnostics and the A/B switch belong
// to the thread calling frame(), never a resource loading worker.
namespace bgfx
{
	// Reset is executed by the next frame on the same thread (single-threaded bgfx).
	// Unlike upload counters this result survives the end of the submission.
	inline int32_t& tclientResizeResult()
	{
		static thread_local int32_t result = 0;
		return result;
	}

	struct TClientUploads
	{
		bool enabled = true, smooth = true, trace = false;
		uint32_t bufferCopies = 0, pooledBuffers = 0, textureCreates = 0;
		uint32_t bufferCreates = 0, maxBufferBytes = 0, releasedResources = 0;
		int64_t bufferCreation = 0;
		int64_t flipWait = 0, reuseWait = 0;
		uint32_t fenceWaits = 0, fenceDeferred = 0, submissions = 0, gpuFrame = 0, gpuUs = 0;
		int64_t fenceWait = 0, present = 0, latency = 0, releases = 0;
		int64_t textures = 0, copies = 0, buffers = 0, pipeline = 0, queue = 0;
		uint32_t pooled = 0, dedicated = 0, pages = 0, reused = 0, terrainRects = 0;
		uint64_t bytes = 0;
	};

	inline TClientUploads& tclientUploads()
	{
		static thread_local TClientUploads state;
		return state;
	}
}
