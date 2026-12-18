// SNTP clock sync (0x00012390). See Sntp.h.
#include "common/Platform.h"
#include "net/Sntp.h"
#include "net/Socket.h"
#include "common/IniFile.h"

#include <string.h>

// An NTP packet (RFC 4330), 48 bytes, big-endian. Only the transmit time's
// seconds are read back.
#pragma pack(push, 1)
struct NtpPacket
{
	BYTE flags;                 // +0x00 leap indicator, version, mode
	BYTE stratum;               // +0x01
	BYTE poll;                  // +0x02
	signed char precision;      // +0x03
	DWORD rootDelay;            // +0x04
	DWORD rootDispersion;       // +0x08
	DWORD referenceId;          // +0x0C
	DWORD referenceTime[2];     // +0x10
	DWORD originateTime[2];     // +0x18
	DWORD receiveTime[2];       // +0x20
	DWORD transmitSeconds;      // +0x28
	DWORD transmitFraction;     // +0x2C
};
#pragma pack(pop)
EVOX_LAYOUT(sizeof(NtpPacket) == 48, "NtpPacket layout");

// The request's first byte: leap indicator 1 (Quirk: "last minute has 61
// seconds"; a client normally sends 0), version 4, mode 3 (client).
#define NTP_REQUEST_FLAGS 0x63
#define NTP_PORT 123
// Seconds from 1601 (FILETIME's epoch) to 1900 (NTP's).
#define NTP_TO_FILETIME_SECONDS 9435484800ULL

enum SntpState
{
	SNTP_START,         // 0 read the settings
	SNTP_WAIT_NETWORK,  // 1 wait for a link and an address
	SNTP_RESOLVE,       // 2 make the socket, parse or look up the server
	SNTP_WAIT_DNS,      // 3 wait for the DNS lookup
	SNTP_SEND,          // 4 send the request
	SNTP_WAIT_REPLY,    // 5 poll for the reply
	SNTP_DONE,          // 6 nothing more to do (also after a failed lookup)
};

static NtpPacket g_ntpPacket;           // 0x003D6B80 the request, then the reply
static sockaddr_in g_ntpServerAddr;     // 0x003D6BB0
static WSAEVENT g_ntpDnsEvent;          // 0x003D6BC4
static char g_ntpServer[0x200];         // 0x003D6BC8 [Clock] SNTP_Server
static int g_sntpState;                 // 0x003D6DCC (SntpState)
static XNDNS *g_ntpDns;                 // 0x003D6DD0
// The socket is g_serverSocket (0x003D6DC8, defined in Main.cpp).

// 0x00012390
void UpdateSntp()
{
	switch (g_sntpState)
	{
	case SNTP_START:
	{
		memset(&g_ntpPacket, 0, sizeof(g_ntpPacket));
		g_ini->Lock();
		const char *server = g_ini->GetString("Clock", "SNTP_Server", "216.244.192.3");
		// (Fix: the original strcpy'd without a bound.)
		strncpy(g_ntpServer, server, sizeof(g_ntpServer) - 1);
		g_ntpServer[sizeof(g_ntpServer) - 1] = 0;
		g_ini->Unlock();
		g_serverSocket = new CSocket;
		g_ntpPacket.flags = NTP_REQUEST_FLAGS;
		g_ntpPacket.stratum = 0;
		g_ntpPacket.poll = 4;
		g_ntpPacket.precision = -6;
		g_sntpState = SNTP_WAIT_NETWORK;
		break;
	}

	case SNTP_WAIT_NETWORK:
	{
		XNADDR address;
		if (XNetGetEthernetLinkStatus() != 0 && XNetGetTitleXnAddr(&address) != XNET_GET_XNADDR_PENDING)
			g_sntpState = SNTP_RESOLVE;
		break;
	}

	case SNTP_RESOLVE:
		if (g_serverSocket == NULL)
			break;
		g_sntpState = SNTP_SEND;
		g_serverSocket->Close();
		g_serverSocket->m_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		memset(&g_ntpServerAddr, 0, sizeof(g_ntpServerAddr));
		g_ntpServerAddr.sin_family = AF_INET;
		g_ntpServerAddr.sin_port = htons(NTP_PORT);
		// Quirk: the event is made even for a dotted address, and never closed.
		g_ntpDnsEvent = WSACreateEvent();
		g_ntpServerAddr.sin_addr.s_addr = inet_addr(g_ntpServer);
		if (g_ntpServerAddr.sin_addr.s_addr == INADDR_NONE)
		{
			XNetDnsLookup(g_ntpServer, g_ntpDnsEvent, &g_ntpDns);
			g_sntpState = SNTP_WAIT_DNS;
		}
		break;

	case SNTP_WAIT_DNS:
		if (g_serverSocket == NULL)
			break;
		if (WaitForSingleObject(g_ntpDnsEvent, 0) == WAIT_TIMEOUT)
			break;
		if (g_ntpDns->iStatus != 0)
		{
			// The lookup failed: give up (the socket stays open until shutdown).
			g_sntpState = SNTP_DONE;
		}
		else
		{
			g_ntpServerAddr.sin_addr = g_ntpDns->aina[0];
			g_sntpState = SNTP_SEND;
		}
		XNetDnsRelease(g_ntpDns);
		break;

	case SNTP_SEND:
		if (g_serverSocket == NULL)
			break;
		sendto(g_serverSocket->m_socket, (const char *)&g_ntpPacket, sizeof(g_ntpPacket), 0,
			(const sockaddr *)&g_ntpServerAddr, sizeof(g_ntpServerAddr));
		g_sntpState = SNTP_WAIT_REPLY;
		break;

	case SNTP_WAIT_REPLY:
	{
		if (g_serverSocket == NULL)
			break;
		// Polls (a zero timeout) every frame until the reply is there.
		// Quirk: if it never comes, this goes on until shutdown.
		fd_set readable;
		FD_ZERO(&readable);
		FD_SET(g_serverSocket->m_socket, &readable);
		timeval noWait = {0, 0};
		select(0, &readable, NULL, NULL, &noWait);
		if (!FD_ISSET(g_serverSocket->m_socket, &readable))
			break;
		int received = recv(g_serverSocket->m_socket, (char *)&g_ntpPacket, sizeof(g_ntpPacket), 0);
		// (Fix: the original didn't check the reply; a failed or short read set
		// the clock from the request's empty transmit time, to 1900.)
		if (received == (int)sizeof(g_ntpPacket))
		{
			LARGE_INTEGER time;
			time.QuadPart = ((ULONGLONG)ntohl(g_ntpPacket.transmitSeconds) + NTP_TO_FILETIME_SECONDS) * 10000000;
			NtSetSystemTime(&time, NULL);
		}
		g_sntpState = SNTP_DONE;
		if (g_serverSocket->IsOpen())
			g_serverSocket->Close();
		delete g_serverSocket;
		g_serverSocket = NULL;
		break;
	}

	default:
		break;
	}
}
