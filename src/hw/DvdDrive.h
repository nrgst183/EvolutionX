// The DVD drive: tray state and what kind of disc is in it (0x0001FCC0,
// 0x0001FE70).
#pragma once

#include "common/Platform.h"

enum DiscType
{
	DISC_DVD_VIDEO = 0,
	DISC_AUDIO = 1,
	DISC_GAME = 2,
	DISC_NONE = 3,        // or not known yet
	DISC_EVOX = 4,        // a disc whose default.xbe has EvoX's title id
};

extern volatile int g_discType;         // 0x00095BBC

// 0x0001FE70: called every frame; when the tray state changes, updates
// <CD> (g_textCd) and, when a disc has just been closed in, starts the
// detection thread.
void UpdateDvdTray();
