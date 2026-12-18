// The debug server (0x00021900-0x0002305A). See DebugServer.h.
//
// The original wraps each thread's work in try { ... } catch (...), which
// with MSVC 7.1 also caught crashes; the handlers only print a message. As in
// Main.cpp the guards are left out (clang's catch (...) only sees C++
// exceptions) and noted where they were.
#include "common/Platform.h"
#include "net/DebugServer.h"
#include "app/Globals.h"
#include "app/Launch.h"
#include "common/Debug.h"
#include "common/IniFile.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEBUG_PORT 731              // xbdm's port, TCP and UDP
#define LINE_SIZE 512               // longest command line
#define VALUE_SIZE 256              // longest key=value value

static char g_debugName[0x100];             // 0x0057F9E0 [RDTOOLS] Name, answered over UDP
static SOCKET g_notifySocket = INVALID_SOCKET;  // 0x0057FAE0 NOTIFYAT's connection back (a CSocket * in the original)
static sockaddr_in g_notifyAddr;            // 0x0057FAE4
// Quirk: one buffer for SENDFILE and GETFILE, shared by every connection's
// thread, so two transfers at once corrupt each other.
static BYTE g_transferBuffer[0x10000];      // 0x0057FAF8
static int g_debugServerCount;              // 0x0058FAF8 instances made

// What a connection's thread gets (8 bytes, freed by the thread).
struct SessionParams
{
	CDebugServer *server;
	SOCKET socket;
};

// The commands. The numbers are the original's (its table at 0x00095C38
// pairs each name with one).
enum DebugCommand
{
	CMD_GETFILEATTRIBUTES = 1,
	CMD_DIRLIST = 2,
	CMD_SYSTIME = 3,
	CMD_DRIVEFREESPACE = 4,
	CMD_DRIVELIST = 5,
	CMD_BYE = 6,
	CMD_SETFILEATTRIBUTES = 7,
	CMD_DELETE = 8,
	CMD_SENDFILE = 9,
	CMD_NOTIFYAT = 10,
	CMD_REBOOT = 11,
	CMD_TITLE = 12,
	CMD_GO = 13,
	CMD_MKDIR = 14,
	CMD_RENAME = 15,
	CMD_MAGICBOOT = 16,
	CMD_GETFILE = 17,
	CMD_SETSYSTIME = 18,
	CMD_XBEINFO = 19,
};

struct CommandName
{
	const char *name;
	int command;
};

// 0x00095C38 (matched without case)
static const CommandName g_debugCommands[] = {
	{"GETFILEATTRIBUTES", CMD_GETFILEATTRIBUTES},
	{"DIRLIST", CMD_DIRLIST},
	{"SYSTIME", CMD_SYSTIME},
	{"DRIVEFREESPACE", CMD_DRIVEFREESPACE},
	{"DRIVELIST", CMD_DRIVELIST},
	{"BYE", CMD_BYE},
	{"SETFILEATTRIBUTES", CMD_SETFILEATTRIBUTES},
	{"DELETE", CMD_DELETE},
	{"SENDFILE", CMD_SENDFILE},
	{"NOTIFYAT", CMD_NOTIFYAT},
	{"REBOOT", CMD_REBOOT},
	{"TITLE", CMD_TITLE},
	{"GO", CMD_GO},
	{"MKDIR", CMD_MKDIR},
	{"RENAME", CMD_RENAME},
	{"MAGICBOOT", CMD_MAGICBOOT},
	{"SETSYSTIME", CMD_SETSYSTIME},
	{"GETFILE", CMD_GETFILE},
	{"XBEINFO", CMD_XBEINFO},
};

// A file's times and attributes, as WIN32_FILE_ATTRIBUTE_DATA lays them out.
struct DebugFileInfo
{
	DWORD attributes;
	FILETIME created;
	FILETIME accessed;
	FILETIME changed;
	DWORD sizeHigh;
	DWORD sizeLow;
};

static int SendData(SOCKET socket, const void *data, int length)
{
	return send(socket, (const char *)data, length, 0);
}

static int SendText(SOCKET socket, const char *text)
{
	return SendData(socket, text, (int)strlen(text));
}

// 0x00021910: reads a line (to "\n", without the "\r"s) of up to 512
// characters. False if the connection failed or the network is stopping.
static bool ReadLine(SOCKET socket, char *line)
{
	int length = 0;
	for (;;)
	{
		char c = 0;
		int received = recv(socket, &c, 1, 0);
		// (Fix: the original only stopped on an error, not on 0 (the client
		// hung up), and then spun on empty lines until shutdown.)
		if (received == SOCKET_ERROR || received == 0 || g_stopNetwork)
		{
			line[0] = 0;
			return false;
		}
		if (c == '\n')
			break;
		// (Fix: a "\r" at the start of a line skipped the first byte, leaving
		// the previous line's first character there.)
		if (c != '\r')
			line[length++] = c;
		if (length >= LINE_SIZE)
		{
			// Quirk: a long line is cut here, the rest read as the next line.
			// (Fix: the original left it unterminated.)
			line[LINE_SIZE - 1] = 0;
			return true;
		}
	}
	line[length] = 0;
	return true;
}

// 0x00021980: a file's size, times and attributes in xbdm's format, and 200;
// or 402 if it isn't there.
static int FormatFileAttributes(const char *path, char *text)
{
	DebugFileInfo info;
	if (!GetFileAttributesExA(path, GetFileExInfoStandard, &info))
	{
		text[0] = 0;
		return 402;
	}
	sprintf(text, "sizehi=0x%x sizelo=0x%x createhi=0x%08x createlo=0x%08x changehi=0x%08x changelo=0x%08x%s%s%s",
		(unsigned)info.sizeHigh, (unsigned)info.sizeLow, (unsigned)info.created.dwHighDateTime,
		(unsigned)info.created.dwLowDateTime, (unsigned)info.changed.dwHighDateTime,
		(unsigned)info.changed.dwLowDateTime,
		(info.attributes & FILE_ATTRIBUTE_DIRECTORY) ? " directory" : "",
		(info.attributes & FILE_ATTRIBUTE_READONLY) ? " readonly" : "",
		(info.attributes & FILE_ATTRIBUTE_HIDDEN) ? " hidden" : "");
	return 200;
}

// 0x00021A20: finds key=value in a command's arguments (key without case)
// and copies the value: in quotes, or up to the next space. True if the key
// is there at all (value is then "" if it has no "=").
// Quirk: the key is found anywhere, so NAME also matches the end of
// NEWNAME=, and a flag like DIR inside another word counts.
static bool GetArg(const char *key, const char *args, char *value)
{
	int keyLength = (int)strlen(key);
	int end = (int)strlen(args) + 1 - keyLength;
	bool found = false;
	value[0] = 0;
	for (int i = 0; i < end; i++)
	{
		if (_strnicmp(key, args + i, keyLength) != 0)
			continue;
		i += keyLength;
		found = true;
		if (args[i] != '=')
			continue;

		const char *from = args + i + 1;
		char stop = ' ';
		if (*from == '"')
		{
			from++;
			stop = '"';
		}
		// (Fix: the original copied a quoted value without a bound, and past
		// the end of the line when the closing quote was missing.)
		int length = 0;
		while (from[length] != stop && from[length] != 0 && length < VALUE_SIZE - 1)
		{
			value[length] = from[length];
			length++;
		}
		value[length] = 0;
		return true;
	}
	return found;
}

// 0x00021B90: a numeric argument: hex if its second character is 'x'
// ("0x..."), else decimal; 0 if missing.
static DWORD GetNumberArg(const char *key, const char *args)
{
	char value[VALUE_SIZE];
	memset(value, 0, sizeof(value));
	GetArg(key, args, value);
	if (value[1] == 'x')
		return strtoul(value + 2, NULL, 16);
	return strtoul(value, NULL, 10);
}

// 0x00021B10: sets a file's times (the change time as both the last access
// and the last write) and attributes.
static bool SetFileInfo(const char *path, const DebugFileInfo *info)
{
	// (Fix: the original passed GENERIC_ALL (0x10000000) as the share mode,
	// which isn't a valid one, so the times were never set.)
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file != INVALID_HANDLE_VALUE)
	{
		SetFileTime(file, &info->created, &info->changed, &info->changed);
		CloseHandle(file);
	}
	SetFileAttributesA(path, info->attributes);
	return true;
}

// How most commands take NAME= as a path: a value with a drive ("e:\...") is
// used as it is. Quirk: from anything else the first character is dropped
// (DIRLIST, DRIVEFREESPACE and DRIVELIST do the same in place).
static void CopyNamePath(char *path, const char *value)
{
	// (Fix: an empty value read past its end.)
	if (value[0] == 0)
		path[0] = 0;
	else
		strcpy(path, value[1] == ':' ? value : value + 1);
}

// The same, in place.
static void TrimNamePath(char *value)
{
	if (value[0] != 0 && value[1] != ':')
		memmove(value, value + 1, strlen(value));
}

// 0x00022FA0
CDebugServer::CDebugServer()
{
	if (g_debugServerCount == 0)
	{
		g_ini->Lock();
		const char *name = g_ini->GetValue("RDTOOLS", "Name");
		if (name != NULL)
		{
			// (Fix: the original strcpy'd without a bound.)
			strncpy(g_debugName, name, sizeof(g_debugName) - 1);
			g_debugName[sizeof(g_debugName) - 1] = 0;
		}
		else
		{
			strcpy(g_debugName, "evox");
		}
		if (g_ini->GetBool("RDTOOLS", "enable", true))
			m_thread = CreateThread(NULL, 0, ListenThread, this, 0, NULL);
		g_ini->Unlock();
		m_launchRequested = false;
	}
	g_debugServerCount++;
	m_unused1C = 0;
}

// 0x00021900 (its scalar deleting form is 0x00021B70). Quirk: stops nothing;
// the threads keep running (the app never deletes the server anyway).
CDebugServer::~CDebugServer()
{
	g_debugServerCount--;
}

// 0x00022F40
DWORD WINAPI CDebugServer::ListenThread(LPVOID param)
{
	g_networkThreads++;
	// try {
	((CDebugServer *)param)->Listen();
	// } catch (...) { DebugPrintf("Debug : DebugInitNet Error\n\r"); }
	g_networkThreads--;
	ExitThread(0);
	return 0;
}

// 0x00022C10: listens on TCP port 731 for connections (each gets a thread)
// and answers name lookups on UDP port 731, until the network stops.
void CDebugServer::Listen()
{
	m_listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	memset(&m_address, 0, sizeof(m_address));
	m_address.sin_family = AF_INET;
	m_address.sin_port = htons(DEBUG_PORT);
	m_address.sin_addr.s_addr = htonl(INADDR_ANY);
	bind(m_listenSocket, (const sockaddr *)&m_address, sizeof(m_address));

	// (Quirk: the original works out htons(731) and htonl(0) again here and
	// drops them; the UDP socket binds to the same address.)
	SOCKET lookupSocket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	int reuse = 1;
	setsockopt(lookupSocket, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
	bind(lookupSocket, (const sockaddr *)&m_address, sizeof(m_address));

	g_notifySocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	listen(m_listenSocket, 10);

	while (!g_stopNetwork)
	{
		fd_set readable;
		FD_ZERO(&readable);
		FD_SET(m_listenSocket, &readable);
		FD_SET(lookupSocket, &readable);
		timeval timeout = {1, 0};
		if (select(0, &readable, NULL, NULL, &timeout) == SOCKET_ERROR)
			continue;

		if (FD_ISSET(m_listenSocket, &readable))
		{
			SOCKET client = accept(m_listenSocket, NULL, NULL);
			if (client != INVALID_SOCKET)
			{
				SessionParams *params = new SessionParams;
				params->server = this;
				params->socket = client;
				HANDLE thread = CreateThread(NULL, 0, SessionThread, params, 0, NULL);
				SetThreadPriority(thread, THREAD_PRIORITY_HIGHEST);
				// (Fix: the original never closed the thread's handle.)
				CloseHandle(thread);
			}
		}

		if (FD_ISSET(lookupSocket, &readable))
		{
			// A name lookup: [type][length][name]. If it's our name (any
			// case), the same name goes back as type 2.
			// Quirk: the request's type isn't checked.
			BYTE packet[2 + 258];
			sockaddr_in from;
			int fromLength = sizeof(from);
			int received = recvfrom(lookupSocket, (char *)packet, 258, 0, (sockaddr *)&from, &fromLength);
			// (Fix: the original used the length byte even when nothing came.)
			if (received >= 2)
			{
				char *name = (char *)packet + 2;
				name[packet[1]] = 0;
				if (_stricmp(name, g_debugName) == 0)
				{
					packet[0] = 2;
					sendto(lookupSocket, (const char *)packet, packet[1] + 2, 0, (const sockaddr *)&from, sizeof(from));
				}
			}
		}
	}

	if (m_listenSocket != INVALID_SOCKET)
	{
		closesocket(m_listenSocket);
		m_listenSocket = INVALID_SOCKET;
	}
	if (lookupSocket != INVALID_SOCKET)
		closesocket(lookupSocket);
	if (g_notifySocket != INVALID_SOCKET)
	{
		closesocket(g_notifySocket);
		g_notifySocket = INVALID_SOCKET;
	}
}

// 0x00022B90
DWORD WINAPI CDebugServer::SessionThread(LPVOID param)
{
	SessionParams *params = (SessionParams *)param;
	g_networkThreads++;
	// try {
	params->server->Session(params->socket);
	// } catch (...) { DebugPrintf("Debug : DebugConnect Error\n\r"); }
	g_networkThreads--;
	delete params;
	ExitThread(0);
	return 0;
}

// 0x00021C00: one connection: reads commands until BYE, a hang-up or the
// network stopping. If GO or MAGICBOOT was seen, launches TITLE's dir and
// name afterwards.
void CDebugServer::Session(SOCKET client)
{
	bool more = true;
	bool launch = false;
	int receiveBuffer = 0x8000;
	char line[LINE_SIZE + 12];
	char value[VALUE_SIZE + 8];      // room for DIRLIST's "\*.*"
	// (Fix: these were uninitialized; GO printed whatever was there.)
	char path[512] = {};            // the NAME path
	char newPath[512] = {};         // RENAME's NEWNAME, and scratch
	char listDir[512] = {};         // DIRLIST's folder; MAGICBOOT's
	char text[1100];                // a reply (Fix: 512 in the original; GO and MAGICBOOT could overflow it)
	char attributes[256];

	SendText(client, "201- connected\r\n");
	setsockopt(client, SOL_SOCKET, SO_RCVBUF, (const char *)&receiveBuffer, sizeof(receiveBuffer));

	do
	{
		if (g_stopNetwork || !ReadLine(client, line))
			break;

		// The command, and the rest of the line (what strtok(line, " ") and
		// strtok(NULL, "") give).
		char *name = line;
		while (*name == ' ')
			name++;
		if (*name == 0)
			continue;
		char *args = name;
		while (*args != 0 && *args != ' ')
			args++;
		if (*args != 0)
			*args++ = 0;

		int command = 0;
		for (const CommandName &entry : g_debugCommands)
		{
			if (_stricmp(entry.name, name) == 0)
			{
				command = entry.command;
				break;
			}
		}

		switch (command)
		{
		case CMD_GETFILEATTRIBUTES:
			GetArg("NAME", args, value);
			CopyNamePath(path, value);
			if (FormatFileAttributes(path, attributes) != 200)
			{
				SendText(client, "402\r\n");
				break;
			}
			SendText(client, "202\r\n");
			sprintf(text, "%3d- %s\r\n", 200, attributes);
			SendText(client, text);
			SendText(client, ".\r\n");
			break;

		case CMD_DIRLIST:
		{
			GetArg("NAME", args, value);
			TrimNamePath(value);
			size_t length = strlen(value);
			if (length == 0 || value[length - 1] != '\\')
				strcat(value, "\\");
			strcpy(listDir, value);
			strcat(value, "*.*");
			WIN32_FIND_DATAA found;
			HANDLE find = FindFirstFileA(value, &found);
			SendText(client, "202\r\n");
			if (find != INVALID_HANDLE_VALUE)
			{
				do
				{
					sprintf(newPath, "%s%s", listDir, found.cFileName);
					FormatFileAttributes(newPath, attributes);
					sprintf(text, "200- name=\"%s\" %s\r\n", found.cFileName, attributes);
					SendText(client, text);
				}
				while (FindNextFileA(find, &found));
				FindClose(find);
			}
			SendText(client, ".\r\n");
			break;
		}

		case CMD_SYSTIME:
		{
			LARGE_INTEGER now;
			KeQuerySystemTime(&now);
			sprintf(text, "200- high=0x%x low=0x%x\r\n", (unsigned)now.HighPart, (unsigned)now.LowPart);
			SendText(client, text);
			break;
		}

		case CMD_DRIVEFREESPACE:
		{
			SendText(client, "202\r\n");
			GetArg("NAME", args, value);
			TrimNamePath(value);
			ULARGE_INTEGER freeToCaller, total, totalFree;
			freeToCaller.QuadPart = 0;
			total.QuadPart = 0;
			totalFree.QuadPart = 0;
			GetDiskFreeSpaceExA(value, &freeToCaller, &total, &totalFree);
			sprintf(text, "200- freetocallerlo=0x%08x freetocallerhi=0x%08x totalbyteslo=0x%08x totalbyteshi=0x%08x "
				"totalfreebyteslo=0x%08x totalfreebyteshi=0x%08x\r\n",
				(unsigned)freeToCaller.LowPart, (unsigned)freeToCaller.HighPart, (unsigned)total.LowPart,
				(unsigned)total.HighPart, (unsigned)totalFree.LowPart, (unsigned)totalFree.HighPart);
			SendText(client, text);
			SendText(client, ".\r\n");
			break;
		}

		case CMD_DRIVELIST:
			// Quirk: a fixed list (H: to O: don't exist), ended by "\n" only.
			SendText(client, "200- CDEFHIJKLMNOXYZ\n");
			break;

		case CMD_BYE:
			SendText(client, "200- bye\r\n");
			more = false;
			break;

		case CMD_SETFILEATTRIBUTES:
		{
			GetArg("NAME", args, value);
			CopyNamePath(path, value);
			DebugFileInfo info;
			memset(&info, 0, sizeof(info));
			info.created.dwLowDateTime = GetNumberArg("CREATELO", args);
			info.created.dwHighDateTime = GetNumberArg("CREATEHI", args);
			info.changed.dwLowDateTime = GetNumberArg("CHANGELO", args);
			info.changed.dwHighDateTime = GetNumberArg("CHANGEHI", args);
			if (GetNumberArg("HIDDEN", args))
				info.attributes |= FILE_ATTRIBUTE_HIDDEN;
			if (GetNumberArg("READONLY", args))
				info.attributes |= FILE_ATTRIBUTE_READONLY;
			sprintf(text, "200- %x %x %x %x %x\r\n", (unsigned)info.created.dwHighDateTime,
				(unsigned)info.created.dwLowDateTime, (unsigned)info.changed.dwHighDateTime,
				(unsigned)info.changed.dwLowDateTime, (unsigned)info.attributes);
			SendText(client, text);
			SetFileInfo(path, &info);
			break;
		}

		case CMD_DELETE:
			GetArg("NAME", args, value);
			CopyNamePath(path, value);
			if (GetArg("DIR", args, value))
			{
				RemoveDirectoryA(path);
			}
			else
			{
				SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
				DeleteFileA(path);
			}
			// Quirk: 200 whether or not it worked.
			SendText(client, "200\r\n");
			break;

		case CMD_SENDFILE:
		{
			GetArg("NAME", args, value);
			CopyNamePath(path, value);
			DWORD remaining = GetNumberArg("LENGTH", args);
			sprintf(text, "204- %x\r\n", (unsigned)remaining);
			SendText(client, text);
			// Quirk: if the file can't be made, the data isn't read, and is
			// then taken as commands.
			HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
			if (file != INVALID_HANDLE_VALUE)
			{
				while (remaining != 0)
				{
					// (Fix: the original read a full buffer whatever was left,
					// taking the start of the next command into the file and
					// then waiting for data that never came; and it looped
					// forever on a hang-up or a failed write.)
					int want = remaining < sizeof(g_transferBuffer) ? (int)remaining : (int)sizeof(g_transferBuffer);
					int received = recv(client, (char *)g_transferBuffer, want, 0);
					if (received <= 0)
						break;
					remaining -= received;
					int offset = 0;
					while (offset < received)
					{
						DWORD written = 0;
						if (!WriteFile(file, g_transferBuffer + offset, received - offset, &written, NULL) || written == 0)
							break;
						offset += written;
					}
					if (offset < received)
						break;
				}
				CloseHandle(file);
			}
			SendText(client, "200\r\n");
			break;
		}

		case CMD_NOTIFYAT:
			if (GetArg("drop", args, value))
			{
				closesocket(g_notifySocket);
				g_notifySocket = INVALID_SOCKET;
				SendText(client, "200- Drop\r\n");
			}
			else
			{
				// Connects back to the client's address on port PORT=.
				// (Fix: the original passed a length of 0, so getpeername
				// failed and the address was never filled in.)
				int addressLength = sizeof(g_notifyAddr);
				getpeername(client, (sockaddr *)&g_notifyAddr, &addressLength);
				g_notifyAddr.sin_family = AF_INET;
				g_notifyAddr.sin_port = htons((u_short)GetNumberArg("PORT", args));
				// Quirk: binds the old socket to the client's address (which
				// fails) before replacing it.
				bind(g_notifySocket, (const sockaddr *)&g_notifyAddr, sizeof(g_notifyAddr));
				if (g_notifySocket != INVALID_SOCKET)
					closesocket(g_notifySocket);
				g_notifySocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
				connect(g_notifySocket, (const sockaddr *)&g_notifyAddr, sizeof(g_notifyAddr));
				SendText(client, "200- Open\r\n");
				SendText(g_notifySocket, "execution pending\r\n");
			}
			break;

		case CMD_REBOOT:
			// Quirk: doesn't reboot; only tells the notification connection
			// it did, and reconnects it.
			SendText(client, "200\r\n");
			SendText(g_notifySocket, "execution rebooting\r\n");
			if (g_notifySocket != INVALID_SOCKET)
				closesocket(g_notifySocket);
			g_notifySocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
			connect(g_notifySocket, (const sockaddr *)&g_notifyAddr, sizeof(g_notifyAddr));
			SendText(g_notifySocket, "execution pending\r\n");
			break;

		case CMD_TITLE:
			// The title to launch: name= (the XBE) and dir= (its folder; a
			// leading 'x' is dropped, then a backslash added).
			if (GetArg("NAME", args, value))
				strcpy(m_titleName, value);
			if (GetArg("DIR", args, value))
			{
				strcpy(m_titleDir, (value[0] == 'X' || value[0] == 'x') ? value + 1 : value);
				strcat(m_titleDir, "\\");
			}
			SendText(client, "200\r\n");
			break;

		case CMD_GO:
			// Quirk: prints DIRLIST's folder and the last NAME path, but the
			// launch is TITLE's.
			sprintf(text, "200- Executing %s%s\r\n", listDir, path);
			SendText(client, text);
			launch = true;
			break;

		case CMD_MKDIR:
			GetArg("NAME", args, value);
			CopyNamePath(path, value);
			SendText(client, CreateDirectoryA(path, NULL) ? "200\r\n" : "402\r\n");
			break;

		case CMD_RENAME:
			if (GetArg("NAME", args, value))
				CopyNamePath(path, value);
			if (GetArg("NEWNAME", args, value))
				CopyNamePath(newPath, value);
			SendText(client, MoveFileA(path, newPath) ? "200\r\n" : "402\r\n");
			break;

		case CMD_MAGICBOOT:
			// "title=<folder>\<xbe>[ DEBUG]".
			// Quirk: the path is only printed; what's launched is TITLE's.
			// A quoted path keeps its quote. Nothing is answered if the
			// arguments are just "title=".
			if (_strnicmp(args, "title=", 6) == 0)
			{
				int length = (int)strlen(args);
				if (length > 6)
				{
					char *suffix = args + length - 6;
					if (_stricmp(suffix, " DEBUG") == 0)
						*suffix = 0;
					// (Fix: a path without a backslash crashed.)
					char *file = strrchr(args, '\\');
					file = file != NULL ? file + 1 : args + 6;
					strcpy(path, file);
					*file = 0;
					strcpy(listDir, args + 6);
					sprintf(text, "200- Executing %s%s\r\n", listDir, path);
					SendText(client, text);
					launch = true;
				}
			}
			else
			{
				SendText(client, "400\r\n");
			}
			break;

		case CMD_GETFILE:
		{
			GetArg("NAME", args, value);
			CopyNamePath(path, value);
			SendText(client, "203\r\n");
			// The length (4 bytes, little-endian), then the data.
			// Quirk: if the file won't open, no length is sent.
			FILE *file = fopen(path, "rb");
			if (file != NULL)
			{
				fseek(file, 0, SEEK_END);
				int size = (int)ftell(file);
				fseek(file, 0, SEEK_SET);
				SendData(client, &size, 4);
				bool failed = false;
				while (!feof(file) && !failed)
				{
					// (Fix: the original closed the file when a send failed
					// and then went on reading it, and looped forever on a
					// read error.)
					int left = (int)fread(g_transferBuffer, 1, 0x1000, file);
					if (left == 0)
						break;
					int offset = 0;
					while (left != 0)
					{
						int sent = SendData(client, g_transferBuffer + offset, left);
						if (sent == SOCKET_ERROR)
						{
							failed = true;
							break;
						}
						offset += sent;
						left -= sent;
					}
				}
				fclose(file);
			}
			SendText(client, "200- xxxxxxxx\r\n");
			break;
		}

		case CMD_SETSYSTIME:
		{
			// Quirk: answers "bye" (but carries on).
			SendText(client, "200- bye\r\n");
			LARGE_INTEGER time;
			time.HighPart = (LONG)GetNumberArg("clockhi", args);
			time.LowPart = GetNumberArg("clocklo", args);
			NtSetSystemTime(&time, NULL);
			break;
		}

		case CMD_XBEINFO:
			// Quirk: an empty answer.
			SendText(client, "202- multiline response follows\r\n");
			SendText(client, ".\r\n");
			break;

		default:
			SendText(client, "407- unknown command\r\n");
			break;
		}
	}
	while (more);

	shutdown(client, SD_SEND);
	closesocket(client);

	if (launch)
	{
		sprintf(newPath, "%s%s", m_titleDir, m_titleName);
		SetLaunchTarget(newPath);
		m_launchRequested = true;
	}
}

// 0x00022FA0 (with operator new(0x41E), in CEvoxApp::Create)
void *CreateDebugServer()
{
	return new CDebugServer;
}

// Run's check of the server's byte +0x41D.
bool DebugServerWantsLaunch(void *server)
{
	return server != NULL && ((CDebugServer *)server)->LaunchRequested();
}
