// State shared between the screens and their threads (see State.h).
#include "app/State.h"
#include "app/App.h"
#include "common/Debug.h"

#include <string.h>

HANDLE g_backupThread;
HANDLE g_scriptThread;
int g_actionScript;
bool g_scriptFlashPending;
char g_scriptFlashFile[0x100];
BYTE g_flashChipId[2] = {0xFF, 0xFF};
wchar_t g_flashText1[0x400];
wchar_t g_flashText2[0x400];
