// The four controller ports (0x00026490-0x00026793; the XDK sample
// framework's XBInput, as EvoX uses it). Opening and hot-plugging are here;
// reading the buttons each frame is part of the app's Run.
#pragma once

#include "common/Platform.h"

// An analog button counts as pressed above this.
#define GAMEPAD_ANALOG_THRESHOLD 30

struct Gamepad                  // 0xDC bytes
{
	XINPUT_GAMEPAD state;       // +0x00 this frame's
	WORD pad12;
	float thumbLX, thumbLY;     // +0x14 -1..1, with a dead zone (set by Run)
	float thumbRX, thumbRY;     // +0x1C
	WORD lastButtons;           // +0x24
	WORD pad26;
	BOOL lastAnalogButtons[8];  // +0x28
	WORD pressedButtons;        // +0x48 newly pressed this frame
	WORD pad4A;
	BOOL pressedAnalogButtons[8]; // +0x4C
	BYTE unknown6C[0x46];       // +0x6C
	WORD motorLeft;             // +0xB2 \ cleared when the controller is removed
	WORD motorRight;            // +0xB4 /
	XINPUT_CAPABILITIES caps;   // +0xB6
	BYTE capsPad;               // the XDK's XINPUT_CAPABILITIES is 26 bytes (aligned); RXDK's is packed, 25
	HANDLE device;              // +0xD0 NULL when nothing is plugged in
	BOOL inserted;              // +0xD4 plugged in since the last update
	BOOL removed;               // +0xD8 pulled out since the last update
};

extern XINPUT_STATE g_inputStates[4];   // 0x00591AB0
extern Gamepad g_gamepads[4];           // 0x00591B08

// 0x00026490: opens the controllers that are plugged in and reads them once.
HRESULT CreateGamepads(Gamepad **gamepads);
// 0x000265F0: handles controllers plugged in or pulled out since the last call.
void UpdateGamepadDevices(Gamepad *gamepads);
// 0x000267A0: the per-frame read: device changes, then each controller's
// state, thumbsticks (with a dead zone), and newly pressed buttons.
void ReadGamepads(Gamepad *gamepads);
