/*
	URL parser unit tests by Santtu S. Nyman.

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

		Unit tests for FlParseUrl.

		The tests are written against the contract documented in FlUrl.h, which is the basic URL parser
		of the WHATWG URL Standard with the differences that FlUrl.h lists, rather than against the
		implementation. The expected results were derived from the algorithms of the standard by hand.
		Most cases give the URL that a browser would serialize the parsed URL to, which this file builds
		from the components with the URL serializer of the standard.

		The input of the parser is untrusted, so many of the cases are attempts to break it: malformed
		hosts, ports and UTF-8, inputs at and over every limit, randomly mutated URLs, and inputs that end
		right before memory that can not be read. Every parsed URL is checked against the invariants that
		FlUrl.h states for every parsed URL, in addition to the values that the case expects, and the
		mutated URLs are also checked to parse to the same URL again from their serialization, as the
		standard requires.

		Test data with non-ASCII bytes is written with hexadecimal escapes, so that the source file does
		not depend on the character encoding the compiler reads it in. A string literal is split after a
		hexadecimal escape that a hexadecimal digit follows, because the escape would otherwise take the
		digit in.
*/

#include "FlUt.h"
#include "../include/FlUrl.h"
#include "../include/FlHttp.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
// The buffer bounds test places its buffers next to pages that can not be accessed, which it gets from
// the virtual memory functions of the operating system.
#include <Windows.h>
#endif // _WIN32

// ---------------------------------------------------------------------------
// Expected results and test helpers
// ---------------------------------------------------------------------------

#define FL_URL_UT_RESULT_SUCCESS HRESULT_FROM_WIN32(ERROR_SUCCESS)
#define FL_URL_UT_RESULT_INVALID_DATA HRESULT_FROM_WIN32(ERROR_INVALID_DATA)
#define FL_URL_UT_RESULT_INSUFFICIENT_BUFFER HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)

// Byte value that the buffers of parsed URLs are filled with before a call, so that a call that writes
// where it must not is noticed.
#define FL_URL_UT_POISON_BYTE 0xA5

// Value written to the size output before every call, so that a call that fails to write it is
// noticed instead of accidentally passing.
#define FL_URL_UT_POISON_SIZE ((size_t)~(size_t)0)

// Largest number of path segments or query parameters that a table driven case expects.
#define FL_URL_UT_MAX_EXPECTED_ITEM_COUNT 8

// Size of the buffer that a parsed URL is serialized into. Every serialized URL of the cases fits in
// it, and so does every serialized mutated URL, whose components are made of at most a few hundred
// bytes of input.
#define FL_URL_UT_HREF_BUFFER_SIZE 0x4000

// Printable ASCII characters lie from the space up to the tilde. Failure messages print every other
// byte as a hexadecimal escape.
#define FL_URL_UT_FIRST_PRINTABLE_CHARACTER 0x20
#define FL_URL_UT_LAST_PRINTABLE_CHARACTER 0x7E

// Number of bytes of an IPv4 address in the binary form of a host.
#define FL_URL_UT_IPV4_ADDRESS_SIZE 4

// Number of bytes after a parsed URL in the buffer of the exact size case, which must not be written.
#define FL_URL_UT_GUARD_SIZE 0x40

// Size of the buffer that the HTTP server test builds the base URL of a request in. The Host fields of
// its requests are short.
#define FL_URL_UT_BASE_URL_BUFFER_SIZE 0x200

// Number of randomly mutated URLs parsed by the mutation sweep.
#define FL_URL_UT_MUTATION_ITERATION_COUNT 20000

// Size of the working buffer of the mutation sweep. Every seed URL with its mutations fits in it.
#define FL_URL_UT_MUTATION_BUFFER_SIZE 0x100

// Largest number of mutations applied to one seed URL by the mutation sweep.
#define FL_URL_UT_MAX_MUTATION_COUNT 4

// Number of kinds of mutation of the mutation sweep: replacing, inserting and deleting a byte, and
// truncating the URL.
#define FL_URL_UT_MUTATION_KIND_COUNT 4
#define FL_URL_UT_MUTATION_KIND_REPLACE 0
#define FL_URL_UT_MUTATION_KIND_INSERT 1
#define FL_URL_UT_MUTATION_KIND_DELETE 2
#define FL_URL_UT_MUTATION_KIND_TRUNCATE 3

// Seed of the pseudo random sequence of the mutation sweep. It is fixed, so every run of the test
// parses the same URLs.
#define FL_URL_UT_MUTATION_RANDOM_SEED 0x13579BDFU

// Shift counts of the xorshift32 pseudo random number generator of Marsaglia.
#define FL_URL_UT_XORSHIFT_FIRST_SHIFT 13
#define FL_URL_UT_XORSHIFT_SECOND_SHIFT 17
#define FL_URL_UT_XORSHIFT_THIRD_SHIFT 5

// Marks "no failing item seen" in the sweeps that report the first item that went wrong.
#define FL_URL_UT_NO_FAILING_ITERATION ((size_t)~(size_t)0)

// The bytes the mutation sweep inserts into URLs and replaces bytes of URLs with: the delimiters of
// URLs, characters that are close to them or that browsers repair, bytes that begin and continue
// UTF-8 sequences, control characters and a null byte.
static const char FL_URL_UT_MUTATION_ALPHABET[] = ":/\\?#[]@!$&'()*+,;=%-._~09afAFgxX \t\n\x7F\x80\xBF\xC2\xC3\xE2\xED\xF0\xF4\xFF|^`{}\"<>\0";

// A URL and the base URL it is parsed against, or NULL when it has none.
typedef struct
{
	const char* url;
	const char* baseUrl;
} FlUrlUtSeed;

// Seed URLs of the mutation sweep, the determinism test and the buffer bounds test.
static const FlUrlUtSeed FL_URL_UT_SEEDS[] =
{
	{ "http://user:pw@example.com:8080/a/b?x=1&y=2#frag", NULL },
	{ "https://[2001:db8::1]:443/p%20q/r?a+b=c%2Bd#f", NULL },
	{ "HTTP:\\\\Example.COM\\a\\..\\b?q= 1", NULL },
	{ "mailto:user@example.org?subject=hi there", NULL },
	{ "../c/./d?q=%E2%82%AC#x", "http://a/b/c/d;p?q" },
	{ "urn:isbn:0451450523", NULL },
	{ "http://127.1:80/\xE3\x83\x91\xE3\x82\xB9?\xE5\x80\xA4=%FF#x", NULL },
	{ "file:///C|/Windows/../x", NULL },
	{ "D:/y", "file:///C:/a/b" },
	{ "?a=1&&b&c=x=y&d+e=%2B", "https://h/p" },
	{ "//[::ffff:1.2.3.4]:65535", "wss://h/" },
	{ "s://h:/a\\b", NULL },
	{ "  \thttp://a@b@c/%2e%2E/x\n", NULL },
	{ "web+demo:/.//not-a-host/", NULL },
	{ "foo://0x7f.1/?'#'", NULL },
	{ "http://0x7f.1/?'#'", NULL },
	{ "sc:a b ?c", NULL },
	{ "#frag", "sc:opaque" }
};

// Returns the next value of a xorshift32 pseudo random sequence.
static uint32_t FlUrlUtNextRandom(_Inout_ uint32_t* state)
{
	uint32_t value = *state;
	value ^= value << FL_URL_UT_XORSHIFT_FIRST_SHIFT;
	value ^= value >> FL_URL_UT_XORSHIFT_SECOND_SHIFT;
	value ^= value << FL_URL_UT_XORSHIFT_THIRD_SHIFT;
	*state = value;
	return value;
}

// Prints a string of a failure line, with every byte that is not printable ASCII written as a
// hexadecimal escape. Long strings are cut short.
static void FlUrlUtPrintEscaped(_In_ size_t textLength, _In_reads_(textLength) const char* text)
{
	static const size_t maxPrintedLength = 0x100;
	putchar('"');
	for (size_t i = 0; i != textLength && i != maxPrintedLength; ++i)
	{
		uint8_t character = (uint8_t)text[i];
		if (character >= FL_URL_UT_FIRST_PRINTABLE_CHARACTER && character <= FL_URL_UT_LAST_PRINTABLE_CHARACTER && character != '"' && character != '\\')
		{
			putchar((int)character);
		}
		else
		{
			printf("\\x%02X", (unsigned int)character);
		}
	}
	fputs((textLength > maxPrintedLength) ? "...\"" : "\"", stdout);
}

// Prints a failure line that names the test, the reason, the URL and the base URL.
static void FlUrlUtPrintFailure(_In_ const char* testName, _In_ const char* reason, _In_ size_t urlLength, _In_reads_opt_(urlLength) const char* url, _In_ size_t baseUrlLength, _In_reads_opt_(baseUrlLength) const char* baseUrl)
{
	printf("FAIL [%s]: %s, URL ", testName, reason);
	FlUrlUtPrintEscaped(urlLength, (url != NULL) ? url : "");
	if (baseUrl != NULL)
	{
		printf(", base URL ");
		FlUrlUtPrintEscaped(baseUrlLength, baseUrl);
	}
	printf("\n");
}

// Counts one check, which fails when the condition is zero, and prints a failure line with the URL
// when it fails.
static void FlUrlUtCheckUrl(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ int condition, _In_ size_t urlLength, _In_reads_opt_(urlLength) const char* url, _In_ size_t baseUrlLength, _In_reads_opt_(baseUrlLength) const char* baseUrl, _In_ const char* reason, _In_ const char* testName)
{
	++(*testCount);
	if (!condition)
	{
		++(*failCount);
		FlUrlUtPrintFailure(testName, reason, urlLength, url, baseUrlLength, baseUrl);
	}
}

// Returns the length of a null terminated string, or zero for NULL.
static size_t FlUrlUtLength(_In_opt_z_ const char* text)
{
	return (text != NULL) ? strlen(text) : 0;
}

// Returns a non-zero value when every byte of the buffer is the poison byte.
static int FlUrlUtIsPoisoned(_In_ size_t bufferSize, _In_reads_bytes_(bufferSize) const void* buffer)
{
	const uint8_t* bytes = (const uint8_t*)buffer;
	if (bufferSize == 0)
	{
		return 1;
	}
	return bytes[0] == FL_URL_UT_POISON_BYTE && memcmp(bytes, bytes + 1, bufferSize - 1) == 0;
}

// Returns a non-zero value when a string of a parsed URL lies within the first parsedUrlSize bytes of
// the buffer together with its terminating null character. A NULL string with a length of zero is
// accepted when mayBeAbsent is non-zero.
static int FlUrlUtIsStringInBuffer(_In_ const FlParsedUrl* parsedUrl, _In_ size_t parsedUrlSize, _In_ size_t length, _In_opt_ const char* text, _In_ int mayBeAbsent)
{
	if (text == NULL)
	{
		return mayBeAbsent && length == 0;
	}

	// The addresses are compared as integers, because a pointer that is not inside the buffer can not be
	// compared with pointers into it.
	uintptr_t bufferBegin = (uintptr_t)parsedUrl;
	uintptr_t bufferEnd = bufferBegin + parsedUrlSize;
	uintptr_t textBegin = (uintptr_t)text;
	if (textBegin < bufferBegin + sizeof(FlParsedUrl) || textBegin >= bufferEnd || (size_t)(bufferEnd - textBegin) <= length)
	{
		return 0;
	}
	return text[length] == 0;
}

// Returns a non-zero value when a table of a parsed URL with count entries of entrySize bytes lies
// within the first parsedUrlSize bytes of the buffer and is aligned, or is NULL when count is zero.
static int FlUrlUtIsTableInBuffer(_In_ const FlParsedUrl* parsedUrl, _In_ size_t parsedUrlSize, _In_ size_t count, _In_opt_ const void* table, _In_ size_t entrySize)
{
	if (count == 0)
	{
		return table == NULL;
	}
	uintptr_t bufferBegin = (uintptr_t)parsedUrl;
	uintptr_t bufferEnd = bufferBegin + parsedUrlSize;
	uintptr_t tableBegin = (uintptr_t)table;
	if (tableBegin < bufferBegin + sizeof(FlParsedUrl) || tableBegin >= bufferEnd || (tableBegin % sizeof(size_t)) != 0)
	{
		return 0;
	}
	return (size_t)(bufferEnd - tableBegin) / entrySize >= count;
}

// Returns a non-zero value when a component of a parsed URL holds only printable ASCII characters,
// which percent-encoding leaves. A space is accepted only when mayHoldSpace is non-zero.
static int FlUrlUtIsComponentText(_In_ size_t length, _In_reads_opt_(length) const char* text, _In_ int mayHoldSpace)
{
	for (size_t i = 0; i != length; ++i)
	{
		uint8_t character = (uint8_t)text[i];
		if (character < FL_URL_UT_FIRST_PRINTABLE_CHARACTER || character > FL_URL_UT_LAST_PRINTABLE_CHARACTER || (character == ' ' && !mayHoldSpace))
		{
			return 0;
		}
	}
	return 1;
}

// Returns a non-zero value when the bytes are valid UTF-8: shortest encodings of code points that are
// not surrogates and not above U+10FFFF.
static int FlUrlUtIsValidUtf8(_In_ size_t length, _In_reads_opt_(length) const char* text)
{
	const uint8_t* bytes = (const uint8_t*)text;
	size_t i = 0;
	while (i < length)
	{
		uint8_t lead = bytes[i];
		size_t sequenceLength = 0;
		uint32_t value = 0;
		uint32_t smallestValue = 0;
		if (lead < 0x80)
		{
			++i;
			continue;
		}
		else if (lead >= 0xC2 && lead <= 0xDF)
		{
			sequenceLength = 2;
			value = lead & 0x1F;
			smallestValue = 0x80;
		}
		else if (lead >= 0xE0 && lead <= 0xEF)
		{
			sequenceLength = 3;
			value = lead & 0x0F;
			smallestValue = 0x800;
		}
		else if (lead >= 0xF0 && lead <= 0xF4)
		{
			sequenceLength = 4;
			value = lead & 0x07;
			smallestValue = 0x10000;
		}
		else
		{
			return 0;
		}
		if (length - i < sequenceLength)
		{
			return 0;
		}
		for (size_t j = 1; j != sequenceLength; ++j)
		{
			if ((bytes[i + j] & 0xC0) != 0x80)
			{
				return 0;
			}
			value = (value << 6) | (bytes[i + j] & 0x3F);
		}
		if (value < smallestValue || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))
		{
			return 0;
		}
		i += sequenceLength;
	}
	return 1;
}

// Returns a non-zero value when a string of a parsed URL equals the null terminated text.
static int FlUrlUtIsText(_In_ size_t length, _In_opt_ const char* text, _In_z_ const char* expected)
{
	size_t expectedLength = strlen(expected);
	return text != NULL && length == expectedLength && memcmp(text, expected, expectedLength) == 0;
}

// Returns a non-zero value when the scheme of a parsed URL is a special scheme.
static int FlUrlUtIsSpecialScheme(_In_ const FlParsedUrl* parsedUrl)
{
	static const char* const specialSchemes[] = { "ftp", "file", "http", "https", "ws", "wss" };
	for (size_t n = sizeof(specialSchemes) / sizeof(specialSchemes[0]), i = 0; i < n; i++)
	{
		if (FlUrlUtIsText(parsedUrl->schemeLength, parsedUrl->scheme, specialSchemes[i]))
		{
			return 1;
		}
	}
	return 0;
}

/*
	Returns a non-zero value when a parsed URL satisfies every invariant that FlUrl.h states for any
	parsed URL:
		- The size is at least the size of the structure and at most FL_URL_MAX_PARSED_URL_SIZE.
		- Every string and every table lies in the parsed URL, and every string is null terminated.
		- The scheme, the username, the password and the path are present, the host is absent exactly
		  when the host type says there is no host, and a URL without a host has no credentials and no
		  port. A port is zero when there is none.
		- The scheme is lowercase, and the components hold only printable ASCII characters, with spaces
		  only in an opaque path.
		- A URL with a special scheme has a host and a path that begins with a slash, and only a URL
		  with a special scheme has a domain.
		- An opaque path has no segments and no host, and a path that is not opaque has one segment for
		  every slash. No decoded segment is "." or "..".
		- The binary form of the host is zero unless the host is an IP address.
		- The counts are within the limits, a URL without a query has no parameters, and the parameters
		  are valid UTF-8.
*/
static int FlUrlUtIsParsedUrlConsistent(_In_ const FlParsedUrl* parsedUrl, _In_ size_t parsedUrlSize)
{
	if (parsedUrlSize < sizeof(FlParsedUrl) || parsedUrlSize > FL_URL_MAX_PARSED_URL_SIZE)
	{
		return 0;
	}

	if (!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, parsedUrl->schemeLength, parsedUrl->scheme, 0) ||
		!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, parsedUrl->usernameLength, parsedUrl->username, 0) ||
		!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, parsedUrl->passwordLength, parsedUrl->password, 0) ||
		!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, parsedUrl->hostLength, parsedUrl->host, 1) ||
		!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, parsedUrl->pathLength, parsedUrl->path, 0) ||
		!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, parsedUrl->queryLength, parsedUrl->query, 1) ||
		!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, parsedUrl->fragmentLength, parsedUrl->fragment, 1))
	{
		return 0;
	}

	if (parsedUrl->hostType != FL_URL_HOST_TYPE_NONE && parsedUrl->hostType != FL_URL_HOST_TYPE_EMPTY &&
		parsedUrl->hostType != FL_URL_HOST_TYPE_DOMAIN && parsedUrl->hostType != FL_URL_HOST_TYPE_OPAQUE &&
		parsedUrl->hostType != FL_URL_HOST_TYPE_IPV4 && parsedUrl->hostType != FL_URL_HOST_TYPE_IPV6)
	{
		return 0;
	}
	if ((parsedUrl->host == NULL) != (parsedUrl->hostType == FL_URL_HOST_TYPE_NONE) ||
		((parsedUrl->hostLength == 0) != (parsedUrl->hostType == FL_URL_HOST_TYPE_NONE || parsedUrl->hostType == FL_URL_HOST_TYPE_EMPTY)))
	{
		return 0;
	}
	if (parsedUrl->host == NULL && (parsedUrl->usernameLength != 0 || parsedUrl->passwordLength != 0 || parsedUrl->hasPort != 0))
	{
		return 0;
	}
	if (parsedUrl->hasPort == 0 && parsedUrl->port != 0)
	{
		return 0;
	}

	if (parsedUrl->schemeLength == 0 || parsedUrl->scheme[0] < 'a' || parsedUrl->scheme[0] > 'z')
	{
		return 0;
	}
	for (size_t n = parsedUrl->schemeLength, i = 1; i < n; i++)
	{
		char character = parsedUrl->scheme[i];
		if (!((character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') || character == '+' || character == '-' || character == '.'))
		{
			return 0;
		}
	}
	if (!FlUrlUtIsComponentText(parsedUrl->usernameLength, parsedUrl->username, 0) ||
		!FlUrlUtIsComponentText(parsedUrl->passwordLength, parsedUrl->password, 0) ||
		!FlUrlUtIsComponentText(parsedUrl->hostLength, parsedUrl->host, 0) ||
		!FlUrlUtIsComponentText(parsedUrl->pathLength, parsedUrl->path, parsedUrl->hasOpaquePath != 0) ||
		!FlUrlUtIsComponentText(parsedUrl->queryLength, parsedUrl->query, 0) ||
		!FlUrlUtIsComponentText(parsedUrl->fragmentLength, parsedUrl->fragment, 0))
	{
		return 0;
	}

	if (FlUrlUtIsSpecialScheme(parsedUrl))
	{
		int isFile = FlUrlUtIsText(parsedUrl->schemeLength, parsedUrl->scheme, "file");
		if (parsedUrl->hasOpaquePath || parsedUrl->pathLength == 0 || parsedUrl->path[0] != '/' ||
			parsedUrl->hostType == FL_URL_HOST_TYPE_NONE || parsedUrl->hostType == FL_URL_HOST_TYPE_OPAQUE ||
			(!isFile && parsedUrl->hostType == FL_URL_HOST_TYPE_EMPTY))
		{
			return 0;
		}
	}
	else if (parsedUrl->hostType == FL_URL_HOST_TYPE_DOMAIN)
	{
		return 0;
	}

	if (parsedUrl->hasOpaquePath)
	{
		if (parsedUrl->pathSegmentCount != 0 || parsedUrl->hostType != FL_URL_HOST_TYPE_NONE)
		{
			return 0;
		}
	}
	else
	{
		size_t slashCount = 0;
		for (size_t n = parsedUrl->pathLength, i = 0; i < n; i++)
		{
			slashCount += (parsedUrl->path[i] == '/') ? 1 : 0;
		}
		if (slashCount != parsedUrl->pathSegmentCount || (parsedUrl->pathLength != 0 && parsedUrl->path[0] != '/'))
		{
			return 0;
		}
	}

	size_t addressSize = (parsedUrl->hostType == FL_URL_HOST_TYPE_IPV4) ? FL_URL_UT_IPV4_ADDRESS_SIZE : ((parsedUrl->hostType == FL_URL_HOST_TYPE_IPV6) ? FL_URL_HOST_ADDRESS_SIZE : 0);
	for (size_t i = addressSize; i != FL_URL_HOST_ADDRESS_SIZE; ++i)
	{
		if (parsedUrl->hostAddress[i] != 0)
		{
			return 0;
		}
	}

	if (parsedUrl->pathSegmentCount > FL_URL_MAX_PATH_SEGMENT_COUNT || parsedUrl->queryParameterCount > FL_URL_MAX_QUERY_PARAMETER_COUNT)
	{
		return 0;
	}
	if (parsedUrl->query == NULL && parsedUrl->queryParameterCount != 0)
	{
		return 0;
	}
	if (!FlUrlUtIsTableInBuffer(parsedUrl, parsedUrlSize, parsedUrl->pathSegmentCount, parsedUrl->pathSegmentTable, sizeof(FlParsedUrlPathSegment)) ||
		!FlUrlUtIsTableInBuffer(parsedUrl, parsedUrlSize, parsedUrl->queryParameterCount, parsedUrl->queryParameterTable, sizeof(FlParsedUrlQueryParameter)))
	{
		return 0;
	}
	for (size_t n = parsedUrl->pathSegmentCount, i = 0; i < n; i++)
	{
		const FlParsedUrlPathSegment* segment = &parsedUrl->pathSegmentTable[i];
		if (!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, segment->textLength, segment->text, 0) ||
			FlUrlUtIsText(segment->textLength, segment->text, ".") || FlUrlUtIsText(segment->textLength, segment->text, ".."))
		{
			return 0;
		}
	}
	for (size_t n = parsedUrl->queryParameterCount, i = 0; i < n; i++)
	{
		const FlParsedUrlQueryParameter* parameter = &parsedUrl->queryParameterTable[i];
		if (!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, parameter->nameLength, parameter->name, 0) ||
			!FlUrlUtIsStringInBuffer(parsedUrl, parsedUrlSize, parameter->valueLength, parameter->value, 0) ||
			!FlUrlUtIsValidUtf8(parameter->nameLength, parameter->name) ||
			!FlUrlUtIsValidUtf8(parameter->valueLength, parameter->value))
		{
			return 0;
		}
	}
	return 1;
}

// Appends bytes to a serialized URL. When they do not fit, the length becomes FL_URL_UT_POISON_SIZE
// and stays so.
static void FlUrlUtAppend(_Inout_updates_(bufferSize) char* buffer, _In_ size_t bufferSize, _Inout_ size_t* length, _In_ size_t textLength, _In_reads_(textLength) const char* text)
{
	if (*length == FL_URL_UT_POISON_SIZE || bufferSize - *length <= textLength)
	{
		*length = FL_URL_UT_POISON_SIZE;
		return;
	}
	memcpy(buffer + *length, text, textLength);
	*length += textLength;
	buffer[*length] = 0;
}

// Appends a null terminated string to a serialized URL.
static void FlUrlUtAppendText(_Inout_updates_(bufferSize) char* buffer, _In_ size_t bufferSize, _Inout_ size_t* length, _In_z_ const char* text)
{
	FlUrlUtAppend(buffer, bufferSize, length, strlen(text), text);
}

/*
	Serializes a parsed URL by the URL serializer of the WHATWG URL Standard into the buffer and returns
	its length, or FL_URL_UT_POISON_SIZE when it does not fit.

	The serializer writes the scheme and a colon, then for a URL with a host two slashes, the
	credentials when there are any, the host, in square brackets when it is an IPv6 address, and the
	port when there is one, then "/." when the URL has no host and its path begins with an empty
	segment that another segment follows, then the path, the query and the fragment.
*/
static size_t FlUrlUtSerialize(_In_ const FlParsedUrl* parsedUrl, _In_ size_t bufferSize, _Out_writes_z_(bufferSize) char* buffer)
{
	size_t length = 0;
	buffer[0] = 0;
	FlUrlUtAppend(buffer, bufferSize, &length, parsedUrl->schemeLength, parsedUrl->scheme);
	FlUrlUtAppendText(buffer, bufferSize, &length, ":");
	if (parsedUrl->host != NULL)
	{
		FlUrlUtAppendText(buffer, bufferSize, &length, "//");
		if (parsedUrl->usernameLength != 0 || parsedUrl->passwordLength != 0)
		{
			FlUrlUtAppend(buffer, bufferSize, &length, parsedUrl->usernameLength, parsedUrl->username);
			if (parsedUrl->passwordLength != 0)
			{
				FlUrlUtAppendText(buffer, bufferSize, &length, ":");
				FlUrlUtAppend(buffer, bufferSize, &length, parsedUrl->passwordLength, parsedUrl->password);
			}
			FlUrlUtAppendText(buffer, bufferSize, &length, "@");
		}
		if (parsedUrl->hostType == FL_URL_HOST_TYPE_IPV6)
		{
			FlUrlUtAppendText(buffer, bufferSize, &length, "[");
		}
		FlUrlUtAppend(buffer, bufferSize, &length, parsedUrl->hostLength, parsedUrl->host);
		if (parsedUrl->hostType == FL_URL_HOST_TYPE_IPV6)
		{
			FlUrlUtAppendText(buffer, bufferSize, &length, "]");
		}
		if (parsedUrl->hasPort)
		{
			char portText[8];
			(void)snprintf(portText, sizeof(portText), ":%u", (unsigned int)parsedUrl->port);
			FlUrlUtAppendText(buffer, bufferSize, &length, portText);
		}
	}
	else if (!parsedUrl->hasOpaquePath && parsedUrl->pathLength >= 2 && parsedUrl->path[0] == '/' && parsedUrl->path[1] == '/')
	{
		FlUrlUtAppendText(buffer, bufferSize, &length, "/.");
	}
	FlUrlUtAppend(buffer, bufferSize, &length, parsedUrl->pathLength, parsedUrl->path);
	if (parsedUrl->query != NULL)
	{
		FlUrlUtAppendText(buffer, bufferSize, &length, "?");
		FlUrlUtAppend(buffer, bufferSize, &length, parsedUrl->queryLength, parsedUrl->query);
	}
	if (parsedUrl->fragment != NULL)
	{
		FlUrlUtAppendText(buffer, bufferSize, &length, "#");
		FlUrlUtAppend(buffer, bufferSize, &length, parsedUrl->fragmentLength, parsedUrl->fragment);
	}
	return length;
}

// Returns a non-zero value when two strings of parsed URLs are equal, or both absent.
static int FlUrlUtAreStringsEqual(_In_ size_t firstLength, _In_opt_ const char* first, _In_ size_t secondLength, _In_opt_ const char* second)
{
	if (first == NULL || second == NULL)
	{
		return first == NULL && second == NULL && firstLength == 0 && secondLength == 0;
	}
	return firstLength == secondLength && memcmp(first, second, firstLength) == 0;
}

// Returns a non-zero value when two parsed URLs have the same content.
static int FlUrlUtAreParsedUrlsEqual(_In_ const FlParsedUrl* first, _In_ const FlParsedUrl* second)
{
	if (!FlUrlUtAreStringsEqual(first->schemeLength, first->scheme, second->schemeLength, second->scheme) ||
		!FlUrlUtAreStringsEqual(first->usernameLength, first->username, second->usernameLength, second->username) ||
		!FlUrlUtAreStringsEqual(first->passwordLength, first->password, second->passwordLength, second->password) ||
		!FlUrlUtAreStringsEqual(first->hostLength, first->host, second->hostLength, second->host) ||
		!FlUrlUtAreStringsEqual(first->pathLength, first->path, second->pathLength, second->path) ||
		!FlUrlUtAreStringsEqual(first->queryLength, first->query, second->queryLength, second->query) ||
		!FlUrlUtAreStringsEqual(first->fragmentLength, first->fragment, second->fragmentLength, second->fragment) ||
		first->hostType != second->hostType || first->hasPort != second->hasPort || first->port != second->port ||
		first->hasOpaquePath != second->hasOpaquePath || memcmp(first->hostAddress, second->hostAddress, FL_URL_HOST_ADDRESS_SIZE) != 0 ||
		first->pathSegmentCount != second->pathSegmentCount || first->queryParameterCount != second->queryParameterCount)
	{
		return 0;
	}
	for (size_t n = first->pathSegmentCount, i = 0; i < n; i++)
	{
		if (!FlUrlUtAreStringsEqual(first->pathSegmentTable[i].textLength, first->pathSegmentTable[i].text, second->pathSegmentTable[i].textLength, second->pathSegmentTable[i].text))
		{
			return 0;
		}
	}
	for (size_t n = first->queryParameterCount, i = 0; i < n; i++)
	{
		const FlParsedUrlQueryParameter* firstParameter = &first->queryParameterTable[i];
		const FlParsedUrlQueryParameter* secondParameter = &second->queryParameterTable[i];
		if (!FlUrlUtAreStringsEqual(firstParameter->nameLength, firstParameter->name, secondParameter->nameLength, secondParameter->name) ||
			!FlUrlUtAreStringsEqual(firstParameter->valueLength, firstParameter->value, secondParameter->valueLength, secondParameter->value))
		{
			return 0;
		}
	}
	return 1;
}

/*
	Parses a URL against a base URL, which is absent when baseUrl is NULL, into a buffer of
	FL_URL_MAX_PARSED_URL_SIZE bytes, which is filled with poison bytes first, and checks that the
	result is the expected one.

	An accepted URL is checked against the invariants of every parsed URL. A rejected URL is checked to
	report a size of zero and to leave the buffer untouched. Returns a non-zero value when the URL was
	accepted.
*/
static int FlUrlUtParse(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t urlLength, _In_reads_opt_(urlLength) const char* url, _In_ size_t baseUrlLength, _In_reads_opt_(baseUrlLength) const char* baseUrl, _In_ HRESULT expectedResult, _Out_writes_bytes_(FL_URL_MAX_PARSED_URL_SIZE) FlParsedUrl* parsedUrl, _In_ const char* testName)
{
	memset(parsedUrl, FL_URL_UT_POISON_BYTE, FL_URL_MAX_PARSED_URL_SIZE);
	size_t parsedUrlSize = FL_URL_UT_POISON_SIZE;
	HRESULT result = FlParseUrl(urlLength, url, baseUrlLength, baseUrl, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &parsedUrlSize);

	FlUrlUtCheckUrl(testCount, failCount, result == expectedResult, urlLength, url, baseUrlLength, baseUrl, (expectedResult == FL_URL_UT_RESULT_SUCCESS) ? "URL rejected" : "URL accepted", testName);
	if (result == FL_URL_UT_RESULT_SUCCESS)
	{
		FlUrlUtCheckUrl(testCount, failCount, FlUrlUtIsParsedUrlConsistent(parsedUrl, parsedUrlSize), urlLength, url, baseUrlLength, baseUrl, "parsed URL inconsistent", testName);
	}
	else
	{
		FlUrlUtCheckUrl(testCount, failCount, parsedUrlSize == 0, urlLength, url, baseUrlLength, baseUrl, "size not zero", testName);
		FlUrlUtCheckUrl(testCount, failCount, FlUrlUtIsPoisoned(FL_URL_MAX_PARSED_URL_SIZE, parsedUrl), urlLength, url, baseUrlLength, baseUrl, "buffer written", testName);
	}
	return result == FL_URL_UT_RESULT_SUCCESS;
}

// Parses a null terminated URL against a null terminated base URL, or against none when baseUrl is
// NULL, as FlUrlUtParse does.
static int FlUrlUtParseText(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_z_ const char* url, _In_opt_z_ const char* baseUrl, _In_ HRESULT expectedResult, _Out_writes_bytes_(FL_URL_MAX_PARSED_URL_SIZE) FlParsedUrl* parsedUrl, _In_ const char* testName)
{
	return FlUrlUtParse(testCount, failCount, strlen(url), url, FlUrlUtLength(baseUrl), baseUrl, expectedResult, parsedUrl, testName);
}

// Allocates a buffer for a parsed URL of the largest size, and counts a failed check when the
// allocation fails.
static FlParsedUrl* FlUrlUtAllocateParsedUrl(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ const char* testName)
{
	FlParsedUrl* parsedUrl = (FlParsedUrl*)malloc(FL_URL_MAX_PARSED_URL_SIZE);
	FL_UT_CHECK(parsedUrl != NULL, testName);
	return parsedUrl;
}

// A URL, the base URL it is parsed against or NULL, and the URL that a browser serializes the result
// to, or NULL when the URL is rejected.
typedef struct
{
	const char* url;
	const char* baseUrl;
	const char* href;
} FlUrlUtHrefCase;

// Checks that every URL of the cases is accepted or rejected as expected, and that an accepted URL
// serializes to the expected URL.
static void FlUrlUtExpectHrefs(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t caseCount, _In_reads_(caseCount) const FlUrlUtHrefCase* cases, _In_ const char* testName)
{
	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, testName);
	char* href = (char*)malloc(FL_URL_UT_HREF_BUFFER_SIZE);
	FL_UT_CHECK(href != NULL, testName);
	if (parsedUrl == NULL || href == NULL)
	{
		free(parsedUrl);
		free(href);
		return;
	}

	for (size_t i = 0; i != caseCount; ++i)
	{
		const FlUrlUtHrefCase* expected = &cases[i];
		HRESULT expectedResult = (expected->href != NULL) ? FL_URL_UT_RESULT_SUCCESS : FL_URL_UT_RESULT_INVALID_DATA;
		if (FlUrlUtParseText(testCount, failCount, expected->url, expected->baseUrl, expectedResult, parsedUrl, testName) && expected->href != NULL)
		{
			size_t hrefLength = FlUrlUtSerialize(parsedUrl, FL_URL_UT_HREF_BUFFER_SIZE, href);
			int isEqual = hrefLength != FL_URL_UT_POISON_SIZE && strcmp(href, expected->href) == 0;
			FlUrlUtCheckUrl(testCount, failCount, isEqual, strlen(expected->url), expected->url, FlUrlUtLength(expected->baseUrl), expected->baseUrl, "unexpected URL", testName);
			if (!isEqual && hrefLength != FL_URL_UT_POISON_SIZE)
			{
				printf("    got ");
				FlUrlUtPrintEscaped(hrefLength, href);
				printf(", expected ");
				FlUrlUtPrintEscaped(strlen(expected->href), expected->href);
				printf("\n");
			}
		}
	}

	free(parsedUrl);
	free(href);
}

// Expands to the number of entries of an array.
#define FL_URL_UT_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

// The expected components of a URL. A component that the URL does not have is NULL.
typedef struct
{
	const char* url;
	const char* baseUrl;
	const char* scheme;
	const char* username;
	const char* password;
	FlUrlHostType hostType;
	const char* host;
	uint32_t hasPort;
	uint16_t port;
	const char* path;
	const char* query;
	const char* fragment;
	uint32_t hasOpaquePath;
} FlUrlUtComponentCase;

// Returns a non-zero value when a string of a parsed URL equals the expected null terminated string,
// or is absent when expected is NULL.
static int FlUrlUtIsStringEqual(_In_ size_t length, _In_opt_ const char* text, _In_opt_z_ const char* expected)
{
	if (expected == NULL)
	{
		return text == NULL && length == 0;
	}
	return FlUrlUtIsText(length, text, expected) && text[length] == 0;
}

// Returns a non-zero value when a string of a parsed URL equals the expected bytes.
static int FlUrlUtIsStringEqualToBytes(_In_ size_t length, _In_opt_ const char* text, _In_ size_t expectedLength, _In_reads_(expectedLength) const char* expected)
{
	return text != NULL && length == expectedLength && memcmp(text, expected, expectedLength) == 0 && text[length] == 0;
}

// The expected decoded path segments of a URL.
typedef struct
{
	const char* url;
	size_t segmentCount;
	const char* segments[FL_URL_UT_MAX_EXPECTED_ITEM_COUNT];
} FlUrlUtPathSegmentCase;

// The expected decoded query parameters of a URL.
typedef struct
{
	const char* url;
	size_t parameterCount;
	const char* names[FL_URL_UT_MAX_EXPECTED_ITEM_COUNT];
	const char* values[FL_URL_UT_MAX_EXPECTED_ITEM_COUNT];
} FlUrlUtQueryParameterCase;

// A URL whose query has one parameter, and the bytes of the decoded value of the parameter.
typedef struct
{
	const char* url;
	size_t valueLength;
	const char* value;
} FlUrlUtDecodedValueCase;

// Appends count repetitions of a null terminated piece to the text at length, and returns the new
// length.
static size_t FlUrlUtAppendRepeated(_Inout_ char* text, _In_ size_t length, _In_z_ const char* piece, _In_ size_t count)
{
	size_t pieceLength = strlen(piece);
	for (size_t i = 0; i != count; ++i)
	{
		memcpy(text + length, piece, pieceLength);
		length += pieceLength;
	}
	return length;
}

// ---------------------------------------------------------------------------
// Test cases
// ---------------------------------------------------------------------------

// Every field of URLs of every kind of host and path.
static void FlUrlUtComponents(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtComponentCase cases[] =
	{
		{ "http://user:pw@Example.COM:8080/a/b?x=1&y=2#frag", NULL, "http", "user", "pw", FL_URL_HOST_TYPE_DOMAIN, "example.com", 1, 8080, "/a/b", "x=1&y=2", "frag", 0 },
		{ "HTTPS://h", NULL, "https", "", "", FL_URL_HOST_TYPE_DOMAIN, "h", 0, 0, "/", NULL, NULL, 0 },
		{ "http://h/?", NULL, "http", "", "", FL_URL_HOST_TYPE_DOMAIN, "h", 0, 0, "/", "", NULL, 0 },
		{ "http://h/#", NULL, "http", "", "", FL_URL_HOST_TYPE_DOMAIN, "h", 0, 0, "/", NULL, "", 0 },
		{ "http://h:80", NULL, "http", "", "", FL_URL_HOST_TYPE_DOMAIN, "h", 0, 0, "/", NULL, NULL, 0 },
		{ "http://127.1/", NULL, "http", "", "", FL_URL_HOST_TYPE_IPV4, "127.0.0.1", 0, 0, "/", NULL, NULL, 0 },
		{ "http://[::1]:1/", NULL, "http", "", "", FL_URL_HOST_TYPE_IPV6, "::1", 1, 1, "/", NULL, NULL, 0 },
		{ "file:///C|/x", NULL, "file", "", "", FL_URL_HOST_TYPE_EMPTY, "", 0, 0, "/C:/x", NULL, NULL, 0 },
		{ "file://localhost/etc", NULL, "file", "", "", FL_URL_HOST_TYPE_EMPTY, "", 0, 0, "/etc", NULL, NULL, 0 },
		{ "foo://H:80", NULL, "foo", "", "", FL_URL_HOST_TYPE_OPAQUE, "H", 1, 80, "", NULL, NULL, 0 },
		{ "foo:///x", NULL, "foo", "", "", FL_URL_HOST_TYPE_EMPTY, "", 0, 0, "/x", NULL, NULL, 0 },
		{ "foo:/a", NULL, "foo", "", "", FL_URL_HOST_TYPE_NONE, NULL, 0, 0, "/a", NULL, NULL, 0 },
		{ "mailto:a@b?s#f", NULL, "mailto", "", "", FL_URL_HOST_TYPE_NONE, NULL, 0, 0, "a@b", "s", "f", 1 },
		{ "sc:", NULL, "sc", "", "", FL_URL_HOST_TYPE_NONE, NULL, 0, 0, "", NULL, NULL, 1 },
		{ "web+demo:/.//not-a-host/", NULL, "web+demo", "", "", FL_URL_HOST_TYPE_NONE, NULL, 0, 0, "//not-a-host/", NULL, NULL, 0 },
		{ "http://:p@h/", NULL, "http", "", "p", FL_URL_HOST_TYPE_DOMAIN, "h", 0, 0, "/", NULL, NULL, 0 },
		{ "#f", "http://u:p@h:81/a?q#old", "http", "u", "p", FL_URL_HOST_TYPE_DOMAIN, "h", 1, 81, "/a", "q", "f", 0 },
		{ "#f", "sc:x?q", "sc", "", "", FL_URL_HOST_TYPE_NONE, NULL, 0, 0, "x", "q", "f", 1 }
	};

	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtComponents_Allocation");
	if (parsedUrl == NULL)
	{
		return;
	}
	for (size_t n = FL_URL_UT_COUNT_OF(cases), i = 0; i < n; i++)
	{
		const FlUrlUtComponentCase* expected = &cases[i];
		if (FlUrlUtParseText(testCount, failCount, expected->url, expected->baseUrl, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtComponents"))
		{
			int isEqual = FlUrlUtIsStringEqual(parsedUrl->schemeLength, parsedUrl->scheme, expected->scheme) &&
				FlUrlUtIsStringEqual(parsedUrl->usernameLength, parsedUrl->username, expected->username) &&
				FlUrlUtIsStringEqual(parsedUrl->passwordLength, parsedUrl->password, expected->password) &&
				parsedUrl->hostType == expected->hostType &&
				FlUrlUtIsStringEqual(parsedUrl->hostLength, parsedUrl->host, expected->host) &&
				(parsedUrl->hasPort != 0) == (expected->hasPort != 0) &&
				parsedUrl->port == expected->port &&
				FlUrlUtIsStringEqual(parsedUrl->pathLength, parsedUrl->path, expected->path) &&
				FlUrlUtIsStringEqual(parsedUrl->queryLength, parsedUrl->query, expected->query) &&
				FlUrlUtIsStringEqual(parsedUrl->fragmentLength, parsedUrl->fragment, expected->fragment) &&
				(parsedUrl->hasOpaquePath != 0) == (expected->hasOpaquePath != 0);
			FlUrlUtCheckUrl(testCount, failCount, isEqual, strlen(expected->url), expected->url, FlUrlUtLength(expected->baseUrl), expected->baseUrl, "unexpected components", "FlUrlUtComponents");
		}
	}

	// The binary forms of IP addresses, in network byte order.
	static const uint8_t ipv4Address[FL_URL_HOST_ADDRESS_SIZE] = { 0xC0, 0xA8, 0x00, 0x01 };
	static const uint8_t ipv6Address[FL_URL_HOST_ADDRESS_SIZE] = { 0x20, 0x01, 0x0D, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0x01, 0x02, 0x03, 0x04 };
	static const uint8_t noAddress[FL_URL_HOST_ADDRESS_SIZE] = { 0 };
	if (FlUrlUtParseText(testCount, failCount, "http://192.168.1/", NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtComponents_Ipv4Address"))
	{
		FL_UT_CHECK(memcmp(parsedUrl->hostAddress, ipv4Address, FL_URL_HOST_ADDRESS_SIZE) == 0, "FlUrlUtComponents_Ipv4AddressBytes");
	}
	if (FlUrlUtParseText(testCount, failCount, "http://[2001:DB8::1.2.3.4]/", NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtComponents_Ipv6Address"))
	{
		FL_UT_CHECK(memcmp(parsedUrl->hostAddress, ipv6Address, FL_URL_HOST_ADDRESS_SIZE) == 0, "FlUrlUtComponents_Ipv6AddressBytes");
		FL_UT_CHECK(FlUrlUtIsStringEqual(parsedUrl->hostLength, parsedUrl->host, "2001:db8::102:304"), "FlUrlUtComponents_Ipv6AddressText");
	}
	if (FlUrlUtParseText(testCount, failCount, "http://example.com/", NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtComponents_DomainAddress"))
	{
		FL_UT_CHECK(memcmp(parsedUrl->hostAddress, noAddress, FL_URL_HOST_ADDRESS_SIZE) == 0, "FlUrlUtComponents_DomainAddressBytes");
	}

	free(parsedUrl);
}

// Removal of surrounding control characters and spaces, and of tabs and newlines anywhere.
static void FlUrlUtPreprocessing(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "  http://example.com/  ", NULL, "http://example.com/" },
		{ "\x01\x1F http://example.com/a\x01", NULL, "http://example.com/a" },
		{ "\t\r\nhttp://example.com/\t\r\n", NULL, "http://example.com/" },
		{ "ht\ttp://exa\nmple.com/p\ra\tth", NULL, "http://example.com/path" },
		{ "http://example.com/%4\t1", NULL, "http://example.com/%41" },
		{ "http://example.com:8\n0\t80/", NULL, "http://example.com:8080/" },
		{ "http://[::\t1]/", NULL, "http://[::1]/" },
		{ "http://example.com/a?b\tc#d\ne", NULL, "http://example.com/a?bc#de" },
		{ "sc:a \t?q", NULL, "sc:a%20?q" },
		{ "sc:a\t b", NULL, "sc:a b" },
		{ "\t", NULL, NULL },
		{ "   ", "http://a/b?c#d", "http://a/b?c" },
		{ "\x01\x02", NULL, NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtPreprocessing");
}

// Schemes, special schemes and the slashes before the host.
static void FlUrlUtSchemes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "HTTP://EXAMPLE.COM/", NULL, "http://example.com/" },
		{ "hTtPs://Example.Com", NULL, "https://example.com/" },
		{ "a:b", NULL, "a:b" },
		{ "A+b-c.d9:x", NULL, "a+b-c.d9:x" },
		{ "http:example.com", NULL, "http://example.com/" },
		{ "http:/example.com/", NULL, "http://example.com/" },
		{ "http:\\\\example.com\\a\\b", NULL, "http://example.com/a/b" },
		{ "http:\\/\\/example.com/", NULL, "http://example.com/" },
		{ "https:///example.com/", NULL, "https://example.com/" },
		{ "ws://h", NULL, "ws://h/" },
		{ "wss://h", NULL, "wss://h/" },
		{ "ftp://h", NULL, "ftp://h/" },
		{ "foo://h", NULL, "foo://h" },
		{ "foo:/a/../b", NULL, "foo:/b" },
		{ "foo:/", NULL, "foo:/" },
		{ "foo:////x", NULL, "foo:////x" },
		{ "http:", NULL, NULL },
		{ "http:/", NULL, NULL },
		{ "http://", NULL, NULL },
		{ "http:///", NULL, NULL },
		{ "http://?", NULL, NULL },
		{ "http://#", NULL, NULL },
		{ "1a:b", NULL, NULL },
		{ ":x", NULL, NULL },
		{ "-x:y", NULL, NULL },
		{ "h t:x", NULL, NULL },
		{ "", NULL, NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtSchemes");
}

// Usernames and passwords.
static void FlUrlUtCredentials(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "http://user:pass@example.com/", NULL, "http://user:pass@example.com/" },
		{ "http://a@b@c/", NULL, "http://a%40b@c/" },
		{ "http://@@h/", NULL, "http://%40@h/" },
		{ "http://:@example.com/", NULL, "http://example.com/" },
		{ "http://@h/", NULL, "http://h/" },
		{ "http://u:p:q@h/", NULL, "http://u:p%3Aq@h/" },
		{ "http://:p@h/", NULL, "http://:p@h/" },
		{ "http://u@h:8080/", NULL, "http://u@h:8080/" },
		{ "http://us er:p\"w@h/", NULL, "http://us%20er:p%22w@h/" },
		{ "http://a%20b:c%40d@h/", NULL, "http://a%20b:c%40d@h/" },
		{ "http://u/;=[]|^\\:p@h/", NULL, "http://u/;=[]|%5E/:p@h/" },
		{ "http://u;=[]|^:p/x@h/", NULL, NULL },
		{ "foo://u;=[]|^{}:p@h/", NULL, "foo://u%3B%3D%5B%5D%7C%5E%7B%7D:p@h/" },
		{ "http://\xC3\xA9:\xC3\xA9@h/", NULL, "http://%C3%A9:%C3%A9@h/" },
		{ "http://user@/x", NULL, NULL },
		{ "http://user@", NULL, NULL },
		{ "http://u:p@:80/", NULL, NULL },
		{ "foo://user@", NULL, NULL },
		{ "foo://user@/x", NULL, NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtCredentials");
}

// Domains of special schemes and opaque hosts of other schemes.
static void FlUrlUtDomainsAndOpaqueHosts(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "http://EXAMPLE.com./", NULL, "http://example.com./" },
		{ "http://ex%41mple.com/", NULL, "http://example.com/" },
		{ "http://XN--R8JZ45G.JP/", NULL, "http://xn--r8jz45g.jp/" },
		{ "http://a..b/", NULL, "http://a..b/" },
		{ "http://a!$&'()*+,;=b/", NULL, "http://a!$&'()*+,;=b/" },
		{ "http://a_b-c~d/", NULL, "http://a_b-c~d/" },
		{ "foo://\xC3\xBC/", NULL, "foo://%C3%BC/" },
		{ "foo://A%zz/", NULL, "foo://A%zz/" },
		{ "foo://a\"{}`/", NULL, "foo://a\"{}`/" },
		{ "foo:///x", NULL, "foo:///x" },
		{ "foo://", NULL, "foo://" },
		{ "foo://?q", NULL, "foo://?q" },
		{ "http://a b/", NULL, NULL },
		{ "http://a<b/", NULL, NULL },
		{ "http://a>b/", NULL, NULL },
		{ "http://a%25b/", NULL, NULL },
		{ "http://a%2Fb/", NULL, NULL },
		{ "http://a%zz/", NULL, NULL },
		{ "http://a%00b/", NULL, NULL },
		{ "http://a%7Fb/", NULL, NULL },
		{ "http://a^b/", NULL, NULL },
		{ "http://a|b/", NULL, NULL },
		{ "http://a]b/", NULL, NULL },
		{ "http://\xC3\xBC.com/", NULL, NULL },
		{ "http://%C3%BC.com/", NULL, NULL },
		{ "http://%FF/", NULL, NULL },
		{ "foo://a b/", NULL, NULL },
		{ "foo://a<b/", NULL, NULL },
		{ "foo://a[b/", NULL, NULL },
		{ "foo://a^b/", NULL, NULL },
		{ "foo://a|b/", NULL, NULL },
		{ "foo://a\\b/", NULL, NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtDomainsAndOpaqueHosts");
}

// IPv4 addresses in every form that browsers accept, and hosts that end in a number but are not IPv4
// addresses.
static void FlUrlUtIpv4Addresses(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "http://127.1/", NULL, "http://127.0.0.1/" },
		{ "http://0x7f.1/", NULL, "http://127.0.0.1/" },
		{ "http://0X7F.0.0.1/", NULL, "http://127.0.0.1/" },
		{ "http://2130706433/", NULL, "http://127.0.0.1/" },
		{ "http://0177.0.0.1/", NULL, "http://127.0.0.1/" },
		{ "http://192.168.1./", NULL, "http://192.168.0.1/" },
		{ "http://1.2.3.4./", NULL, "http://1.2.3.4/" },
		{ "http://%31%32%37.0.0.1/", NULL, "http://127.0.0.1/" },
		{ "http://127%2E0%2e0.1/", NULL, "http://127.0.0.1/" },
		{ "http://0x/", NULL, "http://0.0.0.0/" },
		{ "http://000.0x00.00.0/", NULL, "http://0.0.0.0/" },
		{ "http://4294967295/", NULL, "http://255.255.255.255/" },
		{ "http://0xFFFFFFFF/", NULL, "http://255.255.255.255/" },
		{ "http://037777777777/", NULL, "http://255.255.255.255/" },
		{ "http://255.255.65535/", NULL, "http://255.255.255.255/" },
		{ "http://0x000000000000000000001.0/", NULL, "http://1.0.0.0/" },
		{ "http://1.2.3.4:8080/", NULL, "http://1.2.3.4:8080/" },
		{ "http://a.123b/", NULL, "http://a.123b/" },
		{ "http://123b.a/", NULL, "http://123b.a/" },
		{ "http://0x7g.a/", NULL, "http://0x7g.a/" },
		{ "foo://127.1/", NULL, "foo://127.1/" },
		{ "http://1.2.3.4.5/", NULL, NULL },
		{ "http://1.2.3.4.5./", NULL, NULL },
		{ "http://256.0.0.1/", NULL, NULL },
		{ "http://1.2.3.256/", NULL, NULL },
		{ "http://1.2.65536/", NULL, NULL },
		{ "http://4294967296/", NULL, NULL },
		{ "http://0x100000000/", NULL, NULL },
		{ "http://99999999999999999999999/", NULL, NULL },
		{ "http://1.09/", NULL, NULL },
		{ "http://08/", NULL, NULL },
		{ "http://foo.09/", NULL, NULL },
		{ "http://foo.0x4/", NULL, NULL },
		{ "http://foo.1/", NULL, NULL },
		{ "http://1..2/", NULL, NULL },
		{ "http://.1/", NULL, NULL },
		{ "http://0xg.1/", NULL, NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtIpv4Addresses");
}

// IPv6 addresses, their compressed form and malformed addresses.
static void FlUrlUtIpv6Addresses(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "http://[::1]/", NULL, "http://[::1]/" },
		{ "http://[0:0:0:0:0:0:0:1]/", NULL, "http://[::1]/" },
		{ "http://[0000:0000::0001]/", NULL, "http://[::1]/" },
		{ "http://[1:0:0:2::3:0]/", NULL, "http://[1::2:0:0:3:0]/" },
		{ "http://[1:0:2:0:3:0:4:0]/", NULL, "http://[1:0:2:0:3:0:4:0]/" },
		{ "http://[1:2:3:4:5:6:7:8]/", NULL, "http://[1:2:3:4:5:6:7:8]/" },
		{ "http://[::ffff:1.2.3.4]/", NULL, "http://[::ffff:102:304]/" },
		{ "http://[::127.0.0.1]/", NULL, "http://[::7f00:1]/" },
		{ "http://[1:2:3:4:5:6:1.2.3.4]/", NULL, "http://[1:2:3:4:5:6:102:304]/" },
		{ "http://[ABCD:EF01::]/", NULL, "http://[abcd:ef01::]/" },
		{ "http://[::]/", NULL, "http://[::]/" },
		{ "http://[1::]/", NULL, "http://[1::]/" },
		{ "http://[::1:0:0:0]/", NULL, "http://[::1:0:0:0]/" },
		{ "http://[0:0:1:0:0:0:0:1]/", NULL, "http://[0:0:1::1]/" },
		{ "http://[::1]:8080/", NULL, "http://[::1]:8080/" },
		{ "foo://[::1]/", NULL, "foo://[::1]/" },
		{ "http://[::1/", NULL, NULL },
		{ "http://[::1]x/", NULL, NULL },
		{ "http://[]/", NULL, NULL },
		{ "http://[/", NULL, NULL },
		{ "http://[:1]/", NULL, NULL },
		{ "http://[1:]/", NULL, NULL },
		{ "http://[1:2:3:4:5:6:7:8:9]/", NULL, NULL },
		{ "http://[1:2:3:4:5:6:7]/", NULL, NULL },
		{ "http://[1::2::3]/", NULL, NULL },
		{ "http://[::1::]/", NULL, NULL },
		{ "http://[:::1]/", NULL, NULL },
		{ "http://[12345::]/", NULL, NULL },
		{ "http://[g::1]/", NULL, NULL },
		{ "http://[::1%25eth0]/", NULL, NULL },
		{ "http://[%3A%3A1]/", NULL, NULL },
		{ "http://[::01.2.3.4]/", NULL, NULL },
		{ "http://[::1.2.3]/", NULL, NULL },
		{ "http://[::1.2.3.4.5]/", NULL, NULL },
		{ "http://[::1.2.3.256]/", NULL, NULL },
		{ "http://[::.1.2.3]/", NULL, NULL },
		{ "http://[1:2:3:4:5:6:7:1.2.3.4]/", NULL, NULL },
		{ "http://[v1.x]/", NULL, NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtIpv6Addresses");
}

// Ports, default ports and malformed ports.
static void FlUrlUtPorts(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "http://h:80/", NULL, "http://h/" },
		{ "https://h:443/", NULL, "https://h/" },
		{ "ws://h:80/", NULL, "ws://h/" },
		{ "wss://h:443/", NULL, "wss://h/" },
		{ "ftp://h:21/", NULL, "ftp://h/" },
		{ "http://h:0080/", NULL, "http://h/" },
		{ "http://h:00000000000000000000000000080/", NULL, "http://h/" },
		{ "http://h:8080/", NULL, "http://h:8080/" },
		{ "http://h:65535/", NULL, "http://h:65535/" },
		{ "http://h:0/", NULL, "http://h:0/" },
		{ "http://h:/", NULL, "http://h/" },
		{ "http://h:", NULL, "http://h/" },
		{ "http://h:?q", NULL, "http://h/?q" },
		{ "http://h:1\\x", NULL, "http://h:1/x" },
		{ "https://h:80/", NULL, "https://h:80/" },
		{ "foo://h:80/", NULL, "foo://h:80/" },
		{ "foo://h:/", NULL, "foo://h/" },
		{ "http://h:65536/", NULL, NULL },
		{ "http://h:99999999999999999999/", NULL, NULL },
		{ "http://h:8a/", NULL, NULL },
		{ "http://h:80:90/", NULL, NULL },
		{ "http://h:-1/", NULL, NULL },
		{ "http://h: 80/", NULL, NULL },
		{ "http://:80/", NULL, NULL },
		{ "file://h:80/", NULL, NULL },
		{ "foo://h:1\\x", NULL, NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtPorts");
}

// Paths: dot segments, backslashes, percent-encoding and empty paths.
static void FlUrlUtPaths(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "http://h/a/b/../c", NULL, "http://h/a/c" },
		{ "http://h/a/./b", NULL, "http://h/a/b" },
		{ "http://h/a/b/..", NULL, "http://h/a/" },
		{ "http://h/a/b/.", NULL, "http://h/a/b/" },
		{ "http://h/..", NULL, "http://h/" },
		{ "http://h/.", NULL, "http://h/" },
		{ "http://h/./", NULL, "http://h/" },
		{ "http://h/%2e", NULL, "http://h/" },
		{ "http://h/../../a", NULL, "http://h/a" },
		{ "http://h/a/b/../../..", NULL, "http://h/" },
		{ "http://h/a/%2e%2E/b", NULL, "http://h/b" },
		{ "http://h/a/.%2e/b", NULL, "http://h/b" },
		{ "http://h/a/%2E./b", NULL, "http://h/b" },
		{ "http://h/a/%2E/b", NULL, "http://h/a/b" },
		{ "http://h/a/%2e%2e%2e/b", NULL, "http://h/a/%2e%2e%2e/b" },
		{ "http://h/a/...", NULL, "http://h/a/..." },
		{ "http://h/a/%252e", NULL, "http://h/a/%252e" },
		{ "http://h////../..", NULL, "http://h//" },
		{ "http://h/a\\b\\..\\c", NULL, "http://h/a/c" },
		{ "foo://h/a\\b", NULL, "foo://h/a\\b" },
		{ "foo://h/a\\..\\b", NULL, "foo://h/a\\..\\b" },
		{ "http://h/ \"<>^`{}", NULL, "http://h/%20%22%3C%3E%5E%60%7B%7D" },
		{ "http://h/|[]%%zz!$&'()*+,;=:@~", NULL, "http://h/|[]%%zz!$&'()*+,;=:@~" },
		{ "http://h/\xC3\xA9", NULL, "http://h/%C3%A9" },
		{ "http://h/\x7F", NULL, "http://h/%7F" },
		{ "http://h/a\x01" "b", NULL, "http://h/a%01b" },
		{ "http://h", NULL, "http://h/" },
		{ "http://h?q", NULL, "http://h/?q" },
		{ "http://h#f", NULL, "http://h/#f" },
		{ "foo://h?q", NULL, "foo://h?q" },
		{ "web+demo:/.//not-a-host/", NULL, "web+demo:/.//not-a-host/" },
		{ "foo:/..//p", NULL, "foo:/.//p" },
		{ "foo:/a/..//p", NULL, "foo:/.//p" },
		{ "foo://h//p", NULL, "foo://h//p" }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtPaths");
}

// Opaque paths of schemes that are not special.
static void FlUrlUtOpaquePaths(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "mailto:User@Example.COM", NULL, "mailto:User@Example.COM" },
		{ "javascript:alert(1)", NULL, "javascript:alert(1)" },
		{ "data:text/html,<b>x</b>", NULL, "data:text/html,<b>x</b>" },
		{ "about:blank", NULL, "about:blank" },
		{ "sc:a b", NULL, "sc:a b" },
		{ "sc:a ?q", NULL, "sc:a%20?q" },
		{ "sc:a #f", NULL, "sc:a%20#f" },
		{ "sc:a  b ?q", NULL, "sc:a  b%20?q" },
		{ "sc:\xC3\xBC", NULL, "sc:%C3%BC" },
		{ "sc:\\x", NULL, "sc:\\x" },
		{ "sc:\"{}`^|", NULL, "sc:\"{}`^|" },
		{ "sc:a\x01" "b", NULL, "sc:a%01b" },
		{ "sc:", NULL, "sc:" },
		{ "sc:?", NULL, "sc:?" },
		{ "sc:%zz%41", NULL, "sc:%zz%41" }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtOpaquePaths");
}

// Queries and fragments and their percent-encode sets.
static void FlUrlUtQueriesAndFragments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "http://h/? \"<>'{}|^`", NULL, "http://h/?%20%22%3C%3E%27{}|^`" },
		{ "foo://h/? \"<>'", NULL, "foo://h/?%20%22%3C%3E'" },
		{ "http://h/?", NULL, "http://h/?" },
		{ "http://h/#", NULL, "http://h/#" },
		{ "http://h/?#", NULL, "http://h/?#" },
		{ "http://h/#a#b", NULL, "http://h/#a#b" },
		{ "http://h/#a?b", NULL, "http://h/#a?b" },
		{ "http://h/# \"<>`{}'", NULL, "http://h/#%20%22%3C%3E%60{}'" },
		{ "http://h/?\xC3\xA9#\xC3\xA9", NULL, "http://h/?%C3%A9#%C3%A9" },
		{ "http://h/?a?b/c", NULL, "http://h/?a?b/c" },
		{ "http://h/?%zz%41", NULL, "http://h/?%zz%41" },
		{ "http://h/?a\x01" "b#a\x01" "b", NULL, "http://h/?a%01b#a%01b" }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtQueriesAndFragments");
}

// Relative URLs resolved against base URLs, including all the examples of section 5.4 of RFC 3986,
// whose results the WHATWG URL Standard keeps.
static void FlUrlUtRelativeUrls(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char rfcBase[] = "http://a/b/c/d;p?q";
	static const FlUrlUtHrefCase cases[] =
	{
		{ "g:h", rfcBase, "g:h" },
		{ "g", rfcBase, "http://a/b/c/g" },
		{ "./g", rfcBase, "http://a/b/c/g" },
		{ "g/", rfcBase, "http://a/b/c/g/" },
		{ "/g", rfcBase, "http://a/g" },
		{ "//g", rfcBase, "http://g/" },
		{ "?y", rfcBase, "http://a/b/c/d;p?y" },
		{ "g?y", rfcBase, "http://a/b/c/g?y" },
		{ "#s", rfcBase, "http://a/b/c/d;p?q#s" },
		{ "g#s", rfcBase, "http://a/b/c/g#s" },
		{ "g?y#s", rfcBase, "http://a/b/c/g?y#s" },
		{ ";x", rfcBase, "http://a/b/c/;x" },
		{ "g;x", rfcBase, "http://a/b/c/g;x" },
		{ "g;x?y#s", rfcBase, "http://a/b/c/g;x?y#s" },
		{ "", rfcBase, "http://a/b/c/d;p?q" },
		{ ".", rfcBase, "http://a/b/c/" },
		{ "./", rfcBase, "http://a/b/c/" },
		{ "..", rfcBase, "http://a/b/" },
		{ "../", rfcBase, "http://a/b/" },
		{ "../g", rfcBase, "http://a/b/g" },
		{ "../..", rfcBase, "http://a/" },
		{ "../../", rfcBase, "http://a/" },
		{ "../../g", rfcBase, "http://a/g" },
		{ "../../../g", rfcBase, "http://a/g" },
		{ "../../../../g", rfcBase, "http://a/g" },
		{ "/./g", rfcBase, "http://a/g" },
		{ "/../g", rfcBase, "http://a/g" },
		{ "g.", rfcBase, "http://a/b/c/g." },
		{ ".g", rfcBase, "http://a/b/c/.g" },
		{ "g..", rfcBase, "http://a/b/c/g.." },
		{ "..g", rfcBase, "http://a/b/c/..g" },
		{ "./../g", rfcBase, "http://a/b/g" },
		{ "./g/.", rfcBase, "http://a/b/c/g/" },
		{ "g/./h", rfcBase, "http://a/b/c/g/h" },
		{ "g/../h", rfcBase, "http://a/b/c/h" },
		{ "g;x=1/./y", rfcBase, "http://a/b/c/g;x=1/y" },
		{ "g;x=1/../y", rfcBase, "http://a/b/c/y" },
		{ "g?y/./x", rfcBase, "http://a/b/c/g?y/./x" },
		{ "g?y/../x", rfcBase, "http://a/b/c/g?y/../x" },
		{ "g#s/./x", rfcBase, "http://a/b/c/g#s/./x" },
		{ "g#s/../x", rfcBase, "http://a/b/c/g#s/../x" },
		{ "http:g", rfcBase, "http://a/b/c/g" },
		{ "http:", "http://a/b?c#d", "http://a/b?c" },
		{ "http:/x", "http://a/b/c", "http://a/x" },
		{ "https:x", "http://a/b", "https://x/" },
		{ "ftp:x", "http://a/b", "ftp://x/" },
		{ "foo:x", "http://a/b", "foo:x" },
		{ "\\\\server\\x", "http://a/b", "http://server/x" },
		{ "\\x", "http://a/b/c", "http://a/x" },
		{ "//h:8080/x", "http://a/b", "http://h:8080/x" },
		{ "///x", "http://a/b", "http://x/" },
		{ "x", "http://u:p@a:81/b", "http://u:p@a:81/x" },
		{ "//x", "http://u:p@a:81/b", "http://x/" },
		{ "/a?b", "http://example.com", "http://example.com/a?b" },
		{ "http://example.org/x", "http://example.com", "http://example.org/x" },
		{ "http::@c:29", "http://example.org/foo/bar", "http://example.org/foo/:@c:29" },
		{ "http::@c:29", NULL, "http://c:29/" },
		{ "x", "foo://h/a/b", "foo://h/a/x" },
		{ "//x/y", "foo://h/a/b", "foo://x/y" },
		{ "\\x", "foo://h/a/b", "foo://h/a/\\x" },
		{ "..", "foo:/a", "foo:/" },
		{ "?q", "foo://h", "foo://h?q" },
		{ "#f", "mailto:x", "mailto:x#f" },
		{ "#f", "sc:a ?q#old", "sc:a%20?q#f" },
		{ "y", "mailto:x", NULL },
		{ "?q", "mailto:x", NULL },
		{ "", "mailto:x", NULL },
		{ "x", NULL, NULL },
		{ "/x", NULL, NULL },
		{ "//h", NULL, NULL },
		{ "#f", NULL, NULL },
		{ "x", "/relative", NULL },
		{ "x", "http://a b/", NULL },
		{ "http://h/", "http://a b/", NULL },
		{ "x", "\xFF", NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtRelativeUrls");

	// An empty base URL is rejected, unlike no base URL at all.
	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtRelativeUrls_Allocation");
	if (parsedUrl != NULL)
	{
		(void)FlUrlUtParse(testCount, failCount, 9, "http://h/", 0, "", FL_URL_UT_RESULT_INVALID_DATA, parsedUrl, "FlUrlUtRelativeUrls_EmptyBase");
		(void)FlUrlUtParse(testCount, failCount, 9, "http://h/", 0, NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtRelativeUrls_NoBase");
		free(parsedUrl);
	}
}

// The "file" scheme, its hosts and its Windows drive letters.
static void FlUrlUtFileUrls(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char fileBase[] = "file:///C:/a/b";
	static const FlUrlUtHrefCase cases[] =
	{
		{ "file:///C:/x", NULL, "file:///C:/x" },
		{ "file:///C|/x", NULL, "file:///C:/x" },
		{ "file://C|/x", NULL, "file:///C:/x" },
		{ "file:C|/x", NULL, "file:///C:/x" },
		{ "file:///C:/..", NULL, "file:///C:/" },
		{ "file:///C:/../..", NULL, "file:///C:/" },
		{ "file:///C:", NULL, "file:///C:" },
		{ "file:///a/C|/x", NULL, "file:///a/C|/x" },
		{ "file://h/C|/x", NULL, "file://h/C:/x" },
		{ "file://localhost/etc", NULL, "file:///etc" },
		{ "file://LOCALHOST/x", NULL, "file:///x" },
		{ "file://local%68ost/x", NULL, "file:///x" },
		{ "file://localhost.x/", NULL, "file://localhost.x/" },
		{ "file://server/share", NULL, "file://server/share" },
		{ "FILE://Server/", NULL, "file://server/" },
		{ "file://127.1/x", NULL, "file://127.0.0.1/x" },
		{ "file:/x", NULL, "file:///x" },
		{ "file:x", NULL, "file:///x" },
		{ "file:", NULL, "file:///" },
		{ "file:\\\\server\\share", NULL, "file://server/share" },
		{ "file:////x", NULL, "file:////x" },
		{ "file:///?q#f", NULL, "file:///?q#f" },
		{ "/x", fileBase, "file:///C:/x" },
		{ "x", fileBase, "file:///C:/a/x" },
		{ "D|/y", fileBase, "file:///D:/y" },
		{ "D:/y", fileBase, "d:/y" },
		{ "D|", fileBase, "file:///D:" },
		{ "//h/x", fileBase, "file://h/x" },
		{ "?q", fileBase, "file:///C:/a/b?q" },
		{ "#f", fileBase, "file:///C:/a/b#f" },
		{ "", fileBase, "file:///C:/a/b" },
		{ "..", fileBase, "file:///C:/" },
		{ "../../..", fileBase, "file:///C:/" },
		{ "file:x", fileBase, "file:///C:/a/x" },
		{ "x", "file://h/a", "file://h/x" },
		{ "file://h:80/", NULL, NULL },
		{ "file://u@h/", NULL, NULL },
		{ "file://a b/", NULL, NULL },
		{ "file://[::1/", NULL, NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtFileUrls");
}

// The decoded path segments.
static void FlUrlUtPathSegments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtPathSegmentCase cases[] =
	{
		{ "http://h/", 1, { "" } },
		{ "http://h/a//b/", 4, { "a", "", "b", "" } },
		{ "http://h/a%2Fb/c", 2, { "a/b", "c" } },
		{ "http://h/a%5Cb", 1, { "a\\b" } },
		{ "http://h/a+b", 1, { "a+b" } },
		{ "http://h/%41%zz%", 1, { "A%zz%" } },
		{ "http://h/%2e%2e%2e/.%2e%2e", 2, { "...", "..." } },
		{ "http://h/a b", 1, { "a b" } },
		{ "http://h/%C3%A9/\xC3\xA9", 2, { "\xC3\xA9", "\xC3\xA9" } },
		{ "http://h/a\\b", 2, { "a", "b" } },
		{ "foo://h/a\\b", 1, { "a\\b" } },
		{ "foo://h", 0, { NULL } },
		{ "foo:/a/b", 2, { "a", "b" } },
		{ "file:///C|/x", 2, { "C:", "x" } },
		{ "mailto:a/b", 0, { NULL } }
	};

	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtPathSegments_Allocation");
	if (parsedUrl == NULL)
	{
		return;
	}
	for (size_t n = FL_URL_UT_COUNT_OF(cases), i = 0; i < n; i++)
	{
		const FlUrlUtPathSegmentCase* expected = &cases[i];
		if (FlUrlUtParseText(testCount, failCount, expected->url, NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtPathSegments"))
		{
			int isEqual = parsedUrl->pathSegmentCount == expected->segmentCount;
			for (size_t j = 0; isEqual && j != expected->segmentCount; ++j)
			{
				isEqual = FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[j].textLength, parsedUrl->pathSegmentTable[j].text, expected->segments[j]);
			}
			FlUrlUtCheckUrl(testCount, failCount, isEqual, strlen(expected->url), expected->url, 0, NULL, "unexpected segments", "FlUrlUtPathSegments");
		}
	}

	// A percent-encoded null byte is a byte of the segment, which its length includes.
	if (FlUrlUtParseText(testCount, failCount, "http://h/a/%00b", NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtPathSegments_NullByte"))
	{
		FL_UT_CHECK(parsedUrl->pathSegmentCount == 2 && FlUrlUtIsStringEqualToBytes(parsedUrl->pathSegmentTable[1].textLength, parsedUrl->pathSegmentTable[1].text, 2, "\0b"), "FlUrlUtPathSegments_NullByteSegment");
	}

	// A segment that decodes to bytes that are not UTF-8 is reported as those bytes.
	if (FlUrlUtParseText(testCount, failCount, "http://h/%FF%C3", NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtPathSegments_InvalidUtf8"))
	{
		FL_UT_CHECK(parsedUrl->pathSegmentCount == 1 && FlUrlUtIsStringEqualToBytes(parsedUrl->pathSegmentTable[0].textLength, parsedUrl->pathSegmentTable[0].text, 2, "\xFF\xC3"), "FlUrlUtPathSegments_InvalidUtf8Segment");
	}

	free(parsedUrl);
}

// The query parameters, split and decoded as URLSearchParams does.
static void FlUrlUtQueryParameters(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtQueryParameterCase cases[] =
	{
		{ "http://h/?a=1&b=2", 2, { "a", "b" }, { "1", "2" } },
		{ "http://h/?a", 1, { "a" }, { "" } },
		{ "http://h/?a=", 1, { "a" }, { "" } },
		{ "http://h/?=v", 1, { "" }, { "v" } },
		{ "http://h/?=", 1, { "" }, { "" } },
		{ "http://h/?&&a=1&", 1, { "a" }, { "1" } },
		{ "http://h/?a=1=2", 1, { "a" }, { "1=2" } },
		{ "http://h/?a+b=c+d", 1, { "a b" }, { "c d" } },
		{ "http://h/?a=%2B", 1, { "a" }, { "+" } },
		{ "http://h/?a=%zz%4", 1, { "a" }, { "%zz%4" } },
		{ "http://h/?a=%C3%A9", 1, { "a" }, { "\xC3\xA9" } },
		{ "http://h/?q=a b", 1, { "q" }, { "a b" } },
		{ "http://h/?a=%26&b=%3D", 2, { "a", "b" }, { "&", "=" } },
		{ "http://h/?a=1&a=2", 2, { "a", "a" }, { "1", "2" } },
		{ "http://h/?x=\xE2\x82\xAC", 1, { "x" }, { "\xE2\x82\xAC" } },
		{ "http://h/?'=\"", 1, { "'" }, { "\"" } },
		{ "http://h/?", 0, { NULL }, { NULL } },
		{ "http://h/", 0, { NULL }, { NULL } },
		{ "http://h/?&&&", 0, { NULL }, { NULL } },
		{ "foo:x?a=1#b=2", 1, { "a" }, { "1" } }
	};

	// Values whose decoded bytes hold replacement characters or null bytes. An invalid UTF-8 sequence
	// is replaced by one U+FFFD for every maximal part of a sequence that is invalid.
	static const FlUrlUtDecodedValueCase decodedCases[] =
	{
		{ "http://h/?a=%FF", 3, "\xEF\xBF\xBD" },
		{ "http://h/?a=%E2%82", 3, "\xEF\xBF\xBD" },
		{ "http://h/?a=%E2%82%AC", 3, "\xE2\x82\xAC" },
		{ "http://h/?a=%C3x", 4, "\xEF\xBF\xBDx" },
		{ "http://h/?a=%C3%C3%A9", 5, "\xEF\xBF\xBD\xC3\xA9" },
		{ "http://h/?a=%F0%90%80", 3, "\xEF\xBF\xBD" },
		{ "http://h/?a=%ED%A0%80", 9, "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD" },
		{ "http://h/?a=%C0%80", 6, "\xEF\xBF\xBD\xEF\xBF\xBD" },
		{ "http://h/?a=%F4%90%80%80", 12, "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD" },
		{ "http://h/?a=%80", 3, "\xEF\xBF\xBD" },
		{ "http://h/?a=%EF%BB%BF", 3, "\xEF\xBB\xBF" },
		{ "http://h/?a=%00", 1, "\0" },
		{ "http://h/?a=%E2\xC3\xA9", 5, "\xEF\xBF\xBD\xC3\xA9" }
	};

	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtQueryParameters_Allocation");
	if (parsedUrl == NULL)
	{
		return;
	}
	for (size_t n = FL_URL_UT_COUNT_OF(cases), i = 0; i < n; i++)
	{
		const FlUrlUtQueryParameterCase* expected = &cases[i];
		if (FlUrlUtParseText(testCount, failCount, expected->url, NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtQueryParameters"))
		{
			int isEqual = parsedUrl->queryParameterCount == expected->parameterCount;
			for (size_t j = 0; isEqual && j != expected->parameterCount; ++j)
			{
				const FlParsedUrlQueryParameter* parameter = &parsedUrl->queryParameterTable[j];
				isEqual = FlUrlUtIsStringEqual(parameter->nameLength, parameter->name, expected->names[j]) &&
					FlUrlUtIsStringEqual(parameter->valueLength, parameter->value, expected->values[j]);
			}
			FlUrlUtCheckUrl(testCount, failCount, isEqual, strlen(expected->url), expected->url, 0, NULL, "unexpected parameters", "FlUrlUtQueryParameters");
		}
	}
	for (size_t n = FL_URL_UT_COUNT_OF(decodedCases), i = 0; i < n; i++)
	{
		const FlUrlUtDecodedValueCase* expected = &decodedCases[i];
		if (FlUrlUtParseText(testCount, failCount, expected->url, NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtQueryParameters_Decoded"))
		{
			int isEqual = parsedUrl->queryParameterCount == 1 &&
				FlUrlUtIsStringEqual(parsedUrl->queryParameterTable[0].nameLength, parsedUrl->queryParameterTable[0].name, "a") &&
				FlUrlUtIsStringEqualToBytes(parsedUrl->queryParameterTable[0].valueLength, parsedUrl->queryParameterTable[0].value, expected->valueLength, expected->value);
			FlUrlUtCheckUrl(testCount, failCount, isEqual, strlen(expected->url), expected->url, 0, NULL, "unexpected decoded value", "FlUrlUtQueryParameters_Decoded");
		}
	}

	// The parameters of a query that comes from the base URL.
	if (FlUrlUtParseText(testCount, failCount, "#f", "http://h/?a=1&b", FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtQueryParameters_FromBase"))
	{
		FL_UT_CHECK(parsedUrl->queryParameterCount == 2 &&
			FlUrlUtIsStringEqual(parsedUrl->queryParameterTable[0].nameLength, parsedUrl->queryParameterTable[0].name, "a") &&
			FlUrlUtIsStringEqual(parsedUrl->queryParameterTable[1].nameLength, parsedUrl->queryParameterTable[1].name, "b"), "FlUrlUtQueryParameters_FromBaseParameters");
	}

	free(parsedUrl);
}

// URLs that browsers commonly see: web pages, searches, other schemes, links within pages, and URLs
// written carelessly that browsers repair.
static void FlUrlUtBrowserUrls(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char pageBase[] = "https://www.example.com/docs/guide/page.html?lang=en#intro";
	static const FlUrlUtHrefCase cases[] =
	{
		{ "https://www.example.com", NULL, "https://www.example.com/" },
		{ "https://example.com/index.html", NULL, "https://example.com/index.html" },
		{ "https://www.google.com/search?q=hello+world", NULL, "https://www.google.com/search?q=hello+world" },
		{ "https://www.google.com/search?q=c%2B%2B+tutorial", NULL, "https://www.google.com/search?q=c%2B%2B+tutorial" },
		{ "https://example.com/?utm_source=newsletter&utm_medium=email&utm_campaign=spring", NULL, "https://example.com/?utm_source=newsletter&utm_medium=email&utm_campaign=spring" },
		{ "https://example.com/login?next=/account/settings", NULL, "https://example.com/login?next=/account/settings" },
		{ "https://example.com/redirect?url=https://other.example/?a=1", NULL, "https://example.com/redirect?url=https://other.example/?a=1" },
		{ "https://app.example.com/#/dashboard/settings", NULL, "https://app.example.com/#/dashboard/settings" },
		{ "http://localhost:3000/api/users", NULL, "http://localhost:3000/api/users" },
		{ "http://127.0.0.1:8080/", NULL, "http://127.0.0.1:8080/" },
		{ "http://[2001:db8::7]/index.html", NULL, "http://[2001:db8::7]/index.html" },
		{ "https://user:password@example.com/", NULL, "https://user:password@example.com/" },
		{ "https://example.com/My%20Documents/file%20name.pdf", NULL, "https://example.com/My%20Documents/file%20name.pdf" },
		{ "https://example.com/Caf%C3%A9", NULL, "https://example.com/Caf%C3%A9" },
		{ "https://example.com/caf\xC3\xA9", NULL, "https://example.com/caf%C3%A9" },
		{ "https://example.com/search?q=\xE2\x82\xAC" "100", NULL, "https://example.com/search?q=%E2%82%AC100" },
		{ "https://en.wikipedia.org/wiki/URL#Syntax", NULL, "https://en.wikipedia.org/wiki/URL#Syntax" },
		{ "https://example.com/;jsessionid=ABC123", NULL, "https://example.com/;jsessionid=ABC123" },
		{ "https://example.com/products?id=42&sort=price&sort=name", NULL, "https://example.com/products?id=42&sort=price&sort=name" },
		{ "https://xn--r8jz45g.jp/", NULL, "https://xn--r8jz45g.jp/" },
		{ "ftp://ftp.example.com/pub/file.txt", NULL, "ftp://ftp.example.com/pub/file.txt" },
		{ "ws://example.com:8080/socket", NULL, "ws://example.com:8080/socket" },
		{ "wss://example.com/socket", NULL, "wss://example.com/socket" },
		{ "file:///home/user/document.txt", NULL, "file:///home/user/document.txt" },
		{ "mailto:someone@example.com?subject=Hello%20World", NULL, "mailto:someone@example.com?subject=Hello%20World" },
		{ "tel:+1-555-123-4567", NULL, "tel:+1-555-123-4567" },
		{ "magnet:?xt=urn:btih:abc123", NULL, "magnet:?xt=urn:btih:abc123" },
		{ "data:image/png;base64,iVBORw0KGgo=", NULL, "data:image/png;base64,iVBORw0KGgo=" },
		{ "chrome://settings/privacy", NULL, "chrome://settings/privacy" },
		{ "view-source:https://example.com/", NULL, "view-source:https://example.com/" },
		{ "blob:https://example.com/550e8400-e29b-41d4-a716-446655440000", NULL, "blob:https://example.com/550e8400-e29b-41d4-a716-446655440000" },
		{ "javascript:void(0)", NULL, "javascript:void(0)" },
		{ "/images/logo.png", pageBase, "https://www.example.com/images/logo.png" },
		{ "images/logo.png", pageBase, "https://www.example.com/docs/guide/images/logo.png" },
		{ "../css/style.css", pageBase, "https://www.example.com/docs/css/style.css" },
		{ "./script.js", pageBase, "https://www.example.com/docs/guide/script.js" },
		{ "//cdn.example.com/lib.js", pageBase, "https://cdn.example.com/lib.js" },
		{ "?page=2", pageBase, "https://www.example.com/docs/guide/page.html?page=2" },
		{ "#top", pageBase, "https://www.example.com/docs/guide/page.html?lang=en#top" },
		{ "", pageBase, "https://www.example.com/docs/guide/page.html?lang=en" },
		{ " https://example.com/ ", NULL, "https://example.com/" },
		{ "https://example.com/a b", NULL, "https://example.com/a%20b" },
		{ "https://example.com/search?q=a b", NULL, "https://example.com/search?q=a%20b" },
		{ "https://example.com/\ta\nb\r", NULL, "https://example.com/ab" },
		{ "https:\\\\example.com\\path\\to", NULL, "https://example.com/path/to" },
		{ "https://example.com/path|with|pipes", NULL, "https://example.com/path|with|pipes" },
		{ "https://example.com/?q={json}", NULL, "https://example.com/?q={json}" },
		{ "https://example.com/?q=\"quoted\"", NULL, "https://example.com/?q=%22quoted%22" },
		{ "https://example.com/<tag>", NULL, "https://example.com/%3Ctag%3E" },
		{ "https://example.com/?a=[1]", NULL, "https://example.com/?a=[1]" },
		{ "https://example.com/^caret", NULL, "https://example.com/%5Ecaret" },
		{ "https://example.com/`tick`", NULL, "https://example.com/%60tick%60" },
		{ "https://example.com/#frag#more", NULL, "https://example.com/#frag#more" },
		{ "https://example.com/100%", NULL, "https://example.com/100%" },
		{ "https://example.com/\xE2\x80\xAE", NULL, "https://example.com/%E2%80%AE" },
		{ "https:example.com", NULL, "https://example.com/" },
		{ "http://example.com:80/", NULL, "http://example.com/" },
		{ "https://EXAMPLE.com/", NULL, "https://example.com/" },
		{ "https://example.com/a/%2E%2E/b", NULL, "https://example.com/b" },
		{ "https://example.com/a/../../b", NULL, "https://example.com/b" },
		{ "http://127.1/", NULL, "http://127.0.0.1/" },
		{ "https://example.com/\xE9", NULL, NULL },
		{ "https://\xE4\xBE\x8B\xE3\x81\x88.jp/", NULL, NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtBrowserUrls");
}

// The name of the field of an HTTP request that holds the host the request is for, and the host that
// the server of the HTTP server test uses for a request without that field, which an HTTP/1.0 request
// may be.
static const char FL_URL_UT_HOST_FIELD_NAME[] = "Host";
static const char FL_URL_UT_FALLBACK_HOST[] = "server.example";

// Returns a non-zero value when the bytes equal the null terminated text, comparing ASCII letters
// without regard to their case, as HTTP compares field names.
static int FlUrlUtIsTextIgnoringCase(_In_ size_t length, _In_reads_(length) const char* text, _In_z_ const char* expected)
{
	if (length != strlen(expected))
	{
		return 0;
	}
	for (size_t i = 0; i != length; ++i)
	{
		char character = (text[i] >= 'A' && text[i] <= 'Z') ? (char)(text[i] - 'A' + 'a') : text[i];
		char expectedCharacter = (expected[i] >= 'A' && expected[i] <= 'Z') ? (char)(expected[i] - 'A' + 'a') : expected[i];
		if (character != expectedCharacter)
		{
			return 0;
		}
	}
	return 1;
}

/*
	Finds the URL of an HTTP request the way an HTTP server does.

	The request line and the header section of the request are parsed by FlHttpParseRequestHeader, and
	the request target is then parsed by FlParseUrl against a base URL made of the scheme of the
	connection the request came in on, "http" or "https", followed by "://" and the value of the Host
	field, or FL_URL_UT_FALLBACK_HOST when the request has no Host field. The request must be accepted by
	FlHttpParseRequestHeader, which is counted as a check. A real server also rejects a request with more
	than one Host field, as RFC 9110 requires, which none of the requests of the test has.

	Returns the result of FlParseUrl, which writes the parsed URL to parsedUrl and its size to
	parsedUrlSize.
*/
static HRESULT FlUrlUtParseHttpRequestUrl(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_z_ const char* request, _In_z_ const char* scheme, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_REQUEST_SIZE) FlHttpParsedRequest* parsedRequest, _Out_writes_bytes_(FL_URL_MAX_PARSED_URL_SIZE) FlParsedUrl* parsedUrl, _Out_ size_t* parsedUrlSize)
{
	*parsedUrlSize = 0;
	size_t requestLength = strlen(request);
	FlHttpRequestHeaderParsingContinuationContext parsingContext;
	memset(&parsingContext, 0, sizeof(FlHttpRequestHeaderParsingContinuationContext));
	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result = FlHttpParseRequestHeader(requestLength, request, &parsedDataSize, &parsingContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FlUrlUtCheckUrl(testCount, failCount, result == FL_URL_UT_RESULT_SUCCESS, requestLength, request, 0, NULL, "request rejected by FlHttpParseRequestHeader", "FlUrlUtHttpServerRequests");
	if (result != FL_URL_UT_RESULT_SUCCESS)
	{
		return result;
	}

	size_t hostLength = sizeof(FL_URL_UT_FALLBACK_HOST) - 1;
	const char* host = FL_URL_UT_FALLBACK_HOST;
	for (size_t n = parsedRequest->headerCount, i = 0; i < n; i++)
	{
		const FlHttpParsedRequestHeader* header = &parsedRequest->headerTable[i];
		if (FlUrlUtIsTextIgnoringCase(header->nameLength, header->name, FL_URL_UT_HOST_FIELD_NAME))
		{
			hostLength = header->valueTable[0]->valueLength;
			host = header->valueTable[0]->value;
			break;
		}
	}

	char baseUrl[FL_URL_UT_BASE_URL_BUFFER_SIZE];
	size_t baseUrlLength = 0;
	baseUrl[0] = 0;
	FlUrlUtAppendText(baseUrl, sizeof(baseUrl), &baseUrlLength, scheme);
	FlUrlUtAppendText(baseUrl, sizeof(baseUrl), &baseUrlLength, "://");
	FlUrlUtAppend(baseUrl, sizeof(baseUrl), &baseUrlLength, hostLength, host);
	FlUrlUtCheckUrl(testCount, failCount, baseUrlLength != FL_URL_UT_POISON_SIZE, requestLength, request, 0, NULL, "base URL does not fit", "FlUrlUtHttpServerRequests");
	if (baseUrlLength == FL_URL_UT_POISON_SIZE)
	{
		return FL_URL_UT_RESULT_INVALID_DATA;
	}

	return FlParseUrl(parsedRequest->urlLength, parsedRequest->url, baseUrlLength, baseUrl, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, parsedUrlSize);
}

// A raw HTTP request, the scheme of the connection it came in on, and the URL that the server finds
// for it, serialized, or NULL when FlParseUrl rejects the URL of the request.
typedef struct
{
	const char* request;
	const char* scheme;
	const char* href;
} FlUrlUtHttpRequestCase;

/*
	The use of FlParseUrl by an HTTP server: raw requests as browsers and other clients send them are
	parsed by FlHttpParseRequestHeader, and the request target of each is parsed by FlParseUrl against the
	scheme of the connection and the Host field, as FlUrlUtParseHttpRequestUrl describes.

	The requests are ordinary requests of browsers, requests with characters that browsers send without
	percent-encoding, requests that try to reach files outside the directory of the server, hostile Host
	fields, and request targets that are not URLs. Some of the results are ones that a server has to
	check for itself, which the checks after the table show: a decoded segment may hold a slash or a null
	byte, a request target that begins with two slashes or a slash and a backslash names a host other than
	the Host field, a Host field may hold credentials, and the targets of OPTIONS * and CONNECT requests
	are not URLs.
*/
static void FlUrlUtHttpServerRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char searchRequest[] =
		"GET /search?q=hello+world&lang=en HTTP/1.1\r\n"
		"Host: www.example.com\r\n"
		"User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64)\r\n"
		"Accept: text/html,application/xhtml+xml,*/*;q=0.8\r\n"
		"Accept-Language: en-US,en;q=0.9\r\n"
		"Accept-Encoding: gzip, deflate, br\r\n"
		"Connection: keep-alive\r\n"
		"\r\n";
	static const char apiRequest[] = "GET /api/v1/users/42 HTTP/1.1\r\nHost: localhost:8080\r\nAccept: application/json\r\n\r\n";
	static const char ipv6Request[] = "GET /health HTTP/1.1\r\nHost: [::1]:8443\r\n\r\n";
	static const char encodedRequest[] = "GET /caf%C3%A9?q=%E2%82%AC HTTP/1.1\r\nHost: example.com\r\n\r\n";
	static const char unencodedQueryRequest[] = "GET /search?q={a}|[b]^`c` HTTP/1.1\r\nHost: example.com\r\n\r\n";
	static const char traversalRequest[] = "GET /static/../../../etc/passwd HTTP/1.1\r\nHost: example.com\r\n\r\n";
	static const char encodedSlashRequest[] = "GET /files/..%2Fsecret.txt HTTP/1.1\r\nHost: example.com\r\n\r\n";
	static const char nullByteRequest[] = "GET /file.txt%00.jpg HTTP/1.1\r\nHost: example.com\r\n\r\n";
	static const char otherHostRequest[] = "GET //evil.example/x HTTP/1.1\r\nHost: example.com\r\n\r\n";
	static const char credentialsHostRequest[] = "GET /x HTTP/1.1\r\nHost: user@example.com\r\n\r\n";
	static const char connectRequest[] = "CONNECT example.com:443 HTTP/1.1\r\nHost: example.com:443\r\n\r\n";
	static const FlUrlUtHttpRequestCase cases[] =
	{
		// Ordinary requests of browsers and other clients.
		{ searchRequest, "http", "http://www.example.com/search?q=hello+world&lang=en" },
		{ "GET / HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://example.com/" },
		{ "\r\nGET / HTTP/1.1\r\nhost: example.com\r\n\r\n", "http", "http://example.com/" },
		{ "GET / HTTP/1.1\r\nHOST:\t example.com \t\r\n\r\n", "http", "http://example.com/" },
		{ "GET /account/settings HTTP/1.1\r\nHost: secure.example.com\r\nCookie: session=abc123\r\n\r\n", "https", "https://secure.example.com/account/settings" },
		{ apiRequest, "http", "http://localhost:8080/api/v1/users/42" },
		{ "GET / HTTP/1.1\r\nHost: example.com:443\r\n\r\n", "https", "https://example.com/" },
		{ "GET / HTTP/1.1\r\nHost: example.com:443\r\n\r\n", "http", "http://example.com:443/" },
		{ "GET /status HTTP/1.1\r\nHost: 192.168.1.10:3000\r\n\r\n", "http", "http://192.168.1.10:3000/status" },
		{ ipv6Request, "https", "https://[::1]:8443/health" },
		{ "GET /index.html HTTP/1.1\r\nHost: WWW.Example.COM.\r\n\r\n", "http", "http://www.example.com./index.html" },
		{ "POST /api/login HTTP/1.1\r\nHost: example.com\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: 27\r\n\r\nusername=alice&password=x12", "http", "http://example.com/api/login" },
		{ "DELETE /items/7?force=true HTTP/1.1\r\nHost: api.example.com\r\n\r\n", "http", "http://api.example.com/items/7?force=true" },
		{ "GET /index.html HTTP/1.0\r\n\r\n", "http", "http://server.example/index.html" },
		{ "GET http://example.com/a?b HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://example.com/a?b" },

		// Characters in request targets: percent-encoded by a browser, sent as they are by a browser in a
		// query, sent raw by other clients, and a byte that is not UTF-8, which is rejected.
		{ encodedRequest, "http", "http://example.com/caf%C3%A9?q=%E2%82%AC" },
		{ unencodedQueryRequest, "http", "http://example.com/search?q={a}|[b]^`c`" },
		{ "GET /say?\"hi\" HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://example.com/say?%22hi%22" },
		{ "GET /\xC3\xA9t\xC3\xA9 HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://example.com/%C3%A9t%C3%A9" },
		{ "GET /page#section HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://example.com/page#section" },
		{ "GET /\xE9 HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", NULL },

		// Attempts to reach files outside the directory of the server.
		{ traversalRequest, "http", "http://example.com/etc/passwd" },
		{ "GET /static/%2e%2e/%2E%2E/secret.txt HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://example.com/secret.txt" },
		{ "GET /static\\..\\..\\secret.txt HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://example.com/secret.txt" },
		{ encodedSlashRequest, "http", "http://example.com/files/..%2Fsecret.txt" },
		{ nullByteRequest, "http", "http://example.com/file.txt%00.jpg" },

		// Request targets that name another host than the Host field.
		{ "GET http://other.example/x HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://other.example/x" },
		{ otherHostRequest, "http", "http://evil.example/x" },
		{ "GET /\\evil.example/x HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://evil.example/x" },

		// Hostile Host fields.
		{ "GET / HTTP/1.1\r\nHost: \r\n\r\n", "http", NULL },
		{ "GET / HTTP/1.1\r\nHost: example.com:99999\r\n\r\n", "http", NULL },
		{ "GET / HTTP/1.1\r\nHost: exa mple.com\r\n\r\n", "http", NULL },
		{ "GET / HTTP/1.1\r\nHost: [::1\r\n\r\n", "http", NULL },
		{ "GET / HTTP/1.1\r\nHost: \xC3\xA9.example\r\n\r\n", "http", NULL },
		{ "GET / HTTP/1.1\r\nHost: example.com\xFF\r\n\r\n", "http", NULL },
		{ credentialsHostRequest, "http", "http://user@example.com/x" },
		{ "GET /x HTTP/1.1\r\nHost: example.com/admin\r\n\r\n", "http", "http://example.com/x" },
		{ "GET /x HTTP/1.1\r\nHost: example.com?debug=1#f\r\n\r\n", "http", "http://example.com/x" },

		// Request targets that are neither in the origin form nor in the absolute form, whose results
		// depend on the path that the Host field holds.
		{ "GET x HTTP/1.1\r\nHost: example.com/admin/\r\n\r\n", "http", "http://example.com/admin/x" },
		{ "GET ?q HTTP/1.1\r\nHost: example.com/admin\r\n\r\n", "http", "http://example.com/admin?q" },

		// Request targets that are not URLs, which a server has to handle before it parses a URL.
		{ "OPTIONS * HTTP/1.1\r\nHost: example.com\r\n\r\n", "http", "http://example.com/*" },
		{ connectRequest, "http", "example.com:443" }
	};

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtHttpServerRequests_Allocation");
	char* href = (char*)malloc(FL_URL_UT_HREF_BUFFER_SIZE);
	FL_UT_CHECK(parsedRequest != NULL && href != NULL, "FlUrlUtHttpServerRequests_Allocation");
	if (parsedRequest == NULL || parsedUrl == NULL || href == NULL)
	{
		free(parsedRequest);
		free(parsedUrl);
		free(href);
		return;
	}

	for (size_t n = FL_URL_UT_COUNT_OF(cases), i = 0; i < n; i++)
	{
		const FlUrlUtHttpRequestCase* expected = &cases[i];
		size_t requestLength = strlen(expected->request);
		size_t parsedUrlSize = FL_URL_UT_POISON_SIZE;
		HRESULT result = FlUrlUtParseHttpRequestUrl(testCount, failCount, expected->request, expected->scheme, parsedRequest, parsedUrl, &parsedUrlSize);
		HRESULT expectedResult = (expected->href != NULL) ? FL_URL_UT_RESULT_SUCCESS : FL_URL_UT_RESULT_INVALID_DATA;
		FlUrlUtCheckUrl(testCount, failCount, result == expectedResult, requestLength, expected->request, 0, NULL, (expected->href != NULL) ? "URL rejected" : "URL accepted", "FlUrlUtHttpServerRequests");
		if (result == FL_URL_UT_RESULT_SUCCESS && expected->href != NULL)
		{
			size_t hrefLength = FlUrlUtSerialize(parsedUrl, FL_URL_UT_HREF_BUFFER_SIZE, href);
			int isEqual = hrefLength != FL_URL_UT_POISON_SIZE && strcmp(href, expected->href) == 0;
			FlUrlUtCheckUrl(testCount, failCount, FlUrlUtIsParsedUrlConsistent(parsedUrl, parsedUrlSize), requestLength, expected->request, 0, NULL, "parsed URL inconsistent", "FlUrlUtHttpServerRequests");
			FlUrlUtCheckUrl(testCount, failCount, isEqual, requestLength, expected->request, 0, NULL, "unexpected URL", "FlUrlUtHttpServerRequests");
			if (!isEqual && hrefLength != FL_URL_UT_POISON_SIZE)
			{
				printf("    got ");
				FlUrlUtPrintEscaped(hrefLength, href);
				printf(", expected ");
				FlUrlUtPrintEscaped(strlen(expected->href), expected->href);
				printf("\n");
			}
		}
	}

	// The path segments and the query parameters that a server routes a search request by.
	size_t parsedUrlSize = 0;
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, searchRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(parsedUrl->hostType == FL_URL_HOST_TYPE_DOMAIN && FlUrlUtIsStringEqual(parsedUrl->hostLength, parsedUrl->host, "www.example.com") && !parsedUrl->hasPort, "FlUrlUtHttpServerRequests_SearchHost");
		FL_UT_CHECK(parsedUrl->pathSegmentCount == 1 && FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[0].textLength, parsedUrl->pathSegmentTable[0].text, "search"), "FlUrlUtHttpServerRequests_SearchSegments");
		FL_UT_CHECK(parsedUrl->queryParameterCount == 2 &&
			FlUrlUtIsStringEqual(parsedUrl->queryParameterTable[0].nameLength, parsedUrl->queryParameterTable[0].name, "q") &&
			FlUrlUtIsStringEqual(parsedUrl->queryParameterTable[0].valueLength, parsedUrl->queryParameterTable[0].value, "hello world") &&
			FlUrlUtIsStringEqual(parsedUrl->queryParameterTable[1].nameLength, parsedUrl->queryParameterTable[1].name, "lang") &&
			FlUrlUtIsStringEqual(parsedUrl->queryParameterTable[1].valueLength, parsedUrl->queryParameterTable[1].value, "en"), "FlUrlUtHttpServerRequests_SearchParameters");
	}

	// The port of the Host field, and the segments of an API route.
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, apiRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(parsedUrl->hasPort && parsedUrl->port == 8080, "FlUrlUtHttpServerRequests_ApiPort");
		FL_UT_CHECK(parsedUrl->pathSegmentCount == 4 &&
			FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[0].textLength, parsedUrl->pathSegmentTable[0].text, "api") &&
			FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[1].textLength, parsedUrl->pathSegmentTable[1].text, "v1") &&
			FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[2].textLength, parsedUrl->pathSegmentTable[2].text, "users") &&
			FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[3].textLength, parsedUrl->pathSegmentTable[3].text, "42"), "FlUrlUtHttpServerRequests_ApiSegments");
	}

	// An IPv6 address in the Host field, in binary form.
	static const uint8_t loopbackAddress[FL_URL_HOST_ADDRESS_SIZE] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, ipv6Request, "https", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(parsedUrl->hostType == FL_URL_HOST_TYPE_IPV6 && memcmp(parsedUrl->hostAddress, loopbackAddress, FL_URL_HOST_ADDRESS_SIZE) == 0 && parsedUrl->hasPort && parsedUrl->port == 8443, "FlUrlUtHttpServerRequests_Ipv6Host");
	}

	// Percent-encoded UTF-8 is decoded in the segments and the parameters.
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, encodedRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(parsedUrl->pathSegmentCount == 1 && FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[0].textLength, parsedUrl->pathSegmentTable[0].text, "caf\xC3\xA9"), "FlUrlUtHttpServerRequests_EncodedSegment");
		FL_UT_CHECK(parsedUrl->queryParameterCount == 1 && FlUrlUtIsStringEqual(parsedUrl->queryParameterTable[0].valueLength, parsedUrl->queryParameterTable[0].value, "\xE2\x82\xAC"), "FlUrlUtHttpServerRequests_EncodedParameter");
	}

	// The characters that browsers send without percent-encoding in a query reach the parameter.
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, unencodedQueryRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(parsedUrl->queryParameterCount == 1 && FlUrlUtIsStringEqual(parsedUrl->queryParameterTable[0].valueLength, parsedUrl->queryParameterTable[0].value, "{a}|[b]^`c`"), "FlUrlUtHttpServerRequests_UnencodedParameter");
	}

	// Dot segments can not climb above the root, so the segments stay inside the directory of the
	// server.
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, traversalRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(parsedUrl->pathSegmentCount == 2 &&
			FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[0].textLength, parsedUrl->pathSegmentTable[0].text, "etc") &&
			FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[1].textLength, parsedUrl->pathSegmentTable[1].text, "passwd"), "FlUrlUtHttpServerRequests_TraversalSegments");
	}

	// A percent-encoded slash is not a dot segment, so it reaches the decoded segment, which a server
	// that maps segments to file names has to reject.
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, encodedSlashRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(parsedUrl->pathSegmentCount == 2 && FlUrlUtIsStringEqual(parsedUrl->pathSegmentTable[1].textLength, parsedUrl->pathSegmentTable[1].text, "../secret.txt"), "FlUrlUtHttpServerRequests_EncodedSlashSegment");
	}

	// A percent-encoded null byte reaches the decoded segment, and its length includes it.
	static const char nullByteSegment[] = "file.txt\0.jpg";
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, nullByteRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(parsedUrl->pathSegmentCount == 1 && FlUrlUtIsStringEqualToBytes(parsedUrl->pathSegmentTable[0].textLength, parsedUrl->pathSegmentTable[0].text, sizeof(nullByteSegment) - 1, nullByteSegment), "FlUrlUtHttpServerRequests_NullByteSegment");
	}

	// A request target that begins with two slashes is a URL of another host, as in a browser, so a
	// server has to compare the host of the parsed URL with the Host field.
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, otherHostRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(FlUrlUtIsStringEqual(parsedUrl->hostLength, parsedUrl->host, "evil.example") && FlUrlUtIsStringEqual(parsedUrl->pathLength, parsedUrl->path, "/x"), "FlUrlUtHttpServerRequests_OtherHost");
	}

	// Credentials in the Host field are not an error of the URL, so a server has to reject a parsed URL
	// with a username or a password itself.
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, credentialsHostRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(FlUrlUtIsStringEqual(parsedUrl->usernameLength, parsedUrl->username, "user") && FlUrlUtIsStringEqual(parsedUrl->hostLength, parsedUrl->host, "example.com"), "FlUrlUtHttpServerRequests_CredentialsHost");
	}

	// The authority form of a CONNECT request is parsed as a URL whose scheme is the host, which is why it
	// must not be passed to FlParseUrl.
	if (FlUrlUtParseHttpRequestUrl(testCount, failCount, connectRequest, "http", parsedRequest, parsedUrl, &parsedUrlSize) == FL_URL_UT_RESULT_SUCCESS)
	{
		FL_UT_CHECK(FlUrlUtIsStringEqual(parsedUrl->schemeLength, parsedUrl->scheme, "example.com") && parsedUrl->hasOpaquePath && parsedUrl->hostType == FL_URL_HOST_TYPE_NONE, "FlUrlUtHttpServerRequests_ConnectTarget");
	}

	free(parsedRequest);
	free(parsedUrl);
	free(href);
}

// The URL and the base URL must be valid UTF-8, and every valid UTF-8 sequence is accepted.
static void FlUrlUtUtf8Validation(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlUrlUtHrefCase cases[] =
	{
		{ "http://h/\xF0\x9F\x98\x80", NULL, "http://h/%F0%9F%98%80" },
		{ "http://h/\xEF\xBF\xBF", NULL, "http://h/%EF%BF%BF" },
		{ "http://h/\xC2\x80", NULL, "http://h/%C2%80" },
		{ "http://h/\xF4\x8F\xBF\xBF", NULL, "http://h/%F4%8F%BF%BF" },
		{ "http://h/\xED\x9F\xBF", NULL, "http://h/%ED%9F%BF" },
		{ "http://h/\xEE\x80\x80", NULL, "http://h/%EE%80%80" },
		{ "http://h/\xFF", NULL, NULL },
		{ "http://h/\x80", NULL, NULL },
		{ "http://h/\xC0\x80", NULL, NULL },
		{ "http://h/\xC1\xBF", NULL, NULL },
		{ "http://h/\xE0\x80\x80", NULL, NULL },
		{ "http://h/\xF0\x80\x80\x80", NULL, NULL },
		{ "http://h/\xED\xA0\x80", NULL, NULL },
		{ "http://h/\xED\xBF\xBF", NULL, NULL },
		{ "http://h/\xF4\x90\x80\x80", NULL, NULL },
		{ "http://h/\xF5\x80\x80\x80", NULL, NULL },
		{ "http://h/\xC3", NULL, NULL },
		{ "http://h/\xE2\x82", NULL, NULL },
		{ "http://h/\xC3\t\xA9", NULL, NULL },
		{ "\xE9", NULL, NULL },
		{ "#\xFF", "http://h/", NULL },
		{ "x", "http://h/\xC3", NULL }
	};
	FlUrlUtExpectHrefs(testCount, failCount, FL_URL_UT_COUNT_OF(cases), cases, "FlUrlUtUtf8Validation");
}

/*
	The limits: the longest URL and base URL and one byte more, the largest numbers of path segments
	and query parameters and one more, and the parsed URLs that need the most space, which must fit in
	FL_URL_MAX_PARSED_URL_SIZE bytes.
*/
static void FlUrlUtLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The URLs of this case are at most FL_URL_MAX_LENGTH + 1 bytes long, and the pieces that they are
	// built from are at most a few bytes longer than that before the URL is cut to its length.
	static const size_t extraSize = 0x200;
	size_t urlBufferSize = FL_URL_MAX_LENGTH + extraSize;
	char* url = (char*)malloc(urlBufferSize);
	char* baseUrl = (char*)malloc(urlBufferSize);
	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtLimits_Allocation");
	FL_UT_CHECK(url != NULL && baseUrl != NULL, "FlUrlUtLimits_Allocation");
	if (url == NULL || baseUrl == NULL || parsedUrl == NULL)
	{
		free(url);
		free(baseUrl);
		free(parsedUrl);
		return;
	}

	// The longest URL is accepted, and one byte more is rejected.
	static const char longPrefix[] = "http://h/";
	size_t prefixLength = sizeof(longPrefix) - 1;
	memcpy(url, longPrefix, prefixLength);
	memset(url + prefixLength, 'a', FL_URL_MAX_LENGTH + 1 - prefixLength);
	if (FlUrlUtParse(testCount, failCount, FL_URL_MAX_LENGTH, url, 0, NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtLimits_LongestUrl"))
	{
		FL_UT_CHECK(parsedUrl->pathLength == FL_URL_MAX_LENGTH - prefixLength + 1 && parsedUrl->pathSegmentCount == 1, "FlUrlUtLimits_LongestUrlParsed");
	}
	(void)FlUrlUtParse(testCount, failCount, FL_URL_MAX_LENGTH + 1, url, 0, NULL, FL_URL_UT_RESULT_INVALID_DATA, parsedUrl, "FlUrlUtLimits_TooLongUrl");

	// The longest base URL is accepted, and one byte more is rejected.
	memcpy(baseUrl, url, FL_URL_MAX_LENGTH + 1);
	(void)FlUrlUtParse(testCount, failCount, 1, "x", FL_URL_MAX_LENGTH, baseUrl, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtLimits_LongestBaseUrl");
	(void)FlUrlUtParse(testCount, failCount, 1, "x", FL_URL_MAX_LENGTH + 1, baseUrl, FL_URL_UT_RESULT_INVALID_DATA, parsedUrl, "FlUrlUtLimits_TooLongBaseUrl");

	// A URL longer than the limit is rejected before any of it is read, so its bytes do not matter.
	memset(url, 0xFF, FL_URL_MAX_LENGTH + 1);
	(void)FlUrlUtParse(testCount, failCount, FL_URL_MAX_LENGTH + 1, url, 0, NULL, FL_URL_UT_RESULT_INVALID_DATA, parsedUrl, "FlUrlUtLimits_TooLongInvalidUrl");

	// The largest number of path segments is accepted, and one more is rejected, also when a later dot
	// segment would remove it again.
	size_t urlLength = FlUrlUtAppendRepeated(url, 0, "http://h", 1);
	urlLength = FlUrlUtAppendRepeated(url, urlLength, "/a", FL_URL_MAX_PATH_SEGMENT_COUNT);
	if (FlUrlUtParse(testCount, failCount, urlLength, url, 0, NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtLimits_MostSegments"))
	{
		FL_UT_CHECK(parsedUrl->pathSegmentCount == FL_URL_MAX_PATH_SEGMENT_COUNT, "FlUrlUtLimits_MostSegmentsCount");
	}
	size_t mostSegmentsLength = urlLength;
	urlLength = FlUrlUtAppendRepeated(url, mostSegmentsLength, "/", 1);
	(void)FlUrlUtParse(testCount, failCount, urlLength, url, 0, NULL, FL_URL_UT_RESULT_INVALID_DATA, parsedUrl, "FlUrlUtLimits_TooManySegments");
	urlLength = FlUrlUtAppendRepeated(url, mostSegmentsLength, "/..", 1);
	(void)FlUrlUtParse(testCount, failCount, urlLength, url, 0, NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtLimits_MostSegmentsThenDotSegment");
	urlLength = FlUrlUtAppendRepeated(url, mostSegmentsLength, "/b/..", 1);
	(void)FlUrlUtParse(testCount, failCount, urlLength, url, 0, NULL, FL_URL_UT_RESULT_INVALID_DATA, parsedUrl, "FlUrlUtLimits_TooManySegmentsAtOneTime");

	// The segments of the path of the base URL count too.
	memcpy(baseUrl, url, mostSegmentsLength);
	if (FlUrlUtParse(testCount, failCount, 1, "x", mostSegmentsLength, baseUrl, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtLimits_MostSegmentsFromBase"))
	{
		FL_UT_CHECK(parsedUrl->pathSegmentCount == FL_URL_MAX_PATH_SEGMENT_COUNT, "FlUrlUtLimits_MostSegmentsFromBaseCount");
	}
	(void)FlUrlUtParse(testCount, failCount, 3, "x/y", mostSegmentsLength, baseUrl, FL_URL_UT_RESULT_INVALID_DATA, parsedUrl, "FlUrlUtLimits_TooManySegmentsFromBase");

	// The largest number of query parameters is accepted, and one more is rejected. Empty pieces of the
	// query do not count.
	urlLength = FlUrlUtAppendRepeated(url, 0, "http://h/?", 1);
	urlLength = FlUrlUtAppendRepeated(url, urlLength, "a&", FL_URL_MAX_QUERY_PARAMETER_COUNT);
	if (FlUrlUtParse(testCount, failCount, urlLength, url, 0, NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtLimits_MostParameters"))
	{
		FL_UT_CHECK(parsedUrl->queryParameterCount == FL_URL_MAX_QUERY_PARAMETER_COUNT, "FlUrlUtLimits_MostParametersCount");
	}
	url[urlLength] = 'a';
	(void)FlUrlUtParse(testCount, failCount, urlLength + 1, url, 0, NULL, FL_URL_UT_RESULT_INVALID_DATA, parsedUrl, "FlUrlUtLimits_TooManyParameters");
	urlLength = FlUrlUtAppendRepeated(url, 0, "http://h/?", 1);
	urlLength = FlUrlUtAppendRepeated(url, urlLength, "&", FL_URL_MAX_QUERY_PARAMETER_COUNT * 4);
	url[urlLength] = 'a';
	if (FlUrlUtParse(testCount, failCount, urlLength + 1, url, 0, NULL, FL_URL_UT_RESULT_SUCCESS, parsedUrl, "FlUrlUtLimits_EmptyPiecesDoNotCount"))
	{
		FL_UT_CHECK(parsedUrl->queryParameterCount == 1, "FlUrlUtLimits_EmptyPiecesDoNotCountCount");
	}

	/*
		The parsed URLs that need the most space have every byte percent-encoded in their components.
		The first takes the longest base URL, whose path ends with an empty segment that the relative URL
		replaces, and the longest relative URL. The second has the largest numbers of segments and
		parameters. Both are accepted with a buffer of FL_URL_MAX_PARSED_URL_SIZE bytes, and the sizes
		the function reports are within that.
	*/
	size_t baseUrlLength = FlUrlUtAppendRepeated(baseUrl, 0, "http://h/", 1);
	memset(baseUrl + baseUrlLength, '"', FL_URL_MAX_LENGTH - baseUrlLength - 1);
	baseUrlLength = FL_URL_MAX_LENGTH - 1;
	baseUrlLength = FlUrlUtAppendRepeated(baseUrl, baseUrlLength, "/", 1);
	memset(url, '"', FL_URL_MAX_LENGTH);
	url[FL_URL_MAX_LENGTH / 2] = '?';
	size_t parsedUrlSize = FL_URL_UT_POISON_SIZE;
	HRESULT result = FlParseUrl(FL_URL_MAX_LENGTH, url, baseUrlLength, baseUrl, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_SUCCESS, "FlUrlUtLimits_LargestRelativeParsedUrl");
	FL_UT_CHECK(parsedUrlSize <= FL_URL_MAX_PARSED_URL_SIZE && parsedUrlSize > 5 * FL_URL_MAX_LENGTH, "FlUrlUtLimits_LargestRelativeParsedUrlSize");
	FL_UT_CHECK(result != FL_URL_UT_RESULT_SUCCESS || FlUrlUtIsParsedUrlConsistent(parsedUrl, parsedUrlSize), "FlUrlUtLimits_LargestRelativeParsedUrlConsistent");

	static const char largestPrefix[] = "s://u:p@h:1";
	urlLength = FlUrlUtAppendRepeated(url, 0, largestPrefix, 1);
	urlLength = FlUrlUtAppendRepeated(url, urlLength, "/\"", FL_URL_MAX_PATH_SEGMENT_COUNT);
	urlLength = FlUrlUtAppendRepeated(url, urlLength, "?", 1);
	urlLength = FlUrlUtAppendRepeated(url, urlLength, "\"&", FL_URL_MAX_QUERY_PARAMETER_COUNT - 1);
	size_t fillLength = FL_URL_MAX_LENGTH - urlLength - 2;
	memset(url + urlLength, '"', fillLength);
	urlLength += fillLength;
	urlLength = FlUrlUtAppendRepeated(url, urlLength, "#\"", 1);
	FL_UT_CHECK(urlLength == FL_URL_MAX_LENGTH, "FlUrlUtLimits_LargestParsedUrlLength");
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(urlLength, url, 0, NULL, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_SUCCESS, "FlUrlUtLimits_LargestParsedUrl");
	FL_UT_CHECK(parsedUrlSize <= FL_URL_MAX_PARSED_URL_SIZE && parsedUrlSize > 3 * FL_URL_MAX_LENGTH, "FlUrlUtLimits_LargestParsedUrlSize");
	FL_UT_CHECK(result != FL_URL_UT_RESULT_SUCCESS || (parsedUrl->pathSegmentCount == FL_URL_MAX_PATH_SEGMENT_COUNT && parsedUrl->queryParameterCount == FL_URL_MAX_QUERY_PARAMETER_COUNT), "FlUrlUtLimits_LargestParsedUrlCounts");
	FL_UT_CHECK(result != FL_URL_UT_RESULT_SUCCESS || FlUrlUtIsParsedUrlConsistent(parsedUrl, parsedUrlSize), "FlUrlUtLimits_LargestParsedUrlConsistent");

	free(url);
	free(baseUrl);
	free(parsedUrl);
}

/*
	The buffer contract: the size query, a buffer one byte too small, a buffer of the exact size and a
	larger one, and a rejected URL with a buffer that is too small.
*/
static void FlUrlUtBufferContract(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char url[] = "../x?c=d&e#f";
	static const char baseUrl[] = "http://u@h:1/a/b";
	size_t urlLength = sizeof(url) - 1;
	size_t baseUrlLength = sizeof(baseUrl) - 1;

	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtBufferContract_Allocation");
	if (parsedUrl == NULL)
	{
		return;
	}

	// The size query writes the required size and nothing else.
	size_t requiredSize = FL_URL_UT_POISON_SIZE;
	HRESULT result = FlParseUrl(urlLength, url, baseUrlLength, baseUrl, 0, NULL, &requiredSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INSUFFICIENT_BUFFER, "FlUrlUtBufferContract_SizeQueryResult");
	FL_UT_CHECK(requiredSize >= sizeof(FlParsedUrl) && requiredSize <= FL_URL_MAX_PARSED_URL_SIZE, "FlUrlUtBufferContract_SizeQuerySize");
	if (result != FL_URL_UT_RESULT_INSUFFICIENT_BUFFER || requiredSize < sizeof(FlParsedUrl) || requiredSize > FL_URL_MAX_PARSED_URL_SIZE)
	{
		free(parsedUrl);
		return;
	}

	// A buffer one byte too small is not written.
	memset(parsedUrl, FL_URL_UT_POISON_BYTE, FL_URL_MAX_PARSED_URL_SIZE);
	size_t parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(urlLength, url, baseUrlLength, baseUrl, requiredSize - 1, parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INSUFFICIENT_BUFFER, "FlUrlUtBufferContract_TooSmallResult");
	FL_UT_CHECK(parsedUrlSize == requiredSize, "FlUrlUtBufferContract_TooSmallSize");
	FL_UT_CHECK(FlUrlUtIsPoisoned(FL_URL_MAX_PARSED_URL_SIZE, parsedUrl), "FlUrlUtBufferContract_TooSmallUntouched");

	// A buffer of the exact size is filled, and nothing after it is written.
	FL_UT_CHECK(requiredSize + FL_URL_UT_GUARD_SIZE <= FL_URL_MAX_PARSED_URL_SIZE, "FlUrlUtBufferContract_GuardFits");
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(urlLength, url, baseUrlLength, baseUrl, requiredSize, parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_SUCCESS, "FlUrlUtBufferContract_ExactResult");
	FL_UT_CHECK(parsedUrlSize == requiredSize, "FlUrlUtBufferContract_ExactSize");
	FL_UT_CHECK(FlUrlUtIsPoisoned(FL_URL_UT_GUARD_SIZE, (const uint8_t*)parsedUrl + requiredSize), "FlUrlUtBufferContract_ExactGuardUntouched");
	FL_UT_CHECK(result != FL_URL_UT_RESULT_SUCCESS || FlUrlUtIsParsedUrlConsistent(parsedUrl, parsedUrlSize), "FlUrlUtBufferContract_ExactConsistent");
	FL_UT_CHECK(result != FL_URL_UT_RESULT_SUCCESS || (FlUrlUtIsStringEqual(parsedUrl->pathLength, parsedUrl->path, "/x") && FlUrlUtIsStringEqual(parsedUrl->usernameLength, parsedUrl->username, "u") && parsedUrl->queryParameterCount == 2), "FlUrlUtBufferContract_ExactContent");

	// A larger buffer gives the same size.
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(urlLength, url, baseUrlLength, baseUrl, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_SUCCESS && parsedUrlSize == requiredSize, "FlUrlUtBufferContract_LargerBuffer");

	// A rejected URL is reported as rejected also when the buffer is too small, and its size is zero.
	static const char invalidUrl[] = "http://h:99999/";
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(sizeof(invalidUrl) - 1, invalidUrl, 0, NULL, 0, NULL, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INVALID_DATA && parsedUrlSize == 0, "FlUrlUtBufferContract_RejectedSizeQuery");
	memset(parsedUrl, FL_URL_UT_POISON_BYTE, FL_URL_MAX_PARSED_URL_SIZE);
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(sizeof(invalidUrl) - 1, invalidUrl, 0, NULL, sizeof(FlParsedUrl), parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INVALID_DATA && parsedUrlSize == 0, "FlUrlUtBufferContract_RejectedSmallBuffer");
	FL_UT_CHECK(FlUrlUtIsPoisoned(FL_URL_MAX_PARSED_URL_SIZE, parsedUrl), "FlUrlUtBufferContract_RejectedUntouched");

	// The empty URL may be given as a NULL pointer. Without a base URL it is rejected, and with one it is
	// the base URL without its fragment.
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(0, NULL, 0, NULL, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INVALID_DATA && parsedUrlSize == 0, "FlUrlUtBufferContract_EmptyNullUrl");
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(0, NULL, baseUrlLength, baseUrl, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_SUCCESS && FlUrlUtIsParsedUrlConsistent(parsedUrl, parsedUrlSize), "FlUrlUtBufferContract_EmptyNullUrlWithBase");
	FL_UT_CHECK(result != FL_URL_UT_RESULT_SUCCESS || FlUrlUtIsStringEqual(parsedUrl->pathLength, parsedUrl->path, "/a/b"), "FlUrlUtBufferContract_EmptyNullUrlWithBasePath");

	free(parsedUrl);
}

// The bytes of a parsed URL depend on nothing but the URL, the base URL and the address of the buffer,
// so parsing into the same buffer filled with different bytes gives the same bytes.
static void FlUrlUtDeterminism(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t firstFill = 0x00;
	static const uint8_t secondFill = 0xFF;

	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtDeterminism_Allocation");
	uint8_t* firstCopy = (uint8_t*)malloc(FL_URL_MAX_PARSED_URL_SIZE);
	FL_UT_CHECK(firstCopy != NULL, "FlUrlUtDeterminism_Allocation");
	if (parsedUrl == NULL || firstCopy == NULL)
	{
		free(parsedUrl);
		free(firstCopy);
		return;
	}

	size_t incorrectCount = 0;
	size_t acceptedCount = 0;
	for (size_t n = FL_URL_UT_COUNT_OF(FL_URL_UT_SEEDS), i = 0; i < n; i++)
	{
		const char* url = FL_URL_UT_SEEDS[i].url;
		const char* baseUrl = FL_URL_UT_SEEDS[i].baseUrl;
		size_t urlLength = strlen(url);
		size_t baseUrlLength = FlUrlUtLength(baseUrl);

		memset(parsedUrl, firstFill, FL_URL_MAX_PARSED_URL_SIZE);
		size_t firstSize = FL_URL_UT_POISON_SIZE;
		HRESULT firstResult = FlParseUrl(urlLength, url, baseUrlLength, baseUrl, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &firstSize);
		if (firstResult == FL_URL_UT_RESULT_SUCCESS)
		{
			memcpy(firstCopy, parsedUrl, firstSize);
			++acceptedCount;
		}

		memset(parsedUrl, secondFill, FL_URL_MAX_PARSED_URL_SIZE);
		size_t secondSize = FL_URL_UT_POISON_SIZE;
		HRESULT secondResult = FlParseUrl(urlLength, url, baseUrlLength, baseUrl, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &secondSize);

		if (firstResult != secondResult || firstSize != secondSize || (firstResult == FL_URL_UT_RESULT_SUCCESS && memcmp(firstCopy, parsedUrl, firstSize) != 0))
		{
			++incorrectCount;
			FlUrlUtPrintFailure("FlUrlUtDeterminism", "parsed URL depends on the buffer content", urlLength, url, baseUrlLength, baseUrl);
		}
	}
	FL_UT_CHECK(incorrectCount == 0, "FlUrlUtDeterminism");
	FL_UT_CHECK(acceptedCount == FL_URL_UT_COUNT_OF(FL_URL_UT_SEEDS), "FlUrlUtDeterminism_SeedsAccepted");

	free(parsedUrl);
	free(firstCopy);
}

/*
	Randomly mutated URLs.

	Every mutated URL must either be accepted with a parsed URL that satisfies the invariants of every
	parsed URL, or be rejected with a size of zero. An accepted URL must also give the same size to the
	size query, and its serialization must be accepted again, without a base URL, as a parsed URL with
	the same content, because the WHATWG URL Standard requires that parsing a serialized URL gives the
	same URL. The sequence of mutations is pseudo random with a fixed seed, so every run parses the same
	URLs.
*/
static void FlUrlUtMutationSweep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtMutationSweep_Allocation");
	FlParsedUrl* reparsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtMutationSweep_Allocation");
	char* href = (char*)malloc(FL_URL_UT_HREF_BUFFER_SIZE);
	FL_UT_CHECK(href != NULL, "FlUrlUtMutationSweep_Allocation");
	if (parsedUrl == NULL || reparsedUrl == NULL || href == NULL)
	{
		free(parsedUrl);
		free(reparsedUrl);
		free(href);
		return;
	}

	size_t seedCount = FL_URL_UT_COUNT_OF(FL_URL_UT_SEEDS);
	size_t alphabetLength = sizeof(FL_URL_UT_MUTATION_ALPHABET) - 1;
	uint32_t randomState = FL_URL_UT_MUTATION_RANDOM_SEED;
	size_t incorrectCount = 0;
	size_t acceptedCount = 0;
	size_t firstFailingIteration = FL_URL_UT_NO_FAILING_ITERATION;
	char url[FL_URL_UT_MUTATION_BUFFER_SIZE];

	for (size_t iteration = 0; iteration != FL_URL_UT_MUTATION_ITERATION_COUNT; ++iteration)
	{
		const FlUrlUtSeed* seed = &FL_URL_UT_SEEDS[FlUrlUtNextRandom(&randomState) % seedCount];
		size_t urlLength = strlen(seed->url);
		size_t baseUrlLength = FlUrlUtLength(seed->baseUrl);
		memcpy(url, seed->url, urlLength);

		size_t mutationCount = 1 + (FlUrlUtNextRandom(&randomState) % FL_URL_UT_MAX_MUTATION_COUNT);
		for (size_t mutationIndex = 0; mutationIndex != mutationCount; ++mutationIndex)
		{
			uint32_t mutationKind = FlUrlUtNextRandom(&randomState) % FL_URL_UT_MUTATION_KIND_COUNT;
			char replacement = FL_URL_UT_MUTATION_ALPHABET[FlUrlUtNextRandom(&randomState) % alphabetLength];
			size_t position = (urlLength != 0) ? (FlUrlUtNextRandom(&randomState) % urlLength) : 0;
			if (mutationKind == FL_URL_UT_MUTATION_KIND_REPLACE && urlLength != 0)
			{
				url[position] = replacement;
			}
			else if (mutationKind == FL_URL_UT_MUTATION_KIND_INSERT && urlLength < sizeof(url))
			{
				memmove(url + position + 1, url + position, urlLength - position);
				url[position] = replacement;
				++urlLength;
			}
			else if (mutationKind == FL_URL_UT_MUTATION_KIND_DELETE && urlLength != 0)
			{
				memmove(url + position, url + position + 1, urlLength - position - 1);
				--urlLength;
			}
			else if (mutationKind == FL_URL_UT_MUTATION_KIND_TRUNCATE)
			{
				urlLength = position;
			}
		}

		size_t parsedUrlSize = FL_URL_UT_POISON_SIZE;
		HRESULT result = FlParseUrl(urlLength, url, baseUrlLength, seed->baseUrl, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &parsedUrlSize);
		int isCorrect = 0;
		const char* reason = "incorrect result";
		if (result == FL_URL_UT_RESULT_SUCCESS)
		{
			++acceptedCount;
			size_t queriedSize = FL_URL_UT_POISON_SIZE;
			HRESULT queryResult = FlParseUrl(urlLength, url, baseUrlLength, seed->baseUrl, 0, NULL, &queriedSize);
			isCorrect = FlUrlUtIsParsedUrlConsistent(parsedUrl, parsedUrlSize) && queryResult == FL_URL_UT_RESULT_INSUFFICIENT_BUFFER && queriedSize == parsedUrlSize;
			if (isCorrect)
			{
				size_t hrefLength = FlUrlUtSerialize(parsedUrl, FL_URL_UT_HREF_BUFFER_SIZE, href);
				size_t reparsedUrlSize = FL_URL_UT_POISON_SIZE;
				HRESULT reparseResult = (hrefLength != FL_URL_UT_POISON_SIZE) ? FlParseUrl(hrefLength, href, 0, NULL, FL_URL_MAX_PARSED_URL_SIZE, reparsedUrl, &reparsedUrlSize) : FL_URL_UT_RESULT_INVALID_DATA;
				isCorrect = reparseResult == FL_URL_UT_RESULT_SUCCESS && FlUrlUtAreParsedUrlsEqual(parsedUrl, reparsedUrl);
				reason = "serialization parses differently";
			}
		}
		else if (result == FL_URL_UT_RESULT_INVALID_DATA)
		{
			isCorrect = (parsedUrlSize == 0);
		}

		if (!isCorrect)
		{
			if (firstFailingIteration == FL_URL_UT_NO_FAILING_ITERATION)
			{
				firstFailingIteration = iteration;
				FlUrlUtPrintFailure("FlUrlUtMutationSweep", reason, urlLength, url, baseUrlLength, seed->baseUrl);
			}
			++incorrectCount;
		}
	}

	FL_UT_CHECK(incorrectCount == 0, "FlUrlUtMutationSweep");
	// The sweep is only meaningful when it parses both accepted and rejected URLs.
	FL_UT_CHECK(acceptedCount != 0 && acceptedCount != FL_URL_UT_MUTATION_ITERATION_COUNT, "FlUrlUtMutationSweep_MixedResults");

	free(parsedUrl);
	free(reparsedUrl);
	free(href);
}

#ifdef _WIN32

/*
	Reads and writes stay inside the buffers of the caller.

	A read past the end of the URL or the base URL, or a write past the end of the parsed URL, may go
	unnoticed by every other test in this file, so this one reserves memory regions whose first and last
	page can not be accessed. It parses every prefix of every seed URL, against the seed base URL placed
	at the end of another region, with the URL ending right before the last page of its region and the
	parsed URL ending as close to the last page of a third region as its alignment allows. A read or a
	write past either end ends the test process.
*/
static void FlUrlUtReadsAndWritesStayInsideBuffers(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	SYSTEM_INFO systemInformation;
	GetSystemInfo(&systemInformation);
	size_t pageSize = (size_t)systemInformation.dwPageSize;
	size_t dataRegionSize = pageSize;
	size_t outputRegionSize = ((FL_URL_MAX_PARSED_URL_SIZE + pageSize - 1) / pageSize) * pageSize;

	// The whole regions are reserved without access, and only the pages in the middle of them are
	// committed, so the page before them and the page after them can never be accessed.
	uint8_t* urlRegion = (uint8_t*)VirtualAlloc(NULL, dataRegionSize + (2 * pageSize), MEM_RESERVE, PAGE_NOACCESS);
	uint8_t* baseUrlRegion = (uint8_t*)VirtualAlloc(NULL, dataRegionSize + (2 * pageSize), MEM_RESERVE, PAGE_NOACCESS);
	uint8_t* outputRegion = (uint8_t*)VirtualAlloc(NULL, outputRegionSize + (2 * pageSize), MEM_RESERVE, PAGE_NOACCESS);
	FL_UT_CHECK(urlRegion != NULL && baseUrlRegion != NULL && outputRegion != NULL, "FlUrlUtReadsAndWritesStayInsideBuffers_Reservation");
	uint8_t* urlBegin = (urlRegion != NULL) ? (uint8_t*)VirtualAlloc(urlRegion + pageSize, dataRegionSize, MEM_COMMIT, PAGE_READWRITE) : NULL;
	uint8_t* baseUrlBegin = (baseUrlRegion != NULL) ? (uint8_t*)VirtualAlloc(baseUrlRegion + pageSize, dataRegionSize, MEM_COMMIT, PAGE_READWRITE) : NULL;
	uint8_t* outputBegin = (outputRegion != NULL) ? (uint8_t*)VirtualAlloc(outputRegion + pageSize, outputRegionSize, MEM_COMMIT, PAGE_READWRITE) : NULL;
	FL_UT_CHECK(urlBegin != NULL && baseUrlBegin != NULL && outputBegin != NULL, "FlUrlUtReadsAndWritesStayInsideBuffers_Commit");

	if (urlBegin != NULL && baseUrlBegin != NULL && outputBegin != NULL)
	{
		uint8_t* urlEnd = urlBegin + dataRegionSize;
		uint8_t* baseUrlEnd = baseUrlBegin + dataRegionSize;
		uint8_t* outputEnd = outputBegin + outputRegionSize;
		size_t incorrectCount = 0;
		for (size_t n = FL_URL_UT_COUNT_OF(FL_URL_UT_SEEDS), i = 0; i < n; i++)
		{
			const char* seed = FL_URL_UT_SEEDS[i].url;
			size_t seedLength = strlen(seed);
			size_t baseUrlLength = FlUrlUtLength(FL_URL_UT_SEEDS[i].baseUrl);
			char* baseUrl = NULL;
			if (FL_URL_UT_SEEDS[i].baseUrl != NULL)
			{
				baseUrl = (char*)(baseUrlEnd - baseUrlLength);
				memcpy(baseUrl, FL_URL_UT_SEEDS[i].baseUrl, baseUrlLength);
			}

			for (size_t prefixLength = 0; prefixLength <= seedLength; ++prefixLength)
			{
				char* url = (char*)(urlEnd - prefixLength);
				memcpy(url, seed, prefixLength);

				size_t requiredSize = FL_URL_UT_POISON_SIZE;
				HRESULT result = FlParseUrl(prefixLength, url, baseUrlLength, baseUrl, 0, NULL, &requiredSize);
				if (result == FL_URL_UT_RESULT_INVALID_DATA)
				{
					incorrectCount += (requiredSize != 0) ? 1 : 0;
					continue;
				}
				if (result != FL_URL_UT_RESULT_INSUFFICIENT_BUFFER || requiredSize > outputRegionSize)
				{
					++incorrectCount;
					continue;
				}

				// The parsed URL begins at the highest aligned address at which it fits before the end
				// of the region, and is given exactly the bytes up to that end.
				uintptr_t outputAddress = ((uintptr_t)(outputEnd - requiredSize)) & ~(uintptr_t)(sizeof(size_t) - 1);
				FlParsedUrl* parsedUrl = (FlParsedUrl*)outputAddress;
				size_t bufferSize = (size_t)(outputEnd - (uint8_t*)parsedUrl);
				size_t parsedUrlSize = FL_URL_UT_POISON_SIZE;
				result = FlParseUrl(prefixLength, url, baseUrlLength, baseUrl, bufferSize, parsedUrl, &parsedUrlSize);
				if (result != FL_URL_UT_RESULT_SUCCESS || parsedUrlSize != requiredSize || !FlUrlUtIsParsedUrlConsistent(parsedUrl, parsedUrlSize))
				{
					++incorrectCount;
					FlUrlUtPrintFailure("FlUrlUtReadsAndWritesStayInsideBuffers", "incorrect result", prefixLength, url, baseUrlLength, baseUrl);
				}
			}
		}
		FL_UT_CHECK(incorrectCount == 0, "FlUrlUtReadsAndWritesStayInsideBuffers");
	}

	uint8_t* regions[] = { urlRegion, baseUrlRegion, outputRegion };
	for (size_t n = FL_URL_UT_COUNT_OF(regions), i = 0; i < n; i++)
	{
		if (regions[i] != NULL)
		{
			BOOL isReleased = VirtualFree(regions[i], 0, MEM_RELEASE);
			FL_UT_CHECK(isReleased, "FlUrlUtReadsAndWritesStayInsideBuffers_Release");
		}
	}
}

#endif // _WIN32

#ifdef NDEBUG

/*
	Parameters that do not meet the requirements of FlUrl.h, which the function reports as invalid
	data instead of using them.

	The parser also asserts these requirements, and a failed assertion ends the test process, so this
	case exists only in a build without assertions, which is a build that defines NDEBUG. The unit test
	build script does not define it.
*/
static void FlUrlUtInvalidParameters(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char url[] = "http://h/";
	size_t urlLength = sizeof(url) - 1;

	FlParsedUrl* parsedUrl = FlUrlUtAllocateParsedUrl(testCount, failCount, "FlUrlUtInvalidParameters_Allocation");
	if (parsedUrl == NULL)
	{
		return;
	}

	// A URL that has a length but no address.
	size_t parsedUrlSize = FL_URL_UT_POISON_SIZE;
	HRESULT result = FlParseUrl(urlLength, NULL, 0, NULL, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INVALID_DATA && parsedUrlSize == 0, "FlUrlUtInvalidParameters_NullUrlWithLength");

	// A base URL that has a length but no address.
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(urlLength, url, 1, NULL, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INVALID_DATA && parsedUrlSize == 0, "FlUrlUtInvalidParameters_NullBaseUrlWithLength");

	// A buffer that has a size but no address.
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(urlLength, url, 0, NULL, FL_URL_MAX_PARSED_URL_SIZE, NULL, &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INVALID_DATA && parsedUrlSize == 0, "FlUrlUtInvalidParameters_NullBufferWithSize");

	// Nowhere to write the size to.
	result = FlParseUrl(urlLength, url, 0, NULL, FL_URL_MAX_PARSED_URL_SIZE, parsedUrl, NULL);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INVALID_DATA, "FlUrlUtInvalidParameters_NullSize");

	// A buffer that is not aligned for the structure is not written.
	memset(parsedUrl, FL_URL_UT_POISON_BYTE, FL_URL_MAX_PARSED_URL_SIZE);
	parsedUrlSize = FL_URL_UT_POISON_SIZE;
	result = FlParseUrl(urlLength, url, 0, NULL, FL_URL_MAX_PARSED_URL_SIZE - 1, (FlParsedUrl*)((uint8_t*)parsedUrl + 1), &parsedUrlSize);
	FL_UT_CHECK(result == FL_URL_UT_RESULT_INVALID_DATA && parsedUrlSize == 0, "FlUrlUtInvalidParameters_MisalignedBuffer");
	FL_UT_CHECK(FlUrlUtIsPoisoned(FL_URL_MAX_PARSED_URL_SIZE, parsedUrl), "FlUrlUtInvalidParameters_MisalignedBufferUntouched");

	free(parsedUrl);
}

#endif // NDEBUG

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlUrlUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlUrlUtComponents);
	FL_UT_RUN_CASE(FlUrlUtPreprocessing);
	FL_UT_RUN_CASE(FlUrlUtSchemes);
	FL_UT_RUN_CASE(FlUrlUtCredentials);
	FL_UT_RUN_CASE(FlUrlUtDomainsAndOpaqueHosts);
	FL_UT_RUN_CASE(FlUrlUtIpv4Addresses);
	FL_UT_RUN_CASE(FlUrlUtIpv6Addresses);
	FL_UT_RUN_CASE(FlUrlUtPorts);
	FL_UT_RUN_CASE(FlUrlUtPaths);
	FL_UT_RUN_CASE(FlUrlUtOpaquePaths);
	FL_UT_RUN_CASE(FlUrlUtQueriesAndFragments);
	FL_UT_RUN_CASE(FlUrlUtRelativeUrls);
	FL_UT_RUN_CASE(FlUrlUtFileUrls);
	FL_UT_RUN_CASE(FlUrlUtPathSegments);
	FL_UT_RUN_CASE(FlUrlUtQueryParameters);
	FL_UT_RUN_CASE(FlUrlUtBrowserUrls);
	FL_UT_RUN_CASE(FlUrlUtHttpServerRequests);
	FL_UT_RUN_CASE(FlUrlUtUtf8Validation);
	FL_UT_RUN_CASE(FlUrlUtLimits);
	FL_UT_RUN_CASE(FlUrlUtBufferContract);
	FL_UT_RUN_CASE(FlUrlUtDeterminism);
	FL_UT_RUN_CASE(FlUrlUtMutationSweep);
#ifdef _WIN32
	FL_UT_RUN_CASE(FlUrlUtReadsAndWritesStayInsideBuffers);
#endif // _WIN32
#ifdef NDEBUG
	FL_UT_RUN_CASE(FlUrlUtInvalidParameters);
#endif // NDEBUG
}
