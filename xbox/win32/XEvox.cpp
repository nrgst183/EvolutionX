// The kernel and XAPI functions EvoX calls that the rest of xbox/win32
// doesn't have: the launch data page, IRQLs, the hardware (the flash chip,
// I/O ports, the IDE and DVD drives), which a PC doesn't have, and a few
// disk queries.
// (Windows' file functions here take PC paths.)
#define EVOX_NO_FILEMAP
#include <xtl.h>

#include <string.h>

#include "EvoxWin.h"

extern "C" {

// ---- the launch data page (made by the first launch, src/app/Launch.cpp) ----

PLAUNCH_DATA_PAGE LaunchDataPage;

PVOID WINAPI MmAllocateContiguousMemory(SIZE_T NumberOfBytes)
{
	return VirtualAlloc(NULL, NumberOfBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
}

VOID WINAPI MmPersistContiguousMemory(PVOID, SIZE_T, BOOLEAN)
{
}

// ---- IRQLs: the dash raises it to keep other threads off; nothing to do ----

static KIRQL s_irql;

KIRQL WINAPI KeGetCurrentIrql(void)
{
	return s_irql;
}

KIRQL WINAPI KeRaiseIrqlToDpcLevel(void)
{
	KIRQL old = s_irql;
	s_irql = 2;     // DISPATCH_LEVEL
	return old;
}

VOID __fastcall KfLowerIrql(KIRQL NewIrql)
{
	s_irql = NewIrql;
}

// ---- physical memory: the flash chip (the BIOS) and the debugger's peeks ----

// There's nothing behind it on a PC: the mapping is memory of its own, read
// as erased flash (all ones), and a page longer (the debugger's dumps read
// whole lines past the end).
PVOID WINAPI MmMapIoSpace(ULONG_PTR PhysicalAddress, SIZE_T NumberOfBytes, ULONG)
{
	SIZE_T size = NumberOfBytes + 0x1000;
	void *memory = VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (memory != NULL)
		memset(memory, 0xFF, size);
	EvoxLog("MmMapIoSpace(%08lX, %lX): no hardware, all ones", (unsigned long)PhysicalAddress,
	        (unsigned long)NumberOfBytes);
	return memory;
}

PVOID WINAPI MmUnmapIoSpace(PVOID BaseAddress, SIZE_T)
{
	if (BaseAddress != NULL)
		VirtualFree(BaseAddress, 0, MEM_RELEASE);
	return NULL;
}

// ---- I/O ports (src/common/PlatformWin32.h): nothing answers ----

int EvoxPortRead(unsigned short, int size)
{
	return size == 1 ? 0xFF : size == 2 ? 0xFFFF : (int)0xFFFFFFFF;
}

void EvoxPortWrite(unsigned short, int, unsigned long)
{
}

// ---- devices: the IDE and DVD drives' controls fail (no such device) ----

NTSTATUS WINAPI NtDeviceIoControlFile(HANDLE, HANDLE, PIO_APC_ROUTINE, PVOID, PIO_STATUS_BLOCK IoStatusBlock,
                                      ULONG, PVOID, ULONG, PVOID, ULONG)
{
	const NTSTATUS status = (NTSTATUS)0xC0000010L;   // STATUS_INVALID_DEVICE_REQUEST
	if (IoStatusBlock != NULL)
	{
		IoStatusBlock->Status = status;
		IoStatusBlock->Information = 0;
	}
	return status;
}

NTSTATUS WINAPI IoDismountVolumeByName(POBJECT_STRING)
{
	return STATUS_SUCCESS;
}

// ---- disks: as a FATX partition's (16 KB clusters, 512-byte sectors) ----

DWORD WINAPI XGetDiskSectorSizeA(LPCSTR)
{
	return 512;
}

DWORD WINAPI XGetDiskClusterSizeA(LPCSTR)
{
	return 0x4000;
}

// Checks a partition before a format (the FTP server's and the scripts'
// format commands): there are none to format here.
NTSTATUS XapiValidateDiskPartitionEx(POBJECT_STRING, ULONG)
{
	return STATUS_UNSUCCESSFUL;
}

}   // extern "C"
