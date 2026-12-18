// The in-game module (evox.ell): what EvoX runs inside every title it
// launches. The dashboard writes it out and patches the kernel so the
// loader (src/app/InGameModule.cpp) loads it in place of the title's entry
// point; it then:
//
//   - forces the video standard and game region the dashboard chose, by
//     hooking the title's ExQueryNonVolatileSetting and AvSendTVEncoderOption
//   - with in-game reset on, hooks the title's gamepad code (XPP's packet
//     copy): swaps the thumbsticks and their presses if asked, runs the
//     trainer each frame, and on the button combo goes back to the dashboard
//   - loads the title's trainer from evox.etf
//   - calls the title's own entry point.
//
// Built on its own (rxdk/EvoX-Xbox.vcxproj, EvoXInGameModule), linked at 0 with relocations and
// kernel imports by ordinal, as the loader expects; no C runtime.
//
// Addresses in the comments are offsets in the module's code (where the
// loader puts the code is decided at run time). This file and InGame.cpp
// are the normal module (ell_normal, TSR_Type 1). Built with ELL_DEBUG they
// are also the debug module (ell_debug, TSR_Type 2), which has its own copy
// of all of the above (its offsets are given as "debug: ...") and adds the
// RemoteX debugger (Debugger.cpp) on XNet.
#pragma once

#include <xboxkrnl/xboxkrnl.h>

#ifdef __cplusplus
extern "C" {
#endif

// The loader's page, as the dashboard fills it (0x80000010; see
// EllLoader in src/app/InGameModule.cpp).
#define LOADER_ADDRESS 0x80000010
#define LOADER_COPY_SIZE 0x800

#pragma pack(push, 1)
struct LaunchParams
{
	BYTE flags;                 // +0x00 LAUNCH_FLAG_*
	BYTE buttonsDigital;        // +0x01 the reset combo's digital buttons (XINPUT_GAMEPAD_*)
	WORD buttonsAnalog;         // +0x02 its analog buttons: A, B, X, Y, black, white, L, R
	char imageFileName[0x80];   // +0x04 the dashboard, to go back to
	BYTE videoMode;             // +0x84 VIDEO_*
	BYTE igr;                   // +0x85 in-game reset on
};
#pragma pack(pop)

#define LAUNCH_FLAG_SWAP_STICKS        0x01
#define LAUNCH_FLAG_SWAP_STICK_PRESSES 0x02

// LaunchParams::videoMode
#define VIDEO_DEFAULT 0     // as the Xbox is set
#define VIDEO_GAME    1     // the title's own region
#define VIDEO_NTSC_M  2     // North America
#define VIDEO_NTSC_J  3     // Japan
#define VIDEO_PAL     4     // Europe

// The XBE header the title was loaded with.
#define XBE_HEADER 0x00010000
#define XBE_CERTIFICATE     (*(BYTE **)(XBE_HEADER + 0x118))
#define XBE_SECTION_COUNT   (*(DWORD *)(XBE_HEADER + 0x11C))
#define XBE_SECTIONS        (*(BYTE **)(XBE_HEADER + 0x120))
#define XBE_ENTRY_POINT     (XBE_HEADER + 0x128)
#define XBE_STACK_COMMIT    (*(DWORD *)(XBE_HEADER + 0x130))
#define XBE_KERNEL_THUNKS   (*(DWORD **)(XBE_HEADER + 0x158))

// Trainer: a .etm file's code, as the dashboard writes it to evox.etf
// (see src/ui/Menus.h).
#define TRAINER_INIT      0x16  // offset of its start-up code
#define TRAINER_DBGPRINT  0x1A  // filled in with DbgPrint
#define TRAINER_FRAME     0x1E  // offset of its per-frame code, or 0

// A kernel function's entry in the module's import table: the kernel's own
// address, once the loader has linked it. (RXDK declares the kernel's
// functions as plain externals, reached through stubs in libkernel.lib, so
// a function's address is its stub's.)
#define KERNEL_IMPORT(name, decorated) \
	extern void *const KernelImport_##name __asm__("__imp__" #name decorated)
KERNEL_IMPORT(DbgPrint, "");
KERNEL_IMPORT(ExQueryNonVolatileSetting, "@20");
KERNEL_IMPORT(AvSendTVEncoderOption, "@16");
#ifdef ELL_DEBUG
KERNEL_IMPORT(NtAllocateVirtualMemory, "@20");
KERNEL_IMPORT(NtFreeVirtualMemory, "@12");
KERNEL_IMPORT(MmAllocateContiguousMemoryEx, "@20");
KERNEL_IMPORT(MmAllocateContiguousMemory, "@4");
KERNEL_IMPORT(MmFreeContiguousMemory, "@4");
KERNEL_IMPORT(PhyGetLinkState, "@4");
KERNEL_IMPORT(PhyInitialize, "@8");
#endif

// What the module keeps (InGame.cpp).
extern BYTE g_loaderCopy[LOADER_COPY_SIZE];
extern struct LaunchParams *g_params;
extern ULONG g_gameRegion;
extern volatile LONG g_resetting;
extern void *g_trainerFrame;

// The module's few runtime pieces (Runtime.cpp), in place of the C runtime
// and XAPI the original linked.
void *EllMemcpy(void *dst, const void *src, SIZE_T size);
void *EllMemset(void *dst, int value, SIZE_T size);
int EllMemcmp(const void *a, const void *b, SIZE_T size);
HANDLE EllCreateThread(PKSTART_ROUTINE start, PVOID context, BOOLEAN suspended);
void EllSleep(DWORD milliseconds);
void EllWriteTitleInfo(const char *path, DWORD launchDataType, DWORD titleId, const BYTE *launchData);

#ifdef ELL_DEBUG
// The RemoteX debugger (Debugger.cpp).
void BeforeXbeDebug();
void AfterXbeDebug();
NTSTATUS STDCALL AllocateVirtualMemoryHook(PVOID *base, ULONG_PTR zeroBits, PSIZE_T size, ULONG type, ULONG protect);
NTSTATUS STDCALL FreeVirtualMemoryHook(PVOID *base, PSIZE_T size, ULONG type);
PVOID STDCALL AllocateContiguousMemoryExHook(SIZE_T size, ULONG_PTR lowest, ULONG_PTR highest, ULONG_PTR alignment, ULONG protect);
PVOID STDCALL AllocateContiguousMemoryHook(SIZE_T size);
VOID STDCALL FreeContiguousMemoryHook(PVOID base);
DWORD STDCALL PhyGetLinkStateHook(BOOLEAN update);
NTSTATUS STDCALL PhyInitializeHook(BOOLEAN forceReset, PVOID param);

// The debugger's runtime pieces (DebugRuntime.cpp), in place of the C
// runtime and XAPI functions the original linked.
SIZE_T EllStrlen(const char *s);
char *EllStrcpy(char *dst, const char *src);
int EllStricmp(const char *a, const char *b);
ULONG EllStrToUl(const char *s, int base);
double EllAtof(const char *s);
int EllVsnprintf(char *buffer, SIZE_T size, const char *format, __builtin_va_list args);
int EllSnprintf(char *buffer, SIZE_T size, const char *format, ...);
BOOLEAN EllIsBadReadPtr(const void *p, SIZE_T size);
HANDLE EllFileOpen(const char *path, BOOLEAN write);
BOOLEAN EllFileRead(HANDLE file, DWORD offset, void *buffer, ULONG size);
BOOLEAN EllFileWrite(HANDLE file, DWORD offset, const void *buffer, ULONG size);
#endif

#ifdef __cplusplus
}
#endif
