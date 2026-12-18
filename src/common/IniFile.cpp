#include "common/Platform.h"
#include "common/IniFile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

CIniFile *g_ini;               // 0x00591A9C

// 0x00011000
CIniFile::CIniFile()
{
	RtlInitializeCriticalSection(&m_lock);
	m_sections = new IniSection;
	strcpy(m_sections->name, "Root");
	m_sections->next = NULL;
	m_sections->lines = NULL;
	m_lineIt = NULL;
	m_firstLine = NULL;
	m_section = m_sections;
	m_writable = true;
	// (Fix: the original leaves Root's save flag uninitialized, and nothing
	// sets it later, so whether Save() kept the lines before the first
	// [section] depended on heap contents. They're always kept here.)
	m_sections->save = true;
}

// 0x00011060: only resets the vtable; the sections and lines are never freed
// (the one CIniFile lives as long as the dashboard).
CIniFile::~CIniFile()
{
}

// 0x00011070
void CIniFile::Lock()
{
	RtlEnterCriticalSection(&m_lock);
}

// 0x00011080
void CIniFile::Unlock()
{
	RtlLeaveCriticalSection(&m_lock);
}

// 0x00011090: names compare case-insensitively. An existing section becomes
// current with its line iterator reset; a new one is appended.
IniSection *CIniFile::FindOrAddSection(const char *name, bool save)
{
	IniSection *section = m_sections;
	if (_stricmp(section->name, name) != 0)
	{
		for (;;)
		{
			if (section->next == NULL)
			{
				IniSection *added = new IniSection;
				section->next = added;
				// Quirk: no length check; section names over 31 characters
				// overrun the node, as in the original.
				strcpy(added->name, name);
				added->next = NULL;
				added->lines = NULL;
				added->save = save;
				m_lineIt = NULL;
				m_firstLine = NULL;
				m_section = added;
				return added;
			}
			section = section->next;
			if (_stricmp(section->name, name) == 0)
				break;
		}
	}
	// Quirk: an existing section isn't made current (m_section keeps pointing
	// at the previous one); only its lines become the iteration list. Lines
	// added next go after them, which is what Load() needs for a section that
	// appears twice.
	m_lineIt = section->lines;
	m_firstLine = section->lines;
	return section;
}

// 0x00011120: appends a copy of text to the current section.
IniLine *CIniFile::AddLine(const char *text)
{
	char *copy = new char[strlen(text) + 1];
	strcpy(copy, text);
	IniLine *line = new IniLine;
	line->text = copy;
	line->next = NULL;

	if (m_lineIt == NULL && (m_lineIt = m_firstLine) == NULL)
	{
		m_firstLine = line;
		m_lineIt = line;
		m_section->lines = line;
		return line;
	}
	while (m_lineIt->next != NULL)
		m_lineIt = m_lineIt->next;
	m_lineIt->next = line;
	m_lineIt = line;
	return line;
}

// The loop shared by Load() and Merge() (inlined in both in the original).
// Blank lines are dropped (strtok skips them); everything else is kept
// verbatim, comments included, so Save() writes them back.
void CIniFile::ReadLines(FILE *file, bool save)
{
	char buffer[512];
	FindOrAddSection("Root", true);
	fgets(buffer, 511, file);
	// Quirk: tests the end-of-file flag before using the line just read, so a
	// last line without a line break is dropped.
	while (!feof(file))
	{
		char *text = strtok(buffer, "\r\n");
		if (text != NULL)
		{
			if (*text == '[')
				FindOrAddSection(strtok(buffer, "[]"), save);
			else
				AddLine(text);
		}
		fgets(buffer, 511, file);
	}
}

// 0x000111C0
bool CIniFile::Load(const char *fileName)
{
	strcpy(m_fileName, fileName);
	FILE *file = fopen(fileName, "rt");
	if (file == NULL)
		return false;
	ReadLines(file, true);
	fclose(file);
	return true;
}

// 0x00011660: adds another file's sections; Save() doesn't write those back
// (lines added to sections that already existed are written, though).
bool CIniFile::Merge(FILE *file)
{
	ReadLines(file, false);
	return true;
}

// 0x000112A0
bool CIniFile::SaveAs(const char *fileName)
{
	if (!m_writable)
		return false;
	FILE *file = fopen(fileName, "wt");   // (RXDK: text mode in xbox/RxdkCompat.cpp's fopen)
	if (file == NULL)
		return false;
	for (m_section = m_sections; m_section != NULL; m_section = m_section->next)
	{
		if (!m_section->save)
			continue;
		if (m_section != m_sections)
			fprintf(file, "[%s]\n\n", m_section->name);
		for (m_lineIt = m_section->lines; m_lineIt != NULL; m_lineIt = m_lineIt->next)
			fprintf(file, "%s\n", m_lineIt->text);
		fprintf(file, "\n");
	}
	fclose(file);
	return true;
}

// 0x00011370
bool CIniFile::Save()
{
	return SaveAs(m_fileName);
}

// 0x00011380
char *CIniFile::FirstLine(const char *section)
{
	for (m_section = m_sections; m_section != NULL; m_section = m_section->next)
	{
		if (_stricmp(m_section->name, section) == 0)
		{
			m_lineIt = m_section->lines;
			m_firstLine = m_section->lines;
			if (m_lineIt == NULL)
				return NULL;
			strcpy(m_line, m_lineIt->text);
			return m_line;
		}
	}
	return NULL;
}

// 0x000113F0
char *CIniFile::NextLine()
{
	if (m_lineIt != NULL)
		m_lineIt = m_lineIt->next;
	if (m_lineIt == NULL)
		return NULL;
	strcpy(m_line, m_lineIt->text);
	return m_line;
}

// The part of 0x00011420/0x000114E0 after the key matched: the rest of the
// line (strtok's saved position) with leading blanks and '=' and trailing
// blanks removed.
static char *TrimValue()
{
	char *value = strtok(NULL, "");
	if (value == NULL)
		return NULL;
	while (*value == ' ' || *value == '=' || *value == '\t')
		value++;
	char *end = value;
	while (*end != 0)
		end++;
	// Quirk: an empty value makes this step back past its start, into the
	// key's terminator (harmless: that byte is already 0 or a blank).
	do
		end--;
	while (*end == ' ' || *end == '\t');
	end[1] = 0;
	return value;
}

// 0x00011420
char *CIniFile::GetValue(const char *section, const char *key)
{
	strcpy(m_key, key);
	char *line = FirstLine(section);
	if (line == NULL)
		return NULL;
	for (;;)
	{
		strcpy(m_value, line);
		char *name = strtok(m_value, " =\t");
		// (Fix: a line of only blanks or '=' gives name == NULL, which the
		// original passed to _stricmp and crashed on.)
		if (name != NULL && _stricmp(m_key, name) == 0)
			break;
		line = NextLine();
		if (line == NULL)
			return NULL;
	}
	return TrimValue();
}

// 0x000114E0
char *CIniFile::GetNextValue()
{
	char *line = NextLine();
	if (line == NULL)
		return NULL;
	for (;;)
	{
		strcpy(m_value, line);
		char *name = strtok(m_value, " =\t");
		if (name != NULL && _stricmp(m_key, name) == 0)   // (Fix: as in GetValue)
			break;
		line = NextLine();
		if (line == NULL)
			return NULL;
	}
	char *value = TrimValue();
	// The original returns "" (not NULL) for a key with nothing after it.
	return value != NULL ? value : (char *)"";
}

// 0x00011590: lines are written as "Key\t\t= Value", or "Key\t= Value" for
// keys of 8 characters or more, to line up at tab stops.
bool CIniFile::SetValue(const char *section, const char *key, const char *value)
{
	const char *separator = strlen(key) < 8 ? "\t\t= " : "\t= ";
	sprintf(m_newLine, "%s%s%s", key, separator, value);
	if (GetValue(section, key) == NULL)
	{
		FindOrAddSection(section, true);
		AddLine(m_newLine);
		return false;
	}
	delete[] m_lineIt->text;
	m_lineIt->text = new char[strlen(m_newLine) + 1];
	strcpy(m_lineIt->text, m_newLine);
	// Quirk: the original returns whatever was left in al (the low byte of
	// strcpy's result, so usually nonzero): callers ignore it.
	return true;
}

// 0x00011730
bool CIniFile::GetBool(const char *section, const char *key, bool def)
{
	const char *value = GetValue(section, key);
	if (value == NULL)
		return def;
	return _stricmp(value, "yes") == 0 || _stricmp(value, "enable") == 0;
}

// 0x00011780
char *CIniFile::GetString(const char *section, const char *key, const char *def)
{
	char *value = GetValue(section, key);
	if (value != NULL)
		return value;
	strcpy(m_value, def);
	return m_value;
}
