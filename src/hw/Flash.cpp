#include "hw/Flash.h"
#include "app/Main.h"
#include "app/State.h"
#include "common/Fields.h"
#include "common/IniFile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

volatile bool g_flashing;
volatile DWORD g_flashProgress;
DWORD g_flashSize = 1;
volatile int g_flashCommand;
char g_flashFile[0x100];
wchar_t g_flashTypeText[0x80];

static HANDLE g_flashThread;            // 0x0057F5CC
static volatile BYTE *g_flashBase;      // 0x0047BF40 the chip, mapped at 0xFF000000 (1 MB)
static DWORD g_flashAddress1;           // 0x0047C118 the command addresses: 0x5555/0x2AAA,
static DWORD g_flashAddress2;           // 0x0047C398 or 0xAAAA/0x5555
static bool g_flashKnown;               // 0x0047C166
static WORD g_flashListedId;            // 0x0047C164
static WORD g_flashId;                  // 0x0057F5D4 manufacturer << 8 | device
static BYTE g_eraseCommand1 = 0x80;     // 0x00095B18
static BYTE g_eraseCommand2 = 0x30;     // 0x00095B19 (sector erase)
static BYTE g_programCommand = 0xA0;    // 0x00095B1A
static BYTE g_flashImage[0x100000];     // 0x0047D260
static DWORD g_flashImageSize;          // 0x0047C160

#ifndef EVOX_WIN32
static inline unsigned __int64 ReadMsr(DWORD msr)
{
	DWORD low, high;
	__asm__ volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));
	return ((unsigned __int64)high << 32) | low;
}

static inline void WriteMsr(DWORD msr, unsigned __int64 value)
{
	__asm__ volatile("wrmsr" : : "c"(msr), "a"((DWORD)value), "d"((DWORD)(value >> 32)));
}

// Interrupts off around a flash command sequence.
#define DISABLE_INTERRUPTS(flags) __asm__ volatile("pushf; pop %0; cli" : "=r"(flags))
#define RESTORE_INTERRUPTS(flags) __asm__ volatile("push %0; popf" : : "r"(flags))
#else
// (The Windows build has no flash chip, and no MTRRs or interrupts to touch.)
#define DISABLE_INTERRUPTS(flags) ((flags) = 0)
#define RESTORE_INTERRUPTS(flags) ((void)(flags))
#endif

// 0x005958B2
void FlashSetCaching(bool cached)
{
#ifdef EVOX_WIN32
	(void)cached;
#else
	DWORD cr0, cr3, cr4;
	__asm__ volatile("movl %%cr4, %0" : "=r"(cr4));
	__asm__ volatile("movl %%cr0, %0" : "=r"(cr0));
	// Caches off and flushed while the MTRRs change.
	__asm__ volatile("movl %0, %%cr0" : : "r"(cr0 | 0x60000000));
	__asm__ volatile("wbinvd" ::: "memory");
	__asm__ volatile("movl %%cr3, %0; movl %0, %%cr3" : "=r"(cr3) : : "memory");
	unsigned __int64 defaultType = ReadMsr(0x2FF);
	WriteMsr(0x2FF, 0);
	for (DWORD msr = 0x200; msr < 0x20F; msr += 2)
	{
		// A variable range at 0xFFF00000 or above with a type set.
		unsigned __int64 base = ReadMsr(msr);
		if (((base >> 12) & 0xFFFFFF) >= 0xFFF00 && (BYTE)base != 0)
		{
			unsigned __int64 mask = ReadMsr(msr + 1);
			if (cached)
				mask |= 0x800;
			else
				mask &= ~(unsigned __int64)0x800;
			WriteMsr(msr + 1, mask);
		}
	}
	__asm__ volatile("wbinvd" ::: "memory");
	__asm__ volatile("movl %%cr3, %0; movl %0, %%cr3" : "=r"(cr3) : : "memory");
	WriteMsr(0x2FF, defaultType);
	__asm__ volatile("movl %0, %%cr0" : : "r"(cr0));
	__asm__ volatile("movl %0, %%cr4" : : "r"(cr4));
#endif
}

// The JEDEC command prefix: AA to the first address, 55 to the second.
static void Unlock(volatile BYTE *chip)
{
	chip[g_flashAddress1] = 0xAA;
	chip[g_flashAddress2] = 0x55;
}

// 0x00021070
void ReadFlashIds(DWORD manufacturer, DWORD device)
{
	g_flashBase = (volatile BYTE *)MmMapIoSpace(0xFF000000, 0x100000, PAGE_READWRITE | PAGE_NOCACHE);
	FlashSetCaching(false);
	Sleep(300);
	Unlock(g_flashBase);
	g_flashBase[g_flashAddress1] = 0x90;    // id mode
	Sleep(20);
	g_flashChipId[0] = g_flashBase[manufacturer];
	g_flashChipId[1] = g_flashBase[device];
	Unlock(g_flashBase);
	g_flashBase[g_flashAddress1] = 0xF0;    // back to reading
	MmUnmapIoSpace((PVOID)g_flashBase, 0x100000);
	FlashSetCaching(true);
	g_flashId = (WORD)(g_flashChipId[0] << 8 | g_flashChipId[1]);
}

// 0x00021150
bool IdentifyFlash()
{
	g_flashKnown = false;
	// try {
	g_ini->Lock();
	wcscpy(g_flashTypeText, L"!! Unknown Flash Type !!");
	for (char *value = g_ini->GetValue("BIOS", "Flash"); value != NULL; value = g_ini->GetNextValue())
	{
		ParseFields(value);
		if (g_fields[0][1] != 'x')
			continue;
		g_flashListedId = (WORD)strtoul(g_fields[0] + 2, NULL, 16);
		if (g_flashListedId != g_flashId || g_fieldCount < 2)
			continue;
		swprintf(g_flashTypeText, 0x80, L"Flash Type %hs", g_fields[1]);
		// Quirk: a line with only an id and a name sets the text and goes on
		// looking.
		if (g_fieldCount < 3)
			continue;
		g_flashSize = strtoul(g_fields[2] + 2, NULL, 16);
		g_flashKnown = true;
		if (g_fieldCount == 6)
		{
			g_eraseCommand1 = (BYTE)strtoul(g_fields[3] + 2, NULL, 16);
			g_eraseCommand2 = (BYTE)strtoul(g_fields[4] + 2, NULL, 16);
			g_programCommand = (BYTE)strtoul(g_fields[5] + 2, NULL, 16);
		}
		else
		{
			g_eraseCommand1 = 0x80;
			g_eraseCommand2 = 0x30;
			g_programCommand = 0xA0;
		}
		break;
	}
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
	return g_flashKnown;
}

// Command 1: which chip, and the image (mirrored to fill a bigger chip).
static void PrepareFlash()
{
	g_flashKnown = false;
	g_flashSize = 1;
	g_flashAddress1 = 0x5555;
	g_flashAddress2 = 0x2AAA;
	ReadFlashIds(0, 1);
	WORD before = g_flashId;
	if (!IdentifyFlash())
	{
		// Chips addressed in 16-bit words.
		g_flashAddress1 = 0xAAAA;
		g_flashAddress2 = 0x5555;
		ReadFlashIds(0, 2);
		IdentifyFlash();
	}
	if (!g_flashKnown && g_flashId == before)
	{
		// The ids didn't change: the chip ignored the commands.
		wcscpy(g_flashText1, L"!! Flash Not Writeable !!");
		g_flashKnown = false;
		g_flashSize = 1;
		g_flashCommand = -1;
		return;
	}
	wcscpy(g_flashText1, g_flashTypeText);
	if (!g_flashKnown)
	{
		g_flashCommand = -1;
		return;
	}
	FILE *file = fopen(g_flashFile, "rb");
	if (file == NULL)
	{
		wcscpy(g_flashText2, L"Error reading bios file");
		g_flashCommand = -1;
		return;
	}
	g_flashImageSize = fread(g_flashImage, 1, sizeof(g_flashImage), file);
	fclose(file);
	DWORD size = g_flashImageSize;
	if (2 * size == g_flashSize)
	{
		memcpy(g_flashImage + size, g_flashImage, size);
		size *= 2;
	}
	if (4 * size == g_flashSize)
	{
		memcpy(g_flashImage + size, g_flashImage, size);
		memcpy(g_flashImage + 2 * size, g_flashImage, size);
		memcpy(g_flashImage + 3 * size, g_flashImage, size);
		size *= 4;
	}
	g_flashImageSize = size;
	if (size != g_flashSize)
	{
		wcscpy(g_flashText2, L"Error file size error");
		g_flashCommand = -1;
		return;
	}
	g_flashCommand = 0;
}

// Command 2: erase what isn't blank, program what differs, power off.
[[noreturn]] static void WriteFlash()
{
	StopNetwork();
	g_flashBase = (volatile BYTE *)MmMapIoSpace(0xFF000000, 0x100000, PAGE_READWRITE | PAGE_NOCACHE);
	Sleep(300);
	FlashSetCaching(false);
	// A chip smaller than 1 MB sits at the end of the mapped range; the
	// command addresses are relative to it too.
	volatile BYTE *chip = g_flashBase + (0x100000 - g_flashSize);

	for (g_flashProgress = 0; g_flashProgress < g_flashSize; g_flashProgress += 0x100)
	{
		bool blank = true;
		for (int i = 0; i < 0x100 && blank; i++)
			blank = chip[g_flashProgress + i] == 0xFF;
		if (blank)
			continue;
		DWORD flags;
		DISABLE_INTERRUPTS(flags);
		Unlock(chip);
		chip[g_flashAddress1] = g_eraseCommand1;
		Unlock(chip);
		chip[g_flashProgress] = g_eraseCommand2;
		RESTORE_INTERRUPTS(flags);
		while (chip[g_flashProgress] != 0xFF)
			SwitchToThread();
	}

	wcscpy(g_flashText2, L"Flashing BIOS now!");
	for (g_flashProgress = 0; g_flashProgress < g_flashSize; g_flashProgress++)
	{
		DWORD i = g_flashProgress;
		BYTE value = g_flashImage[i];
		if (value != 0xFF && chip[i] != value)
		{
			DWORD flags;
			DISABLE_INTERRUPTS(flags);
			Unlock(chip);
			chip[g_flashAddress1] = g_programCommand;
			chip[i] = value;
			RESTORE_INTERRUPTS(flags);
			while (chip[i] != g_flashImage[i])
			{
			}
		}
		if ((i & 0x3FF) == 0)
			SwitchToThread();
	}

	DWORD flags;
	DISABLE_INTERRUPTS(flags);
	Unlock(chip);
	chip[g_flashAddress1] = 0xF0;
	chip[g_flashAddress1] = 0xFF;
	RESTORE_INTERRUPTS(flags);
	Sleep(100);
	MmUnmapIoSpace((PVOID)g_flashBase, 0x100000);
	FlashSetCaching(true);
	wcscpy(g_flashText2, L"Flashing BIOS now!\n\rThe XBOX will turn off!!");
	Sleep(2000);
	HalWriteSMBusValue(0x20, 0x02, FALSE, 0x80);   // the SMC: power off
	for (;;)
	{
	}
}

// 0x00021340
static DWORD WINAPI FlashThread(LPVOID)
{
	if (g_flashCommand == FLASH_PREPARE)
		PrepareFlash();
	else if (g_flashCommand == FLASH_WRITE)
		WriteFlash();
	CloseHandle(g_flashThread);
	g_flashThread = NULL;
	return 0;
}

// 0x000217F0
void StartFlashThread(int command)
{
	if (g_flashThread != NULL)
		return;
	// (Fix: the original sets the command after creating the thread, so the
	// thread could start before it's there and do nothing.)
	g_flashCommand = command;
	g_flashThread = CreateThread(NULL, 0, FlashThread, NULL, 0, NULL);
}
