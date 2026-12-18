// Memory units: mounted as drives when plugged in.
#pragma once

#include "common/Platform.h"

// 0x0057F5D8: the drive letter each memory unit got (0 when none), in the
// order port 1 top, port 1 bottom, port 2 top, ...
extern char g_memoryUnitDrives[8];

// 0x00021820: mounts memory units plugged in and unmounts those pulled out.
void UpdateMemoryUnits();
