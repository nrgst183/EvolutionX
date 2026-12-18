// The telnet server ("RemoteX Telnet Server V1.1", 0x00014EC0-0x000173BF):
// one client at a time on port 23, a command line with a 16-line history,
// and commands for poking at the hardware: memory, I/O port, PCI, SMBus and
// sector dumps, SMART and identify data, and the disk's lock.
//
// main() creates it with `new CTelnetServer` when [Telnet] Enable is set;
// the constructor starts its thread, which runs until g_stopNetwork. The
// object is never deleted.
#pragma once

#include "common/Platform.h"

class CTelnetServer                 // 0x1220 bytes
{
public:
	CTelnetServer();                // 0x00017390
	virtual ~CTelnetServer() {}     // 0x00014EC0 (vtable 0x0007ED44, deleting destructor 0x00016760)

private:
	static DWORD WINAPI ThreadProc(void *param);       // 0x00017320
	void Run();                                         // 0x00017130
	void Shell();                                       // 0x00016D40
	void Execute(char *line);                           // 0x00016B90

	int Printf(const char *format, ...);                // 0x00014ED0
	int ReadChar(int timeoutSeconds);                   // 0x00014F10
	void Prompt();                                      // 0x00015120

	// The commands (by the names typed; any case).
	void CmdDir();                                      // 0x00015230 DIR
	void CmdCdSectorDump();                             // 0x00015440 CDSECTORDUMP
	void CmdSmart();                                    // 0x00015640 smart
	void CmdHddInfo();                                  // 0x000157E0 hddinfo
	void CmdHddLockDisable();                           // 0x00015920 hddlockdisable
	void CmdHddLockEnable();                            // 0x00015960 hddlockenable
	void CmdHddMasterDisable();                         // 0x00015A00 hddmasterdisable
	void CmdHddLockDisableXboxHDKey();                  // 0x00015A90 hddlockdisablexboxhdkey
	void CmdHddLockDisablePassword();                   // 0x00015B50 hddlockdisablepassword
	void CmdHddSectorDump();                            // 0x00015BD0 HDDSECTORDUMP
	void CmdSmbusDump();                                // 0x00015DF0 SMBUSDUMP
	void CmdMemDump();                                  // 0x00015FD0 MEMDUMP
	void CmdSaveMem();                                  // 0x00016140 SaveMem
	void CmdPciPokeTest();                              // 0x00016210 TEST2
	void CmdIoOut();                                    // 0x00016320 O
	void CmdIoDump();                                   // 0x00016390 IODUMP
	void CmdPciDump();                                  // 0x00016910 PCIDUMP
	void CmdExit();                                     // (inline in 0x00016B90) EXIT, QUIT

	void ShowPciDevice(DWORD *address);                 // 0x00016690
	void ListPciDevices(bool details);                  // 0x00016780

	struct Command
	{
		const char *name;
		void (CTelnetServer::*handler)();
	};
	static const Command s_commands[19];                // 0x00094860

	// The original keeps CSocket pointers at +0x04 and +0x08 (heap objects
	// that only hold the SOCKET); the handles are kept directly here.
	SOCKET m_listenSocket;              // +0x04 (a CSocket *)
	SOCKET m_clientSocket;              // +0x08 (a CSocket *), the connected client
	sockaddr_in m_address;              // +0x0C port 23, any address
	volatile bool m_exit;               // +0x1C EXIT/QUIT typed
	volatile bool m_connectionLost;     // +0x1D the client went away (no "Bye.")
	char m_path[0x200];                 // +0x1E the prompt and DIR's folder: always "c:\"
	char m_history[16][0x100];          // +0x21E the command lines entered
	BYTE m_historyIndex;                // +0x121E the next slot (0-15)
};
