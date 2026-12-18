// Settings and state shared across the dashboard, mostly read from evox.ini
// by main(). Addresses are the original globals.
#pragma once

#include "common/Platform.h"
#include "net/XNet.h"

// Startup
extern char g_dashRoot[0x208];          // 0x00590F90 device path of the folder evoxdash.xbe ran from
extern ANSI_STRING g_dashRootString;    // 0x00591A90 the same, for IoCreateSymbolicLink (Q:)
extern bool g_runningFromDvd;           // 0x00591AA1
extern char g_msDashPath[0x208];        // 0x00591198 [Misc] MSDashBoard

// [Network]
extern DWORD g_networkSetupDelay;       // 0x00591190 [Network] SetupDelay, ms
extern XNetConfigParams g_netConfig;    // 0x005913A0
extern bool g_networkUp;                // 0x0057E5B0 XNet and Winsock started
extern volatile bool g_stopNetwork;     // 0x00591AA2 tells the network threads to finish
extern volatile int g_networkThreads;   // 0x00591AA4 network threads still running

// [Misc] and [IGR]
extern bool g_igrEnabled;               // 0x00591A8C [Misc] IGR
extern int g_tsrType;                   // 0x00591AA8 [Misc] TSR_Type (0: no in-game module)
extern bool g_useItems;                 // 0x00094B50 [Misc] UseItems
extern bool g_fahrenheit;               // 0x0057E5B1 [Misc] Fahrenheit
extern int g_screenSaverMinutes;        // 0x0047BC50 [Misc] ScreenSaver
extern int g_shadeLevel;                // 0x00094B54 [Misc] ShadeLevel, 0-100
extern DWORD g_screenSaverDue;          // 0x003D80B0 tick count when the screen saver starts

// In-game module (IGR/TSR) parameters: one packed block, 0x0059647C-0x00596500,
// presumably handed to the module by InstallInGameModule (0x00023BA0, not
// recovered yet, which will confirm the layout).
#pragma pack(push, 1)
struct TsrParams
{
	BYTE buttonsDigital;        // +0x00 [IGR] Start_Button 0x10, Back_Button 0x20 (XINPUT_GAMEPAD bits)
	WORD buttonsAnalog;         // +0x01 [IGR] A 0x01, B 0x02, X 0x04, Y 0x08, Black 0x10, White 0x20,
	                            //       L_Trig 0x40, R_Trig 0x80 (one bit per analog button)
	char imageFileName[0x80];   // +0x03 full path of evoxdash.xbe, to relaunch it
	BYTE gameRegion;            // +0x83
	bool igr;                   // +0x84 in-game reset on (from g_launchIgr)
};
#pragma pack(pop)
extern TsrParams g_tsrParams;           // 0x0059647C
extern bool g_launchIgr;                // 0x00591A98 [Misc] IGR, copied at each launch
extern BYTE g_gameRegionOverride;       // 0x0047BC58 set by the app; else [Misc] GameRegion

// What to launch when the dashboard exits (set by the app). Array sizes are
// the gaps to the next global; the real buffers may be smaller.
extern bool g_launchWithDebugData;      // 0x00590E70
extern char g_launchDebugData[0x828];   // 0x0058FB10
extern char g_launchDevice[0x410];      // 0x00590338
extern char g_launchXbe[0x728];         // 0x00590748
extern bool g_launchKeepPath;           // 0x00095D64 (initially true)
EVOX_LAYOUT(sizeof(TsrParams) == 0x85, "TsrParams layout");
