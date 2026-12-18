// The information the skin texts show (most of the <tokens>), kept up to
// date every frame (0x0001F610 and its helpers, 0x0001F020-0x0001F5FF).
#pragma once

#include <wchar.h>

// Texts other screens show (the skin tokens are in ui/SkinText.h).
extern wchar_t g_chameleonPortText[64];     // 0x0057D3A0 "aa : 10101010"
extern wchar_t g_chameleonSwitches1[32];    // 0x0047C3E0 bits 2 and 3, "On  "/"Off  "
extern wchar_t g_chameleonSwitches2[32];    // 0x0047C290 bits 4 and 5
extern wchar_t g_chameleonModeText[32];     // 0x0047C358 "1 : 4x256", ...
extern wchar_t g_chameleonBankText[32];     // 0x0057D360 "2 : 80000 - BFFFF", ...
extern wchar_t g_textMac[32];               // 0x0047C120
extern wchar_t g_textNetMode[16];           // 0x0047CD20 DHCP / PPPOE / Static
extern wchar_t g_textLinkSpeed[32];         // 0x0057D3E8 "100/Full Duplex", "No Link!"
extern wchar_t g_textHardware[32];          // 0x0047C4A0 hardware flags and GPU/MCP revisions
extern char g_biosHash[0x40];               // 0x0047C2D0 "0x" + the MD5 of the flash, in hex
extern char g_biosName[0xE8];               // 0x0047C1E8 from [BIOS] ROM, or "Unknown"
extern bool g_use24Hour;                    // 0x00095B1B [CLOCK] Use24
extern bool g_swapDate;                     // 0x0057E5B2 [CLOCK] SwapDate (month/day)
extern bool g_safeMode;                     // 0x0057E5B3 "SafeX"

// 0x0001F610: called every frame (and after the menus are built).
void UpdateClockAndInfo();
// 0x0001F200: a drive's free space in bytes, with thousands groups
// ("12.345.678"). A shared buffer.
const wchar_t *GetFreeSpaceText(const char *drive);
// 0x0001F020: identifies the BIOS by the MD5 of its first 256 KB, from
// evox.ini's [BIOS] ROM = "name","0x<md5>" lines, and saves it as [BIOS]
// Current.
void ReadBiosInfo();
