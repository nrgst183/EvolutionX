// The debug server (0x00021900-0x0002305A): a small imitation of the XDK's
// debug monitor (xbdm), so the XDK's PC tools can find the box, browse and
// copy files and launch a title ([RDTOOLS] Enable, Name).
//
// TCP port 731 takes xbdm-style text commands, one per line ("COMMAND
// key=value key="quoted value" ..."), answered with "2xx- ..." lines. The
// same port over UDP answers name lookups for [RDTOOLS] Name. Each TCP
// connection gets its own thread. A title chosen with TITLE and started with
// GO (or MAGICBOOT) is launched once that connection ends: the session sets
// the launch target and the request flag, which Run polls each frame.
#pragma once

#include "common/Platform.h"

class CDebugServer                  // 0x41E bytes
{
public:
	// 0x00022FA0: the first instance reads [RDTOOLS] and starts the listening
	// thread (0x00022F40).
	CDebugServer();
	virtual ~CDebugServer();        // 0x00021900 (vtable 0x00080FB8)

	// A connection asked for a launch (the launch target is already set).
	bool LaunchRequested() const { return m_launchRequested; }

private:
	static DWORD WINAPI ListenThread(LPVOID param);     // 0x00022F40
	static DWORD WINAPI SessionThread(LPVOID param);    // 0x00022B90
	void Listen();                                      // 0x00022C10
	void Session(SOCKET client);                        // 0x00021C00

	SOCKET m_listenSocket = INVALID_SOCKET;     // +0x004 TCP (a CSocket * in the original)
	sockaddr_in m_address = {};                 // +0x008 port 731, any address
	HANDLE m_thread = NULL;                     // +0x018 the listening thread
	BYTE m_unused1C = 0;                        // +0x01C cleared by the constructor, never read
	char m_titleDir[0x200] = {};                // +0x01D TITLE dir=, with a trailing backslash
	char m_titleName[0x200] = {};               // +0x21D TITLE name=
	bool m_launchRequested = false;             // +0x41D
};

// 0x00022FA0 (with operator new(0x41E)): made by CEvoxApp::Create when the
// network is up.
void *CreateDebugServer();
// Its byte +0x41D: a launch was asked for (Run then launches the target).
bool DebugServerWantsLaunch(void *server);
