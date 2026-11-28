/*
	Fixed-size block pool allocator by Santtu S. Nyman.

	Version history
		version 1.0.0 2026-11-28
			Initial version.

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

		A block pool hands out blocks of one fixed size from a buffer that the
		caller provides. The pool keeps its free blocks in a singly linked free
		list whose links are stored inside the free blocks themselves, so the
		only memory the pool needs besides the blocks is a small descriptor at
		the start of the buffer. Allocating and freeing a block both take
		constant time. The pool never allocates memory and never calls the
		operating system.

		The pool is not thread-safe. A pool must only be used by one thread at a
		time; callers that share a pool between threads must serialize access to
		it themselves. Different pools are fully independent, and the functions
		keep no global state.

		Memory layout of a pool buffer:

			[0 .. FL_BLOCK_POOL_HEADER_SIZE - 1]
				Pool descriptor (FlBlockPool) followed by padding.

			[FL_BLOCK_POOL_HEADER_SIZE .. FL_BLOCK_POOL_HEADER_SIZE + blockCount * stride - 1]
				blockCount blocks of stride bytes each, where stride is the
				requested block size rounded up to FL_BLOCK_POOL_ALIGNMENT.
*/

#ifndef FL_BLOCK_POOL_H
#define FL_BLOCK_POOL_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include "FlHRESULT.h"
#include "FlSAL.h"

// Alignment in bytes of the pool buffer and of every block of a pool.
#define FL_BLOCK_POOL_ALIGNMENT 0x10

// Size in bytes that a block of BLOCK_SIZE bytes occupies in a pool: BLOCK_SIZE
// rounded up to a multiple of FL_BLOCK_POOL_ALIGNMENT. This is also the number
// of bytes the caller may use in every block. The macro does not check for
// overflow; FlBlockPoolCreate does.
#define FL_BLOCK_POOL_BLOCK_STRIDE(BLOCK_SIZE) ((((size_t)(BLOCK_SIZE)) + ((size_t)FL_BLOCK_POOL_ALIGNMENT - 1)) & ~((size_t)FL_BLOCK_POOL_ALIGNMENT - 1))

// Pool descriptor located at the start of the pool buffer. The address of the
// pool buffer is the address of the pool.
//
// freeListHead is the first free block, or NULL when every block is allocated.
// The first pointer-sized bytes of each free block hold the address of the next
// free block, or NULL for the last one.
// blockSize is the block stride in bytes. It is the block size given to
// FlBlockPoolCreate rounded up to a multiple of FL_BLOCK_POOL_ALIGNMENT.
// blockCount is the total number of blocks in the pool.
//
// The fields must only be modified by the FlBlockPool functions.
typedef struct FlBlockPool
{
	void* freeListHead;
	size_t blockSize;
	size_t blockCount;
} FlBlockPool;

// Number of bytes from the start of the pool buffer to its first block. This is
// the size of FlBlockPool rounded up to FL_BLOCK_POOL_ALIGNMENT: 32 bytes on
// 64-bit targets and 16 bytes on 32-bit targets.
#define FL_BLOCK_POOL_HEADER_SIZE FL_BLOCK_POOL_BLOCK_STRIDE(sizeof(FlBlockPool))

// Size in bytes of the buffer that FlBlockPoolCreate requires for BLOCK_COUNT
// blocks of BLOCK_SIZE bytes. It can be evaluated at compile time to size a
// static buffer. The macro does not check for overflow; FlBlockPoolCreate does.
#define FL_BLOCK_POOL_REQUIRED_SIZE(BLOCK_SIZE, BLOCK_COUNT) (FL_BLOCK_POOL_HEADER_SIZE + FL_BLOCK_POOL_BLOCK_STRIDE(BLOCK_SIZE) * ((size_t)(BLOCK_COUNT)))

HRESULT FlBlockPoolCreate(_In_ size_t bufferSize, _Out_writes_bytes_opt_(bufferSize) _When_(bufferSize != 0, _Pre_notnull_) void* buffer, _In_ size_t blockSize, _In_ size_t blockCount, _Out_ size_t* requiredBufferSize);
/*
	Procedure:
			FlBlockPoolCreate

		Description:
			This procedure creates a pool of blockCount blocks of at least blockSize
			bytes inside the buffer provided by the caller. The pool descriptor is
			written to the start of the buffer and the blocks follow it. All blocks are
			linked into the free list of the pool in ascending address order, so the
			first allocations from a new pool are made at the lowest addresses.
			Linking the blocks takes time proportional to blockCount; after that,
			FlBlockPoolAllocate and FlBlockPoolFree take constant time.

			On success the buffer address is the pool. Convert it to FlBlockPool* and
			pass it to FlBlockPoolAllocate and FlBlockPoolFree. The caller keeps
			ownership of the buffer. The buffer must stay valid and must not be moved,
			copied over or otherwise modified while the pool is in use, except through
			the blocks allocated from the pool. There is no function to destroy a pool:
			when the pool and all of its blocks are no longer used, the caller can
			release or reuse the buffer.

			To determine the required buffer size, call this function with bufferSize
			set to 0 and buffer set to NULL. The function then returns
			HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and the required size in
			requiredBufferSize, after which the caller can allocate the buffer and call
			the function again. The required size can also be computed at compile time
			with FL_BLOCK_POOL_REQUIRED_SIZE.

			The function only writes to the buffer when it returns S_OK, and then only
			to its first requiredBufferSize bytes.

		Parameters:
			bufferSize:
				Size of the buffer in bytes. Bytes past the required size are not used.
				Pass 0 to query the required buffer size without creating a pool.

			buffer:
				Pointer to the buffer that receives the pool. Must be a multiple of
				FL_BLOCK_POOL_ALIGNMENT. Memory returned by the C runtime heap allocation
				functions meets this requirement on all supported targets.
				May be NULL when bufferSize is 0.

			blockSize:
				Minimum size in bytes of each block. Must not be 0. The value is rounded
				up to a multiple of FL_BLOCK_POOL_ALIGNMENT, and the rounded value is
				stored in the blockSize field of the pool.

			blockCount:
				Number of blocks in the pool. Must not be 0.

			requiredBufferSize:
				Pointer to a variable that receives the size in bytes of the buffer that
				the pool requires. It receives the required size when the function
				returns S_OK or HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), and 0 when
				the function fails for any other reason.
				Must not be NULL.

		Return:
			Returns S_OK if the pool was created in the buffer.
			Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if bufferSize is smaller
			than the required buffer size. This includes every call made with bufferSize
			set to 0.
			Returns E_INVALIDARG if requiredBufferSize is NULL, if buffer is NULL and
			bufferSize is not 0, if buffer is not a multiple of FL_BLOCK_POOL_ALIGNMENT,
			if blockSize is 0 or if blockCount is 0.
			Returns E_OUTOFMEMORY if the required buffer size is too large to be
			represented in a size_t.
*/

_Ret_maybenull_ _Post_writable_byte_size_(pool->blockSize) DECLSPEC_ALLOCATOR void* FlBlockPoolAllocate(_Inout_ FlBlockPool* pool);
/*
	Procedure:
			FlBlockPoolAllocate

		Description:
			Allocates a block from the given pool by removing the first block from the
			free list of the pool. The function takes constant time.
			The returned pointer is a multiple of FL_BLOCK_POOL_ALIGNMENT and the caller
			may use pool->blockSize bytes of the block, which is the block size given
			to FlBlockPoolCreate rounded up to a multiple of FL_BLOCK_POOL_ALIGNMENT.
			The contents of the block are unspecified.
			Blocks that were freed are reused in last in, first out order: the block
			freed most recently is allocated next.
			The block can be freed using FlBlockPoolFree.
			The function is not thread-safe. It must not be called concurrently with
			any other function on the same pool.

		Parameters:
			pool:
				The pool, which is the buffer address of a successful call to
				FlBlockPoolCreate.

		Return:
			If the function succeeds, the return value is a pointer to the allocated
			block. If every block of the pool is allocated, the return value is NULL.
*/

void FlBlockPoolFree(_Inout_ FlBlockPool* pool, _Pre_maybenull_ _Post_invalid_ void* block);
/*
	Procedure:
			FlBlockPoolFree

		Description:
			Frees a block previously allocated from the given pool by adding it to the
			front of the free list of the pool. The function takes constant time.
			If block is NULL the function returns without performing any action.
			The block must have been returned by FlBlockPoolAllocate for the same pool
			and must not have been freed since. Debug builds assert that the block is
			one of the blocks of the pool. Release builds do not check the block, so
			freeing a pointer that is not a block of the pool corrupts the pool.
			Freeing a block twice is not detected and corrupts the pool.
			After this call the block must not be accessed.
			The function is not thread-safe. It must not be called concurrently with
			any other function on the same pool.

		Parameters:
			pool:
				The pool, which is the buffer address of a successful call to
				FlBlockPoolCreate.

			block:
				A pointer to the block to be freed. May be NULL.

		Return:
			void.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_BLOCK_POOL_H
