// An XPR ("packed resource") file in memory: D3D resource headers followed by
// the data they point into (0x00026110-0x00026280; the XDK sample
// framework's CXBPackedResource, as EvoX uses it).
#pragma once

#include "common/Platform.h"

// A name for a resource in the file: its offset into the headers.
struct ResourceTag
{
	const char *name;
	DWORD offset;
};

class CPackedResource           // 0x10 bytes
{
public:
	CPackedResource();                                       // 0x00026110
	~CPackedResource() { Destroy(); }                        // 0x00026280

	// Copies an XPR image (already in memory) into a system-memory copy of
	// its headers and a contiguous copy of its data, and registers the
	// first `count` resources with D3D. `tags` names them for GetResource.
	HRESULT Create(const void *xpr, DWORD count, const ResourceTag *tags);  // 0x00026180
	void Destroy();                                          // 0x00026250

	// The resource header at offset (from the start of the headers).
	void *GetData(DWORD offset) const { return m_headers + offset; }
	// By tag name (case-insensitive), or NULL.
	void *GetResource(const char *name) const;               // 0x00026120

	BYTE *m_headers;            // +0x00 system memory
	BYTE *m_data;               // +0x04 contiguous (GPU-visible) memory
	DWORD m_count;              // +0x08
	const ResourceTag *m_tags;  // +0x0C
};

// 0x000260C0: the size of a resource header of this type in an XPR.
DWORD ResourceHeaderSize(D3DResource *resource);
