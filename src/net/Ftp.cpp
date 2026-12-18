// The FTP server (0x00012760-0x00014EBF).
//
// CFtpServer's constructor binds port 21 and, with [FTP] Enable, starts a
// thread that accepts clients, one thread each. Only active mode (PORT) is
// supported: PORT connects the data socket at once, and LIST, RETR and STOR
// use it and close it. Paths are Unix-style with the drive letter as the
// first folder ("/E/Games/"); "/" lists the drives.
//
// Commands: USER (must be "xbox"), PASS ([FTP] Password), SYST, PWD, TYPE,
// PORT, LIST, CWD, CDUP, RETR, STOR, DELE, MKD, RMD, RNFR, RNTO, QUIT, and
// EvoX's own: FLASHBIOS <file>, EXECUTE <xbe>, DUMPMEM <adr> <len>,
// DUMPCDSECTOR / DUMPHDDSECTOR <sector> <count> (hex dumps on the control
// connection), HDDINFO, FORMATPATH <device> (gives a random key) and
// FORMATDRIVE <key> (formats that device), AUTOCONVNAMES (from then on,
// uploaded names are made FATX-safe).
//
// The original wraps each thread in try { ... } catch (...), which with
// MSVC 7.1 also caught crashes; clang's only sees C++ exceptions, which
// nothing here throws, so the guards are left out (noted where they were).
#include "net/Ftp.h"
#include "app/Globals.h"
#include "app/Launch.h"
#include "common/IniFile.h"
#include "hw/Hdd.h"
#include "hw/MemoryUnits.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
// RXDK's libxapi has these, its headers don't.
BOOL WINAPI XapiFormatFATVolume(POBJECT_STRING VolumePath);
NTSTATUS XapiValidateDiskPartitionEx(POBJECT_STRING PartitionName, ULONG BytesPerCluster);
}

// The layout checks below use offsetof on a class with a vtable; fine for
// this compiler and layout.
#pragma clang diagnostic ignored "-Winvalid-offsetof"

EVOX_LAYOUT(offsetof(CFtpServer, m_listen) == 0x004, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_dataAddress) == 0x018, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_fatxName) == 0x050, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_formatPath) == 0x150, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_formatDevice) == 0x250, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_formatKey) == 0x258, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_freeSpace) == 0x25C, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_flashPending) == 0x35C, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_flashFile) == 0x35D, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_launchPending) == 0x55D, "CFtpServer layout");
EVOX_LAYOUT(offsetof(CFtpServer, m_password) == 0x55E, "CFtpServer layout");
EVOX_LAYOUT(sizeof(CFtpServer) == 0x5E0, "CFtpServer layout");

// Quirk: one reply buffer for every client's thread.
static char g_ftpReply[0x200];          // 0x003D6DD8
static bool g_autoConvertNames;         // 0x003D6DD4 AUTOCONVNAMES (for all clients, never cleared)
static int g_ftpSessions;               // 0x003D6FD8 clients connected
[[maybe_unused]] static NTSTATUS g_fPartitionStatus;   // 0x0058FB04 (set, never read)

// F:'s partition (Hdd's drive link table, 0x00095D0C).
static OBJECT_STRING g_fPartition = RTL_CONSTANT_STRING("\\Device\\Harddisk0\\Partition6");

// The commands (0x00094790).
enum FtpCommand
{
	FTP_SYST, FTP_PWD, FTP_TYPE, FTP_PORT, FTP_LIST, FTP_QUIT, FTP_CWD, FTP_RETR, FTP_DELE,
	FTP_STOR, FTP_MKD, FTP_RMD, FTP_USER, FTP_PASS, FTP_FLASHBIOS, FTP_EXECUTE, FTP_RNFR,
	FTP_RNTO, FTP_CDUP, FTP_DUMPMEM, FTP_DUMPCDSECTOR, FTP_DUMPHDDSECTOR, FTP_UNUSED22,
	FTP_HDDINFO, FTP_FORMATPATH, FTP_FORMATDRIVE, FTP_AUTOCONVNAMES,
};

struct FtpCommandName
{
	const char *name;
	FtpCommand command;
};

static const FtpCommandName g_ftpCommands[26] =
{
	{"SYST", FTP_SYST}, {"PWD", FTP_PWD}, {"TYPE", FTP_TYPE}, {"PORT", FTP_PORT},
	{"LIST", FTP_LIST}, {"QUIT", FTP_QUIT}, {"CWD", FTP_CWD}, {"RETR", FTP_RETR},
	{"DELE", FTP_DELE}, {"STOR", FTP_STOR}, {"MKD", FTP_MKD}, {"RMD", FTP_RMD},
	{"USER", FTP_USER}, {"PASS", FTP_PASS}, {"RNFR", FTP_RNFR}, {"RNTO", FTP_RNTO},
	{"CDUP", FTP_CDUP}, {"FLASHBIOS", FTP_FLASHBIOS}, {"EXECUTE", FTP_EXECUTE},
	{"DUMPMEM", FTP_DUMPMEM}, {"DUMPHDDSECTOR", FTP_DUMPHDDSECTOR},
	{"DUMPCDSECTOR", FTP_DUMPCDSECTOR}, {"HDDINFO", FTP_HDDINFO},
	{"FORMATPATH", FTP_FORMATPATH}, {"FORMATDRIVE", FTP_FORMATDRIVE},
	{"AUTOCONVNAMES", FTP_AUTOCONVNAMES},
};

static const char g_transferDone[] = "226 Transfer finished successfully. Data connection closed.\r\n";
static const char g_openFailed[] = "426 Connection closed , file opening failed.\r\n";

// The argument of a thread that serves one client (8 bytes).
struct FtpSessionStart
{
	CFtpServer *server;
	SOCKET socket;
};

// strcpy that stops at the destination's size.
static void CopyText(char *to, const char *from, size_t size)
{
	strncpy(to, from, size - 1);
	to[size - 1] = 0;
}

// A number with dots between the thousands ("1.234.567"). Quirk: only four
// groups, so from 1000 GB on the top digits are lost.
static void FormatDotted(char *out, ULONGLONG value)
{
	int ones = (int)(value % 1000);
	int thousands = (int)(value / 1000 % 1000);
	int millions = (int)(value / 1000000 % 1000);
	int billions = (int)(value / 1000000000 % 1000);
	if (billions != 0)
		sprintf(out, "%d.%03d.%03d.%03d", billions, millions, thousands, ones);
	else if (millions != 0)
		sprintf(out, "%d.%03d.%03d", millions, thousands, ones);
	else if (thousands != 0)
		sprintf(out, "%d.%03d", thousands, ones);
	else
		sprintf(out, "%d", ones);
}

// One line of a hex dump: "*address : 16 bytes in hex | 16 characters"
// (inlined in each dump in the original). Quirk: only bytes up to 0x10 are
// shown as dots; other control characters are sent as they are.
static void FormatHexLine(char *line, DWORD address, const BYTE *data)
{
	int length = sprintf(line, "*%08x : ", (unsigned)address);
	for (int i = 0; i < 16; i++)
		length += sprintf(line + length, "%02x ", data[i]);
	length += sprintf(line + length, " | ");
	for (int i = 0; i < 16; i++)
		length += data[i] <= 0x10 ? sprintf(line + length, ".") : sprintf(line + length, "%c", data[i]);
}

// 0x000129C0: an FTP path as a DOS path. "/E/Games/x" is "E:\Games\x"; a
// relative path is put after the current folder (cwd, also "/E/..."), with
// its own slashes left as they are.
static char *ToDosPath(const char *path, char *out, const char *cwd)
{
	if (path == NULL)
	{
		*out = 0;
		return out;
	}
	bool relative = path[0] != '/' && path[0] != '\\';
	const char *from = relative ? cwd : path;
	out[0] = from[1];
	out[1] = ':';
	char *to = out + 2;
	if (from[1] != 0)   // (Fix: the original read past the end of "/".)
	{
		for (const char *p = from + 2; *p != 0; p++)
			*to++ = *p == '/' ? '\\' : *p;
	}
	*to = 0;
	if (relative)
	{
		// (Fix: the original read before out when it was empty, in "/".)
		size_t length = strlen(out);
		if (length == 0 || out[length - 1] != '\\')
			strcat(out, "\\");
		strcat(out, path);
	}
	return out;
}

// 0x00013A90: whether an FTP path is a folder that exists (looked up in
// its parent folder). Drive roots always exist.
static bool DirectoryExists(const char *path, const char *cwd)
{
	char work[0x200];
	char search[0x200];
	char name[0x200];
	strcpy(search, ToDosPath(path, work, cwd));
	size_t length = strlen(search);
	if (length == 0)
		return false;
	if (length == 3)
		return true;
	if (search[length - 1] == '\\')
		search[length - 1] = 0;
	char *slash = strrchr(search, '\\');
	if (slash == NULL)
		return false;
	strcpy(name, slash + 1);
	*slash = 0;
	strcat(search, "\\*.*");
	WIN32_FIND_DATAA found;
	HANDLE find = FindFirstFileA(search, &found);
	if (find == INVALID_HANDLE_VALUE)
		return false;
	while (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || _stricmp(found.cFileName, name) != 0)
	{
		if (!FindNextFileA(find, &found))
		{
			FindClose(find);
			return false;
		}
	}
	FindClose(find);
	return true;
}

// 0x00012760
void CFtpServer::Reply(CSocket *control, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	// (Fix: bounded; the original's vsprintf could run past the buffer with long paths.)
	vsnprintf(g_ftpReply, sizeof(g_ftpReply), format, args);
	va_end(args);
	control->Send(g_ftpReply, strlen(g_ftpReply));
}

// 0x000127A0
bool CFtpServer::ReadLine(CSocket *control, char *line, int size)
{
	TIMEVAL timeout = {1, 0};
	for (;;)
	{
		if (g_stopNetwork)
		{
			*line = 0;
			return false;
		}
		fd_set readable;
		FD_ZERO(&readable);
		FD_SET(control->Handle(), &readable);
		if (select(0, &readable, NULL, NULL, &timeout) == SOCKET_ERROR)
		{
			*line = 0;
			return false;
		}
		if (FD_ISSET(control->Handle(), &readable))
			break;
	}
	char buffer[0x400];
	int received = control->Recv(buffer, sizeof(buffer));
	if (received == SOCKET_ERROR || received == 0)
	{
		*line = 0;
		return false;
	}
	// Quirk: one recv is taken as one line: commands sent together lose all
	// but the first, and a command split over two packets is read as two.
	// (Fix: stops at the line's size; the original copied up to 1 KB into
	// its 512-byte line.)
	int length = 0;
	while (length < received && length < size - 1 && buffer[length] != '\n' && buffer[length] != '\r')
	{
		line[length] = buffer[length];
		length++;
	}
	line[length] = 0;
	return true;
}

// 0x000128C0
void CFtpServer::FormatFreeSpace(const char *root)
{
	// (Fix: zeroed; the original showed whatever was on the stack when the call failed.)
	ULARGE_INTEGER available = {}, total = {}, free = {};
	GetDiskFreeSpaceExA(root, &available, &total, &free);
	FormatDotted(m_freeSpace, free.QuadPart);
}

// 0x00012AC0
void CFtpServer::SendFile(CSocket *data, const char *path)
{
	BYTE *buffer = new BYTE[0x10000];
	FILE *file = fopen(path, "rb");
	if (file != NULL)
	{
		// (Fix: also stops on a read error, which looped forever in the original.)
		bool failed = false;
		while (!failed && !feof(file) && !ferror(file))
		{
			int length = (int)fread(buffer, 1, 0x1000, file);
			int done = 0;
			while (length != 0)
			{
				int sent = data->Send(buffer + done, length);
				if (sent == SOCKET_ERROR)
				{
					failed = true;
					break;
				}
				done += sent;
				length -= sent;
			}
		}
		fclose(file);
	}
	delete[] buffer;
}

// 0x00012B70
bool CFtpServer::ReceiveFile(CSocket *data, const char *path)
{
	int bufferSize = 0x8000;
	BYTE *buffer = new BYTE[0x10000];
	data->SetOption(SOL_SOCKET, SO_RCVBUF, &bufferSize, sizeof(bufferSize));
	bool ok = false;
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file != INVALID_HANDLE_VALUE)
	{
		bool failed = false;
		while (!failed)
		{
			int received = data->Recv(buffer, 0x10000);
			if (received == SOCKET_ERROR)
				break;
			if (received == 0)
			{
				ok = true;
				break;
			}
			int done = 0;
			while (received != 0)
			{
				DWORD written;
				if (!WriteFile(file, buffer + done, received, &written, NULL))
				{
					failed = true;
					break;
				}
				done += written;
				received -= written;
			}
		}
		CloseHandle(file);
	}
	delete[] buffer;
	return ok;
}

// 0x00012C50: a hex dump of physical memory.
void CFtpServer::DumpMemory(CSocket *control, DWORD address, DWORD length)
{
	// Quirk: never unmapped.
	BYTE *mapped = (BYTE *)MmMapIoSpace(address, length, PAGE_READWRITE | PAGE_NOCACHE);
	if (length != 0 && mapped != NULL)   // (Fix: the original used a failed mapping, NULL.)
	{
		// Whole lines: the last one may go past the length.
		DWORD lines = ((length - 1) >> 4) + 1;
		char line[0x80];
		for (DWORD i = 0; i < lines; i++)
		{
			FormatHexLine(line, address + i * 16, mapped + i * 16);
			Reply(control, "%s\r\n", line);
		}
	}
	Reply(control, "200 OK\r\n");
}

// 0x00012D70: a hex dump of hard disk sectors (512 bytes).
void CFtpServer::DumpHddSectors(CSocket *control, DWORD sector, DWORD count)
{
	OBJECT_STRING name = RTL_CONSTANT_STRING("\\Device\\Harddisk0\\partition0");
	OBJECT_ATTRIBUTES attributes = {NULL, &name, OBJ_CASE_INSENSITIVE};
	IO_STATUS_BLOCK status;
	HANDLE disk = INVALID_HANDLE_VALUE;   // (Fix: left uninitialized in the original if the open failed.)
	NtOpenFile(&disk, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes, &status,
		FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_ALERT);
	if (disk != INVALID_HANDLE_VALUE)
	{
		DWORD bytes = count << 9;
		BYTE *buffer = (BYTE *)VirtualAlloc(NULL, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		LARGE_INTEGER offset;
		offset.QuadPart = (LONGLONG)sector << 9;
		SetFilePointer(disk, offset.LowPart, &offset.HighPart, FILE_BEGIN);
		DWORD read;
		// (Fix: checks the allocation, which the original read into unchecked.)
		if (buffer != NULL && ReadFile(disk, buffer, bytes, &read, NULL))
		{
			char line[0x80];
			for (DWORD i = 0; i < bytes; i += 16)
			{
				FormatHexLine(line, (sector << 9) + i, buffer + i);
				Reply(control, "%s\r\n", line);
			}
		}
		else
		{
			Reply(control, "Error Reading CD!\r\n");   // Quirk: says CD (copied from DumpCdSectors)
		}
		if (buffer != NULL)
			VirtualFree(buffer, 0, MEM_RELEASE);
		CloseHandle(disk);
	}
	Reply(control, "200 OK\r\n");
}

// 0x00012F70: a hex dump of DVD sectors (2048 bytes).
void CFtpServer::DumpCdSectors(CSocket *control, DWORD sector, DWORD count)
{
	HANDLE cd = CreateFileA("CdRom0:", GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (cd != INVALID_HANDLE_VALUE)
	{
		DWORD bytes = count << 11;
		BYTE *buffer = (BYTE *)VirtualAlloc(NULL, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
		// Quirk: seeks to sector * 512, while the dump is labelled from
		// sector * 2048.
		LONG high = 0;
		SetFilePointer(cd, sector << 9, &high, FILE_BEGIN);
		DWORD read;
		if (buffer != NULL && ReadFile(cd, buffer, bytes, &read, NULL))   // (Fix: as in DumpHddSectors)
		{
			char line[0x80];
			for (DWORD i = 0; i < bytes; i += 16)
			{
				FormatHexLine(line, (sector << 11) + i, buffer + i);
				Reply(control, "%s\r\n", line);
			}
		}
		else
		{
			Reply(control, "Error Reading CD!\r\n");
		}
		if (buffer != NULL)
			VirtualFree(buffer, 0, MEM_RELEASE);
		CloseHandle(cd);
	}
	Reply(control, "200 OK\r\n");
}

// 0x00013150
void CFtpServer::SendDiskInfo(CSocket *control, const char *root)
{
	ULARGE_INTEGER available = {}, total = {}, free = {};   // (Fix: as in FormatFreeSpace)
	GetDiskFreeSpaceExA(root, &available, &total, &free);
	DWORD clusterSize = XGetDiskClusterSize(root);
	DWORD sectorSize = XGetDiskSectorSize(root);
	char text[0x200];
	char number[0x20];
	sprintf(text, "\r\n.Disk Info for '%s'\r\n", root);
	Reply(control, "%s", text);
	// Quirk: the "size" is the free space.
	FormatDotted(number, free.QuadPart);
	sprintf(text, ".Disk Size %s\r\n", number);
	Reply(control, "%s", text);
	sprintf(text, ".ClusterSize %d\r\n", (int)clusterSize);
	Reply(control, "%s", text);
	sprintf(text, ".SectorSize %d\r\n", (int)sectorSize);
	Reply(control, "%s", text);
	Reply(control, ".\r\n");
}

// 0x000132F0: FORMATPATH. A random key that FORMATDRIVE must be given to
// format the device (any device path: it isn't checked).
void CFtpServer::MakeFormatKey(CSocket *control, const char *device)
{
	DWORD random;
	XNetRandom((BYTE *)&random, sizeof(random));
	DWORD key = 0;
	for (size_t i = 0; i < strlen(device); i++)
		key = (key << 8) ^ (key >> 24) ^ (DWORD)(int)(signed char)device[i] ^ random;
	m_formatKey = key;
	CopyText(m_formatPath, device, sizeof(m_formatPath));   // (Fix: bounded)
	RtlInitAnsiString(&m_formatDevice, m_formatPath);
	char text[0x80 + sizeof(m_formatPath)];
	sprintf(text, "200 FormatKey %08X for '%s'\r\n", (unsigned)key, m_formatDevice.Buffer);
	Reply(control, "%s", text);
}

// 0x000133C0: FORMATDRIVE. Either way the key is used up.
void CFtpServer::FormatWithKey(CSocket *control, DWORD key)
{
	if (m_formatKey != key || m_formatKey == 0xFFFFFFFF)
	{
		Reply(control, ".Error in key\r\n");
		Reply(control, "200 Use Formatpath to get a key\r\n");
	}
	else
	{
		XapiFormatFATVolume(&m_formatDevice);
		XapiValidateDiskPartitionEx(&m_formatDevice, 0x4000);
		MountPartitions();
		Reply(control, "200 Drive Formated\r\n");
	}
	m_formatKey = 0xFFFFFFFF;
	m_formatDevice.Length = 0;
}

// 0x00013490: AUTOCONVNAMES. Drops characters FATX can't take, turns runs
// of spaces and underscores into one space, and cuts the name to 42
// characters (the extension, kept whole, included).
char *CFtpServer::ToFatxName(const char *name, bool isFolder)
{
	char base[0x100];
	CopyText(base, name, sizeof(base));   // (Fix: bounded)
	char *out = m_fatxName;
	*out = 0;
	// Quirk: an extension over 41 characters makes this wrap, so no limit.
	unsigned maxLength = 42;
	char *extension = NULL;
	if (!isFolder)
	{
		extension = strrchr(base, '.');
		if (extension != NULL)
		{
			*extension++ = 0;
			maxLength = 41 - strlen(extension);
		}
	}
	unsigned length = 0;
	const char *p = base;
	while (*p != 0)
	{
		char c = *p;
		switch (c)
		{
		case ' ':
		case '_':
			out[length++] = ' ';
			while (*p == ' ' || *p == '_')
				p++;
			break;
		case '!': case '#': case '$': case '%': case '&': case '\'': case '(': case ')':
		case '-': case '.': case '@': case '[': case ']': case '^': case '`': case '{':
		case '}': case '~':
			out[length++] = c;
			p++;
			break;
		case '"': case '*': case '+': case ',': case '/': case ':': case ';': case '<':
		case '=': case '>': case '?': case '\\': case '|':
			p++;
			break;
		default:
			// Other characters below '0' (controls) are dropped.
			if ((BYTE)c >= '0')
				out[length++] = c;
			p++;
			break;
		}
		if (length == maxLength)
			break;
	}
	out[length] = 0;
	if (extension != NULL)
	{
		strcat(out, ".");
		strcat(out, extension);
	}
	return out;
}

// 0x00013650: LIST, in "ls -l" style. Quirk: files show their creation
// time, and sizes of 2 GB and up are negative.
void CFtpServer::ListDirectory(CSocket *data, const char *dir)
{
	static const char *const months[13] =
		{"", "jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
	char line[0x200];
	if (_stricmp(dir, "/") == 0)
	{
		// The drives.
		g_fPartitionStatus = XapiValidateDiskPartitionEx(&g_fPartition, 0x4000);
		static const char drives[] = "CDEFGXYZ";
		for (const char *drive = drives; *drive != 0; drive++)
		{
			if ((*drive == 'F' && !g_hasFDrive) || (*drive == 'G' && !g_hasGDrive))
				continue;
			sprintf(line, "drwxr-xr-x   1 XBOX      XBOX        0 May 11 10:41 %c\r\n", *drive);
			data->Send(line, strlen(line));
		}
		for (int i = 0; i < 8; i++)
		{
			if (g_memoryUnitDrives[i] != 0)
			{
				sprintf(line, "drwxr-xr-x   1 XBOX      XBOX        0 May 11 10:41 %c\r\n", g_memoryUnitDrives[i]);
				data->Send(line, strlen(line));
			}
		}
		return;
	}

	char work[0x200];
	char search[0x200];
	strcpy(search, ToDosPath(dir, work, dir));
	strcat(search, "*.*");
	WIN32_FIND_DATAA found;
	HANDLE find = FindFirstFileA(search, &found);
	if (find == INVALID_HANDLE_VALUE)
	{
		sprintf(line, "drw-r--r--   1 XBOX      XBOX        0 May 11 11:41 ..\r\n");
		data->Send(line, strlen(line));
		return;
	}
	sprintf(line, "drwxr-xr-x   1 XBOX      XBOX        0 May 11 11:41 ..\r\n");
	data->Send(line, strlen(line));
	do
	{
		FILETIME local;
		SYSTEMTIME time;
		FileTimeToLocalFileTime(&found.ftCreationTime, &local);
		FileTimeToSystemTime(&local, &time);
		char date[0x80];
		sprintf(date, "%s %02d %02d:%02d", months[time.wMonth], time.wDay, time.wHour, time.wMinute);
		if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			sprintf(line, "drwxr-xr-x   1 XBOX      XBOX        0 %s %s\r\n", date, found.cFileName);
		else
			sprintf(line, "-rw-r--r--   1 XBOX      XBOX        %d %s %s\r\n", (int)found.nFileSizeLow, date,
				found.cFileName);
		data->Send(line, strlen(line));
	} while (FindNextFileA(find, &found));
	FindClose(find);
}

// strtol of a token that may be missing.
static long ParseNumber(const char *text, int base)
{
	return text != NULL ? strtol(text, NULL, base) : 0;   // (Fix: the original passed NULL to strtol.)
}

// FLASHBIOS and EXECUTE: "X:..." as it is, else the file in the current folder.
static void ToFilePath(char *out, const char *file, const char *cwd)
{
	if (file[0] != 0 && file[1] == ':')
	{
		strcpy(out, file);
	}
	else
	{
		char work[0x200];
		strcpy(out, ToDosPath(cwd, work, cwd));
		strcat(out, file);
	}
}

// 0x00013BF0: serves one client until it quits or a command ends it.
void CFtpServer::Session(SOCKET controlSocket)
{
	g_ftpSessions++;
	CSocket *data = new CSocket(true);
	CSocket *control = new CSocket(controlSocket);
	char line[0x200];
	char cwd[0x200] = "/";
	char user[0x80] = "";       // (Fix: was printed uninitialized by PASS without USER)
	char path[0x200] = "";      // the last file named (RNFR's, for RNTO)
	char newPath[0x200];
	char work[0x200];
	char newDir[0x200];
	bool loggedIn = false;
	bool running = true;
	sockaddr_in &port = m_dataAddress;
	int portNumber = 0;

	// Quirk: only the 5th client at once is turned away (and the count isn't
	// thread-safe).
	if (g_ftpSessions == 5)
	{
		running = false;
		Reply(control, "421- No More Users Allowed.\r\n");
	}
	else
	{
		Reply(control, "220 Please enter your login name now.\r\n");
	}

	while (running)
	{
		if (g_stopNetwork)
		{
			running = false;
			continue;
		}
		if (!ReadLine(control, line, sizeof(line)))
		{
			running = false;
			continue;
		}
		// (The original's strtok kept its place per thread; strtok_r does it here.)
		char *rest;
		char *name = strtok_r(line, " ", &rest);
		if (name == NULL)
			continue;
		for (char *p = name; *p != 0; p++)   // _strlwr
		{
			if (*p >= 'A' && *p <= 'Z')
				*p += 'a' - 'A';
		}

		bool known = false;
		int command = -1;
		for (int i = 0; i < 26; i++)
		{
			if (_stricmp(g_ftpCommands[i].name, name) != 0)
				continue;
			known = true;
			FtpCommand id = g_ftpCommands[i].command;
			if (loggedIn || id == FTP_USER || id == FTP_PASS)
			{
				command = id;
				break;
			}
			// Quirk: any other command before logging in drops the client, without a reply.
			running = false;
		}
		if (!known)
		{
			Reply(control, "502 %s is not implemented.\r\n", name);
			continue;
		}

		char *arg;
		switch (command)
		{
		case FTP_SYST:
			Reply(control, "215 UNIX Type: L8\r\n");
			break;

		case FTP_PWD:
			Reply(control, "257 \"%s\" is current directory\r\n", cwd);
			break;

		case FTP_TYPE:
			arg = strtok_r(NULL, " ", &rest);
			// (Fix: the original crashed on TYPE without an argument.)
			if (arg != NULL && (*arg == 'I' || *arg == 'i'))
				Reply(control, "200 Type set to IMAGE.\r\n");
			else
				Reply(control, "200 Type set to ASCII.\r\n");
			break;

		case FTP_PORT:
		{
			// h1,h2,h3,h4,p1,p2: the data connection is made now.
			memset(&port, 0, sizeof(port));
			port.sin_family = AF_INET;
			BYTE *address = (BYTE *)&port.sin_addr;
			for (int i = 0; i < 4; i++)
				address[i] = (BYTE)ParseNumber(strtok_r(NULL, ",", &rest), 10);
			portNumber = ParseNumber(strtok_r(NULL, ",", &rest), 10);
			portNumber += ParseNumber(strtok_r(NULL, ",", &rest), 10) * 256;
			// p1 then p2 in memory: network order.
			port.sin_port = (u_short)portNumber;
			data->Create(true);
			int result = 0;
			for (int tries = 10; tries != 0; tries--)
			{
				result = data->Connect(&port);
				if (result == 0)
					break;
				Sleep(1000);
			}
			if (result == 0)
			{
				Reply(control, "200 Port command ok. \r\n");
			}
			else
			{
				// Quirk: the port is shown byte-swapped.
				Reply(control, "425 Can't open data connection to %d.%d.%d.%d:%d\r\n", address[0], address[1],
					address[2], address[3], portNumber);
			}
			break;
		}

		case FTP_LIST:
			// Quirk: lists the current folder, whatever the argument.
			Reply(control, "150 Opening ASCII data connection for ls %s.\r\n", cwd);
			ListDirectory(data, cwd);
			if (cwd[1] != 0)
			{
				char root[4] = {cwd[1], ':', '\\', 0};
				FormatFreeSpace(root);
				Reply(control, "226 free disk space under this directory : %s\r\n", m_freeSpace);
			}
			else
			{
				Reply(control, g_transferDone);
			}
			data->Shutdown(SD_SEND);
			data->Close();
			break;

		case FTP_QUIT:
			Reply(control, "221 Goodbye.\r\n");
			running = false;
			break;

		case FTP_CWD:
			arg = strtok_r(NULL, "", &rest);
			// (Fix: the original crashed without an argument, and could
			// overflow its buffer with a long one.)
			if (arg == NULL || strlen(cwd) + strlen(arg) + 2 > sizeof(newDir))
			{
				Reply(control, "553 Requested action not taken. %s\r\n", cwd);
				break;
			}
			strcpy(newDir, cwd);
			if (*arg == '/')
			{
				strcpy(newDir, arg);
				if (newDir[strlen(newDir) - 1] != '/')
					strcat(newDir, "/");
			}
			else if (_stricmp("..", arg) == 0)
			{
				char *slash = strrchr(newDir, '/');
				if (slash != newDir)
				{
					*slash = 0;
					strrchr(newDir, '/')[1] = 0;
				}
			}
			else
			{
				strcat(newDir, arg);
				strcat(newDir, "/");
			}
			if (_stricmp(newDir, "/") == 0 || DirectoryExists(newDir, cwd))
			{
				strcpy(cwd, newDir);
				Reply(control, "250 \"%s\" is current directory. \r\n", cwd);
			}
			else
			{
				Reply(control, "553 Requested action not taken. %s\r\n", newDir);
			}
			break;

		case FTP_CDUP:
		{
			char *slash = strrchr(cwd, '/');
			if (slash != cwd)
			{
				*slash = 0;
				strrchr(cwd, '/')[1] = 0;
			}
			Reply(control, "250 \"%s\" is current directory. \r\n", cwd);
			break;
		}

		case FTP_RETR:
			arg = strtok_r(NULL, "", &rest);
			strcpy(path, ToDosPath(arg, work, cwd));
			Reply(control, "150 Sending %s\r\n", path);
			// Quirk: "226" even if the file couldn't be opened.
			SendFile(data, path);
			Reply(control, g_transferDone);
			data->Shutdown(SD_SEND);
			data->Close();
			break;

		case FTP_STOR:
		{
			arg = strtok_r(NULL, "", &rest);
			if (g_autoConvertNames && arg != NULL)   // (Fix: NULL crashed the conversion)
				arg = ToFatxName(arg, false);
			strcpy(path, ToDosPath(arg, work, cwd));
			HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if (file == INVALID_HANDLE_VALUE)
			{
				Reply(control, g_openFailed);
			}
			else
			{
				CloseHandle(file);
				Reply(control, "150 Opening BINARY data connection for %s\r\n", path);
				Reply(control, ReceiveFile(data, path) ? g_transferDone : g_openFailed);
			}
			data->Shutdown(SD_SEND);
			data->Close();
			break;
		}

		case FTP_DELE:
			arg = strtok_r(NULL, "", &rest);
			strcpy(path, ToDosPath(arg, work, cwd));
			SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
			if (DeleteFileA(path))
				Reply(control, "250 Requested file action ok.\r\n");
			else
				Reply(control, "553 Requested action not taken.\r\n");
			break;

		case FTP_MKD:
			arg = strtok_r(NULL, "", &rest);
			if (g_autoConvertNames && arg != NULL)   // (Fix: as in STOR)
				arg = ToFatxName(arg, true);
			strcpy(path, ToDosPath(arg, work, cwd));
			if (CreateDirectoryA(path, NULL))
				Reply(control, "250 Requested file action ok.\r\n");
			else
				Reply(control, "553 Requested action not taken.\r\n");
			break;

		case FTP_RMD:
			arg = strtok_r(NULL, "", &rest);
			strcpy(path, ToDosPath(arg, work, cwd));
			if (RemoveDirectoryA(path))
				Reply(control, "250 Requested file action ok.\r\n");
			else
				Reply(control, "553 Requested action not taken.\r\n");
			break;

		case FTP_RNFR:
			arg = strtok_r(NULL, "", &rest);
			strcpy(path, ToDosPath(arg, work, cwd));
			Reply(control, "350 Requested file action pending further information.\r\n");
			break;

		case FTP_RNTO:
			// Renames the last file any command named.
			arg = strtok_r(NULL, "", &rest);
			strcpy(newPath, ToDosPath(arg, work, cwd));
			if (MoveFileA(path, newPath))
				Reply(control, "250 Requested file action ok.\r\n");
			else
				Reply(control, "553 Requested action not taken.\r\n");
			break;

		case FTP_USER:
			arg = strtok_r(NULL, "", &rest);
			if (arg == NULL)
				arg = (char *)"";
			CopyText(user, arg, sizeof(user));   // (Fix: bounded)
			if (_stricmp(arg, "xbox") == 0)
			{
				Reply(control, "331 Password required for %s.\r\n", user);
			}
			else
			{
				Reply(control, "530 Unknown User (%s), Bye.\r\n", user);
				running = false;
			}
			break;

		case FTP_PASS:
			// Quirk: works without USER too.
			arg = strtok_r(NULL, "", &rest);
			if (arg == NULL)
				arg = (char *)"";
			if (_stricmp(arg, m_password) == 0)
			{
				Reply(control, "230 User %s logged in , proceed.\r\n", user);
				loggedIn = true;
			}
			else
			{
				Reply(control, "530 Wrong Password.\r\n");
				running = false;
			}
			break;

		case FTP_FLASHBIOS:
			arg = strtok_r(NULL, "", &rest);
			if (arg == NULL)   // (Fix: the original crashed without a file name.)
			{
				Reply(control, "553 Requested action not taken.\r\n");
				break;
			}
			// The app sees the flag and starts the flash screen.
			ToFilePath(path, arg, cwd);
			CopyText(m_flashFile, path, sizeof(m_flashFile));
			m_flashPending = true;
			Reply(control, "221 Goodbye. Now trying to flash %s\r\n", path);
			running = false;
			break;

		case FTP_EXECUTE:
			arg = strtok_r(NULL, "", &rest);
			if (arg == NULL)
			{
				Reply(control, "200 Usage : Execute <filename.xbe>\r\n");
				break;
			}
			ToFilePath(path, arg, cwd);
			for (char *p = path; *p != 0; p++)
			{
				if (*p == '/')
					*p = '\\';
			}
			Reply(control, "221 Goodbye. Now trying to launch %s\r\n", path);
			SetLaunchTarget(path);
			// The app launches it; every network thread is told to finish.
			m_launchPending = true;
			g_stopNetwork = true;
			running = false;
			break;

		case FTP_DUMPMEM:
		{
			arg = strtok_r(NULL, " ", &rest);
			DWORD address = arg != NULL ? strtoul(arg, NULL, 16) : 0;
			arg = strtok_r(NULL, " ", &rest);
			DWORD length = arg != NULL ? strtoul(arg, NULL, 16) : 0;
			if (length != 0)
				DumpMemory(control, address, length);
			else
				Reply(control, "200 Usage : Dumpmem <adr> <len>\r\n");
			break;
		}

		case FTP_DUMPCDSECTOR:
		{
			DWORD sector = ParseNumber(strtok_r(NULL, " ", &rest), 16);
			DWORD count = ParseNumber(strtok_r(NULL, " ", &rest), 16);
			if (count != 0)
				DumpCdSectors(control, sector, count);
			else
				Reply(control, "200 Usage : DumpCdSector <Sector> <Numbers>\r\n");
			break;
		}

		case FTP_DUMPHDDSECTOR:
		{
			DWORD sector = ParseNumber(strtok_r(NULL, " ", &rest), 16);
			DWORD count = ParseNumber(strtok_r(NULL, " ", &rest), 16);
			if (count != 0)
				DumpHddSectors(control, sector, count);
			else
				Reply(control, "200 Usage : DumpHddSector <Sector> <Numbers>\r\n");
			break;
		}

		case FTP_HDDINFO:
			SendDiskInfo(control, "c:\\");
			SendDiskInfo(control, "e:\\");
			SendDiskInfo(control, "f:\\");
			SendDiskInfo(control, "g:\\");
			SendDiskInfo(control, "x:\\");
			SendDiskInfo(control, "y:\\");
			SendDiskInfo(control, "z:\\");
			Reply(control, "200 OK\r\n");
			break;

		case FTP_FORMATPATH:
			arg = strtok_r(NULL, "", &rest);
			if (arg != NULL)
				MakeFormatKey(control, arg);
			else
				Reply(control, "200 Usage : Formatpath <\\Device\\Harddisk0\\Partition[1-6]>\r\n");
			break;

		case FTP_FORMATDRIVE:
			arg = strtok_r(NULL, " ", &rest);
			if (arg != NULL)
			{
				FormatWithKey(control, strtoul(arg, NULL, 16));
			}
			else
			{
				m_formatKey = 0xFFFFFFFF;
				m_formatDevice.Length = 0;
				Reply(control, "200 Usage : Formatdrive <key>\r\n");
			}
			break;

		case FTP_AUTOCONVNAMES:
			g_autoConvertNames = true;
			Reply(control, "200 OK\r\n");
			break;

		default:
			break;
		}
	}

	g_ftpSessions--;
	if (control->IsOpen())
		control->Close();
	delete control;
	if (data->IsOpen())
		data->Close();
	delete data;
}

// 0x00014B80: one client's thread.
static DWORD WINAPI SessionThread(LPVOID parameter)
{
	g_networkThreads++;
	FtpSessionStart *start = (FtpSessionStart *)parameter;
	start->server->Session(start->socket);
	// } catch (...) { DebugPrintf("FTP : DoThreadConnect Error\n\r"); }
	g_networkThreads--;
	delete start;
	return 0;
}

// 0x00014C10: accepts clients until the network stops.
void CFtpServer::ListenLoop()
{
	TIMEVAL timeout = {1, 0};
	m_listen->Listen(10);
	while (!g_stopNetwork)
	{
		fd_set readable, failed;
		FD_ZERO(&readable);
		FD_SET(m_listen->Handle(), &readable);
		FD_ZERO(&failed);
		FD_SET(m_listen->Handle(), &failed);
		if (select(0, &readable, NULL, &failed, &timeout) == SOCKET_ERROR)
			continue;
		if (!FD_ISSET(m_listen->Handle(), &readable))
			continue;
		SOCKET client = m_listen->Accept(NULL);
		if (client == INVALID_SOCKET)
			continue;
		FtpSessionStart *start = new FtpSessionStart;
		start->server = this;
		start->socket = client;
		HANDLE thread = CreateThread(NULL, 0, SessionThread, start, 0, NULL);
		SetThreadPriority(thread, THREAD_PRIORITY_HIGHEST);
		CloseHandle(thread);
	}
	m_listen->Close();
	delete m_listen;
	m_listen = NULL;
}

// 0x00014D20: the listening thread.
static DWORD WINAPI ListenThread(LPVOID parameter)
{
	g_networkThreads++;
	((CFtpServer *)parameter)->ListenLoop();
	// } catch (...) { DebugPrintf("FTP : nReciveNet Error\n\r"); }
	g_networkThreads--;
	return 0;
}

// 0x00014D90
CFtpServer::CFtpServer()
{
	m_listen = new CSocket(true);
	memset(&m_listenAddress, 0, sizeof(m_listenAddress));
	m_listenAddress.sin_family = AF_INET;
	m_listenAddress.sin_port = htons(21);
	m_listenAddress.sin_addr.s_addr = htonl(INADDR_ANY);
	m_listen->Bind(&m_listenAddress);
	m_flashPending = false;
	m_launchPending = false;
	// (Fix: the original left the key unset, so FORMATDRIVE before any
	// FORMATPATH compared against leftover memory.)
	m_formatKey = 0xFFFFFFFF;
	m_formatPath[0] = 0;
	RtlInitAnsiString(&m_formatDevice, m_formatPath);

	g_ini->Lock();
	const char *password = g_ini->GetValue("FTP", "password");
	CopyText(m_password, password != NULL ? password : "xbox", sizeof(m_password));   // (Fix: bounded)
	// Quirk: the thread's handle is never closed.
	if (g_ini->GetBool("FTP", "enable", true))
		CreateThread(NULL, 0, ListenThread, this, 0, NULL);
	g_ini->Unlock();
}

const char *CFtpServer::TakeFlashFile()
{
	if (!m_flashPending)
		return NULL;
	m_flashPending = false;
	return m_flashFile;
}

// (CEvoxApp::Create, 0x0001D920: new, then the constructor.)
void *CreateFtpServer()
{
	return new CFtpServer();
}

// (Run, 0x0001DDB0)
bool FtpServerWantsLaunch(void *server)
{
	return ((CFtpServer *)server)->WantsLaunch();
}

// (Run, 0x0001DDB0)
const char *FtpServerTakeFlashFile(void *server)
{
	return ((CFtpServer *)server)->TakeFlashFile();
}
