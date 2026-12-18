#include "common/Platform.h"
#include "common/Debug.h"

#include <stdarg.h>
#include <stdio.h>

static char g_debugBuffer[0x480];  // 0x0057E130 (the next global is at 0x0057E5B0)

// 0x000218A0
int DebugPrintf(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	vsprintf(g_debugBuffer, format, args);
	va_end(args);
	OutputDebugStringA(g_debugBuffer);
	return 0;
}

// 0x000218D0
bool IsDebugMonitorPresent()
{
#ifdef EVOX_WIN32
	// (No debug monitor on Windows.)
	return false;
#else
	void *prcb;
	__asm__ volatile("movl %%fs:0x20, %0" : "=r"(prcb));
	return *(void **)((char *)prcb + 0x250) != nullptr;
#endif
}
