#include "app/Assets.h"
#include "common/Debug.h"

const ResourceTag g_mediaTags[] = {
	{"xray1.bmp", 0x28},
	{"xray2.bmp", 0x3C},
	{NULL, 0},
};

static const void *Section(const char *name)
{
	void *data = XLoadSection(name);
	if (data == NULL)
		DebugPrintf("Assets : section %s missing\n\r", name);
	return data;
}

const void *GetFontXpr()
{
	return Section("FONT_XPR");
}

const void *GetMediaXpr()
{
	return Section("MEDIA_XPR");
}

const void *GetLogoXbg()
{
	return Section("LOGO_XBG");
}

const void *GetEllNormal()
{
	return Section("ELL_NORMAL");
}

const void *GetEllDebug()
{
	return Section("ELL_DEBUG");
}

const void *GetEllLoader()
{
	return Section("ELL_LOADER");
}
