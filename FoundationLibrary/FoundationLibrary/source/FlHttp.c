/*
	HTTP/1.1 protocol parser by Santtu S. Nyman.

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

		The parser rejects a request only when the length of the request is impossible to determine
		or ambiguous, as FlHttp.h documents. Everything that does not take part in framing, such as
		the method, the request target, the minor version, the Host field, the values of fields other
		than Content-Length and Transfer-Encoding, the transfer codings before chunked and the content
		of chunk extensions, is passed over without being examined. The comment at every rejection
		names which of the two reasons it is.

		The parser is a state machine over the message, driven by FlHttpInternalContinueParsing. It
		walks the input buffer once, from the first byte of the request line towards the end of the
		message body, and every state either finishes the request, rejects it, or stops with the
		continuation context describing the position the next call has to continue from. It never
		writes to the input, never reads outside the buffer and allocates nothing.

		All parsing state lives in the continuation context of the caller, so the parser itself
		holds no state between calls and is safe to use for any number of connections at the same
		time. The context is memory of the caller like any other input, so the entry point checks
		the invariants of the context before any of its values is used as an offset into the buffer.
		That check is what keeps a stale, uninitialized or foreign context from moving the parser
		outside the buffer.

		Continuing means the bytes before the stored offset are never looked at again. Parsing a
		request that arrives in N pieces therefore costs the same as parsing it in one piece, and a
		peer can not make the caller spend time quadratic in the size of the request by sending it
		one byte at a time.

		Every line of the message is produced by FlHttpInternalScanLine, or by
		FlHttpInternalScanChunkSizeLine for the chunk size lines that only a carriage return and a
		line feed terminate. They are the only places that interpret line terminators and the only
		places that enforce a maximum line length.
		Enforcing the length there is what makes the parser safe against a peer that never
		terminates a line: as soon as the unterminated line is longer than its limit the input is
		rejected, instead of the caller being asked for yet more data forever. The same reasoning
		applies to the header and trailer section limits, which are checked against the amount of
		data already received rather than only against completed sections.

		FlHttpParseRequestHeader shares the state machine with FlHttpParseRequestLength. The state
		machine stops at the end of the header section for it, after every rule of framing that the
		header section decides, so the two functions reject exactly the same header sections. The
		parsed request is then built by walking the request line and the header section twice with
		FlHttpInternalWalkHeaderSection, once to measure the parsed request and once to write it. The
		walk validates the structure of the lines it uses on its own, so a context or data that the
		caller changed between calls can make it reject the request, but can never make it leave the
		request data or the buffer of the parsed request.

		The functions that read the message body piece by piece apply the same rules through the same
		code, so that reading a request with them rejects exactly what FlHttpParseRequestLength rejects,
		apart from the limits that only they have.
			- FlHttpParseRequestTrailer runs the state machine in the state of the trailer section, and
			  builds the parsed trailer section with FlHttpInternalWalkFieldLines and
			  FlHttpInternalWriteHeaderTableFrame, the same walk and frame writer that build the field
			  lines of a parsed request.
			- FlHttpParseRequestChunk validates a chunk size line with FlHttpInternalScanChunkSizeLine
			  and FlHttpInternalContinueChunkSizeLine, which are also what the state machine validates
			  chunk size lines with. Every received byte is validated once, as it arrives, and the
			  complete line is walked once more from its first byte to locate its extensions, which the
			  continuation context has no room for. That walk scans the line as a single call does, so
			  a changed context or changed data can make the function reject a line, but never report a
			  line differently from a single call.
			- FlHttpSeekToNextRequestChunk checks the line terminator after chunk data with
			  FlHttpInternalScanChunkDataTerminator, which the state machine uses for the same purpose.
			- FlHttpGetRequestBodyType parses Transfer-Encoding values with the field value functions of
			  the state machine, so the list grammar and the rules of the chunked coding are the same as
			  in the header section.

		All character classification is done in this file against explicit ASCII ranges. The
		classification functions of the C standard library depend on the user locale, and the
		Unicode case folding of FlUnicode.h is not the ASCII case folding that HTTP field names
		require, so neither is used here.
*/

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include "FlHttp.h"
#include <assert.h>
#include <string.h>

// Byte values of the message grammar that the parser compares against by name.
#define FL_HTTP_INTERNAL_CHARACTER_HORIZONTAL_TAB 0x09
#define FL_HTTP_INTERNAL_CHARACTER_LINE_FEED 0x0A
#define FL_HTTP_INTERNAL_CHARACTER_VERTICAL_TAB 0x0B
#define FL_HTTP_INTERNAL_CHARACTER_FORM_FEED 0x0C
#define FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN 0x0D
#define FL_HTTP_INTERNAL_CHARACTER_SPACE 0x20
#define FL_HTTP_INTERNAL_CHARACTER_QUOTATION_MARK 0x22
#define FL_HTTP_INTERNAL_CHARACTER_COMMA 0x2C
#define FL_HTTP_INTERNAL_CHARACTER_COLON 0x3A
#define FL_HTTP_INTERNAL_CHARACTER_SEMICOLON 0x3B
#define FL_HTTP_INTERNAL_CHARACTER_EQUALS_SIGN 0x3D
#define FL_HTTP_INTERNAL_CHARACTER_BACKSLASH 0x5C

// Number of bytes in the protocol version of the request line, which has the form "HTTP/1.y".
#define FL_HTTP_INTERNAL_VERSION_SIZE 8

// Offset of the minor version digit in the protocol version. The bytes before it are
// FL_HTTP_INTERNAL_VERSION_PREFIX.
#define FL_HTTP_INTERNAL_VERSION_MINOR_OFFSET 7

// The minor version digit of HTTP/1.0, which has no transfer codings. A request of any other minor
// version of HTTP/1 is framed as an HTTP/1.1 request, as RFC 9110 requires of a recipient that
// implements HTTP/1.1.
#define FL_HTTP_INTERNAL_HTTP_10_MINOR_VERSION '0'

// Value base of one hexadecimal digit of a chunk size.
#define FL_HTTP_INTERNAL_HEXADECIMAL_BASE 16

// Value base of one decimal digit of a Content-Length field value.
#define FL_HTTP_INTERNAL_DECIMAL_BASE 10

// Largest Content-Length value to which one more digit may be appended. This makes
// 18446744073709551609 the largest accepted Content-Length value.
#define FL_HTTP_INTERNAL_CONTENT_LENGTH_DIGIT_LIMIT ((UINT64_MAX - 9) / FL_HTTP_INTERNAL_DECIMAL_BASE)

// Largest chunk size to which one more hexadecimal digit may be appended. This makes
// 0xFFFFFFFFFFFFFFEF the largest accepted chunk size.
#define FL_HTTP_INTERNAL_CHUNK_SIZE_DIGIT_LIMIT ((UINT64_MAX - 16) / FL_HTTP_INTERNAL_HEXADECIMAL_BASE)

// End offset of a message body or of a chunk whose end lies beyond the range of size_t. No buffer
// can ever reach it, so a request that waits for it stays incomplete.
#define FL_HTTP_INTERNAL_UNREACHABLE_OFFSET SIZE_MAX

// Kinds of the field whose value a continuation line of an obsolete line folding would continue.
// The kind of a section that has no field line yet is none, which is where a continuation line is
// not accepted.
#define FL_HTTP_INTERNAL_FIELD_KIND_NONE 0
#define FL_HTTP_INTERNAL_FIELD_KIND_OTHER 1
#define FL_HTTP_INTERNAL_FIELD_KIND_CONTENT_LENGTH 2
#define FL_HTTP_INTERNAL_FIELD_KIND_TRANSFER_ENCODING 3

// Positions of the Content-Length value parser: before the digits, inside them, and after them.
#define FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_LEADING 0
#define FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_DIGITS 1
#define FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_TRAILING 2

// Positions of the Transfer-Encoding value parser: where a coding may begin, which is the start of
// the value and every position after a comma, and after a coding, where only whitespace or a comma
// may follow.
#define FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_BEFORE_CODING 0
#define FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_AFTER_CODING 1

// Flag of the Transfer-Encoding value parser. The last coding of the value is chunked.
#define FL_HTTP_INTERNAL_FIELD_VALUE_FLAG_LAST_CODING_CHUNKED 0x1

// The beginning of every accepted protocol version, which is followed by one decimal digit, the minor
// version of HTTP/1.
static const char FL_HTTP_INTERNAL_VERSION_PREFIX[] = "HTTP/1.";

// States of the request parser. Each one is a position in the message that a call can stop at and
// a later call can continue from. The state of a continuation context that has been filled with
// zero bytes is the request line, which is where parsing a new request begins.
#define FL_HTTP_INTERNAL_PARSING_STATE_REQUEST_LINE 0
#define FL_HTTP_INTERNAL_PARSING_STATE_HEADER_SECTION 1
#define FL_HTTP_INTERNAL_PARSING_STATE_CONTENT_LENGTH_BODY 2
#define FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_SIZE_LINE 3
#define FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_DATA 4
#define FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_DATA_TERMINATOR 5
#define FL_HTTP_INTERNAL_PARSING_STATE_TRAILER_SECTION 6

// State that only FlHttpParseRequestHeader reaches: the header section is complete and has passed
// every rule of framing, and the parser stops there instead of continuing with the message body. A
// call made in this state reports the header section again, which is what lets a caller that was
// told its buffer is too small repeat the call with a larger buffer.
#define FL_HTTP_INTERNAL_PARSING_STATE_HEADER_COMPLETE 7

// Result of scanning one line of the message from the input buffer.
typedef enum FL_HTTP_INTERNAL_LINE_STATUS
{
	// The line and its terminator are present in the buffer.
	FL_HTTP_INTERNAL_LINE_STATUS_COMPLETE = 0,

	// The line is not terminated yet, but everything received of it so far is acceptable.
	FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE = 1,

	// The line can not be part of a valid request.
	FL_HTTP_INTERNAL_LINE_STATUS_INVALID = 2
} FL_HTTP_INTERNAL_LINE_STATUS;

// Characters that are token characters without being letters or digits, as defined by the tchar
// rule of RFC 9110. The terminating null character is not part of the set.
static const char FL_HTTP_INTERNAL_TOKEN_SPECIAL_CHARACTERS[] = "!#$%&'*+-.^_`|~";

// Field names the parser has to recognize to determine the length of the message body. They are
// written in lower case because field names are compared without regard to ASCII letter case.
static const char FL_HTTP_INTERNAL_CONTENT_LENGTH_NAME[] = "content-length";
static const char FL_HTTP_INTERNAL_TRANSFER_ENCODING_NAME[] = "transfer-encoding";

// The transfer coding that frames a message body, in lower case.
static const char FL_HTTP_INTERNAL_CHUNKED_CODING[] = "chunked";

// Positions of the chunk size line parser: inside the chunk size, between the size and the semicolon
// that begins the chunk extensions, inside the chunk extensions, inside a quoted string of the chunk
// extensions, and after the backslash that begins a quoted pair inside such a quoted string. The
// position of a line that has not begun yet is inside the chunk size, so a continuation context of
// FlHttpParseRequestChunk that has been filled with zero bytes begins a new chunk size line.
#define FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_SIZE 0
#define FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_AFTER_SIZE 1
#define FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_EXTENSIONS 2
#define FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_QUOTED_STRING 3
#define FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_QUOTED_PAIR 4

// Size of the line terminator that follows the data of a chunk, a carriage return and a line feed.
#define FL_HTTP_INTERNAL_CHUNK_DATA_TERMINATOR_SIZE 2

// Offset of the equals sign of a chunk extension that has none. No line can be long enough to hold a
// byte at this offset.
#define FL_HTTP_INTERNAL_NO_EQUALS_SIGN_OFFSET SIZE_MAX

// Returns the ASCII lower case form of a character, leaving every other byte value unchanged.
static uint8_t FlHttpInternalToLowerCaseAscii(_In_ uint8_t character)
{
	return (character >= 'A' && character <= 'Z') ? (uint8_t)(character + ('a' - 'A')) : character;
}

// Returns a non-zero value when the character is a token character, which is what field names and
// transfer codings are built from.
static int FlHttpInternalIsTokenCharacter(_In_ uint8_t character)
{
	if ((character >= '0' && character <= '9') || (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z'))
	{
		return 1;
	}
	return memchr(FL_HTTP_INTERNAL_TOKEN_SPECIAL_CHARACTERS, (int)character, sizeof(FL_HTTP_INTERNAL_TOKEN_SPECIAL_CHARACTERS) - 1) != NULL;
}

/*
	Returns a non-zero value when the character may be part of the method or of the request target.

	That is every byte other than a line feed and the whitespace that RFC 9112 lets a recipient
	split a request line on: a space, a horizontal tab, a vertical tab, a form feed and a carriage
	return. Keeping that whitespace out of the method and the target leaves the two single spaces
	between the parts of the request line as the only places where any recipient can split it, so
	no recipient reads a different method or version out of the line. The bytes of the method and
	the target are not examined in any other way, because they take no part in framing.
*/
static int FlHttpInternalIsRequestLineWordCharacter(_In_ uint8_t character)
{
	return character != FL_HTTP_INTERNAL_CHARACTER_SPACE &&
		character != FL_HTTP_INTERNAL_CHARACTER_HORIZONTAL_TAB &&
		character != FL_HTTP_INTERNAL_CHARACTER_VERTICAL_TAB &&
		character != FL_HTTP_INTERNAL_CHARACTER_FORM_FEED &&
		character != FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN &&
		character != FL_HTTP_INTERNAL_CHARACTER_LINE_FEED;
}

// Returns a non-zero value when the character is optional whitespace, which is a space or a
// horizontal tab.
static int FlHttpInternalIsOptionalWhitespace(_In_ uint8_t character)
{
	return character == FL_HTTP_INTERNAL_CHARACTER_SPACE || character == FL_HTTP_INTERNAL_CHARACTER_HORIZONTAL_TAB;
}

// Returns a non-zero value when the character is a decimal digit.
static int FlHttpInternalIsDecimalDigit(_In_ uint8_t character)
{
	return character >= '0' && character <= '9';
}

// Returns a non-zero value when the character is a hexadecimal digit of either letter case.
static int FlHttpInternalIsHexadecimalDigit(_In_ uint8_t character)
{
	return (character >= '0' && character <= '9') || (character >= 'A' && character <= 'F') || (character >= 'a' && character <= 'f');
}

// Returns the value of a hexadecimal digit. The character must be a hexadecimal digit.
static uint8_t FlHttpInternalHexadecimalDigitValue(_In_ uint8_t character)
{
	assert(FlHttpInternalIsHexadecimalDigit(character));
	if (character >= '0' && character <= '9')
	{
		return (uint8_t)(character - '0');
	}
	if (character >= 'A' && character <= 'F')
	{
		return (uint8_t)(character - ('A' - 0x0A));
	}
	return (uint8_t)(character - ('a' - 0x0A));
}

// Returns a non-zero value when a byte sequence equals a reference sequence that is written in
// lower case. The comparison folds ASCII letter case only, which is the case insensitivity that
// HTTP field names and transfer coding names are defined with.
static int FlHttpInternalIsEqualIgnoringAsciiCase(_In_ size_t textSize, _In_reads_bytes_(textSize) const uint8_t* text, _In_ size_t referenceSize, _In_reads_bytes_(referenceSize) const char* reference)
{
	if (textSize != referenceSize)
	{
		return 0;
	}
	for (size_t i = 0; i != textSize; ++i)
	{
		if (FlHttpInternalToLowerCaseAscii(text[i]) != (uint8_t)reference[i])
		{
			return 0;
		}
	}
	return 1;
}

/*
	Scans one line of the message from the input buffer.

	A line ends at a line feed. A single carriage return immediately before that line feed is part
	of the terminator. A carriage return anywhere else in the line is rejected, so no bare carriage
	return can ever reach the callers of this function.

	The line content is the part of the line before the terminator. Its size is written to lineSize
	and the offset of the first byte after the terminator is written to nextLineOffset. Both are
	written only when the line is complete.

	A line whose content is longer than maximumLineSize is rejected as soon as that is known, which
	is before its terminator has been received. A carriage return as the last byte of the buffer is
	not yet known to be part of a terminator, so it is reported as incomplete.
*/
static FL_HTTP_INTERNAL_LINE_STATUS FlHttpInternalScanLine(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t lineOffset, _In_ size_t maximumLineSize, _Out_ size_t* lineSize, _Out_ size_t* nextLineOffset)
{
	assert(lineOffset <= dataSize);
	assert(maximumLineSize <= FL_HTTP_MAX_HEADER_SECTION_SIZE);
	*lineSize = 0;
	*nextLineOffset = lineOffset;

	size_t availableSize = dataSize - lineOffset;
	if (availableSize == 0)
	{
		return FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE;
	}

	// A line of the maximum accepted content size followed by a carriage return and a line feed is
	// the longest byte sequence that can still be an acceptable line, so there is no reason to
	// search any further than that for the terminator.
	size_t searchSize = availableSize;
	if (searchSize > maximumLineSize + 2)
	{
		searchSize = maximumLineSize + 2;
	}

	const uint8_t* lineFeed = (const uint8_t*)memchr(data + lineOffset, FL_HTTP_INTERNAL_CHARACTER_LINE_FEED, searchSize);
	if (lineFeed == NULL)
	{
		// The content received so far is the whole remainder of the buffer, except that a trailing
		// carriage return may still turn out to be the first byte of the terminator.
		size_t receivedContentSize = availableSize;
		if (data[dataSize - 1] == FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN)
		{
			--receivedContentSize;
		}
		if (receivedContentSize > maximumLineSize)
		{
			return FL_HTTP_INTERNAL_LINE_STATUS_INVALID;
		}

		// A carriage return that is already followed by another byte can never become part of a
		// terminator, so the line is rejected without waiting for its line feed.
		if (receivedContentSize != 0 && memchr(data + lineOffset, FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN, receivedContentSize) != NULL)
		{
			return FL_HTTP_INTERNAL_LINE_STATUS_INVALID;
		}
		return FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE;
	}

	size_t lineFeedOffset = (size_t)(lineFeed - data);
	size_t contentEndOffset = lineFeedOffset;
	if (contentEndOffset != lineOffset && data[contentEndOffset - 1] == FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN)
	{
		--contentEndOffset;
	}

	size_t contentSize = contentEndOffset - lineOffset;
	if (contentSize > maximumLineSize)
	{
		return FL_HTTP_INTERNAL_LINE_STATUS_INVALID;
	}
	if (contentSize != 0 && memchr(data + lineOffset, FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN, contentSize) != NULL)
	{
		return FL_HTTP_INTERNAL_LINE_STATUS_INVALID;
	}

	*lineSize = contentSize;
	*nextLineOffset = lineFeedOffset + 1;
	return FL_HTTP_INTERNAL_LINE_STATUS_COMPLETE;
}

/*
	Returns a non-zero value when the protocol version of a request line is "HTTP/1." followed by a
	decimal digit, the minor version.

	The major version decides the message syntax, so a request of any other major version can not be
	framed by the rules of HTTP/1.1. Every minor version of HTTP/1 is accepted, because RFC 9110
	requires a recipient to process a higher minor version as the highest one it implements.
*/
static int FlHttpInternalIsProtocolVersion(_In_reads_bytes_(FL_HTTP_INTERNAL_VERSION_SIZE) const uint8_t* version)
{
	assert(sizeof(FL_HTTP_INTERNAL_VERSION_PREFIX) - 1 == FL_HTTP_INTERNAL_VERSION_MINOR_OFFSET);
	return memcmp(version, FL_HTTP_INTERNAL_VERSION_PREFIX, FL_HTTP_INTERNAL_VERSION_MINOR_OFFSET) == 0 && FlHttpInternalIsDecimalDigit(version[FL_HTTP_INTERNAL_VERSION_MINOR_OFFSET]);
}

/*
	Returns a non-zero value when a line is a valid request line, and reports the sizes of its method
	and its request target and whether its version is HTTP/1.0.

	The accepted form is a method, a single space, a request target, a single space and the protocol
	version. The method and the request target are each one or more characters accepted by
	FlHttpInternalIsRequestLineWordCharacter, and their content is not examined any further. The
	method takes no part in framing, so not even a CONNECT request is told apart from a request of
	any other method. The method begins at the first byte of the line and the request target one byte
	after the end of the method, so their sizes locate both of them in the line.

	A line of any other form has a length that is impossible to determine or ambiguous, because the
	version takes part in framing. An HTTP/1.0 request can not be framed by a transfer coding, and a
	line without a version is an HTTP/0.9 request, which has no header section at all. A line that is
	not split by exactly two single spaces can be read with a different method or version, or as an
	HTTP/0.9 request, by a recipient that splits it on other whitespace, as RFC 9112 lets a recipient
	do.
*/
static int FlHttpInternalIsRequestLine(_In_ size_t lineSize, _In_reads_bytes_(lineSize) const uint8_t* line, _Out_ size_t* parsedMethodSize, _Out_ size_t* parsedTargetSize, _Out_ int* isHttp10Request)
{
	*parsedMethodSize = 0;
	*parsedTargetSize = 0;
	*isHttp10Request = 0;

	size_t methodSize = 0;
	while (methodSize != lineSize && FlHttpInternalIsRequestLineWordCharacter(line[methodSize]))
	{
		++methodSize;
	}
	if (methodSize == 0 || methodSize == lineSize || line[methodSize] != FL_HTTP_INTERNAL_CHARACTER_SPACE)
	{
		return 0;
	}

	size_t targetOffset = methodSize + 1;
	size_t targetEndOffset = targetOffset;
	while (targetEndOffset != lineSize && FlHttpInternalIsRequestLineWordCharacter(line[targetEndOffset]))
	{
		++targetEndOffset;
	}
	if (targetEndOffset == targetOffset || targetEndOffset == lineSize || line[targetEndOffset] != FL_HTTP_INTERNAL_CHARACTER_SPACE)
	{
		return 0;
	}

	size_t versionOffset = targetEndOffset + 1;
	if (lineSize - versionOffset != FL_HTTP_INTERNAL_VERSION_SIZE || !FlHttpInternalIsProtocolVersion(line + versionOffset))
	{
		return 0;
	}

	*parsedMethodSize = methodSize;
	*parsedTargetSize = targetEndOffset - targetOffset;
	*isHttp10Request = line[versionOffset + FL_HTTP_INTERNAL_VERSION_MINOR_OFFSET] == FL_HTTP_INTERNAL_HTTP_10_MINOR_VERSION;
	return 1;
}

/*
	Returns a non-zero value when the part of a request line received so far can still become a
	valid request line, so that a line that never can is rejected before its terminator arrives.

	The part is checked against the form of FlHttpInternalIsRequestLine as far as it goes: method
	characters up to the first space, request target characters up to the second space, and then
	the beginning of an HTTP/1 version.
*/
static int FlHttpInternalIsRequestLinePrefix(_In_ size_t prefixSize, _In_reads_bytes_(prefixSize) const uint8_t* prefix)
{
	size_t offset = 0;
	while (offset != prefixSize && FlHttpInternalIsRequestLineWordCharacter(prefix[offset]))
	{
		++offset;
	}
	if (offset == prefixSize)
	{
		return 1;
	}
	if (offset == 0 || prefix[offset] != FL_HTTP_INTERNAL_CHARACTER_SPACE)
	{
		return 0;
	}

	size_t targetOffset = offset + 1;
	offset = targetOffset;
	while (offset != prefixSize && FlHttpInternalIsRequestLineWordCharacter(prefix[offset]))
	{
		++offset;
	}
	if (offset == prefixSize)
	{
		return 1;
	}
	if (offset == targetOffset || prefix[offset] != FL_HTTP_INTERNAL_CHARACTER_SPACE)
	{
		return 0;
	}

	size_t versionOffset = offset + 1;
	size_t versionSize = prefixSize - versionOffset;
	if (versionSize > FL_HTTP_INTERNAL_VERSION_SIZE)
	{
		return 0;
	}
	for (size_t i = 0; i != versionSize; ++i)
	{
		uint8_t character = prefix[versionOffset + i];
		if ((i < FL_HTTP_INTERNAL_VERSION_MINOR_OFFSET) ? (character != (uint8_t)FL_HTTP_INTERNAL_VERSION_PREFIX[i]) : !FlHttpInternalIsDecimalDigit(character))
		{
			return 0;
		}
	}
	return 1;
}

/*
	Returns a non-zero value when a line is a valid field line, and writes the size of its field name.

	The field name is the part before the colon and must not be empty or be followed by whitespace
	before the colon. The field value is everything after the colon, including the optional
	whitespace around it, and is interpreted by the caller. The line must not begin with whitespace,
	because such a line is a continuation line of an obsolete line folding, which the caller handles
	on its own.
*/
static int FlHttpInternalParseFieldLine(_In_ size_t lineSize, _In_reads_bytes_(lineSize) const uint8_t* line, _Out_ size_t* fieldNameSize)
{
	*fieldNameSize = 0;
	assert(lineSize != 0 && !FlHttpInternalIsOptionalWhitespace(line[0]));

	size_t nameSize = 0;
	while (nameSize != lineSize && FlHttpInternalIsTokenCharacter(line[nameSize]))
	{
		++nameSize;
	}
	if (nameSize == 0 || nameSize == lineSize || line[nameSize] != FL_HTTP_INTERNAL_CHARACTER_COLON)
	{
		return 0;
	}

	*fieldNameSize = nameSize;
	return 1;
}

// Appends one decimal digit to a Content-Length value. Returns zero when the value would exceed the
// largest accepted Content-Length value.
static int FlHttpInternalAppendDecimalDigit(_Inout_ uint64_t* value, _In_ uint8_t digit)
{
	assert(FlHttpInternalIsDecimalDigit(digit));
	if (*value > FL_HTTP_INTERNAL_CONTENT_LENGTH_DIGIT_LIMIT)
	{
		return 0;
	}
	*value = (*value * FL_HTTP_INTERNAL_DECIMAL_BASE) + (uint64_t)(digit - '0');
	return 1;
}

/*
	Continues parsing a Content-Length field value with one more piece of it, which is either the
	value of the field line itself or the rest of a continuation line after its fold.

	The accepted value is one or more decimal digits, which optional whitespace and folds may precede
	and follow. A fold is whitespace, so it ends the digits, and digits that follow it are rejected.
*/
static int FlHttpInternalContinueContentLength(_Inout_ FlHttpParsingContinuationContext* context, _In_ int isFolded, _In_ size_t textSize, _In_reads_bytes_(textSize) const uint8_t* text)
{
	uint32_t state = context->fieldValueState;
	uint64_t length = context->contentLength;

	if (isFolded && state == FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_DIGITS)
	{
		state = FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_TRAILING;
	}

	for (size_t i = 0; i != textSize; ++i)
	{
		uint8_t character = text[i];
		if (state == FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_LEADING)
		{
			if (FlHttpInternalIsOptionalWhitespace(character))
			{
				continue;
			}
			if (!FlHttpInternalIsDecimalDigit(character) || !FlHttpInternalAppendDecimalDigit(&length, character))
			{
				return 0;
			}
			state = FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_DIGITS;
		}
		else if (state == FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_DIGITS)
		{
			if (FlHttpInternalIsDecimalDigit(character))
			{
				if (!FlHttpInternalAppendDecimalDigit(&length, character))
				{
					return 0;
				}
			}
			else if (FlHttpInternalIsOptionalWhitespace(character))
			{
				state = FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_TRAILING;
			}
			else
			{
				return 0;
			}
		}
		else if (state == FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_TRAILING)
		{
			if (!FlHttpInternalIsOptionalWhitespace(character))
			{
				return 0;
			}
		}
		else
		{
			return 0;
		}
	}

	context->fieldValueState = state;
	context->contentLength = length;
	return 1;
}

/*
	Ends one transfer coding of a Transfer-Encoding field value. Returns zero when the coding follows
	the chunked coding.

	The Transfer-Encoding fields of a header section combine into one list, so a coding follows the
	chunked coding when it comes after chunked in its own field, which the flags tell, or when an
	earlier field has ended in chunked, which chunkedCodingCount tells. A coding after chunked leaves
	chunked before the final coding, and RFC 9112 states that the length of such a body can not be
	determined. A second chunked coding is rejected as well, because recipients do not agree on
	framing a body that claims to be chunked twice as chunked.

	The codings before the chunked coding are not examined, because chunked frames the body whatever
	they are. Whether the caller supports them is for the caller to decide.
*/
static int FlHttpInternalEndTransferCoding(_Inout_ uint32_t* flags, _In_ uint32_t chunkedCodingCount, _In_ size_t codingSize, _In_reads_bytes_(codingSize) const uint8_t* coding)
{
	if (*flags & FL_HTTP_INTERNAL_FIELD_VALUE_FLAG_LAST_CODING_CHUNKED)
	{
		return 0;
	}
	if (chunkedCodingCount != 0)
	{
		return 0;
	}
	if (FlHttpInternalIsEqualIgnoringAsciiCase(codingSize, coding, sizeof(FL_HTTP_INTERNAL_CHUNKED_CODING) - 1, FL_HTTP_INTERNAL_CHUNKED_CODING))
	{
		*flags |= FL_HTTP_INTERNAL_FIELD_VALUE_FLAG_LAST_CODING_CHUNKED;
	}
	return 1;
}

/*
	Continues parsing a Transfer-Encoding field value with one more piece of it, which is either the
	value of the field line itself or the rest of a continuation line after its fold.

	The accepted value is a comma separated list of codings, each a token. Optional whitespace may
	precede and follow every comma, and empty list elements are ignored, as RFC 9110 requires of a
	recipient. A fold is whitespace, so it is accepted anywhere whitespace is, and like whitespace it
	never separates two codings the way a comma does. A coding never continues from one piece to the
	next, because a piece that ends inside a coding is followed either by the end of the field or by
	a fold.
*/
static int FlHttpInternalContinueTransferEncoding(_Inout_ FlHttpParsingContinuationContext* context, _In_ size_t textSize, _In_reads_bytes_(textSize) const uint8_t* text)
{
	uint32_t state = context->fieldValueState;
	uint32_t flags = context->fieldValueFlags;

	size_t codingOffset = 0;
	int isInCoding = 0;
	for (size_t i = 0; i != textSize; ++i)
	{
		uint8_t character = text[i];

		// The character that ends a coding is the first character after it, so it is handled by the
		// position that follows the coding.
		if (isInCoding)
		{
			if (FlHttpInternalIsTokenCharacter(character))
			{
				continue;
			}
			if (!FlHttpInternalEndTransferCoding(&flags, context->chunkedCodingCount, i - codingOffset, text + codingOffset))
			{
				return 0;
			}
			isInCoding = 0;
			state = FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_AFTER_CODING;
		}

		if (character == FL_HTTP_INTERNAL_CHARACTER_COMMA && (state == FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_BEFORE_CODING || state == FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_AFTER_CODING))
		{
			state = FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_BEFORE_CODING;
		}
		else if (state == FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_BEFORE_CODING && FlHttpInternalIsTokenCharacter(character))
		{
			codingOffset = i;
			isInCoding = 1;
		}
		else if (!FlHttpInternalIsOptionalWhitespace(character))
		{
			return 0;
		}
	}

	if (isInCoding)
	{
		if (!FlHttpInternalEndTransferCoding(&flags, context->chunkedCodingCount, textSize - codingOffset, text + codingOffset))
		{
			return 0;
		}
		state = FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_AFTER_CODING;
	}

	context->fieldValueState = state;
	context->fieldValueFlags = flags;
	return 1;
}

// Begins parsing the value of a field line of the given kind. Returns zero for a second
// Content-Length field of the same section.
static int FlHttpInternalBeginFieldValue(_Inout_ FlHttpParsingContinuationContext* context, _In_ uint32_t fieldKind)
{
	if (fieldKind == FL_HTTP_INTERNAL_FIELD_KIND_CONTENT_LENGTH)
	{
		if (context->hasContentLength)
		{
			return 0;
		}
		context->contentLength = 0;
	}
	context->fieldValueKind = fieldKind;
	context->fieldValueState = 0;
	context->fieldValueFlags = 0;
	return 1;
}

/*
	Continues the value of the current field with one more piece of it.

	Only the values of the two fields that frame the message body are examined. The value of any other
	field takes no part in framing, so it is not validated. A line feed ends it and a bare carriage
	return is rejected before the value is reached, so every other byte may appear in it.

	A piece that follows a fold is only accepted when there is a field for it to continue. A fold as
	the first line of a section is ambiguous, because a recipient that ignores it, as RFC 9112 allows,
	reads the line differently from one that treats it as a field line of its own.
*/
static int FlHttpInternalContinueFieldValue(_Inout_ FlHttpParsingContinuationContext* context, _In_ int isFolded, _In_ size_t textSize, _In_reads_bytes_(textSize) const uint8_t* text)
{
	switch (context->fieldValueKind)
	{
		case FL_HTTP_INTERNAL_FIELD_KIND_OTHER:
			return 1;
		case FL_HTTP_INTERNAL_FIELD_KIND_CONTENT_LENGTH:
			return FlHttpInternalContinueContentLength(context, isFolded, textSize, text);
		case FL_HTTP_INTERNAL_FIELD_KIND_TRANSFER_ENCODING:
			return FlHttpInternalContinueTransferEncoding(context, textSize, text);
		default:
			return 0;
	}
}

// Finishes the value of the current field once it is known that no continuation line follows it,
// and records the framing it states. Returns zero when the value is incomplete.
static int FlHttpInternalFinishFieldValue(_Inout_ FlHttpParsingContinuationContext* context)
{
	switch (context->fieldValueKind)
	{
		case FL_HTTP_INTERNAL_FIELD_KIND_NONE:
		case FL_HTTP_INTERNAL_FIELD_KIND_OTHER:
			return 1;
		case FL_HTTP_INTERNAL_FIELD_KIND_CONTENT_LENGTH:
			if (context->fieldValueState != FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_DIGITS && context->fieldValueState != FL_HTTP_INTERNAL_CONTENT_LENGTH_STATE_TRAILING)
			{
				return 0;
			}
			context->hasContentLength = 1;
			return 1;
		case FL_HTTP_INTERNAL_FIELD_KIND_TRANSFER_ENCODING:
			// Empty list elements are ignored, so a value may end where a coding could begin, and a
			// value that holds no coding at all is still a Transfer-Encoding field.
			if (context->fieldValueState != FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_BEFORE_CODING && context->fieldValueState != FL_HTTP_INTERNAL_TRANSFER_ENCODING_STATE_AFTER_CODING)
			{
				return 0;
			}
			context->hasTransferEncoding = 1;
			if (context->fieldValueFlags & FL_HTTP_INTERNAL_FIELD_VALUE_FLAG_LAST_CODING_CHUNKED)
			{
				++context->chunkedCodingCount;
			}
			return 1;
		default:
			return 0;
	}
}

/*
	Scans one chunk size line from the input buffer.

	A chunk size line is terminated only by a carriage return immediately followed by a line feed. A
	line feed on its own does not end the line, so it stays part of the line, where
	FlHttpInternalParseChunkSizeLine rejects it, and a carriage return that is followed by anything
	else is rejected here.

	The size of the line content received so far is written to lineSize whether the line is complete
	or not, so that the caller can reject an unterminated line before its terminator arrives. The
	offset of the first byte after the terminator is written to nextLineOffset when the line is
	complete. A line whose content is longer than maximumLineSize is rejected as soon as that is
	known.
*/
static FL_HTTP_INTERNAL_LINE_STATUS FlHttpInternalScanChunkSizeLine(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t lineOffset, _In_ size_t maximumLineSize, _Out_ size_t* lineSize, _Out_ size_t* nextLineOffset)
{
	assert(lineOffset <= dataSize);
	*lineSize = 0;
	*nextLineOffset = lineOffset;

	size_t availableSize = dataSize - lineOffset;
	size_t searchSize = availableSize;
	if (searchSize > maximumLineSize + 1)
	{
		searchSize = maximumLineSize + 1;
	}

	const uint8_t* carriageReturn = (searchSize != 0) ? (const uint8_t*)memchr(data + lineOffset, FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN, searchSize) : NULL;
	if (carriageReturn == NULL)
	{
		if (availableSize > maximumLineSize)
		{
			return FL_HTTP_INTERNAL_LINE_STATUS_INVALID;
		}
		*lineSize = availableSize;
		return FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE;
	}

	size_t carriageReturnOffset = (size_t)(carriageReturn - data);
	*lineSize = carriageReturnOffset - lineOffset;
	if (carriageReturnOffset + 1 == dataSize)
	{
		return FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE;
	}
	if (data[carriageReturnOffset + 1] != FL_HTTP_INTERNAL_CHARACTER_LINE_FEED)
	{
		return FL_HTTP_INTERNAL_LINE_STATUS_INVALID;
	}

	*nextLineOffset = carriageReturnOffset + 2;
	return FL_HTTP_INTERNAL_LINE_STATUS_COMPLETE;
}

/*
	Continues validating a chunk size line with one more piece of its content, which is the part of
	the line before its line terminator, and returns zero as soon as the content can never become a
	valid chunk size line.

	The position of the parser is carried in state, digitCount and chunkSize, which describe a line
	that has not begun yet when all three are zero. The pieces of one line may be given in any number
	of calls, and every byte is examined exactly once, so a line costs the same to validate whatever
	number of pieces it arrives in.

	The line begins with one to FL_HTTP_MAX_CHUNK_SIZE_DIGITS hexadecimal digits. A line without
	them announces no size, so the length of the chunk is impossible to determine, and so is the
	length of a size that does not fit in 64 bits. The digits may be followed by optional whitespace,
	and then by nothing more or by a semicolon, which begins the chunk extensions. Anything else after
	the digits is ambiguous, because a size followed by more characters, as in 0x5, 0_5 or 5 7, is
	read as a different size by different recipients.

	The chunk extensions run to the end of the line and are not interpreted, so they may hold any
	byte other than a line feed. A bare line feed is ambiguous, because a recipient that ends the line
	there reads the rest of the line as chunk data. A quotation mark begins a quoted string, which the
	next quotation mark that is not part of a quoted pair ends, and a backslash inside a quoted string
	begins a quoted pair together with the byte after it.

	Whether the line may end where the content ends is decided by
	FlHttpInternalIsChunkSizeLineEndAccepted once the line terminator has been received.
*/
static int FlHttpInternalContinueChunkSizeLine(_Inout_ uint32_t* state, _Inout_ uint32_t* digitCount, _Inout_ uint64_t* chunkSize, _In_ size_t textSize, _In_reads_bytes_(textSize) const uint8_t* text)
{
	uint32_t position = *state;
	uint32_t count = *digitCount;
	uint64_t size = *chunkSize;

	for (size_t i = 0; i != textSize; ++i)
	{
		uint8_t character = text[i];
		if (character == FL_HTTP_INTERNAL_CHARACTER_LINE_FEED)
		{
			return 0;
		}

		if (position == FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_SIZE)
		{
			if (FlHttpInternalIsHexadecimalDigit(character))
			{
				if (count == FL_HTTP_MAX_CHUNK_SIZE_DIGITS || size > FL_HTTP_INTERNAL_CHUNK_SIZE_DIGIT_LIMIT)
				{
					return 0;
				}
				size = (size * FL_HTTP_INTERNAL_HEXADECIMAL_BASE) + FlHttpInternalHexadecimalDigitValue(character);
				++count;
				continue;
			}

			// The line begins with the size, so a line whose first byte is not a digit has no size.
			// The first byte after the digits is handled as the first byte after the size.
			if (count == 0)
			{
				return 0;
			}
			position = FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_AFTER_SIZE;
		}

		if (position == FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_AFTER_SIZE)
		{
			if (character == FL_HTTP_INTERNAL_CHARACTER_SEMICOLON)
			{
				position = FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_EXTENSIONS;
			}
			else if (!FlHttpInternalIsOptionalWhitespace(character))
			{
				return 0;
			}
		}
		else if (position == FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_EXTENSIONS)
		{
			if (character == FL_HTTP_INTERNAL_CHARACTER_QUOTATION_MARK)
			{
				position = FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_QUOTED_STRING;
			}
		}
		else if (position == FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_QUOTED_STRING)
		{
			if (character == FL_HTTP_INTERNAL_CHARACTER_QUOTATION_MARK)
			{
				position = FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_EXTENSIONS;
			}
			else if (character == FL_HTTP_INTERNAL_CHARACTER_BACKSLASH)
			{
				position = FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_QUOTED_PAIR;
			}
		}
		else if (position == FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_QUOTED_PAIR)
		{
			position = FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_QUOTED_STRING;
		}
		else
		{
			// The position may come from a continuation context of the caller, which is validated
			// before it is used, but an unknown position is rejected here as well rather than trusted.
			return 0;
		}
	}

	*state = position;
	*digitCount = count;
	*chunkSize = size;
	return 1;
}

// Returns a non-zero value when a chunk size line whose content left the parser of
// FlHttpInternalContinueChunkSizeLine at the given position may end there. A complete line holds at
// least one digit of the size, and it may end after the size or inside the chunk extensions, but not
// inside a quoted string, because a recipient that honours quoted strings does not end the line there,
// which makes such a line ambiguous.
static int FlHttpInternalIsChunkSizeLineEndAccepted(_In_ uint32_t state, _In_ uint32_t digitCount)
{
	return (state == FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_SIZE && digitCount != 0) ||
		state == FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_AFTER_SIZE ||
		state == FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_EXTENSIONS;
}

/*
	Returns a non-zero value when a chunk size line, or the part of it received so far, is valid,
	and writes the size of the chunk it announces to chunkSize.

	The line is validated by the rules of FlHttpInternalContinueChunkSizeLine, all of it at once, and a
	complete line must also end where FlHttpInternalIsChunkSizeLineEndAccepted accepts the end. An
	unterminated line is validated as far as it has been received, so that a line that can never become
	valid is rejected without waiting for the rest of it.
*/
static int FlHttpInternalParseChunkSizeLine(_In_ size_t lineSize, _In_reads_bytes_(lineSize) const uint8_t* line, _In_ int isLineComplete, _Out_ uint64_t* chunkSize)
{
	*chunkSize = 0;

	uint32_t state = FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_SIZE;
	uint32_t digitCount = 0;
	uint64_t size = 0;
	if (!FlHttpInternalContinueChunkSizeLine(&state, &digitCount, &size, lineSize, line))
	{
		return 0;
	}
	if (isLineComplete && !FlHttpInternalIsChunkSizeLineEndAccepted(state, digitCount))
	{
		return 0;
	}

	*chunkSize = size;
	return 1;
}

/*
	Checks the line terminator that follows the data of a chunk, which begins at terminatorOffset of
	the input buffer.

	RFC 9112 requires the data of a chunk to be followed by exactly a carriage return and a line feed.
	Anything else there means that the announced chunk size did not match the data that was sent, which
	is ambiguous, because a recipient that looks for the next line terminator instead reads a different
	chunk length. The terminator is complete when both of its bytes have been received.
*/
static FL_HTTP_INTERNAL_LINE_STATUS FlHttpInternalScanChunkDataTerminator(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _In_ size_t terminatorOffset)
{
	assert(terminatorOffset <= dataSize);
	size_t availableSize = dataSize - terminatorOffset;
	if (availableSize != 0 && data[terminatorOffset] != FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN)
	{
		return FL_HTTP_INTERNAL_LINE_STATUS_INVALID;
	}
	if (availableSize > 1 && data[terminatorOffset + 1] != FL_HTTP_INTERNAL_CHARACTER_LINE_FEED)
	{
		return FL_HTTP_INTERNAL_LINE_STATUS_INVALID;
	}
	return (availableSize < FL_HTTP_INTERNAL_CHUNK_DATA_TERMINATOR_SIZE) ? FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE : FL_HTTP_INTERNAL_LINE_STATUS_COMPLETE;
}

/*
	Continues parsing a request from the state stored in the continuation context.

	Every state of the parser corresponds to one position in the message: the request line, a field
	line of the header section, the body announced by a Content-Length field, a chunk size line,
	chunk data, the empty line that ends chunk data, or a field line of the trailer section. The
	loop runs one state at a time, and every state either finishes the request, rejects it, or stops
	with the context describing where the next call has to continue from.

	When stopAtMessageBody is non-zero, parsing stops at the end of the header section once the header
	section has passed every rule of framing, and the request is reported as complete with the size of
	the request line and the header section. The context is left in the state that marks the header
	section as complete, which only such a call continues from. This is how FlHttpParseRequestHeader
	applies exactly the rules of FlHttpParseRequestLength up to the end of the header section.

	The return value and parsedDataSize have the same meaning as in FlHttpParseRequestLength, except
	that a call that stops at the message body reports the size of the header section on success.
*/
static HRESULT FlHttpInternalContinueParsing(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _Out_ size_t* parsedDataSize, _Inout_ FlHttpParsingContinuationContext* context, _In_ int stopAtMessageBody)
{
	*parsedDataSize = 0;

	for (;;)
	{
		size_t lineSize = 0;
		size_t nextLineOffset = 0;
		FL_HTTP_INTERNAL_LINE_STATUS lineStatus = FL_HTTP_INTERNAL_LINE_STATUS_INVALID;

		switch (context->parsingState)
		{
			case FL_HTTP_INTERNAL_PARSING_STATE_REQUEST_LINE:
			{
				// Everything received so far, if anything at all, has been empty lines, so the request
				// line is still to come. An empty buffer is the beginning of a request that has not
				// arrived yet, which is what a caller has right after the previous request of a
				// connection, and RFC 9112 asks a server to ignore empty lines before the request line,
				// so a buffer of nothing but empty lines waits for the request line as well.
				// Changed in version 0.11.0: an empty buffer used to be reported as invalid data.
				if (context->parsedSize == dataSize)
				{
					*parsedDataSize = context->parsedSize;
					return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
				}

				// A bare carriage return is ambiguous, and a request line longer than its limit has a
				// length this function can not determine.
				lineStatus = FlHttpInternalScanLine(dataSize, data, context->parsedSize, FL_HTTP_MAX_REQUEST_LINE_SIZE, &lineSize, &nextLineOffset);
				if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INVALID)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}
				if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE)
				{
					// The empty lines before the request line count towards the header section, so the
					// received data can outgrow the section while the request line is still within its
					// own limit. Waiting for the rest of the line would let the peer grow the receive
					// buffer of the caller past the limit of the section, so a request that exceeds the
					// limit has a length this function can not determine.
					if (dataSize - context->sectionOffset > FL_HTTP_MAX_HEADER_SECTION_SIZE)
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}

					// The part of the line received so far is validated as well, so that a line that can
					// never become a request line, and whose length is therefore impossible to determine
					// or ambiguous, is rejected at once. A carriage return as the last byte may still
					// become part of the terminator, so it is not part of the line yet.
					size_t receivedLineSize = dataSize - context->parsedSize;
					if (data[dataSize - 1] == FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN)
					{
						--receivedLineSize;
					}
					if (!FlHttpInternalIsRequestLinePrefix(receivedLineSize, data + context->parsedSize))
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}

					*parsedDataSize = context->parsedSize;
					return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
				}

				// The empty lines before the request line count towards the header section, so a peer
				// can not send them forever. A request that exceeds the limit has a length this function
				// can not determine.
				if (nextLineOffset - context->sectionOffset > FL_HTTP_MAX_HEADER_SECTION_SIZE)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}

				// An empty line before the request line is skipped.
				if (lineSize == 0)
				{
					context->parsedSize = nextLineOffset;
					break;
				}

				// A line that is not an HTTP/1 request line has a length that is impossible to determine
				// or ambiguous, as FlHttpInternalIsRequestLine describes.
				size_t methodSize = 0;
				size_t targetSize = 0;
				int isHttp10Request = 0;
				if (!FlHttpInternalIsRequestLine(lineSize, data + context->parsedSize, &methodSize, &targetSize, &isHttp10Request))
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}

				context->isHttp10Request = (uint32_t)isHttp10Request;
				context->fieldValueKind = FL_HTTP_INTERNAL_FIELD_KIND_NONE;
				context->parsedSize = nextLineOffset;
				context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_HEADER_SECTION;
				break;
			}

			case FL_HTTP_INTERNAL_PARSING_STATE_HEADER_SECTION:
			case FL_HTTP_INTERNAL_PARSING_STATE_TRAILER_SECTION:
			{
				int isHeaderSection = (context->parsingState == FL_HTTP_INTERNAL_PARSING_STATE_HEADER_SECTION);

				// A bare carriage return is ambiguous, and a field line longer than its limit has a
				// length this function can not determine.
				lineStatus = FlHttpInternalScanLine(dataSize, data, context->parsedSize, FL_HTTP_MAX_FIELD_LINE_SIZE, &lineSize, &nextLineOffset);
				if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INVALID)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}
				if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE)
				{
					// The section is already larger than it is ever allowed to be, so waiting for
					// the rest of it would only let the peer grow the receive buffer of the caller
					// without bound. A section that exceeds the limit has a length this function can
					// not determine.
					if (dataSize - context->sectionOffset > FL_HTTP_MAX_HEADER_SECTION_SIZE)
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}
					*parsedDataSize = context->parsedSize;
					return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
				}

				// A section that exceeds the limit has a length this function can not determine.
				if (nextLineOffset - context->sectionOffset > FL_HTTP_MAX_HEADER_SECTION_SIZE)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}

				const uint8_t* line = data + context->parsedSize;
				if (lineSize == 0)
				{
					// The empty line ends the section, and with it the value of its last field. A
					// Content-Length value that holds no digits states no length, so the length of the
					// request is impossible to determine.
					if (!FlHttpInternalFinishFieldValue(context))
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}
					context->fieldValueKind = FL_HTTP_INTERNAL_FIELD_KIND_NONE;

					// A trailer section ends the request, and a header section is followed by the
					// message body it describes.
					if (!isHeaderSection)
					{
						*parsedDataSize = nextLineOffset;
						return HRESULT_FROM_WIN32(ERROR_SUCCESS);
					}

					// A request that states its body length twice, in two different ways, is ambiguous.
					// It is the classic request smuggling construct. A Transfer-Encoding field whose
					// final coding is not chunked leaves the length impossible to determine, as RFC 9112
					// states. A second chunked coding has already been rejected, so the chunked coding
					// occurs exactly once whenever it is the final coding.
					if (context->hasTransferEncoding && (context->hasContentLength || context->chunkedCodingCount != 1))
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}

					// HTTP/1.0 has no transfer codings, so RFC 9112 treats the framing of an HTTP/1.0
					// request with a Transfer-Encoding field as faulty, which makes its length ambiguous:
					// an intermediary that drops the field reads the chunks as the next request.
					if (context->isHttp10Request && context->hasTransferEncoding)
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}

					context->parsedSize = nextLineOffset;

					// A CONNECT request is framed like a request of any other method. RFC 9110 gives a
					// CONNECT request no content, so one with a Transfer-Encoding field or a Content-Length
					// field other than zero is invalid, but its framing fields state its length as clearly
					// as they do for any other method, so the request is not rejected here. Rejecting it is
					// left to the caller, as FlHttp.h documents.
					// Changed in version 0.9.0: such a CONNECT request used to be rejected here as
					// ambiguous, and a CONNECT request without a framing field ended with its header
					// section, which it still does by the same rule as any other request.

					// Every rule of framing that the header section decides has been applied, so a call
					// that parses only the header section is finished here.
					if (stopAtMessageBody)
					{
						context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_HEADER_COMPLETE;
						*parsedDataSize = nextLineOffset;
						return HRESULT_FROM_WIN32(ERROR_SUCCESS);
					}

					if (context->hasTransferEncoding)
					{
						context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_SIZE_LINE;
						break;
					}

					if (context->hasContentLength)
					{
						// A body whose end lies beyond the range of size_t can never be received, so
						// the request stays incomplete instead of the end offset wrapping around.
						if (context->contentLength > (uint64_t)(SIZE_MAX - nextLineOffset))
						{
							context->pendingEndOffset = FL_HTTP_INTERNAL_UNREACHABLE_OFFSET;
						}
						else
						{
							context->pendingEndOffset = nextLineOffset + (size_t)context->contentLength;
						}
						context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_CONTENT_LENGTH_BODY;
						break;
					}

					*parsedDataSize = nextLineOffset;
					return HRESULT_FROM_WIN32(ERROR_SUCCESS);
				}

				// A section with more field lines than the limit has a length this function can not
				// determine.
				if (context->fieldLineCount == FL_HTTP_MAX_FIELD_LINE_COUNT)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}
				++context->fieldLineCount;

				if (FlHttpInternalIsOptionalWhitespace(line[0]))
				{
					// A line that begins with whitespace is an obsolete line folding. Its first
					// whitespace character is the fold, and the rest of the line continues the value
					// of the field line before it. A fold with no field line to continue is ambiguous,
					// and so is a folded framing field value that does not follow its grammar, as
					// FlHttpInternalContinueFieldValue describes.
					if (!FlHttpInternalContinueFieldValue(context, 1, lineSize - 1, line + 1))
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}
				}
				else
				{
					// A Content-Length value of the field line before this one that holds no digits
					// states no length. A field line whose name is not a token, or that has whitespace
					// before its colon or no colon at all, is ambiguous, because a recipient that is
					// lenient about it reads a different field name, which may be a framing field.
					size_t fieldNameSize = 0;
					if (!FlHttpInternalFinishFieldValue(context) || !FlHttpInternalParseFieldLine(lineSize, line, &fieldNameSize))
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}

					uint32_t fieldKind = FL_HTTP_INTERNAL_FIELD_KIND_OTHER;
					size_t transferEncodingNameSize = sizeof(FL_HTTP_INTERNAL_TRANSFER_ENCODING_NAME) - 1;
					int isContentLengthField = FlHttpInternalIsEqualIgnoringAsciiCase(fieldNameSize, line, sizeof(FL_HTTP_INTERNAL_CONTENT_LENGTH_NAME) - 1, FL_HTTP_INTERNAL_CONTENT_LENGTH_NAME);
					int isTransferEncodingField = fieldNameSize >= transferEncodingNameSize && FlHttpInternalIsEqualIgnoringAsciiCase(transferEncodingNameSize, line, transferEncodingNameSize, FL_HTTP_INTERNAL_TRANSFER_ENCODING_NAME);

					// Only the header section carries the framing of the message body. A Content-Length
					// or a Transfer-Encoding field in the trailer section states the length of the
					// request a second time, which makes it ambiguous: RFC 9110 forbids sending such a
					// field in a trailer, and a recipient that merges trailer fields into the header
					// section frames the request again with it. A longer name that begins with
					// Transfer-Encoding is rejected there as well.
					if (!isHeaderSection && (isContentLengthField || isTransferEncodingField))
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}

					if (isContentLengthField)
					{
						fieldKind = FL_HTTP_INTERNAL_FIELD_KIND_CONTENT_LENGTH;
					}
					else if (isTransferEncodingField)
					{
						// A longer name that begins with Transfer-Encoding is an obfuscated
						// Transfer-Encoding field. It is ambiguous, because one parser of a request
						// chain may recognize it and another may not.
						if (fieldNameSize != transferEncodingNameSize)
						{
							return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
						}
						fieldKind = FL_HTTP_INTERNAL_FIELD_KIND_TRANSFER_ENCODING;
					}

					// A repeated Content-Length field is ambiguous even when the values are equal,
					// because RFC 9112 treats the combined value as an invalid Content-Length, which
					// recipients either reject or repair. A Content-Length or a Transfer-Encoding value
					// that does not follow its grammar leaves the length impossible to determine or
					// ambiguous. The value of any other field is not examined.
					if (!FlHttpInternalBeginFieldValue(context, fieldKind) || !FlHttpInternalContinueFieldValue(context, 0, lineSize - fieldNameSize - 1, line + fieldNameSize + 1))
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}
				}

				context->parsedSize = nextLineOffset;
				break;
			}

			case FL_HTTP_INTERNAL_PARSING_STATE_CONTENT_LENGTH_BODY:
			{
				// The bytes of the message body are opaque, so every byte of it that has been
				// received is parsed as soon as it arrives.
				if (context->pendingEndOffset == FL_HTTP_INTERNAL_UNREACHABLE_OFFSET || context->pendingEndOffset > dataSize)
				{
					context->parsedSize = dataSize;
					*parsedDataSize = dataSize;
					return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
				}

				*parsedDataSize = context->pendingEndOffset;
				return HRESULT_FROM_WIN32(ERROR_SUCCESS);
			}

			case FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_SIZE_LINE:
			{
				// A carriage return that is not followed by a line feed is ambiguous, and a chunk size
				// line longer than its limit has a length this function can not determine.
				lineStatus = FlHttpInternalScanChunkSizeLine(dataSize, data, context->parsedSize, FL_HTTP_MAX_FIELD_LINE_SIZE, &lineSize, &nextLineOffset);
				if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INVALID)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}

				// The part of the line received so far is validated even when the line is not
				// complete yet, so that a line that can never become valid is rejected at once.
				// FlHttpInternalParseChunkSizeLine describes which chunk size lines leave the length of
				// the chunk impossible to determine or ambiguous.
				uint64_t chunkSize = 0;
				if (!FlHttpInternalParseChunkSizeLine(lineSize, data + context->parsedSize, lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_COMPLETE, &chunkSize))
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}
				if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE)
				{
					*parsedDataSize = context->parsedSize;
					return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
				}

				if (chunkSize == 0)
				{
					// The last chunk is followed by the trailer section, which is counted and
					// limited on its own.
					context->parsedSize = nextLineOffset;
					context->sectionOffset = nextLineOffset;
					context->fieldLineCount = 0;
					context->fieldValueKind = FL_HTTP_INTERNAL_FIELD_KIND_NONE;
					context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_TRAILER_SECTION;
					break;
				}

				// A chunk whose end lies beyond the range of size_t can never be received, so the
				// request stays incomplete instead of the end offset wrapping around.
				context->parsedSize = nextLineOffset;
				if (chunkSize > (uint64_t)(SIZE_MAX - nextLineOffset))
				{
					context->pendingEndOffset = FL_HTTP_INTERNAL_UNREACHABLE_OFFSET;
				}
				else
				{
					context->pendingEndOffset = nextLineOffset + (size_t)chunkSize;
				}
				context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_DATA;
				break;
			}

			case FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_DATA:
			{
				if (context->pendingEndOffset == FL_HTTP_INTERNAL_UNREACHABLE_OFFSET || context->pendingEndOffset > dataSize)
				{
					context->parsedSize = dataSize;
					*parsedDataSize = dataSize;
					return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
				}

				context->parsedSize = context->pendingEndOffset;
				context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_DATA_TERMINATOR;
				break;
			}

			case FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_DATA_TERMINATOR:
			{
				// The chunk data is followed by exactly a carriage return and a line feed, so anything
				// else here means that the announced chunk size did not match the data that was sent.
				// Such a chunk is ambiguous, because a recipient that looks for the next line terminator
				// instead reads a different chunk length.
				lineStatus = FlHttpInternalScanChunkDataTerminator(dataSize, data, context->parsedSize);
				if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INVALID)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}
				if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE)
				{
					*parsedDataSize = context->parsedSize;
					return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
				}

				context->parsedSize += FL_HTTP_INTERNAL_CHUNK_DATA_TERMINATOR_SIZE;
				context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_SIZE_LINE;
				break;
			}

			case FL_HTTP_INTERNAL_PARSING_STATE_HEADER_COMPLETE:
			{
				// Only a call that stops at the message body leaves a context in this state, and the
				// next such call reports the same header section again. A context in this state given
				// to a call that frames the whole request was not produced by such a call, which is a
				// case of the calling contract, not the rejection of a request.
				if (!stopAtMessageBody)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}
				*parsedDataSize = context->parsedSize;
				return HRESULT_FROM_WIN32(ERROR_SUCCESS);
			}

			default:
			{
				// The context does not describe any state this parser can be in, so it was not
				// produced by this parser. That is a case of the calling contract, not the rejection of
				// a request.
				return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
			}
		}
	}
}

/*
	Returns a non-zero value when a continuation context satisfies the invariants that every context
	this parser produces satisfies, for a buffer of the given size.

	The continuation context is memory of the caller, so it is validated like any other input before
	it is used to index into the buffer. Together these invariants keep the parser inside the buffer
	even when the context is stale, was never initialized, or belongs to a different buffer. A context
	that breaks them is a case of the calling contract, not the rejection of a request.
*/
static int FlHttpInternalIsContextConsistent(_In_ size_t requestDataSize, _In_ const FlHttpParsingContinuationContext* context)
{
	if (context->parsedSize > requestDataSize ||
		context->sectionOffset > context->parsedSize ||
		context->fieldLineCount > FL_HTTP_MAX_FIELD_LINE_COUNT)
	{
		return 0;
	}

	// The end of the pending region is only part of the state while the parser is waiting for the
	// bytes of a message body or of one chunk of it. In every other state it is a leftover of an
	// already finished region and says nothing about the position of the parser.
	if ((context->parsingState == FL_HTTP_INTERNAL_PARSING_STATE_CONTENT_LENGTH_BODY ||
		context->parsingState == FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_DATA) &&
		context->pendingEndOffset < context->parsedSize)
	{
		return 0;
	}
	return 1;
}

HRESULT FlHttpParseRequestLength(_In_ size_t requestDataSize, _In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData, _Out_ size_t* parsedDataSize, _Inout_ FlHttpParsingContinuationContext* parsingContinuationContext)
{
	assert(parsedDataSize != NULL);
	if (parsedDataSize == NULL)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	*parsedDataSize = 0;

	assert(requestData != NULL || requestDataSize == 0);
	if (requestData == NULL && requestDataSize != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	assert(parsingContinuationContext != NULL);
	if (parsingContinuationContext == NULL)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The continuation context is memory of the caller, so a context that breaks the invariants of
	// every context this parser produces is a case of the calling contract.
	if (!FlHttpInternalIsContextConsistent(requestDataSize, parsingContinuationContext))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	return FlHttpInternalContinueParsing(requestDataSize, (const uint8_t*)requestData, parsedDataSize, parsingContinuationContext, 0);
}

// Alignment of the structures of a parsed request. The structures hold only size_t values and
// pointers, whose alignment never exceeds their size, and the two have the same size on every
// supported target.
#define FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT sizeof(size_t)

// Fails to compile when the condition is false, by declaring an array type of negative size.
#define FL_HTTP_INTERNAL_STATIC_ASSERT(condition, name) typedef char name[(condition) ? 1 : -1]

// The layout of a parsed request places the header table directly after the FlHttpParsedRequest
// structure, the pointer tables after the header table and the value records after the pointer
// tables, so each of them is aligned when the one before it ends on a multiple of the alignment. The
// size of a value record header is part of FL_HTTP_MAX_PARSED_REQUEST_SIZE through the size of the
// structure, which must therefore not be smaller than the offset of the value.
FL_HTTP_INTERNAL_STATIC_ASSERT(sizeof(void*) == sizeof(size_t), FlHttpInternalPointerSizeCheck);
FL_HTTP_INTERNAL_STATIC_ASSERT((offsetof(FlHttpParsedRequest, headerTable) % FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT) == 0, FlHttpInternalHeaderTableOffsetCheck);
FL_HTTP_INTERNAL_STATIC_ASSERT((sizeof(FlHttpParsedRequestHeader) % FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT) == 0, FlHttpInternalHeaderSizeCheck);
FL_HTTP_INTERNAL_STATIC_ASSERT(offsetof(FlHttpParsedRequestHeaderValue, value) <= sizeof(FlHttpParsedRequestHeaderValue), FlHttpInternalValueRecordHeaderSizeCheck);

// A distinct field name of a header section, found by FlHttpInternalWalkHeaderSection. The name is
// located by its offset in the request data, so the table of names refers to the data instead of
// copying it. firstValueIndex is the index of the pointer to the first value of the name among all
// the value pointers of the parsed request.
typedef struct
{
	size_t nameOffset;
	size_t nameSize;
	size_t valueCount;
	size_t firstValueIndex;
} FlHttpInternalFieldName;

// The parts of a parsed request or of a parsed trailer section that decide its layout, measured by the
// first walk of the section and used to write it. headerTableOffset is the offset of the table of
// field names in the output, which follows the FlHttpParsedRequestHeader structure of a parsed request
// and begins the output of a parsed trailer section. It is set before the measuring walk. The method
// and the request target of a request are located by their offsets in the request data.
typedef struct
{
	size_t headerTableOffset;
	size_t methodOffset;
	size_t methodSize;
	size_t targetOffset;
	size_t targetSize;
	size_t nameCount;
	size_t valueCount;
	size_t valueRecordsSize;
	size_t stringsSize;
} FlHttpInternalParsedRequestLayout;

// Returns the offset of the pointer tables of a parsed request, which follow its header table.
static size_t FlHttpInternalGetPointerTableOffset(_In_ const FlHttpInternalParsedRequestLayout* layout)
{
	return layout->headerTableOffset + (layout->nameCount * sizeof(FlHttpParsedRequestHeader));
}

// Returns the offset of the value records of a parsed request, which follow its pointer tables.
static size_t FlHttpInternalGetValueRecordsOffset(_In_ const FlHttpInternalParsedRequestLayout* layout)
{
	return FlHttpInternalGetPointerTableOffset(layout) + (layout->valueCount * sizeof(FlHttpParsedRequestHeaderValue*));
}

// Returns the offset of the strings of a parsed request, which follow its value records.
static size_t FlHttpInternalGetStringsOffset(_In_ const FlHttpInternalParsedRequestLayout* layout)
{
	return FlHttpInternalGetValueRecordsOffset(layout) + layout->valueRecordsSize;
}

// Returns the size of a parsed request, which ends with its strings.
static size_t FlHttpInternalGetParsedRequestSize(_In_ const FlHttpInternalParsedRequestLayout* layout)
{
	return FlHttpInternalGetStringsOffset(layout) + layout->stringsSize;
}

// Returns the size of the record of a field value of the given length: the record header, the value,
// its terminating null character, and the padding that aligns the record that follows it.
static size_t FlHttpInternalGetValueRecordSize(_In_ size_t valueLength)
{
	size_t recordSize = offsetof(FlHttpParsedRequestHeaderValue, value) + valueLength + 1;
	return ((recordSize + (FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT - 1)) / FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT) * FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT;
}

// Returns a non-zero value when two field names are equal without regard to ASCII letter case, which
// is how field names are compared.
static int FlHttpInternalIsFieldNameEqual(_In_ size_t firstNameSize, _In_reads_bytes_(firstNameSize) const uint8_t* firstName, _In_ size_t secondNameSize, _In_reads_bytes_(secondNameSize) const uint8_t* secondName)
{
	if (firstNameSize != secondNameSize)
	{
		return 0;
	}
	for (size_t i = 0; i != firstNameSize; ++i)
	{
		if (FlHttpInternalToLowerCaseAscii(firstName[i]) != FlHttpInternalToLowerCaseAscii(secondName[i]))
		{
			return 0;
		}
	}
	return 1;
}

// Returns the index of a field name in a table of distinct field names whose names lie in the request
// data, or nameCount when the table does not hold the name. The table holds at most
// FL_HTTP_MAX_HEADER_COUNT names, so finding the name of one field line costs at most that many
// comparisons of names.
static size_t FlHttpInternalFindFieldName(_In_ size_t nameCount, _In_reads_(nameCount) const FlHttpInternalFieldName* names, _In_ const uint8_t* data, _In_ size_t nameSize, _In_reads_bytes_(nameSize) const uint8_t* name)
{
	for (size_t i = 0; i != nameCount; ++i)
	{
		if (FlHttpInternalIsFieldNameEqual(names[i].nameSize, data + names[i].nameOffset, nameSize, name))
		{
			return i;
		}
	}
	return nameCount;
}

/*
	Appends one segment of a field value to a parsed field value, and returns the new length of the
	parsed value.

	A segment is the part of a field line after its colon, or the part of a continuation line after its
	fold. The whitespace at both ends of every segment is removed, which removes the whitespace that
	precedes and follows the value as RFC 9110 requires, and the whitespace around every fold. A segment
	that holds nothing else adds nothing. Any other segment is joined to a parsed value that already
	holds something with a single space, which is what RFC 9112 asks an obsolete line folding to be
	replaced with.

	destination is NULL when the value is only measured. Otherwise it is the beginning of the parsed
	value, which has room for the value and the segment.
*/
static size_t FlHttpInternalAppendValueSegment(_In_ size_t valueLength, _In_ size_t segmentSize, _In_reads_bytes_(segmentSize) const uint8_t* segment, _Out_writes_bytes_opt_(valueLength + 1 + segmentSize) char* destination)
{
	size_t segmentBegin = 0;
	size_t segmentEnd = segmentSize;
	while (segmentBegin != segmentEnd && FlHttpInternalIsOptionalWhitespace(segment[segmentBegin]))
	{
		++segmentBegin;
	}
	while (segmentEnd != segmentBegin && FlHttpInternalIsOptionalWhitespace(segment[segmentEnd - 1]))
	{
		--segmentEnd;
	}
	if (segmentBegin == segmentEnd)
	{
		return valueLength;
	}

	if (valueLength != 0)
	{
		if (destination != NULL)
		{
			destination[valueLength] = (char)FL_HTTP_INTERNAL_CHARACTER_SPACE;
		}
		++valueLength;
	}

	size_t trimmedSize = segmentEnd - segmentBegin;
	if (destination != NULL)
	{
		memcpy(destination + valueLength, segment + segmentBegin, trimmedSize);
	}
	return valueLength + trimmedSize;
}

// Copies a string to the strings of a parsed request, followed by a terminating null character, and
// returns the address of the copy. stringsOffset is the offset of the copy and is advanced past it.
static char* FlHttpInternalCopyString(_Inout_ size_t* stringsOffset, _Inout_ char* strings, _In_ size_t size, _In_reads_bytes_(size) const uint8_t* source)
{
	char* copy = strings + *stringsOffset;
	memcpy(copy, source, size);
	copy[size] = 0;
	*stringsOffset += size + 1;
	return copy;
}

/*
	Walks the field lines of a header section or of a trailer section, beginning with the line at
	firstLineOffset and ending with the empty line that ends the section at sectionSize, and measures
	or writes the table of field names and the field values of the parsed section.

	The output begins with the FlHttpParsedRequest structure of a parsed request, or with the table of
	field names of a parsed trailer section, and the table of field names lies at
	layout->headerTableOffset of it. When output is NULL the walk measures. It fills the table of
	distinct field names, which has room for FL_HTTP_MAX_HEADER_COUNT names, and the counts and sizes of
	the layout, whose headerTableOffset and stringsSize must already be set and whose counts must be
	zero. Otherwise the walk writes the field values and the pointers to them into the output, whose
	table of field names FlHttpInternalWriteHeaderTableFrame has already written from the names and the
	layout that the measuring walk of the same data produced. Both walks are this same code over the
	same bytes, so the writing walk writes exactly what the measuring walk measured.

	The framing of the data has already been validated, but the walk validates the structure of every
	line it uses on its own, so that it stays inside the data and inside the output even when the
	continuation context or the data has been changed between calls by the caller. It also applies the
	limits on the size of the section and on the number of field lines, which is what keeps every
	parsed request within FL_HTTP_MAX_PARSED_REQUEST_SIZE and every parsed trailer section within
	FL_HTTP_MAX_PARSED_TRAILER_SIZE. The size of a section is measured from the first byte of the data,
	which is where both kinds of section begin.

	Returns zero when the data does not hold field lines that end with an empty line exactly at
	sectionSize, or when the section has more than FL_HTTP_MAX_HEADER_COUNT distinct field names. A
	writing walk does not return zero, because it walks the data the measuring walk accepted.
*/
static int FlHttpInternalWalkFieldLines(_In_ size_t sectionSize, _In_reads_bytes_(sectionSize) const uint8_t* data, _In_ size_t firstLineOffset, _Inout_updates_(FL_HTTP_MAX_HEADER_COUNT) FlHttpInternalFieldName* names, _Inout_ FlHttpInternalParsedRequestLayout* layout, _Inout_opt_ uint8_t* output)
{
	int isWriting = (output != NULL);
	if (sectionSize > FL_HTTP_MAX_HEADER_SECTION_SIZE || firstLineOffset > sectionSize)
	{
		return 0;
	}

	FlHttpParsedRequestHeader* headerTable = isWriting ? (FlHttpParsedRequestHeader*)(output + layout->headerTableOffset) : NULL;
	uint8_t* valueRecords = isWriting ? (output + FlHttpInternalGetValueRecordsOffset(layout)) : NULL;
	size_t nameCount = isWriting ? layout->nameCount : 0;
	size_t valueCount = 0;
	size_t valueRecordsSize = 0;
	size_t fieldLineCount = 0;
	int isValueOpen = 0;
	size_t valueLength = 0;
	FlHttpParsedRequestHeaderValue* valueRecord = NULL;
	size_t lineOffset = firstLineOffset;

	for (;;)
	{
		size_t lineSize = 0;
		size_t nextLineOffset = 0;
		if (FlHttpInternalScanLine(sectionSize, data, lineOffset, FL_HTTP_MAX_FIELD_LINE_SIZE, &lineSize, &nextLineOffset) != FL_HTTP_INTERNAL_LINE_STATUS_COMPLETE)
		{
			return 0;
		}
		const uint8_t* line = data + lineOffset;

		// A field value ends at the first line that does not continue it.
		if (isValueOpen && (lineSize == 0 || !FlHttpInternalIsOptionalWhitespace(line[0])))
		{
			size_t valueRecordSize = FlHttpInternalGetValueRecordSize(valueLength);
			if (isWriting)
			{
				// The terminating null character and the padding after it are written as zero bytes,
				// so that every byte of the output depends on the section alone and none of them is
				// left as it was in the buffer of the caller.
				valueRecord->valueLength = valueLength;
				memset(valueRecord->value + valueLength, 0, valueRecordSize - (offsetof(FlHttpParsedRequestHeaderValue, value) + valueLength));
			}
			valueRecordsSize += valueRecordSize;
			++valueCount;
			isValueOpen = 0;
		}

		// The empty line ends the section, which must end where the framing ended it.
		if (lineSize == 0)
		{
			if (nextLineOffset != sectionSize)
			{
				return 0;
			}
			break;
		}

		if (fieldLineCount == FL_HTTP_MAX_FIELD_LINE_COUNT)
		{
			return 0;
		}
		++fieldLineCount;

		if (FlHttpInternalIsOptionalWhitespace(line[0]))
		{
			// A continuation line of an obsolete line folding continues the open value after its fold.
			// The framing never accepts a fold that has no field line before it.
			if (!isValueOpen)
			{
				return 0;
			}
			valueLength = FlHttpInternalAppendValueSegment(valueLength, lineSize - 1, line + 1, isWriting ? valueRecord->value : NULL);
		}
		else
		{
			size_t fieldNameSize = 0;
			if (!FlHttpInternalParseFieldLine(lineSize, line, &fieldNameSize))
			{
				return 0;
			}

			// A name that is not in the table yet is added to it, unless the table is full. The
			// writing walk finds every name, because the measuring walk added them all.
			size_t nameIndex = FlHttpInternalFindFieldName(nameCount, names, data, fieldNameSize, line);
			if (nameIndex == nameCount)
			{
				if (isWriting || nameCount == FL_HTTP_MAX_HEADER_COUNT)
				{
					assert(!isWriting);
					return 0;
				}
				names[nameCount].nameOffset = lineOffset;
				names[nameCount].nameSize = fieldNameSize;
				names[nameCount].valueCount = 0;
				names[nameCount].firstValueIndex = 0;
				layout->stringsSize += fieldNameSize + 1;
				++nameCount;
			}

			if (isWriting)
			{
				// The writing walk places the value where the measuring walk left room for it, and the
				// pointer to it after the pointers to the earlier values of the same name.
				FlHttpParsedRequestHeader* header = &headerTable[nameIndex];
				if (header->valueCount >= names[nameIndex].valueCount || valueRecordsSize >= layout->valueRecordsSize)
				{
					assert(0);
					return 0;
				}
				valueRecord = (FlHttpParsedRequestHeaderValue*)(valueRecords + valueRecordsSize);
				header->valueTable[header->valueCount] = valueRecord;
				++header->valueCount;
			}
			else
			{
				++names[nameIndex].valueCount;
			}

			isValueOpen = 1;
			valueLength = FlHttpInternalAppendValueSegment(0, lineSize - fieldNameSize - 1, line + fieldNameSize + 1, isWriting ? valueRecord->value : NULL);
		}

		lineOffset = nextLineOffset;
	}

	if (isWriting)
	{
		assert(valueCount == layout->valueCount && valueRecordsSize == layout->valueRecordsSize);
		return 1;
	}

	layout->nameCount = nameCount;
	layout->valueCount = valueCount;
	layout->valueRecordsSize = valueRecordsSize;

	// The pointers to the values of one name are kept together, in the order of the names.
	size_t firstValueIndex = 0;
	for (size_t i = 0; i != nameCount; ++i)
	{
		names[i].firstValueIndex = firstValueIndex;
		firstValueIndex += names[i].valueCount;
	}
	assert(firstValueIndex == valueCount);
	return 1;
}

/*
	Walks the request line and the header section at the beginning of the data, which end at
	headerSize, and measures or writes the parsed request of FlHttpParseRequestHeader.

	When parsedRequest is NULL the walk measures. It fills the table of distinct field names, which
	has room for FL_HTTP_MAX_HEADER_COUNT names, and the layout, which must be filled with zero bytes
	before the walk except for its headerTableOffset, which must be the offset of the header table of
	FlHttpParsedRequest. Otherwise the walk writes the field values and the pointers to them into
	parsedRequest, whose frame FlHttpInternalWriteParsedRequestFrame has already written from the names
	and the layout that the measuring walk of the same data produced. The field lines are walked by
	FlHttpInternalWalkFieldLines, which describes how the two walks agree and which limits they apply.

	Returns zero when the data does not hold a request line and a header section that end exactly at
	headerSize, or when the header section has more than FL_HTTP_MAX_HEADER_COUNT distinct field
	names. A writing walk does not return zero, because it walks the data the measuring walk accepted.
*/
static int FlHttpInternalWalkHeaderSection(_In_ size_t headerSize, _In_reads_bytes_(headerSize) const uint8_t* data, _Inout_updates_(FL_HTTP_MAX_HEADER_COUNT) FlHttpInternalFieldName* names, _Inout_ FlHttpInternalParsedRequestLayout* layout, _Inout_opt_ FlHttpParsedRequest* parsedRequest)
{
	int isWriting = (parsedRequest != NULL);
	if (headerSize > FL_HTTP_MAX_HEADER_SECTION_SIZE)
	{
		return 0;
	}

	// The empty lines before the request line are skipped, and the request line is split into its
	// method and its request target.
	size_t lineOffset = 0;
	size_t lineSize = 0;
	size_t nextLineOffset = 0;
	for (;;)
	{
		if (FlHttpInternalScanLine(headerSize, data, lineOffset, FL_HTTP_MAX_REQUEST_LINE_SIZE, &lineSize, &nextLineOffset) != FL_HTTP_INTERNAL_LINE_STATUS_COMPLETE)
		{
			return 0;
		}
		if (lineSize != 0)
		{
			break;
		}
		lineOffset = nextLineOffset;
	}

	size_t methodSize = 0;
	size_t targetSize = 0;
	int isHttp10Request = 0;
	if (!FlHttpInternalIsRequestLine(lineSize, data + lineOffset, &methodSize, &targetSize, &isHttp10Request))
	{
		return 0;
	}
	if (!isWriting)
	{
		layout->methodOffset = lineOffset;
		layout->methodSize = methodSize;
		layout->targetOffset = lineOffset + methodSize + 1;
		layout->targetSize = targetSize;
		layout->stringsSize = methodSize + 1 + targetSize + 1;
	}

	return FlHttpInternalWalkFieldLines(headerSize, data, nextLineOffset, names, layout, (uint8_t*)parsedRequest);
}

/*
	Writes the table of field names of a parsed request or of a parsed trailer section, which lies at
	layout->headerTableOffset of the output: the name of every entry, copied to the strings of the
	output at stringsOffset, and the address of the value table of every entry. stringsOffset is
	advanced past the names. The value count of every entry is left at zero, and the writing walk of
	FlHttpInternalWalkFieldLines counts it up as it writes the values.
*/
static void FlHttpInternalWriteHeaderTableFrame(_In_ const uint8_t* data, _In_reads_(layout->nameCount) const FlHttpInternalFieldName* names, _In_ const FlHttpInternalParsedRequestLayout* layout, _Inout_ uint8_t* output, _Inout_ size_t* stringsOffset)
{
	FlHttpParsedRequestHeader* headerTable = (FlHttpParsedRequestHeader*)(output + layout->headerTableOffset);
	FlHttpParsedRequestHeaderValue** pointerTable = (FlHttpParsedRequestHeaderValue**)(output + FlHttpInternalGetPointerTableOffset(layout));
	char* strings = (char*)(output + FlHttpInternalGetStringsOffset(layout));

	for (size_t n = layout->nameCount, i = 0; i < n; i++)
	{
		FlHttpParsedRequestHeader* header = &headerTable[i];
		header->nameLength = names[i].nameSize;
		header->name = FlHttpInternalCopyString(stringsOffset, strings, names[i].nameSize, data + names[i].nameOffset);
		header->valueCount = 0;
		header->valueTable = pointerTable + names[i].firstValueIndex;
	}
}

/*
	Writes the frame of a parsed request: the FlHttpParsedRequest structure, the strings of the method
	and the request target, and the table of field names, which FlHttpInternalWriteHeaderTableFrame
	writes after them.
*/
static void FlHttpInternalWriteParsedRequestFrame(_In_ const uint8_t* data, _In_reads_(layout->nameCount) const FlHttpInternalFieldName* names, _In_ const FlHttpInternalParsedRequestLayout* layout, _Out_ FlHttpParsedRequest* parsedRequest)
{
	uint8_t* output = (uint8_t*)parsedRequest;
	char* strings = (char*)(output + FlHttpInternalGetStringsOffset(layout));
	size_t stringsOffset = 0;

	assert(layout->headerTableOffset == offsetof(FlHttpParsedRequest, headerTable));
	parsedRequest->methodLength = layout->methodSize;
	parsedRequest->method = FlHttpInternalCopyString(&stringsOffset, strings, layout->methodSize, data + layout->methodOffset);
	parsedRequest->urlLength = layout->targetSize;
	parsedRequest->url = FlHttpInternalCopyString(&stringsOffset, strings, layout->targetSize, data + layout->targetOffset);
	parsedRequest->headerCount = layout->nameCount;

	FlHttpInternalWriteHeaderTableFrame(data, names, layout, output, &stringsOffset);
	assert(stringsOffset == layout->stringsSize);
}

HRESULT FlHttpParseRequestHeader(
	_In_ size_t requestDataSize,
	_In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData,
	_Out_ size_t* parsedDataSize,
	_Inout_ FlHttpRequestHeaderParsingContinuationContext* parsingContinuationContext,
	_In_ size_t parsedRequestBufferSize,
	_Out_writes_bytes_to_opt_(parsedRequestBufferSize, *parsedRequestSize) _When_(parsedRequestBufferSize != 0, _Pre_notnull_) FlHttpParsedRequest* parsedRequestBuffer,
	_Out_ size_t* parsedRequestSize)
{
	assert(parsedDataSize != NULL && parsedRequestSize != NULL);
	if (parsedDataSize == NULL || parsedRequestSize == NULL)
	{
		if (parsedDataSize != NULL)
		{
			*parsedDataSize = 0;
		}
		if (parsedRequestSize != NULL)
		{
			*parsedRequestSize = 0;
		}
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	*parsedDataSize = 0;
	*parsedRequestSize = 0;

	assert(requestData != NULL || requestDataSize == 0);
	if (requestData == NULL && requestDataSize != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	assert(parsingContinuationContext != NULL);
	if (parsingContinuationContext == NULL)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	assert(parsedRequestBuffer != NULL || parsedRequestBufferSize == 0);
	if (parsedRequestBuffer == NULL && parsedRequestBufferSize != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The parsed request is written through pointers to its structures, so the buffer must be aligned
	// for them.
	assert(((uintptr_t)parsedRequestBuffer % FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT) == 0);
	if (((uintptr_t)parsedRequestBuffer % FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT) != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The context is memory of the caller and is validated like any other input. This function never
	// leaves a context in a state of the message body, so a context in such a state was not produced
	// by it, which is a case of the calling contract.
	FlHttpParsingContinuationContext* context = &parsingContinuationContext->requestParsingContext;
	if (!FlHttpInternalIsContextConsistent(requestDataSize, context) ||
		(context->parsingState != FL_HTTP_INTERNAL_PARSING_STATE_REQUEST_LINE &&
		context->parsingState != FL_HTTP_INTERNAL_PARSING_STATE_HEADER_SECTION &&
		context->parsingState != FL_HTTP_INTERNAL_PARSING_STATE_HEADER_COMPLETE))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The rules of framing of FlHttpParseRequestLength are applied up to the end of the header section.
	const uint8_t* data = (const uint8_t*)requestData;
	size_t headerSize = 0;
	HRESULT result = FlHttpInternalContinueParsing(requestDataSize, data, &headerSize, context, 1);
	if (result != HRESULT_FROM_WIN32(ERROR_SUCCESS))
	{
		*parsedDataSize = headerSize;
		return result;
	}

	// The parsed request is measured first, so that nothing is written to a buffer that is too small.
	// A header section with more distinct field names than the parsed request has room for exceeds a
	// limit of this function.
	FlHttpInternalFieldName names[FL_HTTP_MAX_HEADER_COUNT];
	FlHttpInternalParsedRequestLayout layout;
	memset(&layout, 0, sizeof(layout));
	layout.headerTableOffset = offsetof(FlHttpParsedRequest, headerTable);
	if (!FlHttpInternalWalkHeaderSection(headerSize, data, names, &layout, NULL))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	size_t requiredSize = FlHttpInternalGetParsedRequestSize(&layout);
	assert(requiredSize <= FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	*parsedDataSize = headerSize;
	*parsedRequestSize = requiredSize;

	// The context stays in the state that marks the header section as complete, so the caller can
	// repeat the call with a buffer of the required size.
	if (parsedRequestBufferSize < requiredSize)
	{
		return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
	}

	FlHttpInternalWriteParsedRequestFrame(data, names, &layout, parsedRequestBuffer);
	if (!FlHttpInternalWalkHeaderSection(headerSize, data, names, &layout, parsedRequestBuffer))
	{
		*parsedDataSize = 0;
		*parsedRequestSize = 0;
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	return HRESULT_FROM_WIN32(ERROR_SUCCESS);
}

/*
	Returns a non-zero value when a Content-Length field value of a parsed request is one or more
	decimal digits and nothing else, and writes the length that it states.

	The value is the copy that FlHttpParseRequestHeader wrote, whose whitespace at both ends has been
	removed, so whitespace is not accepted around the digits. The digits are appended exactly as
	FlHttpParseRequestLength appends them, so the largest accepted value is the same
	18446744073709551609.
*/
static int FlHttpInternalParseContentLengthValue(_In_ size_t valueLength, _In_reads_bytes_(valueLength) const uint8_t* value, _Out_ uint64_t* contentLength)
{
	*contentLength = 0;
	if (valueLength == 0)
	{
		return 0;
	}

	uint64_t length = 0;
	for (size_t i = 0; i != valueLength; ++i)
	{
		if (!FlHttpInternalIsDecimalDigit(value[i]) || !FlHttpInternalAppendDecimalDigit(&length, value[i]))
		{
			return 0;
		}
	}

	*contentLength = length;
	return 1;
}

FL_HTTP_BODY_TYPE FlHttpGetRequestBodyType(_In_ const FlHttpParsedRequest* parsedRequest, _Out_ size_t* contentLength)
{
	assert(contentLength != NULL);
	if (contentLength == NULL)
	{
		return FL_HTTP_BODY_TYPE_UNKNOWN;
	}
	*contentLength = 0;

	assert(parsedRequest != NULL);
	if (parsedRequest == NULL)
	{
		return FL_HTTP_BODY_TYPE_UNKNOWN;
	}

	// The parsed request is memory of the caller, so it is examined instead of trusted. A header table
	// larger than any parsed request can have was not written by FlHttpParseRequestHeader.
	if (parsedRequest->headerCount > FL_HTTP_MAX_HEADER_COUNT)
	{
		return FL_HTTP_BODY_TYPE_UNKNOWN;
	}

	// The Transfer-Encoding values are parsed by the same code that FlHttpParseRequestLength parses
	// them with, which combines the values into one list, requires the chunked coding to be the last
	// coding of the list and to occur in it only once, and rejects a value that is not a list of
	// codings. The context is local and is used for nothing else.
	FlHttpParsingContinuationContext transferEncodingContext;
	memset(&transferEncodingContext, 0, sizeof(transferEncodingContext));
	size_t contentLengthValueCount = 0;
	uint64_t length = 0;

	for (size_t n = parsedRequest->headerCount, i = 0; i < n; i++)
	{
		const FlHttpParsedRequestHeader* header = &parsedRequest->headerTable[i];
		if (header->name == NULL && header->nameLength != 0)
		{
			return FL_HTTP_BODY_TYPE_UNKNOWN;
		}

		// Every entry is examined, so names that differ only in letter case are found in all of the
		// entries that carry them, even though FlHttpParseRequestHeader merges them into one.
		const uint8_t* name = (const uint8_t*)header->name;
		int isContentLength = FlHttpInternalIsEqualIgnoringAsciiCase(header->nameLength, name, sizeof(FL_HTTP_INTERNAL_CONTENT_LENGTH_NAME) - 1, FL_HTTP_INTERNAL_CONTENT_LENGTH_NAME);
		int isTransferEncoding = FlHttpInternalIsEqualIgnoringAsciiCase(header->nameLength, name, sizeof(FL_HTTP_INTERNAL_TRANSFER_ENCODING_NAME) - 1, FL_HTTP_INTERNAL_TRANSFER_ENCODING_NAME);
		if (!isContentLength && !isTransferEncoding)
		{
			continue;
		}

		// A framing field without a value, or with a value that is not there, was not written by
		// FlHttpParseRequestHeader, whose entries always have at least one value.
		if (header->valueCount == 0 || header->valueTable == NULL)
		{
			return FL_HTTP_BODY_TYPE_UNKNOWN;
		}

		for (size_t valueIndex = 0; valueIndex != header->valueCount; ++valueIndex)
		{
			const FlHttpParsedRequestHeaderValue* value = header->valueTable[valueIndex];
			if (value == NULL)
			{
				return FL_HTTP_BODY_TYPE_UNKNOWN;
			}
			const uint8_t* valueBytes = (const uint8_t*)value->value;

			if (isContentLength)
			{
				// More than one Content-Length value is a repeated Content-Length field, and a value
				// that is not a decimal length states no length FlHttpParseRequestHeader accepts.
				++contentLengthValueCount;
				if (contentLengthValueCount > 1 || !FlHttpInternalParseContentLengthValue(value->valueLength, valueBytes, &length))
				{
					return FL_HTTP_BODY_TYPE_UNKNOWN;
				}
			}
			else if (!FlHttpInternalBeginFieldValue(&transferEncodingContext, FL_HTTP_INTERNAL_FIELD_KIND_TRANSFER_ENCODING) ||
				!FlHttpInternalContinueFieldValue(&transferEncodingContext, 0, value->valueLength, valueBytes) ||
				!FlHttpInternalFinishFieldValue(&transferEncodingContext))
			{
				return FL_HTTP_BODY_TYPE_UNKNOWN;
			}
		}
	}

	if (transferEncodingContext.hasTransferEncoding)
	{
		// A request that states its length in two different ways has an ambiguous length, and a list
		// of codings that does not end with chunked leaves it impossible to determine. A second chunked
		// coding has already been rejected, so a count of one means that chunked is the last coding.
		if (contentLengthValueCount != 0 || transferEncodingContext.chunkedCodingCount != 1)
		{
			return FL_HTTP_BODY_TYPE_UNKNOWN;
		}
		return FL_HTTP_BODY_TYPE_CHUNKED;
	}

	if (contentLengthValueCount != 0)
	{
#if SIZE_MAX < UINT64_MAX
		// A message body whose size can not be counted in a size_t can not be read by the caller.
		if (length > (uint64_t)SIZE_MAX)
		{
			return FL_HTTP_BODY_TYPE_UNKNOWN;
		}
#endif // SIZE_MAX < UINT64_MAX
		*contentLength = (size_t)length;
		return FL_HTTP_BODY_TYPE_CONTENT_LENGTH;
	}

	return FL_HTTP_BODY_TYPE_NONE;
}

/*
	Returns a non-zero value when a continuation context of FlHttpParseRequestChunk satisfies the
	invariants that every context the function leaves behind satisfies, for a buffer of the given size.

	The continuation context is memory of the caller, so it is validated like any other input before
	its offset is used to index into the buffer. A context that is still inside the chunk size has
	validated nothing but digits, and a context that is past the chunk size has validated at least one
	digit and the byte that ended the digits. A context that breaks these invariants is a case of the
	calling contract, not the rejection of a request.
*/
static int FlHttpInternalIsChunkContextConsistent(_In_ size_t requestDataSize, _In_ const FlHttpChunkParsingContinuationContext* context)
{
	if (context->parsedSize > requestDataSize ||
		context->parsedSize > FL_HTTP_MAX_FIELD_LINE_SIZE ||
		context->parsingState > FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_QUOTED_PAIR ||
		context->digitCount > FL_HTTP_MAX_CHUNK_SIZE_DIGITS)
	{
		return 0;
	}
	if (context->parsingState == FL_HTTP_INTERNAL_CHUNK_SIZE_LINE_STATE_SIZE)
	{
		return context->parsedSize == context->digitCount;
	}
	return context->digitCount != 0 && context->parsedSize > context->digitCount;
}

// Writes the offset and the size of the part of the byte range from beginOffset to endOffset of a line
// that remains when the spaces and horizontal tabs at both ends of the range are removed. The offset of
// an empty part is where the range would have held it.
static void FlHttpInternalTrimOptionalWhitespace(_In_reads_bytes_(endOffset) const uint8_t* line, _In_ size_t beginOffset, _In_ size_t endOffset, _Out_ size_t* trimmedOffset, _Out_ size_t* trimmedSize)
{
	assert(beginOffset <= endOffset);
	while (beginOffset != endOffset && FlHttpInternalIsOptionalWhitespace(line[beginOffset]))
	{
		++beginOffset;
	}
	while (endOffset != beginOffset && FlHttpInternalIsOptionalWhitespace(line[endOffset - 1]))
	{
		--endOffset;
	}
	*trimmedOffset = beginOffset;
	*trimmedSize = endOffset - beginOffset;
}

/*
	Splits the chunk extensions of a complete chunk size line into the extension table of parsedChunk,
	which must be filled with zero bytes. The line content, without its line terminator, must have been
	accepted by FlHttpInternalParseChunkSizeLine.

	The extensions begin at the first semicolon of the line, because neither the digits of the size nor
	the whitespace after them can hold one. Every semicolon that is not inside a quoted string begins a
	new extension, and the name of an extension is separated from its value by its first equals sign
	that is not inside a quoted string. Quoted strings and quoted pairs are read exactly as
	FlHttpInternalContinueChunkSizeLine reads them, and the spaces and horizontal tabs at both ends of a
	name and of a value are not part of it.

	Returns zero when the line has more than FL_HTTP_MAX_CHUNK_EXTENSION_COUNT extensions, which do not
	fit in the extension table.
*/
static int FlHttpInternalSplitChunkExtensions(_In_ size_t lineSize, _In_reads_bytes_(lineSize) const uint8_t* line, _Inout_ FlHttpParsedChunk* parsedChunk)
{
	const uint8_t* firstSemicolon = (lineSize != 0) ? (const uint8_t*)memchr(line, FL_HTTP_INTERNAL_CHARACTER_SEMICOLON, lineSize) : NULL;
	if (firstSemicolon == NULL)
	{
		return 1;
	}

	size_t extensionCount = 0;
	size_t extensionOffset = (size_t)(firstSemicolon - line) + 1;
	size_t equalsSignOffset = FL_HTTP_INTERNAL_NO_EQUALS_SIGN_OFFSET;
	int isInQuotedString = 0;
	int isInQuotedPair = 0;
	for (size_t i = extensionOffset; ; ++i)
	{
		int isLineEnd = (i == lineSize);
		if (!isLineEnd)
		{
			uint8_t character = line[i];
			if (isInQuotedPair)
			{
				isInQuotedPair = 0;
				continue;
			}
			if (isInQuotedString)
			{
				if (character == FL_HTTP_INTERNAL_CHARACTER_QUOTATION_MARK)
				{
					isInQuotedString = 0;
				}
				else if (character == FL_HTTP_INTERNAL_CHARACTER_BACKSLASH)
				{
					isInQuotedPair = 1;
				}
				continue;
			}
			if (character == FL_HTTP_INTERNAL_CHARACTER_QUOTATION_MARK)
			{
				isInQuotedString = 1;
				continue;
			}
			if (character == FL_HTTP_INTERNAL_CHARACTER_EQUALS_SIGN && equalsSignOffset == FL_HTTP_INTERNAL_NO_EQUALS_SIGN_OFFSET)
			{
				equalsSignOffset = i;
				continue;
			}
			if (character != FL_HTTP_INTERNAL_CHARACTER_SEMICOLON)
			{
				continue;
			}
		}

		// The extension that began at extensionOffset ends here, at a semicolon or at the end of the
		// line. Every extension counts, an empty one included.
		if (extensionCount == FL_HTTP_MAX_CHUNK_EXTENSION_COUNT)
		{
			return 0;
		}
		FlHttpParsedChunkExtension* extension = &parsedChunk->extensionTable[extensionCount];
		++extensionCount;
		if (equalsSignOffset == FL_HTTP_INTERNAL_NO_EQUALS_SIGN_OFFSET)
		{
			FlHttpInternalTrimOptionalWhitespace(line, extensionOffset, i, &extension->nameOffset, &extension->nameLength);
		}
		else
		{
			FlHttpInternalTrimOptionalWhitespace(line, extensionOffset, equalsSignOffset, &extension->nameOffset, &extension->nameLength);
			FlHttpInternalTrimOptionalWhitespace(line, equalsSignOffset + 1, i, &extension->valueOffset, &extension->valueLength);
			extension->hasValue = 1;
		}

		if (isLineEnd)
		{
			break;
		}
		extensionOffset = i + 1;
		equalsSignOffset = FL_HTTP_INTERNAL_NO_EQUALS_SIGN_OFFSET;
	}

	parsedChunk->extensionCount = extensionCount;
	return 1;
}

HRESULT FlHttpParseRequestChunk(
	_In_ size_t requestDataSize,
	_In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData,
	_Out_ size_t* parsedDataSize,
	_Inout_ FlHttpChunkParsingContinuationContext* parsingContinuationContext,
	_Out_ FlHttpParsedChunk* parsedChunk)
{
	assert(parsedDataSize != NULL && parsedChunk != NULL);
	if (parsedDataSize == NULL || parsedChunk == NULL)
	{
		if (parsedDataSize != NULL)
		{
			*parsedDataSize = 0;
		}
		if (parsedChunk != NULL)
		{
			memset(parsedChunk, 0, sizeof(FlHttpParsedChunk));
		}
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	*parsedDataSize = 0;
	memset(parsedChunk, 0, sizeof(FlHttpParsedChunk));

	assert(requestData != NULL || requestDataSize == 0);
	if (requestData == NULL && requestDataSize != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	assert(parsingContinuationContext != NULL);
	if (parsingContinuationContext == NULL)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The context is memory of the caller, so a context that breaks the invariants of every context
	// this function produces is a case of the calling contract.
	if (!FlHttpInternalIsChunkContextConsistent(requestDataSize, parsingContinuationContext))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// Only the bytes received since the previous call are scanned and validated. The limit of the line
	// applies to the whole line, so the bytes already validated count towards it. A carriage return that
	// is not followed by a line feed is ambiguous, and a line longer than its limit has a length this
	// function can not determine, which is known before the line has been terminated.
	const uint8_t* data = (const uint8_t*)requestData;
	size_t validatedSize = parsingContinuationContext->parsedSize;
	size_t receivedContentSize = 0;
	size_t lineEndOffset = 0;
	FL_HTTP_INTERNAL_LINE_STATUS lineStatus = FlHttpInternalScanChunkSizeLine(requestDataSize, data, validatedSize, FL_HTTP_MAX_FIELD_LINE_SIZE - validatedSize, &receivedContentSize, &lineEndOffset);
	if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INVALID)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// FlHttpInternalContinueChunkSizeLine describes which chunk size lines leave the length of the chunk
	// impossible to determine or ambiguous. The part of the line received so far is validated even when
	// the line is not complete yet, so that a line that can never become valid is rejected at once.
	uint32_t state = parsingContinuationContext->parsingState;
	uint32_t digitCount = parsingContinuationContext->digitCount;
	uint64_t chunkSize = parsingContinuationContext->chunkSize;
	if (receivedContentSize != 0 && !FlHttpInternalContinueChunkSizeLine(&state, &digitCount, &chunkSize, receivedContentSize, data + validatedSize))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	parsingContinuationContext->parsedSize = validatedSize + receivedContentSize;
	parsingContinuationContext->parsingState = state;
	parsingContinuationContext->digitCount = digitCount;
	parsingContinuationContext->chunkSize = chunkSize;

	if (lineStatus == FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE)
	{
		*parsedDataSize = parsingContinuationContext->parsedSize;
		return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
	}

	// A line without a size, or one that ends inside a quoted string, is rejected once it is complete.
	if (!FlHttpInternalIsChunkSizeLineEndAccepted(state, digitCount))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The extensions are located by their offsets in the line, which the context has no room for, so
	// the complete line is walked once more to find them. That walk begins at the first byte of the
	// line and scans and validates it exactly as a single call does, so a context or data that the
	// caller changed between calls can make this function reject the line, but can never make it accept
	// a line that a single call rejects or report a line differently from a single call.
	size_t lineSize = 0;
	size_t wholeLineEndOffset = 0;
	uint64_t lineChunkSize = 0;
	if (FlHttpInternalScanChunkSizeLine(requestDataSize, data, 0, FL_HTTP_MAX_FIELD_LINE_SIZE, &lineSize, &wholeLineEndOffset) != FL_HTTP_INTERNAL_LINE_STATUS_COMPLETE ||
		wholeLineEndOffset != lineEndOffset ||
		!FlHttpInternalParseChunkSizeLine(lineSize, data, 1, &lineChunkSize) ||
		lineChunkSize != chunkSize)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// A chunk with more extensions than the parsed chunk has room for exceeds a limit of this function,
	// beyond which its length is treated as impossible to determine.
	if (!FlHttpInternalSplitChunkExtensions(lineSize, data, parsedChunk))
	{
		memset(parsedChunk, 0, sizeof(FlHttpParsedChunk));
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	parsedChunk->isLastChunk = (chunkSize == 0) ? 1 : 0;
	parsedChunk->chunkSize = chunkSize;
	*parsedDataSize = lineEndOffset;
	return HRESULT_FROM_WIN32(ERROR_SUCCESS);
}

HRESULT FlHttpSeekToNextRequestChunk(
	_In_ size_t requestDataSize,
	_In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData,
	_Out_ size_t* seekLength)
{
	assert(seekLength != NULL);
	if (seekLength == NULL)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	*seekLength = 0;

	assert(requestData != NULL || requestDataSize == 0);
	if (requestData == NULL && requestDataSize != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// Anything other than a carriage return and a line feed after the data of a chunk is ambiguous, as
	// FlHttpInternalScanChunkDataTerminator describes.
	FL_HTTP_INTERNAL_LINE_STATUS terminatorStatus = FlHttpInternalScanChunkDataTerminator(requestDataSize, (const uint8_t*)requestData, 0);
	if (terminatorStatus == FL_HTTP_INTERNAL_LINE_STATUS_INVALID)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	if (terminatorStatus == FL_HTTP_INTERNAL_LINE_STATUS_INCOMPLETE)
	{
		return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
	}

	*seekLength = FL_HTTP_INTERNAL_CHUNK_DATA_TERMINATOR_SIZE;
	return HRESULT_FROM_WIN32(ERROR_SUCCESS);
}

HRESULT FlHttpParseRequestTrailer(
	_In_ size_t requestDataSize,
	_In_reads_bytes_opt_(requestDataSize) _When_(requestDataSize != 0, _Pre_notnull_) const void* requestData,
	_Out_ size_t* parsedDataSize,
	_Inout_ FlHttpTrailerParsingContinuationContext* parsingContinuationContext,
	_In_ size_t trailerBufferSize,
	_Out_writes_bytes_to_opt_(trailerBufferSize, *parsedTrailerDataSize) _When_(trailerBufferSize != 0, _Pre_notnull_) FlHttpParsedRequestHeader* trailerBuffer,
	_Out_ size_t* parsedTrailerDataSize,
	_Out_ size_t* parsedTrailerCount)
{
	assert(parsedDataSize != NULL && parsedTrailerDataSize != NULL && parsedTrailerCount != NULL);
	if (parsedDataSize == NULL || parsedTrailerDataSize == NULL || parsedTrailerCount == NULL)
	{
		if (parsedDataSize != NULL)
		{
			*parsedDataSize = 0;
		}
		if (parsedTrailerDataSize != NULL)
		{
			*parsedTrailerDataSize = 0;
		}
		if (parsedTrailerCount != NULL)
		{
			*parsedTrailerCount = 0;
		}
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	*parsedDataSize = 0;
	*parsedTrailerDataSize = 0;
	*parsedTrailerCount = 0;

	assert(requestData != NULL || requestDataSize == 0);
	if (requestData == NULL && requestDataSize != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	assert(parsingContinuationContext != NULL);
	if (parsingContinuationContext == NULL)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	assert(trailerBuffer != NULL || trailerBufferSize == 0);
	if (trailerBuffer == NULL && trailerBufferSize != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The parsed trailer section is written through pointers to its structures, so the buffer must be
	// aligned for them.
	assert(((uintptr_t)trailerBuffer % FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT) == 0);
	if (((uintptr_t)trailerBuffer % FL_HTTP_INTERNAL_PARSED_REQUEST_ALIGNMENT) != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The context is memory of the caller and is validated like any other input. A context filled with
	// zero bytes is in the state of the request line and has parsed nothing, which begins a new trailer
	// section, measured and limited from its first byte. Every later call continues in the state of the
	// trailer section. A context in any other state was not produced by this function, which is a case
	// of the calling contract.
	FlHttpParsingContinuationContext* context = &parsingContinuationContext->requestParsingContext;
	if (!FlHttpInternalIsContextConsistent(requestDataSize, context))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	if (context->parsingState == FL_HTTP_INTERNAL_PARSING_STATE_REQUEST_LINE)
	{
		if (context->parsedSize != 0)
		{
			return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
		}
		context->sectionOffset = 0;
		context->fieldLineCount = 0;
		context->fieldValueKind = FL_HTTP_INTERNAL_FIELD_KIND_NONE;
		context->fieldValueState = 0;
		context->fieldValueFlags = 0;
		context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_TRAILER_SECTION;
	}
	else if (context->parsingState != FL_HTTP_INTERNAL_PARSING_STATE_TRAILER_SECTION || context->sectionOffset != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The rules of FlHttpParseRequestLength for the trailer section are applied by the same state
	// machine. A complete trailer section leaves the context at the empty line that ends it, so a call
	// made again after the buffer was too small finds the same trailer section.
	const uint8_t* data = (const uint8_t*)requestData;
	size_t trailerSize = 0;
	HRESULT result = FlHttpInternalContinueParsing(requestDataSize, data, &trailerSize, context, 0);
	if (result != HRESULT_FROM_WIN32(ERROR_SUCCESS))
	{
		*parsedDataSize = trailerSize;
		return result;
	}

	// The parsed trailer section is measured first, so that nothing is written to a buffer that is too
	// small. A trailer section with more distinct field names than the parsed trailer section has room
	// for exceeds a limit of this function.
	FlHttpInternalFieldName names[FL_HTTP_MAX_HEADER_COUNT];
	FlHttpInternalParsedRequestLayout layout;
	memset(&layout, 0, sizeof(layout));
	layout.headerTableOffset = 0;
	if (!FlHttpInternalWalkFieldLines(trailerSize, data, 0, names, &layout, NULL))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	size_t requiredSize = FlHttpInternalGetParsedRequestSize(&layout);
	assert(requiredSize <= FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	*parsedDataSize = trailerSize;
	*parsedTrailerDataSize = requiredSize;

	// The context stays at the empty line that ends the trailer section, so the caller can repeat the
	// call with a buffer of the required size.
	if (trailerBufferSize < requiredSize)
	{
		return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
	}

	// A trailer section without field lines has nothing to write, and needs no buffer at all.
	if (requiredSize != 0)
	{
		uint8_t* output = (uint8_t*)trailerBuffer;
		size_t stringsOffset = 0;
		FlHttpInternalWriteHeaderTableFrame(data, names, &layout, output, &stringsOffset);
		assert(stringsOffset == layout.stringsSize);
		if (!FlHttpInternalWalkFieldLines(trailerSize, data, 0, names, &layout, output))
		{
			*parsedDataSize = 0;
			*parsedTrailerDataSize = 0;
			return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
		}
	}

	*parsedTrailerCount = layout.nameCount;
	return HRESULT_FROM_WIN32(ERROR_SUCCESS);
}

#ifdef __cplusplus
}
#endif // __cplusplus
