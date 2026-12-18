// A mesh from an XBG file: a tree of frames, each with a transform and an
// optional mesh of subsets (material, texture, index range)
// (0x00025BB0-0x000260BF; the XDK sample framework's CXBMesh, as EvoX uses
// it).
#pragma once

#include "common/Platform.h"
#include "xdk/PackedResource.h"

// Render flags
#define MESH_OPAQUE_ONLY  0x01
#define MESH_ALPHA_ONLY   0x02
#define MESH_NO_MATERIALS 0x10
#define MESH_NO_TEXTURES  0x20
#define MESH_NO_FVF       0x40

struct MeshSubset               // 0x98 bytes, in the XBG
{
	D3DMATERIAL8 material;      // +0x00
	D3DTexture *texture;        // +0x44 looked up by name at load
	char textureName[64];       // +0x48
	DWORD vertexStart;          // +0x88
	DWORD vertexCount;          // +0x8C
	DWORD indexStart;           // +0x90
	DWORD indexCount;           // +0x94
};

struct MeshData                 // 0x34 bytes
{
	D3DVertexBuffer vb;         // +0x00
	DWORD vertexCount;          // +0x0C
	D3DIndexBuffer ib;          // +0x10
	DWORD indexCount;           // +0x1C
	DWORD fvf;                  // +0x20
	DWORD vertexSize;           // +0x24
	D3DPRIMITIVETYPE primType;  // +0x28
	DWORD subsetCount;          // +0x2C
	MeshSubset *subsets;        // +0x30
};

struct MeshFrame                // 0xC0 bytes
{
	D3DMATRIX transform;        // +0x00
	MeshData mesh;              // +0x40
	char name[64];              // +0x74
	MeshFrame *child;           // +0xB4
	MeshFrame *next;            // +0xB8
	DWORD pad;                  // +0xBC
};

class CMesh                     // 0x18 bytes
{
public:
	CMesh();                                                       // 0x00025BB0
	virtual ~CMesh();                                              // 0x00025BE0 (vtable 0x000818C8; the deleting
	                                                               // destructor is 0x000260A0, its tail 0x000260A7)

	// From an XBG image in memory; subset textures come from resources.
	HRESULT Create(const void *xbg, const CPackedResource *resources);   // 0x00025C80
	HRESULT Render(DWORD flags);                                   // 0x00025E70

	virtual HRESULT RenderFrame(const MeshFrame *frame, DWORD flags);    // 0x00025E90
	virtual HRESULT RenderMesh(const MeshData *mesh, DWORD flags);       // 0x00025F30
	// Called before each subset is drawn; false skips it.
	virtual bool RenderCallback(DWORD subset, const MeshSubset *data, DWORD flags);  // 0x00025BD0

	BYTE *m_sysMem;             // +0x04
	BYTE *m_vidMem;             // +0x08
	MeshFrame *m_frames;        // +0x0C
	DWORD m_frameCount;         // +0x10
	DWORD m_unknown14;          // +0x14 set to 1, never read
};
