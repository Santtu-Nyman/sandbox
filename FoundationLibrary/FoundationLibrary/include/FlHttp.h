/*
	HTTP/1.1 protocol parser by Santtu S. Nyman.

	Usage pattern:

		The functions of this header read HTTP/1.1 requests from the input stream of a connection, one
		request after another. Every step of the pattern below reads data that begins at the first byte
		of the stream that the earlier steps have not consumed. A function that returns
		HRESULT_FROM_WIN32(ERROR_MORE_DATA) is called again after more data has been received and
		appended to the data it was given. A function that succeeds reports how many bytes of the data
		it consumed, and the data of the next step begins at the first byte after them, which may
		already be the first byte of the next request of the connection.

		A connection is processed as follows:

			1. Request header.
			   Fill a FlHttpRequestHeaderParsingContinuationContext with zero bytes, and call
			   FlHttpParseRequestHeader as long as it returns HRESULT_FROM_WIN32(ERROR_MORE_DATA).
			   When it returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), call it again with a
			   buffer of the size it reported for the parsed request. A buffer of
			   FL_HTTP_MAX_PARSED_REQUEST_SIZE bytes never gives that result. When it returns S_OK,
			   the request line and the header section of the request have been parsed.

			2. Type of the message body.
			   Call FlHttpGetRequestBodyType with the parsed request to select how the message body of
			   the request is read and processed.
				- FL_HTTP_BODY_TYPE_NONE: the request has no message body and is complete. Continue
				  with step 1 for the next request.
				- FL_HTTP_BODY_TYPE_CONTENT_LENGTH: the message body is as many bytes as the function
				  wrote to contentLength, which the Content-Length field of the request states. Read
				  them from the stream without the functions of this header, and continue with step 1
				  for the next request after the whole message body has been read.
				- FL_HTTP_BODY_TYPE_CHUNKED: the message body is a chunked message body, which is read
				  with step 3.

			3. Chunked message body.
			   Every chunk of the message body is read with the following steps, until the last chunk
			   has been read.
				a. Fill a FlHttpChunkParsingContinuationContext with zero bytes, and call
				   FlHttpParseRequestChunk as long as it returns HRESULT_FROM_WIN32(ERROR_MORE_DATA). It
				   parses the chunk size line, which holds the size of the chunk and its extensions.
				b. Read the data of the chunk, which is as many bytes as the chunkSize that
				   FlHttpParseRequestChunk reported, from the stream without the functions of this
				   header. The last chunk is the chunk whose size is zero, and it has no data.
				c. When the chunk is not the last chunk, call FlHttpSeekToNextRequestChunk with the
				   data that follows the data of the chunk, as long as it returns
				   HRESULT_FROM_WIN32(ERROR_MORE_DATA). It checks and skips the line terminator that
				   ends the data of the chunk, which takes the stream to the beginning of the next
				   chunk. Continue with step 3a for the next chunk.
				d. When the chunk is the last chunk, fill a FlHttpTrailerParsingContinuationContext
				   with zero bytes, and call FlHttpParseRequestTrailer as long as it returns
				   HRESULT_FROM_WIN32(ERROR_MORE_DATA). When it returns
				   HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), call it again with a buffer of the
				   size it reported for the parsed trailer section. A buffer of
				   FL_HTTP_MAX_PARSED_TRAILER_SIZE bytes never gives that result. It parses the trailer
				   section, which follows the last chunk and ends the message body, and with it the
				   request. Continue with step 1 for the next request, which begins after the bytes it
				   reported in parsedDataSize.

		The caller stops reading from the stream and closes the connection when a function of this
		header returns HRESULT_FROM_WIN32(ERROR_INVALID_DATA), or when FlHttpGetRequestBodyType returns
		FL_HTTP_BODY_TYPE_UNKNOWN. In both cases the end of the request can not be determined, and with
		it the beginning of the next request of the connection.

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
		version 0.9.0 2026-11-20
			A CONNECT request is framed like a request of any other method, so the method is not
			examined at all. A CONNECT request with a Transfer-Encoding field or a Content-Length field
			other than zero is invalid, but its length is clear, so it is accepted with its message body
			as part of the reported size, and rejecting it is left to the caller. The isConnectRequest
			member of FlHttpParsingContinuationContext has been removed.
		version 0.10.0 2026-11-21
			FlHttpParseRequestHeader parses the request line and the header section of a request into
			a single buffer of the caller, with the same rules of rejection as FlHttpParseRequestLength
			up to the end of the header section.
		version 0.11.0 2026-11-23
			An empty buffer is reported as incomplete instead of invalid by FlHttpParseRequestLength and
			FlHttpParseRequestHeader, so that a caller can call them for the next request of a
			connection as soon as the previous request has ended, before anything of the next request
			has been received.
		version 0.12.0 2026-11-24
			FlHttpGetRequestBodyType, FlHttpParseRequestChunk, FlHttpSeekToNextRequestChunk and
			FlHttpParseRequestTrailer read the message body of a request after FlHttpParseRequestHeader,
			as the usage pattern above describes, with the same rules of rejection as
			FlHttpParseRequestLength.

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

// Maximum accepted number of distinct field names in the header section of a request parsed by
// FlHttpParseRequestHeader. Field names that are equal without regard to ASCII letter case are one
// name, however many field lines carry it.
#define FL_HTTP_MAX_HEADER_COUNT 0x64

// Maximum accepted number of extensions of one chunk of a chunked message body read by
// FlHttpParseRequestChunk. Every semicolon that begins an extension counts, also one that begins an
// empty extension.
#define FL_HTTP_MAX_CHUNK_EXTENSION_COUNT 0x20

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
				  that they hold no whitespace.
				- Whether a CONNECT request carries a message body. See "CONNECT requests" below.
				- The minor version of the protocol, other than whether the request is an
				  HTTP/1.0 request.
				- Host fields: whether a request has one, more than one, or one that holds a list.
				- The value of every field other than Content-Length and Transfer-Encoding, in the
				  header section and in the trailer section.
				- The transfer codings that precede the chunked coding, and whether the caller
				  supports them.
				- The content of chunk extensions, other than where their quoted strings end.

		CONNECT requests:
			The method takes no part in framing, so a CONNECT request is framed like a request of
			any other method: a Content-Length field or a Transfer-Encoding field frames its message
			body by the rules below, and a CONNECT request with neither field ends with its header
			section.
			RFC 9110 gives a CONNECT request no content, so a CONNECT request with a
			Transfer-Encoding field or with a Content-Length field other than zero is invalid. Its
			length is still clear, because RFC 9112 determines the length of a request body from
			these fields alone, whatever the method of the request is. The rule that a CONNECT
			request has no content is a rule of the method and not of framing, so this function
			accepts such a request, and the size it reports includes the message body. Rejecting
			the request is left to the caller.
			A caller that acts on CONNECT requests must reject a CONNECT request that carries a
			message body itself, before it forwards the request or opens a tunnel for it. A
			recipient that ends every CONNECT request with its header section reads that message
			body as tunnel data or as the next request, so passing such a request on would let two
			recipients disagree about where it ends.
			The bytes that follow the reported size of a CONNECT request are not examined. They
			belong to the tunnel when the caller opens one.

		The accepted grammar is the HTTP/1.1 message format of RFC 9112 with the following rules.
		Data that violates any of them is reported as invalid, and every rule names whether such
		data has a length that is impossible to determine or ambiguous.

			Start of the request:
				Empty lines before the request line are skipped and counted as part of the
				request. A buffer that holds nothing but such empty lines is reported as incomplete,
				because the request line may still follow them. An empty buffer is reported as
				incomplete as well, because the request has not arrived yet.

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
				A request with neither field carries no message body. These rules apply to a
				request of every method, a CONNECT request included.

		Limits:
			The function refuses input that exceeds the limits named by FL_HTTP_MAX_HEADER_SECTION_SIZE,
			FL_HTTP_MAX_REQUEST_LINE_SIZE, FL_HTTP_MAX_FIELD_LINE_SIZE, FL_HTTP_MAX_FIELD_LINE_COUNT
			and FL_HTTP_MAX_CHUNK_SIZE_DIGITS, and a Content-Length value or a chunk size larger than
			the largest one given above. Beyond a limit the function can not determine the length of the request
			within the bounded buffering it allows, so the length is impossible to determine. The
			limits are applied as soon as they are exceeded, before the offending line has been
			fully received, so that a peer cannot force the caller to grow its receive buffer
			without bound by never terminating a line. The size of the message body is not limited
			by this function. A message body or a chunk that is larger than what the range of
			size_t can address can never be received, so it is reported as incomplete.

	Parameters:
		requestDataSize:
			Size in bytes of the buffer pointed to by requestData.
			May be zero, in which case nothing of the request has been received yet and it is
			reported as incomplete.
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
		rejection of a request: when the continuation context does not describe a parsing
		operation this function can continue, and when a parameter does not meet the requirements
		given for it above. In every case the connection the data
		was received from cannot be parsed further and should be closed.
*/

// Value of one field line of a request parsed by FlHttpParseRequestHeader.
//
// value is a copy of the field value with its leading and trailing whitespace removed and every
// obsolete line folding in it replaced by a single space. valueLength is its length in bytes, which
// does not include the null character that terminates it. The value may itself hold null bytes, so
// valueLength and not the terminating null character marks its end.
typedef struct
{
	size_t valueLength;
	char value[];
} FlHttpParsedRequestHeaderValue;

// One distinct field name of a request parsed by FlHttpParseRequestHeader, together with the values
// of every field line that carries the name.
//
// name is the field name as it is spelled on the first field line that carries it, and nameLength
// is its length in bytes, which does not include the null character that terminates it. valueTable
// points to an array of valueCount pointers to the values of those field lines, in the order in
// which the lines were received. valueCount is never zero.
typedef struct
{
	size_t nameLength;
	char* name;
	size_t valueCount;
	FlHttpParsedRequestHeaderValue** valueTable;
} FlHttpParsedRequestHeader;

// A request parsed by FlHttpParseRequestHeader. The function writes this structure at the beginning
// of the buffer of the caller, and everything the structure refers to after it in the same buffer.
//
// method and url are the method and the request target of the request line, and methodLength and
// urlLength are their lengths in bytes, which do not include the null characters that terminate
// them. headerTable holds headerCount entries, one for every distinct field name of the header
// section, in the order in which the first field line of each name was received. headerCount is
// zero for a request without field lines.
typedef struct
{
	size_t methodLength;
	char* method;
	size_t urlLength;
	char* url;
	size_t headerCount; // limited to FL_HTTP_MAX_HEADER_COUNT
	FlHttpParsedRequestHeader headerTable[];
} FlHttpParsedRequest;

// Size in bytes of a buffer that holds the parsed form of every request that FlHttpParseRequestHeader
// accepts. A caller that gives the function a buffer of at least this size never receives
// HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), so the buffer can be allocated once at
// initialization.
//
// The size is an upper bound. The header section has at most FL_HTTP_MAX_FIELD_LINE_COUNT field
// lines, and every field line adds at most one value, the pointer to it and the padding that aligns
// it. The bytes of the method, the request target, the field names and the field values, together
// with the null characters that terminate them, never take more space than the header section they
// are copied from, because the bytes of the section that are not copied, such as the colon and the
// line terminator of every field line and the two spaces and the version of the request line,
// outnumber the null characters that are added.
#define FL_HTTP_MAX_PARSED_REQUEST_SIZE (sizeof(FlHttpParsedRequest) + (FL_HTTP_MAX_HEADER_COUNT * sizeof(FlHttpParsedRequestHeader)) + (FL_HTTP_MAX_FIELD_LINE_COUNT * (sizeof(FlHttpParsedRequestHeaderValue*) + sizeof(FlHttpParsedRequestHeaderValue) + (sizeof(size_t) - 1))) + FL_HTTP_MAX_HEADER_SECTION_SIZE)

// State of an unfinished request header parsing operation, carried by the caller from one call of
// FlHttpParseRequestHeader to the next.
//
// The structure is a plain data structure. It is initialized by filling it with zero bytes, it
// owns nothing, and it needs no operation to release it. Its fields are internal to the parser and
// have no meaning to the caller.
typedef struct
{
	FlHttpParsingContinuationContext requestParsingContext;
} FlHttpRequestHeaderParsingContinuationContext;

HRESULT FlHttpParseRequestHeader(
	_In_ size_t requestDataSize,
	_In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData,
	_Out_ size_t* parsedDataSize,
	_Inout_ FlHttpRequestHeaderParsingContinuationContext* parsingContinuationContext,
	_In_ size_t parsedRequestBufferSize,
	_Out_writes_bytes_to_opt_(parsedRequestBufferSize, *parsedRequestSize) _When_(parsedRequestBufferSize != 0, _Pre_notnull_) FlHttpParsedRequest* parsedRequestBuffer,
	_Out_ size_t* parsedRequestSize);
/*
	Function:
		FlHttpParseRequestHeader

	Description:
		This function parses the request line and the header section of the HTTP request at the
		beginning of a network input stream buffer, and writes an organized copy of them into a
		single buffer of the caller, beginning with a FlHttpParsedRequest structure.

		Parsing stops at the end of the header section, which is where the message body of the
		request begins. On success the size of the request line and the header section is reported,
		which is the offset of the first byte of the message body. The message body, and the bytes
		of any request that follows it on a pipelined connection, are not examined.

		The function rejects a request only when the length of the request is impossible to
		determine or ambiguous, and it decides that exactly as FlHttpParseRequestLength, declared
		above, does for everything up to the end of the header section. The sections "Reasons for
		rejection", "Not validated" and "CONNECT requests" of FlHttpParseRequestLength, and the rules
		of its grammar for the start of the request, line terminators, the request line, field lines
		and the message body length, apply to this function unchanged. In particular a request is
		rejected for a Content-Length field together with a Transfer-Encoding field, for a
		Transfer-Encoding list in which chunked is not the final coding or occurs more than once,
		for a Transfer-Encoding field on an HTTP/1.0 request, for a Content-Length value that does
		not follow its grammar, for a repeated Content-Length field and for an obfuscated
		Transfer-Encoding field, because the header section alone decides all of them.
		Two things differ from FlHttpParseRequestLength:
			- The rules for chunk size lines, chunk data and the trailer section are not applied,
			  because the message body is not parsed. A request that this function accepts can
			  therefore still be rejected by FlHttpParseRequestLength because of its message body.
			- A header section with more than FL_HTTP_MAX_HEADER_COUNT distinct field names is
			  rejected, as described in the section "Limits" below.

		The function is intended to be called on a receive buffer that is filled incrementally from
		a connection, in the same way as FlHttpParseRequestLength. Parsing the header of one request
		is a sequence of one or more calls that share one continuation context:

			1. Fill the continuation context with zero bytes.
			2. Call this function with the data received so far.
			3. While the function returns HRESULT_FROM_WIN32(ERROR_MORE_DATA), receive more data,
			   append it to the end of the buffer and call the function again with the same
			   continuation context and with the larger buffer.

		Between the calls of one such sequence the buffer must keep the bytes it already held and
		grow only at its end. The buffer is treated as fully untrusted input. The function never
		reads outside the range described by requestDataSize and requestData, always terminates,
		and never modifies the input. The function allocates no memory and acquires no other
		run-time resource, and all state of an unfinished parsing operation lives in the
		continuation context of the caller, so parsing the same input always produces the same
		result and any number of connections may be parsed at the same time.

		The parsed request is written to parsedRequestBuffer only when the function returns S_OK.
		When the header section is complete and accepted but parsedRequestBufferSize is smaller than
		the parsed request, the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER),
		writes the required size to parsedRequestSize and writes nothing to parsedRequestBuffer. The
		continuation context then stays valid, and the caller can call the function again with the
		same continuation context and a buffer of at least the required size.
		To determine the required size without writing any output, call the function with
		parsedRequestBufferSize set to 0 and parsedRequestBuffer set to NULL.
		A buffer of FL_HTTP_MAX_PARSED_REQUEST_SIZE bytes holds every request that the function
		accepts. A caller that allocates such a buffer when it initializes never receives
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and needs no second call.

	Parsed request:
		On success the buffer begins with a FlHttpParsedRequest structure. Everything the structure
		refers to, directly or through other pointers, lies in the same buffer within its first
		*parsedRequestSize bytes. How that data is arranged after the structure is not specified, but
		every one of those bytes is written, padding included, so the bytes of the parsed request
		depend on nothing but the request and the address of the buffer.

		The parsed request holds copies of the parts of the request, and none of its pointers points
		into requestData, so the caller may reuse or release the receive buffer as soon as the
		function returns. The pointers are absolute addresses, so the parsed request stays valid
		only as long as the buffer that holds it does, and the buffer must not be moved or copied to
		another address.

		method and url hold the method and the request target of the request line, byte for byte as
		they were received. The request target is in whatever form the request sent it, such as the
		origin form, the absolute form, the authority form or the asterisk form, so it is not always
		a URL. Neither of them is decoded or validated, as the section "Not validated" of
		FlHttpParseRequestLength describes.

		Every string of the parsed request, which is the method, the request target, every field
		name and every field value, is accompanied by its length in bytes and followed by a null
		character that the length does not include. The method, the request target and the field
		values may themselves hold null bytes, because the function does not reject them, so the
		length and not the terminating null character marks the end of a string. The bytes are not
		validated as UTF-8.

		headerTable holds headerCount entries, one for every distinct field name of the header
		section. Field names are compared without regard to ASCII letter case, so field lines whose
		names differ only in letter case are merged into one entry. The entries are in the order in
		which the first field line of each name was received, and the name of an entry is spelled as
		it is on that first field line.
		The valueTable of an entry points to an array of valueCount pointers, one to the value of
		every field line that carries the name, in the order in which the field lines were received.
		valueCount is never zero. The values are kept apart: the values of several field lines are
		not joined into one comma separated list, and a comma separated list on one field line is
		not split into several values.

		A field value is the field value of its field line with its leading and trailing whitespace
		removed, because RFC 9110 does not count that whitespace as part of the value. Every
		obsolete line folding inside the value is replaced, together with the whitespace around it,
		by a single space, as RFC 9112 asks a recipient to do. A field value may be empty.

		The Content-Length and Transfer-Encoding fields are part of headerTable like any other
		field. Their values have passed the rules of FlHttpParseRequestLength: a Content-Length
		value is a valid decimal length, and when the request has Transfer-Encoding fields, their
		combined list of codings ends with the chunked coding, which occurs in it only once.

		The empty lines that may precede the request line and the protocol version of the request
		are not part of the parsed request.

	Limits:
		The function applies the limits of FlHttpParseRequestLength to the request line and the
		header section, in the same way and for the same reason.
		In addition, a header section with more than FL_HTTP_MAX_HEADER_COUNT distinct field names
		is refused. The parsed request has no room for more names, so such a request exceeds a limit
		of this function, beyond which its length is treated as impossible to determine, as for any
		other limit.

	Parameters:
		requestDataSize:
			Size in bytes of the buffer pointed to by requestData.
			May be zero, in which case nothing of the request has been received yet and it is
			reported as incomplete.
			Must not be smaller than it was on the previous call made with the same continuation
			context.

		requestData:
			Pointer to the beginning of the buffer holding the received request data.
			The first byte of the buffer is the first byte of the request.
			May be NULL only when requestDataSize is zero.

		parsedDataSize:
			Receives a byte count whose meaning depends on the return value.
			On S_OK it receives the size of the request line and the header section, including the
			empty lines that precede the request line and the empty line that ends the header
			section. This is the offset of the first byte of the message body, or of the next
			request when the request has no message body.
			On HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) it receives the same size as on S_OK.
			On HRESULT_FROM_WIN32(ERROR_MORE_DATA) it receives the number of leading bytes that
			have been validated and consumed so far, which is the offset at which parsing will
			continue on the next call. This value is never greater than requestDataSize.
			On HRESULT_FROM_WIN32(ERROR_INVALID_DATA) it receives zero.
			This parameter is always written and must not be NULL.

		parsingContinuationContext:
			Address of the context that carries the state of the parsing operation from one call to
			the next.
			Before the first call made for a request the context must be filled with zero bytes,
			for example with memset(parsingContinuationContext, 0, sizeof(FlHttpRequestHeaderParsingContinuationContext)).
			While the function returns HRESULT_FROM_WIN32(ERROR_MORE_DATA) or
			HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) the context describes where parsing
			stopped and must be passed unchanged to the next call for the same request.
			When the function returns S_OK or HRESULT_FROM_WIN32(ERROR_INVALID_DATA) the content of
			the context is undefined, and the context must be filled with zero bytes again before
			it is used for another request.
			The context is a plain data structure that owns nothing, so it needs no initialization
			other than being filled with zero bytes and no operation to release it.
			Must not be NULL.

		parsedRequestBufferSize:
			Size in bytes of the buffer pointed to by parsedRequestBuffer.
			May be zero, to determine the required size of the buffer without writing any output.

		parsedRequestBuffer:
			Pointer to the buffer that receives the parsed request, beginning with a
			FlHttpParsedRequest structure, as the section "Parsed request" above describes.
			The buffer must be aligned for a FlHttpParsedRequest structure, which memory returned
			by malloc is.
			Nothing is written to the buffer unless the function returns S_OK.
			May be NULL only when parsedRequestBufferSize is zero.

		parsedRequestSize:
			Receives a byte count whose meaning depends on the return value.
			On S_OK it receives the number of leading bytes of parsedRequestBuffer that hold the
			parsed request.
			On HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) it receives the size in bytes that
			parsedRequestBuffer needs to hold the parsed request, which is never greater than
			FL_HTTP_MAX_PARSED_REQUEST_SIZE.
			On every other return value it receives zero.
			This parameter is always written and must not be NULL.

	Return value:
		Returns HRESULT_FROM_WIN32(ERROR_SUCCESS), which is S_OK, when the buffer begins with a
		complete request line and header section that are accepted, and the parsed request has
		been written to parsedRequestBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_MORE_DATA) when everything received so far can still begin
		a request whose length can be determined, but the header section is not complete and more
		data is required to parse it.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) when the request line and the header
		section are complete and accepted, but parsedRequestBufferSize is smaller than the parsed
		request. Nothing has been written to parsedRequestBuffer, and the required size has been
		written to parsedRequestSize. A request that is rejected is reported as
		HRESULT_FROM_WIN32(ERROR_INVALID_DATA) also when the buffer is too small.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_DATA) when the length of the request at the
		beginning of the buffer is impossible to determine or ambiguous, including when the request
		exceeds a limit of this function. This is the only reason for which a request is rejected.
		The same value is also returned in the cases of the calling contract, which are not the
		rejection of a request: when the continuation context does not describe a parsing operation
		this function can continue, when parsedRequestBuffer
		is not aligned for a FlHttpParsedRequest structure, and when a parameter does not meet the
		requirements given for it above. In every case the connection the data was received from
		cannot be parsed further and should be closed.
*/

// Type of the message body of a request, which tells how the message body is read. It is reported by
// FlHttpGetRequestBodyType.
typedef enum FL_HTTP_BODY_TYPE
{
	// The framing of the message body can not be determined from the parsed request. The connection
	// can not be read further and should be closed.
	FL_HTTP_BODY_TYPE_UNKNOWN = 0,

	// The request has no message body.
	FL_HTTP_BODY_TYPE_NONE = 1,

	// The message body is as many bytes as the Content-Length field of the request states.
	FL_HTTP_BODY_TYPE_CONTENT_LENGTH = 2,

	// The message body is a chunked message body.
	FL_HTTP_BODY_TYPE_CHUNKED = 3
} FL_HTTP_BODY_TYPE;

FL_HTTP_BODY_TYPE FlHttpGetRequestBodyType(_In_ const FlHttpParsedRequest* parsedRequest, _Out_ size_t* contentLength);
/*
	Function:
		FlHttpGetRequestBodyType

	Description:
		This function determines from a parsed request how the message body of the request is read,
		which is step 2 of the usage pattern at the beginning of this header.

		The type is decided by the framing fields of the request, as RFC 9112 decides the length of the
		message body of a request:
			- A request with Transfer-Encoding fields has a chunked message body, which is read with
			  FlHttpParseRequestChunk, FlHttpSeekToNextRequestChunk and FlHttpParseRequestTrailer.
			- A request with a Content-Length field has a message body of as many bytes as the field
			  states, which the caller reads from the stream without the functions of this header. A
			  Content-Length of zero is a message body of zero bytes, so such a request is complete as
			  soon as its header has been parsed.
			- A request with neither field has no message body.
		The method of the request is not examined, so a CONNECT request with a framing field is given
		the type of its framing like a request of any other method. Rejecting such a request is left to
		the caller, as the section "CONNECT requests" of FlHttpParseRequestLength describes.

		FlHttpParseRequestHeader accepts only a request whose framing fields determine the length of
		its message body, so every parsed request it writes has one of the three types above. The
		parsed request is memory of the caller, however, so this function examines the framing fields
		again instead of trusting them, and reports the type as unknown when they do not describe a
		framing that FlHttpParseRequestHeader accepts: when the request has both framing fields, more
		than one Content-Length value, a Content-Length value that is not one or more decimal digits,
		or Transfer-Encoding values whose combined list of codings does not end with the chunked coding
		or holds it more than once. Field names are compared without regard to ASCII letter case.

		A Content-Length value that is larger than the largest value of size_t is reported as unknown
		as well, because the caller could not count the bytes of the message body. That is possible
		only where size_t has 32 bits, because every Content-Length value that FlHttpParseRequestHeader
		accepts fits in a size_t of 64 bits.

		The function does not modify the parsed request, allocates no memory and acquires no other
		run-time resource.

	Parameters:
		parsedRequest:
			Pointer to a parsed request that FlHttpParseRequestHeader has written and returned S_OK for,
			in a buffer that has not been changed or moved since. The pointers inside the parsed request
			are followed without being checked against the bounds of its buffer, which this function
			does not know.
			Must not be NULL.

		contentLength:
			Receives the length of the message body in bytes when the function returns
			FL_HTTP_BODY_TYPE_CONTENT_LENGTH, and zero for every other type. It is meaningful only with
			FL_HTTP_BODY_TYPE_CONTENT_LENGTH.
			This parameter is always written and must not be NULL.

	Return value:
		Returns FL_HTTP_BODY_TYPE_NONE when the request has no message body.
		Returns FL_HTTP_BODY_TYPE_CONTENT_LENGTH when the message body is as many bytes as
		*contentLength.
		Returns FL_HTTP_BODY_TYPE_CHUNKED when the message body is a chunked message body.
		Returns FL_HTTP_BODY_TYPE_UNKNOWN when the framing of the message body can not be determined
		from the parsed request, as described above, and when a parameter does not meet the
		requirements given for it above. The caller then stops reading from the stream and closes the
		connection, because the end of the request can not be determined.
*/

// One chunk extension of a chunk read by FlHttpParseRequestChunk.
//
// The name and the value are located by their offsets in the request data of the call that returned
// S_OK for the chunk and by their lengths in bytes. They are not copied and not null terminated, and
// they are valid only as long as the caller keeps those bytes. hasValue is non-zero when the extension
// has an equals sign, which tells an extension without a value, such as ";a", apart from one with an
// empty value, such as ";a=". valueOffset and valueLength are zero when hasValue is zero.
typedef struct
{
	size_t nameOffset;
	size_t nameLength;
	size_t valueOffset;
	size_t valueLength;
	uint32_t hasValue;
} FlHttpParsedChunkExtension;

// The chunk size line of a chunk read by FlHttpParseRequestChunk.
//
// chunkSize is the size in bytes of the data of the chunk, which the caller reads from the stream after
// the chunk size line. isLastChunk is non-zero when the chunk is the last chunk, whose size is zero.
// extensionTable holds the extensionCount extensions of the chunk, in the order of the chunk size line.
typedef struct
{
	uint32_t isLastChunk;
	uint64_t chunkSize;
	size_t extensionCount;
	FlHttpParsedChunkExtension extensionTable[FL_HTTP_MAX_CHUNK_EXTENSION_COUNT];
} FlHttpParsedChunk;

// State of an unfinished parsing operation of a chunk size line, carried by the caller from one call
// of FlHttpParseRequestChunk to the next.
//
// The structure is a plain data structure. It is initialized by filling it with zero bytes, it
// owns nothing, and it needs no operation to release it. Its fields are internal to the parser and
// have no meaning to the caller.
typedef struct
{
	size_t parsedSize;
	uint64_t chunkSize;
	uint32_t parsingState;
	uint32_t digitCount;
} FlHttpChunkParsingContinuationContext;

HRESULT FlHttpParseRequestChunk(
	_In_ size_t requestDataSize,
	_In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData,
	_Out_ size_t* parsedDataSize,
	_Inout_ FlHttpChunkParsingContinuationContext* parsingContinuationContext,
	_Out_ FlHttpParsedChunk* parsedChunk);
/*
	Function:
		FlHttpParseRequestChunk

	Description:
		This function parses the chunk size line at the beginning of a chunk of a chunked message body,
		which holds the size of the chunk and its extensions. It is step 3a of the usage pattern at the
		beginning of this header.

		The first byte of the data is the first byte of a chunk. For the first chunk of a message body
		that is the first byte of the message body, which follows the bytes that
		FlHttpParseRequestHeader reported as the size of the request line and the header section. For
		every later chunk it is the first byte after the bytes that FlHttpSeekToNextRequestChunk
		reported. The function parses the chunk size line only. The data of the chunk, which follows the
		chunk size line, is read by the caller without the functions of this header, and this function
		does not examine it.

		The function is intended to be called on a receive buffer that is filled incrementally from a
		connection. Parsing one chunk size line is a sequence of one or more calls that share one
		continuation context:

			1. Fill the continuation context with zero bytes.
			2. Call this function with the data received so far.
			3. While the function returns HRESULT_FROM_WIN32(ERROR_MORE_DATA), receive more data,
			   append it to the end of the buffer and call the function again with the same
			   continuation context and with the larger buffer.

		Between the calls of one such sequence the buffer must keep the bytes it already held and grow
		only at its end. The function continues from where it stopped and validates every byte once, as
		it arrives, and when the line is complete it walks the line once more to locate the chunk
		extensions, whose offsets the continuation context has no room for. A chunk size line therefore
		costs the same to parse whatever number of pieces it arrives in. The continuation context must be
		filled with zero bytes again before the chunk size line of the next chunk is parsed.

		The buffer is treated as fully untrusted input. The function never reads outside the range
		described by requestDataSize and requestData, always terminates, and never modifies the input.
		The function allocates no memory and acquires no other run-time resource, and all state of an
		unfinished parsing operation lives in the continuation context of the caller, so parsing the
		same input always produces the same result and any number of message bodies may be read at the
		same time.

		The function rejects a chunk size line only when the length of the request is impossible to
		determine or ambiguous, and it decides that exactly as FlHttpParseRequestLength does: the rules
		of FlHttpParseRequestLength for chunk size lines and chunk extensions, together with its rules
		for line terminators, apply to this function unchanged. In particular a chunk size line is
		terminated only by a carriage return immediately followed by a line feed. The one rejection
		that FlHttpParseRequestLength does not make is the limit on the number of extensions of a chunk,
		which the section "Limits" below describes.

		When the function returns S_OK, the data of the chunk begins at the offset *parsedDataSize. The
		chunkSize bytes of the data are followed by a carriage return and a line feed, which
		FlHttpSeekToNextRequestChunk checks and skips. The last chunk, whose size is zero, has neither
		data nor that line terminator. It is followed by the trailer section, which
		FlHttpParseRequestTrailer parses beginning at the offset *parsedDataSize.

		The data of a chunk is read before the request is complete. A later step can still reject the
		request, for example when the data of a chunk is not followed by a carriage return and a line
		feed, or when a later chunk size line is malformed. A caller that acts on the data before the
		request is complete must therefore be prepared to discard the whole request when a later step
		rejects it.

	Chunk extensions:
		The chunk extensions are the part of a chunk size line after the chunk size. RFC 9112 defines
		every extension as a semicolon followed by a name, optionally followed by an equals sign and a
		value, which is a token or a quoted string, with optional whitespace around the semicolon and
		the equals sign. The extensions are not a comma separated list, and a comma has no meaning in
		them.

		FlHttpParseRequestLength does not examine chunk extensions apart from where their quoted
		strings end. This function accepts every chunk extension that FlHttpParseRequestLength accepts,
		including extensions that do not follow the grammar of RFC 9112, and describes each of them
		instead of rejecting it. The extensions of a chunk are split as follows:
			- The extensions begin at the first semicolon after the chunk size. Every semicolon that is
			  not inside a quoted string begins a new extension, which ends at the next such semicolon
			  or at the end of the line. Two semicolons in a row therefore give an empty extension.
			- A quoted string begins with a quotation mark and ends with the next quotation mark that is
			  not part of a quoted pair, and a backslash inside a quoted string begins a quoted pair
			  together with the byte after it, exactly as FlHttpParseRequestLength reads them.
			- The spaces and horizontal tabs at both ends of an extension are not part of it.
			- The name is the part of the extension before the first equals sign that is not inside a
			  quoted string, and the value is the part after that equals sign, each without the spaces
			  and horizontal tabs at its ends. An extension without such an equals sign is a name
			  without a value.
			- The name and the value are reported exactly as they were received. A quoted value keeps
			  its quotation marks and its backslashes, and neither the name nor the value is otherwise
			  validated.
		For example, the extensions

			;a=1 ; b ;a="x;y"

		are three extensions: a with the value 1, b without a value, and a with the value "x;y",
		including its quotation marks. The extension ;=b has an empty name and the value b, the
		extension ;a b=c has the name "a b" and the value c, and ;; is two empty extensions.

		RFC 9112 does not define what an extension name that occurs more than once in one chunk
		means, and the rules of RFC 9110 for combining fields do not apply to chunk extensions. The
		extensions are therefore never merged. Every extension is reported as an entry of its own, in
		the order in which it appears in the chunk size line, also when its name equals the name of an
		earlier extension of the same chunk. Interpreting the extensions, comparing their names, and
		ignoring the extensions the caller does not recognize, as RFC 9112 requires of a recipient, is
		left to the caller.

	Limits:
		A chunk size line is subject to the limit FL_HTTP_MAX_FIELD_LINE_SIZE exactly as in
		FlHttpParseRequestLength, which is applied as soon as it is exceeded, before the line has been
		fully received. In addition, a chunk with more than FL_HTTP_MAX_CHUNK_EXTENSION_COUNT
		extensions is rejected. The parsed chunk has no room for more extensions, so such a chunk
		exceeds a limit of this function, beyond which its length is treated as impossible to
		determine, as for any other limit. The size of a chunk, the number of chunks and the size of
		the message body are not limited.

	Parameters:
		requestDataSize:
			Size in bytes of the buffer pointed to by requestData.
			May be zero, in which case nothing of the chunk size line has been received yet and
			HRESULT_FROM_WIN32(ERROR_MORE_DATA) is returned, unless the continuation context can not be
			continued.
			Must not be smaller than it was on the previous call made with the same continuation
			context.

		requestData:
			Pointer to the beginning of the buffer holding the received data, whose first byte is the
			first byte of the chunk.
			May be NULL only when requestDataSize is zero.

		parsedDataSize:
			Receives a byte count whose meaning depends on the return value.
			On S_OK it receives the size of the chunk size line including its line terminator, which is
			the offset of the first byte of the data of the chunk, or of the trailer section after the
			last chunk.
			On HRESULT_FROM_WIN32(ERROR_MORE_DATA) it receives the number of leading bytes that have
			been validated so far, which is never greater than requestDataSize.
			On HRESULT_FROM_WIN32(ERROR_INVALID_DATA) it receives zero.
			This parameter is always written and must not be NULL.

		parsingContinuationContext:
			Address of the context that carries the state of the parsing operation from one call to the
			next.
			Before the first call made for a chunk size line the context must be filled with zero
			bytes, for example with memset(parsingContinuationContext, 0, sizeof(FlHttpChunkParsingContinuationContext)).
			While the function returns HRESULT_FROM_WIN32(ERROR_MORE_DATA) the context describes where
			parsing stopped and must be passed unchanged to the next call for the same chunk size line.
			When the function returns anything else the content of the context is undefined, and the
			context must be filled with zero bytes again before it is used for another chunk size line.
			The context is a plain data structure that owns nothing, so it needs no initialization
			other than being filled with zero bytes and no operation to release it.
			Must not be NULL.

		parsedChunk:
			Address of the structure that receives the parsed chunk size line.
			On S_OK it receives the size of the chunk, whether the chunk is the last chunk, and the
			extensions of the chunk, which the section "Chunk extensions" above describes. The offsets
			of the extensions are offsets into the requestData of this call, and every range they
			describe lies within the first *parsedDataSize bytes of it, so they are valid as long as the
			caller keeps those bytes.
			On every other return value the structure is filled with zero bytes.
			Must not be NULL.

	Return value:
		Returns HRESULT_FROM_WIN32(ERROR_SUCCESS), which is S_OK, when the buffer begins with a complete
		chunk size line, which has been parsed.
		Returns HRESULT_FROM_WIN32(ERROR_MORE_DATA) when everything received so far can still begin a
		chunk size line whose length can be determined, but the line is not complete.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_DATA) when the length of the request is impossible to
		determine or ambiguous, including when the chunk size line exceeds a limit of this function.
		This is the only reason for which a chunk size line is rejected. The same value is also returned
		in the cases of the calling contract, which are not the rejection of a request: when the
		continuation context does not describe a parsing operation this function can continue, and
		when a parameter does not meet the requirements given for it above. In every case the
		connection the data was received from cannot be parsed further and should be closed.
*/

HRESULT FlHttpSeekToNextRequestChunk(
	_In_ size_t requestDataSize,
	_In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData,
	_Out_ size_t* seekLength);
/*
	Function:
		FlHttpSeekToNextRequestChunk

	Description:
		This function checks and skips the line terminator that ends the data of a chunk of a chunked
		message body, so that the stream is at the beginning of the next chunk. It is step 3c of the
		usage pattern at the beginning of this header, which is made after every chunk other than the
		last chunk.

		The first byte of the data is the first byte after the data of the chunk, which is the byte that
		follows the chunkSize bytes that the caller has read after the chunk size line that
		FlHttpParseRequestChunk parsed.

		RFC 9112 requires the data of a chunk to be followed by a carriage return and a line feed. When
		anything else follows the data, the size of the chunk does not match the data that was sent, and
		the length of the request is ambiguous, because a recipient that looks for the next line
		terminator instead reads a different chunk length. Such data is rejected, exactly as
		FlHttpParseRequestLength rejects it.

		The line terminator is two bytes long, so the function needs no continuation context. While it
		returns HRESULT_FROM_WIN32(ERROR_MORE_DATA), the caller receives more data, appends it to the
		end of the buffer and calls the function again with the larger buffer.

		The buffer is treated as fully untrusted input. The function never reads outside the range
		described by requestDataSize and requestData, never modifies the input, allocates no memory and
		acquires no other run-time resource.

	Parameters:
		requestDataSize:
			Size in bytes of the buffer pointed to by requestData.
			May be zero, in which case nothing of the line terminator has been received yet and
			HRESULT_FROM_WIN32(ERROR_MORE_DATA) is returned.

		requestData:
			Pointer to the beginning of the buffer holding the received data, whose first byte is the
			first byte after the data of the chunk.
			May be NULL only when requestDataSize is zero.

		seekLength:
			On S_OK it receives the size of the line terminator, which is two. That is the offset of the
			first byte of the next chunk, where FlHttpParseRequestChunk parses the next chunk size line.
			On every other return value it receives zero.
			This parameter is always written and must not be NULL.

	Return value:
		Returns HRESULT_FROM_WIN32(ERROR_SUCCESS), which is S_OK, when the buffer begins with a carriage
		return immediately followed by a line feed.
		Returns HRESULT_FROM_WIN32(ERROR_MORE_DATA) when the buffer is empty or holds nothing but a
		carriage return, so that the line terminator is not complete yet.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_DATA) when the buffer begins with anything other than a
		carriage return, or with a carriage return followed by anything other than a line feed, which
		makes the length of the request ambiguous. The same value is also returned when a parameter does
		not meet the requirements given for it above. In every case the connection the data was
		received from cannot be parsed further and should be closed.
*/

// Size in bytes of a buffer that holds the parsed form of every trailer section that
// FlHttpParseRequestTrailer accepts. A caller that gives the function a buffer of at least this size
// never receives HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), so the buffer can be allocated once at
// initialization.
//
// The size is an upper bound, made up like FL_HTTP_MAX_PARSED_REQUEST_SIZE without the
// FlHttpParsedRequest structure: at most FL_HTTP_MAX_HEADER_COUNT field names, at most
// FL_HTTP_MAX_FIELD_LINE_COUNT values with the pointer to each and the padding that aligns each, and
// the bytes of the names and the values with their terminating null characters, which never take more
// space than the trailer section they are copied from, because the colon and the line terminator of
// every field line are not copied.
#define FL_HTTP_MAX_PARSED_TRAILER_SIZE ((FL_HTTP_MAX_HEADER_COUNT * sizeof(FlHttpParsedRequestHeader)) + (FL_HTTP_MAX_FIELD_LINE_COUNT * (sizeof(FlHttpParsedRequestHeaderValue*) + sizeof(FlHttpParsedRequestHeaderValue) + (sizeof(size_t) - 1))) + FL_HTTP_MAX_HEADER_SECTION_SIZE)

// State of an unfinished parsing operation of a trailer section, carried by the caller from one call
// of FlHttpParseRequestTrailer to the next.
//
// The structure is a plain data structure. It is initialized by filling it with zero bytes, it
// owns nothing, and it needs no operation to release it. Its fields are internal to the parser and
// have no meaning to the caller.
typedef struct
{
	FlHttpParsingContinuationContext requestParsingContext;
} FlHttpTrailerParsingContinuationContext;

HRESULT FlHttpParseRequestTrailer(
	_In_ size_t requestDataSize,
	_In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData,
	_Out_ size_t* parsedDataSize,
	_Inout_ FlHttpTrailerParsingContinuationContext* parsingContinuationContext,
	_In_ size_t trailerBufferSize,
	_Out_writes_bytes_to_opt_(trailerBufferSize, *parsedTrailerDataSize) _When_(trailerBufferSize != 0, _Pre_notnull_) FlHttpParsedRequestHeader* trailerBuffer,
	_Out_ size_t* parsedTrailerDataSize,
	_Out_ size_t* parsedTrailerCount);
/*
	Function:
		FlHttpParseRequestTrailer

	Description:
		This function parses the trailer section of a chunked message body, which follows the last
		chunk and ends the message body, and writes an organized copy of its field lines into a single
		buffer of the caller, beginning with an array of FlHttpParsedRequestHeader structures. It is
		step 3d of the usage pattern at the beginning of this header.

		The first byte of the data is the first byte of the trailer section, which follows the bytes
		that FlHttpParseRequestChunk reported as the size of the chunk size line of the last chunk. A
		chunked message body has exactly one trailer section, after the last chunk. It is a section of
		field lines like the header section, and it always ends with an empty line, also when it holds
		no field lines. When the function returns S_OK, *parsedDataSize is the size of the trailer
		section through that empty line, so the request ends there, and the next request of the
		connection begins at that offset.

		The function rejects a trailer section only when the length of the request is impossible to
		determine or ambiguous, and it decides that exactly as FlHttpParseRequestLength does for the
		trailer section: the rules of FlHttpParseRequestLength for line terminators, field lines,
		obsolete line folding and the trailer section apply to this function unchanged. In particular a
		trailer section with a Content-Length field, a Transfer-Encoding field, or a field whose name
		begins with "Transfer-Encoding" is rejected, and so is a trailer section whose first line is a
		folded line. The one rejection that FlHttpParseRequestLength does not make is the limit on the
		number of distinct field names, which the section "Limits" below describes.

		The function is intended to be called on a receive buffer that is filled incrementally from a
		connection, in the same way as FlHttpParseRequestHeader. Parsing one trailer section is a
		sequence of one or more calls that share one continuation context:

			1. Fill the continuation context with zero bytes.
			2. Call this function with the data received so far.
			3. While the function returns HRESULT_FROM_WIN32(ERROR_MORE_DATA), receive more data,
			   append it to the end of the buffer and call the function again with the same
			   continuation context and with the larger buffer.

		Between the calls of one such sequence the buffer must keep the bytes it already held and grow
		only at its end. The buffer is treated as fully untrusted input. The function never reads
		outside the range described by requestDataSize and requestData, always terminates, and never
		modifies the input. The function allocates no memory and acquires no other run-time resource,
		and all state of an unfinished parsing operation lives in the continuation context of the
		caller, so parsing the same input always produces the same result and any number of connections
		may be parsed at the same time.

		The parsed trailer section is written to trailerBuffer only when the function returns S_OK.
		When the trailer section is complete and accepted but trailerBufferSize is smaller than the
		parsed trailer section, the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER),
		writes the required size to parsedTrailerDataSize and writes nothing to trailerBuffer. The
		continuation context then stays valid, and the caller can call the function again with the same
		continuation context and a buffer of at least the required size. To determine the required size
		without writing any output, call the function with trailerBufferSize set to 0 and trailerBuffer
		set to NULL. A trailer section without field lines needs no buffer at all, so for it the function
		returns S_OK with zero in parsedTrailerDataSize and in parsedTrailerCount, also when
		trailerBufferSize is 0. A buffer of FL_HTTP_MAX_PARSED_TRAILER_SIZE bytes holds every trailer
		section that the function accepts.

	Parsed trailer section:
		On success the buffer begins with an array of *parsedTrailerCount FlHttpParsedRequestHeader
		structures, one for every distinct field name of the trailer section. Everything the array
		refers to, directly or through other pointers, lies in the same buffer within its first
		*parsedTrailerDataSize bytes. How that data is arranged after the array is not specified, but
		every one of those bytes is written, padding included.

		The field lines of the trailer section are organized exactly as FlHttpParseRequestHeader
		organizes the field lines of the header section, which its section "Parsed request" describes.
		Field names are compared without regard to ASCII letter case and merged into one entry, which is
		spelled as the first field line of its name. The entries are in the order in which the first
		field line of each name was received, and the values of an entry are kept apart, in the order of
		their field lines. The whitespace at both ends of every value is removed, and every obsolete line
		folding inside a value is replaced, together with the whitespace around it, by a single space.
		Every string is accompanied by its length and followed by a null character that the length does
		not include, and it may itself hold null bytes. The parsed trailer section holds copies, so the
		caller may reuse the receive buffer as soon as the function returns. Its pointers are absolute
		addresses, so the buffer must not be moved or copied to another address.

	Limits:
		The function applies the limits of FlHttpParseRequestLength to the trailer section, in the same
		way and for the same reason: FL_HTTP_MAX_HEADER_SECTION_SIZE, measured from the first byte of
		the trailer section, FL_HTTP_MAX_FIELD_LINE_SIZE and FL_HTTP_MAX_FIELD_LINE_COUNT. In addition,
		a trailer section with more than FL_HTTP_MAX_HEADER_COUNT distinct field names is refused. The
		parsed trailer section has no room for more names, so such a request exceeds a limit of this
		function, beyond which its length is treated as impossible to determine, as for any other limit.

	Parameters:
		requestDataSize:
			Size in bytes of the buffer pointed to by requestData.
			May be zero, in which case nothing of the trailer section has been received yet and
			HRESULT_FROM_WIN32(ERROR_MORE_DATA) is returned, unless the continuation context can not be
			continued.
			Must not be smaller than it was on the previous call made with the same continuation
			context.

		requestData:
			Pointer to the beginning of the buffer holding the received data, whose first byte is the
			first byte of the trailer section.
			May be NULL only when requestDataSize is zero.

		parsedDataSize:
			Receives a byte count whose meaning depends on the return value.
			On S_OK it receives the size of the trailer section, through the line terminator of the
			empty line that ends it. That is the offset of the first byte after the request, where the
			next request of the connection begins.
			On HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) it receives the same size as on S_OK.
			On HRESULT_FROM_WIN32(ERROR_MORE_DATA) it receives the number of leading bytes that have
			been validated so far, which is never greater than requestDataSize.
			On HRESULT_FROM_WIN32(ERROR_INVALID_DATA) it receives zero.
			This parameter is always written and must not be NULL.

		parsingContinuationContext:
			Address of the context that carries the state of the parsing operation from one call to the
			next.
			Before the first call made for a trailer section the context must be filled with zero
			bytes, for example with memset(parsingContinuationContext, 0, sizeof(FlHttpTrailerParsingContinuationContext)).
			While the function returns HRESULT_FROM_WIN32(ERROR_MORE_DATA) or
			HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) the context describes where parsing stopped
			and must be passed unchanged to the next call for the same trailer section.
			When the function returns S_OK or HRESULT_FROM_WIN32(ERROR_INVALID_DATA) the content of the
			context is undefined, and the context must be filled with zero bytes again before it is used
			for another trailer section.
			The context is a plain data structure that owns nothing, so it needs no initialization
			other than being filled with zero bytes and no operation to release it.
			Must not be NULL.

		trailerBufferSize:
			Size in bytes of the buffer pointed to by trailerBuffer.
			May be zero, to determine the required size of the buffer without writing any output.

		trailerBuffer:
			Pointer to the buffer that receives the parsed trailer section, beginning with an array of
			FlHttpParsedRequestHeader structures, as the section "Parsed trailer section" above
			describes.
			The buffer must be aligned for a FlHttpParsedRequestHeader structure, which memory returned
			by malloc is.
			Nothing is written to the buffer unless the function returns S_OK.
			May be NULL only when trailerBufferSize is zero.

		parsedTrailerDataSize:
			Receives a byte count whose meaning depends on the return value.
			On S_OK it receives the number of leading bytes of trailerBuffer that hold the parsed
			trailer section, which is zero for a trailer section without field lines.
			On HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) it receives the size in bytes that
			trailerBuffer needs to hold the parsed trailer section, which is never greater than
			FL_HTTP_MAX_PARSED_TRAILER_SIZE.
			On every other return value it receives zero.
			This parameter is always written and must not be NULL.

		parsedTrailerCount:
			On S_OK it receives the number of FlHttpParsedRequestHeader structures at the beginning of
			trailerBuffer, which is the number of distinct field names of the trailer section and at
			most FL_HTTP_MAX_HEADER_COUNT.
			On every other return value it receives zero.
			This parameter is always written and must not be NULL.

	Return value:
		Returns HRESULT_FROM_WIN32(ERROR_SUCCESS), which is S_OK, when the buffer begins with a complete
		trailer section that is accepted, and the parsed trailer section has been written to
		trailerBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_MORE_DATA) when everything received so far can still begin a
		trailer section whose length can be determined, but the trailer section is not complete.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) when the trailer section is complete and
		accepted, but trailerBufferSize is smaller than the parsed trailer section. Nothing has been
		written to trailerBuffer, and the required size has been written to parsedTrailerDataSize. A
		trailer section that is rejected is reported as HRESULT_FROM_WIN32(ERROR_INVALID_DATA) also
		when the buffer is too small.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_DATA) when the length of the request is impossible to
		determine or ambiguous, including when the trailer section exceeds a limit of this function.
		This is the only reason for which a trailer section is rejected. The same value is also
		returned in the cases of the calling contract, which are not the rejection of a request: when
		the continuation context does not describe a parsing operation this function can continue, when
		trailerBuffer is not aligned for a FlHttpParsedRequestHeader structure, and when a parameter
		does not meet the requirements given for it above. In every case the connection the data was
		received from cannot be parsed further and should be closed.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_HTTP_H
