// The RemoteX debugger: what the debug in-game module (ell_debug,
// TSR_Type 2) adds to the normal one. Before the title starts it
//
//   - links Q: to EvoX's folder (E:\tdata\evox) for its memory dumps
//   - keeps a table of the title's memory (its XBE sections, then what it
//     allocates and frees, through hooks on its kernel imports)
//   - keeps a list of the title's threads, to freeze and unfreeze them
//   - takes over the kernel's debug routine, for breakpoints in the debug
//     registers
//   - starts the network (XNet, which the title is kept off: see the Phy
//     hooks) and a telnet server on port 23 with a command line:
//
//       FREEZE/FR, UFREEZE/UF     stop and restart the title's threads
//       BPX n adr                 breakpoint n (0-3) on execution
//       BPMB/BPMW/BPMD n adr RW|W breakpoint on a byte/word/dword's
//                                 reads and writes, or writes
//       BPD/BPE/BPC n, BPL        disable, enable, clear, list
//       RESET, SRESET             halt, quick reboot
//       TEST                      the memory table, with checksums
//       VALUE n                   memory search: dump the title's memory to
//                                 the next of 8 slots (q:\memdump.nnn) with
//                                 the value the player sees now, then list
//                                 the addresses that held each slot's value
//       NEWSEARCH                 forget the slots
//       DB adr len, POKE adr byte dump, write memory
//
// Addresses in the comments are offsets in the debug module's code.
#include "InGame.h"

extern "C" {

// ---- XNet (RXDK's libxnet.lib), as the debugger calls it ----

typedef ULONG_PTR SOCKET;
#define INVALID_SOCKET ((SOCKET)~0)
#define SOCKET_ERROR (-1)

struct XNetStartupParams
{
	BYTE cfgSizeOfStruct;
	BYTE cfgFlags;
	BYTE cfgPrivatePoolSizeInPages;
	BYTE cfgEnetReceiveQueueLength;
	BYTE cfgIpFragMaxSimultaneous;
	BYTE cfgIpFragMaxPacketDiv256;
	BYTE cfgSockMaxSockets;
	BYTE cfgSockDefaultRecvBufsizeInK;
	BYTE cfgSockDefaultSendBufsizeInK;
	BYTE cfgKeyRegMax;
	BYTE cfgSecRegMax;
	BYTE cfgQosDataLimitDiv4;
};
#define XNET_STARTUP_BYPASS_SECURITY 0x01

struct XnAddr
{
	BYTE data[36];
};
#define XNET_GET_XNADDR_PENDING 0
#define XNET_ETHERNET_LINK_ACTIVE 0x01

struct SockAddrIn
{
	short family;
	USHORT port;
	ULONG address;
	char zero[8];
};

struct FdSet
{
	UINT count;
	SOCKET sockets[64];
};

struct TimeVal
{
	LONG seconds;
	LONG microseconds;
};

int STDCALL XNetStartup(const XNetStartupParams *params);
DWORD STDCALL XNetGetEthernetLinkStatus();
DWORD STDCALL XNetGetTitleXnAddr(XnAddr *address);
int STDCALL WSAStartup(WORD version, void *data);
SOCKET STDCALL socket(int family, int type, int protocol);
int STDCALL bind(SOCKET s, const SockAddrIn *address, int length);
int STDCALL listen(SOCKET s, int backlog);
SOCKET STDCALL accept(SOCKET s, SockAddrIn *address, int *length);
int STDCALL select(int count, FdSet *read, FdSet *write, FdSet *except, const TimeVal *timeout);
int STDCALL __WSAFDIsSet(SOCKET s, FdSet *set);
int STDCALL recv(SOCKET s, char *buffer, int length, int flags);
int STDCALL send(SOCKET s, const char *buffer, int length, int flags);
int STDCALL closesocket(SOCKET s);
USHORT STDCALL htons(USHORT value);
ULONG STDCALL htonl(ULONG value);

// ---- The title's memory ----

#ifndef MEM_RESERVE
#define MEM_RESERVE 0x2000
#endif
#ifndef MEM_RELEASE
#define MEM_RELEASE 0x8000
#endif

// What the memory table keeps of a block (and, in a slot, where its dump is
// in the slot's file, and whether the search has ruled it out).
struct Region
{
	DWORD base;
	DWORD size;
	DWORD excluded;
	DWORD fileOffset;
};
#define REGION_COUNT 0x200

static Region g_regions[REGION_COUNT];  // 0x0002E180

static void AddRegion(DWORD base, DWORD size)
{
	for (unsigned i = 0; i < REGION_COUNT; i++)
	{
		if (g_regions[i].base == 0)
		{
			g_regions[i].base = base;
			g_regions[i].size = size;
			return;
		}
	}
}

// 0x00002820: the title's NtAllocateVirtualMemory; reservations go into
// the table.
NTSTATUS STDCALL AllocateVirtualMemoryHook(PVOID *base, ULONG_PTR zeroBits, PSIZE_T size, ULONG type, ULONG protect)
{
	NTSTATUS status = NtAllocateVirtualMemory(base, zeroBits, size, type, protect);
	if (status == STATUS_SUCCESS && (type & MEM_RESERVE))
		AddRegion((DWORD)*base, *size);
	return status;
}

// 0x000029FB: the title's NtFreeVirtualMemory; a release takes the block,
// and the blocks inside it after it in the table, out.
NTSTATUS STDCALL FreeVirtualMemoryHook(PVOID *base, PSIZE_T size, ULONG type)
{
	if (type & MEM_RELEASE)
	{
		for (unsigned i = 0; i < REGION_COUNT; i++)
		{
			if (g_regions[i].base != (DWORD)*base)
				continue;
			for (unsigned j = i + 1; j < REGION_COUNT; j++)
			{
				if (g_regions[j].base >= g_regions[i].base &&
				    g_regions[j].base < g_regions[i].base + g_regions[i].size)
				{
					g_regions[j].base = 0;
					g_regions[j].size = 0;
				}
			}
			g_regions[i].base = 0;
			g_regions[i].size = 0;
		}
	}
	return NtFreeVirtualMemory(base, size, type);
}

// 0x000028AE: the title's MmAllocateContiguousMemoryEx.
PVOID STDCALL AllocateContiguousMemoryExHook(SIZE_T size, ULONG_PTR lowest, ULONG_PTR highest, ULONG_PTR alignment, ULONG protect)
{
	PVOID p = MmAllocateContiguousMemoryEx(size, lowest, highest, alignment, protect);
	if (p != nullptr)
		AddRegion((DWORD)p, size);
	return p;
}

// 0x0000292B: the title's MmAllocateContiguousMemory.
PVOID STDCALL AllocateContiguousMemoryHook(SIZE_T size)
{
	PVOID p = MmAllocateContiguousMemory(size);
	if (p != nullptr)
		AddRegion((DWORD)p, size);
	return p;
}

// 0x00002998: the title's MmFreeContiguousMemory.
VOID STDCALL FreeContiguousMemoryHook(PVOID base)
{
	for (unsigned i = 0; i < REGION_COUNT; i++)
	{
		if (g_regions[i].base == (DWORD)base)
		{
			g_regions[i].base = 0;
			g_regions[i].size = 0;
			break;
		}
	}
	MmFreeContiguousMemory(base);
}

// 0x00005640: the title's PhyGetLinkState: no link, so it leaves the
// network adapter to the debugger.
DWORD STDCALL PhyGetLinkStateHook(BOOLEAN)
{
	return 0;
}

// 0x00005645: the title's PhyInitialize: does nothing.
NTSTATUS STDCALL PhyInitializeHook(BOOLEAN, PVOID)
{
	return STATUS_SUCCESS;
}

// ---- The title's threads ----

static volatile LONG g_trackThreads;    // 0x0001AF00
static PKTHREAD g_titleThreads[256];    // 0x0002DD60
static LONG g_frozen;                   // 0x0001AF04

// 0x00002B08: keeps the list of threads (off while the module starts its
// own). Quirk: the title's main thread (the one that ran the module) was
// never created, so it isn't in it and isn't frozen.
static VOID STDCALL ThreadNotify(PETHREAD thread, HANDLE, BOOLEAN create)
{
	if (!g_trackThreads)
		return;
	for (int i = 0; i < 256; i++)
	{
		if (create ? g_titleThreads[i] == nullptr : g_titleThreads[i] == (PKTHREAD)thread)
		{
			g_titleThreads[i] = create ? (PKTHREAD)thread : nullptr;
			return;
		}
	}
}

// 0x00002B9A
static void FreezeTitle()
{
	if (g_frozen)
		return;
	g_frozen = 1;
	for (int i = 0; i < 256; i++)
	{
		if (g_titleThreads[i] != nullptr)
			KeSuspendThread(g_titleThreads[i]);
	}
}

// 0x00002BEF
static void UnfreezeTitle()
{
	if (!g_frozen)
		return;
	for (int i = 0; i < 256; i++)
	{
		if (g_titleThreads[i] != nullptr)
			KeResumeThread(g_titleThreads[i]);
	}
	g_frozen = 0;
}

// ---- Breakpoints ----

struct Breakpoint
{
	DWORD used;
	DWORD enabled;
	DWORD hit;
	DWORD hitAddress;
	DWORD address;
	DWORD length;       // DR7's LEN: 0 a byte, 1 a word, 3 a dword
	DWORD type;         // DR7's R/W: 0 execution, 1 writes, 3 reads and writes
};

static Breakpoint g_breakpoints[4];     // 0x0002DCC0
static volatile LONG g_break;           // 0x0001AF08: a breakpoint was hit, for the session to show
static LONG g_inDebugRoutine;           // 0x0001AF0C
typedef BOOLEAN(STDCALL *DebugRoutine)(PVOID trapFrame, PVOID exceptionFrame, PEXCEPTION_RECORD record, PVOID context, BOOLEAN secondChance);
static DebugRoutine g_kernelDebugRoutine;   // 0x0002DD40

// The registers at the break.
static DWORD g_breakEax;    // 0x0002DD30
static DWORD g_breakEbx;    // 0x0002DD3C
static DWORD g_breakEcx;    // 0x0002DCA4
static DWORD g_breakEdx;    // 0x0002DD34
static DWORD g_breakEsi;    // 0x0002E164
static DWORD g_breakEdi;    // 0x0002DD38
static DWORD g_breakEbp;    // 0x0002E160

// 0x000055B0, 0x000055BD, 0x000055CA, 0x000055D7, 0x000055E4, 0x000055E8
static void SetDr0(DWORD v) { __asm__ volatile("mov %0, %%dr0" : : "r"(v)); }
static void SetDr1(DWORD v) { __asm__ volatile("mov %0, %%dr1" : : "r"(v)); }
static void SetDr2(DWORD v) { __asm__ volatile("mov %0, %%dr2" : : "r"(v)); }
static void SetDr3(DWORD v) { __asm__ volatile("mov %0, %%dr3" : : "r"(v)); }
static DWORD GetDr6() { DWORD v; __asm__ volatile("mov %%dr6, %0" : "=r"(v)); return v; }
static void SetDr7(DWORD v) { __asm__ volatile("mov %0, %%dr7" : : "r"(v)); }

// 0x00002C44: the debug registers from the table.
static void ApplyBreakpoints()
{
	SetDr0(0);
	SetDr1(0);
	SetDr2(0);
	SetDr3(0);
	DWORD dr7 = 0;
	for (int i = 0; i < 4; i++)
	{
		const Breakpoint &b = g_breakpoints[i];
		if (!b.used || b.enabled != 1)
			continue;
		// L and G, LE and GE, then R/W and LEN. (Fix: the original put
		// these in the next free place, not breakpoint i's, so a
		// breakpoint only worked if all the ones before it were on.)
		dr7 |= (3 << (2 * i)) | 0x300 | (b.type << (16 + 4 * i)) | (b.length << (18 + 4 * i));
		switch (i)
		{
		case 0: SetDr0(b.address); break;
		case 1: SetDr1(b.address); break;
		case 2: SetDr2(b.address); break;
		case 3: SetDr3(b.address); break;
		}
	}
	SetDr7(dr7);
	DbgPrint("DR7 : %08x\n", dr7);
}

// 0x00002DD9
static void SetBreakpoint(int i, DWORD address, DWORD length, DWORD type)
{
	g_breakpoints[i].address = address;
	g_breakpoints[i].length = length;
	g_breakpoints[i].type = type;
	g_breakpoints[i].used = 1;
	g_breakpoints[i].hit = 0;
	g_breakpoints[i].hitAddress = 0;
	g_breakpoints[i].enabled = 1;
	ApplyBreakpoints();
}

// 0x00002E50
static void ClearBreakpoint(int i)
{
	g_breakpoints[i].used = 0;
	ApplyBreakpoints();
}

// 0x00002E6A
static void EnableBreakpoint(int i)
{
	g_breakpoints[i].enabled = 1;
	ApplyBreakpoints();
}

// 0x00002E84
static void DisableBreakpoint(int i)
{
	g_breakpoints[i].enabled = 0;
	ApplyBreakpoints();
}

// 0x00002F40: the kernel's debug routine, called with every exception.
// Prints all but access violations; on a debug register's hit (a single
// step exception) notes which breakpoints were hit and the registers, and
// freezes the title. Everything else goes to the kernel's own.
// Quirk: the registers are read from the trap frame that the kernel's
// exception dispatch has on the stack right after the exception record
// (record + 0x54), not from the trap frame it is given.
static BOOLEAN STDCALL DebugRoutineHook(PVOID trapFrame, PVOID exceptionFrame, PEXCEPTION_RECORD record, PVOID context, BOOLEAN secondChance)
{
	if (g_inDebugRoutine)
		return g_kernelDebugRoutine(trapFrame, exceptionFrame, record, context, secondChance);
	const DWORD *r = (const DWORD *)record;
	if (record->ExceptionCode != STATUS_ACCESS_VIOLATION)
	{
		g_inDebugRoutine = 1;
		DbgPrint("\n%08x %08x %08x %08x %08x\n", trapFrame, exceptionFrame, record, context, (int)(CHAR)secondChance);
		DbgPrint("%08x %08x %08x %08x %08x\n", r[0], r[1], r[2], r[3], r[4]);
		g_inDebugRoutine = 0;
	}
	if (record->ExceptionCode != STATUS_SINGLE_STEP)
		return g_kernelDebugRoutine(trapFrame, exceptionFrame, record, context, secondChance);
	DWORD dr6 = GetDr6();
	for (int i = 0; i < 4; i++, dr6 >>= 1)
	{
		if ((dr6 & 1) == 1 && g_breakpoints[i].enabled)
		{
			g_breakpoints[i].hit = 1;
			g_break = 1;
			g_breakpoints[i].hitAddress = (DWORD)record->ExceptionAddress;
		}
		else
			g_breakpoints[i].hit = 0;
	}
	if (g_break)
	{
		g_breakEax = r[29];
		g_breakEbx = r[33];
		g_breakEcx = r[28];
		g_breakEdx = r[27];
		g_breakEsi = r[32];
		g_breakEdi = r[31];
		g_breakEbp = r[34];
	}
	FreezeTitle();
	return TRUE;
}

// ---- The telnet server ----

static SOCKET g_listener;               // 0x0002BF8C
static SOCKET g_client;                 // 0x0002D060
static SockAddrIn g_clientAddress;      // 0x0001B280
static SockAddrIn g_listenAddress;      // 0x0001B270
static char g_sendBuffer[0x200];        // 0x0001AF18
static char g_history[16][0x100];       // 0x0002C060: the last 16 command lines
static BYTE g_historyIndex;             // 0x0002C040
// The ends of a session. Quirk: the original never set these (see
// ReadChar for the one now set).
static LONG g_stopServer;               // 0x0001B11C
static LONG g_endSession;               // 0x0002C044
static LONG g_connectionLost;           // 0x0002BF80: and so no "Bye."

// The command line, split (0x0002BF84, 0x0002BF88 -> 0x0002D080; unused
// ones point at an empty string, 0x0001B120).
static int g_argc;
static const char *g_argv[256];
static const char g_noArgument[1] = "";

// 0x000048BF: sends text to the client.
static void Print(const char *format, ...)
{
	__builtin_va_list args;
	__builtin_va_start(args, format);
	EllVsnprintf(g_sendBuffer, sizeof(g_sendBuffer), format, args);
	__builtin_va_end(args);
	send(g_client, g_sendBuffer, (int)EllStrlen(g_sendBuffer), 0);
}

#define READ_ERROR      ((int)0x80000000)   // select failed
#define READ_EXCEPTION  ((int)0x80000001)
#define READ_NOTHING    ((int)0x80000002)
#define READ_ENDED      ((int)0x80000003)

// 0x00004909: a byte from the client, waiting up to the given seconds, or
// one of the READ_ values (all negative).
static int ReadChar(LONG seconds)
{
	TimeVal timeout = {seconds, 0};
	if (g_stopServer == 1 || g_endSession == 1 || g_connectionLost == 1)
		return READ_ENDED;
	FdSet read = {1, {g_client}};
	FdSet except = {1, {g_client}};
	if (select(0, &read, nullptr, &except, &timeout) == SOCKET_ERROR)
		return READ_ERROR;
	if (__WSAFDIsSet(g_client, &except))
		return READ_EXCEPTION;
	if (__WSAFDIsSet(g_client, &read))
	{
		BYTE c;
		int n = recv(g_client, (char *)&c, 1, 0);
		if (n == 1)
			return c;
		// (Fix: the original took a closed connection for no input, so
		// once the client had gone the session spun on the dead socket
		// forever and no one could connect again.)
		g_connectionLost = 1;
	}
	return READ_NOTHING;
}

// 0x0000511C: splits the command line in place: words separated by blanks
// and commas, or in double quotes.
static bool SplitLine(char *line)
{
	int state = 0;      // 0 between words, 1 in quotes, 2 in a word
	g_argc = 0;
	if (line == nullptr)
		return false;
	for (int i = 0; i < 256; i++)
		g_argv[i] = g_noArgument;
	for (char *p = line; *p != '\0'; p++)
	{
		char c = *p;
		if (state == 0)
		{
			if (c == ' ' || c == '\t' || c == ',')
				continue;
			if (c == '"' && p[1] != '\0')
			{
				g_argv[g_argc++] = p + 1;
				state = 1;
			}
			else
			{
				g_argv[g_argc++] = p;
				state = 2;
			}
		}
		else if (state == 1)
		{
			if (c == '"')
			{
				*p = '\0';
				state = 0;
			}
		}
		else if (c == ',' || c == ' ' || c == '\t')
		{
			*p = '\0';
			state = 0;
		}
	}
	return g_argc != 0;
}

static int BreakpointNumber()
{
	return EllStrToUl(g_argv[1], 16) & 3;
}

// 0x000041DB (FREEZE, FR)
static void CmdFreeze()
{
	FreezeTitle();
}

// 0x000041E5 (UFREEZE, UF)
static void CmdUnfreeze()
{
	UnfreezeTitle();
}

// 0x000041EF (BPX)
static void CmdBpx()
{
	if (g_argc != 3)
	{
		Print("Break Point On Execution\n\r");
		Print("BPX <0-3> <Adr>\n\r");
		return;
	}
	SetBreakpoint(BreakpointNumber(), EllStrToUl(g_argv[2], 16), 0, 0);
}

// The R/W type from the 4th word: W for writes, anything else reads and
// writes.
static DWORD AccessType()
{
	return EllStricmp(g_argv[3], "W") == 0 ? 1 : 3;
}

// 0x00004266 (BPMB). Quirk: its usage line says BPX.
static void CmdBpmb()
{
	if (g_argc != 4)
	{
		Print("Break Point On Memory Byte\n\r");
		Print("BPX <0-3> <Adr> [RW/W]\n\r");
		return;
	}
	SetBreakpoint(BreakpointNumber(), EllStrToUl(g_argv[2], 16), 0, AccessType());
}

// 0x00004308 (BPMW)
static void CmdBpmw()
{
	if (g_argc != 4)
	{
		Print("Break Point On Memory Word\n\r");
		Print("BPMW <0-3> <Adr> [RW/W]\n\r");
		return;
	}
	SetBreakpoint(BreakpointNumber(), EllStrToUl(g_argv[2], 16) & ~1, 1, AccessType());
}

// 0x000043AD (BPMD)
static void CmdBpmd()
{
	if (g_argc != 4)
	{
		Print("Break Point On Memory Dword\n\r");
		Print("BPMD <0-3> <Adr> [RW/W]\n\r");
		return;
	}
	SetBreakpoint(BreakpointNumber(), EllStrToUl(g_argv[2], 16) & ~3, 3, AccessType());
}

// 0x00004452 (BPL)
static void CmdBpl()
{
	Print("Nr : Adresse  Type       Status \n\r");
	for (int i = 0; i < 4; i++)
	{
		if (g_breakpoints[i].used != 1)
		{
			Print("%d  : Empty\n\r", i);
			continue;
		}
		Print("%d  : %08x ", i, g_breakpoints[i].address);
		switch (g_breakpoints[i].type)
		{
		case 0:
			Print("Execution  ");
			break;
		case 1:
			Print("Write      ");
			break;
		case 2:
			Print("!          ");     // I/O: not on the Xbox
			break;
		case 3:
			Print("Read Write ");
			break;
		}
		Print(g_breakpoints[i].enabled == 1 ? "Enabled\n\r" : "Disabled\n\r");
	}
}

// 0x00004562 (BPD)
static void CmdBpd()
{
	if (g_argc != 2)
	{
		Print("Break Point Disable\n\r");
		Print("BPD <0-3>\n\r");
		return;
	}
	DisableBreakpoint(BreakpointNumber());
}

// 0x000045B6 (BPE)
static void CmdBpe()
{
	if (g_argc != 2)
	{
		Print("Break Point Enable\n\r");
		Print("BPE <0-3>\n\r");
		return;
	}
	EnableBreakpoint(BreakpointNumber());
}

// 0x0000460A (BPC)
static void CmdBpc()
{
	if (g_argc != 2)
	{
		Print("Break Point Clear\n\r");
		Print("BPC <0-3>\n\r");
		return;
	}
	ClearBreakpoint(BreakpointNumber());
}

// 0x000041C3 (RESET). Quirk: 0 is HalHaltRoutine.
static void CmdReset()
{
	HalReturnToFirmware(HalHaltRoutine);
}

// 0x000041CF (SRESET)
static void CmdSoftReset()
{
	HalReturnToFirmware(HalQuickRebootRoutine);
}

// ---- The memory search ----

#pragma pack(push, 4)
// A slot's file (q:\memdump.nnn) starts with this, then 0xC00 bytes of
// zeros, then each block's dump.
struct SlotHeader
{
	DWORD used;
	DWORD value;
	float valueFloat;
	double valueDouble;
	DWORD regionCount;
};
#pragma pack(pop)

struct Slot
{
	SlotHeader header;
	Region regions[REGION_COUNT];   // the memory table when it was dumped
};

#define SLOT_COUNT 8
#define DUMP_RESERVED 0xC00

static DWORD g_slot;                    // 0x0001B118: the next slot
static Slot g_slots[SLOT_COUNT];        // 0x0001BEC0
static HANDLE g_slotFiles[SLOT_COUNT];  // 0x0002BFA0
static char g_dumpName[0x20];           // 0x0002BFC0
static SlotHeader g_dumpHeader;         // 0x0001B2A0
static BYTE g_dumpReserved[DUMP_RESERVED];  // 0x0001B2C0

// 0x000037C0 (NEWSEARCH)
static void CmdNewSearch()
{
	g_slot = 0;
	EllMemset(g_slots, 0, sizeof(g_slots));
}

// 0x00003CCD: dumps the title's memory into a slot and its file. A block
// that isn't all readable is cut to the 0x100-byte steps that are.
static void DumpGameState(DWORD slot, DWORD used, DWORD value, double valueDouble)
{
	Slot &s = g_slots[slot];
	DWORD count = 0;
	EllMemset(g_dumpReserved, 0, sizeof(g_dumpReserved));
	g_dumpHeader.used = used;
	g_dumpHeader.value = value;
	g_dumpHeader.valueFloat = (float)valueDouble;
	g_dumpHeader.valueDouble = valueDouble;
	DWORD offset = sizeof(SlotHeader) + DUMP_RESERVED;
	Print("...\n\r");
	EllMemcpy(s.regions, g_regions, sizeof(g_regions));
	for (int i = 0; i < REGION_COUNT; i++)
	{
		Region &r = s.regions[i];
		if (r.base == 0)
			continue;
		if (EllIsBadReadPtr((void *)r.base, g_regions[i].size))
		{
			for (DWORD size = 0x100; size < r.size; size += 0x100)
			{
				if (EllIsBadReadPtr((void *)r.base, size))
				{
					r.size = size - 0x100;
					break;
				}
			}
		}
		r.fileOffset = offset;
		offset += r.size;
		count++;
	}
	g_dumpHeader.regionCount = count;
	EllSnprintf(g_dumpName, sizeof(g_dumpName), "q:\\memdump.%03d", slot);
	EllMemcpy(&s.header, &g_dumpHeader, sizeof(SlotHeader));
	HANDLE file = EllFileOpen(g_dumpName, TRUE);
	if (file != nullptr)
	{
		DWORD at = 0;
		EllFileWrite(file, at, &g_dumpHeader, sizeof(SlotHeader));
		at += sizeof(SlotHeader);
		EllFileWrite(file, at, g_dumpReserved, sizeof(g_dumpReserved));
		at += sizeof(g_dumpReserved);
		for (int i = 0; i < REGION_COUNT; i++)
		{
			const Region &r = s.regions[i];
			if (r.size != 0 && r.base != 0)
			{
				EllFileWrite(file, at, (const void *)r.base, r.size);
				at += r.size;
			}
		}
		NtClose(file);
	}
	Print("...\n\r");
}

// 0x000037E3: with at least 3 slots, lists the addresses in the newest
// slot's blocks that held each slot's value when it was dumped (the newest
// from memory, the others from their files). A block with none is ruled
// out of the next searches.
// Quirk: it's byte by byte, so only the low byte of the values counts.
// Quirk: a slot's block count is taken as the number of table entries to
// look at, so once a block has been freed (a hole in the table) the last
// blocks are left out.
static void CompareGameStates()
{
	int used = 0;
	for (int i = 0; i < SLOT_COUNT; i++)
	{
		if (!g_slots[i].header.used)
			continue;
		Print("Slot %d Val %d\n\r", i, g_slots[i].header.value);
		EllSnprintf(g_dumpName, sizeof(g_dumpName), "q:\\memdump.%03d", i);
		g_slotFiles[i] = EllFileOpen(g_dumpName, FALSE);
		used++;
	}
	if (used <= 2)
		Print("--\n\r");
	else
	{
		Print("**\n\r");
		DWORD newest = (g_slot - 1) & 7, previous = (newest - 1) & 7;
		const Slot &last = g_slots[newest];
		for (DWORD j = 0; j < last.header.regionCount; j++)
		{
			DWORD base = last.regions[j].base;
			if (base == 0 || g_slots[previous].regions[j].excluded)
				continue;
			bool found = false;
			DWORD end = last.regions[j].size + base;
			Print("Check %08x:%08x\n\r", base, end);
			for (const BYTE *p = (const BYTE *)base; (DWORD)p < end; p++)
			{
				if (*p != (BYTE)last.header.value)
					continue;
				bool match = true;
				for (int i = 0; i < SLOT_COUNT && match; i++)
				{
					const Slot &s = g_slots[i];
					if (!s.header.used)
						continue;
					BYTE old = 0;
					bool read = false;
					for (DWORD m = 0; m < s.header.regionCount; m++)
					{
						const Region &r = s.regions[m];
						if (r.base <= (DWORD)p && r.base + r.size > (DWORD)p)
						{
							if (g_slotFiles[i] != nullptr)
							{
								EllFileRead(g_slotFiles[i], (DWORD)p + r.fileOffset - r.base, &old, 1);
								read = true;
								break;
							}
						}
					}
					if (!read || old != (BYTE)s.header.value)
						match = false;
				}
				if (match)
				{
					Print("%08x\n\r", p);
					found = true;
				}
			}
			if (!found)
			{
				for (int i = 0; i < SLOT_COUNT; i++)
					g_slots[i].regions[j].excluded = 1;
			}
		}
	}
	for (int i = 0; i < SLOT_COUNT; i++)
	{
		if (g_slotFiles[i] != nullptr)
			NtClose(g_slotFiles[i]);
		g_slotFiles[i] = nullptr;
	}
}

// 0x00003BF4 (VALUE n): freezes the title (if it isn't) while it dumps
// and searches.
static void CmdValue()
{
	if (g_argc != 2)
	{
		Print("Find Value\n\r");
		Print("Value < Value / + / - >\n\r");
		return;
	}
	bool froze = false;
	if (!g_frozen)
	{
		FreezeTitle();
		froze = true;
	}
	DWORD value = EllStrToUl(g_argv[1], 10);
	double valueDouble = EllAtof(g_argv[1]);
	Print("Store Game State in slot %d\n\r", g_slot);
	DumpGameState(g_slot, 1, value, valueDouble);
	Print("Done.\n\r");
	g_slot = (g_slot + 1) & 7;
	CompareGameStates();
	if (froze)
		UnfreezeTitle();
}

// 0x00003FC1 (TEST): the memory table, with where a block stops being
// readable and each readable block's byte sum.
// Quirk: it starts by asking whether address 0 is valid, and ignores the
// answer.
static void CmdTest()
{
	MmIsAddressValid(nullptr);
	Print("...\n\r");
	for (unsigned i = 0; i < REGION_COUNT; i++)
	{
		const Region &r = g_regions[i];
		if (r.base == 0)
			continue;
		DWORD sum = 0;
		Print("%04x %08x-%08x\n\r", i, r.base, r.size);
		if (EllIsBadReadPtr((void *)r.base, r.size))
		{
			for (DWORD size = 0x100; size < r.size; size += 0x1000)
			{
				if (EllIsBadReadPtr((void *)r.base, size))
				{
					Print("%08x\n\r", size);
					break;
				}
			}
		}
		if (EllIsBadReadPtr((void *)r.base, r.size))
			Print("%04x %08x-%08x : %08x - BAD \n\r", i, r.base, r.size, 0);
		else
		{
			for (DWORD k = 0; k < r.size; k++)
				sum += ((const BYTE *)r.base)[k];
			Print("%04x %08x-%08x : %08x\n\r", i, r.base, r.size, sum);
		}
	}
	Print("...\n\r");
}

// 0x0000532D (DB adr len): a hex dump, 16 bytes a line.
static void CmdDb()
{
	if (g_argc != 3)
	{
		Print("Usage : DB <Addresse> <Len>\n\r");
		return;
	}
	DWORD address = EllStrToUl(g_argv[1], 16);
	DWORD length = EllStrToUl(g_argv[2], 16);
	if (length + address < address)
		length = 0xFFFFFFFF - address;
	for (DWORD i = 0; i < length; i += 16)
	{
		const BYTE *p = (const BYTE *)(address + i);
		// (Fix: the original read any address; a page that isn't there
		// faulted in the debugger's thread, a bug check.)
		if (EllIsBadReadPtr(p, 16))
			break;
		char line[132];
		int n = EllSnprintf(line, sizeof(line), "%08x : ", address + i);
		for (int j = 0; j < 16; j++)
			n += EllSnprintf(line + n, sizeof(line) - n, "%02x ", p[j]);
		n += EllSnprintf(line + n, sizeof(line) - n, " | ");
		for (int j = 0; j < 16; j++)
		{
			if ((p[j] & 0x7F) <= 0x1F)
				n += EllSnprintf(line + n, sizeof(line) - n, ".");
			else
				n += EllSnprintf(line + n, sizeof(line) - n, "%c", p[j] & 0x7F);
		}
		Print("%hs\n\r", line);
	}
}

// 0x000052C2 (POKE adr byte), with write protection off.
static void CmdPoke()
{
	if (g_argc != 3)
	{
		Print("Usage : poke <Addresse> <data>\n\r");
		return;
	}
	BYTE *address = (BYTE *)EllStrToUl(g_argv[1], 16);
	BYTE value = (BYTE)EllStrToUl(g_argv[2], 16);
	// (Fix: as for DB.)
	if (!MmIsAddressValid(address))
		return;
	DWORD cr0;
	__asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
	__asm__ volatile("mov %0, %%cr0" : : "r"(cr0 & 0xFFFEFFFF));
	*address = value;
	__asm__ volatile("mov %0, %%cr0" : : "r"(cr0));
}

// 0x00000458: the commands.
static const struct
{
	const char *name;
	void (*run)();
} g_commands[] = {
	{"FREEZE", CmdFreeze},
	{"UFREEZE", CmdUnfreeze},
	{"FR", CmdFreeze},
	{"UF", CmdUnfreeze},
	{"BPX", CmdBpx},
	{"BPMB", CmdBpmb},
	{"BPMW", CmdBpmw},
	{"BPMD", CmdBpmd},
	{"BPC", CmdBpc},
	{"BPD", CmdBpd},
	{"BPE", CmdBpe},
	{"BPL", CmdBpl},
	{"RESET", CmdReset},
	{"SRESET", CmdSoftReset},
	{"TEST", CmdTest},
	{"VALUE", CmdValue},
	{"DB", CmdDb},
	{"POKE", CmdPoke},
	{"NEWSEARCH", CmdNewSearch},
};

// 0x00005528: runs a command line.
static void RunCommand(char *line)
{
	if (!SplitLine(line))
		return;
	for (unsigned i = 0; i < sizeof(g_commands) / sizeof(g_commands[0]); i++)
	{
		if (EllStricmp(g_commands[i].name, g_argv[0]) == 0)
		{
			g_commands[i].run();
			return;
		}
	}
	Print("Unknown Command \"%s\"\r\n", g_argv[0]);
}

#define LINE_MAX 0xFF   // what a history entry holds

// 0x00004B12: a session: a line editor (backspace, up and down for the
// history) that runs each line, and shows a breakpoint's hit as it
// happens. The prompt is a dot.
// Quirk: after a backspace the rubbed out characters are still in the line
// shown after a break or a history step (until the next character).
static void Session()
{
	char line[0x204];
	int length = 0;
	Print("\xFF\xFB\x01");      // telnet: IAC WILL ECHO
	Print("\xFF\xFB\x03");      // IAC WILL SUPPRESS-GO-AHEAD
	Print("RemoteX Debugger V1.1\n\r");
	line[0] = '\0';
	Print(".");
	while (g_stopServer != 1 && g_endSession != 1 && g_connectionLost != 1)
	{
		if (g_break == 1)
		{
			g_break = 0;
			Print("Break\n\r");
			for (int i = 0; i < 4; i++)
			{
				if (g_breakpoints[i].hit == 1)
					Print("BP %d @ %08x\n\r", i, g_breakpoints[i].hitAddress);
			}
			Print("EAX : %08x\n\r", g_breakEax);
			Print("EBX : %08x\n\r", g_breakEbx);
			Print("ECX : %08x\n\r", g_breakEcx);
			Print("EDX : %08x\n\r", g_breakEdx);
			Print("ESI : %08x\n\r", g_breakEsi);
			Print("EDI : %08x\n\r", g_breakEdi);
			Print("EBP : %08x\n\r", g_breakEbp);
			Print("\r\x1B[K.%s", line);
		}
		int c = ReadChar(1);
		if (c <= 0)
			continue;
		switch (c)
		{
		case '\b':
			if (length != 0)
			{
				length--;
				Print("\b \b");
			}
			break;
		case '\n':
			break;
		case '\r':
			if (length != 0)
			{
				line[length] = '\0';
				EllStrcpy(g_history[g_historyIndex], line);
				g_historyIndex = (g_historyIndex + 1) & 15;
				Print("\r\x1B[K.%s\n\r", line);
				length = 0;
				RunCommand(line);
				line[0] = '\0';
				Print(".");
			}
			break;
		case 0x1B:      // escape sequences: F1, up, down
			c = ReadChar(0);
			if (c == 'O')
			{
				if (ReadChar(0) == 'P')
					Print("f1");
			}
			else if (c == '[')
			{
				c = ReadChar(0);
				if (c == 'A' || c == 'B')
				{
					for (int i = 0; i < 16; i++)
					{
						g_historyIndex = (g_historyIndex + (c == 'A' ? -1 : 1)) & 15;
						if (g_history[g_historyIndex][0] != '\0')
						{
							EllStrcpy(line, g_history[g_historyIndex]);
							length = (int)EllStrlen(line);
							Print("\r\x1B[K.%s", line);
							break;
						}
					}
				}
			}
			break;
		case 0xFF:      // telnet: IAC and two more
			ReadChar(0);
			ReadChar(0);
			break;
		default:
			// (Fix: the original took any number of characters, over its
			// stack and, as a command, over the history.)
			if (length >= LINE_MAX)
				break;
			line[length++] = (char)c;
			line[length] = '\0';
			Print("%c", c);
			break;
		}
	}
}

// 0x000046C1: the server: one session at a time on port 23.
static void Serve()
{
	int addressLength = sizeof(SockAddrIn);
	TimeVal timeout = {1, 0};
	g_historyIndex = 0;
	EllMemset(g_history, 0, sizeof(g_history));
	g_listener = socket(2, 1, 6);       // AF_INET, SOCK_STREAM, IPPROTO_TCP
	EllMemset(&g_listenAddress, 0, sizeof(g_listenAddress));
	g_listenAddress.family = 2;
	g_listenAddress.port = htons(23);
	g_listenAddress.address = htonl(0);     // INADDR_ANY
	bind(g_listener, &g_listenAddress, sizeof(g_listenAddress));
	listen(g_listener, 10);
	for (;;)
	{
		for (;;)
		{
			FdSet read;
			int n;
			do
			{
				read.count = 1;
				read.sockets[0] = g_listener;
				n = select(0, &read, nullptr, nullptr, &timeout);
			} while (n == SOCKET_ERROR);
			if (__WSAFDIsSet(g_listener, &read))
			{
				g_client = accept(g_listener, &g_clientAddress, &addressLength);
				if (g_client != INVALID_SOCKET)
					break;
			}
		}
		g_endSession = 0;
		g_connectionLost = 0;
		Session();
		if (!g_connectionLost)
		{
			Print("Bye.\r\n");
			EllSleep(200);
		}
		closesocket(g_client);
	}
}

// 0x0000465E
static VOID STDCALL ServerThread(PVOID)
{
	EllMemset(g_slotFiles, 0, sizeof(g_slotFiles));
	EllMemset(g_slots, 0, sizeof(g_slots));
	Serve();
}

// 0x00004694: the server's thread (not one of the title's).
static void StartServer()
{
	g_trackThreads = 0;
	EllCreateThread(ServerThread, nullptr, FALSE);
	g_trackThreads = 1;
}

// 0x00002E9E: waits for a network link, starts XNet (allowing a PC to
// talk to it) and Winsock, and waits for an address.
// Quirk: both waits spin, flat out.
static void StartNetwork()
{
	XNetStartupParams params;
	EllMemset(&params, 0, sizeof(params));
	params.cfgSizeOfStruct = sizeof(params);
	params.cfgFlags = XNET_STARTUP_BYPASS_SECURITY;
	params.cfgSockMaxSockets = 8;
	// (The XDK's XNetGetEthernetLinkStatus, which the original had, gives 0
	// unless the link is up; RXDK's gives the PHY's state as it is.)
	while (!(XNetGetEthernetLinkStatus() & XNET_ETHERNET_LINK_ACTIVE))
		;
	DbgPrint("XNetStartup\n");
	XNetStartup(&params);
	DbgPrint("WSAStartup");
	BYTE wsaData[400];
	WSAStartup(0x0202, wsaData);
	DbgPrint("WSAStartup");
	XnAddr address;
	while (XNetGetTitleXnAddr(&address) == XNET_GET_XNADDR_PENDING)
		;
}

#define INFINITE 0xFFFFFFFF

// 0x000030F0. Quirk: says it's starting twice.
static VOID STDCALL DebugThread(PVOID)
{
	DbgPrint("Debug_Thread Start\n");
	StartNetwork();
	DbgPrint("Debug_Thread Start\n");
	StartServer();
	for (;;)
		EllSleep(INFINITE);
}

// 0x00003124: after the normal set-up (BeforeXbe), before the trainer.
void BeforeXbeDebug()
{
	static OBJECT_STRING drive = RTL_CONSTANT_STRING("\\??\\Q:");                                     // 0x0000024C
	static OBJECT_STRING folder = RTL_CONSTANT_STRING("\\Device\\Harddisk0\\Partition1\\tdata\\evox");  // 0x0000027C
	IoCreateSymbolicLink(&drive, &folder);
	// The memory table starts with the title's sections.
	EllMemset(g_regions, 0, sizeof(g_regions));
	BYTE *section = XBE_SECTIONS;
	for (DWORD i = 0; i < XBE_SECTION_COUNT; i++, section += 0x38)
	{
		g_regions[i].base = *(DWORD *)(section + 4);
		g_regions[i].size = *(DWORD *)(section + 8);
	}
	for (int i = 0; i < 4; i++)
		EllMemset(&g_breakpoints[i], 0, sizeof(Breakpoint));
	ApplyBreakpoints();
	// Quirk: the kernel's debug routine (KiDebugRoutine) is found 0x40
	// bytes after KeTickCount, where the kernels EvoX knew have it. (Fix:
	// the original wrote its hook there on any kernel; here only if what's
	// there points into the kernel's code, so on others breakpoints just
	// aren't reported, rather than a kernel variable being overwritten.)
	DebugRoutine *kernelDebugRoutine = (DebugRoutine *)((BYTE *)&KeTickCount + 0x40);
	ULONG kernel = 0x80010000, routine = (ULONG)*kernelDebugRoutine;
	ULONG kernelSize = *(DWORD *)(kernel + *(DWORD *)(kernel + 0x3C) + 0x50);    // its SizeOfImage
	if (routine > kernel && routine < kernel + kernelSize)
	{
		g_kernelDebugRoutine = *kernelDebugRoutine;
		*kernelDebugRoutine = DebugRoutineHook;
	}
	PsSetCreateThreadNotifyRoutine(ThreadNotify);
	DbgPrint("BeforeXBE_Debug :-)\n");
	g_trackThreads = 0;
	EllCreateThread(DebugThread, nullptr, FALSE);
	g_trackThreads = 1;
	DbgPrint("BeforeXBE_Debug :-)\n");
}

// 0x000032B6: after AfterXbe.
void AfterXbeDebug()
{
	DbgPrint("AfterXBE_Debug ;-)\n");
	DbgPrint("AfterXBE_Debug ;-)\n");
}

}
