// The bgfx backend of the render layer (Settings/Renderer=BGFX in config.ini).
//
// It emulates the Direct3D 9 fixed-function pipeline the engine draws with:
// the D3D9 state is recorded as the engine sets it, and each draw call turns
// it into a bgfx state, sampler flags and the uniforms of the emulation
// shaders (shaders/ffp_vs.sc, ffp_fs.sc, compiled into TRenderShaders.h).
//
// Resources keep their data in memory, like D3D9's managed pool, and are
// uploaded when a draw call uses them after a change. bgfx is only called from
// the thread that draws: the loader thread fills resources in memory, and
// releases from any thread queue their bgfx handles until the next Present.
//
// Render targets live on the GPU only: the back buffer is read back through
// bgfx screenshots, and images are saved with GDI+ (bmp, jpg, png).

#define NOMINMAX
#include <windows.h>
#include "TD3DXMath.h"
#include <TRenderDevice.h>
#include "TThread.h"
#include "TPerfLap.h"
#include "TWorldFrame.h"
#include "TAaBenchmark.h"
#include "TResizeCheck.h"
#include "TWorldEffects.h"
#include "TSmaa.h"
#include "TString.h"
#include "TFile.h"

#ifndef _WIN32
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#endif

#include <bgfx/bgfx.h>
#include <bgfx/tclient_upload.h>
#include <SDL3/SDL_timer.h>
#ifndef _WIN32
#include <SDL3/SDL.h>
#include <dlfcn.h>
#endif
#include <bimg/decode.h>
#include <bx/allocator.h>
#include <bx/timer.h>

#include <algorithm>
#include <deque>
#include <map>
#include <string>
#include <mutex>
#include <vector>

// GDI+ needs min and max, which NOMINMAX takes away.
namespace Gdiplus
{
	using std::min;
	using std::max;
}
#include <objidl.h>
#include <gdiplus.h>

#include "TRenderShaders.h"

namespace
{
	bx::DefaultAllocator g_vALLOCATOR;

	// Bumped by every bgfx init, so handles of an earlier device are never destroyed.
	DWORD g_dwGeneration = 0;

	// Bumped by every Present.
	DWORD g_dwFrame = 1;

	// Work counted for the debug overlay, reset at each Present.
	struct TPERFCOUNT
	{
		UINT m_nTexUpload;
		UINT m_nBufCreate;
		UINT64 m_qwTransient;
		UINT64 m_qwUpdate;
		UINT m_nTexFailed;		// since the start, never reset
	} g_vPERF = { 0, 0, 0, 0, 0};

	// Settings/BGFXRenderer (SetRenderDeviceBGFXType).
	std::string g_strRENDERER;

	inline UINT TMax( UINT a, UINT b) { return a > b ? a : b; }

	// The overlay's zone of the draw calls.
	int DrawZone()
	{
		static const int s_nZone = TPerfLapID("*draws");
		return s_nZone;
	}
	inline FLOAT TMaxF( FLOAT a, FLOAT b) { return a > b ? a : b; }
	inline UINT TMin( UINT a, UINT b) { return a < b ? a : b; }

	inline FLOAT DWToFloat( DWORD dwValue) { FLOAT fValue; memcpy( &fValue, &dwValue, sizeof(FLOAT)); return fValue; }

	inline void ColorToVec4( D3DCOLOR dwColor, FLOAT *pOut)
	{
		pOut[0] = FLOAT((dwColor >> 16) & 0xFF) / 255.0f;
		pOut[1] = FLOAT((dwColor >> 8) & 0xFF) / 255.0f;
		pOut[2] = FLOAT(dwColor & 0xFF) / 255.0f;
		pOut[3] = FLOAT((dwColor >> 24) & 0xFF) / 255.0f;
	}

	inline void SetVec4( FLOAT *pOut, FLOAT x, FLOAT y, FLOAT z, FLOAT w)
	{
		pOut[0] = x;
		pOut[1] = y;
		pOut[2] = z;
		pOut[3] = w;
	}

	inline void SetColor( FLOAT *pOut, const D3DCOLORVALUE& vColor)
	{
		SetVec4( pOut, vColor.r, vColor.g, vColor.b, vColor.a);
	}


	// Pixel formats.

	BOOL IsBlockFormat( D3DFORMAT nFormat)
	{
		return nFormat == D3DFMT_DXT1 || nFormat == D3DFMT_DXT2 || nFormat == D3DFMT_DXT3 || nFormat == D3DFMT_DXT4 || nFormat == D3DFMT_DXT5;
	}

	UINT GetBitsPerPixel( D3DFORMAT nFormat)
	{
		switch(nFormat)
		{
		case D3DFMT_A32B32G32R32F	: return 128;
		case D3DFMT_A16B16G16R16F	: return 64;
		case D3DFMT_A8R8G8B8		:
		case D3DFMT_X8R8G8B8		:
		case D3DFMT_A8B8G8R8		:
		case D3DFMT_X8B8G8R8		:
		case D3DFMT_D32				:
		case D3DFMT_D24S8			:
		case D3DFMT_D24X8			:
		case D3DFMT_D24X4S4			:
		case D3DFMT_INDEX32			:
		case D3DFMT_R32F			: return 32;
		case D3DFMT_R8G8B8			: return 24;
		case D3DFMT_R5G6B5			:
		case D3DFMT_X1R5G5B5		:
		case D3DFMT_A1R5G5B5		:
		case D3DFMT_A4R4G4B4		:
		case D3DFMT_X4R4G4B4		:
		case D3DFMT_A8L8			:
		case D3DFMT_D16				:
		case D3DFMT_INDEX16			: return 16;
		case D3DFMT_A8				:
		case D3DFMT_L8				:
		case D3DFMT_P8				: return 8;
		}

		return 32;
	}

	// Bytes of one row of pixels (of 4x4 blocks for DXT) and number of rows.
	UINT GetPitch( D3DFORMAT nFormat, UINT nWidth)
	{
		if(IsBlockFormat(nFormat))
			return TMax( 1U, (nWidth + 3) / 4) * (nFormat == D3DFMT_DXT1 ? 8 : 16);

		return nWidth * GetBitsPerPixel(nFormat) / 8;
	}

	UINT GetRows( D3DFORMAT nFormat, UINT nHeight)
	{
		return IsBlockFormat(nFormat) ? TMax( 1U, (nHeight + 3) / 4) : nHeight;
	}

	UINT GetLevelCount( UINT nWidth, UINT nHeight)
	{
		UINT nCount = 1;

		while( nWidth > 1 || nHeight > 1 )
		{
			nWidth = TMax( 1U, nWidth / 2);
			nHeight = TMax( 1U, nHeight / 2);
			nCount++;
		}

		return nCount;
	}

	bimg::TextureFormat::Enum GetBlockFormat( D3DFORMAT nFormat)
	{
		switch(nFormat)
		{
		case D3DFMT_DXT1	: return bimg::TextureFormat::BC1;
		case D3DFMT_DXT2	:
		case D3DFMT_DXT3	: return bimg::TextureFormat::BC2;
		case D3DFMT_DXT4	:
		case D3DFMT_DXT5	: return bimg::TextureFormat::BC3;
		}

		return bimg::TextureFormat::Unknown;
	}

	inline BYTE Expand( DWORD dwValue, UINT nBits)
	{
		return BYTE(dwValue * 255 / ((1 << nBits) - 1));
	}

	// Decodes nWidth x nHeight pixels of a level into B, G, R, A bytes (nWidth * 4 per row).
	// A DXT level is decoded whole: pSrc must be its first block.
	BOOL DecodeToBGRA( D3DFORMAT nFormat, const BYTE *pSrc, UINT nPitch, UINT nWidth, UINT nHeight, BYTE *pDest)
	{
		// The three streamed terrain layers use tightly packed 565 and A8.
		// Dispatch once per level, keeping the original integer expansion.
		if(nFormat == D3DFMT_R5G6B5 && nPitch == nWidth * 2 && bgfx::tclientUploads().enabled)
		{
			for(size_t i=0; i<size_t(nWidth) * nHeight; ++i)
			{
				WORD w;
				memcpy(&w, pSrc + i * 2, 2);
				pDest[i * 4]     = Expand(w & 31, 5);
				pDest[i * 4 + 1] = Expand((w >> 5) & 63, 6);
				pDest[i * 4 + 2] = Expand(w >> 11, 5);
				pDest[i * 4 + 3] = 255;
			}
			return TRUE;
		}
		if(nFormat == D3DFMT_A8 && nPitch == nWidth && bgfx::tclientUploads().enabled)
		{
			for(size_t i=0; i<size_t(nWidth) * nHeight; ++i)
			{
				pDest[i * 4] = pDest[i * 4 + 1] = pDest[i * 4 + 2] = 0;
				pDest[i * 4 + 3] = pSrc[i];
			}
			return TRUE;
		}

		if(nFormat == D3DFMT_A8R8G8B8 && nPitch == nWidth * 4 && WorldCapture().optimized)
		{
			memcpy(pDest, pSrc, size_t(nPitch) * nHeight);
			return TRUE;
		}

		if(IsBlockFormat(nFormat))
		{
			bimg::imageDecodeToBgra8( &g_vALLOCATOR, pDest, pSrc, nWidth, nHeight, nWidth * 4, GetBlockFormat(nFormat));
			return TRUE;
		}

		for( UINT y=0; y<nHeight; y++)
		{
			const BYTE *pRow = pSrc + y * nPitch;
			BYTE *pOut = pDest + y * nWidth * 4;

			for( UINT x=0; x<nWidth; x++, pOut += 4)
			{
				switch(nFormat)
				{
				case D3DFMT_A8R8G8B8	: memcpy( pOut, pRow + x * 4, 4); break;
				case D3DFMT_X8R8G8B8	: memcpy( pOut, pRow + x * 4, 3); pOut[3] = 0xFF; break;
				case D3DFMT_A8B8G8R8	:
				case D3DFMT_X8B8G8R8	:
					pOut[0] = pRow[x * 4 + 2];
					pOut[1] = pRow[x * 4 + 1];
					pOut[2] = pRow[x * 4];
					pOut[3] = nFormat == D3DFMT_A8B8G8R8 ? pRow[x * 4 + 3] : 0xFF;
					break;

				case D3DFMT_R8G8B8		: memcpy( pOut, pRow + x * 3, 3); pOut[3] = 0xFF; break;
				case D3DFMT_R5G6B5		:
					{
						WORD w = ((const WORD *) pRow)[x];

						pOut[0] = Expand( w & 0x1F, 5);
						pOut[1] = Expand( (w >> 5) & 0x3F, 6);
						pOut[2] = Expand( (w >> 11) & 0x1F, 5);
						pOut[3] = 0xFF;
					}

					break;

				case D3DFMT_X1R5G5B5	:
				case D3DFMT_A1R5G5B5	:
					{
						WORD w = ((const WORD *) pRow)[x];

						pOut[0] = Expand( w & 0x1F, 5);
						pOut[1] = Expand( (w >> 5) & 0x1F, 5);
						pOut[2] = Expand( (w >> 10) & 0x1F, 5);
						pOut[3] = nFormat == D3DFMT_A1R5G5B5 ? ((w & 0x8000) ? 0xFF : 0x00) : 0xFF;
					}

					break;

				case D3DFMT_A4R4G4B4	:
				case D3DFMT_X4R4G4B4	:
					{
						WORD w = ((const WORD *) pRow)[x];

						pOut[0] = Expand( w & 0xF, 4);
						pOut[1] = Expand( (w >> 4) & 0xF, 4);
						pOut[2] = Expand( (w >> 8) & 0xF, 4);
						pOut[3] = nFormat == D3DFMT_A4R4G4B4 ? Expand( (w >> 12) & 0xF, 4) : 0xFF;
					}

					break;

				case D3DFMT_A8			: pOut[0] = pOut[1] = pOut[2] = 0; pOut[3] = pRow[x]; break;
				case D3DFMT_L8			: pOut[0] = pOut[1] = pOut[2] = pRow[x]; pOut[3] = 0xFF; break;
				case D3DFMT_A8L8		: pOut[0] = pOut[1] = pOut[2] = pRow[x * 2]; pOut[3] = pRow[x * 2 + 1]; break;
				default					: return FALSE;
				}
			}
		}

		return TRUE;
	}

	// Writes B, G, R, A pixels (nWidth * 4 per row) into a level of a plain format.
	BOOL EncodeFromBGRA( D3DFORMAT nFormat, const BYTE *pSrc, UINT nWidth, UINT nHeight, BYTE *pDest, UINT nPitch)
	{
		for( UINT y=0; y<nHeight; y++)
		{
			const BYTE *pIn = pSrc + y * nWidth * 4;
			BYTE *pRow = pDest + y * nPitch;

			for( UINT x=0; x<nWidth; x++, pIn += 4)
			{
				switch(nFormat)
				{
				case D3DFMT_A8R8G8B8	:
				case D3DFMT_X8R8G8B8	: memcpy( pRow + x * 4, pIn, 4); break;
				case D3DFMT_A8B8G8R8	:
				case D3DFMT_X8B8G8R8	:
					pRow[x * 4] = pIn[2];
					pRow[x * 4 + 1] = pIn[1];
					pRow[x * 4 + 2] = pIn[0];
					pRow[x * 4 + 3] = pIn[3];
					break;

				case D3DFMT_R8G8B8		: memcpy( pRow + x * 3, pIn, 3); break;
				case D3DFMT_R5G6B5		: ((WORD *) pRow)[x] = WORD((pIn[0] >> 3) | ((pIn[1] >> 2) << 5) | ((pIn[2] >> 3) << 11)); break;
				case D3DFMT_X1R5G5B5	:
				case D3DFMT_A1R5G5B5	: ((WORD *) pRow)[x] = WORD((pIn[0] >> 3) | ((pIn[1] >> 3) << 5) | ((pIn[2] >> 3) << 10) | (pIn[3] >= 0x80 ? 0x8000 : 0)); break;
				case D3DFMT_A4R4G4B4	:
				case D3DFMT_X4R4G4B4	: ((WORD *) pRow)[x] = WORD((pIn[0] >> 4) | ((pIn[1] >> 4) << 4) | ((pIn[2] >> 4) << 8) | ((pIn[3] >> 4) << 12)); break;
				case D3DFMT_A8			: pRow[x] = pIn[3]; break;
				case D3DFMT_L8			: pRow[x] = pIn[2]; break;
				case D3DFMT_A8L8		: pRow[x * 2] = pIn[2]; pRow[x * 2 + 1] = pIn[3]; break;
				default					: return FALSE;
				}
			}
		}

		return TRUE;
	}

	// Box filter of a B, G, R, A level into the next one.
	// BC1/2/3 blocks of one color each: the average of the block's B, G, R, A pixels.
	void EncodeSolidBlocks( bimg::TextureFormat::Enum nFormat, const BYTE *pBGRA, UINT nWidth, UINT nHeight, std::vector<BYTE>& vOUT)
	{
		UINT nBlocksX = (nWidth + 3) / 4;
		UINT nBlocksY = (nHeight + 3) / 4;
		UINT nBlockSize = nFormat == bimg::TextureFormat::BC1 ? 8 : 16;

		vOUT.assign( nBlocksX * nBlocksY * nBlockSize, 0);

		for( UINT by=0; by<nBlocksY; by++)
			for( UINT bx=0; bx<nBlocksX; bx++)
			{
				UINT vSUM[4] = { 0, 0, 0, 0};
				UINT nCount = 0;

				for( UINT y=by*4; y<TMin( by * 4 + 4, nHeight); y++)
					for( UINT x=bx*4; x<TMin( bx * 4 + 4, nWidth); x++)
					{
						for( UINT c=0; c<4; c++)
							vSUM[c] += pBGRA[(y * nWidth + x) * 4 + c];
						nCount++;
					}

				BYTE vAVG[4];
				for( UINT c=0; c<4; c++)
					vAVG[c] = BYTE(nCount ? (vSUM[c] + nCount / 2) / nCount : 0);

				BYTE *pBlock = &vOUT[(by * nBlocksX + bx) * nBlockSize];
				WORD wColor = WORD((vAVG[0] >> 3) | ((vAVG[1] >> 2) << 5) | ((vAVG[2] >> 3) << 11));
				BYTE *pColor = pBlock + (nBlockSize - 8);

				// Equal end points: index 0 is the color (index 3 is transparent black in BC1).
				memcpy( pColor, &wColor, 2);
				memcpy( pColor + 2, &wColor, 2);

				if( nFormat == bimg::TextureFormat::BC1 && vAVG[3] < 0x80 )
					memset( pColor + 4, 0xFF, 4);

				if( nFormat == bimg::TextureFormat::BC2 )
					memset( pBlock, (vAVG[3] >> 4) * 0x11, 8);
				else if( nFormat == bimg::TextureFormat::BC3 )
				{
					pBlock[0] = vAVG[3];
					pBlock[1] = vAVG[3];
				}
			}
	}

	void Downsample( const BYTE *pSrc, UINT nWidth, UINT nHeight, BYTE *pDest)
	{
		UINT nDestW = TMax( 1U, nWidth / 2);
		UINT nDestH = TMax( 1U, nHeight / 2);

		for( UINT y=0; y<nDestH; y++)
			for( UINT x=0; x<nDestW; x++)
			{
				UINT x0 = TMin( x * 2, nWidth - 1);
				UINT x1 = TMin( x * 2 + 1, nWidth - 1);
				UINT y0 = TMin( y * 2, nHeight - 1);
				UINT y1 = TMin( y * 2 + 1, nHeight - 1);

				for( UINT c=0; c<4; c++)
				{
					UINT nSum =
						pSrc[(y0 * nWidth + x0) * 4 + c] +
						pSrc[(y0 * nWidth + x1) * 4 + c] +
						pSrc[(y1 * nWidth + x0) * 4 + c] +
						pSrc[(y1 * nWidth + x1) * 4 + c];

					pDest[(y * nDestW + x) * 4 + c] = BYTE((nSum + 2) / 4);
				}
			}
	}


	// bgfx handles released from any thread, destroyed by the drawing thread at Present.

	// Only small single-level BGRA textures with identical dimensions and
	// flags are eligible. Upload() overwrites every pixel before the next draw.
	struct TSmallTexture
	{
		bgfx::TextureHandle handle;
		UINT width, height;
	};

	// Accessed only by the drawing thread, after frame() and before shutdown.
	std::deque<TSmallTexture> g_spares;
	constexpr size_t MaxSpares = 64;
	constexpr size_t MaxUiSpares = 320;
	constexpr size_t MaxUiCost = 24u << 20;
	// Cost proxy rounded to 64 KiB. Cap both bytes and handle count.
	size_t g_spareCost = 0;
	size_t SpareCost(UINT width, UINT height)
	{
		return (size_t(width) * height * 4 + 65535) & ~size_t(65535);
	}

	bool SpareSize(UINT width, UINT height, bool extended)
	{
		return extended ? width <= 512 && height <= 512 :
			width <= 256 && height <= 256 && width * height <= 16384;
	}

	bgfx::TextureHandle TakeSmallTexture(UINT width, UINT height)
	{
		for(auto it = g_spares.begin(); it != g_spares.end(); ++it)
			if(it->width == width && it->height == height)
			{
				auto handle = it->handle;
				g_spareCost -= SpareCost(width, height);
				g_spares.erase(it);
				++bgfx::tclientUploads().reused;
				return handle;
			}
		return BGFX_INVALID_HANDLE;
	}

	// D3DFont and D3DImage split UI surfaces into power-of-two tiles.
	// Refill only on a quiet frame, one handle at a time. Never defer a
	// visible upload. A miss still takes the regular creation path.
	bool PrepareUiTile()
	{
		auto& upload = bgfx::tclientUploads();
		if(!upload.enabled || !upload.smooth || g_vPERF.m_nTexUpload || g_vPERF.m_nBufCreate ||
			g_spares.size() >= MaxUiSpares || g_spareCost >= MaxUiCost)
			return false;
		struct Tile { uint16_t w, h, count; };
		static constexpr Tile sizes[] = {
			{64,64,136}, {128,64,48}, {256,64,16}, {64,128,8},
			{128,128,8}, {256,128,4}, {128,256,4}, {256,256,6},
			{512,512,3}, {512,64,4}, {64,256,4}
		};
		static size_t next = 0;
		const auto& tile = sizes[next];
		size_t available = 0;
		for(const auto& item : g_spares)
			if(item.width == tile.w && item.height == tile.h)
				++available;
		const size_t cost = SpareCost(tile.w, tile.h);
		if(available >= tile.count || g_spareCost + cost > MaxUiCost)
		{
			next = (next + 1) % (sizeof(sizes)/sizeof(sizes[0]));
			return false;
		}
		auto handle = bgfx::createTexture2D(tile.w, tile.h, false, 1, bgfx::TextureFormat::BGRA8,
			BGFX_TEXTURE_NONE | BGFX_SAMPLER_NONE, NULL);
		if(!bgfx::isValid(handle)) return false;
		g_spares.push_back({handle, tile.w, tile.h});
		g_spareCost += cost;
		return true;
	}

	struct TPENDING
	{
		std::mutex m_mutex;
		std::vector<bgfx::TextureHandle> m_vTEXTURE;
		std::vector<TSmallTexture> smallTextures;
		std::vector<bgfx::VertexBufferHandle> m_vVB;
		std::vector<bgfx::IndexBufferHandle> m_vIB;
		std::vector<bgfx::DynamicVertexBufferHandle> m_vDVB;
		std::vector<bgfx::FrameBufferHandle> m_vFB;
	};

	TPENDING& Pending()
	{
		static TPENDING *pPENDING = new TPENDING();
		return *pPENDING;
	}

	template< class T > void DeferDestroy( std::vector<T>& vLIST, T hHandle, DWORD dwGeneration)
	{
		if( !bgfx::isValid(hHandle) || dwGeneration != g_dwGeneration )
			return;

		std::lock_guard<std::mutex> lock(Pending().m_mutex);
		vLIST.push_back(hHandle);
	}

	void FlushDestroy(bool shutdown = false)
	{
		TPENDING& vPENDING = Pending();
		std::lock_guard<std::mutex> lock(vPENDING.m_mutex);

		// Frame buffers first: they reference textures.
		for( size_t i=0; i<vPENDING.m_vFB.size(); i++)
			bgfx::destroy(vPENDING.m_vFB[i]);

		for( size_t i=0; i<vPENDING.m_vTEXTURE.size(); i++)
			bgfx::destroy(vPENDING.m_vTEXTURE[i]);

		for( size_t i=0; i<vPENDING.m_vVB.size(); i++)
			bgfx::destroy(vPENDING.m_vVB[i]);

		for( size_t i=0; i<vPENDING.m_vIB.size(); i++)
			bgfx::destroy(vPENDING.m_vIB[i]);

		for( size_t i=0; i<vPENDING.m_vDVB.size(); i++)
			bgfx::destroy(vPENDING.m_vDVB[i]);

		const bool reuse = !shutdown && bgfx::tclientUploads().enabled &&
			bgfx::getRendererType() == bgfx::RendererType::Direct3D12;
		const bool extended = bgfx::tclientUploads().smooth;
		for(const auto& item : vPENDING.smallTextures)
		{
			if(!reuse || !SpareSize(item.width, item.height, extended))
			{
				bgfx::destroy(item.handle);
				continue;
			}
			g_spareCost += SpareCost(item.width, item.height);
			g_spares.push_back(item);
		}
		vPENDING.smallTextures.clear();
		while(g_spares.size() > (reuse ? (extended ? MaxUiSpares : MaxSpares) : 0) || g_spareCost > (extended ? MaxUiCost : (16u << 20)))
		{
			g_spareCost -= SpareCost(g_spares.front().width, g_spares.front().height);
			bgfx::destroy(g_spares.front().handle);
			g_spares.pop_front();
		}
		vPENDING.m_vTEXTURE.clear();
		vPENDING.m_vVB.clear();
		vPENDING.m_vIB.clear();
		vPENDING.m_vDVB.clear();
		vPENDING.m_vFB.clear();
	}


	class CTSurfaceBGFX;

	class CTTextureBGFX : public CTTexture
	{
	public:
		CTTextureBGFX( UINT nWidth, UINT nHeight, UINT nLevels, DWORD dwUsage, D3DFORMAT nFormat, D3DPOOL nPool)
			: m_nRef(1), m_nWidth(nWidth), m_nHeight(nHeight), m_dwUsage(dwUsage), m_nFormat(nFormat), m_nPool(nPool),
			m_hTexture(BGFX_INVALID_HANDLE), m_dwGeneration(0), m_bDirty(TRUE), m_nUpload(0), m_pDEPTH(NULL)
		{
			UINT nMax = GetLevelCount( nWidth, nHeight);

			m_nLevels = nLevels && nLevels < nMax ? nLevels : nMax;
			m_vLEVEL.resize(m_nLevels);
			m_vWRITTEN.resize( m_nLevels, FALSE);
			m_vSURFACE.resize( m_nLevels, (CTSurfaceBGFX *) NULL);
		}

		~CTTextureBGFX();

		BOOL IsTarget() { return (m_dwUsage & D3DUSAGE_RENDERTARGET) ? TRUE : FALSE; }

		ULONG AddRef() override { return InterlockedIncrement(&m_nRef); }

		ULONG Release() override
		{
			ULONG nRef = InterlockedDecrement(&m_nRef);

			if(!nRef)
				delete this;

			return nRef;
		}

		UINT GetWidth( UINT nLevel) { return TMax( 1U, m_nWidth >> nLevel); }
		UINT GetHeight( UINT nLevel) { return TMax( 1U, m_nHeight >> nLevel); }

		HRESULT GetLevelDesc( UINT Level, D3DSURFACE_DESC *pDesc) override
		{
			if( Level >= m_nLevels || !pDesc )
				return D3DERR_INVALIDCALL;

			ZeroMemory( pDesc, sizeof(D3DSURFACE_DESC));
			pDesc->Format = m_nFormat;
			pDesc->Type = D3DRTYPE_SURFACE;
			pDesc->Usage = m_dwUsage;
			pDesc->Pool = m_nPool;
			pDesc->Width = GetWidth(Level);
			pDesc->Height = GetHeight(Level);

			return D3D_OK;
		}

		HRESULT GetSurfaceLevel( UINT Level, CTSurface **ppSurface) override;

		// The memory of a level, allocated on first use.
		std::vector<BYTE>& GetLevel( UINT nLevel)
		{
			std::vector<BYTE>& vLEVEL = m_vLEVEL[nLevel];

			if(vLEVEL.empty())
				vLEVEL.resize( GetPitch( m_nFormat, GetWidth(nLevel)) * GetRows( m_nFormat, GetHeight(nLevel)));

			return vLEVEL;
		}

		// A level was (or may have been) written: upload the texture again before its next use.
		void Touch( UINT nLevel)
		{
			m_vWRITTEN[nLevel] = TRUE;
			m_bDirty = TRUE;
		}

		HRESULT LockRect( UINT Level, D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) override
		{
			if( Level >= m_nLevels || !pLockedRect )
				return D3DERR_INVALIDCALL;

			std::vector<BYTE>& vLEVEL = GetLevel(Level);
			UINT nPitch = GetPitch( m_nFormat, GetWidth(Level));
			UINT nOffset = 0;

			if(pRect)
				nOffset = (IsBlockFormat(m_nFormat) ? pRect->top / 4 : pRect->top) * nPitch + GetPitch( m_nFormat, pRect->left);

			pLockedRect->Pitch = nPitch;
			pLockedRect->pBits = &vLEVEL[nOffset];

			if(!(Flags & D3DLOCK_READONLY))
				Touch(Level);

			return D3D_OK;
		}

		HRESULT UnlockRect( UINT Level) override
		{
			return Level < m_nLevels ? D3D_OK : D3DERR_INVALIDCALL;
		}

		void GenerateMipSubLevels() override {}

		// The bgfx texture, uploaded first if the data changed.
		bgfx::TextureHandle GetHandle()
		{
			if(IsTarget())
				return GetTargetHandle();

			if( !m_bDirty && bgfx::isValid(m_hTexture) && m_dwGeneration == g_dwGeneration )
				return m_hTexture;

			if( m_dwGeneration != g_dwGeneration )
				m_hTexture = BGFX_INVALID_HANDLE;

			auto& capture = WorldCapture();
			const auto start = capture.recording ? TPerfNow() : 0;
			Upload();
			if(capture.recording)
				capture.frame.upload += TPerfNow() - start;
			m_bDirty = FALSE;

			return m_hTexture;
		}

		// The frame buffer drawing into level 0 of a render target texture, with a depth
		// buffer or none.
		bgfx::FrameBufferHandle GetFrameBuffer( CTSurfaceBGFX *pDepth);

	private:
		// A render target lives on the GPU. Memory written by the engine (a copy into the
		// render target) is uploaded over it.
		bgfx::TextureHandle GetTargetHandle()
		{
			if( m_dwGeneration != g_dwGeneration )
			{
				m_hTexture = BGFX_INVALID_HANDLE;
				m_mapFB.clear();
			}

			if(!bgfx::isValid(m_hTexture))
			{
				m_hTexture = bgfx::createTexture2D( uint16_t(m_nWidth), uint16_t(m_nHeight), false, 1, bgfx::TextureFormat::BGRA8, BGFX_TEXTURE_RT | BGFX_TEXTURE_BLIT_DST, NULL);
				m_nHandleFormat = bgfx::TextureFormat::BGRA8;
				m_dwGeneration = g_dwGeneration;
				m_nUpload++;
			}

			if( m_bDirty && m_vWRITTEN[0] && bgfx::isValid(m_hTexture) )
			{
				std::vector<BYTE>& vLEVEL = GetLevel(0);
				std::vector<BYTE> vBGRA( m_nWidth * m_nHeight * 4);

				if(DecodeToBGRA( m_nFormat, &vLEVEL[0], GetPitch( m_nFormat, m_nWidth), m_nWidth, m_nHeight, &vBGRA[0]))
					bgfx::updateTexture2D( m_hTexture, 0, 0, 0, 0, uint16_t(m_nWidth), uint16_t(m_nHeight), bgfx::copy( &vBGRA[0], uint32_t(vBGRA.size())));

				m_vWRITTEN[0] = FALSE;
			}
			m_bDirty = FALSE;

			return m_hTexture;
		}

		void ClearFrameBuffers()
		{
			std::map< UINT64, bgfx::FrameBufferHandle>::iterator it;

			for( it = m_mapFB.begin(); it != m_mapFB.end(); it++)
				DeferDestroy( Pending().m_vFB, (*it).second, m_dwGeneration);

			m_mapFB.clear();
		}

		void Upload()
		{
			if( m_nFormat == D3DFMT_A32B32G32R32F || m_nFormat == D3DFMT_A16B16G16R16F || m_nFormat == D3DFMT_R32F )
				return;

			g_vPERF.m_nTexUpload++;

			UINT nFull = GetLevelCount( m_nWidth, m_nHeight);
			BOOL bMips = m_nLevels > 1;
			BOOL bBlock = IsBlockFormat(m_nFormat);

			// DXT stays compressed when its levels are all there. bgfx wants a full chain: the
			// small levels a file does not hold (the game's DDS files keep 5) are filtered
			// from the last one and written as blocks of one color each. Anything else becomes
			// B, G, R, A with the missing levels filtered from the ones above.
			if(bBlock)
			{
				BOOL bComplete = TRUE;

				for( UINT i=1; i<m_nLevels && bComplete; i++)
					if(!m_vWRITTEN[i])
						bComplete = FALSE;

				if(bComplete)
				{
					bimg::TextureFormat::Enum nBlock = GetBlockFormat(m_nFormat);
					std::vector<BYTE> vPREV;
					std::vector<BYTE> vCUR;
					std::vector<BYTE> vBLOCKS;

					CreateHandle( nBlock == bimg::TextureFormat::BC1 ? bgfx::TextureFormat::BC1 :
						nBlock == bimg::TextureFormat::BC2 ? bgfx::TextureFormat::BC2 : bgfx::TextureFormat::BC3, bMips);

					if(!bgfx::isValid(m_hTexture))
						return;

					for( UINT i=0; i<(bMips ? nFull : 1); i++)
					{
						UINT nWidth = GetWidth(i);
						UINT nHeight = GetHeight(i);

						if( i < m_nLevels )
						{
							std::vector<BYTE>& vLEVEL = GetLevel(i);
							bgfx::updateTexture2D( m_hTexture, 0, uint8_t(i), 0, 0, uint16_t(nWidth), uint16_t(nHeight), bgfx::copy( &vLEVEL[0], uint32_t(vLEVEL.size())));

							if( i + 1 == m_nLevels && bMips && m_nLevels < nFull )
							{
								vPREV.resize( nWidth * nHeight * 4);

								if(!DecodeToBGRA( m_nFormat, &vLEVEL[0], GetPitch( m_nFormat, nWidth), nWidth, nHeight, &vPREV[0]))
									memset( &vPREV[0], 0, vPREV.size());
							}

							continue;
						}

						vCUR.resize( nWidth * nHeight * 4);
						Downsample( &vPREV[0], GetWidth(i - 1), GetHeight(i - 1), &vCUR[0]);
						EncodeSolidBlocks( nBlock, &vCUR[0], nWidth, nHeight, vBLOCKS);

						bgfx::updateTexture2D( m_hTexture, 0, uint8_t(i), 0, 0, uint16_t(nWidth), uint16_t(nHeight), bgfx::copy( &vBLOCKS[0], uint32_t(vBLOCKS.size())));
						vPREV.swap(vCUR);
					}

					return;
				}
			}

			CreateHandle( bgfx::TextureFormat::BGRA8, bMips);

			// bgfx is out of texture handles: the texture is not drawn.
			if(!bgfx::isValid(m_hTexture))
				return;

			std::vector<BYTE> vPREV;
			std::vector<BYTE> vCUR;

			for( UINT i=0; i<(bMips ? nFull : 1); i++)
			{
				UINT nWidth = GetWidth(i);
				UINT nHeight = GetHeight(i);

				// Decode straight into bgfx-owned memory unless the next mip
				// needs the pixels as a downsampling source.
				const bool supplied = i < m_nLevels && (m_vWRITTEN[i] || i == 0);
				const bool filterNext = bMips && i + 1 < nFull && (i + 1 >= m_nLevels || !m_vWRITTEN[i + 1]);
				if(WorldCapture().optimized && supplied && !filterNext)
				{
					const auto& level = GetLevel(i);
					const bgfx::Memory *mem = bgfx::alloc(nWidth * nHeight * 4);
					if(!DecodeToBGRA(m_nFormat, level.data(), GetPitch(m_nFormat, nWidth), nWidth, nHeight, mem->data))
						memset(mem->data, 0, mem->size);
					bgfx::updateTexture2D(m_hTexture, 0, uint8_t(i), 0, 0, uint16_t(nWidth), uint16_t(nHeight), mem);
					if(WorldCapture().recording)
						++WorldCapture().frame.directLevels;
					continue;
				}

				vCUR.resize( nWidth * nHeight * 4);

				if(supplied)
				{
					std::vector<BYTE>& vLEVEL = GetLevel(i);

					if(!DecodeToBGRA( m_nFormat, &vLEVEL[0], GetPitch( m_nFormat, nWidth), nWidth, nHeight, &vCUR[0]))
						memset( &vCUR[0], 0, vCUR.size());
				}
				else
					Downsample( &vPREV[0], GetWidth(i - 1), GetHeight(i - 1), &vCUR[0]);

				bgfx::updateTexture2D( m_hTexture, 0, uint8_t(i), 0, 0, uint16_t(nWidth), uint16_t(nHeight), bgfx::copy( &vCUR[0], uint32_t(vCUR.size())));
				vPREV.swap(vCUR);
			}
		}

		void CreateHandle( bgfx::TextureFormat::Enum nFormat, BOOL bMips)
		{
			if( bgfx::isValid(m_hTexture) && nFormat == m_nHandleFormat )
				return;

			if(bgfx::isValid(m_hTexture))
				bgfx::destroy(m_hTexture);

			m_hTexture = BGFX_INVALID_HANDLE;
			if(!bMips && nFormat == bgfx::TextureFormat::BGRA8 && bgfx::tclientUploads().enabled &&
				SpareSize(m_nWidth, m_nHeight, bgfx::tclientUploads().smooth))
				m_hTexture = TakeSmallTexture(m_nWidth, m_nHeight);

			if(!bgfx::isValid(m_hTexture))
				m_hTexture = bgfx::createTexture2D( uint16_t(m_nWidth), uint16_t(m_nHeight), bMips ? true : false, 1, nFormat, BGFX_TEXTURE_NONE | BGFX_SAMPLER_NONE, NULL);
			if(!bgfx::isValid(m_hTexture))
			{
				g_vPERF.m_nTexFailed++;

				// Diagnostics: the first textures bgfx refused go to %TEMP%\tclient-bgfx-texfail.txt.
				if( g_vPERF.m_nTexFailed <= 40 )
				{
					char vPATH[MAX_PATH];
					char vFILE[MAX_PATH];
					GetTempPathA( MAX_PATH, vPATH);
					sprintf_s( vFILE, "%stclient-bgfx-texfail.txt", vPATH);
					FILE *pFILE = TFileOpen( vFILE, g_vPERF.m_nTexFailed == 1 ? "w" : "a");
					if(pFILE)
					{
						fprintf( pFILE, "%ux%u levels %u mips %d d3dfmt %d bgfxfmt %d pool %d usage %x\n",
							m_nWidth, m_nHeight, m_nLevels, bMips ? 1 : 0, int(m_nFormat), int(nFormat), int(m_nPool), m_dwUsage);
						fclose(pFILE);
					}
				}
			}
			m_nHandleFormat = nFormat;
			m_dwGeneration = g_dwGeneration;
			m_nUpload++;
		}

	public:
		LONG m_nRef;
		UINT m_nWidth;
		UINT m_nHeight;
		UINT m_nLevels;
		DWORD m_dwUsage;
		D3DFORMAT m_nFormat;
		D3DPOOL m_nPool;

		std::vector< std::vector<BYTE> > m_vLEVEL;
		std::vector<BOOL> m_vWRITTEN;
		std::vector<CTSurfaceBGFX *> m_vSURFACE;
		std::mutex m_mutex;

		bgfx::TextureHandle m_hTexture;
		bgfx::TextureFormat::Enum m_nHandleFormat;
		DWORD m_dwGeneration;
		BOOL m_bDirty;
		UINT m_nUpload;

		// Frame buffers of a render target, by depth buffer (0: none), and the depth
		// buffer used in place of one of another size.
		std::map< UINT64, bgfx::FrameBufferHandle> m_mapFB;
		CTSurfaceBGFX *m_pDEPTH;
	};

	// A level of a texture, or a standalone surface (back buffer, depth buffer,
	// offscreen plain surface) with its own memory.
	class CTSurfaceBGFX : public CTSurface
	{
	public:
		CTSurfaceBGFX( CTTextureBGFX *pTexture, UINT nLevel)
			: m_nRef(1), m_pTexture(pTexture), m_nLevel(nLevel), m_dwSerial(NewSerial()), m_hDepth(BGFX_INVALID_HANDLE), m_dwGeneration(0), m_vREADY( TRUE, TRUE)
		{
			pTexture->AddRef();
			pTexture->GetLevelDesc( nLevel, &m_vDESC);
		}

		CTSurfaceBGFX( UINT nWidth, UINT nHeight, D3DFORMAT nFormat, DWORD dwUsage, D3DPOOL nPool)
			: m_nRef(1), m_pTexture(NULL), m_nLevel(0), m_dwSerial(NewSerial()), m_hDepth(BGFX_INVALID_HANDLE), m_dwGeneration(0), m_vREADY( TRUE, TRUE)
		{
			ZeroMemory( &m_vDESC, sizeof(D3DSURFACE_DESC));
			m_vDESC.Format = nFormat;
			m_vDESC.Type = D3DRTYPE_SURFACE;
			m_vDESC.Usage = dwUsage;
			m_vDESC.Pool = nPool;
			m_vDESC.Width = nWidth;
			m_vDESC.Height = nHeight;
		}

		~CTSurfaceBGFX()
		{
			DeferDestroy( Pending().m_vTEXTURE, m_hDepth, m_dwGeneration);
		}

		// A read back into this surface is coming: readers wait for it (see WaitReady).
		void BeginReadBack()
		{
			m_vREADY.Reset();
		}

		void EndReadBack()
		{
			m_vREADY.Set();
		}

		// Read backs end when bgfx renders the frame, so only another thread can wait for them.
		void WaitReady()
		{
			m_vREADY.Wait(3000);
		}

		static DWORD NewSerial()
		{
			static LONG s_nSerial = 0;
			return DWORD(InterlockedIncrement(&s_nSerial));
		}

		// The GPU depth buffer of a depth stencil surface.
		bgfx::TextureHandle GetDepthHandle()
		{
			if( m_dwGeneration != g_dwGeneration )
				m_hDepth = BGFX_INVALID_HANDLE;

			if(!bgfx::isValid(m_hDepth))
			{
				m_hDepth = bgfx::createTexture2D( uint16_t(m_vDESC.Width), uint16_t(m_vDESC.Height), false, 1, bgfx::TextureFormat::D24S8, BGFX_TEXTURE_RT_WRITE_ONLY, NULL);
				m_dwGeneration = g_dwGeneration;
			}

			return m_hDepth;
		}

		// The texture keeps the surface of each level (one object per level), so the
		// count of a level surface changes under the texture's lock.
		ULONG AddRef() override
		{
			if(!m_pTexture)
				return InterlockedIncrement(&m_nRef);

			std::lock_guard<std::mutex> lock(m_pTexture->m_mutex);
			return ++m_nRef;
		}

		ULONG Release() override
		{
			if(!m_pTexture)
			{
				ULONG nRef = InterlockedDecrement(&m_nRef);

				if(!nRef)
					delete this;

				return nRef;
			}

			CTTextureBGFX *pTexture = m_pTexture;
			ULONG nRef;
			{
				std::lock_guard<std::mutex> lock(pTexture->m_mutex);

				nRef = --m_nRef;
				if(!nRef)
					pTexture->m_vSURFACE[m_nLevel] = NULL;
			}

			if(!nRef)
			{
				delete this;
				pTexture->Release();
			}

			return nRef;
		}

		HRESULT GetDesc( D3DSURFACE_DESC *pDesc) override
		{
			if(!pDesc)
				return D3DERR_INVALIDCALL;
			*pDesc = m_vDESC;

			return D3D_OK;
		}

		// The memory of the surface and its row pitch.
		BYTE *GetBits( UINT *pPitch)
		{
			*pPitch = GetPitch( m_vDESC.Format, m_vDESC.Width);

			if(m_pTexture)
				return &m_pTexture->GetLevel(m_nLevel)[0];

			if(m_vDATA.empty())
				m_vDATA.resize( *pPitch * GetRows( m_vDESC.Format, m_vDESC.Height));

			return &m_vDATA[0];
		}

		void Touch()
		{
			if(m_pTexture)
				m_pTexture->Touch(m_nLevel);
		}

		HRESULT LockRect( D3DLOCKED_RECT *pLockedRect, const RECT *pRect, DWORD Flags) override
		{
			if(m_pTexture)
				return m_pTexture->LockRect( m_nLevel, pLockedRect, pRect, Flags);

			if(!pLockedRect)
				return D3DERR_INVALIDCALL;

			UINT nPitch;
			BYTE *pBits = GetBits(&nPitch);

			if(pRect)
				pBits += (IsBlockFormat(m_vDESC.Format) ? pRect->top / 4 : pRect->top) * nPitch + GetPitch( m_vDESC.Format, pRect->left);

			pLockedRect->Pitch = nPitch;
			pLockedRect->pBits = pBits;

			return D3D_OK;
		}

		HRESULT UnlockRect() override
		{
			return m_pTexture ? m_pTexture->UnlockRect(m_nLevel) : D3D_OK;
		}

	public:
		LONG m_nRef;
		CTTextureBGFX *m_pTexture;
		UINT m_nLevel;
		DWORD m_dwSerial;

		D3DSURFACE_DESC m_vDESC;
		std::vector<BYTE> m_vDATA;

		bgfx::TextureHandle m_hDepth;
		DWORD m_dwGeneration;
		CTEvent m_vREADY;
	};

	// bgfx's OpenGL context. Without bgfx's render thread, GL draws in the thread that calls
	// bgfx::frame, and the engine presents from its loading thread too (the loading screen):
	// the context is current only around frame and shutdown, in whichever thread calls them.
	// Direct3D and Vulkan have no such tie to a thread.
	class CTGLContextBGFX
	{
	public:
		CTGLContextBGFX() : m_bCAPTURED(FALSE), m_pMakeCurrent(NULL)
		{
		}

		// After bgfx::init, in its thread (bgfx has loaded the GL library): keep the
		// context and let it go.
		void Capture()
		{
#ifdef _WIN32
			HMODULE hGL = GetModuleHandleA("opengl32.dll");
			PFNGETCURRENTDC pGetCurrentDC = hGL ? (PFNGETCURRENTDC) GetProcAddress( hGL, "wglGetCurrentDC") : NULL;
			PFNGETCURRENTCONTEXT pGetCurrentContext = hGL ? (PFNGETCURRENTCONTEXT) GetProcAddress( hGL, "wglGetCurrentContext") : NULL;

			m_pMakeCurrent = hGL ? (PFNMAKECURRENT) GetProcAddress( hGL, "wglMakeCurrent") : NULL;
			if( !m_pMakeCurrent || !pGetCurrentDC || !pGetCurrentContext )
				return;

			m_hDC = pGetCurrentDC();
			m_hContext = pGetCurrentContext();
			m_bCAPTURED = m_hContext != NULL;
#else
			void *pEGL = dlopen( "libEGL.so.1", RTLD_NOW | RTLD_NOLOAD);
			PFNGETCURRENTDISPLAY pGetCurrentDisplay = pEGL ? (PFNGETCURRENTDISPLAY) dlsym( pEGL, "eglGetCurrentDisplay") : NULL;
			PFNGETCURRENTSURFACE pGetCurrentSurface = pEGL ? (PFNGETCURRENTSURFACE) dlsym( pEGL, "eglGetCurrentSurface") : NULL;
			PFNGETCURRENTCONTEXT pGetCurrentContext = pEGL ? (PFNGETCURRENTCONTEXT) dlsym( pEGL, "eglGetCurrentContext") : NULL;

			m_pMakeCurrent = pEGL ? (PFNMAKECURRENT) dlsym( pEGL, "eglMakeCurrent") : NULL;
			if( !m_pMakeCurrent || !pGetCurrentDisplay || !pGetCurrentSurface || !pGetCurrentContext )
				return;

			m_pDisplay = pGetCurrentDisplay();
			m_pDraw = pGetCurrentSurface(EGL_DRAW);
			m_pRead = pGetCurrentSurface(EGL_READ);
			m_pContext = pGetCurrentContext();
			m_bCAPTURED = m_pContext != NULL;
#endif
			Release();
		}

		void Acquire()
		{
			if(!m_bCAPTURED)
				return;

#ifdef _WIN32
			m_pMakeCurrent( m_hDC, m_hContext);
#else
			m_pMakeCurrent( m_pDisplay, m_pDraw, m_pRead, m_pContext);
#endif
		}

		void Release()
		{
			if(!m_bCAPTURED)
				return;

#ifdef _WIN32
			m_pMakeCurrent( NULL, NULL);
#else
			m_pMakeCurrent( m_pDisplay, NULL, NULL, NULL);
#endif
		}

	private:
#ifdef _WIN32
		typedef BOOL (WINAPI *PFNMAKECURRENT)( HDC, HGLRC);
		typedef HDC (WINAPI *PFNGETCURRENTDC)();
		typedef HGLRC (WINAPI *PFNGETCURRENTCONTEXT)();
#else
		enum { EGL_DRAW = 0x3059, EGL_READ = 0x305A };

		typedef unsigned int (*PFNMAKECURRENT)( void *, void *, void *, void *);
		typedef void *(*PFNGETCURRENTDISPLAY)();
		typedef void *(*PFNGETCURRENTSURFACE)( int);
		typedef void *(*PFNGETCURRENTCONTEXT)();
#endif

		BOOL m_bCAPTURED;
		PFNMAKECURRENT m_pMakeCurrent;

#ifdef _WIN32
		HDC m_hDC;
		HGLRC m_hContext;
#else
		void *m_pDisplay;
		void *m_pDraw;
		void *m_pRead;
		void *m_pContext;
#endif
	};

	// bgfx's callbacks: errors, and the screenshots that read the back buffer back.
	class CTCallbackBGFX : public bgfx::CallbackI
	{
	public:
		void fatal( const char *pFilePath, uint16_t nLine, bgfx::Fatal::Enum nCode, const char *pText) override
		{
			OutputDebugStringA(pText);
			OutputDebugStringA("\n");
			Log(pText);
			Log("\n");

			if( nCode != bgfx::Fatal::DebugCheck )
				abort();
		}

		void traceVargs( const char *pFilePath, uint16_t nLine, const char *pFormat, va_list vArgs) override
		{
			char vTEXT[1024];

			vsnprintf_s( vTEXT, sizeof(vTEXT), _TRUNCATE, pFormat, vArgs);
			OutputDebugStringA(vTEXT);
			Log(vTEXT);
		}

		// With TCLIENT_BGFX_LOG=<file>, bgfx's messages also go to that file.
		static void Log( const char *pText)
		{
			static FILE *pFILE = NULL;
			static BOOL bOPEN = FALSE;

			if(!bOPEN)
			{
				const char *pPATH = getenv("TCLIENT_BGFX_LOG");

				bOPEN = TRUE;
				if(pPATH)
					pFILE = fopen( pPATH, "w");
			}

			if(pFILE)
			{
				fputs( pText, pFILE);
				fflush(pFILE);
			}
		}

		void profilerBegin( const char *pName, uint32_t dwColor, const char *pFilePath, uint16_t nLine) override {}
		void profilerBeginLiteral( const char *pName, uint32_t dwColor, const char *pFilePath, uint16_t nLine) override {}
		void profilerEnd() override {}

		uint32_t cacheReadSize( uint64_t qwID) override { return 0; }
		bool cacheRead( uint64_t qwID, void *pData, uint32_t nSize) override { return false; }
		void cacheWrite( uint64_t qwID, const void *pData, uint32_t nSize) override {}

		void captureBegin( uint32_t nWidth, uint32_t nHeight, uint32_t nPitch, bgfx::TextureFormat::Enum nFormat, bool bFlipY) override {}
		void captureEnd() override {}
		void captureFrame( const void *pData, uint32_t nSize) override {}

		// A surface waiting for the next screenshot.
		void PushReadBack( CTSurfaceBGFX *pDEST)
		{
			std::lock_guard<std::mutex> lock(m_mutex);

			pDEST->AddRef();
			pDEST->BeginReadBack();
			m_vREADBACK.push_back(pDEST);
		}

		// The back buffer, B G R A: it goes to every waiting surface.
		void screenShot( const char *pFilePath, uint32_t nWidth, uint32_t nHeight, uint32_t nPitch, bgfx::TextureFormat::Enum nFormat, const void *pData, uint32_t nSize, bool bFlipY) override
		{
			std::deque<CTSurfaceBGFX *> vREADBACK;
			{
				std::lock_guard<std::mutex> lock(m_mutex);
				vREADBACK.swap(m_vREADBACK);
			}

			for( size_t i=0; i<vREADBACK.size(); i++)
			{
				CTSurfaceBGFX *pDEST = vREADBACK[i];
				UINT nWidth2 = TMin( nWidth, pDEST->m_vDESC.Width);
				UINT nHeight2 = TMin( nHeight, pDEST->m_vDESC.Height);
				UINT nDestPitch;
				BYTE *pBits = pDEST->GetBits(&nDestPitch);

				for( UINT y=0; y<nHeight2; y++)
				{
					const BYTE *pRow = (const BYTE *) pData + (bFlipY ? nHeight - 1 - y : y) * nPitch;
					EncodeFromBGRA( pDEST->m_vDESC.Format, pRow, nWidth2, 1, pBits + y * nDestPitch, nDestPitch);
				}

				pDEST->Touch();
				pDEST->EndReadBack();
				pDEST->Release();
			}
		}

	private:
		std::mutex m_mutex;
		std::deque<CTSurfaceBGFX *> m_vREADBACK;
	};

	CTCallbackBGFX& Callback()
	{
		static CTCallbackBGFX *pCALLBACK = new CTCallbackBGFX();
		return *pCALLBACK;
	}

#ifndef _WIN32
	// Saves B G R A pixels with stb_image_write (bmp, jpg, png).
	HRESULT SaveBGRA( LPCSTR pDestFile, D3DXIMAGE_FILEFORMAT nFormat, const BYTE *pBGRA, UINT nWidth, UINT nHeight)
	{
		std::vector<BYTE> vRGB( size_t(nWidth) * nHeight * 3);

		for( size_t i=0; i<size_t(nWidth) * nHeight; i++)
		{
			vRGB[i * 3] = pBGRA[i * 4 + 2];
			vRGB[i * 3 + 1] = pBGRA[i * 4 + 1];
			vRGB[i * 3 + 2] = pBGRA[i * 4];
		}

		CString strFILE = CTPath::Resolve(pDestFile);
		int nResult = 0;

		switch(nFormat)
		{
		case D3DXIFF_BMP	: nResult = stbi_write_bmp( strFILE, int(nWidth), int(nHeight), 3, &vRGB[0]); break;
		case D3DXIFF_JPG	: nResult = stbi_write_jpg( strFILE, int(nWidth), int(nHeight), 3, &vRGB[0], 90); break;
		case D3DXIFF_PNG	: nResult = stbi_write_png( strFILE, int(nWidth), int(nHeight), 3, &vRGB[0], int(nWidth * 3)); break;
		default				: return D3DERR_NOTAVAILABLE;
		}

		return nResult ? D3D_OK : E_FAIL;
	}
#else
	// Saves B G R A pixels with GDI+ (bmp, jpg, png).
	HRESULT SaveBGRA( LPCSTR pDestFile, D3DXIMAGE_FILEFORMAT nFormat, const BYTE *pBGRA, UINT nWidth, UINT nHeight)
	{
		const WCHAR *pMIME = NULL;

		switch(nFormat)
		{
		case D3DXIFF_BMP	: pMIME = L"image/bmp"; break;
		case D3DXIFF_JPG	: pMIME = L"image/jpeg"; break;
		case D3DXIFF_PNG	: pMIME = L"image/png"; break;
		default				: return D3DERR_NOTAVAILABLE;
		}

		Gdiplus::GdiplusStartupInput vINPUT;
		ULONG_PTR dwToken = 0;

		if( Gdiplus::GdiplusStartup( &dwToken, &vINPUT, NULL) != Gdiplus::Ok )
			return E_FAIL;

		HRESULT hr = E_FAIL;
		{
			UINT nCount = 0;
			UINT nSize = 0;
			CLSID vCLSID;
			BOOL bFound = FALSE;

			Gdiplus::GetImageEncodersSize( &nCount, &nSize);
			std::vector<BYTE> vBUF(nSize);
			Gdiplus::ImageCodecInfo *pCODEC = (Gdiplus::ImageCodecInfo *) (nSize ? &vBUF[0] : NULL);

			if( pCODEC && Gdiplus::GetImageEncoders( nCount, nSize, pCODEC) == Gdiplus::Ok )
				for( UINT i=0; i<nCount && !bFound; i++)
					if(!wcscmp( pCODEC[i].MimeType, pMIME))
					{
						vCLSID = pCODEC[i].Clsid;
						bFound = TRUE;
					}

			WCHAR vFILE[MAX_PATH];
			if( bFound && MultiByteToWideChar( CP_ACP, 0, pDestFile, -1, vFILE, MAX_PATH) )
			{
				Gdiplus::Bitmap vBITMAP( INT(nWidth), INT(nHeight), INT(nWidth * 4), PixelFormat32bppARGB, (BYTE *) pBGRA);

				if( vBITMAP.Save( vFILE, &vCLSID, NULL) == Gdiplus::Ok )
					hr = D3D_OK;
			}
		}

		Gdiplus::GdiplusShutdown(dwToken);
		return hr;
	}
#endif

	bgfx::FrameBufferHandle CTTextureBGFX::GetFrameBuffer( CTSurfaceBGFX *pDepth)
	{
		bgfx::TextureHandle hColor = GetTargetHandle();

		// A depth buffer of another size (the back buffer's) gets one of the render
		// target's size, kept by the render target.
		BOOL bFit = pDepth && pDepth->m_vDESC.Width == m_nWidth && pDepth->m_vDESC.Height == m_nHeight;
		UINT64 qwKey = pDepth ? (bFit ? UINT64(pDepth->m_dwSerial) : ~UINT64(0)) : 0;

		std::map< UINT64, bgfx::FrameBufferHandle>::iterator finder = m_mapFB.find(qwKey);
		if( finder != m_mapFB.end() )
			return (*finder).second;

		bgfx::TextureHandle vHANDLE[2] = { hColor, BGFX_INVALID_HANDLE };
		uint8_t nCount = 1;

		if(pDepth)
		{
			if(bFit)
				vHANDLE[1] = pDepth->GetDepthHandle();
			else
			{
				if(!m_pDEPTH)
					m_pDEPTH = new CTSurfaceBGFX( m_nWidth, m_nHeight, D3DFMT_D24S8, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT);

				vHANDLE[1] = m_pDEPTH->GetDepthHandle();
			}

			nCount = 2;
		}

		bgfx::FrameBufferHandle hFB = bgfx::createFrameBuffer( nCount, vHANDLE, false);
		m_mapFB[qwKey] = hFB;

		return hFB;
	}

	CTTextureBGFX::~CTTextureBGFX()
	{
		ClearFrameBuffers();
		if(bgfx::isValid(m_hTexture) && m_dwGeneration == g_dwGeneration && !IsTarget() &&
			m_nLevels == 1 && m_nHandleFormat == bgfx::TextureFormat::BGRA8 &&
			SpareSize(m_nWidth, m_nHeight, true))
		{
			std::lock_guard<std::mutex> lock(Pending().m_mutex);
			Pending().smallTextures.push_back({m_hTexture, m_nWidth, m_nHeight});
		}
		else
			DeferDestroy(Pending().m_vTEXTURE, m_hTexture, m_dwGeneration);

		if(m_pDEPTH)
			m_pDEPTH->Release();
	}

	HRESULT CTTextureBGFX::GetSurfaceLevel( UINT Level, CTSurface **ppSurface)
	{
		if( Level >= m_nLevels || !ppSurface )
			return D3DERR_INVALIDCALL;

		// One surface object per level, like D3D9, so the engine can compare them.
		std::lock_guard<std::mutex> lock(m_mutex);

		if(m_vSURFACE[Level])
			m_vSURFACE[Level]->m_nRef++;
		else
			m_vSURFACE[Level] = new CTSurfaceBGFX( this, Level);
		*ppSurface = m_vSURFACE[Level];

		return D3D_OK;
	}


	// Vertex and index buffers. A buffer that changes often (D3DUSAGE_DYNAMIC, or
	// rewritten after its upload more than a few times) is copied into a
	// transient buffer at each draw call instead of being uploaded.
	template< class BASE, class DESC > class TBufferBGFX : public BASE
	{
	public:
		TBufferBGFX( UINT nLength, const DESC& vDESC)
			: m_nRef(1), m_vDATA(nLength), m_vDESC(vDESC), m_bDirty(TRUE), m_nUpload(0)
		{
			m_bDynamic = (vDESC.Usage & D3DUSAGE_DYNAMIC) ? TRUE : FALSE;
		}

		ULONG AddRef() override { return InterlockedIncrement(&m_nRef); }

		ULONG Release() override
		{
			ULONG nRef = InterlockedDecrement(&m_nRef);

			if(!nRef)
				delete this;

			return nRef;
		}

		HRESULT GetDesc( DESC *pDesc) override
		{
			if(!pDesc)
				return D3DERR_INVALIDCALL;
			*pDesc = m_vDESC;

			return D3D_OK;
		}

		HRESULT Lock( UINT OffsetToLock, UINT SizeToLock, void **ppbData, DWORD Flags) override
		{
			if( !ppbData || OffsetToLock > m_vDATA.size() )
				return D3DERR_INVALIDCALL;
			*ppbData = m_vDATA.empty() ? NULL : &m_vDATA[OffsetToLock];

			if(!(Flags & D3DLOCK_READONLY))
			{
				if( !m_bDirty && m_nUpload >= 4 )
					m_bDynamic = TRUE;

				m_bDirty = TRUE;

				// Like D3D9, a size of 0 locks the buffer to its end.
				UINT nEnd = SizeToLock ? OffsetToLock + SizeToLock : UINT(m_vDATA.size());
				OnWrite( OffsetToLock, nEnd < m_vDATA.size() ? nEnd : UINT(m_vDATA.size()));
			}

			return D3D_OK;
		}

		HRESULT Unlock() override { return D3D_OK; }

		// The bytes nBegin to nEnd may have been written.
		virtual void OnWrite( UINT nBegin, UINT nEnd) {}

	public:
		LONG m_nRef;
		std::vector<BYTE> m_vDATA;
		DESC m_vDESC;

		BOOL m_bDynamic;
		BOOL m_bDirty;
		UINT m_nUpload;
	};

	class CTVertexBufferBGFX : public TBufferBGFX< CTVertexBuffer, D3DVERTEXBUFFER_DESC>
	{
	public:
		CTVertexBufferBGFX( UINT nLength, const D3DVERTEXBUFFER_DESC& vDESC) : TBufferBGFX( nLength, vDESC) {}

		~CTVertexBufferBGFX()
		{
			ClearHandles();

			std::map< UINT64, TDYNAMIC>::iterator it;
			for( it = m_mapDYNAMIC.begin(); it != m_mapDYNAMIC.end(); it++)
				DeferDestroy( Pending().m_vDVB, (*it).second.m_hBuffer, (*it).second.m_dwGeneration);
		}

		// A buffer that changes keeps one GPU copy per vertex layout, updated with the bytes
		// written since. bgfx applies updates before the draws of a frame, so a copy already
		// drawn from in this frame can not change: FALSE then, and the draw copies its
		// vertices into a transient buffer.
		BOOL GetDynamicHandle( UINT64 qwLayout, const bgfx::VertexLayout& vLayout, UINT nStride, bgfx::DynamicVertexBufferHandle *pHandle)
		{
			UINT nCount = UINT(m_vDATA.size() / nStride);
			TDYNAMIC& vDYN = m_mapDYNAMIC[qwLayout];

			if( !bgfx::isValid(vDYN.m_hBuffer) || vDYN.m_dwGeneration != g_dwGeneration )
			{
				if(!nCount)
					return FALSE;

				vDYN.m_hBuffer = bgfx::createDynamicVertexBuffer( bgfx::copy( &m_vDATA[0], nCount * nStride), vLayout);
				vDYN.m_dwGeneration = g_dwGeneration;
				vDYN.m_nBegin = vDYN.m_nEnd = 0;
				g_vPERF.m_nBufCreate++;

				if(!bgfx::isValid(vDYN.m_hBuffer))
					return FALSE;
			}
			else if( vDYN.m_nBegin < vDYN.m_nEnd )
			{
				if( vDYN.m_dwFrame == g_dwFrame )
					return FALSE;

				UINT nFirst = vDYN.m_nBegin / nStride;
				UINT nLast = TMin( nCount, (vDYN.m_nEnd + nStride - 1) / nStride);

				if( nFirst < nLast )
				{
					bgfx::update( vDYN.m_hBuffer, nFirst, bgfx::copy( &m_vDATA[nFirst * nStride], (nLast - nFirst) * nStride));
					g_vPERF.m_qwUpdate += (nLast - nFirst) * nStride;
				}

				vDYN.m_nBegin = vDYN.m_nEnd = 0;
			}

			vDYN.m_dwFrame = g_dwFrame;
			*pHandle = vDYN.m_hBuffer;

			return TRUE;
		}

		void OnWrite( UINT nBegin, UINT nEnd) override
		{
			std::map< UINT64, TDYNAMIC>::iterator it;

			for( it = m_mapDYNAMIC.begin(); it != m_mapDYNAMIC.end(); it++)
			{
				TDYNAMIC& vDYN = (*it).second;

				if( vDYN.m_nBegin < vDYN.m_nEnd )
				{
					vDYN.m_nBegin = TMin( vDYN.m_nBegin, nBegin);
					vDYN.m_nEnd = TMax( vDYN.m_nEnd, nEnd);
				}
				else
				{
					vDYN.m_nBegin = nBegin;
					vDYN.m_nEnd = nEnd;
				}
			}
		}

		// The bgfx buffer of the data seen through a vertex layout.
		bgfx::VertexBufferHandle GetHandle( UINT64 qwLayout, const bgfx::VertexLayout& vLayout)
		{
			if(m_bDirty)
			{
				ClearHandles();
				m_bDirty = FALSE;
				m_nUpload++;
			}

			std::map< UINT64, std::pair< bgfx::VertexBufferHandle, DWORD> >::iterator finder = m_mapHANDLE.find(qwLayout);
			if( finder != m_mapHANDLE.end() && (*finder).second.second == g_dwGeneration )
				return (*finder).second.first;

			bgfx::VertexBufferHandle hBuffer = bgfx::createVertexBuffer( bgfx::copy( &m_vDATA[0], uint32_t(m_vDATA.size())), vLayout);
			g_vPERF.m_nBufCreate++;
			m_mapHANDLE[qwLayout] = std::make_pair( hBuffer, g_dwGeneration);

			return hBuffer;
		}

	private:
		void ClearHandles()
		{
			std::map< UINT64, std::pair< bgfx::VertexBufferHandle, DWORD> >::iterator it;

			for( it = m_mapHANDLE.begin(); it != m_mapHANDLE.end(); it++)
				DeferDestroy( Pending().m_vVB, (*it).second.first, (*it).second.second);

			m_mapHANDLE.clear();
		}

		std::map< UINT64, std::pair< bgfx::VertexBufferHandle, DWORD> > m_mapHANDLE;

		// The bytes m_nBegin to m_nEnd changed since the last update.
		struct TDYNAMIC
		{
			bgfx::DynamicVertexBufferHandle m_hBuffer = BGFX_INVALID_HANDLE;
			DWORD m_dwGeneration = 0;
			DWORD m_dwFrame = 0;
			UINT m_nBegin = 0;
			UINT m_nEnd = 0;
		};

		std::map< UINT64, TDYNAMIC> m_mapDYNAMIC;
	};

	class CTIndexBufferBGFX : public TBufferBGFX< CTIndexBuffer, D3DINDEXBUFFER_DESC>
	{
	public:
		CTIndexBufferBGFX( UINT nLength, const D3DINDEXBUFFER_DESC& vDESC)
			: TBufferBGFX( nLength, vDESC), m_hBuffer(BGFX_INVALID_HANDLE), m_dwGeneration(0) {}

		~CTIndexBufferBGFX()
		{
			DeferDestroy( Pending().m_vIB, m_hBuffer, m_dwGeneration);
		}

		BOOL Is32() { return m_vDESC.Format == D3DFMT_INDEX32; }

		bgfx::IndexBufferHandle GetHandle()
		{
			if( !m_bDirty && bgfx::isValid(m_hBuffer) && m_dwGeneration == g_dwGeneration )
				return m_hBuffer;

			DeferDestroy( Pending().m_vIB, m_hBuffer, m_dwGeneration);
			m_hBuffer = bgfx::createIndexBuffer( bgfx::copy( &m_vDATA[0], uint32_t(m_vDATA.size())), Is32() ? BGFX_BUFFER_INDEX32 : BGFX_BUFFER_NONE);
			g_vPERF.m_nBufCreate++;
			m_dwGeneration = g_dwGeneration;
			m_bDirty = FALSE;
			m_nUpload++;

			return m_hBuffer;
		}

	private:
		bgfx::IndexBufferHandle m_hBuffer;
		DWORD m_dwGeneration;
	};


	// The bgfx vertex layout of an FVF code, and the emulation shader variant it needs.
	struct TLAYOUT
	{
		bgfx::VertexLayout m_vLayout;
		DWORD m_dwShader;
		BOOL m_bValid;
	};

	TLAYOUT MakeLayout( DWORD dwFVF, UINT nStride)
	{
		TLAYOUT vResult;
		UINT nSize = 0;

		vResult.m_bValid = TRUE;
		vResult.m_dwShader = 0;
		vResult.m_vLayout.begin();

		switch( dwFVF & D3DFVF_POSITION_MASK )
		{
		case D3DFVF_XYZ		:
			vResult.m_vLayout.add( bgfx::Attrib::Position, 3, bgfx::AttribType::Float);
			nSize += 12;
			break;

		case D3DFVF_XYZRHW	:
			vResult.m_vLayout.add( bgfx::Attrib::Position, 4, bgfx::AttribType::Float);
			vResult.m_dwShader |= 1;
			nSize += 16;
			break;

		case D3DFVF_XYZB1	:
		case D3DFVF_XYZB2	:
		case D3DFVF_XYZB3	:
		case D3DFVF_XYZB4	:
		case D3DFVF_XYZB5	:
			{
				UINT nBetas = ((dwFVF & D3DFVF_POSITION_MASK) - D3DFVF_XYZB1) / 2 + 1;

				vResult.m_vLayout.add( bgfx::Attrib::Position, 3, bgfx::AttribType::Float);
				nSize += 12;

				if( dwFVF & D3DFVF_LASTBETA_UBYTE4 )
				{
					// The weights, then the matrix indices in the last beta.
					if( nBetas > 1 )
						vResult.m_vLayout.add( bgfx::Attrib::Weight, uint8_t(TMin( nBetas - 1, 4U)), bgfx::AttribType::Float);

					if( nBetas > 5 )
						vResult.m_vLayout.skip( uint8_t((nBetas - 5) * 4));

					vResult.m_vLayout.add( bgfx::Attrib::Indices, 4, bgfx::AttribType::Uint8, true);
					vResult.m_dwShader |= 2;
				}
				else
				{
					// Weights without indices: drawn with world matrix 0.
					vResult.m_vLayout.skip( uint8_t(nBetas * 4));
				}

				nSize += nBetas * 4;
			}

			break;

		default	:
			vResult.m_bValid = FALSE;
			return vResult;
		}

		if( dwFVF & D3DFVF_NORMAL )
		{
			vResult.m_vLayout.add( bgfx::Attrib::Normal, 3, bgfx::AttribType::Float);
			vResult.m_dwShader |= 1 << 2;
			nSize += 12;
		}

		if( dwFVF & D3DFVF_PSIZE )
		{
			vResult.m_vLayout.skip(4);
			nSize += 4;
		}

		if( dwFVF & D3DFVF_DIFFUSE )
		{
			vResult.m_vLayout.add( bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true);
			vResult.m_dwShader |= 1 << 3;
			nSize += 4;
		}

		if( dwFVF & D3DFVF_SPECULAR )
		{
			vResult.m_vLayout.skip(4);
			nSize += 4;
		}

		UINT nTexCount = (dwFVF & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;

		for( UINT i=0; i<nTexCount; i++)
		{
			UINT nCoords = 2;

			switch( (dwFVF >> (i * 2 + 16)) & 3 )
			{
			case D3DFVF_TEXTUREFORMAT1	: nCoords = 1; break;
			case D3DFVF_TEXTUREFORMAT3	: nCoords = 3; break;
			case D3DFVF_TEXTUREFORMAT4	: nCoords = 4; break;
			}

			if( i < 2 && nCoords == 2 )
				vResult.m_vLayout.add( i ? bgfx::Attrib::TexCoord1 : bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float);
			else
				vResult.m_vLayout.skip( uint8_t(nCoords * 4));

			nSize += nCoords * 4;
		}

		vResult.m_dwShader |= TMin( nTexCount, 2U) << 4;

		if( nStride > nSize )
			vResult.m_vLayout.skip( uint8_t(nStride - nSize));
		vResult.m_vLayout.end();

		return vResult;
	}

	UINT GetDeclTypeSize( BYTE bType)
	{
		switch(bType)
		{
		case D3DDECLTYPE_FLOAT1		: return 4;
		case D3DDECLTYPE_FLOAT2		: return 8;
		case D3DDECLTYPE_FLOAT3		: return 12;
		case D3DDECLTYPE_FLOAT4		: return 16;
		case D3DDECLTYPE_D3DCOLOR	:
		case D3DDECLTYPE_UBYTE4		:
		case D3DDECLTYPE_UBYTE4N	:
		case D3DDECLTYPE_SHORT2		:
		case D3DDECLTYPE_SHORT2N	:
		case D3DDECLTYPE_USHORT2N	:
		case D3DDECLTYPE_UDEC3		:
		case D3DDECLTYPE_DEC3N		:
		case D3DDECLTYPE_FLOAT16_2	: return 4;
		case D3DDECLTYPE_SHORT4		:
		case D3DDECLTYPE_SHORT4N	:
		case D3DDECLTYPE_USHORT4N	:
		case D3DDECLTYPE_FLOAT16_4	: return 8;
		}

		return 0;
	}

	// A vertex declaration: its elements, and the bgfx layout of each stream for the
	// strides it is drawn with. The terrain draws its positions, colors and texture
	// coordinates from three streams.
	class CTVertexDeclBGFX : public IDirect3DVertexDeclaration9
	{
	public:
		CTVertexDeclBGFX( const D3DVERTEXELEMENT9 *pElements)
			: m_nRef(1), m_dwSerial(DWORD(InterlockedIncrement(&s_nSerial))), m_dwStreams(0)
		{
			BOOL bPosition = FALSE;
			BOOL bRHW = FALSE;
			BOOL bIndices = FALSE;
			UINT nTexCount = 0;

			m_vMAIN.m_dwShader = 0;

			for( ; pElements->Stream != 0xFF; pElements++)
			{
				m_vELEMENT.push_back(*pElements);
				m_dwStreams |= 1 << (pElements->Stream & 0x1F);

				switch(pElements->Usage)
				{
				case D3DDECLUSAGE_POSITION		: bPosition = TRUE; break;
				case D3DDECLUSAGE_POSITIONT		: bRHW = TRUE; break;
				case D3DDECLUSAGE_BLENDINDICES	: bIndices = TRUE; break;
				case D3DDECLUSAGE_NORMAL		: m_vMAIN.m_dwShader |= 1 << 2; break;
				case D3DDECLUSAGE_COLOR			:
					if(!pElements->UsageIndex)
						m_vMAIN.m_dwShader |= 1 << 3;

					break;

				case D3DDECLUSAGE_TEXCOORD		:
					if( pElements->UsageIndex < 2 && pElements->Type == D3DDECLTYPE_FLOAT2 )
						nTexCount = TMax( nTexCount, UINT(pElements->UsageIndex) + 1);

					break;
				}
			}

			// Pretransformed vertices have no lighting, so no variant with normals.
			if(bRHW)
				m_vMAIN.m_dwShader = (m_vMAIN.m_dwShader & ~(1 << 2)) | 1;
			else if(bIndices)
				m_vMAIN.m_dwShader |= 2;

			m_vMAIN.m_dwShader |= nTexCount << 4;
			m_vMAIN.m_bValid = (bPosition || bRHW) && m_dwStreams < (1 << 4);
		}


		STDMETHOD_(ULONG, AddRef)() override
		{
			return ULONG(InterlockedIncrement(&m_nRef));
		}

		STDMETHOD_(ULONG, Release)() override
		{
			LONG nRef = InterlockedDecrement(&m_nRef);

			if(!nRef)
				delete this;

			return ULONG(nRef);
		}


		STDMETHOD(GetDeclaration)( D3DVERTEXELEMENT9 *pElement, UINT *pNumElements) override
		{
			if(!pNumElements)
				return D3DERR_INVALIDCALL;

			if(pElement)
			{
				D3DVERTEXELEMENT9 vEND = D3DDECL_END();

				for( size_t i=0; i<m_vELEMENT.size(); i++)
					pElement[i] = m_vELEMENT[i];
				pElement[m_vELEMENT.size()] = vEND;
			}

			*pNumElements = UINT(m_vELEMENT.size() + 1);
			return D3D_OK;
		}

		// The layout of one stream of the declaration.
		TLAYOUT& GetLayout( UINT nStream, UINT nStride)
		{
			DWORD dwKey = nStream | (nStride << 8);
			std::map< DWORD, TLAYOUT>::iterator finder = m_mapLAYOUT.find(dwKey);

			if( finder != m_mapLAYOUT.end() )
				return (*finder).second;

			std::vector<D3DVERTEXELEMENT9> vSTREAM;
			TLAYOUT vResult;
			UINT nPos = 0;

			for( size_t i=0; i<m_vELEMENT.size(); i++)
				if( m_vELEMENT[i].Stream == nStream )
				{
					size_t j = vSTREAM.size();

					vSTREAM.push_back(m_vELEMENT[i]);
					for( ; j > 0 && vSTREAM[j - 1].Offset > vSTREAM[j].Offset; j--)
						std::swap( vSTREAM[j - 1], vSTREAM[j]);
				}

			vResult.m_dwShader = m_vMAIN.m_dwShader;
			vResult.m_bValid = TRUE;
			vResult.m_vLayout.begin();

			for( size_t i=0; i<vSTREAM.size() && vResult.m_bValid; i++)
			{
				D3DVERTEXELEMENT9& vElement = vSTREAM[i];
				UINT nSize = GetDeclTypeSize(vElement.Type);

				if( !nSize || vElement.Offset < nPos )
				{
					vResult.m_bValid = FALSE;
					break;
				}

				if( vElement.Offset > nPos )
					vResult.m_vLayout.skip( uint8_t(vElement.Offset - nPos));
				nPos = vElement.Offset + nSize;

				bgfx::Attrib::Enum nAttrib = bgfx::Attrib::Count;
				switch(vElement.Usage)
				{
				case D3DDECLUSAGE_POSITION		:
				case D3DDECLUSAGE_POSITIONT		: nAttrib = bgfx::Attrib::Position; break;
				case D3DDECLUSAGE_NORMAL		: nAttrib = bgfx::Attrib::Normal; break;
				case D3DDECLUSAGE_BLENDWEIGHT	: nAttrib = bgfx::Attrib::Weight; break;
				case D3DDECLUSAGE_BLENDINDICES	: nAttrib = bgfx::Attrib::Indices; break;
				case D3DDECLUSAGE_COLOR			:
					if(!vElement.UsageIndex)
						nAttrib = bgfx::Attrib::Color0;

					break;

				case D3DDECLUSAGE_TEXCOORD		:
					if( vElement.UsageIndex < 2 && vElement.Type == D3DDECLTYPE_FLOAT2 )
						nAttrib = vElement.UsageIndex ? bgfx::Attrib::TexCoord1 : bgfx::Attrib::TexCoord0;

					break;
				}

				switch( nAttrib == bgfx::Attrib::Count ? 0xFF : vElement.Type )
				{
				case D3DDECLTYPE_FLOAT1		:
				case D3DDECLTYPE_FLOAT2		:
				case D3DDECLTYPE_FLOAT3		:
				case D3DDECLTYPE_FLOAT4		: vResult.m_vLayout.add( nAttrib, uint8_t(nSize / 4), bgfx::AttribType::Float); break;

				// The emulation shader reads blend indices as normalized bytes.
				case D3DDECLTYPE_D3DCOLOR	:
				case D3DDECLTYPE_UBYTE4		:
				case D3DDECLTYPE_UBYTE4N	: vResult.m_vLayout.add( nAttrib, 4, bgfx::AttribType::Uint8, true); break;
				case D3DDECLTYPE_SHORT2		: vResult.m_vLayout.add( nAttrib, 2, bgfx::AttribType::Int16); break;
				case D3DDECLTYPE_SHORT2N	: vResult.m_vLayout.add( nAttrib, 2, bgfx::AttribType::Int16, true); break;
				case D3DDECLTYPE_SHORT4		: vResult.m_vLayout.add( nAttrib, 4, bgfx::AttribType::Int16); break;
				case D3DDECLTYPE_SHORT4N	: vResult.m_vLayout.add( nAttrib, 4, bgfx::AttribType::Int16, true); break;
				case D3DDECLTYPE_FLOAT16_2	: vResult.m_vLayout.add( nAttrib, 2, bgfx::AttribType::Half); break;
				case D3DDECLTYPE_FLOAT16_4	: vResult.m_vLayout.add( nAttrib, 4, bgfx::AttribType::Half); break;
				default						: vResult.m_vLayout.skip( uint8_t(nSize)); break;
				}
			}

			if( nStride < nPos )
				vResult.m_bValid = FALSE;
			else if( nStride > nPos )
				vResult.m_vLayout.skip( uint8_t(nStride - nPos));
			vResult.m_vLayout.end();

			return m_mapLAYOUT[dwKey] = vResult;
		}

	public:
		LONG m_nRef;
		DWORD m_dwSerial;
		DWORD m_dwStreams;

		std::vector<D3DVERTEXELEMENT9> m_vELEMENT;
		std::map< DWORD, TLAYOUT> m_mapLAYOUT;

		// The shader variant of the whole declaration.
		TLAYOUT m_vMAIN;

		static LONG s_nSerial;
	};

	LONG CTVertexDeclBGFX::s_nSerial = 0;

	UINT GetVertexCount( D3DPRIMITIVETYPE nType, UINT nCount)
	{
		switch(nType)
		{
		case D3DPT_POINTLIST		: return nCount;
		case D3DPT_LINELIST			: return nCount * 2;
		case D3DPT_LINESTRIP		: return nCount + 1;
		case D3DPT_TRIANGLELIST		: return nCount * 3;
		case D3DPT_TRIANGLESTRIP	:
		case D3DPT_TRIANGLEFAN		: return nCount + 2;
		}

		return 0;
	}


	class CTRenderDeviceBGFX : public CTRenderDevice, public TWorldEffects
	{
	public:
		CTRenderDeviceBGFX( HWND hWnd, const D3DPRESENT_PARAMETERS& vPresent, const D3DCAPS9& vCaps)
			: m_pDUMP(NULL), m_pDumpData(NULL), m_nDumpCount(0), m_nDumpStride(0), m_nDumpPrims(0), m_vPRESENT(vPresent), m_vCAPS(vCaps), m_bREADY(FALSE), m_pVDECL(NULL), m_dwFVF(0)
		{
			m_pBACKBUF = new CTSurfaceBGFX( vPresent.BackBufferWidth, vPresent.BackBufferHeight, D3DFMT_X8R8G8B8, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT);
			m_pZBUF = new CTSurfaceBGFX( vPresent.BackBufferWidth, vPresent.BackBufferHeight, vPresent.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT);
			m_pRTARGET = m_pBACKBUF;
			m_pRTARGET->AddRef();
			m_pDEPTH = m_pZBUF;
			m_pDEPTH->AddRef();

			ZeroMemory( m_pTEXTURE, sizeof(m_pTEXTURE));
			ZeroMemory( m_vSTREAM, sizeof(m_vSTREAM));
			m_pINDEX = NULL;

			ResetStates();
			ResetViewport();

			bgfx::Init vINIT;
			vINIT.type = bgfx::RendererType::Count;
			vINIT.swapChain.nwh = hWnd;

			vINIT.type = ChooseRenderer(vINIT);

#ifndef _WIN32
			// Elsewhere the window is SDL's (hWnd): bgfx draws in its Wayland surface or X11
			// window. bgfx picks the renderer (Vulkan, or OpenGL 4.3 and up).
			SDL_PropertiesID nPROPS = SDL_GetWindowProperties((SDL_Window *) hWnd);
			void *pSURFACE = SDL_GetPointerProperty( nPROPS, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, NULL);

			if(pSURFACE)
			{
				vINIT.swapChain.ndt = SDL_GetPointerProperty( nPROPS, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, NULL);
				vINIT.swapChain.nwh = pSURFACE;
				vINIT.platformData.type = bgfx::NativeWindowHandleType::Wayland;
			}
			else
			{
				vINIT.swapChain.ndt = SDL_GetPointerProperty( nPROPS, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
				vINIT.swapChain.nwh = (void *) (uintptr_t) SDL_GetNumberProperty( nPROPS, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
			}
#endif
			vINIT.swapChain.width = vPresent.BackBufferWidth;
			vINIT.swapChain.height = vPresent.BackBufferHeight;
			vINIT.reset = GetResetFlags(vPresent);
			vINIT.callback = &Callback();
			vINIT.limits.maxTransientVbSize = 64 << 20;
			vINIT.limits.maxTransientIbSize = 16 << 20;
			m_vSWAPCHAIN = vINIT.swapChain;

			g_dwGeneration++;
			m_bREADY = bgfx::init(vINIT);

			if(m_bREADY)
			{
				if( bgfx::getRendererType() == bgfx::RendererType::OpenGL )
					m_vGL.Capture();

				InitPipeline();
				InitEffects();
			}
		}

		// Settings/BGFXRenderer (Auto, D3D11, D3D12, WARP11, WARP12, Vulkan or OpenGL), or the TCLIENT_RENDERER
		// environment variable over it. Auto, or a renderer this system lacks, lets bgfx choose.
		static bgfx::RendererType::Enum ChooseRenderer(bgfx::Init& init)
		{
			const char *pRENDERER = getenv("TCLIENT_RENDERER");

			if(!pRENDERER)
				pRENDERER = g_strRENDERER.c_str();

#ifdef _WIN32
			if(!_stricmp(pRENDERER, "WARP11") || !_stricmp(pRENDERER, "WARP12"))
			{
				init.vendorId = BGFX_PCI_ID_SOFTWARE_RASTERIZER;
				pRENDERER = !_stricmp(pRENDERER, "WARP11") ? "D3D11" : "D3D12";
			}
#else
			// WSL's GPU is reached through Mesa's D3D12 OpenGL driver; its Vulkan is the CPU's.
			if( (!*pRENDERER || !_stricmp( pRENDERER, "auto")) && !access( "/dev/dxg", F_OK) )
				pRENDERER = "opengl";
#endif

			static const struct { const char *m_pName; bgfx::RendererType::Enum m_nType; } vNAME[] = {
				{ "d3d11", bgfx::RendererType::Direct3D11 },
				{ "d3d12", bgfx::RendererType::Direct3D12 },
				{ "vulkan", bgfx::RendererType::Vulkan },
				{ "opengl", bgfx::RendererType::OpenGL }};

			bgfx::RendererType::Enum vTYPE[bgfx::RendererType::Count];
			uint8_t nCount = bgfx::getSupportedRenderers( bgfx::RendererType::Count, vTYPE);

			for( size_t i=0; i<sizeof(vNAME) / sizeof(vNAME[0]); i++)
				if(!_stricmp( pRENDERER, vNAME[i].m_pName))
					for( uint8_t j=0; j<nCount; j++)
						if( vTYPE[j] == vNAME[i].m_nType )
							return vTYPE[j];

			return bgfx::RendererType::Count;
		}

		~CTRenderDeviceBGFX()
		{
			if(m_pFrameCSV)
				fclose(m_pFrameCSV);
			for( int i=0; i<TEXTURE_STAGES; i++)
				if(m_pTEXTURE[i])
					m_pTEXTURE[i]->Release();

			for( int i=0; i<STREAMS; i++)
				if(m_vSTREAM[i].m_pVB)
					m_vSTREAM[i].m_pVB->Release();

			if(m_pINDEX)
				m_pINDEX->Release();

			if(m_pVDECL)
				m_pVDECL->Release();

			m_pRTARGET->Release();
			if(m_pDEPTH)
				m_pDEPTH->Release();
			m_pBACKBUF->Release();
			m_pZBUF->Release();

			if(m_bREADY)
			{
				ShutdownEffects();
				FlushDestroy(true);

				std::map< DWORD, bgfx::ProgramHandle>::iterator it;
				for( it = m_mapPROGRAM.begin(); it != m_mapPROGRAM.end(); it++)
					bgfx::destroy((*it).second);

				for( size_t i=0; i<m_vSHADER.size(); i++)
					bgfx::destroy(m_vSHADER[i]);

				for( size_t i=0; i<m_vUNIFORM.size(); i++)
					bgfx::destroy(m_vUNIFORM[i]);

				m_vGL.Acquire();
				bgfx::shutdown();
			}

			// Handles of this device are gone with it.
			g_dwGeneration++;
		}

		BOOL IsReady() { return m_bREADY; }

		ULONG Release() override { delete this; return 0; }

		HRESULT TestCooperativeLevel() override { return D3D_OK; }
		UINT GetAvailableTextureMem() override { return 0x7FF00000; }
		HRESULT GetDeviceCaps( D3DCAPS9 *pCaps) override { *pCaps = m_vCAPS; return D3D_OK; }

		HRESULT Reset( D3DPRESENT_PARAMETERS *pPresentationParameters) override
		{
			if(!pPresentationParameters)
				return D3DERR_INVALIDCALL;
			const UINT w = pPresentationParameters->BackBufferWidth;
			const UINT h = pPresentationParameters->BackBufferHeight;
			const auto limit = bgfx::getCaps()->limits.maxTextureSize;
			if(!w || !h || w > limit || h > limit)
				return D3DERR_INVALIDCALL;

			auto next = m_vSWAPCHAIN;
			next.width = w;
			next.height = h;
			const bool resize = w != m_vSWAPCHAIN.width || h != m_vSWAPCHAIN.height;
			const bool sync = resize && m_nRenderer == bgfx::RendererType::Direct3D12;
			if(sync)
			{
				char line[160];
				sprintf_s(line, "DX12 reset frame=%u %ux%u -> %ux%u\n", unsigned(g_dwFrame),
					m_vSWAPCHAIN.width, m_vSWAPCHAIN.height, w, h);
				CTCallbackBGFX::Log(line);
				// A minimized window can skip Present. Never remap queued draws
				// to the new back buffer when bgfx::reset clears view bindings.
				if(m_bViewOpen)
					bgfx::frame(BGFX_FRAME_FLUSH);
				bgfx::tclientResizeResult() = S_OK;
			}
			bgfx::reset(GetResetFlags(*pPresentationParameters), &next);
			if(sync)
			{
				// Submit the resize alone. preReset drains the GPU queue before
				// the old scene is retired. No blank frame is presented.
				bgfx::frame(BGFX_FRAME_FLUSH);
				const HRESULT hr = bgfx::tclientResizeResult();
				if(FAILED(hr))
				{
					bgfx::reset(GetResetFlags(m_vPRESENT), &m_vSWAPCHAIN);
					m_bViewOpen = FALSE;
					m_nView = 0;
					return hr;
				}
			}
			if(resize)
				ReleaseScreenTargets();
			m_vPRESENT = *pPresentationParameters;
			m_vSWAPCHAIN = next;

			m_pBACKBUF->m_vDESC.Width = w;
			m_pBACKBUF->m_vDESC.Height = h;
			m_pBACKBUF->m_vDATA.clear();
			// A depth surface owns a lazy GPU texture. Its serial is also the
			// cache key in CTTextureBGFX::GetFrameBuffer. Replace both together.
			if(resize || m_pZBUF->m_vDESC.Format != m_vPRESENT.AutoDepthStencilFormat)
			{
				m_pZBUF->Release();
				m_pZBUF = new CTSurfaceBGFX(w, h, m_vPRESENT.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT);
			}
			else
				m_pZBUF->m_vDATA.clear();
			SetDepthStencilSurface(m_pZBUF);
			SetRenderTarget(0, m_pBACKBUF);
			m_bViewOpen = FALSE;
			m_nView = 0;

			// Like D3D9, a reset returns every state to its default.
			ResetStates();
			ResetViewport();

			return D3D_OK;
		}

		HRESULT Present( const RECT *pSourceRect, const RECT *pDestRect, HWND hDestWindowOverride, const RGNDATA *pDirtyRegion) override
		{
			const bool profile = TPerfLaps().m_bEnabled;
			if(profile)
			{
				bgfx::dbgTextClear();
				bgfx::dbgTextPrintf( 1, 1, 0x0f, "bgfx %s - 3c-5 | views %u draws %u (fast %u) skipped %u | test %d",
					bgfx::getRendererName(bgfx::getRendererType()), m_nView + 1, m_nDraws, m_nFastDraws, m_nSkipped, m_nPerfTest);
				bgfx::dbgTextPrintf( 1, 2, 0x0f, "%s", m_vPERFSHOW.m_vLINE[0]);
				bgfx::dbgTextPrintf( 1, 3, 0x0f, "%s", m_vPERFSHOW.m_vLINE[1]);
				bgfx::dbgTextPrintf( 1, 4, 0x0f, "%s", m_vPERFSHOW.m_vLINE[2]);
				bgfx::dbgTextPrintf( 1, 5, 0x0f, "%s", m_vPERFSHOW.m_vLINE[3]);
				bgfx::dbgTextPrintf( 1, 6, 0x0f, "%s", m_vPERFSHOW.m_vLINE[4]);
			}

			// View 0 is the first one of the frame: make sure the back buffer is cleared even
			// when the engine draws nothing.
			bgfx::touch(0);
			m_uiPrepared = m_nRenderer == bgfx::RendererType::Direct3D12 && PrepareUiTile();
			TPERF_LAP("wnd post");
			PaceFrame();
			int64_t nSubmit = (profile || m_pFrameCSV) ? bx::getHPCounter() : 0;
			m_vGL.Acquire();
			const uint32_t submitted = bgfx::frame();
			m_vGL.Release();
			if(profile || m_pFrameCSV)
				UpdatePerf(nSubmit,submitted);
			if(m_pFrameCSV)
				AdvanceCapture();
			else
				bgfx::tclientUploads() = bgfx::TClientUploads{};
			m_nTextureBindings = m_nUVBuilds = 0;
			m_uiQuads = 0;
			g_vPERF.m_nTexUpload = 0;
			g_vPERF.m_nBufCreate = 0;
			g_vPERF.m_qwTransient = 0;
			g_vPERF.m_qwUpdate = 0;

			// The next frame's laps start here: bgfx::frame is shown on its own.
			TPerfLap(-1);

			FlushDestroy();
			g_dwFrame++;
			m_nView = 0;
			m_bViewOpen = FALSE;
			m_nDraws = 0;
			m_nFastDraws = 0;
			m_nSkipped = 0;
			// The diagnostic flag files are looked for once a second, not every frame.
			DWORD dwNow = GetTickCount();
			BOOL bPoll = dwNow - m_dwFlagPoll >= 1000;

			if(bPoll)
				m_dwFlagPoll = dwNow;
			UpdateDump(bPoll);

			if(bPoll)
			{
				char vPATH[MAX_PATH];
				char vFILE[MAX_PATH];

				GetTempPathA( MAX_PATH, vPATH);
				sprintf_s( vFILE, "%stclient-bgfx-highlight.flag", vPATH);
				FILE *pFLAG = NULL;

				m_nHighlight = 0;
				if( (pFLAG = TFileOpen( vFILE, "r")) != NULL )
				{
					if( fscanf_s( pFLAG, "%d", &m_nHighlight) != 1 )
						m_nHighlight = 1;
					fclose(pFLAG);
				}
				m_bHighlight = m_nHighlight > 0;

				// Diagnostics: %TEMP%\tclient-bgfx-test.flag holds performance tests (bits): 1 a 1x1
				// scissor (no pixels), 2 no anisotropy, 4 no skinned draws, 8 no blending.
				sprintf_s( vFILE, "%stclient-bgfx-test.flag", vPATH);
				m_nPerfTest = 0;
				if( (pFLAG = TFileOpen( vFILE, "r")) != NULL )
				{
					if( fscanf_s( pFLAG, "%d", &m_nPerfTest) != 1 )
						m_nPerfTest = 0;
					fclose(pFLAG);
				}
			}

			return D3D_OK;
		}

		void SetGammaRamp( UINT iSwapChain, DWORD Flags, const D3DGAMMARAMP *pRamp) override {}

		HRESULT CreateTexture( UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, LPTTEXTURE *ppTexture, HANDLE *pSharedHandle) override
		{
			if( !ppTexture || !Width || !Height )
				return D3DERR_INVALIDCALL;
			*ppTexture = new CTTextureBGFX( Width, Height, (Usage & D3DUSAGE_AUTOGENMIPMAP) ? 0 : Levels, Usage, Format, Pool);

			return D3D_OK;
		}

		HRESULT CreateVertexBuffer( UINT Length, DWORD Usage, DWORD FVF, D3DPOOL Pool, LPTVERTEXBUFFER *ppVertexBuffer, HANDLE *pSharedHandle) override
		{
			if( !ppVertexBuffer || !Length )
				return D3DERR_INVALIDCALL;

			D3DVERTEXBUFFER_DESC vDESC;
			ZeroMemory( &vDESC, sizeof(vDESC));
			vDESC.Format = D3DFMT_VERTEXDATA;
			vDESC.Type = D3DRTYPE_VERTEXBUFFER;
			vDESC.Usage = Usage;
			vDESC.Pool = Pool;
			vDESC.Size = Length;
			vDESC.FVF = FVF;
			*ppVertexBuffer = new CTVertexBufferBGFX( Length, vDESC);

			return D3D_OK;
		}

		HRESULT CreateIndexBuffer( UINT Length, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, LPTINDEXBUFFER *ppIndexBuffer, HANDLE *pSharedHandle) override
		{
			if( !ppIndexBuffer || !Length )
				return D3DERR_INVALIDCALL;

			D3DINDEXBUFFER_DESC vDESC;
			ZeroMemory( &vDESC, sizeof(vDESC));
			vDESC.Format = Format;
			vDESC.Type = D3DRTYPE_INDEXBUFFER;
			vDESC.Usage = Usage;
			vDESC.Pool = Pool;
			vDESC.Size = Length;
			*ppIndexBuffer = new CTIndexBufferBGFX( Length, vDESC);

			return D3D_OK;
		}

		HRESULT CreateDepthStencilSurface( UINT Width, UINT Height, D3DFORMAT Format, D3DMULTISAMPLE_TYPE MultiSample, DWORD MultisampleQuality, BOOL Discard, LPTSURFACE *ppSurface, HANDLE *pSharedHandle) override
		{
			if(!ppSurface)
				return D3DERR_INVALIDCALL;
			*ppSurface = new CTSurfaceBGFX( Width, Height, Format, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT);

			return D3D_OK;
		}

		HRESULT CreateOffscreenPlainSurface( UINT Width, UINT Height, D3DFORMAT Format, D3DPOOL Pool, LPTSURFACE *ppSurface, HANDLE *pSharedHandle) override
		{
			if(!ppSurface)
				return D3DERR_INVALIDCALL;
			*ppSurface = new CTSurfaceBGFX( Width, Height, Format, 0, Pool);

			return D3D_OK;
		}

		// Only the back buffer is read back (screenshots): the surface is filled when bgfx
		// renders the frame, and saving it waits for that.
		HRESULT GetRenderTargetData( LPTSURFACE pRenderTarget, LPTSURFACE pDestSurface) override
		{
			if( !pRenderTarget || !pDestSurface )
				return D3DERR_INVALIDCALL;

			if( pRenderTarget != m_pBACKBUF )
				return D3DERR_NOTAVAILABLE;

			Callback().PushReadBack((CTSurfaceBGFX *) pDestSurface);
			bgfx::requestScreenShot( BGFX_INVALID_HANDLE, "TClient");

			return D3D_OK;
		}

		HRESULT SetRenderTarget( DWORD RenderTargetIndex, LPTSURFACE pRenderTarget) override
		{
			if( RenderTargetIndex || !pRenderTarget )
				return D3DERR_INVALIDCALL;

			pRenderTarget->AddRef();
			m_pRTARGET->Release();
			m_pRTARGET = (CTSurfaceBGFX *) pRenderTarget;

			// Like D3D9, a new render target resets the viewport to its size.
			ResetViewport();
			m_bViewDirty = TRUE;

			return D3D_OK;
		}

		HRESULT GetRenderTarget( DWORD RenderTargetIndex, LPTSURFACE *ppRenderTarget) override
		{
			if( RenderTargetIndex || !ppRenderTarget )
				return D3DERR_INVALIDCALL;

			m_pRTARGET->AddRef();
			*ppRenderTarget = m_pRTARGET;

			return D3D_OK;
		}

		HRESULT SetDepthStencilSurface( LPTSURFACE pNewZStencil) override
		{
			if(pNewZStencil)
				pNewZStencil->AddRef();

			if(m_pDEPTH)
				m_pDEPTH->Release();
			m_pDEPTH = (CTSurfaceBGFX *) pNewZStencil;
			m_bViewDirty = TRUE;

			return D3D_OK;
		}

		HRESULT GetDepthStencilSurface( LPTSURFACE *ppZStencilSurface) override
		{
			if( !ppZStencilSurface || !m_pDEPTH )
				return D3DERR_NOTFOUND;

			m_pDEPTH->AddRef();
			*ppZStencilSurface = m_pDEPTH;

			return D3D_OK;
		}

		HRESULT BeginScene() override { return D3D_OK; }
		HRESULT EndScene() override { return D3D_OK; }

		HRESULT Clear( DWORD Count, const D3DRECT *pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil) override
		{
			bgfx::FrameBufferHandle hTarget;
			if(!GetTarget(&hTarget))
				return D3D_OK;

			// A target without alpha reads as opaque, like D3D9's X8R8G8B8.
			if(!HasAlpha(m_pRTARGET->m_vDESC.Format))
				Color |= 0xFF000000;

			uint16_t nFlags = 0;
			if( Flags & D3DCLEAR_TARGET )
				nFlags |= BGFX_CLEAR_COLOR;

			if( Flags & D3DCLEAR_ZBUFFER )
				nFlags |= BGFX_CLEAR_DEPTH;

			if( Flags & D3DCLEAR_STENCIL )
				nFlags |= BGFX_CLEAR_STENCIL;

			D3DVIEWPORT9 vRECT = m_vVIEWPORT;
			if( Count && pRects )
			{
				vRECT.X = pRects->x1;
				vRECT.Y = pRects->y1;
				vRECT.Width = pRects->x2 - pRects->x1;
				vRECT.Height = pRects->y2 - pRects->y1;
			}

			// A clear is the start of a new view: bgfx clears a view before its draw calls.
			// D3DCOLOR is ARGB, bgfx wants RGBA.
			bgfx::ViewId nView = OpenView( vRECT, TRUE, hTarget);
			bgfx::setViewClear( nView, nFlags, (Color << 8) | (Color >> 24), Z, uint8_t(Stencil));
			bgfx::touch(nView);

			// The next draw call needs the viewport again if the clear used other rectangles.
			m_bViewDirty = Count && pRects ? TRUE : FALSE;

			return D3D_OK;
		}

		void SetSkinPalette(const D3DXMATRIX* pose, const D3DXMATRIX* inverseBind, UINT count) override
		{
			// Start a new palette, even after a larger actor or a rigid attachment.
			m_nWorldCount = 1 + TMin(count, UINT(MAX_WORLD - 1));
			m_vWORLD[0] = pose[0];
			for(UINT i = 1; i < m_nWorldCount; ++i)
				m_vWORLD[i] = inverseBind[i - 1] * pose[i];
			m_nDirtyEnd = m_nWorldCount;
			m_bWorldDirty = TRUE;
			auto& capture = WorldCapture();
			if(capture.recording)
			{
				++capture.frame.palettes;
				capture.frame.paletteRows += m_nWorldCount;
			}
		}

		HRESULT SetTransform( D3DTRANSFORMSTATETYPE State, const D3DMATRIX *pMatrix) override
		{
			if(!pMatrix)
				return D3DERR_INVALIDCALL;

			UINT nState = UINT(State);

			if( nState >= 256 && nState < 256 + MAX_WORLD )
			{
				m_vWORLD[nState - 256] = *pMatrix;
				m_nDirtyEnd = TMax(m_nDirtyEnd, nState - 256 + 1);
				m_nWorldCount = TMax( m_nWorldCount, nState - 256 + 1);
				m_bWorldDirty = TRUE;
			}
			else if( nState == D3DTS_VIEW )
			{
				m_vVIEW = *pMatrix;
				m_bCameraDirty = TRUE;
			}
			else if( nState == D3DTS_PROJECTION )
			{
				m_vPROJ = *pMatrix;
				m_bCameraDirty = TRUE;
			}
			else if( nState >= D3DTS_TEXTURE0 && nState <= D3DTS_TEXTURE7 )
			{
				UINT stage = nState - D3DTS_TEXTURE0;
				if( !m_bTexDirty && stage < SHADER_STAGES && memcmp( &m_vTEXMAT[stage], pMatrix, sizeof(*pMatrix)) )
					m_bTexDirty = TRUE;
				m_vTEXMAT[stage] = *pMatrix;
			}

			return D3D_OK;
		}

		HRESULT SetViewport( const D3DVIEWPORT9 *pViewport) override
		{
			if(!pViewport)
				return D3DERR_INVALIDCALL;

			if(memcmp( &m_vVIEWPORT, pViewport, sizeof(D3DVIEWPORT9)))
			{
				m_vVIEWPORT = *pViewport;
				m_bViewDirty = TRUE;
			}

			return D3D_OK;
		}

		HRESULT GetViewport( D3DVIEWPORT9 *pViewport) override
		{
			if(!pViewport)
				return D3DERR_INVALIDCALL;
			*pViewport = m_vVIEWPORT;

			return D3D_OK;
		}

		HRESULT SetMaterial( const D3DMATERIAL9 *pMaterial) override { if(pMaterial) m_vMATERIAL = *pMaterial; return D3D_OK; }
		HRESULT GetMaterial( D3DMATERIAL9 *pMaterial) override { if(pMaterial) *pMaterial = m_vMATERIAL; return D3D_OK; }
		HRESULT SetLight( DWORD Index, const D3DLIGHT9 *pLight) override
		{
			if(pLight)
			{
				m_mapLIGHT[Index] = *pLight;
				m_bLightsDirty = TRUE;
			}

			return D3D_OK;
		}

		HRESULT GetLight( DWORD Index, D3DLIGHT9 *pLight) override
		{
			std::map< DWORD, D3DLIGHT9>::iterator finder = m_mapLIGHT.find(Index);

			if( !pLight || finder == m_mapLIGHT.end() )
				return D3DERR_INVALIDCALL;
			*pLight = (*finder).second;

			return D3D_OK;
		}

		HRESULT LightEnable( DWORD Index, BOOL Enable) override
		{
			// Like D3D9, enabling a light that was never set gives it the default light.
			if( Enable && m_mapLIGHT.find(Index) == m_mapLIGHT.end() )
			{
				D3DLIGHT9 vLIGHT;

				ZeroMemory( &vLIGHT, sizeof(vLIGHT));
				vLIGHT.Type = D3DLIGHT_DIRECTIONAL;
				vLIGHT.Diffuse.r = vLIGHT.Diffuse.g = vLIGHT.Diffuse.b = 1.0f;
				vLIGHT.Direction.z = 1.0f;
				m_mapLIGHT[Index] = vLIGHT;
			}

			m_mapLIGHTON[Index] = Enable;
			m_bLightsDirty = TRUE;

			return D3D_OK;
		}

		HRESULT GetLightEnable( DWORD Index, BOOL *pEnable) override
		{
			std::map< DWORD, BOOL>::iterator finder = m_mapLIGHTON.find(Index);

			if( !pEnable || finder == m_mapLIGHTON.end() )
				return D3DERR_INVALIDCALL;
			*pEnable = (*finder).second;

			return D3D_OK;
		}

		HRESULT SetRenderState( D3DRENDERSTATETYPE State, DWORD Value) override
		{
			if( UINT(State) < RENDER_STATES )
				m_vRS[State] = Value;

			return D3D_OK;
		}

		HRESULT GetRenderState( D3DRENDERSTATETYPE State, DWORD *pValue) override
		{
			if( !pValue || UINT(State) >= RENDER_STATES )
				return D3DERR_INVALIDCALL;
			*pValue = m_vRS[State];

			return D3D_OK;
		}

		HRESULT SetTexture( DWORD Stage, LPTTEXTURE pTexture) override
		{
			if( Stage >= TEXTURE_STAGES || m_pTEXTURE[Stage] == pTexture )
				return D3D_OK;

			if(pTexture)
				pTexture->AddRef();

			if(m_pTEXTURE[Stage])
				m_pTEXTURE[Stage]->Release();
			m_pTEXTURE[Stage] = pTexture;

			return D3D_OK;
		}

		HRESULT SetTextureStageState( DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD Value) override
		{
			if( Stage < TEXTURE_STAGES && UINT(Type) < STAGE_STATES && m_vTSS[Stage][Type] != Value )
			{
				if( Stage < SHADER_STAGES && (Type == D3DTSS_TEXCOORDINDEX || Type == D3DTSS_TEXTURETRANSFORMFLAGS) )
					m_bTexDirty = TRUE;
				m_vTSS[Stage][Type] = Value;
			}

			return D3D_OK;
		}

		HRESULT SetSamplerState( DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD Value) override
		{
			if( Sampler < TEXTURE_STAGES && UINT(Type) < SAMPLER_STATES && m_vSAMP[Sampler][Type] != Value )
			{
				m_vSAMP[Sampler][Type] = Value;
				m_vSamplerValid[Sampler] = false;
			}

			return D3D_OK;
		}

		HRESULT SetSoftwareVertexProcessing( BOOL bSoftware) override { return D3D_OK; }

		HRESULT DrawPrimitive( D3DPRIMITIVETYPE PrimitiveType, UINT StartVertex, UINT PrimitiveCount) override
		{
			CTPerfZone vZone(DrawZone());
			UINT nCount = GetVertexCount( PrimitiveType, PrimitiveCount);

			if( !nCount || !BeginDraw() )
				return D3D_OK;

			TLAYOUT *pLayout = SetStreams( INT(StartVertex), nCount, FALSE);
			if(!pLayout)
				return Skip("DP streams");

			if( PrimitiveType == D3DPT_TRIANGLEFAN && !SetFanIndices( nCount, NULL, FALSE))
				return Skip("DP fan");

			SetDumpStream( INT(StartVertex), nCount, PrimitiveCount);
			return Submit( PrimitiveType, *pLayout);
		}

		HRESULT DrawIndexedPrimitive( D3DPRIMITIVETYPE Type, INT BaseVertexIndex, UINT MinVertexIndex, UINT NumVertices, UINT startIndex, UINT primCount) override
		{
			CTPerfZone vZone(DrawZone());
			UINT nCount = GetVertexCount( Type, primCount);

			if( !m_pINDEX || !nCount || !BeginDraw() )
				return D3D_OK;

			BOOL b32 = m_pINDEX->Is32();
			UINT nIndexSize = b32 ? 4 : 2;

			if( (startIndex + nCount) * nIndexSize > m_pINDEX->m_vDATA.size() )
				return Skip("DIP index range");

			// Indices are relative to BaseVertexIndex (bgfx's start vertex of an indexed draw).
			TLAYOUT *pLayout = SetStreams( BaseVertexIndex, MinVertexIndex + NumVertices, TRUE);
			if(!pLayout)
				return Skip("DIP streams");

			const BYTE *pIndex = &m_pINDEX->m_vDATA[startIndex * nIndexSize];

			if( Type == D3DPT_TRIANGLEFAN )
			{
				if(!SetFanIndices( nCount, pIndex, b32))
					return Skip("DIP fan");
			}
			else if(m_pINDEX->m_bDynamic)
			{
				if( bgfx::getAvailTransientIndexBuffer( nCount, b32 ? true : false) < nCount )
					return Skip("DIP transient indices");

				bgfx::TransientIndexBuffer vTIB;
				bgfx::allocTransientIndexBuffer( &vTIB, nCount, b32 ? true : false);
				memcpy( vTIB.data, pIndex, nCount * nIndexSize);
				g_vPERF.m_qwTransient += nCount * nIndexSize;
				bgfx::setIndexBuffer(&vTIB);
			}
			else
				bgfx::setIndexBuffer( m_pINDEX->GetHandle(), startIndex, nCount);

			SetDumpStream( BaseVertexIndex + INT(MinVertexIndex), NumVertices, primCount);
			return Submit( Type, *pLayout);
		}

		HRESULT DrawPrimitiveUP( D3DPRIMITIVETYPE PrimitiveType, UINT PrimitiveCount, const void *pVertexStreamZeroData, UINT VertexStreamZeroStride) override
		{
			CTPerfZone vZone(DrawZone());
			UINT nCount = GetVertexCount( PrimitiveType, PrimitiveCount);

			if( !pVertexStreamZeroData || !VertexStreamZeroStride || !nCount || !BeginDraw() )
				return D3D_OK;

			// A declaration can only be used here when all its elements are in stream 0.
			if( m_pVDECL && m_pVDECL->m_dwStreams != 1 )
				return Skip("UP declaration");

			TLAYOUT& vLayout = m_pVDECL ? m_pVDECL->GetLayout( 0, VertexStreamZeroStride) : GetLayout( m_dwFVF, VertexStreamZeroStride);
			if( !vLayout.m_bValid || bgfx::getAvailTransientVertexBuffer( nCount, vLayout.m_vLayout) < nCount )
				return Skip("UP layout");

			bgfx::TransientVertexBuffer vTVB;
			bgfx::allocTransientVertexBuffer( &vTVB, nCount, vLayout.m_vLayout);
			memcpy( vTVB.data, pVertexStreamZeroData, nCount * VertexStreamZeroStride);
			g_vPERF.m_qwTransient += nCount * VertexStreamZeroStride;
			bgfx::setVertexBuffer( 0, &vTVB);

			if( PrimitiveType == D3DPT_TRIANGLEFAN && !SetFanIndices( nCount, NULL, FALSE))
				return Skip("UP fan");

			// Like D3D9, a UP draw unbinds stream 0.
			SetStreamSource( 0, NULL, 0, 0);

			SetDumpVertices( (const BYTE *) pVertexStreamZeroData, nCount, VertexStreamZeroStride, PrimitiveCount);
			return Submit( PrimitiveType, vLayout);
		}

		HRESULT CreateVertexDeclaration( const D3DVERTEXELEMENT9 *pVertexElements, IDirect3DVertexDeclaration9 **ppDecl) override
		{
			if( !pVertexElements || !ppDecl )
				return D3DERR_INVALIDCALL;

			*ppDecl = new CTVertexDeclBGFX(pVertexElements);
			return D3D_OK;
		}

		// Like D3D9, the last of SetFVF and SetVertexDeclaration gives the vertex format.
		HRESULT SetVertexDeclaration( IDirect3DVertexDeclaration9 *pDecl) override
		{
			if( m_pVDECL == pDecl )
				return D3D_OK;

			if(pDecl)
				pDecl->AddRef();

			if(m_pVDECL)
				m_pVDECL->Release();
			m_pVDECL = (CTVertexDeclBGFX *) pDecl;

			return D3D_OK;
		}

		HRESULT SetFVF( DWORD FVF) override
		{
			SetVertexDeclaration(NULL);
			m_dwFVF = FVF;

			return D3D_OK;
		}

		// The engine's D3D9 shaders are not used with bgfx: CD3DDevice turns them off.
		HRESULT CreateVertexShader( const DWORD *pFunction, IDirect3DVertexShader9 **ppShader) override { if(ppShader) *ppShader = NULL; return D3DERR_NOTAVAILABLE; }
		HRESULT SetVertexShader( IDirect3DVertexShader9 *pShader) override { return D3D_OK; }
		HRESULT SetVertexShaderConstantF( UINT StartRegister, const float *pConstantData, UINT Vector4fCount) override { return D3D_OK; }
		HRESULT SetVertexShaderConstantI( UINT StartRegister, const int *pConstantData, UINT Vector4iCount) override { return D3D_OK; }
		HRESULT SetVertexShaderConstantB( UINT StartRegister, const BOOL *pConstantData, UINT BoolCount) override { return D3D_OK; }

		HRESULT SetStreamSource( UINT StreamNumber, LPTVERTEXBUFFER pStreamData, UINT OffsetInBytes, UINT Stride) override
		{
			if( StreamNumber >= STREAMS )
				return D3DERR_INVALIDCALL;

			if( m_vSTREAM[StreamNumber].m_pVB == pStreamData )
			{
				m_vSTREAM[StreamNumber].m_nOffset = OffsetInBytes;
				m_vSTREAM[StreamNumber].m_nStride = Stride;
				return D3D_OK;
			}

			if(pStreamData)
				pStreamData->AddRef();

			if(m_vSTREAM[StreamNumber].m_pVB)
				m_vSTREAM[StreamNumber].m_pVB->Release();

			m_vSTREAM[StreamNumber].m_pVB = (CTVertexBufferBGFX *) pStreamData;
			m_vSTREAM[StreamNumber].m_nOffset = OffsetInBytes;
			m_vSTREAM[StreamNumber].m_nStride = Stride;

			return D3D_OK;
		}

		HRESULT SetIndices( LPTINDEXBUFFER pIndexData) override
		{
			if( m_pINDEX == pIndexData )
				return D3D_OK;

			if(pIndexData)
				pIndexData->AddRef();

			if(m_pINDEX)
				m_pINDEX->Release();
			m_pINDEX = (CTIndexBufferBGFX *) pIndexData;

			return D3D_OK;
		}

		HRESULT CreatePixelShader( const DWORD *pFunction, IDirect3DPixelShader9 **ppShader) override { if(ppShader) *ppShader = NULL; return D3DERR_NOTAVAILABLE; }
		HRESULT SetPixelShader( IDirect3DPixelShader9 *pShader) override { return D3D_OK; }
		HRESULT SetPixelShaderConstantF( UINT StartRegister, const float *pConstantData, UINT Vector4fCount) override { return D3D_OK; }

		HRESULT CreateTextureD3DX( UINT Width, UINT Height, UINT MipLevels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, LPTTEXTURE *ppTexture) override
		{
			return CreateTexture( Width, Height, MipLevels == D3DX_DEFAULT ? 0 : MipLevels, Usage, Format, Pool, ppTexture, NULL);
		}

		HRESULT CreateTextureFromFile( LPCSTR pSrcFile, LPTTEXTURE *ppTexture) override
		{
			std::vector<BYTE> vDATA;

			if(!ReadFile( pSrcFile, vDATA))
				return D3DERR_NOTFOUND;

			return CreateTextureFromFileInMemoryEx( &vDATA[0], UINT(vDATA.size()), D3DX_DEFAULT, D3DX_DEFAULT, D3DX_DEFAULT, 0, D3DFMT_UNKNOWN, D3DPOOL_MANAGED, D3DX_DEFAULT, D3DX_DEFAULT, 0, NULL, NULL, ppTexture);
		}

		// The image keeps its own size and format (D3DX would convert it to the
		// requested one); BC1/2/3 stay compressed, the rest becomes A8R8G8B8.
		HRESULT CreateTextureFromFileInMemoryEx( LPCVOID pSrcData, UINT SrcDataSize, UINT Width, UINT Height, UINT MipLevels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, DWORD Filter, DWORD MipFilter, D3DCOLOR ColorKey, D3DXIMAGE_INFO *pSrcInfo, PALETTEENTRY *pPalette, LPTTEXTURE *ppTexture) override
		{
			if( !ppTexture || !pSrcData || !SrcDataSize )
				return D3DERR_INVALIDCALL;

			bimg::ImageContainer *pIMAGE = ParseImage( pSrcData, SrcDataSize);
			if(!pIMAGE)
				return D3DXERR_INVALIDDATA;

			D3DFORMAT nFormat = GetD3DFormat(pIMAGE->m_format);
			UINT nLevels = GetFileLevels( pIMAGE, pSrcData, SrcDataSize);

			// D3DX keeps the levels asked for (the engine asks for the file's own count).
			if( MipLevels && MipLevels != D3DX_DEFAULT )
				nLevels = TMin( nLevels, MipLevels);

			CTTextureBGFX *pTexture = new CTTextureBGFX( pIMAGE->m_width, pIMAGE->m_height, nLevels, Usage, nFormat, Pool);

			for( UINT i=0; i<pTexture->m_nLevels; i++)
			{
				bimg::ImageMip vMIP;

				if(bimg::imageGetRawData( *pIMAGE, 0, uint8_t(i), pIMAGE->m_data, pIMAGE->m_size, vMIP))
				{
					std::vector<BYTE>& vLEVEL = pTexture->GetLevel(i);

					memcpy( &vLEVEL[0], vMIP.m_data, TMin( UINT(vMIP.m_size), UINT(vLEVEL.size())));
					pTexture->Touch(i);
				}
			}

			if(pSrcInfo)
				FillImageInfo( pIMAGE, nFormat, pSrcData, SrcDataSize, pSrcInfo);

			bimg::imageFree(pIMAGE);
			*ppTexture = pTexture;

			return D3D_OK;
		}

		HRESULT LoadSurfaceFromSurface( LPTSURFACE pDestSurface, const PALETTEENTRY *pDestPalette, const RECT *pDestRect, LPTSURFACE pSrcSurface, const PALETTEENTRY *pSrcPalette, const RECT *pSrcRect, DWORD Filter, D3DCOLOR ColorKey) override
		{
			CTSurfaceBGFX *pSRC = (CTSurfaceBGFX *) pSrcSurface;

			if( !pDestSurface || !pSRC )
				return D3DERR_INVALIDCALL;

			// ResetTEX assembles the visible terrain from tiles. The original
			// decode/encode round trip is lossless for these two formats only
			// among the formats used here. Keep the general blit for resampling,
			// conversions, self-copies and rectangles that need clipping.
			auto* dest = static_cast<CTSurfaceBGFX*>(pDestSurface);
			const auto format = pSRC->m_vDESC.Format;
			if(pSRC != dest && pSrcRect && pDestRect && format == dest->m_vDESC.Format &&
				(format == D3DFMT_R5G6B5 || format == D3DFMT_A8) &&
				Filter == D3DX_FILTER_NONE && !ColorKey && !pDestPalette && !pSrcPalette)
			{
				const RECT& src = *pSrcRect;
				const RECT& dst = *pDestRect;
				if(src.left >= 0 && src.top >= 0 && src.right > src.left && src.bottom > src.top &&
					dst.left >= 0 && dst.top >= 0 && dst.right > dst.left && dst.bottom > dst.top &&
					UINT(src.right) <= pSRC->m_vDESC.Width && UINT(src.bottom) <= pSRC->m_vDESC.Height &&
					UINT(dst.right) <= dest->m_vDESC.Width && UINT(dst.bottom) <= dest->m_vDESC.Height &&
					src.right - src.left == dst.right - dst.left && src.bottom - src.top == dst.bottom - dst.top)
				{
					++bgfx::tclientUploads().terrainRects;
					if(bgfx::tclientUploads().enabled)
					{
						UINT srcPitch, dstPitch;
						const BYTE* from = pSRC->GetBits(&srcPitch);
						BYTE* to = dest->GetBits(&dstPitch);
						if(from != to)
						{
							const size_t bytes = format == D3DFMT_A8 ? 1 : 2;
							const size_t rowBytes = size_t(src.right - src.left) * bytes;
							for(LONG y=0; y<src.bottom - src.top; ++y)
								memcpy(to + size_t(dst.top + y) * dstPitch + dst.left * bytes,
									from + size_t(src.top + y) * srcPitch + src.left * bytes, rowBytes);
							dest->Touch();
							return D3D_OK;
						}
					}
				}
			}

			// Decode the whole source (a DXT level is decoded whole), then copy the rectangle.
			UINT nWidth = pSRC->m_vDESC.Width;
			UINT nHeight = pSRC->m_vDESC.Height;
			UINT nPitch;
			const BYTE *pBits = pSRC->GetBits(&nPitch);
			std::vector<BYTE> vBGRA( nWidth * nHeight * 4);

			if(!DecodeToBGRA( pSRC->m_vDESC.Format, pBits, nPitch, nWidth, nHeight, &vBGRA[0]))
				return D3DERR_NOTAVAILABLE;

			RECT vSRC = { 0, 0, LONG(nWidth), LONG(nHeight)};
			if(pSrcRect)
				vSRC = *pSrcRect;

			return WriteSurface( (CTSurfaceBGFX *) pDestSurface, pDestRect, &vBGRA[0], nWidth, nHeight, vSRC);
		}

		HRESULT LoadSurfaceFromFileInMemory( LPTSURFACE pDestSurface, const PALETTEENTRY *pDestPalette, const RECT *pDestRect, LPCVOID pSrcData, UINT SrcDataSize, const RECT *pSrcRect, DWORD Filter, D3DCOLOR ColorKey, D3DXIMAGE_INFO *pSrcInfo) override
		{
			if( !pDestSurface || !pSrcData || !SrcDataSize )
				return D3DERR_INVALIDCALL;

			bimg::ImageContainer *pIMAGE = bimg::imageParse( &g_vALLOCATOR, pSrcData, SrcDataSize, bimg::TextureFormat::BGRA8);
			if(!pIMAGE)
			{
				LogImageFailure( pSrcData, SrcDataSize, -2);
				return D3DXERR_INVALIDDATA;
			}

			if(pSrcInfo)
				FillImageInfo( pIMAGE, D3DFMT_A8R8G8B8, pSrcData, SrcDataSize, pSrcInfo);

			bimg::ImageMip vMIP;
			HRESULT hr = D3DXERR_INVALIDDATA;

			if(bimg::imageGetRawData( *pIMAGE, 0, 0, pIMAGE->m_data, pIMAGE->m_size, vMIP))
			{
				RECT vSRC = { 0, 0, LONG(pIMAGE->m_width), LONG(pIMAGE->m_height)};

				if(pSrcRect)
					vSRC = *pSrcRect;

				hr = WriteSurface( (CTSurfaceBGFX *) pDestSurface, pDestRect, vMIP.m_data, pIMAGE->m_width, pIMAGE->m_height, vSRC);
			}

			bimg::imageFree(pIMAGE);
			return hr;
		}

		HRESULT SaveSurfaceToFile( LPCSTR pDestFile, D3DXIMAGE_FILEFORMAT DestFormat, LPTSURFACE pSrcSurface, const PALETTEENTRY *pSrcPalette, const RECT *pSrcRect) override
		{
			CTSurfaceBGFX *pSRC = (CTSurfaceBGFX *) pSrcSurface;

			if( !pDestFile || !pSRC )
				return D3DERR_INVALIDCALL;

			// Render targets and depth buffers have no copy in memory.
			if( (pSRC->m_pTexture && pSRC->m_pTexture->IsTarget()) || pSRC == m_pBACKBUF || (pSRC->m_vDESC.Usage & D3DUSAGE_DEPTHSTENCIL) )
				return D3DERR_NOTAVAILABLE;

			pSRC->WaitReady();

			RECT vRECT = { 0, 0, LONG(pSRC->m_vDESC.Width), LONG(pSRC->m_vDESC.Height)};
			if(pSrcRect)
				vRECT = *pSrcRect;

			if( vRECT.left < 0 || vRECT.top < 0 || vRECT.right > LONG(pSRC->m_vDESC.Width) || vRECT.bottom > LONG(pSRC->m_vDESC.Height) || vRECT.right <= vRECT.left || vRECT.bottom <= vRECT.top )
				return D3DERR_INVALIDCALL;

			D3DFORMAT nFormat = pSRC->m_vDESC.Format;
			UINT nWidth = UINT(vRECT.right - vRECT.left);
			UINT nHeight = UINT(vRECT.bottom - vRECT.top);
			UINT nPitch;
			const BYTE *pBits = pSRC->GetBits(&nPitch);
			std::vector<BYTE> vBGRA( nWidth * nHeight * 4);

			if(IsBlockFormat(nFormat))
			{
				// A compressed surface is decoded whole, then cut.
				std::vector<BYTE> vFULL( pSRC->m_vDESC.Width * pSRC->m_vDESC.Height * 4);

				if(!DecodeToBGRA( nFormat, pBits, nPitch, pSRC->m_vDESC.Width, pSRC->m_vDESC.Height, &vFULL[0]))
					return D3DERR_NOTAVAILABLE;

				for( UINT y=0; y<nHeight; y++)
					memcpy( &vBGRA[y * nWidth * 4], &vFULL[((vRECT.top + y) * pSRC->m_vDESC.Width + vRECT.left) * 4], nWidth * 4);
			}
			else if(!DecodeToBGRA( nFormat, pBits + vRECT.top * nPitch + GetPitch( nFormat, vRECT.left), nPitch, nWidth, nHeight, &vBGRA[0]))
				return D3DERR_NOTAVAILABLE;

			return SaveBGRA( pDestFile, DestFormat, &vBGRA[0], nWidth, nHeight);
		}
		HRESULT SaveSurfaceToFileInMemory( LPD3DXBUFFER *ppDestBuf, D3DXIMAGE_FILEFORMAT DestFormat, LPTSURFACE pSrcSurface, const PALETTEENTRY *pSrcPalette, const RECT *pSrcRect) override { return D3DERR_NOTAVAILABLE; }
		HRESULT SaveTextureToFile( LPCSTR pDestFile, D3DXIMAGE_FILEFORMAT DestFormat, LPTTEXTURE pSrcTexture, const PALETTEENTRY *pSrcPalette) override
		{
			LPTSURFACE pSURF = NULL;

			if( !pSrcTexture || FAILED(pSrcTexture->GetSurfaceLevel( 0, &pSURF)) )
				return D3DERR_INVALIDCALL;

			HRESULT hr = SaveSurfaceToFile( pDestFile, DestFormat, pSURF, pSrcPalette, NULL);
			pSURF->Release();

			return hr;
		}

	private:
		enum
		{
			RENDER_STATES = 256,
			STAGE_STATES = 33,
			SAMPLER_STATES = 14,
			TEXTURE_STAGES = 8,
			SHADER_STAGES = 4,
			STREAMS = 4,
			MAX_WORLD = 256,
			MAX_LIGHTS = 8,
			VS_PARAMS = 9,
			MAX_VIEWS = 256,		// BGFX_CONFIG_MAX_VIEWS
			PS_PARAMS = 9,
			PROGRAM_FAST = 0x100	// program key bit: the stage 0 pixel shader
		};

		struct TSTREAM
		{
			CTVertexBufferBGFX *m_pVB;
			UINT m_nOffset;
			UINT m_nStride;
		};

		// A uniform and the last values sent, so unchanged values are not sent again.
		struct TUNIFORM
		{
			bgfx::UniformHandle m_hUniform;
			std::vector<FLOAT> m_vSENT;
		};

		static uint32_t GetResetFlags( const D3DPRESENT_PARAMETERS& vPresent)
		{
			return BGFX_RESET_MAXANISOTROPY | (TAaBenchmark::Requested() || vPresent.PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE ? BGFX_RESET_NONE : BGFX_RESET_VSYNC);
		}

		static BOOL ReadFile( LPCSTR pFileName, std::vector<BYTE>& vDATA)
		{
			FILE *pFILE = NULL;

			if( !(pFILE = TFileOpen( pFileName, "rb")) )
				return FALSE;

			BYTE vBUF[4096];
			size_t nRead;

			while( (nRead = fread( vBUF, 1, sizeof(vBUF), pFILE)) > 0 )
				vDATA.insert( vDATA.end(), vBUF, vBUF + nRead);
			fclose(pFILE);

			return !vDATA.empty();
		}

		static D3DFORMAT GetD3DFormat( bimg::TextureFormat::Enum nFormat)
		{
			switch(nFormat)
			{
			case bimg::TextureFormat::BC1	: return D3DFMT_DXT1;
			case bimg::TextureFormat::BC2	: return D3DFMT_DXT3;
			case bimg::TextureFormat::BC3	: return D3DFMT_DXT5;
			}

			return D3DFMT_A8R8G8B8;
		}

		// An image whose format is BC1/2/3 or B, G, R, A.
		static bimg::ImageContainer *ParseImage( LPCVOID pData, UINT nSize)
		{
			bimg::ImageContainer *pIMAGE = bimg::imageParse( &g_vALLOCATOR, pData, nSize);
			int nSource = pIMAGE ? int(pIMAGE->m_format) : -1;

			if( pIMAGE && pIMAGE->m_format != bimg::TextureFormat::BC1 && pIMAGE->m_format != bimg::TextureFormat::BC2 &&
				pIMAGE->m_format != bimg::TextureFormat::BC3 && pIMAGE->m_format != bimg::TextureFormat::BGRA8 )
			{
				bimg::ImageContainer *pBGRA = bimg::imageConvert( &g_vALLOCATOR, bimg::TextureFormat::BGRA8, *pIMAGE);

				bimg::imageFree(pIMAGE);
				pIMAGE = pBGRA;
			}

			if(!pIMAGE)
				LogImageFailure( pData, nSize, nSource);

			return pIMAGE;
		}

		// Images bimg can not read are listed in %TEMP%\tclient-bgfx.log.
		static void LogImageFailure( LPCVOID pData, UINT nSize, int nSource)
		{
			static std::mutex s_mutex;
			std::lock_guard<std::mutex> lock(s_mutex);

			char vPATH[MAX_PATH];
			char vFILE[MAX_PATH];
			FILE *pFILE = NULL;

			GetTempPathA( MAX_PATH, vPATH);
			sprintf_s( vFILE, "%stclient-bgfx.log", vPATH);

			if( !(pFILE = TFileOpen( vFILE, "a")) )
				return;

			const BYTE *p = (const BYTE *) pData;
			fprintf( pFILE, "image not read: %u bytes, bimg format %d, head", nSize, nSource);

			for( UINT i=0; i<TMin( nSize, 16U); i++)
				fprintf( pFILE, " %02x", p[i]);

			// DDS: flags, four cc, bit count and masks of the pixel format.
			if( nSize >= 128 && !memcmp( p, "DDS ", 4) )
			{
				const DWORD *pPF = (const DWORD *) (p + 76);
				fprintf( pFILE, " | dds %ux%u mips %u pf flags %x fourcc %.4s bits %u masks %08x %08x %08x %08x caps2 %x",
					((const DWORD *) p)[4], ((const DWORD *) p)[3], ((const DWORD *) p)[7],
					pPF[1], (const char *) &pPF[2], pPF[3], pPF[4], pPF[5], pPF[6], pPF[7], ((const DWORD *) p)[28]);
			}

			fprintf( pFILE, "\n");
			fclose(pFILE);
		}

		// The levels a file really holds. bimg counts a full chain for any DDS with mipmaps,
		// while the game's DDS files hold 5 levels (DDSD_MIPMAPCOUNT): the levels past them
		// would be read beyond the data.
		static UINT GetFileLevels( bimg::ImageContainer *pIMAGE, LPCVOID pData, UINT nSize)
		{
			const BYTE *p = (const BYTE *) pData;
			UINT nLevels = pIMAGE->m_numMips;

			if( nSize >= 128 && !memcmp( p, "DDS ", 4) )
			{
				DWORD dwFlags = ((const DWORD *) p)[2];
				DWORD dwCount = ((const DWORD *) p)[7];

				nLevels = TMin( nLevels, (dwFlags & 0x00020000) && dwCount ? UINT(dwCount) : 1U);
			}

			return TMax( nLevels, 1U);
		}

		static void FillImageInfo( bimg::ImageContainer *pIMAGE, D3DFORMAT nFormat, LPCVOID pData, UINT nSize, D3DXIMAGE_INFO *pInfo)
		{
			const BYTE *p = (const BYTE *) pData;

			ZeroMemory( pInfo, sizeof(D3DXIMAGE_INFO));
			pInfo->Width = pIMAGE->m_width;
			pInfo->Height = pIMAGE->m_height;
			pInfo->Depth = 1;
			pInfo->MipLevels = GetFileLevels( pIMAGE, pData, nSize);
			pInfo->Format = nFormat;
			pInfo->ResourceType = D3DRTYPE_TEXTURE;

			if( nSize >= 4 && !memcmp( p, "DDS ", 4) )
				pInfo->ImageFileFormat = D3DXIFF_DDS;
			else if( nSize >= 4 && !memcmp( p, "\x89PNG", 4) )
				pInfo->ImageFileFormat = D3DXIFF_PNG;
			else if( nSize >= 2 && p[0] == 0xFF && p[1] == 0xD8 )
				pInfo->ImageFileFormat = D3DXIFF_JPG;
			else if( nSize >= 2 && p[0] == 'B' && p[1] == 'M' )
				pInfo->ImageFileFormat = D3DXIFF_BMP;
			else
				pInfo->ImageFileFormat = D3DXIFF_TGA;
		}

		// Copies the rectangle vSRC of a B, G, R, A image into a surface (nearest pixel when
		// the sizes differ, like D3DX_FILTER_POINT).
		static HRESULT WriteSurface( CTSurfaceBGFX *pDEST, const RECT *pDestRect, const BYTE *pBGRA, UINT nWidth, UINT nHeight, RECT vSRC)
		{
			D3DFORMAT nFormat = pDEST->m_vDESC.Format;
			UINT nDestW = pDEST->m_vDESC.Width;
			UINT nDestH = pDEST->m_vDESC.Height;
			RECT vDEST = { 0, 0, LONG(nDestW), LONG(nDestH)};

			if(pDestRect)
				vDEST = *pDestRect;

			vSRC.left = TMin( UINT(vSRC.left), nWidth);
			vSRC.right = TMin( UINT(vSRC.right), nWidth);
			vSRC.top = TMin( UINT(vSRC.top), nHeight);
			vSRC.bottom = TMin( UINT(vSRC.bottom), nHeight);
			vDEST.right = TMin( UINT(vDEST.right), nDestW);
			vDEST.bottom = TMin( UINT(vDEST.bottom), nDestH);

			LONG nW = vDEST.right - vDEST.left;
			LONG nH = vDEST.bottom - vDEST.top;
			LONG nSrcW = vSRC.right - vSRC.left;
			LONG nSrcH = vSRC.bottom - vSRC.top;

			if( nW <= 0 || nH <= 0 || nSrcW <= 0 || nSrcH <= 0 )
				return D3D_OK;

			// A DXT destination is decoded, written and stays B, G, R, A in memory only if
			// it can be encoded back, which it cannot: such copies are not supported.
			if(IsBlockFormat(nFormat))
				return D3DERR_NOTAVAILABLE;

			std::vector<BYTE> vROW( nW * 4);
			UINT nPitch;
			BYTE *pBits = pDEST->GetBits(&nPitch);
			UINT nBytes = GetBitsPerPixel(nFormat) / 8;

			for( LONG y=0; y<nH; y++)
			{
				LONG nSrcY = vSRC.top + y * nSrcH / nH;

				for( LONG x=0; x<nW; x++)
				{
					LONG nSrcX = vSRC.left + x * nSrcW / nW;
					memcpy( &vROW[x * 4], pBGRA + (nSrcY * nWidth + nSrcX) * 4, 4);
				}

				EncodeFromBGRA( nFormat, &vROW[0], nW, 1, pBits + (vDEST.top + y) * nPitch + vDEST.left * nBytes, nPitch);
			}

			pDEST->Touch();
			return D3D_OK;
		}

		void InitPipeline()
		{
			const char *pProfile = getenv("TCLIENT_BGFX_PROFILE");
			TPerfLaps().m_bEnabled = pProfile && !strcmp( pProfile, "1");
			bgfx::setDebug(TPerfLaps().m_bEnabled ? BGFX_DEBUG_TEXT | BGFX_DEBUG_PROFILER : BGFX_DEBUG_NONE);
			bgfx::setPaletteColor( 0, 0.0f, 0.0f, 0.0f, 0.0f);

			m_nRenderer = bgfx::getRendererType();
			auto& device = GraphicsDevice();
			const auto* info = bgfx::getCaps();
			device.activeDX = m_nRenderer == bgfx::RendererType::Direct3D12 ? 12 :
				m_nRenderer == bgfx::RendererType::Direct3D11 ? 11 : 0;
			device.activeCPU = device.activeDX && (info->vendorId == BGFX_PCI_ID_SOFTWARE_RASTERIZER ||
				(info->vendorId == 0x1414 && info->deviceId == 0x008c));
			device.selectedDX = device.activeDX;
			device.selectedCPU = device.activeCPU;
			if(const char* log = getenv("TCLIENT_DEVICE_LOG"))
				if(FILE* file = TFileOpen(log, "wx"))
				{
					fprintf(file,"%s %s vendor=%04x device=%04x\n", bgfx::getRendererName(m_nRenderer),
						device.activeCPU ? "CPU" : "GPU", unsigned(info->vendorId), unsigned(info->deviceId));
					fclose(file);
				}
			// Opt-in capture, independent of the on-screen profiler. Never replace a previous run.
			auto& capture = WorldCapture();
			capture = TWorldCapture{};
			bgfx::tclientUploads() = bgfx::TClientUploads{};
			const char *pCSV = getenv("TCLIENT_FRAME_CSV");
			if( pCSV && *pCSV )
			{
				m_pFrameCSV = TFileOpen( pCSV, "wx");
				if(m_pFrameCSV)
				{
					fputs("frame_us,submit_us,draws,fast_draws,skipped,views,texture_uploads,texture_failures,texture_bindings,uv_builds,world,optimized,period,static_objects,dynamic_objects,skinned_draws,packed_matrices,static_camera_hits,sampler_hits,direct_levels,objects_us,upload_mode,staging_bytes,pooled_copies,dedicated_copies,new_pages,reused_textures,terrain_rects,stalls_mode,buffer_copies,pooled_buffers,texture_creates,terrain_blocks,game_us,ui_us,upload_cpu_us,check_us,selection_us,indices_us,terrain_tex_us,fence_us,present_us,latency_us,release_us,tex_create_us,tex_update_us,buffer_us,pipeline_us,queue_us,buffer_creates,max_buffer_bytes,buffer_create_us,released_resources,ui_quads,ui_prepared,panel_prepare_us,poses,missing_poses,palettes,palette_matrices,rigid_actor_draws,player_draws,mounted,map_load_us,map_wait_us,map_visible_us,flip_wait_us,reuse_wait_us,fence_waits,fence_deferred,gpu_sample_frame,gpu_sample_us,queue_submissions,foreground,pace_period,pace_limit,pace_us", m_pFrameCSV);
					if(TAaBenchmark::Requested())
						fputs(",submitted,run,attempt,orbit_us,aa,width,height,profile,exposure,map,x,z,yaw,pitch,zoom,valid",m_pFrameCSV);
					if(TResizeCheck::Requested())
						fputs(",submitted,step,aa,width,height,layout,valid",m_pFrameCSV);
					fputc('\n',m_pFrameCSV);
				}
				capture.recording = m_pFrameCSV != nullptr;
				const char* pacing = getenv("TCLIENT_PACING");
				m_pacingTest = pacing && !strcmp(pacing, "compare");
				m_pacingFixed = pacing && !strcmp(pacing, "240");
				const char *ab = getenv("TCLIENT_WORLD_AB");
				m_uploadCompare = capture.recording && ab && !strcmp(ab, "upload") &&
					m_nRenderer == bgfx::RendererType::Direct3D12;
				m_stallCompare = capture.recording && ab && !strcmp(ab, "stalls") &&
					m_nRenderer == bgfx::RendererType::Direct3D12;
				bgfx::tclientUploads().trace = capture.recording;
				capture.compare = m_stallCompare || m_uploadCompare || (capture.recording && ab && !strcmp(ab, "1"));
			}
			m_bHomogeneousDepth = bgfx::getCaps()->homogeneousDepth ? TRUE : FALSE;
			m_hFS = CreateShader(g_vFFPFS);
			m_hFSFAST = CreateShader(g_vFFPFSFAST);

			m_vWORLDU.m_hUniform = CreateUniform( "u_tWorld", MAX_WORLD * 3);
			m_vVIEWPROJU.m_hUniform = CreateUniform( "u_tViewProj", 4);
			m_vVIEWU.m_hUniform = CreateUniform( "u_tView", 4);
			m_vVSU.m_hUniform = CreateUniform( "u_tVS", VS_PARAMS);
			m_vMATERIALU.m_hUniform = CreateUniform( "u_tMaterial", 4);
			m_vLIGHTSU.m_hUniform = CreateUniform( "u_tLights", MAX_LIGHTS * 7);
			m_vTEXXFORMU.m_hUniform = CreateUniform( "u_tTexXform", 16);
			m_vSTAGEU.m_hUniform = CreateUniform( "u_tStage", 16);
			m_vPSU.m_hUniform = CreateUniform( "u_tPS", PS_PARAMS);
			m_vFASTU.m_hUniform = CreateUniform( "u_tFast", 4);

			static const char *s_vSAMPLER[SHADER_STAGES] = { "s_tex0", "s_tex1", "s_tex2", "s_tex3" };
			for( int i=0; i<SHADER_STAGES; i++)
			{
				m_hSAMPLER[i] = bgfx::createUniform( s_vSAMPLER[i], bgfx::UniformType::Sampler);
				m_vUNIFORM.push_back(m_hSAMPLER[i]);
			}

			m_nView = 0;
			m_bViewOpen = FALSE;
			m_bViewDirty = TRUE;
			m_bFlipY = FALSE;
			m_bHighlight = FALSE;
			m_nHighlight = 0;
			m_nDraws = 0;
			m_nFastDraws = 0;
			m_nSkipped = 0;
		}

		bgfx::UniformHandle CreateUniform( const char *pName, uint16_t nCount)
		{
			bgfx::UniformHandle hUniform = bgfx::createUniform( pName, bgfx::UniformType::Vec4, nCount);

			m_vUNIFORM.push_back(hUniform);
			return hUniform;
		}

		bgfx::ShaderHandle CreateShader( const TFFPSHADER& vShader)
		{
			const unsigned char *pData = vShader.m_pDX11;
			unsigned int nSize = vShader.m_nDX11;

			if( m_nRenderer == bgfx::RendererType::Vulkan )
			{
				pData = vShader.m_pSPIRV;
				nSize = vShader.m_nSPIRV;
			}
			else if( m_nRenderer == bgfx::RendererType::OpenGL )
			{
				pData = vShader.m_pGLSL;
				nSize = vShader.m_nGLSL;
			}

			bgfx::ShaderHandle hShader = bgfx::createShader(bgfx::makeRef( pData, nSize));
			m_vSHADER.push_back(hShader);

			return hShader;
		}

		bgfx::ProgramHandle GetProgram( DWORD dwShader)
		{
			std::map< DWORD, bgfx::ProgramHandle>::iterator finder = m_mapPROGRAM.find(dwShader);

			if( finder != m_mapPROGRAM.end() )
				return (*finder).second;

			// PROGRAM_FAST pairs the vertex shader with ffp_fs_fast.sc.
			bgfx::ProgramHandle hProgram = BGFX_INVALID_HANDLE;
			for( size_t i=0; i<sizeof(g_vFFPVS) / sizeof(g_vFFPVS[0]); i++)
				if( g_vFFPVS[i].m_dwKey == (dwShader & ~(PROGRAM_FAST | PROGRAM_SHADOW | PROGRAM_WATER | PROGRAM_LANDSCAPE)) )
				{
					const auto fs = (dwShader & PROGRAM_SHADOW) ? m_fx.shadowShader :
						(dwShader & PROGRAM_WATER) ? m_fx.waterShader :
						(dwShader & PROGRAM_LANDSCAPE) ? ((dwShader & PROGRAM_FAST) ? m_fx.natureFast : m_fx.nature) :
						(dwShader & PROGRAM_FAST) ? m_hFSFAST : m_hFS;
					hProgram = bgfx::createProgram(CreateShader(g_vFFPVS[i]), fs, false);
					break;
				}

			m_mapPROGRAM[dwShader] = hProgram;
			return hProgram;
		}

		TLAYOUT& GetLayout( DWORD dwFVF, UINT nStride)
		{
			DWORD dwKey = dwFVF ^ (nStride << 24);
			std::map< DWORD, TLAYOUT>::iterator finder = m_mapLAYOUT.find(dwKey);

			if( finder != m_mapLAYOUT.end() )
				return (*finder).second;

			return m_mapLAYOUT[dwKey] = MakeLayout( dwFVF, nStride);
		}

		void ResetStates()
		{
			ZeroMemory( m_vRS, sizeof(m_vRS));
			ZeroMemory( m_vTSS, sizeof(m_vTSS));
			ZeroMemory( m_vSAMP, sizeof(m_vSAMP));
			ZeroMemory(m_vSamplerValid, sizeof(m_vSamplerValid));
			ZeroMemory( &m_vMATERIAL, sizeof(m_vMATERIAL));
			m_mapLIGHT.clear();
			m_mapLIGHTON.clear();

			// The D3D9 defaults the engine relies on.
			m_vRS[D3DRS_ZENABLE] = D3DZB_TRUE;
			m_vRS[D3DRS_FILLMODE] = D3DFILL_SOLID;
			m_vRS[D3DRS_SHADEMODE] = D3DSHADE_GOURAUD;
			m_vRS[D3DRS_ZWRITEENABLE] = TRUE;
			m_vRS[D3DRS_SRCBLEND] = D3DBLEND_ONE;
			m_vRS[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
			m_vRS[D3DRS_CULLMODE] = D3DCULL_CCW;
			m_vRS[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
			m_vRS[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
			m_vRS[D3DRS_FOGEND] = 0x3F800000;
			m_vRS[D3DRS_FOGDENSITY] = 0x3F800000;
			m_vRS[D3DRS_TEXTUREFACTOR] = 0xFFFFFFFF;
			m_vRS[D3DRS_LIGHTING] = TRUE;
			m_vRS[D3DRS_COLORVERTEX] = TRUE;
			m_vRS[D3DRS_LOCALVIEWER] = TRUE;
			m_vRS[D3DRS_DIFFUSEMATERIALSOURCE] = D3DMCS_COLOR1;
			m_vRS[D3DRS_SPECULARMATERIALSOURCE] = D3DMCS_COLOR2;
			m_vRS[D3DRS_AMBIENTMATERIALSOURCE] = D3DMCS_MATERIAL;
			m_vRS[D3DRS_EMISSIVEMATERIALSOURCE] = D3DMCS_MATERIAL;
			m_vRS[D3DRS_COLORWRITEENABLE] = 0x0F;
			m_vRS[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
			m_vRS[D3DRS_SRCBLENDALPHA] = D3DBLEND_ONE;
			m_vRS[D3DRS_DESTBLENDALPHA] = D3DBLEND_ZERO;
			m_vRS[D3DRS_BLENDOPALPHA] = D3DBLENDOP_ADD;
			m_vRS[D3DRS_BLENDFACTOR] = 0xFFFFFFFF;
			m_vRS[D3DRS_POINTSIZE] = 0x3F800000;

			for( int i=0; i<TEXTURE_STAGES; i++)
			{
				m_vTSS[i][D3DTSS_COLOROP] = i ? D3DTOP_DISABLE : D3DTOP_MODULATE;
				m_vTSS[i][D3DTSS_ALPHAOP] = i ? D3DTOP_DISABLE : D3DTOP_SELECTARG1;
				m_vTSS[i][D3DTSS_COLORARG1] = D3DTA_TEXTURE;
				m_vTSS[i][D3DTSS_COLORARG2] = D3DTA_CURRENT;
				m_vTSS[i][D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
				m_vTSS[i][D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
				m_vTSS[i][D3DTSS_COLORARG0] = D3DTA_CURRENT;
				m_vTSS[i][D3DTSS_ALPHAARG0] = D3DTA_CURRENT;
				m_vTSS[i][D3DTSS_RESULTARG] = D3DTA_CURRENT;
				m_vTSS[i][D3DTSS_TEXCOORDINDEX] = i;
				m_vTSS[i][D3DTSS_TEXTURETRANSFORMFLAGS] = D3DTTFF_DISABLE;

				m_vSAMP[i][D3DSAMP_ADDRESSU] = D3DTADDRESS_WRAP;
				m_vSAMP[i][D3DSAMP_ADDRESSV] = D3DTADDRESS_WRAP;
				m_vSAMP[i][D3DSAMP_ADDRESSW] = D3DTADDRESS_WRAP;
				m_vSAMP[i][D3DSAMP_MAGFILTER] = D3DTEXF_POINT;
				m_vSAMP[i][D3DSAMP_MINFILTER] = D3DTEXF_POINT;
				m_vSAMP[i][D3DSAMP_MIPFILTER] = D3DTEXF_NONE;
				m_vSAMP[i][D3DSAMP_MAXANISOTROPY] = 1;
			}

			D3DXMATRIX vIDENTITY;
			D3DXMatrixIdentity(&vIDENTITY);

			for( int i=0; i<MAX_WORLD; i++)
			{
				m_vWORLD[i] = vIDENTITY;
				MatrixRows(vIDENTITY, &m_vPackedWorld[i * 12], 3);
			}
			m_nDirtyEnd = 0;

			for( int i=0; i<TEXTURE_STAGES; i++)
				m_vTEXMAT[i] = vIDENTITY;

			m_vVIEW = vIDENTITY;
			m_vPROJ = vIDENTITY;
			m_nWorldCount = 1;
			m_nWorldSent = 0;
			m_bWorldDirty = TRUE;
			m_bCameraDirty = TRUE;
			m_bLightsDirty = TRUE;
			m_bTexDirty = TRUE;
		}

		void ResetViewport()
		{
			m_vVIEWPORT.X = 0;
			m_vVIEWPORT.Y = 0;
			m_vVIEWPORT.Width = m_pRTARGET ? m_pRTARGET->m_vDESC.Width : m_vPRESENT.BackBufferWidth;
			m_vVIEWPORT.Height = m_pRTARGET ? m_pRTARGET->m_vDESC.Height : m_vPRESENT.BackBufferHeight;
			m_vVIEWPORT.MinZ = 0.0f;
			m_vVIEWPORT.MaxZ = 1.0f;
			m_bViewDirty = TRUE;
		}

		static BOOL HasAlpha( D3DFORMAT nFormat)
		{
			return nFormat == D3DFMT_A8R8G8B8 || nFormat == D3DFMT_A8B8G8R8 || nFormat == D3DFMT_A4R4G4B4 || nFormat == D3DFMT_A1R5G5B5 || nFormat == D3DFMT_A16B16G16R16F || nFormat == D3DFMT_A32B32G32R32F;
		}

		// The frame buffer of the render target: the back buffer (an invalid handle) or level 0
		// of a render target texture. FALSE when it can not be drawn into.
		BOOL GetTarget( bgfx::FrameBufferHandle *pTarget)
		{
			*pTarget = BGFX_INVALID_HANDLE;

			if( m_pRTARGET == m_pBACKBUF )
			{
				if(m_fx.active) *pTarget = m_fx.scene;
				return TRUE;
			}

			CTTextureBGFX *pTexture = m_pRTARGET->m_pTexture;
			if( !pTexture || !pTexture->IsTarget() || m_pRTARGET->m_nLevel )
				return FALSE;

			*pTarget = pTexture->GetFrameBuffer(m_pDEPTH);
			return bgfx::isValid(*pTarget);
		}

		// A new bgfx view on the render target: bgfx keeps the order of the draw calls of a
		// sequential view, views run in order, and a view has one rectangle and one clear.
		bgfx::ViewId OpenView( const D3DVIEWPORT9& vRECT, BOOL bClear, bgfx::FrameBufferHandle hTarget)
		{
			if( m_bViewOpen && m_nView + 1 < MAX_VIEWS )
				m_nView++;

			bgfx::ViewId nView = bgfx::ViewId(m_nView);

			// OpenGL textures have their origin at the bottom: render targets are drawn upside
			// down so they are sampled like D3D9's.
			m_bFlipY = bgfx::isValid(hTarget) && bgfx::getCaps()->originBottomLeft;
			bgfx::setViewFrameBuffer( nView, hTarget);
			bgfx::setViewMode( nView, bgfx::ViewMode::Sequential);
			bgfx::setViewRect( nView, uint16_t(vRECT.X), uint16_t(vRECT.Y), uint16_t(vRECT.Width), uint16_t(vRECT.Height));

			if(!bClear)
				bgfx::setViewClear( nView, BGFX_CLEAR_NONE);

			m_bViewOpen = TRUE;
			m_bViewDirty = FALSE;

			return nView;
		}

		// Checks a draw call can be done, and opens a view for it when needed.
		BOOL BeginDraw()
		{
			bgfx::FrameBufferHandle hTarget;

			if(!GetTarget(&hTarget))
			{
				Skip("render target");
				return FALSE;
			}

			if( !m_bViewOpen || m_bViewDirty )
				OpenView( m_vVIEWPORT, FALSE, hTarget);

			return TRUE;
		}

		// A draw call that can not be done. Anything already set for it is dropped.
		HRESULT Skip( const char *pReason)
		{
			bgfx::discard();
			m_nSkipped++;

			if(m_pDUMP)
				fprintf( m_pDUMP, "skip %s: fvf=%x decl=%u stride=%u vb=%p\n", pReason, m_dwFVF, m_pVDECL ? m_pVDECL->m_dwStreams : 0, m_vSTREAM[0].m_nStride, (void *) m_vSTREAM[0].m_pVB);

			return D3D_OK;
		}

		// Binds the vertex streams of a draw call: stream 0 seen through the FVF, or the
		// streams of the vertex declaration. nStart is added to each stream's first vertex
		// and nCount vertices are needed from there; bAll binds static buffers up to their
		// end, for indexed draws. Returns the layout giving the shader variant, or NULL.
		TLAYOUT *SetStreams( INT nStart, UINT nCount, BOOL bAll)
		{
			if(!m_pVDECL)
			{
				TSTREAM& vStream = m_vSTREAM[0];

				if( !vStream.m_pVB || !vStream.m_nStride )
					return NULL;

				TLAYOUT& vLayout = GetLayout( m_dwFVF, vStream.m_nStride);
				if( !vLayout.m_bValid || !SetStream( 0, vStream, vLayout, m_dwFVF ^ (vStream.m_nStride << 24), nStart, nCount, bAll) )
					return NULL;

				return &vLayout;
			}

			if(!m_pVDECL->m_vMAIN.m_bValid)
				return NULL;

			uint8_t nSlot = 0;
			for( UINT i=0; i<STREAMS; i++)
				if( m_pVDECL->m_dwStreams & (1 << i) )
				{
					TSTREAM& vStream = m_vSTREAM[i];

					if( !vStream.m_pVB || !vStream.m_nStride )
						return NULL;

					// Layout keys of declarations are above the 32-bit FVF keys.
					TLAYOUT& vLayout = m_pVDECL->GetLayout( i, vStream.m_nStride);
					UINT64 qwKey = (UINT64(m_pVDECL->m_dwSerial) << 40) | (UINT64(i) << 32) | vStream.m_nStride;

					if( !vLayout.m_bValid || !SetStream( nSlot++, vStream, vLayout, qwKey, nStart, nCount, bAll) )
						return NULL;
				}

			return &m_pVDECL->m_vMAIN;
		}

		BOOL SetStream( uint8_t nSlot, TSTREAM& vStream, TLAYOUT& vLayout, UINT64 qwKey, INT nStart, UINT nCount, BOOL bAll)
		{
			CTVertexBufferBGFX *pVB = vStream.m_pVB;
			INT nFirst = INT(vStream.m_nOffset / vStream.m_nStride) + nStart;
			UINT nTotal = UINT(pVB->m_vDATA.size() / vStream.m_nStride);

			if( nFirst < 0 || UINT(nFirst) + nCount > nTotal )
				return FALSE;

			// Screen quads are tiny and frequently rewritten. Use the frame's
			// shared vertex stream instead of a committed resource for each tile.
			// Unclipped D3DImage tiles use XYZ + diffuse + UV with depth off.
			const bool screenImage = !m_pVDECL && !m_vRS[D3DRS_ZENABLE] &&
				m_dwFVF == (D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
			if(!bAll && nCount == 4 && ((vLayout.m_dwShader & 3) == 1 || screenImage) &&
				vLayout.m_vLayout.getStride() == vStream.m_nStride &&
				bgfx::getAvailTransientVertexBuffer(nCount, vLayout.m_vLayout) >= nCount)
			{
				bgfx::TransientVertexBuffer quad;
				bgfx::allocTransientVertexBuffer(&quad, nCount, vLayout.m_vLayout);
				const UINT bytes = nCount * vStream.m_nStride;
				memcpy(quad.data, pVB->m_vDATA.data() + UINT(nFirst) * vStream.m_nStride, bytes);
				g_vPERF.m_qwTransient += bytes;
				bgfx::setVertexBuffer(nSlot, &quad);
				++m_uiQuads;
				return TRUE;
			}

			bgfx::DynamicVertexBufferHandle hDynamic;

			if( pVB->m_bDynamic && pVB->GetDynamicHandle( qwKey, vLayout.m_vLayout, vStream.m_nStride, &hDynamic) )
				bgfx::setVertexBuffer( nSlot, hDynamic, UINT(nFirst), bAll ? nTotal - UINT(nFirst) : nCount);
			else if(pVB->m_bDynamic)
			{
				if( bgfx::getAvailTransientVertexBuffer( nCount, vLayout.m_vLayout) < nCount )
					return FALSE;

				bgfx::TransientVertexBuffer vTVB;
				bgfx::allocTransientVertexBuffer( &vTVB, nCount, vLayout.m_vLayout);
				memcpy( vTVB.data, &pVB->m_vDATA[nFirst * vStream.m_nStride], nCount * vStream.m_nStride);
				g_vPERF.m_qwTransient += nCount * vStream.m_nStride;
				bgfx::setVertexBuffer( nSlot, &vTVB);
			}
			else
				bgfx::setVertexBuffer( nSlot, pVB->GetHandle( qwKey, vLayout.m_vLayout), UINT(nFirst), bAll ? nTotal - UINT(nFirst) : nCount);

			return TRUE;
		}

		void SetDumpStream( INT nStart, UINT nCount, UINT nPrimitives)
		{
			TSTREAM& vStream = m_vSTREAM[0];
			INT nFirst = vStream.m_nStride ? INT(vStream.m_nOffset / vStream.m_nStride) + nStart : -1;

			if( !vStream.m_pVB || nFirst < 0 || (UINT(nFirst) + nCount) * vStream.m_nStride > vStream.m_pVB->m_vDATA.size() )
				SetDumpVertices( NULL, 0, 0, nPrimitives);
			else
				SetDumpVertices( &vStream.m_pVB->m_vDATA[nFirst * vStream.m_nStride], nCount, vStream.m_nStride, nPrimitives);
		}

		// bgfx has no triangle fans: they become indexed triangle lists.
		BOOL SetFanIndices( UINT nCount, const BYTE *pIndex, BOOL b32)
		{
			UINT nTriangles = nCount - 2;

			if( bgfx::getAvailTransientIndexBuffer( nTriangles * 3, true) < nTriangles * 3 )
				return FALSE;

			bgfx::TransientIndexBuffer vTIB;
			bgfx::allocTransientIndexBuffer( &vTIB, nTriangles * 3, true);
			uint32_t *pOut = (uint32_t *) vTIB.data;

			for( UINT i=0; i<nTriangles; i++)
			{
				UINT vFAN[3] = { 0, i + 1, i + 2};

				for( int j=0; j<3; j++)
				{
					UINT n = vFAN[j];
					*pOut++ = pIndex ? (b32 ? ((const uint32_t *) pIndex)[n] : ((const uint16_t *) pIndex)[n]) : n;
				}
			}

			bgfx::setIndexBuffer(&vTIB);
			return TRUE;
		}

		void SendUniform( TUNIFORM& vUniform, const FLOAT *pData, UINT nCount)
		{
			UINT nFloats = nCount * 4;

			if( vUniform.m_vSENT.size() >= nFloats && !memcmp( &vUniform.m_vSENT[0], pData, nFloats * sizeof(FLOAT)) )
				return;

			if( vUniform.m_vSENT.size() < nFloats )
				vUniform.m_vSENT.resize(nFloats);
			memcpy( &vUniform.m_vSENT[0], pData, nFloats * sizeof(FLOAT));

			bgfx::setUniform( vUniform.m_hUniform, pData, uint16_t(nCount));
		}

		// The transpose rows of a D3D matrix: row j holds column j, so p * M is dot(p, row j).
		static void MatrixRows( const D3DMATRIX& m, FLOAT *pOut, UINT nRows)
		{
			for( UINT j=0; j<nRows; j++)
				SetVec4( pOut + j * 4, m.m[0][j], m.m[1][j], m.m[2][j], m.m[3][j]);
		}

		static FLOAT GetMaterialSource( DWORD dwSource)
		{
			return dwSource == D3DMCS_COLOR1 ? 1.0f : dwSource == D3DMCS_COLOR2 ? 2.0f : 0.0f;
		}

		void SetVertexUniforms( DWORD dwShader, float actorLight)
		{
			BOOL bBlend = (dwShader & 3) == 2;
			DWORD dwBlend = m_vRS[D3DRS_VERTEXBLEND];
			FLOAT fMode = 0.0f;
			FLOAT fWeights = 0.0f;

			if( bBlend && dwBlend != D3DVBF_DISABLE && dwBlend != D3DVBF_TWEENING )
			{
				fMode = m_vRS[D3DRS_INDEXEDVERTEXBLENDENABLE] ? 2.0f : 1.0f;
				fWeights = dwBlend == D3DVBF_0WEIGHTS ? 0.0f : FLOAT(dwBlend);
			}

			// The palette: the whole used range when blending, else only world matrix 0.
			// Each group below is only built again when one of its states was set: the
			// engine sets the camera and the lights once for many draws.
			UINT nWorld = fMode > 0.0f ? (fMode > 1.5f ? m_nWorldCount : 4) : 1;
			auto& capture = WorldCapture();
			if(capture.recording && fMode > 0.0f)
				++capture.frame.skinned;

			if( m_bWorldDirty || nWorld > m_nWorldSent )
			{
				// Keep the full palette for indexed skinning. A rigid draw between
				// bone writes and a blended draw must not discard pending rows.
				const UINT count = capture.optimized ? TMin(nWorld, m_nDirtyEnd) : nWorld;
				for( UINT i=0; i<count; i++)
					MatrixRows( m_vWORLD[i], &m_vPackedWorld[i * 12], 3);
				if(nWorld >= m_nDirtyEnd)
					m_nDirtyEnd = 0;
				if(capture.recording)
					capture.frame.packed += count;
				SendUniform( m_vWORLDU, m_vPackedWorld, nWorld * 3);
				m_bWorldDirty = FALSE;
				m_nWorldSent = nWorld;
			}

			if(m_bCameraDirty)
			{
				FLOAT vMATRIX[16];
				// ffp_vs projects a shared view-space position for camera draws.
				MatrixRows( m_vPROJ, vMATRIX, 4);
				SendUniform( m_vVIEWPROJU, vMATRIX, 4);

				MatrixRows( m_vVIEW, vMATRIX, 4);
				SendUniform( m_vVIEWU, vMATRIX, 4);

				D3DXMATRIX vINVVIEW;
				if(!D3DXMatrixInverse( &vINVVIEW, NULL, (const D3DXMATRIX *) &m_vVIEW))
					D3DXMatrixIdentity(&vINVVIEW);

				m_vCAMERA = D3DXVECTOR3( vINVVIEW._41, vINVVIEW._42, vINVVIEW._43);
				m_bCameraDirty = FALSE;
			}

			FLOAT vVS[VS_PARAMS * 4];

			DWORD dwFogMode = m_vRS[D3DRS_FOGTABLEMODE] != D3DFOG_NONE ? m_vRS[D3DRS_FOGTABLEMODE] : m_vRS[D3DRS_FOGVERTEXMODE];
			FLOAT fFogMode = dwFogMode == D3DFOG_LINEAR ? 3.0f : dwFogMode == D3DFOG_EXP2 ? 2.0f : dwFogMode == D3DFOG_EXP ? 1.0f : 0.0f;

			SetVec4( &vVS[0], fMode, fWeights, m_vRS[D3DRS_LIGHTING] ? 1.0f : 0.0f, m_vRS[D3DRS_NORMALIZENORMALS] ? 1.0f : 0.0f);
			SetVec4( &vVS[4],
				GetMaterialSource(m_vRS[D3DRS_DIFFUSEMATERIALSOURCE]),
				GetMaterialSource(m_vRS[D3DRS_SPECULARMATERIALSOURCE]),
				GetMaterialSource(m_vRS[D3DRS_AMBIENTMATERIALSOURCE]),
				GetMaterialSource(m_vRS[D3DRS_EMISSIVEMATERIALSOURCE]));
			SetVec4( &vVS[8], m_vRS[D3DRS_COLORVERTEX] ? 1.0f : 0.0f, m_vRS[D3DRS_SPECULARENABLE] ? 1.0f : 0.0f, FLOAT(nWorld), m_vMATERIAL.Power);
			ColorToVec4( m_vRS[D3DRS_AMBIENT], &vVS[12]);
			SetVec4( &vVS[16], FLOAT(m_vVIEWPORT.X), FLOAT(m_vVIEWPORT.Y), FLOAT(TMax( 1U, m_vVIEWPORT.Width)), FLOAT(TMax( 1U, m_vVIEWPORT.Height)));
			SetVec4( &vVS[20], m_vVIEWPORT.MinZ, m_vVIEWPORT.MaxZ, m_bHomogeneousDepth ? 1.0f : 0.0f, DWToFloat(m_vRS[D3DRS_DEPTHBIAS]));
			SetVec4( &vVS[24], fFogMode, DWToFloat(m_vRS[D3DRS_FOGSTART]), DWToFloat(m_vRS[D3DRS_FOGEND]), DWToFloat(m_vRS[D3DRS_FOGDENSITY]));
			SetVec4( &vVS[28], m_vRS[D3DRS_RANGEFOGENABLE] ? 1.0f : 0.0f, m_vRS[D3DRS_FOGENABLE] ? 1.0f : 0.0f, m_bFlipY ? 1.0f : 0.0f, 0.0f);
			SetVec4( &vVS[32], m_vCAMERA.x, m_vCAMERA.y, m_vCAMERA.z, actorLight);
			SendUniform( m_vVSU, vVS, VS_PARAMS);

			FLOAT vMATERIAL[16];
			SetColor( &vMATERIAL[0], m_vMATERIAL.Diffuse);
			SetColor( &vMATERIAL[4], m_vMATERIAL.Ambient);
			SetColor( &vMATERIAL[8], m_vMATERIAL.Specular);
			SetColor( &vMATERIAL[12], m_vMATERIAL.Emissive);
			SendUniform( m_vMATERIALU, vMATERIAL, 4);

			if(m_bLightsDirty)
				SetLightUniforms();
			if(m_bTexDirty)
				SetTexUniforms();
		}

		void SetLightUniforms()
		{
			FLOAT vLIGHTS[MAX_LIGHTS * 7 * 4];
			ZeroMemory( vLIGHTS, sizeof(vLIGHTS));
			m_bLightsDirty = FALSE;

			for( DWORD i=0; i<MAX_LIGHTS; i++)
			{
				std::map< DWORD, BOOL>::iterator itON = m_mapLIGHTON.find(i);
				std::map< DWORD, D3DLIGHT9>::iterator itLIGHT = m_mapLIGHT.find(i);

				if( itON == m_mapLIGHTON.end() || !(*itON).second || itLIGHT == m_mapLIGHT.end() )
					continue;

				const D3DLIGHT9& vLIGHT = (*itLIGHT).second;
				FLOAT *pLIGHT = &vLIGHTS[i * 28];

				SetVec4( &pLIGHT[0], FLOAT(vLIGHT.Type), 1.0f, vLIGHT.Range > 0.0f ? vLIGHT.Range : 1.0e30f, 0.0f);
				SetVec4( &pLIGHT[4], vLIGHT.Position.x, vLIGHT.Position.y, vLIGHT.Position.z, 1.0f);
				SetVec4( &pLIGHT[8], vLIGHT.Direction.x, vLIGHT.Direction.y, vLIGHT.Direction.z, 0.0f);
				SetColor( &pLIGHT[12], vLIGHT.Diffuse);
				SetColor( &pLIGHT[16], vLIGHT.Specular);
				SetColor( &pLIGHT[20], vLIGHT.Ambient);
				SetVec4( &pLIGHT[24], vLIGHT.Attenuation0, vLIGHT.Attenuation1, vLIGHT.Attenuation2, vLIGHT.Falloff);
			}
			SendUniform( m_vLIGHTSU, vLIGHTS, MAX_LIGHTS * 7);
		}

		void SetTexUniforms()
		{
			m_bTexDirty = FALSE;
			m_nUVBuilds++;
			FLOAT vTEX[16 * 4];
			ZeroMemory( vTEX, sizeof(vTEX));

			for( int i=0; i<SHADER_STAGES; i++)
			{
				BOOL bTransform = (m_vTSS[i][D3DTSS_TEXTURETRANSFORMFLAGS] & 0xFF) != D3DTTFF_DISABLE;

				MatrixRows( m_vTEXMAT[i], &vTEX[i * 16], 2);
				SetVec4( &vTEX[i * 16 + 8], FLOAT(m_vTSS[i][D3DTSS_TEXCOORDINDEX] & 0xFFFF), bTransform ? 1.0f : 0.0f, 0.0f, 0.0f);
			}
			SendUniform( m_vTEXXFORMU, vTEX, 16);
		}

		// D3DTA_* as select (0 diffuse, 1 current, 2 texture, 3 factor, 4 specular, 5 temp,
		// 6 constant) and modifier (complement 1 + alpha replicate 2).
		static void StageArg( DWORD dwArg, FLOAT *pSelect, FLOAT *pModifier)
		{
			*pSelect = FLOAT(dwArg & D3DTA_SELECTMASK);
			*pModifier = ((dwArg & D3DTA_COMPLEMENT) ? 1.0f : 0.0f) + ((dwArg & D3DTA_ALPHAREPLICATE) ? 2.0f : 0.0f);
		}

		// The weights of a D3DTA argument in ffp_fs_fast.sc: diffuse, texture, texture
		// factor, constant. FALSE when the argument needs ffp_fs.sc.
		static BOOL GetFastArg( DWORD dwArg, FLOAT *p)
		{
			SetVec4( p, 0.0f, 0.0f, 0.0f, 0.0f);

			switch(dwArg)
			{
			case D3DTA_DIFFUSE	:
			case D3DTA_CURRENT	: p[0] = 1.0f; return TRUE;	// the current color of stage 0 is the diffuse
			case D3DTA_TEXTURE	: p[1] = 1.0f; return TRUE;
			case D3DTA_TFACTOR	: p[2] = 1.0f; return TRUE;
			}

			return FALSE;
		}

		// An operation of stage 0 as two arguments to multiply, like ffp_fs.sc: an operation
		// reading the texture of a stage without one passes the diffuse color through.
		static BOOL GetFastOp( DWORD dwOp, DWORD dwArg1, DWORD dwArg2, BOOL bBound, FLOAT *p1, FLOAT *p2)
		{
			SetVec4( p1, 1.0f, 0.0f, 0.0f, 0.0f);
			SetVec4( p2, 0.0f, 0.0f, 0.0f, 1.0f);

			switch(dwOp)
			{
			case D3DTOP_SELECTARG1	: return (!bBound && dwArg1 == D3DTA_TEXTURE) || GetFastArg( dwArg1, p1);
			case D3DTOP_SELECTARG2	: return (!bBound && dwArg2 == D3DTA_TEXTURE) || GetFastArg( dwArg2, p1);
			case D3DTOP_MODULATE	:
				if( !bBound && (dwArg1 == D3DTA_TEXTURE || dwArg2 == D3DTA_TEXTURE) )
					return TRUE;

				return GetFastArg( dwArg1, p1) && GetFastArg( dwArg2, p2);
			}

			return FALSE;
		}

		// Whether ffp_fs_fast.sc can draw the stages, and its u_tFast when it can. Most
		// draws of the engine use stage 0 alone.
		BOOL GetFastStage( FLOAT *pFAST)
		{
			DWORD *pTSS = m_vTSS[0];
			DWORD dwAlphaOp = pTSS[D3DTSS_ALPHAOP];

			if( m_vTSS[1][D3DTSS_COLOROP] != D3DTOP_DISABLE || pTSS[D3DTSS_COLOROP] == D3DTOP_DISABLE )
				return FALSE;

			if(!GetFastOp( pTSS[D3DTSS_COLOROP], pTSS[D3DTSS_COLORARG1], pTSS[D3DTSS_COLORARG2], m_vSTAGEBOUND[0], &pFAST[0], &pFAST[4]))
				return FALSE;

			// A disabled alpha keeps the diffuse alpha.
			if( dwAlphaOp == D3DTOP_DISABLE )
			{
				SetVec4( &pFAST[8], 1.0f, 0.0f, 0.0f, 0.0f);
				SetVec4( &pFAST[12], 0.0f, 0.0f, 0.0f, 1.0f);

				return TRUE;
			}

			return GetFastOp( dwAlphaOp, pTSS[D3DTSS_ALPHAARG1], pTSS[D3DTSS_ALPHAARG2], m_vSTAGEBOUND[0], &pFAST[8], &pFAST[12]);
		}

		void SetPixelUniforms( BOOL bFast, const FLOAT *pFAST, bool outdoor)
		{
			if(bFast)
				SendUniform( m_vFASTU, pFAST, 4);
			else
				SetStageUniforms();

			SetPSUniforms(outdoor);
		}

		void SetStageUniforms()
		{
			FLOAT vSTAGE[16 * 4];
			BOOL bDisabled = FALSE;

			for( int i=0; i<SHADER_STAGES; i++)
			{
				FLOAT *p = &vSTAGE[i * 16];
				DWORD *pTSS = m_vTSS[i];
				DWORD dwColorOp = bDisabled ? D3DTOP_DISABLE : pTSS[D3DTSS_COLOROP];

				if( dwColorOp == D3DTOP_DISABLE )
					bDisabled = TRUE;

				p[0] = FLOAT(dwColorOp);
				StageArg( pTSS[D3DTSS_COLORARG1], &p[1], &p[4]);
				StageArg( pTSS[D3DTSS_COLORARG2], &p[2], &p[5]);
				StageArg( pTSS[D3DTSS_COLORARG0], &p[3], &p[6]);
				p[7] = 0.0f;

				p[8] = FLOAT(pTSS[D3DTSS_ALPHAOP]);
				StageArg( pTSS[D3DTSS_ALPHAARG1], &p[9], &p[12]);
				StageArg( pTSS[D3DTSS_ALPHAARG2], &p[10], &p[13]);
				StageArg( pTSS[D3DTSS_ALPHAARG0], &p[11], &p[14]);
				p[15] = 0.0f;
			}
			SendUniform( m_vSTAGEU, vSTAGE, 16);
		}

		void SetPSUniforms(bool outdoor)
		{
			FLOAT vPS[PS_PARAMS * 4];
			ColorToVec4( m_vRS[D3DRS_TEXTUREFACTOR], &vPS[0]);
			SetVec4( &vPS[4], m_vRS[D3DRS_ALPHATESTENABLE] ? 1.0f : 0.0f, FLOAT(m_vRS[D3DRS_ALPHAFUNC]), FLOAT(m_vRS[D3DRS_ALPHAREF] & 0xFF), m_vRS[D3DRS_SPECULARENABLE] ? 1.0f : 0.0f);
			ColorToVec4( m_vRS[D3DRS_FOGCOLOR], &vPS[8]);
			vPS[11] = m_vRS[D3DRS_FOGENABLE] ? 1.0f : 0.0f;
			// Only the map's own fog on outdoor geometry. Preserve custom
			// material fog (including black in additive and lightmap passes).
			if(outdoor && m_vRS[D3DRS_FOGENABLE] &&
				(m_vRS[D3DRS_FOGTABLEMODE] || m_vRS[D3DRS_FOGVERTEXMODE]) &&
				((m_vRS[D3DRS_FOGCOLOR] ^ fogColor) & 0x00ffffff) == 0)
			{
				vPS[11] = 2.0f;
				++m_fx.outdoorFogDraws;
			}

			for( int i=0; i<SHADER_STAGES; i++)
			{
				vPS[12 + i] = m_vSTAGEBOUND[i] ? 1.0f : 0.0f;
				vPS[16 + i] = DWToFloat(m_vSAMP[i][D3DSAMP_MIPMAPLODBIAS]);
				ColorToVec4( m_vTSS[i][D3DTSS_CONSTANT], &vPS[20 + i * 4]);
			}
			// Only the repeating detail sample. Leave the base tile, geometry
			// texture and cached sampler state alone for all subsequent draws.
			if(terrainDetail && m_fx.filterDetail && m_vSTAGEBOUND[0] &&
				static_cast<CTTextureBGFX*>(m_pTEXTURE[0])->m_nLevels > 1)
				vPS[16] += 0.25f;
			SendUniform( m_vPSU, vPS, PS_PARAMS);
		}

		static uint32_t GetAddressFlags( DWORD dwAddress, uint32_t dwMirror, uint32_t dwClamp, uint32_t dwBorder)
		{
			switch(dwAddress)
			{
			case D3DTADDRESS_MIRROR		:
			case D3DTADDRESS_MIRRORONCE	: return dwMirror;
			case D3DTADDRESS_CLAMP		: return dwClamp;
			case D3DTADDRESS_BORDER		: return dwBorder;
			}

			return 0;
		}

		uint32_t GetSamplerFlags( int nStage)
		{
			if(WorldCapture().optimized && m_vSamplerValid[nStage])
			{
				if(WorldCapture().recording)
					++WorldCapture().frame.samplerHits;
				return m_vSamplerFlags[nStage];
			}
			DWORD *pSAMP = m_vSAMP[nStage];
			uint32_t dwFlags = BGFX_SAMPLER_BORDER_COLOR(0);

			dwFlags |= GetAddressFlags( pSAMP[D3DSAMP_ADDRESSU], BGFX_SAMPLER_U_MIRROR, BGFX_SAMPLER_U_CLAMP, BGFX_SAMPLER_U_BORDER);
			dwFlags |= GetAddressFlags( pSAMP[D3DSAMP_ADDRESSV], BGFX_SAMPLER_V_MIRROR, BGFX_SAMPLER_V_CLAMP, BGFX_SAMPLER_V_BORDER);

			if( pSAMP[D3DSAMP_MAGFILTER] == D3DTEXF_POINT )
				dwFlags |= BGFX_SAMPLER_MAG_POINT;
			else if( pSAMP[D3DSAMP_MAGFILTER] == D3DTEXF_ANISOTROPIC )
				dwFlags |= BGFX_SAMPLER_MAG_ANISOTROPIC;

			if( pSAMP[D3DSAMP_MINFILTER] == D3DTEXF_POINT )
				dwFlags |= BGFX_SAMPLER_MIN_POINT;
			else if( pSAMP[D3DSAMP_MINFILTER] == D3DTEXF_ANISOTROPIC )
				dwFlags |= BGFX_SAMPLER_MIN_ANISOTROPIC;

			if( pSAMP[D3DSAMP_MIPFILTER] != D3DTEXF_LINEAR )
				dwFlags |= BGFX_SAMPLER_MIP_POINT;

			m_vSamplerFlags[nStage] = dwFlags;
			m_vSamplerValid[nStage] = true;
			return dwFlags;
		}

		// Without an alpha channel in the render target (the X8R8G8B8 back buffer), D3D9 reads
		// the destination alpha as 1.
		static uint64_t GetBlend( DWORD dwBlend, BOOL bDestAlpha)
		{
			if(!bDestAlpha)
				switch(dwBlend)
				{
				case D3DBLEND_DESTALPHA		: return BGFX_STATE_BLEND_ONE;
				case D3DBLEND_INVDESTALPHA	:
				case D3DBLEND_SRCALPHASAT	: return BGFX_STATE_BLEND_ZERO;
				}

			switch(dwBlend)
			{
			case D3DBLEND_ZERO				: return BGFX_STATE_BLEND_ZERO;
			case D3DBLEND_ONE				: return BGFX_STATE_BLEND_ONE;
			case D3DBLEND_SRCCOLOR			: return BGFX_STATE_BLEND_SRC_COLOR;
			case D3DBLEND_INVSRCCOLOR		: return BGFX_STATE_BLEND_INV_SRC_COLOR;
			case D3DBLEND_SRCALPHA			: return BGFX_STATE_BLEND_SRC_ALPHA;
			case D3DBLEND_INVSRCALPHA		: return BGFX_STATE_BLEND_INV_SRC_ALPHA;
			case D3DBLEND_DESTALPHA			: return BGFX_STATE_BLEND_DST_ALPHA;
			case D3DBLEND_INVDESTALPHA		: return BGFX_STATE_BLEND_INV_DST_ALPHA;
			case D3DBLEND_DESTCOLOR			: return BGFX_STATE_BLEND_DST_COLOR;
			case D3DBLEND_INVDESTCOLOR		: return BGFX_STATE_BLEND_INV_DST_COLOR;
			case D3DBLEND_SRCALPHASAT		: return BGFX_STATE_BLEND_SRC_ALPHA_SAT;
			case D3DBLEND_BLENDFACTOR		: return BGFX_STATE_BLEND_FACTOR;
			case D3DBLEND_INVBLENDFACTOR	: return BGFX_STATE_BLEND_INV_FACTOR;
			}

			return BGFX_STATE_BLEND_ONE;
		}

		static uint64_t GetBlendEquation( DWORD dwOp)
		{
			switch(dwOp)
			{
			case D3DBLENDOP_SUBTRACT	: return BGFX_STATE_BLEND_EQUATION_SUB;
			case D3DBLENDOP_REVSUBTRACT	: return BGFX_STATE_BLEND_EQUATION_REVSUB;
			case D3DBLENDOP_MIN			: return BGFX_STATE_BLEND_EQUATION_MIN;
			case D3DBLENDOP_MAX			: return BGFX_STATE_BLEND_EQUATION_MAX;
			}

			return BGFX_STATE_BLEND_EQUATION_ADD;
		}

		static uint64_t GetDepthTest( DWORD dwFunc)
		{
			switch(dwFunc)
			{
			case D3DCMP_NEVER			: return BGFX_STATE_DEPTH_TEST_NEVER;
			case D3DCMP_LESS			: return BGFX_STATE_DEPTH_TEST_LESS;
			case D3DCMP_EQUAL			: return BGFX_STATE_DEPTH_TEST_EQUAL;
			case D3DCMP_LESSEQUAL		: return BGFX_STATE_DEPTH_TEST_LEQUAL;
			case D3DCMP_GREATER			: return BGFX_STATE_DEPTH_TEST_GREATER;
			case D3DCMP_NOTEQUAL		: return BGFX_STATE_DEPTH_TEST_NOTEQUAL;
			case D3DCMP_GREATEREQUAL	: return BGFX_STATE_DEPTH_TEST_GEQUAL;
			}

			return BGFX_STATE_DEPTH_TEST_ALWAYS;
		}

		uint64_t GetState( D3DPRIMITIVETYPE nType, uint32_t *pFactor, bool worldMesh, bool actor)
		{
			uint64_t dwState = 0;
			DWORD dwWrite = m_vRS[D3DRS_COLORWRITEENABLE];

			if( dwWrite & D3DCOLORWRITEENABLE_RED ) dwState |= BGFX_STATE_WRITE_R;
			if( dwWrite & D3DCOLORWRITEENABLE_GREEN ) dwState |= BGFX_STATE_WRITE_G;
			if( dwWrite & D3DCOLORWRITEENABLE_BLUE ) dwState |= BGFX_STATE_WRITE_B;
			if( (dwWrite & D3DCOLORWRITEENABLE_ALPHA) && HasAlpha(m_pRTARGET->m_vDESC.Format) ) dwState |= BGFX_STATE_WRITE_A;

			if( m_vRS[D3DRS_ZENABLE] && m_pDEPTH )
			{
				dwState |= GetDepthTest(m_vRS[D3DRS_ZFUNC]);

				if(m_vRS[D3DRS_ZWRITEENABLE])
					dwState |= BGFX_STATE_WRITE_Z;
			}

			// A flipped picture turns the winding around.
			if( m_vRS[D3DRS_CULLMODE] == (m_bFlipY ? D3DCULL_CCW : D3DCULL_CW) )
				dwState |= BGFX_STATE_CULL_CW;
			else if( m_vRS[D3DRS_CULLMODE] == (m_bFlipY ? D3DCULL_CW : D3DCULL_CCW) )
				dwState |= BGFX_STATE_CULL_CCW;

			*pFactor = 0;
			if(m_vRS[D3DRS_ALPHABLENDENABLE])
			{
				BOOL bDestAlpha = HasAlpha(m_pRTARGET->m_vDESC.Format);
				uint64_t dwSrc = GetBlend( m_vRS[D3DRS_SRCBLEND], bDestAlpha);
				uint64_t dwDest = GetBlend( m_vRS[D3DRS_DESTBLEND], bDestAlpha);
				uint64_t dwSrcA = dwSrc;
				uint64_t dwDestA = dwDest;
				uint64_t dwOp = GetBlendEquation(m_vRS[D3DRS_BLENDOP]);
				uint64_t dwOpA = dwOp;

				// BOTHSRCALPHA / BOTHINVSRCALPHA set the source and destination at once.
				if( m_vRS[D3DRS_SRCBLEND] == D3DBLEND_BOTHSRCALPHA || m_vRS[D3DRS_SRCBLEND] == D3DBLEND_BOTHINVSRCALPHA )
				{
					BOOL bInv = m_vRS[D3DRS_SRCBLEND] == D3DBLEND_BOTHINVSRCALPHA;

					dwSrc = dwSrcA = bInv ? BGFX_STATE_BLEND_INV_SRC_ALPHA : BGFX_STATE_BLEND_SRC_ALPHA;
					dwDest = dwDestA = bInv ? BGFX_STATE_BLEND_SRC_ALPHA : BGFX_STATE_BLEND_INV_SRC_ALPHA;
				}

				if(m_vRS[D3DRS_SEPARATEALPHABLENDENABLE])
				{
					dwSrcA = GetBlend( m_vRS[D3DRS_SRCBLENDALPHA], bDestAlpha);
					dwDestA = GetBlend( m_vRS[D3DRS_DESTBLENDALPHA], bDestAlpha);
					dwOpA = GetBlendEquation(m_vRS[D3DRS_BLENDOPALPHA]);
				}

				// Only the private HDR scene stores surface tags. Terrain uses
				// standard source-over, so alpha tends to 191/255 independently
				// of the number of tile layers. Preserve RGB and cutout coverage.
				const bool ground = worldMesh && terrain && m_fx.matte &&
					(dwState & BGFX_STATE_WRITE_Z) && !actor &&
					dwSrc == BGFX_STATE_BLEND_SRC_ALPHA && dwDest == BGFX_STATE_BLEND_INV_SRC_ALPHA;
				if(worldMesh && (dwState & BGFX_STATE_WRITE_Z))
				{
					dwState |= BGFX_STATE_WRITE_A;
					dwSrcA = actor ? BGFX_STATE_BLEND_ZERO : ground ? BGFX_STATE_BLEND_FACTOR : BGFX_STATE_BLEND_ONE;
					dwDestA = actor ? BGFX_STATE_BLEND_ZERO : BGFX_STATE_BLEND_INV_SRC_ALPHA;
					dwOpA = BGFX_STATE_BLEND_EQUATION_ADD;
				}

				dwState |= BGFX_STATE_BLEND_FUNC_SEPARATE( dwSrc, dwDest, dwSrcA, dwDestA) | BGFX_STATE_BLEND_EQUATION_SEPARATE( dwOp, dwOpA);

				D3DCOLOR dwFactor = m_vRS[D3DRS_BLENDFACTOR];
				*pFactor = (dwFactor << 8) | (dwFactor >> 24);
				if(ground) *pFactor = 191;
			}
			else if(actor && (dwState & BGFX_STATE_WRITE_Z))
			{
				dwState |= BGFX_STATE_WRITE_A | BGFX_STATE_BLEND_FUNC_SEPARATE(
					BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_ZERO, BGFX_STATE_BLEND_ZERO, BGFX_STATE_BLEND_ZERO);
			}

			else if(worldMesh && (dwState & BGFX_STATE_WRITE_Z))
				dwState |= BGFX_STATE_WRITE_A;

			switch(nType)
			{
			case D3DPT_TRIANGLESTRIP	: dwState |= BGFX_STATE_PT_TRISTRIP; break;
			case D3DPT_LINELIST			: dwState |= BGFX_STATE_PT_LINES; break;
			case D3DPT_LINESTRIP		: dwState |= BGFX_STATE_PT_LINESTRIP; break;
			case D3DPT_POINTLIST		: dwState |= BGFX_STATE_PT_POINTS; break;
			}

			return dwState;
		}

		// Diagnostics: while %TEMP%\tclient-bgfx-highlight.flag exists, the draw calls it
		// selects are drawn solid magenta, over everything.
		HRESULT Submit( D3DPRIMITIVETYPE nType, TLAYOUT& vLayout)
		{
			if( !m_bHighlight || m_vTSS[1][D3DTSS_COLOROP] != D3DTOP_MODULATE2X ||
				m_vRS[D3DRS_SRCBLEND] != D3DBLEND_SRCALPHA || m_vRS[D3DRS_DESTBLEND] != D3DBLEND_DESTALPHA )
				return SubmitDraw( nType, vLayout);

			std::vector<DWORD> vRS( m_vRS, m_vRS + RENDER_STATES);
			std::vector<DWORD> vTSS( &m_vTSS[0][0], &m_vTSS[0][0] + TEXTURE_STAGES * STAGE_STATES);

			// 1 magenta, 2 own colors opaque, 3 no depth test, 4 no alpha test, 5 no fog,
			// 6 no stage 1, 7 no lighting.
			switch(m_nHighlight)
			{
			case 8	:
			case 9	:
				// 8 the texture alone, 9 the lit diffuse color alone, opaque.
				m_vTSS[0][D3DTSS_COLOROP] = D3DTOP_SELECTARG1;
				m_vTSS[0][D3DTSS_COLORARG1] = m_nHighlight == 8 ? D3DTA_TEXTURE : D3DTA_DIFFUSE;
				m_vTSS[0][D3DTSS_ALPHAOP] = D3DTOP_SELECTARG1;
				m_vTSS[0][D3DTSS_ALPHAARG1] = D3DTA_TFACTOR;
				m_vTSS[1][D3DTSS_COLOROP] = D3DTOP_DISABLE;
				m_vRS[D3DRS_ALPHABLENDENABLE] = FALSE;
				m_vRS[D3DRS_ALPHATESTENABLE] = FALSE;
				m_vRS[D3DRS_ZENABLE] = FALSE;
				m_vRS[D3DRS_FOGENABLE] = FALSE;
				m_vRS[D3DRS_CULLMODE] = D3DCULL_NONE;
				break;

			case 1	:
				m_vRS[D3DRS_TEXTUREFACTOR] = 0xFFFF00FF;
				m_vTSS[0][D3DTSS_COLOROP] = D3DTOP_SELECTARG1;
				m_vTSS[0][D3DTSS_COLORARG1] = D3DTA_TFACTOR;
				m_vTSS[0][D3DTSS_ALPHAOP] = D3DTOP_SELECTARG1;
				m_vTSS[0][D3DTSS_ALPHAARG1] = D3DTA_TFACTOR;
				m_vTSS[1][D3DTSS_COLOROP] = D3DTOP_DISABLE;

			case 2	:
				m_vRS[D3DRS_ALPHABLENDENABLE] = FALSE;
				m_vRS[D3DRS_ALPHATESTENABLE] = FALSE;
				m_vRS[D3DRS_ZENABLE] = FALSE;
				m_vRS[D3DRS_FOGENABLE] = FALSE;
				m_vRS[D3DRS_CULLMODE] = D3DCULL_NONE;
				break;

			case 3	: m_vRS[D3DRS_ZENABLE] = FALSE; break;
			case 4	: m_vRS[D3DRS_ALPHATESTENABLE] = FALSE; break;
			case 5	: m_vRS[D3DRS_FOGENABLE] = FALSE; break;
			case 6	: m_vTSS[1][D3DTSS_COLOROP] = D3DTOP_DISABLE; break;
			case 7	: m_vRS[D3DRS_LIGHTING] = FALSE; break;
			}

			HRESULT hr = SubmitDraw( nType, vLayout);

			memcpy( m_vRS, &vRS[0], vRS.size() * sizeof(DWORD));
			memcpy( &m_vTSS[0][0], &vTSS[0], vTSS.size() * sizeof(DWORD));

			return hr;
		}

		void PrepareUiTexture(CTTexture* texture) override
		{
			auto* tile = static_cast<CTTextureBGFX*>(texture);
			if(tile && !tile->IsTarget())
				tile->GetHandle();
		}

#include "TWorldEffectsBGFX.inl"

		HRESULT SubmitDraw( D3DPRIMITIVETYPE nType, TLAYOUT& vLayout)
		{
			if( (m_nPerfTest & 4) && (vLayout.m_dwShader & 3) == 2 )
				return Skip("perf test");

			// ffp_fs.sc stops at the first disabled color stage. Resolve live handles
			// once per draw only: GetHandle may upload dirty data or recreate a target.
			bgfx::TextureHandle handles[SHADER_STAGES];
			int stages = 0;
			for( ; stages < SHADER_STAGES && m_vTSS[stages][D3DTSS_COLOROP] != D3DTOP_DISABLE; ++stages)
			{
				auto *texture = static_cast<CTTextureBGFX *>(m_pTEXTURE[stages]);
				if(texture)
					handles[stages] = texture->GetHandle();
				m_vSTAGEBOUND[stages] = texture && bgfx::isValid(handles[stages]);
			}
			for( int i=stages; i<SHADER_STAGES; ++i)
				m_vSTAGEBOUND[i] = FALSE;

			FLOAT vFAST[16];
			BOOL bFast = GetFastStage(vFAST);
			const bool geometry = m_fx.active && m_pRTARGET == m_pBACKBUF && (vLayout.m_dwShader & 3) != 1;
			const bool surface = geometry && water;
			const bool cutout = m_vRS[D3DRS_ALPHATESTENABLE] && m_vSTAGEBOUND[0] &&
				(m_vRS[D3DRS_ALPHAFUNC] == D3DCMP_GREATER || m_vRS[D3DRS_ALPHAFUNC] == D3DCMP_GREATEREQUAL);
			// Alpha testing alone also matches stonework, fences and tents.
			// Check the actual stage-0 material per part, including mixed meshes.
			const bool foliage = geometry && casters && plantHeight > 0 && cutout &&
				(vLayout.m_dwShader & 3) == 0 && m_pTEXTURE[0]->m_bWindFoliage;
			if(foliage && !shadowOnly && m_fx.stats)
			{
				++m_fx.leaves;
				if(static_cast<CTTextureBGFX*>(m_pTEXTURE[0])->m_nLevels > 1)
					++m_fx.leafMips;
			}
			const bool sway = foliage && m_fx.windStrength > 0;
			const bool ridge = geometry && distant;
			DWORD programKey = vLayout.m_dwShader | (surface ? PROGRAM_WATER : bFast ? PROGRAM_FAST : 0);
			if(!shadowOnly && (ridge || foliage))
			{
				SetLandscape(ridge ? 1.0f : 2.0f);
				programKey |= PROGRAM_LANDSCAPE;
				if(ridge) ++m_fx.ridgeDraws;
			}
			bgfx::ProgramHandle hProgram = GetProgram(programKey);

			if(!bgfx::isValid(hProgram))
			{
				return Skip("no program");
			}

			for( int i=0; i<stages; ++i)
			{
				if(!m_vSTAGEBOUND[i])
					continue;

				uint32_t flags = GetSamplerFlags(i);
				if(m_nPerfTest & 2)
					flags &= ~uint32_t(BGFX_SAMPLER_MIN_ANISOTROPIC | BGFX_SAMPLER_MAG_ANISOTROPIC);
				bgfx::setTexture( uint8_t(i), m_hSAMPLER[i], handles[i], flags);
				m_nTextureBindings++;
			}

			const bool actor = geometry && casters && (actorPass || (vLayout.m_dwShader & 3) == 2);
			float actorLight = 0;
			if(actor && actorPass && exterior && !shadowOnly && m_fx.actorLighting &&
				(vLayout.m_dwShader & 4) && m_vRS[D3DRS_LIGHTING] && m_vRS[D3DRS_ZWRITEENABLE] &&
				(m_vRS[D3DRS_COLORWRITEENABLE] & D3DCOLORWRITEENABLE_RED))
			{
				actorLight = attachmentPass ? 2.0f : 1.0f;
				if(attachmentPass) ++m_fx.attachmentDraws;
				else ++m_fx.actorDraws;
			}
			SetVertexUniforms(vLayout.m_dwShader,actorLight);
			if(!shadowOnly)
				SetPixelUniforms( bFast, vFAST, geometry && exterior && casters && !distant && !surface);

			uint32_t dwFactor;
			if(actor && (vLayout.m_dwShader & 3) == 0 && WorldCapture().recording)
				++WorldCapture().frame.rigidActorDraws;
			uint64_t dwState = GetState( nType, &dwFactor, geometry && casters, actor);

			if( m_nPerfTest & 8 )
				dwState &= ~(BGFX_STATE_BLEND_MASK | BGFX_STATE_BLEND_EQUATION_MASK);
			if( m_nPerfTest & 1 )
				bgfx::setScissor( 0, 0, 1, 1);

			if(ridge)
			{
				// Horizon tiles are not sorted. Let the closest ridge win even
				// where multiple tiles overlap, independent of submission order.
				dwState &= ~BGFX_STATE_DEPTH_TEST_MASK;
				dwState |= BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LEQUAL;
			}
			if(surface)
			{
				SetLandscape(m_fx.sky ? 0.0f : -1.0f);
				bgfx::setTexture(4, m_fx.waterSampler, bgfx::getTexture(m_fx.snapshot), FX_LINEAR);
				bgfx::setUniform(m_fx.sceneData, m_fx.data, Effects::SceneVectors);
				dwState &= ~(BGFX_STATE_BLEND_MASK | BGFX_STATE_BLEND_EQUATION_MASK);
				++m_fx.waterDraws;
			}
			if(geometry && terrain && m_fx.stats)
			{
				++m_fx.terrainDraws;
				if(terrainDetail && m_vSTAGEBOUND[0])
				{
					++m_fx.detailDraws;
					if(static_cast<CTTextureBGFX*>(m_pTEXTURE[0])->m_nLevels > 1)
						++m_fx.mipDraws;
				}
			}
			float wind[4] = {};
			if(sway)
			{
				SetVec4(wind, m_fx.data[55], rootY, 1.0f/plantHeight, m_fx.windStrength * fminf(0.16f, 0.075f*plantHeight));
				if(!shadowOnly) ++m_fx.windDraws;
			}
			if(!shadowOnly) SendUniform(m_fx.wind, wind, 1);
			const bool cast = geometry && casters && m_fx.data[76] > 0 && (dwState & BGFX_STATE_WRITE_Z) &&
				(dwState & BGFX_STATE_DEPTH_TEST_MASK) && (cutout || !m_vRS[D3DRS_ALPHABLENDENABLE] ||
				(m_vRS[D3DRS_SRCBLEND] == D3DBLEND_SRCALPHA && m_vRS[D3DRS_DESTBLEND] == D3DBLEND_INVSRCALPHA));
			if(shadowOnly)
			{
				if(cast && !actor)
				{
					SubmitCascades(vLayout.m_dwShader, dwState, wind, cutout, false);
					if(foliage) ++m_fx.offscreenFoliage;
				}
				else bgfx::discard();
				return D3D_OK;
			}
			bgfx::setState(dwState, dwFactor);
			bgfx::submit(bgfx::ViewId(m_nView), hProgram, 0, cast ? BGFX_DISCARD_STATE : BGFX_DISCARD_ALL);
			if(cast)
			{
				SubmitCascades(vLayout.m_dwShader, dwState, wind, cutout, actor);
				if(actor) ++m_fx.actorCasters;
				if(foliage) ++m_fx.foliageCasters;
			}

			if(m_pDUMP)
				DumpDraw( nType, vLayout);
			m_nDraws++;
			if(bFast)
				m_nFastDraws++;
			if(TPerfLaps().m_bEnabled)
				m_vPERFSHOW.m_vVIEWDRAW[m_nView & 0xFF]++;

			return D3D_OK;
		}

		// Diagnostics: when %TEMP%\tclient-bgfx-dump.flag exists, the next frame's draw calls
		// are written to %TEMP%\tclient-bgfx-dump.txt (states, textures, screen rectangle).
		// Frame timings for the overlay. A frame is the time between two Presents; bgfx is
		// the time spent in bgfx::frame (submitting to the driver), the game is the rest.
		// Pace submission starts, not just CPU time
		// spent building draws. Never accumulate a debt after a slow frame.
		void PaceFrame()
		{
			m_paceSleep = 0;
			m_pacePeriod = 0;
			m_paceLimit = 0;
			// Explicit measurements own their timing, including uncapped periods.
			const bool measuring = m_pFrameCSV && (m_pacingTest || m_pacingFixed);
			const unsigned limit = GraphicsOptions().fps;
			if(measuring ? !WorldCapture().frame.inWorld : !limit)
			{
				m_paceStart = m_lastSubmit = 0;
				return;
			}
			const int64_t now = bx::getHPCounter();
			const int64_t freq = bx::getHPFrequency();
			if(!m_paceStart)
				m_paceStart = now;
			const int64_t seconds = (now - m_paceStart) / freq;
			if(measuring && m_pacingTest && seconds >= 8)
				m_pacePeriod = unsigned(1 + TMin(int64_t(8), (seconds - 8) / 15));
			if(!measuring || m_pacingFixed || (m_pacePeriod && !(m_pacePeriod & 1)))
			{
				m_paceLimit = measuring ? 240 : limit;
				const int64_t remaining = freq / m_paceLimit - (now - m_lastSubmit);
				if(m_lastSubmit && remaining > 0)
				{
					SDL_DelayPrecise(uint64_t(double(remaining) * 1e9 / freq));
					m_paceSleep = bx::getHPCounter() - now;
				}
			}
			m_lastSubmit = now + m_paceSleep;
		}

		void AdvanceCapture()
		{
			auto& c = WorldCapture();
			auto& upload = bgfx::tclientUploads();
			upload = bgfx::TClientUploads{};
			upload.trace = true;
			if(c.compare)
			{
				DWORD now = GetTickCount();
				if(!c.frame.inWorld || !c.start)
					c.start = c.frame.inWorld ? now : 0;
				const unsigned next = c.start ? TMin(7u, unsigned((now - c.start) / ((m_uploadCompare || m_stallCompare) ? 8000 : 4000))) : 0;
				if(next != c.period)
					fflush(m_pFrameCSV);
				c.period = next;
				const bool enabled = next == 7 || !(next & 1);
				if(m_stallCompare)
					c.smooth = upload.smooth = enabled;
				else if(m_uploadCompare)
					upload.enabled = enabled;
				else
					c.optimized = enabled;
			}
			c.frame = TWorldFrame{};
		}

		void UpdatePerf( int64_t nSubmit, uint32_t submitted)
		{
			TPERFSHOW& v = m_vPERFSHOW;
			int64_t nNow = bx::getHPCounter();
			double fFreq = double(bx::getHPFrequency());

			if(v.m_nLast)
			{
				double fFrame = double(nNow - v.m_nLast) * 1000.0 / fFreq;
				if(m_pFrameCSV)
				{
					const auto& c = WorldCapture();
					const auto& frame = c.frame;
					const auto& upload = bgfx::tclientUploads();
					LARGE_INTEGER freq;
					QueryPerformanceFrequency(&freq);
					fprintf( m_pFrameCSV, "%.0f,%.0f,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%u,%u,%u,%u,%u,%u,%u,%u,%.0f,%d,%llu,%u,%u,%u,%u,%u",
						fFrame * 1000.0, double(nNow - nSubmit) * 1000000.0 / fFreq,
						m_nDraws, m_nFastDraws, m_nSkipped, UINT(m_nView + 1), g_vPERF.m_nTexUpload,
						g_vPERF.m_nTexFailed, m_nTextureBindings, m_nUVBuilds,
						c.frame.inWorld, m_stallCompare ? c.smooth : (m_uploadCompare ? upload.enabled : c.optimized), c.period, frame.fixed, frame.dynamic, frame.skinned,
						frame.packed, frame.cameraHits, frame.samplerHits, frame.directLevels,
						double(frame.objectTicks) * 1000000.0 / double(freq.QuadPart), m_uploadCompare || m_stallCompare,
						static_cast<unsigned long long>(upload.bytes), upload.pooled, upload.dedicated,
						upload.pages, upload.reused, upload.terrainRects);
					const double cpu = 1000000.0 / double(freq.QuadPart);
					const double hp = 1000000.0 / fFreq;
#ifdef _WIN32
					const int foreground = GetForegroundWindow() == m_vSWAPCHAIN.nwh;
#else
					const int foreground = -1;
#endif
					fprintf(m_pFrameCSV, ",%d,%u,%u,%u,%u,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f"
						",%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%u,%u,%.0f,%u,%u,%u,%.0f,%u,%u,%u,%u,%u,%u,%u,%.0f,%.0f,%.0f,%.0f,%.0f,%u,%u,%u,%u,%u,%d,%u,%u,%.0f",
						m_stallCompare, upload.bufferCopies, upload.pooledBuffers, upload.textureCreates,
						frame.terrainBlocks, frame.game * cpu, frame.ui * cpu, frame.upload * cpu,
						frame.terrainCheck * cpu, frame.terrainSelection * cpu, frame.terrainIndices * cpu,
						frame.terrainTextures * cpu, upload.fenceWait * hp, upload.present * hp, upload.latency * hp,
						upload.releases * hp, upload.textures * hp, upload.copies * hp, upload.buffers * hp,
						upload.pipeline * hp, upload.queue * hp, upload.bufferCreates,
						upload.maxBufferBytes, upload.bufferCreation * hp, upload.releasedResources, m_uiQuads, unsigned(m_uiPrepared), frame.panelPrepare * cpu,
						frame.poses, frame.missingPoses, frame.palettes, frame.paletteRows,
						frame.rigidActorDraws, frame.playerDraws, frame.mountedFrames,
						frame.mapLoad * cpu, frame.mapWait * cpu, frame.mapVisible * cpu,
						upload.flipWait * hp, upload.reuseWait * hp, upload.fenceWaits, upload.fenceDeferred,
						upload.gpuFrame, upload.gpuUs, upload.submissions,
						foreground, m_pacePeriod, m_paceLimit, m_paceSleep * hp);
					if(TAaBenchmark::Requested())
					{
						auto& b = AaBenchmark();
						const auto& o = GraphicsOptions();
						const bool wide = b.run <= 6;
						const bool valid = b.running && frame.inWorld && foreground == 1 &&
							m_fx.w == (wide ? 3440 : 1920) && m_fx.h == (wide ? 1440 : 1080) &&
							o.profile == TGraphicsOptions::Ultra && o.exposure == 100 && m_paceLimit == 144 &&
							b.actual == b.Resolve(0);
						fprintf(m_pFrameCSV,",%u,%u,%u,%d,%u,%u,%u,%u,%u,%u,%.3f,%.3f,%u,%u,%.3f,%d",
							submitted,b.run,b.attempt,b.us,b.actual,unsigned(m_fx.w),unsigned(m_fx.h),
							o.profile,o.exposure,b.map,b.x,b.z,b.yaw,b.pitch,b.zoom,int(valid));
						fputc('\n',m_pFrameCSV);
						if(valid && b.us >= TAaBenchmark::duration) fflush(m_pFrameCSV);
						b.End(valid);
					}
					else if(TResizeCheck::Requested())
					{
						auto& test = ResizeCheck();
						const auto* stats = bgfx::getStats();
						const bool valid = frame.inWorld && foreground == 1 && frame.playerDraws &&
							!m_nSkipped && !g_vPERF.m_nTexFailed && test.layout && !test.done &&
							stats->width == test.Width() && stats->height == test.Height() &&
							m_fx.w == test.Width() && m_fx.h == test.Height() && m_fx.data[79] == test.AA();
						fprintf(m_pFrameCSV,",%u,%u,%.0f,%u,%u,%d,%d\n",submitted,test.step,
							m_fx.data[79],stats->width,stats->height,int(test.layout),int(valid));
						if(test.Sample(GetTickCount(),frame.inWorld && foreground == 1,valid))
						{
							fflush(m_pFrameCSV);
							char line[160];
							sprintf_s(line,"ResizeCheck step=%u frame=%u %ux%u aa=%u frames=%u %s\n",
								test.step,submitted,test.Width(),test.Height(),test.AA(),test.frames,
								test.failed ? "FAIL" : test.done ? "PASS" : "ready");
							CTCallbackBGFX::Log(line);
						}
					}
					else fputc('\n',m_pFrameCSV);
				}

				if(!TPerfLaps().m_bEnabled)
				{
					v.m_nLast = nNow;
					return;
				}

				const bgfx::Stats *pStats = bgfx::getStats();
				v.m_fFrame += fFrame;
				v.m_fMax = fFrame > v.m_fMax ? fFrame : v.m_fMax;
				v.m_fSubmit += double(nNow - nSubmit) * 1000.0 / fFreq;
				if( pStats->gpuTimerFreq > 0 && pStats->gpuTimeEnd > pStats->gpuTimeBegin )
					v.m_fGPU += double(pStats->gpuTimeEnd - pStats->gpuTimeBegin) * 1000.0 / double(pStats->gpuTimerFreq);
				v.m_qwUpload += g_vPERF.m_nTexUpload;
				v.m_qwCreate += g_vPERF.m_nBufCreate;
				v.m_qwTransient += g_vPERF.m_qwTransient;
				v.m_qwUpdate += g_vPERF.m_qwUpdate;

				if( pStats->gpuTimerFreq > 0 )
					for( uint16_t i=0; i<pStats->numViews; i++)
					{
						const bgfx::ViewStats& vVIEW = pStats->viewStats[i];

						if( vVIEW.gpuTimeEnd > vVIEW.gpuTimeBegin )
							v.m_vVIEWGPU[vVIEW.view & 0xFF] += double(vVIEW.gpuTimeEnd - vVIEW.gpuTimeBegin) * 1000.0 / double(pStats->gpuTimerFreq);
					}
				v.m_nFrames++;
			}
			else
				v.m_nStart = nNow;

			v.m_nLast = nNow;

			if( !v.m_nFrames || double(nNow - v.m_nStart) < fFreq / 2.0 )
				return;

			double fCount = double(v.m_nFrames);
			const bgfx::Stats *pStats = bgfx::getStats();

			sprintf_s( v.m_vLINE[0], "fps %.0f | frame %.2f ms (max %.1f) | game %.2f | bgfx %.2f | gpu %.2f",
				fCount * 1000.0 / v.m_fFrame, v.m_fFrame / fCount, v.m_fMax,
				(v.m_fFrame - v.m_fSubmit) / fCount, v.m_fSubmit / fCount, v.m_fGPU / fCount);
			sprintf_s( v.m_vLINE[1], "per frame: tex uploads %.1f | buffers made %.1f | transient %.0f KB, updated %.0f KB | textures %u, %.0f MB, %u failed",
				double(v.m_qwUpload) / fCount, double(v.m_qwCreate) / fCount, double(v.m_qwTransient) / fCount / 1024.0, double(v.m_qwUpdate) / fCount / 1024.0,
				UINT(pStats->numTextures), double(pStats->textureMemoryUsed) / (1024.0 * 1024.0), g_vPERF.m_nTexFailed);

			// The views costing the GPU most: view, ms, draws.
			int vTOP[6] = { -1, -1, -1, -1, -1, -1};

			for( int i=0; i<256; i++)
				for( int j=0; j<6; j++)
					if( vTOP[j] < 0 || v.m_vVIEWGPU[i] > v.m_vVIEWGPU[vTOP[j]] )
					{
						for( int k=5; k>j; k--)
							vTOP[k] = vTOP[k - 1];
						vTOP[j] = i;
						break;
					}

			int nLength = sprintf_s( v.m_vLINE[2], "gpu by view:");
			for( int j=0; j<6 && v.m_vVIEWGPU[vTOP[j]] > 0.0; j++)
				nLength += sprintf_s( v.m_vLINE[2] + nLength, sizeof(v.m_vLINE[2]) - nLength, " | v%d %.2f ms %.0f",
					vTOP[j], v.m_vVIEWGPU[vTOP[j]] / fCount, double(v.m_vVIEWDRAW[vTOP[j]]) / fCount);

			// The CPU laps of the frame costing most (TPerfLap.h), in ms per frame.
			TPERFLAPS& vLAPS = TPerfLaps();
			int vLAP[8] = { -1, -1, -1, -1, -1, -1, -1, -1};
			LARGE_INTEGER vLapFreq;

			QueryPerformanceFrequency(&vLapFreq);

			for( int i=0; i<vLAPS.m_nCount; i++)
				for( int j=0; j<8; j++)
					if( vLAP[j] < 0 || vLAPS.m_vTICKS[i] > vLAPS.m_vTICKS[vLAP[j]] )
					{
						for( int k=7; k>j; k--)
							vLAP[k] = vLAP[k - 1];
						vLAP[j] = i;
						break;
					}

			nLength = sprintf_s( v.m_vLINE[3], "cpu:");
			for( int j=0; j<8 && vLAP[j] >= 0; j++)
				nLength += sprintf_s( v.m_vLINE[3] + nLength, sizeof(v.m_vLINE[3]) - nLength, " | %s %.2f",
					vLAPS.m_vNAME[vLAP[j]], double(vLAPS.m_vTICKS[vLAP[j]]) * 1000.0 / double(vLapFreq.QuadPart) / fCount);
			memset( vLAPS.m_vTICKS, 0, sizeof(vLAPS.m_vTICKS));

			nLength = sprintf_s( v.m_vLINE[4], "per frame:");
			for( int j=0; j<vLAPS.m_nCounts; j++)
				nLength += sprintf_s( v.m_vLINE[4] + nLength, sizeof(v.m_vLINE[4]) - nLength, " | %s %.0f", vLAPS.m_vCOUNTNAME[j], double(vLAPS.m_vCOUNT[j]) / fCount);
			memset( vLAPS.m_vCOUNT, 0, sizeof(vLAPS.m_vCOUNT));

			memset( v.m_vVIEWGPU, 0, sizeof(v.m_vVIEWGPU));
			memset( v.m_vVIEWDRAW, 0, sizeof(v.m_vVIEWDRAW));
			v.m_nStart = nNow;
			v.m_nFrames = 0;
			v.m_fFrame = v.m_fMax = v.m_fSubmit = v.m_fGPU = 0.0;
			v.m_qwUpload = v.m_qwCreate = v.m_qwTransient = v.m_qwUpdate = 0;
		}

		void UpdateDump( BOOL bPoll)
		{
			char vPATH[MAX_PATH];
			char vFILE[MAX_PATH];

			if(m_pDUMP)
			{
				fclose(m_pDUMP);
				m_pDUMP = NULL;
			}

			// The flag holds the number of frames to dump, one per second (default 1).
			// A series goes to numbered files.
			static int s_nLeft = 0;
			static int s_nIndex = 0;
			static int s_nCount = 0;
			static DWORD s_dwNext = 0;

			if( !bPoll && s_nLeft <= 0 )
				return;

			GetTempPathA( MAX_PATH, vPATH);
			sprintf_s( vFILE, "%stclient-bgfx-dump.flag", vPATH);

			if( bPoll && TFileExists(vFILE) )
			{
				FILE *pFLAG = NULL;

				s_nCount = 1;
				if( (pFLAG = TFileOpen( vFILE, "r")) != NULL )
				{
					if( fscanf_s( pFLAG, "%d", &s_nCount) != 1 || s_nCount < 1 )
						s_nCount = 1;
					fclose(pFLAG);
				}

				TFileDelete(vFILE);
				s_nLeft = s_nCount;
				s_nIndex = 0;
				s_dwNext = 0;
			}

			if( s_nLeft <= 0 || GetTickCount() < s_dwNext )
				return;

			if( s_nCount > 1 )
				sprintf_s( vFILE, "%stclient-bgfx-dump-%02d.txt", vPATH, s_nIndex);
			else
				sprintf_s( vFILE, "%stclient-bgfx-dump.txt", vPATH);

			s_nLeft--;
			s_nIndex++;
			s_dwNext = GetTickCount() + 1000;

			if( !(m_pDUMP = TFileOpen( vFILE, "w")) )
				m_pDUMP = NULL;

			if(m_pDUMP)
				fprintf( m_pDUMP, "renderer %s backbuffer %ux%u\n", bgfx::getRendererName(m_nRenderer), m_vPRESENT.BackBufferWidth, m_vPRESENT.BackBufferHeight);
		}

		void SetDumpVertices( const BYTE *pData, UINT nCount, UINT nStride, UINT nPrimitives)
		{
			m_pDumpData = pData;
			m_nDumpCount = nCount;
			m_nDumpStride = nStride;
			m_nDumpPrims = nPrimitives;
		}

		void DumpDraw( D3DPRIMITIVETYPE nType, TLAYOUT& vLayout)
		{
			FLOAT fMinX = 1e9f, fMinY = 1e9f, fMaxX = -1e9f, fMaxY = -1e9f;
			D3DXMATRIX vWVP = D3DXMATRIX(m_vWORLD[0]) * D3DXMATRIX(m_vVIEW) * D3DXMATRIX(m_vPROJ);

			for( UINT i=0; i<m_nDumpCount && i<256 && m_pDumpData; i++)
			{
				const FLOAT *pPos = (const FLOAT *) (m_pDumpData + i * m_nDumpStride);
				FLOAT x, y;

				if( (vLayout.m_dwShader & 3) == 1 )
				{
					x = pPos[0];
					y = pPos[1];
				}
				else
				{
					D3DXVECTOR4 vOut;
					D3DXVec3Transform( &vOut, (const D3DXVECTOR3 *) pPos, &vWVP);

					if( vOut.w <= 0.0001f )
						continue;

					x = m_vVIEWPORT.X + (vOut.x / vOut.w * 0.5f + 0.5f) * m_vVIEWPORT.Width;
					y = m_vVIEWPORT.Y + (0.5f - vOut.y / vOut.w * 0.5f) * m_vVIEWPORT.Height;
				}

				fMinX = x < fMinX ? x : fMinX;
				fMinY = y < fMinY ? y : fMinY;
				fMaxX = x > fMaxX ? x : fMaxX;
				fMaxY = y > fMaxY ? y : fMaxY;
			}

			fprintf( m_pDUMP, "#%u v%u fvf=%x st=%u key=%u prim=%d n=%u | L=%u CV=%u blend=%u %u>%u op%u at=%u f%u r%u z=%u%u f%u cull=%u fog=%u tf=%08x | md=%.2f,%.2f,%.2f,%.2f ma=%.2f,%.2f,%.2f me=%.2f,%.2f,%.2f amb=%08x src=%u,%u,%u,%u | vb=%u,%u",
				m_nDraws, m_nView, m_pVDECL ? 0xDEC00000 | m_pVDECL->m_dwStreams : m_dwFVF, m_nDumpStride, vLayout.m_dwShader, nType, m_nDumpPrims,
				m_vRS[D3DRS_LIGHTING], m_vRS[D3DRS_COLORVERTEX],
				m_vRS[D3DRS_ALPHABLENDENABLE], m_vRS[D3DRS_SRCBLEND], m_vRS[D3DRS_DESTBLEND], m_vRS[D3DRS_BLENDOP],
				m_vRS[D3DRS_ALPHATESTENABLE], m_vRS[D3DRS_ALPHAFUNC], m_vRS[D3DRS_ALPHAREF],
				m_vRS[D3DRS_ZENABLE], m_vRS[D3DRS_ZWRITEENABLE], m_vRS[D3DRS_ZFUNC], m_vRS[D3DRS_CULLMODE], m_vRS[D3DRS_FOGENABLE], m_vRS[D3DRS_TEXTUREFACTOR],
				m_vMATERIAL.Diffuse.r, m_vMATERIAL.Diffuse.g, m_vMATERIAL.Diffuse.b, m_vMATERIAL.Diffuse.a,
				m_vMATERIAL.Ambient.r, m_vMATERIAL.Ambient.g, m_vMATERIAL.Ambient.b,
				m_vMATERIAL.Emissive.r, m_vMATERIAL.Emissive.g, m_vMATERIAL.Emissive.b, m_vRS[D3DRS_AMBIENT],
				m_vRS[D3DRS_DIFFUSEMATERIALSOURCE], m_vRS[D3DRS_AMBIENTMATERIALSOURCE], m_vRS[D3DRS_SPECULARMATERIALSOURCE], m_vRS[D3DRS_EMISSIVEMATERIALSOURCE],
				m_vRS[D3DRS_VERTEXBLEND], m_vRS[D3DRS_INDEXEDVERTEXBLENDENABLE]);

			int nLights = 0;
			for( std::map< DWORD, BOOL>::iterator it = m_mapLIGHTON.begin(); it != m_mapLIGHTON.end(); it++)
				if((*it).second)
					nLights++;
			fprintf( m_pDUMP, " lights=%d", nLights);

			for( int i=0; i<2; i++)
			{
				CTTextureBGFX *pTEX = (CTTextureBGFX *) m_pTEXTURE[i];

				fprintf( m_pDUMP, " | s%d c=%u(%x,%x,%x) a=%u(%x,%x) tex=%p", i,
					m_vTSS[i][D3DTSS_COLOROP], m_vTSS[i][D3DTSS_COLORARG1], m_vTSS[i][D3DTSS_COLORARG2], m_vTSS[i][D3DTSS_COLORARG0],
					m_vTSS[i][D3DTSS_ALPHAOP], m_vTSS[i][D3DTSS_ALPHAARG1], m_vTSS[i][D3DTSS_ALPHAARG2], (void *) pTEX);

				if(pTEX)
					fprintf( m_pDUMP, " fmt=%u %ux%u lv%u up%u", pTEX->m_nFormat, pTEX->m_nWidth, pTEX->m_nHeight, pTEX->m_nLevels, pTEX->m_nUpload);

				if( pTEX && !pTEX->IsTarget() )
				{
					// The average B G R A of level 0 and whether it was written: an empty texture
					// draws nothing.
					std::vector<BYTE>& vLEVEL = pTEX->GetLevel(0);
					std::vector<BYTE> vBGRA( pTEX->m_nWidth * pTEX->m_nHeight * 4);
					UINT64 vSUM[4] = { 0, 0, 0, 0};

					if(DecodeToBGRA( pTEX->m_nFormat, &vLEVEL[0], GetPitch( pTEX->m_nFormat, pTEX->m_nWidth), pTEX->m_nWidth, pTEX->m_nHeight, &vBGRA[0]))
						for( size_t k=0; k<vBGRA.size(); k++)
							vSUM[k % 4] += vBGRA[k];

					UINT nPixels = TMax( 1U, pTEX->m_nWidth * pTEX->m_nHeight);
					fprintf( m_pDUMP, " avg=%02x%02x%02x%02x w%u", UINT(vSUM[3] / nPixels), UINT(vSUM[2] / nPixels), UINT(vSUM[1] / nPixels), UINT(vSUM[0] / nPixels), pTEX->m_vWRITTEN[0] ? 1 : 0);
				}

				fprintf( m_pDUMP, " mag%u min%u mip%u adr%u,%u ttff%u tci%u", m_vSAMP[i][D3DSAMP_MAGFILTER], m_vSAMP[i][D3DSAMP_MINFILTER], m_vSAMP[i][D3DSAMP_MIPFILTER],
					m_vSAMP[i][D3DSAMP_ADDRESSU], m_vSAMP[i][D3DSAMP_ADDRESSV], m_vTSS[i][D3DTSS_TEXTURETRANSFORMFLAGS], m_vTSS[i][D3DTSS_TEXCOORDINDEX]);
			}

			fprintf( m_pDUMP, " | rect=%.0f,%.0f-%.0f,%.0f\n", fMinX, fMinY, fMaxX, fMaxY);

			// Lit draws with a normal: the lights, the world scale and vertex 0 lit the D3D9 way.
			if( m_vRS[D3DRS_LIGHTING] && (vLayout.m_dwShader & (1 << 2)) && m_pDumpData && m_nDumpCount && (vLayout.m_dwShader & 3) == 0 )
			{
				const D3DMATRIX& w = m_vWORLD[0];
				const FLOAT *pPos = (const FLOAT *) m_pDumpData;
				const FLOAT *pNor = pPos + 3;
				D3DXVECTOR3 vP( pPos[0], pPos[1], pPos[2]);
				D3DXVECTOR3 vN( pNor[0], pNor[1], pNor[2]);
				D3DXMATRIX vW(w);
				D3DXMATRIX vINV;
				D3DXVECTOR3 vWP;
				D3DXVECTOR3 vWN;

				D3DXVec3TransformCoord( &vWP, &vP, &vW);
				D3DXMatrixInverse( &vINV, NULL, &vW);
				D3DXMatrixTranspose( &vINV, &vINV);
				vWN = D3DXVECTOR3(
					vN.x * vINV._11 + vN.y * vINV._21 + vN.z * vINV._31,
					vN.x * vINV._12 + vN.y * vINV._22 + vN.z * vINV._32,
					vN.x * vINV._13 + vN.y * vINV._23 + vN.z * vINV._33);

				fprintf( m_pDUMP, "    light: scale %.3f %.3f %.3f n0=(%.2f %.2f %.2f) wn=(%.2f %.2f %.2f) normalize=%u",
					sqrtf( w._11 * w._11 + w._12 * w._12 + w._13 * w._13), sqrtf( w._21 * w._21 + w._22 * w._22 + w._23 * w._23), sqrtf( w._31 * w._31 + w._32 * w._32 + w._33 * w._33),
					vN.x, vN.y, vN.z, vWN.x, vWN.y, vWN.z, m_vRS[D3DRS_NORMALIZENORMALS]);

				D3DXVECTOR3 vColor( m_vMATERIAL.Emissive.r, m_vMATERIAL.Emissive.g, m_vMATERIAL.Emissive.b);
				D3DXCOLOR vAMB(m_vRS[D3DRS_AMBIENT]);
				vColor += D3DXVECTOR3( vAMB.r * m_vMATERIAL.Ambient.r, vAMB.g * m_vMATERIAL.Ambient.g, vAMB.b * m_vMATERIAL.Ambient.b);

				for( std::map< DWORD, BOOL>::iterator it = m_mapLIGHTON.begin(); it != m_mapLIGHTON.end(); it++)
				{
					if(!(*it).second)
						continue;

					D3DLIGHT9& l = m_mapLIGHT[(*it).first];
					D3DXVECTOR3 vL;
					FLOAT fAtt = 1.0f;

					if( l.Type == D3DLIGHT_DIRECTIONAL )
						vL = -D3DXVECTOR3( l.Direction.x, l.Direction.y, l.Direction.z);
					else
					{
						vL = D3DXVECTOR3( l.Position.x, l.Position.y, l.Position.z) - vWP;
						FLOAT d = D3DXVec3Length(&vL);
						fAtt = d > l.Range ? 0.0f : 1.0f / TMaxF( l.Attenuation0 + l.Attenuation1 * d + l.Attenuation2 * d * d, 0.0001f);
					}
					D3DXVec3Normalize( &vL, &vL);

					FLOAT fDot = TMaxF( D3DXVec3Dot( &vWN, &vL), 0.0f);
					vColor += fAtt * D3DXVECTOR3(
						l.Ambient.r * m_vMATERIAL.Ambient.r + l.Diffuse.r * m_vMATERIAL.Diffuse.r * fDot,
						l.Ambient.g * m_vMATERIAL.Ambient.g + l.Diffuse.g * m_vMATERIAL.Diffuse.g * fDot,
						l.Ambient.b * m_vMATERIAL.Ambient.b + l.Diffuse.b * m_vMATERIAL.Diffuse.b * fDot);

					fprintf( m_pDUMP, " | L%u t%u dif=%.2f,%.2f,%.2f amb=%.2f,%.2f,%.2f dir=%.2f,%.2f,%.2f range=%.0f att=%.2f,%.3f,%.4f dot=%.2f",
						(*it).first, l.Type, l.Diffuse.r, l.Diffuse.g, l.Diffuse.b, l.Ambient.r, l.Ambient.g, l.Ambient.b,
						l.Direction.x, l.Direction.y, l.Direction.z, l.Range, l.Attenuation0, l.Attenuation1, l.Attenuation2, fDot);
				}

				fprintf( m_pDUMP, " | d3d9 color0 %.2f %.2f %.2f a %.2f\n", vColor.x, vColor.y, vColor.z, m_vMATERIAL.Diffuse.a);
			}
		}

		FILE *m_pDUMP;
		const BYTE *m_pDumpData;
		UINT m_nDumpCount;
		UINT m_nDumpStride;
		UINT m_nDumpPrims;

		D3DPRESENT_PARAMETERS m_vPRESENT;
		bgfx::SwapChain m_vSWAPCHAIN;
		D3DCAPS9 m_vCAPS;
		BOOL m_bREADY;

		bgfx::RendererType::Enum m_nRenderer;
		BOOL m_bHomogeneousDepth;

		CTSurfaceBGFX *m_pBACKBUF;
		CTSurfaceBGFX *m_pZBUF;
		CTSurfaceBGFX *m_pRTARGET;
		CTSurfaceBGFX *m_pDEPTH;
		LPTTEXTURE m_pTEXTURE[TEXTURE_STAGES];
		BOOL m_vSTAGEBOUND[SHADER_STAGES];
		TSTREAM m_vSTREAM[STREAMS];
		CTIndexBufferBGFX *m_pINDEX;

		DWORD m_vRS[RENDER_STATES];
		DWORD m_vTSS[TEXTURE_STAGES][STAGE_STATES];
		uint32_t m_vSamplerFlags[TEXTURE_STAGES];
		bool m_vSamplerValid[TEXTURE_STAGES];
		DWORD m_vSAMP[TEXTURE_STAGES][SAMPLER_STATES];
		CTVertexDeclBGFX *m_pVDECL;
		DWORD m_dwFVF;

		D3DVIEWPORT9 m_vVIEWPORT;
		D3DMATERIAL9 m_vMATERIAL;
		D3DMATRIX m_vWORLD[MAX_WORLD];
		D3DMATRIX m_vVIEW;
		D3DMATRIX m_vPROJ;
		D3DMATRIX m_vTEXMAT[TEXTURE_STAGES];
		FLOAT m_vPackedWorld[MAX_WORLD * 12];
		UINT m_nDirtyEnd;
		UINT m_nWorldCount;
		UINT m_nWorldSent;
		BOOL m_bWorldDirty;
		BOOL m_bCameraDirty;
		BOOL m_bLightsDirty;
		BOOL m_bTexDirty;
		D3DXVECTOR3 m_vCAMERA;
		std::map< DWORD, D3DLIGHT9> m_mapLIGHT;
		std::map< DWORD, BOOL> m_mapLIGHTON;

		std::map< DWORD, TLAYOUT> m_mapLAYOUT;
		std::map< DWORD, bgfx::ProgramHandle> m_mapPROGRAM;
		std::vector<bgfx::ShaderHandle> m_vSHADER;
		std::vector<bgfx::UniformHandle> m_vUNIFORM;
		bgfx::ShaderHandle m_hFS;
		bgfx::ShaderHandle m_hFSFAST;
		bgfx::UniformHandle m_hSAMPLER[SHADER_STAGES];

		TUNIFORM m_vWORLDU;
		TUNIFORM m_vVIEWPROJU;
		TUNIFORM m_vVIEWU;
		TUNIFORM m_vVSU;
		TUNIFORM m_vMATERIALU;
		TUNIFORM m_vLIGHTSU;
		TUNIFORM m_vTEXXFORMU;
		TUNIFORM m_vSTAGEU;
		TUNIFORM m_vPSU;
		TUNIFORM m_vFASTU;

		UINT m_nView;
		BOOL m_bViewOpen;
		BOOL m_bViewDirty;
		BOOL m_bFlipY;
		CTGLContextBGFX m_vGL;
		BOOL m_bHighlight;
		int m_nHighlight;
		int m_nPerfTest = 0;
		UINT m_nDraws;
		UINT m_nFastDraws;
		bool m_pacingTest = false, m_pacingFixed = false;
		int64_t m_paceStart = 0, m_lastSubmit = 0, m_paceSleep = 0;
		unsigned m_pacePeriod = 0, m_paceLimit = 0;
		bool m_stallCompare = false;
		bool m_uploadCompare = false;
		FILE *m_pFrameCSV = NULL;
		UINT m_nTextureBindings = 0;
		UINT m_nUVBuilds = 0;
		UINT m_nSkipped;
		UINT m_uiQuads = 0;
		bool m_uiPrepared = false;
		DWORD m_dwFlagPoll = 0;

		// The overlay's frame timings, summed over half a second then shown as averages.
		struct TPERFSHOW
		{
			int64_t m_nLast = 0;
			int64_t m_nStart = 0;
			UINT m_nFrames = 0;
			double m_fFrame = 0.0;
			double m_fMax = 0.0;
			double m_fSubmit = 0.0;
			double m_fGPU = 0.0;
			UINT64 m_qwUpload = 0;
			UINT64 m_qwCreate = 0;
			UINT64 m_qwTransient = 0;
			UINT64 m_qwUpdate = 0;
			double m_vVIEWGPU[256] = {};
			UINT64 m_vVIEWDRAW[256] = {};
			char m_vLINE[5][200] = {};
		} m_vPERFSHOW;
	};
}

void SetRenderDeviceBGFXType( LPCSTR lpszRenderer)
{
	g_strRENDERER = lpszRenderer ? lpszRenderer : "";
}

LPTRENDERDEVICE CreateRenderDeviceBGFX( HWND hWnd, const D3DPRESENT_PARAMETERS *pPresent, const D3DCAPS9 *pCaps)
{
	CTRenderDeviceBGFX *pDevice = new CTRenderDeviceBGFX( hWnd, *pPresent, *pCaps);

	if(!pDevice->IsReady())
	{
		pDevice->Release();
		return NULL;
	}

	return pDevice;
}
