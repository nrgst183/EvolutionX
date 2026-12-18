// Action scripts: an [Action_xx] section of evox.ini, run from the menu
// (Item "...",@2xx) after a "Continue ?" screen (0x0001CAC0, 0x000187B0),
// by a thread (0x000206D0). For example:
//
//   [Action_10]
//   LogFile = "f:\lock.log"
//   Info "This function will lock your XBOX Harddisk"
//   Warning "You will now lock your XBOX harddisk ..."
//   Progress "Locking"
//   hddlockenable
//
// Commands: configsector <file>, format <drive>, rename <from> <to>,
// copy <from> <to> (a folder when <from> ends in '\'), flashbios <file>,
// hddlockenable, hddlockdisable, hddmasterdisable. Paths starting with '\'
// are on Q:. Lines starting with # are comments.
#include "app/App.h"
#include "app/Globals.h"
#include "app/State.h"
#include "common/Fields.h"
#include "common/IniFile.h"
#include "hw/Hdd.h"
#include "ui/Draw.h"
#include "ui/Screens.h"

#include <stdio.h>
#include <string.h>

extern "C" {
// RXDK's libxapi has these, its headers don't.
BOOL WINAPI XapiFormatFATVolume(POBJECT_STRING VolumePath);
NTSTATUS XapiValidateDiskPartitionEx(POBJECT_STRING PartitionName, ULONG BytesPerCluster);
}

wchar_t g_scriptStatus[0x100];          // 0x0047CDE0 the running script's status line
static FILE *g_scriptLog;               // 0x0047C208 [Action_xx] LogFile
static int g_actionsCooldown;           // 0x0047BD18

#define REMOTE_KEY_BACK 39

// The master password EvoX locks disks with (hddlockenable) and unlocks
// them with (hddmasterdisable).
static const char g_masterPassword[32] = "TEAMASSEMBLY";

static void ResetScreenSaver()
{
	g_screenSaverDue = 60000 * g_screenSaverMinutes + KeTickCount;
}

// 0x0001CAC0
void PrepareActionScript(CEvoxApp *app)
{
	char section[0x200];
	app->m_scriptWarningCount = 0;
	sprintf(section, "Action_%02d", g_actionScript);
	// try {
	g_ini->Lock();
	char *info = g_ini->GetValue(section, "info");
	if (info != NULL)
	{
		char *title = strtok(info, "\"");
		if (title != NULL)
		{
			swprintf(app->m_scriptTitle, 0x100, L"%hs", title);
			app->m_scriptWarnings[0] = 0;
			int length = 0;
			for (char *line = g_ini->GetValue(section, "Warning"); line != NULL; line = g_ini->GetNextValue())
			{
				char *warning = strtok(line, "\"");
				if (warning == NULL)
					continue;
				length += swprintf(app->m_scriptWarnings + length, 0x400 - length, L"%hs\n", warning);
				app->m_scriptWarningCount++;
			}
		}
		// Quirk: without a progress line the previous script's stays.
		char *progress = g_ini->GetValue(section, "progress");
		if (progress != NULL)
		{
			char *text = strtok(progress, "\"");
			if (text != NULL)
				swprintf(app->m_scriptProgress, 0x100, L"%hs", text);
		}
	}
	else
	{
		wcscpy(app->m_scriptTitle, L"Action Error");
		swprintf(app->m_scriptWarnings, 0x400, L"Error in action number\nAction : %d\n\n\n", g_actionScript);
		app->m_scriptWarningCount = 3;
		g_actionScript = -1;
	}
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
}

// 0x000187B0
void DrawActionsScreen(CEvoxApp *app)
{
	float height = (float)(28 * (app->m_scriptWarningCount + 3));
	DWORD fill = (DWORD)(app->m_actionsAlpha * 0.5) << 24;
	DWORD border = (DWORD)(0.2 * app->m_actionsAlpha) << 24;
	DrawRect(140.0f, 100.0f, 500.0f, height + 100.0f, fill | 0x80, border | 0xC0C0C0);
	DrawRect(144.0f, 104.0f, 496.0f, 128.0f, fill | 0x80, border | 0xFFFFFF);
	DrawRect(144.0f, height + 36.0f, 496.0f, height + 96.0f, fill | 0x80, border | 0xFFFFFF);
	DWORD yes = app->m_scriptConfirmed ? 0x8000 : 0x80;
	DWORD no = app->m_scriptConfirmed ? 0x80 : 0x8000;
	DrawRect(148.0f, height + 64.0f, 316.0f, height + 92.0f, yes | fill, border | 0xFFFFFF);
	DrawRect(324.0f, height + 64.0f, 492.0f, height + 92.0f, no | fill, border | 0xFFFFFF);
	DWORD scriptFill = (DWORD)(app->m_scriptAlpha * 0.5) << 24;
	DWORD scriptBorder = (DWORD)(0.2 * app->m_scriptAlpha) << 24;
	DrawRect(100.0f, 210.0f, 540.0f, 270.0f, scriptFill | 0x80, scriptBorder | 0xC0C0C0);
	DrawRect(104.0f, 214.0f, 536.0f, 238.0f, scriptFill | 0x80, scriptBorder | 0xFFFFFF);

	DWORD text = (DWORD)app->m_actionsAlpha << 24 | 0xFFFFFF;
	DWORD scriptText = (DWORD)app->m_scriptAlpha << 24 | 0xFFFFFF;
	app->m_font.Begin();
	app->m_font.DrawText(320.0f, 104.0f, text, app->m_scriptTitle, FONT_CENTER_X);
	app->m_font.DrawText(320.0f, 214.0f, scriptText, app->m_scriptProgress, FONT_CENTER_X);
	app->m_font.DrawText(320.0f, 242.0f, scriptText, g_scriptStatus, FONT_CENTER_X);
	app->m_font.DrawText(150.0f, 130.0f, text, app->m_scriptWarnings, 0);
	app->m_font.DrawText(320.0f, height + 38.0f, text, L"Continue ?", FONT_CENTER_X);
	app->m_font.DrawText(234.0f, height + 65.0f, text, L"Yes", FONT_CENTER_X);
	app->m_font.DrawText(408.0f, height + 65.0f, text, L"No", FONT_CENTER_X);
	app->m_font.End();

	if (app->m_state != STATE_ACTIONS_SHOWN)
		return;
	if ((app->m_pad.state.wButtons & XINPUT_GAMEPAD_BACK) || app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_B] ||
		app->m_keyVirtual == VK_BACK || app->m_remoteKey == REMOTE_KEY_BACK)
	{
		ResetScreenSaver();
		app->m_state = STATE_ACTIONS_FADE_IN;
	}
	if (g_actionsCooldown != 0)
	{
		g_actionsCooldown--;
		return;
	}
	if (app->m_pad.state.wButtons & XINPUT_GAMEPAD_DPAD_LEFT)
	{
		ResetScreenSaver();
		app->m_scriptConfirmed = true;
		g_actionsCooldown += 8;
	}
	if (app->m_pad.state.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT)
	{
		ResetScreenSaver();
		app->m_scriptConfirmed = false;
		g_actionsCooldown += 8;
	}
	if (app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_A] || app->m_keyVirtual == VK_RETURN)
	{
		ResetScreenSaver();
		app->m_state = app->m_scriptConfirmed ? STATE_SCRIPT_START : STATE_ACTIONS_FADE_IN;
	}
}

// A script path: one starting with '\' is on Q:.
static void ScriptPath(char *out, const char *path)
{
	if (*path == '\\')
		strcpy(out, "q:");
	else
		out[0] = 0;
	strcat(out, path);
}

static void LogResult(BOOL ok)
{
	if (g_scriptLog == NULL)
		return;
	if (ok)
		fprintf(g_scriptLog, "OK\n");
	else
		fprintf(g_scriptLog, "Error : %d\n", (int)GetLastError());
}

// 0x00020490: from and to end in '\'.
static void CopyFolder(const char *from, const char *to)
{
	char pattern[0x200];
	strcpy(pattern, from);
	strcat(pattern, "*.*");
	WIN32_FIND_DATAA find;
	HANDLE handle = FindFirstFileA(pattern, &find);
	if (handle == INVALID_HANDLE_VALUE)
		return;
	do
	{
		char source[0x200], target[0x200];
		strcpy(source, from);
		strcat(source, find.cFileName);
		strcpy(target, to);
		strcat(target, find.cFileName);
		if (find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			CreateDirectoryA(target, NULL);
			strcat(source, "\\");
			strcat(target, "\\");
			CopyFolder(source, target);
			continue;
		}
		if (g_scriptLog != NULL)
			fprintf(g_scriptLog, "%s -> %s\n", source, target);
		swprintf(g_scriptStatus, 0x100, L"Copying %hs", find.cFileName);
		BOOL ok = CopyFileA(source, target, FALSE);
		if (ok)
			SetFileAttributesA(target, FILE_ATTRIBUTE_NORMAL);
		LogResult(ok);
	} while (FindNextFileA(handle, &find));
	FindClose(handle);
}

// configsector <file>: the file over the first 512 KB of the disk (the
// config area: what the backup saved as disk.bin).
static void WriteConfigSector(const char *file)
{
	char path[0x200];
	ScriptPath(path, file);
	if (g_scriptLog != NULL)
		fprintf(g_scriptLog, "DoConfigsector %s\n", path);
	swprintf(g_scriptStatus, 0x100, L"Writing Config Sector");
	FILE *source = fopen(path, "rb");
	if (source == NULL)
		return;
	BYTE *buffer = (BYTE *)VirtualAlloc(NULL, 0x80000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	OBJECT_STRING name = RTL_CONSTANT_STRING("\\Device\\Harddisk0\\partition0");
	OBJECT_ATTRIBUTES attributes = {NULL, &name, OBJ_CASE_INSENSITIVE};
	IO_STATUS_BLOCK status;
	HANDLE disk = INVALID_HANDLE_VALUE;
	NtOpenFile(&disk, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes, &status,
		FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_ALERT);
	if (disk != INVALID_HANDLE_VALUE)
	{
		LONG high = 0;
		SetFilePointer(disk, 0, &high, FILE_BEGIN);
		// Quirk: the whole 512 KB is written, however much the file had.
		fread(buffer, 1, 0x80000, source);
		DWORD written;
		WriteFile(disk, buffer, 0x80000, &written, NULL);
		CloseHandle(disk);
	}
	fclose(source);
	VirtualFree(buffer, 0, MEM_RELEASE);
}

// format <drive>
static void FormatDrive(const char *drive)
{
	static char device[0x200];  // (Quirk: an unknown letter formats the previous device.)
	swprintf(g_scriptStatus, 0x100, L"Formating %hs", drive);
	const char *partition = NULL;
	switch (*drive)
	{
	case 'C': case 'c': partition = "\\Device\\Harddisk0\\Partition2"; break;
	case 'E': case 'e': partition = "\\Device\\Harddisk0\\Partition1"; break;
	case 'F': case 'f': partition = "\\Device\\Harddisk0\\Partition6"; break;
	case 'G': case 'g': partition = "\\Device\\Harddisk0\\Partition7"; break;
	case 'X': case 'x': partition = "\\Device\\Harddisk0\\Partition3"; break;
	case 'Y': case 'y': partition = "\\Device\\Harddisk0\\Partition4"; break;
	case 'Z': case 'z': partition = "\\Device\\Harddisk0\\Partition5"; break;
	}
	if (partition != NULL)
		strcpy(device, partition);
	if (g_scriptLog != NULL)
		fprintf(g_scriptLog, "DoFormat %s\n", device);
	ANSI_STRING path;
	RtlInitAnsiString(&path, device);
	XapiFormatFATVolume(&path);
	XapiValidateDiskPartitionEx(&path, 0x4000);
	MountPartitions();
}

// 0x000206D0
static DWORD WINAPI ScriptThread(LPVOID)
{
	char section[0x200];
	bool flash = false;
	sprintf(section, "Action_%02d", g_actionScript);
	// try {
	g_ini->Lock();
	g_scriptLog = NULL;
	if (ParseFields(g_ini->GetValue(section, "LogFile")))
		g_scriptLog = fopen(g_fields[0], "wt");
	if (g_scriptLog != NULL)
		fprintf(g_scriptLog, "%s\n", section);

	for (char *line = g_ini->FirstLine(section);; line = g_ini->NextLine())
	{
		ParseFields(line);
		if (line == NULL)
			break;
		if (g_fields[0][0] == '#')
			continue;
		if (g_scriptLog != NULL)
		{
			for (int i = 0; i < g_fieldCount; i++)
				fprintf(g_scriptLog, "%s ", g_fields[i]);
			fprintf(g_scriptLog, "\n");
		}
		const char *command = g_fields[0];
		if (_stricmp(command, "configsector") == 0)
			WriteConfigSector(g_fields[1]);
		if (_stricmp(command, "format") == 0)
			FormatDrive(g_fields[1]);
		if (_stricmp(command, "rename") == 0)
		{
			if (g_scriptLog != NULL)
				fprintf(g_scriptLog, "MoveFile %s -> %s\n", g_fields[1], g_fields[2]);
			LogResult(MoveFileA(g_fields[1], g_fields[2]));
		}
		if (_stricmp(command, "copy") == 0)
		{
			char from[0x200], to[0x200];
			ScriptPath(from, g_fields[1]);
			ScriptPath(to, g_fields[2]);
			if (g_scriptLog != NULL)
				fprintf(g_scriptLog, "Copy %s -> %s\n", from, to);
			size_t length = strlen(g_fields[1]);
			if (length != 0 && g_fields[1][length - 1] == '\\')
			{
				CopyFolder(from, to);
			}
			else
			{
				swprintf(g_scriptStatus, 0x100, L"Copying %hs", from);
				LogResult(CopyFileA(from, to, FALSE));
			}
		}
		if (_stricmp(command, "flashbios") == 0)
		{
			ScriptPath(g_scriptFlashFile, g_fields[1]);
			flash = true;
		}
		if (_stricmp(command, "hddlockdisable") == 0 && !HddKeyIsZero())
		{
			AtaSecurity(ATA_SECURITY_DISABLE_PASSWORD, 0, g_hddKey);
			ReadIdentify();
		}
		if (_stricmp(command, "hddlockenable") == 0 && !HddKeyIsZero())
		{
			AtaSecurity(ATA_SECURITY_SET_PASSWORD, 1, g_masterPassword);
			AtaSecurity(ATA_SECURITY_SET_PASSWORD, 0, g_hddKey);
			ReadIdentify();
		}
		if (_stricmp(command, "hddmasterdisable") == 0 && !HddKeyIsZero())
		{
			AtaSecurity(ATA_SECURITY_DISABLE_PASSWORD, 1, g_masterPassword);
			ReadIdentify();
		}
	}
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
	if (g_scriptLog != NULL)
	{
		fprintf(g_scriptLog, "End of Log\n");
		fclose(g_scriptLog);
	}
	CloseHandle(g_scriptThread);
	g_scriptThread = NULL;
	g_scriptFlashPending = flash;
	swprintf(g_scriptStatus, 0x100, L"Done");
	return 0;
}

// 0x00020F20
void StartScriptThread()
{
	if (g_scriptThread == NULL)
		g_scriptThread = CreateThread(NULL, 0, ScriptThread, NULL, 0, NULL);
}
