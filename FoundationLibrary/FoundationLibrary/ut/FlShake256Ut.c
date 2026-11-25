/*
	SHAKE256 unit tests.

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

		Unit tests for FlShake256CreateHash, FlShake256HashData,
		FlShake256FinishInput and FlShake256ReadOutput.

		Reference outputs were obtained independently of this implementation.
		The 4096-bit output of empty input is the published SHAKE256 example
		value for FIPS 202 (SHAKE256_Msg0.pdf of the NIST example values at
		https://csrc.nist.gov/projects/cryptographic-standards-and-guidelines/example-values).
		All other outputs were computed with the Keccak team's public domain
		reference implementation (XKCP, Standalone/CompactFIPS202/C/
		Keccak-readable-and-compact.c), which reproduces the published value.
		certutil and the .NET Framework could not be used, because neither
		implements SHA-3 or SHAKE on Windows 10.

		Most inputs are checked with 64 bytes of output, the output size
		that gives the full 256-bit security level. The output-side cases use
		the published 512-byte output of empty input, which spans four output
		blocks.

		The pattern inputs are the bytes 0x00, 0x01, 0x02, ... with byte i
		equal to i modulo 256.

		The procedures assert the order of their calls, so calls in the wrong
		order are not tested here. A debug build would stop at the assertion.
*/

#include "FlUt.h"
#include "../include/FlShake256.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// The output size used for most inputs, the size that gives the full 256-bit security level.
#define FL_SHAKE256_UT_OUTPUT_SIZE 64
// The size of the long reference outputs, 4096 bits.
#define FL_SHAKE256_UT_LONG_OUTPUT_SIZE 512
#define FL_SHAKE256_UT_64_KIB_SIZE 65536
#define FL_SHAKE256_UT_MILLION_A_SIZE 1000000
#define FL_SHAKE256_UT_MILLION_A_CHUNK_BUFFER_SIZE 1000
// The 1600-bit message of the NIST FIPS 202 example values is 200 bytes of 0xA3.
#define FL_SHAKE256_UT_1600_BIT_MESSAGE_SIZE 200
#define FL_SHAKE256_UT_1600_BIT_MESSAGE_BYTE 0xA3
// Size of the multi-block pattern used by the streaming and alignment tests. It spans more than
// three blocks and is not smaller than the longest pattern in FlShake256UtPatternVectors.
#define FL_SHAKE256_UT_MULTI_BLOCK_PATTERN_SIZE 420
// The number of output bytes that every three-way split of the output is tested on. It spans two block boundaries.
#define FL_SHAKE256_UT_THREE_WAY_SPLIT_OUTPUT_SIZE 300
// A read size that ends in the middle of the first output block.
#define FL_SHAKE256_UT_PARTIAL_READ_SIZE 100
// The largest output size of the write bounds test.
#define FL_SHAKE256_UT_WRITE_BOUNDS_MAX_OUTPUT_SIZE 300
// The largest input misalignment tested, in bytes.
#define FL_SHAKE256_UT_MAX_MISALIGNMENT 15
// Number of guard bytes on each side of the output buffer, and their value.
#define FL_SHAKE256_UT_GUARD_SIZE 16
#define FL_SHAKE256_UT_GUARD_BYTE 0xA5
// Value used to fill a context before initialization.
#define FL_SHAKE256_UT_GARBAGE_BYTE 0xCC

// ---------------------------------------------------------------------------
// Expected SHAKE256 outputs for known inputs.
// ---------------------------------------------------------------------------

// SHAKE256("", 4096 bits)  (published vector)
static const uint8_t FL_SHAKE256_UT_EXPECTED_EMPTY_LONG[FL_SHAKE256_UT_LONG_OUTPUT_SIZE] =
{
	0x46, 0xB9, 0xDD, 0x2B, 0x0B, 0xA8, 0x8D, 0x13,
	0x23, 0x3B, 0x3F, 0xEB, 0x74, 0x3E, 0xEB, 0x24,
	0x3F, 0xCD, 0x52, 0xEA, 0x62, 0xB8, 0x1B, 0x82,
	0xB5, 0x0C, 0x27, 0x64, 0x6E, 0xD5, 0x76, 0x2F,
	0xD7, 0x5D, 0xC4, 0xDD, 0xD8, 0xC0, 0xF2, 0x00,
	0xCB, 0x05, 0x01, 0x9D, 0x67, 0xB5, 0x92, 0xF6,
	0xFC, 0x82, 0x1C, 0x49, 0x47, 0x9A, 0xB4, 0x86,
	0x40, 0x29, 0x2E, 0xAC, 0xB3, 0xB7, 0xC4, 0xBE,
	0x14, 0x1E, 0x96, 0x61, 0x6F, 0xB1, 0x39, 0x57,
	0x69, 0x2C, 0xC7, 0xED, 0xD0, 0xB4, 0x5A, 0xE3,
	0xDC, 0x07, 0x22, 0x3C, 0x8E, 0x92, 0x93, 0x7B,
	0xEF, 0x84, 0xBC, 0x0E, 0xAB, 0x86, 0x28, 0x53,
	0x34, 0x9E, 0xC7, 0x55, 0x46, 0xF5, 0x8F, 0xB7,
	0xC2, 0x77, 0x5C, 0x38, 0x46, 0x2C, 0x50, 0x10,
	0xD8, 0x46, 0xC1, 0x85, 0xC1, 0x51, 0x11, 0xE5,
	0x95, 0x52, 0x2A, 0x6B, 0xCD, 0x16, 0xCF, 0x86,
	0xF3, 0xD1, 0x22, 0x10, 0x9E, 0x3B, 0x1F, 0xDD,
	0x94, 0x3B, 0x6A, 0xEC, 0x46, 0x8A, 0x2D, 0x62,
	0x1A, 0x7C, 0x06, 0xC6, 0xA9, 0x57, 0xC6, 0x2B,
	0x54, 0xDA, 0xFC, 0x3B, 0xE8, 0x75, 0x67, 0xD6,
	0x77, 0x23, 0x13, 0x95, 0xF6, 0x14, 0x72, 0x93,
	0xB6, 0x8C, 0xEA, 0xB7, 0xA9, 0xE0, 0xC5, 0x8D,
	0x86, 0x4E, 0x8E, 0xFD, 0xE4, 0xE1, 0xB9, 0xA4,
	0x6C, 0xBE, 0x85, 0x47, 0x13, 0x67, 0x2F, 0x5C,
	0xAA, 0xAE, 0x31, 0x4E, 0xD9, 0x08, 0x3D, 0xAB,
	0x4B, 0x09, 0x9F, 0x8E, 0x30, 0x0F, 0x01, 0xB8,
	0x65, 0x0F, 0x1F, 0x4B, 0x1D, 0x8F, 0xCF, 0x3F,
	0x3C, 0xB5, 0x3F, 0xB8, 0xE9, 0xEB, 0x2E, 0xA2,
	0x03, 0xBD, 0xC9, 0x70, 0xF5, 0x0A, 0xE5, 0x54,
	0x28, 0xA9, 0x1F, 0x7F, 0x53, 0xAC, 0x26, 0x6B,
	0x28, 0x41, 0x9C, 0x37, 0x78, 0xA1, 0x5F, 0xD2,
	0x48, 0xD3, 0x39, 0xED, 0xE7, 0x85, 0xFB, 0x7F,
	0x5A, 0x1A, 0xAA, 0x96, 0xD3, 0x13, 0xEA, 0xCC,
	0x89, 0x09, 0x36, 0xC1, 0x73, 0xCD, 0xCD, 0x0F,
	0xAB, 0x88, 0x2C, 0x45, 0x75, 0x5F, 0xEB, 0x3A,
	0xED, 0x96, 0xD4, 0x77, 0xFF, 0x96, 0x39, 0x0B,
	0xF9, 0xA6, 0x6D, 0x13, 0x68, 0xB2, 0x08, 0xE2,
	0x1F, 0x7C, 0x10, 0xD0, 0x4A, 0x3D, 0xBD, 0x4E,
	0x36, 0x06, 0x33, 0xE5, 0xDB, 0x4B, 0x60, 0x26,
	0x01, 0xC1, 0x4C, 0xEA, 0x73, 0x7D, 0xB3, 0xDC,
	0xF7, 0x22, 0x63, 0x2C, 0xC7, 0x78, 0x51, 0xCB,
	0xDD, 0xE2, 0xAA, 0xF0, 0xA3, 0x3A, 0x07, 0xB3,
	0x73, 0x44, 0x5D, 0xF4, 0x90, 0xCC, 0x8F, 0xC1,
	0xE4, 0x16, 0x0F, 0xF1, 0x18, 0x37, 0x8F, 0x11,
	0xF0, 0x47, 0x7D, 0xE0, 0x55, 0xA8, 0x1A, 0x9E,
	0xDA, 0x57, 0xA4, 0xA2, 0xCF, 0xB0, 0xC8, 0x39,
	0x29, 0xD3, 0x10, 0x91, 0x2F, 0x72, 0x9E, 0xC6,
	0xCF, 0xA3, 0x6C, 0x6A, 0xC6, 0xA7, 0x58, 0x37,
	0x14, 0x30, 0x45, 0xD7, 0x91, 0xCC, 0x85, 0xEF,
	0xF5, 0xB2, 0x19, 0x32, 0xF2, 0x38, 0x61, 0xBC,
	0xF2, 0x3A, 0x52, 0xB5, 0xDA, 0x67, 0xEA, 0xF7,
	0xBA, 0xAE, 0x0F, 0x5F, 0xB1, 0x36, 0x9D, 0xB7,
	0x8F, 0x3A, 0xC4, 0x5F, 0x8C, 0x4A, 0xC5, 0x67,
	0x1D, 0x85, 0x73, 0x5C, 0xDD, 0xDB, 0x09, 0xD2,
	0xB1, 0xE3, 0x4A, 0x1F, 0xC0, 0x66, 0xFF, 0x4A,
	0x16, 0x2C, 0xB2, 0x63, 0xD6, 0x54, 0x12, 0x74,
	0xAE, 0x2F, 0xCC, 0x86, 0x5F, 0x61, 0x8A, 0xBE,
	0x27, 0xC1, 0x24, 0xCD, 0x8B, 0x07, 0x4C, 0xCD,
	0x51, 0x63, 0x01, 0xB9, 0x18, 0x75, 0x82, 0x4D,
	0x09, 0x95, 0x8F, 0x34, 0x1E, 0xF2, 0x74, 0xBD,
	0xAB, 0x0B, 0xAE, 0x31, 0x63, 0x39, 0x89, 0x43,
	0x04, 0xE3, 0x58, 0x77, 0xB0, 0xC2, 0x8A, 0x9B,
	0x1F, 0xD1, 0x66, 0xC7, 0x96, 0xB9, 0xCC, 0x25,
	0x8A, 0x06, 0x4A, 0x8F, 0x57, 0xE2, 0x7F, 0x2A
};

// The last 64 bytes of SHAKE256("", 64 KiB of output)
static const uint8_t FL_SHAKE256_UT_EXPECTED_EMPTY_64KIB_OUTPUT_TAIL[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0xA3, 0xEE, 0x69, 0x22, 0x4B, 0x16, 0xD7, 0x4B,
	0xF2, 0xC8, 0x18, 0x54, 0x2E, 0x3B, 0xFD, 0x9D,
	0xFA, 0xDF, 0x6D, 0xB8, 0x0B, 0x3B, 0xCE, 0x9E,
	0x0B, 0xBE, 0xD1, 0x9B, 0x69, 0x9A, 0xAE, 0xB6,
	0xB1, 0xDA, 0xC9, 0x5F, 0x6A, 0x18, 0x84, 0xF5,
	0x10, 0x14, 0x3A, 0xBC, 0xA3, 0xDB, 0x2A, 0x8E,
	0x91, 0xA2, 0x5A, 0xB2, 0x1B, 0x8B, 0xFB, 0x78,
	0xAC, 0xC1, 0xAE, 0x13, 0xBE, 0x48, 0x15, 0x68
};

// SHAKE256(200 x 0xA3, 4096 bits), the 1600-bit message of the NIST example values
static const uint8_t FL_SHAKE256_UT_EXPECTED_1600_BIT_LONG[FL_SHAKE256_UT_LONG_OUTPUT_SIZE] =
{
	0xCD, 0x8A, 0x92, 0x0E, 0xD1, 0x41, 0xAA, 0x04,
	0x07, 0xA2, 0x2D, 0x59, 0x28, 0x86, 0x52, 0xE9,
	0xD9, 0xF1, 0xA7, 0xEE, 0x0C, 0x1E, 0x7C, 0x1C,
	0xA6, 0x99, 0x42, 0x4D, 0xA8, 0x4A, 0x90, 0x4D,
	0x2D, 0x70, 0x0C, 0xAA, 0xE7, 0x39, 0x6E, 0xCE,
	0x96, 0x60, 0x44, 0x40, 0x57, 0x7D, 0xA4, 0xF3,
	0xAA, 0x22, 0xAE, 0xB8, 0x85, 0x7F, 0x96, 0x1C,
	0x4C, 0xD8, 0xE0, 0x6F, 0x0A, 0xE6, 0x61, 0x0B,
	0x10, 0x48, 0xA7, 0xF6, 0x4E, 0x10, 0x74, 0xCD,
	0x62, 0x9E, 0x85, 0xAD, 0x75, 0x66, 0x04, 0x8E,
	0xFC, 0x4F, 0xB5, 0x00, 0xB4, 0x86, 0xA3, 0x30,
	0x9A, 0x8F, 0x26, 0x72, 0x4C, 0x0E, 0xD6, 0x28,
	0x00, 0x1A, 0x10, 0x99, 0x42, 0x24, 0x68, 0xDE,
	0x72, 0x6F, 0x10, 0x61, 0xD9, 0x9E, 0xB9, 0xE9,
	0x36, 0x04, 0xD5, 0xAA, 0x74, 0x67, 0xD4, 0xB1,
	0xBD, 0x64, 0x84, 0x58, 0x2A, 0x38, 0x43, 0x17,
	0xD7, 0xF4, 0x7D, 0x75, 0x0B, 0x8F, 0x54, 0x99,
	0x51, 0x2B, 0xB8, 0x5A, 0x22, 0x6C, 0x42, 0x43,
	0x55, 0x6E, 0x69, 0x6F, 0x6B, 0xD0, 0x72, 0xC5,
	0xAA, 0x2D, 0x9B, 0x69, 0x73, 0x02, 0x44, 0xB5,
	0x68, 0x53, 0xD1, 0x69, 0x70, 0xAD, 0x81, 0x7E,
	0x21, 0x3E, 0x47, 0x06, 0x18, 0x17, 0x80, 0x01,
	0xC9, 0xFB, 0x56, 0xC5, 0x4F, 0xEF, 0xA5, 0xFE,
	0xE6, 0x7D, 0x2D, 0xA5, 0x24, 0xBB, 0x3B, 0x0B,
	0x61, 0xEF, 0x0E, 0x91, 0x14, 0xA9, 0x2C, 0xDB,
	0xB6, 0xCC, 0xCB, 0x98, 0x61, 0x5C, 0xFE, 0x76,
	0xE3, 0x51, 0x0D, 0xD8, 0x8D, 0x1C, 0xC2, 0x8F,
	0xF9, 0x92, 0x87, 0x51, 0x2F, 0x24, 0xBF, 0xAF,
	0xA1, 0xA7, 0x68, 0x77, 0xB6, 0xF3, 0x71, 0x98,
	0xE3, 0xA6, 0x41, 0xC6, 0x8A, 0x7C, 0x42, 0xD4,
	0x5F, 0xA7, 0xAC, 0xC1, 0x0D, 0xAE, 0x5F, 0x3C,
	0xEF, 0xB7, 0xB7, 0x35, 0xF1, 0x2D, 0x4E, 0x58,
	0x9F, 0x7A, 0x45, 0x6E, 0x78, 0xC0, 0xF5, 0xE4,
	0xC4, 0x47, 0x1F, 0xFF, 0xA5, 0xE4, 0xFA, 0x05,
	0x14, 0xAE, 0x97, 0x4D, 0x8C, 0x26, 0x48, 0x51,
	0x3B, 0x5D, 0xB4, 0x94, 0xCE, 0xA8, 0x47, 0x15,
	0x6D, 0x27, 0x7A, 0xD0, 0xE1, 0x41, 0xC2, 0x4C,
	0x78, 0x39, 0x06, 0x4C, 0xD0, 0x88, 0x51, 0xBC,
	0x2E, 0x7C, 0xA1, 0x09, 0xFD, 0x4E, 0x25, 0x1C,
	0x35, 0xBB, 0x0A, 0x04, 0xFB, 0x05, 0xB3, 0x64,
	0xFF, 0x8C, 0x4D, 0x8B, 0x59, 0xBC, 0x30, 0x3E,
	0x25, 0x32, 0x8C, 0x09, 0xA8, 0x82, 0xE9, 0x52,
	0x51, 0x8E, 0x1A, 0x8A, 0xE0, 0xFF, 0x26, 0x5D,
	0x61, 0xC4, 0x65, 0x89, 0x69, 0x73, 0xD7, 0x49,
	0x04, 0x99, 0xDC, 0x63, 0x9F, 0xB8, 0x50, 0x2B,
	0x39, 0x45, 0x67, 0x91, 0xB1, 0xB6, 0xEC, 0x5B,
	0xCC, 0x5D, 0x9A, 0xC3, 0x6A, 0x6D, 0xF6, 0x22,
	0xA0, 0x70, 0xD4, 0x3F, 0xED, 0x78, 0x1F, 0x5F,
	0x14, 0x9F, 0x7B, 0x62, 0x67, 0x5E, 0x7D, 0x1A,
	0x4D, 0x6D, 0xEC, 0x48, 0xC1, 0xC7, 0x16, 0x45,
	0x86, 0xEA, 0xE0, 0x6A, 0x51, 0x20, 0x8C, 0x0B,
	0x79, 0x12, 0x44, 0xD3, 0x07, 0x72, 0x65, 0x05,
	0xC3, 0xAD, 0x4B, 0x26, 0xB6, 0x82, 0x23, 0x77,
	0x25, 0x7A, 0xA1, 0x52, 0x03, 0x75, 0x60, 0xA7,
	0x39, 0x71, 0x4A, 0x3C, 0xA7, 0x9B, 0xD6, 0x05,
	0x54, 0x7C, 0x9B, 0x78, 0xDD, 0x1F, 0x59, 0x6F,
	0x2D, 0x4F, 0x17, 0x91, 0xBC, 0x68, 0x9A, 0x0E,
	0x9B, 0x79, 0x9A, 0x37, 0x33, 0x9C, 0x04, 0x27,
	0x57, 0x33, 0x74, 0x01, 0x43, 0xEF, 0x5D, 0x2B,
	0x58, 0xB9, 0x6A, 0x36, 0x3D, 0x4E, 0x08, 0x07,
	0x6A, 0x1A, 0x9D, 0x78, 0x46, 0x43, 0x6E, 0x4D,
	0xCA, 0x57, 0x28, 0xB6, 0xF7, 0x60, 0xEE, 0xF0,
	0xCA, 0x92, 0xBF, 0x0B, 0xE5, 0x61, 0x5E, 0x96,
	0x95, 0x9D, 0x76, 0x71, 0x97, 0xA0, 0xBE, 0xEB
};

// SHAKE256("The quick brown fox jumps over the lazy dog", 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_QUICK_BROWN_FOX[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x2F, 0x67, 0x13, 0x43, 0xD9, 0xB2, 0xE1, 0x60,
	0x4D, 0xC9, 0xDC, 0xF0, 0x75, 0x3E, 0x5F, 0xE1,
	0x5C, 0x7C, 0x64, 0xA0, 0xD2, 0x83, 0xCB, 0xBF,
	0x72, 0x2D, 0x41, 0x1A, 0x0E, 0x36, 0xF6, 0xCA,
	0x1D, 0x01, 0xD1, 0x36, 0x9A, 0x23, 0x53, 0x9C,
	0xD8, 0x0F, 0x7C, 0x05, 0x4B, 0x6E, 0x5D, 0xAF,
	0x9C, 0x96, 0x2C, 0xAD, 0x5B, 0x8E, 0xD5, 0xBD,
	0x11, 0x99, 0x8B, 0x40, 0xD5, 0x73, 0x44, 0x42
};

// SHAKE256("Hello world", 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_HELLO_WORLD[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x20, 0x74, 0x0B, 0x4C, 0x7A, 0x79, 0x97, 0x76,
	0x5E, 0x9C, 0xC2, 0x54, 0xB4, 0x4A, 0x15, 0x89,
	0xE6, 0x08, 0x49, 0xBE, 0x0F, 0xE7, 0x0B, 0x68,
	0xA6, 0xFB, 0x73, 0x24, 0x15, 0xED, 0xAA, 0x13,
	0x3B, 0xB6, 0xEB, 0x78, 0x25, 0xFF, 0xA5, 0x31,
	0xD8, 0x4E, 0xF9, 0x4C, 0x2A, 0x83, 0x09, 0xC2,
	0xA3, 0x42, 0xB0, 0x53, 0x56, 0xF1, 0x10, 0xC2,
	0xD4, 0x6E, 0x90, 0xC9, 0x28, 0xE3, 0xEC, 0xD6
};

// SHAKE256("a", 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_BYTE_A[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x86, 0x7E, 0x2C, 0xB0, 0x4F, 0x5A, 0x04, 0xDC,
	0xBD, 0x59, 0x25, 0x01, 0xA5, 0xE8, 0xFE, 0x9C,
	0xEA, 0xAF, 0xCA, 0x50, 0x25, 0x56, 0x26, 0xCA,
	0x73, 0x6C, 0x13, 0x80, 0x42, 0x53, 0x0B, 0xA4,
	0x36, 0xB7, 0xB1, 0xEC, 0x0E, 0x06, 0xA2, 0x79,
	0xBC, 0x79, 0x07, 0x33, 0xBB, 0x0A, 0xEE, 0x6F,
	0xA8, 0x02, 0x68, 0x3C, 0x7B, 0x35, 0x50, 0x63,
	0xC4, 0x34, 0xE9, 0x11, 0x89, 0xB0, 0xC6, 0x51
};

// SHAKE256("abc", 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_ABC[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x48, 0x33, 0x66, 0x60, 0x13, 0x60, 0xA8, 0x77,
	0x1C, 0x68, 0x63, 0x08, 0x0C, 0xC4, 0x11, 0x4D,
	0x8D, 0xB4, 0x45, 0x30, 0xF8, 0xF1, 0xE1, 0xEE,
	0x4F, 0x94, 0xEA, 0x37, 0xE7, 0x8B, 0x57, 0x39,
	0xD5, 0xA1, 0x5B, 0xEF, 0x18, 0x6A, 0x53, 0x86,
	0xC7, 0x57, 0x44, 0xC0, 0x52, 0x7E, 0x1F, 0xAA,
	0x9F, 0x87, 0x26, 0xE4, 0x62, 0xA1, 0x2A, 0x4F,
	0xEB, 0x06, 0xBD, 0x88, 0x01, 0xE7, 0x51, 0xE4
};

// SHAKE256("123456789", 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_123456789[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x24, 0x34, 0x7B, 0x9C, 0x4B, 0x6D, 0xA2, 0xFC,
	0x9C, 0xDE, 0x08, 0xC8, 0x7F, 0x33, 0xED, 0xD2,
	0xE6, 0x03, 0xC8, 0xDC, 0xD6, 0x84, 0x0E, 0x6B,
	0x39, 0x20, 0xF6, 0x2B, 0x1D, 0xD6, 0x9D, 0x7B,
	0xC4, 0x65, 0x5A, 0x9E, 0x6F, 0x0E, 0xE6, 0x25,
	0x59, 0x40, 0x38, 0x0D, 0xCD, 0x14, 0x88, 0xDB,
	0xCA, 0x3E, 0x79, 0x6A, 0xE5, 0x8A, 0x22, 0x34,
	0xCC, 0x31, 0xCD, 0x61, 0xDF, 0xD1, 0xEB, 0x56
};

// SHAKE256("abcdefghijklmnopqrstuvwxyz", 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_LOWERCASE_ALPHABET[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0xB7, 0xB7, 0x8B, 0x04, 0xA3, 0xDD, 0x30, 0xA2,
	0x65, 0xC8, 0x88, 0x6C, 0x33, 0xFD, 0xA9, 0x47,
	0x99, 0x85, 0x3D, 0xE5, 0xD3, 0xD1, 0x05, 0x41,
	0xFD, 0x4E, 0x9F, 0x46, 0x13, 0x70, 0x1C, 0x61,
	0x07, 0x52, 0x49, 0xBE, 0xD1, 0x6B, 0x07, 0x81,
	0x10, 0x8F, 0xCF, 0xE0, 0x86, 0xDB, 0xF3, 0x8A,
	0x7F, 0xB8, 0x30, 0x08, 0x07, 0xCE, 0xA8, 0x5C,
	0xC6, 0x49, 0x32, 0x8D, 0x07, 0xD4, 0xFF, 0x2B
};

// SHAKE256("Test data of Santtu S. Nyman", 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_SANTTU_TEST_DATA[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0xDD, 0xBE, 0x8A, 0xC4, 0x7B, 0x75, 0xF5, 0xDE,
	0xEA, 0x1D, 0x8A, 0xCE, 0x77, 0x0D, 0x35, 0xEC,
	0xF3, 0xB1, 0xFB, 0xB8, 0x14, 0x28, 0xB1, 0xCE,
	0x88, 0x89, 0x96, 0x3D, 0x0C, 0xB9, 0xD6, 0xF5,
	0x51, 0xA1, 0xC7, 0x63, 0x17, 0xF6, 0xBE, 0x97,
	0x8C, 0xA8, 0x10, 0xD8, 0xF5, 0xD1, 0xEE, 0x34,
	0x88, 0x00, 0x6E, 0x6A, 0xF0, 0x3A, 0x97, 0xC3,
	0x59, 0xFE, 0x64, 0x89, 0x67, 0xAB, 0x67, 0xFD
};

// SHAKE256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 512 bits)  (448-bit message)
static const uint8_t FL_SHAKE256_UT_EXPECTED_FIPS_448_BIT[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x4D, 0x8C, 0x2D, 0xD2, 0x43, 0x5A, 0x01, 0x28,
	0xEE, 0xFB, 0xB8, 0xC3, 0x6F, 0x6F, 0x87, 0x13,
	0x3A, 0x79, 0x11, 0xE1, 0x8D, 0x97, 0x9E, 0xE1,
	0xAE, 0x6B, 0xE5, 0xD4, 0xFD, 0x2E, 0x33, 0x29,
	0x40, 0xD8, 0x68, 0x8A, 0x4E, 0x6A, 0x59, 0xAA,
	0x80, 0x60, 0xF1, 0xF9, 0xBC, 0x99, 0x6C, 0x05,
	0xAC, 0xA3, 0xC6, 0x96, 0xA8, 0xB6, 0x62, 0x79,
	0xDC, 0x67, 0x2C, 0x74, 0x0B, 0xB2, 0x24, 0xEC
};

// SHAKE256("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu", 512 bits)  (896-bit message)
static const uint8_t FL_SHAKE256_UT_EXPECTED_FIPS_896_BIT[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x98, 0xBE, 0x04, 0x51, 0x6C, 0x04, 0xCC, 0x73,
	0x59, 0x3F, 0xEF, 0x3E, 0xD0, 0x35, 0x2E, 0xA9,
	0xF6, 0x44, 0x39, 0x42, 0xD6, 0x95, 0x0E, 0x29,
	0xA3, 0x72, 0xA6, 0x81, 0xC3, 0xDE, 0xAF, 0x45,
	0x35, 0x42, 0x37, 0x09, 0xB0, 0x28, 0x43, 0x94,
	0x86, 0x84, 0xE0, 0x29, 0x01, 0x0B, 0xAD, 0xCC,
	0x0A, 0xCD, 0x83, 0x03, 0xFC, 0x85, 0xFD, 0xAD,
	0x3E, 0xAB, 0xF4, 0xF7, 0x8C, 0xAE, 0x16, 0x56
};

// SHAKE256(64 KiB of 0x00 bytes, 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_64KIB_ZERO_BYTES[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x2F, 0x67, 0x28, 0x08, 0x42, 0x37, 0x69, 0xC8,
	0xC4, 0xD2, 0x42, 0x20, 0x6D, 0xA3, 0x5B, 0xC5,
	0x37, 0xB1, 0x63, 0x68, 0xE9, 0x41, 0x61, 0x95,
	0x02, 0x2C, 0x2A, 0x93, 0x91, 0xEB, 0x69, 0x9D,
	0x01, 0x4A, 0xCA, 0x1B, 0xE6, 0x2B, 0x33, 0x9D,
	0x38, 0xEC, 0xE0, 0x4A, 0xBA, 0xFD, 0x6F, 0xDC,
	0x0D, 0x40, 0xFE, 0xDE, 0x13, 0x0D, 0xC6, 0xA2,
	0x22, 0xCE, 0xC2, 0x7C, 0x92, 0xA8, 0x12, 0xBF
};

// SHAKE256(64 KiB of 0xFF bytes, 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_64KIB_FF_BYTES[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x3E, 0x15, 0xFB, 0x09, 0x1C, 0x52, 0x3F, 0xB6,
	0x5B, 0xC3, 0x01, 0x47, 0x56, 0x27, 0x4E, 0x08,
	0xBA, 0x8D, 0xE8, 0x53, 0x9F, 0x06, 0x18, 0xA7,
	0x0C, 0x6E, 0x41, 0x7E, 0xA8, 0x38, 0x8C, 0xFC,
	0xC9, 0x0F, 0x2B, 0xC9, 0x94, 0x81, 0x17, 0x4E,
	0x80, 0x49, 0x41, 0xC5, 0x00, 0xC7, 0x8A, 0xC8,
	0xCC, 0x34, 0x52, 0xCF, 0x8D, 0x8E, 0x00, 0xAF,
	0x3E, 0x37, 0x9C, 0x76, 0x9C, 0xE6, 0xF5, 0x25
};

// SHAKE256(1000000 x 'a', 512 bits)
static const uint8_t FL_SHAKE256_UT_EXPECTED_MILLION_A[FL_SHAKE256_UT_OUTPUT_SIZE] =
{
	0x35, 0x78, 0xA7, 0xA4, 0xCA, 0x91, 0x37, 0x56,
	0x9C, 0xDF, 0x76, 0xED, 0x61, 0x7D, 0x31, 0xBB,
	0x99, 0x4F, 0xCA, 0x9C, 0x1B, 0xBF, 0x8B, 0x18,
	0x40, 0x13, 0xDE, 0x82, 0x34, 0xDF, 0xD1, 0x3A,
	0x3F, 0xD1, 0x24, 0xD4, 0xDF, 0x76, 0xC0, 0xA5,
	0x39, 0xEE, 0x7D, 0xD2, 0xF6, 0xE1, 0xEC, 0x34,
	0x61, 0x24, 0xC8, 0x15, 0xD9, 0x41, 0x0E, 0x14,
	0x5E, 0xB5, 0x61, 0xBC, 0xD9, 0x7B, 0x18, 0xAB
};

// A pattern input length and the expected 64-byte output of the pattern of that length.
typedef struct
{
	size_t length;
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
} FlShake256UtPatternVector;

// Pattern lengths around the ends of the first, second and third block. When the last block
// of the input holds 135 bytes, the domain padding byte 0x1F and the final padding byte 0x80
// land in the same byte and give 0x9F. When the input fills its last block exactly, the
// padding takes a whole additional block.
static const FlShake256UtPatternVector FlShake256UtPatternVectors[] =
{
	{
		1,
		{
			0xB8, 0xD0, 0x1D, 0xF8, 0x55, 0xF7, 0x07, 0x58,
			0x82, 0xC6, 0x36, 0xF6, 0xDD, 0xEA, 0xCF, 0x41,
			0xE5, 0xDE, 0x0B, 0xBF, 0x30, 0x04, 0x2E, 0xF0,
			0xA8, 0x6E, 0x36, 0xF4, 0xB8, 0x60, 0x0D, 0x54,
			0x6C, 0x51, 0x65, 0x01, 0xA6, 0xA3, 0xC8, 0x21,
			0x67, 0x8D, 0x3D, 0x99, 0x43, 0xFA, 0x9E, 0x74,
			0xB9, 0xB9, 0x9F, 0xCC, 0xD4, 0x7A, 0xEC, 0xC9,
			0x1D, 0xD1, 0xF4, 0x94, 0x6B, 0x83, 0x55, 0xB3
		}
	},
	{
		134,
		{
			0x39, 0x1D, 0x31, 0xC7, 0x57, 0xBA, 0x04, 0xF9,
			0xBA, 0x9E, 0xB6, 0xB9, 0x29, 0x3E, 0x29, 0x7F,
			0x09, 0xD0, 0x7E, 0x52, 0xB6, 0xB6, 0x6E, 0xB6,
			0xD6, 0xC6, 0x28, 0x37, 0xED, 0x76, 0xE5, 0x5E,
			0x19, 0x78, 0xAA, 0x9A, 0x26, 0xC9, 0xDE, 0xDD,
			0x60, 0xAF, 0xAE, 0x6B, 0xDA, 0xB4, 0x22, 0x2A,
			0x85, 0x82, 0x9A, 0xF4, 0x24, 0x48, 0x27, 0x69,
			0x33, 0x95, 0x7D, 0x50, 0xB9, 0xCB, 0x15, 0xB9
		}
	},
	{
		135,
		{
			0xC4, 0x5D, 0xAE, 0x62, 0x4A, 0xD8, 0xA2, 0xF5,
			0xAA, 0x7B, 0xAC, 0x9D, 0x75, 0x57, 0x73, 0x7F,
			0xD9, 0x1C, 0x96, 0xEE, 0xDB, 0x70, 0xA6, 0xBE,
			0x55, 0x74, 0xD5, 0x7A, 0x84, 0x4E, 0xAD, 0xE0,
			0x7F, 0x40, 0x56, 0xBF, 0x08, 0x1A, 0x10, 0x98,
			0x10, 0x1C, 0xEA, 0x81, 0x32, 0x18, 0x8C, 0x42,
			0x21, 0x36, 0xFE, 0xB4, 0x68, 0x7D, 0x1E, 0x22,
			0x09, 0xF3, 0xFD, 0x28, 0xBE, 0xDF, 0xB8, 0xF4
		}
	},
	{
		136,
		{
			0xB7, 0xFF, 0x40, 0x73, 0xB3, 0xF5, 0xA8, 0xEA,
			0xBD, 0x6E, 0x17, 0x70, 0x5C, 0xA7, 0xF6, 0x76,
			0x1A, 0x31, 0x05, 0x8F, 0x9D, 0xF7, 0x81, 0xA6,
			0xA4, 0x7E, 0x3A, 0x30, 0x63, 0xB9, 0xD6, 0x7A,
			0x75, 0x7E, 0x8D, 0xBF, 0x04, 0x3D, 0xAC, 0x48,
			0xD2, 0x15, 0x4E, 0x46, 0xD5, 0x9C, 0x0B, 0x9E,
			0x8B, 0xC3, 0x6B, 0xA0, 0x35, 0x15, 0x36, 0x91,
			0xFB, 0xE8, 0x3B, 0x9E, 0xFF, 0x5D, 0xAE, 0x4A
		}
	},
	{
		137,
		{
			0x01, 0xD9, 0x09, 0x52, 0xC6, 0x42, 0xA5, 0xEB,
			0x2A, 0x8F, 0xC9, 0xD7, 0x13, 0xF8, 0x43, 0xA4,
			0x5D, 0x7A, 0xC0, 0x51, 0x32, 0xDD, 0xDC, 0xB2,
			0xEF, 0xC9, 0xBE, 0xBC, 0x27, 0xE3, 0x7B, 0xCB,
			0xE4, 0x21, 0x30, 0xC3, 0x6F, 0x35, 0x40, 0x25,
			0x0A, 0xB1, 0x17, 0x96, 0x98, 0x0E, 0x77, 0x36,
			0x83, 0xF2, 0x8D, 0x07, 0xF0, 0xF8, 0x38, 0x60,
			0x6F, 0xB9, 0xC4, 0x5E, 0x45, 0x2B, 0xD3, 0x8F
		}
	},
	{
		270,
		{
			0x02, 0x0F, 0xBB, 0x93, 0xBB, 0xB1, 0xCC, 0x9C,
			0xBA, 0x20, 0x80, 0x53, 0xF4, 0x6B, 0x25, 0xB5,
			0x8D, 0xF5, 0xAE, 0x0A, 0xE5, 0xFD, 0x03, 0x5B,
			0xB6, 0x6E, 0x7F, 0xDC, 0x34, 0xFF, 0xED, 0x30,
			0x8E, 0xC3, 0xDE, 0x3A, 0x69, 0x82, 0x9B, 0x25,
			0x3D, 0x1A, 0x47, 0x1A, 0x15, 0x9D, 0xD1, 0x94,
			0x9D, 0xC7, 0x1D, 0x41, 0x45, 0xB0, 0x53, 0x06,
			0xA9, 0x59, 0x17, 0x3B, 0x60, 0xDE, 0x4D, 0x7B
		}
	},
	{
		271,
		{
			0x62, 0xBF, 0x38, 0x1E, 0x58, 0x68, 0x5C, 0x31,
			0x2A, 0x38, 0x28, 0x6E, 0x23, 0x8B, 0x2C, 0x60,
			0xBC, 0xEE, 0x6F, 0x29, 0x36, 0xA9, 0x79, 0x18,
			0xF1, 0x91, 0x99, 0x9A, 0x91, 0x68, 0x7A, 0x62,
			0x34, 0x8D, 0x3C, 0xF4, 0x67, 0x5B, 0x54, 0x07,
			0x66, 0xF0, 0x76, 0x76, 0x93, 0x13, 0xE8, 0x6E,
			0x54, 0xBA, 0x29, 0x07, 0xAF, 0x52, 0x28, 0x95,
			0x78, 0xCF, 0xDE, 0x8B, 0xA1, 0x1D, 0x87, 0x35
		}
	},
	{
		272,
		{
			0x83, 0x79, 0xA3, 0x6D, 0x10, 0x79, 0x12, 0x91,
			0xFB, 0xC9, 0x46, 0x79, 0x4B, 0xF8, 0x00, 0x95,
			0x19, 0xFD, 0x0B, 0x2F, 0xF6, 0xC0, 0xBD, 0x99,
			0xA2, 0xB0, 0x14, 0xE8, 0x42, 0x2A, 0xBE, 0xF0,
			0x8D, 0xE0, 0xD6, 0x67, 0xDB, 0x69, 0xFA, 0x42,
			0x03, 0xFD, 0x37, 0x23, 0x2C, 0xBB, 0x5C, 0x79,
			0x80, 0xA7, 0x95, 0xEA, 0x67, 0x95, 0x02, 0x55,
			0x51, 0x99, 0x5D, 0x90, 0x4C, 0xB2, 0x4E, 0xAB
		}
	},
	{
		273,
		{
			0xE9, 0x3A, 0x6E, 0x5E, 0x86, 0xF8, 0x3E, 0xC0,
			0x1B, 0x6F, 0x9F, 0xE6, 0xCA, 0xFE, 0x7F, 0x48,
			0xA7, 0xCC, 0xCC, 0x41, 0x35, 0x52, 0x14, 0xC5,
			0xB5, 0xCB, 0x32, 0xD3, 0xC1, 0x30, 0x94, 0x1B,
			0xF1, 0xE4, 0x74, 0x3A, 0xE8, 0x6F, 0x2B, 0x2E,
			0x3E, 0xBD, 0xBF, 0x5F, 0xA9, 0xCA, 0x42, 0xA9,
			0x2B, 0x14, 0x43, 0x52, 0x97, 0x99, 0x90, 0xE2,
			0x1C, 0xE9, 0x9C, 0x5C, 0x4C, 0xF8, 0xBB, 0x1B
		}
	},
	{
		407,
		{
			0x5F, 0x04, 0x6C, 0x6B, 0x2C, 0x87, 0xB3, 0xE4,
			0x79, 0xD1, 0xC7, 0xE5, 0x5D, 0xD9, 0xA6, 0x76,
			0xF5, 0x7F, 0xB2, 0x68, 0xE6, 0x5C, 0x62, 0x05,
			0x2B, 0x56, 0xEE, 0x8F, 0xFE, 0xFA, 0xD4, 0xA9,
			0x90, 0x2B, 0x90, 0x0C, 0x87, 0xC9, 0x80, 0xFD,
			0x16, 0x0E, 0x2F, 0x49, 0x90, 0x5E, 0x37, 0x1A,
			0x73, 0x0C, 0x01, 0x9C, 0xFD, 0x37, 0x9B, 0x00,
			0xCE, 0x4B, 0xBE, 0xBC, 0x09, 0xEF, 0xFA, 0x64
		}
	},
	{
		408,
		{
			0x2D, 0xC5, 0x1E, 0xB8, 0x8C, 0x91, 0x5E, 0x38,
			0xC5, 0x8F, 0x2C, 0x78, 0x07, 0x8E, 0x78, 0x4C,
			0x71, 0xAB, 0x89, 0x48, 0xAB, 0xF2, 0xE0, 0x07,
			0x04, 0x63, 0x9B, 0x3E, 0xCB, 0x83, 0x36, 0x4D,
			0x99, 0xEB, 0x15, 0xC5, 0xE6, 0xB4, 0xBF, 0x2D,
			0x9D, 0x9C, 0xD3, 0x0F, 0x45, 0xBE, 0xEE, 0x4B,
			0x6E, 0x53, 0xAA, 0x8F, 0x95, 0x53, 0x66, 0xE6,
			0x1D, 0x94, 0x94, 0xA2, 0x6C, 0xB9, 0x2D, 0x18
		}
	},
	{
		409,
		{
			0x00, 0xCE, 0x41, 0xE9, 0xB0, 0xFE, 0x3D, 0xD9,
			0xDB, 0x12, 0x92, 0x7C, 0x5C, 0xC2, 0xF5, 0x1B,
			0xD6, 0x22, 0x05, 0x07, 0x8E, 0x30, 0xE7, 0x0E,
			0x4B, 0xC2, 0x02, 0x6A, 0x7C, 0xB5, 0x66, 0xF4,
			0x94, 0x58, 0x2D, 0x7C, 0x78, 0xAE, 0xBD, 0xBB,
			0xA1, 0x53, 0xD7, 0xCB, 0x05, 0x7A, 0xC4, 0x3B,
			0x81, 0x4C, 0x7D, 0xAD, 0xDE, 0xFF, 0xE5, 0xAC,
			0x60, 0xF5, 0x9E, 0x34, 0xE9, 0xA6, 0x53, 0x6A
		}
	}
};

#define FL_SHAKE256_UT_PATTERN_VECTOR_COUNT (sizeof(FlShake256UtPatternVectors) / sizeof(FlShake256UtPatternVectors[0]))
// The last vector of the table is the longest one. It spans four blocks, the last of which holds only one input byte.
#define FL_SHAKE256_UT_LONGEST_PATTERN_VECTOR_INDEX (FL_SHAKE256_UT_PATTERN_VECTOR_COUNT - 1)

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

// Computes SHAKE256 of a buffer given in a single call, and reads outputSize bytes of output in a single call.
static void FlShake256UtCompute(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const void* data, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) uint8_t* output)
{
	FlShake256Context context;
	FlShake256CreateHash(&context);
	FlShake256HashData(&context, dataSize, data);
	FlShake256FinishInput(&context);
	FlShake256ReadOutput(&context, outputSize, output);
}

// Computes SHAKE256 of a buffer given in chunks of chunkSize bytes, with a shorter last chunk, and reads outputSize bytes of output in a single call.
static void FlShake256UtComputeInChunks(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t chunkSize, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) uint8_t* output)
{
	FlShake256Context context;
	FlShake256CreateHash(&context);
	for (size_t offset = 0; offset < dataSize; offset += chunkSize)
	{
		size_t remainingSize = dataSize - offset;
		FlShake256HashData(&context, remainingSize < chunkSize ? remainingSize : chunkSize, data + offset);
	}
	FlShake256FinishInput(&context);
	FlShake256ReadOutput(&context, outputSize, output);
}

// Reads outputSize bytes of output from a finished context in reads of readSize bytes, with a shorter last read.
static void FlShake256UtReadInChunks(_Inout_ FlShake256Context* context, _In_ size_t readSize, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) uint8_t* output)
{
	for (size_t offset = 0; offset < outputSize; offset += readSize)
	{
		size_t remainingSize = outputSize - offset;
		FlShake256ReadOutput(context, remainingSize < readSize ? remainingSize : readSize, output + offset);
	}
}

// Reads outputSize bytes of the output of empty input in reads of readSize bytes, with a shorter last read.
static void FlShake256UtComputeEmptyInReads(_In_ size_t readSize, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) uint8_t* output)
{
	FlShake256Context context;
	FlShake256CreateHash(&context);
	FlShake256FinishInput(&context);
	FlShake256UtReadInChunks(&context, readSize, outputSize, output);
}

// Fills a buffer with the pattern in which byte i is i modulo 256.
static void FlShake256UtFillPattern(_In_ size_t size, _Out_writes_bytes_all_(size) uint8_t* buffer)
{
	for (size_t i = 0; i < size; i++)
	{
		buffer[i] = (uint8_t)(i & 0xFF);
	}
}

// ---------------------------------------------------------------------------
// Test cases for the input
// ---------------------------------------------------------------------------

// SHAKE256 of empty input must equal the first 64 bytes of the published reference value.
static void FlShake256UtEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(0, emptyData, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtEmptyInput");

	// Finishing the input directly after initialization also gives the output of empty input.
	FlShake256Context context;
	FlShake256CreateHash(&context);
	FlShake256FinishInput(&context);
	FlShake256ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtEmptyInput_NoHashDataCall");
}

// SHAKE256("The quick brown fox jumps over the lazy dog").
static void FlShake256UtQuickBrownFox(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtQuickBrownFox");
}

// SHAKE256("Hello world").
static void FlShake256UtHelloWorld(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Hello world";
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_HELLO_WORLD, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtHelloWorld");
}

// SHAKE256("a").
static void FlShake256UtSingleByteA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = { 'a' };
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data), data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_BYTE_A, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtSingleByteA");
}

// SHAKE256("abc").
static void FlShake256UtStringAbc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_ABC, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtStringAbc");
}

// SHAKE256("123456789").
static void FlShake256UtDigitString(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "123456789";
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_123456789, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtDigitString");
}

// SHAKE256("abcdefghijklmnopqrstuvwxyz").
static void FlShake256UtLowercaseAlphabet(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghijklmnopqrstuvwxyz";
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_LOWERCASE_ALPHABET, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtLowercaseAlphabet");
}

// SHAKE256("Test data of Santtu S. Nyman").
static void FlShake256UtSanttuTestData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "Test data of Santtu S. Nyman";
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_SANTTU_TEST_DATA, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtSanttuTestData");
}

// SHAKE256(64 KiB of 0x00 bytes), fed one byte at a time.
static void FlShake256Ut64KiBZeroBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t zeroByte = 0x00;
	FlShake256Context context;
	FlShake256CreateHash(&context);
	for (size_t i = 0; i < FL_SHAKE256_UT_64_KIB_SIZE; i++)
	{
		FlShake256HashData(&context, 1, &zeroByte);
	}
	FlShake256FinishInput(&context);
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256Ut64KiBZeroBytes");
}

// SHAKE256(64 KiB of 0xFF bytes), fed one byte at a time.
static void FlShake256Ut64KiBFfBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t ffByte = 0xFF;
	FlShake256Context context;
	FlShake256CreateHash(&context);
	for (size_t i = 0; i < FL_SHAKE256_UT_64_KIB_SIZE; i++)
	{
		FlShake256HashData(&context, 1, &ffByte);
	}
	FlShake256FinishInput(&context);
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_64KIB_FF_BYTES, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256Ut64KiBFfBytes");
}

// Feeding data in multiple chunks must produce the same output as a single call.
static void FlShake256UtStreamingEquality(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t wholeOutput[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(wholeOutput), wholeOutput);
	FL_UT_CHECK(memcmp(wholeOutput, FL_SHAKE256_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtStreamingEquality_Whole");

	// Split 1 + remainder.
	{
		FlShake256Context context;
		FlShake256CreateHash(&context);
		FlShake256HashData(&context, 1, data);
		FlShake256HashData(&context, sizeof(data) - 2, data + 1);
		FlShake256FinishInput(&context);
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, wholeOutput, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtStreamingEquality_1_rest");
	}

	// Split at midpoint.
	{
		size_t midpoint = (sizeof(data) - 1) / 2;
		FlShake256Context context;
		FlShake256CreateHash(&context);
		FlShake256HashData(&context, midpoint, data);
		FlShake256HashData(&context, sizeof(data) - 1 - midpoint, data + midpoint);
		FlShake256FinishInput(&context);
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, wholeOutput, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtStreamingEquality_mid");
	}

	// One byte at a time.
	{
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256UtComputeInChunks(sizeof(data) - 1, data, 1, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, wholeOutput, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtStreamingEquality_1x43");
	}

	// Split at every possible position within a short input.
	{
		static const uint8_t shortData[] = "abcd";
		uint8_t expectedShort[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256UtCompute(sizeof(shortData) - 1, shortData, sizeof(expectedShort), expectedShort);
		int allSplitsMatch = 1;
		for (size_t n = sizeof(shortData) - 1, splitAt = 1; splitAt < n; splitAt++)
		{
			FlShake256Context context;
			FlShake256CreateHash(&context);
			FlShake256HashData(&context, splitAt, shortData);
			FlShake256HashData(&context, n - splitAt, shortData + splitAt);
			FlShake256FinishInput(&context);
			uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
			FlShake256ReadOutput(&context, sizeof(output), output);
			if (memcmp(output, expectedShort, FL_SHAKE256_UT_OUTPUT_SIZE) != 0)
			{
				allSplitsMatch = 0;
				break;
			}
		}
		FL_UT_CHECK(allSplitsMatch, "FlShake256UtStreamingEquality_AllSplits");
	}
}

// Passing a zero-length chunk must not alter the output.
static void FlShake256UtZeroLengthChunkNoEffect(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abc";

	// Zero-length call before actual data.
	{
		FlShake256Context context;
		FlShake256CreateHash(&context);
		FlShake256HashData(&context, 0, data);
		FlShake256HashData(&context, sizeof(data) - 1, data);
		FlShake256FinishInput(&context);
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_ABC, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtZeroLengthChunkNoEffect_Before");
	}

	// Zero-length call after actual data.
	{
		FlShake256Context context;
		FlShake256CreateHash(&context);
		FlShake256HashData(&context, sizeof(data) - 1, data);
		FlShake256HashData(&context, 0, data);
		FlShake256FinishInput(&context);
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_ABC, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtZeroLengthChunkNoEffect_After");
	}

	// Zero-length call in the middle of actual data.
	{
		FlShake256Context context;
		FlShake256CreateHash(&context);
		FlShake256HashData(&context, 1, data);
		FlShake256HashData(&context, 0, data);
		FlShake256HashData(&context, sizeof(data) - 2, data + 1);
		FlShake256FinishInput(&context);
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_ABC, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtZeroLengthChunkNoEffect_Middle");
	}

	// Zero-length call exactly at a block boundary, where no partial block is pending but blocks have been processed.
	{
		uint8_t pattern[FL_SHAKE256_UT_MULTI_BLOCK_PATTERN_SIZE];
		FlShake256UtFillPattern(sizeof(pattern), pattern);
		const FlShake256UtPatternVector* vector = &FlShake256UtPatternVectors[FL_SHAKE256_UT_LONGEST_PATTERN_VECTOR_INDEX];
		FlShake256Context context;
		FlShake256CreateHash(&context);
		FlShake256HashData(&context, FL_SHAKE256_BLOCK_SIZE, pattern);
		FlShake256HashData(&context, 0, pattern + FL_SHAKE256_BLOCK_SIZE);
		FlShake256HashData(&context, vector->length - FL_SHAKE256_BLOCK_SIZE, pattern + FL_SHAKE256_BLOCK_SIZE);
		FlShake256FinishInput(&context);
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256ReadOutput(&context, sizeof(output), output);
		FL_UT_CHECK(memcmp(output, vector->output, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtZeroLengthChunkNoEffect_BlockBoundary");
	}
}

// Same input must always produce the same output (no hidden mutable state).
static void FlShake256UtDeterminism(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";
	uint8_t firstOutput[FL_SHAKE256_UT_OUTPUT_SIZE];
	uint8_t secondOutput[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(firstOutput), firstOutput);
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(secondOutput), secondOutput);
	FL_UT_CHECK(memcmp(firstOutput, secondOutput, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtDeterminism");
}

// Two known-distinct inputs must produce different outputs.
static void FlShake256UtDifferentInputsDifferentOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = { 'a' };
	static const uint8_t dataB[] = { 'b' };
	uint8_t outputA[FL_SHAKE256_UT_OUTPUT_SIZE];
	uint8_t outputB[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(dataA), dataA, sizeof(outputA), outputA);
	FlShake256UtCompute(sizeof(dataB), dataB, sizeof(outputB), outputB);
	FL_UT_CHECK(memcmp(outputA, outputB, FL_SHAKE256_UT_OUTPUT_SIZE) != 0, "FlShake256UtDifferentInputsDifferentOutput_1byte");

	static const uint8_t dataC[] = "abc";
	static const uint8_t dataD[] = "cba";
	uint8_t outputC[FL_SHAKE256_UT_OUTPUT_SIZE];
	uint8_t outputD[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(dataC) - 1, dataC, sizeof(outputC), outputC);
	FlShake256UtCompute(sizeof(dataD) - 1, dataD, sizeof(outputD), outputD);
	FL_UT_CHECK(memcmp(outputC, outputD, FL_SHAKE256_UT_OUTPUT_SIZE) != 0, "FlShake256UtDifferentInputsDifferentOutput_Reversed");

	// Inputs that differ only in length, where the extra bytes are zeros. SHAKE256 does not encode the
	// length, so this relies on the padding marking where the input ends.
	static const uint8_t zeroBytes[2] = { 0x00, 0x00 };
	uint8_t outputOneZero[FL_SHAKE256_UT_OUTPUT_SIZE];
	uint8_t outputTwoZeros[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(1, zeroBytes, sizeof(outputOneZero), outputOneZero);
	FlShake256UtCompute(2, zeroBytes, sizeof(outputTwoZeros), outputTwoZeros);
	FL_UT_CHECK(memcmp(outputOneZero, outputTwoZeros, FL_SHAKE256_UT_OUTPUT_SIZE) != 0, "FlShake256UtDifferentInputsDifferentOutput_LengthOnly");
}

// Two interleaved SHAKE256 calculations must not interfere with each other, both while hashing and while reading.
static void FlShake256UtContextIsolation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataA[] = "abc";
	static const uint8_t dataB[] = "123";
	uint8_t expectedA[FL_SHAKE256_UT_OUTPUT_SIZE];
	uint8_t expectedB[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(dataA) - 1, dataA, sizeof(expectedA), expectedA);
	FlShake256UtCompute(sizeof(dataB) - 1, dataB, sizeof(expectedB), expectedB);

	// Interleave byte-by-byte input to both contexts.
	FlShake256Context contextA;
	FlShake256Context contextB;
	FlShake256CreateHash(&contextA);
	FlShake256CreateHash(&contextB);
	for (size_t n = sizeof(dataA) - 1, i = 0; i < n; i++)
	{
		FlShake256HashData(&contextA, 1, dataA + i);
		FlShake256HashData(&contextB, 1, dataB + i);
	}
	FlShake256FinishInput(&contextA);
	FlShake256FinishInput(&contextB);

	// Interleave byte-by-byte reads from both contexts. The buffers are filled first, so that a byte the
	// reads fail to write can not match by leftover stack contents.
	uint8_t outputA[FL_SHAKE256_UT_OUTPUT_SIZE];
	uint8_t outputB[FL_SHAKE256_UT_OUTPUT_SIZE];
	memset(outputA, FL_SHAKE256_UT_GUARD_BYTE, sizeof(outputA));
	memset(outputB, FL_SHAKE256_UT_GUARD_BYTE, sizeof(outputB));
	for (size_t i = 0; i < FL_SHAKE256_UT_OUTPUT_SIZE; i++)
	{
		FlShake256ReadOutput(&contextA, 1, outputA + i);
		FlShake256ReadOutput(&contextB, 1, outputB + i);
	}
	FL_UT_CHECK(memcmp(outputA, expectedA, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtContextIsolation_A");
	FL_UT_CHECK(memcmp(outputB, expectedB, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtContextIsolation_B");
	FL_UT_CHECK(memcmp(outputA, FL_SHAKE256_UT_EXPECTED_ABC, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtContextIsolation_A_Reference");
}

// The 896-bit (112-byte) message. It fits in one 136-byte block together with its padding.
static void FlShake256UtFips896BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu";
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_FIPS_896_BIT, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtFips896BitMessage");
	FlShake256UtComputeInChunks(sizeof(data) - 1, data, 1, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_FIPS_896_BIT, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtFips896BitMessage_ByteByByte");
}

// The 448-bit (56-byte) message.
static void FlShake256UtFips448BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t data[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_FIPS_448_BIT, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtFips448BitMessage");
}

// One million 'a' characters, fed in chunks of uneven sizes so that the partial block and
// full block paths of FlShake256HashData alternate.
static void FlShake256UtMillionA(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t chunkSizes[] = { 1, 135, 136, 137, 1000, 333, 271, 272, 7 };
	uint8_t chunkBuffer[FL_SHAKE256_UT_MILLION_A_CHUNK_BUFFER_SIZE];
	memset(chunkBuffer, 'a', sizeof(chunkBuffer));

	FlShake256Context context;
	FlShake256CreateHash(&context);
	size_t hashedSize = 0;
	size_t chunkSizeIndex = 0;
	while (hashedSize < FL_SHAKE256_UT_MILLION_A_SIZE)
	{
		size_t chunkSize = chunkSizes[chunkSizeIndex];
		chunkSizeIndex = (chunkSizeIndex + 1) % (sizeof(chunkSizes) / sizeof(chunkSizes[0]));
		if (chunkSize > sizeof(chunkBuffer))
		{
			chunkSize = sizeof(chunkBuffer);
		}
		if (chunkSize > FL_SHAKE256_UT_MILLION_A_SIZE - hashedSize)
		{
			chunkSize = FL_SHAKE256_UT_MILLION_A_SIZE - hashedSize;
		}
		FlShake256HashData(&context, chunkSize, chunkBuffer);
		hashedSize += chunkSize;
	}
	FlShake256FinishInput(&context);
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_MILLION_A, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtMillionA");
}

// Pattern inputs whose lengths are around the block boundaries, hashed in one call and one byte at a time.
static void FlShake256UtPaddingBoundaries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHAKE256_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlShake256UtFillPattern(sizeof(pattern), pattern);
	for (size_t i = 0; i < FL_SHAKE256_UT_PATTERN_VECTOR_COUNT; i++)
	{
		const FlShake256UtPatternVector* vector = &FlShake256UtPatternVectors[i];
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256UtCompute(vector->length, pattern, sizeof(output), output);
		if (memcmp(output, vector->output, FL_SHAKE256_UT_OUTPUT_SIZE) != 0)
		{
			printf("  pattern length %zu (single call)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(output, vector->output, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtPaddingBoundaries_SingleCall");
		FlShake256UtComputeInChunks(vector->length, pattern, 1, sizeof(output), output);
		if (memcmp(output, vector->output, FL_SHAKE256_UT_OUTPUT_SIZE) != 0)
		{
			printf("  pattern length %zu (byte by byte)\n", vector->length);
		}
		FL_UT_CHECK(memcmp(output, vector->output, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtPaddingBoundaries_ByteByByte");
	}
}

// A multi-block input split in every possible way into two and three chunks, and in fixed
// chunk sizes, must give the same output as a single call.
static void FlShake256UtStreamingAllSplitsMultiBlock(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t pattern[FL_SHAKE256_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlShake256UtFillPattern(sizeof(pattern), pattern);
	uint8_t wholeOutput[FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(pattern), pattern, sizeof(wholeOutput), wholeOutput);

	// Every two-way split, including the empty first and last chunks.
	int allTwoWaySplitsMatch = 1;
	for (size_t splitAt = 0; splitAt <= sizeof(pattern); splitAt++)
	{
		FlShake256Context context;
		FlShake256CreateHash(&context);
		FlShake256HashData(&context, splitAt, pattern);
		FlShake256HashData(&context, sizeof(pattern) - splitAt, pattern + splitAt);
		FlShake256FinishInput(&context);
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256ReadOutput(&context, sizeof(output), output);
		if (memcmp(output, wholeOutput, FL_SHAKE256_UT_OUTPUT_SIZE) != 0)
		{
			allTwoWaySplitsMatch = 0;
			break;
		}
	}
	FL_UT_CHECK(allTwoWaySplitsMatch, "FlShake256UtStreamingAllSplitsMultiBlock_TwoWay");

	// Every three-way split.
	int allThreeWaySplitsMatch = 1;
	for (size_t firstSplit = 0; firstSplit <= sizeof(pattern) && allThreeWaySplitsMatch; firstSplit++)
	{
		for (size_t secondSplit = firstSplit; secondSplit <= sizeof(pattern); secondSplit++)
		{
			FlShake256Context context;
			FlShake256CreateHash(&context);
			FlShake256HashData(&context, firstSplit, pattern);
			FlShake256HashData(&context, secondSplit - firstSplit, pattern + firstSplit);
			FlShake256HashData(&context, sizeof(pattern) - secondSplit, pattern + secondSplit);
			FlShake256FinishInput(&context);
			uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
			FlShake256ReadOutput(&context, sizeof(output), output);
			if (memcmp(output, wholeOutput, FL_SHAKE256_UT_OUTPUT_SIZE) != 0)
			{
				allThreeWaySplitsMatch = 0;
				break;
			}
		}
	}
	FL_UT_CHECK(allThreeWaySplitsMatch, "FlShake256UtStreamingAllSplitsMultiBlock_ThreeWay");

	// Fixed chunk sizes around the block size and the lane size.
	static const size_t chunkSizes[] = { 1, 7, 8, 135, 136, 137, 271 };
	int allChunkSizesMatch = 1;
	for (size_t n = sizeof(chunkSizes) / sizeof(chunkSizes[0]), i = 0; i < n; i++)
	{
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256UtComputeInChunks(sizeof(pattern), pattern, chunkSizes[i], sizeof(output), output);
		if (memcmp(output, wholeOutput, FL_SHAKE256_UT_OUTPUT_SIZE) != 0)
		{
			printf("  chunk size %zu\n", chunkSizes[i]);
			allChunkSizesMatch = 0;
		}
	}
	FL_UT_CHECK(allChunkSizesMatch, "FlShake256UtStreamingAllSplitsMultiBlock_ChunkSizes");
}

// Input that is not aligned must give the same output as aligned input. The longest pattern
// vector spans several blocks, so full blocks are read from the unaligned caller buffer.
static void FlShake256UtUnalignedInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const FlShake256UtPatternVector* vector = &FlShake256UtPatternVectors[FL_SHAKE256_UT_LONGEST_PATTERN_VECTOR_INDEX];
	// A uint64_t array makes the start of the buffer 8-byte aligned, so offset 0 is aligned and offsets 1 to 7 are not.
	uint64_t alignedStorage[(FL_SHAKE256_UT_MULTI_BLOCK_PATTERN_SIZE + FL_SHAKE256_UT_MAX_MISALIGNMENT + sizeof(uint64_t) - 1) / sizeof(uint64_t)];
	uint8_t* buffer = (uint8_t*)alignedStorage;
	int allOffsetsMatch = 1;
	for (size_t offset = 0; offset <= FL_SHAKE256_UT_MAX_MISALIGNMENT; offset++)
	{
		memset(alignedStorage, 0, sizeof(alignedStorage));
		FlShake256UtFillPattern(vector->length, buffer + offset);
		uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];
		FlShake256UtCompute(vector->length, buffer + offset, sizeof(output), output);
		if (memcmp(output, vector->output, FL_SHAKE256_UT_OUTPUT_SIZE) != 0)
		{
			printf("  input offset %zu\n", offset);
			allOffsetsMatch = 0;
		}
	}
	FL_UT_CHECK(allOffsetsMatch, "FlShake256UtUnalignedInput");
}

// 64 KiB inputs passed in a single call, which absorbs full blocks directly from the caller's buffer.
static void FlShake256UtLargeSingleCall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t* buffer = (uint8_t*)malloc(FL_SHAKE256_UT_64_KIB_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlShake256UtLargeSingleCall_Allocation");
	if (buffer == NULL)
	{
		return;
	}
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];

	memset(buffer, 0x00, FL_SHAKE256_UT_64_KIB_SIZE);
	FlShake256UtCompute(FL_SHAKE256_UT_64_KIB_SIZE, buffer, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_64KIB_ZERO_BYTES, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtLargeSingleCall_ZeroBytes");

	memset(buffer, 0xFF, FL_SHAKE256_UT_64_KIB_SIZE);
	FlShake256UtCompute(FL_SHAKE256_UT_64_KIB_SIZE, buffer, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_64KIB_FF_BYTES, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtLargeSingleCall_FfBytes");

	free(buffer);
}

// ---------------------------------------------------------------------------
// Test cases for the output
// ---------------------------------------------------------------------------

// The published 4096-bit output of empty input, read in a single call and one byte at a time.
// It spans four output blocks, so the state is permuted between them.
static void FlShake256UtEmptyInputLongOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	uint8_t output[FL_SHAKE256_UT_LONG_OUTPUT_SIZE];
	FlShake256UtCompute(0, emptyData, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, FL_SHAKE256_UT_LONG_OUTPUT_SIZE) == 0, "FlShake256UtEmptyInputLongOutput_SingleRead");
	FlShake256UtComputeEmptyInReads(1, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, FL_SHAKE256_UT_LONG_OUTPUT_SIZE) == 0, "FlShake256UtEmptyInputLongOutput_ByteByByte");
}

// The 1600-bit message of the NIST example values (200 bytes of 0xA3) with 4096 bits of output.
// The input spans two blocks and the output four. Hashed and read in single calls, and one byte at a time.
static void FlShake256Ut1600BitMessage(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t message[FL_SHAKE256_UT_1600_BIT_MESSAGE_SIZE];
	memset(message, FL_SHAKE256_UT_1600_BIT_MESSAGE_BYTE, sizeof(message));
	uint8_t output[FL_SHAKE256_UT_LONG_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(message), message, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_1600_BIT_LONG, FL_SHAKE256_UT_LONG_OUTPUT_SIZE) == 0, "FlShake256Ut1600BitMessage_SingleCalls");

	FlShake256Context context;
	FlShake256CreateHash(&context);
	for (size_t i = 0; i < sizeof(message); i++)
	{
		FlShake256HashData(&context, 1, message + i);
	}
	FlShake256FinishInput(&context);
	FlShake256UtReadInChunks(&context, 1, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_1600_BIT_LONG, FL_SHAKE256_UT_LONG_OUTPUT_SIZE) == 0, "FlShake256Ut1600BitMessage_ByteByByte");
}

// For the same input, a shorter output must be a prefix of a longer output. The output sizes are
// around the ends of the output blocks.
static void FlShake256UtOutputLengthPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t emptyData[1] = { 0 };
	static const size_t outputSizes[] = { 1, 8, 32, 64, 135, 136, 137, 271, 272, 273, 407, 408, 409, 511, 512 };
	int allPrefixesMatch = 1;
	for (size_t n = sizeof(outputSizes) / sizeof(outputSizes[0]), i = 0; i < n; i++)
	{
		uint8_t output[FL_SHAKE256_UT_LONG_OUTPUT_SIZE];
		FlShake256UtCompute(0, emptyData, outputSizes[i], output);
		if (memcmp(output, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, outputSizes[i]) != 0)
		{
			printf("  output size %zu\n", outputSizes[i]);
			allPrefixesMatch = 0;
		}
	}
	FL_UT_CHECK(allPrefixesMatch, "FlShake256UtOutputLengthPrefix_EmptyInput");

	// Also for non-empty input, where the longer output continues past the first block.
	static const uint8_t data[] = "abc";
	uint8_t longOutput[FL_SHAKE256_UT_LONG_OUTPUT_SIZE];
	FlShake256UtCompute(sizeof(data) - 1, data, sizeof(longOutput), longOutput);
	FL_UT_CHECK(memcmp(longOutput, FL_SHAKE256_UT_EXPECTED_ABC, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtOutputLengthPrefix_Abc");
}

// The output read in any split must be the same as the output read in a single call.
static void FlShake256UtOutputStreamingSplits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t output[FL_SHAKE256_UT_LONG_OUTPUT_SIZE];

	// Every two-way split, including empty first and last reads.
	int allTwoWaySplitsMatch = 1;
	for (size_t splitAt = 0; splitAt <= sizeof(output); splitAt++)
	{
		FlShake256Context context;
		FlShake256CreateHash(&context);
		FlShake256FinishInput(&context);
		FlShake256ReadOutput(&context, splitAt, output);
		FlShake256ReadOutput(&context, sizeof(output) - splitAt, output + splitAt);
		if (memcmp(output, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, FL_SHAKE256_UT_LONG_OUTPUT_SIZE) != 0)
		{
			printf("  two-way split at %zu\n", splitAt);
			allTwoWaySplitsMatch = 0;
			break;
		}
	}
	FL_UT_CHECK(allTwoWaySplitsMatch, "FlShake256UtOutputStreamingSplits_TwoWay");

	// Every three-way split of the first bytes of the output, which span two block boundaries.
	int allThreeWaySplitsMatch = 1;
	for (size_t firstSplit = 0; firstSplit <= FL_SHAKE256_UT_THREE_WAY_SPLIT_OUTPUT_SIZE && allThreeWaySplitsMatch; firstSplit++)
	{
		for (size_t secondSplit = firstSplit; secondSplit <= FL_SHAKE256_UT_THREE_WAY_SPLIT_OUTPUT_SIZE; secondSplit++)
		{
			FlShake256Context context;
			FlShake256CreateHash(&context);
			FlShake256FinishInput(&context);
			FlShake256ReadOutput(&context, firstSplit, output);
			FlShake256ReadOutput(&context, secondSplit - firstSplit, output + firstSplit);
			FlShake256ReadOutput(&context, FL_SHAKE256_UT_THREE_WAY_SPLIT_OUTPUT_SIZE - secondSplit, output + secondSplit);
			if (memcmp(output, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, FL_SHAKE256_UT_THREE_WAY_SPLIT_OUTPUT_SIZE) != 0)
			{
				printf("  three-way split at %zu and %zu\n", firstSplit, secondSplit);
				allThreeWaySplitsMatch = 0;
				break;
			}
		}
	}
	FL_UT_CHECK(allThreeWaySplitsMatch, "FlShake256UtOutputStreamingSplits_ThreeWay");

	// Fixed read sizes around the block size and the lane size.
	static const size_t readSizes[] = { 1, 7, 8, 64, 135, 136, 137, 271 };
	int allReadSizesMatch = 1;
	for (size_t n = sizeof(readSizes) / sizeof(readSizes[0]), i = 0; i < n; i++)
	{
		FlShake256UtComputeEmptyInReads(readSizes[i], sizeof(output), output);
		if (memcmp(output, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, FL_SHAKE256_UT_LONG_OUTPUT_SIZE) != 0)
		{
			printf("  read size %zu\n", readSizes[i]);
			allReadSizesMatch = 0;
		}
	}
	FL_UT_CHECK(allReadSizesMatch, "FlShake256UtOutputStreamingSplits_ReadSizes");
}

// A read of zero bytes must not alter the output stream, before the first read, in the middle of
// a block, exactly at a block boundary and after the last read.
static void FlShake256UtZeroLengthReadNoEffect(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The buffer is filled first, so that a byte the reads fail to write can not match by leftover stack contents.
	uint8_t output[FL_SHAKE256_UT_LONG_OUTPUT_SIZE];
	memset(output, FL_SHAKE256_UT_GUARD_BYTE, sizeof(output));
	FlShake256Context context;
	FlShake256CreateHash(&context);
	FlShake256FinishInput(&context);
	FlShake256ReadOutput(&context, 0, output);
	FlShake256ReadOutput(&context, FL_SHAKE256_UT_PARTIAL_READ_SIZE, output);
	FlShake256ReadOutput(&context, 0, output + FL_SHAKE256_UT_PARTIAL_READ_SIZE);
	FlShake256ReadOutput(&context, FL_SHAKE256_BLOCK_SIZE - FL_SHAKE256_UT_PARTIAL_READ_SIZE, output + FL_SHAKE256_UT_PARTIAL_READ_SIZE);
	FlShake256ReadOutput(&context, 0, output + FL_SHAKE256_BLOCK_SIZE);
	FlShake256ReadOutput(&context, 0, output + FL_SHAKE256_BLOCK_SIZE);
	FlShake256ReadOutput(&context, sizeof(output) - FL_SHAKE256_BLOCK_SIZE, output + FL_SHAKE256_BLOCK_SIZE);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, FL_SHAKE256_UT_LONG_OUTPUT_SIZE) == 0, "FlShake256UtZeroLengthReadNoEffect");

	// A zero-size read after the last read, followed by more output, continues the stream unchanged.
	uint8_t continuation[FL_SHAKE256_UT_OUTPUT_SIZE];
	uint8_t expectedContinuation[FL_SHAKE256_UT_LONG_OUTPUT_SIZE + FL_SHAKE256_UT_OUTPUT_SIZE];
	FlShake256ReadOutput(&context, 0, continuation);
	FlShake256ReadOutput(&context, sizeof(continuation), continuation);
	FlShake256UtComputeEmptyInReads(sizeof(expectedContinuation), sizeof(expectedContinuation), expectedContinuation);
	FL_UT_CHECK(memcmp(continuation, expectedContinuation + FL_SHAKE256_UT_LONG_OUTPUT_SIZE, sizeof(continuation)) == 0, "FlShake256UtZeroLengthReadNoEffect_AfterLastRead");
}

// 64 KiB of output in a single read and in one-byte reads. Both must be equal, start with the
// published output and end with the expected last bytes.
static void FlShake256UtLargeOutput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t* singleReadOutput = (uint8_t*)malloc(FL_SHAKE256_UT_64_KIB_SIZE);
	uint8_t* byteReadOutput = (uint8_t*)malloc(FL_SHAKE256_UT_64_KIB_SIZE);
	FL_UT_CHECK(singleReadOutput != NULL && byteReadOutput != NULL, "FlShake256UtLargeOutput_Allocation");
	if (singleReadOutput == NULL || byteReadOutput == NULL)
	{
		free(byteReadOutput);
		free(singleReadOutput);
		return;
	}

	FlShake256UtComputeEmptyInReads(FL_SHAKE256_UT_64_KIB_SIZE, FL_SHAKE256_UT_64_KIB_SIZE, singleReadOutput);
	FL_UT_CHECK(memcmp(singleReadOutput, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG, FL_SHAKE256_UT_LONG_OUTPUT_SIZE) == 0, "FlShake256UtLargeOutput_Start");
	FL_UT_CHECK(memcmp(singleReadOutput + FL_SHAKE256_UT_64_KIB_SIZE - FL_SHAKE256_UT_OUTPUT_SIZE, FL_SHAKE256_UT_EXPECTED_EMPTY_64KIB_OUTPUT_TAIL, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtLargeOutput_End");

	FlShake256UtComputeEmptyInReads(1, FL_SHAKE256_UT_64_KIB_SIZE, byteReadOutput);
	FL_UT_CHECK(memcmp(singleReadOutput, byteReadOutput, FL_SHAKE256_UT_64_KIB_SIZE) == 0, "FlShake256UtLargeOutput_ByteByByte");

	free(byteReadOutput);
	free(singleReadOutput);
}

// FlShake256ReadOutput must write exactly the requested number of bytes, also to an unaligned buffer,
// and also when the read continues from the middle of a block.
static void FlShake256UtOutputWriteBounds(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t outputSizes[] = { 0, 1, 64, 136, 137, FL_SHAKE256_UT_WRITE_BOUNDS_MAX_OUTPUT_SIZE };
	uint8_t buffer[FL_SHAKE256_UT_GUARD_SIZE + 1 + FL_SHAKE256_UT_WRITE_BOUNDS_MAX_OUTPUT_SIZE + FL_SHAKE256_UT_GUARD_SIZE];
	int allOutputsMatch = 1;
	int allGuardsIntact = 1;
	for (size_t n = sizeof(outputSizes) / sizeof(outputSizes[0]), i = 0; i < n; i++)
	{
		size_t outputSize = outputSizes[i];
		for (size_t outputOffset = FL_SHAKE256_UT_GUARD_SIZE; outputOffset <= FL_SHAKE256_UT_GUARD_SIZE + 1; outputOffset++)
		{
			for (size_t streamOffset = 0; streamOffset <= FL_SHAKE256_UT_PARTIAL_READ_SIZE; streamOffset += FL_SHAKE256_UT_PARTIAL_READ_SIZE)
			{
				memset(buffer, FL_SHAKE256_UT_GUARD_BYTE, sizeof(buffer));
				FlShake256Context context;
				FlShake256CreateHash(&context);
				FlShake256FinishInput(&context);
				// Read and discard the start of the output, so that the tested read starts in the middle of the first block.
				uint8_t skipped[FL_SHAKE256_UT_PARTIAL_READ_SIZE];
				FlShake256ReadOutput(&context, streamOffset, skipped);
				FlShake256ReadOutput(&context, outputSize, buffer + outputOffset);
				if (memcmp(buffer + outputOffset, FL_SHAKE256_UT_EXPECTED_EMPTY_LONG + streamOffset, outputSize) != 0)
				{
					printf("  output size %zu, buffer offset %zu, stream offset %zu\n", outputSize, outputOffset, streamOffset);
					allOutputsMatch = 0;
				}
				for (size_t j = 0; j < sizeof(buffer); j++)
				{
					int isOutputByte = j >= outputOffset && j < outputOffset + outputSize;
					if (!isOutputByte && buffer[j] != FL_SHAKE256_UT_GUARD_BYTE)
					{
						allGuardsIntact = 0;
					}
				}
			}
		}
	}
	FL_UT_CHECK(allOutputsMatch, "FlShake256UtOutputWriteBounds_Output");
	FL_UT_CHECK(allGuardsIntact, "FlShake256UtOutputWriteBounds_Guards");
}

// A context filled with garbage before initialization, and a context reused after it has been
// finished and partly read, must both give correct outputs.
static void FlShake256UtContextReuseAndGarbageInit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t dataAbc[] = "abc";
	static const uint8_t dataFox[] = "The quick brown fox jumps over the lazy dog";
	static const uint8_t dataA[] = { 'a' };
	uint8_t output[FL_SHAKE256_UT_OUTPUT_SIZE];

	// The garbage also puts a block offset far beyond the block size and a nonzero finished flag
	// into the context, which initialization must reset.
	FlShake256Context context;
	memset(&context, FL_SHAKE256_UT_GARBAGE_BYTE, sizeof(context));
	FlShake256CreateHash(&context);
	FlShake256HashData(&context, sizeof(dataAbc) - 1, dataAbc);
	FlShake256FinishInput(&context);
	FlShake256ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_ABC, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtContextReuseAndGarbageInit_Garbage");

	// Reuse after a read that ended in the middle of the first output block.
	FlShake256CreateHash(&context);
	FlShake256HashData(&context, sizeof(dataFox) - 1, dataFox);
	FlShake256FinishInput(&context);
	FlShake256ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_QUICK_BROWN_FOX, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtContextReuseAndGarbageInit_Reuse");

	// Reuse after multi-block input and a multi-block read that ended in the middle of a block.
	uint8_t pattern[FL_SHAKE256_UT_MULTI_BLOCK_PATTERN_SIZE];
	FlShake256UtFillPattern(sizeof(pattern), pattern);
	FlShake256CreateHash(&context);
	FlShake256HashData(&context, sizeof(pattern), pattern);
	FlShake256FinishInput(&context);
	uint8_t discarded[FL_SHAKE256_UT_WRITE_BOUNDS_MAX_OUTPUT_SIZE];
	FlShake256ReadOutput(&context, sizeof(discarded), discarded);
	FlShake256CreateHash(&context);
	FlShake256HashData(&context, sizeof(dataA), dataA);
	FlShake256FinishInput(&context);
	FlShake256ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_BYTE_A, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtContextReuseAndGarbageInit_ReuseAfterMultiBlock");

	// Reuse of a context whose input was finished but whose output was never read.
	FlShake256CreateHash(&context);
	FlShake256HashData(&context, sizeof(dataFox) - 1, dataFox);
	FlShake256FinishInput(&context);
	FlShake256CreateHash(&context);
	FlShake256HashData(&context, sizeof(dataAbc) - 1, dataAbc);
	FlShake256FinishInput(&context);
	FlShake256ReadOutput(&context, sizeof(output), output);
	FL_UT_CHECK(memcmp(output, FL_SHAKE256_UT_EXPECTED_ABC, FL_SHAKE256_UT_OUTPUT_SIZE) == 0, "FlShake256UtContextReuseAndGarbageInit_ReuseUnread");
}

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlShake256UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlShake256UtEmptyInput);
	FL_UT_RUN_CASE(FlShake256UtQuickBrownFox);
	FL_UT_RUN_CASE(FlShake256UtHelloWorld);
	FL_UT_RUN_CASE(FlShake256UtSingleByteA);
	FL_UT_RUN_CASE(FlShake256UtStringAbc);
	FL_UT_RUN_CASE(FlShake256UtDigitString);
	FL_UT_RUN_CASE(FlShake256UtLowercaseAlphabet);
	FL_UT_RUN_CASE(FlShake256UtSanttuTestData);
	FL_UT_RUN_CASE(FlShake256Ut64KiBZeroBytes);
	FL_UT_RUN_CASE(FlShake256Ut64KiBFfBytes);
	FL_UT_RUN_CASE(FlShake256UtStreamingEquality);
	FL_UT_RUN_CASE(FlShake256UtZeroLengthChunkNoEffect);
	FL_UT_RUN_CASE(FlShake256UtDeterminism);
	FL_UT_RUN_CASE(FlShake256UtDifferentInputsDifferentOutput);
	FL_UT_RUN_CASE(FlShake256UtContextIsolation);
	FL_UT_RUN_CASE(FlShake256UtFips896BitMessage);
	FL_UT_RUN_CASE(FlShake256UtFips448BitMessage);
	FL_UT_RUN_CASE(FlShake256UtMillionA);
	FL_UT_RUN_CASE(FlShake256UtPaddingBoundaries);
	FL_UT_RUN_CASE(FlShake256UtStreamingAllSplitsMultiBlock);
	FL_UT_RUN_CASE(FlShake256UtUnalignedInput);
	FL_UT_RUN_CASE(FlShake256UtLargeSingleCall);
	FL_UT_RUN_CASE(FlShake256UtEmptyInputLongOutput);
	FL_UT_RUN_CASE(FlShake256Ut1600BitMessage);
	FL_UT_RUN_CASE(FlShake256UtOutputLengthPrefix);
	FL_UT_RUN_CASE(FlShake256UtOutputStreamingSplits);
	FL_UT_RUN_CASE(FlShake256UtZeroLengthReadNoEffect);
	FL_UT_RUN_CASE(FlShake256UtLargeOutput);
	FL_UT_RUN_CASE(FlShake256UtOutputWriteBounds);
	FL_UT_RUN_CASE(FlShake256UtContextReuseAndGarbageInit);
}
