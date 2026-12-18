// The frame loop (CEvoxApp::Run, 0x0001DDB0) and the frame (Render,
// 0x0001D130).
//
// Each frame Run reads the input, times the frame, draws it, carries out the
// action the menu chose (m_action), and steps the screen transition in
// progress (m_state): the fades between menus and to the other screens.
// Run returns when a title is to be launched (m_launchPending).
#include "app/App.h"
#include "app/Globals.h"
#include "app/Launch.h"
#include "app/Main.h"
#include "app/State.h"
#include "app/InGameModule.h"
#include "net/Sntp.h"
#include "net/Ftp.h"
#include "net/DebugServer.h"
#include "ui/Info.h"
#include "ui/Skin.h"
#include "hw/DvdDrive.h"
#include "hw/Hardware.h"
#include "hw/MemoryUnits.h"
#include "input/Remote.h"
#include "ui/Draw.h"
#include "ui/Screens.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <xgraphics.h>

float g_fpsLastTime;                    // 0x0047BF38 (not static: the xemu check reads it)
static DWORD g_fpsFrames;               // 0x0047BF3C
static DWORD g_ledBlink = 1;            // 0x00094B58

// The remote's back key and the keyboard's backspace, as Run reads them.
#define REMOTE_KEY_BACK 39
#define VK_BACKSPACE 8
#define VK_PRINTSCREEN 42

// Thumbsticks below this don't count when the ports are merged.
#define MERGE_DEAD_ZONE 7864

// The four ports merged into m_pad: buttons ORed, thumbsticks added.
static void MergeGamepads(CEvoxApp *app)
{
	Gamepad &merged = app->m_pad;
	memset(&merged, 0, sizeof(merged));
	int lx = 0, ly = 0, rx = 0, ry = 0;
	for (int port = 0; port < 4; port++)
	{
		const Gamepad &pad = app->m_gamepads[port];
		if (pad.device == NULL)
			continue;
		if (pad.state.sThumbLX > MERGE_DEAD_ZONE || pad.state.sThumbLX < -MERGE_DEAD_ZONE)
			lx += pad.state.sThumbLX;
		if (pad.state.sThumbLY > MERGE_DEAD_ZONE || pad.state.sThumbLY < -MERGE_DEAD_ZONE)
			ly += pad.state.sThumbLY;
		if (pad.state.sThumbRX > MERGE_DEAD_ZONE || pad.state.sThumbRX < -MERGE_DEAD_ZONE)
			rx += pad.state.sThumbRX;
		if (pad.state.sThumbRY > MERGE_DEAD_ZONE || pad.state.sThumbRY < -MERGE_DEAD_ZONE)
			ry += pad.state.sThumbRY;
		merged.thumbLX += pad.thumbLX;
		merged.thumbLY += pad.thumbLY;
		merged.thumbRX += pad.thumbRX;
		merged.thumbRY += pad.thumbRY;
		merged.state.wButtons |= pad.state.wButtons;
		merged.pressedButtons |= pad.pressedButtons;
		merged.lastButtons |= pad.lastButtons;
		for (int i = 0; i < 8; i++)
		{
			merged.state.bAnalogButtons[i] |= pad.state.bAnalogButtons[i];
			merged.lastAnalogButtons[i] |= pad.lastAnalogButtons[i];
			merged.pressedAnalogButtons[i] |= pad.pressedAnalogButtons[i];
		}
	}
	// (Truncated to 16 bits, as in the original.)
	merged.state.sThumbLX = (SHORT)lx;
	merged.state.sThumbLY = (SHORT)ly;
	merged.state.sThumbRX = (SHORT)rx;
	merged.state.sThumbRY = (SHORT)ry;
}

// Starts the fade out and launch of what SetLaunchTarget set.
static void StartLaunch(CEvoxApp *app)
{
	app->m_launchPending = true;
	app->m_state = STATE_LAUNCH;
	app->m_inputEnabled = false;
}

static void ShowFlashScreen(CEvoxApp *app, const char *path, bool fromOutside)
{
	app->m_action = 0;
	app->m_state = STATE_FLASH_FADE_IN;
	app->m_inputEnabled = false;
	app->m_showFlash = true;
	if (fromOutside)
		app->m_flashNow = true;
	app->m_flashStep = 0;
	strcpy(app->m_flashFile, path);
}

static void OpenSettings(CEvoxApp *app, bool fromMenu)
{
	app->m_state = STATE_SETTINGS_FADE_OUT;
	app->m_action = 0;
	app->m_inputEnabled = false;
	app->m_showSettings = true;
	app->m_settingsAlpha = 0;
	app->m_settingsRow = 0;
	app->m_settingsTop = 0;
	app->m_settingsFromMenu = fromMenu;
}

static MenuItem *SelectedItem(CEvoxApp *app)
{
	return app->m_menu->GetItem(app->m_menu->m_selected);
}

// The menu's chosen action (the switch in 0x0001DDB0). Returns true if the
// action was taken and m_action should be cleared.
static bool DoAction(CEvoxApp *app)
{
	int action = app->m_action;
	switch (action)
	{
	case ACTION_NONE:
		return false;
	case ACTION_FLASH_BIOS:
		app->m_state = STATE_MENU_OPEN;
		app->m_nextMenu = &g_menuBios;
		return true;
	case ACTION_FLASH_BIOS_FILE:
		// The BIOS flash screen (a message screen on the item's file).
		g_flashChipId[0] = 0xFF;
		g_flashChipId[1] = 0xFF;
		g_flashText1[0] = 0;
		g_flashText2[0] = 0;
		ShowFlashScreen(app, SelectedItem(app)->path, false);
		return false;
	case ACTION_MS_DASH:
		// The MS dashboard.
		SetLaunchTarget(g_msDashPath);
		app->m_action = 0;
		g_launchIgr = g_igrEnabled;
		StartLaunch(app);
		return false;
	case ACTION_MENU_4:
		app->m_state = STATE_MENU_OPEN;
		app->m_nextMenu = &g_menuMisc;
		return true;
	case ACTION_QUICK_REBOOT:
		StopNetwork();
		HalReturnToFirmware(HalHaltRoutine);
	case ACTION_LAUNCH:
	{
		// Launch the selected item.
		app->m_action = 0;
		MenuItem *item = SelectedItem(app);
		SetLaunchTarget(item->path);
		if (SelectedItem(app)->flags & LAUNCH_CMD)
			SetLaunchDebugData(SelectedItem(app)->launchData);
		if (SelectedItem(app)->flags & LAUNCH_NO_D_MOUNT)
			g_launchKeepPath = false;
		g_tsrLaunchFlags = 0;
		if (SelectedItem(app)->flags & LAUNCH_SWAPSTICK_MOVE)
			g_tsrLaunchFlags |= 1;
		if (SelectedItem(app)->flags & LAUNCH_SWAPSTICK_PRESS)
			g_tsrLaunchFlags |= 2;
		switch (SelectedItem(app)->flags & LAUNCH_REGION_MASK)
		{
		case 0x1000:
			g_gameRegionOverride = 2;
			break;
		case 0x2000:
			g_gameRegionOverride = 3;
			break;
		case 0x3000:
			g_gameRegionOverride = 4;
			break;
		}
		g_launchIgr = g_igrEnabled;
		StartLaunch(app);
		return false;
	}
	case ACTION_SETTINGS:
		OpenSettings(app, true);
		BuildSettingsScreen(app);
		return false;
	case ACTION_POWER_OFF:
	{
		// Quirk: also logs the IRQL to e:\dump.txt, a debugging leftover.
		app->m_action = 0;
		KIRQL old = KeRaiseIrqlToDpcLevel();
		KIRQL current = KeGetCurrentIrql();
		HalInitiateShutdown();
		KfLowerIrql(old);
		FILE *file = fopen("e:\\dump.txt", "wt");
		fprintf(file, "%d\n", current);
		fclose(file);
		return false;
	}
	case ACTION_BACKUP:
		// The EEPROM backup.
		app->m_inputEnabled = false;
		app->m_state = STATE_BACKUP_FADE_OUT;
		app->m_showBackup = true;
		return true;
	case ACTION_LOAD_SKIN:
		LoadSkin(app, SelectedItem(app)->path);
		return true;
	case ACTION_SKINS:
		app->m_state = STATE_MENU_OPEN;
		app->m_nextMenu = &g_menuSkins;
		return true;
	case ACTION_LAUNCH_DVD:
		// Launch the disc in the drive, with the player for its kind.
		app->m_action = 0;
		if (g_discType == DISC_DVD_VIDEO)
		{
			app->m_autoLaunchDvd = false;
			StartLaunch(app);
			SetLaunchTarget(app->m_dvdPlayer);
			g_launchIgr = g_igrEnabled;
		}
		if (g_discType == DISC_AUDIO)
		{
			app->m_autoLaunchAudio = false;
			StartLaunch(app);
			SetLaunchTarget(app->m_audioPlayer);
			g_launchIgr = g_igrEnabled;
		}
		if (g_discType == DISC_GAME || g_discType == DISC_EVOX)
		{
			app->m_autoLaunchAudio = false;   // Quirk: the audio flag, as below
			StartLaunch(app);
			SetLaunchTarget("d:\\default.xbe");
			g_launchIgr = g_igrEnabled;
		}
		return false;
	case ACTION_FULL_REBOOT:
		// Writes 0 to SMC register 0x1B before the halt routine.
		StopNetwork();
		HalWriteSMBusValue(0x20, 0x1B, FALSE, 0);
		HalReturnToFirmware(HalHaltRoutine);
	case ACTION_TRAINERS:
		app->m_state = STATE_MENU_OPEN;
		app->m_nextMenu = &g_menuTrainers;
		return true;
	case ACTION_TRAINER:
		OpenSettings(app, false);
		OpenTrainerOptions(app, SelectedItem(app)->path);
		return false;
	case ACTION_SECTION:
		// A section: open its menu.
		app->m_state = STATE_MENU_OPEN;
		app->m_nextMenu = SelectedItem(app)->submenu;
		return true;
	default:
		if (action >= ACTION_SCRIPT_FIRST && action < ACTION_SCRIPT_FIRST + 100)
		{
			// [Action_xx] scripts from evox.ini.
			g_actionScript = action - ACTION_SCRIPT_FIRST;
			app->m_action = 0;
			app->m_inputEnabled = false;
			app->m_showActions = true;
			app->m_actionsAlpha = 0;
			app->m_scriptAlpha = 0;
			app->m_state = STATE_ACTIONS_FADE_OUT;
			app->m_scriptConfirmed = false;
			PrepareActionScript(app);
		}
		return true;
	}
}

static void FadeIn(float &fade)
{
	fade += 8.0f;
	if (fade > 255.0f)
		fade = 255.0f;
}

static void FadeOut(float &fade)
{
	fade -= 8.0f;
	if (fade < 0.0f)
		fade = 0.0f;
}

static void Settle(CEvoxApp *app)
{
	app->m_inputEnabled = true;
	app->m_state = STATE_IDLE;
}

// The transition step (the second switch in 0x0001DDB0). Returns true when
// Run should return (the launch fade is done).
static bool StepState(CEvoxApp *app)
{
	switch (app->m_state)
	{
	case STATE_LAUNCH:
		app->m_launchFade += 0.01f;
		return app->m_launchFade > 1.0f;
	case STATE_MENU_FADE_IN:
		app->m_menuFade += 8.0f;
		if (app->m_menuFade > 255.0f)
		{
			app->m_menuFade = 255.0f;
			Settle(app);
		}
		break;
	case STATE_MENU_FADE_OUT:
		app->m_menuFade -= 8.0f;
		if (app->m_menuFade < 0.0f)
		{
			app->m_inputEnabled = false;
			app->m_menuFade = 0.0f;
			app->m_state = STATE_IDLE;
		}
		break;
	case STATE_BACKUP_FADE_OUT:
		FadeOut(app->m_menuFade);
		app->m_backupAlpha += 8;
		if (app->m_backupAlpha > 255)
		{
			StartBackupThread();
			app->m_state = STATE_BACKUP_RUNNING;
			app->m_backupAlpha = 255;
		}
		break;
	case STATE_BACKUP_FADE_IN:
		FadeIn(app->m_menuFade);
		app->m_backupAlpha -= 8;
		if (app->m_backupAlpha < 0)
		{
			app->m_showBackup = false;
			app->m_backupAlpha = 0;
			Settle(app);
		}
		break;
	case STATE_MENU_OPEN:
	case STATE_MENU_BACK:
		app->m_menuFade -= 8.0f;
		if (app->m_menuFade < 0.0f)
		{
			if (app->m_state == STATE_MENU_OPEN)
				g_menuStack[g_menuDepth++] = app->m_menu;
			app->m_state = STATE_MENU_FADE_IN;
			app->m_inputEnabled = false;
			app->m_menuFade = 0.0f;
			app->m_menu = app->m_nextMenu;
		}
		break;
	case STATE_ACTIONS_FADE_OUT:
		FadeOut(app->m_menuFade);
		app->m_actionsAlpha += 8;
		if (app->m_actionsAlpha > 255)
		{
			app->m_state = STATE_ACTIONS_SHOWN;
			app->m_actionsAlpha = 255;
		}
		break;
	case STATE_ACTIONS_FADE_IN:
		FadeIn(app->m_menuFade);
		app->m_actionsAlpha -= 8;
		if (app->m_actionsAlpha < 0)
		{
			app->m_showActions = false;
			app->m_actionsAlpha = 0;
			Settle(app);
		}
		break;
	case STATE_SCRIPT_RUNNING:
		if (g_scriptThread == NULL)
			app->m_state = STATE_SCRIPT_DONE;
		break;
	case STATE_SCRIPT_START:
		app->m_scriptAlpha += 8;
		if (app->m_scriptAlpha > 255)
			app->m_scriptAlpha = 255;
		app->m_actionsAlpha -= 8;
		if (app->m_actionsAlpha < 0)
		{
			app->m_state = STATE_SCRIPT_RUNNING;
			app->m_actionsAlpha = 0;
			StartScriptThread();
		}
		break;
	case STATE_SCRIPT_DONE:
		FadeIn(app->m_menuFade);
		app->m_scriptAlpha -= 8;
		if (app->m_scriptAlpha < 0)
		{
			app->m_state = STATE_IDLE;
			app->m_inputEnabled = true;
			app->m_showActions = false;
			app->m_actionsAlpha = 0;
			// A script can leave a message to show.
			if (g_scriptFlashPending)
			{
				ShowFlashScreen(app, g_scriptFlashFile, true);
				g_scriptFlashPending = false;
			}
		}
		break;
	case STATE_FLASH_FADE_IN:
		app->m_flashAlpha += 8;
		if (app->m_flashAlpha > 255)
		{
			app->m_state = STATE_FLASH_SHOWN;
			app->m_flashAlpha = 255;
		}
		break;
	case STATE_FLASH_FADE_OUT:
		app->m_flashAlpha -= 8;
		if (app->m_flashAlpha < 0)
		{
			app->m_showFlash = false;
			app->m_flashAlpha = 0;
			Settle(app);
		}
		break;
	case STATE_SETTINGS_FADE_OUT:
		FadeOut(app->m_menuFade);
		app->m_settingsAlpha += 8;
		if (app->m_settingsAlpha > 255)
		{
			app->m_state = STATE_SETTINGS_SHOWN;
			app->m_settingsAlpha = 255;
			app->m_showMenu = false;
		}
		break;
	case STATE_SETTINGS_FADE_IN:
		app->m_showMenu = true;
		FadeIn(app->m_menuFade);
		app->m_settingsAlpha -= 8;
		if (app->m_settingsAlpha < 0)
		{
			app->m_showSettings = false;
			app->m_settingsAlpha = 0;
			Settle(app);
		}
		break;
	}
	return false;
}

// [Misc] AutoLaunchDVD/Audio/Games: launch a disc as soon as it's detected.
static void AutoLaunch(CEvoxApp *app)
{
	if (app->m_autoLaunchDvd && g_discType == DISC_DVD_VIDEO)
	{
		app->m_autoLaunchDvd = false;
		StartLaunch(app);
		SetLaunchTarget(app->m_dvdPlayer);
		g_launchIgr = g_igrEnabled;
	}
	if (app->m_autoLaunchAudio && g_discType == DISC_AUDIO)
	{
		app->m_autoLaunchAudio = false;
		StartLaunch(app);
		SetLaunchTarget(app->m_audioPlayer);
		g_launchIgr = g_igrEnabled;
	}
	if (app->m_autoLaunchGames && g_discType == DISC_GAME)
	{
		// Quirk: clears the audio flag, not the games one; the launch is
		// started again each frame until it happens.
		app->m_autoLaunchAudio = false;
		StartLaunch(app);
		SetLaunchTarget("d:\\default.xbe");
		g_launchIgr = g_igrEnabled;
	}
}

// 0x0001DDB0
void CEvoxApp::Run()
{
	LARGE_INTEGER frequency, now, last;
	QueryPerformanceFrequency(&frequency);
	float secondsPerTick = 1.0f / (float)frequency.QuadPart;
	QueryPerformanceCounter(&now);
	last = now;
	LONGLONG appTicks = 0;

	m_menu = &g_menuMain;
	m_savedScreenAlpha = 1.0f;
	m_launchPending = false;
	m_showMenu = true;
	m_cursor = 0;
	m_scrollY = -100;
	m_inputEnabled = false;
	m_action = 0;
	m_showActions = false;
	m_showSettings = false;
	m_settingsRow = 0;
	m_settingsTop = 0;
	m_backupAlpha = 0;
	m_showBackup = false;
	m_frameCount = 0;
	m_menuFade = 0.0f;
	m_state = STATE_MENU_FADE_IN;
	m_showFlash = false;
	m_flashAlpha = 0;
	m_flashStep = 0;
	m_flashNow = false;
	m_menuAlpha = 255;
	m_unknown10D4 = 0;
	m_launchFade = 0.0f;
	m_unknown192C = 0;
	m_itemFlags = 0;
	m_nextMenu = &g_menuMain;

	for (;;)
	{
		m_frameCount++;
		m_remoteKey = ReadRemote();
		ReadGamepads(m_gamepads);
		MergeGamepads(this);
		m_keystroke = ReadDebugKeyboard();
		m_keyVirtual = m_keystroke != NULL ? m_keystroke->VirtualKey : 0;
		m_keyAscii = m_keystroke != NULL ? m_keystroke->Ascii : 0;

		// Timing, as in the XDK sample framework.
		QueryPerformanceCounter(&now);
		LONGLONG elapsed = now.QuadPart - last.QuadPart;
		last = now;
		LONGLONG elapsedApp = m_paused ? 0 : elapsed;
		appTicks += elapsedApp;
		m_time = now.QuadPart * secondsPerTick;
		m_elapsedTime = elapsed * secondsPerTick;
		m_appTime = appTicks * secondsPerTick;
		m_elapsedAppTime = elapsedApp * secondsPerTick;
		g_fpsFrames++;
		if (m_time - g_fpsLastTime > 1.0f)
		{
			m_fps = g_fpsFrames / (m_time - g_fpsLastTime);
			g_fpsFrames = 0;
			g_fpsLastTime = m_time;
			swprintf(m_frameRate, 20, L"%0.02f fps", m_fps);
		}

		Render();

		// [Misc] ChameleonLed >= 2 blinks the LED: on and off every
		// ChameleonLed frames.
		if (g_chameleonFound && (unsigned)g_chameleonLed >= 2)
		{
			unsigned phase = g_ledBlink / (unsigned)g_chameleonLed;
			if (phase == 0)
			{
				ChameleonSetLed(false);
				g_ledBlink++;
			}
			else if (phase == 1)
			{
				ChameleonSetLed(true);
				g_ledBlink++;
			}
			else
			{
				g_ledBlink = 1;
			}
		}
		// The selected item can set the LED's color.
		if (m_action != 0 && g_chameleonFound)
		{
			if (m_itemFlags & ITEM_CHAMELEON_BANK)
				ChameleonSelectBank(m_itemFlags & ITEM_CHAMELEON_BANK);
			if (m_itemFlags & ITEM_CHAMELEON_RELEASE_D0)
				ChameleonReleaseD0(false);
		}

		if (DoAction(this))
			m_action = 0;

		// A launch asked for over the network.
		if (DebugServerWantsLaunch(g_debugServer))
		{
			g_launchIgr = g_igrEnabled;
			m_launchPending = true;
			return;
		}
		if (m_ftpServer != NULL)
		{
			if (FtpServerWantsLaunch(m_ftpServer))
			{
				g_launchIgr = g_igrEnabled;
				m_launchPending = true;
				return;
			}
			const char *message = FtpServerTakeFlashFile(m_ftpServer);
			if (message != NULL)
				ShowFlashScreen(this, message, true);
		}

		if (StepState(this))
			return;
		AutoLaunch(this);

		// Back (button, remote, backspace) resets the screen saver and goes
		// back a menu. Quirk: it's the button being held, not pressed, so
		// holding it goes back again after each fade.
		bool back = (m_pad.state.wButtons & XINPUT_GAMEPAD_BACK) || m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_B] ||
			m_keyVirtual == VK_BACKSPACE || m_remoteKey == REMOTE_KEY_BACK;
		if (!back)
			continue;
		g_screenSaverDue = 60000 * g_screenSaverMinutes + KeTickCount;
		if (m_state != STATE_IDLE || g_menuDepth == 0)
			continue;
		m_nextMenu = g_menuStack[--g_menuDepth];
		m_state = STATE_MENU_BACK;
	}
}

// 0x0001D130
void CEvoxApp::Render()
{
	D3DDevice_Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0f, 0);
	DrawBackground(this);
	DrawLogo(this);
	DrawSkinTexts(this);
	if (m_showMenu)
		DrawMainMenu(this);
	if (m_showActions)
		DrawActionsScreen(this);
	if (m_showSettings)
		DrawSettingsScreen(this);
	if (m_showBackup)
		DrawBackupScreen(this);
	if (m_showFlash)
		DrawFlashScreen(this);
	if (m_state == STATE_LAUNCH)
		DrawFadedQuad((D3DBaseTexture *)m_launchImage, m_launchFade, (const QuadVertex *)m_launchQuad);

	// The previous dashboard's last frame, fading out over the first frames.
	if (m_hasSavedScreen == TRUE)
	{
		// The texture is linear, so its coordinates are in texels.
		QuadVertex quad[4] = {
			{-0.5f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f},
			{639.5f, -0.5f, 0.0f, 0.0f, 640.5f, 0.0f},
			{639.5f, 479.5f, 0.0f, 0.0f, 640.5f, 480.5f},
			{-0.5f, 479.5f, 0.0f, 0.0f, 0.0f, 480.5f},
		};
		DrawFadedQuad((D3DBaseTexture *)m_savedTexture, m_savedScreenAlpha, quad);
		m_savedScreenAlpha -= 0.01f;
		if (m_savedScreenAlpha < 0.0f)
		{
			// Quirk: the surface taken from it is never released.
			D3DResource_Release((D3DResource *)m_savedTexture);
			m_savedTexture = NULL;
			m_hasSavedScreen = FALSE;
		}
	}

	if (m_pad.pressedAnalogButtons[XINPUT_GAMEPAD_BLACK] || m_keyVirtual == VK_PRINTSCREEN)
		XGWriteSurfaceToFile(m_backBuffer, "e:\\screendump.bmp");

	// The screen saver: after [Misc] ScreenSaver minutes without Back, the
	// screen dims step by step to [Misc] ShadeLevel percent, and comes back
	// the same way.
	if (g_screenSaverMinutes != 0)
	{
		DWORD level = g_screenSaverLevel;
		bool draw = true;
		if (KeTickCount <= g_screenSaverDue)
		{
			if (level == 0)
				draw = false;
			else
				g_screenSaverLevel = level -= 2;
		}
		else if (level < (DWORD)g_shadeLevel)
		{
			g_screenSaverLevel = level += 2;
		}
		if (draw && level != 0)
		{
			DWORD shade = (DWORD)(level * 2.55) << 24;
			DrawRect(0.0f, 0.0f, 640.0f, 480.0f, shade, shade);
		}
	}

	D3DDevice_Swap(0);
	UpdateSntp();
	UpdateClockAndInfo();
	UpdateDvdTray();
	UpdateMemoryUnits();
}
