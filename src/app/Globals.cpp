#include "app/Globals.h"

char g_dashRoot[0x208];
ANSI_STRING g_dashRootString;
bool g_runningFromDvd;
char g_msDashPath[0x208];

DWORD g_networkSetupDelay;
XNetConfigParams g_netConfig;
bool g_networkUp;
volatile bool g_stopNetwork;
volatile int g_networkThreads;

bool g_igrEnabled;
int g_tsrType;
bool g_useItems = true;
bool g_fahrenheit;
int g_screenSaverMinutes;
int g_shadeLevel = 90;
DWORD g_screenSaverDue;

TsrParams g_tsrParams;
bool g_launchIgr;
BYTE g_gameRegionOverride;

bool g_launchWithDebugData;
char g_launchDebugData[0x828];
char g_launchDevice[0x410];
char g_launchXbe[0x728];
bool g_launchKeepPath = true;
