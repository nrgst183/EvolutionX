// Debug output.
#pragma once

// 0x000218A0: printf to the debugger (OutputDebugStringA) through a shared
// shared buffer. Not thread-safe, as in the original.
int DebugPrintf(const char *format, ...);

// 0x000218D0: whether a debug monitor (xbdm) is loaded: the kernel's
// KPRCB.DebugMonitorData (fs:[0x20] + 0x250) is set.
bool IsDebugMonitorPresent();
