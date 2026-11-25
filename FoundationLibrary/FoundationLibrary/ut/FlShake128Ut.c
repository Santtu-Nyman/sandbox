/*
	SHAKE128 unit tests.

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

		Unit tests for FlShake128CreateHash, FlShake128HashData,
		FlShake128FinishInput and FlShake128ReadOutput.

		Reference outputs were obtained independently of this implementation.
		The 256-bit outputs of empty input, of "The quick brown fox jumps over
		the lazy dog" and of "The quick brown fox jumps over the lazy dof" are
		published SHAKE128 example values from NIST, as listed in the section
		"Examples of SHA-3 variants" of the Wikipedia article SHA-3
		(https://en.wikipedia.org/wiki/SHA-3). All other outputs, including
		the rest of the 4096-bit output of empty input, were computed with the
		Keccak team's public domain reference implementation (XKCP,
		Standalone/CompactFIPS202/C/Keccak-readable-and-compact.c), which
		reproduces the published values. certutil and the .NET Framework could
		not be used, because neither implements SHA-3 or SHAKE on Windows 10.

		Most inputs are checked with 32 bytes of output, the output size
		that gives the full 128-bit security level. The output-side cases use
		the 512-byte output of empty input, which spans four output blocks.

		The pattern inputs are the bytes 0x00, 0x01, 0x02, ... with byte i
		equal to i modulo 256.

		The procedures assert the order of their calls, so calls in the wrong
		order are not tested here. A debug build would stop at the assertion.
*/

#include "FlUt.h"
#include "../include/FlShake128.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// The output size used for most inputs, the size that gives the full 128-bit security level.
#define FL_SHAKE128_UT_OUTPUT_SIZE 32
// The size of the long reference outputs, 4096 bits.
#define FL_SHAKE128_UT_LONG_OUTPUT_SIZE 512
#define FL_SHAKE128_UT_64_KIB_SIZE 65536
#define FL_SHAKE128_UT_MILLION_A_SIZE 1000000
#define FL_SHAKE128_UT_MILLION_A_CHUNK_BUFFER_SIZE 1000
// The 1600-bit message of the NIST FIPS 202 example values is 200 bytes of 0xA3.
#define FL_SHAKE128_UT_1600_BIT_MESSAGE_SIZE 200
#define FL_SHAKE128_UT_1600_BIT_MESSAGE_BYTE 0xA3
// Size of the multi-block pattern used by the streaming and alignment tests. It spans more than
// three blocks and is not smaller than the longest pattern in FlShake128UtPatternVectors.
#define FL_SHAKE128_UT_MULTI_BLOCK_PATTERN_SIZE 520
// The number of output bytes that every three-way split of the output is tested on. It spans two block boundaries.
#define FL_SHAKE128_UT_THREE_WAY_SPLIT_OUTPUT_SIZE 350
// A read size that ends in the middle of the first output block.
#define FL_SHAKE128_UT_PARTIAL_READ_SIZE 100
// The largest output size of the write bounds test. It spans two block boundaries.
#define FL_SHAKE128_UT_WRITE_BOUNDS_MAX_OUTPUT_SIZE 350
// The largest input misalignment tested, in bytes.
#define FL_SHAKE128_UT_MAX_MISALIGNMENT 15
// Number of guard bytes on each side of the output buffer, and their value.
#define FL_SHAKE128_UT_GUARD_SIZE 16
#define FL_SHAKE128_UT_GUARD_BYTE 0xA5
// Value used to fill a context before initialization.
#define FL_SHAKE128_UT_GARBAGE_BYTE 0xCC

// ---------------------------------------------------------------------------
// Expected SHAKE128 outputs for known inputs.
// ---------------------------------------------------------------------------

// SHAKE128("", 4096 bits)  (the first 256 bits are the published vector)
static const uint8_t FL_SHAKE128_UT_EXPECTED_EMPTY_LONG[FL_SHAKE128_UT_LONG_OUTPUT_SIZE] =
{
	0x7F, 0x9C, 0x2B, 0xA4, 0xE8, 0x8F, 0x82, 0x7D,
	0x61, 0x60, 0x45, 0x50, 0x76, 0x05, 0x85, 0x3E,
	0xD7, 0x3B, 0x80, 0x93, 0xF6, 0xEF, 0xBC, 0x88,
	0xEB, 0x1A, 0x6E, 0xAC, 0xFA, 0x66, 0xEF, 0x26,
	0x3C, 0xB1, 0xEE, 0xA9, 0x88, 0x00, 0x4B, 0x93,
	0x10, 0x3C, 0xFB, 0x0A, 0xEE, 0xFD, 0x2A, 0x68,
	0x6E, 0x01, 0xFA, 0x4A, 0x58, 0xE8, 0xA3, 0x63,
	0x9C, 0xA8, 0xA1, 0xE3, 0xF9, 0xAE, 0x57, 0xE2,
	0x35, 0xB8, 0xCC, 0x87, 0x3C, 0x23, 0xDC, 0x62,
	0xB8, 0xD2, 0x60, 0x16, 0x9A, 0xFA, 0x2F, 0x75,
	0xAB, 0x91, 0x6A, 0x58, 0xD9, 0x74, 0x91, 0x88,
	0x35, 0xD2, 0x5E, 0x6A, 0x43, 0x50, 0x85, 0xB2,
	0xBA, 0xDF, 0xD6, 0xDF, 0xAA, 0xC3, 0x59, 0xA5,
	0xEF, 0xBB, 0x7B, 0xCC, 0x4B, 0x59, 0xD5, 0x38,
	0xDF, 0x9A, 0x04, 0x30, 0x2E, 0x10, 0xC8, 0xBC,
	0x1C, 0xBF, 0x1A, 0x0B, 0x3A, 0x51, 0x20, 0xEA,
	0x17, 0xCD, 0xA7, 0xCF, 0xAD, 0x76, 0x5F, 0x56,
	0x23, 0x47, 0x4D, 0x36, 0x8C, 0xCC, 0xA8, 0xAF,
	0x00, 0x07, 0xCD, 0x9F, 0x5E, 0x4C, 0x84, 0x9F,
	0x16, 0x7A, 0x58, 0x0B, 0x14, 0xAA, 0xBD, 0xEF,
	0xAE, 0xE7, 0xEE, 0xF4, 0x7C, 0xB0, 0xFC, 0xA9,
	0x76, 0x7B, 0xE1, 0xFD, 0xA6, 0x94, 0x19, 0xDF,
	0xB9, 0x27, 0xE9, 0xDF, 0x07, 0x34, 0x8B, 0x19,
	0x66, 0x91, 0xAB, 0xAE, 0xB5, 0x80, 0xB3, 0x2D,
	0xEF, 0x58, 0x53, 0x8B, 0x8D, 0x23, 0xF8, 0x77,
	0x32, 0xEA, 0x63, 0xB0, 0x2B, 0x4F, 0xA0, 0xF4,
	0x87, 0x33, 0x60, 0xE2, 0x84, 0x19, 0x28, 0xCD,
	0x60, 0xDD, 0x4C, 0xEE, 0x8C, 0xC0, 0xD4, 0xC9,
	0x22, 0xA9, 0x61, 0x88, 0xD0, 0x32, 0x67, 0x5C,
	0x8A, 0xC8, 0x50, 0x93, 0x3C, 0x7A, 0xFF, 0x15,
	0x33, 0xB9, 0x4C, 0x83, 0x4A, 0xDB, 0xB6, 0x9C,
	0x61, 0x15, 0xBA, 0xD4, 0x69, 0x2D, 0x86, 0x19,
	0xF9, 0x0B, 0x0C, 0xDF, 0x8A, 0x7B, 0x9C, 0x26,
	0x40, 0x29, 0xAC, 0x18, 0x5B, 0x70, 0xB8, 0x3F,
	0x28, 0x01, 0xF2, 0xF4, 0xB3, 0xF7, 0x0C, 0x59,
	0x3E, 0xA3, 0xAE, 0xEB, 0x61, 0x3A, 0x7F, 0x1B,
	0x1D, 0xE3, 0x3F, 0xD7, 0x50, 0x81, 0xF5, 0x92,
	0x30, 0x5F, 0x2E, 0x45, 0x26, 0xED, 0xC0, 0x96,
	0x31, 0xB1, 0x09, 0x58, 0xF4, 0x64, 0xD8, 0x89,
	0xF3, 0x1B, 0xA0, 0x10, 0x25, 0x0F, 0xDA, 0x7F,
	0x13, 0x68, 0xEC, 0x29, 0x67, 0xFC, 0x84, 0xEF,
	0x2A, 0xE9, 0xAF, 0xF2, 0x68, 0xE0, 0xB1, 0x70,
	0x0A, 0xFF, 0xC6, 0x82, 0x0B, 0x52, 0x3A, 0x3D,
	0x91, 0x71, 0x35, 0xF2, 0xDF, 0xF2, 0xEE, 0x06,
	0xBF, 0xE7, 0x2B, 0x31, 0x24, 0x72, 0x1D, 0x4A,
	0x26, 0xC0, 0x4E, 0x53, 0xA7, 0x5E, 0x30, 0xE7,
	0x3A, 0x7A, 0x9C, 0x4A, 0x95, 0xD9, 0x1C, 0x55,
	0xD4, 0x95, 0xE9, 0xF5, 0x1D, 0xD0, 0xB5, 0xE9,
	0xD8, 0x3C, 0x6D, 0x5E, 0x8C, 0xE8, 0x03, 0xAA,
	0x62, 0xB8, 0xD6, 0x54, 0xDB, 0x53, 0xD0, 0x9B,
	0x8D, 0xCF, 0xF2, 0x73, 0xCD, 0xFE, 0xB5, 0x73,
	0xFA, 0xD8, 0xBC, 0xD4, 0x55, 0x78, 0xBE, 0xC2,
	0xE7, 0x70, 0xD0, 0x1E, 0xFD, 0xE8, 0x6E, 0x72,
	0x1A, 0x3F, 0x7C, 0x6C, 0xCE, 0x27, 0x5D, 0xAB,
	0xE6, 0xE2, 0x14, 0x3F, 0x1A, 0xF1, 0x8D, 0xA7,
	0xEF, 0xDD, 0xC4, 0xC7, 0xB7, 0x0B, 0x5E, 0x34,
	0x5D, 0xB9, 0x3C, 0xC9, 0x36, 0xBE, 0xA3, 0x23,
	0x49, 0x1C, 0xCB, 0x38, 0xA3, 0x88, 0xF5, 0x46,
	0xA9, 0xFF, 0x00, 0xDD, 0x4E, 0x13, 0x00, 0xB9,
	0xB2, 0x15, 0x3D, 0x20, 0x41, 0xD2, 0x05, 0xB4,
	0x43, 0xE4, 0x1B, 0x45, 0xA6, 0x53, 0xF2, 0xA5,
	0xC4, 0x49, 0x2C, 0x1A, 0xDD, 0x54, 0x45, 0x12,
	0xDD, 0xA2, 0x52, 0x98, 0x33, 0x46, 0x2B, 0x71,
	0xA4, 0x1A, 0x45, 0xBE, 0x97, 0x29, 0x0B, 0x6F
};

// The last 32 bytes of SHAKE128("", 64 KiB of output)
static const uint8_t FL_SHAKE128_UT_EXPECTED_EMPTY_64KIB_OUTPUT_TAIL[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x87, 0x8E, 0x5B, 0x70, 0xB8, 0xAE, 0xA4, 0xF9,
	0xD3, 0xFB, 0xC1, 0x79, 0xAC, 0x77, 0xB2, 0xC3,
	0xE6, 0x07, 0x86, 0x29, 0x4E, 0x6B, 0x2F, 0x80,
	0x56, 0x03, 0x71, 0xEA, 0x92, 0xD3, 0x82, 0xCB
};

// SHAKE128(200 x 0xA3, 4096 bits), the 1600-bit message of the NIST example values
static const uint8_t FL_SHAKE128_UT_EXPECTED_1600_BIT_LONG[FL_SHAKE128_UT_LONG_OUTPUT_SIZE] =
{
	0x13, 0x1A, 0xB8, 0xD2, 0xB5, 0x94, 0x94, 0x6B,
	0x9C, 0x81, 0x33, 0x3F, 0x9B, 0xB6, 0xE0, 0xCE,
	0x75, 0xC3, 0xB9, 0x31, 0x04, 0xFA, 0x34, 0x69,
	0xD3, 0x91, 0x74, 0x57, 0x38, 0x5D, 0xA0, 0x37,
	0xCF, 0x23, 0x2E, 0xF7, 0x16, 0x4A, 0x6D, 0x1E,
	0xB4, 0x48, 0xC8, 0x90, 0x81, 0x86, 0xAD, 0x85,
	0x2D, 0x3F, 0x85, 0xA5, 0xCF, 0x28, 0xDA, 0x1A,
	0xB6, 0xFE, 0x34, 0x38, 0x17, 0x19, 0x78, 0x46,
	0x7F, 0x1C, 0x05, 0xD5, 0x8C, 0x7E, 0xF3, 0x8C,
	0x28, 0x4C, 0x41, 0xF6, 0xC2, 0x22, 0x1A, 0x76,
	0xF1, 0x2A, 0xB1, 0xC0, 0x40, 0x82, 0x66, 0x02,
	0x50, 0x80, 0x22, 0x94, 0xFB, 0x87, 0x18, 0x02,
	0x13, 0xFD, 0xEF, 0x5B, 0x0E, 0xCB, 0x7D, 0xF5,
	0x0C, 0xA1, 0xF8, 0x55, 0x5B, 0xE1, 0x4D, 0x32,
	0xE1, 0x0F, 0x6E, 0xDC, 0xDE, 0x89, 0x2C, 0x09,
	0x42, 0x4B, 0x29, 0xF5, 0x97, 0xAF, 0xC2, 0x70,
	0xC9, 0x04, 0x55, 0x6B, 0xFC, 0xB4, 0x7A, 0x7D,
	0x40, 0x77, 0x8D, 0x39, 0x09, 0x23, 0x64, 0x2B,
	0x3C, 0xBD, 0x05, 0x79, 0xE6, 0x09, 0x08, 0xD5,
	0xA0, 0x00, 0xC1, 0xD0, 0x8B, 0x98, 0xEF, 0x93,
	0x3F, 0x80, 0x64, 0x45, 0xBF, 0x87, 0xF8, 0xB0,
	0x09, 0xBA, 0x9E, 0x94, 0xF7, 0x26, 0x61, 0x22,
	0xED, 0x7A, 0xC2, 0x4E, 0x5E, 0x26, 0x6C, 0x42,
	0xA8, 0x2F, 0xA1, 0xBB, 0xEF, 0xB7, 0xB8, 0xDB,
	0x00, 0x66, 0xE1, 0x6A, 0x85, 0xE0, 0x49, 0x3F,
	0x07, 0xDF, 0x48, 0x09, 0xAE, 0xC0, 0x84, 0xA5,
	0x93, 0x74, 0x8A, 0xC3, 0xDD, 0xE5, 0xA6, 0xD7,
	0xAA, 0xE1, 0xE8, 0xB6, 0xE5, 0x35, 0x2B, 0x2D,
	0x71, 0xEF, 0xBB, 0x47, 0xD4, 0xCA, 0xEE, 0xD5,
	0xE6, 0xD6, 0x33, 0x80, 0x5D, 0x2D, 0x32, 0x3E,
	0x6F, 0xD8, 0x1B, 0x46, 0x84, 0xB9, 0x3A, 0x26,
	0x77, 0xD4, 0x5E, 0x74, 0x21, 0xC2, 0xC6, 0xAE,
	0xA2, 0x59, 0xB8, 0x55, 0xA6, 0x98, 0xFD, 0x7D,
	0x13, 0x47, 0x7A, 0x1F, 0xE5, 0x3E, 0x5A, 0x4A,
	0x61, 0x97, 0xDB, 0xEC, 0x5C, 0xE9, 0x5F, 0x50,
	0x5B, 0x52, 0x0B, 0xCD, 0x95, 0x70, 0xC4, 0xA8,
	0x26, 0x5A, 0x7E, 0x01, 0xF8, 0x9C, 0x0C, 0x00,
	0x2C, 0x59, 0xBF, 0xEC, 0x6C, 0xD4, 0xA5, 0xC1,
	0x09, 0x25, 0x89, 0x53, 0xEE, 0x5E, 0xE7, 0x0C,
	0xD5, 0x77, 0xEE, 0x21, 0x7A, 0xF2, 0x1F, 0xA7,
	0x01, 0x78, 0xF0, 0x94, 0x6C, 0x9B, 0xF6, 0xCA,
	0x87, 0x51, 0x79, 0x34, 0x79, 0xF6, 0xB5, 0x37,
	0x73, 0x7E, 0x40, 0xB6, 0xED, 0x28, 0x51, 0x1D,
	0x8A, 0x2D, 0x7E, 0x73, 0xEB, 0x75, 0xF8, 0xDA,
	0xAC, 0x91, 0x2F, 0xF9, 0x06, 0xE0, 0xAB, 0x95,
	0x5B, 0x08, 0x3B, 0xAC, 0x45, 0xA8, 0xE5, 0xE9,
	0xB7, 0x44, 0xC8, 0x50, 0x6F, 0x37, 0xE9, 0xB4,
	0xE7, 0x49, 0xA1, 0x84, 0xB3, 0x0F, 0x43, 0xEB,
	0x18, 0x8D, 0x85, 0x5F, 0x1B, 0x70, 0xD7, 0x1F,
	0xF3, 0xE5, 0x0C, 0x53, 0x7A, 0xC1, 0xB0, 0xF8,
	0x97, 0x4F, 0x0F, 0xE1, 0xA6, 0xAD, 0x29, 0x5B,
	0xA4, 0x2F, 0x6A, 0xEC, 0x74, 0xD1, 0x23, 0xA7,
	0xAB, 0xED, 0xDE, 0x6E, 0x2C, 0x07, 0x11, 0xCA,
	0xB3, 0x6B, 0xE5, 0xAC, 0xB1, 0xA5, 0xA1, 0x1A,
	0x4B, 0x1D, 0xB0, 0x8B, 0xA6, 0x98, 0x2E, 0xFC,
	0xCD, 0x71, 0x69, 0x29, 0xA7, 0x74, 0x1C, 0xFC,
	0x63, 0xAA, 0x44, 0x35, 0xE0, 0xB6, 0x9A, 0x90,
	0x63, 0xE8, 0x80, 0x79, 0x5C, 0x3D, 0xC5, 0xEF,
	0x32, 0x72, 0xE1, 0x1C, 0x49, 0x7A, 0x91, 0xAC,
	0xF6, 0x99, 0xFE, 0xFE, 0xE2, 0x06, 0x22, 0x7A,
	0x44, 0xC9, 0xFB, 0x35, 0x9F, 0xD5, 0x6A, 0xC0,
	0xA9, 0xA7, 0x5A, 0x74, 0x3C, 0xFF, 0x68, 0x62,
	0xF1, 0x7D, 0x72, 0x59, 0xAB, 0x07, 0x52, 0x16,
	0xC0, 0x69, 0x95, 0x11, 0x64, 0x3B, 0x64, 0x39
};

// SHAKE128("The quick brown fox jumps over the lazy dog", 256 bits)  (published vector)
static const uint8_t FL_SHAKE128_UT_EXPECTED_QUICK_BROWN_FOX[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0xF4, 0x20, 0x2E, 0x3C, 0x58, 0x52, 0xF9, 0x18,
	0x2A, 0x04, 0x30, 0xFD, 0x81, 0x44, 0xF0, 0xA7,
	0x4B, 0x95, 0xE7, 0x41, 0x7E, 0xCA, 0xE1, 0x7D,
	0xB0, 0xF8, 0xCF, 0xEE, 0xD0, 0xE3, 0xE6, 0x6E
};

// SHAKE128("The quick brown fox jumps over the lazy dof", 256 bits)  (published vector)
static const uint8_t FL_SHAKE128_UT_EXPECTED_QUICK_BROWN_FOX_DOF[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x85, 0x3F, 0x45, 0x38, 0xBE, 0x0D, 0xB9, 0x62,
	0x1A, 0x6C, 0xEA, 0x65, 0x9A, 0x06, 0xC1, 0x10,
	0x7B, 0x1F, 0x83, 0xF0, 0x2B, 0x13, 0xD1, 0x82,
	0x97, 0xBD, 0x39, 0xD7, 0x41, 0x1C, 0xF1, 0x0C
};

// SHAKE128("Hello world", 256 bits)
static const uint8_t FL_SHAKE128_UT_EXPECTED_HELLO_WORLD[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0xC1, 0x30, 0x1D, 0xF8, 0x6B, 0x1D, 0xC6, 0x7C,
	0xE3, 0xB5, 0xA0, 0x67, 0xDC, 0x9B, 0x47, 0xAF,
	0xFC, 0xA8, 0xCA, 0xA0, 0x8F, 0x41, 0xD1, 0xEF,
	0xA6, 0x14, 0xCE, 0xA5, 0x6F, 0x52, 0x68, 0x97
};

// SHAKE128("a", 256 bits)
static const uint8_t FL_SHAKE128_UT_EXPECTED_BYTE_A[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x85, 0xC8, 0xDE, 0x88, 0xD2, 0x88, 0x66, 0xBF,
	0x08, 0x68, 0x09, 0x0B, 0x39, 0x61, 0x16, 0x2B,
	0xF8, 0x23, 0x92, 0xF6, 0x90, 0xD9, 0xE4, 0x73,
	0x09, 0x10, 0xF4, 0xAF, 0x7C, 0x6A, 0xB3, 0xEE
};

// SHAKE128("abc", 256 bits)
static const uint8_t FL_SHAKE128_UT_EXPECTED_ABC[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x58, 0x81, 0x09, 0x2D, 0xD8, 0x18, 0xBF, 0x5C,
	0xF8, 0xA3, 0xDD, 0xB7, 0x93, 0xFB, 0xCB, 0xA7,
	0x40, 0x97, 0xD5, 0xC5, 0x26, 0xA6, 0xD3, 0x5F,
	0x97, 0xB8, 0x33, 0x51, 0x94, 0x0F, 0x2C, 0xC8
};

// SHAKE128("123456789", 256 bits)
static const uint8_t FL_SHAKE128_UT_EXPECTED_123456789[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x1A, 0xCA, 0x6B, 0x9E, 0x65, 0x1B, 0x5F, 0x20,
	0x07, 0x9A, 0x30, 0x5C, 0xA8, 0xF8, 0x6D, 0x39,
	0xB9, 0x45, 0x1C, 0x4C, 0x32, 0x87, 0x3F, 0x95,
	0xF8, 0xB3, 0x15, 0x83, 0x4B, 0xD5, 0xF2, 0x72
};

// SHAKE128("abcdefghijklmnopqrstuvwxyz", 256 bits)
static const uint8_t FL_SHAKE128_UT_EXPECTED_LOWERCASE_ALPHABET[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x96, 0x1C, 0x91, 0x9C, 0x08, 0x54, 0x57, 0x6E,
	0x56, 0x13, 0x20, 0xE8, 0x15, 0x14, 0xBF, 0x37,
	0x24, 0x19, 0x7D, 0x07, 0x15, 0xE1, 0x6A, 0x36,
	0x45, 0x20, 0x38, 0x4E, 0xE9, 0x97, 0xF6, 0xEF
};

// SHAKE128("Test data of Santtu S. Nyman", 256 bits)
static const uint8_t FL_SHAKE128_UT_EXPECTED_SANTTU_TEST_DATA[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x9E, 0x1D, 0x0E, 0x16, 0x7F, 0x86, 0x18, 0x22,
	0xD9, 0x50, 0x22, 0xC7, 0xA1, 0x51, 0x14, 0x9E,
	0x0B, 0x3A, 0x97, 0xA3, 0xC0, 0x62, 0xF7, 0xAE,
	0x5E, 0x27, 0x48, 0x52, 0xA9, 0x5E, 0xCB, 0xD0
};

// SHAKE128("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 256 bits)  (448-bit message)
static const uint8_t FL_SHAKE128_UT_EXPECTED_FIPS_448_BIT[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x1A, 0x96, 0x18, 0x2B, 0x50, 0xFB, 0x8C, 0x7E,
	0x74, 0xE0, 0xA7, 0x07, 0x78, 0x8F, 0x55, 0xE9,
	0x82, 0x09, 0xB8, 0xD9, 0x1F, 0xAD, 0xE8, 0xF3,
	0x2F, 0x8D, 0xD5, 0xCF, 0xF7, 0xBF, 0x21, 0xF5
};

// SHAKE128("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu", 256 bits)  (896-bit message)
static const uint8_t FL_SHAKE128_UT_EXPECTED_FIPS_896_BIT[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x7B, 0x6D, 0xF6, 0xFF, 0x18, 0x11, 0x73, 0xB6,
	0xD7, 0x89, 0x8D, 0x7F, 0xF6, 0x3F, 0xB0, 0x7B,
	0x7C, 0x23, 0x7D, 0xAF, 0x47, 0x1A, 0x5A, 0xE5,
	0x60, 0x2A, 0xDB, 0xCC, 0xEF, 0x9C, 0xCF, 0x4B
};

// SHAKE128(64 KiB of 0x00 bytes, 256 bits)
static const uint8_t FL_SHAKE128_UT_EXPECTED_64KIB_ZERO_BYTES[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0xCF, 0x81, 0x08, 0x73, 0xCC, 0x61, 0x42, 0x08,
	0x3D, 0x49, 0x26, 0x6D, 0x1A, 0x2C, 0x7E, 0x99,
	0x1A, 0xBA, 0x93, 0xCA, 0x54, 0xED, 0x0E, 0x3D,
	0x5B, 0x89, 0xA3, 0x55, 0xDE, 0xCA, 0xAD, 0xD0
};

// SHAKE128(64 KiB of 0xFF bytes, 256 bits)
static const uint8_t FL_SHAKE128_UT_EXPECTED_64KIB_FF_BYTES[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x47, 0x14, 0x2D, 0x56, 0xF1, 0xA6, 0x2B, 0x6A,
	0xA3, 0xC6, 0xC8, 0xC6, 0xBB, 0xB8, 0xB4, 0x7B,
	0x29, 0x82, 0x3C, 0xE0, 0x68, 0x75, 0x81, 0xEA,
	0x1B, 0x1B, 0x87, 0xA1, 0x13, 0x4C, 0x81, 0x02
};

// SHAKE128(1000000 x 'a', 256 bits)
static const uint8_t FL_SHAKE128_UT_EXPECTED_MILLION_A[FL_SHAKE128_UT_OUTPUT_SIZE] =
{
	0x9D, 0x22, 0x2C, 0x79, 0xC4, 0xFF, 0x9D, 0x09,
	0x2C, 0xF6, 0xCA, 0x86, 0x14, 0x3A, 0xA4, 0x11,
	0xE3, 0x69, 0x97, 0x38, 0x08, 0xEF, 0x97, 0x09,
	0x32, 0x55, 0x82, 0x6C, 0x55, 0x72, 0xEF, 0x58
};

// A pattern input length and the expected 32-byte output of the pattern of that length.
typedef struct
{
	size_t length;
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
} FlShake128UtPatternVector;

// Pattern lengths around the ends of the first, second and third block. When the last block
// of the input holds 167 bytes, the domain padding byte 0x1F and the final padding byte 0x80
// land in the same byte and give 0x9F. When the input fills its last block exactly, the
// padding takes a whole additional block.
static const FlShake128UtPatternVector FlShake128UtPatternVectors[] =
{
	{
		1,
		{
			0x0B, 0x78, 0x44, 0x69, 0xA0, 0x62, 0x8E, 0x03,
			0x86, 0x1C, 0xD8, 0xA1, 0x96, 0xDF, 0xAF, 0xA0,
			0xE9, 0xE8, 0x05, 0x6D, 0x04, 0xCD, 0xDC, 0xC4,
			0x9F, 0x07, 0x46, 0xB9, 0xAD, 0x43, 0xCC, 0xB2
		}
	},
	{
		166,
		{
			0x3B, 0xA5, 0x4A, 0x14, 0x10, 0x81, 0x55, 0x83,
			0xE6, 0x00, 0xDB, 0x44, 0x0B, 0x79, 0x53, 0x0C,
			0x7D, 0x4D, 0x54, 0x96, 0x21, 0xDC, 0x26, 0x0A,
			0xB8, 0x85, 0x55, 0xE3, 0xF2, 0x47, 0x29, 0xA4
		}
	},
	{
		167,
		{
			0x1E, 0x55, 0x27, 0x91, 0xCC, 0x4E, 0x93, 0xA0,
			0xD4, 0xA8, 0xDC, 0x47, 0xAE, 0x49, 0x22, 0x8C,
			0x2F, 0xAA, 0x86, 0x9E, 0x40, 0xE6, 0x28, 0xF6,
			0xAC, 0xE4, 0x77, 0xAE, 0xC3, 0xF1, 0xCA, 0x7A
		}
	},
	{
		168,
		{
			0xF1, 0x52, 0x77, 0xEB, 0x61, 0xC4, 0x90, 0x8D,
			0x44, 0xA2, 0x85, 0x3F, 0x3C, 0xDE, 0x07, 0x1A,
			0xE2, 0xED, 0x7A, 0x23, 0x46, 0x1F, 0xBE, 0x16,
			0x2A, 0x1A, 0x98, 0xCF, 0x68, 0x75, 0x05, 0x9C
		}
	},
	{
		169,
		{
			0x01, 0x5B, 0xE3, 0x33, 0x8C, 0x98, 0x6D, 0x98,
			0x46, 0xAF, 0xFA, 0x0F, 0x94, 0xB4, 0xAF, 0xC2,
			0xA7, 0x6B, 0xC2, 0x89, 0xC7, 0x09, 0xE1, 0xA5,
			0x96, 0xEC, 0x9E, 0xCC, 0xF0, 0x90, 0xA7, 0x73
		}
	},
	{
		334,
		{
			0x01, 0x12, 0xE5, 0x69, 0xD5, 0x76, 0x76, 0x7A,
			0xAD, 0x57, 0x59, 0x19, 0xD1, 0xE8, 0x34, 0x7F,
			0x45, 0x5E, 0x08, 0x1E, 0x31, 0x25, 0xA9, 0x25,
			0x7E, 0x05, 0xED, 0xBC, 0x0A, 0x49, 0x88, 0x63
		}
	},
	{
		335,
		{
			0xAE, 0xC2, 0x67, 0xCA, 0xCD, 0xE6, 0xC6, 0x17,
			0xC3, 0xE5, 0x9F, 0xCA, 0x94, 0x5C, 0x46, 0x81,
			0xDF, 0x69, 0x07, 0xEE, 0xED, 0x62, 0x8A, 0xB0,
			0x03, 0xA5, 0xDA, 0xEA, 0x39, 0x6F, 0xAD, 0x51
		}
	},
	{
		336,
		{
			0x1E, 0xC1, 0xF8, 0x88, 0x7F, 0xB8, 0xA5, 0xEC,
			0xD8, 0xFC, 0x26, 0x92, 0x20, 0x33, 0x20, 0x26,
			0x7A, 0x3B, 0xE6, 0x36, 0x50, 0x9F, 0x5A, 0x00,
			0x65, 0xEF, 0x59, 0x43, 0x41, 0xB8, 0x49, 0x98
		}
	},
	{
		337,
		{
			0x68, 0x05, 0x8E, 0x90, 0x60, 0x41, 0x4D, 0x32,
			0xA9, 0x7A, 0x26, 0xEF, 0x13, 0xE0, 0xEA, 0xBE,
			0x58, 0x0F, 0x65, 0xCA, 0x65, 0x4A, 0x84, 0x1D,
			0x12, 0x78, 0x02, 0x1C, 0x1C, 0x10, 0x46, 0xEE
		}
	},
	{
		503,
		{
			0x73, 0x39, 0xBF, 0x9B, 0x3B, 0x92, 0x41, 0x86,
			0x1B, 0x90, 0xFB, 0x8F, 0x0E, 0x5E, 0xD8, 0x71,
			0x8B, 0x08, 0x6E, 0x0C, 0x52, 0x6A, 0x64, 0x16,
			0x4A, 0xD0, 0xF8, 0x28, 0x0F, 0xFC, 0x26, 0x1F
		}
	},
	{
		504,
		{
			0x6E, 0xD8, 0xCF, 0x66, 0x01, 0xB5, 0x04, 0x98,
			0x12, 0x2D, 0xBD, 0x89, 0xE9, 0xC0, 0x59, 0xA0,
			0x7C, 0xCF, 0x48, 0xA9, 0x7F, 0x89, 0xA3, 0x76,
			0x4D, 0xA6, 0x7B, 0xA8, 0xF9, 0x40, 0x37, 0xB3
		}
	},
	{
		505,
		{
			0x8F, 0x1B, 0xEB, 0x26, 0x7D, 0x6D, 0xEF, 0xCA,
			0x6D, 0x63, 0xB1, 0x1D, 0x52, 0x25, 0xE2, 0xDB,
			0x33, 0x71, 0xE7, 0xED, 0x62, 0x71, 0x29, 0xF5,
			0xCB, 0x0F, 0x6D, 0x36, 0x4E, 0x37, 0x3A, 0x03
		}
	}
};

#define FL_SHAKE128_UT_PATTERN_VECTOR_COUNT (sizeof(FlShake128UtPatternVectors) / sizeof(FlShake128UtPatternVectors[0]))
// The last vector of the table is the longest one. It spans four blocks, the last of which holds only one input byte.
#define FL_SHAKE128_UT_LONGEST_PATTERN_VECTOR_INDEX (FL_SHAKE128_UT_PATTERN_VECTOR_COUNT - 1)

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// Computes SHAKE128 of a buffer given in a single call, and reads outputSize bytes of output in a single call.
static void FlShake128UtCompute(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const void* data, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) uint8_t* output)
{
	FlShake128Context context;
	FlShake128CreateHash(&context);
	FlShake128HashData(&context, dataSize, data);
	FlShake128FinishInput(&context);
	FlShake128ReadOutput(&context, outputSize, output);
}

// Computes SHAKE128 of a buffer given in chunks of chunkSize bytes, with a shorter last chunk, and reads outputSize bytes of output in a single call.
static void FlShake128UtComputeInChunks(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t chunkSize, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) uint8_t* output)
{
	FlShake128Context context;
	FlShake128CreateHash(&context);
	for (size_t offset = 0; offset < dataSize; offset += chunkSize)
	{
		size_t remainingSize = dataSize - offset;
		FlShake128HashData(&context, remainingSize < chunkSize ? remainingSize : chunkSize, data + offset);
	}
	FlShake128FinishInput(&context);
	FlShake128ReadOutput(&context, outputSize, output);
}

// Reads outputSize bytes of output from a finished context in reads of readSize bytes, with a shorter last read.
static void FlShake128UtReadInChunks(_Inout_ FlShake128Context* context, _In_ size_t readSize, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) uint8_t* output)
{
	for (size_t offset = 0; offset < outputSize; offset += readSize)
	{
		size_t remainingSize = outputSize - offset;
		FlShake128ReadOutput(context, remainingSize < readSize ? remainingSize : readSize, output + offset);
	}
}

// Reads outputSize bytes of the output of empty input in reads of readSize bytes, with a shorter last read.
static void FlShake128UtComputeEmptyInReads(_In_ size_t readSize, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) uint8_t* output)
{
	FlShake128Context context;
	FlShake128CreateHash(&context);
	FlShake128FinishInput(&context);
	FlShake128UtReadInChunks(&context, readSize, outputSize, output);
}

// Fills a buffer with the pattern in which byte i is i modulo 256.
static void FlShake128UtFillPattern(_In_ size_t size, _Out_writes_bytes_all_(size) uint8_t* buffer)
{
	for (size_t i = 0; i < size; i++)
	{
		buffer[i] = (uint8_t)(i & 0xFF);
	}
}

// ---------------------------------------------------------------------------
// Test cases for the input
// ---------------------------------------------------------------------------

// SHAKE128 of empty input must equal the published reference value, which is the first 32 bytes of the long reference output.
static void FlShake128UtEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(0, emptyData, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtEmptyInput");

	// Finishing the input directly after initialization also gives the output of empty input.
	FlShake128Context context;
	FlShake128CreateHash(&context);
	FlShake128FinishInput(&context);
	FlShake128ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtEmptyInput_NoHashDataCall");
}

// SHAKE128("The quick brown fox jumps over the lazy dog"), and the same sentence with its last letter
// changed. Both outputs are published vectors.
static void FlShake128UtQuickBrownFox(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	static const uint8_t changedData[] = "The quick brown fox jumps over the lazy dof";
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtQuickBrownFox");
	FlShake128UtCompute(sizeof(changedData) - 1, changedData, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_QUICK_BROWN_FOX_DOF, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtQuickBrownFox_LastLetterChanged");
}

// SHAKE128("Hello world").
static void FlShake128UtHelloWorld(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Hello world";
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_HELLO_WORLD, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtHelloWorld");
}

// SHAKE128("a").
static void FlShake128UtSingleByteA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = { 'a' };
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data), data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_BYTE_A, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtSingleByteA");
}

// SHAKE128("abc").
static void FlShake128UtStringAbc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_ABC, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtStringAbc");
}

// SHAKE128("123456789").
static void FlShake128UtDigitString(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "123456789";
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_123456789, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtDigitString");
}

// SHAKE128("abcdefghijklmnopqrstuvwxyz").
static void FlShake128UtLowercaseAlphabet(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghijklmnopqrstuvwxyz";
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_LOWERCASE_ALPHABET, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtLowercaseAlphabet");
}

// SHAKE128("Test data of Santtu S. Nyman").
static void FlShake128UtSanttuTestData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Test data of Santtu S. Nyman";
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_SANTTU_TEST_DATA, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtSanttuTestData");
}

// SHAKE128(64 KiB of 0x00 bytes), fed one byte at a time.
static void FlShake128Ut64KiBZeroBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t zeroByte = 0x00;
	FlShake128Context context;
	FlShake128CreateHash(&context);
	for (size_t i = 0; i < FL_SHAKE128_UT_64_KIB_SIZE; i++)
	{
		FlShake128HashData(&context, 1, &zeroByte);
	}
	FlShake128FinishInput(&context);
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128Ut64KiBZeroBytes");
}

// SHAKE128(64 KiB of 0xFF bytes), fed one byte at a time.
static void FlShake128Ut64KiBFfBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t ffByte = 0xFF;
	FlShake128Context context;
	FlShake128CreateHash(&context);
	for (size_t i = 0; i < FL_SHAKE128_UT_64_KIB_SIZE; i++)
	{
		FlShake128HashData(&context, 1, &ffByte);
	}
	FlShake128FinishInput(&context);
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_64KIB_FF_BYTES, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128Ut64KiBFfBytes");
}

// Feeding data in multiple chunks must produce the same output as a single call.
static void FlShake128UtStreamingEquality(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t wholeOutput[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(wholeOutput), wholeOutput);
	FL_UT_CHECK(memcmp(wholeOutput, FL_SHAKE128_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtStreamingEquality_Whole");

	// Split 1 + remainder.
	{
		FlShake128Context context;
		FlShake128CreateHash(&context);
		FlShake128HashData(&context, 1, data);
		FlShake128HashData(&context, sizeof(data) - 2, data + 1);
		FlShake128FinishInput(&context);
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, wholeOutput, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtStreamingEquality_1_rest");
	}

	// Split at midpoint.
	{
		size_t midpoint = (sizeof(data) - 1) / 2;
		FlShake128Context context;
		FlShake128CreateHash(&context);
		FlShake128HashData(&context, midpoint, data);
		FlShake128HashData(&context, sizeof(data) - 1 - midpoint, data + midpoint);
		FlShake128FinishInput(&context);
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, wholeOutput, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtStreamingEquality_mid");
	}

	// One byte at a time.
	{
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128UtComputeInChunks(sizeof(data) - 1, data, 1, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, wholeOutput, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtStreamingEquality_1x43");
	}

	// Split at every possible position within a short input.
	{
		static const uint8_t shortData[] = "abcd";
		uint8_t expectedShort[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128UtCompute(sizeof(shortData) - 1, shortData, sizeof(expectedShort), expectedShort);
		int allSplitsMatch = 1;
		for (size_t n = sizeof(shortData) - 1, splitAt = 1; splitAt < n; splitAt++)
		{
			FlShake128Context context;
			FlShake128CreateHash(&context);
			FlShake128HashData(&context, splitAt, shortData);
			FlShake128HashData(&context, n - splitAt, shortData + splitAt);
			FlShake128FinishInput(&context);
			uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
			FlShake128ReadOutput(&context, sizeof(output), output);
			if (memcmp(output, expectedShort, FL_SHAKE128_UT_OUTPUT_SIZE) != 0)
			{
				allSplitsMatch = 0;
				break;
			}
		}
		FL_UT_CHECK(allSplitsMatch, "FlShake128UtStreamingEquality_AllSplits");
	}
}

// Passing a zero-length chunk must not alter the output.
static void FlShake128UtZeroLengthChunkNoEffect(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";

	// Zero-length call before actual data.
	{
		FlShake128Context context;
		FlShake128CreateHash(&context);
		FlShake128HashData(&context, 0, data);
		FlShake128HashData(&context, sizeof(data) - 1, data);
		FlShake128FinishInput(&context);
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_ABC, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtZeroLengthChunkNoEffect_Before");
	}

	// Zero-length call after actual data.
	{
		FlShake128Context context;
		FlShake128CreateHash(&context);
		FlShake128HashData(&context, sizeof(data) - 1, data);
		FlShake128HashData(&context, 0, data);
		FlShake128FinishInput(&context);
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_ABC, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtZeroLengthChunkNoEffect_After");
	}

	// Zero-length call in the middle of actual data.
	{
		FlShake128Context context;
		FlShake128CreateHash(&context);
		FlShake128HashData(&context, 1, data);
		FlShake128HashData(&context, 0, data);
		FlShake128HashData(&context, sizeof(data) - 2, data + 1);
		FlShake128FinishInput(&context);
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_ABC, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtZeroLengthChunkNoEffect_Middle");
	}

	// Zero-length call exactly at a block boundary, where no partial block is pending but blocks have been processed.
	{
		uint8_t pattern[FL_SHAKE128_UT_MULTI_BLOCK_PATTERN_SIZE];
		FlShake128UtFillPattern(sizeof(pattern), pattern);
		const FlShake128UtPatternVector* vector = &FlShake128UtPatternVectors[FL_SHAKE128_UT_LONGEST_PATTERN_VECTOR_INDEX];
		FlShake128Context context;
		FlShake128CreateHash(&context);
		FlShake128HashData(&context, FL_SHAKE128_BLOCK_SIZE, pattern);
		FlShake128HashData(&context, 0, pattern + FL_SHAKE128_BLOCK_SIZE);
		FlShake128HashData(&context, vector->length - FL_SHAKE128_BLOCK_SIZE, pattern + FL_SHAKE128_BLOCK_SIZE);
		FlShake128FinishInput(&context);
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, vector->output, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtZeroLengthChunkNoEffect_BlockBoundary");
	}
}

// Same input must always produce the same output (no hidden mutable state).
static void FlShake128UtDeterminism(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t firstOutput[FL_SHAKE128_UT_OUTPUT_SIZE];
	uint8_t secondOutput[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(firstOutput), firstOutput);
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(secondOutput), secondOutput);
	FL_UT_CHECK(memcmp(firstOutput, secondOutput, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtDeterminism");
}

// Two known-distinct inputs must produce different outputs.
static void FlShake128UtDifferentInputsDifferentOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = { 'a' };
	static const uint8_t dataB[] = { 'b' };
	uint8_t outputA[FL_SHAKE128_UT_OUTPUT_SIZE];
	uint8_t outputB[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(dataA), dataA, sizeof(outputA), outputA);
	FlShake128UtCompute(sizeof(dataB), dataB, sizeof(outputB), outputB);
	FL_UT_CHECK(memcmp(outputA, outputB, FL_SHAKE128_UT_OUTPUT_SIZE) != 0, "FlShake128UtDifferentInputsDifferentOutput_1byte");

	static const uint8_t dataC[] = "abc";
	static const uint8_t dataD[] = "cba";
	uint8_t outputC[FL_SHAKE128_UT_OUTPUT_SIZE];
	uint8_t outputD[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(dataC) - 1, dataC, sizeof(outputC), outputC);
	FlShake128UtCompute(sizeof(dataD) - 1, dataD, sizeof(outputD), outputD);
	FL_UT_CHECK(memcmp(outputC, outputD, FL_SHAKE128_UT_OUTPUT_SIZE) != 0, "FlShake128UtDifferentInputsDifferentOutput_Reversed");

	// Inputs that differ only in length, where the extra bytes are zeros. SHAKE128 does not encode the
	// length, so this relies on the padding marking where the input ends.
	static const uint8_t zeroBytes[2] = { 0x00, 0x00 };
	uint8_t outputOneZero[FL_SHAKE128_UT_OUTPUT_SIZE];
	uint8_t outputTwoZeros[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(1, zeroBytes, sizeof(outputOneZero), outputOneZero);
	FlShake128UtCompute(2, zeroBytes, sizeof(outputTwoZeros), outputTwoZeros);
	FL_UT_CHECK(memcmp(outputOneZero, outputTwoZeros, FL_SHAKE128_UT_OUTPUT_SIZE) != 0, "FlShake128UtDifferentInputsDifferentOutput_LengthOnly");
}

// Two interleaved SHAKE128 calculations must not interfere with each other, both while hashing and while reading.
static void FlShake128UtContextIsolation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = "abc";
	static const uint8_t dataB[] = "123";
	uint8_t expectedA[FL_SHAKE128_UT_OUTPUT_SIZE];
	uint8_t expectedB[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(dataA) - 1, dataA, sizeof(expectedA), expectedA);
	FlShake128UtCompute(sizeof(dataB) - 1, dataB, sizeof(expectedB), expectedB);

	// Interleave byte-by-byte input to both contexts.
	FlShake128Context contextA;
	FlShake128Context contextB;
	FlShake128CreateHash(&contextA);
	FlShake128CreateHash(&contextB);
	for (size_t n = sizeof(dataA) - 1, i = 0; i < n; i++)
	{
		FlShake128HashData(&contextA, 1, dataA + i);
		FlShake128HashData(&contextB, 1, dataB + i);
	}
	FlShake128FinishInput(&contextA);
	FlShake128FinishInput(&contextB);

	// Interleave byte-by-byte reads from both contexts. The buffers are filled first, so that a byte the
	// reads fail to write can not match by leftover stack contents.
	uint8_t outputA[FL_SHAKE128_UT_OUTPUT_SIZE];
	uint8_t outputB[FL_SHAKE128_UT_OUTPUT_SIZE];
	memset(outputA, FL_SHAKE128_UT_GUARD_BYTE, sizeof(outputA));
	memset(outputB, FL_SHAKE128_UT_GUARD_BYTE, sizeof(outputB));
	for (size_t i = 0; i < FL_SHAKE128_UT_OUTPUT_SIZE; i++)
	{
		FlShake128ReadOutput(&contextA, 1, outputA + i);
		FlShake128ReadOutput(&contextB, 1, outputB + i);
	}
	FL_UT_CHECK(memcmp(outputA, expectedA, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtContextIsolation_A");
	FL_UT_CHECK(memcmp(outputB, expectedB, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtContextIsolation_B");
	FL_UT_CHECK(memcmp(outputA, FL_SHAKE128_UT_EXPECTED_ABC, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtContextIsolation_A_Reference");
}

// The 896-bit (112-byte) message. It fits in one 168-byte block together with its padding.
static void FlShake128UtFips896BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_FIPS_896_BIT, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtFips896BitMessage");
	FlShake128UtComputeInChunks(sizeof(data) - 1, data, 1, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_FIPS_896_BIT, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtFips896BitMessage_ByteByByte");
}

// The 448-bit (56-byte) message.
static void FlShake128UtFips448BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_FIPS_448_BIT, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtFips448BitMessage");
}

// One million 'a' characters, fed in chunks of uneven sizes so that the partial block and
// full block paths of FlShake128HashData alternate.
static void FlShake128UtMillionA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t chunkSizes[] = { 1, 167, 168, 169, 1000, 333, 335, 336, 7 };
	uint8_t chunkBuffer[FL_SHAKE128_UT_MILLION_A_CHUNK_BUFFER_SIZE];
	memset(chunkBuffer, 'a', sizeof(chunkBuffer));

	FlShake128Context context;
	FlShake128CreateHash(&context);
	size_t hashedSize = 0;
	size_t chunkSizeIndex = 0;
	while (hashedSize < FL_SHAKE128_UT_MILLION_A_SIZE)
	{
		size_t chunkSize = chunkSizes[chunkSizeIndex];
		chunkSizeIndex = (chunkSizeIndex + 1) % (sizeof(chunkSizes) / sizeof(chunkSizes[0]));
		if (chunkSize > sizeof(chunkBuffer))
		{
			chunkSize = sizeof(chunkBuffer);
		}
		if (chunkSize > FL_SHAKE128_UT_MILLION_A_SIZE - hashedSize)
		{
			chunkSize = FL_SHAKE128_UT_MILLION_A_SIZE - hashedSize;
		}
		FlShake128HashData(&context, chunkSize, chunkBuffer);
		hashedSize += chunkSize;
	}
	FlShake128FinishInput(&context);
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_MILLION_A, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtMillionA");
}

// Pattern inputs whose lengths are around the block boundaries, hashed in one call and one byte at a time.
static void FlShake128UtPaddingBoundaries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHAKE128_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlShake128UtFillPattern(sizeof(pattern), pattern);
	for (size_t i = 0; i < FL_SHAKE128_UT_PATTERN_VECTOR_COUNT; i++)
	{
		const FlShake128UtPatternVector* vector = &FlShake128UtPatternVectors[i];
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128UtCompute(vector->length, pattern, sizeof(output), output);
		if (memcmp(output, vector->output, FL_SHAKE128_UT_OUTPUT_SIZE) != 0)
		{
			printf("  pattern length %zu (single call)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(output, vector->output, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtPaddingBoundaries_SingleCall");
		FlShake128UtComputeInChunks(vector->length, pattern, 1, sizeof(output), output);
		if (memcmp(output, vector->output, FL_SHAKE128_UT_OUTPUT_SIZE) != 0)
		{
			printf("  pattern length %zu (byte by byte)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(output, vector->output, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtPaddingBoundaries_ByteByByte");
	}
}

// A multi-block input split in every possible way into two and three chunks, and in fixed
// chunk sizes, must give the same output as a single call.
static void FlShake128UtStreamingAllSplitsMultiBlock(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHAKE128_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlShake128UtFillPattern(sizeof(pattern), pattern);
	uint8_t wholeOutput[FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(pattern), pattern, sizeof(wholeOutput), wholeOutput);

	// Every two-way split, including the empty first and last chunks.
	int allTwoWaySplitsMatch = 1;
	for (size_t splitAt = 0; splitAt <= sizeof(pattern); splitAt++)
	{
		FlShake128Context context;
		FlShake128CreateHash(&context);
		FlShake128HashData(&context, splitAt, pattern);
		FlShake128HashData(&context, sizeof(pattern) - splitAt, pattern + splitAt);
		FlShake128FinishInput(&context);
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128ReadOutput(&context, sizeof(output), output);
		if (memcmp(output, wholeOutput, FL_SHAKE128_UT_OUTPUT_SIZE) != 0)
		{
			allTwoWaySplitsMatch = 0;
			break;
		}
	}
	FL_UT_CHECK(allTwoWaySplitsMatch, "FlShake128UtStreamingAllSplitsMultiBlock_TwoWay");

	// Every three-way split.
	int allThreeWaySplitsMatch = 1;
	for (size_t firstSplit = 0; firstSplit <= sizeof(pattern) && allThreeWaySplitsMatch; firstSplit++)
	{
		for (size_t secondSplit = firstSplit; secondSplit <= sizeof(pattern); secondSplit++)
		{
			FlShake128Context context;
			FlShake128CreateHash(&context);
			FlShake128HashData(&context, firstSplit, pattern);
			FlShake128HashData(&context, secondSplit - firstSplit, pattern + firstSplit);
			FlShake128HashData(&context, sizeof(pattern) - secondSplit, pattern + secondSplit);
			FlShake128FinishInput(&context);
			uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
			FlShake128ReadOutput(&context, sizeof(output), output);
			if (memcmp(output, wholeOutput, FL_SHAKE128_UT_OUTPUT_SIZE) != 0)
			{
				allThreeWaySplitsMatch = 0;
				break;
			}
		}
	}
	FL_UT_CHECK(allThreeWaySplitsMatch, "FlShake128UtStreamingAllSplitsMultiBlock_ThreeWay");

	// Fixed chunk sizes around the block size and the lane size.
	static const size_t chunkSizes[] = { 1, 7, 8, 167, 168, 169, 335 };
	int allChunkSizesMatch = 1;
	for (size_t n = sizeof(chunkSizes) / sizeof(chunkSizes[0]), i = 0; i < n; i++)
	{
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128UtComputeInChunks(sizeof(pattern), pattern, chunkSizes[i], sizeof(output), output);
		if (memcmp(output, wholeOutput, FL_SHAKE128_UT_OUTPUT_SIZE) != 0)
		{
			printf("  chunk size %zu\n", chunkSizes[i]);
			allChunkSizesMatch = 0;
		}
	}
	FL_UT_CHECK(allChunkSizesMatch, "FlShake128UtStreamingAllSplitsMultiBlock_ChunkSizes");
}

// Input that is not aligned must give the same output as aligned input. The longest pattern
// vector spans several blocks, so full blocks are read from the unaligned caller buffer.
static void FlShake128UtUnalignedInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const FlShake128UtPatternVector* vector = &FlShake128UtPatternVectors[FL_SHAKE128_UT_LONGEST_PATTERN_VECTOR_INDEX];
	// A uint64_t array makes the start of the buffer 8-byte aligned, so offset 0 is aligned and offsets 1 to 7 are not.
	uint64_t alignedStorage[(FL_SHAKE128_UT_MULTI_BLOCK_PATTERN_SIZE + FL_SHAKE128_UT_MAX_MISALIGNMENT + sizeof(uint64_t) - 1) / sizeof(uint64_t)];
	uint8_t* buffer = (uint8_t*)alignedStorage;
	int allOffsetsMatch = 1;
	for (size_t offset = 0; offset <= FL_SHAKE128_UT_MAX_MISALIGNMENT; offset++)
	{
		memset(alignedStorage, 0, sizeof(alignedStorage));
		FlShake128UtFillPattern(vector->length, buffer + offset);
		uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];
		FlShake128UtCompute(vector->length, buffer + offset, sizeof(output), output);
		if (memcmp(output, vector->output, FL_SHAKE128_UT_OUTPUT_SIZE) != 0)
		{
			printf("  input offset %zu\n", offset);
			allOffsetsMatch = 0;
		}
	}
	FL_UT_CHECK(allOffsetsMatch, "FlShake128UtUnalignedInput");
}

// 64 KiB inputs passed in a single call, which absorbs full blocks directly from the caller's buffer.
static void FlShake128UtLargeSingleCall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t* buffer = (uint8_t*)malloc(FL_SHAKE128_UT_64_KIB_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlShake128UtLargeSingleCall_Allocation");
	if (buffer == NULL)
	{
		return;
	}
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];

	memset(buffer, 0x00, FL_SHAKE128_UT_64_KIB_SIZE);
	FlShake128UtCompute(FL_SHAKE128_UT_64_KIB_SIZE, buffer, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtLargeSingleCall_ZeroBytes");

	memset(buffer, 0xFF, FL_SHAKE128_UT_64_KIB_SIZE);
	FlShake128UtCompute(FL_SHAKE128_UT_64_KIB_SIZE, buffer, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_64KIB_FF_BYTES, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtLargeSingleCall_FfBytes");

	free(buffer);
}

// ---------------------------------------------------------------------------
// Test cases for the output
// ---------------------------------------------------------------------------

// The 4096-bit output of empty input, read in a single call and one byte at a time.
// It spans four output blocks, so the state is permuted between them.
static void FlShake128UtEmptyInputLongOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	uint8_t output[FL_SHAKE128_UT_LONG_OUTPUT_SIZE];
	FlShake128UtCompute(0, emptyData, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, FL_SHAKE128_UT_LONG_OUTPUT_SIZE) == 0, "FlShake128UtEmptyInputLongOutput_SingleRead");
	FlShake128UtComputeEmptyInReads(1, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, FL_SHAKE128_UT_LONG_OUTPUT_SIZE) == 0, "FlShake128UtEmptyInputLongOutput_ByteByByte");
}

// The 1600-bit message of the NIST example values (200 bytes of 0xA3) with 4096 bits of output.
// The input spans two blocks and the output four. Hashed and read in single calls, and one byte at a time.
static void FlShake128Ut1600BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t message[FL_SHAKE128_UT_1600_BIT_MESSAGE_SIZE];
	memset(message, FL_SHAKE128_UT_1600_BIT_MESSAGE_BYTE, sizeof(message));
	uint8_t output[FL_SHAKE128_UT_LONG_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(message), message, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_1600_BIT_LONG, FL_SHAKE128_UT_LONG_OUTPUT_SIZE) == 0, "FlShake128Ut1600BitMessage_SingleCalls");

	FlShake128Context context;
	FlShake128CreateHash(&context);
	for (size_t i = 0; i < sizeof(message); i++)
	{
		FlShake128HashData(&context, 1, message + i);
	}
	FlShake128FinishInput(&context);
	FlShake128UtReadInChunks(&context, 1, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_1600_BIT_LONG, FL_SHAKE128_UT_LONG_OUTPUT_SIZE) == 0, "FlShake128Ut1600BitMessage_ByteByByte");
}

// For the same input, a shorter output must be a prefix of a longer output. The output sizes are
// around the ends of the output blocks.
static void FlShake128UtOutputLengthPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	static const size_t outputSizes[] = { 1, 8, 16, 32, 167, 168, 169, 335, 336, 337, 503, 504, 505, 511, 512 };
	int allPrefixesMatch = 1;
	for (size_t n = sizeof(outputSizes) / sizeof(outputSizes[0]), i = 0; i < n; i++)
	{
		uint8_t output[FL_SHAKE128_UT_LONG_OUTPUT_SIZE];
		FlShake128UtCompute(0, emptyData, outputSizes[i], output);
		if (memcmp(output, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, outputSizes[i]) != 0)
		{
			printf("  output size %zu\n", outputSizes[i]);
			allPrefixesMatch = 0;
		}
	}
	FL_UT_CHECK(allPrefixesMatch, "FlShake128UtOutputLengthPrefix_EmptyInput");

	// Also for non-empty input, where the longer output continues past the first block.
	static const uint8_t data[] = "abc";
	uint8_t longOutput[FL_SHAKE128_UT_LONG_OUTPUT_SIZE];
	FlShake128UtCompute(sizeof(data) - 1, data, sizeof(longOutput), longOutput);
	FL_UT_CHECK(memcmp(longOutput, FL_SHAKE128_UT_EXPECTED_ABC, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtOutputLengthPrefix_Abc");
}

// The output read in any split must be the same as the output read in a single call.
static void FlShake128UtOutputStreamingSplits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t output[FL_SHAKE128_UT_LONG_OUTPUT_SIZE];

	// Every two-way split, including empty first and last reads.
	int allTwoWaySplitsMatch = 1;
	for (size_t splitAt = 0; splitAt <= sizeof(output); splitAt++)
	{
		FlShake128Context context;
		FlShake128CreateHash(&context);
		FlShake128FinishInput(&context);
		FlShake128ReadOutput(&context, splitAt, output);
		FlShake128ReadOutput(&context, sizeof(output) - splitAt, output + splitAt);
		if (memcmp(output, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, FL_SHAKE128_UT_LONG_OUTPUT_SIZE) != 0)
		{
			printf("  two-way split at %zu\n", splitAt);
			allTwoWaySplitsMatch = 0;
			break;
		}
	}
	FL_UT_CHECK(allTwoWaySplitsMatch, "FlShake128UtOutputStreamingSplits_TwoWay");

	// Every three-way split of the first bytes of the output, which span two block boundaries.
	int allThreeWaySplitsMatch = 1;
	for (size_t firstSplit = 0; firstSplit <= FL_SHAKE128_UT_THREE_WAY_SPLIT_OUTPUT_SIZE && allThreeWaySplitsMatch; firstSplit++)
	{
		for (size_t secondSplit = firstSplit; secondSplit <= FL_SHAKE128_UT_THREE_WAY_SPLIT_OUTPUT_SIZE; secondSplit++)
		{
			FlShake128Context context;
			FlShake128CreateHash(&context);
			FlShake128FinishInput(&context);
			FlShake128ReadOutput(&context, firstSplit, output);
			FlShake128ReadOutput(&context, secondSplit - firstSplit, output + firstSplit);
			FlShake128ReadOutput(&context, FL_SHAKE128_UT_THREE_WAY_SPLIT_OUTPUT_SIZE - secondSplit, output + secondSplit);
			if (memcmp(output, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, FL_SHAKE128_UT_THREE_WAY_SPLIT_OUTPUT_SIZE) != 0)
			{
				printf("  three-way split at %zu and %zu\n", firstSplit, secondSplit);
				allThreeWaySplitsMatch = 0;
				break;
			}
		}
	}
	FL_UT_CHECK(allThreeWaySplitsMatch, "FlShake128UtOutputStreamingSplits_ThreeWay");

	// Fixed read sizes around the block size and the lane size.
	static const size_t readSizes[] = { 1, 7, 8, 32, 167, 168, 169, 335 };
	int allReadSizesMatch = 1;
	for (size_t n = sizeof(readSizes) / sizeof(readSizes[0]), i = 0; i < n; i++)
	{
		FlShake128UtComputeEmptyInReads(readSizes[i], sizeof(output), output);
		if (memcmp(output, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, FL_SHAKE128_UT_LONG_OUTPUT_SIZE) != 0)
		{
			printf("  read size %zu\n", readSizes[i]);
			allReadSizesMatch = 0;
		}
	}
	FL_UT_CHECK(allReadSizesMatch, "FlShake128UtOutputStreamingSplits_ReadSizes");
}

// A read of zero bytes must not alter the output stream, before the first read, in the middle of
// a block, exactly at a block boundary and after the last read.
static void FlShake128UtZeroLengthReadNoEffect(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The buffer is filled first, so that a byte the reads fail to write can not match by leftover stack contents.
	uint8_t output[FL_SHAKE128_UT_LONG_OUTPUT_SIZE];
	memset(output, FL_SHAKE128_UT_GUARD_BYTE, sizeof(output));
	FlShake128Context context;
	FlShake128CreateHash(&context);
	FlShake128FinishInput(&context);
	FlShake128ReadOutput(&context, 0, output);
	FlShake128ReadOutput(&context, FL_SHAKE128_UT_PARTIAL_READ_SIZE, output);
	FlShake128ReadOutput(&context, 0, output + FL_SHAKE128_UT_PARTIAL_READ_SIZE);
	FlShake128ReadOutput(&context, FL_SHAKE128_BLOCK_SIZE - FL_SHAKE128_UT_PARTIAL_READ_SIZE, output + FL_SHAKE128_UT_PARTIAL_READ_SIZE);
	FlShake128ReadOutput(&context, 0, output + FL_SHAKE128_BLOCK_SIZE);
	FlShake128ReadOutput(&context, 0, output + FL_SHAKE128_BLOCK_SIZE);
	FlShake128ReadOutput(&context, sizeof(output) - FL_SHAKE128_BLOCK_SIZE, output + FL_SHAKE128_BLOCK_SIZE);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, FL_SHAKE128_UT_LONG_OUTPUT_SIZE) == 0, "FlShake128UtZeroLengthReadNoEffect");

	// A zero-size read after the last read, followed by more output, continues the stream unchanged.
	uint8_t continuation[FL_SHAKE128_UT_OUTPUT_SIZE];
	uint8_t expectedContinuation[FL_SHAKE128_UT_LONG_OUTPUT_SIZE + FL_SHAKE128_UT_OUTPUT_SIZE];
	FlShake128ReadOutput(&context, 0, continuation);
	FlShake128ReadOutput(&context, sizeof(continuation), continuation);
	FlShake128UtComputeEmptyInReads(sizeof(expectedContinuation), sizeof(expectedContinuation), expectedContinuation);
	FL_UT_CHECK(memcmp(continuation, expectedContinuation + FL_SHAKE128_UT_LONG_OUTPUT_SIZE, sizeof(continuation)) == 0, "FlShake128UtZeroLengthReadNoEffect_AfterLastRead");
}

// 64 KiB of output in a single read and in one-byte reads. Both must be equal, start with the
// reference output and end with the expected last bytes.
static void FlShake128UtLargeOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t* singleReadOutput = (uint8_t*)malloc(FL_SHAKE128_UT_64_KIB_SIZE);
	uint8_t* byteReadOutput = (uint8_t*)malloc(FL_SHAKE128_UT_64_KIB_SIZE);
	FL_UT_CHECK(singleReadOutput != NULL && byteReadOutput != NULL, "FlShake128UtLargeOutput_Allocation");
	if (singleReadOutput == NULL || byteReadOutput == NULL)
	{
		free(byteReadOutput);
		free(singleReadOutput);
		return;
	}

	FlShake128UtComputeEmptyInReads(FL_SHAKE128_UT_64_KIB_SIZE, FL_SHAKE128_UT_64_KIB_SIZE, singleReadOutput);
	FL_UT_CHECK(memcmp(singleReadOutput, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG, FL_SHAKE128_UT_LONG_OUTPUT_SIZE) == 0, "FlShake128UtLargeOutput_Start");
	FL_UT_CHECK(memcmp(singleReadOutput + FL_SHAKE128_UT_64_KIB_SIZE - FL_SHAKE128_UT_OUTPUT_SIZE, FL_SHAKE128_UT_EXPECTED_EMPTY_64KIB_OUTPUT_TAIL, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtLargeOutput_End");

	FlShake128UtComputeEmptyInReads(1, FL_SHAKE128_UT_64_KIB_SIZE, byteReadOutput);
	FL_UT_CHECK(memcmp(singleReadOutput, byteReadOutput, FL_SHAKE128_UT_64_KIB_SIZE) == 0, "FlShake128UtLargeOutput_ByteByByte");

	free(byteReadOutput);
	free(singleReadOutput);
}

// FlShake128ReadOutput must write exactly the requested number of bytes, also to an unaligned buffer,
// and also when the read continues from the middle of a block.
static void FlShake128UtOutputWriteBounds(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t outputSizes[] = { 0, 1, 32, 168, 169, FL_SHAKE128_UT_WRITE_BOUNDS_MAX_OUTPUT_SIZE };
	uint8_t buffer[FL_SHAKE128_UT_GUARD_SIZE + 1 + FL_SHAKE128_UT_WRITE_BOUNDS_MAX_OUTPUT_SIZE + FL_SHAKE128_UT_GUARD_SIZE];
	int allOutputsMatch = 1;
	int allGuardsIntact = 1;
	for (size_t n = sizeof(outputSizes) / sizeof(outputSizes[0]), i = 0; i < n; i++)
	{
		size_t outputSize = outputSizes[i];
		for (size_t outputOffset = FL_SHAKE128_UT_GUARD_SIZE; outputOffset <= FL_SHAKE128_UT_GUARD_SIZE + 1; outputOffset++)
		{
			for (size_t streamOffset = 0; streamOffset <= FL_SHAKE128_UT_PARTIAL_READ_SIZE; streamOffset += FL_SHAKE128_UT_PARTIAL_READ_SIZE)
			{
				memset(buffer, FL_SHAKE128_UT_GUARD_BYTE, sizeof(buffer));
				FlShake128Context context;
				FlShake128CreateHash(&context);
				FlShake128FinishInput(&context);
				// Read and discard the start of the output, so that the tested read starts in the middle of the first block.
				uint8_t skipped[FL_SHAKE128_UT_PARTIAL_READ_SIZE];
				FlShake128ReadOutput(&context, streamOffset, skipped);
				FlShake128ReadOutput(&context, outputSize, buffer + outputOffset);
				if (memcmp(buffer + outputOffset, FL_SHAKE128_UT_EXPECTED_EMPTY_LONG + streamOffset, outputSize) != 0)
				{
					printf("  output size %zu, buffer offset %zu, stream offset %zu\n", outputSize, outputOffset, streamOffset);
					allOutputsMatch = 0;
				}
				for (size_t j = 0; j < sizeof(buffer); j++)
				{
					int isOutputByte = j >= outputOffset && j < outputOffset + outputSize;
					if (!isOutputByte && buffer[j] != FL_SHAKE128_UT_GUARD_BYTE)
					{
						allGuardsIntact = 0;
					}
				}
			}
		}
	}
	FL_UT_CHECK(allOutputsMatch, "FlShake128UtOutputWriteBounds_Output");
	FL_UT_CHECK(allGuardsIntact, "FlShake128UtOutputWriteBounds_Guards");
}

// A context filled with garbage before initialization, and a context reused after it has been
// finished and partly read, must both give correct outputs.
static void FlShake128UtContextReuseAndGarbageInit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataAbc[] = "abc";
	static const uint8_t dataFox[] = "The quick brown fox jumps over the lazy dog";
	static const uint8_t dataA[] = { 'a' };
	uint8_t output[FL_SHAKE128_UT_OUTPUT_SIZE];

	// The garbage also puts a block offset far beyond the block size and a nonzero finished flag
	// into the context, which initialization must reset.
	FlShake128Context context;
	memset(&context, FL_SHAKE128_UT_GARBAGE_BYTE, sizeof(context));
	FlShake128CreateHash(&context);
	FlShake128HashData(&context, sizeof(dataAbc) - 1, dataAbc);
	FlShake128FinishInput(&context);
	FlShake128ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_ABC, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtContextReuseAndGarbageInit_Garbage");

	// Reuse after a read that ended in the middle of the first output block.
	FlShake128CreateHash(&context);
	FlShake128HashData(&context, sizeof(dataFox) - 1, dataFox);
	FlShake128FinishInput(&context);
	FlShake128ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtContextReuseAndGarbageInit_Reuse");

	// Reuse after multi-block input and a multi-block read that ended in the middle of a block.
	uint8_t pattern[FL_SHAKE128_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlShake128UtFillPattern(sizeof(pattern), pattern);
	FlShake128CreateHash(&context);
	FlShake128HashData(&context, sizeof(pattern), pattern);
	FlShake128FinishInput(&context);
	uint8_t discarded[FL_SHAKE128_UT_WRITE_BOUNDS_MAX_OUTPUT_SIZE];
	FlShake128ReadOutput(&context, sizeof(discarded), discarded);
	FlShake128CreateHash(&context);
	FlShake128HashData(&context, sizeof(dataA), dataA);
	FlShake128FinishInput(&context);
	FlShake128ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_BYTE_A, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtContextReuseAndGarbageInit_ReuseAfterMultiBlock");

	// Reuse of a context whose input was finished but whose output was never read.
	FlShake128CreateHash(&context);
	FlShake128HashData(&context, sizeof(dataFox) - 1, dataFox);
	FlShake128FinishInput(&context);
	FlShake128CreateHash(&context);
	FlShake128HashData(&context, sizeof(dataAbc) - 1, dataAbc);
	FlShake128FinishInput(&context);
	FlShake128ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE128_UT_EXPECTED_ABC, FL_SHAKE128_UT_OUTPUT_SIZE) == 0, "FlShake128UtContextReuseAndGarbageInit_ReuseUnread");
}

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlShake128UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlShake128UtEmptyInput);
	FL_UT_RUN_CASE(FlShake128UtQuickBrownFox);
	FL_UT_RUN_CASE(FlShake128UtHelloWorld);
	FL_UT_RUN_CASE(FlShake128UtSingleByteA);
	FL_UT_RUN_CASE(FlShake128UtStringAbc);
	FL_UT_RUN_CASE(FlShake128UtDigitString);
	FL_UT_RUN_CASE(FlShake128UtLowercaseAlphabet);
	FL_UT_RUN_CASE(FlShake128UtSanttuTestData);
	FL_UT_RUN_CASE(FlShake128Ut64KiBZeroBytes);
	FL_UT_RUN_CASE(FlShake128Ut64KiBFfBytes);
	FL_UT_RUN_CASE(FlShake128UtStreamingEquality);
	FL_UT_RUN_CASE(FlShake128UtZeroLengthChunkNoEffect);
	FL_UT_RUN_CASE(FlShake128UtDeterminism);
	FL_UT_RUN_CASE(FlShake128UtDifferentInputsDifferentOutput);
	FL_UT_RUN_CASE(FlShake128UtContextIsolation);
	FL_UT_RUN_CASE(FlShake128UtFips896BitMessage);
	FL_UT_RUN_CASE(FlShake128UtFips448BitMessage);
	FL_UT_RUN_CASE(FlShake128UtMillionA);
	FL_UT_RUN_CASE(FlShake128UtPaddingBoundaries);
	FL_UT_RUN_CASE(FlShake128UtStreamingAllSplitsMultiBlock);
	FL_UT_RUN_CASE(FlShake128UtUnalignedInput);
	FL_UT_RUN_CASE(FlShake128UtLargeSingleCall);
	FL_UT_RUN_CASE(FlShake128UtEmptyInputLongOutput);
	FL_UT_RUN_CASE(FlShake128Ut1600BitMessage);
	FL_UT_RUN_CASE(FlShake128UtOutputLengthPrefix);
	FL_UT_RUN_CASE(FlShake128UtOutputStreamingSplits);
	FL_UT_RUN_CASE(FlShake128UtZeroLengthReadNoEffect);
	FL_UT_RUN_CASE(FlShake128UtLargeOutput);
	FL_UT_RUN_CASE(FlShake128UtOutputWriteBounds);
	FL_UT_RUN_CASE(FlShake128UtContextReuseAndGarbageInit);
}
