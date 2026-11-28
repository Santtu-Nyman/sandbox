/*
	Santtu S. Nyman's random byte generator library.

	Version history
		version 1.1.0 2026-11-28
			Random bytes are generated as an AES-256 CTR key stream.
		version 1.0.0 2026-05-03
			Added more entropy source for seeding RNG.
		version 1.0.0 2024-05-17
			First public version.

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

#ifndef FL_RANDOM_H
#define FL_RANDOM_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include "FlSAL.h"

void FlGenerateRandomData(_In_ size_t size, _Out_writes_bytes_all_(size) void* buffer);
/*
	Procedure:
		FlGenerateRandomData

	Description:
		This procedure generates cryptographically secure random bytes into the given buffer.

		The bytes are the key stream of AES-256 in CTR (Counter) mode. The stream key is derived from
		system entropy sources on the first call, which makes the first call relatively slow.
		The stream key is replaced with a new one derived from system entropy sources after every
		2^32 AES blocks (64 GiB) of output.

		Every call receives key stream blocks that are not given to any other call. When the size is not
		a multiple of the AES block size (16 bytes), the unused bytes of the last block are discarded.

		This procedure is thread-safe. The shared generator state is protected by an internal lock that is
		held only while the stream key is replaced and while the calling thread reserves its key stream
		blocks. The key stream itself is generated outside the lock.

		This procedure is meant to be used as a source of random seeds and secrets and not as a general
		purpose RNG. Using it as a general purpose RNG is overkill.

		This procedure cannot fail.

	Parameters:
		size:
			The number of random bytes to generate. May be zero, in which case the buffer is not accessed.

		buffer:
			Address of the buffer that receives the newly generated random bytes.
			The buffer must be at least size bytes.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_RANDOM_H
