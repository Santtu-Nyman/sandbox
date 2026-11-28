/*
	Fixed-size block pool allocator unit tests by Santtu S. Nyman.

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

		Unit tests for FlBlockPoolCreate, FlBlockPoolAllocate and FlBlockPoolFree.

		Every pool is created in a buffer that is surrounded by guard bytes, and
		the guard bytes and the buffer are initialized to a known value. The
		tests check that failing calls leave the buffer untouched and that no
		call writes outside of the buffer.

		The assertions of FlBlockPoolFree for pointers that are not blocks of
		the pool can not be tested, because a failing assertion ends the test
		process.
*/

#include "FlUt.h"
#include "../include/FlBlockPool.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Number of guard bytes in front of and behind every test buffer. A multiple of FL_BLOCK_POOL_ALIGNMENT.
#define FL_BLOCK_POOL_UT_GUARD_SIZE ((size_t)0x40)

// Value of every guard byte and of every test buffer byte before the pool is created.
#define FL_BLOCK_POOL_UT_FILL_BYTE ((uint8_t)0xA5)

// Value stored in requiredBufferSize before a call, to detect whether the call wrote it.
#define FL_BLOCK_POOL_UT_UNWRITTEN_SIZE ((size_t)0x5A5A5A5A)

// Block counts of the exhaustion and reuse tests.
#define FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT ((size_t)64)
#define FL_BLOCK_POOL_UT_LIFO_BLOCK_COUNT ((size_t)8)

// Parameters of the randomized allocation test.
#define FL_BLOCK_POOL_UT_STRESS_BLOCK_SIZE ((size_t)72)
#define FL_BLOCK_POOL_UT_STRESS_BLOCK_STRIDE ((size_t)80)
#define FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT ((size_t)128)
#define FL_BLOCK_POOL_UT_STRESS_STEP_COUNT ((size_t)100000)
#define FL_BLOCK_POOL_UT_STRESS_PHASE_LENGTH ((size_t)1024)
#define FL_BLOCK_POOL_UT_STRESS_RANDOM_SEED 0x12345678u
#define FL_BLOCK_POOL_UT_LCG_MULTIPLIER 1664525u
#define FL_BLOCK_POOL_UT_LCG_INCREMENT 1013904223u

// Returned by FlBlockPoolUtBlockIndex for a pointer that is not a block of the pool.
#define FL_BLOCK_POOL_UT_NOT_A_BLOCK SIZE_MAX

// A test buffer surrounded by guard bytes. buffer is a multiple of FL_BLOCK_POOL_ALIGNMENT.
typedef struct FlBlockPoolUtMemory
{
	void* allocation;
	uint8_t* buffer;
	size_t bufferSize;
} FlBlockPoolUtMemory;

// Allocates a test buffer of bufferSize bytes with guard bytes on both sides and fills all of it with FL_BLOCK_POOL_UT_FILL_BYTE.
// Returns non-zero on success and zero if the memory can not be allocated.
static int FlBlockPoolUtMemoryCreate(_In_ size_t bufferSize, _Out_ FlBlockPoolUtMemory* memory)
{
	size_t guardedSize = FL_BLOCK_POOL_UT_GUARD_SIZE + bufferSize + FL_BLOCK_POOL_UT_GUARD_SIZE;
	void* allocation = malloc(((size_t)FL_BLOCK_POOL_ALIGNMENT - 1) + guardedSize);
	if (allocation == NULL)
	{
		memory->allocation = NULL;
		memory->buffer = NULL;
		memory->bufferSize = 0;
		return 0;
	}
	uintptr_t alignedAddress = ((uintptr_t)allocation + ((uintptr_t)FL_BLOCK_POOL_ALIGNMENT - 1)) & ~((uintptr_t)FL_BLOCK_POOL_ALIGNMENT - 1);
	uint8_t* guardedRegion = (uint8_t*)alignedAddress;
	memset(guardedRegion, FL_BLOCK_POOL_UT_FILL_BYTE, guardedSize);
	memory->allocation = allocation;
	memory->buffer = guardedRegion + FL_BLOCK_POOL_UT_GUARD_SIZE;
	memory->bufferSize = bufferSize;
	return 1;
}

static void FlBlockPoolUtMemoryDestroy(_Inout_ FlBlockPoolUtMemory* memory)
{
	free(memory->allocation);
	memory->allocation = NULL;
	memory->buffer = NULL;
	memory->bufferSize = 0;
}

// Returns non-zero if all size bytes are equal to value.
static int FlBlockPoolUtIsFilled(_In_reads_bytes_(size) const void* bytes, _In_ size_t size, _In_ uint8_t value)
{
	const uint8_t* byteArray = (const uint8_t*)bytes;
	for (size_t i = 0; i < size; i++)
	{
		if (byteArray[i] != value)
		{
			return 0;
		}
	}
	return 1;
}

// Returns non-zero if the guard bytes on both sides of the test buffer are unchanged.
static int FlBlockPoolUtGuardsIntact(_In_ const FlBlockPoolUtMemory* memory)
{
	return FlBlockPoolUtIsFilled(memory->buffer - FL_BLOCK_POOL_UT_GUARD_SIZE, FL_BLOCK_POOL_UT_GUARD_SIZE, FL_BLOCK_POOL_UT_FILL_BYTE) &&
		FlBlockPoolUtIsFilled(memory->buffer + memory->bufferSize, FL_BLOCK_POOL_UT_GUARD_SIZE, FL_BLOCK_POOL_UT_FILL_BYTE);
}

// Returns non-zero if neither the test buffer nor its guard bytes have been written.
static int FlBlockPoolUtMemoryUntouched(_In_ const FlBlockPoolUtMemory* memory)
{
	return FlBlockPoolUtIsFilled(memory->buffer - FL_BLOCK_POOL_UT_GUARD_SIZE, FL_BLOCK_POOL_UT_GUARD_SIZE + memory->bufferSize + FL_BLOCK_POOL_UT_GUARD_SIZE, FL_BLOCK_POOL_UT_FILL_BYTE);
}

// Returns the index of block in a pool created in buffer, or FL_BLOCK_POOL_UT_NOT_A_BLOCK if block is not on a block
// boundary of the pool, is outside of the pool, is not aligned to FL_BLOCK_POOL_ALIGNMENT or is NULL.
static size_t FlBlockPoolUtBlockIndex(_In_ const void* buffer, _In_ size_t blockStride, _In_ size_t blockCount, _In_opt_ const void* block)
{
	uintptr_t firstBlockAddress = (uintptr_t)buffer + FL_BLOCK_POOL_HEADER_SIZE;
	uintptr_t blockAddress = (uintptr_t)block;
	if (block == NULL || blockAddress < firstBlockAddress || (blockAddress & ((uintptr_t)FL_BLOCK_POOL_ALIGNMENT - 1)) != 0)
	{
		return FL_BLOCK_POOL_UT_NOT_A_BLOCK;
	}
	uintptr_t blockOffset = blockAddress - firstBlockAddress;
	if ((blockOffset % blockStride) != 0 || (blockOffset / blockStride) >= blockCount)
	{
		return FL_BLOCK_POOL_UT_NOT_A_BLOCK;
	}
	return (size_t)(blockOffset / blockStride);
}

// Advances the linear congruential generator state and returns the new state.
static uint32_t FlBlockPoolUtNextRandom(_Inout_ uint32_t* randomState)
{
	*randomState = (*randomState * FL_BLOCK_POOL_UT_LCG_MULTIPLIER) + FL_BLOCK_POOL_UT_LCG_INCREMENT;
	return *randomState;
}

// A size query with a NULL buffer must return ERROR_INSUFFICIENT_BUFFER and the required size.
static void FlBlockPoolUtSizeQuery(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	typedef struct FlBlockPoolUtSizeQueryCase
	{
		size_t blockSize;
		size_t blockCount;
		size_t expectedBlockBytes;
	} FlBlockPoolUtSizeQueryCase;
	static const FlBlockPoolUtSizeQueryCase queryCases[] =
	{
		{ 1, 1, 16 },
		{ 15, 2, 32 },
		{ 16, 1, 16 },
		{ 17, 3, 96 },
		{ 48, 100, 4800 },
		{ 4096, 4, 16384 }
	};

	FL_UT_CHECK(FL_BLOCK_POOL_HEADER_SIZE == ((sizeof(void*) == 8) ? (size_t)32 : (size_t)16), "FlBlockPoolUtSizeQuery_HeaderSize");

	int allQueriesCorrect = 1;
	for (size_t n = sizeof(queryCases) / sizeof(queryCases[0]), i = 0; i < n; i++)
	{
		size_t queryRequiredSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
		HRESULT queryResult = FlBlockPoolCreate(0, NULL, queryCases[i].blockSize, queryCases[i].blockCount, &queryRequiredSize);
		if (queryResult != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) ||
			queryRequiredSize != FL_BLOCK_POOL_HEADER_SIZE + queryCases[i].expectedBlockBytes ||
			queryRequiredSize != FL_BLOCK_POOL_REQUIRED_SIZE(queryCases[i].blockSize, queryCases[i].blockCount))
		{
			allQueriesCorrect = 0;
		}
	}
	FL_UT_CHECK(allQueriesCorrect, "FlBlockPoolUtSizeQuery_NullBuffer");

	// FL_BLOCK_POOL_REQUIRED_SIZE must be a constant expression that can size a static buffer.
	typedef uint8_t FlBlockPoolUtStaticBuffer[FL_BLOCK_POOL_REQUIRED_SIZE(24, 3)];
	FL_UT_CHECK(sizeof(FlBlockPoolUtStaticBuffer) == FL_BLOCK_POOL_HEADER_SIZE + 96, "FlBlockPoolUtSizeQuery_CompileTimeSize");

	// A non-NULL buffer with a size of zero is also a size query and must not be written.
	FlBlockPoolUtMemory memory;
	int memoryCreated = FlBlockPoolUtMemoryCreate(64, &memory);
	FL_UT_CHECK(memoryCreated, "FlBlockPoolUtSizeQuery_MemoryCreate");
	if (!memoryCreated)
	{
		return;
	}
	size_t requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	HRESULT result = FlBlockPoolCreate(0, memory.buffer, 16, 2, &requiredBufferSize);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "FlBlockPoolUtSizeQuery_ZeroSizeBuffer_Result");
	FL_UT_CHECK(requiredBufferSize == FL_BLOCK_POOL_HEADER_SIZE + 32, "FlBlockPoolUtSizeQuery_ZeroSizeBuffer_RequiredSize");
	FL_UT_CHECK(FlBlockPoolUtMemoryUntouched(&memory), "FlBlockPoolUtSizeQuery_ZeroSizeBuffer_Untouched");
	FlBlockPoolUtMemoryDestroy(&memory);
}

// The block size must be rounded up to a multiple of FL_BLOCK_POOL_ALIGNMENT.
static void FlBlockPoolUtStrideRounding(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t blockSizes[] = { 1, 8, 15, 16, 17, 31, 32, 33, 100 };
	static const size_t expectedStrides[] = { 16, 16, 16, 16, 32, 32, 32, 48, 112 };
	const size_t blockCount = 4;

	int allStridesCorrect = 1;
	int allMacroStridesCorrect = 1;
	int allGuardsIntact = 1;
	for (size_t n = sizeof(blockSizes) / sizeof(blockSizes[0]), i = 0; i < n; i++)
	{
		size_t expectedRequiredSize = FL_BLOCK_POOL_HEADER_SIZE + (expectedStrides[i] * blockCount);
		if (FL_BLOCK_POOL_BLOCK_STRIDE(blockSizes[i]) != expectedStrides[i])
		{
			allMacroStridesCorrect = 0;
		}

		FlBlockPoolUtMemory memory;
		if (!FlBlockPoolUtMemoryCreate(expectedRequiredSize, &memory))
		{
			allStridesCorrect = 0;
			continue;
		}
		size_t requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
		HRESULT result = FlBlockPoolCreate(memory.bufferSize, memory.buffer, blockSizes[i], blockCount, &requiredBufferSize);
		const FlBlockPool* pool = (const FlBlockPool*)memory.buffer;
		if (result != S_OK ||
			requiredBufferSize != expectedRequiredSize ||
			pool->blockSize != expectedStrides[i] ||
			pool->blockCount != blockCount ||
			pool->freeListHead != (void*)(memory.buffer + FL_BLOCK_POOL_HEADER_SIZE))
		{
			allStridesCorrect = 0;
		}
		if (!FlBlockPoolUtGuardsIntact(&memory))
		{
			allGuardsIntact = 0;
		}
		FlBlockPoolUtMemoryDestroy(&memory);
	}
	FL_UT_CHECK(allMacroStridesCorrect, "FlBlockPoolUtStrideRounding_Macro");
	FL_UT_CHECK(allStridesCorrect, "FlBlockPoolUtStrideRounding_Pool");
	FL_UT_CHECK(allGuardsIntact, "FlBlockPoolUtStrideRounding_Guards");
}

// Invalid arguments must return E_INVALIDARG, set the required size to 0 and leave the buffer untouched.
static void FlBlockPoolUtInvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t misalignments[] = { 1, 4, 8, 15 };
	const size_t bufferSize = 256;

	FlBlockPoolUtMemory memory;
	int memoryCreated = FlBlockPoolUtMemoryCreate(bufferSize, &memory);
	FL_UT_CHECK(memoryCreated, "FlBlockPoolUtInvalidArguments_MemoryCreate");
	if (!memoryCreated)
	{
		return;
	}

	// requiredBufferSize is NULL.
	FL_UT_CHECK(FlBlockPoolCreate(bufferSize, memory.buffer, 16, 4, NULL) == E_INVALIDARG, "FlBlockPoolUtInvalidArguments_NullRequiredSize");
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, 16, 4, NULL) == E_INVALIDARG, "FlBlockPoolUtInvalidArguments_NullRequiredSizeQuery");
	FL_UT_CHECK(FlBlockPoolUtMemoryUntouched(&memory), "FlBlockPoolUtInvalidArguments_NullRequiredSize_Untouched");

	// buffer is NULL and bufferSize is not 0.
	{
		size_t requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
		FL_UT_CHECK(FlBlockPoolCreate(bufferSize, NULL, 16, 4, &requiredBufferSize) == E_INVALIDARG, "FlBlockPoolUtInvalidArguments_NullBufferWithSize");
		FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtInvalidArguments_NullBufferWithSize_RequiredSize");
	}

	// blockSize is 0.
	{
		size_t requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
		FL_UT_CHECK(FlBlockPoolCreate(bufferSize, memory.buffer, 0, 4, &requiredBufferSize) == E_INVALIDARG, "FlBlockPoolUtInvalidArguments_ZeroBlockSize");
		FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtInvalidArguments_ZeroBlockSize_RequiredSize");
		requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
		FL_UT_CHECK(FlBlockPoolCreate(0, NULL, 0, 4, &requiredBufferSize) == E_INVALIDARG, "FlBlockPoolUtInvalidArguments_ZeroBlockSizeQuery");
		FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtInvalidArguments_ZeroBlockSizeQuery_RequiredSize");
	}

	// blockCount is 0.
	{
		size_t requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
		FL_UT_CHECK(FlBlockPoolCreate(bufferSize, memory.buffer, 16, 0, &requiredBufferSize) == E_INVALIDARG, "FlBlockPoolUtInvalidArguments_ZeroBlockCount");
		FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtInvalidArguments_ZeroBlockCount_RequiredSize");
		requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
		FL_UT_CHECK(FlBlockPoolCreate(0, NULL, 16, 0, &requiredBufferSize) == E_INVALIDARG, "FlBlockPoolUtInvalidArguments_ZeroBlockCountQuery");
		FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtInvalidArguments_ZeroBlockCountQuery_RequiredSize");
	}

	// blockSize and blockCount are both 0.
	{
		size_t requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
		FL_UT_CHECK(FlBlockPoolCreate(bufferSize, memory.buffer, 0, 0, &requiredBufferSize) == E_INVALIDARG, "FlBlockPoolUtInvalidArguments_ZeroBlockSizeAndCount");
		FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtInvalidArguments_ZeroBlockSizeAndCount_RequiredSize");
	}

	// buffer is not a multiple of FL_BLOCK_POOL_ALIGNMENT. The size would be sufficient for an aligned buffer.
	{
		int allMisalignmentsRejected = 1;
		for (size_t n = sizeof(misalignments) / sizeof(misalignments[0]), i = 0; i < n; i++)
		{
			size_t requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
			HRESULT result = FlBlockPoolCreate(bufferSize - FL_BLOCK_POOL_ALIGNMENT, memory.buffer + misalignments[i], 16, 4, &requiredBufferSize);
			if (result != E_INVALIDARG || requiredBufferSize != 0)
			{
				allMisalignmentsRejected = 0;
			}
		}
		FL_UT_CHECK(allMisalignmentsRejected, "FlBlockPoolUtInvalidArguments_MisalignedBuffer");
	}

	FL_UT_CHECK(FlBlockPoolUtMemoryUntouched(&memory), "FlBlockPoolUtInvalidArguments_Untouched");

	// Control: the same arguments with an aligned buffer succeed.
	{
		size_t requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
		HRESULT result = FlBlockPoolCreate(bufferSize - FL_BLOCK_POOL_ALIGNMENT, memory.buffer + FL_BLOCK_POOL_ALIGNMENT, 16, 4, &requiredBufferSize);
		FL_UT_CHECK(result == S_OK, "FlBlockPoolUtInvalidArguments_AlignedControl");
		FL_UT_CHECK(requiredBufferSize == FL_BLOCK_POOL_HEADER_SIZE + 64, "FlBlockPoolUtInvalidArguments_AlignedControl_RequiredSize");
		FL_UT_CHECK(FlBlockPoolUtGuardsIntact(&memory), "FlBlockPoolUtInvalidArguments_AlignedControl_Guards");
	}

	FlBlockPoolUtMemoryDestroy(&memory);
}

// A required size that does not fit in a size_t must return E_OUTOFMEMORY and set the required size to 0.
static void FlBlockPoolUtOverflow(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Largest block size whose stride still fits in a pool of one block.
	const size_t largestSingleBlockSize = SIZE_MAX - FL_BLOCK_POOL_HEADER_SIZE - ((size_t)FL_BLOCK_POOL_ALIGNMENT - 1);
	// Largest block counts that still fit for strides of 16 and 48 bytes.
	const size_t largestCountForStride16 = (SIZE_MAX - FL_BLOCK_POOL_HEADER_SIZE) / 16;
	const size_t largestCountForStride48 = (SIZE_MAX - FL_BLOCK_POOL_HEADER_SIZE) / 48;
	size_t requiredBufferSize;

	// The block size can not be rounded up.
	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, SIZE_MAX, 1, &requiredBufferSize) == E_OUTOFMEMORY, "FlBlockPoolUtOverflow_BlockSizeMax");
	FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtOverflow_BlockSizeMax_RequiredSize");

	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, SIZE_MAX - 14, 1, &requiredBufferSize) == E_OUTOFMEMORY, "FlBlockPoolUtOverflow_BlockSizeRounding");
	FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtOverflow_BlockSizeRounding_RequiredSize");

	// The block size can be rounded up, but the header does not fit next to it.
	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, SIZE_MAX - 15, 1, &requiredBufferSize) == E_OUTOFMEMORY, "FlBlockPoolUtOverflow_BlockSizeHeader");
	FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtOverflow_BlockSizeHeader_RequiredSize");

	// The largest single block that fits, and one byte more.
	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, largestSingleBlockSize, 1, &requiredBufferSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "FlBlockPoolUtOverflow_LargestBlock");
	FL_UT_CHECK(requiredBufferSize == SIZE_MAX - ((size_t)FL_BLOCK_POOL_ALIGNMENT - 1), "FlBlockPoolUtOverflow_LargestBlock_RequiredSize");

	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, largestSingleBlockSize + 1, 1, &requiredBufferSize) == E_OUTOFMEMORY, "FlBlockPoolUtOverflow_LargestBlockPlusOne");
	FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtOverflow_LargestBlockPlusOne_RequiredSize");

	// The block count is too large.
	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, 16, SIZE_MAX, &requiredBufferSize) == E_OUTOFMEMORY, "FlBlockPoolUtOverflow_BlockCountMax");
	FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtOverflow_BlockCountMax_RequiredSize");

	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, SIZE_MAX, SIZE_MAX, &requiredBufferSize) == E_OUTOFMEMORY, "FlBlockPoolUtOverflow_BothMax");
	FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtOverflow_BothMax_RequiredSize");

	// The largest block counts that fit, and one block more.
	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, 16, largestCountForStride16, &requiredBufferSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "FlBlockPoolUtOverflow_LargestCount16");
	FL_UT_CHECK(requiredBufferSize == FL_BLOCK_POOL_HEADER_SIZE + (16 * largestCountForStride16), "FlBlockPoolUtOverflow_LargestCount16_RequiredSize");

	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, 16, largestCountForStride16 + 1, &requiredBufferSize) == E_OUTOFMEMORY, "FlBlockPoolUtOverflow_LargestCount16PlusOne");
	FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtOverflow_LargestCount16PlusOne_RequiredSize");

	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, 33, largestCountForStride48, &requiredBufferSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "FlBlockPoolUtOverflow_LargestCount48");
	FL_UT_CHECK(requiredBufferSize == FL_BLOCK_POOL_HEADER_SIZE + (48 * largestCountForStride48), "FlBlockPoolUtOverflow_LargestCount48_RequiredSize");

	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(0, NULL, 33, largestCountForStride48 + 1, &requiredBufferSize) == E_OUTOFMEMORY, "FlBlockPoolUtOverflow_LargestCount48PlusOne");
	FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtOverflow_LargestCount48PlusOne_RequiredSize");

	// An overflowing request must not write to a real buffer.
	FlBlockPoolUtMemory memory;
	int memoryCreated = FlBlockPoolUtMemoryCreate(256, &memory);
	FL_UT_CHECK(memoryCreated, "FlBlockPoolUtOverflow_MemoryCreate");
	if (!memoryCreated)
	{
		return;
	}
	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	FL_UT_CHECK(FlBlockPoolCreate(memory.bufferSize, memory.buffer, SIZE_MAX, 1, &requiredBufferSize) == E_OUTOFMEMORY, "FlBlockPoolUtOverflow_RealBuffer");
	FL_UT_CHECK(requiredBufferSize == 0, "FlBlockPoolUtOverflow_RealBuffer_RequiredSize");
	FL_UT_CHECK(FlBlockPoolUtMemoryUntouched(&memory), "FlBlockPoolUtOverflow_RealBuffer_Untouched");
	FlBlockPoolUtMemoryDestroy(&memory);
}

// A buffer one byte too small must be rejected untouched, and an exact or larger buffer must be accepted
// without writing past the required size.
static void FlBlockPoolUtBufferSizeEdges(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const size_t blockSize = 24;
	const size_t blockCount = 5;
	const size_t extraSize = 100;
	const size_t requiredSize = FL_BLOCK_POOL_HEADER_SIZE + (32 * 5);

	FlBlockPoolUtMemory largeMemory;
	int largeMemoryCreated = FlBlockPoolUtMemoryCreate(requiredSize + extraSize, &largeMemory);
	FL_UT_CHECK(largeMemoryCreated, "FlBlockPoolUtBufferSizeEdges_LargeMemoryCreate");
	if (!largeMemoryCreated)
	{
		return;
	}

	// One byte too small.
	size_t requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	HRESULT result = FlBlockPoolCreate(requiredSize - 1, largeMemory.buffer, blockSize, blockCount, &requiredBufferSize);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "FlBlockPoolUtBufferSizeEdges_OneByteShort");
	FL_UT_CHECK(requiredBufferSize == requiredSize, "FlBlockPoolUtBufferSizeEdges_OneByteShort_RequiredSize");
	FL_UT_CHECK(FlBlockPoolUtMemoryUntouched(&largeMemory), "FlBlockPoolUtBufferSizeEdges_OneByteShort_Untouched");

	// Larger than required. The bytes past the required size must not be written.
	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	result = FlBlockPoolCreate(largeMemory.bufferSize, largeMemory.buffer, blockSize, blockCount, &requiredBufferSize);
	FL_UT_CHECK(result == S_OK, "FlBlockPoolUtBufferSizeEdges_Larger");
	FL_UT_CHECK(requiredBufferSize == requiredSize, "FlBlockPoolUtBufferSizeEdges_Larger_RequiredSize");
	FL_UT_CHECK(FlBlockPoolUtIsFilled(largeMemory.buffer + requiredSize, extraSize, FL_BLOCK_POOL_UT_FILL_BYTE), "FlBlockPoolUtBufferSizeEdges_Larger_TailUntouched");
	FL_UT_CHECK(FlBlockPoolUtGuardsIntact(&largeMemory), "FlBlockPoolUtBufferSizeEdges_Larger_Guards");
	FlBlockPoolUtMemoryDestroy(&largeMemory);

	// Exactly the required size.
	FlBlockPoolUtMemory exactMemory;
	int exactMemoryCreated = FlBlockPoolUtMemoryCreate(requiredSize, &exactMemory);
	FL_UT_CHECK(exactMemoryCreated, "FlBlockPoolUtBufferSizeEdges_ExactMemoryCreate");
	if (!exactMemoryCreated)
	{
		return;
	}
	requiredBufferSize = FL_BLOCK_POOL_UT_UNWRITTEN_SIZE;
	result = FlBlockPoolCreate(exactMemory.bufferSize, exactMemory.buffer, blockSize, blockCount, &requiredBufferSize);
	FL_UT_CHECK(result == S_OK, "FlBlockPoolUtBufferSizeEdges_Exact");
	FL_UT_CHECK(requiredBufferSize == requiredSize, "FlBlockPoolUtBufferSizeEdges_Exact_RequiredSize");
	FL_UT_CHECK(FlBlockPoolUtGuardsIntact(&exactMemory), "FlBlockPoolUtBufferSizeEdges_Exact_Guards");
	FlBlockPoolUtMemoryDestroy(&exactMemory);
}

// Allocating every block must return distinct, aligned blocks of the pool in ascending address order, and then NULL.
// Every byte of every block must be usable without disturbing the other blocks, the pool or the guard bytes.
static void FlBlockPoolUtExhaustPool(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const size_t blockSize = 40;
	const size_t blockStride = 48;

	FlBlockPoolUtMemory memory;
	int memoryCreated = FlBlockPoolUtMemoryCreate(FL_BLOCK_POOL_REQUIRED_SIZE(40, FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT), &memory);
	FL_UT_CHECK(memoryCreated, "FlBlockPoolUtExhaustPool_MemoryCreate");
	if (!memoryCreated)
	{
		return;
	}
	size_t requiredBufferSize;
	HRESULT result = FlBlockPoolCreate(memory.bufferSize, memory.buffer, blockSize, FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT, &requiredBufferSize);
	FL_UT_CHECK(result == S_OK, "FlBlockPoolUtExhaustPool_Create");
	if (result != S_OK)
	{
		FlBlockPoolUtMemoryDestroy(&memory);
		return;
	}
	FlBlockPool* pool = (FlBlockPool*)memory.buffer;

	void* blocks[FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT];
	uint8_t blockSeen[FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT];
	memset(blockSeen, 0, sizeof(blockSeen));
	int allBlocksValid = 1;
	int allBlocksAscending = 1;
	for (size_t i = 0; i < FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT; i++)
	{
		blocks[i] = FlBlockPoolAllocate(pool);
		size_t blockIndex = FlBlockPoolUtBlockIndex(memory.buffer, blockStride, FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT, blocks[i]);
		if (blockIndex == FL_BLOCK_POOL_UT_NOT_A_BLOCK || blockSeen[blockIndex])
		{
			allBlocksValid = 0;
			continue;
		}
		blockSeen[blockIndex] = 1;
		if (blockIndex != i)
		{
			allBlocksAscending = 0;
		}
	}
	FL_UT_CHECK(allBlocksValid, "FlBlockPoolUtExhaustPool_DistinctAlignedBlocks");
	FL_UT_CHECK(allBlocksAscending, "FlBlockPoolUtExhaustPool_AscendingOrder");
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == NULL, "FlBlockPoolUtExhaustPool_EmptyReturnsNull");
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == NULL, "FlBlockPoolUtExhaustPool_EmptyReturnsNullAgain");
	if (!allBlocksValid)
	{
		FlBlockPoolUtMemoryDestroy(&memory);
		return;
	}

	// Fill every byte of every block with a value unique to the block.
	for (size_t i = 0; i < FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT; i++)
	{
		memset(blocks[i], (int)(i + 1), pool->blockSize);
	}
	int allPatternsIntact = 1;
	for (size_t i = 0; i < FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT; i++)
	{
		if (!FlBlockPoolUtIsFilled(blocks[i], blockStride, (uint8_t)(i + 1)))
		{
			allPatternsIntact = 0;
		}
	}
	FL_UT_CHECK(allPatternsIntact, "FlBlockPoolUtExhaustPool_PatternsIntact");
	FL_UT_CHECK(pool->freeListHead == NULL && pool->blockSize == blockStride && pool->blockCount == FL_BLOCK_POOL_UT_EXHAUST_BLOCK_COUNT, "FlBlockPoolUtExhaustPool_DescriptorIntact");
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == NULL, "FlBlockPoolUtExhaustPool_StillEmpty");
	FL_UT_CHECK(FlBlockPoolUtGuardsIntact(&memory), "FlBlockPoolUtExhaustPool_Guards");
	FlBlockPoolUtMemoryDestroy(&memory);
}

// Freed blocks must be reused in last in, first out order.
static void FlBlockPoolUtLifoReuse(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlBlockPoolUtMemory memory;
	int memoryCreated = FlBlockPoolUtMemoryCreate(FL_BLOCK_POOL_REQUIRED_SIZE(16, FL_BLOCK_POOL_UT_LIFO_BLOCK_COUNT), &memory);
	FL_UT_CHECK(memoryCreated, "FlBlockPoolUtLifoReuse_MemoryCreate");
	if (!memoryCreated)
	{
		return;
	}
	size_t requiredBufferSize;
	HRESULT result = FlBlockPoolCreate(memory.bufferSize, memory.buffer, 16, FL_BLOCK_POOL_UT_LIFO_BLOCK_COUNT, &requiredBufferSize);
	FL_UT_CHECK(result == S_OK, "FlBlockPoolUtLifoReuse_Create");
	if (result != S_OK)
	{
		FlBlockPoolUtMemoryDestroy(&memory);
		return;
	}
	FlBlockPool* pool = (FlBlockPool*)memory.buffer;

	void* blocks[FL_BLOCK_POOL_UT_LIFO_BLOCK_COUNT];
	int allBlocksAllocated = 1;
	for (size_t i = 0; i < FL_BLOCK_POOL_UT_LIFO_BLOCK_COUNT; i++)
	{
		blocks[i] = FlBlockPoolAllocate(pool);
		if (FlBlockPoolUtBlockIndex(memory.buffer, 16, FL_BLOCK_POOL_UT_LIFO_BLOCK_COUNT, blocks[i]) != i)
		{
			allBlocksAllocated = 0;
		}
	}
	FL_UT_CHECK(allBlocksAllocated, "FlBlockPoolUtLifoReuse_AllocateAll");
	if (!allBlocksAllocated)
	{
		FlBlockPoolUtMemoryDestroy(&memory);
		return;
	}

	// A single freed block is allocated next.
	FlBlockPoolFree(pool, blocks[3]);
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == blocks[3], "FlBlockPoolUtLifoReuse_SingleFree");

	// Two freed blocks are allocated in reverse order of freeing.
	FlBlockPoolFree(pool, blocks[5]);
	FlBlockPoolFree(pool, blocks[2]);
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == blocks[2], "FlBlockPoolUtLifoReuse_TwoFrees_First");
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == blocks[5], "FlBlockPoolUtLifoReuse_TwoFrees_Second");
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == NULL, "FlBlockPoolUtLifoReuse_TwoFrees_Empty");

	// Freeing every block and allocating them again returns them in reverse order of freeing.
	for (size_t i = 0; i < FL_BLOCK_POOL_UT_LIFO_BLOCK_COUNT; i++)
	{
		FlBlockPoolFree(pool, blocks[i]);
	}
	int allBlocksReversed = 1;
	for (size_t i = 0; i < FL_BLOCK_POOL_UT_LIFO_BLOCK_COUNT; i++)
	{
		if (FlBlockPoolAllocate(pool) != blocks[FL_BLOCK_POOL_UT_LIFO_BLOCK_COUNT - 1 - i])
		{
			allBlocksReversed = 0;
		}
	}
	FL_UT_CHECK(allBlocksReversed, "FlBlockPoolUtLifoReuse_FreeAllReversed");
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == NULL, "FlBlockPoolUtLifoReuse_FreeAll_Empty");
	FL_UT_CHECK(FlBlockPoolUtGuardsIntact(&memory), "FlBlockPoolUtLifoReuse_Guards");
	FlBlockPoolUtMemoryDestroy(&memory);
}

// Freeing NULL must not change the pool, and a pool of one block must work.
static void FlBlockPoolUtFreeNullAndSingleBlock(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlBlockPoolUtMemory memory;
	int memoryCreated = FlBlockPoolUtMemoryCreate(FL_BLOCK_POOL_REQUIRED_SIZE(1, 1), &memory);
	FL_UT_CHECK(memoryCreated, "FlBlockPoolUtFreeNullAndSingleBlock_MemoryCreate");
	if (!memoryCreated)
	{
		return;
	}
	size_t requiredBufferSize;
	HRESULT result = FlBlockPoolCreate(memory.bufferSize, memory.buffer, 1, 1, &requiredBufferSize);
	FL_UT_CHECK(result == S_OK, "FlBlockPoolUtFreeNullAndSingleBlock_Create");
	if (result != S_OK)
	{
		FlBlockPoolUtMemoryDestroy(&memory);
		return;
	}
	FlBlockPool* pool = (FlBlockPool*)memory.buffer;
	void* expectedBlock = (void*)(memory.buffer + FL_BLOCK_POOL_HEADER_SIZE);

	// Freeing NULL while the pool has a free block.
	FlBlockPoolFree(pool, NULL);
	FL_UT_CHECK(pool->freeListHead == expectedBlock && pool->blockSize == 16 && pool->blockCount == 1, "FlBlockPoolUtFreeNullAndSingleBlock_FreeNullWithFreeBlock");

	void* block = FlBlockPoolAllocate(pool);
	FL_UT_CHECK(block == expectedBlock, "FlBlockPoolUtFreeNullAndSingleBlock_Allocate");
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == NULL, "FlBlockPoolUtFreeNullAndSingleBlock_Empty");

	// Freeing NULL while every block is allocated.
	FlBlockPoolFree(pool, NULL);
	FL_UT_CHECK(pool->freeListHead == NULL && pool->blockSize == 16 && pool->blockCount == 1, "FlBlockPoolUtFreeNullAndSingleBlock_FreeNullWhenEmpty");
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == NULL, "FlBlockPoolUtFreeNullAndSingleBlock_StillEmpty");

	if (block == expectedBlock)
	{
		memset(block, 0xFF, pool->blockSize);
		FlBlockPoolFree(pool, block);
		FL_UT_CHECK(FlBlockPoolAllocate(pool) == expectedBlock, "FlBlockPoolUtFreeNullAndSingleBlock_Reallocate");
		FL_UT_CHECK(FlBlockPoolAllocate(pool) == NULL, "FlBlockPoolUtFreeNullAndSingleBlock_ReallocateEmpty");
	}
	FL_UT_CHECK(FlBlockPoolUtGuardsIntact(&memory), "FlBlockPoolUtFreeNullAndSingleBlock_Guards");
	FlBlockPoolUtMemoryDestroy(&memory);
}

// Two pools must not share any state.
static void FlBlockPoolUtIndependentPools(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlBlockPoolUtMemory memoryA;
	FlBlockPoolUtMemory memoryB;
	int memoryACreated = FlBlockPoolUtMemoryCreate(FL_BLOCK_POOL_REQUIRED_SIZE(32, 4), &memoryA);
	int memoryBCreated = FlBlockPoolUtMemoryCreate(FL_BLOCK_POOL_REQUIRED_SIZE(64, 3), &memoryB);
	FL_UT_CHECK(memoryACreated && memoryBCreated, "FlBlockPoolUtIndependentPools_MemoryCreate");
	if (!memoryACreated || !memoryBCreated)
	{
		FlBlockPoolUtMemoryDestroy(&memoryA);
		FlBlockPoolUtMemoryDestroy(&memoryB);
		return;
	}
	size_t requiredBufferSize;
	HRESULT resultA = FlBlockPoolCreate(memoryA.bufferSize, memoryA.buffer, 32, 4, &requiredBufferSize);
	HRESULT resultB = FlBlockPoolCreate(memoryB.bufferSize, memoryB.buffer, 64, 3, &requiredBufferSize);
	FL_UT_CHECK(resultA == S_OK && resultB == S_OK, "FlBlockPoolUtIndependentPools_Create");
	if (resultA != S_OK || resultB != S_OK)
	{
		FlBlockPoolUtMemoryDestroy(&memoryA);
		FlBlockPoolUtMemoryDestroy(&memoryB);
		return;
	}
	FlBlockPool* poolA = (FlBlockPool*)memoryA.buffer;
	FlBlockPool* poolB = (FlBlockPool*)memoryB.buffer;

	void* blockA0 = FlBlockPoolAllocate(poolA);
	void* blockB0 = FlBlockPoolAllocate(poolB);
	void* blockA1 = FlBlockPoolAllocate(poolA);
	void* blockB1 = FlBlockPoolAllocate(poolB);
	FL_UT_CHECK(FlBlockPoolUtBlockIndex(memoryA.buffer, 32, 4, blockA0) == 0 && FlBlockPoolUtBlockIndex(memoryA.buffer, 32, 4, blockA1) == 1, "FlBlockPoolUtIndependentPools_PoolABlocks");
	FL_UT_CHECK(FlBlockPoolUtBlockIndex(memoryB.buffer, 64, 3, blockB0) == 0 && FlBlockPoolUtBlockIndex(memoryB.buffer, 64, 3, blockB1) == 1, "FlBlockPoolUtIndependentPools_PoolBBlocks");

	// A block freed to pool A must not be handed out by pool B.
	FlBlockPoolFree(poolA, blockA0);
	void* blockB2 = FlBlockPoolAllocate(poolB);
	FL_UT_CHECK(FlBlockPoolUtBlockIndex(memoryB.buffer, 64, 3, blockB2) == 2, "FlBlockPoolUtIndependentPools_PoolBUnaffected");
	FL_UT_CHECK(FlBlockPoolAllocate(poolB) == NULL, "FlBlockPoolUtIndependentPools_PoolBEmpty");
	FL_UT_CHECK(FlBlockPoolAllocate(poolA) == blockA0, "FlBlockPoolUtIndependentPools_PoolAReuse");
	FL_UT_CHECK(FlBlockPoolUtBlockIndex(memoryA.buffer, 32, 4, FlBlockPoolAllocate(poolA)) == 2, "FlBlockPoolUtIndependentPools_PoolAContinues");

	FL_UT_CHECK(FlBlockPoolUtGuardsIntact(&memoryA) && FlBlockPoolUtGuardsIntact(&memoryB), "FlBlockPoolUtIndependentPools_Guards");
	FlBlockPoolUtMemoryDestroy(&memoryA);
	FlBlockPoolUtMemoryDestroy(&memoryB);
}

// A long deterministic random sequence of allocations and frees must never hand out a block twice, must return NULL
// exactly when every block is allocated, and must preserve the contents of allocated blocks.
static void FlBlockPoolUtStress(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlBlockPoolUtMemory memory;
	int memoryCreated = FlBlockPoolUtMemoryCreate(FL_BLOCK_POOL_REQUIRED_SIZE(FL_BLOCK_POOL_UT_STRESS_BLOCK_SIZE, FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT), &memory);
	FL_UT_CHECK(memoryCreated, "FlBlockPoolUtStress_MemoryCreate");
	if (!memoryCreated)
	{
		return;
	}
	size_t requiredBufferSize;
	HRESULT result = FlBlockPoolCreate(memory.bufferSize, memory.buffer, FL_BLOCK_POOL_UT_STRESS_BLOCK_SIZE, FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT, &requiredBufferSize);
	FL_UT_CHECK(result == S_OK, "FlBlockPoolUtStress_Create");
	if (result != S_OK)
	{
		FlBlockPoolUtMemoryDestroy(&memory);
		return;
	}
	FlBlockPool* pool = (FlBlockPool*)memory.buffer;
	FL_UT_CHECK(pool->blockSize == FL_BLOCK_POOL_UT_STRESS_BLOCK_STRIDE, "FlBlockPoolUtStress_Stride");

	void* liveBlocks[FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT];
	uint8_t livePatterns[FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT];
	uint8_t blockAllocated[FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT];
	memset(blockAllocated, 0, sizeof(blockAllocated));
	size_t liveCount = 0;
	size_t fullPoolAllocationCount = 0;
	size_t emptyPoolFreeCount = 0;
	int allAllocationsValid = 1;
	int exhaustionCorrect = 1;
	int allPatternsIntact = 1;
	uint32_t randomState = FL_BLOCK_POOL_UT_STRESS_RANDOM_SEED;

	for (size_t step = 0; step < FL_BLOCK_POOL_UT_STRESS_STEP_COUNT && allAllocationsValid; step++)
	{
		uint32_t randomValue = FlBlockPoolUtNextRandom(&randomState) >> 8;
		// Alternate between phases that mostly allocate and phases that mostly free, so the pool is repeatedly filled and drained.
		uint32_t allocateThreshold = (((step / FL_BLOCK_POOL_UT_STRESS_PHASE_LENGTH) & 1) == 0) ? 3u : 1u;
		int allocate = (randomValue & 3u) < allocateThreshold;

		if (allocate)
		{
			void* block = FlBlockPoolAllocate(pool);
			if (liveCount == FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT)
			{
				fullPoolAllocationCount++;
				if (block != NULL)
				{
					exhaustionCorrect = 0;
					allAllocationsValid = 0;
				}
				continue;
			}
			size_t blockIndex = FlBlockPoolUtBlockIndex(memory.buffer, FL_BLOCK_POOL_UT_STRESS_BLOCK_STRIDE, FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT, block);
			if (blockIndex == FL_BLOCK_POOL_UT_NOT_A_BLOCK || blockAllocated[blockIndex])
			{
				allAllocationsValid = 0;
				continue;
			}
			blockAllocated[blockIndex] = 1;
			uint8_t pattern = (uint8_t)(randomValue >> 2);
			memset(block, pattern, FL_BLOCK_POOL_UT_STRESS_BLOCK_STRIDE);
			liveBlocks[liveCount] = block;
			livePatterns[liveCount] = pattern;
			liveCount++;
		}
		else if (liveCount != 0)
		{
			size_t liveIndex = (size_t)(randomValue >> 2) % liveCount;
			void* block = liveBlocks[liveIndex];
			if (!FlBlockPoolUtIsFilled(block, FL_BLOCK_POOL_UT_STRESS_BLOCK_STRIDE, livePatterns[liveIndex]))
			{
				allPatternsIntact = 0;
			}
			blockAllocated[FlBlockPoolUtBlockIndex(memory.buffer, FL_BLOCK_POOL_UT_STRESS_BLOCK_STRIDE, FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT, block)] = 0;
			FlBlockPoolFree(pool, block);
			liveCount--;
			liveBlocks[liveIndex] = liveBlocks[liveCount];
			livePatterns[liveIndex] = livePatterns[liveCount];
		}
		else
		{
			emptyPoolFreeCount++;
		}
	}
	FL_UT_CHECK(allAllocationsValid, "FlBlockPoolUtStress_AllocationsValid");
	FL_UT_CHECK(exhaustionCorrect, "FlBlockPoolUtStress_ExhaustionReturnsNull");
	FL_UT_CHECK(fullPoolAllocationCount != 0, "FlBlockPoolUtStress_ReachedFullPool");
	FL_UT_CHECK(emptyPoolFreeCount != 0, "FlBlockPoolUtStress_ReachedEmptyPool");

	// Every block that is still allocated must hold its pattern. Then free them all.
	for (size_t i = 0; i < liveCount; i++)
	{
		if (!FlBlockPoolUtIsFilled(liveBlocks[i], FL_BLOCK_POOL_UT_STRESS_BLOCK_STRIDE, livePatterns[i]))
		{
			allPatternsIntact = 0;
		}
		FlBlockPoolFree(pool, liveBlocks[i]);
	}
	FL_UT_CHECK(allPatternsIntact, "FlBlockPoolUtStress_PatternsIntact");

	// After everything is freed, every block must be allocatable exactly once.
	memset(blockAllocated, 0, sizeof(blockAllocated));
	int allBlocksReallocated = 1;
	for (size_t i = 0; i < FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT; i++)
	{
		size_t blockIndex = FlBlockPoolUtBlockIndex(memory.buffer, FL_BLOCK_POOL_UT_STRESS_BLOCK_STRIDE, FL_BLOCK_POOL_UT_STRESS_BLOCK_COUNT, FlBlockPoolAllocate(pool));
		if (blockIndex == FL_BLOCK_POOL_UT_NOT_A_BLOCK || blockAllocated[blockIndex])
		{
			allBlocksReallocated = 0;
			continue;
		}
		blockAllocated[blockIndex] = 1;
	}
	FL_UT_CHECK(allBlocksReallocated, "FlBlockPoolUtStress_ReallocateAll");
	FL_UT_CHECK(FlBlockPoolAllocate(pool) == NULL, "FlBlockPoolUtStress_ReallocateAllEmpty");
	FL_UT_CHECK(FlBlockPoolUtGuardsIntact(&memory), "FlBlockPoolUtStress_Guards");
	FlBlockPoolUtMemoryDestroy(&memory);
}

void FlBlockPoolUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlBlockPoolUtSizeQuery);
	FL_UT_RUN_CASE(FlBlockPoolUtStrideRounding);
	FL_UT_RUN_CASE(FlBlockPoolUtInvalidArguments);
	FL_UT_RUN_CASE(FlBlockPoolUtOverflow);
	FL_UT_RUN_CASE(FlBlockPoolUtBufferSizeEdges);
	FL_UT_RUN_CASE(FlBlockPoolUtExhaustPool);
	FL_UT_RUN_CASE(FlBlockPoolUtLifoReuse);
	FL_UT_RUN_CASE(FlBlockPoolUtFreeNullAndSingleBlock);
	FL_UT_RUN_CASE(FlBlockPoolUtIndependentPools);
	FL_UT_RUN_CASE(FlBlockPoolUtStress);
}
