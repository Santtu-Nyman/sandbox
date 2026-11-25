/*
	Public domain SHAKE256 implementation (FIPS 202).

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

		The algorithm follows FIPS 202, "SHA-3 Standard: Permutation-Based Hash
		and Extendable-Output Functions", sections 3.2 (step mappings theta,
		rho, pi, chi and iota), 3.3 (Keccak-p[1600, 24]), 4 (sponge
		construction, absorbing and squeezing), 5.1 (pad10*1) and 6.2
		(SHAKE256, capacity 512 bits, domain suffix bits 1111).

		Input bytes are XORed directly into the state, so the context needs no
		separate input buffer. Full blocks are read from the caller's buffer
		with memcpy, so the input does not need to be aligned. Output bytes
		are copied directly from the state with memcpy, so the output buffer
		does not need to be aligned either.

		During output, the state is permuted as soon as a whole output block
		has been read, in the same way as an input block is permuted as soon
		as it is complete. The block offset of the context is then always less
		than the block size in both phases. When the last read of a
		calculation ends exactly at the end of a block, this costs one
		permutation whose output is never read.

		The code assumes a little-endian target. The lanes of the state are
		then stored in the byte order FIPS 202 uses for the state string, so
		the input is XORed into the state and the output is read from it
		without byte swapping.

		The context records whether the input has been finished, so that the
		order of the calls can be asserted. When assertions are disabled,
		calls made in the wrong order still keep memory safe and never expose
		a state that has not been padded and permuted, which could contain the
		raw input. FlShake256ReadOutput on a context whose input has not been
		finished finishes the input first. FlShake256FinishInput and
		FlShake256HashData on a context whose input has already been finished
		do nothing.
*/

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include "FlShake256.h"
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Compile time assertion for C99. The name must be a unique PascalCase identifier.
#define FL_SHAKE256_INTERNAL_STATIC_ASSERT(condition, name) typedef char name[(condition) ? 1 : -1]

// The number of 64-bit lanes in the Keccak-f[1600] state.
#define FL_SHAKE256_INTERNAL_LANE_COUNT 25
// The size of the Keccak-f[1600] state in bytes.
#define FL_SHAKE256_INTERNAL_STATE_SIZE 200
// The security level of SHAKE256 in bytes. The capacity of the sponge is twice this.
#define FL_SHAKE256_INTERNAL_SECURITY_SIZE 32
// The number of lanes in a row or a column of the 5 x 5 lane array.
#define FL_SHAKE256_INTERNAL_PLANE_SIZE 5
// The number of rounds of Keccak-f[1600].
#define FL_SHAKE256_INTERNAL_ROUND_COUNT 24
// The theta step rotates the parity of the right neighbor column by one bit.
#define FL_SHAKE256_INTERNAL_THETA_ROTATION 1
// The number of lanes moved by the combined rho and pi steps. Lane (0, 0) stays in place and is not rotated.
#define FL_SHAKE256_INTERNAL_RHO_PI_STEP_COUNT (FL_SHAKE256_INTERNAL_LANE_COUNT - 1)
// The lane the combined rho and pi walk starts from, lane (1, 0).
#define FL_SHAKE256_INTERNAL_RHO_PI_FIRST_LANE 1
// The number of lanes covered by one block.
#define FL_SHAKE256_INTERNAL_RATE_LANE_COUNT (FL_SHAKE256_BLOCK_SIZE / sizeof(uint64_t))
// The SHAKE domain suffix bits 1111 followed by the first bit of pad10*1, in the bit order of FIPS 202 appendix B.2.
#define FL_SHAKE256_INTERNAL_DOMAIN_PADDING_BYTE 0x1F
// The last bit of pad10*1, which is the last bit of the block.
#define FL_SHAKE256_INTERNAL_FINAL_PADDING_BYTE 0x80
// The values of FlShake256Context.inputFinished. Any value other than FL_SHAKE256_INTERNAL_INPUT_NOT_FINISHED means finished.
#define FL_SHAKE256_INTERNAL_INPUT_NOT_FINISHED 0
#define FL_SHAKE256_INTERNAL_INPUT_FINISHED 1

FL_SHAKE256_INTERNAL_STATIC_ASSERT(sizeof(((const FlShake256Context*)0)->state) == FL_SHAKE256_INTERNAL_STATE_SIZE, FlShake256InternalStateSizeCheck);
FL_SHAKE256_INTERNAL_STATIC_ASSERT(FL_SHAKE256_INTERNAL_LANE_COUNT * sizeof(uint64_t) == FL_SHAKE256_INTERNAL_STATE_SIZE, FlShake256InternalLaneCountCheck);
FL_SHAKE256_INTERNAL_STATIC_ASSERT(FL_SHAKE256_INTERNAL_PLANE_SIZE * FL_SHAKE256_INTERNAL_PLANE_SIZE == FL_SHAKE256_INTERNAL_LANE_COUNT, FlShake256InternalPlaneSizeCheck);
// The capacity of SHAKE256 is twice the security level, and the rate is what remains of the state.
FL_SHAKE256_INTERNAL_STATIC_ASSERT(FL_SHAKE256_BLOCK_SIZE == FL_SHAKE256_INTERNAL_STATE_SIZE - 2 * FL_SHAKE256_INTERNAL_SECURITY_SIZE, FlShake256InternalBlockSizeCheck);
FL_SHAKE256_INTERNAL_STATIC_ASSERT(FL_SHAKE256_BLOCK_SIZE % sizeof(uint64_t) == 0, FlShake256InternalBlockLaneAlignmentCheck);

// N must be a constant or table value from 1 to 63, so that neither shift is by 64 bits.
#define FL_SHAKE256_INTERNAL_ROTATE_LEFT_64(X, N) (((X) << (N)) | ((X) >> (64 - (N))))

// FIPS 202 section 3.2.5. The round constants of the iota step, one per round.
static const uint64_t FlShake256InternalRoundConstants[] =
{
	UINT64_C(0x0000000000000001), UINT64_C(0x0000000000008082), UINT64_C(0x800000000000808A), UINT64_C(0x8000000080008000),
	UINT64_C(0x000000000000808B), UINT64_C(0x0000000080000001), UINT64_C(0x8000000080008081), UINT64_C(0x8000000000008009),
	UINT64_C(0x000000000000008A), UINT64_C(0x0000000000000088), UINT64_C(0x0000000080008009), UINT64_C(0x000000008000000A),
	UINT64_C(0x000000008000808B), UINT64_C(0x800000000000008B), UINT64_C(0x8000000000008089), UINT64_C(0x8000000000008003),
	UINT64_C(0x8000000000008002), UINT64_C(0x8000000000000080), UINT64_C(0x000000000000800A), UINT64_C(0x800000008000000A),
	UINT64_C(0x8000000080008081), UINT64_C(0x8000000000008080), UINT64_C(0x0000000080000001), UINT64_C(0x8000000080008008)
};

// FIPS 202 sections 3.2.2 and 3.2.3. Step i of the combined rho and pi walk moves the
// current lane to index FlShake256InternalPiLaneIndices[i] and rotates it left by
// FlShake256InternalRhoOffsets[i] bits, which is (i + 1) * (i + 2) / 2 modulo 64. Every
// offset is from 1 to 63.
static const uint8_t FlShake256InternalPiLaneIndices[] =
{
	10, 7, 11, 17, 18, 3, 5, 16, 8, 21, 24, 4, 15, 23, 19, 13, 12, 2, 20, 14, 22, 9, 6, 1
};
static const uint8_t FlShake256InternalRhoOffsets[] =
{
	1, 3, 6, 10, 15, 21, 28, 36, 45, 55, 2, 14, 27, 41, 56, 8, 25, 43, 62, 18, 39, 61, 20, 44
};

FL_SHAKE256_INTERNAL_STATIC_ASSERT(sizeof(FlShake256InternalRoundConstants) / sizeof(FlShake256InternalRoundConstants[0]) == FL_SHAKE256_INTERNAL_ROUND_COUNT, FlShake256InternalRoundConstantCountCheck);
FL_SHAKE256_INTERNAL_STATIC_ASSERT(sizeof(FlShake256InternalPiLaneIndices) / sizeof(FlShake256InternalPiLaneIndices[0]) == FL_SHAKE256_INTERNAL_RHO_PI_STEP_COUNT, FlShake256InternalPiLaneIndexCountCheck);
FL_SHAKE256_INTERNAL_STATIC_ASSERT(sizeof(FlShake256InternalRhoOffsets) / sizeof(FlShake256InternalRhoOffsets[0]) == FL_SHAKE256_INTERNAL_RHO_PI_STEP_COUNT, FlShake256InternalRhoOffsetCountCheck);

// Applies the Keccak-f[1600] permutation (FIPS 202 section 3.3, Keccak-p[1600, 24]) to the state.
static void FlShake256InternalPermute(_Inout_updates_(FL_SHAKE256_INTERNAL_LANE_COUNT) uint64_t* state)
{
	for (size_t roundIndex = 0; roundIndex < FL_SHAKE256_INTERNAL_ROUND_COUNT; roundIndex++)
	{
		// Theta (section 3.2.1). Each lane is XORed with the parities of the column to its left and of the column to its right rotated by one bit.
		uint64_t columnParity[FL_SHAKE256_INTERNAL_PLANE_SIZE];
		for (size_t x = 0; x < FL_SHAKE256_INTERNAL_PLANE_SIZE; x++)
		{
			uint64_t parity = 0;
			for (size_t rowStart = 0; rowStart < FL_SHAKE256_INTERNAL_LANE_COUNT; rowStart += FL_SHAKE256_INTERNAL_PLANE_SIZE)
			{
				parity ^= state[rowStart + x];
			}
			columnParity[x] = parity;
		}
		for (size_t x = 0; x < FL_SHAKE256_INTERNAL_PLANE_SIZE; x++)
		{
			uint64_t leftParity = columnParity[(x + FL_SHAKE256_INTERNAL_PLANE_SIZE - 1) % FL_SHAKE256_INTERNAL_PLANE_SIZE];
			uint64_t rightParity = columnParity[(x + 1) % FL_SHAKE256_INTERNAL_PLANE_SIZE];
			uint64_t thetaEffect = leftParity ^ FL_SHAKE256_INTERNAL_ROTATE_LEFT_64(rightParity, FL_SHAKE256_INTERNAL_THETA_ROTATION);
			for (size_t rowStart = 0; rowStart < FL_SHAKE256_INTERNAL_LANE_COUNT; rowStart += FL_SHAKE256_INTERNAL_PLANE_SIZE)
			{
				state[rowStart + x] ^= thetaEffect;
			}
		}

		// Rho and pi (sections 3.2.2 and 3.2.3), combined into one walk over the lanes.
		uint64_t movingLane = state[FL_SHAKE256_INTERNAL_RHO_PI_FIRST_LANE];
		for (size_t i = 0; i < FL_SHAKE256_INTERNAL_RHO_PI_STEP_COUNT; i++)
		{
			size_t destinationIndex = (size_t)FlShake256InternalPiLaneIndices[i];
			uint64_t displacedLane = state[destinationIndex];
			state[destinationIndex] = FL_SHAKE256_INTERNAL_ROTATE_LEFT_64(movingLane, FlShake256InternalRhoOffsets[i]);
			movingLane = displacedLane;
		}

		// Chi (section 3.2.4). The only non-linear step, applied to each row independently.
		for (size_t rowStart = 0; rowStart < FL_SHAKE256_INTERNAL_LANE_COUNT; rowStart += FL_SHAKE256_INTERNAL_PLANE_SIZE)
		{
			uint64_t row[FL_SHAKE256_INTERNAL_PLANE_SIZE];
			for (size_t x = 0; x < FL_SHAKE256_INTERNAL_PLANE_SIZE; x++)
			{
				row[x] = state[rowStart + x];
			}
			for (size_t x = 0; x < FL_SHAKE256_INTERNAL_PLANE_SIZE; x++)
			{
				uint64_t nextLane = row[(x + 1) % FL_SHAKE256_INTERNAL_PLANE_SIZE];
				uint64_t secondNextLane = row[(x + 2) % FL_SHAKE256_INTERNAL_PLANE_SIZE];
				state[rowStart + x] = row[x] ^ (~nextLane & secondNextLane);
			}
		}

		// Iota (section 3.2.5).
		state[0] ^= FlShake256InternalRoundConstants[roundIndex];
	}
}

// XORs one full block into the state and permutes the state. The block does not need to be aligned.
static void FlShake256InternalAbsorbBlock(_Inout_updates_(FL_SHAKE256_INTERNAL_LANE_COUNT) uint64_t* state, _In_reads_bytes_(FL_SHAKE256_BLOCK_SIZE) const uint8_t* block)
{
	for (size_t i = 0; i < FL_SHAKE256_INTERNAL_RATE_LANE_COUNT; i++)
	{
		uint64_t lane;
		memcpy(&lane, block + (i * sizeof(uint64_t)), sizeof(uint64_t));
		state[i] ^= lane;
	}
	FlShake256InternalPermute(state);
}

// XORs size bytes of source into destination. Used to absorb a partial block into the bytes of the state.
static void FlShake256InternalXorBytes(_Inout_updates_bytes_(size) uint8_t* destination, _In_reads_bytes_(size) const uint8_t* source, _In_ size_t size)
{
	for (size_t i = 0; i < size; i++)
	{
		destination[i] ^= source[i];
	}
}

// FIPS 202 sections 5.1 and 6.2. Appends the domain suffix bits 1111 and pad10*1 to fill the current block,
// permutes the state and switches the context to output. When the input ends one byte before the end of the
// block, both padding bytes land in the same byte and give 0x9F. The caller checks that the input has not
// been finished yet.
static void FlShake256InternalFinishInput(_Inout_ FlShake256Context* context)
{
	// The state is accessed as bytes to XOR in the padding. Access through a character type is allowed for any object.
	uint8_t* stateBytes = (uint8_t*)context->state;
	// The modulo keeps every state access in bounds even if the context was never initialized.
	size_t blockOffset = context->blockOffset % FL_SHAKE256_BLOCK_SIZE;
	stateBytes[blockOffset] ^= FL_SHAKE256_INTERNAL_DOMAIN_PADDING_BYTE;
	stateBytes[FL_SHAKE256_BLOCK_SIZE - 1] ^= FL_SHAKE256_INTERNAL_FINAL_PADDING_BYTE;
	FlShake256InternalPermute(context->state);
	context->blockOffset = 0;
	context->inputFinished = FL_SHAKE256_INTERNAL_INPUT_FINISHED;
}

void FlShake256CreateHash(_Out_ FlShake256Context* context)
{
	assert(context != NULL);
	memset(context->state, 0, sizeof(context->state));
	context->blockOffset = 0;
	context->inputFinished = FL_SHAKE256_INTERNAL_INPUT_NOT_FINISHED;
}

void FlShake256HashData(_Inout_ FlShake256Context* context, _In_ size_t inputSize, _In_reads_bytes_(inputSize) const void* inputData)
{
	assert(context != NULL);
	assert(inputData != NULL || inputSize == 0);
	assert(context->blockOffset < FL_SHAKE256_BLOCK_SIZE);
	assert(context->inputFinished == FL_SHAKE256_INTERNAL_INPUT_NOT_FINISHED);
	// Input given after the output has started is ignored, so that it can not change the output stream that is being read.
	if (inputSize == 0 || context->inputFinished != FL_SHAKE256_INTERNAL_INPUT_NOT_FINISHED)
	{
		return;
	}

	const uint8_t* input = (const uint8_t*)inputData;
	// The state is accessed as bytes to XOR in a partial block. Access through a character type is allowed for any object.
	uint8_t* stateBytes = (uint8_t*)context->state;
	// The modulo keeps every state access in bounds even if the context was never initialized.
	size_t blockOffset = context->blockOffset % FL_SHAKE256_BLOCK_SIZE;

	// Complete the partial block from the previous call first.
	if (blockOffset != 0)
	{
		size_t fillSize = FL_SHAKE256_BLOCK_SIZE - blockOffset;
		if (fillSize > inputSize)
		{
			fillSize = inputSize;
		}
		FlShake256InternalXorBytes(stateBytes + blockOffset, input, fillSize);
		input += fillSize;
		inputSize -= fillSize;
		blockOffset += fillSize;
		if (blockOffset < FL_SHAKE256_BLOCK_SIZE)
		{
			context->blockOffset = blockOffset;
			return;
		}
		FlShake256InternalPermute(context->state);
	}

	// Absorb full blocks directly from the input.
	while (inputSize >= FL_SHAKE256_BLOCK_SIZE)
	{
		FlShake256InternalAbsorbBlock(context->state, input);
		input += FL_SHAKE256_BLOCK_SIZE;
		inputSize -= FL_SHAKE256_BLOCK_SIZE;
	}

	// XOR the remaining partial block into the start of the next block. It is permuted when a later call completes the block or when the input is finished.
	FlShake256InternalXorBytes(stateBytes, input, inputSize);
	context->blockOffset = inputSize;
}

void FlShake256FinishInput(_Inout_ FlShake256Context* context)
{
	assert(context != NULL);
	assert(context->blockOffset < FL_SHAKE256_BLOCK_SIZE);
	assert(context->inputFinished == FL_SHAKE256_INTERNAL_INPUT_NOT_FINISHED);
	// Finishing the input a second time would permute the state and skip part of the output stream, so it is ignored.
	if (context->inputFinished != FL_SHAKE256_INTERNAL_INPUT_NOT_FINISHED)
	{
		return;
	}
	FlShake256InternalFinishInput(context);
}

void FlShake256ReadOutput(_Inout_ FlShake256Context* context, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) void* outputData)
{
	assert(context != NULL);
	assert(outputData != NULL || outputSize == 0);
	assert(context->blockOffset < FL_SHAKE256_BLOCK_SIZE);
	assert(context->inputFinished != FL_SHAKE256_INTERNAL_INPUT_NOT_FINISHED);
	// Before the input is finished, the state holds input that has not been padded and permuted. Finish the input
	// first so that the state is never copied to the output in that form.
	if (context->inputFinished == FL_SHAKE256_INTERNAL_INPUT_NOT_FINISHED)
	{
		FlShake256InternalFinishInput(context);
	}

	uint8_t* output = (uint8_t*)outputData;
	// The state is accessed as bytes to copy out a partial block. Access through a character type is allowed for any object.
	const uint8_t* stateBytes = (const uint8_t*)context->state;
	// The modulo keeps every state access in bounds even if the context was never initialized.
	size_t blockOffset = context->blockOffset % FL_SHAKE256_BLOCK_SIZE;

	// FIPS 202 section 4. Copy the unread part of the current block, and permute to the next block whenever the current one has been read completely.
	while (outputSize != 0)
	{
		size_t copySize = FL_SHAKE256_BLOCK_SIZE - blockOffset;
		if (copySize > outputSize)
		{
			copySize = outputSize;
		}
		// On a little-endian target the lanes are already in the byte order of the FIPS 202 state string.
		memcpy(output, stateBytes + blockOffset, copySize);
		output += copySize;
		outputSize -= copySize;
		blockOffset += copySize;
		if (blockOffset == FL_SHAKE256_BLOCK_SIZE)
		{
			FlShake256InternalPermute(context->state);
			blockOffset = 0;
		}
	}
	context->blockOffset = blockOffset;
}

#ifdef __cplusplus
}
#endif // __cplusplus
