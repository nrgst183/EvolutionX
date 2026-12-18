// Flashing the BIOS (0x00021070-0x0002181C, and 0x005958B2 in the _text
// section): the flash chip is identified by its JEDEC ids, looked up in
// evox.ini's [BIOS] Flash lines, then erased and programmed byte by byte.
//
//   [BIOS]
//   Flash = 0x01d5,"AMD Am29F080B",0x100000
//   Flash = 0xbf61,"SST 49LF020",0x40000,0x80,0x30,0xa0
//
// (id = manufacturer << 8 | device, name, size, and optionally the erase
// and program commands; 0x80, 0x30 and 0xA0 by default.)
#pragma once

#include "common/Platform.h"

extern volatile bool g_flashing;        // 0x0047BF20 erasing or programming
extern volatile DWORD g_flashProgress;  // 0x0057F5D0 bytes done
extern DWORD g_flashSize;               // 0x00095BC4 the chip's size (1 until identified)
extern volatile int g_flashCommand;     // 0x0057F5C8 the thread's job; 0 when done, -1 on an error
extern char g_flashFile[0x100];         // 0x0047BF88 the image the thread reads
extern wchar_t g_flashTypeText[0x80];   // 0x0057D428 "Flash Type <name>"

enum
{
	FLASH_PREPARE = 1,      // identify the chip and read the image
	FLASH_WRITE = 2,        // erase, program, then power off
};

// 0x000217F0: starts the flash thread with a command, unless it's running.
void StartFlashThread(int command);
// 0x00021070: reads the chip's manufacturer and device ids, at offsets
// manufacturer and device in id mode.
void ReadFlashIds(DWORD manufacturer, DWORD device);
// 0x00021150: looks the chip up in [BIOS] Flash; true if it's listed with a
// size.
bool IdentifyFlash();
// 0x005958B2: on false, stops the CPU caching the flash (the MTRRs covering
// 0xFFF00000 and up are disabled) so writes reach the chip; true restores it.
void FlashSetCaching(bool cached);
