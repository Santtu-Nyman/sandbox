/*
	SHA3-384 unit tests.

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

		Unit tests for FlSha3_384CreateHash, FlSha3_384HashData and
		FlSha3_384FinishHash.

		Reference digests were obtained independently of this implementation.
		The digests of "", "abc", the 448-bit and 896-bit messages and one
		million 'a' characters are the published SHA3-384 test vectors for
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
#include "../include/FlSha3_384.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FL_SHA3_384_UT_64_KIB_SIZE 65536
#define FL_SHA3_384_UT_MILLION_A_SIZE 1000000
#define FL_SHA3_384_UT_MILLION_A_CHUNK_BUFFER_SIZE 1000
// Size of the multi-block pattern used by the streaming and alignment tests. It spans more than
// three blocks and is not smaller than the longest pattern in FlSha3_384UtPatternVectors.
#define FL_SHA3_384_UT_MULTI_BLOCK_PATTERN_SIZE 324
// The largest input misalignment tested, in bytes.
#define FL_SHA3_384_UT_MAX_MISALIGNMENT 15
// Number of guard bytes on each side of the digest buffer, and their value.
#define FL_SHA3_384_UT_GUARD_SIZE 16
#define FL_SHA3_384_UT_GUARD_BYTE 0xA5
// Value used to fill a context before initialization.
#define FL_SHA3_384_UT_GARBAGE_BYTE 0xCC

// ---------------------------------------------------------------------------
// Expected SHA3-384 digests for known inputs.
// ---------------------------------------------------------------------------

// SHA3-384("") = 0c63a75b845e4f7d01107d852e4c2485c51a50aaaa94fc61995e71bbee983a2ac3713831264adb47fb6bd1e058d5f004  (published vector)
static const uint8_t FL_SHA3_384_UT_EXPECTED_EMPTY[FL_SHA3_384_DIGEST_SIZE] =
{
	0x0C, 0x63, 0xA7, 0x5B, 0x84, 0x5E, 0x4F, 0x7D,
	0x01, 0x10, 0x7D, 0x85, 0x2E, 0x4C, 0x24, 0x85,
	0xC5, 0x1A, 0x50, 0xAA, 0xAA, 0x94, 0xFC, 0x61,
	0x99, 0x5E, 0x71, 0xBB, 0xEE, 0x98, 0x3A, 0x2A,
	0xC3, 0x71, 0x38, 0x31, 0x26, 0x4A, 0xDB, 0x47,
	0xFB, 0x6B, 0xD1, 0xE0, 0x58, 0xD5, 0xF0, 0x04
};

// SHA3-384("The quick brown fox jumps over the lazy dog")
static const uint8_t FL_SHA3_384_UT_EXPECTED_QUICK_BROWN_FOX[FL_SHA3_384_DIGEST_SIZE] =
{
	0x70, 0x63, 0x46, 0x5E, 0x08, 0xA9, 0x3B, 0xCE,
	0x31, 0xCD, 0x89, 0xD2, 0xE3, 0xCA, 0x8F, 0x60,
	0x24, 0x98, 0x69, 0x6E, 0x25, 0x35, 0x92, 0xED,
	0x26, 0xF0, 0x7B, 0xF7, 0xE7, 0x03, 0xCF, 0x32,
	0x85, 0x81, 0xE1, 0x47, 0x1A, 0x7B, 0xA7, 0xAB,
	0x11, 0x9B, 0x1A, 0x9E, 0xBD, 0xF8, 0xBE, 0x41
};

// SHA3-384("Hello world")
static const uint8_t FL_SHA3_384_UT_EXPECTED_HELLO_WORLD[FL_SHA3_384_DIGEST_SIZE] =
{
	0xFF, 0x39, 0x17, 0x19, 0x24, 0x27, 0xEA, 0x1A,
	0xA7, 0xF3, 0xAD, 0x47, 0xAC, 0x10, 0x15, 0x2D,
	0x17, 0x9A, 0xF3, 0x01, 0x26, 0xC5, 0x28, 0x35,
	0xEE, 0x8D, 0xC7, 0xE6, 0xEA, 0x12, 0xAE, 0xD9,
	0x1A, 0xD9, 0x1B, 0x31, 0x6E, 0x15, 0xC3, 0xB2,
	0x50, 0x46, 0x9E, 0xF1, 0x7A, 0x03, 0xE5, 0x29
};

// SHA3-384("a")
static const uint8_t FL_SHA3_384_UT_EXPECTED_BYTE_A[FL_SHA3_384_DIGEST_SIZE] =
{
	0x18, 0x15, 0xF7, 0x74, 0xF3, 0x20, 0x49, 0x1B,
	0x48, 0x56, 0x9E, 0xFE, 0xC7, 0x94, 0xD2, 0x49,
	0xEE, 0xB5, 0x9A, 0xAE, 0x46, 0xD2, 0x2B, 0xF7,
	0x7D, 0xAF, 0xE2, 0x5C, 0x5E, 0xDC, 0x28, 0xD7,
	0xEA, 0x44, 0xF9, 0x3E, 0xE1, 0x23, 0x4A, 0xA8,
	0x8F, 0x61, 0xC9, 0x19, 0x12, 0xA4, 0xCC, 0xD9
};

// SHA3-384("abc") = ec01498288516fc926459f58e2c6ad8df9b473cb0fc08c2596da7cf0e49be4b298d88cea927ac7f539f1edf228376d25  (published vector)
static const uint8_t FL_SHA3_384_UT_EXPECTED_ABC[FL_SHA3_384_DIGEST_SIZE] =
{
	0xEC, 0x01, 0x49, 0x82, 0x88, 0x51, 0x6F, 0xC9,
	0x26, 0x45, 0x9F, 0x58, 0xE2, 0xC6, 0xAD, 0x8D,
	0xF9, 0xB4, 0x73, 0xCB, 0x0F, 0xC0, 0x8C, 0x25,
	0x96, 0xDA, 0x7C, 0xF0, 0xE4, 0x9B, 0xE4, 0xB2,
	0x98, 0xD8, 0x8C, 0xEA, 0x92, 0x7A, 0xC7, 0xF5,
	0x39, 0xF1, 0xED, 0xF2, 0x28, 0x37, 0x6D, 0x25
};

// SHA3-384("123456789")
static const uint8_t FL_SHA3_384_UT_EXPECTED_123456789[FL_SHA3_384_DIGEST_SIZE] =
{
	0x8B, 0x90, 0xED, 0xE4, 0xD0, 0x95, 0x40, 0x9F,
	0x1A, 0x12, 0x49, 0x2C, 0x25, 0x20, 0x59, 0x96,
	0x83, 0xA9, 0x47, 0x8D, 0xC7, 0x0B, 0x75, 0x66,
	0xD2, 0x3B, 0x3E, 0x41, 0xEC, 0xE8, 0x53, 0x8C,
	0x6C, 0xDE, 0x92, 0x38, 0x2A, 0x5E, 0x38, 0x78,
	0x64, 0x90, 0x37, 0x5C, 0x54, 0x67, 0x2A, 0xBF
};

// SHA3-384("abcdefghijklmnopqrstuvwxyz")
static const uint8_t FL_SHA3_384_UT_EXPECTED_LOWERCASE_ALPHABET[FL_SHA3_384_DIGEST_SIZE] =
{
	0xFE, 0xD3, 0x99, 0xD2, 0x21, 0x7A, 0xAF, 0x4C,
	0x71, 0x7A, 0xD0, 0xC5, 0x10, 0x2C, 0x15, 0x58,
	0x9E, 0x1C, 0x99, 0x0C, 0xC2, 0xB9, 0xA5, 0x02,
	0x90, 0x56, 0xA7, 0xF7, 0x48, 0x58, 0x88, 0xD6,
	0xAB, 0x65, 0xDB, 0x23, 0x70, 0x07, 0x7A, 0x5C,
	0xAD, 0xB5, 0x3F, 0xC9, 0x28, 0x0D, 0x27, 0x8F
};

// SHA3-384("Test data of Santtu S. Nyman")
static const uint8_t FL_SHA3_384_UT_EXPECTED_SANTTU_TEST_DATA[FL_SHA3_384_DIGEST_SIZE] =
{
	0xDE, 0x30, 0x06, 0xE4, 0x36, 0xA7, 0x80, 0x8F,
	0x9E, 0x97, 0x09, 0x8D, 0xD7, 0x19, 0x75, 0xEC,
	0xEC, 0x68, 0x76, 0x62, 0xBF, 0x38, 0x53, 0x0F,
	0x97, 0xB8, 0x2A, 0x99, 0xD8, 0x29, 0xE0, 0xEE,
	0x91, 0x05, 0x30, 0xB5, 0xAA, 0x2F, 0x2E, 0xC4,
	0xA8, 0x78, 0x25, 0x9B, 0x24, 0x9E, 0x85, 0x38
};

// SHA3-384("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")  (published vector, 448 bits)
static const uint8_t FL_SHA3_384_UT_EXPECTED_FIPS_448_BIT[FL_SHA3_384_DIGEST_SIZE] =
{
	0x99, 0x1C, 0x66, 0x57, 0x55, 0xEB, 0x3A, 0x4B,
	0x6B, 0xBD, 0xFB, 0x75, 0xC7, 0x8A, 0x49, 0x2E,
	0x8C, 0x56, 0xA2, 0x2C, 0x5C, 0x4D, 0x7E, 0x42,
	0x9B, 0xFD, 0xBC, 0x32, 0xB9, 0xD4, 0xAD, 0x5A,
	0xA0, 0x4A, 0x1F, 0x07, 0x6E, 0x62, 0xFE, 0xA1,
	0x9E, 0xEF, 0x51, 0xAC, 0xD0, 0x65, 0x7C, 0x22
};

// SHA3-384("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu")  (published vector, 896 bits)
static const uint8_t FL_SHA3_384_UT_EXPECTED_FIPS_896_BIT[FL_SHA3_384_DIGEST_SIZE] =
{
	0x79, 0x40, 0x7D, 0x3B, 0x59, 0x16, 0xB5, 0x9C,
	0x3E, 0x30, 0xB0, 0x98, 0x22, 0x97, 0x47, 0x91,
	0xC3, 0x13, 0xFB, 0x9E, 0xCC, 0x84, 0x9E, 0x40,
	0x6F, 0x23, 0x59, 0x2D, 0x04, 0xF6, 0x25, 0xDC,
	0x8C, 0x70, 0x9B, 0x98, 0xB4, 0x3B, 0x38, 0x52,
	0xB3, 0x37, 0x21, 0x61, 0x79, 0xAA, 0x7F, 0xC7
};

// SHA3-384(64 KiB of 0x00 bytes)
static const uint8_t FL_SHA3_384_UT_EXPECTED_64KIB_ZERO_BYTES[FL_SHA3_384_DIGEST_SIZE] =
{
	0xDB, 0xB4, 0x74, 0x69, 0x45, 0x0B, 0x54, 0xFB,
	0x30, 0xBE, 0xE6, 0x5B, 0x67, 0x3A, 0xAC, 0xED,
	0xC6, 0x82, 0x9D, 0x39, 0x68, 0x41, 0x90, 0x27,
	0x59, 0xFB, 0xA7, 0xD3, 0x27, 0x95, 0xD7, 0x4B,
	0xDC, 0x5E, 0x52, 0xD3, 0x83, 0x98, 0x88, 0xBD,
	0xBC, 0xEA, 0x46, 0xB6, 0x01, 0x01, 0x04, 0xB5
};

// SHA3-384(64 KiB of 0xFF bytes)
static const uint8_t FL_SHA3_384_UT_EXPECTED_64KIB_FF_BYTES[FL_SHA3_384_DIGEST_SIZE] =
{
	0x8A, 0xA0, 0xD1, 0x32, 0xE3, 0xB0, 0x67, 0x15,
	0x80, 0x2F, 0xC5, 0xC6, 0xEF, 0x27, 0x69, 0x5D,
	0xD2, 0xE4, 0x12, 0x42, 0x68, 0x50, 0x28, 0x19,
	0x2E, 0x0F, 0xB6, 0x92, 0xD1, 0x72, 0x16, 0x96,
	0xE0, 0x4D, 0x13, 0x5F, 0x7B, 0x8B, 0xDD, 0x7B,
	0x21, 0x9D, 0x2A, 0x26, 0xE5, 0x5D, 0x9B, 0x28
};

// SHA3-384(1000000 x 'a')  (published vector)
static const uint8_t FL_SHA3_384_UT_EXPECTED_MILLION_A[FL_SHA3_384_DIGEST_SIZE] =
{
	0xEE, 0xE9, 0xE2, 0x4D, 0x78, 0xC1, 0x85, 0x53,
	0x37, 0x98, 0x34, 0x51, 0xDF, 0x97, 0xC8, 0xAD,
	0x9E, 0xED, 0xF2, 0x56, 0xC6, 0x33, 0x4F, 0x8E,
	0x94, 0x8D, 0x25, 0x2D, 0x5E, 0x0E, 0x76, 0x84,
	0x7A, 0xA0, 0x77, 0x4D, 0xDB, 0x90, 0xA8, 0x42,
	0x19, 0x0D, 0x2C, 0x55, 0x8B, 0x4B, 0x83, 0x40
};

// A pattern input length and the expected digest of the pattern of that length.
typedef struct
{
	size_t length;
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
} FlSha3_384UtPatternVector;

// Pattern lengths around the ends of the first, second and third block. When the last block
// of the message holds 103 bytes, the domain padding byte 0x06 and the final padding byte 0x80
// land in the same byte and give 0x86. When the message fills its last block exactly, the
// padding takes a whole additional block.
static const FlSha3_384UtPatternVector FlSha3_384UtPatternVectors[] =
{
	{
		1,
		{
			0x12, 0x76, 0x77, 0xF8, 0xB6, 0x67, 0x25, 0xBB,
			0xCB, 0x7C, 0x3E, 0xAE, 0x96, 0x98, 0x35, 0x1C,
			0xA4, 0x1E, 0x0E, 0xB6, 0xD6, 0x6C, 0x78, 0x4B,
			0xD2, 0x8D, 0xCD, 0xB3, 0xB5, 0xFB, 0x12, 0xD0,
			0xC8, 0xE8, 0x40, 0x34, 0x2D, 0xB0, 0x3A, 0xD1,
			0xAE, 0x18, 0x0B, 0x92, 0xE3, 0x50, 0x49, 0x33
		}
	},
	{
		102,
		{
			0xEE, 0x8A, 0x6C, 0x98, 0x3D, 0xAA, 0xEC, 0x59,
			0x76, 0xCB, 0x0E, 0xD4, 0x44, 0x64, 0x94, 0xD3,
			0x48, 0xD0, 0xD5, 0x71, 0xEB, 0x4C, 0x77, 0xFD,
			0x8C, 0xF7, 0xEE, 0xBD, 0xAA, 0x07, 0x33, 0xF9,
			0x6D, 0xE2, 0xBD, 0xD8, 0xCD, 0xD0, 0xC7, 0x0F,
			0x5F, 0xA4, 0x39, 0x1A, 0x33, 0x61, 0x07, 0xB9
		}
	},
	{
		103,
		{
			0x1F, 0x91, 0xEE, 0x55, 0x1A, 0xD1, 0x8F, 0x26,
			0x88, 0x76, 0xD1, 0xFC, 0x26, 0x2F, 0x13, 0x7F,
			0xE1, 0x96, 0x58, 0x02, 0x16, 0xC5, 0x19, 0x38,
			0x19, 0xA9, 0x5E, 0xC5, 0x22, 0x25, 0x37, 0xD2,
			0xA6, 0x58, 0xDD, 0x12, 0x9C, 0x3D, 0x80, 0x80,
			0xE6, 0x5E, 0xC7, 0x46, 0x0F, 0x1F, 0x47, 0x04
		}
	},
	{
		104,
		{
			0x5B, 0x8D, 0x0D, 0x5C, 0xF8, 0xB4, 0x1B, 0xE5,
			0x07, 0xBE, 0x8F, 0xCB, 0xFC, 0xBD, 0xBA, 0xC3,
			0xA2, 0x8E, 0xB3, 0x68, 0xD4, 0x30, 0xFE, 0xD6,
			0x78, 0x0A, 0xAA, 0x78, 0xA9, 0x3A, 0x8D, 0xA4,
			0xA6, 0xC5, 0x04, 0x85, 0x94, 0x9C, 0xA3, 0x44,
			0xF2, 0x28, 0xBE, 0x91, 0xA9, 0x60, 0x05, 0xA3
		}
	},
	{
		105,
		{
			0x4A, 0x2F, 0x0A, 0x8F, 0x2F, 0x1F, 0x4C, 0xC4,
			0x60, 0x5C, 0xC2, 0x53, 0x7E, 0x0B, 0xE2, 0x8C,
			0xF8, 0xB4, 0x65, 0xC3, 0x0F, 0x0A, 0x54, 0xB4,
			0x94, 0xA7, 0x12, 0x8E, 0xC5, 0x4E, 0xE4, 0xE8,
			0x57, 0x06, 0xB5, 0xE4, 0x7A, 0x56, 0x97, 0x34,
			0x4D, 0x15, 0xCB, 0xF8, 0x56, 0x80, 0xCD, 0x40
		}
	},
	{
		206,
		{
			0x2D, 0xA4, 0x6E, 0xCD, 0x91, 0x37, 0x3D, 0xEB,
			0x96, 0x75, 0xC7, 0x59, 0x01, 0xD3, 0xBE, 0x59,
			0xAD, 0xA8, 0x58, 0x0B, 0xC8, 0xF7, 0x1D, 0xF2,
			0xA3, 0xFF, 0x1A, 0xE0, 0x23, 0x10, 0xF2, 0x36,
			0x81, 0xB6, 0xC6, 0xFC, 0x84, 0x0B, 0x49, 0x2E,
			0x59, 0xE0, 0x17, 0x68, 0x6E, 0xBA, 0xC7, 0xDD
		}
	},
	{
		207,
		{
			0x05, 0xC5, 0x4E, 0xBC, 0xCE, 0x48, 0x33, 0x60,
			0x35, 0x9D, 0x63, 0xBF, 0x0A, 0xAF, 0xD9, 0x7E,
			0x2B, 0x15, 0xB0, 0x0E, 0xA4, 0x0C, 0x61, 0x52,
			0xB3, 0xBB, 0xAC, 0x80, 0x28, 0x57, 0x11, 0xCD,
			0x0B, 0x00, 0xFC, 0x23, 0x4C, 0xDC, 0x21, 0x42,
			0x51, 0xE0, 0xAA, 0x13, 0xE3, 0x8A, 0x00, 0x08
		}
	},
	{
		208,
		{
			0x13, 0xA9, 0x29, 0xEB, 0x9E, 0x4A, 0xC1, 0x8A,
			0x07, 0xDE, 0x84, 0xB1, 0x7E, 0x79, 0xBB, 0x42,
			0x0A, 0x86, 0x92, 0x4B, 0x9D, 0xC4, 0xCD, 0x80,
			0x03, 0x8D, 0xD6, 0x1F, 0x17, 0x77, 0x0F, 0xC4,
			0x24, 0x60, 0xF2, 0xA0, 0xA7, 0x17, 0xDD, 0x26,
			0xFB, 0x6B, 0x6B, 0x4D, 0xE3, 0x57, 0xAE, 0x02
		}
	},
	{
		209,
		{
			0x4A, 0x40, 0xDD, 0x56, 0xC8, 0xA2, 0xEF, 0xB2,
			0xE3, 0xDE, 0x6F, 0x05, 0xFC, 0x8F, 0xE0, 0x0D,
			0xF8, 0xAF, 0x88, 0x69, 0xA6, 0x6A, 0xFF, 0x4F,
			0xE7, 0x34, 0xF9, 0xA6, 0xCB, 0x0D, 0xB9, 0x30,
			0xD5, 0x47, 0xFC, 0x0F, 0x3F, 0x21, 0x3F, 0x6B,
			0x8A, 0x17, 0x2D, 0xB1, 0x3B, 0x15, 0xEC, 0x5C
		}
	},
	{
		311,
		{
			0x3F, 0xC7, 0x15, 0xEC, 0x69, 0x00, 0x70, 0x32,
			0x88, 0xB5, 0x9B, 0x61, 0xB5, 0xD3, 0x8E, 0xA3,
			0x58, 0xF7, 0xBF, 0xD5, 0x67, 0xC5, 0xE3, 0x9E,
			0xE3, 0x83, 0x17, 0x1F, 0x52, 0x00, 0xFF, 0x7D,
			0x9E, 0xE5, 0x43, 0x47, 0x1B, 0x88, 0xAD, 0xBA,
			0xB3, 0xA2, 0x26, 0xF2, 0x46, 0x9E, 0xA6, 0xF5
		}
	},
	{
		312,
		{
			0x57, 0x56, 0x11, 0xE7, 0xC4, 0xC6, 0xCB, 0x0D,
			0x23, 0x20, 0x95, 0x5E, 0xBC, 0x1A, 0x32, 0x65,
			0xBC, 0x9F, 0xDB, 0xAD, 0xB6, 0xEA, 0xFB, 0x22,
			0xEA, 0x34, 0x34, 0x15, 0x94, 0x58, 0xFB, 0x8C,
			0xAC, 0x2C, 0x0D, 0x44, 0xBF, 0xAA, 0x66, 0x66,
			0x0E, 0x3A, 0x70, 0x77, 0x38, 0x89, 0xA4, 0x57
		}
	},
	{
		313,
		{
			0x72, 0x29, 0xD5, 0xD5, 0xC3, 0xA0, 0x37, 0x5C,
			0x32, 0xBC, 0x28, 0x94, 0x23, 0x9C, 0x97, 0xD0,
			0xB8, 0x75, 0x3A, 0x1A, 0x9E, 0xC5, 0x91, 0x75,
			0xE5, 0xAA, 0x28, 0x54, 0xA9, 0x75, 0x2F, 0x6E,
			0xDE, 0x3A, 0x18, 0x11, 0x53, 0x67, 0x43, 0x70,
			0x71, 0xE7, 0xD2, 0x8A, 0x71, 0x56, 0xAC, 0x25
		}
	}
};

#define FL_SHA3_384_UT_PATTERN_VECTOR_COUNT (sizeof(FlSha3_384UtPatternVectors) / sizeof(FlSha3_384UtPatternVectors[0]))
// The last vector of the table is the longest one. It spans four blocks, the last of which holds only one message byte.
#define FL_SHA3_384_UT_LONGEST_PATTERN_VECTOR_INDEX (FL_SHA3_384_UT_PATTERN_VECTOR_COUNT - 1)

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// Computes the SHA3-384 of a buffer in a single call.
static void FlSha3_384UtCompute(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const void* data, _Out_writes_bytes_all_(FL_SHA3_384_DIGEST_SIZE) uint8_t* digest)
{
	FlSha3_384Context hashContext;
	FlSha3_384CreateHash(&hashContext);
	FlSha3_384HashData(&hashContext, dataSize, data);
	FlSha3_384FinishHash(&hashContext, digest);
}

// Computes the SHA3-384 of a buffer by passing it in chunks of chunkSize bytes, with a shorter last chunk.
static void FlSha3_384UtComputeInChunks(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t chunkSize, _Out_writes_bytes_all_(FL_SHA3_384_DIGEST_SIZE) uint8_t* digest)
{
	FlSha3_384Context hashContext;
	FlSha3_384CreateHash(&hashContext);
	for (size_t offset = 0; offset < dataSize; offset += chunkSize)
	{
		size_t remainingSize = dataSize - offset;
		FlSha3_384HashData(&hashContext, remainingSize < chunkSize ? remainingSize : chunkSize, data + offset);
	}
	FlSha3_384FinishHash(&hashContext, digest);
}

// Fills a buffer with the pattern in which byte i is i modulo 256.
static void FlSha3_384UtFillPattern(_In_ size_t size, _Out_writes_bytes_all_(size) uint8_t* buffer)
{
	for (size_t i = 0; i < size; i++)
	{
		buffer[i] = (uint8_t)(i & 0xFF);
	}
}

// ---------------------------------------------------------------------------
// Test cases
// ---------------------------------------------------------------------------

// SHA3-384 of empty input must equal the published reference value.
static void FlSha3_384UtEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(0, emptyData, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_EMPTY, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtEmptyInput");

	// Finishing directly after initialization is also the digest of empty input.
	FlSha3_384Context hashContext;
	FlSha3_384CreateHash(&hashContext);
	FlSha3_384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_EMPTY, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtEmptyInput_NoHashDataCall");
}

// SHA3-384("The quick brown fox jumps over the lazy dog").
static void FlSha3_384UtQuickBrownFox(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtQuickBrownFox");
}

// SHA3-384("Hello world").
static void FlSha3_384UtHelloWorld(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Hello world";
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_HELLO_WORLD, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtHelloWorld");
}

// SHA3-384("a").
static void FlSha3_384UtSingleByteA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = { 'a' };
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data), data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_BYTE_A, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtSingleByteA");
}

// SHA3-384("abc"), a published reference value.
static void FlSha3_384UtStringAbc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_ABC, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtStringAbc");
}

// SHA3-384("123456789").
static void FlSha3_384UtDigitString(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "123456789";
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_123456789, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtDigitString");
}

// SHA3-384("abcdefghijklmnopqrstuvwxyz").
static void FlSha3_384UtLowercaseAlphabet(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghijklmnopqrstuvwxyz";
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_LOWERCASE_ALPHABET, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtLowercaseAlphabet");
}

// SHA3-384("Test data of Santtu S. Nyman").
static void FlSha3_384UtSanttuTestData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Test data of Santtu S. Nyman";
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_SANTTU_TEST_DATA, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtSanttuTestData");
}

// SHA3-384(64 KiB of 0x00 bytes), fed one byte at a time.
static void FlSha3_384Ut64KiBZeroBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t zeroByte = 0x00;
	FlSha3_384Context hashContext;
	FlSha3_384CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA3_384_UT_64_KIB_SIZE; i++)
	{
		FlSha3_384HashData(&hashContext, 1, &zeroByte);
	}
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384Ut64KiBZeroBytes");
}

// SHA3-384(64 KiB of 0xFF bytes), fed one byte at a time.
static void FlSha3_384Ut64KiBFfBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t ffByte = 0xFF;
	FlSha3_384Context hashContext;
	FlSha3_384CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA3_384_UT_64_KIB_SIZE; i++)
	{
		FlSha3_384HashData(&hashContext, 1, &ffByte);
	}
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384Ut64KiBFfBytes");
}

// Feeding data in multiple chunks must produce the same digest as a single call.
static void FlSha3_384UtStreamingEquality(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t wholeDigest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, wholeDigest);
	FL_UT_CHECK(memcmp(wholeDigest, FL_SHA3_384_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtStreamingEquality_Whole");

	// Split 1 + remainder.
	{
		FlSha3_384Context hashContext;
		FlSha3_384CreateHash(&hashContext);
		FlSha3_384HashData(&hashContext, 1, data);
		FlSha3_384HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtStreamingEquality_1_rest");
	}

	// Split at midpoint.
	{
		size_t midpoint = (sizeof(data) - 1) / 2;
		FlSha3_384Context hashContext;
		FlSha3_384CreateHash(&hashContext);
		FlSha3_384HashData(&hashContext, midpoint, data);
		FlSha3_384HashData(&hashContext, sizeof(data) - 1 - midpoint, data + midpoint);
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtStreamingEquality_mid");
	}

	// One byte at a time.
	{
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtStreamingEquality_1x43");
	}

	// Split at every possible position within a short input.
	{
		static const uint8_t shortData[] = "abcd";
		uint8_t expectedShort[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384UtCompute(sizeof(shortData) - 1, shortData, expectedShort);
		int allSplitsMatch = 1;
		for (size_t n = sizeof(shortData) - 1, splitAt = 1; splitAt < n; splitAt++)
		{
			FlSha3_384Context hashContext;
			FlSha3_384CreateHash(&hashContext);
			FlSha3_384HashData(&hashContext, splitAt, shortData);
			FlSha3_384HashData(&hashContext, n - splitAt, shortData + splitAt);
			uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
			FlSha3_384FinishHash(&hashContext, digest);
			if (memcmp(digest, expectedShort, FL_SHA3_384_DIGEST_SIZE) != 0)
			{
				allSplitsMatch = 0;
				break;
			}
		}
		FL_UT_CHECK(allSplitsMatch, "FlSha3_384UtStreamingEquality_AllSplits");
	}
}

// Passing a zero-length chunk must not alter the digest.
static void FlSha3_384UtZeroLengthChunkNoEffect(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";

	// Zero-length call before actual data.
	{
		FlSha3_384Context hashContext;
		FlSha3_384CreateHash(&hashContext);
		FlSha3_384HashData(&hashContext, 0, data);
		FlSha3_384HashData(&hashContext, sizeof(data) - 1, data);
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_ABC, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtZeroLengthChunkNoEffect_Before");
	}

	// Zero-length call after actual data.
	{
		FlSha3_384Context hashContext;
		FlSha3_384CreateHash(&hashContext);
		FlSha3_384HashData(&hashContext, sizeof(data) - 1, data);
		FlSha3_384HashData(&hashContext, 0, data);
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_ABC, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtZeroLengthChunkNoEffect_After");
	}

	// Zero-length call in the middle of actual data.
	{
		FlSha3_384Context hashContext;
		FlSha3_384CreateHash(&hashContext);
		FlSha3_384HashData(&hashContext, 1, data);
		FlSha3_384HashData(&hashContext, 0, data);
		FlSha3_384HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_ABC, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtZeroLengthChunkNoEffect_Middle");
	}

	// Zero-length call exactly at a block boundary, where no partial block is pending but blocks have been processed.
	{
		uint8_t pattern[FL_SHA3_384_UT_MULTI_BLOCK_PATTERN_SIZE];
		FlSha3_384UtFillPattern(sizeof(pattern), pattern);
		const FlSha3_384UtPatternVector* vector = &FlSha3_384UtPatternVectors[FL_SHA3_384_UT_LONGEST_PATTERN_VECTOR_INDEX];
		FlSha3_384Context hashContext;
		FlSha3_384CreateHash(&hashContext);
		FlSha3_384HashData(&hashContext, FL_SHA3_384_BLOCK_SIZE, pattern);
		FlSha3_384HashData(&hashContext, 0, pattern + FL_SHA3_384_BLOCK_SIZE);
		FlSha3_384HashData(&hashContext, vector->length - FL_SHA3_384_BLOCK_SIZE, pattern + FL_SHA3_384_BLOCK_SIZE);
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtZeroLengthChunkNoEffect_BlockBoundary");
	}
}

// Same input must always produce the same digest (no hidden mutable state).
static void FlSha3_384UtDeterminism(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t firstDigest[FL_SHA3_384_DIGEST_SIZE];
	uint8_t secondDigest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, firstDigest);
	FlSha3_384UtCompute(sizeof(data) - 1, data, secondDigest);
	FL_UT_CHECK(memcmp(firstDigest, secondDigest, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtDeterminism");
}

// Two known-distinct inputs must produce different digests.
static void FlSha3_384UtDifferentInputsDifferentOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = { 'a' };
	static const uint8_t dataB[] = { 'b' };
	uint8_t digestA[FL_SHA3_384_DIGEST_SIZE];
	uint8_t digestB[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(dataA), dataA, digestA);
	FlSha3_384UtCompute(sizeof(dataB), dataB, digestB);
	FL_UT_CHECK(memcmp(digestA, digestB, FL_SHA3_384_DIGEST_SIZE) != 0, "FlSha3_384UtDifferentInputsDifferentOutput_1byte");

	static const uint8_t dataC[] = "abc";
	static const uint8_t dataD[] = "cba";
	uint8_t digestC[FL_SHA3_384_DIGEST_SIZE];
	uint8_t digestD[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(dataC) - 1, dataC, digestC);
	FlSha3_384UtCompute(sizeof(dataD) - 1, dataD, digestD);
	FL_UT_CHECK(memcmp(digestC, digestD, FL_SHA3_384_DIGEST_SIZE) != 0, "FlSha3_384UtDifferentInputsDifferentOutput_Reversed");

	// Inputs that differ only in length, where the extra bytes are zeros. SHA-3 does not encode the
	// length, so this relies on the padding marking where the message ends.
	static const uint8_t zeroBytes[2] = { 0x00, 0x00 };
	uint8_t digestOneZero[FL_SHA3_384_DIGEST_SIZE];
	uint8_t digestTwoZeros[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(1, zeroBytes, digestOneZero);
	FlSha3_384UtCompute(2, zeroBytes, digestTwoZeros);
	FL_UT_CHECK(memcmp(digestOneZero, digestTwoZeros, FL_SHA3_384_DIGEST_SIZE) != 0, "FlSha3_384UtDifferentInputsDifferentOutput_LengthOnly");
}

// Two interleaved SHA3-384 computations must not interfere with each other.
static void FlSha3_384UtContextIsolation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = "abc";
	static const uint8_t dataB[] = "123";
	uint8_t expectedA[FL_SHA3_384_DIGEST_SIZE];
	uint8_t expectedB[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(dataA) - 1, dataA, expectedA);
	FlSha3_384UtCompute(sizeof(dataB) - 1, dataB, expectedB);

	// Interleave byte-by-byte updates to both contexts.
	FlSha3_384Context hashContextA;
	FlSha3_384Context hashContextB;
	FlSha3_384CreateHash(&hashContextA);
	FlSha3_384CreateHash(&hashContextB);
	for (size_t n = sizeof(dataA) - 1, i = 0; i < n; i++)
	{
		FlSha3_384HashData(&hashContextA, 1, dataA + i);
		FlSha3_384HashData(&hashContextB, 1, dataB + i);
	}

	uint8_t digestA[FL_SHA3_384_DIGEST_SIZE];
	uint8_t digestB[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384FinishHash(&hashContextA, digestA);
	FlSha3_384FinishHash(&hashContextB, digestB);
	FL_UT_CHECK(memcmp(digestA, expectedA, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtContextIsolation_A");
	FL_UT_CHECK(memcmp(digestB, expectedB, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtContextIsolation_B");
	FL_UT_CHECK(memcmp(digestA, FL_SHA3_384_UT_EXPECTED_ABC, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtContextIsolation_A_Reference");
}

// The published 896-bit (112-byte) message. It spans two 104-byte blocks, and its padding fits in the second one.
static void FlSha3_384UtFips896BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_FIPS_896_BIT, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtFips896BitMessage");
	FlSha3_384UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_FIPS_896_BIT, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtFips896BitMessage_ByteByByte");
}

// The published 448-bit (56-byte) message. It fits in one 104-byte block together with its padding.
static void FlSha3_384UtFips448BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_FIPS_448_BIT, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtFips448BitMessage");
}

// One million 'a' characters (published vector), fed in chunks of uneven sizes so that the
// partial block and full block paths of FlSha3_384HashData alternate.
static void FlSha3_384UtMillionA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t chunkSizes[] = { 1, 103, 104, 105, 1000, 333, 207, 208, 7 };
	uint8_t chunkBuffer[FL_SHA3_384_UT_MILLION_A_CHUNK_BUFFER_SIZE];
	memset(chunkBuffer, 'a', sizeof(chunkBuffer));

	FlSha3_384Context hashContext;
	FlSha3_384CreateHash(&hashContext);
	size_t hashedSize = 0;
	size_t chunkSizeIndex = 0;
	while (hashedSize < FL_SHA3_384_UT_MILLION_A_SIZE)
	{
		size_t chunkSize = chunkSizes[chunkSizeIndex];
		chunkSizeIndex = (chunkSizeIndex + 1) % (sizeof(chunkSizes) / sizeof(chunkSizes[0]));
		if (chunkSize > sizeof(chunkBuffer))
		{
			chunkSize = sizeof(chunkBuffer);
		}
		if (chunkSize > FL_SHA3_384_UT_MILLION_A_SIZE - hashedSize)
		{
			chunkSize = FL_SHA3_384_UT_MILLION_A_SIZE - hashedSize;
		}
		FlSha3_384HashData(&hashContext, chunkSize, chunkBuffer);
		hashedSize += chunkSize;
	}
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_MILLION_A, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtMillionA");
}

// Pattern inputs whose lengths are around the block boundaries, hashed in one call and one byte at a time.
static void FlSha3_384UtPaddingBoundaries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA3_384_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha3_384UtFillPattern(sizeof(pattern), pattern);
	for (size_t i = 0; i < FL_SHA3_384_UT_PATTERN_VECTOR_COUNT; i++)
	{
		const FlSha3_384UtPatternVector* vector = &FlSha3_384UtPatternVectors[i];
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384UtCompute(vector->length, pattern, digest);
		if (memcmp(digest, vector->digest, FL_SHA3_384_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (single call)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtPaddingBoundaries_SingleCall");
		FlSha3_384UtComputeInChunks(vector->length, pattern, 1, digest);
		if (memcmp(digest, vector->digest, FL_SHA3_384_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (byte by byte)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtPaddingBoundaries_ByteByByte");
	}
}

// A multi-block input split in every possible way into two and three chunks, and in fixed
// chunk sizes, must give the same digest as a single call.
static void FlSha3_384UtStreamingAllSplitsMultiBlock(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA3_384_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha3_384UtFillPattern(sizeof(pattern), pattern);
	uint8_t wholeDigest[FL_SHA3_384_DIGEST_SIZE];
	FlSha3_384UtCompute(sizeof(pattern), pattern, wholeDigest);

	// Every two-way split, including the empty first and last chunks.
	int allTwoWaySplitsMatch = 1;
	for (size_t splitAt = 0; splitAt <= sizeof(pattern); splitAt++)
	{
		FlSha3_384Context hashContext;
		FlSha3_384CreateHash(&hashContext);
		FlSha3_384HashData(&hashContext, splitAt, pattern);
		FlSha3_384HashData(&hashContext, sizeof(pattern) - splitAt, pattern + splitAt);
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384FinishHash(&hashContext, digest);
		if (memcmp(digest, wholeDigest, FL_SHA3_384_DIGEST_SIZE) != 0)
		{
			allTwoWaySplitsMatch = 0;
			break;
		}
	}
	FL_UT_CHECK(allTwoWaySplitsMatch, "FlSha3_384UtStreamingAllSplitsMultiBlock_TwoWay");

	// Every three-way split.
	int allThreeWaySplitsMatch = 1;
	for (size_t firstSplit = 0; firstSplit <= sizeof(pattern) && allThreeWaySplitsMatch; firstSplit++)
	{
		for (size_t secondSplit = firstSplit; secondSplit <= sizeof(pattern); secondSplit++)
		{
			FlSha3_384Context hashContext;
			FlSha3_384CreateHash(&hashContext);
			FlSha3_384HashData(&hashContext, firstSplit, pattern);
			FlSha3_384HashData(&hashContext, secondSplit - firstSplit, pattern + firstSplit);
			FlSha3_384HashData(&hashContext, sizeof(pattern) - secondSplit, pattern + secondSplit);
			uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
			FlSha3_384FinishHash(&hashContext, digest);
			if (memcmp(digest, wholeDigest, FL_SHA3_384_DIGEST_SIZE) != 0)
			{
				allThreeWaySplitsMatch = 0;
				break;
			}
		}
	}
	FL_UT_CHECK(allThreeWaySplitsMatch, "FlSha3_384UtStreamingAllSplitsMultiBlock_ThreeWay");

	// Fixed chunk sizes around the block size and the lane size.
	static const size_t chunkSizes[] = { 1, 7, 8, 103, 104, 105, 207 };
	int allChunkSizesMatch = 1;
	for (size_t n = sizeof(chunkSizes) / sizeof(chunkSizes[0]), i = 0; i < n; i++)
	{
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384UtComputeInChunks(sizeof(pattern), pattern, chunkSizes[i], digest);
		if (memcmp(digest, wholeDigest, FL_SHA3_384_DIGEST_SIZE) != 0)
		{
			printf("  chunk size %zu\n", chunkSizes[i]);
			allChunkSizesMatch = 0;
		}
	}
	FL_UT_CHECK(allChunkSizesMatch, "FlSha3_384UtStreamingAllSplitsMultiBlock_ChunkSizes");
}

// Input that is not aligned must give the same digest as aligned input. The longest pattern
// vector spans several blocks, so full blocks are read from the unaligned caller buffer.
static void FlSha3_384UtUnalignedInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const FlSha3_384UtPatternVector* vector = &FlSha3_384UtPatternVectors[FL_SHA3_384_UT_LONGEST_PATTERN_VECTOR_INDEX];
	// A uint64_t array makes the start of the buffer 8-byte aligned, so offset 0 is aligned and offsets 1 to 7 are not.
	uint64_t alignedStorage[(FL_SHA3_384_UT_MULTI_BLOCK_PATTERN_SIZE + FL_SHA3_384_UT_MAX_MISALIGNMENT + sizeof(uint64_t) - 1) / sizeof(uint64_t)];
	uint8_t* buffer = (uint8_t*)alignedStorage;
	int allOffsetsMatch = 1;
	for (size_t offset = 0; offset <= FL_SHA3_384_UT_MAX_MISALIGNMENT; offset++)
	{
		memset(alignedStorage, 0, sizeof(alignedStorage));
		FlSha3_384UtFillPattern(vector->length, buffer + offset);
		uint8_t digest[FL_SHA3_384_DIGEST_SIZE];
		FlSha3_384UtCompute(vector->length, buffer + offset, digest);
		if (memcmp(digest, vector->digest, FL_SHA3_384_DIGEST_SIZE) != 0)
		{
			printf("  input offset %zu\n", offset);
			allOffsetsMatch = 0;
		}
	}
	FL_UT_CHECK(allOffsetsMatch, "FlSha3_384UtUnalignedInput");
}

// 64 KiB inputs passed in a single call, which absorbs full blocks directly from the caller's buffer.
static void FlSha3_384UtLargeSingleCall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t* buffer = (uint8_t*)malloc(FL_SHA3_384_UT_64_KIB_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlSha3_384UtLargeSingleCall_Allocation");
	if (buffer == NULL)
	{
		return;
	}
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];

	memset(buffer, 0x00, FL_SHA3_384_UT_64_KIB_SIZE);
	FlSha3_384UtCompute(FL_SHA3_384_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtLargeSingleCall_ZeroBytes");

	memset(buffer, 0xFF, FL_SHA3_384_UT_64_KIB_SIZE);
	FlSha3_384UtCompute(FL_SHA3_384_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtLargeSingleCall_FfBytes");

	free(buffer);
}

// FlSha3_384FinishHash must write exactly FL_SHA3_384_DIGEST_SIZE bytes, also to an unaligned buffer.
static void FlSha3_384UtDigestWriteBounds(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t buffer[FL_SHA3_384_UT_GUARD_SIZE + 1 + FL_SHA3_384_DIGEST_SIZE + FL_SHA3_384_UT_GUARD_SIZE];
	for (size_t digestOffset = FL_SHA3_384_UT_GUARD_SIZE; digestOffset <= FL_SHA3_384_UT_GUARD_SIZE + 1; digestOffset++)
	{
		memset(buffer, FL_SHA3_384_UT_GUARD_BYTE, sizeof(buffer));
		FlSha3_384UtCompute(sizeof(data) - 1, data, buffer + digestOffset);
		FL_UT_CHECK(memcmp(buffer + digestOffset, FL_SHA3_384_UT_EXPECTED_ABC, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtDigestWriteBounds_Digest");
		int guardsIntact = 1;
		for (size_t i = 0; i < sizeof(buffer); i++)
		{
			int isDigestByte = i >= digestOffset && i < digestOffset + FL_SHA3_384_DIGEST_SIZE;
			if (!isDigestByte && buffer[i] != FL_SHA3_384_UT_GUARD_BYTE)
			{
				guardsIntact = 0;
			}
		}
		FL_UT_CHECK(guardsIntact, "FlSha3_384UtDigestWriteBounds_Guards");
	}
}

// A context filled with garbage before initialization, and a context reused after it has
// been finished, must both give correct digests.
static void FlSha3_384UtContextReuseAndGarbageInit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataAbc[] = "abc";
	static const uint8_t dataFox[] = "The quick brown fox jumps over the lazy dog";
	static const uint8_t dataA[] = { 'a' };
	uint8_t digest[FL_SHA3_384_DIGEST_SIZE];

	// The garbage also puts a block offset far beyond the block size into the context, which initialization must reset.
	FlSha3_384Context hashContext;
	memset(&hashContext, FL_SHA3_384_UT_GARBAGE_BYTE, sizeof(hashContext));
	FlSha3_384CreateHash(&hashContext);
	FlSha3_384HashData(&hashContext, sizeof(dataAbc) - 1, dataAbc);
	FlSha3_384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_ABC, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtContextReuseAndGarbageInit_Garbage");

	FlSha3_384CreateHash(&hashContext);
	FlSha3_384HashData(&hashContext, sizeof(dataFox) - 1, dataFox);
	FlSha3_384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtContextReuseAndGarbageInit_Reuse");

	// Reuse after a multi-block calculation that left a partial block offset and a fully mixed state in the context.
	uint8_t pattern[FL_SHA3_384_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha3_384UtFillPattern(sizeof(pattern), pattern);
	FlSha3_384CreateHash(&hashContext);
	FlSha3_384HashData(&hashContext, sizeof(pattern), pattern);
	FlSha3_384FinishHash(&hashContext, digest);
	FlSha3_384CreateHash(&hashContext);
	FlSha3_384HashData(&hashContext, sizeof(dataA), dataA);
	FlSha3_384FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_384_UT_EXPECTED_BYTE_A, FL_SHA3_384_DIGEST_SIZE) == 0, "FlSha3_384UtContextReuseAndGarbageInit_ReuseAfterMultiBlock");
}

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlSha3_384UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlSha3_384UtEmptyInput);
	FL_UT_RUN_CASE(FlSha3_384UtQuickBrownFox);
	FL_UT_RUN_CASE(FlSha3_384UtHelloWorld);
	FL_UT_RUN_CASE(FlSha3_384UtSingleByteA);
	FL_UT_RUN_CASE(FlSha3_384UtStringAbc);
	FL_UT_RUN_CASE(FlSha3_384UtDigitString);
	FL_UT_RUN_CASE(FlSha3_384UtLowercaseAlphabet);
	FL_UT_RUN_CASE(FlSha3_384UtSanttuTestData);
	FL_UT_RUN_CASE(FlSha3_384Ut64KiBZeroBytes);
	FL_UT_RUN_CASE(FlSha3_384Ut64KiBFfBytes);
	FL_UT_RUN_CASE(FlSha3_384UtStreamingEquality);
	FL_UT_RUN_CASE(FlSha3_384UtZeroLengthChunkNoEffect);
	FL_UT_RUN_CASE(FlSha3_384UtDeterminism);
	FL_UT_RUN_CASE(FlSha3_384UtDifferentInputsDifferentOutput);
	FL_UT_RUN_CASE(FlSha3_384UtContextIsolation);
	FL_UT_RUN_CASE(FlSha3_384UtFips896BitMessage);
	FL_UT_RUN_CASE(FlSha3_384UtFips448BitMessage);
	FL_UT_RUN_CASE(FlSha3_384UtMillionA);
	FL_UT_RUN_CASE(FlSha3_384UtPaddingBoundaries);
	FL_UT_RUN_CASE(FlSha3_384UtStreamingAllSplitsMultiBlock);
	FL_UT_RUN_CASE(FlSha3_384UtUnalignedInput);
	FL_UT_RUN_CASE(FlSha3_384UtLargeSingleCall);
	FL_UT_RUN_CASE(FlSha3_384UtDigestWriteBounds);
	FL_UT_RUN_CASE(FlSha3_384UtContextReuseAndGarbageInit);
}
