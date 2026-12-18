#include "app/App.h"
#include "app/Assets.h"
#include "app/Globals.h"
#include "app/State.h"
#include "net/Ftp.h"
#include "net/DebugServer.h"
#include "ui/Menus.h"
#include "ui/Skin.h"
#include "common/Debug.h"
#include "common/IniFile.h"
#include "input/Remote.h"

#include <d3dx8.h>
#include <stddef.h>
#include <string.h>

// The layout checks below use offsetof on a class with a vtable; fine for
// this compiler and layout.
#pragma clang diagnostic ignored "-Winvalid-offsetof"

EVOX_LAYOUT(offsetof(CEvoxApp, m_d3d) == 0x48, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_gamepads) == 0xA4, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_pad) == 0xA8, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_state) == 0x284, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_showSettings) == 0xEA0, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_menu) == 0xFBC, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_launchFade) == 0x10E4, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_skinTexts) == 0x14F0, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_keystroke) == 0x1920, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_itemFlags) == 0x1930, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_font) == 0x184, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_logo) == 0x200, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_ftpServer) == 0xFB0, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_dvdPlayer) == 0x10ED, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_autoLaunchGames) == 0x14EE, "CEvoxApp layout");
EVOX_LAYOUT(offsetof(CEvoxApp, m_launchPending) == 0x193C, "CEvoxApp layout");
EVOX_LAYOUT(sizeof(CEvoxApp) == 0x1940, "CEvoxApp layout");

D3DDevice *g_device;
void *g_debugServer;
DWORD g_screenSaverLevel;

CItemList g_menuMisc, g_menuMain, g_menuBios, g_menuTrainers, g_menuSkins;
CItemList *g_menuStack[258];
int g_menuDepth;
char g_emptyToken[0x100];

// 0x0001CFE0
CEvoxApp::CEvoxApp()
{
	m_d3d = NULL;
	m_device = NULL;
	m_depthBuffer = NULL;
	m_backBuffer = NULL;
	m_time = m_elapsedTime = m_appTime = m_elapsedAppTime = 0.0f;
	m_paused = FALSE;
	m_fps = 0.0f;
	m_frameRate[0] = 0;

	memset(&m_d3dpp, 0, sizeof(m_d3dpp));
	m_d3dpp.BackBufferWidth = 640;
	m_d3dpp.BackBufferHeight = 480;
	m_d3dpp.BackBufferFormat = D3DFMT_A8R8G8B8;
	m_d3dpp.BackBufferCount = 1;
	m_d3dpp.EnableAutoDepthStencil = TRUE;
	m_d3dpp.AutoDepthStencilFormat = D3DFMT_D24S8;
	m_d3dpp.SwapEffect = D3DSWAPEFFECT_DISCARD;
	if (XGetVideoFlags() & XC_VIDEO_FLAGS_WIDESCREEN)
		m_d3dpp.Flags = D3DPRESENTFLAG_WIDESCREEN;

	m_preallocCount = 0;
	m_preallocTypes = NULL;
	m_showLogo = true;
	// (The rest is left to Create and the code that uses it; zeroed here so
	// the placeholders that stand in for that code see known values.)
	m_gamepads = NULL;
	m_background = NULL;
	m_backgroundVB = NULL;
	m_launchImage = NULL;
	m_hasSavedScreen = FALSE;
	m_savedSurface = NULL;
	m_savedTexture = NULL;
	m_logo = NULL;
	m_ftpServer = NULL;
	m_skinTexts = NULL;
	m_launchPending = false;
}

// 0x000173F0: m_media and m_font are destroyed by their own destructors.
CEvoxApp::~CEvoxApp()
{
}

// 0x0001D920
HRESULT CEvoxApp::Create()
{
	memset(g_emptyToken, 0, sizeof(g_emptyToken));

	DebugPrintf("XBApp: Creating Direct3D...\n");
	m_d3d = Direct3DCreate8(D3D_SDK_VERSION);
	if (m_d3d == NULL)
	{
		DebugPrintf("XBApp: Unable to create Direct3D!\n");
		return E_FAIL;
	}
	DebugPrintf("XBApp: Creating the D3D device...\n");
	HRESULT hr = m_d3d->CreateDevice(0, D3DDEVTYPE_HAL, NULL, D3DCREATE_HARDWARE_VERTEXPROCESSING, &m_d3dpp,
		(IDirect3DDevice8 **)&m_device);
	if (FAILED(hr))
	{
		DebugPrintf("XBApp: Could not create D3D device!\n");
		return hr;
	}
	g_device = m_device;
	D3DDevice_GetDepthStencilSurface(&m_depthBuffer);
	D3DDevice_GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &m_backBuffer);
	XInitDevices(m_preallocCount, m_preallocTypes);

	DebugPrintf("XBApp: Creating gamepad devices.");
	hr = CreateGamepads(&m_gamepads);
	if (FAILED(hr))
	{
		DebugPrintf("XBApp: Call to CreateGamepads() failed!\n");
		return hr;
	}
	if (FAILED(CreateRemotes()) || FAILED(CreateDebugKeyboard()))
		return E_FAIL;
	// Quirk: S_FALSE (1) here and below; main() treats anything but S_OK as
	// failure, without its "Fail" message.
	if (FAILED(m_font.Create(GetFontXpr())))
		return S_FALSE;

	// The previous dashboard's last frame, if it left one, to fade from.
	m_hasSavedScreen = FALSE;
	D3DSurface *saved = (D3DSurface *)AvGetSavedDataAddress();
	if (saved != NULL)
	{
		D3DDevice_CreateTexture(640, 480, 1, 0, D3DFMT_LIN_A8R8G8B8, D3DPOOL_DEFAULT, &m_savedTexture);
		D3DTexture_GetSurfaceLevel(m_savedTexture, 0, &m_savedSurface);
		D3DXLoadSurfaceFromSurface(m_savedSurface, NULL, NULL, saved, NULL, NULL, D3DX_FILTER_TRIANGLE, 0);
		m_hasSavedScreen = TRUE;
	}
	else
	{
		g_screenSaverLevel = 100;
	}

	if (FAILED(m_media.Create(GetMediaXpr(), MEDIA_RESOURCE_COUNT, g_mediaTags)))
		return S_FALSE;
	m_logo = new CMesh;
	// Quirk: if the mesh fails to load, Create still succeeds, with the rest
	// of the setup skipped.
	if (FAILED(m_logo->Create(GetLogoXbg(), &m_media)))
		return S_OK;

	D3DXMATRIX projection, view;
	D3DXMatrixPerspectiveFovLH(&projection, D3DX_PI / 4, 4.0f / 3.0f, 0.1f, 2000.0f);
	D3DDevice_SetTransform(D3DTS_PROJECTION, &projection);
	D3DXMatrixTranslation(&view, 0.0f, 0.0f, 60.0f);
	D3DDevice_SetTransform(D3DTS_VIEW, &view);

	m_ftpServer = NULL;
	g_debugServer = NULL;
	if (g_networkUp)
	{
		DebugPrintf("dash\t: Start Debug\n\r");
		g_debugServer = CreateDebugServer();
		DebugPrintf("dash\t: OK\n\r");
		DebugPrintf("dash\t: Start FTP\n\r");
		m_ftpServer = CreateFtpServer();
		DebugPrintf("dash\t: OK\n\r");
	}
	m_background = NULL;
	m_launchImage = NULL;
	m_skinTexts = NULL;
	LoadItems(this);

	// try {
	g_ini->Lock();
	m_autoLaunchDvd = g_ini->GetBool("Misc", "AutoLaunchDVD", true);
	m_autoLaunchAudio = g_ini->GetBool("Misc", "AutoLaunchAudio", true);
	m_autoLaunchGames = g_ini->GetBool("Misc", "AutoLaunchGames", true);
	// Quirk: both players default to the MS dashboard's path.
	char *value = g_ini->GetString("Misc", "DVDPlayer", g_msDashPath);
	char *path = value != NULL ? strtok(value, "\"") : NULL;
	if (path != NULL)   // (Fix: the original copies strtok's result unchecked; "" crashed it.)
		strcpy(m_dvdPlayer, path);
	value = g_ini->GetString("Misc", "AudioPlayer", g_msDashPath);
	path = value != NULL ? strtok(value, "\"") : NULL;
	if (path != NULL)   // (Fix: as above.)
		strcpy(m_audioPlayer, path);
	const char *skin = g_ini->GetString("Misc", "SkinName", "Original");
	g_ini->Unlock();
	// } catch (...) { g_ini->Unlock(); }
	LoadSkin(this, skin);
	return S_OK;
}

// 0x0001D0E0
void CEvoxApp::Destroy()
{
	SaveInGameModule(this);
	if (m_backgroundVB != NULL)
	{
		D3DResource_Release((D3DResource *)m_backgroundVB);
		m_backgroundVB = NULL;
	}
	if (m_device != NULL)
	{
		D3DDevice_Release();
		m_device = NULL;
	}
	// Quirk: Direct3D itself is dropped without a Release.
	m_d3d = NULL;
}
