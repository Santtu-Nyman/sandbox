/*
	Application data directory library by Santtu S. Nyman.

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

		The version resource of the executable file is read directly from the image of the
		executable that the system has mapped into the process, by walking its PE headers and its
		resource directory tree. This needs neither the version information functions of
		Version.dll nor any memory allocation. Every offset read from the resource directory and
		from the version resource is range checked, so malformed version information is treated as
		missing instead of being read outside the image.

		RT_VERSION selection: every data entry below type RT_VERSION is a candidate. The language of
		the entry decides, best first: LANG_NEUTRAL + SUBLANG_NEUTRAL, any neutral language, US
		English, any English, any other numeric language ID, and anything else. Ties within one rank
		go to the resource named VS_VERSION_INFO (ID 1), and after that to directory order.

		String selection: of the StringTables that contain the requested string, the best one is
		used: the Unicode code page tables ranked by language in the same way as the RT_VERSION
		data, then the table named by the first VarFileInfo\Translation entry, then any other table.
		Ties within one rank go to the table named by the first Translation entry, and after that
		to the order of the tables.

		The strings of the version resource are used as directory names, so they are validated
		before use. A string that could change the meaning of the path, such as one that holds a
		path separator or is "..", is never added to the path.

		Userenv.dll is loaded only when the LOCALAPPDATA environment variable can not be used, so a
		process that has the variable never loads it.

		The paths are built in temporary buffers that can hold the longest possible path, and they
		are normalized into the buffer of the caller with FlWin32GetFullyQualifiedPath only when
		they are complete.

		The UTF-8 functions build the same UTF-16 path in one more temporary buffer and convert it
		with FlConvertUtf16ToUtf8. A path that holds an unpaired surrogate is rejected before the
		conversion, because the conversion would replace the surrogate with U+FFFD and the result
		would name a different directory.

		Relative paths: the file and directory functions accept a relative path from the caller. A
		path is relative when FlWin32GetVolumeDirectoryPath, given no base path, returns 0 for it,
		which is when it has no volume root such as "C:\" or "\\server\share\", and it does not
		begin with the extended-length prefix "\\?\" or its NT form "\??\". Windows never resolves a
		path with the prefix against the current directory, so one without a volume root that
		FlWin32GetVolumeDirectoryPath recognizes, such as "\\?\pipe\name", is normalized without a
		base path and rejected with HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME). Only for a relative
		path is one more temporary path buffer allocated, after the others of the function, and the
		current directory of the process read into it with GetCurrentDirectoryW. The current
		directory is then the base path with which FlWin32GetFullyQualifiedPath normalizes the path,
		and every other path is normalized without a base path, so the paths that the system reports
		must still be fully qualified. The current directory is used as GetCurrentDirectoryW reports
		it, also the root directory of a UNC share, which it can report as "\\server\share" without a
		path separator at its end. The current directory belongs to the whole process, and it is
		read once in each call, so a relative path is resolved against the current directory at the
		time of the call.
		FlWin32GetVolumeDirectoryPath also returns 0 for an absolute path whose ".." components lead
		above its volume root. Such a path gets the current directory too, which
		FlWin32GetFullyQualifiedPath ignores for a path with a volume root, so it is rejected with
		HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) as it is without a base path.

		Every relative path is resolved by appending it to the current directory, which differs from
		how Windows resolves some of them. This may later be changed to be closer to Windows. The
		differences are:
			- A rooted path that begins with a path separator, such as "\dir\file", is resolved to
			  "<current directory>\dir\file", because FlWin32GetFullyQualifiedPath skips empty
			  components. Windows resolves it against the root directory of the volume of the
			  current directory. A path of only path separators, such as "\", is the current
			  directory itself.
			- A drive relative path, which is a drive letter and a colon without a path separator
			  after them, such as "C:file", is resolved to "<current directory>\C:file". Windows
			  resolves it against the current directory of drive C. To the file system the result
			  names the alternate data stream "file" of the file "C" in the current directory.
			  FlCreateDirectoryUtf16 never creates a directory of that name, because a colon can not
			  be part of the name of a directory.
			- A path that begins with two path separators but has no share name and no
			  extended-length prefix, such as "\\server" or "\\", is resolved to
			  "<current directory>\server" or to the current directory itself. Windows treats it as
			  a UNC path. A share root without a path separator at its end, such as
			  "\\server\share", is a volume root, as it is in Windows.

		FlLoadFileUtf16 normalizes the path of the file with FlWin32GetFullyQualifiedPath in a
		temporary buffer, which also null-terminates it for CreateFileW and adds the "\\?\" prefix
		that a long path needs. A relative path is resolved against the current directory first, so
		CreateFileW is always given a fully qualified path. The file is opened without write
		sharing, so its size can not change while it is loaded, and anything that is not a file on
		a disk is rejected before it is read, so the function never blocks on a pipe or a device.

		FlLoadFileUtf8 converts its path with FlConvertUtf8ToUtf16 and calls FlLoadFileUtf16. That
		conversion replaces invalid UTF-8 with U+FFFD instead of failing, so the UTF-16 path is
		converted back to UTF-8 and compared with the bytes of the caller. A path that does not come
		back unchanged is not valid UTF-8, and it is rejected, because it would otherwise load a
		different file than the one that the caller named.

		FlSaveFileUtf16 never writes to the file that it replaces. It writes the data to a new file
		with a random name from FlCreateRandomFileName in the same directory, which is therefore on
		the same volume, and renames that file over the file of the caller with
		SetFileInformationByHandle only when all of the data has been written and flushed. The
		temporary file is marked for deletion with FILE_DISPOSITION_INFO from its creation until it
		is complete, so the system deletes it when its handle is closed for any reason, including
		the end of the process. The path of the temporary file is normalized separately from the
		path of the file, because it can need the "\\?\" prefix when the path of the file does not.

		FlSaveFileUtf8 converts and validates its path in the same way as FlLoadFileUtf8 and calls
		FlSaveFileUtf16. A path that is not valid UTF-8 is rejected, because it would otherwise
		save a file of a different name than the one that the caller gave.

		FlCreateDirectoryUtf16 finds the longest existing part of the path by asking for the
		attributes of the path and of each parent directory, and validates every missing name
		before anything is created. The first missing directory is created with a random name from
		FlCreateRandomFileName, the other missing directories are created inside it, and it is
		renamed to its real name with SetFileInformationByHandle only when all of them exist, so
		the new directories appear at once. A directory with contents can not be marked for
		deletion, so the directories are removed one by one if the function fails. Every path that
		the function gives to the system has the "\\?\" prefix, because CreateDirectoryW rejects a
		path without it of MAX_PATH - 12 characters or more.

		FlCreateDirectoryUtf8 converts and validates its path in the same way as FlLoadFileUtf8 and
		calls FlCreateDirectoryUtf16. A path that is not valid UTF-8 is rejected, because it would
		otherwise create a directory of a different name than the one that the caller gave.

		FlDeleteDirectoryUtf16 lists the whole directory tree with GetFileInformationByHandleEx and
		FileIdBothDirectoryInfo, breadth first, before it changes anything. The list is two arrays
		that grow by doubling: one of entries of a fixed size, each of which refers to the entry of
		its directory by index, and one of the names. A directory always comes before its entries,
		so walking the list backwards deletes every entry before the directory that holds it without
		recursion, and the path of an entry is built by walking up through its directories. When the
		list is complete, the directory is opened without delete sharing and renamed to a random name
		from FlCreateRandomFileName. No handle to anything inside it is open at that moment, because
		the system does not rename a directory with open content. Every entry is opened with
		FILE_FLAG_OPEN_REPARSE_POINT and deleted through that handle only after its file ID and the
		serial number of its volume have been compared with those that were listed, so a link is
		never followed and an entry that has been replaced is never deleted. A link is never listed
		either. The system accepts paths somewhat shorter than UNICODE_STRING_MAX_CHARS characters, by
		an amount that depends on the volume, so before the rename the longest path that the rename
		makes is opened once, and the deletion stops there if the system rejects its length. The
		entries are deleted with FileDispositionInfoEx, with POSIX semantics and the
		read-only attribute ignored, and where that is not supported with FileDispositionInfo after
		the read-only attribute has been removed.

		FlDeleteDirectoryUtf8 converts and validates its path in the same way as FlLoadFileUtf8 and
		calls FlDeleteDirectoryUtf16. A path that is not valid UTF-8 is rejected, because it would
		otherwise delete a directory of a different name than the one that the caller gave.

		FlListDirectoryUtf16 builds the same breadth-first list as FlDeleteDirectoryUtf16, with the
		same checks of every subdirectory before it is listed, except that the directory itself is
		opened without FILE_FLAG_OPEN_REPARSE_POINT, so a path that names a link lists what the link
		points to, and that a subdirectory that has disappeared since it was listed is left out
		instead of failing. Only when the whole list is complete is its size computed and, if the
		buffer of the caller is large enough, the FlDirectoryEntryList written in one pass: the array
		of entries first and the paths after it, each built from the path of the directory and the
		names of its directories in the list. The paths of the entries of the root directory of a
		volume are built on its path without the path separator at its end, so that they do not
		hold two path separators in a row.

		FlListDirectoryUtf8 converts and validates its path in the same way as FlLoadFileUtf8, in
		one more temporary buffer in front of those of FlListDirectoryUtf16, whose first two buffers
		hold the UTF-8 form that the path is converted back to until the listing begins. It
		allocates its buffers before the path is converted, so it decides whether to read the
		current directory from the UTF-8 form with FlWin32GetVolumeDirectoryPathUtf8, which finds no
		volume root in every path that is relative in UTF-16 and in a few that are not, and the
		buffer of the current directory follows all of the others. Whether the current directory is
		used is decided from the UTF-16 form, in the same way as in the other functions. It builds
		the same list, and its FlDirectoryEntryListUtf8 is written in the same way, except that the
		UTF-16 path of every entry is built in a temporary buffer and converted with
		FlConvertUtf16ToUtf8 into the buffer of the caller. That conversion replaces an unpaired
		surrogate with U+FFFD, and the file system accepts such names, so every path is checked for
		one when the size of the list is computed, and the function fails if it finds one, because
		the converted path would name a different entry.
*/

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include "FlApplicationData.h"
#include "FlWin32FilePath.h"
#include "FlUnicode.h"
#include "FlRandomFileName.h"

// Fails the compilation when condition is zero. C99 has no static assertion, so the check declares
// an array type named name whose size is negative when the condition does not hold.
#define FL_APPLICATION_DATA_STATIC_ASSERT(condition, name) typedef char name[(condition) ? 1 : -1]

// Nonzero when the unsigned value N is a power of 2. Zero is not a power of 2. N is evaluated more
// than once, so it must not have side effects.
#define FL_APPLICATION_DATA_IS_POWER_OF_2(N) (((N) - 1) < ((N) ^ ((N) - 1)))

// Length of a constant WCHAR string array in WCHARs, not including its terminating null character.
#define FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(string) ((sizeof(string) / sizeof(WCHAR)) - 1)

// ------------------------------------------------------------------------------------------------
// PE image access
// ------------------------------------------------------------------------------------------------

// Sanity limit of 256 MB for the file offset of the NT headers.
#define FL_VERSION_RESOURCE_MAX_NT_HEADERS_OFFSET 0x10000000

// Where a PE image that is mapped in the image layout is in memory.
typedef struct FlVersionResourceImage
{
	const uint8_t* base;
	uint32_t sizeOfImage;
} FlVersionResourceImage;

// The resource directory tree of a PE image. Every directory offset is relative to root.
typedef struct FlVersionResourceDirectoryTree
{
	const uint8_t* root;
	uint32_t size;
} FlVersionResourceDirectoryTree;

/*
	Returns a pointer to the bytes [relativeVirtualAddress, relativeVirtualAddress + size) of the
	image, or NULL if that range is not entirely inside the image.
*/
static _Ret_maybenull_ const uint8_t* FlVersionResourceImageRangeToPointer(_In_ const FlVersionResourceImage* image, _In_ uint32_t relativeVirtualAddress, _In_ uint32_t size)
{
	assert(image != NULL && image->base != NULL);

	uint64_t rangeEnd = (uint64_t)relativeVirtualAddress + (uint64_t)size;
	if (rangeEnd > (uint64_t)image->sizeOfImage)
	{
		return NULL;
	}

	// In the image layout the whole SizeOfImage range is mapped at base + relative virtual address.
	return image->base + relativeVirtualAddress;
}

/*
	Validates the DOS and NT headers of a module that is mapped in the image layout, fills in image
	and locates the resource directory tree. Returns zero if the image is not a valid PE32 or PE32+
	image or has no resource directory that lies inside the image.
*/
_Success_(return != 0) static int FlVersionResourceOpenImage(_In_ const uint8_t* moduleBase, _Out_ FlVersionResourceImage* image, _Out_ FlVersionResourceDirectoryTree* resourceTree)
{
	assert(moduleBase != NULL && image != NULL && resourceTree != NULL);

	const IMAGE_DOS_HEADER* dosHeader = (const IMAGE_DOS_HEADER*)moduleBase;
	if (dosHeader->e_magic != IMAGE_DOS_SIGNATURE || dosHeader->e_lfanew <= 0 || dosHeader->e_lfanew >= FL_VERSION_RESOURCE_MAX_NT_HEADERS_OFFSET)
	{
		return 0;
	}

	// The Signature, the FileHeader and the Magic field of the OptionalHeader are at the same place
	// in PE32 and PE32+ images, so the PE32 layout is used until Magic has been read.
	const IMAGE_NT_HEADERS32* ntHeaders = (const IMAGE_NT_HEADERS32*)(moduleBase + dosHeader->e_lfanew);
	if (ntHeaders->Signature != IMAGE_NT_SIGNATURE)
	{
		return 0;
	}

	size_t optionalHeaderSize = (size_t)ntHeaders->FileHeader.SizeOfOptionalHeader;
	size_t dataDirectoriesOffset = 0;
	uint32_t sizeOfImage = 0;
	uint32_t numberOfDataDirectories = 0;
	const IMAGE_DATA_DIRECTORY* dataDirectories = NULL;
	if (ntHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC)
	{
		dataDirectoriesOffset = offsetof(IMAGE_OPTIONAL_HEADER32, DataDirectory);
		if (optionalHeaderSize < dataDirectoriesOffset)
		{
			return 0;
		}
		sizeOfImage = ntHeaders->OptionalHeader.SizeOfImage;
		numberOfDataDirectories = ntHeaders->OptionalHeader.NumberOfRvaAndSizes;
		dataDirectories = ntHeaders->OptionalHeader.DataDirectory;
	}
	else if (ntHeaders->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC)
	{
		const IMAGE_NT_HEADERS64* ntHeaders64 = (const IMAGE_NT_HEADERS64*)ntHeaders;
		dataDirectoriesOffset = offsetof(IMAGE_OPTIONAL_HEADER64, DataDirectory);
		if (optionalHeaderSize < dataDirectoriesOffset)
		{
			return 0;
		}
		sizeOfImage = ntHeaders64->OptionalHeader.SizeOfImage;
		numberOfDataDirectories = ntHeaders64->OptionalHeader.NumberOfRvaAndSizes;
		dataDirectories = ntHeaders64->OptionalHeader.DataDirectory;
	}
	else
	{
		return 0;
	}

	// The resource entry must be inside both NumberOfRvaAndSizes and the space that
	// SizeOfOptionalHeader actually provides.
	if (numberOfDataDirectories <= (uint32_t)IMAGE_DIRECTORY_ENTRY_RESOURCE ||
		dataDirectoriesOffset + (((size_t)IMAGE_DIRECTORY_ENTRY_RESOURCE + 1) * sizeof(IMAGE_DATA_DIRECTORY)) > optionalHeaderSize)
	{
		return 0;
	}

	const IMAGE_DATA_DIRECTORY* resourceDataDirectory = &dataDirectories[IMAGE_DIRECTORY_ENTRY_RESOURCE];
	if (resourceDataDirectory->VirtualAddress == 0 || resourceDataDirectory->Size < sizeof(IMAGE_RESOURCE_DIRECTORY))
	{
		return 0;
	}

	image->base = moduleBase;
	image->sizeOfImage = sizeOfImage;

	const uint8_t* resourceRoot = FlVersionResourceImageRangeToPointer(image, resourceDataDirectory->VirtualAddress, resourceDataDirectory->Size);
	if (resourceRoot == NULL)
	{
		return 0;
	}

	resourceTree->root = resourceRoot;
	resourceTree->size = resourceDataDirectory->Size;
	return 1;
}

// ------------------------------------------------------------------------------------------------
// Resource directory access
// ------------------------------------------------------------------------------------------------

// Resource type ID of RT_VERSION. The Windows SDK defines RT_VERSION as a pointer with
// MAKEINTRESOURCE, so it can not be compared with the name of a directory entry as it is.
#define FL_VERSION_RESOURCE_TYPE_VERSION 16

// Resource name ID of VS_VERSION_INFO, which is the name GetFileVersionInfo looks up.
#define FL_VERSION_RESOURCE_NAME_VERSION_INFO 1

// Resource compilers always align the directories and data entries of the tree to a DWORD
// boundary from the root of the tree. Anything else is malformed and would give a misaligned
// structure pointer.
#define FL_VERSION_RESOURCE_DIRECTORY_ALIGNMENT_MASK 0x3

/*
	Layout of IMAGE_RESOURCE_DIRECTORY_ENTRY, which is the name or ID of the entry followed by the
	offset of its data or of its subdirectory. The Windows SDK declares these fields in anonymous
	unions and bit-fields, which are not C99, so this structure with the same layout is used to
	read them instead.
*/
typedef struct FlVersionResourceDirectoryEntry
{
	uint32_t name;
	uint32_t offsetToData;
} FlVersionResourceDirectoryEntry;

FL_APPLICATION_DATA_STATIC_ASSERT(sizeof(FlVersionResourceDirectoryEntry) == sizeof(IMAGE_RESOURCE_DIRECTORY_ENTRY), FlVersionResourceDirectoryEntrySizeCheck);

/*
	Returns the entry array of the directory at directoryOffset, which is relative to the resource
	root, and writes its length to entryCount. Returns NULL and writes 0 to entryCount if the
	directory or its entries do not fit in the resource directory tree.
*/
static _Ret_maybenull_ const FlVersionResourceDirectoryEntry* FlVersionResourceGetDirectoryEntries(_In_ const FlVersionResourceDirectoryTree* resourceTree, _In_ uint32_t directoryOffset, _Out_ size_t* entryCount)
{
	assert(resourceTree != NULL && resourceTree->root != NULL && entryCount != NULL);
	*entryCount = 0;

	if ((directoryOffset & FL_VERSION_RESOURCE_DIRECTORY_ALIGNMENT_MASK) != 0 ||
		(uint64_t)directoryOffset + sizeof(IMAGE_RESOURCE_DIRECTORY) > (uint64_t)resourceTree->size)
	{
		return NULL;
	}

	const IMAGE_RESOURCE_DIRECTORY* directory = (const IMAGE_RESOURCE_DIRECTORY*)(resourceTree->root + directoryOffset);
	size_t numberOfEntries = (size_t)directory->NumberOfNamedEntries + (size_t)directory->NumberOfIdEntries;
	if ((uint64_t)directoryOffset + sizeof(IMAGE_RESOURCE_DIRECTORY) + ((uint64_t)numberOfEntries * sizeof(FlVersionResourceDirectoryEntry)) > (uint64_t)resourceTree->size)
	{
		return NULL;
	}

	*entryCount = numberOfEntries;
	return (const FlVersionResourceDirectoryEntry*)(resourceTree->root + directoryOffset + sizeof(IMAGE_RESOURCE_DIRECTORY));
}

// ------------------------------------------------------------------------------------------------
// Candidate selection
// ------------------------------------------------------------------------------------------------

// Language ranks, best first. See the implementation notes at the beginning of this file.
typedef enum FL_VERSION_RESOURCE_LANGUAGE_RANK
{
	// 0x0000.
	FL_VERSION_RESOURCE_LANGUAGE_RANK_NEUTRAL_NEUTRAL = 0,

	// LANG_NEUTRAL with any other sublanguage.
	FL_VERSION_RESOURCE_LANGUAGE_RANK_NEUTRAL_ANY = 1,

	// 0x0409.
	FL_VERSION_RESOURCE_LANGUAGE_RANK_ENGLISH_US = 2,

	// LANG_ENGLISH with any other sublanguage.
	FL_VERSION_RESOURCE_LANGUAGE_RANK_ENGLISH_ANY = 3,

	// Any other numeric language ID 0xXXXX.
	FL_VERSION_RESOURCE_LANGUAGE_RANK_LANGUAGE_ID = 4,

	// Anything else.
	FL_VERSION_RESOURCE_LANGUAGE_RANK_OTHER = 5
} FL_VERSION_RESOURCE_LANGUAGE_RANK;

// Largest value of a numeric language ID, which is a WORD.
#define FL_VERSION_RESOURCE_MAX_LANGUAGE_ID 0xFFFF

// Number of selection keys in one language rank, and the offsets of the two keys of a rank. The
// preferred candidate of a rank gets the first key and every other candidate of the rank the
// second one.
#define FL_VERSION_RESOURCE_SELECTION_KEYS_PER_RANK 2
#define FL_VERSION_RESOURCE_SELECTION_KEY_PREFERRED 0
#define FL_VERSION_RESOURCE_SELECTION_KEY_NOT_PREFERRED 1

// The selection key that no candidate can beat. A search stops when it has found a candidate with
// this key.
#define FL_VERSION_RESOURCE_BEST_SELECTION_KEY 0

// The selection key of a search that has found nothing yet. Every candidate beats it.
#define FL_VERSION_RESOURCE_NO_SELECTION_KEY UINT32_MAX

// The best RT_VERSION data found so far.
typedef struct FlVersionResourceCandidate
{
	// Selection key, FL_VERSION_RESOURCE_NO_SELECTION_KEY while nothing is found.
	uint32_t selectionKey;
	uint32_t relativeVirtualAddress;
	uint32_t size;
} FlVersionResourceCandidate;

/*
	Returns the selection key of a candidate: the language rank first, then a one step penalty for a
	candidate that is not the preferred one of its rank. For RT_VERSION data the preferred candidate
	is the one named VS_VERSION_INFO, and for a StringTable it is the table named by the first
	Translation entry. A lower key is better.
*/
static uint32_t FlVersionResourceSelectionKey(_In_ FL_VERSION_RESOURCE_LANGUAGE_RANK rank, _In_ int isPreferred)
{
	assert(rank >= FL_VERSION_RESOURCE_LANGUAGE_RANK_NEUTRAL_NEUTRAL && rank <= FL_VERSION_RESOURCE_LANGUAGE_RANK_OTHER);
	return ((uint32_t)rank * FL_VERSION_RESOURCE_SELECTION_KEYS_PER_RANK) + (isPreferred ? FL_VERSION_RESOURCE_SELECTION_KEY_PREFERRED : FL_VERSION_RESOURCE_SELECTION_KEY_NOT_PREFERRED);
}

/*
	Returns the rank of a language, which is the name of a language level resource directory entry
	or the language of a StringTable.
*/
static FL_VERSION_RESOURCE_LANGUAGE_RANK FlVersionResourceLanguageRank(_In_ uint32_t language)
{
	// An entry named by a string, which has IMAGE_RESOURCE_NAME_IS_STRING set, or an ID that does
	// not fit in a LANGID is not a language ID in the format 0xXXXX.
	if (language > FL_VERSION_RESOURCE_MAX_LANGUAGE_ID)
	{
		return FL_VERSION_RESOURCE_LANGUAGE_RANK_OTHER;
	}

	uint16_t languageIdentifier = (uint16_t)language;
	if (languageIdentifier == MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL))
	{
		return FL_VERSION_RESOURCE_LANGUAGE_RANK_NEUTRAL_NEUTRAL;
	}
	if (PRIMARYLANGID(languageIdentifier) == LANG_NEUTRAL)
	{
		return FL_VERSION_RESOURCE_LANGUAGE_RANK_NEUTRAL_ANY;
	}
	if (languageIdentifier == MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US))
	{
		return FL_VERSION_RESOURCE_LANGUAGE_RANK_ENGLISH_US;
	}
	if (PRIMARYLANGID(languageIdentifier) == LANG_ENGLISH)
	{
		return FL_VERSION_RESOURCE_LANGUAGE_RANK_ENGLISH_ANY;
	}
	return FL_VERSION_RESOURCE_LANGUAGE_RANK_LANGUAGE_ID;
}

/*
	Takes the IMAGE_RESOURCE_DATA_ENTRY at dataEntryOffset, which is relative to the resource root,
	as the new best candidate if its selection key beats the key of the current best candidate and
	its data is inside the image. On equal keys the earlier entry stays, which makes directory order
	the final tie-breaker.
*/
static void FlVersionResourceConsiderDataEntry(_In_ const FlVersionResourceImage* image, _In_ const FlVersionResourceDirectoryTree* resourceTree, _In_ uint32_t dataEntryOffset, _In_ uint32_t selectionKey, _Inout_ FlVersionResourceCandidate* bestCandidate)
{
	assert(image != NULL && resourceTree != NULL && resourceTree->root != NULL && bestCandidate != NULL);

	if (selectionKey >= bestCandidate->selectionKey)
	{
		return;
	}
	if ((dataEntryOffset & FL_VERSION_RESOURCE_DIRECTORY_ALIGNMENT_MASK) != 0 ||
		(uint64_t)dataEntryOffset + sizeof(IMAGE_RESOURCE_DATA_ENTRY) > (uint64_t)resourceTree->size)
	{
		return;
	}

	const IMAGE_RESOURCE_DATA_ENTRY* dataEntry = (const IMAGE_RESOURCE_DATA_ENTRY*)(resourceTree->root + dataEntryOffset);
	if (dataEntry->OffsetToData == 0 || dataEntry->Size == 0 || FlVersionResourceImageRangeToPointer(image, dataEntry->OffsetToData, dataEntry->Size) == NULL)
	{
		return;
	}

	bestCandidate->selectionKey = selectionKey;
	bestCandidate->relativeVirtualAddress = dataEntry->OffsetToData;
	bestCandidate->size = dataEntry->Size;
}

/*
	Considers every data entry below one RT_VERSION type entry. typeEntryOffsetToData is the offset
	to data field of that type entry.
*/
static void FlVersionResourceScanVersionType(_In_ const FlVersionResourceImage* image, _In_ const FlVersionResourceDirectoryTree* resourceTree, _In_ uint32_t typeEntryOffsetToData, _Inout_ FlVersionResourceCandidate* bestCandidate)
{
	assert(image != NULL && resourceTree != NULL && bestCandidate != NULL);

	// The type level must point to a directory.
	if ((typeEntryOffsetToData & IMAGE_RESOURCE_DATA_IS_DIRECTORY) == 0)
	{
		return;
	}

	size_t nameEntryCount = 0;
	const FlVersionResourceDirectoryEntry* nameEntries = FlVersionResourceGetDirectoryEntries(resourceTree, typeEntryOffsetToData & ~(uint32_t)IMAGE_RESOURCE_DATA_IS_DIRECTORY, &nameEntryCount);
	if (nameEntries == NULL)
	{
		return;
	}

	for (size_t nameIndex = 0; nameIndex < nameEntryCount && bestCandidate->selectionKey != FL_VERSION_RESOURCE_BEST_SELECTION_KEY; nameIndex++)
	{
		uint32_t nameEntryOffsetToData = nameEntries[nameIndex].offsetToData;
		int isVersionInfoName = nameEntries[nameIndex].name == FL_VERSION_RESOURCE_NAME_VERSION_INFO;

		if ((nameEntryOffsetToData & IMAGE_RESOURCE_DATA_IS_DIRECTORY) == 0)
		{
			// Non-standard data directly below the name, without a language level.
			FlVersionResourceConsiderDataEntry(image, resourceTree, nameEntryOffsetToData, FlVersionResourceSelectionKey(FL_VERSION_RESOURCE_LANGUAGE_RANK_OTHER, isVersionInfoName), bestCandidate);
		}
		else
		{
			size_t languageEntryCount = 0;
			const FlVersionResourceDirectoryEntry* languageEntries = FlVersionResourceGetDirectoryEntries(resourceTree, nameEntryOffsetToData & ~(uint32_t)IMAGE_RESOURCE_DATA_IS_DIRECTORY, &languageEntryCount);
			if (languageEntries != NULL)
			{
				for (size_t languageIndex = 0; languageIndex < languageEntryCount && bestCandidate->selectionKey != FL_VERSION_RESOURCE_BEST_SELECTION_KEY; languageIndex++)
				{
					// A fourth directory level is not valid, so only data entries are considered.
					uint32_t languageEntryOffsetToData = languageEntries[languageIndex].offsetToData;
					if ((languageEntryOffsetToData & IMAGE_RESOURCE_DATA_IS_DIRECTORY) == 0)
					{
						FL_VERSION_RESOURCE_LANGUAGE_RANK languageRank = FlVersionResourceLanguageRank(languageEntries[languageIndex].name);
						FlVersionResourceConsiderDataEntry(image, resourceTree, languageEntryOffsetToData, FlVersionResourceSelectionKey(languageRank, isVersionInfoName), bestCandidate);
					}
				}
			}
		}
	}
}

/*
	Finds the RT_VERSION resource data of a module that is mapped in the image layout. Returns a
	pointer to the data, which is a VS_VERSIONINFO block, and writes its size in bytes to
	versionResourceSize. Returns NULL and writes 0 to versionResourceSize if the module has no
	RT_VERSION data that lies inside the image, or if its headers or its resource directory are
	malformed.
*/
static _Ret_maybenull_ const uint8_t* FlVersionResourceFind(_In_ const uint8_t* moduleBase, _Out_ size_t* versionResourceSize)
{
	assert(moduleBase != NULL && versionResourceSize != NULL);
	*versionResourceSize = 0;

	FlVersionResourceImage image;
	FlVersionResourceDirectoryTree resourceTree;
	if (!FlVersionResourceOpenImage(moduleBase, &image, &resourceTree))
	{
		return NULL;
	}

	size_t typeEntryCount = 0;
	const FlVersionResourceDirectoryEntry* typeEntries = FlVersionResourceGetDirectoryEntries(&resourceTree, 0, &typeEntryCount);
	if (typeEntries == NULL)
	{
		return NULL;
	}

	FlVersionResourceCandidate bestCandidate;
	bestCandidate.selectionKey = FL_VERSION_RESOURCE_NO_SELECTION_KEY;
	bestCandidate.relativeVirtualAddress = 0;
	bestCandidate.size = 0;

	// Normally there is exactly one RT_VERSION type entry, but every matching one is scanned. Types
	// named by a string never match, because IMAGE_RESOURCE_NAME_IS_STRING makes their name
	// greater than 0xFFFF.
	for (size_t i = 0; i < typeEntryCount && bestCandidate.selectionKey != FL_VERSION_RESOURCE_BEST_SELECTION_KEY; i++)
	{
		if (typeEntries[i].name == FL_VERSION_RESOURCE_TYPE_VERSION)
		{
			FlVersionResourceScanVersionType(&image, &resourceTree, typeEntries[i].offsetToData, &bestCandidate);
		}
	}

	if (bestCandidate.selectionKey == FL_VERSION_RESOURCE_NO_SELECTION_KEY)
	{
		return NULL;
	}

	// The candidate was only taken when its data is inside the image.
	const uint8_t* versionResource = FlVersionResourceImageRangeToPointer(&image, bestCandidate.relativeVirtualAddress, bestCandidate.size);
	assert(versionResource != NULL);
	if (versionResource == NULL)
	{
		return NULL;
	}

	*versionResourceSize = (size_t)bestCandidate.size;
	return versionResource;
}

// ------------------------------------------------------------------------------------------------
// Version resource access
// ------------------------------------------------------------------------------------------------

/*
	A version resource is a tree of blocks, and every block has this layout:

		WORD   wLength        Size of the block in bytes, children included.
		WORD   wValueLength   Size of Value: in WCHARs for text, in bytes for binary data.
		WORD   wType          1 for text, 0 for binary data.
		WCHAR  szKey[]        Name of the block, null-terminated.
		       Padding        To a DWORD boundary.
		       Value
		       Padding        To a DWORD boundary.
		       Children       Child blocks, each starting on a DWORD boundary.

	DWORD boundaries are counted from the start of the resource. The resource is read one byte at a
	time through offsets, so it needs no particular alignment in memory. Every block ends inside
	its parent and every read is inside a block, so nothing outside the resource is ever read.
*/

// Number of bits in one byte.
#define FL_VERSION_RESOURCE_BITS_PER_BYTE 8

// Offsets of the fields at the start of every block.
#define FL_VERSION_RESOURCE_BLOCK_LENGTH_OFFSET 0
#define FL_VERSION_RESOURCE_BLOCK_VALUE_LENGTH_OFFSET 2
#define FL_VERSION_RESOURCE_BLOCK_TYPE_OFFSET 4
#define FL_VERSION_RESOURCE_BLOCK_KEY_OFFSET 6

// Value of wType for a text value.
#define FL_VERSION_RESOURCE_BLOCK_TYPE_TEXT 1

// Size in bytes of one WCHAR of the resource.
#define FL_VERSION_RESOURCE_CHARACTER_SIZE 2

// The smallest possible block, which is the header followed by an empty key.
#define FL_VERSION_RESOURCE_MIN_BLOCK_LENGTH (FL_VERSION_RESOURCE_BLOCK_KEY_OFFSET + FL_VERSION_RESOURCE_CHARACTER_SIZE)

// The largest possible block, which is the largest value of the WORD wLength. No block can end
// past this offset from the start of the resource.
#define FL_VERSION_RESOURCE_MAX_BLOCK_LENGTH 0xFFFF

// Alignment of the parts of a block, which is the size of a DWORD.
#define FL_VERSION_RESOURCE_BLOCK_ALIGNMENT 4

// Length of the key of a StringTable, which is "LLLLCCCC": the language and the code page as
// hexadecimal digits.
#define FL_VERSION_RESOURCE_STRING_TABLE_KEY_LENGTH 8

// Number of bits in one hexadecimal digit.
#define FL_VERSION_RESOURCE_HEXADECIMAL_DIGIT_BITS 4

// Value of the hexadecimal digits A and a.
#define FL_VERSION_RESOURCE_HEXADECIMAL_LETTER_VALUE 0xA

// Position of the language in the value of a StringTable key, and the mask of its code page.
#define FL_VERSION_RESOURCE_STRING_TABLE_LANGUAGE_SHIFT 16
#define FL_VERSION_RESOURCE_STRING_TABLE_CODE_PAGE_MASK 0xFFFF

// Size of one Translation entry, which is a WORD language followed by a WORD code page, and the
// offsets of its fields.
#define FL_VERSION_RESOURCE_TRANSLATION_ENTRY_SIZE 4
#define FL_VERSION_RESOURCE_TRANSLATION_LANGUAGE_OFFSET 0
#define FL_VERSION_RESOURCE_TRANSLATION_CODE_PAGE_OFFSET 2

// The Unicode code page 1200, which is UTF-16.
#define FL_VERSION_RESOURCE_CODE_PAGE_UNICODE 0x04B0

// Keys of the fixed blocks.
static const WCHAR FL_VERSION_RESOURCE_VERSION_INFO_KEY[] = L"VS_VERSION_INFO";
static const WCHAR FL_VERSION_RESOURCE_STRING_FILE_INFO_KEY[] = L"StringFileInfo";
static const WCHAR FL_VERSION_RESOURCE_VAR_FILE_INFO_KEY[] = L"VarFileInfo";
static const WCHAR FL_VERSION_RESOURCE_TRANSLATION_KEY[] = L"Translation";

FL_APPLICATION_DATA_STATIC_ASSERT(sizeof(WCHAR) == FL_VERSION_RESOURCE_CHARACTER_SIZE, FlVersionResourceCharacterSizeCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_VERSION_RESOURCE_STRING_TABLE_KEY_LENGTH * FL_VERSION_RESOURCE_HEXADECIMAL_DIGIT_BITS == sizeof(uint32_t) * FL_VERSION_RESOURCE_BITS_PER_BYTE, FlVersionResourceStringTableKeySizeCheck);

// The parts of one block, as offsets from the start of the resource.
typedef struct FlVersionResourceBlock
{
	// First character of szKey.
	size_t keyOffset;

	// Characters in szKey, not including the terminating null character.
	size_t keyLength;

	// Start of Value.
	size_t valueOffset;

	// wValueLength as it is stored.
	size_t valueLength;

	// Start of the first child block.
	size_t childrenOffset;

	// End of the block, which is never past the end of its parent.
	size_t endOffset;

	// Start of the next sibling block.
	size_t nextOffset;

	// Non-zero when wLength runs past the end of the parent.
	int isCutShort;
} FlVersionResourceBlock;

// A language and code page pair, as in the VarFileInfo\Translation array.
typedef struct FlVersionResourceTranslation
{
	uint16_t language;
	uint16_t codePage;
} FlVersionResourceTranslation;

// The best String found so far.
typedef struct FlVersionResourceStringCandidate
{
	// Selection key, FL_VERSION_RESOURCE_NO_SELECTION_KEY while nothing is found.
	uint32_t selectionKey;
	size_t valueOffset;

	// Length of the value in WCHARs, not including the terminating null character.
	size_t valueLength;
} FlVersionResourceStringCandidate;

// Returns the little-endian WORD at offset. The caller guarantees that both of its bytes are inside
// the resource.
static uint16_t FlVersionResourceReadWord(_In_ const uint8_t* versionResource, _In_ size_t offset)
{
	assert(versionResource != NULL);
	return (uint16_t)((uint16_t)versionResource[offset] | (uint16_t)((uint16_t)versionResource[offset + 1] << FL_VERSION_RESOURCE_BITS_PER_BYTE));
}

// Returns offset rounded up to the next DWORD boundary.
static size_t FlVersionResourceAlignOffset(_In_ size_t offset)
{
	return (offset + (FL_VERSION_RESOURCE_BLOCK_ALIGNMENT - 1)) & ~((size_t)FL_VERSION_RESOURCE_BLOCK_ALIGNMENT - 1);
}

/*
	Reads the block that starts at blockOffset inside a parent that ends at parentEndOffset.
	Returns zero at the end of the children of the parent and for a malformed block.
*/
_Success_(return != 0) static int FlVersionResourceReadBlock(_In_ const uint8_t* versionResource, _In_ size_t blockOffset, _In_ size_t parentEndOffset, _Out_ FlVersionResourceBlock* block)
{
	assert(versionResource != NULL && block != NULL);
	assert(parentEndOffset <= FL_VERSION_RESOURCE_MAX_BLOCK_LENGTH);

	// The header and at least an empty key must fit in the parent.
	if (blockOffset + FL_VERSION_RESOURCE_MIN_BLOCK_LENGTH > parentEndOffset)
	{
		return 0;
	}

	// A length this small also stops at zero padding after the last child.
	size_t blockLength = (size_t)FlVersionResourceReadWord(versionResource, blockOffset + FL_VERSION_RESOURCE_BLOCK_LENGTH_OFFSET);
	if (blockLength < FL_VERSION_RESOURCE_MIN_BLOCK_LENGTH)
	{
		return 0;
	}

	size_t endOffset = blockOffset + blockLength;
	int isCutShort = endOffset > parentEndOffset;
	if (isCutShort)
	{
		endOffset = parentEndOffset;
	}

	// szKey must be terminated inside the block.
	size_t keyOffset = blockOffset + FL_VERSION_RESOURCE_BLOCK_KEY_OFFSET;
	size_t keyEndOffset = keyOffset;
	while (FlVersionResourceReadWord(versionResource, keyEndOffset) != 0)
	{
		keyEndOffset += FL_VERSION_RESOURCE_CHARACTER_SIZE;
		if (keyEndOffset + FL_VERSION_RESOURCE_CHARACTER_SIZE > endOffset)
		{
			return 0;
		}
	}

	size_t valueLength = (size_t)FlVersionResourceReadWord(versionResource, blockOffset + FL_VERSION_RESOURCE_BLOCK_VALUE_LENGTH_OFFSET);
	size_t valueSize = valueLength;
	if (FlVersionResourceReadWord(versionResource, blockOffset + FL_VERSION_RESOURCE_BLOCK_TYPE_OFFSET) == FL_VERSION_RESOURCE_BLOCK_TYPE_TEXT)
	{
		valueSize *= FL_VERSION_RESOURCE_CHARACTER_SIZE;
	}

	// The value and the children are kept inside the block, so nothing past it is ever read.
	size_t valueOffset = FlVersionResourceAlignOffset(keyEndOffset + FL_VERSION_RESOURCE_CHARACTER_SIZE);
	size_t childrenOffset = FlVersionResourceAlignOffset(valueOffset + valueSize);
	if (valueOffset > endOffset)
	{
		valueOffset = endOffset;
	}
	if (childrenOffset > endOffset)
	{
		childrenOffset = endOffset;
	}

	block->keyOffset = keyOffset;
	block->keyLength = (keyEndOffset - keyOffset) / FL_VERSION_RESOURCE_CHARACTER_SIZE;
	block->valueOffset = valueOffset;
	block->valueLength = valueLength;
	block->childrenOffset = childrenOffset;
	block->endOffset = endOffset;
	block->nextOffset = FlVersionResourceAlignOffset(blockOffset + blockLength);
	block->isCutShort = isCutShort;
	return 1;
}

// Returns the ASCII lower case form of a character, leaving every other character unchanged.
static WCHAR FlVersionResourceToLowerCaseAscii(_In_ WCHAR character)
{
	if (character >= L'A' && character <= L'Z')
	{
		return (WCHAR)(character - L'A' + L'a');
	}
	return character;
}

/*
	Returns a non-zero value when the key of a block equals the expectedKeyLength characters at
	expectedKey, ignoring the letter case of ASCII letters. expectedKey needs no terminating null
	character, and no character after expectedKeyLength is read.
*/
static int FlVersionResourceIsKeyEqual(_In_ const uint8_t* versionResource, _In_ const FlVersionResourceBlock* block, _In_ size_t expectedKeyLength, _In_reads_(expectedKeyLength) const WCHAR* expectedKey)
{
	assert(versionResource != NULL && block != NULL && expectedKey != NULL);

	if (block->keyLength != expectedKeyLength)
	{
		return 0;
	}

	for (size_t i = 0; i < expectedKeyLength; i++)
	{
		WCHAR keyCharacter = (WCHAR)FlVersionResourceReadWord(versionResource, block->keyOffset + (i * FL_VERSION_RESOURCE_CHARACTER_SIZE));
		if (FlVersionResourceToLowerCaseAscii(keyCharacter) != FlVersionResourceToLowerCaseAscii(expectedKey[i]))
		{
			return 0;
		}
	}
	return 1;
}

/*
	Reads the root block and checks that it is a VS_VERSIONINFO block. The root ends at its wLength
	or at the end of the data, whichever comes first. Returns zero if the data does not begin with a
	VS_VERSIONINFO block.
*/
_Success_(return != 0) static int FlVersionResourceOpenRootBlock(_In_ size_t versionResourceSize, _In_reads_bytes_(versionResourceSize) const uint8_t* versionResource, _Out_ FlVersionResourceBlock* rootBlock)
{
	assert(versionResource != NULL && rootBlock != NULL);

	// The header and at least an empty key must be inside the data before anything is read.
	if (versionResourceSize < FL_VERSION_RESOURCE_MIN_BLOCK_LENGTH)
	{
		return 0;
	}

	size_t rootLength = (size_t)FlVersionResourceReadWord(versionResource, FL_VERSION_RESOURCE_BLOCK_LENGTH_OFFSET);
	if (rootLength > versionResourceSize)
	{
		rootLength = versionResourceSize;
	}

	return FlVersionResourceReadBlock(versionResource, 0, rootLength, rootBlock) &&
		FlVersionResourceIsKeyEqual(versionResource, rootBlock, FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_VERSION_RESOURCE_VERSION_INFO_KEY), FL_VERSION_RESOURCE_VERSION_INFO_KEY);
}

// Converts one hexadecimal digit of either letter case. Returns zero for any other character.
_Success_(return != 0) static int FlVersionResourceParseHexadecimalDigit(_In_ WCHAR character, _Out_ uint32_t* digitValue)
{
	assert(digitValue != NULL);

	if (character >= L'0' && character <= L'9')
	{
		*digitValue = (uint32_t)(character - L'0');
		return 1;
	}
	if (character >= L'A' && character <= L'F')
	{
		*digitValue = (uint32_t)(character - L'A') + FL_VERSION_RESOURCE_HEXADECIMAL_LETTER_VALUE;
		return 1;
	}
	if (character >= L'a' && character <= L'f')
	{
		*digitValue = (uint32_t)(character - L'a') + FL_VERSION_RESOURCE_HEXADECIMAL_LETTER_VALUE;
		return 1;
	}
	return 0;
}

/*
	Reads the language and the code page from the key of a StringTable, which is eight hexadecimal
	digits such as "040904B0". Returns zero for any other key.
*/
_Success_(return != 0) static int FlVersionResourceParseStringTableKey(_In_ const uint8_t* versionResource, _In_ const FlVersionResourceBlock* stringTableBlock, _Out_ FlVersionResourceTranslation* translation)
{
	assert(versionResource != NULL && stringTableBlock != NULL && translation != NULL);

	if (stringTableBlock->keyLength != FL_VERSION_RESOURCE_STRING_TABLE_KEY_LENGTH)
	{
		return 0;
	}

	uint32_t keyValue = 0;
	for (size_t i = 0; i < FL_VERSION_RESOURCE_STRING_TABLE_KEY_LENGTH; i++)
	{
		WCHAR character = (WCHAR)FlVersionResourceReadWord(versionResource, stringTableBlock->keyOffset + (i * FL_VERSION_RESOURCE_CHARACTER_SIZE));
		uint32_t digitValue = 0;
		if (!FlVersionResourceParseHexadecimalDigit(character, &digitValue))
		{
			return 0;
		}
		keyValue = (keyValue << FL_VERSION_RESOURCE_HEXADECIMAL_DIGIT_BITS) | digitValue;
	}

	translation->language = (uint16_t)(keyValue >> FL_VERSION_RESOURCE_STRING_TABLE_LANGUAGE_SHIFT);
	translation->codePage = (uint16_t)(keyValue & FL_VERSION_RESOURCE_STRING_TABLE_CODE_PAGE_MASK);
	return 1;
}

/*
	Reads the first entry of the VarFileInfo\Translation array. Returns zero if the resource has no
	such entry.
*/
_Success_(return != 0) static int FlVersionResourceFindFirstTranslation(_In_ const uint8_t* versionResource, _In_ const FlVersionResourceBlock* rootBlock, _Out_ FlVersionResourceTranslation* firstTranslation)
{
	assert(versionResource != NULL && rootBlock != NULL && firstTranslation != NULL);

	FlVersionResourceBlock varFileInfoBlock;
	for (size_t varFileInfoOffset = rootBlock->childrenOffset; FlVersionResourceReadBlock(versionResource, varFileInfoOffset, rootBlock->endOffset, &varFileInfoBlock); varFileInfoOffset = varFileInfoBlock.nextOffset)
	{
		if (FlVersionResourceIsKeyEqual(versionResource, &varFileInfoBlock, FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_VERSION_RESOURCE_VAR_FILE_INFO_KEY), FL_VERSION_RESOURCE_VAR_FILE_INFO_KEY))
		{
			FlVersionResourceBlock translationBlock;
			for (size_t translationOffset = varFileInfoBlock.childrenOffset; FlVersionResourceReadBlock(versionResource, translationOffset, varFileInfoBlock.endOffset, &translationBlock); translationOffset = translationBlock.nextOffset)
			{
				// Each entry is the language in the low WORD and the code page in the high WORD of a
				// DWORD.
				if (FlVersionResourceIsKeyEqual(versionResource, &translationBlock, FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_VERSION_RESOURCE_TRANSLATION_KEY), FL_VERSION_RESOURCE_TRANSLATION_KEY) &&
					translationBlock.valueLength != 0 &&
					translationBlock.valueOffset + FL_VERSION_RESOURCE_TRANSLATION_ENTRY_SIZE <= translationBlock.endOffset)
				{
					firstTranslation->language = FlVersionResourceReadWord(versionResource, translationBlock.valueOffset + FL_VERSION_RESOURCE_TRANSLATION_LANGUAGE_OFFSET);
					firstTranslation->codePage = FlVersionResourceReadWord(versionResource, translationBlock.valueOffset + FL_VERSION_RESOURCE_TRANSLATION_CODE_PAGE_OFFSET);
					return 1;
				}
			}
		}
	}
	return 0;
}

/*
	Returns the selection key of a StringTable. See the implementation notes at the beginning of this
	file. firstTranslation is NULL when the resource has no Translation entry.
*/
static uint32_t FlVersionResourceStringTableSelectionKey(_In_ const uint8_t* versionResource, _In_ const FlVersionResourceBlock* stringTableBlock, _In_opt_ const FlVersionResourceTranslation* firstTranslation)
{
	assert(versionResource != NULL && stringTableBlock != NULL);

	FlVersionResourceTranslation translation;
	if (!FlVersionResourceParseStringTableKey(versionResource, stringTableBlock, &translation))
	{
		return FlVersionResourceSelectionKey(FL_VERSION_RESOURCE_LANGUAGE_RANK_OTHER, 0);
	}

	int isFirstTranslation = firstTranslation != NULL && translation.language == firstTranslation->language && translation.codePage == firstTranslation->codePage;

	// Unicode tables are ranked by their language exactly like RT_VERSION data.
	if (translation.codePage == FL_VERSION_RESOURCE_CODE_PAGE_UNICODE)
	{
		return FlVersionResourceSelectionKey(FlVersionResourceLanguageRank(translation.language), isFirstTranslation);
	}
	return FlVersionResourceSelectionKey(FL_VERSION_RESOURCE_LANGUAGE_RANK_OTHER, isFirstTranslation);
}

/*
	Finds the String whose key is the stringKeyLength characters at stringKey in one StringTable.
	When the table has the same key more than once, the first one is used. Returns zero if the
	table does not have the key.
*/
_Success_(return != 0) static int FlVersionResourceFindStringInTable(_In_ const uint8_t* versionResource, _In_ const FlVersionResourceBlock* stringTableBlock, _In_ size_t stringKeyLength, _In_reads_(stringKeyLength) const WCHAR* stringKey, _Out_ FlVersionResourceBlock* stringBlock)
{
	assert(versionResource != NULL && stringTableBlock != NULL && stringKey != NULL && stringBlock != NULL);

	for (size_t stringOffset = stringTableBlock->childrenOffset; FlVersionResourceReadBlock(versionResource, stringOffset, stringTableBlock->endOffset, stringBlock); stringOffset = stringBlock->nextOffset)
	{
		if (FlVersionResourceIsKeyEqual(versionResource, stringBlock, stringKeyLength, stringKey))
		{
			return 1;
		}
	}
	return 0;
}

/*
	Measures the value of a String. It ends at the first null character, after wValueLength
	characters when that is not zero, or at the end of the block, whichever comes first.
	wValueLength is only an upper limit, because the tools that write version resources do not
	agree on whether it counts the terminating null character. Returns zero when the value is cut
	off, which is when the block was cut short and neither a null character nor wValueLength ends
	the value inside it.
*/
_Success_(return != 0) static int FlVersionResourceMeasureStringValue(_In_ const uint8_t* versionResource, _In_ const FlVersionResourceBlock* stringBlock, _Out_ size_t* valueLength)
{
	assert(versionResource != NULL && stringBlock != NULL && valueLength != NULL);
	assert(stringBlock->valueOffset <= stringBlock->endOffset);

	size_t characterLimit = (stringBlock->endOffset - stringBlock->valueOffset) / FL_VERSION_RESOURCE_CHARACTER_SIZE;
	int isLengthInside = 0;
	if (stringBlock->valueLength != 0 && stringBlock->valueLength <= characterLimit)
	{
		characterLimit = stringBlock->valueLength;
		isLengthInside = 1;
	}

	size_t characterCount = 0;
	while (characterCount < characterLimit && FlVersionResourceReadWord(versionResource, stringBlock->valueOffset + (characterCount * FL_VERSION_RESOURCE_CHARACTER_SIZE)) != 0)
	{
		characterCount++;
	}

	*valueLength = characterCount;
	return characterCount < characterLimit || isLengthInside || !stringBlock->isCutShort;
}

/*
	Considers the String named by stringKey and stringKeyLength in every StringTable of one
	StringFileInfo block. On equal selection keys the earlier table stays, which makes table order
	the final tie-breaker.
*/
static void FlVersionResourceScanStringFileInfo(_In_ const uint8_t* versionResource, _In_ const FlVersionResourceBlock* stringFileInfoBlock, _In_ size_t stringKeyLength, _In_reads_(stringKeyLength) const WCHAR* stringKey, _In_opt_ const FlVersionResourceTranslation* firstTranslation, _Inout_ FlVersionResourceStringCandidate* bestCandidate)
{
	assert(versionResource != NULL && stringFileInfoBlock != NULL && stringKey != NULL && bestCandidate != NULL);

	FlVersionResourceBlock stringTableBlock;
	for (size_t stringTableOffset = stringFileInfoBlock->childrenOffset;
		bestCandidate->selectionKey != FL_VERSION_RESOURCE_BEST_SELECTION_KEY && FlVersionResourceReadBlock(versionResource, stringTableOffset, stringFileInfoBlock->endOffset, &stringTableBlock);
		stringTableOffset = stringTableBlock.nextOffset)
	{
		uint32_t selectionKey = FlVersionResourceStringTableSelectionKey(versionResource, &stringTableBlock, firstTranslation);
		if (selectionKey < bestCandidate->selectionKey)
		{
			FlVersionResourceBlock stringBlock;
			size_t valueLength = 0;
			if (FlVersionResourceFindStringInTable(versionResource, &stringTableBlock, stringKeyLength, stringKey, &stringBlock) &&
				FlVersionResourceMeasureStringValue(versionResource, &stringBlock, &valueLength))
			{
				bestCandidate->selectionKey = selectionKey;
				bestCandidate->valueOffset = stringBlock.valueOffset;
				bestCandidate->valueLength = valueLength;
			}
		}
	}
}

/*
	Copies the value of the String named by stringKey and stringKeyLength from the StringFileInfo
	block of a version resource to buffer, without a terminating null character, and writes its
	length in WCHARs to stringLength. Nothing outside the versionResourceSize bytes at
	versionResource is read. Returns zero and writes 0 to stringLength if the resource has no such
	String, if the value of the String is cut off, or if the value is longer than bufferLength.
*/
_Success_(return != 0) static int FlVersionResourceGetString(_In_ size_t versionResourceSize, _In_reads_bytes_(versionResourceSize) const uint8_t* versionResource, _In_ size_t stringKeyLength, _In_reads_(stringKeyLength) const WCHAR* stringKey, _In_ size_t bufferLength, _Out_writes_to_(bufferLength, *stringLength) WCHAR* buffer, _Out_ size_t* stringLength)
{
	assert(versionResource != NULL && stringKey != NULL && buffer != NULL && stringLength != NULL);
	*stringLength = 0;

	FlVersionResourceBlock rootBlock;
	if (!FlVersionResourceOpenRootBlock(versionResourceSize, versionResource, &rootBlock))
	{
		return 0;
	}

	FlVersionResourceTranslation firstTranslation;
	int hasFirstTranslation = FlVersionResourceFindFirstTranslation(versionResource, &rootBlock, &firstTranslation);

	FlVersionResourceStringCandidate bestCandidate;
	bestCandidate.selectionKey = FL_VERSION_RESOURCE_NO_SELECTION_KEY;
	bestCandidate.valueOffset = 0;
	bestCandidate.valueLength = 0;

	// Normally there is exactly one StringFileInfo block, but every one is scanned.
	FlVersionResourceBlock stringFileInfoBlock;
	for (size_t stringFileInfoOffset = rootBlock.childrenOffset;
		bestCandidate.selectionKey != FL_VERSION_RESOURCE_BEST_SELECTION_KEY && FlVersionResourceReadBlock(versionResource, stringFileInfoOffset, rootBlock.endOffset, &stringFileInfoBlock);
		stringFileInfoOffset = stringFileInfoBlock.nextOffset)
	{
		if (FlVersionResourceIsKeyEqual(versionResource, &stringFileInfoBlock, FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_VERSION_RESOURCE_STRING_FILE_INFO_KEY), FL_VERSION_RESOURCE_STRING_FILE_INFO_KEY))
		{
			FlVersionResourceScanStringFileInfo(versionResource, &stringFileInfoBlock, stringKeyLength, stringKey, hasFirstTranslation ? &firstTranslation : NULL, &bestCandidate);
		}
	}

	if (bestCandidate.selectionKey == FL_VERSION_RESOURCE_NO_SELECTION_KEY || bestCandidate.valueLength > bufferLength)
	{
		return 0;
	}

	// Every character of the value was read inside its block when it was measured, so the copy
	// stays inside the resource.
	for (size_t i = 0; i < bestCandidate.valueLength; i++)
	{
		buffer[i] = (WCHAR)FlVersionResourceReadWord(versionResource, bestCandidate.valueOffset + (i * FL_VERSION_RESOURCE_CHARACTER_SIZE));
	}
	*stringLength = bestCandidate.valueLength;
	return 1;
}

// ------------------------------------------------------------------------------------------------
// Path construction
// ------------------------------------------------------------------------------------------------

// Largest length of a path in WCHARs, not including the terminating null character.
#define FL_APPLICATION_DATA_MAX_PATH_LENGTH ((size_t)UNICODE_STRING_MAX_CHARS)

// Capacity in WCHARs of a temporary path buffer, which holds a path of the largest length and its
// terminating null character.
#define FL_APPLICATION_DATA_PATH_BUFFER_LENGTH (FL_APPLICATION_DATA_MAX_PATH_LENGTH + 1)

// Number of temporary path buffers that building each path needs.
#define FL_APPLICATION_DATA_PROGRAM_DIRECTORY_BUFFER_COUNT 1
#define FL_APPLICATION_DATA_APPLICATION_DATA_DIRECTORY_BUFFER_COUNT 2

// Number of additional temporary path buffers that the UTF-8 functions need, which hold the UTF-16
// path that they convert.
#define FL_APPLICATION_DATA_UTF8_CONVERSION_BUFFER_COUNT 1

// Number of additional temporary path buffers that a relative path of the caller needs, which hold
// the current directory that the path is resolved against. They follow the other temporary path
// buffers of a function, so the offsets of those buffers do not depend on the path.
#define FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT 1

// Largest number of temporary path buffers that any public function needs, which is the number
// that saving a file, creating a directory or deleting a directory needs for a relative path.
#define FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT 5

// Largest length of one directory name, which is one component of a path, in WCHARs.
#define FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH 255

// The path separator that this library writes, and the other one that Windows accepts.
#define FL_APPLICATION_DATA_PATH_SEPARATOR L'\\'
#define FL_APPLICATION_DATA_ALTERNATIVE_PATH_SEPARATOR L'/'

// The extended-length prefix of a path, and the character that distinguishes its NT form "\??\"
// from its Win32 form "\\?\". The two forms differ only by their second character.
static const WCHAR FL_APPLICATION_DATA_EXTENDED_PREFIX[] = L"\\\\?\\";
#define FL_APPLICATION_DATA_NT_PREFIX_CHARACTER L'?'
#define FL_APPLICATION_DATA_NT_PREFIX_CHARACTER_OFFSET 1

// The first character that is not a control character. Windows does not allow control characters
// in file names.
#define FL_APPLICATION_DATA_FIRST_NON_CONTROL_CHARACTER 0x20

// Characters other than control characters that Windows does not allow in file names.
static const WCHAR FL_APPLICATION_DATA_INVALID_NAME_CHARACTERS[] = L"<>:\"/\\|?*";

// Names that Windows reserves for devices. Their length is FL_APPLICATION_DATA_DEVICE_NAME_LENGTH.
static const WCHAR* const FL_APPLICATION_DATA_DEVICE_NAMES[] = { L"CON", L"PRN", L"AUX", L"NUL" };
#define FL_APPLICATION_DATA_DEVICE_NAME_LENGTH 3

// Prefixes of the numbered device names that Windows reserves, such as COM1 and LPT1. Their length
// is FL_APPLICATION_DATA_DEVICE_NAME_LENGTH, and the name is the prefix followed by one digit.
static const WCHAR* const FL_APPLICATION_DATA_NUMBERED_DEVICE_NAME_PREFIXES[] = { L"COM", L"LPT" };
#define FL_APPLICATION_DATA_NUMBERED_DEVICE_NAME_LENGTH (FL_APPLICATION_DATA_DEVICE_NAME_LENGTH + 1)

// The superscript digits that Windows also accepts as the digit of a numbered device name.
#define FL_APPLICATION_DATA_SUPERSCRIPT_ONE 0x00B9
#define FL_APPLICATION_DATA_SUPERSCRIPT_TWO 0x00B2
#define FL_APPLICATION_DATA_SUPERSCRIPT_THREE 0x00B3

// Name of the environment variable that holds the local application data directory.
static const WCHAR FL_APPLICATION_DATA_LOCAL_APPLICATION_DATA_VARIABLE[] = L"LOCALAPPDATA";

// The library that provides GetUserProfileDirectoryW, and the name of that procedure.
static const WCHAR FL_APPLICATION_DATA_USER_ENVIRONMENT_LIBRARY[] = L"Userenv.dll";
static const char FL_APPLICATION_DATA_GET_USER_PROFILE_DIRECTORY_PROCEDURE[] = "GetUserProfileDirectoryW";

// Keys of the version resource strings that name the directories.
static const WCHAR FL_APPLICATION_DATA_COMPANY_NAME_KEY[] = L"CompanyName";
static const WCHAR FL_APPLICATION_DATA_PRODUCT_NAME_KEY[] = L"ProductName";

FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH <= MAXDWORD, FlApplicationDataPathBufferLengthCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_APPLICATION_DATA_DIRECTORY_BUFFER_COUNT + FL_APPLICATION_DATA_UTF8_CONVERSION_BUFFER_COUNT <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT, FlApplicationDataDirectoryBufferCountCheck);

// Type of GetUserProfileDirectoryW, which is loaded from Userenv.dll at run time. The annotations
// are those of its declaration in UserEnv.h.
typedef BOOL (WINAPI* FlApplicationDataGetUserProfileDirectoryProcedure)(_In_ HANDLE token, _Out_writes_opt_(*profileDirectorySize) LPWSTR profileDirectory, _Inout_ LPDWORD profileDirectorySize);

// Returns the last error of the calling thread as an HRESULT. An error that is not set is reported
// as ERROR_UNIDENTIFIED_ERROR, so a failure never turns into S_OK.
static HRESULT FlApplicationDataLastErrorToHresult(void)
{
	DWORD lastError = GetLastError();
	if (lastError == ERROR_SUCCESS)
	{
		lastError = ERROR_UNIDENTIFIED_ERROR;
	}
	return HRESULT_FROM_WIN32(lastError);
}

/*
	Allocates bufferCount temporary path buffers of FL_APPLICATION_DATA_PATH_BUFFER_LENGTH WCHARs as
	one block of memory. Returns NULL if the allocation fails.
*/
static _Ret_maybenull_ WCHAR* FlApplicationDataAllocatePathBuffers(_In_ size_t bufferCount)
{
	assert(bufferCount != 0 && bufferCount <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT);
	return (WCHAR*)VirtualAlloc(NULL, bufferCount * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH * sizeof(WCHAR), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

// Frees temporary path buffers allocated with FlApplicationDataAllocatePathBuffers.
static void FlApplicationDataFreePathBuffers(_In_ WCHAR* buffers)
{
	assert(buffers != NULL);
	BOOL isFreed = VirtualFree(buffers, 0, MEM_RELEASE);
	assert(isFreed);
	(void)isFreed;
}

// Returns a non-zero value when a character is a path separator.
static int FlApplicationDataIsPathSeparator(_In_ WCHAR character)
{
	return character == FL_APPLICATION_DATA_PATH_SEPARATOR || character == FL_APPLICATION_DATA_ALTERNATIVE_PATH_SEPARATOR;
}

// Returns a non-zero value when a path contains a null character. The system would end the path at
// that character and use a different file than the one that the whole path names.
static int FlApplicationDataPathHasNullCharacter(_In_ size_t pathLength, _In_reads_(pathLength) const WCHAR* path)
{
	assert(path != NULL);

	for (size_t i = 0; i < pathLength; i++)
	{
		if (path[i] == L'\0')
		{
			return 1;
		}
	}
	return 0;
}

// Returns the offset of the file name in a path, which is the offset after the last path
// separator, or 0 if the path has no path separator.
static size_t FlApplicationDataFileNameOffset(_In_ size_t pathLength, _In_reads_(pathLength) const WCHAR* path)
{
	assert(path != NULL);

	size_t fileNameOffset = pathLength;
	while (fileNameOffset != 0 && !FlApplicationDataIsPathSeparator(path[fileNameOffset - 1]))
	{
		fileNameOffset--;
	}
	return fileNameOffset;
}

/*
	Returns a non-zero value when a name is a name that Windows reserves for a device. The name
	before its first period, without the spaces that precede that period, is what Windows compares,
	so "NUL.txt" and "NUL .txt" are reserved like "NUL". The comparison ignores the letter case of
	ASCII letters.
*/
static int FlApplicationDataIsDeviceName(_In_ size_t nameLength, _In_reads_(nameLength) const WCHAR* name)
{
	assert(name != NULL);

	size_t baseNameLength = 0;
	while (baseNameLength != nameLength && name[baseNameLength] != L'.')
	{
		baseNameLength++;
	}
	while (baseNameLength != 0 && name[baseNameLength - 1] == L' ')
	{
		baseNameLength--;
	}

	if (baseNameLength == FL_APPLICATION_DATA_DEVICE_NAME_LENGTH)
	{
		for (size_t i = 0; i < sizeof(FL_APPLICATION_DATA_DEVICE_NAMES) / sizeof(FL_APPLICATION_DATA_DEVICE_NAMES[0]); i++)
		{
			size_t matchLength = 0;
			while (matchLength != FL_APPLICATION_DATA_DEVICE_NAME_LENGTH && FlVersionResourceToLowerCaseAscii(name[matchLength]) == FlVersionResourceToLowerCaseAscii(FL_APPLICATION_DATA_DEVICE_NAMES[i][matchLength]))
			{
				matchLength++;
			}
			if (matchLength == FL_APPLICATION_DATA_DEVICE_NAME_LENGTH)
			{
				return 1;
			}
		}
	}
	else if (baseNameLength == FL_APPLICATION_DATA_NUMBERED_DEVICE_NAME_LENGTH)
	{
		WCHAR digit = name[FL_APPLICATION_DATA_DEVICE_NAME_LENGTH];
		if ((digit >= L'0' && digit <= L'9') || digit == FL_APPLICATION_DATA_SUPERSCRIPT_ONE || digit == FL_APPLICATION_DATA_SUPERSCRIPT_TWO || digit == FL_APPLICATION_DATA_SUPERSCRIPT_THREE)
		{
			for (size_t i = 0; i < sizeof(FL_APPLICATION_DATA_NUMBERED_DEVICE_NAME_PREFIXES) / sizeof(FL_APPLICATION_DATA_NUMBERED_DEVICE_NAME_PREFIXES[0]); i++)
			{
				size_t matchLength = 0;
				while (matchLength != FL_APPLICATION_DATA_DEVICE_NAME_LENGTH && FlVersionResourceToLowerCaseAscii(name[matchLength]) == FlVersionResourceToLowerCaseAscii(FL_APPLICATION_DATA_NUMBERED_DEVICE_NAME_PREFIXES[i][matchLength]))
				{
					matchLength++;
				}
				if (matchLength == FL_APPLICATION_DATA_DEVICE_NAME_LENGTH)
				{
					return 1;
				}
			}
		}
	}
	return 0;
}

/*
	Returns a non-zero value when a name can be used as the name of one directory of a path. The
	name must not be empty or longer than FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH, must not
	contain a control character or any of FL_APPLICATION_DATA_INVALID_NAME_CHARACTERS, must not end
	with a period or a space, which Windows removes from the end of a name, and must not be a name
	that Windows reserves for a device. The rule about the end of the name also rejects "." and
	"..", so a valid name can never move the path to another directory.
*/
static int FlApplicationDataIsValidDirectoryName(_In_ size_t nameLength, _In_reads_(nameLength) const WCHAR* name)
{
	assert(name != NULL);

	if (nameLength == 0 || nameLength > FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH)
	{
		return 0;
	}
	if (name[nameLength - 1] == L'.' || name[nameLength - 1] == L' ')
	{
		return 0;
	}

	for (size_t i = 0; i < nameLength; i++)
	{
		if (name[i] < FL_APPLICATION_DATA_FIRST_NON_CONTROL_CHARACTER)
		{
			return 0;
		}
		for (size_t j = 0; j < FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_INVALID_NAME_CHARACTERS); j++)
		{
			if (name[i] == FL_APPLICATION_DATA_INVALID_NAME_CHARACTERS[j])
			{
				return 0;
			}
		}
	}

	return !FlApplicationDataIsDeviceName(nameLength, name);
}

/*
	Appends a path separator and a directory name to a path that is being built in a temporary path
	buffer. Returns zero and leaves the path unchanged if the result would be longer than
	FL_APPLICATION_DATA_MAX_PATH_LENGTH.
*/
_Success_(return != 0) static int FlApplicationDataAppendDirectoryName(_Inout_updates_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* path, _Inout_ size_t* pathLength, _In_ size_t nameLength, _In_reads_(nameLength) const WCHAR* name)
{
	assert(path != NULL && pathLength != NULL && name != NULL);
	assert(*pathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH && nameLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);

	if (nameLength + 1 > FL_APPLICATION_DATA_MAX_PATH_LENGTH - *pathLength)
	{
		return 0;
	}

	path[*pathLength] = FL_APPLICATION_DATA_PATH_SEPARATOR;
	memcpy(path + *pathLength + 1, name, nameLength * sizeof(WCHAR));
	*pathLength += nameLength + 1;
	return 1;
}

/*
	Normalizes a path with FlWin32GetFullyQualifiedPath and writes it to the buffer of the caller,
	as the public functions of this file document. A path that has no volume root is resolved
	against basePath, the current directory that FlApplicationDataGetCurrentDirectory reads. The
	base path is empty for a path that has a volume root and for every path that the system
	reports, so such a path that can not be normalized on its own gives
	HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME). Only the pathLength characters of the path and the
	basePathLength characters of the base path are read. A base path that is NULL is empty.
*/
static HRESULT FlApplicationDataNormalizePath(_In_ size_t pathLength, _In_reads_(pathLength) const WCHAR* path, _In_ size_t basePathLength, _In_reads_opt_(basePathLength) const WCHAR* basePath, _In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *normalizedPathLength) WCHAR* pathBuffer, _Out_ size_t* normalizedPathLength)
{
	assert(path != NULL && normalizedPathLength != NULL);
	assert(pathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	assert(basePath != NULL || basePathLength == 0);
	assert(basePathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	*normalizedPathLength = 0;

	// FlWin32GetFullyQualifiedPath reads a base path of any length that is not 0, so a missing base
	// path is given to it as an empty one.
	if (basePath == NULL)
	{
		basePathLength = 0;
	}

	// The length is queried first, so that nothing is written to the buffer of the caller unless
	// the whole path is valid and fits in it. A path that has no volume root gives zero when the
	// base path is empty.
	size_t requiredLength = FlWin32GetFullyQualifiedPath(pathLength, path, basePathLength, basePath, 0, NULL);
	if (requiredLength == 0)
	{
		return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
	}
	if (requiredLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}

	*normalizedPathLength = requiredLength;
	if (requiredLength > pathBufferSize)
	{
		return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
	}

	size_t writtenLength = FlWin32GetFullyQualifiedPath(pathLength, path, basePathLength, basePath, pathBufferSize, pathBuffer);
	assert(writtenLength == requiredLength);
	(void)writtenLength;
	return S_OK;
}

/*
	Returns a non-zero value when a path begins with the extended-length prefix "\\?\" or with its NT
	form "\??\", as FlWin32GetVolumeDirectoryPath recognizes them. Only the pathLength characters of
	the path are read.
*/
static int FlApplicationDataHasExtendedPrefix(_In_ size_t pathLength, _In_reads_(pathLength) const WCHAR* path)
{
	assert(path != NULL);

	size_t prefixLength = FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_EXTENDED_PREFIX);
	if (pathLength < prefixLength)
	{
		return 0;
	}
	for (size_t i = 0; i < prefixLength; i++)
	{
		int isNtPrefixCharacter = i == FL_APPLICATION_DATA_NT_PREFIX_CHARACTER_OFFSET && path[i] == FL_APPLICATION_DATA_NT_PREFIX_CHARACTER;
		if (path[i] != FL_APPLICATION_DATA_EXTENDED_PREFIX[i] && !isNtPrefixCharacter)
		{
			return 0;
		}
	}
	return 1;
}

/*
	Returns a non-zero value when a path of the caller is relative, which is when
	FlWin32GetVolumeDirectoryPath finds no volume root in it and it does not begin with the
	extended-length prefix "\\?\" or its NT form "\??\". The implementation notes at the beginning
	of this file describe how a relative path is resolved and how that differs from Windows.
	A path with the extended-length prefix is never relative, because Windows never resolves it
	against the current directory, also when it has no volume root that
	FlWin32GetVolumeDirectoryPath recognizes, such as "\\?\pipe\name". Such a path is normalized
	without a base path, which rejects it.
	An absolute path whose ".." components lead above its volume root counts as relative, because
	FlWin32GetVolumeDirectoryPath returns 0 for it too. FlWin32GetFullyQualifiedPath ignores the base
	path of such a path and rejects it, so it fails as it does without a base path.
*/
static int FlApplicationDataIsRelativePath(_In_ size_t pathLength, _In_reads_(pathLength) const WCHAR* path)
{
	assert(path != NULL && pathLength != 0);
	return !FlApplicationDataHasExtendedPrefix(pathLength, path) && FlWin32GetVolumeDirectoryPath(pathLength, path, 0, NULL, 0, NULL) == 0;
}

/*
	Returns a non-zero value when a UTF-8 path of the caller may be relative, which is when
	FlWin32GetVolumeDirectoryPathUtf8 finds no volume root in it. A function that needs to know
	whether a path is relative before it has converted the path to UTF-16 uses this to decide whether
	the current directory is read, and it then decides with FlApplicationDataIsRelativePath on the
	UTF-16 form of the path whether the current directory is used.
	Every character that a volume root is made of is an ASCII character, which UTF-8 encodes as
	itself, so every path that is relative in UTF-16 may be relative in UTF-8 too. The function also
	returns a non-zero value for some paths that are not relative in UTF-16: a path with the
	extended-length prefix but without a volume root, and a drive root whose drive letter is not an
	ASCII character, which then takes more than one byte. The current directory is then read for
	nothing.
*/
static int FlApplicationDataMayBeRelativePathUtf8(_In_ size_t pathLength, _In_reads_(pathLength) const char* path)
{
	assert(path != NULL && pathLength != 0);
	return FlWin32GetVolumeDirectoryPathUtf8(pathLength, path, 0, NULL, 0, NULL) == 0;
}

/*
	Writes the current directory of the calling process, as GetCurrentDirectoryW reports it, to a
	temporary path buffer and its length to currentDirectoryLength. The directory is used as it is:
	GetCurrentDirectoryW can report the root directory of a UNC share as "\\server\share", without a
	path separator at its end, and FlWin32GetFullyQualifiedPath accepts that as a volume root. The
	directory is not longer than FL_APPLICATION_DATA_MAX_PATH_LENGTH characters.
*/
static HRESULT FlApplicationDataGetCurrentDirectory(_Out_writes_to_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, *currentDirectoryLength) WCHAR* currentDirectory, _Out_ size_t* currentDirectoryLength)
{
	assert(currentDirectory != NULL && currentDirectoryLength != NULL);
	*currentDirectoryLength = 0;

	// A directory that does not fit is reported with the size of the buffer that it needs, which
	// counts its terminating null character, so a result as large as the buffer did not fit.
	DWORD length = GetCurrentDirectoryW((DWORD)FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, currentDirectory);
	if (length == 0)
	{
		return FlApplicationDataLastErrorToHresult();
	}
	if ((size_t)length >= FL_APPLICATION_DATA_PATH_BUFFER_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}

	*currentDirectoryLength = (size_t)length;
	return S_OK;
}

/*
	Allocates bufferCount temporary path buffers as one block of memory, followed by
	FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT more when isRelativePath is non-zero, and
	writes the block to pathBuffers. For a relative path, the current directory is written to the
	last buffer with FlApplicationDataGetCurrentDirectory, and that buffer and the length of the
	directory are written to basePath and basePathLength. For any other path, basePath receives NULL
	and basePathLength 0, so that the path is normalized without a base path. pathBuffers receives
	the block, which is never NULL, if the function succeeds, and NULL if it fails, in which case
	nothing is left allocated.
*/
static HRESULT FlApplicationDataAllocatePathBuffersForPath(_In_ size_t bufferCount, _In_ int isRelativePath, _Outptr_ WCHAR** pathBuffers, _Out_ size_t* basePathLength, _Outptr_result_maybenull_ const WCHAR** basePath)
{
	assert(pathBuffers != NULL && basePathLength != NULL && basePath != NULL);
	assert(bufferCount != 0 && bufferCount + FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT);
	*pathBuffers = NULL;
	*basePathLength = 0;
	*basePath = NULL;

	WCHAR* buffers = FlApplicationDataAllocatePathBuffers(bufferCount + (isRelativePath ? FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT : 0));
	if (buffers == NULL)
	{
		return E_OUTOFMEMORY;
	}

	if (isRelativePath)
	{
		WCHAR* currentDirectory = buffers + (bufferCount * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH);
		size_t currentDirectoryLength = 0;
		HRESULT result = FlApplicationDataGetCurrentDirectory(currentDirectory, &currentDirectoryLength);
		if (FAILED(result))
		{
			FlApplicationDataFreePathBuffers(buffers);
			return result;
		}
		*basePathLength = currentDirectoryLength;
		*basePath = currentDirectory;
	}

	*pathBuffers = buffers;
	return S_OK;
}

/*
	Writes the path of the executable file of the calling process, as GetModuleFileNameW reports it
	for GetModuleHandleW(NULL), to a temporary path buffer and its length to pathLength. The path is
	null-terminated.
*/
static HRESULT FlApplicationDataGetExecutableFilePath(_Out_writes_to_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, *pathLength) WCHAR* path, _Out_ size_t* pathLength)
{
	assert(path != NULL && pathLength != NULL);
	*pathLength = 0;

	HMODULE executableModule = GetModuleHandleW(NULL);
	if (executableModule == NULL)
	{
		return FlApplicationDataLastErrorToHresult();
	}

	DWORD length = GetModuleFileNameW(executableModule, path, (DWORD)FL_APPLICATION_DATA_PATH_BUFFER_LENGTH);
	if (length == 0)
	{
		return FlApplicationDataLastErrorToHresult();
	}

	// A path that fills the whole buffer has been truncated, and no path can be longer than that.
	if ((size_t)length >= FL_APPLICATION_DATA_PATH_BUFFER_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}

	*pathLength = (size_t)length;
	return S_OK;
}

/*
	Writes the value of the LOCALAPPDATA environment variable to a temporary path buffer and its
	length to pathLength. Returns zero if the variable is not defined, is empty or is not a fully
	qualified path, in which case the content of the buffer is undefined.
*/
_Success_(return != 0) static int FlApplicationDataGetLocalApplicationDataDirectory(_Out_writes_to_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, *pathLength) WCHAR* path, _Out_ size_t* pathLength)
{
	assert(path != NULL && pathLength != NULL);
	*pathLength = 0;

	// Zero means that the variable is not defined or is empty. A value does not fit only when it is
	// longer than any path can be.
	DWORD length = GetEnvironmentVariableW(FL_APPLICATION_DATA_LOCAL_APPLICATION_DATA_VARIABLE, path, (DWORD)FL_APPLICATION_DATA_PATH_BUFFER_LENGTH);
	if (length == 0 || (size_t)length >= FL_APPLICATION_DATA_PATH_BUFFER_LENGTH)
	{
		return 0;
	}

	// FlWin32GetFullyQualifiedPath returns zero for a path that is not fully qualified when it has
	// no base path, and for a path that leaves its volume with "..".
	if (FlWin32GetFullyQualifiedPath((size_t)length, path, 0, NULL, 0, NULL) == 0)
	{
		return 0;
	}

	*pathLength = (size_t)length;
	return 1;
}

/*
	Writes the profile directory of the user of the calling process, as GetUserProfileDirectoryW
	reports it, to a temporary path buffer and its length to pathLength. Userenv.dll is loaded only
	for this call and unloaded before the function returns.
*/
static HRESULT FlApplicationDataGetUserProfileDirectory(_Out_writes_to_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, *pathLength) WCHAR* path, _Out_ size_t* pathLength)
{
	assert(path != NULL && pathLength != NULL);
	*pathLength = 0;

	// The library is loaded only from the system directory, so that no other library with the same
	// name can be loaded in its place.
	HMODULE userEnvironmentModule = LoadLibraryExW(FL_APPLICATION_DATA_USER_ENVIRONMENT_LIBRARY, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (userEnvironmentModule == NULL)
	{
		return FlApplicationDataLastErrorToHresult();
	}

	HRESULT result = S_OK;
	size_t length = 0;
	FlApplicationDataGetUserProfileDirectoryProcedure getUserProfileDirectory = (FlApplicationDataGetUserProfileDirectoryProcedure)GetProcAddress(userEnvironmentModule, FL_APPLICATION_DATA_GET_USER_PROFILE_DIRECTORY_PROCEDURE);
	if (getUserProfileDirectory == NULL)
	{
		result = FlApplicationDataLastErrorToHresult();
	}
	else
	{
		// The pseudo handle of the access token of the process is not opened, so it is not closed
		// either.
		DWORD profileDirectorySize = (DWORD)FL_APPLICATION_DATA_PATH_BUFFER_LENGTH;
		if (!getUserProfileDirectory(GetCurrentProcessToken(), path, &profileDirectorySize))
		{
			result = FlApplicationDataLastErrorToHresult();
		}
		else
		{
			// The directory is written null-terminated.
			while (length != FL_APPLICATION_DATA_PATH_BUFFER_LENGTH && path[length] != L'\0')
			{
				length++;
			}
			if (length == 0 || length == FL_APPLICATION_DATA_PATH_BUFFER_LENGTH)
			{
				result = HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
			}
		}
	}

	// The last error has already been read, so unloading the library can not change the result.
	BOOL isFreed = FreeLibrary(userEnvironmentModule);
	assert(isFreed);
	(void)isFreed;
	if (FAILED(result))
	{
		return result;
	}

	*pathLength = length;
	return S_OK;
}

/*
	Builds the application data directory path in the temporary path buffer path, using the
	temporary path buffer executableFilePath when the file name of the executable file is needed,
	and writes it to the buffer of the caller as FlGetApplicationDataDirectoryPathUtf16 documents.
*/
static HRESULT FlApplicationDataBuildApplicationDataDirectoryPath(_Pre_writable_size_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* path, _Pre_writable_size_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* executableFilePath,_In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) WCHAR* pathBuffer, _Out_ size_t* pathLength)
{
	assert(path != NULL && executableFilePath != NULL && pathLength != NULL);
	*pathLength = 0;

	size_t builtPathLength = 0;
	if (!FlApplicationDataGetLocalApplicationDataDirectory(path, &builtPathLength))
	{
		HRESULT profileDirectoryResult = FlApplicationDataGetUserProfileDirectory(path, &builtPathLength);
		if (FAILED(profileDirectoryResult))
		{
			return profileDirectoryResult;
		}
	}

	// Every directory name is appended after exactly one path separator. A root directory such as
	// "C:\" gets its separator back with the first name.
	while (builtPathLength != 0 && FlApplicationDataIsPathSeparator(path[builtPathLength - 1]))
	{
		builtPathLength--;
	}

	// The executable module is mapped in the image layout, so its version resource can be read in
	// place.
	const uint8_t* executableBase = (const uint8_t*)GetModuleHandleW(NULL);
	size_t versionResourceSize = 0;
	const uint8_t* versionResource = (executableBase != NULL) ? FlVersionResourceFind(executableBase, &versionResourceSize) : NULL;

	WCHAR directoryName[FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH];
	size_t directoryNameLength = 0;
	if (versionResource != NULL &&
		FlVersionResourceGetString(versionResourceSize, versionResource, FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_COMPANY_NAME_KEY), FL_APPLICATION_DATA_COMPANY_NAME_KEY, FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH, directoryName, &directoryNameLength) &&
		FlApplicationDataIsValidDirectoryName(directoryNameLength, directoryName))
	{
		if (!FlApplicationDataAppendDirectoryName(path, &builtPathLength, directoryNameLength, directoryName))
		{
			return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
		}
	}

	if (versionResource != NULL &&
		FlVersionResourceGetString(versionResourceSize, versionResource, FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_PRODUCT_NAME_KEY), FL_APPLICATION_DATA_PRODUCT_NAME_KEY, FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH, directoryName, &directoryNameLength) &&
		FlApplicationDataIsValidDirectoryName(directoryNameLength, directoryName))
	{
		if (!FlApplicationDataAppendDirectoryName(path, &builtPathLength, directoryNameLength, directoryName))
		{
			return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
		}
	}
	else
	{
		size_t executableFilePathLength = 0;
		HRESULT executableFilePathResult = FlApplicationDataGetExecutableFilePath(executableFilePath, &executableFilePathLength);
		if (FAILED(executableFilePathResult))
		{
			return executableFilePathResult;
		}

		size_t fileNameOffset = FlApplicationDataFileNameOffset(executableFilePathLength, executableFilePath);
		size_t fileNameLength = executableFilePathLength - fileNameOffset;
		if (!FlApplicationDataIsValidDirectoryName(fileNameLength, executableFilePath + fileNameOffset))
		{
			return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
		}
		if (!FlApplicationDataAppendDirectoryName(path, &builtPathLength, fileNameLength, executableFilePath + fileNameOffset))
		{
			return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
		}
	}

	// The path is built on a directory that the system reports, which must be fully qualified, so it
	// has no base path.
	return FlApplicationDataNormalizePath(builtPathLength, path, 0, NULL, pathBufferSize, pathBuffer, pathLength);
}

/*
	Builds the program directory path from the path of the executable file, which is written to the
	temporary path buffer executableFilePath, and writes it to the buffer of the caller as
	FlGetProgramDirectoryPathUtf16 documents.
*/
static HRESULT FlApplicationDataBuildProgramDirectoryPath(_Pre_writable_size_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* executableFilePath, _In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) WCHAR* pathBuffer, _Out_ size_t* pathLength)
{
	assert(executableFilePath != NULL && pathLength != NULL);
	*pathLength = 0;

	size_t executableFilePathLength = 0;
	HRESULT result = FlApplicationDataGetExecutableFilePath(executableFilePath, &executableFilePathLength);
	if (FAILED(result))
	{
		return result;
	}

	// The directory is kept with the path separator that ends it, so that a root directory such as
	// "C:\" stays fully qualified. The normalization removes the separator from any other
	// directory.
	size_t directoryLength = FlApplicationDataFileNameOffset(executableFilePathLength, executableFilePath);
	if (directoryLength == 0)
	{
		return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
	}
	return FlApplicationDataNormalizePath(directoryLength, executableFilePath, 0, NULL, pathBufferSize, pathBuffer, pathLength);
}

/*
	Converts a UTF-16 path that has been built in a temporary path buffer to UTF-8 with
	FlConvertUtf16ToUtf8 and writes it to the buffer of the caller.
*/
static HRESULT FlApplicationDataConvertPathToUtf8(_In_ size_t utf16PathLength, _In_reads_(utf16PathLength) const WCHAR* utf16Path, _In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) _When_(pathBufferSize != 0, _Pre_notnull_) char* pathBuffer, _Out_ size_t* pathLength)
{
	assert(utf16Path != NULL && pathLength != NULL);
	assert(pathBuffer != NULL || pathBufferSize == 0);
	assert(utf16PathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	*pathLength = 0;
	
	// The length is queried first, because FlConvertUtf16ToUtf8 writes the part that fits into a
	// buffer that is too small, and nothing may be written to the buffer of the caller then.
	size_t requiredLength = FlConvertUtf16ToUtf8(utf16PathLength, utf16Path, 0, NULL);
	*pathLength = requiredLength;
	if (requiredLength > pathBufferSize)
	{
		return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
	}

	size_t writtenLength = FlConvertUtf16ToUtf8(utf16PathLength, utf16Path, pathBufferSize, pathBuffer);
	assert(writtenLength == requiredLength);
	(void)writtenLength;
	return S_OK;
}

// ------------------------------------------------------------------------------------------------
// Public functions
// ------------------------------------------------------------------------------------------------

HRESULT FlGetProgramDirectoryPathUtf16(_In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) WCHAR* pathBuffer, _Out_ size_t* pathLength)
{
	if (pathLength != NULL)
	{
		*pathLength = 0;
	}
	if (pathLength == NULL || (pathBuffer == NULL && pathBufferSize != 0))
	{
		return E_INVALIDARG;
	}

	WCHAR* pathBuffers = FlApplicationDataAllocatePathBuffers(FL_APPLICATION_DATA_PROGRAM_DIRECTORY_BUFFER_COUNT);
	if (pathBuffers == NULL)
	{
		return E_OUTOFMEMORY;
	}

	HRESULT result = FlApplicationDataBuildProgramDirectoryPath(pathBuffers, pathBufferSize, pathBuffer, pathLength);

	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

HRESULT FlGetApplicationDataDirectoryPathUtf16(_In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) WCHAR* pathBuffer, _Out_ size_t* pathLength)
{
	if (pathLength != NULL)
	{
		*pathLength = 0;
	}
	if (pathLength == NULL || (pathBuffer == NULL && pathBufferSize != 0))
	{
		return E_INVALIDARG;
	}

	WCHAR* pathBuffers = FlApplicationDataAllocatePathBuffers(FL_APPLICATION_DATA_APPLICATION_DATA_DIRECTORY_BUFFER_COUNT);
	if (pathBuffers == NULL)
	{
		return E_OUTOFMEMORY;
	}

	HRESULT result = FlApplicationDataBuildApplicationDataDirectoryPath(pathBuffers, pathBuffers + FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, pathBufferSize, pathBuffer, pathLength);

	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

HRESULT FlGetProgramDirectoryPathUtf8(_In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) char* pathBuffer, _Out_ size_t* pathLength)
{
	if (pathLength != NULL)
	{
		*pathLength = 0;
	}
	if (pathLength == NULL || (pathBuffer == NULL && pathBufferSize != 0))
	{
		return E_INVALIDARG;
	}

	WCHAR* pathBuffers = FlApplicationDataAllocatePathBuffers(FL_APPLICATION_DATA_PROGRAM_DIRECTORY_BUFFER_COUNT + FL_APPLICATION_DATA_UTF8_CONVERSION_BUFFER_COUNT);
	if (pathBuffers == NULL)
	{
		return E_OUTOFMEMORY;
	}

	// The UTF-16 path is built in the last buffer, which holds the longest path that can be built,
	// so building it never fails because of the size of the buffer.
	WCHAR* utf16Path = pathBuffers + (FL_APPLICATION_DATA_PROGRAM_DIRECTORY_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH);
	size_t utf16PathLength = 0;
	HRESULT result = FlApplicationDataBuildProgramDirectoryPath(pathBuffers, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, utf16Path, &utf16PathLength);
	assert(result != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
	if (SUCCEEDED(result))
	{
		result = FlApplicationDataConvertPathToUtf8(utf16PathLength, utf16Path, pathBufferSize, pathBuffer, pathLength);
	}

	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

HRESULT FlGetApplicationDataDirectoryPathUtf8(_In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) char* pathBuffer, _Out_ size_t* pathLength)
{
	if (pathLength != NULL)
	{
		*pathLength = 0;
	}
	if (pathLength == NULL || (pathBuffer == NULL && pathBufferSize != 0))
	{
		return E_INVALIDARG;
	}

	WCHAR* pathBuffers = FlApplicationDataAllocatePathBuffers(FL_APPLICATION_DATA_APPLICATION_DATA_DIRECTORY_BUFFER_COUNT + FL_APPLICATION_DATA_UTF8_CONVERSION_BUFFER_COUNT);
	if (pathBuffers == NULL)
	{
		return E_OUTOFMEMORY;
	}

	// The UTF-16 path is built in the last buffer, which holds the longest path that can be built,
	// so building it never fails because of the size of the buffer.
	WCHAR* utf16Path = pathBuffers + (FL_APPLICATION_DATA_APPLICATION_DATA_DIRECTORY_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH);
	size_t utf16PathLength = 0;
	HRESULT result = FlApplicationDataBuildApplicationDataDirectoryPath(pathBuffers, pathBuffers + FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, utf16Path, &utf16PathLength);
	assert(result != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
	if (SUCCEEDED(result))
	{
		result = FlApplicationDataConvertPathToUtf8(utf16PathLength, utf16Path, pathBufferSize, pathBuffer, pathLength);
	}

	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

// ------------------------------------------------------------------------------------------------
// File loading
// ------------------------------------------------------------------------------------------------

// Number of temporary path buffers that loading a file needs: one for the normalized and
// null-terminated form of the path of the caller.
#define FL_APPLICATION_DATA_LOAD_FILE_BUFFER_COUNT 1

/*
	Largest number of bytes that one ReadFile call is asked to read, which is 16 MB. A larger file
	is read in several calls. FL_APPLICATION_DATA_MAX_WRITE_SIZE limits WriteFile calls to the same
	size for the same reasons.

	ReadFile and WriteFile take the number of bytes as a DWORD, while the size of the data is a
	size_t. When size_t is 64 bits wide, data of 4 GB or more can not be transferred with one call,
	so some limit is always needed.

	The limit is far below the largest DWORD, because very large single transfers have failed with
	ERROR_NO_SYSTEM_RESOURCES, mostly on network shares. The system describes the whole buffer of a
	transfer with one memory descriptor list (MDL). Before Windows Vista, IoAllocateMdl could
	describe only about 64 MB, and on those versions of Windows, transfers to network shares were
	reported to fail above about 32 MB. Windows 7 and later can describe almost 4 GB, but 16 MB
	stays well below every limit that has been reported.

	The limit is not small either, because every call has a fixed cost: the system call, the I/O
	request and the locking in the file system. At 16 MB that cost is negligible compared with
	moving the data, and above about 1 MB larger calls gain little. A limit anywhere between about
	1 MB and 32 MB would behave almost the same, so 16 MB is a cautious choice in that range, not a
	measured optimum. The limit costs no memory, because the data is transferred directly to or
	from the buffer of the caller.

	The limit is a constant instead of a value queried at run time, because no system function
	reports how large a ReadFile or WriteFile call may be:

		- IOCTL_STORAGE_QUERY_PROPERTY with StorageAdapterProperty reports the MaximumTransferLength
		  of the storage adapter, which is often only 64 KB or 128 KB. The storage stack already
		  splits larger requests, so the value does not limit ReadFile or WriteFile, and it says
		  nothing about files on network shares.
		- FileStorageInfo, FileAlignmentInfo and the cluster size from GetDiskFreeSpaceW describe
		  the alignment of transfers, not their largest size. Alignment only matters for unbuffered
		  I/O, and these functions use buffered I/O.
		- FileRemoteProtocolInfo reports whether a file is on a network share and which protocol
		  the share uses, but not the largest transfer that the share accepts.

	Querying would also open more handles and make more system calls, each of which could fail,
	without producing the value that matters.
*/
#define FL_APPLICATION_DATA_MAX_READ_SIZE 0x1000000

// Sector size in bytes that is used when the system reports no larger valid one.
#define FL_APPLICATION_DATA_DEFAULT_SECTOR_SIZE 0x200

FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_LOAD_FILE_BUFFER_COUNT + FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT, FlApplicationDataLoadFileBufferCountCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_MAX_READ_SIZE <= MAXDWORD, FlApplicationDataMaxReadSizeCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_IS_POWER_OF_2(FL_APPLICATION_DATA_DEFAULT_SECTOR_SIZE), FlApplicationDataDefaultSectorSizeCheck);

/*
	Opens a file on a disk for reading and writes its handle to fileHandle. filePath is the path of
	the file, which holds no null character and is not longer than
	FL_APPLICATION_DATA_MAX_PATH_LENGTH, and basePath is the current directory that a relative path
	is resolved against, or empty. pathBuffers is FL_APPLICATION_DATA_LOAD_FILE_BUFFER_COUNT
	temporary path buffer, in which the path is normalized and null-terminated for the system, and
	does not hold the base path. Writes INVALID_HANDLE_VALUE to fileHandle if the function fails.
*/
static HRESULT FlApplicationDataOpenFileForLoading(_In_ size_t filePathLength, _In_reads_(filePathLength) const WCHAR* filePath, _In_ size_t basePathLength, _In_reads_opt_(basePathLength) const WCHAR* basePath, _Pre_writable_size_(FL_APPLICATION_DATA_LOAD_FILE_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* pathBuffers, _Out_ HANDLE* fileHandle)
{
	assert(filePath != NULL && pathBuffers != NULL && fileHandle != NULL);
	assert(filePathLength != 0 && filePathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	*fileHandle = INVALID_HANDLE_VALUE;

	// The normalized path is never longer than FL_APPLICATION_DATA_MAX_PATH_LENGTH, so it always
	// fits in the buffer with its terminating null character.
	WCHAR* normalizedPath = pathBuffers;
	size_t normalizedPathLength = 0;
	HRESULT result = FlApplicationDataNormalizePath(filePathLength, filePath, basePathLength, basePath, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, normalizedPath, &normalizedPathLength);
	assert(result != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
	if (FAILED(result))
	{
		return result;
	}
	normalizedPath[normalizedPathLength] = L'\0';

	// Other processes may read the file while it is loaded but not write to it, so the size of the
	// file does not change between measuring it and reading it. If the path names a pipe instead
	// of a file, the security quality of service flags keep the server of the pipe from
	// impersonating the calling process.
	HANDLE handle = CreateFileW(normalizedPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
	if (handle == INVALID_HANDLE_VALUE)
	{
		return FlApplicationDataLastErrorToHresult();
	}

	// Only a file on a disk has a size and can be read without blocking for an unknown time. A
	// path can also name a pipe or a device such as the console.
	if (GetFileType(handle) != FILE_TYPE_DISK)
	{
		BOOL isClosed = CloseHandle(handle);
		assert(isClosed);
		(void)isClosed;
		return HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE);
	}

	*fileHandle = handle;
	return S_OK;
}

/*
	Returns the largest sector size in bytes that the system reports for an open file, or
	FL_APPLICATION_DATA_DEFAULT_SECTOR_SIZE if that is larger or the system reports no sector size.
	The returned size is always a power of 2, because reported sector sizes that are not powers of
	2 are ignored.
*/
static DWORD FlApplicationDataGetSectorSize(_In_ HANDLE fileHandle)
{
	assert(fileHandle != INVALID_HANDLE_VALUE);

	// Sizes are rounded up to the sector size by masking, which works only with a power of 2, so a
	// reported sector size that is not a power of 2, zero included, is never used. The sector size
	// is only used to round sizes up, so if it can not be queried, the default size is used.
	DWORD sectorSize = FL_APPLICATION_DATA_DEFAULT_SECTOR_SIZE;
	FILE_STORAGE_INFO fileStorageInfo;
	memset(&fileStorageInfo, 0, sizeof(FILE_STORAGE_INFO));
	if (GetFileInformationByHandleEx(fileHandle, FileStorageInfo, &fileStorageInfo, (DWORD)sizeof(FILE_STORAGE_INFO)))
	{
		if (FL_APPLICATION_DATA_IS_POWER_OF_2(fileStorageInfo.LogicalBytesPerSector) && sectorSize < fileStorageInfo.LogicalBytesPerSector)
		{
			sectorSize = fileStorageInfo.LogicalBytesPerSector;
		}
		if (FL_APPLICATION_DATA_IS_POWER_OF_2(fileStorageInfo.PhysicalBytesPerSectorForAtomicity) && sectorSize < fileStorageInfo.PhysicalBytesPerSectorForAtomicity)
		{
			sectorSize = fileStorageInfo.PhysicalBytesPerSectorForAtomicity;
		}
		if (FL_APPLICATION_DATA_IS_POWER_OF_2(fileStorageInfo.PhysicalBytesPerSectorForPerformance) && sectorSize < fileStorageInfo.PhysicalBytesPerSectorForPerformance)
		{
			sectorSize = fileStorageInfo.PhysicalBytesPerSectorForPerformance;
		}
		if (FL_APPLICATION_DATA_IS_POWER_OF_2(fileStorageInfo.FileSystemEffectivePhysicalBytesPerSectorForAtomicity) && sectorSize < fileStorageInfo.FileSystemEffectivePhysicalBytesPerSectorForAtomicity)
		{
			sectorSize = fileStorageInfo.FileSystemEffectivePhysicalBytesPerSectorForAtomicity;
		}
	}
	assert(FL_APPLICATION_DATA_IS_POWER_OF_2(sectorSize));
	return sectorSize;
}

/*
	Reads the size bytes that follow the file pointer of an open file to buffer. Returns
	HRESULT_FROM_WIN32(ERROR_HANDLE_EOF) if the file ends before size bytes have been read. The
	content of the buffer is undefined if the function fails.
	The largest size of one read is rounded up to the sector size from
	FlApplicationDataGetSectorSize.
*/
static HRESULT FlApplicationDataReadFileContent(_In_ HANDLE fileHandle, _In_ size_t size, _Out_writes_bytes_(size) uint8_t* buffer)
{
	assert(fileHandle != INVALID_HANDLE_VALUE);
	assert(buffer != NULL || size == 0);

	DWORD sectorSize = FlApplicationDataGetSectorSize(fileHandle);
	DWORD maxReadSize = (FL_APPLICATION_DATA_MAX_READ_SIZE + (sectorSize - 1)) & ~(sectorSize - 1);

	size_t readSize = 0;
	while (readSize != size)
	{
		size_t remainingSize = size - readSize;
		DWORD requestSize = (remainingSize < maxReadSize) ? (DWORD)remainingSize : (DWORD)maxReadSize;
		DWORD chunkSize = 0;
		if (!ReadFile(fileHandle, buffer + readSize, requestSize, &chunkSize, NULL))
		{
			return FlApplicationDataLastErrorToHresult();
		}

		// A successful read of nothing is the end of the file. A read never returns more than was
		// requested, but nothing may ever be counted past the end of the buffer.
		if (chunkSize == 0 || chunkSize > requestSize)
		{
			return HRESULT_FROM_WIN32(ERROR_HANDLE_EOF);
		}
		readSize += (size_t)chunkSize;
	}
	return S_OK;
}

/*
	Loads the content of an open file on a disk, whose file pointer is at the beginning of the file,
	to the buffer of the caller as FlLoadFileUtf16 documents.
*/
static HRESULT FlApplicationDataLoadOpenFile(_In_ HANDLE fileHandle, _In_ size_t bufferSize, _Out_writes_bytes_to_opt_(bufferSize, *fileSize) void* buffer, _Out_ size_t* fileSize)
{
	assert(fileHandle != INVALID_HANDLE_VALUE && fileSize != NULL);
	assert(buffer != NULL || bufferSize == 0);
	*fileSize = 0;

	LARGE_INTEGER systemFileSize;
	if (!GetFileSizeEx(fileHandle, &systemFileSize))
	{
		return FlApplicationDataLastErrorToHresult();
	}
	if (systemFileSize.QuadPart < 0 || (uint64_t)systemFileSize.QuadPart > (uint64_t)SIZE_MAX)
	{
		return HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE);
	}

	size_t contentSize = (size_t)systemFileSize.QuadPart;
	if (contentSize > bufferSize)
	{
		*fileSize = contentSize;
		return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
	}

	HRESULT result = FlApplicationDataReadFileContent(fileHandle, contentSize, (uint8_t*)buffer);
	if (FAILED(result))
	{
		return result;
	}

	*fileSize = contentSize;
	return S_OK;
}

HRESULT FlLoadFileUtf16(_In_ size_t filePathLength, _In_reads_(filePathLength) const WCHAR* filePath, _In_ size_t bufferSize, _Out_writes_bytes_to_opt_(bufferSize, *fileSize) void* buffer, _Out_ size_t* fileSize)
{
	if (fileSize != NULL)
	{
		*fileSize = 0;
	}
	if (filePath == NULL || filePathLength == 0 || fileSize == NULL || (buffer == NULL && bufferSize != 0))
	{
		return E_INVALIDARG;
	}
	if (filePathLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}

	if (FlApplicationDataPathHasNullCharacter(filePathLength, filePath))
	{
		return E_INVALIDARG;
	}

	// A relative path is resolved against the current directory, which is read into one more
	// temporary path buffer.
	WCHAR* pathBuffers = NULL;
	size_t basePathLength = 0;
	const WCHAR* basePath = NULL;
	HRESULT result = FlApplicationDataAllocatePathBuffersForPath(FL_APPLICATION_DATA_LOAD_FILE_BUFFER_COUNT, FlApplicationDataIsRelativePath(filePathLength, filePath), &pathBuffers, &basePathLength, &basePath);
	if (FAILED(result))
	{
		return result;
	}

	HANDLE fileHandle = INVALID_HANDLE_VALUE;
	result = FlApplicationDataOpenFileForLoading(filePathLength, filePath, basePathLength, basePath, pathBuffers, &fileHandle);
	FlApplicationDataFreePathBuffers(pathBuffers);
	if (FAILED(result))
	{
		return result;
	}

	result = FlApplicationDataLoadOpenFile(fileHandle, bufferSize, buffer, fileSize);

	// The file was only read, so closing it can not lose any data and can not change the result.
	BOOL isClosed = CloseHandle(fileHandle);
	assert(isClosed);
	(void)isClosed;
	return result;
}

// Number of temporary path buffers that FlLoadFileUtf8, FlSaveFileUtf8 and FlCreateDirectoryUtf8
// need: one for the UTF-16 form of the path, and two that together hold the UTF-8 form that the
// UTF-16 path is converted back to.
#define FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT 1
#define FL_APPLICATION_DATA_LOAD_FILE_ROUND_TRIP_BUFFER_COUNT 2

// Capacity in bytes of the buffers that hold the UTF-8 form that the UTF-16 path is converted back
// to.
#define FL_APPLICATION_DATA_ROUND_TRIP_BUFFER_SIZE (FL_APPLICATION_DATA_LOAD_FILE_ROUND_TRIP_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH * sizeof(WCHAR))

// Largest number of bytes that the UTF-8 form of one UTF-16 code unit takes, and with it the
// largest length in bytes of the UTF-8 form of a path.
#define FL_APPLICATION_DATA_MAX_UTF8_BYTES_PER_UTF16_CODE_UNIT 3
#define FL_APPLICATION_DATA_MAX_UTF8_PATH_LENGTH (FL_APPLICATION_DATA_MAX_PATH_LENGTH * FL_APPLICATION_DATA_MAX_UTF8_BYTES_PER_UTF16_CODE_UNIT)

FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT + FL_APPLICATION_DATA_LOAD_FILE_ROUND_TRIP_BUFFER_COUNT <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT, FlApplicationDataLoadFileUtf8BufferCountCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_ROUND_TRIP_BUFFER_SIZE >= FL_APPLICATION_DATA_MAX_UTF8_PATH_LENGTH, FlApplicationDataRoundTripBufferSizeCheck);

/*
	Converts a UTF-8 path to UTF-16 with FlConvertUtf8ToUtf16, into the temporary path buffer
	utf16Path, and writes the length of the result to utf16PathLength.
	A path that is not valid UTF-8 is rejected with HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION),
	because the conversion replaces every invalid sequence with U+FFFD and the result would name a
	different file than the bytes of the caller do. Invalid UTF-8 is found by converting the UTF-16
	path back to UTF-8 into roundTripBuffer: only valid UTF-8 comes back as the same bytes.
*/
static HRESULT FlApplicationDataConvertPathToUtf16(_In_ size_t utf8PathLength, _In_reads_(utf8PathLength) const char* utf8Path, _Out_writes_to_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, *utf16PathLength) WCHAR* utf16Path, _Out_writes_bytes_(FL_APPLICATION_DATA_ROUND_TRIP_BUFFER_SIZE) char* roundTripBuffer, _Out_ size_t* utf16PathLength)
{
	assert(utf8Path != NULL && utf16Path != NULL && roundTripBuffer != NULL && utf16PathLength != NULL);
	*utf16PathLength = 0;

	// No path of a valid length has a longer UTF-8 form, so a longer input is rejected before any
	// of it is read. This also bounds the work that an input of any size can cause.
	if (utf8PathLength > FL_APPLICATION_DATA_MAX_UTF8_PATH_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}

	// FlConvertUtf8ToUtf16 returns the length of the whole result also when it does not fit.
	size_t convertedLength = FlConvertUtf8ToUtf16(utf8PathLength, utf8Path, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, utf16Path);
	if (convertedLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}

	// The UTF-8 form of a path of a valid length always fits in the round trip buffer.
	size_t roundTripLength = FlConvertUtf16ToUtf8(convertedLength, utf16Path, FL_APPLICATION_DATA_ROUND_TRIP_BUFFER_SIZE, roundTripBuffer);
	assert(roundTripLength <= FL_APPLICATION_DATA_ROUND_TRIP_BUFFER_SIZE);
	if (roundTripLength != utf8PathLength || memcmp(roundTripBuffer, utf8Path, utf8PathLength) != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION);
	}

	*utf16PathLength = convertedLength;
	return S_OK;
}

HRESULT FlLoadFileUtf8(_In_ size_t filePathLength, _In_reads_(filePathLength) const char* filePath, _In_ size_t bufferSize, _Out_writes_bytes_to_opt_(bufferSize, *fileSize) void* buffer, _Out_ size_t* fileSize)
{
	if (fileSize != NULL)
	{
		*fileSize = 0;
	}
	if (filePath == NULL || filePathLength == 0 || fileSize == NULL || (buffer == NULL && bufferSize != 0))
	{
		return E_INVALIDARG;
	}

	WCHAR* pathBuffers = FlApplicationDataAllocatePathBuffers(FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT + FL_APPLICATION_DATA_LOAD_FILE_ROUND_TRIP_BUFFER_COUNT);
	if (pathBuffers == NULL)
	{
		return E_OUTOFMEMORY;
	}

	WCHAR* utf16Path = pathBuffers;
	char* roundTripBuffer = (char*)(pathBuffers + (FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH));
	size_t utf16PathLength = 0;
	HRESULT result = FlApplicationDataConvertPathToUtf16(filePathLength, filePath, utf16Path, roundTripBuffer, &utf16PathLength);
	if (SUCCEEDED(result))
	{
		// A null character in the UTF-8 path is one in the UTF-16 path too, and FlLoadFileUtf16
		// rejects it.
		result = FlLoadFileUtf16(utf16PathLength, utf16Path, bufferSize, buffer, fileSize);
	}

	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

// ------------------------------------------------------------------------------------------------
// File saving
// ------------------------------------------------------------------------------------------------

// Number of temporary path buffers that the rename information of a saved file takes. Its header
// and a path of the largest length with its terminating null character do not fit in one buffer.
#define FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_COUNT 2

// Capacity in bytes of the buffers that hold the rename information, and the largest size in bytes
// that the rename information can have.
#define FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_SIZE (FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH * sizeof(WCHAR))
#define FL_APPLICATION_DATA_MAX_RENAME_INFORMATION_SIZE (offsetof(FILE_RENAME_INFO, FileName) + (FL_APPLICATION_DATA_PATH_BUFFER_LENGTH * sizeof(WCHAR)))

// Number of temporary path buffers that saving a file needs, in the order in which they are laid
// out: one for the path of the temporary file before it is normalized, those of the rename
// information, which holds the normalized path of the file, and one for the normalized path of the
// temporary file.
#define FL_APPLICATION_DATA_SAVE_FILE_BUFFER_COUNT (1 + FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_COUNT + 1)

// Offsets in WCHARs of the rename information and of the normalized path of the temporary file in
// the temporary path buffers of saving a file.
#define FL_APPLICATION_DATA_SAVE_FILE_RENAME_INFORMATION_OFFSET FL_APPLICATION_DATA_PATH_BUFFER_LENGTH
#define FL_APPLICATION_DATA_SAVE_FILE_TEMPORARY_PATH_OFFSET ((1 + FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_COUNT) * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH)

// Largest number of bytes that one WriteFile call is asked to write, which is 16 MB. More data is
// written in several calls. The limit is the same as FL_APPLICATION_DATA_MAX_READ_SIZE, and the
// comment of that constant explains why the value was chosen and why it is not queried.
#define FL_APPLICATION_DATA_MAX_WRITE_SIZE 0x1000000

// Largest number of random names that are tried for the temporary file when the names are already
// in use. A random name is one of 52^8, so even one name that is in use is very unlikely.
#define FL_APPLICATION_DATA_MAX_TEMPORARY_FILE_ATTEMPT_COUNT 8

// The character that stands for every character of the random name of the temporary file while the
// path of the temporary file is normalized.
#define FL_APPLICATION_DATA_TEMPORARY_FILE_NAME_PLACEHOLDER L'T'

FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_SAVE_FILE_BUFFER_COUNT + FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT, FlApplicationDataSaveFileBufferCountCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_MAX_RENAME_INFORMATION_SIZE <= FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_SIZE, FlApplicationDataRenameInformationBufferSizeCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_MAX_RENAME_INFORMATION_SIZE <= MAXDWORD, FlApplicationDataRenameInformationSizeCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_MAX_WRITE_SIZE <= MAXDWORD, FlApplicationDataMaxWriteSizeCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_RANDOM_FILE_NAME_LENGTH < FL_APPLICATION_DATA_MAX_PATH_LENGTH, FlApplicationDataRandomFileNameLengthCheck);

/*
	Sets or removes the mark that makes the system delete a file when the last handle to it is
	closed. The handle must have been opened with DELETE access.
*/
static HRESULT FlApplicationDataSetDeleteOnClose(_In_ HANDLE fileHandle, _In_ int isDeletedOnClose)
{
	assert(fileHandle != INVALID_HANDLE_VALUE);

	// The only member of the structure is the mark. It is not named here, because the Windows
	// headers define its name, DeleteFile, as a macro for the function of that name.
	FILE_DISPOSITION_INFO dispositionInformation = { (BOOLEAN)(isDeletedOnClose ? TRUE : FALSE) };
	if (!SetFileInformationByHandle(fileHandle, FileDispositionInfo, &dispositionInformation, sizeof(dispositionInformation)))
	{
		return FlApplicationDataLastErrorToHresult();
	}
	return S_OK;
}

/*
	Closes the handle of a temporary file that is not kept and makes sure that the file is deleted.
	temporaryPath is the null-terminated path of the file. The system deletes the file when the
	handle is closed if the file is marked for deletion, so the mark is set first. If the mark can
	not be set, the file is deleted by its path after the handle has been closed.
*/
static void FlApplicationDataDiscardTemporaryFile(_In_ HANDLE fileHandle, _In_z_ const WCHAR* temporaryPath)
{
	assert(fileHandle != INVALID_HANDLE_VALUE && temporaryPath != NULL);

	// Only a file on a disk is deleted by its path. A path that the system resolved to a device
	// did not create anything that could be left behind.
	int isDiskFile = GetFileType(fileHandle) == FILE_TYPE_DISK;
	HRESULT markResult = FlApplicationDataSetDeleteOnClose(fileHandle, 1);

	BOOL isClosed = CloseHandle(fileHandle);
	assert(isClosed);
	(void)isClosed;

	if (FAILED(markResult) && isDiskFile)
	{
		// This is the last way to delete the file. If it fails too, the file is left in the
		// directory under its random name, and the caller is told why the file was not saved,
		// which is the error that matters to the caller.
		BOOL isDeleted = DeleteFileW(temporaryPath);
		(void)isDeleted;
	}
}

/*
	Creates the temporary file of a save and writes its handle to fileHandle.
	temporaryPath is the normalized and null-terminated path of the temporary file, of
	temporaryPathLength WCHARs, whose file name is FL_RANDOM_FILE_NAME_LENGTH characters that this
	function replaces with a random name from FlCreateRandomFileName. The file is created only if
	nothing has that name, and a new random name is tried if something has.
	The file is marked for deletion as soon as it exists, so that the system deletes it when the
	handle is closed, which also happens when the process ends. The caller removes the mark with
	FlApplicationDataSetDeleteOnClose when the file is complete.
	Writes INVALID_HANDLE_VALUE to fileHandle and leaves no file behind if the function fails.
*/
static HRESULT FlApplicationDataCreateTemporaryFile(_In_ size_t temporaryPathLength, _Inout_updates_z_(temporaryPathLength + 1) WCHAR* temporaryPath, _Out_ HANDLE* fileHandle)
{
	assert(temporaryPath != NULL && fileHandle != NULL);
	assert(temporaryPathLength > FL_RANDOM_FILE_NAME_LENGTH && temporaryPath[temporaryPathLength] == L'\0');
	*fileHandle = INVALID_HANDLE_VALUE;

	WCHAR* temporaryFileName = temporaryPath + (temporaryPathLength - FL_RANDOM_FILE_NAME_LENGTH);
	HANDLE handle = INVALID_HANDLE_VALUE;
	int isNameInUse = 1;
	for (size_t attemptCount = 0; isNameInUse && attemptCount < FL_APPLICATION_DATA_MAX_TEMPORARY_FILE_ATTEMPT_COUNT; attemptCount++)
	{
		// The name is always FL_RANDOM_FILE_NAME_LENGTH characters, so its length is not needed.
		(void)FlCreateRandomFileName(temporaryFileName);

		// CREATE_NEW fails if anything has the name, so an existing file is never opened or
		// truncated. The file is not shared, so nothing else can read or write it while it is
		// incomplete. If the path names a pipe instead of a file, the security quality of service
		// flags keep the server of the pipe from impersonating the calling process.
		handle = CreateFileW(temporaryPath, GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
		if (handle != INVALID_HANDLE_VALUE)
		{
			isNameInUse = 0;
		}
		else
		{
			DWORD createError = GetLastError();
			if (createError != ERROR_FILE_EXISTS && createError != ERROR_ALREADY_EXISTS)
			{
				return HRESULT_FROM_WIN32((createError != ERROR_SUCCESS) ? createError : ERROR_UNIDENTIFIED_ERROR);
			}
		}
	}
	if (isNameInUse)
	{
		return HRESULT_FROM_WIN32(ERROR_FILE_EXISTS);
	}

	// The mark is set before anything else is done with the file, so that there is as little time
	// as possible in which the end of the process would leave the file behind.
	HRESULT result = FlApplicationDataSetDeleteOnClose(handle, 1);

	// Only a file on a disk can be written without blocking for an unknown time and renamed. A
	// path can also name a device, for which the system does not create a file.
	if (SUCCEEDED(result) && GetFileType(handle) != FILE_TYPE_DISK)
	{
		result = HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE);
	}
	if (FAILED(result))
	{
		FlApplicationDataDiscardTemporaryFile(handle, temporaryPath);
		return result;
	}

	*fileHandle = handle;
	return S_OK;
}

/*
	Writes the size bytes at data to an open file at its file pointer. Returns
	HRESULT_FROM_WIN32(ERROR_WRITE_FAULT) if the system reports a successful write that wrote
	nothing. The content of the file is undefined if the function fails.
	The largest size of one write and the size of the preallocated space are rounded up to the
	sector size from FlApplicationDataGetSectorSize.
*/
static HRESULT FlApplicationDataWriteFileContent(_In_ HANDLE fileHandle, _In_ size_t size, _In_reads_bytes_opt_(size) const uint8_t* data)
{
	assert(fileHandle != INVALID_HANDLE_VALUE);
	assert(data != NULL || size == 0);

	DWORD sectorSize = FlApplicationDataGetSectorSize(fileHandle);
	DWORD maxWriteSize = (FL_APPLICATION_DATA_MAX_WRITE_SIZE + (sectorSize - 1)) & ~(sectorSize - 1);

	// The space for the data is reserved before it is written, so that the file system can allocate
	// it at once instead of extending the allocation with each write, which reduces fragmentation.
	// This changes only the allocation size, not the end of the file, so the file stays empty until
	// the data is written. The reservation is only an optimization, so its failure is ignored. If
	// the space can not be reserved, for example because the disk is full or the file system does
	// not support it, the data is written without it, and a write that runs out of space fails with
	// an error that is returned.
	FILE_ALLOCATION_INFO fileAllocationInfo;
	memset(&fileAllocationInfo, 0, sizeof(FILE_ALLOCATION_INFO));
	fileAllocationInfo.AllocationSize.QuadPart = ((LONGLONG)size + ((LONGLONG)sectorSize - 1)) & ~((LONGLONG)sectorSize - 1);
	(void)SetFileInformationByHandle(fileHandle, FileAllocationInfo, &fileAllocationInfo, (DWORD)sizeof(FILE_ALLOCATION_INFO));

	size_t writtenSize = 0;
	while (writtenSize != size)
	{
		size_t remainingSize = size - writtenSize;
		DWORD requestSize = (remainingSize < maxWriteSize) ? (DWORD)remainingSize : (DWORD)maxWriteSize;
		DWORD chunkSize = 0;
		if (!WriteFile(fileHandle, data + writtenSize, requestSize, &chunkSize, NULL))
		{
			return FlApplicationDataLastErrorToHresult();
		}

		// A successful write of nothing would repeat forever. A write never writes more than was
		// requested, but nothing may ever be counted past the end of the data.
		if (chunkSize == 0 || chunkSize > requestSize)
		{
			return HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
		}
		writtenSize += (size_t)chunkSize;
	}
	return S_OK;
}

/*
	Renames an open file or directory, whose handle must have been opened with DELETE access, to the
	path in renameInformation. If replaceIfExists is not 0, a file that has that path is replaced.
	Otherwise the rename fails if anything has that path, typically with
	HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS).
	The FileName of renameInformation holds the normalized and null-terminated path of
	filePathLength WCHARs. This function fills in the other members.
*/
static HRESULT FlApplicationDataRenameOpenFile(_In_ HANDLE fileHandle, _Inout_ FILE_RENAME_INFO* renameInformation, _In_ size_t filePathLength, _In_ int replaceIfExists)
{
	assert(fileHandle != INVALID_HANDLE_VALUE && renameInformation != NULL);
	assert(filePathLength != 0 && filePathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);

	// The path is fully qualified, so there is no root directory that it would be relative to.
	memset(renameInformation, 0, offsetof(FILE_RENAME_INFO, FileName));
	renameInformation->ReplaceIfExists = (BOOLEAN)(replaceIfExists ? TRUE : FALSE);
	renameInformation->RootDirectory = NULL;
	renameInformation->FileNameLength = (DWORD)(filePathLength * sizeof(WCHAR));

	// The size includes the terminating null character of the path. It is never smaller than the
	// structure, because the path is not empty.
	size_t renameInformationSize = offsetof(FILE_RENAME_INFO, FileName) + ((filePathLength + 1) * sizeof(WCHAR));
	assert(renameInformationSize >= sizeof(FILE_RENAME_INFO) && renameInformationSize <= FL_APPLICATION_DATA_MAX_RENAME_INFORMATION_SIZE);
	if (!SetFileInformationByHandle(fileHandle, FileRenameInfo, renameInformation, (DWORD)renameInformationSize))
	{
		return FlApplicationDataLastErrorToHresult();
	}
	return S_OK;
}

/*
	Saves data to a file as FlSaveFileUtf16 documents. filePath is the path of the file, which
	holds no null character and is not longer than FL_APPLICATION_DATA_MAX_PATH_LENGTH, and
	basePath is the current directory that a relative path is resolved against, or empty.
	pathBuffers is FL_APPLICATION_DATA_SAVE_FILE_BUFFER_COUNT temporary path buffers, which are page
	aligned and do not hold the base path.
*/
static HRESULT FlApplicationDataSaveFileWithPathBuffers(_In_ size_t filePathLength, _In_reads_(filePathLength) const WCHAR* filePath, _In_ size_t basePathLength, _In_reads_opt_(basePathLength) const WCHAR* basePath, _In_ size_t fileDataSize, _In_reads_bytes_opt_(fileDataSize) const void* fileData, _Pre_writable_size_(FL_APPLICATION_DATA_SAVE_FILE_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* pathBuffers)
{
	assert(filePath != NULL && pathBuffers != NULL);
	assert(filePathLength != 0 && filePathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	assert(fileData != NULL || fileDataSize == 0);

	// The rename information begins at the beginning of a temporary path buffer, which is aligned
	// for any type. The normalized path of the file is written directly to its FileName, which is
	// the first WCHAR of a path that continues after the end of the declared structure.
	WCHAR* path = pathBuffers;
	FILE_RENAME_INFO* renameInformation = (FILE_RENAME_INFO*)(void*)(pathBuffers + FL_APPLICATION_DATA_SAVE_FILE_RENAME_INFORMATION_OFFSET);
	WCHAR* normalizedPath = (WCHAR*)(void*)((uint8_t*)renameInformation + offsetof(FILE_RENAME_INFO, FileName));
	WCHAR* temporaryPath = pathBuffers + FL_APPLICATION_DATA_SAVE_FILE_TEMPORARY_PATH_OFFSET;

	// The normalized path is never longer than FL_APPLICATION_DATA_MAX_PATH_LENGTH, so it always
	// fits in the buffer with its terminating null character.
	size_t normalizedPathLength = 0;
	HRESULT result = FlApplicationDataNormalizePath(filePathLength, filePath, basePathLength, basePath, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, normalizedPath, &normalizedPathLength);
	assert(result != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
	if (FAILED(result))
	{
		return result;
	}
	normalizedPath[normalizedPathLength] = L'\0';

	// The directory of the file is taken from the normalized path, in which "." and ".." components
	// have been resolved. The root directory of a volume is a path that has no file name.
	size_t fileNameOffset = FlApplicationDataFileNameOffset(normalizedPathLength, normalizedPath);
	if (fileNameOffset == 0 || fileNameOffset == normalizedPathLength)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
	}

	// The path of the temporary file is the directory of the file followed by a name of the length
	// of a random file name. The random name itself is written when the file is created.
	if (FL_RANDOM_FILE_NAME_LENGTH > FL_APPLICATION_DATA_MAX_PATH_LENGTH - fileNameOffset)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}
	size_t unnormalizedTemporaryPathLength = fileNameOffset + FL_RANDOM_FILE_NAME_LENGTH;
	memcpy(path, normalizedPath, fileNameOffset * sizeof(WCHAR));
	for (size_t i = fileNameOffset; i < unnormalizedTemporaryPathLength; i++)
	{
		path[i] = FL_APPLICATION_DATA_TEMPORARY_FILE_NAME_PLACEHOLDER;
	}
	path[unnormalizedTemporaryPathLength] = L'\0';

	// The path of the temporary file is normalized too, because its length differs from that of
	// the path of the file, so it can need the "\\?\" prefix when the path of the file does not.
	// It is built on the normalized path of the file, which is fully qualified, so it has no base
	// path.
	size_t temporaryPathLength = 0;
	result = FlApplicationDataNormalizePath(unnormalizedTemporaryPathLength, path, 0, NULL, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, temporaryPath, &temporaryPathLength);
	assert(result != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
	if (FAILED(result))
	{
		return result;
	}
	temporaryPath[temporaryPathLength] = L'\0';

	// Normalizing the path does not change its last component, which is a plain name.
	assert(temporaryPathLength > FL_RANDOM_FILE_NAME_LENGTH);
	assert(temporaryPath[temporaryPathLength - FL_RANDOM_FILE_NAME_LENGTH - 1] == FL_APPLICATION_DATA_PATH_SEPARATOR);
	assert(temporaryPath[temporaryPathLength - FL_RANDOM_FILE_NAME_LENGTH] == FL_APPLICATION_DATA_TEMPORARY_FILE_NAME_PLACEHOLDER && temporaryPath[temporaryPathLength - 1] == FL_APPLICATION_DATA_TEMPORARY_FILE_NAME_PLACEHOLDER);

	HANDLE fileHandle = INVALID_HANDLE_VALUE;
	result = FlApplicationDataCreateTemporaryFile(temporaryPathLength, temporaryPath, &fileHandle);
	if (FAILED(result))
	{
		return result;
	}

	// The data is flushed to the disk before the file gets its name, so the name never refers to
	// a file whose content is still on its way to the disk.
	result = FlApplicationDataWriteFileContent(fileHandle, fileDataSize, (const uint8_t*)fileData);
	if (SUCCEEDED(result) && !FlushFileBuffers(fileHandle))
	{
		result = FlApplicationDataLastErrorToHresult();
	}

	// The file is complete, so it is no longer deleted when the handle is closed, and it replaces
	// the file of the caller.
	if (SUCCEEDED(result))
	{
		result = FlApplicationDataSetDeleteOnClose(fileHandle, 0);
	}
	if (SUCCEEDED(result))
	{
		result = FlApplicationDataRenameOpenFile(fileHandle, renameInformation, normalizedPathLength, 1);
	}
	if (FAILED(result))
	{
		FlApplicationDataDiscardTemporaryFile(fileHandle, temporaryPath);
		return result;
	}

	// The data has been flushed and the file has its name, so closing the handle can not lose any
	// data and can not change the result.
	BOOL isClosed = CloseHandle(fileHandle);
	assert(isClosed);
	(void)isClosed;
	return S_OK;
}

HRESULT FlSaveFileUtf16(_In_ size_t filePathLength, _In_reads_(filePathLength) const WCHAR* filePath, _In_ size_t fileDataSize, _In_reads_bytes_opt_(fileDataSize) const void* fileData)
{
	if (filePath == NULL || filePathLength == 0 || (fileData == NULL && fileDataSize != 0))
	{
		return E_INVALIDARG;
	}
	if (filePathLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}
	if (FlApplicationDataPathHasNullCharacter(filePathLength, filePath))
	{
		return E_INVALIDARG;
	}

	// A relative path is resolved against the current directory, which is read into one more
	// temporary path buffer.
	WCHAR* pathBuffers = NULL;
	size_t basePathLength = 0;
	const WCHAR* basePath = NULL;
	HRESULT result = FlApplicationDataAllocatePathBuffersForPath(FL_APPLICATION_DATA_SAVE_FILE_BUFFER_COUNT, FlApplicationDataIsRelativePath(filePathLength, filePath), &pathBuffers, &basePathLength, &basePath);
	if (FAILED(result))
	{
		return result;
	}

	result = FlApplicationDataSaveFileWithPathBuffers(filePathLength, filePath, basePathLength, basePath, fileDataSize, fileData, pathBuffers);
	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

HRESULT FlSaveFileUtf8(_In_ size_t filePathLength, _In_reads_(filePathLength) const char* filePath, _In_ size_t fileDataSize, _In_reads_bytes_opt_(fileDataSize) const void* fileData)
{
	if (filePath == NULL || filePathLength == 0 || (fileData == NULL && fileDataSize != 0))
	{
		return E_INVALIDARG;
	}

	// The path is converted in the same temporary path buffers as the path of FlLoadFileUtf8: one
	// for the UTF-16 form of the path, and two that together hold the UTF-8 form that the UTF-16
	// path is converted back to.
	WCHAR* pathBuffers = FlApplicationDataAllocatePathBuffers(FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT + FL_APPLICATION_DATA_LOAD_FILE_ROUND_TRIP_BUFFER_COUNT);
	if (pathBuffers == NULL)
	{
		return E_OUTOFMEMORY;
	}

	WCHAR* utf16Path = pathBuffers;
	char* roundTripBuffer = (char*)(pathBuffers + (FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH));
	size_t utf16PathLength = 0;
	HRESULT result = FlApplicationDataConvertPathToUtf16(filePathLength, filePath, utf16Path, roundTripBuffer, &utf16PathLength);
	if (SUCCEEDED(result))
	{
		// A null character in the UTF-8 path is one in the UTF-16 path too, and FlSaveFileUtf16
		// rejects it.
		result = FlSaveFileUtf16(utf16PathLength, utf16Path, fileDataSize, fileData);
	}

	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

// ------------------------------------------------------------------------------------------------
// Directory creation
// ------------------------------------------------------------------------------------------------

// Number of temporary path buffers that creating a directory needs, in the order in which they are
// laid out: one for the root directory of the volume of the path, those of the rename information,
// which holds the normalized path of the directory, and one for the path in which the first
// missing directory has its random name.
#define FL_APPLICATION_DATA_CREATE_DIRECTORY_BUFFER_COUNT (1 + FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_COUNT + 1)

// Offsets in WCHARs of the rename information and of the path with the random name in the
// temporary path buffers of creating a directory.
#define FL_APPLICATION_DATA_CREATE_DIRECTORY_RENAME_INFORMATION_OFFSET FL_APPLICATION_DATA_PATH_BUFFER_LENGTH
#define FL_APPLICATION_DATA_CREATE_DIRECTORY_WORKING_PATH_OFFSET ((1 + FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_COUNT) * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH)

// Largest number of times that the directories are created again because another process created
// a directory of the same path at the same time. Each new attempt continues from the directories
// that then exist, so a few attempts are enough unless other processes keep competing for the path.
#define FL_APPLICATION_DATA_MAX_CREATE_DIRECTORY_ATTEMPT_COUNT 4

// The extended-length prefix of a UNC path, and the prefix of a UNC path that it replaces. The
// extended-length prefix of any other path, FL_APPLICATION_DATA_EXTENDED_PREFIX, is defined with
// the constants of the paths.
static const WCHAR FL_APPLICATION_DATA_EXTENDED_UNC_PREFIX[] = L"\\\\?\\UNC\\";
static const WCHAR FL_APPLICATION_DATA_UNC_PREFIX[] = L"\\\\";

// The name of the UNC part of the extended-length prefix of a UNC path, and its offset.
static const WCHAR FL_APPLICATION_DATA_UNC_NAME[] = L"UNC";
#define FL_APPLICATION_DATA_UNC_NAME_OFFSET FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_EXTENDED_PREFIX)

// The prefix of a path in the Win32 device namespace.
static const WCHAR FL_APPLICATION_DATA_DEVICE_PREFIX[] = L"\\\\.\\";

FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_CREATE_DIRECTORY_BUFFER_COUNT + FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT, FlApplicationDataCreateDirectoryBufferCountCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_MAX_CREATE_DIRECTORY_ATTEMPT_COUNT != 0, FlApplicationDataCreateDirectoryAttemptCountCheck);

// Returns a non-zero value when the length WCHARs at path begin with the length WCHARs of prefix.
static int FlApplicationDataHasPrefix(_In_ size_t length, _In_reads_(length) const WCHAR* path, _In_ size_t prefixLength, _In_reads_(prefixLength) const WCHAR* prefix)
{
	assert(path != NULL && prefix != NULL);
	return length >= prefixLength && memcmp(path, prefix, prefixLength * sizeof(WCHAR)) == 0;
}

/*
	Gives a normalized fully qualified path in a temporary path buffer the extended-length prefix
	"\\?\", which keeps the system from limiting the length of the path. A drive path "C:\..."
	becomes "\\?\C:\..." and a UNC path "\\server\share\..." becomes "\\?\UNC\server\share\...". A
	path that has the prefix keeps it, written as "\\?\" also when it is the NT form "\??\", and with
	"UNC" in upper case, so that equal paths have equal prefixes.
	Returns HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) for a path in the device namespace "\\.\", which
	does not name a directory, and HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the path with
	the prefix would be longer than FL_APPLICATION_DATA_MAX_PATH_LENGTH. The path is unchanged if
	the function fails.
*/
static HRESULT FlApplicationDataAddExtendedPrefix(_Inout_updates_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* path, _Inout_ size_t* pathLength)
{
	assert(path != NULL && pathLength != NULL);
	assert(*pathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);

	size_t length = *pathLength;
	size_t extendedPrefixLength = FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_EXTENDED_PREFIX);
	size_t extendedUncPrefixLength = FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_EXTENDED_UNC_PREFIX);
	size_t uncPrefixLength = FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_UNC_PREFIX);
	size_t uncNameLength = FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_UNC_NAME);

	// "\??\" differs from "\\?\" only by its second character.
	int isNtPrefix = length >= extendedPrefixLength && path[0] == FL_APPLICATION_DATA_PATH_SEPARATOR && path[1] == FL_APPLICATION_DATA_NT_PREFIX_CHARACTER && path[2] == FL_APPLICATION_DATA_NT_PREFIX_CHARACTER && path[3] == FL_APPLICATION_DATA_PATH_SEPARATOR;
	if (isNtPrefix || FlApplicationDataHasPrefix(length, path, extendedPrefixLength, FL_APPLICATION_DATA_EXTENDED_PREFIX))
	{
		memcpy(path, FL_APPLICATION_DATA_EXTENDED_PREFIX, extendedPrefixLength * sizeof(WCHAR));
		if (length >= extendedUncPrefixLength && path[extendedUncPrefixLength - 1] == FL_APPLICATION_DATA_PATH_SEPARATOR)
		{
			int isUnc = 1;
			for (size_t i = 0; i < uncNameLength; i++)
			{
				if (FlVersionResourceToLowerCaseAscii(path[FL_APPLICATION_DATA_UNC_NAME_OFFSET + i]) != FlVersionResourceToLowerCaseAscii(FL_APPLICATION_DATA_UNC_NAME[i]))
				{
					isUnc = 0;
				}
			}
			if (isUnc)
			{
				memcpy(path + FL_APPLICATION_DATA_UNC_NAME_OFFSET, FL_APPLICATION_DATA_UNC_NAME, uncNameLength * sizeof(WCHAR));
			}
		}
		return S_OK;
	}

	if (FlApplicationDataHasPrefix(length, path, FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_DEVICE_PREFIX), FL_APPLICATION_DATA_DEVICE_PREFIX))
	{
		return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
	}

	if (FlApplicationDataHasPrefix(length, path, uncPrefixLength, FL_APPLICATION_DATA_UNC_PREFIX))
	{
		size_t addedLength = extendedUncPrefixLength - uncPrefixLength;
		if (addedLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH - length)
		{
			return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
		}
		memmove(path + extendedUncPrefixLength, path + uncPrefixLength, (length - uncPrefixLength) * sizeof(WCHAR));
		memcpy(path, FL_APPLICATION_DATA_EXTENDED_UNC_PREFIX, extendedUncPrefixLength * sizeof(WCHAR));
		*pathLength = length + addedLength;
		return S_OK;
	}

	if (extendedPrefixLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH - length)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}
	memmove(path + extendedPrefixLength, path, length * sizeof(WCHAR));
	memcpy(path, FL_APPLICATION_DATA_EXTENDED_PREFIX, extendedPrefixLength * sizeof(WCHAR));
	*pathLength = length + extendedPrefixLength;
	return S_OK;
}

/*
	Writes the length of the root directory of the volume of a path that
	FlApplicationDataAddExtendedPrefix has given its prefix, such as "\\?\C:\" or
	"\\?\UNC\server\share\", to rootLength. The root directory ends with a path separator, and the
	path begins with it. rootBuffer is a temporary path buffer, which the function overwrites.
*/
static HRESULT FlApplicationDataGetVolumeRootLength(_In_ size_t pathLength, _In_reads_(pathLength) const WCHAR* path, _Out_writes_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* rootBuffer, _Out_ size_t* rootLength)
{
	assert(path != NULL && rootBuffer != NULL && rootLength != NULL);
	assert(pathLength != 0 && pathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	*rootLength = 0;

	// FlWin32GetVolumeDirectoryPath removes the prefix from a short root directory, so the prefix is
	// added in the same way as to the path before the two are compared.
	size_t length = FlWin32GetVolumeDirectoryPath(pathLength, path, 0, NULL, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, rootBuffer);
	if (length == 0 || length > pathLength)
	{
		return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
	}
	HRESULT result = FlApplicationDataAddExtendedPrefix(rootBuffer, &length);
	if (FAILED(result) || length > pathLength || memcmp(rootBuffer, path, length * sizeof(WCHAR)) != 0 || path[length - 1] != FL_APPLICATION_DATA_PATH_SEPARATOR)
	{
		return HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME);
	}

	*rootLength = length;
	return S_OK;
}

/*
	Finds the longest part of a path with the extended-length prefix that exists, by asking the
	system for the attributes of the path and then of each parent directory, up to the root
	directory of the volume, which is the first rootLength WCHARs of the path. The path must be
	null-terminated and writable, because each parent directory is null-terminated while it is
	examined. The path is unchanged when the function returns.
	Writes the length of the longest existing part to existingLength and returns S_OK if that part
	is a directory and is not the whole path. Otherwise returns
	HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) if the whole path is a directory,
	HRESULT_FROM_WIN32(ERROR_FILE_EXISTS) if the whole path is something else,
	HRESULT_FROM_WIN32(ERROR_DIRECTORY) if a parent directory of the path is not a directory, and
	the error of the system if it can not tell whether a part exists or the root directory does not
	exist.
*/
static HRESULT FlApplicationDataFindExistingDirectory(_Inout_updates_z_(pathLength + 1) WCHAR* path, _In_ size_t pathLength, _In_ size_t rootLength, _Out_ size_t* existingLength)
{
	assert(path != NULL && existingLength != NULL);
	assert(rootLength != 0 && rootLength <= pathLength && path[rootLength - 1] == FL_APPLICATION_DATA_PATH_SEPARATOR && path[pathLength] == L'\0');
	*existingLength = 0;

	size_t length = pathLength;
	DWORD attributes = INVALID_FILE_ATTRIBUTES;
	while (attributes == INVALID_FILE_ATTRIBUTES)
	{
		WCHAR endCharacter = path[length];
		path[length] = L'\0';
		attributes = GetFileAttributesW(path);
		DWORD attributesError = (attributes == INVALID_FILE_ATTRIBUTES) ? GetLastError() : ERROR_SUCCESS;
		path[length] = endCharacter;

		if (attributes == INVALID_FILE_ATTRIBUTES)
		{
			// Only a part that does not exist moves the search to the parent directory. The root
			// directory has no parent, so a volume that does not exist ends the search.
			if ((attributesError != ERROR_FILE_NOT_FOUND && attributesError != ERROR_PATH_NOT_FOUND) || length == rootLength)
			{
				return HRESULT_FROM_WIN32((attributesError != ERROR_SUCCESS) ? attributesError : ERROR_UNIDENTIFIED_ERROR);
			}

			// The path separator is not part of a parent directory, except of the root directory,
			// which is named by its path separator: "\\?\C:" would name the volume instead.
			size_t nameOffset = FlApplicationDataFileNameOffset(length, path);
			length = (nameOffset > rootLength) ? (nameOffset - 1) : rootLength;
		}
	}

	if (length == pathLength)
	{
		return ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) ? HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) : HRESULT_FROM_WIN32(ERROR_FILE_EXISTS);
	}
	if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
	{
		return HRESULT_FROM_WIN32(ERROR_DIRECTORY);
	}

	*existingLength = length;
	return S_OK;
}

// Returns a non-zero value when every directory name of a relative path "name\name\..." can be used
// as the name of a new directory, as FlApplicationDataIsValidDirectoryName defines it.
static int FlApplicationDataAreDirectoryNamesValid(_In_ size_t pathLength, _In_reads_(pathLength) const WCHAR* path)
{
	assert(path != NULL && pathLength != 0);

	for (size_t offset = 0; offset < pathLength;)
	{
		size_t nameLength = 0;
		while (offset + nameLength != pathLength && path[offset + nameLength] != FL_APPLICATION_DATA_PATH_SEPARATOR)
		{
			nameLength++;
		}
		if (!FlApplicationDataIsValidDirectoryName(nameLength, path + offset))
		{
			return 0;
		}
		offset += nameLength + 1;
	}
	return 1;
}

/*
	Creates the directory whose path is the first directoryPathLength WCHARs of path, the last
	FL_RANDOM_FILE_NAME_LENGTH of which this function replaces with a random name from
	FlCreateRandomFileName, and opens it. A new random name is tried if something has the name.
	The directory is opened with DELETE access and without delete sharing, so that no other process
	can rename or delete it while it is open, and the handle is written to directoryHandle.
	Returns HRESULT_FROM_WIN32(ERROR_CANNOT_MAKE) if every random name that was tried was in use.
	Writes INVALID_HANDLE_VALUE to directoryHandle and leaves no directory behind if the function
	fails. The character at path[directoryPathLength] is unchanged when the function returns.
*/
static HRESULT FlApplicationDataCreateRandomDirectory(_Inout_updates_(directoryPathLength + 1) WCHAR* path, _In_ size_t directoryPathLength, _Out_ HANDLE* directoryHandle)
{
	assert(path != NULL && directoryHandle != NULL);
	assert(directoryPathLength > FL_RANDOM_FILE_NAME_LENGTH && path[directoryPathLength - FL_RANDOM_FILE_NAME_LENGTH - 1] == FL_APPLICATION_DATA_PATH_SEPARATOR);
	*directoryHandle = INVALID_HANDLE_VALUE;

	WCHAR endCharacter = path[directoryPathLength];
	path[directoryPathLength] = L'\0';

	HRESULT result = S_OK;
	int isNameInUse = 1;
	for (size_t attemptCount = 0; SUCCEEDED(result) && isNameInUse && attemptCount < FL_APPLICATION_DATA_MAX_TEMPORARY_FILE_ATTEMPT_COUNT; attemptCount++)
	{
		// The name is always FL_RANDOM_FILE_NAME_LENGTH characters, so its length is not needed.
		(void)FlCreateRandomFileName(path + (directoryPathLength - FL_RANDOM_FILE_NAME_LENGTH));
		if (CreateDirectoryW(path, NULL))
		{
			isNameInUse = 0;
		}
		else
		{
			DWORD createError = GetLastError();
			if (createError != ERROR_ALREADY_EXISTS && createError != ERROR_FILE_EXISTS)
			{
				result = HRESULT_FROM_WIN32((createError != ERROR_SUCCESS) ? createError : ERROR_UNIDENTIFIED_ERROR);
			}
		}
	}
	if (SUCCEEDED(result) && isNameInUse)
	{
		result = HRESULT_FROM_WIN32(ERROR_CANNOT_MAKE);
	}

	if (SUCCEEDED(result))
	{
		// FILE_FLAG_BACKUP_SEMANTICS is needed to open a directory. FILE_FLAG_OPEN_REPARSE_POINT
		// opens the directory itself, also if something replaced it with a link in the meantime.
		HANDLE handle = CreateFileW(path, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
		if (handle == INVALID_HANDLE_VALUE)
		{
			result = FlApplicationDataLastErrorToHresult();
			(void)RemoveDirectoryW(path);
		}
		else
		{
			*directoryHandle = handle;
		}
	}

	path[directoryPathLength] = endCharacter;
	return result;
}

/*
	Removes the directories that were created inside the directory with the random name, whose path
	is the first randomDirectoryLength WCHARs of path: the directory whose path is the first
	createdLength WCHARs of path and each of its parent directories that is inside the directory
	with the random name, from the deepest up. Removing is attempted for every directory, also when
	one can not be removed. The path is unchanged when the function returns.
*/
static void FlApplicationDataRemoveCreatedDirectories(_Inout_updates_(createdLength + 1) WCHAR* path, _In_ size_t randomDirectoryLength, _In_ size_t createdLength)
{
	assert(path != NULL && randomDirectoryLength <= createdLength);

	size_t length = createdLength;
	while (length > randomDirectoryLength)
	{
		WCHAR endCharacter = path[length];
		path[length] = L'\0';
		(void)RemoveDirectoryW(path);
		path[length] = endCharacter;

		// The path separator before the name of the directory ends its parent directory.
		size_t nameOffset = FlApplicationDataFileNameOffset(length, path);
		assert(nameOffset > randomDirectoryLength);
		length = nameOffset - 1;
	}
}

/*
	Closes the handle of the directory with the random name, which is not kept, and makes sure that
	the directory is deleted. The directory must be empty. The system deletes it when the handle is
	closed if it is marked for deletion, so the mark is set first. If the mark can not be set, the
	directory is removed by its path, which is the first directoryPathLength WCHARs of path, after
	the handle has been closed. The path is unchanged when the function returns.
*/
static void FlApplicationDataDiscardRandomDirectory(_In_ HANDLE directoryHandle, _Inout_updates_(directoryPathLength + 1) WCHAR* path, _In_ size_t directoryPathLength)
{
	assert(directoryHandle != INVALID_HANDLE_VALUE && path != NULL);

	HRESULT markResult = FlApplicationDataSetDeleteOnClose(directoryHandle, 1);

	BOOL isClosed = CloseHandle(directoryHandle);
	assert(isClosed);
	(void)isClosed;

	if (FAILED(markResult))
	{
		// This is the last way to remove the directory. If it fails too, the directory is left in
		// its parent directory under its random name, and the caller is told why the directory was
		// not created, which is the error that matters to the caller.
		WCHAR endCharacter = path[directoryPathLength];
		path[directoryPathLength] = L'\0';
		(void)RemoveDirectoryW(path);
		path[directoryPathLength] = endCharacter;
	}
}

/*
	Makes one attempt to create the directories of a path as FlCreateDirectoryUtf16 documents.
	path is the FileName of renameInformation: the normalized and null-terminated path of
	pathLength WCHARs with the extended-length prefix, whose first rootLength WCHARs are the root
	directory of its volume. workingPath is a temporary path buffer.
	Writes a non-zero value to isRaceLost if the attempt failed only because another process
	created the first missing directory at the same time, in which case the caller makes a new
	attempt, which continues from the directories that then exist. The path is unchanged when the
	function returns.
*/
static HRESULT FlApplicationDataCreateDirectoryAttempt(_Inout_updates_z_(pathLength + 1) WCHAR* path, _In_ size_t pathLength, _In_ size_t rootLength, _Inout_ FILE_RENAME_INFO* renameInformation, _Out_writes_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* workingPath, _Out_ int* isRaceLost)
{
	assert(path != NULL && renameInformation != NULL && workingPath != NULL && isRaceLost != NULL);
	assert(pathLength != 0 && pathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	*isRaceLost = 0;

	// Nothing is created before the existing part of the path has been found and every name of the
	// missing part has been validated.
	size_t existingLength = 0;
	HRESULT result = FlApplicationDataFindExistingDirectory(path, pathLength, rootLength, &existingLength);
	if (FAILED(result))
	{
		return result;
	}

	// The first missing directory follows the existing directory and the path separator after it,
	// which the root directory already ends with.
	size_t firstNameOffset = (existingLength == rootLength) ? rootLength : (existingLength + 1);
	size_t firstNameEnd = firstNameOffset;
	while (firstNameEnd != pathLength && path[firstNameEnd] != FL_APPLICATION_DATA_PATH_SEPARATOR)
	{
		firstNameEnd++;
	}

	// The extended-length prefix keeps the system from removing periods and spaces from the end of
	// a name, so a name that Windows would change is rejected instead of being created as it is.
	if (!FlApplicationDataAreDirectoryNamesValid(pathLength - firstNameOffset, path + firstNameOffset))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
	}

	// The working path is the path with the random name in place of the first missing directory.
	size_t firstNameLength = firstNameEnd - firstNameOffset;
	if (FL_RANDOM_FILE_NAME_LENGTH > firstNameLength && FL_RANDOM_FILE_NAME_LENGTH - firstNameLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH - pathLength)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}
	size_t randomDirectoryLength = firstNameOffset + FL_RANDOM_FILE_NAME_LENGTH;
	size_t workingPathLength = (pathLength - firstNameLength) + FL_RANDOM_FILE_NAME_LENGTH;
	memcpy(workingPath, path, firstNameOffset * sizeof(WCHAR));
	memcpy(workingPath + randomDirectoryLength, path + firstNameEnd, (pathLength - firstNameEnd) * sizeof(WCHAR));
	workingPath[workingPathLength] = L'\0';

	HANDLE directoryHandle = INVALID_HANDLE_VALUE;
	result = FlApplicationDataCreateRandomDirectory(workingPath, randomDirectoryLength, &directoryHandle);
	if (FAILED(result))
	{
		return result;
	}

	// The other missing directories are created inside the directory with the random name, from
	// the top down.
	size_t createdLength = randomDirectoryLength;
	while (SUCCEEDED(result) && createdLength != workingPathLength)
	{
		size_t nextLength = createdLength + 1;
		while (nextLength != workingPathLength && workingPath[nextLength] != FL_APPLICATION_DATA_PATH_SEPARATOR)
		{
			nextLength++;
		}

		WCHAR endCharacter = workingPath[nextLength];
		workingPath[nextLength] = L'\0';
		if (CreateDirectoryW(workingPath, NULL))
		{
			createdLength = nextLength;
		}
		else
		{
			result = FlApplicationDataLastErrorToHresult();
		}
		workingPath[nextLength] = endCharacter;
	}

	// When every directory exists, the directory with the random name gets the name of the first
	// missing directory, which makes all of the new directories appear at once. Nothing is
	// replaced, so the rename fails if another process created that directory in the meantime.
	if (SUCCEEDED(result))
	{
		WCHAR endCharacter = path[firstNameEnd];
		path[firstNameEnd] = L'\0';
		result = FlApplicationDataRenameOpenFile(directoryHandle, renameInformation, firstNameEnd, 0);
		path[firstNameEnd] = endCharacter;
		if (result == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) || result == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS))
		{
			*isRaceLost = 1;
		}
	}

	if (FAILED(result))
	{
		FlApplicationDataRemoveCreatedDirectories(workingPath, randomDirectoryLength, createdLength);
		FlApplicationDataDiscardRandomDirectory(directoryHandle, workingPath, randomDirectoryLength);
		return result;
	}

	BOOL isClosed = CloseHandle(directoryHandle);
	assert(isClosed);
	(void)isClosed;
	return S_OK;
}

/*
	Creates a directory and its missing parent directories as FlCreateDirectoryUtf16 documents.
	directoryPath is the path of the directory, which holds no null character and is not longer than
	FL_APPLICATION_DATA_MAX_PATH_LENGTH, and basePath is the current directory that a relative path
	is resolved against, or empty. pathBuffers is FL_APPLICATION_DATA_CREATE_DIRECTORY_BUFFER_COUNT
	temporary path buffers, which are page aligned and do not hold the base path.
*/
static HRESULT FlApplicationDataCreateDirectoryWithPathBuffers(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath, _In_ size_t basePathLength, _In_reads_opt_(basePathLength) const WCHAR* basePath, _Pre_writable_size_(FL_APPLICATION_DATA_CREATE_DIRECTORY_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* pathBuffers)
{
	assert(directoryPath != NULL && pathBuffers != NULL);
	assert(directoryPathLength != 0 && directoryPathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);

	// The rename information begins at the beginning of a temporary path buffer, which is aligned
	// for any type. The normalized path of the directory is written directly to its FileName, which
	// is the first WCHAR of a path that continues after the end of the declared structure.
	WCHAR* volumeRootBuffer = pathBuffers;
	FILE_RENAME_INFO* renameInformation = (FILE_RENAME_INFO*)(void*)(pathBuffers + FL_APPLICATION_DATA_CREATE_DIRECTORY_RENAME_INFORMATION_OFFSET);
	WCHAR* path = (WCHAR*)(void*)((uint8_t*)renameInformation + offsetof(FILE_RENAME_INFO, FileName));
	WCHAR* workingPath = pathBuffers + FL_APPLICATION_DATA_CREATE_DIRECTORY_WORKING_PATH_OFFSET;

	size_t pathLength = 0;
	HRESULT result = FlApplicationDataNormalizePath(directoryPathLength, directoryPath, basePathLength, basePath, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, path, &pathLength);
	assert(result != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
	if (FAILED(result))
	{
		return result;
	}

	// Every path that is given to the system has the extended-length prefix, because without it
	// CreateDirectoryW fails with ERROR_FILENAME_EXCED_RANGE for a path of MAX_PATH - 12 characters
	// or more, so that an 8.3 file name still fits after it, and the normalization adds the prefix
	// only above MAX_PATH - 1 characters.
	result = FlApplicationDataAddExtendedPrefix(path, &pathLength);
	if (FAILED(result))
	{
		return result;
	}
	path[pathLength] = L'\0';

	size_t rootLength = 0;
	result = FlApplicationDataGetVolumeRootLength(pathLength, path, volumeRootBuffer, &rootLength);
	if (FAILED(result))
	{
		return result;
	}

	int isRaceLost = 1;
	for (size_t attemptCount = 0; isRaceLost && attemptCount < FL_APPLICATION_DATA_MAX_CREATE_DIRECTORY_ATTEMPT_COUNT; attemptCount++)
	{
		result = FlApplicationDataCreateDirectoryAttempt(path, pathLength, rootLength, renameInformation, workingPath, &isRaceLost);
	}

	// Other processes kept creating directories of the path, so it is not known whether the whole
	// path exists now.
	if (isRaceLost)
	{
		result = HRESULT_FROM_WIN32(ERROR_CANNOT_MAKE);
	}
	return result;
}

HRESULT FlCreateDirectoryUtf16(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath)
{
	if (directoryPath == NULL || directoryPathLength == 0)
	{
		return E_INVALIDARG;
	}
	if (directoryPathLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}
	if (FlApplicationDataPathHasNullCharacter(directoryPathLength, directoryPath))
	{
		return E_INVALIDARG;
	}

	// A relative path is resolved against the current directory, which is read into one more
	// temporary path buffer.
	WCHAR* pathBuffers = NULL;
	size_t basePathLength = 0;
	const WCHAR* basePath = NULL;
	HRESULT result = FlApplicationDataAllocatePathBuffersForPath(FL_APPLICATION_DATA_CREATE_DIRECTORY_BUFFER_COUNT, FlApplicationDataIsRelativePath(directoryPathLength, directoryPath), &pathBuffers, &basePathLength, &basePath);
	if (FAILED(result))
	{
		return result;
	}

	result = FlApplicationDataCreateDirectoryWithPathBuffers(directoryPathLength, directoryPath, basePathLength, basePath, pathBuffers);
	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

HRESULT FlCreateDirectoryUtf8(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const char* directoryPath)
{
	if (directoryPath == NULL || directoryPathLength == 0)
	{
		return E_INVALIDARG;
	}

	// The path is converted in the same temporary path buffers as the path of FlLoadFileUtf8: one
	// for the UTF-16 form of the path, and two that together hold the UTF-8 form that the UTF-16
	// path is converted back to.
	WCHAR* pathBuffers = FlApplicationDataAllocatePathBuffers(FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT + FL_APPLICATION_DATA_LOAD_FILE_ROUND_TRIP_BUFFER_COUNT);
	if (pathBuffers == NULL)
	{
		return E_OUTOFMEMORY;
	}

	WCHAR* utf16Path = pathBuffers;
	char* roundTripBuffer = (char*)(pathBuffers + (FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH));
	size_t utf16PathLength = 0;
	HRESULT result = FlApplicationDataConvertPathToUtf16(directoryPathLength, directoryPath, utf16Path, roundTripBuffer, &utf16PathLength);
	if (SUCCEEDED(result))
	{
		// A null character in the UTF-8 path is one in the UTF-16 path too, and
		// FlCreateDirectoryUtf16 rejects it.
		result = FlCreateDirectoryUtf16(utf16PathLength, utf16Path);
	}

	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

// ------------------------------------------------------------------------------------------------
// Directory listing and deletion
// ------------------------------------------------------------------------------------------------

// Number of temporary path buffers that deleting a directory needs, in the order in which they are
// laid out: one for the root directory of the volume of the path and then the entries that listing
// a directory returns, those of the rename information, which hold the normalized path of the
// directory, and one for the path of the entry that is opened.
#define FL_APPLICATION_DATA_DELETE_DIRECTORY_BUFFER_COUNT (1 + FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_COUNT + 1)

// Offsets in WCHARs of the rename information and of the path of an entry in the temporary path
// buffers of deleting a directory.
#define FL_APPLICATION_DATA_DELETE_DIRECTORY_RENAME_INFORMATION_OFFSET FL_APPLICATION_DATA_PATH_BUFFER_LENGTH
#define FL_APPLICATION_DATA_DELETE_DIRECTORY_ENTRY_PATH_OFFSET ((1 + FL_APPLICATION_DATA_RENAME_INFORMATION_BUFFER_COUNT) * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH)

// Size in bytes of the buffer that receives the entries of a directory from
// GetFileInformationByHandleEx, which is one temporary path buffer. 64 KB is also the largest
// buffer that an SMB server accepts for one directory query.
#define FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE (FL_APPLICATION_DATA_PATH_BUFFER_LENGTH * sizeof(WCHAR))

// Alignment of every FILE_ID_BOTH_DIR_INFO record in that buffer, which is the alignment of its
// LARGE_INTEGER members.
#define FL_APPLICATION_DATA_DIRECTORY_RECORD_ALIGNMENT 8

// The parent index of an entry that is directly in the directory that is listed.
#define FL_APPLICATION_DATA_ROOT_PARENT_INDEX SIZE_MAX

// Size in bytes that each array of the list of a directory has when it is first allocated. The
// arrays double in size whenever they are full.
#define FL_APPLICATION_DATA_DIRECTORY_LIST_INITIAL_SIZE 0x10000

// Position of nFileIndexHigh in the 64-bit file ID that FILE_ID_BOTH_DIR_INFO reports.
#define FL_APPLICATION_DATA_FILE_INDEX_HIGH_SHIFT 32

// Access rights with which a directory is opened to list its entries.
#define FL_APPLICATION_DATA_LIST_DIRECTORY_ACCESS (FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES | SYNCHRONIZE)

// Access rights with which an entry is opened to delete it. FILE_WRITE_ATTRIBUTES is added for a
// read-only entry, because removing the read-only attribute needs it where the system can not
// ignore the attribute.
#define FL_APPLICATION_DATA_DELETE_ENTRY_ACCESS (DELETE | FILE_READ_ATTRIBUTES | SYNCHRONIZE)

// Sharing with which every entry is opened, so that the function interferes as little as possible
// with other users of the entries, and the sharing with which the directory itself is opened for
// deletion, which keeps other processes from renaming or deleting it while it is deleted.
#define FL_APPLICATION_DATA_SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define FL_APPLICATION_DATA_SHARE_ALL_BUT_DELETE (FILE_SHARE_READ | FILE_SHARE_WRITE)

// Flags with which an entry is opened: FILE_FLAG_BACKUP_SEMANTICS is needed to open a directory,
// FILE_FLAG_OPEN_REPARSE_POINT opens a link itself instead of what it points to, and the security
// quality of service flags keep the server of a pipe that a path names from impersonating the
// calling process.
#define FL_APPLICATION_DATA_OPEN_ENTRY_FLAGS (FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION)

// Flags with which the directory that FlListDirectoryUtf16 lists is opened: the same flags without
// FILE_FLAG_OPEN_REPARSE_POINT, so that a path that names a link opens the directory that the link
// points to.
#define FL_APPLICATION_DATA_OPEN_LINK_TARGET_FLAGS (FL_APPLICATION_DATA_OPEN_ENTRY_FLAGS & ~(DWORD)FILE_FLAG_OPEN_REPARSE_POINT)

// Flags with which an entry is marked for deletion: its name is removed when the handle is closed,
// also while other handles to it are open, and a read-only entry is deleted too.
#define FL_APPLICATION_DATA_DISPOSITION_FLAGS (FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS | FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE)

// The character of the names of the path that finds out whether the system accepts the length of
// the longest path of an entry after the rename.
#define FL_APPLICATION_DATA_PATH_LENGTH_PROBE_CHARACTER L'x'

// The names that a directory lists for itself and for its parent directory.
static const WCHAR FL_APPLICATION_DATA_CURRENT_DIRECTORY_NAME[] = L".";
static const WCHAR FL_APPLICATION_DATA_PARENT_DIRECTORY_NAME[] = L"..";

FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_DELETE_DIRECTORY_BUFFER_COUNT + FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT, FlApplicationDataDeleteDirectoryBufferCountCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE <= MAXDWORD, FlApplicationDataDirectoryQueryBufferSizeCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE >= offsetof(FILE_ID_BOTH_DIR_INFO, FileName) + (FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH * sizeof(WCHAR)), FlApplicationDataDirectoryQueryBufferFitsNameCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_IS_POWER_OF_2(FL_APPLICATION_DATA_DIRECTORY_RECORD_ALIGNMENT), FlApplicationDataDirectoryRecordAlignmentCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_DIRECTORY_LIST_INITIAL_SIZE != 0, FlApplicationDataDirectoryListInitialSizeCheck);

// One entry of the list of a directory: a file, a directory or a link that the directory that is
// listed contains, directly or in a subdirectory.
typedef struct FlApplicationDataDirectoryEntry
{
	// The file ID that FILE_ID_BOTH_DIR_INFO reported for the entry.
	uint64_t fileId;

	// Index of the entry of the directory that contains this entry, which is always smaller than
	// the index of this entry, or FL_APPLICATION_DATA_ROOT_PARENT_INDEX for an entry that is
	// directly in the directory that is listed.
	size_t parentIndex;

	// Offset and length in WCHARs of the name of the entry in the names of the list.
	size_t nameOffset;
	size_t nameLength;

	// Length in WCHARs of the path of the entry relative to the directory that is listed.
	size_t relativePathLength;

	// The file attributes that FILE_ID_BOTH_DIR_INFO reported for the entry.
	uint32_t fileAttributes;
} FlApplicationDataDirectoryEntry;

// The list of everything that the directory that is listed contains, in the order in which it was
// listed, which puts every directory before its entries.
typedef struct FlApplicationDataDirectoryList
{
	FlApplicationDataDirectoryEntry* entries;
	size_t entryCount;

	// Number of entries that fit in the entries array.
	size_t entryCapacity;

	// The names of the entries, one after another, without separators or null characters.
	WCHAR* names;
	size_t namesLength;

	// Number of WCHARs that fit in the names array.
	size_t namesCapacity;

	// Length of the longest path of the directory that is listed that a path of an entry is built
	// on, which every path of an entry must fit after: for a deletion, the longer of the lengths of
	// the path of the directory with its name and with its random name.
	size_t maxRootPathLength;

	// The longest relative path of an entry, 0 while the list is empty.
	size_t maxRelativePathLength;
} FlApplicationDataDirectoryList;

// What identifies a file or a directory: its file ID and the serial number of its volume.
typedef struct FlApplicationDataFileIdentity
{
	uint64_t fileId;
	DWORD volumeSerialNumber;
} FlApplicationDataFileIdentity;

/*
	Returns the size in bytes to which an array of the list of a directory, which has capacitySize
	bytes, grows so that it holds requiredSize bytes: FL_APPLICATION_DATA_DIRECTORY_LIST_INITIAL_SIZE
	for an array that does not exist yet, doubled as many times as needed. Returns 0 if that size
	can not be represented.
*/
static size_t FlApplicationDataGetListArrayGrowthSize(_In_ size_t capacitySize, _In_ size_t requiredSize)
{
	size_t size = (capacitySize != 0) ? capacitySize : FL_APPLICATION_DATA_DIRECTORY_LIST_INITIAL_SIZE;
	while (size < requiredSize)
	{
		if (size > SIZE_MAX / 2)
		{
			return 0;
		}
		size *= 2;
	}
	return size;
}

// Frees an array of the list of a directory, which may be NULL.
static void FlApplicationDataFreeListArray(_In_opt_ void* array)
{
	if (array != NULL)
	{
		BOOL isFreed = VirtualFree(array, 0, MEM_RELEASE);
		assert(isFreed);
		(void)isFreed;
	}
}

/*
	Allocates an array of newSize bytes for the list of a directory, copies the first usedSize bytes
	of oldArray to it and frees oldArray, which may be NULL when usedSize is 0. Returns NULL, and
	leaves oldArray as it is, if the memory can not be allocated.
*/
static _Ret_maybenull_ void* FlApplicationDataReallocateListArray(_In_opt_ void* oldArray, _In_ size_t usedSize, _In_ size_t newSize)
{
	assert(newSize >= usedSize && (oldArray != NULL || usedSize == 0));

	void* newArray = VirtualAlloc(NULL, newSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	if (newArray != NULL && oldArray != NULL)
	{
		memcpy(newArray, oldArray, usedSize);
		FlApplicationDataFreeListArray(oldArray);
	}
	return newArray;
}

// Frees the arrays of the list of a directory and leaves the list empty.
static void FlApplicationDataFreeDirectoryList(_Inout_ FlApplicationDataDirectoryList* list)
{
	assert(list != NULL);

	FlApplicationDataFreeListArray(list->entries);
	FlApplicationDataFreeListArray(list->names);
	list->entries = NULL;
	list->entryCount = 0;
	list->entryCapacity = 0;
	list->names = NULL;
	list->namesLength = 0;
	list->namesCapacity = 0;
	list->maxRelativePathLength = 0;
}

/*
	Appends an entry to the list of a directory: the entry named by the nameLength WCHARs at name in
	the directory of the entry at parentIndex, or directly in the directory that is listed when
	parentIndex is FL_APPLICATION_DATA_ROOT_PARENT_INDEX. The arrays of the list grow as needed.
	Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the path of the entry would not fit
	after a path of maxRootPathLength WCHARs, and E_OUTOFMEMORY if an array can not grow. The list
	holds the same entries as before if the function fails.
*/
static HRESULT FlApplicationDataAppendListEntry(_Inout_ FlApplicationDataDirectoryList* list, _In_ size_t parentIndex, _In_ uint64_t fileId, _In_ uint32_t fileAttributes, _In_ size_t nameLength, _In_reads_(nameLength) const WCHAR* name)
{
	assert(list != NULL && name != NULL && nameLength != 0 && nameLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	assert(parentIndex == FL_APPLICATION_DATA_ROOT_PARENT_INDEX || parentIndex < list->entryCount);
	assert(list->maxRootPathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);

	// The path of the entry is the path of the directory that is listed, a path separator and the
	// relative path, which is the relative path of the parent entry, a path separator and the name.
	size_t relativePathLength = nameLength;
	if (parentIndex != FL_APPLICATION_DATA_ROOT_PARENT_INDEX)
	{
		relativePathLength += list->entries[parentIndex].relativePathLength + 1;
	}
	if (relativePathLength + 1 > FL_APPLICATION_DATA_MAX_PATH_LENGTH - list->maxRootPathLength)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}

	if (list->entryCount == list->entryCapacity)
	{
		size_t usedSize = list->entryCount * sizeof(FlApplicationDataDirectoryEntry);
		size_t newSize = FlApplicationDataGetListArrayGrowthSize(usedSize, usedSize + sizeof(FlApplicationDataDirectoryEntry));
		void* newEntries = (newSize != 0) ? FlApplicationDataReallocateListArray(list->entries, usedSize, newSize) : NULL;
		if (newEntries == NULL)
		{
			return E_OUTOFMEMORY;
		}
		list->entries = (FlApplicationDataDirectoryEntry*)newEntries;
		list->entryCapacity = newSize / sizeof(FlApplicationDataDirectoryEntry);
	}

	if (nameLength > list->namesCapacity - list->namesLength)
	{
		if (nameLength > (SIZE_MAX / sizeof(WCHAR)) - list->namesLength)
		{
			return E_OUTOFMEMORY;
		}
		size_t usedSize = list->namesLength * sizeof(WCHAR);
		size_t newSize = FlApplicationDataGetListArrayGrowthSize(list->namesCapacity * sizeof(WCHAR), (list->namesLength + nameLength) * sizeof(WCHAR));
		void* newNames = (newSize != 0) ? FlApplicationDataReallocateListArray(list->names, usedSize, newSize) : NULL;
		if (newNames == NULL)
		{
			return E_OUTOFMEMORY;
		}
		list->names = (WCHAR*)newNames;
		list->namesCapacity = newSize / sizeof(WCHAR);
	}

	FlApplicationDataDirectoryEntry* entry = &list->entries[list->entryCount];
	entry->fileId = fileId;
	entry->parentIndex = parentIndex;
	entry->nameOffset = list->namesLength;
	entry->nameLength = nameLength;
	entry->relativePathLength = relativePathLength;
	entry->fileAttributes = fileAttributes;
	memcpy(list->names + list->namesLength, name, nameLength * sizeof(WCHAR));
	list->namesLength += nameLength;
	list->entryCount++;
	if (relativePathLength > list->maxRelativePathLength)
	{
		list->maxRelativePathLength = relativePathLength;
	}
	return S_OK;
}

// Returns a non-zero value when the nameLength WCHARs at name are the length WCHARs of expected.
static int FlApplicationDataIsNameEqual(_In_ size_t nameLength, _In_reads_(nameLength) const WCHAR* name, _In_ size_t expectedLength, _In_reads_(expectedLength) const WCHAR* expected)
{
	assert(name != NULL && expected != NULL);
	return nameLength == expectedLength && memcmp(name, expected, nameLength * sizeof(WCHAR)) == 0;
}

/*
	Returns a non-zero value when a name that the file system reported for an entry can be one
	component of a path: it is not empty and holds no path separator and no null character. Other
	unusual names, such as "CON" or a name that ends with a period, which
	FlApplicationDataIsValidDirectoryName rejects for new directories, are names that an existing
	entry can have and that a path with the extended-length prefix names exactly.
*/
static int FlApplicationDataIsListedNameUsable(_In_ size_t nameLength, _In_reads_(nameLength) const WCHAR* name)
{
	assert(name != NULL);

	for (size_t i = 0; i < nameLength; i++)
	{
		if (name[i] == L'\0' || FlApplicationDataIsPathSeparator(name[i]))
		{
			return 0;
		}
	}
	return nameLength != 0;
}

// Returns a non-zero value when file attributes are those of a directory that is not a link or
// another reparse point, which is a directory whose entries are listed.
static int FlApplicationDataIsListedDirectory(_In_ uint32_t fileAttributes)
{
	return (fileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && (fileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
}

// Returns the 64-bit file ID in the information of an open entry.
static uint64_t FlApplicationDataGetFileId(_In_ const BY_HANDLE_FILE_INFORMATION* information)
{
	assert(information != NULL);
	return ((uint64_t)information->nFileIndexHigh << FL_APPLICATION_DATA_FILE_INDEX_HIGH_SHIFT) | (uint64_t)information->nFileIndexLow;
}

/*
	Appends every entry of an open directory, except "." and "..", to the list of a directory as an
	entry of the directory at parentIndex. queryBuffer is FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE
	bytes aligned to FL_APPLICATION_DATA_DIRECTORY_RECORD_ALIGNMENT, which receives the entries. The
	system does not report how much of the buffer it filled, so every record is checked to lie
	inside the buffer. Returns HRESULT_FROM_WIN32(ERROR_INVALID_DATA) for a malformed record and
	HRESULT_FROM_WIN32(ERROR_INVALID_NAME) for a name that can not be part of a path.
*/
static HRESULT FlApplicationDataListOpenDirectory(_In_ HANDLE directoryHandle, _In_ size_t parentIndex, _Inout_ FlApplicationDataDirectoryList* list, _Out_writes_bytes_(FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE) uint8_t* queryBuffer)
{
	assert(directoryHandle != INVALID_HANDLE_VALUE && list != NULL && queryBuffer != NULL);
	assert(((uintptr_t)queryBuffer & (FL_APPLICATION_DATA_DIRECTORY_RECORD_ALIGNMENT - 1)) == 0);

	size_t nameFieldOffset = offsetof(FILE_ID_BOTH_DIR_INFO, FileName);
	for (;;)
	{
		// Each call continues where the previous call of the handle ended, and the first call of a
		// new handle begins at the first entry.
		if (!GetFileInformationByHandleEx(directoryHandle, FileIdBothDirectoryInfo, queryBuffer, (DWORD)FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE))
		{
			DWORD queryError = GetLastError();
			if (queryError == ERROR_NO_MORE_FILES)
			{
				return S_OK;
			}
			return HRESULT_FROM_WIN32((queryError != ERROR_SUCCESS) ? queryError : ERROR_UNIDENTIFIED_ERROR);
		}

		size_t recordOffset = 0;
		int isLastRecord = 0;
		while (!isLastRecord)
		{
			if (nameFieldOffset > FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE - recordOffset)
			{
				return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
			}
			const FILE_ID_BOTH_DIR_INFO* record = (const FILE_ID_BOTH_DIR_INFO*)(const void*)(queryBuffer + recordOffset);
			size_t nameSize = (size_t)record->FileNameLength;
			if (nameSize == 0 || (nameSize % sizeof(WCHAR)) != 0 || nameSize > FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE - recordOffset - nameFieldOffset)
			{
				return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
			}

			// The name begins at the FileName member and continues after the end of the declared
			// structure.
			const WCHAR* name = (const WCHAR*)(const void*)(queryBuffer + recordOffset + nameFieldOffset);
			size_t nameLength = nameSize / sizeof(WCHAR);
			int isDotName = FlApplicationDataIsNameEqual(nameLength, name, FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_CURRENT_DIRECTORY_NAME), FL_APPLICATION_DATA_CURRENT_DIRECTORY_NAME) ||
				FlApplicationDataIsNameEqual(nameLength, name, FL_APPLICATION_DATA_CONSTANT_STRING_LENGTH(FL_APPLICATION_DATA_PARENT_DIRECTORY_NAME), FL_APPLICATION_DATA_PARENT_DIRECTORY_NAME);
			if (!isDotName)
			{
				// A name with a path separator would put the entry in another directory than the
				// one that holds it.
				if (!FlApplicationDataIsListedNameUsable(nameLength, name))
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
				}
				HRESULT result = FlApplicationDataAppendListEntry(list, parentIndex, (uint64_t)record->FileId.QuadPart, (uint32_t)record->FileAttributes, nameLength, name);
				if (FAILED(result))
				{
					return result;
				}
			}

			size_t nextEntryOffset = (size_t)record->NextEntryOffset;
			if (nextEntryOffset == 0)
			{
				isLastRecord = 1;
			}
			else
			{
				// The next record must begin after this one, inside the buffer, and aligned.
				if ((nextEntryOffset & (FL_APPLICATION_DATA_DIRECTORY_RECORD_ALIGNMENT - 1)) != 0 || nextEntryOffset < nameFieldOffset + nameSize || nextEntryOffset >= FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE - recordOffset)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}
				recordOffset += nextEntryOffset;
			}
		}
	}
}

/*
	Writes the path of the entry at index of the list of a directory relative to the directory that
	is listed, which is the relativePathLength of the entry WCHARs, to relativePath. Nothing is
	written after it. The relative path is written from its end, one name at a time, while walking
	up through the parent entries.
*/
static void FlApplicationDataWriteRelativePath(_In_ const FlApplicationDataDirectoryList* list, _In_ size_t index, _Out_writes_(list->entries[index].relativePathLength) WCHAR* relativePath)
{
	assert(list != NULL && relativePath != NULL && index < list->entryCount);

	size_t nameEnd = list->entries[index].relativePathLength;
	for (size_t entryIndex = index; entryIndex != FL_APPLICATION_DATA_ROOT_PARENT_INDEX; entryIndex = list->entries[entryIndex].parentIndex)
	{
		const FlApplicationDataDirectoryEntry* entry = &list->entries[entryIndex];
		assert(entry->parentIndex == FL_APPLICATION_DATA_ROOT_PARENT_INDEX || entry->parentIndex < entryIndex);
		assert(nameEnd >= entry->nameLength);

		nameEnd -= entry->nameLength;
		memcpy(relativePath + nameEnd, list->names + entry->nameOffset, entry->nameLength * sizeof(WCHAR));
		if (entry->parentIndex != FL_APPLICATION_DATA_ROOT_PARENT_INDEX)
		{
			assert(nameEnd != 0);
			nameEnd--;
			relativePath[nameEnd] = FL_APPLICATION_DATA_PATH_SEPARATOR;
		}
	}
	assert(nameEnd == 0);
}

/*
	Writes the relative path of the entry at index of the list of a directory, null-terminated, to
	entryPath, a temporary path buffer whose first rootPathLength WCHARs are the path of the
	directory that is listed followed by a path separator, and returns the length of the whole
	path. The list guarantees that the path fits.
*/
static size_t FlApplicationDataBuildEntryPath(_In_ const FlApplicationDataDirectoryList* list, _In_ size_t index, _In_ size_t rootPathLength, _Inout_updates_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* entryPath)
{
	assert(list != NULL && entryPath != NULL && index < list->entryCount);
	assert(rootPathLength != 0 && rootPathLength <= list->maxRootPathLength && entryPath[rootPathLength] == FL_APPLICATION_DATA_PATH_SEPARATOR);

	size_t entryPathLength = rootPathLength + 1 + list->entries[index].relativePathLength;
	assert(entryPathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);

	FlApplicationDataWriteRelativePath(list, index, entryPath + rootPathLength + 1);
	entryPath[entryPathLength] = L'\0';
	return entryPathLength;
}

/*
	Opens the file or directory at path, a null-terminated path with the extended-length prefix, and
	writes its handle to entryHandle and its information to entryInformation. openFlags is
	FL_APPLICATION_DATA_OPEN_ENTRY_FLAGS, which opens a link itself, not what it points to, or
	FL_APPLICATION_DATA_OPEN_LINK_TARGET_FLAGS, which opens what a link points to. Returns
	HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE) if what the path names is not on a disk. When
	expectedIdentity is not NULL, the entry must have that file ID and volume serial number, and
	E_CHANGED_STATE is returned if it does not.
	Writes INVALID_HANDLE_VALUE to entryHandle and leaves nothing open if the function fails.
*/
static HRESULT FlApplicationDataOpenListedEntry(_In_z_ const WCHAR* path, _In_ DWORD desiredAccess, _In_ DWORD shareMode, _In_ DWORD openFlags, _In_opt_ const FlApplicationDataFileIdentity* expectedIdentity, _Out_ HANDLE* entryHandle, _Out_ BY_HANDLE_FILE_INFORMATION* entryInformation)
{
	assert(path != NULL && entryHandle != NULL && entryInformation != NULL);
	assert(openFlags == FL_APPLICATION_DATA_OPEN_ENTRY_FLAGS || openFlags == FL_APPLICATION_DATA_OPEN_LINK_TARGET_FLAGS);
	*entryHandle = INVALID_HANDLE_VALUE;
	memset(entryInformation, 0, sizeof(BY_HANDLE_FILE_INFORMATION));

	HANDLE handle = CreateFileW(path, desiredAccess, shareMode, NULL, OPEN_EXISTING, openFlags, NULL);
	if (handle == INVALID_HANDLE_VALUE)
	{
		return FlApplicationDataLastErrorToHresult();
	}

	// The type is checked first, because a path can also name a device, such as the directory of
	// named pipes, and only a disk has entries that this function may delete.
	HRESULT result = S_OK;
	if (GetFileType(handle) != FILE_TYPE_DISK)
	{
		result = HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE);
	}
	else if (!GetFileInformationByHandle(handle, entryInformation))
	{
		result = FlApplicationDataLastErrorToHresult();
	}
	else if (expectedIdentity != NULL && (FlApplicationDataGetFileId(entryInformation) != expectedIdentity->fileId || entryInformation->dwVolumeSerialNumber != expectedIdentity->volumeSerialNumber))
	{
		result = E_CHANGED_STATE;
	}

	if (FAILED(result))
	{
		BOOL isClosed = CloseHandle(handle);
		assert(isClosed);
		(void)isClosed;
		memset(entryInformation, 0, sizeof(BY_HANDLE_FILE_INFORMATION));
		return result;
	}

	*entryHandle = handle;
	return S_OK;
}

// Closes a handle that this file opened and that must be valid.
static void FlApplicationDataCloseEntryHandle(_In_ HANDLE handle)
{
	assert(handle != INVALID_HANDLE_VALUE);
	BOOL isClosed = CloseHandle(handle);
	assert(isClosed);
	(void)isClosed;
}

/*
	Lists, breadth first, every subdirectory that the list of a directory holds, after the entries of
	the directory that is listed have been appended to it, so every directory comes before its
	entries. A link is never listed. rootPath is the path of rootPathLength WCHARs that the paths of
	the entries are built on, without a path separator at its end. Every subdirectory is opened by
	its path through the entryPath buffer, a temporary path buffer, and it must still be the one
	that was listed: the same file ID on the volume whose serial number is volumeSerialNumber, still
	a directory and not a link, or E_CHANGED_STATE is returned. When isMissingDirectorySkipped is not
	0, a subdirectory that no longer exists, or whose path no longer exists, is left out instead of
	failing. No handle is left open when the function returns.
*/
static HRESULT FlApplicationDataListSubdirectories(_In_ size_t rootPathLength, _In_reads_(rootPathLength) const WCHAR* rootPath, _In_ DWORD volumeSerialNumber, _In_ int isMissingDirectorySkipped, _Inout_ FlApplicationDataDirectoryList* list, _Pre_writable_byte_size_(FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE) uint8_t* queryBuffer, _Out_writes_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* entryPath)
{
	assert(rootPath != NULL && list != NULL && queryBuffer != NULL && entryPath != NULL);
	assert(rootPathLength != 0 && rootPathLength <= list->maxRootPathLength);

	// The path of every entry begins with the path of the directory and a path separator. The list
	// grows while it is walked, so the walk ends when it reaches the last entry of the last
	// subdirectory. Every entry that is listed is on the volume of the directory, because a volume
	// mount point is a reparse point, which is not listed.
	memcpy(entryPath, rootPath, rootPathLength * sizeof(WCHAR));
	entryPath[rootPathLength] = FL_APPLICATION_DATA_PATH_SEPARATOR;
	HRESULT result = S_OK;
	for (size_t index = 0; SUCCEEDED(result) && index < list->entryCount; index++)
	{
		// The entry is copied, because listing a subdirectory can move the array of entries.
		FlApplicationDataDirectoryEntry entry = list->entries[index];
		if (FlApplicationDataIsListedDirectory(entry.fileAttributes))
		{
			(void)FlApplicationDataBuildEntryPath(list, index, rootPathLength, entryPath);
			FlApplicationDataFileIdentity identity;
			identity.fileId = entry.fileId;
			identity.volumeSerialNumber = volumeSerialNumber;
			HANDLE directoryHandle = INVALID_HANDLE_VALUE;
			BY_HANDLE_FILE_INFORMATION directoryInformation;
			result = FlApplicationDataOpenListedEntry(entryPath, FL_APPLICATION_DATA_LIST_DIRECTORY_ACCESS, FL_APPLICATION_DATA_SHARE_ALL, FL_APPLICATION_DATA_OPEN_ENTRY_FLAGS, &identity, &directoryHandle, &directoryInformation);
			if (SUCCEEDED(result))
			{
				// The directory has the file ID that was listed, but it could have become a link
				// since then.
				if (FlApplicationDataIsListedDirectory((uint32_t)directoryInformation.dwFileAttributes))
				{
					result = FlApplicationDataListOpenDirectory(directoryHandle, index, list, queryBuffer);
				}
				else
				{
					result = E_CHANGED_STATE;
				}
				FlApplicationDataCloseEntryHandle(directoryHandle);
			}
			else if (isMissingDirectorySkipped && (result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || result == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND)))
			{
				// The subdirectory was deleted or moved after it was listed, so it has no content
				// to list here.
				result = S_OK;
			}
		}
	}
	return result;
}

/*
	Lists everything that the directory at rootPath contains into the list of a directory, which
	must be empty. rootPath is the normalized and null-terminated path of rootPathLength WCHARs with
	the extended-length prefix. The directory is listed first and then, breadth first, every
	subdirectory that the list holds, as FlApplicationDataListSubdirectories describes. A missing
	subdirectory is an error. No handle is left open when the function returns.
	Writes the identity and the file attributes of the directory itself to rootIdentity and
	rootAttributes. Returns HRESULT_FROM_WIN32(ERROR_DIRECTORY) if the path does not name a directory
	or names a link.
*/
static HRESULT FlApplicationDataListDirectoryTree(_In_ size_t rootPathLength, _In_reads_z_(rootPathLength + 1) const WCHAR* rootPath, _Inout_ FlApplicationDataDirectoryList* list, _Out_writes_bytes_(FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE) uint8_t* queryBuffer, _Out_writes_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* entryPath, _Out_ FlApplicationDataFileIdentity* rootIdentity, _Out_ uint32_t* rootAttributes)
{
	assert(rootPath != NULL && list != NULL && queryBuffer != NULL && entryPath != NULL && rootIdentity != NULL && rootAttributes != NULL);
	assert(rootPathLength != 0 && rootPathLength <= list->maxRootPathLength && list->entryCount == 0);
	rootIdentity->fileId = 0;
	rootIdentity->volumeSerialNumber = 0;
	*rootAttributes = 0;

	HANDLE directoryHandle = INVALID_HANDLE_VALUE;
	BY_HANDLE_FILE_INFORMATION directoryInformation;
	HRESULT result = FlApplicationDataOpenListedEntry(rootPath, FL_APPLICATION_DATA_LIST_DIRECTORY_ACCESS, FL_APPLICATION_DATA_SHARE_ALL, FL_APPLICATION_DATA_OPEN_ENTRY_FLAGS, NULL, &directoryHandle, &directoryInformation);
	if (FAILED(result))
	{
		return result;
	}
	if (FlApplicationDataIsListedDirectory((uint32_t)directoryInformation.dwFileAttributes))
	{
		rootIdentity->fileId = FlApplicationDataGetFileId(&directoryInformation);
		rootIdentity->volumeSerialNumber = directoryInformation.dwVolumeSerialNumber;
		*rootAttributes = (uint32_t)directoryInformation.dwFileAttributes;
		result = FlApplicationDataListOpenDirectory(directoryHandle, FL_APPLICATION_DATA_ROOT_PARENT_INDEX, list, queryBuffer);
	}
	else
	{
		result = HRESULT_FROM_WIN32(ERROR_DIRECTORY);
	}
	FlApplicationDataCloseEntryHandle(directoryHandle);

	if (SUCCEEDED(result))
	{
		result = FlApplicationDataListSubdirectories(rootPathLength, rootPath, rootIdentity->volumeSerialNumber, 0, list, queryBuffer, entryPath);
	}
	return result;
}

/*
	Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the system does not accept a path of
	probeLength WCHARs inside the directory at rootPath, and S_OK otherwise. rootPath is the
	normalized path of rootPathLength WCHARs with the extended-length prefix, and probeLength is
	longer than rootPathLength and not longer than FL_APPLICATION_DATA_MAX_PATH_LENGTH.
	The system converts a path to a path that begins with the name of the device of its volume,
	which can be longer than the drive or share that the path begins with, so it rejects paths
	somewhat shorter than UNICODE_STRING_MAX_CHARS characters, by an amount that depends on the
	volume. The limit is found by opening a path of probeLength WCHARs, which is the path of the
	directory followed by names of FL_APPLICATION_DATA_PATH_LENGTH_PROBE_CHARACTER. The system reports
	ERROR_FILENAME_EXCED_RANGE for a path that is too long before it looks for anything, and any other
	result means that the length is accepted. probePath is a temporary path buffer.
*/
static HRESULT FlApplicationDataCheckPathLengthLimit(_In_ size_t rootPathLength, _In_reads_(rootPathLength) const WCHAR* rootPath, _In_ size_t probeLength, _Out_writes_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* probePath)
{
	assert(rootPath != NULL && probePath != NULL);
	assert(probeLength > rootPathLength && probeLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);

	// A path separator followed by the longest name, of which each step of the probe copies the part
	// that it needs.
	WCHAR probeSegment[1 + FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH];
	probeSegment[0] = FL_APPLICATION_DATA_PATH_SEPARATOR;
	for (size_t i = 1; i < sizeof(probeSegment) / sizeof(WCHAR); i++)
	{
		probeSegment[i] = FL_APPLICATION_DATA_PATH_LENGTH_PROBE_CHARACTER;
	}

	// Every name is at most FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH characters, and when the
	// last name would have no character, the name before it is one character shorter instead. A probe
	// only one character longer than the directory is the directory and a path separator, which has
	// the length that matters as well.
	memcpy(probePath, rootPath, rootPathLength * sizeof(WCHAR));
	size_t probePathLength = rootPathLength;
	while (probePathLength != probeLength)
	{
		size_t remainingLength = probeLength - probePathLength;
		size_t nameLength = remainingLength - 1;
		if (nameLength > FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH)
		{
			nameLength = (remainingLength - (FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH + 1) == 1) ? (FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH - 1) : FL_APPLICATION_DATA_MAX_DIRECTORY_NAME_LENGTH;
		}
		memcpy(probePath + probePathLength, probeSegment, (1 + nameLength) * sizeof(WCHAR));
		probePathLength += 1 + nameLength;
	}
	probePath[probePathLength] = L'\0';

	// No access is requested, so nothing is read or changed even if something has this path.
	HANDLE probeHandle = CreateFileW(probePath, 0, FL_APPLICATION_DATA_SHARE_ALL, NULL, OPEN_EXISTING, FL_APPLICATION_DATA_OPEN_ENTRY_FLAGS, NULL);
	if (probeHandle != INVALID_HANDLE_VALUE)
	{
		FlApplicationDataCloseEntryHandle(probeHandle);
		return S_OK;
	}
	return (GetLastError() == ERROR_FILENAME_EXCED_RANGE) ? HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) : S_OK;
}

/*
	Renames the open directory, whose handle has DELETE access, to a random name from
	FlCreateRandomFileName in its parent directory. The FileName of renameInformation holds the
	normalized and null-terminated path of the directory with the extended-length prefix, whose
	name begins at nameOffset, and it holds the new path, of nameOffset +
	FL_RANDOM_FILE_NAME_LENGTH WCHARs, when the function returns. A new random name is tried if
	something already has the name. Returns HRESULT_FROM_WIN32(ERROR_CANNOT_MAKE) if every random
	name that was tried was in use. The directory keeps its name if the function fails.
*/
static HRESULT FlApplicationDataRenameToRandomName(_In_ HANDLE directoryHandle, _Inout_ FILE_RENAME_INFO* renameInformation, _In_ size_t nameOffset)
{
	assert(directoryHandle != INVALID_HANDLE_VALUE && renameInformation != NULL);
	assert(nameOffset != 0 && nameOffset + FL_RANDOM_FILE_NAME_LENGTH <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);

	WCHAR* path = (WCHAR*)(void*)((uint8_t*)renameInformation + offsetof(FILE_RENAME_INFO, FileName));
	assert(FlApplicationDataIsPathSeparator(path[nameOffset - 1]));
	size_t randomPathLength = nameOffset + FL_RANDOM_FILE_NAME_LENGTH;
	path[randomPathLength] = L'\0';

	HRESULT result = S_OK;
	int isNameInUse = 1;
	for (size_t attemptCount = 0; isNameInUse && attemptCount < FL_APPLICATION_DATA_MAX_TEMPORARY_FILE_ATTEMPT_COUNT; attemptCount++)
	{
		// The name is always FL_RANDOM_FILE_NAME_LENGTH characters, so its length is not needed.
		(void)FlCreateRandomFileName(path + nameOffset);

		// Nothing is replaced, so the rename fails if something already has the name.
		result = FlApplicationDataRenameOpenFile(directoryHandle, renameInformation, randomPathLength, 0);
		isNameInUse = result == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) || result == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS);
	}
	if (isNameInUse)
	{
		result = HRESULT_FROM_WIN32(ERROR_CANNOT_MAKE);
	}
	return result;
}

/*
	Marks an open entry, whose handle has DELETE access, for deletion. The entry is deleted when the
	handle is closed. A directory must be empty.
	The entry is marked with POSIX semantics, which remove its name when the handle is closed also
	while other handles to it are open, and with the read-only attribute ignored. Where the system
	or the file system does not support that, the read-only attribute of a read-only entry, whose
	attributes are fileAttributes, is removed first, for which the handle needs
	FILE_WRITE_ATTRIBUTES access, and the entry is marked to be deleted when its last handle is
	closed.
*/
static HRESULT FlApplicationDataDeleteOpenEntry(_In_ HANDLE entryHandle, _In_ uint32_t fileAttributes)
{
	assert(entryHandle != INVALID_HANDLE_VALUE);

	FILE_DISPOSITION_INFO_EX dispositionInformation;
	dispositionInformation.Flags = FL_APPLICATION_DATA_DISPOSITION_FLAGS;
	if (SetFileInformationByHandle(entryHandle, FileDispositionInfoEx, &dispositionInformation, (DWORD)sizeof(FILE_DISPOSITION_INFO_EX)))
	{
		return S_OK;
	}

	// Windows before Windows 10 version 1809 rejects the information class or one of the flags,
	// and a file system without the support rejects the information class.
	DWORD dispositionError = GetLastError();
	if (dispositionError != ERROR_INVALID_PARAMETER && dispositionError != ERROR_INVALID_FUNCTION && dispositionError != ERROR_NOT_SUPPORTED)
	{
		return HRESULT_FROM_WIN32((dispositionError != ERROR_SUCCESS) ? dispositionError : ERROR_UNIDENTIFIED_ERROR);
	}

	if ((fileAttributes & FILE_ATTRIBUTE_READONLY) != 0)
	{
		// Zero times leave the times of the entry unchanged. Zero attributes would do the same, so
		// FILE_ATTRIBUTE_NORMAL removes them. The entry is deleted next, so its other attributes do
		// not matter.
		FILE_BASIC_INFO basicInformation;
		memset(&basicInformation, 0, sizeof(FILE_BASIC_INFO));
		basicInformation.FileAttributes = FILE_ATTRIBUTE_NORMAL;
		if (!SetFileInformationByHandle(entryHandle, FileBasicInfo, &basicInformation, (DWORD)sizeof(FILE_BASIC_INFO)))
		{
			return FlApplicationDataLastErrorToHresult();
		}
	}
	return FlApplicationDataSetDeleteOnClose(entryHandle, 1);
}

/*
	Deletes the entry at index of the list of a directory, through its path in entryPath, a
	temporary path buffer whose first rootPathLength WCHARs are the path of the directory that is
	deleted followed by a path separator. The entry must still have the file ID that was listed on
	the volume whose serial number is volumeSerialNumber, and it is deleted through the handle that
	was opened for that check. An entry that no longer exists counts as deleted.
*/
static HRESULT FlApplicationDataDeleteListedEntry(_In_ const FlApplicationDataDirectoryList* list, _In_ size_t index, _In_ size_t rootPathLength, _Inout_updates_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* entryPath, _In_ DWORD volumeSerialNumber)
{
	assert(list != NULL && entryPath != NULL && index < list->entryCount);

	const FlApplicationDataDirectoryEntry* entry = &list->entries[index];
	(void)FlApplicationDataBuildEntryPath(list, index, rootPathLength, entryPath);

	FlApplicationDataFileIdentity identity;
	identity.fileId = entry->fileId;
	identity.volumeSerialNumber = volumeSerialNumber;
	DWORD desiredAccess = FL_APPLICATION_DATA_DELETE_ENTRY_ACCESS | (((entry->fileAttributes & FILE_ATTRIBUTE_READONLY) != 0) ? FILE_WRITE_ATTRIBUTES : 0);
	HANDLE entryHandle = INVALID_HANDLE_VALUE;
	BY_HANDLE_FILE_INFORMATION entryInformation;
	HRESULT result = FlApplicationDataOpenListedEntry(entryPath, desiredAccess, FL_APPLICATION_DATA_SHARE_ALL, FL_APPLICATION_DATA_OPEN_ENTRY_FLAGS, &identity, &entryHandle, &entryInformation);
	if (result == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || result == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND))
	{
		return S_OK;
	}
	if (FAILED(result))
	{
		return result;
	}

	result = FlApplicationDataDeleteOpenEntry(entryHandle, (uint32_t)entryInformation.dwFileAttributes);
	FlApplicationDataCloseEntryHandle(entryHandle);
	return result;
}

/*
	Deletes the directory whose content the list holds, as FlDeleteDirectoryUtf16 documents, after
	the list is complete. The FileName of renameInformation holds the normalized and null-terminated
	path of the directory with the extended-length prefix, whose name begins at nameOffset.
	rootIdentity and rootAttributes are those of the directory when it was listed. entryPath is a
	temporary path buffer.
	The directory is opened without delete sharing, renamed to a random name, and its entries are
	deleted from the last to the first, which deletes every entry before the directory that holds
	it, and the directory last. If an entry can not be deleted, the others are still deleted, and
	the error of the first entry that failed is returned.
*/
static HRESULT FlApplicationDataDeleteListedDirectory(_Inout_ FILE_RENAME_INFO* renameInformation, _In_ size_t nameOffset, _In_ const FlApplicationDataDirectoryList* list, _In_ const FlApplicationDataFileIdentity* rootIdentity, _In_ uint32_t rootAttributes, _Out_writes_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* entryPath)
{
	assert(renameInformation != NULL && list != NULL && rootIdentity != NULL && entryPath != NULL);

	const WCHAR* path = (const WCHAR*)(const void*)((const uint8_t*)renameInformation + offsetof(FILE_RENAME_INFO, FileName));

	// The directory must still be the one that was listed. It is not shared for deletion from now
	// on, so no other process can rename or delete it until it has been deleted.
	DWORD desiredAccess = FL_APPLICATION_DATA_DELETE_ENTRY_ACCESS | (((rootAttributes & FILE_ATTRIBUTE_READONLY) != 0) ? FILE_WRITE_ATTRIBUTES : 0);
	HANDLE directoryHandle = INVALID_HANDLE_VALUE;
	BY_HANDLE_FILE_INFORMATION directoryInformation;
	HRESULT result = FlApplicationDataOpenListedEntry(path, desiredAccess, FL_APPLICATION_DATA_SHARE_ALL_BUT_DELETE, FL_APPLICATION_DATA_OPEN_ENTRY_FLAGS, rootIdentity, &directoryHandle, &directoryInformation);
	if (FAILED(result))
	{
		return result;
	}
	if (!FlApplicationDataIsListedDirectory((uint32_t)directoryInformation.dwFileAttributes))
	{
		FlApplicationDataCloseEntryHandle(directoryHandle);
		return E_CHANGED_STATE;
	}

	// No handle to anything inside the directory is open now, because the system does not rename a
	// directory with open content.
	result = FlApplicationDataRenameToRandomName(directoryHandle, renameInformation, nameOffset);
	if (FAILED(result))
	{
		FlApplicationDataCloseEntryHandle(directoryHandle);
		return result;
	}
	size_t randomPathLength = nameOffset + FL_RANDOM_FILE_NAME_LENGTH;

	memcpy(entryPath, path, randomPathLength * sizeof(WCHAR));
	entryPath[randomPathLength] = FL_APPLICATION_DATA_PATH_SEPARATOR;
	HRESULT firstError = S_OK;
	for (size_t index = list->entryCount; index-- != 0;)
	{
		HRESULT entryResult = FlApplicationDataDeleteListedEntry(list, index, randomPathLength, entryPath, rootIdentity->volumeSerialNumber);
		if (FAILED(entryResult) && SUCCEEDED(firstError))
		{
			firstError = entryResult;
		}
	}

	HRESULT directoryResult = FlApplicationDataDeleteOpenEntry(directoryHandle, (uint32_t)directoryInformation.dwFileAttributes);
	if (FAILED(directoryResult) && SUCCEEDED(firstError))
	{
		firstError = directoryResult;
	}
	FlApplicationDataCloseEntryHandle(directoryHandle);
	return firstError;
}

/*
	Deletes a directory and everything that it contains as FlDeleteDirectoryUtf16 documents.
	directoryPath is the path of the directory, which holds no null character and is not longer
	than FL_APPLICATION_DATA_MAX_PATH_LENGTH, and basePath is the current directory that a relative
	path is resolved against, or empty. pathBuffers is
	FL_APPLICATION_DATA_DELETE_DIRECTORY_BUFFER_COUNT temporary path buffers, which are page aligned
	and do not hold the base path.
*/
static HRESULT FlApplicationDataDeleteDirectoryWithPathBuffers(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath, _In_ size_t basePathLength, _In_reads_opt_(basePathLength) const WCHAR* basePath, _Pre_writable_size_(FL_APPLICATION_DATA_DELETE_DIRECTORY_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* pathBuffers)
{
	assert(directoryPath != NULL && pathBuffers != NULL);
	assert(directoryPathLength != 0 && directoryPathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);

	// The rename information begins at the beginning of a temporary path buffer, which is aligned
	// for any type. The normalized path of the directory is written directly to its FileName, which
	// is the first WCHAR of a path that continues after the end of the declared structure. The
	// buffer of the root directory of the volume is page aligned, so it later receives the entries
	// of the directories that are listed.
	WCHAR* volumeRootBuffer = pathBuffers;
	uint8_t* queryBuffer = (uint8_t*)(void*)pathBuffers;
	FILE_RENAME_INFO* renameInformation = (FILE_RENAME_INFO*)(void*)(pathBuffers + FL_APPLICATION_DATA_DELETE_DIRECTORY_RENAME_INFORMATION_OFFSET);
	WCHAR* path = (WCHAR*)(void*)((uint8_t*)renameInformation + offsetof(FILE_RENAME_INFO, FileName));
	WCHAR* entryPath = pathBuffers + FL_APPLICATION_DATA_DELETE_DIRECTORY_ENTRY_PATH_OFFSET;

	size_t pathLength = 0;
	HRESULT result = FlApplicationDataNormalizePath(directoryPathLength, directoryPath, basePathLength, basePath, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, path, &pathLength);
	assert(result != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
	if (FAILED(result))
	{
		return result;
	}

	// Every path that is given to the system has the extended-length prefix, so that every entry
	// is named exactly, also one whose name ends with a period or a space, and whatever the length
	// of its path is.
	result = FlApplicationDataAddExtendedPrefix(path, &pathLength);
	if (FAILED(result))
	{
		return result;
	}
	path[pathLength] = L'\0';

	// The root directory of a volume has no name to rename and can not be deleted. Any other
	// normalized path ends with the name of the directory.
	size_t volumeRootLength = 0;
	result = FlApplicationDataGetVolumeRootLength(pathLength, path, volumeRootBuffer, &volumeRootLength);
	if (FAILED(result))
	{
		return result;
	}
	if (pathLength == volumeRootLength)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_NAME);
	}
	size_t nameOffset = FlApplicationDataFileNameOffset(pathLength, path);
	assert(nameOffset >= volumeRootLength && nameOffset < pathLength);
	if (FL_RANDOM_FILE_NAME_LENGTH > FL_APPLICATION_DATA_MAX_PATH_LENGTH - nameOffset)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}

	// Every path of an entry must fit both before and after the rename, so the longer of the two
	// paths of the directory limits the paths of the entries.
	FlApplicationDataDirectoryList list;
	memset(&list, 0, sizeof(FlApplicationDataDirectoryList));
	size_t randomPathLength = nameOffset + FL_RANDOM_FILE_NAME_LENGTH;
	list.maxRootPathLength = (pathLength > randomPathLength) ? pathLength : randomPathLength;

	FlApplicationDataFileIdentity rootIdentity;
	uint32_t rootAttributes = 0;
	result = FlApplicationDataListDirectoryTree(pathLength, path, &list, queryBuffer, entryPath, &rootIdentity, &rootAttributes);

	// The path of the directory and the paths of its entries become longer with the random name when
	// the name of the directory is shorter. The longest of them must still be a path that the system
	// accepts, or the entries at the end of it could not be deleted after the rename. A path that is
	// not longer than the path of the directory, which the system has just accepted, needs no check.
	if (SUCCEEDED(result))
	{
		size_t longestPathLength = (list.entryCount != 0) ? (randomPathLength + 1 + list.maxRelativePathLength) : randomPathLength;
		if (longestPathLength > pathLength)
		{
			result = FlApplicationDataCheckPathLengthLimit(pathLength, path, longestPathLength, entryPath);
		}
	}

	if (SUCCEEDED(result))
	{
		result = FlApplicationDataDeleteListedDirectory(renameInformation, nameOffset, &list, &rootIdentity, rootAttributes, entryPath);
	}

	FlApplicationDataFreeDirectoryList(&list);
	return result;
}

HRESULT FlDeleteDirectoryUtf16(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath)
{
	if (directoryPath == NULL || directoryPathLength == 0)
	{
		return E_INVALIDARG;
	}
	if (directoryPathLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}
	if (FlApplicationDataPathHasNullCharacter(directoryPathLength, directoryPath))
	{
		return E_INVALIDARG;
	}

	// A relative path is resolved against the current directory, which is read into one more
	// temporary path buffer.
	WCHAR* pathBuffers = NULL;
	size_t basePathLength = 0;
	const WCHAR* basePath = NULL;
	HRESULT result = FlApplicationDataAllocatePathBuffersForPath(FL_APPLICATION_DATA_DELETE_DIRECTORY_BUFFER_COUNT, FlApplicationDataIsRelativePath(directoryPathLength, directoryPath), &pathBuffers, &basePathLength, &basePath);
	if (FAILED(result))
	{
		return result;
	}

	result = FlApplicationDataDeleteDirectoryWithPathBuffers(directoryPathLength, directoryPath, basePathLength, basePath, pathBuffers);
	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

HRESULT FlDeleteDirectoryUtf8(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const char* directoryPath)
{
	if (directoryPath == NULL || directoryPathLength == 0)
	{
		return E_INVALIDARG;
	}

	// The path is converted in the same temporary path buffers as the path of FlLoadFileUtf8: one
	// for the UTF-16 form of the path, and two that together hold the UTF-8 form that the UTF-16
	// path is converted back to.
	WCHAR* pathBuffers = FlApplicationDataAllocatePathBuffers(FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT + FL_APPLICATION_DATA_LOAD_FILE_ROUND_TRIP_BUFFER_COUNT);
	if (pathBuffers == NULL)
	{
		return E_OUTOFMEMORY;
	}

	WCHAR* utf16Path = pathBuffers;
	char* roundTripBuffer = (char*)(pathBuffers + (FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH));
	size_t utf16PathLength = 0;
	HRESULT result = FlApplicationDataConvertPathToUtf16(directoryPathLength, directoryPath, utf16Path, roundTripBuffer, &utf16PathLength);
	if (SUCCEEDED(result))
	{
		// A null character in the UTF-8 path is one in the UTF-16 path too, and
		// FlDeleteDirectoryUtf16 rejects it.
		result = FlDeleteDirectoryUtf16(utf16PathLength, utf16Path);
	}

	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

// ------------------------------------------------------------------------------------------------
// Directory listing
// ------------------------------------------------------------------------------------------------

// Number of temporary path buffers that listing a directory needs, in the order in which they are
// laid out: one for the root directory of the volume of the path and then the entries that listing
// a directory returns, one for the normalized path of the directory, and one for the path of the
// subdirectory that is opened.
#define FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT 3

// Offsets in WCHARs of the normalized path of the directory and of the path of a subdirectory in
// the temporary path buffers of listing a directory.
#define FL_APPLICATION_DATA_LIST_DIRECTORY_PATH_OFFSET FL_APPLICATION_DATA_PATH_BUFFER_LENGTH
#define FL_APPLICATION_DATA_LIST_DIRECTORY_ENTRY_PATH_OFFSET (2 * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH)

// Alignment that the buffer of an FlDirectoryEntryList needs, which is that of the pointers and the
// size_t values in it, as FlListDirectoryUtf16 documents.
#define FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT sizeof(void*)

FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT + FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT, FlApplicationDataListDirectoryBufferCountCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_IS_POWER_OF_2(FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT), FlApplicationDataDirectoryEntryListAlignmentCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(sizeof(size_t) == FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT, FlApplicationDataDirectoryEntryListSizeAlignmentCheck);
FL_APPLICATION_DATA_STATIC_ASSERT((sizeof(FlDirectoryEntry) % FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT) == 0, FlApplicationDataDirectoryEntrySizeCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(sizeof(FlDirectoryEntryList) == offsetof(FlDirectoryEntryList, entryList), FlApplicationDataDirectoryEntryListHeaderSizeCheck);

/*
	Lists everything that the directory at rootPath contains into the list of a directory, which
	must be empty, as FlListDirectoryUtf16 documents. rootPath is the normalized and null-terminated
	path with the extended-length prefix, and it is opened as it is, so a link that it names is
	followed. basePathLength is the length of the path that the paths of the entries are built on,
	which is the length of rootPath without the path separator at the end of the root directory of a
	volume. When isRecursive is not 0, every subdirectory is listed too, breadth first, and a
	subdirectory that no longer exists is left out. No handle is left open when the function returns.
	Returns HRESULT_FROM_WIN32(ERROR_DIRECTORY) if the path does not name a directory.
*/
static HRESULT FlApplicationDataListDirectoryContent(_In_z_ const WCHAR* rootPath, _In_ size_t basePathLength, _In_ int isRecursive, _Inout_ FlApplicationDataDirectoryList* list, _Out_writes_bytes_(FL_APPLICATION_DATA_DIRECTORY_QUERY_BUFFER_SIZE) uint8_t* queryBuffer, _Pre_writable_size_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* entryPath)
{
	assert(rootPath != NULL && list != NULL && queryBuffer != NULL && entryPath != NULL);
	assert(basePathLength != 0 && basePathLength <= list->maxRootPathLength && list->entryCount == 0);

	HANDLE directoryHandle = INVALID_HANDLE_VALUE;
	BY_HANDLE_FILE_INFORMATION directoryInformation;
	HRESULT result = FlApplicationDataOpenListedEntry(rootPath, FL_APPLICATION_DATA_LIST_DIRECTORY_ACCESS, FL_APPLICATION_DATA_SHARE_ALL, FL_APPLICATION_DATA_OPEN_LINK_TARGET_FLAGS, NULL, &directoryHandle, &directoryInformation);
	if (FAILED(result))
	{
		return result;
	}

	// The directory is listed also when it has a reparse point that the system did not follow, such
	// as that of a directory of a cloud file system, because the caller named it.
	if ((directoryInformation.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
	{
		result = FlApplicationDataListOpenDirectory(directoryHandle, FL_APPLICATION_DATA_ROOT_PARENT_INDEX, list, queryBuffer);
	}
	else
	{
		result = HRESULT_FROM_WIN32(ERROR_DIRECTORY);
	}
	FlApplicationDataCloseEntryHandle(directoryHandle);

	if (SUCCEEDED(result) && isRecursive)
	{
		result = FlApplicationDataListSubdirectories(basePathLength, rootPath, directoryInformation.dwVolumeSerialNumber, 1, list, queryBuffer, entryPath);
	}
	return result;
}

/*
	Writes the size in bytes of the FlDirectoryEntryList of the entries of the list of a directory to
	listSize: the structure, an FlDirectoryEntry for every entry, and the path of every entry, which
	is a path of basePathLength WCHARs, a path separator and the relative path of the entry. Returns
	HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW) if the size can not be represented in a size_t.
*/
static HRESULT FlApplicationDataGetDirectoryEntryListSize(_In_ const FlApplicationDataDirectoryList* list, _In_ size_t basePathLength, _Out_ size_t* listSize)
{
	assert(list != NULL && listSize != NULL && basePathLength <= list->maxRootPathLength);
	*listSize = 0;

	size_t size = offsetof(FlDirectoryEntryList, entryList);
	if (list->entryCount > (SIZE_MAX - size) / sizeof(FlDirectoryEntry))
	{
		return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
	}
	size += list->entryCount * sizeof(FlDirectoryEntry);

	for (size_t i = 0; i < list->entryCount; i++)
	{
		// The list holds only entries whose paths are not longer than
		// FL_APPLICATION_DATA_MAX_PATH_LENGTH, so the size of one path can not overflow.
		size_t pathLength = basePathLength + 1 + list->entries[i].relativePathLength;
		assert(pathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
		if (pathLength * sizeof(WCHAR) > SIZE_MAX - size)
		{
			return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
		}
		size += pathLength * sizeof(WCHAR);
	}

	*listSize = size;
	return S_OK;
}

/*
	Writes the FlDirectoryEntryList of the entries of the list of a directory to directoryEntryList,
	whose listSize bytes are the size that FlApplicationDataGetDirectoryEntryListSize computed, and
	which is aligned to FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT. The paths of the entries
	follow the array of entries, one after another, in the order of the entries, and each is the
	basePathLength WCHARs at basePath, a path separator and the relative path of the entry.
*/
static void FlApplicationDataWriteDirectoryEntryList(_In_ const FlApplicationDataDirectoryList* list, _In_ size_t basePathLength, _In_reads_(basePathLength) const WCHAR* basePath, _In_ size_t listSize, _Out_writes_bytes_(listSize) FlDirectoryEntryList* directoryEntryList)
{
	assert(list != NULL && basePath != NULL && directoryEntryList != NULL);
	assert(((uintptr_t)directoryEntryList & (FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT - 1)) == 0);
	assert(listSize >= offsetof(FlDirectoryEntryList, entryList) + (list->entryCount * sizeof(FlDirectoryEntry)));

	directoryEntryList->entryCount = list->entryCount;
	WCHAR* path = (WCHAR*)(void*)((uint8_t*)directoryEntryList + offsetof(FlDirectoryEntryList, entryList) + (list->entryCount * sizeof(FlDirectoryEntry)));
	for (size_t i = 0; i < list->entryCount; i++)
	{
		const FlApplicationDataDirectoryEntry* listEntry = &list->entries[i];
		size_t pathLength = basePathLength + 1 + listEntry->relativePathLength;
		memcpy(path, basePath, basePathLength * sizeof(WCHAR));
		path[basePathLength] = FL_APPLICATION_DATA_PATH_SEPARATOR;
		FlApplicationDataWriteRelativePath(list, i, path + basePathLength + 1);

		FlDirectoryEntry entry;
		entry.pathLength = pathLength;
		entry.path = path;
		entry.isDirectory = ((listEntry->fileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) ? TRUE : FALSE;
		directoryEntryList->entryList[i] = entry;
		path += pathLength;
	}
	assert((size_t)((uint8_t*)path - (uint8_t*)directoryEntryList) == listSize);
}

/*
	Lists the directory at directoryPath, as FlListDirectoryUtf16 documents, into the list of a
	directory, which must be empty and which the caller frees whatever the function returns.
	directoryPath holds no null character and is not longer than FL_APPLICATION_DATA_MAX_PATH_LENGTH,
	and currentDirectory is the current directory that a relative path is resolved against, or
	empty. pathBuffers is FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT temporary path buffers,
	which are page aligned and do not hold the current directory. On success, the normalized path of
	the directory with the extended-length prefix is at
	pathBuffers + FL_APPLICATION_DATA_LIST_DIRECTORY_PATH_OFFSET, the length of the path that the
	paths of the entries are built on is written to basePathLength, and the buffer at
	pathBuffers + FL_APPLICATION_DATA_LIST_DIRECTORY_ENTRY_PATH_OFFSET is no longer used.
*/
static HRESULT FlApplicationDataBuildDirectoryList(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath, _In_ size_t currentDirectoryLength, _In_reads_opt_(currentDirectoryLength) const WCHAR* currentDirectory, _In_ int isRecursive, _Pre_writable_size_(FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* pathBuffers, _Inout_ FlApplicationDataDirectoryList* list, _Out_ size_t* basePathLength)
{
	assert(directoryPath != NULL && pathBuffers != NULL && list != NULL && basePathLength != NULL);
	assert(directoryPathLength != 0 && directoryPathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	assert(list->entryCount == 0);
	*basePathLength = 0;

	// The buffer of the root directory of the volume is page aligned, so it later receives the
	// entries of the directories that are listed.
	WCHAR* volumeRootBuffer = pathBuffers;
	uint8_t* queryBuffer = (uint8_t*)(void*)pathBuffers;
	WCHAR* path = pathBuffers + FL_APPLICATION_DATA_LIST_DIRECTORY_PATH_OFFSET;
	WCHAR* entryPath = pathBuffers + FL_APPLICATION_DATA_LIST_DIRECTORY_ENTRY_PATH_OFFSET;

	// The path of the caller is read only here, when it is normalized. Nothing is written to the
	// buffer of the caller before the whole directory has been listed, so it may even hold the path.
	size_t pathLength = 0;
	HRESULT result = FlApplicationDataNormalizePath(directoryPathLength, directoryPath, currentDirectoryLength, currentDirectory, FL_APPLICATION_DATA_PATH_BUFFER_LENGTH, path, &pathLength);
	assert(result != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER));
	if (FAILED(result))
	{
		return result;
	}

	// Every path that is given to the system and every path of an entry has the extended-length
	// prefix, so that every entry is named exactly, also one whose name ends with a period or a
	// space, and whatever the length of its path is.
	result = FlApplicationDataAddExtendedPrefix(path, &pathLength);
	if (FAILED(result))
	{
		return result;
	}
	path[pathLength] = L'\0';

	// The path of the root directory of a volume ends with a path separator, which the paths of its
	// entries do not repeat. Any other normalized path ends with the name of the directory.
	size_t volumeRootLength = 0;
	result = FlApplicationDataGetVolumeRootLength(pathLength, path, volumeRootBuffer, &volumeRootLength);
	if (FAILED(result))
	{
		return result;
	}
	size_t rootPathLength = (pathLength == volumeRootLength) ? (pathLength - 1) : pathLength;
	assert(rootPathLength != 0 && !FlApplicationDataIsPathSeparator(path[rootPathLength - 1]));

	list->maxRootPathLength = rootPathLength;
	result = FlApplicationDataListDirectoryContent(path, rootPathLength, isRecursive, list, queryBuffer, entryPath);
	if (SUCCEEDED(result))
	{
		*basePathLength = rootPathLength;
	}
	return result;
}

/*
	Lists a directory into the buffer of the caller as FlListDirectoryUtf16 documents. directoryPath
	is the path of the directory, which holds no null character and is not longer than
	FL_APPLICATION_DATA_MAX_PATH_LENGTH, currentDirectory is the current directory that a relative
	path is resolved against, or empty, and the buffer of the caller has been validated as
	FlListDirectoryUtf16 requires. pathBuffers is FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT
	temporary path buffers, which are page aligned and do not hold the current directory. The size
	of the list is written to directoryEntryListSize when the function returns S_OK or
	HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), and 0 otherwise.
*/
static HRESULT FlApplicationDataListDirectoryWithPathBuffers(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath, _In_ size_t currentDirectoryLength, _In_reads_opt_(currentDirectoryLength) const WCHAR* currentDirectory, _In_ int isRecursive, _In_ size_t directoryEntryListBufferSize, _Out_writes_bytes_to_opt_(directoryEntryListBufferSize, *directoryEntryListSize) FlDirectoryEntryList* directoryEntryListBuffer, _Out_ size_t* directoryEntryListSize, _Pre_writable_size_(FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* pathBuffers)
{
	assert(directoryPath != NULL && directoryEntryListSize != NULL && pathBuffers != NULL);
	assert(directoryPathLength != 0 && directoryPathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	assert(directoryEntryListBufferSize == 0 || directoryEntryListBuffer != NULL);
	*directoryEntryListSize = 0;

	FlApplicationDataDirectoryList list;
	memset(&list, 0, sizeof(FlApplicationDataDirectoryList));
	size_t basePathLength = 0;
	HRESULT result = FlApplicationDataBuildDirectoryList(directoryPathLength, directoryPath, currentDirectoryLength, currentDirectory, isRecursive, pathBuffers, &list, &basePathLength);
	const WCHAR* basePath = pathBuffers + FL_APPLICATION_DATA_LIST_DIRECTORY_PATH_OFFSET;

	size_t listSize = 0;
	if (SUCCEEDED(result))
	{
		result = FlApplicationDataGetDirectoryEntryListSize(&list, basePathLength, &listSize);
	}
	if (SUCCEEDED(result))
	{
		if (listSize > directoryEntryListBufferSize)
		{
			result = HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
		}
		else
		{
			// Even an empty list takes the size of FlDirectoryEntryList, so the buffer that holds it
			// has a size that is not 0, which the caller has checked to come with a valid buffer.
			assert(directoryEntryListBuffer != NULL);
			FlApplicationDataWriteDirectoryEntryList(&list, basePathLength, basePath, listSize, directoryEntryListBuffer);
		}
		*directoryEntryListSize = listSize;
	}

	FlApplicationDataFreeDirectoryList(&list);
	return result;
}

HRESULT FlListDirectoryUtf16(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath, _In_ BOOL recursive, _In_ size_t directoryEntryListBufferSize, _Out_writes_bytes_to_opt_(directoryEntryListBufferSize, *directoryEntryListSize) FlDirectoryEntryList* directoryEntryListBuffer, _Out_ size_t* directoryEntryListSize)
{
	if (directoryEntryListSize == NULL)
	{
		return E_INVALIDARG;
	}
	*directoryEntryListSize = 0;
	if (directoryPath == NULL || directoryPathLength == 0)
	{
		return E_INVALIDARG;
	}
	if (directoryEntryListBufferSize != 0 && (directoryEntryListBuffer == NULL || ((uintptr_t)directoryEntryListBuffer & (FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT - 1)) != 0))
	{
		return E_INVALIDARG;
	}
	if (directoryPathLength > FL_APPLICATION_DATA_MAX_PATH_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}
	if (FlApplicationDataPathHasNullCharacter(directoryPathLength, directoryPath))
	{
		return E_INVALIDARG;
	}

	// A relative path is resolved against the current directory, which is read into one more
	// temporary path buffer.
	WCHAR* pathBuffers = NULL;
	size_t currentDirectoryLength = 0;
	const WCHAR* currentDirectory = NULL;
	HRESULT result = FlApplicationDataAllocatePathBuffersForPath(FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT, FlApplicationDataIsRelativePath(directoryPathLength, directoryPath), &pathBuffers, &currentDirectoryLength, &currentDirectory);
	if (FAILED(result))
	{
		return result;
	}

	result = FlApplicationDataListDirectoryWithPathBuffers(directoryPathLength, directoryPath, currentDirectoryLength, currentDirectory, recursive != FALSE, directoryEntryListBufferSize, directoryEntryListBuffer, directoryEntryListSize, pathBuffers);
	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

// Number of temporary path buffers that FlListDirectoryUtf8 needs: one for the UTF-16 form of the
// path, followed by the buffers of listing a directory, the first two of which hold the UTF-8 form
// that the UTF-16 path is converted back to until the listing begins. A relative path needs one
// more after them for the current directory.
#define FL_APPLICATION_DATA_LIST_DIRECTORY_UTF8_BUFFER_COUNT (FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT + FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT)

FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_LIST_DIRECTORY_UTF8_BUFFER_COUNT + FL_APPLICATION_DATA_CURRENT_DIRECTORY_BUFFER_COUNT <= FL_APPLICATION_DATA_MAX_PATH_BUFFER_COUNT, FlApplicationDataListDirectoryUtf8BufferCountCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(FL_APPLICATION_DATA_LOAD_FILE_ROUND_TRIP_BUFFER_COUNT <= FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT, FlApplicationDataListDirectoryUtf8RoundTripBufferCheck);
FL_APPLICATION_DATA_STATIC_ASSERT((sizeof(FlDirectoryEntryUtf8) % FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT) == 0, FlApplicationDataDirectoryEntryUtf8SizeCheck);
FL_APPLICATION_DATA_STATIC_ASSERT(sizeof(FlDirectoryEntryListUtf8) == offsetof(FlDirectoryEntryListUtf8, entryList), FlApplicationDataDirectoryEntryListUtf8HeaderSizeCheck);

/*
	Returns a non-zero value when the length WCHARs at text are valid UTF-16: every high surrogate
	is directly followed by a low surrogate, and every low surrogate directly follows a high
	surrogate.
*/
static int FlApplicationDataIsValidUtf16(_In_ size_t length, _In_reads_(length) const WCHAR* text)
{
	assert(text != NULL);

	size_t i = 0;
	while (i < length)
	{
		if (IS_HIGH_SURROGATE(text[i]))
		{
			if (i + 1 == length || !IS_LOW_SURROGATE(text[i + 1]))
			{
				return 0;
			}
			i += 2;
		}
		else if (IS_LOW_SURROGATE(text[i]))
		{
			return 0;
		}
		else
		{
			i++;
		}
	}
	return 1;
}

/*
	Writes the size in bytes of the FlDirectoryEntryListUtf8 of the entries of the list of a
	directory to listSize: the structure, an FlDirectoryEntryUtf8 for every entry, and the UTF-8
	form of the path of every entry. entryPath is a temporary path buffer whose first basePathLength
	WCHARs are the path that the paths of the entries are built on, followed by a path separator,
	and the UTF-16 path of every entry is built in it. Returns
	HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) if the path of an entry is not valid UTF-16, so
	that it has no UTF-8 form, and HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW) if the size can not
	be represented in a size_t.
*/
static HRESULT FlApplicationDataGetDirectoryEntryListSizeUtf8(_In_ const FlApplicationDataDirectoryList* list, _In_ size_t basePathLength, _Inout_updates_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* entryPath, _Out_ size_t* listSize)
{
	assert(list != NULL && entryPath != NULL && listSize != NULL && basePathLength <= list->maxRootPathLength);
	*listSize = 0;

	size_t size = offsetof(FlDirectoryEntryListUtf8, entryList);
	if (list->entryCount > (SIZE_MAX - size) / sizeof(FlDirectoryEntryUtf8))
	{
		return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
	}
	size += list->entryCount * sizeof(FlDirectoryEntryUtf8);

	for (size_t i = 0; i < list->entryCount; i++)
	{
		// The names of the path are separated by path separators, so no surrogate pair spans two of
		// them, and the whole path is valid UTF-16 exactly when every name in it is.
		size_t entryPathLength = FlApplicationDataBuildEntryPath(list, i, basePathLength, entryPath);
		if (!FlApplicationDataIsValidUtf16(entryPathLength, entryPath))
		{
			return HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION);
		}

		// The UTF-8 form of a path of a valid length is never longer than
		// FL_APPLICATION_DATA_MAX_UTF8_PATH_LENGTH, so its length can not overflow by itself.
		size_t pathLength = FlConvertUtf16ToUtf8(entryPathLength, entryPath, 0, NULL);
		assert(pathLength <= FL_APPLICATION_DATA_MAX_UTF8_PATH_LENGTH);
		if (pathLength > SIZE_MAX - size)
		{
			return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
		}
		size += pathLength;
	}

	*listSize = size;
	return S_OK;
}

/*
	Writes the FlDirectoryEntryListUtf8 of the entries of the list of a directory to
	directoryEntryList, whose listSize bytes are the size that
	FlApplicationDataGetDirectoryEntryListSizeUtf8 computed with the same list and entryPath, and
	which is aligned to FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT. The paths of the entries
	follow the array of entries, one after another, in the order of the entries, and each is the
	UTF-8 form of the UTF-16 path of the entry, which is built in entryPath.
*/
static void FlApplicationDataWriteDirectoryEntryListUtf8(_In_ const FlApplicationDataDirectoryList* list, _In_ size_t basePathLength, _Inout_updates_(FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* entryPath, _In_ size_t listSize, _Out_writes_bytes_(listSize) FlDirectoryEntryListUtf8* directoryEntryList)
{
	assert(list != NULL && entryPath != NULL && directoryEntryList != NULL);
	assert(((uintptr_t)directoryEntryList & (FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT - 1)) == 0);
	size_t pathsOffset = offsetof(FlDirectoryEntryListUtf8, entryList) + (list->entryCount * sizeof(FlDirectoryEntryUtf8));
	assert(listSize >= pathsOffset);

	directoryEntryList->entryCount = list->entryCount;
	char* path = (char*)directoryEntryList + pathsOffset;
	size_t remainingSize = listSize - pathsOffset;
	for (size_t i = 0; i < list->entryCount; i++)
	{
		const FlApplicationDataDirectoryEntry* listEntry = &list->entries[i];
		size_t entryPathLength = FlApplicationDataBuildEntryPath(list, i, basePathLength, entryPath);
		assert(FlApplicationDataIsValidUtf16(entryPathLength, entryPath));

		// The rest of the buffer holds exactly the UTF-8 paths that the size counted, so the path
		// fits, and the conversion writes nothing past the rest of the buffer in any case.
		size_t pathLength = FlConvertUtf16ToUtf8(entryPathLength, entryPath, remainingSize, path);
		assert(pathLength <= remainingSize);

		FlDirectoryEntryUtf8 entry;
		entry.pathLength = pathLength;
		entry.path = path;
		entry.isDirectory = ((listEntry->fileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) ? TRUE : FALSE;
		directoryEntryList->entryList[i] = entry;
		path += pathLength;
		remainingSize -= pathLength;
	}
	assert(remainingSize == 0);
}

/*
	Lists a directory into the buffer of the caller as FlListDirectoryUtf8 documents. directoryPath
	is the UTF-16 form of the path of the directory, which holds no null character and is not longer
	than FL_APPLICATION_DATA_MAX_PATH_LENGTH, currentDirectory is the current directory that a
	relative path is resolved against, or empty, and the buffer of the caller has been validated as
	FlListDirectoryUtf8 requires. pathBuffers is FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT
	temporary path buffers, which are page aligned and hold neither directoryPath nor the current
	directory. The size of the list is written to directoryEntryListSize when the function returns
	S_OK or HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), and 0 otherwise.
*/
static HRESULT FlApplicationDataListDirectoryUtf8WithPathBuffers(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath, _In_ size_t currentDirectoryLength, _In_reads_opt_(currentDirectoryLength) const WCHAR* currentDirectory, _In_ int isRecursive, _In_ size_t directoryEntryListBufferSize, _Out_writes_bytes_to_opt_(directoryEntryListBufferSize, *directoryEntryListSize) FlDirectoryEntryListUtf8* directoryEntryListBuffer, _Out_ size_t* directoryEntryListSize, _Pre_writable_size_(FL_APPLICATION_DATA_LIST_DIRECTORY_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH) WCHAR* pathBuffers)
{
	assert(directoryPath != NULL && directoryEntryListSize != NULL && pathBuffers != NULL);
	assert(directoryPathLength != 0 && directoryPathLength <= FL_APPLICATION_DATA_MAX_PATH_LENGTH);
	assert(directoryEntryListBufferSize == 0 || directoryEntryListBuffer != NULL);
	*directoryEntryListSize = 0;

	FlApplicationDataDirectoryList list;
	memset(&list, 0, sizeof(FlApplicationDataDirectoryList));
	size_t basePathLength = 0;
	HRESULT result = FlApplicationDataBuildDirectoryList(directoryPathLength, directoryPath, currentDirectoryLength, currentDirectory, isRecursive, pathBuffers, &list, &basePathLength);

	// The buffer of the path of a subdirectory is no longer used when the list is complete, so the
	// UTF-16 paths of the entries are built in it, on the path of the directory.
	WCHAR* entryPath = pathBuffers + FL_APPLICATION_DATA_LIST_DIRECTORY_ENTRY_PATH_OFFSET;
	size_t listSize = 0;
	if (SUCCEEDED(result))
	{
		memcpy(entryPath, pathBuffers + FL_APPLICATION_DATA_LIST_DIRECTORY_PATH_OFFSET, basePathLength * sizeof(WCHAR));
		entryPath[basePathLength] = FL_APPLICATION_DATA_PATH_SEPARATOR;
		result = FlApplicationDataGetDirectoryEntryListSizeUtf8(&list, basePathLength, entryPath, &listSize);
	}
	if (SUCCEEDED(result))
	{
		if (listSize > directoryEntryListBufferSize)
		{
			result = HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
		}
		else
		{
			// Even an empty list takes the size of FlDirectoryEntryListUtf8, so the buffer that holds
			// it has a size that is not 0, which the caller has checked to come with a valid buffer.
			assert(directoryEntryListBuffer != NULL);
			FlApplicationDataWriteDirectoryEntryListUtf8(&list, basePathLength, entryPath, listSize, directoryEntryListBuffer);
		}
		*directoryEntryListSize = listSize;
	}

	FlApplicationDataFreeDirectoryList(&list);
	return result;
}

HRESULT FlListDirectoryUtf8(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const char* directoryPath, _In_ BOOL recursive, _In_ size_t directoryEntryListBufferSize, _Out_writes_bytes_to_opt_(directoryEntryListBufferSize, *directoryEntryListSize) FlDirectoryEntryListUtf8* directoryEntryListBuffer, _Out_ size_t* directoryEntryListSize)
{
	if (directoryEntryListSize == NULL)
	{
		return E_INVALIDARG;
	}
	*directoryEntryListSize = 0;
	if (directoryPath == NULL || directoryPathLength == 0)
	{
		return E_INVALIDARG;
	}
	if (directoryEntryListBufferSize != 0 && (directoryEntryListBuffer == NULL || ((uintptr_t)directoryEntryListBuffer & (FL_APPLICATION_DATA_DIRECTORY_ENTRY_LIST_ALIGNMENT - 1)) != 0))
	{
		return E_INVALIDARG;
	}

	// No path of a valid length has a longer UTF-8 form. A null byte is the only UTF-8 sequence that
	// converts to a null character, so the path is checked for one before anything is allocated.
	if (directoryPathLength > FL_APPLICATION_DATA_MAX_UTF8_PATH_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE);
	}
	if (memchr(directoryPath, '\0', directoryPathLength) != NULL)
	{
		return E_INVALIDARG;
	}

	// The buffers are allocated before the path is converted to UTF-16, so whether the current
	// directory is read is decided from the UTF-8 form of the path. A relative path is resolved
	// against the current directory, which is read into one more temporary path buffer after the
	// others.
	WCHAR* pathBuffers = NULL;
	size_t currentDirectoryLength = 0;
	const WCHAR* currentDirectory = NULL;
	HRESULT result = FlApplicationDataAllocatePathBuffersForPath(FL_APPLICATION_DATA_LIST_DIRECTORY_UTF8_BUFFER_COUNT, FlApplicationDataMayBeRelativePathUtf8(directoryPathLength, directoryPath), &pathBuffers, &currentDirectoryLength, &currentDirectory);
	if (FAILED(result))
	{
		return result;
	}

	// The first buffer receives the UTF-16 form of the path. The buffers after it hold the UTF-8 form
	// that the path is converted back to, and after that they are the buffers of the listing.
	WCHAR* utf16Path = pathBuffers;
	WCHAR* listPathBuffers = pathBuffers + (FL_APPLICATION_DATA_LOAD_FILE_UTF16_PATH_BUFFER_COUNT * FL_APPLICATION_DATA_PATH_BUFFER_LENGTH);
	char* roundTripBuffer = (char*)listPathBuffers;
	size_t utf16PathLength = 0;
	result = FlApplicationDataConvertPathToUtf16(directoryPathLength, directoryPath, utf16Path, roundTripBuffer, &utf16PathLength);
	if (SUCCEEDED(result))
	{
		assert(utf16PathLength != 0 && !FlApplicationDataPathHasNullCharacter(utf16PathLength, utf16Path));

		// The current directory is used only for a path that is relative in its UTF-16 form, which is
		// the form that is normalized. Every such path may be relative in UTF-8 too, so it always has
		// the current directory.
		int isRelativePath = FlApplicationDataIsRelativePath(utf16PathLength, utf16Path);
		assert(!isRelativePath || currentDirectory != NULL);
		if (!isRelativePath)
		{
			currentDirectoryLength = 0;
			currentDirectory = NULL;
		}
		result = FlApplicationDataListDirectoryUtf8WithPathBuffers(utf16PathLength, utf16Path, currentDirectoryLength, currentDirectory, recursive != FALSE, directoryEntryListBufferSize, directoryEntryListBuffer, directoryEntryListSize, listPathBuffers);
	}

	FlApplicationDataFreePathBuffers(pathBuffers);
	return result;
}

#ifdef __cplusplus
}
#endif // __cplusplus
