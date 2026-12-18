// MD5 (RFC 1321). The original links the RSA reference implementation;
// this is a fresh implementation of the same algorithm, with the same
// interface. The original's functions, for reference:
//   0x000117C0 MD5Init (0x00011890 is a thunk to it)
//   0x000117F0 Encode (words to bytes), 0x00011840 Decode (bytes to words)
//   0x000118A0 MD5Transform
//   0x00012160 MD5Update, 0x00012220 MD5Final
#pragma once

#include <stddef.h>
#include <stdint.h>

struct Md5Context
{
	uint32_t state[4];
	uint32_t count[2];          // bits, low and high
	uint8_t buffer[64];
};

void Md5Init(Md5Context *context);
void Md5Update(Md5Context *context, const void *data, size_t length);
void Md5Final(uint8_t digest[16], Md5Context *context);
