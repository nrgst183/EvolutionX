#include "xdk/PackedResource.h"

#include <string.h>

#define XPR_MAGIC 0x30525058   // "XPR0"

struct XprHeader
{
	DWORD magic;
	DWORD totalSize;            // the whole file
	DWORD headerSize;           // this header and the resource headers
};

// 0x000260C0
DWORD ResourceHeaderSize(D3DResource *resource)
{
	switch (D3DResource_GetType(resource))
	{
	case D3DRTYPE_TEXTURE:
	case D3DRTYPE_VOLUMETEXTURE:
	case D3DRTYPE_CUBETEXTURE:
		return 20;
	case D3DRTYPE_VERTEXBUFFER:
	case D3DRTYPE_INDEXBUFFER:
	case D3DRTYPE_PALETTE:
		return 12;
	default:
		return 0;
	}
}

// 0x00026110
CPackedResource::CPackedResource()
{
	m_headers = NULL;
	m_data = NULL;
	m_count = 0;
	m_tags = NULL;
}

// 0x00026180
HRESULT CPackedResource::Create(const void *xpr, DWORD count, const ResourceTag *tags)
{
	const XprHeader *header = (const XprHeader *)xpr;
	if (header->magic != XPR_MAGIC)
		return E_INVALIDARG;
	DWORD headersSize = header->headerSize - sizeof(XprHeader);
	DWORD dataSize = header->totalSize - header->headerSize;
	m_headers = new BYTE[headersSize];
	m_data = (BYTE *)D3D_AllocContiguousMemory(dataSize, 0x80);   // texture alignment
	memcpy(m_headers, header + 1, headersSize);
	memcpy(m_data, (const BYTE *)xpr + header->headerSize, dataSize);

	BYTE *p = m_headers;
	for (DWORD i = 0; i < count; i++)
	{
		DWORD common = *(DWORD *)p;
		if ((int)common >= 0)
		{
			D3DResource_Register((D3DResource *)p, m_data);
			// Quirk: a resource type with no known header size (0) makes
			// every later "resource" this same one.
			p += ResourceHeaderSize((D3DResource *)p);
		}
		else
		{
			// User data (the font's glyph table): a marker, its size, then the data.
			p += ((DWORD *)p)[1] + 8;
		}
	}
	m_count = count;
	m_tags = tags;
	return S_OK;
}

// 0x00026250
void CPackedResource::Destroy()
{
	if (m_headers != NULL)
	{
		delete[] m_headers;
		m_headers = NULL;
	}
	if (m_data != NULL)
	{
		D3D_FreeContiguousMemory(m_data);
		m_data = NULL;
	}
	m_count = 0;
	m_tags = NULL;
}

// 0x00026120
void *CPackedResource::GetResource(const char *name) const
{
	if (m_tags == NULL || name == NULL)
		return NULL;
	// The original is bounded by the resource count only. EvoX's media
	// list has 2 tags and an end marker for 4 resources, so a name that isn't
	// one of the two would reach the marker's NULL name and crash in
	// _stricmp; EvoX's own mesh only asks for those two. (Fix: also stop at
	// the end marker.)
	for (DWORD i = 0; i < m_count && m_tags[i].name != NULL; i++)
	{
		if (_stricmp(name, m_tags[i].name) == 0)
			return m_headers + m_tags[i].offset;
	}
	return NULL;
}
