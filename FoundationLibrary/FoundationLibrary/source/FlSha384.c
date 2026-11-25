/*
	Public domain SHA-384 implementation (FIPS 180-4).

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

	Implementation notes:

		The algorithm follows FIPS 180-4, "Secure Hash Standard (SHS)", sections
		4.1.3 (functions), 4.2.3 (constants), 5.1.2 (padding), 5.3.4 (initial
		hash value) and 6.5 (hash computation). SHA-384 is computed exactly
		like SHA-512 (section 6.4) except for the initial hash value, and the
		digest is the leftmost 384 bits of the final hash value.

		The message schedule is kept in a rolling window of 16 words instead of
		the 80 words of the standard. Word W[t] for t >= 16 overwrites W[t - 16]
		in place, which is the word it no longer needs.

		Input words are read with memcpy and a byte swap, so the input does not
		need to be aligned and full blocks are processed directly from the
		caller's buffer without copying them into the context first.

		The code assumes a little-endian target.
*/

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include "FlSha384.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

#if defined(__clang__)
#define FL_SHA384_INTERNAL_BYTE_SWAP_64(X) __builtin_bswap64((X))
#elif defined(_MSC_VER)
#include <intrin.h>
#define FL_SHA384_INTERNAL_BYTE_SWAP_64(X) _byteswap_uint64((X))
#elif defined(__GNUC__)
#define FL_SHA384_INTERNAL_BYTE_SWAP_64(X) __builtin_bswap64((X))
#else
#error "Unsupported compiler. FlSha384.c supports MSVC, Clang and GCC."
#endif

// Compile time assertion for C99. The name must be a unique PascalCase identifier.
#define FL_SHA384_INTERNAL_STATIC_ASSERT(condition, name) typedef char name[(condition) ? 1 : -1]

// The number of 64-bit words in the hash value H(i).
#define FL_SHA384_INTERNAL_STATE_WORD_COUNT 8
// The number of leading 64-bit words of the final hash value that form the digest.
#define FL_SHA384_INTERNAL_DIGEST_WORD_COUNT 6
// The number of rounds of the hash computation for one block.
#define FL_SHA384_INTERNAL_ROUND_COUNT 80
// The number of 64-bit words in a message block, which is also the size of the rolling message schedule window.
#define FL_SHA384_INTERNAL_SCHEDULE_WORD_COUNT 16
#define FL_SHA384_INTERNAL_SCHEDULE_INDEX_MASK (FL_SHA384_INTERNAL_SCHEDULE_WORD_COUNT - 1)
// Mask that gives the offset of a byte count within a block.
#define FL_SHA384_INTERNAL_BLOCK_OFFSET_MASK (FL_SHA384_BLOCK_SIZE - 1)
// The message length is appended to the padded message as a 128-bit big-endian integer at the end of the last block.
#define FL_SHA384_INTERNAL_LENGTH_FIELD_SIZE 16
#define FL_SHA384_INTERNAL_LENGTH_FIELD_OFFSET (FL_SHA384_BLOCK_SIZE - FL_SHA384_INTERNAL_LENGTH_FIELD_SIZE)
// The padding begins with a single 1 bit directly after the message.
#define FL_SHA384_INTERNAL_PADDING_FIRST_BYTE 0x80
// Shifts that convert the 64-bit byte count to the high and low 64-bit words of the 128-bit bit count.
#define FL_SHA384_INTERNAL_BYTE_TO_BIT_SHIFT 3
#define FL_SHA384_INTERNAL_BIT_COUNT_HIGH_SHIFT (64 - FL_SHA384_INTERNAL_BYTE_TO_BIT_SHIFT)

FL_SHA384_INTERNAL_STATIC_ASSERT(sizeof(FlSha384Context) == 200, FlSha384InternalContextSizeCheck);
FL_SHA384_INTERNAL_STATIC_ASSERT((FL_SHA384_BLOCK_SIZE & (FL_SHA384_BLOCK_SIZE - 1)) == 0, FlSha384InternalBlockSizeIsPowerOfTwoCheck);
FL_SHA384_INTERNAL_STATIC_ASSERT(FL_SHA384_BLOCK_SIZE == FL_SHA384_INTERNAL_SCHEDULE_WORD_COUNT * sizeof(uint64_t), FlSha384InternalBlockSizeCheck);
FL_SHA384_INTERNAL_STATIC_ASSERT(FL_SHA384_DIGEST_SIZE == FL_SHA384_INTERNAL_DIGEST_WORD_COUNT * sizeof(uint64_t), FlSha384InternalDigestSizeCheck);
FL_SHA384_INTERNAL_STATIC_ASSERT(FL_SHA384_INTERNAL_DIGEST_WORD_COUNT <= FL_SHA384_INTERNAL_STATE_WORD_COUNT, FlSha384InternalDigestWordCountCheck);

// FIPS 180-4 section 4.1.3. N is always a constant from 1 to 63.
#define FL_SHA384_INTERNAL_ROTATE_RIGHT_64(X, N) (((X) >> (N)) | ((X) << (64 - (N))))
#define FL_SHA384_INTERNAL_BIG_SIGMA_0(X) (FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 28) ^ FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 34) ^ FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 39))
#define FL_SHA384_INTERNAL_BIG_SIGMA_1(X) (FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 14) ^ FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 18) ^ FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 41))
#define FL_SHA384_INTERNAL_SMALL_SIGMA_0(X) (FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 1) ^ FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 8) ^ ((X) >> 7))
#define FL_SHA384_INTERNAL_SMALL_SIGMA_1(X) (FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 19) ^ FL_SHA384_INTERNAL_ROTATE_RIGHT_64((X), 61) ^ ((X) >> 6))
#define FL_SHA384_INTERNAL_CHOOSE(X, Y, Z) (((X) & (Y)) ^ (~(X) & (Z)))
#define FL_SHA384_INTERNAL_MAJORITY(X, Y, Z) (((X) & (Y)) ^ ((X) & (Z)) ^ ((Y) & (Z)))

// FIPS 180-4 section 5.3.4. The initial hash value H(0) of SHA-384.
static const uint64_t FlSha384InternalInitialHashValue[FL_SHA384_INTERNAL_STATE_WORD_COUNT] =
{
	UINT64_C(0xCBBB9D5DC1059ED8), UINT64_C(0x629A292A367CD507), UINT64_C(0x9159015A3070DD17), UINT64_C(0x152FECD8F70E5939),
	UINT64_C(0x67332667FFC00B31), UINT64_C(0x8EB44A8768581511), UINT64_C(0xDB0C2E0D64F98FA7), UINT64_C(0x47B5481DBEFA4FA4)
};

// FIPS 180-4 section 4.2.3. The round constants K, shared by SHA-384 and SHA-512.
static const uint64_t FlSha384InternalRoundConstants[FL_SHA384_INTERNAL_ROUND_COUNT] =
{
	UINT64_C(0x428A2F98D728AE22), UINT64_C(0x7137449123EF65CD), UINT64_C(0xB5C0FBCFEC4D3B2F), UINT64_C(0xE9B5DBA58189DBBC),
	UINT64_C(0x3956C25BF348B538), UINT64_C(0x59F111F1B605D019), UINT64_C(0x923F82A4AF194F9B), UINT64_C(0xAB1C5ED5DA6D8118),
	UINT64_C(0xD807AA98A3030242), UINT64_C(0x12835B0145706FBE), UINT64_C(0x243185BE4EE4B28C), UINT64_C(0x550C7DC3D5FFB4E2),
	UINT64_C(0x72BE5D74F27B896F), UINT64_C(0x80DEB1FE3B1696B1), UINT64_C(0x9BDC06A725C71235), UINT64_C(0xC19BF174CF692694),
	UINT64_C(0xE49B69C19EF14AD2), UINT64_C(0xEFBE4786384F25E3), UINT64_C(0x0FC19DC68B8CD5B5), UINT64_C(0x240CA1CC77AC9C65),
	UINT64_C(0x2DE92C6F592B0275), UINT64_C(0x4A7484AA6EA6E483), UINT64_C(0x5CB0A9DCBD41FBD4), UINT64_C(0x76F988DA831153B5),
	UINT64_C(0x983E5152EE66DFAB), UINT64_C(0xA831C66D2DB43210), UINT64_C(0xB00327C898FB213F), UINT64_C(0xBF597FC7BEEF0EE4),
	UINT64_C(0xC6E00BF33DA88FC2), UINT64_C(0xD5A79147930AA725), UINT64_C(0x06CA6351E003826F), UINT64_C(0x142929670A0E6E70),
	UINT64_C(0x27B70A8546D22FFC), UINT64_C(0x2E1B21385C26C926), UINT64_C(0x4D2C6DFC5AC42AED), UINT64_C(0x53380D139D95B3DF),
	UINT64_C(0x650A73548BAF63DE), UINT64_C(0x766A0ABB3C77B2A8), UINT64_C(0x81C2C92E47EDAEE6), UINT64_C(0x92722C851482353B),
	UINT64_C(0xA2BFE8A14CF10364), UINT64_C(0xA81A664BBC423001), UINT64_C(0xC24B8B70D0F89791), UINT64_C(0xC76C51A30654BE30),
	UINT64_C(0xD192E819D6EF5218), UINT64_C(0xD69906245565A910), UINT64_C(0xF40E35855771202A), UINT64_C(0x106AA07032BBD1B8),
	UINT64_C(0x19A4C116B8D2D0C8), UINT64_C(0x1E376C085141AB53), UINT64_C(0x2748774CDF8EEB99), UINT64_C(0x34B0BCB5E19B48A8),
	UINT64_C(0x391C0CB3C5C95A63), UINT64_C(0x4ED8AA4AE3418ACB), UINT64_C(0x5B9CCA4F7763E373), UINT64_C(0x682E6FF3D6B2B8A3),
	UINT64_C(0x748F82EE5DEFB2FC), UINT64_C(0x78A5636F43172F60), UINT64_C(0x84C87814A1F0AB72), UINT64_C(0x8CC702081A6439EC),
	UINT64_C(0x90BEFFFA23631E28), UINT64_C(0xA4506CEBDE82BDE9), UINT64_C(0xBEF9A3F7B2C67915), UINT64_C(0xC67178F2E372532B),
	UINT64_C(0xCA273ECEEA26619C), UINT64_C(0xD186B8C721C0C207), UINT64_C(0xEADA7DD6CDE0EB1E), UINT64_C(0xF57D4F7FEE6ED178),
	UINT64_C(0x06F067AA72176FBA), UINT64_C(0x0A637DC5A2C898A6), UINT64_C(0x113F9804BEF90DAE), UINT64_C(0x1B710B35131C471B),
	UINT64_C(0x28DB77F523047D84), UINT64_C(0x32CAAB7B40C72493), UINT64_C(0x3C9EBE0A15C9BEBC), UINT64_C(0x431D67C49C100D4C),
	UINT64_C(0x4CC5D4BECB3E42B6), UINT64_C(0x597F299CFC657E2A), UINT64_C(0x5FCB6FAB3AD6FAEC), UINT64_C(0x6C44198C4A475817)
};

// Processes one 128-byte message block (FIPS 180-4 section 6.4.2) and updates the hash value.
// The block does not need to be aligned.
static void FlSha384InternalConsumeBlock(_Inout_updates_(FL_SHA384_INTERNAL_STATE_WORD_COUNT) uint64_t* hashState, _In_reads_bytes_(FL_SHA384_BLOCK_SIZE) const uint8_t* block)
{
	uint64_t messageSchedule[FL_SHA384_INTERNAL_SCHEDULE_WORD_COUNT];
	for (size_t i = 0; i < FL_SHA384_INTERNAL_SCHEDULE_WORD_COUNT; i++)
	{
		uint64_t bigEndianWord;
		memcpy(&bigEndianWord, block + (i * sizeof(uint64_t)), sizeof(uint64_t));
		messageSchedule[i] = FL_SHA384_INTERNAL_BYTE_SWAP_64(bigEndianWord);
	}

	// The working variables a, b, c, d, e, f, g and h are workingVariables[0] to workingVariables[7].
	uint64_t workingVariables[FL_SHA384_INTERNAL_STATE_WORD_COUNT];
	for (size_t i = 0; i < FL_SHA384_INTERNAL_STATE_WORD_COUNT; i++)
	{
		workingVariables[i] = hashState[i];
	}

	for (size_t i = 0; i < FL_SHA384_INTERNAL_ROUND_COUNT; i++)
	{
		// messageSchedule[scheduleIndex] holds W[i] for the first 16 rounds and W[i - 16] after them.
		size_t scheduleIndex = i & FL_SHA384_INTERNAL_SCHEDULE_INDEX_MASK;
		if (i >= FL_SHA384_INTERNAL_SCHEDULE_WORD_COUNT)
		{
			uint64_t wordMinus15 = messageSchedule[(scheduleIndex + 1) & FL_SHA384_INTERNAL_SCHEDULE_INDEX_MASK];
			uint64_t wordMinus7 = messageSchedule[(scheduleIndex + 9) & FL_SHA384_INTERNAL_SCHEDULE_INDEX_MASK];
			uint64_t wordMinus2 = messageSchedule[(scheduleIndex + 14) & FL_SHA384_INTERNAL_SCHEDULE_INDEX_MASK];
			messageSchedule[scheduleIndex] += FL_SHA384_INTERNAL_SMALL_SIGMA_0(wordMinus15) + wordMinus7 + FL_SHA384_INTERNAL_SMALL_SIGMA_1(wordMinus2);
		}
		uint64_t temporary1 =
			workingVariables[7] +
			FL_SHA384_INTERNAL_BIG_SIGMA_1(workingVariables[4]) +
			FL_SHA384_INTERNAL_CHOOSE(workingVariables[4], workingVariables[5], workingVariables[6]) +
			FlSha384InternalRoundConstants[i] +
			messageSchedule[scheduleIndex];
		uint64_t temporary2 =
			FL_SHA384_INTERNAL_BIG_SIGMA_0(workingVariables[0]) +
			FL_SHA384_INTERNAL_MAJORITY(workingVariables[0], workingVariables[1], workingVariables[2]);
		workingVariables[7] = workingVariables[6];
		workingVariables[6] = workingVariables[5];
		workingVariables[5] = workingVariables[4];
		workingVariables[4] = workingVariables[3] + temporary1;
		workingVariables[3] = workingVariables[2];
		workingVariables[2] = workingVariables[1];
		workingVariables[1] = workingVariables[0];
		workingVariables[0] = temporary1 + temporary2;
	}

	for (size_t i = 0; i < FL_SHA384_INTERNAL_STATE_WORD_COUNT; i++)
	{
		hashState[i] += workingVariables[i];
	}
}

void FlSha384CreateHash(_Out_ FlSha384Context* context)
{
	assert(context != NULL);
	context->size = 0;
	memcpy(context->state, FlSha384InternalInitialHashValue, sizeof(FlSha384InternalInitialHashValue));
	memset(context->input, 0, sizeof(context->input));
}

void FlSha384HashData(_Inout_ FlSha384Context* context, _In_ size_t inputSize, _In_reads_bytes_(inputSize) const void* inputData)
{
	assert(context != NULL);
	assert(inputData != NULL || inputSize == 0);
	if (inputSize == 0)
	{
		return;
	}

	const uint8_t* input = (const uint8_t*)inputData;
	size_t bufferedSize = (size_t)(context->size & FL_SHA384_INTERNAL_BLOCK_OFFSET_MASK);
	context->size += (uint64_t)inputSize;

	// Complete the partial block from the previous call first.
	if (bufferedSize != 0)
	{
		size_t fillSize = FL_SHA384_BLOCK_SIZE - bufferedSize;
		if (fillSize > inputSize)
		{
			fillSize = inputSize;
		}
		memcpy(context->input + bufferedSize, input, fillSize);
		input += fillSize;
		inputSize -= fillSize;
		if (bufferedSize + fillSize < FL_SHA384_BLOCK_SIZE)
		{
			return;
		}
		FlSha384InternalConsumeBlock(context->state, context->input);
	}

	// Process full blocks directly from the input.
	while (inputSize >= FL_SHA384_BLOCK_SIZE)
	{
		FlSha384InternalConsumeBlock(context->state, input);
		input += FL_SHA384_BLOCK_SIZE;
		inputSize -= FL_SHA384_BLOCK_SIZE;
	}

	// Keep the remaining partial block for the next call.
	if (inputSize != 0)
	{
		memcpy(context->input, input, inputSize);
	}
}

void FlSha384FinishHash(_Inout_ FlSha384Context* context, _Out_writes_bytes_all_(FL_SHA384_DIGEST_SIZE) void* digest)
{
	assert(context != NULL);
	assert(digest != NULL);

	// FIPS 180-4 section 5.1.2. Append the 1 bit, then zeros up to the length field.
	size_t bufferedSize = (size_t)(context->size & FL_SHA384_INTERNAL_BLOCK_OFFSET_MASK);
	context->input[bufferedSize] = FL_SHA384_INTERNAL_PADDING_FIRST_BYTE;
	bufferedSize++;
	if (bufferedSize > FL_SHA384_INTERNAL_LENGTH_FIELD_OFFSET)
	{
		// The length field does not fit in this block, so the padding continues to an additional block.
		if (bufferedSize < FL_SHA384_BLOCK_SIZE)
		{
			memset(context->input + bufferedSize, 0, FL_SHA384_BLOCK_SIZE - bufferedSize);
		}
		FlSha384InternalConsumeBlock(context->state, context->input);
		bufferedSize = 0;
	}
	memset(context->input + bufferedSize, 0, FL_SHA384_INTERNAL_LENGTH_FIELD_OFFSET - bufferedSize);

	// Append the message length in bits as a 128-bit big-endian integer.
	uint64_t bitCountHigh = context->size >> FL_SHA384_INTERNAL_BIT_COUNT_HIGH_SHIFT;
	uint64_t bitCountLow = context->size << FL_SHA384_INTERNAL_BYTE_TO_BIT_SHIFT;
	uint64_t bigEndianBitCountHigh = FL_SHA384_INTERNAL_BYTE_SWAP_64(bitCountHigh);
	uint64_t bigEndianBitCountLow = FL_SHA384_INTERNAL_BYTE_SWAP_64(bitCountLow);
	memcpy(context->input + FL_SHA384_INTERNAL_LENGTH_FIELD_OFFSET, &bigEndianBitCountHigh, sizeof(uint64_t));
	memcpy(context->input + FL_SHA384_INTERNAL_LENGTH_FIELD_OFFSET + sizeof(uint64_t), &bigEndianBitCountLow, sizeof(uint64_t));
	FlSha384InternalConsumeBlock(context->state, context->input);

	// FIPS 180-4 section 6.5. The digest is the leftmost 384 bits of the final hash value,
	// which are its first six words, each in big-endian byte order.
	uint64_t bigEndianDigest[FL_SHA384_INTERNAL_DIGEST_WORD_COUNT];
	for (size_t i = 0; i < FL_SHA384_INTERNAL_DIGEST_WORD_COUNT; i++)
	{
		bigEndianDigest[i] = FL_SHA384_INTERNAL_BYTE_SWAP_64(context->state[i]);
	}
	memcpy(digest, bigEndianDigest, FL_SHA384_DIGEST_SIZE);
}

#ifdef __cplusplus
}
#endif // __cplusplus
