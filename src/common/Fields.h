// 0x0001EF60: splits a value into fields (separated by spaces, tabs and
// commas, or in double quotes), into shared globals. Used for [BIOS] Flash
// lines and the action scripts. Modifies the text. False if there are none.
#pragma once

extern char *g_fields[256];     // 0x0057DCB0 (missing ones are "")
extern int g_fieldCount;        // 0x0047C310

bool ParseFields(char *text);
