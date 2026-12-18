// The RXDK build's stand-ins for MSVC 7.1 CRT and XDK 5455 behaviour EvoX
// relies on.
#ifdef EVOX_RXDK
#define _GNU_SOURCE 1           // fopencookie
#include <xtl.h>
#include <winsockx.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// MSVC 7.1's operator new returns NULL when memory runs out, and code written
// for it checks for NULL instead of catching std::bad_alloc; libc++'s throws.
// These replace the whole set RXDK's libcpp defines in one object
// (operator_new_delete.cpp, Itanium and MSVC-mangled names alike), so that
// object is never pulled in beside them. Built with -fcheck-new, so the
// compiler keeps the NULL checks after a new-expression.
void *operator new(size_t size)
{
	return malloc(size != 0 ? size : 1);
}
void *operator new[](size_t size)
{
	return malloc(size != 0 ? size : 1);
}
void operator delete(void *p) noexcept
{
	free(p);
}
void operator delete[](void *p) noexcept
{
	free(p);
}
void operator delete(void *p, size_t) noexcept
{
	free(p);
}
void operator delete[](void *p, size_t) noexcept
{
	free(p);
}
extern "C++" {
void *EvoxMsvcNew(size_t size) asm("??2@YAPAXI@Z");
void *EvoxMsvcNew(size_t size)
{
	return malloc(size != 0 ? size : 1);
}
void *EvoxMsvcNewNothrow(size_t size, const void *) asm("??2@YAPAXIABUnothrow_t@std@@@Z");
void *EvoxMsvcNewNothrow(size_t size, const void *)
{
	return malloc(size != 0 ? size : 1);
}
void *EvoxMsvcNewArray(size_t size) asm("??_U@YAPAXI@Z");
void *EvoxMsvcNewArray(size_t size)
{
	return malloc(size != 0 ? size : 1);
}
void EvoxMsvcDelete(void *p) noexcept asm("??3@YAXPAX@Z");
void EvoxMsvcDelete(void *p) noexcept
{
	free(p);
}
void EvoxMsvcDeleteArray(void *p) noexcept asm("??_V@YAXPAX@Z");
void EvoxMsvcDeleteArray(void *p) noexcept
{
	free(p);
}
}

// XNet and Winsock before XNetStartup. XDK 5455's entry points (in
// evoxdash.xbe, e.g. socket 0x00068802 -> 0x00068656) check that XNet is
// started (g_pXn) and WSAStartup was called, and otherwise set
// WSANOTINITIALISED and fail; XNetGetTitleXnAddr (0x000687F7) says
// XNET_GET_XNADDR_NONE. RXDK's go straight to g_pXn's members, which check
// only the WSAStartup count, through the NULL pointer: with [Network]
// SkipIfNoLink and no cable the box went down before the first frame (the
// info screen's MAC address, then the telnet server's socket). EvoX's calls
// come here (src/common/Platform.h); once XNet is up they go straight on.
extern "C" {
extern void *const g_rxdkXn asm("?g_pXn@@3PAVCXn@@A");

static bool XNetDown()
{
	if (g_rxdkXn != NULL)
		return false;
	WSASetLastError(WSANOTINITIALISED);
	return true;
}

#define EVOX_XNET_GUARD(type, evox, name, failed, params, args) \
	type WSAAPI evox params                     \
	{                                                     \
		if (XNetDown())                                   \
			return failed;                                \
		return name args;                                 \
	}
EVOX_XNET_GUARD(SOCKET, EvoxSocket, socket, INVALID_SOCKET, (int af, int type, int protocol), (af, type, protocol))
EVOX_XNET_GUARD(SOCKET, EvoxAccept, accept, INVALID_SOCKET, (SOCKET s, struct sockaddr *addr, int *addrlen), (s, addr, addrlen))
EVOX_XNET_GUARD(int, EvoxBind, bind, SOCKET_ERROR, (SOCKET s, const struct sockaddr *name, int namelen), (s, name, namelen))
EVOX_XNET_GUARD(int, EvoxConnect, connect, SOCKET_ERROR, (SOCKET s, const struct sockaddr *name, int namelen), (s, name, namelen))
EVOX_XNET_GUARD(int, EvoxListen, listen, SOCKET_ERROR, (SOCKET s, int backlog), (s, backlog))
EVOX_XNET_GUARD(int, EvoxClosesocket, closesocket, SOCKET_ERROR, (SOCKET s), (s))
EVOX_XNET_GUARD(int, EvoxShutdown, shutdown, SOCKET_ERROR, (SOCKET s, int how), (s, how))
EVOX_XNET_GUARD(int, EvoxRecv, recv, SOCKET_ERROR, (SOCKET s, char *buf, int len, int flags), (s, buf, len, flags))
EVOX_XNET_GUARD(int, EvoxRecvfrom, recvfrom, SOCKET_ERROR,
	(SOCKET s, char *buf, int len, int flags, struct sockaddr *from, int *fromlen), (s, buf, len, flags, from, fromlen))
EVOX_XNET_GUARD(int, EvoxSend, send, SOCKET_ERROR, (SOCKET s, const char *buf, int len, int flags), (s, buf, len, flags))
EVOX_XNET_GUARD(int, EvoxSendto, sendto, SOCKET_ERROR,
	(SOCKET s, const char *buf, int len, int flags, const struct sockaddr *to, int tolen), (s, buf, len, flags, to, tolen))
EVOX_XNET_GUARD(int, EvoxSelect, select, SOCKET_ERROR,
	(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds, const struct timeval *timeout),
	(nfds, readfds, writefds, exceptfds, timeout))
EVOX_XNET_GUARD(int, EvoxSetsockopt, setsockopt, SOCKET_ERROR,
	(SOCKET s, int level, int optname, const char *optval, int optlen), (s, level, optname, optval, optlen))
EVOX_XNET_GUARD(int, EvoxGetpeername, getpeername, SOCKET_ERROR, (SOCKET s, struct sockaddr *name, int *namelen), (s, name, namelen))
EVOX_XNET_GUARD(int, EvoxWSACleanup, WSACleanup, SOCKET_ERROR, (void), ())
EVOX_XNET_GUARD(INT, EvoxXNetCleanup, XNetCleanup, WSANOTINITIALISED, (void), ())
EVOX_XNET_GUARD(INT, EvoxXNetRandom, XNetRandom, WSANOTINITIALISED, (BYTE *pb, UINT cb), (pb, cb))
EVOX_XNET_GUARD(INT, EvoxXNetDnsLookup, XNetDnsLookup, WSANOTINITIALISED, (const char *pszHost, WSAEVENT hEvent, XNDNS **ppxndns),
	(pszHost, hEvent, ppxndns))
EVOX_XNET_GUARD(INT, EvoxXNetDnsRelease, XNetDnsRelease, WSANOTINITIALISED, (XNDNS *pxndns), (pxndns))

DWORD WSAAPI EvoxXNetGetTitleXnAddr(XNADDR *address)
{
	if (g_rxdkXn == NULL)
	{
		// (Fix: the XDK left the address as it was, so the info screen showed
		// the stack's bytes for a MAC address; zeros instead.)
		memset(address, 0, sizeof(*address));
		return XNET_GET_XNADDR_NONE;
	}
	return XNetGetTitleXnAddr(address);
}

// XDK 5455's XNetGetEthernetLinkStatus (0x0002C91E) returns 0 unless
// PhyGetLinkState says XNET_ETHERNET_LINK_ACTIVE, and the whole state when it
// does; RXDK's returns PhyGetLinkState's value as it is, so speed and duplex
// bits with the link down count as a link. EvoX tests the result against 0
// ([Network] SkipIfNoLink, [Clock] JumpIfNoLink, SNTP, the info screen).
DWORD WSAAPI EvoxXNetGetEthernetLinkStatus(void)
{
	DWORD status = XNetGetEthernetLinkStatus();
	return (status & XNET_ETHERNET_LINK_ACTIVE) != 0 ? status : 0;
}

// The network settings in the config area (src/net/XNet.h). XDK 5455's
// XNetSaveConfigParams (0x00068DBD) puts 'XBV2' at +0x3C and 'XBCP' at +0x1E8
// and signs +0x3C..+0x1EC with an HMAC (XboxHDKey; the data, then 'XBV2') kept
// at +0x28; XNetLoadConfigParams (0x00068E53) checks that HMAC and, when it's
// wrong, clears +0x3C..+0x1EC and the V1 address (+0x14), puts the signatures
// back and saves. XDK titles and the MS dashboard do the same. RXDK's read
// and write the sector with no HMAC, so what EvoX saved was thrown away (and
// reset) by the next XDK title to load it. The sector I/O is still RXDK's
// (same sector layout as the XDK's).
int WSAAPI XNetLoadConfigParams(void *params);         // RXDK libxnet, not in its headers
int WSAAPI XNetSaveConfigParams(const void *params);

#define EVOX_NET_CONFIG_SIZE 0x1EC
#define EVOX_NET_CONFIG_V2 0x58425632   // 'XBV2'
#define EVOX_NET_CONFIG_CP 0x58424350   // 'XBCP'

static void SignNetConfig(BYTE *config, BYTE *digest)
{
	DWORD v2 = EVOX_NET_CONFIG_V2;
	XcHMAC(XboxHDKey, 16, config + 0x3C, EVOX_NET_CONFIG_SIZE - 0x3C, (PUCHAR)&v2, 4, digest);
}

int WSAAPI EvoxXNetSaveConfigParams(const void *params)
{
	BYTE config[EVOX_NET_CONFIG_SIZE];
	memcpy(config, params, sizeof(config));
	*(DWORD *)(config + 0x3C) = EVOX_NET_CONFIG_V2;
	*(DWORD *)(config + 0x1E8) = EVOX_NET_CONFIG_CP;
	SignNetConfig(config, config + 0x28);
	return XNetSaveConfigParams(config);
}

int WSAAPI EvoxXNetLoadConfigParams(void *params)
{
	// As in the XDK, a sector that doesn't read leaves the caller's bytes to the
	// HMAC check (which then fails).
	XNetLoadConfigParams(params);
	BYTE *config = (BYTE *)params;
	BYTE digest[20];
	SignNetConfig(config, digest);
	if (memcmp(digest, config + 0x28, sizeof(digest)) != 0)
	{
		memset(config + 0x3C, 0, EVOX_NET_CONFIG_SIZE - 0x3C);
		*(DWORD *)(config + 0x14) = 0;
		*(DWORD *)(config + 0x3C) = EVOX_NET_CONFIG_V2;
		*(DWORD *)(config + 0x1E8) = EVOX_NET_CONFIG_CP;
		EvoxXNetSaveConfigParams(config);
	}
	return 1;
}

// XDK 5455's QueryPerformanceFrequency (0x0002993A) says 733,333,333 (the
// CPU's 733.33 MHz); RXDK's says 734,767,901. The frame timer and the frame
// rate shown are worked out from it.
BOOL WINAPI EvoxQueryPerformanceFrequency(LARGE_INTEGER *frequency)
{
	frequency->QuadPart = 733333333;
	return TRUE;
}

// Memory units. XDK 5455's XMountMURootA (0x000761D2) and XUnmountMU
// (0x0007633E) put the unit in port P, slot S on drive 'H' + 2 * P + S (H: to
// O:); RXDK's (a later XDK's) use 'F' + 2 * P + S, so the first controller's
// units ran into EvoX's F: and G: partitions (the link failed and the unit
// didn't show) or took their letters. These do what XDK 5455's did, over
// RXDK's MU driver. Left out: unmounting an alternate title mounted on the
// unit first, as EvoX never mounts one.
extern RTL_CRITICAL_SECTION XapiMountMUCriticalSection;   // RXDK libxapi (mountmu.c)
static DWORD g_evoxMountedMUs;   // bit (letter - 'H'), as XDK 5455's g_XapiMountedMUs

#define EVOX_FILE_OPEN 1
#define EVOX_FILE_OPEN_IF 3
#define EVOX_FSCTL_DISMOUNT_VOLUME 0x00090020

static void MuLinkName(char letter, char *link, ANSI_STRING *name)
{
	// "\??\H:"
	link[0] = '\\';
	link[1] = '?';
	link[2] = '?';
	link[3] = '\\';
	link[4] = letter;
	link[5] = ':';
	link[6] = 0;
	RtlInitAnsiString(name, link);
}

DWORD WINAPI EvoxXMountMURootA(DWORD dwPort, DWORD dwSlot, PCHAR pchDrive)
{
	if (pchDrive != NULL)
		*pchDrive = 0;
	RtlEnterCriticalSection(&XapiMountMUCriticalSection);
	char letter = (char)('H' + dwPort * 2 + dwSlot);
	DWORD bit = 1u << (letter - 'H');
	if (g_evoxMountedMUs & bit)
	{
		if (pchDrive != NULL)
			*pchDrive = letter;
		RtlLeaveCriticalSection(&XapiMountMUCriticalSection);
		return ERROR_ALREADY_ASSIGNED;
	}

	char deviceBuffer[0x68];
	OBJECT_STRING device;
	device.Length = 0;
	device.MaximumLength = 0x3E;
	device.Buffer = deviceBuffer;
	NTSTATUS status = MU_CreateDeviceObject(dwPort, dwSlot, &device);
	if (NT_SUCCESS(status))
	{
		// Opening the device's root mounts the volume.
		deviceBuffer[device.Length++] = '\\';
		deviceBuffer[device.Length] = 0;
		device.MaximumLength++;
		OBJECT_ATTRIBUTES attributes;
		attributes.RootDirectory = NULL;
		attributes.ObjectName = &device;
		attributes.Attributes = OBJ_CASE_INSENSITIVE;
		IO_STATUS_BLOCK io;
		HANDLE root;
		status = NtCreateFile(&root, SYNCHRONIZE | FILE_READ_DATA, &attributes, &io, NULL, FILE_ATTRIBUTE_NORMAL,
			FILE_SHARE_READ | FILE_SHARE_WRITE, EVOX_FILE_OPEN_IF, 0x4021);
		deviceBuffer[--device.Length] = 0;
		if (NT_SUCCESS(status))
		{
			NtClose(root);
			char link[8];
			ANSI_STRING linkName;
			MuLinkName(letter, link, &linkName);
			status = IoCreateSymbolicLink(&linkName, &device);
			if (NT_SUCCESS(status))
			{
				if (pchDrive != NULL)
					*pchDrive = letter;
				g_evoxMountedMUs |= bit;
			}
		}
		if (!NT_SUCCESS(status))
		{
			IoDismountVolumeByName(&device);
			MU_CloseDeviceObject(dwPort, dwSlot);
		}
	}
	RtlLeaveCriticalSection(&XapiMountMUCriticalSection);
	return RtlNtStatusToDosError(status);
}

DWORD WINAPI EvoxXUnmountMU(DWORD dwPort, DWORD dwSlot)
{
	char letter = (char)('H' + dwPort * 2 + dwSlot);
	DWORD bit = 1u << (letter - 'H');
	RtlEnterCriticalSection(&XapiMountMUCriticalSection);
	if (!(g_evoxMountedMUs & bit))
	{
		RtlLeaveCriticalSection(&XapiMountMUCriticalSection);
		return ERROR_INVALID_DRIVE;
	}
	char link[8];
	ANSI_STRING linkName;
	MuLinkName(letter, link, &linkName);
	OBJECT_ATTRIBUTES attributes;
	attributes.RootDirectory = NULL;
	attributes.ObjectName = &linkName;
	attributes.Attributes = OBJ_CASE_INSENSITIVE;
	IO_STATUS_BLOCK io;
	HANDLE volume;
	NTSTATUS status = NtCreateFile(&volume, SYNCHRONIZE, &attributes, &io, NULL, FILE_ATTRIBUTE_NORMAL, 0,
		EVOX_FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT);
	if (NT_SUCCESS(status))
	{
		status = NtFsControlFile(volume, NULL, NULL, NULL, &io, EVOX_FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0);
		NtClose(volume);
		if (NT_SUCCESS(status))
		{
			status = IoDeleteSymbolicLink(&linkName);
			MU_CloseDeviceObject(dwPort, dwSlot);
			g_evoxMountedMUs &= ~bit;
		}
	}
	RtlLeaveCriticalSection(&XapiMountMUCriticalSection);
	return RtlNtStatusToDosError(status);
}
}
// fopen. The original's (0x0002CD56, MSVC's, through _sopen at 0x00033E03)
// opens with XAPI's CreateFile, which takes "X:\..." and other DOS device
// names ("CDROM0:\default.xbe"). RXDK's (picolibc) knows only "X:" drives:
// anything else is taken as relative to the current drive, so the DVD
// check's "CDROM0:\default.xbe" didn't open (an EvoX disc showed as
// "Game"), nor did such paths in the ini or scripts. Those go through
// CreateFileA here, in a FILE from fopencookie, so they open (or don't) as
// in the original: a path starting with '\' goes there too, and XAPI's
// CreateFile turns it down as the original's did (tools/script_difftest.py).
//
// Text mode too: MSVC's "wt"/"at" wrote each '\n' as "\r\n"; picolibc has
// no text mode. A file opened for writing with 't' goes the same way here,
// with the write turning '\n' into "\r\n" (the script log, the flash log and
// the like came out with bare LFs). Reading with 't' stays picolibc's: the
// callers take "\r\n" and '\n' alike.
extern "C" {
struct XapiFile
{
	HANDLE handle;
	bool text;                  // '\n' written as "\r\n"
};

static ssize_t XapiFileRead(void *cookie, char *buffer, size_t size)
{
	DWORD done = 0;
	if (!ReadFile(((XapiFile *)cookie)->handle, buffer, (DWORD)size, &done, NULL))
		return -1;
	return (ssize_t)done;
}

static bool WriteAll(HANDLE handle, const char *data, DWORD size)
{
	while (size != 0)
	{
		DWORD done = 0;
		if (!WriteFile(handle, data, size, &done, NULL) || done == 0)
			return false;
		data += done;
		size -= done;
	}
	return true;
}

static ssize_t XapiFileWrite(void *cookie, const char *buffer, size_t size)
{
	XapiFile *file = (XapiFile *)cookie;
	if (!file->text)
		return WriteAll(file->handle, buffer, (DWORD)size) ? (ssize_t)size : -1;
	size_t start = 0;
	for (size_t i = 0; i < size; i++)
	{
		if (buffer[i] != '\n')
			continue;
		if (!WriteAll(file->handle, buffer + start, (DWORD)(i - start)) || !WriteAll(file->handle, "\r\n", 2))
			return -1;
		start = i + 1;
	}
	if (!WriteAll(file->handle, buffer + start, (DWORD)(size - start)))
		return -1;
	return (ssize_t)size;
}

static int XapiFileSeek(void *cookie, off_t *position, int whence)
{
	LARGE_INTEGER distance, result;
	distance.QuadPart = *position;
	DWORD method = whence == SEEK_SET ? FILE_BEGIN : whence == SEEK_CUR ? FILE_CURRENT : FILE_END;
	if (!SetFilePointerEx(((XapiFile *)cookie)->handle, distance, &result, method))
		return -1;
	*position = (off_t)result.QuadPart;
	return 0;
}

static int XapiFileClose(void *cookie)
{
	XapiFile *file = (XapiFile *)cookie;
	BOOL ok = CloseHandle(file->handle);
	free(file);
	return ok ? 0 : -1;
}

// A path RXDK's C library would take differently from XAPI: a device name
// longer than a letter before the ':', or one starting with '\'.
static bool NeedsXapiPath(const char *path)
{
	if (path[0] == '\\')
		return true;
	for (int i = 0; path[i] != 0 && path[i] != '\\' && path[i] != '/'; i++)
	{
		if (path[i] == ':')
			return i > 1;
	}
	return false;
}

FILE *EvoxFopen(const char *path, const char *mode)
{
	if (path == NULL || mode == NULL)
		return fopen(path, mode);
	bool text = strchr(mode, 't') != NULL && mode[0] != 'r';
	if (!text && !NeedsXapiPath(path))
		return fopen(path, mode);
	bool plus = strchr(mode, '+') != NULL;
	DWORD access, disposition;
	switch (mode[0])
	{
	case 'r':
		access = GENERIC_READ | (plus ? GENERIC_WRITE : 0);
		disposition = OPEN_EXISTING;
		break;
	case 'w':
		access = GENERIC_WRITE | (plus ? GENERIC_READ : 0);
		disposition = CREATE_ALWAYS;
		break;
	case 'a':
		access = GENERIC_WRITE | (plus ? GENERIC_READ : 0);
		disposition = OPEN_ALWAYS;
		break;
	default:
		return NULL;
	}
	HANDLE file = CreateFileA(path, access, FILE_SHARE_READ, NULL, disposition, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return NULL;
	if (mode[0] == 'a')
		SetFilePointer(file, 0, NULL, FILE_END);
	XapiFile *cookie = (XapiFile *)malloc(sizeof(XapiFile));
	if (cookie == NULL)
	{
		CloseHandle(file);
		return NULL;
	}
	cookie->handle = file;
	cookie->text = text;
	// picolibc's modes without 't'.
	char modes[8];
	int n = 0;
	for (int i = 0; mode[i] != 0 && n < 7; i++)
	{
		if (mode[i] != 't')
			modes[n++] = mode[i];
	}
	modes[n] = 0;
	cookie_io_functions_t io = {XapiFileRead, XapiFileWrite, XapiFileSeek, XapiFileClose};
	FILE *stream = fopencookie(cookie, modes, io);
	if (stream == NULL)
		XapiFileClose(cookie);
	return stream;
}
}
#endif
