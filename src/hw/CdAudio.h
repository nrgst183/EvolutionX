// The audio CD helpers in the _text section (0x0059617F-0x0059641D): open
// the DVD drive's raw device (CDROM0:) and read the disc's table of
// contents for its audio tracks. Only the disc detection uses them, to tell
// an audio CD. (The rest of _text: 0x005958A0/0x005958A3 rdmsr and wrmsr,
// 0x005958B2 FlashSetCaching in src/hw/Flash.cpp, and the dword 0x00595963,
// EvoX's build number 3935, in src/ui/Info.cpp.)
#pragma once

#include "common/Platform.h"

#define CD_MAX_TRACKS 100

// 0x00595977: the open drive and where its audio tracks start, in frames
// (1/75 s) from the disc's start, with the end of the last one after them.
struct CdAudio
{
	HANDLE device;              // +0x00 INVALID_HANDLE_VALUE when closed
	DWORD trackCount;           // +0x04
	DWORD trackStart[0x200];    // +0x08 (the space up to 0x0059617F; CD_MAX_TRACKS + 1 used)
};
extern CdAudio g_cdAudio;

// 0x0059617F: opens CDROM0: and reads its table of contents; the device
// stays open only if the disc has audio tracks. S_OK even then; an HRESULT
// for the error if the drive can't be opened.
HRESULT CdAudioOpen();
// 0x0059632D: closes the device (if open) and forgets the tracks.
void CdAudioClose();

// The disc detection's use of it (0x0001FCED-0x0001FD00): true if the disc
// has audio tracks. The device is closed again.
bool OpenAudioCd();
