// The DVD remote and the debug keyboard (0x00023D70-0x000240E4).
#pragma once

#include "common/Platform.h"
#include <xkbd.h>

struct RemotePort               // 0x28 bytes
{
	XINPUT_CAPABILITIES caps;   // +0x00
	BYTE capsPad;               // (XDK's struct is 26 bytes; RXDK's packed one 25)
	BYTE unknown1A[2];
	HANDLE device;              // +0x1C
	BOOL inserted;              // +0x20
	BOOL removed;               // +0x24
};

extern XINPUT_STATE g_remoteStates[4];  // 0x00590E78
extern RemotePort g_remotes[4];         // 0x00590ED0

// 0x00023D70: opens the remotes that are plugged in.
HRESULT CreateRemotes();
// 0x00023E10: the remote key being pressed (the low byte of its button
// word, inverted), or 0. Holding a key repeats it for 5 calls; held
// longer, only keys 28, 29, 32 and 34 keep repeating.
int ReadRemote();

// 0x00023F70: sets up the debug keyboard's key queue and opens keyboards.
HRESULT CreateDebugKeyboard();
// 0x00024030: the next queued keystroke, or NULL.
XINPUT_DEBUG_KEYSTROKE *ReadDebugKeyboard();
