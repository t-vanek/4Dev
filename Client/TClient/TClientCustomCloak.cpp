#include "Stdafx.h"
#include "TClientCustomCloak.h"
#include "TClientWnd.h"

DWORD CTClientCustomCloak::m_dwLEFTTICK = TMAXGUILDMARK_MAKETICK;


BOOL CTClientCustomCloak::OnDeviceReset(BOOL bRelease)
{
	if (bRelease) // Release
	{
		MAPTCUSTOMCLOAKTEX::iterator it, end;
		it = m_mapTCUSTOMCLOAKTEX.begin();
		end = m_mapTCUSTOMCLOAKTEX.end();

		for (; it != end; ++it)
		{
			CT3DTexture *pTEX = it->second->GetTexturePtr(0);

			delete pTEX;
			it->second->ClearTexture();
		}
	}
	else // Restore
	{
		CTClientWnd* pMainWnd = CTClientWnd::GetInstance();
		LPTRENDERDEVICE pDevice = pMainWnd->m_Device.m_pDevice;
		pDevice->BeginScene();

		MAPTCUSTOMCLOAKTEX::iterator it, end;
		it = m_mapTCUSTOMCLOAKTEX.begin();
		end = m_mapTCUSTOMCLOAKTEX.end();

		for (; it != end; ++it)
		{
			LPTEXTURESET pTextureSet = GetMantleTexture(it->first);
			it->second->PushTexturePtr(pTextureSet->GetTexturePtr(0));
			delete pTextureSet;
		}

		pDevice->EndScene();
	}

	return TRUE;
}


// ====================================================================

// ====================================================================

// ====================================================================
CTClientCustomCloak::CTClientCustomCloak(WORD wID)
	: m_wID(wID)
{
	//LogFileWrite("cloack id %d",wID);
}
// --------------------------------------------------------------------
CTClientCustomCloak::CTClientCustomCloak(const CTClientCustomCloak& r)
{
	*this = r;
}
bool CTClientCustomCloak::operator < (const CTClientCustomCloak& r) const
{
	return m_wID < r.m_wID;
}
// --------------------------------------------------------------------
CTClientCustomCloak& CTClientCustomCloak::operator = (const CTClientCustomCloak& r)
{
	m_wID = r.m_wID;

	return *this;
}
// ====================================================================
void CTClientCustomCloak::SetMantleTexture(CTClientChar* pPlayer, CTClientCustomCloak* pMark)
{
	MAPCLKINST::iterator itCLK = pPlayer->m_OBJ.m_mapCLK.find(ID_CLK_BACK);
	if (itCLK == pPlayer->m_OBJ.m_mapCLK.end())
		return;

	if (itCLK->second->m_dwCurCL != ID_MANTLE)
		return;

	if (itCLK->second->m_pMESH &&
		itCLK->second->m_pMESH->m_pMESH)
	{
		CTachyonMesh* pMESH = itCLK->second->m_pMESH->m_pMESH;

		if( pMESH )
		{
			MAPOBJPART::iterator itDRAW, endDRAW;
			itDRAW = pPlayer->m_OBJ.m_mapDRAW.begin();
			endDRAW = pPlayer->m_OBJ.m_mapDRAW.end();

			for(; itDRAW != endDRAW ; ++itDRAW)
			{
				VECTOROBJPART *pDRAW = itDRAW->second;

				if( !pDRAW )
					continue;

				VECTOROBJPART::iterator itPART, endPART;
				itPART = pDRAW->begin();
				endPART = pDRAW->end();

				for(; itPART != endPART ; ++itPART)
				{
					LPOBJPART pPART = (*itPART);

					if( pPART &&
						pPART->m_pMESH == pMESH)
					{
						LPTEXTURESET pTextureSet = GetMantleTexture( pMark->m_wID );
						if( pTextureSet == NULL || pPART->m_pTEX->m_pTEX[1] == pTextureSet )
							continue;

						LPOBJTEX pNewTex = new OBJTEX;
						*pNewTex = *(pPART->m_pTEX);

						auto DefaultCloak = CTClientGame::GetInstance()->GetResource()->m_mapTEX.find(285966238);
						if (DefaultCloak != CTClientGame::GetInstance()->GetResource()->m_mapTEX.end())
							pNewTex->m_pTEX[0] = (LPTEXTURESET) DefaultCloak->second;

						pNewTex->m_bType[0] = TT_TEX;


						pNewTex->m_pTEX[1] = pTextureSet;//GetMantleTexture( pMark->m_wID );
						pNewTex->m_bType[1] = TT_TEX;
						pNewTex->m_dwOP = D3DTOP_MODULATE2X;
						pNewTex->m_dwCOLOR = D3DCOLOR_XRGB(0,0,0);

						if( pPART->m_bSelfDeleteTEX )
							delete pPART->m_pTEX;

						pPART->m_pTEX = pNewTex;
						pPART->m_bSelfDeleteTEX = TRUE;
					}
				}
			}
		}
	}
}
MAPTCUSTOMCLOAKTEX CTClientCustomCloak::m_mapTCUSTOMCLOAKTEX;

LPTEXTURESET CTClientCustomCloak::GetMantleTexture(WORD wID)
{
	if (!wID)
		return NULL;

	// Only use local textures. A missing cloak leaves the original material intact.
	auto it = m_mapTCUSTOMCLOAKTEX.find(wID);
	if (it == m_mapTCUSTOMCLOAKTEX.end())
	{
		if (!CTClientWnd::GetInstance()->AddTCUSTOMCLOAKTEX(wID))
			return NULL;
		it = m_mapTCUSTOMCLOAKTEX.find(wID);
	}
	return it == m_mapTCUSTOMCLOAKTEX.end() ? NULL : it->second;
}

void CTClientCustomCloak::ReleaseTMantleBakingTexture()
{
	MAPTCUSTOMCLOAKTEX::iterator it, end;
	it = m_mapTCUSTOMCLOAKTEX.begin();
	end = m_mapTCUSTOMCLOAKTEX.end();

	for(; it != end ; ++it )
	{
		CT3DTexture *pTEX = it->second->GetTexturePtr(0);

		delete pTEX;
		delete it->second;
	}

	m_mapTCUSTOMCLOAKTEX.clear();
}
