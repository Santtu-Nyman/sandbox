/*
	Fixed-size block pool allocator by Santtu S. Nyman.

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

		The free list is intrusive: the first pointer-sized bytes of a free block
		hold the address of the next free block, or NULL for the last one. Every
		block is at least FL_BLOCK_POOL_ALIGNMENT bytes, which always holds a
		pointer, so there is no minimum block size beyond 1 byte.

		The links are read and written with memcpy instead of through a pointer
		cast. The blocks live in memory that the caller provides and also uses for
		its own data, so accessing them as void* objects through a cast would
		break the strict aliasing rules that GCC and Clang optimize by. A memcpy of
		a pointer compiles to a single move.

		The address of the first block is derived from the pool address, so the
		descriptor does not store it.
*/

#include <assert.h>
#include <string.h>
#include <stdint.h>
#include "FlBlockPool.h"

// Fails compilation when condition is zero. name must be unique in this file.
#define FL_BLOCK_POOL_STATIC_ASSERT(condition, name) typedef char name[(condition) ? 1 : -1]

// The stride rounding requires a power of 2 alignment.
FL_BLOCK_POOL_STATIC_ASSERT((FL_BLOCK_POOL_ALIGNMENT & (FL_BLOCK_POOL_ALIGNMENT - 1)) == 0, FlBlockPoolAlignmentPowerOf2Check);
// The first block follows the descriptor and must be aligned like every other block.
FL_BLOCK_POOL_STATIC_ASSERT(FL_BLOCK_POOL_HEADER_SIZE >= sizeof(FlBlockPool), FlBlockPoolHeaderSizeCheck);
FL_BLOCK_POOL_STATIC_ASSERT((FL_BLOCK_POOL_HEADER_SIZE % FL_BLOCK_POOL_ALIGNMENT) == 0, FlBlockPoolHeaderAlignmentCheck);
// The smallest block must hold a free list link.
FL_BLOCK_POOL_STATIC_ASSERT(sizeof(void*) <= FL_BLOCK_POOL_ALIGNMENT, FlBlockPoolLinkSizeCheck);

// Largest block size that can be rounded up to FL_BLOCK_POOL_ALIGNMENT without overflow.
#define FL_BLOCK_POOL_MAX_BLOCK_SIZE (SIZE_MAX - ((size_t)FL_BLOCK_POOL_ALIGNMENT - 1))

#ifndef NDEBUG
// Returns non-zero if block is the address of one of the blocks of the pool, zero otherwise.
// Only used by assertions.
static int FlBlockPoolInternalIsPoolBlock(_In_ const FlBlockPool* pool, _In_ const void* block)
{
	uintptr_t firstBlockAddress = (uintptr_t)pool + FL_BLOCK_POOL_HEADER_SIZE;
	uintptr_t blockAddress = (uintptr_t)block;
	if (blockAddress < firstBlockAddress)
	{
		return 0;
	}
	uintptr_t blockOffset = blockAddress - firstBlockAddress;
	return ((blockOffset / pool->blockSize) < pool->blockCount) && ((blockOffset % pool->blockSize) == 0);
}
#endif // !NDEBUG

HRESULT FlBlockPoolCreate(_In_ size_t bufferSize, _Out_writes_bytes_opt_(bufferSize) _When_(bufferSize != 0, _Pre_notnull_) void* buffer, _In_ size_t blockSize, _In_ size_t blockCount, _Out_ size_t* requiredBufferSize)
{
	if (requiredBufferSize == NULL)
	{
		return E_INVALIDARG;
	}
	*requiredBufferSize = 0;

	if ((buffer == NULL && bufferSize != 0) ||
		(((uintptr_t)buffer & ((uintptr_t)FL_BLOCK_POOL_ALIGNMENT - 1)) != 0) ||
		blockSize == 0 ||
		blockCount == 0)
	{
		return E_INVALIDARG;
	}

	if (blockSize > FL_BLOCK_POOL_MAX_BLOCK_SIZE)
	{
		return E_OUTOFMEMORY;
	}
	size_t blockStride = FL_BLOCK_POOL_BLOCK_STRIDE(blockSize);
	if (blockStride > ((SIZE_MAX - FL_BLOCK_POOL_HEADER_SIZE) / blockCount))
	{
		return E_OUTOFMEMORY;
	}
	size_t requiredSize = FL_BLOCK_POOL_HEADER_SIZE + (blockStride * blockCount);

	*requiredBufferSize = requiredSize;
	if (bufferSize < requiredSize)
	{
		return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
	}

	// bufferSize is at least requiredSize, which is never 0, so buffer is not NULL here.
	assert(buffer != NULL);

	// Link every block to the block after it. The last block ends the list.
	uint8_t* firstBlock = (uint8_t*)buffer + FL_BLOCK_POOL_HEADER_SIZE;
	uint8_t* block = firstBlock;
	for (size_t n = blockCount - 1, i = 0; i < n; i++)
	{
		void* nextBlock = (void*)(block + blockStride);
		*(void**)block = nextBlock;
		block += blockStride;
	}
	void* endOfList = NULL;
	*(void**)block = endOfList;

	FlBlockPool* pool = (FlBlockPool*)buffer;
	pool->freeListHead = (void*)firstBlock;
	pool->blockSize = blockStride;
	pool->blockCount = blockCount;
	return S_OK;
}

_Ret_maybenull_ _Post_writable_byte_size_(pool->blockSize) DECLSPEC_ALLOCATOR void* FlBlockPoolAllocate(_Inout_ FlBlockPool* pool)
{
	assert(pool != NULL);

	void* block = pool->freeListHead;
	if (block == NULL)
	{
		return NULL;
	}
	assert(FlBlockPoolInternalIsPoolBlock(pool, block));

	void* nextBlock = *(void**)block;
	// A link that is not NULL or a block of the pool means that a freed block was written to.
	assert(nextBlock == NULL || FlBlockPoolInternalIsPoolBlock(pool, nextBlock));

	pool->freeListHead = nextBlock;
	return block;
}

void FlBlockPoolFree(_Inout_ FlBlockPool* pool, _Pre_maybenull_ _Post_invalid_ void* block)
{
	assert(pool != NULL);

	if (block == NULL)
	{
		return;
	}
	assert(FlBlockPoolInternalIsPoolBlock(pool, block));

	void* nextBlock = pool->freeListHead;
	*(void**)block = nextBlock;
	pool->freeListHead = block;
}
