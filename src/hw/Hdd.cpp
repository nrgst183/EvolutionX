#include "hw/Hdd.h"
#include "common/IniFile.h"

#include <stdlib.h>
#include <string.h>

bool g_smartActive;
bool g_hasFDrive;
bool g_hasGDrive;
wchar_t g_textHddSecurity[64];
BYTE g_hddKey[32];

static bool g_smartWanted;              // 0x00590539 [MISC] EnableSMART
static BYTE g_temperatureId = 194;      // 0x00095CD0 [MISC] HDD_Temp_ID
static BYTE g_identify[0x200];          // 0x00590A48
static BYTE *g_identifyData;            // 0x0058FB08 (always g_identify)
[[maybe_unused]] static bool g_identifyValid;      // 0x00590E71 (set, never read)
[[maybe_unused]] static bool g_securitySupported;  // 0x00590E50 (set, never read)
static BYTE g_smartData[0x200];         // 0x00590548
static DWORD g_sectorBuffer[0x80];      // 0x00590C50

// The drive links (0x00095CD4) and whether each is made.
struct DriveLink
{
	OBJECT_STRING name;
	OBJECT_STRING device;
};
#define LINK(drive, device) {RTL_CONSTANT_STRING("\\??\\" drive ":"), RTL_CONSTANT_STRING(device)}
static DriveLink g_linkC = LINK("C", "\\Device\\Harddisk0\\Partition2");
static DriveLink g_linkD = LINK("D", "\\Device\\CdRom0");
static DriveLink g_linkE = LINK("E", "\\Device\\Harddisk0\\Partition1");
static DriveLink g_linkF = LINK("F", "\\Device\\Harddisk0\\Partition6");
static DriveLink g_linkG = LINK("G", "\\Device\\Harddisk0\\Partition7");
static DriveLink g_linkX = LINK("X", "\\Device\\Harddisk0\\Partition3");
static DriveLink g_linkY = LINK("Y", "\\Device\\Harddisk0\\Partition4");
static DriveLink g_linkZ = LINK("Z", "\\Device\\Harddisk0\\Partition5");
static NTSTATUS g_mountedC, g_mountedE, g_mountedF, g_mountedG;    // 0x00590E54.. (nonzero: made)
static NTSTATUS g_mountedX, g_mountedY, g_mountedZ;

// Where each partition starts, in sectors.
#define SECTOR_E 0x0055F400
#define SECTOR_C 0x00465400
#define SECTOR_F 0x00EE8AB0
#define SECTOR_X 0x00000400
#define SECTOR_Y 0x00177400
#define SECTOR_Z 0x002EE400

static HANDLE OpenDisk()
{
	OBJECT_STRING name = RTL_CONSTANT_STRING("\\Device\\Harddisk0\\partition0");
	OBJECT_ATTRIBUTES attributes = {NULL, &name, OBJ_CASE_INSENSITIVE};
	IO_STATUS_BLOCK status;
	HANDLE disk = INVALID_HANDLE_VALUE;
	NtOpenFile(&disk, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes, &status,
		FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_ALERT);
	return disk;
}

// 0x00023060
static bool ReadSector(DWORD sector, void *buffer)
{
	bool ok = false;
	HANDLE disk = OpenDisk();
	if (disk != INVALID_HANDLE_VALUE)
	{
		LARGE_INTEGER offset;
		offset.QuadPart = (LONGLONG)sector << 9;
		SetFilePointer(disk, offset.LowPart, &offset.HighPart, FILE_BEGIN);
		DWORD read;
		ok = ReadFile(disk, buffer, 512, &read, NULL) != 0;
		CloseHandle(disk);
	}
	return ok;
}

// 0x00023110
static bool IsFatx(DWORD sector)
{
	memset(g_sectorBuffer, 0, sizeof(g_sectorBuffer));
	ReadSector(sector, g_sectorBuffer);
	return memcmp(g_sectorBuffer, "FATX", 4) == 0;
}

static NTSTATUS Link(DriveLink &link)
{
	return IoCreateSymbolicLink(&link.name, &link.device);
}

// 0x00023150
void MountPartitions()
{
	if (!g_mountedE && IsFatx(SECTOR_E))
		g_mountedE = Link(g_linkE);
	if (!g_mountedC && IsFatx(SECTOR_C))
		g_mountedC = Link(g_linkC);
	if (!g_mountedF && IsFatx(SECTOR_F) && g_hasFDrive)
		g_mountedF = Link(g_linkF);
	if (!g_mountedG && g_hasGDrive)
		g_mountedG = Link(g_linkG);
	if (!g_mountedX && IsFatx(SECTOR_X))
		g_mountedX = Link(g_linkX);
	if (!g_mountedY && IsFatx(SECTOR_Y))
		g_mountedY = Link(g_linkY);
	if (!g_mountedZ && IsFatx(SECTOR_Z))
		g_mountedZ = Link(g_linkZ);
}

// An IDE register set and a buffer, for IOCTL_IDE_PASS_THROUGH.
struct AtaPassThrough
{
	BYTE features, sectorCount, sectorNumber, cylinderLow, cylinderHigh, driveHead, command, hostSendsData;
	DWORD dataSize;
	void *data;
};
EVOX_LAYOUT(sizeof(AtaPassThrough) == 16, "AtaPassThrough layout");
#define IOCTL_IDE_PASS_THROUGH 0x0004D028

// 0x00023530
static bool AtaCommand(AtaPassThrough *command)
{
	HANDLE disk = OpenDisk();
	if (disk == INVALID_HANDLE_VALUE)
		return false;
	IO_STATUS_BLOCK status;
	NtDeviceIoControlFile(disk, NULL, NULL, NULL, &status, IOCTL_IDE_PASS_THROUGH, command, sizeof(*command),
		command, sizeof(*command));
	CloseHandle(disk);
	return true;
}

// 0x000235D0
bool HddKeyIsZero()
{
	for (int i = 0; i < 16; i++)
	{
		if (g_hddKey[i] != 0)
			return false;
	}
	return true;
}

// 0x000235F0
static void ComputeHddKey()
{
	memset(g_hddKey, 0, sizeof(g_hddKey));
	XcHMAC(XboxHDKey, 16, (PUCHAR)HalDiskModelNumber.Buffer, HalDiskModelNumber.Length,
		(PUCHAR)HalDiskSerialNumber.Buffer, HalDiskSerialNumber.Length, g_hddKey);
}

// 0x00023650
bool AtaSecurity(BYTE command, WORD master, const void *password)
{
	struct
	{
		WORD control;           // 0: user password, 1: master
		BYTE password[32];
		BYTE rest[0x200 - 34];
	} data;
	g_identifyData = g_identify;
	memset(g_identify, 0, sizeof(g_identify));
	data.control = master;
	memcpy(data.password, password, 32);
	// (The rest of the sector isn't cleared in the original either.)
	AtaPassThrough ata = {};
	ata.command = command;
	ata.hostSendsData = 1;
	ata.dataSize = 512;
	ata.data = &data;
	return AtaCommand(&ata);
}

// 0x000236E0
void ReadIdentify()
{
	AtaPassThrough ata = {};
	ata.command = 0xEC;         // IDENTIFY DEVICE
	g_identifyData = g_identify;
	ata.data = g_identify;
	memset(g_identify, 0, sizeof(g_identify));
	ata.dataSize = 512;
	if (!AtaCommand(&ata))
		return;
	g_identifyValid = true;
	// Words 82 (command sets) and 128 (security status).
	if ((g_identifyData[164] & 2) && (g_identifyData[256] & 1))
	{
		g_securitySupported = true;
		swprintf(g_textHddSecurity, 64, (g_identifyData[256] & 2) ? L"Lock Enabled" : L"Lock Disabled");
		if (g_identifyData[256] & 4)
			swprintf(g_textHddSecurity, 64, L"Unlock Error");
	}
	else
	{
		swprintf(g_textHddSecurity, 64, L"N/A");
	}
}

// 0x000237C0
bool ReadSmartData()
{
	AtaPassThrough ata = {};
	ata.features = 0xD0;        // SMART READ DATA
	ata.cylinderLow = 0x4F;
	ata.cylinderHigh = 0xC2;
	ata.command = 0xB0;         // SMART
	ata.data = g_smartData;
	memset(g_smartData, 0, sizeof(g_smartData));
	ata.dataSize = 512;
	bool ok = AtaCommand(&ata);
	if (!ok)
		g_smartActive = false;
	return ok;
}

// 0x000234F0: the attribute table: 12-byte entries from offset 2, the id
// first and the raw value 5 bytes in.
int ReadHddTemperature()
{
	for (int offset = 2; offset < 352; offset += 12)
	{
		BYTE id = g_smartData[offset];
		if (id != 0 && id == g_temperatureId)
			return g_smartData[offset + 5];
	}
	g_smartActive = false;
	return -1;
}

// 0x00023820
void InitHdd()
{
	bool system = true;
	// try {
	g_ini->Lock();
	g_hasFDrive = g_ini->GetBool("MISC", "UseFDrive", true);
	g_hasGDrive = g_ini->GetBool("MISC", "UseGDrive", true);
	IoDeleteSymbolicLink(&g_linkD.name);
	Link(g_linkD);
	if (IsFatx(SECTOR_E))
		g_mountedE = Link(g_linkE);
	else
		system = false;
	if (IsFatx(SECTOR_C))
		g_mountedC = Link(g_linkC);
	else
		system = false;
	if (IsFatx(SECTOR_F) && g_hasFDrive)
		g_mountedF = Link(g_linkF);
	// Quirk: G: isn't checked for a FATX partition.
	if (g_hasGDrive)
		g_mountedG = Link(g_linkG);
	if (IsFatx(SECTOR_X))
		g_mountedX = Link(g_linkX);
	if (IsFatx(SECTOR_Y))
		g_mountedY = Link(g_linkY);
	if (IsFatx(SECTOR_Z))
		g_mountedZ = Link(g_linkZ);
	// The file cache, once C: and E: are there.
	if (system)
		XSetFileCacheSize(0x400000);
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }

	// try {
	g_ini->Lock();
	ReadIdentify();
	g_smartWanted = g_ini->GetBool("MISC", "EnableSMART", false);
	g_temperatureId = (BYTE)strtol(g_ini->GetString("MISC", "HDD_Temp_ID", "194"), NULL, 10);
	g_smartActive = false;
	if (g_smartWanted)
	{
		// Words 82 (SMART supported) and 85 (SMART enabled).
		if ((g_identifyData[164] & 1) && !(g_identifyData[170] & 1))
		{
			AtaPassThrough ata = {};
			ata.features = 0xD8;    // SMART ENABLE OPERATIONS
			ata.cylinderLow = 0x4F;
			ata.cylinderHigh = 0xC2;
			ata.command = 0xB0;
			ata.hostSendsData = 1;
			AtaCommand(&ata);
			ReadIdentify();
		}
		if (g_identifyData[170] & 1)
		{
			g_smartActive = true;
			ReadSmartData();
		}
	}
	ComputeHddKey();
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
}
