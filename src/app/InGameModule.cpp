// Installing the in-game module (see InGameModule.h).
//
// evox.ell, as EvoX carries it (0x00095D68 for TSR_Type 1, 0x0009D0E8 for
// TSR_Type 2, back to back up to 0x000CE9E8; build/assets/ell_*.bin):
//
//   +0x00 DWORD code size        0x6C80 / 0x302E0
//   +0x04 DWORD relocation size  0x6EC / 0x1610
//   +0x08 DWORD entry point      0x1960 / 0x2610 (offset in the code)
//   +0x0C DWORD import table     0 (offset in the code)
//   +0x10 the code, linked at address 0
//   then  the relocations: one DWORD per fixup, the offset in the code of a
//         DWORD to add the load address to
//
// The import table is a zero-terminated list of 0x80000000 | ordinal,
// replaced by the kernel's exports. In the file the code and relocations are
// each encrypted with EllEncrypt (the key restarts for each); the loader
// decrypts them.
//
// The loader (0x00596473-0x00596915, copied to 0x80000010; its own
// addresses below; build/assets/ell_loader.bin):
//
//   0x80000010 the hook's address (0x8000014C): what the patched kernel calls
//   0x80000014 the loader's size, 0x4A2
//   0x80000018 g_tsrLaunchFlags, then g_tsrParams (0x85 bytes)
//   0x8000009E the kernel's MmSetAddressProtect, LaunchDataPage,
//              NtAllocateVirtualMemory, NtFreeVirtualMemory, NtOpenFile,
//              NtReadFile, NtClose, DbgPrint (filled in by InstallInGameModule)
//   0x800000BE (8 bytes, unused)
//   0x800000C6 OBJECT_STRING, 0x800000CE "\Device\Harddisk0\Partition1\tdata\evox\evox.ell"
//   0x800000FF OBJECT_ATTRIBUTES, 0x8000010B the file's handle, 0x8000010F IO_STATUS_BLOCK
//   0x8000011F the module's header (read from the file), 0x8000012F the code's
//              address, 0x80000133 the relocations' address, 0x80000137 a size
//   0x8000013B "ELL Loader :-)\n\r"
//   0x8000014C the hook: prints that; if the title's id (certificate +8) is
//              EvoX's (0x586F7645) puts back the kernel's call [0x00010128]
//              (at its return address - 4) and jumps to the XBE's entry;
//              otherwise loads the module and jumps to its entry point, on the
//              kernel's stack frame, so the module stands in for the XBE's
//              entry point
//   0x800001A8 the file offset for the reads (LARGE_INTEGER), 0x800001B0 a size
//   0x800001B4 reads (eax offset, ecx size, edi buffer) from the file
//   0x800001D8 loads it: NtOpenFile, reads the header, NtAllocateVirtualMemory
//              (MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN, PAGE_EXECUTE_READWRITE)
//              for the code and the relocations, reads and decrypts them,
//              applies the relocations, frees them, closes the file, links the
//              imports (no error checks; the hook runs the module regardless)
//   0x800002F5 decrypts (esi data, ecx size)
//   0x80000316 links an import table to the kernel's exports (0x80010000), by
//              ordinal, with the kernel's PE headers (0x800003...: the usual
//              image-header, directory and section lookups)
//
// The loader's functions where they are in the XBE (the `text` section; an
// XBE address + 0x7FA09B9D is the address it runs at):
//   0x005965AF the hook (0x8000014C)
//   0x00596617 the file read (0x800001B4)
//   0x0059663B the load (0x800001D8)
//   0x00596758 the decryption (0x800002F5)
//   0x00596779 the import linking (0x80000316)
//   0x005967D6, 0x00596814, 0x00596853, 0x005968AF, 0x005968DA its PE header
//              helpers (0x80000373, 0x800003B1, 0x800003F0, 0x8000044C,
//              0x80000477)
// They only ever run from the copy, so they are embedded as they are
// (ell_loader.bin), not rewritten.
//
// The module copies 0x800 bytes from 0x80000010 to its own memory at its
// start, reads the launch flags and parameters there, and copies them back
// when the title's entry point returns.
#include "app/InGameModule.h"
#include "app/Assets.h"
#include "app/Globals.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

BYTE g_tsrLaunchFlags;

namespace
{

struct EllHeader
{
	DWORD codeSize;
	DWORD relocationSize;
	DWORD entry;
	DWORD imports;
};

// The start of the loader once it's at 0x80000010 (the rest is its code and
// its data, above).
#pragma pack(push, 1)
struct EllLoader
{
	DWORD hook;                 // +0x00 0x8000014C
	DWORD size;                 // +0x04 0x4A2
	BYTE launchFlags;           // +0x08 (0x0059647B)
	TsrParams params;           // +0x09 (0x0059647C)
	DWORD kernel[8];            // +0x8E (0x00596501)
};
#pragma pack(pop)
EVOX_LAYOUT(offsetof(EllLoader, params) == 0x09, "loader layout");
EVOX_LAYOUT(offsetof(EllLoader, kernel) == 0x8E, "loader layout");

}

// The kernel's image, and the loader's place: the first page of the kernel's
// address space, unused, and left alone by title launches.
#define KERNEL_BASE ((BYTE *)0x80010000)
#define KERNEL_SEARCH_SIZE 0x25F00
#define LOADER_PAGE ((BYTE *)0x80000000)
#define LOADER ((EllLoader *)0x80000010)

// 0x000CE9E8: the kernel's call to the XBE's entry point,
// call dword ptr [0x00010128] (the entry point field of the XBE header).
static const BYTE g_entryCall[6] = {0xFF, 0x15, 0x28, 0x01, 0x01, 0x00};

static inline DWORD RotateLeft(DWORD value, int bits)
{
	return (value << bits) | (value >> (32 - bits));
}

static inline DWORD RotateRight(DWORD value, int bits)
{
	return (value >> bits) | (value << (32 - bits));
}

// 0x00023AF0: the loader's decryption (0x800002F5) undoes it.
static void EllEncrypt(BYTE *data, int size)
{
	DWORD key1 = 0x45766F58;    // "XovE"
	DWORD key2 = 0x446F6321;    // "!coD"
	for (int i = 0; i < size; i++)
	{
		data[i] = (BYTE)((data[i] ^ key1) + key2);
		key2 = RotateLeft(key2, 8);
		key1 = RotateRight(key1, 8) + key2;
	}
}

// 0x00023B70: the code, then the relocations.
static void EllEncryptModule(EllHeader *module)
{
	BYTE *code = (BYTE *)(module + 1);
	EllEncrypt(code, module->codeSize);
	EllEncrypt(code + module->codeSize, module->relocationSize);
}

// The address of a kernel export, by ordinal.
// (This build: the original stored the values of its own kernel thunks
// (0x00596420). Here a kernel function's address is an import stub inside
// this XBE, gone once the title is loaded, so the loader gets the kernel's
// addresses from its export table instead, as the loader itself does.)
static DWORD KernelExport(DWORD ordinal)
{
	const BYTE *ntHeaders = KERNEL_BASE + *(const DWORD *)(KERNEL_BASE + 0x3C);
	// IMAGE_EXPORT_DIRECTORY: [4] Base, [5] NumberOfFunctions, [7] AddressOfFunctions.
	const DWORD *exports = (const DWORD *)(KERNEL_BASE + *(const DWORD *)(ntHeaders + 0x78));
	DWORD index = ordinal - exports[4];
	if (index >= exports[5])
		return 0;
	DWORD address = ((const DWORD *)(KERNEL_BASE + exports[7]))[index];
	return address != 0 ? (DWORD)KERNEL_BASE + address : 0;
}

// 0x00596420: the kernel functions the loader calls (and LaunchDataPage, the
// address of the kernel's variable), in its order.
static void FillLoaderImports(EllLoader *loader)
{
	static const WORD ordinals[8] = {
		182,    // MmSetAddressProtect
		164,    // LaunchDataPage
		184,    // NtAllocateVirtualMemory
		199,    // NtFreeVirtualMemory
		202,    // NtOpenFile
		219,    // NtReadFile
		187,    // NtClose
		8,      // DbgPrint
	};
	for (int i = 0; i < 8; i++)
		loader->kernel[i] = KernelExport(ordinals[i]);
}

static bool WriteEll(const void *data, DWORD size)
{
	FILE *file = fopen("E:\\TDATA\\EVOX\\evox.ell", "wb");
	if (file == NULL)
		return false;
	bool written = fwrite(data, 1, size, file) == size;
	fclose(file);
	return written;
}

// The second half of 0x00023BA0: writes evox.ell.
static bool WriteModule()
{
	CreateDirectoryA("E:\\TDATA\\EvoX", NULL);
	// A module of one's own, used as it is (already encrypted).
	FILE *debug = fopen("e:\\debug.ell", "rb");
	if (debug != NULL)
	{
		fseek(debug, 0, SEEK_END);
		DWORD size = ftell(debug);
		fseek(debug, 0, SEEK_SET);
		BYTE *data = new BYTE[size];
		fread(data, 1, size, debug);
		fclose(debug);
		bool written = WriteEll(data, size);
		delete[] data;
		return written;
	}

	const EllHeader *module;
	if (g_tsrType == 1)
		module = (const EllHeader *)GetEllNormal();
	else if (g_tsrType == 2)
		module = (const EllHeader *)GetEllDebug();
	else
		return false;   // (Fix: the original wrote an uninitialized buffer and size.)
	if (module == NULL)
		return false;
	DWORD size = sizeof(EllHeader) + module->codeSize + module->relocationSize;
	EllHeader *copy = (EllHeader *)new BYTE[size];
	memcpy(copy, module, size);
	EllEncryptModule(copy);
	bool written = WriteEll(copy, size);
	delete[] (BYTE *)copy;
	return written;
}

// 0x00023BA0
void InstallInGameModule()
{
#ifdef EVOX_WIN32
	return;     // (No Xbox kernel to put it in: the Windows build launches nothing.)
#endif
	// Find the kernel's call to the XBE's entry point. (Not found: already
	// patched, or an unknown kernel; nothing is installed.)
	BYTE *call = NULL;
	for (DWORD i = 0; i < KERNEL_SEARCH_SIZE; i++)
	{
		if (memcmp(KERNEL_BASE + i, g_entryCall, sizeof(g_entryCall)) == 0)
		{
			call = KERNEL_BASE + i;
			break;
		}
	}
	if (call == NULL)
		return;
	const EllLoader *loader = (const EllLoader *)GetEllLoader();
	if (loader == NULL)
		return;

	// (Fix: the original patched the kernel and copied the loader first, and
	// wrote evox.ell last without checking it. The loader checks nothing
	// either, so with no evox.ell (it couldn't be written, or TSR_Type was
	// unknown) the title crashed at its start. Here nothing is patched unless
	// the file was written.)
	if (!WriteModule())
		return;

	// The loader, with the parameters for the module.
	MmSetAddressProtect(LOADER_PAGE, 0x1000, PAGE_EXECUTE_READWRITE);
	memset(LOADER_PAGE, 0, 0x400);  // Quirk: the loader goes on to 0x800004B2.
	memcpy(LOADER, loader, loader->size);
	// (In the original these live inside the loader, at 0x0059647B; here
	// they're copied in.)
	LOADER->launchFlags = g_tsrLaunchFlags;
	memcpy(&LOADER->params, &g_tsrParams, sizeof(TsrParams));
	FillLoaderImports(LOADER);

	// Point the kernel's call at the loader's hook: call dword ptr [0x80000010].
	ULONG protect = MmQueryAddressProtect(call);
	MmSetAddressProtect(call, 0x28, PAGE_READWRITE);
	*(DWORD *)(call + 2) = (DWORD)&LOADER->hook;
	MmSetAddressProtect(call, 0x28, protect);
}
