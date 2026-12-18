#include "common/Fields.h"

#include <stddef.h>

char *g_fields[256];
int g_fieldCount;

// 0x0001EF60 (the same splitting as ParseLine, 0x000199E0)
bool ParseFields(char *text)
{
	g_fieldCount = 0;
	if (text == NULL)
		return false;
	for (int i = 0; i < 256; i++)
		g_fields[i] = (char *)"";
	enum { BETWEEN, QUOTED, PLAIN } state = BETWEEN;
	for (char *p = text; *p != 0; p++)
	{
		char c = *p;
		if (state == QUOTED)
		{
			if (c == '"')
			{
				*p = 0;
				state = BETWEEN;
			}
		}
		else if (state == PLAIN)
		{
			if (c == ',' || c == ' ' || c == '\t')
			{
				*p = 0;
				state = BETWEEN;
			}
		}
		else if (c != ' ' && c != '\t' && c != ',')
		{
			// Quirk: no check against the 256 slots.
			if (c == '"' && p[1] != 0)
			{
				g_fields[g_fieldCount++] = p + 1;
				state = QUOTED;
			}
			else
			{
				g_fields[g_fieldCount++] = p;
				state = PLAIN;
			}
		}
	}
	return g_fieldCount != 0;
}
