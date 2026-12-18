// The one header every source file includes first: the Xbox API, plus what the
// RXDK SDK spells differently from the XDK 5455 that EvoX was built with.
#pragma once

#include <xtl.h>

// Checks a structure against the original's layout (the offsets and sizes
// its code used). Not in the Windows build, whose Xbox types (critical
// sections, Direct3D's) have Windows' sizes.
#ifdef EVOX_WIN32
#define EVOX_LAYOUT(condition, message) static_assert(true, message)
#else
#define EVOX_LAYOUT(condition, message) static_assert(condition, message)
#endif

#ifdef EVOX_RXDK
// The XDK's <xtl.h> brought XNet (Winsock) and XGraphics along; RXDK's leaves
// them to the title.
#include <winsockx.h>
#include <xgraphics.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif
// In RXDK's libc (ms_crt_compat.c) but not in its headers.
char *_strdup(const char *s);
int _wtoi(const wchar_t *s);
// In RXDK's libxapi (mountmu.c) but not in its headers: mounts a memory
// unit's root, not a title's folder on it.
DWORD __attribute__((__stdcall__)) XMountMURootA(DWORD dwPort, DWORD dwSlot, PCHAR pchDrive);
// XNet and Winsock before XNetStartup ([Network] SkipIfNoLink, no cable): XDK
// 5455's say WSANOTINITIALISED (or XNET_GET_XNADDR_NONE); RXDK's read through
// a NULL pointer and take the box down. The dashboard's calls go to stand-ins
// (xbox/RxdkCompat.cpp) that do as the XDK's did. Function-like, so the
// variables and fields called socket are left alone.
SOCKET WSAAPI EvoxSocket(int af, int type, int protocol);
SOCKET WSAAPI EvoxAccept(SOCKET s, struct sockaddr *addr, int *addrlen);
int WSAAPI EvoxBind(SOCKET s, const struct sockaddr *name, int namelen);
int WSAAPI EvoxConnect(SOCKET s, const struct sockaddr *name, int namelen);
int WSAAPI EvoxListen(SOCKET s, int backlog);
int WSAAPI EvoxClosesocket(SOCKET s);
int WSAAPI EvoxShutdown(SOCKET s, int how);
int WSAAPI EvoxRecv(SOCKET s, char *buf, int len, int flags);
int WSAAPI EvoxRecvfrom(SOCKET s, char *buf, int len, int flags, struct sockaddr *from, int *fromlen);
int WSAAPI EvoxSend(SOCKET s, const char *buf, int len, int flags);
int WSAAPI EvoxSendto(SOCKET s, const char *buf, int len, int flags, const struct sockaddr *to, int tolen);
int WSAAPI EvoxSelect(int nfds, fd_set *readfds, fd_set *writefds, fd_set *exceptfds, const struct timeval *timeout);
int WSAAPI EvoxSetsockopt(SOCKET s, int level, int optname, const char *optval, int optlen);
int WSAAPI EvoxGetpeername(SOCKET s, struct sockaddr *name, int *namelen);
int WSAAPI EvoxWSACleanup(void);
INT WSAAPI EvoxXNetCleanup(void);
INT WSAAPI EvoxXNetRandom(BYTE *pb, UINT cb);
INT WSAAPI EvoxXNetDnsLookup(const char *pszHost, WSAEVENT hEvent, XNDNS **ppxndns);
INT WSAAPI EvoxXNetDnsRelease(XNDNS *pxndns);
DWORD WSAAPI EvoxXNetGetTitleXnAddr(XNADDR *address);
#define socket(...) EvoxSocket(__VA_ARGS__)
#define accept(...) EvoxAccept(__VA_ARGS__)
#define bind(...) EvoxBind(__VA_ARGS__)
#define connect(...) EvoxConnect(__VA_ARGS__)
#define listen(...) EvoxListen(__VA_ARGS__)
#define closesocket(...) EvoxClosesocket(__VA_ARGS__)
#define shutdown(...) EvoxShutdown(__VA_ARGS__)
#define recv(...) EvoxRecv(__VA_ARGS__)
#define recvfrom(...) EvoxRecvfrom(__VA_ARGS__)
#define send(...) EvoxSend(__VA_ARGS__)
#define sendto(...) EvoxSendto(__VA_ARGS__)
#define select(...) EvoxSelect(__VA_ARGS__)
#define setsockopt(...) EvoxSetsockopt(__VA_ARGS__)
#define getpeername(...) EvoxGetpeername(__VA_ARGS__)
#define WSACleanup(...) EvoxWSACleanup(__VA_ARGS__)
#define XNetCleanup(...) EvoxXNetCleanup(__VA_ARGS__)
#define XNetRandom(...) EvoxXNetRandom(__VA_ARGS__)
#define XNetDnsLookup(...) EvoxXNetDnsLookup(__VA_ARGS__)
#define XNetDnsRelease(...) EvoxXNetDnsRelease(__VA_ARGS__)
#define XNetGetTitleXnAddr(...) EvoxXNetGetTitleXnAddr(__VA_ARGS__)
// More places RXDK's library does other than XDK 5455's (stand-ins in
// xbox/RxdkCompat.cpp): XNetGetEthernetLinkStatus says 0 with no link, the
// performance counter's frequency, and memory units go on H: to O: (RXDK's
// start at F:, on top of EvoX's F: and G: partitions). XNetLoadConfigParams
// and XNetSaveConfigParams: src/net/XNet.h.
DWORD WSAAPI EvoxXNetGetEthernetLinkStatus(void);
BOOL WINAPI EvoxQueryPerformanceFrequency(LARGE_INTEGER *frequency);
DWORD WINAPI EvoxXMountMURootA(DWORD dwPort, DWORD dwSlot, PCHAR pchDrive);
DWORD WINAPI EvoxXUnmountMU(DWORD dwPort, DWORD dwSlot);
#define XNetGetEthernetLinkStatus(...) EvoxXNetGetEthernetLinkStatus(__VA_ARGS__)
#define QueryPerformanceFrequency(...) EvoxQueryPerformanceFrequency(__VA_ARGS__)
#define XMountMURootA(...) EvoxXMountMURootA(__VA_ARGS__)
// fopen with DOS device names (CDROM0:), as the original's did (see
// xbox/RxdkCompat.cpp).
#ifdef __cplusplus
}
#endif
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
FILE *EvoxFopen(const char *path, const char *mode);
#define fopen(...) EvoxFopen(__VA_ARGS__)
#define XUnmountMU(...) EvoxXUnmountMU(__VA_ARGS__)
#ifdef __cplusplus
}
#endif
#endif

#ifdef EVOX_WIN32
#include "PlatformWin32.h"
#endif
