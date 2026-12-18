#include "hw/CdAudio.h"

#include <string.h>
#include <wchar.h>

CdAudio g_cdAudio = {INVALID_HANDLE_VALUE, 0, {0}};

// IOCTL_CDROM_READ_TOC and what it returns.
#define IOCTL_CDROM_READ_TOC 0x00024000

namespace
{

struct CdTocTrack
{
	BYTE reserved;
	BYTE control;               // low nibble: control (4: a data track), high: ADR
	BYTE number;                // 0xAA: the lead-out
	BYTE reserved1;
	BYTE address[4];            // 0, minutes, seconds, frames
};

struct CdToc
{
	BYTE length[2];
	BYTE firstTrack;
	BYTE lastTrack;
	CdTocTrack tracks[CD_MAX_TRACKS];
};
EVOX_LAYOUT(sizeof(CdToc) == 0x324, "CdToc layout");

}

// The last error as an HRESULT (HRESULT_FROM_WIN32).
static HRESULT LastErrorResult()
{
	DWORD error = GetLastError();
	if ((LONG)error > 0)
		return (HRESULT)((error & 0xFFFF) | 0x80070000);
	return (HRESULT)error;
}

// 0x00596400: minutes | seconds << 8 | frames << 16, to frames.
static DWORD MsfToFrames(DWORD msf)
{
	DWORD minutes = msf & 0xFF;
	DWORD seconds = (msf >> 8) & 0xFF;
	DWORD frames = (msf >> 16) & 0xFF;
	return frames + 75 * (60 * minutes + seconds);
}

// 0x005963E2: a table of contents address (0, M, S, F) to frames.
static DWORD TocAddressToFrames(const BYTE *address)
{
	return MsfToFrames(address[1] | (address[2] << 8) | (address[3] << 16));
}

// 0x00596346: a wide path to an ANSI one: drops a "file:" prefix, turns '/'
// into '\' and stops at a '?'.
// Quirk: characters are truncated to 8 bits, and out isn't bounded (the
// only path is "CDROM0:").
static void ToAnsiPath(char *out, const wchar_t *path)
{
	if (_wcsnicmp(path, L"file:", 5) == 0)
		path += 5;
	for (; *path != 0; out++, path++)
	{
		if (*path == L'/')
			*out = '\\';
		else if (*path == L'?')
			break;
		else
			*out = (char)*path;
	}
	*out = 0;
}

// 0x0059620B: CreateFile with a wide path.
static HANDLE OpenDevice(const wchar_t *path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security,
	DWORD disposition, DWORD flags, HANDLE templateFile)
{
	char ansiPath[MAX_PATH];
	ToAnsiPath(ansiPath, path);
	return CreateFileA(ansiPath, access, share, security, disposition, flags, templateFile);
}

// 0x00596391: DeviceIoControl, as an HRESULT.
static HRESULT DeviceControl(CdAudio *cd, DWORD code, void *in, DWORD inSize, void *out, DWORD outSize,
	DWORD *returned)
{
	DWORD ignored;
	if (returned == NULL)
		returned = &ignored;
	if (DeviceIoControl(cd->device, code, in, inSize, out, outSize, returned, NULL))
		return S_OK;
	return LastErrorResult();
}

// 0x00596251: reads where the audio tracks start. A data track (an
// enhanced CD's last session) ends the audio: its start, less the 2:30 gap
// between the sessions, is the end of the last audio track. False if there
// are no audio tracks.
static bool ReadToc(CdAudio *cd)
{
	CdToc toc;
	int retries = 0;
	for (;;)
	{
		HRESULT result = DeviceControl(cd, IOCTL_CDROM_READ_TOC, NULL, 0, &toc, sizeof(toc), NULL);
		if (SUCCEEDED(result))
			break;
		// Quirk: "retries" while not ready, but never more than once in all.
		if (result == (HRESULT)0x80070015 && ++retries < 1)   // ERROR_NOT_READY
			continue;
		return false;
	}
	if (toc.firstTrack > toc.lastTrack)
		return false;

	DWORD i = 0;
	for (;;)
	{
		CdTocTrack *track = &toc.tracks[i];
		cd->trackStart[i] = TocAddressToFrames(track->address);
		if (track->number == 0xAA)
			break;
		if (track->control & 4)
		{
			// 2:30 earlier.
			BYTE *minutes = &track->address[1];
			BYTE *seconds = &track->address[2];
			*seconds += 30;
			*minutes -= 2;
			if (*seconds >= 60)
				*seconds -= 60;
			else
				(*minutes)--;
			cd->trackStart[i] = TocAddressToFrames(track->address);
			break;
		}
		i++;
		// (Fix: also stops at the end of the table; the original could read
		// past it with a bad track range.)
		if (i > (DWORD)(toc.lastTrack - toc.firstTrack + 1) || i >= CD_MAX_TRACKS)
		{
			i--;
			break;
		}
	}
	cd->trackCount = i;
	return (int)i > 0;
}

// 0x0059632D
void CdAudioClose()
{
	if (g_cdAudio.device != INVALID_HANDLE_VALUE)
	{
		CloseHandle(g_cdAudio.device);
		g_cdAudio.device = INVALID_HANDLE_VALUE;
	}
	g_cdAudio.trackCount = 0;
}

// 0x0059617F
HRESULT CdAudioOpen()
{
	// Quirk: a device still open is forgotten, not closed.
	g_cdAudio.device = INVALID_HANDLE_VALUE;
	g_cdAudio.trackCount = 0;
	static const wchar_t drive[8] = L"CDROM0:";     // 0x00595967
	g_cdAudio.device = OpenDevice(drive, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL, NULL);
	if (g_cdAudio.device == INVALID_HANDLE_VALUE)
		return LastErrorResult();
	if (!ReadToc(&g_cdAudio))
		CdAudioClose();
	return S_OK;
}

// 0x0001FCED-0x0001FD00 (in the disc detection thread, 0x0001FCC0)
bool OpenAudioCd()
{
	CdAudioOpen();
	if (g_cdAudio.device == INVALID_HANDLE_VALUE)
		return false;
	// (The original closes the handle but leaves it in g_cdAudio.device;
	// harmless, as CdAudioOpen forgets it.)
	CdAudioClose();
	return true;
}
