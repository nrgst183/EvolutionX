#include "xdk/Mesh.h"

#include <d3dx8.h>
#include <string.h>

#define XBG_MAGIC 0x02474258    // "XBG\2"

struct XbgHeader
{
	DWORD magic;
	DWORD frameCount;
	DWORD sysMemSize;           // frames, subsets and index data
	DWORD vidMemSize;           // vertex data
};

// D3D's table for turning a primitive count into a vertex count:
// vertices = perPrimitive * primitives + extra, by D3DPRIMITIVETYPE.
static const struct { DWORD perPrimitive, extra; } g_primitiveVertices[] = {
	{0, 0}, {1, 0}, {2, 0}, {1, 1}, {1, 1}, {3, 0}, {1, 2}, {1, 2}, {4, 0}, {2, 2}, {0, 0},
};

// 0x00025BB0
CMesh::CMesh()
{
	m_sysMem = NULL;
	m_vidMem = NULL;
	m_frames = NULL;
	m_frameCount = 0;
	m_unknown14 = 1;
}

// 0x00025BE0
CMesh::~CMesh()
{
	for (DWORD i = 0; i < m_frameCount; i++)
	{
		MeshData &mesh = m_frames[i].mesh;
		for (DWORD j = 0; j < mesh.subsetCount; j++)
		{
			if (mesh.subsets[j].texture != NULL)
			{
				D3DResource_Release((D3DResource *)mesh.subsets[j].texture);
				mesh.subsets[j].texture = NULL;
			}
		}
	}
	if (m_sysMem != NULL)
		delete[] m_sysMem;
	if (m_vidMem != NULL)
		D3D_FreeContiguousMemory(m_vidMem);
}

// 0x00025C80
HRESULT CMesh::Create(const void *xbg, const CPackedResource *resources)
{
	const XbgHeader *header = (const XbgHeader *)xbg;
	if (header->magic != XBG_MAGIC)
		return E_FAIL;
	// (Both copies get 256 spare bytes, zeroed.)
	m_sysMem = new BYTE[header->sysMemSize + 256];
	memset(m_sysMem, 0, header->sysMemSize + 256);
	memcpy(m_sysMem, header + 1, header->sysMemSize);
	m_vidMem = (BYTE *)D3D_AllocContiguousMemory(header->vidMemSize + 256, 1);
	memset(m_vidMem, 0, header->vidMemSize + 256);
	memcpy(m_vidMem, (const BYTE *)(header + 1) + header->sysMemSize, header->vidMemSize);

	// Pointers in the file are offsets from its start; the system-memory
	// part starts after the 16-byte header.
	m_frames = (MeshFrame *)m_sysMem;
	m_frameCount = header->frameCount;
	DWORD rebase = (DWORD)m_sysMem - sizeof(XbgHeader);
	for (DWORD i = 0; i < m_frameCount; i++)
	{
		MeshFrame &frame = m_frames[i];
		if (frame.child != NULL)
			frame.child = (MeshFrame *)((DWORD)frame.child + rebase);
		if (frame.next != NULL)
			frame.next = (MeshFrame *)((DWORD)frame.next + rebase);
		if (frame.mesh.subsets != NULL)
			frame.mesh.subsets = (MeshSubset *)((DWORD)frame.mesh.subsets + rebase);
		if (frame.mesh.indexCount != 0)
			frame.mesh.ib.Data += rebase;
		if (frame.mesh.vertexCount != 0)
			D3DResource_Register((D3DResource *)&frame.mesh.vb, m_vidMem);
	}

	if (resources != NULL)
	{
		for (DWORD i = 0; i < m_frameCount; i++)
		{
			MeshData &mesh = m_frames[i].mesh;
			for (DWORD j = 0; j < mesh.subsetCount; j++)
				mesh.subsets[j].texture = (D3DTexture *)resources->GetResource(mesh.subsets[j].textureName);
		}
	}
	return S_OK;
}

// 0x00025E70
HRESULT CMesh::Render(DWORD flags)
{
	if (m_frames != NULL)
		RenderFrame(m_frames, flags);
	return S_OK;
}

// 0x00025E90
HRESULT CMesh::RenderFrame(const MeshFrame *frame, DWORD flags)
{
	D3DMATRIX saved, world;
	D3DDevice_GetTransform(D3DTS_WORLD, &saved);
	D3DXMatrixMultiply((D3DXMATRIX *)&world, (const D3DXMATRIX *)&frame->transform, (const D3DXMATRIX *)&saved);
	D3DDevice_SetTransform(D3DTS_WORLD, &world);
	if (frame->mesh.subsetCount != 0)
		RenderMesh(&frame->mesh, flags);
	if (frame->child != NULL)
		RenderFrame(frame->child, flags);
	D3DDevice_SetTransform(D3DTS_WORLD, &saved);
	if (frame->next != NULL)
		RenderFrame(frame->next, flags);
	return S_OK;
}

// 0x00025F30
HRESULT CMesh::RenderMesh(const MeshData *mesh, DWORD flags)
{
	if (mesh->vertexCount == 0)
		return S_OK;
	D3DDevice_SetStreamSource(0, (D3DVertexBuffer *)&mesh->vb, mesh->vertexSize);
	D3DDevice_SetIndices((D3DIndexBuffer *)&mesh->ib, 0);
	if (!(flags & MESH_NO_FVF))
		D3DDevice_SetVertexShader(mesh->fvf);

	for (DWORD i = 0; i < mesh->subsetCount; i++)
	{
		const MeshSubset &subset = mesh->subsets[i];
		bool translucent = subset.material.Diffuse.a < 1.0f;
		bool draw = false;
		if (!(flags & MESH_ALPHA_ONLY) && ((flags & MESH_NO_MATERIALS) || !translucent))
			draw = true;
		if (!(flags & MESH_OPAQUE_ONLY) && !(flags & MESH_NO_MATERIALS) && translucent)
			draw = true;
		if (!draw)
			continue;

		if (!(flags & MESH_NO_MATERIALS))
			D3DDevice_SetMaterial(&subset.material);
		if (!(flags & MESH_NO_TEXTURES))
			D3DDevice_SetTexture(0, (D3DBaseTexture *)subset.texture);
		if (!RenderCallback(i, &subset, flags))
			continue;
		DWORD primitives = mesh->primType == D3DPT_TRIANGLESTRIP ? subset.indexCount - 2 : subset.indexCount / 3;
		DWORD vertices = g_primitiveVertices[mesh->primType].perPrimitive * primitives +
			g_primitiveVertices[mesh->primType].extra;
		D3DDevice_DrawIndexedVertices(mesh->primType, vertices, (const WORD *)mesh->ib.Data + subset.indexStart);
	}
	return S_OK;
}

// 0x00025BD0
bool CMesh::RenderCallback(DWORD, const MeshSubset *, DWORD)
{
	return true;
}
