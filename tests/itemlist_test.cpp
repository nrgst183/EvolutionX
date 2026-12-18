// Host test for CItemList (src/ui/ItemList.cpp): adding, indexing and the
// two sorts.
#include "ui/ItemList.h"
#include <stdio.h>
#include <wchar.h>

static int g_failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); g_failures++; } } while (0)

static bool Names(CItemList &list, const wchar_t *const *want, int count)
{
	int i = 0;
	for (MenuItem *item = list.m_head; item != NULL; item = item->next, i++)
	{
		if (i >= count || wcscmp(item->name, want[i]) != 0)
			return false;
		if (item->next != NULL && item->next->prev != item)
			return false;
	}
	return i == count && list.m_tail != NULL && list.m_tail->next == NULL;
}

int main()
{
	CItemList list;
	// The shared empty entry: an end marker named "XX", as in the original.
	CHECK(list.GetItem(0)->action == -1 && list.GetItem(0)->level == 0xFFFFFF && wcscmp(list.GetItem(0)->name, L"XX") == 0);
	list.Add(false, 0, 100, L"Games", NULL);
	list.MarkSortStart();
	list.Add(true, 1, 8, L"halo", "e:\\games\\halo\\default.xbe");
	list.Add(true, 1, 8, L"Burnout", "e:\\games\\burnout\\default.xbe");
	list.Add(true, 1, 8, L"azure", NULL);
	list.SortFromMark();
	const wchar_t *sorted[] = {L"Games", L"azure", L"Burnout", L"halo"};
	CHECK(Names(list, sorted, 4));
	CHECK(list.GetItem(3)->path != NULL && list.GetItem(3)->action == 8);
	CHECK(wcscmp(list.GetItem(1)->name, L"azure") == 0);
	CHECK(list.GetItem(9)->action == -1);   // past the end: the empty entry

	list.Add(false, 0xFFFFFF, -1, L"", NULL);
	list.SortAll();   // the end marker ("") sorts first
	CHECK(list.m_head->action == -1 && list.m_count == 5);

	CItemList menu;
	menu.Add(false, 0, 100, L"Title", NULL);
	menu.Add(false, 0, 100, L"Sub", NULL);
	menu.Add(true, 1, 8, L"First", NULL);
	CHECK(menu.ResetCursor() == menu.GetItem(2));
	CHECK(menu.m_selected == 2 && menu.m_scrollY == -60);

	printf(g_failures ? "%d FAILED\n" : "PASS\n", g_failures);
	return g_failures != 0;
}
