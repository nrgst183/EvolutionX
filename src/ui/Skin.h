// Skins: a [Skin_<name>] section in evox.ini (the skin folders' skin.ini
// files are merged in at startup) with the logo position, colors, a
// background and launch picture, and texts.
#pragma once

class CEvoxApp;

extern char g_skinSection[0x40];    // 0x003D8070 "Skin_<name>"

// 0x0001CC80: loads a skin (by name; an unknown one gives "Original") and
// makes it [Misc] SkinName.
void LoadSkin(CEvoxApp *app, const char *name);
// 0x0001D440: adds the skins in folder's subfolders (each with a skin.ini
// starting SkinName "<name>","<folder>") to the skins menu, and merges their
// skin.ini files into evox.ini (not saved back).
void ScanSkins(CEvoxApp *app, const char *folder);

// 0x000199E0: splits a line into app->m_tokens: separated by spaces, tabs
// and commas, or in double quotes. Modifies the line. False if it has none.
bool ParseLine(CEvoxApp *app, char *line);
