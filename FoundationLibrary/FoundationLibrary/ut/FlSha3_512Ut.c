/*
	SHA3-512 unit tests.

	License:

		This is free and unencumbered software released into the public domain.

		Anyone is free to copy, modify, publish, use, compile, sell, or
		distribute this software, either in source code form or as a compiled
		binary, for any purpose, commercial or non-commercial, and by any
		means.

		In jurisdictions that recognize copyright laws, the author or authors
		of this software dedicate any and all copyright interest in the
		software to the public domain. We make this dedication for the benefit
		of the public at large and to the detriment of our heirs and
		successors. We intend this dedication to be an overt act of
		relinquishment in perpetuity of all present and future rights to this
		software under copyright law.

		THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
		EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
		MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
		IN NO EVENT SHALL THE AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR
		OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
		ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
		OTHER DEALINGS IN THE SOFTWARE.

	Description:

		Unit tests for FlSha3_512CreateHash, FlSha3_512HashData and
		FlSha3_512FinishHash.

		Reference digests were obtained independently of this implementation.
		The digests of "", "abc", the 448-bit and 896-bit messages and one
		million 'a' characters are the published SHA3-512 test vectors for
		FIPS 202, as listed at https://www.di-mgt.com.au/sha_testvectors.html.
		All other digests were computed with the Keccak team's public domain
		reference implementation (XKCP, Standalone/CompactFIPS202/C/
		Keccak-readable-and-compact.c), which reproduces every one of the
		published vectors. certutil and the .NET Framework could not be used
		as they are for the other hashes, because neither implements SHA-3 on
		Windows 10.

		The pattern inputs are the bytes 0x00, 0x01, 0x02, ... with byte i
		equal to i modulo 256.
*/

#include "FlUt.h"
#include "../include/FlSha3_512.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FL_SHA3_512_UT_64_KIB_SIZE 65536
#define FL_SHA3_512_UT_MILLION_A_SIZE 1000000
#define FL_SHA3_512_UT_MILLION_A_CHUNK_BUFFER_SIZE 1000
// Size of the multi-block pattern used by the streaming and alignment tests. It spans more than
// three blocks and is not smaller than the longest pattern in FlSha3_512UtPatternVectors.
#define FL_SHA3_512_UT_MULTI_BLOCK_PATTERN_SIZE 228
// The largest input misalignment tested, in bytes.
#define FL_SHA3_512_UT_MAX_MISALIGNMENT 15
// Number of guard bytes on each side of the digest buffer, and their value.
#define FL_SHA3_512_UT_GUARD_SIZE 16
#define FL_SHA3_512_UT_GUARD_BYTE 0xA5
// Value used to fill a context before initialization.
#define FL_SHA3_512_UT_GARBAGE_BYTE 0xCC

// ---------------------------------------------------------------------------
// Expected SHA3-512 digests for known inputs.
// ---------------------------------------------------------------------------

// SHA3-512("") = a69f73cca23a9ac5c8b567dc185a756e97c982164fe25859e0d1dcc1475c80a615b2123af1f5f94c11e3e9402c3ac558f500199d95b6d3e301758586281dcd26  (published vector)
static const uint8_t FL_SHA3_512_UT_EXPECTED_EMPTY[FL_SHA3_512_DIGEST_SIZE] =
{
	0xA6, 0x9F, 0x73, 0xCC, 0xA2, 0x3A, 0x9A, 0xC5,
	0xC8, 0xB5, 0x67, 0xDC, 0x18, 0x5A, 0x75, 0x6E,
	0x97, 0xC9, 0x82, 0x16, 0x4F, 0xE2, 0x58, 0x59,
	0xE0, 0xD1, 0xDC, 0xC1, 0x47, 0x5C, 0x80, 0xA6,
	0x15, 0xB2, 0x12, 0x3A, 0xF1, 0xF5, 0xF9, 0x4C,
	0x11, 0xE3, 0xE9, 0x40, 0x2C, 0x3A, 0xC5, 0x58,
	0xF5, 0x00, 0x19, 0x9D, 0x95, 0xB6, 0xD3, 0xE3,
	0x01, 0x75, 0x85, 0x86, 0x28, 0x1D, 0xCD, 0x26
};

// SHA3-512("The quick brown fox jumps over the lazy dog")
static const uint8_t FL_SHA3_512_UT_EXPECTED_QUICK_BROWN_FOX[FL_SHA3_512_DIGEST_SIZE] =
{
	0x01, 0xDE, 0xDD, 0x5D, 0xE4, 0xEF, 0x14, 0x64,
	0x24, 0x45, 0xBA, 0x5F, 0x5B, 0x97, 0xC1, 0x5E,
	0x47, 0xB9, 0xAD, 0x93, 0x13, 0x26, 0xE4, 0xB0,
	0x72, 0x7C, 0xD9, 0x4C, 0xEF, 0xC4, 0x4F, 0xFF,
	0x23, 0xF0, 0x7B, 0xF5, 0x43, 0x13, 0x99, 0x39,
	0xB4, 0x91, 0x28, 0xCA, 0xF4, 0x36, 0xDC, 0x1B,
	0xDE, 0xE5, 0x4F, 0xCB, 0x24, 0x02, 0x3A, 0x08,
	0xD9, 0x40, 0x3F, 0x9B, 0x4B, 0xF0, 0xD4, 0x50
};

// SHA3-512("Hello world")
static const uint8_t FL_SHA3_512_UT_EXPECTED_HELLO_WORLD[FL_SHA3_512_DIGEST_SIZE] =
{
	0xE2, 0xE1, 0xC9, 0xE5, 0x22, 0xEF, 0xB2, 0x49,
	0x5A, 0x17, 0x84, 0x34, 0xC8, 0xBB, 0x8F, 0x11,
	0x00, 0x0C, 0xA2, 0x3F, 0x1F, 0xD6, 0x79, 0x05,
	0x8B, 0x7D, 0x7E, 0x14, 0x1F, 0x0C, 0xF3, 0x43,
	0x3F, 0x94, 0xFC, 0x42, 0x7E, 0xC0, 0xB9, 0xBE,
	0xBB, 0x12, 0xF3, 0x27, 0xA3, 0x24, 0x00, 0x21,
	0x05, 0x3D, 0xB6, 0x09, 0x11, 0x96, 0x57, 0x6D,
	0x5E, 0x6D, 0x9B, 0xD8, 0xFA, 0xC7, 0x1C, 0x0C
};

// SHA3-512("a")
static const uint8_t FL_SHA3_512_UT_EXPECTED_BYTE_A[FL_SHA3_512_DIGEST_SIZE] =
{
	0x69, 0x7F, 0x2D, 0x85, 0x61, 0x72, 0xCB, 0x83,
	0x09, 0xD6, 0xB8, 0xB9, 0x7D, 0xAC, 0x4D, 0xE3,
	0x44, 0xB5, 0x49, 0xD4, 0xDE, 0xE6, 0x1E, 0xDF,
	0xB4, 0x96, 0x2D, 0x86, 0x98, 0xB7, 0xFA, 0x80,
	0x3F, 0x4F, 0x93, 0xFF, 0x24, 0x39, 0x35, 0x86,
	0xE2, 0x8B, 0x5B, 0x95, 0x7A, 0xC3, 0xD1, 0xD3,
	0x69, 0x42, 0x0C, 0xE5, 0x33, 0x32, 0x71, 0x2F,
	0x99, 0x7B, 0xD3, 0x36, 0xD0, 0x9A, 0xB0, 0x2A
};

// SHA3-512("abc") = b751850b1a57168a5693cd924b6b096e08f621827444f70d884f5d0240d2712e10e116e9192af3c91a7ec57647e3934057340b4cf408d5a56592f8274eec53f0  (published vector)
static const uint8_t FL_SHA3_512_UT_EXPECTED_ABC[FL_SHA3_512_DIGEST_SIZE] =
{
	0xB7, 0x51, 0x85, 0x0B, 0x1A, 0x57, 0x16, 0x8A,
	0x56, 0x93, 0xCD, 0x92, 0x4B, 0x6B, 0x09, 0x6E,
	0x08, 0xF6, 0x21, 0x82, 0x74, 0x44, 0xF7, 0x0D,
	0x88, 0x4F, 0x5D, 0x02, 0x40, 0xD2, 0x71, 0x2E,
	0x10, 0xE1, 0x16, 0xE9, 0x19, 0x2A, 0xF3, 0xC9,
	0x1A, 0x7E, 0xC5, 0x76, 0x47, 0xE3, 0x93, 0x40,
	0x57, 0x34, 0x0B, 0x4C, 0xF4, 0x08, 0xD5, 0xA5,
	0x65, 0x92, 0xF8, 0x27, 0x4E, 0xEC, 0x53, 0xF0
};

// SHA3-512("123456789")
static const uint8_t FL_SHA3_512_UT_EXPECTED_123456789[FL_SHA3_512_DIGEST_SIZE] =
{
	0xE1, 0xE4, 0x4D, 0x20, 0x55, 0x6E, 0x97, 0xA1,
	0x80, 0xB6, 0xDD, 0x3E, 0xD7, 0xAE, 0x5C, 0x46,
	0x5C, 0xAF, 0xD5, 0x53, 0xFA, 0x87, 0x47, 0xDC,
	0xA0, 0x38, 0xFB, 0x95, 0x63, 0x5B, 0x77, 0xA3,
	0x73, 0x18, 0xF7, 0xDD, 0xF7, 0xAE, 0xC1, 0xF6,
	0xC3, 0xC1, 0x4B, 0xB1, 0x60, 0xBA, 0x24, 0x97,
	0x00, 0x7D, 0xEC, 0xF3, 0x8D, 0xD3, 0x61, 0xCA,
	0xB1, 0x99, 0xE3, 0xB8, 0xC8, 0xFE, 0x1F, 0x5C
};

// SHA3-512("abcdefghijklmnopqrstuvwxyz")
static const uint8_t FL_SHA3_512_UT_EXPECTED_LOWERCASE_ALPHABET[FL_SHA3_512_DIGEST_SIZE] =
{
	0xAF, 0x32, 0x8D, 0x17, 0xFA, 0x28, 0x75, 0x3A,
	0x3C, 0x9F, 0x5C, 0xB7, 0x2E, 0x37, 0x6B, 0x90,
	0x44, 0x0B, 0x96, 0xF0, 0x28, 0x9E, 0x57, 0x03,
	0xB7, 0x29, 0x32, 0x4A, 0x97, 0x5A, 0xB3, 0x84,
	0xED, 0xA5, 0x65, 0xFC, 0x92, 0xAA, 0xDE, 0xD1,
	0x43, 0x66, 0x99, 0x00, 0xD7, 0x61, 0x86, 0x16,
	0x87, 0xAC, 0xDC, 0x0A, 0x5F, 0xFA, 0x35, 0x8B,
	0xD0, 0x57, 0x1A, 0xAA, 0xD8, 0x0A, 0xCA, 0x68
};

// SHA3-512("Test data of Santtu S. Nyman")
static const uint8_t FL_SHA3_512_UT_EXPECTED_SANTTU_TEST_DATA[FL_SHA3_512_DIGEST_SIZE] =
{
	0xE8, 0xFD, 0x47, 0xCD, 0xE0, 0x89, 0x59, 0xDA,
	0xA3, 0x41, 0xA8, 0x3F, 0x15, 0x66, 0xA5, 0xAB,
	0x2B, 0xEE, 0x5F, 0xE8, 0x14, 0x26, 0xF8, 0x4A,
	0x9A, 0xE9, 0xD8, 0x9E, 0x4A, 0xF7, 0x67, 0xE4,
	0xE8, 0xF7, 0xB3, 0xF4, 0x71, 0xD1, 0xE4, 0xF3,
	0x1F, 0x3E, 0xD2, 0xA2, 0xDE, 0x6E, 0xED, 0x61,
	0x39, 0x92, 0x90, 0x37, 0x9D, 0xE3, 0x01, 0x48,
	0xC4, 0xA6, 0xC3, 0xD9, 0x38, 0x55, 0x05, 0xDA
};

// SHA3-512("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")  (published vector, 448 bits)
static const uint8_t FL_SHA3_512_UT_EXPECTED_FIPS_448_BIT[FL_SHA3_512_DIGEST_SIZE] =
{
	0x04, 0xA3, 0x71, 0xE8, 0x4E, 0xCF, 0xB5, 0xB8,
	0xB7, 0x7C, 0xB4, 0x86, 0x10, 0xFC, 0xA8, 0x18,
	0x2D, 0xD4, 0x57, 0xCE, 0x6F, 0x32, 0x6A, 0x0F,
	0xD3, 0xD7, 0xEC, 0x2F, 0x1E, 0x91, 0x63, 0x6D,
	0xEE, 0x69, 0x1F, 0xBE, 0x0C, 0x98, 0x53, 0x02,
	0xBA, 0x1B, 0x0D, 0x8D, 0xC7, 0x8C, 0x08, 0x63,
	0x46, 0xB5, 0x33, 0xB4, 0x9C, 0x03, 0x0D, 0x99,
	0xA2, 0x7D, 0xAF, 0x11, 0x39, 0xD6, 0xE7, 0x5E
};

// SHA3-512("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu")  (published vector, 896 bits)
static const uint8_t FL_SHA3_512_UT_EXPECTED_FIPS_896_BIT[FL_SHA3_512_DIGEST_SIZE] =
{
	0xAF, 0xEB, 0xB2, 0xEF, 0x54, 0x2E, 0x65, 0x79,
	0xC5, 0x0C, 0xAD, 0x06, 0xD2, 0xE5, 0x78, 0xF9,
	0xF8, 0xDD, 0x68, 0x81, 0xD7, 0xDC, 0x82, 0x4D,
	0x26, 0x36, 0x0F, 0xEE, 0xBF, 0x18, 0xA4, 0xFA,
	0x73, 0xE3, 0x26, 0x11, 0x22, 0x94, 0x8E, 0xFC,
	0xFD, 0x49, 0x2E, 0x74, 0xE8, 0x2E, 0x21, 0x89,
	0xED, 0x0F, 0xB4, 0x40, 0xD1, 0x87, 0xF3, 0x82,
	0x27, 0x0C, 0xB4, 0x55, 0xF2, 0x1D, 0xD1, 0x85
};

// SHA3-512(64 KiB of 0x00 bytes)
static const uint8_t FL_SHA3_512_UT_EXPECTED_64KIB_ZERO_BYTES[FL_SHA3_512_DIGEST_SIZE] =
{
	0xCF, 0x3B, 0xCA, 0xA8, 0xA6, 0xFA, 0xDC, 0xCD,
	0x89, 0x47, 0xEB, 0x00, 0x51, 0xCD, 0xAE, 0x88,
	0x8C, 0x28, 0x5F, 0x67, 0x77, 0xB7, 0x57, 0xB3,
	0x51, 0xC1, 0xF3, 0x84, 0xE4, 0xD3, 0x5E, 0xFC,
	0x17, 0x6D, 0xE9, 0x28, 0x31, 0x01, 0x3C, 0x34,
	0xC4, 0xD0, 0xB8, 0xAB, 0xAF, 0x5D, 0xAD, 0xC5,
	0xC5, 0x08, 0x6B, 0xE0, 0xA6, 0x83, 0x8D, 0x4E,
	0x61, 0x25, 0xC1, 0xF9, 0x07, 0xEA, 0xC1, 0xDC
};

// SHA3-512(64 KiB of 0xFF bytes)
static const uint8_t FL_SHA3_512_UT_EXPECTED_64KIB_FF_BYTES[FL_SHA3_512_DIGEST_SIZE] =
{
	0x5B, 0x17, 0x3D, 0xA5, 0x08, 0xAF, 0xBD, 0xDA,
	0xA1, 0x4C, 0xF1, 0xE3, 0x5D, 0x56, 0xEA, 0xCB,
	0x1C, 0x65, 0x0B, 0x12, 0x87, 0x9E, 0x5D, 0x26,
	0x28, 0x84, 0xA6, 0xE8, 0x53, 0x9C, 0xCF, 0x87,
	0x31, 0x30, 0x3C, 0xA7, 0x7C, 0x24, 0x74, 0x13,
	0xB5, 0xED, 0x8B, 0x7F, 0xEA, 0x9C, 0x67, 0xC6,
	0xAE, 0x2D, 0xD0, 0x84, 0x9F, 0xA6, 0xBF, 0x4C,
	0x49, 0xB1, 0x66, 0xD4, 0xD7, 0xD3, 0x51, 0x1C
};

// SHA3-512(1000000 x 'a')  (published vector)
static const uint8_t FL_SHA3_512_UT_EXPECTED_MILLION_A[FL_SHA3_512_DIGEST_SIZE] =
{
	0x3C, 0x3A, 0x87, 0x6D, 0xA1, 0x40, 0x34, 0xAB,
	0x60, 0x62, 0x7C, 0x07, 0x7B, 0xB9, 0x8F, 0x7E,
	0x12, 0x0A, 0x2A, 0x53, 0x70, 0x21, 0x2D, 0xFF,
	0xB3, 0x38, 0x5A, 0x18, 0xD4, 0xF3, 0x88, 0x59,
	0xED, 0x31, 0x1D, 0x0A, 0x9D, 0x51, 0x41, 0xCE,
	0x9C, 0xC5, 0xC6, 0x6E, 0xE6, 0x89, 0xB2, 0x66,
	0xA8, 0xAA, 0x18, 0xAC, 0xE8, 0x28, 0x2A, 0x0E,
	0x0D, 0xB5, 0x96, 0xC9, 0x0B, 0x0A, 0x7B, 0x87
};

// A pattern input length and the expected digest of the pattern of that length.
typedef struct
{
	size_t length;
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
} FlSha3_512UtPatternVector;

// Pattern lengths around the ends of the first, second and third block. When the last block
// of the message holds 71 bytes, the domain padding byte 0x06 and the final padding byte 0x80
// land in the same byte and give 0x86. When the message fills its last block exactly, the
// padding takes a whole additional block.
static const FlSha3_512UtPatternVector FlSha3_512UtPatternVectors[] =
{
	{
		1,
		{
			0x71, 0x27, 0xAA, 0xB2, 0x11, 0xF8, 0x2A, 0x18,
			0xD0, 0x6C, 0xF7, 0x57, 0x8F, 0xF4, 0x9D, 0x50,
			0x89, 0x01, 0x79, 0x44, 0x13, 0x9A, 0xA6, 0x0D,
			0x8B, 0xEE, 0x05, 0x78, 0x11, 0xA1, 0x5F, 0xB5,
			0x5A, 0x53, 0x88, 0x76, 0x00, 0xA3, 0xEC, 0xEB,
			0xA0, 0x04, 0xDE, 0x51, 0x10, 0x51, 0x39, 0xF3,
			0x25, 0x06, 0xFE, 0x5B, 0x53, 0xE1, 0x91, 0x3B,
			0xFA, 0x6B, 0x32, 0xE7, 0x16, 0xFE, 0x97, 0xDA
		}
	},
	{
		70,
		{
			0x35, 0x11, 0x64, 0xE4, 0x6D, 0xA2, 0x92, 0xFD,
			0x3D, 0x75, 0x13, 0x25, 0x45, 0x40, 0x14, 0x98,
			0xD8, 0x98, 0x3B, 0xE9, 0xD1, 0x43, 0x73, 0x2D,
			0xE2, 0xDF, 0x21, 0xFB, 0xF9, 0x75, 0xA5, 0xE2,
			0xC8, 0x15, 0x84, 0xD9, 0x0A, 0x77, 0x3D, 0x34,
			0xD7, 0x89, 0x5D, 0x4C, 0xEC, 0xE3, 0x28, 0x63,
			0x7A, 0xD2, 0xFF, 0xA9, 0x73, 0xE2, 0x1D, 0x4B,
			0x6D, 0x03, 0xF3, 0x91, 0x41, 0xCF, 0x44, 0xC8
		}
	},
	{
		71,
		{
			0x3C, 0xCC, 0x85, 0x0D, 0x53, 0xA1, 0x28, 0x7A,
			0xF7, 0xB4, 0x56, 0x0B, 0x2E, 0xF0, 0xD4, 0x3E,
			0xB5, 0xD9, 0xA8, 0x0D, 0x62, 0xA0, 0xE9, 0xCF,
			0x1D, 0xBC, 0x04, 0x01, 0x35, 0x92, 0x11, 0x04,
			0xD4, 0x39, 0x51, 0x68, 0xE9, 0x0B, 0xFC, 0x87,
			0x17, 0x73, 0xEB, 0xB3, 0x4B, 0xCA, 0x1B, 0xD6,
			0x70, 0x56, 0xE1, 0xCC, 0x7D, 0xC7, 0xA4, 0x8F,
			0xF7, 0xC3, 0x16, 0x7D, 0x38, 0x9F, 0x11, 0x7C
		}
	},
	{
		72,
		{
			0x5D, 0x63, 0xF2, 0xBB, 0xE9, 0x71, 0xA9, 0x83,
			0xAC, 0x68, 0x47, 0x48, 0x01, 0x06, 0xE4, 0xE1,
			0x26, 0x4E, 0xE3, 0xA0, 0xBE, 0xFD, 0x79, 0x95,
			0x49, 0x14, 0xE1, 0xD8, 0x6E, 0x79, 0x5B, 0x2E,
			0x18, 0x23, 0x8F, 0x12, 0xFC, 0x5E, 0x46, 0xCB,
			0x9C, 0xC7, 0x8E, 0xFD, 0xEC, 0x61, 0x0A, 0x93,
			0x64, 0x7C, 0xC0, 0x4E, 0x1C, 0x23, 0xD8, 0xCA,
			0xAA, 0x6A, 0x58, 0xC2, 0x1D, 0xD2, 0x6C, 0x07
		}
	},
	{
		73,
		{
			0x92, 0x1D, 0x9B, 0x7B, 0x2B, 0x0F, 0x30, 0x66,
			0xA1, 0x64, 0x6D, 0xBB, 0x05, 0x8C, 0x97, 0x9C,
			0xB3, 0x92, 0x5D, 0xEC, 0x0F, 0x8C, 0x26, 0x9F,
			0xAA, 0xA7, 0xF9, 0x64, 0x8E, 0x73, 0x46, 0x5A,
			0xE5, 0x5E, 0xC5, 0x27, 0x25, 0x7D, 0x5D, 0x5E,
			0x1C, 0xFD, 0xBF, 0x5D, 0x67, 0x99, 0xBE, 0xA1,
			0x00, 0x4B, 0x61, 0x86, 0xF5, 0x10, 0x8C, 0x74,
			0xE3, 0xB9, 0x2F, 0xE9, 0x24, 0x16, 0x65, 0x58
		}
	},
	{
		142,
		{
			0x64, 0xE5, 0xA4, 0xE3, 0x20, 0x97, 0xCF, 0x9E,
			0xEB, 0x81, 0x70, 0xB5, 0x82, 0x50, 0x3A, 0xF0,
			0x20, 0x07, 0x6F, 0x28, 0x56, 0xD7, 0xE6, 0x7C,
			0x0A, 0xCB, 0x4C, 0x53, 0xC5, 0xF7, 0xFC, 0xB6,
			0xBE, 0xD9, 0xE3, 0x30, 0xBC, 0xAA, 0xC7, 0xC9,
			0x22, 0x9D, 0x78, 0x75, 0xEF, 0xBE, 0x23, 0x38,
			0x77, 0xD5, 0xD3, 0xA4, 0x3A, 0x25, 0x37, 0x6E,
			0xAF, 0x78, 0x04, 0x32, 0x05, 0x99, 0x67, 0x6E
		}
	},
	{
		143,
		{
			0xEB, 0x97, 0x48, 0x30, 0x9C, 0x6B, 0x70, 0xFF,
			0xE8, 0x28, 0x20, 0x05, 0x2A, 0xD2, 0x6E, 0xA9,
			0x9F, 0x43, 0x96, 0x8D, 0x2A, 0xF3, 0x59, 0xAD,
			0xC8, 0x04, 0xB2, 0xA7, 0x67, 0x41, 0xA6, 0x2E,
			0xA8, 0xD7, 0x10, 0xF0, 0x18, 0xEA, 0x11, 0x3C,
			0x22, 0x59, 0xD0, 0xBD, 0x66, 0x87, 0xE3, 0x83,
			0x86, 0x02, 0xAE, 0x6C, 0x1D, 0xFF, 0x72, 0x7A,
			0xE9, 0x85, 0xF0, 0x59, 0x14, 0x1C, 0x72, 0x17
		}
	},
	{
		144,
		{
			0xE1, 0x95, 0x1B, 0x8B, 0xCB, 0x58, 0xCA, 0x75,
			0xA3, 0x4A, 0xF8, 0x0A, 0x7A, 0x2B, 0x76, 0x5C,
			0xAD, 0x42, 0x57, 0xFE, 0x38, 0x3A, 0x79, 0xB5,
			0x5B, 0xF2, 0x1F, 0x18, 0x0B, 0x75, 0xF6, 0xE5,
			0xB0, 0x8F, 0x09, 0x59, 0x88, 0x51, 0xEE, 0xEA,
			0x7D, 0x13, 0x48, 0x63, 0x87, 0x61, 0x8D, 0x6C,
			0x6B, 0xF8, 0x8C, 0xF2, 0x3C, 0x00, 0x88, 0xA3,
			0xF7, 0x83, 0xF5, 0x9A, 0x06, 0xD6, 0x04, 0x93
		}
	},
	{
		145,
		{
			0x1A, 0xBE, 0xC6, 0x2D, 0xCE, 0x93, 0xA6, 0x77,
			0x5C, 0xD2, 0xEC, 0x00, 0x98, 0xD7, 0x26, 0x46,
			0x76, 0xA2, 0x1E, 0x64, 0x4C, 0x7C, 0x1B, 0x80,
			0x58, 0x0C, 0x30, 0x5C, 0xFD, 0xE3, 0x1B, 0x7D,
			0x58, 0x48, 0xC6, 0x3A, 0xF4, 0xD0, 0xE7, 0xCF,
			0xED, 0xA2, 0xE5, 0x07, 0x6A, 0x32, 0xDB, 0xD6,
			0x32, 0x66, 0x5F, 0xBB, 0x1E, 0x7F, 0x06, 0x65,
			0x1B, 0x2E, 0xD4, 0xD7, 0x34, 0x1A, 0xC8, 0x44
		}
	},
	{
		215,
		{
			0x5C, 0x68, 0xED, 0xCE, 0xC7, 0xF6, 0x1F, 0x64,
			0x47, 0x0C, 0x42, 0x08, 0x6F, 0x2D, 0x61, 0x07,
			0xFA, 0xB4, 0x21, 0xBF, 0xEE, 0x6E, 0xB1, 0x7F,
			0xFB, 0x63, 0x39, 0xF9, 0xE0, 0x2C, 0x4A, 0x0E,
			0xEB, 0x0D, 0x39, 0xFF, 0xD0, 0xE5, 0xA3, 0xCD,
			0x35, 0x45, 0x6D, 0x61, 0xDE, 0x22, 0xBB, 0x64,
			0xC2, 0xBA, 0x87, 0xCA, 0xC5, 0x64, 0xAE, 0x49,
			0x47, 0x2D, 0x54, 0x15, 0x58, 0x66, 0x2E, 0x3F
		}
	},
	{
		216,
		{
			0x84, 0xB0, 0xD2, 0x5E, 0x74, 0x61, 0x27, 0x68,
			0x6F, 0xB4, 0x71, 0xB0, 0xF4, 0x2C, 0xE1, 0xDA,
			0x91, 0x02, 0x92, 0x11, 0x47, 0x57, 0xCA, 0xFB,
			0x8D, 0x3F, 0x82, 0x08, 0x04, 0xD2, 0xDF, 0xEE,
			0x92, 0x22, 0xAE, 0x80, 0x78, 0x44, 0x40, 0x5B,
			0x72, 0xED, 0x16, 0x7B, 0xBE, 0xEA, 0x66, 0x7C,
			0x88, 0x18, 0xBE, 0x96, 0xB4, 0xA9, 0xD7, 0x8F,
			0x65, 0xF1, 0x77, 0x1E, 0xD3, 0x1C, 0xEE, 0x24
		}
	},
	{
		217,
		{
			0xDE, 0x1D, 0xCF, 0x3C, 0xC8, 0x44, 0x4E, 0x9C,
			0x5F, 0x67, 0xC2, 0x65, 0x99, 0x56, 0x5F, 0x91,
			0xCC, 0x1B, 0xD8, 0xC0, 0xC3, 0x3B, 0x42, 0xED,
			0xA2, 0xB6, 0xF9, 0x9A, 0xA0, 0x96, 0x0C, 0x8A,
			0x44, 0x7C, 0x5F, 0xDB, 0x50, 0x09, 0xAE, 0x89,
			0x22, 0x8B, 0x32, 0xAD, 0x76, 0x54, 0xD9, 0x99,
			0x34, 0xB7, 0x68, 0xBE, 0xEF, 0x40, 0x19, 0x59,
			0x0A, 0xFF, 0x0A, 0xF2, 0xB7, 0xF5, 0xFC, 0x66
		}
	}
};

#define FL_SHA3_512_UT_PATTERN_VECTOR_COUNT (sizeof(FlSha3_512UtPatternVectors) / sizeof(FlSha3_512UtPatternVectors[0]))
// The last vector of the table is the longest one. It spans four blocks, the last of which holds only one message byte.
#define FL_SHA3_512_UT_LONGEST_PATTERN_VECTOR_INDEX (FL_SHA3_512_UT_PATTERN_VECTOR_COUNT - 1)

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// Computes the SHA3-512 of a buffer in a single call.
static void FlSha3_512UtCompute(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const void* data, _Out_writes_bytes_all_(FL_SHA3_512_DIGEST_SIZE) uint8_t* digest)
{
	FlSha3_512Context hashContext;
	FlSha3_512CreateHash(&hashContext);
	FlSha3_512HashData(&hashContext, dataSize, data);
	FlSha3_512FinishHash(&hashContext, digest);
}

// Computes the SHA3-512 of a buffer by passing it in chunks of chunkSize bytes, with a shorter last chunk.
static void FlSha3_512UtComputeInChunks(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t chunkSize, _Out_writes_bytes_all_(FL_SHA3_512_DIGEST_SIZE) uint8_t* digest)
{
	FlSha3_512Context hashContext;
	FlSha3_512CreateHash(&hashContext);
	for (size_t offset = 0; offset < dataSize; offset += chunkSize)
	{
		size_t remainingSize = dataSize - offset;
		FlSha3_512HashData(&hashContext, remainingSize < chunkSize ? remainingSize : chunkSize, data + offset);
	}
	FlSha3_512FinishHash(&hashContext, digest);
}

// Fills a buffer with the pattern in which byte i is i modulo 256.
static void FlSha3_512UtFillPattern(_In_ size_t size, _Out_writes_bytes_all_(size) uint8_t* buffer)
{
	for (size_t i = 0; i < size; i++)
	{
		buffer[i] = (uint8_t)(i & 0xFF);
	}
}

// ---------------------------------------------------------------------------
// Test cases
// ---------------------------------------------------------------------------

// SHA3-512 of empty input must equal the published reference value.
static void FlSha3_512UtEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(0, emptyData, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_EMPTY, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtEmptyInput");

	// Finishing directly after initialization is also the digest of empty input.
	FlSha3_512Context hashContext;
	FlSha3_512CreateHash(&hashContext);
	FlSha3_512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_EMPTY, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtEmptyInput_NoHashDataCall");
}

// SHA3-512("The quick brown fox jumps over the lazy dog").
static void FlSha3_512UtQuickBrownFox(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtQuickBrownFox");
}

// SHA3-512("Hello world").
static void FlSha3_512UtHelloWorld(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Hello world";
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_HELLO_WORLD, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtHelloWorld");
}

// SHA3-512("a").
static void FlSha3_512UtSingleByteA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = { 'a' };
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data), data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_BYTE_A, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtSingleByteA");
}

// SHA3-512("abc"), a published reference value.
static void FlSha3_512UtStringAbc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_ABC, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtStringAbc");
}

// SHA3-512("123456789").
static void FlSha3_512UtDigitString(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "123456789";
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_123456789, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtDigitString");
}

// SHA3-512("abcdefghijklmnopqrstuvwxyz").
static void FlSha3_512UtLowercaseAlphabet(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghijklmnopqrstuvwxyz";
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_LOWERCASE_ALPHABET, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtLowercaseAlphabet");
}

// SHA3-512("Test data of Santtu S. Nyman").
static void FlSha3_512UtSanttuTestData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Test data of Santtu S. Nyman";
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_SANTTU_TEST_DATA, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtSanttuTestData");
}

// SHA3-512(64 KiB of 0x00 bytes), fed one byte at a time.
static void FlSha3_512Ut64KiBZeroBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t zeroByte = 0x00;
	FlSha3_512Context hashContext;
	FlSha3_512CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA3_512_UT_64_KIB_SIZE; i++)
	{
		FlSha3_512HashData(&hashContext, 1, &zeroByte);
	}
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512Ut64KiBZeroBytes");
}

// SHA3-512(64 KiB of 0xFF bytes), fed one byte at a time.
static void FlSha3_512Ut64KiBFfBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t ffByte = 0xFF;
	FlSha3_512Context hashContext;
	FlSha3_512CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA3_512_UT_64_KIB_SIZE; i++)
	{
		FlSha3_512HashData(&hashContext, 1, &ffByte);
	}
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512Ut64KiBFfBytes");
}

// Feeding data in multiple chunks must produce the same digest as a single call.
static void FlSha3_512UtStreamingEquality(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t wholeDigest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, wholeDigest);
	FL_UT_CHECK(memcmp(wholeDigest, FL_SHA3_512_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtStreamingEquality_Whole");

	// Split 1 + remainder.
	{
		FlSha3_512Context hashContext;
		FlSha3_512CreateHash(&hashContext);
		FlSha3_512HashData(&hashContext, 1, data);
		FlSha3_512HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtStreamingEquality_1_rest");
	}

	// Split at midpoint.
	{
		size_t midpoint = (sizeof(data) - 1) / 2;
		FlSha3_512Context hashContext;
		FlSha3_512CreateHash(&hashContext);
		FlSha3_512HashData(&hashContext, midpoint, data);
		FlSha3_512HashData(&hashContext, sizeof(data) - 1 - midpoint, data + midpoint);
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtStreamingEquality_mid");
	}

	// One byte at a time.
	{
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtStreamingEquality_1x43");
	}

	// Split at every possible position within a short input.
	{
		static const uint8_t shortData[] = "abcd";
		uint8_t expectedShort[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512UtCompute(sizeof(shortData) - 1, shortData, expectedShort);
		int allSplitsMatch = 1;
		for (size_t n = sizeof(shortData) - 1, splitAt = 1; splitAt < n; splitAt++)
		{
			FlSha3_512Context hashContext;
			FlSha3_512CreateHash(&hashContext);
			FlSha3_512HashData(&hashContext, splitAt, shortData);
			FlSha3_512HashData(&hashContext, n - splitAt, shortData + splitAt);
			uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
			FlSha3_512FinishHash(&hashContext, digest);
			if (memcmp(digest, expectedShort, FL_SHA3_512_DIGEST_SIZE) != 0)
			{
				allSplitsMatch = 0;
				break;
			}
		}
		FL_UT_CHECK(allSplitsMatch, "FlSha3_512UtStreamingEquality_AllSplits");
	}
}

// Passing a zero-length chunk must not alter the digest.
static void FlSha3_512UtZeroLengthChunkNoEffect(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";

	// Zero-length call before actual data.
	{
		FlSha3_512Context hashContext;
		FlSha3_512CreateHash(&hashContext);
		FlSha3_512HashData(&hashContext, 0, data);
		FlSha3_512HashData(&hashContext, sizeof(data) - 1, data);
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_ABC, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtZeroLengthChunkNoEffect_Before");
	}

	// Zero-length call after actual data.
	{
		FlSha3_512Context hashContext;
		FlSha3_512CreateHash(&hashContext);
		FlSha3_512HashData(&hashContext, sizeof(data) - 1, data);
		FlSha3_512HashData(&hashContext, 0, data);
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_ABC, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtZeroLengthChunkNoEffect_After");
	}

	// Zero-length call in the middle of actual data.
	{
		FlSha3_512Context hashContext;
		FlSha3_512CreateHash(&hashContext);
		FlSha3_512HashData(&hashContext, 1, data);
		FlSha3_512HashData(&hashContext, 0, data);
		FlSha3_512HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_ABC, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtZeroLengthChunkNoEffect_Middle");
	}

	// Zero-length call exactly at a block boundary, where no partial block is pending but blocks have been processed.
	{
		uint8_t pattern[FL_SHA3_512_UT_MULTI_BLOCK_PATTERN_SIZE];
		FlSha3_512UtFillPattern(sizeof(pattern), pattern);
		const FlSha3_512UtPatternVector* vector = &FlSha3_512UtPatternVectors[FL_SHA3_512_UT_LONGEST_PATTERN_VECTOR_INDEX];
		FlSha3_512Context hashContext;
		FlSha3_512CreateHash(&hashContext);
		FlSha3_512HashData(&hashContext, FL_SHA3_512_BLOCK_SIZE, pattern);
		FlSha3_512HashData(&hashContext, 0, pattern + FL_SHA3_512_BLOCK_SIZE);
		FlSha3_512HashData(&hashContext, vector->length - FL_SHA3_512_BLOCK_SIZE, pattern + FL_SHA3_512_BLOCK_SIZE);
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtZeroLengthChunkNoEffect_BlockBoundary");
	}
}

// Same input must always produce the same digest (no hidden mutable state).
static void FlSha3_512UtDeterminism(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t firstDigest[FL_SHA3_512_DIGEST_SIZE];
	uint8_t secondDigest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, firstDigest);
	FlSha3_512UtCompute(sizeof(data) - 1, data, secondDigest);
	FL_UT_CHECK(memcmp(firstDigest, secondDigest, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtDeterminism");
}

// Two known-distinct inputs must produce different digests.
static void FlSha3_512UtDifferentInputsDifferentOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = { 'a' };
	static const uint8_t dataB[] = { 'b' };
	uint8_t digestA[FL_SHA3_512_DIGEST_SIZE];
	uint8_t digestB[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(dataA), dataA, digestA);
	FlSha3_512UtCompute(sizeof(dataB), dataB, digestB);
	FL_UT_CHECK(memcmp(digestA, digestB, FL_SHA3_512_DIGEST_SIZE) != 0, "FlSha3_512UtDifferentInputsDifferentOutput_1byte");

	static const uint8_t dataC[] = "abc";
	static const uint8_t dataD[] = "cba";
	uint8_t digestC[FL_SHA3_512_DIGEST_SIZE];
	uint8_t digestD[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(dataC) - 1, dataC, digestC);
	FlSha3_512UtCompute(sizeof(dataD) - 1, dataD, digestD);
	FL_UT_CHECK(memcmp(digestC, digestD, FL_SHA3_512_DIGEST_SIZE) != 0, "FlSha3_512UtDifferentInputsDifferentOutput_Reversed");

	// Inputs that differ only in length, where the extra bytes are zeros. SHA-3 does not encode the
	// length, so this relies on the padding marking where the message ends.
	static const uint8_t zeroBytes[2] = { 0x00, 0x00 };
	uint8_t digestOneZero[FL_SHA3_512_DIGEST_SIZE];
	uint8_t digestTwoZeros[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(1, zeroBytes, digestOneZero);
	FlSha3_512UtCompute(2, zeroBytes, digestTwoZeros);
	FL_UT_CHECK(memcmp(digestOneZero, digestTwoZeros, FL_SHA3_512_DIGEST_SIZE) != 0, "FlSha3_512UtDifferentInputsDifferentOutput_LengthOnly");
}

// Two interleaved SHA3-512 computations must not interfere with each other.
static void FlSha3_512UtContextIsolation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = "abc";
	static const uint8_t dataB[] = "123";
	uint8_t expectedA[FL_SHA3_512_DIGEST_SIZE];
	uint8_t expectedB[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(dataA) - 1, dataA, expectedA);
	FlSha3_512UtCompute(sizeof(dataB) - 1, dataB, expectedB);

	// Interleave byte-by-byte updates to both contexts.
	FlSha3_512Context hashContextA;
	FlSha3_512Context hashContextB;
	FlSha3_512CreateHash(&hashContextA);
	FlSha3_512CreateHash(&hashContextB);
	for (size_t n = sizeof(dataA) - 1, i = 0; i < n; i++)
	{
		FlSha3_512HashData(&hashContextA, 1, dataA + i);
		FlSha3_512HashData(&hashContextB, 1, dataB + i);
	}

	uint8_t digestA[FL_SHA3_512_DIGEST_SIZE];
	uint8_t digestB[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512FinishHash(&hashContextA, digestA);
	FlSha3_512FinishHash(&hashContextB, digestB);
	FL_UT_CHECK(memcmp(digestA, expectedA, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtContextIsolation_A");
	FL_UT_CHECK(memcmp(digestB, expectedB, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtContextIsolation_B");
	FL_UT_CHECK(memcmp(digestA, FL_SHA3_512_UT_EXPECTED_ABC, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtContextIsolation_A_Reference");
}

// The published 896-bit (112-byte) message. It spans two 72-byte blocks, and its padding fits in the second one.
static void FlSha3_512UtFips896BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_FIPS_896_BIT, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtFips896BitMessage");
	FlSha3_512UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_FIPS_896_BIT, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtFips896BitMessage_ByteByByte");
}

// The published 448-bit (56-byte) message. It fits in one 72-byte block together with its padding.
static void FlSha3_512UtFips448BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_FIPS_448_BIT, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtFips448BitMessage");
}

// One million 'a' characters (published vector), fed in chunks of uneven sizes so that the
// partial block and full block paths of FlSha3_512HashData alternate.
static void FlSha3_512UtMillionA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t chunkSizes[] = { 1, 71, 72, 73, 1000, 333, 143, 144, 7 };
	uint8_t chunkBuffer[FL_SHA3_512_UT_MILLION_A_CHUNK_BUFFER_SIZE];
	memset(chunkBuffer, 'a', sizeof(chunkBuffer));

	FlSha3_512Context hashContext;
	FlSha3_512CreateHash(&hashContext);
	size_t hashedSize = 0;
	size_t chunkSizeIndex = 0;
	while (hashedSize < FL_SHA3_512_UT_MILLION_A_SIZE)
	{
		size_t chunkSize = chunkSizes[chunkSizeIndex];
		chunkSizeIndex = (chunkSizeIndex + 1) % (sizeof(chunkSizes) / sizeof(chunkSizes[0]));
		if (chunkSize > sizeof(chunkBuffer))
		{
			chunkSize = sizeof(chunkBuffer);
		}
		if (chunkSize > FL_SHA3_512_UT_MILLION_A_SIZE - hashedSize)
		{
			chunkSize = FL_SHA3_512_UT_MILLION_A_SIZE - hashedSize;
		}
		FlSha3_512HashData(&hashContext, chunkSize, chunkBuffer);
		hashedSize += chunkSize;
	}
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_MILLION_A, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtMillionA");
}

// Pattern inputs whose lengths are around the block boundaries, hashed in one call and one byte at a time.
static void FlSha3_512UtPaddingBoundaries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA3_512_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha3_512UtFillPattern(sizeof(pattern), pattern);
	for (size_t i = 0; i < FL_SHA3_512_UT_PATTERN_VECTOR_COUNT; i++)
	{
		const FlSha3_512UtPatternVector* vector = &FlSha3_512UtPatternVectors[i];
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512UtCompute(vector->length, pattern, digest);
		if (memcmp(digest, vector->digest, FL_SHA3_512_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (single call)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtPaddingBoundaries_SingleCall");
		FlSha3_512UtComputeInChunks(vector->length, pattern, 1, digest);
		if (memcmp(digest, vector->digest, FL_SHA3_512_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (byte by byte)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtPaddingBoundaries_ByteByByte");
	}
}

// A multi-block input split in every possible way into two and three chunks, and in fixed
// chunk sizes, must give the same digest as a single call.
static void FlSha3_512UtStreamingAllSplitsMultiBlock(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA3_512_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha3_512UtFillPattern(sizeof(pattern), pattern);
	uint8_t wholeDigest[FL_SHA3_512_DIGEST_SIZE];
	FlSha3_512UtCompute(sizeof(pattern), pattern, wholeDigest);

	// Every two-way split, including the empty first and last chunks.
	int allTwoWaySplitsMatch = 1;
	for (size_t splitAt = 0; splitAt <= sizeof(pattern); splitAt++)
	{
		FlSha3_512Context hashContext;
		FlSha3_512CreateHash(&hashContext);
		FlSha3_512HashData(&hashContext, splitAt, pattern);
		FlSha3_512HashData(&hashContext, sizeof(pattern) - splitAt, pattern + splitAt);
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512FinishHash(&hashContext, digest);
		if (memcmp(digest, wholeDigest, FL_SHA3_512_DIGEST_SIZE) != 0)
		{
			allTwoWaySplitsMatch = 0;
			break;
		}
	}
	FL_UT_CHECK(allTwoWaySplitsMatch, "FlSha3_512UtStreamingAllSplitsMultiBlock_TwoWay");

	// Every three-way split.
	int allThreeWaySplitsMatch = 1;
	for (size_t firstSplit = 0; firstSplit <= sizeof(pattern) && allThreeWaySplitsMatch; firstSplit++)
	{
		for (size_t secondSplit = firstSplit; secondSplit <= sizeof(pattern); secondSplit++)
		{
			FlSha3_512Context hashContext;
			FlSha3_512CreateHash(&hashContext);
			FlSha3_512HashData(&hashContext, firstSplit, pattern);
			FlSha3_512HashData(&hashContext, secondSplit - firstSplit, pattern + firstSplit);
			FlSha3_512HashData(&hashContext, sizeof(pattern) - secondSplit, pattern + secondSplit);
			uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
			FlSha3_512FinishHash(&hashContext, digest);
			if (memcmp(digest, wholeDigest, FL_SHA3_512_DIGEST_SIZE) != 0)
			{
				allThreeWaySplitsMatch = 0;
				break;
			}
		}
	}
	FL_UT_CHECK(allThreeWaySplitsMatch, "FlSha3_512UtStreamingAllSplitsMultiBlock_ThreeWay");

	// Fixed chunk sizes around the block size and the lane size.
	static const size_t chunkSizes[] = { 1, 7, 8, 71, 72, 73, 143 };
	int allChunkSizesMatch = 1;
	for (size_t n = sizeof(chunkSizes) / sizeof(chunkSizes[0]), i = 0; i < n; i++)
	{
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512UtComputeInChunks(sizeof(pattern), pattern, chunkSizes[i], digest);
		if (memcmp(digest, wholeDigest, FL_SHA3_512_DIGEST_SIZE) != 0)
		{
			printf("  chunk size %zu\n", chunkSizes[i]);
			allChunkSizesMatch = 0;
		}
	}
	FL_UT_CHECK(allChunkSizesMatch, "FlSha3_512UtStreamingAllSplitsMultiBlock_ChunkSizes");
}

// Input that is not aligned must give the same digest as aligned input. The longest pattern
// vector spans several blocks, so full blocks are read from the unaligned caller buffer.
static void FlSha3_512UtUnalignedInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const FlSha3_512UtPatternVector* vector = &FlSha3_512UtPatternVectors[FL_SHA3_512_UT_LONGEST_PATTERN_VECTOR_INDEX];
	// A uint64_t array makes the start of the buffer 8-byte aligned, so offset 0 is aligned and offsets 1 to 7 are not.
	uint64_t alignedStorage[(FL_SHA3_512_UT_MULTI_BLOCK_PATTERN_SIZE + FL_SHA3_512_UT_MAX_MISALIGNMENT + sizeof(uint64_t) - 1) / sizeof(uint64_t)];
	uint8_t* buffer = (uint8_t*)alignedStorage;
	int allOffsetsMatch = 1;
	for (size_t offset = 0; offset <= FL_SHA3_512_UT_MAX_MISALIGNMENT; offset++)
	{
		memset(alignedStorage, 0, sizeof(alignedStorage));
		FlSha3_512UtFillPattern(vector->length, buffer + offset);
		uint8_t digest[FL_SHA3_512_DIGEST_SIZE];
		FlSha3_512UtCompute(vector->length, buffer + offset, digest);
		if (memcmp(digest, vector->digest, FL_SHA3_512_DIGEST_SIZE) != 0)
		{
			printf("  input offset %zu\n", offset);
			allOffsetsMatch = 0;
		}
	}
	FL_UT_CHECK(allOffsetsMatch, "FlSha3_512UtUnalignedInput");
}

// 64 KiB inputs passed in a single call, which absorbs full blocks directly from the caller's buffer.
static void FlSha3_512UtLargeSingleCall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t* buffer = (uint8_t*)malloc(FL_SHA3_512_UT_64_KIB_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlSha3_512UtLargeSingleCall_Allocation");
	if (buffer == NULL)
	{
		return;
	}
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];

	memset(buffer, 0x00, FL_SHA3_512_UT_64_KIB_SIZE);
	FlSha3_512UtCompute(FL_SHA3_512_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtLargeSingleCall_ZeroBytes");

	memset(buffer, 0xFF, FL_SHA3_512_UT_64_KIB_SIZE);
	FlSha3_512UtCompute(FL_SHA3_512_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtLargeSingleCall_FfBytes");

	free(buffer);
}

// FlSha3_512FinishHash must write exactly FL_SHA3_512_DIGEST_SIZE bytes, also to an unaligned buffer.
static void FlSha3_512UtDigestWriteBounds(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t buffer[FL_SHA3_512_UT_GUARD_SIZE + 1 + FL_SHA3_512_DIGEST_SIZE + FL_SHA3_512_UT_GUARD_SIZE];
	for (size_t digestOffset = FL_SHA3_512_UT_GUARD_SIZE; digestOffset <= FL_SHA3_512_UT_GUARD_SIZE + 1; digestOffset++)
	{
		memset(buffer, FL_SHA3_512_UT_GUARD_BYTE, sizeof(buffer));
		FlSha3_512UtCompute(sizeof(data) - 1, data, buffer + digestOffset);
		FL_UT_CHECK(memcmp(buffer + digestOffset, FL_SHA3_512_UT_EXPECTED_ABC, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtDigestWriteBounds_Digest");
		int guardsIntact = 1;
		for (size_t i = 0; i < sizeof(buffer); i++)
		{
			int isDigestByte = i >= digestOffset && i < digestOffset + FL_SHA3_512_DIGEST_SIZE;
			if (!isDigestByte && buffer[i] != FL_SHA3_512_UT_GUARD_BYTE)
			{
				guardsIntact = 0;
			}
		}
		FL_UT_CHECK(guardsIntact, "FlSha3_512UtDigestWriteBounds_Guards");
	}
}

// A context filled with garbage before initialization, and a context reused after it has
// been finished, must both give correct digests.
static void FlSha3_512UtContextReuseAndGarbageInit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataAbc[] = "abc";
	static const uint8_t dataFox[] = "The quick brown fox jumps over the lazy dog";
	static const uint8_t dataA[] = { 'a' };
	uint8_t digest[FL_SHA3_512_DIGEST_SIZE];

	// The garbage also puts a block offset far beyond the block size into the context, which initialization must reset.
	FlSha3_512Context hashContext;
	memset(&hashContext, FL_SHA3_512_UT_GARBAGE_BYTE, sizeof(hashContext));
	FlSha3_512CreateHash(&hashContext);
	FlSha3_512HashData(&hashContext, sizeof(dataAbc) - 1, dataAbc);
	FlSha3_512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_ABC, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtContextReuseAndGarbageInit_Garbage");

	FlSha3_512CreateHash(&hashContext);
	FlSha3_512HashData(&hashContext, sizeof(dataFox) - 1, dataFox);
	FlSha3_512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtContextReuseAndGarbageInit_Reuse");

	// Reuse after a multi-block calculation that left a partial block offset and a fully mixed state in the context.
	uint8_t pattern[FL_SHA3_512_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha3_512UtFillPattern(sizeof(pattern), pattern);
	FlSha3_512CreateHash(&hashContext);
	FlSha3_512HashData(&hashContext, sizeof(pattern), pattern);
	FlSha3_512FinishHash(&hashContext, digest);
	FlSha3_512CreateHash(&hashContext);
	FlSha3_512HashData(&hashContext, sizeof(dataA), dataA);
	FlSha3_512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_512_UT_EXPECTED_BYTE_A, FL_SHA3_512_DIGEST_SIZE) == 0, "FlSha3_512UtContextReuseAndGarbageInit_ReuseAfterMultiBlock");
}

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlSha3_512UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlSha3_512UtEmptyInput);
	FL_UT_RUN_CASE(FlSha3_512UtQuickBrownFox);
	FL_UT_RUN_CASE(FlSha3_512UtHelloWorld);
	FL_UT_RUN_CASE(FlSha3_512UtSingleByteA);
	FL_UT_RUN_CASE(FlSha3_512UtStringAbc);
	FL_UT_RUN_CASE(FlSha3_512UtDigitString);
	FL_UT_RUN_CASE(FlSha3_512UtLowercaseAlphabet);
	FL_UT_RUN_CASE(FlSha3_512UtSanttuTestData);
	FL_UT_RUN_CASE(FlSha3_512Ut64KiBZeroBytes);
	FL_UT_RUN_CASE(FlSha3_512Ut64KiBFfBytes);
	FL_UT_RUN_CASE(FlSha3_512UtStreamingEquality);
	FL_UT_RUN_CASE(FlSha3_512UtZeroLengthChunkNoEffect);
	FL_UT_RUN_CASE(FlSha3_512UtDeterminism);
	FL_UT_RUN_CASE(FlSha3_512UtDifferentInputsDifferentOutput);
	FL_UT_RUN_CASE(FlSha3_512UtContextIsolation);
	FL_UT_RUN_CASE(FlSha3_512UtFips896BitMessage);
	FL_UT_RUN_CASE(FlSha3_512UtFips448BitMessage);
	FL_UT_RUN_CASE(FlSha3_512UtMillionA);
	FL_UT_RUN_CASE(FlSha3_512UtPaddingBoundaries);
	FL_UT_RUN_CASE(FlSha3_512UtStreamingAllSplitsMultiBlock);
	FL_UT_RUN_CASE(FlSha3_512UtUnalignedInput);
	FL_UT_RUN_CASE(FlSha3_512UtLargeSingleCall);
	FL_UT_RUN_CASE(FlSha3_512UtDigestWriteBounds);
	FL_UT_RUN_CASE(FlSha3_512UtContextReuseAndGarbageInit);
}
