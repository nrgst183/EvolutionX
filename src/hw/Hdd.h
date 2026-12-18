// The hard disk (0x00023060-0x00023B95): mounting the partitions as drives,
// ATA commands (identify, SMART, security), and the disk's key.
#pragma once

#include "common/Platform.h"

extern bool g_smartActive;          // 0x0058FB00 SMART is on and its data can be read
extern bool g_hasFDrive;            // 0x0058FB01 [MISC] UseFDrive (and F: is FATX)
extern bool g_hasGDrive;            // 0x00590538 [MISC] UseGDrive
extern wchar_t g_textHddSecurity[64];   // 0x00590948 the disk's lock state (shown in the settings)
extern BYTE g_hddKey[32];           // 0x00590314 the disk's key (its lock password), 20 bytes used

// 0x00023820: mounts C: E: F: G: X: Y: Z: (and D: for the DVD drive),
// reads the disk's identify data and, with [MISC] EnableSMART, turns SMART
// on; then computes the disk's key.
void InitHdd();
// 0x00023150: mounts what isn't mounted yet (after a format).
void MountPartitions();

// 0x000237C0: reads the SMART data (false, and SMART off, on an error).
bool ReadSmartData();
// 0x000234F0: the raw value of SMART attribute [MISC] HDD_Temp_ID (194,
// the temperature, by default); -1 (and SMART off) if there's none.
int ReadHddTemperature();

// 0x000236E0: the ATA identify data, and the lock state text.
void ReadIdentify();
// 0x00023650: an ATA security command with a 32-byte password; master
// selects the master password instead of the user one.
bool AtaSecurity(BYTE command, WORD master, const void *password);
// 0x000235D0: true if the disk's key is all zero (not computed).
bool HddKeyIsZero();

#define ATA_SECURITY_SET_PASSWORD 0xF1
#define ATA_SECURITY_DISABLE_PASSWORD 0xF6
