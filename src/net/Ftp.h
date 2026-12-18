// The FTP server (0x00012760-0x00014EBF): a small active-mode-only FTP
// server on port 21, one thread per client, with EvoX's own commands for
// flashing the BIOS, launching an XBE, memory, CD and hard disk dumps, disk
// info and formatting a partition.
#pragma once

#include "common/Platform.h"
#include "net/Socket.h"

class CFtpServer                    // 0x5E0 bytes
{
public:
	// Reads [FTP] Password and Enable from evox.ini and, if enabled, starts
	// the listening thread.
	CFtpServer();                   // 0x00014D90
	virtual ~CFtpServer() {}        // 0x00012750 (vtable 0x0007DCAC, deleting destructor 0x00013630)

	// Set when a client asked for an XBE to be launched (EXECUTE); the app
	// then launches g_launchXbe.
	bool WantsLaunch() const { return m_launchPending; }
	// The BIOS file a client asked to flash (FLASHBIOS), once: NULL when none.
	const char *TakeFlashFile();

	// The threads.
	void ListenLoop();                                          // 0x00014C10
	void Session(SOCKET control);                               // 0x00013BF0

private:
	// Replies on the control connection (a printf).
	void Reply(CSocket *control, const char *format, ...);      // 0x00012760
	// The next command line (up to CR or LF); false when the client went
	// away or the network is stopping.
	bool ReadLine(CSocket *control, char *line, int size);      // 0x000127A0
	// The disk's free bytes with dot separators, into m_freeSpace.
	void FormatFreeSpace(const char *root);                     // 0x000128C0
	void SendFile(CSocket *data, const char *path);            // 0x00012AC0
	bool ReceiveFile(CSocket *data, const char *path);          // 0x00012B70
	void ListDirectory(CSocket *data, const char *dir);         // 0x00013650

	// EvoX's commands.
	void DumpMemory(CSocket *control, DWORD address, DWORD length);         // 0x00012C50
	void DumpHddSectors(CSocket *control, DWORD sector, DWORD count);       // 0x00012D70
	void DumpCdSectors(CSocket *control, DWORD sector, DWORD count);        // 0x00012F70
	void SendDiskInfo(CSocket *control, const char *root);                  // 0x00013150
	void MakeFormatKey(CSocket *control, const char *device);               // 0x000132F0
	void FormatWithKey(CSocket *control, DWORD key);                        // 0x000133C0
	// A FATX-safe version of a file or folder name, into m_fatxName.
	char *ToFatxName(const char *name, bool isFolder);                      // 0x00013490

public:
	CSocket *m_listen;              // +0x004 listening on port 21
	sockaddr_in m_listenAddress;    // +0x008
	// Quirk: one data address for the whole server, not one per client, so
	// two clients giving PORT at once can swap each other's connection.
	sockaddr_in m_dataAddress;      // +0x018 from the last PORT
	BYTE m_unused28[0x28];          // +0x028
	// Quirk: these three buffers are shared by all clients' threads too.
	char m_fatxName[0x100];         // +0x050 ToFatxName's result
	char m_formatPath[0x100];       // +0x150 FORMATPATH's device
	ANSI_STRING m_formatDevice;     // +0x250 (Buffer: m_formatPath)
	DWORD m_formatKey;              // +0x258 0xFFFFFFFF: none
	char m_freeSpace[0x100];        // +0x25C FormatFreeSpace's result
	bool m_flashPending;            // +0x35C
	char m_flashFile[0x200];        // +0x35D
	bool m_launchPending;           // +0x55D
	char m_password[0x82];          // +0x55E [FTP] Password (default "xbox")
};

// What the app calls (it keeps the server as a void *).
void *CreateFtpServer();                            // new CFtpServer (0x00014D90)
bool FtpServerWantsLaunch(void *server);            // its byte +0x55D
const char *FtpServerTakeFlashFile(void *server);   // its byte +0x35C and text +0x35D
