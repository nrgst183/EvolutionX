// SNTP clock sync (0x00012390): sets the Xbox's clock from a time server
// ([Clock] SNTP_Server) once per boot.
//
// (0x00012160 and 0x00012220, just before it, are the MD5 update and final
// steps, in src/common/Md5.cpp; 0x00012750 after it belongs to the FTP server.)
#pragma once

#include "common/Platform.h"

// 0x00012390: called every frame from Run. A small state machine that never
// blocks: waits for the network, resolves the server (a dotted address, or a
// DNS lookup), sends one SNTP request over UDP and polls for the reply; the
// reply's transmit time becomes the system time. Then it does nothing more.
// Its UDP socket is g_serverSocket (net/Socket.h), which main() closes at
// shutdown if the reply never came.
void UpdateSntp();
