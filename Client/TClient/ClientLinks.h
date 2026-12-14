#pragma once

#include "TClientWnd.h"

// Reviewed destinations for explicit player actions. No URLs from tables, command
// lines or downloaded files. The local server has no account or billing website.
namespace ClientLinks
{
	enum Service { Account, Shop, TopUp, Twitter, Facebook };

	inline void Open(CTClientWnd* window, Service service)
	{
		if (!window)
			return;

		const char* url = nullptr;
		const char* message = CTChart::Localize("Unable to open the website.");
		switch (service)
		{
		case Account: message = CTChart::Localize("Account registration is unavailable on this server."); break;
		case Shop: message = CTChart::Localize("The web shop is unavailable on this server."); break;
		case TopUp: message = CTChart::Localize("Payments are unavailable on this server."); break;
		case Twitter: url = "https://twitter.com"; break;
		case Facebook: url = "https://www.facebook.com/4Story/"; break;
		}

		if (url && CTWindow::OpenURL(url))
		{
			window->ShowWindow(SW_MINIMIZE);
			return;
		}

		window->MessageBoxOK(CString(message), TSTR_OK, GM_CLOSE_MSGBOX, 0);
	}
}
