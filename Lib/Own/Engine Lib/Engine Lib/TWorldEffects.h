#pragma once

// Optional render-thread bridge. No dependency on bgfx in the game layer.
struct TWorldEffects
{
	virtual bool BeginWorldFX(const D3DXMATRIX& cameraView, const D3DXMATRIX& projection,
		const D3DXVECTOR3& eye,
		const D3DXVECTOR3& sun) = 0;
	virtual void EndDistant() = 0;
	virtual void SnapshotWater() = 0;
	virtual void FinishWorldFX() = 0;
	virtual void PrepareUiTexture(CTTexture* texture) = 0;
	bool casters = false, water = false, actorPass = false;
	bool exterior = false, distant = false;
	DWORD fogColor = 0;
	float rootY = 0, plantHeight = 0;
};

inline TWorldEffects*& WorldEffects()
{
	static thread_local TWorldEffects* current = nullptr;
	return current;
}
