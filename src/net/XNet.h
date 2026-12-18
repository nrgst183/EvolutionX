// XNet declarations EvoX uses that RXDK's headers don't have.
#pragma once

#include "common/Platform.h"

// The network settings in the Xbox config area, read and written with
// XNetLoadConfigParams/XNetSaveConfigParams (exported by XNet, not in the
// headers). 0x6EC bytes; only the fields EvoX touches are named. EvoX writes
// both the V1 and the V2 copies of the addresses.
struct XNetConfigParams
{
	BYTE unknown00[0x14];
	DWORD v1Ip;               // +0x14
	DWORD v1Subnet;           // +0x18
	DWORD v1Gateway;          // +0x1C
	DWORD v1Dns1;             // +0x20
	DWORD v1Dns2;             // +0x24
	BYTE unknown28[0x18];
	DWORD flags;              // +0x40 XNET_CONFIG_STATIC or 0 (DHCP)
	DWORD unknown44;
	DWORD v2Ip;               // +0x48
	DWORD v2Subnet;           // +0x4C
	DWORD v2Gateway;          // +0x50
	DWORD v2Dns1;             // +0x54
	DWORD v2Dns2;             // +0x58
	BYTE unknown5C[0x6EC - 0x5C];
};

#define XNET_CONFIG_STATIC 0x0C

extern "C" {
int __stdcall XNetLoadConfigParams(XNetConfigParams *params);   // 0x00068E53
int __stdcall XNetSaveConfigParams(const XNetConfigParams *params);  // 0x00068DBD
}

#ifdef EVOX_RXDK
// RXDK's leave out the XDK's HMAC over +0x3C..+0x1EC, which XDK titles check
// (and reset the settings when it's wrong): stand-ins in xbox/RxdkCompat.cpp.
extern "C" {
int __stdcall EvoxXNetLoadConfigParams(void *params);
int __stdcall EvoxXNetSaveConfigParams(const void *params);
}
#define XNetLoadConfigParams(...) EvoxXNetLoadConfigParams(__VA_ARGS__)
#define XNetSaveConfigParams(...) EvoxXNetSaveConfigParams(__VA_ARGS__)
#endif
