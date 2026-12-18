// The Flash BIOS screen (0x00018E30) and the EEPROM backup screen
// (0x00018D10) with its thread (0x0001FFC0).
#include "app/App.h"
#include "app/Globals.h"
#include "app/State.h"
#include "hw/Flash.h"
#include "ui/Draw.h"
#include "ui/Screens.h"

#include <stdio.h>
#include <string.h>

// m_flashStep
enum
{
	FLASH_STEP_START = 0,       // read the chip's ids and the image
	FLASH_STEP_PREPARING = 1,
	FLASH_STEP_ASK = 3,         // "Press Y to Flash BIOS"
	FLASH_STEP_WRITE = 4,
	FLASH_STEP_WRITING = 5,
	FLASH_STEP_FAILED = 10,
};

#define REMOTE_KEY_BACK 39

static void ResetScreenSaver()
{
	g_screenSaverDue = 60000 * g_screenSaverMinutes + KeTickCount;
}

// 0x00018E30
void DrawFlashScreen(CEvoxApp *app)
{
	DWORD alpha = (DWORD)app->m_flashAlpha << 24;
	DWORD halfAlpha = (DWORD)(app->m_flashAlpha / 2) << 24;
	DrawRect(140.0f, 300.0f, 500.0f, 440.0f, alpha | 0x80, halfAlpha | 0x8000);
	DrawRect(144.0f, 304.0f, 496.0f, 328.0f, alpha | 0x80, halfAlpha | 0xFFFFFF);
	DrawRect(144.0f, 416.0f, 496.0f, 436.0f, alpha | 0x80, halfAlpha | 0xFFFFFF);
	if (g_flashing)
	{
		float right = (float)g_flashProgress / (float)g_flashSize * 352.0f + 144.0f;
		DrawRect(144.0f, 416.0f, right, 436.0f, alpha | 0xFF00, halfAlpha | 0xFF00);
	}
	app->m_font.Begin();
	app->m_font.DrawText(320.0f, 304.0f, alpha | 0xFFFFFF, L"Flash BIOS", FONT_CENTER_X);
	wchar_t ids[0x80];
	// (The apostrophe is a typographic one the font doesn't have, as in the
	// original: it isn't drawn.)
	swprintf(ids, 0x80, L"Manufacturer\u2019s ID %02x Device ID %02x", g_flashChipId[0], g_flashChipId[1]);
	app->m_font.DrawText(150.0f, 330.0f, alpha | 0xFFFFFF, ids, 0);
	app->m_font.DrawText(150.0f, 350.0f, alpha | 0xFFFFFF, g_flashText1, 0);
	app->m_font.DrawText(150.0f, 370.0f, alpha | 0xFFFFFF, g_flashText2, 0);
	app->m_font.End();

	if (app->m_state != STATE_FLASH_SHOWN)
		return;
	switch (app->m_flashStep)
	{
	case FLASH_STEP_START:
		strcpy(g_flashFile, app->m_flashFile);
		StartFlashThread(FLASH_PREPARE);
		app->m_flashStep = FLASH_STEP_PREPARING;
		break;
	case FLASH_STEP_PREPARING:
		if (g_flashCommand == -1)
			app->m_flashStep = FLASH_STEP_FAILED;
		if (g_flashCommand == 0)
		{
			if (app->m_flashNow)
			{
				app->m_flashStep = FLASH_STEP_WRITE;
				app->m_flashNow = false;
			}
			else
			{
				wcscpy(g_flashText2, L"Press Y to Flash BIOS");
				app->m_flashStep = FLASH_STEP_ASK;
			}
		}
		break;
	case FLASH_STEP_ASK:
		if (app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_Y])
		{
			ResetScreenSaver();
			app->m_flashStep = FLASH_STEP_WRITE;
		}
		break;
	case FLASH_STEP_WRITE:
		wcscpy(g_flashText2, L"Erasing.");
		app->m_flashStep = FLASH_STEP_WRITING;
		g_flashing = true;
		StartFlashThread(FLASH_WRITE);
		break;
	}
	// Back closes it, unless the flash is being written.
	if (!g_flashing && ((app->m_pad.state.wButtons & XINPUT_GAMEPAD_BACK) ||
			app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_B] || app->m_keyVirtual == VK_BACK ||
			app->m_remoteKey == REMOTE_KEY_BACK))
	{
		ResetScreenSaver();
		app->m_state = STATE_FLASH_FADE_OUT;
	}
}

// 0x00018D10
void DrawBackupScreen(CEvoxApp *app)
{
	DrawRect(144.0f, 284.0f, 496.0f, 308.0f, (DWORD)(app->m_backupAlpha * 0.5) << 24 | 0x80,
		(DWORD)(0.2 * app->m_backupAlpha) << 24 | 0xC0C0C0);
	app->m_font.Begin();
	app->m_font.DrawText(320.0f, 284.0f, (DWORD)app->m_backupAlpha << 24 | 0xC0C0C0, L"Backingup :)", FONT_CENTER_X);
	app->m_font.End();
	if (app->m_state == STATE_BACKUP_RUNNING && g_backupThread == NULL)
		app->m_state = STATE_BACKUP_FADE_IN;
}

// 0x0001FFC0: <drive>:\backup\ gets bios.bin (the flash, 1 MB), disk.bin
// (the disk's first 512 KB: the config area), hddkey.bin, hddinfo.txt (the
// disk's serial and model, its key and the matching lock password) and
// eeprom.bin. The drive is Q: (where EvoX runs), or C: when that's the DVD.
DWORD WINAPI BackupThread(LPVOID)
{
	char drive = g_runningFromDvd ? 'c' : 'q';
	char path[0x200];
	sprintf(path, "%c:\\backup", drive);
	CreateDirectoryA(path, NULL);

	sprintf(path, "%c:\\backup\\bios.bin", drive);
	FILE *file = fopen(path, "wb");
	if (file != NULL)
	{
		BYTE *copy = (BYTE *)VirtualAlloc(NULL, 0x100000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		void *flash = MmMapIoSpace(0xFFC00000, 0x100000, PAGE_READWRITE | PAGE_NOCACHE);
		memcpy(copy, flash, 0x100000);
		fwrite(copy, 1, 0x100000, file);
		fclose(file);
		VirtualFree(copy, 0, MEM_RELEASE);
		MmUnmapIoSpace(flash, 0x100000);
	}

	sprintf(path, "%c:\\backup\\disk.bin", drive);
	file = fopen(path, "wb");
	if (file != NULL)
	{
		BYTE *buffer = (BYTE *)VirtualAlloc(NULL, 0x80000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		OBJECT_STRING name = RTL_CONSTANT_STRING("\\Device\\Harddisk0\\partition0");
		OBJECT_ATTRIBUTES attributes = {NULL, &name, OBJ_CASE_INSENSITIVE};
		IO_STATUS_BLOCK status;
		HANDLE disk = INVALID_HANDLE_VALUE;     // (Fix: left uninitialized in the original if the open failed.)
		NtOpenFile(&disk, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes, &status,
			FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_ALERT);
		if (disk != INVALID_HANDLE_VALUE)
		{
			LONG high = 0;
			SetFilePointer(disk, 0, &high, FILE_BEGIN);
			DWORD read;
			if (ReadFile(disk, buffer, 0x80000, &read, NULL))
				fwrite(buffer, 1, 0x80000, file);
			CloseHandle(disk);
		}
		fclose(file);
		VirtualFree(buffer, 0, MEM_RELEASE);
	}

	// The disk's key: an HMAC of its model and serial numbers with the
	// console's XboxHDKey.
	BYTE key[32] = {};
	XcHMAC(XboxHDKey, 16, (PUCHAR)HalDiskModelNumber.Buffer, HalDiskModelNumber.Length,
		(PUCHAR)HalDiskSerialNumber.Buffer, HalDiskSerialNumber.Length, key);
	sprintf(path, "%c:\\backup\\hddkey.bin", drive);
	file = fopen(path, "wb");
	if (file != NULL)
	{
		fwrite(key, 1, 32, file);
		fclose(file);
	}

	sprintf(path, "%c:\\backup\\hddinfo.txt", drive);
	file = fopen(path, "wt");
	if (file != NULL)
	{
		char line[0x200];
		fprintf(file, "Disk Serial Number : \"%s\"\n", HalDiskSerialNumber.Buffer);
		fprintf(file, "Disk Model Number  : \"%s\"\n", HalDiskModelNumber.Buffer);
		// "aa:bb:...", 8 to a line; the last ':' of each line becomes the
		// line break.
		int length = sprintf(line, "HDD Key            : ");
		for (int i = 0; i < 32; i++)
		{
			length += sprintf(line + length, "%02x:", key[i]);
			if ((i & 7) == 7 && i != 31)
				length = sprintf(line + length - 1, "\n                     ") + length - 1;
		}
		sprintf(line + length - 1, "\n\n");
		fprintf(file, "%s", line);
		length = sprintf(line, "HDDLockDisablePassword ");
		for (int i = 0; i < 32; i++)
			length += sprintf(line + length, "%02x ", key[i]);
		sprintf(line + length - 1, "\n\n");
		fprintf(file, "%s", line);
		length = sprintf(line, "XboxHDKey ");
		for (int i = 0; i < 16; i++)
			length += sprintf(line + length, "%02x ", ((const BYTE *)XboxHDKey)[i]);
		sprintf(line + length - 1, "\n");
		fprintf(file, "%s", line);
		fclose(file);
	}

	// The EEPROM (SMBus address 0xA8), a word at a time.
	WORD eeprom[128];
	for (int i = 0; i < 128; i++)
	{
		ULONG value = 0;
		HalReadSMBusValue(0xA9, i * 2, TRUE, &value);
		eeprom[i] = (WORD)value;
	}
	sprintf(path, "%c:\\backup\\eeprom.bin", drive);
	file = fopen(path, "wb");
	if (file != NULL)
	{
		fwrite(eeprom, 1, 256, file);
		fclose(file);
	}
	CloseHandle(g_backupThread);
	g_backupThread = NULL;
	return 0;
}

// 0x00020460
void StartBackupThread()
{
	if (g_backupThread == NULL)
		g_backupThread = CreateThread(NULL, 0, BackupThread, NULL, 0, NULL);
}
