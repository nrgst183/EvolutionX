// evox.ini reader/writer (0x00011000-0x000117BF).
//
// The file is kept in memory as a list of sections, each a list of its raw
// lines ("Key = Value", comments and all). Lookups re-parse the lines each
// time. Values are returned in a buffer inside the object, so a value is only
// good until the next lookup; callers that hold one copy it. Callers that may
// run on several threads bracket their lookups with Lock()/Unlock().
#pragma once

#include "common/Platform.h"

struct IniLine                 // 8 bytes
{
	char *text;                // +0x00 the whole line, without the line break
	IniLine *next;             // +0x04
};

struct IniSection              // 0x2C bytes
{
	char name[32];             // +0x00
	IniSection *next;          // +0x20
	IniLine *lines;            // +0x24
	bool save;                 // +0x28 written back by Save() (false for merged-in files)
};

class CIniFile                 // 0x834 bytes
{
public:
	CIniFile();                                         // 0x00011000
	virtual ~CIniFile();                                // 0x00011060 (vtable 0x0007DAE8)

	void Lock();                                        // 0x00011070
	void Unlock();                                      // 0x00011080

	bool Load(const char *fileName);                    // 0x000111C0
	bool Merge(FILE *file);                             // 0x00011660
	bool SaveAs(const char *fileName);                  // 0x000112A0
	bool Save();                                        // 0x00011370

	// First line of a section (copied to m_line), or NULL. Leaves the section
	// current for NextLine().
	char *FirstLine(const char *section);               // 0x00011380
	char *NextLine();                                   // 0x000113F0

	// The value of key in section, or NULL if it isn't there.
	char *GetValue(const char *section, const char *key);       // 0x00011420
	// The next line with the same key as the last GetValue() (keys may repeat).
	char *GetNextValue();                                       // 0x000114E0
	// "yes" or "enable" (any case) is true; anything else false.
	bool GetBool(const char *section, const char *key, bool def);           // 0x00011730
	char *GetString(const char *section, const char *key, const char *def); // 0x00011780
	// Replaces the key's line, or adds the key (and the section) if missing.
	bool SetValue(const char *section, const char *key, const char *value); // 0x00011590

	bool m_writable;           // +0x830 false when running from DVD

private:
	IniSection *FindOrAddSection(const char *name, bool save);  // 0x00011090
	IniLine *AddLine(const char *text);                         // 0x00011120
	void ReadLines(FILE *file, bool save);                      // inlined in Load and Merge

	CRITICAL_SECTION m_lock;   // +0x004
	IniSection *m_sections;    // +0x020 the first is always "Root" (lines before any [section])
	IniSection *m_section;     // +0x024 current section
	IniLine *m_firstLine;      // +0x028 first line of the current section
	IniLine *m_lineIt;         // +0x02C current line
	char m_fileName[256];      // +0x030
	char m_value[512];         // +0x130
	char m_key[256];           // +0x330
	char m_newLine[512];       // +0x430
	char m_line[512];          // +0x630
};

extern CIniFile *g_ini;        // 0x00591A9C
