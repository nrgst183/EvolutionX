// The menu (0x00018320): its input and drawing.
#include "app/App.h"
#include "app/Globals.h"
#include "app/State.h"
#include "ui/Draw.h"
#include "ui/Screens.h"

#include <math.h>

// Frames until the cursor moves again: 9 for each item it passed.
static int g_moveCooldown;              // 0x0047BD14

#define REMOTE_KEY_DOWN_FAST 28
#define REMOTE_KEY_UP_FAST   29
#define REMOTE_KEY_DOWN      32
#define REMOTE_KEY_UP        34
// Run's remote key is rewritten to these for the steps after the first.
#define REMOTE_KEY_REPEAT_DOWN 88
#define REMOTE_KEY_REPEAT_UP   89
#define REMOTE_KEY_SELECT      244
#define VK_RETURN_KEY 13
#define VK_UP_KEY     38
#define VK_DOWN_KEY   40

static void ResetScreenSaver()
{
	g_screenSaverDue = 60000 * g_screenSaverMinutes + KeTickCount;
}

static void MoveCursor(CEvoxApp *app)
{
	CItemList *menu = app->m_menu;
	app->m_cursor = menu->m_selected;
	if (app->m_inputEnabled && g_moveCooldown == 0)
	{
		if ((app->m_pad.state.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) || app->m_keyVirtual == VK_DOWN_KEY ||
			app->m_remoteKey == REMOTE_KEY_REPEAT_DOWN)
		{
			ResetScreenSaver();
			if (menu->GetItem(app->m_cursor + 1)->action != -1)
			{
				int i = app->m_cursor;
				do
				{
					i++;
					g_moveCooldown += 9;
				} while (!menu->GetItem(i)->selectable && menu->GetItem(i)->action != -1);
				if (menu->GetItem(i)->selectable)
					app->m_cursor = i;
				else
					g_moveCooldown = 0;
			}
		}
		if ((app->m_pad.state.wButtons & XINPUT_GAMEPAD_DPAD_UP) || app->m_keyVirtual == VK_UP_KEY ||
			app->m_remoteKey == REMOTE_KEY_REPEAT_UP)
		{
			ResetScreenSaver();
			int i = app->m_cursor;
			if (i != 0)
			{
				do
				{
					i--;
					g_moveCooldown += 9;
				} while (i != 0 && !menu->GetItem(i)->selectable);
				if (menu->GetItem(i)->selectable)
					app->m_cursor = i;
				else
					g_moveCooldown = 0;
			}
		}
		if (app->m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_A] || app->m_keyVirtual == VK_RETURN_KEY ||
			app->m_remoteKey == REMOTE_KEY_SELECT)
		{
			ResetScreenSaver();
			MenuItem *item = menu->GetItem(app->m_cursor);
			app->m_action = item->action;
			app->m_unknown192C = menu->GetItem(app->m_cursor)->data20;
			app->m_itemFlags = menu->GetItem(app->m_cursor)->flags;
		}
	}
	menu->m_selected = app->m_cursor;
	if (g_moveCooldown != 0)
		g_moveCooldown--;
	// Scroll towards the selection being in row 5, 2 pixels a step.
	int target = 20 * (app->m_cursor - 5);
	if (menu->m_scrollY != target)
		menu->m_scrollY += menu->m_scrollY <= target ? 2 : -2;
}

// 0x00018320
void DrawMainMenu(CEvoxApp *app)
{
	// The selection bar.
	DWORD barAlpha = (DWORD)(app->m_barAlpha * app->m_menuFade) << 24;
	DrawRect(100.0f, 342.0f, 540.0f, 362.0f, barAlpha | app->m_barColor1, barAlpha | app->m_barColor2);

	// Input is handled once, plus once more for each 50 of the left trigger
	// (scrolling faster); the remote's fast keys take 8 more steps, its
	// slow ones 2.
	int extraSteps = (int)(app->m_pad.state.bAnalogButtons[XINPUT_GAMEPAD_LEFT_TRIGGER] * 0.02);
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
	int firstRow;
	do
	{
		MoveCursor(app);
		firstRow = app->m_menu->m_scrollY / 20;
	} while (extraSteps-- != 0);

	// 11 rows from y = 240, faded along half a sine wave.
	CItemList *menu = app->m_menu;
	int index = firstRow;
	for (int row = 0; row < 220; row += 20, index++)
	{
		if (index < 0)
			continue;
		MenuItem *item = menu->GetItem(index);
		if (item->action == -1)
			return;
		float y = (float)(row - menu->m_scrollY % 20);
		float fade = (float)sin(y * 3.1415927 * 0.0050251256);
		if (fade < 0.0f)
			continue;
		DWORD color;
		switch (item->level)
		{
		case 2:
			color = app->m_menuColor2;
			break;
		case 3:
			color = app->m_menuColor3;
			break;
		default:
			color = app->m_menuColor1;
			break;
		}
		// A faint copy below and left of the text, then the text.
		DWORD glow = (color & 0x00FFFFFF) | ((DWORD)(app->m_menuFade * 0.2f * fade) << 24);
		app->m_font.DrawText(318.0f, y + 242.0f, glow, menu->GetItem(index)->name, FONT_CENTER_X);
		DWORD text = (color & 0x00FFFFFF) | ((DWORD)(fade * app->m_menuFade) << 24);
		app->m_font.DrawText(320.0f, y + 240.0f, text, menu->GetItem(index)->name, FONT_CENTER_X);
	}
}
