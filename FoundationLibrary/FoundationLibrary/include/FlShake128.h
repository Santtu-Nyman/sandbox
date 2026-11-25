/*
	Public domain SHAKE128 implementation (FIPS 202).

	Version history
		version 1.0.0 2026-11-21
			Initial public version.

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
*/

#ifndef FL_SHAKE128_H
#define FL_SHAKE128_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include "FlSAL.h"

// The size of the SHAKE128 block in bytes. This is the rate of the sponge
// construction, 1600 - 2 * 128 bits. The input is absorbed and the output is
// squeezed in blocks of this size.
#define FL_SHAKE128_BLOCK_SIZE 168

// SHAKE128 calculation context. This is a plain data structure that the caller
// allocates. Its members are internal to the implementation and must not be
// accessed by the caller.
typedef struct
{
	// The Keccak-f[1600] state. Lane (x, y) is at index x + 5 * y, and the
	// bytes of each lane are in little-endian order.
	uint64_t state[25];
	// Before FlShake128FinishInput, the number of bytes of the current input
	// block that have already been XORed into the state. After it, the number
	// of bytes of the current output block that have already been read.
	// Always less than FL_SHAKE128_BLOCK_SIZE.
	size_t blockOffset;
	// Zero while input is being hashed, nonzero after FlShake128FinishInput.
	uint32_t inputFinished;
} FlShake128Context;

void FlShake128CreateHash(_Out_ FlShake128Context* context);
/*
	Procedure:
		FlShake128CreateHash

	Description:
		This procedure initializes a SHAKE128 calculation context for a new
		calculation.

		SHAKE128 is an extendable-output function (XOF). A calculation has two
		phases. First the input is given with FlShake128HashData, then
		FlShake128FinishInput ends the input, and after that any amount of
		output is read with FlShake128ReadOutput.

		The contents of the context before initialization are ignored and
		completely overwritten, so the context does not need to be zeroed
		first. A context can be initialized again with this procedure at any
		time and used for a new calculation.

		Each context holds the whole state of one calculation. Any number of
		calculations can be in progress at the same time, each in its own
		context, and they do not affect each other.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the SHAKE128 calculation context to initialize. This
			parameter must not be NULL.
*/

void FlShake128HashData(_Inout_ FlShake128Context* context, _In_ size_t inputSize, _In_reads_bytes_(inputSize) const void* inputData);
/*
	Procedure:
		FlShake128HashData

	Description:
		This procedure processes the next chunk of input data of a SHAKE128
		calculation.

		The input of a calculation can be given in any number of chunks of any
		size by calling this procedure repeatedly with the chunks in order. The
		output depends only on the concatenation of the chunks and not on how
		the input is split into chunks. A chunk of zero bytes has no effect.

		The input data does not need to be aligned. The procedure does not
		modify the input data and does not keep a pointer to it after it
		returns.

		The total size of the input of one calculation is not limited. SHAKE128
		does not encode the length of the input in the padding, so the context
		does not count the input bytes.

		The context must have been initialized with FlShake128CreateHash, and
		FlShake128FinishInput must not have been called for it since. Input
		can not be added once the input has been finished.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the initialized SHAKE128 calculation context. This
			parameter must not be NULL.

		inputSize:
			The size of the input data chunk in bytes. The value may be zero.

		inputData:
			Pointer to the input data chunk. The pointer must point to at
			least inputSize readable bytes. When inputSize is zero the
			procedure does not read through this pointer.
*/

void FlShake128FinishInput(_Inout_ FlShake128Context* context);
/*
	Procedure:
		FlShake128FinishInput

	Description:
		This procedure ends the input of a SHAKE128 calculation and prepares
		the context for reading the output with FlShake128ReadOutput.

		The procedure appends the SHAKE domain suffix and the padding defined
		by FIPS 202 to the input processed with the context. It does not
		write any output. Calling this procedure directly after
		FlShake128CreateHash ends an empty input.

		The procedure must be called exactly once per calculation, after the
		last FlShake128HashData call and before the first FlShake128ReadOutput
		call. After it, the context is no longer valid for FlShake128HashData
		or FlShake128FinishInput, until it is initialized again with
		FlShake128CreateHash.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the initialized SHAKE128 calculation context. This
			parameter must not be NULL.
*/

void FlShake128ReadOutput(_Inout_ FlShake128Context* context, _In_ size_t outputSize, _Out_writes_bytes_all_(outputSize) void* outputData);
/*
	Procedure:
		FlShake128ReadOutput

	Description:
		This procedure writes the next bytes of the output of a SHAKE128
		calculation.

		The output of SHAKE128 is a stream of bytes of unlimited length. The
		stream can be read in any number of parts of any size by calling this
		procedure repeatedly. Each call continues where the previous call
		ended, so the concatenation of all parts read depends only on their
		total size and not on how the reads are split. For the same input, a
		shorter output is a prefix of a longer output. A read of zero bytes
		has no effect.

		The output is written in the byte order defined by FIPS 202, which is
		the order in which it is normally printed as a hexadecimal string.

		SHAKE128 output of d bits gives min(d / 2, 128) bits of collision
		resistance and min(d, 128) bits of preimage resistance, so 32 bytes of
		output give the full 128-bit security level. For the same input,
		SHAKE128 and SHAKE256 outputs are unrelated; neither is a prefix of the
		other.

		The context must have been finished with FlShake128FinishInput. It
		stays valid for further reads until it is initialized again with
		FlShake128CreateHash.

		The output buffer does not need to be aligned. The procedure does not
		allocate memory, does not read or modify any global state and is
		reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the SHAKE128 calculation context that has been finished
			with FlShake128FinishInput. This parameter must not be NULL.

		outputSize:
			The number of output bytes to write. The value may be zero. The
			value is not limited.

		outputData:
			Pointer to a buffer that receives the output. The buffer must be at
			least outputSize bytes long. The procedure writes exactly
			outputSize bytes to the buffer. When outputSize is zero the
			procedure does not write through this pointer.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_SHAKE128_H
