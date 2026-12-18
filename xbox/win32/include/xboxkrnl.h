// The Xbox kernel's API for the Windows build (xbox/win32): what EvoX calls,
// declared as RXDK's <xboxkrnl/xboxkrnl.h> declares it (the source is written
// against that), for xbox/win32's stand-ins (XKernel.cpp, XEvox.cpp).
// Included by <xtl.h>, after the Windows headers.
#pragma once

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef LONG NTSTATUS;
#define NT_SUCCESS(status) ((NTSTATUS)(status) >= 0)
#ifndef STATUS_SUCCESS
#define STATUS_SUCCESS ((NTSTATUS)0x00000000L)
#endif
#ifndef STATUS_NO_MEMORY
#define STATUS_NO_MEMORY ((NTSTATUS)0xC0000017L)
#endif
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001L)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034L)

typedef UCHAR KIRQL, *PKIRQL;
typedef const char *PCSZ;

// ---- strings and objects ----

typedef struct _STRING
{
	USHORT Length;
	USHORT MaximumLength;
	PCHAR Buffer;
} STRING, *PSTRING, ANSI_STRING, *PANSI_STRING, OBJECT_STRING, *POBJECT_STRING;
#define RTL_CONSTANT_STRING(s) { sizeof(s) - sizeof((s)[0]), sizeof(s), (s) }

typedef struct _OBJECT_ATTRIBUTES
{
	HANDLE RootDirectory;
	PANSI_STRING ObjectName;
	ULONG Attributes;
} OBJECT_ATTRIBUTES, *POBJECT_ATTRIBUTES;
#define OBJ_CASE_INSENSITIVE 0x00000040L

typedef struct _IO_STATUS_BLOCK
{
	union
	{
		NTSTATUS Status;
		PVOID Pointer;
	};
	ULONG_PTR Information;
} IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef VOID(NTAPI *PIO_APC_ROUTINE)(PVOID ApcContext, PIO_STATUS_BLOCK IoStatusBlock, ULONG Reserved);

// NtCreateFile / NtOpenFile options.
#ifndef FILE_SYNCHRONOUS_IO_NONALERT
#define FILE_DIRECTORY_FILE 0x00000001
#define FILE_WRITE_THROUGH 0x00000002
#define FILE_SEQUENTIAL_ONLY 0x00000004
#define FILE_NO_INTERMEDIATE_BUFFERING 0x00000008
#define FILE_SYNCHRONOUS_IO_ALERT 0x00000010
#define FILE_SYNCHRONOUS_IO_NONALERT 0x00000020
#define FILE_NON_DIRECTORY_FILE 0x00000040
#endif
#ifndef FILE_OPEN
#define FILE_SUPERSEDE 0x00000000
#define FILE_OPEN 0x00000001
#define FILE_CREATE 0x00000002
#define FILE_OPEN_IF 0x00000003
#define FILE_OVERWRITE 0x00000004
#define FILE_OVERWRITE_IF 0x00000005
#endif

// ---- Io, Nt, Rtl ----

NTSTATUS WINAPI IoCreateSymbolicLink(POBJECT_STRING SymbolicLinkName, POBJECT_STRING DeviceName);
NTSTATUS WINAPI IoDeleteSymbolicLink(POBJECT_STRING SymbolicLinkName);
NTSTATUS WINAPI IoDismountVolumeByName(POBJECT_STRING DeviceName);
NTSTATUS WINAPI NtOpenSymbolicLinkObject(PHANDLE LinkHandle, POBJECT_ATTRIBUTES ObjectAttributes);
NTSTATUS WINAPI NtQuerySymbolicLinkObject(HANDLE LinkHandle, PSTRING LinkTarget, PULONG ReturnedLength);
NTSTATUS WINAPI NtClose(HANDLE Handle);
NTSTATUS WINAPI NtCreateFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                             PIO_STATUS_BLOCK IoStatusBlock, PLARGE_INTEGER AllocationSize, ULONG FileAttributes,
                             ULONG ShareAccess, ULONG CreateDisposition, ULONG CreateOptions);
NTSTATUS WINAPI NtOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                           PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions);
NTSTATUS WINAPI NtReadFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE ApcRoutine, PVOID ApcContext,
                           PIO_STATUS_BLOCK IoStatusBlock, PVOID Buffer, ULONG Length, PLARGE_INTEGER ByteOffset);
NTSTATUS WINAPI NtDeviceIoControlFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE ApcRoutine, PVOID ApcContext,
                                      PIO_STATUS_BLOCK IoStatusBlock, ULONG IoControlCode, PVOID InputBuffer,
                                      ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength);
NTSTATUS WINAPI NtSetSystemTime(PLARGE_INTEGER SystemTime, PLARGE_INTEGER PreviousTime);
NTSTATUS WINAPI NtAllocateVirtualMemory(PVOID *BaseAddress, ULONG_PTR ZeroBits, PSIZE_T RegionSize,
                                        ULONG AllocationType, ULONG Protect);
NTSTATUS WINAPI NtFreeVirtualMemory(PVOID *BaseAddress, PSIZE_T RegionSize, ULONG FreeType);
VOID WINAPI RtlInitAnsiString(PANSI_STRING DestinationString, PCSZ SourceString);

// ---- Ke, Kf ----

// The milliseconds since boot (the kernel's counter): Windows' own.
#define KeTickCount ((DWORD)GetTickCount())
VOID WINAPI KeQuerySystemTime(PLARGE_INTEGER CurrentTime);
KIRQL WINAPI KeGetCurrentIrql(void);
KIRQL WINAPI KeRaiseIrqlToDpcLevel(void);
VOID __fastcall KfLowerIrql(KIRQL NewIrql);

// ---- Mm ----

#ifndef MEM_NOZERO
#define MEM_NOZERO 0x800000   // (Xbox: don't clear the pages)
#endif

PVOID WINAPI MmAllocateContiguousMemory(SIZE_T NumberOfBytes);
VOID WINAPI MmPersistContiguousMemory(PVOID BaseAddress, SIZE_T NumberOfBytes, BOOLEAN Persist);
PVOID WINAPI MmMapIoSpace(ULONG_PTR PhysicalAddress, SIZE_T NumberOfBytes, ULONG Protect);
PVOID WINAPI MmUnmapIoSpace(PVOID BaseAddress, SIZE_T NumberOfBytes);
ULONG WINAPI MmQueryAddressProtect(PVOID VirtualAddress);
VOID WINAPI MmSetAddressProtect(PVOID BaseAddress, ULONG NumberOfBytes, ULONG NewProtect);

// ---- Hal, Av ----

typedef enum _FIRMWARE_REENTRY
{
	HalHaltRoutine,
	HalRebootRoutine,
	HalQuickRebootRoutine,
	HalKdRebootRoutine,
	HalFatalErrorRebootRoutine,
	HalMaximumRoutine
} FIRMWARE_REENTRY;
__declspec(noreturn) VOID WINAPI HalReturnToFirmware(FIRMWARE_REENTRY Routine);
VOID WINAPI HalInitiateShutdown(void);
NTSTATUS WINAPI HalReadSMBusValue(UCHAR SlaveAddress, UCHAR CommandCode, BOOLEAN ReadWordValue, PULONG DataValue);
NTSTATUS WINAPI HalWriteSMBusValue(UCHAR SlaveAddress, UCHAR CommandCode, BOOLEAN WriteWordValue, ULONG DataValue);
#define SMC_TRAY_STATE_CLOSED 0x00
#define SMC_TRAY_STATE_OPEN 0x10
#define SMC_TRAY_STATE_UNLOADING 0x20
#define SMC_TRAY_STATE_OPENING 0x30
#define SMC_TRAY_STATE_NO_MEDIA 0x40
#define SMC_TRAY_STATE_CLOSING 0x50
#define SMC_TRAY_STATE_MEDIA_DETECT 0x60
NTSTATUS WINAPI HalReadSMCTrayState(PULONG TrayState, PULONG TrayStateChangeCount);
extern STRING HalDiskModelNumber;
extern STRING HalDiskSerialNumber;
PVOID WINAPI AvGetSavedDataAddress(void);

// ---- Xbox data, Xc, Xe ----

typedef struct _XBOX_KRNL_VERSION
{
	USHORT Major;
	USHORT Minor;
	USHORT Build;
	USHORT Qfe;
} XBOX_KRNL_VERSION, *PXBOX_KRNL_VERSION;
extern XBOX_KRNL_VERSION XboxKrnlVersion;

typedef struct _XBOX_HARDWARE_INFO
{
	ULONG Flags;
	UCHAR GpuRevision;
	UCHAR McpRevision;
	UCHAR reserved[2];
} XBOX_HARDWARE_INFO;
extern XBOX_HARDWARE_INFO XboxHardwareInfo;

#define XBOX_KEY_LENGTH 16
typedef UCHAR XBOX_KEY_DATA[XBOX_KEY_LENGTH];
extern XBOX_KEY_DATA XboxHDKey;

VOID WINAPI XcHMAC(PUCHAR pbKey, ULONG dwKeyLength, PUCHAR pbInput, ULONG dwInputLength, PUCHAR pbInput2,
                   ULONG dwInputLength2, PUCHAR pbDigest);
// The running XBE's path (one element, so it reads as a pointer).
extern ANSI_STRING XeImageFileName[1];

// ---- the launch data page ----

typedef struct _LAUNCH_DATA_HEADER
{
	DWORD dwLaunchDataType;
	DWORD dwTitleId;
	CHAR szLaunchPath[520];
	DWORD dwFlags;
} LAUNCH_DATA_HEADER, *PLAUNCH_DATA_HEADER;
typedef struct _LAUNCH_DATA_PAGE
{
	LAUNCH_DATA_HEADER Header;
	UCHAR Pad[492];
	UCHAR LaunchData[3072];
} LAUNCH_DATA_PAGE, *PLAUNCH_DATA_PAGE;
extern PLAUNCH_DATA_PAGE LaunchDataPage;
#define LDT_TITLE 0
#define LDT_LAUNCH_DASHBOARD 1
#define LDT_FROM_DASHBOARD 2
#define LDT_NONE 0xFFFFFFFF

// ---- critical sections (Windows' have the same use) ----

VOID WINAPI RtlInitializeCriticalSection(RTL_CRITICAL_SECTION *CriticalSection);
VOID WINAPI RtlEnterCriticalSection(RTL_CRITICAL_SECTION *CriticalSection);
VOID WINAPI RtlLeaveCriticalSection(RTL_CRITICAL_SECTION *CriticalSection);

#ifdef __cplusplus
}
#endif
