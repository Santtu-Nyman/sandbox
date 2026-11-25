/*
	SHA-384 unit tests.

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

		Unit tests for FlSha384CreateHash, FlSha384HashData and FlSha384FinishHash.

		Reference digests were obtained independently of this implementation
		with two tools that agree on every input: "certutil -hashfile <file>
		SHA384" on Windows and the .NET System.Security.Cryptography.SHA384
		class. The empty-input digest comes from .NET only, because certutil
		rejects zero-length files. The digests of "", "abc", the 448-bit and
		896-bit messages and one million 'a' characters are also the values
		published for FIPS 180-4.

		The pattern inputs are the bytes 0x00, 0x01, 0x02, ... with byte i
		equal to i modulo 256.
*/

#include "FlUt.h"
#include "../include/FlSha384.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FL_SHA384_UT_64_KIB_SIZE 65536
#define FL_SHA384_UT_MILLION_A_SIZE 1000000
#define FL_SHA384_UT_MILLION_A_CHUNK_BUFFER_SIZE 1000
// Size of the multi-block pattern used by the streaming and alignment tests. It is not
// smaller than the longest pattern in FlSha384UtPatternVectors.
#define FL_SHA384_UT_MULTI_BLOCK_PATTERN_SIZE 300
// The largest input misalignment tested, in bytes.
#define FL_SHA384_UT_MAX_MISALIGNMENT 15
// Number of guard bytes on each side of the digest buffer, and their value.
#define FL_SHA384_UT_GUARD_SIZE 16
#define FL_SHA384_UT_GUARD_BYTE 0xA5
// Value used to fill a context before initialization.
#define FL_SHA384_UT_GARBAGE_BYTE 0xCC

// ---------------------------------------------------------------------------
// Expected SHA-384 digests for known inputs.
// ---------------------------------------------------------------------------

// SHA384("") = 38b060a751ac96384cd9327eb1b1e36a21fdb71114be07434c0cc7bf63f6e1da274edebfe76f65fbd51ad2f14898b95b  (FIPS 180-4)
static const uint8_t FL_SHA384_UT_EXPECTED_EMPTY[FL_SHA384_DIGEST_SIZE] =
{
	0x38, 0xB0, 0x60, 0xA7, 0x51, 0xAC, 0x96, 0x38,
	0x4C, 0xD9, 0x32, 0x7E, 0xB1, 0xB1, 0xE3, 0x6A,
	0x21, 0xFD, 0xB7, 0x11, 0x14, 0xBE, 0x07, 0x43,
	0x4C, 0x0C, 0xC7, 0xBF, 0x63, 0xF6, 0xE1, 0xDA,
	0x27, 0x4E, 0xDE, 0xBF, 0xE7, 0x6F, 0x65, 0xFB,
	0xD5, 0x1A, 0xD2, 0xF1, 0x48, 0x98, 0xB9, 0x5B
};

// SHA384("The quick brown fox jumps over the lazy dog")
static const uint8_t FL_SHA384_UT_EXPECTED_QUICK_BROWN_FOX[FL_SHA384_DIGEST_SIZE] =
{
	0xCA, 0x73, 0x7F, 0x10, 0x14, 0xA4, 0x8F, 0x4C,
	0x0B, 0x6D, 0xD4, 0x3C, 0xB1, 0x77, 0xB0, 0xAF,
	0xD9, 0xE5, 0x16, 0x93, 0x67, 0x54, 0x4C, 0x49,
	0x40, 0x11, 0xE3, 0x31, 0x7D, 0xBF, 0x9A, 0x50,
	0x9C, 0xB1, 0xE5, 0xDC, 0x1E, 0x85, 0xA9, 0x41,
	0xBB, 0xEE, 0x3D, 0x7F, 0x2A, 0xFB, 0xC9, 0xB1
};

// SHA384("Hello world")
static const uint8_t FL_SHA384_UT_EXPECTED_HELLO_WORLD[FL_SHA384_DIGEST_SIZE] =
{
	0x92, 0x03, 0xB0, 0xC4, 0x43, 0x9F, 0xD1, 0xE6,
	0xAE, 0x58, 0x78, 0x86, 0x63, 0x37, 0xB7, 0xC5,
	0x32, 0xAC, 0xD6, 0xD9, 0x26, 0x01, 0x50, 0xC8,
	0x03, 0x18, 0xE8, 0xAB, 0x8C, 0x27, 0xCE, 0x33,
	0x01, 0x89, 0xF8, 0xDF, 0x94, 0xFB, 0x89, 0x0D,
	0xF1, 0xD2, 0x98, 0xFF, 0x36, 0x06, 0x27, 0xE1
};

// SHA384("a")
static const uint8_t FL_SHA384_UT_EXPECTED_BYTE_A[FL_SHA384_DIGEST_SIZE] =
{
	0x54, 0xA5, 0x9B, 0x9F, 0x22, 0xB0, 0xB8, 0x08,
	0x80, 0xD8, 0x42, 0x7E, 0x54, 0x8B, 0x7C, 0x23,
	0xAB, 0xD8, 0x73, 0x48, 0x6E, 0x1F, 0x03, 0x5D,
	0xCE, 0x9C, 0xD6, 0x97, 0xE8, 0x51, 0x75, 0x03,
	0x3C, 0xAA, 0x88, 0xE6, 0xD5, 0x7B, 0xC3, 0x5E,
	0xFA, 0xE0, 0xB5, 0xAF, 0xD3, 0x14, 0x5F, 0x31
};

// SHA384("abc")  (FIPS 180-4)
static const uint8_t FL_SHA384_UT_EXPECTED_ABC[FL_SHA384_DIGEST_SIZE] =
{
	0xCB, 0x00, 0x75, 0x3F, 0x45, 0xA3, 0x5E, 0x8B,
	0xB5, 0xA0, 0x3D, 0x69, 0x9A, 0xC6, 0x50, 0x07,
	0x27, 0x2C, 0x32, 0xAB, 0x0E, 0xDE, 0xD1, 0x63,
	0x1A, 0x8B, 0x60, 0x5A, 0x43, 0xFF, 0x5B, 0xED,
	0x80, 0x86, 0x07, 0x2B, 0xA1, 0xE7, 0xCC, 0x23,
	0x58, 0xBA, 0xEC, 0xA1, 0x34, 0xC8, 0x25, 0xA7
};

// SHA384("123456789")
static const uint8_t FL_SHA384_UT_EXPECTED_123456789[FL_SHA384_DIGEST_SIZE] =
{
	0xEB, 0x45, 0x5D, 0x56, 0xD2, 0xC1, 0xA6, 0x9D,
	0xE6, 0x4E, 0x83, 0x20, 0x11, 0xF3, 0x39, 0x3D,
	0x45, 0xF3, 0xFA, 0x31, 0xD6, 0x84, 0x2F, 0x21,
	0xAF, 0x92, 0xD2, 0xFE, 0x46, 0x9C, 0x49, 0x9D,
	0xA5, 0xE3, 0x17, 0x98, 0x47, 0x33, 0x4A, 0x18,
	0x47, 0x9C, 0x8D, 0x1D, 0xED, 0xEA, 0x1B, 0xE3
};

// SHA384("abcdefghijklmnopqrstuvwxyz")
static const uint8_t FL_SHA384_UT_EXPECTED_LOWERCASE_ALPHABET[FL_SHA384_DIGEST_SIZE] =
{
	0xFE, 0xB6, 0x73, 0x49, 0xDF, 0x3D, 0xB6, 0xF5,
	0x92, 0x48, 0x15, 0xD6, 0xC3, 0xDC, 0x13, 0x3F,
	0x09, 0x18, 0x09, 0x21, 0x37, 0x31, 0xFE, 0x5C,
	0x7B, 0x5F, 0x49, 0x99, 0xE4, 0x63, 0x47, 0x9F,
	0xF2, 0x87, 0x7F, 0x5F, 0x29, 0x36, 0xFA, 0x63,
	0xBB, 0x43, 0x78, 0x4B, 0x12, 0xF3, 0xEB, 0xB4
};

// SHA384("Test data of Santtu S. Nyman")
static const uint8_t FL_SHA384_UT_EXPECTED_SANTTU_TEST_DATA[FL_SHA384_DIGEST_SIZE] =
{
	0x52, 0x90, 0x74, 0xF5, 0xB5, 0x38, 0xB4, 0x69,
	0xAD, 0xAB, 0x10, 0x49, 0x0C, 0xA6, 0xC6, 0x11,
	0xA2, 0x92, 0xE7, 0x85, 0x2D, 0x95, 0x24, 0x03,
	0x52, 0x70, 0x9A, 0x21, 0xC1, 0x31, 0x07, 0x90,
	0x15, 0x42, 0x51, 0xF7, 0x4A, 0x14, 0xAE, 0x89,
	0xDE, 0x1F, 0x58, 0x09, 0x49, 0x23, 0x7E, 0x97
};

// SHA384("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")  (FIPS 180-4, 448 bits)
static const uint8_t FL_SHA384_UT_EXPECTED_FIPS_448_BIT[FL_SHA384_DIGEST_SIZE] =
{
	0x33, 0x91, 0xFD, 0xDD, 0xFC, 0x8D, 0xC7, 0x39,
	0x37, 0x07, 0xA6, 0x5B, 0x1B, 0x47, 0x09, 0x39,
	0x7C, 0xF8, 0xB1, 0xD1, 0x62, 0xAF, 0x05, 0xAB,
	0xFE, 0x8F, 0x45, 0x0D, 0xE5, 0xF3, 0x6B, 0xC6,
	0xB0, 0x45, 0x5A, 0x85, 0x20, 0xBC, 0x4E, 0x6F,
	0x5F, 0xE9, 0x5B, 0x1F, 0xE3, 0xC8, 0x45, 0x2B
};

// SHA384("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu")  (FIPS 180-4, 896 bits)
static const uint8_t FL_SHA384_UT_EXPECTED_FIPS_896_BIT[FL_SHA384_DIGEST_SIZE] =
{
	0x09, 0x33, 0x0C, 0x33, 0xF7, 0x11, 0x47, 0xE8,
	0x3D, 0x19, 0x2F, 0xC7, 0x82, 0xCD, 0x1B, 0x47,
	0x53, 0x11, 0x1B, 0x17, 0x3B, 0x3B, 0x05, 0xD2,
	0x2F, 0xA0, 0x80, 0x86, 0xE3, 0xB0, 0xF7, 0x12,
	0xFC, 0xC7, 0xC7, 0x1A, 0x55, 0x7E, 0x2D, 0xB9,
	0x66, 0xC3, 0xE9, 0xFA, 0x91, 0x74, 0x60, 0x39
};

// SHA384(64 KiB of 0x00 bytes)
static const uint8_t FL_SHA384_UT_EXPECTED_64KIB_ZERO_BYTES[FL_SHA384_DIGEST_SIZE] =
{
	0x69, 0xFC, 0xA4, 0x69, 0x43, 0x11, 0x8A, 0x95,
	0x2E, 0x4F, 0x16, 0x5E, 0x12, 0x2A, 0x47, 0xF2,
	0xB7, 0xB5, 0x33, 0x6F, 0xA8, 0xFA, 0x16, 0x74,
	0xA2, 0x64, 0x37, 0xD1, 0x83, 0xA7, 0xE9, 0x47,
	0xF1, 0x5A, 0x4A, 0x0A, 0xFA, 0xBE, 0xCE, 0x6D,
	0x6B, 0x28, 0xE3, 0xC8, 0x4F, 0x60, 0xFA, 0xC2
};

// SHA384(64 KiB of 0xFF bytes)
static const uint8_t FL_SHA384_UT_EXPECTED_64KIB_FF_BYTES[FL_SHA384_DIGEST_SIZE] =
{
	0x83, 0x50, 0x8F, 0xC4, 0x2A, 0x5F, 0x05, 0x8F,
	0x7B, 0xF5, 0x3F, 0xB5, 0x29, 0x1D, 0x7C, 0xD1,
	0xCD, 0x66, 0xBD, 0x48, 0xA4, 0x0E, 0x35, 0x80,
	0xC2, 0xB7, 0xBB, 0xF6, 0x76, 0x44, 0x5C, 0xD6,
	0xD8, 0xBF, 0xE4, 0xB0, 0x67, 0x95, 0xD0, 0x39,
	0x13, 0xD2, 0x13, 0x17, 0x4C, 0xC0, 0x1F, 0xFB
};

// SHA384(1000000 x 'a')  (FIPS 180-4)
static const uint8_t FL_SHA384_UT_EXPECTED_MILLION_A[FL_SHA384_DIGEST_SIZE] =
{
	0x9D, 0x0E, 0x18, 0x09, 0x71, 0x64, 0x74, 0xCB,
	0x08, 0x6E, 0x83, 0x4E, 0x31, 0x0A, 0x4A, 0x1C,
	0xED, 0x14, 0x9E, 0x9C, 0x00, 0xF2, 0x48, 0x52,
	0x79, 0x72, 0xCE, 0xC5, 0x70, 0x4C, 0x2A, 0x5B,
	0x07, 0xB8, 0xB3, 0xDC, 0x38, 0xEC, 0xC4, 0xEB,
	0xAE, 0x97, 0xDD, 0xD8, 0x7F, 0x3D, 0x89, 0x85
};

// A pattern input length and the expected digest of the pattern of that length.
typedef struct
{
	size_t length;
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
} FlSha384UtPatternVector;

// Pattern lengths around the padding boundaries of the first and second block. A message of
// up to 111 bytes in its last block leaves room for the 0x80 byte and the 16-byte length
// field. At 112 bytes the length field spills into an additional block.
static const FlSha384UtPatternVector FlSha384UtPatternVectors[] =
{
	{
		55,
		{
			0xDC, 0xED, 0xB6, 0xB5, 0x90, 0xED, 0xB4, 0xEF,
			0xA8, 0x49, 0xC8, 0x01, 0xE6, 0xB6, 0x49, 0x06,
			0x57, 0xA5, 0xC1, 0xE6, 0x4F, 0x69, 0x26, 0x9F,
			0x5F, 0x63, 0xC9, 0x26, 0x7F, 0x62, 0x23, 0xDE,
			0x24, 0xCE, 0xA7, 0xAA, 0xA6, 0xB2, 0x67, 0xD9,
			0xBC, 0xEC, 0xC1, 0x51, 0x47, 0xB6, 0xC8, 0x75
		}
	},
	{
		56,
		{
			0x7B, 0x91, 0x32, 0xD5, 0x97, 0xB8, 0x87, 0x3A,
			0xD5, 0x5B, 0xBC, 0x30, 0xF1, 0x8E, 0xD3, 0xF2,
			0xC9, 0xF3, 0x40, 0xE7, 0xDE, 0x69, 0xFB, 0x57,
			0x74, 0x05, 0x6C, 0x71, 0xA0, 0x6D, 0x9B, 0xC2,
			0xB1, 0x41, 0x37, 0xE9, 0xE1, 0xC6, 0x8B, 0x6B,
			0x64, 0x5F, 0xED, 0x28, 0xB1, 0x88, 0x24, 0x9D
		}
	},
	{
		63,
		{
			0xDD, 0x66, 0xB5, 0x19, 0xF5, 0x1A, 0x92, 0x58,
			0x14, 0x40, 0x7A, 0x44, 0x9C, 0x60, 0xB3, 0x4C,
			0x55, 0x3D, 0x76, 0x52, 0xD4, 0x17, 0x83, 0xEE,
			0x90, 0x3A, 0x81, 0x0A, 0x4C, 0x9F, 0x83, 0x3B,
			0x81, 0x81, 0xC9, 0x1C, 0x7F, 0x12, 0x28, 0x3E,
			0xAC, 0xD6, 0xA5, 0xF8, 0xA2, 0x63, 0x9D, 0xDF
		}
	},
	{
		64,
		{
			0x9F, 0x2C, 0x9E, 0xB7, 0x11, 0x6B, 0x3D, 0x7A,
			0x4B, 0xA8, 0x4A, 0x74, 0xA4, 0xD4, 0xEF, 0xF8,
			0xA5, 0xEF, 0xCF, 0x54, 0xB6, 0xD7, 0xB6, 0x62,
			0x69, 0x3C, 0x38, 0x57, 0x79, 0x14, 0xC7, 0x3A,
			0x21, 0x47, 0x66, 0xF0, 0xA1, 0x75, 0x33, 0x9B,
			0xB0, 0x89, 0x5A, 0x86, 0x38, 0x24, 0xFC, 0x0A
		}
	},
	{
		111,
		{
			0xF5, 0xF9, 0xFE, 0x11, 0x0D, 0x80, 0x9D, 0x34,
			0x02, 0x9D, 0xE2, 0x62, 0xA0, 0x1B, 0x20, 0x83,
			0x56, 0xCA, 0xEC, 0x6E, 0x05, 0x4C, 0x7F, 0x92,
			0x6B, 0x25, 0x91, 0xF6, 0xC9, 0x78, 0x05, 0x79,
			0xD4, 0xB5, 0x9F, 0x55, 0x78, 0xC6, 0xF5, 0x31,
			0xA8, 0x4F, 0x15, 0x8A, 0x33, 0x66, 0x0C, 0xEF
		}
	},
	{
		112,
		{
			0x33, 0xBA, 0x08, 0x0E, 0xC0, 0xCC, 0xB3, 0x78,
			0xE4, 0xE9, 0x5F, 0xED, 0x3B, 0x26, 0xC2, 0x3A,
			0xA1, 0xA2, 0x80, 0x47, 0x6E, 0x00, 0x75, 0x19,
			0xEE, 0x47, 0xF6, 0x0C, 0xD9, 0xC5, 0xC8, 0xA6,
			0x5D, 0x62, 0x72, 0x59, 0xA9, 0xAA, 0x2F, 0xD3,
			0x3C, 0xA0, 0x6D, 0x3C, 0x14, 0xEE, 0x55, 0x48
		}
	},
	{
		113,
		{
			0xF1, 0x4F, 0xC7, 0x3C, 0x41, 0x92, 0x75, 0x9B,
			0x70, 0x99, 0x3D, 0xC3, 0x5F, 0xBE, 0xE1, 0x93,
			0xA6, 0x0A, 0x98, 0xDB, 0xD1, 0xF8, 0xB2, 0x42,
			0x1A, 0xFA, 0x25, 0x3D, 0xEC, 0x63, 0x01, 0x5A,
			0x0D, 0x6B, 0x75, 0xFB, 0x50, 0xF9, 0xF9, 0xA5,
			0xF7, 0xFB, 0x8E, 0x72, 0x41, 0x54, 0x06, 0x99
		}
	},
	{
		127,
		{
			0xD5, 0xFC, 0xFE, 0x2F, 0xCF, 0x6B, 0x3E, 0xF3,
			0x75, 0xED, 0xE3, 0x7C, 0x81, 0x23, 0xD9, 0xB7,
			0x80, 0x65, 0xFE, 0xCC, 0x1D, 0x55, 0x19, 0x7E,
			0x2F, 0x77, 0x21, 0xE6, 0xE9, 0xA9, 0x3D, 0x0B,
			0xA4, 0xD7, 0xFD, 0x15, 0xF9, 0xB9, 0x6D, 0xEA,
			0x27, 0x44, 0xDF, 0x24, 0x14, 0x1B, 0xA2, 0xEF
		}
	},
	{
		128,
		{
			0xCA, 0x23, 0x85, 0x77, 0x33, 0x19, 0x12, 0x45,
			0x34, 0x11, 0x1A, 0x36, 0xD0, 0x58, 0x1F, 0xC3,
			0xF0, 0x08, 0x15, 0xE9, 0x07, 0x03, 0x4B, 0x90,
			0xCF, 0xF9, 0xC3, 0xA8, 0x61, 0xE1, 0x26, 0xA7,
			0x41, 0xD5, 0xDF, 0xCF, 0xF6, 0x5A, 0x41, 0x7B,
			0x6D, 0x72, 0x96, 0x86, 0x3A, 0xC0, 0xEC, 0x17
		}
	},
	{
		129,
		{
			0xEF, 0x49, 0xAE, 0x5B, 0x9A, 0xD5, 0x14, 0x33,
			0xD0, 0x03, 0x23, 0x52, 0x8D, 0x81, 0xEA, 0x8D,
			0x2E, 0x4D, 0x2B, 0x50, 0x7D, 0xBD, 0x9F, 0x1C,
			0xB8, 0x4F, 0x95, 0x2B, 0x66, 0x24, 0x9A, 0x78,
			0x8B, 0x1C, 0x89, 0xFC, 0xDB, 0x77, 0xA0, 0xDB,
			0x9F, 0x1F, 0xEB, 0x90, 0x1D, 0x47, 0xFC, 0x73
		}
	},
	{
		239,
		{
			0x25, 0x56, 0xCF, 0x07, 0x7A, 0x78, 0x8C, 0x49,
			0xBB, 0x6D, 0x60, 0x0F, 0x4A, 0x3C, 0xEE, 0x63,
			0x5C, 0x44, 0x43, 0x83, 0x2D, 0x16, 0x9F, 0x76,
			0x15, 0x37, 0xAF, 0xEE, 0x29, 0x80, 0x74, 0x2B,
			0x9F, 0x34, 0xAF, 0xBC, 0x87, 0xF5, 0x98, 0xDD,
			0x0A, 0xED, 0xC4, 0xA8, 0x26, 0xED, 0x6A, 0x73
		}
	},
	{
		240,
		{
			0xD6, 0x47, 0x69, 0xAD, 0x58, 0xF5, 0xA3, 0x38,
			0x66, 0x9B, 0x93, 0x5F, 0x34, 0x31, 0xE5, 0xBE,
			0xF3, 0x16, 0x67, 0xD0, 0xA2, 0x43, 0x7B, 0xFF,
			0x78, 0xF1, 0xE5, 0x27, 0x50, 0x75, 0xF4, 0x34,
			0xFF, 0xF6, 0x75, 0xF9, 0x83, 0x3E, 0xA0, 0x4A,
			0xC4, 0xE5, 0xC2, 0xE2, 0xC2, 0xC9, 0x9B, 0x8C
		}
	},
	{
		241,
		{
			0x32, 0x64, 0xCA, 0xD7, 0x0D, 0x24, 0xB5, 0x3C,
			0xEC, 0x95, 0x26, 0x9B, 0x98, 0x0D, 0xAB, 0x85,
			0xA3, 0x0D, 0x24, 0xCF, 0x8B, 0xDB, 0xD6, 0x8F,
			0x0F, 0xF8, 0xA4, 0x5C, 0x62, 0x08, 0xF0, 0x57,
			0x23, 0xA4, 0xB3, 0x27, 0x0C, 0xD0, 0x95, 0xFB,
			0x8B, 0x2D, 0x9A, 0x41, 0x67, 0xFB, 0x3D, 0x3B
		}
	},
	{
		255,
		{
			0x98, 0xD7, 0xAC, 0x79, 0x6C, 0x4C, 0xFB, 0x5D,
			0x98, 0xA1, 0xC3, 0x23, 0x65, 0x6A, 0x4B, 0xE8,
			0xAF, 0xAA, 0xAD, 0x16, 0x8E, 0x5E, 0xE7, 0x2B,
			0x6B, 0x7A, 0x3F, 0xA3, 0x26, 0x04, 0x61, 0xA0,
			0x43, 0xE2, 0x72, 0x43, 0x12, 0x0D, 0x41, 0x58,
			0x4B, 0x58, 0xF1, 0xAE, 0x44, 0x63, 0x12, 0x1A
		}
	},
	{
		256,
		{
			0xFF, 0xDA, 0xEB, 0xFF, 0x65, 0xED, 0x05, 0xCF,
			0x40, 0x0F, 0x02, 0x21, 0xC4, 0xCC, 0xFB, 0x4B,
			0x21, 0x04, 0xFB, 0x6A, 0x51, 0xF8, 0x7E, 0x40,
			0xBE, 0x6C, 0x43, 0x09, 0x38, 0x6B, 0xFD, 0xEC,
			0x28, 0x92, 0xE9, 0x17, 0x9B, 0x34, 0x63, 0x23,
			0x31, 0xA5, 0x95, 0x92, 0x73, 0x7D, 0xB5, 0xC5
		}
	},
	{
		257,
		{
			0x60, 0x1C, 0xF6, 0x21, 0x22, 0x65, 0xE7, 0x35,
			0x24, 0x7E, 0x22, 0x4C, 0x5A, 0x4A, 0x32, 0x3A,
			0xCF, 0xB6, 0xCF, 0x0F, 0xBF, 0x59, 0xB1, 0x1B,
			0xD4, 0xE7, 0xBC, 0xF3, 0xE5, 0xCB, 0xA0, 0x94,
			0x89, 0xF9, 0xD0, 0xB1, 0xA5, 0xDB, 0x70, 0xD3,
			0x85, 0x68, 0x64, 0xB2, 0x2E, 0xCD, 0x18, 0x0A
		}
	}
};

#define FL_SHA384_UT_PATTERN_VECTOR_COUNT (sizeof(FlSha384UtPatternVectors) / sizeof(FlSha384UtPatternVectors[0]))
// The last vector of the table is the longest one. It spans three blocks.
#define FL_SHA384_UT_LONGEST_PATTERN_VECTOR_INDEX (FL_SHA384_UT_PATTERN_VECTOR_COUNT - 1)

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// Computes the SHA-384 of a buffer in a single call.
static void FlSha384UtCompute(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const void* data, _Out_writes_bytes_all_(FL_SHA384_DIGEST_SIZE) uint8_t* digest)
{
	FlSha384Context hashContext;
	FlSha384CreateHash(&hashContext);
	FlSha384HashData(&hashContext, dataSize, data);
	FlSha384FinishHash(&hashContext, digest);
}

// Computes the SHA-384 of a buffer by passing it in chunks of chunkSize bytes, with a shorter last chunk.
static void FlSha384UtComputeInChunks(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t chunkSize, _Out_writes_bytes_all_(FL_SHA384_DIGEST_SIZE) uint8_t* digest)
{
	FlSha384Context hashContext;
	FlSha384CreateHash(&hashContext);
	for (size_t offset = 0; offset < dataSize; offset += chunkSize)
	{
		size_t remainingSize = dataSize - offset;
		FlSha384HashData(&hashContext, remainingSize < chunkSize ? remainingSize : chunkSize, data + offset);
	}
	FlSha384FinishHash(&hashContext, digest);
}

// Fills a buffer with the pattern in which byte i is i modulo 256.
static void FlSha384UtFillPattern(_In_ size_t size, _Out_writes_bytes_all_(size) uint8_t* buffer)
{
	for (size_t i = 0; i < size; i++)
	{
		buffer[i] = (uint8_t)(i & 0xFF);
	}
}

// ---------------------------------------------------------------------------
// Test cases
// ---------------------------------------------------------------------------

// SHA-384 of empty input must equal the FIPS 180-4 reference value.
static void FlSha384UtEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(0, emptyData, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_EMPTY, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtEmptyInput");

	// Finishing directly after initialization is also the digest of empty input.
	FlSha384Context hashContext;
	FlSha384CreateHash(&hashContext);
	FlSha384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_EMPTY, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtEmptyInput_NoHashDataCall");
}

// SHA-384("The quick brown fox jumps over the lazy dog").
static void FlSha384UtQuickBrownFox(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtQuickBrownFox");
}

// SHA-384("Hello world").
static void FlSha384UtHelloWorld(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Hello world";
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_HELLO_WORLD, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtHelloWorld");
}

// SHA-384("a").
static void FlSha384UtSingleByteA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = { 'a' };
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data), data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_BYTE_A, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtSingleByteA");
}

// SHA-384("abc"), the FIPS 180-4 one-block example.
static void FlSha384UtStringAbc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_ABC, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtStringAbc");
}

// SHA-384("123456789").
static void FlSha384UtDigitString(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "123456789";
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_123456789, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtDigitString");
}

// SHA-384("abcdefghijklmnopqrstuvwxyz").
static void FlSha384UtLowercaseAlphabet(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghijklmnopqrstuvwxyz";
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_LOWERCASE_ALPHABET, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtLowercaseAlphabet");
}

// SHA-384("Test data of Santtu S. Nyman").
static void FlSha384UtSanttuTestData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Test data of Santtu S. Nyman";
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_SANTTU_TEST_DATA, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtSanttuTestData");
}

// SHA-384(64 KiB of 0x00 bytes), fed one byte at a time.
static void FlSha384Ut64KiBZeroBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t zeroByte = 0x00;
	FlSha384Context hashContext;
	FlSha384CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA384_UT_64_KIB_SIZE; i++)
	{
		FlSha384HashData(&hashContext, 1, &zeroByte);
	}
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384Ut64KiBZeroBytes");
}

// SHA-384(64 KiB of 0xFF bytes), fed one byte at a time.
static void FlSha384Ut64KiBFfBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t ffByte = 0xFF;
	FlSha384Context hashContext;
	FlSha384CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA384_UT_64_KIB_SIZE; i++)
	{
		FlSha384HashData(&hashContext, 1, &ffByte);
	}
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384Ut64KiBFfBytes");
}

// Feeding data in multiple chunks must produce the same digest as a single call.
static void FlSha384UtStreamingEquality(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t wholeDigest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, wholeDigest);
	FL_UT_CHECK(memcmp(wholeDigest, FL_SHA384_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtStreamingEquality_Whole");

	// Split 1 + remainder.
	{
		FlSha384Context hashContext;
		FlSha384CreateHash(&hashContext);
		FlSha384HashData(&hashContext, 1, data);
		FlSha384HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtStreamingEquality_1_rest");
	}

	// Split at midpoint.
	{
		size_t midpoint = (sizeof(data) - 1) / 2;
		FlSha384Context hashContext;
		FlSha384CreateHash(&hashContext);
		FlSha384HashData(&hashContext, midpoint, data);
		FlSha384HashData(&hashContext, sizeof(data) - 1 - midpoint, data + midpoint);
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtStreamingEquality_mid");
	}

	// One byte at a time.
	{
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtStreamingEquality_1x43");
	}

	// Split at every possible position within a short input.
	{
		static const uint8_t shortData[] = "abcd";
		uint8_t expectedShort[FL_SHA384_DIGEST_SIZE];
		FlSha384UtCompute(sizeof(shortData) - 1, shortData, expectedShort);
		int allSplitsMatch = 1;
		for (size_t n = sizeof(shortData) - 1, splitAt = 1; splitAt < n; splitAt++)
		{
			FlSha384Context hashContext;
			FlSha384CreateHash(&hashContext);
			FlSha384HashData(&hashContext, splitAt, shortData);
			FlSha384HashData(&hashContext, n - splitAt, shortData + splitAt);
			uint8_t digest[FL_SHA384_DIGEST_SIZE];
			FlSha384FinishHash(&hashContext, digest);
			if (memcmp(digest, expectedShort, FL_SHA384_DIGEST_SIZE) != 0)
			{
				allSplitsMatch = 0;
				break;
			}
		}
		FL_UT_CHECK(allSplitsMatch, "FlSha384UtStreamingEquality_AllSplits");
	}
}

// Passing a zero-length chunk must not alter the digest.
static void FlSha384UtZeroLengthChunkNoEffect(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";

	// Zero-length call before actual data.
	{
		FlSha384Context hashContext;
		FlSha384CreateHash(&hashContext);
		FlSha384HashData(&hashContext, 0, data);
		FlSha384HashData(&hashContext, sizeof(data) - 1, data);
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_ABC, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtZeroLengthChunkNoEffect_Before");
	}

	// Zero-length call after actual data.
	{
		FlSha384Context hashContext;
		FlSha384CreateHash(&hashContext);
		FlSha384HashData(&hashContext, sizeof(data) - 1, data);
		FlSha384HashData(&hashContext, 0, data);
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_ABC, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtZeroLengthChunkNoEffect_After");
	}

	// Zero-length call in the middle of actual data.
	{
		FlSha384Context hashContext;
		FlSha384CreateHash(&hashContext);
		FlSha384HashData(&hashContext, 1, data);
		FlSha384HashData(&hashContext, 0, data);
		FlSha384HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_ABC, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtZeroLengthChunkNoEffect_Middle");
	}

	// Zero-length call exactly at a block boundary, where the context buffer is empty but blocks have been processed.
	{
		uint8_t pattern[FL_SHA384_UT_MULTI_BLOCK_PATTERN_SIZE];
		FlSha384UtFillPattern(sizeof(pattern), pattern);
		const FlSha384UtPatternVector* vector = &FlSha384UtPatternVectors[FL_SHA384_UT_LONGEST_PATTERN_VECTOR_INDEX];
		FlSha384Context hashContext;
		FlSha384CreateHash(&hashContext);
		FlSha384HashData(&hashContext, FL_SHA384_BLOCK_SIZE, pattern);
		FlSha384HashData(&hashContext, 0, pattern + FL_SHA384_BLOCK_SIZE);
		FlSha384HashData(&hashContext, vector->length - FL_SHA384_BLOCK_SIZE, pattern + FL_SHA384_BLOCK_SIZE);
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtZeroLengthChunkNoEffect_BlockBoundary");
	}
}

// Same input must always produce the same digest (no hidden mutable state).
static void FlSha384UtDeterminism(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t firstDigest[FL_SHA384_DIGEST_SIZE];
	uint8_t secondDigest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, firstDigest);
	FlSha384UtCompute(sizeof(data) - 1, data, secondDigest);
	FL_UT_CHECK(memcmp(firstDigest, secondDigest, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtDeterminism");
}

// Two known-distinct inputs must produce different digests.
static void FlSha384UtDifferentInputsDifferentOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = { 'a' };
	static const uint8_t dataB[] = { 'b' };
	uint8_t digestA[FL_SHA384_DIGEST_SIZE];
	uint8_t digestB[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(dataA), dataA, digestA);
	FlSha384UtCompute(sizeof(dataB), dataB, digestB);
	FL_UT_CHECK(memcmp(digestA, digestB, FL_SHA384_DIGEST_SIZE) != 0, "FlSha384UtDifferentInputsDifferentOutput_1byte");

	static const uint8_t dataC[] = "abc";
	static const uint8_t dataD[] = "cba";
	uint8_t digestC[FL_SHA384_DIGEST_SIZE];
	uint8_t digestD[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(dataC) - 1, dataC, digestC);
	FlSha384UtCompute(sizeof(dataD) - 1, dataD, digestD);
	FL_UT_CHECK(memcmp(digestC, digestD, FL_SHA384_DIGEST_SIZE) != 0, "FlSha384UtDifferentInputsDifferentOutput_Reversed");

	// Inputs that differ only in length, where the extra bytes are zeros.
	static const uint8_t zeroBytes[2] = { 0x00, 0x00 };
	uint8_t digestOneZero[FL_SHA384_DIGEST_SIZE];
	uint8_t digestTwoZeros[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(1, zeroBytes, digestOneZero);
	FlSha384UtCompute(2, zeroBytes, digestTwoZeros);
	FL_UT_CHECK(memcmp(digestOneZero, digestTwoZeros, FL_SHA384_DIGEST_SIZE) != 0, "FlSha384UtDifferentInputsDifferentOutput_LengthOnly");
}

// Two interleaved SHA-384 computations must not interfere with each other.
static void FlSha384UtContextIsolation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = "abc";
	static const uint8_t dataB[] = "123";
	uint8_t expectedA[FL_SHA384_DIGEST_SIZE];
	uint8_t expectedB[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(dataA) - 1, dataA, expectedA);
	FlSha384UtCompute(sizeof(dataB) - 1, dataB, expectedB);

	// Interleave byte-by-byte updates to both contexts.
	FlSha384Context hashContextA;
	FlSha384Context hashContextB;
	FlSha384CreateHash(&hashContextA);
	FlSha384CreateHash(&hashContextB);
	for (size_t n = sizeof(dataA) - 1, i = 0; i < n; i++)
	{
		FlSha384HashData(&hashContextA, 1, dataA + i);
		FlSha384HashData(&hashContextB, 1, dataB + i);
	}

	uint8_t digestA[FL_SHA384_DIGEST_SIZE];
	uint8_t digestB[FL_SHA384_DIGEST_SIZE];
	FlSha384FinishHash(&hashContextA, digestA);
	FlSha384FinishHash(&hashContextB, digestB);
	FL_UT_CHECK(memcmp(digestA, expectedA, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtContextIsolation_A");
	FL_UT_CHECK(memcmp(digestB, expectedB, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtContextIsolation_B");
	FL_UT_CHECK(memcmp(digestA, FL_SHA384_UT_EXPECTED_ABC, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtContextIsolation_A_Reference");
}

// The FIPS 180-4 two-block example (896 bits, 112 bytes). The message fills the first block
// up to the length field, so the padding and the length go to a second block.
static void FlSha384UtFipsTwoBlockMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_FIPS_896_BIT, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtFipsTwoBlockMessage");
	FlSha384UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_FIPS_896_BIT, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtFipsTwoBlockMessage_ByteByByte");
}

// The FIPS 180-4 448-bit (56-byte) message.
static void FlSha384UtFips448BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_FIPS_448_BIT, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtFips448BitMessage");
}

// One million 'a' characters (FIPS 180-4), fed in chunks of uneven sizes so that the
// buffered and direct paths of FlSha384HashData alternate.
static void FlSha384UtMillionA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t chunkSizes[] = { 1, 127, 128, 129, 1000, 333, 255, 256, 7 };
	uint8_t chunkBuffer[FL_SHA384_UT_MILLION_A_CHUNK_BUFFER_SIZE];
	memset(chunkBuffer, 'a', sizeof(chunkBuffer));

	FlSha384Context hashContext;
	FlSha384CreateHash(&hashContext);
	size_t hashedSize = 0;
	size_t chunkSizeIndex = 0;
	while (hashedSize < FL_SHA384_UT_MILLION_A_SIZE)
	{
		size_t chunkSize = chunkSizes[chunkSizeIndex];
		chunkSizeIndex = (chunkSizeIndex + 1) % (sizeof(chunkSizes) / sizeof(chunkSizes[0]));
		if (chunkSize > sizeof(chunkBuffer))
		{
			chunkSize = sizeof(chunkBuffer);
		}
		if (chunkSize > FL_SHA384_UT_MILLION_A_SIZE - hashedSize)
		{
			chunkSize = FL_SHA384_UT_MILLION_A_SIZE - hashedSize;
		}
		FlSha384HashData(&hashContext, chunkSize, chunkBuffer);
		hashedSize += chunkSize;
	}
	uint8_t digest[FL_SHA384_DIGEST_SIZE];
	FlSha384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_MILLION_A, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtMillionA");
}

// Pattern inputs whose lengths are around the padding boundaries, hashed in one call and one byte at a time.
static void FlSha384UtPaddingBoundaries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA384_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha384UtFillPattern(sizeof(pattern), pattern);
	for (size_t i = 0; i < FL_SHA384_UT_PATTERN_VECTOR_COUNT; i++)
	{
		const FlSha384UtPatternVector* vector = &FlSha384UtPatternVectors[i];
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384UtCompute(vector->length, pattern, digest);
		if (memcmp(digest, vector->digest, FL_SHA384_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (single call)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtPaddingBoundaries_SingleCall");
		FlSha384UtComputeInChunks(vector->length, pattern, 1, digest);
		if (memcmp(digest, vector->digest, FL_SHA384_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (byte by byte)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtPaddingBoundaries_ByteByByte");
	}
}

// A multi-block input split in every possible way into two and three chunks, and in fixed
// chunk sizes, must give the same digest as a single call.
static void FlSha384UtStreamingAllSplitsMultiBlock(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA384_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha384UtFillPattern(sizeof(pattern), pattern);
	uint8_t wholeDigest[FL_SHA384_DIGEST_SIZE];
	FlSha384UtCompute(sizeof(pattern), pattern, wholeDigest);

	// Every two-way split, including the empty first and last chunks.
	int allTwoWaySplitsMatch = 1;
	for (size_t splitAt = 0; splitAt <= sizeof(pattern); splitAt++)
	{
		FlSha384Context hashContext;
		FlSha384CreateHash(&hashContext);
		FlSha384HashData(&hashContext, splitAt, pattern);
		FlSha384HashData(&hashContext, sizeof(pattern) - splitAt, pattern + splitAt);
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384FinishHash(&hashContext, digest);
		if (memcmp(digest, wholeDigest, FL_SHA384_DIGEST_SIZE) != 0)
		{
			allTwoWaySplitsMatch = 0;
			break;
		}
	}
	FL_UT_CHECK(allTwoWaySplitsMatch, "FlSha384UtStreamingAllSplitsMultiBlock_TwoWay");

	// Every three-way split.
	int allThreeWaySplitsMatch = 1;
	for (size_t firstSplit = 0; firstSplit <= sizeof(pattern) && allThreeWaySplitsMatch; firstSplit++)
	{
		for (size_t secondSplit = firstSplit; secondSplit <= sizeof(pattern); secondSplit++)
		{
			FlSha384Context hashContext;
			FlSha384CreateHash(&hashContext);
			FlSha384HashData(&hashContext, firstSplit, pattern);
			FlSha384HashData(&hashContext, secondSplit - firstSplit, pattern + firstSplit);
			FlSha384HashData(&hashContext, sizeof(pattern) - secondSplit, pattern + secondSplit);
			uint8_t digest[FL_SHA384_DIGEST_SIZE];
			FlSha384FinishHash(&hashContext, digest);
			if (memcmp(digest, wholeDigest, FL_SHA384_DIGEST_SIZE) != 0)
			{
				allThreeWaySplitsMatch = 0;
				break;
			}
		}
	}
	FL_UT_CHECK(allThreeWaySplitsMatch, "FlSha384UtStreamingAllSplitsMultiBlock_ThreeWay");

	// Fixed chunk sizes around the block size.
	static const size_t chunkSizes[] = { 1, 7, 64, 127, 128, 129, 255 };
	int allChunkSizesMatch = 1;
	for (size_t n = sizeof(chunkSizes) / sizeof(chunkSizes[0]), i = 0; i < n; i++)
	{
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384UtComputeInChunks(sizeof(pattern), pattern, chunkSizes[i], digest);
		if (memcmp(digest, wholeDigest, FL_SHA384_DIGEST_SIZE) != 0)
		{
			printf("  chunk size %zu\n", chunkSizes[i]);
			allChunkSizesMatch = 0;
		}
	}
	FL_UT_CHECK(allChunkSizesMatch, "FlSha384UtStreamingAllSplitsMultiBlock_ChunkSizes");
}

// Input that is not aligned must give the same digest as aligned input. The longest pattern
// vector spans three blocks, so full blocks are read from the unaligned caller buffer.
static void FlSha384UtUnalignedInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const FlSha384UtPatternVector* vector = &FlSha384UtPatternVectors[FL_SHA384_UT_LONGEST_PATTERN_VECTOR_INDEX];
	// A uint64_t array makes the start of the buffer 8-byte aligned, so offset 0 is aligned and offsets 1 to 7 are not.
	uint64_t alignedStorage[(FL_SHA384_UT_MULTI_BLOCK_PATTERN_SIZE + FL_SHA384_UT_MAX_MISALIGNMENT + sizeof(uint64_t) - 1) / sizeof(uint64_t)];
	uint8_t* buffer = (uint8_t*)alignedStorage;
	int allOffsetsMatch = 1;
	for (size_t offset = 0; offset <= FL_SHA384_UT_MAX_MISALIGNMENT; offset++)
	{
		memset(alignedStorage, 0, sizeof(alignedStorage));
		FlSha384UtFillPattern(vector->length, buffer + offset);
		uint8_t digest[FL_SHA384_DIGEST_SIZE];
		FlSha384UtCompute(vector->length, buffer + offset, digest);
		if (memcmp(digest, vector->digest, FL_SHA384_DIGEST_SIZE) != 0)
		{
			printf("  input offset %zu\n", offset);
			allOffsetsMatch = 0;
		}
	}
	FL_UT_CHECK(allOffsetsMatch, "FlSha384UtUnalignedInput");
}

// 64 KiB inputs passed in a single call, which processes full blocks directly from the caller's buffer.
static void FlSha384UtLargeSingleCall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t* buffer = (uint8_t*)malloc(FL_SHA384_UT_64_KIB_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlSha384UtLargeSingleCall_Allocation");
	if (buffer == NULL)
	{
		return;
	}
	uint8_t digest[FL_SHA384_DIGEST_SIZE];

	memset(buffer, 0x00, FL_SHA384_UT_64_KIB_SIZE);
	FlSha384UtCompute(FL_SHA384_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtLargeSingleCall_ZeroBytes");

	memset(buffer, 0xFF, FL_SHA384_UT_64_KIB_SIZE);
	FlSha384UtCompute(FL_SHA384_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtLargeSingleCall_FfBytes");

	free(buffer);
}

// FlSha384FinishHash must write exactly FL_SHA384_DIGEST_SIZE bytes, also to an unaligned buffer.
// The internal hash value is 64 bytes, so this also checks that its last two words are not written out.
static void FlSha384UtDigestWriteBounds(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t buffer[FL_SHA384_UT_GUARD_SIZE + 1 + FL_SHA384_DIGEST_SIZE + FL_SHA384_UT_GUARD_SIZE];
	for (size_t digestOffset = FL_SHA384_UT_GUARD_SIZE; digestOffset <= FL_SHA384_UT_GUARD_SIZE + 1; digestOffset++)
	{
		memset(buffer, FL_SHA384_UT_GUARD_BYTE, sizeof(buffer));
		FlSha384UtCompute(sizeof(data) - 1, data, buffer + digestOffset);
		FL_UT_CHECK(memcmp(buffer + digestOffset, FL_SHA384_UT_EXPECTED_ABC, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtDigestWriteBounds_Digest");
		int guardsIntact = 1;
		for (size_t i = 0; i < sizeof(buffer); i++)
		{
			int isDigestByte = i >= digestOffset && i < digestOffset + FL_SHA384_DIGEST_SIZE;
			if (!isDigestByte && buffer[i] != FL_SHA384_UT_GUARD_BYTE)
			{
				guardsIntact = 0;
			}
		}
		FL_UT_CHECK(guardsIntact, "FlSha384UtDigestWriteBounds_Guards");
	}
}

// A context filled with garbage before initialization, and a context reused after it has
// been finished, must both give correct digests.
static void FlSha384UtContextReuseAndGarbageInit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataAbc[] = "abc";
	static const uint8_t dataFox[] = "The quick brown fox jumps over the lazy dog";
	static const uint8_t dataA[] = { 'a' };
	uint8_t digest[FL_SHA384_DIGEST_SIZE];

	FlSha384Context hashContext;
	memset(&hashContext, FL_SHA384_UT_GARBAGE_BYTE, sizeof(hashContext));
	FlSha384CreateHash(&hashContext);
	FlSha384HashData(&hashContext, sizeof(dataAbc) - 1, dataAbc);
	FlSha384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_ABC, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtContextReuseAndGarbageInit_Garbage");

	FlSha384CreateHash(&hashContext);
	FlSha384HashData(&hashContext, sizeof(dataFox) - 1, dataFox);
	FlSha384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtContextReuseAndGarbageInit_Reuse");

	// Reuse after a multi-block calculation that left the padding of two blocks in the buffer.
	uint8_t pattern[FL_SHA384_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha384UtFillPattern(sizeof(pattern), pattern);
	FlSha384CreateHash(&hashContext);
	FlSha384HashData(&hashContext, sizeof(pattern), pattern);
	FlSha384FinishHash(&hashContext, digest);
	FlSha384CreateHash(&hashContext);
	FlSha384HashData(&hashContext, sizeof(dataA), dataA);
	FlSha384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA384_UT_EXPECTED_BYTE_A, FL_SHA384_DIGEST_SIZE) == 0, "FlSha384UtContextReuseAndGarbageInit_ReuseAfterMultiBlock");
}

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlSha384UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlSha384UtEmptyInput);
	FL_UT_RUN_CASE(FlSha384UtQuickBrownFox);
	FL_UT_RUN_CASE(FlSha384UtHelloWorld);
	FL_UT_RUN_CASE(FlSha384UtSingleByteA);
	FL_UT_RUN_CASE(FlSha384UtStringAbc);
	FL_UT_RUN_CASE(FlSha384UtDigitString);
	FL_UT_RUN_CASE(FlSha384UtLowercaseAlphabet);
	FL_UT_RUN_CASE(FlSha384UtSanttuTestData);
	FL_UT_RUN_CASE(FlSha384Ut64KiBZeroBytes);
	FL_UT_RUN_CASE(FlSha384Ut64KiBFfBytes);
	FL_UT_RUN_CASE(FlSha384UtStreamingEquality);
	FL_UT_RUN_CASE(FlSha384UtZeroLengthChunkNoEffect);
	FL_UT_RUN_CASE(FlSha384UtDeterminism);
	FL_UT_RUN_CASE(FlSha384UtDifferentInputsDifferentOutput);
	FL_UT_RUN_CASE(FlSha384UtContextIsolation);
	FL_UT_RUN_CASE(FlSha384UtFipsTwoBlockMessage);
	FL_UT_RUN_CASE(FlSha384UtFips448BitMessage);
	FL_UT_RUN_CASE(FlSha384UtMillionA);
	FL_UT_RUN_CASE(FlSha384UtPaddingBoundaries);
	FL_UT_RUN_CASE(FlSha384UtStreamingAllSplitsMultiBlock);
	FL_UT_RUN_CASE(FlSha384UtUnalignedInput);
	FL_UT_RUN_CASE(FlSha384UtLargeSingleCall);
	FL_UT_RUN_CASE(FlSha384UtDigestWriteBounds);
	FL_UT_RUN_CASE(FlSha384UtContextReuseAndGarbageInit);
}
