#pragma once

#ifdef _WIN32


class CTMiniDump
{
public:
	CTMiniDump();
	~CTMiniDump();

	static void SetOption(_MINIDUMP_TYPE nDumpType);
	static void SetSocket(SOCKET sock);

	static void SetHWND(HWND hWnd);


	static LONG WINAPI TopLevelExceptionFilter(_EXCEPTION_POINTERS *pException);

private:
	static const char* GetFaultReason(_EXCEPTION_POINTERS* pExPtrs);
};

extern CTMiniDump theTMiniDump;

#else

// The crash dump is a Windows one: elsewhere the client only keeps the calls.
class CTMiniDump
{
public:
	static void SetOption( int nDumpType) {}
	static void SetSocket( SOCKET sock) {}

	static void SetHWND( HWND hWnd) {}
};

#define MiniDumpNormal				0
#endif
