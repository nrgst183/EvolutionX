// Drawing helpers shared by the screens.
#pragma once

#include "common/Platform.h"

class CEvoxApp;

// A pre-transformed, textured vertex (D3DFVF_XYZRHW | D3DFVF_TEX1), 24 bytes.
struct QuadVertex
{
	float x, y, z, rhw;
	float u, v;
};

// 0x00017450: a textured quad, faded by alpha (0..1, through the texture
// factor), alpha-blended, no depth test.
void DrawFadedQuad(D3DBaseTexture *texture, float alpha, const QuadVertex *vertices);
// 0x00018140: a rectangle filled with one color and outlined with another
// (ARGB, through the texture factor).
void DrawRect(float x1, float y1, float x2, float y2, DWORD fillColor, DWORD borderColor);
// 0x00018010: the skin's background picture, if it has one.
void DrawBackground(CEvoxApp *app);
// 0x00017CD0: the turning x-ray logo.
void DrawLogo(CEvoxApp *app);
// 0x0001CA50: the skin's texts, with their <tokens> filled in.
void DrawSkinTexts(CEvoxApp *app);
