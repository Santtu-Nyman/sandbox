/*
	Public domain SHA-384 implementation (FIPS 180-4).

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

#ifndef FL_SHA384_H
#define FL_SHA384_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include "FlSAL.h"

// The size of a SHA-384 digest in bytes.
#define FL_SHA384_DIGEST_SIZE 48

// The size of the SHA-384 message block in bytes. The input is processed in
// blocks of this size. HMAC-SHA-384 also uses this as its key block size.
#define FL_SHA384_BLOCK_SIZE 128

// SHA-384 calculation context. This is a plain data structure that the caller
// allocates. Its members are internal to the implementation and must not be
// accessed by the caller.
typedef struct
{
	// The total number of input bytes processed so far.
	uint64_t size;
	// The intermediate hash value H(i).
	uint64_t state[8];
	// The bytes of a partial input block that have not been processed yet.
	uint8_t input[FL_SHA384_BLOCK_SIZE];
} FlSha384Context;

void FlSha384CreateHash(_Out_ FlSha384Context* context);
/*
	Procedure:
		FlSha384CreateHash

	Description:
		This procedure initializes a SHA-384 calculation context for a new hash
		calculation.

		The contents of the context before initialization are ignored and
		completely overwritten, so the context does not need to be zeroed
		first. A context that has been finished with FlSha384FinishHash can be
		initialized again with this procedure and used for a new calculation.

		Each context holds the whole state of one calculation. Any number of
		calculations can be in progress at the same time, each in its own
		context, and they do not affect each other.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the SHA-384 calculation context to initialize. This
			parameter must not be NULL.
*/

void FlSha384HashData(_Inout_ FlSha384Context* context, _In_ size_t inputSize, _In_reads_bytes_(inputSize) const void* inputData);
/*
	Procedure:
		FlSha384HashData

	Description:
		This procedure processes the next chunk of input data of a SHA-384
		calculation.

		The input of a calculation can be given in any number of chunks of any
		size by calling this procedure repeatedly with the chunks in order. The
		digest depends only on the concatenation of the chunks and not on how
		the input is split into chunks. A chunk of zero bytes has no effect.

		The input data does not need to be aligned. The procedure does not
		modify the input data and does not keep a pointer to it after it
		returns.

		The total size of the input of one calculation must not exceed
		2^64 - 1 bytes. SHA-384 itself accepts inputs of up to 2^128 - 1 bits,
		but this implementation counts the input in bytes with a 64-bit
		counter. The counter would only wrap after 16 exabytes of input, so in
		practice every input that can be processed is within the limit.

		The context must have been initialized with FlSha384CreateHash and not
		finished with FlSha384FinishHash since.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the initialized SHA-384 calculation context. This
			parameter must not be NULL.

		inputSize:
			The size of the input data chunk in bytes. The value may be zero.

		inputData:
			Pointer to the input data chunk. The pointer must point to at
			least inputSize readable bytes. When inputSize is zero the
			procedure does not read through this pointer.
*/

void FlSha384FinishHash(_Inout_ FlSha384Context* context, _Out_writes_bytes_all_(FL_SHA384_DIGEST_SIZE) void* digest);
/*
	Procedure:
		FlSha384FinishHash

	Description:
		This procedure completes a SHA-384 calculation and writes the digest of
		all the input processed with the context.

		Calling this procedure directly after FlSha384CreateHash gives the
		digest of empty input.

		The digest is written as the 48 bytes of the SHA-384 hash value in the
		byte order defined by FIPS 180-4, which is the order in which the
		digest is normally printed as a hexadecimal string. It consists of the
		first six 64-bit words of the final internal hash value. SHA-384 uses
		a different initial hash value than SHA-512, so a SHA-384 digest is
		not the beginning of the SHA-512 digest of the same input.

		After this procedure returns, the context is no longer valid for
		FlSha384HashData or FlSha384FinishHash. It can be initialized again
		with FlSha384CreateHash and used for a new calculation.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the initialized SHA-384 calculation context. This
			parameter must not be NULL.

		digest:
			Pointer to a buffer that receives the digest. The buffer must be at
			least FL_SHA384_DIGEST_SIZE (48) bytes long. The procedure writes
			exactly FL_SHA384_DIGEST_SIZE bytes to the buffer. The buffer does
			not need to be aligned.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_SHA384_H
