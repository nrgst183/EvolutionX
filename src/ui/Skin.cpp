#include "ui/Skin.h"
#include "app/App.h"
#include "common/IniFile.h"
#include "ui/Draw.h"

#include <d3dx8.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char g_skinSection[0x40];

// LogoType with this value hides the logo ("XovE" as a little-endian
// number; presumably meant to be hard to hit by accident).
#define LOGO_TYPE_HIDDEN 1165389656

// A color from the skin: strtol in base 16. Quirk: the second character is
// first overwritten with 'x' (it's the INI's own value buffer), so only
// values written as "0x..." come out right.
static DWORD SkinColor(const char *key, const char *def)
{
	char *value = g_ini->GetString(g_skinSection, key, def);
	value[1] = 'x';
	return strtol(value, NULL, 16);
}

// The quad for a 640x480 picture: texture coordinates in texels (the
// textures are linear), u/v the far edge.
static void FullScreenQuad(QuadVertex *v, float u, float vmax)
{
	v[0] = {-0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f};
	v[1] = {639.5f, -0.5f, 0.0f, 0.0f, u, 0.0f};
	v[2] = {639.5f, 479.5f, 0.0f, 0.0f, u, vmax};
	v[3] = {-0.5f, 479.5f, 0.0f, 0.0f, 0.0f, vmax};
}

// A picture named by [Skin_x] key ("\skin\...", relative to Q:), into
// texture; false if there is none or it doesn't load. *u and *v get the far
// texture coordinates.
static bool LoadSkinPicture(CEvoxApp *app, const char *key, D3DTexture **texture, float *u, float *v)
{
	char path[0x100];
	bool named = false;
	g_ini->Lock();
	char *value = g_ini->GetValue(g_skinSection, key);
	if (value != NULL)
	{
		char *file = strtok(value, "\"");
		if (file != NULL)
		{
			strcpy(path, "q:");
			strcat(path, file);
			named = true;
		}
	}
	g_ini->Unlock();

	D3DXIMAGE_INFO info;
	if (!named || D3DXCreateTextureFromFileExA(app->m_device, path, 640, 480, 1, D3DUSAGE_RENDERTARGET,
			D3DFMT_LIN_A8R8G8B8, D3DPOOL_DEFAULT, D3DX_FILTER_NONE, D3DX_FILTER_NONE, 0, &info, NULL, texture) != S_OK)
		return false;
	if (info.Width == 640 && info.Height == 480)
	{
		*u = 640.5f;
		*v = 480.5f;
		return true;
	}
	// Another size: loaded again, scaled. Quirk: the coordinates then
	// assume a 1024x512 texture, whatever the picture's size.
	D3DResource_Release((D3DResource *)*texture);
	D3DXCreateTextureFromFileExA(app->m_device, path, 640, 480, 1, D3DUSAGE_RENDERTARGET, D3DFMT_LIN_A8R8G8B8,
		D3DPOOL_DEFAULT, D3DX_DEFAULT, D3DX_DEFAULT, 0, &info, NULL, texture);
	*u = 1024.0f;
	*v = 512.0f;
	return true;
}

// 0x00017580: [Skin_x] Main, or the built-in background.
static void LoadSkinBackground(CEvoxApp *app)
{
	app->m_background = NULL;
	float u, v;
	if (!LoadSkinPicture(app, "Main", &app->m_background, &u, &v))
	{
		app->m_background = (D3DTexture *)app->m_media.GetData(0);
		u = 640.5f;
		v = 480.5f;
	}
	// Quirk: a new vertex buffer for each skin; the old one isn't released.
	D3DDevice_CreateVertexBuffer(4 * sizeof(QuadVertex), 0, 0, D3DPOOL_DEFAULT, &app->m_backgroundVB);
	BYTE *data;
	D3DVertexBuffer_Lock(app->m_backgroundVB, 0, 0, &data, 0);
	FullScreenQuad((QuadVertex *)data, u, v);
}

// 0x00017910: [Skin_x] Launch, or the built-in launch picture.
static void LoadSkinLaunchImage(CEvoxApp *app)
{
	app->m_launchImage = NULL;
	float u, v;
	if (!LoadSkinPicture(app, "Launch", &app->m_launchImage, &u, &v))
	{
		app->m_launchImage = (D3DTexture *)app->m_media.GetData(20);
		u = 640.5f;
		v = 480.5f;
	}
	FullScreenQuad((QuadVertex *)app->m_launchQuad, u, v);
}

// 0x0001C890: [Skin_x] text = x,y,alpha,color,flags,"text" (color in
// decimal or 0x hex). Commas inside the text cut it short.
static void LoadSkinTexts(CEvoxApp *app)
{
	app->m_skinTexts = NULL;
	g_ini->Lock();
	for (char *value = g_ini->GetValue(g_skinSection, "text"); value != NULL; value = g_ini->GetNextValue())
	{
		char *field = strtok(value, ",");
		if (field == NULL)
			continue;
		float x = (float)atof(field);
		if ((field = strtok(NULL, ",")) == NULL)
			continue;
		float y = (float)atof(field);
		if ((field = strtok(NULL, ",")) == NULL)
			continue;
		float alpha = (float)atof(field);
		if ((field = strtok(NULL, ",")) == NULL)
			continue;
		DWORD color = field[1] == 'x' ? strtoul(field + 2, NULL, 16) : strtoul(field, NULL, 10);
		if ((field = strtok(NULL, ",")) == NULL)
			continue;
		DWORD flags = strtoul(field, NULL, 10);
		if ((field = strtok(NULL, ",")) == NULL)
			continue;
		char *text = strtok(field, "\"");
		if (text == NULL)
			continue;
		SkinText *item = new SkinText;
		item->next = app->m_skinTexts;
		app->m_skinTexts = item;
		item->alpha = alpha;
		item->x = x;
		item->y = y;
		item->color = color;
		item->flags = flags;
		swprintf(item->text, 0x200, L"%hs", text);
	}
	g_ini->Unlock();
}

// 0x0001CC80
void LoadSkin(CEvoxApp *app, const char *name)
{
	char skin[0x100];
	strcpy(skin, name);
	// Pictures loaded from files are released; the built-in ones aren't.
	if (app->m_background != (D3DTexture *)app->m_media.GetData(0) && app->m_background != NULL)
		D3DResource_Release((D3DResource *)app->m_background);
	if (app->m_launchImage != (D3DTexture *)app->m_media.GetData(20) && app->m_launchImage != NULL)
		D3DResource_Release((D3DResource *)app->m_launchImage);
	app->m_launchImage = NULL;
	app->m_background = NULL;

	// try {
	g_ini->Lock();
	sprintf(g_skinSection, "Skin_%s", skin);
	app->m_logoPosition = 0;
	char *logoType = g_ini->GetValue(g_skinSection, "LogoType");
	app->m_showLogo = true;
	if (logoType != NULL)
	{
		app->m_logoPosition = strtol(logoType, NULL, 10);
		if (app->m_logoPosition == LOGO_TYPE_HIDDEN)
		{
			app->m_showLogo = false;
			app->m_logoPosition = 0;
		}
		else if (app->m_logoPosition >= 5)
		{
			// (Fix: negative values are also out of range for the position
			// table; the original only checks >= 5.)
			app->m_logoPosition = 0;
		}
		if (app->m_logoPosition < 0)
			app->m_logoPosition = 0;
	}
	else
	{
		// No such skin (no LogoType): the original one.
		app->m_logoPosition = 0;
		sprintf(g_skinSection, "Skin_Original");
		strcpy(skin, "Original");
	}
	app->m_barColor1 = SkinColor("BarColor1", "0x000080");
	app->m_barColor2 = SkinColor("BarColor2", "0x808080");
	app->m_barAlpha = (float)atof(g_ini->GetString(g_skinSection, "BarAlpha", "0.5"));
	app->m_menuColor1 = SkinColor("MenuColor1", "0xc0c0c0");
	app->m_menuColor2 = SkinColor("MenuColor2", "0xc00000");
	app->m_menuColor3 = SkinColor("MenuColor3", "0x00c000");
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }

	for (SkinText *text = app->m_skinTexts; text != NULL;)
	{
		SkinText *next = text->next;
		delete text;
		text = next;
	}
	app->m_skinTexts = NULL;
	LoadSkinBackground(app);
	LoadSkinLaunchImage(app);
	LoadSkinTexts(app);

	// try {
	g_ini->Lock();
	const char *current = g_ini->GetString("Misc", "SkinName", "Original");
	if (_stricmp(current, skin) != 0)
	{
		g_ini->SetValue("Misc", "SkinName", skin);
		g_ini->Save();
	}
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
}

// 0x000199E0
bool ParseLine(CEvoxApp *app, char *line)
{
	app->m_tokenCount = 0;
	if (line == NULL)
		return false;
	for (int i = 0; i < 256; i++)
		app->m_tokens[i] = g_emptyToken;
	enum { BETWEEN, QUOTED, PLAIN } state = BETWEEN;
	for (char *p = line; *p != 0; p++)
	{
		char c = *p;
		if (state == QUOTED)
		{
			if (c == '"')
			{
				*p = 0;
				state = BETWEEN;
			}
		}
		else if (state == PLAIN)
		{
			if (c == ',' || c == ' ' || c == '\t')
			{
				*p = 0;
				state = BETWEEN;
			}
		}
		else if (c != ' ' && c != '\t' && c != ',')
		{
			char *token;
			if (c == '"' && p[1] != 0)
			{
				token = p + 1;
				state = QUOTED;
			}
			else
			{
				token = p;
				state = PLAIN;
			}
			// Quirk: no check against the 256 slots.
			app->m_tokens[app->m_tokenCount++] = token;
		}
	}
	// Quirk: line breaks aren't separators, so the last token of a line read
	// with fgets keeps its "\n" (unless it was quoted).
	return app->m_tokenCount != 0;
}

// 0x0001D440
void ScanSkins(CEvoxApp *app, const char *folder)
{
	char pattern[0x200];
	strcpy(pattern, folder);
	strcat(pattern, "\\*.*");
	g_menuSkins.Add(true, 1, 12, L"Original", "Original");
	g_menuSkins.MarkSortStart();

	WIN32_FIND_DATAA find;
	HANDLE handle = FindFirstFileA(pattern, &find);
	if (handle != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (!(find.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
				continue;
			char path[0x200];
			strcpy(path, folder);
			strcat(path, "\\");
			strcat(path, find.cFileName);
			strcat(path, "\\skin.ini");
			FILE *file = fopen(path, "rb");
			if (file == NULL)
				continue;
			char line[0x200];
			bool found = false;
			while (!feof(file))
			{
				fgets(line, sizeof(line), file);
				ParseLine(app, line);
				if (_stricmp("SkinName", app->m_tokens[0]) == 0)
				{
					found = true;
					break;
				}
			}
			if (found)
			{
				wchar_t name[0x80];
				swprintf(name, 0x80, L"%hs", app->m_tokens[1]);
				g_menuSkins.Add(true, 1, 12, name, app->m_tokens[2]);
				g_ini->Lock();
				g_ini->Merge(file);
				g_ini->Unlock();
			}
			fclose(file);
		} while (FindNextFileA(handle, &find));
		FindClose(handle);
	}
	g_menuSkins.SortFromMark();
}
