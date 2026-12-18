#include "ui/Draw.h"
#include "app/App.h"
#include "ui/SkinText.h"

#include <d3dx8.h>

// 0x00094B5C: where the logo goes for each [Skin] logo position.
static const D3DVECTOR g_logoPositions[5] = {
	{0.0f, 0.0f, 0.0f},
	{-150.0f, 100.0f, 300.0f},
	{150.0f, 100.0f, 300.0f},
	{-150.0f, -100.0f, 300.0f},
	{150.0f, -100.0f, 300.0f},
};

// Stage 1 off, as all of these leave it.
static void DisableStage1()
{
	D3DDevice_SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
	D3DDevice_SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
}

static void BlendSourceAlpha()
{
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
	D3DDevice_SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
}

// 0x00017450
void DrawFadedQuad(D3DBaseTexture *texture, float alpha, const QuadVertex *vertices)
{
	D3DDevice_SetTexture(0, texture);
	D3DDevice_SetPixelShader(0);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
	DisableStage1();
	D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
	D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
	D3DDevice_SetRenderState(D3DRS_TEXTUREFACTOR, (DWORD)(alpha * 255.0f) << 24);
	D3DDevice_SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
	BlendSourceAlpha();
	D3DDevice_SetRenderState(D3DRS_ZENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_FOGENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
	D3DDevice_SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1);
	D3DDevice_DrawVerticesUP(D3DPT_QUADLIST, 4, vertices, sizeof(QuadVertex));
}

// 0x00018140
void DrawRect(float x1, float y1, float x2, float y2, DWORD fillColor, DWORD borderColor)
{
	struct { float x, y, z, rhw; } v[4] = {
		{x1 - 0.5f, y1 - 0.5f, 0.0f, 0.0f},
		{x2 - 0.5f, y1 - 0.5f, 0.0f, 0.0f},
		{x2 - 0.5f, y2 - 0.5f, 0.0f, 0.0f},
		{x1 - 0.5f, y2 - 0.5f, 0.0f, 0.0f},
	};
	D3DDevice_SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TFACTOR);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TFACTOR);
	DisableStage1();
	BlendSourceAlpha();
	D3DDevice_SetVertexShader(D3DFVF_XYZRHW);
	D3DDevice_SetRenderState(D3DRS_TEXTUREFACTOR, fillColor);
	D3DDevice_DrawVerticesUP(D3DPT_QUADLIST, 4, v, sizeof(v[0]));
	D3DDevice_SetRenderState(D3DRS_TEXTUREFACTOR, borderColor);
	D3DDevice_DrawVerticesUP(D3DPT_LINELOOP, 4, v, sizeof(v[0]));
}

// 0x00018010
void DrawBackground(CEvoxApp *app)
{
	if (app->m_background == NULL)
		return;
	D3DDevice_SetTexture(0, (D3DBaseTexture *)app->m_background);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
	D3DDevice_SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
	DisableStage1();
	D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
	D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
	D3DDevice_SetRenderState(D3DRS_ZENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_FOGENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_FOGTABLEMODE, D3DFOG_NONE);
	D3DDevice_SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
	BlendSourceAlpha();
	D3DDevice_SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1);
	D3DDevice_SetStreamSource(0, app->m_backgroundVB, sizeof(QuadVertex));
	D3DDevice_DrawVertices(D3DPT_QUADLIST, 0, 4);
}

// 0x00017CD0: the mesh is drawn untextured by its own subsets; instead one
// texture (xray2.bmp) is mapped from the camera-space normals, which gives
// the x-ray look, and added onto what's behind it, tinted by the texture
// factor.
void DrawLogo(CEvoxApp *app)
{
	if (!app->m_showLogo)
		return;
	D3DDevice_SetTextureStageState(0, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
	D3DDevice_SetTextureStageState(0, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
	D3DDevice_SetTextureStageState(1, D3DTSS_MAGFILTER, D3DTEXF_LINEAR);
	D3DDevice_SetTextureStageState(1, D3DTSS_MINFILTER, D3DTEXF_LINEAR);
	D3DDevice_SetRenderState(D3DRS_DITHERENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_SPECULARENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_ZENABLE, D3DZB_TRUE);
	// (The original sets the ambient color twice, 0xFF0000FF then 0x80,
	// and lighting on then off before anything is drawn; the last values
	// are the ones that count.)
	D3DDevice_SetRenderState(D3DRS_AMBIENT, 0x00000080);
	D3DMATERIAL8 material = {};
	material.Diffuse.r = material.Ambient.r = 1.0f;
	material.Diffuse.g = material.Ambient.g = 1.0f;
	material.Diffuse.b = material.Ambient.b = 1.0f;
	material.Diffuse.a = material.Ambient.a = 1.0f;
	D3DDevice_SetMaterial(&material);           // 0x00026A40 fills it
	D3DDevice_SetRenderState(D3DRS_LIGHTING, FALSE);
	D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
	D3DDevice_SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCCOLOR);
	D3DDevice_SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
	D3DDevice_SetRenderState(D3DRS_TEXTUREFACTOR, 0xFF506070);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	D3DDevice_SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);

	D3DXMATRIX tilt, world, offset;
	D3DXMatrixRotationX(&tilt, 5.4977875f);     // 7/4 pi
	D3DXMatrixRotationY(&world, app->m_appTime * 0.2f);
	D3DXMatrixMultiply(&world, &world, &tilt);
	const D3DVECTOR &position = g_logoPositions[app->m_logoPosition];
	D3DXMatrixTranslation(&offset, position.x, position.y, position.z);
	D3DXMatrixMultiply(&world, &world, &offset);
	D3DDevice_SetTransform(D3DTS_WORLD, &world);

	D3DDevice_SetTexture(0, (D3DBaseTexture *)app->m_media.GetData(0x3C));   // xray2.bmp
	// Camera-space normals (-1..1) to texture coordinates (0..1), y flipped.
	// (Quirk: the original fills only the entries a 2D transform reads and
	// leaves the rest of the matrix as stack garbage; zeros here.)
	D3DMATRIX texture = {};
	texture._11 = 0.5f;
	texture._22 = -0.5f;
	texture._41 = 0.5f;
	texture._42 = 0.5f;
	D3DDevice_SetTransform(D3DTS_TEXTURE0, &texture);
	D3DDevice_SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
	D3DDevice_SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACENORMAL);
	app->m_logo->Render(MESH_NO_MATERIALS | MESH_NO_TEXTURES);

	D3DDevice_SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
	D3DDevice_SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
	D3DDevice_SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
	D3DDevice_SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
	D3DDevice_SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
}

// 0x0001CA50
void DrawSkinTexts(CEvoxApp *app)
{
	app->m_font.Begin();
	for (SkinText *text = app->m_skinTexts; text != NULL; text = text->next)
	{
		DWORD alpha = (DWORD)(app->m_menuAlpha * text->alpha);
		app->m_font.DrawText(text->x, text->y, text->color | (alpha << 24), ExpandSkinText(text->text), text->flags);
	}
	app->m_font.End();
}
