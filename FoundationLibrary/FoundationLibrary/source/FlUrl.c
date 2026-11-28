/*
	URL parser by Santtu S. Nyman.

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

		FlParseUrl runs the basic URL parser of the WHATWG URL Standard without allocating memory and
		without copying the input, in the following steps.

		1. FlUrlInternalParseRecord runs the state machine of the standard over the base URL, when there
		   is one, and then over the URL. Its states are the states of the standard, one to one, without
		   the branches for a state override, which only the setters of the URL objects of browsers use.
		   The URL record that the standard builds is held as a FlUrlInternalRecord, in which every
		   component, and every segment of the path, is a range of the URL or of the base URL instead of
		   a string. The record of the URL refers to ranges of the base URL wherever the standard copies
		   a component of the base URL, so the record of the base URL is needed only while the record of
		   the URL is built. Both records are on the stack, about 17 KB of it on a 64-bit target, most of
		   which is the fixed array of path segments.

		2. FlUrlInternalWalkStrings produces every string of the parsed URL from the ranges of the
		   record. It is run twice over the same record, first only measuring and then writing into the
		   buffer of the caller, so nothing is written to a buffer that is too small. The writing walk
		   checks every byte against the measured size, and the function rejects the URL when the two
		   walks disagree, which is possible only when the caller modifies the input while the function
		   runs.

		A string of the parsed URL is a function of its range alone, which is what lets the record hold
		ranges:
			- The standard removes every tab, line feed and carriage return from the input before it
			  parses it. Instead of making a copy without them, every read of the input and of a range
			  skips them.
			- The standard builds each component by percent-encoding characters as it appends them. The
			  percent-encoding of a range is produced from the range when it is written instead.
			- Percent-encoding replaces only bytes that are never a percent sign, a hexadecimal digit, an
			  ampersand, an equals sign or a plus sign. Percent-decoding the encoded form of a range
			  therefore gives the same bytes as percent-decoding the range itself, and splitting the
			  encoded form of a query at its ampersands and equals signs splits it at the same places. The
			  decoded path segments and query parameters, and the checks for dot segments, which the
			  standard makes on the encoded form, are therefore all made on the ranges.
			- A "buffer" of the standard is always the run of characters from the place where it began to
			  the current character, because every state that appends to a buffer appends every character
			  it sees until it ends the buffer. A buffer is held as the position at which it began.

		The input is processed byte by byte instead of code point by code point. Every decision of the
		state machine compares a character with an ASCII character, and every byte of a UTF-8 sequence
		is outside the ASCII range, so the two give the same result. The input is validated as UTF-8
		before it is parsed.

		All character classification is done in this file against explicit ASCII ranges. The
		classification functions of the C standard library depend on the user locale, so they are not
		used. FlUnicode.h converts invalid UTF-8 to replacement characters instead of reporting it, so
		this file decodes UTF-8 on its own, strictly.
*/

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include "FlUrl.h"
#include <assert.h>
#include <string.h>

#if defined(__clang__)
#define FL_URL_INTERNAL_UNREACHABLE() __builtin_unreachable()
#elif defined(_MSC_VER)
#define FL_URL_INTERNAL_UNREACHABLE() __assume(0)
#elif defined(__GNUC__)
#define FL_URL_INTERNAL_UNREACHABLE() __builtin_unreachable()
#else
#define FL_URL_INTERNAL_UNREACHABLE() do {} while (0)
#endif

// Byte values of URLs that the parser compares against by name.
#define FL_URL_INTERNAL_CHARACTER_TAB 0x09
#define FL_URL_INTERNAL_CHARACTER_LINE_FEED 0x0A
#define FL_URL_INTERNAL_CHARACTER_CARRIAGE_RETURN 0x0D
#define FL_URL_INTERNAL_CHARACTER_SPACE 0x20
#define FL_URL_INTERNAL_CHARACTER_QUOTATION_MARK 0x22
#define FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN 0x23
#define FL_URL_INTERNAL_CHARACTER_PERCENT_SIGN 0x25
#define FL_URL_INTERNAL_CHARACTER_AMPERSAND 0x26
#define FL_URL_INTERNAL_CHARACTER_APOSTROPHE 0x27
#define FL_URL_INTERNAL_CHARACTER_PLUS_SIGN 0x2B
#define FL_URL_INTERNAL_CHARACTER_HYPHEN 0x2D
#define FL_URL_INTERNAL_CHARACTER_PERIOD 0x2E
#define FL_URL_INTERNAL_CHARACTER_SLASH 0x2F
#define FL_URL_INTERNAL_CHARACTER_DIGIT_ZERO 0x30
#define FL_URL_INTERNAL_CHARACTER_COLON 0x3A
#define FL_URL_INTERNAL_CHARACTER_SEMICOLON 0x3B
#define FL_URL_INTERNAL_CHARACTER_LESS_THAN_SIGN 0x3C
#define FL_URL_INTERNAL_CHARACTER_EQUALS_SIGN 0x3D
#define FL_URL_INTERNAL_CHARACTER_GREATER_THAN_SIGN 0x3E
#define FL_URL_INTERNAL_CHARACTER_QUESTION_MARK 0x3F
#define FL_URL_INTERNAL_CHARACTER_COMMERCIAL_AT 0x40
#define FL_URL_INTERNAL_CHARACTER_CAPITAL_X 0x58
#define FL_URL_INTERNAL_CHARACTER_LEFT_SQUARE_BRACKET 0x5B
#define FL_URL_INTERNAL_CHARACTER_BACKSLASH 0x5C
#define FL_URL_INTERNAL_CHARACTER_RIGHT_SQUARE_BRACKET 0x5D
#define FL_URL_INTERNAL_CHARACTER_CIRCUMFLEX_ACCENT 0x5E
#define FL_URL_INTERNAL_CHARACTER_GRAVE_ACCENT 0x60
#define FL_URL_INTERNAL_CHARACTER_SMALL_X 0x78
#define FL_URL_INTERNAL_CHARACTER_LEFT_CURLY_BRACKET 0x7B
#define FL_URL_INTERNAL_CHARACTER_VERTICAL_LINE 0x7C
#define FL_URL_INTERNAL_CHARACTER_RIGHT_CURLY_BRACKET 0x7D
#define FL_URL_INTERNAL_CHARACTER_TILDE 0x7E
#define FL_URL_INTERNAL_CHARACTER_DELETE 0x7F

// The last C0 control character. The C0 control characters are U+0000 through this one.
#define FL_URL_INTERNAL_LAST_C0_CONTROL 0x1F

// Value that the functions reading characters return when there are no more characters to read. It
// differs from every byte value.
#define FL_URL_INTERNAL_END_OF_INPUT (-1)

// Marks a position that has not been set, such as the beginning of an empty buffer.
#define FL_URL_INTERNAL_NO_POSITION SIZE_MAX

// Difference between the value of an uppercase ASCII letter and the value of its lowercase form.
#define FL_URL_INTERNAL_ASCII_CASE_DIFFERENCE 0x20

// Bases of the numbers of URLs: decimal ports and IPv4 address parts, octal and hexadecimal IPv4
// address parts, and the hexadecimal digits of percent-encoded octets and IPv6 address pieces.
#define FL_URL_INTERNAL_DECIMAL_BASE 10
#define FL_URL_INTERNAL_OCTAL_BASE 8
#define FL_URL_INTERNAL_HEXADECIMAL_BASE 16

// Number of bits in one hexadecimal digit, and the mask of the bits of the last digit.
#define FL_URL_INTERNAL_HEXADECIMAL_DIGIT_BITS 4
#define FL_URL_INTERNAL_HEXADECIMAL_DIGIT_MASK 0x0F

// Number of bits in a byte, and the mask of the bits of the lowest byte.
#define FL_URL_INTERNAL_BYTE_BITS 8
#define FL_URL_INTERNAL_BYTE_MASK 0xFF

// Largest value of a port.
#define FL_URL_INTERNAL_MAX_PORT UINT16_MAX

// Largest number of parts of an IPv4 address, and the largest value of a part that is not the last
// one.
#define FL_URL_INTERNAL_IPV4_PART_COUNT 4
#define FL_URL_INTERNAL_MAX_IPV4_PART UINT8_MAX

// Number of bytes of an IPv4 address.
#define FL_URL_INTERNAL_IPV4_ADDRESS_SIZE 4

// Value that the numbers of IPv4 address parts are limited to while they are accumulated. It is larger
// than every value that an IPv4 address part may have, so a limited number is rejected like the
// number it stands for, and it keeps the accumulation from overflowing.
#define FL_URL_INTERNAL_IPV4_NUMBER_LIMIT ((uint64_t)UINT32_MAX + 1)

// Number of 16-bit pieces of an IPv6 address, the largest number of hexadecimal digits of one piece,
// the number of the last piece before which an embedded IPv4 address may begin, and the numbers of
// parts of an embedded IPv4 address after which a piece is complete.
#define FL_URL_INTERNAL_IPV6_PIECE_COUNT 8
#define FL_URL_INTERNAL_MAX_IPV6_PIECE_DIGITS 4
#define FL_URL_INTERNAL_LAST_IPV6_PIECE_BEFORE_IPV4 6
#define FL_URL_INTERNAL_IPV6_EMBEDDED_IPV4_HALF_PARTS 2

// Byte values from this one up are not ASCII, and are parts of UTF-8 sequences.
#define FL_URL_INTERNAL_ASCII_LIMIT 0x80

// The bits that tell a UTF-8 continuation byte, their value in a continuation byte, the bits of the
// code point that a continuation byte holds, and the number of those bits.
#define FL_URL_INTERNAL_UTF8_CONTINUATION_TAG_MASK 0xC0
#define FL_URL_INTERNAL_UTF8_CONTINUATION_TAG 0x80
#define FL_URL_INTERNAL_UTF8_CONTINUATION_PAYLOAD_MASK 0x3F
#define FL_URL_INTERNAL_UTF8_CONTINUATION_PAYLOAD_BITS 6

// The range of the continuation bytes of UTF-8, and the first bytes of the sequences of two, three
// and four bytes, as the UTF-8 decoder of the WHATWG Encoding Standard uses them. The first bytes
// E0, ED, F0 and F4 narrow the range of the continuation byte that follows them.
#define FL_URL_INTERNAL_UTF8_FIRST_CONTINUATION_BYTE 0x80
#define FL_URL_INTERNAL_UTF8_LAST_CONTINUATION_BYTE 0xBF
#define FL_URL_INTERNAL_UTF8_FIRST_TWO_BYTE_LEAD 0xC2
#define FL_URL_INTERNAL_UTF8_LAST_TWO_BYTE_LEAD 0xDF
#define FL_URL_INTERNAL_UTF8_FIRST_THREE_BYTE_LEAD 0xE0
#define FL_URL_INTERNAL_UTF8_SURROGATE_THREE_BYTE_LEAD 0xED
#define FL_URL_INTERNAL_UTF8_LAST_THREE_BYTE_LEAD 0xEF
#define FL_URL_INTERNAL_UTF8_FIRST_FOUR_BYTE_LEAD 0xF0
#define FL_URL_INTERNAL_UTF8_LAST_FOUR_BYTE_LEAD 0xF4
#define FL_URL_INTERNAL_UTF8_E0_FIRST_CONTINUATION_BYTE 0xA0
#define FL_URL_INTERNAL_UTF8_ED_LAST_CONTINUATION_BYTE 0x9F
#define FL_URL_INTERNAL_UTF8_F0_FIRST_CONTINUATION_BYTE 0x90
#define FL_URL_INTERNAL_UTF8_F4_LAST_CONTINUATION_BYTE 0x8F

// Largest number of bytes of a UTF-8 sequence.
#define FL_URL_INTERNAL_UTF8_MAX_SEQUENCE_LENGTH 4

// Largest code point of Unicode, and the range of the surrogate code points, which are not
// characters.
#define FL_URL_INTERNAL_MAX_CODE_POINT 0x10FFFF
#define FL_URL_INTERNAL_FIRST_SURROGATE 0xD800
#define FL_URL_INTERNAL_LAST_SURROGATE 0xDFFF

// Number of times the state machine may run per character of the input, a bound that it never
// reaches. Each character is run at most once in every state, and the input is scanned at most
// three times: once for a scheme, once more from its beginning when it has none, and once more from
// the beginning of the host when the authority holds credentials.
#define FL_URL_INTERNAL_MAX_RUNS_PER_CHARACTER (3 * FL_URL_INTERNAL_STATE_COUNT)

// Alignment of the structures of a parsed URL. The structures hold only size_t values, pointers and
// smaller integers, whose alignment never exceeds the size of size_t.
#define FL_URL_INTERNAL_PARSED_URL_ALIGNMENT sizeof(size_t)

// Fails to compile when the condition is false, by declaring an array type of negative size.
#define FL_URL_INTERNAL_STATIC_ASSERT(condition, name) typedef char name[(condition) ? 1 : -1]

// The layout of a parsed URL places the table of path segments directly after the FlParsedUrl
// structure, the table of query parameters after it and the strings after that, so each of them is
// aligned when the one before it ends on a multiple of the alignment.
FL_URL_INTERNAL_STATIC_ASSERT(sizeof(void*) == sizeof(size_t), FlUrlInternalPointerSizeCheck);
FL_URL_INTERNAL_STATIC_ASSERT((sizeof(FlParsedUrl) % FL_URL_INTERNAL_PARSED_URL_ALIGNMENT) == 0, FlUrlInternalParsedUrlSizeCheck);
FL_URL_INTERNAL_STATIC_ASSERT((sizeof(FlParsedUrlPathSegment) % FL_URL_INTERNAL_PARSED_URL_ALIGNMENT) == 0, FlUrlInternalPathSegmentSizeCheck);
FL_URL_INTERNAL_STATIC_ASSERT((sizeof(FlParsedUrlQueryParameter) % FL_URL_INTERNAL_PARSED_URL_ALIGNMENT) == 0, FlUrlInternalQueryParameterSizeCheck);

// The binary form of the host has room for an IPv6 address.
FL_URL_INTERNAL_STATIC_ASSERT(FL_URL_HOST_ADDRESS_SIZE == FL_URL_INTERNAL_IPV6_PIECE_COUNT * 2, FlUrlInternalHostAddressSizeCheck);

// The digits of percent-encoded octets, which the WHATWG URL Standard writes in uppercase, and the
// digits of IPv6 address pieces, which it writes in lowercase.
static const char FL_URL_INTERNAL_UPPERCASE_HEXADECIMAL_DIGITS[] = "0123456789ABCDEF";
static const char FL_URL_INTERNAL_LOWERCASE_HEXADECIMAL_DIGITS[] = "0123456789abcdef";

// The UTF-8 encoding of U+FFFD REPLACEMENT CHARACTER, which replaces invalid UTF-8 sequences in
// decoded query parameters.
static const uint8_t FL_URL_INTERNAL_REPLACEMENT_CHARACTER[] = { 0xEF, 0xBF, 0xBD };

// The host that a "file" URL has an empty host in place of.
static const char FL_URL_INTERNAL_LOCALHOST[] = "localhost";

// The dot segments of a path, as they are compared in lowercase.
static const char FL_URL_INTERNAL_SINGLE_DOT_SEGMENT[] = ".";
static const char FL_URL_INTERNAL_ENCODED_SINGLE_DOT_SEGMENT[] = "%2e";
static const char FL_URL_INTERNAL_DOUBLE_DOT_SEGMENT[] = "..";
static const char FL_URL_INTERNAL_FIRST_HALF_ENCODED_DOUBLE_DOT_SEGMENT[] = "%2e.";
static const char FL_URL_INTERNAL_SECOND_HALF_ENCODED_DOUBLE_DOT_SEGMENT[] = ".%2e";
static const char FL_URL_INTERNAL_ENCODED_DOUBLE_DOT_SEGMENT[] = "%2e%2e";

// The input that an empty URL given as a NULL pointer is parsed from, so that no offset is ever
// added to a NULL pointer.
static const uint8_t FL_URL_INTERNAL_EMPTY_URL[1] = { 0 };

// One form of a well-formed UTF-8 sequence: the range of its first byte, the bits of the code point
// that the first byte holds, the length of the sequence, and the smallest code point that the
// sequence may encode, below which the encoding would not be the shortest one.
typedef struct
{
	uint8_t firstLeadByte;
	uint8_t lastLeadByte;
	uint8_t leadPayloadMask;
	uint8_t sequenceLength;
	uint32_t smallestCodePoint;
} FlUrlInternalUtf8SequenceForm;

// The forms of the UTF-8 sequences of two, three and four bytes. The first bytes 0xC0 and 0xC1 only
// begin encodings that are not the shortest ones, and the first bytes from 0xF5 up only begin
// encodings of values above U+10FFFF, so they are not part of any form.
static const FlUrlInternalUtf8SequenceForm FL_URL_INTERNAL_UTF8_SEQUENCE_FORMS[] =
{
	{ FL_URL_INTERNAL_UTF8_FIRST_TWO_BYTE_LEAD, FL_URL_INTERNAL_UTF8_LAST_TWO_BYTE_LEAD, 0x1F, 2, 0x80 },
	{ FL_URL_INTERNAL_UTF8_FIRST_THREE_BYTE_LEAD, FL_URL_INTERNAL_UTF8_LAST_THREE_BYTE_LEAD, 0x0F, 3, 0x800 },
	{ FL_URL_INTERNAL_UTF8_FIRST_FOUR_BYTE_LEAD, FL_URL_INTERNAL_UTF8_LAST_FOUR_BYTE_LEAD, 0x07, 4, 0x10000 }
};

// A special scheme of the WHATWG URL Standard: its name in lowercase, whether it is "file", and its
// default port, when it has one.
typedef struct
{
	const char* name;
	size_t nameLength;
	uint32_t isFile;
	uint32_t hasDefaultPort;
	uint16_t defaultPort;
} FlUrlInternalSpecialScheme;

// The special schemes of the WHATWG URL Standard and their default ports.
static const FlUrlInternalSpecialScheme FL_URL_INTERNAL_SPECIAL_SCHEMES[] =
{
	{ "ftp", 3, 0, 1, 21 },
	{ "file", 4, 1, 0, 0 },
	{ "http", 4, 0, 1, 80 },
	{ "https", 5, 0, 1, 443 },
	{ "ws", 2, 0, 1, 80 },
	{ "wss", 3, 0, 1, 443 }
};

/*
	A range of the URL or of the base URL, from which a string of the parsed URL is made. The range is
	the bytes of text from begin up to end, without the tabs, line feeds and carriage returns among
	them.

	text is NULL, and begin and end are zero, for a component that is null, such as the query of a URL
	without a question mark. A range of zero bytes with a text is an empty string.

	isWindowsDriveLetter is non-zero for a path segment that is a Windows drive letter whose second
	character the standard replaces with a colon. Reading the range gives the colon.
*/
typedef struct
{
	const uint8_t* text;
	size_t begin;
	size_t end;
	uint32_t isWindowsDriveLetter;
} FlUrlInternalRange;

/*
	The URL record of the WHATWG URL Standard, with its components as ranges.

	specialScheme is NULL when the scheme is not special. username and password are empty when their
	text is NULL, because the standard has no null username or password. host is used only for a host
	of the type FL_URL_HOST_TYPE_DOMAIN or FL_URL_HOST_TYPE_OPAQUE, and hostAddress only for an IPv4 or
	IPv6 host. opaquePath is used only when hasOpaquePath is non-zero, and the path segments only when it
	is zero.
*/
typedef struct
{
	FlUrlInternalRange scheme;
	const FlUrlInternalSpecialScheme* specialScheme;
	FlUrlInternalRange username;
	FlUrlInternalRange password;
	FlUrlHostType hostType;
	FlUrlInternalRange host;
	uint8_t hostAddress[FL_URL_HOST_ADDRESS_SIZE];
	uint32_t hasPort;
	uint16_t port;
	uint32_t hasOpaquePath;
	FlUrlInternalRange opaquePath;
	size_t pathSegmentCount;
	FlUrlInternalRange pathSegments[FL_URL_MAX_PATH_SEGMENT_COUNT];
	FlUrlInternalRange query;
	FlUrlInternalRange fragment;
} FlUrlInternalRecord;

// Reads the characters of a range one by one. index is the number of characters read so far.
typedef struct
{
	const uint8_t* text;
	size_t position;
	size_t end;
	size_t index;
	uint32_t isWindowsDriveLetter;
} FlUrlInternalRangeReader;

// The states of the basic URL parser of the WHATWG URL Standard, which this file names as the
// standard does.
typedef enum
{
	FL_URL_INTERNAL_STATE_SCHEME_START = 0,
	FL_URL_INTERNAL_STATE_SCHEME,
	FL_URL_INTERNAL_STATE_NO_SCHEME,
	FL_URL_INTERNAL_STATE_SPECIAL_RELATIVE_OR_AUTHORITY,
	FL_URL_INTERNAL_STATE_PATH_OR_AUTHORITY,
	FL_URL_INTERNAL_STATE_RELATIVE,
	FL_URL_INTERNAL_STATE_RELATIVE_SLASH,
	FL_URL_INTERNAL_STATE_SPECIAL_AUTHORITY_SLASHES,
	FL_URL_INTERNAL_STATE_SPECIAL_AUTHORITY_IGNORE_SLASHES,
	FL_URL_INTERNAL_STATE_AUTHORITY,
	FL_URL_INTERNAL_STATE_HOST,
	FL_URL_INTERNAL_STATE_PORT,
	FL_URL_INTERNAL_STATE_FILE,
	FL_URL_INTERNAL_STATE_FILE_SLASH,
	FL_URL_INTERNAL_STATE_FILE_HOST,
	FL_URL_INTERNAL_STATE_PATH_START,
	FL_URL_INTERNAL_STATE_PATH,
	FL_URL_INTERNAL_STATE_OPAQUE_PATH,
	FL_URL_INTERNAL_STATE_QUERY,
	FL_URL_INTERNAL_STATE_FRAGMENT,
	FL_URL_INTERNAL_STATE_COUNT
} FlUrlInternalState;

// The percent-encode sets of the WHATWG URL Standard that the components are encoded with.
typedef enum
{
	FL_URL_INTERNAL_ENCODE_SET_C0_CONTROL = 0,
	FL_URL_INTERNAL_ENCODE_SET_FRAGMENT,
	FL_URL_INTERNAL_ENCODE_SET_QUERY,
	FL_URL_INTERNAL_ENCODE_SET_SPECIAL_QUERY,
	FL_URL_INTERNAL_ENCODE_SET_PATH,
	FL_URL_INTERNAL_ENCODE_SET_USERINFO
} FlUrlInternalEncodeSet;

// Where the strings of a parsed URL are written to. strings is NULL when the strings are only
// measured. offset is the size of the strings written or measured so far. Bytes at or beyond capacity
// are counted but never written.
typedef struct
{
	char* strings;
	size_t offset;
	size_t capacity;
} FlUrlInternalStringWriter;

// The sizes of a parsed URL that the measuring walk found, which decide where its parts lie.
typedef struct
{
	size_t pathSegmentCount;
	size_t queryParameterCount;
	size_t stringsSize;
} FlUrlInternalLayout;

// ---------------------------------------------------------------------------
// Characters
// ---------------------------------------------------------------------------

// Returns a non-zero value when the character is an ASCII letter.
static int FlUrlInternalIsAsciiLetter(_In_ int character)
{
	return (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z');
}

// Returns a non-zero value when the character is a decimal digit.
static int FlUrlInternalIsDecimalDigit(_In_ int character)
{
	return character >= '0' && character <= '9';
}

// Returns a non-zero value when the character is a hexadecimal digit of either letter case.
static int FlUrlInternalIsHexadecimalDigit(_In_ int character)
{
	return (character >= '0' && character <= '9') || (character >= 'A' && character <= 'F') || (character >= 'a' && character <= 'f');
}

// Returns the value of a hexadecimal digit. The character must be a hexadecimal digit.
static uint32_t FlUrlInternalHexadecimalDigitValue(_In_ int character)
{
	assert(FlUrlInternalIsHexadecimalDigit(character));
	if (character >= '0' && character <= '9')
	{
		return (uint32_t)(character - '0');
	}
	if (character >= 'A' && character <= 'F')
	{
		return (uint32_t)(character - ('A' - 0x0A));
	}
	return (uint32_t)(character - ('a' - 0x0A));
}

// Returns the value of a character as a digit of the base, or the base itself when the character is
// not such a digit. The base is 8, 10 or 16.
static uint32_t FlUrlInternalDigitValue(_In_ int character, _In_ uint32_t base)
{
	assert(base == FL_URL_INTERNAL_OCTAL_BASE || base == FL_URL_INTERNAL_DECIMAL_BASE || base == FL_URL_INTERNAL_HEXADECIMAL_BASE);
	if (!FlUrlInternalIsHexadecimalDigit(character))
	{
		return base;
	}
	uint32_t value = FlUrlInternalHexadecimalDigitValue(character);
	return (value < base) ? value : base;
}

// Returns an ASCII letter in lowercase, and any other character as it is.
static int FlUrlInternalToAsciiLowercase(_In_ int character)
{
	return (character >= 'A' && character <= 'Z') ? (character + FL_URL_INTERNAL_ASCII_CASE_DIFFERENCE) : character;
}

// Returns a non-zero value when the byte is a tab, a line feed or a carriage return, which the
// standard removes from the input.
static int FlUrlInternalIsTabOrNewline(_In_ uint8_t character)
{
	return character == FL_URL_INTERNAL_CHARACTER_TAB || character == FL_URL_INTERNAL_CHARACTER_LINE_FEED || character == FL_URL_INTERNAL_CHARACTER_CARRIAGE_RETURN;
}

// Returns a non-zero value when the character is a forbidden host code point of the standard.
static int FlUrlInternalIsForbiddenHostCodePoint(_In_ int character)
{
	return character == 0 ||
		character == FL_URL_INTERNAL_CHARACTER_TAB ||
		character == FL_URL_INTERNAL_CHARACTER_LINE_FEED ||
		character == FL_URL_INTERNAL_CHARACTER_CARRIAGE_RETURN ||
		character == FL_URL_INTERNAL_CHARACTER_SPACE ||
		character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN ||
		character == FL_URL_INTERNAL_CHARACTER_SLASH ||
		character == FL_URL_INTERNAL_CHARACTER_COLON ||
		character == FL_URL_INTERNAL_CHARACTER_LESS_THAN_SIGN ||
		character == FL_URL_INTERNAL_CHARACTER_GREATER_THAN_SIGN ||
		character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK ||
		character == FL_URL_INTERNAL_CHARACTER_COMMERCIAL_AT ||
		character == FL_URL_INTERNAL_CHARACTER_LEFT_SQUARE_BRACKET ||
		character == FL_URL_INTERNAL_CHARACTER_BACKSLASH ||
		character == FL_URL_INTERNAL_CHARACTER_RIGHT_SQUARE_BRACKET ||
		character == FL_URL_INTERNAL_CHARACTER_CIRCUMFLEX_ACCENT ||
		character == FL_URL_INTERNAL_CHARACTER_VERTICAL_LINE;
}

// Returns a non-zero value when the character is a forbidden domain code point of the standard: a
// forbidden host code point, a C0 control character, a percent sign or a delete character.
static int FlUrlInternalIsForbiddenDomainCodePoint(_In_ int character)
{
	return FlUrlInternalIsForbiddenHostCodePoint(character) ||
		(character >= 0 && character <= FL_URL_INTERNAL_LAST_C0_CONTROL) ||
		character == FL_URL_INTERNAL_CHARACTER_PERCENT_SIGN ||
		character == FL_URL_INTERNAL_CHARACTER_DELETE;
}

// Returns a non-zero value when the character is in the query percent-encode set, without the C0
// control percent-encode set that every set holds.
static int FlUrlInternalIsInQueryEncodeSet(_In_ uint8_t character)
{
	return character == FL_URL_INTERNAL_CHARACTER_SPACE ||
		character == FL_URL_INTERNAL_CHARACTER_QUOTATION_MARK ||
		character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN ||
		character == FL_URL_INTERNAL_CHARACTER_LESS_THAN_SIGN ||
		character == FL_URL_INTERNAL_CHARACTER_GREATER_THAN_SIGN;
}

// Returns a non-zero value when the character is in the path percent-encode set, without the C0
// control percent-encode set.
static int FlUrlInternalIsInPathEncodeSet(_In_ uint8_t character)
{
	return FlUrlInternalIsInQueryEncodeSet(character) ||
		character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK ||
		character == FL_URL_INTERNAL_CHARACTER_CIRCUMFLEX_ACCENT ||
		character == FL_URL_INTERNAL_CHARACTER_GRAVE_ACCENT ||
		character == FL_URL_INTERNAL_CHARACTER_LEFT_CURLY_BRACKET ||
		character == FL_URL_INTERNAL_CHARACTER_RIGHT_CURLY_BRACKET;
}

// Returns a non-zero value when the character is in the userinfo percent-encode set, without the C0
// control percent-encode set.
static int FlUrlInternalIsInUserinfoEncodeSet(_In_ uint8_t character)
{
	return FlUrlInternalIsInPathEncodeSet(character) ||
		character == FL_URL_INTERNAL_CHARACTER_SLASH ||
		character == FL_URL_INTERNAL_CHARACTER_COLON ||
		character == FL_URL_INTERNAL_CHARACTER_SEMICOLON ||
		character == FL_URL_INTERNAL_CHARACTER_EQUALS_SIGN ||
		character == FL_URL_INTERNAL_CHARACTER_COMMERCIAL_AT ||
		(character >= FL_URL_INTERNAL_CHARACTER_LEFT_SQUARE_BRACKET && character <= FL_URL_INTERNAL_CHARACTER_RIGHT_SQUARE_BRACKET) ||
		character == FL_URL_INTERNAL_CHARACTER_VERTICAL_LINE;
}

// Returns a non-zero value when the byte is in the percent-encode set. Every set holds the C0 control
// percent-encode set, which is the C0 control characters and every byte above the tilde, which
// includes every byte of a UTF-8 sequence.
static int FlUrlInternalIsInEncodeSet(_In_ uint8_t character, _In_ FlUrlInternalEncodeSet encodeSet)
{
	if (character <= FL_URL_INTERNAL_LAST_C0_CONTROL || character > FL_URL_INTERNAL_CHARACTER_TILDE)
	{
		return 1;
	}
	int isInSet = 1;
	switch (encodeSet)
	{
		case FL_URL_INTERNAL_ENCODE_SET_C0_CONTROL:
			isInSet = 0;
			break;
		case FL_URL_INTERNAL_ENCODE_SET_FRAGMENT:
			isInSet = character == FL_URL_INTERNAL_CHARACTER_SPACE ||
				character == FL_URL_INTERNAL_CHARACTER_QUOTATION_MARK ||
				character == FL_URL_INTERNAL_CHARACTER_LESS_THAN_SIGN ||
				character == FL_URL_INTERNAL_CHARACTER_GREATER_THAN_SIGN ||
				character == FL_URL_INTERNAL_CHARACTER_GRAVE_ACCENT;
			break;
		case FL_URL_INTERNAL_ENCODE_SET_QUERY:
			isInSet = FlUrlInternalIsInQueryEncodeSet(character);
			break;
		case FL_URL_INTERNAL_ENCODE_SET_SPECIAL_QUERY:
			isInSet = FlUrlInternalIsInQueryEncodeSet(character) || character == FL_URL_INTERNAL_CHARACTER_APOSTROPHE;
			break;
		case FL_URL_INTERNAL_ENCODE_SET_PATH:
			isInSet = FlUrlInternalIsInPathEncodeSet(character);
			break;
		case FL_URL_INTERNAL_ENCODE_SET_USERINFO:
			isInSet = FlUrlInternalIsInUserinfoEncodeSet(character);
			break;
		default:
			FL_URL_INTERNAL_UNREACHABLE();
	}
	return isInSet;
}

/*
	Decodes the well-formed UTF-8 sequence at the beginning of the text and returns its length in
	bytes.

	Returns zero when the text does not begin with a well-formed UTF-8 sequence: when the first byte can
	not begin a sequence, when a byte that must be a continuation byte is not one or is beyond the end
	of the text, or when the sequence is not the shortest encoding of its value, encodes a surrogate or
	encodes a value above U+10FFFF. The first byte must not be an ASCII character.
*/
static size_t FlUrlInternalGetUtf8SequenceLength(_In_ size_t textLength, _In_reads_(textLength) const uint8_t* text)
{
	assert(textLength != 0 && text[0] >= FL_URL_INTERNAL_ASCII_LIMIT);

	uint8_t leadByte = text[0];
	const FlUrlInternalUtf8SequenceForm* form = NULL;
	for (size_t n = sizeof(FL_URL_INTERNAL_UTF8_SEQUENCE_FORMS) / sizeof(FL_URL_INTERNAL_UTF8_SEQUENCE_FORMS[0]), i = 0; i < n; i++)
	{
		if (leadByte >= FL_URL_INTERNAL_UTF8_SEQUENCE_FORMS[i].firstLeadByte && leadByte <= FL_URL_INTERNAL_UTF8_SEQUENCE_FORMS[i].lastLeadByte)
		{
			form = &FL_URL_INTERNAL_UTF8_SEQUENCE_FORMS[i];
			break;
		}
	}
	if (form == NULL || textLength < (size_t)form->sequenceLength)
	{
		return 0;
	}

	size_t sequenceLength = (size_t)form->sequenceLength;
	uint32_t smallestValue = form->smallestCodePoint;
	uint32_t value = (uint32_t)(leadByte & form->leadPayloadMask);
	for (size_t byteIndex = 1; byteIndex != sequenceLength; ++byteIndex)
	{
		if ((text[byteIndex] & FL_URL_INTERNAL_UTF8_CONTINUATION_TAG_MASK) != FL_URL_INTERNAL_UTF8_CONTINUATION_TAG)
		{
			return 0;
		}
		value = (value << FL_URL_INTERNAL_UTF8_CONTINUATION_PAYLOAD_BITS) | (uint32_t)(text[byteIndex] & FL_URL_INTERNAL_UTF8_CONTINUATION_PAYLOAD_MASK);
	}

	if (value < smallestValue || value > FL_URL_INTERNAL_MAX_CODE_POINT || (value >= FL_URL_INTERNAL_FIRST_SURROGATE && value <= FL_URL_INTERNAL_LAST_SURROGATE))
	{
		return 0;
	}
	return sequenceLength;
}

// Returns a non-zero value when the text is valid UTF-8, made of well-formed sequences only.
static int FlUrlInternalIsValidUtf8(_In_ size_t textLength, _In_reads_(textLength) const uint8_t* text)
{
	size_t offset = 0;
	while (offset != textLength)
	{
		if (text[offset] < FL_URL_INTERNAL_ASCII_LIMIT)
		{
			++offset;
		}
		else
		{
			size_t sequenceLength = FlUrlInternalGetUtf8SequenceLength(textLength - offset, text + offset);
			if (sequenceLength == 0)
			{
				return 0;
			}
			offset += sequenceLength;
		}
	}
	return 1;
}

// ---------------------------------------------------------------------------
// Reading the input and ranges of it
// ---------------------------------------------------------------------------

// Returns the first position at or after position that does not hold a tab, a line feed or a
// carriage return, or end when there is none before end.
static size_t FlUrlInternalSkipTabsAndNewlines(_In_reads_(end) const uint8_t* text, _In_ size_t position, _In_ size_t end)
{
	while (position < end && FlUrlInternalIsTabOrNewline(text[position]))
	{
		++position;
	}
	return position;
}

// Returns the position of the character after the one at position, which must be before end.
static size_t FlUrlInternalGetNextPosition(_In_reads_(end) const uint8_t* text, _In_ size_t position, _In_ size_t end)
{
	assert(position < end);
	return FlUrlInternalSkipTabsAndNewlines(text, position + 1, end);
}

// Returns the character at position, or FL_URL_INTERNAL_END_OF_INPUT when position is end.
static int FlUrlInternalGetCharacter(_In_reads_(end) const uint8_t* text, _In_ size_t position, _In_ size_t end)
{
	return (position < end) ? (int)text[position] : FL_URL_INTERNAL_END_OF_INPUT;
}

// Returns the character that is distance characters after the one at position, or
// FL_URL_INTERNAL_END_OF_INPUT when there is none.
static int FlUrlInternalPeekCharacter(_In_reads_(end) const uint8_t* text, _In_ size_t position, _In_ size_t end, _In_ size_t distance)
{
	for (size_t i = 0; i != distance; ++i)
	{
		if (position >= end)
		{
			return FL_URL_INTERNAL_END_OF_INPUT;
		}
		position = FlUrlInternalGetNextPosition(text, position, end);
	}
	return FlUrlInternalGetCharacter(text, position, end);
}

// Returns the range of the text from begin up to end.
static FlUrlInternalRange FlUrlInternalMakeRange(_In_ const uint8_t* text, _In_ size_t begin, _In_ size_t end)
{
	FlUrlInternalRange range;
	range.text = text;
	range.begin = begin;
	range.end = end;
	range.isWindowsDriveLetter = 0;
	return range;
}

// Returns the range of a null component.
static FlUrlInternalRange FlUrlInternalMakeNullRange(void)
{
	FlUrlInternalRange range;
	range.text = NULL;
	range.begin = 0;
	range.end = 0;
	range.isWindowsDriveLetter = 0;
	return range;
}

// Returns the range of a buffer of the state machine, which holds the characters from bufferBegin up
// to the current position, or is empty when bufferBegin is FL_URL_INTERNAL_NO_POSITION.
static FlUrlInternalRange FlUrlInternalGetBufferRange(_In_ const uint8_t* text, _In_ size_t bufferBegin, _In_ size_t position)
{
	return FlUrlInternalMakeRange(text, (bufferBegin != FL_URL_INTERNAL_NO_POSITION) ? bufferBegin : position, position);
}

// Appends the character at position to a buffer of the state machine. The buffer holds every
// character from the first one appended to it up to the current one, so only the first one is
// recorded.
static void FlUrlInternalAppendToBuffer(_Inout_ size_t* bufferBegin, _In_ size_t position)
{
	if (*bufferBegin == FL_URL_INTERNAL_NO_POSITION)
	{
		*bufferBegin = position;
	}
}

// Prepares a reader that reads the characters of a range from its beginning.
static void FlUrlInternalOpenRange(_In_ const FlUrlInternalRange* range, _Out_ FlUrlInternalRangeReader* reader)
{
	reader->text = range->text;
	reader->end = range->end;
	reader->position = (range->text != NULL) ? FlUrlInternalSkipTabsAndNewlines(range->text, range->begin, range->end) : range->end;
	reader->index = 0;
	reader->isWindowsDriveLetter = range->isWindowsDriveLetter;
}

// Reads the next character of a range, or returns FL_URL_INTERNAL_END_OF_INPUT when there is none. The
// second character of a Windows drive letter is read as a colon.
static int FlUrlInternalReadCharacter(_Inout_ FlUrlInternalRangeReader* reader)
{
	if (reader->position >= reader->end)
	{
		return FL_URL_INTERNAL_END_OF_INPUT;
	}
	int character = (int)reader->text[reader->position];
	if (reader->index == 1 && reader->isWindowsDriveLetter)
	{
		character = FL_URL_INTERNAL_CHARACTER_COLON;
	}
	++reader->index;
	reader->position = FlUrlInternalGetNextPosition(reader->text, reader->position, reader->end);
	return character;
}

/*
	Reads the next byte of a range with its percent-encoded octets decoded, or returns
	FL_URL_INTERNAL_END_OF_INPUT when there is none. A percent sign that is not followed by two
	hexadecimal digits is read as itself, as the percent-decoding of the standard does. When
	isPlusSpace is non-zero, a plus sign is read as a space, as the application/x-www-form-urlencoded
	parser does before it decodes the percent-encoded octets.
*/
static int FlUrlInternalReadDecodedByte(_Inout_ FlUrlInternalRangeReader* reader, _In_ int isPlusSpace)
{
	int character = FlUrlInternalReadCharacter(reader);
	if (isPlusSpace && character == FL_URL_INTERNAL_CHARACTER_PLUS_SIGN)
	{
		return FL_URL_INTERNAL_CHARACTER_SPACE;
	}
	if (character == FL_URL_INTERNAL_CHARACTER_PERCENT_SIGN)
	{
		FlUrlInternalRangeReader lookahead = *reader;
		int highDigit = FlUrlInternalReadCharacter(&lookahead);
		int lowDigit = FlUrlInternalReadCharacter(&lookahead);
		if (FlUrlInternalIsHexadecimalDigit(highDigit) && FlUrlInternalIsHexadecimalDigit(lowDigit))
		{
			*reader = lookahead;
			return (int)((FlUrlInternalHexadecimalDigitValue(highDigit) << FL_URL_INTERNAL_HEXADECIMAL_DIGIT_BITS) | FlUrlInternalHexadecimalDigitValue(lowDigit));
		}
	}
	return character;
}

// Returns a non-zero value when the characters of the range, converted to lowercase, are the
// lowercase text. When isPercentDecoded is non-zero, the range is percent-decoded first.
static int FlUrlInternalIsRangeEqual(_In_ const FlUrlInternalRange* range, _In_ int isPercentDecoded, _In_ size_t textLength, _In_reads_(textLength) const char* lowercaseText)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(range, &reader);
	for (size_t i = 0; i != textLength; ++i)
	{
		int character = isPercentDecoded ? FlUrlInternalReadDecodedByte(&reader, 0) : FlUrlInternalReadCharacter(&reader);
		if (character == FL_URL_INTERNAL_END_OF_INPUT || FlUrlInternalToAsciiLowercase(character) != (int)(uint8_t)lowercaseText[i])
		{
			return 0;
		}
	}
	return FlUrlInternalReadCharacter(&reader) == FL_URL_INTERNAL_END_OF_INPUT;
}

// Returns a non-zero value when the range is a single-dot URL path segment: "." or "%2e" in either
// letter case.
static int FlUrlInternalIsSingleDotSegment(_In_ const FlUrlInternalRange* range)
{
	return FlUrlInternalIsRangeEqual(range, 0, sizeof(FL_URL_INTERNAL_SINGLE_DOT_SEGMENT) - 1, FL_URL_INTERNAL_SINGLE_DOT_SEGMENT) ||
		FlUrlInternalIsRangeEqual(range, 0, sizeof(FL_URL_INTERNAL_ENCODED_SINGLE_DOT_SEGMENT) - 1, FL_URL_INTERNAL_ENCODED_SINGLE_DOT_SEGMENT);
}

// Returns a non-zero value when the range is a double-dot URL path segment: "..", ".%2e", "%2e." or
// "%2e%2e" in either letter case.
static int FlUrlInternalIsDoubleDotSegment(_In_ const FlUrlInternalRange* range)
{
	return FlUrlInternalIsRangeEqual(range, 0, sizeof(FL_URL_INTERNAL_DOUBLE_DOT_SEGMENT) - 1, FL_URL_INTERNAL_DOUBLE_DOT_SEGMENT) ||
		FlUrlInternalIsRangeEqual(range, 0, sizeof(FL_URL_INTERNAL_FIRST_HALF_ENCODED_DOUBLE_DOT_SEGMENT) - 1, FL_URL_INTERNAL_FIRST_HALF_ENCODED_DOUBLE_DOT_SEGMENT) ||
		FlUrlInternalIsRangeEqual(range, 0, sizeof(FL_URL_INTERNAL_SECOND_HALF_ENCODED_DOUBLE_DOT_SEGMENT) - 1, FL_URL_INTERNAL_SECOND_HALF_ENCODED_DOUBLE_DOT_SEGMENT) ||
		FlUrlInternalIsRangeEqual(range, 0, sizeof(FL_URL_INTERNAL_ENCODED_DOUBLE_DOT_SEGMENT) - 1, FL_URL_INTERNAL_ENCODED_DOUBLE_DOT_SEGMENT);
}

// Returns a non-zero value when the range is a Windows drive letter: a letter followed by a colon or,
// unless isNormalizedOnly is non-zero, by a vertical line.
static int FlUrlInternalIsWindowsDriveLetter(_In_ const FlUrlInternalRange* range, _In_ int isNormalizedOnly)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(range, &reader);
	int letter = FlUrlInternalReadCharacter(&reader);
	int separator = FlUrlInternalReadCharacter(&reader);
	return FlUrlInternalIsAsciiLetter(letter) &&
		(separator == FL_URL_INTERNAL_CHARACTER_COLON || (!isNormalizedOnly && separator == FL_URL_INTERNAL_CHARACTER_VERTICAL_LINE)) &&
		FlUrlInternalReadCharacter(&reader) == FL_URL_INTERNAL_END_OF_INPUT;
}

// Returns a non-zero value when the input from position to its end starts with a Windows drive letter:
// a Windows drive letter that is followed by nothing, a slash, a backslash, a question mark or a number
// sign.
static int FlUrlInternalStartsWithWindowsDriveLetter(_In_reads_(end) const uint8_t* text, _In_ size_t position, _In_ size_t end)
{
	int letter = FlUrlInternalGetCharacter(text, position, end);
	int separator = FlUrlInternalPeekCharacter(text, position, end, 1);
	int following = FlUrlInternalPeekCharacter(text, position, end, 2);
	return FlUrlInternalIsAsciiLetter(letter) &&
		(separator == FL_URL_INTERNAL_CHARACTER_COLON || separator == FL_URL_INTERNAL_CHARACTER_VERTICAL_LINE) &&
		(following == FL_URL_INTERNAL_END_OF_INPUT ||
			following == FL_URL_INTERNAL_CHARACTER_SLASH ||
			following == FL_URL_INTERNAL_CHARACTER_BACKSLASH ||
			following == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK ||
			following == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN);
}

// Returns the special scheme that the scheme of the range is, or NULL when it is not special.
static const FlUrlInternalSpecialScheme* FlUrlInternalFindSpecialScheme(_In_ const FlUrlInternalRange* scheme)
{
	for (size_t n = sizeof(FL_URL_INTERNAL_SPECIAL_SCHEMES) / sizeof(FL_URL_INTERNAL_SPECIAL_SCHEMES[0]), i = 0; i < n; i++)
	{
		if (FlUrlInternalIsRangeEqual(scheme, 0, FL_URL_INTERNAL_SPECIAL_SCHEMES[i].nameLength, FL_URL_INTERNAL_SPECIAL_SCHEMES[i].name))
		{
			return &FL_URL_INTERNAL_SPECIAL_SCHEMES[i];
		}
	}
	return NULL;
}

// ---------------------------------------------------------------------------
// Hosts
// ---------------------------------------------------------------------------

/*
	Parses one part of an IPv4 address by the IPv4 number parser of the standard, reading it with the
	reader up to and including the period or the end that follows it, and writes which of the two
	followed it to terminator.

	A part is decimal, hexadecimal after "0x" or "0X", or octal after a "0", and "0x" alone is zero.
	The value is limited to FL_URL_INTERNAL_IPV4_NUMBER_LIMIT. Returns zero when the part is empty or
	holds a character that is not a digit of its base.
*/
static int FlUrlInternalParseIpv4Number(_Inout_ FlUrlInternalRangeReader* reader, _Out_ uint64_t* value, _Out_ int* terminator)
{
	*value = 0;
	*terminator = FL_URL_INTERNAL_END_OF_INPUT;

	int character = FlUrlInternalReadDecodedByte(reader, 0);
	if (character == FL_URL_INTERNAL_END_OF_INPUT || character == FL_URL_INTERNAL_CHARACTER_PERIOD)
	{
		*terminator = character;
		return 0;
	}

	uint32_t base = FL_URL_INTERNAL_DECIMAL_BASE;
	if (character == FL_URL_INTERNAL_CHARACTER_DIGIT_ZERO)
	{
		character = FlUrlInternalReadDecodedByte(reader, 0);
		if (character == FL_URL_INTERNAL_CHARACTER_SMALL_X || character == FL_URL_INTERNAL_CHARACTER_CAPITAL_X)
		{
			base = FL_URL_INTERNAL_HEXADECIMAL_BASE;
			character = FlUrlInternalReadDecodedByte(reader, 0);
		}
		else if (character != FL_URL_INTERNAL_END_OF_INPUT && character != FL_URL_INTERNAL_CHARACTER_PERIOD)
		{
			base = FL_URL_INTERNAL_OCTAL_BASE;
		}
	}

	uint64_t number = 0;
	while (character != FL_URL_INTERNAL_END_OF_INPUT && character != FL_URL_INTERNAL_CHARACTER_PERIOD)
	{
		uint32_t digit = FlUrlInternalDigitValue(character, base);
		if (digit == base)
		{
			return 0;
		}
		number = (number * base) + digit;
		if (number > FL_URL_INTERNAL_IPV4_NUMBER_LIMIT)
		{
			number = FL_URL_INTERNAL_IPV4_NUMBER_LIMIT;
		}
		character = FlUrlInternalReadDecodedByte(reader, 0);
	}

	*value = number;
	*terminator = character;
	return 1;
}

/*
	Returns a non-zero value when a domain ends in a number by the ends-in-a-number checker of the
	standard. The domain is the percent-decoded range, which is known to be ASCII.

	The last part of the domain between periods is checked, or the part before it when the last part is
	empty because the domain ends with a period. The domain ends in a number when that part is decimal
	digits, or when it can be parsed as a part of an IPv4 address, which adds "0x" or "0X" followed by
	hexadecimal digits.
*/
static int FlUrlInternalEndsInNumber(_In_ const FlUrlInternalRange* domain)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(domain, &reader);
	size_t partBegin = reader.position;
	size_t partLength = 0;
	size_t previousPartBegin = FL_URL_INTERNAL_NO_POSITION;
	size_t previousPartLength = 0;
	for (int character = FlUrlInternalReadDecodedByte(&reader, 0); character != FL_URL_INTERNAL_END_OF_INPUT; character = FlUrlInternalReadDecodedByte(&reader, 0))
	{
		if (character == FL_URL_INTERNAL_CHARACTER_PERIOD)
		{
			previousPartBegin = partBegin;
			previousPartLength = partLength;
			partBegin = reader.position;
			partLength = 0;
		}
		else
		{
			++partLength;
		}
	}
	if (partLength == 0 && previousPartBegin != FL_URL_INTERNAL_NO_POSITION)
	{
		partBegin = previousPartBegin;
		partLength = previousPartLength;
	}
	if (partLength == 0)
	{
		return 0;
	}

	FlUrlInternalRange lastPart = FlUrlInternalMakeRange(domain->text, partBegin, domain->end);
	FlUrlInternalOpenRange(&lastPart, &reader);
	int isDecimal = 1;
	for (size_t i = 0; i != partLength; ++i)
	{
		if (!FlUrlInternalIsDecimalDigit(FlUrlInternalReadDecodedByte(&reader, 0)))
		{
			isDecimal = 0;
		}
	}
	if (isDecimal)
	{
		return 1;
	}

	FlUrlInternalOpenRange(&lastPart, &reader);
	uint64_t value = 0;
	int terminator = FL_URL_INTERNAL_END_OF_INPUT;
	return FlUrlInternalParseIpv4Number(&reader, &value, &terminator);
}

/*
	Parses the percent-decoded range as an IPv4 address by the IPv4 parser of the standard, and writes
	the address in network byte order to the first four bytes of address.

	The address is one to four parts separated by periods, optionally followed by one more period. Every
	part but the last must be at most 255, and the last part fills the bytes that the parts before it do
	not. Returns zero when the range is not such an address.
*/
static int FlUrlInternalParseIpv4Address(_In_ const FlUrlInternalRange* domain, _Out_writes_(FL_URL_INTERNAL_IPV4_ADDRESS_SIZE) uint8_t* address)
{
	memset(address, 0, FL_URL_INTERNAL_IPV4_ADDRESS_SIZE);

	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(domain, &reader);
	uint64_t numbers[FL_URL_INTERNAL_IPV4_PART_COUNT];
	size_t numberCount = 0;
	for (;;)
	{
		uint64_t value = 0;
		int terminator = FL_URL_INTERNAL_END_OF_INPUT;
		if (!FlUrlInternalParseIpv4Number(&reader, &value, &terminator))
		{
			return 0;
		}
		numbers[numberCount] = value;
		++numberCount;

		// A period at the end of the address is followed by an empty part, which is ignored.
		if (terminator == FL_URL_INTERNAL_END_OF_INPUT || reader.position >= reader.end)
		{
			break;
		}
		if (numberCount == FL_URL_INTERNAL_IPV4_PART_COUNT)
		{
			return 0;
		}
	}

	for (size_t i = 0; i + 1 < numberCount; ++i)
	{
		if (numbers[i] > FL_URL_INTERNAL_MAX_IPV4_PART)
		{
			return 0;
		}
	}
	size_t lastPartByteCount = (FL_URL_INTERNAL_IPV4_PART_COUNT + 1) - numberCount;
	uint64_t lastPartLimit = (uint64_t)1 << (lastPartByteCount * FL_URL_INTERNAL_BYTE_BITS);
	if (numbers[numberCount - 1] >= lastPartLimit)
	{
		return 0;
	}

	uint32_t addressValue = (uint32_t)numbers[numberCount - 1];
	for (size_t i = 0; i + 1 < numberCount; ++i)
	{
		addressValue += (uint32_t)numbers[i] << (((FL_URL_INTERNAL_IPV4_PART_COUNT - 1) - i) * FL_URL_INTERNAL_BYTE_BITS);
	}
	for (size_t i = 0; i != FL_URL_INTERNAL_IPV4_ADDRESS_SIZE; ++i)
	{
		address[i] = (uint8_t)((addressValue >> (((FL_URL_INTERNAL_IPV4_ADDRESS_SIZE - 1) - i) * FL_URL_INTERNAL_BYTE_BITS)) & FL_URL_INTERNAL_BYTE_MASK);
	}
	return 1;
}

/*
	Parses the characters of the text from begin up to end, which are the characters between the square
	brackets of a host, as an IPv6 address by the IPv6 parser of the standard, and writes the address in
	network byte order to address.

	The address is up to eight pieces of up to four hexadecimal digits separated by colons, with at most
	one double colon that stands for one or more pieces of zero, and optionally an IPv4 address in
	dotted-decimal form in place of the last two pieces. Returns zero when the characters are not such
	an address.
*/
static int FlUrlInternalParseIpv6Address(_In_reads_(end) const uint8_t* text, _In_ size_t begin, _In_ size_t end, _Out_writes_(FL_URL_HOST_ADDRESS_SIZE) uint8_t* address)
{
	memset(address, 0, FL_URL_HOST_ADDRESS_SIZE);

	uint32_t pieces[FL_URL_INTERNAL_IPV6_PIECE_COUNT];
	memset(pieces, 0, sizeof(pieces));
	size_t pieceIndex = 0;
	size_t compress = FL_URL_INTERNAL_NO_POSITION;
	size_t position = FlUrlInternalSkipTabsAndNewlines(text, begin, end);

	if (FlUrlInternalGetCharacter(text, position, end) == FL_URL_INTERNAL_CHARACTER_COLON)
	{
		if (FlUrlInternalPeekCharacter(text, position, end, 1) != FL_URL_INTERNAL_CHARACTER_COLON)
		{
			return 0;
		}
		position = FlUrlInternalGetNextPosition(text, FlUrlInternalGetNextPosition(text, position, end), end);
		++pieceIndex;
		compress = pieceIndex;
	}

	while (FlUrlInternalGetCharacter(text, position, end) != FL_URL_INTERNAL_END_OF_INPUT)
	{
		if (pieceIndex == FL_URL_INTERNAL_IPV6_PIECE_COUNT)
		{
			return 0;
		}

		if (FlUrlInternalGetCharacter(text, position, end) == FL_URL_INTERNAL_CHARACTER_COLON)
		{
			if (compress != FL_URL_INTERNAL_NO_POSITION)
			{
				return 0;
			}
			position = FlUrlInternalGetNextPosition(text, position, end);
			++pieceIndex;
			compress = pieceIndex;
			continue;
		}

		uint32_t value = 0;
		size_t length = 0;
		size_t pieceBegin = position;
		while (length < FL_URL_INTERNAL_MAX_IPV6_PIECE_DIGITS && FlUrlInternalIsHexadecimalDigit(FlUrlInternalGetCharacter(text, position, end)))
		{
			value = (value << FL_URL_INTERNAL_HEXADECIMAL_DIGIT_BITS) | FlUrlInternalHexadecimalDigitValue(FlUrlInternalGetCharacter(text, position, end));
			position = FlUrlInternalGetNextPosition(text, position, end);
			++length;
		}

		if (FlUrlInternalGetCharacter(text, position, end) == FL_URL_INTERNAL_CHARACTER_PERIOD)
		{
			// The piece is the beginning of an embedded IPv4 address, which is parsed from the beginning
			// of the piece again.
			if (length == 0 || pieceIndex > FL_URL_INTERNAL_LAST_IPV6_PIECE_BEFORE_IPV4)
			{
				return 0;
			}
			position = pieceBegin;
			size_t numbersSeen = 0;
			while (FlUrlInternalGetCharacter(text, position, end) != FL_URL_INTERNAL_END_OF_INPUT)
			{
				if (numbersSeen > 0)
				{
					if (FlUrlInternalGetCharacter(text, position, end) == FL_URL_INTERNAL_CHARACTER_PERIOD && numbersSeen < FL_URL_INTERNAL_IPV4_PART_COUNT)
					{
						position = FlUrlInternalGetNextPosition(text, position, end);
					}
					else
					{
						return 0;
					}
				}
				if (!FlUrlInternalIsDecimalDigit(FlUrlInternalGetCharacter(text, position, end)))
				{
					return 0;
				}
				uint32_t ipv4Piece = 0;
				size_t ipv4PieceDigitCount = 0;
				while (FlUrlInternalIsDecimalDigit(FlUrlInternalGetCharacter(text, position, end)))
				{
					uint32_t number = (uint32_t)(FlUrlInternalGetCharacter(text, position, end) - '0');
					if (ipv4PieceDigitCount != 0 && ipv4Piece == 0)
					{
						return 0;
					}
					ipv4Piece = (ipv4Piece * FL_URL_INTERNAL_DECIMAL_BASE) + number;
					++ipv4PieceDigitCount;
					if (ipv4Piece > FL_URL_INTERNAL_MAX_IPV4_PART)
					{
						return 0;
					}
					position = FlUrlInternalGetNextPosition(text, position, end);
				}
				pieces[pieceIndex] = (pieces[pieceIndex] << FL_URL_INTERNAL_BYTE_BITS) | ipv4Piece;
				++numbersSeen;
				if (numbersSeen == FL_URL_INTERNAL_IPV6_EMBEDDED_IPV4_HALF_PARTS || numbersSeen == FL_URL_INTERNAL_IPV4_PART_COUNT)
				{
					++pieceIndex;
				}
			}
			if (numbersSeen != FL_URL_INTERNAL_IPV4_PART_COUNT)
			{
				return 0;
			}
			break;
		}
		else if (FlUrlInternalGetCharacter(text, position, end) == FL_URL_INTERNAL_CHARACTER_COLON)
		{
			position = FlUrlInternalGetNextPosition(text, position, end);
			if (FlUrlInternalGetCharacter(text, position, end) == FL_URL_INTERNAL_END_OF_INPUT)
			{
				return 0;
			}
		}
		else if (FlUrlInternalGetCharacter(text, position, end) != FL_URL_INTERNAL_END_OF_INPUT)
		{
			return 0;
		}

		pieces[pieceIndex] = value;
		++pieceIndex;
	}

	if (compress != FL_URL_INTERNAL_NO_POSITION)
	{
		// The pieces after the double colon are moved to the end of the address.
		size_t swaps = pieceIndex - compress;
		pieceIndex = FL_URL_INTERNAL_IPV6_PIECE_COUNT - 1;
		while (pieceIndex != 0 && swaps > 0)
		{
			uint32_t swappedPiece = pieces[pieceIndex];
			pieces[pieceIndex] = pieces[compress + swaps - 1];
			pieces[compress + swaps - 1] = swappedPiece;
			--pieceIndex;
			--swaps;
		}
	}
	else if (pieceIndex != FL_URL_INTERNAL_IPV6_PIECE_COUNT)
	{
		return 0;
	}

	for (size_t i = 0; i != FL_URL_INTERNAL_IPV6_PIECE_COUNT; ++i)
	{
		address[2 * i] = (uint8_t)((pieces[i] >> FL_URL_INTERNAL_BYTE_BITS) & FL_URL_INTERNAL_BYTE_MASK);
		address[(2 * i) + 1] = (uint8_t)(pieces[i] & FL_URL_INTERNAL_BYTE_MASK);
	}
	return 1;
}

/*
	Parses a host by the host parser of the standard and writes its type and, for an IP address, its
	binary form. The caller keeps the range itself, from which a domain or an opaque host is written.

	A host that begins with a square bracket must end with one, and is an IPv6 address. Otherwise, when
	isOpaque is non-zero, the host is an opaque host, which must not hold a forbidden host code point,
	or the empty host when it is empty. Otherwise the host is a domain, which is percent-decoded and must
	be ASCII and must not hold a forbidden domain code point, and which is an IPv4 address when it ends
	in a number. A domain must not be empty.

	Returns zero when the host is rejected.
*/
static int FlUrlInternalParseHost(_In_ const FlUrlInternalRange* host, _In_ int isOpaque, _Out_ FlUrlHostType* hostType, _Out_writes_(FL_URL_HOST_ADDRESS_SIZE) uint8_t* hostAddress)
{
	*hostType = FL_URL_HOST_TYPE_NONE;
	memset(hostAddress, 0, FL_URL_HOST_ADDRESS_SIZE);

	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(host, &reader);
	size_t firstPosition = reader.position;
	int firstCharacter = FlUrlInternalReadCharacter(&reader);

	if (firstCharacter == FL_URL_INTERNAL_CHARACTER_LEFT_SQUARE_BRACKET)
	{
		size_t lastPosition = host->end;
		do
		{
			--lastPosition;
		} while (FlUrlInternalIsTabOrNewline(host->text[lastPosition]));
		if (lastPosition == firstPosition || host->text[lastPosition] != FL_URL_INTERNAL_CHARACTER_RIGHT_SQUARE_BRACKET)
		{
			return 0;
		}
		if (!FlUrlInternalParseIpv6Address(host->text, firstPosition + 1, lastPosition, hostAddress))
		{
			return 0;
		}
		*hostType = FL_URL_HOST_TYPE_IPV6;
		return 1;
	}

	if (isOpaque)
	{
		if (firstCharacter == FL_URL_INTERNAL_END_OF_INPUT)
		{
			*hostType = FL_URL_HOST_TYPE_EMPTY;
			return 1;
		}
		for (int character = firstCharacter; character != FL_URL_INTERNAL_END_OF_INPUT; character = FlUrlInternalReadCharacter(&reader))
		{
			if (FlUrlInternalIsForbiddenHostCodePoint(character))
			{
				return 0;
			}
		}
		*hostType = FL_URL_HOST_TYPE_OPAQUE;
		return 1;
	}

	if (firstCharacter == FL_URL_INTERNAL_END_OF_INPUT)
	{
		return 0;
	}
	FlUrlInternalOpenRange(host, &reader);
	for (int character = FlUrlInternalReadDecodedByte(&reader, 0); character != FL_URL_INTERNAL_END_OF_INPUT; character = FlUrlInternalReadDecodedByte(&reader, 0))
	{
		// A domain that is not ASCII would be converted to ASCII by the IDNA processing of UTS #46,
		// which this parser does not implement, so it is rejected.
		if (character >= FL_URL_INTERNAL_ASCII_LIMIT || FlUrlInternalIsForbiddenDomainCodePoint(character))
		{
			return 0;
		}
	}

	if (FlUrlInternalEndsInNumber(host))
	{
		if (!FlUrlInternalParseIpv4Address(host, hostAddress))
		{
			return 0;
		}
		*hostType = FL_URL_HOST_TYPE_IPV4;
		return 1;
	}
	*hostType = FL_URL_HOST_TYPE_DOMAIN;
	return 1;
}

// ---------------------------------------------------------------------------
// The URL record
// ---------------------------------------------------------------------------

// Returns a non-zero value when the scheme of the record is special.
static int FlUrlInternalIsSpecial(_In_ const FlUrlInternalRecord* record)
{
	return record->specialScheme != NULL;
}

// Returns a non-zero value when the scheme of the record is "file".
static int FlUrlInternalIsFile(_In_ const FlUrlInternalRecord* record)
{
	return record->specialScheme != NULL && record->specialScheme->isFile;
}

// Parses a host into the record. Returns zero when the host is rejected.
static int FlUrlInternalSetHost(_Inout_ FlUrlInternalRecord* record, _In_ const FlUrlInternalRange* host, _In_ int isOpaque)
{
	if (!FlUrlInternalParseHost(host, isOpaque, &record->hostType, record->hostAddress))
	{
		return 0;
	}
	record->host = *host;
	return 1;
}

// Copies the host of the base URL to the record.
static void FlUrlInternalCopyBaseHost(_Inout_ FlUrlInternalRecord* record, _In_ const FlUrlInternalRecord* base)
{
	record->hostType = base->hostType;
	record->host = base->host;
	memcpy(record->hostAddress, base->hostAddress, FL_URL_HOST_ADDRESS_SIZE);
}

// Copies the username, the password, the host and the port of the base URL to the record.
static void FlUrlInternalCopyBaseAuthority(_Inout_ FlUrlInternalRecord* record, _In_ const FlUrlInternalRecord* base)
{
	record->username = base->username;
	record->password = base->password;
	FlUrlInternalCopyBaseHost(record, base);
	record->hasPort = base->hasPort;
	record->port = base->port;
}

// Copies the path of the base URL, which is not opaque, to the record.
static void FlUrlInternalCopyBasePath(_Inout_ FlUrlInternalRecord* record, _In_ const FlUrlInternalRecord* base)
{
	assert(!base->hasOpaquePath && base->pathSegmentCount <= FL_URL_MAX_PATH_SEGMENT_COUNT);
	record->pathSegmentCount = base->pathSegmentCount;
	memcpy(record->pathSegments, base->pathSegments, base->pathSegmentCount * sizeof(FlUrlInternalRange));
}

// Appends a segment to the path of the record. Returns zero when the path would hold more than
// FL_URL_MAX_PATH_SEGMENT_COUNT segments.
static int FlUrlInternalPushPathSegment(_Inout_ FlUrlInternalRecord* record, _In_ const FlUrlInternalRange* segment)
{
	if (record->pathSegmentCount >= FL_URL_MAX_PATH_SEGMENT_COUNT)
	{
		return 0;
	}
	record->pathSegments[record->pathSegmentCount] = *segment;
	++record->pathSegmentCount;
	return 1;
}

// Shortens the path of the record by the "shorten a URL's path" algorithm of the standard: removes its
// last segment, unless the scheme is "file" and the path is a single normalized Windows drive letter.
static void FlUrlInternalShortenPath(_Inout_ FlUrlInternalRecord* record)
{
	assert(!record->hasOpaquePath);
	if (FlUrlInternalIsFile(record) && record->pathSegmentCount == 1 && FlUrlInternalIsWindowsDriveLetter(&record->pathSegments[0], 1))
	{
		return;
	}
	if (record->pathSegmentCount != 0)
	{
		--record->pathSegmentCount;
	}
}

/*
	Sets the username and the password of the record from the credentials of an authority, which are the
	characters from begin up to the last commercial at of the authority at lastAtSignPosition. The first
	colon in them separates the username from the password. The commercial ats among them become part of
	the username or the password, where they are percent-encoded.
*/
static void FlUrlInternalSetCredentials(_Inout_ FlUrlInternalRecord* record, _In_reads_(end) const uint8_t* text, _In_ size_t begin, _In_ size_t lastAtSignPosition, _In_ size_t end)
{
	size_t colonPosition = begin;
	while (colonPosition < lastAtSignPosition && text[colonPosition] != FL_URL_INTERNAL_CHARACTER_COLON)
	{
		++colonPosition;
	}
	if (colonPosition < lastAtSignPosition)
	{
		record->username = FlUrlInternalMakeRange(text, begin, colonPosition);
		record->password = FlUrlInternalMakeRange(text, FlUrlInternalGetNextPosition(text, colonPosition, end), lastAtSignPosition);
	}
	else
	{
		record->username = FlUrlInternalMakeRange(text, begin, lastAtSignPosition);
		record->password = FlUrlInternalMakeNullRange();
	}
}

// Parses a port into the record. A port that is the default port of the scheme is no port. Returns
// zero when the port is larger than 65535. The port must be decimal digits only.
static int FlUrlInternalSetPort(_Inout_ FlUrlInternalRecord* record, _In_ const FlUrlInternalRange* port)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(port, &reader);
	uint32_t value = 0;
	for (int character = FlUrlInternalReadCharacter(&reader); character != FL_URL_INTERNAL_END_OF_INPUT; character = FlUrlInternalReadCharacter(&reader))
	{
		assert(FlUrlInternalIsDecimalDigit(character));
		value = (value * FL_URL_INTERNAL_DECIMAL_BASE) + (uint32_t)(character - '0');
		if (value > FL_URL_INTERNAL_MAX_PORT)
		{
			return 0;
		}
	}

	if (record->specialScheme != NULL && record->specialScheme->hasDefaultPort && value == (uint32_t)record->specialScheme->defaultPort)
	{
		record->hasPort = 0;
		record->port = 0;
	}
	else
	{
		record->hasPort = 1;
		record->port = (uint16_t)value;
	}
	return 1;
}

// Returns a non-zero value when the character ends the authority, the host or the port of a URL, which
// a backslash does only when the scheme is special.
static int FlUrlInternalIsAuthorityEnd(_In_ int character, _In_ int isSpecial)
{
	return character == FL_URL_INTERNAL_END_OF_INPUT ||
		character == FL_URL_INTERNAL_CHARACTER_SLASH ||
		character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK ||
		character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN ||
		(isSpecial && character == FL_URL_INTERNAL_CHARACTER_BACKSLASH);
}

/*
	Parses a URL into a record by the basic URL parser of the WHATWG URL Standard, resolving it against
	the record of the base URL when base is not NULL. The states and their steps are the ones of the
	standard, without the branches for a state override.

	The record refers to ranges of the text of the URL and of the texts that the record of the base URL
	refers to, which must stay unchanged as long as the record is used.

	Returns zero when the URL is rejected. The text must be valid UTF-8 and at most FL_URL_MAX_LENGTH
	bytes long.
*/
static int FlUrlInternalParseRecord(_In_ size_t textLength, _In_reads_(textLength) const uint8_t* text, _In_opt_ const FlUrlInternalRecord* base, _Out_ FlUrlInternalRecord* url)
{
	assert(textLength <= FL_URL_MAX_LENGTH);
	memset(url, 0, sizeof(FlUrlInternalRecord));
	url->hostType = FL_URL_HOST_TYPE_NONE;

	// The control characters and spaces at the beginning and at the end of the input are removed, which
	// includes the tabs and newlines there, so the input begins with a character that is not skipped.
	size_t inputBegin = 0;
	size_t inputEnd = textLength;
	while (inputBegin < inputEnd && text[inputBegin] <= FL_URL_INTERNAL_CHARACTER_SPACE)
	{
		++inputBegin;
	}
	while (inputEnd > inputBegin && text[inputEnd - 1] <= FL_URL_INTERNAL_CHARACTER_SPACE)
	{
		--inputEnd;
	}

	FlUrlInternalState state = FL_URL_INTERNAL_STATE_SCHEME_START;
	size_t position = inputBegin;
	size_t bufferBegin = FL_URL_INTERNAL_NO_POSITION;
	int atSignSeen = 0;
	int insideBrackets = 0;
	size_t credentialsBegin = 0;
	size_t lastAtSignPosition = 0;
	size_t runCount = 0;
	size_t runLimit = ((inputEnd - inputBegin) + 1) * FL_URL_INTERNAL_MAX_RUNS_PER_CHARACTER;

	for (;;)
	{
		// The state machine always ends, so this limit is never reached. It is a safeguard against an
		// endless loop that a defect would cause.
		++runCount;
		assert(runCount <= runLimit);
		if (runCount > runLimit)
		{
			return 0;
		}

		int character = FlUrlInternalGetCharacter(text, position, inputEnd);
		int isSpecial = FlUrlInternalIsSpecial(url);

		// The number of characters to advance after the state has run. Zero runs the same character
		// again in the new state, which is "decrease pointer by 1" of the standard, and two skips one
		// character, which is "increase pointer by 1".
		size_t advance = 1;

		switch (state)
		{
			case FL_URL_INTERNAL_STATE_SCHEME_START:
			{
				if (FlUrlInternalIsAsciiLetter(character))
				{
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
					state = FL_URL_INTERNAL_STATE_SCHEME;
				}
				else
				{
					state = FL_URL_INTERNAL_STATE_NO_SCHEME;
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_SCHEME:
			{
				if (FlUrlInternalIsAsciiLetter(character) || FlUrlInternalIsDecimalDigit(character) ||
					character == FL_URL_INTERNAL_CHARACTER_PLUS_SIGN || character == FL_URL_INTERNAL_CHARACTER_HYPHEN || character == FL_URL_INTERNAL_CHARACTER_PERIOD)
				{
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
				}
				else if (character == FL_URL_INTERNAL_CHARACTER_COLON)
				{
					url->scheme = FlUrlInternalGetBufferRange(text, bufferBegin, position);
					url->specialScheme = FlUrlInternalFindSpecialScheme(&url->scheme);
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					if (FlUrlInternalIsFile(url))
					{
						state = FL_URL_INTERNAL_STATE_FILE;
					}
					else if (FlUrlInternalIsSpecial(url) && base != NULL && base->specialScheme == url->specialScheme)
					{
						state = FL_URL_INTERNAL_STATE_SPECIAL_RELATIVE_OR_AUTHORITY;
					}
					else if (FlUrlInternalIsSpecial(url))
					{
						state = FL_URL_INTERNAL_STATE_SPECIAL_AUTHORITY_SLASHES;
					}
					else if (FlUrlInternalPeekCharacter(text, position, inputEnd, 1) == FL_URL_INTERNAL_CHARACTER_SLASH)
					{
						state = FL_URL_INTERNAL_STATE_PATH_OR_AUTHORITY;
						advance = 2;
					}
					else
					{
						url->hasOpaquePath = 1;
						state = FL_URL_INTERNAL_STATE_OPAQUE_PATH;
					}
				}
				else
				{
					// The input has no scheme, so it is parsed again from its beginning.
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					state = FL_URL_INTERNAL_STATE_NO_SCHEME;
					position = inputBegin;
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_NO_SCHEME:
			{
				if (base == NULL || (base->hasOpaquePath && character != FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN))
				{
					return 0;
				}
				else if (base->hasOpaquePath)
				{
					url->scheme = base->scheme;
					url->specialScheme = base->specialScheme;
					url->hasOpaquePath = 1;
					url->opaquePath = base->opaquePath;
					url->query = base->query;
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					state = FL_URL_INTERNAL_STATE_FRAGMENT;
				}
				else if (!FlUrlInternalIsFile(base))
				{
					state = FL_URL_INTERNAL_STATE_RELATIVE;
					advance = 0;
				}
				else
				{
					url->scheme = base->scheme;
					url->specialScheme = base->specialScheme;
					state = FL_URL_INTERNAL_STATE_FILE;
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_SPECIAL_RELATIVE_OR_AUTHORITY:
			{
				if (character == FL_URL_INTERNAL_CHARACTER_SLASH && FlUrlInternalPeekCharacter(text, position, inputEnd, 1) == FL_URL_INTERNAL_CHARACTER_SLASH)
				{
					state = FL_URL_INTERNAL_STATE_SPECIAL_AUTHORITY_IGNORE_SLASHES;
					advance = 2;
				}
				else
				{
					state = FL_URL_INTERNAL_STATE_RELATIVE;
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_PATH_OR_AUTHORITY:
			{
				if (character == FL_URL_INTERNAL_CHARACTER_SLASH)
				{
					state = FL_URL_INTERNAL_STATE_AUTHORITY;
				}
				else
				{
					state = FL_URL_INTERNAL_STATE_PATH;
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_RELATIVE:
			{
				assert(base != NULL && !FlUrlInternalIsFile(base));
				if (base == NULL)
				{
					return 0;
				}
				url->scheme = base->scheme;
				url->specialScheme = base->specialScheme;
				isSpecial = FlUrlInternalIsSpecial(url);
				if (character == FL_URL_INTERNAL_CHARACTER_SLASH || (isSpecial && character == FL_URL_INTERNAL_CHARACTER_BACKSLASH))
				{
					state = FL_URL_INTERNAL_STATE_RELATIVE_SLASH;
				}
				else
				{
					FlUrlInternalCopyBaseAuthority(url, base);
					FlUrlInternalCopyBasePath(url, base);
					url->query = base->query;
					if (character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK)
					{
						bufferBegin = FL_URL_INTERNAL_NO_POSITION;
						state = FL_URL_INTERNAL_STATE_QUERY;
					}
					else if (character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN)
					{
						bufferBegin = FL_URL_INTERNAL_NO_POSITION;
						state = FL_URL_INTERNAL_STATE_FRAGMENT;
					}
					else if (character != FL_URL_INTERNAL_END_OF_INPUT)
					{
						url->query = FlUrlInternalMakeNullRange();
						FlUrlInternalShortenPath(url);
						state = FL_URL_INTERNAL_STATE_PATH;
						advance = 0;
					}
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_RELATIVE_SLASH:
			{
				assert(base != NULL);
				if (base == NULL)
				{
					return 0;
				}
				if (isSpecial && (character == FL_URL_INTERNAL_CHARACTER_SLASH || character == FL_URL_INTERNAL_CHARACTER_BACKSLASH))
				{
					state = FL_URL_INTERNAL_STATE_SPECIAL_AUTHORITY_IGNORE_SLASHES;
				}
				else if (character == FL_URL_INTERNAL_CHARACTER_SLASH)
				{
					state = FL_URL_INTERNAL_STATE_AUTHORITY;
				}
				else
				{
					FlUrlInternalCopyBaseAuthority(url, base);
					state = FL_URL_INTERNAL_STATE_PATH;
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_SPECIAL_AUTHORITY_SLASHES:
			{
				state = FL_URL_INTERNAL_STATE_SPECIAL_AUTHORITY_IGNORE_SLASHES;
				if (character == FL_URL_INTERNAL_CHARACTER_SLASH && FlUrlInternalPeekCharacter(text, position, inputEnd, 1) == FL_URL_INTERNAL_CHARACTER_SLASH)
				{
					advance = 2;
				}
				else
				{
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_SPECIAL_AUTHORITY_IGNORE_SLASHES:
			{
				if (character != FL_URL_INTERNAL_CHARACTER_SLASH && character != FL_URL_INTERNAL_CHARACTER_BACKSLASH)
				{
					state = FL_URL_INTERNAL_STATE_AUTHORITY;
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_AUTHORITY:
			{
				if (character == FL_URL_INTERNAL_CHARACTER_COMMERCIAL_AT)
				{
					// The credentials run from the beginning of the authority to its last commercial at,
					// and are split into the username and the password when the authority ends.
					if (!atSignSeen)
					{
						credentialsBegin = (bufferBegin != FL_URL_INTERNAL_NO_POSITION) ? bufferBegin : position;
						atSignSeen = 1;
					}
					lastAtSignPosition = position;
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
				}
				else if (FlUrlInternalIsAuthorityEnd(character, isSpecial))
				{
					if (atSignSeen && bufferBegin == FL_URL_INTERNAL_NO_POSITION)
					{
						return 0;
					}
					if (atSignSeen)
					{
						FlUrlInternalSetCredentials(url, text, credentialsBegin, lastAtSignPosition, inputEnd);
					}

					// The host is parsed from the beginning of the buffer, which is the character after
					// the last commercial at, or the current character when the buffer is empty.
					if (bufferBegin != FL_URL_INTERNAL_NO_POSITION)
					{
						position = bufferBegin;
					}
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					state = FL_URL_INTERNAL_STATE_HOST;
					advance = 0;
				}
				else
				{
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_HOST:
			{
				if (character == FL_URL_INTERNAL_CHARACTER_COLON && !insideBrackets)
				{
					if (bufferBegin == FL_URL_INTERNAL_NO_POSITION)
					{
						return 0;
					}
					FlUrlInternalRange host = FlUrlInternalGetBufferRange(text, bufferBegin, position);
					if (!FlUrlInternalSetHost(url, &host, !isSpecial))
					{
						return 0;
					}
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					state = FL_URL_INTERNAL_STATE_PORT;
				}
				else if (FlUrlInternalIsAuthorityEnd(character, isSpecial))
				{
					if (isSpecial && bufferBegin == FL_URL_INTERNAL_NO_POSITION)
					{
						return 0;
					}
					FlUrlInternalRange host = FlUrlInternalGetBufferRange(text, bufferBegin, position);
					if (!FlUrlInternalSetHost(url, &host, !isSpecial))
					{
						return 0;
					}
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					state = FL_URL_INTERNAL_STATE_PATH_START;
					advance = 0;
				}
				else
				{
					if (character == FL_URL_INTERNAL_CHARACTER_LEFT_SQUARE_BRACKET)
					{
						insideBrackets = 1;
					}
					else if (character == FL_URL_INTERNAL_CHARACTER_RIGHT_SQUARE_BRACKET)
					{
						insideBrackets = 0;
					}
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_PORT:
			{
				if (FlUrlInternalIsDecimalDigit(character))
				{
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
				}
				else if (FlUrlInternalIsAuthorityEnd(character, isSpecial))
				{
					if (bufferBegin != FL_URL_INTERNAL_NO_POSITION)
					{
						FlUrlInternalRange port = FlUrlInternalGetBufferRange(text, bufferBegin, position);
						if (!FlUrlInternalSetPort(url, &port))
						{
							return 0;
						}
						bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					}
					state = FL_URL_INTERNAL_STATE_PATH_START;
					advance = 0;
				}
				else
				{
					return 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_FILE:
			{
				assert(FlUrlInternalIsFile(url));
				url->hostType = FL_URL_HOST_TYPE_EMPTY;
				url->host = FlUrlInternalMakeNullRange();
				if (character == FL_URL_INTERNAL_CHARACTER_SLASH || character == FL_URL_INTERNAL_CHARACTER_BACKSLASH)
				{
					state = FL_URL_INTERNAL_STATE_FILE_SLASH;
				}
				else if (base != NULL && FlUrlInternalIsFile(base))
				{
					FlUrlInternalCopyBaseHost(url, base);
					FlUrlInternalCopyBasePath(url, base);
					url->query = base->query;
					if (character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK)
					{
						bufferBegin = FL_URL_INTERNAL_NO_POSITION;
						state = FL_URL_INTERNAL_STATE_QUERY;
					}
					else if (character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN)
					{
						bufferBegin = FL_URL_INTERNAL_NO_POSITION;
						state = FL_URL_INTERNAL_STATE_FRAGMENT;
					}
					else if (character != FL_URL_INTERNAL_END_OF_INPUT)
					{
						url->query = FlUrlInternalMakeNullRange();
						if (!FlUrlInternalStartsWithWindowsDriveLetter(text, position, inputEnd))
						{
							FlUrlInternalShortenPath(url);
						}
						else
						{
							url->pathSegmentCount = 0;
						}
						state = FL_URL_INTERNAL_STATE_PATH;
						advance = 0;
					}
				}
				else
				{
					state = FL_URL_INTERNAL_STATE_PATH;
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_FILE_SLASH:
			{
				if (character == FL_URL_INTERNAL_CHARACTER_SLASH || character == FL_URL_INTERNAL_CHARACTER_BACKSLASH)
				{
					state = FL_URL_INTERNAL_STATE_FILE_HOST;
				}
				else
				{
					if (base != NULL && FlUrlInternalIsFile(base))
					{
						FlUrlInternalCopyBaseHost(url, base);
						if (!FlUrlInternalStartsWithWindowsDriveLetter(text, position, inputEnd) &&
							base->pathSegmentCount != 0 && FlUrlInternalIsWindowsDriveLetter(&base->pathSegments[0], 1))
						{
							if (!FlUrlInternalPushPathSegment(url, &base->pathSegments[0]))
							{
								return 0;
							}
						}
					}
					state = FL_URL_INTERNAL_STATE_PATH;
					advance = 0;
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_FILE_HOST:
			{
				if (character == FL_URL_INTERNAL_END_OF_INPUT ||
					character == FL_URL_INTERNAL_CHARACTER_SLASH ||
					character == FL_URL_INTERNAL_CHARACTER_BACKSLASH ||
					character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK ||
					character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN)
				{
					advance = 0;
					FlUrlInternalRange host = FlUrlInternalGetBufferRange(text, bufferBegin, position);
					if (FlUrlInternalIsWindowsDriveLetter(&host, 0))
					{
						// The Windows drive letter quirk: the buffer is not a host but the first segment of
						// the path, and the path state goes on with it.
						state = FL_URL_INTERNAL_STATE_PATH;
					}
					else if (bufferBegin == FL_URL_INTERNAL_NO_POSITION)
					{
						url->hostType = FL_URL_HOST_TYPE_EMPTY;
						state = FL_URL_INTERNAL_STATE_PATH_START;
					}
					else
					{
						if (!FlUrlInternalSetHost(url, &host, 0))
						{
							return 0;
						}
						if (url->hostType == FL_URL_HOST_TYPE_DOMAIN && FlUrlInternalIsRangeEqual(&url->host, 1, sizeof(FL_URL_INTERNAL_LOCALHOST) - 1, FL_URL_INTERNAL_LOCALHOST))
						{
							url->hostType = FL_URL_HOST_TYPE_EMPTY;
							url->host = FlUrlInternalMakeNullRange();
						}
						bufferBegin = FL_URL_INTERNAL_NO_POSITION;
						state = FL_URL_INTERNAL_STATE_PATH_START;
					}
				}
				else
				{
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_PATH_START:
			{
				if (isSpecial)
				{
					state = FL_URL_INTERNAL_STATE_PATH;
					if (character != FL_URL_INTERNAL_CHARACTER_SLASH && character != FL_URL_INTERNAL_CHARACTER_BACKSLASH)
					{
						advance = 0;
					}
				}
				else if (character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK)
				{
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					state = FL_URL_INTERNAL_STATE_QUERY;
				}
				else if (character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN)
				{
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					state = FL_URL_INTERNAL_STATE_FRAGMENT;
				}
				else if (character != FL_URL_INTERNAL_END_OF_INPUT)
				{
					state = FL_URL_INTERNAL_STATE_PATH;
					if (character != FL_URL_INTERNAL_CHARACTER_SLASH)
					{
						advance = 0;
					}
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_PATH:
			{
				int isSlash = character == FL_URL_INTERNAL_CHARACTER_SLASH || (isSpecial && character == FL_URL_INTERNAL_CHARACTER_BACKSLASH);
				if (isSlash || character == FL_URL_INTERNAL_END_OF_INPUT || character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK || character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN)
				{
					FlUrlInternalRange segment = FlUrlInternalGetBufferRange(text, bufferBegin, position);
					if (FlUrlInternalIsDoubleDotSegment(&segment))
					{
						FlUrlInternalShortenPath(url);
						if (!isSlash)
						{
							FlUrlInternalRange emptySegment = FlUrlInternalMakeRange(text, position, position);
							if (!FlUrlInternalPushPathSegment(url, &emptySegment))
							{
								return 0;
							}
						}
					}
					else if (FlUrlInternalIsSingleDotSegment(&segment))
					{
						if (!isSlash)
						{
							FlUrlInternalRange emptySegment = FlUrlInternalMakeRange(text, position, position);
							if (!FlUrlInternalPushPathSegment(url, &emptySegment))
							{
								return 0;
							}
						}
					}
					else
					{
						if (FlUrlInternalIsFile(url) && url->pathSegmentCount == 0 && FlUrlInternalIsWindowsDriveLetter(&segment, 0))
						{
							segment.isWindowsDriveLetter = 1;
						}
						if (!FlUrlInternalPushPathSegment(url, &segment))
						{
							return 0;
						}
					}
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					if (character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK)
					{
						state = FL_URL_INTERNAL_STATE_QUERY;
					}
					else if (character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN)
					{
						state = FL_URL_INTERNAL_STATE_FRAGMENT;
					}
				}
				else
				{
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_OPAQUE_PATH:
			{
				if (character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK || character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN || character == FL_URL_INTERNAL_END_OF_INPUT)
				{
					url->opaquePath = FlUrlInternalGetBufferRange(text, bufferBegin, position);
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					if (character == FL_URL_INTERNAL_CHARACTER_QUESTION_MARK)
					{
						state = FL_URL_INTERNAL_STATE_QUERY;
					}
					else if (character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN)
					{
						state = FL_URL_INTERNAL_STATE_FRAGMENT;
					}
				}
				else
				{
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_QUERY:
			{
				if (character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN || character == FL_URL_INTERNAL_END_OF_INPUT)
				{
					url->query = FlUrlInternalGetBufferRange(text, bufferBegin, position);
					bufferBegin = FL_URL_INTERNAL_NO_POSITION;
					if (character == FL_URL_INTERNAL_CHARACTER_NUMBER_SIGN)
					{
						state = FL_URL_INTERNAL_STATE_FRAGMENT;
					}
				}
				else
				{
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
				}
				break;
			}
			case FL_URL_INTERNAL_STATE_FRAGMENT:
			{
				if (character != FL_URL_INTERNAL_END_OF_INPUT)
				{
					FlUrlInternalAppendToBuffer(&bufferBegin, position);
				}
				else
				{
					url->fragment = FlUrlInternalGetBufferRange(text, bufferBegin, position);
				}
				break;
			}
			default:
			{
				FL_URL_INTERNAL_UNREACHABLE();
			}
		}

		if (advance == 0)
		{
			continue;
		}
		if (advance == 2)
		{
			// The character skipped is one that the state has seen, so it is never the end.
			position = FlUrlInternalGetNextPosition(text, position, inputEnd);
		}
		if (position >= inputEnd)
		{
			break;
		}
		position = FlUrlInternalGetNextPosition(text, position, inputEnd);
	}
	return 1;
}

// ---------------------------------------------------------------------------
// Writing the parsed URL
// ---------------------------------------------------------------------------

// Writes one byte of a string, or only counts it when the writer measures or when the byte is beyond
// the capacity of the writer.
static void FlUrlInternalWriteByte(_Inout_ FlUrlInternalStringWriter* writer, _In_ uint8_t byte)
{
	if (writer->strings != NULL && writer->offset < writer->capacity)
	{
		writer->strings[writer->offset] = (char)byte;
	}
	++writer->offset;
}

// Writes a byte as a percent-encoded octet with uppercase hexadecimal digits.
static void FlUrlInternalWritePercentEncodedByte(_Inout_ FlUrlInternalStringWriter* writer, _In_ uint8_t byte)
{
	FlUrlInternalWriteByte(writer, FL_URL_INTERNAL_CHARACTER_PERCENT_SIGN);
	FlUrlInternalWriteByte(writer, (uint8_t)FL_URL_INTERNAL_UPPERCASE_HEXADECIMAL_DIGITS[byte >> FL_URL_INTERNAL_HEXADECIMAL_DIGIT_BITS]);
	FlUrlInternalWriteByte(writer, (uint8_t)FL_URL_INTERNAL_UPPERCASE_HEXADECIMAL_DIGITS[byte & FL_URL_INTERNAL_HEXADECIMAL_DIGIT_MASK]);
}

// Writes the characters of a range, percent-encoding those that are in the percent-encode set.
static void FlUrlInternalWriteEncodedRange(_Inout_ FlUrlInternalStringWriter* writer, _In_ const FlUrlInternalRange* range, _In_ FlUrlInternalEncodeSet encodeSet)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(range, &reader);
	for (int character = FlUrlInternalReadCharacter(&reader); character != FL_URL_INTERNAL_END_OF_INPUT; character = FlUrlInternalReadCharacter(&reader))
	{
		if (FlUrlInternalIsInEncodeSet((uint8_t)character, encodeSet))
		{
			FlUrlInternalWritePercentEncodedByte(writer, (uint8_t)character);
		}
		else
		{
			FlUrlInternalWriteByte(writer, (uint8_t)character);
		}
	}
}

// Writes the characters of a range in lowercase, which is how a scheme is written.
static void FlUrlInternalWriteLowercaseRange(_Inout_ FlUrlInternalStringWriter* writer, _In_ const FlUrlInternalRange* range)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(range, &reader);
	for (int character = FlUrlInternalReadCharacter(&reader); character != FL_URL_INTERNAL_END_OF_INPUT; character = FlUrlInternalReadCharacter(&reader))
	{
		FlUrlInternalWriteByte(writer, (uint8_t)FlUrlInternalToAsciiLowercase(character));
	}
}

// Writes a domain: the range percent-decoded and in lowercase.
static void FlUrlInternalWriteDomain(_Inout_ FlUrlInternalStringWriter* writer, _In_ const FlUrlInternalRange* range)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(range, &reader);
	for (int character = FlUrlInternalReadDecodedByte(&reader, 0); character != FL_URL_INTERNAL_END_OF_INPUT; character = FlUrlInternalReadDecodedByte(&reader, 0))
	{
		FlUrlInternalWriteByte(writer, (uint8_t)FlUrlInternalToAsciiLowercase(character));
	}
}

/*
	Writes an opaque path, percent-encoding the characters in the C0 control percent-encode set. A space
	that the query or the fragment follows is percent-encoded too, as the opaque path state does. That
	space is the last character of the range, because the end of the input never is a space.
*/
static void FlUrlInternalWriteOpaquePath(_Inout_ FlUrlInternalStringWriter* writer, _In_ const FlUrlInternalRange* range)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(range, &reader);
	for (int character = FlUrlInternalReadCharacter(&reader); character != FL_URL_INTERNAL_END_OF_INPUT; character = FlUrlInternalReadCharacter(&reader))
	{
		int isLast = reader.position >= reader.end;
		if (FlUrlInternalIsInEncodeSet((uint8_t)character, FL_URL_INTERNAL_ENCODE_SET_C0_CONTROL) || (character == FL_URL_INTERNAL_CHARACTER_SPACE && isLast))
		{
			FlUrlInternalWritePercentEncodedByte(writer, (uint8_t)character);
		}
		else
		{
			FlUrlInternalWriteByte(writer, (uint8_t)character);
		}
	}
}

// Writes a number in decimal, with no leading zeros.
static void FlUrlInternalWriteDecimal(_Inout_ FlUrlInternalStringWriter* writer, _In_ uint32_t value)
{
	uint32_t divisor = 1;
	while (value / divisor >= FL_URL_INTERNAL_DECIMAL_BASE)
	{
		divisor *= FL_URL_INTERNAL_DECIMAL_BASE;
	}
	for (; divisor != 0; divisor /= FL_URL_INTERNAL_DECIMAL_BASE)
	{
		FlUrlInternalWriteByte(writer, (uint8_t)('0' + ((value / divisor) % FL_URL_INTERNAL_DECIMAL_BASE)));
	}
}

// Writes a number in hexadecimal with lowercase digits, with no leading zeros.
static void FlUrlInternalWriteHexadecimal(_Inout_ FlUrlInternalStringWriter* writer, _In_ uint32_t value)
{
	uint32_t shift = 0;
	while ((value >> shift) >= FL_URL_INTERNAL_HEXADECIMAL_BASE)
	{
		shift += FL_URL_INTERNAL_HEXADECIMAL_DIGIT_BITS;
	}
	for (;;)
	{
		FlUrlInternalWriteByte(writer, (uint8_t)FL_URL_INTERNAL_LOWERCASE_HEXADECIMAL_DIGITS[(value >> shift) & FL_URL_INTERNAL_HEXADECIMAL_DIGIT_MASK]);
		if (shift == 0)
		{
			break;
		}
		shift -= FL_URL_INTERNAL_HEXADECIMAL_DIGIT_BITS;
	}
}

// Writes an IPv4 address in dotted-decimal form, by the IPv4 serializer of the standard.
static void FlUrlInternalWriteIpv4Address(_Inout_ FlUrlInternalStringWriter* writer, _In_reads_(FL_URL_INTERNAL_IPV4_ADDRESS_SIZE) const uint8_t* address)
{
	for (size_t i = 0; i != FL_URL_INTERNAL_IPV4_ADDRESS_SIZE; ++i)
	{
		if (i != 0)
		{
			FlUrlInternalWriteByte(writer, FL_URL_INTERNAL_CHARACTER_PERIOD);
		}
		FlUrlInternalWriteDecimal(writer, (uint32_t)address[i]);
	}
}

// Writes an IPv6 address by the IPv6 serializer of the standard, which replaces the first longest run
// of more than one piece of zero with a double colon.
static void FlUrlInternalWriteIpv6Address(_Inout_ FlUrlInternalStringWriter* writer, _In_reads_(FL_URL_HOST_ADDRESS_SIZE) const uint8_t* address)
{
	uint32_t pieces[FL_URL_INTERNAL_IPV6_PIECE_COUNT];
	for (size_t i = 0; i != FL_URL_INTERNAL_IPV6_PIECE_COUNT; ++i)
	{
		pieces[i] = ((uint32_t)address[2 * i] << FL_URL_INTERNAL_BYTE_BITS) | (uint32_t)address[(2 * i) + 1];
	}

	size_t compress = FL_URL_INTERNAL_NO_POSITION;
	size_t longestRunLength = 1;
	for (size_t i = 0; i != FL_URL_INTERNAL_IPV6_PIECE_COUNT;)
	{
		if (pieces[i] != 0)
		{
			++i;
			continue;
		}
		size_t runEnd = i;
		while (runEnd != FL_URL_INTERNAL_IPV6_PIECE_COUNT && pieces[runEnd] == 0)
		{
			++runEnd;
		}
		if (runEnd - i > longestRunLength)
		{
			longestRunLength = runEnd - i;
			compress = i;
		}
		i = runEnd;
	}

	int ignoreZero = 0;
	for (size_t i = 0; i != FL_URL_INTERNAL_IPV6_PIECE_COUNT; ++i)
	{
		if (ignoreZero && pieces[i] == 0)
		{
			continue;
		}
		ignoreZero = 0;
		if (compress == i)
		{
			FlUrlInternalWriteByte(writer, FL_URL_INTERNAL_CHARACTER_COLON);
			if (i == 0)
			{
				FlUrlInternalWriteByte(writer, FL_URL_INTERNAL_CHARACTER_COLON);
			}
			ignoreZero = 1;
			continue;
		}
		FlUrlInternalWriteHexadecimal(writer, pieces[i]);
		if (i != FL_URL_INTERNAL_IPV6_PIECE_COUNT - 1)
		{
			FlUrlInternalWriteByte(writer, FL_URL_INTERNAL_CHARACTER_COLON);
		}
	}
}

// Writes the characters of a range with their percent-encoded octets decoded, which is how a path
// segment is decoded.
static void FlUrlInternalWritePercentDecodedRange(_Inout_ FlUrlInternalStringWriter* writer, _In_ const FlUrlInternalRange* range)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(range, &reader);
	for (int character = FlUrlInternalReadDecodedByte(&reader, 0); character != FL_URL_INTERNAL_END_OF_INPUT; character = FlUrlInternalReadDecodedByte(&reader, 0))
	{
		FlUrlInternalWriteByte(writer, (uint8_t)character);
	}
}

// Writes the UTF-8 encoding of U+FFFD REPLACEMENT CHARACTER.
static void FlUrlInternalWriteReplacementCharacter(_Inout_ FlUrlInternalStringWriter* writer)
{
	for (size_t n = sizeof(FL_URL_INTERNAL_REPLACEMENT_CHARACTER), i = 0; i < n; i++)
	{
		FlUrlInternalWriteByte(writer, FL_URL_INTERNAL_REPLACEMENT_CHARACTER[i]);
	}
}

/*
	Writes a name or a value of a query parameter decoded as the application/x-www-form-urlencoded parser
	decodes it: every plus sign of the range is read as a space, the percent-encoded octets are decoded,
	and the bytes are decoded as UTF-8 by the UTF-8 decoder of the WHATWG Encoding Standard, which
	replaces every invalid sequence with one U+FFFD REPLACEMENT CHARACTER and then reads again the byte
	that made the sequence invalid. A valid sequence is written as its own bytes, which are its encoding.
*/
static void FlUrlInternalWriteFormDecodedRange(_Inout_ FlUrlInternalStringWriter* writer, _In_ const FlUrlInternalRange* range)
{
	FlUrlInternalRangeReader reader;
	FlUrlInternalOpenRange(range, &reader);
	uint8_t sequence[FL_URL_INTERNAL_UTF8_MAX_SEQUENCE_LENGTH];
	size_t sequenceLength = 0;
	size_t bytesNeeded = 0;
	int lowerBoundary = FL_URL_INTERNAL_UTF8_FIRST_CONTINUATION_BYTE;
	int upperBoundary = FL_URL_INTERNAL_UTF8_LAST_CONTINUATION_BYTE;
	int byte = FlUrlInternalReadDecodedByte(&reader, 1);
	for (;;)
	{
		if (byte == FL_URL_INTERNAL_END_OF_INPUT)
		{
			if (bytesNeeded != 0)
			{
				FlUrlInternalWriteReplacementCharacter(writer);
			}
			break;
		}

		if (bytesNeeded == 0)
		{
			if (byte < FL_URL_INTERNAL_ASCII_LIMIT)
			{
				FlUrlInternalWriteByte(writer, (uint8_t)byte);
			}
			else if (byte >= FL_URL_INTERNAL_UTF8_FIRST_TWO_BYTE_LEAD && byte <= FL_URL_INTERNAL_UTF8_LAST_TWO_BYTE_LEAD)
			{
				bytesNeeded = 1;
			}
			else if (byte >= FL_URL_INTERNAL_UTF8_FIRST_THREE_BYTE_LEAD && byte <= FL_URL_INTERNAL_UTF8_LAST_THREE_BYTE_LEAD)
			{
				if (byte == FL_URL_INTERNAL_UTF8_FIRST_THREE_BYTE_LEAD)
				{
					lowerBoundary = FL_URL_INTERNAL_UTF8_E0_FIRST_CONTINUATION_BYTE;
				}
				else if (byte == FL_URL_INTERNAL_UTF8_SURROGATE_THREE_BYTE_LEAD)
				{
					upperBoundary = FL_URL_INTERNAL_UTF8_ED_LAST_CONTINUATION_BYTE;
				}
				bytesNeeded = 2;
			}
			else if (byte >= FL_URL_INTERNAL_UTF8_FIRST_FOUR_BYTE_LEAD && byte <= FL_URL_INTERNAL_UTF8_LAST_FOUR_BYTE_LEAD)
			{
				if (byte == FL_URL_INTERNAL_UTF8_FIRST_FOUR_BYTE_LEAD)
				{
					lowerBoundary = FL_URL_INTERNAL_UTF8_F0_FIRST_CONTINUATION_BYTE;
				}
				else if (byte == FL_URL_INTERNAL_UTF8_LAST_FOUR_BYTE_LEAD)
				{
					upperBoundary = FL_URL_INTERNAL_UTF8_F4_LAST_CONTINUATION_BYTE;
				}
				bytesNeeded = 3;
			}
			else
			{
				FlUrlInternalWriteReplacementCharacter(writer);
			}
			if (bytesNeeded != 0)
			{
				sequence[0] = (uint8_t)byte;
				sequenceLength = 1;
			}
			byte = FlUrlInternalReadDecodedByte(&reader, 1);
			continue;
		}

		if (byte < lowerBoundary || byte > upperBoundary)
		{
			// The sequence is invalid. It is replaced, and the byte is read again as the beginning of the
			// next sequence.
			sequenceLength = 0;
			bytesNeeded = 0;
			lowerBoundary = FL_URL_INTERNAL_UTF8_FIRST_CONTINUATION_BYTE;
			upperBoundary = FL_URL_INTERNAL_UTF8_LAST_CONTINUATION_BYTE;
			FlUrlInternalWriteReplacementCharacter(writer);
			continue;
		}

		lowerBoundary = FL_URL_INTERNAL_UTF8_FIRST_CONTINUATION_BYTE;
		upperBoundary = FL_URL_INTERNAL_UTF8_LAST_CONTINUATION_BYTE;
		sequence[sequenceLength] = (uint8_t)byte;
		++sequenceLength;
		if (sequenceLength == bytesNeeded + 1)
		{
			for (size_t i = 0; i != sequenceLength; ++i)
			{
				FlUrlInternalWriteByte(writer, sequence[i]);
			}
			sequenceLength = 0;
			bytesNeeded = 0;
		}
		byte = FlUrlInternalReadDecodedByte(&reader, 1);
	}
}

// Ends a string of the parsed URL that began at stringBegin with a terminating null character, and
// writes its length and its address. The address is NULL when the writer only measures.
static void FlUrlInternalEndString(_Inout_ FlUrlInternalStringWriter* writer, _In_ size_t stringBegin, _Out_ size_t* textLength, _Outptr_result_maybenull_ char** text)
{
	*textLength = writer->offset - stringBegin;
	FlUrlInternalWriteByte(writer, 0);
	*text = (writer->strings != NULL && stringBegin < writer->capacity) ? (writer->strings + stringBegin) : NULL;
}

/*
	Walks every string of a parsed URL in the order in which the strings are stored: the components, the
	decoded path segments and the decoded query parameters. It writes the lengths and the addresses of
	the strings, the counts of the segments and the parameters, the addresses of the tables and the
	other fields of the record to parsedUrl.

	When the writer only measures, segmentTable and parameterTable are NULL, the capacities are the
	limits of FlUrl.h, and parsedUrl is a structure of the caller that receives the counts, with NULL
	addresses. Otherwise the tables and the capacities are those of the parsed URL that the measuring
	walk measured. Both walks are this same code over the same record, so the writing walk writes
	exactly what the measuring walk measured.

	Returns zero when the path or the query exceeds its capacity.
*/
static int FlUrlInternalWalkStrings(_In_ const FlUrlInternalRecord* record, _In_ size_t segmentCapacity, _Out_writes_opt_(segmentCapacity) FlParsedUrlPathSegment* segmentTable, _In_ size_t parameterCapacity, _Out_writes_opt_(parameterCapacity) FlParsedUrlQueryParameter* parameterTable, _Inout_ FlUrlInternalStringWriter* writer, _Inout_ FlParsedUrl* parsedUrl)
{
	size_t stringBegin = writer->offset;
	FlUrlInternalWriteLowercaseRange(writer, &record->scheme);
	FlUrlInternalEndString(writer, stringBegin, &parsedUrl->schemeLength, &parsedUrl->scheme);

	stringBegin = writer->offset;
	FlUrlInternalWriteEncodedRange(writer, &record->username, FL_URL_INTERNAL_ENCODE_SET_USERINFO);
	FlUrlInternalEndString(writer, stringBegin, &parsedUrl->usernameLength, &parsedUrl->username);

	stringBegin = writer->offset;
	FlUrlInternalWriteEncodedRange(writer, &record->password, FL_URL_INTERNAL_ENCODE_SET_USERINFO);
	FlUrlInternalEndString(writer, stringBegin, &parsedUrl->passwordLength, &parsedUrl->password);

	parsedUrl->hostLength = 0;
	parsedUrl->host = NULL;
	if (record->hostType != FL_URL_HOST_TYPE_NONE)
	{
		stringBegin = writer->offset;
		switch (record->hostType)
		{
			case FL_URL_HOST_TYPE_EMPTY:
				break;
			case FL_URL_HOST_TYPE_DOMAIN:
				FlUrlInternalWriteDomain(writer, &record->host);
				break;
			case FL_URL_HOST_TYPE_OPAQUE:
				FlUrlInternalWriteEncodedRange(writer, &record->host, FL_URL_INTERNAL_ENCODE_SET_C0_CONTROL);
				break;
			case FL_URL_HOST_TYPE_IPV4:
				FlUrlInternalWriteIpv4Address(writer, record->hostAddress);
				break;
			case FL_URL_HOST_TYPE_IPV6:
				FlUrlInternalWriteIpv6Address(writer, record->hostAddress);
				break;
			default:
				FL_URL_INTERNAL_UNREACHABLE();
		}
		FlUrlInternalEndString(writer, stringBegin, &parsedUrl->hostLength, &parsedUrl->host);
	}

	stringBegin = writer->offset;
	if (record->hasOpaquePath)
	{
		FlUrlInternalWriteOpaquePath(writer, &record->opaquePath);
	}
	else
	{
		for (size_t n = record->pathSegmentCount, i = 0; i < n; i++)
		{
			FlUrlInternalWriteByte(writer, FL_URL_INTERNAL_CHARACTER_SLASH);
			FlUrlInternalWriteEncodedRange(writer, &record->pathSegments[i], FL_URL_INTERNAL_ENCODE_SET_PATH);
		}
	}
	FlUrlInternalEndString(writer, stringBegin, &parsedUrl->pathLength, &parsedUrl->path);

	parsedUrl->queryLength = 0;
	parsedUrl->query = NULL;
	if (record->query.text != NULL)
	{
		stringBegin = writer->offset;
		FlUrlInternalWriteEncodedRange(writer, &record->query, FlUrlInternalIsSpecial(record) ? FL_URL_INTERNAL_ENCODE_SET_SPECIAL_QUERY : FL_URL_INTERNAL_ENCODE_SET_QUERY);
		FlUrlInternalEndString(writer, stringBegin, &parsedUrl->queryLength, &parsedUrl->query);
	}

	parsedUrl->fragmentLength = 0;
	parsedUrl->fragment = NULL;
	if (record->fragment.text != NULL)
	{
		stringBegin = writer->offset;
		FlUrlInternalWriteEncodedRange(writer, &record->fragment, FL_URL_INTERNAL_ENCODE_SET_FRAGMENT);
		FlUrlInternalEndString(writer, stringBegin, &parsedUrl->fragmentLength, &parsedUrl->fragment);
	}

	// The path segments, which an opaque path does not have.
	size_t segmentCount = record->hasOpaquePath ? 0 : record->pathSegmentCount;
	if (segmentCount > segmentCapacity)
	{
		return 0;
	}
	for (size_t i = 0; i != segmentCount; ++i)
	{
		size_t textLength = 0;
		char* text = NULL;
		stringBegin = writer->offset;
		FlUrlInternalWritePercentDecodedRange(writer, &record->pathSegments[i]);
		FlUrlInternalEndString(writer, stringBegin, &textLength, &text);
		if (segmentTable != NULL)
		{
			segmentTable[i].textLength = textLength;
			segmentTable[i].text = text;
		}
	}
	parsedUrl->pathSegmentCount = segmentCount;
	parsedUrl->pathSegmentTable = (segmentCount != 0) ? segmentTable : NULL;

	// The query parameters. The query is split at its ampersands into pieces, skipping the empty ones,
	// and every piece at its first equals sign into a name and a value.
	size_t parameterCount = 0;
	if (record->query.text != NULL)
	{
		const uint8_t* query = record->query.text;
		size_t queryEnd = record->query.end;
		size_t pieceBegin = record->query.begin;
		while (pieceBegin < queryEnd)
		{
			size_t pieceEnd = pieceBegin;
			while (pieceEnd < queryEnd && query[pieceEnd] != FL_URL_INTERNAL_CHARACTER_AMPERSAND)
			{
				++pieceEnd;
			}

			if (FlUrlInternalSkipTabsAndNewlines(query, pieceBegin, pieceEnd) < pieceEnd)
			{
				if (parameterCount == parameterCapacity)
				{
					return 0;
				}
				size_t nameEnd = pieceBegin;
				while (nameEnd < pieceEnd && query[nameEnd] != FL_URL_INTERNAL_CHARACTER_EQUALS_SIGN)
				{
					++nameEnd;
				}
				FlUrlInternalRange name = FlUrlInternalMakeRange(query, pieceBegin, nameEnd);
				FlUrlInternalRange value = FlUrlInternalMakeRange(query, (nameEnd < pieceEnd) ? (nameEnd + 1) : pieceEnd, pieceEnd);

				size_t nameLength = 0;
				char* nameText = NULL;
				size_t valueLength = 0;
				char* valueText = NULL;
				stringBegin = writer->offset;
				FlUrlInternalWriteFormDecodedRange(writer, &name);
				FlUrlInternalEndString(writer, stringBegin, &nameLength, &nameText);
				stringBegin = writer->offset;
				FlUrlInternalWriteFormDecodedRange(writer, &value);
				FlUrlInternalEndString(writer, stringBegin, &valueLength, &valueText);
				if (parameterTable != NULL)
				{
					parameterTable[parameterCount].nameLength = nameLength;
					parameterTable[parameterCount].name = nameText;
					parameterTable[parameterCount].valueLength = valueLength;
					parameterTable[parameterCount].value = valueText;
				}
				++parameterCount;
			}

			pieceBegin = pieceEnd + 1;
		}
	}
	parsedUrl->queryParameterCount = parameterCount;
	parsedUrl->queryParameterTable = (parameterCount != 0) ? parameterTable : NULL;

	parsedUrl->hostType = record->hostType;
	parsedUrl->hasPort = record->hasPort;
	parsedUrl->port = record->hasPort ? record->port : 0;
	parsedUrl->hasOpaquePath = record->hasOpaquePath;
	memcpy(parsedUrl->hostAddress, record->hostAddress, FL_URL_HOST_ADDRESS_SIZE);
	return 1;
}

// Measures the parsed URL of a record, filling the layout. Returns zero when the record exceeds a
// limit of FlUrl.h.
static int FlUrlInternalMeasureParsedUrl(_In_ const FlUrlInternalRecord* record, _Out_ FlUrlInternalLayout* layout)
{
	memset(layout, 0, sizeof(FlUrlInternalLayout));
	FlParsedUrl measuredUrl;
	memset(&measuredUrl, 0, sizeof(FlParsedUrl));
	FlUrlInternalStringWriter writer = { NULL, 0, SIZE_MAX };
	if (!FlUrlInternalWalkStrings(record, FL_URL_MAX_PATH_SEGMENT_COUNT, NULL, FL_URL_MAX_QUERY_PARAMETER_COUNT, NULL, &writer, &measuredUrl))
	{
		return 0;
	}
	layout->pathSegmentCount = measuredUrl.pathSegmentCount;
	layout->queryParameterCount = measuredUrl.queryParameterCount;
	layout->stringsSize = writer.offset;
	return 1;
}

// Returns the offset of the table of query parameters of a parsed URL, which follows the table of
// path segments, which follows the FlParsedUrl structure.
static size_t FlUrlInternalGetQueryParameterTableOffset(_In_ const FlUrlInternalLayout* layout)
{
	return sizeof(FlParsedUrl) + (layout->pathSegmentCount * sizeof(FlParsedUrlPathSegment));
}

// Returns the offset of the strings of a parsed URL, which follow the table of query parameters.
static size_t FlUrlInternalGetStringsOffset(_In_ const FlUrlInternalLayout* layout)
{
	return FlUrlInternalGetQueryParameterTableOffset(layout) + (layout->queryParameterCount * sizeof(FlParsedUrlQueryParameter));
}

// Returns the size of a parsed URL, which ends with its strings.
static size_t FlUrlInternalGetParsedUrlSize(_In_ const FlUrlInternalLayout* layout)
{
	return FlUrlInternalGetStringsOffset(layout) + layout->stringsSize;
}

/*
	Writes the parsed URL of a record, which the layout describes, into the buffer, whose size must be
	the size of the parsed URL. Every byte of the parsed URL is written, padding included.

	Returns zero when the writing walk does not write what the measuring walk measured, which is
	possible only when the input has been modified since it was measured. The walk never writes outside
	the parsed URL in that case either.
*/
static int FlUrlInternalWriteParsedUrl(_In_ const FlUrlInternalRecord* record, _In_ const FlUrlInternalLayout* layout, _In_ size_t parsedUrlSize, _Out_writes_bytes_(parsedUrlSize) FlParsedUrl* parsedUrl)
{
	assert(parsedUrlSize == FlUrlInternalGetParsedUrlSize(layout));
	uint8_t* output = (uint8_t*)parsedUrl;
	memset(output, 0, parsedUrlSize);

	FlParsedUrlPathSegment* segmentTable = (layout->pathSegmentCount != 0) ? (FlParsedUrlPathSegment*)(output + sizeof(FlParsedUrl)) : NULL;
	FlParsedUrlQueryParameter* parameterTable = (layout->queryParameterCount != 0) ? (FlParsedUrlQueryParameter*)(output + FlUrlInternalGetQueryParameterTableOffset(layout)) : NULL;
	FlUrlInternalStringWriter writer = { (char*)(output + FlUrlInternalGetStringsOffset(layout)), 0, layout->stringsSize };

	return FlUrlInternalWalkStrings(record, layout->pathSegmentCount, segmentTable, layout->queryParameterCount, parameterTable, &writer, parsedUrl) &&
		parsedUrl->pathSegmentCount == layout->pathSegmentCount &&
		parsedUrl->queryParameterCount == layout->queryParameterCount &&
		writer.offset == layout->stringsSize;
}

HRESULT FlParseUrl(
	_In_ size_t urlLength,
	_In_reads_opt_(urlLength) _When_(urlLength != 0, _Pre_notnull_) const char* url,
	_In_ size_t baseUrlLength,
	_In_reads_opt_(baseUrlLength) _When_(baseUrlLength != 0, _Pre_notnull_) const char* baseUrl,
	_In_ size_t parsedUrlBufferSize,
	_Out_writes_bytes_to_opt_(parsedUrlBufferSize, *parsedUrlSize) _When_(parsedUrlBufferSize != 0, _Pre_notnull_) FlParsedUrl* parsedUrlBuffer,
	_Out_ size_t* parsedUrlSize)
{
	assert(parsedUrlSize != NULL);
	if (parsedUrlSize == NULL)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	*parsedUrlSize = 0;

	assert(url != NULL || urlLength == 0);
	if (url == NULL && urlLength != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	assert(baseUrl != NULL || baseUrlLength == 0);
	if (baseUrl == NULL && baseUrlLength != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	assert(parsedUrlBuffer != NULL || parsedUrlBufferSize == 0);
	if (parsedUrlBuffer == NULL && parsedUrlBufferSize != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The parsed URL is written through pointers to its structures, so the buffer must be aligned for
	// them.
	assert(((uintptr_t)parsedUrlBuffer % FL_URL_INTERNAL_PARSED_URL_ALIGNMENT) == 0);
	if (((uintptr_t)parsedUrlBuffer % FL_URL_INTERNAL_PARSED_URL_ALIGNMENT) != 0)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	if (urlLength > FL_URL_MAX_LENGTH || baseUrlLength > FL_URL_MAX_LENGTH)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	const uint8_t* urlData = (url != NULL) ? (const uint8_t*)url : FL_URL_INTERNAL_EMPTY_URL;
	const uint8_t* baseUrlData = (const uint8_t*)baseUrl;
	if (!FlUrlInternalIsValidUtf8(urlLength, urlData) || (baseUrlData != NULL && !FlUrlInternalIsValidUtf8(baseUrlLength, baseUrlData)))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	// The base URL is parsed first, without a base URL of its own, and the URL is then parsed against
	// it. The parsed URL is measured before anything is written, so that nothing is written to a buffer
	// that is too small.
	FlUrlInternalRecord baseRecord;
	FlUrlInternalRecord record;
	const FlUrlInternalRecord* base = NULL;
	if (baseUrlData != NULL)
	{
		if (!FlUrlInternalParseRecord(baseUrlLength, baseUrlData, NULL, &baseRecord))
		{
			return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
		}
		base = &baseRecord;
	}
	FlUrlInternalLayout layout;
	if (!FlUrlInternalParseRecord(urlLength, urlData, base, &record) || !FlUrlInternalMeasureParsedUrl(&record, &layout))
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}

	size_t requiredSize = FlUrlInternalGetParsedUrlSize(&layout);
	assert(requiredSize <= FL_URL_MAX_PARSED_URL_SIZE);
	*parsedUrlSize = requiredSize;
	if (parsedUrlBufferSize < requiredSize)
	{
		return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
	}

	if (!FlUrlInternalWriteParsedUrl(&record, &layout, requiredSize, parsedUrlBuffer))
	{
		*parsedUrlSize = 0;
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	return HRESULT_FROM_WIN32(ERROR_SUCCESS);
}

#ifdef __cplusplus
}
#endif // __cplusplus
