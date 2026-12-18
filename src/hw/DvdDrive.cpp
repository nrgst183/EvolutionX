#include "hw/DvdDrive.h"
#include "app/State.h"
#include "hw/CdAudio.h"
#include "ui/SkinText.h"

#include <stdio.h>
#include <string.h>

volatile int g_discType = DISC_NONE;
static DWORD g_trayChangeCount = 0xFFFFFFFF;    // 0x00095C30
static HANDLE g_detectThread;                   // 0x0057DCA8

// The start of the XBE header, then its certificate (0x0057F7E0).
static BYTE g_xbeBuffer[0x200];

// 0x0001FCC0
static DWORD WINAPI DetectDiscThread(LPVOID)
{
	CloseHandle(g_detectThread);
	// Remount CDROM0: so it sees the new disc.
	OBJECT_STRING cdrom = RTL_CONSTANT_STRING("\\??\\CdRom0:");
	IoDismountVolumeByName(&cdrom);
	if (OpenAudioCd())
	{
		wcscpy(g_textCd, L"Audio");
		g_discType = DISC_AUDIO;
		return 0;
	}
	WIN32_FILE_ATTRIBUTE_DATA attributes;
	if (GetFileAttributesExA("CDROM0:\\track01.cda", GetFileExInfoStandard, &attributes))
	{
		wcscpy(g_textCd, L"Audio");
		g_discType = DISC_AUDIO;
		return 0;
	}
	if (GetFileAttributesExA("CDROM0:\\video_ts\\video_ts.ifo", GetFileExInfoStandard, &attributes))
	{
		wcscpy(g_textCd, L"Video");
		g_discType = DISC_DVD_VIDEO;
		return 0;
	}
	if (!GetFileAttributesExA("CDROM0:\\default.xbe",GetFileExInfoStandard, &attributes))
	{
		wcscpy(g_textCd, L"Unknown");
		g_discType = DISC_NONE;
		return 0;
	}
	// A game, unless the certificate's title id is EvoX's own.
	FILE *file = fopen("CDROM0:\\default.xbe", "rb");
	bool evox = false;
	if (file != NULL)
	{
		fread(g_xbeBuffer, 1, sizeof(g_xbeBuffer), file);
		DWORD base = *(DWORD *)(g_xbeBuffer + 0x104);
		DWORD certificate = *(DWORD *)(g_xbeBuffer + 0x118);
		fseek(file, certificate - base, SEEK_SET);
		fread(g_xbeBuffer, 1, sizeof(g_xbeBuffer), file);
		fclose(file);
		evox = *(DWORD *)(g_xbeBuffer + 8) == 0x586F7645;   // the title id, "EvoX"
	}
	if (evox)
	{
		wcscpy(g_textCd, L"EvoX CD!");
		g_discType = DISC_EVOX;
	}
	else
	{
		wcscpy(g_textCd, L"Game");
		g_discType = DISC_GAME;
	}
	return 0;
}

// 0x0001FE70
void UpdateDvdTray()
{
	ULONG state, changes;
	HalReadSMCTrayState(&state, &changes);
	if (g_trayChangeCount == changes)
		return;
	g_trayChangeCount = changes;
	wcscpy(g_textCd, L"Unknown");
	switch (state)
	{
	case 0x00:
		wcscpy(g_textCd, L"Init");
		break;
	case SMC_TRAY_STATE_OPEN:
		wcscpy(g_textCd, L"Open");
		break;
	case SMC_TRAY_STATE_UNLOADING:
		// Quirk: "Ejecting" also counts as no disc.
		wcscpy(g_textCd, L"Ejecting");
		g_discType = DISC_NONE;
		break;
	case SMC_TRAY_STATE_NO_MEDIA:
		wcscpy(g_textCd, L"No Disc");
		g_discType = DISC_NONE;
		break;
	case 0x60:   // media detected
		wcscpy(g_textCd, L"Checking");
		g_detectThread = CreateThread(NULL, 0, DetectDiscThread, NULL, 0, NULL);
		break;
	}
}
