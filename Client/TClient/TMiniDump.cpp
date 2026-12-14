#include "stdafx.h"

// The crash dump (dbghelp): Windows only (TMiniDump.h has the other systems' stub).
#ifdef _WIN32
#include "Resource.h"
#include "TMiniDump.h"
#include "TSystemInfo.h"


MINIDUMP_TYPE	g_eDumpType = MiniDumpNormal;
HWND			g_hWnd = NULL;
CTMiniDump		theTMiniDump;
CTSystemInfo	g_SystemInfo;
CString 		g_strInfoMsg;
SOCKET			g_sock;

CTMiniDump::CTMiniDump()
{
	// 예외가 발생하면 인터랩터
	::SetUnhandledExceptionFilter(TopLevelExceptionFilter);
}

CTMiniDump::~CTMiniDump()
{
}

INT_PTR CALLBACK ErrorDlgProc(HWND hDlg,UINT iMessage,WPARAM wParam,LPARAM lParam)
{
	switch(iMessage)
	{
	case WM_INITDIALOG:
		{
			CString strTITLE;
			strTITLE = CTChart::LoadString( TSTR_BUGREPORTER_TITLE);
			SetWindowText( hDlg, (LPCTSTR) strTITLE );


			static DWORD dwTEXT[][2] =
			{
				{ IDC_STATIC_MESSAGE, TSTR_BUGREPORTER_MESSAGE},
				{ IDC_STATIC_MESSAGE2, TSTR_BUGREPORTER_MESSAGE2},
				{ IDC_STATIC_CONTENTS, TSTR_BUGREPORTER_CONTENTS},
				{ IDOK, TSTR_BUGREPORTER_BTN_OK},
				{ IDCANCEL, TSTR_BUGREPORTER_BTN_CLOSE},
			};

			for( INT i=0 ; i < 5 ; ++i )
			{
				HWND hWnd = NULL;
				hWnd = GetDlgItem( hDlg, dwTEXT[ i ][0] );
				if( hWnd )
				{
					CString strTEXT;
					strTEXT = CTChart::LoadString( (TSTRING) dwTEXT[ i ][1] );
					SetWindowText( hWnd, (LPCTSTR)strTEXT);
				}
			}

			INT nPos = 0;
			CString str = g_strInfoMsg.Tokenize("\n",nPos);
			while( !str.IsEmpty() )
			{
				SendMessage( GetDlgItem(hDlg,IDC_LIST_ERROR), LB_ADDSTRING, 0, (LPARAM)str.GetBuffer());
				str = g_strInfoMsg.Tokenize("\n",nPos);
			}
			return TRUE;
		}
		break;

	case WM_COMMAND:
		switch (wParam)
		{
		case IDOK:
			{
				EndDialog(hDlg,IDOK);
				return TRUE;
			}
		case IDCANCEL:
			{
				EndDialog(hDlg,IDCANCEL);
				return TRUE;
			}
		}
		break;
	}
	
	return FALSE;
}

LONG WINAPI CTMiniDump::TopLevelExceptionFilter(_EXCEPTION_POINTERS *pException)
{
	if(g_sock != INVALID_SOCKET)
	{
		CTachyonSession * pSession = CTachyonSession::GetSession(g_sock);
		if(pSession)
		{
			CPacket vMSG;
			vMSG.SetID( CS_COUNTDOWN_REQ );
			pSession->Say( &vMSG );
		}
	}

	LONG lResult = EXCEPTION_CONTINUE_SEARCH;

	SYSTEMTIME time;
	::GetLocalTime(&time);
	
	CString strTime;
	strTime.Format("%d-%d-%d-%d-%d-%d", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
	
	g_SystemInfo.InitInfo();
	g_strInfoMsg = g_SystemInfo.GetInfo();

	if( g_hWnd )
		::ShowWindow(g_hWnd, FALSE);

	if( ::DialogBox(GetModuleHandle(NULL), MAKEINTRESOURCE(ID_ERROR_DIALOG), NULL, ErrorDlgProc) == IDCANCEL )
	{
		Sleep( 1000 );
	//	return EXCEPTION_EXECUTE_HANDLER;
	}

	// 저장할 파일 이름 설정
	char szFilename[MAX_PATH];
	::GetModuleFileName(NULL, szFilename, MAX_PATH);
	CString strFileName = szFilename;

 	int iPos = strFileName.ReverseFind('.');
	if( iPos > 0 )
		strFileName = strFileName.Left(iPos);

	strFileName += "(" + strTime + ")" + ".dmp";

	// 파일에 기록
	HANDLE hFile = CreateFile(strFileName, GENERIC_READ|GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if( INVALID_HANDLE_VALUE == hFile )
		return lResult;

	HANDLE hProcess = GetCurrentProcess();
	DWORD dwProcessID = GetCurrentProcessId();
	DWORD dwThreadID = GetCurrentThreadId();

	MINIDUMP_EXCEPTION_INFORMATION sExceptionInfo;
	sExceptionInfo.ThreadId = dwThreadID;
	sExceptionInfo.ExceptionPointers = pException;
	sExceptionInfo.ClientPointers = FALSE;

	CString reason = GetFaultReason(pException);
	MINIDUMP_USER_STREAM stream = {};
	stream.Type = CommentStreamA;
	stream.Buffer = (PVOID)(LPCSTR)reason;
	stream.BufferSize = reason.GetLength() + 1;
	MINIDUMP_USER_STREAM_INFORMATION sUserInfo = { 1, &stream };

	if( MiniDumpWriteDump( hProcess, dwProcessID, hFile, g_eDumpType, &sExceptionInfo, &sUserInfo, NULL) )
		lResult = EXCEPTION_EXECUTE_HANDLER;
	
	CloseHandle(hFile);

	return lResult;
}

void CTMiniDump::SetOption(_MINIDUMP_TYPE nDumpType)
{
	g_eDumpType = nDumpType;
}

void CTMiniDump::SetHWND(HWND hWnd)
{
	g_hWnd = hWnd;
}

void CTMiniDump::SetSocket(SOCKET sock)
{
	g_sock = sock;
}

const char* CTMiniDump::GetFaultReason(_EXCEPTION_POINTERS* pExPtrs)
{
	if( NULL == pExPtrs || NULL == pExPtrs->ExceptionRecord || NULL ==  pExPtrs->ExceptionRecord->ExceptionCode )
		return "Unknown";

	if (::IsBadReadPtr(pExPtrs, sizeof(EXCEPTION_POINTERS))) 
		return "BAD EXCEPTION POINTERS";

	// 간단한 에러 코드라면 그냥 변환할 수 있다.
	//http://msdn.microsoft.com/library/default.asp?url=/library/en-us/debug/base/exception_record_str.asp
	switch( pExPtrs->ExceptionRecord->ExceptionCode )
	{
	case EXCEPTION_ACCESS_VIOLATION:         return "EXCEPTION_ACCESS_VIOLATION";		// 잘못된 참조
	case EXCEPTION_DATATYPE_MISALIGNMENT:    return "EXCEPTION_DATATYPE_MISALIGNMENT";  // 정렬되지않은 데이타접근
	case EXCEPTION_BREAKPOINT:               return "EXCEPTION_BREAKPOINT";				// 브레이크포인트에 걸렸을때
	case EXCEPTION_SINGLE_STEP:              return "EXCEPTION_SINGLE_STEP";			// 하나의 명령어를 실행할때
	case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:    return "EXCEPTION_ARRAY_BOUNDS_EXCEEDED";	// 배열이 넘어접근
	case EXCEPTION_FLT_DENORMAL_OPERAND:     return "EXCEPTION_FLT_DENORMAL_OPERAND";	// 정규화가 되지않는 작은값
	case EXCEPTION_FLT_DIVIDE_BY_ZERO:       return "EXCEPTION_FLT_DIVIDE_BY_ZERO";		// float 0으로나눔
	case EXCEPTION_FLT_INEXACT_RESULT:       return "EXCEPTION_FLT_INEXACT_RESULT";		// 소수를 정확하게 나타낼수없음
	case EXCEPTION_FLT_INVALID_OPERATION:    return "EXCEPTION_FLT_INVALID_OPERATION";	// 기타예외
	case EXCEPTION_FLT_OVERFLOW:             return "EXCEPTION_FLT_OVERFLOW";			// float오버플로우
	case EXCEPTION_FLT_STACK_CHECK:          return "EXCEPTION_FLT_STACK_CHECK";		// 스택에값이 넘치거나 너무작을경우
	case EXCEPTION_FLT_UNDERFLOW:            return "EXCEPTION_FLT_UNDERFLOW";			// 값이 작을때
	case EXCEPTION_INT_DIVIDE_BY_ZERO:       return "EXCEPTION_INT_DIVIDE_BY_ZERO";		// int를 0으로 나눔
	case EXCEPTION_INT_OVERFLOW:             return "EXCEPTION_INT_OVERFLOW";			// int오버플로우
	case EXCEPTION_PRIV_INSTRUCTION:         return "EXCEPTION_PRIV_INSTRUCTION";		// 명령어를 실행 할 수 없을때
	case EXCEPTION_IN_PAGE_ERROR:            return "EXCEPTION_IN_PAGE_ERROR";			// page를 로드 할 수 없는데 접근한경우
	case EXCEPTION_ILLEGAL_INSTRUCTION:      return "EXCEPTION_ILLEGAL_INSTRUCTION";	// 잘못된 명령어
	case EXCEPTION_NONCONTINUABLE_EXCEPTION: return "EXCEPTION_NONCONTINUABLE_EXCEPTION";// 진행할수 없는데 계속 진행시킬 경우
	case EXCEPTION_STACK_OVERFLOW:           return "EXCEPTION_STACK_OVERFLOW";			// 스택오버플로우
	case EXCEPTION_INVALID_DISPOSITION:      return "EXCEPTION_INVALID_DISPOSITION";	// 잘못된기능(?)접근 C에서는 발생하지 않음
	case EXCEPTION_GUARD_PAGE:               return "EXCEPTION_GUARD_PAGE";				// 접근하지못하는 page에 접근
	case EXCEPTION_INVALID_HANDLE:           return "EXCEPTION_INVALID_HANDLE";			// 잘못된 핸들
	case 0xE06D7363:                         return "Microsoft C++ Exception";			// Visual C++ 오류
	default:
		break;
	}

	return "Unknown";
}

#endif
