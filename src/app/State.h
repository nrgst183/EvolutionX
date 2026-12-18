// State shared between the screens and their background threads (the
// EEPROM backup, the action scripts, the BIOS flash).
#pragma once

#include "common/Platform.h"

class CEvoxApp;

// Background work.
void StartBackupThread();                   // 0x00020460 (thread 0x0001FFC0)
extern HANDLE g_backupThread;               // 0x0057E5B8
extern HANDLE g_scriptThread;               // 0x0057E5BC NULL once the script is done
extern int g_actionScript;                  // 0x0057D3E0 which [Action_xx] to run
extern bool g_scriptFlashPending;         // 0x0057E5C0
extern char g_scriptFlashFile[0x100];         // 0x0047CFE0

// The BIOS flash screen's state.
extern BYTE g_flashChipId[2];               // 0x00095BC0 manufacturer, device (0xFF: not read)
extern wchar_t g_flashText1[0x400];         // 0x0057E5C8
extern wchar_t g_flashText2[0x400];         // 0x0057EDC8

