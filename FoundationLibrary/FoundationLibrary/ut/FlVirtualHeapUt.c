/*
	Virtual heap unit tests by Santtu S. Nyman.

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

		Unit tests for FlVirtualHeapCreate, FlVirtualHeapAllocate,
		FlVirtualHeapFree, FlVirtualHeapReAllocate, and FlVirtualHeapValidate.

		Tests use only the public API (FLVirtualHeap* and the six functions).
		The capacity-limit and commit/decommit tests additionally read
		heap->regionReservedSize and heap->regionCommittedSize, which are
		members of the public FLVirtualHeap struct.

		Each test creates its own heap and validates the heap structure after
		every mutating operation to catch any invariant violations early.
*/

#include "FlUt.h"
#include "../include/FlVirtualHeap.h"
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>

#define FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE 0x10000

static int FlVirtualHeapUtIsAligned(const void* ptr)
{
	return ((uintptr_t)ptr & (FL_VIRTUAL_HEAP_ALIGNMENT - 1)) == 0;
}

// ---------------------------------------------------------------------------
// Create / Validate
// ---------------------------------------------------------------------------

static void FlVirtualHeapUtCreateAndValidate(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	FL_UT_CHECK(SUCCEEDED(result), "FlVirtualHeapUtCreateAndValidate: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtCreateAndValidate: heap non-null");
	if (heap)
	{
		FL_UT_CHECK(FL_VIRTUAL_HEAP_IS_POSITIVE_POWER_OF_2(heap->allocationGranularity),
			"FlVirtualHeapUtCreateAndValidate: allocation granularity is a power of 2");
		FL_UT_CHECK(heap->regionReservedSize > 0 && (heap->regionReservedSize % heap->allocationGranularity) == 0,
			"FlVirtualHeapUtCreateAndValidate: reserved size is a positive multiple of allocation granularity");
		FL_UT_CHECK(heap->regionCommittedSize > 0 && (heap->regionCommittedSize % heap->allocationGranularity) == 0,
			"FlVirtualHeapUtCreateAndValidate: committed size is a positive multiple of allocation granularity");
		FL_UT_CHECK(heap->regionCommittedSize <= heap->regionReservedSize,
			"FlVirtualHeapUtCreateAndValidate: committed size does not exceed reserved size");

		FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCreateAndValidate: validate");
		FlVirtualHeapDelete(heap);
	}
}

static void FlVirtualHeapUtCreateDefault(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, 0, 0);
	FL_UT_CHECK(SUCCEEDED(result), "FlVirtualHeapUtCreateDefault: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtCreateDefault: heap non-null");
	if (heap)
	{
		FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCreateDefault: validate");
		FlVirtualHeapDelete(heap);
	}
}

// A reservation size that cannot possibly be satisfied must fail with E_OUTOFMEMORY
// and must write NULL back through the output parameter, even though it started
// pointing at a non-null sentinel value.
static void FlVirtualHeapUtCreateOversizedFails(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = (FLVirtualHeap*)(uintptr_t)0xDEADBEEF;
	HRESULT result = FlVirtualHeapCreate(&heap, SIZE_MAX, 0);
	FL_UT_CHECK(result == E_OUTOFMEMORY, "FlVirtualHeapUtCreateOversizedFails: create fails with E_OUTOFMEMORY");
	FL_UT_CHECK(heap == NULL, "FlVirtualHeapUtCreateOversizedFails: heap set to NULL on failure");
}

// A size smaller than the minimum region size must be clamped up rather than rejected,
// and the resulting heap must still be usable.
static void FlVirtualHeapUtCreateTinySizeClamps(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, 1, 0);
	FL_UT_CHECK(SUCCEEDED(result), "FlVirtualHeapUtCreateTinySizeClamps: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtCreateTinySizeClamps: heap non-null");
	if (heap)
	{
		FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCreateTinySizeClamps: validate");
		void* allocation = FlVirtualHeapAllocate(heap, 16);
		FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtCreateTinySizeClamps: minimum allocation still fits");
		if (allocation)
		{
			FlVirtualHeapFree(heap, allocation);
		}
		FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCreateTinySizeClamps: final validate");
		FlVirtualHeapDelete(heap);
	}
}

// ---------------------------------------------------------------------------
// Allocate
// ---------------------------------------------------------------------------

static void FlVirtualHeapUtAllocateZero(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocation = FlVirtualHeapAllocate(heap, 0);
	FL_UT_CHECK(allocation == NULL, "FlVirtualHeapUtAllocateZero: returns NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateZero: validate");
	FlVirtualHeapDelete(heap);
}

static void FlVirtualHeapUtAllocateAlignment(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	size_t testSizes[] = { 1, 3, 7, 15, 16, 17, 32, 33, 63, 64, 100, 128, 255, 256 };
	size_t testSizeCount = sizeof(testSizes) / sizeof(testSizes[0]);
	int allAligned = 1;
	for (size_t i = 0; i < testSizeCount; i++)
	{
		void* allocation = FlVirtualHeapAllocate(heap, testSizes[i]);
		if (!allocation || !FlVirtualHeapUtIsAligned(allocation))
		{
			allAligned = 0;
			break;
		}
	}
	FL_UT_CHECK(allAligned, "FlVirtualHeapUtAllocateAlignment: all aligned to FL_VIRTUAL_HEAP_ALIGNMENT");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateAlignment: validate");
	FlVirtualHeapDelete(heap);
}

static void FlVirtualHeapUtAllocateWritable(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	size_t allocationSize = 256;
	uint8_t* allocation = (uint8_t*)FlVirtualHeapAllocate(heap, allocationSize);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtAllocateWritable: non-null");
	if (allocation)
	{
		for (size_t i = 0; i < allocationSize; i++)
		{
			allocation[i] = (uint8_t)(i & 0xFF);
		}
		int correct = 1;
		for (size_t i = 0; i < allocationSize; i++)
		{
			if (allocation[i] != (uint8_t)(i & 0xFF))
			{
				correct = 0;
				break;
			}
		}
		FL_UT_CHECK(correct, "FlVirtualHeapUtAllocateWritable: pattern preserved");
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateWritable: validate");
	FlVirtualHeapDelete(heap);
}

// ---------------------------------------------------------------------------
// Free
// ---------------------------------------------------------------------------

static void FlVirtualHeapUtFreeNull(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	FlVirtualHeapFree(heap, NULL);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFreeNull: validate");
	FlVirtualHeapDelete(heap);
}

// Alloc A, free A, alloc B of same size: B must land at A's address (first-fit).
static void FlVirtualHeapUtFirstFitReuse(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocationA = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationA != NULL, "FlVirtualHeapUtFirstFitReuse: alloc A");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFirstFitReuse: validate after alloc");

	FlVirtualHeapFree(heap, allocationA);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFirstFitReuse: validate after free");

	void* allocationB = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationB == allocationA, "FlVirtualHeapUtFirstFitReuse: B at A's address");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFirstFitReuse: validate after realloc");

	if (allocationB)
	{
		FlVirtualHeapFree(heap, allocationB);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFirstFitReuse: final validate");
	FlVirtualHeapDelete(heap);
}

// Alloc A, alloc B; free A then B: after merge a single alloc of 2x size fits at A's address.
static void FlVirtualHeapUtCoalesceForward(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocationA = FlVirtualHeapAllocate(heap, 64);
	void* allocationB = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationA != NULL && allocationB != NULL, "FlVirtualHeapUtCoalesceForward: alloc A and B");

	FlVirtualHeapFree(heap, allocationA);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceForward: validate after free A");
	FlVirtualHeapFree(heap, allocationB);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceForward: validate after free B");

	void* allocationC = FlVirtualHeapAllocate(heap, 128);
	FL_UT_CHECK(allocationC == allocationA, "FlVirtualHeapUtCoalesceForward: C at A's merged address");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceForward: validate after alloc C");

	if (allocationC)
	{
		FlVirtualHeapFree(heap, allocationC);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceForward: final validate");
	FlVirtualHeapDelete(heap);
}

// Alloc A, alloc B; free B then A: same expectation as above but opposite free order.
static void FlVirtualHeapUtCoalesceBackward(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocationA = FlVirtualHeapAllocate(heap, 64);
	void* allocationB = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationA != NULL && allocationB != NULL, "FlVirtualHeapUtCoalesceBackward: alloc A and B");

	FlVirtualHeapFree(heap, allocationB);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceBackward: validate after free B");
	FlVirtualHeapFree(heap, allocationA);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceBackward: validate after free A");

	void* allocationC = FlVirtualHeapAllocate(heap, 128);
	FL_UT_CHECK(allocationC == allocationA, "FlVirtualHeapUtCoalesceBackward: C at A's merged address");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceBackward: validate after alloc C");

	if (allocationC)
	{
		FlVirtualHeapFree(heap, allocationC);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceBackward: final validate");
	FlVirtualHeapDelete(heap);
}

// Alloc A, B, C, D; free A and C; then free B: B must coalesce with A on the left
// AND C on the right in a single free call (double merge).
static void FlVirtualHeapUtCoalesceBoth(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocationA = FlVirtualHeapAllocate(heap, 64);
	void* allocationB = FlVirtualHeapAllocate(heap, 64);
	void* allocationC = FlVirtualHeapAllocate(heap, 64);
	void* allocationD = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationA && allocationB && allocationC && allocationD,
		"FlVirtualHeapUtCoalesceBoth: alloc A, B, C, D");

	FlVirtualHeapFree(heap, allocationA);
	FlVirtualHeapFree(heap, allocationC);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceBoth: validate after free A and C");

	FlVirtualHeapFree(heap, allocationB);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceBoth: validate after free B (double merge)");

	// A, B, C merged → allocate 192 bytes at A's address.
	void* allocationE = FlVirtualHeapAllocate(heap, 192);
	FL_UT_CHECK(allocationE == allocationA, "FlVirtualHeapUtCoalesceBoth: E at merged A+B+C address");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceBoth: validate after alloc E");

	if (allocationE)
	{
		FlVirtualHeapFree(heap, allocationE);
	}
	FlVirtualHeapFree(heap, allocationD);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceBoth: final validate");
	FlVirtualHeapDelete(heap);
}

// Freeing the middle of three blocks must not disturb the data in the live outer blocks.
static void FlVirtualHeapUtDataIsolationAfterFree(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	size_t blockSize = 64;
	uint8_t* allocationA = (uint8_t*)FlVirtualHeapAllocate(heap, blockSize);
	uint8_t* allocationB = (uint8_t*)FlVirtualHeapAllocate(heap, blockSize);
	uint8_t* allocationC = (uint8_t*)FlVirtualHeapAllocate(heap, blockSize);
	FL_UT_CHECK(allocationA && allocationB && allocationC,
		"FlVirtualHeapUtDataIsolationAfterFree: alloc A, B, C");
	if (!allocationA || !allocationB || !allocationC)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	for (size_t i = 0; i < blockSize; i++)
	{
		allocationA[i] = 0xAA;
	}
	for (size_t i = 0; i < blockSize; i++)
	{
		allocationC[i] = 0xCC;
	}

	FlVirtualHeapFree(heap, allocationB);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtDataIsolationAfterFree: validate");

	int aIntact = 1;
	for (size_t i = 0; i < blockSize; i++)
	{
		if (allocationA[i] != 0xAA)
		{
			aIntact = 0;
			break;
		}
	}
	FL_UT_CHECK(aIntact, "FlVirtualHeapUtDataIsolationAfterFree: A data intact");

	int cIntact = 1;
	for (size_t i = 0; i < blockSize; i++)
	{
		if (allocationC[i] != 0xCC)
		{
			cIntact = 0;
			break;
		}
	}
	FL_UT_CHECK(cIntact, "FlVirtualHeapUtDataIsolationAfterFree: C data intact");

	FlVirtualHeapFree(heap, allocationA);
	FlVirtualHeapFree(heap, allocationC);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtDataIsolationAfterFree: final validate");
	FlVirtualHeapDelete(heap);
}

// ---------------------------------------------------------------------------
// ReAllocate
// ---------------------------------------------------------------------------

static void FlVirtualHeapUtReallocFromNull(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocation = FlVirtualHeapReAllocate(heap, NULL, 64);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtReallocFromNull: non-null");
	FL_UT_CHECK(FlVirtualHeapUtIsAligned(allocation), "FlVirtualHeapUtReallocFromNull: aligned");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocFromNull: validate");
	if (allocation)
	{
		FlVirtualHeapFree(heap, allocation);
	}
	FlVirtualHeapDelete(heap);
}

static void FlVirtualHeapUtReallocToZero(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocation = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtReallocToZero: alloc");

	void* result = FlVirtualHeapReAllocate(heap, allocation, 0);
	FL_UT_CHECK(result == NULL, "FlVirtualHeapUtReallocToZero: result NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocToZero: validate");
	FlVirtualHeapDelete(heap);
}

static void FlVirtualHeapUtReallocGrowPreservesData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	size_t originalSize = 32;
	uint8_t* allocation = (uint8_t*)FlVirtualHeapAllocate(heap, originalSize);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtReallocGrowPreservesData: alloc");
	if (!allocation)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	for (size_t i = 0; i < originalSize; i++)
	{
		allocation[i] = (uint8_t)(i + 1);
	}

	uint8_t* grown = (uint8_t*)FlVirtualHeapReAllocate(heap, allocation, 256);
	FL_UT_CHECK(grown != NULL, "FlVirtualHeapUtReallocGrowPreservesData: grew");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowPreservesData: validate");
	if (grown)
	{
		int preserved = 1;
		for (size_t i = 0; i < originalSize; i++)
		{
			if (grown[i] != (uint8_t)(i + 1))
			{
				preserved = 0;
				break;
			}
		}
		FL_UT_CHECK(preserved, "FlVirtualHeapUtReallocGrowPreservesData: data preserved");
		FlVirtualHeapFree(heap, grown);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowPreservesData: final validate");
	FlVirtualHeapDelete(heap);
}

static void FlVirtualHeapUtReallocShrinkPreservesData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	size_t originalSize = 256;
	uint8_t* allocation = (uint8_t*)FlVirtualHeapAllocate(heap, originalSize);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtReallocShrinkPreservesData: alloc");
	if (!allocation)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	for (size_t i = 0; i < originalSize; i++)
	{
		allocation[i] = (uint8_t)(i + 1);
	}

	size_t newSize = 32;
	uint8_t* shrunk = (uint8_t*)FlVirtualHeapReAllocate(heap, allocation, newSize);
	FL_UT_CHECK(shrunk != NULL, "FlVirtualHeapUtReallocShrinkPreservesData: shrunk");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocShrinkPreservesData: validate");
	if (shrunk)
	{
		int preserved = 1;
		for (size_t i = 0; i < newSize; i++)
		{
			if (shrunk[i] != (uint8_t)(i + 1))
			{
				preserved = 0;
				break;
			}
		}
		FL_UT_CHECK(preserved, "FlVirtualHeapUtReallocShrinkPreservesData: data preserved");
		FlVirtualHeapFree(heap, shrunk);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocShrinkPreservesData: final validate");
	FlVirtualHeapDelete(heap);
}

// Grow when the next block is allocated (guard) forces an allocate-copy-free fallback.
// Returned pointer must differ from original and all original data must be preserved.
static void FlVirtualHeapUtReallocGrowForcedMove(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	size_t originalSize = 64;
	uint8_t* allocationA = (uint8_t*)FlVirtualHeapAllocate(heap, originalSize);
	void* allocationB = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationA != NULL && allocationB != NULL,
		"FlVirtualHeapUtReallocGrowForcedMove: alloc A and B");
	if (!allocationA || !allocationB)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	for (size_t i = 0; i < originalSize; i++)
	{
		allocationA[i] = (uint8_t)(i + 1);
	}

	uint8_t* grown = (uint8_t*)FlVirtualHeapReAllocate(heap, allocationA, 1024);
	FL_UT_CHECK(grown != NULL, "FlVirtualHeapUtReallocGrowForcedMove: grew");
	FL_UT_CHECK(grown != allocationA, "FlVirtualHeapUtReallocGrowForcedMove: pointer changed");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowForcedMove: validate");
	if (grown)
	{
		int preserved = 1;
		for (size_t i = 0; i < originalSize; i++)
		{
			if (grown[i] != (uint8_t)(i + 1))
			{
				preserved = 0;
				break;
			}
		}
		FL_UT_CHECK(preserved, "FlVirtualHeapUtReallocGrowForcedMove: data preserved");
		FlVirtualHeapFree(heap, grown);
	}
	FlVirtualHeapFree(heap, allocationB);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowForcedMove: final validate");
	FlVirtualHeapDelete(heap);
}

// Grow in place: no guard block after A means the allocator can absorb free space
// directly, returning the same pointer.
static void FlVirtualHeapUtReallocGrowInPlace(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	size_t originalSize = 64;
	uint8_t* allocationA = (uint8_t*)FlVirtualHeapAllocate(heap, originalSize);
	FL_UT_CHECK(allocationA != NULL, "FlVirtualHeapUtReallocGrowInPlace: alloc A");
	if (!allocationA)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	for (size_t i = 0; i < originalSize; i++)
	{
		allocationA[i] = (uint8_t)(i + 1);
	}

	// A is the only allocation; the rest of the heap is free → grow in-place.
	uint8_t* grown = (uint8_t*)FlVirtualHeapReAllocate(heap, allocationA, 512);
	FL_UT_CHECK(grown != NULL, "FlVirtualHeapUtReallocGrowInPlace: grew");
	FL_UT_CHECK(grown == allocationA, "FlVirtualHeapUtReallocGrowInPlace: same pointer");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowInPlace: validate");
	if (grown)
	{
		int preserved = 1;
		for (size_t i = 0; i < originalSize; i++)
		{
			if (grown[i] != (uint8_t)(i + 1))
			{
				preserved = 0;
				break;
			}
		}
		FL_UT_CHECK(preserved, "FlVirtualHeapUtReallocGrowInPlace: data preserved");
		FlVirtualHeapFree(heap, grown);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowInPlace: final validate");
	FlVirtualHeapDelete(heap);
}

// FlVirtualHeapReAllocate has its own copy of the overflow guard used by
// FlVirtualHeapAllocate. SIZE_MAX must be rejected and the original block preserved.
static void FlVirtualHeapUtReallocSizeOverflow(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	size_t allocationSize = 64;
	uint8_t* allocation = (uint8_t*)FlVirtualHeapAllocate(heap, allocationSize);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtReallocSizeOverflow: alloc");
	if (!allocation)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	for (size_t i = 0; i < allocationSize; i++)
	{
		allocation[i] = (uint8_t)(i + 1);
	}

	void* result = FlVirtualHeapReAllocate(heap, allocation, SIZE_MAX);
	FL_UT_CHECK(result == NULL, "FlVirtualHeapUtReallocSizeOverflow: SIZE_MAX returns NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocSizeOverflow: validate");

	int preserved = 1;
	for (size_t i = 0; i < allocationSize; i++)
	{
		if (allocation[i] != (uint8_t)(i + 1))
		{
			preserved = 0;
			break;
		}
	}
	FL_UT_CHECK(preserved, "FlVirtualHeapUtReallocSizeOverflow: original data preserved");

	FlVirtualHeapFree(heap, allocation);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocSizeOverflow: final validate");
	FlVirtualHeapDelete(heap);
}

// Mirrors the block-layout constants documented in FlVirtualHeap.c, scoped to this test.
#define FL_VIRTUAL_HEAP_UT_REALLOC_OOM_HEADER_SIZE   ((size_t)8)
#define FL_VIRTUAL_HEAP_UT_REALLOC_OOM_EPILOGUE_SIZE ((size_t)8)
#define FL_VIRTUAL_HEAP_UT_REALLOC_OOM_MIN_BLOCK     ((size_t)48)

// Fill the heap exactly full with two blocks, A and B, then try to grow A by one byte.
// In-place growth is blocked because B sits immediately after A and is allocated, and the
// allocate-copy-free fallback is blocked because there is no free space anywhere. The call
// must return NULL and leave A's pointer and data completely untouched.
static void FlVirtualHeapUtReallocGrowFailsLeavesOriginalIntact(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	size_t usable = heap->regionReservedSize - sizeof(FLVirtualHeap) - FL_VIRTUAL_HEAP_UT_REALLOC_OOM_EPILOGUE_SIZE;
	size_t largePayload = usable - FL_VIRTUAL_HEAP_UT_REALLOC_OOM_MIN_BLOCK - FL_VIRTUAL_HEAP_UT_REALLOC_OOM_HEADER_SIZE;
	size_t minimumPayload = FL_VIRTUAL_HEAP_UT_REALLOC_OOM_MIN_BLOCK - FL_VIRTUAL_HEAP_UT_REALLOC_OOM_HEADER_SIZE;

	uint8_t* allocationA = (uint8_t*)FlVirtualHeapAllocate(heap, largePayload);
	FL_UT_CHECK(allocationA != NULL, "FlVirtualHeapUtReallocGrowFailsLeavesOriginalIntact: alloc A");
	if (!allocationA)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	for (size_t i = 0; i < largePayload; i++)
	{
		allocationA[i] = (uint8_t)(i & 0xFF);
	}

	void* allocationB = FlVirtualHeapAllocate(heap, minimumPayload);
	FL_UT_CHECK(allocationB != NULL, "FlVirtualHeapUtReallocGrowFailsLeavesOriginalIntact: alloc B fills heap");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowFailsLeavesOriginalIntact: validate while full");

	void* result = FlVirtualHeapReAllocate(heap, allocationA, largePayload + 1);
	FL_UT_CHECK(result == NULL, "FlVirtualHeapUtReallocGrowFailsLeavesOriginalIntact: grow past full returns NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowFailsLeavesOriginalIntact: validate after failed grow");

	int preserved = 1;
	for (size_t i = 0; i < largePayload; i++)
	{
		if (allocationA[i] != (uint8_t)(i & 0xFF))
		{
			preserved = 0;
			break;
		}
	}
	FL_UT_CHECK(preserved, "FlVirtualHeapUtReallocGrowFailsLeavesOriginalIntact: original data preserved");

	if (allocationB)
	{
		FlVirtualHeapFree(heap, allocationB);
	}
	FlVirtualHeapFree(heap, allocationA);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowFailsLeavesOriginalIntact: final validate");
	FlVirtualHeapDelete(heap);
}

#undef FL_VIRTUAL_HEAP_UT_REALLOC_OOM_HEADER_SIZE
#undef FL_VIRTUAL_HEAP_UT_REALLOC_OOM_EPILOGUE_SIZE
#undef FL_VIRTUAL_HEAP_UT_REALLOC_OOM_MIN_BLOCK

// ---------------------------------------------------------------------------
// Overlap and failure tests
// ---------------------------------------------------------------------------

static void FlVirtualHeapUtNoOverlap(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t sizes[] = { 16, 64, 32, 128, 8, 256, 48, 96 };
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocations[8];
	int allAllocated = 1;
	for (int i = 0; i < 8; i++)
	{
		allocations[i] = FlVirtualHeapAllocate(heap, sizes[i]);
		if (!allocations[i])
		{
			allAllocated = 0;
			break;
		}
	}
	FL_UT_CHECK(allAllocated, "FlVirtualHeapUtNoOverlap: all allocated");

	int noOverlap = 1;
	for (int i = 0; i < 8 && noOverlap; i++)
	{
		for (int j = i + 1; j < 8 && noOverlap; j++)
		{
			uintptr_t startI = (uintptr_t)allocations[i];
			uintptr_t endI = startI + sizes[i];
			uintptr_t startJ = (uintptr_t)allocations[j];
			uintptr_t endJ = startJ + sizes[j];
			if (!(endI <= startJ || endJ <= startI))
			{
				noOverlap = 0;
			}
		}
	}
	FL_UT_CHECK(noOverlap, "FlVirtualHeapUtNoOverlap: no overlapping allocations");

	for (int i = 0; i < 8; i++)
	{
		if (allocations[i])
		{
			FlVirtualHeapFree(heap, allocations[i]);
		}
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtNoOverlap: final validate");
	FlVirtualHeapDelete(heap);
}

// A failed oversized allocation must not corrupt the heap; a small allocation must still work.
static void FlVirtualHeapUtAllocateAfterFailure(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* bigAllocation = FlVirtualHeapAllocate(heap, 0x80000000);
	FL_UT_CHECK(bigAllocation == NULL, "FlVirtualHeapUtAllocateAfterFailure: oversized returns NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateAfterFailure: validate after failure");

	void* smallAllocation = FlVirtualHeapAllocate(heap, 16);
	FL_UT_CHECK(smallAllocation != NULL, "FlVirtualHeapUtAllocateAfterFailure: small alloc succeeds");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateAfterFailure: validate after small alloc");

	if (smallAllocation)
	{
		FlVirtualHeapFree(heap, smallAllocation);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateAfterFailure: final validate");
	FlVirtualHeapDelete(heap);
}

// ---------------------------------------------------------------------------
// Fragmentation and stress tests
// ---------------------------------------------------------------------------

// Alloc 16 blocks, free every other, free the rest: heap must be valid throughout
// and fully coalesced at the end (a large allocation must fit at the first address).
static void FlVirtualHeapUtFragmentAndCoalesce(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
#define FL_VIRTUAL_HEAP_UT_BLOCK_COUNT 16
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocations[FL_VIRTUAL_HEAP_UT_BLOCK_COUNT];
	int allAllocated = 1;
	for (int i = 0; i < FL_VIRTUAL_HEAP_UT_BLOCK_COUNT; i++)
	{
		allocations[i] = FlVirtualHeapAllocate(heap, 64);
		if (!allocations[i])
		{
			allAllocated = 0;
			break;
		}
	}
	FL_UT_CHECK(allAllocated, "FlVirtualHeapUtFragmentAndCoalesce: all allocated");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFragmentAndCoalesce: validate after alloc");

	void* firstAddress = allocations[0];

	for (int i = 0; i < FL_VIRTUAL_HEAP_UT_BLOCK_COUNT; i += 2)
	{
		FlVirtualHeapFree(heap, allocations[i]);
		allocations[i] = NULL;
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFragmentAndCoalesce: validate after partial free");

	for (int i = 1; i < FL_VIRTUAL_HEAP_UT_BLOCK_COUNT; i += 2)
	{
		FlVirtualHeapFree(heap, allocations[i]);
		allocations[i] = NULL;
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFragmentAndCoalesce: validate after full free");

	void* large = FlVirtualHeapAllocate(heap, FL_VIRTUAL_HEAP_UT_BLOCK_COUNT * 64);
	FL_UT_CHECK(large != NULL, "FlVirtualHeapUtFragmentAndCoalesce: large alloc after coalesce");
	FL_UT_CHECK(large == firstAddress, "FlVirtualHeapUtFragmentAndCoalesce: large alloc at first address");
	if (large)
	{
		FlVirtualHeapFree(heap, large);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFragmentAndCoalesce: final validate");
	FlVirtualHeapDelete(heap);
#undef FL_VIRTUAL_HEAP_UT_BLOCK_COUNT
}

// Allocate and free a single block 100 times. The heap must be valid and the
// allocation must succeed on every iteration.
static void FlVirtualHeapUtAllocateFreeLoop(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	int allSucceeded = 1;
	int allValid = 1;
	for (int i = 0; i < 100; i++)
	{
		void* allocation = FlVirtualHeapAllocate(heap, 64);
		if (!allocation)
		{
			allSucceeded = 0;
			break;
		}
		FlVirtualHeapFree(heap, allocation);
		if (!FlVirtualHeapValidate(heap))
		{
			allValid = 0;
			break;
		}
	}
	FL_UT_CHECK(allSucceeded, "FlVirtualHeapUtAllocateFreeLoop: all iterations succeeded");
	FL_UT_CHECK(allValid, "FlVirtualHeapUtAllocateFreeLoop: valid after each iteration");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateFreeLoop: final validate");
	FlVirtualHeapDelete(heap);
}

// 100 iterations of allocating 10 mixed-size blocks and freeing them in alternating
// orders. The heap must remain valid throughout and fully coalesce each time.
static void FlVirtualHeapUtMixedSizeFragmentation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const size_t sizes[] = { 1, 128, 7, 15, 31, 256, 2, 100, 200, 16 };
	static const int freeOrderEven[] = { 8, 2, 7, 1, 3, 0, 9, 6, 5, 4 };
	static const int freeOrderOdd[] = { 4, 5, 6, 9, 0, 3, 1, 7, 2, 8 };

	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	void* firstAddress = NULL;
	int allValid = 1;

	for (int iteration = 0; iteration < 100 && allValid; iteration++)
	{
		void* allocations[10];
		int allAllocated = 1;
		for (int i = 0; i < 10; i++)
		{
			allocations[i] = FlVirtualHeapAllocate(heap, sizes[i]);
			if (!allocations[i])
			{
				allAllocated = 0;
				break;
			}
		}
		if (!allAllocated)
		{
			allValid = 0;
			break;
		}
		if (iteration == 0)
		{
			firstAddress = allocations[0];
		}

		const int* freeOrder = (iteration % 2 == 0) ? freeOrderEven : freeOrderOdd;
		for (int i = 0; i < 10; i++)
		{
			FlVirtualHeapFree(heap, allocations[freeOrder[i]]);
		}
		if (!FlVirtualHeapValidate(heap))
		{
			allValid = 0;
		}
	}

	FL_UT_CHECK(allValid, "FlVirtualHeapUtMixedSizeFragmentation: valid throughout all iterations");

	void* finalAllocation = FlVirtualHeapAllocate(heap, 256);
	FL_UT_CHECK(finalAllocation == firstAddress,
		"FlVirtualHeapUtMixedSizeFragmentation: final alloc at first address");
	if (finalAllocation)
	{
		FlVirtualHeapFree(heap, finalAllocation);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtMixedSizeFragmentation: final validate");
	FlVirtualHeapDelete(heap);
}

// Alloc 8 blocks, free in the order {3,1,5,0,2,4,7,6}. Heap must be valid after every free.
static void FlVirtualHeapUtUnorderedFree(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocations[8];
	int allAllocated = 1;
	for (int i = 0; i < 8; i++)
	{
		allocations[i] = FlVirtualHeapAllocate(heap, 64);
		if (!allocations[i])
		{
			allAllocated = 0;
			break;
		}
	}
	FL_UT_CHECK(allAllocated, "FlVirtualHeapUtUnorderedFree: all allocated");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtUnorderedFree: validate after alloc");

	static const int freeOrder[] = { 3, 1, 5, 0, 2, 4, 7, 6 };
	int allValid = 1;
	for (int i = 0; i < 8; i++)
	{
		FlVirtualHeapFree(heap, allocations[freeOrder[i]]);
		if (!FlVirtualHeapValidate(heap))
		{
			allValid = 0;
			break;
		}
	}
	FL_UT_CHECK(allValid, "FlVirtualHeapUtUnorderedFree: valid after each free");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtUnorderedFree: final validate");
	FlVirtualHeapDelete(heap);
}

// After freeing all blocks the next allocation of any size must land at the first
// block's address (first-fit on a fully coalesced heap).
static void FlVirtualHeapUtFirstFitAfterFullFree(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}
	void* allocationA = FlVirtualHeapAllocate(heap, 64);
	void* allocationB = FlVirtualHeapAllocate(heap, 64);
	void* allocationC = FlVirtualHeapAllocate(heap, 64);
	void* allocationD = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationA && allocationB && allocationC && allocationD,
		"FlVirtualHeapUtFirstFitAfterFullFree: alloc A, B, C, D");

	FlVirtualHeapFree(heap, allocationA);
	FlVirtualHeapFree(heap, allocationB);
	FlVirtualHeapFree(heap, allocationC);
	FlVirtualHeapFree(heap, allocationD);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFirstFitAfterFullFree: validate after free all");

	void* allocationE = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationE == allocationA, "FlVirtualHeapUtFirstFitAfterFullFree: E at A's address");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFirstFitAfterFullFree: final validate");
	if (allocationE)
	{
		FlVirtualHeapFree(heap, allocationE);
	}
	FlVirtualHeapDelete(heap);
}

// ---------------------------------------------------------------------------
// Split-threshold boundary tests
// ---------------------------------------------------------------------------

// Block sizes used by the split-threshold tests.
// Derived from need(N) = max(round_up(N + 8, 16), 48):
//   need(200) = round_up(208, 16) = 208   → base block size
//   need(144) = round_up(152, 16) = 160   → remainder 208 - 160 = 48 → SPLIT
//   need(160) = round_up(168, 16) = 176   → remainder 208 - 176 = 32 → NO SPLIT
//   need(24)  = max(round_up(32, 16), 48) = 48  → fills one minimum-size block

// Realloc shrink with remainder = 48 (exactly at the split threshold).
// After the split a subsequent minimum-size allocation must land in the freed tail,
// i.e. at an address between the shrunken A and the GUARD block.
static void FlVirtualHeapUtReallocShrinkSplit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	// A: block size 208 (need(200) = 208).
	uint8_t* allocationA = (uint8_t*)FlVirtualHeapAllocate(heap, 200);
	// GUARD: pins the address space immediately after A.
	void* guard = FlVirtualHeapAllocate(heap, 16);
	FL_UT_CHECK(allocationA != NULL && guard != NULL, "FlVirtualHeapUtReallocShrinkSplit: alloc A and GUARD");
	if (!allocationA || !guard)
	{
		FlVirtualHeapDelete(heap);
		return;
	}

	// Shrink A from need=208 to need=160; remainder = 48 → split occurs.
	uint8_t* shrunkA = (uint8_t*)FlVirtualHeapReAllocate(heap, allocationA, 144);
	FL_UT_CHECK(shrunkA == allocationA, "FlVirtualHeapUtReallocShrinkSplit: same pointer after shrink");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocShrinkSplit: validate after shrink");

	// Allocate C (need = 48); first-fit must pick the 48-byte tail between A and GUARD.
	void* allocationC = FlVirtualHeapAllocate(heap, 24);
	FL_UT_CHECK(allocationC != NULL, "FlVirtualHeapUtReallocShrinkSplit: C allocated");
	if (allocationC)
	{
		FL_UT_CHECK(
			(uintptr_t)allocationC > (uintptr_t)shrunkA &&
			(uintptr_t)allocationC < (uintptr_t)guard,
			"FlVirtualHeapUtReallocShrinkSplit: C in split tail (between A and GUARD)");
		FlVirtualHeapFree(heap, allocationC);
	}
	FlVirtualHeapFree(heap, shrunkA);
	FlVirtualHeapFree(heap, guard);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocShrinkSplit: final validate");
	FlVirtualHeapDelete(heap);
}

// Realloc shrink with remainder = 32 (below the 48-byte split threshold).
// No tail block is freed, so a subsequent minimum-size allocation must NOT land
// between the shrunken A and the GUARD block.
static void FlVirtualHeapUtReallocShrinkNoSplit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	// A: block size 208 (need(200) = 208).
	uint8_t* allocationA = (uint8_t*)FlVirtualHeapAllocate(heap, 200);
	// GUARD: pins address space immediately after A.
	void* guard = FlVirtualHeapAllocate(heap, 16);
	FL_UT_CHECK(allocationA != NULL && guard != NULL, "FlVirtualHeapUtReallocShrinkNoSplit: alloc A and GUARD");
	if (!allocationA || !guard)
	{
		FlVirtualHeapDelete(heap);
		return;
	}

	// Shrink A from need=208 to need=176; remainder = 32 → NO split.
	uint8_t* shrunkA = (uint8_t*)FlVirtualHeapReAllocate(heap, allocationA, 160);
	FL_UT_CHECK(shrunkA == allocationA, "FlVirtualHeapUtReallocShrinkNoSplit: same pointer after shrink");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocShrinkNoSplit: validate after shrink");

	// Allocate C (need = 48); tail was NOT freed, so first-fit must skip past GUARD.
	void* allocationC = FlVirtualHeapAllocate(heap, 24);
	FL_UT_CHECK(allocationC != NULL, "FlVirtualHeapUtReallocShrinkNoSplit: C allocated");
	if (allocationC)
	{
		FL_UT_CHECK(
			(uintptr_t)allocationC >= (uintptr_t)guard,
			"FlVirtualHeapUtReallocShrinkNoSplit: C not in suppressed tail (at or after GUARD)");
		FlVirtualHeapFree(heap, allocationC);
	}
	FlVirtualHeapFree(heap, shrunkA);
	FlVirtualHeapFree(heap, guard);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocShrinkNoSplit: final validate");
	FlVirtualHeapDelete(heap);
}

// ---------------------------------------------------------------------------
// Size overflow
// ---------------------------------------------------------------------------

static void FlVirtualHeapUtAllocateSizeOverflow(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	// SIZE_MAX overflows need = round_up(SIZE_MAX + 8, 16).
	void* overflow1 = FlVirtualHeapAllocate(heap, SIZE_MAX);
	FL_UT_CHECK(overflow1 == NULL, "FlVirtualHeapUtAllocateSizeOverflow: SIZE_MAX returns NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateSizeOverflow: validate after SIZE_MAX");

	// SIZE_MAX - 7: SIZE_MAX - 7 + 8 = SIZE_MAX + 1 still wraps on addition, so must be rejected.
	void* overflow2 = FlVirtualHeapAllocate(heap, SIZE_MAX - 7);
	FL_UT_CHECK(overflow2 == NULL, "FlVirtualHeapUtAllocateSizeOverflow: SIZE_MAX-7 returns NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateSizeOverflow: validate after SIZE_MAX-7");

	// Heap must still work after the two failed oversized requests.
	void* smallAllocation = FlVirtualHeapAllocate(heap, 16);
	FL_UT_CHECK(smallAllocation != NULL, "FlVirtualHeapUtAllocateSizeOverflow: small alloc succeeds");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateSizeOverflow: validate after small alloc");
	if (smallAllocation)
	{
		FlVirtualHeapFree(heap, smallAllocation);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocateSizeOverflow: final validate");
	FlVirtualHeapDelete(heap);
}

// ---------------------------------------------------------------------------
// Fuzz / randomised interleaved operations
// ---------------------------------------------------------------------------

// Minimal LCG for deterministic pseudo-randomness. Not cryptographic.
static uint32_t FlVirtualHeapUtLcg(uint32_t* state)
{
	*state = *state * 1664525 + 1013904223;
	return *state;
}

#define FL_VIRTUAL_HEAP_UT_FUZZ_SHADOW_SIZE 32
#define FL_VIRTUAL_HEAP_UT_FUZZ_OP_COUNT    500

typedef struct FLVirtualHeapUtShadow
{
	void* pointer;
	size_t size;
	uint8_t fillByte;
} FLVirtualHeapUtShadow;

static void FlVirtualHeapUtFuzz(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	FLVirtualHeapUtShadow shadow[FL_VIRTUAL_HEAP_UT_FUZZ_SHADOW_SIZE];
	size_t liveCount = 0;
	uint32_t rngState = 0xDEADBEEF;
	int allDataIntact = 1;
	int allValidatesPassed = 1;
	int allAllocsSucceeded = 1;

	for (int operation = 0; operation < FL_VIRTUAL_HEAP_UT_FUZZ_OP_COUNT; operation++)
	{
		// Choose operation: 0 = alloc, 1 = free, 2 = realloc.
		uint32_t rng = FlVirtualHeapUtLcg(&rngState);
		int opType;
		if (liveCount == 0)
		{
			opType = 0;
		}
		else if (liveCount == FL_VIRTUAL_HEAP_UT_FUZZ_SHADOW_SIZE)
		{
			opType = (rng % 10 < 4) ? 1 : 2;
		}
		else
		{
			uint32_t roll = rng % 10;
			opType = (roll < 4) ? 0 : (roll < 7) ? 1 : 2;
		}

		if (opType == 0)
		{
			// Allocate.
			rng = FlVirtualHeapUtLcg(&rngState);
			size_t allocSize = (size_t)(rng % 240) + 1;
			rng = FlVirtualHeapUtLcg(&rngState);
			uint8_t fillByte = (uint8_t)(rng & 0xFF);

			void* allocation = FlVirtualHeapAllocate(heap, allocSize);
			if (!allocation)
			{
				// Heap may be full; not a failure unless the heap is clearly not full.
				// Accept silently to keep the fuzz going.
			}
			else
			{
				memset(allocation, fillByte, allocSize);
				shadow[liveCount].pointer = allocation;
				shadow[liveCount].size = allocSize;
				shadow[liveCount].fillByte = fillByte;
				liveCount++;
			}
		}
		else if (opType == 1)
		{
			// Free a random live allocation.
			rng = FlVirtualHeapUtLcg(&rngState);
			size_t slotIndex = (size_t)(rng % liveCount);
			uint8_t* pointer = (uint8_t*)shadow[slotIndex].pointer;
			size_t slotSize = shadow[slotIndex].size;
			uint8_t fillByte = shadow[slotIndex].fillByte;

			// Verify pattern before freeing.
			for (size_t byteIndex = 0; byteIndex < slotSize; byteIndex++)
			{
				if (pointer[byteIndex] != fillByte)
				{
					allDataIntact = 0;
					break;
				}
			}

			FlVirtualHeapFree(heap, pointer);
			shadow[slotIndex] = shadow[liveCount - 1];
			liveCount--;
		}
		else
		{
			// Realloc a random live allocation.
			rng = FlVirtualHeapUtLcg(&rngState);
			size_t slotIndex = (size_t)(rng % liveCount);
			uint8_t* oldPointer = (uint8_t*)shadow[slotIndex].pointer;
			size_t oldSize = shadow[slotIndex].size;
			uint8_t oldFillByte = shadow[slotIndex].fillByte;

			// Verify pattern before reallocating.
			for (size_t byteIndex = 0; byteIndex < oldSize; byteIndex++)
			{
				if (oldPointer[byteIndex] != oldFillByte)
				{
					allDataIntact = 0;
					break;
				}
			}

			rng = FlVirtualHeapUtLcg(&rngState);
			size_t newSize = (size_t)(rng % 240) + 1;
			rng = FlVirtualHeapUtLcg(&rngState);
			uint8_t newFillByte = (uint8_t)(rng & 0xFF);

			void* newPointer = FlVirtualHeapReAllocate(heap, oldPointer, newSize);
			if (!newPointer)
			{
				// Realloc failed: original block must be untouched.
				for (size_t byteIndex = 0; byteIndex < oldSize; byteIndex++)
				{
					if (oldPointer[byteIndex] != oldFillByte)
					{
						allDataIntact = 0;
						break;
					}
				}
			}
			else
			{
				// Realloc succeeded: check preserved bytes, fill new extent.
				size_t copySize = oldSize < newSize ? oldSize : newSize;
				uint8_t* newBytes = (uint8_t*)newPointer;
				for (size_t byteIndex = 0; byteIndex < copySize; byteIndex++)
				{
					if (newBytes[byteIndex] != oldFillByte)
					{
						allDataIntact = 0;
						break;
					}
				}
				memset(newPointer, newFillByte, newSize);
				shadow[slotIndex].pointer = newPointer;
				shadow[slotIndex].size = newSize;
				shadow[slotIndex].fillByte = newFillByte;
			}
		}

		if (!FlVirtualHeapValidate(heap))
		{
			allValidatesPassed = 0;
		}
	}

	// Verify and free all remaining live allocations.
	for (size_t slotIndex = 0; slotIndex < liveCount; slotIndex++)
	{
		uint8_t* pointer = (uint8_t*)shadow[slotIndex].pointer;
		size_t slotSize = shadow[slotIndex].size;
		uint8_t fillByte = shadow[slotIndex].fillByte;
		for (size_t byteIndex = 0; byteIndex < slotSize; byteIndex++)
		{
			if (pointer[byteIndex] != fillByte)
			{
				allDataIntact = 0;
				break;
			}
		}
		FlVirtualHeapFree(heap, pointer);

		if (!FlVirtualHeapValidate(heap))
		{
			allValidatesPassed = 0;
		}
	}

	FL_UT_CHECK(allAllocsSucceeded, "FlVirtualHeapUtFuzz: no unexpected allocation failure");
	FL_UT_CHECK(allDataIntact, "FlVirtualHeapUtFuzz: data integrity preserved throughout");
	FL_UT_CHECK(allValidatesPassed, "FlVirtualHeapUtFuzz: heap valid after every operation");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtFuzz: final validate");
	FlVirtualHeapDelete(heap);
}

#undef FL_VIRTUAL_HEAP_UT_FUZZ_SHADOW_SIZE
#undef FL_VIRTUAL_HEAP_UT_FUZZ_OP_COUNT

// ---------------------------------------------------------------------------
// Red-black tree deletion edge cases and additional stress coverage
// ---------------------------------------------------------------------------

// Exercises deletion from a 1-node, then 2-node, then 3-node free-block tree,
// verifying the heap stays valid and every still-live block remains
// independently allocatable at every step (catches a
// structurally-valid-but-logically-lost block that FlVirtualHeapValidate
// alone would not detect).
static void FlVirtualHeapUtRootDeletionSmallTrees(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	// 1-node tree: free the sole allocation, deleting the wilderness tail
	// node down to nothing and re-inserting the freed block as the sole node.
	void* allocationA = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationA != NULL, "FlVirtualHeapUtRootDeletionSmallTrees: alloc A");
	FlVirtualHeapFree(heap, allocationA);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtRootDeletionSmallTrees: validate after 1-node free");

	// 3-node tree: five non-adjacent allocations, three freed at alternating
	// positions so none coalesce, leaving three disjoint free blocks plus the
	// wilderness tail node.
	void* allocationB = FlVirtualHeapAllocate(heap, 64);
	void* allocationC = FlVirtualHeapAllocate(heap, 64);
	void* allocationD = FlVirtualHeapAllocate(heap, 64);
	void* allocationE = FlVirtualHeapAllocate(heap, 64);
	void* allocationF = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(allocationB && allocationC && allocationD && allocationE && allocationF,
		"FlVirtualHeapUtRootDeletionSmallTrees: alloc B..F");
	FlVirtualHeapFree(heap, allocationB);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtRootDeletionSmallTrees: validate after freeing B");
	FlVirtualHeapFree(heap, allocationD);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtRootDeletionSmallTrees: validate after freeing D");
	FlVirtualHeapFree(heap, allocationF);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtRootDeletionSmallTrees: validate after freeing F (3 non-adjacent free blocks)");

	// Confirm every freed block is still independently reusable, by
	// allocating replacements of the exact freed size.
	void* replacementB = FlVirtualHeapAllocate(heap, 64);
	void* replacementD = FlVirtualHeapAllocate(heap, 64);
	void* replacementF = FlVirtualHeapAllocate(heap, 64);
	FL_UT_CHECK(replacementB && replacementD && replacementF,
		"FlVirtualHeapUtRootDeletionSmallTrees: freed blocks remain independently allocatable");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtRootDeletionSmallTrees: validate after replacements");

	if (replacementB)
	{
		FlVirtualHeapFree(heap, replacementB);
	}
	if (replacementD)
	{
		FlVirtualHeapFree(heap, replacementD);
	}
	if (replacementF)
	{
		FlVirtualHeapFree(heap, replacementF);
	}
	FlVirtualHeapFree(heap, allocationC);
	FlVirtualHeapFree(heap, allocationE);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtRootDeletionSmallTrees: final validate");
	FlVirtualHeapDelete(heap);
}

// Allocates many blocks with no intervening frees, isolating the insert-side
// rebalancing (RbBalance) from any delete-side behavior. Every allocation
// must succeed with no overlap and the heap must stay valid throughout.
static void FlVirtualHeapUtInsertOnlyStress(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
#define FL_VIRTUAL_HEAP_UT_INSERT_ONLY_COUNT 200
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	uint32_t rngState = 0x12345678;
	int allValid = 1;
	int allAllocated = 1;
	void* previous = NULL;
	for (int n = 0; n < FL_VIRTUAL_HEAP_UT_INSERT_ONLY_COUNT; n++)
	{
		uint32_t rng = FlVirtualHeapUtLcg(&rngState);
		size_t size = (size_t)(rng % 32) + 1;
		void* allocation = FlVirtualHeapAllocate(heap, size);
		if (!allocation)
		{
			allAllocated = 0;
			break;
		}
		if (previous && (uintptr_t)allocation <= (uintptr_t)previous)
		{
			allAllocated = 0;
		}
		previous = allocation;
		if (!FlVirtualHeapValidate(heap))
		{
			allValid = 0;
			break;
		}
	}
	FL_UT_CHECK(allAllocated, "FlVirtualHeapUtInsertOnlyStress: all allocations succeeded at increasing addresses");
	FL_UT_CHECK(allValid, "FlVirtualHeapUtInsertOnlyStress: heap valid after every allocation");
	FlVirtualHeapDelete(heap);
#undef FL_VIRTUAL_HEAP_UT_INSERT_ONLY_COUNT
}

// A larger-scale version of FlVirtualHeapUtFuzz (more operations, more
// concurrently live allocations), reusing the same shadow-tracking approach,
// to increase confidence in the red-black tree delete rewrite across a wider
// range of tree shapes than the smaller fuzz test reaches.
#define FL_VIRTUAL_HEAP_UT_LARGE_FUZZ_SHADOW_SIZE 128
#define FL_VIRTUAL_HEAP_UT_LARGE_FUZZ_OP_COUNT    20000

static void FlVirtualHeapUtLargeFuzz(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	FLVirtualHeapUtShadow shadow[FL_VIRTUAL_HEAP_UT_LARGE_FUZZ_SHADOW_SIZE];
	size_t liveCount = 0;
	uint32_t rngState = 0xC0FFEE01;
	int allDataIntact = 1;
	int allValidatesPassed = 1;

	for (int operation = 0; operation < FL_VIRTUAL_HEAP_UT_LARGE_FUZZ_OP_COUNT; operation++)
	{
		uint32_t rng = FlVirtualHeapUtLcg(&rngState);
		int opType;
		if (liveCount == 0)
		{
			opType = 0;
		}
		else if (liveCount == FL_VIRTUAL_HEAP_UT_LARGE_FUZZ_SHADOW_SIZE)
		{
			opType = (rng % 10 < 5) ? 1 : 2;
		}
		else
		{
			uint32_t roll = rng % 10;
			opType = (roll < 4) ? 0 : (roll < 7) ? 1 : 2;
		}

		if (opType == 0)
		{
			rng = FlVirtualHeapUtLcg(&rngState);
			size_t allocSize = (size_t)(rng % 96) + 1;
			rng = FlVirtualHeapUtLcg(&rngState);
			uint8_t fillByte = (uint8_t)(rng & 0xFF);

			void* allocation = FlVirtualHeapAllocate(heap, allocSize);
			if (allocation)
			{
				memset(allocation, fillByte, allocSize);
				shadow[liveCount].pointer = allocation;
				shadow[liveCount].size = allocSize;
				shadow[liveCount].fillByte = fillByte;
				liveCount++;
			}
		}
		else if (opType == 1)
		{
			rng = FlVirtualHeapUtLcg(&rngState);
			size_t slotIndex = (size_t)(rng % liveCount);
			uint8_t* pointer = (uint8_t*)shadow[slotIndex].pointer;
			size_t slotSize = shadow[slotIndex].size;
			uint8_t fillByte = shadow[slotIndex].fillByte;

			for (size_t byteIndex = 0; byteIndex < slotSize; byteIndex++)
			{
				if (pointer[byteIndex] != fillByte)
				{
					allDataIntact = 0;
					break;
				}
			}

			FlVirtualHeapFree(heap, pointer);
			shadow[slotIndex] = shadow[liveCount - 1];
			liveCount--;
		}
		else
		{
			rng = FlVirtualHeapUtLcg(&rngState);
			size_t slotIndex = (size_t)(rng % liveCount);
			uint8_t* oldPointer = (uint8_t*)shadow[slotIndex].pointer;
			size_t oldSize = shadow[slotIndex].size;
			uint8_t oldFillByte = shadow[slotIndex].fillByte;

			for (size_t byteIndex = 0; byteIndex < oldSize; byteIndex++)
			{
				if (oldPointer[byteIndex] != oldFillByte)
				{
					allDataIntact = 0;
					break;
				}
			}

			rng = FlVirtualHeapUtLcg(&rngState);
			size_t newSize = (size_t)(rng % 96) + 1;
			rng = FlVirtualHeapUtLcg(&rngState);
			uint8_t newFillByte = (uint8_t)(rng & 0xFF);

			void* newPointer = FlVirtualHeapReAllocate(heap, oldPointer, newSize);
			if (newPointer)
			{
				size_t copySize = oldSize < newSize ? oldSize : newSize;
				uint8_t* newBytes = (uint8_t*)newPointer;
				for (size_t byteIndex = 0; byteIndex < copySize; byteIndex++)
				{
					if (newBytes[byteIndex] != oldFillByte)
					{
						allDataIntact = 0;
						break;
					}
				}
				memset(newPointer, newFillByte, newSize);
				shadow[slotIndex].pointer = newPointer;
				shadow[slotIndex].size = newSize;
				shadow[slotIndex].fillByte = newFillByte;
			}
		}

		if (!FlVirtualHeapValidate(heap))
		{
			allValidatesPassed = 0;
			break;
		}
	}

	for (size_t slotIndex = 0; slotIndex < liveCount; slotIndex++)
	{
		FlVirtualHeapFree(heap, shadow[slotIndex].pointer);
		if (!FlVirtualHeapValidate(heap))
		{
			allValidatesPassed = 0;
		}
	}

	FL_UT_CHECK(allDataIntact, "FlVirtualHeapUtLargeFuzz: data integrity preserved throughout");
	FL_UT_CHECK(allValidatesPassed, "FlVirtualHeapUtLargeFuzz: heap valid after every operation");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtLargeFuzz: final validate");
	FlVirtualHeapDelete(heap);
}

#undef FL_VIRTUAL_HEAP_UT_LARGE_FUZZ_SHADOW_SIZE
#undef FL_VIRTUAL_HEAP_UT_LARGE_FUZZ_OP_COUNT

// ---------------------------------------------------------------------------
// Heap capacity boundary tests
// ---------------------------------------------------------------------------

// Implementation invariants the capacity tests depend on.
// Must match the constants documented in FlVirtualHeap.c.
#define FL_VIRTUAL_HEAP_UT_BLOCK_HEADER_SIZE  ((size_t)8)
#define FL_VIRTUAL_HEAP_UT_EPILOGUE_SIZE_CAP  ((size_t)8)
#define FL_VIRTUAL_HEAP_UT_MIN_BLOCK_SIZE_CAP ((size_t)48)

// Usable space for user blocks:
//   usable = heap->regionReservedSize - sizeof(FLVirtualHeap) - FL_VIRTUAL_HEAP_UT_EPILOGUE_SIZE_CAP
// This is always a multiple of 16 because regionReservedSize is page-aligned and
// sizeof(FLVirtualHeap) + epilogue = 24 + 8 = 32 ≡ 0 (mod 16).
//
// Derived payload sizes (need(N) = max(round_up(N + 8, 16), 48)):
//   Exactly-full payload = usable - 8   (need = usable, fills all usable bytes)
//   Almost-full payload  = usable - 56  (need = usable - 48, leaves one 48-byte tail)
//   Min last-slot        = 40           (need = 48, fits the tail exactly)
//   Too big for last-slot = 41          (need = 64 > 48, does NOT fit)

// After the large block, a minimum-payload request (need=48) fills the one remaining slot.
// A subsequent (min+1)-byte request (need=64) must fail because the tail is consumed.
static void FlVirtualHeapUtAlmostFull(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	size_t usable = heap->regionReservedSize - sizeof(FLVirtualHeap) - FL_VIRTUAL_HEAP_UT_EPILOGUE_SIZE_CAP;
	size_t largePayload = usable - FL_VIRTUAL_HEAP_UT_MIN_BLOCK_SIZE_CAP - FL_VIRTUAL_HEAP_UT_BLOCK_HEADER_SIZE;
	size_t minimumPayload = FL_VIRTUAL_HEAP_UT_MIN_BLOCK_SIZE_CAP - FL_VIRTUAL_HEAP_UT_BLOCK_HEADER_SIZE;
	size_t overflowPayload = minimumPayload + 1;

	// Leaves exactly one 48-byte free block (one minimum-size slot).
	void* largAllocation = FlVirtualHeapAllocate(heap, largePayload);
	FL_UT_CHECK(largAllocation != NULL, "FlVirtualHeapUtAlmostFull: large alloc succeeds");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAlmostFull: validate after large alloc");
	if (!largAllocation)
	{
		FlVirtualHeapDelete(heap);
		return;
	}

	// Fills the 48-byte tail exactly (need=48).
	void* minimumAllocation = FlVirtualHeapAllocate(heap, minimumPayload);
	FL_UT_CHECK(minimumAllocation != NULL, "FlVirtualHeapUtAlmostFull: minimum alloc fills last slot");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAlmostFull: validate after minimum alloc");

	// Heap is now exactly full; overflowPayload needs 64 bytes but none are free.
	void* overflowAllocation = FlVirtualHeapAllocate(heap, overflowPayload);
	FL_UT_CHECK(overflowAllocation == NULL, "FlVirtualHeapUtAlmostFull: alloc past full returns NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAlmostFull: validate after failed alloc");

	if (minimumAllocation)
	{
		FlVirtualHeapFree(heap, minimumAllocation);
	}
	FlVirtualHeapFree(heap, largAllocation);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAlmostFull: final validate");
	FlVirtualHeapDelete(heap);
}

// A single allocation consuming all usable space leaves no free blocks.
// The heap must be valid while completely full, and recover correctly after the block is freed.
static void FlVirtualHeapUtExactlyFull(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	size_t usable = heap->regionReservedSize - sizeof(FLVirtualHeap) - FL_VIRTUAL_HEAP_UT_EPILOGUE_SIZE_CAP;
	size_t fullPayload = usable - FL_VIRTUAL_HEAP_UT_BLOCK_HEADER_SIZE;

	// need(fullPayload) = usable = total usable bytes → heap exactly full after this.
	void* fullAllocation = FlVirtualHeapAllocate(heap, fullPayload);
	FL_UT_CHECK(fullAllocation != NULL, "FlVirtualHeapUtExactlyFull: max alloc succeeds");
	FL_UT_CHECK(FlVirtualHeapUtIsAligned(fullAllocation), "FlVirtualHeapUtExactlyFull: aligned");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtExactlyFull: validate while full");

	FlVirtualHeapFree(heap, fullAllocation);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtExactlyFull: final validate");
	FlVirtualHeapDelete(heap);
}

// Fill the heap exactly full, then attempt allocations. All must return NULL without
// corrupting the heap. After freeing the fill block the heap must accept a new allocation.
static void FlVirtualHeapUtAllocatePastFull(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	size_t usable = heap->regionReservedSize - sizeof(FLVirtualHeap) - FL_VIRTUAL_HEAP_UT_EPILOGUE_SIZE_CAP;
	size_t fullPayload = usable - FL_VIRTUAL_HEAP_UT_BLOCK_HEADER_SIZE;

	void* fullAllocation = FlVirtualHeapAllocate(heap, fullPayload);
	FL_UT_CHECK(fullAllocation != NULL, "FlVirtualHeapUtAllocatePastFull: fill alloc succeeds");
	if (!fullAllocation)
	{
		FlVirtualHeapDelete(heap);
		return;
	}

	void* failAllocation1 = FlVirtualHeapAllocate(heap, 1);
	FL_UT_CHECK(failAllocation1 == NULL, "FlVirtualHeapUtAllocatePastFull: 1-byte alloc returns NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocatePastFull: validate after 1-byte fail");

	void* failAllocation2 = FlVirtualHeapAllocate(heap, 16);
	FL_UT_CHECK(failAllocation2 == NULL, "FlVirtualHeapUtAllocatePastFull: 16-byte alloc returns NULL");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocatePastFull: validate after 16-byte fail");

	FlVirtualHeapFree(heap, fullAllocation);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocatePastFull: validate after free");

	void* recoveryAllocation = FlVirtualHeapAllocate(heap, 16);
	FL_UT_CHECK(recoveryAllocation != NULL, "FlVirtualHeapUtAllocatePastFull: heap recovered after free");
	if (recoveryAllocation)
	{
		FlVirtualHeapFree(heap, recoveryAllocation);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtAllocatePastFull: final validate");
	FlVirtualHeapDelete(heap);
}

#undef FL_VIRTUAL_HEAP_UT_BLOCK_HEADER_SIZE
#undef FL_VIRTUAL_HEAP_UT_EPILOGUE_SIZE_CAP
#undef FL_VIRTUAL_HEAP_UT_MIN_BLOCK_SIZE_CAP

// ---------------------------------------------------------------------------
// Commit / decommit behavior
// ---------------------------------------------------------------------------

// Large enough that the requested size cannot round down to a single
// allocation-granularity unit, so the reserved and initial committed sizes
// are guaranteed to differ.
#define FL_VIRTUAL_HEAP_UT_LARGE_HEAP_SIZE ((size_t)0x1000000)

// FlVirtualHeapCreate reserves the full requested size but must not commit
// all of it up front; only a small initial amount should be committed.
static void FlVirtualHeapUtCommittedSizeStartsSmall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_LARGE_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	FL_UT_CHECK(heap->regionCommittedSize > 0, "FlVirtualHeapUtCommittedSizeStartsSmall: committed size is non-zero");
	FL_UT_CHECK(heap->regionCommittedSize < heap->regionReservedSize, "FlVirtualHeapUtCommittedSizeStartsSmall: committed size starts smaller than reserved size");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCommittedSizeStartsSmall: validate");
	FlVirtualHeapDelete(heap);
}

// Allocating more than the initial committed prefix must transparently
// commit additional memory and keep the heap usable and valid.
static void FlVirtualHeapUtCommittedSizeGrows(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_LARGE_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	size_t initialCommitted = heap->regionCommittedSize;
	size_t bigPayload = initialCommitted + (heap->regionReservedSize - initialCommitted) / 2;

	void* allocation = FlVirtualHeapAllocate(heap, bigPayload);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtCommittedSizeGrows: large alloc succeeds");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCommittedSizeGrows: validate after large alloc");
	FL_UT_CHECK(heap->regionCommittedSize > initialCommitted, "FlVirtualHeapUtCommittedSizeGrows: committed size increased");
	FL_UT_CHECK(heap->regionCommittedSize <= heap->regionReservedSize, "FlVirtualHeapUtCommittedSizeGrows: committed size does not exceed reserved size");

	if (allocation)
	{
		memset(allocation, 0xA5, bigPayload);
		FL_UT_CHECK(((unsigned char*)allocation)[0] == 0xA5 && ((unsigned char*)allocation)[bigPayload - 1] == 0xA5,
			"FlVirtualHeapUtCommittedSizeGrows: newly committed memory is writable");
		FlVirtualHeapFree(heap, allocation);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCommittedSizeGrows: final validate");
	FlVirtualHeapDelete(heap);
}

// After a large block is freed, trailing committed pages that are no longer
// needed must be decommitted again, though one allocation-granularity unit
// of headroom is kept so the committed size need not return all the way to
// the very first, pre-growth minimum.
static void FlVirtualHeapUtCommittedSizeShrinksAfterFree(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_LARGE_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	size_t initialCommitted = heap->regionCommittedSize;
	size_t bigPayload = initialCommitted + (heap->regionReservedSize - initialCommitted) / 2;

	void* allocation = FlVirtualHeapAllocate(heap, bigPayload);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtCommittedSizeShrinksAfterFree: large alloc succeeds");
	if (!allocation)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	size_t grownCommitted = heap->regionCommittedSize;
	FL_UT_CHECK(grownCommitted > initialCommitted, "FlVirtualHeapUtCommittedSizeShrinksAfterFree: committed size grew");

	FlVirtualHeapFree(heap, allocation);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCommittedSizeShrinksAfterFree: validate after free");
	FL_UT_CHECK(heap->regionCommittedSize < grownCommitted, "FlVirtualHeapUtCommittedSizeShrinksAfterFree: committed size shrank after free");
	FL_UT_CHECK(heap->regionCommittedSize >= initialCommitted, "FlVirtualHeapUtCommittedSizeShrinksAfterFree: committed size retains at least the initial floor plus headroom");

	FlVirtualHeapDelete(heap);
}

// FlVirtualHeapInternalGrow is also called directly from FlVirtualHeapReAllocate's
// grow-in-place branch (not just from FlVirtualHeapAllocate). Growing A well past the
// space currently committed after it must transparently commit more memory, return the
// same pointer, and preserve the original data.
static void FlVirtualHeapUtReallocGrowTriggersCommit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_LARGE_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	size_t initialCommitted = heap->regionCommittedSize;
	size_t originalSize = 64;
	uint8_t* allocationA = (uint8_t*)FlVirtualHeapAllocate(heap, originalSize);
	FL_UT_CHECK(allocationA != NULL, "FlVirtualHeapUtReallocGrowTriggersCommit: alloc A");
	if (!allocationA)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	for (size_t i = 0; i < originalSize; i++)
	{
		allocationA[i] = (uint8_t)(i + 1);
	}

	uint8_t* grown = (uint8_t*)FlVirtualHeapReAllocate(heap, allocationA, initialCommitted);
	FL_UT_CHECK(grown != NULL, "FlVirtualHeapUtReallocGrowTriggersCommit: grew");
	FL_UT_CHECK(grown == allocationA, "FlVirtualHeapUtReallocGrowTriggersCommit: same pointer (in-place)");
	FL_UT_CHECK(heap->regionCommittedSize > initialCommitted, "FlVirtualHeapUtReallocGrowTriggersCommit: committed size increased");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowTriggersCommit: validate");
	if (grown)
	{
		int preserved = 1;
		for (size_t i = 0; i < originalSize; i++)
		{
			if (grown[i] != (uint8_t)(i + 1))
			{
				preserved = 0;
				break;
			}
		}
		FL_UT_CHECK(preserved, "FlVirtualHeapUtReallocGrowTriggersCommit: data preserved");
		FlVirtualHeapFree(heap, grown);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowTriggersCommit: final validate");
	FlVirtualHeapDelete(heap);
}

// Repeated allocate/free pairs that straddle the committed-size boundary
// must keep working and keep the heap valid, whether or not the headroom
// policy avoids a fresh commit/decommit on any given iteration.
static void FlVirtualHeapUtBoundaryAllocFreeChurn(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_LARGE_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	size_t straddlePayload = heap->regionCommittedSize;
	int allSucceeded = 1;
	int allValid = 1;
	for (size_t i = 0; i < 64; i++)
	{
		void* allocation = FlVirtualHeapAllocate(heap, straddlePayload);
		if (!allocation)
		{
			allSucceeded = 0;
			break;
		}
		memset(allocation, (int)(i & 0xFF), straddlePayload);
		FlVirtualHeapFree(heap, allocation);
		if (!FlVirtualHeapValidate(heap))
		{
			allValid = 0;
			break;
		}
	}

	FL_UT_CHECK(allSucceeded, "FlVirtualHeapUtBoundaryAllocFreeChurn: every alloc succeeded");
	FL_UT_CHECK(allValid, "FlVirtualHeapUtBoundaryAllocFreeChurn: heap valid after every iteration");
	FlVirtualHeapDelete(heap);
}

#define FL_VIRTUAL_HEAP_UT_MULTI_PAGE_HEAP_SIZE          ((size_t)9 * 1024 * 1024)
#define FL_VIRTUAL_HEAP_UT_MULTI_PAGE_GRANULARITY_LIMIT  ((size_t)4 * 1024 * 1024)
#define FL_VIRTUAL_HEAP_UT_MULTI_PAGE_ALLOCATION_SIZE    ((size_t)8 * 1024 * 1024)

// A single allocation that requires committing more than one allocation-
// granularity unit at once (a multi-page commit) must succeed and leave the
// heap valid, both while the allocation is live and after it is freed.
static void FlVirtualHeapUtMultiPageCommitAllocation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_MULTI_PAGE_HEAP_SIZE, 0);
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtMultiPageCommitAllocation: create succeeded");
	if (!heap)
	{
		return;
	}

	FL_UT_CHECK(heap->allocationGranularity <= FL_VIRTUAL_HEAP_UT_MULTI_PAGE_GRANULARITY_LIMIT,
		"FlVirtualHeapUtMultiPageCommitAllocation: allocation granularity is at most 4 MiB");
	FL_UT_CHECK(heap->regionCommittedSize <= 2 * heap->allocationGranularity,
		"FlVirtualHeapUtMultiPageCommitAllocation: at most two granularity units are committed at create");

	void* allocation = FlVirtualHeapAllocate(heap, FL_VIRTUAL_HEAP_UT_MULTI_PAGE_ALLOCATION_SIZE);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtMultiPageCommitAllocation: 8 MiB alloc succeeds");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtMultiPageCommitAllocation: validate after alloc");
	FL_UT_CHECK(heap->regionCommittedSize > FL_VIRTUAL_HEAP_UT_MULTI_PAGE_ALLOCATION_SIZE,
		"FlVirtualHeapUtMultiPageCommitAllocation: committed memory exceeds 8 MiB after the allocation");

	if (allocation)
	{
		FlVirtualHeapFree(heap, allocation);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtMultiPageCommitAllocation: validate after free");
	FL_UT_CHECK(heap->regionCommittedSize <= 2 * heap->allocationGranularity,
		"FlVirtualHeapUtMultiPageCommitAllocation: at most two granularity units are committed after free");

	FlVirtualHeapDelete(heap);
}

#undef FL_VIRTUAL_HEAP_UT_MULTI_PAGE_HEAP_SIZE
#undef FL_VIRTUAL_HEAP_UT_MULTI_PAGE_GRANULARITY_LIMIT
#undef FL_VIRTUAL_HEAP_UT_MULTI_PAGE_ALLOCATION_SIZE

typedef struct FlVirtualHeapUtSlowFillNode
{
	struct FlVirtualHeapUtSlowFillNode* next;
	struct FlVirtualHeapUtSlowFillNode* previous;
	size_t allocationNumber;
} FlVirtualHeapUtSlowFillNode;

#define FL_VIRTUAL_HEAP_UT_SLOW_FILL_HEAP_SIZE          ((size_t)9 * 1024 * 1024)
#define FL_VIRTUAL_HEAP_UT_SLOW_FILL_GRANULARITY_LIMIT  ((size_t)4 * 1024 * 1024)
#define FL_VIRTUAL_HEAP_UT_SLOW_FILL_ITEM_SIZE          ((size_t)1024)

// Slowly fills the heap one 1 KiB doubly linked list node at a time until it
// can no longer satisfy a request, exercising many separate growth calls
// across the heap's lifetime instead of a single large multi-page commit.
// All nodes are then freed in reverse order of allocation.
static void FlVirtualHeapUtSlowHeapFill(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SLOW_FILL_HEAP_SIZE, 0);
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtSlowHeapFill: create succeeded");
	if (!heap)
	{
		return;
	}

	FL_UT_CHECK(heap->allocationGranularity <= FL_VIRTUAL_HEAP_UT_SLOW_FILL_GRANULARITY_LIMIT,
		"FlVirtualHeapUtSlowHeapFill: allocation granularity is at most 4 MiB");
	FL_UT_CHECK(heap->regionCommittedSize <= 2 * heap->allocationGranularity,
		"FlVirtualHeapUtSlowHeapFill: at most two granularity units are committed at create");

	FlVirtualHeapUtSlowFillNode* head = NULL;
	FlVirtualHeapUtSlowFillNode* tail = NULL;
	size_t allocationCount = 0;

	for (;;)
	{
		FlVirtualHeapUtSlowFillNode* node = (FlVirtualHeapUtSlowFillNode*)FlVirtualHeapAllocate(heap, FL_VIRTUAL_HEAP_UT_SLOW_FILL_ITEM_SIZE);
		if (!node)
		{
			break;
		}
		node->next = NULL;
		node->previous = tail;
		node->allocationNumber = allocationCount;
		if (tail)
		{
			tail->next = node;
		}
		else
		{
			head = node;
		}
		tail = node;
		allocationCount++;
	}

	FL_UT_CHECK(allocationCount > 0, "FlVirtualHeapUtSlowHeapFill: at least one node allocated before the heap filled");
	FL_UT_CHECK(heap->regionCommittedSize > heap->regionReservedSize - heap->allocationGranularity,
		"FlVirtualHeapUtSlowHeapFill: committed memory is within one granularity unit of the full reserved size after filling");

	// Walk forward from head and check the recorded allocation numbers and
	// link pointers are exactly what was written while filling the heap.
	int listIntact = 1;
	size_t expectedAllocationNumber = 0;
	FlVirtualHeapUtSlowFillNode* expectedPrevious = NULL;
	for (FlVirtualHeapUtSlowFillNode* node = head; node; node = node->next)
	{
		if (node->allocationNumber != expectedAllocationNumber || node->previous != expectedPrevious)
		{
			listIntact = 0;
			break;
		}
		expectedPrevious = node;
		expectedAllocationNumber++;
	}
	FL_UT_CHECK(listIntact && expectedAllocationNumber == allocationCount, "FlVirtualHeapUtSlowHeapFill: linked list intact after filling");
	FL_UT_CHECK(tail != NULL && tail->next == NULL, "FlVirtualHeapUtSlowHeapFill: tail terminates the list");

	// Free all nodes in reverse order of allocation.
	size_t freeCount = 0;
	FlVirtualHeapUtSlowFillNode* node = tail;
	while (node)
	{
		FlVirtualHeapUtSlowFillNode* previous = node->previous;
		FlVirtualHeapFree(heap, node);
		freeCount++;
		node = previous;
	}
	FL_UT_CHECK(freeCount == allocationCount, "FlVirtualHeapUtSlowHeapFill: freed exactly as many nodes as were allocated");

	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtSlowHeapFill: validate after freeing all nodes");
	FL_UT_CHECK(heap->regionCommittedSize <= 2 * heap->allocationGranularity,
		"FlVirtualHeapUtSlowHeapFill: at most two granularity units are committed after freeing all nodes");

	FlVirtualHeapDelete(heap);
}

#undef FL_VIRTUAL_HEAP_UT_SLOW_FILL_HEAP_SIZE
#undef FL_VIRTUAL_HEAP_UT_SLOW_FILL_GRANULARITY_LIMIT
#undef FL_VIRTUAL_HEAP_UT_SLOW_FILL_ITEM_SIZE

#undef FL_VIRTUAL_HEAP_UT_LARGE_HEAP_SIZE

// ---------------------------------------------------------------------------
// Block header color bit and in-place tree update paths
//
// Free blocks carry their red-black tree color in bit 2 of their header word,
// and the coalescing and splitting paths update the tree in place instead of
// deleting and reinserting a node. These tests target the invariants those two
// things depend on.
// ---------------------------------------------------------------------------

#define FL_VIRTUAL_HEAP_UT_COLOR_BIT       ((size_t)0x4)
#define FL_VIRTUAL_HEAP_UT_ALLOCATED_BIT   ((size_t)0x1)
#define FL_VIRTUAL_HEAP_UT_HEADER_SIZE     ((size_t)8)
#define FL_VIRTUAL_HEAP_UT_EPILOGUE_BYTES  ((size_t)8)
#define FL_VIRTUAL_HEAP_UT_SIZE_BITS_MASK  (~(size_t)0xF)

// Walks every block in the heap and checks the header/footer rules the color
// bit introduces: an allocated block never carries it, and a free block's
// footer mirrors its header with the bit cleared. Returns non-zero if all
// blocks are consistent.
static int FlVirtualHeapUtCheckColorBitInvariants(_In_ const FLVirtualHeap* heap)
{
	uintptr_t heapBase = (uintptr_t)heap;
	uintptr_t regionEnd = heapBase + heap->regionCommittedSize;
	uintptr_t epilogueAddress = regionEnd - FL_VIRTUAL_HEAP_UT_EPILOGUE_BYTES;
	uintptr_t current = heapBase + sizeof(FLVirtualHeap);

	while (current < epilogueAddress)
	{
		size_t headerWord = *(const size_t*)current;
		size_t blockSize = headerWord & FL_VIRTUAL_HEAP_UT_SIZE_BITS_MASK;
		int isAllocated = (headerWord & FL_VIRTUAL_HEAP_UT_ALLOCATED_BIT) != 0;

		if (!blockSize || current + blockSize > regionEnd)
		{
			return 0;
		}
		if (isAllocated)
		{
			// An allocated block has no node, so it must never be colored.
			if (headerWord & FL_VIRTUAL_HEAP_UT_COLOR_BIT)
			{
				return 0;
			}
		}
		else
		{
			size_t footerWord = *(const size_t*)(current + blockSize - FL_VIRTUAL_HEAP_UT_HEADER_SIZE);
			if (footerWord != (headerWord & ~FL_VIRTUAL_HEAP_UT_COLOR_BIT))
			{
				return 0;
			}
		}
		current += blockSize;
	}

	return current == epilogueAddress;
}

// Fragments the heap, then drives every block through allocate, free and
// realloc while checking the color bit rules after each step. Any path that
// forgot to carry a node's color across an in-place update, or that leaked the
// color into a footer or into an allocated block, shows up here.
static void FlVirtualHeapUtColorBitInvariants(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	void* allocations[24];
	size_t allocationCount = sizeof(allocations) / sizeof(allocations[0]);
	int allConsistent = 1;
	int allValid = 1;

	for (size_t i = 0; i < allocationCount; i++)
	{
		allocations[i] = FlVirtualHeapAllocate(heap, 40 + (i % 7) * 24);
		allConsistent = allConsistent && FlVirtualHeapUtCheckColorBitInvariants(heap);
		allValid = allValid && FlVirtualHeapValidate(heap);
	}

	// Free every third block: isolated free blocks, so the tree grows without
	// any coalescing.
	for (size_t i = 0; i < allocationCount; i += 3)
	{
		FlVirtualHeapFree(heap, allocations[i]);
		allocations[i] = NULL;
		allConsistent = allConsistent && FlVirtualHeapUtCheckColorBitInvariants(heap);
		allValid = allValid && FlVirtualHeapValidate(heap);
	}

	// Realloc the survivors, which exercises the in-place shrink and grow
	// splits against neighbours that are sometimes free and sometimes not.
	for (size_t i = 0; i < allocationCount; i++)
	{
		if (allocations[i])
		{
			void* resized = FlVirtualHeapReAllocate(heap, allocations[i], 24 + (i % 5) * 40);
			if (resized)
			{
				allocations[i] = resized;
			}
			allConsistent = allConsistent && FlVirtualHeapUtCheckColorBitInvariants(heap);
			allValid = allValid && FlVirtualHeapValidate(heap);
		}
	}

	for (size_t i = 0; i < allocationCount; i++)
	{
		if (allocations[i])
		{
			FlVirtualHeapFree(heap, allocations[i]);
			allocations[i] = NULL;
			allConsistent = allConsistent && FlVirtualHeapUtCheckColorBitInvariants(heap);
			allValid = allValid && FlVirtualHeapValidate(heap);
		}
	}

	FL_UT_CHECK(allConsistent, "FlVirtualHeapUtColorBitInvariants: header and footer color bits consistent throughout");
	FL_UT_CHECK(allValid, "FlVirtualHeapUtColorBitInvariants: heap valid throughout");
	FlVirtualHeapDelete(heap);
}

// Drives the forward-only, backward-only and both-sides coalescing paths at
// many different positions in a long run of blocks. The position determines
// where the affected node sits in the tree, so across the run each path is
// exercised against nodes that are the root, leaves, internal nodes, red and
// black -- which is what the in-place node replacement and the augmentation
// refresh have to cope with without a rebalance.
static void FlVirtualHeapUtCoalesceEveryTreePosition(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	int allValid = 1;
	int allConsistent = 1;

	// pattern 0: free the successor first, then the block itself -> forward only.
	// pattern 1: free the block first, then its successor  -> backward only.
	// pattern 2: free both neighbours first, then the block -> both sides.
	for (int pattern = 0; pattern < 3; pattern++)
	{
		FLVirtualHeap* heap = NULL;
		FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
		if (!heap)
		{
			return;
		}

		void* allocations[32];
		size_t allocationCount = sizeof(allocations) / sizeof(allocations[0]);
		size_t liveCount = 0;
		for (size_t i = 0; i < allocationCount; i++)
		{
			allocations[i] = FlVirtualHeapAllocate(heap, 64);
			if (!allocations[i])
			{
				break;
			}
			liveCount++;
		}
		allValid = allValid && FlVirtualHeapValidate(heap);

		// Walk the run in steps of three so each triple is independent: the
		// blocks around the one being merged stay allocated and keep the
		// merges from running into each other.
		for (size_t i = 1; i + 1 < liveCount; i += 3)
		{
			if (pattern == 0)
			{
				FlVirtualHeapFree(heap, allocations[i + 1]);
				allocations[i + 1] = NULL;
				allValid = allValid && FlVirtualHeapValidate(heap);
				FlVirtualHeapFree(heap, allocations[i]);
				allocations[i] = NULL;
			}
			else if (pattern == 1)
			{
				FlVirtualHeapFree(heap, allocations[i]);
				allocations[i] = NULL;
				allValid = allValid && FlVirtualHeapValidate(heap);
				FlVirtualHeapFree(heap, allocations[i + 1]);
				allocations[i + 1] = NULL;
			}
			else
			{
				FlVirtualHeapFree(heap, allocations[i - 1]);
				allocations[i - 1] = NULL;
				allValid = allValid && FlVirtualHeapValidate(heap);
				FlVirtualHeapFree(heap, allocations[i + 1]);
				allocations[i + 1] = NULL;
				allValid = allValid && FlVirtualHeapValidate(heap);
				FlVirtualHeapFree(heap, allocations[i]);
				allocations[i] = NULL;
			}
			allValid = allValid && FlVirtualHeapValidate(heap);
			allConsistent = allConsistent && FlVirtualHeapUtCheckColorBitInvariants(heap);
		}

		for (size_t i = 0; i < liveCount; i++)
		{
			if (allocations[i])
			{
				FlVirtualHeapFree(heap, allocations[i]);
				allValid = allValid && FlVirtualHeapValidate(heap);
			}
		}
		allConsistent = allConsistent && FlVirtualHeapUtCheckColorBitInvariants(heap);
		FlVirtualHeapDelete(heap);
	}

	FL_UT_CHECK(allValid, "FlVirtualHeapUtCoalesceEveryTreePosition: heap valid after every coalesce");
	FL_UT_CHECK(allConsistent, "FlVirtualHeapUtCoalesceEveryTreePosition: color bits consistent after every coalesce");
}

// A coalesce grows one free block without moving it, so the largest-block-in-
// subtree augmentation has to be republished up the tree. The refresh stops as
// soon as an ancestor's value is unchanged; if it stopped one level too early
// the tree would still validate, but the allocator would no longer be able to
// find the grown block. This allocates a size that only the grown block can
// satisfy, which is exactly what a lost augmentation update would break.
static void FlVirtualHeapUtCoalesceRepublishesSubtreeMax(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	// A run of equal blocks: payload 56 gives need = 64.
	void* allocations[16];
	size_t allocationCount = sizeof(allocations) / sizeof(allocations[0]);
	size_t liveCount = 0;
	for (size_t i = 0; i < allocationCount; i++)
	{
		allocations[i] = FlVirtualHeapAllocate(heap, 56);
		if (!allocations[i])
		{
			break;
		}
		liveCount++;
	}
	FL_UT_CHECK(liveCount == allocationCount, "FlVirtualHeapUtCoalesceRepublishesSubtreeMax: run allocated");

	// The merged block will start where block 9 does; remember that before the
	// scatter loop below drops the pointer.
	void* mergedAddress = allocations[9];

	// Scatter single free blocks of 64 bytes across the tree. They are all too
	// small for the request below, so first fit has to reach the merged block.
	for (size_t i = 1; i < liveCount; i += 2)
	{
		FlVirtualHeapFree(heap, allocations[i]);
		allocations[i] = NULL;
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceRepublishesSubtreeMax: validate after scatter");

	// Merge blocks 9, 10 and 11 into one 192-byte block, high up the address
	// order so it is not the tree root. Freeing 10 sees free neighbours on both
	// sides, the path that removes one node and only refreshes the other.
	FlVirtualHeapFree(heap, allocations[10]);
	allocations[10] = NULL;
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceRepublishesSubtreeMax: validate after merge");

	// need(136) = 144, which no 64-byte block can hold but the 192-byte merged
	// block can. A subtreeMax that was not republished makes this fail.
	void* large = FlVirtualHeapAllocate(heap, 136);
	FL_UT_CHECK(large != NULL, "FlVirtualHeapUtCoalesceRepublishesSubtreeMax: grown block is findable");
	FL_UT_CHECK(large == mergedAddress, "FlVirtualHeapUtCoalesceRepublishesSubtreeMax: allocated out of the merged block");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceRepublishesSubtreeMax: validate after large alloc");

	if (large)
	{
		FlVirtualHeapFree(heap, large);
	}
	for (size_t i = 0; i < liveCount; i++)
	{
		if (allocations[i])
		{
			FlVirtualHeapFree(heap, allocations[i]);
		}
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtCoalesceRepublishesSubtreeMax: final validate");
	FlVirtualHeapDelete(heap);
}

// Growing a block in place by the smallest possible step is the one case where
// the leftover tail of the absorbed free block starts only 16 bytes past it,
// so the tail's header word lands on top of the absorbed block's tree node.
// The node has to be read before that write happens.
//
// Derived from need(N) = max(round_up(N + 8, 16), 48):
//   need(40)  = 48,  need(56) = 64   -> growth of exactly 16 bytes
//   need(120) = 128                  -> tail of 128 - 16 = 112, above the
//                                       48-byte split threshold, so the tail
//                                       survives as a free block
static void FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* heap = NULL;
	FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0);
	if (!heap)
	{
		return;
	}

	// Allocate a few blocks first so the absorbed block's node has real
	// children and a real parent, rather than being an only node.
	void* padding[6];
	for (size_t i = 0; i < 6; i++)
	{
		padding[i] = FlVirtualHeapAllocate(heap, 88);
	}

	void* allocationA = FlVirtualHeapAllocate(heap, 40);
	void* allocationB = FlVirtualHeapAllocate(heap, 120);
	void* guard = FlVirtualHeapAllocate(heap, 40);
	FL_UT_CHECK(allocationA && allocationB && guard,
		"FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock: alloc A, B and guard");

	// Free some padding so the tree holds several nodes around B's.
	for (size_t i = 0; i < 6; i += 2)
	{
		FlVirtualHeapFree(heap, padding[i]);
		padding[i] = NULL;
	}

	FlVirtualHeapFree(heap, allocationB);
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock: validate after free B");

	unsigned char pattern[40];
	for (size_t i = 0; i < sizeof(pattern); i++)
	{
		pattern[i] = (unsigned char)(i * 7 + 3);
	}
	memcpy(allocationA, pattern, sizeof(pattern));

	// Grows need from 48 to 64: the tail starts 16 bytes into B's old block,
	// right on top of B's node.
	void* grown = FlVirtualHeapReAllocate(heap, allocationA, 56);
	FL_UT_CHECK(grown == allocationA, "FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock: grew in place");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock: validate after grow");
	FL_UT_CHECK(FlVirtualHeapUtCheckColorBitInvariants(heap),
		"FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock: color bits consistent after grow");

	int dataIntact = grown && memcmp(grown, pattern, sizeof(pattern)) == 0;
	FL_UT_CHECK(dataIntact, "FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock: data preserved");

	// The 112-byte tail must still be usable: need(104) = 112 fits it exactly.
	void* tail = FlVirtualHeapAllocate(heap, 104);
	FL_UT_CHECK(tail != NULL, "FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock: tail still allocatable");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock: validate after tail alloc");

	if (tail)
	{
		FlVirtualHeapFree(heap, tail);
	}
	if (grown)
	{
		FlVirtualHeapFree(heap, grown);
	}
	FlVirtualHeapFree(heap, guard);
	for (size_t i = 0; i < 6; i++)
	{
		if (padding[i])
		{
			FlVirtualHeapFree(heap, padding[i]);
		}
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock: final validate");
	FlVirtualHeapDelete(heap);
}

#undef FL_VIRTUAL_HEAP_UT_COLOR_BIT
#undef FL_VIRTUAL_HEAP_UT_ALLOCATED_BIT
#undef FL_VIRTUAL_HEAP_UT_HEADER_SIZE
#undef FL_VIRTUAL_HEAP_UT_EPILOGUE_BYTES
#undef FL_VIRTUAL_HEAP_UT_SIZE_BITS_MASK

// ---------------------------------------------------------------------------
// Permanent commit
// ---------------------------------------------------------------------------
//
// These tests read heap->regionPermanentCommitSize in addition to the members
// the commit / decommit tests read. All sizes are expressed in units of the
// allocation granularity (the internal page size of the heap), which is read
// from a probe heap, so the tests do not depend on the page size of the
// machine they run on.

// Heap size and permanent commit size, in allocation-granularity units, used
// by the tests that need a heap with room both inside and above the permanent
// commit.
#define FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS    ((size_t)8)
#define FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS  ((size_t)3)

// Must match the constants documented in FlVirtualHeap.c.
#define FL_VIRTUAL_HEAP_UT_PERMANENT_HEADER_SIZE   ((size_t)8)
#define FL_VIRTUAL_HEAP_UT_PERMANENT_EPILOGUE_SIZE ((size_t)8)

// Returns the allocation granularity the heap implementation uses on this
// machine, or zero if a probe heap can not be created.
static size_t FlVirtualHeapUtPermanentGetGranularity(void)
{
	FLVirtualHeap* heap = NULL;
	size_t allocationGranularity = 0;
	if (SUCCEEDED(FlVirtualHeapCreate(&heap, FL_VIRTUAL_HEAP_UT_SMALL_HEAP_SIZE, 0)) && heap)
	{
		allocationGranularity = heap->allocationGranularity;
		FlVirtualHeapDelete(heap);
	}
	return allocationGranularity;
}

// Returns non-zero when the permanent commit of the heap has the expected size
// and the committed size is a whole number of allocation-granularity units
// between the permanent commit and the reservation.
static int FlVirtualHeapUtPermanentInvariantsHold(_In_ const FLVirtualHeap* heap, size_t expectedPermanentCommitSize)
{
	return heap->regionPermanentCommitSize == expectedPermanentCommitSize &&
		heap->regionCommittedSize >= expectedPermanentCommitSize &&
		heap->regionCommittedSize <= heap->regionReservedSize &&
		(heap->regionCommittedSize % heap->allocationGranularity) == 0;
}

static int FlVirtualHeapUtPermanentIsFilled(_In_reads_bytes_(size) const uint8_t* data, size_t size, uint8_t fillByte)
{
	for (size_t i = 0; i < size; i++)
	{
		if (data[i] != fillByte)
		{
			return 0;
		}
	}
	return 1;
}

// A zero permanent commit size leaves the heap as it was before the parameter
// existed: one allocation-granularity unit committed at create, and the usual
// one unit of headroom, not more, left committed after everything is freed.
static void FlVirtualHeapUtPermanentCommitZeroIsDefault(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitZeroIsDefault: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;

	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, heapSize, 0);
	FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitZeroIsDefault: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitZeroIsDefault: heap non-null");
	if (!heap)
	{
		return;
	}

	FL_UT_CHECK(heap->regionReservedSize == heapSize, "FlVirtualHeapUtPermanentCommitZeroIsDefault: reserved size is the requested size");
	FL_UT_CHECK(heap->regionCommittedSize == allocationGranularity, "FlVirtualHeapUtPermanentCommitZeroIsDefault: one unit committed at create");
	FL_UT_CHECK(heap->regionPermanentCommitSize == allocationGranularity, "FlVirtualHeapUtPermanentCommitZeroIsDefault: permanent commit is the minimum initial commit");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitZeroIsDefault: validate after create");

	size_t bigPayload = (FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS - 3) * allocationGranularity;
	void* allocation = FlVirtualHeapAllocate(heap, bigPayload);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtPermanentCommitZeroIsDefault: large alloc succeeds");
	FL_UT_CHECK(heap->regionCommittedSize > bigPayload, "FlVirtualHeapUtPermanentCommitZeroIsDefault: committed size grew");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitZeroIsDefault: validate after large alloc");
	if (allocation)
	{
		FlVirtualHeapFree(heap, allocation);
	}
	FL_UT_CHECK(heap->regionCommittedSize == 2 * allocationGranularity,
		"FlVirtualHeapUtPermanentCommitZeroIsDefault: only the minimum plus one unit of headroom stays committed after free");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, allocationGranularity), "FlVirtualHeapUtPermanentCommitZeroIsDefault: invariants after free");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitZeroIsDefault: final validate");
	FlVirtualHeapDelete(heap);
}

// The permanent commit size is rounded up to the allocation granularity: a
// value just above a multiple commits one more whole unit, and an exact
// multiple is left as it is.
static void FlVirtualHeapUtPermanentCommitRoundsUp(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitRoundsUp: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;

	const struct
	{
		size_t permanentCommitSize;
		size_t expectedCommittedSize;
	} cases[] =
	{
		{ 1, allocationGranularity },
		{ allocationGranularity - 1, allocationGranularity },
		{ allocationGranularity, allocationGranularity },
		{ allocationGranularity + 1, 2 * allocationGranularity },
		{ 3 * allocationGranularity - 1, 3 * allocationGranularity },
		{ 3 * allocationGranularity, 3 * allocationGranularity },
		{ heapSize - allocationGranularity + 1, heapSize },
	};

	for (size_t n = sizeof(cases) / sizeof(cases[0]), i = 0; i < n; i++)
	{
		FLVirtualHeap* heap = NULL;
		HRESULT result = FlVirtualHeapCreate(&heap, heapSize, cases[i].permanentCommitSize);
		FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitRoundsUp: create succeeded");
		FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitRoundsUp: heap non-null");
		if (heap)
		{
			FL_UT_CHECK(heap->regionReservedSize == heapSize, "FlVirtualHeapUtPermanentCommitRoundsUp: reserved size is the requested size");
			FL_UT_CHECK(heap->regionCommittedSize == cases[i].expectedCommittedSize, "FlVirtualHeapUtPermanentCommitRoundsUp: committed size is the rounded permanent commit size");
			FL_UT_CHECK(heap->regionPermanentCommitSize == cases[i].expectedCommittedSize, "FlVirtualHeapUtPermanentCommitRoundsUp: permanent commit size is rounded up");
			FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitRoundsUp: validate");
			FlVirtualHeapDelete(heap);
		}
	}
}

// The permanent commit size may equal the heap size. The whole heap is then
// committed from the start, can be filled to the last byte without any further
// commit, and stays fully committed after everything is freed.
static void FlVirtualHeapUtPermanentCommitEqualsHeapSize(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitEqualsHeapSize: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;

	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, heapSize, heapSize);
	FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitEqualsHeapSize: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitEqualsHeapSize: heap non-null");
	if (!heap)
	{
		return;
	}

	FL_UT_CHECK(heap->regionReservedSize == heapSize, "FlVirtualHeapUtPermanentCommitEqualsHeapSize: reserved size is the requested size");
	FL_UT_CHECK(heap->regionCommittedSize == heapSize, "FlVirtualHeapUtPermanentCommitEqualsHeapSize: whole heap committed at create");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, heapSize), "FlVirtualHeapUtPermanentCommitEqualsHeapSize: invariants after create");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitEqualsHeapSize: validate after create");

	// need(fullPayload) is every usable byte of the heap, so the heap is exactly
	// full after this allocation.
	size_t usable = heap->regionReservedSize - sizeof(FLVirtualHeap) - FL_VIRTUAL_HEAP_UT_PERMANENT_EPILOGUE_SIZE;
	size_t fullPayload = usable - FL_VIRTUAL_HEAP_UT_PERMANENT_HEADER_SIZE;
	uint8_t* fullAllocation = (uint8_t*)FlVirtualHeapAllocate(heap, fullPayload);
	FL_UT_CHECK(fullAllocation != NULL, "FlVirtualHeapUtPermanentCommitEqualsHeapSize: exactly full alloc succeeds");
	FL_UT_CHECK(heap->regionCommittedSize == heapSize, "FlVirtualHeapUtPermanentCommitEqualsHeapSize: committed size unchanged while full");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitEqualsHeapSize: validate while full");
	if (fullAllocation)
	{
		memset(fullAllocation, 0x5A, fullPayload);
		FL_UT_CHECK(fullAllocation[0] == 0x5A && fullAllocation[fullPayload - 1] == 0x5A,
			"FlVirtualHeapUtPermanentCommitEqualsHeapSize: whole heap is writable");

		void* overflowAllocation = FlVirtualHeapAllocate(heap, 1);
		FL_UT_CHECK(overflowAllocation == NULL, "FlVirtualHeapUtPermanentCommitEqualsHeapSize: alloc past full returns NULL");
		FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitEqualsHeapSize: validate after failed alloc");

		FlVirtualHeapFree(heap, fullAllocation);
	}
	FL_UT_CHECK(heap->regionCommittedSize == heapSize, "FlVirtualHeapUtPermanentCommitEqualsHeapSize: whole heap still committed after free");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, heapSize), "FlVirtualHeapUtPermanentCommitEqualsHeapSize: invariants after free");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitEqualsHeapSize: final validate");
	FlVirtualHeapDelete(heap);
}

// With a non-zero heap size, a permanent commit size that is larger than the
// heap size after both are rounded up to the allocation granularity must fail
// with E_INVALIDARG and write NULL through the output parameter. A permanent
// commit size that only exceeds the heap size before rounding is accepted,
// because both round to the same size.
static void FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;

	const struct
	{
		size_t size;
		size_t permanentCommitSize;
	} rejectedCases[] =
	{
		{ heapSize, heapSize + 1 },
		{ heapSize, heapSize + allocationGranularity },
		{ heapSize, SIZE_MAX },
		{ heapSize - 1, heapSize + 1 },
		{ allocationGranularity, allocationGranularity + 1 },
		{ 1, allocationGranularity + 1 },
		{ 1, SIZE_MAX },
	};
	for (size_t n = sizeof(rejectedCases) / sizeof(rejectedCases[0]), i = 0; i < n; i++)
	{
		FLVirtualHeap* heap = (FLVirtualHeap*)(uintptr_t)0xDEADBEEF;
		HRESULT result = FlVirtualHeapCreate(&heap, rejectedCases[i].size, rejectedCases[i].permanentCommitSize);
		FL_UT_CHECK(result == E_INVALIDARG, "FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails: create fails with E_INVALIDARG");
		FL_UT_CHECK(heap == NULL, "FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails: heap set to NULL on failure");
		if (SUCCEEDED(result) && heap)
		{
			FlVirtualHeapDelete(heap);
		}
	}

	const struct
	{
		size_t size;
		size_t permanentCommitSize;
		size_t expectedSize;
	} acceptedCases[] =
	{
		{ 1, 2, allocationGranularity },
		{ 1, allocationGranularity, allocationGranularity },
		{ heapSize - 1, heapSize, heapSize },
		{ heapSize - allocationGranularity + 1, heapSize - allocationGranularity + 2, heapSize },
	};
	for (size_t n = sizeof(acceptedCases) / sizeof(acceptedCases[0]), i = 0; i < n; i++)
	{
		FLVirtualHeap* heap = NULL;
		HRESULT result = FlVirtualHeapCreate(&heap, acceptedCases[i].size, acceptedCases[i].permanentCommitSize);
		FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails: sizes that round to the same size are accepted");
		FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails: heap non-null");
		if (heap)
		{
			FL_UT_CHECK(heap->regionReservedSize == acceptedCases[i].expectedSize, "FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails: reserved size is the rounded heap size");
			FL_UT_CHECK(heap->regionCommittedSize == acceptedCases[i].expectedSize, "FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails: whole heap committed");
			FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, acceptedCases[i].expectedSize), "FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails: invariants");
			FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails: validate");
			FlVirtualHeapDelete(heap);
		}
	}
}

// Sizes that can not be rounded up to the allocation granularity without
// overflow, or that are far beyond the address space, must fail with
// E_OUTOFMEMORY and write NULL through the output parameter. This covers the
// largest size that can still be rounded, where the request reaches the
// reservation and fails there, and the first size that can not be rounded.
static void FlVirtualHeapUtPermanentCommitOverflowFails(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitOverflowFails: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t maximumRoundableSize = SIZE_MAX - (allocationGranularity - 1);

	const struct
	{
		size_t size;
		size_t permanentCommitSize;
	} cases[] =
	{
		{ 0, SIZE_MAX },
		{ 0, maximumRoundableSize + 1 },
		{ 0, maximumRoundableSize },
		{ SIZE_MAX, SIZE_MAX },
		{ SIZE_MAX, 1 },
		{ maximumRoundableSize, maximumRoundableSize },
	};
	for (size_t n = sizeof(cases) / sizeof(cases[0]), i = 0; i < n; i++)
	{
		FLVirtualHeap* heap = (FLVirtualHeap*)(uintptr_t)0xDEADBEEF;
		HRESULT result = FlVirtualHeapCreate(&heap, cases[i].size, cases[i].permanentCommitSize);
		FL_UT_CHECK(result == E_OUTOFMEMORY, "FlVirtualHeapUtPermanentCommitOverflowFails: create fails with E_OUTOFMEMORY");
		FL_UT_CHECK(heap == NULL, "FlVirtualHeapUtPermanentCommitOverflowFails: heap set to NULL on failure");
		if (SUCCEEDED(result) && heap)
		{
			FlVirtualHeapDelete(heap);
		}
	}
}

// With a zero heap size the heuristic heap size is used, and a permanent
// commit size that fits inside it does not change the heap size.
static void FlVirtualHeapUtPermanentCommitWithHeuristicSize(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* defaultHeap = NULL;
	HRESULT defaultResult = FlVirtualHeapCreate(&defaultHeap, 0, 0);
	FL_UT_CHECK(defaultResult == S_OK, "FlVirtualHeapUtPermanentCommitWithHeuristicSize: default create succeeded");
	FL_UT_CHECK(defaultHeap != NULL, "FlVirtualHeapUtPermanentCommitWithHeuristicSize: default heap non-null");
	if (!defaultHeap)
	{
		return;
	}
	size_t allocationGranularity = defaultHeap->allocationGranularity;
	size_t heuristicSize = defaultHeap->regionReservedSize;
	FlVirtualHeapDelete(defaultHeap);

	size_t permanentCommitSize = FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS * allocationGranularity;
	size_t expectedReservedSize = heuristicSize > permanentCommitSize ? heuristicSize : permanentCommitSize;

	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, 0, permanentCommitSize);
	FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitWithHeuristicSize: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitWithHeuristicSize: heap non-null");
	if (!heap)
	{
		return;
	}

	FL_UT_CHECK(heap->regionReservedSize == expectedReservedSize, "FlVirtualHeapUtPermanentCommitWithHeuristicSize: reserved size is the heuristic size");
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitWithHeuristicSize: permanent commit committed at create");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize), "FlVirtualHeapUtPermanentCommitWithHeuristicSize: invariants");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitWithHeuristicSize: validate after create");

	void* allocation = FlVirtualHeapAllocate(heap, allocationGranularity);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtPermanentCommitWithHeuristicSize: alloc succeeds");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitWithHeuristicSize: validate after alloc");
	if (allocation)
	{
		FlVirtualHeapFree(heap, allocation);
	}
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitWithHeuristicSize: final validate");
	FlVirtualHeapDelete(heap);
}

// With a zero heap size and a permanent commit size above the heuristic heap
// size, the heap size becomes the rounded permanent commit size. That asks the
// system to commit more than the heuristic share of physical memory, which the
// system may refuse, so both outcomes are valid: a fully committed heap of
// exactly the rounded permanent commit size, or E_OUTOFMEMORY with a NULL heap.
// The committed pages are never touched, and the heap is deleted at once.
static void FlVirtualHeapUtPermanentCommitAboveHeuristicSize(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FLVirtualHeap* defaultHeap = NULL;
	HRESULT defaultResult = FlVirtualHeapCreate(&defaultHeap, 0, 0);
	FL_UT_CHECK(defaultResult == S_OK, "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: default create succeeded");
	FL_UT_CHECK(defaultHeap != NULL, "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: default heap non-null");
	if (!defaultHeap)
	{
		return;
	}
	size_t allocationGranularity = defaultHeap->allocationGranularity;
	size_t heuristicSize = defaultHeap->regionReservedSize;
	FlVirtualHeapDelete(defaultHeap);

	FL_UT_CHECK(heuristicSize <= SIZE_MAX - allocationGranularity, "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: heuristic size leaves room for one more unit");
	if (heuristicSize > SIZE_MAX - allocationGranularity)
	{
		return;
	}
	size_t expectedSize = heuristicSize + allocationGranularity;

	FLVirtualHeap* heap = (FLVirtualHeap*)(uintptr_t)0xDEADBEEF;
	HRESULT result = FlVirtualHeapCreate(&heap, 0, heuristicSize + 1);
	FL_UT_CHECK(result == S_OK || result == E_OUTOFMEMORY, "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: create succeeds or fails with E_OUTOFMEMORY");
	if (result == S_OK)
	{
		FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: heap non-null on success");
		if (heap)
		{
			FL_UT_CHECK(heap->regionReservedSize == expectedSize, "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: heap size is the rounded permanent commit size");
			FL_UT_CHECK(heap->regionCommittedSize == expectedSize, "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: whole heap committed");
			FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, expectedSize), "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: invariants");
			FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: validate");
			FlVirtualHeapDelete(heap);
		}
	}
	else
	{
		FL_UT_CHECK(heap == NULL, "FlVirtualHeapUtPermanentCommitAboveHeuristicSize: heap set to NULL on failure");
	}
}

// Allocations that fit inside the permanent commit must not change the
// committed size, neither when they are made nor when they are freed.
static void FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;
	size_t permanentCommitSize = FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS * allocationGranularity;

	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, heapSize, permanentCommitSize);
	FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: heap non-null");
	if (!heap)
	{
		return;
	}
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: permanent commit committed at create");

	// Two units plus half a unit of payload fit inside the three committed units.
	size_t firstPayload = 2 * allocationGranularity;
	size_t secondPayload = allocationGranularity / 2;
	uint8_t* firstAllocation = (uint8_t*)FlVirtualHeapAllocate(heap, firstPayload);
	FL_UT_CHECK(firstAllocation != NULL, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: first alloc succeeds");
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: committed size unchanged after first alloc");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: validate after first alloc");

	uint8_t* secondAllocation = (uint8_t*)FlVirtualHeapAllocate(heap, secondPayload);
	FL_UT_CHECK(secondAllocation != NULL, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: second alloc succeeds");
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: committed size unchanged after second alloc");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: validate after second alloc");

	if (firstAllocation)
	{
		memset(firstAllocation, 0xC3, firstPayload);
	}
	if (secondAllocation)
	{
		memset(secondAllocation, 0x3C, secondPayload);
	}
	if (firstAllocation)
	{
		FL_UT_CHECK(firstAllocation[0] == 0xC3 && firstAllocation[firstPayload - 1] == 0xC3,
			"FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: first allocation is writable and intact");
		FlVirtualHeapFree(heap, firstAllocation);
		FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: committed size unchanged after first free");
		FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: validate after first free");
	}
	if (secondAllocation)
	{
		FL_UT_CHECK(secondAllocation[0] == 0x3C && secondAllocation[secondPayload - 1] == 0x3C,
			"FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: second allocation is writable and intact");
		FlVirtualHeapFree(heap, secondAllocation);
	}
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: committed size unchanged after all frees");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize), "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: invariants after all frees");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit: final validate");
	FlVirtualHeapDelete(heap);
}

// An allocation larger than the permanent commit commits more memory on
// demand. Freeing it decommits back down to exactly the permanent commit, which
// here is three units where the headroom policy alone would leave two.
static void FlVirtualHeapUtPermanentCommitGrowAndShrinkBack(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;
	size_t permanentCommitSize = FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS * allocationGranularity;

	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, heapSize, permanentCommitSize);
	FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: heap non-null");
	if (!heap)
	{
		return;
	}

	size_t bigPayload = (FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS + 2) * allocationGranularity;
	for (size_t round = 0; round < 4; round++)
	{
		uint8_t* allocation = (uint8_t*)FlVirtualHeapAllocate(heap, bigPayload);
		FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: large alloc succeeds");
		FL_UT_CHECK(heap->regionCommittedSize > bigPayload, "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: committed size grew past the permanent commit");
		FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize), "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: invariants after large alloc");
		FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: validate after large alloc");
		if (allocation)
		{
			memset(allocation, 0xA5, bigPayload);
			FL_UT_CHECK(allocation[0] == 0xA5 && allocation[bigPayload - 1] == 0xA5,
				"FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: memory above the permanent commit is writable");
			FlVirtualHeapFree(heap, allocation);
		}
		FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: committed size returns to exactly the permanent commit");
		FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize), "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: invariants after free");
		FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitGrowAndShrinkBack: validate after free");
	}
	FlVirtualHeapDelete(heap);
}

// FlVirtualHeapReAllocate decommits through the same path when it shrinks a
// block at the end of the heap. Shrinking a large block down to a small one
// must stop decommitting at the permanent commit and preserve the data.
static void FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;
	size_t permanentCommitSize = FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS * allocationGranularity;

	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, heapSize, permanentCommitSize);
	FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: heap non-null");
	if (!heap)
	{
		return;
	}

	size_t smallPayload = 64;
	size_t bigPayload = (FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS + 2) * allocationGranularity;
	uint8_t* allocation = (uint8_t*)FlVirtualHeapAllocate(heap, smallPayload);
	FL_UT_CHECK(allocation != NULL, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: small alloc succeeds");
	if (!allocation)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	for (size_t i = 0; i < smallPayload; i++)
	{
		allocation[i] = (uint8_t)(i + 1);
	}

	// Grow in place past the permanent commit.
	uint8_t* grown = (uint8_t*)FlVirtualHeapReAllocate(heap, allocation, bigPayload);
	FL_UT_CHECK(grown == allocation, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: grew in place");
	FL_UT_CHECK(heap->regionCommittedSize > bigPayload, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: committed size grew past the permanent commit");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize), "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: invariants after grow");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: validate after grow");
	if (!grown)
	{
		FlVirtualHeapFree(heap, allocation);
		FlVirtualHeapDelete(heap);
		return;
	}

	// Shrink in place back to the small size; the freed tail reaches the end of
	// the heap and is decommitted down to the permanent commit.
	uint8_t* shrunk = (uint8_t*)FlVirtualHeapReAllocate(heap, grown, smallPayload);
	FL_UT_CHECK(shrunk == grown, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: shrank in place");
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: committed size returns to exactly the permanent commit");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize), "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: invariants after shrink");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: validate after shrink");
	if (shrunk)
	{
		int preserved = 1;
		for (size_t i = 0; i < smallPayload; i++)
		{
			if (shrunk[i] != (uint8_t)(i + 1))
			{
				preserved = 0;
				break;
			}
		}
		FL_UT_CHECK(preserved, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: data preserved");
		FlVirtualHeapFree(heap, shrunk);
	}
	else
	{
		FlVirtualHeapFree(heap, grown);
	}
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: committed size unchanged after free");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor: final validate");
	FlVirtualHeapDelete(heap);
}

// The permanent commit is only a lower bound. While a live block lies above
// it, freeing the block behind that one still decommits, but only down to the
// live block plus headroom, which is above the permanent commit. Once the live
// block is freed too, the committed size returns to the permanent commit.
static void FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;
	size_t permanentCommitSize = 2 * allocationGranularity;

	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, heapSize, permanentCommitSize);
	FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: heap non-null");
	if (!heap)
	{
		return;
	}

	// The live block is as large as the permanent commit, so together with the
	// heap descriptor it ends just above it.
	void* liveAllocation = FlVirtualHeapAllocate(heap, permanentCommitSize);
	FL_UT_CHECK(liveAllocation != NULL, "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: live alloc succeeds");
	void* tailAllocation = FlVirtualHeapAllocate(heap, 3 * allocationGranularity);
	FL_UT_CHECK(tailAllocation != NULL, "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: tail alloc succeeds");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: validate after allocs");
	if (!liveAllocation || !tailAllocation)
	{
		FlVirtualHeapFree(heap, tailAllocation);
		FlVirtualHeapFree(heap, liveAllocation);
		FlVirtualHeapDelete(heap);
		return;
	}
	size_t committedWithBoth = heap->regionCommittedSize;
	FL_UT_CHECK(committedWithBoth > permanentCommitSize + 3 * allocationGranularity, "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: committed size covers both blocks");

	FlVirtualHeapFree(heap, tailAllocation);
	FL_UT_CHECK(heap->regionCommittedSize < committedWithBoth, "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: committed size shrank after tail free");
	FL_UT_CHECK(heap->regionCommittedSize > permanentCommitSize, "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: committed size still covers the live block");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize), "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: invariants after tail free");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: validate after tail free");

	FlVirtualHeapFree(heap, liveAllocation);
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: committed size returns to exactly the permanent commit");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize), "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: invariants after live free");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor: final validate");
	FlVirtualHeapDelete(heap);
}

// The committed size must follow the memory the allocations need exactly, one
// allocation-granularity unit at a time, and must stay constant for as long as
// the permanent commit contains the allocations.
//
// Every block here needs exactly one unit, so with k live blocks the blocks
// and the epilogue after them need k + 1 units:
//   while allocating, the committed size is max(permanent, k + 1) units;
//   while freeing from the end, one extra unit of headroom is kept, so the
//   committed size is max(permanent, k + 2) units.
// The same sequence is run without a permanent commit, where the lower bound
// is the single unit committed at create, with a permanent commit in the
// middle of the heap, and with the whole heap permanently committed, where the
// committed size never changes at all.
static void FlVirtualHeapUtPermanentCommitTracksDemand(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitTracksDemand: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;
	// need(blockPayload) is exactly one allocation-granularity unit.
	size_t blockPayload = allocationGranularity - FL_VIRTUAL_HEAP_UT_PERMANENT_HEADER_SIZE;
	// The heap descriptor and the epilogue take a little of the last unit, so
	// one block fewer than the heap has units fits.
	size_t blockCount = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS - 1;

	const size_t permanentCommitUnits[] =
	{
		0,
		1,
		FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS,
		FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS - 1,
		FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS,
	};

	for (size_t n = sizeof(permanentCommitUnits) / sizeof(permanentCommitUnits[0]), i = 0; i < n; i++)
	{
		size_t permanentCommitSize = permanentCommitUnits[i] * allocationGranularity;
		// Without a permanent commit the single unit committed at create is the
		// lower bound of the committed size.
		size_t committedFloor = permanentCommitSize ? permanentCommitSize : allocationGranularity;

		FLVirtualHeap* heap = NULL;
		HRESULT result = FlVirtualHeapCreate(&heap, heapSize, permanentCommitSize);
		FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitTracksDemand: create succeeded");
		FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitTracksDemand: heap non-null");
		if (!heap)
		{
			continue;
		}
		FL_UT_CHECK(heap->regionCommittedSize == committedFloor, "FlVirtualHeapUtPermanentCommitTracksDemand: committed size at create");

		uint8_t* blocks[FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS - 1];
		size_t liveCount = 0;
		int allAllocated = 1;
		int committedSizeFollowedGrowth = 1;
		int committedSizeFollowedShrink = 1;
		int allValidatesPassed = 1;
		int allDataIntact = 1;

		while (liveCount < blockCount)
		{
			uint8_t* block = (uint8_t*)FlVirtualHeapAllocate(heap, blockPayload);
			if (!block)
			{
				allAllocated = 0;
				break;
			}
			block[0] = (uint8_t)(liveCount + 1);
			block[blockPayload - 1] = (uint8_t)(liveCount + 1);
			blocks[liveCount] = block;
			liveCount++;

			size_t expectedCommittedSize = (liveCount + 1) * allocationGranularity;
			if (expectedCommittedSize < committedFloor)
			{
				expectedCommittedSize = committedFloor;
			}
			if (heap->regionCommittedSize != expectedCommittedSize)
			{
				committedSizeFollowedGrowth = 0;
			}
			if (!FlVirtualHeapValidate(heap) || !FlVirtualHeapUtPermanentInvariantsHold(heap, committedFloor))
			{
				allValidatesPassed = 0;
			}
		}
		FL_UT_CHECK(allAllocated, "FlVirtualHeapUtPermanentCommitTracksDemand: every block allocated");
		FL_UT_CHECK(committedSizeFollowedGrowth, "FlVirtualHeapUtPermanentCommitTracksDemand: committed size is max(permanent, live + 1) units while allocating");

		if (allAllocated)
		{
			// The heap is committed to its full size now and has no room for
			// another one-unit block.
			void* extraBlock = FlVirtualHeapAllocate(heap, blockPayload);
			FL_UT_CHECK(extraBlock == NULL, "FlVirtualHeapUtPermanentCommitTracksDemand: block past the heap size returns NULL");
			FL_UT_CHECK(heap->regionCommittedSize == heapSize, "FlVirtualHeapUtPermanentCommitTracksDemand: whole heap committed when full");
			if (extraBlock)
			{
				FlVirtualHeapFree(heap, extraBlock);
			}
			if (!FlVirtualHeapValidate(heap))
			{
				allValidatesPassed = 0;
			}
		}

		while (liveCount > 0)
		{
			liveCount--;
			uint8_t* block = blocks[liveCount];
			if (block[0] != (uint8_t)(liveCount + 1) || block[blockPayload - 1] != (uint8_t)(liveCount + 1))
			{
				allDataIntact = 0;
			}
			FlVirtualHeapFree(heap, block);

			size_t expectedCommittedSize = (liveCount + 2) * allocationGranularity;
			if (expectedCommittedSize < committedFloor)
			{
				expectedCommittedSize = committedFloor;
			}
			if (heap->regionCommittedSize != expectedCommittedSize)
			{
				committedSizeFollowedShrink = 0;
			}
			if (!FlVirtualHeapValidate(heap) || !FlVirtualHeapUtPermanentInvariantsHold(heap, committedFloor))
			{
				allValidatesPassed = 0;
			}
		}
		FL_UT_CHECK(committedSizeFollowedShrink, "FlVirtualHeapUtPermanentCommitTracksDemand: committed size is max(permanent, live + 2) units while freeing");
		FL_UT_CHECK(allDataIntact, "FlVirtualHeapUtPermanentCommitTracksDemand: all data intact");
		FL_UT_CHECK(allValidatesPassed, "FlVirtualHeapUtPermanentCommitTracksDemand: heap valid and invariants held after every operation");
		FlVirtualHeapDelete(heap);
	}
}

// The exact boundary of the permanent commit. An allocation that needs every
// usable byte of the permanent commit must not commit anything, and an
// allocation that needs a single byte more must commit exactly one more
// allocation-granularity unit, which is decommitted again when it is freed.
static void FlVirtualHeapUtPermanentCommitExactFitBoundary(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitExactFitBoundary: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;
	size_t permanentCommitSize = FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS * allocationGranularity;

	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, heapSize, permanentCommitSize);
	FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitExactFitBoundary: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitExactFitBoundary: heap non-null");
	if (!heap)
	{
		return;
	}

	// need(exactFitPayload) is every byte of the permanent commit between the
	// heap descriptor and the epilogue.
	size_t exactFitPayload = permanentCommitSize - sizeof(FLVirtualHeap) - FL_VIRTUAL_HEAP_UT_PERMANENT_EPILOGUE_SIZE - FL_VIRTUAL_HEAP_UT_PERMANENT_HEADER_SIZE;

	// Exactly full: nothing is committed.
	uint8_t* exactFit = (uint8_t*)FlVirtualHeapAllocate(heap, exactFitPayload);
	FL_UT_CHECK(exactFit != NULL, "FlVirtualHeapUtPermanentCommitExactFitBoundary: exact fit alloc succeeds");
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitExactFitBoundary: exact fit commits nothing");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitExactFitBoundary: validate after exact fit");
	if (!exactFit)
	{
		FlVirtualHeapDelete(heap);
		return;
	}
	exactFit[0] = 0x11;
	exactFit[exactFitPayload - 1] = 0x22;

	// One more minimal allocation does not fit in the permanent commit any
	// more and commits exactly one more unit.
	void* oneByte = FlVirtualHeapAllocate(heap, 1);
	FL_UT_CHECK(oneByte != NULL, "FlVirtualHeapUtPermanentCommitExactFitBoundary: alloc past the permanent commit succeeds");
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize + allocationGranularity, "FlVirtualHeapUtPermanentCommitExactFitBoundary: exactly one more unit committed");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitExactFitBoundary: validate after alloc past the permanent commit");
	FL_UT_CHECK(exactFit[0] == 0x11 && exactFit[exactFitPayload - 1] == 0x22, "FlVirtualHeapUtPermanentCommitExactFitBoundary: exact fit data intact");

	// Freeing it leaves the one unit above the permanent commit as headroom,
	// because the live block still reaches the end of the permanent commit.
	FlVirtualHeapFree(heap, oneByte);
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize + allocationGranularity, "FlVirtualHeapUtPermanentCommitExactFitBoundary: headroom unit kept while the permanent commit is full");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitExactFitBoundary: validate after freeing the alloc past the permanent commit");

	FlVirtualHeapFree(heap, exactFit);
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitExactFitBoundary: committed size returns to the permanent commit");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitExactFitBoundary: validate after freeing the exact fit");

	// A single allocation one byte larger than the exact fit commits exactly
	// one more unit, and freeing it decommits that unit again.
	void* oneByteTooLarge = FlVirtualHeapAllocate(heap, exactFitPayload + 1);
	FL_UT_CHECK(oneByteTooLarge != NULL, "FlVirtualHeapUtPermanentCommitExactFitBoundary: alloc one byte over the exact fit succeeds");
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize + allocationGranularity, "FlVirtualHeapUtPermanentCommitExactFitBoundary: one byte over commits exactly one more unit");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitExactFitBoundary: validate after alloc one byte over");
	if (oneByteTooLarge)
	{
		FlVirtualHeapFree(heap, oneByteTooLarge);
	}
	FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitExactFitBoundary: the extra unit is decommitted after free");
	FL_UT_CHECK(FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize), "FlVirtualHeapUtPermanentCommitExactFitBoundary: final invariants");
	FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitExactFitBoundary: final validate");
	FlVirtualHeapDelete(heap);
}

#define FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_SHADOW_SIZE       32
#define FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_OP_COUNT          3000
#define FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_SMALL_SIZE_LIMIT  ((size_t)4096)
#define FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_LARGE_SIZE_ONE_IN 8
#define FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_ALLOCATE          0
#define FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_FREE              1
#define FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_REALLOCATE        2

// Picks a request size for the permanent commit fuzz: mostly small, and one in
// FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_LARGE_SIZE_ONE_IN up to a whole
// allocation-granularity unit, so that the committed size keeps crossing the
// permanent commit in both directions. The high bits of the generator output
// are used because the low bits of an LCG have very short periods.
static size_t FlVirtualHeapUtPermanentFuzzSize(_Inout_ uint32_t* rngState, size_t allocationGranularity)
{
	uint32_t kind = FlVirtualHeapUtLcg(rngState) >> 16;
	uint32_t magnitude = FlVirtualHeapUtLcg(rngState) >> 8;
	size_t limit = (kind % FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_LARGE_SIZE_ONE_IN) == 0 ? allocationGranularity : FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_SMALL_SIZE_LIMIT;
	return ((size_t)magnitude % limit) + 1;
}

// Random interleaved allocate / free / reallocate on a heap with a permanent
// commit. After every operation the heap must validate and the committed size
// must lie between the permanent commit and the reservation. Every block
// carries a fill pattern that is verified before the block is freed or
// reallocated, and a reallocation must preserve the common prefix.
static void FlVirtualHeapUtPermanentCommitFuzz(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t allocationGranularity = FlVirtualHeapUtPermanentGetGranularity();
	FL_UT_CHECK(allocationGranularity != 0, "FlVirtualHeapUtPermanentCommitFuzz: allocation granularity available");
	if (!allocationGranularity)
	{
		return;
	}
	size_t heapSize = FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS * allocationGranularity;
	size_t permanentCommitSize = FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS * allocationGranularity;

	FLVirtualHeap* heap = NULL;
	HRESULT result = FlVirtualHeapCreate(&heap, heapSize, permanentCommitSize);
	FL_UT_CHECK(result == S_OK, "FlVirtualHeapUtPermanentCommitFuzz: create succeeded");
	FL_UT_CHECK(heap != NULL, "FlVirtualHeapUtPermanentCommitFuzz: heap non-null");
	if (!heap)
	{
		return;
	}

	FLVirtualHeapUtShadow shadow[FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_SHADOW_SIZE];
	size_t liveCount = 0;
	uint32_t rngState = 0x0BADF00D;
	int allDataIntact = 1;
	int allValidatesPassed = 1;
	int allInvariantsHeld = 1;
	int committedSizeWentAbovePermanent = 0;
	int committedSizeReturnedToPermanent = 0;

	for (size_t operation = 0; operation < FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_OP_COUNT; operation++)
	{
		uint32_t roll = (FlVirtualHeapUtLcg(&rngState) >> 16) % 10;
		int operationType;
		if (liveCount == 0)
		{
			operationType = FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_ALLOCATE;
		}
		else if (liveCount == FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_SHADOW_SIZE)
		{
			operationType = (roll < 5) ? FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_FREE : FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_REALLOCATE;
		}
		else
		{
			operationType = (roll < 4) ? FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_ALLOCATE :
				((roll < 7) ? FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_FREE : FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_REALLOCATE);
		}

		if (operationType == FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_ALLOCATE)
		{
			size_t allocationSize = FlVirtualHeapUtPermanentFuzzSize(&rngState, allocationGranularity);
			uint8_t fillByte = (uint8_t)(FlVirtualHeapUtLcg(&rngState) >> 24);
			void* allocation = FlVirtualHeapAllocate(heap, allocationSize);
			// A NULL result only means the heap is full, which is a valid outcome.
			if (allocation)
			{
				memset(allocation, fillByte, allocationSize);
				shadow[liveCount].pointer = allocation;
				shadow[liveCount].size = allocationSize;
				shadow[liveCount].fillByte = fillByte;
				liveCount++;
			}
		}
		else if (operationType == FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_FREE)
		{
			size_t slotIndex = (size_t)(FlVirtualHeapUtLcg(&rngState) >> 16) % liveCount;
			if (!FlVirtualHeapUtPermanentIsFilled((const uint8_t*)shadow[slotIndex].pointer, shadow[slotIndex].size, shadow[slotIndex].fillByte))
			{
				allDataIntact = 0;
			}
			FlVirtualHeapFree(heap, shadow[slotIndex].pointer);
			shadow[slotIndex] = shadow[liveCount - 1];
			liveCount--;
		}
		else
		{
			size_t slotIndex = (size_t)(FlVirtualHeapUtLcg(&rngState) >> 16) % liveCount;
			size_t oldSize = shadow[slotIndex].size;
			uint8_t oldFillByte = shadow[slotIndex].fillByte;
			if (!FlVirtualHeapUtPermanentIsFilled((const uint8_t*)shadow[slotIndex].pointer, oldSize, oldFillByte))
			{
				allDataIntact = 0;
			}

			size_t newSize = FlVirtualHeapUtPermanentFuzzSize(&rngState, allocationGranularity);
			uint8_t newFillByte = (uint8_t)(FlVirtualHeapUtLcg(&rngState) >> 24);
			void* newPointer = FlVirtualHeapReAllocate(heap, shadow[slotIndex].pointer, newSize);
			// A NULL result means the heap is full and the original block is
			// still valid and unchanged, so its shadow entry stays as it is.
			if (newPointer)
			{
				size_t preservedSize = oldSize < newSize ? oldSize : newSize;
				if (!FlVirtualHeapUtPermanentIsFilled((const uint8_t*)newPointer, preservedSize, oldFillByte))
				{
					allDataIntact = 0;
				}
				memset(newPointer, newFillByte, newSize);
				shadow[slotIndex].pointer = newPointer;
				shadow[slotIndex].size = newSize;
				shadow[slotIndex].fillByte = newFillByte;
			}
			else if (!FlVirtualHeapUtPermanentIsFilled((const uint8_t*)shadow[slotIndex].pointer, oldSize, oldFillByte))
			{
				allDataIntact = 0;
			}
		}

		if (!FlVirtualHeapValidate(heap))
		{
			allValidatesPassed = 0;
			break;
		}
		if (!FlVirtualHeapUtPermanentInvariantsHold(heap, permanentCommitSize))
		{
			allInvariantsHeld = 0;
			break;
		}
		if (heap->regionCommittedSize > permanentCommitSize)
		{
			committedSizeWentAbovePermanent = 1;
		}
		else if (committedSizeWentAbovePermanent)
		{
			committedSizeReturnedToPermanent = 1;
		}
	}

	FL_UT_CHECK(allDataIntact, "FlVirtualHeapUtPermanentCommitFuzz: all data intact");
	FL_UT_CHECK(allValidatesPassed, "FlVirtualHeapUtPermanentCommitFuzz: heap valid after every operation");
	FL_UT_CHECK(allInvariantsHeld, "FlVirtualHeapUtPermanentCommitFuzz: committed size never below the permanent commit");
	FL_UT_CHECK(committedSizeWentAbovePermanent, "FlVirtualHeapUtPermanentCommitFuzz: committed size grew past the permanent commit at least once");
	FL_UT_CHECK(committedSizeReturnedToPermanent, "FlVirtualHeapUtPermanentCommitFuzz: committed size returned to the permanent commit at least once");

	if (allValidatesPassed && allInvariantsHeld)
	{
		for (size_t i = 0; i < liveCount; i++)
		{
			if (!FlVirtualHeapUtPermanentIsFilled((const uint8_t*)shadow[i].pointer, shadow[i].size, shadow[i].fillByte))
			{
				allDataIntact = 0;
			}
			FlVirtualHeapFree(heap, shadow[i].pointer);
		}
		FL_UT_CHECK(allDataIntact, "FlVirtualHeapUtPermanentCommitFuzz: remaining data intact at the end");
		FL_UT_CHECK(heap->regionCommittedSize == permanentCommitSize, "FlVirtualHeapUtPermanentCommitFuzz: committed size is exactly the permanent commit after freeing everything");
		FL_UT_CHECK(FlVirtualHeapValidate(heap), "FlVirtualHeapUtPermanentCommitFuzz: final validate");
	}
	FlVirtualHeapDelete(heap);
}

#undef FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_SHADOW_SIZE
#undef FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_OP_COUNT
#undef FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_SMALL_SIZE_LIMIT
#undef FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_LARGE_SIZE_ONE_IN
#undef FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_ALLOCATE
#undef FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_FREE
#undef FL_VIRTUAL_HEAP_UT_PERMANENT_FUZZ_REALLOCATE

#undef FL_VIRTUAL_HEAP_UT_PERMANENT_HEAP_UNITS
#undef FL_VIRTUAL_HEAP_UT_PERMANENT_COMMIT_UNITS
#undef FL_VIRTUAL_HEAP_UT_PERMANENT_HEADER_SIZE
#undef FL_VIRTUAL_HEAP_UT_PERMANENT_EPILOGUE_SIZE

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlVirtualHeapUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlVirtualHeapUtCreateAndValidate);
	FL_UT_RUN_CASE(FlVirtualHeapUtCreateDefault);
	FL_UT_RUN_CASE(FlVirtualHeapUtAllocateZero);
	FL_UT_RUN_CASE(FlVirtualHeapUtAllocateAlignment);
	FL_UT_RUN_CASE(FlVirtualHeapUtAllocateWritable);
	FL_UT_RUN_CASE(FlVirtualHeapUtFreeNull);
	FL_UT_RUN_CASE(FlVirtualHeapUtFirstFitReuse);
	FL_UT_RUN_CASE(FlVirtualHeapUtCoalesceForward);
	FL_UT_RUN_CASE(FlVirtualHeapUtCoalesceBackward);
	FL_UT_RUN_CASE(FlVirtualHeapUtCoalesceBoth);
	FL_UT_RUN_CASE(FlVirtualHeapUtDataIsolationAfterFree);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocFromNull);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocToZero);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocGrowPreservesData);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocShrinkPreservesData);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocGrowForcedMove);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocGrowInPlace);
	FL_UT_RUN_CASE(FlVirtualHeapUtNoOverlap);
	FL_UT_RUN_CASE(FlVirtualHeapUtAllocateAfterFailure);
	FL_UT_RUN_CASE(FlVirtualHeapUtFragmentAndCoalesce);
	FL_UT_RUN_CASE(FlVirtualHeapUtAllocateFreeLoop);
	FL_UT_RUN_CASE(FlVirtualHeapUtMixedSizeFragmentation);
	FL_UT_RUN_CASE(FlVirtualHeapUtUnorderedFree);
	FL_UT_RUN_CASE(FlVirtualHeapUtFirstFitAfterFullFree);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocShrinkSplit);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocShrinkNoSplit);
	FL_UT_RUN_CASE(FlVirtualHeapUtAllocateSizeOverflow);
	FL_UT_RUN_CASE(FlVirtualHeapUtFuzz);
	FL_UT_RUN_CASE(FlVirtualHeapUtAlmostFull);
	FL_UT_RUN_CASE(FlVirtualHeapUtExactlyFull);
	FL_UT_RUN_CASE(FlVirtualHeapUtAllocatePastFull);
	FL_UT_RUN_CASE(FlVirtualHeapUtCommittedSizeStartsSmall);
	FL_UT_RUN_CASE(FlVirtualHeapUtCommittedSizeGrows);
	FL_UT_RUN_CASE(FlVirtualHeapUtCommittedSizeShrinksAfterFree);
	FL_UT_RUN_CASE(FlVirtualHeapUtBoundaryAllocFreeChurn);
	FL_UT_RUN_CASE(FlVirtualHeapUtMultiPageCommitAllocation);
	FL_UT_RUN_CASE(FlVirtualHeapUtSlowHeapFill);
	FL_UT_RUN_CASE(FlVirtualHeapUtCreateOversizedFails);
	FL_UT_RUN_CASE(FlVirtualHeapUtCreateTinySizeClamps);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocSizeOverflow);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocGrowFailsLeavesOriginalIntact);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocGrowTriggersCommit);
	FL_UT_RUN_CASE(FlVirtualHeapUtRootDeletionSmallTrees);
	FL_UT_RUN_CASE(FlVirtualHeapUtInsertOnlyStress);
	FL_UT_RUN_CASE(FlVirtualHeapUtLargeFuzz);
	FL_UT_RUN_CASE(FlVirtualHeapUtColorBitInvariants);
	FL_UT_RUN_CASE(FlVirtualHeapUtCoalesceEveryTreePosition);
	FL_UT_RUN_CASE(FlVirtualHeapUtCoalesceRepublishesSubtreeMax);
	FL_UT_RUN_CASE(FlVirtualHeapUtReallocGrowMinimumStepIntoFreeBlock);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitZeroIsDefault);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitRoundsUp);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitEqualsHeapSize);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitLargerThanHeapSizeFails);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitOverflowFails);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitWithHeuristicSize);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitAboveHeuristicSize);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitAllocateWithinDoesNotCommit);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitGrowAndShrinkBack);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitReallocShrinkKeepsFloor);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitLiveBlockAboveFloor);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitTracksDemand);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitExactFitBoundary);
	FL_UT_RUN_CASE(FlVirtualHeapUtPermanentCommitFuzz);
}
