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
		the request target, the minor version, the Host field, the values of fields other than
		Content-Length and Transfer-Encoding, the transfer codings before chunked and the content of
		chunk extensions, is passed over without being examined. The comment at every rejection names
		which of the two reasons it is.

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

// The method whose request carries no message body. It is compared with regard to letter case, as
// RFC 9110 defines methods to be.
static const char FL_HTTP_INTERNAL_CONNECT_METHOD[] = "CONNECT";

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

// Positions of the chunk size line parser after the chunk size: between the size and the semicolon
// that begins the chunk extensions, inside the chunk extensions, inside a quoted string of the chunk
// extensions, and after the backslash that begins a quoted pair inside such a quoted string.
#define FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_AFTER_SIZE 0
#define FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_EXTENSIONS 1
#define FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_QUOTED_STRING 2
#define FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_QUOTED_PAIR 3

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

// Returns a non-zero value when a method is the given method, which is compared with regard to
// letter case.
static int FlHttpInternalIsMethod(_In_ size_t methodSize, _In_reads_bytes_(methodSize) const uint8_t* method, _In_ size_t nameSize, _In_reads_bytes_(nameSize) const char* name)
{
	return methodSize == nameSize && memcmp(method, name, nameSize) == 0;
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
	Returns a non-zero value when a line is a valid request line, and reports whether it is the
	request line of a CONNECT request and whether its version is HTTP/1.0.

	The accepted form is a method, a single space, a request target, a single space and the protocol
	version. The method and the request target are each one or more characters accepted by
	FlHttpInternalIsRequestLineWordCharacter, and their content is not examined any further.

	A line of any other form has a length that is impossible to determine or ambiguous, because the
	method and the version take part in framing. A CONNECT request has no message body, an HTTP/1.0
	request can not be framed by a transfer coding, and a line without a version is an HTTP/0.9
	request, which has no header section at all. A line that is not split by exactly two single spaces
	can be read with a different method or version, or as an HTTP/0.9 request, by a recipient that
	splits it on other whitespace, as RFC 9112 lets a recipient do.
*/
static int FlHttpInternalIsRequestLine(_In_ size_t lineSize, _In_reads_bytes_(lineSize) const uint8_t* line, _Out_ int* isConnectRequest, _Out_ int* isHttp10Request)
{
	*isConnectRequest = 0;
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

	*isConnectRequest = FlHttpInternalIsMethod(methodSize, line, sizeof(FL_HTTP_INTERNAL_CONNECT_METHOD) - 1, FL_HTTP_INTERNAL_CONNECT_METHOD);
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
	Returns a non-zero value when a chunk size line, or the part of it received so far, is valid,
	and writes the size of the chunk it announces to chunkSize.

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
	begins a quoted pair together with the byte after it. A line that ends inside a quoted string is
	ambiguous, because a recipient that honours quoted strings does not end the line there.

	An unterminated line is validated as far as it has been received, so that a line that can
	never become valid is rejected without waiting for the rest of it.
*/
static int FlHttpInternalParseChunkSizeLine(_In_ size_t lineSize, _In_reads_bytes_(lineSize) const uint8_t* line, _In_ int isLineComplete, _Out_ uint64_t* chunkSize)
{
	*chunkSize = 0;

	uint64_t size = 0;
	size_t digitCount = 0;
	while (digitCount != lineSize && FlHttpInternalIsHexadecimalDigit(line[digitCount]))
	{
		if (digitCount == FL_HTTP_MAX_CHUNK_SIZE_DIGITS || size > FL_HTTP_INTERNAL_CHUNK_SIZE_DIGIT_LIMIT)
		{
			return 0;
		}
		size = (size * FL_HTTP_INTERNAL_HEXADECIMAL_BASE) + FlHttpInternalHexadecimalDigitValue(line[digitCount]);
		++digitCount;
	}

	// The line begins with the size, and a complete line holds at least one digit of it.
	if (digitCount == 0)
	{
		return lineSize == 0 && !isLineComplete;
	}

	uint32_t state = FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_AFTER_SIZE;
	for (size_t i = digitCount; i != lineSize; ++i)
	{
		uint8_t character = line[i];
		if (character == FL_HTTP_INTERNAL_CHARACTER_LINE_FEED)
		{
			return 0;
		}

		if (state == FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_AFTER_SIZE)
		{
			if (character == FL_HTTP_INTERNAL_CHARACTER_SEMICOLON)
			{
				state = FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_EXTENSIONS;
			}
			else if (!FlHttpInternalIsOptionalWhitespace(character))
			{
				return 0;
			}
		}
		else if (state == FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_EXTENSIONS)
		{
			if (character == FL_HTTP_INTERNAL_CHARACTER_QUOTATION_MARK)
			{
				state = FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_QUOTED_STRING;
			}
		}
		else if (state == FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_QUOTED_STRING)
		{
			if (character == FL_HTTP_INTERNAL_CHARACTER_QUOTATION_MARK)
			{
				state = FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_EXTENSIONS;
			}
			else if (character == FL_HTTP_INTERNAL_CHARACTER_BACKSLASH)
			{
				state = FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_QUOTED_PAIR;
			}
		}
		else
		{
			assert(state == FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_QUOTED_PAIR);
			state = FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_QUOTED_STRING;
		}
	}

	// A complete line may end after the size or inside the chunk extensions, but not inside a quoted
	// string.
	if (isLineComplete && state != FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_AFTER_SIZE && state != FL_HTTP_INTERNAL_CHUNK_EXTENSION_STATE_EXTENSIONS)
	{
		return 0;
	}

	*chunkSize = size;
	return 1;
}

/*
	Continues parsing a request from the state stored in the continuation context.

	Every state of the parser corresponds to one position in the message: the request line, a field
	line of the header section, the body announced by a Content-Length field, a chunk size line,
	chunk data, the empty line that ends chunk data, or a field line of the trailer section. The
	loop runs one state at a time, and every state either finishes the request, rejects it, or stops
	with the context describing where the next call has to continue from.

	The return value and parsedDataSize have the same meaning as in FlHttpParseRequestLength.
*/
static HRESULT FlHttpInternalContinueParsing(_In_ size_t dataSize, _In_reads_bytes_(dataSize) const uint8_t* data, _Out_ size_t* parsedDataSize, _Inout_ FlHttpParsingContinuationContext* context)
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
				// Everything received so far, if anything at all, has been empty lines. An empty buffer
				// holds no request at all, which the calling contract reports as invalid data without it
				// being the rejection of a request. RFC 9112 asks a server to ignore empty lines before
				// the request line, so a buffer of nothing but empty lines waits for the request line.
				if (context->parsedSize == dataSize)
				{
					if (dataSize == 0)
					{
						return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
					}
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
				int isConnectRequest = 0;
				int isHttp10Request = 0;
				if (!FlHttpInternalIsRequestLine(lineSize, data + context->parsedSize, &isConnectRequest, &isHttp10Request))
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}

				context->isConnectRequest = (uint32_t)isConnectRequest;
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

					// A CONNECT request turns the connection into a tunnel, so whatever follows its
					// header section belongs to the tunnel and not to the request. A field that announces
					// content makes the length of the request ambiguous, because a proxy that refuses the
					// tunnel would read the bytes after the header section as that content, so it is
					// rejected rather than ignored. A Content-Length of zero announces no content. The
					// request target is not examined, because it does not change the framing.
					if (context->isConnectRequest)
					{
						if (context->hasTransferEncoding || (context->hasContentLength && context->contentLength != 0))
						{
							return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
						}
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
				size_t availableSize = dataSize - context->parsedSize;
				if (availableSize != 0 && data[context->parsedSize] != FL_HTTP_INTERNAL_CHARACTER_CARRIAGE_RETURN)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}
				if (availableSize > 1 && data[context->parsedSize + 1] != FL_HTTP_INTERNAL_CHARACTER_LINE_FEED)
				{
					return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
				}
				if (availableSize < 2)
				{
					*parsedDataSize = context->parsedSize;
					return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
				}

				context->parsedSize += 2;
				context->parsingState = FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_SIZE_LINE;
				break;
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

	// The continuation context is memory of the caller, so it is validated like any other input
	// before it is used to index into the buffer. These are the invariants that every context this
	// parser produces satisfies, and together they keep the parser inside the buffer even when the
	// context is stale, was never initialized, or belongs to a different buffer. A context that breaks
	// them is a case of the calling contract, not the rejection of a request.
	if (parsingContinuationContext->parsedSize > requestDataSize ||
		parsingContinuationContext->sectionOffset > parsingContinuationContext->parsedSize ||
		parsingContinuationContext->fieldLineCount > FL_HTTP_MAX_FIELD_LINE_COUNT)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The end of the pending region is only part of the state while the parser is waiting for the
	// bytes of a message body or of one chunk of it. In every other state it is a leftover of an
	// already finished region and says nothing about the position of the parser.
	if ((parsingContinuationContext->parsingState == FL_HTTP_INTERNAL_PARSING_STATE_CONTENT_LENGTH_BODY ||
		parsingContinuationContext->parsingState == FL_HTTP_INTERNAL_PARSING_STATE_CHUNK_DATA) &&
		parsingContinuationContext->pendingEndOffset < parsingContinuationContext->parsedSize)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	return FlHttpInternalContinueParsing(requestDataSize, (const uint8_t*)requestData, parsedDataSize, parsingContinuationContext);
}

#ifdef __cplusplus
}
#endif // __cplusplus
