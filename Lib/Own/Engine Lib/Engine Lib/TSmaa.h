#pragma once
#include <bgfx/bgfx.h>
#include "../../../3rdParty/smaa/AreaTex.h"
#include "../../../3rdParty/smaa/SearchTex.h"

// Owned by the world targets. Recreate on resize and only allocate on demand.
struct TSmaaTargets
{
	bgfx::FrameBufferHandle edges = BGFX_INVALID_HANDLE, weights = BGFX_INVALID_HANDLE;
	bgfx::TextureHandle area = BGFX_INVALID_HANDLE, search = BGFX_INVALID_HANDLE;
	static constexpr uint32_t linear = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;

	void Release()
	{
		for(auto h : {edges,weights}) if(bgfx::isValid(h)) bgfx::destroy(h);
		for(auto h : {area,search}) if(bgfx::isValid(h)) bgfx::destroy(h);
		*this = TSmaaTargets{};
	}

	bool Prepare(uint16_t w, uint16_t h)
	{
		using namespace bgfx;
		if(isValid(weights)) return true;
		if(!isTextureValid(0,false,1,TextureFormat::RG8,BGFX_TEXTURE_RT) ||
			!isTextureValid(0,false,1,TextureFormat::RGBA8,BGFX_TEXTURE_RT) ||
			!isTextureValid(0,false,1,TextureFormat::R8,0)) return false;
		area = createTexture2D(AREATEX_WIDTH,AREATEX_HEIGHT,false,1,TextureFormat::RG8,
			linear,makeRef(areaTexBytes,sizeof(areaTexBytes)));
		search = createTexture2D(SEARCHTEX_WIDTH,SEARCHTEX_HEIGHT,false,1,TextureFormat::R8,
			linear,makeRef(searchTexBytes,sizeof(searchTexBytes)));
		edges = createFrameBuffer(w,h,TextureFormat::RG8,BGFX_TEXTURE_RT | linear);
		weights = createFrameBuffer(w,h,TextureFormat::RGBA8,BGFX_TEXTURE_RT | linear);
		if(isValid(area) && isValid(search) && isValid(edges) && isValid(weights)) return true;
		Release();
		return false;
	}

	template<class Draw>
	void Filter(bgfx::TextureHandle image, const bgfx::UniformHandle* samplers,
		bgfx::ProgramHandle detect, bgfx::ProgramHandle calculate, Draw draw) const
	{
		using namespace bgfx;
		setTexture(0,samplers[0],image,linear | BGFX_SAMPLER_MIN_POINT | BGFX_SAMPLER_MAG_POINT);
		draw(edges,detect,true); // Detection discards pixels without an edge.
		setTexture(0,samplers[0],getTexture(edges),linear);
		setTexture(1,samplers[1],area,linear);
		setTexture(2,samplers[2],search,linear);
		draw(weights,calculate,false);
		setTexture(2,samplers[2],getTexture(weights),linear);
	}
};
