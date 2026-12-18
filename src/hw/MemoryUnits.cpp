#include "hw/MemoryUnits.h"

char g_memoryUnitDrives[8];

// 0x00095BC8 (the device-change bit for each slot), with the ports and slots.
static const struct
{
	DWORD bit;
	DWORD port;
	DWORD slot;
} g_slots[8] = {
	{0x00000001, XDEVICE_PORT0, XDEVICE_TOP_SLOT}, {0x00010000, XDEVICE_PORT0, XDEVICE_BOTTOM_SLOT},
	{0x00000002, XDEVICE_PORT1, XDEVICE_TOP_SLOT}, {0x00020000, XDEVICE_PORT1, XDEVICE_BOTTOM_SLOT},
	{0x00000004, XDEVICE_PORT2, XDEVICE_TOP_SLOT}, {0x00040000, XDEVICE_PORT2, XDEVICE_BOTTOM_SLOT},
	{0x00000008, XDEVICE_PORT3, XDEVICE_TOP_SLOT}, {0x00080000, XDEVICE_PORT3, XDEVICE_BOTTOM_SLOT},
};

// 0x00021820
void UpdateMemoryUnits()
{
	DWORD insertions, removals;
	if (!XGetDeviceChanges(XDEVICE_TYPE_MEMORY_UNIT, &insertions, &removals))
		return;
	for (int i = 0; i < 8; i++)
	{
		if (insertions & g_slots[i].bit)
			XMountMURootA(g_slots[i].port, g_slots[i].slot, &g_memoryUnitDrives[i]);
		if (removals & g_slots[i].bit)
		{
			XUnmountMU(g_slots[i].port, g_slots[i].slot);
			g_memoryUnitDrives[i] = 0;
		}
	}
}
