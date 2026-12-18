// The Xbox's drives as folders on the PC (XFiles.cpp), for the rest of
// xbox/win32.
#pragma once

#include <string>
#include <vector>

// An Xbox path (E:\..., \Device\Harddisk0\Partition1\..., \??\E:\..., or one
// relative to D:) as a path on the PC.
std::string EvoxMapPath(const char *xboxPath);
// The PC folder of an Xbox drive letter.
std::string EvoxDriveFolder(char letter);
// A whole file, by its Xbox path.
bool EvoxReadFile(const char *xboxPath, std::vector<unsigned char> &data);
// Points a drive letter at a kernel device (IoCreateSymbolicLink), and back.
void EvoxSetDriveDevice(char letter, const char *device);
std::string EvoxDriveDevice(char letter);
// A kernel device the Windows build has (a partition or the DVD drive).
bool EvoxDeviceExists(const char *device);
// Where EvoX itself lives on the Xbox (its XBE): C:\evoxdash.xbe, as it's
// usually installed. Q: is that folder (src/app/Main.cpp).
#define EVOX_DASH_FOLDER "C:\\"
#define EVOX_DASH_DEVICE "\\Device\\Harddisk0\\Partition2"
#define EVOX_DASH_DEVICE_PATH "\\Device\\Harddisk0\\Partition2\\evoxdash.xbe"
// Its title id (T: and U:).
#define EVOX_TITLE_ID "586f7645"
