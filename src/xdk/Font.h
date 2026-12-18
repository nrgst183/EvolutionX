// A bitmap font from an XPR: one texture plus a glyph table, drawn as
// textured quads (0x00025200-0x00025751; the XDK sample framework's CXBFont,
// as EvoX uses it).
#pragma once

#include "common/Platform.h"
#include "xdk/PackedResource.h"

// DrawText flags
#define FONT_RIGHT    0x00000001   // x is the right edge of each line
#define FONT_CENTER_X 0x00000002   // x is the middle of each line
#define FONT_CENTER_Y 0x00000004   // y is the middle of the whole text

struct FontGlyph                // 24 bytes, in the XPR
{
	float u1, v1, u2, v2;       // texture rectangle, 0..1
	short offset;               // pixels before the glyph
	short width;
	short advance;              // pixels after it
	short pad;
};

class CFont                     // 0x50 bytes
{
public:
	CFont();                                                // 0x00025200
	~CFont() { Destroy(); }                                 // 0x000256B0

	// From the font XPR built into the XBE (two resources: the texture,
	// then the glyph table).
	HRESULT Create(const void *xpr);                        // 0x00025250
	void Destroy();                                         // 0x00025310

	// Size of text in pixels; the first line only, if firstLineOnly.
	HRESULT GetTextExtent(const wchar_t *text, float *width, float *height, bool firstLineOnly) const;  // 0x000253A0

	// Draws are collected between Begin and End and sent in one batch.
	void Begin();                                           // 0x000254C0
	HRESULT End();                                          // 0x00025700
	HRESULT DrawText(float x, float y, DWORD color, const wchar_t *text, DWORD flags);  // 0x00025730

	DWORD m_fontHeight;         // +0x00 line height in pixels
	DWORD m_texWidth;           // +0x04
	DWORD m_texHeight;          // +0x08
	WORD m_firstChar;           // +0x0C
	WORD m_lastChar;            // +0x0E
	DWORD m_unknown10;          // +0x10
	const FontGlyph *m_glyphs;  // +0x14
	CPackedResource m_xpr;      // +0x18
	DWORD m_unknown28;          // +0x28 (the device, in the original)
	D3DTexture *m_texture;      // +0x2C
	D3DVertexBuffer *m_vb[2];   // +0x30 double-buffered: one may be drawing while the other fills
	D3DVertexBuffer *m_vbCurrent; // +0x38
	DWORD m_vbIndex;            // +0x3C
	BYTE *m_vertices;           // +0x40 next free vertex in the locked buffer
	DWORD m_quads;              // +0x44 quads waiting to be drawn
	DWORD m_beginCount;         // +0x48
	bool m_ownsTexture;         // +0x4C never set in EvoX

private:
	void Render();                                          // 0x00025520
};
