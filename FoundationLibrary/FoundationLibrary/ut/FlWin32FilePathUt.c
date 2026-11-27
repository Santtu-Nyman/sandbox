/*
	Win32 file path unit tests by Santtu S. Nyman.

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

		Unit tests for FlWin32IsPathFullyQualified, FlWin32GetFullyQualifiedPath,
		FlWin32GetVolumeDirectoryPath and their UTF-8 counterparts.
*/

#define WIN32_LEAN_AND_MEAN
#include "FlUt.h"
#include "../include/FlWin32FilePath.h"
#include <stddef.h>
#include <string.h>
#include <wchar.h>

// Number of characters in a string literal, excluding the null terminator.
#define FL_WSTR_LEN(s) ((sizeof(s) / sizeof(WCHAR)) - 1)
#define FL_STR_LEN(s)  (sizeof(s) - 1)

static BOOL FlFilePathEqW(SIZE_T pathLength, const WCHAR* actualPath, const WCHAR* expected)
{
	SIZE_T expectedLength = wcslen(expected);
	if (pathLength != expectedLength)
		return FALSE;
	return pathLength == 0 || memcmp(actualPath, expected, pathLength * sizeof(WCHAR)) == 0;
}

static BOOL FlFilePathEq8(SIZE_T pathLength, const char* actualPath, const char* expected)
{
	SIZE_T expectedLength = strlen(expected);
	if (pathLength != expectedLength)
		return FALSE;
	return pathLength == 0 || memcmp(actualPath, expected, pathLength) == 0;
}

// Copies size bytes from data to the beginning of a page that directly follows a page that can not
// be accessed, so that reading anything before the copy faults instead of reading other memory.
// Writes the address of the allocation, which the caller frees with FlWin32FilePathUtFreeGuardedCopy,
// to block. Returns NULL on failure.
static void* FlWin32FilePathUtGuardedCopy(const void* data, size_t size, void** block)
{
	SYSTEM_INFO systemInfo;
	GetSystemInfo(&systemInfo);
	size_t pageSize = (size_t)systemInfo.dwPageSize;
	size_t dataPageCount = (size + pageSize - 1) / pageSize;
	*block = VirtualAlloc(NULL, (1 + dataPageCount + 1) * pageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	if (*block == NULL)
	{
		return NULL;
	}
	DWORD oldProtection = 0;
	if (!VirtualProtect(*block, pageSize, PAGE_NOACCESS, &oldProtection))
	{
		(void)VirtualFree(*block, 0, MEM_RELEASE);
		*block = NULL;
		return NULL;
	}
	void* copy = (unsigned char*)*block + pageSize;
	memcpy(copy, data, size);
	return copy;
}

// Frees an allocation of FlWin32FilePathUtGuardedCopy or FlWin32FilePathUtEndGuardedCopy. block may
// be NULL.
static void FlWin32FilePathUtFreeGuardedCopy(void* block)
{
	if (block != NULL)
	{
		(void)VirtualFree(block, 0, MEM_RELEASE);
	}
}

// Copies size bytes from data to the end of a page that directly precedes a page that can not be
// accessed, so that reading anything after the copy faults instead of reading other memory. size
// must not be zero. Writes the address of the allocation, which the caller frees with
// FlWin32FilePathUtFreeGuardedCopy, to block. Returns NULL on failure.
static void* FlWin32FilePathUtEndGuardedCopy(const void* data, size_t size, void** block)
{
	SYSTEM_INFO systemInfo;
	GetSystemInfo(&systemInfo);
	size_t pageSize = (size_t)systemInfo.dwPageSize;
	size_t dataPageCount = (size + pageSize - 1) / pageSize;
	*block = VirtualAlloc(NULL, (dataPageCount + 1) * pageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	if (*block == NULL)
	{
		return NULL;
	}
	unsigned char* guardPage = (unsigned char*)*block + (dataPageCount * pageSize);
	DWORD oldProtection = 0;
	if (!VirtualProtect(guardPage, pageSize, PAGE_NOACCESS, &oldProtection))
	{
		(void)VirtualFree(*block, 0, MEM_RELEASE);
		*block = NULL;
		return NULL;
	}
	void* copy = guardPage - size;
	memcpy(copy, data, size);
	return copy;
}

// Capacity in bytes of the buffers that hold the UTF-8 form of an ASCII test string. Every test
// string that is converted is shorter.
#define FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH 128

// Writes the UTF-8 form of a null-terminated ASCII UTF-16 string to utf8, which holds
// FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH bytes, null-terminates it and returns its length. An ASCII
// character is one byte in UTF-8. A string that does not fit is truncated.
static SIZE_T FlWin32FilePathUtAsciiToUtf8(const WCHAR* ascii, char* utf8)
{
	SIZE_T length = wcslen(ascii);
	if (length >= FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH)
	{
		length = FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH - 1;
	}
	for (SIZE_T i = 0; i < length; i++)
	{
		utf8[i] = (char)ascii[i];
	}
	utf8[length] = '\0';
	return length;
}

// One case of the tests of empty path components: a path, a base path, and the expected fully
// qualified path, or NULL when the path is expected to be rejected.
typedef struct FlWin32FilePathUtEmptyComponentCase
{
	const WCHAR* path;
	const WCHAR* basePath;
	const WCHAR* expected;
} FlWin32FilePathUtEmptyComponentCase;

static const FlWin32FilePathUtEmptyComponentCase FL_WIN32_FILE_PATH_UT_EMPTY_COMPONENT_CASES[] =
{
	{ L"C:\\foo\\\\", L"", L"C:\\foo" },
	{ L"C:\\foo\\\\\\", L"", L"C:\\foo" },
	{ L"C:\\foo\\\\.", L"", L"C:\\foo" },
	{ L"C:\\foo\\\\.\\", L"", L"C:\\foo" },
	{ L"C:\\\\foo", L"", L"C:\\foo" },
	{ L"C:\\foo\\\\bar", L"", L"C:\\foo\\bar" },
	{ L"C:\\\\", L"", L"C:\\" },
	{ L"C:\\\\..\\foo", L"", NULL },
	{ L"C:/foo//", L"", L"C:\\foo" },
	{ L"\\\\?\\C:\\foo\\\\", L"", L"C:\\foo" },
	{ L"\\\\server\\share\\foo\\\\", L"", L"\\\\server\\share\\foo" },
	{ L"\\\\server\\share\\\\foo", L"", L"\\\\server\\share\\foo" },
	{ L"foo\\\\bar", L"C:\\base", L"C:\\base\\foo\\bar" },
	{ L"foo\\\\", L"C:\\base\\\\", L"C:\\base\\foo" },
	{ L"foo", L"C:\\\\base", L"C:\\base\\foo" },
	{ L"..\\\\foo", L"C:\\base\\\\", L"C:\\foo" }
};

// ============================================================================
// FlWin32IsPathFullyQualified
// ============================================================================

// "C:\" is the drive root and is a valid fully-qualified path.
static void FlWin32FilePathUtIsFullyQualifiedDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_DriveRoot");
}

// Drive-letter path with one component.
static void FlWin32FilePathUtIsFullyQualifiedDriveSimple(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_DriveSimple");
}

// Drive-letter path several components deep.
static void FlWin32FilePathUtIsFullyQualifiedDriveDeep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\bar\\baz.txt";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_DriveDeep");
}

// "\\server\share\" is the UNC share root; it has no path components beyond the volume root.
static void FlWin32FilePathUtIsFullyQualifiedUncRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\server\\share\\";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_UncRoot");
}

// UNC path with path components below the share root.
static void FlWin32FilePathUtIsFullyQualifiedUncPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\server\\share\\folder\\file.txt";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_UncPath");
}

// Extended prefix "\\?\" with a drive-letter root.
static void FlWin32FilePathUtIsFullyQualifiedExtendedDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\C:\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_ExtendedDrive");
}

// Extended prefix "\\?\" with UNC share.
static void FlWin32FilePathUtIsFullyQualifiedExtendedUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\UNC\\server\\share\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_ExtendedUnc");
}

// NT namespace prefix "\??\" with a drive-letter root.
static void FlWin32FilePathUtIsFullyQualifiedNtNamespace(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\??\\C:\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_NtNamespace");
}

// Extended prefix "\\?\" with a volume GUID root.
static void FlWin32FilePathUtIsFullyQualifiedVolumeGuid(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_VolumeGuid");
}

// A relative path has no volume root and is therefore not fully qualified.
static void FlWin32FilePathUtIsNotFullyQualifiedRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"foo\\bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "IsNotFullyQualified_Relative");
}

// A root-relative path ("\foo") has no drive or UNC prefix and is not fully qualified.
static void FlWin32FilePathUtIsNotFullyQualifiedRootRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "IsNotFullyQualified_RootRelative");
}

// "C:foo" has a drive letter but no backslash separator, making it drive-relative.
static void FlWin32FilePathUtIsNotFullyQualifiedDriveRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "IsNotFullyQualified_DriveRelative");
}

// An empty path is not fully qualified.
static void FlWin32FilePathUtIsNotFullyQualifiedEmpty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_CHECK(FlWin32IsPathFullyQualified(0, L"") == FALSE, "IsNotFullyQualified_Empty");
}

// A double backslash inside the path body creates an empty component, which is invalid.
static void FlWin32FilePathUtIsNotFullyQualifiedEmptyComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\\\bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "IsNotFullyQualified_EmptyComponent");
}

// A UNC path with spaces and a long subdirectory is fully qualified.
static void FlWin32FilePathUtIsFullyQualifiedServerFilePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\example.com\\share name\\directory name\\01234567801234567890123456780123456789\\file name.dat";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_ServerFilePath");
}

// A non-C drive-letter path with a directory component and a file name is fully qualified.
static void FlWin32FilePathUtIsFullyQualifiedNonCDriveFilePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"E:\\directory\\file.dat";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_NonCDriveFilePath");
}

// A bare file name with no directory separators or drive letter is not fully qualified.
static void FlWin32FilePathUtIsNotFullyQualifiedSimpleFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"file.dat";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "IsNotFullyQualified_SimpleFileName");
}

// A drive-letter path with a directory component and a file name is fully qualified.
static void FlWin32FilePathUtIsFullyQualifiedSimpleFilePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\directory\\file.dat";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_SimpleFilePath");
}

// A path with a "." component is not fully qualified.
static void FlWin32FilePathUtIsNotFullyQualifiedDotComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\.\\bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "IsNotFullyQualified_DotComponent");
}

// A path with a ".." component is not fully qualified.
static void FlWin32FilePathUtIsNotFullyQualifiedDotDotComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\..\\bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "IsNotFullyQualified_DotDotComponent");
}

// A trailing separator creates an empty path component and is therefore not fully qualified.
static void FlWin32FilePathUtIsNotFullyQualifiedTrailingSep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\bar\\";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "IsNotFullyQualified_TrailingSep");
}

// Forward slashes are accepted as separators; a drive path using "/" is fully qualified.
static void FlWin32FilePathUtIsFullyQualifiedForwardSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:/foo/bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_ForwardSlash");
}

// A lowercase drive letter is still a valid drive letter.
static void FlWin32FilePathUtIsFullyQualifiedLowercaseDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"c:\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_LowercaseDrive");
}

// A path of exactly MAX_PATH - 1 characters (259) without an extended prefix is fully qualified.
static void FlWin32FilePathUtIsFullyQualifiedExactMaxPathMinus1(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR path[260];
	path[0] = L'C';
	path[1] = L':';
	path[2] = L'\\';
	for (size_t i = 3; i < 259; i++)
		path[i] = L'a';
	FL_UT_CHECK(FlWin32IsPathFullyQualified(259, path) == TRUE, "IsFullyQualified_ExactMaxPathMinus1");
}

// A path of exactly MAX_PATH characters (260) without an extended prefix exceeds the limit.
static void FlWin32FilePathUtIsNotFullyQualifiedExactMaxPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR path[261];
	path[0] = L'C';
	path[1] = L':';
	path[2] = L'\\';
	for (size_t i = 3; i < 260; i++)
		path[i] = L'a';
	FL_UT_CHECK(FlWin32IsPathFullyQualified(260, path) == FALSE, "IsNotFullyQualified_ExactMaxPath");
}

// An extended-prefix path exceeding MAX_PATH is fully qualified because the prefix bypasses the limit.
static void FlWin32FilePathUtIsFullyQualifiedExtendedPrefixLongPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR path[272];
	path[0] = L'\\'; path[1] = L'\\'; path[2] = L'?'; path[3] = L'\\';
	path[4] = L'C'; path[5] = L':'; path[6] = L'\\';
	for (size_t i = 7; i < 271; i++)
		path[i] = L'a';
	FL_UT_CHECK(FlWin32IsPathFullyQualified(271, path) == TRUE, "IsFullyQualified_ExtendedPrefixLongPath");
}

// The NT namespace prefix "\??\" is also valid for UNC paths.
static void FlWin32FilePathUtIsFullyQualifiedNtNamespaceUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\??\\UNC\\server\\share\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_NtNamespaceUnc");
}

// A UNC share root with no trailing separator is the same volume root as the one with it, so it is
// fully qualified.
static void FlWin32FilePathUtIsFullyQualifiedUncNoTrailingSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\server\\share";
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == TRUE, "IsFullyQualified_UncNoTrailingSlash");
}

// ============================================================================
// FlWin32IsPathFullyQualifiedUtf8
// ============================================================================

static void FlWin32FilePathUtIsFullyQualifiedUtf8DriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_DriveRoot");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8DriveSimple(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_DriveSimple");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8DriveDeep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\bar\\baz.txt";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_DriveDeep");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8UncRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\server\\share\\";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_UncRoot");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8UncPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\server\\share\\folder\\file.txt";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_UncPath");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8ExtendedDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\C:\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_ExtendedDrive");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8ExtendedUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\UNC\\server\\share\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_ExtendedUnc");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8NtNamespace(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\??\\C:\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_NtNamespace");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8VolumeGuid(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_VolumeGuid");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8Relative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "foo\\bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == FALSE, "IsNotFullyQualifiedUtf8_Relative");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8RootRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == FALSE, "IsNotFullyQualifiedUtf8_RootRelative");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8DriveRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == FALSE, "IsNotFullyQualifiedUtf8_DriveRelative");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8Empty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(0, "") == FALSE, "IsNotFullyQualifiedUtf8_Empty");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8EmptyComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\\\bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == FALSE, "IsNotFullyQualifiedUtf8_EmptyComponent");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8ServerFilePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\example.com\\share name\\directory name\\01234567801234567890123456780123456789\\file name.dat";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_ServerFilePath");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8NonCDriveFilePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "E:\\directory\\file.dat";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_NonCDriveFilePath");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8SimpleFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "file.dat";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == FALSE, "IsNotFullyQualifiedUtf8_SimpleFileName");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8SimpleFilePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\directory\\file.dat";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_SimpleFilePath");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8DotComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\.\\bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == FALSE, "IsNotFullyQualifiedUtf8_DotComponent");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8DotDotComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\..\\bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == FALSE, "IsNotFullyQualifiedUtf8_DotDotComponent");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8TrailingSep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\bar\\";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == FALSE, "IsNotFullyQualifiedUtf8_TrailingSep");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8ForwardSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:/foo/bar";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_ForwardSlash");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8LowercaseDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "c:\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_LowercaseDrive");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8ExactMaxPathMinus1(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char path[260];
	path[0] = 'C';
	path[1] = ':';
	path[2] = '\\';
	for (size_t i = 3; i < 259; i++)
		path[i] = 'a';
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(259, path) == TRUE, "IsFullyQualifiedUtf8_ExactMaxPathMinus1");
}

static void FlWin32FilePathUtIsNotFullyQualifiedUtf8ExactMaxPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char path[261];
	path[0] = 'C';
	path[1] = ':';
	path[2] = '\\';
	for (size_t i = 3; i < 260; i++)
		path[i] = 'a';
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(260, path) == FALSE, "IsNotFullyQualifiedUtf8_ExactMaxPath");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8ExtendedPrefixLongPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char path[272];
	path[0] = '\\'; path[1] = '\\'; path[2] = '?'; path[3] = '\\';
	path[4] = 'C'; path[5] = ':'; path[6] = '\\';
	for (size_t i = 7; i < 271; i++)
		path[i] = 'a';
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(271, path) == TRUE, "IsFullyQualifiedUtf8_ExtendedPrefixLongPath");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8NtNamespaceUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\??\\UNC\\server\\share\\foo";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_NtNamespaceUnc");
}

static void FlWin32FilePathUtIsFullyQualifiedUtf8UncNoTrailingSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\server\\share";
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(FL_STR_LEN(path), path) == TRUE, "IsFullyQualifiedUtf8_UncNoTrailingSlash");
}

// A UTF-8 path whose byte count is below MAX_PATH but whose UTF-16 length meets MAX_PATH is not fully qualified.
// U+00E9 (é) encodes as 2 UTF-8 bytes but 1 UTF-16 code unit, so 3 + 257*2 = 517 bytes encodes 260 UTF-16 units.
static void FlWin32FilePathUtIsNotFullyQualifiedUtf8MultiByteOverMaxPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char path[518];
	path[0] = 'C';
	path[1] = ':';
	path[2] = '\\';
	for (size_t i = 3; i < 517; i += 2)
	{
		path[i]     = (char)0xC3;
		path[i + 1] = (char)0xA9;
	}
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(517, path) == FALSE, "IsNotFullyQualifiedUtf8_MultiByteOverMaxPath");
}

// ============================================================================
// FlWin32GetFullyQualifiedPath
// ============================================================================

// A clean absolute drive path is returned unchanged.
static void FlWin32FilePathUtGetFullyQualifiedClean(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\foo\\bar"), "GetFullyQualified_Clean");
}

// A trailing separator is stripped from an absolute path.
static void FlWin32FilePathUtGetFullyQualifiedTrailingSep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\bar\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\foo\\bar"), "GetFullyQualified_TrailingSep");
}

// Repeated separators make empty components, which are dropped like "." components: at the end of
// the path, after the volume root, before a "." component, and in the base path. The path and the
// base path are each placed directly after memory that can not be read, so reading before either
// of them faults. FlWin32GetVolumeDirectoryPath agrees that ".." can not remove an empty component.
static void FlWin32FilePathUtGetFullyQualifiedEmptyComponents(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_EMPTY_COMPONENT_CASES) / sizeof(FL_WIN32_FILE_PATH_UT_EMPTY_COMPONENT_CASES[0]); i++)
	{
		const FlWin32FilePathUtEmptyComponentCase* testCase = &FL_WIN32_FILE_PATH_UT_EMPTY_COMPONENT_CASES[i];
		SIZE_T pathLength = wcslen(testCase->path);
		SIZE_T basePathLength = wcslen(testCase->basePath);
		void* pathBlock = NULL;
		void* basePathBlock = NULL;
		const WCHAR* path = (const WCHAR*)FlWin32FilePathUtGuardedCopy(testCase->path, (pathLength + 1) * sizeof(WCHAR), &pathBlock);
		const WCHAR* basePath = (const WCHAR*)FlWin32FilePathUtGuardedCopy(testCase->basePath, (basePathLength + 1) * sizeof(WCHAR), &basePathBlock);
		FL_UT_CHECK(path != NULL && basePath != NULL, "GetFullyQualified_EmptyComponentsAllocate");
		if (path != NULL && basePath != NULL)
		{
			WCHAR pathBuffer[MAX_PATH];
			SIZE_T result = FlWin32GetFullyQualifiedPath(pathLength, path, basePathLength, basePath, MAX_PATH, pathBuffer);
			if (testCase->expected != NULL)
			{
				FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, testCase->expected), "GetFullyQualified_EmptyComponents");
			}
			else
			{
				FL_UT_CHECK(result == 0, "GetFullyQualified_EmptyComponentsRejected");
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(pathBlock);
		FlWin32FilePathUtFreeGuardedCopy(basePathBlock);
	}

	static const WCHAR escapingPath[] = L"C:\\\\..\\foo";
	static const WCHAR innerEmptyPath[] = L"C:\\foo\\\\bar";
	WCHAR volumeBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(escapingPath), escapingPath, 0, L"", MAX_PATH, volumeBuffer) == 0, "GetFullyQualified_EmptyComponentsVolumeEscaping");
	SIZE_T volumeLength = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(innerEmptyPath), innerEmptyPath, 0, L"", MAX_PATH, volumeBuffer);
	FL_UT_CHECK(FlFilePathEqW(volumeLength, volumeBuffer, L"C:\\"), "GetFullyQualified_EmptyComponentsVolume");
}

// A "." component in an absolute path is removed.
static void FlWin32FilePathUtGetFullyQualifiedDotComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\.\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\foo\\bar"), "GetFullyQualified_DotComponent");
}

// A ".." component in an absolute path consumes the preceding component.
static void FlWin32FilePathUtGetFullyQualifiedDotDotComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\..\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\bar"), "GetFullyQualified_DotDotComponent");
}

// Forward slashes are accepted as separators and normalized to backslashes.
static void FlWin32FilePathUtGetFullyQualifiedForwardSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:/foo/bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\foo\\bar"), "GetFullyQualified_ForwardSlash");
}

// A UNC absolute path is returned with normalized separators.
static void FlWin32FilePathUtGetFullyQualifiedUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\server\\share\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"\\\\server\\share\\foo"), "GetFullyQualified_Unc");
}

// An extended prefix "\\?\" is removed when the result fits within MAX_PATH - 1 characters.
static void FlWin32FilePathUtGetFullyQualifiedRemoveExtendedPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\C:\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\foo"), "GetFullyQualified_RemoveExtendedPrefix");
}

// The NT namespace prefix "\??\" is removed when the result fits within MAX_PATH - 1 characters.
static void FlWin32FilePathUtGetFullyQualifiedRemoveNtPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\??\\C:\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\foo"), "GetFullyQualified_RemoveNtPrefix");
}

// When path is absolute, basePath is ignored.
static void FlWin32FilePathUtGetFullyQualifiedAbsoluteIgnoresBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"D:\\foo";
	static const WCHAR base[] = L"C:\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"D:\\foo"), "GetFullyQualified_AbsoluteIgnoresBase");
}

// A relative path is appended to the base path.
static void FlWin32FilePathUtGetFullyQualifiedRelativeToBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"foo\\bar";
	static const WCHAR base[] = L"C:\\baz";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\baz\\foo\\bar"), "GetFullyQualified_RelativeToBase");
}

// ".." in a relative path consumes a component from the base path.
static void FlWin32FilePathUtGetFullyQualifiedRelativeDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..\\foo";
	static const WCHAR base[] = L"C:\\baz\\qux";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\baz\\foo"), "GetFullyQualified_RelativeDotDot");
}

// A lone "." relative path resolves to the base path itself.
static void FlWin32FilePathUtGetFullyQualifiedRelativeDotOnly(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L".";
	static const WCHAR base[] = L"C:\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\foo"), "GetFullyQualified_RelativeDotOnly");
}

// When the buffer is too small no data is written and the required size is returned.
// A subsequent call with a sufficient buffer succeeds and produces the correct result.
static void FlWin32FilePathUtGetFullyQualifiedBufferSizing(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T needed = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", 0, pathBuffer);
	FL_UT_CHECK(needed > 0, "GetFullyQualified_BufferSizing_NeededSize");
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == needed && FlFilePathEqW(result, pathBuffer, L"C:\\foo\\bar"), "GetFullyQualified_BufferSizing_Success");
}

// Both path and basePath empty returns 0.
static void FlWin32FilePathUtGetFullyQualifiedBothEmpty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(0, L"", 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_BothEmpty");
}

// A relative path with an empty base path returns 0.
static void FlWin32FilePathUtGetFullyQualifiedRelativeEmptyBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_RelativeEmptyBase");
}

// A ".." that would navigate above the volume root returns 0.
static void FlWin32FilePathUtGetFullyQualifiedDotDotAboveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\..";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_DotDotAboveRoot");
}

// An absolute path with the extended prefix "\\?\" that fits within MAX_PATH - 1 characters has the prefix stripped.
static void FlWin32FilePathUtGetFullyQualifiedRemoveExtraExtendedPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\C:\\aaa";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\aaa"), "GetFullyQualified_RemoveExtraExtendedPrefix");
}

// Navigating five levels above a deep extended-prefix basePath produces a result short enough to drop the prefix.
static void FlWin32FilePathUtGetFullyQualifiedRemoveExtendedPrefixRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..\\..\\..\\..\\..";
	static const WCHAR base[] = L"\\\\?\\C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddd\\eeeeeeeeeeeee\\fffffffff";
	WCHAR pathBuffer[512];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, 512, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), "GetFullyQualified_RemoveExtendedPrefixRelative");
}

// A long absolute path that exceeds MAX_PATH - 1 characters receives the extended prefix "\\?\".
static void FlWin32FilePathUtGetFullyQualifiedAddExtendedPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddd";
	static const WCHAR expected[] = L"\\\\?\\C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddd";
	WCHAR pathBuffer[512];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", 512, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_AddExtendedPrefix");
}

// A relative path that, when appended to basePath, exceeds MAX_PATH - 1 characters receives the extended prefix "\\?\".
static void FlWin32FilePathUtGetFullyQualifiedAddExtendedPrefixRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"ddddddddddddddddddddddddddddddddddddddddddddd";
	static const WCHAR base[] = L"C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
	static const WCHAR expected[] = L"\\\\?\\C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddd";
	WCHAR pathBuffer[512];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, 512, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_AddExtendedPrefixRelative");
}

// A relative path that, when appended to a UNC basePath, exceeds MAX_PATH - 1 characters receives the "\\?\UNC\" extended prefix.
static void FlWin32FilePathUtGetFullyQualifiedAddExtendedPrefixUncRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"ddddddddddddddddddddddddddddddddddddddddddddddddddddddd\\eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee\\ffffffffffffffffffffffff";
	static const WCHAR base[] = L"\\\\server name\\share name\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccc";
	static const WCHAR expected[] = L"\\\\?\\UNC\\server name\\share name\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddddddddddddd\\eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee\\ffffffffffffffffffffffff";
	WCHAR pathBuffer[512];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, 512, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_AddExtendedPrefixUncRelative");
}

// A bare file name relative to a non-C drive base resolves to base\file.
static void FlWin32FilePathUtGetFullyQualifiedNonCDriveRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"file.dat";
	static const WCHAR base[] = L"E:\\directory";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"E:\\directory\\file.dat"), "GetFullyQualified_NonCDriveRelativeFileName");
}

// A bare file name relative to a deep UNC base resolves to base\file, preserving spaces.
static void FlWin32FilePathUtGetFullyQualifiedServerRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"file name.dat";
	static const WCHAR base[] = L"\\\\example.com\\share name\\directory name\\01234567801234567890123456780123456789";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"\\\\example.com\\share name\\directory name\\01234567801234567890123456780123456789\\file name.dat"), "GetFullyQualified_ServerRelativeFileName");
}

// A relative path combined with a base path that has a trailing separator resolves correctly.
static void FlWin32FilePathUtGetFullyQualifiedBaseTrailingSep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"directory B\\file.dat";
	static const WCHAR base[] = L"D:\\directory A\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"D:\\directory A\\directory B\\file.dat"), "GetFullyQualified_BaseTrailingSep");
}

// ".." in a relative path navigates one level above the base directory.
static void FlWin32FilePathUtGetFullyQualifiedBackFromBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..\\file.dat";
	static const WCHAR base[] = L"E:\\directory";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"E:\\file.dat"), "GetFullyQualified_BackFromBase");
}

// ".." in a relative path navigates one level above the base directory when basePath ends with a "." component.
static void FlWin32FilePathUtGetFullyQualifiedBackFromBaseDotSuffix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..\\file.dat";
	static const WCHAR base[] = L"E:\\directory\\.";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"E:\\file.dat"), "GetFullyQualified_BackFromBaseDotSuffix");
}

// A bare file name relative to a base directory resolves to base\file.
static void FlWin32FilePathUtGetFullyQualifiedSimpleRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"file.dat";
	static const WCHAR base[] = L"C:\\directory";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\directory\\file.dat"), "GetFullyQualified_SimpleRelativeFileName");
}

// The drive root "C:\" resolves to itself.
static void FlWin32FilePathUtGetFullyQualifiedDriveRootAsPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetFullyQualified_DriveRootAsPath");
}

// A lone ".." relative to a one-level-deep base resolves to the drive root.
static void FlWin32FilePathUtGetFullyQualifiedDotDotToDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..";
	static const WCHAR base[] = L"C:\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetFullyQualified_DotDotToDriveRoot");
}

// A ".." relative to the drive root itself navigates above the root and returns 0.
static void FlWin32FilePathUtGetFullyQualifiedDotDotAboveDriveRootRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..";
	static const WCHAR base[] = L"C:\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_DotDotAboveDriveRootRelative");
}

// Multiple ".." components in an absolute path collapse back to the drive root.
static void FlWin32FilePathUtGetFullyQualifiedMultipleDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\bar\\..\\..";;
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetFullyQualified_MultipleDotDot");
}

// An extended-prefix UNC path short enough to fit within MAX_PATH - 1 has "\\?\UNC\" replaced by "\\".
static void FlWin32FilePathUtGetFullyQualifiedRemoveExtendedPrefixUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\UNC\\server\\share\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"\\\\server\\share\\foo"), "GetFullyQualified_RemoveExtendedPrefixUnc");
}

// A volume GUID path is returned with its "\\?\" prefix intact because the GUID form requires it.
static void FlWin32FilePathUtGetFullyQualifiedVolumeGuid(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo";
	static const WCHAR expected[] = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_VolumeGuid");
}

// A relative path with a base that uses forward slashes resolves correctly.
static void FlWin32FilePathUtGetFullyQualifiedForwardSlashBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"file.dat";
	static const WCHAR base[] = L"C:/directory";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\directory\\file.dat"), "GetFullyQualified_ForwardSlashBase");
}

// A relative path starting with ".\" resolves the "." to base and appends the child component.
static void FlWin32FilePathUtGetFullyQualifiedRelativeDotSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L".\\foo";
	static const WCHAR base[] = L"C:\\base";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\base\\foo"), "GetFullyQualified_RelativeDotSlash");
}

// A result of exactly MAX_PATH - 1 characters (259) is returned without the "\\?\" extended prefix.
static void FlWin32FilePathUtGetFullyQualifiedExactlyMaxPathMinus1(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR path[260];
	WCHAR expected[260];
	path[0] = L'C'; path[1] = L':'; path[2] = L'\\';
	expected[0] = L'C'; expected[1] = L':'; expected[2] = L'\\';
	for (size_t i = 3; i < 259; i++)
	{
		path[i]     = L'a';
		expected[i] = L'a';
	}
	expected[259] = L'\0';
	WCHAR pathBuffer[520];
	SIZE_T result = FlWin32GetFullyQualifiedPath(259, path, 0, L"", 520, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_ExactlyMaxPathMinus1");
}

// A result of exactly MAX_PATH characters (260) is returned with the "\\?\" extended prefix prepended.
static void FlWin32FilePathUtGetFullyQualifiedExactlyMaxPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR path[261];
	WCHAR expected[265];
	path[0] = L'C'; path[1] = L':'; path[2] = L'\\';
	for (size_t i = 3; i < 260; i++)
		path[i] = L'a';
	expected[0] = L'\\'; expected[1] = L'\\'; expected[2] = L'?'; expected[3] = L'\\';
	expected[4] = L'C'; expected[5] = L':'; expected[6] = L'\\';
	for (size_t i = 7; i < 264; i++)
		expected[i] = L'a';
	expected[264] = L'\0';
	WCHAR pathBuffer[520];
	SIZE_T result = FlWin32GetFullyQualifiedPath(260, path, 0, L"", 520, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_ExactlyMaxPath");
}

// ============================================================================
// FlWin32GetFullyQualifiedPathUtf8
// ============================================================================

static void FlWin32FilePathUtGetFullyQualifiedUtf8Clean(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\foo\\bar"), "GetFullyQualifiedUtf8_Clean");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8TrailingSep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\bar\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\foo\\bar"), "GetFullyQualifiedUtf8_TrailingSep");
}

// The UTF-8 counterpart of FlWin32FilePathUtGetFullyQualifiedEmptyComponents, with the same cases.
static void FlWin32FilePathUtGetFullyQualifiedUtf8EmptyComponents(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_EMPTY_COMPONENT_CASES) / sizeof(FL_WIN32_FILE_PATH_UT_EMPTY_COMPONENT_CASES[0]); i++)
	{
		const FlWin32FilePathUtEmptyComponentCase* testCase = &FL_WIN32_FILE_PATH_UT_EMPTY_COMPONENT_CASES[i];

		// The cases are ASCII, so each WCHAR becomes one byte.
		char pathUtf8[MAX_PATH];
		char basePathUtf8[MAX_PATH];
		char expectedUtf8[MAX_PATH];
		SIZE_T pathLength = wcslen(testCase->path);
		SIZE_T basePathLength = wcslen(testCase->basePath);
		SIZE_T expectedLength = (testCase->expected != NULL) ? wcslen(testCase->expected) : 0;
		for (SIZE_T j = 0; j <= pathLength; j++)
		{
			pathUtf8[j] = (char)testCase->path[j];
		}
		for (SIZE_T j = 0; j <= basePathLength; j++)
		{
			basePathUtf8[j] = (char)testCase->basePath[j];
		}
		for (SIZE_T j = 0; testCase->expected != NULL && j <= expectedLength; j++)
		{
			expectedUtf8[j] = (char)testCase->expected[j];
		}

		void* pathBlock = NULL;
		void* basePathBlock = NULL;
		const char* path = (const char*)FlWin32FilePathUtGuardedCopy(pathUtf8, pathLength + 1, &pathBlock);
		const char* basePath = (const char*)FlWin32FilePathUtGuardedCopy(basePathUtf8, basePathLength + 1, &basePathBlock);
		FL_UT_CHECK(path != NULL && basePath != NULL, "GetFullyQualifiedUtf8_EmptyComponentsAllocate");
		if (path != NULL && basePath != NULL)
		{
			char pathBuffer[MAX_PATH];
			SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(pathLength, path, basePathLength, basePath, MAX_PATH, pathBuffer);
			if (testCase->expected != NULL)
			{
				FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedUtf8), "GetFullyQualifiedUtf8_EmptyComponents");
			}
			else
			{
				FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_EmptyComponentsRejected");
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(pathBlock);
		FlWin32FilePathUtFreeGuardedCopy(basePathBlock);
	}

	static const char escapingPath[] = "C:\\\\..\\foo";
	static const char innerEmptyPath[] = "C:\\foo\\\\bar";
	char volumeBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(escapingPath), escapingPath, 0, "", MAX_PATH, volumeBuffer) == 0, "GetFullyQualifiedUtf8_EmptyComponentsVolumeEscaping");
	SIZE_T volumeLength = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(innerEmptyPath), innerEmptyPath, 0, "", MAX_PATH, volumeBuffer);
	FL_UT_CHECK(FlFilePathEq8(volumeLength, volumeBuffer, "C:\\"), "GetFullyQualifiedUtf8_EmptyComponentsVolume");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8DotComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\.\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\foo\\bar"), "GetFullyQualifiedUtf8_DotComponent");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8DotDotComponent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\..\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\bar"), "GetFullyQualifiedUtf8_DotDotComponent");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8ForwardSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:/foo/bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\foo\\bar"), "GetFullyQualifiedUtf8_ForwardSlash");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RemoveExtendedPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\C:\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\foo"), "GetFullyQualifiedUtf8_RemoveExtendedPrefix");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RemoveNtPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\??\\C:\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\foo"), "GetFullyQualifiedUtf8_RemoveNtPrefix");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8Unc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\server\\share\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "\\\\server\\share\\foo"), "GetFullyQualifiedUtf8_Unc");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteIgnoresBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "D:\\foo";
	static const char base[] = "C:\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "D:\\foo"), "GetFullyQualifiedUtf8_AbsoluteIgnoresBase");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeToBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "foo\\bar";
	static const char base[] = "C:\\baz";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\baz\\foo\\bar"), "GetFullyQualifiedUtf8_RelativeToBase");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..\\foo";
	static const char base[] = "C:\\baz\\qux";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\baz\\foo"), "GetFullyQualifiedUtf8_RelativeDotDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotOnly(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = ".";
	static const char base[] = "C:\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\foo"), "GetFullyQualifiedUtf8_RelativeDotOnly");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8BufferSizing(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T needed = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", 0, pathBuffer);
	FL_UT_CHECK(needed > 0, "GetFullyQualifiedUtf8_BufferSizing_NeededSize");
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == needed && FlFilePathEq8(result, pathBuffer, "C:\\foo\\bar"), "GetFullyQualifiedUtf8_BufferSizing_Success");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8BothEmpty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(0, "", 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_BothEmpty");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeEmptyBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_RelativeEmptyBase");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8DotDotAboveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\..";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_DotDotAboveRoot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RemoveExtraExtendedPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\C:\\aaa";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\aaa"), "GetFullyQualifiedUtf8_RemoveExtraExtendedPrefix");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RemoveExtendedPrefixRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..\\..\\..\\..\\..";
	static const char base[] = "\\\\?\\C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddd\\eeeeeeeeeeeee\\fffffffff";
	char pathBuffer[512];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, 512, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), "GetFullyQualifiedUtf8_RemoveExtendedPrefixRelative");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AddExtendedPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddd";
	static const char expected[] = "\\\\?\\C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddd";
	char pathBuffer[512];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", 512, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_AddExtendedPrefix");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AddExtendedPrefixRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "ddddddddddddddddddddddddddddddddddddddddddddd";
	static const char base[] = "C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
	static const char expected[] = "\\\\?\\C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddd";
	char pathBuffer[512];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, 512, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_AddExtendedPrefixRelative");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AddExtendedPrefixUncRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "ddddddddddddddddddddddddddddddddddddddddddddddddddddddd\\eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee\\ffffffffffffffffffffffff";
	static const char base[] = "\\\\server name\\share name\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccc";
	static const char expected[] = "\\\\?\\UNC\\server name\\share name\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccc\\ddddddddddddddddddddddddddddddddddddddddddddddddddddddd\\eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee\\ffffffffffffffffffffffff";
	char pathBuffer[512];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, 512, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_AddExtendedPrefixUncRelative");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8NonCDriveRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "file.dat";
	static const char base[] = "E:\\directory";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "E:\\directory\\file.dat"), "GetFullyQualifiedUtf8_NonCDriveRelativeFileName");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8ServerRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "file name.dat";
	static const char base[] = "\\\\example.com\\share name\\directory name\\01234567801234567890123456780123456789";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "\\\\example.com\\share name\\directory name\\01234567801234567890123456780123456789\\file name.dat"), "GetFullyQualifiedUtf8_ServerRelativeFileName");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8BaseTrailingSep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "directory B\\file.dat";
	static const char base[] = "D:\\directory A\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "D:\\directory A\\directory B\\file.dat"), "GetFullyQualifiedUtf8_BaseTrailingSep");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8BackFromBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..\\file.dat";
	static const char base[] = "E:\\directory";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "E:\\file.dat"), "GetFullyQualifiedUtf8_BackFromBase");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8BackFromBaseDotSuffix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..\\file.dat";
	static const char base[] = "E:\\directory\\.";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "E:\\file.dat"), "GetFullyQualifiedUtf8_BackFromBaseDotSuffix");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8SimpleRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "file.dat";
	static const char base[] = "C:\\directory";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\directory\\file.dat"), "GetFullyQualifiedUtf8_SimpleRelativeFileName");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8DriveRootAsPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetFullyQualifiedUtf8_DriveRootAsPath");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8DotDotToDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..";
	static const char base[] = "C:\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetFullyQualifiedUtf8_DotDotToDriveRoot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8DotDotAboveDriveRootRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..";
	static const char base[] = "C:\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_DotDotAboveDriveRootRelative");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8MultipleDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\bar\\..\\..";;
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetFullyQualifiedUtf8_MultipleDotDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RemoveExtendedPrefixUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\UNC\\server\\share\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "\\\\server\\share\\foo"), "GetFullyQualifiedUtf8_RemoveExtendedPrefixUnc");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8VolumeGuid(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo";
	static const char expected[] = "\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_VolumeGuid");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8ForwardSlashBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "file.dat";
	static const char base[] = "C:/directory";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\directory\\file.dat"), "GetFullyQualifiedUtf8_ForwardSlashBase");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = ".\\foo";
	static const char base[] = "C:\\base";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\base\\foo"), "GetFullyQualifiedUtf8_RelativeDotSlash");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8ExactlyMaxPathMinus1(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char path[260];
	char expected[260];
	path[0] = 'C'; path[1] = ':'; path[2] = '\\';
	expected[0] = 'C'; expected[1] = ':'; expected[2] = '\\';
	for (size_t i = 3; i < 259; i++)
	{
		path[i]     = 'a';
		expected[i] = 'a';
	}
	expected[259] = '\0';
	char pathBuffer[520];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(259, path, 0, "", 520, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_ExactlyMaxPathMinus1");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8ExactlyMaxPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char path[261];
	char expected[265];
	path[0] = 'C'; path[1] = ':'; path[2] = '\\';
	for (size_t i = 3; i < 260; i++)
		path[i] = 'a';
	expected[0] = '\\'; expected[1] = '\\'; expected[2] = '?'; expected[3] = '\\';
	expected[4] = 'C'; expected[5] = ':'; expected[6] = '\\';
	for (size_t i = 7; i < 264; i++)
		expected[i] = 'a';
	expected[264] = '\0';
	char pathBuffer[520];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(260, path, 0, "", 520, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_ExactlyMaxPath");
}

// ============================================================================
// FlWin32GetVolumeDirectoryPath
// ============================================================================

// A drive-letter path yields the three-character drive root.
static void FlWin32FilePathUtGetVolumeDirectoryDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetVolumeDirectory_Drive");
}

// Passing the drive root itself yields the same drive root.
static void FlWin32FilePathUtGetVolumeDirectoryDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetVolumeDirectory_DriveRoot");
}

// A UNC path yields the share root "\\server\share\".
static void FlWin32FilePathUtGetVolumeDirectoryUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\server\\share\\foo\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"\\\\server\\share\\"), "GetVolumeDirectory_Unc");
}

// An extended-prefix UNC path yields the plain share root (prefix removed for short paths).
static void FlWin32FilePathUtGetVolumeDirectoryExtendedUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\UNC\\server\\share\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"\\\\server\\share\\"), "GetVolumeDirectory_ExtendedUnc");
}

// The extended prefix "\\?\" is removed when the result fits within MAX_PATH - 1 characters.
static void FlWin32FilePathUtGetVolumeDirectoryRemoveExtendedPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\C:\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetVolumeDirectory_RemoveExtendedPrefix");
}

// When path is relative the volume is taken from basePath.
static void FlWin32FilePathUtGetVolumeDirectoryFromBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"foo\\bar";
	static const WCHAR base[] = L"C:\\baz";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetVolumeDirectory_FromBase");
}

// Both path and basePath empty returns 0.
static void FlWin32FilePathUtGetVolumeDirectoryBothEmpty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(0, L"", 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectory_BothEmpty");
}

// A relative path with no base returns 0.
static void FlWin32FilePathUtGetVolumeDirectoryRelativeNoBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"foo\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectory_RelativeNoBase");
}

// When the buffer is too small no data is written and the required size is returned.
static void FlWin32FilePathUtGetVolumeDirectoryBufferSizing(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\foo\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T needed = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", 0, pathBuffer);
	FL_UT_CHECK(needed > 0, "GetVolumeDirectory_BufferSizing_NeededSize");
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == needed && FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetVolumeDirectory_BufferSizing_Success");
}

// A relative path appended to a long basePath yields the short volume root without an extended prefix.
static void FlWin32FilePathUtGetVolumeDirectoryExtendedPrefixRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"ddddddddddddddddddddddddddddddddddddddddddddd";
	static const WCHAR base[] = L"C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetVolumeDirectory_ExtendedPrefixRelative");
}

// A bare file name relative to a non-C drive base yields the volume root of the base.
static void FlWin32FilePathUtGetVolumeDirectoryNonCDriveRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"file.dat";
	static const WCHAR base[] = L"E:\\directory";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"E:\\"), "GetVolumeDirectory_NonCDriveRelativeFileName");
}

// An absolute path on a different drive than basePath yields the volume root of path, not basePath.
static void FlWin32FilePathUtGetVolumeDirectoryOtherDriveAbsolutePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"Z:\\file.dat";
	static const WCHAR base[] = L"E:\\directory";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"Z:\\"), "GetVolumeDirectory_OtherDriveAbsolutePath");
}

// A bare file name relative to a deep UNC base yields the UNC share root.
static void FlWin32FilePathUtGetVolumeDirectoryServerRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"file name.dat";
	static const WCHAR base[] = L"\\\\example.com\\share name\\directory name\\01234567801234567890123456780123456789";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"\\\\example.com\\share name\\"), "GetVolumeDirectory_ServerRelativeFileName");
}

// A relative path combined with a base path that has a trailing separator yields the correct volume root.
static void FlWin32FilePathUtGetVolumeDirectoryBaseTrailingSep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"directory B\\file.dat";
	static const WCHAR base[] = L"D:\\directory A\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"D:\\"), "GetVolumeDirectory_BaseTrailingSep");
}

// ".." in a relative path navigates above the base directory; volume root is still determined from basePath.
static void FlWin32FilePathUtGetVolumeDirectoryBackFromBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..\\file.dat";
	static const WCHAR base[] = L"E:\\directory";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"E:\\"), "GetVolumeDirectory_BackFromBase");
}

// Same as above but basePath ends with a "." component.
static void FlWin32FilePathUtGetVolumeDirectoryBackFromBaseDotSuffix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..\\file.dat";
	static const WCHAR base[] = L"E:\\directory\\.";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"E:\\"), "GetVolumeDirectory_BackFromBaseDotSuffix");
}

// A bare file name relative to a base directory yields the volume root of the base.
static void FlWin32FilePathUtGetVolumeDirectorySimpleRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"file.dat";
	static const WCHAR base[] = L"C:\\directory";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetVolumeDirectory_SimpleRelativeFileName");
}

// The NT namespace prefix "\??\" is stripped; the drive volume root is returned.
static void FlWin32FilePathUtGetVolumeDirectoryNtNamespace(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\??\\C:\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetVolumeDirectory_NtNamespace");
}

// A volume GUID path yields the GUID volume root, which retains the "\\?\" prefix.
static void FlWin32FilePathUtGetVolumeDirectoryVolumeGuid(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo";
	static const WCHAR expected[] = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetVolumeDirectory_VolumeGuid");
}

// A drive-relative path such as "C:foo" has no recognized absolute volume root and returns 0.
static void FlWin32FilePathUtGetVolumeDirectoryDriveRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectory_DriveRelative");
}

// A path using forward slashes yields the normalized drive volume root.
static void FlWin32FilePathUtGetVolumeDirectoryForwardSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:/foo/bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "GetVolumeDirectory_ForwardSlash");
}

// A UNC share root with no trailing separator is a volume root, which gets the separator.
static void FlWin32FilePathUtGetVolumeDirectoryUncNoTrailingSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\server\\share";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, L"", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"\\\\server\\share\\"), "GetVolumeDirectory_UncNoTrailingSlash");
}

// ============================================================================
// FlWin32GetVolumeDirectoryPathUtf8
// ============================================================================

static void FlWin32FilePathUtGetVolumeDirectoryUtf8Drive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetVolumeDirectoryUtf8_Drive");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8DriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetVolumeDirectoryUtf8_DriveRoot");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8Unc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\server\\share\\foo\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "\\\\server\\share\\"), "GetVolumeDirectoryUtf8_Unc");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8ExtendedUnc(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\UNC\\server\\share\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "\\\\server\\share\\"), "GetVolumeDirectoryUtf8_ExtendedUnc");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8RemoveExtendedPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\C:\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetVolumeDirectoryUtf8_RemoveExtendedPrefix");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8FromBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "foo\\bar";
	static const char base[] = "C:\\baz";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetVolumeDirectoryUtf8_FromBase");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8BothEmpty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(0, "", 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectoryUtf8_BothEmpty");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8RelativeNoBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "foo\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectoryUtf8_RelativeNoBase");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8BufferSizing(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\foo\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T needed = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", 0, pathBuffer);
	FL_UT_CHECK(needed > 0, "GetVolumeDirectoryUtf8_BufferSizing_NeededSize");
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == needed && FlFilePathEq8(result, pathBuffer, "C:\\"), "GetVolumeDirectoryUtf8_BufferSizing_Success");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8ExtendedPrefixRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "ddddddddddddddddddddddddddddddddddddddddddddd";
	static const char base[] = "C:\\aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\\bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\\cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetVolumeDirectoryUtf8_ExtendedPrefixRelative");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8NonCDriveRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "file.dat";
	static const char base[] = "E:\\directory";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "E:\\"), "GetVolumeDirectoryUtf8_NonCDriveRelativeFileName");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8OtherDriveAbsolutePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "Z:\\file.dat";
	static const char base[] = "E:\\directory";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "Z:\\"), "GetVolumeDirectoryUtf8_OtherDriveAbsolutePath");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8ServerRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "file name.dat";
	static const char base[] = "\\\\example.com\\share name\\directory name\\01234567801234567890123456780123456789";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "\\\\example.com\\share name\\"), "GetVolumeDirectoryUtf8_ServerRelativeFileName");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8BaseTrailingSep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "directory B\\file.dat";
	static const char base[] = "D:\\directory A\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "D:\\"), "GetVolumeDirectoryUtf8_BaseTrailingSep");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8BackFromBase(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..\\file.dat";
	static const char base[] = "E:\\directory";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "E:\\"), "GetVolumeDirectoryUtf8_BackFromBase");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8BackFromBaseDotSuffix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..\\file.dat";
	static const char base[] = "E:\\directory\\.";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "E:\\"), "GetVolumeDirectoryUtf8_BackFromBaseDotSuffix");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8SimpleRelativeFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "file.dat";
	static const char base[] = "C:\\directory";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetVolumeDirectoryUtf8_SimpleRelativeFileName");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8NtNamespace(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\??\\C:\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetVolumeDirectoryUtf8_NtNamespace");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8VolumeGuid(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo";
	static const char expected[] = "\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetVolumeDirectoryUtf8_VolumeGuid");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8DriveRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectoryUtf8_DriveRelative");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8ForwardSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:/foo/bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "GetVolumeDirectoryUtf8_ForwardSlash");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8UncNoTrailingSlash(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\server\\share";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, "", MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "\\\\server\\share\\"), "GetVolumeDirectoryUtf8_UncNoTrailingSlash");
}

// ============================================================================
// Invalid root directory path detection
// ============================================================================

// "\\" has no server name and is not a valid root.
static void FlWin32FilePathUtInvalidRootUncNoServer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_UncNoServer");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_UncNoServer");
}

// "CC:\": two-letter prefix before the colon is not a single drive letter.
static void FlWin32FilePathUtInvalidRootTwoLetterDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"CC:\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_TwoLetterDrive");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_TwoLetterDrive");
}

// "\\?\CC:\": extended prefix with two-letter drive is invalid.
static void FlWin32FilePathUtInvalidRootExtendedTwoLetterDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\CC:\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedTwoLetterDrive");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedTwoLetterDrive");
}

// "\:\": backslash as drive letter is not a valid drive root.
static void FlWin32FilePathUtInvalidRootBackslashAsDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\:\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_BackslashAsDrive");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_BackslashAsDrive");
}

// "\\\\?:\": four backslashes followed by "?:\" are not an extended prefix; UNC server name is empty.
static void FlWin32FilePathUtInvalidRootFourBackslashPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\\\\\?:\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_FourBackslashPrefix");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_FourBackslashPrefix");
}

// "C\": drive letter with no colon is not a valid drive root.
static void FlWin32FilePathUtInvalidRootDriveMissingColon(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_DriveMissingColon");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_DriveMissingColon");
}

// "\\?\C\": extended-prefix drive root missing the colon.
static void FlWin32FilePathUtInvalidRootExtendedDriveMissingColon(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\C\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedDriveMissingColon");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedDriveMissingColon");
}

// "\\?\UNX\server\share\": extended prefix with misspelled UNC keyword.
static void FlWin32FilePathUtInvalidRootExtendedUncTypo(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\UNX\\server\\share\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedUncTypo");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedUncTypo");
}

// "\\?\UNC\": extended UNC prefix with no server name.
static void FlWin32FilePathUtInvalidRootExtendedUncNoServer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\UNC\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedUncNoServer");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedUncNoServer");
}

// "\\?\V____e{...}\": extended prefix with "Volume" misspelled using underscores.
static void FlWin32FilePathUtInvalidRootExtendedVolumeMisspelled(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\V____e{12345678-1234-1234-1234-123456789abc}\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedVolumeMisspelled");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedVolumeMisspelled");
}

// "\\?\Volume_12345678-1234-1234-1234-123456789abc_\": volume GUID with underscores instead of braces.
static void FlWin32FilePathUtInvalidRootExtendedVolumeGuidNoBraces(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\Volume_12345678-1234-1234-1234-123456789abc_\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedVolumeGuidNoBraces");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedVolumeGuidNoBraces");
}

// "\\?\Volume{...}_\": extra character after the closing brace of a volume GUID.
static void FlWin32FilePathUtInvalidRootExtendedVolumeGuidExtraChar(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}_\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedVolumeGuidExtraChar");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedVolumeGuidExtraChar");
}

// "\\?\VoluXe{...}\": typo in "Volume" (X instead of m).
static void FlWin32FilePathUtInvalidRootExtendedVolumeTypo(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\VoluXe{12345678-1234-1234-1234-123456789abc}\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedVolumeTypo");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedVolumeTypo");
}

// "\\?\Volume{...}*\": invalid character after the closing brace of a volume GUID.
static void FlWin32FilePathUtInvalidRootExtendedVolumeGuidInvalidChar(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}*\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedVolumeGuidInvalidChar");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedVolumeGuidInvalidChar");
}

// "\\?\Volume{...*\": volume GUID with missing closing brace.
static void FlWin32FilePathUtInvalidRootExtendedVolumeGuidMissingBrace(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc*\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedVolumeGuidMissingBrace");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedVolumeGuidMissingBrace");
}

// "\\?\Volume*\": wildcard in the volume keyword prevents GUID parsing.
static void FlWin32FilePathUtInvalidRootExtendedVolumeWildcard(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\Volume*\\";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(FL_WSTR_LEN(path), path) == FALSE, "InvalidRoot_IsFullyQualified_ExtendedVolumeWildcard");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer) == 0, "InvalidRoot_GetFullyQualified_ExtendedVolumeWildcard");
}

// ============================================================================
// Backtracking above volume root
// ============================================================================

// ".." from a UNC share root cannot navigate above the share root and returns 0.
static void FlWin32FilePathUtGetFullyQualifiedUncRootDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\server\\share\\..";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_UncRootDotDot");
}

// ".." from an extended-prefix drive root cannot navigate above the root and returns 0.
static void FlWin32FilePathUtGetFullyQualifiedExtendedDriveDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\C:\\..";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_ExtendedDriveDotDot");
}

// ".." from an extended UNC share root cannot navigate above the share root and returns 0.
static void FlWin32FilePathUtGetFullyQualifiedExtendedUncDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"\\\\?\\UNC\\server\\share\\..";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_ExtendedUncDotDot");
}

// A relative ".." when the base is a UNC share root navigates above the root and returns 0.
static void FlWin32FilePathUtGetFullyQualifiedDotDotAboveUncRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..";
	static const WCHAR base[] = L"\\\\server\\share\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_DotDotAboveUncRoot");
}

// A relative ".." when the base is an extended-prefix drive root navigates above the root and returns 0.
static void FlWin32FilePathUtGetFullyQualifiedDotDotAboveExtendedDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..";
	static const WCHAR base[] = L"\\\\?\\C:\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_DotDotAboveExtendedDriveRoot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8UncRootDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\server\\share\\..";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_UncRootDotDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8ExtendedDriveDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\C:\\..";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_ExtendedDriveDotDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8ExtendedUncDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "\\\\?\\UNC\\server\\share\\..";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_ExtendedUncDotDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8DotDotAboveUncRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..";
	static const char base[] = "\\\\server\\share\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_DotDotAboveUncRoot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8DotDotAboveExtendedDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..";
	static const char base[] = "\\\\?\\C:\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_DotDotAboveExtendedDriveRoot");
}

// GetVolumeDirectoryPath: a relative ".." above the drive root returns 0.
static void FlWin32FilePathUtGetVolumeDirectoryDotDotAboveDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..";
	static const WCHAR base[] = L"C:\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectory_DotDotAboveDriveRoot");
}

// GetVolumeDirectoryPath: a relative ".." above the UNC share root returns 0.
static void FlWin32FilePathUtGetVolumeDirectoryDotDotAboveUncRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..";
	static const WCHAR base[] = L"\\\\server\\share\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectory_DotDotAboveUncRoot");
}

// GetVolumeDirectoryPath: a relative ".." above an extended-prefix drive root returns 0.
static void FlWin32FilePathUtGetVolumeDirectoryDotDotAboveExtendedDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..";
	static const WCHAR base[] = L"\\\\?\\C:\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectory_DotDotAboveExtendedDriveRoot");
}

// GetVolumeDirectoryPath: three ".." components with a base two levels deep goes above the drive root.
static void FlWin32FilePathUtGetVolumeDirectoryTooManyDotDotDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..\\..\\..";;
	static const WCHAR base[] = L"C:\\A\\B";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectory_TooManyDotDotDrive");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8DotDotAboveDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..";
	static const char base[] = "C:\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectoryUtf8_DotDotAboveDriveRoot");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8DotDotAboveUncRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..";
	static const char base[] = "\\\\server\\share\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectoryUtf8_DotDotAboveUncRoot");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8DotDotAboveExtendedDriveRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..";
	static const char base[] = "\\\\?\\C:\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectoryUtf8_DotDotAboveExtendedDriveRoot");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8TooManyDotDotDrive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..\\..\\..";;
	static const char base[] = "C:\\A\\B";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectoryUtf8_TooManyDotDotDrive");
}

// ============================================================================
// Simple absolute path dot removal
// ============================================================================

// A "." component in the middle of an absolute path is removed.
static void FlWin32FilePathUtGetFullyQualifiedAbsoluteDotMiddle(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"C:\\A\\.\\B";
	static const WCHAR expected[] = L"C:\\A\\B";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_AbsoluteDotMiddle");
}

// A "." component immediately after the volume root separator is removed.
static void FlWin32FilePathUtGetFullyQualifiedAbsoluteDotAtRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"C:\\.\\foo";
	static const WCHAR expected[] = L"C:\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_AbsoluteDotAtRoot");
}

// A "." component in a UNC absolute path is removed.
static void FlWin32FilePathUtGetFullyQualifiedAbsoluteUncDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"\\\\server\\share\\.\\foo";
	static const WCHAR expected[] = L"\\\\server\\share\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_AbsoluteUncDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteDotMiddle(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "C:\\A\\.\\B";
	static const char expected[] = "C:\\A\\B";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_AbsoluteDotMiddle");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteDotAtRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "C:\\.\\foo";
	static const char expected[] = "C:\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_AbsoluteDotAtRoot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteUncDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "\\\\server\\share\\.\\foo";
	static const char expected[] = "\\\\server\\share\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_AbsoluteUncDot");
}

// ============================================================================
// Simple relative path dot removal
// ============================================================================

// A ".\foo" relative path prepends "./" which is stripped, leaving "foo" appended to base.
static void FlWin32FilePathUtGetFullyQualifiedRelativeDotPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L".\\foo";
	static const WCHAR base[]     = L"C:\\dir";
	static const WCHAR expected[] = L"C:\\dir\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_RelativeDotPrefix");
}

// A lone "." relative path resolves to the base directory itself.
static void FlWin32FilePathUtGetFullyQualifiedRelativeDotAlone(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L".";
	static const WCHAR base[]     = L"C:\\dir";
	static const WCHAR expected[] = L"C:\\dir";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_RelativeDotAlone");
}

// A "foo\." relative path: the trailing "." is removed; result is base appended with "foo".
static void FlWin32FilePathUtGetFullyQualifiedRelativeDotSuffix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"foo\\.";
	static const WCHAR base[]     = L"C:\\dir";
	static const WCHAR expected[] = L"C:\\dir\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_RelativeDotSuffix");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = ".\\foo";
	static const char base[]     = "C:\\dir";
	static const char expected[] = "C:\\dir\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_RelativeDotPrefix");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotAlone(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = ".";
	static const char base[]     = "C:\\dir";
	static const char expected[] = "C:\\dir";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_RelativeDotAlone");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotSuffix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "foo\\.";
	static const char base[]     = "C:\\dir";
	static const char expected[] = "C:\\dir\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_RelativeDotSuffix");
}

// ============================================================================
// Absolute path multiple dot removal
// ============================================================================

// "C:\A\.\B\..\C" — dot is removed and the ".." cancels "B"; result is "C:\A\C".
static void FlWin32FilePathUtGetFullyQualifiedAbsoluteDotAndDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"C:\\A\\.\\B\\..\\C";
	static const WCHAR expected[] = L"C:\\A\\C";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_AbsoluteDotAndDotDot");
}

// "C:\A\..\.\B" — ".." cancels "A" then "." is removed; result is "C:\B".
static void FlWin32FilePathUtGetFullyQualifiedAbsoluteDotDotAfterDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"C:\\A\\..\\.\\B";
	static const WCHAR expected[] = L"C:\\B";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_AbsoluteDotDotAfterDot");
}

// "C:\A\B\..\.\C" — ".." cancels "B", "." is removed; result is "C:\A\C".
static void FlWin32FilePathUtGetFullyQualifiedAbsoluteMultipleDotAndDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"C:\\A\\B\\..\\.\\C";
	static const WCHAR expected[] = L"C:\\A\\C";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_AbsoluteMultipleDotAndDotDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteDotAndDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "C:\\A\\.\\B\\..\\C";
	static const char expected[] = "C:\\A\\C";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_AbsoluteDotAndDotDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteDotDotAfterDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "C:\\A\\..\\.\\B";
	static const char expected[] = "C:\\B";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_AbsoluteDotDotAfterDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteMultipleDotAndDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "C:\\A\\B\\..\\.\\C";
	static const char expected[] = "C:\\A\\C";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_AbsoluteMultipleDotAndDotDot");
}

// ============================================================================
// Relative path multiple dot removal
// ============================================================================

// ".\foo\..\bar" with base "C:\dir" — dot is stripped, "foo" then ".." cancel; result is "C:\dir\bar".
static void FlWin32FilePathUtGetFullyQualifiedRelativeDotDotAndDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L".\\foo\\..\\bar";
	static const WCHAR base[]     = L"C:\\dir";
	static const WCHAR expected[] = L"C:\\dir\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_RelativeDotDotAndDot");
}

// "..\.\foo" with base "C:\dir\sub" — ".." pops "sub", "." stripped; result is "C:\dir\foo".
static void FlWin32FilePathUtGetFullyQualifiedRelativeDotAfterDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"..\\.\\foo";
	static const WCHAR base[]     = L"C:\\dir\\sub";
	static const WCHAR expected[] = L"C:\\dir\\foo";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_RelativeDotAfterDotDot");
}

// "foo\.\..\bar" with base "C:\dir" — "." stripped, "foo\.." cancelled; result is "C:\dir\bar".
static void FlWin32FilePathUtGetFullyQualifiedRelativeDotBetween(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"foo\\.\\..\\bar";
	static const WCHAR base[]     = L"C:\\dir";
	static const WCHAR expected[] = L"C:\\dir\\bar";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetFullyQualified_RelativeDotBetween");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotDotAndDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = ".\\foo\\..\\bar";
	static const char base[]     = "C:\\dir";
	static const char expected[] = "C:\\dir\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_RelativeDotDotAndDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotAfterDotDot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "..\\.\\foo";
	static const char base[]     = "C:\\dir\\sub";
	static const char expected[] = "C:\\dir\\foo";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_RelativeDotAfterDotDot");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotBetween(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "foo\\.\\..\\bar";
	static const char base[]     = "C:\\dir";
	static const char expected[] = "C:\\dir\\bar";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetFullyQualifiedUtf8_RelativeDotBetween");
}

// ============================================================================
// Trying to switch server share from relative path
// ============================================================================

// Two ".." from one level below a UNC share root exceed the root; GetFullyQualifiedPath returns 0.
static void FlWin32FilePathUtGetFullyQualifiedSwitchServerShare(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..\\..\\serverB\\shareB\\foo";
	static const WCHAR base[] = L"\\\\serverA\\shareA\\folder";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualified_SwitchServerShare");
}

static void FlWin32FilePathUtGetFullyQualifiedUtf8SwitchServerShare(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..\\..\\serverB\\shareB\\foo";
	static const char base[] = "\\\\serverA\\shareA\\folder";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetFullyQualifiedUtf8_SwitchServerShare");
}

// GetVolumeDirectoryPath: navigating above a UNC root via relative path returns 0.
static void FlWin32FilePathUtGetVolumeDirectorySwitchServerShare(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"..\\..\\serverB\\shareB\\foo";
	static const WCHAR base[] = L"\\\\serverA\\shareA\\folder";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, FL_WSTR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectory_SwitchServerShare");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8SwitchServerShare(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "..\\..\\serverB\\shareB\\foo";
	static const char base[] = "\\\\serverA\\shareA\\folder";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, FL_STR_LEN(base), base, MAX_PATH, pathBuffer);
	FL_UT_CHECK(result == 0, "GetVolumeDirectoryUtf8_SwitchServerShare");
}

// ============================================================================
// Weird server paths
// ============================================================================

// "\\C:\a\b\c" — server="C:", share="a"; volume root is "\\C:\a\".
static void FlWin32FilePathUtGetVolumeDirectoryWeirdServerDriveAsSvr(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"\\\\C:\\a\\b\\c";
	static const WCHAR expected[] = L"\\\\C:\\a\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetVolumeDirectory_WeirdServerDriveAsSvr");
}

// "\\X\C:\a\b\c" — server="X", share="C:"; volume root is "\\X\C:\".
static void FlWin32FilePathUtGetVolumeDirectoryWeirdServerDriveAsShr(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"\\\\X\\C:\\a\\b\\c";
	static const WCHAR expected[] = L"\\\\X\\C:\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetVolumeDirectory_WeirdServerDriveAsShr");
}

// "\\X\UNC\a\b\c" — server="X", share="UNC"; volume root is "\\X\UNC\".
static void FlWin32FilePathUtGetVolumeDirectoryWeirdServerUncAsShr(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"\\\\X\\UNC\\a\\b\\c";
	static const WCHAR expected[] = L"\\\\X\\UNC\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetVolumeDirectory_WeirdServerUncAsShr");
}

// "\\X\Volume{GUID}\a\b\c" — server="X", share is a GUID-like string; volume root parsed as plain UNC.
static void FlWin32FilePathUtGetVolumeDirectoryWeirdServerVolumeAsShr(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[]     = L"\\\\X\\Volume{12345678-1234-1234-1234-123456789abc}\\a\\b\\c";
	static const WCHAR expected[] = L"\\\\X\\Volume{12345678-1234-1234-1234-123456789abc}\\";
	WCHAR pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expected), "GetVolumeDirectory_WeirdServerVolumeAsShr");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8WeirdServerDriveAsSvr(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "\\\\C:\\a\\b\\c";
	static const char expected[] = "\\\\C:\\a\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetVolumeDirectoryUtf8_WeirdServerDriveAsSvr");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8WeirdServerDriveAsShr(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "\\\\X\\C:\\a\\b\\c";
	static const char expected[] = "\\\\X\\C:\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetVolumeDirectoryUtf8_WeirdServerDriveAsShr");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8WeirdServerUncAsShr(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "\\\\X\\UNC\\a\\b\\c";
	static const char expected[] = "\\\\X\\UNC\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetVolumeDirectoryUtf8_WeirdServerUncAsShr");
}

static void FlWin32FilePathUtGetVolumeDirectoryUtf8WeirdServerVolumeAsShr(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[]     = "\\\\X\\Volume{12345678-1234-1234-1234-123456789abc}\\a\\b\\c";
	static const char expected[] = "\\\\X\\Volume{12345678-1234-1234-1234-123456789abc}\\";
	char pathBuffer[MAX_PATH];
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(path), path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "GetVolumeDirectoryUtf8_WeirdServerVolumeAsShr");
}

// ============================================================================
// Input range and base path validation
// ============================================================================

// Paths that end before their volume root is complete: the share name, the separator after a
// drive, or the separator after a volume GUID is missing. None of them has a volume root. A share
// name that runs to the end of the path completes a volume root without a separator at its end,
// which FL_WIN32_FILE_PATH_UT_END_GUARDED_ROOT_CASES tests.
static const WCHAR* const FL_WIN32_FILE_PATH_UT_UNTERMINATED_ROOTS[] =
{
	L"\\\\server\\",
	L"\\\\server",
	L"\\\\?\\UNC\\server\\",
	L"\\\\?\\UNC\\server",
	L"\\??\\UNC\\server",
	L"\\\\?\\C:",
	L"\\??\\C:",
	L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}",
	L"C:"
};

// Buffers that hold a path that ends with a share name, followed by a separator and one more
// character. Only the path, which is the buffer without its last
// FL_WIN32_FILE_PATH_UT_HIDDEN_SUFFIX_LENGTH characters, is passed, so the character right after
// the path is a separator that must not be read. Each path is a share root without a separator at
// its end, "\\server\share" in one of its forms.
static const WCHAR* const FL_WIN32_FILE_PATH_UT_SEPARATOR_AFTER_SHARE_BUFFERS[] =
{
	L"\\\\server\\share\\x",
	L"//server/share/x",
	L"\\\\?\\UNC\\server\\share\\x",
	L"\\??\\UNC\\server\\share\\x"
};

#define FL_WIN32_FILE_PATH_UT_HIDDEN_SUFFIX_LENGTH 2

// One case of the tests of complete volume roots that end directly before a page that can not be
// accessed: a path, its volume root, its fully qualified form, and the fully qualified form of
// FL_WIN32_FILE_PATH_UT_RELATIVE_PATH relative to it.
typedef struct FlWin32FilePathUtEndGuardedRootCase
{
	const WCHAR* path;
	const WCHAR* expectedVolume;
	const WCHAR* expectedFullyQualified;
	const WCHAR* expectedRelative;
} FlWin32FilePathUtEndGuardedRootCase;

static const FlWin32FilePathUtEndGuardedRootCase FL_WIN32_FILE_PATH_UT_END_GUARDED_ROOT_CASES[] =
{
	{ L"\\\\server\\share", L"\\\\server\\share\\", L"\\\\server\\share\\", L"\\\\server\\share\\foo" },
	{ L"//server/share", L"\\\\server\\share\\", L"\\\\server\\share\\", L"\\\\server\\share\\foo" },
	{ L"\\\\?\\UNC\\server\\share", L"\\\\server\\share\\", L"\\\\server\\share\\", L"\\\\server\\share\\foo" },
	{ L"\\??\\UNC\\server\\share", L"\\\\server\\share\\", L"\\\\server\\share\\", L"\\\\server\\share\\foo" },
	{ L"\\\\server\\share\\", L"\\\\server\\share\\", L"\\\\server\\share\\", L"\\\\server\\share\\foo" },
	{ L"//server/share/", L"\\\\server\\share\\", L"\\\\server\\share\\", L"\\\\server\\share\\foo" },
	{ L"\\\\server\\share\\dir", L"\\\\server\\share\\", L"\\\\server\\share\\dir", L"\\\\server\\share\\dir\\foo" },
	{ L"\\\\?\\UNC\\server\\share\\", L"\\\\server\\share\\", L"\\\\server\\share\\", L"\\\\server\\share\\foo" },
	{ L"\\\\?\\UNC\\server\\share\\dir", L"\\\\server\\share\\", L"\\\\server\\share\\dir", L"\\\\server\\share\\dir\\foo" },
	{ L"\\??\\UNC\\server\\share\\dir", L"\\\\server\\share\\", L"\\\\server\\share\\dir", L"\\\\server\\share\\dir\\foo" },
	{ L"\\\\?\\C:\\", L"C:\\", L"C:\\", L"C:\\foo" },
	{ L"C:\\", L"C:\\", L"C:\\", L"C:\\foo" },
	{ L"C:\\dir", L"C:\\", L"C:\\dir", L"C:\\dir\\foo" },
	{ L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo" }
};

// One case of the tests of relative paths resolved against a volume GUID base path: a relative
// path, a base path, and the expected fully qualified path, or NULL when the path is expected to be
// rejected.
typedef struct FlWin32FilePathUtVolumeGuidBaseCase
{
	const WCHAR* path;
	const WCHAR* basePath;
	const WCHAR* expected;
} FlWin32FilePathUtVolumeGuidBaseCase;

static const FlWin32FilePathUtVolumeGuidBaseCase FL_WIN32_FILE_PATH_UT_VOLUME_GUID_BASE_CASES[] =
{
	{ L"foo", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo" },
	{ L"..\\foo", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\dir", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\foo" },
	{ L"sub\\file.txt", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\dir\\", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\dir\\sub\\file.txt" },
	{ L".", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\dir", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\dir" },
	{ L"..", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\dir", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\" },
	{ L"..", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\", NULL },
	{ L"..\\..\\foo", L"\\\\?\\Volume{12345678-1234-1234-1234-123456789abc}\\dir", NULL }
};

// Base paths that have no volume root, and relative paths that are resolved against them.
static const WCHAR* const FL_WIN32_FILE_PATH_UT_NON_ABSOLUTE_BASE_PATHS[] =
{
	L"\\\\?\\X",
	L"\\\\?\\",
	L"\\\\server",
	L"foo",
	L"\\foo",
	L"C:foo",
	L"C:",
	L"."
};

static const WCHAR* const FL_WIN32_FILE_PATH_UT_RELATIVE_PATHS[] =
{
	L"foo",
	L"..\\foo",
	L".",
	L"a\\b\\"
};

// The relative path that is resolved against the paths that the tests use as base paths.
static const WCHAR FL_WIN32_FILE_PATH_UT_RELATIVE_PATH[] = L"foo";

// Number of elements before and after the part of an output buffer that a function is given. They
// hold FL_WIN32_FILE_PATH_UT_SENTINEL, which a function must never overwrite.
#define FL_WIN32_FILE_PATH_UT_GUARD_LENGTH 1
#define FL_WIN32_FILE_PATH_UT_SENTINEL '#'

// Checks that a path without a volume root, which must be readable only for pathLength characters,
// is not fully qualified, that it has no volume root and no fully qualified form without a base
// path, and that a relative path can not be resolved against it as a base path.
static void FlWin32FilePathUtCheckNoVolumeRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount, SIZE_T pathLength, const WCHAR* path, const char* testName)
{
	size_t initialFailCount = *failCount;
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(pathLength, path) == FALSE, testName);
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPath(pathLength, path, 0, NULL, MAX_PATH, pathBuffer) == 0, testName);
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(pathLength, path, 0, NULL, MAX_PATH, pathBuffer) == 0, testName);
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(FL_WIN32_FILE_PATH_UT_RELATIVE_PATH), FL_WIN32_FILE_PATH_UT_RELATIVE_PATH, pathLength, path, MAX_PATH, pathBuffer) == 0, testName);
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(FL_WIN32_FILE_PATH_UT_RELATIVE_PATH), FL_WIN32_FILE_PATH_UT_RELATIVE_PATH, pathLength, path, MAX_PATH, pathBuffer) == 0, testName);
	if (*failCount != initialFailCount)
	{
		printf("  path: \"%.*ls\"\n", (int)pathLength, path);
	}
}

// The UTF-8 counterpart of FlWin32FilePathUtCheckNoVolumeRoot.
static void FlWin32FilePathUtCheckNoVolumeRootUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount, SIZE_T pathLength, const char* path, const char* testName)
{
	static const char relativePath[] = "foo";
	size_t initialFailCount = *failCount;
	char pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(pathLength, path) == FALSE, testName);
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPathUtf8(pathLength, path, 0, NULL, MAX_PATH, pathBuffer) == 0, testName);
	FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(pathLength, path, 0, NULL, MAX_PATH, pathBuffer) == 0, testName);
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(relativePath), relativePath, pathLength, path, MAX_PATH, pathBuffer) == 0, testName);
	FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(relativePath), relativePath, pathLength, path, MAX_PATH, pathBuffer) == 0, testName);
	if (*failCount != initialFailCount)
	{
		printf("  path: \"%.*s\"\n", (int)pathLength, path);
	}
}

// The volume root and the fully qualified form of every form of the root of the share
// "\\server\share", which ends with a separator, and the fully qualified form of
// FL_WIN32_FILE_PATH_UT_RELATIVE_PATH relative to that root.
static const WCHAR FL_WIN32_FILE_PATH_UT_SHARE_ROOT[] = L"\\\\server\\share\\";
static const WCHAR FL_WIN32_FILE_PATH_UT_SHARE_ROOT_RELATIVE[] = L"\\\\server\\share\\foo";

// Checks that a path, which must be readable only for pathLength characters, is the root of the
// share "\\server\share" without a separator at its end: it is fully qualified, its volume root and
// its fully qualified form are FL_WIN32_FILE_PATH_UT_SHARE_ROOT, and
// FL_WIN32_FILE_PATH_UT_RELATIVE_PATH relative to it is FL_WIN32_FILE_PATH_UT_SHARE_ROOT_RELATIVE.
static void FlWin32FilePathUtCheckShareRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount, SIZE_T pathLength, const WCHAR* path, const char* testName)
{
	size_t initialFailCount = *failCount;
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualified(pathLength, path) == TRUE, testName);
	SIZE_T result = FlWin32GetVolumeDirectoryPath(pathLength, path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, FL_WIN32_FILE_PATH_UT_SHARE_ROOT), testName);
	result = FlWin32GetFullyQualifiedPath(pathLength, path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, FL_WIN32_FILE_PATH_UT_SHARE_ROOT), testName);
	result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(FL_WIN32_FILE_PATH_UT_RELATIVE_PATH), FL_WIN32_FILE_PATH_UT_RELATIVE_PATH, pathLength, path, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, FL_WIN32_FILE_PATH_UT_SHARE_ROOT), testName);
	result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(FL_WIN32_FILE_PATH_UT_RELATIVE_PATH), FL_WIN32_FILE_PATH_UT_RELATIVE_PATH, pathLength, path, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, FL_WIN32_FILE_PATH_UT_SHARE_ROOT_RELATIVE), testName);
	if (*failCount != initialFailCount)
	{
		printf("  path: \"%.*ls\"\n", (int)pathLength, path);
	}
}

// The UTF-8 counterpart of FlWin32FilePathUtCheckShareRoot.
static void FlWin32FilePathUtCheckShareRootUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount, SIZE_T pathLength, const char* path, const char* testName)
{
	static const char relativePath[] = "foo";
	static const char expectedRoot[] = "\\\\server\\share\\";
	static const char expectedRelative[] = "\\\\server\\share\\foo";
	size_t initialFailCount = *failCount;
	char pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(pathLength, path) == TRUE, testName);
	SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(pathLength, path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedRoot), testName);
	result = FlWin32GetFullyQualifiedPathUtf8(pathLength, path, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedRoot), testName);
	result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(relativePath), relativePath, pathLength, path, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedRoot), testName);
	result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(relativePath), relativePath, pathLength, path, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedRelative), testName);
	if (*failCount != initialFailCount)
	{
		printf("  path: \"%.*s\"\n", (int)pathLength, path);
	}
}

// A path that ends before its volume root is complete has no volume root, and nothing after it is
// read. Each path ends directly before a page that can not be accessed, so a read past its length
// faults.
static void FlWin32FilePathUtUnterminatedRootEndGuarded(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_UNTERMINATED_ROOTS) / sizeof(FL_WIN32_FILE_PATH_UT_UNTERMINATED_ROOTS[0]); i++)
	{
		SIZE_T pathLength = wcslen(FL_WIN32_FILE_PATH_UT_UNTERMINATED_ROOTS[i]);
		void* pathBlock = NULL;
		const WCHAR* path = (const WCHAR*)FlWin32FilePathUtEndGuardedCopy(FL_WIN32_FILE_PATH_UT_UNTERMINATED_ROOTS[i], pathLength * sizeof(WCHAR), &pathBlock);
		FL_UT_CHECK(path != NULL, "UnterminatedRootEndGuarded_Allocate");
		if (path != NULL)
		{
			FlWin32FilePathUtCheckNoVolumeRoot(testCount, failCount, pathLength, path, "UnterminatedRootEndGuarded");
		}
		FlWin32FilePathUtFreeGuardedCopy(pathBlock);
	}
}

static void FlWin32FilePathUtUnterminatedRootEndGuardedUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_UNTERMINATED_ROOTS) / sizeof(FL_WIN32_FILE_PATH_UT_UNTERMINATED_ROOTS[0]); i++)
	{
		char pathUtf8[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		SIZE_T pathLength = FlWin32FilePathUtAsciiToUtf8(FL_WIN32_FILE_PATH_UT_UNTERMINATED_ROOTS[i], pathUtf8);
		void* pathBlock = NULL;
		const char* path = (const char*)FlWin32FilePathUtEndGuardedCopy(pathUtf8, pathLength, &pathBlock);
		FL_UT_CHECK(path != NULL, "UnterminatedRootEndGuardedUtf8_Allocate");
		if (path != NULL)
		{
			FlWin32FilePathUtCheckNoVolumeRootUtf8(testCount, failCount, pathLength, path, "UnterminatedRootEndGuardedUtf8");
		}
		FlWin32FilePathUtFreeGuardedCopy(pathBlock);
	}
}

// A path that ends with a share name is the share root without a separator at its end also when
// the character after it is a separator, because that character is not part of the path.
static void FlWin32FilePathUtSeparatorAfterShare(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_SEPARATOR_AFTER_SHARE_BUFFERS) / sizeof(FL_WIN32_FILE_PATH_UT_SEPARATOR_AFTER_SHARE_BUFFERS[0]); i++)
	{
		const WCHAR* path = FL_WIN32_FILE_PATH_UT_SEPARATOR_AFTER_SHARE_BUFFERS[i];
		SIZE_T pathLength = wcslen(path) - FL_WIN32_FILE_PATH_UT_HIDDEN_SUFFIX_LENGTH;
		FlWin32FilePathUtCheckShareRoot(testCount, failCount, pathLength, path, "SeparatorAfterShare");
	}
}

static void FlWin32FilePathUtSeparatorAfterShareUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_SEPARATOR_AFTER_SHARE_BUFFERS) / sizeof(FL_WIN32_FILE_PATH_UT_SEPARATOR_AFTER_SHARE_BUFFERS[0]); i++)
	{
		char path[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		SIZE_T pathLength = FlWin32FilePathUtAsciiToUtf8(FL_WIN32_FILE_PATH_UT_SEPARATOR_AFTER_SHARE_BUFFERS[i], path) - FL_WIN32_FILE_PATH_UT_HIDDEN_SUFFIX_LENGTH;
		FlWin32FilePathUtCheckShareRootUtf8(testCount, failCount, pathLength, path, "SeparatorAfterShareUtf8");
	}
}

// A relative path whose ".." components lead above a share root without a separator at its end, as
// a base path, is rejected, and "." relative to it is the share root.
static void FlWin32FilePathUtShareRootBaseParent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR basePath[] = L"\\\\server\\share";
	static const WCHAR parentPath[] = L"..\\foo";
	static const WCHAR currentPath[] = L".";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(parentPath), parentPath, FL_WSTR_LEN(basePath), basePath, MAX_PATH, pathBuffer) == 0, "ShareRootBaseParent_FullyQualified");
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(parentPath), parentPath, FL_WSTR_LEN(basePath), basePath, MAX_PATH, pathBuffer) == 0, "ShareRootBaseParent_Volume");
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(currentPath), currentPath, FL_WSTR_LEN(basePath), basePath, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, FL_WIN32_FILE_PATH_UT_SHARE_ROOT), "ShareRootBaseParent_Current");
}

static void FlWin32FilePathUtShareRootBaseParentUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char basePath[] = "\\\\server\\share";
	static const char parentPath[] = "..\\foo";
	static const char currentPath[] = ".";
	static const char expectedRoot[] = "\\\\server\\share\\";
	char pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(parentPath), parentPath, FL_STR_LEN(basePath), basePath, MAX_PATH, pathBuffer) == 0, "ShareRootBaseParentUtf8_FullyQualified");
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(parentPath), parentPath, FL_STR_LEN(basePath), basePath, MAX_PATH, pathBuffer) == 0, "ShareRootBaseParentUtf8_Volume");
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(currentPath), currentPath, FL_STR_LEN(basePath), basePath, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedRoot), "ShareRootBaseParentUtf8_Current");
}

// Length of the server name and of the share name of the long share root tests. Together they make
// the share root longer than MAX_PATH - 1 characters.
#define FL_WIN32_FILE_PATH_UT_LONG_SHARE_NAME_LENGTH 130

// Capacity of the buffers of the long share root tests, which hold a long share root with the
// "\\?\UNC\" prefix, a separator and FL_WIN32_FILE_PATH_UT_RELATIVE_PATH.
#define FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH 512

// Writes "<prefix><server>\<share>" null-terminated to path, a buffer of
// FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH characters, and returns its length. The server name
// and the share name are FL_WIN32_FILE_PATH_UT_LONG_SHARE_NAME_LENGTH letters each.
static SIZE_T FlWin32FilePathUtBuildLongShareRoot(const WCHAR* prefix, WCHAR* path)
{
	SIZE_T length = wcslen(prefix);
	memcpy(path, prefix, length * sizeof(WCHAR));
	for (size_t i = 0; i < FL_WIN32_FILE_PATH_UT_LONG_SHARE_NAME_LENGTH; i++)
	{
		path[length++] = L's';
	}
	path[length++] = L'\\';
	for (size_t i = 0; i < FL_WIN32_FILE_PATH_UT_LONG_SHARE_NAME_LENGTH; i++)
	{
		path[length++] = L't';
	}
	path[length] = L'\0';
	return length;
}

// A share root without a separator at its end whose fully qualified form is longer than MAX_PATH - 1
// characters gets the "\\?\UNC\" prefix, or keeps it, and the separator, as a path and as a base
// path.
static void FlWin32FilePathUtShareRootLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR* const prefixes[] = { L"\\\\", L"\\\\?\\UNC\\" };
	static const WCHAR extendedUncPrefix[] = L"\\\\?\\UNC\\";
	WCHAR expectedRoot[FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH];
	WCHAR expectedRelative[FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH];
	SIZE_T expectedRootLength = FlWin32FilePathUtBuildLongShareRoot(extendedUncPrefix, expectedRoot);
	expectedRoot[expectedRootLength++] = L'\\';
	expectedRoot[expectedRootLength] = L'\0';
	memcpy(expectedRelative, expectedRoot, expectedRootLength * sizeof(WCHAR));
	memcpy(expectedRelative + expectedRootLength, FL_WIN32_FILE_PATH_UT_RELATIVE_PATH, sizeof(FL_WIN32_FILE_PATH_UT_RELATIVE_PATH));

	for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++)
	{
		WCHAR path[FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH];
		WCHAR pathBuffer[FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH];
		SIZE_T pathLength = FlWin32FilePathUtBuildLongShareRoot(prefixes[i], path);
		size_t initialFailCount = *failCount;
		FL_UT_CHECK(FlWin32GetFullyQualifiedPath(pathLength, path, 0, NULL, 0, NULL) == expectedRootLength, "ShareRootLong_RequiredLength");
		SIZE_T result = FlWin32GetFullyQualifiedPath(pathLength, path, 0, NULL, FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH, pathBuffer);
		FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expectedRoot), "ShareRootLong_FullyQualified");
		result = FlWin32GetVolumeDirectoryPath(pathLength, path, 0, NULL, FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH, pathBuffer);
		FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expectedRoot), "ShareRootLong_Volume");
		result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(FL_WIN32_FILE_PATH_UT_RELATIVE_PATH), FL_WIN32_FILE_PATH_UT_RELATIVE_PATH, pathLength, path, FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH, pathBuffer);
		FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, expectedRelative), "ShareRootLong_BaseFullyQualified");
		if (*failCount != initialFailCount)
		{
			printf("  prefix: \"%ls\"\n", prefixes[i]);
		}
	}
}

// The UTF-8 counterpart of FlWin32FilePathUtBuildLongShareRoot.
static SIZE_T FlWin32FilePathUtBuildLongShareRootUtf8(const char* prefix, char* path)
{
	SIZE_T length = strlen(prefix);
	memcpy(path, prefix, length);
	for (size_t i = 0; i < FL_WIN32_FILE_PATH_UT_LONG_SHARE_NAME_LENGTH; i++)
	{
		path[length++] = 's';
	}
	path[length++] = '\\';
	for (size_t i = 0; i < FL_WIN32_FILE_PATH_UT_LONG_SHARE_NAME_LENGTH; i++)
	{
		path[length++] = 't';
	}
	path[length] = '\0';
	return length;
}

static void FlWin32FilePathUtShareRootLongUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const prefixes[] = { "\\\\", "\\\\?\\UNC\\" };
	static const char extendedUncPrefix[] = "\\\\?\\UNC\\";
	static const char relativePath[] = "foo";
	char expectedRoot[FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH];
	char expectedRelative[FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH];
	SIZE_T expectedRootLength = FlWin32FilePathUtBuildLongShareRootUtf8(extendedUncPrefix, expectedRoot);
	expectedRoot[expectedRootLength++] = '\\';
	expectedRoot[expectedRootLength] = '\0';
	memcpy(expectedRelative, expectedRoot, expectedRootLength);
	memcpy(expectedRelative + expectedRootLength, relativePath, sizeof(relativePath));

	for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++)
	{
		char path[FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH];
		char pathBuffer[FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH];
		SIZE_T pathLength = FlWin32FilePathUtBuildLongShareRootUtf8(prefixes[i], path);
		size_t initialFailCount = *failCount;
		FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(pathLength, path, 0, NULL, 0, NULL) == expectedRootLength, "ShareRootLongUtf8_RequiredLength");
		SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(pathLength, path, 0, NULL, FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH, pathBuffer);
		FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedRoot), "ShareRootLongUtf8_FullyQualified");
		result = FlWin32GetVolumeDirectoryPathUtf8(pathLength, path, 0, NULL, FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH, pathBuffer);
		FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedRoot), "ShareRootLongUtf8_Volume");
		result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(relativePath), relativePath, pathLength, path, FL_WIN32_FILE_PATH_UT_LONG_SHARE_BUFFER_LENGTH, pathBuffer);
		FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedRelative), "ShareRootLongUtf8_BaseFullyQualified");
		if (*failCount != initialFailCount)
		{
			printf("  prefix: \"%s\"\n", prefixes[i]);
		}
	}
}

// A complete volume root that ends directly before a page that can not be accessed is found
// without reading past it, as a path and as a base path.
static void FlWin32FilePathUtEndGuardedRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_END_GUARDED_ROOT_CASES) / sizeof(FL_WIN32_FILE_PATH_UT_END_GUARDED_ROOT_CASES[0]); i++)
	{
		const FlWin32FilePathUtEndGuardedRootCase* testCase = &FL_WIN32_FILE_PATH_UT_END_GUARDED_ROOT_CASES[i];
		SIZE_T pathLength = wcslen(testCase->path);
		void* pathBlock = NULL;
		const WCHAR* path = (const WCHAR*)FlWin32FilePathUtEndGuardedCopy(testCase->path, pathLength * sizeof(WCHAR), &pathBlock);
		FL_UT_CHECK(path != NULL, "EndGuardedRoot_Allocate");
		if (path != NULL)
		{
			size_t initialFailCount = *failCount;
			WCHAR pathBuffer[MAX_PATH];
			FL_UT_CHECK(FlWin32IsPathFullyQualified(pathLength, path) == TRUE, "EndGuardedRoot_IsFullyQualified");
			SIZE_T result = FlWin32GetVolumeDirectoryPath(pathLength, path, 0, NULL, MAX_PATH, pathBuffer);
			FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, testCase->expectedVolume), "EndGuardedRoot_Volume");
			result = FlWin32GetFullyQualifiedPath(pathLength, path, 0, NULL, MAX_PATH, pathBuffer);
			FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, testCase->expectedFullyQualified), "EndGuardedRoot_FullyQualified");
			result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(FL_WIN32_FILE_PATH_UT_RELATIVE_PATH), FL_WIN32_FILE_PATH_UT_RELATIVE_PATH, pathLength, path, MAX_PATH, pathBuffer);
			FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, testCase->expectedVolume), "EndGuardedRoot_BaseVolume");
			result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(FL_WIN32_FILE_PATH_UT_RELATIVE_PATH), FL_WIN32_FILE_PATH_UT_RELATIVE_PATH, pathLength, path, MAX_PATH, pathBuffer);
			FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, testCase->expectedRelative), "EndGuardedRoot_BaseFullyQualified");
			if (*failCount != initialFailCount)
			{
				printf("  path: \"%ls\"\n", testCase->path);
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(pathBlock);
	}
}

static void FlWin32FilePathUtEndGuardedRootUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char relativePath[] = "foo";
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_END_GUARDED_ROOT_CASES) / sizeof(FL_WIN32_FILE_PATH_UT_END_GUARDED_ROOT_CASES[0]); i++)
	{
		const FlWin32FilePathUtEndGuardedRootCase* testCase = &FL_WIN32_FILE_PATH_UT_END_GUARDED_ROOT_CASES[i];
		char pathUtf8[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		char expectedVolume[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		char expectedFullyQualified[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		char expectedRelative[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		SIZE_T pathLength = FlWin32FilePathUtAsciiToUtf8(testCase->path, pathUtf8);
		(void)FlWin32FilePathUtAsciiToUtf8(testCase->expectedVolume, expectedVolume);
		(void)FlWin32FilePathUtAsciiToUtf8(testCase->expectedFullyQualified, expectedFullyQualified);
		(void)FlWin32FilePathUtAsciiToUtf8(testCase->expectedRelative, expectedRelative);
		void* pathBlock = NULL;
		const char* path = (const char*)FlWin32FilePathUtEndGuardedCopy(pathUtf8, pathLength, &pathBlock);
		FL_UT_CHECK(path != NULL, "EndGuardedRootUtf8_Allocate");
		if (path != NULL)
		{
			size_t initialFailCount = *failCount;
			char pathBuffer[MAX_PATH];
			FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(pathLength, path) == TRUE, "EndGuardedRootUtf8_IsFullyQualified");
			SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(pathLength, path, 0, NULL, MAX_PATH, pathBuffer);
			FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedVolume), "EndGuardedRootUtf8_Volume");
			result = FlWin32GetFullyQualifiedPathUtf8(pathLength, path, 0, NULL, MAX_PATH, pathBuffer);
			FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedFullyQualified), "EndGuardedRootUtf8_FullyQualified");
			result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(relativePath), relativePath, pathLength, path, MAX_PATH, pathBuffer);
			FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedVolume), "EndGuardedRootUtf8_BaseVolume");
			result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(relativePath), relativePath, pathLength, path, MAX_PATH, pathBuffer);
			FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedRelative), "EndGuardedRootUtf8_BaseFullyQualified");
			if (*failCount != initialFailCount)
			{
				printf("  path: \"%s\"\n", pathUtf8);
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(pathBlock);
	}
}

// The base path may be NULL when its length is zero. An absolute path needs no base path, and a
// relative path can not be resolved without one.
static void FlWin32FilePathUtNullBasePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR relativePath[] = L"foo";
	static const WCHAR absolutePath[] = L"C:\\foo";
	WCHAR pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(relativePath), relativePath, 0, NULL, MAX_PATH, pathBuffer) == 0, "NullBasePath_FullyQualifiedRelative");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(0, L"", 0, NULL, MAX_PATH, pathBuffer) == 0, "NullBasePath_FullyQualifiedEmpty");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(absolutePath), absolutePath, 0, NULL, 0, NULL) == FL_WSTR_LEN(absolutePath), "NullBasePath_FullyQualifiedRequiredLength");
	SIZE_T result = FlWin32GetFullyQualifiedPath(FL_WSTR_LEN(absolutePath), absolutePath, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\foo"), "NullBasePath_FullyQualifiedAbsolute");
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(relativePath), relativePath, 0, NULL, MAX_PATH, pathBuffer) == 0, "NullBasePath_VolumeRelative");
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPath(0, L"", 0, NULL, MAX_PATH, pathBuffer) == 0, "NullBasePath_VolumeEmpty");
	result = FlWin32GetVolumeDirectoryPath(FL_WSTR_LEN(absolutePath), absolutePath, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, L"C:\\"), "NullBasePath_VolumeAbsolute");
}

static void FlWin32FilePathUtNullBasePathUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char relativePath[] = "foo";
	static const char absolutePath[] = "C:\\foo";
	char pathBuffer[MAX_PATH];
	FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(relativePath), relativePath, 0, NULL, MAX_PATH, pathBuffer) == 0, "NullBasePathUtf8_FullyQualifiedRelative");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(0, "", 0, NULL, MAX_PATH, pathBuffer) == 0, "NullBasePathUtf8_FullyQualifiedEmpty");
	FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(absolutePath), absolutePath, 0, NULL, 0, NULL) == FL_STR_LEN(absolutePath), "NullBasePathUtf8_FullyQualifiedRequiredLength");
	SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(FL_STR_LEN(absolutePath), absolutePath, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\foo"), "NullBasePathUtf8_FullyQualifiedAbsolute");
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(relativePath), relativePath, 0, NULL, MAX_PATH, pathBuffer) == 0, "NullBasePathUtf8_VolumeRelative");
	FL_UT_CHECK(FlWin32GetVolumeDirectoryPathUtf8(0, "", 0, NULL, MAX_PATH, pathBuffer) == 0, "NullBasePathUtf8_VolumeEmpty");
	result = FlWin32GetVolumeDirectoryPathUtf8(FL_STR_LEN(absolutePath), absolutePath, 0, NULL, MAX_PATH, pathBuffer);
	FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, "C:\\"), "NullBasePathUtf8_VolumeAbsolute");
}

// A relative path can not be resolved against a base path that has no volume root, and nothing is
// written outside the buffer of the caller. The base path ends directly before a page that can not
// be accessed, so a read past its length faults.
static void FlWin32FilePathUtNonAbsoluteBasePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_NON_ABSOLUTE_BASE_PATHS) / sizeof(FL_WIN32_FILE_PATH_UT_NON_ABSOLUTE_BASE_PATHS[0]); i++)
	{
		SIZE_T basePathLength = wcslen(FL_WIN32_FILE_PATH_UT_NON_ABSOLUTE_BASE_PATHS[i]);
		void* basePathBlock = NULL;
		const WCHAR* basePath = (const WCHAR*)FlWin32FilePathUtEndGuardedCopy(FL_WIN32_FILE_PATH_UT_NON_ABSOLUTE_BASE_PATHS[i], basePathLength * sizeof(WCHAR), &basePathBlock);
		FL_UT_CHECK(basePath != NULL, "NonAbsoluteBasePath_Allocate");
		for (size_t j = 0; basePath != NULL && j < sizeof(FL_WIN32_FILE_PATH_UT_RELATIVE_PATHS) / sizeof(FL_WIN32_FILE_PATH_UT_RELATIVE_PATHS[0]); j++)
		{
			const WCHAR* path = FL_WIN32_FILE_PATH_UT_RELATIVE_PATHS[j];
			SIZE_T pathLength = wcslen(path);
			WCHAR output[FL_WIN32_FILE_PATH_UT_GUARD_LENGTH + MAX_PATH + FL_WIN32_FILE_PATH_UT_GUARD_LENGTH];
			for (size_t k = 0; k < sizeof(output) / sizeof(output[0]); k++)
			{
				output[k] = (WCHAR)FL_WIN32_FILE_PATH_UT_SENTINEL;
			}

			size_t initialFailCount = *failCount;
			FL_UT_CHECK(FlWin32GetFullyQualifiedPath(pathLength, path, basePathLength, basePath, MAX_PATH, output + FL_WIN32_FILE_PATH_UT_GUARD_LENGTH) == 0, "NonAbsoluteBasePath_FullyQualified");
			FL_UT_CHECK(FlWin32GetFullyQualifiedPath(pathLength, path, basePathLength, basePath, 0, NULL) == 0, "NonAbsoluteBasePath_FullyQualifiedRequiredLength");
			FL_UT_CHECK(FlWin32GetVolumeDirectoryPath(pathLength, path, basePathLength, basePath, MAX_PATH, output + FL_WIN32_FILE_PATH_UT_GUARD_LENGTH) == 0, "NonAbsoluteBasePath_Volume");
			BOOL isOutputUnwritten = TRUE;
			for (size_t k = 0; k < sizeof(output) / sizeof(output[0]); k++)
			{
				if (output[k] != (WCHAR)FL_WIN32_FILE_PATH_UT_SENTINEL)
				{
					isOutputUnwritten = FALSE;
				}
			}
			FL_UT_CHECK(isOutputUnwritten, "NonAbsoluteBasePath_Unwritten");
			if (*failCount != initialFailCount)
			{
				printf("  path: \"%ls\" base path: \"%ls\"\n", path, FL_WIN32_FILE_PATH_UT_NON_ABSOLUTE_BASE_PATHS[i]);
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(basePathBlock);
	}
}

static void FlWin32FilePathUtNonAbsoluteBasePathUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_NON_ABSOLUTE_BASE_PATHS) / sizeof(FL_WIN32_FILE_PATH_UT_NON_ABSOLUTE_BASE_PATHS[0]); i++)
	{
		char basePathUtf8[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		SIZE_T basePathLength = FlWin32FilePathUtAsciiToUtf8(FL_WIN32_FILE_PATH_UT_NON_ABSOLUTE_BASE_PATHS[i], basePathUtf8);
		void* basePathBlock = NULL;
		const char* basePath = (const char*)FlWin32FilePathUtEndGuardedCopy(basePathUtf8, basePathLength, &basePathBlock);
		FL_UT_CHECK(basePath != NULL, "NonAbsoluteBasePathUtf8_Allocate");
		for (size_t j = 0; basePath != NULL && j < sizeof(FL_WIN32_FILE_PATH_UT_RELATIVE_PATHS) / sizeof(FL_WIN32_FILE_PATH_UT_RELATIVE_PATHS[0]); j++)
		{
			char path[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
			SIZE_T pathLength = FlWin32FilePathUtAsciiToUtf8(FL_WIN32_FILE_PATH_UT_RELATIVE_PATHS[j], path);
			char output[FL_WIN32_FILE_PATH_UT_GUARD_LENGTH + MAX_PATH + FL_WIN32_FILE_PATH_UT_GUARD_LENGTH];
			memset(output, FL_WIN32_FILE_PATH_UT_SENTINEL, sizeof(output));

			size_t initialFailCount = *failCount;
			FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(pathLength, path, basePathLength, basePath, MAX_PATH, output + FL_WIN32_FILE_PATH_UT_GUARD_LENGTH) == 0, "NonAbsoluteBasePathUtf8_FullyQualified");
			FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(pathLength, path, basePathLength, basePath, 0, NULL) == 0, "NonAbsoluteBasePathUtf8_FullyQualifiedRequiredLength");
			FL_UT_CHECK(FlWin32GetVolumeDirectoryPathUtf8(pathLength, path, basePathLength, basePath, MAX_PATH, output + FL_WIN32_FILE_PATH_UT_GUARD_LENGTH) == 0, "NonAbsoluteBasePathUtf8_Volume");
			BOOL isOutputUnwritten = TRUE;
			for (size_t k = 0; k < sizeof(output); k++)
			{
				if (output[k] != FL_WIN32_FILE_PATH_UT_SENTINEL)
				{
					isOutputUnwritten = FALSE;
				}
			}
			FL_UT_CHECK(isOutputUnwritten, "NonAbsoluteBasePathUtf8_Unwritten");
			if (*failCount != initialFailCount)
			{
				printf("  path: \"%s\" base path: \"%s\"\n", path, basePathUtf8);
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(basePathBlock);
	}
}

// A relative path resolved against a volume GUID base path keeps the "\\?\" prefix, without which a
// volume GUID path is not valid, however short the result is. The base path ends directly before a
// page that can not be accessed, so a read past its length faults.
static void FlWin32FilePathUtVolumeGuidBasePath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_VOLUME_GUID_BASE_CASES) / sizeof(FL_WIN32_FILE_PATH_UT_VOLUME_GUID_BASE_CASES[0]); i++)
	{
		const FlWin32FilePathUtVolumeGuidBaseCase* testCase = &FL_WIN32_FILE_PATH_UT_VOLUME_GUID_BASE_CASES[i];
		SIZE_T pathLength = wcslen(testCase->path);
		SIZE_T basePathLength = wcslen(testCase->basePath);
		void* basePathBlock = NULL;
		const WCHAR* basePath = (const WCHAR*)FlWin32FilePathUtEndGuardedCopy(testCase->basePath, basePathLength * sizeof(WCHAR), &basePathBlock);
		FL_UT_CHECK(basePath != NULL, "VolumeGuidBasePath_Allocate");
		if (basePath != NULL)
		{
			size_t initialFailCount = *failCount;
			WCHAR pathBuffer[MAX_PATH];
			SIZE_T result = FlWin32GetFullyQualifiedPath(pathLength, testCase->path, basePathLength, basePath, MAX_PATH, pathBuffer);
			if (testCase->expected != NULL)
			{
				FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, testCase->expected), "VolumeGuidBasePath");
				FL_UT_CHECK(FlWin32GetFullyQualifiedPath(pathLength, testCase->path, basePathLength, basePath, 0, NULL) == wcslen(testCase->expected), "VolumeGuidBasePath_RequiredLength");
			}
			else
			{
				FL_UT_CHECK(result == 0, "VolumeGuidBasePath_Rejected");
			}
			if (*failCount != initialFailCount)
			{
				printf("  path: \"%ls\" base path: \"%ls\"\n", testCase->path, testCase->basePath);
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(basePathBlock);
	}
}

static void FlWin32FilePathUtVolumeGuidBasePathUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_VOLUME_GUID_BASE_CASES) / sizeof(FL_WIN32_FILE_PATH_UT_VOLUME_GUID_BASE_CASES[0]); i++)
	{
		const FlWin32FilePathUtVolumeGuidBaseCase* testCase = &FL_WIN32_FILE_PATH_UT_VOLUME_GUID_BASE_CASES[i];
		char path[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		char basePathUtf8[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		char expected[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		SIZE_T pathLength = FlWin32FilePathUtAsciiToUtf8(testCase->path, path);
		SIZE_T basePathLength = FlWin32FilePathUtAsciiToUtf8(testCase->basePath, basePathUtf8);
		SIZE_T expectedLength = 0;
		if (testCase->expected != NULL)
		{
			expectedLength = FlWin32FilePathUtAsciiToUtf8(testCase->expected, expected);
		}
		void* basePathBlock = NULL;
		const char* basePath = (const char*)FlWin32FilePathUtEndGuardedCopy(basePathUtf8, basePathLength, &basePathBlock);
		FL_UT_CHECK(basePath != NULL, "VolumeGuidBasePathUtf8_Allocate");
		if (basePath != NULL)
		{
			size_t initialFailCount = *failCount;
			char pathBuffer[MAX_PATH];
			SIZE_T result = FlWin32GetFullyQualifiedPathUtf8(pathLength, path, basePathLength, basePath, MAX_PATH, pathBuffer);
			if (testCase->expected != NULL)
			{
				FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expected), "VolumeGuidBasePathUtf8");
				FL_UT_CHECK(FlWin32GetFullyQualifiedPathUtf8(pathLength, path, basePathLength, basePath, 0, NULL) == expectedLength, "VolumeGuidBasePathUtf8_RequiredLength");
			}
			else
			{
				FL_UT_CHECK(result == 0, "VolumeGuidBasePathUtf8_Rejected");
			}
			if (*failCount != initialFailCount)
			{
				printf("  path: \"%s\" base path: \"%s\"\n", path, basePathUtf8);
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(basePathBlock);
	}
}

// ============================================================================
// Volume GUID paths with the "\??\" prefix
// ============================================================================

// One case of the tests of volume GUID paths with the "\??\" prefix: a path, a base path or NULL
// for none, whether the path is fully qualified, and its expected volume root and fully qualified
// form, each NULL when the path is expected to be rejected.
typedef struct FlWin32FilePathUtNtVolumeGuidCase
{
	const WCHAR* path;
	const WCHAR* basePath;
	BOOL isFullyQualified;
	const WCHAR* expectedVolume;
	const WCHAR* expectedFullyQualified;
} FlWin32FilePathUtNtVolumeGuidCase;

static const FlWin32FilePathUtNtVolumeGuidCase FL_WIN32_FILE_PATH_UT_NT_VOLUME_GUID_CASES[] =
{
	// The root and a path on the volume keep the "\??\" prefix, which a volume GUID path needs.
	{ L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\", NULL, TRUE, L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\", L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\" },
	{ L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\foo", NULL, TRUE, L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\", L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\foo" },

	// The keyword is matched in any letter case, and the hexadecimal digits in either case.
	{ L"\\??\\volume{ABCDEF01-ABCD-EF01-abcd-ef0123456789}\\foo/bar\\.\\baz\\..", NULL, FALSE, L"\\??\\volume{ABCDEF01-ABCD-EF01-abcd-ef0123456789}\\", L"\\??\\volume{ABCDEF01-ABCD-EF01-abcd-ef0123456789}\\foo\\bar" },

	// ".." can not leave the root.
	{ L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\..", NULL, FALSE, NULL, NULL },

	// A root without its separator, a GUID with a character that is not a hexadecimal digit, and
	// a misspelled keyword are not volume roots.
	{ L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}", NULL, FALSE, NULL, NULL },
	{ L"\\??\\Volume{1234567Z-1234-1234-1234-123456789abc}\\foo", NULL, FALSE, NULL, NULL },
	{ L"\\??\\Volumx{12345678-1234-1234-1234-123456789abc}\\foo", NULL, FALSE, NULL, NULL },

	// A relative path is resolved against a "\??\" volume GUID base path, which keeps its prefix.
	{ L"foo", L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\dir", FALSE, L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\", L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\dir\\foo" },
	{ L"..\\foo", L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\dir", FALSE, L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\", L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\foo" },
	{ L"..", L"\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\", FALSE, NULL, NULL }
};

// Volume GUID paths with the "\??\" prefix are recognized like those with the "\\?\" prefix. The
// path and the base path end directly before a page that can not be accessed, so a read past their
// lengths faults.
static void FlWin32FilePathUtNtVolumeGuid(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_NT_VOLUME_GUID_CASES) / sizeof(FL_WIN32_FILE_PATH_UT_NT_VOLUME_GUID_CASES[0]); i++)
	{
		const FlWin32FilePathUtNtVolumeGuidCase* testCase = &FL_WIN32_FILE_PATH_UT_NT_VOLUME_GUID_CASES[i];
		SIZE_T pathLength = wcslen(testCase->path);
		SIZE_T basePathLength = (testCase->basePath != NULL) ? wcslen(testCase->basePath) : 0;
		void* pathBlock = NULL;
		void* basePathBlock = NULL;
		const WCHAR* path = (const WCHAR*)FlWin32FilePathUtEndGuardedCopy(testCase->path, pathLength * sizeof(WCHAR), &pathBlock);
		const WCHAR* basePath = (testCase->basePath != NULL) ? (const WCHAR*)FlWin32FilePathUtEndGuardedCopy(testCase->basePath, basePathLength * sizeof(WCHAR), &basePathBlock) : NULL;
		FL_UT_CHECK(path != NULL && (testCase->basePath == NULL || basePath != NULL), "NtVolumeGuid_Allocate");
		if (path != NULL && (testCase->basePath == NULL || basePath != NULL))
		{
			size_t initialFailCount = *failCount;
			WCHAR pathBuffer[MAX_PATH];
			FL_UT_CHECK(FlWin32IsPathFullyQualified(pathLength, path) == testCase->isFullyQualified, "NtVolumeGuid_IsFullyQualified");
			SIZE_T result = FlWin32GetVolumeDirectoryPath(pathLength, path, basePathLength, basePath, MAX_PATH, pathBuffer);
			if (testCase->expectedVolume != NULL)
			{
				FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, testCase->expectedVolume), "NtVolumeGuid_Volume");
			}
			else
			{
				FL_UT_CHECK(result == 0, "NtVolumeGuid_VolumeRejected");
			}
			result = FlWin32GetFullyQualifiedPath(pathLength, path, basePathLength, basePath, MAX_PATH, pathBuffer);
			if (testCase->expectedFullyQualified != NULL)
			{
				FL_UT_CHECK(FlFilePathEqW(result, pathBuffer, testCase->expectedFullyQualified), "NtVolumeGuid_FullyQualified");
			}
			else
			{
				FL_UT_CHECK(result == 0, "NtVolumeGuid_FullyQualifiedRejected");
			}
			if (*failCount != initialFailCount)
			{
				printf("  path: \"%ls\" base path: \"%ls\"\n", testCase->path, (testCase->basePath != NULL) ? testCase->basePath : L"");
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(pathBlock);
		FlWin32FilePathUtFreeGuardedCopy(basePathBlock);
	}
}

static void FlWin32FilePathUtNtVolumeGuidUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t i = 0; i < sizeof(FL_WIN32_FILE_PATH_UT_NT_VOLUME_GUID_CASES) / sizeof(FL_WIN32_FILE_PATH_UT_NT_VOLUME_GUID_CASES[0]); i++)
	{
		const FlWin32FilePathUtNtVolumeGuidCase* testCase = &FL_WIN32_FILE_PATH_UT_NT_VOLUME_GUID_CASES[i];
		char pathUtf8[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		char basePathUtf8[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		char expectedVolume[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		char expectedFullyQualified[FL_WIN32_FILE_PATH_UT_UTF8_BUFFER_LENGTH];
		SIZE_T pathLength = FlWin32FilePathUtAsciiToUtf8(testCase->path, pathUtf8);
		SIZE_T basePathLength = 0;
		basePathUtf8[0] = '\0';
		if (testCase->basePath != NULL)
		{
			basePathLength = FlWin32FilePathUtAsciiToUtf8(testCase->basePath, basePathUtf8);
		}
		if (testCase->expectedVolume != NULL)
		{
			(void)FlWin32FilePathUtAsciiToUtf8(testCase->expectedVolume, expectedVolume);
		}
		if (testCase->expectedFullyQualified != NULL)
		{
			(void)FlWin32FilePathUtAsciiToUtf8(testCase->expectedFullyQualified, expectedFullyQualified);
		}
		void* pathBlock = NULL;
		void* basePathBlock = NULL;
		const char* path = (const char*)FlWin32FilePathUtEndGuardedCopy(pathUtf8, pathLength, &pathBlock);
		const char* basePath = (testCase->basePath != NULL) ? (const char*)FlWin32FilePathUtEndGuardedCopy(basePathUtf8, basePathLength, &basePathBlock) : NULL;
		FL_UT_CHECK(path != NULL && (testCase->basePath == NULL || basePath != NULL), "NtVolumeGuidUtf8_Allocate");
		if (path != NULL && (testCase->basePath == NULL || basePath != NULL))
		{
			size_t initialFailCount = *failCount;
			char pathBuffer[MAX_PATH];
			FL_UT_CHECK(FlWin32IsPathFullyQualifiedUtf8(pathLength, path) == testCase->isFullyQualified, "NtVolumeGuidUtf8_IsFullyQualified");
			SIZE_T result = FlWin32GetVolumeDirectoryPathUtf8(pathLength, path, basePathLength, basePath, MAX_PATH, pathBuffer);
			if (testCase->expectedVolume != NULL)
			{
				FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedVolume), "NtVolumeGuidUtf8_Volume");
			}
			else
			{
				FL_UT_CHECK(result == 0, "NtVolumeGuidUtf8_VolumeRejected");
			}
			result = FlWin32GetFullyQualifiedPathUtf8(pathLength, path, basePathLength, basePath, MAX_PATH, pathBuffer);
			if (testCase->expectedFullyQualified != NULL)
			{
				FL_UT_CHECK(FlFilePathEq8(result, pathBuffer, expectedFullyQualified), "NtVolumeGuidUtf8_FullyQualified");
			}
			else
			{
				FL_UT_CHECK(result == 0, "NtVolumeGuidUtf8_FullyQualifiedRejected");
			}
			if (*failCount != initialFailCount)
			{
				printf("  path: \"%s\" base path: \"%s\"\n", pathUtf8, basePathUtf8);
			}
		}
		FlWin32FilePathUtFreeGuardedCopy(pathBlock);
		FlWin32FilePathUtFreeGuardedCopy(basePathBlock);
	}
}

// ============================================================================
// Run function
// ============================================================================

void FlWin32FilePathUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// FlWin32IsPathFullyQualified
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedDriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedDriveSimple);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedDriveDeep);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUncRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUncPath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedExtendedDrive);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedExtendedUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedNtNamespace);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedVolumeGuid);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedRootRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedDriveRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedEmpty);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedEmptyComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedNonCDriveFilePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedSimpleFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedSimpleFilePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedServerFilePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedDotComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedDotDotComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedTrailingSep);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedForwardSlash);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedLowercaseDrive);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedExactMaxPathMinus1);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedExactMaxPath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedExtendedPrefixLongPath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedNtNamespaceUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUncNoTrailingSlash);

	// FlWin32IsPathFullyQualifiedUtf8
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8DriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8DriveSimple);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8DriveDeep);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8UncRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8UncPath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8ExtendedDrive);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8ExtendedUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8NtNamespace);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8VolumeGuid);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8Relative);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8RootRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8DriveRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8Empty);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8EmptyComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8NonCDriveFilePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8SimpleFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8SimpleFilePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8ServerFilePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8DotComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8DotDotComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8TrailingSep);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8ForwardSlash);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8LowercaseDrive);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8ExactMaxPathMinus1);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8ExactMaxPath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8ExtendedPrefixLongPath);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8NtNamespaceUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsFullyQualifiedUtf8UncNoTrailingSlash);
	FL_UT_RUN_CASE(FlWin32FilePathUtIsNotFullyQualifiedUtf8MultiByteOverMaxPath);

	// FlWin32GetFullyQualifiedPath
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedClean);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedTrailingSep);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedEmptyComponents);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedDotComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedDotDotComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedForwardSlash);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRemoveExtendedPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRemoveNtPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAbsoluteIgnoresBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeToBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeDotOnly);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedBufferSizing);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedBothEmpty);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeEmptyBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedDotDotAboveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRemoveExtraExtendedPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRemoveExtendedPrefixRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAddExtendedPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAddExtendedPrefixRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAddExtendedPrefixUncRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedNonCDriveRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedBaseTrailingSep);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedBackFromBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedBackFromBaseDotSuffix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedServerRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedSimpleRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedDriveRootAsPath);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedDotDotToDriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedDotDotAboveDriveRootRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedMultipleDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRemoveExtendedPrefixUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedVolumeGuid);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedForwardSlashBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeDotSlash);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedExactlyMaxPathMinus1);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedExactlyMaxPath);

	// FlWin32GetFullyQualifiedPathUtf8
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8Clean);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8TrailingSep);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8EmptyComponents);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8DotComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8DotDotComponent);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8ForwardSlash);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RemoveExtendedPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RemoveNtPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8Unc);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteIgnoresBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeToBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotOnly);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8BufferSizing);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8BothEmpty);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeEmptyBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8DotDotAboveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RemoveExtraExtendedPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RemoveExtendedPrefixRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AddExtendedPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AddExtendedPrefixRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AddExtendedPrefixUncRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8NonCDriveRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8BaseTrailingSep);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8BackFromBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8BackFromBaseDotSuffix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8ServerRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8SimpleRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8DriveRootAsPath);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8DotDotToDriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8DotDotAboveDriveRootRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8MultipleDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RemoveExtendedPrefixUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8VolumeGuid);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8ForwardSlashBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotSlash);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8ExactlyMaxPathMinus1);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8ExactlyMaxPath);

	// FlWin32GetVolumeDirectoryPath
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryDrive);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryDriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryExtendedUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryRemoveExtendedPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryFromBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryBothEmpty);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryRelativeNoBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryBufferSizing);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryExtendedPrefixRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryNonCDriveRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryBaseTrailingSep);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryBackFromBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryBackFromBaseDotSuffix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryOtherDriveAbsolutePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryServerRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectorySimpleRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryNtNamespace);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryVolumeGuid);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryDriveRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryForwardSlash);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUncNoTrailingSlash);

	// FlWin32GetVolumeDirectoryPathUtf8
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8Drive);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8DriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8Unc);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8ExtendedUnc);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8RemoveExtendedPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8FromBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8BothEmpty);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8RelativeNoBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8BufferSizing);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8ExtendedPrefixRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8NonCDriveRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8BaseTrailingSep);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8BackFromBase);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8BackFromBaseDotSuffix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8OtherDriveAbsolutePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8ServerRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8SimpleRelativeFileName);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8NtNamespace);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8VolumeGuid);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8DriveRelative);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8ForwardSlash);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8UncNoTrailingSlash);

	// Backtracking above volume root - FlWin32GetFullyQualifiedPath
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUncRootDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedExtendedDriveDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedExtendedUncDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedDotDotAboveUncRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedDotDotAboveExtendedDriveRoot);

	// Backtracking above volume root - FlWin32GetFullyQualifiedPathUtf8
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8UncRootDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8ExtendedDriveDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8ExtendedUncDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8DotDotAboveUncRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8DotDotAboveExtendedDriveRoot);

	// Backtracking above volume root - FlWin32GetVolumeDirectoryPath
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryDotDotAboveDriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryDotDotAboveUncRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryDotDotAboveExtendedDriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryTooManyDotDotDrive);

	// Backtracking above volume root - FlWin32GetVolumeDirectoryPathUtf8
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8DotDotAboveDriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8DotDotAboveUncRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8DotDotAboveExtendedDriveRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8TooManyDotDotDrive);

	// Simple absolute path dot removal
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAbsoluteDotMiddle);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAbsoluteDotAtRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAbsoluteUncDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteDotMiddle);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteDotAtRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteUncDot);

	// Simple relative path dot removal
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeDotPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeDotAlone);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeDotSuffix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotAlone);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotSuffix);

	// Absolute path multiple dot removal
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAbsoluteDotAndDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAbsoluteDotDotAfterDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedAbsoluteMultipleDotAndDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteDotAndDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteDotDotAfterDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8AbsoluteMultipleDotAndDotDot);

	// Relative path multiple dot removal
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeDotDotAndDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeDotAfterDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedRelativeDotBetween);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotDotAndDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotAfterDotDot);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8RelativeDotBetween);

	// Trying to switch server share from relative path
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedSwitchServerShare);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetFullyQualifiedUtf8SwitchServerShare);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectorySwitchServerShare);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8SwitchServerShare);

	// Weird server paths
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryWeirdServerDriveAsSvr);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryWeirdServerDriveAsShr);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryWeirdServerUncAsShr);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryWeirdServerVolumeAsShr);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8WeirdServerDriveAsSvr);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8WeirdServerDriveAsShr);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8WeirdServerUncAsShr);
	FL_UT_RUN_CASE(FlWin32FilePathUtGetVolumeDirectoryUtf8WeirdServerVolumeAsShr);

	// Invalid root directory path detection
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootUncNoServer);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootTwoLetterDrive);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedTwoLetterDrive);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootBackslashAsDrive);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootFourBackslashPrefix);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootDriveMissingColon);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedDriveMissingColon);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedUncTypo);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedUncNoServer);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedVolumeMisspelled);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedVolumeGuidNoBraces);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedVolumeGuidExtraChar);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedVolumeTypo);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedVolumeGuidInvalidChar);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedVolumeGuidMissingBrace);
	FL_UT_RUN_CASE(FlWin32FilePathUtInvalidRootExtendedVolumeWildcard);

	// Input range and base path validation
	FL_UT_RUN_CASE(FlWin32FilePathUtUnterminatedRootEndGuarded);
	FL_UT_RUN_CASE(FlWin32FilePathUtUnterminatedRootEndGuardedUtf8);
	FL_UT_RUN_CASE(FlWin32FilePathUtSeparatorAfterShare);
	FL_UT_RUN_CASE(FlWin32FilePathUtSeparatorAfterShareUtf8);
	FL_UT_RUN_CASE(FlWin32FilePathUtShareRootBaseParent);
	FL_UT_RUN_CASE(FlWin32FilePathUtShareRootBaseParentUtf8);
	FL_UT_RUN_CASE(FlWin32FilePathUtShareRootLong);
	FL_UT_RUN_CASE(FlWin32FilePathUtShareRootLongUtf8);
	FL_UT_RUN_CASE(FlWin32FilePathUtEndGuardedRoot);
	FL_UT_RUN_CASE(FlWin32FilePathUtEndGuardedRootUtf8);
	FL_UT_RUN_CASE(FlWin32FilePathUtNullBasePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtNullBasePathUtf8);
	FL_UT_RUN_CASE(FlWin32FilePathUtNonAbsoluteBasePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtNonAbsoluteBasePathUtf8);
	FL_UT_RUN_CASE(FlWin32FilePathUtVolumeGuidBasePath);
	FL_UT_RUN_CASE(FlWin32FilePathUtVolumeGuidBasePathUtf8);

	// Volume GUID paths with the "\??\" prefix
	FL_UT_RUN_CASE(FlWin32FilePathUtNtVolumeGuid);
	FL_UT_RUN_CASE(FlWin32FilePathUtNtVolumeGuidUtf8);
}
