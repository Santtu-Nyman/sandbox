/*
	Santtu S. Nyman's public domain UUID utilities.

	Version history
		version 1.0.0 2024-03-11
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

#ifndef FL_UUID_H
#define FL_UUID_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <Windows.h>
#include "FlSAL.h"

#define FL_UUID_SIZE 16

// Length in characters of the UUID string written by FlUuidEncodeStringUtf8 and FlUuidEncodeStringUtf16,
// including the surrounding '{' and '}' characters and excluding any null terminator.
#define FL_UUID_STRING_LENGTH 38

void FlUuidCreateRandomId(_Out_writes_bytes_all_(FL_UUID_SIZE) void* uuid);
/*
	Procedure:
		FlUuidCreateRandomId

	Description:
		This procedure creates a new random UUID.
		The byte order of the UUID used by this procedure is the Windows UUID byte order.
		This procedure can not fail.

	Parameters:
		uuid:
			Pointer to a buffer that will receive a new random UUID.
*/

size_t FlUuidEncodeStringUtf8(_In_reads_bytes_(FL_UUID_SIZE) const void* uuid, _Out_writes_to_(FL_UUID_STRING_LENGTH, return) char* buffer);
/*
	Procedure:
		FlUuidEncodeString

	Description:
		This procedure prints UUID into non-null terminated UTF-8 string.
		The byte order of the UUID used by this procedure is the Windows UUID byte order.
		This procedure can not fail.

	Parameters:
		uuid:
			Pointer to a UUID to be printed.

		buffer:
			Pointer to a buffer that will receive the non-null terminated printed UUID UTF-8 string.
			This buffer must be at least 38 characters long.

	Return:
		The procedure returns the length of the string that is always 38.
*/

_Success_(return != 0) size_t FlUuidDecodeStringUtf8(_Out_writes_bytes_all_(FL_UUID_SIZE) void* uuid, _In_ size_t length, _In_reads_(length) const char* string);
/*
	Procedure:
		FlUuidDecodeString

	Description:
		This procedure decodes non-null terminated UTF-8 string encoding an UUID value.
		The UUID string maybe optionally be surrounded by '{' and '}' characters like on Windows.
		The byte order of the UUID used by this procedure is the Windows UUID byte order.
		This procedure only fails if the string does not represent an UUID.

	Parameters:
		uuid:
			Pointer to a buffer that will receive the decoded UUID.

		length:
			Length of the non-null terminated UTF-8 string.
			Note that the string may be null terminated if the length excludes the null terminating character.

		string:
			Pointer to a string encoding an UUID value.

	Return:
		Returns the length of the UUID part of the string on success and zero if the string does not represent an UUID.

*/

size_t FlUuidEncodeStringUtf16(_In_reads_bytes_(FL_UUID_SIZE) const void* uuid, _Out_writes_to_(FL_UUID_STRING_LENGTH, return) WCHAR* buffer);
/*
	Procedure:
		FlUuidEncodeString

	Description:
		This procedure prints UUID into non-null terminated UTF-16 string.
		The byte order of the UUID used by this procedure is the Windows UUID byte order.
		This procedure can not fail.

	Parameters:
		uuid:
			Pointer to a UUID to be printed.

		buffer:
			Pointer to a buffer that will receive the non-null terminated printed UUID UTF-16 string.
			This buffer must be at least 38 characters long.

	Return:
		The procedure returns the length of the string that is always 38.
*/

_Success_(return != 0) size_t FlUuidDecodeStringUtf16(_Out_writes_bytes_all_(FL_UUID_SIZE) void* uuid, _In_ size_t length, _In_reads_(length) const WCHAR* string);
/*
	Procedure:
		FlUuidDecodeString

	Description:
		This procedure decodes non-null terminated UTF-16 string encoding an UUID value.
		The UUID string maybe optionally be surrounded by '{' and '}' characters like on Windows.
		The byte order of the UUID used by this procedure is the Windows UUID byte order.
		This procedure only fails if the string does not represent an UUID.

	Parameters:
		uuid:
			Pointer to a buffer that will receive the decoded UUID.

		length:
			Length of the non-null terminated UTF-16 string.
			Note that the string may be null terminated if the length excludes the null terminating character.

		string:
			Pointer to a string encoding an UUID value.

	Return:
		Returns the length of the UUID part of the string on success and zero if the string does not represent an UUID.

*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_UUID_H
