#pragma once

// Main render thread. A/B mode requires an open capture. The first four seconds
// in the world warm up streaming, then three pairs run with the same camera.
struct TWorldFrame
{
	bool inWorld = false;
	unsigned fixed = 0, dynamic = 0, skinned = 0, packed = 0;
	unsigned cameraHits = 0, samplerHits = 0, directLevels = 0;
	LONGLONG objectTicks = 0;
	LONGLONG terrainCheck = 0, terrainSelection = 0, terrainIndices = 0, terrainTextures = 0;
	LONGLONG game = 0, ui = 0, upload = 0, panelPrepare = 0;
	LONGLONG mapLoad = 0, mapWait = 0, mapVisible = 0;
	unsigned terrainBlocks = 0;
	unsigned poses = 0, missingPoses = 0, palettes = 0, paletteRows = 0, rigidActorDraws = 0;
	unsigned playerDraws = 0, mountedFrames = 0;
	const void* playerInColorPass = nullptr;
};

struct TWorldCapture
{
	TWorldFrame frame;
	bool recording = false, compare = false, optimized = true, smooth = true;
	DWORD start = 0;
	unsigned period = 0;
};

inline TWorldCapture& WorldCapture()
{
	// Worker-thread texture decoding must not read the render thread's A/B switch.
	static thread_local TWorldCapture capture;
	return capture;
}
