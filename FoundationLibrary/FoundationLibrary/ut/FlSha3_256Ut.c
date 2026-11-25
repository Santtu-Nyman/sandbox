/*
	SHA3-256 unit tests.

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

		Unit tests for FlSha3_256CreateHash, FlSha3_256HashData and
		FlSha3_256FinishHash.

		Reference digests were obtained independently of this implementation.
		The digests of "", "abc", the 448-bit and 896-bit messages and one
		million 'a' characters are the published SHA3-256 test vectors for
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
#include "../include/FlSha3_256.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FL_SHA3_256_UT_64_KIB_SIZE 65536
#define FL_SHA3_256_UT_MILLION_A_SIZE 1000000
#define FL_SHA3_256_UT_MILLION_A_CHUNK_BUFFER_SIZE 1000
// Size of the multi-block pattern used by the streaming and alignment tests. It spans more than
// three blocks and is not smaller than the longest pattern in FlSha3_256UtPatternVectors.
#define FL_SHA3_256_UT_MULTI_BLOCK_PATTERN_SIZE 420
// The largest input misalignment tested, in bytes.
#define FL_SHA3_256_UT_MAX_MISALIGNMENT 15
// Number of guard bytes on each side of the digest buffer, and their value.
#define FL_SHA3_256_UT_GUARD_SIZE 16
#define FL_SHA3_256_UT_GUARD_BYTE 0xA5
// Value used to fill a context before initialization.
#define FL_SHA3_256_UT_GARBAGE_BYTE 0xCC

// ---------------------------------------------------------------------------
// Expected SHA3-256 digests for known inputs.
// ---------------------------------------------------------------------------

// SHA3-256("") = a7ffc6f8bf1ed76651c14756a061d662f580ff4de43b49fa82d80a4b80f8434a  (published vector)
static const uint8_t FL_SHA3_256_UT_EXPECTED_EMPTY[FL_SHA3_256_DIGEST_SIZE] =
{
	0xA7, 0xFF, 0xC6, 0xF8, 0xBF, 0x1E, 0xD7, 0x66,
	0x51, 0xC1, 0x47, 0x56, 0xA0, 0x61, 0xD6, 0x62,
	0xF5, 0x80, 0xFF, 0x4D, 0xE4, 0x3B, 0x49, 0xFA,
	0x82, 0xD8, 0x0A, 0x4B, 0x80, 0xF8, 0x43, 0x4A
};

// SHA3-256("The quick brown fox jumps over the lazy dog")
static const uint8_t FL_SHA3_256_UT_EXPECTED_QUICK_BROWN_FOX[FL_SHA3_256_DIGEST_SIZE] =
{
	0x69, 0x07, 0x0D, 0xDA, 0x01, 0x97, 0x5C, 0x8C,
	0x12, 0x0C, 0x3A, 0xAD, 0xA1, 0xB2, 0x82, 0x39,
	0x4E, 0x7F, 0x03, 0x2F, 0xA9, 0xCF, 0x32, 0xF4,
	0xCB, 0x22, 0x59, 0xA0, 0x89, 0x7D, 0xFC, 0x04
};

// SHA3-256("Hello world")
static const uint8_t FL_SHA3_256_UT_EXPECTED_HELLO_WORLD[FL_SHA3_256_DIGEST_SIZE] =
{
	0x36, 0x91, 0x83, 0xD3, 0x78, 0x67, 0x73, 0xCE,
	0xF4, 0xE5, 0x6C, 0x7B, 0x84, 0x9E, 0x7E, 0xF5,
	0xF7, 0x42, 0x86, 0x75, 0x10, 0xB6, 0x76, 0xD6,
	0xB3, 0x8F, 0x8E, 0x38, 0xA2, 0x22, 0xD8, 0xA2
};

// SHA3-256("a")
static const uint8_t FL_SHA3_256_UT_EXPECTED_BYTE_A[FL_SHA3_256_DIGEST_SIZE] =
{
	0x80, 0x08, 0x4B, 0xF2, 0xFB, 0xA0, 0x24, 0x75,
	0x72, 0x6F, 0xEB, 0x2C, 0xAB, 0x2D, 0x82, 0x15,
	0xEA, 0xB1, 0x4B, 0xC6, 0xBD, 0xD8, 0xBF, 0xB2,
	0xC8, 0x15, 0x12, 0x57, 0x03, 0x2E, 0xCD, 0x8B
};

// SHA3-256("abc") = 3a985da74fe225b2045c172d6bd390bd855f086e3e9d525b46bfe24511431532  (published vector)
static const uint8_t FL_SHA3_256_UT_EXPECTED_ABC[FL_SHA3_256_DIGEST_SIZE] =
{
	0x3A, 0x98, 0x5D, 0xA7, 0x4F, 0xE2, 0x25, 0xB2,
	0x04, 0x5C, 0x17, 0x2D, 0x6B, 0xD3, 0x90, 0xBD,
	0x85, 0x5F, 0x08, 0x6E, 0x3E, 0x9D, 0x52, 0x5B,
	0x46, 0xBF, 0xE2, 0x45, 0x11, 0x43, 0x15, 0x32
};

// SHA3-256("123456789")
static const uint8_t FL_SHA3_256_UT_EXPECTED_123456789[FL_SHA3_256_DIGEST_SIZE] =
{
	0x87, 0xCD, 0x08, 0x4D, 0x19, 0x0E, 0x43, 0x6F,
	0x14, 0x73, 0x22, 0xB9, 0x0E, 0x73, 0x84, 0xF6,
	0xA8, 0xE0, 0x67, 0x6C, 0x99, 0xD2, 0x1E, 0xF5,
	0x19, 0xEA, 0x71, 0x8E, 0x51, 0xD4, 0x5F, 0x9C
};

// SHA3-256("abcdefghijklmnopqrstuvwxyz")
static const uint8_t FL_SHA3_256_UT_EXPECTED_LOWERCASE_ALPHABET[FL_SHA3_256_DIGEST_SIZE] =
{
	0x7C, 0xAB, 0x2D, 0xC7, 0x65, 0xE2, 0x1B, 0x24,
	0x1D, 0xBC, 0x1C, 0x25, 0x5C, 0xE6, 0x20, 0xB2,
	0x9F, 0x52, 0x7C, 0x6D, 0x5E, 0x7F, 0x5F, 0x84,
	0x3E, 0x56, 0x28, 0x8F, 0x0D, 0x70, 0x75, 0x21
};

// SHA3-256("Test data of Santtu S. Nyman")
static const uint8_t FL_SHA3_256_UT_EXPECTED_SANTTU_TEST_DATA[FL_SHA3_256_DIGEST_SIZE] =
{
	0x34, 0x28, 0x79, 0xE8, 0xB7, 0xEC, 0x49, 0xF4,
	0x8E, 0x5F, 0x39, 0x50, 0x68, 0xF9, 0xA3, 0xE1,
	0xE6, 0xD6, 0xB9, 0xBF, 0x70, 0x26, 0xCF, 0xE0,
	0x27, 0x6A, 0x6A, 0x89, 0x7F, 0x43, 0x3F, 0x7A
};

// SHA3-256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")  (published vector, 448 bits)
static const uint8_t FL_SHA3_256_UT_EXPECTED_FIPS_448_BIT[FL_SHA3_256_DIGEST_SIZE] =
{
	0x41, 0xC0, 0xDB, 0xA2, 0xA9, 0xD6, 0x24, 0x08,
	0x49, 0x10, 0x03, 0x76, 0xA8, 0x23, 0x5E, 0x2C,
	0x82, 0xE1, 0xB9, 0x99, 0x8A, 0x99, 0x9E, 0x21,
	0xDB, 0x32, 0xDD, 0x97, 0x49, 0x6D, 0x33, 0x76
};

// SHA3-256("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu")  (published vector, 896 bits)
static const uint8_t FL_SHA3_256_UT_EXPECTED_FIPS_896_BIT[FL_SHA3_256_DIGEST_SIZE] =
{
	0x91, 0x6F, 0x60, 0x61, 0xFE, 0x87, 0x97, 0x41,
	0xCA, 0x64, 0x69, 0xB4, 0x39, 0x71, 0xDF, 0xDB,
	0x28, 0xB1, 0xA3, 0x2D, 0xC3, 0x6C, 0xB3, 0x25,
	0x4E, 0x81, 0x2B, 0xE2, 0x7A, 0xAD, 0x1D, 0x18
};

// SHA3-256(64 KiB of 0x00 bytes)
static const uint8_t FL_SHA3_256_UT_EXPECTED_64KIB_ZERO_BYTES[FL_SHA3_256_DIGEST_SIZE] =
{
	0xB8, 0x43, 0x51, 0x8C, 0x43, 0x58, 0x1F, 0x4D,
	0xC3, 0x56, 0x31, 0x15, 0x94, 0x3A, 0x72, 0xEC,
	0x61, 0x58, 0x0C, 0xDB, 0x7C, 0x61, 0x60, 0x56,
	0x8A, 0xE2, 0xFF, 0xA7, 0xF1, 0xA7, 0x69, 0xC4
};

// SHA3-256(64 KiB of 0xFF bytes)
static const uint8_t FL_SHA3_256_UT_EXPECTED_64KIB_FF_BYTES[FL_SHA3_256_DIGEST_SIZE] =
{
	0xF7, 0x36, 0x6C, 0xE7, 0x98, 0xA5, 0x76, 0x0C,
	0xB2, 0x9D, 0xD3, 0x61, 0xA3, 0xC0, 0x30, 0xD5,
	0x35, 0x4C, 0xB4, 0x9C, 0xEF, 0xCA, 0x3C, 0x1E,
	0x17, 0x5A, 0x49, 0xF8, 0xC7, 0xEF, 0x08, 0xEC
};

// SHA3-256(1000000 x 'a')  (published vector)
static const uint8_t FL_SHA3_256_UT_EXPECTED_MILLION_A[FL_SHA3_256_DIGEST_SIZE] =
{
	0x5C, 0x88, 0x75, 0xAE, 0x47, 0x4A, 0x36, 0x34,
	0xBA, 0x4F, 0xD5, 0x5E, 0xC8, 0x5B, 0xFF, 0xD6,
	0x61, 0xF3, 0x2A, 0xCA, 0x75, 0xC6, 0xD6, 0x99,
	0xD0, 0xCD, 0xCB, 0x6C, 0x11, 0x58, 0x91, 0xC1
};

// A pattern input length and the expected digest of the pattern of that length.
typedef struct
{
	size_t length;
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
} FlSha3_256UtPatternVector;

// Pattern lengths around the ends of the first, second and third block. When the last block
// of the message holds 135 bytes, the domain padding byte 0x06 and the final padding byte 0x80
// land in the same byte and give 0x86. When the message fills its last block exactly, the
// padding takes a whole additional block.
static const FlSha3_256UtPatternVector FlSha3_256UtPatternVectors[] =
{
	{
		1,
		{
			0x5D, 0x53, 0x46, 0x9F, 0x20, 0xFE, 0xF4, 0xF8,
			0xEA, 0xB5, 0x2B, 0x88, 0x04, 0x4E, 0xDE, 0x69,
			0xC7, 0x7A, 0x6A, 0x68, 0xA6, 0x07, 0x28, 0x60,
			0x9F, 0xC4, 0xA6, 0x5F, 0xF5, 0x31, 0xE7, 0xD0
		}
	},
	{
		134,
		{
			0x64, 0x4E, 0x15, 0x22, 0x4F, 0x55, 0x97, 0x35,
			0x1A, 0xEF, 0x5C, 0x4B, 0xDD, 0x22, 0xB2, 0x7C,
			0xA0, 0xC1, 0x9D, 0xB2, 0x24, 0x44, 0x31, 0x53,
			0x4C, 0x2A, 0x4A, 0x0B, 0xEB, 0xFD, 0xF3, 0x9C
		}
	},
	{
		135,
		{
			0xFD, 0xED, 0x8F, 0xD9, 0xD6, 0x55, 0x1C, 0x60,
			0x1E, 0xEB, 0x3B, 0x7C, 0x6B, 0xC5, 0xE5, 0xCF,
			0xD8, 0xAA, 0xD1, 0xD0, 0x15, 0xB7, 0xE9, 0xAA,
			0xA9, 0xC9, 0xB9, 0x47, 0x52, 0x31, 0xD5, 0xE2
		}
	},
	{
		136,
		{
			0xCF, 0x3C, 0xCF, 0xF9, 0x24, 0x80, 0xA2, 0x91,
			0x60, 0xC2, 0xD3, 0x83, 0x17, 0xC4, 0x30, 0xE1,
			0x47, 0x49, 0xBF, 0xEE, 0x17, 0x88, 0x10, 0x69,
			0x57, 0xDF, 0xE7, 0x3F, 0x8C, 0x49, 0x30, 0xE5
		}
	},
	{
		137,
		{
			0xCE, 0x9D, 0x7D, 0xC9, 0x09, 0x13, 0xEE, 0x5D,
			0x92, 0x74, 0x50, 0x19, 0x47, 0x9A, 0x53, 0x52,
			0xC6, 0xD6, 0x27, 0x9B, 0xEF, 0x18, 0xED, 0x07,
			0xDC, 0x0A, 0x83, 0xEE, 0x80, 0x84, 0xDA, 0xCA
		}
	},
	{
		270,
		{
			0xD7, 0x70, 0x09, 0x95, 0x61, 0x24, 0xFB, 0x8F,
			0xC3, 0x0E, 0xE7, 0x9B, 0x44, 0xB2, 0x13, 0xD6,
			0xC9, 0x4C, 0x68, 0x4B, 0xF2, 0x4A, 0x02, 0xE8,
			0x7D, 0x85, 0x44, 0xC9, 0xC5, 0xC2, 0x3D, 0x91
		}
	},
	{
		271,
		{
			0xD4, 0x09, 0xBC, 0xBB, 0x54, 0x82, 0x55, 0x56,
			0x45, 0x4A, 0x75, 0x7A, 0x1F, 0x62, 0x91, 0x35,
			0xBA, 0x49, 0xC0, 0x46, 0x7D, 0xCF, 0x6B, 0x4E,
			0x0A, 0xA6, 0x9E, 0x97, 0x18, 0xDD, 0x31, 0xE6
		}
	},
	{
		272,
		{
			0x0B, 0x21, 0xEC, 0x4A, 0x8E, 0xFF, 0x6D, 0x17,
			0x9E, 0x09, 0xBA, 0x9F, 0xE0, 0xAB, 0x08, 0x51,
			0x5B, 0x24, 0xE0, 0x92, 0x3F, 0xBF, 0x41, 0x9F,
			0x5C, 0x30, 0xA3, 0x8E, 0x64, 0x57, 0x7D, 0xB5
		}
	},
	{
		273,
		{
			0x6E, 0x7F, 0x5D, 0xE2, 0x67, 0x72, 0x13, 0x04,
			0x44, 0x68, 0xEF, 0x21, 0xD3, 0xC8, 0xC5, 0x7B,
			0xB1, 0x0C, 0xC5, 0x95, 0x7E, 0x4F, 0x99, 0xD0,
			0x38, 0xDB, 0x65, 0xAC, 0x31, 0x51, 0xE9, 0xC1
		}
	},
	{
		407,
		{
			0x3A, 0xDD, 0x99, 0x06, 0x8E, 0x7B, 0x73, 0x76,
			0xC1, 0x53, 0x11, 0x2F, 0xF7, 0x42, 0x02, 0x69,
			0xB4, 0x08, 0x99, 0x55, 0x17, 0x59, 0xAF, 0xD6,
			0xAE, 0x26, 0x95, 0xE1, 0x70, 0x9B, 0x9F, 0xD1
		}
	},
	{
		408,
		{
			0x0F, 0xDD, 0xDF, 0xE0, 0xD0, 0xA4, 0xDF, 0x57,
			0xBD, 0x6B, 0xB0, 0xC0, 0xF1, 0x5E, 0xC5, 0xB3,
			0xCD, 0xE1, 0x0E, 0x45, 0x0C, 0x60, 0x87, 0xC2,
			0xC5, 0x1B, 0x89, 0x44, 0x1C, 0xD4, 0x56, 0xAD
		}
	},
	{
		409,
		{
			0xF3, 0x5D, 0x8D, 0xF8, 0x6B, 0xF9, 0x71, 0x5F,
			0x1C, 0x79, 0x8C, 0x6E, 0x3E, 0x01, 0xB9, 0x27,
			0x47, 0x24, 0xFE, 0xC5, 0xAB, 0x60, 0xD4, 0x47,
			0xD6, 0xCC, 0xAD, 0xC7, 0x26, 0xFF, 0x67, 0xE6
		}
	}
};

#define FL_SHA3_256_UT_PATTERN_VECTOR_COUNT (sizeof(FlSha3_256UtPatternVectors) / sizeof(FlSha3_256UtPatternVectors[0]))
// The last vector of the table is the longest one. It spans four blocks, the last of which holds only one message byte.
#define FL_SHA3_256_UT_LONGEST_PATTERN_VECTOR_INDEX (FL_SHA3_256_UT_PATTERN_VECTOR_COUNT - 1)

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// Computes the SHA3-256 of a buffer in a single call.
static void FlSha3_256UtCompute(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const void* data, _Out_writes_bytes_all_(FL_SHA3_256_DIGEST_SIZE) uint8_t* digest)
{
	FlSha3_256Context hashContext;
	FlSha3_256CreateHash(&hashContext);
	FlSha3_256HashData(&hashContext, dataSize, data);
	FlSha3_256FinishHash(&hashContext, digest);
}

// Computes the SHA3-256 of a buffer by passing it in chunks of chunkSize bytes, with a shorter last chunk.
static void FlSha3_256UtComputeInChunks(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t chunkSize, _Out_writes_bytes_all_(FL_SHA3_256_DIGEST_SIZE) uint8_t* digest)
{
	FlSha3_256Context hashContext;
	FlSha3_256CreateHash(&hashContext);
	for (size_t offset = 0; offset < dataSize; offset += chunkSize)
	{
		size_t remainingSize = dataSize - offset;
		FlSha3_256HashData(&hashContext, remainingSize < chunkSize ? remainingSize : chunkSize, data + offset);
	}
	FlSha3_256FinishHash(&hashContext, digest);
}

// Fills a buffer with the pattern in which byte i is i modulo 256.
static void FlSha3_256UtFillPattern(_In_ size_t size, _Out_writes_bytes_all_(size) uint8_t* buffer)
{
	for (size_t i = 0; i < size; i++)
	{
		buffer[i] = (uint8_t)(i & 0xFF);
	}
}

// ---------------------------------------------------------------------------
// Test cases
// ---------------------------------------------------------------------------

// SHA3-256 of empty input must equal the published reference value.
static void FlSha3_256UtEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(0, emptyData, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_EMPTY, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtEmptyInput");

	// Finishing directly after initialization is also the digest of empty input.
	FlSha3_256Context hashContext;
	FlSha3_256CreateHash(&hashContext);
	FlSha3_256FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_EMPTY, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtEmptyInput_NoHashDataCall");
}

// SHA3-256("The quick brown fox jumps over the lazy dog").
static void FlSha3_256UtQuickBrownFox(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtQuickBrownFox");
}

// SHA3-256("Hello world").
static void FlSha3_256UtHelloWorld(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Hello world";
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_HELLO_WORLD, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtHelloWorld");
}

// SHA3-256("a").
static void FlSha3_256UtSingleByteA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = { 'a' };
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data), data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_BYTE_A, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtSingleByteA");
}

// SHA3-256("abc"), a published reference value.
static void FlSha3_256UtStringAbc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_ABC, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtStringAbc");
}

// SHA3-256("123456789").
static void FlSha3_256UtDigitString(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "123456789";
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_123456789, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtDigitString");
}

// SHA3-256("abcdefghijklmnopqrstuvwxyz").
static void FlSha3_256UtLowercaseAlphabet(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghijklmnopqrstuvwxyz";
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_LOWERCASE_ALPHABET, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtLowercaseAlphabet");
}

// SHA3-256("Test data of Santtu S. Nyman").
static void FlSha3_256UtSanttuTestData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Test data of Santtu S. Nyman";
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_SANTTU_TEST_DATA, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtSanttuTestData");
}

// SHA3-256(64 KiB of 0x00 bytes), fed one byte at a time.
static void FlSha3_256Ut64KiBZeroBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t zeroByte = 0x00;
	FlSha3_256Context hashContext;
	FlSha3_256CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA3_256_UT_64_KIB_SIZE; i++)
	{
		FlSha3_256HashData(&hashContext, 1, &zeroByte);
	}
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256Ut64KiBZeroBytes");
}

// SHA3-256(64 KiB of 0xFF bytes), fed one byte at a time.
static void FlSha3_256Ut64KiBFfBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t ffByte = 0xFF;
	FlSha3_256Context hashContext;
	FlSha3_256CreateHash(&hashContext);
	for (size_t i = 0; i < FL_SHA3_256_UT_64_KIB_SIZE; i++)
	{
		FlSha3_256HashData(&hashContext, 1, &ffByte);
	}
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256Ut64KiBFfBytes");
}

// Feeding data in multiple chunks must produce the same digest as a single call.
static void FlSha3_256UtStreamingEquality(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t wholeDigest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, wholeDigest);
	FL_UT_CHECK(memcmp(wholeDigest, FL_SHA3_256_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtStreamingEquality_Whole");

	// Split 1 + remainder.
	{
		FlSha3_256Context hashContext;
		FlSha3_256CreateHash(&hashContext);
		FlSha3_256HashData(&hashContext, 1, data);
		FlSha3_256HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtStreamingEquality_1_rest");
	}

	// Split at midpoint.
	{
		size_t midpoint = (sizeof(data) - 1) / 2;
		FlSha3_256Context hashContext;
		FlSha3_256CreateHash(&hashContext);
		FlSha3_256HashData(&hashContext, midpoint, data);
		FlSha3_256HashData(&hashContext, sizeof(data) - 1 - midpoint, data + midpoint);
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtStreamingEquality_mid");
	}

	// One byte at a time.
	{
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
		FL_UT_CHECK(memcmp(digest, wholeDigest, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtStreamingEquality_1x43");
	}

	// Split at every possible position within a short input.
	{
		static const uint8_t shortData[] = "abcd";
		uint8_t expectedShort[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256UtCompute(sizeof(shortData) - 1, shortData, expectedShort);
		int allSplitsMatch = 1;
		for (size_t n = sizeof(shortData) - 1, splitAt = 1; splitAt < n; splitAt++)
		{
			FlSha3_256Context hashContext;
			FlSha3_256CreateHash(&hashContext);
			FlSha3_256HashData(&hashContext, splitAt, shortData);
			FlSha3_256HashData(&hashContext, n - splitAt, shortData + splitAt);
			uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
			FlSha3_256FinishHash(&hashContext, digest);
			if (memcmp(digest, expectedShort, FL_SHA3_256_DIGEST_SIZE) != 0)
			{
				allSplitsMatch = 0;
				break;
			}
		}
		FL_UT_CHECK(allSplitsMatch, "FlSha3_256UtStreamingEquality_AllSplits");
	}
}

// Passing a zero-length chunk must not alter the digest.
static void FlSha3_256UtZeroLengthChunkNoEffect(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";

	// Zero-length call before actual data.
	{
		FlSha3_256Context hashContext;
		FlSha3_256CreateHash(&hashContext);
		FlSha3_256HashData(&hashContext, 0, data);
		FlSha3_256HashData(&hashContext, sizeof(data) - 1, data);
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_ABC, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtZeroLengthChunkNoEffect_Before");
	}

	// Zero-length call after actual data.
	{
		FlSha3_256Context hashContext;
		FlSha3_256CreateHash(&hashContext);
		FlSha3_256HashData(&hashContext, sizeof(data) - 1, data);
		FlSha3_256HashData(&hashContext, 0, data);
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_ABC, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtZeroLengthChunkNoEffect_After");
	}

	// Zero-length call in the middle of actual data.
	{
		FlSha3_256Context hashContext;
		FlSha3_256CreateHash(&hashContext);
		FlSha3_256HashData(&hashContext, 1, data);
		FlSha3_256HashData(&hashContext, 0, data);
		FlSha3_256HashData(&hashContext, sizeof(data) - 2, data + 1);
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_ABC, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtZeroLengthChunkNoEffect_Middle");
	}

	// Zero-length call exactly at a block boundary, where no partial block is pending but blocks have been processed.
	{
		uint8_t pattern[FL_SHA3_256_UT_MULTI_BLOCK_PATTERN_SIZE];
		FlSha3_256UtFillPattern(sizeof(pattern), pattern);
		const FlSha3_256UtPatternVector* vector = &FlSha3_256UtPatternVectors[FL_SHA3_256_UT_LONGEST_PATTERN_VECTOR_INDEX];
		FlSha3_256Context hashContext;
		FlSha3_256CreateHash(&hashContext);
		FlSha3_256HashData(&hashContext, FL_SHA3_256_BLOCK_SIZE, pattern);
		FlSha3_256HashData(&hashContext, 0, pattern + FL_SHA3_256_BLOCK_SIZE);
		FlSha3_256HashData(&hashContext, vector->length - FL_SHA3_256_BLOCK_SIZE, pattern + FL_SHA3_256_BLOCK_SIZE);
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256FinishHash(&hashContext, digest);
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtZeroLengthChunkNoEffect_BlockBoundary");
	}
}

// Same input must always produce the same digest (no hidden mutable state).
static void FlSha3_256UtDeterminism(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t firstDigest[FL_SHA3_256_DIGEST_SIZE];
	uint8_t secondDigest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, firstDigest);
	FlSha3_256UtCompute(sizeof(data) - 1, data, secondDigest);
	FL_UT_CHECK(memcmp(firstDigest, secondDigest, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtDeterminism");
}

// Two known-distinct inputs must produce different digests.
static void FlSha3_256UtDifferentInputsDifferentOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = { 'a' };
	static const uint8_t dataB[] = { 'b' };
	uint8_t digestA[FL_SHA3_256_DIGEST_SIZE];
	uint8_t digestB[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(dataA), dataA, digestA);
	FlSha3_256UtCompute(sizeof(dataB), dataB, digestB);
	FL_UT_CHECK(memcmp(digestA, digestB, FL_SHA3_256_DIGEST_SIZE) != 0, "FlSha3_256UtDifferentInputsDifferentOutput_1byte");

	static const uint8_t dataC[] = "abc";
	static const uint8_t dataD[] = "cba";
	uint8_t digestC[FL_SHA3_256_DIGEST_SIZE];
	uint8_t digestD[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(dataC) - 1, dataC, digestC);
	FlSha3_256UtCompute(sizeof(dataD) - 1, dataD, digestD);
	FL_UT_CHECK(memcmp(digestC, digestD, FL_SHA3_256_DIGEST_SIZE) != 0, "FlSha3_256UtDifferentInputsDifferentOutput_Reversed");

	// Inputs that differ only in length, where the extra bytes are zeros. SHA-3 does not encode the
	// length, so this relies on the padding marking where the message ends.
	static const uint8_t zeroBytes[2] = { 0x00, 0x00 };
	uint8_t digestOneZero[FL_SHA3_256_DIGEST_SIZE];
	uint8_t digestTwoZeros[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(1, zeroBytes, digestOneZero);
	FlSha3_256UtCompute(2, zeroBytes, digestTwoZeros);
	FL_UT_CHECK(memcmp(digestOneZero, digestTwoZeros, FL_SHA3_256_DIGEST_SIZE) != 0, "FlSha3_256UtDifferentInputsDifferentOutput_LengthOnly");
}

// Two interleaved SHA3-256 computations must not interfere with each other.
static void FlSha3_256UtContextIsolation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = "abc";
	static const uint8_t dataB[] = "123";
	uint8_t expectedA[FL_SHA3_256_DIGEST_SIZE];
	uint8_t expectedB[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(dataA) - 1, dataA, expectedA);
	FlSha3_256UtCompute(sizeof(dataB) - 1, dataB, expectedB);

	// Interleave byte-by-byte updates to both contexts.
	FlSha3_256Context hashContextA;
	FlSha3_256Context hashContextB;
	FlSha3_256CreateHash(&hashContextA);
	FlSha3_256CreateHash(&hashContextB);
	for (size_t n = sizeof(dataA) - 1, i = 0; i < n; i++)
	{
		FlSha3_256HashData(&hashContextA, 1, dataA + i);
		FlSha3_256HashData(&hashContextB, 1, dataB + i);
	}

	uint8_t digestA[FL_SHA3_256_DIGEST_SIZE];
	uint8_t digestB[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256FinishHash(&hashContextA, digestA);
	FlSha3_256FinishHash(&hashContextB, digestB);
	FL_UT_CHECK(memcmp(digestA, expectedA, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtContextIsolation_A");
	FL_UT_CHECK(memcmp(digestB, expectedB, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtContextIsolation_B");
	FL_UT_CHECK(memcmp(digestA, FL_SHA3_256_UT_EXPECTED_ABC, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtContextIsolation_A_Reference");
}

// The published 896-bit (112-byte) message. It fits in one 136-byte block together with its padding.
static void FlSha3_256UtFips896BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_FIPS_896_BIT, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtFips896BitMessage");
	FlSha3_256UtComputeInChunks(sizeof(data) - 1, data, 1, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_FIPS_896_BIT, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtFips896BitMessage_ByteByByte");
}

// The published 448-bit (56-byte) message.
static void FlSha3_256UtFips448BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(data) - 1, data, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_FIPS_448_BIT, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtFips448BitMessage");
}

// One million 'a' characters (published vector), fed in chunks of uneven sizes so that the
// partial block and full block paths of FlSha3_256HashData alternate.
static void FlSha3_256UtMillionA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t chunkSizes[] = { 1, 135, 136, 137, 1000, 333, 271, 272, 7 };
	uint8_t chunkBuffer[FL_SHA3_256_UT_MILLION_A_CHUNK_BUFFER_SIZE];
	memset(chunkBuffer, 'a', sizeof(chunkBuffer));

	FlSha3_256Context hashContext;
	FlSha3_256CreateHash(&hashContext);
	size_t hashedSize = 0;
	size_t chunkSizeIndex = 0;
	while (hashedSize < FL_SHA3_256_UT_MILLION_A_SIZE)
	{
		size_t chunkSize = chunkSizes[chunkSizeIndex];
		chunkSizeIndex = (chunkSizeIndex + 1) % (sizeof(chunkSizes) / sizeof(chunkSizes[0]));
		if (chunkSize > sizeof(chunkBuffer))
		{
			chunkSize = sizeof(chunkBuffer);
		}
		if (chunkSize > FL_SHA3_256_UT_MILLION_A_SIZE - hashedSize)
		{
			chunkSize = FL_SHA3_256_UT_MILLION_A_SIZE - hashedSize;
		}
		FlSha3_256HashData(&hashContext, chunkSize, chunkBuffer);
		hashedSize += chunkSize;
	}
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_MILLION_A, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtMillionA");
}

// Pattern inputs whose lengths are around the block boundaries, hashed in one call and one byte at a time.
static void FlSha3_256UtPaddingBoundaries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA3_256_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha3_256UtFillPattern(sizeof(pattern), pattern);
	for (size_t i = 0; i < FL_SHA3_256_UT_PATTERN_VECTOR_COUNT; i++)
	{
		const FlSha3_256UtPatternVector* vector = &FlSha3_256UtPatternVectors[i];
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256UtCompute(vector->length, pattern, digest);
		if (memcmp(digest, vector->digest, FL_SHA3_256_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (single call)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtPaddingBoundaries_SingleCall");
		FlSha3_256UtComputeInChunks(vector->length, pattern, 1, digest);
		if (memcmp(digest, vector->digest, FL_SHA3_256_DIGEST_SIZE) != 0)
		{
			printf("  pattern length %zu (byte by byte)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(digest, vector->digest, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtPaddingBoundaries_ByteByByte");
	}
}

// A multi-block input split in every possible way into two and three chunks, and in fixed
// chunk sizes, must give the same digest as a single call.
static void FlSha3_256UtStreamingAllSplitsMultiBlock(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHA3_256_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha3_256UtFillPattern(sizeof(pattern), pattern);
	uint8_t wholeDigest[FL_SHA3_256_DIGEST_SIZE];
	FlSha3_256UtCompute(sizeof(pattern), pattern, wholeDigest);

	// Every two-way split, including the empty first and last chunks.
	int allTwoWaySplitsMatch = 1;
	for (size_t splitAt = 0; splitAt <= sizeof(pattern); splitAt++)
	{
		FlSha3_256Context hashContext;
		FlSha3_256CreateHash(&hashContext);
		FlSha3_256HashData(&hashContext, splitAt, pattern);
		FlSha3_256HashData(&hashContext, sizeof(pattern) - splitAt, pattern + splitAt);
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256FinishHash(&hashContext, digest);
		if (memcmp(digest, wholeDigest, FL_SHA3_256_DIGEST_SIZE) != 0)
		{
			allTwoWaySplitsMatch = 0;
			break;
		}
	}
	FL_UT_CHECK(allTwoWaySplitsMatch, "FlSha3_256UtStreamingAllSplitsMultiBlock_TwoWay");

	// Every three-way split.
	int allThreeWaySplitsMatch = 1;
	for (size_t firstSplit = 0; firstSplit <= sizeof(pattern) && allThreeWaySplitsMatch; firstSplit++)
	{
		for (size_t secondSplit = firstSplit; secondSplit <= sizeof(pattern); secondSplit++)
		{
			FlSha3_256Context hashContext;
			FlSha3_256CreateHash(&hashContext);
			FlSha3_256HashData(&hashContext, firstSplit, pattern);
			FlSha3_256HashData(&hashContext, secondSplit - firstSplit, pattern + firstSplit);
			FlSha3_256HashData(&hashContext, sizeof(pattern) - secondSplit, pattern + secondSplit);
			uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
			FlSha3_256FinishHash(&hashContext, digest);
			if (memcmp(digest, wholeDigest, FL_SHA3_256_DIGEST_SIZE) != 0)
			{
				allThreeWaySplitsMatch = 0;
				break;
			}
		}
	}
	FL_UT_CHECK(allThreeWaySplitsMatch, "FlSha3_256UtStreamingAllSplitsMultiBlock_ThreeWay");

	// Fixed chunk sizes around the block size and the lane size.
	static const size_t chunkSizes[] = { 1, 7, 8, 135, 136, 137, 271 };
	int allChunkSizesMatch = 1;
	for (size_t n = sizeof(chunkSizes) / sizeof(chunkSizes[0]), i = 0; i < n; i++)
	{
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256UtComputeInChunks(sizeof(pattern), pattern, chunkSizes[i], digest);
		if (memcmp(digest, wholeDigest, FL_SHA3_256_DIGEST_SIZE) != 0)
		{
			printf("  chunk size %zu\n", chunkSizes[i]);
			allChunkSizesMatch = 0;
		}
	}
	FL_UT_CHECK(allChunkSizesMatch, "FlSha3_256UtStreamingAllSplitsMultiBlock_ChunkSizes");
}

// Input that is not aligned must give the same digest as aligned input. The longest pattern
// vector spans several blocks, so full blocks are read from the unaligned caller buffer.
static void FlSha3_256UtUnalignedInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const FlSha3_256UtPatternVector* vector = &FlSha3_256UtPatternVectors[FL_SHA3_256_UT_LONGEST_PATTERN_VECTOR_INDEX];
	// A uint64_t array makes the start of the buffer 8-byte aligned, so offset 0 is aligned and offsets 1 to 7 are not.
	uint64_t alignedStorage[(FL_SHA3_256_UT_MULTI_BLOCK_PATTERN_SIZE + FL_SHA3_256_UT_MAX_MISALIGNMENT + sizeof(uint64_t) - 1) / sizeof(uint64_t)];
	uint8_t* buffer = (uint8_t*)alignedStorage;
	int allOffsetsMatch = 1;
	for (size_t offset = 0; offset <= FL_SHA3_256_UT_MAX_MISALIGNMENT; offset++)
	{
		memset(alignedStorage, 0, sizeof(alignedStorage));
		FlSha3_256UtFillPattern(vector->length, buffer + offset);
		uint8_t digest[FL_SHA3_256_DIGEST_SIZE];
		FlSha3_256UtCompute(vector->length, buffer + offset, digest);
		if (memcmp(digest, vector->digest, FL_SHA3_256_DIGEST_SIZE) != 0)
		{
			printf("  input offset %zu\n", offset);
			allOffsetsMatch = 0;
		}
	}
	FL_UT_CHECK(allOffsetsMatch, "FlSha3_256UtUnalignedInput");
}

// 64 KiB inputs passed in a single call, which absorbs full blocks directly from the caller's buffer.
static void FlSha3_256UtLargeSingleCall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t* buffer = (uint8_t*)malloc(FL_SHA3_256_UT_64_KIB_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlSha3_256UtLargeSingleCall_Allocation");
	if (buffer == NULL)
	{
		return;
	}
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];

	memset(buffer, 0x00, FL_SHA3_256_UT_64_KIB_SIZE);
	FlSha3_256UtCompute(FL_SHA3_256_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtLargeSingleCall_ZeroBytes");

	memset(buffer, 0xFF, FL_SHA3_256_UT_64_KIB_SIZE);
	FlSha3_256UtCompute(FL_SHA3_256_UT_64_KIB_SIZE, buffer, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_64KIB_FF_BYTES, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtLargeSingleCall_FfBytes");

	free(buffer);
}

// FlSha3_256FinishHash must write exactly FL_SHA3_256_DIGEST_SIZE bytes, also to an unaligned buffer.
static void FlSha3_256UtDigestWriteBounds(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t buffer[FL_SHA3_256_UT_GUARD_SIZE + 1 + FL_SHA3_256_DIGEST_SIZE + FL_SHA3_256_UT_GUARD_SIZE];
	for (size_t digestOffset = FL_SHA3_256_UT_GUARD_SIZE; digestOffset <= FL_SHA3_256_UT_GUARD_SIZE + 1; digestOffset++)
	{
		memset(buffer, FL_SHA3_256_UT_GUARD_BYTE, sizeof(buffer));
		FlSha3_256UtCompute(sizeof(data) - 1, data, buffer + digestOffset);
		FL_UT_CHECK(memcmp(buffer + digestOffset, FL_SHA3_256_UT_EXPECTED_ABC, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtDigestWriteBounds_Digest");
		int guardsIntact = 1;
		for (size_t i = 0; i < sizeof(buffer); i++)
		{
			int isDigestByte = i >= digestOffset && i < digestOffset + FL_SHA3_256_DIGEST_SIZE;
			if (!isDigestByte && buffer[i] != FL_SHA3_256_UT_GUARD_BYTE)
			{
				guardsIntact = 0;
			}
		}
		FL_UT_CHECK(guardsIntact, "FlSha3_256UtDigestWriteBounds_Guards");
	}
}

// A context filled with garbage before initialization, and a context reused after it has
// been finished, must both give correct digests.
static void FlSha3_256UtContextReuseAndGarbageInit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataAbc[] = "abc";
	static const uint8_t dataFox[] = "The quick brown fox jumps over the lazy dog";
	static const uint8_t dataA[] = { 'a' };
	uint8_t digest[FL_SHA3_256_DIGEST_SIZE];

	// The garbage also puts a block offset far beyond the block size into the context, which initialization must reset.
	FlSha3_256Context hashContext;
	memset(&hashContext, FL_SHA3_256_UT_GARBAGE_BYTE, sizeof(hashContext));
	FlSha3_256CreateHash(&hashContext);
	FlSha3_256HashData(&hashContext, sizeof(dataAbc) - 1, dataAbc);
	FlSha3_256FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_ABC, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtContextReuseAndGarbageInit_Garbage");

	FlSha3_256CreateHash(&hashContext);
	FlSha3_256HashData(&hashContext, sizeof(dataFox) - 1, dataFox);
	FlSha3_256FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtContextReuseAndGarbageInit_Reuse");

	// Reuse after a multi-block calculation that left a partial block offset and a fully mixed state in the context.
	uint8_t pattern[FL_SHA3_256_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlSha3_256UtFillPattern(sizeof(pattern), pattern);
	FlSha3_256CreateHash(&hashContext);
	FlSha3_256HashData(&hashContext, sizeof(pattern), pattern);
	FlSha3_256FinishHash(&hashContext, digest);
	FlSha3_256CreateHash(&hashContext);
	FlSha3_256HashData(&hashContext, sizeof(dataA), dataA);
	FlSha3_256FinishHash(&hashContext, digest);
	FL_UT_CHECK(memcmp(digest, FL_SHA3_256_UT_EXPECTED_BYTE_A, FL_SHA3_256_DIGEST_SIZE) == 0, "FlSha3_256UtContextReuseAndGarbageInit_ReuseAfterMultiBlock");
}

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlSha3_256UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlSha3_256UtEmptyInput);
	FL_UT_RUN_CASE(FlSha3_256UtQuickBrownFox);
	FL_UT_RUN_CASE(FlSha3_256UtHelloWorld);
	FL_UT_RUN_CASE(FlSha3_256UtSingleByteA);
	FL_UT_RUN_CASE(FlSha3_256UtStringAbc);
	FL_UT_RUN_CASE(FlSha3_256UtDigitString);
	FL_UT_RUN_CASE(FlSha3_256UtLowercaseAlphabet);
	FL_UT_RUN_CASE(FlSha3_256UtSanttuTestData);
	FL_UT_RUN_CASE(FlSha3_256Ut64KiBZeroBytes);
	FL_UT_RUN_CASE(FlSha3_256Ut64KiBFfBytes);
	FL_UT_RUN_CASE(FlSha3_256UtStreamingEquality);
	FL_UT_RUN_CASE(FlSha3_256UtZeroLengthChunkNoEffect);
	FL_UT_RUN_CASE(FlSha3_256UtDeterminism);
	FL_UT_RUN_CASE(FlSha3_256UtDifferentInputsDifferentOutput);
	FL_UT_RUN_CASE(FlSha3_256UtContextIsolation);
	FL_UT_RUN_CASE(FlSha3_256UtFips896BitMessage);
	FL_UT_RUN_CASE(FlSha3_256UtFips448BitMessage);
	FL_UT_RUN_CASE(FlSha3_256UtMillionA);
	FL_UT_RUN_CASE(FlSha3_256UtPaddingBoundaries);
	FL_UT_RUN_CASE(FlSha3_256UtStreamingAllSplitsMultiBlock);
	FL_UT_RUN_CASE(FlSha3_256UtUnalignedInput);
	FL_UT_RUN_CASE(FlSha3_256UtLargeSingleCall);
	FL_UT_RUN_CASE(FlSha3_256UtDigestWriteBounds);
	FL_UT_RUN_CASE(FlSha3_256UtContextReuseAndGarbageInit);
}
