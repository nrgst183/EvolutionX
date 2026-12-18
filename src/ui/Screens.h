// The screens drawn by Render (each also handles its own input).
#pragma once

class CEvoxApp;

// 0x00018320: the menu: the selection bar, the items, and moving and
// choosing with the D-pad, the remote or the keyboard.
void DrawMainMenu(CEvoxApp *app);

// 0x0001B820: the settings screen (and a trainer's options): the list, the
// yes/no and keyboard dialogs, and their input.
void DrawSettingsScreen(CEvoxApp *app);
// 0x0001A150: fills the settings list from evox.ini and the info texts.
void BuildSettingsScreen(CEvoxApp *app);
// 0x0001B130: fills the settings list with a trainer's options. The trainers
// list's items hold the Trainer in their path field, hence the type.
void OpenTrainerOptions(CEvoxApp *app, const char *trainer);

// 0x00018E30: the Flash BIOS screen (m_flashFile), and its steps.
void DrawFlashScreen(CEvoxApp *app);
// 0x00018D10: "Backingup :)" while the backup thread runs.
void DrawBackupScreen(CEvoxApp *app);

// 0x0001CAC0: the "Continue ?" screen's texts, from [Action_xx].
void PrepareActionScript(CEvoxApp *app);
// 0x000187B0: the action-script screen and its input.
void DrawActionsScreen(CEvoxApp *app);
// 0x00020F20: runs [Action_xx] (g_actionScript) in a thread.
void StartScriptThread();
extern wchar_t g_scriptStatus[0x100];   // 0x0047CDE0
