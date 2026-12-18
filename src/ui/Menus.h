// Building the menus: evox.ini's [Menu], and the lists made from folders
// (BIOS files, skins, trainers).
//
// [Menu] holds nested sections:
//   Section "Name" [ID_...]          a submenu; { and } on the next lines
//   {
//     Item "Name","e:\path\default.xbe" [ID_...]   launch (or another ID_ action)
//     Item "Name",@<action>[,"path"]                a raw action number
//     AutoAddItem "e:\games\"                       every default.xbe one or two
//                                                   folders down, named from its
//                                                   certificate
//     Line "Text",<level>                           an unselectable line
//     SortAll / SortStart / SortEnd                 sort this section's items
//   }
// Lines starting with # or ; are comments.
#pragma once

#include "common/Platform.h"

class CEvoxApp;
class CItemList;

// 0x0001D680: builds all the menus (also called again from the settings).
void LoadItems(CEvoxApp *app);
// 0x000195E0: writes the enabled trainers to E:\TDATA\EVOX\Evox.etf for the
// in-game module.
void SaveInGameModule(CEvoxApp *app);

// A trainer (q:\trainers\*.etm), loaded whole. The trainers list's items keep
// a pointer to one in MenuItem::path. 0x204 bytes.
struct Trainer
{
	char path[0x200];           // +0x000
	BYTE *data;                 // +0x200 the .etm file
};
// In an .etm: +0x00 DWORD size, +0x0E DWORD offset of the offset of the
// name, +0x12 DWORD offset of the zero-ended title id list, +0x22 BYTE
// enabled (set from the trainer's options screen).
#define ETM_SIZE(data)        (*(DWORD *)(data))
#define ETM_NAME(data)        ((const char *)(data) + *(DWORD *)((data) + *(DWORD *)((data) + 0x0E)))
#define ETM_TITLE_IDS(data)   ((const DWORD *)((data) + *(DWORD *)((data) + 0x12)))
#define ETM_ENABLED(data)     ((data)[0x22])
// +0x0A: offset of one byte per option (on/off); +0x0E: offset of a table of
// offsets: [0] the name, [1] comment lines (strings, an empty one ends them),
// [2...] the options' names, 0 ending the table.
#define ETM_OPTION_FLAGS(data) ((data) + *(DWORD *)((data) + 0x0A))
#define ETM_STRINGS(data)      ((const DWORD *)((data) + *(DWORD *)((data) + 0x0E)))

// 0x00018DC0: an XBE's title name from its certificate, or NULL if it can't
// be read. Points into a shared buffer.
const wchar_t *GetXbeTitle(const char *path);
