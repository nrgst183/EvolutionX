// The file functions the Xbox code calls, taking Xbox paths (C:\..., E:\...,
// \Device\...) to folders on the PC: xbox/win32/XFiles.cpp. Included by
// src/common/PlatformWin32.h, and forced into the third-party code that
// opens files (zip_utils, unrar), after <windows.h>.
#pragma once

#include <windows.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif
HANDLE WINAPI EvoxCreateFileA(LPCSTR path, DWORD access, DWORD share, LPVOID security, DWORD disposition,
                            DWORD flags, HANDLE templateFile);
BOOL WINAPI EvoxCopyFileA(LPCSTR from, LPCSTR to, BOOL failIfExists);
BOOL WINAPI EvoxCopyFileExA(LPCSTR from, LPCSTR to, LPPROGRESS_ROUTINE progress, LPVOID data, LPBOOL cancel,
                          DWORD flags);
BOOL WINAPI EvoxCreateDirectoryA(LPCSTR path, LPVOID security);
BOOL WINAPI EvoxDeleteFileA(LPCSTR path);
HANDLE WINAPI EvoxFindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA data);
BOOL WINAPI EvoxGetDiskFreeSpaceExA(LPCSTR path, PULARGE_INTEGER freeToCaller, PULARGE_INTEGER total,
                                  PULARGE_INTEGER totalFree);
DWORD WINAPI EvoxGetFileAttributesA(LPCSTR path);
BOOL WINAPI EvoxGetFileAttributesExA(LPCSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID info);
BOOL WINAPI EvoxGetVolumeInformationA(LPCSTR root, LPSTR volumeName, DWORD volumeNameSize, LPDWORD serial,
                                    LPDWORD maxComponentLength, LPDWORD flags, LPSTR fileSystemName,
                                    DWORD fileSystemNameSize);
BOOL WINAPI EvoxMoveFileA(LPCSTR from, LPCSTR to);
BOOL WINAPI EvoxMoveFileExA(LPCSTR from, LPCSTR to, DWORD flags);
BOOL WINAPI EvoxMoveFileWithProgressA(LPCSTR from, LPCSTR to, LPPROGRESS_ROUTINE progress, LPVOID data, DWORD flags);
BOOL WINAPI EvoxRemoveDirectoryA(LPCSTR path);
BOOL WINAPI EvoxSetFileAttributesA(LPCSTR path, DWORD attributes);
FILE *EvoxFopen(const char *path, const char *mode);
// GetTickCount to the millisecond (xbox/win32/WinGfx.cpp).
DWORD WINAPI EvoxGetTickCount(void);
// The window's new size when it was resized: the dash then draws at it
// (the dash). 0 when there's nothing to do.
int EvoxGfxTakeResize(unsigned *width, unsigned *height);
int EvoxRename(const char *from, const char *to);
#ifdef __cplusplus
}
#endif

// (xbox/win32's own files that see this header through the dash's take PC
// paths: they define EVOX_NO_FILEMAP.)
#ifndef EVOX_NO_FILEMAP
#define CreateFileA EvoxCreateFileA
#define CopyFileA EvoxCopyFileA
#define CopyFileExA EvoxCopyFileExA
#define CreateDirectoryA EvoxCreateDirectoryA
#define DeleteFileA EvoxDeleteFileA
#define FindFirstFileA EvoxFindFirstFileA
#define GetDiskFreeSpaceExA EvoxGetDiskFreeSpaceExA
#define GetFileAttributesA EvoxGetFileAttributesA
#define GetFileAttributesExA EvoxGetFileAttributesExA
#define GetVolumeInformationA EvoxGetVolumeInformationA
#define MoveFileA EvoxMoveFileA
#define MoveFileExA EvoxMoveFileExA
#define MoveFileWithProgressA EvoxMoveFileWithProgressA
#define RemoveDirectoryA EvoxRemoveDirectoryA
#define SetFileAttributesA EvoxSetFileAttributesA
#define fopen(path, mode) EvoxFopen(path, mode)
#define rename(from, to) EvoxRename(from, to)
#define GetTickCount EvoxGetTickCount
#endif

// unrar's POSIX calls (EVOX_FILEMAP_POSIX: not for the dash's code, where
// these names are other things too).
#ifdef EVOX_FILEMAP_POSIX
#include <sys/stat.h>
#ifdef __cplusplus
extern "C" {
#endif
int EvoxAccess(const char *path, int mode);
int EvoxStat(const char *path, struct stat *st);
#ifdef __cplusplus
}
#endif
#define access(path, mode) EvoxAccess(path, mode)
#define stat(path, st) EvoxStat(path, st)
#endif
