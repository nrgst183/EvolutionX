#include "common/Platform.h"
#include "ui/SkinText.h"

#include <string.h>

wchar_t g_textSpaceC[64], g_textSpaceE[64], g_textSpaceF[64], g_textSpaceG[64];
wchar_t g_textSpaceX[64], g_textSpaceY[64], g_textSpaceZ[64];
wchar_t g_textTime[64], g_textIp[64], g_textName[64], g_textVersion[64];
wchar_t g_textBiosVersion[64], g_textKernelVersion[64], g_textRdName[64], g_textCd[64];
wchar_t g_textTemp1[64], g_textTemp2[64], g_textTemp3[64];

static const struct
{
	const wchar_t *name;
	const wchar_t *value;
} g_tokens[] = {
	{L"SpaceC", g_textSpaceC}, {L"SpaceE", g_textSpaceE}, {L"SpaceF", g_textSpaceF},
	{L"SpaceG", g_textSpaceG}, {L"SpaceX", g_textSpaceX}, {L"SpaceY", g_textSpaceY},
	{L"SpaceZ", g_textSpaceZ}, {L"Time", g_textTime}, {L"IP", g_textIp}, {L"Name", g_textName},
	{L"Version", g_textVersion}, {L"BIOSVer", g_textBiosVersion}, {L"KernelVer", g_textKernelVersion},
	{L"RDName", g_textRdName}, {L"CD", g_textCd}, {L"CrLf", L"\n"},
	{L"Temp1", g_textTemp1}, {L"Temp2", g_textTemp2}, {L"Temp3", g_textTemp3},
};

static wchar_t g_expanded[0x200];   // 0x0047C4E0

// 0x00020F50
const wchar_t *ExpandSkinText(const wchar_t *text)
{
	size_t length = 0;
	while (*text != 0)
	{
		if (*text != L'<')
		{
			// Quirk: no bounds check on the result, as in the original.
			g_expanded[length++] = *text++;
			continue;
		}
		wchar_t name[64];
		int nameLength = 0;
		const wchar_t *p = text + 1;
		while (*p != L'>')
		{
			if (*p == 0)
				return L"Error in string!";
			name[nameLength++] = *p++;
		}
		name[nameLength] = 0;
		text = p + 1;

		g_expanded[length] = 0;
		size_t i;
		for (i = 0; i < sizeof(g_tokens) / sizeof(g_tokens[0]); i++)
		{
			if (_wcsicmp(g_tokens[i].name, name) == 0)
				break;
		}
		wcscat(g_expanded, i < sizeof(g_tokens) / sizeof(g_tokens[0]) ? g_tokens[i].value : L"Env error!");
		length = wcslen(g_expanded);
	}
	g_expanded[length] = 0;
	return g_expanded;
}
