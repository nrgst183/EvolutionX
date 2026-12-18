// The dashboard application ("OpenX_Dash" in the debug output): the D3D
// device, input, the font, the logo mesh, and the menus. It lives on main()'s
// stack; 0x1940 bytes. The layout follows the XDK sample framework's
// CXBApplication for the first part (up to the merged gamepad).
#pragma once

#include "common/Platform.h"
#include "ui/ItemList.h"
#include "xdk/Font.h"
#include "xdk/Gamepad.h"
#include "xdk/Mesh.h"
#include "xdk/PackedResource.h"
#include <stdio.h>
#include <xkbd.h>

// m_state: the screen transition in progress (Run steps it each frame).
enum AppState
{
	STATE_IDLE = 0,
	STATE_LAUNCH = 1,             // fading out to launch a title
	STATE_MENU_FADE_IN = 2,
	STATE_MENU_FADE_OUT = 4,
	STATE_BACKUP_FADE_OUT = 5,    // then the EEPROM backup runs
	STATE_BACKUP_RUNNING = 6,
	STATE_BACKUP_FADE_IN = 7,
	STATE_MENU_OPEN = 8,          // fading out to m_nextMenu, pushing the current one
	STATE_MENU_BACK = 9,          // fading out to m_nextMenu, popped
	STATE_ACTIONS_FADE_OUT = 11,
	STATE_ACTIONS_SHOWN = 12,
	STATE_ACTIONS_FADE_IN = 13,
	STATE_SCRIPT_RUNNING = 14,
	STATE_SCRIPT_START = 15,
	STATE_SCRIPT_DONE = 16,
	STATE_FLASH_FADE_IN = 22,
	STATE_FLASH_SHOWN = 23,
	STATE_FLASH_FADE_OUT = 24,
	STATE_SETTINGS_FADE_OUT = 25,
	STATE_SETTINGS_SHOWN = 26,
	STATE_SETTINGS_FADE_IN = 27,
};

// A text the skin places on the screen; <tokens> in it are filled in each
// frame (ui/SkinText.h). 0x418 bytes.
struct SkinText
{
	float alpha;                // +0x000 0..1, times the menu alpha
	float x, y;                 // +0x004
	DWORD color;                // +0x00C RGB; the alpha comes from above
	DWORD flags;                // +0x010 FONT_*
	wchar_t text[0x200];        // +0x014
	SkinText *next;             // +0x414
};

class CEvoxApp
{
public:
	CEvoxApp();                  // 0x0001CFE0
	virtual ~CEvoxApp();         // 0x000173F0 (vtable 0x0007F56C; IDA's FLIRT misnames it strstreambuf::~strstreambuf)
	HRESULT Create();            // 0x0001D920
	void Run();                  // 0x0001DDB0
	void Render();               // 0x0001D130
	void Destroy();              // 0x0001D0E0

	D3DPRESENT_PARAMETERS m_d3dpp;      // +0x004
	IDirect3D8 *m_d3d;                  // +0x048
	D3DDevice *m_device;                // +0x04C
	D3DSurface *m_backBuffer;           // +0x050
	D3DSurface *m_depthBuffer;          // +0x054
	float m_time;                       // +0x058 seconds since the counter started
	float m_elapsedTime;                // +0x05C this frame
	float m_appTime;                    // +0x060 seconds while not paused
	float m_elapsedAppTime;             // +0x064
	BOOL m_paused;                      // +0x068
	float m_fps;                        // +0x06C
	wchar_t m_frameRate[20];            // +0x070 "%0.02f fps"
	BYTE m_unknown098[4];
	PXDEVICE_PREALLOC_TYPE m_preallocTypes; // +0x09C for XInitDevices (none)
	DWORD m_preallocCount;              // +0x0A0
	Gamepad *m_gamepads;                // +0x0A4
	Gamepad m_pad;                      // +0x0A8 all four ports merged
	CFont m_font;                       // +0x184
	CPackedResource m_media;            // +0x1D4 the logo's textures
	D3DTexture *m_background;           // +0x1E4 the skin's background
	D3DVertexBuffer *m_backgroundVB;    // +0x1E8 its quad
	D3DTexture *m_launchImage;          // +0x1EC faded in while launching (the skin's)
	DWORD m_unknown1F0;                 // +0x1F0
	BOOL m_hasSavedScreen;              // +0x1F4 the previous dashboard's last frame is in m_savedTexture
	D3DSurface *m_savedSurface;         // +0x1F8
	D3DTexture *m_savedTexture;         // +0x1FC
	CMesh *m_logo;                      // +0x200
	BYTE m_launchQuad[0x60];            // +0x204 4 vertices (x, y, z, rhw, u, v) for m_launchImage
	bool m_showLogo;                    // +0x264 true from the constructor
	BYTE m_pad265[3];
	int m_menuAlpha;                    // +0x268 0..255, for the skin texts
	float m_savedScreenAlpha;           // +0x26C fades 1 -> 0 over the first frames
	int m_cursor;                       // +0x270 index of the selected item
	bool m_showMenu;                    // +0x274
	BYTE m_pad275[3];
	int m_scrollY;                      // +0x278
	bool m_inputEnabled;                // +0x27C the menu takes input (no transition running)
	BYTE m_pad27D[3];
	int m_action;                       // +0x280 the selected item's action, for Run to carry out
	int m_state;                        // +0x284 AppState
	wchar_t m_scriptTitle[0x100];       // +0x288 [Action_xx] info
	wchar_t m_scriptWarnings[0x400];    // +0x488 [Action_xx] Warning lines
	wchar_t m_scriptProgress[0x100];    // +0xC88 [Action_xx] progress
	int m_scriptWarningCount;           // +0xE88
	bool m_scriptConfirmed;             // +0xE8C "Continue ?" is on Yes
	bool m_showActions;                 // +0xE8D the action-script screen
	BYTE m_padE8E[2];
	int m_actionsAlpha;                 // +0xE90 0..255
	int m_scriptAlpha;                  // +0xE94 0..255
	bool m_showBackup;                  // +0xE98 the EEPROM backup screen
	BYTE m_padE99[3];
	int m_backupAlpha;                  // +0xE9C
	bool m_showSettings;                // +0xEA0
	BYTE m_padEA1[3];
	int m_settingsAlpha;                // +0xEA4
	int m_settingsRow;                  // +0xEA8 the selected row on screen, 0-12
	int m_settingsTop;                  // +0xEAC the first entry shown
	BYTE m_unknownEB0[0xFB0 - 0xEB0];
	void *m_ftpServer;                  // +0xFB0
	DWORD m_frameCount;                 // +0xFB4
	float m_menuFade;                   // +0xFB8 0..255
	CItemList *m_menu;                  // +0xFBC the menu shown
	CItemList *m_nextMenu;              // +0xFC0
	bool m_showFlash;                   // +0xFC4 the Flash BIOS screen
	BYTE m_padFC5[3];
	int m_flashAlpha;                   // +0xFC8
	DWORD m_flashStep;                  // +0xFCC see ui/FlashScreen.cpp
	char m_flashFile[0x100];            // +0xFD0 the BIOS image to flash
	bool m_flashNow;                    // +0x10D0 flash without asking (started over FTP or by a script)
	BYTE m_pad10D1[3];
	DWORD m_unknown10D4;                // +0x10D4
	DWORD m_unknown10D8;                // +0x10D8
	FILE *m_itemsFile;                  // +0x10DC q:\items.txt while LoadItems runs ([Misc] UseItems)
	char *m_menuLine;                   // +0x10E0 the [Menu] line being parsed
	float m_launchFade;                 // +0x10E4 0..1
	int m_logoPosition;                 // +0x10E8 0 middle, 1-4 the corners (from the skin)
	bool m_autoLaunchDvd;               // +0x10EC [Misc] AutoLaunchDVD
	char m_dvdPlayer[0x200];            // +0x10ED [Misc] DVDPlayer
	bool m_autoLaunchAudio;             // +0x12ED [Misc] AutoLaunchAudio
	char m_audioPlayer[0x200];          // +0x12EE [Misc] AudioPlayer
	bool m_autoLaunchGames;             // +0x14EE [Misc] AutoLaunchGames
	BYTE m_pad14EF;
	SkinText *m_skinTexts;              // +0x14F0
	DWORD m_barColor1;                  // +0x14F4 [Skin_x] BarColor1 (RGB)
	DWORD m_barColor2;                  // +0x14F8 [Skin_x] BarColor2
	float m_barAlpha;                   // +0x14FC [Skin_x] BarAlpha
	DWORD m_menuColor1;                 // +0x1500 [Skin_x] MenuColor1
	DWORD m_menuColor2;                 // +0x1504 [Skin_x] MenuColor2
	DWORD m_menuColor3;                 // +0x1508 [Skin_x] MenuColor3
	int m_tokenCount;                   // +0x150C ParseLine's result
	char *m_tokens[256];                // +0x1510 (missing ones point at g_emptyToken)
	bool m_noTrainers;                  // +0x1910 no trainers found (the in-game module isn't written)
	bool m_settingsFromMenu;            // +0x1911
	BYTE m_pad1912[2];
	const wchar_t *m_settingsTitle;     // +0x1914 the trainer's name (when not m_settingsFromMenu)
	struct Trainer *m_trainer;          // +0x1918 the trainer whose options are shown
	int m_trainerOptions;               // +0x191C how many
	XINPUT_DEBUG_KEYSTROKE *m_keystroke;// +0x1920 this frame's, or NULL
	BYTE m_keyVirtual;                  // +0x1924
	BYTE m_keyAscii;                    // +0x1925
	BYTE m_pad1926[2];
	int m_remoteKey;                    // +0x1928
	DWORD m_unknown192C;                // +0x192C
	DWORD m_itemFlags;                  // +0x1930 the selected item's flags (launch options)
	int *m_gameRegionChoice;            // +0x1934 the settings entry's value (an index)
	int *m_tsrTypeChoice;               // +0x1938
	bool m_launchPending;               // +0x193C a title was chosen: launch it after shutting down
	BYTE m_pad193D[3];
};

extern D3DDevice *g_device;             // 0x0047BC5C
extern void *g_debugServer;             // 0x0047BC4C
extern DWORD g_screenSaverLevel;        // 0x0047BC54 the screen saver's dimming, 0..[Misc] ShadeLevel
extern char g_emptyToken[0x100];         // 0x003D84B8 "" for ParseLine's missing tokens (cleared by Create)

// The menus (CItemList each)
extern CItemList g_menuMisc;            // 0x0047BC60 (action 4; contents not identified yet)
extern CItemList g_menuMain;            // 0x0047BC84 the first one shown
extern CItemList g_menuBios;            // 0x0047BCA8 the BIOS files in q:\bios (ID_Flash_Bios)
extern CItemList g_menuTrainers;        // 0x0047BCCC q:\trainers\*.etm (ID_Trainer)
extern CItemList g_menuSkins;           // 0x0047BCF0 the skins (ID_Skins)
// The menus opened so far, for going back.
extern CItemList *g_menuStack[258];     // 0x003F9538
extern int g_menuDepth;                 // 0x003F9940
