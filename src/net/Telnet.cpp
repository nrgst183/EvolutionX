// The telnet server (0x00014EC0-0x000173BF), see Telnet.h.
//
// The original wraps the thread, the command dispatch and the PCI listing in
// try { ... } catch (...). MSVC 7.1's catch (...) also caught crashes (a bad
// MemDump address, say), so these were crash guards. clang's catch (...) only
// sees C++ exceptions, which nothing here throws, so they are left out; what
// each handler did is noted where it was.
#include "common/Platform.h"
#include "net/Telnet.h"
#include "app/Globals.h"
#include "hw/Hdd.h"

#include <conio.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

EVOX_LAYOUT(sizeof(CTelnetServer) == 0x1220, "CTelnetServer layout");

// The command line, split into arguments by ParseArgs. Arguments past argc
// point at an empty string, so commands may read them without checking.
static int g_argc;                      // 0x003D6FE0
static char **g_argv;                   // 0x003D6FE4 (g_argvBuffer, or one past it after PCIDUMP's "b:")
static char *g_argvBuffer[256];         // 0x003D6FE8
static char g_noArg[1];                 // 0x003D73E8 ""
static char g_sendBuffer[0x200];        // 0x003D73F0 Printf's text
static char g_numberText[32];           // 0x003D75F0 FormatNumber's result

// ReadChar's results besides a character (all negative).
#define READ_STOPPED      ((int)0x80000003)     // the server or the session is ending
#define READ_SELECT_ERROR ((int)0x80000000)
#define READ_EXCEPTION    ((int)0x80000001)
#define READ_NO_DATA      ((int)0x80000002)     // timed out, or recv failed

// Telnet option negotiation sent to each client: the server echoes, and
// there's no go-ahead (so the client sends each key as it's typed).
static const char g_willEcho[] = "\xFF\xFB\x01";        // 0x0007F21C IAC WILL ECHO
static const char g_willSuppressGoAhead[] = "\xFF\xFB\x03";    // 0x0007F218 IAC WILL SUPPRESS-GO-AHEAD

#define HISTORY_SIZE 16
#define TELNET_PORT 23

// 0x00094860: the commands, matched case-insensitively.
const CTelnetServer::Command CTelnetServer::s_commands[19] =
{
	{"DIR", &CTelnetServer::CmdDir},
	{"SMBUSDUMP", &CTelnetServer::CmdSmbusDump},
	{"MEMDUMP", &CTelnetServer::CmdMemDump},
	{"CDSECTORDUMP", &CTelnetServer::CmdCdSectorDump},
	{"HDDSECTORDUMP", &CTelnetServer::CmdHddSectorDump},
	{"PCIDUMP", &CTelnetServer::CmdPciDump},
	{"IODUMP", &CTelnetServer::CmdIoDump},
	{"O", &CTelnetServer::CmdIoOut},
	{"EXIT", &CTelnetServer::CmdExit},
	{"QUIT", &CTelnetServer::CmdExit},
	{"SaveMem", &CTelnetServer::CmdSaveMem},
	{"TEST2", &CTelnetServer::CmdPciPokeTest},
	{"smart", &CTelnetServer::CmdSmart},
	{"hddinfo", &CTelnetServer::CmdHddInfo},
	{"hddlockdisable", &CTelnetServer::CmdHddLockDisable},
	{"hddlockenable", &CTelnetServer::CmdHddLockEnable},
	{"hddmasterdisable", &CTelnetServer::CmdHddMasterDisable},
	{"hddlockdisablexboxhdkey", &CTelnetServer::CmdHddLockDisableXboxHDKey},
	{"hddlockdisablepassword", &CTelnetServer::CmdHddLockDisablePassword},
};

// ---------------------------------------------------------------------------
// The server

// 0x00017390
CTelnetServer::CTelnetServer()
{
	// Quirk: the thread starts before m_exit is cleared (harmless: the thread
	// clears it again for each client), and its handle is never closed.
	CreateThread(NULL, 0, ThreadProc, this, 0, NULL);
	m_exit = false;
}

// 0x00017320
DWORD WINAPI CTelnetServer::ThreadProc(void *param)
{
	g_networkThreads++;
	// try {
	((CTelnetServer *)param)->Run();
	// } catch (...) { DebugPrintf("telnet : nTelnetThread Error\n\r"); }
	g_networkThreads--;
	return 0;
}

// 0x00017130: listens on port 23 and serves one client at a time until
// g_stopNetwork.
void CTelnetServer::Run()
{
	m_historyIndex = 0;
	memset(m_history, 0, sizeof(m_history));
	timeval timeout = {1, 0};

	m_listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	memset(&m_address, 0, sizeof(m_address));
	m_address.sin_family = AF_INET;
	m_address.sin_port = htons(TELNET_PORT);
	m_address.sin_addr.s_addr = htonl(INADDR_ANY);
	// Quirk: errors from bind and listen are ignored.
	bind(m_listenSocket, (sockaddr *)&m_address, sizeof(m_address));
	listen(m_listenSocket, 10);

	while (!g_stopNetwork)
	{
		fd_set readable;
		FD_ZERO(&readable);
		FD_SET(m_listenSocket, &readable);
		if (select(0, &readable, NULL, NULL, &timeout) == SOCKET_ERROR)
			continue;
		if (!FD_ISSET(m_listenSocket, &readable))
			continue;
		SOCKET client = accept(m_listenSocket, NULL, NULL);
		if (client == INVALID_SOCKET)
			continue;
		m_clientSocket = client;
		m_exit = false;
		m_connectionLost = false;
		Shell();
		if (!m_connectionLost)
		{
			Printf("Bye.\r\n");
			Sleep(200);
		}
		closesocket(m_clientSocket);
		m_clientSocket = INVALID_SOCKET;
	}

	if (m_listenSocket != INVALID_SOCKET)
	{
		closesocket(m_listenSocket);
		m_listenSocket = INVALID_SOCKET;
	}
}

// 0x00014ED0: printf to the client.
int CTelnetServer::Printf(const char *format, ...)
{
	va_list args;
	va_start(args, format);
	// (Fix: the original's vsprintf had no bound.)
	vsnprintf(g_sendBuffer, sizeof(g_sendBuffer), format, args);
	va_end(args);
	return send(m_clientSocket, g_sendBuffer, strlen(g_sendBuffer), 0);   // 0x00014F00
}

// 0x00014F10: the next byte from the client (0-255), waiting up to
// timeoutSeconds for it, or one of the READ_ codes.
int CTelnetServer::ReadChar(int timeoutSeconds)
{
	timeval timeout = {timeoutSeconds, 0};
	if (g_stopNetwork || m_exit || m_connectionLost)
		return READ_STOPPED;
	fd_set readable, failed;
	FD_ZERO(&readable);
	FD_SET(m_clientSocket, &readable);
	FD_ZERO(&failed);
	FD_SET(m_clientSocket, &failed);
	if (select(0, &readable, NULL, &failed, &timeout) == SOCKET_ERROR)
		return READ_SELECT_ERROR;
	if (FD_ISSET(m_clientSocket, &failed))
	{
		m_connectionLost = true;    // (Fix: see below.)
		return READ_EXCEPTION;
	}
	if (!FD_ISSET(m_clientSocket, &readable))
		return READ_NO_DATA;
	BYTE c;
	if (recv(m_clientSocket, (char *)&c, 1, 0) != 1)
	{
		// (Fix: the original sets nothing here, so when the client closed
		// the connection the shell spun on recv() returning 0 until the
		// dashboard exited, and no other client could connect. m_connectionLost
		// was checked everywhere but never set; it ends the session now.)
		m_connectionLost = true;
		return READ_NO_DATA;
	}
	return c;
}

// 0x00015120
void CTelnetServer::Prompt()
{
	Printf("\n\r%s>", m_path);
}

// 0x00016D40: a session: the banner, then lines read with echo, backspace
// and a history on the up and down arrows, each run as a command.
void CTelnetServer::Shell()
{
	char line[0x200];
	unsigned length = 0;
	strcpy(m_path, "c:\\");
	send(m_clientSocket, g_willEcho, 3, 0);
	send(m_clientSocket, g_willSuppressGoAhead, 3, 0);
	Printf("RemoteX Telnet Server V1.1\n\r");
	Prompt();

	while (!g_stopNetwork && !m_exit && !m_connectionLost)
	{
		int c = ReadChar(1);
		if (c <= 0)
			continue;
		switch (c)
		{
		case '\b':
			if (length > 0)
			{
				length--;
				Printf("\b \b");
			}
			break;

		case '\n':
			break;

		case '\r':
			// Quirk: Enter on an empty line does nothing (no new prompt).
			if (length > 0)
			{
				line[length] = 0;
				strcpy(m_history[m_historyIndex], line);
				m_historyIndex = (m_historyIndex + 1) & (HISTORY_SIZE - 1);
				Printf("\r\x1B[K%s>%s\n\r", m_path, line);
				length = 0;
				Execute(line);
				Prompt();
			}
			break;

		case 0x1B:
		{
			// Quirk: the rest of an escape sequence is read with no wait, so
			// one split across packets is lost.
			c = ReadChar(0);
			if (c == 'O')
			{
				if (ReadChar(0) == 'P')     // F1
					Printf("f1");
			}
			else if (c == '[')
			{
				c = ReadChar(0);
				int step;
				if (c == 'A')               // up: back through the history
					step = -1;
				else if (c == 'B')          // down
					step = 1;
				else
					break;
				// The next nonempty entry that way, if any.
				int tries;
				for (tries = 0; tries < HISTORY_SIZE; tries++)
				{
					m_historyIndex = (m_historyIndex + step) & (HISTORY_SIZE - 1);
					if (m_history[m_historyIndex][0] != 0)
						break;
				}
				if (tries == HISTORY_SIZE)
					break;
				strcpy(line, m_history[m_historyIndex]);
				length = strlen(line);
				Printf("\r\x1B[K%s>%s", m_path, line);
			}
			break;
		}

		case 0xFF:
			// IAC: the client's answer to the negotiation (two more bytes), ignored.
			ReadChar(0);
			ReadChar(0);
			break;

		default:
			// (Fix: the original has no limit, so a long line overran the
			// 512-byte buffer, and anything over 255 characters overran its
			// history slot. Lines stop at 255 characters.)
			if (length >= sizeof(m_history[0]) - 1)
				break;
			line[length++] = (char)c;
			Printf("%c", c);
			break;
		}
	}
}

// 0x00015030: splits line in place into g_argc/g_argv at spaces, tabs and
// commas; "quoted text" is one argument. False if there are none.
static bool ParseArgs(char *line)
{
	enum { BETWEEN, QUOTED, WORD } state = BETWEEN;
	g_argc = 0;
	g_argv = g_argvBuffer;
	if (line == NULL)
		return false;
	for (int i = 0; i < 256; i++)
		g_argv[i] = g_noArg;
	for (int i = 0; line[i] != 0; i++)
	{
		char c = line[i];
		switch (state)
		{
		case BETWEEN:
			if (c == ' ' || c == '\t' || c == ',')
				break;
			// (Fix: the original has no limit on the count; with lines kept
			// to 255 characters there are at most 128.)
			if (g_argc >= 256)
				return true;
			// Quirk: a '"' at the very end of the line is an argument itself.
			if (c == '"' && line[i + 1] != 0)
			{
				g_argv[g_argc] = &line[i + 1];
				state = QUOTED;
			}
			else
			{
				g_argv[g_argc] = &line[i];
				state = WORD;
			}
			g_argc++;
			break;
		case QUOTED:
			if (c == '"')
			{
				line[i] = 0;
				state = BETWEEN;
			}
			break;
		case WORD:
			if (c == ',' || c == ' ' || c == '\t')
			{
				line[i] = 0;
				state = BETWEEN;
			}
			break;
		}
	}
	return g_argc != 0;
}

// 0x00016B90
void CTelnetServer::Execute(char *line)
{
	// try {
	if (!ParseArgs(line))
		return;
	for (const Command &command : s_commands)
	{
		if (_stricmp(command.name, g_argv[0]) == 0)
		{
			(this->*command.handler)();
			return;
		}
	}
	Printf("Unknown Command \"%s\"\r\n", g_argv[0]);
	// } catch (...) {}
}

// (Inline in 0x00016B90.)
void CTelnetServer::CmdExit()
{
	m_exit = true;
}

// ---------------------------------------------------------------------------
// Helpers for the commands

// 0x00015140: a number with '.' between groups of three digits
// ("1.234.567"), in a static buffer.
static const char *FormatNumber(LONGLONG number)
{
	int ones = (int)(number % 1000);
	int thousands = (int)(number / 1000 % 1000);
	LONGLONG millions = number / 1000 / 1000;
	// Quirk: four groups at most; past 999.999.999.999 the top one wraps.
	int millionGroup = (int)(millions % 1000);
	int billions = (int)(millions / 1000 % 1000);
	if (billions != 0)
		sprintf(g_numberText, "%d.%03d.%03d.%03d", billions, millionGroup, thousands, ones);
	else if (millionGroup != 0)
		sprintf(g_numberText, "%d.%03d.%03d", millionGroup, thousands, ones);
	else if (thousands != 0)
		sprintf(g_numberText, "%d.%03d", thousands, ones);
	else
		sprintf(g_numberText, "%d", ones);
	return g_numberText;
}

// One line of a hex dump (inline in each dump in the original):
// "address : 16 bytes in hex | the same as text". Returns the length.
static int FormatHexRow(char *out, DWORD address, const BYTE *bytes)
{
	int n = sprintf(out, "%08x : ", (unsigned)address);
	for (int i = 0; i < 16; i++)
		n += sprintf(out + n, "%02x ", bytes[i]);
	n += sprintf(out + n, " | ");
	for (int i = 0; i < 16; i++)
	{
		BYTE c = bytes[i] & 0x7F;
		if (c <= 0x1F)
			n += sprintf(out + n, ".");
		else
			n += sprintf(out + n, "%c", c);
	}
	return n;
}

// The whole disk, as the HDD code opens it (a copy of Hdd.cpp's private
// helper; the original inlines it in HddSectorDump).
static HANDLE OpenDisk()
{
	OBJECT_STRING name = RTL_CONSTANT_STRING("\\Device\\Harddisk0\\partition0");
	OBJECT_ATTRIBUTES attributes = {NULL, &name, OBJ_CASE_INSENSITIVE};
	IO_STATUS_BLOCK status;
	HANDLE disk = INVALID_HANDLE_VALUE;     // (Fix: the original leaves it unset if the open fails.)
	NtOpenFile(&disk, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes, &status,
		FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SYNCHRONOUS_IO_ALERT);
	return disk;
}

// The IDE registers and a buffer for IOCTL_IDE_PASS_THROUGH (as in Hdd.cpp).
struct TelnetAtaCommand
{
	BYTE features, sectorCount, sectorNumber, cylinderLow, cylinderHigh, driveHead, command, hostSendsData;
	DWORD dataSize;
	void *data;
};
EVOX_LAYOUT(sizeof(TelnetAtaCommand) == 16, "TelnetAtaCommand layout");

// 0x00023530 (Hdd.cpp's AtaCommand, which is private there): runs an ATA
// command through the disk driver.
static bool SendAtaCommand(TelnetAtaCommand *command)
{
	HANDLE disk = OpenDisk();
	if (disk == INVALID_HANDLE_VALUE)
		return false;
	IO_STATUS_BLOCK status;
	NtDeviceIoControlFile(disk, NULL, NULL, NULL, &status, 0x0004D028 /* IOCTL_IDE_PASS_THROUGH */, command,
		sizeof(*command), command, sizeof(*command));
	CloseHandle(disk);
	return true;
}

// The master password hddlockenable sets: "TEAMASSEMBLY", zero padded.
static void MakeMasterPassword(BYTE password[32])
{
	memset(password, 0, 32);
	strcpy((char *)password, "TEAMASSEMBLY");
}

// PCI configuration space through ports 0xCF8/0xCFC. address is
// bus << 16 | device << 11 | function << 8 | register.
// 0x00016520
static void WritePciConfig(DWORD address, DWORD value)
{
	_outpd(0xCF8, address | 0x80000000);
	_outpd(0xCFC, value);
}

// 0x00016540
static DWORD ReadPciConfig(DWORD address)
{
	_outpd(0xCF8, address | 0x80000000);
	return _inpd(0xCFC);
}

// 0x000948F8: PCI class codes (class << 8 | subclass) and their names.
struct PciClass
{
	WORD code;
	const char *name;
};
static const PciClass g_pciClasses[75] =
{
	{0x0000, ""},
	{0x0001, "VGA-compatible device"},
	{0x0100, "SCSI bus controller"},
	{0x0101, "IDE controller"},
	{0x0102, "Floppy disk controller"},
	{0x0103, "IPI bus controller"},
	{0x0104, "RAID controller"},
	{0x0180, "Other mass storage controller"},
	{0x0200, "Ethernet controller"},
	{0x0201, "Token Ring controller"},
	{0x0202, "FDDI controller"},
	{0x0203, "ATM controller"},
	{0x0204, "ISDN controller"},
	{0x0280, "Other network controller"},
	{0x0300, "VGA-compatible controller"},
	{0x0301, "XGA controller"},
	{0x0302, "3D controller"},
	{0x0380, "Other display controller"},
	{0x0400, "Video device"},
	{0x0401, "Audio device"},
	{0x0402, "Computer telephony device"},
	{0x0480, "Other multimedia device"},
	{0x0500, "RAM"},
	{0x0501, "Flash"},
	{0x0580, "Other memory controller"},
	{0x0600, "Host bridge"},
	{0x0601, "ISA bridge"},
	{0x0602, "EISA bridge"},
	{0x0603, "MCA bridge"},
	{0x0604, "PCI-to-PCI bridge"},
	{0x0605, "PCMCIA bridge"},
	{0x0605, "NuBus bridge"},       // Quirk: 0x0606 in the PCI spec, so never matched
	{0x0607, "CardBus bridge"},
	{0x0608, "RACEway bridge"},
	{0x0680, "Other bridge device"},
	{0x0700, "Serial controller"},
	{0x0701, "Parallel port"},
	{0x0702, "Multiport serial controller"},
	{0x0703, "Modem"},
	{0x0780, "Other communications device"},
	{0x0900, "Keyboard controller"},
	{0x0901, "Digitizer (pen)"},
	{0x0902, "Mouse controller"},
	{0x0903, "Scanner controller"},
	{0x0904, "Gameport controller"},
	{0x0980, "Other input controller"},
	{0x0A00, "Generic docking station"},
	{0x0A80, "Other type of docking station"},
	{0x0B00, "386"},
	{0x0B01, "386"},                // Quirk: the 486 is named "386" too
	{0x0B02, "Pentium"},
	{0x0B10, "Alpha"},
	{0x0B20, "PowerPC"},
	{0x0B30, "MIPS"},
	{0x0B40, "Co-processor"},
	{0x0C00, "IEEE 1394 (FireWire)"},
	{0x0C01, "ACCESS.bus"},
	{0x0C02, "SSA"},
	{0x0C03, "Universal Serial Bus (USB)"},
	{0x0C04, "Fibre Channel"},
	{0x0C05, "SMBus (System Management Bus)"},
	{0x0D00, "iRDA compatible controller"},
	{0x0D01, "Consumer IR controller"},
	{0x0D10, "RF controller"},
	{0x0D80, "Other type of wireless controller"},
	{0x0E00, "Intelligent I/O (I2O) Architecture"},
	{0x0F01, "TV"},
	{0x0F02, "Audio"},
	{0x0F03, "Voice"},
	{0x0F04, "Data"},
	{0x1000, "Network and computing en/decryption"},
	{0x1010, "Entertainment en/decryption"},
	{0x1080, "Other en/decryption"},
	{0x1100, "DPIO modules"},
	{0x1180, "Other data acquisition/signal processing controllers"},
};

static const char *PciClassName(DWORD classRegister)
{
	for (const PciClass &entry : g_pciClasses)
	{
		if (entry.code == (classRegister >> 16))
			return entry.name;
	}
	return NULL;
}

// ---------------------------------------------------------------------------
// The commands

// 0x00015230: DIR [name]: lists c:\*.*, or c:\<name> (Quirk: the argument is
// appended to "c:\", so "DIR games" lists just the folder's own entry; and
// the folder never changes, there's no CD).
void CTelnetServer::CmdDir()
{
	int files = 0, folders = 0;
	Printf("Directory of %s\n\r", m_path);
	Printf("xx-xx-xxxx  xx:xx  <DIR>          .\n\r");
	Printf("xx-xx-xxxx  xx:xx  <DIR>          ..\n\r");
	char pattern[0x200];
	strcpy(pattern, m_path);
	// (Fix: the original's strcat had no bound; the line is at most 255 characters.)
	strncat(pattern, g_argc == 2 ? g_argv[1] : "*.*", sizeof(pattern) - strlen(pattern) - 1);

	WIN32_FIND_DATA found;
	HANDLE find = FindFirstFile(pattern, &found);
	if (find != INVALID_HANDLE_VALUE)
	{
		do
		{
			// Quirk: the date shown is the creation time.
			FILETIME local;
			SYSTEMTIME time;
			FileTimeToLocalFileTime(&found.ftCreationTime, &local);
			FileTimeToSystemTime(&local, &time);
			char date[128];
			sprintf(date, "%02d-%02d-%04d  %02d:%02d", time.wDay, time.wMonth, time.wYear, time.wHour,
				time.wMinute);
			if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			{
				Printf("%s  %-14.14s %s\r\n", date, "<DIR>", found.cFileName);
				folders++;
			}
			else
			{
				Printf("%s  %14.14s %s\r\n", date, FormatNumber(found.nFileSizeLow), found.cFileName);
				files++;
			}
		} while (FindNextFile(find, &found));
		FindClose(find);    // (CloseHandle in the original, the same on the Xbox)
	}

	ULARGE_INTEGER freeBytes;
	freeBytes.QuadPart = 0;
	GetDiskFreeSpaceEx(m_path, NULL, NULL, &freeBytes);
	// Quirk: the files' total is always shown as 0 bytes.
	Printf("\t%8d File(s)  %14.14s bytes\n\r", files, FormatNumber(0));
	Printf("\t%8d Dir(s)   %14.14s bytes free\n\r", folders, FormatNumber((LONGLONG)freeBytes.QuadPart));
}

// 0x00015440: CDSECTORDUMP <sector> <count>, decimal; 2048-byte sectors.
void CTelnetServer::CmdCdSectorDump()
{
	if (g_argc != 3)
	{
		Printf("CdSectorDump V0.1\n\r");
		Printf("Usage : CdSectorDump <Sector> <Number Of Sectors>\n\r");
		return;
	}
	DWORD sector = strtoul(g_argv[1], NULL, 10);
	DWORD count = strtoul(g_argv[2], NULL, 10);
	HANDLE cd = CreateFile("CdRom0:", GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (cd == INVALID_HANDLE_VALUE)
		return;
	DWORD size = count << 11;
	DWORD start = sector << 11;     // Quirk: 32 bits, so nothing past 4 GB
	BYTE *buffer = (BYTE *)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	LONG high = 0;
	SetFilePointer(cd, start, &high, FILE_BEGIN);
	DWORD read;
	if (ReadFile(cd, buffer, size, &read, NULL))
	{
		for (DWORD offset = 0; offset < size; offset += 16)
		{
			char row[128];
			FormatHexRow(row, offset + start, buffer + offset);
			Printf("%s\r\n", row);
		}
	}
	else
	{
		Printf("Error Reading CD!\r\n");
	}
	// (Fix: the original passes 0 as the free type, which frees nothing, so
	// each dump leaked its buffer.)
	if (buffer != NULL)
		VirtualFree(buffer, 0, MEM_RELEASE);
	CloseHandle(cd);
}

// 0x00015640: smart: the disk's SMART data (hex dump), then each attribute's
// 12 bytes in decimal.
void CTelnetServer::CmdSmart()
{
	BYTE data[0x200];
	TelnetAtaCommand ata = {};
	ata.features = 0xD0;        // SMART READ DATA
	ata.cylinderLow = 0x4F;
	ata.cylinderHigh = 0xC2;
	ata.command = 0xB0;         // SMART
	ata.dataSize = sizeof(data);
	ata.data = data;
	memset(data, 0, sizeof(data));
	if (!SendAtaCommand(&ata))
		return;
	char row[128];
	for (DWORD offset = 0; offset < sizeof(data); offset += 16)
	{
		FormatHexRow(row, offset, data + offset);
		Printf("%s\r\n", row);
	}
	// The attribute table: 12-byte entries from offset 2; id 0 is unused.
	for (DWORD offset = 2; offset < 0x160; offset += 12)
	{
		if (data[offset] == 0)
			continue;
		int n = 0;
		for (int i = 0; i < 12; i++)
			n += sprintf(row + n, "%03d ", data[offset + i]);
		Printf("%s\r\n", row);
	}
}

// 0x000157E0: hddinfo: the disk's identify data, in 16-bit words.
void CTelnetServer::CmdHddInfo()
{
	BYTE data[0x200];
	TelnetAtaCommand ata = {};
	ata.command = 0xEC;         // IDENTIFY DEVICE
	ata.dataSize = sizeof(data);
	ata.data = data;
	memset(data, 0, sizeof(data));
	if (!SendAtaCommand(&ata))
		return;
	for (DWORD offset = 0; offset < sizeof(data); offset += 16)
	{
		char row[128];
		int n = sprintf(row, "%08x : ", (unsigned)(offset >> 1));
		for (int i = 0; i < 16; i += 2)
			n += sprintf(row + n, "%04x ", *(WORD *)&data[offset + i]);
		n += sprintf(row + n, " | ");
		for (int i = 0; i < 16; i++)
		{
			BYTE c = data[offset + i] & 0x7F;
			n += c <= 0x1F ? sprintf(row + n, ".") : sprintf(row + n, "%c", c);
		}
		Printf("%s\r\n", row);
	}
}

// 0x00015920: hddlockdisable: removes the lock with the disk's key.
void CTelnetServer::CmdHddLockDisable()
{
	if (HddKeyIsZero())
	{
		Printf("Error : XboxHDKey BAD\n\r");
		return;
	}
	AtaSecurity(ATA_SECURITY_DISABLE_PASSWORD, 0, g_hddKey);
	ReadIdentify();
}

// 0x00015960: hddlockenable: locks the disk with the disk's key as the user
// password and "TEAMASSEMBLY" as the master password.
void CTelnetServer::CmdHddLockEnable()
{
	if (HddKeyIsZero())
	{
		Printf("Error : XboxHDKey BAD\n\r");
		return;
	}
	BYTE master[32];
	MakeMasterPassword(master);
	AtaSecurity(ATA_SECURITY_SET_PASSWORD, 1, master);
	AtaSecurity(ATA_SECURITY_SET_PASSWORD, 0, g_hddKey);
	ReadIdentify();
}

// 0x00015A00: hddmasterdisable: removes the lock with the master password
// hddlockenable sets.
void CTelnetServer::CmdHddMasterDisable()
{
	// Quirk: checks the disk's key though it doesn't use it.
	if (HddKeyIsZero())
	{
		Printf("Error : XboxHDKey BAD\n\r");
		return;
	}
	BYTE master[32];
	MakeMasterPassword(master);
	AtaSecurity(ATA_SECURITY_DISABLE_PASSWORD, 1, master);
	ReadIdentify();
}

#define ATA_SECURITY_UNLOCK 0xF2

// 0x00015A90: hddlockdisablexboxhdkey <16 hex bytes>: unlocks and removes
// the lock with the password made from another console's XboxHDKey and this
// disk's model and serial number.
void CTelnetServer::CmdHddLockDisableXboxHDKey()
{
	if (g_argc != 17)
	{
		Printf("Usage : HDDLockDisableXboxHDKey <Key[0]> <Key[1]> ... <Key[15]>\n\r");
		return;
	}
	BYTE key[16];
	for (int i = 0; i < 16; i++)
		key[i] = (BYTE)strtoul(g_argv[i + 1], NULL, 16);
	BYTE password[32];
	memset(password, 0, sizeof(password));
	XcHMAC(key, 16, (PUCHAR)HalDiskModelNumber.Buffer, HalDiskModelNumber.Length,
		(PUCHAR)HalDiskSerialNumber.Buffer, HalDiskSerialNumber.Length, password);
	AtaSecurity(ATA_SECURITY_UNLOCK, 0, password);
	AtaSecurity(ATA_SECURITY_DISABLE_PASSWORD, 0, password);
	ReadIdentify();
}

// 0x00015B50: hddlockdisablepassword <32 hex bytes>: unlocks and removes the
// lock with the given user password.
void CTelnetServer::CmdHddLockDisablePassword()
{
	if (g_argc != 33)
	{
		Printf("Usage : HDDLockDisablePassword <Key[0]> <Key[1]> ... <Key[31]>\n\r");
		return;
	}
	BYTE password[32];
	for (int i = 0; i < 32; i++)
		password[i] = (BYTE)strtoul(g_argv[i + 1], NULL, 16);
	AtaSecurity(ATA_SECURITY_UNLOCK, 0, password);
	AtaSecurity(ATA_SECURITY_DISABLE_PASSWORD, 0, password);
	ReadIdentify();
}

// 0x00015BD0: HDDSECTORDUMP <sector> <count>, decimal; 512-byte sectors.
void CTelnetServer::CmdHddSectorDump()
{
	if (g_argc != 3)
	{
		Printf("HddSectorDump V0.1\n\r");
		Printf("Usage : HddSectorDump <Sector> <Number Of Sectors>\n\r");
		return;
	}
	DWORD sector = strtoul(g_argv[1], NULL, 10);
	DWORD count = strtoul(g_argv[2], NULL, 10);
	HANDLE disk = OpenDisk();
	if (disk == INVALID_HANDLE_VALUE)
		return;
	DWORD size = count << 9;
	BYTE *buffer = (BYTE *)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	LARGE_INTEGER start;
	start.QuadPart = (LONGLONG)sector << 9;
	SetFilePointer(disk, start.LowPart, &start.HighPart, FILE_BEGIN);
	DWORD read;
	if (ReadFile(disk, buffer, size, &read, NULL))
	{
		for (DWORD offset = 0; offset < size; offset += 16)
		{
			char row[128];
			FormatHexRow(row, offset + (sector << 9), buffer + offset);    // (the low 32 bits)
			Printf("%s\r\n", row);
		}
	}
	else
	{
		Printf("Error Reading HDD!\r\n");
	}
	if (buffer != NULL)
		VirtualFree(buffer, 0, MEM_RELEASE);    // (Fix: as in CdSectorDump.)
	CloseHandle(disk);
}

// 0x00015DF0: SMBUSDUMP <address> <length> <B/W>, hex: reads registers 0 to
// length-1 of an SMBus device, a byte at a time (B) or a word (W).
void CTelnetServer::CmdSmbusDump()
{
	if (g_argc != 4)
	{
		Printf("SMBUSDump V0.2\n\r");
		Printf("Usage : SMBUSDump <Adr> <Len> <B/W>\n\r");
		return;
	}
	DWORD address = strtoul(g_argv[1], NULL, 16);
	DWORD length = strtoul(g_argv[2], NULL, 16);
	bool words = g_argv[3][0] != 'b' && g_argv[3][0] != 'B';
	for (DWORD offset = 0; offset < length; offset += 16)
	{
		BYTE bytes[16];
		// Quirk: in word mode the register numbers step by 2 (each word is
		// stored low byte first).
		for (DWORD i = 0; i < 16; i += words ? 2 : 1)
		{
			ULONG value = 0;
			HalReadSMBusValue((UCHAR)(address | 1), (UCHAR)(offset + i), words, &value);
			bytes[i] = (BYTE)value;
			if (words)
				bytes[i + 1] = (BYTE)(value >> 8);
		}
		char row[128];
		FormatHexRow(row, offset, bytes);
		Printf("%s\r\n", row);
	}
}

// 0x00015FD0: MEMDUMP <address> <length>, hex: physical memory (or any
// physical address: it's mapped uncached).
void CTelnetServer::CmdMemDump()
{
	if (g_argc != 3)
	{
		Printf("MemDump V0.1\n\r");
		Printf("Usage : MemDump <Addresse> <Len>\n\r");
		return;
	}
	DWORD address = strtoul(g_argv[1], NULL, 16);
	DWORD length = strtoul(g_argv[2], NULL, 16);
	if (address + length < address)
		length = 0xFFFFFFFF - address;
	BYTE *mapped = (BYTE *)MmMapIoSpace(address, length, PAGE_READWRITE | PAGE_NOCACHE);
	if (length != 0)
	{
		// Quirk: whole lines of 16, so up to 15 bytes past length are read.
		DWORD lines = ((length - 1) >> 4) + 1;
		for (DWORD line = 0; line < lines; line++)
		{
			char row[128];
			FormatHexRow(row, address + line * 16, mapped + line * 16);
			Printf("%s\n\r", row);
		}
	}
	MmUnmapIoSpace(mapped, length);
}

// 0x00016140: SaveMem <file> <address> <length> (hex): writes physical
// memory to a file.
void CTelnetServer::CmdSaveMem()
{
	if (g_argc != 4)
	{
		Printf("SaveMem V0.1\n\r");
		Printf("Usage : SaveMem <FileName> <Addresse> <Len>\n\r");
		return;
	}
	DWORD address = strtoul(g_argv[2], NULL, 16);
	DWORD length = strtoul(g_argv[3], NULL, 16);
	if (address + length < address)
		length = 0xFFFFFFFF - address;
	void *mapped = MmMapIoSpace(address, length, PAGE_READWRITE | PAGE_NOCACHE);
	FILE *file = fopen(g_argv[1], "wb");
	if (file != NULL)
	{
		fwrite(mapped, 1, length, file);
		fclose(file);
	}
	else
	{
		Printf("Error Creating File %s\n\r", g_argv[1]);
	}
	MmUnmapIoSpace(mapped, length);
}

// 0x00016210: TEST2 <config address>, hex: an experiment, apparently looking
// for the PCI register that hides the flash: for each config register from
// the given one to the end of its 256 bytes, writes 00000000, 01010101 ...
// FFFFFFFF to it and reports each value with which the flash at 0xFF000000
// reads as something other than FFFFFFFF. Then shows XboxHardwareInfo.Flags.
// Quirk: no usage text and no argument check (no argument means address 0);
// the address goes to port 0xCF8 as given, so it needs bit 31 set to reach
// config space; and the registers are left with FFFFFFFF written to them.
void CTelnetServer::CmdPciPokeTest()
{
	DWORD address = strtoul(g_argv[1], NULL, 16);
	volatile DWORD *flash = (volatile DWORD *)MmMapIoSpace(0xFF000000, 16, PAGE_READWRITE | PAGE_NOCACHE);
	DWORD count = ((255 - (address & 0xFF)) >> 2) + 1;
	do
	{
		Printf("%08x\n\r", address);
		for (ULONGLONG value = 0; value < 0x100000000ull; value += 0x01010101)
		{
			_outpd(0xCF8, address);
			_outpd(0xCFC, (DWORD)value);
			if (*flash != 0xFFFFFFFF)
			{
				Printf("%08x-%08x\n\r", address, (DWORD)value);
				Sleep(100);
			}
		}
		address += 4;
	} while (--count != 0);
	MmUnmapIoSpace((void *)flash, 16);
	Printf("%08x\n\r", XboxHardwareInfo.Flags);
}

// 0x00016320: O <port> <byte>, hex: writes a byte to an I/O port.
void CTelnetServer::CmdIoOut()
{
	if (g_argc != 3)
	{
		Printf("IO Out V0.1\n\r");
		Printf("Usage : O <Addresse> <Data>\n\r");
		return;
	}
	WORD port = (WORD)strtoul(g_argv[1], NULL, 16);
	DWORD data = strtoul(g_argv[2], NULL, 16);
	_outp(port, (BYTE)data);
}

// 0x00016390: IODUMP <port> <length>, hex: reads I/O ports a byte at a time.
void CTelnetServer::CmdIoDump()
{
	if (g_argc != 3)
	{
		Printf("IODump V0.1\n\r");
		Printf("Usage : IODump <Addresse> <Len>\n\r");
		return;
	}
	DWORD port = strtoul(g_argv[1], NULL, 16);
	DWORD length = strtoul(g_argv[2], NULL, 16);
	// Quirk: only a 32-bit overflow is clamped; the ports wrap at 16 bits.
	if (port + length < port)
		length = 0xFFFF - port;
	for (DWORD offset = 0; offset < length; offset += 16)
	{
		BYTE bytes[16];
		for (DWORD i = 0; i < 16; i++)
			bytes[i] = (BYTE)_inp((WORD)(port + offset + i));
		char row[128];
		FormatHexRow(row, offset + port, bytes);
		Printf("%s\n\r", row);
	}
}

// 0x00016690: one PCI function's details: where it is, its class, and its
// 256 configuration bytes. Leaves the register part of *address at 0xFC.
void CTelnetServer::ShowPciDevice(DWORD *address)
{
	DWORD a = *address;
	Printf("Bus : %d Device : %d Func : %d -> %08x : ", (a >> 16) & 0x1F, (a & 0xFFFF) >> 11, (a >> 8) & 7, a);
	*address = (*address & ~0xFF) | 0x08;
	const char *name = PciClassName(ReadPciConfig(*address));
	if (name != NULL)
		Printf("%s", name);
	Printf("\n\r");
	for (DWORD reg = 0; reg < 256; reg += 4)
	{
		*address = (*address & ~0xFF) | reg;
		Printf((reg & 0xF) != 0 ? " - " : "\n\r");
		Printf("%02x : %08lx", reg, ReadPciConfig(*address));
	}
	Printf("\n\r");
}

// 0x00016780: every PCI function present: one line each, or (details) all
// of ShowPciDevice. Function 1 and up of bus 0 device 0 aren't read.
void CTelnetServer::ListPciDevices(bool details)
{
	// try {
	for (int bus = 0; bus < 32; bus++)
	{
		for (int device = 0; device < 32; device++)
		{
			for (int function = 0; function < 8; function++)
			{
				DWORD address = ((bus & 0x1F) << 16) | ((device & 0x1F) << 11) | ((function & 7) << 8);
				if (address == 0x00000100)
					break;
				if (address == 0x00010800)
				{
					// Quirk: bus 1 device 1 is skipped by moving on to the
					// next bus mid-loop: the rest of this device's functions,
					// and the devices after it, are read on bus 2, and bus 2's
					// own pass then starts at bus 3.
					bus++;
					continue;
				}
				DWORD id = ReadPciConfig(address);
				if (id == 0xFFFFFFFF)
					continue;
				if (details)
				{
					DWORD shown = address;
					ShowPciDevice(&shown);
				}
				else
				{
					Printf("%08lx:%2d:%2d:%d %08lx - ", address, bus, device, function, id);
					const char *name = PciClassName(ReadPciConfig(address | 0x08));
					if (name != NULL)
						Printf("%s", name);
					Printf("\n\r");
				}
				// Not a multi-function device: on to the next.
				if (function == 0 && !(ReadPciConfig(address | 0x0C) & 0x00800000))
					break;
			}
		}
	}
	// } catch (...) { Printf("Error :(\n\r"); }
}

// 0x00016570: for PCIDUMP's writes: the register (rounded down to its dword)
// and, from the hex digits in valueText, the value to OR in and the mask of
// the bits to keep, so that only the bytes given change. "12" at register
// 0x41 is value 0x00001200, mask 0xFFFF00FF. Too many digits: nothing changes.
// Quirk: an 'x' in valueText is taken as a nibble to keep.
static DWORD ParsePciWrite(const char *registerText, const char *valueText, DWORD *value, DWORD *mask)
{
	DWORD reg = strtoul(registerText, NULL, 16);
	unsigned start = 2 * (4 - (reg & 3)) - strlen(valueText);
	if (start > 7)
	{
		*mask = 0xFFFFFFFF;
		*value = 0;
		return reg & ~3;
	}
	char digits[32];
	memset(digits, 'x', 8);
	strcpy(digits + start, valueText);
	strcat(digits, "xxxxxxxx");
	digits[8] = 0;
	strlwr(digits);
	*mask = 0;
	for (int i = 0; i < 8; i++)
	{
		if (digits[i] == 'x')
		{
			*mask = (*mask << 4) | 0xF;
			digits[i] = '0';
		}
		else
		{
			*mask <<= 4;
		}
	}
	*value = strtoul(digits, NULL, 16);
	return reg & ~3;
}

// 0x00016910: PCIDUMP [b:<bus>] [all | <device> [<function>] [<register> <value>]]
// (decimal except the register and value):
//   PCIDUMP                       lists the functions present
//   PCIDUMP all                   shows them all in full
//   PCIDUMP dev [func]            shows one
//   PCIDUMP dev reg value         writes to function 0's register, and shows it
//   PCIDUMP dev func reg value    the same for another function
void CTelnetServer::CmdPciDump()
{
	bool show = false, write = false;
	DWORD address = 0;
	DWORD value = 0, mask = 0;
	Printf("\n\rPCIDump V2.0\n\r");
	if (g_argc >= 2)
	{
		const char *arg = g_argv[1];
		if ((arg[0] == 'b' || arg[0] == 'B') && arg[1] == ':')
		{
			address = (strtol(arg + 2, NULL, 10) & 0x1F) << 16;
			g_argv++;               // drop it
			g_argc--;
		}
	}
	if (g_argc == 1)
	{
		ListPciDevices(false);
		return;
	}
	if (g_argc == 2)
	{
		if (_stricmp(g_argv[1], "all") == 0)
		{
			ListPciDevices(true);
			return;
		}
		address = (address & ~0xF800) | ((strtol(g_argv[1], NULL, 10) << 11) & 0xF800);
		show = true;
	}
	if (g_argc == 3)
	{
		DWORD device = strtol(g_argv[1], NULL, 10) & 0x1F;
		DWORD function = strtol(g_argv[2], NULL, 10) & 7;
		address = (address & 0xFFFF00FF) | (((device << 3) | function) << 8);
		show = true;
	}
	if (g_argc == 4)
	{
		DWORD device = strtol(g_argv[1], NULL, 10) & 0x1F;
		DWORD reg = ParsePciWrite(g_argv[2], g_argv[3], &value, &mask);
		address = (address & 0xFFFF0700) | (device << 11) | (reg & 0xFF);
		show = write = true;
	}
	if (g_argc == 5)
	{
		DWORD device = strtol(g_argv[1], NULL, 10) & 0x1F;
		DWORD function = strtol(g_argv[2], NULL, 10) & 7;
		DWORD reg = ParsePciWrite(g_argv[3], g_argv[4], &value, &mask);
		address = (address & 0xFFFF0000) | (((device << 3) | function) << 8) | (reg & 0xFF);
		show = write = true;
	}
	if (write)
	{
		Printf("%08x-%08x,%08x\r\n", address, mask, value);
		WritePciConfig(address, value | (mask & ReadPciConfig(address)));
	}
	if (show)
		ShowPciDevice(&address);
}
