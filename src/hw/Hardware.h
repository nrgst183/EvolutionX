// Direct hardware access: board revision, the Chameleon modchip, and the
// NIC (nvnet) registers EvoX restores at 0xFEF00000.
#pragma once

extern unsigned g_xboxVersion;      // 0x00591AAC: 10 (v1.0 board) or 11 (later)
extern bool g_chameleonFound;       // 0x0047BC59
extern unsigned char g_chameleonPort; // 0x00095BB8: last value written to the Chameleon's port 0xFF
extern int g_chameleonLed;          // 0x000CE9F8: [Misc] ChameleonLed

// 0x000240F0: reads PCI config 0x80000810 (bus 0, device 1, register 0x10);
// 0x8001 there means a v1.0 board.
void DetectXboxVersion();

// 0x0001F300: reads I/O port 0xFE + index (the Chameleon answers 0xAA on 0xFE).
unsigned char ChameleonRead(int index);
// 0x0001F3C0: bit 4 of the Chameleon's control port is its LED.
void ChameleonSetLed(bool on);

// Inlined in main (0x00024220) and StopNetwork (0x00024140): unless a debug
// monitor is loaded, copies the 1 KB table for this board revision over the
// NIC's registers at 0xFEF00000, before XNet starts and after it stops
// (presumably to put the NIC in a known state; the debug kit's own network
// stack would be using it).
void RestoreRegisterBlock();

// 0x0001F330: the Chameleon's mode switch, from bits 2-3 of its port 0xFF:
// 1, 3, 2 or 4 (items tagged ID_Chameleon_Mode_n show only in mode n;
// ChameleonSelectBank depends on it).
int ChameleonMode();
// 0x0001F380: ID_Chameleon_Release_D0: bit 2 of the control port (on: the
// low 3 bits become 100).
void ChameleonReleaseD0(bool on);
// 0x0001F400: ID_Chameleon_Bank_n: selects a flash bank (the low 2 bits);
// mode 2 has only banks 0 and 2, mode 3 none.
void ChameleonSelectBank(int bank);
