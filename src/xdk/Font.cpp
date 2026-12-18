#include "xdk/Font.h"

#include <math.h>
#include <string.h>

#define FONT_FVF (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)
#define FONT_VB_SIZE 0x1C000   // 1024 quads of 4 vertices
#define FONT_VERSION 4

struct FontVertex               // 28 bytes
{
	float x, y, z, rhw;
	DWORD color;
	float u, v;
};

// The block after the texture's header in the font XPR.
struct FontInfo
{
	DWORD marker;               // user data: negative
	DWORD size;
	DWORD version;              // FONT_VERSION
	DWORD height;
	DWORD texWidth;
	DWORD texHeight;
	DWORD unknown18;
	WORD firstChar;
	WORD lastChar;
	WORD glyphCount;            // lastChar - firstChar + 1
	WORD pad;
	// FontGlyph glyphs[glyphCount];
};
EVOX_LAYOUT(sizeof(FontInfo) == 36, "FontInfo layout");

static void ResetFields(CFont *font)
{
	font->m_unknown28 = 0;
	font->m_texture = NULL;
	font->m_vbCurrent = NULL;
	font->m_vbIndex = 0;
	font->m_ownsTexture = false;
	font->m_vertices = NULL;
	font->m_quads = 0;
	font->m_beginCount = 0;
	font->m_texWidth = 64;
	font->m_texHeight = 64;
	font->m_firstChar = 0;
	font->m_lastChar = 0;
	font->m_unknown10 = 0;
	font->m_glyphs = NULL;
	font->m_fontHeight = 36;
}

// 0x00025200
CFont::CFont()
{
	m_vb[0] = m_vb[1] = NULL;
	ResetFields(this);
}

// 0x00025250
HRESULT CFont::Create(const void *xpr)
{
	if (FAILED(m_xpr.Create(xpr, 2, NULL)))
		return E_FAIL;
	m_texture = (D3DTexture *)m_xpr.m_headers;
	const FontInfo *info = (const FontInfo *)(m_xpr.m_headers + ResourceHeaderSize(m_texture));
	m_fontHeight = info->height;
	m_texWidth = info->texWidth;
	m_texHeight = info->texHeight;
	if (info->version != FONT_VERSION)
		return E_FAIL;
	m_firstChar = info->firstChar;
	m_lastChar = info->lastChar;
	m_glyphs = (const FontGlyph *)(info + 1);

	for (int i = 0; i < 2; i++)
	{
		if (FAILED(D3DDevice_CreateVertexBuffer(FONT_VB_SIZE, 0, 0, D3DPOOL_DEFAULT, &m_vb[i])) || m_vb[i] == NULL)
			return E_OUTOFMEMORY;
	}
	m_vbIndex = 0;
	m_vbCurrent = m_vb[0];
	return S_OK;
}

// 0x00025310
void CFont::Destroy()
{
	m_xpr.Destroy();
	for (int i = 0; i < 2; i++)
	{
		if (m_vb[i] != NULL)
		{
			D3DResource_Release((D3DResource *)m_vb[i]);
			m_vb[i] = NULL;
		}
	}
	if (m_ownsTexture && m_texture != NULL)
		D3DResource_Release((D3DResource *)m_texture);
	ResetFields(this);
}

// 0x000253A0
HRESULT CFont::GetTextExtent(const wchar_t *text, float *width, float *height, bool firstLineOnly) const
{
	if (text == NULL || width == NULL || height == NULL)
		return E_INVALIDARG;
	*width = 0.0f;
	*height = 0.0f;
	float lineWidth = 0.0f;
	float lineBottom = (float)(m_fontHeight + 1);
	for (wchar_t c; (c = *text++) != 0;)
	{
		if (c == L'\n')
		{
			if (firstLineOnly)
				return S_OK;
			lineWidth = 0.0f;
			lineBottom += (float)(m_fontHeight + 1);
		}
		if (c >= m_firstChar && c <= m_lastChar)
		{
			const FontGlyph &glyph = m_glyphs[c - m_firstChar];
			lineWidth += glyph.offset + glyph.advance;
			if (lineWidth > *width)
				*width = lineWidth;
			// Quirk: the height only counts lines with a drawable character.
			if (lineBottom > *height)
				*height = lineBottom;
		}
	}
	return S_OK;
}

// 0x000254C0
void CFont::Begin()
{
	if (m_beginCount == 0)
	{
		if (D3DResource_IsBusy((D3DResource *)m_vbCurrent))
		{
			if (++m_vbIndex >= 2)
				m_vbIndex = 0;
			m_vbCurrent = m_vb[m_vbIndex];
		}
		D3DVertexBuffer_Lock(m_vbCurrent, 0, 0, &m_vertices, 0);
		m_quads = 0;
	}
	m_beginCount++;
}

// 0x00025520
void CFont::Render()
{
	D3DDevice_SetTexture(0, (D3DBaseTexture *)m_texture);
	D3DDevice_SetStreamSource(0, m_vbCurrent, sizeof(FontVertex));
	D3DDevice_SetVertexShader(FONT_FVF);
	D3DDevice_SetPixelShader(0);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
	D3DDevice_SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
	D3DDevice_SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_ALPHAREF, 0x08);
	D3DDevice_SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);
	D3DDevice_SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
	D3DDevice_SetRenderState(D3DRS_ZENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_FOGENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
	D3DDevice_SetRenderState(D3DRS_STENCILENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_EDGEANTIALIAS, FALSE);
	D3DDevice_SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, 0);
	D3DDevice_SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
	D3DDevice_SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_POINT);
	D3DDevice_SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_POINT);
	D3DDevice_SetTextureStageState(0, D3DTSS_MIPFILTER, D3DTEXF_NONE);
	D3DDevice_SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
	D3DDevice_SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
	D3DDevice_DrawVertices(D3DPT_QUADLIST, 0, 4 * m_quads);
}

// 0x00025700
HRESULT CFont::End()
{
	if (m_beginCount == 0)
		return E_FAIL;
	if (--m_beginCount == 0 && m_quads != 0)
		Render();
	return S_OK;
}

// 0x00025730
HRESULT CFont::DrawText(float x, float y, DWORD color, const wchar_t *text, DWORD flags)
{
	Begin();
	float cx = x;
	float cy = y;
	float width, height;
	if (flags & FONT_CENTER_Y)
	{
		GetTextExtent(text, &width, &height, false);
		cy = floorf(y - height * 0.5f);
	}
	bool lineStart = true;
	while (*text != 0)
	{
		if (lineStart)
		{
			if (flags & (FONT_RIGHT | FONT_CENTER_X))
			{
				GetTextExtent(text, &width, &height, true);
				if (flags & FONT_RIGHT)
					cx = floorf(x - width);
				if (flags & FONT_CENTER_X)
					cx = floorf(x - width * 0.5f);
			}
			lineStart = false;
		}
		wchar_t c = *text++;
		if (c == L'\n')
		{
			cx = x;
			lineStart = true;
			// Quirk: lines advance by the font height here but by height + 1
			// in GetTextExtent.
			cy += (float)m_fontHeight;
		}
		if (c < m_firstChar || c > m_lastChar)
			continue;

		const FontGlyph &glyph = m_glyphs[c - m_firstChar];
		cx += glyph.offset;
		float left = cx - 0.5f;
		float right = left + glyph.width + 1.0f;
		float top = cy - 0.5f;
		float bottom = top + m_fontHeight + 1.0f;
		cx += glyph.advance;
		float u1 = (m_texWidth - 1) * glyph.u1 / m_texWidth;
		float v1 = (m_texHeight - 1) * glyph.v1 / m_texHeight;
		float u2 = (m_texWidth - 1) * glyph.u2 / m_texWidth;
		float v2 = (m_texHeight - 1) * glyph.v2 / m_texHeight;

		FontVertex *v = (FontVertex *)m_vertices;
		v[0] = {left, bottom, 0.0f, 0.0f, color, u1, v2};
		v[1] = {left, top, 0.0f, 0.0f, color, u1, v1};
		v[2] = {right, top, 0.0f, 0.0f, color, u2, v1};
		v[3] = {right, bottom, 0.0f, 0.0f, color, u2, v2};
		m_vertices += 4 * sizeof(FontVertex);
		m_quads++;
		if (4 * m_quads + 4 > 0x1000)   // vertices: FONT_VB_SIZE / sizeof(FontVertex)
		{
			// The buffer is full: draw what's there and start it again.
			// Quirk: reuses the same buffer, without waiting for the GPU.
			Render();
			D3DVertexBuffer_Lock(m_vbCurrent, 0, 0, &m_vertices, 0);
			m_quads = 0;
		}
	}
	End();
	return S_OK;
}
