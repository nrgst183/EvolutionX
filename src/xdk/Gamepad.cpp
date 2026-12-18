#include "xdk/Gamepad.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

EVOX_LAYOUT(offsetof(Gamepad, lastButtons) == 0x24, "Gamepad layout");
EVOX_LAYOUT(offsetof(Gamepad, motorLeft) == 0xB2, "Gamepad layout");
EVOX_LAYOUT(offsetof(Gamepad, caps) == 0xB6, "Gamepad layout");
EVOX_LAYOUT(offsetof(Gamepad, device) == 0xD0, "Gamepad layout");
EVOX_LAYOUT(sizeof(Gamepad) == 0xDC, "Gamepad layout");

XINPUT_STATE g_inputStates[4];
Gamepad g_gamepads[4];

// 0x003D4140: auto-poll, interrupt-out, 8 ms both ways.
static XINPUT_POLLING_PARAMETERS g_pollingParameters = {TRUE, TRUE, 0, 8, 8, 0};

// The part of 0x00026490 and 0x000265F0 after opening a controller.
static void ReadNewController(Gamepad &pad, XINPUT_STATE &state)
{
	XInputGetCapabilities(pad.device, &pad.caps);
	XInputGetState(pad.device, &state);
	pad.lastButtons = state.Gamepad.wButtons;
	for (int i = 0; i < 8; i++)
		pad.lastAnalogButtons[i] = state.Gamepad.bAnalogButtons[i] > GAMEPAD_ANALOG_THRESHOLD;
}

// 0x00026490
HRESULT CreateGamepads(Gamepad **gamepads)
{
	DWORD connected = XGetDevices(XDEVICE_TYPE_GAMEPAD);
	for (DWORD port = 0; port < 4; port++)
	{
		memset(&g_inputStates[port], 0, sizeof(g_inputStates[port]));
		memset(&g_gamepads[port], 0, sizeof(g_gamepads[port]));
		if (connected & (1 << port))
		{
			g_gamepads[port].device = XInputOpen(XDEVICE_TYPE_GAMEPAD, port, XDEVICE_NO_SLOT, &g_pollingParameters);
			ReadNewController(g_gamepads[port], g_inputStates[port]);
		}
	}
	if (gamepads != NULL)
		*gamepads = g_gamepads;
	return S_OK;
}

// A thumbstick axis to -1..1, with the inner 24% dead.
static float ThumbAxis(SHORT value)
{
	float f = (value + 0.5f) / 32767.5f;
	float sign = f < 0.0f ? -1.0f : 1.0f;
	float magnitude = (fabsf(f) - 0.24f) / 0.76f;
	if (magnitude < 0.0f)
		magnitude = 0.0f;
	return magnitude * sign;
}

// 0x000267A0
void ReadGamepads(Gamepad *gamepads)
{
	if (gamepads == NULL)
		gamepads = g_gamepads;
	UpdateGamepadDevices(gamepads);
	for (int port = 0; port < 4; port++)
	{
		Gamepad &pad = gamepads[port];
		if (pad.device == NULL)
			continue;
		// Quirk: always reads into g_inputStates, whichever array was passed.
		XInputGetState(pad.device, &g_inputStates[port]);
		pad.state = g_inputStates[port].Gamepad;
		pad.thumbLX = ThumbAxis(pad.state.sThumbLX);
		pad.thumbLY = ThumbAxis(pad.state.sThumbLY);
		pad.thumbRX = ThumbAxis(pad.state.sThumbRX);
		pad.thumbRY = ThumbAxis(pad.state.sThumbRY);

		WORD buttons = pad.state.wButtons;
		WORD last = pad.lastButtons;
		pad.lastButtons = buttons;
		pad.pressedButtons = buttons & (buttons ^ last);
		for (int i = 0; i < 8; i++)
		{
			BOOL down = pad.state.bAnalogButtons[i] > GAMEPAD_ANALOG_THRESHOLD;
			pad.pressedAnalogButtons[i] = down && !pad.lastAnalogButtons[i];
			pad.lastAnalogButtons[i] = down;
		}
	}
}

// 0x000265F0
void UpdateGamepadDevices(Gamepad *gamepads)
{
	if (gamepads == NULL)
		gamepads = g_gamepads;
	DWORD insertions, removals;
	XGetDeviceChanges(XDEVICE_TYPE_GAMEPAD, &insertions, &removals);
	for (DWORD port = 0; port < 4; port++)
	{
		Gamepad &pad = gamepads[port];
		pad.removed = (removals & (1 << port)) != 0;
		if (pad.removed)
		{
			if (pad.device != NULL)
				XInputClose(pad.device);
			pad.device = NULL;
			pad.motorLeft = 0;
			pad.motorRight = 0;
		}
		pad.inserted = (insertions & (1 << port)) != 0;
		if (pad.inserted)
		{
			pad.device = XInputOpen(XDEVICE_TYPE_GAMEPAD, port, XDEVICE_NO_SLOT, &g_pollingParameters);
			if (pad.device != NULL)
			{
				// Quirk: the state and the last-button fields are always
				// g_gamepads'/g_inputStates', whichever array was passed.
				g_gamepads[port].device = pad.device;
				ReadNewController(g_gamepads[port], g_inputStates[port]);
			}
		}
	}
}
