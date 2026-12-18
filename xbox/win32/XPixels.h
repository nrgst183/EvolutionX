// Xbox pixel containers (textures and surfaces) in memory, for the Windows
// build: what their Format/Size fields say, where each mip level is, and
// conversion of a level to and from plain A8R8G8B8 rows. Xbox textures are
// swizzled (Morton order) unless their format is one of the LIN_ ones;
// DXT textures are stored as on the PC.
#pragma once

#include <xtl.h>
#include <vector>

struct EvoxPixelInfo
{
	DWORD format;       // the Xbox D3DFORMAT code (D3DFMT_*)
	UINT width, height;
	UINT levels;
	UINT bitsPerPixel;  // 4 for DXT1, 8 for DXT3/5
	bool swizzled;
	bool linear;        // LIN_ formats: texel addressing, pitch from Size
	int dxt;            // 0, or 1/3/5
	UINT pitch;         // linear: bytes per row
	bool known;         // a format this code can convert
};

// From a container's Format and Size fields.
void EvoxDescribePixels(DWORD format, DWORD size, EvoxPixelInfo *info);
void EvoxDescribeContainer(const D3DPixelContainer *container, EvoxPixelInfo *info);
// The Format and Size fields for a new texture or surface.
void EvoxEncodeFormat(DWORD xboxFormat, UINT width, UINT height, UINT levels, DWORD *format, DWORD *size);
// Bits per pixel and the kind of a format code.
void EvoxFormatTraits(DWORD xboxFormat, UINT *bitsPerPixel, bool *swizzled, bool *linear, int *dxt, bool *known);

UINT EvoxLevelWidth(const EvoxPixelInfo &info, UINT level);
UINT EvoxLevelHeight(const EvoxPixelInfo &info, UINT level);
UINT EvoxLevelPitch(const EvoxPixelInfo &info, UINT level);   // bytes per row (DXT: per row of blocks)
UINT EvoxLevelSize(const EvoxPixelInfo &info, UINT level);
UINT EvoxLevelOffset(const EvoxPixelInfo &info, UINT level);
UINT EvoxTotalSize(const EvoxPixelInfo &info);

// A level as width*height A8R8G8B8 values (DXT decompressed).
void EvoxDecodeLevel(const EvoxPixelInfo &info, UINT level, const BYTE *bits, std::vector<DWORD> &argb);
// ...and back (DXT compressed, roughly).
void EvoxEncodeLevel(const EvoxPixelInfo &info, UINT level, BYTE *bits, const DWORD *argb);
