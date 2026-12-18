// Startup and shutdown: main() (0x00024220) and StopNetwork (0x00024140).
//
// The original wraps each step in try { ... } catch (...) (EH states 0-16).
// MSVC 7.1's catch (...) also caught crashes (access violations), so these
// were crash guards: most handlers unlock the INI and carry on with the next
// step. clang's catch (...) only sees C++ exceptions, which nothing here
// throws, so the guards are left out; what each one did is noted where it was.
#include "common/Platform.h"
#include "common/Debug.h"
#include "common/IniFile.h"
#include "app/Globals.h"
#include "app/Launch.h"
#include "app/App.h"
#include "app/State.h"
#include "app/InGameModule.h"
#include "net/Telnet.h"
#include "hw/Hardware.h"
#include "hw/Hdd.h"
#include "net/Socket.h"
#include "net/XNet.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

CSocket *g_serverSocket;               // 0x003D6DC8

static OBJECT_STRING g_qDriveLink = RTL_CONSTANT_STRING("\\??\\Q:");   // 0x000CF200

// 0x00024140
void StopNetwork()
{
	if (g_serverSocket != NULL)
	{
		if (g_serverSocket->IsOpen())
			g_serverSocket->Close();
		delete g_serverSocket;
		g_serverSocket = NULL;
	}
	DebugPrintf("\n\r\n\nMain : StopNetWork!\n\r");
	g_stopNetwork = true;
	while (g_networkThreads != 0)
		Sleep(10);
	DebugPrintf("Main : WSACleanup!\n\r");
	WSACleanup();
	DebugPrintf("Main : XNetCleanup!\n\r");
	XNetCleanup();
	DebugPrintf("Main : Clear Controller!\n\r");
	RestoreRegisterBlock();
	DebugPrintf("Main : Done!\n\r");
}

// The [Clock] part of the launch-data check: the MS dashboard starts EvoX
// with "settings, clock" when the clock isn't set. EvoX sets it to
// 2002-01-01 12:00 and asks evox.ini whether to go to the MS dashboard
// anyway, to set it properly.
static bool ResetClockAndAskForMsDash()
{
	SYSTEMTIME time = {};
	time.wYear = 2002;
	time.wMonth = 1;
	time.wDayOfWeek = 0;
	time.wDay = 1;
	time.wHour = 12;
	FILETIME fileTime;
	SystemTimeToFileTime(&time, &fileTime);
	NtSetSystemTime((PLARGE_INTEGER)&fileTime, NULL);
	if (XNetGetEthernetLinkStatus() != 0)
		return g_ini->GetBool("Clock", "JumpToMsDash", false);
	return g_ini->GetBool("Clock", "JumpIfNoLink", true);
}

// Part of main(): if the MS dashboard launched EvoX to show one of its own
// pages (LDT_LAUNCH_DASHBOARD with a reason), hand the request back to it.
static void CheckLaunchMsDash()
{
	PLAUNCH_DATA_PAGE page = LaunchDataPage;
	DebugPrintf("Main : Check Launch msdash!!\n\r");
	// try {
	g_ini->Lock();
	strcpy(g_msDashPath, "c:\\msxboxdash.xbe");
	char *value = strtok(g_ini->GetString("Misc", "MSDashBoard", "c:\\msxboxdash.xbe"), "\"");
	if (value != NULL)
		strcpy(g_msDashPath, value);

	if (page != NULL && page->Header.dwLaunchDataType == LDT_LAUNCH_DASHBOARD)
	{
		LD_LAUNCH_DASHBOARD launchData[3072 / sizeof(LD_LAUNCH_DASHBOARD)];
		memcpy(launchData, page->LaunchData, sizeof(page->LaunchData));
		bool goToMsDash = true;
		if (launchData[0].dwReason == XLD_LAUNCH_DASHBOARD_SETTINGS && launchData[0].dwParameter1 == 1 &&
			page->Header.dwTitleId == 0)
			goToMsDash = ResetClockAndAskForMsDash();

		// Reasons 2 and up (save data, settings, music, ...) are pages of the
		// MS dashboard.
		if (launchData[0].dwReason != XLD_LAUNCH_DASHBOARD_MAIN_MENU && launchData[0].dwReason != 1 && goToMsDash)
		{
			FILE *file = fopen(g_msDashPath, "rb");
			if (file != NULL)
			{
				fclose(file);
				// (Fix: the original passes an uninitialized stack buffer as the
				// XBE name here. The path after "c:\" is the name on
				// Partition2, which is what it must have meant.)
				const char *xbe = g_msDashPath;
				if (_strnicmp(xbe, "c:\\", 3) == 0)
					xbe += 3;
				WriteTitleInfo(xbe, "\\Device\\Harddisk0\\Partition2", true, LDT_LAUNCH_DASHBOARD,
					page->Header.dwTitleId, launchData);
				char *separator = strrchr(LaunchDataPage->Header.szLaunchPath, ';');
				if (separator != NULL)
					*separator = '\\';
				g_ini->Unlock();
				HalReturnToFirmware(HalQuickRebootRoutine);
			}
		}
	}
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
}

// Part of main(): [Network]: writes the static or DHCP setup to the Xbox's
// network config.
static void SetupNetworkConfig()
{
	DebugPrintf("Main : Network Setup!!\n\r");
	// try {
	g_ini->Lock();
	g_networkSetupDelay = strtol(g_ini->GetString("Network", "SetupDelay", "0"), NULL, 10);
	if (g_ini->GetBool("Network", "SetupNetwork", false))
	{
		XNetLoadConfigParams(&g_netConfig);
		if (g_ini->GetBool("Network", "StaticIP", false))
		{
			g_netConfig.flags = XNET_CONFIG_STATIC;
			g_netConfig.v1Ip = g_netConfig.v2Ip = inet_addr(g_ini->GetString("Network", "Ip", "192.168.0.2"));
			g_netConfig.v1Gateway = g_netConfig.v2Gateway =
				inet_addr(g_ini->GetString("Network", "Defaultgateway", "192.168.0.1"));
			g_netConfig.v1Subnet = g_netConfig.v2Subnet =
				inet_addr(g_ini->GetString("Network", "Subnetmask", "255.255.255.0"));
			g_netConfig.v1Dns1 = g_netConfig.v2Dns1 = inet_addr(g_ini->GetString("Network", "DNS1", "0.0.0.0"));
			g_netConfig.v1Dns2 = g_netConfig.v2Dns2 = inet_addr(g_ini->GetString("Network", "DNS2", "0.0.0.0"));
		}
		else
		{
			// Quirk: only the V1 addresses are cleared for DHCP.
			g_netConfig.v1Ip = 0;
			g_netConfig.v1Subnet = 0;
			g_netConfig.v1Gateway = 0;
			g_netConfig.v1Dns1 = 0;
			g_netConfig.v1Dns2 = 0;
			g_netConfig.flags = 0;
		}
		XNetSaveConfigParams(&g_netConfig);
	}
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
}

// Part of main(): [Misc] and [IGR].
static void ReadMiscSettings()
{
	// try {
	g_ini->Lock();
	g_igrEnabled = g_ini->GetBool("Misc", "IGR", false);
	g_tsrType = strtol(g_ini->GetString("Misc", "TSR_Type", "1"), NULL, 10);
	g_useItems = g_ini->GetBool("Misc", "UseItems", false);

	g_tsrParams.buttonsDigital = 0;
	g_tsrParams.buttonsAnalog = 0;
	if (g_ini->GetBool("IGR", "Start_Button", true))
		g_tsrParams.buttonsDigital |= XINPUT_GAMEPAD_START;
	if (g_ini->GetBool("IGR", "Back_Button", true))
		g_tsrParams.buttonsDigital |= XINPUT_GAMEPAD_BACK;
	if (g_ini->GetBool("IGR", "L_Trig", true))
		g_tsrParams.buttonsAnalog |= 0x40;
	if (g_ini->GetBool("IGR", "R_Trig", true))
		g_tsrParams.buttonsAnalog |= 0x80;
	if (g_ini->GetBool("IGR", "White_Button", false))
		g_tsrParams.buttonsAnalog |= 0x20;
	if (g_ini->GetBool("IGR", "Black_Button", false))
		g_tsrParams.buttonsAnalog |= 0x10;
	if (g_ini->GetBool("IGR", "A_Button", false))
		g_tsrParams.buttonsAnalog |= 0x01;
	if (g_ini->GetBool("IGR", "B_Button", false))
		g_tsrParams.buttonsAnalog |= 0x02;
	if (g_ini->GetBool("IGR", "X_Button", false))
		g_tsrParams.buttonsAnalog |= 0x04;
	if (g_ini->GetBool("IGR", "Y_Button", false))
		g_tsrParams.buttonsAnalog |= 0x08;

	g_fahrenheit = g_ini->GetBool("Misc", "Fahrenheit", false);
	// Quirk: UseItems is read twice; this second read (default yes) wins.
	g_useItems = g_ini->GetBool("Misc", "UseItems", true);
	// Quirk: the original's default here is the wide string L"5", which reads
	// as "5" through a char pointer.
	g_screenSaverMinutes = strtol(g_ini->GetString("Misc", "ScreenSaver", "5"), NULL, 10);
	g_shadeLevel = strtol(g_ini->GetString("Misc", "ShadeLevel", "90"), NULL, 10);
	if ((unsigned)g_shadeLevel > 100)
		g_shadeLevel = 100;
	g_screenSaverDue = 60000 * g_screenSaverMinutes + KeTickCount;
	g_chameleonLed = strtol(g_ini->GetString("Misc", "ChameleonLed", "15"), NULL, 10);
	// Quirk: written to the Chameleon's port whether one was found or not.
	ChameleonSetLed(g_chameleonLed != 0);
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
}

// Part of main(): XNet and Winsock, unless [Network] SkipIfNoLink and there's
// no cable. [Network] SetupDelay waits before and after each step.
static void StartNetwork()
{
	// try {
	if (g_ini->GetBool("Network", "SkipIfNoLink", false) && XNetGetEthernetLinkStatus() == 0)
	{
		DebugPrintf("Main : No Link\n\r");
		g_networkUp = false;
		return;
	}
	DebugPrintf("Main : Start the network service!!\n\r");
	XNetStartupParams params = {};
	params.cfgSizeOfStruct = sizeof(params);
	params.cfgFlags = XNET_STARTUP_BYPASS_SECURITY;
	params.cfgSockMaxSockets = 0xFF;
	if (g_networkSetupDelay != 0)
		Sleep(g_networkSetupDelay);
	DebugPrintf("Main : XNetStartup %d\n\r", XNetStartup(&params));
	if (g_networkSetupDelay != 0)
		Sleep(g_networkSetupDelay);
	WSADATA wsaData;
	DebugPrintf("Main : WSAStartup %d\n\r", WSAStartup(MAKEWORD(2, 2), &wsaData));
	if (g_networkSetupDelay != 0)
		Sleep(g_networkSetupDelay);
	g_networkUp = true;
	// } catch (...) { DebugPrintf("Main : Error starting the network service!!\n\r"); }
}

// 0x00024220
void __cdecl main()
{
	DebugPrintf("\n\r\n\nMain : Start!\n\r");
	DetectXboxVersion();
	DebugPrintf("Main : Fill!\n\r");
	RestoreRegisterBlock();
	DebugPrintf("Main : Done!\n\r");

	// try {
	// Q: is the folder evoxdash.xbe was started from.
	strncpy(g_dashRoot, XeImageFileName->Buffer, XeImageFileName->Length);
	char *slash = strrchr(g_dashRoot, '\\');
	if (slash != NULL)
		*slash = 0;
	DebugPrintf("Main : dash root %s\n\r", g_dashRoot);
	RtlInitAnsiString(&g_dashRootString, g_dashRoot);
	IoCreateSymbolicLink(&g_qDriveLink, &g_dashRootString);
	// Quirk: no length check against the 0x80-byte field.
	strncpy(g_tsrParams.imageFileName, XeImageFileName->Buffer, XeImageFileName->Length);
	// } catch (...) {
	//     DebugPrintf("Main :  XeImageFileName->Buffer ! crash\n\r");
	//     DebugPrintf("Main :  XeImageFileName->Buffer = %08x\n\r", XeImageFileName->Buffer);
	//     DebugPrintf("Main :  XeImageFileName->Buffer -> %s\n\r", XeImageFileName->Buffer);
	//     for (;;) ;
	// }

	g_ini = new CIniFile;
	if (_stricmp(g_dashRoot, "\\Device\\CdRom0") == 0)
	{
		g_ini->m_writable = false;
		g_runningFromDvd = true;
	}
	DebugPrintf("Main : Load q:\\evox.ini\n\r");
	g_ini->Load("q:\\evox.ini");
	DebugPrintf("Main : Init Hdd!!\n\r");
	InitHdd();

	CheckLaunchMsDash();

	// try {
	DWORD launchDataType = 0;
	LAUNCH_DATA launchData;
	DebugPrintf("Main : Check LaunchInfo\n");
	if (XGetLaunchInfo(&launchDataType, &launchData) != ERROR_SUCCESS)
	{
		DebugPrintf("Main : No LaunchInfo\n");
	}
	else
	{
		DebugPrintf("Main : %08x\n", launchDataType);
		if (launchDataType == 3)
			DebugPrintf("Main Debug : %s\n", (const char *)&launchData);
	}
	// } catch (...) { g_ini->Unlock(); }   (Quirk: unlocks a lock it doesn't hold)

	DebugPrintf("Main : Check for Chameleon!!\n\r");
	if (ChameleonRead(0) == 0xAA)
	{
		g_chameleonFound = true;
		g_chameleonPort = (ChameleonRead(1) & 0x43) | 4;
		DebugPrintf("Main : Chameleon found :o) %02x!!\n\r", g_chameleonPort);
	}

	SetupNetworkConfig();
	ReadMiscSettings();
	StartNetwork();

	CEvoxApp app;
	DebugPrintf("Main : OpenX_Dash.Create\n\r");
	if (app.Create() == S_OK)
	{
		DebugPrintf("Main : OK\n\r");
		// try {
		g_ini->Lock();
		DebugPrintf("Main : Start Telnet\n\r");
		// The server object is never freed or kept: it lives until the reboot.
		if (g_ini->GetBool("Telnet", "enable", true))
			new CTelnetServer;
		DebugPrintf("Main : OK\n\r");
		g_ini->Unlock();
		// } catch (...) { g_ini->Unlock(); DebugPrintf("Main : Fail\n\r"); }

		// try {
		DebugPrintf("Main : OpenX_Dash.Run\n\r");
		app.Run();
		DebugPrintf("Main : OpenX_Dash.Run - return\n\r");
		D3DDevice_PersistDisplay();
		DebugPrintf("Main : PersistDisplay\n\r");
		app.Destroy();
		DebugPrintf("Main : Dash.Destroy\n\r");
		if (g_chameleonFound)
			ChameleonSetLed(false);
		// } catch (...) { HalReturnToFirmware(HalHaltRoutine); }   (the handler's tail is 0x00024DDF)
	}

	if (app.m_launchPending)
	{
		StopNetwork();
		DebugPrintf("Main : Done\n\r");
		DebugPrintf("Main : Check InsIGR\n\r");
		if (g_tsrType != 0)
		{
			g_tsrParams.igr = g_launchIgr;
			DebugPrintf("Main : InsIGR\n\r");
			BYTE region = g_gameRegionOverride;
			if (region == 0)
				region = (BYTE)strtol(g_ini->GetString("Misc", "GameRegion", "0"), NULL, 10);
			g_tsrParams.gameRegion = region;
			InstallInGameModule();
		}
		LaunchPendingTitle();
	}
	// (The original destroys app here, then halts.)
	HalReturnToFirmware(HalHaltRoutine);
}
