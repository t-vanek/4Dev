#include "StdAfx.h"


CTClientPath::CTClientPath()
{
	for( int i=0; i<TPATH_CASH_COUNT; i++)
		m_mapTPATHCASH[i].clear();

	m_mapTPOINT.clear();
	m_vTBLOCK.clear();

	m_fLengthX = 0.0f;
	m_fLengthZ = 0.0f;
	m_fBaseX = 0.0f;
	m_fBaseZ = 0.0f;
}

CTClientPath::~CTClientPath()
{
	ReleaseTPATH();
}

void CTClientPath::LoadTPATH( CString strFileName)
{
	ReleaseTPATH();

	TRY
	{
		CFile file( LPCSTR(strFileName), CFile::modeRead|CFile::typeBinary);
		terrain::Paths paths;
		if (paths.read(file) && paths.parse(m_mapTPOINT, m_vTBLOCK))
			m_routes = std::move(paths);
		else
			ReleaseTPATH();
	}
	CATCH_ALL(e)
	{
		ReleaseTPATH();
	}
	END_CATCH_ALL
}

void CTClientPath::LoadTPATH( CTClientPath *pTPATH)
{
	ReleaseTPATH();
	m_mapTPOINT.swap(pTPATH->m_mapTPOINT);
	m_vTBLOCK.swap(pTPATH->m_vTBLOCK);
	m_routes = std::move(pTPATH->m_routes);

	m_fLengthX = pTPATH->m_fLengthX;
	m_fLengthZ = pTPATH->m_fLengthZ;
	m_fBaseX = pTPATH->m_fBaseX;
	m_fBaseZ = pTPATH->m_fBaseZ;

	pTPATH->ReleaseTPATH();
}

void CTClientPath::ReleaseTPATH()
{
	m_decoded.clear();
	m_routes = terrain::Paths{};
	for( int i=0; i<TPATH_CASH_COUNT; i++)
		m_mapTPATHCASH[i].clear();

	m_fLengthX = 0.0f;
	m_fLengthZ = 0.0f;
	m_fBaseX = 0.0f;
	m_fBaseZ = 0.0f;

	m_mapTPOINT.clear();
	m_vTBLOCK.clear();
}

BYTE CTClientPath::FindT3DPOINT( LPD3DXVECTOR3 pTPOS,
								 WORD wPointID)
{
	MAPT2DPOINT::iterator finder = m_mapTPOINT.find(wPointID);

	if( finder != m_mapTPOINT.end() )
	{
		T2DPOINT lPoint = (*finder).second;

		pTPOS->x = GET2D_X(lPoint) + m_fBaseX;
		pTPOS->y = 0.0f;
		pTPOS->z = GET2D_Y(lPoint) + m_fBaseZ;

		return TRUE;
	}

	return FALSE;
}

void CTClientPath::BuildTSTARTPOINT( LPD3DXVECTOR3 pTPOS,
									 int nCashIndex)
{
	if( nCashIndex < 0 || nCashIndex >= TPATH_CASH_COUNT )
		return;

	T2DPOINT lPoint = GetT2DPOINT(pTPOS);
	m_mapTPATHCASH[nCashIndex].clear();

	for (const auto& entry : m_routes.rows)
		if (CanMove(lPoint, entry.first))
			m_mapTPATHCASH[nCashIndex].push_back(entry.first);
}

// Callers keep pointers to paths. Map nodes stay stable until ReleaseTPATH.
LPTPATHINFO CTClientPath::GetRoute(WORD source, WORD target)
{
	auto row = m_routes.rows.find(source);
	if (row == m_routes.rows.end())
		return nullptr;
	const auto& routes = row->second;
	auto it = std::lower_bound(routes.begin(), routes.end(), target,
		[](const terrain::Paths::Route& route, WORD id) { return route.target < id; });
	if (it == routes.end() || it->target != target)
		return nullptr;
	auto result = m_decoded.try_emplace(it->offset);
	if (result.second)
		m_routes.decode(*it, result.first->second);
	return &result.first->second;
}

BYTE CTClientPath::FindTPATH( LPTPATHINFO *pTPATHINFO,
							  LPD3DXVECTOR3 pTSTART,
							  LPD3DXVECTOR3 pTTARGET,
							  int nCashIndex)
{
	if( nCashIndex < 0 || nCashIndex >= TPATH_CASH_COUNT )
		return FALSE;
	WORD bestSource = 0, bestTarget = 0;
	bool hasPath = false;
	(*pTPATHINFO) = NULL;

	T2DPOINT lFrom = GetT2DPOINT(pTSTART);
	T2DPOINT lTo = GetT2DPOINT(pTTARGET);
	BYTE bDirect = CanMove( lFrom, lTo);

	FLOAT fDirect = bDirect ? GetLineLength( lFrom, lTo) : 0.0f;
	FLOAT fDIST = fDirect;

	for (WORD source : m_mapTPATHCASH[nCashIndex])
	{
		MAPT2DPOINT::iterator itTPOINT = m_mapTPOINT.find(source);

		if( itTPOINT != m_mapTPOINT.end() )
		{
			T2DPOINT lPoint = (*itTPOINT).second;
			FLOAT fLocal = GetLineLength( lFrom, lPoint);

			if( fLocal < fDIST || (!bDirect && !hasPath) )
			{
				FLOAT fLAST = 0.0f;
				BYTE bFind = FALSE;

				for (const auto& route : m_routes.rows.at(source))
				{
					MAPT2DPOINT::iterator itTLAST = m_mapTPOINT.find(route.target);

					if( itTLAST != m_mapTPOINT.end() )
					{
						T2DPOINT lLast = (*itTLAST).second;
						FLOAT fLocalLast = GetLineLength( lTo, lLast);

						if( (fLocalLast < fLAST || !bFind) && CanMove( lTo, lLast) )
						{
							bestSource = source;
							bestTarget = route.target;
							hasPath = true;
							fDIST = fLocal;

							fLAST = fLocalLast;
							bFind = TRUE;
						}
					}
				}
			}
		}
	}
	if (hasPath)
		*pTPATHINFO = GetRoute(bestSource, bestTarget);

	if( (*pTPATHINFO) && !(*pTPATHINFO)->m_vTPATH.empty() )
	{
		int nCount = INT((*pTPATHINFO)->m_vTPATH.size());
		int nIndex = 0;
		int nLast = nCount - 1;

		while( nCount > nIndex + 1 && CheckBreak( lFrom, (*pTPATHINFO)->m_vTPATH[nIndex], (*pTPATHINFO)->m_vTPATH[nIndex + 1]) )
			nIndex++;

		while( nLast > nIndex && CheckBreak( lTo, (*pTPATHINFO)->m_vTPATH[nLast], (*pTPATHINFO)->m_vTPATH[nLast - 1]) )
			nLast--;

		WORD vPointID[2] = {
			(*pTPATHINFO)->m_vTPATH[nIndex],
			(*pTPATHINFO)->m_vTPATH[nLast]};

		if(bDirect)
		{
			T2DPOINT vPoint[2] = {
				lFrom,
				lTo};

			for( int i=0; i<2; i++)
			{
				MAPT2DPOINT::iterator finder = m_mapTPOINT.find(vPointID[i]);

				if( finder == m_mapTPOINT.end() || fDirect < GetLineLength( vPoint[i], (*finder).second) )
				{
					(*pTPATHINFO) = NULL;
					return TRUE;
				}
			}
		}

		if (auto shorter = GetRoute(vPointID[0], vPointID[1]))
			*pTPATHINFO = shorter;
	}

	return bDirect || (*pTPATHINFO) ? TRUE : FALSE;
}

BYTE CTClientPath::CanMove( T2DPOINT lFrom,
						    WORD wPointID)
{
	MAPT2DPOINT::iterator finder = m_mapTPOINT.find(wPointID);

	return finder != m_mapTPOINT.end() ? CanMove( lFrom, (*finder).second) : FALSE;
}

BYTE CTClientPath::CanMove( T2DPOINT lFrom,
						    T2DPOINT lTo)
{
	FLOAT fA = 0.0f;
	FLOAT fB = 0.0f;
	FLOAT fC = 0.0f;

	if( lFrom == lTo || !GetT2DLINE( lFrom, lTo, &fA, &fB, &fC) )
		return TRUE;

	for( int i=0; i<INT(m_vTBLOCK.size()); i++)
	{
		T2DPOINT lPoint[2] = { 0, 0};
		BYTE bValid = TRUE;

		WORD vPointID[2] = {
			LOWORD(m_vTBLOCK[i]),
			HIWORD(m_vTBLOCK[i])};

		for( int j=0; j<2; j++)
		{
			MAPT2DPOINT::iterator finder = m_mapTPOINT.find(vPointID[j]);

			if( finder != m_mapTPOINT.end() )
				lPoint[j] = (*finder).second;
			else
				bValid = FALSE;
		}

		if(bValid)
		{
			FLOAT fLA = 0.0f;
			FLOAT fLB = 0.0f;
			FLOAT fLC = 0.0f;

			if( GetT2DLINE( lPoint[0], lPoint[1], &fLA, &fLB, &fLC) &&
				GetT2DDotCoord( lPoint[0], fA, fB, fC) * GetT2DDotCoord( lPoint[1], fA, fB, fC) < 0.0f &&
				GetT2DDotCoord( lFrom, fLA, fLB, fLC) * GetT2DDotCoord( lTo, fLA, fLB, fLC) < 0.0f )
				return FALSE;
		}
	}

	return TRUE;
}

BYTE CTClientPath::CheckBreak( T2DPOINT lPoint,
							   WORD wLineS,
							   WORD wLineE)
{
	WORD wLineID[2] = {
		wLineS,
		wLineE};
	T2DPOINT vPoint[2];

	FLOAT fA = 0.0f;
	FLOAT fB = 0.0f;
	FLOAT fC = 0.0f;

	for( int i=0; i<2; i++)
	{
		MAPT2DPOINT::iterator finder = m_mapTPOINT.find(wLineID[i]);

		if( finder == m_mapTPOINT.end() )
			return FALSE;

		vPoint[i] = (*finder).second;
	}

	if(!GetT2DNORMALLINE( lPoint, vPoint[0], vPoint[1], &fA, &fB, &fC))
		return FALSE;

	if( GetT2DDotCoord( vPoint[0], fA, fB, fC) * GetT2DDotCoord( vPoint[1], fA, fB, fC) < 0.0f &&
		CanMove( lPoint, vPoint[1]) )
		return TRUE;

	return FALSE;
}

BYTE CTClientPath::GetT2DNORMALLINE( T2DPOINT lPoint,
									 T2DPOINT lLineS,
									 T2DPOINT lLineE,
									 FLOAT *pA,
									 FLOAT *pB,
									 FLOAT *pC)
{
	FLOAT fStartX = GET2D_X(lPoint);
	FLOAT fStartY = GET2D_Y(lPoint);

	return GetT2DLINE(
		fStartX,
		fStartY,
		fStartX - GET2D_Y(lLineE) + GET2D_Y(lLineS),
		fStartY + GET2D_X(lLineE) - GET2D_X(lLineS),
		pA, pB, pC);
}

BYTE CTClientPath::GetT2DLINE( T2DPOINT lStart,
							   T2DPOINT lEnd,
							   FLOAT *pA,
							   FLOAT *pB,
							   FLOAT *pC)
{
	return GetT2DLINE(
		GET2D_X(lStart),
		GET2D_Y(lStart),
		GET2D_X(lEnd),
		GET2D_Y(lEnd),
		pA, pB, pC);
}

BYTE CTClientPath::GetT2DLINE( FLOAT fStartX,
							   FLOAT fStartY,
							   FLOAT fEndX,
							   FLOAT fEndY,
							   FLOAT *pA,
							   FLOAT *pB,
							   FLOAT *pC)
{
	FLOAT fC = fStartY * fEndX - fStartX * fEndY;
	FLOAT fA = fEndY - fStartY;
	FLOAT fB = fStartX - fEndX;
	FLOAT fL = sqrt(fA * fA + fB * fB);

	if( fL != 0.0f )
	{
		(*pA) = fA / fL;
		(*pB) = fB / fL;
		(*pC) = fC / fL;

		return TRUE;
	}

	return FALSE;
}

FLOAT CTClientPath::GetT2DDotCoord( T2DPOINT lPoint,
								    FLOAT fA,
									FLOAT fB,
									FLOAT fC)
{
	return GET2D_X(lPoint) * fA + GET2D_Y(lPoint) * fB + fC;
}

T2DPOINT CTClientPath::GetT2DPOINT( LPD3DXVECTOR3 pTPOINT)
{
	return MAKET2DPOINT( pTPOINT->x - m_fBaseX, pTPOINT->z - m_fBaseZ);
}

FLOAT CTClientPath::GetLineLength( T2DPOINT lFrom,
								   WORD wPointID)
{
	MAPT2DPOINT::iterator finder = m_mapTPOINT.find(wPointID);

	return finder != m_mapTPOINT.end() ? GetLineLength( lFrom, (*finder).second) : 0.0f;
}

FLOAT CTClientPath::GetLineLength( T2DPOINT lFrom,
								   T2DPOINT lTo)
{
	FLOAT fX = GET2D_X(lFrom) - GET2D_X(lTo);
	FLOAT fY = GET2D_Y(lFrom) - GET2D_Y(lTo);

	return sqrt(fX * fX + fY * fY);
}
