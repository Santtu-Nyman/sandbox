/*
	Application data directory unit tests by Santtu S. Nyman.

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

		Unit tests for FlGetProgramDirectoryPathUtf16, FlGetApplicationDataDirectoryPathUtf16,
		FlGetProgramDirectoryPathUtf8, FlGetApplicationDataDirectoryPathUtf8, FlLoadFileUtf16,
		FlLoadFileUtf8, FlSaveFileUtf16, FlSaveFileUtf8, FlCreateDirectoryUtf16,
		FlCreateDirectoryUtf8, FlDeleteDirectoryUtf16, FlDeleteDirectoryUtf8,
		FlListDirectoryUtf16 and FlListDirectoryUtf8.

		The FlListDirectoryUtf16 and FlListDirectoryUtf8 tests list trees that they create in
		directories of their own, "FlApplicationDataUt_<process ID>_<name>" in the directory for
		temporary files, and the root directory of the volume of the directory for temporary files,
		whose content they only partly know. A list of FlListDirectoryUtf8 is checked against the
		list of FlListDirectoryUtf16 for the same directory, whose paths are converted to UTF-8 with
		WideCharToMultiByte.

		Every FlDeleteDirectoryUtf16 and FlDeleteDirectoryUtf8 test that can reach the deletion
		deletes only something strictly inside a directory of its own,
		"FlApplicationDataUt_<process ID>_<name>" in the directory for temporary files, so that a
		fault in the deletion can only harm what the tests created. The one exception,
		FlApplicationDataUtDeleteDirectoryOutsideTestDirectory, deletes a directory of another name
		to show that any directory can be deleted. Links and hard links in the deleted trees point
		to a second directory of the tests, whose content must survive.

		The expected paths are computed without the library: the program directory with
		GetModuleFileNameW and GetFullPathNameW, the user profile directory by calling
		GetUserProfileDirectoryW directly, and the UTF-8 forms of the paths with
		WideCharToMultiByte.

		The application data tests set the LOCALAPPDATA environment variable of the test process to
		the value each test needs, and restore the original value afterwards. They depend on the
		version resource of the test executable, ut/FlUt.rc, which makes the expected directory
		<LOCALAPPDATA>\Santtu S. Nyman\Foundation Library Unit Tests. That resource covers the
		selection of the language neutral StringTable over a German one that comes first and is
		named by the first Translation entry.

		The FlLoadFileUtf16 and FlLoadFileUtf8 tests create the files and directories that they load in the directory
		for temporary files, under names that begin with "FlApplicationDataUt_" and the ID of the
		test process, and delete them afterwards. The non-file case uses a named pipe that the test
		creates.

		Every FlSaveFileUtf16, FlSaveFileUtf8, FlCreateDirectoryUtf16 and FlCreateDirectoryUtf8 test that saves a file or creates a directory does so in a directory of its own, which it
		creates in the directory for temporary files under such a name too. The test counts the
		entries of that directory after the saves, so a temporary file that the function left
		behind fails the test. The saved files are read back with the system directly.

		The relative path tests create a directory of their own,
		"FlApplicationDataUt_<process ID>_<name>" in the directory for temporary files, and make it
		the current directory of the test process with SetCurrentDirectoryW, so that every relative
		path that they give to the functions resolves inside it. They restore the previous current
		directory before they remove the directory, also when a check fails.
*/

#include "FlUt.h"
#include "../include/FlApplicationData.h"
#include "../include/FlWin32FilePath.h"
#include "../include/FlUnicode.h"
#include <winioctl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// Capacity in WCHARs of the buffers of the tests, which hold the longest possible path and its
// terminating null character.
#define FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH 32768

// Value that the tests fill output buffers with, to detect writes the function must not make.
#define FL_APPLICATION_DATA_UT_SENTINEL ((WCHAR)0xFFFF)

// Value that the tests initialize length outputs with, to detect that they are written.
#define FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH ((size_t)0x5A5A5A5A)

// Length of the components of the long LOCALAPPDATA values, and their count in the long path test.
#define FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH 50
#define FL_APPLICATION_DATA_UT_LONG_PATH_COMPONENT_COUNT 6

// Length of the LOCALAPPDATA value that leaves no room for the directories that are appended to it.
#define FL_APPLICATION_DATA_UT_TOO_LONG_PATH_LENGTH 32744

static const WCHAR FL_APPLICATION_DATA_UT_VARIABLE[] = L"LOCALAPPDATA";
// The directories that the CompanyName and the ProductName of the version resource of the test
// executable, ut/FlUt.rc, name.
static const WCHAR FL_APPLICATION_DATA_UT_COMPANY_DIRECTORY[] = L"Santtu S. Nyman";
static const WCHAR FL_APPLICATION_DATA_UT_PRODUCT_DIRECTORY[] = L"Foundation Library Unit Tests";

static const WCHAR FL_APPLICATION_DATA_UT_USER_ENVIRONMENT_LIBRARY[] = L"userenv.dll";
static const WCHAR FL_APPLICATION_DATA_UT_EXTENDED_PREFIX[] = L"\\\\?\\";

typedef BOOL (WINAPI* FlApplicationDataUtGetUserProfileDirectoryProcedure)(HANDLE token, LPWSTR profileDirectory, LPDWORD profileDirectorySize);

// Allocates a buffer of FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH WCHARs filled with the sentinel.
static WCHAR* FlApplicationDataUtAllocatePathBuffer(void)
{
	WCHAR* buffer = (WCHAR*)malloc(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH * sizeof(WCHAR));
	if (buffer != NULL)
	{
		for (size_t i = 0; i < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH; i++)
		{
			buffer[i] = FL_APPLICATION_DATA_UT_SENTINEL;
		}
	}
	return buffer;
}

// Returns 1 when the first length WCHARs of buffer still hold the sentinel.
static int FlApplicationDataUtIsUnwritten(const WCHAR* buffer, size_t length)
{
	for (size_t i = 0; i < length; i++)
	{
		if (buffer[i] != FL_APPLICATION_DATA_UT_SENTINEL)
		{
			return 0;
		}
	}
	return 1;
}

// Returns 1 when a path of pathLength WCHARs equals a null-terminated expected path.
static int FlApplicationDataUtIsPathEqual(const WCHAR* path, size_t pathLength, const WCHAR* expected)
{
	return pathLength == wcslen(expected) && memcmp(path, expected, pathLength * sizeof(WCHAR)) == 0;
}

// Writes the directory of the test executable null-terminated to directory, a path buffer, as
// GetFullPathNameW normalizes it, and returns its length. Returns 0 on failure.
static size_t FlApplicationDataUtGetExpectedProgramDirectory(WCHAR* directory)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	if (path == NULL)
	{
		return 0;
	}

	size_t directoryLength = 0;
	DWORD pathLength = GetModuleFileNameW(NULL, path, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH);
	if (pathLength != 0 && pathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
	{
		size_t separatorOffset = pathLength;
		while (separatorOffset != 0 && path[separatorOffset - 1] != L'\\' && path[separatorOffset - 1] != L'/')
		{
			separatorOffset--;
		}
		if (separatorOffset > 1)
		{
			path[separatorOffset - 1] = L'\0';
			DWORD fullPathLength = GetFullPathNameW(path, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, directory, NULL);
			if (fullPathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
			{
				directoryLength = fullPathLength;
			}
		}
	}

	free(path);
	return directoryLength;
}

// Writes the profile directory of the user of the test process null-terminated to directory, a
// path buffer, and returns its length. Returns 0 on failure. Userenv.dll is unloaded again.
static size_t FlApplicationDataUtGetUserProfileDirectory(WCHAR* directory)
{
	HMODULE userEnvironmentModule = LoadLibraryExW(FL_APPLICATION_DATA_UT_USER_ENVIRONMENT_LIBRARY, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (userEnvironmentModule == NULL)
	{
		return 0;
	}

	size_t directoryLength = 0;
	FlApplicationDataUtGetUserProfileDirectoryProcedure getUserProfileDirectory = (FlApplicationDataUtGetUserProfileDirectoryProcedure)GetProcAddress(userEnvironmentModule, "GetUserProfileDirectoryW");
	if (getUserProfileDirectory != NULL)
	{
		DWORD directorySize = FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH;
		if (getUserProfileDirectory(GetCurrentProcessToken(), directory, &directorySize))
		{
			directoryLength = wcslen(directory);
		}
	}

	FreeLibrary(userEnvironmentModule);
	return directoryLength;
}

// Writes base + "\Santtu S. Nyman\Foundation Library Unit Tests", which are the directories that
// the version resource of the test executable names, null-terminated to expected, a path buffer,
// and returns its length. Returns 0 if the path does not fit in a path buffer.
static size_t FlApplicationDataUtBuildExpectedPath(const WCHAR* base, WCHAR* expected)
{
	size_t expectedLength = 0;
	size_t baseLength = wcslen(base);
	size_t companyLength = wcslen(FL_APPLICATION_DATA_UT_COMPANY_DIRECTORY);
	size_t productLength = wcslen(FL_APPLICATION_DATA_UT_PRODUCT_DIRECTORY);
	if (baseLength + 1 + companyLength + 1 + productLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
	{
		memcpy(expected, base, baseLength * sizeof(WCHAR));
		expectedLength = baseLength;
		expected[expectedLength++] = L'\\';
		memcpy(expected + expectedLength, FL_APPLICATION_DATA_UT_COMPANY_DIRECTORY, companyLength * sizeof(WCHAR));
		expectedLength += companyLength;
		expected[expectedLength++] = L'\\';
		memcpy(expected + expectedLength, FL_APPLICATION_DATA_UT_PRODUCT_DIRECTORY, productLength * sizeof(WCHAR));
		expectedLength += productLength;
		expected[expectedLength] = L'\0';
	}
	return expectedLength;
}

// Sets LOCALAPPDATA to value, or removes it when value is NULL. Returns 1 on success.
static int FlApplicationDataUtSetVariable(const WCHAR* value)
{
	if (SetEnvironmentVariableW(FL_APPLICATION_DATA_UT_VARIABLE, value))
	{
		return 1;
	}
	return value == NULL && GetLastError() == ERROR_ENVVAR_NOT_FOUND;
}

// Sets LOCALAPPDATA to value, or removes it when value is NULL, calls
// FlGetApplicationDataDirectoryPathUtf16 and restores the original LOCALAPPDATA. Returns 0 if the
// variable could not be set or restored, in which case result is not meaningful.
static int FlApplicationDataUtCallWithLocalAppData(const WCHAR* value, size_t pathBufferSize, WCHAR* pathBuffer, size_t* pathLength, HRESULT* result)
{
	*result = E_FAIL;
	WCHAR* originalValue = FlApplicationDataUtAllocatePathBuffer();
	if (originalValue == NULL)
	{
		return 0;
	}

	originalValue[0] = L'\0';
	SetLastError(ERROR_SUCCESS);
	DWORD originalLength = GetEnvironmentVariableW(FL_APPLICATION_DATA_UT_VARIABLE, originalValue, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH);
	int wasDefined = originalLength != 0 || GetLastError() != ERROR_ENVVAR_NOT_FOUND;

	int isSet = 0;
	if (originalLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH && FlApplicationDataUtSetVariable(value))
	{
		isSet = 1;
		*result = FlGetApplicationDataDirectoryPathUtf16(pathBufferSize, pathBuffer, pathLength);
	}

	int isRestored = FlApplicationDataUtSetVariable(wasDefined ? originalValue : NULL);
	free(originalValue);
	return isSet && isRestored;
}

/*
	Calls FlGetApplicationDataDirectoryPathUtf16 with LOCALAPPDATA set to value, or removed when
	value is NULL, and checks that the result is the expected base followed by
	"\Santtu S. Nyman\Foundation Library Unit Tests". When expectedBase is NULL, the
	expected base is the user profile directory. Also checks that the call leaves Userenv.dll
	unloaded when it was not loaded before the call.
*/
static void FlApplicationDataUtCheckApplicationDataPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount, const WCHAR* value, const WCHAR* expectedBase, const char* testName)
{
	WCHAR* base = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* expected = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(base != NULL && expected != NULL && path != NULL, testName);
	if (base != NULL && expected != NULL && path != NULL)
	{
		size_t baseLength = 0;
		if (expectedBase != NULL)
		{
			baseLength = wcslen(expectedBase);
			memcpy(base, expectedBase, (baseLength + 1) * sizeof(WCHAR));
		}
		else
		{
			baseLength = FlApplicationDataUtGetUserProfileDirectory(base);
		}
		FL_UT_CHECK(baseLength != 0, testName);

		size_t expectedLength = FlApplicationDataUtBuildExpectedPath(base, expected);
		FL_UT_CHECK(expectedLength != 0, testName);

		int isUserEnvironmentLoadedBefore = GetModuleHandleW(FL_APPLICATION_DATA_UT_USER_ENVIRONMENT_LIBRARY) != NULL;
		HRESULT result = E_FAIL;
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppData(value, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path, &pathLength, &result), testName);
		FL_UT_CHECK(result == S_OK, testName);
		FL_UT_CHECK(FlApplicationDataUtIsPathEqual(path, pathLength, expected), testName);
		FL_UT_CHECK(pathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH && path[pathLength] == FL_APPLICATION_DATA_UT_SENTINEL, testName);
		FL_UT_CHECK(FlWin32IsPathFullyQualified(pathLength, path), testName);
		if (!isUserEnvironmentLoadedBefore)
		{
			FL_UT_CHECK(GetModuleHandleW(FL_APPLICATION_DATA_UT_USER_ENVIRONMENT_LIBRARY) == NULL, testName);
		}
	}
	free(base);
	free(expected);
	free(path);
}

// ============================================================================
// FlGetProgramDirectoryPathUtf16
// ============================================================================

// The path is the directory of the test executable, fully qualified, without a trailing separator
// and without a terminating null character.
static void FlApplicationDataUtProgramDirectoryMatchesExecutable(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* expected = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ProgramDirectory_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtGetExpectedProgramDirectory(expected);
		FL_UT_CHECK(expectedLength != 0, "ProgramDirectory_Expected");

		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		HRESULT result = FlGetProgramDirectoryPathUtf16(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path, &pathLength);
		FL_UT_CHECK(result == S_OK, "ProgramDirectory_S_OK");
		FL_UT_CHECK(FlApplicationDataUtIsPathEqual(path, pathLength, expected), "ProgramDirectory_Path");
		FL_UT_CHECK(pathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH && path[pathLength] == FL_APPLICATION_DATA_UT_SENTINEL, "ProgramDirectory_NotNullTerminated");
		FL_UT_CHECK(pathLength != 0 && path[pathLength - 1] != L'\\', "ProgramDirectory_NoTrailingSeparator");
		FL_UT_CHECK(FlWin32IsPathFullyQualified(pathLength, path), "ProgramDirectory_FullyQualified");
	}
	free(expected);
	free(path);
}

// Calling with no buffer reports the required length.
static void FlApplicationDataUtProgramDirectoryQueryLength(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* expected = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(expected != NULL, "ProgramDirectoryQuery_Allocate");
	if (expected != NULL)
	{
		size_t expectedLength = FlApplicationDataUtGetExpectedProgramDirectory(expected);
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		HRESULT result = FlGetProgramDirectoryPathUtf16(0, NULL, &pathLength);
		FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "ProgramDirectoryQuery_InsufficientBuffer");
		FL_UT_CHECK(expectedLength != 0 && pathLength == expectedLength, "ProgramDirectoryQuery_Length");
	}
	free(expected);
}

// A buffer of exactly the length of the path is enough, because the path is not null-terminated.
static void FlApplicationDataUtProgramDirectoryExactBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* expected = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ProgramDirectoryExact_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtGetExpectedProgramDirectory(expected);
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		HRESULT result = FlGetProgramDirectoryPathUtf16(expectedLength, path, &pathLength);
		FL_UT_CHECK(result == S_OK, "ProgramDirectoryExact_S_OK");
		FL_UT_CHECK(FlApplicationDataUtIsPathEqual(path, pathLength, expected), "ProgramDirectoryExact_Path");
		FL_UT_CHECK(path[expectedLength] == FL_APPLICATION_DATA_UT_SENTINEL, "ProgramDirectoryExact_NoOverrun");
	}
	free(expected);
	free(path);
}

// A buffer one WCHAR too small receives nothing, and the required length is reported.
static void FlApplicationDataUtProgramDirectoryBufferTooSmall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* expected = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ProgramDirectorySmall_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtGetExpectedProgramDirectory(expected);
		FL_UT_CHECK(expectedLength != 0, "ProgramDirectorySmall_Expected");
		if (expectedLength != 0)
		{
			size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			HRESULT result = FlGetProgramDirectoryPathUtf16(expectedLength - 1, path, &pathLength);
			FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "ProgramDirectorySmall_InsufficientBuffer");
			FL_UT_CHECK(pathLength == expectedLength, "ProgramDirectorySmall_Length");
			FL_UT_CHECK(FlApplicationDataUtIsUnwritten(path, expectedLength + 1), "ProgramDirectorySmall_Unwritten");
		}
	}
	free(expected);
	free(path);
}

// Invalid argument combinations are rejected without writing anything but the length.
static void FlApplicationDataUtProgramDirectoryInvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR path[16];
	for (size_t i = 0; i < sizeof(path) / sizeof(path[0]); i++)
	{
		path[i] = FL_APPLICATION_DATA_UT_SENTINEL;
	}

	FL_UT_CHECK(FlGetProgramDirectoryPathUtf16(sizeof(path) / sizeof(path[0]), path, NULL) == E_INVALIDARG, "ProgramDirectoryInvalid_NullLength");
	FL_UT_CHECK(FlApplicationDataUtIsUnwritten(path, sizeof(path) / sizeof(path[0])), "ProgramDirectoryInvalid_NullLengthUnwritten");

	size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlGetProgramDirectoryPathUtf16(sizeof(path) / sizeof(path[0]), NULL, &pathLength) == E_INVALIDARG, "ProgramDirectoryInvalid_NullBuffer");
	FL_UT_CHECK(pathLength == 0, "ProgramDirectoryInvalid_NullBufferLength");

	FL_UT_CHECK(FlGetProgramDirectoryPathUtf16(0, NULL, NULL) == E_INVALIDARG, "ProgramDirectoryInvalid_AllNull");
}

// ============================================================================
// FlGetApplicationDataDirectoryPathUtf16
// ============================================================================

// LOCALAPPDATA is used as the base, the company and the product come from the language neutral
// StringTable instead of the German one that comes first, and Userenv.dll is not loaded.
static void FlApplicationDataUtLocalAppDataIsUsed(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"C:\\FlUt\\Local", L"C:\\FlUt\\Local", "LocalAppDataIsUsed");
}

// A trailing separator of LOCALAPPDATA does not double the separator.
static void FlApplicationDataUtLocalAppDataTrailingSeparator(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"C:\\FlUt\\Local\\\\", L"C:\\FlUt\\Local", "LocalAppDataTrailingSeparator");
}

// A volume root as LOCALAPPDATA keeps exactly one separator after the drive.
static void FlApplicationDataUtLocalAppDataVolumeRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"C:\\", L"C:", "LocalAppDataVolumeRoot");
}

// Forward slashes, "." and ".." in LOCALAPPDATA are normalized.
static void FlApplicationDataUtLocalAppDataNormalized(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"C:/FlUt/./Other/../Local", L"C:\\FlUt\\Local", "LocalAppDataNormalized");
}

// A UNC share root as LOCALAPPDATA keeps exactly one separator after the share name.
static void FlApplicationDataUtLocalAppDataNetworkShare(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"\\\\server\\share\\", L"\\\\server\\share", "LocalAppDataNetworkShare");
}

// A UNC share root without a separator at its end is a fully qualified LOCALAPPDATA too, and it gets
// exactly one separator after the share name.
static void FlApplicationDataUtLocalAppDataNetworkShareWithoutSeparator(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"\\\\server\\share", L"\\\\server\\share", "LocalAppDataNetworkShareWithoutSeparator");
}

// The extended-length prefix of a short LOCALAPPDATA is removed.
static void FlApplicationDataUtLocalAppDataExtendedPrefixRemoved(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"\\\\?\\C:\\FlUt\\Local", L"C:\\FlUt\\Local", "LocalAppDataExtendedPrefixRemoved");
}

// A path longer than MAX_PATH - 1 characters gets the extended-length prefix.
static void FlApplicationDataUtLocalAppDataLongPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* value = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* expectedBase = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(value != NULL && expectedBase != NULL, "LocalAppDataLongPath_Allocate");
	if (value != NULL && expectedBase != NULL)
	{
		size_t valueLength = 0;
		value[valueLength++] = L'C';
		value[valueLength++] = L':';
		for (size_t component = 0; component < FL_APPLICATION_DATA_UT_LONG_PATH_COMPONENT_COUNT; component++)
		{
			value[valueLength++] = L'\\';
			for (size_t i = 0; i < FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH; i++)
			{
				value[valueLength++] = (WCHAR)(L'a' + (component % 26));
			}
		}
		value[valueLength] = L'\0';
		FL_UT_CHECK(valueLength > MAX_PATH, "LocalAppDataLongPath_ValueLength");

		size_t prefixLength = wcslen(FL_APPLICATION_DATA_UT_EXTENDED_PREFIX);
		memcpy(expectedBase, FL_APPLICATION_DATA_UT_EXTENDED_PREFIX, prefixLength * sizeof(WCHAR));
		memcpy(expectedBase + prefixLength, value, (valueLength + 1) * sizeof(WCHAR));
		FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, value, expectedBase, "LocalAppDataLongPath");
	}
	free(value);
	free(expectedBase);
}

// A LOCALAPPDATA that leaves no room for the appended directories fails without writing anything.
static void FlApplicationDataUtLocalAppDataTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* value = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(value != NULL && path != NULL, "LocalAppDataTooLong_Allocate");
	if (value != NULL && path != NULL)
	{
		size_t valueLength = 0;
		value[valueLength++] = L'C';
		value[valueLength++] = L':';
		while (valueLength + 1 + FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH <= FL_APPLICATION_DATA_UT_TOO_LONG_PATH_LENGTH)
		{
			value[valueLength++] = L'\\';
			for (size_t i = 0; i < FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH; i++)
			{
				value[valueLength++] = L'a';
			}
		}
		value[valueLength] = L'\0';
		FL_UT_CHECK(valueLength == FL_APPLICATION_DATA_UT_TOO_LONG_PATH_LENGTH, "LocalAppDataTooLong_ValueLength");

		HRESULT result = E_FAIL;
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppData(value, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path, &pathLength, &result), "LocalAppDataTooLong_Environment");
		FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "LocalAppDataTooLong_Result");
		FL_UT_CHECK(pathLength == 0, "LocalAppDataTooLong_Length");
		FL_UT_CHECK(FlApplicationDataUtIsUnwritten(path, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH), "LocalAppDataTooLong_Unwritten");
	}
	free(value);
	free(path);
}

// Without LOCALAPPDATA the user profile directory is used, and Userenv.dll is unloaded again.
static void FlApplicationDataUtMissingLocalAppDataUsesProfile(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, NULL, NULL, "MissingLocalAppDataUsesProfile");
}

// An empty LOCALAPPDATA is treated as missing.
static void FlApplicationDataUtEmptyLocalAppDataUsesProfile(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"", NULL, "EmptyLocalAppDataUsesProfile");
}

// A relative LOCALAPPDATA is treated as missing.
static void FlApplicationDataUtRelativeLocalAppDataUsesProfile(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"FlUt\\Local", NULL, "RelativeLocalAppDataUsesProfile");
}

// A drive relative LOCALAPPDATA, which depends on the current directory of the drive, is treated
// as missing.
static void FlApplicationDataUtDriveRelativeLocalAppDataUsesProfile(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"C:FlUt", NULL, "DriveRelativeLocalAppDataUsesProfile");
}

// A rooted LOCALAPPDATA without a drive, which depends on the current drive, is treated as
// missing.
static void FlApplicationDataUtRootedLocalAppDataUsesProfile(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"\\FlUt\\Local", NULL, "RootedLocalAppDataUsesProfile");
}

// A LOCALAPPDATA that leaves its volume with ".." is treated as missing.
static void FlApplicationDataUtEscapingLocalAppDataUsesProfile(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPath(testCount, failCount, L"C:\\..\\FlUt", NULL, "EscapingLocalAppDataUsesProfile");
}

// Calling with no buffer reports the required length.
static void FlApplicationDataUtApplicationDataQueryLength(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* expected = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(expected != NULL, "ApplicationDataQuery_Allocate");
	if (expected != NULL)
	{
		size_t expectedLength = FlApplicationDataUtBuildExpectedPath(L"C:\\FlUt\\Local", expected);
		HRESULT result = E_FAIL;
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppData(L"C:\\FlUt\\Local", 0, NULL, &pathLength, &result), "ApplicationDataQuery_Environment");
		FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "ApplicationDataQuery_InsufficientBuffer");
		FL_UT_CHECK(expectedLength != 0 && pathLength == expectedLength, "ApplicationDataQuery_Length");
	}
	free(expected);
}

// A buffer of exactly the length of the path is enough, and nothing is written after it.
static void FlApplicationDataUtApplicationDataExactBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* expected = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ApplicationDataExact_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtBuildExpectedPath(L"C:\\FlUt\\Local", expected);
		HRESULT result = E_FAIL;
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppData(L"C:\\FlUt\\Local", expectedLength, path, &pathLength, &result), "ApplicationDataExact_Environment");
		FL_UT_CHECK(result == S_OK, "ApplicationDataExact_S_OK");
		FL_UT_CHECK(FlApplicationDataUtIsPathEqual(path, pathLength, expected), "ApplicationDataExact_Path");
		FL_UT_CHECK(path[expectedLength] == FL_APPLICATION_DATA_UT_SENTINEL, "ApplicationDataExact_NoOverrun");
	}
	free(expected);
	free(path);
}

// A buffer one WCHAR too small receives nothing, and the required length is reported.
static void FlApplicationDataUtApplicationDataBufferTooSmall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* expected = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ApplicationDataSmall_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtBuildExpectedPath(L"C:\\FlUt\\Local", expected);
		FL_UT_CHECK(expectedLength != 0, "ApplicationDataSmall_Expected");
		if (expectedLength != 0)
		{
			HRESULT result = E_FAIL;
			size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppData(L"C:\\FlUt\\Local", expectedLength - 1, path, &pathLength, &result), "ApplicationDataSmall_Environment");
			FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "ApplicationDataSmall_InsufficientBuffer");
			FL_UT_CHECK(pathLength == expectedLength, "ApplicationDataSmall_Length");
			FL_UT_CHECK(FlApplicationDataUtIsUnwritten(path, expectedLength + 1), "ApplicationDataSmall_Unwritten");
		}
	}
	free(expected);
	free(path);
}

// Invalid argument combinations are rejected without writing anything but the length.
static void FlApplicationDataUtApplicationDataInvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR path[16];
	for (size_t i = 0; i < sizeof(path) / sizeof(path[0]); i++)
	{
		path[i] = FL_APPLICATION_DATA_UT_SENTINEL;
	}

	FL_UT_CHECK(FlGetApplicationDataDirectoryPathUtf16(sizeof(path) / sizeof(path[0]), path, NULL) == E_INVALIDARG, "ApplicationDataInvalid_NullLength");
	FL_UT_CHECK(FlApplicationDataUtIsUnwritten(path, sizeof(path) / sizeof(path[0])), "ApplicationDataInvalid_NullLengthUnwritten");

	size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlGetApplicationDataDirectoryPathUtf16(sizeof(path) / sizeof(path[0]), NULL, &pathLength) == E_INVALIDARG, "ApplicationDataInvalid_NullBuffer");
	FL_UT_CHECK(pathLength == 0, "ApplicationDataInvalid_NullBufferLength");

	FL_UT_CHECK(FlGetApplicationDataDirectoryPathUtf16(0, NULL, NULL) == E_INVALIDARG, "ApplicationDataInvalid_AllNull");
}

// ============================================================================
// FlGetProgramDirectoryPathUtf8 and FlGetApplicationDataDirectoryPathUtf8
// ============================================================================

// Capacity in bytes of the UTF-8 buffers of the tests, which hold the UTF-8 form of the longest
// possible path and a terminating null character. One UTF-16 code unit takes at most three bytes
// in UTF-8.
#define FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE (3 * FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)

// Value that the tests fill UTF-8 output buffers with. The byte 0xFF never occurs in UTF-8.
#define FL_APPLICATION_DATA_UT_UTF8_SENTINEL ((char)0xFF)

// Number of euro signs in the LOCALAPPDATA value of the extended-length prefix test.
#define FL_APPLICATION_DATA_UT_EURO_SIGN_COUNT 100

// A LOCALAPPDATA value with characters that take two, three and four bytes in UTF-8: U+00E4,
static const WCHAR FL_APPLICATION_DATA_UT_NON_ASCII_LOCAL_APP_DATA[] = { L'C', L':', L'\\', L'F', L'l', L'U', L't', L'\\', 0x00E4, 0xD83D, 0xDE00, L'\0' };

// Allocates a buffer of FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE bytes filled with the sentinel.
static char* FlApplicationDataUtAllocateUtf8Buffer(void)
{
	char* buffer = (char*)malloc(FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE);
	if (buffer != NULL)
	{
		memset(buffer, FL_APPLICATION_DATA_UT_UTF8_SENTINEL, FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE);
	}
	return buffer;
}

// Returns 1 when the first length bytes of buffer still hold the sentinel.
static int FlApplicationDataUtIsUtf8Unwritten(const char* buffer, size_t length)
{
	for (size_t i = 0; i < length; i++)
	{
		if (buffer[i] != FL_APPLICATION_DATA_UT_UTF8_SENTINEL)
		{
			return 0;
		}
	}
	return 1;
}

// Returns 1 when a UTF-8 path of pathLength bytes equals a null-terminated expected path.
static int FlApplicationDataUtIsUtf8PathEqual(const char* path, size_t pathLength, const char* expected)
{
	return pathLength == strlen(expected) && memcmp(path, expected, pathLength) == 0;
}

// Writes the UTF-8 form of a UTF-16 path of utf16Length WCHARs null-terminated to utf8, a UTF-8
// buffer, and returns its length. Returns 0 on failure or when utf16Length is 0.
static size_t FlApplicationDataUtConvertPathToUtf8(size_t utf16Length, const WCHAR* utf16, char* utf8)
{
	if (utf16Length == 0)
	{
		return 0;
	}

	// One byte is kept for the terminating null character, which FlConvertUtf16ToUtf8 does not write.
	size_t utf8Length = FlConvertUtf16ToUtf8(utf16Length, utf16, FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE - 1, utf8);
	if (utf8Length > FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE - 1)
	{
		return 0;
	}
	utf8[utf8Length] = '\0';
	return utf8Length;
}

// Writes the UTF-8 form of the directory of the test executable null-terminated to expected, a
// UTF-8 buffer, and returns its length. Returns 0 on failure.
static size_t FlApplicationDataUtGetExpectedProgramDirectoryUtf8(char* expected)
{
	WCHAR* expectedUtf16 = FlApplicationDataUtAllocatePathBuffer();
	if (expectedUtf16 == NULL)
	{
		return 0;
	}
	size_t expectedUtf16Length = FlApplicationDataUtGetExpectedProgramDirectory(expectedUtf16);
	size_t expectedLength = FlApplicationDataUtConvertPathToUtf8(expectedUtf16Length, expectedUtf16, expected);

	free(expectedUtf16);
	return expectedLength;
}

// Writes the UTF-8 form of base + "\Santtu S. Nyman\Foundation Library Unit Tests"
// null-terminated to expected, a UTF-8 buffer, and returns its length. When base is NULL, the user
// profile directory is the base. Returns 0 on failure.
static size_t FlApplicationDataUtBuildExpectedPathUtf8(const WCHAR* base, char* expected)
{
	WCHAR* baseUtf16 = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* expectedUtf16 = FlApplicationDataUtAllocatePathBuffer();
	size_t expectedLength = 0;
	if (baseUtf16 != NULL && expectedUtf16 != NULL)
	{
		size_t baseLength = 0;
		if (base != NULL)
		{
			baseLength = wcslen(base);
			memcpy(baseUtf16, base, (baseLength + 1) * sizeof(WCHAR));
		}
		else
		{
			baseLength = FlApplicationDataUtGetUserProfileDirectory(baseUtf16);
		}
		if (baseLength != 0)
		{
			size_t expectedUtf16Length = FlApplicationDataUtBuildExpectedPath(baseUtf16, expectedUtf16);
			expectedLength = FlApplicationDataUtConvertPathToUtf8(expectedUtf16Length, expectedUtf16, expected);
		}
	}
	free(baseUtf16);
	free(expectedUtf16);
	return expectedLength;
}

// Sets LOCALAPPDATA to value, or removes it when value is NULL, calls
// FlGetApplicationDataDirectoryPathUtf8 and restores the original LOCALAPPDATA. Returns 0 if the
// variable could not be set or restored, in which case result is not meaningful.
static int FlApplicationDataUtCallWithLocalAppDataUtf8(const WCHAR* value, size_t pathBufferSize, char* pathBuffer, size_t* pathLength, HRESULT* result)
{
	*result = E_FAIL;
	WCHAR* originalValue = FlApplicationDataUtAllocatePathBuffer();
	if (originalValue == NULL)
	{
		return 0;
	}

	originalValue[0] = L'\0';
	SetLastError(ERROR_SUCCESS);
	DWORD originalLength = GetEnvironmentVariableW(FL_APPLICATION_DATA_UT_VARIABLE, originalValue, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH);
	int wasDefined = originalLength != 0 || GetLastError() != ERROR_ENVVAR_NOT_FOUND;

	int isSet = 0;
	if (originalLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH && FlApplicationDataUtSetVariable(value))
	{
		isSet = 1;
		*result = FlGetApplicationDataDirectoryPathUtf8(pathBufferSize, pathBuffer, pathLength);
	}

	int isRestored = FlApplicationDataUtSetVariable(wasDefined ? originalValue : NULL);
	free(originalValue);
	return isSet && isRestored;
}

/*
	Calls FlGetApplicationDataDirectoryPathUtf8 with LOCALAPPDATA set to value, or removed when
	value is NULL, and checks that the result is the UTF-8 form of the expected base followed by
	"\Santtu S. Nyman\Foundation Library Unit Tests". When expectedBase is NULL, the
	expected base is the user profile directory. Also checks that the call leaves Userenv.dll
	unloaded when it was not loaded before the call.
*/
static void FlApplicationDataUtCheckApplicationDataPathUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount, const WCHAR* value, const WCHAR* expectedBase, const char* testName)
{
	char* expected = FlApplicationDataUtAllocateUtf8Buffer();
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(expected != NULL && path != NULL, testName);
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtBuildExpectedPathUtf8(expectedBase, expected);
		FL_UT_CHECK(expectedLength != 0, testName);

		int isUserEnvironmentLoadedBefore = GetModuleHandleW(FL_APPLICATION_DATA_UT_USER_ENVIRONMENT_LIBRARY) != NULL;
		HRESULT result = E_FAIL;
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppDataUtf8(value, FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE, path, &pathLength, &result), testName);
		FL_UT_CHECK(result == S_OK, testName);
		FL_UT_CHECK(FlApplicationDataUtIsUtf8PathEqual(path, pathLength, expected), testName);
		FL_UT_CHECK(pathLength < FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE && path[pathLength] == FL_APPLICATION_DATA_UT_UTF8_SENTINEL, testName);
		if (!isUserEnvironmentLoadedBefore)
		{
			FL_UT_CHECK(GetModuleHandleW(FL_APPLICATION_DATA_UT_USER_ENVIRONMENT_LIBRARY) == NULL, testName);
		}
	}
	free(expected);
	free(path);
}

// The UTF-8 path is the UTF-8 form of the directory of the test executable, without a terminating
// null character.
static void FlApplicationDataUtProgramDirectoryUtf8MatchesExecutable(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* expected = FlApplicationDataUtAllocateUtf8Buffer();
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ProgramDirectoryUtf8_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtGetExpectedProgramDirectoryUtf8(expected);
		FL_UT_CHECK(expectedLength != 0, "ProgramDirectoryUtf8_Expected");

		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		HRESULT result = FlGetProgramDirectoryPathUtf8(FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE, path, &pathLength);
		FL_UT_CHECK(result == S_OK, "ProgramDirectoryUtf8_S_OK");
		FL_UT_CHECK(FlApplicationDataUtIsUtf8PathEqual(path, pathLength, expected), "ProgramDirectoryUtf8_Path");
		FL_UT_CHECK(pathLength < FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE && path[pathLength] == FL_APPLICATION_DATA_UT_UTF8_SENTINEL, "ProgramDirectoryUtf8_NotNullTerminated");
	}
	free(expected);
	free(path);
}

// Calling with no buffer reports the required length in bytes.
static void FlApplicationDataUtProgramDirectoryUtf8QueryLength(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* expected = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(expected != NULL, "ProgramDirectoryUtf8Query_Allocate");
	if (expected != NULL)
	{
		size_t expectedLength = FlApplicationDataUtGetExpectedProgramDirectoryUtf8(expected);
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		HRESULT result = FlGetProgramDirectoryPathUtf8(0, NULL, &pathLength);
		FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "ProgramDirectoryUtf8Query_InsufficientBuffer");
		FL_UT_CHECK(expectedLength != 0 && pathLength == expectedLength, "ProgramDirectoryUtf8Query_Length");
	}
	free(expected);
}

// A buffer of exactly the length of the path is enough, and nothing is written after it.
static void FlApplicationDataUtProgramDirectoryUtf8ExactBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* expected = FlApplicationDataUtAllocateUtf8Buffer();
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ProgramDirectoryUtf8Exact_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtGetExpectedProgramDirectoryUtf8(expected);
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		HRESULT result = FlGetProgramDirectoryPathUtf8(expectedLength, path, &pathLength);
		FL_UT_CHECK(result == S_OK, "ProgramDirectoryUtf8Exact_S_OK");
		FL_UT_CHECK(FlApplicationDataUtIsUtf8PathEqual(path, pathLength, expected), "ProgramDirectoryUtf8Exact_Path");
		FL_UT_CHECK(path[expectedLength] == FL_APPLICATION_DATA_UT_UTF8_SENTINEL, "ProgramDirectoryUtf8Exact_NoOverrun");
	}
	free(expected);
	free(path);
}

// A buffer one byte too small receives nothing, and the required length is reported.
static void FlApplicationDataUtProgramDirectoryUtf8BufferTooSmall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* expected = FlApplicationDataUtAllocateUtf8Buffer();
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ProgramDirectoryUtf8Small_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtGetExpectedProgramDirectoryUtf8(expected);
		FL_UT_CHECK(expectedLength != 0, "ProgramDirectoryUtf8Small_Expected");
		if (expectedLength != 0)
		{
			size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			HRESULT result = FlGetProgramDirectoryPathUtf8(expectedLength - 1, path, &pathLength);
			FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "ProgramDirectoryUtf8Small_InsufficientBuffer");
			FL_UT_CHECK(pathLength == expectedLength, "ProgramDirectoryUtf8Small_Length");
			FL_UT_CHECK(FlApplicationDataUtIsUtf8Unwritten(path, expectedLength + 1), "ProgramDirectoryUtf8Small_Unwritten");
		}
	}
	free(expected);
	free(path);
}

// Invalid argument combinations are rejected without writing anything but the length.
static void FlApplicationDataUtProgramDirectoryUtf8InvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char path[16];
	memset(path, FL_APPLICATION_DATA_UT_UTF8_SENTINEL, sizeof(path));

	FL_UT_CHECK(FlGetProgramDirectoryPathUtf8(sizeof(path), path, NULL) == E_INVALIDARG, "ProgramDirectoryUtf8Invalid_NullLength");
	FL_UT_CHECK(FlApplicationDataUtIsUtf8Unwritten(path, sizeof(path)), "ProgramDirectoryUtf8Invalid_NullLengthUnwritten");

	size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlGetProgramDirectoryPathUtf8(sizeof(path), NULL, &pathLength) == E_INVALIDARG, "ProgramDirectoryUtf8Invalid_NullBuffer");
	FL_UT_CHECK(pathLength == 0, "ProgramDirectoryUtf8Invalid_NullBufferLength");

	FL_UT_CHECK(FlGetProgramDirectoryPathUtf8(0, NULL, NULL) == E_INVALIDARG, "ProgramDirectoryUtf8Invalid_AllNull");
}

// LOCALAPPDATA is used as the base of the UTF-8 path, with the same directories as in UTF-16.
static void FlApplicationDataUtApplicationDataUtf8LocalAppDataIsUsed(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPathUtf8(testCount, failCount, L"C:\\FlUt\\Local", L"C:\\FlUt\\Local", "ApplicationDataUtf8LocalAppDataIsUsed");
}

// Characters that take two, three and four bytes in UTF-8,
// are converted correctly.
static void FlApplicationDataUtApplicationDataUtf8NonAscii(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPathUtf8(testCount, failCount, FL_APPLICATION_DATA_UT_NON_ASCII_LOCAL_APP_DATA, FL_APPLICATION_DATA_UT_NON_ASCII_LOCAL_APP_DATA, "ApplicationDataUtf8NonAscii");
}

// Without LOCALAPPDATA the UTF-8 path is based on the user profile directory.
static void FlApplicationDataUtApplicationDataUtf8UsesProfile(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckApplicationDataPathUtf8(testCount, failCount, NULL, NULL, "ApplicationDataUtf8UsesProfile");
}

// The extended-length prefix is decided by the UTF-16 length of the path: a path that is shorter
// than MAX_PATH in UTF-16 gets no prefix, even when it is longer than MAX_PATH in UTF-8.
static void FlApplicationDataUtApplicationDataUtf8PrefixUsesUtf16Length(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR value[3 + FL_APPLICATION_DATA_UT_EURO_SIGN_COUNT + 1];
	size_t valueLength = 0;
	value[valueLength++] = L'C';
	value[valueLength++] = L':';
	value[valueLength++] = L'\\';
	for (size_t i = 0; i < FL_APPLICATION_DATA_UT_EURO_SIGN_COUNT; i++)
	{
		value[valueLength++] = (WCHAR)0x20AC;
	}
	value[valueLength] = L'\0';

	char* expected = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(expected != NULL, "ApplicationDataUtf8PrefixUsesUtf16Length_Allocate");
	if (expected != NULL)
	{
		size_t expectedLength = FlApplicationDataUtBuildExpectedPathUtf8(value, expected);
		FL_UT_CHECK(expectedLength > MAX_PATH, "ApplicationDataUtf8PrefixUsesUtf16Length_Utf8Length");
	}
	free(expected);

	FlApplicationDataUtCheckApplicationDataPathUtf8(testCount, failCount, value, value, "ApplicationDataUtf8PrefixUsesUtf16Length");
}

// Calling with no buffer reports the required length in bytes, which differs from the length in
// UTF-16 code units for non-ASCII characters.
static void FlApplicationDataUtApplicationDataUtf8QueryLength(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* expected = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(expected != NULL, "ApplicationDataUtf8Query_Allocate");
	if (expected != NULL)
	{
		size_t expectedLength = FlApplicationDataUtBuildExpectedPathUtf8(FL_APPLICATION_DATA_UT_NON_ASCII_LOCAL_APP_DATA, expected);
		HRESULT result = E_FAIL;
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppDataUtf8(FL_APPLICATION_DATA_UT_NON_ASCII_LOCAL_APP_DATA, 0, NULL, &pathLength, &result), "ApplicationDataUtf8Query_Environment");
		FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "ApplicationDataUtf8Query_InsufficientBuffer");
		FL_UT_CHECK(expectedLength != 0 && pathLength == expectedLength, "ApplicationDataUtf8Query_Length");
	}
	free(expected);
}

// A buffer of exactly the length of the path in bytes is enough, and nothing is written after it.
static void FlApplicationDataUtApplicationDataUtf8ExactBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* expected = FlApplicationDataUtAllocateUtf8Buffer();
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ApplicationDataUtf8Exact_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtBuildExpectedPathUtf8(FL_APPLICATION_DATA_UT_NON_ASCII_LOCAL_APP_DATA, expected);
		HRESULT result = E_FAIL;
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppDataUtf8(FL_APPLICATION_DATA_UT_NON_ASCII_LOCAL_APP_DATA, expectedLength, path, &pathLength, &result), "ApplicationDataUtf8Exact_Environment");
		FL_UT_CHECK(result == S_OK, "ApplicationDataUtf8Exact_S_OK");
		FL_UT_CHECK(FlApplicationDataUtIsUtf8PathEqual(path, pathLength, expected), "ApplicationDataUtf8Exact_Path");
		FL_UT_CHECK(path[expectedLength] == FL_APPLICATION_DATA_UT_UTF8_SENTINEL, "ApplicationDataUtf8Exact_NoOverrun");
	}
	free(expected);
	free(path);
}

// A buffer one byte too small receives nothing, not even the part of the path that would fit.
static void FlApplicationDataUtApplicationDataUtf8BufferTooSmall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* expected = FlApplicationDataUtAllocateUtf8Buffer();
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(expected != NULL && path != NULL, "ApplicationDataUtf8Small_Allocate");
	if (expected != NULL && path != NULL)
	{
		size_t expectedLength = FlApplicationDataUtBuildExpectedPathUtf8(FL_APPLICATION_DATA_UT_NON_ASCII_LOCAL_APP_DATA, expected);
		FL_UT_CHECK(expectedLength != 0, "ApplicationDataUtf8Small_Expected");
		if (expectedLength != 0)
		{
			HRESULT result = E_FAIL;
			size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppDataUtf8(FL_APPLICATION_DATA_UT_NON_ASCII_LOCAL_APP_DATA, expectedLength - 1, path, &pathLength, &result), "ApplicationDataUtf8Small_Environment");
			FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "ApplicationDataUtf8Small_InsufficientBuffer");
			FL_UT_CHECK(pathLength == expectedLength, "ApplicationDataUtf8Small_Length");
			FL_UT_CHECK(FlApplicationDataUtIsUtf8Unwritten(path, expectedLength + 1), "ApplicationDataUtf8Small_Unwritten");
		}
	}
	free(expected);
	free(path);
}

// A failure of the UTF-16 path is reported as it is, without writing anything.
static void FlApplicationDataUtApplicationDataUtf8TooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* value = FlApplicationDataUtAllocatePathBuffer();
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(value != NULL && path != NULL, "ApplicationDataUtf8TooLong_Allocate");
	if (value != NULL && path != NULL)
	{
		size_t valueLength = 0;
		value[valueLength++] = L'C';
		value[valueLength++] = L':';
		while (valueLength + 1 + FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH <= FL_APPLICATION_DATA_UT_TOO_LONG_PATH_LENGTH)
		{
			value[valueLength++] = L'\\';
			for (size_t i = 0; i < FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH; i++)
			{
				value[valueLength++] = L'a';
			}
		}
		value[valueLength] = L'\0';

		HRESULT result = E_FAIL;
		size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlApplicationDataUtCallWithLocalAppDataUtf8(value, FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE, path, &pathLength, &result), "ApplicationDataUtf8TooLong_Environment");
		FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "ApplicationDataUtf8TooLong_Result");
		FL_UT_CHECK(pathLength == 0, "ApplicationDataUtf8TooLong_Length");
		FL_UT_CHECK(FlApplicationDataUtIsUtf8Unwritten(path, FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE), "ApplicationDataUtf8TooLong_Unwritten");
	}
	free(value);
	free(path);
}

// Invalid argument combinations are rejected without writing anything but the length.
static void FlApplicationDataUtApplicationDataUtf8InvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char path[16];
	memset(path, FL_APPLICATION_DATA_UT_UTF8_SENTINEL, sizeof(path));

	FL_UT_CHECK(FlGetApplicationDataDirectoryPathUtf8(sizeof(path), path, NULL) == E_INVALIDARG, "ApplicationDataUtf8Invalid_NullLength");
	FL_UT_CHECK(FlApplicationDataUtIsUtf8Unwritten(path, sizeof(path)), "ApplicationDataUtf8Invalid_NullLengthUnwritten");

	size_t pathLength = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlGetApplicationDataDirectoryPathUtf8(sizeof(path), NULL, &pathLength) == E_INVALIDARG, "ApplicationDataUtf8Invalid_NullBuffer");
	FL_UT_CHECK(pathLength == 0, "ApplicationDataUtf8Invalid_NullBufferLength");

	FL_UT_CHECK(FlGetApplicationDataDirectoryPathUtf8(0, NULL, NULL) == E_INVALIDARG, "ApplicationDataUtf8Invalid_AllNull");
}

// ============================================================================
// FlLoadFileUtf16
// ============================================================================

// Size in bytes of the file that most of the file loading tests load.
#define FL_APPLICATION_DATA_UT_FILE_SIZE 1000

// Size in bytes of the file of the large file test, which is larger than the 16 MB that the
// function reads with one call, so that the file is read in more than one part.
#define FL_APPLICATION_DATA_UT_LARGE_FILE_SIZE (0x1000000 + 3)

// The test content of a file is the byte offset modulo this prime, so that content that is read to
// a wrong offset is detected.
#define FL_APPLICATION_DATA_UT_CONTENT_PERIOD 251

// Value that the tests fill content buffers with, which never occurs in the test content.
#define FL_APPLICATION_DATA_UT_BYTE_SENTINEL 0xFF

// Largest number of bytes that the tests write to a file with one call.
#define FL_APPLICATION_DATA_UT_WRITE_CHUNK_SIZE 0x100000

// Number of hexadecimal digits in a process ID, which is a DWORD, and the bits and the mask of one
// digit.
#define FL_APPLICATION_DATA_UT_PROCESS_ID_DIGIT_COUNT 8
#define FL_APPLICATION_DATA_UT_HEXADECIMAL_DIGIT_BITS 4
#define FL_APPLICATION_DATA_UT_HEXADECIMAL_DIGIT_MASK 0xF

// Capacity in bytes of the content buffer of the tests whose file is never read.
#define FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE 16

// Number of bytes that the buffer of the content test is larger than the file.
#define FL_APPLICATION_DATA_UT_EXTRA_BUFFER_SIZE 100

static const WCHAR FL_APPLICATION_DATA_UT_UNIQUE_NAME_PREFIX[] = L"FlApplicationDataUt_";
static const WCHAR FL_APPLICATION_DATA_UT_HEXADECIMAL_DIGITS[] = L"0123456789ABCDEF";
static const WCHAR FL_APPLICATION_DATA_UT_PIPE_DIRECTORY[] = L"\\\\.\\pipe\\";

// Appends "FlApplicationDataUt_<process ID as hexadecimal digits>_<name>" and a terminating null
// character to the length WCHARs at path, a path buffer, and returns the new length. The process
// ID keeps test runs that execute at the same time apart. Returns 0 if the result does not fit.
static size_t FlApplicationDataUtAppendUniqueName(WCHAR* path, size_t length, const WCHAR* name)
{
	size_t prefixLength = wcslen(FL_APPLICATION_DATA_UT_UNIQUE_NAME_PREFIX);
	size_t nameLength = wcslen(name);
	if (length + prefixLength + FL_APPLICATION_DATA_UT_PROCESS_ID_DIGIT_COUNT + 1 + nameLength >= FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
	{
		return 0;
	}

	memcpy(path + length, FL_APPLICATION_DATA_UT_UNIQUE_NAME_PREFIX, prefixLength * sizeof(WCHAR));
	length += prefixLength;
	DWORD processId = GetCurrentProcessId();
	for (size_t i = 0; i < FL_APPLICATION_DATA_UT_PROCESS_ID_DIGIT_COUNT; i++)
	{
		size_t shift = (FL_APPLICATION_DATA_UT_PROCESS_ID_DIGIT_COUNT - 1 - i) * FL_APPLICATION_DATA_UT_HEXADECIMAL_DIGIT_BITS;
		path[length++] = FL_APPLICATION_DATA_UT_HEXADECIMAL_DIGITS[(processId >> shift) & FL_APPLICATION_DATA_UT_HEXADECIMAL_DIGIT_MASK];
	}
	path[length++] = L'_';
	memcpy(path + length, name, nameLength * sizeof(WCHAR));
	length += nameLength;
	path[length] = L'\0';
	return length;
}

// Writes the path of "FlApplicationDataUt_<process ID>_<name>" in the directory for temporary files
// null-terminated to path, a path buffer, and returns its length. Returns 0 on failure.
static size_t FlApplicationDataUtBuildTemporaryPath(const WCHAR* name, WCHAR* path)
{
	// The directory that GetTempPathW writes ends with a path separator.
	DWORD directoryLength = GetTempPathW(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path);
	if (directoryLength == 0 || directoryLength >= FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
	{
		return 0;
	}
	return FlApplicationDataUtAppendUniqueName(path, directoryLength, name);
}

// Allocates a buffer of size bytes filled with the byte sentinel. At least one byte is allocated,
// so that a size of 0 is not an allocation failure.
static uint8_t* FlApplicationDataUtAllocateByteBuffer(size_t size)
{
	uint8_t* buffer = (uint8_t*)malloc((size != 0) ? size : 1);
	if (buffer != NULL)
	{
		memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, (size != 0) ? size : 1);
	}
	return buffer;
}

// Allocates a buffer that holds the size bytes of the test content of a file.
static uint8_t* FlApplicationDataUtAllocateContent(size_t size)
{
	uint8_t* content = FlApplicationDataUtAllocateByteBuffer(size);
	if (content != NULL)
	{
		for (size_t i = 0; i < size; i++)
		{
			content[i] = (uint8_t)(i % FL_APPLICATION_DATA_UT_CONTENT_PERIOD);
		}
	}
	return content;
}

// Returns 1 when the size bytes at buffer still hold the byte sentinel.
static int FlApplicationDataUtIsByteBufferUnwritten(const uint8_t* buffer, size_t size)
{
	for (size_t i = 0; i < size; i++)
	{
		if (buffer[i] != FL_APPLICATION_DATA_UT_BYTE_SENTINEL)
		{
			return 0;
		}
	}
	return 1;
}

// Creates or replaces the file at a null-terminated path with the size bytes of the test content.
// Returns 1 on success.
static int FlApplicationDataUtWriteContentFile(const WCHAR* path, size_t size)
{
	uint8_t* content = FlApplicationDataUtAllocateContent(size);
	if (content == NULL)
	{
		return 0;
	}

	int isWritten = 0;
	HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file != INVALID_HANDLE_VALUE)
	{
		isWritten = 1;
		size_t writtenSize = 0;
		while (isWritten && writtenSize != size)
		{
			size_t remainingSize = size - writtenSize;
			DWORD requestSize = (remainingSize < FL_APPLICATION_DATA_UT_WRITE_CHUNK_SIZE) ? (DWORD)remainingSize : (DWORD)FL_APPLICATION_DATA_UT_WRITE_CHUNK_SIZE;
			DWORD chunkSize = 0;
			if (!WriteFile(file, content + writtenSize, requestSize, &chunkSize, NULL) || chunkSize == 0)
			{
				isWritten = 0;
			}
			else
			{
				writtenSize += chunkSize;
			}
		}
		if (!CloseHandle(file))
		{
			isWritten = 0;
		}
	}

	free(content);
	return isWritten;
}

/*
	Calls FlLoadFileUtf16 for the loadPathLength WCHARs at loadPath with a buffer of bufferSize bytes
	and checks the result against expectedResult:

		- S_OK: the file size is size, the buffer holds the size bytes of the test content and
		  nothing is written after them.
		- HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER): the file size is size and nothing is
		  written to the buffer.
		- Anything else: the file size is 0 and nothing is written to the buffer.

	The WCHAR at loadPath[loadPathLength], which must be writable, is replaced with a letter for the
	call and restored to a null character after it, so the call fails if the function reads the
	path past its length.
*/
static void FlApplicationDataUtCheckLoadFile(_Inout_ size_t* testCount, _Inout_ size_t* failCount, size_t loadPathLength, WCHAR* loadPath, size_t size, size_t bufferSize, HRESULT expectedResult, const char* testName)
{
	// The buffer has one byte more than the function is told, to detect a write past its capacity.
	uint8_t* content = FlApplicationDataUtAllocateContent(size);
	uint8_t* buffer = FlApplicationDataUtAllocateByteBuffer(bufferSize + 1);
	FL_UT_CHECK(content != NULL && buffer != NULL, testName);
	if (content != NULL && buffer != NULL)
	{
		size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		loadPath[loadPathLength] = L'x';
		HRESULT result = FlLoadFileUtf16(loadPathLength, loadPath, bufferSize, buffer, &fileSize);
		loadPath[loadPathLength] = L'\0';

		FL_UT_CHECK(result == expectedResult, testName);
		if (expectedResult == S_OK)
		{
			FL_UT_CHECK(fileSize == size, testName);
			FL_UT_CHECK(size <= bufferSize && memcmp(buffer, content, size) == 0, testName);
			FL_UT_CHECK(size <= bufferSize && FlApplicationDataUtIsByteBufferUnwritten(buffer + size, bufferSize + 1 - size), testName);
		}
		else
		{
			FL_UT_CHECK(fileSize == ((expectedResult == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)) ? size : 0), testName);
			FL_UT_CHECK(FlApplicationDataUtIsByteBufferUnwritten(buffer, bufferSize + 1), testName);
		}
	}
	free(content);
	free(buffer);
}

// Creates a temporary file named name with size bytes of the test content, checks loading it with
// a buffer of bufferSize bytes against expectedResult with FlApplicationDataUtCheckLoadFile, and
// deletes the file.
static void FlApplicationDataUtCheckLoadTemporaryFile(_Inout_ size_t* testCount, _Inout_ size_t* failCount, const WCHAR* name, size_t size, size_t bufferSize, HRESULT expectedResult, const char* testName)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, testName);
	if (path != NULL)
	{
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(name, path);
		int isCreated = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, size);
		FL_UT_CHECK(isCreated, testName);
		if (isCreated)
		{
			FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength, path, size, bufferSize, expectedResult, testName);
			FL_UT_CHECK(DeleteFileW(path), testName);
		}
	}
	free(path);
}

// The content of a file is loaded into a buffer that is larger than the file, and the rest of the
// buffer is left as it was.
static void FlApplicationDataUtLoadFileContent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckLoadTemporaryFile(testCount, failCount, L"Content.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE + FL_APPLICATION_DATA_UT_EXTRA_BUFFER_SIZE, S_OK, "LoadFileContent");
}

// A buffer of exactly the size of the file is enough, and nothing is written after it.
static void FlApplicationDataUtLoadFileExactBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckLoadTemporaryFile(testCount, failCount, L"Exact.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileExactBuffer");
}

// A buffer one byte too small receives nothing, not even the part of the file that would fit, and
// the size of the file is reported.
static void FlApplicationDataUtLoadFileBufferTooSmall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckLoadTemporaryFile(testCount, failCount, L"Small.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE - 1, HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "LoadFileBufferTooSmall");
}

// A buffer of no capacity that is not NULL is too small for a file of one byte.
static void FlApplicationDataUtLoadFileZeroCapacity(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckLoadTemporaryFile(testCount, failCount, L"OneByte.bin", 1, 0, HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "LoadFileZeroCapacity_TooSmall");
	FlApplicationDataUtCheckLoadTemporaryFile(testCount, failCount, L"OneByte.bin", 1, 1, S_OK, "LoadFileZeroCapacity_OneByte");
}

// Calling with no buffer reports the size of the file.
static void FlApplicationDataUtLoadFileQuerySize(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFileQuerySize_Allocate");
	if (path != NULL)
	{
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(L"Query.bin", path);
		int isCreated = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE);
		FL_UT_CHECK(isCreated, "LoadFileQuerySize_Create");
		if (isCreated)
		{
			size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			HRESULT result = FlLoadFileUtf16(pathLength, path, 0, NULL, &fileSize);
			FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "LoadFileQuerySize_InsufficientBuffer");
			FL_UT_CHECK(fileSize == FL_APPLICATION_DATA_UT_FILE_SIZE, "LoadFileQuerySize_Size");
			FL_UT_CHECK(DeleteFileW(path), "LoadFileQuerySize_Delete");
		}
	}
	free(path);
}

// An empty file is loaded successfully into a buffer of any capacity, also when there is no buffer.
static void FlApplicationDataUtLoadFileEmpty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckLoadTemporaryFile(testCount, failCount, L"Empty.bin", 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, S_OK, "LoadFileEmpty_Buffer");
	FlApplicationDataUtCheckLoadTemporaryFile(testCount, failCount, L"Empty.bin", 0, 0, S_OK, "LoadFileEmpty_ZeroCapacity");

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFileEmpty_Allocate");
	if (path != NULL)
	{
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(L"Empty.bin", path);
		int isCreated = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, 0);
		FL_UT_CHECK(isCreated, "LoadFileEmpty_Create");
		if (isCreated)
		{
			size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			HRESULT result = FlLoadFileUtf16(pathLength, path, 0, NULL, &fileSize);
			FL_UT_CHECK(result == S_OK, "LoadFileEmpty_NoBuffer_S_OK");
			FL_UT_CHECK(fileSize == 0, "LoadFileEmpty_NoBuffer_Size");
			FL_UT_CHECK(DeleteFileW(path), "LoadFileEmpty_Delete");
		}
	}
	free(path);
}

// A file that is larger than what the function reads with one call is loaded completely and in
// the right order.
static void FlApplicationDataUtLoadFileLarge(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckLoadTemporaryFile(testCount, failCount, L"Large.bin", FL_APPLICATION_DATA_UT_LARGE_FILE_SIZE, FL_APPLICATION_DATA_UT_LARGE_FILE_SIZE, S_OK, "LoadFileLarge");
}

// Forward slashes, "." and ".." components and the extended-length prefix in the path of an
// existing file are accepted.
static void FlApplicationDataUtLoadFilePathForms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* loadPath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL && loadPath != NULL, "LoadFilePathForms_Allocate");
	if (path != NULL && loadPath != NULL)
	{
		static const WCHAR name[] = L"Forms.bin";
		static const WCHAR detour[] = L".\\Missing\\..\\";
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(name, path);
		int isCreated = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE);
		FL_UT_CHECK(isCreated, "LoadFilePathForms_Create");
		if (isCreated)
		{
			// Every path separator as a forward slash.
			for (size_t i = 0; i <= pathLength; i++)
			{
				loadPath[i] = (path[i] == L'\\') ? L'/' : path[i];
			}
			FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength, loadPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFilePathForms_ForwardSlashes");

			// "." and ".." components between the directory for temporary files, which the path of
			// the file begins with, and the file name. The directory that ".." leaves does not
			// exist.
			size_t detourLength = wcslen(detour);
			DWORD temporaryDirectoryLength = GetTempPathW(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, loadPath);
			FL_UT_CHECK(temporaryDirectoryLength != 0 && temporaryDirectoryLength < pathLength, "LoadFilePathForms_Directory");
			if (temporaryDirectoryLength != 0 && temporaryDirectoryLength < pathLength)
			{
				size_t loadPathLength = temporaryDirectoryLength;
				memcpy(loadPath + loadPathLength, detour, detourLength * sizeof(WCHAR));
				loadPathLength += detourLength;
				memcpy(loadPath + loadPathLength, path + temporaryDirectoryLength, (pathLength - temporaryDirectoryLength + 1) * sizeof(WCHAR));
				loadPathLength += pathLength - temporaryDirectoryLength;
				FlApplicationDataUtCheckLoadFile(testCount, failCount, loadPathLength, loadPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFilePathForms_DotComponents");
			}

			// The extended-length prefix on a short path of a file on a drive.
			int isDrivePath = pathLength > 2 && path[1] == L':';
			FL_UT_CHECK(isDrivePath, "LoadFilePathForms_DrivePath");
			if (isDrivePath)
			{
				size_t prefixLength = wcslen(FL_APPLICATION_DATA_UT_EXTENDED_PREFIX);
				memcpy(loadPath, FL_APPLICATION_DATA_UT_EXTENDED_PREFIX, prefixLength * sizeof(WCHAR));
				memcpy(loadPath + prefixLength, path, (pathLength + 1) * sizeof(WCHAR));
				FlApplicationDataUtCheckLoadFile(testCount, failCount, prefixLength + pathLength, loadPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFilePathForms_ExtendedPrefix");
			}

			FL_UT_CHECK(DeleteFileW(path), "LoadFilePathForms_Delete");
		}
	}
	free(path);
	free(loadPath);
}

// A file whose path is longer than MAX_PATH - 1 characters is loaded when its path is given
// without the extended-length prefix.
static void FlApplicationDataUtLoadFileLongPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFileLongPath_Allocate");
	if (path != NULL)
	{
		// The path is built after the extended-length prefix, which the test needs to create the
		// directories and the file, and which is left out of the path that is given to the function.
		static const WCHAR fileName[] = L"\\Content.bin";
		size_t prefixLength = wcslen(FL_APPLICATION_DATA_UT_EXTENDED_PREFIX);
		size_t fileNameLength = wcslen(fileName);
		size_t baseLength = FlApplicationDataUtBuildTemporaryPath(L"LongPath", path);
		size_t appendedLength = (FL_APPLICATION_DATA_UT_LONG_PATH_COMPONENT_COUNT * (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1)) + fileNameLength;
		int isDrivePath = baseLength > 2 && path[1] == L':' && prefixLength + baseLength + appendedLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH;
		FL_UT_CHECK(isDrivePath, "LoadFileLongPath_TemporaryPath");
		if (isDrivePath)
		{
			memmove(path + prefixLength, path, (baseLength + 1) * sizeof(WCHAR));
			memcpy(path, FL_APPLICATION_DATA_UT_EXTENDED_PREFIX, prefixLength * sizeof(WCHAR));

			// directoryLengths[i] is the length of the path of directory i with the prefix.
			size_t directoryLengths[FL_APPLICATION_DATA_UT_LONG_PATH_COMPONENT_COUNT + 1];
			size_t createdDirectoryCount = 0;
			size_t pathLength = prefixLength + baseLength;
			int isCreated = 1;
			for (size_t i = 0; isCreated && i <= FL_APPLICATION_DATA_UT_LONG_PATH_COMPONENT_COUNT; i++)
			{
				if (i != 0)
				{
					path[pathLength++] = L'\\';
					for (size_t j = 0; j < FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH; j++)
					{
						path[pathLength++] = (WCHAR)(L'a' + (i % 26));
					}
					path[pathLength] = L'\0';
				}
				directoryLengths[i] = pathLength;
				isCreated = CreateDirectoryW(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
				if (isCreated)
				{
					createdDirectoryCount++;
				}
			}
			FL_UT_CHECK(isCreated, "LoadFileLongPath_CreateDirectories");

			if (isCreated)
			{
				memcpy(path + pathLength, fileName, (fileNameLength + 1) * sizeof(WCHAR));
				pathLength += fileNameLength;
				FL_UT_CHECK(pathLength - prefixLength > MAX_PATH, "LoadFileLongPath_PathLength");
				int isFileCreated = FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE);
				FL_UT_CHECK(isFileCreated, "LoadFileLongPath_CreateFile");
				if (isFileCreated)
				{
					FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength - prefixLength, path + prefixLength, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileLongPath");
					FL_UT_CHECK(DeleteFileW(path), "LoadFileLongPath_DeleteFile");
				}
			}

			// The directories are removed from the innermost one outwards.
			int isRemoved = 1;
			while (createdDirectoryCount != 0)
			{
				createdDirectoryCount--;
				path[directoryLengths[createdDirectoryCount]] = L'\0';
				if (!RemoveDirectoryW(path))
				{
					isRemoved = 0;
				}
			}
			FL_UT_CHECK(isRemoved, "LoadFileLongPath_RemoveDirectories");
		}
	}
	free(path);
}

// A file or a directory that does not exist is reported with the error of the system.
static void FlApplicationDataUtLoadFileNotFound(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFileNotFound_Allocate");
	if (path != NULL)
	{
		static const WCHAR fileName[] = L"\\Content.bin";
		size_t fileNameLength = wcslen(fileName);
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(L"Missing", path);
		FL_UT_CHECK(pathLength != 0, "LoadFileNotFound_Path");
		if (pathLength != 0)
		{
			FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength, path, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "LoadFileNotFound_File");

			memcpy(path + pathLength, fileName, (fileNameLength + 1) * sizeof(WCHAR));
			FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength + fileNameLength, path, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), "LoadFileNotFound_Directory");
		}
	}
	free(path);
}

// A path with a volume root that can not be normalized, because its ".." components lead above the
// root directory of the volume, is rejected. Relative paths are tested by
// FlApplicationDataUtLoadFileRelative.
static void FlApplicationDataUtLoadFileNotFullyQualified(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR escapingPath[] = L"C:\\..\\Content.bin";

	FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(escapingPath), escapingPath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "LoadFileNotFullyQualified_Escaping");
}

// A path that is longer than any path can be, as it is given or with the extended-length prefix
// that its length requires, is rejected.
static void FlApplicationDataUtLoadFilePathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFilePathTooLong_Allocate");
	if (path != NULL)
	{
		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = L'C';
		path[pathLength++] = L':';
		while (pathLength != FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? L'\\' : L'a';
			pathLength++;
		}

		uint8_t buffer[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE];
		memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, sizeof(buffer));

		// One character more than the longest path.
		size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlLoadFileUtf16(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path, sizeof(buffer), buffer, &fileSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "LoadFilePathTooLong_Given");
		FL_UT_CHECK(fileSize == 0, "LoadFilePathTooLong_GivenSize");

		// The longest path, which no longer is one with the prefix that a path of its length needs.
		fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlLoadFileUtf16(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1, path, sizeof(buffer), buffer, &fileSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "LoadFilePathTooLong_Prefixed");
		FL_UT_CHECK(fileSize == 0, "LoadFilePathTooLong_PrefixedSize");

		FL_UT_CHECK(FlApplicationDataUtIsByteBufferUnwritten(buffer, sizeof(buffer)), "LoadFilePathTooLong_Unwritten");
	}
	free(path);
}

// A directory is not loaded as a file.
static void FlApplicationDataUtLoadFileDirectory(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFileDirectory_Allocate");
	if (path != NULL)
	{
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(L"Directory", path);
		int isCreated = pathLength != 0 && (CreateDirectoryW(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
		FL_UT_CHECK(isCreated, "LoadFileDirectory_Create");
		if (isCreated)
		{
			FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength, path, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), "LoadFileDirectory");
			FL_UT_CHECK(RemoveDirectoryW(path), "LoadFileDirectory_Remove");
		}
	}
	free(path);
}

// A file that is open for writing is not loaded, and a file that is open for reading is.
static void FlApplicationDataUtLoadFileSharing(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFileSharing_Allocate");
	if (path != NULL)
	{
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(L"Sharing.bin", path);
		int isCreated = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE);
		FL_UT_CHECK(isCreated, "LoadFileSharing_Create");
		if (isCreated)
		{
			HANDLE writer = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			FL_UT_CHECK(writer != INVALID_HANDLE_VALUE, "LoadFileSharing_OpenWriter");
			if (writer != INVALID_HANDLE_VALUE)
			{
				FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength, path, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION), "LoadFileSharing_Writer");
				FL_UT_CHECK(CloseHandle(writer), "LoadFileSharing_CloseWriter");
			}

			HANDLE reader = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			FL_UT_CHECK(reader != INVALID_HANDLE_VALUE, "LoadFileSharing_OpenReader");
			if (reader != INVALID_HANDLE_VALUE)
			{
				FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength, path, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileSharing_Reader");
				FL_UT_CHECK(CloseHandle(reader), "LoadFileSharing_CloseReader");
			}

			FL_UT_CHECK(DeleteFileW(path), "LoadFileSharing_Delete");
		}
	}
	free(path);
}

// A path that names a pipe instead of a file on a disk is rejected without reading from the pipe,
// which would block.
static void FlApplicationDataUtLoadFileNotDiskFile(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFileNotDiskFile_Allocate");
	if (path != NULL)
	{
		size_t directoryLength = wcslen(FL_APPLICATION_DATA_UT_PIPE_DIRECTORY);
		memcpy(path, FL_APPLICATION_DATA_UT_PIPE_DIRECTORY, directoryLength * sizeof(WCHAR));
		size_t pathLength = FlApplicationDataUtAppendUniqueName(path, directoryLength, L"Pipe");
		HANDLE pipe = (pathLength != 0) ? CreateNamedPipeW(path, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 0, 0, NULL) : INVALID_HANDLE_VALUE;
		FL_UT_CHECK(pipe != INVALID_HANDLE_VALUE, "LoadFileNotDiskFile_CreatePipe");
		if (pipe != INVALID_HANDLE_VALUE)
		{
			FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength, path, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE), "LoadFileNotDiskFile");
			FL_UT_CHECK(CloseHandle(pipe), "LoadFileNotDiskFile_ClosePipe");
		}
	}
	free(path);
}

// Invalid argument combinations are rejected without writing anything but the size.
static void FlApplicationDataUtLoadFileInvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\FlUt\\Content.bin";
	static const WCHAR pathWithNullCharacter[] = L"C:\\FlUt\0Content.bin";
	size_t pathLength = (sizeof(path) / sizeof(path[0])) - 1;
	uint8_t buffer[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE];
	memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, sizeof(buffer));

	FL_UT_CHECK(FlLoadFileUtf16(pathLength, path, sizeof(buffer), buffer, NULL) == E_INVALIDARG, "LoadFileInvalid_NullSize");

	size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf16(pathLength, NULL, sizeof(buffer), buffer, &fileSize) == E_INVALIDARG, "LoadFileInvalid_NullPath");
	FL_UT_CHECK(fileSize == 0, "LoadFileInvalid_NullPathSize");

	fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf16(0, path, sizeof(buffer), buffer, &fileSize) == E_INVALIDARG, "LoadFileInvalid_EmptyPath");
	FL_UT_CHECK(fileSize == 0, "LoadFileInvalid_EmptyPathSize");

	fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf16(pathLength, path, sizeof(buffer), NULL, &fileSize) == E_INVALIDARG, "LoadFileInvalid_NullBuffer");
	FL_UT_CHECK(fileSize == 0, "LoadFileInvalid_NullBufferSize");

	// A null character inside the path, and the terminating null character counted into the length.
	fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf16((sizeof(pathWithNullCharacter) / sizeof(pathWithNullCharacter[0])) - 1, pathWithNullCharacter, sizeof(buffer), buffer, &fileSize) == E_INVALIDARG, "LoadFileInvalid_NullCharacter");
	FL_UT_CHECK(fileSize == 0, "LoadFileInvalid_NullCharacterSize");

	fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf16(pathLength + 1, path, sizeof(buffer), buffer, &fileSize) == E_INVALIDARG, "LoadFileInvalid_CountedTerminator");
	FL_UT_CHECK(fileSize == 0, "LoadFileInvalid_CountedTerminatorSize");

	FL_UT_CHECK(FlLoadFileUtf16(0, NULL, 0, NULL, NULL) == E_INVALIDARG, "LoadFileInvalid_AllNull");
	FL_UT_CHECK(FlApplicationDataUtIsByteBufferUnwritten(buffer, sizeof(buffer)), "LoadFileInvalid_Unwritten");
}

// ============================================================================
// FlLoadFileUtf8
// ============================================================================

// Largest length in bytes of the UTF-8 form of a path, which is three bytes for each UTF-16 code
// unit of the longest path.
#define FL_APPLICATION_DATA_UT_MAX_UTF8_PATH_LENGTH (3 * (FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1))

// A byte that never occurs in UTF-8.
#define FL_APPLICATION_DATA_UT_INVALID_UTF8_BYTE ((char)0xFF)

// A file name with characters that take two, three and four bytes in UTF-8: U+00E4, U+20AC and
// U+1F600, which is a surrogate pair in UTF-16.
static const WCHAR FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME[] = { L'U', L't', L'f', L'8', L'_', 0x00E4, 0x20AC, 0xD83D, 0xDE00, L'.', L'b', L'i', L'n', L'\0' };

// A file name that holds the replacement character U+FFFD, and the UTF-8 form of that character.
static const WCHAR FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME[] = { L'U', L't', L'f', L'8', L'_', 0xFFFD, L'.', L'b', L'i', L'n', L'\0' };
static const char FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8[] = "\xEF\xBF\xBD";

/*
	Calls FlLoadFileUtf8 for the loadPathLength bytes at loadPath with a buffer of bufferSize bytes
	and checks the result against expectedResult in the same way as
	FlApplicationDataUtCheckLoadFile. The byte at loadPath[loadPathLength], which must be writable,
	is replaced with a letter for the call and restored to a null character after it, so the call
	fails if the function reads the path past its length.
*/
static void FlApplicationDataUtCheckLoadFileUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount, size_t loadPathLength, char* loadPath, size_t size, size_t bufferSize, HRESULT expectedResult, const char* testName)
{
	// The buffer has one byte more than the function is told, to detect a write past its capacity.
	uint8_t* content = FlApplicationDataUtAllocateContent(size);
	uint8_t* buffer = FlApplicationDataUtAllocateByteBuffer(bufferSize + 1);
	FL_UT_CHECK(content != NULL && buffer != NULL, testName);
	if (content != NULL && buffer != NULL)
	{
		size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		loadPath[loadPathLength] = 'x';
		HRESULT result = FlLoadFileUtf8(loadPathLength, loadPath, bufferSize, buffer, &fileSize);
		loadPath[loadPathLength] = '\0';

		FL_UT_CHECK(result == expectedResult, testName);
		if (expectedResult == S_OK)
		{
			FL_UT_CHECK(fileSize == size, testName);
			FL_UT_CHECK(size <= bufferSize && memcmp(buffer, content, size) == 0, testName);
			FL_UT_CHECK(size <= bufferSize && FlApplicationDataUtIsByteBufferUnwritten(buffer + size, bufferSize + 1 - size), testName);
		}
		else
		{
			FL_UT_CHECK(fileSize == ((expectedResult == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)) ? size : 0), testName);
			FL_UT_CHECK(FlApplicationDataUtIsByteBufferUnwritten(buffer, bufferSize + 1), testName);
		}
	}
	free(content);
	free(buffer);
}

// Creates a temporary file named name with size bytes of the test content, checks loading it
// through the UTF-8 form of its path with a buffer of bufferSize bytes against expectedResult with
// FlApplicationDataUtCheckLoadFileUtf8, and deletes the file.
static void FlApplicationDataUtCheckLoadTemporaryFileUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount, const WCHAR* name, size_t size, size_t bufferSize, HRESULT expectedResult, const char* testName)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, testName);
	if (path != NULL && utf8Path != NULL)
	{
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(name, path);
		int isCreated = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, size);
		FL_UT_CHECK(isCreated, testName);
		if (isCreated)
		{
			size_t utf8PathLength = FlApplicationDataUtConvertPathToUtf8(pathLength, path, utf8Path);
			FL_UT_CHECK(utf8PathLength != 0, testName);
			if (utf8PathLength != 0)
			{
				FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, utf8PathLength, utf8Path, size, bufferSize, expectedResult, testName);
			}
			FL_UT_CHECK(DeleteFileW(path), testName);
		}
	}
	free(path);
	free(utf8Path);
}

// A file whose name holds characters that take two, three and four bytes in UTF-8 is loaded
// through its UTF-8 path.
static void FlApplicationDataUtLoadFileUtf8Content(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckLoadTemporaryFileUtf8(testCount, failCount, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE + FL_APPLICATION_DATA_UT_EXTRA_BUFFER_SIZE, S_OK, "LoadFileUtf8Content");
}

// A buffer of exactly the size of the file is enough, and nothing is written after it.
static void FlApplicationDataUtLoadFileUtf8ExactBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckLoadTemporaryFileUtf8(testCount, failCount, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileUtf8ExactBuffer");
}

// A buffer one byte too small receives nothing, and the size of the file is reported.
static void FlApplicationDataUtLoadFileUtf8BufferTooSmall(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlApplicationDataUtCheckLoadTemporaryFileUtf8(testCount, failCount, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE - 1, HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "LoadFileUtf8BufferTooSmall");
}

// Calling with no buffer reports the size of a file that is not empty and succeeds for an empty
// file. An empty file is also loaded successfully into a buffer.
static void FlApplicationDataUtLoadFileUtf8NoBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "LoadFileUtf8NoBuffer_Allocate");
	if (path != NULL && utf8Path != NULL)
	{
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, path);
		size_t utf8PathLength = (pathLength != 0) ? FlApplicationDataUtConvertPathToUtf8(pathLength, path, utf8Path) : 0;
		int isCreated = utf8PathLength != 0 && FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE);
		FL_UT_CHECK(isCreated, "LoadFileUtf8NoBuffer_Create");
		if (isCreated)
		{
			size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			HRESULT result = FlLoadFileUtf8(utf8PathLength, utf8Path, 0, NULL, &fileSize);
			FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "LoadFileUtf8NoBuffer_InsufficientBuffer");
			FL_UT_CHECK(fileSize == FL_APPLICATION_DATA_UT_FILE_SIZE, "LoadFileUtf8NoBuffer_Size");

			// The same file replaced with an empty one.
			int isEmptied = FlApplicationDataUtWriteContentFile(path, 0);
			FL_UT_CHECK(isEmptied, "LoadFileUtf8NoBuffer_Empty");
			if (isEmptied)
			{
				fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
				result = FlLoadFileUtf8(utf8PathLength, utf8Path, 0, NULL, &fileSize);
				FL_UT_CHECK(result == S_OK, "LoadFileUtf8NoBuffer_Empty_S_OK");
				FL_UT_CHECK(fileSize == 0, "LoadFileUtf8NoBuffer_EmptySize");
				FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, utf8PathLength, utf8Path, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, S_OK, "LoadFileUtf8NoBuffer_EmptyBuffer");
			}
			FL_UT_CHECK(DeleteFileW(path), "LoadFileUtf8NoBuffer_Delete");
		}
	}
	free(path);
	free(utf8Path);
}

// A file whose name holds the replacement character U+FFFD is loaded through its valid UTF-8 path,
// but not through a path that has an invalid byte in place of that character, although the
// conversion to UTF-16 turns that path into the path of the same file.
static void FlApplicationDataUtLoadFileUtf8ReplacementCharacter(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "LoadFileUtf8ReplacementCharacter_Allocate");
	if (path != NULL && utf8Path != NULL)
	{
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME, path);
		size_t utf8PathLength = (pathLength != 0) ? FlApplicationDataUtConvertPathToUtf8(pathLength, path, utf8Path) : 0;
		int isCreated = utf8PathLength != 0 && FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE);
		FL_UT_CHECK(isCreated, "LoadFileUtf8ReplacementCharacter_Create");
		if (isCreated)
		{
			FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, utf8PathLength, utf8Path, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileUtf8ReplacementCharacter_Valid");

			// The last U+FFFD of the path is the one in the file name.
			size_t characterLength = strlen(FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8);
			size_t characterOffset = utf8PathLength;
			for (size_t i = 0; i + characterLength <= utf8PathLength; i++)
			{
				if (memcmp(utf8Path + i, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8, characterLength) == 0)
				{
					characterOffset = i;
				}
			}
			FL_UT_CHECK(characterOffset != utf8PathLength, "LoadFileUtf8ReplacementCharacter_Find");
			if (characterOffset != utf8PathLength)
			{
				// The character is replaced with one invalid byte, and the rest of the path with its
				// terminating null character is moved after that byte.
				size_t invalidPathLength = utf8PathLength - characterLength + 1;
				utf8Path[characterOffset] = FL_APPLICATION_DATA_UT_INVALID_UTF8_BYTE;
				memmove(utf8Path + characterOffset + 1, utf8Path + characterOffset + characterLength, utf8PathLength - characterOffset - characterLength + 1);
				FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, invalidPathLength, utf8Path, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "LoadFileUtf8ReplacementCharacter_InvalidByte");
			}
			FL_UT_CHECK(DeleteFileW(path), "LoadFileUtf8ReplacementCharacter_Delete");
		}
	}
	free(path);
	free(utf8Path);
}

// Paths that are not valid UTF-8 are rejected: an overlong encoding of "/", an encoded surrogate, a
// continuation byte without a lead byte, a sequence that the end of the path cuts short, a code
// point above U+10FFFF and a byte that never occurs in UTF-8.
static void FlApplicationDataUtLoadFileUtf8InvalidEncoding(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char overlongPath[] = "C:\\FlUt\xC0\xAF" "Content.bin";
	char surrogatePath[] = "C:\\FlUt\\\xED\xA0\xBD.bin";
	char continuationPath[] = "C:\\FlUt\\\x80.bin";
	char truncatedPath[] = "C:\\FlUt\\Content\xE2\x82";
	char outOfRangePath[] = "C:\\FlUt\\\xF4\x90\x80\x80.bin";
	char invalidBytePath[] = "C:\\FlUt\\\xFF.bin";

	FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, strlen(overlongPath), overlongPath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "LoadFileUtf8InvalidEncoding_Overlong");
	FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, strlen(surrogatePath), surrogatePath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "LoadFileUtf8InvalidEncoding_Surrogate");
	FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, strlen(continuationPath), continuationPath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "LoadFileUtf8InvalidEncoding_Continuation");
	FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, strlen(truncatedPath), truncatedPath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "LoadFileUtf8InvalidEncoding_Truncated");
	FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, strlen(outOfRangePath), outOfRangePath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "LoadFileUtf8InvalidEncoding_OutOfRange");
	FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, strlen(invalidBytePath), invalidBytePath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "LoadFileUtf8InvalidEncoding_InvalidByte");
}

// A failure of FlLoadFileUtf16 is reported as it is: a path that can not be normalized and a file
// that does not exist.
static void FlApplicationDataUtLoadFileUtf8Utf16Failure(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char escapingPath[] = "C:\\..\\Content.bin";
	FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, strlen(escapingPath), escapingPath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "LoadFileUtf8Utf16Failure_Escaping");

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "LoadFileUtf8Utf16Failure_Allocate");
	if (path != NULL && utf8Path != NULL)
	{
		size_t pathLength = FlApplicationDataUtBuildTemporaryPath(L"Missing", path);
		size_t utf8PathLength = (pathLength != 0) ? FlApplicationDataUtConvertPathToUtf8(pathLength, path, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "LoadFileUtf8Utf16Failure_Path");
		if (utf8PathLength != 0)
		{
			FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, utf8PathLength, utf8Path, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "LoadFileUtf8Utf16Failure_NotFound");
		}
	}
	free(path);
	free(utf8Path);
}

// A path that is longer than any path can be is rejected: by its length in bytes, by its length
// in UTF-16, and by its length with the extended-length prefix that it requires.
static void FlApplicationDataUtLoadFileUtf8PathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL, "LoadFileUtf8PathTooLong_Allocate");
	if (path != NULL)
	{
		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = 'C';
		path[pathLength++] = ':';
		while (pathLength != FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? '\\' : 'a';
			pathLength++;
		}

		uint8_t buffer[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE];
		memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, sizeof(buffer));

		// One byte more than the UTF-8 form of any path can have.
		size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlLoadFileUtf8(FL_APPLICATION_DATA_UT_MAX_UTF8_PATH_LENGTH + 1, path, sizeof(buffer), buffer, &fileSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "LoadFileUtf8PathTooLong_Bytes");
		FL_UT_CHECK(fileSize == 0, "LoadFileUtf8PathTooLong_BytesSize");

		// One UTF-16 code unit more than the longest path.
		fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlLoadFileUtf8(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path, sizeof(buffer), buffer, &fileSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "LoadFileUtf8PathTooLong_Utf16");
		FL_UT_CHECK(fileSize == 0, "LoadFileUtf8PathTooLong_Utf16Size");

		// The longest path, which no longer is one with the prefix that a path of its length needs.
		fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlLoadFileUtf8(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1, path, sizeof(buffer), buffer, &fileSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "LoadFileUtf8PathTooLong_Prefixed");
		FL_UT_CHECK(fileSize == 0, "LoadFileUtf8PathTooLong_PrefixedSize");

		FL_UT_CHECK(FlApplicationDataUtIsByteBufferUnwritten(buffer, sizeof(buffer)), "LoadFileUtf8PathTooLong_Unwritten");
	}
	free(path);
}

// Invalid argument combinations are rejected without writing anything but the size.
static void FlApplicationDataUtLoadFileUtf8InvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\FlUt\\Content.bin";
	static const char pathWithNullCharacter[] = "C:\\FlUt\0Content.bin";
	size_t pathLength = sizeof(path) - 1;
	uint8_t buffer[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE];
	memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, sizeof(buffer));

	FL_UT_CHECK(FlLoadFileUtf8(pathLength, path, sizeof(buffer), buffer, NULL) == E_INVALIDARG, "LoadFileUtf8Invalid_NullSize");

	size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf8(pathLength, NULL, sizeof(buffer), buffer, &fileSize) == E_INVALIDARG, "LoadFileUtf8Invalid_NullPath");
	FL_UT_CHECK(fileSize == 0, "LoadFileUtf8Invalid_NullPathSize");

	fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf8(0, path, sizeof(buffer), buffer, &fileSize) == E_INVALIDARG, "LoadFileUtf8Invalid_EmptyPath");
	FL_UT_CHECK(fileSize == 0, "LoadFileUtf8Invalid_EmptyPathSize");

	fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf8(pathLength, path, sizeof(buffer), NULL, &fileSize) == E_INVALIDARG, "LoadFileUtf8Invalid_NullBuffer");
	FL_UT_CHECK(fileSize == 0, "LoadFileUtf8Invalid_NullBufferSize");

	// A null character inside the path, and the terminating null character counted into the length.
	fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf8(sizeof(pathWithNullCharacter) - 1, pathWithNullCharacter, sizeof(buffer), buffer, &fileSize) == E_INVALIDARG, "LoadFileUtf8Invalid_NullCharacter");
	FL_UT_CHECK(fileSize == 0, "LoadFileUtf8Invalid_NullCharacterSize");

	fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlLoadFileUtf8(pathLength + 1, path, sizeof(buffer), buffer, &fileSize) == E_INVALIDARG, "LoadFileUtf8Invalid_CountedTerminator");
	FL_UT_CHECK(fileSize == 0, "LoadFileUtf8Invalid_CountedTerminatorSize");

	FL_UT_CHECK(FlLoadFileUtf8(0, NULL, 0, NULL, NULL) == E_INVALIDARG, "LoadFileUtf8Invalid_AllNull");
	FL_UT_CHECK(FlApplicationDataUtIsByteBufferUnwritten(buffer, sizeof(buffer)), "LoadFileUtf8Invalid_Unwritten");
}

// ============================================================================
// FlSaveFileUtf16
// ============================================================================

// Length in WCHARs of the extended-length prefix.
#define FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH 4

// Sizes in bytes of the data that replaces a file of the usual size with a larger and with a
// smaller one.
#define FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE (2 * FL_APPLICATION_DATA_UT_FILE_SIZE)
#define FL_APPLICATION_DATA_UT_SMALLER_FILE_SIZE (FL_APPLICATION_DATA_UT_FILE_SIZE / 2)

// Number of saves of the repeated save test, and the step and the period of the size of the data
// of each save.
#define FL_APPLICATION_DATA_UT_REPEATED_SAVE_COUNT 20
#define FL_APPLICATION_DATA_UT_REPEATED_SAVE_SIZE_STEP 37
#define FL_APPLICATION_DATA_UT_REPEATED_SAVE_SIZE_PERIOD 500

// What counting the entries of a directory returns when it fails.
#define FL_APPLICATION_DATA_UT_INVALID_ENTRY_COUNT SIZE_MAX

// Length of the name of the subdirectory of the long path test.
#define FL_APPLICATION_DATA_UT_LONG_DIRECTORY_NAME_LENGTH 200

// Largest length of the name of one directory.
#define FL_APPLICATION_DATA_UT_MAX_DIRECTORY_NAME_LENGTH 255

// Longest path that does not need the extended-length prefix.
#define FL_APPLICATION_DATA_UT_MAX_SHORT_PATH_LENGTH (MAX_PATH - 1)

// Length of the random name of the temporary file that FlSaveFileUtf16 creates.
#define FL_APPLICATION_DATA_UT_TEMPORARY_FILE_NAME_LENGTH 8

// Allocates a buffer that holds size bytes of test content that is shifted by shift bytes from the
// test content of a file, so that different shifts give different content.
static uint8_t* FlApplicationDataUtAllocateShiftedContent(size_t size, size_t shift)
{
	uint8_t* content = FlApplicationDataUtAllocateByteBuffer(size);
	if (content != NULL)
	{
		for (size_t i = 0; i < size; i++)
		{
			content[i] = (uint8_t)((i + shift) % FL_APPLICATION_DATA_UT_CONTENT_PERIOD);
		}
	}
	return content;
}

// Creates the directory "FlApplicationDataUt_<process ID>_<name>" in the directory for temporary
// files and writes its path, with the extended-length prefix, null-terminated to path, a path
// buffer. The system accepts the path with the prefix whatever its length is, and the path without
// the prefix begins FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH WCHARs later. Returns the length
// of the path with the prefix, or 0 on failure.
static size_t FlApplicationDataUtCreateSaveDirectory(const WCHAR* name, WCHAR* path)
{
	size_t temporaryPathLength = FlApplicationDataUtBuildTemporaryPath(name, path);
	if (temporaryPathLength < 3 || path[1] != L':' || temporaryPathLength + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH >= FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
	{
		return 0;
	}

	memmove(path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path, (temporaryPathLength + 1) * sizeof(WCHAR));
	memcpy(path, FL_APPLICATION_DATA_UT_EXTENDED_PREFIX, FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH * sizeof(WCHAR));
	if (!CreateDirectoryW(path, NULL))
	{
		return 0;
	}
	return temporaryPathLength + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
}

// Appends a path separator, name and a terminating null character to the length WCHARs at path, a
// path buffer, and returns the new length. Returns 0 if the result does not fit.
static size_t FlApplicationDataUtAppendPathComponent(WCHAR* path, size_t length, const WCHAR* name)
{
	size_t nameLength = wcslen(name);
	if (length + 1 + nameLength >= FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
	{
		return 0;
	}

	path[length] = L'\\';
	memcpy(path + length + 1, name, (nameLength + 1) * sizeof(WCHAR));
	return length + 1 + nameLength;
}

/*
	Returns the number of entries, other than "." and "..", of the directory whose path of
	directoryLength WCHARs the system accepts as it is, or
	FL_APPLICATION_DATA_UT_INVALID_ENTRY_COUNT on failure.
	If removeEntries is not 0, every entry is also deleted: a file also when it is read-only, and
	a directory if it is empty. An entry that can not be deleted makes removing the directory fail,
	which the caller checks.
*/
static size_t FlApplicationDataUtCountDirectoryEntries(const WCHAR* directory, size_t directoryLength, int removeEntries)
{
	WCHAR* entryPath = FlApplicationDataUtAllocatePathBuffer();
	if (entryPath == NULL)
	{
		return FL_APPLICATION_DATA_UT_INVALID_ENTRY_COUNT;
	}

	size_t entryCount = FL_APPLICATION_DATA_UT_INVALID_ENTRY_COUNT;
	if (directoryLength + 2 < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
	{
		memcpy(entryPath, directory, directoryLength * sizeof(WCHAR));
		entryPath[directoryLength] = L'\\';
		entryPath[directoryLength + 1] = L'*';
		entryPath[directoryLength + 2] = L'\0';

		WIN32_FIND_DATAW findData;
		HANDLE find = FindFirstFileW(entryPath, &findData);
		if (find != INVALID_HANDLE_VALUE)
		{
			entryCount = 0;
			BOOL isFound = TRUE;
			DWORD findError = ERROR_NO_MORE_FILES;
			while (isFound)
			{
				if (wcscmp(findData.cFileName, L".") != 0 && wcscmp(findData.cFileName, L"..") != 0)
				{
					entryCount++;
					size_t nameLength = wcslen(findData.cFileName);
					if (removeEntries && directoryLength + 1 + nameLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
					{
						memcpy(entryPath + directoryLength + 1, findData.cFileName, (nameLength + 1) * sizeof(WCHAR));
						if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
						{
							(void)RemoveDirectoryW(entryPath);
						}
						else
						{
							if ((findData.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0)
							{
								(void)SetFileAttributesW(entryPath, FILE_ATTRIBUTE_NORMAL);
							}
							(void)DeleteFileW(entryPath);
						}
					}
				}

				isFound = FindNextFileW(find, &findData);
				if (!isFound)
				{
					findError = GetLastError();
				}
			}
			if (findError != ERROR_NO_MORE_FILES)
			{
				entryCount = FL_APPLICATION_DATA_UT_INVALID_ENTRY_COUNT;
			}
			if (!FindClose(find))
			{
				entryCount = FL_APPLICATION_DATA_UT_INVALID_ENTRY_COUNT;
			}
		}
	}

	free(entryPath);
	return entryCount;
}

// Checks that the directory whose path is the first directoryLength WCHARs of path, a writable
// path that the system accepts as it is, holds expectedEntryCount entries, deletes the entries and
// removes the directory. A temporary file that FlSaveFileUtf16 left behind is an entry too many.
static void FlApplicationDataUtRemoveSaveDirectory(_Inout_ size_t* testCount, _Inout_ size_t* failCount, WCHAR* path, size_t directoryLength, size_t expectedEntryCount, const char* testName)
{
	path[directoryLength] = L'\0';
	FL_UT_CHECK(FlApplicationDataUtCountDirectoryEntries(path, directoryLength, 1) == expectedEntryCount, testName);
	FL_UT_CHECK(RemoveDirectoryW(path), testName);
}

// Returns 1 when the file at a null-terminated path holds exactly the size bytes at expected. The
// file is read with the system directly, not with the library.
static int FlApplicationDataUtIsFileContentEqual(const WCHAR* path, size_t size, const uint8_t* expected)
{
	int isEqual = 0;
	HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file != INVALID_HANDLE_VALUE)
	{
		uint8_t* content = FlApplicationDataUtAllocateByteBuffer(size);
		LARGE_INTEGER fileSize;
		if (content != NULL && GetFileSizeEx(file, &fileSize) && fileSize.QuadPart >= 0 && (uint64_t)fileSize.QuadPart == (uint64_t)size)
		{
			isEqual = 1;
			size_t readSize = 0;
			while (isEqual && readSize != size)
			{
				size_t remainingSize = size - readSize;
				DWORD requestSize = (remainingSize < FL_APPLICATION_DATA_UT_WRITE_CHUNK_SIZE) ? (DWORD)remainingSize : (DWORD)FL_APPLICATION_DATA_UT_WRITE_CHUNK_SIZE;
				DWORD chunkSize = 0;
				if (!ReadFile(file, content + readSize, requestSize, &chunkSize, NULL) || chunkSize == 0)
				{
					isEqual = 0;
				}
				else
				{
					readSize += chunkSize;
				}
			}
			if (isEqual && size != 0 && memcmp(content, expected, size) != 0)
			{
				isEqual = 0;
			}
		}
		free(content);
		if (!CloseHandle(file))
		{
			isEqual = 0;
		}
	}
	return isEqual;
}

// Returns 1 when the file at a null-terminated path holds exactly size bytes of the test content
// shifted by shift bytes. A shift of 0 is the content that FlApplicationDataUtWriteContentFile
// writes.
static int FlApplicationDataUtIsFileShiftedContent(const WCHAR* path, size_t size, size_t shift)
{
	uint8_t* content = FlApplicationDataUtAllocateShiftedContent(size, shift);
	int isEqual = content != NULL && FlApplicationDataUtIsFileContentEqual(path, size, content);
	free(content);
	return isEqual;
}

// Calls FlSaveFileUtf16 for the pathLength WCHARs at path. The WCHAR at path[pathLength], which
// must be writable, is replaced with a letter for the call and restored to a null character after
// it, so the function saves a file of another name if it reads the path past its length.
static HRESULT FlApplicationDataUtSaveFile(size_t pathLength, WCHAR* path, size_t size, const uint8_t* data)
{
	path[pathLength] = L'x';
	HRESULT result = FlSaveFileUtf16(pathLength, path, size, data);
	path[pathLength] = L'\0';
	return result;
}

// Saves size bytes of the test content shifted by shift bytes to the savePathLength WCHARs at
// savePath with FlApplicationDataUtSaveFile, and checks that the save succeeds and that the file
// at verifyPath, a null-terminated path of the same file that the system accepts as it is, then
// holds exactly that content.
static void FlApplicationDataUtCheckSaveFile(_Inout_ size_t* testCount, _Inout_ size_t* failCount, size_t savePathLength, WCHAR* savePath, const WCHAR* verifyPath, size_t size, size_t shift, const char* testName)
{
	uint8_t* content = FlApplicationDataUtAllocateShiftedContent(size, shift);
	FL_UT_CHECK(content != NULL, testName);
	if (content != NULL)
	{
		FL_UT_CHECK(FlApplicationDataUtSaveFile(savePathLength, savePath, size, content) == S_OK, testName);
		FL_UT_CHECK(FlApplicationDataUtIsFileContentEqual(verifyPath, size, content), testName);
	}
	free(content);
}

// A file that does not exist is created with the data, and nothing else is left in its directory.
static void FlApplicationDataUtSaveFileNew(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileNew_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveNew", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileNew_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Content.bin");
		FL_UT_CHECK(pathLength != 0, "SaveFileNew_Path");
		if (pathLength != 0)
		{
			FlApplicationDataUtCheckSaveFile(testCount, failCount, pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 1, "SaveFileNew");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileNew_OneEntry");
	}
	free(path);
}

// A file that exists is replaced by larger and by smaller data, and nothing of the previous
// content remains.
static void FlApplicationDataUtSaveFileOverwrite(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileOverwrite_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveOverwrite", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileOverwrite_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Content.bin");
		int isCreated = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE);
		FL_UT_CHECK(isCreated, "SaveFileOverwrite_Create");
		if (isCreated)
		{
			size_t savePathLength = pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			WCHAR* savePath = path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, 1, "SaveFileOverwrite_Larger");
			FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, FL_APPLICATION_DATA_UT_SMALLER_FILE_SIZE, 2, "SaveFileOverwrite_Smaller");
			FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, FL_APPLICATION_DATA_UT_SMALLER_FILE_SIZE, 3, "SaveFileOverwrite_SameSize");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileOverwrite_OneEntry");
	}
	free(path);
}

// Data of no bytes saves an empty file, with or without a pointer to the data, as a new file and
// over a file that is not empty.
static void FlApplicationDataUtSaveFileEmpty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileEmpty_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveEmpty", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileEmpty_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Empty.bin");
		FL_UT_CHECK(pathLength != 0, "SaveFileEmpty_Path");
		if (pathLength != 0)
		{
			size_t savePathLength = pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			WCHAR* savePath = path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;

			// A new file, without a pointer to the data.
			FL_UT_CHECK(FlApplicationDataUtSaveFile(savePathLength, savePath, 0, NULL) == S_OK, "SaveFileEmpty_NewNoData");
			FL_UT_CHECK(FlApplicationDataUtIsFileContentEqual(path, 0, NULL), "SaveFileEmpty_NewNoDataContent");

			// Over a file that is not empty, without and with a pointer to the data.
			FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 1, "SaveFileEmpty_NotEmpty");
			FL_UT_CHECK(FlApplicationDataUtSaveFile(savePathLength, savePath, 0, NULL) == S_OK, "SaveFileEmpty_ReplaceNoData");
			FL_UT_CHECK(FlApplicationDataUtIsFileContentEqual(path, 0, NULL), "SaveFileEmpty_ReplaceNoDataContent");

			FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 2, "SaveFileEmpty_NotEmptyAgain");
			FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, 0, 0, "SaveFileEmpty_ReplaceWithData");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileEmpty_OneEntry");
	}
	free(path);
}

// Data that is larger than what the function writes with one call is saved completely and in the
// right order.
static void FlApplicationDataUtSaveFileLarge(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileLarge_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveLarge", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileLarge_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Large.bin");
		FL_UT_CHECK(pathLength != 0, "SaveFileLarge_Path");
		if (pathLength != 0)
		{
			FlApplicationDataUtCheckSaveFile(testCount, failCount, pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path, FL_APPLICATION_DATA_UT_LARGE_FILE_SIZE, 1, "SaveFileLarge");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileLarge_OneEntry");
	}
	free(path);
}

// Saving one file many times leaves the data of the last save and no temporary files.
static void FlApplicationDataUtSaveFileRepeated(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileRepeated_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveRepeated", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileRepeated_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Repeated.bin");
		FL_UT_CHECK(pathLength != 0, "SaveFileRepeated_Path");
		if (pathLength != 0)
		{
			for (size_t i = 0; i < FL_APPLICATION_DATA_UT_REPEATED_SAVE_COUNT; i++)
			{
				size_t size = ((i * FL_APPLICATION_DATA_UT_REPEATED_SAVE_SIZE_STEP) % FL_APPLICATION_DATA_UT_REPEATED_SAVE_SIZE_PERIOD) + 1;
				FlApplicationDataUtCheckSaveFile(testCount, failCount, pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path, size, i, "SaveFileRepeated");
			}
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileRepeated_OneEntry");
	}
	free(path);
}

// A file that FlSaveFileUtf16 saved is loaded by FlLoadFileUtf16 with the same content.
static void FlApplicationDataUtSaveFileRoundTrip(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileRoundTrip_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveRoundTrip", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileRoundTrip_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"RoundTrip.bin");
		uint8_t* content = FlApplicationDataUtAllocateShiftedContent(FL_APPLICATION_DATA_UT_FILE_SIZE, 1);
		uint8_t* buffer = FlApplicationDataUtAllocateByteBuffer(FL_APPLICATION_DATA_UT_FILE_SIZE);
		FL_UT_CHECK(pathLength != 0 && content != NULL && buffer != NULL, "SaveFileRoundTrip_Prepare");
		if (pathLength != 0 && content != NULL && buffer != NULL)
		{
			size_t savePathLength = pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			WCHAR* savePath = path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			FL_UT_CHECK(FlSaveFileUtf16(savePathLength, savePath, FL_APPLICATION_DATA_UT_FILE_SIZE, content) == S_OK, "SaveFileRoundTrip_Save");

			size_t fileSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlLoadFileUtf16(savePathLength, savePath, FL_APPLICATION_DATA_UT_FILE_SIZE, buffer, &fileSize) == S_OK, "SaveFileRoundTrip_Load");
			FL_UT_CHECK(fileSize == FL_APPLICATION_DATA_UT_FILE_SIZE, "SaveFileRoundTrip_Size");
			FL_UT_CHECK(memcmp(buffer, content, FL_APPLICATION_DATA_UT_FILE_SIZE) == 0, "SaveFileRoundTrip_Content");
		}
		free(content);
		free(buffer);
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileRoundTrip_OneEntry");
	}
	free(path);
}

// Forward slashes, "." and ".." components, the extended-length prefix and a path separator at the
// end of the path are accepted, and all of them save the same file.
static void FlApplicationDataUtSaveFilePathForms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* savePath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL && savePath != NULL, "SaveFilePathForms_Allocate");
	size_t directoryLength = (path != NULL && savePath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SavePathForms", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFilePathForms_Directory");
	if (directoryLength != 0)
	{
		static const WCHAR fileName[] = L"Forms.bin";
		static const WCHAR detour[] = L".\\Missing\\..\\.";
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, fileName);
		FL_UT_CHECK(pathLength != 0, "SaveFilePathForms_Path");
		if (pathLength != 0)
		{
			size_t plainPathLength = pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			const WCHAR* plainPath = path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			size_t plainDirectoryLength = directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;

			// Every path separator as a forward slash.
			for (size_t i = 0; i <= plainPathLength; i++)
			{
				savePath[i] = (plainPath[i] == L'\\') ? L'/' : plainPath[i];
			}
			FlApplicationDataUtCheckSaveFile(testCount, failCount, plainPathLength, savePath, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 1, "SaveFilePathForms_ForwardSlashes");

			// "." and ".." components between the directory and the file name. The directory that
			// ".." leaves does not exist.
			memcpy(savePath, plainPath, plainDirectoryLength * sizeof(WCHAR));
			savePath[plainDirectoryLength] = L'\0';
			size_t savePathLength = FlApplicationDataUtAppendPathComponent(savePath, plainDirectoryLength, detour);
			savePathLength = (savePathLength != 0) ? FlApplicationDataUtAppendPathComponent(savePath, savePathLength, fileName) : 0;
			FL_UT_CHECK(savePathLength != 0, "SaveFilePathForms_DotComponentsPath");
			if (savePathLength != 0)
			{
				FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 2, "SaveFilePathForms_DotComponents");
			}

			// The extended-length prefix on a short path.
			memcpy(savePath, path, (pathLength + 1) * sizeof(WCHAR));
			FlApplicationDataUtCheckSaveFile(testCount, failCount, pathLength, savePath, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 3, "SaveFilePathForms_ExtendedPrefix");

			// A path separator at the end of the path is removed.
			memcpy(savePath, plainPath, plainPathLength * sizeof(WCHAR));
			savePath[plainPathLength] = L'\\';
			savePath[plainPathLength + 1] = L'\0';
			FlApplicationDataUtCheckSaveFile(testCount, failCount, plainPathLength + 1, savePath, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 4, "SaveFilePathForms_SeparatorAtEnd");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFilePathForms_OneEntry");
	}
	free(path);
	free(savePath);
}

/*
	Creates a subdirectory, whose name is subdirectoryNameLength letters, in the test directory
	whose path with the extended-length prefix is the first directoryLength WCHARs of path, a path
	buffer. Saves a file named fileName in the subdirectory twice, through its path without the
	prefix, checks both saves and that only the file is left in the subdirectory, and removes the
	subdirectory.
	If expectedSavePathLength is not 0, the path that is given to FlSaveFileUtf16 must have that
	length.
*/
static void FlApplicationDataUtCheckSaveInSubdirectory(_Inout_ size_t* testCount, _Inout_ size_t* failCount, WCHAR* path, size_t directoryLength, size_t subdirectoryNameLength, const WCHAR* fileName, size_t expectedSavePathLength, const char* testName)
{
	int isNameValid = subdirectoryNameLength != 0 && subdirectoryNameLength <= FL_APPLICATION_DATA_UT_MAX_DIRECTORY_NAME_LENGTH && directoryLength + 1 + subdirectoryNameLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH;
	FL_UT_CHECK(isNameValid, testName);
	if (isNameValid)
	{
		size_t subdirectoryLength = directoryLength;
		path[subdirectoryLength++] = L'\\';
		for (size_t i = 0; i < subdirectoryNameLength; i++)
		{
			path[subdirectoryLength++] = L'a';
		}
		path[subdirectoryLength] = L'\0';

		int isCreated = CreateDirectoryW(path, NULL);
		FL_UT_CHECK(isCreated, testName);
		if (isCreated)
		{
			size_t pathLength = FlApplicationDataUtAppendPathComponent(path, subdirectoryLength, fileName);
			FL_UT_CHECK(pathLength != 0, testName);
			if (pathLength != 0)
			{
				size_t savePathLength = pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
				WCHAR* savePath = path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
				FL_UT_CHECK(expectedSavePathLength == 0 || savePathLength == expectedSavePathLength, testName);
				FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 1, testName);
				FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, 2, testName);
			}
			FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, subdirectoryLength, 1, testName);
		}
	}
	path[directoryLength] = L'\0';
}

// A file whose path is longer than MAX_PATH - 1 characters is saved, and saved again, when its
// path is given without the extended-length prefix.
static void FlApplicationDataUtSaveFileLongPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileLongPath_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveLongPath", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileLongPath_Directory");
	if (directoryLength != 0)
	{
		FL_UT_CHECK(directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH + FL_APPLICATION_DATA_UT_LONG_DIRECTORY_NAME_LENGTH > MAX_PATH, "SaveFileLongPath_PathLength");
		FlApplicationDataUtCheckSaveInSubdirectory(testCount, failCount, path, directoryLength, FL_APPLICATION_DATA_UT_LONG_DIRECTORY_NAME_LENGTH, L"Content.bin", 0, "SaveFileLongPath");
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "SaveFileLongPath_Empty");
	}
	free(path);
}

// The path of the temporary file needs the extended-length prefix when the path of the file does
// not, and the other way around, because the two paths differ in length: the file is saved in both
// cases.
static void FlApplicationDataUtSaveFilePathLengthBoundary(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFilePathLengthBoundary_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveBoundary", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFilePathLengthBoundary_Directory");
	if (directoryLength != 0)
	{
		static const WCHAR shortFileName[] = L"x";
		static const WCHAR longFileName[] = L"LongFileName.bin";
		size_t shortFileNameLength = wcslen(shortFileName);
		size_t longFileNameLength = wcslen(longFileName);

		// Length of the path of the test directory without the prefix, and of the two path
		// separators that the subdirectory and the file name add.
		size_t plainDirectoryLength = directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
		size_t separatorCount = 2;

		// The path of the file is the longest one that needs no prefix, and its file name is
		// shorter than that of the temporary file, so only the temporary file needs the prefix.
		size_t shortPathLength = FL_APPLICATION_DATA_UT_MAX_SHORT_PATH_LENGTH;
		int isShortCasePossible = shortPathLength > plainDirectoryLength + separatorCount + shortFileNameLength;
		FL_UT_CHECK(isShortCasePossible, "SaveFilePathLengthBoundary_TemporaryPrefixedPossible");
		if (isShortCasePossible)
		{
			FL_UT_CHECK(shortPathLength - shortFileNameLength + FL_APPLICATION_DATA_UT_TEMPORARY_FILE_NAME_LENGTH > FL_APPLICATION_DATA_UT_MAX_SHORT_PATH_LENGTH, "SaveFilePathLengthBoundary_TemporaryPrefixedLength");
			FlApplicationDataUtCheckSaveInSubdirectory(testCount, failCount, path, directoryLength, shortPathLength - plainDirectoryLength - separatorCount - shortFileNameLength, shortFileName, shortPathLength, "SaveFilePathLengthBoundary_TemporaryPrefixed");
		}

		// The path of the file is the shortest one that needs the prefix, and its file name is
		// longer than that of the temporary file, so the temporary file needs no prefix.
		size_t longPathLength = FL_APPLICATION_DATA_UT_MAX_SHORT_PATH_LENGTH + 1;
		int isLongCasePossible = longPathLength > plainDirectoryLength + separatorCount + longFileNameLength;
		FL_UT_CHECK(isLongCasePossible, "SaveFilePathLengthBoundary_FilePrefixedPossible");
		if (isLongCasePossible)
		{
			FL_UT_CHECK(longPathLength - longFileNameLength + FL_APPLICATION_DATA_UT_TEMPORARY_FILE_NAME_LENGTH <= FL_APPLICATION_DATA_UT_MAX_SHORT_PATH_LENGTH, "SaveFilePathLengthBoundary_FilePrefixedLength");
			FlApplicationDataUtCheckSaveInSubdirectory(testCount, failCount, path, directoryLength, longPathLength - plainDirectoryLength - separatorCount - longFileNameLength, longFileName, longPathLength, "SaveFilePathLengthBoundary_FilePrefixed");
		}

		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "SaveFilePathLengthBoundary_Empty");
	}
	free(path);
}

// A file is not saved in a directory that does not exist, and the directory is not created.
static void FlApplicationDataUtSaveFileMissingDirectory(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileMissingDirectory_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveMissing", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileMissingDirectory_Directory");
	if (directoryLength != 0)
	{
		uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Missing");
		pathLength = (pathLength != 0) ? FlApplicationDataUtAppendPathComponent(path, pathLength, L"Content.bin") : 0;
		FL_UT_CHECK(pathLength != 0, "SaveFileMissingDirectory_Path");
		if (pathLength != 0)
		{
			HRESULT result = FlApplicationDataUtSaveFile(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, sizeof(data), data);
			FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), "SaveFileMissingDirectory");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "SaveFileMissingDirectory_Empty");
	}
	free(path);
}

// A path with a volume root that can not be normalized, because its ".." components lead above the
// root directory of the volume, is rejected. Relative paths are tested by
// FlApplicationDataUtSaveFileRelative.
static void FlApplicationDataUtSaveFileNotFullyQualified(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR escapingPath[] = L"C:\\..\\FlApplicationDataUtSave.bin";
	uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };

	FL_UT_CHECK(FlApplicationDataUtSaveFile(wcslen(escapingPath), escapingPath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "SaveFileNotFullyQualified_Escaping");
}

// A path that names the root directory of a volume has no file name and is rejected.
static void FlApplicationDataUtSaveFileNoFileName(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR volumeRootPath[] = L"C:\\";
	WCHAR prefixedVolumeRootPath[] = L"\\\\?\\C:\\";
	WCHAR shareRootPath[] = L"\\\\server\\share\\";
	uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };

	FL_UT_CHECK(FlApplicationDataUtSaveFile(wcslen(volumeRootPath), volumeRootPath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "SaveFileNoFileName_VolumeRoot");
	FL_UT_CHECK(FlApplicationDataUtSaveFile(wcslen(prefixedVolumeRootPath), prefixedVolumeRootPath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "SaveFileNoFileName_PrefixedVolumeRoot");
	FL_UT_CHECK(FlApplicationDataUtSaveFile(wcslen(shareRootPath), shareRootPath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "SaveFileNoFileName_ShareRoot");
}

// A path that is longer than any path can be is rejected: as it is given, with the extended-length
// prefix that its length requires, and when only the path of the temporary file is too long.
static void FlApplicationDataUtSaveFilePathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFilePathTooLong_Allocate");
	if (path != NULL)
	{
		uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };

		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = L'C';
		path[pathLength++] = L':';
		while (pathLength != FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? L'\\' : L'a';
			pathLength++;
		}

		// One character more than the longest path.
		FL_UT_CHECK(FlSaveFileUtf16(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "SaveFilePathTooLong_Given");

		// The longest path, which no longer is one with the prefix that a path of its length needs.
		FL_UT_CHECK(FlSaveFileUtf16(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1, path, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "SaveFilePathTooLong_Prefixed");

		// The longest path with the prefix, whose file name is one character. The path itself is
		// valid, but the path of the temporary file, whose file name is longer, is too long.
		size_t prefixLength = FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
		size_t longestPathLength = FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1;
		memcpy(path, FL_APPLICATION_DATA_UT_EXTENDED_PREFIX, prefixLength * sizeof(WCHAR));
		pathLength = prefixLength;
		path[pathLength++] = L'C';
		path[pathLength++] = L':';
		while (pathLength != longestPathLength)
		{
			path[pathLength] = ((pathLength - prefixLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? L'\\' : L'a';
			pathLength++;
		}
		int isFileNameOneCharacter = path[longestPathLength - 3] != L'\\' && path[longestPathLength - 1] != L'\\';
		path[longestPathLength - 2] = L'\\';
		FL_UT_CHECK(isFileNameOneCharacter, "SaveFilePathTooLong_TemporaryPathShape");
		FL_UT_CHECK(FlSaveFileUtf16(longestPathLength, path, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "SaveFilePathTooLong_TemporaryPath");
	}
	free(path);
}

// A directory is not replaced by a file, and nothing is left in the directory that contains it.
static void FlApplicationDataUtSaveFileTargetIsDirectory(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileTargetIsDirectory_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveDirectory", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileTargetIsDirectory_Directory");
	if (directoryLength != 0)
	{
		uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Target");
		int isCreated = pathLength != 0 && CreateDirectoryW(path, NULL);
		FL_UT_CHECK(isCreated, "SaveFileTargetIsDirectory_Create");
		if (isCreated)
		{
			HRESULT result = FlApplicationDataUtSaveFile(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, sizeof(data), data);
			FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), "SaveFileTargetIsDirectory");

			DWORD attributes = GetFileAttributesW(path);
			FL_UT_CHECK(attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0, "SaveFileTargetIsDirectory_StillDirectory");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileTargetIsDirectory_OneEntry");
	}
	free(path);
}

// A read-only file is not replaced: it keeps its content, and nothing else is left in its
// directory.
static void FlApplicationDataUtSaveFileReadOnlyTarget(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileReadOnlyTarget_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveReadOnly", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileReadOnlyTarget_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"ReadOnly.bin");
		int isCreated = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE) && SetFileAttributesW(path, FILE_ATTRIBUTE_READONLY);
		uint8_t* content = FlApplicationDataUtAllocateShiftedContent(FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, 1);
		FL_UT_CHECK(isCreated && content != NULL, "SaveFileReadOnlyTarget_Create");
		if (isCreated && content != NULL)
		{
			HRESULT result = FlApplicationDataUtSaveFile(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, content);
			FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), "SaveFileReadOnlyTarget");
			FL_UT_CHECK(FlApplicationDataUtIsFileShiftedContent(path, FL_APPLICATION_DATA_UT_FILE_SIZE, 0), "SaveFileReadOnlyTarget_Unchanged");
		}
		free(content);
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileReadOnlyTarget_OneEntry");
	}
	free(path);
}

// A file that is open is not replaced: it keeps its content, and nothing else is left in its
// directory. The file is replaced when it is no longer open.
static void FlApplicationDataUtSaveFileTargetOpen(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileTargetOpen_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveOpen", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileTargetOpen_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Open.bin");
		int isCreated = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE);
		uint8_t* content = FlApplicationDataUtAllocateShiftedContent(FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, 1);
		FL_UT_CHECK(isCreated && content != NULL, "SaveFileTargetOpen_Create");
		if (isCreated && content != NULL)
		{
			size_t savePathLength = pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			WCHAR* savePath = path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;

			HANDLE reader = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
			FL_UT_CHECK(reader != INVALID_HANDLE_VALUE, "SaveFileTargetOpen_OpenReader");
			if (reader != INVALID_HANDLE_VALUE)
			{
				HRESULT result = FlApplicationDataUtSaveFile(savePathLength, savePath, FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, content);
				FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), "SaveFileTargetOpen_Reader");
				FL_UT_CHECK(FlApplicationDataUtIsFileShiftedContent(path, FL_APPLICATION_DATA_UT_FILE_SIZE, 0), "SaveFileTargetOpen_Unchanged");
				path[directoryLength] = L'\0';
				FL_UT_CHECK(FlApplicationDataUtCountDirectoryEntries(path, directoryLength, 0) == 1, "SaveFileTargetOpen_OneEntryWhileOpen");
				path[directoryLength] = L'\\';
				FL_UT_CHECK(CloseHandle(reader), "SaveFileTargetOpen_CloseReader");
			}

			FlApplicationDataUtCheckSaveFile(testCount, failCount, savePathLength, savePath, path, FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, 1, "SaveFileTargetOpen_Closed");
		}
		free(content);
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileTargetOpen_OneEntry");
	}
	free(path);
}

// A path that names a pipe or a device instead of a file on a disk is not saved.
static void FlApplicationDataUtSaveFileNotDiskFile(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };
	WCHAR nullDevicePath[] = L"\\\\.\\NUL";
	WCHAR nullDeviceFilePath[] = L"\\\\.\\NUL\\Content.bin";
	FL_UT_CHECK(FAILED(FlApplicationDataUtSaveFile(wcslen(nullDevicePath), nullDevicePath, sizeof(data), data)), "SaveFileNotDiskFile_NullDevice");
	FL_UT_CHECK(FAILED(FlApplicationDataUtSaveFile(wcslen(nullDeviceFilePath), nullDeviceFilePath, sizeof(data), data)), "SaveFileNotDiskFile_NullDeviceFile");

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "SaveFileNotDiskFile_Allocate");
	if (path != NULL)
	{
		size_t directoryLength = wcslen(FL_APPLICATION_DATA_UT_PIPE_DIRECTORY);
		memcpy(path, FL_APPLICATION_DATA_UT_PIPE_DIRECTORY, directoryLength * sizeof(WCHAR));
		size_t pathLength = FlApplicationDataUtAppendUniqueName(path, directoryLength, L"SavePipe");
		HANDLE pipe = (pathLength != 0) ? CreateNamedPipeW(path, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 0, 0, NULL) : INVALID_HANDLE_VALUE;
		FL_UT_CHECK(pipe != INVALID_HANDLE_VALUE, "SaveFileNotDiskFile_CreatePipe");
		if (pipe != INVALID_HANDLE_VALUE)
		{
			FL_UT_CHECK(FAILED(FlApplicationDataUtSaveFile(pathLength, path, sizeof(data), data)), "SaveFileNotDiskFile_Pipe");
			FL_UT_CHECK(CloseHandle(pipe), "SaveFileNotDiskFile_ClosePipe");
		}
	}
	free(path);
}

// Invalid argument combinations are rejected.
static void FlApplicationDataUtSaveFileInvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\FlUt\\Content.bin";
	static const WCHAR pathWithNullCharacter[] = L"C:\\FlUt\0Content.bin";
	size_t pathLength = (sizeof(path) / sizeof(path[0])) - 1;
	uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };

	FL_UT_CHECK(FlSaveFileUtf16(pathLength, NULL, sizeof(data), data) == E_INVALIDARG, "SaveFileInvalid_NullPath");
	FL_UT_CHECK(FlSaveFileUtf16(0, path, sizeof(data), data) == E_INVALIDARG, "SaveFileInvalid_EmptyPath");
	FL_UT_CHECK(FlSaveFileUtf16(pathLength, path, sizeof(data), NULL) == E_INVALIDARG, "SaveFileInvalid_NullData");

	// A null character inside the path, and the terminating null character counted into the length.
	FL_UT_CHECK(FlSaveFileUtf16((sizeof(pathWithNullCharacter) / sizeof(pathWithNullCharacter[0])) - 1, pathWithNullCharacter, sizeof(data), data) == E_INVALIDARG, "SaveFileInvalid_NullCharacter");
	FL_UT_CHECK(FlSaveFileUtf16(pathLength + 1, path, sizeof(data), data) == E_INVALIDARG, "SaveFileInvalid_CountedTerminator");

	FL_UT_CHECK(FlSaveFileUtf16(0, NULL, 0, NULL) == E_INVALIDARG, "SaveFileInvalid_AllNull");
	FL_UT_CHECK(FlSaveFileUtf16(0, NULL, sizeof(data), NULL) == E_INVALIDARG, "SaveFileInvalid_AllNullWithSize");
}

// ============================================================================
// FlSaveFileUtf8
// ============================================================================

// Calls FlSaveFileUtf8 for the pathLength bytes at path. The byte at path[pathLength], which must
// be writable, is replaced with a letter for the call and restored to a null character after it,
// so the function saves a file of another name if it reads the path past its length.
static HRESULT FlApplicationDataUtSaveFileUtf8(size_t pathLength, char* path, size_t size, const uint8_t* data)
{
	path[pathLength] = 'x';
	HRESULT result = FlSaveFileUtf8(pathLength, path, size, data);
	path[pathLength] = '\0';
	return result;
}

// Saves size bytes of the test content shifted by shift bytes to the savePathLength bytes at
// savePath with FlApplicationDataUtSaveFileUtf8, and checks that the save succeeds and that the
// file at verifyPath, a null-terminated UTF-16 path of the same file that the system accepts as it
// is, then holds exactly that content.
static void FlApplicationDataUtCheckSaveFileUtf8(_Inout_ size_t* testCount, _Inout_ size_t* failCount, size_t savePathLength, char* savePath, const WCHAR* verifyPath, size_t size, size_t shift, const char* testName)
{
	uint8_t* content = FlApplicationDataUtAllocateShiftedContent(size, shift);
	FL_UT_CHECK(content != NULL, testName);
	if (content != NULL)
	{
		FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(savePathLength, savePath, size, content) == S_OK, testName);
		FL_UT_CHECK(FlApplicationDataUtIsFileContentEqual(verifyPath, size, content), testName);
	}
	free(content);
}

// Appends a path separator and fileName to the path of a test directory, which is the first
// directoryLength WCHARs of path with the extended-length prefix, and writes the UTF-8 form of the
// result without the prefix null-terminated to utf8Path, a UTF-8 buffer. Returns the length of the
// UTF-8 path, or 0 on failure.
static size_t FlApplicationDataUtBuildSavePathUtf8(WCHAR* path, size_t directoryLength, const WCHAR* fileName, char* utf8Path)
{
	size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, fileName);
	if (pathLength == 0)
	{
		return 0;
	}
	return FlApplicationDataUtConvertPathToUtf8(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, utf8Path);
}

// A file whose name holds characters that take two, three and four bytes in UTF-8 is created
// through its UTF-8 path, replaced by larger and by smaller data, and loaded with FlLoadFileUtf8.
// Nothing else is left in its directory.
static void FlApplicationDataUtSaveFileUtf8Content(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "SaveFileUtf8Content_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveUtf8Content", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileUtf8Content_Directory");
	if (directoryLength != 0)
	{
		size_t utf8PathLength = FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, utf8Path);
		FL_UT_CHECK(utf8PathLength != 0, "SaveFileUtf8Content_Path");
		if (utf8PathLength != 0)
		{
			FlApplicationDataUtCheckSaveFileUtf8(testCount, failCount, utf8PathLength, utf8Path, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 1, "SaveFileUtf8Content_New");
			FlApplicationDataUtCheckSaveFileUtf8(testCount, failCount, utf8PathLength, utf8Path, path, FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, 2, "SaveFileUtf8Content_Larger");
			FlApplicationDataUtCheckSaveFileUtf8(testCount, failCount, utf8PathLength, utf8Path, path, FL_APPLICATION_DATA_UT_SMALLER_FILE_SIZE, 3, "SaveFileUtf8Content_Smaller");

			// The file is saved back to the content that FlApplicationDataUtCheckLoadFileUtf8 expects.
			FlApplicationDataUtCheckSaveFileUtf8(testCount, failCount, utf8PathLength, utf8Path, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 0, "SaveFileUtf8Content_RoundTripSave");
			FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, utf8PathLength, utf8Path, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "SaveFileUtf8Content_RoundTripLoad");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileUtf8Content_OneEntry");
	}
	free(path);
	free(utf8Path);
}

// Data of no bytes saves an empty file, with or without a pointer to the data, as a new file and
// over a file that is not empty.
static void FlApplicationDataUtSaveFileUtf8Empty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "SaveFileUtf8Empty_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveUtf8Empty", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileUtf8Empty_Directory");
	if (directoryLength != 0)
	{
		size_t utf8PathLength = FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, utf8Path);
		FL_UT_CHECK(utf8PathLength != 0, "SaveFileUtf8Empty_Path");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(utf8PathLength, utf8Path, 0, NULL) == S_OK, "SaveFileUtf8Empty_NewNoData");
			FL_UT_CHECK(FlApplicationDataUtIsFileContentEqual(path, 0, NULL), "SaveFileUtf8Empty_NewNoDataContent");

			FlApplicationDataUtCheckSaveFileUtf8(testCount, failCount, utf8PathLength, utf8Path, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 1, "SaveFileUtf8Empty_NotEmpty");
			FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(utf8PathLength, utf8Path, 0, NULL) == S_OK, "SaveFileUtf8Empty_ReplaceNoData");
			FL_UT_CHECK(FlApplicationDataUtIsFileContentEqual(path, 0, NULL), "SaveFileUtf8Empty_ReplaceNoDataContent");

			FlApplicationDataUtCheckSaveFileUtf8(testCount, failCount, utf8PathLength, utf8Path, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 2, "SaveFileUtf8Empty_NotEmptyAgain");
			FlApplicationDataUtCheckSaveFileUtf8(testCount, failCount, utf8PathLength, utf8Path, path, 0, 0, "SaveFileUtf8Empty_ReplaceWithData");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileUtf8Empty_OneEntry");
	}
	free(path);
	free(utf8Path);
}

// A file whose name holds the replacement character U+FFFD is saved through its valid UTF-8 path,
// but not through a path that has an invalid byte in place of that character, although the
// conversion to UTF-16 turns that path into the path of the same file. The file keeps its content,
// and nothing else is left in its directory.
static void FlApplicationDataUtSaveFileUtf8ReplacementCharacter(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	uint8_t* content = FlApplicationDataUtAllocateShiftedContent(FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, 2);
	FL_UT_CHECK(path != NULL && utf8Path != NULL && content != NULL, "SaveFileUtf8ReplacementCharacter_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL && content != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveUtf8Replacement", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileUtf8ReplacementCharacter_Directory");
	if (directoryLength != 0)
	{
		size_t utf8PathLength = FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME, utf8Path);
		FL_UT_CHECK(utf8PathLength != 0, "SaveFileUtf8ReplacementCharacter_Path");
		if (utf8PathLength != 0)
		{
			FlApplicationDataUtCheckSaveFileUtf8(testCount, failCount, utf8PathLength, utf8Path, path, FL_APPLICATION_DATA_UT_FILE_SIZE, 1, "SaveFileUtf8ReplacementCharacter_Valid");

			// The last U+FFFD of the path is the one in the file name.
			size_t characterLength = strlen(FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8);
			size_t characterOffset = utf8PathLength;
			for (size_t i = 0; i + characterLength <= utf8PathLength; i++)
			{
				if (memcmp(utf8Path + i, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8, characterLength) == 0)
				{
					characterOffset = i;
				}
			}
			FL_UT_CHECK(characterOffset != utf8PathLength, "SaveFileUtf8ReplacementCharacter_Find");
			if (characterOffset != utf8PathLength)
			{
				// The character is replaced with one invalid byte, and the rest of the path with its
				// terminating null character is moved after that byte.
				size_t invalidPathLength = utf8PathLength - characterLength + 1;
				utf8Path[characterOffset] = FL_APPLICATION_DATA_UT_INVALID_UTF8_BYTE;
				memmove(utf8Path + characterOffset + 1, utf8Path + characterOffset + characterLength, utf8PathLength - characterOffset - characterLength + 1);
				HRESULT result = FlApplicationDataUtSaveFileUtf8(invalidPathLength, utf8Path, FL_APPLICATION_DATA_UT_LARGER_FILE_SIZE, content);
				FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "SaveFileUtf8ReplacementCharacter_InvalidByte");
				FL_UT_CHECK(FlApplicationDataUtIsFileShiftedContent(path, FL_APPLICATION_DATA_UT_FILE_SIZE, 1), "SaveFileUtf8ReplacementCharacter_Unchanged");
			}
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "SaveFileUtf8ReplacementCharacter_OneEntry");
	}
	free(path);
	free(utf8Path);
	free(content);
}

// Paths that are not valid UTF-8 are rejected: an overlong encoding of "/", an encoded surrogate, a
// continuation byte without a lead byte, a sequence that the end of the path cuts short, a code
// point above U+10FFFF and a byte that never occurs in UTF-8.
static void FlApplicationDataUtSaveFileUtf8InvalidEncoding(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char overlongPath[] = "C:\\FlUt\xC0\xAF" "Content.bin";
	char surrogatePath[] = "C:\\FlUt\\\xED\xA0\xBD.bin";
	char continuationPath[] = "C:\\FlUt\\\x80.bin";
	char truncatedPath[] = "C:\\FlUt\\Content\xE2\x82";
	char outOfRangePath[] = "C:\\FlUt\\\xF4\x90\x80\x80.bin";
	char invalidBytePath[] = "C:\\FlUt\\\xFF.bin";
	uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };

	FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(strlen(overlongPath), overlongPath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "SaveFileUtf8InvalidEncoding_Overlong");
	FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(strlen(surrogatePath), surrogatePath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "SaveFileUtf8InvalidEncoding_Surrogate");
	FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(strlen(continuationPath), continuationPath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "SaveFileUtf8InvalidEncoding_Continuation");
	FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(strlen(truncatedPath), truncatedPath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "SaveFileUtf8InvalidEncoding_Truncated");
	FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(strlen(outOfRangePath), outOfRangePath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "SaveFileUtf8InvalidEncoding_OutOfRange");
	FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(strlen(invalidBytePath), invalidBytePath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "SaveFileUtf8InvalidEncoding_InvalidByte");
}

// A failure of FlSaveFileUtf16 is reported as it is: a path that can not be normalized, a path
// without a file name and a directory that does not exist.
static void FlApplicationDataUtSaveFileUtf8Utf16Failure(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char escapingPath[] = "C:\\..\\FlApplicationDataUtSave.bin";
	char volumeRootPath[] = "C:\\";
	uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };
	FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(strlen(escapingPath), escapingPath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "SaveFileUtf8Utf16Failure_Escaping");
	FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(strlen(volumeRootPath), volumeRootPath, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "SaveFileUtf8Utf16Failure_VolumeRoot");

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "SaveFileUtf8Utf16Failure_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"SaveUtf8Missing", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "SaveFileUtf8Utf16Failure_Directory");
	if (directoryLength != 0)
	{
		size_t missingDirectoryLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Missing");
		size_t utf8PathLength = (missingDirectoryLength != 0) ? FlApplicationDataUtBuildSavePathUtf8(path, missingDirectoryLength, L"Content.bin", utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "SaveFileUtf8Utf16Failure_Path");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(utf8PathLength, utf8Path, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), "SaveFileUtf8Utf16Failure_MissingDirectory");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "SaveFileUtf8Utf16Failure_Empty");
	}
	free(path);
	free(utf8Path);
}

// A path that is longer than any path can be is rejected: by its length in bytes, by its length
// in UTF-16, and by its length with the extended-length prefix that it requires.
static void FlApplicationDataUtSaveFileUtf8PathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL, "SaveFileUtf8PathTooLong_Allocate");
	if (path != NULL)
	{
		uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };

		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = 'C';
		path[pathLength++] = ':';
		while (pathLength != FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? '\\' : 'a';
			pathLength++;
		}

		// One byte more than the UTF-8 form of any path can have.
		FL_UT_CHECK(FlSaveFileUtf8(FL_APPLICATION_DATA_UT_MAX_UTF8_PATH_LENGTH + 1, path, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "SaveFileUtf8PathTooLong_Bytes");

		// One UTF-16 code unit more than the longest path.
		FL_UT_CHECK(FlSaveFileUtf8(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "SaveFileUtf8PathTooLong_Utf16");

		// The longest path, which no longer is one with the prefix that a path of its length needs.
		FL_UT_CHECK(FlSaveFileUtf8(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1, path, sizeof(data), data) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "SaveFileUtf8PathTooLong_Prefixed");
	}
	free(path);
}

// Invalid argument combinations are rejected.
static void FlApplicationDataUtSaveFileUtf8InvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\FlUt\\Content.bin";
	static const char pathWithNullCharacter[] = "C:\\FlUt\0Content.bin";
	size_t pathLength = sizeof(path) - 1;
	uint8_t data[FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE] = { 0 };

	FL_UT_CHECK(FlSaveFileUtf8(pathLength, NULL, sizeof(data), data) == E_INVALIDARG, "SaveFileUtf8Invalid_NullPath");
	FL_UT_CHECK(FlSaveFileUtf8(0, path, sizeof(data), data) == E_INVALIDARG, "SaveFileUtf8Invalid_EmptyPath");
	FL_UT_CHECK(FlSaveFileUtf8(pathLength, path, sizeof(data), NULL) == E_INVALIDARG, "SaveFileUtf8Invalid_NullData");

	// A null character inside the path, and the terminating null character counted into the length.
	FL_UT_CHECK(FlSaveFileUtf8(sizeof(pathWithNullCharacter) - 1, pathWithNullCharacter, sizeof(data), data) == E_INVALIDARG, "SaveFileUtf8Invalid_NullCharacter");
	FL_UT_CHECK(FlSaveFileUtf8(pathLength + 1, path, sizeof(data), data) == E_INVALIDARG, "SaveFileUtf8Invalid_CountedTerminator");

	FL_UT_CHECK(FlSaveFileUtf8(0, NULL, 0, NULL) == E_INVALIDARG, "SaveFileUtf8Invalid_AllNull");
	FL_UT_CHECK(FlSaveFileUtf8(0, NULL, sizeof(data), NULL) == E_INVALIDARG, "SaveFileUtf8Invalid_AllNullWithSize");
}

// ============================================================================
// FlCreateDirectoryUtf16
// ============================================================================

// Length of the path, without the extended-length prefix, of the directory of the test of the
// path length limit of CreateDirectoryW. CreateDirectoryW fails with ERROR_FILENAME_EXCED_RANGE
// for a path without the prefix of MAX_PATH - 12 (248) characters or more, which this length is,
// while it is still shorter than MAX_PATH.
#define FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_PATH_LENGTH 250

// Lengths, without the extended-length prefix, of the paths of the two directories of the nested
// test of that limit: the first is below MAX_PATH - 12 characters and the second is not.
#define FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_PARENT_PATH_LENGTH 240
#define FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_CHILD_PATH_LENGTH 255

// Calls FlCreateDirectoryUtf16 for the pathLength WCHARs at path. The WCHAR at path[pathLength],
// which must be writable, is replaced with a letter for the call and restored after it, so the
// function creates a directory of another name if it reads the path past its length.
static HRESULT FlApplicationDataUtCreateDirectory(size_t pathLength, WCHAR* path)
{
	WCHAR endCharacter = path[pathLength];
	path[pathLength] = L'x';
	HRESULT result = FlCreateDirectoryUtf16(pathLength, path);
	path[pathLength] = endCharacter;
	return result;
}

// Returns 1 when the first pathLength WCHARs of path, a writable path that the system accepts as it
// is, name a directory.
static int FlApplicationDataUtIsDirectory(WCHAR* path, size_t pathLength)
{
	WCHAR endCharacter = path[pathLength];
	path[pathLength] = L'\0';
	DWORD attributes = GetFileAttributesW(path);
	path[pathLength] = endCharacter;
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// Returns 1 when the directory whose path is the first pathLength WCHARs of path, a path that the
// system accepts as it is, has exactly expectedEntryCount entries.
static int FlApplicationDataUtHasEntryCount(const WCHAR* path, size_t pathLength, size_t expectedEntryCount)
{
	return FlApplicationDataUtCountDirectoryEntries(path, pathLength, 0) == expectedEntryCount;
}

// Removes the directory whose path is the first pathLength WCHARs of path, a writable path that the
// system accepts as it is, and each of its parent directories whose path is longer than baseLength
// WCHARs, from the deepest up. Returns 1 if every directory was removed.
static int FlApplicationDataUtRemoveDirectoryChain(WCHAR* path, size_t baseLength, size_t pathLength)
{
	int isRemoved = 1;
	size_t length = pathLength;
	while (length > baseLength)
	{
		WCHAR endCharacter = path[length];
		path[length] = L'\0';
		if (!RemoveDirectoryW(path))
		{
			isRemoved = 0;
		}
		path[length] = endCharacter;

		while (length > baseLength && path[length - 1] != L'\\')
		{
			length--;
		}
		if (length > baseLength)
		{
			length--;
		}
	}
	return isRemoved;
}

// Appends a path separator and a name of nameLength letters to the length WCHARs at path, a path
// buffer, and returns the new length. Returns 0 if the result does not fit.
static size_t FlApplicationDataUtAppendLetterName(WCHAR* path, size_t length, size_t nameLength, WCHAR letter)
{
	if (nameLength == 0 || length + 1 + nameLength >= FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
	{
		return 0;
	}
	path[length++] = L'\\';
	for (size_t i = 0; i < nameLength; i++)
	{
		path[length++] = letter;
	}
	path[length] = L'\0';
	return length;
}

// One missing directory is created through its path without the extended-length prefix, and its
// parent directory holds nothing else, so no directory with a random name is left.
static void FlApplicationDataUtCreateDirectorySingle(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "CreateDirectorySingle_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateSingle", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectorySingle_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"New");
		FL_UT_CHECK(pathLength != 0, "CreateDirectorySingle_Path");
		if (pathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "CreateDirectorySingle");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength), "CreateDirectorySingle_IsDirectory");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectorySingle_ParentOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, pathLength, 0), "CreateDirectorySingle_Empty");
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectorySingle_Remove");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectorySingle_Clean");
	}
	free(path);
}

// Several missing directories are created, every one of them holds only the next one, and the
// directories that existed before are used as they are.
static void FlApplicationDataUtCreateDirectoryNested(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "CreateDirectoryNested_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateNested", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryNested_Directory");
	if (directoryLength != 0)
	{
		size_t firstLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"First");
		size_t secondLength = (firstLength != 0) ? FlApplicationDataUtAppendPathComponent(path, firstLength, L"Second") : 0;
		size_t pathLength = (secondLength != 0) ? FlApplicationDataUtAppendPathComponent(path, secondLength, L"Third") : 0;
		FL_UT_CHECK(pathLength != 0, "CreateDirectoryNested_Path");
		if (pathLength != 0)
		{
			// All three directories are missing.
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "CreateDirectoryNested_AllMissing");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength), "CreateDirectoryNested_AllMissingIsDirectory");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryNested_AllMissingTopOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, firstLength, 1), "CreateDirectoryNested_AllMissingFirstOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, secondLength, 1), "CreateDirectoryNested_AllMissingSecondOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, pathLength, 0), "CreateDirectoryNested_AllMissingThirdEmpty");

			// Only the last two directories are missing.
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, firstLength, pathLength), "CreateDirectoryNested_RemoveTwo");
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "CreateDirectoryNested_TwoMissing");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength), "CreateDirectoryNested_TwoMissingIsDirectory");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryNested_TwoMissingTopOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, firstLength, 1), "CreateDirectoryNested_TwoMissingFirstOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, secondLength, 1), "CreateDirectoryNested_TwoMissingSecondOneEntry");

			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryNested_Remove");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryNested_Clean");
	}
	free(path);
}

// A directory that exists is reported, whether this function or another one created it, and
// nothing is created.
static void FlApplicationDataUtCreateDirectoryAlreadyExists(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "CreateDirectoryAlreadyExists_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateExists", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryAlreadyExists_Directory");
	if (directoryLength != 0)
	{
		// The test directory itself, through its path without and with the prefix.
		FL_UT_CHECK(FlApplicationDataUtCreateDirectory(directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryAlreadyExists_Plain");
		FL_UT_CHECK(FlApplicationDataUtCreateDirectory(directoryLength, path) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryAlreadyExists_Prefixed");
		FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 0), "CreateDirectoryAlreadyExists_Empty");

		// A directory that the function created, created again.
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"New");
		FL_UT_CHECK(pathLength != 0, "CreateDirectoryAlreadyExists_Path");
		if (pathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "CreateDirectoryAlreadyExists_First");
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryAlreadyExists_Second");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryAlreadyExists_SecondOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, pathLength, 0), "CreateDirectoryAlreadyExists_SecondEmpty");
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryAlreadyExists_Remove");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryAlreadyExists_Clean");
	}
	free(path);
}

// The root directory of a volume always exists, and a directory is not created on a volume that
// does not exist.
static void FlApplicationDataUtCreateDirectoryVolumeRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "CreateDirectoryVolumeRoot_Allocate");
	if (path != NULL)
	{
		// The root directory of the volume of the directory for temporary files.
		DWORD temporaryPathLength = GetTempPathW(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path);
		int isDrivePath = temporaryPathLength > 3 && temporaryPathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH && path[1] == L':' && path[2] == L'\\';
		FL_UT_CHECK(isDrivePath, "CreateDirectoryVolumeRoot_TemporaryPath");
		if (isDrivePath)
		{
			WCHAR rootPath[] = L"C:\\";
			WCHAR prefixedRootPath[] = L"\\\\?\\C:\\";
			WCHAR forwardRootPath[] = L"C:/";
			rootPath[0] = path[0];
			prefixedRootPath[FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH] = path[0];
			forwardRootPath[0] = path[0];
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(wcslen(rootPath), rootPath) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryVolumeRoot_Root");
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(wcslen(prefixedRootPath), prefixedRootPath) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryVolumeRoot_PrefixedRoot");
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(wcslen(forwardRootPath), forwardRootPath) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryVolumeRoot_ForwardSlashRoot");
		}

		// A drive letter that names no volume, if there is one.
		DWORD drives = GetLogicalDrives();
		WCHAR unusedDriveLetter = 0;
		for (WCHAR letter = L'Z'; letter >= L'D' && unusedDriveLetter == 0; letter--)
		{
			if ((drives & ((DWORD)1 << (letter - L'A'))) == 0)
			{
				unusedDriveLetter = letter;
			}
		}
		if (unusedDriveLetter != 0)
		{
			WCHAR missingVolumePath[] = L"Z:\\FlApplicationDataUt\\New";
			missingVolumePath[0] = unusedDriveLetter;
			HRESULT result = FlApplicationDataUtCreateDirectory(wcslen(missingVolumePath), missingVolumePath);
			FL_UT_CHECK(FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryVolumeRoot_MissingVolume");
		}
	}
	free(path);
}

// A file is not a directory: a file at the path and a file in place of a parent directory are
// reported, the file is unchanged and nothing is created.
static void FlApplicationDataUtCreateDirectoryFileInTheWay(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "CreateDirectoryFileInTheWay_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateFileInTheWay", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryFileInTheWay_Directory");
	if (directoryLength != 0)
	{
		size_t fileLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"File.bin");
		int isCreated = fileLength != 0 && FlApplicationDataUtWriteContentFile(path, FL_APPLICATION_DATA_UT_FILE_SIZE);
		FL_UT_CHECK(isCreated, "CreateDirectoryFileInTheWay_Create");
		if (isCreated)
		{
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(fileLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == HRESULT_FROM_WIN32(ERROR_FILE_EXISTS), "CreateDirectoryFileInTheWay_FileAtPath");

			size_t subdirectoryLength = FlApplicationDataUtAppendPathComponent(path, fileLength, L"Sub");
			size_t pathLength = (subdirectoryLength != 0) ? FlApplicationDataUtAppendPathComponent(path, subdirectoryLength, L"Deeper") : 0;
			FL_UT_CHECK(pathLength != 0, "CreateDirectoryFileInTheWay_Path");
			if (pathLength != 0)
			{
				FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == HRESULT_FROM_WIN32(ERROR_DIRECTORY), "CreateDirectoryFileInTheWay_FileInPath");
			}
			path[fileLength] = L'\0';
			FL_UT_CHECK(FlApplicationDataUtIsFileShiftedContent(path, FL_APPLICATION_DATA_UT_FILE_SIZE, 0), "CreateDirectoryFileInTheWay_Unchanged");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 1, "CreateDirectoryFileInTheWay_OneEntry");
	}
	free(path);
}

// Forward slashes, "." and ".." components, the extended-length prefix and a path separator at the
// end of the path are accepted, and all of them create the same directory.
static void FlApplicationDataUtCreateDirectoryPathForms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* createPath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL && createPath != NULL, "CreateDirectoryPathForms_Allocate");
	size_t directoryLength = (path != NULL && createPath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreatePathForms", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryPathForms_Directory");
	if (directoryLength != 0)
	{
		static const WCHAR name[] = L"Forms";
		static const WCHAR detour[] = L".\\Missing\\..\\.";
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, name);
		FL_UT_CHECK(pathLength != 0, "CreateDirectoryPathForms_Path");
		if (pathLength != 0)
		{
			size_t plainPathLength = pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			const WCHAR* plainPath = path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			size_t plainDirectoryLength = directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;

			// Every path separator as a forward slash.
			for (size_t i = 0; i <= plainPathLength; i++)
			{
				createPath[i] = (plainPath[i] == L'\\') ? L'/' : plainPath[i];
			}
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(plainPathLength, createPath) == S_OK, "CreateDirectoryPathForms_ForwardSlashes");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength) && FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryPathForms_ForwardSlashesCreated");
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryPathForms_ForwardSlashesRemove");

			// "." and ".." components between the test directory and the name. The directory that
			// ".." leaves does not exist and is not created.
			memcpy(createPath, plainPath, plainDirectoryLength * sizeof(WCHAR));
			createPath[plainDirectoryLength] = L'\0';
			size_t createPathLength = FlApplicationDataUtAppendPathComponent(createPath, plainDirectoryLength, detour);
			createPathLength = (createPathLength != 0) ? FlApplicationDataUtAppendPathComponent(createPath, createPathLength, name) : 0;
			FL_UT_CHECK(createPathLength != 0, "CreateDirectoryPathForms_DotComponentsPath");
			if (createPathLength != 0)
			{
				FL_UT_CHECK(FlApplicationDataUtCreateDirectory(createPathLength, createPath) == S_OK, "CreateDirectoryPathForms_DotComponents");
				FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength) && FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryPathForms_DotComponentsCreated");
				FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryPathForms_DotComponentsRemove");
			}

			// The extended-length prefix on a short path.
			memcpy(createPath, path, (pathLength + 1) * sizeof(WCHAR));
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength, createPath) == S_OK, "CreateDirectoryPathForms_ExtendedPrefix");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength) && FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryPathForms_ExtendedPrefixCreated");
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryPathForms_ExtendedPrefixRemove");

			// A path separator at the end of the path.
			memcpy(createPath, plainPath, plainPathLength * sizeof(WCHAR));
			createPath[plainPathLength] = L'\\';
			createPath[plainPathLength + 1] = L'\0';
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(plainPathLength + 1, createPath) == S_OK, "CreateDirectoryPathForms_SeparatorAtEnd");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength) && FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryPathForms_SeparatorAtEndCreated");
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryPathForms_SeparatorAtEndRemove");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryPathForms_Clean");
	}
	free(path);
	free(createPath);
}

// Directories whose paths are longer than MAX_PATH - 1 characters are created through a path
// without the extended-length prefix.
static void FlApplicationDataUtCreateDirectoryLongPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "CreateDirectoryLongPath_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateLongPath", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryLongPath_Directory");
	if (directoryLength != 0)
	{
		size_t firstLength = FlApplicationDataUtAppendLetterName(path, directoryLength, FL_APPLICATION_DATA_UT_LONG_DIRECTORY_NAME_LENGTH, L'a');
		size_t secondLength = (firstLength != 0) ? FlApplicationDataUtAppendLetterName(path, firstLength, FL_APPLICATION_DATA_UT_LONG_DIRECTORY_NAME_LENGTH, L'b') : 0;
		size_t pathLength = (secondLength != 0) ? FlApplicationDataUtAppendPathComponent(path, secondLength, L"Deepest") : 0;
		FL_UT_CHECK(pathLength != 0 && pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH > MAX_PATH, "CreateDirectoryLongPath_Path");
		if (pathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "CreateDirectoryLongPath");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength), "CreateDirectoryLongPath_IsDirectory");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryLongPath_TopOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, firstLength, 1), "CreateDirectoryLongPath_FirstOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, secondLength, 1), "CreateDirectoryLongPath_SecondOneEntry");
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryLongPath_Remove");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryLongPath_Clean");
	}
	free(path);
}

// Directories whose paths are too long for CreateDirectoryW without the extended-length prefix,
// MAX_PATH - 12 characters or more, but not longer than MAX_PATH - 1 characters, are created
// through a path without the prefix.
static void FlApplicationDataUtCreateDirectoryCreateLimit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "CreateDirectoryCreateLimit_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateLimit", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryCreateLimit_Directory");
	if (directoryLength != 0)
	{
		size_t plainDirectoryLength = directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
		int isPossible = plainDirectoryLength + 1 < FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_PARENT_PATH_LENGTH;
		FL_UT_CHECK(isPossible, "CreateDirectoryCreateLimit_Possible");
		if (isPossible)
		{
			// One directory.
			size_t pathLength = FlApplicationDataUtAppendLetterName(path, directoryLength, FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_PATH_LENGTH - plainDirectoryLength - 1, L'a');
			FL_UT_CHECK(pathLength != 0 && pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH == FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_PATH_LENGTH, "CreateDirectoryCreateLimit_SinglePath");
			if (pathLength != 0)
			{
				FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "CreateDirectoryCreateLimit_Single");
				FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength), "CreateDirectoryCreateLimit_SingleIsDirectory");
				FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryCreateLimit_SingleOneEntry");
				FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryCreateLimit_SingleRemove");
			}

			// Two directories, of which only the second one is over the limit.
			size_t parentLength = FlApplicationDataUtAppendLetterName(path, directoryLength, FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_PARENT_PATH_LENGTH - plainDirectoryLength - 1, L'b');
			pathLength = (parentLength != 0) ? FlApplicationDataUtAppendLetterName(path, parentLength, FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_CHILD_PATH_LENGTH - FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_PARENT_PATH_LENGTH - 1, L'c') : 0;
			FL_UT_CHECK(pathLength != 0 && pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH == FL_APPLICATION_DATA_UT_CREATE_DIRECTORY_LIMIT_CHILD_PATH_LENGTH, "CreateDirectoryCreateLimit_NestedPath");
			if (pathLength != 0)
			{
				FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "CreateDirectoryCreateLimit_Nested");
				FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength), "CreateDirectoryCreateLimit_NestedIsDirectory");
				FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryCreateLimit_NestedTopOneEntry");
				FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, parentLength, 1), "CreateDirectoryCreateLimit_NestedParentOneEntry");
				FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryCreateLimit_NestedRemove");
			}
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryCreateLimit_Clean");
	}
	free(path);
}

// Checks that creating the directory name in the test directory, whose path with the
// extended-length prefix is the first directoryLength WCHARs of path, and creating it inside a
// valid missing directory, are both rejected as invalid names, and that nothing is created.
static void FlApplicationDataUtCheckInvalidDirectoryName(_Inout_ size_t* testCount, _Inout_ size_t* failCount, WCHAR* path, size_t directoryLength, const WCHAR* name, const char* testName)
{
	size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, name);
	FL_UT_CHECK(pathLength != 0, testName);
	if (pathLength != 0)
	{
		FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), testName);
	}

	size_t validLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Valid");
	pathLength = (validLength != 0) ? FlApplicationDataUtAppendPathComponent(path, validLength, name) : 0;
	FL_UT_CHECK(pathLength != 0, testName);
	if (pathLength != 0)
	{
		FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), testName);
	}

	path[directoryLength] = L'\0';
	FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 0), testName);
}

// Names that can not be used as the names of directories, or that Windows would change, are
// rejected before anything is created, also when they follow a valid name.
static void FlApplicationDataUtCreateDirectoryInvalidNames(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* longName = (WCHAR*)malloc((FL_APPLICATION_DATA_UT_MAX_DIRECTORY_NAME_LENGTH + 2) * sizeof(WCHAR));
	FL_UT_CHECK(path != NULL && longName != NULL, "CreateDirectoryInvalidNames_Allocate");
	size_t directoryLength = (path != NULL && longName != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateInvalid", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryInvalidNames_Directory");
	if (directoryLength != 0)
	{
		static const WCHAR controlCharacterName[] = { L'C', L't', L'r', L'l', 0x0001, L'\0' };
		for (size_t i = 0; i <= FL_APPLICATION_DATA_UT_MAX_DIRECTORY_NAME_LENGTH; i++)
		{
			longName[i] = L'a';
		}
		longName[FL_APPLICATION_DATA_UT_MAX_DIRECTORY_NAME_LENGTH + 1] = L'\0';

		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, L"Period.", "CreateDirectoryInvalidNames_Period");
		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, L"Space ", "CreateDirectoryInvalidNames_Space");
		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, L"Co:lon", "CreateDirectoryInvalidNames_Colon");
		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, L"Star*", "CreateDirectoryInvalidNames_Star");
		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, L"Question?", "CreateDirectoryInvalidNames_Question");
		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, L"CON", "CreateDirectoryInvalidNames_Device");
		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, L"nul.txt", "CreateDirectoryInvalidNames_DeviceWithExtension");
		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, L"COM1", "CreateDirectoryInvalidNames_NumberedDevice");
		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, controlCharacterName, "CreateDirectoryInvalidNames_ControlCharacter");
		FlApplicationDataUtCheckInvalidDirectoryName(testCount, failCount, path, directoryLength, longName, "CreateDirectoryInvalidNames_TooLong");

		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryInvalidNames_Clean");
	}
	free(path);
	free(longName);
}

// A path with a volume root that can not be normalized, because its ".." components lead above the
// root directory of the volume, or that is in the device namespace, is rejected. Relative paths
// are tested by FlApplicationDataUtCreateDirectoryRelative.
static void FlApplicationDataUtCreateDirectoryNotFullyQualified(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR escapingPath[] = L"C:\\..\\FlApplicationDataUtCreate";
	WCHAR devicePath[] = L"\\\\.\\C:\\FlApplicationDataUtCreate";

	FL_UT_CHECK(FlApplicationDataUtCreateDirectory(wcslen(escapingPath), escapingPath) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "CreateDirectoryNotFullyQualified_Escaping");
	FL_UT_CHECK(FlApplicationDataUtCreateDirectory(wcslen(devicePath), devicePath) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "CreateDirectoryNotFullyQualified_DeviceNamespace");
}

// A path that is longer than any path can be is rejected: as it is given, with the extended-length
// prefix that is always added, and when only the path with the random name is too long. Nothing is
// created.
static void FlApplicationDataUtCreateDirectoryPathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "CreateDirectoryPathTooLong_Allocate");
	if (path != NULL)
	{
		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = L'C';
		path[pathLength++] = L':';
		while (pathLength != FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? L'\\' : L'a';
			pathLength++;
		}

		// One character more than the longest path.
		FL_UT_CHECK(FlCreateDirectoryUtf16(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "CreateDirectoryPathTooLong_Given");

		// The longest path, which no longer is one with the prefix that is added to it.
		FL_UT_CHECK(FlCreateDirectoryUtf16(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "CreateDirectoryPathTooLong_Prefixed");
	}

	// The longest path with the prefix in the test directory, whose first missing directory has a
	// name of one character, so that the path with the random name is too long.
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateTooLong", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryPathTooLong_Directory");
	if (directoryLength != 0)
	{
		size_t longestPathLength = FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1;
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"y");
		FL_UT_CHECK(pathLength != 0 && pathLength < longestPathLength, "CreateDirectoryPathTooLong_RandomNamePath");
		if (pathLength != 0 && pathLength < longestPathLength)
		{
			size_t restOffset = pathLength;
			while (pathLength != longestPathLength)
			{
				path[pathLength] = ((pathLength - restOffset) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? L'\\' : L'a';
				pathLength++;
			}
			path[longestPathLength - 1] = L'a';
			path[longestPathLength] = L'\0';
			FL_UT_CHECK(FlApplicationDataUtCreateDirectory(longestPathLength, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "CreateDirectoryPathTooLong_RandomName");
		}
		path[directoryLength] = L'\0';
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryPathTooLong_Clean");
	}
	free(path);
}

// Invalid arguments are rejected.
static void FlApplicationDataUtCreateDirectoryInvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\FlUt\\Directory";
	static const WCHAR pathWithNullCharacter[] = L"C:\\FlUt\0Directory";
	size_t pathLength = (sizeof(path) / sizeof(path[0])) - 1;

	FL_UT_CHECK(FlCreateDirectoryUtf16(pathLength, NULL) == E_INVALIDARG, "CreateDirectoryInvalid_NullPath");
	FL_UT_CHECK(FlCreateDirectoryUtf16(0, path) == E_INVALIDARG, "CreateDirectoryInvalid_EmptyPath");
	FL_UT_CHECK(FlCreateDirectoryUtf16(0, NULL) == E_INVALIDARG, "CreateDirectoryInvalid_AllNull");

	// A null character inside the path, and the terminating null character counted into the length.
	FL_UT_CHECK(FlCreateDirectoryUtf16((sizeof(pathWithNullCharacter) / sizeof(pathWithNullCharacter[0])) - 1, pathWithNullCharacter) == E_INVALIDARG, "CreateDirectoryInvalid_NullCharacter");
	FL_UT_CHECK(FlCreateDirectoryUtf16(pathLength + 1, path) == E_INVALIDARG, "CreateDirectoryInvalid_CountedTerminator");
}

// ============================================================================
// FlCreateDirectoryUtf8
// ============================================================================

// Calls FlCreateDirectoryUtf8 for the pathLength bytes at path. The byte at path[pathLength], which
// must be writable, is replaced with a letter for the call and restored after it, so the function
// creates a directory of another name if it reads the path past its length.
static HRESULT FlApplicationDataUtCreateDirectoryUtf8(size_t pathLength, char* path)
{
	char endCharacter = path[pathLength];
	path[pathLength] = 'x';
	HRESULT result = FlCreateDirectoryUtf8(pathLength, path);
	path[pathLength] = endCharacter;
	return result;
}

// Two missing directories whose names hold characters that take two, three and four bytes in UTF-8
// are created through their UTF-8 path, and creating them again reports that they exist.
static void FlApplicationDataUtCreateDirectoryUtf8Content(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "CreateDirectoryUtf8Content_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateUtf8Content", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryUtf8Content_Directory");
	if (directoryLength != 0)
	{
		size_t firstLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME);
		size_t utf8PathLength = (firstLength != 0) ? FlApplicationDataUtBuildSavePathUtf8(path, firstLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "CreateDirectoryUtf8Content_Path");
		if (utf8PathLength != 0)
		{
			size_t pathLength = wcslen(path);
			FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(utf8PathLength, utf8Path) == S_OK, "CreateDirectoryUtf8Content");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength), "CreateDirectoryUtf8Content_IsDirectory");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryUtf8Content_TopOneEntry");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, firstLength, 1), "CreateDirectoryUtf8Content_FirstOneEntry");
			FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(utf8PathLength, utf8Path) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryUtf8Content_AlreadyExists");
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryUtf8Content_Remove");
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryUtf8Content_Clean");
	}
	free(path);
	free(utf8Path);
}

// A directory whose name holds the replacement character U+FFFD is created through its valid UTF-8
// path, but not through a path that has an invalid byte in place of that character, although the
// conversion to UTF-16 turns that path into the path of the same directory.
static void FlApplicationDataUtCreateDirectoryUtf8ReplacementCharacter(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "CreateDirectoryUtf8ReplacementCharacter_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateUtf8Replacement", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryUtf8ReplacementCharacter_Directory");
	if (directoryLength != 0)
	{
		size_t utf8PathLength = FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME, utf8Path);
		FL_UT_CHECK(utf8PathLength != 0, "CreateDirectoryUtf8ReplacementCharacter_Path");
		if (utf8PathLength != 0)
		{
			size_t pathLength = wcslen(path);
			FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(utf8PathLength, utf8Path) == S_OK, "CreateDirectoryUtf8ReplacementCharacter_Valid");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength) && FlApplicationDataUtHasEntryCount(path, directoryLength, 1), "CreateDirectoryUtf8ReplacementCharacter_ValidCreated");
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, pathLength), "CreateDirectoryUtf8ReplacementCharacter_ValidRemove");

			// The last U+FFFD of the path is the one in the name.
			size_t characterLength = strlen(FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8);
			size_t characterOffset = utf8PathLength;
			for (size_t i = 0; i + characterLength <= utf8PathLength; i++)
			{
				if (memcmp(utf8Path + i, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8, characterLength) == 0)
				{
					characterOffset = i;
				}
			}
			FL_UT_CHECK(characterOffset != utf8PathLength, "CreateDirectoryUtf8ReplacementCharacter_Find");
			if (characterOffset != utf8PathLength)
			{
				// The character is replaced with one invalid byte, and the rest of the path with its
				// terminating null character is moved after that byte.
				size_t invalidPathLength = utf8PathLength - characterLength + 1;
				utf8Path[characterOffset] = FL_APPLICATION_DATA_UT_INVALID_UTF8_BYTE;
				memmove(utf8Path + characterOffset + 1, utf8Path + characterOffset + characterLength, utf8PathLength - characterOffset - characterLength + 1);
				FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(invalidPathLength, utf8Path) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "CreateDirectoryUtf8ReplacementCharacter_InvalidByte");
				FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 0), "CreateDirectoryUtf8ReplacementCharacter_InvalidByteNothingCreated");
			}
		}
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryUtf8ReplacementCharacter_Clean");
	}
	free(path);
	free(utf8Path);
}

// Paths that are not valid UTF-8 are rejected: an overlong encoding of "/", an encoded surrogate, a
// continuation byte without a lead byte, a sequence that the end of the path cuts short, a code
// point above U+10FFFF and a byte that never occurs in UTF-8.
static void FlApplicationDataUtCreateDirectoryUtf8InvalidEncoding(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char overlongPath[] = "C:\\FlUt\xC0\xAF" "Directory";
	char surrogatePath[] = "C:\\FlUt\\\xED\xA0\xBD";
	char continuationPath[] = "C:\\FlUt\\\x80";
	char truncatedPath[] = "C:\\FlUt\\Directory\xE2\x82";
	char outOfRangePath[] = "C:\\FlUt\\\xF4\x90\x80\x80";
	char invalidBytePath[] = "C:\\FlUt\\\xFF";

	FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(strlen(overlongPath), overlongPath) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "CreateDirectoryUtf8InvalidEncoding_Overlong");
	FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(strlen(surrogatePath), surrogatePath) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "CreateDirectoryUtf8InvalidEncoding_Surrogate");
	FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(strlen(continuationPath), continuationPath) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "CreateDirectoryUtf8InvalidEncoding_Continuation");
	FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(strlen(truncatedPath), truncatedPath) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "CreateDirectoryUtf8InvalidEncoding_Truncated");
	FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(strlen(outOfRangePath), outOfRangePath) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "CreateDirectoryUtf8InvalidEncoding_OutOfRange");
	FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(strlen(invalidBytePath), invalidBytePath) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "CreateDirectoryUtf8InvalidEncoding_InvalidByte");
}

// A result of FlCreateDirectoryUtf16 other than S_OK is reported as it is: a path that can not be
// normalized, a directory that exists and a name that can not be used. Nothing is created.
static void FlApplicationDataUtCreateDirectoryUtf8Utf16Failure(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char escapingPath[] = "C:\\..\\FlApplicationDataUtCreate";
	FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(strlen(escapingPath), escapingPath) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "CreateDirectoryUtf8Utf16Failure_Escaping");

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "CreateDirectoryUtf8Utf16Failure_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"CreateUtf8Failure", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "CreateDirectoryUtf8Utf16Failure_Directory");
	if (directoryLength != 0)
	{
		// The test directory itself exists.
		size_t utf8PathLength = FlApplicationDataUtConvertPathToUtf8(directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, utf8Path);
		FL_UT_CHECK(utf8PathLength != 0, "CreateDirectoryUtf8Utf16Failure_ExistingPath");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(utf8PathLength, utf8Path) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryUtf8Utf16Failure_AlreadyExists");
		}

		// A name that ends with a period.
		utf8PathLength = FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, L"Period.", utf8Path);
		FL_UT_CHECK(utf8PathLength != 0, "CreateDirectoryUtf8Utf16Failure_InvalidNamePath");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(utf8PathLength, utf8Path) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "CreateDirectoryUtf8Utf16Failure_InvalidName");
		}

		path[directoryLength] = L'\0';
		FlApplicationDataUtRemoveSaveDirectory(testCount, failCount, path, directoryLength, 0, "CreateDirectoryUtf8Utf16Failure_Clean");
	}
	free(path);
	free(utf8Path);
}

// A path that is longer than any path can be is rejected: by its length in bytes, by its length in
// UTF-16, and by its length with the extended-length prefix that is always added to it.
static void FlApplicationDataUtCreateDirectoryUtf8PathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL, "CreateDirectoryUtf8PathTooLong_Allocate");
	if (path != NULL)
	{
		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = 'C';
		path[pathLength++] = ':';
		while (pathLength != FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? '\\' : 'a';
			pathLength++;
		}

		// One byte more than the UTF-8 form of any path can have.
		FL_UT_CHECK(FlCreateDirectoryUtf8(FL_APPLICATION_DATA_UT_MAX_UTF8_PATH_LENGTH + 1, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "CreateDirectoryUtf8PathTooLong_Bytes");

		// One UTF-16 code unit more than the longest path.
		FL_UT_CHECK(FlCreateDirectoryUtf8(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "CreateDirectoryUtf8PathTooLong_Utf16");

		// The longest path, which no longer is one with the prefix that is added to it.
		FL_UT_CHECK(FlCreateDirectoryUtf8(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "CreateDirectoryUtf8PathTooLong_Prefixed");
	}
	free(path);
}

// Invalid arguments are rejected.
static void FlApplicationDataUtCreateDirectoryUtf8InvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\FlUt\\Directory";
	static const char pathWithNullCharacter[] = "C:\\FlUt\0Directory";
	size_t pathLength = sizeof(path) - 1;

	FL_UT_CHECK(FlCreateDirectoryUtf8(pathLength, NULL) == E_INVALIDARG, "CreateDirectoryUtf8Invalid_NullPath");
	FL_UT_CHECK(FlCreateDirectoryUtf8(0, path) == E_INVALIDARG, "CreateDirectoryUtf8Invalid_EmptyPath");
	FL_UT_CHECK(FlCreateDirectoryUtf8(0, NULL) == E_INVALIDARG, "CreateDirectoryUtf8Invalid_AllNull");

	// A null character inside the path, and the terminating null character counted into the length.
	FL_UT_CHECK(FlCreateDirectoryUtf8(sizeof(pathWithNullCharacter) - 1, pathWithNullCharacter) == E_INVALIDARG, "CreateDirectoryUtf8Invalid_NullCharacter");
	FL_UT_CHECK(FlCreateDirectoryUtf8(pathLength + 1, path) == E_INVALIDARG, "CreateDirectoryUtf8Invalid_CountedTerminator");
}

// ============================================================================
// FlDeleteDirectoryUtf16
// ============================================================================

// Numbers of files in the directory and in the subdirectory of the test with many entries, and the
// length of their names. Listing them takes many directory queries, and the arrays of the list of
// the library grow several times.
#define FL_APPLICATION_DATA_UT_DELETE_MANY_FILE_COUNT 2000
#define FL_APPLICATION_DATA_UT_DELETE_MANY_SUBDIRECTORY_FILE_COUNT 1000
#define FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH 100

// Number of decimal digits that number the names of the test with many entries, and the base of
// the digits.
#define FL_APPLICATION_DATA_UT_DELETE_MANY_DIGIT_COUNT 4
#define FL_APPLICATION_DATA_UT_DECIMAL_BASE 10

// Number of nested directories of the deep test.
#define FL_APPLICATION_DATA_UT_DELETE_DEEP_LEVEL_COUNT 100

// Length of the longest possible path, without the terminating null character.
#define FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH (FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1)

// Number of entries of the small tree: a file and a subdirectory, which holds one file.
#define FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRY_COUNT 2
#define FL_APPLICATION_DATA_UT_SMALL_TREE_SUBDIRECTORY_ENTRY_COUNT 1

// Number of entries of the directory that the links of the link test point to.
#define FL_APPLICATION_DATA_UT_LINK_TARGET_ENTRY_COUNT 2

// The prefix of the substitute name of a junction, which is an NT path.
static const WCHAR FL_APPLICATION_DATA_UT_NT_PATH_PREFIX[] = L"\\??\\";

// Names of the directories that are deleted when the path with the random name is too long and
// when it is exactly as long as the path with the name, which is the case for a name of
// FL_RANDOM_FILE_NAME_LENGTH (8) characters.
static const WCHAR FL_APPLICATION_DATA_UT_SHORT_DIRECTORY_NAME[] = L"y";
static const WCHAR FL_APPLICATION_DATA_UT_RANDOM_LENGTH_DIRECTORY_NAME[] = L"yyyyyyyy";

// Layout of the reparse data of a junction, which is a mount point reparse point. The Windows SDK
// declares it only in the headers for drivers, so the tests declare it themselves.
typedef struct FlApplicationDataUtMountPointReparseBuffer
{
	DWORD reparseTag;
	WORD reparseDataLength;
	WORD reserved;
	WORD substituteNameOffset;
	WORD substituteNameLength;
	WORD printNameOffset;
	WORD printNameLength;
	WCHAR pathBuffer[1];
} FlApplicationDataUtMountPointReparseBuffer;

// Calls FlDeleteDirectoryUtf16 for the pathLength WCHARs at path. The WCHAR at path[pathLength],
// which must be writable, is replaced with a letter for the call and restored after it, so the
// function deletes a directory of another name if it reads the path past its length.
static HRESULT FlApplicationDataUtDeleteDirectory(size_t pathLength, WCHAR* path)
{
	WCHAR endCharacter = path[pathLength];
	path[pathLength] = L'x';
	HRESULT result = FlDeleteDirectoryUtf16(pathLength, path);
	path[pathLength] = endCharacter;
	return result;
}

// Returns 1 when the first pathLength WCHARs of path, a writable path that the system accepts as it
// is, name something. A link is not followed.
static int FlApplicationDataUtPathExists(WCHAR* path, size_t pathLength)
{
	WCHAR endCharacter = path[pathLength];
	path[pathLength] = L'\0';
	DWORD attributes = GetFileAttributesW(path);
	path[pathLength] = endCharacter;
	return attributes != INVALID_FILE_ATTRIBUTES;
}

// Returns 1 when the length WCHARs at path, which begins with a path separator or the
// extended-length prefix, have a component that begins with the prefix of the directories of the
// tests.
static int FlApplicationDataUtIsInTestDirectory(const WCHAR* path, size_t length)
{
	size_t prefixLength = wcslen(FL_APPLICATION_DATA_UT_UNIQUE_NAME_PREFIX);
	for (size_t i = 1; i + prefixLength <= length; i++)
	{
		if (path[i - 1] == L'\\' && memcmp(path + i, FL_APPLICATION_DATA_UT_UNIQUE_NAME_PREFIX, prefixLength * sizeof(WCHAR)) == 0)
		{
			return 1;
		}
	}
	return 0;
}

/*
	Removes the file or directory whose path, which the system accepts as it is, is the first
	pathLength WCHARs of path, a writable path buffer, together with everything that a directory
	contains, without the library. A link is removed itself and never followed, and a read-only
	entry is removed too. The tests use it to clean up what FlDeleteDirectoryUtf16 did not delete.
	Refuses a path that is not in a directory of the tests. Returns 1 if everything was removed or
	nothing existed. path is unchanged when the function returns.
*/
static int FlApplicationDataUtRemoveTree(WCHAR* path, size_t pathLength)
{
	if (!FlApplicationDataUtIsInTestDirectory(path, pathLength))
	{
		return 0;
	}

	WCHAR endCharacter = path[pathLength];
	path[pathLength] = L'\0';
	int isRemoved = 0;
	DWORD attributes = GetFileAttributesW(path);
	if (attributes == INVALID_FILE_ATTRIBUTES)
	{
		DWORD attributesError = GetLastError();
		isRemoved = attributesError == ERROR_FILE_NOT_FOUND || attributesError == ERROR_PATH_NOT_FOUND;
	}
	else if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
	{
		// A link is removed itself, not what it points to: DeleteFileW removes a link to a file and
		// RemoveDirectoryW a link to a directory.
		isRemoved = ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) ? (RemoveDirectoryW(path) != FALSE) : (DeleteFileW(path) != FALSE);
	}
	else
	{
		if ((attributes & FILE_ATTRIBUTE_READONLY) != 0)
		{
			(void)SetFileAttributesW(path, FILE_ATTRIBUTE_NORMAL);
		}
		if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
		{
			isRemoved = DeleteFileW(path) != FALSE;
		}
		else if (RemoveDirectoryW(path))
		{
			isRemoved = 1;
		}
		else if (pathLength + 2 < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
		{
			path[pathLength] = L'\\';
			path[pathLength + 1] = L'*';
			path[pathLength + 2] = L'\0';
			WIN32_FIND_DATAW findData;
			HANDLE find = FindFirstFileW(path, &findData);
			path[pathLength] = L'\0';
			if (find != INVALID_HANDLE_VALUE)
			{
				BOOL isFound = TRUE;
				while (isFound)
				{
					if (wcscmp(findData.cFileName, L".") != 0 && wcscmp(findData.cFileName, L"..") != 0)
					{
						size_t entryLength = FlApplicationDataUtAppendPathComponent(path, pathLength, findData.cFileName);
						if (entryLength != 0)
						{
							(void)FlApplicationDataUtRemoveTree(path, entryLength);
						}
						path[pathLength] = L'\0';
					}
					isFound = FindNextFileW(find, &findData);
				}
				(void)FindClose(find);
			}
			isRemoved = RemoveDirectoryW(path) != FALSE;
		}
	}
	path[pathLength] = endCharacter;
	return isRemoved;
}

// Checks that the test directory whose path with the extended-length prefix is the first
// directoryLength WCHARs of path holds expectedEntryCount entries, and removes it with everything
// that it holds, also what a failed test left in it.
static void FlApplicationDataUtRemoveDeleteDirectory(_Inout_ size_t* testCount, _Inout_ size_t* failCount, WCHAR* path, size_t directoryLength, size_t expectedEntryCount, const char* testName)
{
	path[directoryLength] = L'\0';
	FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, expectedEntryCount), testName);
	FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), testName);
}

// Creates the file name with size bytes of the test content in the directory whose path with the
// extended-length prefix is the first directoryLength WCHARs of path, and gives it attributes when
// they are not 0. path is left null-terminated after the directory. Returns 1 on success.
static int FlApplicationDataUtMakeFile(WCHAR* path, size_t directoryLength, const WCHAR* name, size_t size, DWORD attributes)
{
	size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, name);
	int isMade = pathLength != 0 && FlApplicationDataUtWriteContentFile(path, size);
	if (isMade && attributes != 0)
	{
		isMade = SetFileAttributesW(path, attributes) != FALSE;
	}
	path[directoryLength] = L'\0';
	return isMade;
}

// Creates the directory name in the directory whose path with the extended-length prefix is the
// first directoryLength WCHARs of path, and returns the length of its path, which path then holds
// null-terminated. Returns 0 on failure, and path is then null-terminated after the directory.
static size_t FlApplicationDataUtMakeDirectory(WCHAR* path, size_t directoryLength, const WCHAR* name)
{
	size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, name);
	if (pathLength == 0 || !CreateDirectoryW(path, NULL))
	{
		path[directoryLength] = L'\0';
		return 0;
	}
	return pathLength;
}

// Returns 1 when the file name in the directory whose path with the extended-length prefix is the
// first directoryLength WCHARs of path holds exactly size bytes of the test content. path is left
// null-terminated after the directory.
static int FlApplicationDataUtHasTestContent(WCHAR* path, size_t directoryLength, const WCHAR* name, size_t size)
{
	uint8_t* content = FlApplicationDataUtAllocateContent(size);
	size_t pathLength = (content != NULL) ? FlApplicationDataUtAppendPathComponent(path, directoryLength, name) : 0;
	int isEqual = pathLength != 0 && FlApplicationDataUtIsFileContentEqual(path, size, content);
	path[directoryLength] = L'\0';
	free(content);
	return isEqual;
}

// Creates the directory name, which holds the file "File.bin" and the directory "Sub" with the
// file "Inner.bin" in it, in the directory whose path with the extended-length prefix is the first
// directoryLength WCHARs of path. Returns the length of the path of the new directory, which path
// then holds null-terminated, or 0 on failure.
static size_t FlApplicationDataUtMakeSmallTree(WCHAR* path, size_t directoryLength, const WCHAR* name)
{
	size_t treeLength = FlApplicationDataUtMakeDirectory(path, directoryLength, name);
	int isMade = treeLength != 0 && FlApplicationDataUtMakeFile(path, treeLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
	size_t subdirectoryLength = isMade ? FlApplicationDataUtMakeDirectory(path, treeLength, L"Sub") : 0;
	isMade = subdirectoryLength != 0 && FlApplicationDataUtMakeFile(path, subdirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
	if (treeLength != 0)
	{
		path[treeLength] = L'\0';
	}
	return isMade ? treeLength : 0;
}

// Returns 1 when the small tree whose path is the first treeLength WCHARs of path holds exactly what
// FlApplicationDataUtMakeSmallTree created. path is left null-terminated after the tree.
static int FlApplicationDataUtIsSmallTreeIntact(WCHAR* path, size_t treeLength)
{
	int isIntact = FlApplicationDataUtHasEntryCount(path, treeLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRY_COUNT) && FlApplicationDataUtHasTestContent(path, treeLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE);
	size_t subdirectoryLength = FlApplicationDataUtAppendPathComponent(path, treeLength, L"Sub");
	isIntact = isIntact && subdirectoryLength != 0 && FlApplicationDataUtHasEntryCount(path, subdirectoryLength, FL_APPLICATION_DATA_UT_SMALL_TREE_SUBDIRECTORY_ENTRY_COUNT) && FlApplicationDataUtHasTestContent(path, subdirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE);
	path[treeLength] = L'\0';
	return isIntact;
}

/*
	Creates a junction, which is a directory that is a mount point reparse point, at junctionPath,
	pointing to the directory at targetPath. Both are null-terminated drive paths with the
	extended-length prefix. Creating a junction needs no privilege. Returns 1 on success.
*/
static int FlApplicationDataUtCreateJunction(const WCHAR* junctionPath, const WCHAR* targetPath)
{
	size_t targetLength = wcslen(targetPath);
	if (targetLength <= FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH)
	{
		return 0;
	}

	// The substitute name is the NT path of the target, and the print name is its drive path.
	const WCHAR* printName = targetPath + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
	size_t printNameLength = targetLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
	size_t ntPrefixLength = wcslen(FL_APPLICATION_DATA_UT_NT_PATH_PREFIX);
	size_t substituteNameLength = ntPrefixLength + printNameLength;
	size_t namesSize = (substituteNameLength + 1 + printNameLength + 1) * sizeof(WCHAR);
	size_t reparseDataLength = (offsetof(FlApplicationDataUtMountPointReparseBuffer, pathBuffer) - offsetof(FlApplicationDataUtMountPointReparseBuffer, substituteNameOffset)) + namesSize;
	size_t bufferSize = offsetof(FlApplicationDataUtMountPointReparseBuffer, pathBuffer) + namesSize;
	if (bufferSize > MAXIMUM_REPARSE_DATA_BUFFER_SIZE)
	{
		return 0;
	}

	FlApplicationDataUtMountPointReparseBuffer* reparseBuffer = (FlApplicationDataUtMountPointReparseBuffer*)calloc(1, bufferSize);
	if (reparseBuffer == NULL)
	{
		return 0;
	}
	reparseBuffer->reparseTag = IO_REPARSE_TAG_MOUNT_POINT;
	reparseBuffer->reparseDataLength = (WORD)reparseDataLength;
	reparseBuffer->substituteNameOffset = 0;
	reparseBuffer->substituteNameLength = (WORD)(substituteNameLength * sizeof(WCHAR));
	reparseBuffer->printNameOffset = (WORD)((substituteNameLength + 1) * sizeof(WCHAR));
	reparseBuffer->printNameLength = (WORD)(printNameLength * sizeof(WCHAR));
	WCHAR* names = reparseBuffer->pathBuffer;
	memcpy(names, FL_APPLICATION_DATA_UT_NT_PATH_PREFIX, ntPrefixLength * sizeof(WCHAR));
	memcpy(names + ntPrefixLength, printName, printNameLength * sizeof(WCHAR));
	names[substituteNameLength] = L'\0';
	memcpy(names + substituteNameLength + 1, printName, printNameLength * sizeof(WCHAR));
	names[substituteNameLength + 1 + printNameLength] = L'\0';

	int isCreated = 0;
	if (CreateDirectoryW(junctionPath, NULL))
	{
		HANDLE junction = CreateFileW(junctionPath, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
		if (junction != INVALID_HANDLE_VALUE)
		{
			DWORD returnedSize = 0;
			isCreated = DeviceIoControl(junction, FSCTL_SET_REPARSE_POINT, reparseBuffer, (DWORD)bufferSize, NULL, 0, &returnedSize, NULL) != FALSE;
			(void)CloseHandle(junction);
		}
		if (!isCreated)
		{
			(void)RemoveDirectoryW(junctionPath);
		}
	}
	free(reparseBuffer);
	return isCreated;
}

/*
	Creates a chain of nested directories, each of which holds only the next one, in the directory
	whose path with the extended-length prefix is the first rootLength WCHARs of path, as deep as the
	system allows: the system accepts paths somewhat shorter than the longest possible path, by an
	amount that depends on the volume, and rejects longer ones with ERROR_FILENAME_EXCED_RANGE. The
	names have FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH letters, except the last one, which is
	as long as still fits. Writes the length of the path of the deepest directory that was created,
	which path then holds null-terminated, to deepestLength, and returns 1 if the chain ends at the
	limit of the system and 0 if it ended for another reason.
*/
static int FlApplicationDataUtMakeDeepestChain(WCHAR* path, size_t rootLength, size_t* deepestLength)
{
	size_t length = rootLength;
	int isAtLimit = 0;
	int isFailed = 0;
	while (!isAtLimit && !isFailed)
	{
		// A path of the longest possible length is never tried, because CreateDirectoryW reports
		// ERROR_PATH_NOT_FOUND instead of ERROR_FILENAME_EXCED_RANGE for it. A chain that reaches the
		// length one shorter is at the limit too.
		size_t nameLength = FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH;
		if (length + 1 + nameLength > FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH - 1)
		{
			nameLength = (length + 2 <= FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH - 1) ? (FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH - 2 - length) : 0;
		}
		size_t nextLength = (nameLength != 0) ? FlApplicationDataUtAppendLetterName(path, length, nameLength, L'c') : 0;
		if (nameLength == 0)
		{
			isAtLimit = 1;
		}
		else if (nextLength != 0 && CreateDirectoryW(path, NULL))
		{
			length = nextLength;
		}
		else if (nextLength != 0 && GetLastError() == ERROR_FILENAME_EXCED_RANGE)
		{
			// The longest last name that still fits, which can also be none.
			isAtLimit = 1;
			for (size_t shorterLength = nameLength - 1; shorterLength != 0; shorterLength--)
			{
				nextLength = FlApplicationDataUtAppendLetterName(path, length, shorterLength, L'd');
				if (nextLength != 0 && CreateDirectoryW(path, NULL))
				{
					length = nextLength;
					shorterLength = 1;
				}
			}
		}
		else
		{
			isFailed = 1;
		}
	}
	path[length] = L'\0';
	*deepestLength = length;
	return isAtLimit;
}

// An empty directory is deleted through its path without the extended-length prefix, and nothing
// is left in its parent directory, also no directory with a random name.
static void FlApplicationDataUtDeleteDirectoryEmpty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryEmpty_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteEmpty", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryEmpty_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		FL_UT_CHECK(targetLength != 0, "DeleteDirectoryEmpty_Target");
		if (targetLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(targetLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "DeleteDirectoryEmpty");
			FL_UT_CHECK(!FlApplicationDataUtPathExists(path, targetLength), "DeleteDirectoryEmpty_Gone");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryEmpty_Clean");
	}
	free(path);
}

// A tree with files at several depths, empty files, empty directories, a name that is not ASCII,
// and names that only a path with the extended-length prefix names exactly, is deleted completely.
static void FlApplicationDataUtDeleteDirectoryTree(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryTree_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteTree", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryTree_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		int isMade = targetLength != 0 &&
			FlApplicationDataUtMakeFile(path, targetLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"Empty.bin", 0, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"CON", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"Period.", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"Space ", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeDirectory(path, targetLength, L"EmptyDirectory") != 0;
		size_t periodLength = isMade ? FlApplicationDataUtMakeDirectory(path, targetLength, L"Directory.") : 0;
		isMade = periodLength != 0 && FlApplicationDataUtMakeFile(path, periodLength, L"InPeriod.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t firstLength = isMade ? FlApplicationDataUtMakeDirectory(path, targetLength, L"First") : 0;
		isMade = firstLength != 0 && FlApplicationDataUtMakeFile(path, firstLength, L"A.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t secondLength = isMade ? FlApplicationDataUtMakeDirectory(path, firstLength, L"Second") : 0;
		isMade = secondLength != 0 &&
			FlApplicationDataUtMakeFile(path, secondLength, L"B.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, secondLength, L"C.bin", 0, 0) &&
			FlApplicationDataUtMakeDirectory(path, secondLength, L"Third") != 0;
		FL_UT_CHECK(isMade, "DeleteDirectoryTree_Make");
		if (isMade)
		{
			path[targetLength] = L'\0';
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(targetLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "DeleteDirectoryTree");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryTree_Clean");
	}
	free(path);
}

// Writes a name of FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH characters, which ends with number
// as decimal digits, null-terminated to name.
static void FlApplicationDataUtBuildNumberedName(WCHAR* name, size_t number)
{
	for (size_t i = 0; i < FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH; i++)
	{
		name[i] = L'n';
	}
	for (size_t i = 0; i < FL_APPLICATION_DATA_UT_DELETE_MANY_DIGIT_COUNT; i++)
	{
		name[FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH - 1 - i] = (WCHAR)(L'0' + (number % FL_APPLICATION_DATA_UT_DECIMAL_BASE));
		number /= FL_APPLICATION_DATA_UT_DECIMAL_BASE;
	}
	name[FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH] = L'\0';
}

// A directory with so many entries that listing it takes many directory queries, and that the list
// of the library grows several times, is deleted completely.
static void FlApplicationDataUtDeleteDirectoryManyEntries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryManyEntries_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteMany", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryManyEntries_Directory");
	if (directoryLength != 0)
	{
		WCHAR name[FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH + 1];
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		size_t subdirectoryLength = (targetLength != 0) ? FlApplicationDataUtMakeDirectory(path, targetLength, L"Sub") : 0;
		int isMade = subdirectoryLength != 0;
		for (size_t i = 0; isMade && i < FL_APPLICATION_DATA_UT_DELETE_MANY_SUBDIRECTORY_FILE_COUNT; i++)
		{
			FlApplicationDataUtBuildNumberedName(name, i);
			isMade = FlApplicationDataUtMakeFile(path, subdirectoryLength, name, 0, 0);
		}
		for (size_t i = 0; isMade && i < FL_APPLICATION_DATA_UT_DELETE_MANY_FILE_COUNT; i++)
		{
			FlApplicationDataUtBuildNumberedName(name, i);
			isMade = FlApplicationDataUtMakeFile(path, targetLength, name, 0, 0);
		}
		FL_UT_CHECK(isMade, "DeleteDirectoryManyEntries_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, targetLength, FL_APPLICATION_DATA_UT_DELETE_MANY_FILE_COUNT + 1), "DeleteDirectoryManyEntries_Count");
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(targetLength, path) == S_OK, "DeleteDirectoryManyEntries");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryManyEntries_Clean");
	}
	free(path);
}

// A chain of many nested directories, each with a file, whose paths become longer than MAX_PATH -
// 1 characters, is deleted completely.
static void FlApplicationDataUtDeleteDirectoryDeep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryDeep_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteDeep", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryDeep_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		size_t levelLength = targetLength;
		for (size_t level = 0; levelLength != 0 && level < FL_APPLICATION_DATA_UT_DELETE_DEEP_LEVEL_COUNT; level++)
		{
			levelLength = FlApplicationDataUtMakeFile(path, levelLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) ? FlApplicationDataUtMakeDirectory(path, levelLength, L"Level") : 0;
		}
		FL_UT_CHECK(levelLength != 0 && levelLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH > MAX_PATH, "DeleteDirectoryDeep_Make");
		if (levelLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(targetLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "DeleteDirectoryDeep");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryDeep_Clean");
	}
	free(path);
}

// A directory whose own path is longer than MAX_PATH - 1 characters is deleted through its path
// without the extended-length prefix.
static void FlApplicationDataUtDeleteDirectoryLongPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryLongPath_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteLongPath", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryLongPath_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtAppendLetterName(path, directoryLength, FL_APPLICATION_DATA_UT_LONG_DIRECTORY_NAME_LENGTH, L'a');
		int isMade = targetLength != 0 && CreateDirectoryW(path, NULL);
		size_t innerLength = isMade ? FlApplicationDataUtAppendLetterName(path, targetLength, FL_APPLICATION_DATA_UT_LONG_DIRECTORY_NAME_LENGTH, L'b') : 0;
		isMade = innerLength != 0 && CreateDirectoryW(path, NULL) && FlApplicationDataUtMakeFile(path, innerLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		FL_UT_CHECK(isMade && targetLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH > MAX_PATH, "DeleteDirectoryLongPath_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(targetLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) == S_OK, "DeleteDirectoryLongPath");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryLongPath_Clean");
	}
	free(path);
}

/*
	Trees whose deepest directory has a path as long as the system accepts. When the name of the
	deleted directory has one character, the paths with the random name are longer than the system
	accepts, so nothing is deleted. When it has FL_RANDOM_FILE_NAME_LENGTH characters, the paths with
	the random name are exactly as long, and the tree is deleted. The test directory is named by its
	long path, without short 8.3 names.
*/
static void FlApplicationDataUtDeleteDirectoryLongestPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* longPath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL && longPath != NULL, "DeleteDirectoryLongestPath_Allocate");
	size_t directoryLength = (path != NULL && longPath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteLongest", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryLongestPath_Directory");
	if (directoryLength != 0)
	{
		DWORD longPathLength = GetLongPathNameW(path, longPath, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH);
		FL_UT_CHECK(longPathLength != 0 && longPathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, "DeleteDirectoryLongestPath_LongPath");
		if (longPathLength != 0 && longPathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
		{
			memcpy(path, longPath, (longPathLength + 1) * sizeof(WCHAR));
			directoryLength = longPathLength;
		}

		// A name of one character: the paths with the random name are too long for the system.
		size_t deepestLength = 0;
		size_t rootLength = FlApplicationDataUtMakeDirectory(path, directoryLength, FL_APPLICATION_DATA_UT_SHORT_DIRECTORY_NAME);
		int isAtLimit = rootLength != 0 && FlApplicationDataUtMakeDeepestChain(path, rootLength, &deepestLength);
		FL_UT_CHECK(isAtLimit, "DeleteDirectoryLongestPath_ShortNameMake");
		if (isAtLimit)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(rootLength, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "DeleteDirectoryLongestPath_ShortName");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, deepestLength), "DeleteDirectoryLongestPath_ShortNameIntact");
		}
		if (rootLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, (deepestLength != 0) ? deepestLength : rootLength), "DeleteDirectoryLongestPath_ShortNameRemove");
		}

		// A name of FL_RANDOM_FILE_NAME_LENGTH characters: both paths are exactly as long.
		deepestLength = 0;
		rootLength = FlApplicationDataUtMakeDirectory(path, directoryLength, FL_APPLICATION_DATA_UT_RANDOM_LENGTH_DIRECTORY_NAME);
		isAtLimit = rootLength != 0 && FlApplicationDataUtMakeDeepestChain(path, rootLength, &deepestLength);
		FL_UT_CHECK(isAtLimit, "DeleteDirectoryLongestPath_RandomLengthNameMake");
		if (isAtLimit)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(rootLength, path) == S_OK, "DeleteDirectoryLongestPath_RandomLengthName");
		}
		if (rootLength != 0 && FlApplicationDataUtPathExists(path, rootLength))
		{
			(void)FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, (deepestLength != 0) ? deepestLength : rootLength);
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryLongestPath_Clean");
	}
	free(path);
	free(longPath);
}

// Checks one form of the path of the small tree "Target" in the test directory whose path with the
// extended-length prefix is the first directoryLength WCHARs of path: the tree is created, deleted
// through the deletePathLength WCHARs at deletePath, and nothing is left.
static void FlApplicationDataUtCheckDeletePathForm(_Inout_ size_t* testCount, _Inout_ size_t* failCount, WCHAR* path, size_t directoryLength, size_t deletePathLength, WCHAR* deletePath, const char* testName)
{
	size_t targetLength = FlApplicationDataUtMakeSmallTree(path, directoryLength, L"Target");
	FL_UT_CHECK(targetLength != 0 && deletePathLength != 0, testName);
	if (targetLength != 0 && deletePathLength != 0)
	{
		FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(deletePathLength, deletePath) == S_OK, testName);
		FL_UT_CHECK(!FlApplicationDataUtPathExists(path, targetLength), testName);
	}

	// A tree that was not deleted is removed before the next form is checked. A directory with a
	// random name that was left is not, and the entry count below reports it.
	if (targetLength != 0 && FlApplicationDataUtPathExists(path, targetLength))
	{
		(void)FlApplicationDataUtRemoveTree(path, targetLength);
	}
	path[directoryLength] = L'\0';
	FL_UT_CHECK(FlApplicationDataUtHasEntryCount(path, directoryLength, 0), testName);
}

// Forward slashes, separators at the end, "." and ".." components and the extended-length prefix
// are all accepted, and they name the same directory.
static void FlApplicationDataUtDeleteDirectoryPathForms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* deletePath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL && deletePath != NULL, "DeleteDirectoryPathForms_Allocate");
	size_t directoryLength = (path != NULL && deletePath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeletePathForms", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryPathForms_Directory");
	if (directoryLength != 0)
	{
		// The path of the test directory without the prefix.
		size_t plainLength = directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
		const WCHAR* plainPath = path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;

		// Forward slashes.
		memcpy(deletePath, plainPath, plainLength * sizeof(WCHAR));
		size_t deletePathLength = FlApplicationDataUtAppendPathComponent(deletePath, plainLength, L"Target");
		for (size_t i = 0; i < deletePathLength; i++)
		{
			if (deletePath[i] == L'\\')
			{
				deletePath[i] = L'/';
			}
		}
		FlApplicationDataUtCheckDeletePathForm(testCount, failCount, path, directoryLength, deletePathLength, deletePath, "DeleteDirectoryPathForms_ForwardSlashes");

		// Path separators at the end.
		memcpy(deletePath, plainPath, plainLength * sizeof(WCHAR));
		deletePathLength = FlApplicationDataUtAppendPathComponent(deletePath, plainLength, L"Target\\\\");
		FlApplicationDataUtCheckDeletePathForm(testCount, failCount, path, directoryLength, deletePathLength, deletePath, "DeleteDirectoryPathForms_TrailingSeparators");

		// "." and ".." components.
		memcpy(deletePath, plainPath, plainLength * sizeof(WCHAR));
		deletePathLength = FlApplicationDataUtAppendPathComponent(deletePath, plainLength, L"Other\\..\\.\\Target\\.");
		FlApplicationDataUtCheckDeletePathForm(testCount, failCount, path, directoryLength, deletePathLength, deletePath, "DeleteDirectoryPathForms_Dots");

		// The extended-length prefix.
		memcpy(deletePath, path, directoryLength * sizeof(WCHAR));
		deletePathLength = FlApplicationDataUtAppendPathComponent(deletePath, directoryLength, L"Target");
		FlApplicationDataUtCheckDeletePathForm(testCount, failCount, path, directoryLength, deletePathLength, deletePath, "DeleteDirectoryPathForms_Prefixed");

		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryPathForms_Clean");
	}
	free(path);
	free(deletePath);
}

// Junctions in the deleted tree are deleted themselves, and the directories that they point to,
// with their content, are left as they were. A path that names a junction is not accepted, and
// neither the junction nor what it points to is changed.
static void FlApplicationDataUtDeleteDirectoryJunctionNotFollowed(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* targetPath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL && targetPath != NULL, "DeleteDirectoryJunction_Allocate");
	size_t directoryLength = (path != NULL && targetPath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteJunction", path) : 0;
	size_t targetDirectoryLength = (directoryLength != 0) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteJunctionTarget", targetPath) : 0;
	FL_UT_CHECK(directoryLength != 0 && targetDirectoryLength != 0, "DeleteDirectoryJunction_Directory");
	if (directoryLength != 0 && targetDirectoryLength != 0)
	{
		// What the junctions point to: a file and a directory with a file in the second test
		// directory.
		size_t sentinelDirectoryLength = FlApplicationDataUtMakeDirectory(targetPath, targetDirectoryLength, L"SentinelDirectory");
		int isMade = sentinelDirectoryLength != 0 &&
			FlApplicationDataUtMakeFile(targetPath, sentinelDirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(targetPath, targetDirectoryLength, L"Sentinel.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);

		// The tree: a file, a junction to the second test directory, and a subdirectory with a
		// junction to the directory in it.
		size_t treeLength = isMade ? FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target") : 0;
		isMade = treeLength != 0 && FlApplicationDataUtMakeFile(path, treeLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t junctionLength = isMade ? FlApplicationDataUtAppendPathComponent(path, treeLength, L"Junction") : 0;
		targetPath[targetDirectoryLength] = L'\0';
		isMade = junctionLength != 0 && FlApplicationDataUtCreateJunction(path, targetPath);
		size_t subdirectoryLength = isMade ? FlApplicationDataUtMakeDirectory(path, treeLength, L"Sub") : 0;
		junctionLength = (subdirectoryLength != 0) ? FlApplicationDataUtAppendPathComponent(path, subdirectoryLength, L"Junction") : 0;
		size_t sentinelPathLength = FlApplicationDataUtAppendPathComponent(targetPath, targetDirectoryLength, L"SentinelDirectory");
		isMade = junctionLength != 0 && sentinelPathLength != 0 && FlApplicationDataUtCreateJunction(path, targetPath);
		targetPath[targetDirectoryLength] = L'\0';
		FL_UT_CHECK(isMade, "DeleteDirectoryJunction_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(treeLength, path) == S_OK, "DeleteDirectoryJunction");
			FL_UT_CHECK(!FlApplicationDataUtPathExists(path, treeLength), "DeleteDirectoryJunction_Gone");
		}
		FL_UT_CHECK(FlApplicationDataUtHasEntryCount(targetPath, targetDirectoryLength, FL_APPLICATION_DATA_UT_LINK_TARGET_ENTRY_COUNT), "DeleteDirectoryJunction_TargetCount");
		FL_UT_CHECK(FlApplicationDataUtHasTestContent(targetPath, targetDirectoryLength, L"Sentinel.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "DeleteDirectoryJunction_TargetFile");
		sentinelPathLength = FlApplicationDataUtAppendPathComponent(targetPath, targetDirectoryLength, L"SentinelDirectory");
		FL_UT_CHECK(sentinelPathLength != 0 && FlApplicationDataUtHasEntryCount(targetPath, sentinelPathLength, 1) && FlApplicationDataUtHasTestContent(targetPath, sentinelPathLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "DeleteDirectoryJunction_TargetDirectory");
		targetPath[targetDirectoryLength] = L'\0';

		// A junction as the directory to delete.
		path[directoryLength] = L'\0';
		junctionLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"RootJunction");
		isMade = junctionLength != 0 && FlApplicationDataUtCreateJunction(path, targetPath);
		FL_UT_CHECK(isMade, "DeleteDirectoryJunction_RootMake");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(junctionLength, path) == HRESULT_FROM_WIN32(ERROR_DIRECTORY), "DeleteDirectoryJunction_Root");
			FL_UT_CHECK(FlApplicationDataUtPathExists(path, junctionLength), "DeleteDirectoryJunction_RootKept");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(targetPath, targetDirectoryLength, FL_APPLICATION_DATA_UT_LINK_TARGET_ENTRY_COUNT), "DeleteDirectoryJunction_RootTargetCount");
			FL_UT_CHECK(RemoveDirectoryW(path), "DeleteDirectoryJunction_RootRemove");
		}

		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryJunction_Clean");
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, targetPath, targetDirectoryLength, FL_APPLICATION_DATA_UT_LINK_TARGET_ENTRY_COUNT, "DeleteDirectoryJunction_CleanTarget");
	}
	else
	{
		if (directoryLength != 0)
		{
			(void)FlApplicationDataUtRemoveTree(path, directoryLength);
		}
		if (targetDirectoryLength != 0)
		{
			(void)FlApplicationDataUtRemoveTree(targetPath, targetDirectoryLength);
		}
	}
	free(path);
	free(targetPath);
}

// A file in the deleted tree that is a hard link of a file outside the tree is deleted, and the
// file outside keeps its content.
static void FlApplicationDataUtDeleteDirectoryHardLinkPreserved(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* outsidePath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL && outsidePath != NULL, "DeleteDirectoryHardLink_Allocate");
	size_t directoryLength = (path != NULL && outsidePath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteHardLink", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryHardLink_Directory");
	if (directoryLength != 0)
	{
		memcpy(outsidePath, path, directoryLength * sizeof(WCHAR));
		size_t outsideLength = FlApplicationDataUtAppendPathComponent(outsidePath, directoryLength, L"Outside.bin");
		int isMade = outsideLength != 0 && FlApplicationDataUtWriteContentFile(outsidePath, FL_APPLICATION_DATA_UT_FILE_SIZE);
		size_t treeLength = isMade ? FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target") : 0;
		size_t linkLength = (treeLength != 0) ? FlApplicationDataUtAppendPathComponent(path, treeLength, L"Link.bin") : 0;
		isMade = linkLength != 0 && CreateHardLinkW(path, outsidePath, NULL);
		FL_UT_CHECK(isMade, "DeleteDirectoryHardLink_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(treeLength, path) == S_OK, "DeleteDirectoryHardLink");
			FL_UT_CHECK(FlApplicationDataUtHasTestContent(path, directoryLength, L"Outside.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "DeleteDirectoryHardLink_OutsideKept");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, isMade ? 1 : 0, "DeleteDirectoryHardLink_Clean");
	}
	free(path);
	free(outsidePath);
}

// Read-only files, a read-only subdirectory, and a read-only directory to delete are all deleted.
static void FlApplicationDataUtDeleteDirectoryReadOnly(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryReadOnly_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteReadOnly", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryReadOnly_Directory");
	if (directoryLength != 0)
	{
		size_t treeLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		int isMade = treeLength != 0 && FlApplicationDataUtMakeFile(path, treeLength, L"ReadOnly.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, FILE_ATTRIBUTE_READONLY);
		size_t subdirectoryLength = isMade ? FlApplicationDataUtMakeDirectory(path, treeLength, L"ReadOnlyDirectory") : 0;
		isMade = subdirectoryLength != 0 && FlApplicationDataUtMakeFile(path, subdirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, FILE_ATTRIBUTE_READONLY);
		isMade = isMade && SetFileAttributesW(path, FILE_ATTRIBUTE_READONLY);
		if (treeLength != 0)
		{
			path[treeLength] = L'\0';
		}
		isMade = isMade && SetFileAttributesW(path, FILE_ATTRIBUTE_READONLY);
		FL_UT_CHECK(isMade, "DeleteDirectoryReadOnly_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(treeLength, path) == S_OK, "DeleteDirectoryReadOnly");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryReadOnly_Clean");
	}
	free(path);
}

// While a file or a directory in the tree is open, with or without delete sharing, the system does
// not rename the tree, and nothing is deleted. When nothing is open, the tree is deleted.
static void FlApplicationDataUtDeleteDirectoryOpenContent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryOpenContent_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteOpenContent", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryOpenContent_Directory");
	if (directoryLength != 0)
	{
		size_t treeLength = FlApplicationDataUtMakeSmallTree(path, directoryLength, L"Target");
		FL_UT_CHECK(treeLength != 0, "DeleteDirectoryOpenContent_Make");
		if (treeLength != 0)
		{
			static const DWORD shareModes[] = { FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE };
			for (size_t i = 0; i < sizeof(shareModes) / sizeof(shareModes[0]); i++)
			{
				size_t filePathLength = FlApplicationDataUtAppendPathComponent(path, treeLength, L"File.bin");
				HANDLE file = (filePathLength != 0) ? CreateFileW(path, GENERIC_READ, shareModes[i], NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL) : INVALID_HANDLE_VALUE;
				path[treeLength] = L'\0';
				FL_UT_CHECK(file != INVALID_HANDLE_VALUE, "DeleteDirectoryOpenContent_OpenFile");
				if (file != INVALID_HANDLE_VALUE)
				{
					FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(treeLength, path) == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), "DeleteDirectoryOpenContent_File");
					FL_UT_CHECK(FlApplicationDataUtIsSmallTreeIntact(path, treeLength), "DeleteDirectoryOpenContent_FileIntact");
					FL_UT_CHECK(CloseHandle(file), "DeleteDirectoryOpenContent_CloseFile");
				}
			}

			// A subdirectory that is open as a current directory would be.
			size_t subdirectoryLength = FlApplicationDataUtAppendPathComponent(path, treeLength, L"Sub");
			HANDLE subdirectory = (subdirectoryLength != 0) ? CreateFileW(path, FILE_TRAVERSE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL) : INVALID_HANDLE_VALUE;
			path[treeLength] = L'\0';
			FL_UT_CHECK(subdirectory != INVALID_HANDLE_VALUE, "DeleteDirectoryOpenContent_OpenSubdirectory");
			if (subdirectory != INVALID_HANDLE_VALUE)
			{
				FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(treeLength, path) == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), "DeleteDirectoryOpenContent_Subdirectory");
				FL_UT_CHECK(FlApplicationDataUtIsSmallTreeIntact(path, treeLength), "DeleteDirectoryOpenContent_SubdirectoryIntact");
				FL_UT_CHECK(CloseHandle(subdirectory), "DeleteDirectoryOpenContent_CloseSubdirectory");
			}

			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(treeLength, path) == S_OK, "DeleteDirectoryOpenContent_Closed");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryOpenContent_Clean");
	}
	free(path);
}

// While the directory to delete is open without delete sharing, it can not be opened for deletion,
// and nothing is deleted.
static void FlApplicationDataUtDeleteDirectoryRootOpen(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryRootOpen_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteRootOpen", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryRootOpen_Directory");
	if (directoryLength != 0)
	{
		size_t treeLength = FlApplicationDataUtMakeSmallTree(path, directoryLength, L"Target");
		FL_UT_CHECK(treeLength != 0, "DeleteDirectoryRootOpen_Make");
		if (treeLength != 0)
		{
			HANDLE directory = CreateFileW(path, FILE_LIST_DIRECTORY | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
			FL_UT_CHECK(directory != INVALID_HANDLE_VALUE, "DeleteDirectoryRootOpen_Open");
			if (directory != INVALID_HANDLE_VALUE)
			{
				FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(treeLength, path) == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION), "DeleteDirectoryRootOpen");
				FL_UT_CHECK(FlApplicationDataUtIsSmallTreeIntact(path, treeLength), "DeleteDirectoryRootOpen_Intact");
				FL_UT_CHECK(CloseHandle(directory), "DeleteDirectoryRootOpen_Close");
			}
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(treeLength, path) == S_OK, "DeleteDirectoryRootOpen_Closed");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryRootOpen_Clean");
	}
	free(path);
}

// A directory that does not exist, or whose parent directory does not exist, is reported.
static void FlApplicationDataUtDeleteDirectoryNotFound(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryNotFound_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteNotFound", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryNotFound_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Missing");
		FL_UT_CHECK(pathLength != 0 && FlApplicationDataUtDeleteDirectory(pathLength, path) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "DeleteDirectoryNotFound_Missing");
		pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"MissingParent\\Missing");
		FL_UT_CHECK(pathLength != 0 && FlApplicationDataUtDeleteDirectory(pathLength, path) == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND), "DeleteDirectoryNotFound_MissingParent");
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryNotFound_Clean");
	}
	free(path);
}

// A path that names a file is not accepted, and the file is left as it was.
static void FlApplicationDataUtDeleteDirectoryNotDirectory(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryNotDirectory_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteNotDirectory", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryNotDirectory_Directory");
	if (directoryLength != 0)
	{
		int isMade = FlApplicationDataUtMakeFile(path, directoryLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t pathLength = isMade ? FlApplicationDataUtAppendPathComponent(path, directoryLength, L"File.bin") : 0;
		FL_UT_CHECK(pathLength != 0, "DeleteDirectoryNotDirectory_Make");
		if (pathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(pathLength, path) == HRESULT_FROM_WIN32(ERROR_DIRECTORY), "DeleteDirectoryNotDirectory");
			FL_UT_CHECK(FlApplicationDataUtHasTestContent(path, directoryLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "DeleteDirectoryNotDirectory_Kept");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, isMade ? 1 : 0, "DeleteDirectoryNotDirectory_Clean");
	}
	free(path);
}

// The root directory of a volume is not accepted, which is decided before anything is opened.
static void FlApplicationDataUtDeleteDirectoryVolumeRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryVolumeRoot_Allocate");
	if (path != NULL)
	{
		// The root directory of the volume of the directory for temporary files.
		DWORD temporaryPathLength = GetTempPathW(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path);
		int isDrivePath = temporaryPathLength > 3 && temporaryPathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH && path[1] == L':' && path[2] == L'\\';
		FL_UT_CHECK(isDrivePath, "DeleteDirectoryVolumeRoot_TemporaryPath");
		if (isDrivePath)
		{
			WCHAR rootPath[] = L"C:\\";
			WCHAR prefixedRootPath[] = L"\\\\?\\C:\\";
			rootPath[0] = path[0];
			prefixedRootPath[FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH] = path[0];
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(wcslen(rootPath), rootPath) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "DeleteDirectoryVolumeRoot_Plain");
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(wcslen(prefixedRootPath), prefixedRootPath) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "DeleteDirectoryVolumeRoot_Prefixed");
		}
	}
	free(path);
}

// A path in the namespace of named pipes, which is not on a disk, is not accepted, and the pipe
// is left as it was.
static void FlApplicationDataUtDeleteDirectoryNotDisk(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryNotDisk_Allocate");
	if (path != NULL)
	{
		size_t directoryLength = wcslen(FL_APPLICATION_DATA_UT_PIPE_DIRECTORY);
		memcpy(path, FL_APPLICATION_DATA_UT_PIPE_DIRECTORY, directoryLength * sizeof(WCHAR));
		size_t pathLength = FlApplicationDataUtAppendUniqueName(path, directoryLength, L"DeletePipe");
		HANDLE pipe = (pathLength != 0) ? CreateNamedPipeW(path, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 0, 0, NULL) : INVALID_HANDLE_VALUE;
		FL_UT_CHECK(pipe != INVALID_HANDLE_VALUE, "DeleteDirectoryNotDisk_CreatePipe");
		if (pipe != INVALID_HANDLE_VALUE)
		{
			// "\\.\pipe\..." is in the device namespace, and "\\?\pipe\..." has no volume root.
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(pathLength, path) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "DeleteDirectoryNotDisk_DeviceNamespace");
			path[2] = L'?';
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(pathLength, path) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "DeleteDirectoryNotDisk_Prefixed");
			FL_UT_CHECK(CloseHandle(pipe), "DeleteDirectoryNotDisk_ClosePipe");
		}
	}
	free(path);
}

// A directory that FlCreateDirectoryUtf16 created is deleted, and it can be created and deleted
// again.
static void FlApplicationDataUtDeleteDirectoryCreateRoundTrip(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryCreateRoundTrip_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteRoundTrip", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryCreateRoundTrip_Directory");
	if (directoryLength != 0)
	{
		size_t topLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"New");
		size_t pathLength = (topLength != 0) ? FlApplicationDataUtAppendPathComponent(path, topLength, L"Deeper") : 0;
		FL_UT_CHECK(pathLength != 0, "DeleteDirectoryCreateRoundTrip_Path");
		if (pathLength != 0)
		{
			for (size_t round = 0; round < 2; round++)
			{
				FL_UT_CHECK(FlApplicationDataUtCreateDirectory(pathLength, path) == S_OK, "DeleteDirectoryCreateRoundTrip_Create");
				FL_UT_CHECK(FlApplicationDataUtIsDirectory(path, pathLength), "DeleteDirectoryCreateRoundTrip_IsDirectory");
				FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(topLength, path) == S_OK, "DeleteDirectoryCreateRoundTrip_Delete");
				FL_UT_CHECK(!FlApplicationDataUtPathExists(path, topLength), "DeleteDirectoryCreateRoundTrip_Gone");
			}
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryCreateRoundTrip_Clean");
	}
	free(path);
}

// A path with a volume root that can not be normalized, because its ".." components lead above the
// root directory of the volume, or that is in the device namespace, is rejected. Relative paths
// are tested by FlApplicationDataUtDeleteDirectoryRelative.
static void FlApplicationDataUtDeleteDirectoryNotFullyQualified(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR escapingPath[] = L"C:\\..\\FlApplicationDataUtDelete";
	WCHAR devicePath[] = L"\\\\.\\C:\\FlApplicationDataUtDelete";

	FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(wcslen(escapingPath), escapingPath) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "DeleteDirectoryNotFullyQualified_Escaping");
	FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(wcslen(devicePath), devicePath) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "DeleteDirectoryNotFullyQualified_DeviceNamespace");
}

// A path that is longer than any path can be is rejected: as it is given, with the extended-length
// prefix that is always added, and when only the path with the random name is too long. Nothing is
// opened for any of them.
static void FlApplicationDataUtDeleteDirectoryPathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryPathTooLong_Allocate");
	if (path != NULL)
	{
		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = L'C';
		path[pathLength++] = L':';
		while (pathLength != FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? L'\\' : L'a';
			pathLength++;
		}

		// One character more than the longest path.
		FL_UT_CHECK(FlDeleteDirectoryUtf16(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "DeleteDirectoryPathTooLong_Given");

		// The longest path, which no longer is one with the prefix that is added to it.
		FL_UT_CHECK(FlDeleteDirectoryUtf16(FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "DeleteDirectoryPathTooLong_Prefixed");
	}

	// The longest path with the prefix in the test directory, whose last name has one character,
	// so that the path with the random name is too long. The directory does not need to exist.
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteTooLong", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryPathTooLong_Directory");
	if (directoryLength != 0)
	{
		size_t pathLength = directoryLength;
		while (pathLength != FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH)
		{
			path[pathLength] = ((pathLength - directoryLength) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? L'\\' : L'a';
			pathLength++;
		}
		// The last name is one letter after a path separator, and no name is empty: a path
		// separator just before that one joins two names into one of a valid length instead.
		if (path[FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH - 3] == L'\\')
		{
			path[FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH - 3] = L'a';
		}
		path[FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH - 2] = L'\\';
		path[FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH - 1] = L'a';
		path[FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH] = L'\0';
		FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "DeleteDirectoryPathTooLong_RandomName");
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryPathTooLong_Clean");
	}
	free(path);
}

// Invalid arguments are rejected.
static void FlApplicationDataUtDeleteDirectoryInvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\FlUt\\Directory";
	static const WCHAR pathWithNullCharacter[] = L"C:\\FlUt\0Directory";
	size_t pathLength = (sizeof(path) / sizeof(path[0])) - 1;

	FL_UT_CHECK(FlDeleteDirectoryUtf16(pathLength, NULL) == E_INVALIDARG, "DeleteDirectoryInvalid_NullPath");
	FL_UT_CHECK(FlDeleteDirectoryUtf16(0, path) == E_INVALIDARG, "DeleteDirectoryInvalid_EmptyPath");
	FL_UT_CHECK(FlDeleteDirectoryUtf16(0, NULL) == E_INVALIDARG, "DeleteDirectoryInvalid_AllNull");

	// A null character inside the path, and the terminating null character counted into the length.
	FL_UT_CHECK(FlDeleteDirectoryUtf16((sizeof(pathWithNullCharacter) / sizeof(pathWithNullCharacter[0])) - 1, pathWithNullCharacter) == E_INVALIDARG, "DeleteDirectoryInvalid_NullCharacter");
	FL_UT_CHECK(FlDeleteDirectoryUtf16(pathLength + 1, path) == E_INVALIDARG, "DeleteDirectoryInvalid_CountedTerminator");
}

/*
	A directory that is not inside a directory of the tests, so that no name in its path begins with
	their prefix, is deleted like any other. Its name keeps the process ID that keeps test runs
	apart, but a hyphen replaces the underscore at the end of the prefix. FlApplicationDataUtRemoveTree
	refuses such a path, so if the directory is not deleted, the test removes what it created
	itself.
*/
static void FlApplicationDataUtDeleteDirectoryOutsideTestDirectory(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryOutside_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtBuildTemporaryPath(L"DeleteOutside", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryOutside_Path");
	if (directoryLength != 0)
	{
		size_t nameOffset = directoryLength;
		while (nameOffset != 0 && path[nameOffset - 1] != L'\\')
		{
			nameOffset--;
		}
		path[nameOffset + wcslen(FL_APPLICATION_DATA_UT_UNIQUE_NAME_PREFIX) - 1] = L'-';
		int isOutside = !FlApplicationDataUtIsInTestDirectory(path, directoryLength);
		FL_UT_CHECK(isOutside, "DeleteDirectoryOutside_NotInTestDirectory");

		int isDirectoryMade = isOutside && CreateDirectoryW(path, NULL);
		int isMade = isDirectoryMade && FlApplicationDataUtMakeFile(path, directoryLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		FL_UT_CHECK(isMade, "DeleteDirectoryOutside_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(directoryLength, path) == S_OK, "DeleteDirectoryOutside");
			FL_UT_CHECK(!FlApplicationDataUtPathExists(path, directoryLength), "DeleteDirectoryOutside_Gone");
		}

		if (isDirectoryMade && FlApplicationDataUtPathExists(path, directoryLength))
		{
			if (FlApplicationDataUtAppendPathComponent(path, directoryLength, L"File.bin") != 0)
			{
				(void)DeleteFileW(path);
			}
			path[directoryLength] = L'\0';
			(void)RemoveDirectoryW(path);
		}
	}
	free(path);
}

// ============================================================================
// FlDeleteDirectoryUtf8
// ============================================================================

// Calls FlDeleteDirectoryUtf8 for the pathLength bytes at path. The byte at path[pathLength], which
// must be writable, is replaced with a letter for the call and restored after it, so the function
// deletes a directory of another name if it reads the path past its length.
static HRESULT FlApplicationDataUtDeleteDirectoryUtf8(size_t pathLength, char* path)
{
	char endCharacter = path[pathLength];
	path[pathLength] = 'x';
	HRESULT result = FlDeleteDirectoryUtf8(pathLength, path);
	path[pathLength] = endCharacter;
	return result;
}

// A directory whose name holds characters that take two, three and four bytes in UTF-8, with a file
// of such a name and a subdirectory in it, is deleted through its UTF-8 path, and deleting it again
// reports that it does not exist.
static void FlApplicationDataUtDeleteDirectoryUtf8Content(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "DeleteDirectoryUtf8Content_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteUtf8Content", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryUtf8Content_Directory");
	if (directoryLength != 0)
	{
		size_t treeLength = FlApplicationDataUtMakeDirectory(path, directoryLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME);
		int isMade = treeLength != 0 && FlApplicationDataUtMakeFile(path, treeLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t subdirectoryLength = isMade ? FlApplicationDataUtMakeDirectory(path, treeLength, L"Sub") : 0;
		isMade = subdirectoryLength != 0 && FlApplicationDataUtMakeFile(path, subdirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		path[directoryLength] = L'\0';
		size_t utf8PathLength = isMade ? FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "DeleteDirectoryUtf8Content_Make");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(utf8PathLength, utf8Path) == S_OK, "DeleteDirectoryUtf8Content");
			FL_UT_CHECK(!FlApplicationDataUtPathExists(path, treeLength), "DeleteDirectoryUtf8Content_Gone");
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(utf8PathLength, utf8Path) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "DeleteDirectoryUtf8Content_Again");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryUtf8Content_Clean");
	}
	free(path);
	free(utf8Path);
}

// A directory whose name holds the replacement character U+FFFD is not deleted through a path that
// has an invalid byte in place of that character, although the conversion to UTF-16 turns that path
// into the path of the same directory, and it is deleted through its valid UTF-8 path.
static void FlApplicationDataUtDeleteDirectoryUtf8ReplacementCharacter(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	char* invalidPath = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL && invalidPath != NULL, "DeleteDirectoryUtf8ReplacementCharacter_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL && invalidPath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteUtf8Replacement", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryUtf8ReplacementCharacter_Directory");
	if (directoryLength != 0)
	{
		size_t treeLength = FlApplicationDataUtMakeDirectory(path, directoryLength, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME);
		int isMade = treeLength != 0 && FlApplicationDataUtMakeFile(path, treeLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		path[directoryLength] = L'\0';
		size_t utf8PathLength = isMade ? FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "DeleteDirectoryUtf8ReplacementCharacter_Make");
		if (utf8PathLength != 0)
		{
			// The last U+FFFD of the path is the one in the name.
			size_t characterLength = strlen(FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8);
			size_t characterOffset = utf8PathLength;
			for (size_t i = 0; i + characterLength <= utf8PathLength; i++)
			{
				if (memcmp(utf8Path + i, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8, characterLength) == 0)
				{
					characterOffset = i;
				}
			}
			FL_UT_CHECK(characterOffset != utf8PathLength, "DeleteDirectoryUtf8ReplacementCharacter_Find");
			if (characterOffset != utf8PathLength)
			{
				// The character is replaced with one invalid byte, and the rest of the path with its
				// terminating null character follows that byte.
				size_t invalidPathLength = utf8PathLength - characterLength + 1;
				memcpy(invalidPath, utf8Path, characterOffset);
				invalidPath[characterOffset] = FL_APPLICATION_DATA_UT_INVALID_UTF8_BYTE;
				memcpy(invalidPath + characterOffset + 1, utf8Path + characterOffset + characterLength, utf8PathLength - characterOffset - characterLength + 1);
				FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(invalidPathLength, invalidPath) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), "DeleteDirectoryUtf8ReplacementCharacter_InvalidByte");
				FL_UT_CHECK(FlApplicationDataUtHasTestContent(path, treeLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "DeleteDirectoryUtf8ReplacementCharacter_InvalidByteKept");
			}

			FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(utf8PathLength, utf8Path) == S_OK, "DeleteDirectoryUtf8ReplacementCharacter_Valid");
			FL_UT_CHECK(!FlApplicationDataUtPathExists(path, treeLength), "DeleteDirectoryUtf8ReplacementCharacter_ValidGone");
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryUtf8ReplacementCharacter_Clean");
	}
	free(path);
	free(utf8Path);
	free(invalidPath);
}

// Paths that are not valid UTF-8 are rejected: an overlong encoding of "/", an encoded surrogate, a
// continuation byte without a lead byte, a sequence that the end of the path cuts short, a code
// point above U+10FFFF and a byte that never occurs in UTF-8. The paths are in a test directory, so
// that a path that was let through would name nothing there instead of something elsewhere.
static void FlApplicationDataUtDeleteDirectoryUtf8InvalidEncoding(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const invalidNames[] = { "\\Sub\xC0\xAF" "Directory", "\\\xED\xA0\xBD", "\\\x80", "\\Directory\xE2\x82", "\\\xF4\x90\x80\x80", "\\\xFF" };
	static const char* const testNames[] = { "DeleteDirectoryUtf8InvalidEncoding_Overlong", "DeleteDirectoryUtf8InvalidEncoding_Surrogate", "DeleteDirectoryUtf8InvalidEncoding_Continuation", "DeleteDirectoryUtf8InvalidEncoding_Truncated", "DeleteDirectoryUtf8InvalidEncoding_OutOfRange", "DeleteDirectoryUtf8InvalidEncoding_InvalidByte" };

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "DeleteDirectoryUtf8InvalidEncoding_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteUtf8Invalid", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryUtf8InvalidEncoding_Directory");
	if (directoryLength != 0)
	{
		size_t utf8DirectoryLength = FlApplicationDataUtConvertPathToUtf8(directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, utf8Path);
		FL_UT_CHECK(utf8DirectoryLength != 0, "DeleteDirectoryUtf8InvalidEncoding_Path");
		for (size_t i = 0; utf8DirectoryLength != 0 && i < sizeof(invalidNames) / sizeof(invalidNames[0]); i++)
		{
			size_t nameLength = strlen(invalidNames[i]);
			memcpy(utf8Path + utf8DirectoryLength, invalidNames[i], nameLength + 1);
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(utf8DirectoryLength + nameLength, utf8Path) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION), testNames[i]);
		}
		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, 0, "DeleteDirectoryUtf8InvalidEncoding_Clean");
	}
	free(path);
	free(utf8Path);
}

// A result of FlDeleteDirectoryUtf16 other than S_OK is reported as it is: a path that can not be
// normalized, the root directory of a volume, a file, and a directory that does not exist. Nothing
// is deleted.
static void FlApplicationDataUtDeleteDirectoryUtf8Utf16Failure(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char escapingPath[] = "C:\\..\\FlApplicationDataUtDelete";
	FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(strlen(escapingPath), escapingPath) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "DeleteDirectoryUtf8Utf16Failure_Escaping");

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "DeleteDirectoryUtf8Utf16Failure_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"DeleteUtf8Failure", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "DeleteDirectoryUtf8Utf16Failure_Directory");
	if (directoryLength != 0)
	{
		// The root directory of the volume of the test directory, which is a drive path "X:\...".
		size_t utf8PathLength = FlApplicationDataUtConvertPathToUtf8(directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, utf8Path);
		int isDrivePath = utf8PathLength > 3 && utf8Path[1] == ':' && utf8Path[2] == '\\';
		FL_UT_CHECK(isDrivePath, "DeleteDirectoryUtf8Utf16Failure_RootPath");
		if (isDrivePath)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(3, utf8Path) == HRESULT_FROM_WIN32(ERROR_INVALID_NAME), "DeleteDirectoryUtf8Utf16Failure_VolumeRoot");
		}

		// A file.
		int isMade = FlApplicationDataUtMakeFile(path, directoryLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		utf8PathLength = isMade ? FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, L"File.bin", utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "DeleteDirectoryUtf8Utf16Failure_FilePath");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(utf8PathLength, utf8Path) == HRESULT_FROM_WIN32(ERROR_DIRECTORY), "DeleteDirectoryUtf8Utf16Failure_File");
			FL_UT_CHECK(FlApplicationDataUtHasTestContent(path, directoryLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "DeleteDirectoryUtf8Utf16Failure_FileKept");
		}

		// A directory that does not exist.
		utf8PathLength = FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, L"Missing", utf8Path);
		FL_UT_CHECK(utf8PathLength != 0, "DeleteDirectoryUtf8Utf16Failure_MissingPath");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(utf8PathLength, utf8Path) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "DeleteDirectoryUtf8Utf16Failure_Missing");
		}

		FlApplicationDataUtRemoveDeleteDirectory(testCount, failCount, path, directoryLength, isMade ? 1 : 0, "DeleteDirectoryUtf8Utf16Failure_Clean");
	}
	free(path);
	free(utf8Path);
}

// A path that is longer than any path can be is rejected: by its length in bytes, by its length in
// UTF-16, and by its length with the extended-length prefix that is always added to it. Nothing is
// opened for any of them.
static void FlApplicationDataUtDeleteDirectoryUtf8PathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL, "DeleteDirectoryUtf8PathTooLong_Allocate");
	if (path != NULL)
	{
		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = 'C';
		path[pathLength++] = ':';
		while (pathLength != FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? '\\' : 'a';
			pathLength++;
		}

		// One byte more than the UTF-8 form of any path can have.
		FL_UT_CHECK(FlDeleteDirectoryUtf8(FL_APPLICATION_DATA_UT_MAX_UTF8_PATH_LENGTH + 1, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "DeleteDirectoryUtf8PathTooLong_Bytes");

		// One UTF-16 code unit more than the longest path.
		FL_UT_CHECK(FlDeleteDirectoryUtf8(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "DeleteDirectoryUtf8PathTooLong_Utf16");

		// The longest path, which no longer is one with the prefix that is added to it.
		FL_UT_CHECK(FlDeleteDirectoryUtf8(FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH, path) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "DeleteDirectoryUtf8PathTooLong_Prefixed");
	}
	free(path);
}

// Invalid arguments are rejected.
static void FlApplicationDataUtDeleteDirectoryUtf8InvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\FlUt\\Directory";
	static const char pathWithNullCharacter[] = "C:\\FlUt\0Directory";
	size_t pathLength = sizeof(path) - 1;

	FL_UT_CHECK(FlDeleteDirectoryUtf8(pathLength, NULL) == E_INVALIDARG, "DeleteDirectoryUtf8Invalid_NullPath");
	FL_UT_CHECK(FlDeleteDirectoryUtf8(0, path) == E_INVALIDARG, "DeleteDirectoryUtf8Invalid_EmptyPath");
	FL_UT_CHECK(FlDeleteDirectoryUtf8(0, NULL) == E_INVALIDARG, "DeleteDirectoryUtf8Invalid_AllNull");

	// A null character inside the path, and the terminating null character counted into the length.
	FL_UT_CHECK(FlDeleteDirectoryUtf8(sizeof(pathWithNullCharacter) - 1, pathWithNullCharacter) == E_INVALIDARG, "DeleteDirectoryUtf8Invalid_NullCharacter");
	FL_UT_CHECK(FlDeleteDirectoryUtf8(pathLength + 1, path) == E_INVALIDARG, "DeleteDirectoryUtf8Invalid_CountedTerminator");
}

// ============================================================================
// FlListDirectoryUtf16
// ============================================================================

// Largest number of times that a test lists a directory again because its list grew between the
// query of its size and the listing.
#define FL_APPLICATION_DATA_UT_LIST_ATTEMPT_COUNT 4

// Number of bytes after the buffer of a list that the tests fill with
// FL_APPLICATION_DATA_UT_BYTE_SENTINEL, which FlListDirectoryUtf16 must not change.
#define FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE 64

// Number of bytes that the buffer of a list is larger than the list in the buffer size test.
#define FL_APPLICATION_DATA_UT_LIST_EXTRA_SIZE 100

// Number of size_t values in the buffers of the tests that FlListDirectoryUtf16 must reject.
#define FL_APPLICATION_DATA_UT_LIST_STORAGE_COUNT 8

// A non-zero value other than TRUE, which FlListDirectoryUtf16 must take as TRUE for recursive.
#define FL_APPLICATION_DATA_UT_OTHER_TRUE_VALUE 2

// Number of entries that each level of the deep list test adds: a file and the next level.
#define FL_APPLICATION_DATA_UT_DEEP_LEVEL_ENTRY_COUNT 2

// Length of the root directory of a drive, such as "C:\".
#define FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH 3

// Index that FlApplicationDataUtFindListEntry returns for a path that no entry, or more than one
// entry, of a list has.
#define FL_APPLICATION_DATA_UT_NOT_IN_LIST SIZE_MAX

// An entry that a test expects in a list: its path relative to the listed directory, and whether it
// is a directory.
typedef struct
{
	const WCHAR* relativePath;
	BOOL isDirectory;
} FlApplicationDataUtExpectedEntry;

// The entries of the small tree that FlApplicationDataUtMakeSmallTree creates. The first
// FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRY_COUNT of them are directly in the tree.
static const FlApplicationDataUtExpectedEntry FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES[] =
{
	{ L"File.bin", FALSE },
	{ L"Sub", TRUE },
	{ L"Sub\\Inner.bin", FALSE }
};
#define FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT (sizeof(FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES) / sizeof(FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES[0]))

// The entries of the tree of the recursive list test. The first
// FL_APPLICATION_DATA_UT_LIST_TREE_DIRECT_ENTRY_COUNT of them are directly in the tree.
static const FlApplicationDataUtExpectedEntry FL_APPLICATION_DATA_UT_LIST_TREE_ENTRIES[] =
{
	{ L"File.bin", FALSE },
	{ L"Empty.bin", FALSE },
	{ FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, FALSE },
	{ L"CON", FALSE },
	{ L"Period.", FALSE },
	{ L"Space ", FALSE },
	{ L"EmptyDirectory", TRUE },
	{ L"Directory.", TRUE },
	{ L"First", TRUE },
	{ L"Directory.\\InPeriod.bin", FALSE },
	{ L"First\\A.bin", FALSE },
	{ L"First\\Second", TRUE },
	{ L"First\\Second\\B.bin", FALSE },
	{ L"First\\Second\\C.bin", FALSE },
	{ L"First\\Second\\Third", TRUE }
};
#define FL_APPLICATION_DATA_UT_LIST_TREE_DIRECT_ENTRY_COUNT 9
#define FL_APPLICATION_DATA_UT_LIST_TREE_ALL_ENTRY_COUNT (sizeof(FL_APPLICATION_DATA_UT_LIST_TREE_ENTRIES) / sizeof(FL_APPLICATION_DATA_UT_LIST_TREE_ENTRIES[0]))

/*
	Queries the size of the list of the directory whose path is the pathLength WCHARs at path with
	FlListDirectoryUtf16. The WCHAR at path[pathLength], which must be writable, is replaced with a
	letter during the call, so the function lists a directory of another name if it reads the path
	past its length. Writes the size that the function reports to listSize and returns its result.
*/
static HRESULT FlApplicationDataUtQueryListSize(size_t pathLength, WCHAR* path, BOOL recursive, size_t* listSize)
{
	WCHAR endCharacter = path[pathLength];
	path[pathLength] = L'x';
	*listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	HRESULT result = FlListDirectoryUtf16(pathLength, path, recursive, 0, NULL, listSize);
	path[pathLength] = endCharacter;
	return result;
}

/*
	Lists the directory whose path is the pathLength WCHARs at path with FlListDirectoryUtf16: the
	size of the list is queried, and the directory is then listed into a buffer of exactly that
	size, which is followed by FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE bytes of the byte sentinel. The
	WCHAR at path[pathLength], which must be writable, is replaced with a letter during the calls.
	The directory is listed again if its list grew in between. On S_OK, writes the buffer, which the
	caller frees, to list and the size of the list to listSize. Returns E_UNEXPECTED if the function
	succeeded but wrote past the size that it reported. Otherwise writes NULL and 0 and returns the
	result of the function.
*/
static HRESULT FlApplicationDataUtListDirectory(size_t pathLength, WCHAR* path, BOOL recursive, FlDirectoryEntryList** list, size_t* listSize)
{
	*list = NULL;
	*listSize = 0;
	size_t requiredSize = 0;
	HRESULT result = FlApplicationDataUtQueryListSize(pathLength, path, recursive, &requiredSize);

	WCHAR endCharacter = path[pathLength];
	path[pathLength] = L'x';
	for (size_t attempt = 0; result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && attempt < FL_APPLICATION_DATA_UT_LIST_ATTEMPT_COUNT; attempt++)
	{
		size_t bufferSize = requiredSize;
		uint8_t* buffer = (bufferSize <= SIZE_MAX - FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE) ? FlApplicationDataUtAllocateByteBuffer(bufferSize + FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE) : NULL;
		if (buffer == NULL)
		{
			result = E_OUTOFMEMORY;
		}
		else
		{
			result = FlListDirectoryUtf16(pathLength, path, recursive, bufferSize, (FlDirectoryEntryList*)(void*)buffer, &requiredSize);
			if (result == S_OK && (requiredSize > bufferSize || !FlApplicationDataUtIsByteBufferUnwritten(buffer + requiredSize, bufferSize + FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE - requiredSize)))
			{
				result = E_UNEXPECTED;
			}
			if (result == S_OK)
			{
				*list = (FlDirectoryEntryList*)(void*)buffer;
				*listSize = requiredSize;
			}
			else
			{
				free(buffer);
			}
		}
	}
	path[pathLength] = endCharacter;
	return result;
}

/*
	Returns 1 when the list of listSize bytes at list, which FlListDirectoryUtf16 wrote for the
	directory whose path with the extended-length prefix is the basePathLength WCHARs at basePath,
	is well formed: the entries lie inside the list, every isDirectory is exactly TRUE or FALSE, and
	every path lies inside the list after the entries and is the path of the directory, a path
	separator and a relative path of names that are not empty and hold no path separator other than
	"\" and no null character. Together the paths fill the rest of the list.
*/
static int FlApplicationDataUtIsListWellFormed(const FlDirectoryEntryList* list, size_t listSize, const WCHAR* basePath, size_t basePathLength)
{
	size_t headerSize = offsetof(FlDirectoryEntryList, entryList);
	if (listSize < headerSize || list->entryCount > (listSize - headerSize) / sizeof(FlDirectoryEntry))
	{
		return 0;
	}

	const uint8_t* pathsBegin = (const uint8_t*)list + headerSize + (list->entryCount * sizeof(FlDirectoryEntry));
	const uint8_t* listEnd = (const uint8_t*)list + listSize;
	size_t pathsSize = 0;
	for (size_t i = 0; i < list->entryCount; i++)
	{
		const FlDirectoryEntry* entry = &list->entryList[i];
		const uint8_t* pathBegin = (const uint8_t*)entry->path;
		if (entry->isDirectory != TRUE && entry->isDirectory != FALSE)
		{
			return 0;
		}
		if (pathBegin < pathsBegin || pathBegin > listEnd || entry->pathLength > (size_t)(listEnd - pathBegin) / sizeof(WCHAR))
		{
			return 0;
		}
		if (entry->pathLength <= basePathLength + 1 || memcmp(entry->path, basePath, basePathLength * sizeof(WCHAR)) != 0 || entry->path[basePathLength] != L'\\')
		{
			return 0;
		}

		WCHAR previousCharacter = L'\\';
		for (size_t j = basePathLength + 1; j < entry->pathLength; j++)
		{
			WCHAR character = entry->path[j];
			if (character == L'\0' || character == L'/' || (character == L'\\' && previousCharacter == L'\\'))
			{
				return 0;
			}
			previousCharacter = character;
		}
		if (previousCharacter == L'\\')
		{
			return 0;
		}
		pathsSize += entry->pathLength * sizeof(WCHAR);
	}
	return pathsSize == (size_t)(listEnd - pathsBegin);
}

/*
	Returns the index of the entry of a well formed list whose path is the path of basePathLength
	WCHARs of the listed directory, a path separator and the null-terminated relativePath, or
	FL_APPLICATION_DATA_UT_NOT_IN_LIST if no entry or more than one entry has that path.
*/
static size_t FlApplicationDataUtFindListEntry(const FlDirectoryEntryList* list, size_t basePathLength, const WCHAR* relativePath)
{
	size_t relativePathLength = wcslen(relativePath);
	size_t foundIndex = FL_APPLICATION_DATA_UT_NOT_IN_LIST;
	size_t foundCount = 0;
	for (size_t i = 0; i < list->entryCount; i++)
	{
		const FlDirectoryEntry* entry = &list->entryList[i];
		if (entry->pathLength == basePathLength + 1 + relativePathLength && memcmp(entry->path + basePathLength + 1, relativePath, relativePathLength * sizeof(WCHAR)) == 0)
		{
			foundIndex = i;
			foundCount++;
		}
	}
	return (foundCount == 1) ? foundIndex : FL_APPLICATION_DATA_UT_NOT_IN_LIST;
}

// Returns 1 when a well formed list holds exactly the expectedCount entries of expected, each once,
// and nothing else.
static int FlApplicationDataUtHasExactEntries(const FlDirectoryEntryList* list, size_t basePathLength, const FlApplicationDataUtExpectedEntry* expected, size_t expectedCount)
{
	if (list->entryCount != expectedCount)
	{
		return 0;
	}
	for (size_t i = 0; i < expectedCount; i++)
	{
		size_t index = FlApplicationDataUtFindListEntry(list, basePathLength, expected[i].relativePath);
		if (index == FL_APPLICATION_DATA_UT_NOT_IN_LIST || list->entryList[index].isDirectory != expected[i].isDirectory)
		{
			return 0;
		}
	}
	return 1;
}

// Returns the length of the path of the directory that holds an entry of a well formed list, which
// is the offset of the last path separator in the path of the entry.
static size_t FlApplicationDataUtGetListParentLength(const FlDirectoryEntry* entry)
{
	size_t length = entry->pathLength;
	while (length != 0 && entry->path[length - 1] != L'\\')
	{
		length--;
	}
	return (length != 0) ? (length - 1) : 0;
}

// Returns 1 when two entries of a well formed list are in the same directory.
static int FlApplicationDataUtIsSameListParent(const FlDirectoryEntry* firstEntry, const FlDirectoryEntry* secondEntry)
{
	size_t parentLength = FlApplicationDataUtGetListParentLength(firstEntry);
	return parentLength == FlApplicationDataUtGetListParentLength(secondEntry) && memcmp(firstEntry->path, secondEntry->path, parentLength * sizeof(WCHAR)) == 0;
}

/*
	Returns 1 when the entries of a well formed list are in the order that FlListDirectoryUtf16
	documents: the entry of the directory that holds an entry, unless that is the listed directory,
	whose path has basePathLength WCHARs, comes before the entry, and the entries of each directory
	are listed one after another.
*/
static int FlApplicationDataUtIsListOrdered(const FlDirectoryEntryList* list, size_t basePathLength)
{
	for (size_t i = 0; i < list->entryCount; i++)
	{
		const FlDirectoryEntry* entry = &list->entryList[i];
		size_t parentLength = FlApplicationDataUtGetListParentLength(entry);
		if (parentLength != basePathLength)
		{
			int isParentBefore = 0;
			for (size_t j = 0; j < i && !isParentBefore; j++)
			{
				const FlDirectoryEntry* candidate = &list->entryList[j];
				isParentBefore = candidate->isDirectory && candidate->pathLength == parentLength && memcmp(candidate->path, entry->path, parentLength * sizeof(WCHAR)) == 0;
			}
			if (!isParentBefore)
			{
				return 0;
			}
		}

		// An entry that begins a new run of entries of a directory must be the first entry of that
		// directory.
		if (i >= 2 && !FlApplicationDataUtIsSameListParent(entry, &list->entryList[i - 1]))
		{
			for (size_t j = 0; j + 1 < i; j++)
			{
				if (FlApplicationDataUtIsSameListParent(entry, &list->entryList[j]))
				{
					return 0;
				}
			}
		}
	}
	return 1;
}

/*
	Returns 1 when the list of listSize bytes at list, which may be NULL, is a well formed and
	ordered list of the directory whose path with the extended-length prefix is the basePathLength
	WCHARs at basePath, and holds exactly the expectedCount entries of expected.
*/
static int FlApplicationDataUtIsExpectedList(const FlDirectoryEntryList* list, size_t listSize, const WCHAR* basePath, size_t basePathLength, const FlApplicationDataUtExpectedEntry* expected, size_t expectedCount)
{
	return list != NULL &&
		FlApplicationDataUtIsListWellFormed(list, listSize, basePath, basePathLength) &&
		FlApplicationDataUtIsListOrdered(list, basePathLength) &&
		FlApplicationDataUtHasExactEntries(list, basePathLength, expected, expectedCount);
}

/*
	Lists the directory whose path is the pathLength WCHARs at path, a writable path, with
	FlApplicationDataUtListDirectory, and returns 1 if that succeeds and the list holds exactly the
	expected entries, as FlApplicationDataUtIsExpectedList checks it for the path with the
	extended-length prefix of the directory, which is the basePathLength WCHARs at basePath.
*/
static int FlApplicationDataUtIsListAsExpected(size_t pathLength, WCHAR* path, BOOL recursive, const WCHAR* basePath, size_t basePathLength, const FlApplicationDataUtExpectedEntry* expected, size_t expectedCount)
{
	FlDirectoryEntryList* list = NULL;
	size_t listSize = 0;
	int isExpected = FlApplicationDataUtListDirectory(pathLength, path, recursive, &list, &listSize) == S_OK &&
		FlApplicationDataUtIsExpectedList(list, listSize, basePath, basePathLength, expected, expectedCount);
	free(list);
	return isExpected;
}

// Returns 1 when the nameLength WCHARs at name are a name that FlApplicationDataUtBuildNumberedName
// builds, and writes its number to number.
static int FlApplicationDataUtParseNumberedName(const WCHAR* name, size_t nameLength, size_t* number)
{
	if (nameLength != FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH)
	{
		return 0;
	}
	size_t value = 0;
	for (size_t i = FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH - FL_APPLICATION_DATA_UT_DELETE_MANY_DIGIT_COUNT; i < FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH; i++)
	{
		if (name[i] < L'0' || name[i] > L'9')
		{
			return 0;
		}
		value = (value * FL_APPLICATION_DATA_UT_DECIMAL_BASE) + (size_t)(name[i] - L'0');
	}
	WCHAR expectedName[FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH + 1];
	FlApplicationDataUtBuildNumberedName(expectedName, value);
	if (memcmp(expectedName, name, FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH * sizeof(WCHAR)) != 0)
	{
		return 0;
	}
	*number = value;
	return 1;
}

// The list of an empty directory is only the FlDirectoryEntryList structure, whose size the query
// reports, also when the buffer that comes with the size 0 is not NULL or not even aligned.
static void FlApplicationDataUtListDirectoryEmpty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryEmpty_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListEmpty", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryEmpty_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		FL_UT_CHECK(targetLength != 0, "ListDirectoryEmpty_Make");
		if (targetLength != 0)
		{
			size_t listStorage[FL_APPLICATION_DATA_UT_LIST_STORAGE_COUNT];
			FlDirectoryEntryList* list = (FlDirectoryEntryList*)(void*)listStorage;
			FlDirectoryEntryList* misalignedList = (FlDirectoryEntryList*)(void*)((uint8_t*)listStorage + 1);
			size_t listSize = 0;

			FL_UT_CHECK(FlApplicationDataUtQueryListSize(targetLength, path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && listSize == sizeof(FlDirectoryEntryList), "ListDirectoryEmpty_Query");

			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			listStorage[0] = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf16(targetLength, path, FALSE, 0, list, &listSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && listSize == sizeof(FlDirectoryEntryList) && listStorage[0] == FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH, "ListDirectoryEmpty_QueryWithBuffer");

			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf16(targetLength, path, FALSE, 0, misalignedList, &listSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && listSize == sizeof(FlDirectoryEntryList), "ListDirectoryEmpty_QueryWithMisalignedBuffer");

			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf16(targetLength, path, TRUE, sizeof(FlDirectoryEntryList), list, &listSize) == S_OK && listSize == sizeof(FlDirectoryEntryList) && list->entryCount == 0, "ListDirectoryEmpty");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryEmpty_Clean");
	}
	free(path);
}

// A list that is not recursive holds the entries that are directly in the directory, with their
// paths with the extended-length prefix also when the path of the directory does not have it, and
// not the content of the subdirectories.
static void FlApplicationDataUtListDirectoryFlat(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlApplicationDataUtExpectedEntry expectedEntries[] =
	{
		{ L"File.bin", FALSE },
		{ L"Empty.bin", FALSE },
		{ L"EmptyDirectory", TRUE },
		{ L"Sub", TRUE }
	};

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryFlat_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListFlat", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryFlat_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		int isMade = targetLength != 0 &&
			FlApplicationDataUtMakeFile(path, targetLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"Empty.bin", 0, 0) &&
			FlApplicationDataUtMakeDirectory(path, targetLength, L"EmptyDirectory") != 0;
		size_t subdirectoryLength = isMade ? FlApplicationDataUtMakeDirectory(path, targetLength, L"Sub") : 0;
		isMade = subdirectoryLength != 0 && FlApplicationDataUtMakeFile(path, subdirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		if (targetLength != 0)
		{
			path[targetLength] = L'\0';
		}
		FL_UT_CHECK(isMade, "ListDirectoryFlat_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(targetLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, FALSE, path, targetLength, expectedEntries, sizeof(expectedEntries) / sizeof(expectedEntries[0])), "ListDirectoryFlat");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryFlat_Clean");
	}
	free(path);
}

// A recursive list holds everything in a tree several levels deep, also empty files and
// directories, a name that is not ASCII, and names that only a path with the extended-length
// prefix names exactly, in the documented order. Any non-zero value of recursive is TRUE, and a
// list that is not recursive holds only the entries directly in the tree.
static void FlApplicationDataUtListDirectoryRecursive(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryRecursive_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListRecursive", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryRecursive_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		int isMade = targetLength != 0 &&
			FlApplicationDataUtMakeFile(path, targetLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"Empty.bin", 0, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"CON", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"Period.", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"Space ", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeDirectory(path, targetLength, L"EmptyDirectory") != 0;
		size_t periodLength = isMade ? FlApplicationDataUtMakeDirectory(path, targetLength, L"Directory.") : 0;
		isMade = periodLength != 0 && FlApplicationDataUtMakeFile(path, periodLength, L"InPeriod.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t firstLength = isMade ? FlApplicationDataUtMakeDirectory(path, targetLength, L"First") : 0;
		isMade = firstLength != 0 && FlApplicationDataUtMakeFile(path, firstLength, L"A.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t secondLength = isMade ? FlApplicationDataUtMakeDirectory(path, firstLength, L"Second") : 0;
		isMade = secondLength != 0 &&
			FlApplicationDataUtMakeFile(path, secondLength, L"B.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, secondLength, L"C.bin", 0, 0) &&
			FlApplicationDataUtMakeDirectory(path, secondLength, L"Third") != 0;
		if (targetLength != 0)
		{
			path[targetLength] = L'\0';
		}
		FL_UT_CHECK(isMade, "ListDirectoryRecursive_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(targetLength, path, TRUE, path, targetLength, FL_APPLICATION_DATA_UT_LIST_TREE_ENTRIES, FL_APPLICATION_DATA_UT_LIST_TREE_ALL_ENTRY_COUNT), "ListDirectoryRecursive");
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(targetLength, path, FL_APPLICATION_DATA_UT_OTHER_TRUE_VALUE, path, targetLength, FL_APPLICATION_DATA_UT_LIST_TREE_ENTRIES, FL_APPLICATION_DATA_UT_LIST_TREE_ALL_ENTRY_COUNT), "ListDirectoryRecursive_OtherTrueValue");
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(targetLength, path, FALSE, path, targetLength, FL_APPLICATION_DATA_UT_LIST_TREE_ENTRIES, FL_APPLICATION_DATA_UT_LIST_TREE_DIRECT_ENTRY_COUNT), "ListDirectoryRecursive_NotRecursive");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryRecursive_Clean");
	}
	free(path);
}

// Hidden, system and read-only files are listed like any other, and so is a read-only directory
// with its content.
static void FlApplicationDataUtListDirectoryAttributes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlApplicationDataUtExpectedEntry expectedEntries[] =
	{
		{ L"Hidden.bin", FALSE },
		{ L"System.bin", FALSE },
		{ L"ReadOnly.bin", FALSE },
		{ L"ReadOnlyDirectory", TRUE },
		{ L"ReadOnlyDirectory\\Inner.bin", FALSE }
	};

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryAttributes_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListAttributes", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryAttributes_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		int isMade = targetLength != 0 &&
			FlApplicationDataUtMakeFile(path, targetLength, L"Hidden.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, FILE_ATTRIBUTE_HIDDEN) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"System.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, FILE_ATTRIBUTE_SYSTEM) &&
			FlApplicationDataUtMakeFile(path, targetLength, L"ReadOnly.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, FILE_ATTRIBUTE_READONLY);
		size_t subdirectoryLength = isMade ? FlApplicationDataUtMakeDirectory(path, targetLength, L"ReadOnlyDirectory") : 0;
		isMade = subdirectoryLength != 0 && FlApplicationDataUtMakeFile(path, subdirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		isMade = isMade && SetFileAttributesW(path, FILE_ATTRIBUTE_READONLY);
		if (targetLength != 0)
		{
			path[targetLength] = L'\0';
		}
		FL_UT_CHECK(isMade, "ListDirectoryAttributes_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(targetLength, path, TRUE, path, targetLength, expectedEntries, sizeof(expectedEntries) / sizeof(expectedEntries[0])), "ListDirectoryAttributes");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryAttributes_Clean");
	}
	free(path);
}

// A directory with so many entries that listing it takes many directory queries, and a
// subdirectory with many more, is listed completely: every name exactly once.
static void FlApplicationDataUtListDirectoryManyEntries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	uint8_t* isNameFound = (uint8_t*)calloc(FL_APPLICATION_DATA_UT_DELETE_MANY_FILE_COUNT, 1);
	uint8_t* isSubdirectoryNameFound = (uint8_t*)calloc(FL_APPLICATION_DATA_UT_DELETE_MANY_SUBDIRECTORY_FILE_COUNT, 1);
	int isAllocated = path != NULL && isNameFound != NULL && isSubdirectoryNameFound != NULL;
	FL_UT_CHECK(isAllocated, "ListDirectoryManyEntries_Allocate");
	size_t directoryLength = isAllocated ? FlApplicationDataUtCreateSaveDirectory(L"ListMany", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryManyEntries_Directory");
	if (directoryLength != 0)
	{
		WCHAR name[FL_APPLICATION_DATA_UT_DELETE_MANY_NAME_LENGTH + 1];
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		size_t subdirectoryLength = (targetLength != 0) ? FlApplicationDataUtMakeDirectory(path, targetLength, L"Sub") : 0;
		int isMade = subdirectoryLength != 0;
		for (size_t i = 0; isMade && i < FL_APPLICATION_DATA_UT_DELETE_MANY_SUBDIRECTORY_FILE_COUNT; i++)
		{
			FlApplicationDataUtBuildNumberedName(name, i);
			isMade = FlApplicationDataUtMakeFile(path, subdirectoryLength, name, 0, 0);
		}
		for (size_t i = 0; isMade && i < FL_APPLICATION_DATA_UT_DELETE_MANY_FILE_COUNT; i++)
		{
			FlApplicationDataUtBuildNumberedName(name, i);
			isMade = FlApplicationDataUtMakeFile(path, targetLength, name, 0, 0);
		}
		FL_UT_CHECK(isMade, "ListDirectoryManyEntries_Make");
		if (isMade)
		{
			FlDirectoryEntryList* list = NULL;
			size_t listSize = 0;
			HRESULT result = FlApplicationDataUtListDirectory(targetLength, path, TRUE, &list, &listSize);
			int isListValid = result == S_OK && FlApplicationDataUtIsListWellFormed(list, listSize, path, targetLength) && FlApplicationDataUtIsListOrdered(list, targetLength);
			FL_UT_CHECK(isListValid && list->entryCount == FL_APPLICATION_DATA_UT_DELETE_MANY_FILE_COUNT + 1 + FL_APPLICATION_DATA_UT_DELETE_MANY_SUBDIRECTORY_FILE_COUNT, "ListDirectoryManyEntries");

			// Every entry is "Sub", a numbered name in it, or a numbered name, and none is listed twice.
			static const WCHAR subdirectoryName[] = L"Sub";
			size_t subdirectoryNameLength = (sizeof(subdirectoryName) / sizeof(WCHAR)) - 1;
			int isEveryNameValid = isListValid;
			size_t subdirectoryEntryCount = 0;
			for (size_t i = 0; isEveryNameValid && i < list->entryCount; i++)
			{
				const FlDirectoryEntry* entry = &list->entryList[i];
				const WCHAR* relativePath = entry->path + targetLength + 1;
				size_t relativePathLength = entry->pathLength - targetLength - 1;
				int isInSubdirectory = relativePathLength > subdirectoryNameLength + 1 && memcmp(relativePath, subdirectoryName, subdirectoryNameLength * sizeof(WCHAR)) == 0 && relativePath[subdirectoryNameLength] == L'\\';
				size_t number = 0;
				if (relativePathLength == subdirectoryNameLength && memcmp(relativePath, subdirectoryName, subdirectoryNameLength * sizeof(WCHAR)) == 0)
				{
					isEveryNameValid = entry->isDirectory == TRUE;
					subdirectoryEntryCount++;
				}
				else if (isInSubdirectory)
				{
					isEveryNameValid = entry->isDirectory == FALSE &&
						FlApplicationDataUtParseNumberedName(relativePath + subdirectoryNameLength + 1, relativePathLength - subdirectoryNameLength - 1, &number) &&
						number < FL_APPLICATION_DATA_UT_DELETE_MANY_SUBDIRECTORY_FILE_COUNT && !isSubdirectoryNameFound[number];
					if (isEveryNameValid)
					{
						isSubdirectoryNameFound[number] = 1;
					}
				}
				else
				{
					isEveryNameValid = entry->isDirectory == FALSE &&
						FlApplicationDataUtParseNumberedName(relativePath, relativePathLength, &number) &&
						number < FL_APPLICATION_DATA_UT_DELETE_MANY_FILE_COUNT && !isNameFound[number];
					if (isEveryNameValid)
					{
						isNameFound[number] = 1;
					}
				}
			}
			FL_UT_CHECK(isEveryNameValid && subdirectoryEntryCount == 1, "ListDirectoryManyEntries_Names");
			free(list);
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryManyEntries_Clean");
	}
	free(path);
	free(isNameFound);
	free(isSubdirectoryNameFound);
}

// A chain of many nested directories, each with a file, whose paths become longer than MAX_PATH -
// 1 characters, is listed completely through its path without the extended-length prefix.
static void FlApplicationDataUtListDirectoryDeep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR levelName[] = L"Level";

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryDeep_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListDeep", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryDeep_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		size_t levelLength = targetLength;
		for (size_t level = 0; levelLength != 0 && level < FL_APPLICATION_DATA_UT_DELETE_DEEP_LEVEL_COUNT; level++)
		{
			levelLength = FlApplicationDataUtMakeFile(path, levelLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) ? FlApplicationDataUtMakeDirectory(path, levelLength, levelName) : 0;
		}
		// Every level adds a path separator and the name of the next level to the path.
		size_t levelPathLength = 1 + ((sizeof(levelName) / sizeof(WCHAR)) - 1);
		size_t deepestLength = targetLength + (FL_APPLICATION_DATA_UT_DELETE_DEEP_LEVEL_COUNT * levelPathLength);
		FL_UT_CHECK(levelLength == deepestLength && deepestLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH > MAX_PATH, "ListDirectoryDeep_Make");
		if (levelLength == deepestLength)
		{
			path[targetLength] = L'\0';
			FlDirectoryEntryList* list = NULL;
			size_t listSize = 0;
			HRESULT result = FlApplicationDataUtListDirectory(targetLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, TRUE, &list, &listSize);
			int isListValid = result == S_OK && FlApplicationDataUtIsListWellFormed(list, listSize, path, targetLength) && FlApplicationDataUtIsListOrdered(list, targetLength);

			// The deepest directory is the last level, which is empty.
			size_t longestDirectoryPathLength = 0;
			for (size_t i = 0; isListValid && i < list->entryCount; i++)
			{
				if (list->entryList[i].isDirectory && list->entryList[i].pathLength > longestDirectoryPathLength)
				{
					longestDirectoryPathLength = list->entryList[i].pathLength;
				}
			}
			FL_UT_CHECK(isListValid, "ListDirectoryDeep");
			FL_UT_CHECK(isListValid && list->entryCount == FL_APPLICATION_DATA_UT_DEEP_LEVEL_ENTRY_COUNT * FL_APPLICATION_DATA_UT_DELETE_DEEP_LEVEL_COUNT, "ListDirectoryDeep_Count");
			FL_UT_CHECK(isListValid && longestDirectoryPathLength == deepestLength, "ListDirectoryDeep_DeepestDirectory");
			free(list);
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryDeep_Clean");
	}
	free(path);
}

// A chain of directories whose deepest directory has a path as long as the system accepts is
// listed completely, so a path at the limit of the system is not rejected as too long.
static void FlApplicationDataUtListDirectoryLongestPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryLongestPath_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListLongest", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryLongestPath_Directory");
	if (directoryLength != 0)
	{
		size_t deepestLength = 0;
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		int isAtLimit = targetLength != 0 && FlApplicationDataUtMakeDeepestChain(path, targetLength, &deepestLength);
		FL_UT_CHECK(isAtLimit, "ListDirectoryLongestPath_Make");
		if (isAtLimit)
		{
			FlDirectoryEntryList* list = NULL;
			size_t listSize = 0;
			HRESULT result = FlApplicationDataUtListDirectory(targetLength, path, TRUE, &list, &listSize);
			int isListValid = result == S_OK && FlApplicationDataUtIsListWellFormed(list, listSize, path, targetLength) && FlApplicationDataUtIsListOrdered(list, targetLength);
			size_t longestPathLength = 0;
			for (size_t i = 0; isListValid && i < list->entryCount; i++)
			{
				if (list->entryList[i].pathLength > longestPathLength)
				{
					longestPathLength = list->entryList[i].pathLength;
				}
			}
			FL_UT_CHECK(isListValid && longestPathLength == deepestLength, "ListDirectoryLongestPath");
			free(list);
		}

		// The chain is removed from its deepest directory up, because a pattern for the entries of
		// the deepest directory would be longer than the system accepts.
		if (targetLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, (deepestLength != 0) ? deepestLength : targetLength), "ListDirectoryLongestPath_RemoveChain");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryLongestPath_Clean");
	}
	free(path);
}

// Forward slashes, separators at the end, "." and ".." components and the extended-length prefix
// are all accepted, and they give the same list, whose paths are built on the normalized path of
// the directory with the extended-length prefix.
static void FlApplicationDataUtListDirectoryPathForms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* formPath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL && formPath != NULL, "ListDirectoryPathForms_Allocate");
	size_t directoryLength = (path != NULL && formPath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListPathForms", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryPathForms_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeSmallTree(path, directoryLength, L"Target");
		FL_UT_CHECK(targetLength != 0, "ListDirectoryPathForms_Make");
		if (targetLength != 0)
		{
			// The path of the test directory without the prefix.
			size_t plainLength = directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;
			const WCHAR* plainPath = path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH;

			// Forward slashes.
			memcpy(formPath, plainPath, plainLength * sizeof(WCHAR));
			size_t formLength = FlApplicationDataUtAppendPathComponent(formPath, plainLength, L"Target");
			for (size_t i = 0; i < formLength; i++)
			{
				if (formPath[i] == L'\\')
				{
					formPath[i] = L'/';
				}
			}
			FL_UT_CHECK(formLength != 0 && FlApplicationDataUtIsListAsExpected(formLength, formPath, TRUE, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT), "ListDirectoryPathForms_ForwardSlashes");

			// Path separators at the end.
			memcpy(formPath, plainPath, plainLength * sizeof(WCHAR));
			formLength = FlApplicationDataUtAppendPathComponent(formPath, plainLength, L"Target\\\\");
			FL_UT_CHECK(formLength != 0 && FlApplicationDataUtIsListAsExpected(formLength, formPath, TRUE, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT), "ListDirectoryPathForms_TrailingSeparators");

			// "." and ".." components.
			memcpy(formPath, plainPath, plainLength * sizeof(WCHAR));
			formLength = FlApplicationDataUtAppendPathComponent(formPath, plainLength, L"Other\\..\\.\\Target\\.");
			FL_UT_CHECK(formLength != 0 && FlApplicationDataUtIsListAsExpected(formLength, formPath, TRUE, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT), "ListDirectoryPathForms_Dots");

			// The extended-length prefix.
			memcpy(formPath, path, targetLength * sizeof(WCHAR));
			formPath[targetLength] = L'\0';
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(targetLength, formPath, TRUE, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT), "ListDirectoryPathForms_Prefixed");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryPathForms_Clean");
	}
	free(path);
	free(formPath);
}

// A junction in the tree is listed as a directory of its own, and nothing that it points to is
// listed. A path that names a junction lists the directory that it points to, with paths that begin
// with the path of the junction.
static void FlApplicationDataUtListDirectoryJunction(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlApplicationDataUtExpectedEntry treeEntries[] =
	{
		{ L"File.bin", FALSE },
		{ L"Junction", TRUE }
	};
	static const FlApplicationDataUtExpectedEntry linkTargetEntries[] =
	{
		{ L"Sentinel.bin", FALSE },
		{ L"SentinelDirectory", TRUE },
		{ L"SentinelDirectory\\Inner.bin", FALSE }
	};

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* targetPath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL && targetPath != NULL, "ListDirectoryJunction_Allocate");
	size_t directoryLength = (path != NULL && targetPath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListJunction", path) : 0;
	size_t targetDirectoryLength = (directoryLength != 0) ? FlApplicationDataUtCreateSaveDirectory(L"ListJunctionTarget", targetPath) : 0;
	FL_UT_CHECK(directoryLength != 0 && targetDirectoryLength != 0, "ListDirectoryJunction_Directory");
	if (directoryLength != 0 && targetDirectoryLength != 0)
	{
		// What the junctions point to: a file and a directory with a file in the second test
		// directory.
		size_t sentinelDirectoryLength = FlApplicationDataUtMakeDirectory(targetPath, targetDirectoryLength, L"SentinelDirectory");
		int isMade = sentinelDirectoryLength != 0 &&
			FlApplicationDataUtMakeFile(targetPath, sentinelDirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(targetPath, targetDirectoryLength, L"Sentinel.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		targetPath[targetDirectoryLength] = L'\0';

		// The tree: a file and a junction to the second test directory.
		size_t treeLength = isMade ? FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target") : 0;
		isMade = treeLength != 0 && FlApplicationDataUtMakeFile(path, treeLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t junctionLength = isMade ? FlApplicationDataUtAppendPathComponent(path, treeLength, L"Junction") : 0;
		isMade = junctionLength != 0 && FlApplicationDataUtCreateJunction(path, targetPath);
		if (treeLength != 0)
		{
			path[treeLength] = L'\0';
		}
		FL_UT_CHECK(isMade, "ListDirectoryJunction_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(treeLength, path, TRUE, path, treeLength, treeEntries, sizeof(treeEntries) / sizeof(treeEntries[0])), "ListDirectoryJunction_NotFollowed");
		}

		// A junction as the directory to list.
		path[directoryLength] = L'\0';
		size_t rootJunctionLength = isMade ? FlApplicationDataUtAppendPathComponent(path, directoryLength, L"RootJunction") : 0;
		int isRootMade = rootJunctionLength != 0 && FlApplicationDataUtCreateJunction(path, targetPath);
		FL_UT_CHECK(isRootMade, "ListDirectoryJunction_RootMake");
		if (isRootMade)
		{
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(rootJunctionLength, path, TRUE, path, rootJunctionLength, linkTargetEntries, sizeof(linkTargetEntries) / sizeof(linkTargetEntries[0])), "ListDirectoryJunction_Root");
		}
	}
	if (directoryLength != 0)
	{
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryJunction_Clean");
	}
	if (targetDirectoryLength != 0)
	{
		FL_UT_CHECK(FlApplicationDataUtHasEntryCount(targetPath, targetDirectoryLength, FL_APPLICATION_DATA_UT_LINK_TARGET_ENTRY_COUNT), "ListDirectoryJunction_TargetKept");
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(targetPath, targetDirectoryLength), "ListDirectoryJunction_CleanTarget");
	}
	free(path);
	free(targetPath);
}

// The root directory of the volume of the directory for temporary files is listed, with and without
// the extended-length prefix. The paths of its entries hold one path separator after the drive,
// and the directory for temporary files is in a directory that the list holds.
static void FlApplicationDataUtListDirectoryVolumeRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* temporaryPath = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* longPath = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(temporaryPath != NULL && longPath != NULL, "ListDirectoryVolumeRoot_Allocate");
	if (temporaryPath != NULL && longPath != NULL)
	{
		// The first name of the long form of the path of the directory for temporary files, such as
		// "Users" in "C:\Users\...\Temp\".
		DWORD temporaryPathLength = GetTempPathW(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, temporaryPath);
		DWORD longPathLength = (temporaryPathLength != 0 && temporaryPathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH) ? GetLongPathNameW(temporaryPath, longPath, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH) : 0;
		size_t firstNameEnd = FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH;
		while (firstNameEnd < longPathLength && longPath[firstNameEnd] != L'\\')
		{
			firstNameEnd++;
		}
		int isDrivePath = longPathLength > FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH && longPathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH && longPath[1] == L':' && longPath[2] == L'\\' && firstNameEnd > FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH && firstNameEnd < longPathLength;
		FL_UT_CHECK(isDrivePath, "ListDirectoryVolumeRoot_TemporaryPath");
		if (isDrivePath)
		{
			size_t firstNameLength = firstNameEnd - FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH;
			memcpy(temporaryPath, longPath + FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH, firstNameLength * sizeof(WCHAR));
			temporaryPath[firstNameLength] = L'\0';

			WCHAR rootPath[] = L"C:\\";
			WCHAR prefixedRootPath[] = L"\\\\?\\C:\\";
			WCHAR basePath[] = L"\\\\?\\C:";
			rootPath[0] = longPath[0];
			prefixedRootPath[FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH] = longPath[0];
			basePath[FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH] = longPath[0];
			size_t basePathLength = wcslen(basePath);

			FlDirectoryEntryList* list = NULL;
			size_t listSize = 0;
			HRESULT result = FlApplicationDataUtListDirectory(wcslen(rootPath), rootPath, FALSE, &list, &listSize);
			int isListValid = result == S_OK && FlApplicationDataUtIsListWellFormed(list, listSize, basePath, basePathLength) && FlApplicationDataUtIsListOrdered(list, basePathLength);
			size_t firstNameIndex = isListValid ? FlApplicationDataUtFindListEntry(list, basePathLength, temporaryPath) : FL_APPLICATION_DATA_UT_NOT_IN_LIST;
			FL_UT_CHECK(isListValid && firstNameIndex != FL_APPLICATION_DATA_UT_NOT_IN_LIST && list->entryList[firstNameIndex].isDirectory == TRUE, "ListDirectoryVolumeRoot_Plain");
			free(list);

			list = NULL;
			result = FlApplicationDataUtListDirectory(wcslen(prefixedRootPath), prefixedRootPath, FALSE, &list, &listSize);
			isListValid = result == S_OK && FlApplicationDataUtIsListWellFormed(list, listSize, basePath, basePathLength) && FlApplicationDataUtIsListOrdered(list, basePathLength);
			firstNameIndex = isListValid ? FlApplicationDataUtFindListEntry(list, basePathLength, temporaryPath) : FL_APPLICATION_DATA_UT_NOT_IN_LIST;
			FL_UT_CHECK(isListValid && firstNameIndex != FL_APPLICATION_DATA_UT_NOT_IN_LIST && list->entryList[firstNameIndex].isDirectory == TRUE, "ListDirectoryVolumeRoot_Prefixed");
			free(list);
		}
	}
	free(temporaryPath);
	free(longPath);
}

// A buffer of exactly the size of the list and a larger one receive the same list, and nothing is
// written after it. A buffer that is one byte too small, or only large enough for the
// FlDirectoryEntryList structure, is rejected with the required size and nothing written after it.
static void FlApplicationDataUtListDirectoryBufferSizes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryBufferSizes_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListBufferSizes", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryBufferSizes_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeSmallTree(path, directoryLength, L"Target");
		size_t requiredSize = 0;
		size_t directEntriesSize = 0;
		int isQueried = targetLength != 0 &&
			FlApplicationDataUtQueryListSize(targetLength, path, TRUE, &requiredSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) &&
			FlApplicationDataUtQueryListSize(targetLength, path, FALSE, &directEntriesSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
		FL_UT_CHECK(isQueried && directEntriesSize > sizeof(FlDirectoryEntryList) && requiredSize > directEntriesSize, "ListDirectoryBufferSizes_Query");

		size_t bufferSize = requiredSize + FL_APPLICATION_DATA_UT_LIST_EXTRA_SIZE + FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE;
		uint8_t* buffer = isQueried ? FlApplicationDataUtAllocateByteBuffer(bufferSize) : NULL;
		FlDirectoryEntryList* list = (FlDirectoryEntryList*)(void*)buffer;
		if (buffer != NULL)
		{
			size_t listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf16(targetLength, path, TRUE, requiredSize, list, &listSize) == S_OK && listSize == requiredSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + requiredSize, bufferSize - requiredSize) &&
				FlApplicationDataUtIsExpectedList(list, listSize, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT), "ListDirectoryBufferSizes_Exact");

			memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, bufferSize);
			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf16(targetLength, path, TRUE, requiredSize + FL_APPLICATION_DATA_UT_LIST_EXTRA_SIZE, list, &listSize) == S_OK && listSize == requiredSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + requiredSize, bufferSize - requiredSize) &&
				FlApplicationDataUtIsExpectedList(list, listSize, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT), "ListDirectoryBufferSizes_Larger");

			memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, bufferSize);
			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf16(targetLength, path, TRUE, requiredSize - 1, list, &listSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && listSize == requiredSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + requiredSize - 1, bufferSize - (requiredSize - 1)), "ListDirectoryBufferSizes_OneByteTooSmall");

			memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, bufferSize);
			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf16(targetLength, path, TRUE, sizeof(FlDirectoryEntryList), list, &listSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && listSize == requiredSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + sizeof(FlDirectoryEntryList), bufferSize - sizeof(FlDirectoryEntryList)), "ListDirectoryBufferSizes_StructureOnly");

			// The list that is not recursive fits in the buffer of the recursive one.
			memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, bufferSize);
			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf16(targetLength, path, FALSE, requiredSize, list, &listSize) == S_OK && listSize == directEntriesSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + directEntriesSize, bufferSize - directEntriesSize) &&
				FlApplicationDataUtIsExpectedList(list, listSize, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRY_COUNT), "ListDirectoryBufferSizes_NotRecursive");
			free(buffer);
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryBufferSizes_Clean");
	}
	free(path);
}

// While a subdirectory can not be opened, here because it is open without sharing, a recursive list
// fails with the error of the system and reports the size 0, and a list that is not recursive still
// holds the subdirectory. When the subdirectory is closed, the recursive list succeeds.
static void FlApplicationDataUtListDirectorySubdirectoryOpenFails(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectorySubdirectoryOpenFails_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListOpenFails", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectorySubdirectoryOpenFails_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeSmallTree(path, directoryLength, L"Target");
		size_t subdirectoryLength = (targetLength != 0) ? FlApplicationDataUtAppendPathComponent(path, targetLength, L"Sub") : 0;
		HANDLE subdirectory = (subdirectoryLength != 0) ? CreateFileW(path, FILE_LIST_DIRECTORY | SYNCHRONIZE, 0, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL) : INVALID_HANDLE_VALUE;
		if (targetLength != 0)
		{
			path[targetLength] = L'\0';
		}
		FL_UT_CHECK(subdirectory != INVALID_HANDLE_VALUE, "ListDirectorySubdirectoryOpenFails_Open");
		if (subdirectory != INVALID_HANDLE_VALUE)
		{
			size_t listSize = 0;
			FL_UT_CHECK(FlApplicationDataUtQueryListSize(targetLength, path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) && listSize == 0, "ListDirectorySubdirectoryOpenFails_Recursive");
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(targetLength, path, FALSE, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRY_COUNT), "ListDirectorySubdirectoryOpenFails_NotRecursive");
			FL_UT_CHECK(CloseHandle(subdirectory), "ListDirectorySubdirectoryOpenFails_Close");
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(targetLength, path, TRUE, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT), "ListDirectorySubdirectoryOpenFails_Closed");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectorySubdirectoryOpenFails_Clean");
	}
	free(path);
}

// A directory that does not exist, or whose parent directory does not exist, is reported, and the
// size is 0.
static void FlApplicationDataUtListDirectoryNotFound(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryNotFound_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListNotFound", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryNotFound_Directory");
	if (directoryLength != 0)
	{
		size_t listSize = 0;
		size_t pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"Missing");
		FL_UT_CHECK(pathLength != 0 && FlApplicationDataUtQueryListSize(pathLength, path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) && listSize == 0, "ListDirectoryNotFound_Missing");
		pathLength = FlApplicationDataUtAppendPathComponent(path, directoryLength, L"MissingParent\\Missing");
		FL_UT_CHECK(pathLength != 0 && FlApplicationDataUtQueryListSize(pathLength, path, FALSE, &listSize) == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) && listSize == 0, "ListDirectoryNotFound_MissingParent");
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryNotFound_Clean");
	}
	free(path);
}

// A path that names a file is not accepted, and the size is 0.
static void FlApplicationDataUtListDirectoryNotDirectory(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryNotDirectory_Allocate");
	size_t directoryLength = (path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListNotDirectory", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryNotDirectory_Directory");
	if (directoryLength != 0)
	{
		int isMade = FlApplicationDataUtMakeFile(path, directoryLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t pathLength = isMade ? FlApplicationDataUtAppendPathComponent(path, directoryLength, L"File.bin") : 0;
		FL_UT_CHECK(pathLength != 0, "ListDirectoryNotDirectory_Make");
		if (pathLength != 0)
		{
			size_t listSize = 0;
			FL_UT_CHECK(FlApplicationDataUtQueryListSize(pathLength, path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_DIRECTORY) && listSize == 0, "ListDirectoryNotDirectory_Recursive");
			FL_UT_CHECK(FlApplicationDataUtQueryListSize(pathLength, path, FALSE, &listSize) == HRESULT_FROM_WIN32(ERROR_DIRECTORY) && listSize == 0, "ListDirectoryNotDirectory");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryNotDirectory_Clean");
	}
	free(path);
}

// A path in the namespace of named pipes, which is not on a disk, is not accepted.
static void FlApplicationDataUtListDirectoryNotDisk(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryNotDisk_Allocate");
	if (path != NULL)
	{
		size_t directoryLength = wcslen(FL_APPLICATION_DATA_UT_PIPE_DIRECTORY);
		memcpy(path, FL_APPLICATION_DATA_UT_PIPE_DIRECTORY, directoryLength * sizeof(WCHAR));
		size_t pathLength = FlApplicationDataUtAppendUniqueName(path, directoryLength, L"ListPipe");
		HANDLE pipe = (pathLength != 0) ? CreateNamedPipeW(path, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 0, 0, NULL) : INVALID_HANDLE_VALUE;
		FL_UT_CHECK(pipe != INVALID_HANDLE_VALUE, "ListDirectoryNotDisk_CreatePipe");
		if (pipe != INVALID_HANDLE_VALUE)
		{
			// "\\.\pipe\..." is in the device namespace, and "\\?\pipe\..." has no volume root.
			size_t listSize = 0;
			FL_UT_CHECK(FlApplicationDataUtQueryListSize(pathLength, path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) && listSize == 0, "ListDirectoryNotDisk_DeviceNamespace");
			path[2] = L'?';
			FL_UT_CHECK(FlApplicationDataUtQueryListSize(pathLength, path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) && listSize == 0, "ListDirectoryNotDisk_Prefixed");
			FL_UT_CHECK(CloseHandle(pipe), "ListDirectoryNotDisk_ClosePipe");
		}
	}
	free(path);
}

// A path with a volume root that can not be normalized, because its ".." components lead above the
// root directory of the volume, or that is in the device namespace, is rejected. Relative paths
// are tested by FlApplicationDataUtListDirectoryRelative.
static void FlApplicationDataUtListDirectoryNotFullyQualified(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR escapingPath[] = L"C:\\..\\FlApplicationDataUtList";
	WCHAR devicePath[] = L"\\\\.\\C:\\FlApplicationDataUtList";
	size_t listSize = 0;

	FL_UT_CHECK(FlApplicationDataUtQueryListSize(wcslen(escapingPath), escapingPath, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) && listSize == 0, "ListDirectoryNotFullyQualified_Escaping");
	FL_UT_CHECK(FlApplicationDataUtQueryListSize(wcslen(devicePath), devicePath, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) && listSize == 0, "ListDirectoryNotFullyQualified_DeviceNamespace");
}

// A path that is longer than any path can be, as it is given or with the extended-length prefix
// that is added to it, is rejected, and the size is 0.
static void FlApplicationDataUtListDirectoryPathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryPathTooLong_Allocate");
	if (path != NULL)
	{
		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = L'C';
		path[pathLength++] = L':';
		while (pathLength != FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? L'\\' : L'a';
			pathLength++;
		}

		// One character more than the longest path, and the longest path, which no longer is one
		// with the prefix.
		size_t listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlListDirectoryUtf16(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path, TRUE, 0, NULL, &listSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) && listSize == 0, "ListDirectoryPathTooLong_Given");
		listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlListDirectoryUtf16(FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH, path, TRUE, 0, NULL, &listSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) && listSize == 0, "ListDirectoryPathTooLong_Prefixed");
	}
	free(path);
}

// Invalid arguments are rejected, and the size is 0 whenever it can be written.
static void FlApplicationDataUtListDirectoryInvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR path[] = L"C:\\FlUt\\Directory";
	static const WCHAR pathWithNullCharacter[] = L"C:\\FlUt\0Directory";
	size_t pathLength = (sizeof(path) / sizeof(path[0])) - 1;
	size_t listStorage[FL_APPLICATION_DATA_UT_LIST_STORAGE_COUNT];
	FlDirectoryEntryList* list = (FlDirectoryEntryList*)(void*)listStorage;
	FlDirectoryEntryList* misalignedList = (FlDirectoryEntryList*)(void*)((uint8_t*)listStorage + 1);
	size_t listSize = 0;

	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf16(pathLength, NULL, TRUE, 0, NULL, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryInvalid_NullPath");
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf16(0, path, TRUE, 0, NULL, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryInvalid_EmptyPath");
	FL_UT_CHECK(FlListDirectoryUtf16(pathLength, path, TRUE, 0, NULL, NULL) == E_INVALIDARG, "ListDirectoryInvalid_NullSize");
	FL_UT_CHECK(FlListDirectoryUtf16(0, NULL, TRUE, sizeof(listStorage), NULL, NULL) == E_INVALIDARG, "ListDirectoryInvalid_AllNull");

	// A buffer that is NULL or not aligned for a size that is not 0.
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf16(pathLength, path, TRUE, sizeof(listStorage), NULL, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryInvalid_NullBuffer");
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf16(pathLength, path, TRUE, sizeof(listStorage) - 1, misalignedList, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryInvalid_MisalignedBuffer");

	// A null character inside the path, and the terminating null character counted into the length.
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf16((sizeof(pathWithNullCharacter) / sizeof(pathWithNullCharacter[0])) - 1, pathWithNullCharacter, TRUE, sizeof(listStorage), list, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryInvalid_NullCharacter");
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf16(pathLength + 1, path, TRUE, sizeof(listStorage), list, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryInvalid_CountedTerminator");
}

// ============================================================================
// FlListDirectoryUtf8
// ============================================================================

// Number of entries of the tree of the UTF-8 tree test that are directly in the tree.
#define FL_APPLICATION_DATA_UT_UTF8_TREE_DIRECT_ENTRY_COUNT 6

// Length in WCHARs of the names of the directories of the long UTF-8 path test, each of which takes
// three times as many bytes in UTF-8.
#define FL_APPLICATION_DATA_UT_LONG_UTF8_NAME_LENGTH 200

// A character that takes three bytes in UTF-8: U+6587.
#define FL_APPLICATION_DATA_UT_THREE_BYTE_CHARACTER ((WCHAR)0x6587)

// Size in bytes of the buffer that the unpaired surrogate test gives, which is larger than its lists.
#define FL_APPLICATION_DATA_UT_LIST_BUFFER_SIZE 4096

// The extended-length prefix in UTF-8.
static const char FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_UTF8[] = "\\\\?\\";

// The UTF-8 form of FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, written out byte by byte: U+00E4 is
// C3 A4, U+20AC is E2 82 AC and U+1F600 is F0 9F 98 80.
static const char FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME_UTF8[] = "Utf8_\xC3\xA4\xE2\x82\xAC\xF0\x9F\x98\x80.bin";

// A directory name with the characters of FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, and the path of
// the file "Inner.bin" in that directory relative to the directory that holds it.
static const WCHAR FL_APPLICATION_DATA_UT_NON_ASCII_DIRECTORY_NAME[] = { L'D', L'i', L'r', L'_', 0x00E4, 0x20AC, 0xD83D, 0xDE00, L'\0' };
static const WCHAR FL_APPLICATION_DATA_UT_NON_ASCII_INNER_FILE_PATH[] = { L'D', L'i', L'r', L'_', 0x00E4, 0x20AC, 0xD83D, 0xDE00, L'\\', L'I', L'n', L'n', L'e', L'r', L'.', L'b', L'i', L'n', L'\0' };

// Names that are not valid UTF-16, which the file system accepts: a lone high surrogate followed by
// another character, a lone low surrogate, and a high surrogate at the end of the name.
static const WCHAR FL_APPLICATION_DATA_UT_HIGH_SURROGATE_FILE_NAME[] = { L'H', L'i', L'g', L'h', 0xD800, L'.', L'b', L'i', L'n', L'\0' };
static const WCHAR FL_APPLICATION_DATA_UT_LOW_SURROGATE_FILE_NAME[] = { L'L', L'o', L'w', 0xDC00, L'.', L'b', L'i', L'n', L'\0' };
static const WCHAR FL_APPLICATION_DATA_UT_SURROGATE_DIRECTORY_NAME[] = { L'D', L'i', L'r', L'_', 0xDBFF, L'\0' };

/*
	Queries the size of the list of the directory whose UTF-8 path is the pathLength bytes at path
	with FlListDirectoryUtf8. The byte at path[pathLength], which must be writable, is replaced with
	a letter during the call, so the function lists a directory of another name if it reads the path
	past its length. Writes the size that the function reports to listSize and returns its result.
*/
static HRESULT FlApplicationDataUtQueryListSizeUtf8(size_t pathLength, char* path, BOOL recursive, size_t* listSize)
{
	char endCharacter = path[pathLength];
	path[pathLength] = 'x';
	*listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	HRESULT result = FlListDirectoryUtf8(pathLength, path, recursive, 0, NULL, listSize);
	path[pathLength] = endCharacter;
	return result;
}

/*
	Lists the directory whose UTF-8 path is the pathLength bytes at path with FlListDirectoryUtf8,
	in the same way as FlApplicationDataUtListDirectory lists a directory with FlListDirectoryUtf16:
	into a buffer of exactly the size that is queried, followed by FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE
	bytes of the byte sentinel, with the byte at path[pathLength] replaced with a letter during the
	calls, and again if the list grew in between. On S_OK, writes the buffer, which the caller frees,
	to list and the size of the list to listSize. Returns E_UNEXPECTED if the function succeeded but
	wrote past the size that it reported. Otherwise writes NULL and 0 and returns the result of the
	function.
*/
static HRESULT FlApplicationDataUtListDirectoryUtf8(size_t pathLength, char* path, BOOL recursive, FlDirectoryEntryListUtf8** list, size_t* listSize)
{
	*list = NULL;
	*listSize = 0;
	size_t requiredSize = 0;
	HRESULT result = FlApplicationDataUtQueryListSizeUtf8(pathLength, path, recursive, &requiredSize);

	char endCharacter = path[pathLength];
	path[pathLength] = 'x';
	for (size_t attempt = 0; result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && attempt < FL_APPLICATION_DATA_UT_LIST_ATTEMPT_COUNT; attempt++)
	{
		size_t bufferSize = requiredSize;
		uint8_t* buffer = (bufferSize <= SIZE_MAX - FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE) ? FlApplicationDataUtAllocateByteBuffer(bufferSize + FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE) : NULL;
		if (buffer == NULL)
		{
			result = E_OUTOFMEMORY;
		}
		else
		{
			result = FlListDirectoryUtf8(pathLength, path, recursive, bufferSize, (FlDirectoryEntryListUtf8*)(void*)buffer, &requiredSize);
			if (result == S_OK && (requiredSize > bufferSize || !FlApplicationDataUtIsByteBufferUnwritten(buffer + requiredSize, bufferSize + FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE - requiredSize)))
			{
				result = E_UNEXPECTED;
			}
			if (result == S_OK)
			{
				*list = (FlDirectoryEntryListUtf8*)(void*)buffer;
				*listSize = requiredSize;
			}
			else
			{
				free(buffer);
			}
		}
	}
	path[pathLength] = endCharacter;
	return result;
}

/*
	Returns 1 when the list of listSize bytes at list, which FlListDirectoryUtf8 wrote for the
	directory whose UTF-8 path with the extended-length prefix is the basePathLength bytes at
	basePath, is well formed: the entries lie inside the list, every isDirectory is exactly TRUE or
	FALSE, and every path lies inside the list after the entries and is the path of the directory, a
	path separator and a relative path of names that are not empty and hold no path separator other
	than "\" and no null character. Together the paths fill the rest of the list.
*/
static int FlApplicationDataUtIsUtf8ListWellFormed(const FlDirectoryEntryListUtf8* list, size_t listSize, const char* basePath, size_t basePathLength)
{
	size_t headerSize = offsetof(FlDirectoryEntryListUtf8, entryList);
	if (listSize < headerSize || list->entryCount > (listSize - headerSize) / sizeof(FlDirectoryEntryUtf8))
	{
		return 0;
	}

	const char* pathsBegin = (const char*)list + headerSize + (list->entryCount * sizeof(FlDirectoryEntryUtf8));
	const char* listEnd = (const char*)list + listSize;
	size_t pathsSize = 0;
	for (size_t i = 0; i < list->entryCount; i++)
	{
		const FlDirectoryEntryUtf8* entry = &list->entryList[i];
		if (entry->isDirectory != TRUE && entry->isDirectory != FALSE)
		{
			return 0;
		}
		if (entry->path < pathsBegin || entry->path > listEnd || entry->pathLength > (size_t)(listEnd - entry->path))
		{
			return 0;
		}
		if (entry->pathLength <= basePathLength + 1 || memcmp(entry->path, basePath, basePathLength) != 0 || entry->path[basePathLength] != '\\')
		{
			return 0;
		}

		char previousCharacter = '\\';
		for (size_t j = basePathLength + 1; j < entry->pathLength; j++)
		{
			char character = entry->path[j];
			if (character == '\0' || character == '/' || (character == '\\' && previousCharacter == '\\'))
			{
				return 0;
			}
			previousCharacter = character;
		}
		if (previousCharacter == '\\')
		{
			return 0;
		}
		pathsSize += entry->pathLength;
	}
	return pathsSize == (size_t)(listEnd - pathsBegin);
}

/*
	Returns 1 when the list of listSize bytes at list, which FlListDirectoryUtf8 wrote, is the UTF-8
	form of utf16List, which FlListDirectoryUtf16 wrote for the same directory: both lists have the
	same number of entries, the entries of list lie inside it, and every path lies inside the list
	after the entries, together filling the rest of it. Every entry has the isDirectory of the entry
	of utf16List at its index, which is exactly TRUE or FALSE, and a path that is the UTF-8 form of the
	path of that entry, computed with WideCharToMultiByte, without the library. convertedPath is a
	UTF-8 buffer.
*/
static int FlApplicationDataUtIsUtf8ListOfUtf16List(const FlDirectoryEntryListUtf8* list, size_t listSize, const FlDirectoryEntryList* utf16List, char* convertedPath)
{
	size_t headerSize = offsetof(FlDirectoryEntryListUtf8, entryList);
	if (listSize < headerSize || list->entryCount != utf16List->entryCount || list->entryCount > (listSize - headerSize) / sizeof(FlDirectoryEntryUtf8))
	{
		return 0;
	}

	const char* pathsBegin = (const char*)list + headerSize + (list->entryCount * sizeof(FlDirectoryEntryUtf8));
	const char* listEnd = (const char*)list + listSize;
	size_t pathsSize = 0;
	for (size_t i = 0; i < list->entryCount; i++)
	{
		const FlDirectoryEntryUtf8* entry = &list->entryList[i];
		const FlDirectoryEntry* utf16Entry = &utf16List->entryList[i];
		if ((entry->isDirectory != TRUE && entry->isDirectory != FALSE) || entry->isDirectory != utf16Entry->isDirectory)
		{
			return 0;
		}
		if (entry->path < pathsBegin || entry->path > listEnd || entry->pathLength > (size_t)(listEnd - entry->path))
		{
			return 0;
		}

		// WC_ERR_INVALID_CHARS fails the conversion of a path that is not valid UTF-16 instead of
		// replacing its unpaired surrogates.
		int convertedLength = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, utf16Entry->path, (int)utf16Entry->pathLength, convertedPath, FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE, NULL, NULL);
		if (convertedLength <= 0 || (size_t)convertedLength != entry->pathLength || memcmp(entry->path, convertedPath, entry->pathLength) != 0)
		{
			return 0;
		}
		pathsSize += entry->pathLength;
	}
	return pathsSize == (size_t)(listEnd - pathsBegin);
}

/*
	Lists a directory with FlListDirectoryUtf16 through its path with the extended-length prefix,
	which is the first directoryLength WCHARs of path, and with FlListDirectoryUtf8 through its UTF-8
	path, which is the utf8PathLength bytes at utf8Path. Both paths must be writable. Returns 1 if
	both succeed, the UTF-16 list is well formed and ordered and, when expected is not NULL, holds
	exactly the expectedCount entries of expected, and the UTF-8 list is its UTF-8 form. When
	longestPathLength is not NULL, the length in bytes of the longest path of the UTF-8 list is
	written to it, or 0 if the function does not return 1.
*/
static int FlApplicationDataUtIsUtf8ListAsExpected(size_t utf8PathLength, char* utf8Path, WCHAR* path, size_t directoryLength, BOOL recursive, const FlApplicationDataUtExpectedEntry* expected, size_t expectedCount, size_t* longestPathLength)
{
	FlDirectoryEntryList* utf16List = NULL;
	FlDirectoryEntryListUtf8* list = NULL;
	size_t utf16ListSize = 0;
	size_t listSize = 0;
	char* convertedPath = FlApplicationDataUtAllocateUtf8Buffer();
	int isExpected = convertedPath != NULL &&
		FlApplicationDataUtListDirectory(directoryLength, path, recursive, &utf16List, &utf16ListSize) == S_OK &&
		FlApplicationDataUtIsListWellFormed(utf16List, utf16ListSize, path, directoryLength) &&
		FlApplicationDataUtIsListOrdered(utf16List, directoryLength) &&
		(expected == NULL || FlApplicationDataUtHasExactEntries(utf16List, directoryLength, expected, expectedCount)) &&
		FlApplicationDataUtListDirectoryUtf8(utf8PathLength, utf8Path, recursive, &list, &listSize) == S_OK &&
		FlApplicationDataUtIsUtf8ListOfUtf16List(list, listSize, utf16List, convertedPath);

	if (longestPathLength != NULL)
	{
		*longestPathLength = 0;
		for (size_t i = 0; isExpected && i < list->entryCount; i++)
		{
			if (list->entryList[i].pathLength > *longestPathLength)
			{
				*longestPathLength = list->entryList[i].pathLength;
			}
		}
	}
	free(utf16List);
	free(list);
	free(convertedPath);
	return isExpected;
}

// The list of an empty directory is only the FlDirectoryEntryListUtf8 structure, whose size the
// query reports.
static void FlApplicationDataUtListDirectoryUtf8Empty(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "ListDirectoryUtf8Empty_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8Empty", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8Empty_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		size_t utf8PathLength = (targetLength != 0) ? FlApplicationDataUtConvertPathToUtf8(targetLength, path, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "ListDirectoryUtf8Empty_Make");
		if (utf8PathLength != 0)
		{
			size_t listStorage[FL_APPLICATION_DATA_UT_LIST_STORAGE_COUNT];
			FlDirectoryEntryListUtf8* list = (FlDirectoryEntryListUtf8*)(void*)listStorage;
			size_t listSize = 0;

			FL_UT_CHECK(FlApplicationDataUtQueryListSizeUtf8(utf8PathLength, utf8Path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && listSize == sizeof(FlDirectoryEntryListUtf8), "ListDirectoryUtf8Empty_Query");

			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf8(utf8PathLength, utf8Path, TRUE, sizeof(FlDirectoryEntryListUtf8), list, &listSize) == S_OK && listSize == sizeof(FlDirectoryEntryListUtf8) && list->entryCount == 0, "ListDirectoryUtf8Empty");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8Empty_Clean");
	}
	free(path);
	free(utf8Path);
}

// A tree whose own name and whose entries have names with characters that take two, three and four
// bytes in UTF-8, the replacement character U+FFFD, and names that only a path with the
// extended-length prefix names exactly, is listed through its UTF-8 path without the prefix into the
// UTF-8 form of its UTF-16 list, recursively and not, and the path of the file whose name is not
// ASCII holds the UTF-8 bytes of that name.
static void FlApplicationDataUtListDirectoryUtf8Tree(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlApplicationDataUtExpectedEntry expectedEntries[] =
	{
		{ L"File.bin", FALSE },
		{ FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, FALSE },
		{ FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME, FALSE },
		{ L"CON", FALSE },
		{ L"Period.", FALSE },
		{ FL_APPLICATION_DATA_UT_NON_ASCII_DIRECTORY_NAME, TRUE },
		{ FL_APPLICATION_DATA_UT_NON_ASCII_INNER_FILE_PATH, FALSE }
	};
	size_t expectedCount = sizeof(expectedEntries) / sizeof(expectedEntries[0]);

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	char* expectedPath = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL && expectedPath != NULL, "ListDirectoryUtf8Tree_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL && expectedPath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8Tree", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8Tree_Directory");
	if (directoryLength != 0)
	{
		size_t treeLength = FlApplicationDataUtMakeDirectory(path, directoryLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME);
		int isMade = treeLength != 0 &&
			FlApplicationDataUtMakeFile(path, treeLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, treeLength, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, treeLength, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, treeLength, L"CON", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, treeLength, L"Period.", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t innerLength = isMade ? FlApplicationDataUtMakeDirectory(path, treeLength, FL_APPLICATION_DATA_UT_NON_ASCII_DIRECTORY_NAME) : 0;
		isMade = innerLength != 0 && FlApplicationDataUtMakeFile(path, innerLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		if (treeLength != 0)
		{
			path[treeLength] = L'\0';
		}
		size_t utf8PathLength = isMade ? FlApplicationDataUtConvertPathToUtf8(treeLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "ListDirectoryUtf8Tree_Make");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, treeLength, TRUE, expectedEntries, expectedCount, NULL), "ListDirectoryUtf8Tree");
			FL_UT_CHECK(FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, treeLength, FL_APPLICATION_DATA_UT_OTHER_TRUE_VALUE, expectedEntries, expectedCount, NULL), "ListDirectoryUtf8Tree_OtherTrueValue");
			FL_UT_CHECK(FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, treeLength, FALSE, expectedEntries, FL_APPLICATION_DATA_UT_UTF8_TREE_DIRECT_ENTRY_COUNT, NULL), "ListDirectoryUtf8Tree_NotRecursive");

			// The expected path of the file whose name is not ASCII: the prefix, the path of the tree,
			// a path separator and the bytes of the name.
			size_t prefixLength = strlen(FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_UTF8);
			size_t nameLength = strlen(FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME_UTF8);
			size_t expectedLength = prefixLength + utf8PathLength + 1 + nameLength;
			memcpy(expectedPath, FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_UTF8, prefixLength);
			memcpy(expectedPath + prefixLength, utf8Path, utf8PathLength);
			expectedPath[prefixLength + utf8PathLength] = '\\';
			memcpy(expectedPath + prefixLength + utf8PathLength + 1, FL_APPLICATION_DATA_UT_NON_ASCII_FILE_NAME_UTF8, nameLength);

			FlDirectoryEntryListUtf8* list = NULL;
			size_t listSize = 0;
			HRESULT result = FlApplicationDataUtListDirectoryUtf8(utf8PathLength, utf8Path, FALSE, &list, &listSize);
			size_t foundCount = 0;
			for (size_t i = 0; result == S_OK && i < list->entryCount; i++)
			{
				const FlDirectoryEntryUtf8* entry = &list->entryList[i];
				if (entry->pathLength == expectedLength && memcmp(entry->path, expectedPath, expectedLength) == 0 && entry->isDirectory == FALSE)
				{
					foundCount++;
				}
			}
			FL_UT_CHECK(result == S_OK && foundCount == 1, "ListDirectoryUtf8Tree_Bytes");
			free(list);
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8Tree_Clean");
	}
	free(path);
	free(utf8Path);
	free(expectedPath);
}

// A chain of directories whose names take three bytes for each character in UTF-8 is listed
// completely, although the UTF-8 path of its deepest directory is longer than the longest UTF-16
// path, because the length limit applies to the UTF-16 form of a path, which is far below it here.
static void FlApplicationDataUtListDirectoryUtf8LongUtf8Path(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "ListDirectoryUtf8LongUtf8Path_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8LongPath", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8LongUtf8Path_Directory");
	if (directoryLength != 0)
	{
		// Directories are added until the UTF-8 path of the deepest one is longer than the longest
		// UTF-16 path.
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		size_t deepestLength = targetLength;
		int isMade = targetLength != 0;
		while (isMade && (size_t)WideCharToMultiByte(CP_UTF8, 0, path, (int)deepestLength, NULL, 0, NULL, NULL) <= FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH)
		{
			size_t nextLength = FlApplicationDataUtAppendLetterName(path, deepestLength, FL_APPLICATION_DATA_UT_LONG_UTF8_NAME_LENGTH, FL_APPLICATION_DATA_UT_THREE_BYTE_CHARACTER);
			isMade = nextLength != 0 && CreateDirectoryW(path, NULL);
			if (isMade)
			{
				deepestLength = nextLength;
			}
		}
		size_t deepestUtf8Length = isMade ? (size_t)WideCharToMultiByte(CP_UTF8, 0, path, (int)deepestLength, NULL, 0, NULL, NULL) : 0;
		if (targetLength != 0)
		{
			path[targetLength] = L'\0';
		}
		size_t utf8PathLength = isMade ? FlApplicationDataUtConvertPathToUtf8(targetLength, path, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0 && deepestUtf8Length > FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH && deepestLength < FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH / 2, "ListDirectoryUtf8LongUtf8Path_Make");
		if (utf8PathLength != 0)
		{
			size_t longestPathLength = 0;
			FL_UT_CHECK(FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, targetLength, TRUE, NULL, 0, &longestPathLength) && longestPathLength == deepestUtf8Length, "ListDirectoryUtf8LongUtf8Path");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8LongUtf8Path_Clean");
	}
	free(path);
	free(utf8Path);
}

// A chain of directories whose deepest directory has a path as long as the system accepts is
// listed completely through the UTF-8 path of the chain.
static void FlApplicationDataUtListDirectoryUtf8LongestPath(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "ListDirectoryUtf8LongestPath_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8Longest", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8LongestPath_Directory");
	if (directoryLength != 0)
	{
		size_t deepestLength = 0;
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		int isAtLimit = targetLength != 0 && FlApplicationDataUtMakeDeepestChain(path, targetLength, &deepestLength);
		// The path still holds the whole chain after the path of the tree, which removing the chain
		// needs, so the path of the tree is converted by its length.
		size_t deepestUtf8Length = isAtLimit ? (size_t)WideCharToMultiByte(CP_UTF8, 0, path, (int)deepestLength, NULL, 0, NULL, NULL) : 0;
		size_t utf8PathLength = (deepestUtf8Length != 0) ? FlApplicationDataUtConvertPathToUtf8(targetLength, path, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "ListDirectoryUtf8LongestPath_Make");
		if (utf8PathLength != 0)
		{
			size_t longestPathLength = 0;
			FL_UT_CHECK(FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, targetLength, TRUE, NULL, 0, &longestPathLength) && longestPathLength == deepestUtf8Length, "ListDirectoryUtf8LongestPath");
		}

		// The chain is removed from its deepest directory up, because a pattern for the entries of
		// the deepest directory would be longer than the system accepts.
		if (targetLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtRemoveDirectoryChain(path, directoryLength, (deepestLength != 0) ? deepestLength : targetLength), "ListDirectoryUtf8LongestPath_RemoveChain");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8LongestPath_Clean");
	}
	free(path);
	free(utf8Path);
}

// Names that are not valid UTF-16, a lone high surrogate, a lone low surrogate and a high
// surrogate at the end of a name, are listed by FlListDirectoryUtf16, but FlListDirectoryUtf8 fails
// for a list that would hold one, with the size 0, also when it is given a buffer. A list that is
// not recursive succeeds when such a name is only in a subdirectory.
static void FlApplicationDataUtListDirectoryUtf8UnpairedSurrogate(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlApplicationDataUtExpectedEntry targetEntries[] =
	{
		{ L"File.bin", FALSE },
		{ FL_APPLICATION_DATA_UT_HIGH_SURROGATE_FILE_NAME, FALSE },
		{ FL_APPLICATION_DATA_UT_LOW_SURROGATE_FILE_NAME, FALSE }
	};
	static const FlApplicationDataUtExpectedEntry nestedEntries[] =
	{
		{ L"File.bin", FALSE },
		{ L"Sub", TRUE }
	};

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	uint8_t* buffer = FlApplicationDataUtAllocateByteBuffer(FL_APPLICATION_DATA_UT_LIST_BUFFER_SIZE);
	FL_UT_CHECK(path != NULL && utf8Path != NULL && buffer != NULL, "ListDirectoryUtf8UnpairedSurrogate_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL && buffer != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8Surrogate", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8UnpairedSurrogate_Directory");
	if (directoryLength != 0)
	{
		// A file, and files whose names hold a lone high and a lone low surrogate.
		size_t targetLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Target");
		int isMade = targetLength != 0 &&
			FlApplicationDataUtMakeFile(path, targetLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, FL_APPLICATION_DATA_UT_HIGH_SURROGATE_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(path, targetLength, FL_APPLICATION_DATA_UT_LOW_SURROGATE_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t utf8PathLength = isMade ? FlApplicationDataUtConvertPathToUtf8(targetLength, path, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "ListDirectoryUtf8UnpairedSurrogate_Make");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(targetLength, path, FALSE, path, targetLength, targetEntries, sizeof(targetEntries) / sizeof(targetEntries[0])), "ListDirectoryUtf8UnpairedSurrogate_Utf16");

			size_t listSize = 0;
			FL_UT_CHECK(FlApplicationDataUtQueryListSizeUtf8(utf8PathLength, utf8Path, FALSE, &listSize) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) && listSize == 0, "ListDirectoryUtf8UnpairedSurrogate_Query");
			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf8(utf8PathLength, utf8Path, TRUE, FL_APPLICATION_DATA_UT_LIST_BUFFER_SIZE, (FlDirectoryEntryListUtf8*)(void*)buffer, &listSize) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) && listSize == 0, "ListDirectoryUtf8UnpairedSurrogate_Buffer");
		}

		// A file, and a subdirectory that holds a directory whose name ends with a high surrogate,
		// which holds a file.
		path[directoryLength] = L'\0';
		size_t nestedLength = FlApplicationDataUtMakeDirectory(path, directoryLength, L"Nested");
		isMade = nestedLength != 0 && FlApplicationDataUtMakeFile(path, nestedLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t subdirectoryLength = isMade ? FlApplicationDataUtMakeDirectory(path, nestedLength, L"Sub") : 0;
		size_t surrogateLength = (subdirectoryLength != 0) ? FlApplicationDataUtMakeDirectory(path, subdirectoryLength, FL_APPLICATION_DATA_UT_SURROGATE_DIRECTORY_NAME) : 0;
		isMade = surrogateLength != 0 && FlApplicationDataUtMakeFile(path, surrogateLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		if (nestedLength != 0)
		{
			path[nestedLength] = L'\0';
		}
		utf8PathLength = isMade ? FlApplicationDataUtConvertPathToUtf8(nestedLength, path, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "ListDirectoryUtf8UnpairedSurrogate_NestedMake");
		if (utf8PathLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, nestedLength, FALSE, nestedEntries, sizeof(nestedEntries) / sizeof(nestedEntries[0]), NULL), "ListDirectoryUtf8UnpairedSurrogate_NotRecursive");

			size_t listSize = 0;
			FL_UT_CHECK(FlApplicationDataUtQueryListSizeUtf8(utf8PathLength, utf8Path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) && listSize == 0, "ListDirectoryUtf8UnpairedSurrogate_Recursive");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8UnpairedSurrogate_Clean");
	}
	free(path);
	free(utf8Path);
	free(buffer);
}

// The UTF-8 path of the directory with forward slashes, without the extended-length prefix and with
// it, gives the same list, whose paths are built on the normalized path with the prefix.
static void FlApplicationDataUtListDirectoryUtf8PathForms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "ListDirectoryUtf8PathForms_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8PathForms", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8PathForms_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeSmallTree(path, directoryLength, L"Target");
		FL_UT_CHECK(targetLength != 0, "ListDirectoryUtf8PathForms_Make");
		if (targetLength != 0)
		{
			// Without the prefix.
			size_t utf8PathLength = FlApplicationDataUtConvertPathToUtf8(targetLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, utf8Path);
			FL_UT_CHECK(utf8PathLength != 0 && FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, targetLength, TRUE, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT, NULL), "ListDirectoryUtf8PathForms_Plain");

			// Forward slashes.
			for (size_t i = 0; i < utf8PathLength; i++)
			{
				if (utf8Path[i] == '\\')
				{
					utf8Path[i] = '/';
				}
			}
			FL_UT_CHECK(utf8PathLength != 0 && FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, targetLength, TRUE, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT, NULL), "ListDirectoryUtf8PathForms_ForwardSlashes");

			// With the prefix.
			utf8PathLength = FlApplicationDataUtConvertPathToUtf8(targetLength, path, utf8Path);
			FL_UT_CHECK(utf8PathLength != 0 && FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, targetLength, TRUE, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT, NULL), "ListDirectoryUtf8PathForms_Prefixed");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8PathForms_Clean");
	}
	free(path);
	free(utf8Path);
}

// The root directory of the volume of the directory for temporary files is listed through its UTF-8
// path, with and without the extended-length prefix. The paths of its entries hold one path
// separator after the drive, and the directory for temporary files is in a directory that the list
// holds.
static void FlApplicationDataUtListDirectoryUtf8VolumeRoot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* temporaryPath = FlApplicationDataUtAllocatePathBuffer();
	WCHAR* longPath = FlApplicationDataUtAllocatePathBuffer();
	char* firstName = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(temporaryPath != NULL && longPath != NULL && firstName != NULL, "ListDirectoryUtf8VolumeRoot_Allocate");
	if (temporaryPath != NULL && longPath != NULL && firstName != NULL)
	{
		// The UTF-8 form of the first name of the long form of the path of the directory for
		// temporary files, such as "Users" in "C:\Users\...\Temp\".
		DWORD temporaryPathLength = GetTempPathW(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, temporaryPath);
		DWORD longPathLength = (temporaryPathLength != 0 && temporaryPathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH) ? GetLongPathNameW(temporaryPath, longPath, FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH) : 0;
		size_t firstNameEnd = FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH;
		while (firstNameEnd < longPathLength && longPath[firstNameEnd] != L'\\')
		{
			firstNameEnd++;
		}
		int isDrivePath = longPathLength > FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH && longPathLength < FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH && longPath[0] < 0x80 && longPath[1] == L':' && longPath[2] == L'\\' && firstNameEnd > FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH && firstNameEnd < longPathLength;
		size_t firstNameLength = isDrivePath ? FlApplicationDataUtConvertPathToUtf8(firstNameEnd - FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH, longPath + FL_APPLICATION_DATA_UT_DRIVE_ROOT_LENGTH, firstName) : 0;
		FL_UT_CHECK(firstNameLength != 0, "ListDirectoryUtf8VolumeRoot_TemporaryPath");
		if (firstNameLength != 0)
		{
			char rootPath[] = "C:\\";
			char prefixedRootPath[] = "\\\\?\\C:\\";
			char basePath[] = "\\\\?\\C:";
			rootPath[0] = (char)longPath[0];
			prefixedRootPath[FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH] = (char)longPath[0];
			basePath[FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH] = (char)longPath[0];
			size_t basePathLength = strlen(basePath);
			static const char* const testNames[] = { "ListDirectoryUtf8VolumeRoot_Plain", "ListDirectoryUtf8VolumeRoot_Prefixed" };

			for (size_t i = 0; i < sizeof(testNames) / sizeof(testNames[0]); i++)
			{
				char* listedPath = (i == 0) ? rootPath : prefixedRootPath;
				FlDirectoryEntryListUtf8* list = NULL;
				size_t listSize = 0;
				HRESULT result = FlApplicationDataUtListDirectoryUtf8(strlen(listedPath), listedPath, FALSE, &list, &listSize);
				int isListValid = result == S_OK && FlApplicationDataUtIsUtf8ListWellFormed(list, listSize, basePath, basePathLength);
				size_t foundCount = 0;
				for (size_t j = 0; isListValid && j < list->entryCount; j++)
				{
					const FlDirectoryEntryUtf8* entry = &list->entryList[j];
					if (entry->pathLength == basePathLength + 1 + firstNameLength && memcmp(entry->path + basePathLength + 1, firstName, firstNameLength) == 0 && entry->isDirectory == TRUE)
					{
						foundCount++;
					}
				}
				FL_UT_CHECK(isListValid && foundCount == 1, testNames[i]);
				free(list);
			}
		}
	}
	free(temporaryPath);
	free(longPath);
	free(firstName);
}

// A buffer of exactly the size of the list and a larger one receive the same list, and nothing is
// written after it. A buffer that is one byte too small, or only large enough for the
// FlDirectoryEntryListUtf8 structure, is rejected with the required size and nothing written after
// it.
static void FlApplicationDataUtListDirectoryUtf8BufferSizes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	char* convertedPath = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL && convertedPath != NULL, "ListDirectoryUtf8BufferSizes_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL && convertedPath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8BufferSizes", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8BufferSizes_Directory");
	if (directoryLength != 0)
	{
		size_t targetLength = FlApplicationDataUtMakeSmallTree(path, directoryLength, L"Target");
		size_t utf8PathLength = (targetLength != 0) ? FlApplicationDataUtConvertPathToUtf8(targetLength, path, utf8Path) : 0;
		FlDirectoryEntryList* utf16List = NULL;
		size_t utf16ListSize = 0;
		size_t requiredSize = 0;
		size_t directEntriesSize = 0;
		int isQueried = utf8PathLength != 0 &&
			FlApplicationDataUtListDirectory(targetLength, path, TRUE, &utf16List, &utf16ListSize) == S_OK &&
			FlApplicationDataUtIsExpectedList(utf16List, utf16ListSize, path, targetLength, FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRIES, FL_APPLICATION_DATA_UT_SMALL_TREE_ALL_ENTRY_COUNT) &&
			FlApplicationDataUtQueryListSizeUtf8(utf8PathLength, utf8Path, TRUE, &requiredSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) &&
			FlApplicationDataUtQueryListSizeUtf8(utf8PathLength, utf8Path, FALSE, &directEntriesSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
		FL_UT_CHECK(isQueried && directEntriesSize > sizeof(FlDirectoryEntryListUtf8) && requiredSize > directEntriesSize, "ListDirectoryUtf8BufferSizes_Query");

		size_t bufferSize = requiredSize + FL_APPLICATION_DATA_UT_LIST_EXTRA_SIZE + FL_APPLICATION_DATA_UT_LIST_GUARD_SIZE;
		uint8_t* buffer = isQueried ? FlApplicationDataUtAllocateByteBuffer(bufferSize) : NULL;
		FlDirectoryEntryListUtf8* list = (FlDirectoryEntryListUtf8*)(void*)buffer;
		if (buffer != NULL)
		{
			size_t listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf8(utf8PathLength, utf8Path, TRUE, requiredSize, list, &listSize) == S_OK && listSize == requiredSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + requiredSize, bufferSize - requiredSize) &&
				FlApplicationDataUtIsUtf8ListOfUtf16List(list, listSize, utf16List, convertedPath), "ListDirectoryUtf8BufferSizes_Exact");

			memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, bufferSize);
			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf8(utf8PathLength, utf8Path, TRUE, requiredSize + FL_APPLICATION_DATA_UT_LIST_EXTRA_SIZE, list, &listSize) == S_OK && listSize == requiredSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + requiredSize, bufferSize - requiredSize) &&
				FlApplicationDataUtIsUtf8ListOfUtf16List(list, listSize, utf16List, convertedPath), "ListDirectoryUtf8BufferSizes_Larger");

			memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, bufferSize);
			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf8(utf8PathLength, utf8Path, TRUE, requiredSize - 1, list, &listSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && listSize == requiredSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + requiredSize - 1, bufferSize - (requiredSize - 1)), "ListDirectoryUtf8BufferSizes_OneByteTooSmall");

			memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, bufferSize);
			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf8(utf8PathLength, utf8Path, TRUE, sizeof(FlDirectoryEntryListUtf8), list, &listSize) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && listSize == requiredSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + sizeof(FlDirectoryEntryListUtf8), bufferSize - sizeof(FlDirectoryEntryListUtf8)), "ListDirectoryUtf8BufferSizes_StructureOnly");

			// The list that is not recursive fits in the buffer of the recursive one.
			memset(buffer, FL_APPLICATION_DATA_UT_BYTE_SENTINEL, bufferSize);
			listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
			FL_UT_CHECK(FlListDirectoryUtf8(utf8PathLength, utf8Path, FALSE, requiredSize, list, &listSize) == S_OK && listSize == directEntriesSize &&
				FlApplicationDataUtIsByteBufferUnwritten(buffer + directEntriesSize, bufferSize - directEntriesSize) &&
				list->entryCount == FL_APPLICATION_DATA_UT_SMALL_TREE_ENTRY_COUNT, "ListDirectoryUtf8BufferSizes_NotRecursive");
			free(buffer);
		}
		free(utf16List);
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8BufferSizes_Clean");
	}
	free(path);
	free(utf8Path);
	free(convertedPath);
}

// A directory whose name holds the replacement character U+FFFD is not listed through a path that
// has an invalid byte in place of that character, although the conversion to UTF-16 turns that path
// into the path of the same directory, and it is listed through its valid UTF-8 path.
static void FlApplicationDataUtListDirectoryUtf8ReplacementCharacter(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlApplicationDataUtExpectedEntry expectedEntries[] =
	{
		{ L"File.bin", FALSE }
	};

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	char* invalidPath = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL && invalidPath != NULL, "ListDirectoryUtf8ReplacementCharacter_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL && invalidPath != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8Replacement", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8ReplacementCharacter_Directory");
	if (directoryLength != 0)
	{
		size_t treeLength = FlApplicationDataUtMakeDirectory(path, directoryLength, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME);
		int isMade = treeLength != 0 && FlApplicationDataUtMakeFile(path, treeLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		path[directoryLength] = L'\0';
		size_t utf8PathLength = isMade ? FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_FILE_NAME, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0, "ListDirectoryUtf8ReplacementCharacter_Make");
		if (utf8PathLength != 0)
		{
			// The last U+FFFD of the path is the one in the name.
			size_t characterLength = strlen(FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8);
			size_t characterOffset = utf8PathLength;
			for (size_t i = 0; i + characterLength <= utf8PathLength; i++)
			{
				if (memcmp(utf8Path + i, FL_APPLICATION_DATA_UT_REPLACEMENT_CHARACTER_UTF8, characterLength) == 0)
				{
					characterOffset = i;
				}
			}
			FL_UT_CHECK(characterOffset != utf8PathLength, "ListDirectoryUtf8ReplacementCharacter_Find");
			if (characterOffset != utf8PathLength)
			{
				// The character is replaced with one invalid byte, and the rest of the path with its
				// terminating null character follows that byte.
				size_t invalidPathLength = utf8PathLength - characterLength + 1;
				memcpy(invalidPath, utf8Path, characterOffset);
				invalidPath[characterOffset] = FL_APPLICATION_DATA_UT_INVALID_UTF8_BYTE;
				memcpy(invalidPath + characterOffset + 1, utf8Path + characterOffset + characterLength, utf8PathLength - characterOffset - characterLength + 1);
				size_t listSize = 0;
				FL_UT_CHECK(FlApplicationDataUtQueryListSizeUtf8(invalidPathLength, invalidPath, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) && listSize == 0, "ListDirectoryUtf8ReplacementCharacter_InvalidByte");
			}

			FL_UT_CHECK(FlApplicationDataUtIsUtf8ListAsExpected(utf8PathLength, utf8Path, path, treeLength, TRUE, expectedEntries, sizeof(expectedEntries) / sizeof(expectedEntries[0]), NULL), "ListDirectoryUtf8ReplacementCharacter_Valid");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8ReplacementCharacter_Clean");
	}
	free(path);
	free(utf8Path);
	free(invalidPath);
}

// Paths that are not valid UTF-8 are rejected, and the size is 0: an overlong encoding of "/", an
// encoded surrogate, a continuation byte without a lead byte, a sequence that the end of the path
// cuts short, a code point above U+10FFFF and a byte that never occurs in UTF-8. The paths are in a
// test directory, so that a path that was let through would name nothing there.
static void FlApplicationDataUtListDirectoryUtf8InvalidEncoding(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const invalidNames[] = { "\\Sub\xC0\xAF" "Directory", "\\\xED\xA0\xBD", "\\\x80", "\\Directory\xE2\x82", "\\\xF4\x90\x80\x80", "\\\xFF" };
	static const char* const testNames[] = { "ListDirectoryUtf8InvalidEncoding_Overlong", "ListDirectoryUtf8InvalidEncoding_Surrogate", "ListDirectoryUtf8InvalidEncoding_Continuation", "ListDirectoryUtf8InvalidEncoding_Truncated", "ListDirectoryUtf8InvalidEncoding_OutOfRange", "ListDirectoryUtf8InvalidEncoding_InvalidByte" };

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "ListDirectoryUtf8InvalidEncoding_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8Invalid", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8InvalidEncoding_Directory");
	if (directoryLength != 0)
	{
		size_t utf8DirectoryLength = FlApplicationDataUtConvertPathToUtf8(directoryLength - FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH, utf8Path);
		FL_UT_CHECK(utf8DirectoryLength != 0, "ListDirectoryUtf8InvalidEncoding_Path");
		for (size_t i = 0; utf8DirectoryLength != 0 && i < sizeof(invalidNames) / sizeof(invalidNames[0]); i++)
		{
			size_t nameLength = strlen(invalidNames[i]);
			memcpy(utf8Path + utf8DirectoryLength, invalidNames[i], nameLength + 1);
			size_t listSize = 0;
			FL_UT_CHECK(FlApplicationDataUtQueryListSizeUtf8(utf8DirectoryLength + nameLength, utf8Path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) && listSize == 0, testNames[i]);
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8InvalidEncoding_Clean");
	}
	free(path);
	free(utf8Path);
}

// A failure of the listing is reported as FlListDirectoryUtf16 reports it, with the size 0: a path
// that can not be normalized, a file, a directory that does not exist, and a recursive list of a
// tree with a subdirectory that is open without sharing.
static void FlApplicationDataUtListDirectoryUtf8Utf16Failure(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char escapingPath[] = "C:\\..\\FlApplicationDataUtList";
	size_t escapingListSize = 0;
	FL_UT_CHECK(FlApplicationDataUtQueryListSizeUtf8(strlen(escapingPath), escapingPath, TRUE, &escapingListSize) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) && escapingListSize == 0, "ListDirectoryUtf8Utf16Failure_Escaping");

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	char* utf8Path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL && utf8Path != NULL, "ListDirectoryUtf8Utf16Failure_Allocate");
	size_t directoryLength = (path != NULL && utf8Path != NULL) ? FlApplicationDataUtCreateSaveDirectory(L"ListUtf8Failure", path) : 0;
	FL_UT_CHECK(directoryLength != 0, "ListDirectoryUtf8Utf16Failure_Directory");
	if (directoryLength != 0)
	{
		// A file.
		size_t listSize = 0;
		int isMade = FlApplicationDataUtMakeFile(path, directoryLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t utf8PathLength = isMade ? FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, L"File.bin", utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0 && FlApplicationDataUtQueryListSizeUtf8(utf8PathLength, utf8Path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_DIRECTORY) && listSize == 0, "ListDirectoryUtf8Utf16Failure_File");

		// A directory that does not exist.
		path[directoryLength] = L'\0';
		utf8PathLength = FlApplicationDataUtBuildSavePathUtf8(path, directoryLength, L"Missing", utf8Path);
		FL_UT_CHECK(utf8PathLength != 0 && FlApplicationDataUtQueryListSizeUtf8(utf8PathLength, utf8Path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) && listSize == 0, "ListDirectoryUtf8Utf16Failure_Missing");

		// A tree whose subdirectory is open without sharing.
		path[directoryLength] = L'\0';
		size_t targetLength = FlApplicationDataUtMakeSmallTree(path, directoryLength, L"Target");
		size_t subdirectoryLength = (targetLength != 0) ? FlApplicationDataUtAppendPathComponent(path, targetLength, L"Sub") : 0;
		HANDLE subdirectory = (subdirectoryLength != 0) ? CreateFileW(path, FILE_LIST_DIRECTORY | SYNCHRONIZE, 0, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL) : INVALID_HANDLE_VALUE;
		if (targetLength != 0)
		{
			path[targetLength] = L'\0';
		}
		utf8PathLength = (subdirectory != INVALID_HANDLE_VALUE) ? FlApplicationDataUtConvertPathToUtf8(targetLength, path, utf8Path) : 0;
		FL_UT_CHECK(utf8PathLength != 0 && FlApplicationDataUtQueryListSizeUtf8(utf8PathLength, utf8Path, TRUE, &listSize) == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) && listSize == 0, "ListDirectoryUtf8Utf16Failure_SubdirectoryOpen");
		if (subdirectory != INVALID_HANDLE_VALUE)
		{
			FL_UT_CHECK(CloseHandle(subdirectory), "ListDirectoryUtf8Utf16Failure_Close");
		}
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(path, directoryLength), "ListDirectoryUtf8Utf16Failure_Clean");
	}
	free(path);
	free(utf8Path);
}

// A path that is longer than any path can be is rejected, and the size is 0: by its length in
// bytes, by its length in UTF-16, and by its length with the extended-length prefix that is always
// added to it.
static void FlApplicationDataUtListDirectoryUtf8PathTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* path = FlApplicationDataUtAllocateUtf8Buffer();
	FL_UT_CHECK(path != NULL, "ListDirectoryUtf8PathTooLong_Allocate");
	if (path != NULL)
	{
		// "C:\" followed by components of the long component length, over the whole buffer.
		size_t pathLength = 0;
		path[pathLength++] = 'C';
		path[pathLength++] = ':';
		while (pathLength != FL_APPLICATION_DATA_UT_UTF8_BUFFER_SIZE)
		{
			path[pathLength] = ((pathLength - 2) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1) == 0) ? '\\' : 'a';
			pathLength++;
		}

		// One byte more than the UTF-8 form of any path can have.
		size_t listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlListDirectoryUtf8(FL_APPLICATION_DATA_UT_MAX_UTF8_PATH_LENGTH + 1, path, TRUE, 0, NULL, &listSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) && listSize == 0, "ListDirectoryUtf8PathTooLong_Bytes");

		// One UTF-16 code unit more than the longest path.
		listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlListDirectoryUtf8(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, path, TRUE, 0, NULL, &listSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) && listSize == 0, "ListDirectoryUtf8PathTooLong_Utf16");

		// The longest path, which no longer is one with the prefix that is added to it.
		listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
		FL_UT_CHECK(FlListDirectoryUtf8(FL_APPLICATION_DATA_UT_LONGEST_PATH_LENGTH, path, TRUE, 0, NULL, &listSize) == HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) && listSize == 0, "ListDirectoryUtf8PathTooLong_Prefixed");
	}
	free(path);
}

// Invalid arguments are rejected, and the size is 0 whenever it can be written.
static void FlApplicationDataUtListDirectoryUtf8InvalidArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char path[] = "C:\\FlUt\\Directory";
	static const char pathWithNullCharacter[] = "C:\\FlUt\0Directory";
	size_t pathLength = sizeof(path) - 1;
	size_t listStorage[FL_APPLICATION_DATA_UT_LIST_STORAGE_COUNT];
	FlDirectoryEntryListUtf8* list = (FlDirectoryEntryListUtf8*)(void*)listStorage;
	FlDirectoryEntryListUtf8* misalignedList = (FlDirectoryEntryListUtf8*)(void*)((uint8_t*)listStorage + 1);
	size_t listSize = 0;

	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf8(pathLength, NULL, TRUE, 0, NULL, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryUtf8Invalid_NullPath");
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf8(0, path, TRUE, 0, NULL, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryUtf8Invalid_EmptyPath");
	FL_UT_CHECK(FlListDirectoryUtf8(pathLength, path, TRUE, 0, NULL, NULL) == E_INVALIDARG, "ListDirectoryUtf8Invalid_NullSize");
	FL_UT_CHECK(FlListDirectoryUtf8(0, NULL, TRUE, sizeof(listStorage), NULL, NULL) == E_INVALIDARG, "ListDirectoryUtf8Invalid_AllNull");

	// A buffer that is NULL or not aligned for a size that is not 0.
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf8(pathLength, path, TRUE, sizeof(listStorage), NULL, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryUtf8Invalid_NullBuffer");
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf8(pathLength, path, TRUE, sizeof(listStorage) - 1, misalignedList, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryUtf8Invalid_MisalignedBuffer");

	// A null character inside the path, and the terminating null character counted into the length.
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf8(sizeof(pathWithNullCharacter) - 1, pathWithNullCharacter, TRUE, sizeof(listStorage), list, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryUtf8Invalid_NullCharacter");
	listSize = FL_APPLICATION_DATA_UT_UNWRITTEN_LENGTH;
	FL_UT_CHECK(FlListDirectoryUtf8(pathLength + 1, path, TRUE, sizeof(listStorage), list, &listSize) == E_INVALIDARG && listSize == 0, "ListDirectoryUtf8Invalid_CountedTerminator");
}

// ============================================================================
// Relative paths
// ============================================================================

// Number of ".." components of the relative path that leads above the root directory of the volume
// of the current directory, which is more than the depth of any current directory of the tests.
#define FL_APPLICATION_DATA_UT_ESCAPING_PARENT_COUNT 64

// Length of the relative path of the test of a relative path that becomes too long, which is the
// longest length that the functions accept for a path as it is given.
#define FL_APPLICATION_DATA_UT_LONGEST_RELATIVE_PATH_LENGTH (FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH - 1)

// The name of the file that the relative path tests of loading a file load.
static const WCHAR FL_APPLICATION_DATA_UT_RELATIVE_FILE_NAME[] = L"Content.bin";

// A test directory that a relative path test makes the current directory of the process, and the
// current directory that it replaces.
typedef struct
{
	// The current directory of the process before the test, null-terminated, in a path buffer.
	WCHAR* previousDirectory;

	// Path buffer that begins with the path of the test directory with the extended-length prefix.
	// The tests build the paths of the entries of the test directory after it.
	WCHAR* path;

	// Length of the path of the test directory with the extended-length prefix, or 0 if the test
	// directory was not created.
	size_t directoryLength;

	// 1 when the test directory has been made the current directory of the process.
	int isCurrentDirectory;
} FlApplicationDataUtCurrentDirectoryTest;

/*
	Creates the test directory "FlApplicationDataUt_<process ID>_<name>" in the directory for
	temporary files and makes it the current directory of the process, after saving the current
	directory in test. The current directory is set through the path without the extended-length
	prefix, as a program usually sets it. Returns 1 on success.
	FlApplicationDataUtLeaveCurrentDirectoryTest must be called for test whatever this function
	returns.
*/
static int FlApplicationDataUtEnterCurrentDirectoryTest(const WCHAR* name, FlApplicationDataUtCurrentDirectoryTest* test)
{
	test->previousDirectory = FlApplicationDataUtAllocatePathBuffer();
	test->path = FlApplicationDataUtAllocatePathBuffer();
	test->directoryLength = 0;
	test->isCurrentDirectory = 0;
	if (test->previousDirectory == NULL || test->path == NULL)
	{
		return 0;
	}

	DWORD previousLength = GetCurrentDirectoryW(FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH, test->previousDirectory);
	if (previousLength == 0 || previousLength >= FL_APPLICATION_DATA_UT_PATH_BUFFER_LENGTH)
	{
		return 0;
	}

	test->directoryLength = FlApplicationDataUtCreateSaveDirectory(name, test->path);
	if (test->directoryLength == 0)
	{
		return 0;
	}

	test->isCurrentDirectory = SetCurrentDirectoryW(test->path + FL_APPLICATION_DATA_UT_EXTENDED_PREFIX_LENGTH) != FALSE;
	return test->isCurrentDirectory;
}

/*
	Restores the current directory that FlApplicationDataUtEnterCurrentDirectoryTest saved, and then
	removes the test directory with everything in it. The current directory is restored first,
	because a directory can not be removed while it is the current directory of a process. Frees
	the buffers of test.
*/
static void FlApplicationDataUtLeaveCurrentDirectoryTest(_Inout_ size_t* testCount, _Inout_ size_t* failCount, FlApplicationDataUtCurrentDirectoryTest* test, const char* testName)
{
	if (test->isCurrentDirectory)
	{
		FL_UT_CHECK(SetCurrentDirectoryW(test->previousDirectory), testName);
	}
	if (test->directoryLength != 0)
	{
		FL_UT_CHECK(FlApplicationDataUtRemoveTree(test->path, test->directoryLength), testName);
	}
	free(test->previousDirectory);
	free(test->path);
}

// A relative path is resolved against the current directory: a name, a path in a subdirectory, and
// paths with "." and ".." components and with "/" as their path separator. A file that is not in
// the current directory is not found.
static void FlApplicationDataUtLoadFileRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR namePath[] = L"Content.bin";
	WCHAR currentDirectoryPath[] = L".\\Content.bin";
	WCHAR parentPath[] = L"Sub\\..\\Content.bin";
	WCHAR alternativeSeparatorPath[] = L"Sub/../Content.bin";
	WCHAR subdirectoryPath[] = L"Sub\\Inner.bin";
	WCHAR missingPath[] = L"Missing.bin";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"LoadRelative", &test);
	FL_UT_CHECK(isEntered, "LoadFileRelative_Enter");
	if (isEntered)
	{
		int isMade = FlApplicationDataUtMakeFile(test.path, test.directoryLength, FL_APPLICATION_DATA_UT_RELATIVE_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		size_t subdirectoryLength = isMade ? FlApplicationDataUtMakeDirectory(test.path, test.directoryLength, L"Sub") : 0;
		isMade = subdirectoryLength != 0 && FlApplicationDataUtMakeFile(test.path, subdirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		FL_UT_CHECK(isMade, "LoadFileRelative_Make");
		if (isMade)
		{
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(namePath), namePath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileRelative_Name");
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(currentDirectoryPath), currentDirectoryPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileRelative_CurrentDirectory");
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(parentPath), parentPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileRelative_Parent");
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(alternativeSeparatorPath), alternativeSeparatorPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileRelative_AlternativeSeparator");
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(subdirectoryPath), subdirectoryPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileRelative_Subdirectory");
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(missingPath), missingPath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), "LoadFileRelative_Missing");
		}
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "LoadFileRelative_Clean");
}

/*
	A path without a volume root that Windows resolves against something else than the current
	directory is resolved against the current directory like any other relative path, as the
	implementation notes of FlApplicationData.c document: a rooted path, and a drive relative path,
	which then names an alternate data stream of a file in the current directory. A share root
	without a path separator at its end, such as "\\server\share", is a volume root, so it is not
	tested here, because loading through it would access the network.
*/
static void FlApplicationDataUtLoadFileRelativeWindowsDifferences(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR rootedPath[] = L"\\Content.bin";
	WCHAR alternativeRootedPath[] = L"/Content.bin";
	WCHAR driveRelativePath[] = L"C:Stream";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"LoadRelativeDifferences", &test);
	FL_UT_CHECK(isEntered, "LoadFileRelativeWindowsDifferences_Enter");
	if (isEntered)
	{
		// The name "C:Stream" creates the alternate data stream "Stream" of the file "C".
		int isMade = FlApplicationDataUtMakeFile(test.path, test.directoryLength, FL_APPLICATION_DATA_UT_RELATIVE_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(test.path, test.directoryLength, L"C:Stream", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		FL_UT_CHECK(isMade, "LoadFileRelativeWindowsDifferences_Make");
		if (isMade)
		{
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(rootedPath), rootedPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileRelativeWindowsDifferences_Rooted");
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(alternativeRootedPath), alternativeRootedPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileRelativeWindowsDifferences_AlternativeRooted");
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(driveRelativePath), driveRelativePath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileRelativeWindowsDifferences_DriveRelative");
		}
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "LoadFileRelativeWindowsDifferences_Clean");
}

// A path with the extended-length prefix "\\?\" or its NT form "\??\" is never relative, also when
// it has no volume root, so it is rejected instead of being resolved against the current directory,
// which holds a file of the name that follows the prefix.
static void FlApplicationDataUtLoadFileRelativeExtendedPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR extendedPrefixPath[] = L"\\\\?\\Content.bin";
	WCHAR ntPrefixPath[] = L"\\??\\Content.bin";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"LoadRelativePrefix", &test);
	FL_UT_CHECK(isEntered, "LoadFileRelativeExtendedPrefix_Enter");
	if (isEntered)
	{
		int isMade = FlApplicationDataUtMakeFile(test.path, test.directoryLength, FL_APPLICATION_DATA_UT_RELATIVE_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		FL_UT_CHECK(isMade, "LoadFileRelativeExtendedPrefix_Make");
		if (isMade)
		{
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(extendedPrefixPath), extendedPrefixPath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "LoadFileRelativeExtendedPrefix_Win32");
			FlApplicationDataUtCheckLoadFile(testCount, failCount, wcslen(ntPrefixPath), ntPrefixPath, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "LoadFileRelativeExtendedPrefix_Nt");
		}
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "LoadFileRelativeExtendedPrefix_Clean");
}

// A relative path whose ".." components lead above the root directory of the volume of the current
// directory can not be normalized and is rejected, whatever the current directory is.
static void FlApplicationDataUtLoadFileRelativeEscaping(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const WCHAR parentComponent[] = L"..\\";
	size_t parentComponentLength = wcslen(parentComponent);
	size_t fileNameLength = wcslen(FL_APPLICATION_DATA_UT_RELATIVE_FILE_NAME);

	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFileRelativeEscaping_Allocate");
	if (path != NULL)
	{
		size_t pathLength = 0;
		for (size_t i = 0; i < FL_APPLICATION_DATA_UT_ESCAPING_PARENT_COUNT; i++)
		{
			memcpy(path + pathLength, parentComponent, parentComponentLength * sizeof(WCHAR));
			pathLength += parentComponentLength;
		}
		memcpy(path + pathLength, FL_APPLICATION_DATA_UT_RELATIVE_FILE_NAME, (fileNameLength + 1) * sizeof(WCHAR));
		pathLength += fileNameLength;
		FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength, path, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME), "LoadFileRelativeEscaping");
	}
	free(path);
}

// A relative path of the longest length that is accepted for a path is rejected, because the path
// that it resolves to, with the current directory in front of it, is longer than any path can be.
static void FlApplicationDataUtLoadFileRelativeTooLong(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR* path = FlApplicationDataUtAllocatePathBuffer();
	FL_UT_CHECK(path != NULL, "LoadFileRelativeTooLong_Allocate");
	if (path != NULL)
	{
		// Components of FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH letters, each followed by a path
		// separator, except the last one, which the length cuts short.
		size_t pathLength = FL_APPLICATION_DATA_UT_LONGEST_RELATIVE_PATH_LENGTH;
		for (size_t i = 0; i < pathLength; i++)
		{
			path[i] = (((i + 1) % (FL_APPLICATION_DATA_UT_LONG_COMPONENT_LENGTH + 1)) == 0) ? L'\\' : L'a';
		}
		path[pathLength] = L'\0';
		FL_UT_CHECK(path[pathLength - 1] != L'\\', "LoadFileRelativeTooLong_Path");
		FlApplicationDataUtCheckLoadFile(testCount, failCount, pathLength, path, 0, FL_APPLICATION_DATA_UT_SMALL_BUFFER_SIZE, HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE), "LoadFileRelativeTooLong");
	}
	free(path);
}

// A relative UTF-8 path is resolved against the current directory.
static void FlApplicationDataUtLoadFileUtf8Relative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char namePath[] = "Content.bin";
	char parentPath[] = "Sub/../Content.bin";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"LoadUtf8Relative", &test);
	FL_UT_CHECK(isEntered, "LoadFileUtf8Relative_Enter");
	if (isEntered)
	{
		int isMade = FlApplicationDataUtMakeFile(test.path, test.directoryLength, FL_APPLICATION_DATA_UT_RELATIVE_FILE_NAME, FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeDirectory(test.path, test.directoryLength, L"Sub") != 0;
		FL_UT_CHECK(isMade, "LoadFileUtf8Relative_Make");
		if (isMade)
		{
			FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, strlen(namePath), namePath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileUtf8Relative_Name");
			FlApplicationDataUtCheckLoadFileUtf8(testCount, failCount, strlen(parentPath), parentPath, FL_APPLICATION_DATA_UT_FILE_SIZE, FL_APPLICATION_DATA_UT_FILE_SIZE, S_OK, "LoadFileUtf8Relative_Parent");
		}
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "LoadFileUtf8Relative_Clean");
}

// A file is saved through a relative path into the current directory and into a subdirectory of
// it, and no temporary file is left behind in either.
static void FlApplicationDataUtSaveFileRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR namePath[] = L"Saved.bin";
	WCHAR subdirectoryPath[] = L".\\Sub\\..\\Sub/Inner.bin";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"SaveRelative", &test);
	FL_UT_CHECK(isEntered, "SaveFileRelative_Enter");
	if (isEntered)
	{
		uint8_t* content = FlApplicationDataUtAllocateContent(FL_APPLICATION_DATA_UT_FILE_SIZE);
		size_t subdirectoryLength = FlApplicationDataUtMakeDirectory(test.path, test.directoryLength, L"Sub");
		FL_UT_CHECK(content != NULL && subdirectoryLength != 0, "SaveFileRelative_Make");
		if (content != NULL && subdirectoryLength != 0)
		{
			// The path of the subdirectory is in the path buffer of the test until a path in the test
			// directory replaces it, so the subdirectory is checked first.
			FL_UT_CHECK(FlApplicationDataUtSaveFile(wcslen(subdirectoryPath), subdirectoryPath, FL_APPLICATION_DATA_UT_FILE_SIZE, content) == S_OK, "SaveFileRelative_Subdirectory");
			FL_UT_CHECK(FlApplicationDataUtHasTestContent(test.path, subdirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "SaveFileRelative_SubdirectoryContent");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(test.path, subdirectoryLength, 1), "SaveFileRelative_SubdirectoryOneEntry");

			FL_UT_CHECK(FlApplicationDataUtSaveFile(wcslen(namePath), namePath, FL_APPLICATION_DATA_UT_FILE_SIZE, content) == S_OK, "SaveFileRelative_Name");
			FL_UT_CHECK(FlApplicationDataUtHasTestContent(test.path, test.directoryLength, L"Saved.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "SaveFileRelative_NameContent");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(test.path, test.directoryLength, 2), "SaveFileRelative_TwoEntries");
		}
		free(content);
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "SaveFileRelative_Clean");
}

// A file is saved through a relative UTF-8 path into the current directory.
static void FlApplicationDataUtSaveFileUtf8Relative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char namePath[] = "Saved.bin";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"SaveUtf8Relative", &test);
	FL_UT_CHECK(isEntered, "SaveFileUtf8Relative_Enter");
	if (isEntered)
	{
		uint8_t* content = FlApplicationDataUtAllocateContent(FL_APPLICATION_DATA_UT_FILE_SIZE);
		FL_UT_CHECK(content != NULL, "SaveFileUtf8Relative_Allocate");
		if (content != NULL)
		{
			FL_UT_CHECK(FlApplicationDataUtSaveFileUtf8(strlen(namePath), namePath, FL_APPLICATION_DATA_UT_FILE_SIZE, content) == S_OK, "SaveFileUtf8Relative");
			FL_UT_CHECK(FlApplicationDataUtHasTestContent(test.path, test.directoryLength, L"Saved.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "SaveFileUtf8Relative_Content");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(test.path, test.directoryLength, 1), "SaveFileUtf8Relative_OneEntry");
		}
		free(content);
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "SaveFileUtf8Relative_Clean");
}

// Directories are created through a relative path in the current directory, and nothing with a
// random name is left. A directory that exists, including the current directory itself, ".", is
// not created again.
static void FlApplicationDataUtCreateDirectoryRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR nestedPath[] = L"A\\B";
	WCHAR currentDirectoryPath[] = L".";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"CreateRelative", &test);
	FL_UT_CHECK(isEntered, "CreateDirectoryRelative_Enter");
	if (isEntered)
	{
		FL_UT_CHECK(FlApplicationDataUtCreateDirectory(wcslen(nestedPath), nestedPath) == S_OK, "CreateDirectoryRelative");
		size_t firstLength = FlApplicationDataUtAppendPathComponent(test.path, test.directoryLength, L"A");
		size_t secondLength = (firstLength != 0) ? FlApplicationDataUtAppendPathComponent(test.path, firstLength, L"B") : 0;
		FL_UT_CHECK(secondLength != 0 && FlApplicationDataUtIsDirectory(test.path, secondLength), "CreateDirectoryRelative_IsDirectory");
		FL_UT_CHECK(FlApplicationDataUtHasEntryCount(test.path, test.directoryLength, 1), "CreateDirectoryRelative_OneEntry");
		FL_UT_CHECK(FlApplicationDataUtCreateDirectory(wcslen(nestedPath), nestedPath) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryRelative_AlreadyExists");
		FL_UT_CHECK(FlApplicationDataUtCreateDirectory(wcslen(currentDirectoryPath), currentDirectoryPath) == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS), "CreateDirectoryRelative_CurrentDirectory");
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "CreateDirectoryRelative_Clean");
}

// Directories are created through a relative UTF-8 path in the current directory.
static void FlApplicationDataUtCreateDirectoryUtf8Relative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char nestedPath[] = "A/B";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"CreateUtf8Relative", &test);
	FL_UT_CHECK(isEntered, "CreateDirectoryUtf8Relative_Enter");
	if (isEntered)
	{
		FL_UT_CHECK(FlApplicationDataUtCreateDirectoryUtf8(strlen(nestedPath), nestedPath) == S_OK, "CreateDirectoryUtf8Relative");
		size_t firstLength = FlApplicationDataUtAppendPathComponent(test.path, test.directoryLength, L"A");
		size_t secondLength = (firstLength != 0) ? FlApplicationDataUtAppendPathComponent(test.path, firstLength, L"B") : 0;
		FL_UT_CHECK(secondLength != 0 && FlApplicationDataUtIsDirectory(test.path, secondLength), "CreateDirectoryUtf8Relative_IsDirectory");
		FL_UT_CHECK(FlApplicationDataUtHasEntryCount(test.path, test.directoryLength, 1), "CreateDirectoryUtf8Relative_OneEntry");
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "CreateDirectoryUtf8Relative_Clean");
}

// A directory is deleted with everything that it contains through a relative path. The current
// directory itself, ".", is not deleted, because the process has it open without delete sharing,
// and its content is left as it was.
static void FlApplicationDataUtDeleteDirectoryRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR namePath[] = L"A";
	WCHAR currentDirectoryPath[] = L".";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"DeleteRelative", &test);
	FL_UT_CHECK(isEntered, "DeleteDirectoryRelative_Enter");
	if (isEntered)
	{
		size_t firstLength = FlApplicationDataUtMakeDirectory(test.path, test.directoryLength, L"A");
		int isMade = firstLength != 0 && FlApplicationDataUtMakeFile(test.path, firstLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0) &&
			FlApplicationDataUtMakeFile(test.path, test.directoryLength, L"Kept.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		FL_UT_CHECK(isMade, "DeleteDirectoryRelative_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(wcslen(namePath), namePath) == S_OK, "DeleteDirectoryRelative");
			FL_UT_CHECK(FlApplicationDataUtAppendPathComponent(test.path, test.directoryLength, L"A") == firstLength && !FlApplicationDataUtPathExists(test.path, firstLength), "DeleteDirectoryRelative_Gone");
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectory(wcslen(currentDirectoryPath), currentDirectoryPath) == HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION), "DeleteDirectoryRelative_CurrentDirectory");
			FL_UT_CHECK(FlApplicationDataUtIsDirectory(test.path, test.directoryLength), "DeleteDirectoryRelative_CurrentDirectoryKept");
			FL_UT_CHECK(FlApplicationDataUtHasTestContent(test.path, test.directoryLength, L"Kept.bin", FL_APPLICATION_DATA_UT_FILE_SIZE), "DeleteDirectoryRelative_ContentKept");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(test.path, test.directoryLength, 1), "DeleteDirectoryRelative_OneEntry");
		}
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "DeleteDirectoryRelative_Clean");
}

// A directory is deleted with everything that it contains through a relative UTF-8 path.
static void FlApplicationDataUtDeleteDirectoryUtf8Relative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char namePath[] = "A";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"DeleteUtf8Relative", &test);
	FL_UT_CHECK(isEntered, "DeleteDirectoryUtf8Relative_Enter");
	if (isEntered)
	{
		size_t firstLength = FlApplicationDataUtMakeDirectory(test.path, test.directoryLength, L"A");
		int isMade = firstLength != 0 && FlApplicationDataUtMakeFile(test.path, firstLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
		FL_UT_CHECK(isMade, "DeleteDirectoryUtf8Relative_Make");
		if (isMade)
		{
			FL_UT_CHECK(FlApplicationDataUtDeleteDirectoryUtf8(strlen(namePath), namePath) == S_OK, "DeleteDirectoryUtf8Relative");
			FL_UT_CHECK(!FlApplicationDataUtPathExists(test.path, firstLength), "DeleteDirectoryUtf8Relative_Gone");
			FL_UT_CHECK(FlApplicationDataUtHasEntryCount(test.path, test.directoryLength, 0), "DeleteDirectoryUtf8Relative_Empty");
		}
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "DeleteDirectoryUtf8Relative_Clean");
}

// The entries of the tree that the relative list tests list, relative to the directory "Target"
// and relative to the current directory, which holds "Target".
static const FlApplicationDataUtExpectedEntry FL_APPLICATION_DATA_UT_RELATIVE_TARGET_ENTRIES[] =
{
	{ L"File.bin", FALSE },
	{ L"Sub", TRUE },
	{ L"Sub\\Inner.bin", FALSE }
};
static const FlApplicationDataUtExpectedEntry FL_APPLICATION_DATA_UT_RELATIVE_CURRENT_DIRECTORY_ENTRIES[] =
{
	{ L"Target", TRUE },
	{ L"Target\\File.bin", FALSE },
	{ L"Target\\Sub", TRUE },
	{ L"Target\\Sub\\Inner.bin", FALSE }
};

// Creates the directory "Target" with the file "File.bin" and the directory "Sub", which holds the
// file "Inner.bin", in the test directory of test. Returns the length of the path of "Target" with
// the extended-length prefix, which the path buffer of test begins with, or 0 on failure.
static size_t FlApplicationDataUtMakeRelativeListTree(FlApplicationDataUtCurrentDirectoryTest* test)
{
	size_t targetLength = FlApplicationDataUtMakeDirectory(test->path, test->directoryLength, L"Target");
	int isMade = targetLength != 0 && FlApplicationDataUtMakeFile(test->path, targetLength, L"File.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
	size_t subdirectoryLength = isMade ? FlApplicationDataUtMakeDirectory(test->path, targetLength, L"Sub") : 0;
	isMade = subdirectoryLength != 0 && FlApplicationDataUtMakeFile(test->path, subdirectoryLength, L"Inner.bin", FL_APPLICATION_DATA_UT_FILE_SIZE, 0);
	return isMade ? targetLength : 0;
}

// A directory is listed through a relative path, and the paths of its entries are fully qualified
// with the extended-length prefix: those of the directory "Target" through "Target", and those of
// the current directory through ".".
static void FlApplicationDataUtListDirectoryRelative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	WCHAR targetPath[] = L"Target";
	WCHAR currentDirectoryPath[] = L".";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"ListRelative", &test);
	FL_UT_CHECK(isEntered, "ListDirectoryRelative_Enter");
	if (isEntered)
	{
		size_t targetLength = FlApplicationDataUtMakeRelativeListTree(&test);
		FL_UT_CHECK(targetLength != 0, "ListDirectoryRelative_Make");
		if (targetLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(wcslen(targetPath), targetPath, TRUE, test.path, targetLength, FL_APPLICATION_DATA_UT_RELATIVE_TARGET_ENTRIES, sizeof(FL_APPLICATION_DATA_UT_RELATIVE_TARGET_ENTRIES) / sizeof(FL_APPLICATION_DATA_UT_RELATIVE_TARGET_ENTRIES[0])), "ListDirectoryRelative");
			FL_UT_CHECK(FlApplicationDataUtIsListAsExpected(wcslen(currentDirectoryPath), currentDirectoryPath, TRUE, test.path, test.directoryLength, FL_APPLICATION_DATA_UT_RELATIVE_CURRENT_DIRECTORY_ENTRIES, sizeof(FL_APPLICATION_DATA_UT_RELATIVE_CURRENT_DIRECTORY_ENTRIES) / sizeof(FL_APPLICATION_DATA_UT_RELATIVE_CURRENT_DIRECTORY_ENTRIES[0])), "ListDirectoryRelative_CurrentDirectory");
		}
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "ListDirectoryRelative_Clean");
}

// A directory is listed through a relative UTF-8 path, and the list is the UTF-8 form of the list
// that FlListDirectoryUtf16 writes for the fully qualified path of the directory. A path with the
// extended-length prefix but without a volume root, for which the current directory is read before
// the path is converted to UTF-16, is still not resolved against it and is rejected.
static void FlApplicationDataUtListDirectoryUtf8Relative(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char targetPath[] = "Target";
	char currentDirectoryPath[] = ".";
	char extendedPrefixPath[] = "\\\\?\\Target";

	FlApplicationDataUtCurrentDirectoryTest test;
	int isEntered = FlApplicationDataUtEnterCurrentDirectoryTest(L"ListUtf8Relative", &test);
	FL_UT_CHECK(isEntered, "ListDirectoryUtf8Relative_Enter");
	if (isEntered)
	{
		size_t targetLength = FlApplicationDataUtMakeRelativeListTree(&test);
		FL_UT_CHECK(targetLength != 0, "ListDirectoryUtf8Relative_Make");
		if (targetLength != 0)
		{
			FL_UT_CHECK(FlApplicationDataUtIsUtf8ListAsExpected(strlen(targetPath), targetPath, test.path, targetLength, TRUE, FL_APPLICATION_DATA_UT_RELATIVE_TARGET_ENTRIES, sizeof(FL_APPLICATION_DATA_UT_RELATIVE_TARGET_ENTRIES) / sizeof(FL_APPLICATION_DATA_UT_RELATIVE_TARGET_ENTRIES[0]), NULL), "ListDirectoryUtf8Relative");
			FL_UT_CHECK(FlApplicationDataUtIsUtf8ListAsExpected(strlen(currentDirectoryPath), currentDirectoryPath, test.path, test.directoryLength, TRUE, FL_APPLICATION_DATA_UT_RELATIVE_CURRENT_DIRECTORY_ENTRIES, sizeof(FL_APPLICATION_DATA_UT_RELATIVE_CURRENT_DIRECTORY_ENTRIES) / sizeof(FL_APPLICATION_DATA_UT_RELATIVE_CURRENT_DIRECTORY_ENTRIES[0]), NULL), "ListDirectoryUtf8Relative_CurrentDirectory");
			size_t extendedPrefixListSize = 0;
			FL_UT_CHECK(FlApplicationDataUtQueryListSizeUtf8(strlen(extendedPrefixPath), extendedPrefixPath, TRUE, &extendedPrefixListSize) == HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) && extendedPrefixListSize == 0, "ListDirectoryUtf8Relative_ExtendedPrefix");
		}
	}
	FlApplicationDataUtLeaveCurrentDirectoryTest(testCount, failCount, &test, "ListDirectoryUtf8Relative_Clean");
}

void FlApplicationDataUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryMatchesExecutable);
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryQueryLength);
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryExactBuffer);
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryBufferTooSmall);
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryInvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtLocalAppDataIsUsed);
	FL_UT_RUN_CASE(FlApplicationDataUtLocalAppDataTrailingSeparator);
	FL_UT_RUN_CASE(FlApplicationDataUtLocalAppDataVolumeRoot);
	FL_UT_RUN_CASE(FlApplicationDataUtLocalAppDataNormalized);
	FL_UT_RUN_CASE(FlApplicationDataUtLocalAppDataNetworkShare);
	FL_UT_RUN_CASE(FlApplicationDataUtLocalAppDataNetworkShareWithoutSeparator);
	FL_UT_RUN_CASE(FlApplicationDataUtLocalAppDataExtendedPrefixRemoved);
	FL_UT_RUN_CASE(FlApplicationDataUtLocalAppDataLongPath);
	FL_UT_RUN_CASE(FlApplicationDataUtLocalAppDataTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtMissingLocalAppDataUsesProfile);
	FL_UT_RUN_CASE(FlApplicationDataUtEmptyLocalAppDataUsesProfile);
	FL_UT_RUN_CASE(FlApplicationDataUtRelativeLocalAppDataUsesProfile);
	FL_UT_RUN_CASE(FlApplicationDataUtDriveRelativeLocalAppDataUsesProfile);
	FL_UT_RUN_CASE(FlApplicationDataUtRootedLocalAppDataUsesProfile);
	FL_UT_RUN_CASE(FlApplicationDataUtEscapingLocalAppDataUsesProfile);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataQueryLength);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataExactBuffer);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataBufferTooSmall);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataInvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryUtf8MatchesExecutable);
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryUtf8QueryLength);
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryUtf8ExactBuffer);
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryUtf8BufferTooSmall);
	FL_UT_RUN_CASE(FlApplicationDataUtProgramDirectoryUtf8InvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataUtf8LocalAppDataIsUsed);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataUtf8NonAscii);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataUtf8UsesProfile);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataUtf8PrefixUsesUtf16Length);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataUtf8QueryLength);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataUtf8ExactBuffer);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataUtf8BufferTooSmall);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataUtf8TooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtApplicationDataUtf8InvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileContent);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileExactBuffer);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileBufferTooSmall);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileZeroCapacity);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileQuerySize);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileEmpty);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileLarge);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFilePathForms);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileLongPath);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileNotFound);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileNotFullyQualified);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileRelative);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileRelativeWindowsDifferences);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileRelativeExtendedPrefix);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileRelativeEscaping);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileRelativeTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFilePathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileDirectory);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileSharing);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileNotDiskFile);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileInvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8Content);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8ExactBuffer);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8BufferTooSmall);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8NoBuffer);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8ReplacementCharacter);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8InvalidEncoding);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8Utf16Failure);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8Relative);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8PathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtLoadFileUtf8InvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileNew);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileOverwrite);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileEmpty);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileLarge);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileRepeated);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileRoundTrip);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFilePathForms);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileLongPath);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFilePathLengthBoundary);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileMissingDirectory);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileNotFullyQualified);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileRelative);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileNoFileName);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFilePathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileTargetIsDirectory);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileReadOnlyTarget);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileTargetOpen);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileNotDiskFile);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileInvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileUtf8Content);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileUtf8Empty);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileUtf8ReplacementCharacter);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileUtf8InvalidEncoding);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileUtf8Utf16Failure);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileUtf8Relative);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileUtf8PathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtSaveFileUtf8InvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectorySingle);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryNested);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryAlreadyExists);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryVolumeRoot);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryFileInTheWay);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryPathForms);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryLongPath);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryCreateLimit);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryInvalidNames);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryNotFullyQualified);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryRelative);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryPathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryInvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryUtf8Content);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryUtf8ReplacementCharacter);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryUtf8InvalidEncoding);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryUtf8Utf16Failure);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryUtf8Relative);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryUtf8PathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtCreateDirectoryUtf8InvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryEmpty);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryTree);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryManyEntries);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryDeep);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryLongPath);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryLongestPath);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryPathForms);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryJunctionNotFollowed);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryHardLinkPreserved);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryReadOnly);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryOpenContent);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryRootOpen);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryNotFound);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryNotDirectory);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryVolumeRoot);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryNotDisk);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryCreateRoundTrip);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryNotFullyQualified);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryRelative);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryPathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryInvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryUtf8Content);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryUtf8ReplacementCharacter);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryUtf8InvalidEncoding);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryUtf8Utf16Failure);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryUtf8Relative);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryUtf8PathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryUtf8InvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtDeleteDirectoryOutsideTestDirectory);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryEmpty);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryFlat);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryRecursive);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryAttributes);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryManyEntries);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryDeep);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryLongestPath);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryPathForms);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryJunction);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryVolumeRoot);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryBufferSizes);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectorySubdirectoryOpenFails);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryNotFound);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryNotDirectory);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryNotDisk);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryNotFullyQualified);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryRelative);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryPathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryInvalidArguments);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8Empty);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8Tree);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8LongUtf8Path);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8LongestPath);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8UnpairedSurrogate);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8PathForms);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8VolumeRoot);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8BufferSizes);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8ReplacementCharacter);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8InvalidEncoding);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8Utf16Failure);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8Relative);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8PathTooLong);
	FL_UT_RUN_CASE(FlApplicationDataUtListDirectoryUtf8InvalidArguments);
}
