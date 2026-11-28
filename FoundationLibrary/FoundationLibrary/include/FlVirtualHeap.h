/*
	Virtual page backed heap implementation by Santtu S. Nyman.

	Version history
		version 0.9.0 2026-09-07
			Initial version.
		version 0.10.0 2026-11-14
			Added the permanent commit size parameter to FlVirtualHeapCreate.
		version 0.11.0 2026-11-26
			Added FlVirtualHeapAlignedAllocate and FlVirtualHeapAlignedReAllocate.
		version 0.11.1 2026-11-27
			Fixed the heap on 32-bit x86 targets. FLVirtualHeap was 20 bytes there
			instead of 40, so blocks started at 4 instead of 8 modulo 16 and
			payloads were not 16-byte aligned; Debug builds failed an assertion in
			FlVirtualHeapCreate and Release builds corrupted the heap. FLVirtualHeap
			is now padded to FL_VIRTUAL_HEAP_DESCRIPTOR_SIZE (40) bytes on 32-bit
			targets, so the block layout is the same on every target. The layout
			requirements are now checked at compile time.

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

#ifndef FL_VIRTUAL_HEAP_H
#define FL_VIRTUAL_HEAP_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include "flHRESULT.h"
#include "FlSAL.h"

// Minimum alignment in bytes for all heap allocations.
#define FL_VIRTUAL_HEAP_ALIGNMENT 0x10

// Evaluates to non-zero when N is a positive power of 2.
#define FL_VIRTUAL_HEAP_IS_POSITIVE_POWER_OF_2(N) (((N) - 1) < ((N) ^ ((N) - 1)))

// Rounds N up to the nearest multiple of P, where P must be a power of 2.
#define FL_VIRTUAL_HEAP_ROUND_UP_TO_POWER_OF_2(N, P) (((N) + ((P) - 1)) & ~((P) - 1))

// Size in bytes of FLVirtualHeap on every supported target. The first block of
// a heap starts this many bytes after the heap base address.
#define FL_VIRTUAL_HEAP_DESCRIPTOR_SIZE ((size_t)40)

// Node of the red-black tree of free blocks. The node lives in the first 32
// bytes of a free block's payload, so its address is always blockAddress + 8.
//
// The node carries no color field: a free block's header word holds the color
// in its bit 2 (see FL_VIRTUAL_HEAP_RED_FLAG in FlVirtualHeap.c). Keeping the
// color there is what makes room for parent, and the header word is loaded by
// the augmentation code anyway, so reading a node's color and its own block
// size costs a single load.
//
// The structure must not grow beyond 32 bytes: FL_VIRTUAL_HEAP_MIN_BLOCK_SIZE
// is 8 (header) + 32 (node) + 8 (footer), and every block must be large enough
// to hold a node so that any allocated block can be freed without
// reallocating. The node is 32 bytes on 64-bit targets and 16 bytes on 32-bit
// targets, where the rest of the 32 bytes is left unused.
typedef struct FLVirtualHeapNode
{
	struct FLVirtualHeapNode* left;
	struct FLVirtualHeapNode* right;
	struct FLVirtualHeapNode* parent;
	size_t subtreeMax;
} FLVirtualHeapNode;

// Heap descriptor located at the heap base address.
//
// regionReservedSize is the size in bytes of the reserved address range and
// regionCommittedSize is the size in bytes of its currently committed prefix.
// regionPermanentCommitSize is the size in bytes of the prefix that stays
// committed until the heap is deleted; regionCommittedSize never drops below
// it. All three are multiples of allocationGranularity, which is the internal
// page size of the heap, and
//     regionPermanentCommitSize <= regionCommittedSize <= regionReservedSize
// always holds.
//
// The structure must stay exactly FL_VIRTUAL_HEAP_DESCRIPTOR_SIZE (40) bytes
// on every target: block addresses are derived from its size and must be equal
// to 8 modulo FL_VIRTUAL_HEAP_ALIGNMENT. The five fields take 40 bytes on
// 64-bit targets but only 20 bytes on 32-bit targets, where padding fills the
// rest. The padding is never read or written.
typedef struct FLVirtualHeap
{
	FLVirtualHeapNode* treeRoot;
	size_t regionReservedSize;
	size_t regionCommittedSize;
	size_t allocationGranularity;
	size_t regionPermanentCommitSize;
#if defined(_M_IX86) || defined(__i386__)
	// Fills the space the pointer and the four size_t fields above leave free.
	uint8_t padding[FL_VIRTUAL_HEAP_DESCRIPTOR_SIZE - sizeof(FLVirtualHeapNode*) - 4 * sizeof(size_t)];
#endif
} FLVirtualHeap;

HRESULT FlVirtualHeapCreate(_Out_ FLVirtualHeap** heap, _In_ size_t size, _In_ size_t permanentCommitSize);
/*
	Procedure:
			FlVirtualHeapCreate

		Description:
			This procedure creates a new heap that can be used by other Fl heap functions.
			The function reserves the entire heap backing address range up front but only
			commits the permanent commit size of physical/page-file backed memory, or a
			small initial amount when no permanent commit size is given. Additional
			memory is committed on demand, in allocation granularity increments, as
			allocations require it, and trailing committed pages are decommitted again as
			the heap shrinks. The committed size never shrinks below the permanent commit
			size. The function initializes the heap base structure.

			Both size parameters count all bytes of the heap backing address range,
			including the small amount used by the heap for its own bookkeeping, and
			both are rounded up to the allocation granularity, which is the internal
			page size of the heap.

		Parameters:
			heap:
				Pointer to a variable that will receive the heap base address on success.
				Set to NULL on failure.
				The entire heap is located inside a continuous block of memory and the
				returned heap base address points into the beginning of this continuous block.

			size:
				Minimum total size in bytes of virtual address space reserved for the heap.
				This is the maximum size the heap can grow to; it does not mean this many
				bytes are committed up front.
				The value is rounded up to the allocation granularity.
				If this value is zero then a heuristic value based on total system RAM is
				used. If that heuristic value is less than the rounded permanent commit
				size, the rounded permanent commit size is used instead.

			permanentCommitSize:
				Minimum size in bytes of memory, counted from the heap base address, that
				is committed when the heap is created and stays committed until the heap
				is deleted with FlVirtualHeapDelete. Allocations that fit inside this
				memory never need to commit more memory, so they can not fail because of
				a failing commit.
				The value is rounded up to the allocation granularity.
				If size is not zero, the rounded value must not be greater than the
				rounded size. The two may be equal, in which case the entire heap is
				committed for its whole lifetime.
				If this value is zero the heap keeps only its small initial amount of
				memory committed.

		Return:
			Returns S_OK on success.
			Returns E_INVALIDARG if size is not zero and permanentCommitSize rounded up
			to the allocation granularity is greater than size rounded up to the
			allocation granularity.
			Returns E_OUTOFMEMORY if the virtual memory reservation fails, if committing
			the initial memory fails, or if size or permanentCommitSize is too large to
			round up without overflow.
			Returns E_FAIL if the system memory information can not be queried.
*/

void FlVirtualHeapDelete(_In_ FLVirtualHeap* heap);
/*
	Procedure:
			FlVirtualHeapDelete

		Description:
			Destroys a heap that was previously created by FlVirtualHeapCreate.
			The function releases the entire backing virtual address space reservation,
			which decommits and frees all memory associated with the heap in a single
			operation. After this call the heap pointer and any pointers to memory
			allocated from the heap are invalid and must not be accessed.

		Parameters:
			heap:
				The heap base address. Must have been returned by
				a successful call to FlVirtualHeapCreate.

		Return:
			void.
*/

_Ret_maybenull_ _Post_writable_byte_size_(size) DECLSPEC_ALLOCATOR void* FlVirtualHeapAllocate(_Inout_ FLVirtualHeap* heap, _In_ size_t size);
/*
	Procedure:
			FlVirtualHeapAllocate

		Description:
			Allocates a block of memory from the given heap.
			The returned pointer is aligned to FL_VIRTUAL_HEAP_ALIGNMENT bytes. Use
			FlVirtualHeapAlignedAllocate to allocate memory with a larger alignment.
			The memory can be freed using FlVirtualHeapFree or reallocated using
			FlVirtualHeapReAllocate.
			The memory will be allocated at the lowest possbile address.

		Parameters:
			heap:
				The heap base address.

			size:
				The number of bytes to allocate. If zero, the function returns NULL.

		Return:
			If the function succeeds, the return value is a pointer to the allocated
			memory block. If the function fails the return value is NULL.
*/

_Ret_maybenull_ _Post_writable_byte_size_(size) DECLSPEC_ALLOCATOR void* FlVirtualHeapAlignedAllocate(_Inout_ FLVirtualHeap* heap, _In_ size_t size, _In_ size_t alignment);
/*
	Procedure:
			FlVirtualHeapAlignedAllocate

		Description:
			Allocates a block of memory from the given heap at an address that is a
			multiple of alignment.
			If alignment is a power of 2 less than or equal to
			FL_VIRTUAL_HEAP_ALIGNMENT, the function works exactly like
			FlVirtualHeapAllocate.
			For a larger alignment the block is placed at the first suitably aligned address inside
			a free block of the heap. The space between the start of that free block
			and the allocated block is returned to the heap as a separate free block
			that other allocations can use, and the allocated block itself is no
			larger than FlVirtualHeapAllocate would make it for the same size. When
			the first aligned address would leave 16 or 32 bytes in front of the
			block, which is too little for a free block of its own, the next aligned
			address is used instead.
			To find the free block, the function first tries the lowest-address free
			block that is large enough for size. If the alignment does not fit in
			that block, it uses the lowest-address free block that is large enough for
			size plus alignment plus 32 bytes, which fits however the block is
			aligned. Only if there is no such block are all free blocks searched for
			one the aligned block fits in. Because of this order the block is not
			always placed at the lowest possible address, but the search stays fast
			in a fragmented heap. More memory is committed only when no free block
			can hold the aligned block, and then only as much as the block needs.
			The memory can be freed using FlVirtualHeapFree or reallocated using
			FlVirtualHeapAlignedReAllocate.

		Parameters:
			heap:
				The heap base address.

			size:
				The number of bytes to allocate. If zero, the function returns NULL.

			alignment:
				The required alignment of the returned pointer in bytes. Must be a
				power of 2 that is less than or equal to heap->allocationGranularity.

		Return:
			If the function succeeds, the return value is a pointer to the allocated
			memory block. The pointer is a multiple of alignment and of
			FL_VIRTUAL_HEAP_ALIGNMENT.
			If the function fails the return value is NULL. The function fails if size
			is zero, if alignment is not a power of 2 or is greater than
			heap->allocationGranularity, or if the heap can not hold the block.
*/

void FlVirtualHeapFree(_Inout_ FLVirtualHeap* heap, _Pre_maybenull_ _Post_invalid_ void* allocation);
/*
	Procedure:
			FlVirtualHeapFree

		Description:
			Frees a block of memory previously allocated from the given heap.
			If allocation is NULL the function returns without performing any action.
			The memory block must have been allocated with FlVirtualHeapAllocate,
			FlVirtualHeapAlignedAllocate, FlVirtualHeapReAllocate or
			FlVirtualHeapAlignedReAllocate.

		Parameters:
			heap:
				The heap base address.

			allocation:
				A pointer to the memory block to be freed. May be NULL.

		Return:
			void.
*/

_Success_(return != NULL || size == 0) _Ret_maybenull_ _Post_writable_byte_size_(size) DECLSPEC_ALLOCATOR void* FlVirtualHeapReAllocate(_Inout_ FLVirtualHeap* heap, _Pre_maybenull_ _Post_invalid_ void* allocation, _In_ size_t size);
/*
	Procedure:
			FlVirtualHeapReAllocate

		Description:
			Changes the size of a previously allocated memory block.
			The function first tries to resize the block in place. If the block
			cannot be resized in place it allocates a new block at lowest possbile address,
			copies the data and frees the old block.
			If allocation is NULL the function behaves like FlVirtualHeapAllocate.
			If size is zero the function frees the block and returns NULL.
			A block that is moved is only guaranteed to be aligned to
			FL_VIRTUAL_HEAP_ALIGNMENT bytes. Use FlVirtualHeapAlignedReAllocate to
			keep a larger alignment.
			The memory can be freed using FlVirtualHeapFree.

		Parameters:
			heap:
				The heap base address.

			allocation:
				A pointer to the memory block to be reallocated. May be NULL.

			size:
				The number of bytes to allocate.

		Return:
			If the function succeeds, the return value is a pointer to the reallocated
			memory block. If the function fails the return value is NULL and the original
			allocation remains valid and unchanged.
*/

_Success_(return != NULL || size == 0) _Ret_maybenull_ _Post_writable_byte_size_(size) DECLSPEC_ALLOCATOR void* FlVirtualHeapAlignedReAllocate(_Inout_ FLVirtualHeap* heap, _Pre_maybenull_ _Post_invalid_ void* allocation, _In_ size_t size, _In_ size_t alignment);
/*
	Procedure:
			FlVirtualHeapAlignedReAllocate

		Description:
			Changes the size of a previously allocated memory block and keeps its
			address a multiple of alignment.
			If allocation is NULL the function behaves like
			FlVirtualHeapAlignedAllocate.
			If size is zero the function frees the block and returns NULL. The
			alignment is not used in that case, so the block is freed whatever its
			value is.
			If alignment is a power of 2 less than or equal to
			FL_VIRTUAL_HEAP_ALIGNMENT, the function works exactly like
			FlVirtualHeapReAllocate.
			For a larger alignment, if the address of the block is already a multiple
			of alignment, the function first tries to resize the block in place, as
			FlVirtualHeapReAllocate does. If the address is not a multiple of
			alignment, or the block can not be resized in place, the function
			allocates a new block as FlVirtualHeapAlignedAllocate does, copies the
			data and frees the old block.
			The memory block may have been allocated with FlVirtualHeapAllocate,
			FlVirtualHeapAlignedAllocate, FlVirtualHeapReAllocate or
			FlVirtualHeapAlignedReAllocate, with any alignment.
			The memory can be freed using FlVirtualHeapFree.

		Parameters:
			heap:
				The heap base address.

			allocation:
				A pointer to the memory block to be reallocated. May be NULL.

			size:
				The number of bytes to allocate.

			alignment:
				The required alignment of the returned pointer in bytes. Must be a
				power of 2 that is less than or equal to heap->allocationGranularity.

		Return:
			If the function succeeds, the return value is a pointer to the reallocated
			memory block. The pointer is a multiple of alignment and of
			FL_VIRTUAL_HEAP_ALIGNMENT.
			If size is zero the function frees the block and returns NULL.
			If the function fails the return value is NULL and the original allocation
			remains valid and unchanged. The function fails if alignment is not a
			power of 2 or is greater than heap->allocationGranularity, or if the heap
			can not hold the block.
*/

int FlVirtualHeapValidate(_In_ FLVirtualHeap* heap);
/*
	Procedure:
			FlVirtualHeapValidate

		Description:
			Walks the entire node list and validates the heap structure.

		Parameters:
			heap:
				The heap base address.

		Return:
			Returns non-zero if the heap structure is valid, zero otherwise.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_VIRTUAL_HEAP_H
