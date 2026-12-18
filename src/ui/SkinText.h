// <Token>s in skin texts (0x00020F50 and the table at 0x00095B20). Each
// token shows a text buffer that other code keeps up to date.
#pragma once

#include <wchar.h>

// The buffers. Sizes aren't known from the original; 64 characters each.
extern wchar_t g_textSpaceC[64];    // 0x0047BF48 <SpaceC> free space on C:
extern wchar_t g_textSpaceE[64];    // 0x0057E0B0 <SpaceE>
extern wchar_t g_textSpaceF[64];    // 0x0057D2E0 <SpaceF>
extern wchar_t g_textSpaceG[64];    // 0x0057E0F0 <SpaceG>
extern wchar_t g_textSpaceX[64];    // 0x0047C3A0 <SpaceX>
extern wchar_t g_textSpaceY[64];    // 0x0047C250 <SpaceY>
extern wchar_t g_textSpaceZ[64];    // 0x0047C210 <SpaceZ>
extern wchar_t g_textTime[64];      // 0x0057DC28 <Time>
extern wchar_t g_textIp[64];        // 0x0057D320 <IP>
extern wchar_t g_textName[64];      // 0x0047D1E0 <Name>
extern wchar_t g_textVersion[64];   // 0x0047C098 <Version>
extern wchar_t g_textBiosVersion[64];   // 0x0047C318 <BIOSVer>
extern wchar_t g_textKernelVersion[64]; // 0x0047CCE0 <KernelVer>
extern wchar_t g_textRdName[64];    // 0x0057D260 <RDName>
extern wchar_t g_textCd[64];        // 0x0057E530 <CD> the DVD drive's state
extern wchar_t g_textTemp1[64];     // 0x0047C420 <Temp1>
extern wchar_t g_textTemp2[64];     // 0x0047C168 <Temp2>
extern wchar_t g_textTemp3[64];     // 0x0047CD60 <Temp3> the hard disk's (SMART)

// 0x00020F50: text with each <Token> replaced (case-insensitive). An unknown
// token becomes "Env error!"; a '<' without its '>' makes the whole result
// "Error in string!". The result is a shared static buffer.
const wchar_t *ExpandSkinText(const wchar_t *text);
