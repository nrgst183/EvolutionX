#include "common/Platform.h"
#include "ui/Info.h"
#include "app/Globals.h"
#include "common/IniFile.h"
#include "common/Md5.h"
#include "hw/Hardware.h"
#include "hw/Hdd.h"
#include "ui/Screens.h"
#include "ui/SkinText.h"

#include <stdio.h>
#include <string.h>

wchar_t g_chameleonPortText[64];
wchar_t g_chameleonSwitches1[32];
wchar_t g_chameleonSwitches2[32];
wchar_t g_chameleonModeText[32];
wchar_t g_chameleonBankText[32];
wchar_t g_textMac[32];
wchar_t g_textNetMode[16];
wchar_t g_textLinkSpeed[32];
wchar_t g_textHardware[32];
char g_biosHash[0x40];
char g_biosName[0xE8];
bool g_use24Hour = true;
bool g_swapDate;
bool g_safeMode;

static const int g_buildNumber = 3935;      // 0x00595963 (in the _text section)
static bool g_infoFirstTime = true;         // 0x00095C28
static int g_temperatureCountdown = 1;      // 0x00095C2C frames until the next reading
static volatile bool g_temperatureBusy;     // 0x0057E5B4
static wchar_t g_freeSpace[32];             // 0x0057F5E0
static BYTE g_biosDigest[16];               // 0x0047C088

// 0x0001F200
const wchar_t *GetFreeSpaceText(const char *drive)
{
	ULARGE_INTEGER totalFree;
	totalFree.QuadPart = 0;
	GetDiskFreeSpaceExA(drive, NULL, NULL, &totalFree);
	ULONGLONG bytes = totalFree.QuadPart;
	unsigned ones = (unsigned)(bytes % 1000);
	unsigned thousands = (unsigned)(bytes / 1000 % 1000);
	unsigned millions = (unsigned)(bytes / 1000 / 1000 % 1000);
	unsigned billions = (unsigned)(bytes / 1000 / 1000 / 1000 % 1000);
	if (billions != 0)
		swprintf(g_freeSpace, 32, L"%d.%03d.%03d.%03d", billions, millions, thousands, ones);
	else if (millions != 0)
		swprintf(g_freeSpace, 32, L"%d.%03d.%03d", millions, thousands, ones);
	else if (thousands != 0)
		swprintf(g_freeSpace, 32, L"%d.%03d", thousands, ones);
	else
		swprintf(g_freeSpace, 32, L"%d", ones);
	// Quirk: above 999 GB the top group wraps (% 1000).
	return g_freeSpace;
}

static void FormatTemperature(wchar_t *out, double celsius)
{
	if (g_fahrenheit)
		swprintf(out, 64, L"%.1f F", celsius * 1.8 + 32.0);
	else
		swprintf(out, 64, L"%.1f C", celsius);
}

// 0x0001F450: the temperature sensor (an ADM1032 at SMBus address 0x98):
// <Temp1> its own (the board's), <Temp2> the CPU's (1/8 degree from the
// low byte); <Temp3> the hard disk's, from SMART.
static DWORD WINAPI TemperatureThread(LPVOID)
{
	g_temperatureBusy = true;
	ULONG value;
	HalReadSMBusValue(0x99, 0x08, FALSE, &value);   // (read and ignored)
	value = 0;
	HalReadSMBusValue(0x99, 0x00, FALSE, &value);
	FormatTemperature(g_textTemp1, (double)value);
	value = 0;
	HalReadSMBusValue(0x99, 0x01, FALSE, &value);
	float cpu = (float)value;
	value = 0;
	HalReadSMBusValue(0x99, 0x10, FALSE, &value);
	FormatTemperature(g_textTemp2, (value >> 5) * 0.125 + cpu);
	if (!g_smartActive)
	{
		swprintf(g_textTemp3, 64, L"N/A");
		g_temperatureBusy = false;
		return 0;
	}
	ReadSmartData();
	int hdd = ReadHddTemperature();
	// Quirk: the original then tests the value (as a float) for NaN with ==,
	// which is never true; -1 for "no such attribute" is shown as it is.
	FormatTemperature(g_textTemp3, (double)hdd);
	g_temperatureBusy = false;
	return 0;
}

// 0x0001F020
void ReadBiosInfo()
{
	bool known = false;
	Md5Context md5;
	Md5Init(&md5);
	void *flash = MmMapIoSpace(0xFF000000, 0x100000, PAGE_READWRITE | PAGE_NOCACHE);
	Md5Update(&md5, flash, 0x40000);
	MmUnmapIoSpace(flash, 0x100000);
	Md5Final(g_biosDigest, &md5);
	char *p = g_biosHash + sprintf(g_biosHash, "0x");
	for (int i = 0; i < 16; i++)
		p += sprintf(p, "%02x", g_biosDigest[i]);

	g_ini->Lock();
	for (char *value = g_ini->GetValue("BIOS", "ROM"); value != NULL; value = g_ini->GetNextValue())
	{
		char *name = strtok(value, "\",\n\r");
		if (name == NULL)
			continue;
		strcpy(g_biosName, name);
		char *hash = strtok(NULL, "\",\n\r");
		if (hash != NULL && _stricmp(hash, g_biosHash) == 0)
		{
			known = true;
			break;
		}
	}
	g_ini->SetValue("BIOS", "Current", g_biosHash);
	g_ini->Save();
	g_ini->Unlock();
	if (!known)
		strcpy(g_biosName, "Unknown");
	swprintf(g_textBiosVersion, 64, L"%hs", g_biosName);
}

// The Chameleon part of 0x0001F610: its port as text, and what its mode
// switch and bank bits mean.
static void UpdateChameleonTexts()
{
	BYTE port = ChameleonRead(1);
	swprintf(g_chameleonPortText, 64, L"%02x : ", port);
	for (int bit = 0x80; bit != 0; bit >>= 1)
		wcscat(g_chameleonPortText, (port & bit) ? L"1" : L"0");
	wcscat(g_chameleonSwitches1, (port & 0x04) ? L"Off  " : L"On  ");
	wcscat(g_chameleonSwitches1, (port & 0x08) ? L"Off  " : L"On  ");
	wcscat(g_chameleonSwitches2, (port & 0x10) ? L"Off  " : L"On  ");
	wcscat(g_chameleonSwitches2, (port & 0x20) ? L"Off  " : L"On  ");
	unsigned bits = port;
	switch ((port >> 2) & 3)
	{
	case 0:
	{
		static const wchar_t *const banks[4] = {L"0 : 00000 - 3FFFF", L"1 : 40000 - 7FFFF", L"2 : 80000 - BFFFF",
			L"3 : c0000 - FFFFF"};
		wcscat(g_chameleonModeText, L"1 : 4x256");
		if (!(bits & 0x40))
			bits >>= 4;
		wcscat(g_chameleonBankText, banks[bits & 3]);
		break;
	}
	case 1:
		wcscat(g_chameleonModeText, L"3 : 1x1024");
		wcscat(g_chameleonBankText, L"0 : 00000 - FFFFF");
		break;
	case 2:
		wcscat(g_chameleonModeText, L"2 : 2x512");
		bits = (bits & 0x40) ? bits >> 1 : bits >> 5;
		wcscat(g_chameleonBankText, (bits & 1) ? L"1 : 80000 - FFFFF" : L"0 : 00000 - 7FFFF");
		break;
	case 3:
		// Quirk: with bit 6 clear, bank bits 0 show the second 256 KB bank
		// and anything else the first.
		if (!(bits & 0x40))
			wcscat(g_chameleonBankText, (bits & 3) == 0 ? L"1 : 40000 - 7FFFF" : L"0 : 00000 - 3FFFF");
		else
			wcscat(g_chameleonBankText, (bits & 3) == 0 ? L"0 : 00000 - 3FFFF" : L"2 : 80000 - FFFFF");
		wcscat(g_chameleonModeText, L"4 : 2x256 1x512");
		break;
	}
}

// 0x0001F610
void UpdateClockAndInfo()
{
	g_chameleonModeText[0] = 0;
	g_chameleonBankText[0] = 0;
	g_chameleonSwitches2[0] = 0;
	g_chameleonSwitches1[0] = 0;
	if (ChameleonRead(0) == 0xAA)
		UpdateChameleonTexts();

	// The temperatures every 1000 frames, in a thread (SMBus is slow).
	if (--g_temperatureCountdown == 0)
	{
		g_temperatureCountdown = 1000;
		if (!g_temperatureBusy)
			CloseHandle(CreateThread(NULL, 0, TemperatureThread, NULL, 0, NULL));
	}

	// Quirk: the free space of every drive is read every frame.
	wcscpy(g_textSpaceC, GetFreeSpaceText("c:\\"));
	wcscpy(g_textSpaceE, GetFreeSpaceText("e:\\"));
	if (g_hasFDrive)
		wcscpy(g_textSpaceF, GetFreeSpaceText("f:\\"));
	if (g_hasGDrive)
		wcscpy(g_textSpaceG, GetFreeSpaceText("g:\\"));
	wcscpy(g_textSpaceX, GetFreeSpaceText("x:\\"));
	wcscpy(g_textSpaceY, GetFreeSpaceText("y:\\"));
	wcscpy(g_textSpaceZ, GetFreeSpaceText("z:\\"));

	XNADDR address;
	DWORD link = XNetGetEthernetLinkStatus();
	if (link != 0)
	{
		DWORD flags = XNetGetTitleXnAddr(&address);
		const BYTE *ip = (const BYTE *)&address.ina;
		swprintf(g_textIp, 64, L"%d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
		swprintf(g_textMac, 32, L"%02X:%02X:%02X:%02X:%02X:%02X", address.abEnet[0], address.abEnet[1],
			address.abEnet[2], address.abEnet[3], address.abEnet[4], address.abEnet[5]);
		if (flags & XNET_GET_XNADDR_DHCP)
			swprintf(g_textNetMode, 16, L"DHCP");
		if (flags & XNET_GET_XNADDR_PPPOE)
			swprintf(g_textNetMode, 16, L"PPPOE");
		if (flags & XNET_GET_XNADDR_STATIC)
			swprintf(g_textNetMode, 16, L"Static");
		swprintf(g_textLinkSpeed, 32, (link & XNET_ETHERNET_LINK_100MBPS) ? L"100/" : L"10/");
		wcscat(g_textLinkSpeed, (link & XNET_ETHERNET_LINK_FULL_DUPLEX) ? L"Full Duplex" : L"Half Duplex");
	}
	else
	{
		g_textNetMode[0] = 0;
		g_textIp[0] = 0;
		wcscpy(g_textLinkSpeed, L"No Link!");
		XNetGetTitleXnAddr(&address);
		swprintf(g_textMac, 32, L"%02X:%02X:%02X:%02X:%02X:%02X", address.abEnet[0], address.abEnet[1],
			address.abEnet[2], address.abEnet[3], address.abEnet[4], address.abEnet[5]);
	}

	if (g_infoFirstTime)
	{
		swprintf(g_textKernelVersion, 64, L"%d.%02d.%04d.%02d", XboxKrnlVersion.Major, XboxKrnlVersion.Minor,
			XboxKrnlVersion.Build, XboxKrnlVersion.Qfe);
		swprintf(g_textHardware, 32, L"%08X %02X %02X", XboxHardwareInfo.Flags, XboxHardwareInfo.GpuRevision,
			XboxHardwareInfo.McpRevision);
		ReadBiosInfo();
		g_scriptStatus[0] = 0;
		g_ini->Lock();
		swprintf(g_textRdName, 64, L"%hs", g_ini->GetString("RDTOOLS", "Name", "EvoX"));
		g_use24Hour = g_ini->GetBool("CLOCK", "Use24", true);
		g_swapDate = g_ini->GetBool("CLOCK", "SwapDate", false);
		g_ini->Unlock();
		wcscpy(g_textName, L"EvolutionX");
		if (g_safeMode)
			wcscpy(g_textName, L"SafeX");
		swprintf(g_textVersion, 64, L"+%03d", g_buildNumber);
	}
	g_infoFirstTime = false;

	SYSTEMTIME now;
	GetLocalTime(&now);
	if (g_use24Hour)
	{
		swprintf(g_textTime, 64, L"%02d:%02d:%02d", now.wHour, now.wMinute, now.wSecond);
	}
	else
	{
		int hour = now.wHour;
		const wchar_t *half = L"am";
		if (hour == 0)
			hour = 12;
		else if (hour > 11)
		{
			half = L"pm";
			if (hour != 12)
				hour -= 12;
		}
		swprintf(g_textTime, 64, L"%d:%02d:%02d%s", hour, now.wMinute, now.wSecond, half);
	}
	// The date goes right after the time: day/month, or month/day.
	size_t length = wcslen(g_textTime);
	if (g_swapDate)
		swprintf(g_textTime + length, 64 - length, L"- %d/%d-%d", now.wMonth, now.wDay, now.wYear);
	else
		swprintf(g_textTime + length, 64 - length, L"- %d/%d-%d", now.wDay, now.wMonth, now.wYear);
}
