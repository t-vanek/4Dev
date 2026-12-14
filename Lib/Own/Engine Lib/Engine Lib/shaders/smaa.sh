// SMAA 1x High for the modern DX12 world. Supply bgfx's combined
// texture/sampler and use explicit LOD in the variable-length searches.
#define SMAA_CUSTOM_SL 1
#define SMAA_PRESET_HIGH 1
#define SMAA_RT_METRICS vec4(u_scene[12].xy,1.0/u_scene[12].xy)
#define SMAATexture2D(tex) BgfxSampler2D tex
#define SMAATexturePass2D(tex) tex
#define SMAASampleLevelZero(tex, coord) texture2DLod(tex,coord,0.0)
#define SMAASampleLevelZeroPoint(tex, coord) texture2DLod(tex,coord,0.0)
#define SMAASampleLevelZeroOffset(tex, coord, offset) texture2DLod(tex,(coord)+vec2(offset)*u_scene[12].xy,0.0)
#define SMAASample(tex, coord) texture2DLod(tex,coord,0.0)
// Luma thresholds operate in display space. Keep the actual blend linear.
#define SMAASamplePoint(tex, coord) sqrt(saturate(texture2DLod(tex,coord,0.0)))
#define SMAASampleOffset(tex, coord, offset) SMAASampleLevelZeroOffset(tex,coord,offset)
#define SMAA_FLATTEN [flatten]
#define SMAA_BRANCH [branch]
#include "../../../../3rdParty/smaa/SMAA.hlsl"
