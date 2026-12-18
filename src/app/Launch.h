// Launching another XBE: the launch data page and the quick reboot.
#pragma once

#include "common/Platform.h"

// 0x000299C2: XAPI's internal XWriteTitleInfoNoReboot, statically linked.
// Fills the kernel's persistent launch data page: type, title id, the 3 KB
// launch data (unless type is LDT_NONE) and the launch path, which is
// "<device>;<xbe>" when withDevice is set (device defaults to the DVD drive).
NTSTATUS WriteTitleInfo(const char *xbe, const char *device, bool withDevice, DWORD launchDataType,
	DWORD titleId, const void *launchData);

// 0x00023450: launches the title the app chose (g_launchXbe on
// g_launchDevice) with a quick reboot. Doesn't return.
[[noreturn]] void LaunchPendingTitle();

// 0x000232A0: sets g_launchDevice and g_launchXbe from a DOS-style path
// ("E:\Games\Halo\default.xbe" -> "\Device\Harddisk0\Partition1\Games\Halo"
// and "default.xbe"). C: E: F: G: X: Y: Z: are hard disk partitions, D: the
// DVD drive.
void SetLaunchTarget(const char *path);
// 0x00023420: text launch data for the next title (launch data type 3).
void SetLaunchDebugData(const char *text);
