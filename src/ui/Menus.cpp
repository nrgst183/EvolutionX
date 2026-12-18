#include "ui/Menus.h"
#include "app/App.h"
#include "app/Globals.h"
#include "app/State.h"
#include "ui/Info.h"
#include "common/Debug.h"
#include "common/IniFile.h"
#include "hw/Hardware.h"
#include "ui/Skin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The XBEs named by Item lines, so AutoAddItem doesn't list them again.
static char g_listedXbes[0x800][0x100];     // 0x003F9C48
static int g_listedXbeCount;                // 0x0047BC48

static char g_menuLineBuffer[0x200];        // 0x003D7A70

// The start of an XBE's header, then its certificate (0x0047BD20).
static BYTE g_xbeBuffer[0x200];

// The ID_ keywords (0x00094BB0): action (0: keep the one so far), data, flags.
static const struct
{
	const char *name;
	int action;
	DWORD data;
	DWORD flags;
} g_ids[] = {
	{"Full_Reboot", ACTION_FULL_REBOOT, 0, 0},
	{"Quick_Reboot", ACTION_QUICK_REBOOT, 0, 0},
	{"Power_Off", ACTION_POWER_OFF, 0, 0},
	{"Flash_Bios", ACTION_FLASH_BIOS, 0, 0},
	{"Launch_DVD", ACTION_LAUNCH_DVD, 0, 0},
	{"MS_Dash", ACTION_MS_DASH, 0, 0},
	{"Settings", ACTION_SETTINGS, 0, 0},
	{"Skins", ACTION_SKINS, 0, 0},
	{"Backup", ACTION_BACKUP, 0, 0},
	{"SwapStick", 0, 0, LAUNCH_SWAPSTICK_MOVE | LAUNCH_SWAPSTICK_PRESS},
	{"SwapStick_Move", 0, 0, LAUNCH_SWAPSTICK_MOVE},
	{"SwapStick_Press", 0, 0, LAUNCH_SWAPSTICK_PRESS},
	{"No_D_Mount", 0, 0, LAUNCH_NO_D_MOUNT},
	{"CMD", 0, 0, LAUNCH_CMD},
	{"Reg_NA", 0, 0, 0x1000},
	{"Reg_J", 0, 0, 0x2000},
	{"Reg_ROW", 0, 0, 0x3000},
	{"Trainer", ACTION_TRAINERS, 0, 0},
	{"Flash_Bios_File", ACTION_FLASH_BIOS_FILE, 0, 0},
	{"Chameleon_Release_D0", 0, 0, ITEM_CHAMELEON_RELEASE_D0},
	{"Chameleon_Bank_0", 0, 0, 4},
	{"Chameleon_Bank_1", 0, 0, 5},
	{"Chameleon_Bank_2", 0, 0, 6},
	{"Chameleon_Bank_3", 0, 0, 7},
	{"Chameleon_Mode_1", 0, 0, 0x20},
	{"Chameleon_Mode_2", 0, 0, 0x30},
	{"Chameleon_Mode_3", 0, 0, 0x28},
	{"Chameleon_Mode_4", 0, 0, 0x38},
};

// 0x00019AB0: an ID_ keyword (without "ID_"); false if unknown.
static bool LookupId(const char *name, int *action, DWORD *data, DWORD *flags)
{
	for (size_t i = 0; i < sizeof(g_ids) / sizeof(g_ids[0]); i++)
	{
		if (_stricmp(name, g_ids[i].name) != 0)
			continue;
		if (g_ids[i].action != 0)
			*action = g_ids[i].action;
		*data |= g_ids[i].data;
		*flags |= g_ids[i].flags;
		return true;
	}
	return false;
}

// 0x000199A0: tabs to spaces, and the line ends at a CR or LF.
static void CleanLine(char *line)
{
	for (char *p = line; *p != 0; p++)
	{
		if (*p == '\t')
			*p = ' ';
		else if (*p == '\r' || *p == '\n')
			*p = 0;
	}
}

// Whether flags' ID_Chameleon_Mode_n allows this item or section: only on a
// Chameleon in that mode.
static bool ChameleonModeAllows(DWORD flags)
{
	if (!(flags & ITEM_CHAMELEON_MODE_MASK))
		return true;
	return g_chameleonFound && ((flags >> 3) & 3) == ((ChameleonRead(1) >> 2) & 3);
}

static void ToWide(wchar_t *out, size_t size, const char *text)
{
	swprintf(out, size, L"%hs", text);
}

// 0x00018DC0
const wchar_t *GetXbeTitle(const char *path)
{
	FILE *file = fopen(path, "rb");
	if (file == NULL)
		return NULL;
	fread(g_xbeBuffer, 1, sizeof(g_xbeBuffer), file);
	DWORD base = *(DWORD *)(g_xbeBuffer + 0x104);
	DWORD certificate = *(DWORD *)(g_xbeBuffer + 0x118);
	fseek(file, certificate - base, SEEK_SET);
	fread(g_xbeBuffer, 1, sizeof(g_xbeBuffer), file);
	fclose(file);
	return (const wchar_t *)(g_xbeBuffer + 0x0C);   // the certificate's title name
}

// 0x000191B0: AutoAddItem folder: each default.xbe in folder's subfolders
// (and theirs, at depth 0), named by its title (or its folder's name if
// that's empty). With [Misc] UseItems the items found are written to
// q:\items.txt as Item lines.
static void AutoAddItem(CEvoxApp *app, CItemList *list, char *folder, int depth)
{
	size_t length = strlen(folder);
	if (length != 0 && folder[length - 1] == '\\')
		folder[length - 1] = 0;
	char pattern[0x200];
	strcpy(pattern, folder);
	strcat(pattern, "\\*.*");
	WIN32_FIND_DATAA find;
	HANDLE handle = FindFirstFileA(pattern, &find);
	if (handle == INVALID_HANDLE_VALUE)
		return;
	do
	{
		char path[0x200];
		strcpy(path, folder);
		strcat(path, "\\");
		strcat(path, find.cFileName);
		if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			if (depth != 1)
				AutoAddItem(app, list, path, depth + 1);
			continue;
		}
		if (_stricmp(find.cFileName, "default.xbe") != 0)
			continue;
		bool listed = false;
		for (int i = 0; i < g_listedXbeCount && !listed; i++)
			listed = _stricmp(path, g_listedXbes[i]) == 0;
		if (listed)
			continue;
		const wchar_t *title = GetXbeTitle(path);
		// (Fix: the original reads the title unchecked; a file that can't
		// be opened crashed it.)
		if (title != NULL && *title != 0)
		{
			list->Add(true, 1, ACTION_LAUNCH, title, path);
			if (app->m_itemsFile != NULL)
				fprintf(app->m_itemsFile, "Item \"%ls\",\"%s\"\r", title, path);
		}
		else
		{
			char copy[0x200];
			strcpy(copy, folder);
			const char *name = strrchr(copy, '\\') + 1;
			wchar_t wide[0x80];
			ToWide(wide, 0x80, name);
			list->Add(true, 1, ACTION_LAUNCH, wide, path);
			if (app->m_itemsFile != NULL)
				fprintf(app->m_itemsFile, "Item \"%s\",\"%s\"\r", name, path);
		}
	} while (FindNextFileA(handle, &find));
	FindClose(handle);
}

// 0x00019B20: one section of [Menu] into list, up to its closing brace;
// sections inside become submenus.
static void ParseMenu(CEvoxApp *app, CItemList *list)
{
	g_menuLineBuffer[0] = 0;
	for (app->m_menuLine = g_ini->NextLine(); app->m_menuLine != NULL; app->m_menuLine = g_ini->NextLine())
	{
		strcpy(g_menuLineBuffer, app->m_menuLine);
		CleanLine(g_menuLineBuffer);
		if (!ParseLine(app, g_menuLineBuffer))
			continue;
		char first = app->m_tokens[0][0];
		if (first == '#' || first == ';' || first == '{')
			continue;
		if (first == '}')
			break;

		if (_stricmp(app->m_tokens[0], "section") == 0)
		{
			int action = 0;
			DWORD data = 0, flags = 0;
			for (int i = 2; i < app->m_tokenCount; i++)
			{
				if (_strnicmp(app->m_tokens[i], "ID_", 3) == 0)
					LookupId(app->m_tokens[i] + 3, &action, &data, &flags);
			}
			if (ChameleonModeAllows(flags))
			{
				wchar_t name[0x80];
				ToWide(name, 0x80, app->m_tokens[1]);
				MenuItem *item = list->Add(true, 1, ACTION_SECTION, name, NULL);
				item->submenu = new CItemList;
				ParseMenu(app, item->submenu);
			}
			else
			{
				// Skipped, up to the first closing brace. Quirk: a section
				// inside it ends the skipping early.
				while (app->m_menuLine != NULL)
				{
					strcpy(g_menuLineBuffer, app->m_menuLine);
					CleanLine(g_menuLineBuffer);
					if (ParseLine(app, g_menuLineBuffer) && app->m_tokens[0][0] == '}')
						break;
					app->m_menuLine = g_ini->NextLine();
				}
			}
		}

		// (The tokens may be the closing line of a section just read; then
		// none of these match.)
		if (_stricmp(app->m_tokens[0], "item") == 0)
		{
			wchar_t name[0x80];
			ToWide(name, 0x80, app->m_tokens[1]);
			if (app->m_tokens[2][0] == '@')
			{
				int action = strtol(app->m_tokens[2] + 1, NULL, 10);
				list->Add(true, 1, action, name, app->m_tokens[3][0] != 0 ? app->m_tokens[3] : NULL);
			}
			else
			{
				DWORD data = 0, flags = 0;
				char *launchData = NULL;
				int action = ACTION_LAUNCH;
				int pathToken = -1;
				bool cmdSeen = false;
				for (int i = 2; i < app->m_tokenCount; i++)
				{
					if (_strnicmp(app->m_tokens[i], "ID_", 3) != 0)
					{
						pathToken = i;
						continue;
					}
					LookupId(app->m_tokens[i] + 3, &action, &data, &flags);
					// ID_CMD takes the next field as the launch data.
					if ((flags & LAUNCH_CMD) && !cmdSeen)
					{
						cmdSeen = true;
						if (i != app->m_tokenCount)
						{
							i++;
							launchData = new char[strlen(app->m_tokens[i]) + 1];
							strcpy(launchData, app->m_tokens[i]);
						}
					}
				}
				MenuItem *item = NULL;
				if (!ChameleonModeAllows(flags))
				{
					// (Skipped; launchData leaks, as in the original.)
				}
				else if (action != ACTION_LAUNCH)
				{
					item = list->Add(true, 1, action, name, pathToken == -1 ? NULL : app->m_tokens[pathToken]);
				}
				else if (pathToken != -1)
				{
					const char *path = app->m_tokens[pathToken];
					strcpy(g_listedXbes[g_listedXbeCount++], path);
					FILE *file = fopen(path, "rb");
					if (file != NULL)
					{
						item = list->Add(true, 1, ACTION_LAUNCH, name, path);
						fclose(file);
					}
					else
					{
						// Not there: shown, but not selectable.
						item = list->Add(false, 2, ACTION_LAUNCH, name, path);
					}
				}
				if (item != NULL)
				{
					item->data20 = data;
					item->flags = flags;
					item->launchData = launchData;
				}
			}
		}
		if (_stricmp(app->m_tokens[0], "autoadditem") == 0)
			AutoAddItem(app, list, app->m_tokens[1], 0);
		if (_stricmp(app->m_tokens[0], "line") == 0)
		{
			wchar_t name[0x80];
			ToWide(name, 0x80, app->m_tokens[1]);
			list->Add(false, strtol(app->m_tokens[2], NULL, 10) + 1, ACTION_LAUNCH, name, NULL);
		}
		if (_stricmp(app->m_tokens[0], "sortall") == 0)
			list->SortAll();
		if (_stricmp(app->m_tokens[0], "sortstart") == 0)
			list->MarkSortStart();
		if (_stricmp(app->m_tokens[0], "sortend") == 0)
			list->SortFromMark();
	}
	list->ResetCursor();
	list->Add(false, 0xFFFFFF, -1, L"", NULL);
}

// 0x00019480: the BIOS list: every file in folder, named without its
// extension.
static void ScanBios(const char *folder)
{
	char pattern[0x200];
	strcpy(pattern, folder);
	strcat(pattern, "\\*.*");
	WIN32_FIND_DATAA find;
	HANDLE handle = FindFirstFileA(pattern, &find);
	if (handle != INVALID_HANDLE_VALUE)
	{
		do
		{
			char path[0x200];
			strcpy(path, folder);
			strcat(path, "\\");
			strcat(path, find.cFileName);
			char name[0x114];
			strcpy(name, find.cFileName);
			char *dot = strrchr(name, '.');
			if (dot != NULL)
				*dot = 0;
			wchar_t wide[0x80];
			ToWide(wide, 0x80, name);
			g_menuBios.Add(true, 1, ACTION_FLASH_BIOS_FILE, wide, path);
		} while (FindNextFileA(handle, &find));
		FindClose(handle);
	}
	g_menuBios.SortAll();
}

// 0x00019750: the trainers list: q:\trainers\*.etm, each loaded whole.
static void LoadTrainers(CEvoxApp *app, const char *folder)
{
	int count = 0;
	app->m_noTrainers = true;
	char pattern[0x200];
	strcpy(pattern, folder);
	strcat(pattern, "\\*.etm");
	g_menuTrainers.MarkSortStart();
	WIN32_FIND_DATAA find;
	HANDLE handle = FindFirstFileA(pattern, &find);
	if (handle != INVALID_HANDLE_VALUE)
	{
		do
		{
			char path[0x200];
			strcpy(path, folder);
			strcat(path, "\\");
			strcat(path, find.cFileName);
			DebugPrintf("Dash : Trainer Name %s\n", path);
			FILE *file = fopen(path, "rb");
			if (file == NULL)
				continue;
			fseek(file, 0, SEEK_END);
			long size = ftell(file);
			fseek(file, 0, SEEK_SET);
			BYTE *data = new BYTE[size];
			fread(data, 1, size, file);
			fclose(file);
			Trainer *trainer = new Trainer;
			trainer->data = data;
			strcpy(trainer->path, path);
			wchar_t name[0x80];
			ToWide(name, 0x80, ETM_NAME(data));
			MenuItem *item = g_menuTrainers.Add(true, 1, ACTION_TRAINER, name, NULL);
			// The item's path field holds the trainer.
			item->path = (char *)trainer;
			count++;
		} while (FindNextFileA(handle, &find));
		FindClose(handle);
	}
	if (count != 0)
		app->m_noTrainers = false;
	else
		g_menuTrainers.Add(true, 1, ACTION_NONE, L"Sorry Trainers", NULL);
	g_menuTrainers.SortFromMark();
	g_menuTrainers.Add(false, 1, -1, L"", NULL);
	DebugPrintf("Dash : Trainer Done.");
}

// 0x000195E0: Evox.etf: a table of (title id, offset of the trainer) pairs
// ending with (0, 0), then the enabled trainers' .etm files.
void SaveInGameModule(CEvoxApp *app)
{
	if (app->m_noTrainers)
		return;
	int last = g_menuTrainers.m_count - 1;   // (the end marker)
	int ids = 0;
	for (int i = 0; i < last; i++)
	{
		BYTE *data = ((Trainer *)g_menuTrainers.GetItem(i)->path)->data;
		if (ETM_ENABLED(data) != 1)
			continue;
		for (const DWORD *id = ETM_TITLE_IDS(data); *id != 0; id++)
			ids++;
	}
	int entries = 2 * ids + 2;
	DWORD *table = new DWORD[entries];
	DWORD offset = 4 * entries;
	int n = 0;
	for (int i = 0; i < last; i++)
	{
		BYTE *data = ((Trainer *)g_menuTrainers.GetItem(i)->path)->data;
		if (ETM_ENABLED(data) != 1)
			continue;
		for (const DWORD *id = ETM_TITLE_IDS(data); *id != 0; id++)
		{
			table[n++] = *id;
			table[n++] = offset;
		}
		offset += ETM_SIZE(data);
	}
	table[n] = 0;
	table[n + 1] = 0;
	FILE *file = fopen("E:\\TDATA\\EVOX\\Evox.etf", "wb");
	if (file == NULL)
		return;   // (Quirk: the table leaks, as in the original.)
	fwrite(table, 4, entries, file);
	DebugPrintf("3\n");
	for (int i = 0; i < last; i++)
	{
		BYTE *data = ((Trainer *)g_menuTrainers.GetItem(i)->path)->data;
		if (ETM_ENABLED(data) == 1)
			fwrite(data, 1, ETM_SIZE(data), file);
	}
	fclose(file);
}

// 0x0001D680
void LoadItems(CEvoxApp *app)
{
	memset(g_listedXbes, 0, sizeof(g_listedXbes));
	g_listedXbeCount = 0;
	g_menuDepth = 0;
	ScanBios("q:\\bios");
	ScanSkins(app, "q:\\skin");
	LoadTrainers(app, "q:\\trainers");
	app->m_itemsFile = NULL;
	if (g_useItems)
		app->m_itemsFile = fopen("q:\\items.txt", "wt");

	// try {
	g_ini->Lock();
	app->m_menuLine = g_ini->FirstLine("Menu");
	if (app->m_menuLine != NULL)
	{
		while (app->m_menuLine != NULL)
		{
			strcpy(g_menuLineBuffer, app->m_menuLine);
			CleanLine(g_menuLineBuffer);
			if (g_menuLineBuffer[0] != '#' && g_menuLineBuffer[0] != ';')
			{
				char *word = strtok(g_menuLineBuffer, " ");
				if (word != NULL)
				{
					for (char *p = word; *p != 0; p++)   // 0x00035790: ASCII lower case
					{
						if (*p >= 'A' && *p <= 'Z')
							*p += 'a' - 'A';
					}
					if (_stricmp(word, "section") == 0)
						ParseMenu(app, &g_menuMain);
				}
			}
			app->m_menuLine = g_ini->NextLine();
		}
	}
	else
	{
		// No [Menu]: a default one.
		if (g_menuBios.m_count != 0)
			g_menuBios.Add(false, 1, -1, L"", NULL);
		g_menuMain.Add(true, 1, ACTION_MS_DASH, L"MS Dashboard", NULL);
		g_menuMain.Add(true, 1, ACTION_QUICK_REBOOT, L"Reboot", NULL);
		g_menuMain.Add(true, 1, ACTION_POWER_OFF, L"Power Off", NULL);
		g_menuMain.Add(true, 1, ACTION_SETTINGS, L"Settings", NULL);
		g_menuMain.Add(true, 1, ACTION_BACKUP, L"Backup", NULL);
		if (g_menuBios.m_count != 0)
			g_menuMain.Add(true, 1, ACTION_FLASH_BIOS, L"Flash BIOS", NULL);
	}
	// Quirk: with a [Menu], ParseMenu has already ended the main menu, so it
	// gets a second end marker here.
	g_menuMain.Add(false, 1, -1, L"", NULL);
	if (app->m_itemsFile != NULL)
		fclose(app->m_itemsFile);
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }

	g_menuMain.ResetCursor();
	g_menuMisc.ResetCursor();
	g_menuBios.ResetCursor();
	g_menuSkins.ResetCursor();
	g_menuTrainers.ResetCursor();
	UpdateClockAndInfo();
}
