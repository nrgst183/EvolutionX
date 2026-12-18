// The settings screen (0x0001A150-0x0001C88F): a list of entries built from
// evox.ini and the info texts, edited with a yes/no dialog or an on-screen
// keyboard, and written back by "Save And Exit". A trainer's options use the
// same screen.
#include "app/App.h"
#include "app/Globals.h"
#include "common/IniFile.h"
#include "hw/Hardware.h"
#include "hw/Hdd.h"
#include "ui/Draw.h"
#include "ui/Info.h"
#include "ui/Menus.h"
#include "ui/Screens.h"
#include "ui/SkinText.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// SettingEntry::type
enum
{
	SETTING_YES_NO = 0,
	SETTING_ADDRESS = 1,        // edited with the keyboard, like text
	SETTING_TEXT = 2,
	SETTING_CHOICE = 3,         // value is an index into choices
	SETTING_SAVE_AND_EXIT = 16,
	SETTING_EXIT = 17,
	SETTING_SAVE_TRAINER = 18,
	SETTING_INFO = 128,         // shows text, not editable
	SETTING_HEADING = 192,
	SETTING_KIND_MASK = 0xC0,
};

struct SettingEntry             // 16 bytes
{
	const wchar_t *label;
	char *value;                // the INI value (or, for a choice, the index)
	const void *text;           // the info text (wide), or a choice's list
	DWORD type;
};

#define MAX_SETTINGS 200
static SettingEntry g_settings[MAX_SETTINGS];   // 0x003F88B8
static int g_settingCount;                       // 0x003F9738
#define VISIBLE_ROWS 13

// A choice's index lives in the entry's value field.
static int &ChoiceOf(SettingEntry &entry)
{
	return *(int *)&entry.value;
}

// The value buffers (separate globals in the original, 0x100 bytes each).
static struct
{
	char setupNetwork[0x100], staticIp[0x100], ip[0x100], subnet[0x100], gateway[0x100];
	char dns1[0x100], dns2[0x100], setupDelay[0x100], skipIfNoLink[0x100];
	char ftpEnable[0x100], ftpPassword[0x100], telnetEnable[0x100];
	char rdtoolsEnable[0x100], rdtoolsName[0x100];
	char jumpToMsDash[0x100], jumpIfNoLink[0x100], use24[0x100], swapDate[0x100], sntpServer[0x100];
	char fahrenheit[0x100], autoLaunchGames[0x100], autoLaunchDvd[0x100], autoLaunchAudio[0x100];
	char useFDrive[0x100], useGDrive[0x100], useItems[0x100], screenSaver[0x100], shadeLevel[0x100];
	char igr[0x100];
} g_values;

// A trainer's options: names, and "Yes"/"No" for each.
static wchar_t g_trainerTitle[0x100];           // 0x003D85B8
static wchar_t g_trainerLines[0x40][0x100];     // 0x003D87B8
static char g_trainerValues[0x41][16];          // 0x00479E48 ([0] is "Enable")

// 0x00094D88, 0x00094DA0
static const wchar_t *const g_gameRegions[] = {L"Default", L"Auto", L"North America (NTSC)", L"Japan (NTSC)",
	L"Rest of world (PAL)", NULL};
static const wchar_t *const g_tsrTypes[] = {L"Disabled", L"Normal", L"Debug", NULL};

// The dialogs: a box with a title, an optional text field, and up to 3 rows
// of 14 keys.
struct DialogKey                // 28 bytes
{
	const wchar_t *label;
	DWORD exists;
	DWORD action;               // KEY_*, or 0: type the label
	float x, y, w, h;           // within the dialog
};
enum { KEY_TYPE = 0, KEY_DELETE = 0x20, KEY_DONE = 0x21, KEY_YES = 0x22, KEY_NO = 0x23 };

struct Dialog
{
	float x, y, w, h;
	DWORD unknown10;
	wchar_t *edit;              // the text field, or NULL
	DialogKey keys[3][14];
};

static wchar_t g_editText[0x100] = L"Edit";      // 0x00094DB0

// 0x00095660
static Dialog g_yesNoDialog = {102, 160, 436, 75, 0, NULL, {{
	{L"Yes", 1, KEY_YES, 10, 10, 196, 24},
	{L"No", 1, KEY_NO, 228, 10, 196, 24},
}}};

// 0x000951B0
static Dialog g_keyboardDialog = {102, 160, 436, 160, 0x7F304, g_editText, {
	{
		{L"A", 1, 0, 10, 10, 24, 24}, {L"B", 1, 0, 38, 10, 24, 24}, {L"C", 1, 0, 66, 10, 24, 24},
		{L"D", 1, 0, 94, 10, 24, 24}, {L"E", 1, 0, 122, 10, 24, 24}, {L"F", 1, 0, 150, 10, 24, 24},
		{L"G", 1, 0, 178, 10, 24, 24}, {L"H", 1, 0, 206, 10, 24, 24}, {L"I", 1, 0, 234, 10, 24, 24},
		{L"1", 1, 0, 290, 10, 24, 24}, {L"2", 1, 0, 318, 10, 24, 24}, {L"3", 1, 0, 346, 10, 24, 24},
		{L"0", 1, 0, 374, 10, 24, 24}, {L".", 1, 0, 402, 10, 24, 24},
	},
	{
		{L"J", 1, 0, 10, 38, 24, 24}, {L"K", 1, 0, 38, 38, 24, 24}, {L"L", 1, 0, 66, 38, 24, 24},
		{L"M", 1, 0, 94, 38, 24, 24}, {L"N", 1, 0, 122, 38, 24, 24}, {L"O", 1, 0, 150, 38, 24, 24},
		{L"P", 1, 0, 178, 38, 24, 24}, {L"Q", 1, 0, 206, 38, 24, 24}, {L"R", 1, 0, 234, 38, 24, 24},
		{L"4", 1, 0, 290, 38, 24, 24}, {L"5", 1, 0, 318, 38, 24, 24}, {L"6", 1, 0, 346, 38, 24, 24},
		{L"Del", 1, KEY_DELETE, 374, 38, 52, 24},
	},
	{
		{L"S", 1, 0, 10, 66, 24, 24}, {L"T", 1, 0, 38, 66, 24, 24}, {L"U", 1, 0, 66, 66, 24, 24},
		{L"V", 1, 0, 94, 66, 24, 24}, {L"W", 1, 0, 122, 66, 24, 24}, {L"X", 1, 0, 150, 66, 24, 24},
		{L"Y", 1, 0, 178, 66, 24, 24}, {L"Z", 1, 0, 206, 66, 24, 24}, {L"_", 1, 0, 234, 66, 24, 24},
		{L"7", 1, 0, 290, 66, 24, 24}, {L"8", 1, 0, 318, 66, 24, 24}, {L"9", 1, 0, 346, 66, 24, 24},
		{L"Done", 1, KEY_DONE, 374, 66, 52, 24},
	},
}};

static Dialog *g_dialog = &g_keyboardDialog;    // 0x00095B10
static bool g_dialogOpen;                       // 0x0047BF34
static int g_dialogRow;                         // 0x0047BF28
static int g_dialogColumn;                      // 0x0047BF2C
static int g_cooldown;                          // 0x0047BF24 frames until input is taken again
static DWORD g_caretBlink;                      // 0x0047BF30

#define REMOTE_KEY_DOWN_FAST 28
#define REMOTE_KEY_UP_FAST 29
#define REMOTE_KEY_DOWN 32
#define REMOTE_KEY_UP 34
#define REMOTE_KEY_BACK 39
#define REMOTE_KEY_LEFT 86
#define REMOTE_KEY_RIGHT 87
#define REMOTE_KEY_REPEAT_DOWN 88
#define REMOTE_KEY_REPEAT_UP 89
#define REMOTE_KEY_SELECT 244

static void ResetScreenSaver()
{
	g_screenSaverDue = 60000 * g_screenSaverMinutes + KeTickCount;
}

static int g_entry;     // (BuildSettingsScreen's cursor into g_settings)

static void Add(const wchar_t *label, char *value, const void *text, DWORD type)
{
	g_settings[g_entry].label = label;
	g_settings[g_entry].value = value;
	g_settings[g_entry].text = text;
	g_settings[g_entry].type = type;
	g_entry++;
}

static void AddHeading(const wchar_t *label)
{
	Add(label, (char *)"", NULL, SETTING_HEADING);
}

static void AddInfo(const wchar_t *label, const wchar_t *text)
{
	Add(label, NULL, text, SETTING_INFO);
}

// An INI value copied into buffer, as an entry.
static void AddValue(const wchar_t *label, char *buffer, const char *section, const char *key, const char *def,
	DWORD type)
{
	strcpy(buffer, g_ini->GetString(section, key, def));
	Add(label, buffer, NULL, type);
}

// 0x0001A150
void BuildSettingsScreen(CEvoxApp *app)
{
	memset(g_settings, 0, sizeof(g_settings));
	g_entry = 0;
	// try {
	g_ini->Lock();
	AddHeading(L"Network");
	AddInfo(L"Type", g_textNetMode);
	AddInfo(L"IP", g_textIp);
	AddInfo(L"Line Status", g_textLinkSpeed);
	AddInfo(L"Ethernet MAC address", g_textMac);
	AddValue(L"Setup Network", g_values.setupNetwork, "Network", "SetupNetwork", "No", SETTING_YES_NO);
	AddValue(L"Use Static IP", g_values.staticIp, "Network", "StaticIP", "No", SETTING_YES_NO);
	AddValue(L"IP", g_values.ip, "Network", "Ip", "192.168.0.2", SETTING_ADDRESS);
	AddValue(L"Subnetmask", g_values.subnet, "Network", "Subnetmask", "255.255.255.0", SETTING_ADDRESS);
	AddValue(L"DefaultGateway", g_values.gateway, "Network", "Defaultgateway", "192.168.0.1", SETTING_ADDRESS);
	AddValue(L"DNS", g_values.dns1, "Network", "DNS1", "0.0.0.0", SETTING_ADDRESS);
	AddValue(L"DNS", g_values.dns2, "Network", "DNS2", "0.0.0.0", SETTING_ADDRESS);
	AddValue(L"Setup Delay", g_values.setupDelay, "Network", "SetupDelay", "0", SETTING_ADDRESS);
	AddValue(L"Skip Setup If No Link", g_values.skipIfNoLink, "Network", "SkipIfNoLink", "No", SETTING_YES_NO);

	AddHeading(L"Harddisk");
	Add(L"Security", NULL, g_textHddSecurity, SETTING_INFO);
	AddInfo(L"Free Space on C:", g_textSpaceC);
	AddInfo(L"Free Space on E:", g_textSpaceE);
	if (g_hasFDrive)
		AddInfo(L"Free Space on F:", g_textSpaceF);
	if (g_hasGDrive)
		AddInfo(L"Free Space on G:", g_textSpaceG);
	AddInfo(L"Free Space on X:", g_textSpaceX);
	AddInfo(L"Free Space on Y:", g_textSpaceY);
	AddInfo(L"Free Space on Z:", g_textSpaceZ);

	AddHeading(L"BIOS");
	AddInfo(L"BIOS Version", g_textBiosVersion);
	AddInfo(L"Kernel Version", g_textKernelVersion);
	AddInfo(L"Xbox Hardware Info", g_textHardware);

	AddHeading(L"FTP");
	AddValue(L"Enable", g_values.ftpEnable, "FTP", "Enable", "Yes", SETTING_YES_NO);
	AddValue(L"Password", g_values.ftpPassword, "FTP", "Password", "xbox", SETTING_TEXT);
	AddHeading(L"Telnet");
	AddValue(L"Enable", g_values.telnetEnable, "TELNET", "Enable", "Yes", SETTING_YES_NO);
	AddHeading(L"RDTools");
	AddValue(L"Enable", g_values.rdtoolsEnable, "RDTOOLS", "Enable", "Yes", SETTING_YES_NO);
	AddValue(L"Name", g_values.rdtoolsName, "RDTOOLS", "Name", "EvoX", SETTING_TEXT);

	AddHeading(L"Clock");
	AddValue(L"Jump To Ms Dash", g_values.jumpToMsDash, "Clock", "JumpToMsDash", "No", SETTING_YES_NO);
	AddValue(L"Jump If No Link", g_values.jumpIfNoLink, "Clock", "JumpIfNoLink", "Yes", SETTING_YES_NO);
	AddValue(L"24 hour", g_values.use24, "Clock", "use24", "Yes", SETTING_YES_NO);
	AddValue(L"SwapDate", g_values.swapDate, "Clock", "SwapDate", "No", SETTING_YES_NO);
	AddValue(L"SNTP Server", g_values.sntpServer, "Clock", "SNTP_Server", "0.0.0.0", SETTING_TEXT);

	AddHeading(L"Video");
	const wchar_t *standard;
	switch (XGetVideoStandard())
	{
	case XC_VIDEO_STANDARD_NTSC_M:
		standard = L"NTSC - North America";
		break;
	case XC_VIDEO_STANDARD_NTSC_J:
		standard = L"NTSC - Japan";
		break;
	case XC_VIDEO_STANDARD_PAL_I:
		standard = L"PAL";
		break;
	default:
		standard = L"Unknown";
		break;
	}
	Add(L"Video Standard", (char *)"", standard, SETTING_INFO);
	app->m_gameRegionChoice = &ChoiceOf(g_settings[g_entry]);
	*app->m_gameRegionChoice = strtol(g_ini->GetString("Misc", "GameRegion", "0"), NULL, 10);
	if (*app->m_gameRegionChoice >= 5)
		*app->m_gameRegionChoice = 0;
	g_settings[g_entry].label = L"Game Region";
	g_settings[g_entry].text = g_gameRegions;
	g_settings[g_entry].type = SETTING_CHOICE;
	g_entry++;

	AddHeading(L"Misc");
	AddInfo(L"M/B Temp", g_textTemp1);
	AddInfo(L"CPU Temp", g_textTemp2);
	AddInfo(L"HDD Temp", g_textTemp3);
	AddInfo(L"Dash Version", g_textVersion);
	AddValue(L"Fahrenheit", g_values.fahrenheit, "Misc", "Fahrenheit", "No", SETTING_YES_NO);
	AddValue(L"Auto Launch Games", g_values.autoLaunchGames, "Misc", "AutoLaunchGames", "Yes", SETTING_YES_NO);
	AddValue(L"Auto Launch DVD", g_values.autoLaunchDvd, "Misc", "AutoLaunchDVD", "Yes", SETTING_YES_NO);
	AddValue(L"Auto Launch Audio", g_values.autoLaunchAudio, "Misc", "AutoLaunchAudio", "Yes", SETTING_YES_NO);
	AddValue(L"Use F Drive", g_values.useFDrive, "Misc", "UseFDrive", "No", SETTING_YES_NO);
	AddValue(L"Use G Drive", g_values.useGDrive, "Misc", "UseGDrive", "No", SETTING_YES_NO);
	AddValue(L"Use Items.txt", g_values.useItems, "Misc", "UseItems", "Yes", SETTING_YES_NO);
	// Quirk: the default is the wide string L"5" (reads as "5").
	AddValue(L"Screen Saver", g_values.screenSaver, "Misc", "ScreenSaver", "5", SETTING_TEXT);
	AddValue(L"Shade Level", g_values.shadeLevel, "Misc", "ShadeLevel", "90", SETTING_TEXT);
	app->m_tsrTypeChoice = &ChoiceOf(g_settings[g_entry]);
	*app->m_tsrTypeChoice = strtol(g_ini->GetString("Misc", "TSR_Type", "1"), NULL, 10);
	if (*app->m_tsrTypeChoice >= 3)
		*app->m_tsrTypeChoice = 0;
	g_settings[g_entry].label = L"TSR";
	g_settings[g_entry].text = g_tsrTypes;
	g_settings[g_entry].type = SETTING_CHOICE;
	g_entry++;
	AddValue(L"In Game Reset", g_values.igr, "Misc", "IGR", "No", SETTING_YES_NO);

	if (ChameleonRead(0) == 0xAA)
	{
		AddHeading(L"Chameleon Adapter");
		AddInfo(L"Raw", g_chameleonPortText);
		AddInfo(L"Switch 1", g_chameleonSwitches1);
		AddInfo(L"Switch 2", g_chameleonSwitches2);
		AddInfo(L"Mode", g_chameleonModeText);
		AddInfo(L"Current Bank", g_chameleonBankText);
	}
	AddHeading(L"Exit");
	if (g_ini->m_writable)
		Add(L"Save And Exit", (char *)"", NULL, SETTING_SAVE_AND_EXIT);
	Add(L"Exit", (char *)"", NULL, SETTING_EXIT);
	g_settingCount = g_entry;
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
}

// 0x0001B440
static void SaveSettings(CEvoxApp *app)
{
	char number[0x80];
	// try {
	g_ini->Lock();
	g_ini->SetValue("Network", "SetupNetwork", g_values.setupNetwork);
	g_ini->SetValue("Network", "StaticIP", g_values.staticIp);
	g_ini->SetValue("Network", "Ip", g_values.ip);
	g_ini->SetValue("Network", "Subnetmask", g_values.subnet);
	g_ini->SetValue("Network", "Defaultgateway", g_values.gateway);
	g_ini->SetValue("Network", "DNS1", g_values.dns1);
	g_ini->SetValue("Network", "DNS2", g_values.dns2);
	g_ini->SetValue("Network", "SetupDelay", g_values.setupDelay);
	g_ini->SetValue("Network", "SkipIfNoLink", g_values.skipIfNoLink);
	g_ini->SetValue("FTP", "Enable", g_values.ftpEnable);
	g_ini->SetValue("FTP", "Password", g_values.ftpPassword);
	g_ini->SetValue("Telnet", "Enable", g_values.telnetEnable);
	g_ini->SetValue("RDTOOLS", "Enable", g_values.rdtoolsEnable);
	g_ini->SetValue("RDTOOLS", "Name", g_values.rdtoolsName);
	g_ini->SetValue("Clock", "JumpToMsDash", g_values.jumpToMsDash);
	g_ini->SetValue("Clock", "JumpIfNoLink", g_values.jumpIfNoLink);
	g_ini->SetValue("Clock", "Use24", g_values.use24);
	g_ini->SetValue("Clock", "SwapDate", g_values.swapDate);
	g_ini->SetValue("Clock", "SNTP_Server", g_values.sntpServer);
	sprintf(number, "%d", *app->m_gameRegionChoice);
	g_ini->SetValue("Misc", "GameRegion", number);
	g_ini->SetValue("Misc", "Fahrenheit", g_values.fahrenheit);
	g_ini->SetValue("Misc", "AutoLaunchGames", g_values.autoLaunchGames);
	g_ini->SetValue("Misc", "AutoLaunchDVD", g_values.autoLaunchDvd);
	g_ini->SetValue("Misc", "AutoLaunchAudio", g_values.autoLaunchAudio);
	g_ini->SetValue("Misc", "UseFDrive", g_values.useFDrive);
	g_ini->SetValue("Misc", "UseGDrive", g_values.useGDrive);
	g_ini->SetValue("Misc", "UseItems", g_values.useItems);
	g_ini->SetValue("Misc", "ScreenSaver", g_values.screenSaver);
	g_ini->SetValue("Misc", "ShadeLevel", g_values.shadeLevel);
	sprintf(number, "%d", *app->m_tsrTypeChoice);
	g_ini->SetValue("Misc", "TSR_Type", number);
	g_ini->SetValue("Misc", "IGR", g_values.igr);
	g_ini->Save();
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
	// (Nothing is applied now: the new values take effect at the next start.)
}

// 0x0001B130
void OpenTrainerOptions(CEvoxApp *app, const char *trainerField)
{
	Trainer *trainer = (Trainer *)trainerField;
	memset(g_settings, 0, sizeof(g_settings));
	app->m_trainer = trainer;
	BYTE *data = trainer->data;
	const DWORD *strings = ETM_STRINGS(data);
	const BYTE *flags = ETM_OPTION_FLAGS(data);
	swprintf(g_trainerTitle, 0x100, L"%hs", (const char *)data + strings[0]);
	int options = 0;
	for (const DWORD *name = strings + 2; *name != 0; name++)
		swprintf(g_trainerLines[options++], 0x100, L"%hs", (const char *)data + *name);
	app->m_settingsTitle = g_trainerTitle;

	strcpy(g_trainerValues[0], ETM_ENABLED(data) ? "Yes" : "No");
	g_settings[0].label = L"Enable";
	g_settings[0].value = g_trainerValues[0];
	g_settings[0].type = SETTING_YES_NO;
	app->m_trainerOptions = options;
	int entry = 1;
	for (; entry < options + 1; entry++)
	{
		strcpy(g_trainerValues[entry], flags[entry - 1] ? "Yes" : "No");
		g_settings[entry].label = g_trainerLines[entry - 1];
		g_settings[entry].value = g_trainerValues[entry];
		g_settings[entry].type = SETTING_YES_NO;
	}
	g_settings[entry].label = L"Save And Exit";
	g_settings[entry].value = (char *)"";
	g_settings[entry].type = SETTING_SAVE_TRAINER;
	entry++;
	// The trainer's comment lines, as headings below.
	int line = options;
	for (const char *text = (const char *)data + strings[1]; *text != 0; text += strlen(text) + 1)
	{
		swprintf(g_trainerLines[line], 0x100, L"%hs", text);
		g_settings[entry].label = g_trainerLines[line++];
		g_settings[entry].type = SETTING_HEADING;
		entry++;
	}
	g_settingCount = entry;
}

// 0x0001B380: the options back into the .etm (in memory and on disk).
static void SaveTrainerOptions(CEvoxApp *app)
{
	BYTE *data = app->m_trainer->data;
	BYTE *flags = (BYTE *)ETM_OPTION_FLAGS(data);
	ETM_ENABLED(data) = _stricmp(g_trainerValues[0], "No") != 0;
	for (int i = 1; i < app->m_trainerOptions + 1; i++)
		flags[i - 1] = _stricmp(g_trainerValues[i], "No") != 0;
	FILE *file = fopen(app->m_trainer->path, "wb");
	if (file == NULL)
		return;
	fwrite(data, 1, ETM_SIZE(data), file);
	fclose(file);
}

static SettingEntry &Selected(CEvoxApp *app)
{
	return g_settings[app->m_settingsTop + app->m_settingsRow];
}

static DWORD Alpha(CEvoxApp *app, double scale)
{
	return (DWORD)(app->m_settingsAlpha * scale) << 24;
}

static DWORD HalfWhite(CEvoxApp *app)
{
	return ((DWORD)(app->m_settingsAlpha / 2) << 24) | 0xFFFFFF;
}

// The list's drawing.
static void DrawList(CEvoxApp *app)
{
	DWORD alpha = (DWORD)app->m_settingsAlpha << 24;
	DrawRect(80.0f, 60.0f, 560.0f, 406.0f, Alpha(app, 0.6) | 0x80, HalfWhite(app));
	DrawRect(84.0f, 64.0f, 556.0f, 88.0f, Alpha(app, 0.3) | 0x80, HalfWhite(app));
	app->m_font.Begin();
	app->m_font.DrawText(320.0f, 64.0f, alpha | 0xFFFFFF,
		app->m_settingsFromMenu ? L"Settings / Info" : app->m_settingsTitle, FONT_CENTER_X);
	float barY = 24.0f * app->m_settingsRow + 90.0f;
	DrawRect(94.0f, barY + 2.0f, 546.0f, barY + 24.0f, Alpha(app, 0.5) | 0x8000, HalfWhite(app));

	float y = 90.0f;
	for (int i = app->m_settingsTop; i < app->m_settingsTop + VISIBLE_ROWS; i++, y += 24.0f)
	{
		const SettingEntry &entry = g_settings[i];
		DWORD color = 0xC0D0E0;
		if (entry.label != NULL)
		{
			switch (entry.type & SETTING_KIND_MASK)
			{
			case 0:
				color = 0xA0C0E0;
				app->m_font.DrawText(118.0f, y, alpha | color, entry.label, 0);
				break;
			case SETTING_INFO:
				color = 0x00D0E0;
				app->m_font.DrawText(118.0f, y, alpha | color, entry.label, 0);
				break;
			default:
				color = 0xC0D000;
				app->m_font.DrawText(320.0f, y, alpha | color, entry.label, FONT_CENTER_X);
				break;
			}
		}
		if ((entry.type & 0x3F) == SETTING_CHOICE)
		{
			const wchar_t *const *choices = (const wchar_t *const *)entry.text;
			app->m_font.DrawText(340.0f, y, color | alpha, choices[*(const int *)&entry.value], 0);
		}
		else if (entry.text != NULL)
		{
			app->m_font.DrawText(340.0f, y, color | alpha, (const wchar_t *)entry.text, 0);
		}
		else if (entry.value != NULL)
		{
			wchar_t wide[0x200];
			swprintf(wide, 0x200, L"%hs", entry.value);
			app->m_font.DrawText(340.0f, y, color | alpha, wide, 0);
		}
	}
	app->m_font.End();
}

// The open dialog's drawing.
static void DrawDialog(CEvoxApp *app)
{
	Dialog &d = *g_dialog;
	DWORD border = HalfWhite(app);
	DWORD alpha = (DWORD)app->m_settingsAlpha << 24;
	app->m_font.Begin();
	DrawRect(d.x, d.y, d.x + d.w, d.y + d.h, 0xFF000080, border);
	DrawRect(d.x + 4.0f, d.y + 4.0f, d.x + d.w - 4.0f, d.y + 28.0f, 0xFF000080, border);
	app->m_font.DrawText(d.x + d.w * 0.5f, d.y + 4.0f, alpha | 0xFFFFFF, Selected(app).label, FONT_CENTER_X);
	float y = d.y + 30.0f;
	if (d.edit != NULL)
	{
		DrawRect(d.x + 10.0f, y + 4.0f, d.x + d.w - 10.0f, y + 28.0f, 0xFF000080, border);
		app->m_font.DrawText(d.x + 12.0f, y + 4.0f, alpha | 0xFFFFFF, d.edit, 0);
		float width, height;
		app->m_font.GetTextExtent(d.edit, &width, &height, true);
		// The caret blinks: on for 15 frames of each 32.
		if ((g_caretBlink & 0x1F) < 15)
			DrawRect(width + d.x + 12.0f, y + 8.0f, width + d.x + 22.0f, y + 24.0f, 0xFFC0C0C0, 0xFFC0C0C0);
		y += 30.0f;
	}
	for (int row = 0; row < 3; row++)
	{
		for (int column = 0; column < 14; column++)
		{
			const DialogKey &key = d.keys[row][column];
			if (key.label == NULL)
				continue;
			DWORD fill = column == g_dialogColumn && row == g_dialogRow ? 0xFF008000 : 0xFF000080;
			DrawRect(d.x + key.x, y + key.y, d.x + key.x + key.w, y + key.y + key.h, fill, border);
			app->m_font.DrawText(d.x + key.x + key.w * 0.5f, y + key.y + key.h * 0.5f + 1.0f, 0xFFC0C0C0, key.label,
				FONT_CENTER_X | FONT_CENTER_Y);
		}
	}
	g_caretBlink++;
	app->m_font.End();
}

static bool KeyExists(int row, int column)
{
	return g_dialog->keys[row][column].exists != 0;
}

static void Backspace()
{
	size_t length = wcslen(g_dialog->edit);
	if (length != 0)
		g_dialog->edit[length - 1] = 0;
	g_caretBlink = 0;
}

static void Append(CEvoxApp *app, const wchar_t *text)
{
	float width, height;
	app->m_font.GetTextExtent(g_dialog->edit, &width, &height, true);
	if (g_dialog->w - 70.0f > width)
		wcscat(g_dialog->edit, text);
}

static void CloseDialog()
{
	g_dialogOpen = false;
	g_cooldown += 8;
}

// One step of the dialog's input. Returns false when it was closed this step
// (then the list's input runs too, as in the original).
static bool DialogInput(CEvoxApp *app)
{
	if (g_cooldown != 0)
	{
		g_cooldown--;
		return true;
	}
	WORD buttons = app->m_pad.state.wButtons;
	int remote = app->m_remoteKey;
	BYTE key = app->m_keyVirtual;
	if ((buttons & XINPUT_GAMEPAD_DPAD_DOWN) || remote == REMOTE_KEY_REPEAT_DOWN)
	{
		ResetScreenSaver();
		if (g_dialogColumn == 13)
			g_dialogColumn = 12;
		int row = g_dialogRow;
		do
			row = (row + 1) % 3;
		while (!KeyExists(row, g_dialogColumn));
		g_dialogRow = row;
		g_cooldown += 8;
	}
	if ((buttons & XINPUT_GAMEPAD_DPAD_UP) || remote == REMOTE_KEY_REPEAT_UP)
	{
		ResetScreenSaver();
		if (g_dialogColumn == 13)
			g_dialogColumn = 12;
		int row = g_dialogRow;
		do
			row = row != 0 ? row - 1 : 2;
		while (!KeyExists(row, g_dialogColumn));
		g_dialogRow = row;
		g_cooldown += 8;
	}
	if ((buttons & XINPUT_GAMEPAD_DPAD_RIGHT) || remote == REMOTE_KEY_RIGHT || key == VK_RIGHT)
	{
		ResetScreenSaver();
		int column = g_dialogColumn;
		do
			column = (column + 1) % 14;
		while (!KeyExists(g_dialogRow, column));
		g_dialogColumn = column;
		g_cooldown += 8;
	}
	if ((buttons & XINPUT_GAMEPAD_DPAD_LEFT) || remote == REMOTE_KEY_LEFT || key == VK_LEFT)
	{
		ResetScreenSaver();
		int column = g_dialogColumn;
		do
			column = column != 0 ? column - 1 : 13;
		while (!KeyExists(g_dialogRow, column));
		g_dialogColumn = column;
		g_cooldown += 8;
	}
	// Quirk: Y and N on the keyboard pick the first or second key, whatever
	// the dialog (Yes and No on the yes/no one).
	if (key == 'Y' || key == 'y')
	{
		ResetScreenSaver();
		g_dialogColumn = 0;
		g_cooldown += 8;
	}
	if (key == 'N' || key == 'n')
	{
		ResetScreenSaver();
		g_dialogColumn = 1;
		g_cooldown += 8;
	}
	if (app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_X] || key == VK_BACK)
	{
		ResetScreenSaver();
		if (g_dialog->edit != NULL)
			Backspace();
	}
	if (app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_Y])
	{
		ResetScreenSaver();
		if (g_dialog->edit != NULL)
		{
			g_dialog->edit[0] = 0;
			g_caretBlink = 0;
		}
	}
	if (app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_B] || key == VK_ESCAPE || remote == REMOTE_KEY_BACK)
	{
		ResetScreenSaver();
		CloseDialog();
	}
	// Typing on the keyboard: letters, digits and '.'.
	if (g_dialog != &g_yesNoDialog)
	{
		char c = app->m_keyAscii;
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.')
		{
			ResetScreenSaver();
			wchar_t typed[2] = {(wchar_t)c, 0};
			Append(app, typed);
		}
	}
	if (!app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_A] && remote != REMOTE_KEY_SELECT && key != VK_RETURN)
		return g_dialogOpen;

	ResetScreenSaver();
	const DialogKey &pressed = g_dialog->keys[g_dialogRow][g_dialogColumn];
	SettingEntry &entry = Selected(app);
	if (g_dialog->edit != NULL)
	{
		switch (pressed.action)
		{
		case KEY_DELETE:
			Backspace();
			return true;
		case KEY_DONE:
			sprintf(entry.value, "%ls", g_editText);
			CloseDialog();
			return false;
		case KEY_YES:
			strcpy(entry.value, "Yes");
			CloseDialog();
			return false;
		case KEY_NO:
			strcpy(entry.value, "No");
			CloseDialog();
			return false;
		default:
			Append(app, pressed.label);
			return true;
		}
	}
	if (pressed.action == KEY_YES)
	{
		strcpy(entry.value, "Yes");
		CloseDialog();
		return false;
	}
	if (pressed.action == KEY_NO)
	{
		strcpy(entry.value, "No");
		CloseDialog();
		return false;
	}
	return true;
}

// One step of the list's input.
static void ListInput(CEvoxApp *app)
{
	if (g_cooldown != 0)
	{
		g_cooldown--;
		return;
	}
	WORD buttons = app->m_pad.state.wButtons;
	int remote = app->m_remoteKey;
	BYTE key = app->m_keyVirtual;
	if ((buttons & XINPUT_GAMEPAD_BACK) || app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_B] || key == VK_BACK ||
		remote == REMOTE_KEY_BACK)
	{
		ResetScreenSaver();
		app->m_state = STATE_SETTINGS_FADE_IN;
	}
	if ((buttons & XINPUT_GAMEPAD_DPAD_DOWN) || key == VK_DOWN || remote == REMOTE_KEY_REPEAT_DOWN)
	{
		ResetScreenSaver();
		if (app->m_settingsTop + app->m_settingsRow + 1 != g_settingCount)
		{
			if (app->m_settingsRow < VISIBLE_ROWS - 1)
				app->m_settingsRow++;
			else
				app->m_settingsTop++;
			g_cooldown += 8;
		}
	}
	if ((buttons & XINPUT_GAMEPAD_DPAD_UP) || key == VK_UP || remote == REMOTE_KEY_REPEAT_UP)
	{
		ResetScreenSaver();
		if (app->m_settingsRow != 0)
		{
			app->m_settingsRow--;
			g_cooldown += 8;
		}
		else if (app->m_settingsTop != 0)
		{
			app->m_settingsTop--;
			g_cooldown += 8;
		}
	}
	if (!app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_A] && key != VK_RETURN && remote != REMOTE_KEY_SELECT)
		return;
	ResetScreenSaver();
	SettingEntry &entry = Selected(app);
	switch (entry.type)
	{
	case SETTING_YES_NO:
		g_dialog = &g_yesNoDialog;
		g_dialogOpen = true;
		g_cooldown += 8;
		g_dialogRow = 0;
		g_dialogColumn = _stricmp(entry.value, "yes") != 0;
		break;
	case SETTING_ADDRESS:
	case SETTING_TEXT:
		g_cooldown += 8;
		g_dialog = &g_keyboardDialog;
		g_dialogOpen = true;
		g_dialogColumn = 0;
		g_dialogRow = 0;
		swprintf(g_editText, 0x100, L"%hs", entry.value);
		break;
	case SETTING_CHOICE:
	{
		g_cooldown += 8;
		int &choice = ChoiceOf(entry);
		choice++;
		if (((const wchar_t *const *)entry.text)[choice] == NULL)
			choice = 0;
		break;
	}
	case SETTING_SAVE_AND_EXIT:
		SaveSettings(app);
		app->m_state = STATE_SETTINGS_FADE_IN;
		break;
	case SETTING_EXIT:
		app->m_state = STATE_SETTINGS_FADE_IN;
		break;
	case SETTING_SAVE_TRAINER:
		SaveTrainerOptions(app);
		app->m_state = STATE_SETTINGS_FADE_IN;
		break;
	}
}

// 0x0001B820
void DrawSettingsScreen(CEvoxApp *app)
{
	DrawList(app);
	if (g_dialogOpen)
		DrawDialog(app);
	if (app->m_state != STATE_SETTINGS_SHOWN)
		return;

	// As in the menu: the left trigger and the remote's keys take extra steps.
	int extraSteps = 0;
	if (!g_dialogOpen)
	{
		BYTE trigger = app->m_pad.state.bAnalogButtons[XINPUT_GAMEPAD_LEFT_TRIGGER];
		if (trigger != 0)
		{
			ResetScreenSaver();
			extraSteps = (int)(trigger * 0.02);
		}
		switch (app->m_remoteKey)
		{
		case REMOTE_KEY_DOWN_FAST:
			extraSteps = 8;
			app->m_remoteKey = REMOTE_KEY_REPEAT_DOWN;
			break;
		case REMOTE_KEY_UP_FAST:
			extraSteps = 8;
			app->m_remoteKey = REMOTE_KEY_REPEAT_UP;
			break;
		case REMOTE_KEY_DOWN:
			extraSteps = 2;
			app->m_remoteKey = REMOTE_KEY_REPEAT_DOWN;
			break;
		case REMOTE_KEY_UP:
			extraSteps = 2;
			app->m_remoteKey = REMOTE_KEY_REPEAT_UP;
			break;
		}
	}
	do
	{
		if (g_dialogOpen && DialogInput(app))
			continue;
		ListInput(app);
	} while (extraSteps-- != 0);
}
