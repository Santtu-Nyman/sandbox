/*
	SHA-512 unit tests.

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

		Unit tests for FlSha512CreateHash, FlSha512HashData and FlSha512FinishHash.

		Reference digests were obtained independently of this implementation
		with two tools that agree on every input: "certutil -hashfile <file>
		SHA512" on Windows and the .NET System.Security.Cryptography.SHA512
		class. The empty-input digest comes from .NET only, because certutil
		rejects zero-length files. The digests of "", "abc", the 448-bit and
		896-bit messages and one million 'a' characters are also the values
		published for FIPS 180-4.

		The pattern inputs are the bytes 0x00, 0x01, 0x02, ... with byte i
		equal to i modulo 256.
*/

#include "FlUt.h"
#include "../include/FlSha512.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FL_SHA512_UT_64_KIB_SIZE 65536
#define FL_SHA512_UT_MILLION_A_SIZE 1000000
#define FL_SHA512_UT_MILLION_A_CHUNK_BUFFER_SIZE 1000
// Size of the multi-block pattern used by the streaming and alignment tests. It is not
// smaller than the longest pattern in FlSha512UtPatternVectors.
#define FL_SHA512_UT_MULTI_BLOCK_PATTERN_SIZE 300
// The largest input misalignment tested, in bytes.
#define FL_SHA512_UT_MAX_MISALIGNMENT 15
// Number of guard bytes on each side of the digest buffer, and their value.
#define FL_SHA512_UT_GUARD_SIZE 16
#define FL_SHA512_UT_GUARD_BYTE 0xA5
// Value used to fill a context before initialization.
#define FL_SHA512_UT_GARBAGE_BYTE 0xCC

// ---------------------------------------------------------------------------
// Expected SHA-512 digests for known inputs.
// ---------------------------------------------------------------------------

// SHA512("") = cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e  (FIPS 180-4)
static const uint8_t FL_SHA512_UT_EXPECTED_EMPTY[FL_SHA512_DIGEST_SIZE] =
{
	0xCF, 0x83, 0xE1, 0x35, 0x7E, 0xEF, 0xB8, 0xBD,
	0xF1, 0x54, 0x28, 0x50, 0xD6, 0x6D, 0x80, 0x07,
	0xD6, 0x20, 0xE4, 0x05, 0x0B, 0x57, 0x15, 0xDC,
	0x83, 0xF4, 0xA9, 0x21, 0xD3, 0x6C, 0xE9, 0xCE,
	0x47, 0xD0, 0xD1, 0x3C, 0x5D, 0x85, 0xF2, 0xB0,
	0xFF, 0x83, 0x18, 0xD2, 0x87, 0x7E, 0xEC, 0x2F,
	0x63, 0xB9, 0x31, 0xBD, 0x47, 0x41, 0x7A, 0x81,
	0xA5, 0x38, 0x32, 0x7A, 0xF9, 0x27, 0xDA, 0x3E
};

// SHA512("The quick brown fox jumps over the lazy dog")
static const uint8_t FL_SHA512_UT_EXPECTED_QUICK_BROWN_FOX[FL_SHA512_DIGEST_SIZE] =
{
	0x07, 0xE5, 0x47, 0xD9, 0x58, 0x6F, 0x6A, 0x73,
	0xF7, 0x3F, 0xBA, 0xC0, 0x43, 0x5E, 0xD7, 0x69,
	0x51, 0x21, 0x8F, 0xB7, 0xD0, 0xC8, 0xD7, 0x88,
	0xA3, 0x09, 0xD7, 0x85, 0x43, 0x6B, 0xBB, 0x64,
	0x2E, 0x93, 0xA2, 0x52, 0xA9, 0x54, 0xF2, 0x39,
	0x12, 0x54, 0x7D, 0x1E, 0x8A, 0x3B, 0x5E, 0xD6,
	0xE1, 0xBF, 0xD7, 0x09, 0x78, 0x21, 0x23, 0x3F,
	0xA0, 0x53, 0x8F, 0x3D, 0xB8, 0x54, 0xFE, 0xE6
};

// SHA512("Hello world")
static const uint8_t FL_SHA512_UT_EXPECTED_HELLO_WORLD[FL_SHA512_DIGEST_SIZE] =
{
	0xB7, 0xF7, 0x83, 0xBA, 0xED, 0x82, 0x97, 0xF0,
	0xDB, 0x91, 0x74, 0x62, 0x18, 0x4F, 0xF4, 0xF0,
	0x8E, 0x69, 0xC2, 0xD5, 0xE5, 0xF7, 0x9A, 0x94,
	0x26, 0x00, 0xF9, 0x72, 0x5F, 0x58, 0xCE, 0x1F,
	0x29, 0xC1, 0x81, 0x39, 0xBF, 0x80, 0xB0, 0x6C,
	0x0F, 0xFF, 0x2B, 0xDD, 0x34, 0x73, 0x84, 0x52,
	0xEC, 0xF4, 0x0C, 0x48, 0x8C, 0x22, 0xA7, 0xE3,
	0xD8, 0x0C, 0xDF, 0x6F, 0x9C, 0x1C, 0x0D, 0x47
};

// SHA512("a")
static const uint8_t FL_SHA512_UT_EXPECTED_BYTE_A[FL_SHA512_DIGEST_SIZE] =
{
	0x1F, 0x40, 0xFC, 0x92, 0xDA, 0x24, 0x16, 0x94,
	0x75, 0x09, 0x79, 0xEE, 0x6C, 0xF5, 0x82, 0xF2,
	0xD5, 0xD7, 0xD2, 0x8E, 0x18, 0x33, 0x5D, 0xE0,
	0x5A, 0xBC, 0x54, 0xD0, 0x56, 0x0E, 0x0F, 0x53,
	0x02, 0x86, 0x0C, 0x65, 0x2B, 0xF0, 0x8D, 0x56,
	0x02, 0x52, 0xAA, 0x5E, 0x74, 0x21, 0x05, 0x46,
	0xF3, 0x69, 0xFB, 0xBB, 0xCE, 0x8C, 0x12, 0xCF,
	0xC7, 0x95, 0x7B, 0x26, 0x52, 0xFE, 0x9A, 0x75
};

// SHA512("abc")  (FIPS 180-4)
static const uint8_t FL_SHA512_UT_EXPECTED_ABC[FL_SHA512_DIGEST_SIZE] =
{
	0xDD, 0xAF, 0x35, 0xA1, 0x93, 0x61, 0x7A, 0xBA,
	0xCC, 0x41, 0x73, 0x49, 0xAE, 0x20, 0x41, 0x31,
	0x12, 0xE6, 0xFA, 0x4E, 0x89, 0xA9, 0x7E, 0xA2,
	0x0A, 0x9E, 0xEE, 0xE6, 0x4B, 0x55, 0xD3, 0x9A,
	0x21, 0x92, 0x99, 0x2A, 0x27, 0x4F, 0xC1, 0xA8,
	0x36, 0xBA, 0x3C, 0x23, 0xA3, 0xFE, 0xEB, 0xBD,
	0x45, 0x4D, 0x44, 0x23, 0x64, 0x3C, 0xE8, 0x0E,
	0x2A, 0x9A, 0xC9, 0x4F, 0xA5, 0x4C, 0xA4, 0x9F
};

// SHA512("123456789")
static const uint8_t FL_SHA512_UT_EXPECTED_123456789[FL_SHA512_DIGEST_SIZE] =
{
	0xD9, 0xE6, 0x76, 0x2D, 0xD1, 0xC8, 0xEA, 0xF6,
	0xD6, 0x1B, 0x3C, 0x61, 0x92, 0xFC, 0x40, 0x8D,
	0x4D, 0x6D, 0x5F, 0x11, 0x76, 0xD0, 0xC2, 0x91,
	0x69, 0xBC, 0x24, 0xE7, 0x1C, 0x3F, 0x27, 0x4A,
	0xD2, 0x7F, 0xCD, 0x58, 0x11, 0xB3, 0x13, 0xD6,
	0x81, 0xF7, 0xE5, 0x5E, 0xC0, 0x2D, 0x73, 0xD4,
	0x99, 0xC9, 0x54, 0x55, 0xB6, 0xB5, 0xBB, 0x50,
	0x3A, 0xCF, 0x57, 0x4F, 0xBA, 0x8F, 0xFE, 0x85
};

// SHA512("abcdefghijklmnopqrstuvwxyz")
static const uint8_t FL_SHA512_UT_EXPECTED_LOWERCASE_ALPHABET[FL_SHA512_DIGEST_SIZE] =
{
	0x4D, 0xBF, 0xF8, 0x6C, 0xC2, 0xCA, 0x1B, 0xAE,
	0x1E, 0x16, 0x46, 0x8A, 0x05, 0xCB, 0x98, 0x81,
	0xC9, 0x7F, 0x17, 0x53, 0xBC, 0xE3, 0x61, 0x90,
	0x34, 0x89, 0x8F, 0xAA, 0x1A, 0xAB, 0xE4, 0x29,
	0x95, 0x5A, 0x1B, 0xF8, 0xEC, 0x48, 0x3D, 0x74,
	0x21, 0xFE, 0x3C, 0x16, 0x46, 0x61, 0x3A, 0x59,
	0xED, 0x54, 0x41, 0xFB, 0x0F, 0x32, 0x13, 0x89,
	0xF7, 0x7F, 0x48, 0xA8, 0x79, 0xC7, 0xB1, 0xF1
};

// SHA512("Test data of Santtu S. Nyman")
static const uint8_t FL_SHA512_UT_EXPECTED_SANTTU_TEST_DATA[FL_SHA512_DIGEST_SIZE] =
{
	0x18, 0x44, 0x55, 0xF5, 0xEF, 0x0F, 0x96, 0x5B,
	0xE7, 0x45, 0xBB, 0xB2, 0xD2, 0x6A, 0xC8, 0x76,
	0x05, 0x72, 0xD2, 0xC0, 0xD8, 0x3F, 0x27, 0xF7,
	0x69, 0x56, 0x74, 0x4B, 0x51, 0xF8, 0x6E, 0x3E,
	0xDF, 0xB1, 0xB0, 0x2F, 0x5F, 0x61, 0x44, 0xF3,
	0x83, 0x27, 0xEE, 0x64, 0xE5, 0x4E, 0x60, 0xA1,
	0x9D, 0xB7, 0x05, 0x21, 0xE3, 0x36, 0xE1, 0x0D,
	0xDD, 0x30, 0xE2, 0xB7, 0x4B, 0x52, 0x8B, 0xCB
};

// SHA512("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")  (FIPS 180-4, 448 bits)
static const uint8_t FL_SHA512_UT_EXPECTED_FIPS_448_BIT[FL_SHA512_DIGEST_SIZE] =
{
	0x20, 0x4A, 0x8F, 0xC6, 0xDD, 0xA8, 0x2F, 0x0A,
	0x0C, 0xED, 0x7B, 0xEB, 0x8E, 0x08, 0xA4, 0x16,
	0x57, 0xC1, 0x6E, 0xF4, 0x68, 0xB2, 0x28, 0xA8,
	0x27, 0x9B, 0xE3, 0x31, 0xA7, 0x03, 0xC3, 0x35,
	0x96, 0xFD, 0x15, 0xC1, 0x3B, 0x1B, 0x07, 0xF9,
	0xAA, 0x1D, 0x3B, 0xEA, 0x57, 0x78, 0x9C, 0xA0,
	0x31, 0xAD, 0x85, 0xC7, 0xA7, 0x1D, 0xD7, 0x03,
	0x54, 0xEC, 0x63, 0x12, 0x38, 0xCA, 0x34, 0x45
};

// SHA512("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu")  (FIPS 180-4, 896 bits)
static const uint8_t FL_SHA512_UT_EXPECTED_FIPS_896_BIT[FL_SHA512_DIGEST_SIZE] =
{
	0x8E, 0x95, 0x9B, 0x75, 0xDA, 0xE3, 0x13, 0xDA,
	0x8C, 0xF4, 0xF7, 0x28, 0x14, 0xFC, 0x14, 0x3F,
	0x8F, 0x77, 0x79, 0xC6, 0xEB, 0x9F, 0x7F, 0xA1,
	0x72, 0x99, 0xAE, 0xAD, 0xB6, 0x88, 0x90, 0x18,
	0x50, 0x1D, 0x28, 0x9E, 0x49, 0x00, 0xF7, 0xE4,
	0x33, 0x1B, 0x99, 0xDE, 0xC4, 0xB5, 0x43, 0x3A,
	0xC7, 0xD3, 0x29, 0xEE, 0xB6, 0xDD, 0x26, 0x54,
	0x5E, 0x96, 0xE5, 0x5B, 0x87, 0x4B, 0xE9, 0x09
};

// SHA512(64 KiB of 0x00 bytes)
static const uint8_t FL_SHA512_UT_EXPECTED_64KIB_ZERO_BYTES[FL_SHA512_DIGEST_SIZE] =
{
	0x73, 0xE4, 0x15, 0x39, 0x36, 0xDA, 0xB1, 0x98,
	0x39, 0x7B, 0x74, 0xEE, 0x9E, 0xFC, 0x26, 0x09,
	0x3D, 0xDA, 0x72, 0x1E, 0xAA, 0xB2, 0xF8, 0xD9,
	0x27, 0x86, 0x89, 0x11, 0x53, 0xB4, 0x5B, 0x04,
	0x26, 0x5A, 0x16, 0x1B, 0x16, 0x9C, 0x98, 0x8E,
	0xDB, 0x0D, 0xB2, 0xC5, 0x31, 0x24, 0x60, 0x7B,
	0x6E, 0xAA, 0xA8, 0x16, 0x55, 0x9C, 0x5C, 0xE5,
	0x4F, 0x3D, 0xBC, 0x9F, 0xA6, 0xA7, 0xA4, 0xB2
};

// SHA512(64 KiB of 0xFF bytes)
static const uint8_t FL_SHA512_UT_EXPECTED_64KIB_FF_BYTES[FL_SHA512_DIGEST_SIZE] =
{
	0x29, 0xA4, 0xC4, 0x6C, 0xAD, 0xCC, 0xA8, 0x02,
	0x60, 0xAD, 0x6B, 0x43, 0xD9, 0x3A, 0x4C, 0x46,
	0x63, 0x3E, 0xA0, 0xCE, 0xE5, 0x8C, 0x97, 0x4D,
	0xCE, 0xD7, 0x81, 0x6A, 0x2D, 0x35, 0xCD, 0x26,
	0x88, 0x62, 0x7A, 0x9E, 0x9A, 0x4B, 0x84, 0xD0,
	0x25, 0x5E, 0x8A, 0x86, 0x3B, 0x79, 0x50, 0x14,
	0xAD, 0x0C, 0x27, 0xC6, 0xBD, 0xA0, 0xE1, 0xC5,
	0x3C, 0xB5, 0x63, 0x4C, 0xD5, 0x8A, 0x42, 0xC5
};

// SHA512(1000000 x 'a')  (FIPS 180-4)
static const uint8_t FL_SHA512_UT_EXPECTED_MILLION_A[FL_SHA512_DIGEST_SIZE] =
{
	0xE7, 0x18, 0x48, 0x3D, 0x0C, 0xE7, 0x69, 0x64,
	0x4E, 0x2E, 0x42, 0xC7, 0xBC, 0x15, 0xB4, 0x63,
	0x8E, 0x1F, 0x98, 0xB1, 0x3B, 0x20, 0x44, 0x28,
	0x56, 0x32, 0xA8, 0x03, 0xAF, 0xA9, 0x73, 0xEB,
	0xDE, 0x0F, 0xF2, 0x44, 0x87, 0x7E, 0xA6, 0x0A,
	0x4C, 0xB0, 0x43, 0x2C, 0xE5, 0x77, 0xC3, 0x1B,
	0xEB, 0x00, 0x9C, 0x5C, 0x2C, 0x49, 0xAA, 0x2E,
	0x4E, 0xAD, 0xB2, 0x17, 0xAD, 0x8C, 0xC0, 0x9B
};

// A pattern input length and the expected digest of the pattern of that length.
typedef struct
{
	size_t length;
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
} FlSha512UtPatternVector;

// Pattern lengths around the padding boundaries of the first and second block. A message of
// up to 111 bytes in its last block leaves room for the 0x80 byte and the 16-byte length
// field. At 112 bytes the length field spills into an additional block.
static const FlSha512UtPatternVector FlSha512UtPatternVectors[] =
{
	{
		55,
		{
			0x68, 0x56, 0x64, 0x7F, 0x26, 0x9C, 0x2E, 0xE3,
			0xD8, 0x12, 0x8F, 0x0B, 0x25, 0x42, 0x76, 0x59,
			0xD8, 0x80, 0x64, 0x1E, 0xF3, 0x43, 0x30, 0x0D,
			0xD3, 0xCD, 0x46, 0x79, 0x16, 0x8F, 0x58, 0xD6,
			0x52, 0x7F, 0xDA, 0x70, 0xB4, 0xEB, 0xC8, 0x54,
			0xE2, 0x06, 0x5E, 0x17, 0x2B, 0x7D, 0x58, 0xC1,
			0x53, 0x69, 0x92, 0xC0, 0x81, 0x05, 0x99, 0x25,
			0x9B, 0xA8, 0x4A, 0x2B, 0x40, 0xC6, 0x54, 0x14
		}
	},
	{
		56,
		{
			0x8B, 0x12, 0xB2, 0xF6, 0xFE, 0x40, 0x0A, 0x51,
			0xD2, 0x96, 0x56, 0xE2, 0xB8, 0xC4, 0x2A, 0x1B,
			0xBF, 0xE6, 0xFC, 0xF3, 0xE4, 0x25, 0xDA, 0x43,
			0x0D, 0xB0, 0x5D, 0x1A, 0x2D, 0xDA, 0x14, 0x79,
			0x0D, 0xEE, 0x20, 0xFA, 0x8B, 0x22, 0xD8, 0x76,
			0x2A, 0xFF, 0xFE, 0x49, 0x88, 0xA5, 0xC9, 0x8A,
			0x44, 0x30, 0xD2, 0x2A, 0x17, 0xE4, 0x1E, 0x23,
			0xD9, 0x0F, 0xA6, 0x1A, 0xB7, 0x56, 0x71, 0xA9
		}
	},
	{
		63,
		{
			0x9D, 0xC9, 0xC5, 0x59, 0x8E, 0x55, 0xDC, 0x42,
			0x95, 0x56, 0x95, 0x32, 0x08, 0x39, 0x78, 0x8E,
			0x35, 0x3F, 0x1D, 0x7F, 0x6B, 0xA7, 0x4D, 0xF7,
			0x4C, 0x80, 0xA8, 0xA5, 0x2F, 0x46, 0x3C, 0x06,
			0x97, 0xF5, 0x7F, 0x68, 0x83, 0x5D, 0x14, 0x18,
			0xF4, 0xCE, 0x9B, 0x65, 0x30, 0xCD, 0x79, 0xBD,
			0x0F, 0x4C, 0x6F, 0x7E, 0x13, 0xC9, 0x3F, 0xEB,
			0x12, 0x18, 0xC0, 0xB6, 0x5C, 0x2C, 0x05, 0x61
		}
	},
	{
		64,
		{
			0xEE, 0x43, 0x20, 0xEB, 0xAF, 0x3F, 0xDB, 0x4F,
			0x2C, 0x83, 0x2B, 0x13, 0x72, 0x00, 0xC0, 0x8E,
			0x23, 0x5E, 0x0F, 0xA7, 0xBB, 0xD0, 0xEB, 0x17,
			0x40, 0xC7, 0x06, 0x3B, 0xA8, 0xA0, 0xD1, 0x51,
			0xDA, 0x77, 0xE0, 0x03, 0x39, 0x8E, 0x17, 0x14,
			0xA9, 0x55, 0xD4, 0x75, 0xB0, 0x5E, 0x3E, 0x95,
			0x0B, 0x63, 0x95, 0x03, 0xB4, 0x52, 0xEC, 0x18,
			0x5D, 0xE4, 0x22, 0x9B, 0xC4, 0x87, 0x39, 0x49
		}
	},
	{
		111,
		{
			0xA1, 0xA1, 0x11, 0x44, 0x9B, 0x19, 0x8D, 0x9B,
			0x1F, 0x53, 0x8B, 0xAD, 0x7F, 0x3F, 0xC1, 0x02,
			0x2B, 0x3A, 0x5B, 0x1A, 0x5E, 0x90, 0xA0, 0xBC,
			0x86, 0x0D, 0xE8, 0x51, 0x27, 0x46, 0xCB, 0xC3,
			0x15, 0x99, 0xE6, 0xC8, 0x34, 0xDE, 0x3A, 0x32,
			0x35, 0x32, 0x7A, 0xF0, 0xB5, 0x1F, 0xF5, 0x7B,
			0xF7, 0xAC, 0xF1, 0x97, 0x4A, 0x73, 0x01, 0x4D,
			0x9C, 0x39, 0x53, 0x81, 0x2E, 0xDC, 0x7C, 0x8D
		}
	},
	{
		112,
		{
			0xC5, 0xFB, 0xD7, 0x31, 0xD1, 0x9D, 0x2A, 0xE1,
			0x18, 0x0F, 0x00, 0x1B, 0xE7, 0x2C, 0x2C, 0x1A,
			0xAB, 0xA1, 0xD7, 0xB0, 0x94, 0xB3, 0x74, 0x88,
			0x80, 0xE2, 0x45, 0x93, 0xB8, 0xE1, 0x17, 0xA7,
			0x50, 0xE1, 0x1C, 0x1B, 0xD8, 0x67, 0xCC, 0x2F,
			0x96, 0xDA, 0xCE, 0x8C, 0x8B, 0x74, 0xAB, 0xD2,
			0xD5, 0xC4, 0xF2, 0x36, 0xBE, 0x44, 0x4E, 0x77,
			0xD3, 0x0D, 0x19, 0x16, 0x17, 0x40, 0x70, 0xB9
		}
	},
	{
		113,
		{
			0x61, 0xB2, 0xE7, 0x7D, 0xB6, 0x97, 0xDF, 0xE5,
			0x57, 0x1F, 0xFF, 0x3E, 0xD0, 0x6B, 0xD6, 0x0C,
			0x41, 0xE1, 0xE7, 0xB7, 0xC0, 0x8A, 0x80, 0xDE,
			0x01, 0xCB, 0x16, 0x52, 0x6D, 0x9A, 0x9A, 0x52,
			0xD6, 0x90, 0xDF, 0xBE, 0x79, 0x22, 0x78, 0xA6,
			0x0F, 0x6E, 0x2B, 0x4C, 0x57, 0xA9, 0x7C, 0x72,
			0x97, 0x73, 0xF2, 0x6E, 0x25, 0x8D, 0x23, 0x93,
			0x89, 0x0C, 0x98, 0x5D, 0x64, 0x5F, 0x67, 0x15
		}
	},
	{
		127,
		{
			0xEA, 0xB8, 0x96, 0x74, 0xFE, 0xAA, 0x34, 0xE2,
			0x7A, 0xEB, 0xEE, 0xFF, 0x3C, 0x0A, 0x4D, 0x70,
			0x07, 0x0B, 0xB8, 0x72, 0xD5, 0xE9, 0xF1, 0x86,
			0xCF, 0x1D, 0xBB, 0xDE, 0xE5, 0x17, 0xB6, 0xE3,
			0x57, 0x24, 0xD6, 0x29, 0xFF, 0x02, 0x5A, 0x5B,
			0x07, 0x18, 0x5E, 0x91, 0x1A, 0xDA, 0x7E, 0x3C,
			0x8A, 0xCF, 0x83, 0x0A, 0xA0, 0xE4, 0xF7, 0x17,
			0x77, 0xBD, 0x2D, 0x44, 0xF5, 0x04, 0xF7, 0xF0
		}
	},
	{
		128,
		{
			0x1D, 0xFF, 0xD5, 0xE3, 0xAD, 0xB7, 0x1D, 0x45,
			0xD2, 0x24, 0x59, 0x39, 0x66, 0x55, 0x21, 0xAE,
			0x00, 0x1A, 0x31, 0x7A, 0x03, 0x72, 0x0A, 0x45,
			0x73, 0x2B, 0xA1, 0x90, 0x0C, 0xA3, 0xB8, 0x35,
			0x1F, 0xC5, 0xC9, 0xB4, 0xCA, 0x51, 0x3E, 0xBA,
			0x6F, 0x80, 0xBC, 0x7B, 0x1D, 0x1F, 0xDA, 0xD4,
			0xAB, 0xD1, 0x34, 0x91, 0xCB, 0x82, 0x4D, 0x61,
			0xB0, 0x8D, 0x8C, 0x0E, 0x15, 0x61, 0xB3, 0xF7
		}
	},
	{
		129,
		{
			0x1D, 0x9D, 0xA5, 0x7F, 0xBB, 0xDA, 0xB0, 0x9A,
			0xFB, 0x35, 0x06, 0xAB, 0x2D, 0x22, 0x3D, 0x06,
			0x10, 0x9D, 0x65, 0xC1, 0xC8, 0xAD, 0x19, 0x7F,
			0x50, 0x13, 0x8F, 0x71, 0x4B, 0xC4, 0xC3, 0xF2,
			0xFE, 0x57, 0x87, 0x92, 0x26, 0x39, 0xC6, 0x80,
			0xAC, 0xAD, 0x1C, 0x65, 0x1F, 0x95, 0x59, 0x90,
			0x42, 0x59, 0x54, 0xCE, 0x2C, 0xBA, 0x0C, 0x5C,
			0xC8, 0x3F, 0x26, 0x67, 0xD8, 0x78, 0xEB, 0x0F
		}
	},
	{
		239,
		{
			0xCB, 0x4C, 0x7F, 0xD5, 0x22, 0x75, 0x6D, 0x57,
			0x81, 0xAD, 0x3A, 0x4F, 0x59, 0x0A, 0x1D, 0x86,
			0x29, 0x06, 0xB9, 0x60, 0xE7, 0x72, 0x01, 0x36,
			0xCB, 0x3F, 0xB3, 0x6B, 0x56, 0x3C, 0xAA, 0x1E,
			0xA5, 0x68, 0x91, 0x34, 0x29, 0x1F, 0xA7, 0x9C,
			0x80, 0xCC, 0xC2, 0xB4, 0x09, 0x2B, 0x41, 0xDF,
			0x32, 0xEB, 0xDC, 0xB3, 0x6D, 0xBE, 0x79, 0xDB,
			0x48, 0x34, 0x40, 0x22, 0x8C, 0x16, 0x22, 0xA8
		}
	},
	{
		240,
		{
			0x6C, 0x48, 0x46, 0x6C, 0x9F, 0x6C, 0x07, 0xE4,
			0xAB, 0x76, 0x2C, 0x69, 0x6B, 0x7E, 0xEB, 0x35,
			0xCF, 0xE2, 0x36, 0xFC, 0xA7, 0x36, 0x83, 0xE5,
			0xFA, 0xB8, 0x73, 0xAC, 0x34, 0x89, 0xB4, 0xD2,
			0xEB, 0x3D, 0x7A, 0xFC, 0xCE, 0x7E, 0x81, 0x65,
			0xDB, 0xBF, 0x37, 0xAD, 0xED, 0x3B, 0x5B, 0x0C,
			0x88, 0x9C, 0x0B, 0x7E, 0x0F, 0x17, 0x90, 0xA8,
			0x33, 0x0D, 0x86, 0x77, 0x42, 0x9D, 0x91, 0xA5
		}
	},
	{
		241,
		{
			0x4F, 0x66, 0x34, 0x84, 0xEF, 0xCA, 0x75, 0x8D,
			0x67, 0x01, 0x47, 0x75, 0x8A, 0x5D, 0x4D, 0x9E,
			0x59, 0x33, 0xFE, 0x22, 0xC0, 0xA1, 0xDC, 0x01,
			0xF9, 0x54, 0x73, 0x8F, 0xF8, 0x31, 0x0A, 0x65,
			0x15, 0xB3, 0xEC, 0x42, 0x09, 0x44, 0x49, 0x07,
			0x5E, 0xD6, 0x78, 0xC5, 0x5E, 0xE0, 0x01, 0xA4,
			0xFB, 0x91, 0xB1, 0x08, 0x1D, 0xFA, 0xE6, 0xAB,
			0x83, 0x86, 0x0B, 0x7B, 0x4C, 0xC7, 0xB4, 0xAB
		}
	},
	{
		255,
		{
			0x15, 0x02, 0x5C, 0x9D, 0x13, 0x58, 0x61, 0xFF,
			0x5A, 0x54, 0x9D, 0xF0, 0xBF, 0xD6, 0xC3, 0x98,
			0xFD, 0x12, 0x66, 0x13, 0x49, 0x6D, 0x4E, 0x97,
			0x62, 0x76, 0x51, 0xE6, 0x8B, 0x7B, 0x1F, 0x80,
			0x40, 0x7F, 0x18, 0x7D, 0x79, 0x78, 0x46, 0x4F,
			0x0F, 0x78, 0xBF, 0xEE, 0xA7, 0x87, 0x60, 0x0F,
			0xAA, 0xEB, 0xBE, 0x99, 0x1E, 0xDD, 0xB6, 0x06,
			0x71, 0xCD, 0x0C, 0xE8, 0x74, 0xF0, 0xA7, 0x44
		}
	},
	{
		256,
		{
			0x1E, 0x7B, 0x80, 0xBC, 0x8E, 0xDC, 0x55, 0x2C,
			0x8F, 0xEE, 0xB2, 0x78, 0x0E, 0x11, 0x14, 0x77,
			0xE5, 0xBC, 0x70, 0x46, 0x5F, 0xAC, 0x1A, 0x77,
			0xB2, 0x9B, 0x35, 0x98, 0x0C, 0x3F, 0x0C, 0xE4,
			0xA0, 0x36, 0xA6, 0xC9, 0x46, 0x20, 0x36, 0x82,
			0x4B, 0xD5, 0x68, 0x01, 0xE6, 0x2A, 0xF7, 0xE9,
			0xFE, 0xBA, 0x5C, 0x22, 0xED, 0x8A, 0x5A, 0xF8,
			0x77, 0xBF, 0x7D, 0xE1, 0x17, 0xDC, 0xAC, 0x6D
		}
	},
	{
		257,
		{
			0xB0, 0x0A, 0xD2, 0x13, 0x42, 0x98, 0x8B, 0x64,
			0xEC, 0x9A, 0x44, 0xCD, 0x80, 0x0A, 0x8F, 0x02,
			0x2A, 0x3F, 0xBC, 0xC0, 0x18, 0xB9, 0x5B, 0x87,
			0xD3, 0x5D, 0x80, 0x13, 0x4F, 0x7E, 0x47, 0xF6,
			0xDB, 0x8E, 0x69, 0xB2, 0xD7, 0x93, 0x01, 0x12,
			0x14, 0x02, 0xB2, 0xCD, 0xB0, 0x29, 0xE3, 0xE5,
			0x92, 0xA5, 0x31, 0x28, 0xCB, 0x54, 0xA6, 0x48,
			0xE7, 0xDD, 0x24, 0x0A, 0xC1, 0x16, 0x2C, 0xB2
		}
	}
};

#define FL_SHA512_UT_PATTERN_VECTOR_COUNT (sizeof(FlSha512UtPatternVectors) / sizeof(FlSha512UtPatternVectors[0]))
// The last vector of the table is the longest one. It spans three blocks.
#define FL_SHA512_UT_LONGEST_PATTERN_VECTOR_INDEX (FL_SHA512_UT_PATTERN_VECTOR_COUNT - 1)

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// Computes the SHA-512 of a buffer in a single call.
static void FlSha512UtCompute(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const void* data, _Out_writes_bytes_all_(FL_SHA512_DIGEST_SIZE) uint8_t* digest)
{
	FlSha512Context hashContext;
	FlSha512CreateHash(&hashContext);
	FlSha512HashData(&hashContext, dataSize, data);
	FlSha512FinishHash(&hashContext, digest);
}

// Computes the SHA-512 of a buffer by passing it in chunks of chunkSize bytes, with a shorter last chunk.
static void FlSha512UtComputeInChunks(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t chunkSize, _Out_writes_bytes_all_(FL_SHA512_DIGEST_SIZE) uint8_t* digest)
{
	FlSha512Context hashContext;
	FlSha512CreateHash(&hashContext);
	for (size_t offset = 0; offset < dataSize; offset += chunkSize)
	{
		size_t remainingSize = dataSize - offset;
		FlSha512HashData(&hashContext, remainingSize < chunkSize ? remainingSize : chunkSize, data + offset);
	}
	FlSha512FinishHash(&hashContext, digest);
}

// Fills a buffer with the pattern in which byte i is i modulo 256.
static void FlSha512UtFillPattern(_In_ size_t size, _Out_writes_bytes_all_(size) uint8_t* buffer)
{
	for (size_t i = 0; i < size; i++)
	{
		buffer[i] = (uint8_t)(i & 0xFF);
	}
}

// ---------------------------------------------------------------------------
// Test cases
// ---------------------------------------------------------------------------

// SHA-512 of empty input must equal the FIPS 180-4 reference value.
static void FlSha512UtEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(0, emptyData, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_EMPTY, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtEmptyInput");

	// Finishing directly after initialization is also the digest of empty input.
	FlSha512Context hashContext;
	FlSha512CreateHash(&hashContext);
	FlSha512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_EMPTY, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtEmptyInput_NoHashDataCall");
}

// SHA-512("The quick brown fox jumps over the lazy dog").
static void FlSha512UtQuickBrownFox(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtQuickBrownFox");
}

// SHA-512("Hello world").
static void FlSha512UtHelloWorld(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Hello world";
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_HELLO_WORLD, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtHelloWorld");
}

// SHA-512("a").
static void FlSha512UtSingleByteA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = { 'a' };
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data), data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_BYTE_A, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtSingleByteA");
}

// SHA-512("abc"), the FIPS 180-4 one-block example.
static void FlSha512UtStringAbc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_ABC, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtStringAbc");
}

// SHA-512("123456789").
static void FlSha512UtDigitString(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "123456789";
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_123456789, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtDigitString");
}

// SHA-512("abcdefghijklmnopqrstuvwxyz").
static void FlSha512UtLowercaseAlphabet(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghijklmnopqrstuvwxyz";
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_LOWERCASE_ALPHABET, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtLowercaseAlphabet");
}

// SHA-512("Test data of Santtu S. Nyman").
static void FlSha512UtSanttuTestData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Test data of Santtu S. Nyman";
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_SANTTU_TEST_DATA, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtSanttuTestData");
}

// SHA-512(64 KiB of 0x00 bytes), fed one byte at a time.
static void FlSha512Ut64KiBZeroBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t zeroByte = 0x00;
	FlSha512Context hashContext;
	FlSha512CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA512_UT_64_KIB_SIZE; i++)
	{
		FlSha512HashData(&hashContext, 1, &zeroByte);
	}
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512Ut64KiBZeroBytes");
}

// SHA-512(64 KiB of 0xFF bytes), fed one byte at a time.
static void FlSha512Ut64KiBFfBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t ffByte = 0xFF;
	FlSha512Context hashContext;
	FlSha512CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA512_UT_64_KIB_SIZE; i++)
	{
		FlSha512HashData(&hashContext, 1, &ffByte);
	}
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512Ut64KiBFfBytes");
}

// Feeding data in multiple chunks must produce the same digest as a single call.
static void FlSha512UtStreamingEquality(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t wholeDigest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, wholeDigest);
	FL_UT_CHECK(memcmp(wholeDigest, FL_SHA512_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtStreamingEquality_Whole");

	// Split 1 + remainder.
	{
		FlSha512Context hashContext;
		FlSha512CreateHash(&hashContext);
		FlSha512HashData(&hashContext, 1, data);
		FlSha512HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtStreamingEquality_1_rest");
	}

	// Split at midpoint.
	{
		size_t midpoint = (sizeof(data) - 1) / 2;
		FlSha512Context hashContext;
		FlSha512CreateHash(&hashContext);
		FlSha512HashData(&hashContext, midpoint, data);
		FlSha512HashData(&hashContext, sizeof(data) - 1 - midpoint, data + midpoint);
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtStreamingEquality_mid");
	}

	// One byte at a time.
	{
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtStreamingEquality_1x43");
	}

	// Split at every possible position within a short input.
	{
		static const uint8_t shortData[] = "abcd";
		uint8_t expectedShort[FL_SHA512_DIGEST_SIZE];
		FlSha512UtCompute(sizeof(shortData) - 1, shortData, expectedShort);
		int allSplitsMatch = 1;
		for (size_t n = sizeof(shortData) - 1, splitAt = 1; splitAt < n; splitAt++)
		{
			FlSha512Context hashContext;
			FlSha512CreateHash(&hashContext);
			FlSha512HashData(&hashContext, splitAt, shortData);
			FlSha512HashData(&hashContext, n - splitAt, shortData + splitAt);
			uint8_t digest[FL_SHA512_DIGEST_SIZE];
			FlSha512FinishHash(&hashContext, digest);
			if (memcmp(digest, expectedShort, FL_SHA512_DIGEST_SIZE) != 0)
			{
				allSplitsMatch = 0;
				break;
			}
		}
		FL_UT_CHECK(allSplitsMatch, "FlSha512UtStreamingEquality_AllSplits");
	}
}

// Passing a zero-length chunk must not alter the digest.
static void FlSha512UtZeroLengthChunkNoEffect(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";

	// Zero-length call before actual data.
	{
		FlSha512Context hashContext;
		FlSha512CreateHash(&hashContext);
		FlSha512HashData(&hashContext, 0, data);
		FlSha512HashData(&hashContext, sizeof(data) - 1, data);
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_ABC, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtZeroLengthChunkNoEffect_Before");
	}

	// Zero-length call after actual data.
	{
		FlSha512Context hashContext;
		FlSha512CreateHash(&hashContext);
		FlSha512HashData(&hashContext, sizeof(data) - 1, data);
		FlSha512HashData(&hashContext, 0, data);
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_ABC, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtZeroLengthChunkNoEffect_After");
	}

	// Zero-length call in the middle of actual data.
	{
		FlSha512Context hashContext;
		FlSha512CreateHash(&hashContext);
		FlSha512HashData(&hashContext, 1, data);
		FlSha512HashData(&hashContext, 0, data);
		FlSha512HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_ABC, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtZeroLengthChunkNoEffect_Middle");
	}

	// Zero-length call exactly at a block boundary, where the context buffer is empty but blocks have been processed.
	{
		uint8_t pattern[FL_SHA512_UT_MULTI_BLOCK_PATTERN_SIZE];
		FlSha512UtFillPattern(sizeof(pattern), pattern);
		const FlSha512UtPatternVector* vector = &FlSha512UtPatternVectors[FL_SHA512_UT_LONGEST_PATTERN_VECTOR_INDEX];
		FlSha512Context hashContext;
		FlSha512CreateHash(&hashContext);
		FlSha512HashData(&hashContext, FL_SHA512_BLOCK_SIZE, pattern);
		FlSha512HashData(&hashContext, 0, pattern + FL_SHA512_BLOCK_SIZE);
		FlSha512HashData(&hashContext, vector->length - FL_SHA512_BLOCK_SIZE, pattern + FL_SHA512_BLOCK_SIZE);
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtZeroLengthChunkNoEffect_BlockBoundary");
	}
}

// Same input must always produce the same digest (no hidden mutable state).
static void FlSha512UtDeterminism(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t firstDigest[FL_SHA512_DIGEST_SIZE];
	uint8_t secondDigest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, firstDigest);
	FlSha512UtCompute(sizeof(data) - 1, data, secondDigest);
	FL_UT_CHECK(memcmp(firstDigest, secondDigest, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtDeterminism");
}

// Two known-distinct inputs must produce different digests.
static void FlSha512UtDifferentInputsDifferentOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = { 'a' };
	static const uint8_t dataB[] = { 'b' };
	uint8_t digestA[FL_SHA512_DIGEST_SIZE];
	uint8_t digestB[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(dataA), dataA, digestA);
	FlSha512UtCompute(sizeof(dataB), dataB, digestB);
	FL_UT_CHECK(memcmp(digestA, digestB, FL_SHA512_DIGEST_SIZE) != 0, "FlSha512UtDifferentInputsDifferentOutput_1byte");

	static const uint8_t dataC[] = "abc";
	static const uint8_t dataD[] = "cba";
	uint8_t digestC[FL_SHA512_DIGEST_SIZE];
	uint8_t digestD[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(dataC) - 1, dataC, digestC);
	FlSha512UtCompute(sizeof(dataD) - 1, dataD, digestD);
	FL_UT_CHECK(memcmp(digestC, digestD, FL_SHA512_DIGEST_SIZE) != 0, "FlSha512UtDifferentInputsDifferentOutput_Reversed");

	// Inputs that differ only in length, where the extra bytes are zeros.
	static const uint8_t zeroBytes[2] = { 0x00, 0x00 };
	uint8_t digestOneZero[FL_SHA512_DIGEST_SIZE];
	uint8_t digestTwoZeros[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(1, zeroBytes, digestOneZero);
	FlSha512UtCompute(2, zeroBytes, digestTwoZeros);
	FL_UT_CHECK(memcmp(digestOneZero, digestTwoZeros, FL_SHA512_DIGEST_SIZE) != 0, "FlSha512UtDifferentInputsDifferentOutput_LengthOnly");
}

// Two interleaved SHA-512 computations must not interfere with each other.
static void FlSha512UtContextIsolation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = "abc";
	static const uint8_t dataB[] = "123";
	uint8_t expectedA[FL_SHA512_DIGEST_SIZE];
	uint8_t expectedB[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(dataA) - 1, dataA, expectedA);
	FlSha512UtCompute(sizeof(dataB) - 1, dataB, expectedB);

	// Interleave byte-by-byte updates to both contexts.
	FlSha512Context hashContextA;
	FlSha512Context hashContextB;
	FlSha512CreateHash(&hashContextA);
	FlSha512CreateHash(&hashContextB);
	for (size_t n = sizeof(dataA) - 1, i = 0; i < n; i++)
	{
		FlSha512HashData(&hashContextA, 1, dataA + i);
		FlSha512HashData(&hashContextB, 1, dataB + i);
	}

	uint8_t digestA[FL_SHA512_DIGEST_SIZE];
	uint8_t digestB[FL_SHA512_DIGEST_SIZE];
	FlSha512FinishHash(&hashContextA, digestA);
	FlSha512FinishHash(&hashContextB, digestB);
	FL_UT_CHECK(memcmp(digestA, expectedA, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtContextIsolation_A");
	FL_UT_CHECK(memcmp(digestB, expectedB, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtContextIsolation_B");
	FL_UT_CHECK(memcmp(digestA, FL_SHA512_UT_EXPECTED_ABC, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtContextIsolation_A_Reference");
}

// The FIPS 180-4 two-block example (896 bits, 112 bytes). The message fills the first block
// up to the length field, so the padding and the length go to a second block.
static void FlSha512UtFipsTwoBlockMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_FIPS_896_BIT, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtFipsTwoBlockMessage");
	FlSha512UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_FIPS_896_BIT, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtFipsTwoBlockMessage_ByteByByte");
}

// The FIPS 180-4 448-bit (56-byte) message.
static void FlSha512UtFips448BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_FIPS_448_BIT, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtFips448BitMessage");
}

// One million 'a' characters (FIPS 180-4), fed in chunks of uneven sizes so that the
// buffered and direct paths of FlSha512HashData alternate.
static void FlSha512UtMillionA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t chunkSizes[] = { 1, 127, 128, 129, 1000, 333, 255, 256, 7 };
	uint8_t chunkBuffer[FL_SHA512_UT_MILLION_A_CHUNK_BUFFER_SIZE];
	memset(chunkBuffer, 'a', sizeof(chunkBuffer));

	FlSha512Context hashContext;
	FlSha512CreateHash(&hashContext);
	size_t hashedSize = 0;
	size_t chunkSizeIndex = 0;
	while (hashedSize < FL_SHA512_UT_MILLION_A_SIZE)
	{
		size_t chunkSize = chunkSizes[chunkSizeIndex];
		chunkSizeIndex = (chunkSizeIndex + 1) % (sizeof(chunkSizes) / sizeof(chunkSizes[0]));
		if (chunkSize > sizeof(chunkBuffer))
		{
			chunkSize = sizeof(chunkBuffer);
		}
		if (chunkSize > FL_SHA512_UT_MILLION_A_SIZE - hashedSize)
		{
			chunkSize = FL_SHA512_UT_MILLION_A_SIZE - hashedSize;
		}
		FlSha512HashData(&hashContext, chunkSize, chunkBuffer);
		hashedSize += chunkSize;
	}
	uint8_t digest[FL_SHA512_DIGEST_SIZE];
	FlSha512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_MILLION_A, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtMillionA");
}

// Pattern inputs whose lengths are around the padding boundaries, hashed in one call and one byte at a time.
static void FlSha512UtPaddingBoundaries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA512_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha512UtFillPattern(sizeof(pattern), pattern);
	for (size_t i = 0; i < FL_SHA512_UT_PATTERN_VECTOR_COUNT; i++)
	{
		const FlSha512UtPatternVector* vector = &FlSha512UtPatternVectors[i];
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512UtCompute(vector->length, pattern, digest);
		if (memcmp(digest, vector->digest, FL_SHA512_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (single call)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtPaddingBoundaries_SingleCall");
		FlSha512UtComputeInChunks(vector->length, pattern, 1, digest);
		if (memcmp(digest, vector->digest, FL_SHA512_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (byte by byte)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtPaddingBoundaries_ByteByByte");
	}
}

// A multi-block input split in every possible way into two and three chunks, and in fixed
// chunk sizes, must give the same digest as a single call.
static void FlSha512UtStreamingAllSplitsMultiBlock(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA512_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha512UtFillPattern(sizeof(pattern), pattern);
	uint8_t wholeDigest[FL_SHA512_DIGEST_SIZE];
	FlSha512UtCompute(sizeof(pattern), pattern, wholeDigest);

	// Every two-way split, including the empty first and last chunks.
	int allTwoWaySplitsMatch = 1;
	for (size_t splitAt = 0; splitAt <= sizeof(pattern); splitAt++)
	{
		FlSha512Context hashContext;
		FlSha512CreateHash(&hashContext);
		FlSha512HashData(&hashContext, splitAt, pattern);
		FlSha512HashData(&hashContext, sizeof(pattern) - splitAt, pattern + splitAt);
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512FinishHash(&hashContext, digest);
		if (memcmp(digest, wholeDigest, FL_SHA512_DIGEST_SIZE) != 0)
		{
			allTwoWaySplitsMatch = 0;
			break;
		}
	}
	FL_UT_CHECK(allTwoWaySplitsMatch, "FlSha512UtStreamingAllSplitsMultiBlock_TwoWay");

	// Every three-way split.
	int allThreeWaySplitsMatch = 1;
	for (size_t firstSplit = 0; firstSplit <= sizeof(pattern) && allThreeWaySplitsMatch; firstSplit++)
	{
		for (size_t secondSplit = firstSplit; secondSplit <= sizeof(pattern); secondSplit++)
		{
			FlSha512Context hashContext;
			FlSha512CreateHash(&hashContext);
			FlSha512HashData(&hashContext, firstSplit, pattern);
			FlSha512HashData(&hashContext, secondSplit - firstSplit, pattern + firstSplit);
			FlSha512HashData(&hashContext, sizeof(pattern) - secondSplit, pattern + secondSplit);
			uint8_t digest[FL_SHA512_DIGEST_SIZE];
			FlSha512FinishHash(&hashContext, digest);
			if (memcmp(digest, wholeDigest, FL_SHA512_DIGEST_SIZE) != 0)
			{
				allThreeWaySplitsMatch = 0;
				break;
			}
		}
	}
	FL_UT_CHECK(allThreeWaySplitsMatch, "FlSha512UtStreamingAllSplitsMultiBlock_ThreeWay");

	// Fixed chunk sizes around the block size.
	static const size_t chunkSizes[] = { 1, 7, 64, 127, 128, 129, 255 };
	int allChunkSizesMatch = 1;
	for (size_t n = sizeof(chunkSizes) / sizeof(chunkSizes[0]), i = 0; i < n; i++)
	{
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512UtComputeInChunks(sizeof(pattern), pattern, chunkSizes[i], digest);
		if (memcmp(digest, wholeDigest, FL_SHA512_DIGEST_SIZE) != 0)
		{
			printf("  chunk size %zu\n", chunkSizes[i]);
			allChunkSizesMatch = 0;
		}
	}
	FL_UT_CHECK(allChunkSizesMatch, "FlSha512UtStreamingAllSplitsMultiBlock_ChunkSizes");
}

// Input that is not aligned must give the same digest as aligned input. The longest pattern
// vector spans three blocks, so full blocks are read from the unaligned caller buffer.
static void FlSha512UtUnalignedInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const FlSha512UtPatternVector* vector = &FlSha512UtPatternVectors[FL_SHA512_UT_LONGEST_PATTERN_VECTOR_INDEX];
	// A uint64_t array makes the start of the buffer 8-byte aligned, so offset 0 is aligned and offsets 1 to 7 are not.
	uint64_t alignedStorage[(FL_SHA512_UT_MULTI_BLOCK_PATTERN_SIZE + FL_SHA512_UT_MAX_MISALIGNMENT + sizeof(uint64_t) - 1) / sizeof(uint64_t)];
	uint8_t* buffer = (uint8_t*)alignedStorage;
	int allOffsetsMatch = 1;
	for (size_t offset = 0; offset <= FL_SHA512_UT_MAX_MISALIGNMENT; offset++)
	{
		memset(alignedStorage, 0, sizeof(alignedStorage));
		FlSha512UtFillPattern(vector->length, buffer + offset);
		uint8_t digest[FL_SHA512_DIGEST_SIZE];
		FlSha512UtCompute(vector->length, buffer + offset, digest);
		if (memcmp(digest, vector->digest, FL_SHA512_DIGEST_SIZE) != 0)
		{
			printf("  input offset %zu\n", offset);
			allOffsetsMatch = 0;
		}
	}
	FL_UT_CHECK(allOffsetsMatch, "FlSha512UtUnalignedInput");
}

// 64 KiB inputs passed in a single call, which processes full blocks directly from the caller's buffer.
static void FlSha512UtLargeSingleCall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t* buffer = (uint8_t*)malloc(FL_SHA512_UT_64_KIB_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlSha512UtLargeSingleCall_Allocation");
	if (buffer == NULL)
	{
		return;
	}
	uint8_t digest[FL_SHA512_DIGEST_SIZE];

	memset(buffer, 0x00, FL_SHA512_UT_64_KIB_SIZE);
	FlSha512UtCompute(FL_SHA512_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtLargeSingleCall_ZeroBytes");

	memset(buffer, 0xFF, FL_SHA512_UT_64_KIB_SIZE);
	FlSha512UtCompute(FL_SHA512_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtLargeSingleCall_FfBytes");

	free(buffer);
}

// FlSha512FinishHash must write exactly FL_SHA512_DIGEST_SIZE bytes, also to an unaligned buffer.
static void FlSha512UtDigestWriteBounds(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t buffer[FL_SHA512_UT_GUARD_SIZE + 1 + FL_SHA512_DIGEST_SIZE + FL_SHA512_UT_GUARD_SIZE];
	for (size_t digestOffset = FL_SHA512_UT_GUARD_SIZE; digestOffset <= FL_SHA512_UT_GUARD_SIZE + 1; digestOffset++)
	{
		memset(buffer, FL_SHA512_UT_GUARD_BYTE, sizeof(buffer));
		FlSha512UtCompute(sizeof(data) - 1, data, buffer + digestOffset);
		FL_UT_CHECK(memcmp(buffer + digestOffset, FL_SHA512_UT_EXPECTED_ABC, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtDigestWriteBounds_Digest");
		int guardsIntact = 1;
		for (size_t i = 0; i < sizeof(buffer); i++)
		{
			int isDigestByte = i >= digestOffset && i < digestOffset + FL_SHA512_DIGEST_SIZE;
			if (!isDigestByte && buffer[i] != FL_SHA512_UT_GUARD_BYTE)
			{
				guardsIntact = 0;
			}
		}
		FL_UT_CHECK(guardsIntact, "FlSha512UtDigestWriteBounds_Guards");
	}
}

// A context filled with garbage before initialization, and a context reused after it has
// been finished, must both give correct digests.
static void FlSha512UtContextReuseAndGarbageInit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataAbc[] = "abc";
	static const uint8_t dataFox[] = "The quick brown fox jumps over the lazy dog";
	static const uint8_t dataA[] = { 'a' };
	uint8_t digest[FL_SHA512_DIGEST_SIZE];

	FlSha512Context hashContext;
	memset(&hashContext, FL_SHA512_UT_GARBAGE_BYTE, sizeof(hashContext));
	FlSha512CreateHash(&hashContext);
	FlSha512HashData(&hashContext, sizeof(dataAbc) - 1, dataAbc);
	FlSha512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_ABC, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtContextReuseAndGarbageInit_Garbage");

	FlSha512CreateHash(&hashContext);
	FlSha512HashData(&hashContext, sizeof(dataFox) - 1, dataFox);
	FlSha512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtContextReuseAndGarbageInit_Reuse");

	// Reuse after a multi-block calculation that left the padding of two blocks in the buffer.
	uint8_t pattern[FL_SHA512_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha512UtFillPattern(sizeof(pattern), pattern);
	FlSha512CreateHash(&hashContext);
	FlSha512HashData(&hashContext, sizeof(pattern), pattern);
	FlSha512FinishHash(&hashContext, digest);
	FlSha512CreateHash(&hashContext);
	FlSha512HashData(&hashContext, sizeof(dataA), dataA);
	FlSha512FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA512_UT_EXPECTED_BYTE_A, FL_SHA512_DIGEST_SIZE) == 0, "FlSha512UtContextReuseAndGarbageInit_ReuseAfterMultiBlock");
}

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlSha512UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlSha512UtEmptyInput);
	FL_UT_RUN_CASE(FlSha512UtQuickBrownFox);
	FL_UT_RUN_CASE(FlSha512UtHelloWorld);
	FL_UT_RUN_CASE(FlSha512UtSingleByteA);
	FL_UT_RUN_CASE(FlSha512UtStringAbc);
	FL_UT_RUN_CASE(FlSha512UtDigitString);
	FL_UT_RUN_CASE(FlSha512UtLowercaseAlphabet);
	FL_UT_RUN_CASE(FlSha512UtSanttuTestData);
	FL_UT_RUN_CASE(FlSha512Ut64KiBZeroBytes);
	FL_UT_RUN_CASE(FlSha512Ut64KiBFfBytes);
	FL_UT_RUN_CASE(FlSha512UtStreamingEquality);
	FL_UT_RUN_CASE(FlSha512UtZeroLengthChunkNoEffect);
	FL_UT_RUN_CASE(FlSha512UtDeterminism);
	FL_UT_RUN_CASE(FlSha512UtDifferentInputsDifferentOutput);
	FL_UT_RUN_CASE(FlSha512UtContextIsolation);
	FL_UT_RUN_CASE(FlSha512UtFipsTwoBlockMessage);
	FL_UT_RUN_CASE(FlSha512UtFips448BitMessage);
	FL_UT_RUN_CASE(FlSha512UtMillionA);
	FL_UT_RUN_CASE(FlSha512UtPaddingBoundaries);
	FL_UT_RUN_CASE(FlSha512UtStreamingAllSplitsMultiBlock);
	FL_UT_RUN_CASE(FlSha512UtUnalignedInput);
	FL_UT_RUN_CASE(FlSha512UtLargeSingleCall);
	FL_UT_RUN_CASE(FlSha512UtDigestWriteBounds);
	FL_UT_RUN_CASE(FlSha512UtContextReuseAndGarbageInit);
}
