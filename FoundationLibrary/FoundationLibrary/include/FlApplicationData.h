/*
	Application data directory library by Santtu S. Nyman.

	Version history
		version 0.13.0 2026-11-26
			Relative paths are accepted by the file and directory functions and resolved against the
			current directory.
		version 0.12.0 2026-11-25
			Added FlListDirectoryUtf8.
		version 0.11.0 2026-11-24
			Added FlListDirectoryUtf16.
		version 0.10.0 2026-11-24
			Added FlDeleteDirectoryUtf8.
		version 0.9.0 2026-11-24
			Added FlDeleteDirectoryUtf16.
		version 0.8.0 2026-11-19
			Added FlCreateDirectoryUtf8.
		version 0.7.0 2026-11-19
			Added FlCreateDirectoryUtf16.
		version 0.6.0 2026-11-15
			Added FlSaveFileUtf8.
		version 0.5.0 2026-11-15
			Added FlSaveFileUtf16.
		version 0.4.0 2026-11-15
			Added FlLoadFileUtf8.
		version 0.3.0 2026-11-15
			Added FlLoadFileUtf16.
		version 0.2.0 2026-11-14
			Added the UTF-8 versions of the functions.
		version 0.1.0 2026-11-14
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
*/

#ifndef FL_APPLICATION_DATA_H
#define FL_APPLICATION_DATA_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <Windows.h>
#include "FlHRESULT.h"
#include "FlSAL.h"

HRESULT FlGetProgramDirectoryPathUtf16(_In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) WCHAR* pathBuffer, _Out_ size_t* pathLength);
/*
	Function:
		FlGetProgramDirectoryPathUtf16

	Description:
		This function retrieves the UTF-16 path of the directory that contains the executable file
		of the calling process.
		The directory is that of the executable file of the process, as GetModuleFileNameW reports
		it for the module handle GetModuleHandleW(NULL), not that of the module that calls this
		function. A DLL that calls this function receives the directory of the executable that
		loaded it.
		The path is fully qualified and uses "\" as its path separator. It does not end with a path
		separator, unless the directory is the root directory of a volume, such as "C:\". When the
		path is longer than MAX_PATH - 1 characters, it carries the "\\?\" extended-length prefix.
		The path is not null-terminated.
		To determine the required buffer size, call this function with pathBufferSize set to 0 and
		pathBuffer set to NULL. The function then returns
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and the required number of WCHARs in
		pathLength, after which the caller can allocate the buffer and call the function again.

	Parameters:
		pathBufferSize:
			Capacity of pathBuffer in WCHARs (UTF-16 code units).
			Pass 0 to query the required buffer size without writing any output.

		pathBuffer:
			Pointer to the buffer that receives the path. The path is not null-terminated.
			Nothing is written to the buffer unless the function returns S_OK.
			May be NULL when pathBufferSize is 0.

		pathLength:
			Pointer to a variable that receives the length of the path in WCHARs (UTF-16 code
			units).
			If the function returns S_OK, this is the number of WCHARs written to pathBuffer.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the
			required capacity of pathBuffer.
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

	Return value:
		Returns S_OK if the path was written to pathBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if pathBufferSize is smaller than the
		length of the path. This includes every call made with pathBufferSize set to 0.
		Returns E_INVALIDARG if pathLength is NULL, or if pathBuffer is NULL and pathBufferSize is
		not 0.
		Returns E_OUTOFMEMORY if the temporary buffer for the path can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the path would be longer than
		UNICODE_STRING_MAX_CHARS (32767) characters.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) if the path that the system reports for the
		executable file is not a fully qualified path.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that
		GetModuleFileNameW reports, if the path can not be retrieved from the system.
*/

HRESULT FlGetApplicationDataDirectoryPathUtf16(_In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) WCHAR* pathBuffer, _Out_ size_t* pathLength);
/*
	Function:
		FlGetApplicationDataDirectoryPathUtf16

	Description:
		This function retrieves the UTF-16 path of the directory where the calling process stores
		its application data for the current user. The path is

			<local application data directory>\<CompanyName>\<ProductName>

		where CompanyName and ProductName are the strings of those names in the version resource
		(VS_VERSIONINFO) of the executable file of the calling process. When the version resource
		holds the strings in more than one language, language neutral strings are preferred, then
		US English strings, then other English strings.

		The local application data directory is the value of the LOCALAPPDATA environment variable
		of the calling process, which typically is "C:\Users\<user name>\AppData\Local". If that
		variable is not defined, is empty or is not a fully qualified path, the profile directory of
		the user of the calling process, as GetUserProfileDirectoryW reports it, is used instead.
		Userenv.dll, which provides GetUserProfileDirectoryW, is loaded from the system directory
		only in that case, and it is unloaded again before the function returns.

		If the version resource has no usable CompanyName, that directory is left out of the path.
		If the version resource has no usable ProductName, the file name of the executable file of
		the calling process, such as "Program.exe", is used in its place. A string is not usable
		when it is empty or when it can not be used as the name of a directory: when it is longer
		than 255 characters, contains a control character or any of the characters < > : " / \ | ?
		*, ends with a period or a space, or is a name that Windows reserves for a device, such as
		"CON", "NUL", "COM1" or "LPT1", alone or followed by an extension. This keeps a version
		resource from directing the path outside the local application data directory. An
		executable file without a version resource has neither string.

		The function does not create any directory.
		The path is fully qualified and uses "\" as its path separator. It does not end with a path
		separator. When the path is longer than MAX_PATH - 1 characters, it carries the "\\?\"
		extended-length prefix.
		The path is not null-terminated.
		To determine the required buffer size, call this function with pathBufferSize set to 0 and
		pathBuffer set to NULL. The function then returns
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and the required number of WCHARs in
		pathLength, after which the caller can allocate the buffer and call the function again.

	Parameters:
		pathBufferSize:
			Capacity of pathBuffer in WCHARs (UTF-16 code units).
			Pass 0 to query the required buffer size without writing any output.

		pathBuffer:
			Pointer to the buffer that receives the path. The path is not null-terminated.
			Nothing is written to the buffer unless the function returns S_OK.
			May be NULL when pathBufferSize is 0.

		pathLength:
			Pointer to a variable that receives the length of the path in WCHARs (UTF-16 code
			units).
			If the function returns S_OK, this is the number of WCHARs written to pathBuffer.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the
			required capacity of pathBuffer.
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

	Return value:
		Returns S_OK if the path was written to pathBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if pathBufferSize is smaller than the
		length of the path. This includes every call made with pathBufferSize set to 0.
		Returns E_INVALIDARG if pathLength is NULL, or if pathBuffer is NULL and pathBufferSize is
		not 0.
		Returns E_OUTOFMEMORY if the temporary buffers for the path can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the path would be longer than
		UNICODE_STRING_MAX_CHARS (32767) characters.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) if the user profile directory is used and
		it is not a fully qualified path.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_NAME) if the file name of the executable file is
		needed and it can not be used as the name of a directory.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that the
		system reports, if Userenv.dll can not be loaded, or if GetUserProfileDirectoryW or
		GetModuleFileNameW fails.
*/

HRESULT FlGetProgramDirectoryPathUtf8(_In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) char* pathBuffer, _Out_ size_t* pathLength);
/*
	Function:
		FlGetProgramDirectoryPathUtf8

	Description:
		UTF-8 version of FlGetProgramDirectoryPathUtf16.
		This function retrieves the UTF-8 path of the directory that contains the executable file
		of the calling process. The path is the one that FlGetProgramDirectoryPathUtf16 retrieves,
		converted from UTF-16 to UTF-8 with FlConvertUtf16ToUtf8.
		The directory is that of the executable file of the process, as GetModuleFileNameW reports
		it for the module handle GetModuleHandleW(NULL), not that of the module that calls this
		function. A DLL that calls this function receives the directory of the executable that
		loaded it.
		The path is fully qualified and uses "\" as its path separator. It does not end with a path
		separator, unless the directory is the root directory of a volume, such as "C:\". When the
		UTF-16 form of the path is longer than MAX_PATH - 1 UTF-16 code units, the path carries the
		"\\?\" extended-length prefix. The MAX_PATH decision uses the UTF-16 length of the path, not
		its UTF-8 length.
		The path is not null-terminated.
		To determine the required buffer size, call this function with pathBufferSize set to 0 and
		pathBuffer set to NULL. The function then returns
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and the required number of bytes in
		pathLength, after which the caller can allocate the buffer and call the function again.

	Parameters:
		pathBufferSize:
			Capacity of pathBuffer in bytes (UTF-8 code units).
			Pass 0 to query the required buffer size without writing any output.

		pathBuffer:
			Pointer to the buffer that receives the path. The path is not null-terminated.
			Nothing is written to the buffer unless the function returns S_OK.
			May be NULL when pathBufferSize is 0.

		pathLength:
			Pointer to a variable that receives the length of the path in bytes (UTF-8 code
			units).
			If the function returns S_OK, this is the number of bytes written to pathBuffer.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the
			required capacity of pathBuffer.
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

	Return value:
		Returns S_OK if the path was written to pathBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if pathBufferSize is smaller than the
		length of the path. This includes every call made with pathBufferSize set to 0.
		Returns E_INVALIDARG if pathLength is NULL, or if pathBuffer is NULL and pathBufferSize is
		not 0.
		Returns E_OUTOFMEMORY if the temporary buffers for the path can not be allocated.
		Returns any other failure HRESULT that FlGetProgramDirectoryPathUtf16 returns, for the same
		reasons.
*/

HRESULT FlGetApplicationDataDirectoryPathUtf8(_In_ size_t pathBufferSize, _Out_writes_to_opt_(pathBufferSize, *pathLength) char* pathBuffer, _Out_ size_t* pathLength);
/*
	Function:
		FlGetApplicationDataDirectoryPathUtf8

	Description:
		UTF-8 version of FlGetApplicationDataDirectoryPathUtf16.
		This function retrieves the UTF-8 path of the directory where the calling process stores
		its application data for the current user. The path is the one that
		FlGetApplicationDataDirectoryPathUtf16 retrieves, converted from UTF-16 to UTF-8 with
		FlConvertUtf16ToUtf8. That function documents how the path is formed:

			<local application data directory>\<CompanyName>\<ProductName>

		where the local application data directory is the value of the LOCALAPPDATA environment
		variable, or the user profile directory when that variable can not be used, and
		CompanyName and ProductName come from the version resource of the executable file of the
		calling process, with the file name of the executable file in place of a missing
		ProductName.
		The function does not create any directory.
		The path is fully qualified and uses "\" as its path separator. It does not end with a path
		separator. When the UTF-16 form of the path is longer than MAX_PATH - 1 UTF-16 code units,
		the path carries the "\\?\" extended-length prefix. The MAX_PATH decision uses the UTF-16
		length of the path, not its UTF-8 length.
		The path is not null-terminated.
		To determine the required buffer size, call this function with pathBufferSize set to 0 and
		pathBuffer set to NULL. The function then returns
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and the required number of bytes in
		pathLength, after which the caller can allocate the buffer and call the function again.

	Parameters:
		pathBufferSize:
			Capacity of pathBuffer in bytes (UTF-8 code units).
			Pass 0 to query the required buffer size without writing any output.

		pathBuffer:
			Pointer to the buffer that receives the path. The path is not null-terminated.
			Nothing is written to the buffer unless the function returns S_OK.
			May be NULL when pathBufferSize is 0.

		pathLength:
			Pointer to a variable that receives the length of the path in bytes (UTF-8 code
			units).
			If the function returns S_OK, this is the number of bytes written to pathBuffer.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the
			required capacity of pathBuffer.
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

	Return value:
		Returns S_OK if the path was written to pathBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if pathBufferSize is smaller than the
		length of the path. This includes every call made with pathBufferSize set to 0.
		Returns E_INVALIDARG if pathLength is NULL, or if pathBuffer is NULL and pathBufferSize is
		not 0.
		Returns E_OUTOFMEMORY if the temporary buffers for the path can not be allocated.
		Returns any other failure HRESULT that FlGetApplicationDataDirectoryPathUtf16 returns, for
		the same reasons.
*/

HRESULT FlLoadFileUtf16(_In_ size_t filePathLength, _In_reads_(filePathLength) const WCHAR* filePath, _In_ size_t bufferSize, _Out_writes_bytes_to_opt_(bufferSize, *fileSize) void* buffer, _Out_ size_t* fileSize);
/*
	Function:
		FlLoadFileUtf16

	Description:
		This function loads the entire content of a file into a buffer that the caller provides,
		and reports the size of the file.
		The file is named by a UTF-16 path. The content is copied to the buffer as it is stored in
		the file, as binary data: no character encoding conversion is made and no terminating null
		character is appended.
		The path is either fully qualified, as FlWin32IsPathFullyQualified defines it, except that
		it may contain "." and ".." components and may be longer than MAX_PATH - 1 characters
		without the "\\?\" extended-length prefix, or relative. A path is relative when it has no
		volume root, such as "C:\" or "\\server\share\", and does not begin with the "\\?\"
		prefix. A relative path is resolved against the current directory of the calling
		process, as GetCurrentDirectoryW reports it during the call. The current directory is
		shared by all threads of the process, so the file that a relative path names depends on the
		current directory at the time of the call. A path that begins with a path separator, such
		as "\file", or with a drive letter and a colon without a path separator after them, such as
		"C:file", also has no volume root, and unlike in Windows it is resolved against the current
		directory like any other relative path.
		The path is normalized with FlWin32GetFullyQualifiedPath before the file is opened, which
		resolves "." and ".." components and adds the "\\?\" prefix when it is needed. Both "\" and
		"/" are accepted as path separators.
		Only a file on a disk can be loaded. A path that names anything else, such as a pipe or a
		device, is rejected.
		The file is opened for reading and shared with other readers only. The function fails with
		HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) if the file is open for writing, and the file
		can not be opened for writing while the function is loading it.
		The size of the file is reported in fileSize also when the file does not fit in the buffer.
		The function then returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and writes no part
		of the file to the buffer.
		To determine the required buffer size, call this function with bufferSize set to 0 and
		buffer set to NULL. Unless the file is empty, the function then returns
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and the size of the file in bytes in fileSize,
		after which the caller can allocate the buffer and call the function again. The size of the
		file can change between the two calls if the file is written to in the meantime, so the
		second call can also return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), with the new size
		of the file in fileSize.
		An empty file fits in a buffer of any size, so for an empty file the function returns S_OK
		and 0 in fileSize, also when bufferSize is 0.
		The function does not modify the file.

	Parameters:
		filePathLength:
			Length of filePath in WCHARs (UTF-16 code units), not including any terminating null
			character.
			Must not be 0.

		filePath:
			Pointer to the UTF-16 path of the file to load, which is fully qualified or relative to
			the current directory. The path does not need to be null-terminated, and it must not
			contain a null character within filePathLength.
			Must not be NULL.

		bufferSize:
			Capacity of buffer in bytes.
			Pass 0 to query the size of the file without loading its content.

		buffer:
			Pointer to the buffer that receives the content of the file. The content is not
			null-terminated.
			Nothing is written to the buffer if the function returns E_INVALIDARG or
			HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER). If the function fails for any other
			reason, the content of the buffer is undefined.
			May be NULL when bufferSize is 0.

		fileSize:
			Pointer to a variable that receives the size of the file in bytes.
			If the function returns S_OK, this is the number of bytes written to buffer, which is
			the size of the file.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the size
			of the file, which is the required capacity of buffer.
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

	Return value:
		Returns S_OK if the entire content of the file was written to buffer. This includes every
		call made for an empty file with valid arguments.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if bufferSize is smaller than the
		size of the file. This includes every call made with bufferSize set to 0 for a file that
		is not empty.
		Returns E_INVALIDARG if filePath is NULL, if filePathLength is 0, if filePath contains a
		null character, if fileSize is NULL, or if buffer is NULL and bufferSize is not 0.
		Returns E_OUTOFMEMORY if the temporary buffers for the path can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) if the path can not be normalized to a fully
		qualified path, such as when its ".." components lead above the root directory of its
		volume, or above that of the current directory when the path is relative.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the path, or its normalized form
		with the extended-length prefix, is longer than UNICODE_STRING_MAX_CHARS (32767)
		characters. The normalized form of a relative path includes the current directory.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that
		GetCurrentDirectoryW reports, if the path is relative and the current directory can not be
		retrieved.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE) if the path names something that is not a
		file on a disk, such as a pipe or a device.
		Returns HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE) if the size of the file can not be
		represented in size_t, which is possible only when size_t is 32 bits wide and the file is
		4 GB or larger.
		Returns HRESULT_FROM_WIN32(ERROR_HANDLE_EOF) if the file ends before as many bytes as its
		size have been read.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that the
		system reports, if the file can not be opened or read, such as
		HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND),
		HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) or HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION).
*/

HRESULT FlLoadFileUtf8(_In_ size_t filePathLength, _In_reads_(filePathLength) const char* filePath, _In_ size_t bufferSize, _Out_writes_bytes_to_opt_(bufferSize, *fileSize) void* buffer, _Out_ size_t* fileSize);
/*
	Function:
		FlLoadFileUtf8

	Description:
		UTF-8 version of FlLoadFileUtf16.
		This function loads the entire content of a file into a buffer that the caller provides,
		and reports the size of the file. The file is named by a UTF-8 path, which is converted
		from UTF-8 to UTF-16 with FlConvertUtf8ToUtf16 and then loaded with FlLoadFileUtf16. That
		function documents how the path is interpreted and how the file is loaded: the path is
		fully qualified or relative to the current directory of the calling process, only a file
		on a disk can be loaded, and the file is shared with other readers only.
		The path must be valid UTF-8. A path that holds an invalid UTF-8 sequence is rejected
		instead of being converted with the Unicode replacement character U+FFFD in place of the
		sequence, because the converted path would name a different file. A path that holds the
		character U+FFFD itself, correctly encoded, is accepted.
		Only the path is UTF-8. The content of the file is copied to the buffer as it is stored in
		the file, as binary data: no character encoding conversion is made and no terminating null
		character is appended.
		The size of the file is reported in fileSize also when the file does not fit in the buffer.
		The function then returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and writes no part
		of the file to the buffer.
		To determine the required buffer size, call this function with bufferSize set to 0 and
		buffer set to NULL. Unless the file is empty, the function then returns
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and the size of the file in bytes in fileSize,
		after which the caller can allocate the buffer and call the function again. The size of the
		file can change between the two calls if the file is written to in the meantime, so the
		second call can also return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), with the new size
		of the file in fileSize.
		An empty file fits in a buffer of any size, so for an empty file the function returns S_OK
		and 0 in fileSize, also when bufferSize is 0.
		The function does not modify the file.

	Parameters:
		filePathLength:
			Length of filePath in bytes (UTF-8 code units), not including any terminating null
			character.
			Must not be 0.

		filePath:
			Pointer to the UTF-8 path of the file to load, which is fully qualified or relative to
			the current directory. The path does not need to be null-terminated, and it must not
			contain a null character within filePathLength.
			Must not be NULL.

		bufferSize:
			Capacity of buffer in bytes.
			Pass 0 to query the size of the file without loading its content.

		buffer:
			Pointer to the buffer that receives the content of the file. The content is not
			null-terminated.
			Nothing is written to the buffer if the function returns E_INVALIDARG or
			HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER). If the function fails for any other
			reason, the content of the buffer is undefined.
			May be NULL when bufferSize is 0.

		fileSize:
			Pointer to a variable that receives the size of the file in bytes.
			If the function returns S_OK, this is the number of bytes written to buffer, which is
			the size of the file.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the size
			of the file, which is the required capacity of buffer.
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

	Return value:
		Returns S_OK if the entire content of the file was written to buffer. This includes every
		call made for an empty file with valid arguments.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if bufferSize is smaller than the
		size of the file. This includes every call made with bufferSize set to 0 for a file that
		is not empty.
		Returns E_INVALIDARG if filePath is NULL, if filePathLength is 0, if filePath contains a
		null character, if fileSize is NULL, or if buffer is NULL and bufferSize is not 0.
		Returns E_OUTOFMEMORY if the temporary buffers for the path can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) if the path is not valid UTF-8.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the UTF-16 form of the path, or
		its normalized form with the extended-length prefix, is longer than
		UNICODE_STRING_MAX_CHARS (32767) UTF-16 code units. This includes every path that is
		longer than 3 * 32767 bytes, whether it is valid UTF-8 or not, because no shorter UTF-16
		path has a UTF-8 form of that length.
		Returns any other failure HRESULT that FlLoadFileUtf16 returns, for the same reasons.
*/

HRESULT FlSaveFileUtf16(_In_ size_t filePathLength, _In_reads_(filePathLength) const WCHAR* filePath, _In_ size_t fileDataSize, _In_reads_bytes_opt_(fileDataSize) const void* fileData);
/*
	Function:
		FlSaveFileUtf16

	Description:
		This function saves data to a file. The file is created if it does not exist, and it is
		replaced if it does. When the function succeeds, the content of the file is exactly the
		data of the caller.
		The file is named by a UTF-16 path. The data is written to the file as it is, as binary
		data: no character encoding conversion is made and no terminating null character is
		appended.
		The file is replaced as a whole. The data is first written to a temporary file in the
		directory of the file, and the temporary file is renamed to the name of the file only when
		all of the data has been written and flushed to the disk. A file that already has the name
		is replaced by that rename. The path therefore names either the previous file or the
		complete new file at every moment, and never a partially written file. If the function
		fails, a file that already exists is left as it was.
		The name of the temporary file is a random name of FL_RANDOM_FILE_NAME_LENGTH (8)
		characters, without an extension, that FlCreateRandomFileName generates. The temporary file
		is created only if nothing in the directory has that name, so it never replaces another
		file. The calling process needs the access rights to create a file in the directory, also
		when the file that is saved already exists.
		The temporary file is marked for deletion from the moment it is created until all of the
		data has been written and flushed. If the function fails, or if the calling process ends
		while the data is being written, the system deletes the temporary file. Only if the rename
		fails and the temporary file can then not be deleted either, which the function attempts
		twice in different ways, is the temporary file left in the directory.
		The path is either fully qualified, as FlWin32IsPathFullyQualified defines it, except that
		it may contain "." and ".." components and may be longer than MAX_PATH - 1 characters
		without the "\\?\" extended-length prefix, or relative. A path is relative when it has no
		volume root, such as "C:\" or "\\server\share\", and does not begin with the "\\?\"
		prefix. A relative path is resolved against the current directory of the calling
		process, as GetCurrentDirectoryW reports it during the call. The current directory is
		shared by all threads of the process, so the file that a relative path names depends on the
		current directory at the time of the call. A path that begins with a path separator, such
		as "\file", or with a drive letter and a colon without a path separator after them, such as
		"C:file", also has no volume root, and unlike in Windows it is resolved against the current
		directory like any other relative path.
		The path is normalized with FlWin32GetFullyQualifiedPath before it is used, which resolves
		"." and ".." components, removes path separators from the end of the path and adds the
		"\\?\" prefix when it is needed. Both "\" and "/" are accepted as path separators.
		The directory of the file must exist. The function does not create any directory.
		Only a file on a disk can be saved. A path that names anything else, such as a pipe or a
		device, is not saved: the system usually fails to create the temporary file next to it,
		and the function returns the error of the system. A path that names an alternate data
		stream of a file is not supported either.
		The saved file is a new file and not the previous file with new content. The attributes,
		the security descriptor, the alternate data streams and the creation time of a file that
		is replaced are not carried over: the new file has the attribute and the security
		descriptor that a file created in the directory gets. Other hard links to a file that is
		replaced keep the previous content.
		A file that already exists can not be replaced while it is read-only or while it is open,
		in the calling process or in any other process, whatever sharing the file was opened with.
		The function then fails, typically with HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED).
		While the function is saving the file, the temporary file is not shared. A file that has
		just been saved can for that reason fail to open with
		HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) for the short time between the rename and the
		return of this function.

	Parameters:
		filePathLength:
			Length of filePath in WCHARs (UTF-16 code units), not including any terminating null
			character.
			Must not be 0.

		filePath:
			Pointer to the UTF-16 path of the file to save, which is fully qualified or relative to
			the current directory. The path does not need to be null-terminated, and it must not
			contain a null character within filePathLength.
			Must not be NULL.

		fileDataSize:
			Size of the data at fileData in bytes, which becomes the size of the file.
			Pass 0 to save an empty file.

		fileData:
			Pointer to the data to save.
			May be NULL when fileDataSize is 0.

	Return value:
		Returns S_OK if the file was saved. The file then holds exactly the fileDataSize bytes at
		fileData.
		Returns E_INVALIDARG if filePath is NULL, if filePathLength is 0, if filePath contains a
		null character, or if fileData is NULL and fileDataSize is not 0.
		Returns E_OUTOFMEMORY if the temporary buffers for the paths can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) if the path can not be normalized to a fully
		qualified path, such as when its ".." components lead above the root directory of its
		volume, or above that of the current directory when the path is relative.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that
		GetCurrentDirectoryW reports, if the path is relative and the current directory can not be
		retrieved.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_NAME) if the path has no file name, which is the
		case when it names the root directory of a volume, such as "C:\". The system typically
		reports the same error for a path that names an alternate data stream.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the path, its normalized form
		with the extended-length prefix, or the path of the temporary file is longer than
		UNICODE_STRING_MAX_CHARS (32767) characters. The path of the temporary file is longer than
		the path of the file when the file name is shorter than FL_RANDOM_FILE_NAME_LENGTH (8)
		characters. The normalized form of a relative path includes the current directory.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE) if the system creates the temporary file as
		something that is not a file on a disk. A path that names a pipe or a device usually fails
		earlier, with the error that the system reports when the temporary file can not be created
		or marked for deletion.
		Returns HRESULT_FROM_WIN32(ERROR_FILE_EXISTS) if every random name that was tried for the
		temporary file was already in use in the directory.
		Returns HRESULT_FROM_WIN32(ERROR_WRITE_FAULT) if the system reports that it wrote none of
		the data that it was given, without reporting an error.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that the
		system reports, if the temporary file can not be created, written, flushed or renamed, such
		as HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) if the directory of the file does not exist,
		HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) if the calling process may not create a file in the
		directory, or if the path names a directory, a read-only file or a file that is open, or
		HRESULT_FROM_WIN32(ERROR_DISK_FULL) if the data does not fit on the disk.
*/

HRESULT FlSaveFileUtf8(_In_ size_t filePathLength, _In_reads_(filePathLength) const char* filePath, _In_ size_t fileDataSize, _In_reads_bytes_opt_(fileDataSize) const void* fileData);
/*
	Function:
		FlSaveFileUtf8

	Description:
		UTF-8 version of FlSaveFileUtf16.
		This function saves data to a file. The file is created if it does not exist, and it is
		replaced if it does. The file is named by a UTF-8 path, which is converted from UTF-8 to
		UTF-16 with FlConvertUtf8ToUtf16 and then saved with FlSaveFileUtf16. That function
		documents how the path is interpreted and how the file is saved: the path is fully
		qualified or relative to the current directory of the calling process, the directory of
		the file must exist, the data is written to a temporary file with a random name in that
		directory and flushed to the disk, and the temporary file is then renamed to the name of
		the file, which replaces a file that already has the name. The path therefore names either
		the previous file or the complete new file at every moment, and if the function fails, a
		file that already exists is left as it was.
		The path must be valid UTF-8. A path that holds an invalid UTF-8 sequence is rejected
		instead of being converted with the Unicode replacement character U+FFFD in place of the
		sequence, because the converted path would name a different file. A path that holds the
		character U+FFFD itself, correctly encoded, is accepted.
		Only the path is UTF-8. The data is written to the file as it is, as binary data: no
		character encoding conversion is made and no terminating null character is appended.
		The saved file is a new file and not the previous file with new content, so the
		attributes, the security descriptor and the alternate data streams of a file that is
		replaced are not carried over.
		A file that already exists can not be replaced while it is read-only or while it is open,
		in the calling process or in any other process, whatever sharing the file was opened with.
		The function then fails, typically with HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED).

	Parameters:
		filePathLength:
			Length of filePath in bytes (UTF-8 code units), not including any terminating null
			character.
			Must not be 0.

		filePath:
			Pointer to the UTF-8 path of the file to save, which is fully qualified or relative to
			the current directory. The path does not need to be null-terminated, and it must not
			contain a null character within filePathLength.
			Must not be NULL.

		fileDataSize:
			Size of the data at fileData in bytes, which becomes the size of the file.
			Pass 0 to save an empty file.

		fileData:
			Pointer to the data to save.
			May be NULL when fileDataSize is 0.

	Return value:
		Returns S_OK if the file was saved. The file then holds exactly the fileDataSize bytes at
		fileData.
		Returns E_INVALIDARG if filePath is NULL, if filePathLength is 0, if filePath contains a
		null character, or if fileData is NULL and fileDataSize is not 0.
		Returns E_OUTOFMEMORY if the temporary buffers for the paths can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) if the path is not valid UTF-8.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the UTF-16 form of the path, its
		normalized form with the extended-length prefix, or the path of the temporary file is
		longer than UNICODE_STRING_MAX_CHARS (32767) UTF-16 code units. This includes every path
		that is longer than 3 * 32767 bytes, whether it is valid UTF-8 or not, because no shorter
		UTF-16 path has a UTF-8 form of that length.
		Returns any other failure HRESULT that FlSaveFileUtf16 returns, for the same reasons.
*/

HRESULT FlCreateDirectoryUtf16(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath);
/*
	Function:
		FlCreateDirectoryUtf16

	Description:
		This function creates a directory, together with every directory on its path that does not
		exist yet. If the directory already exists, the function creates nothing and returns
		HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS).
		The directory is named by a UTF-16 path.
		The new directories appear at once. The function first finds the longest part of the path
		that exists. The first directory after that part is created with a random name of
		FL_RANDOM_FILE_NAME_LENGTH (8) characters, without an extension, that
		FlCreateRandomFileName generates, and the other missing directories are created inside it.
		Only when all of them exist is the directory with the random name renamed to its real name.
		The path therefore names either no new directory or every new directory at every moment,
		and if the function fails, nothing that it created is left under the real names. The
		calling process needs the access rights to create a directory in the longest existing part
		of the path.
		If the function fails, it removes the directories that it created. Only if the calling
		process ends while the function is running, or if a directory can not be removed, is a
		directory with a random name left in the longest existing part of the path. Unlike a file,
		a directory that has contents can not be marked to be deleted by the system when the
		process ends.
		Every name of a directory that is created is validated before anything is created. A name
		is rejected when it can not be used as the name of a directory: when it is longer than 255
		characters, contains a control character or any of the characters < > : " / \ | ? *, ends
		with a period or a space, or is a name that Windows reserves for a device, such as "CON",
		"NUL", "COM1" or "LPT1", alone or followed by an extension. Windows would remove periods and
		spaces from the end of a name, so such a name is rejected instead of being created as
		something else.
		The path is either fully qualified, as FlWin32IsPathFullyQualified defines it, except that
		it may contain "." and ".." components and may be longer than MAX_PATH - 1 characters
		without the "\\?\" extended-length prefix, or relative. A path is relative when it has no
		volume root, such as "C:\" or "\\server\share\", and does not begin with the "\\?\"
		prefix. A relative path is resolved against the current directory of the calling
		process, as GetCurrentDirectoryW reports it during the call. The current directory is
		shared by all threads of the process, so the directory that a relative path names depends
		on the current directory at the time of the call. A path that begins with a path separator,
		such as "\dir", or with a drive letter and a colon without a path separator after them,
		such as "C:dir", also has no volume root, and unlike in Windows it is resolved against the
		current directory like any other relative path.
		The path is normalized with FlWin32GetFullyQualifiedPath, which resolves "." and ".."
		components and removes path separators from the end of the path, and the function then
		uses it with the "\\?\" prefix whatever its length is. Both "\" and "/" are accepted as
		path separators. A path in the device namespace "\\.\" is not accepted.
		If another process creates directories of the same path at the same time, so that the
		rename finds the real name already in use, the function removes what it created and tries
		again from the directories that then exist, up to 4 times in all.
		The rename can fail with HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) if another process, such
		as an indexing or an antivirus service, has one of the new directories open at that moment.

	Parameters:
		directoryPathLength:
			Length of directoryPath in WCHARs (UTF-16 code units), not including any terminating
			null character.
			Must not be 0.

		directoryPath:
			Pointer to the UTF-16 path of the directory to create, which is fully qualified or
			relative to the current directory. The path does not need to be null-terminated, and it
			must not contain a null character within directoryPathLength.
			Must not be NULL.

	Return value:
		Returns S_OK if the directory and every missing directory on its path were created.
		Returns HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) if the directory already exists. This
		includes the root directory of a volume, such as "C:\". Nothing is created.
		Returns E_INVALIDARG if directoryPath is NULL, if directoryPathLength is 0, or if
		directoryPath contains a null character.
		Returns E_OUTOFMEMORY if the temporary buffers for the paths can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) if the path can not be normalized to a fully
		qualified path, such as when its ".." components lead above the root directory of its
		volume, or above that of the current directory when the path is relative, or if it is a
		path in the device namespace.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that
		GetCurrentDirectoryW reports, if the path is relative and the current directory can not be
		retrieved. Nothing is created.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the path with the extended-length
		prefix, or the path in which the first missing directory has its random name, is longer
		than UNICODE_STRING_MAX_CHARS (32767) characters. The latter is longer when the name of the
		first missing directory is shorter than FL_RANDOM_FILE_NAME_LENGTH (8) characters. For a
		relative path, both of these paths include the current directory.
		Returns HRESULT_FROM_WIN32(ERROR_FILE_EXISTS) if the path names something that is not a
		directory, such as a file. Nothing is created.
		Returns HRESULT_FROM_WIN32(ERROR_DIRECTORY) if a part of the path that exists is not a
		directory, such as a file. Nothing is created.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_NAME) if the name of a directory that would be
		created can not be used as the name of a directory. Nothing is created.
		Returns HRESULT_FROM_WIN32(ERROR_CANNOT_MAKE) if every random name that was tried for the
		first missing directory was already in use, or if other processes kept creating
		directories of the same path in all 4 attempts.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that the
		system reports, if it can not tell whether a part of the path exists, or if a directory can
		not be created, opened or renamed, such as HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) if the
		volume does not exist, or HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) if the calling process may
		not create a directory in the longest existing part of the path.
*/

HRESULT FlCreateDirectoryUtf8(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const char* directoryPath);
/*
	Function:
		FlCreateDirectoryUtf8

	Description:
		UTF-8 version of FlCreateDirectoryUtf16.
		This function creates a directory, together with every directory on its path that does not
		exist yet. If the directory already exists, the function creates nothing and returns
		HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS). The directory is named by a UTF-8 path, which is
		converted from UTF-8 to UTF-16 with FlConvertUtf8ToUtf16 and then created with
		FlCreateDirectoryUtf16. That function documents how the path is interpreted and how the
		directories are created: the path is fully qualified or relative to the current directory
		of the calling process, the names of the new directories are validated before anything is
		created, the first missing directory is created with a random name and the other missing
		directories inside it, and it is renamed to its real name only when all of them exist, so
		the new directories appear at once.
		The path must be valid UTF-8. A path that holds an invalid UTF-8 sequence is rejected
		instead of being converted with the Unicode replacement character U+FFFD in place of the
		sequence, because the converted path would name a different directory. A path that holds
		the character U+FFFD itself, correctly encoded, is accepted.

	Parameters:
		directoryPathLength:
			Length of directoryPath in bytes (UTF-8 code units), not including any terminating null
			character.
			Must not be 0.

		directoryPath:
			Pointer to the UTF-8 path of the directory to create, which is fully qualified or
			relative to the current directory. The path does not need to be null-terminated, and it
			must not contain a null character within directoryPathLength.
			Must not be NULL.

	Return value:
		Returns S_OK if the directory and every missing directory on its path were created.
		Returns HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS) if the directory already exists. Nothing
		is created.
		Returns E_INVALIDARG if directoryPath is NULL, if directoryPathLength is 0, or if
		directoryPath contains a null character.
		Returns E_OUTOFMEMORY if the temporary buffers for the paths can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) if the path is not valid UTF-8.
		Nothing is created.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the UTF-16 form of the path, its
		form with the extended-length prefix, or the path in which the first missing directory has
		its random name is longer than UNICODE_STRING_MAX_CHARS (32767) UTF-16 code units. This
		includes every path that is longer than 3 * 32767 bytes, whether it is valid UTF-8 or not,
		because no shorter UTF-16 path has a UTF-8 form of that length.
		Returns any other failure HRESULT that FlCreateDirectoryUtf16 returns, for the same
		reasons.
*/

HRESULT FlDeleteDirectoryUtf16(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath);
/*
	Function:
		FlDeleteDirectoryUtf16

	Description:
		This function deletes a directory together with everything that it contains: its files,
		its subdirectories and everything that they contain.
		The directory is named by a UTF-16 path.
		The directory disappears at once. The function first lists the whole content of the
		directory, one subdirectory after another, with GetFileInformationByHandleEx and
		FileIdBothDirectoryInfo, and nothing is changed before the list is complete. The directory
		is then renamed, in its parent directory, to a random name of FL_RANDOM_FILE_NAME_LENGTH (8)
		characters, without an extension, that FlCreateRandomFileName generates. Only after that
		are the entries of the list deleted, every entry before the directory that contains it,
		and the directory itself last. The path therefore names either the whole directory or
		nothing at every moment.
		If the function fails before the rename, nothing has been deleted or renamed. If it fails
		after the rename, it still deletes every entry that it can, and what can not be deleted is
		left in the parent directory under the random name, not under the name of the directory.
		An entry that no longer exists when it is deleted counts as deleted.
		The function never follows a link. An entry that is a junction, a symbolic link, a volume
		mount point or another reparse point is deleted as the link itself, and nothing in the
		directory that it points to is listed or deleted. A file that has another hard link outside
		the directory keeps its content under that link. A path that names a link instead of a
		directory is not accepted.
		Every entry is opened by its path and deleted through that handle, and only if it is still
		the entry that was listed: the same file ID on the same volume. An entry that another
		process has replaced with something else is not deleted.
		Read-only files and read-only directories are deleted as well.
		The directory is opened without delete sharing before it is renamed, so no other process
		can rename or delete it while its content is being deleted. The function fails with
		HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION), and nothing is deleted, if the directory is
		open without delete sharing, such as when it is the current directory of a process.
		The system does not rename a directory while a file or a directory in it is open, also
		when it was opened with delete sharing, so the function fails, typically with
		HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), and nothing is deleted, while anything in the
		directory is open in the calling process or in any other process.
		The function deletes only what the list holds. An entry that another process creates in the
		directory after it has been listed is not deleted, and the directory that holds it can then
		not be deleted either. A file that another process opens after the rename and holds open
		with delete sharing is removed from its directory at once where the file system supports
		POSIX delete semantics, such as NTFS on Windows 10 version 1709 and later. Elsewhere it is
		removed only when its last handle is closed, and the directory that holds it can not be
		deleted while the file is open.
		The path is either fully qualified, as FlWin32IsPathFullyQualified defines it, except that
		it may contain "." and ".." components and may be longer than MAX_PATH - 1 characters
		without the "\\?\" extended-length prefix, or relative. A path is relative when it has no
		volume root, such as "C:\" or "\\server\share\", and does not begin with the "\\?\"
		prefix. A relative path is resolved against the current directory of the calling
		process, as GetCurrentDirectoryW reports it during the call. The current directory is
		shared by all threads of the process, so the directory that a relative path names depends
		on the current directory at the time of the call. A path that begins with a path separator,
		such as "\dir", or with a drive letter and a colon without a path separator after them,
		such as "C:dir", also has no volume root, and unlike in Windows it is resolved against the
		current directory like any other relative path. A relative path that names the current
		directory itself, such as ".", can not be deleted, because the calling process has the
		current directory open without delete sharing.
		The path is normalized with FlWin32GetFullyQualifiedPath, which resolves "." and ".."
		components and removes path separators from the end of the path, and the function then
		uses it with the "\\?\" prefix whatever its length is. Both "\" and "/" are accepted as
		path separators. A path in the device namespace "\\.\" is not accepted, and the root
		directory of a volume can not be deleted.
		The memory for the list grows with the number of entries in the directory. The function
		has at most two handles open at a time.

	Parameters:
		directoryPathLength:
			Length of directoryPath in WCHARs (UTF-16 code units), not including any terminating
			null character.
			Must not be 0.

		directoryPath:
			Pointer to the UTF-16 path of the directory to delete, which is fully qualified or
			relative to the current directory. The path does not need to be null-terminated, and it
			must not contain a null character within directoryPathLength.
			Must not be NULL.

	Return value:
		Returns S_OK if the directory and everything that it contained were deleted.
		Returns E_INVALIDARG if directoryPath is NULL, if directoryPathLength is 0, or if
		directoryPath contains a null character.
		Returns E_OUTOFMEMORY if the temporary buffers for the paths or the list of the content
		can not be allocated. Nothing is deleted.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) if the path can not be normalized to a fully
		qualified path, such as when its ".." components lead above the root directory of its
		volume, or above that of the current directory when the path is relative, or if it is a
		path in the device namespace. Nothing is deleted.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that
		GetCurrentDirectoryW reports, if the path is relative and the current directory can not be
		retrieved. Nothing is deleted.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_NAME) if the path names the root directory of a
		volume, such as "C:\", or if the file system reports an entry whose name can not be part of
		a path, such as a name that contains a path separator. Nothing is deleted.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the path with the extended-length
		prefix, the path with the random name in place of the name of the directory, or the path of
		an entry of the directory with either of those names in it, is longer than
		UNICODE_STRING_MAX_CHARS (32767) characters, or than the system accepts on the volume of the
		directory, which is somewhat less, by an amount that depends on the volume. A path with the
		random name is longer when the name of the directory is shorter than
		FL_RANDOM_FILE_NAME_LENGTH (8) characters. For a relative path, all of these paths include
		the current directory. Nothing is deleted.
		Returns HRESULT_FROM_WIN32(ERROR_DIRECTORY) if the path names something that is not a
		directory, such as a file, or names a link, such as a junction or a symbolic link. Nothing
		is deleted.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE) if the path names something that is not on
		a disk, such as the directory of named pipes. Nothing is deleted.
		Returns HRESULT_FROM_WIN32(ERROR_CANNOT_MAKE) if every random name that was tried for the
		directory was already in use in its parent directory. Nothing is deleted.
		Returns E_CHANGED_STATE if another process replaced the directory or one of its entries with
		something else while the function was running. If that is found before the rename,
		nothing is deleted. Otherwise the replaced entry is not deleted and is left under the
		random name.
		Returns HRESULT_FROM_WIN32(ERROR_DIR_NOT_EMPTY) if a directory still held entries when it was
		deleted, because another process created them after the directory was listed, or because
		a file that another process opened after the rename could not be removed at once. What can
		not be deleted is left under the random name.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that the
		system reports, if the directory or one of its subdirectories can not be opened or listed,
		or the directory can not be renamed, in which cases nothing is deleted, or if an entry can
		not be opened or deleted, in which case what can not be deleted is left under the random
		name. Examples are HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) or
		HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) if the directory does not exist,
		HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) if the directory is open without delete
		sharing, and HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) if something in the directory is open
		or the calling process may not delete an entry.
		When several entries can not be deleted, the error of the first of them is returned.
*/

HRESULT FlDeleteDirectoryUtf8(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const char* directoryPath);
/*
	Function:
		FlDeleteDirectoryUtf8

	Description:
		UTF-8 version of FlDeleteDirectoryUtf16.
		This function deletes a directory together with everything that it contains: its files,
		its subdirectories and everything that they contain. The directory is named by a UTF-8
		path, which is converted from UTF-8 to UTF-16 with FlConvertUtf8ToUtf16 and then deleted
		with FlDeleteDirectoryUtf16. That function documents how the path is interpreted and how
		the directory is deleted: the path is fully qualified or relative to the current directory
		of the calling process, the whole content of the directory is listed before anything is
		changed, the directory is then renamed to a random name in its parent directory and its
		content is deleted only after that, so the path names either the whole directory or nothing
		at every moment, a link is never followed, and what can not be deleted after the rename is
		left under the random name.
		The path must be valid UTF-8. A path that holds an invalid UTF-8 sequence is rejected
		instead of being converted with the Unicode replacement character U+FFFD in place of the
		sequence, because the converted path would name a different directory. A path that holds
		the character U+FFFD itself, correctly encoded, is accepted.
		Only the path is UTF-8. The names of the entries of the directory are used as the system
		reports them and are never converted, so entries of any name are deleted.

	Parameters:
		directoryPathLength:
			Length of directoryPath in bytes (UTF-8 code units), not including any terminating null
			character.
			Must not be 0.

		directoryPath:
			Pointer to the UTF-8 path of the directory to delete, which is fully qualified or
			relative to the current directory. The path does not need to be null-terminated, and it
			must not contain a null character within directoryPathLength.
			Must not be NULL.

	Return value:
		Returns S_OK if the directory and everything that it contained were deleted.
		Returns E_INVALIDARG if directoryPath is NULL, if directoryPathLength is 0, or if
		directoryPath contains a null character.
		Returns E_OUTOFMEMORY if the temporary buffers for the paths or the list of the content
		can not be allocated. Nothing is deleted.
		Returns HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) if the path is not valid UTF-8.
		Nothing is deleted.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the UTF-16 form of the path, its
		form with the extended-length prefix, the path with the random name in place of the name of
		the directory, or the path of an entry of the directory with either of those names in it,
		is longer than UNICODE_STRING_MAX_CHARS (32767) UTF-16 code units, or than the system accepts
		on the volume of the directory. This includes every path that is longer than 3 * 32767
		bytes, whether it is valid UTF-8 or not, because no shorter UTF-16 path has a UTF-8 form of
		that length. Nothing is deleted.
		Returns any other failure HRESULT that FlDeleteDirectoryUtf16 returns, for the same reasons
		and with the same effect on the directory.
*/

// One entry of the list that FlListDirectoryUtf16 writes: a file, a directory or a link in the
// listed directory or, in a recursive list, in one of its subdirectories.
typedef struct
{
	// Length of path in WCHARs (UTF-16 code units).
	size_t pathLength;

	// Fully qualified path of the entry, with the "\\?\" extended-length prefix. It is not
	// null-terminated, and it points into the buffer that holds the list.
	WCHAR* path;

	// TRUE if the entry is a directory, including a link to a directory such as a junction, whose
	// content FlListDirectoryUtf16 never lists. FALSE if it is a file or a link to a file.
	BOOL isDirectory;
} FlDirectoryEntry;

// The list that FlListDirectoryUtf16 writes to a buffer of the caller: this structure with
// entryCount entries in entryList, followed in the same buffer by the paths of the entries. The
// paths are valid only in that buffer. The list owns nothing and needs no operation to release it.
// entryList is a C99 flexible array member, which MSVC reports as warning C4200 at warning level 4,
// so the warning is disabled for this structure only.
#if !defined(__clang__) && defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4200)
#endif
typedef struct
{
	// Number of entries in entryList.
	size_t entryCount;

	// The entries, in the order that FlListDirectoryUtf16 documents.
	FlDirectoryEntry entryList[];
} FlDirectoryEntryList;
#if !defined(__clang__) && defined(_MSC_VER)
#pragma warning(pop)
#endif

HRESULT FlListDirectoryUtf16(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const WCHAR* directoryPath, _In_ BOOL recursive, _In_ size_t directoryEntryListBufferSize, _Out_writes_bytes_to_opt_(directoryEntryListBufferSize, *directoryEntryListSize) FlDirectoryEntryList* directoryEntryListBuffer, _Out_ size_t* directoryEntryListSize);
/*
	Function:
		FlListDirectoryUtf16

	Description:
		This function lists the content of a directory into a buffer that the caller provides.
		The directory is named by a UTF-16 path.
		The list holds an entry for every file, directory and link in the directory. When
		recursive is TRUE, it also holds everything that the subdirectories of the directory
		contain, at any depth. The directory itself is not in the list, and neither are the "."
		and ".." entries. Hidden and system files are listed like any other entry. The content is
		read with GetFileInformationByHandleEx and FileIdBothDirectoryInfo, and every entry is
		listed by its long name, never by its short 8.3 name.
		The buffer receives an FlDirectoryEntryList structure: entryCount is the number of entries,
		and entryList holds that many FlDirectoryEntry structures. The paths of the entries are
		stored in the same buffer after entryList, and the path member of every entry points to its
		path there. The list is therefore usable only where the function wrote it: a copy of the
		buffer still points to the paths in the original buffer. The list owns nothing and needs no
		operation to release it; the caller frees the buffer when it no longer needs the list.
		The path of an entry is its fully qualified path with the "\\?\" extended-length prefix,
		also when the path of the directory is relative: the normalized path of the directory, a
		"\" and the path of the entry relative to the directory. For example, the file "File.bin" in the subdirectory "Sub" of the directory
		"C:\Data" has the path "\\?\C:\Data\Sub\File.bin", and on a network share the path begins
		with "\\?\UNC\server\share\". The prefix is always present, so the path names exactly that
		entry whatever its length is, also when its name ends with a period or a space or is a
		reserved device name such as "CON". The path uses "\" as its path separator, does not end
		with a path separator, and is not null-terminated. Its length in WCHARs is in the
		pathLength member.
		The entries of one directory are listed one after another, in the order in which the file
		system reports them. That order is not specified: NTFS usually reports entries sorted by
		name, but other file systems may not. In a recursive list, the entries of a subdirectory
		come after the entry of that subdirectory, so a directory always comes before everything
		that it contains.
		The function never follows a link in the directory. An entry that is a junction, a symbolic
		link, a volume mount point or another reparse point is listed as an entry of its own, and
		nothing in the directory that it points to is listed, also when recursive is TRUE. The
		isDirectory member of a link to a directory is TRUE, because the system treats the link as
		a directory. The path of the directory to list may itself name a link to a directory, such
		as a junction. The directory that the link points to is then listed, and the paths of its
		entries begin with the path of the link.
		When recursive is TRUE, the function fails if any subdirectory can not be opened or
		listed, so a list that the function returns never lacks content because of an error. A
		recursive list of the root directory of a volume therefore typically fails with
		HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED), because the calling process may not list
		directories such as "System Volume Information".
		The list is not a snapshot. An entry that another process creates, deletes or renames while
		the function is running may or may not be in the list, and a listed entry may no longer
		exist when the caller uses the list. A subdirectory that is deleted, or moved by renaming it
		or a directory that contains it, after it has been listed, but before its content has been
		listed, is in the list without its content. The content of a subdirectory is listed only if
		it is still the subdirectory that was listed: the same file ID on the same volume, still a
		directory and not a link.
		To determine the required buffer size, call this function with
		directoryEntryListBufferSize set to 0 and directoryEntryListBuffer set to NULL. The
		function then lists the directory, returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and
		stores the required size in bytes in directoryEntryListSize, after which the caller can
		allocate the buffer and call the function again. The content of the directory can change
		between the two calls, so the second call can also return
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) with a larger required size, in which case
		the caller allocates a larger buffer and calls the function again. The list of an empty
		directory takes sizeof(FlDirectoryEntryList) bytes.
		The path is either fully qualified, as FlWin32IsPathFullyQualified defines it, except that
		it may contain "." and ".." components and may be longer than MAX_PATH - 1 characters
		without the "\\?\" extended-length prefix, or relative. A path is relative when it has no
		volume root, such as "C:\" or "\\server\share\", and does not begin with the "\\?\"
		prefix. A relative path is resolved against the current directory of the calling
		process, as GetCurrentDirectoryW reports it during the call, so "." lists the current
		directory. The current directory is shared by all threads of the process, so the directory
		that a relative path names depends on the current directory at the time of the call. A
		path that begins with a path separator, such as "\dir", or with a drive letter and a colon
		without a path separator after them, such as "C:dir", also has no volume root, and unlike
		in Windows it is resolved against the current directory like any other relative path.
		The path is normalized with FlWin32GetFullyQualifiedPath, which resolves "." and ".."
		components and removes path separators from the end of the path, and the function then
		uses it with the "\\?\" prefix whatever its length is. Both "\" and "/" are accepted as
		path separators. A path in the device namespace "\\.\" is not accepted. The root directory
		of a volume, such as "C:\", can be listed, and the paths of its entries then begin with
		"\\?\C:\".
		The function allocates temporary memory, which grows with the number of entries in the
		list, and it has at most one handle open at a time.

	Parameters:
		directoryPathLength:
			Length of directoryPath in WCHARs (UTF-16 code units), not including any terminating
			null character.
			Must not be 0.

		directoryPath:
			Pointer to the UTF-16 path of the directory to list, which is fully qualified or
			relative to the current directory. The path does not need to be null-terminated, and it
			must not contain a null character within directoryPathLength.
			Must not be NULL.

		recursive:
			TRUE (any non-zero value) to also list the content of every subdirectory, at any
			depth. FALSE to list only the entries that are directly in the directory.

		directoryEntryListBufferSize:
			Capacity of directoryEntryListBuffer in bytes.
			Pass 0 to query the required buffer size without writing any output.

		directoryEntryListBuffer:
			Pointer to the buffer that receives the list: an FlDirectoryEntryList structure followed
			by the paths of the entries.
			Must be aligned to at least the alignment of FlDirectoryEntryList, which is that of a
			pointer: 8 bytes on x64 and ARM64, and 4 bytes on x86. Memory from malloc or HeapAlloc
			is aligned enough.
			If the function does not return S_OK, the content of the buffer is not specified.
			May be NULL when directoryEntryListBufferSize is 0.

		directoryEntryListSize:
			Pointer to a variable that receives the size of the list in bytes.
			If the function returns S_OK, this is the number of bytes written to
			directoryEntryListBuffer.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the
			required capacity of directoryEntryListBuffer.
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

	Return value:
		Returns S_OK if the list was written to directoryEntryListBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if directoryEntryListBufferSize is
		smaller than the size of the list. This includes every call made with
		directoryEntryListBufferSize set to 0.
		Returns E_INVALIDARG if directoryPath is NULL, if directoryPathLength is 0, if
		directoryPath contains a null character, if directoryEntryListSize is NULL, if
		directoryEntryListBuffer is NULL and directoryEntryListBufferSize is not 0, or if
		directoryEntryListBufferSize is not 0 and directoryEntryListBuffer is not aligned as
		described above.
		Returns E_OUTOFMEMORY if the temporary memory can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW) if the size of the list can not be
		represented in a size_t.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_PATHNAME) if the path can not be normalized to a fully
		qualified path, such as when its ".." components lead above the root directory of its
		volume, or above that of the current directory when the path is relative, or if it is a
		path in the device namespace.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that
		GetCurrentDirectoryW reports, if the path is relative and the current directory can not be
		retrieved.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the path with the extended-length
		prefix, or the path of an entry, is longer than UNICODE_STRING_MAX_CHARS (32767)
		characters, or if the path of a subdirectory whose content is to be listed is longer than
		the system accepts on its volume, which is somewhat less, by an amount that depends on the
		volume. For a relative path, all of these paths include the current directory.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_NAME) if the file system reports an entry whose
		name can not be part of a path, such as a name that contains a path separator.
		Returns HRESULT_FROM_WIN32(ERROR_DIRECTORY) if the path names something that is not a
		directory, such as a file.
		Returns HRESULT_FROM_WIN32(ERROR_BAD_FILE_TYPE) if the path names something that is not on
		a disk.
		Returns E_CHANGED_STATE if recursive is TRUE and another process replaced a subdirectory
		with something else, such as a file or a link, before its content was listed.
		Returns another failure HRESULT, converted with HRESULT_FROM_WIN32 from the error that the
		system reports, if the directory or, when recursive is TRUE, one of its subdirectories can
		not be opened or listed. Examples are HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) or
		HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND) if the directory does not exist, and
		HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) if the calling process may not list the directory
		or one of its subdirectories.
*/

// One entry of the list that FlListDirectoryUtf8 writes: FlDirectoryEntry with a UTF-8 path.
typedef struct
{
	// Length of path in bytes (UTF-8 code units).
	size_t pathLength;

	// Fully qualified UTF-8 path of the entry, with the "\\?\" extended-length prefix: the path that
	// FlListDirectoryUtf16 lists for the entry, converted to UTF-8. It is not null-terminated, and it
	// points into the buffer that holds the list.
	char* path;

	// TRUE if the entry is a directory, including a link to a directory such as a junction, whose
	// content FlListDirectoryUtf8 never lists. FALSE if it is a file or a link to a file.
	BOOL isDirectory;
} FlDirectoryEntryUtf8;

// The list that FlListDirectoryUtf8 writes to a buffer of the caller: this structure with
// entryCount entries in entryList, followed in the same buffer by the paths of the entries. The
// paths are valid only in that buffer. The list owns nothing and needs no operation to release it.
// entryList is a C99 flexible array member, which MSVC reports as warning C4200 at warning level 4,
// so the warning is disabled for this structure only.
#if !defined(__clang__) && defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4200)
#endif
typedef struct
{
	// Number of entries in entryList.
	size_t entryCount;

	// The entries, in the order that FlListDirectoryUtf16 documents.
	FlDirectoryEntryUtf8 entryList[];
} FlDirectoryEntryListUtf8;
#if !defined(__clang__) && defined(_MSC_VER)
#pragma warning(pop)
#endif

HRESULT FlListDirectoryUtf8(_In_ size_t directoryPathLength, _In_reads_(directoryPathLength) const char* directoryPath, _In_ BOOL recursive, _In_ size_t directoryEntryListBufferSize, _Out_writes_bytes_to_opt_(directoryEntryListBufferSize, *directoryEntryListSize) FlDirectoryEntryListUtf8* directoryEntryListBuffer, _Out_ size_t* directoryEntryListSize);
/*
	Function:
		FlListDirectoryUtf8

	Description:
		UTF-8 version of FlListDirectoryUtf16.
		This function lists the content of a directory into a buffer that the caller provides.
		The directory is named by a UTF-8 path, which is converted from UTF-8 to UTF-16 with
		FlConvertUtf8ToUtf16. The directory is then listed as FlListDirectoryUtf16 documents, and
		the path of every entry is the path that FlListDirectoryUtf16 lists for it, converted from
		UTF-16 to UTF-8 with FlConvertUtf16ToUtf8. That function documents what the list holds and
		in what order: every file, directory and link in the directory and, when recursive is TRUE,
		in its subdirectories at any depth, a directory before everything that it contains, a link
		never followed, and every path fully qualified with the "\\?\" extended-length prefix,
		with "\" as its path separator and not null-terminated. A recursive list fails if any
		subdirectory can not be opened or listed. It also documents how the path of the directory
		is interpreted: the path is fully qualified or relative to the current directory of the
		calling process, and the paths of the entries are fully qualified in either case.
		The buffer receives an FlDirectoryEntryListUtf8 structure: entryCount is the number of
		entries, and entryList holds that many FlDirectoryEntryUtf8 structures. The paths of the
		entries are stored in the same buffer after entryList, and the path member of every entry
		points to its path there. The list is therefore usable only where the function wrote it: a
		copy of the buffer still points to the paths in the original buffer. The list owns nothing
		and needs no operation to release it; the caller frees the buffer when it no longer needs
		the list. The length of a path in bytes is in the pathLength member.
		The path of the directory must be valid UTF-8. A path that holds an invalid UTF-8 sequence
		is rejected instead of being converted with the Unicode replacement character U+FFFD in
		place of the sequence, because the converted path would name a different directory. A path
		that holds the character U+FFFD itself, correctly encoded, is accepted.
		The file system may hold names that are not valid UTF-16, because they contain an unpaired
		surrogate code unit, and such a name has no UTF-8 form. If the list would hold an entry with
		such a name, the function fails instead of listing the entry with U+FFFD in place of the
		surrogate, because that path would name a different entry or none, and instead of leaving
		the entry out, because the list would then be incomplete. When recursive is FALSE, only the
		names of the entries that are directly in the directory matter.
		The length limit of UNICODE_STRING_MAX_CHARS (32767) applies to the UTF-16 form of a path,
		not to its UTF-8 form, which takes up to three bytes for every UTF-16 code unit. The UTF-8
		path of an entry can therefore be longer than 32767 bytes.
		To determine the required buffer size, call this function with
		directoryEntryListBufferSize set to 0 and directoryEntryListBuffer set to NULL. The
		function then lists the directory, returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and
		stores the required size in bytes in directoryEntryListSize, after which the caller can
		allocate the buffer and call the function again. The content of the directory can change
		between the two calls, so the second call can also return
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) with a larger required size, in which case
		the caller allocates a larger buffer and calls the function again. The list of an empty
		directory takes sizeof(FlDirectoryEntryListUtf8) bytes.
		The function allocates temporary memory, which grows with the number of entries in the
		list, and it has at most one handle open at a time.

	Parameters:
		directoryPathLength:
			Length of directoryPath in bytes (UTF-8 code units), not including any terminating null
			character.
			Must not be 0.

		directoryPath:
			Pointer to the UTF-8 path of the directory to list, which is fully qualified or
			relative to the current directory. The path does not need to be null-terminated, and it
			must not contain a null character within directoryPathLength.
			Must not be NULL.

		recursive:
			TRUE (any non-zero value) to also list the content of every subdirectory, at any
			depth. FALSE to list only the entries that are directly in the directory.

		directoryEntryListBufferSize:
			Capacity of directoryEntryListBuffer in bytes.
			Pass 0 to query the required buffer size without writing any output.

		directoryEntryListBuffer:
			Pointer to the buffer that receives the list: an FlDirectoryEntryListUtf8 structure
			followed by the paths of the entries.
			Must be aligned to at least the alignment of FlDirectoryEntryListUtf8, which is that of
			a pointer: 8 bytes on x64 and ARM64, and 4 bytes on x86. Memory from malloc or
			HeapAlloc is aligned enough.
			If the function does not return S_OK, the content of the buffer is not specified.
			May be NULL when directoryEntryListBufferSize is 0.

		directoryEntryListSize:
			Pointer to a variable that receives the size of the list in bytes.
			If the function returns S_OK, this is the number of bytes written to
			directoryEntryListBuffer.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the
			required capacity of directoryEntryListBuffer.
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

	Return value:
		Returns S_OK if the list was written to directoryEntryListBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if directoryEntryListBufferSize is
		smaller than the size of the list. This includes every call made with
		directoryEntryListBufferSize set to 0.
		Returns E_INVALIDARG if directoryPath is NULL, if directoryPathLength is 0, if
		directoryPath contains a null character, if directoryEntryListSize is NULL, if
		directoryEntryListBuffer is NULL and directoryEntryListBufferSize is not 0, or if
		directoryEntryListBufferSize is not 0 and directoryEntryListBuffer is not aligned as
		described above.
		Returns E_OUTOFMEMORY if the temporary memory can not be allocated.
		Returns HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) if the path is not valid UTF-8, or
		if the name of an entry that the list would hold is not valid UTF-16.
		Returns HRESULT_FROM_WIN32(ERROR_FILENAME_EXCED_RANGE) if the UTF-16 form of the path, its
		form with the extended-length prefix, or the UTF-16 path of an entry, is longer than
		UNICODE_STRING_MAX_CHARS (32767) UTF-16 code units, or if the path of a subdirectory whose
		content is to be listed is longer than the system accepts on its volume. This includes
		every path that is longer than 3 * 32767 bytes, whether it is valid UTF-8 or not, because no
		shorter UTF-16 path has a UTF-8 form of that length.
		Returns HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW) if the size of the list can not be
		represented in a size_t.
		Returns any other failure HRESULT that FlListDirectoryUtf16 returns, for the same reasons.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_APPLICATION_DATA_H
