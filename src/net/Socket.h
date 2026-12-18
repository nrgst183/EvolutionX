// A socket handle wrapper (0x00026290-0x00026489): thin calls into Winsock
// on the handle it holds.
#pragma once

#include "common/Platform.h"

class CSocket
{
public:
	CSocket() {}
	explicit CSocket(SOCKET socket) : m_socket(socket) {}          // 0x00026290 (wraps an accepted socket)
	explicit CSocket(bool tcp) { Create(tcp); }                     // 0x00026470
	~CSocket() { Close(); }                                        // 0x00026410
	bool IsOpen() const { return m_socket != INVALID_SOCKET; }     // 0x000262A0
	int Close()                                                    // 0x000262B0
	{
		int result = 0;
		if (m_socket != INVALID_SOCKET)
		{
			result = closesocket(m_socket);
			m_socket = INVALID_SOCKET;
		}
		return result;
	}
	SOCKET Handle() const { return m_socket; }                     // 0x00026400

	// Closes the socket it has and opens a new (IPv4) one.
	bool Create(int type, int protocol)                            // 0x00026420
	{
		Close();
		m_socket = socket(AF_INET, type, protocol);
		return m_socket != INVALID_SOCKET;
	}
	// A TCP socket, or a UDP one.
	bool Create(bool tcp)                                          // 0x00026450
	{
		return tcp ? Create(SOCK_STREAM, IPPROTO_TCP) : Create(SOCK_DGRAM, IPPROTO_UDP);
	}

	SOCKET Accept(sockaddr_in *address)                            // 0x000262D0
	{
		int length = sizeof(sockaddr_in);
		return accept(m_socket, (sockaddr *)address, &length);
	}
	int Bind(const sockaddr_in *address)                           // 0x000262F0
	{
		return bind(m_socket, (const sockaddr *)address, sizeof(sockaddr_in));
	}
	int Connect(const sockaddr_in *address)                        // 0x00026310
	{
		return connect(m_socket, (const sockaddr *)address, sizeof(sockaddr_in));
	}
	int Listen(int backlog)                                        // 0x00026330
	{
		return listen(m_socket, backlog);
	}
	int Recv(void *buffer, int length)                             // 0x00026340
	{
		return recv(m_socket, (char *)buffer, length, 0);
	}
	int RecvFrom(void *buffer, int length, sockaddr_in *from)      // 0x00026360
	{
		int fromLength = sizeof(sockaddr_in);
		return recvfrom(m_socket, (char *)buffer, length, 0, (sockaddr *)from, &fromLength);
	}
	int Send(const void *buffer, int length)                       // 0x00026390
	{
		return send(m_socket, (const char *)buffer, length, 0);
	}
	int SendTo(const void *buffer, int length, const sockaddr_in *to)   // 0x000263B0
	{
		return sendto(m_socket, (const char *)buffer, length, 0, (const sockaddr *)to, sizeof(sockaddr_in));
	}
	int SetOption(int level, int name, const void *value, int length)  // 0x000263D0
	{
		return setsockopt(m_socket, level, name, (const char *)value, length);
	}
	int Shutdown(int how)                                          // 0x000263F0
	{
		return shutdown(m_socket, how);
	}

	SOCKET m_socket = INVALID_SOCKET;   // +0x00
};

// 0x003D6DC8: the SNTP clock sync's UDP socket (UpdateSntp, 0x00012390,
// creates it and deletes it once the time is set); main() closes it at
// shutdown if the sync never finished.
extern CSocket *g_serverSocket;
