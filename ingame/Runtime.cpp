// The few runtime pieces the in-game module needs. The original linked the
// XDK's C runtime and XAPI for these (memcpy 0x00002A60, memcmp 0x00002DA0,
// memset 0x00002E60, CreateThread 0x00004AB7, Sleep 0x00004B77, and the
// title info writer 0x00004B85; debug: memcpy 0x00006130, memcmp
// 0x00006470, memset 0x000060D0, CreateThread 0x0000C1D7, Sleep 0x0000C297,
// the title info writer 0x0000C2A5); the module runs before the title has
// started, so these talk to the kernel directly. The debug module's other
// pieces are in DebugRuntime.cpp and XNetShim.cpp.
#include "InGame.h"

extern "C" {

// (no_builtin: so the compiler doesn't turn the loops into memcpy and
// memset calls, to themselves.)
__attribute__((no_builtin)) void *EllMemcpy(void *dst, const void *src, SIZE_T size)
{
	BYTE *d = (BYTE *)dst;
	const BYTE *s = (const BYTE *)src;
	while (size--)
		*d++ = *s++;
	return dst;
}

__attribute__((no_builtin)) void *EllMemset(void *dst, int value, SIZE_T size)
{
	BYTE *d = (BYTE *)dst;
	while (size--)
		*d++ = (BYTE)value;
	return dst;
}

int EllMemcmp(const void *a, const void *b, SIZE_T size)
{
	const BYTE *x = (const BYTE *)a;
	const BYTE *y = (const BYTE *)b;
	for (; size != 0; size--, x++, y++)
	{
		if (*x != *y)
			return *x < *y ? -1 : 1;
	}
	return 0;
}

// The compiler's own calls (structure copies and clears).
void *memcpy(void *dst, const void *src, SIZE_T size)
{
	return EllMemcpy(dst, src, size);
}

void *memset(void *dst, int value, SIZE_T size)
{
	return EllMemset(dst, value, size);
}

static VOID STDCALL ThreadStartup(PKSTART_ROUTINE start, PVOID context)
{
	start(context);
	PsTerminateSystemThread(STATUS_SUCCESS);
}

// XAPI's CreateThread, as the module calls it: the title's stack size.
HANDLE EllCreateThread(PKSTART_ROUTINE start, PVOID context, BOOLEAN suspended)
{
	HANDLE thread;
	NTSTATUS status = PsCreateSystemThreadEx(&thread, 0, XBE_STACK_COMMIT, 0, nullptr, start, context,
	                                         suspended, FALSE, ThreadStartup);
	return NT_SUCCESS(status) ? thread : nullptr;
}

void EllSleep(DWORD milliseconds)
{
	LARGE_INTEGER interval;
	interval.QuadPart = -10000LL * milliseconds;
	KeDelayExecutionThread(KernelMode, FALSE, &interval);
}

// XAPI's title info writer, as the module calls it: one path, no D: drive.
void EllWriteTitleInfo(const char *path, DWORD launchDataType, DWORD titleId, const BYTE *launchData)
{
	if (LaunchDataPage == nullptr)
		LaunchDataPage = (PLAUNCH_DATA_PAGE)MmAllocateContiguousMemory(0x1000);
	PLAUNCH_DATA_PAGE page = LaunchDataPage;
	if (page == nullptr)
		return;
	MmPersistContiguousMemory(page, 0x1000, TRUE);
	EllMemset(page, 0, 0x1000);
	page->Header.dwLaunchDataType = launchDataType;
	page->Header.dwTitleId = titleId;
	if (launchDataType != LDT_NONE)
		EllMemcpy(page->LaunchData, launchData, sizeof(page->LaunchData));
	SIZE_T i = 0;
	for (; i < sizeof(page->Header.szLaunchPath) - 1 && path[i] != '\0'; i++)
		page->Header.szLaunchPath[i] = path[i];
	page->Header.szLaunchPath[i] = '\0';
}

}
