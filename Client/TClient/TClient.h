// TClient.h : main header file for the TClient application
//
#pragma once

#include "resource.h"       // main symbols

// CTClientApp:
// See TClient.cpp for the implementation of this class
//

class CTClientApp : public CTachyonApp
{
public:
	CTClientApp();

public:
	static CString m_vKEYField[TKEY_COUNT];
	static WORD m_vKEY[TKEY_COUNT];
	static DWORD m_dwAppTick;
	static CTime m_dAppDate;
	static CTime m_dCurDate;

public:
	QTLOADCMD m_qTLOADCMD;
	ULONG_PTR m_pGDI;

	CTCriticalSection m_cs;
	CTEvent m_vLoadEvent;
	CTThread m_vLoadThread;

	BYTE m_bFirstRun;
	BYTE m_bLoadRun;
	BOOL m_bLoaded;

	BOOL m_bNeedWorldUnify; 
	BYTE m_bNeedSleep;
	BYTE m_bWait;
	BYTE m_bCancelLoad;
	BYTE m_bForceConnect;

	INT64 m_dlCheckFile;

public:
	void DeleteTLoadCMD( LPTLOADCMD pTCMD);
	void ClearTLoadCMD();

	void ExitLoadThread( BYTE bCancelCMD);
	BYTE CreateLoadThread();

	static void SetNationLocale();

// Overrides
public:
	virtual void LoadStdProfileSettings();
	virtual void SaveStdProfileSettings();

	virtual BOOL InitInstance();
	virtual int ExitInstance();

private:

public:
	static void ToggleImeLocalMode();
	static BOOL IsImeLocalMode();

// Implementation
public:
	virtual BYTE MainProc();
	virtual int Run();
};

extern CTClientApp theApp;