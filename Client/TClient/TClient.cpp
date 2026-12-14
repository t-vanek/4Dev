// TClient.cpp : Defines the class behaviors for the application.
//

#include "stdafx.h"

#if !defined(_M_X64) && !defined(__x86_64__)
#error TClient requires an x64 compiler target.
#endif
static_assert(sizeof(void*) == 8, "TClient requires 64-bit pointers.");
#include "TClient.h"
#include "GameConfig.h"
#include "TClientWnd.h"
#include "TSettingFrame.h"
#include <signal.h>
#include "TMiniDump.h"
#include "Curse.h"

DWORD CTClientApp::m_dwAppTick = 0;
CTime CTClientApp::m_dAppDate = CTime(0);
CTime CTClientApp::m_dCurDate = CTime(0);

// CTClientApp construction

CTClientApp::CTClientApp()
{
	m_pGDI = NULL;

	m_bFirstRun = TRUE;
	m_bLoadRun = TRUE;
	m_bLoaded = FALSE;

	m_bNeedWorldUnify = FALSE;
	m_bNeedSleep = TRUE;
	m_bWait = TRUE;
	m_bCancelLoad = FALSE;
	m_bForceConnect = FALSE;

	CTMiniDump::SetOption(MiniDumpNormal);
	CTMiniDump::SetSocket(INVALID_SOCKET);

	ClearTLoadCMD();
}

CTClientApp theApp;

// The entry point (MFC's own WinMain is not used any more).
#ifdef _WIN32
int APIENTRY _tWinMain( HINSTANCE hInstance, HINSTANCE hPrevInstance, LPTSTR lpCmdLine, int nCmdShow)
{
	return CTachyonApp::Main( hInstance, lpCmdLine, nCmdShow);
}
#else
// The command line as WinMain gets it: the arguments after the program, separated by spaces.
int main( int argc, char **argv)
{
	static CString strCmdLine;

	// On WSL, Mesa draws on the GPU through D3D12 (/dev/dxg) only when asked to, and
	// presents it on Wayland only (EGL on WSLg's X11 shows nothing).
	if(!access( "/dev/dxg", F_OK))
	{
		setenv( "GALLIUM_DRIVER", "d3d12", 0);

		if(getenv("WAYLAND_DISPLAY"))
			setenv( "SDL_VIDEO_DRIVER", "wayland", 0);
	}

	for( int i=1; i<argc; i++)
	{
		if( i > 1 )
			strCmdLine += _T(' ');

		strCmdLine += argv[i];
	}

	return CTachyonApp::Main( NULL, strCmdLine.GetBuffer(), SW_SHOWNORMAL);
}
#endif

#if defined(_WIN64) && defined(_MSC_VER)
namespace
{
	// Explicit diagnostic runs only. Record executable-relative return
	// addresses, never arguments or memory. Preserve the CRT failure policy.
	wchar_t invalidTracePath[MAX_PATH] = {};
	_invalid_parameter_handler previousInvalid = nullptr;

	void TraceFailure()
	{
		void* frames[48];
		USHORT count = CaptureStackBackTrace(0, 48, frames, nullptr);
		HANDLE output = CreateFileW(invalidTracePath, GENERIC_WRITE, 0, nullptr,
			CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if(output != INVALID_HANDLE_VALUE)
		{
			const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
			for(USHORT i=0; i<count; ++i)
			{
				MEMORY_BASIC_INFORMATION info = {};
				if(VirtualQuery(frames[i], &info, sizeof(info)) &&
					reinterpret_cast<uintptr_t>(info.AllocationBase) == base)
				{
					const uintptr_t offset = reinterpret_cast<uintptr_t>(frames[i]) - base;
					DWORD written = 0;
					WriteFile(output, &offset, sizeof(offset), &written, nullptr);
				}
			}
			CloseHandle(output);
		}
	}

	void __cdecl TraceInvalidParameter(const wchar_t* expression, const wchar_t* function,
		const wchar_t* file, unsigned line, uintptr_t reserved)
	{
		TraceFailure();
		if(previousInvalid)
			previousInvalid(expression, function, file, line, reserved);
		else
			_invoke_watson(expression, function, file, line, reserved);
	}
}
#endif

BOOL CTClientApp::InitInstance()
{
#if defined(_WIN64) && defined(_MSC_VER)
	DWORD traceLength = GetEnvironmentVariableW(L"TCLIENT_CRT_TRACE", invalidTracePath, MAX_PATH);
	if(traceLength && traceLength < MAX_PATH)
	{
		previousInvalid = _set_invalid_parameter_handler(TraceInvalidParameter);
		signal(SIGABRT, [](int) { TraceFailure(); });
	}
#endif
	static WORD vConstantVS[VC_COUNT] = {
		0,		// VC_COMMON
		397,	// VC_WORLD
		7,		// VC_PROJ
		3,		// VC_TEXTRAN0
		5,		// VC_TEXTRAN1
		139,	// VC_MTRLAMBIENT
		140,	// VC_MTRLDIFFUSE
		2,		// VC_AMBIENT
		1,		// VC_CAMPOS
		0,		// VC_LIGHTCOUNT
		141,	// VC_LIGHTAMBIENT
		269,	// VC_LIGHTDIFFUSE
		11,		// VC_LIGHTDIR
		0};		// VC_SKINNING

	static WORD vConstantPS[PC_COUNT] = {
		2,		// PC_COMMON
		1,		// PC_ARG
		0};		// PC_TFACTOR

#ifdef _WIN32
	GdiplusStartupInput vGDIInput;
#endif
	SYSTEM_INFO vINFO;


	CString strCmdLine = m_lpCmdLine;

	/*int iStart = 0;
	strCmdLine.Tokenize(_T(" "), iStart);

	if (iStart != -1)
	{
		strCmdLine.Tokenize(_T(" "), iStart);

		if (iStart != -1)
		{
			CString strWorkingDir = strCmdLine.Tokenize(_T(" "), iStart);
			SetCurrentDirectory(strWorkingDir);
		}
	}*/
	
	if( !CTChart::InitTString( _T(".\\Tcd\\TString.tcd") ))
	{
		CTWindow::ShowMessageBox( "TString.tcd not found", CTNationOption::m_strAppTitle, MB_OK);
		return FALSE;
	}

	if( !CTNationOption::SetNation( CTChart::m_strNationCode ) )
	{
		CTWindow::ShowMessageBox( "Invalid Nation,", CTNationOption::m_strAppTitle, MB_OK);
		return FALSE;
	}

	SetNationLocale();

	// Japanese, Chinese and Korean (the double byte code pages) break lines anywhere, not
	// between words: cutting long words looked bad.
	if(CTCodePage::IsDBCS())
		TComponent::m_bUseWordBreak = FALSE;

#ifdef _WIN32
	CoInitialize(NULL);

	if( GdiplusStartup( &m_pGDI, &vGDIInput, NULL) != Ok )
		return FALSE;
#endif

	if(!TSocketStartup())
		return FALSE;

	HANDLE hFile = CreateFile(
		_T(".\\TClient.exe"),
		GENERIC_READ,
		FILE_SHARE_READ,
		NULL,
		OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL |
		FILE_FLAG_SEQUENTIAL_SCAN,
		NULL);

	if(hFile != INVALID_HANDLE_VALUE)
	{
		// XOR of the exe in 8-byte words. Read in large blocks instead of one ReadFile per word;
		// a short last word only overwrites its first bytes, exactly like the old per-word ReadFile.
		static const DWORD TCHECK_BLOCK = 1024 * 1024;
		LPBYTE pBLOCK = new BYTE[TCHECK_BLOCK];
		INT64 dlValue = 0;
		DWORD dwRead = 0;

		while( ReadFile( hFile, pBLOCK, TCHECK_BLOCK, &dwRead, NULL) && dwRead )
		{
			for( DWORD i=0; i<dwRead; i += sizeof(INT64))
			{
				memcpy( &dlValue, pBLOCK + i, min( DWORD(sizeof(INT64)), dwRead - i));
				m_dlCheckFile ^= dlValue;
			}
		}

		delete[] pBLOCK;
		CloseHandle(hFile);
	}


	if( CTNationOption::GERMANY || CTNationOption::FRANCE || CTNationOption::POLAND ||
		CTNationOption::CZECH || CTNationOption::ITALY || CTNationOption::SPAIN ||
		CTNationOption::UNITEDKINGDOM || CTNationOption::GREECE || CTNationOption::ROMANIA ||
		CTNationOption::UNITEDSTATE || CTNationOption::HUNGARY || CTNationOption::TURKEY ||
		CTNationOption::PORTUGAL )
		CD3DFont::m_nRenderingHint = TTEXTHINT_ANTIALIAS;

	CTachyonSession::InitTachyonSession();
	CTDynamicBillboard::ClearTACTIVE();
	GetSystemInfo(&vINFO);

	m_bNeedSleep = vINFO.dwNumberOfProcessors > 1 ? FALSE : TRUE;
	// Settings live in config.ini in the game folder, not the Windows registry.
	g_Config.Init();

#ifdef _WIN32
	m_hAccel = LoadAccelerators(
		m_hInstance,
		MAKEINTRESOURCE(IDR_MAINFRAME));
#endif

	m_pTachyonWnd = new CTClientWnd();
	m_pMainWnd = m_pTachyonWnd;
	m_dwAppTick = GetTickCount();

	LoadStdProfileSettings();
	CTachyonRes::StartPrefetch(
		_T("TClient"),
		m_pTachyonWnd->m_Device.m_option.m_nTextureDetail);

	if(!m_pTachyonWnd->Create())
		return FALSE;


	CString windowTitle = CTNationOption::m_strAppTitle;
	const char *trace = getenv("TCLIENT_FRAME_CSV");
	const char *compare = getenv("TCLIENT_WORLD_AB");
	if(trace && *trace && compare && !strcmp(compare, "1"))
		windowTitle += _T(" [MERENI A/B]");
	else if(trace && *trace && compare && !strcmp(compare, "upload"))
		windowTitle += _T(" [TEREN A/B]");
	else if(trace && *trace && compare && !strcmp(compare, "stalls"))
		windowTitle += _T(" [SPIKY A/B]");
	const char* graphics = getenv("TCLIENT_GRAPHICS");
	if(graphics && (!strcmp(graphics,"modern") || !strcmp(graphics,"preferred")))
		windowTitle += _T(" [GRAFIKA 4.8.2]");
	m_pTachyonWnd->SetWindowText(windowTitle);
#ifdef _WIN32
	// Both sizes, on the window and its class: the taskbar and Alt+Tab read either.
	HICON hIconBig = (HICON) LoadImage( m_hInstance, MAKEINTRESOURCE(IDR_MAINFRAME), IMAGE_ICON,
		GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
	HICON hIconSmall = (HICON) LoadImage( m_hInstance, MAKEINTRESOURCE(IDR_MAINFRAME), IMAGE_ICON,
		GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);

	m_pTachyonWnd->SetIcon( hIconBig, TRUE);
	m_pTachyonWnd->SetIcon( hIconSmall, FALSE);
	SetClassLongPtr( m_pTachyonWnd->GetSafeHwnd(), GCLP_HICON, (LONG_PTR) hIconBig);
	SetClassLongPtr( m_pTachyonWnd->GetSafeHwnd(), GCLP_HICONSM, (LONG_PTR) hIconSmall);
#endif

	memcpy( m_pTachyonWnd->m_Device.m_vConstantVS, vConstantVS, VC_COUNT * sizeof(WORD));
	memcpy( m_pTachyonWnd->m_Device.m_vConstantPS, vConstantPS, PC_COUNT * sizeof(WORD));
	if(!m_pTachyonWnd->InitDevices())
	{
		CString strTITLE;
		CString strMSG;

		strMSG = CTChart::LoadString( TSTR_ERR_FAILINITDEVICE);
		m_pMainWnd->GetWindowText(strTITLE);
		m_pMainWnd->ShowWindow(SW_HIDE);

		CTWindow::ShowMessageBox( strMSG, strTITLE, MB_OK);
		return FALSE;
	}

	m_pTachyonWnd->AdjustWindowSize(
		m_pTachyonWnd->m_Device.m_option.m_dwScreenX,
		m_pTachyonWnd->m_Device.m_option.m_dwScreenY );

	CTMiniDump::SetHWND(m_pMainWnd->GetSafeHwnd());

	if(m_bFirstRun)
		((CTClientWnd *) m_pTachyonWnd)->ResetTOption();

	CString strCmdForceCon;
	strCmdForceCon = CTChart::LoadString( TSTR_STARTCMD_FORCECON);

	if( strCmdLine.Replace(strCmdForceCon, "") > 0 )
		m_bForceConnect = TRUE;

	m_pTachyonWnd->m_strIPAddr = m_lpCmdLine;
	if( m_pTachyonWnd->m_strIPAddr != _T("") )
	{
		if( CTNationOption::MODIFY_DIRECTLOGIN )
		{
			int n = 0;

			m_pTachyonWnd->m_strIPAddr = strCmdLine.Tokenize( _T(" "), n );

			if( n == -1 )
				m_pTachyonWnd->m_dwPort = (DWORD)(-1);
			else
			{
				CString strPort = strCmdLine.Tokenize( _T(" "), n );
				m_pTachyonWnd->m_dwPort = atoi( strPort );
			}

			if( n == -1 )
				m_pTachyonWnd->m_strID.Empty();
			else
				m_pTachyonWnd->m_strID = strCmdLine.Tokenize( _T(" "), n );

			if( n == -1 )
				m_pTachyonWnd->m_strPW.Empty();
			else
				m_pTachyonWnd->m_strPW = strCmdLine.Tokenize( _T(" "), n );

			if( n == -1 )
				m_pTachyonWnd->m_bSiteCode = BYTE(-1);
			else
			{
				CString strSiteCode = strCmdLine.Tokenize( _T(" "), n );
				m_pTachyonWnd->m_bSiteCode = atoi( strSiteCode );
			}

			m_pTachyonWnd->m_bDirectLogin =
				!m_pTachyonWnd->m_strID.IsEmpty() &&
				!m_pTachyonWnd->m_strPW.IsEmpty() &&
				m_pTachyonWnd->m_bSiteCode != (BYTE)(-1);

			((CTClientWnd *) m_pTachyonWnd)->m_bChannel = BYTE(1);
		}
		else
		{
			DWORD dwChannel = 1;

			sscanf( m_lpCmdLine, "%s %d %d",
				LPCTSTR(m_pTachyonWnd->m_strIPAddr),
				&m_pTachyonWnd->m_dwPort,
				&dwChannel);
			((CTClientWnd *) m_pTachyonWnd)->m_bChannel = BYTE(dwChannel);
		}
	}

	if( CTNationOption::KOR || CTNationOption::UNITEDKINGDOM)
		CCurse::Load(NULL, IDR_TEXT_CURSE, "TEXT");
	else if( CTNationOption::ENGLISH )
		CCurse::Load(NULL, IDR_TEXT_CURSE_GSP, "TEXT");

	m_cs.Lock();
	if(!CreateLoadThread())
	{
		m_cs.Unlock();
		return FALSE;
	}
	m_cs.Unlock();

	TRY
	{
		LPTLOADCMD pTCMD = new TLOADCMD;

		pTCMD->m_dwTCMD = TLOADCMD_RES;
		pTCMD->m_pTBUF = NULL;

		SMART_LOCKCS(&m_cs);
		m_pTachyonWnd->m_bActivate = FALSE;
		m_qTLOADCMD.push(pTCMD);
		m_vLoadEvent.Set();
	}
	CATCH(CFileException, fe)
	{
		m_cs.Lock();
		ExitLoadThread(TRUE);
		m_cs.Unlock();

		CString msg;
		msg = CTChart::Format( TSTR_ERROR_FILE, (LPCTSTR)fe->m_strFileName);
		CTWindow::ShowMessageBox( msg, "ERROR", MB_OK|MB_ICONERROR);
		CTWindow::PostQuit();

		return FALSE;
	}
	AND_CATCH(CMemoryException, me)
	{
		m_cs.Lock();
		ExitLoadThread(TRUE);
		m_cs.Unlock();

		CString msg;
		msg = CTChart::LoadString( TSTR_ERROR_MEMORY);
		CTWindow::ShowMessageBox( msg, "ERROR", MB_OK|MB_ICONERROR);
		CTWindow::PostQuit();

		return FALSE;
	}
	END_CATCH
	
	if( m_pTachyonWnd->m_Device.m_option.m_bWindowedMode)
		m_pTachyonWnd->ShowWindow(SW_SHOW);
	else
		m_pTachyonWnd->ShowWindow(SW_MAXIMIZE);

	m_pTachyonWnd->SetFocus();

/*#ifndef WINFIX
	WTSRegisterSessionNotification(TSAFE_HWND(m_pTachyonWnd),NOTIFY_FOR_THIS_SESSION);
#endif*/

	return TRUE;
}

int CTClientApp::ExitInstance()
{
	if(m_bLoaded)
		CTachyonSession::ReleaseTachyonSession();


#ifdef _WIN32
	GdiplusShutdown(m_pGDI);
	CoUninitialize();
#endif

	TSocketCleanup();
	return CTachyonApp::ExitInstance();
}

#ifdef _WIN32
#define TNATION_LANG(x)				LANG_##x
#else
#define TNATION_LANG(x)				0
#endif

// The code page of the nation's texts and, on Windows, its language for the calling thread (the
// resources come in several languages). Korean when no nation matches.
void CTClientApp::SetNationLocale()
{
	static const struct
	{
		BOOL *m_pNATION;
		WORD m_wLANG;
		UINT m_nCodePage;
	} vLOCALE[] = {
		{ &CTNationOption::GERMANY, TNATION_LANG(GERMAN), 1252 },
		{ &CTNationOption::GREECE, TNATION_LANG(GREEK), 1253 },
		{ &CTNationOption::CZECH, TNATION_LANG(CZECH), 1250 },
		{ &CTNationOption::ITALY, TNATION_LANG(ITALIAN), 1252 },
		{ &CTNationOption::SPAIN, TNATION_LANG(SPANISH), 1252 },
		{ &CTNationOption::UNITEDKINGDOM, TNATION_LANG(ENGLISH), 1252 },
		{ &CTNationOption::UNITEDSTATE, TNATION_LANG(ENGLISH), 1252 },
		{ &CTNationOption::ENGLISH, TNATION_LANG(ENGLISH), 1252 },
		{ &CTNationOption::JAPAN, TNATION_LANG(JAPANESE), 932 },
		{ &CTNationOption::POLAND, TNATION_LANG(POLISH), 1250 },
		{ &CTNationOption::FRANCE, TNATION_LANG(FRENCH), 1252 },
		{ &CTNationOption::TAIWAN, TNATION_LANG(CHINESE), 950 },
		{ &CTNationOption::RUSSIA, TNATION_LANG(RUSSIAN), 1251 },
		{ &CTNationOption::ROMANIA, TNATION_LANG(ROMANIAN), 1250 },
		{ &CTNationOption::HUNGARY, TNATION_LANG(HUNGARIAN), 1250 },
		{ &CTNationOption::TURKEY, TNATION_LANG(TURKISH), 1254 },
		{ &CTNationOption::PORTUGAL, TNATION_LANG(PORTUGUESE), 1252 } };

	for( size_t i=0; i<sizeof(vLOCALE) / sizeof(vLOCALE[0]); i++)
		if(*vLOCALE[i].m_pNATION)
		{
#ifdef _WIN32
			SetThreadLocale( MAKELCID( MAKELANGID( vLOCALE[i].m_wLANG, SUBLANG_DEFAULT), SORT_DEFAULT));
#endif
			CTCodePage::Set(vLOCALE[i].m_nCodePage);
			return;
		}

	CTCodePage::Set(949);
}

BYTE CTClientApp::CreateLoadThread()
{
	CTClientWnd *pWnd = (CTClientWnd *) m_pTachyonWnd;

	if(!m_vLoadThread.Start( [pWnd]() { pWnd->LoadThread(); }))
		return FALSE;

	m_cs.Unlock();
	m_cs.Lock();

	return TRUE;
}

void CTClientApp::ExitLoadThread( BYTE bCancelCMD)
{
	if(!m_vLoadThread.IsRunning())
		return;

	if(bCancelCMD)
		ClearTLoadCMD();

	m_bCancelLoad = bCancelCMD;
	m_bLoadRun = FALSE;
	m_cs.Unlock();

	m_vLoadThread.SetPriority(TTHREAD_PRIORITY_NORMAL);
	m_vLoadEvent.Set();
	m_vLoadThread.Join();

	m_cs.Lock();

	m_bCancelLoad = FALSE;
	m_bLoadRun = TRUE;
}

#define REG_SETTINGS_RESET_IDENTITY		(0x00000001)		// 기존 값을 다른 값으로 세팅하면 디폴트로 리셋된다. ( 0을 제외한 값 )

void CTClientApp::LoadStdProfileSettings()
{
	CTachyonApp::LoadStdProfileSettings();
	CTSettingFrame::LoadGraphicsOptions();

	m_pTachyonWnd->m_Device.m_option.m_bUseSHADER = FALSE;

	CTKeySetting::GetInstance()->LoadRegistry(TREGISTRY_KEY);

	((CTClientWnd *) m_pTachyonWnd)->m_MainGame.m_vKEY.ResetSTATE();

	INT nReset = GetProfileInt(
		_T("Settings"),
		_T("Reset"),
		0);

	if(nReset != REG_SETTINGS_RESET_IDENTITY)
	{
		WriteProfileInt(
			_T("Settings"),
			_T("Reset"),
			REG_SETTINGS_RESET_IDENTITY);

		return ;
	}

	CTClientGame::m_vTOPTION.m_bMapDETAIL = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("MapDETAIL"),
		CTClientGame::m_vTOPTION.m_bMapDETAIL);

	CTClientGame::m_vTOPTION.m_bObjDETAIL = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("ObjDETAIL"),
		CTClientGame::m_vTOPTION.m_bObjDETAIL);

	CTClientGame::m_vTOPTION.m_bMapSHADOW = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("MapSHADOW"),
		CTClientGame::m_vTOPTION.m_bMapSHADOW);

	CTClientGame::m_vTOPTION.m_bObjSHADOW = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("ObjSHADOW"),
		CTClientGame::m_vTOPTION.m_bObjSHADOW);

	CTClientGame::m_vTOPTION.m_bMapSFX = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("MapSFX"),
		CTClientGame::m_vTOPTION.m_bMapSFX);

	CTachyonSFX::m_bOptionLodLevel = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("SfxDETAIL"),
		CTachyonSFX::m_bOptionLodLevel);

	CTClientGame::m_vTOPTION.m_bNpcNAME = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("NpcNAME"),
		CTClientGame::m_vTOPTION.m_bNpcNAME);

	CTClientGame::m_vTOPTION.m_bMonNAME = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("MonNAME"),
		CTClientGame::m_vTOPTION.m_bMonNAME);

	CTClientGame::m_vTOPTION.m_bPcNAME = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("PcNAME"),
		CTClientGame::m_vTOPTION.m_bPcNAME);

	CTachyonMedia::m_bMasterVolume = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("MainVolume"),
		CTachyonMedia::m_bMasterVolume);

	CT3DMusic::m_bMasterVolume = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("BGMVolume"),
		CT3DMusic::m_bMasterVolume);

	CD3DSound::m_bMasterVolume = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("SFXVolume"),
		CD3DSound::m_bMasterVolume);

	CTClientGame::m_vTOPTION.m_bDungeonLIGHTMAP = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DLIGHTMAP"),
		CTClientGame::m_vTOPTION.m_bDungeonLIGHTMAP);

	CTClientGame::m_vTOPTION.m_bFieldLIGHTMAP = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("FLIGHTMAP"),
		CTClientGame::m_vTOPTION.m_bFieldLIGHTMAP);

	CTClientGame::m_vTOPTION.m_bFarIMAGE = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("FarIMAGE"),
		CTClientGame::m_vTOPTION.m_bFarIMAGE);

	CTClientGame::m_bGroupMonNames = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("GroupMonNames"),
		CTClientGame::m_bGroupMonNames);

	CTClientGame::m_fGroupMonNamesNear = FLOAT(atof(GetProfileString(
		_T("Settings"),
		_T("GroupMonNamesNear"),
		_T("20.0"))));

	CTClientGame::m_fGroupMonNamesRatio = FLOAT(atof(GetProfileString(
		_T("Settings"),
		_T("GroupMonNamesRatio"),
		_T("0.5"))));

	CTClientGame::m_vTOPTION.m_bAutoHelp = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("AUTOHELP"),
		CTClientGame::m_vTOPTION.m_bAutoHelp);

	CTClientGame::m_vTOPTION.m_bTalkBox = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("TALKBOX"),
		CTClientGame::m_vTOPTION.m_bTalkBox);

	CTClientGame::m_vTOPTION.m_bDenyWhisper = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DENYWHI"),
		CTClientGame::m_vTOPTION.m_bDenyWhisper);

	CTClientGame::m_vTOPTION.m_bDenyCommunity = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DENYCOM"),
		CTClientGame::m_vTOPTION.m_bDenyCommunity);

	CTClientGame::m_vTOPTION.m_bContinualChat = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("CONCHAT"),
		CTClientGame::m_vTOPTION.m_bContinualChat);

	CTClientGame::m_vTOPTION.m_bMouseClickMove = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("MOUSECLICKMOVE"),
		CTClientGame::m_vTOPTION.m_bMouseClickMove);

	CTClientGame::m_vTOPTION.m_bAutoTargeting = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("AUTOTARGETING"),
		CTClientGame::m_vTOPTION.m_bAutoTargeting);

	CTClientGame::m_vTOPTION.m_bShowCaution15 = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("SHOW_CAUTION_15"),
		CTClientGame::m_vTOPTION.m_bShowCaution15);

	CTClientGame::m_vTOPTION.m_bDisableDoubleSkill = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DISABLE_DOUBLE_SKILL"),
		CTClientGame::m_vTOPTION.m_bDisableDoubleSkill);

	CTClientGame::m_vTOPTION.m_bDontShowOtherCompanions = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DISABLE_OTHER_COMPANIONS"),
		CTClientGame::m_vTOPTION.m_bDontShowOtherCompanions);

	CTClientGame::m_vTOPTION.m_bHideTournament = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DISABLE_TOURNAMENT_AUDIENCE"),
		CTClientGame::m_vTOPTION.m_bHideTournament);

	CTClientGame::m_vTOPTION.m_bHideArena = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DISABLE_ARENA_AUDIENCE"),
		CTClientGame::m_vTOPTION.m_bHideArena);

	CTClientGame::m_vTOPTION.m_bHideDuel = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DISABLE_DUEL_AUDIENCE"),
		CTClientGame::m_vTOPTION.m_bHideDuel);

	CTClientGame::m_vTOPTION.m_bDisableAutoSelectSFX = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DISABLE_AUTO_SELECT_SFX"),
		CTClientGame::m_vTOPTION.m_bDisableAutoSelectSFX);

	CTClientGame::m_vTOPTION.m_bDisableChatTransparency = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("DISABLE_CHAT_TRANSPARENCY"),
		CTClientGame::m_vTOPTION.m_bDisableChatTransparency);

	CTClientGame::m_vTOPTION.m_bUIBar = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("UTILITYBAR"),
		CTClientGame::m_vTOPTION.m_bUIBar);

	CTachyonMedia::m_bON = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("MASTER"),
		CTachyonMedia::m_bON);

	CD3DSound::m_bON = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("SOUND"),
		CD3DSound::m_bON);

	CT3DMusic::m_bON = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("BGM"),
		CT3DMusic::m_bON);

	CTClientGame::m_vTOPTION.m_fOBJRange = FLOAT(atof(GetProfileString(
		_T("Settings"),
		_T("OBJRange"),
		_T("1.0"))));

	CString strFont = GetProfileString(
		_T("Settings"),
		_T("Font"),
		_T(""));
	if( !strFont.IsEmpty() )
		SetForceTachyonFont(strFont);
	
	INT nFontSizeRate = GetProfileInt(
		_T("Settings"),
		_T("FontSize"),
		100);
	SetTachyonFontSizeRate(nFontSizeRate);

	// GDI+ draws the text, or with TextRenderer=FontFiles the font files, as on Linux.
	CString strTextRenderer = GetProfileString(
		_T("Settings"),
		_T("TextRenderer"),
		_T("GDI+"));
	CTTextRaster::SetFontFiles(!strTextRenderer.CompareNoCase(_T("FontFiles")));

	CString strFontQuality = GetProfileString(
		_T("Settings"),
		_T("FontQuality"),
		_T("ANTIALIASED_QUALITY") );
	SetTachyonFontQuality( strFontQuality );

	m_bFirstRun = (BYTE) GetProfileInt(
		_T("Settings"),
		_T("FIRST"),
		TRUE);

	if(GetProfileInt( _T("Settings"), _T("NullRes"), 0))
		CTachyonRes::m_bUseNullTex = TRUE;
}

void CTClientApp::SaveStdProfileSettings()
{
	CTachyonApp::SaveStdProfileSettings();

	WriteProfileInt(
		_T("Settings"),
		_T("MapDETAIL"),
		CTClientGame::m_vTOPTION.m_bMapDETAIL);

	WriteProfileInt(
		_T("Settings"),
		_T("ObjDETAIL"),
		CTClientGame::m_vTOPTION.m_bObjDETAIL);

	WriteProfileInt(
		_T("Settings"),
		_T("MapSHADOW"),
		CTClientGame::m_vTOPTION.m_bMapSHADOW);

	WriteProfileInt(
		_T("Settings"),
		_T("ObjSHADOW"),
		CTClientGame::m_vTOPTION.m_bObjSHADOW);

	WriteProfileInt(
		_T("Settings"),
		_T("MapSFX"),
		CTClientGame::m_vTOPTION.m_bMapSFX);

	WriteProfileInt(
		_T("Settings"),
		_T("SfxDETAIL"),
		CTachyonSFX::m_bOptionLodLevel);

	WriteProfileInt(
		_T("Settings"),
		_T("NpcNAME"),
		CTClientGame::m_vTOPTION.m_bNpcNAME);

	WriteProfileInt(
		_T("Settings"),
		_T("MonNAME"),
		CTClientGame::m_vTOPTION.m_bMonNAME);

	WriteProfileInt(
		_T("Settings"),
		_T("PcNAME"),
		CTClientGame::m_vTOPTION.m_bPcNAME);

	WriteProfileInt(
		_T("Settings"),
		_T("MainVolume"),
		CTachyonMedia::m_bMasterVolume);

	WriteProfileInt(
		_T("Settings"),
		_T("BGMVolume"),
		CT3DMusic::m_bMasterVolume);

	WriteProfileInt(
		_T("Settings"),
		_T("SFXVolume"),
		CD3DSound::m_bMasterVolume);

	WriteProfileInt(
		_T("Settings"),
		_T("DLIGHTMAP"),
		CTClientGame::m_vTOPTION.m_bDungeonLIGHTMAP);

	WriteProfileInt(
		_T("Settings"),
		_T("FLIGHTMAP"),
		CTClientGame::m_vTOPTION.m_bFieldLIGHTMAP);

	WriteProfileInt(
		_T("Settings"),
		_T("FarIMAGE"),
		CTClientGame::m_vTOPTION.m_bFarIMAGE);

	WriteProfileInt(
		_T("Settings"),
		_T("AUTOHELP"),
		CTClientGame::m_vTOPTION.m_bAutoHelp);

	WriteProfileInt(
		_T("Settings"),
		_T("TALKBOX"),
		CTClientGame::m_vTOPTION.m_bTalkBox);

	WriteProfileInt(
		_T("Settings"),
		_T("DENYWHI"),
		CTClientGame::m_vTOPTION.m_bDenyWhisper);

	WriteProfileInt(
		_T("Settings"),
		_T("DENYCOM"),
		CTClientGame::m_vTOPTION.m_bDenyCommunity);

	WriteProfileInt(
		_T("Settings"),
		_T("CONCHAT"),
		CTClientGame::m_vTOPTION.m_bContinualChat);

	WriteProfileInt(
		_T("Settings"),
		_T("MOUSECLICKMOVE"),
		CTClientGame::m_vTOPTION.m_bMouseClickMove);

	WriteProfileInt(
		_T("Settings"),
		_T("AUTOTARGETING"),
		CTClientGame::m_vTOPTION.m_bAutoTargeting);

	WriteProfileInt(
		_T("Settings"),
		_T("DISABLE_DOUBLE_SKILL"),
		CTClientGame::m_vTOPTION.m_bDisableDoubleSkill);

	WriteProfileInt(
		_T("Settings"),
		_T("DISABLE_OTHER_COMPANIONS"),
		CTClientGame::m_vTOPTION.m_bDontShowOtherCompanions);
	
	WriteProfileInt(
		_T("Settings"),
		_T("DISABLE_TOURNAMENT_AUDIENCE"),
		CTClientGame::m_vTOPTION.m_bHideTournament);

	WriteProfileInt(
		_T("Settings"),
		_T("DISABLE_ARENA_AUDIENCE"),
		CTClientGame::m_vTOPTION.m_bHideArena);

	WriteProfileInt(
		_T("Settings"),
		_T("DISABLE_DUEL_AUDIENCE"),
		CTClientGame::m_vTOPTION.m_bHideDuel);

	WriteProfileInt(
		_T("Settings"),
		_T("DISABLE_AUTO_SELECT_SFX"),
		CTClientGame::m_vTOPTION.m_bDisableAutoSelectSFX);

	WriteProfileInt(
		_T("Settings"),
		_T("DISABLE_CHAT_TRANSPARENCY"),
		CTClientGame::m_vTOPTION.m_bDisableChatTransparency);

	WriteProfileInt(
		_T("Settings"),
		_T("SHOW_CAUTION_15"),
		CTClientGame::m_vTOPTION.m_bShowCaution15);

	WriteProfileInt(
		_T("Settings"),
		_T("UTILITYBAR"),
		CTClientGame::m_vTOPTION.m_bUIBar);

	WriteProfileInt(
		_T("Settings"),
		_T("MASTER"),
		CTachyonMedia::m_bON);

	WriteProfileInt(
		_T("Settings"),
		_T("SOUND"),
		CD3DSound::m_bON);

	WriteProfileInt(
		_T("Settings"),
		_T("BGM"),
		CT3DMusic::m_bON);

	WriteProfileInt(
		_T("Settings"),
		_T("FIRST"),
		FALSE);

	CString strValue;
	strValue.Format( _T("%f"), CTClientGame::m_vTOPTION.m_fOBJRange);

	WriteProfileString(
		_T("Settings"),
		_T("OBJRange"),
		strValue);
}

void CTClientApp::ToggleImeLocalMode()
{
	CTachyonInput::SetImeNativeMode(!CTachyonInput::IsImeNativeMode());
}

BOOL CTClientApp::IsImeLocalMode()
{
	return CTachyonInput::IsImeNativeMode();
}

BYTE CTClientApp::MainProc()
{
	//static DWORD dwServiceTick = ((CTClientWnd *) m_pTachyonWnd)->GetTClientTickCount();
	DWORD dwServiceCurTick = ((CTClientWnd *) m_pTachyonWnd)->GetTClientTickCount();

	static DWORD dwMSGTick = 0;
	BYTE bEVENT = TWINDOW_NOEVENT;

	CTachyonSession::PollAll();

	// Events for up to TTICK_INTERVAL, then a frame. A closed window only waits for its quit.
	DWORD dwPREV = ((CTClientWnd *) m_pTachyonWnd)->GetTClientTickCount();
	if( dwMSGTick < TTICK_INTERVAL || !m_pTachyonWnd->GetSafeHwnd() )
		bEVENT = CTWindow::PeekEvent();

	if( bEVENT != TWINDOW_NOEVENT )
	{
		if( bEVENT == TWINDOW_QUIT )
		{
			SaveStdProfileSettings();
			m_pTachyonWnd->DestroyWindow();

			delete m_pTachyonWnd;
			m_pTachyonWnd = NULL;

			return FALSE;
		}

		// The window's handlers took the event: count the time they took.
		DWORD dwTICK = ((CTClientWnd *) m_pTachyonWnd)->GetTClientTickCount();

		if( dwTICK > dwPREV )
			dwMSGTick += dwTICK - dwPREV;
	}
	else if(m_pTachyonWnd->GetSafeHwnd())
	{
		dwMSGTick = 0;

		if(!m_pTachyonWnd->m_bActivate)
		{
			// Wake up for an event or after a short delay, so the sessions are still polled.
			m_cs.Unlock();
			CTWindow::WaitEvent(TSESSION_IDLE_WAIT);
			m_cs.Lock();

#ifndef TEST_MODE
			if(!m_pTachyonWnd->IsForeground())
				m_dwSLEEP = 100;
#endif
		}
		else if(!m_pTachyonWnd->m_bOnMovie)
		{
#ifndef TEST_MODE
			if(!m_pTachyonWnd->IsForeground())
				m_dwSLEEP = 10;
#endif

			m_pTachyonWnd->Render();

#ifdef TEST_MODE
			CTProfileManager::Increment_Frame_Counter();
#endif
		}
	}

	while(!m_pTachyonWnd->m_vCOMMAND.empty())
	{
		m_pTachyonWnd->OnCommand(*(m_pTachyonWnd->m_vCOMMAND.begin()));
		m_pTachyonWnd->m_vCOMMAND.erase(m_pTachyonWnd->m_vCOMMAND.begin());
	}

	return TRUE;
}

int CTClientApp::Run()
{
	// Set this to 0 if you do not want to see the MFC memoryleak-detection output. If you want to, comment this line out and #define new DEBUG_NEW for tracing the location.
	_CrtSetDbgFlag(0);

	while(m_pTachyonWnd)
	{
		if(m_dwSLEEP)
		{
			//Sleep(m_dwSLEEP);
			m_dwSLEEP = 0;
		}
		SMART_LOCKCS(&m_cs);
		if(!MainProc())
			break;

		if( m_bNeedSleep && (!m_qTLOADCMD.empty() || !m_bWait) )
		{
			static DWORD dwCount = 0;
			if(!(dwCount % 3))
				m_dwSLEEP = max( m_dwSLEEP, 30);
			dwCount++;
		}

		if(((CTClientWnd *) m_pTachyonWnd)->m_bResetDevice)
			if(m_bLoaded)
				((CTClientWnd *) m_pTachyonWnd)->RestoreDevice();
			else if(m_pTachyonWnd->m_Device.Reset())
			{
				((CTClientWnd *) m_pTachyonWnd)->m_vResetEvent.Set();
				((CTClientWnd *) m_pTachyonWnd)->m_bResetDevice = FALSE;
			}
	}
	ExitInstance();

	return FALSE;
}

void CTClientApp::ClearTLoadCMD()
{
	while(!m_qTLOADCMD.empty())
	{
		DeleteTLoadCMD(m_qTLOADCMD.front());
		m_qTLOADCMD.pop();
	}
}

void CTClientApp::DeleteTLoadCMD( LPTLOADCMD pTCMD)
{
	if(!pTCMD)
		return;

	switch(pTCMD->m_dwTCMD)
	{
	case TLOADCMD_OBJ	:
		if(pTCMD->m_pTBUF)
		{
			delete (LPTLOADOBJ) pTCMD->m_pTBUF;
			pTCMD->m_pTBUF = NULL;
		}

		break;
	}

	delete pTCMD;
}
