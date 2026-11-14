/*
	HTTP/1.1 protocol parser by Santtu S. Nyman.

	Version history
		version 0.1.0 2026-09-07
			Initial version containing the request framing procedure.
		version 0.2.0 2026-09-14
			Request framing aligned with the reference request set of the unit tests: known methods
			only, obsolete line folding, transfer coding lists, leading empty lines and the framing
			of CONNECT requests.
		version 0.2.1 2026-10-29
			The header section limit is applied to an unterminated request line that follows empty
			lines.
		version 0.3.0 2026-10-29
			The transfer codings that precede the chunked coding are limited to gzip and deflate, and
			spaces may precede the comma that separates two transfer codings.
		version 0.4.0 2026-11-11
			A horizontal tab is accepted wherever a space is in field values and on chunk size lines, a
			fold is accepted wherever whitespace is, and empty elements of a Transfer-Encoding list are
			ignored.
		version 0.5.0 2026-11-12
			Requests are framed as RFC 9112 requires in the cases that used to differ: any token method,
			HTTP/1.x versions only, exactly one space between the parts of the request line, the forms
			of the request target, the chunk extension grammar, no coding after chunked in any
			Transfer-Encoding field, no Transfer-Encoding field on an HTTP/1.0 request, no content on a
			CONNECT request, at most one Host field, a buffer of empty lines reported as incomplete, and
			an unterminated request line validated as far as it has been received. compress, x-gzip
			and x-compress may precede the chunked coding.
		version 0.6.0 2026-11-12
			Only HTTP/1.0 and HTTP/1.1 are accepted, and a Host field whose value holds a comma separated
			list of hosts is not accepted.
		version 0.7.0 2026-11-12
			A trailer section with a Content-Length or a Transfer-Encoding field is not accepted.
		version 0.8.0 2026-11-13
			A request is rejected only when its length is impossible to determine or ambiguous, and
			the documentation names which of the two every rule that rejects a request is. The method
			and the request target may hold any bytes other than whitespace, every minor version of
			HTTP/1 is accepted, Host fields and the values of fields other than Content-Length and
			Transfer-Encoding are not examined, any transfer coding may precede the chunked coding,
			and the content of chunk extensions is not examined apart from their quoted strings.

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

#ifndef FL_HTTP_H
#define FL_HTTP_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include "FlSAL.h"
#include "FlHRESULT.h"

// Maximum accepted size of the header section in bytes, from the first byte of the buffer through
// the line terminator of the empty line that ends the section. The same limit is applied to the
// trailer section of a chunked message body, measured from the first byte after the last chunk.
#define FL_HTTP_MAX_HEADER_SECTION_SIZE 0x14000

// Maximum accepted length of the request line in bytes, excluding the line terminator.
#define FL_HTTP_MAX_REQUEST_LINE_SIZE 0x10000

// Maximum accepted length of a single header or trailer field line, including a continuation line
// of an obsolete line folding, and of a single chunk size line of a chunked message body, in bytes,
// excluding the line terminator. This is the longest field line that fits in a trailer section on
// its own.
#define FL_HTTP_MAX_FIELD_LINE_SIZE (FL_HTTP_MAX_HEADER_SECTION_SIZE - 4)

// Maximum accepted number of field lines in the header section and in the trailer section separately.
// Every continuation line of an obsolete line folding counts as a field line of its own.
#define FL_HTTP_MAX_FIELD_LINE_COUNT 0x1000

// Maximum accepted number of hexadecimal digits in the chunk size of a chunked message body.
#define FL_HTTP_MAX_CHUNK_SIZE_DIGITS 0x10

// State of an unfinished request parsing operation, carried by the caller from one call of
// FlHttpParseRequestLength to the next.
//
// The structure is a plain data structure. It is initialized by filling it with zero bytes, it
// owns nothing, and it needs no operation to release it. Its fields are internal to the parser and
// have no meaning to the caller.
typedef struct
{
	size_t parsedSize;
	size_t sectionOffset;
	size_t pendingEndOffset;
	uint64_t contentLength;
	uint32_t parsingState;
	uint32_t fieldLineCount;
	uint32_t hasContentLength;
	uint32_t hasTransferEncoding;
	uint32_t chunkedCodingCount;
	uint32_t isConnectRequest;
	uint32_t isHttp10Request;
	uint32_t fieldValueKind;
	uint32_t fieldValueState;
	uint32_t fieldValueFlags;
} FlHttpParsingContinuationContext;

HRESULT FlHttpParseRequestLength(_In_ size_t requestDataSize, _In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData, _Out_ size_t* parsedDataSize, _Inout_ FlHttpParsingContinuationContext* parsingContinuationContext);
/*
	Function:
		FlHttpParseRequestLength

	Description:
		This function determines the length in bytes of the HTTP request at the beginning of a
		network input stream buffer.

		The function rejects a request only when the length of the request is impossible to
		determine or ambiguous. It never rejects a request for any other reason: a request that is
		malformed in a way that leaves its length clear is accepted and its length is reported, and
		validating such a request is left to the caller. The section "Reasons for rejection" below
		defines both terms, and every rule of the grammar that rejects a request names which of the
		two it is.

		The function is intended to be called on a receive buffer that is filled incrementally from
		a connection. The caller appends received bytes to the buffer and calls this function again
		until the function no longer reports that more data is required.
		The buffer is treated as fully untrusted input. The function never reads outside the range
		described by requestDataSize and requestData, always terminates, and never modifies the
		input. The function allocates no memory and acquires no other run-time resource, and all
		state of an unfinished parsing operation lives in the continuation context of the caller,
		so parsing the same input always produces the same result and any number of connections may
		be parsed at the same time.

		Parsing one request is a sequence of one or more calls that share one continuation context:

			1. Fill the continuation context with zero bytes.
			2. Call this function with the data received so far.
			3. While the function returns HRESULT_FROM_WIN32(ERROR_MORE_DATA), receive more data,
			   append it to the end of the buffer and call the function again with the same
			   continuation context and with the larger buffer.

		Between the calls of one such sequence the buffer must keep the bytes it already held and
		grow only at its end, because the function continues from where it stopped and does not
		examine the bytes it has already parsed. Parsing a request that arrives in any number of
		pieces therefore costs the same as parsing it in one piece. The continuation context of one
		request must not be used for another request before it has been filled with zero bytes
		again.

		The function parses the request line, the header section and, when the header section
		indicates that the request carries a message body, the message body. It does not examine
		the request beyond what is required to determine where the request ends.

		When the buffer holds more bytes than the request occupies, the excess bytes belong to the
		next request of a pipelined connection. Those bytes are not examined and the size reported
		on success covers only the first request.

		Reasons for rejection:
			The length of a request is impossible to determine when the data does not have the
			framing of an HTTP/1 request at all, when a value that states a length is not a number,
			when the framing that RFC 9112 defines does not determine the length, or when the request
			exceeds a limit of this function, beyond which the function can not determine the length
			within the bounded buffering it allows.
			The length of a request is ambiguous when the request uses a construct that recipients
			are known to frame differently, so that two recipients of the same connection, such as a
			proxy and a server, could disagree about where the request ends.

		Not validated:
			The following take no part in framing, so they are not examined, and a request is never
			rejected because of them. A caller that requires them to be valid has to validate them
			itself.
				- The content and the form of the method and of the request target, other than
				  that they hold no whitespace. The method is only compared with "CONNECT".
				- The minor version of the protocol, other than whether the request is an
				  HTTP/1.0 request.
				- Host fields: whether a request has one, more than one, or one that holds a list.
				- The value of every field other than Content-Length and Transfer-Encoding, in the
				  header section and in the trailer section.
				- The transfer codings that precede the chunked coding, and whether the caller
				  supports them.
				- The content of chunk extensions, other than where their quoted strings end.

		The accepted grammar is the HTTP/1.1 message format of RFC 9112 with the following rules.
		Data that violates any of them is reported as invalid, and every rule names whether such
		data has a length that is impossible to determine or ambiguous.

			Start of the request:
				Empty lines before the request line are skipped and counted as part of the
				request. A buffer that holds nothing but such empty lines is reported as incomplete,
				because the request line may still follow them. An empty buffer holds no request at
				all and is reported as invalid, which is a case of the calling contract and not the
				rejection of a request.

			Line terminators:
				In the request line, the header section and the trailer section a line feed ends a
				line, and a single carriage return immediately preceding that line feed is part of
				the terminator. A chunk size line and the chunk data are terminated only by a
				carriage return immediately followed by a line feed. A carriage return that is not
				followed by a line feed is ambiguous, because some recipients end a line at it, and it
				is rejected as soon as the byte after it has been received. A carriage return as the
				last byte of the buffer is reported as incomplete.

			Request line:
				The request line is a method, a single space, a request target, a single space and
				the protocol version, in that order. The method and the request target are each one
				or more bytes other than a space, a horizontal tab, a vertical tab, a form feed, a
				carriage return and a line feed, and they are not examined in any other way. A line
				of any other form is ambiguous, because RFC 9112 lets a recipient split a request line
				on any of that whitespace, which can give it a different method, a different version
				or no version at all.
				The version is "HTTP/1." followed by one decimal digit. A request of any other version
				has a length that is impossible to determine, because the major version decides the
				message syntax, and a request line without a version is an HTTP/0.9 request, which
				has no header section. A request whose minor version is 0 is an HTTP/1.0 request, and
				a request of any other minor version is framed as an HTTP/1.1 request, as RFC 9110
				requires.
				A request whose method is "CONNECT", compared with regard to letter case, is a CONNECT
				request, whatever its request target is.
				An unterminated request line is validated as far as it has been received, so a line
				that can never become a valid request line is rejected before its terminator
				arrives.

			Field lines:
				A field line is a field name of one or more token characters, immediately followed
				by a colon and the field value. A line with whitespace between the field name and
				the colon, with a field name that is not a token, or without a colon, is ambiguous,
				because a recipient that is lenient about it reads a different field name, which may
				be a framing field. RFC 9112 requires whitespace before the colon to be rejected for
				this reason.
				The value of a field other than Content-Length and Transfer-Encoding is not examined.
				It may hold any byte other than a line feed, which ends the line, and a carriage
				return that is not part of a line terminator, which is ambiguous as described above.
				A line that begins with a space or a horizontal tab is an obsolete line folding: it
				continues the field value of the field line before it. Its first whitespace
				character is the fold and the rest of the line is part of the field value. A folded
				line as the first line of the header section or of the trailer section is ambiguous,
				because RFC 9112 lets a recipient ignore such a line, while a lenient recipient reads
				it as a field line of its own. A fold counts as whitespace: wherever a field value
				accepts whitespace, it accepts a fold as well.

			Message body length:
				A request that carries both a Content-Length field and a Transfer-Encoding field is
				ambiguous, because it states its length twice, in two different ways. A header field
				whose name begins with "Transfer-Encoding" and continues with more token characters
				is an obfuscated Transfer-Encoding field, which is ambiguous, because some recipients
				recognize it as a Transfer-Encoding field and others do not.
				A Transfer-Encoding field value is a comma separated list of transfer codings, each a
				token. Optional whitespace may precede and follow every comma, and empty list
				elements are ignored. A Transfer-Encoding field whose value holds no coding is still
				a Transfer-Encoding field. A value that does not follow this grammar is ambiguous,
				because recipients read a different list of codings out of it. The Transfer-Encoding
				fields of the header section combine into one list, in which the coding "chunked",
				compared without regard to ASCII letter case, must be the last coding, because RFC
				9112 states that the length of a request whose final coding is not chunked can not be
				determined. The coding "chunked" must also occur only once, because recipients do not
				agree on framing a body that claims to be chunked twice as chunked, which makes such a
				list ambiguous. The codings that precede it are not examined. An HTTP/1.0 request with
				a Transfer-Encoding field is ambiguous, because HTTP/1.0 has no transfer codings and
				RFC 9112 treats the framing of such a request as faulty: an intermediary that drops
				the field reads the body as the next request. The message body is then a chunked
				body, consisting of chunks, the last chunk, a trailer section and the empty line
				ending the trailer section.
				A chunk begins with a line holding the size of the chunk in one to
				FL_HTTP_MAX_CHUNK_SIZE_DIGITS hexadecimal digits, at most 0xFFFFFFFFFFFFFFEF. A line
				without any size leaves the length of the chunk impossible to determine, and so does
				a size that does not fit in 64 bits. A line that has whitespace or a sign before the
				size is ambiguous, because a recipient that skips them reads a size out of the line.
				The size may be followed by optional whitespace and then by nothing more or by a
				semicolon, which begins the chunk extensions. Anything else after the size is
				ambiguous, because a size followed by more characters, as in 0x5, 0_5 or 5 7, is read
				as a different size by different recipients.
				The chunk extensions run to the end of the line and are not interpreted. They may
				hold any byte other than a line feed, which is ambiguous, because a recipient that
				ends the line at it reads the rest of the line as chunk data. A quotation mark in
				them begins a quoted string, which the next quotation mark that is not part of a
				quoted pair ends, and a backslash inside a quoted string begins a quoted pair
				together with the byte after it. A line that ends inside a quoted string is
				ambiguous, because a recipient that honours quoted strings does not end the line
				there.
				The chunk data of the announced size must be followed by a carriage return and a line
				feed. Anything else there is ambiguous, because a recipient that looks for the next
				line terminator instead reads a different chunk length.
				A Content-Length field value is one or more decimal digits, at most
				18446744073709551609, which optional whitespace may precede and follow. A value
				without digits states no length, so the length is impossible to determine, and a value
				that holds anything else, such as a sign, a second number or a list, is ambiguous,
				because recipients read different numbers out of it. A repeated Content-Length field
				is ambiguous even when the repeated values are equal, because RFC 9112 treats the
				combined value as an invalid Content-Length, which recipients either reject or
				repair. The message body is then exactly the stated number of bytes.
				The trailer section is a section of field lines like the header section, but it
				carries no framing. A trailer section with a Content-Length field, a
				Transfer-Encoding field, or a field whose name begins with "Transfer-Encoding" states
				the length of the request a second time, which is ambiguous: RFC 9110 forbids sending
				these fields in a trailer, and a recipient that merges trailer fields into the header
				section frames the request again with them.
				A CONNECT request carries no message body, so a CONNECT request with a
				Transfer-Encoding field or a Content-Length field other than zero is ambiguous,
				because a proxy that refuses the tunnel reads the bytes after the header section as
				that body.
				A request with neither field carries no message body.

		Limits:
			The function refuses input that exceeds the limits named by the FL_HTTP_MAX_ macros of
			this header, and a Content-Length value or a chunk size larger than the largest one
			given above. Beyond a limit the function can not determine the length of the request
			within the bounded buffering it allows, so the length is impossible to determine. The
			limits are applied as soon as they are exceeded, before the offending line has been
			fully received, so that a peer cannot force the caller to grow its receive buffer
			without bound by never terminating a line. The size of the message body is not limited
			by this function. A message body or a chunk that is larger than what the range of
			size_t can address can never be received, so it is reported as incomplete.

	Parameters:
		requestDataSize:
			Size in bytes of the buffer pointed to by requestData.
			May be zero, in which case the buffer holds no request and it is reported as invalid.
			Must not be smaller than it was on the previous call made with the same continuation
			context.

		requestData:
			Pointer to the beginning of the buffer holding the received request data.
			The first byte of the buffer is the first byte of the request.
			May be NULL only when requestDataSize is zero.

		parsedDataSize:
			Receives a byte count whose meaning depends on the return value.
			On S_OK it receives the exact total size of the request, which is the number of leading
			bytes of the buffer that the caller should consume as one request.
			On HRESULT_FROM_WIN32(ERROR_MORE_DATA) it receives the number of leading bytes that
			have been validated and consumed so far, which is the offset at which parsing will
			continue on the next call. This value is never greater than requestDataSize.
			On HRESULT_FROM_WIN32(ERROR_INVALID_DATA) it receives zero.
			This parameter is always written and must not be NULL.

		parsingContinuationContext:
			Address of the context that carries the state of the parsing operation from one call to
			the next.
			Before the first call made for a request the context must be filled with zero bytes,
			for example with memset(parsingContinuationContext, 0, sizeof(FlHttpParsingContinuationContext)).
			While the function returns HRESULT_FROM_WIN32(ERROR_MORE_DATA) the context describes
			where parsing stopped and must be passed unchanged to the next call for the same
			request.
			When the function returns anything else the content of the context is undefined, and
			the context must be filled with zero bytes again before it is used for another request.
			The context is a plain data structure that owns nothing, so it needs no initialization
			other than being filled with zero bytes and no operation to release it.
			Must not be NULL.

	Return value:
		Returns HRESULT_FROM_WIN32(ERROR_SUCCESS), which is S_OK, when the buffer begins with a
		complete HTTP request whose length has been determined.
		Returns HRESULT_FROM_WIN32(ERROR_MORE_DATA) when everything received so far can still
		begin a request whose length can be determined, but the request is not complete and more
		data is required to determine its length.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_DATA) when the length of the request at the
		beginning of the buffer is impossible to determine or ambiguous, including when the request
		exceeds a limit of this function. This is the only reason for which a request is rejected.
		The same value is also returned in the cases of the calling contract, which are not the
		rejection of a request: when the buffer holds nothing at all, when the continuation context
		does not describe a parsing operation this function can continue, and when a parameter
		does not meet the requirements given for it above. In every case the connection the data
		was received from cannot be parsed further and should be closed.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_HTTP_H
