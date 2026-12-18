#include "common/Platform.h"
#include "common/Debug.h"
#include "hw/Hardware.h"

#include <string.h>

#include "hw/RegisterTables.inc"

unsigned g_xboxVersion;             // 0x00591AAC
bool g_chameleonFound;              // 0x0047BC59
unsigned char g_chameleonPort = 4;  // 0x00095BB8
int g_chameleonLed = 2;             // 0x000CE9F8

#ifndef EVOX_WIN32
static inline void OutDword(unsigned short port, unsigned value)
{
	__asm__ volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}

static inline unsigned InDword(unsigned short port)
{
	unsigned value;
	__asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
	return value;
}

static inline void OutByte(unsigned short port, unsigned char value)
{
	__asm__ volatile("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline unsigned char InByte(unsigned short port)
{
	unsigned char value;
	__asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
	return value;
}
#else
// (The Windows build's I/O ports: src/common/PlatformWin32.h.)
static inline void OutDword(unsigned short port, unsigned value)
{
	_outpd(port, value);
}

static inline unsigned InDword(unsigned short port)
{
	return _inpd(port);
}

static inline void OutByte(unsigned short port, unsigned char value)
{
	_outp(port, value);
}

static inline unsigned char InByte(unsigned short port)
{
	return (unsigned char)_inp(port);
}
#endif

// 0x000240F0
void DetectXboxVersion()
{
	OutDword(0xCF8, 0x80000810);
	unsigned version = InDword(0xCFC) == 0x8001 ? 10 : 11;
	g_xboxVersion = version;
	DebugPrintf("Main : XboxVersion %d.%d\n\r", version / 10, version % 10);
}

// 0x0001F300
unsigned char ChameleonRead(int index)
{
	return InByte((unsigned short)(index + 0xFE));
}

// 0x0001F3C0
void ChameleonSetLed(bool on)
{
	if (on)
		g_chameleonPort |= 0x10;
	else
		g_chameleonPort &= ~0x10;
	OutByte(0xFF, g_chameleonPort);
}

void RestoreRegisterBlock()
{
	if (IsDebugMonitorPresent())
		return;
#ifdef EVOX_WIN32
	return;     // (No such chip in a PC.)
#endif
	const unsigned char *table = g_xboxVersion == 10 ? g_regTableV10 : g_regTableV11;
	// The block is the NIC's (nvnet) registers, which take only aligned
	// 32-bit writes: the original copies with rep movsd. (memcpy may write
	// bytes, which xemu rejects with "Unaligned MMIO write".)
	volatile DWORD *registers = (volatile DWORD *)0xFEF00000;
	for (int i = 0; i < 0x400 / 4; i++)
		registers[i] = ((const DWORD *)table)[i];
}

// 0x0001F330
int ChameleonMode()
{
	switch ((ChameleonRead(1) >> 2) & 3)
	{
	case 0:
		return 1;
	case 1:
		return 3;
	case 2:
		return 2;
	default:
		return 4;
	}
}

// 0x0001F380
void ChameleonReleaseD0(bool on)
{
	if (on)
		g_chameleonPort = (g_chameleonPort & 0xF8) | 4;
	else
		g_chameleonPort &= 0xF8;
	OutByte(0xFF, g_chameleonPort);
}

// 0x0001F400
void ChameleonSelectBank(int bank)
{
	g_chameleonPort &= 0xFC;
	BYTE bits = bank & 3;
	switch (ChameleonMode())
	{
	case 1:
	case 4:
		g_chameleonPort |= bits | 0x40;
		break;
	case 2:
		if (bits != 0)
			bits = 2;
		g_chameleonPort |= bits | 0x40;
		break;
	default:
		// Quirk: model 3 only gets the low bits cleared.
		break;
	}
	OutByte(0xFF, g_chameleonPort);
}
