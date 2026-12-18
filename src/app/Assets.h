// The resources built into the XBE (the original has them in .data; this
// build embeds them as sections, see rxdk/EvoX-Xbox.vcxproj).
#pragma once

#include "xdk/PackedResource.h"

const void *GetFontXpr();       // 0x00083750: the menu font
const void *GetMediaXpr();      // 0x000CF240: textures for the logo mesh
const void *GetLogoXbg();       // 0x0033D240: the logo mesh

// The in-game module (src/app/InGameModule.cpp). Each module starts with its
// header (code size, relocation table size, entry, imports), which gives its
// size; the loader's size is its second dword.
const void *GetEllNormal();     // 0x00095D68: TSR_Type 1, 0x737C bytes
const void *GetEllDebug();      // 0x0009D0E8: TSR_Type 2, 0x31900 bytes
const void *GetEllLoader();     // 0x00596473: the loader, 0x4A2 bytes (copied to 0x80000010)

// 0x00094D70: names for the media XPR's resources (the mesh's textures).
extern const ResourceTag g_mediaTags[];
#define MEDIA_RESOURCE_COUNT 4
