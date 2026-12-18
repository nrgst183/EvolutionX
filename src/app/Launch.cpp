#include "app/Launch.h"
#include "app/Globals.h"

#include <string.h>

// 0x0002A0CC: lstrcpynA: copies at most count - 1 characters and always
// terminates (when count != 0).
static char *CopyBounded(char *dest, const char *src, int count)
{
	char *p = dest;
	if (count == 0)
		return dest;
	while (count != 0)
	{
		if (*src == 0)
		{
			*p = 0;
			return dest;
		}
		*p++ = *src++;
		count--;
	}
	p[-1] = 0;
	return dest;
}

// 0x000299C2
NTSTATUS WriteTitleInfo(const char *xbe, const char *device, bool withDevice, DWORD launchDataType,
	DWORD titleId, const void *launchData)
{
	if (LaunchDataPage == NULL)
		LaunchDataPage = (PLAUNCH_DATA_PAGE)MmAllocateContiguousMemory(0x1000);
	if (LaunchDataPage == NULL)
		return STATUS_NO_MEMORY;
	MmPersistContiguousMemory(LaunchDataPage, 0x1000, TRUE);

	if (device == NULL)
		device = "\\Device\\Cdrom0";
	char *path = LaunchDataPage->Header.szLaunchPath;
	memset(LaunchDataPage, 0, 0x1000);
	LaunchDataPage->Header.dwLaunchDataType = launchDataType;
	LaunchDataPage->Header.dwTitleId = titleId;
	if (launchDataType != LDT_NONE)
		memcpy(LaunchDataPage->LaunchData, launchData, sizeof(LaunchDataPage->LaunchData));

	unsigned length = 0;
	if (xbe != NULL)
	{
		if (device != NULL && withDevice)
		{
			CopyBounded(path, device, 519);
			length = strlen(path);
			path[length++] = ';';
		}
		CopyBounded(path + length, xbe, 520 - length);
	}
	return STATUS_SUCCESS;
}

// 0x00023450
void LaunchPendingTitle()
{
	char launchData[3072];
	memset(launchData, 0, sizeof(launchData));
	if (g_launchWithDebugData)
		strcpy(launchData, g_launchDebugData);

	WriteTitleInfo(g_launchXbe, g_launchDevice, true, 0xDEADBEEF, 0x12345678, launchData);
	// Launch data type 3 marks text data (main() prints it as "Main Debug : %s"
	// when it starts with one).
	if (g_launchWithDebugData)
		LaunchDataPage->Header.dwLaunchDataType = 3;
	// Without this the kernel gets "<device>;<xbe>"; with it, one plain path.
	if (!g_launchKeepPath)
	{
		char *separator = strrchr(LaunchDataPage->Header.szLaunchPath, ';');
		if (separator != NULL)
			*separator = '\\';
	}
	HalReturnToFirmware(HalQuickRebootRoutine);
}

// 0x000232A0
void SetLaunchTarget(const char *path)
{
	char local[0x200];
	strcpy(local, path);
	const char *device = NULL;
	switch (local[0])
	{
	case 'C': case 'c': device = "\\Device\\Harddisk0\\Partition2"; break;
	case 'D': case 'd': device = "\\Device\\Cdrom0"; break;
	case 'E': case 'e': device = "\\Device\\Harddisk0\\Partition1"; break;
	case 'F': case 'f': device = "\\Device\\Harddisk0\\Partition6"; break;
	case 'G': case 'g': device = "\\Device\\Harddisk0\\Partition7"; break;
	case 'X': case 'x': device = "\\Device\\Harddisk0\\Partition3"; break;
	case 'Y': case 'y': device = "\\Device\\Harddisk0\\Partition4"; break;
	case 'Z': case 'z': device = "\\Device\\Harddisk0\\Partition5"; break;
	}
	// Quirk: any other drive letter keeps the previous device.
	if (device != NULL)
		strcpy(g_launchDevice, device);

	char *slash = strrchr(local, '\\');
	// (Fix: the original crashes on a path without a backslash.)
	if (slash == NULL)
	{
		strcpy(g_launchXbe, local);
		return;
	}
	strcpy(g_launchXbe, slash + 1);
	// Folders below the root ("\Games\Halo") go on the device path.
	if (slash != local + 2)
	{
		*slash = 0;
		strcat(g_launchDevice, local + 2);
	}
}

// 0x00023420
void SetLaunchDebugData(const char *text)
{
	strcpy(g_launchDebugData, text);
	g_launchWithDebugData = true;
}
