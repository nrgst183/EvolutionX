#include "input/Remote.h"

#include <stddef.h>
#include <string.h>

EVOX_LAYOUT(offsetof(RemotePort, device) == 0x1C && sizeof(RemotePort) == 0x28, "RemotePort layout");

XINPUT_STATE g_remoteStates[4];
RemotePort g_remotes[4];

static DWORD g_remoteLastPacket = 0xFFFFFFFF;   // 0x000CE9F0
static int g_remoteRepeat;                      // 0x00590F70

static bool g_keyboardReady;                    // 0x00590F88
static HANDLE g_keyboards[4];                   // 0x00590F78
static XINPUT_DEBUG_KEYSTROKE g_keystroke;      // 0x00590F74

// Auto-poll and interrupt-out, 32 ms both ways (0x00202003).
static XINPUT_POLLING_PARAMETERS MakePolling32()
{
	XINPUT_POLLING_PARAMETERS polling = {};
	polling.fAutoPoll = TRUE;
	polling.fInterruptOut = TRUE;
	polling.bInputInterval = 32;
	polling.bOutputInterval = 32;
	return polling;
}

// 0x00023D70
HRESULT CreateRemotes()
{
	DWORD connected = XGetDevices(XDEVICE_TYPE_IR_REMOTE);
	for (DWORD port = 0; port < 4; port++)
	{
		memset(&g_remoteStates[port], 0, sizeof(g_remoteStates[port]));
		memset(&g_remotes[port], 0, sizeof(g_remotes[port]));
		if (connected & (1 << port))
		{
			// Quirk: opened without polling parameters here, but with them
			// when plugged in later (ReadRemote).
			g_remotes[port].device = XInputOpen(XDEVICE_TYPE_IR_REMOTE, port, XDEVICE_NO_SLOT, NULL);
			XInputGetCapabilities(g_remotes[port].device, &g_remotes[port].caps);
		}
	}
	return S_OK;
}

// 0x00023E10
int ReadRemote()
{
	int key = 0;
	DWORD insertions, removals;
	XGetDeviceChanges(XDEVICE_TYPE_IR_REMOTE, &insertions, &removals);
	for (DWORD port = 0; port < 4; port++)
	{
		RemotePort &remote = g_remotes[port];
		remote.removed = (removals & (1 << port)) != 0;
		if (remote.removed)
		{
			if (remote.device != NULL)
				XInputClose(remote.device);
			remote.device = NULL;
		}
		remote.inserted = (insertions & (1 << port)) != 0;
		if (remote.inserted)
		{
			XINPUT_POLLING_PARAMETERS polling = MakePolling32();
			remote.device = XInputOpen(XDEVICE_TYPE_IR_REMOTE, port, XDEVICE_NO_SLOT, &polling);
		}
		if (remote.device == NULL)
			continue;
		XINPUT_STATE &state = g_remoteStates[port];
		XInputGetState(remote.device, &state);
		// A new packet is a new press; the same one counts as held while
		// the repeat count lasts.
		if (g_remoteLastPacket != state.dwPacketNumber)
		{
			g_remoteLastPacket = state.dwPacketNumber;
			g_remoteRepeat = 5;
		}
		else if (g_remoteRepeat == 0)
		{
			continue;
		}
		key = (BYTE)~state.Gamepad.wButtons;
	}
	if (g_remoteRepeat != 0)
		g_remoteRepeat--;
	switch (key)
	{
	case 28:
	case 29:
	case 32:
	case 34:
		return key;
	default:
		g_remoteRepeat = 0;
		return key;
	}
}

// 0x00023F70
HRESULT CreateDebugKeyboard()
{
	if (g_keyboardReady)
		return S_OK;
	XINPUT_DEBUG_KEYQUEUE_PARAMETERS parameters;
	parameters.dwFlags = XINPUT_DEBUG_KEYQUEUE_FLAG_KEYDOWN | XINPUT_DEBUG_KEYQUEUE_FLAG_KEYREPEAT;
	parameters.dwQueueSize = 25;
	parameters.dwRepeatDelay = 500;
	parameters.dwRepeatInterval = 50;
	if (XInputDebugInitKeyboardQueue(&parameters) != ERROR_SUCCESS)
		return E_FAIL;
	g_keyboardReady = true;
	DWORD connected = XGetDevices(XDEVICE_TYPE_DEBUG_KEYBOARD);
	for (DWORD port = 0; port < 4; port++)
	{
		if (connected & (1 << port))
		{
			XINPUT_POLLING_PARAMETERS polling = MakePolling32();
			g_keyboards[port] = XInputOpen(XDEVICE_TYPE_DEBUG_KEYBOARD, port, XDEVICE_NO_SLOT, &polling);
		}
	}
	return S_OK;
}

// 0x00024030
XINPUT_DEBUG_KEYSTROKE *ReadDebugKeyboard()
{
	DWORD insertions, removals;
	XGetDeviceChanges(XDEVICE_TYPE_DEBUG_KEYBOARD, &insertions, &removals);
	for (DWORD port = 0; port < 4; port++)
	{
		if (removals & (1 << port))
		{
			// (Fix: the original closes without checking for a handle.)
			if (g_keyboards[port] != NULL)
				XInputClose(g_keyboards[port]);
			g_keyboards[port] = NULL;
		}
		if (insertions & (1 << port))
		{
			XINPUT_POLLING_PARAMETERS polling = MakePolling32();
			g_keyboards[port] = XInputOpen(XDEVICE_TYPE_DEBUG_KEYBOARD, port, XDEVICE_NO_SLOT, &polling);
		}
		// The queue is shared by all keyboards: any open one will do.
		if (g_keyboards[port] != NULL && XInputDebugGetKeystroke(&g_keystroke) == ERROR_SUCCESS)
			return &g_keystroke;
	}
	return NULL;
}
