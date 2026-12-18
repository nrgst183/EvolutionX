// The Windows build (EVOX_WIN32): what the Xbox code expects of the platform
// that Windows does differently. Included by Platform.h after <xtl.h>
// (xbox/win32/include). The definitions are in xbox/win32.
#pragma once

#include <stdio.h>
#include <wchar.h>

// What MSVC 7.1's CRT had.
#ifndef Int32x32To64
#define Int32x32To64(a, b) ((LONGLONG)(LONG)(a) * (LONGLONG)(LONG)(b))
#endif

// The Xbox's paths go to folders on the PC (xbox/win32/EvoxFileMap.h).
#include "EvoxFileMap.h"

// The Xbox program's entry point (src/app/Main.cpp), which WinMain calls.
#ifdef __cplusplus
extern "C" void __cdecl EvoxXboxMain();
#else
void __cdecl EvoxXboxMain();
#endif
#define main EvoxXboxMain

// The dash's crash handler, with the crash written to EvoX.log first
// (xbox/win32/XMain.cpp).
#ifdef __cplusplus
extern "C"
#endif
LPTOP_LEVEL_EXCEPTION_FILTER WINAPI EvoxSetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER filter);
#define SetUnhandledExceptionFilter EvoxSetUnhandledExceptionFilter

// Names the code uses that windows.h already has (the XDK's didn't).
#undef GetFreeSpace

// The Xbox kernel's critical sections (Windows has the same structure).
#ifdef __cplusplus
extern "C" {
#endif
void WINAPI RtlInitializeCriticalSection(RTL_CRITICAL_SECTION *section);
void WINAPI RtlEnterCriticalSection(RTL_CRITICAL_SECTION *section);
void WINAPI RtlLeaveCriticalSection(RTL_CRITICAL_SECTION *section);
#ifdef __cplusplus
}
#endif

#ifndef MEM_NOZERO
#define MEM_NOZERO 0x800000   // (Xbox: don't clear the pages)
#endif

// MSVC's name for it.
#define strtok_r strtok_s

// The I/O ports (PCI configuration, the chameleon's port, the debugger's
// IN/OUT): nothing is there on a PC, so reads give all ones and writes go
// nowhere (xbox/win32/XEvox.cpp).
#ifdef __cplusplus
extern "C" {
#endif
int EvoxPortRead(unsigned short port, int size);
void EvoxPortWrite(unsigned short port, int size, unsigned long value);
// In RXDK's libxapi but not its headers (src/common/Platform.h has it for
// the Xbox build).
DWORD WINAPI XMountMURootA(DWORD dwPort, DWORD dwSlot, PCHAR pchDrive);
#ifdef __cplusplus
}
#endif
#define _inp(port) ((int)(unsigned char)EvoxPortRead((unsigned short)(port), 1))
#define _inpw(port) ((unsigned short)EvoxPortRead((unsigned short)(port), 2))
#define _inpd(port) ((unsigned long)EvoxPortRead((unsigned short)(port), 4))
#define _outp(port, value) EvoxPortWrite((unsigned short)(port), 1, (unsigned long)(value))
#define _outpw(port, value) EvoxPortWrite((unsigned short)(port), 2, (unsigned long)(value))
#define _outpd(port, value) EvoxPortWrite((unsigned short)(port), 4, (unsigned long)(value))
