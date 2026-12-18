// What RXDK's libxnet.lib needs from outside the kernel, for the debug
// module (which links it freestanding, like the original linked the XDK's
// XNet): a few XAPI functions, RXDK's DPC helper and a few C runtime ones.
// Each is written here on the kernel; nothing else of XAPI or the C runtime
// comes in. (llvm-nm libxnet.lib lists them as its undefined symbols that
// libkernel.lib doesn't define.)
#include "InGame.h"

extern "C" {

#define INFINITE 0xFFFFFFFF
#define WAIT_FAILED 0xFFFFFFFF

// Only the debugger's threads use XNet, one at a time, so one value does
// for every thread (XAPI keeps it per thread).
static DWORD g_lastError;

DWORD STDCALL GetLastError()
{
	return g_lastError;
}

VOID STDCALL SetLastError(DWORD error)
{
	g_lastError = error;
}

VOID STDCALL Sleep(DWORD milliseconds)
{
	EllSleep(milliseconds);
}

HANDLE STDCALL CreateEventA(PVOID attributes, BOOL manualReset, BOOL initialState, const char *name)
{
	(void)attributes;
	(void)name;     // XNet's events are unnamed
	HANDLE event;
	NTSTATUS status = NtCreateEvent(&event, nullptr, manualReset ? NotificationEvent : SynchronizationEvent,
	                                (BOOLEAN)initialState);
	if (!NT_SUCCESS(status))
	{
		g_lastError = RtlNtStatusToDosError(status);
		return nullptr;
	}
	return event;
}

BOOL STDCALL SetEvent(HANDLE event)
{
	return NT_SUCCESS(NtSetEvent(event, nullptr));
}

BOOL STDCALL ResetEvent(HANDLE event)
{
	return NT_SUCCESS(NtClearEvent(event));
}

BOOL STDCALL CloseHandle(HANDLE handle)
{
	return NT_SUCCESS(NtClose(handle));
}

static PLARGE_INTEGER Timeout(LARGE_INTEGER *timeout, DWORD milliseconds)
{
	if (milliseconds == INFINITE)
		return nullptr;
	timeout->QuadPart = -10000LL * milliseconds;
	return timeout;
}

// WAIT_OBJECT_0 + n, WAIT_TIMEOUT and WAIT_IO_COMPLETION are the kernel's
// own status values.
static DWORD WaitResult(NTSTATUS status)
{
	if (!NT_SUCCESS(status))
	{
		g_lastError = RtlNtStatusToDosError(status);
		return WAIT_FAILED;
	}
	return (DWORD)status;
}

DWORD STDCALL WaitForSingleObject(HANDLE handle, DWORD milliseconds)
{
	LARGE_INTEGER timeout;
	return WaitResult(NtWaitForSingleObjectEx(handle, UserMode, FALSE, Timeout(&timeout, milliseconds)));
}

DWORD STDCALL WaitForMultipleObjectsEx(DWORD count, const HANDLE *handles, BOOL waitAll, DWORD milliseconds, BOOL alertable)
{
	LARGE_INTEGER timeout;
	return WaitResult(NtWaitForMultipleObjectsEx(count, handles, waitAll ? WaitAll : WaitAny, UserMode,
	                                             (BOOLEAN)alertable, Timeout(&timeout, milliseconds)));
}

// XNet only asks for the free space as more randomness for its keys.
BOOL STDCALL GetDiskFreeSpaceExA(const char *path, PULARGE_INTEGER available, PULARGE_INTEGER total, PULARGE_INTEGER free)
{
	(void)path;
	(void)available;
	(void)total;
	(void)free;
	return FALSE;
}

// RXDK's: runs a DPC routine with the FPU state saved around it.
VOID STDCALL RxdkRunDpcFpuSafe(PKDEFERRED_ROUTINE routine, PKDPC dpc, PVOID context, PVOID argument1, PVOID argument2)
{
	KFLOATING_SAVE save;
	NTSTATUS status = KeSaveFloatingPointState(&save);
	routine(dpc, context, argument1, argument2);
	if (NT_SUCCESS(status))
		KeRestoreFloatingPointState(&save);
}

int memcmp(const void *a, const void *b, SIZE_T size)
{
	return EllMemcmp(a, b, size);
}

SIZE_T strlen(const char *s)
{
	return EllStrlen(s);
}

int strncasecmp(const char *a, const char *b, SIZE_T size)
{
	for (; size != 0; size--, a++, b++)
	{
		int x = (BYTE)*a, y = (BYTE)*b;
		if (x >= 'A' && x <= 'Z')
			x += 'a' - 'A';
		if (y >= 'A' && y <= 'Z')
			y += 'a' - 'A';
		if (x != y)
			return x - y;
		if (x == 0)
			break;
	}
	return 0;
}

// The compiler's signed 64-bit division (MSVC's helper: both operands on
// the stack, the callee pops them, the quotient in edx:eax), by shift and
// subtract.
static unsigned long long DivideUnsigned(unsigned long long n, unsigned long long d)
{
	if (d == 0)
		return 0;
	unsigned long long q = 0, r = 0;
	for (int i = 63; i >= 0; i--)
	{
		r = (r << 1) | ((n >> i) & 1);
		if (r >= d)
		{
			r -= d;
			q |= 1ULL << i;
		}
	}
	return q;
}

long long CDECL EllDivide64(long long a, long long b)
{
	bool negative = (a < 0) != (b < 0);
	unsigned long long q = DivideUnsigned(a < 0 ? 0 - (unsigned long long)a : (unsigned long long)a,
	                                      b < 0 ? 0 - (unsigned long long)b : (unsigned long long)b);
	return negative ? (long long)(0 - q) : (long long)q;
}

__attribute__((naked)) void _alldiv()
{
	__asm__ volatile(
		".intel_syntax noprefix\n"
		"push dword ptr [esp + 16]\n"
		"push dword ptr [esp + 16]\n"
		"push dword ptr [esp + 16]\n"
		"push dword ptr [esp + 16]\n"
		"call _EllDivide64\n"
		"add esp, 16\n"
		"ret 16\n"
		".att_syntax\n");
}

}
