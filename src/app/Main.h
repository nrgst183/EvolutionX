// main() and its shutdown helper.
#pragma once

// 0x00024140: closes the servers' socket, waits for the network threads,
// shuts Winsock and XNet down and restores the NIC registers.
void StopNetwork();
