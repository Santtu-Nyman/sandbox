/*
	Public domain SHA-512 implementation (FIPS 180-4).

	Version history
		version 1.0.0 2026-11-19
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

#ifndef FL_SHA512_H
#define FL_SHA512_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include "FlSAL.h"

// The size of a SHA-512 digest in bytes.
#define FL_SHA512_DIGEST_SIZE 64

// The size of the SHA-512 message block in bytes. The input is processed in
// blocks of this size. HMAC-SHA-512 also uses this as its key block size.
#define FL_SHA512_BLOCK_SIZE 128

// SHA-512 calculation context. This is a plain data structure that the caller
// allocates. Its members are internal to the implementation and must not be
// accessed by the caller.
typedef struct
{
	// The total number of input bytes processed so far.
	uint64_t size;
	// The intermediate hash value H(i).
	uint64_t state[8];
	// The bytes of a partial input block that have not been processed yet.
	uint8_t input[FL_SHA512_BLOCK_SIZE];
} FlSha512Context;

void FlSha512CreateHash(_Out_ FlSha512Context* context);
/*
	Procedure:
		FlSha512CreateHash

	Description:
		This procedure initializes a SHA-512 calculation context for a new hash
		calculation.

		The contents of the context before initialization are ignored and
		completely overwritten, so the context does not need to be zeroed
		first. A context that has been finished with FlSha512FinishHash can be
		initialized again with this procedure and used for a new calculation.

		Each context holds the whole state of one calculation. Any number of
		calculations can be in progress at the same time, each in its own
		context, and they do not affect each other.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the SHA-512 calculation context to initialize. This
			parameter must not be NULL.
*/

void FlSha512HashData(_Inout_ FlSha512Context* context, _In_ size_t inputSize, _In_reads_bytes_(inputSize) const void* inputData);
/*
	Procedure:
		FlSha512HashData

	Description:
		This procedure processes the next chunk of input data of a SHA-512
		calculation.

		The input of a calculation can be given in any number of chunks of any
		size by calling this procedure repeatedly with the chunks in order. The
		digest depends only on the concatenation of the chunks and not on how
		the input is split into chunks. A chunk of zero bytes has no effect.

		The input data does not need to be aligned. The procedure does not
		modify the input data and does not keep a pointer to it after it
		returns.

		The total size of the input of one calculation must not exceed
		2^64 - 1 bytes. SHA-512 itself accepts inputs of up to 2^128 - 1 bits,
		but this implementation counts the input in bytes with a 64-bit
		counter. The counter would only wrap after 16 exabytes of input, so in
		practice every input that can be processed is within the limit.

		The context must have been initialized with FlSha512CreateHash and not
		finished with FlSha512FinishHash since.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the initialized SHA-512 calculation context. This
			parameter must not be NULL.

		inputSize:
			The size of the input data chunk in bytes. The value may be zero.

		inputData:
			Pointer to the input data chunk. The pointer must point to at
			least inputSize readable bytes. When inputSize is zero the
			procedure does not read through this pointer.
*/

void FlSha512FinishHash(_Inout_ FlSha512Context* context, _Out_writes_bytes_all_(FL_SHA512_DIGEST_SIZE) void* digest);
/*
	Procedure:
		FlSha512FinishHash

	Description:
		This procedure completes a SHA-512 calculation and writes the digest of
		all the input processed with the context.

		Calling this procedure directly after FlSha512CreateHash gives the
		digest of empty input.

		The digest is written as the 64 bytes of the SHA-512 hash value in the
		byte order defined by FIPS 180-4, which is the order in which the
		digest is normally printed as a hexadecimal string.

		After this procedure returns, the context is no longer valid for
		FlSha512HashData or FlSha512FinishHash. It can be initialized again
		with FlSha512CreateHash and used for a new calculation.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the initialized SHA-512 calculation context. This
			parameter must not be NULL.

		digest:
			Pointer to a buffer that receives the digest. The buffer must be at
			least FL_SHA512_DIGEST_SIZE (64) bytes long. The procedure writes
			exactly FL_SHA512_DIGEST_SIZE bytes to the buffer. The buffer does
			not need to be aligned.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_SHA512_H
