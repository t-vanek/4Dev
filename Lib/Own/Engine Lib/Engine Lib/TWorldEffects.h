#pragma once
#include "TShadowVolume.h"

// Optional render-thread bridge. No dependency on bgfx in the game layer.
struct TWorldEffects
{
	virtual bool BeginWorldFX(const D3DXMATRIX& cameraView, const D3DXMATRIX& projection,
		const D3DXVECTOR3& eye,
		const D3DXVECTOR3& sun) = 0;
	virtual void EndDistant() = 0;
	virtual void EndShadowOnly() = 0;
	virtual void SnapshotWater() = 0;
	virtual void FinishWorldFX() = 0;
	// Keep the same targets across live mode switches within one world session.
	virtual void ReleaseTargets() = 0;
	virtual void PrepareUiTexture(CTTexture* texture) = 0;
	bool casters = false, water = false, actorPass = false;
	bool attachmentPass = false, captureActorFrame = false;
	uint64_t visualFrame = 0;
	bool stabilizeLod = true;
	FILE* lodLog = nullptr;
	unsigned lodSerial = 0;
	bool offscreenShadows = false, shadowOnly = false, contactShadows = true;
	TShadowVolume nearShadow;
	bool terrain = false, terrainDetail = false;
	bool exterior = false, distant = false;
	DWORD fogColor = 0;
	float rootY = 0, plantHeight = 0;
};

// Read on the game thread. A frame uses one snapshot of these values.
struct TGraphicsQuality
{
	unsigned shadows, distance, occlusion, water, wind, aa, bloom;
};

struct TGraphicsOptions
{
	enum Profile { Low, Medium, High, Ultra, Custom, Count };
	static constexpr TGraphicsQuality presets[] = {
		// CSM, range, SSAO, water, wind, AA (off/FXAA/SMAA), bloom %
		{0, 32, 0, 0, 1, 0,   0},
		{1, 32, 1, 1, 2, 1,  50},
		{2, 52, 2, 2, 2, 1,  75},
		{3, 76, 3, 2, 2, 1, 100}
	};
	static_assert(sizeof(presets)/sizeof(*presets) == Custom);
	bool modern = false;
	unsigned fps = 0, exposure = 100;
	unsigned profile = Ultra;
	TGraphicsQuality custom = presets[Ultra];

	const TGraphicsQuality& Quality() const
	{
		return profile < Custom ? presets[profile] : custom;
	}

	TGraphicsQuality& Edit()
	{
		if(profile != Custom)
		{
			custom = Quality();
			profile = Custom;
		}
		return custom;
	}
};

// Device creation is a startup operation. Never report a pending change
// as active until bgfx has identified the actual adapter.
struct TGraphicsDevice
{
	unsigned activeDX = 0, selectedDX = 0;
	bool activeCPU = false, selectedCPU = false;
	bool Pending() const { return activeDX != selectedDX || activeCPU != selectedCPU; }
};

inline TGraphicsDevice& GraphicsDevice()
{
	static TGraphicsDevice device;
	return device;
}

inline TGraphicsOptions& GraphicsOptions()
{
	static TGraphicsOptions options;
	return options;
}

inline TWorldEffects*& WorldEffectsBackend()
{
	static thread_local TWorldEffects* current = nullptr;
	return current;
}

inline TWorldEffects* WorldEffects()
{
	return GraphicsOptions().modern ? WorldEffectsBackend() : nullptr;
}
