// The menu's entries (0x00024E30-0x000251F1): a doubly linked list built
// from items.txt and the generated lists (games, trainers, ...), sortable by
// name, with a cursor for walking it by index.
#pragma once

#include "common/Platform.h"

// MenuItem::flags, from the ID_ keywords in evox.ini's [Menu] (0x00094BB0)
#define ITEM_CHAMELEON_BANK          0x0007  // ID_Chameleon_Bank_0..3: 4 + bank, selected on the Chameleon
#define ITEM_CHAMELEON_MODE_MASK     0x0038  // ID_Chameleon_Mode_1..4 (0x20, 0x30, 0x28, 0x38): shown only in that mode
#define ITEM_CHAMELEON_RELEASE_D0    0x0040  // ID_Chameleon_Release_D0
#define LAUNCH_NO_D_MOUNT            0x0100  // ID_No_D_Mount: one launch path, without the "device;" split
#define LAUNCH_CMD                   0x0200  // ID_CMD: the next field is passed as text launch data
#define LAUNCH_SWAPSTICK_MOVE        0x0400  // ID_SwapStick_Move \ (ID_SwapStick: both)
#define LAUNCH_SWAPSTICK_PRESS       0x0800  // ID_SwapStick_Press / g_tsrLaunchFlags bits 0 and 1
#define LAUNCH_REGION_MASK           0x3000  // ID_Reg_NA 0x1000, ID_Reg_J 0x2000, ID_Reg_ROW 0x3000

// MenuItem::action, the other ID_ keywords
enum MenuAction
{
	ACTION_NONE = 0,
	ACTION_FLASH_BIOS = 1,       // ID_Flash_Bios: the BIOS list
	ACTION_FLASH_BIOS_FILE = 2,  // ID_Flash_Bios_File (the BIOS list's items)
	ACTION_MS_DASH = 3,          // ID_MS_Dash
	ACTION_MENU_4 = 4,           // (opens g_menuMisc; no ID_ for it)
	ACTION_QUICK_REBOOT = 5,     // ID_Quick_Reboot
	ACTION_LAUNCH = 8,           // an Item with a path (the default)
	ACTION_SETTINGS = 9,         // ID_Settings
	ACTION_POWER_OFF = 10,       // ID_Power_Off
	ACTION_BACKUP = 11,          // ID_Backup (the EEPROM backup)
	ACTION_LOAD_SKIN = 12,       // the skins list's items
	ACTION_SKINS = 13,           // ID_Skins: the skins list
	ACTION_LAUNCH_DVD = 14,      // ID_Launch_DVD
	ACTION_FULL_REBOOT = 32,     // ID_Full_Reboot
	ACTION_TRAINERS = 33,        // ID_Trainer: the trainers list
	ACTION_TRAINER = 34,         // the trainers list's items (their options)
	ACTION_SECTION = 100,        // a Section: opens its submenu
	ACTION_SCRIPT_FIRST = 200,   // 200-299: [Action_xx] scripts
};

struct MenuItem                 // 0x2C bytes
{
	int level;                  // +0x00 nesting level (0xFFFFFF on the list's end marker)
	bool selectable;            // +0x04 the cursor stops here
	wchar_t *name;              // +0x08 the text shown
	int action;                 // +0x0C what selecting it does (8: launch an XBE, ...); -1 ends the list
	char *path;                 // +0x10 the XBE or other target, or NULL
	MenuItem *prev;             // +0x14
	MenuItem *next;             // +0x18
	class CItemList *submenu;   // +0x1C the menu a section item opens (action 100)
	DWORD data20;               // +0x20
	DWORD flags;                // +0x24 launch options (LAUNCH_*)
	char *launchData;           // +0x28 text launch data (LAUNCH_CMD)
};

class CItemList                 // 0x24 bytes
{
public:
	CItemList();                                            // 0x00024E30

	// Selects the first selectable entry (m_selected), moving m_scrollY
	// down 20 for each entry before it.
	MenuItem *ResetCursor();                                // 0x00024E50
	// The entry at index, walking from the cursor; a shared empty entry when
	// there's none.
	MenuItem *GetItem(unsigned index);                      // 0x00024E90
	MenuItem *Add(bool selectable, int level, int action, const wchar_t *name, const char *path);  // 0x00024EF0

	// Sorting by name (case-insensitive): everything, or the entries added
	// since MarkSortStart().
	void MarkSortStart();                                   // 0x000250B0
	void SortAll();                                         // 0x00025190
	void SortFromMark();                                    // 0x000251C0

	MenuItem *m_cursor;         // +0x00
	MenuItem *m_head;           // +0x04
	MenuItem *m_tail;           // +0x08
	unsigned m_cursorIndex;     // +0x0C
	MenuItem **m_array;         // +0x10 only while sorting
	int m_sortStart;            // +0x14
	int m_count;                // +0x18
	int m_selected;             // +0x1C the selected entry
	int m_scrollY;              // +0x20 starts at -100

private:
	void BuildArray();                                      // 0x000250C0
	void Relink();                                          // inlined in SortAll and SortFromMark
};

// 0x00024FE0: quicksort of items[left..right] by name. (The second
// parameter is passed but never used.)
void SortItemsByName(MenuItem **items, int unused, int left, int right);
