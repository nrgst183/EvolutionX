#include "ui/ItemList.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// 0x000CF208: what GetItem gives for an index the list doesn't have (or an
// empty list, such as the BIOS menu with no BIOS files): an end marker
// (level 0xFFFFFF, action -1), selectable, named L"XX" (0x000818C0). Menus
// draw its name, so it must have one.
static MenuItem g_emptyItem = {0xFFFFFF, true, const_cast<wchar_t *>(L"XX"), -1};

// 0x00024E30
CItemList::CItemList()
{
	m_cursor = NULL;
	m_head = NULL;
	m_tail = NULL;
	m_cursorIndex = 0;
	m_selected = 0;
	m_scrollY = -100;
	m_count = 0;
	// Quirk: m_array and m_sortStart are left uninitialized; both are set
	// before they're read.
	m_array = NULL;
	m_sortStart = 0;
}

// 0x00024E50
MenuItem *CItemList::ResetCursor()
{
	m_selected = 0;
	m_scrollY = -100;
	m_cursor = m_head;
	for (m_cursorIndex = 0; m_cursor != NULL; m_cursor = m_cursor->next)
	{
		if (m_cursor->selectable)
			break;
		m_cursorIndex++;
		m_scrollY += 20;
		m_selected++;
	}
	return m_cursor;
}

// 0x00024E90
MenuItem *CItemList::GetItem(unsigned index)
{
	if (m_cursor == NULL)
	{
		m_cursor = m_head;
		m_cursorIndex = 0;
		if (m_cursor == NULL)
			return &g_emptyItem;
	}
	if (index == m_cursorIndex)
		return m_cursor;
	for (;;)
	{
		if (index <= m_cursorIndex)
		{
			m_cursor = m_cursor->prev;
			m_cursorIndex--;
		}
		else
		{
			m_cursor = m_cursor->next;
			m_cursorIndex++;
		}
		// Quirk: running off either end leaves the cursor NULL with the
		// index moved past it; the next call starts again from the head.
		if (m_cursor == NULL)
			return &g_emptyItem;
		if (index == m_cursorIndex)
			return m_cursor;
	}
}

// 0x00024EF0
MenuItem *CItemList::Add(bool selectable, int level, int action, const wchar_t *name, const char *path)
{
	MenuItem *item = new MenuItem;
	memset(item, 0, sizeof(*item));
	wchar_t *nameCopy = new wchar_t[wcslen(name) + 1];
	wcscpy(nameCopy, name);
	char *pathCopy = NULL;
	if (path != NULL)
	{
		pathCopy = new char[strlen(path) + 1];
		strcpy(pathCopy, path);
	}
	item->selectable = selectable;
	item->level = level;
	item->action = action;
	item->name = nameCopy;
	item->path = pathCopy;
	item->launchData = NULL;
	item->data20 = 0;
	item->flags = 0;

	if (m_head != NULL)
	{
		m_tail->next = item;
		item->prev = m_tail;
	}
	else
	{
		m_head = item;
	}
	m_count++;
	m_tail = item;
	return item;
}

// 0x00024FE0
void SortItemsByName(MenuItem **items, int unused, int left, int right)
{
	for (;;)
	{
		int i = left;
		int j = right;
		MenuItem *pivot = items[(left + right) / 2];
		do
		{
			while (_wcsicmp(items[i]->name, pivot->name) < 0)
				i++;
			while (_wcsicmp(items[j]->name, pivot->name) > 0)
				j--;
			if (i > j)
				break;
			MenuItem *swap = items[i];
			items[i++] = items[j];
			items[j--] = swap;
		} while (i <= j);
		if (j > left)
			SortItemsByName(items, unused, left, j);
		if (i >= right)
			return;
		left = i;
	}
}

// 0x000250B0
void CItemList::MarkSortStart()
{
	m_sortStart = m_count;
}

// 0x000250C0
void CItemList::BuildArray()
{
	m_cursor = m_head;
	m_array = new MenuItem *[m_count];
	for (int i = 0; i < m_count; i++)
	{
		m_array[i] = m_cursor;
		m_cursor = m_cursor->next;
	}
	m_cursor = NULL;
}

void CItemList::Relink()
{
	m_head = m_array[0];
	m_head->prev = NULL;
	for (int i = 0; i < m_count; i++)
	{
		if (i != m_count - 1)
			m_array[i]->next = m_array[i + 1];
		if (i != 0)
			m_array[i]->prev = m_array[i - 1];
	}
	m_tail = m_array[m_count - 1];
	m_tail->next = NULL;
	m_cursor = NULL;
	delete[] m_array;
	m_array = NULL;
}

// 0x00025190
void CItemList::SortAll()
{
	if (m_count < 2)
		return;
	BuildArray();
	SortItemsByName(m_array, m_count - 1, 0, m_count - 1);
	Relink();
}

// 0x000251C0
void CItemList::SortFromMark()
{
	if (m_count - m_sortStart < 2)
		return;
	BuildArray();
	SortItemsByName(m_array, m_count - 1, m_sortStart, m_count - 1);
	Relink();
}
