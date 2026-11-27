/*
	Win32 file path manipulation library by Santtu S. Nyman.

	Version history
		version 1.1.0 2026-11-27
			A UNC share root without a separator at its end, such as "\\server\share", is a volume
			root, the same as "\\server\share\".
		version 1.0.3 2026-11-26
			Bug fixes. No function reads past the length of its path or base path, and a relative path
			with a base path that has no volume root fails. A relative path resolved against a volume
			GUID base path keeps its extended prefix. Volume GUID paths with the "\??\" prefix are
			recognized. The base path may be NULL when its length is zero. Documented that a relative
			path needs an absolute base path and that the current directory is never used.
		version 1.0.2 2026-05-01
			Bug fixes.
		version 1.0.1 2024-04-01
			Bug fixes.
		version 1.0.0 2023-02-25
			First publicly available version.

	License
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
		For more information, please refer to <https://unlicense.org>
*/

#ifndef FL_WIN32_FILE_PATH_H
#define FL_WIN32_FILE_PATH_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <Windows.h>
#include "FlSAL.h"

BOOL FlWin32IsPathFullyQualified(_In_ SIZE_T pathLength, _In_reads_(pathLength) const WCHAR* path);
/*
	Function:
		FlWin32IsPathFullyQualified

	Description:
		This function tests whether a UTF-16 path is fully qualified.
		A fully qualified path has a valid volume root (a drive-letter root such as "C:\",
		a UNC share root such as "\\server\share\", or an extended-prefix variant using
		"\\?\" or "\??\" including volume GUID paths), contains no "." or ".." components,
		contains no empty path components, and does not exceed MAX_PATH - 1 characters
		unless the path already carries an extended prefix ("\\?\" or "\??\").
		A UNC share root does not need a separator at its end: "\\server\share" is the same
		volume root as "\\server\share\", also with the "\\?\UNC\" or "\??\UNC\" prefix, so both
		are fully qualified.
		Both "\" and "/" are accepted as path separator characters.
		The path does not need to be null-terminated. Only the first pathLength characters of
		path are read.

	Parameters:
		pathLength:
			Number of WCHAR characters in path.

		path:
			The UTF-16 path to test.

	Return value:
		Returns TRUE if the path is fully qualified, FALSE otherwise.
*/

_Success_(return != 0 && return <= pathBufferSize) SIZE_T FlWin32GetFullyQualifiedPath(_In_ SIZE_T pathLength, _In_reads_(pathLength) const WCHAR* path, _In_ SIZE_T basePathLength, _In_reads_opt_(basePathLength) _When_(basePathLength != 0, _Pre_notnull_) const WCHAR* basePath, _In_ SIZE_T pathBufferSize, _Out_writes_to_opt_(pathBufferSize, return) WCHAR* pathBuffer);
/*
	Function:
		FlWin32GetFullyQualifiedPath

	Description:
		This function resolves a UTF-16 path to a fully qualified path.
		If path is absolute (contains a volume root) it is normalized in place: "." components
		are removed, ".." components are resolved, trailing separators are stripped, and all
		separator characters are normalized to "\".
		If path is relative it is resolved against basePath, which must be absolute. Leading ".."
		components in path consume trailing components of basePath.
		The function never uses the current directory of the calling process. A relative path can
		only be resolved against an absolute basePath: when basePathLength is zero, or when
		basePath has no volume root, a relative path fails and the function returns 0. To resolve
		a relative path against the current directory, pass the current directory, as
		GetCurrentDirectoryW reports it, as basePath.
		Every path that has no volume root is relative, also one that Windows resolves
		differently. A path that begins with a separator, such as "\foo", is resolved to
		"<basePath>\foo", because empty components are skipped, and not against the root
		directory of the volume of basePath. A path that begins with a drive letter and a colon
		without a separator after them, such as "C:foo", is resolved to "<basePath>\C:foo", and
		not against the current directory of that drive.
		The "\\?\" extended prefix is added automatically when the result would exceed
		MAX_PATH - 1 characters, and removed when the result fits within MAX_PATH - 1 characters.
		A volume GUID path such as "\\?\Volume{...}\" always keeps the prefix, also when path is
		relative to such a basePath, because it is not valid without it.
		For UNC paths the extended form is "\\?\UNC\server\share\...".
		basePath is ignored when path is already absolute.
		A UNC share root does not need a separator at its end. A path such as "\\server\share",
		also with the "\\?\UNC\" or "\??\UNC\" prefix, is the same volume root as
		"\\server\share\", as path and as basePath, and its fully qualified form ends with a
		separator. A path that begins with two separators but has no share name, such as
		"\\server", has no volume root.
		Both "\" and "/" are accepted as separator characters in both path and basePath.
		Neither path nor basePath need to be null-terminated. Only the first pathLength
		characters of path and the first basePathLength characters of basePath are read.

	Parameters:
		pathLength:
			Number of WCHAR characters in path.

		path:
			The UTF-16 path to resolve. May be relative or absolute.

		basePathLength:
			Number of WCHAR characters in basePath.

		basePath:
			The absolute base directory path used when path is relative.
			Must be absolute when path is relative.
			Ignored when path is already absolute.
			May be NULL when basePathLength is zero.

		pathBufferSize:
			Capacity of pathBuffer in WCHAR characters.

		pathBuffer:
			Buffer that receives the fully qualified path.
			The result is not null-terminated.

	Return value:
		Returns the number of WCHAR characters written to pathBuffer.
		If pathBufferSize is smaller than the required length, no data is written and
		the required length is returned so the caller can allocate a sufficient buffer
		and retry.
		Returns 0 on error: when ".." components navigate above the volume root, when
		both path and basePath are empty, or when path is relative and basePath has no
		volume root, which is always the case when basePathLength is zero.
*/

_Success_(return != 0 && return <= pathBufferSize) SIZE_T FlWin32GetVolumeDirectoryPath(_In_ SIZE_T pathLength, _In_reads_(pathLength) const WCHAR* path, _In_ SIZE_T basePathLength, _In_reads_opt_(basePathLength) _When_(basePathLength != 0, _Pre_notnull_) const WCHAR* basePath, _In_ SIZE_T pathBufferSize, _Out_writes_to_opt_(pathBufferSize, return) WCHAR* pathBuffer);
/*
	Function:
		FlWin32GetVolumeDirectoryPath

	Description:
		This function extracts the volume root directory from a UTF-16 path.
		The volume root is the shortest prefix that identifies the volume: a drive-letter root
		such as "C:\", a UNC share root such as "\\server\share\", or an extended-prefix
		variant such as "\\?\C:\" or "\\?\UNC\server\share\".
		If path is relative and therefore has no volume root, basePath is used instead to
		determine the volume.
		With basePathLength set to zero, the function returns 0 for every path that has no volume
		root, such as "foo" or "\\server", so it tells whether a path is relative. pathBufferSize
		can then be zero and pathBuffer NULL. It also returns 0 for a path whose ".." components
		lead above its volume root.
		The "\\?\" extended prefix is added automatically when the result would exceed
		MAX_PATH - 1 characters, and removed when the result fits within MAX_PATH - 1 characters.
		The root of a volume GUID path such as "\\?\Volume{...}\" always keeps the prefix,
		because it is not valid without it.
		A UNC share root does not need a separator at its end: the volume root of
		"\\server\share", also with the "\\?\UNC\" or "\??\UNC\" prefix, is "\\server\share\".
		A path that begins with two separators but has no share name, such as "\\server", has
		no volume root.
		Separator characters in the result are normalized to "\".
		Neither path nor basePath need to be null-terminated. Only the first pathLength
		characters of path and the first basePathLength characters of basePath are read.

	Parameters:
		pathLength:
			Number of WCHAR characters in path.

		path:
			The UTF-16 path from which to extract the volume root.
			May be relative or absolute.

		basePathLength:
			Number of WCHAR characters in basePath.

		basePath:
			Fallback absolute path used to determine the volume when path is relative.
			May be NULL when basePathLength is zero.

		pathBufferSize:
			Capacity of pathBuffer in WCHAR characters.

		pathBuffer:
			Buffer that receives the volume root path.
			The result is not null-terminated.

	Return value:
		Returns the number of WCHAR characters written to pathBuffer.
		If pathBufferSize is smaller than the required length, no data is written and
		the required length is returned so the caller can allocate a sufficient buffer
		and retry.
		Returns 0 on error: when both path and basePath are empty, when neither contains a
		recognizable volume root, or when ".." components lead above the volume root.
*/

BOOL FlWin32IsPathFullyQualifiedUtf8(_In_ SIZE_T pathLength, _In_reads_(pathLength) const char* path);
/*
	Function:
		FlWin32IsPathFullyQualifiedUtf8

	Description:
		UTF-8 version of FlWin32IsPathFullyQualified.
		This function tests whether a UTF-8 path is fully qualified.
		A fully qualified path has a valid volume root (a drive-letter root such as "C:\",
		a UNC share root such as "\\server\share\", or an extended-prefix variant using
		"\\?\" or "\??\" including volume GUID paths), contains no "." or ".." components,
		contains no empty path components, and does not exceed MAX_PATH - 1 characters
		when measured in UTF-16 code units unless the path already carries an extended
		prefix ("\\?\" or "\??\").
		A UNC share root does not need a separator at its end: "\\server\share" is the same
		volume root as "\\server\share\", also with the "\\?\UNC\" or "\??\UNC\" prefix, so both
		are fully qualified.
		Both "\" and "/" are accepted as path separator characters.
		The path does not need to be null-terminated. Only the first pathLength bytes of path
		are read.

	Parameters:
		pathLength:
			Number of bytes in path.

		path:
			The UTF-8 path to test.

	Return value:
		Returns TRUE if the path is fully qualified, FALSE otherwise.
*/

_Success_(return != 0 && return <= pathBufferSize) SIZE_T FlWin32GetFullyQualifiedPathUtf8(_In_ SIZE_T pathLength, _In_reads_(pathLength) const char* path, _In_ SIZE_T basePathLength, _In_reads_opt_(basePathLength) _When_(basePathLength != 0, _Pre_notnull_) const char* basePath, _In_ SIZE_T pathBufferSize, _Out_writes_to_opt_(pathBufferSize, return) char* pathBuffer);
/*
	Function:
		FlWin32GetFullyQualifiedPathUtf8

	Description:
		UTF-8 version of FlWin32GetFullyQualifiedPath.
		This function resolves a UTF-8 path to a fully qualified path.
		If path is absolute (contains a volume root) it is normalized in place: "." components
		are removed, ".." components are resolved, trailing separators are stripped, and all
		separator characters are normalized to "\".
		If path is relative it is resolved against basePath, which must be absolute. Leading ".."
		components in path consume trailing components of basePath.
		The function never uses the current directory of the calling process. A relative path can
		only be resolved against an absolute basePath: when basePathLength is zero, or when
		basePath has no volume root, a relative path fails and the function returns 0. To resolve
		a relative path against the current directory, pass the current directory as basePath.
		Every path that has no volume root is relative, also one that Windows resolves
		differently. A path that begins with a separator, such as "\foo", is resolved to
		"<basePath>\foo", because empty components are skipped, and not against the root
		directory of the volume of basePath. A path that begins with a drive letter and a colon
		without a separator after them, such as "C:foo", is resolved to "<basePath>\C:foo", and
		not against the current directory of that drive.
		The "\\?\" extended prefix is added automatically when the result would exceed
		MAX_PATH - 1 UTF-16 code units, and removed when the result fits within MAX_PATH - 1
		UTF-16 code units. The MAX_PATH decision uses the UTF-16 encoded length, not the
		UTF-8 byte length.
		A volume GUID path such as "\\?\Volume{...}\" always keeps the prefix, also when path is
		relative to such a basePath, because it is not valid without it.
		For UNC paths the extended form is "\\?\UNC\server\share\...".
		basePath is ignored when path is already absolute.
		A UNC share root does not need a separator at its end. A path such as "\\server\share",
		also with the "\\?\UNC\" or "\??\UNC\" prefix, is the same volume root as
		"\\server\share\", as path and as basePath, and its fully qualified form ends with a
		separator. A path that begins with two separators but has no share name, such as
		"\\server", has no volume root.
		Both "\" and "/" are accepted as separator characters in both path and basePath.
		Neither path nor basePath need to be null-terminated. Only the first pathLength bytes
		of path and the first basePathLength bytes of basePath are read.

	Parameters:
		pathLength:
			Number of bytes in path.

		path:
			The UTF-8 path to resolve. May be relative or absolute.

		basePathLength:
			Number of bytes in basePath.

		basePath:
			The absolute base directory path used when path is relative.
			Must be absolute when path is relative.
			Ignored when path is already absolute.
			May be NULL when basePathLength is zero.

		pathBufferSize:
			Capacity of pathBuffer in bytes.

		pathBuffer:
			Buffer that receives the fully qualified path.
			The result is not null-terminated.

	Return value:
		Returns the number of bytes written to pathBuffer.
		If pathBufferSize is smaller than the required length, no data is written and
		the required length is returned so the caller can allocate a sufficient buffer
		and retry.
		Returns 0 on error: when ".." components navigate above the volume root, when
		both path and basePath are empty, or when path is relative and basePath has no
		volume root, which is always the case when basePathLength is zero.
*/

_Success_(return != 0 && return <= pathBufferSize) SIZE_T FlWin32GetVolumeDirectoryPathUtf8(_In_ SIZE_T pathLength, _In_reads_(pathLength) const char* path, _In_ SIZE_T basePathLength, _In_reads_opt_(basePathLength) _When_(basePathLength != 0, _Pre_notnull_) const char* basePath, _In_ SIZE_T pathBufferSize, _Out_writes_to_opt_(pathBufferSize, return) char* pathBuffer);
/*
	Function:
		FlWin32GetVolumeDirectoryPathUtf8

	Description:
		UTF-8 version of FlWin32GetVolumeDirectoryPath.
		This function extracts the volume root directory from a UTF-8 path.
		The volume root is the shortest prefix that identifies the volume: a drive-letter root
		such as "C:\", a UNC share root such as "\\server\share\", or an extended-prefix
		variant such as "\\?\C:\" or "\\?\UNC\server\share\".
		If path is relative and therefore has no volume root, basePath is used instead to
		determine the volume.
		With basePathLength set to zero, the function returns 0 for every path that has no volume
		root, such as "foo" or "\\server", so it tells whether a path is relative. pathBufferSize
		can then be zero and pathBuffer NULL. It also returns 0 for a path whose ".." components
		lead above its volume root.
		The "\\?\" extended prefix is added automatically when the result would exceed
		MAX_PATH - 1 UTF-16 code units, and removed when the result fits within MAX_PATH - 1
		UTF-16 code units. The MAX_PATH decision uses the UTF-16 encoded length, not the
		UTF-8 byte length.
		The root of a volume GUID path such as "\\?\Volume{...}\" always keeps the prefix,
		because it is not valid without it.
		A UNC share root does not need a separator at its end: the volume root of
		"\\server\share", also with the "\\?\UNC\" or "\??\UNC\" prefix, is "\\server\share\".
		A path that begins with two separators but has no share name, such as "\\server", has
		no volume root.
		Separator characters in the result are normalized to "\".
		Neither path nor basePath need to be null-terminated. Only the first pathLength bytes
		of path and the first basePathLength bytes of basePath are read.

	Parameters:
		pathLength:
			Number of bytes in path.

		path:
			The UTF-8 path from which to extract the volume root.
			May be relative or absolute.

		basePathLength:
			Number of bytes in basePath.

		basePath:
			Fallback absolute path used to determine the volume when path is relative.
			May be NULL when basePathLength is zero.

		pathBufferSize:
			Capacity of pathBuffer in bytes.

		pathBuffer:
			Buffer that receives the volume root path.
			The result is not null-terminated.

	Return value:
		Returns the number of bytes written to pathBuffer.
		If pathBufferSize is smaller than the required length, no data is written and
		the required length is returned so the caller can allocate a sufficient buffer
		and retry.
		Returns 0 on error: when both path and basePath are empty, when neither contains a
		recognizable volume root, or when ".." components lead above the volume root.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_WIN32_FILE_PATH_H
