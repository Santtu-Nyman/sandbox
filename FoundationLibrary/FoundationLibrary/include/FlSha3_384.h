/*
	Public domain SHA3-384 implementation (FIPS 202).

	Version history
		version 1.0.0 2026-11-20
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

#ifndef FL_SHA3_384_H
#define FL_SHA3_384_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include "FlSAL.h"

// The size of a SHA3-384 digest in bytes.
#define FL_SHA3_384_DIGEST_SIZE 48

// The size of the SHA3-384 message block in bytes. This is the rate of the
// sponge construction, 1600 - 2 * 384 bits. The input is processed in blocks
// of this size. HMAC-SHA3-384 also uses this as its key block size.
#define FL_SHA3_384_BLOCK_SIZE 104

// SHA3-384 calculation context. This is a plain data structure that the caller
// allocates. Its members are internal to the implementation and must not be
// accessed by the caller.
typedef struct
{
	// The Keccak-f[1600] state. Lane (x, y) is at index x + 5 * y, and the
	// bytes of each lane are in little-endian order.
	uint64_t state[25];
	// The number of bytes of the current block that have already been XORed
	// into the state. Always less than FL_SHA3_384_BLOCK_SIZE.
	size_t blockOffset;
} FlSha3_384Context;

void FlSha3_384CreateHash(_Out_ FlSha3_384Context* context);
/*
	Procedure:
		FlSha3_384CreateHash

	Description:
		This procedure initializes a SHA3-384 calculation context for a new
		hash calculation.

		The contents of the context before initialization are ignored and
		completely overwritten, so the context does not need to be zeroed
		first. A context that has been finished with FlSha3_384FinishHash can
		be initialized again with this procedure and used for a new
		calculation.

		Each context holds the whole state of one calculation. Any number of
		calculations can be in progress at the same time, each in its own
		context, and they do not affect each other.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the SHA3-384 calculation context to initialize. This
			parameter must not be NULL.
*/

void FlSha3_384HashData(_Inout_ FlSha3_384Context* context, _In_ size_t inputSize, _In_reads_bytes_(inputSize) const void* inputData);
/*
	Procedure:
		FlSha3_384HashData

	Description:
		This procedure processes the next chunk of input data of a SHA3-384
		calculation.

		The input of a calculation can be given in any number of chunks of any
		size by calling this procedure repeatedly with the chunks in order. The
		digest depends only on the concatenation of the chunks and not on how
		the input is split into chunks. A chunk of zero bytes has no effect.

		The input data does not need to be aligned. The procedure does not
		modify the input data and does not keep a pointer to it after it
		returns.

		The total size of the input of one calculation is not limited. Unlike
		SHA-2, SHA-3 does not encode the length of the input in the padding,
		so the context does not count the input bytes.

		The context must have been initialized with FlSha3_384CreateHash and
		not finished with FlSha3_384FinishHash since.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the initialized SHA3-384 calculation context. This
			parameter must not be NULL.

		inputSize:
			The size of the input data chunk in bytes. The value may be zero.

		inputData:
			Pointer to the input data chunk. The pointer must point to at
			least inputSize readable bytes. When inputSize is zero the
			procedure does not read through this pointer.
*/

void FlSha3_384FinishHash(_Inout_ FlSha3_384Context* context, _Out_writes_bytes_all_(FL_SHA3_384_DIGEST_SIZE) void* digest);
/*
	Procedure:
		FlSha3_384FinishHash

	Description:
		This procedure completes a SHA3-384 calculation and writes the digest
		of all the input processed with the context.

		Calling this procedure directly after FlSha3_384CreateHash gives the
		digest of empty input.

		The digest is written as the first 48 bytes of the output of the
		sponge in the byte order defined by FIPS 202, which is the order in
		which the digest is normally printed as a hexadecimal string. SHA3-384
		uses a different rate than SHA3-512, so a SHA3-384 digest is not the
		beginning of the SHA3-512 digest of the same input.

		After this procedure returns, the context is no longer valid for
		FlSha3_384HashData or FlSha3_384FinishHash. It can be initialized
		again with FlSha3_384CreateHash and used for a new calculation.

		The procedure does not allocate memory, does not read or modify any
		global state and is reentrant. The procedure can not fail.

	Parameters:
		context:
			Pointer to the initialized SHA3-384 calculation context. This
			parameter must not be NULL.

		digest:
			Pointer to a buffer that receives the digest. The buffer must be at
			least FL_SHA3_384_DIGEST_SIZE (48) bytes long. The procedure
			writes exactly FL_SHA3_384_DIGEST_SIZE bytes to the buffer. The
			buffer does not need to be aligned.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_SHA3_384_H
