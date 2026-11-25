/*
	HTTP request framing unit tests by Santtu S. Nyman.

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

		Unit tests for FlHttpParseRequestLength, and for the functions of the usage pattern of
		FlHttp.h that read a request piece by piece with the same rules: FlHttpParseRequestHeader,
		FlHttpGetRequestBodyType, FlHttpParseRequestChunk, FlHttpSeekToNextRequestChunk and
		FlHttpParseRequestTrailer.

		FlHttpParseRequestLength rejects a request only when the length of the request is
		impossible to determine or ambiguous. A request that is malformed in a way that leaves its
		length clear is therefore expected to be accepted and framed to its exact size, and a check
		that expects a rejection does so only for a request whose length is impossible to determine
		or ambiguous. Validating everything else is left to the caller of the parser.

		The tests are written against the contract documented in FlHttp.h rather than against the
		implementation. Because the input of the parser is untrusted network data, most of the
		cases are attempts to break it: truncated messages, malformed lines, contradicting body
		length fields, oversized lines and randomly mutated messages.

		Test data is kept as plain string literals wherever it contains no null bytes, so that the
		message being parsed can be read directly from the test.
*/

#include "FlUt.h"
#include "../include/FlHttp.h"
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "FlHttpUtReferenceData.h"
#ifdef _WIN32
// The buffer bounds test places its buffers next to pages that can not be accessed, which it gets
// from the virtual memory functions of the operating system.
#include <Windows.h>
#endif // _WIN32

// ---------------------------------------------------------------------------
// Expected results and test helpers
// ---------------------------------------------------------------------------

#define FL_HTTP_UT_RESULT_SUCCESS HRESULT_FROM_WIN32(ERROR_SUCCESS)
#define FL_HTTP_UT_RESULT_MORE_DATA HRESULT_FROM_WIN32(ERROR_MORE_DATA)
#define FL_HTTP_UT_RESULT_INVALID_DATA HRESULT_FROM_WIN32(ERROR_INVALID_DATA)
#define FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)

// Byte value that the buffers of parsed requests are filled with before a call, so that a call that
// writes where it must not is noticed.
#define FL_HTTP_UT_POISON_BYTE 0xA5

// Size of the text that FlHttpUtFormatParsedRequest writes for the short requests of the table driven
// cases of the header parser.
#define FL_HTTP_UT_FORMATTED_REQUEST_SIZE 0x400

// Size of the working buffer that the header parser cases build a message in from two parts.
#define FL_HTTP_UT_MESSAGE_BUFFER_SIZE 0x200

// Number of seed requests of the mutation sweep of the header parser.
#define FL_HTTP_UT_HEADER_SEED_REQUEST_COUNT 4

// Number of continuation contexts filled with pseudo random bytes that the context case of the header
// parser gives to the parser.
#define FL_HTTP_UT_RANDOM_CONTEXT_COUNT 20000

// Base of the decimal digits that number the field names of the field name count case.
#define FL_HTTP_UT_DECIMAL_BASE 10

// Size of a numbered field line "Hddd: v\r\n" of the field name count case.
#define FL_HTTP_UT_NUMBERED_FIELD_LINE_SIZE 9

// Value written to the output variable before every call, so that a call that fails to write it is
// noticed instead of accidentally passing.
#define FL_HTTP_UT_POISON_SIZE ((size_t)~(size_t)0)

// Size of the working buffer used by the tests that build oversized messages.
#define FL_HTTP_UT_BUILD_BUFFER_SIZE 0x20000

// Number of randomly mutated messages parsed by the mutation sweep.
#define FL_HTTP_UT_MUTATION_ITERATION_COUNT 20000

// Size of the working buffer of the mutation sweep.
#define FL_HTTP_UT_MUTATION_BUFFER_SIZE 0x100

// Marks "no failing item seen" in the sweeps that report the first item that went wrong.
#define FL_HTTP_UT_NO_FAILING_ITERATION ((size_t)~(size_t)0)

// Number of requests generated from the template of the templated chunked request test.
#define FL_HTTP_UT_TEMPLATED_REQUEST_COUNT 1024

// Seed of the pseudo random sequence of the templated chunked request test. It is fixed, so every
// run of the test generates the same requests.
#define FL_HTTP_UT_TEMPLATED_REQUEST_RANDOM_SEED 0x2468ACE1U

// Size of the working buffer of the templated chunked request test. The longest request the template
// can produce, together with the longest data that may follow it, is a little under 700 bytes.
#define FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE 0x400

// Largest chunk data size of the templated chunked request test. It must stay below 0x10 because the
// chunk size is written as a single hexadecimal digit.
#define FL_HTTP_UT_TEMPLATED_REQUEST_MAX_CHUNK_DATA_SIZE 10

// Largest number of whitespace characters in a whitespace run of the original template of the
// templated chunked request test.
#define FL_HTTP_UT_TEMPLATED_REQUEST_ORIGINAL_WHITESPACE_COUNT 2

// Largest number of whitespace characters in a whitespace run that the templated chunked request
// test generates where the original template has none.
#define FL_HTTP_UT_TEMPLATED_REQUEST_ADDED_WHITESPACE_COUNT 3

// Size of the unterminated request line that the leading empty line test places behind a run of
// empty lines. It is far below FL_HTTP_MAX_REQUEST_LINE_SIZE, so only the header section limit can
// refuse the line.
#define FL_HTTP_UT_PARTIAL_REQUEST_LINE_SIZE 0x100

// Number of distinct byte values, which the byte sweeps of the non-framing content test go through.
#define FL_HTTP_UT_BYTE_VALUE_COUNT 0x100

// Largest content size of the field lines that the trailer section size test fills a trailer section
// with. It is far below FL_HTTP_MAX_FIELD_LINE_SIZE, so no line of the fill is anywhere near the field
// line limit, and large enough to keep the number of lines far below FL_HTTP_MAX_FIELD_LINE_COUNT.
#define FL_HTTP_UT_SHORT_FIELD_LINE_SIZE 0x400

// Size of the unterminated field line that the trailer section size test places at the end of a
// trailer section. It is far below FL_HTTP_MAX_FIELD_LINE_SIZE, so only the trailer section limit can
// refuse the line.
#define FL_HTTP_UT_PARTIAL_TRAILER_LINE_SIZE 0x20

// Largest size of the data of a reference request of which the buffer bounds test parses every
// prefix. The data of a larger reference request is parsed only as a whole.
#define FL_HTTP_UT_GUARDED_PREFIX_DATA_SIZE 0x400

// Number of requests of the continuation property test.
#define FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT 3

// Size of the working buffer of the continuation property test, which every request of the test must
// fit in.
#define FL_HTTP_UT_CONTINUATION_PROPERTY_BUFFER_SIZE 0x100

// Parses a message with a continuation context that has been filled with zero bytes, which is the
// single call form of the parsing operation.
static HRESULT FlHttpUtParseOnce(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _Out_ size_t* parsedDataSize)
{
	FlHttpParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	return FlHttpParseRequestLength(requestDataSize, requestData, parsedDataSize, &parsingContinuationContext);
}

/*
	Parses a message by feeding it to the parser in increments of at most incrementSize bytes,
	carrying one continuation context from call to call, and returns the result of the last call.

	Every call before the last one must report that more data is required, and the size it reports
	must never exceed the amount of data that has been given to the parser. Every departure from
	that is counted into incorrectStepCount.
*/
static HRESULT FlHttpUtParseIncrementally(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t incrementSize, _Out_ size_t* parsedDataSize, _Inout_ size_t* incorrectStepCount)
{
	FlHttpParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));

	size_t availableSize = 0;
	for (;;)
	{
		size_t remainingSize = requestDataSize - availableSize;
		availableSize += (remainingSize < incrementSize) ? remainingSize : incrementSize;

		*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpParseRequestLength(availableSize, requestData, parsedDataSize, &parsingContinuationContext);
		if (*parsedDataSize > availableSize)
		{
			++(*incorrectStepCount);
		}
		if (result != FL_HTTP_UT_RESULT_MORE_DATA || availableSize == requestDataSize)
		{
			return result;
		}
	}
}

// Calls the parser and checks the return value together with the invariants that the output value
// must satisfy for that return value, whatever the input was.
static void FlHttpUtExpectResult(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ HRESULT expectedResult, _In_ const char* testName)
{
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result = FlHttpUtParseOnce(requestDataSize, requestData, &parsedDataSize);

	++(*testCount);
	if (result != expectedResult)
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX, expected 0x%08lX\n", testName, (unsigned long)result, (unsigned long)expectedResult);
	}

	FL_UT_CHECK(parsedDataSize <= requestDataSize, testName);
	FL_UT_CHECK(result != FL_HTTP_UT_RESULT_INVALID_DATA || parsedDataSize == 0, testName);
}

// Calls the parser and checks that it accepts the message and reports the expected request size.
static void FlHttpUtExpectSuccess(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t expectedRequestSize, _In_ const char* testName)
{
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result = FlHttpUtParseOnce(requestDataSize, requestData, &parsedDataSize);

	++(*testCount);
	if (result != FL_HTTP_UT_RESULT_SUCCESS || parsedDataSize != expectedRequestSize)
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX size %zu, expected 0x%08lX size %zu\n", testName, (unsigned long)result, parsedDataSize, (unsigned long)FL_HTTP_UT_RESULT_SUCCESS, expectedRequestSize);
	}
}

// Parses a null terminated message and checks the return value of the parser.
static void FlHttpUtExpectTextResult(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ const char* requestText, _In_ HRESULT expectedResult, _In_ const char* testName)
{
	FlHttpUtExpectResult(testCount, failCount, strlen(requestText), requestText, expectedResult, testName);
}

// Parses a null terminated message and checks that the parser accepts exactly the whole string as
// one request.
static void FlHttpUtExpectCompleteText(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ const char* requestText, _In_ const char* testName)
{
	size_t requestTextSize = strlen(requestText);
	FlHttpUtExpectSuccess(testCount, failCount, requestTextSize, requestText, requestTextSize, testName);
}

// Checks that every non-empty proper prefix of a complete message is reported as incomplete and that
// the complete message is reported with its exact size. This is the property a server depends on
// when it parses a receive buffer that is filled one packet at a time. An empty buffer holds no
// request at all and is reported as invalid, so the prefixes start with the first byte.
static void FlHttpUtCheckEveryPrefix(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t requestSize, _In_reads_bytes_(requestSize) const void* requestData, _In_ const char* testName)
{
	size_t incorrectPrefixCount = 0;
	for (size_t prefixSize = 1; prefixSize != requestSize; ++prefixSize)
	{
		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpUtParseOnce(prefixSize, requestData, &parsedDataSize);
		if (result != FL_HTTP_UT_RESULT_MORE_DATA || parsedDataSize > prefixSize)
		{
			++incorrectPrefixCount;
		}
	}
	FL_UT_CHECK(incorrectPrefixCount == 0, testName);
	FlHttpUtExpectSuccess(testCount, failCount, requestSize, requestData, requestSize, testName);
}

/*
	Checks one limit boundary, given a message built at the limit when step is zero and one byte over
	it when step is one.

	The message at the limit is required to be accepted and to be framed to its exact size, not
	merely to be accepted. A limit is only worth having if the message that just fits is still framed
	correctly, and a check that looks at the return value alone cannot tell a correctly framed
	maximum-length request from one that is framed short.
*/
static void FlHttpUtExpectLimitBoundary(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t step, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ const char* atLimitTestName, _In_ const char* overLimitTestName)
{
	if (step == 0)
	{
		FlHttpUtExpectSuccess(testCount, failCount, requestDataSize, requestData, requestDataSize, atLimitTestName);
	}
	else
	{
		FlHttpUtExpectResult(testCount, failCount, requestDataSize, requestData, FL_HTTP_UT_RESULT_INVALID_DATA, overLimitTestName);
	}
}

// Appends a field line of the requested content size to a message being built. The content size
// must be at least the size of the shortest possible field line, which is "X:".
static size_t FlHttpUtAppendFieldLine(_Inout_updates_bytes_(FL_HTTP_UT_BUILD_BUFFER_SIZE) char* buffer, _In_ size_t offset, _In_ size_t contentSize)
{
	static const char fieldLinePrefix[] = "X:";
	size_t prefixSize = sizeof(fieldLinePrefix) - 1;
	memcpy(buffer + offset, fieldLinePrefix, prefixSize);
	memset(buffer + offset + prefixSize, 'a', contentSize - prefixSize);
	buffer[offset + contentSize] = '\r';
	buffer[offset + contentSize + 1] = '\n';
	return offset + contentSize + 2;
}

// Appends field lines to a message being built until it is exactly the requested size. The lines
// are kept well below the maximum field line size so that the last line of the fill always has room
// for its terminator.
static size_t FlHttpUtFillWithFieldLines(_Inout_updates_bytes_(FL_HTTP_UT_BUILD_BUFFER_SIZE) char* buffer, _In_ size_t offset, _In_ size_t targetOffset)
{
	while (offset != targetOffset)
	{
		size_t contentSize = targetOffset - offset - 2;
		if (contentSize > FL_HTTP_MAX_FIELD_LINE_SIZE)
		{
			contentSize = FL_HTTP_MAX_FIELD_LINE_SIZE / 2;
		}
		offset = FlHttpUtAppendFieldLine(buffer, offset, contentSize);
	}
	return offset;
}

// ---------------------------------------------------------------------------
// Test cases
// ---------------------------------------------------------------------------

// A well formed request without a message body is accepted and its size is the size of its header
// section.
static void FlHttpUtMinimalRequest(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\n\r\n", "FlHttpUtMinimalRequest_NoFields");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org\r\n\r\n", "FlHttpUtMinimalRequest_Host");
	FlHttpUtExpectCompleteText(testCount, failCount, "OPTIONS * HTTP/1.1\r\nHost: example.org\r\n\r\n", "FlHttpUtMinimalRequest_AsteriskForm");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nHost: example.org:443\r\n\r\n", "FlHttpUtMinimalRequest_AuthorityForm");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET http://example.org/a?b=c#d HTTP/1.1\r\nHost: example.org\r\n\r\n", "FlHttpUtMinimalRequest_AbsoluteForm");
	// A method is any token, so a method made of every kind of token character is a method.
	// Edited 2026-11-12: this check expected rejection before. Any method made of token characters is
	// accepted now, because RFC 9110 defines a method as a token.
	FlHttpUtExpectCompleteText(testCount, failCount, "M-SEARCH!#$%&'*+-.^_`|~ / HTTP/1.1\r\n\r\n", "FlHttpUtMinimalRequest_AllTokenCharacters");
}

// Every version of HTTP/1 is accepted, because a recipient processes a higher minor version of HTTP/1
// as HTTP/1.1, and nothing else is, because the major version decides how the message is framed.
static void FlHttpUtProtocolVersion(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\n\r\n", "FlHttpUtProtocolVersion_11");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.0\r\n\r\n", "FlHttpUtProtocolVersion_10");
	// Edited 2026-11-12: these two checks expected acceptance before. HTTP/2.0 never uses an HTTP/1.1
	// request line and an HTTP/0.9 request has no version at all, so both are rejected.
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/2.0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_20");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/0.9\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_09");

	// Edited 2026-11-12: this check expected acceptance for a while, when a higher minor version of
	// HTTP/1 was treated as HTTP/1.1. Only HTTP/1.0 and HTTP/1.1 are accepted now, so every other
	// version is rejected, including the ones added below.
	// Edited 2026-11-13: the HTTP/1.9 and HTTP/1.2 checks expected rejection before. A higher minor
	// version of HTTP/1 is framed as HTTP/1.1, as RFC 9110 requires, so the length of the request is
	// clear and it is accepted. Every version of another major version is still rejected.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.9\r\n\r\n", "FlHttpUtProtocolVersion_19");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.2\r\n\r\n", "FlHttpUtProtocolVersion_12");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/0.0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_00");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/2.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_21");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/3.0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_30");
	// Edited 2026-11-13: this check expected rejection before. An unterminated HTTP/1.2 request line can
	// still become a request whose length is clear, so it is incomplete.
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.2", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtProtocolVersion_12Unterminated");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / http/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_LowerCase");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/11\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_NoDot");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1x\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_TrailingCharacter");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1 \r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_TrailingSpace");
	FlHttpUtExpectTextResult(testCount, failCount, "GET /\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_Missing");
	FlHttpUtExpectTextResult(testCount, failCount, "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersion_Http2Preface");
}

// A request line that is malformed in a way that leaves the length of the request impossible to
// determine or ambiguous is rejected instead of being reported as incomplete. The bytes of the method
// and of the request target take no part in framing, so they are accepted whatever they are.
static void FlHttpUtRequestLineErrors(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpUtExpectTextResult(testCount, failCount, " / HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineErrors_EmptyMethod");
	// Edited 2026-11-13: this check expected rejection before, when a method had to be a token. The
	// characters of the method do not change the length of the request, so it is accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "GE(T / HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineErrors_MethodSeparatorCharacter");
	// A single space separates the method from the request target.
	// Edited 2026-11-12: this check expected acceptance before. The request line has exactly one space
	// between its parts, as RFC 9112 defines it.
	FlHttpUtExpectTextResult(testCount, failCount, "GET  / HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineErrors_DoubleSpace");
	FlHttpUtExpectTextResult(testCount, failCount, "GET /  HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineErrors_DoubleSpaceBeforeVersion");
	FlHttpUtExpectTextResult(testCount, failCount, "GET\t/\tHTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineErrors_TabSeparator");
	FlHttpUtExpectTextResult(testCount, failCount, "GET  HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineErrors_MissingTarget");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / \r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineErrors_EmptyVersion");
	FlHttpUtExpectTextResult(testCount, failCount, "GET /a b HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineErrors_SpaceInTarget");
	// Edited 2026-11-13: these two checks expected rejection before, when a request target had to be
	// made of visible ASCII characters. The bytes of the target do not change the length of the
	// request, so they are accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET /\x7F HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineErrors_DeleteInTarget");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET /\xC3\xA9 HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineErrors_HighByteInTarget");
	// Empty lines before the request line are skipped and belong to the request.
	FlHttpUtExpectCompleteText(testCount, failCount, "\r\nGET / HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineErrors_LeadingEmptyLine");
	FlHttpUtExpectCompleteText(testCount, failCount, "\n\nGET / HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineErrors_LeadingEmptyLineFeed");
	FlHttpUtExpectTextResult(testCount, failCount, "GET\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineErrors_MethodOnly");

	// A null byte in the request target, which no string based parser would ever see, is a byte of the
	// target like any other.
	// Edited 2026-11-13: this check expected rejection before. A null byte is not whitespace, so it does
	// not change where the request line splits, and the request is accepted.
	static const char nullInTarget[] = "GET /\0a HTTP/1.1\r\n\r\n";
	FlHttpUtExpectSuccess(testCount, failCount, sizeof(nullInTarget) - 1, nullInTarget, sizeof(nullInTarget) - 1, "FlHttpUtRequestLineErrors_NullInTarget");
}

// Well formed field lines of every accepted shape are parsed and do not change the request size.
static void FlHttpUtFieldLines(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA:\r\n\r\n", "FlHttpUtFieldLines_EmptyValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA:   \r\n\r\n", "FlHttpUtFieldLines_WhitespaceOnlyValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: \tb \t\r\n\r\n", "FlHttpUtFieldLines_TrimmedValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b c\td\r\n\r\n", "FlHttpUtFieldLines_InternalWhitespace");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nX-Note: caf\xC3\xA9\r\n\r\n", "FlHttpUtFieldLines_ObsoleteText");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\n!#$%&'*+-.^_`|~0aZ: v\r\n\r\n", "FlHttpUtFieldLines_AllTokenCharacters");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: 1\r\nB: 2\r\nC: 3\r\n\r\n", "FlHttpUtFieldLines_SeveralFields");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: :;,\"'=/\\\r\n\r\n", "FlHttpUtFieldLines_SeparatorsInValue");
}

// A malformed field line is rejected, including the constructs that different parsers of a request
// chain are known to disagree about.
static void FlHttpUtFieldLineErrors(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Obsolete line folding continues the value of the field line before it.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n cont\r\n\r\n", "FlHttpUtFieldLineErrors_ObsoleteFoldSpace");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n\tcont\r\n\r\n", "FlHttpUtFieldLineErrors_ObsoleteFoldTab");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nA : b\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldLineErrors_SpaceBeforeColon");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nA\t: b\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldLineErrors_TabBeforeColon");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\n: b\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldLineErrors_EmptyName");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nAb\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldLineErrors_MissingColon");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nA(b): c\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldLineErrors_SeparatorInName");
	// The value of a field that does not frame the message is not examined, so the delete character, a
	// control character and a null byte are bytes of the value like any other. A bare carriage return
	// is still rejected, because some recipients end a line at it.
	// Edited 2026-11-13: the DeleteInValue, ControlCharacterInValue and NullInValue checks expected
	// rejection before. Those bytes do not change the length of the request, so it is accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\x7F""c\r\n\r\n", "FlHttpUtFieldLineErrors_DeleteInValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\x01""c\r\n\r\n", "FlHttpUtFieldLineErrors_ControlCharacterInValue");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nA: b\rc\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldLineErrors_BareCarriageReturnInValue");

	static const char nullInValue[] = "GET / HTTP/1.1\r\nA: b\0c\r\n\r\n";
	FlHttpUtExpectSuccess(testCount, failCount, sizeof(nullInValue) - 1, nullInValue, sizeof(nullInValue) - 1, "FlHttpUtFieldLineErrors_NullInValue");

	static const char nullInName[] = "GET / HTTP/1.1\r\nA\0B: c\r\n\r\n";
	FlHttpUtExpectResult(testCount, failCount, sizeof(nullInName) - 1, nullInName, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldLineErrors_NullInName");
}

// A line feed ends a line with or without a preceding carriage return, but a carriage return that is
// not part of a terminator is never accepted.
static void FlHttpUtLineTerminators(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\nHost: a\n\n", "FlHttpUtLineTerminators_LineFeedOnly");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: a\n\r\n", "FlHttpUtLineTerminators_Mixed");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\nContent-Length: 2\n\nab", "FlHttpUtLineTerminators_LineFeedOnlyWithBody");

	// A carriage return as the last received byte may still become part of a terminator, so it can
	// not be rejected yet.
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtLineTerminators_TrailingCarriageReturn");
	FlHttpUtExpectTextResult(testCount, failCount, "\r", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtLineTerminators_CarriageReturnOnly");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\n\r", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtLineTerminators_TrailingCarriageReturnAfterFields");

	// A carriage return that is followed by something else is not a terminator and never valid.
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\rHost: a\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtLineTerminators_BareCarriageReturnInRequestLine");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\n\rHost: a\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtLineTerminators_BareCarriageReturnBeforeFields");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtLineTerminators_DoubleCarriageReturn");
}

// A request with a Content-Length field is exactly the header section plus the stated number of
// bytes.
static void FlHttpUtContentLength(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 0\r\n\r\n", "FlHttpUtContentLength_Zero");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtContentLength_Body");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\ncontent-length: 5\r\n\r\nHELLO", "FlHttpUtContentLength_LowerCaseName");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nCONTENT-LENGTH: 5\r\n\r\nHELLO", "FlHttpUtContentLength_UpperCaseName");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length:\t 0005 \r\n\r\nHELLO", "FlHttpUtContentLength_LeadingZerosAndWhitespace");

	// The message body is opaque, so any byte value may appear in it.
	static const char binaryBody[] = "POST / HTTP/1.1\r\nContent-Length: 4\r\n\r\n\x00\r\n\xFF";
	FlHttpUtExpectSuccess(testCount, failCount, sizeof(binaryBody) - 1, binaryBody, sizeof(binaryBody) - 1, "FlHttpUtContentLength_BinaryBody");

	// A body that has not been fully received yet is incomplete, not invalid.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5\r\n\r\nHEL", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtContentLength_PartialBody");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5\r\n\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtContentLength_NoBodyReceived");
}

// A Content-Length field that does not state exactly one unambiguous length is rejected.
static void FlHttpUtContentLengthErrors(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: abc\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_NotANumber");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length:\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_Empty");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: -1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_Negative");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: +1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_Signed");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5 5\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_InternalSpace");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5,5\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_ValueList");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 0x10\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_Hexadecimal");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5b\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_TrailingLetter");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 999999999999999999999999999999\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_Overflow");

	// Edited 2026-11-12: added checks. A length is a whole number of bytes, so a fractional value is
	// rejected, and the largest 64 bit value and the first value past it are both rejected rather
	// than wrapped around into a small length.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5.5\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_Fraction");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 18446744073709551615\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_Largest64BitValue");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 18446744073709551616\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_Past64BitValues");

	// Two Content-Length fields are rejected even when they agree, because accepting them is what
	// lets two parsers of a request chain frame the same connection differently.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5\r\nContent-Length: 5\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_DuplicateEqual");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5\r\nContent-Length: 6\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_DuplicateDifferent");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5\r\ncontent-length: 5\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_DuplicateDifferentCase");

	// Stating the body length twice in two different ways is the classic request smuggling message.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_WithTransferEncoding");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nContent-Length: 5\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthErrors_AfterTransferEncoding");
}

// A chunked message body ends at the empty line that ends its trailer section.
static void FlHttpUtChunkedBody(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", "FlHttpUtChunkedBody_EmptyBody");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkedBody_SingleChunk");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n3\r\nabc\r\n1\r\nz\r\n0\r\n\r\n", "FlHttpUtChunkedBody_SeveralChunks");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nA\r\n0123456789\r\n0\r\n\r\n", "FlHttpUtChunkedBody_UpperCaseHexadecimal");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\na\r\n0123456789\r\n0\r\n\r\n", "FlHttpUtChunkedBody_LowerCaseHexadecimal");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0000000000000005\r\nHELLO\r\n00\r\n\r\n", "FlHttpUtChunkedBody_LeadingZeros");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;name=value\r\nHELLO\r\n0;last\r\n\r\n", "FlHttpUtChunkedBody_ChunkExtensions");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nX-Check: 1\r\nX-Other: 2\r\n\r\n", "FlHttpUtChunkedBody_TrailerFields");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: Chunked\r\n\r\n0\r\n\r\n", "FlHttpUtChunkedBody_CodingNameCase");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\ntransfer-encoding:\tchunked \r\n\r\n0\r\n\r\n", "FlHttpUtChunkedBody_FieldNameCaseAndWhitespace");

	// Chunk data is opaque, so a chunk may contain bytes that look like framing.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n8\r\n0\r\n\r\nXYZ\r\n0\r\n\r\n", "FlHttpUtChunkedBody_FramingBytesInChunkData");
}

// A chunked message body that does not frame unambiguously is rejected, and one that has not been
// fully received is reported as incomplete.
static void FlHttpUtChunkedBodyErrors(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nZ\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_NotHexadecimal");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_EmptySizeLine");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n 5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_LeadingSpaceInSize");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5x\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_ExtensionWithoutSemicolon");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n00000000000000005\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_TooManySizeDigits");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLOX\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_DataLongerThanSize");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_MissingTerminatorAfterData");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n A: b\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_ObsoleteFoldInTrailer");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nA b\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_MalformedTrailerField");

	// A coding list is framed as chunked when chunked is its last coding, and any other list is
	// rejected.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip, chunked\r\n\r\n0\r\n\r\n", "FlHttpUtChunkedBodyErrors_CodingList");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked, chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_RepeatedCoding");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: identity\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_UnsupportedCoding");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_DuplicateField");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunkedx\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyErrors_CodingNamePrefix");

	// Every truncation of a chunked body is incomplete rather than invalid.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkedBodyErrors_NoChunkReceived");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHEL", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkedBodyErrors_PartialChunkData");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkedBodyErrors_MissingChunkTerminator");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkedBodyErrors_MissingLastChunk");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkedBodyErrors_MissingTrailerEnd");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX: 1\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkedBodyErrors_MissingTrailerEndAfterField");
}

// Every prefix of a complete request is reported as incomplete, so a caller that appends one byte
// at a time is told exactly once that the request is ready.
static void FlHttpUtEveryPrefixIsIncomplete(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char simpleRequest[] = "GET /index.html HTTP/1.1\r\nHost: example.org\r\nAccept: */*\r\n\r\n";
	FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(simpleRequest) - 1, simpleRequest, "FlHttpUtEveryPrefixIsIncomplete_Simple");

	static const char bodyRequest[] = "POST /upload HTTP/1.1\r\nHost: example.org\r\nContent-Length: 11\r\n\r\nHELLO WORLD";
	FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(bodyRequest) - 1, bodyRequest, "FlHttpUtEveryPrefixIsIncomplete_ContentLength");

	static const char chunkedRequest[] = "POST /upload HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;e=1\r\nHELLO\r\n3\r\nabc\r\n0\r\nX-Check: 1\r\n\r\n";
	FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(chunkedRequest) - 1, chunkedRequest, "FlHttpUtEveryPrefixIsIncomplete_Chunked");

	static const char lineFeedRequest[] = "GET / HTTP/1.0\nHost: example.org\n\n";
	FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(lineFeedRequest) - 1, lineFeedRequest, "FlHttpUtEveryPrefixIsIncomplete_LineFeedOnly");
}

// Data that follows a complete request belongs to the next request of the connection and is neither
// examined nor counted.
static void FlHttpUtPipelinedRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char firstRequest[] = "GET /a HTTP/1.1\r\nHost: example.org\r\n\r\n";
	size_t firstRequestSize = sizeof(firstRequest) - 1;

	static const char twoRequests[] = "GET /a HTTP/1.1\r\nHost: example.org\r\n\r\nGET /b HTTP/1.1\r\nHost: example.org\r\n\r\n";
	FlHttpUtExpectSuccess(testCount, failCount, sizeof(twoRequests) - 1, twoRequests, firstRequestSize, "FlHttpUtPipelinedRequests_TwoRequests");

	// The bytes after the first request are not parsed, so even data that could never be a request
	// does not affect the result.
	static const char requestAndGarbage[] = "GET /a HTTP/1.1\r\nHost: example.org\r\n\r\n\x01\x02\x03 not a request at all";
	FlHttpUtExpectSuccess(testCount, failCount, sizeof(requestAndGarbage) - 1, requestAndGarbage, firstRequestSize, "FlHttpUtPipelinedRequests_TrailingGarbage");

	static const char bodyRequestAndMore[] = "POST /a HTTP/1.1\r\nContent-Length: 3\r\n\r\nabcGET /b HTTP/1.1\r\n\r\n";
	FlHttpUtExpectSuccess(testCount, failCount, sizeof(bodyRequestAndMore) - 1, bodyRequestAndMore, strlen("POST /a HTTP/1.1\r\nContent-Length: 3\r\n\r\nabc"), "FlHttpUtPipelinedRequests_AfterBody");

	static const char chunkedAndMore[] = "POST /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\nz\r\n0\r\n\r\nGET /b HTTP/1.1\r\n\r\n";
	FlHttpUtExpectSuccess(testCount, failCount, sizeof(chunkedAndMore) - 1, chunkedAndMore, strlen("POST /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\nz\r\n0\r\n\r\n"), "FlHttpUtPipelinedRequests_AfterChunkedBody");
}

// An empty buffer is the beginning of a request that has not arrived yet, so it is incomplete, and it
// is never dereferenced. A buffer of nothing but empty lines may still be followed by a request, so it
// is incomplete as well.
//
// Edited 2026-11-23: an empty buffer was invalid before, because it held no request at all.
static void FlHttpUtEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char anyData[1] = { 'G' };

	// Edited 2026-11-23: the ZeroSize and NullBuffer checks expected rejection before. An empty buffer
	// is what a caller has right after the previous request of a connection, so it waits for the next
	// request instead of making the caller close the connection.
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result = FlHttpUtParseOnce(0, anyData, &parsedDataSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtEmptyInput_ZeroSize");
	FL_UT_CHECK(parsedDataSize == 0, "FlHttpUtEmptyInput_ZeroSizeOffsetIsZero");

	parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	result = FlHttpUtParseOnce(0, NULL, &parsedDataSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtEmptyInput_NullBuffer");
	FL_UT_CHECK(parsedDataSize == 0, "FlHttpUtEmptyInput_NullBufferOffsetIsZero");

	// Edited 2026-11-12: this check expected rejection before. RFC 9112 asks a server to ignore empty
	// lines before a request line, so they wait for the request that follows them.
	FlHttpUtExpectTextResult(testCount, failCount, "\r\n\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtEmptyInput_OnlyEmptyLines");
}

// Data that is not an HTTP request at all is rejected without reading outside the buffer, as soon as
// it can no longer become the beginning of an HTTP/1 request.
static void FlHttpUtNonHttpData(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t buffer[512];

	// The bytes of the method are not examined, so a run of bytes without whitespace could still be
	// the method of a request. It stays incomplete until its line ends or grows past the request line
	// limit.
	// Edited 2026-11-12: these two checks expected incomplete before. An unterminated request line is
	// now validated as far as it has been received.
	// Edited 2026-11-13: these two checks expected rejection before, when a method had to be made of
	// token characters. The bytes of the method do not change the length of the request, so a line of
	// them is incomplete again until it can no longer become a request line.
	memset(buffer, 0x00, sizeof(buffer));
	FlHttpUtExpectResult(testCount, failCount, sizeof(buffer), buffer, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtNonHttpData_AllNullBytes");
	memset(buffer, 0xFF, sizeof(buffer));
	FlHttpUtExpectResult(testCount, failCount, sizeof(buffer), buffer, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtNonHttpData_AllHighBytes");

	// As soon as the first line ends, it is either a request line or the connection is not HTTP.
	memset(buffer, 0x00, sizeof(buffer));
	buffer[sizeof(buffer) - 1] = 0x0A;
	FlHttpUtExpectResult(testCount, failCount, sizeof(buffer), buffer, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonHttpData_TerminatedNullBytes");
	memset(buffer, 0xFF, sizeof(buffer));
	buffer[sizeof(buffer) - 1] = 0x0A;
	FlHttpUtExpectResult(testCount, failCount, sizeof(buffer), buffer, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonHttpData_TerminatedHighBytes");

	// A byte sequence of a different protocol on the same port.
	static const uint8_t transportLayerSecurityHello[] = { 0x16, 0x03, 0x01, 0x02, 0x00, 0x01, 0x00, 0x01, 0xFC, 0x03, 0x03, 0x0A, 0x00 };
	FlHttpUtExpectResult(testCount, failCount, sizeof(transportLayerSecurityHello), transportLayerSecurityHello, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonHttpData_TlsClientHello");
}

// The parser refuses messages that exceed its limits instead of asking for more data forever.
static void FlHttpUtLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char requestLinePrefix[] = "GET /";
	static const char requestLineSuffix[] = " HTTP/1.1";
	size_t requestLineOverheadSize = (sizeof(requestLinePrefix) - 1) + (sizeof(requestLineSuffix) - 1);

	char* buffer = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlHttpUtLimits_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}

	// A request line of exactly the maximum size is accepted and one byte more is not.
	for (size_t step = 0; step != 2; ++step)
	{
		size_t requestLineSize = FL_HTTP_MAX_REQUEST_LINE_SIZE + step;
		size_t targetSize = requestLineSize - requestLineOverheadSize;
		memcpy(buffer, requestLinePrefix, sizeof(requestLinePrefix) - 1);
		memset(buffer + (sizeof(requestLinePrefix) - 1), 'a', targetSize);
		memcpy(buffer + (sizeof(requestLinePrefix) - 1) + targetSize, requestLineSuffix, sizeof(requestLineSuffix) - 1);
		memcpy(buffer + requestLineSize, "\r\n\r\n", 4);

		FlHttpUtExpectLimitBoundary(testCount, failCount, step, requestLineSize + 4, buffer, "FlHttpUtLimits_RequestLineSizeAtLimit", "FlHttpUtLimits_RequestLineSizeOverLimit");

		// The limit is applied to the data received so far, so an unterminated request line that is
		// already too long is rejected before its terminator arrives.
		FlHttpUtExpectResult(testCount, failCount, requestLineSize, buffer, (step == 0) ? FL_HTTP_UT_RESULT_MORE_DATA : FL_HTTP_UT_RESULT_INVALID_DATA, (step == 0) ? "FlHttpUtLimits_UnterminatedRequestLineAtLimit" : "FlHttpUtLimits_UnterminatedRequestLineOverLimit");
	}

	// A field line of exactly the maximum size is accepted and one byte more is not. The maximum size
	// is the longest field line that fits in a section on its own, which only a trailer section can
	// hold, because a header section also holds the request line.
	for (size_t step = 0; step != 2; ++step)
	{
		static const char chunkedHeader[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n";
		size_t fieldLineSize = FL_HTTP_MAX_FIELD_LINE_SIZE + step;
		size_t offset = sizeof(chunkedHeader) - 1;
		memcpy(buffer, chunkedHeader, offset);
		offset = FlHttpUtAppendFieldLine(buffer, offset, fieldLineSize);
		memcpy(buffer + offset, "\r\n", 2);

		FlHttpUtExpectLimitBoundary(testCount, failCount, step, offset + 2, buffer, "FlHttpUtLimits_FieldLineSizeAtLimit", "FlHttpUtLimits_FieldLineSizeOverLimit");
		FlHttpUtExpectResult(testCount, failCount, offset - 2, buffer, (step == 0) ? FL_HTTP_UT_RESULT_MORE_DATA : FL_HTTP_UT_RESULT_INVALID_DATA, (step == 0) ? "FlHttpUtLimits_UnterminatedFieldLineAtLimit" : "FlHttpUtLimits_UnterminatedFieldLineOverLimit");
	}

	// The maximum number of field lines is accepted and one field line more is not.
	for (size_t step = 0; step != 2; ++step)
	{
		size_t fieldLineCount = FL_HTTP_MAX_FIELD_LINE_COUNT + step;
		size_t offset = strlen("GET / HTTP/1.1\r\n");
		memcpy(buffer, "GET / HTTP/1.1\r\n", offset);
		for (size_t i = 0; i != fieldLineCount; ++i)
		{
			offset = FlHttpUtAppendFieldLine(buffer, offset, 4);
		}
		memcpy(buffer + offset, "\r\n", 2);

		FlHttpUtExpectLimitBoundary(testCount, failCount, step, offset + 2, buffer, "FlHttpUtLimits_FieldLineCountAtLimit", "FlHttpUtLimits_FieldLineCountOverLimit");
	}

	// A header section of exactly the maximum size is accepted and one byte more is not.
	for (size_t step = 0; step != 2; ++step)
	{
		size_t requestLineSize = strlen("GET / HTTP/1.1\r\n");
		memcpy(buffer, "GET / HTTP/1.1\r\n", requestLineSize);
		size_t offset = FlHttpUtFillWithFieldLines(buffer, requestLineSize, FL_HTTP_MAX_HEADER_SECTION_SIZE + step - 2);
		memcpy(buffer + offset, "\r\n", 2);

		FlHttpUtExpectLimitBoundary(testCount, failCount, step, offset + 2, buffer, "FlHttpUtLimits_HeaderSectionSizeAtLimit", "FlHttpUtLimits_HeaderSectionSizeOverLimit");
	}

	// A header section that has already grown past the limit is rejected while it is still
	// unterminated, so that a peer can not make the caller buffer more than the limit allows.
	{
		size_t requestLineSize = strlen("GET / HTTP/1.1\r\n");
		memcpy(buffer, "GET / HTTP/1.1\r\n", requestLineSize);
		size_t offset = FlHttpUtFillWithFieldLines(buffer, requestLineSize, FL_HTTP_MAX_HEADER_SECTION_SIZE - 6);

		// A field line that is short enough to be acceptable on its own, but that pushes the amount
		// of received data past what the whole section may ever be.
		static const char partialFieldLine[] = "X-Partial: value";
		memcpy(buffer + offset, partialFieldLine, sizeof(partialFieldLine) - 1);
		offset += sizeof(partialFieldLine) - 1;

		FL_UT_CHECK(offset > FL_HTTP_MAX_HEADER_SECTION_SIZE, "FlHttpUtLimits_IncompleteHeaderSectionSetup");
		FlHttpUtExpectResult(testCount, failCount, offset, buffer, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtLimits_IncompleteHeaderSectionSize");

		// The same message is still only incomplete while the received data is within the limit.
		FlHttpUtExpectResult(testCount, failCount, FL_HTTP_MAX_HEADER_SECTION_SIZE - 6, buffer, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtLimits_IncompleteHeaderSectionWithinLimit");
	}

	// The trailer section of a chunked body is limited exactly like the header section.
	for (size_t step = 0; step != 2; ++step)
	{
		static const char chunkedHeader[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n";
		size_t trailerLineCount = FL_HTTP_MAX_FIELD_LINE_COUNT + step;
		size_t offset = sizeof(chunkedHeader) - 1;
		memcpy(buffer, chunkedHeader, offset);
		for (size_t i = 0; i != trailerLineCount; ++i)
		{
			offset = FlHttpUtAppendFieldLine(buffer, offset, 4);
		}
		memcpy(buffer + offset, "\r\n", 2);

		FlHttpUtExpectLimitBoundary(testCount, failCount, step, offset + 2, buffer, "FlHttpUtLimits_TrailerFieldLineCountAtLimit", "FlHttpUtLimits_TrailerFieldLineCountOverLimit");
	}

	// A chunk size of more than the maximum number of digits is rejected even when its value would
	// fit, because a peer must not be able to state a length the caller can not act on.
	{
		static const char chunkSizeRequest[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n00000000000000001\r\nz\r\n0\r\n\r\n";
		FlHttpUtExpectResult(testCount, failCount, sizeof(chunkSizeRequest) - 1, chunkSizeRequest, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtLimits_ChunkSizeDigitCount");
	}

	// A chunk size that no buffer could ever hold is rejected instead of overflowing.
	{
		static const char hugeChunkRequest[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nFFFFFFFFFFFFFFFF\r\n";
		FlHttpUtExpectResult(testCount, failCount, sizeof(hugeChunkRequest) - 1, hugeChunkRequest, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtLimits_ChunkSizeOverflow");
	}

	free(buffer);
}

// A large but valid message body is framed correctly, so the parser limits the message framing and
// not the amount of data a request may carry.
static void FlHttpUtLargeBody(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char requestHeader[] = "POST /upload HTTP/1.1\r\nHost: example.org\r\nContent-Length: 100000\r\n\r\n";
	size_t headerSize = sizeof(requestHeader) - 1;
	size_t bodySize = 100000;

	char* buffer = (char*)malloc(headerSize + bodySize);
	FL_UT_CHECK(buffer != NULL, "FlHttpUtLargeBody_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}

	memcpy(buffer, requestHeader, headerSize);
	memset(buffer + headerSize, 'x', bodySize);

	FlHttpUtExpectSuccess(testCount, failCount, headerSize + bodySize, buffer, headerSize + bodySize, "FlHttpUtLargeBody_Complete");
	FlHttpUtExpectResult(testCount, failCount, headerSize + bodySize - 1, buffer, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtLargeBody_OneByteMissing");

	free(buffer);
}

// Returns the next value of a reproducible pseudo random sequence, so that a failing mutation sweep
// always fails the same way.
static uint32_t FlHttpUtNextRandomValue(_Inout_ uint32_t* randomState)
{
	*randomState = (*randomState * 1103515245U) + 12345U;
	return (*randomState >> 16) & 0x7FFF;
}

// Parses thousands of randomly mutated messages and checks that the parser always answers with one
// of its three documented results, always reports a size that fits the buffer it was given, and
// always agrees with itself when the request it accepted is parsed again on its own.
static void FlHttpUtMutationSweep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char seedRequests[3][128] =
	{
		"POST /upload HTTP/1.1\r\nHost: example.org\r\nContent-Length: 5\r\n\r\nHELLO",
		"POST /upload HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;e=1\r\nHELLO\r\n0\r\nX: 1\r\n\r\n",
		"GET /index.html HTTP/1.0\r\nHost: example.org\r\nAccept: */*\r\n\r\n"
	};

	uint32_t randomState = 0x12345678U;
	size_t incorrectResultCount = 0;
	size_t inconsistentSizeCount = 0;
	size_t incorrectStepCount = 0;
	size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;

	for (size_t iteration = 0; iteration != FL_HTTP_UT_MUTATION_ITERATION_COUNT; ++iteration)
	{
		const char* seedRequest = seedRequests[iteration % 3];
		size_t seedRequestSize = strlen(seedRequest);

		uint8_t buffer[FL_HTTP_UT_MUTATION_BUFFER_SIZE];
		memcpy(buffer, seedRequest, seedRequestSize);
		size_t bufferSize = seedRequestSize;

		size_t mutationCount = 1 + (FlHttpUtNextRandomValue(&randomState) % 3);
		for (size_t mutation = 0; mutation != mutationCount; ++mutation)
		{
			uint32_t mutationKind = FlHttpUtNextRandomValue(&randomState) % 3;
			if (mutationKind == 0 && bufferSize != 0)
			{
				buffer[FlHttpUtNextRandomValue(&randomState) % bufferSize] = (uint8_t)(FlHttpUtNextRandomValue(&randomState) & 0xFF);
			}
			else if (mutationKind == 1 && bufferSize != 0)
			{
				bufferSize = FlHttpUtNextRandomValue(&randomState) % bufferSize;
			}
			else if (bufferSize != FL_HTTP_UT_MUTATION_BUFFER_SIZE)
			{
				size_t position = (bufferSize == 0) ? 0 : (FlHttpUtNextRandomValue(&randomState) % bufferSize);
				memmove(buffer + position + 1, buffer + position, bufferSize - position);
				buffer[position] = (uint8_t)(FlHttpUtNextRandomValue(&randomState) & 0xFF);
				++bufferSize;
			}
		}

		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpUtParseOnce(bufferSize, buffer, &parsedDataSize);

		if (result == FL_HTTP_UT_RESULT_SUCCESS || result == FL_HTTP_UT_RESULT_MORE_DATA)
		{
			if (parsedDataSize > bufferSize)
			{
				++incorrectResultCount;
			}
		}
		else if (result == FL_HTTP_UT_RESULT_INVALID_DATA)
		{
			if (parsedDataSize != 0)
			{
				++incorrectResultCount;
			}
		}
		else
		{
			++incorrectResultCount;
		}

		// A request the parser accepted must still be exactly that request when the bytes after it
		// are taken away, otherwise a server and a proxy could frame the same data differently.
		if (result == FL_HTTP_UT_RESULT_SUCCESS)
		{
			size_t reparsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT reparseResult = FlHttpUtParseOnce(parsedDataSize, buffer, &reparsedDataSize);
			if (reparseResult != FL_HTTP_UT_RESULT_SUCCESS || reparsedDataSize != parsedDataSize)
			{
				++inconsistentSizeCount;
			}
		}

		// Feeding the same mutated message to the parser one byte at a time must reach exactly the
		// same verdict. A message that frames differently depending on how it was split between
		// packets is what lets a server and a proxy disagree about where a request ends.
		// Edited 2026-11-12: a buffer that began with an empty line used to be skipped here, because
		// a prefix of nothing but empty lines was invalid. Such a prefix is incomplete now, so every
		// buffer is checked.
		{
			size_t incrementalParsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT incrementalResult = FlHttpUtParseIncrementally(bufferSize, buffer, 1, &incrementalParsedDataSize, &incorrectStepCount);
			if (incrementalResult != result || incrementalParsedDataSize != parsedDataSize)
			{
				++inconsistentSizeCount;
			}
		}

		// Remember the first iteration that went wrong, so that a failure of this sweep can be
		// reproduced instead of only counted. The seed of the generator is fixed, so the iteration
		// index identifies the message exactly.
		if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION && (incorrectResultCount + inconsistentSizeCount + incorrectStepCount) != 0)
		{
			firstFailingIteration = iteration;
		}
	}

	if (firstFailingIteration != FL_HTTP_UT_NO_FAILING_ITERATION)
	{
		printf("FAIL [FlHttpUtMutationSweep]: first failing iteration %zu of %u, seed request %zu\n", firstFailingIteration, (unsigned int)FL_HTTP_UT_MUTATION_ITERATION_COUNT, firstFailingIteration % 3);
	}

	FL_UT_CHECK(incorrectResultCount == 0, "FlHttpUtMutationSweep_DocumentedResults");
	FL_UT_CHECK(inconsistentSizeCount == 0, "FlHttpUtMutationSweep_ConsistentSize");
	FL_UT_CHECK(incorrectStepCount == 0, "FlHttpUtMutationSweep_ContinuationSteps");
}

// Parsing the same data twice always produces the same answer, and the parser never writes to its
// input.
static void FlHttpUtDeterminism(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char request[] = "POST /a HTTP/1.1\r\nHost: example.org\r\nContent-Length: 4\r\n\r\nabcd";
	size_t requestSize = sizeof(request) - 1;

	uint8_t buffer[128];
	memcpy(buffer, request, requestSize);

	size_t firstParsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT firstResult = FlHttpUtParseOnce(requestSize, buffer, &firstParsedDataSize);

	size_t secondParsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT secondResult = FlHttpUtParseOnce(requestSize, buffer, &secondParsedDataSize);

	FL_UT_CHECK(firstResult == secondResult, "FlHttpUtDeterminism_SameResult");
	FL_UT_CHECK(firstParsedDataSize == secondParsedDataSize, "FlHttpUtDeterminism_SameSize");
	FL_UT_CHECK(memcmp(buffer, request, requestSize) == 0, "FlHttpUtDeterminism_InputUnchanged");
}

// Feeding a message to the parser in pieces gives the same answer as parsing it in one call. This
// is the property a server depends on, because it never controls how a request is split between
// the packets it receives.
static void FlHttpUtContinuationMatchesSingleShot(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char messages[8][160] =
	{
		"GET /index.html HTTP/1.1\r\nHost: example.org\r\nAccept: */*\r\n\r\n",
		"POST /upload HTTP/1.1\r\nHost: example.org\r\nContent-Length: 11\r\n\r\nHELLO WORLD",
		"POST /upload HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;e=1\r\nHELLO\r\n3\r\nabc\r\n0\r\nX-Check: 1\r\n\r\n",
		"GET /a HTTP/1.0\nHost: example.org\n\n",
		"GET /a HTTP/1.1\r\nHost: example.org\r\n\r\nGET /b HTTP/1.1\r\n\r\n",
		"POST /a HTTP/1.1\r\nContent-Length: 5\r\nContent-Length: 5\r\n\r\nHELLO",
		"GET / HTTP/1.1\r\nA: b\r\n cont\r\n\r\n",
		"POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO"
	};
	static const size_t incrementSizes[5] = { 1, 2, 3, 7, 64 };

	size_t mismatchCount = 0;
	size_t incorrectStepCount = 0;
	size_t firstFailingMessage = FL_HTTP_UT_NO_FAILING_ITERATION;
	size_t firstFailingIncrement = 0;

	for (size_t messageIndex = 0; messageIndex != 8; ++messageIndex)
	{
		const char* message = messages[messageIndex];
		size_t messageSize = strlen(message);

		size_t singleShotParsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT singleShotResult = FlHttpUtParseOnce(messageSize, message, &singleShotParsedDataSize);

		for (size_t incrementIndex = 0; incrementIndex != 5; ++incrementIndex)
		{
			size_t incrementalParsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT incrementalResult = FlHttpUtParseIncrementally(messageSize, message, incrementSizes[incrementIndex], &incrementalParsedDataSize, &incorrectStepCount);
			if (incrementalResult != singleShotResult || incrementalParsedDataSize != singleShotParsedDataSize)
			{
				if (firstFailingMessage == FL_HTTP_UT_NO_FAILING_ITERATION)
				{
					firstFailingMessage = messageIndex;
					firstFailingIncrement = incrementSizes[incrementIndex];
				}
				++mismatchCount;
			}
		}
	}

	// Name the message and the increment that first disagreed, so the failure can be reproduced.
	if (firstFailingMessage != FL_HTTP_UT_NO_FAILING_ITERATION)
	{
		printf("FAIL [FlHttpUtContinuationMatchesSingleShot]: message %zu first disagreed at increment %zu\n", firstFailingMessage, firstFailingIncrement);
	}

	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtContinuationMatchesSingleShot_SameAnswer");
	FL_UT_CHECK(incorrectStepCount == 0, "FlHttpUtContinuationMatchesSingleShot_SizeWithinData");
}

// A continuation context that has been filled with zero bytes always starts a new request, so the
// same context can be reused for one request after another.
static void FlHttpUtContinuationContextReuse(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char firstMessage[] = "GET /a HTTP/1.1\r\nHost: example.org\r\n\r\n";
	static const char secondMessage[] = "POST /b HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\nz\r\n0\r\n\r\n";

	FlHttpParsingContinuationContext parsingContinuationContext;
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;

	// A completed request, then an incomplete one, then a completed one again, all through the same
	// context.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	HRESULT result = FlHttpParseRequestLength(sizeof(firstMessage) - 1, firstMessage, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == sizeof(firstMessage) - 1, "FlHttpUtContinuationContextReuse_First");

	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestLength(10, secondMessage, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtContinuationContextReuse_Incomplete");

	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestLength(sizeof(secondMessage) - 1, secondMessage, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == sizeof(secondMessage) - 1, "FlHttpUtContinuationContextReuse_Second");

	// Continuing an unfinished request and then finishing it in the very next call.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestLength(20, secondMessage, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtContinuationContextReuse_Partial");
	result = FlHttpParseRequestLength(sizeof(secondMessage) - 1, secondMessage, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == sizeof(secondMessage) - 1, "FlHttpUtContinuationContextReuse_Finished");
}

// A continuation context that does not describe a parsing operation the parser produced is
// rejected instead of being trusted. The context is memory of the caller, so a stale, uninitialized
// or corrupted one must never be able to move the parser outside the buffer it was given.
static void FlHttpUtContinuationContextRejected(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char message[] = "GET /index.html HTTP/1.1\r\nHost: example.org\r\n\r\n";
	size_t messageSize = sizeof(message) - 1;

	FlHttpParsingContinuationContext parsingContinuationContext;
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result;

	// A context claiming to have parsed more than the buffer holds.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	parsingContinuationContext.parsedSize = messageSize + 1;
	parsingContinuationContext.pendingEndOffset = messageSize + 1;
	result = FlHttpParseRequestLength(messageSize, message, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContinuationContextRejected_ParsedPastBuffer");
	FL_UT_CHECK(parsedDataSize == 0, "FlHttpUtContinuationContextRejected_ParsedPastBufferSizeIsZero");

	// A buffer that shrank below the position already parsed is the same inconsistency seen from
	// the other side. The first call is given enough data to finish the request line, so the parser
	// really has advanced past the byte the second call offers.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestLength(30, message, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtContinuationContextRejected_ShrunkBufferFirstCallIncomplete");
	FL_UT_CHECK(parsedDataSize == strlen("GET /index.html HTTP/1.1\r\n"), "FlHttpUtContinuationContextRejected_ShrunkBufferFirstCallOffset");
	result = FlHttpParseRequestLength(1, message, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContinuationContextRejected_ShrunkBufferSecondCallRejected");

	// A context whose section starts after the position it has parsed to.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	parsingContinuationContext.sectionOffset = 8;
	result = FlHttpParseRequestLength(messageSize, message, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContinuationContextRejected_SectionAfterParsed");

	// A context that really is waiting for the bytes of a message body, corrupted so that the body
	// it waits for ends before the position it has parsed to. The context is produced by a real
	// call so that the test does not need to know how the parser numbers its states.
	{
		static const char bodyMessage[] = "POST /a HTTP/1.1\r\nContent-Length: 10\r\n\r\n0123456789";
		size_t bodyMessageSize = sizeof(bodyMessage) - 1;

		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		result = FlHttpParseRequestLength(bodyMessageSize - 4, bodyMessage, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtContinuationContextRejected_PendingBeforeParsedSetup");

		parsingContinuationContext.pendingEndOffset = 0;
		result = FlHttpParseRequestLength(bodyMessageSize, bodyMessage, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContinuationContextRejected_PendingBeforeParsedRejected");
	}

	// A context holding more field lines than a section may ever have.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	parsingContinuationContext.fieldLineCount = FL_HTTP_MAX_FIELD_LINE_COUNT + 1;
	result = FlHttpParseRequestLength(messageSize, message, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContinuationContextRejected_FieldLineCount");

	// A context holding a state the parser has no position for.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	parsingContinuationContext.parsingState = 0xFFFFFFFFU;
	result = FlHttpParseRequestLength(messageSize, message, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContinuationContextRejected_UnknownState");

	// Contexts filled with arbitrary bytes must always be answered with one of the documented
	// results and must never make the parser report a size the buffer does not hold.
	{
		uint32_t randomState = 0x9E3779B9U;
		size_t incorrectResultCount = 0;
		size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;
		for (size_t iteration = 0; iteration != 20000; ++iteration)
		{
			uint8_t contextBytes[sizeof(FlHttpParsingContinuationContext)];
			for (size_t i = 0; i != sizeof(contextBytes); ++i)
			{
				contextBytes[i] = (uint8_t)(FlHttpUtNextRandomValue(&randomState) & 0xFF);
			}
			memcpy(&parsingContinuationContext, contextBytes, sizeof(parsingContinuationContext));

			parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			result = FlHttpParseRequestLength(messageSize, message, &parsedDataSize, &parsingContinuationContext);
			if (result == FL_HTTP_UT_RESULT_INVALID_DATA)
			{
				if (parsedDataSize != 0)
				{
					++incorrectResultCount;
				}
			}
			else if (result == FL_HTTP_UT_RESULT_SUCCESS || result == FL_HTTP_UT_RESULT_MORE_DATA)
			{
				if (parsedDataSize > messageSize)
				{
					++incorrectResultCount;
				}
			}
			else
			{
				++incorrectResultCount;
			}

			// The generator is seeded with a fixed value, so the iteration index reproduces the
			// exact context bytes that went wrong.
			if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION && incorrectResultCount != 0)
			{
				firstFailingIteration = iteration;
			}
		}

		if (firstFailingIteration != FL_HTTP_UT_NO_FAILING_ITERATION)
		{
			printf("FAIL [FlHttpUtContinuationContextRejected_ArbitraryBytes]: first failing iteration %zu\n", firstFailingIteration);
		}
		FL_UT_CHECK(incorrectResultCount == 0, "FlHttpUtContinuationContextRejected_ArbitraryBytes");
	}
}

/*
	The published request smuggling constructs, which are the messages that exist for the sole
	purpose of being framed differently by two parsers of the same request chain.

	The property under test is never only the return value. For a message that is accepted it is the
	reported size, because a desync is what happens when two parsers agree that a message is valid
	and disagree about where it ends.
*/
static void FlHttpUtKnownSmugglingConstructs(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// CL.TE and TE.CL: the message states its body length twice, so the two parsers of a request
	// chain can each believe a different one. Neither order is accepted.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nHost: a\r\nContent-Length: 13\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\nSMUGGLED", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_ContentLengthThenTransferEncoding");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\nContent-Length: 4\r\n\r\n5c\r\nGPOST / HTTP/1.1\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingThenContentLength");

	// TE.TE: the Transfer-Encoding field is obfuscated so that one parser recognizes it and another
	// does not. Every obfuscation is rejected rather than guessed at. Two Transfer-Encoding fields
	// combine into one list, so a coding in a second field leaves the chunked coding of the first
	// field before the last coding.
	// Edited 2026-11-12: this check expected a chunked body before. RFC 9112 requires the chunked
	// coding to be the last coding of the combined list.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nTransfer-Encoding: identity\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingDuplicateDiffering");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encodingg: chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingNameSuffix");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: \"chunked\"\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingQuotedValue");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding:\vchunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingVerticalTab");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding:\fchunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingFormFeed");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding\n: chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingNameSplitByLineFeed");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding : chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingSpaceBeforeColon");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n Transfer-Encoding: identity\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingFoldedSecondValue");

	// A field name that only resembles a framing field carries no framing. A parser that treats an
	// underscore as a hyphen would find a body where this one finds none, so the size reported for
	// the message is what this test is about.
	{
		static const char transferEncodingHeader[] = "POST / HTTP/1.1\r\nTransfer_Encoding: chunked\r\n\r\n";
		static const char transferEncodingMessage[] = "POST / HTTP/1.1\r\nTransfer_Encoding: chunked\r\n\r\n0\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(transferEncodingMessage) - 1, transferEncodingMessage, sizeof(transferEncodingHeader) - 1, "FlHttpUtKnownSmugglingConstructs_UnderscoreTransferEncoding");

		static const char contentLengthHeader[] = "POST / HTTP/1.1\r\nContent_Length: 5\r\n\r\n";
		static const char contentLengthMessage[] = "POST / HTTP/1.1\r\nContent_Length: 5\r\n\r\nHELLO";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(contentLengthMessage) - 1, contentLengthMessage, sizeof(contentLengthHeader) - 1, "FlHttpUtKnownSmugglingConstructs_UnderscoreContentLength");
	}

	// A line feed inside a field value ends the line, so a Transfer-Encoding field hidden behind one
	// is a real field and frames the message. Treating it as part of the value instead is what would
	// leave a chunked body unparsed at the end of the buffer.
	{
		static const char message[] = "POST / HTTP/1.1\r\nX: y\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(message) - 1, "FlHttpUtKnownSmugglingConstructs_TransferEncodingBehindLineFeed");
	}

	// A Content-Length that no buffer could ever hold is rejected rather than wrapped around into a
	// small one.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 18446744073709551615\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_ContentLengthSizeMaximum");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 18446744073709551616\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_ContentLengthPastSizeMaximum");

	// A body of zero bytes ends the request at the header section, so a request hidden behind it is
	// the next request of the connection and not part of this one.
	{
		static const char header[] = "POST / HTTP/1.1\r\nContent-Length: 0\r\n\r\n";
		static const char message[] = "POST / HTTP/1.1\r\nContent-Length: 0\r\n\r\nGET /smuggled HTTP/1.1\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(header) - 1, "FlHttpUtKnownSmugglingConstructs_ZeroLengthBodyHidesNothing");
	}

	// The bytes of a message body are body bytes even when they spell out a request, and the request
	// ends exactly where Content-Length says it does.
	{
		static const char message[] = "POST / HTTP/1.1\r\nContent-Length: 24\r\n\r\nGET /smuggled HTTP/1.1\r\n\r\nGET /next HTTP/1.1\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, strlen("POST / HTTP/1.1\r\nContent-Length: 24\r\n\r\n") + 24, "FlHttpUtKnownSmugglingConstructs_RequestInsideBody");
	}

	// The trailer section of a chunked body carries no framing, and a recipient that merges trailer
	// fields into the header section would frame the request again with a Content-Length or a
	// Transfer-Encoding field from there, so such a request is rejected.
	// Edited 2026-11-12: these two checks expected the request to be accepted with the trailer field
	// ignored before. RFC 9110 forbids sending framing fields in a trailer, so they are rejected now.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nContent-Length: 100\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_ContentLengthInTrailer");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nTransfer-Encoding: chunked\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_TransferEncodingInTrailer");

	// The first last chunk ends the body. Anything that follows the trailer section belongs to the
	// next request, however much it looks like a continuation of this one.
	{
		static const char firstMessage[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\na\r\n0\r\n\r\n";
		static const char message[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\na\r\n0\r\n\r\n1\r\nb\r\n0\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(firstMessage) - 1, "FlHttpUtKnownSmugglingConstructs_SecondLastChunkIsNextRequest");
	}

	// A chunk size that is not exactly a hexadecimal number is rejected, so no parser pair can read
	// two different chunk lengths out of the same line.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n-1\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_ChunkSizeNegative");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n+1\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_ChunkSizeSigned");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0x5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_ChunkSizeHexadecimalPrefix");
	// A space after the chunk size begins the chunk extensions, so a size line that ends in one is
	// still the same size.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5 \r\nHELLO\r\n0\r\n\r\n", "FlHttpUtKnownSmugglingConstructs_ChunkSizeTrailingSpace");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n;a=b\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_ChunkExtensionWithoutSize");

	// Terminator injection: the request target carries a line terminator, either percent encoded or
	// as the raw bytes. This parser never decodes the target, so a percent encoded terminator stays
	// one target character run and splits nothing, and a raw one is not a target character at all.
	{
		static const char percentEncodedMessage[] = "GET /a%0d%0aTransfer-Encoding:%20chunked HTTP/1.1\r\nHost: a\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(percentEncodedMessage) - 1, percentEncodedMessage, sizeof(percentEncodedMessage) - 1, "FlHttpUtKnownSmugglingConstructs_PercentEncodedTerminatorInTarget");

		FlHttpUtExpectTextResult(testCount, failCount, "GET /a\r\nTransfer-Encoding: chunked HTTP/1.1\r\nHost: a\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_RawTerminatorInTarget");
		FlHttpUtExpectTextResult(testCount, failCount, "GET /a\nTransfer-Encoding: chunked HTTP/1.1\r\nHost: a\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtKnownSmugglingConstructs_RawLineFeedInTarget");
	}
}

/*
	The edges of the message format: the shapes that are legal but unusual, and the shapes that sit
	exactly on the boundary between two rules of the grammar.

	These are the cases where a parser written against the common shape of a request rather than
	against the grammar starts to disagree with the specification.
*/
static void FlHttpUtFormatEdgeCases(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// A method is any token, compared with regard to letter case, so a lower case name, a name of
	// digits and a single character are each a method of its own.
	// Edited 2026-11-12: these three checks expected rejection before. Any method made of token
	// characters is accepted now, because RFC 9110 defines a method as a token.
	FlHttpUtExpectCompleteText(testCount, failCount, "get / HTTP/1.1\r\n\r\n", "FlHttpUtFormatEdgeCases_LowerCaseMethod");
	FlHttpUtExpectCompleteText(testCount, failCount, "123 / HTTP/1.1\r\n\r\n", "FlHttpUtFormatEdgeCases_DigitMethod");
	FlHttpUtExpectCompleteText(testCount, failCount, "A / HTTP/1.1\r\n\r\n", "FlHttpUtFormatEdgeCases_SingleCharacterMethod");

	// The request target takes no part in framing, so its form is not examined, and a target of a
	// single character from either end of the visible character range is a target like any other.
	// Edited 2026-11-13: the first two checks expected rejection before, when a target had to begin
	// with a slash, be a single asterisk or begin with a URI scheme. The form of the target does not
	// change the length of the request, so they are accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET ! HTTP/1.1\r\n\r\n", "FlHttpUtFormatEdgeCases_TargetLowestVisibleCharacter");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET ~ HTTP/1.1\r\n\r\n", "FlHttpUtFormatEdgeCases_TargetHighestVisibleCharacter");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET /!~ HTTP/1.1\r\n\r\n", "FlHttpUtFormatEdgeCases_TargetVisibleCharacterRangeEnds");

	// A field name is a token as well, so a single character, a digit and an underscore are all
	// names, and none of them is the framing field whose name they resemble.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\na: b\r\n\r\n", "FlHttpUtFormatEdgeCases_SingleCharacterFieldName");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\n0: b\r\n\r\n", "FlHttpUtFormatEdgeCases_DigitFieldName");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nX_Y: b\r\n\r\n", "FlHttpUtFormatEdgeCases_UnderscoreFieldName");

	// A field value is opaque, so a value that spells out another field line is still just a value.
	{
		static const char message[] = "GET / HTTP/1.1\r\nX: Content-Length: 5\r\n\r\nHELLO";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, strlen("GET / HTTP/1.1\r\nX: Content-Length: 5\r\n\r\n"), "FlHttpUtFormatEdgeCases_FieldLineInsideFieldValue");
	}

	// The obsolete text range of a field value is the whole upper half of the byte values, so both
	// of its ends have to be accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nX: \x80\xFF\r\n\r\n", "FlHttpUtFormatEdgeCases_ObsoleteTextRangeEnds");

	// The empty line that ends the header section ends it at the first one, so a second empty line
	// is already the next thing on the connection.
	{
		static const char message[] = "GET / HTTP/1.1\r\n\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, strlen("GET / HTTP/1.1\r\n\r\n"), "FlHttpUtFormatEdgeCases_SecondEmptyLineIsNotPartOfRequest");
	}

	// A message body is opaque, so a body that consists only of line terminators frames exactly like
	// any other body of the same length.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 4\r\n\r\n\r\n\r\n", "FlHttpUtFormatEdgeCases_BodyOfLineTerminators");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n2\r\n\r\n\r\n0\r\n\r\n", "FlHttpUtFormatEdgeCases_ChunkDataOfLineTerminators");

	// A carriage return as the last received byte may still turn into a line terminator, so it is
	// incomplete rather than invalid. That has to hold in every position a line can begin in, not
	// only in the header section.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtFormatEdgeCases_TrailingCarriageReturnInChunkSizeLine");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtFormatEdgeCases_TrailingCarriageReturnAfterChunkData");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX: 1\r", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtFormatEdgeCases_TrailingCarriageReturnInTrailer");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtFormatEdgeCases_TrailingCarriageReturnAtTrailerEnd");

	// A chunk size may be written with as many hexadecimal digits as the limit allows, so the
	// longest accepted chunk size line and the shortest one both have to frame the same body.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n000000000000000A\r\n0123456789\r\n0000000000000000\r\n\r\n", "FlHttpUtFormatEdgeCases_MaximumChunkSizeDigits");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\nz\r\n0\r\n\r\n", "FlHttpUtFormatEdgeCases_SmallestChunkAndLastChunk");

	// A chunk extension is not interpreted, so a semicolon may be followed by nothing at all, and an
	// extension may contain the characters that separate extensions inside a quoted string.
	// Edited 2026-11-12: this check expected acceptance before. RFC 9112 requires a name after the
	// semicolon of a chunk extension.
	// Edited 2026-11-13: this check expected rejection before. The content of a chunk extension does
	// not change the length of the chunk, so it is accepted again.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;\r\nHELLO\r\n0;\r\n\r\n", "FlHttpUtFormatEdgeCases_EmptyChunkExtension");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"b;c\";d\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtFormatEdgeCases_QuotedChunkExtension");

	// A trailer field line is an ordinary field line, so everything a header field value may hold a
	// trailer field value may hold too.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX: caf\xC3\xA9\r\nY:\r\n\r\n", "FlHttpUtFormatEdgeCases_TrailerFieldValues");

	// The whole of a chunked body may be nothing at all, and the whole of a header section may be
	// nothing but the request line.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", "FlHttpUtFormatEdgeCases_EmptyChunkedBody");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\n\r\n", "FlHttpUtFormatEdgeCases_NoFieldLines");

	// A request that is exactly as long as the buffer, and the same request one byte short of it.
	{
		static const char message[] = "POST / HTTP/1.1\r\nContent-Length: 1\r\n\r\nz";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(message) - 1, "FlHttpUtFormatEdgeCases_RequestFillsBuffer");
		FlHttpUtExpectResult(testCount, failCount, sizeof(message) - 2, message, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtFormatEdgeCases_RequestOneByteShort");
	}
}

/*
	Obsolete line folding, which is the multi-line form of a field line, in every position it can
	appear in.

	A folded field line is a line that begins with a space or a horizontal tab and continues the
	value of the line before it. This parser accepts it as a continuation, so a folded line is never
	a field line of its own, whatever it looks like. A fold as the first line of a section has no
	field line to continue and is rejected.
*/
static void FlHttpUtObsoleteLineFolding(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// A continuation of the request line, which is not a field line at all, and a continuation that
	// is the first line of the header section.
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\n cont\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtObsoleteLineFolding_FirstHeaderLineSpace");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\n\tcont\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtObsoleteLineFolding_FirstHeaderLineTab");

	// A line that holds nothing but whitespace is a folded line and not the empty line that ends the
	// header section. Reading it as the end of the section is what would leave the rest of the
	// header section to be read as a message body.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n \r\n\r\n", "FlHttpUtObsoleteLineFolding_WhitespaceOnlyLineSpace");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n\t\r\n\r\n", "FlHttpUtObsoleteLineFolding_WhitespaceOnlyLineTab");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\n \r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtObsoleteLineFolding_WhitespaceOnlyLineNoFields");

	// Several continuation lines in a row, and a continuation that is the last line of the section.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n c\r\n d\r\n\r\n", "FlHttpUtObsoleteLineFolding_SeveralContinuationLines");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n c\r\n\r\n", "FlHttpUtObsoleteLineFolding_LastLineOfSection");

	// A folded framing field is read as one value, so a second number after the fold or a parameter
	// after the chunked coding makes the value invalid instead of being dropped.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 5\r\n 0\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtObsoleteLineFolding_ContentLengthValue");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n ;q=1\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtObsoleteLineFolding_TransferEncodingValue");

	// The trailer section is a section of field lines, so folding works there the same way: a fold
	// as the first trailer line is rejected and a later one continues the trailer field before it.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n x\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtObsoleteLineFolding_FirstTrailerLine");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\tA: b\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtObsoleteLineFolding_TrailerLineTab");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX: 1\r\n \r\n\r\n", "FlHttpUtObsoleteLineFolding_WhitespaceOnlyTrailerLine");

	// A fold is recognized by the whitespace that begins the line, not by the terminator that ended
	// the line before it, so it works with bare line feed terminators too.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\nA: b\n c\n\n", "FlHttpUtObsoleteLineFolding_LineFeedTerminators");

	// The folded line looks like a well formed field line on its own, but it is part of the value of
	// the field before it.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n C: d\r\n\r\n", "FlHttpUtObsoleteLineFolding_ContinuationIsAFieldLineSpace");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n\tC: d\r\n\r\n", "FlHttpUtObsoleteLineFolding_ContinuationIsAFieldLineTab");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\n A: b\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtObsoleteLineFolding_FirstHeaderLineIsAFieldLine");

	// The same fold carrying a framing field. It is part of the value of the field before it, so it
	// frames nothing and the request ends at its header section.
	{
		static const char header[] = "GET / HTTP/1.1\r\nA: b\r\n Content-Length: 5\r\n\r\n";
		static const char message[] = "GET / HTTP/1.1\r\nA: b\r\n Content-Length: 5\r\n\r\nHELLO";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(header) - 1, "FlHttpUtObsoleteLineFolding_ContinuationIsContentLength");
	}
	{
		static const char header[] = "GET / HTTP/1.1\r\nA: b\r\n Transfer-Encoding: chunked\r\n\r\n";
		static const char message[] = "GET / HTTP/1.1\r\nA: b\r\n Transfer-Encoding: chunked\r\n\r\n0\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(header) - 1, "FlHttpUtObsoleteLineFolding_ContinuationIsTransferEncoding");
	}
}

/*
	Optional whitespace around the parts of a field line, in the amounts and the places the grammar
	allows it and in the places it does not.

	The whitespace before and after a field value is not part of the value, so any amount of it must
	parse to the same field. The whitespace before the colon is not allowed at all, because a parser
	that tolerates it reads a field name that another parser does not recognize.
*/
static void FlHttpUtFieldWhitespace(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Any run of spaces and horizontal tabs may surround a field value, and it is not part of it.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA:                                b                                \r\n\r\n", "FlHttpUtFieldWhitespace_LongRunAroundValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA:\t\t\t     \t\t\tb\t \t\r\n\r\n", "FlHttpUtFieldWhitespace_MixedSpacesAndTabs");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA:\t\t\t     \t\t\t\r\n\r\n", "FlHttpUtFieldWhitespace_ValueOfWhitespaceOnly");

	// Whitespace inside a value is part of the value and never ends it.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b\t\t\t\t\tc\r\n\r\n", "FlHttpUtFieldWhitespace_RunInsideValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nA: b c d e f\r\n\r\n", "FlHttpUtFieldWhitespace_SeveralWordsInValue");

	// The framing fields are read after their whitespace has been removed, so any amount of it must
	// still frame the same message.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding:    \tchunked   \t \r\n\r\n0\r\n\r\n", "FlHttpUtFieldWhitespace_AroundChunkedToken");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length:   \t 5 \t  \r\n\r\nHELLO", "FlHttpUtFieldWhitespace_AroundContentLengthValue");

	// A trailer field value is trimmed the same way, including down to nothing.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX:   \t \r\n\r\n", "FlHttpUtFieldWhitespace_TrailerValueOfWhitespaceOnly");

	// Whitespace before the colon is not optional whitespace, it is a malformed field name, however
	// much of it there is and whichever whitespace character it is made of.
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nA \t: b\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldWhitespace_RunBeforeColon");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nContent-Length : 5\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldWhitespace_BeforeColonOfFramingField");

	// The parts of the request line are separated by a single space, and a horizontal tab is
	// malformed anywhere in the line.
	FlHttpUtExpectTextResult(testCount, failCount, "GET\t\t/ HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldWhitespace_TabsInRequestLine");
	// Edited 2026-11-12: this check expected acceptance before. The request line has exactly one space
	// between its parts, as RFC 9112 defines it.
	FlHttpUtExpectTextResult(testCount, failCount, "GET   / HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFieldWhitespace_SeveralSpacesInRequestLine");

	// A chunk size line is not a field line, but the chunk extension rule begins with the whitespace
	// that precedes its semicolon, so whitespace on either side of that semicolon is part of the
	// extension and is accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5 ;a=b\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtFieldWhitespace_BeforeChunkExtensionSemicolon");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5; a=b\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtFieldWhitespace_AfterChunkExtensionSemicolon");
}

/*
	Whitespace in every position it can appear in inside a chunked message body.

	A chunk size line is framing, not text, so the only whitespace it may carry is the whitespace that
	begins the chunk extensions directly after the size and the whitespace inside them, where a space
	and a horizontal tab are the same. Everywhere else on that line, and anywhere in the chunk data or
	around its terminator, whitespace is either data or a malformed line. A parser that skips it reads
	a different chunk length than one that does not.
*/
static void FlHttpUtChunkedBodyWhitespace(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Whitespace before the size digits is not part of the size, with either whitespace character.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n\t5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyWhitespace_TabBeforeSize");

	// The same on the size line of a later chunk, which is reached from a resumed parsing state
	// rather than from the state the header section leaves behind.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n 3\r\nabc\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyWhitespace_SpaceBeforeLaterChunkSize");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n\t3\r\nabc\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyWhitespace_TabBeforeLaterChunkSize");

	// Whitespace directly after the size begins the chunk extensions, so a size line that ends in it
	// still states the same size.
	// Edited 2026-11-11: this check expected rejection before. A tab after the size now begins the
	// chunk extensions like a space does.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\t\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_TabAfterSize");

	// The last chunk is a size line as well, and it is reached by a different path than the chunks
	// before it, so the same rules have to hold for it. Whitespace after the size begins the chunk
	// extensions, so it is accepted even when nothing follows it.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0 \r\n\r\n", "FlHttpUtChunkedBodyWhitespace_SpaceAfterLastChunkSize");
	// Edited 2026-11-11: this check expected rejection before. A tab after the size now begins the
	// chunk extensions like a space does.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\t\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_TabAfterLastChunkSize");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n 0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyWhitespace_SpaceBeforeLastChunkSize");

	// A size line of nothing but whitespace announces no size at all.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n \r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyWhitespace_SizeLineOfSpace");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n\t\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyWhitespace_SizeLineOfTab");

	// Whitespace around the semicolon and the equals sign of a chunk extension is part of the
	// extension and is accepted, on an ordinary chunk and on the last chunk alike, whichever
	// whitespace character it is made of.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5 ;a=b\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_SpaceBeforeExtensionSemicolon");
	// Edited 2026-11-11: this check expected rejection before. A tab may now directly follow the size
	// like a space can.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\t;a=b\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_TabBeforeExtensionSemicolon");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5 \t ;a=b\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_RunBeforeExtensionSemicolon");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a = b\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_AroundExtensionEqualsSign");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=b \t\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_AfterExtensionValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0 ;x\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_SpaceBeforeLastChunkExtension");

	// Chunk data is opaque, so whitespace in it is data and is counted like any other byte.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n3\r\n   \r\n0\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_ChunkDataOfSpaces");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n3\r\n\t\t\t\r\n0\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_ChunkDataOfTabs");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\n \r\n0\r\n\r\n", "FlHttpUtChunkedBodyWhitespace_ChunkDataOfOneSpace");

	// The line that follows the chunk data is empty, and whitespace is not emptiness. Skipping it
	// here is what would let a chunk be read as one byte longer than it was announced to be.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO \r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyWhitespace_SpaceAfterChunkData");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\t\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkedBodyWhitespace_TabAfterChunkData");

	// The whole message with whitespace on its size lines still has to arrive in pieces correctly,
	// so the resumed parser has to walk the accepted whitespace the same way the single call does.
	{
		static const char message[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5 ;a = b\r\nHELLO\r\n3 \t;c\r\n   \r\n0 ;d\r\nX: 1\r\n\r\n";
		FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(message) - 1, message, "FlHttpUtChunkedBodyWhitespace_EveryPrefix");
	}
}

/*
	Chunk extensions, which are the optional text that may follow the size on a chunk size line.

	This parser never interprets an extension. It only checks that the extension holds no bare line
	feed or carriage return and does not leave a quoted string open at the end of the line, which
	are what another parser of the request chain could read as a different end of the line, and that
	the line it sits on stays inside the line size limit. The last check is what stops a peer from
	streaming an extension forever to make the receive buffer of the caller grow without bound.

	Edited 2026-11-12: extensions used to be checked only for the characters a field value may hold.
	They follow the grammar now, so _ObsoleteText, _RepeatedSemicolons and _NonTokenValue expect the
	request to be rejected.

	Edited 2026-11-13: extensions are no longer checked against the grammar of RFC 9112 or for the
	characters a field value may hold, because their content does not change the length of the
	chunk. The checks of control characters, the delete character, null bytes, obsolete text,
	repeated semicolons and non-token values below expect the request to be accepted.
*/
static void FlHttpUtChunkExtensions(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// An extension may hold any byte other than the bytes of a line terminator, which are the bytes
	// another parser could read as the end of the line, so control characters and the delete
	// character are accepted and a bare carriage return is not.
	// Edited 2026-11-13: the ControlCharacter, VerticalTab and DeleteCharacter checks expected
	// rejection before. Those bytes do not change the length of the chunk, so they are accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\x01\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensions_ControlCharacter");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\v\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensions_VerticalTab");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\x7F\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensions_DeleteCharacter");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=b\rc\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkExtensions_BareCarriageReturn");

	// The same on the last chunk, which reaches its size line through a different transition.
	// Edited 2026-11-13: these two checks expected rejection before.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0;a=\x01\r\n\r\n", "FlHttpUtChunkExtensions_ControlCharacterInLastChunk");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0;a=\x7F\r\n\r\n", "FlHttpUtChunkExtensions_DeleteCharacterInLastChunk");

	// A null byte in an extension, which no parser working on null terminated strings would ever see,
	// is a byte of the extension like any other.
	// Edited 2026-11-13: these two checks expected rejection before.
	{
		static const char nullInExtension[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\0b\r\nHELLO\r\n0\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(nullInExtension) - 1, nullInExtension, sizeof(nullInExtension) - 1, "FlHttpUtChunkExtensions_NullByte");

		static const char nullInLastChunkExtension[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0;a=\0b\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(nullInLastChunkExtension) - 1, nullInLastChunkExtension, sizeof(nullInLastChunkExtension) - 1, "FlHttpUtChunkExtensions_NullByteInLastChunk");
	}

	// The obsolete text range may appear anywhere in an extension, quoted or not.
	// Edited 2026-11-12: this check expected acceptance before. Chunk extensions follow the grammar of
	// RFC 9112 now, where a value that is not quoted is a token.
	// Edited 2026-11-13: this check expected rejection before. The grammar of chunk extensions is not
	// checked any more, so it is accepted again.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\x80\xFF\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensions_ObsoleteText");

	// A semicolon may be followed by anything, including another semicolon, and a value that is not
	// quoted may hold any character.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=b;c=d\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensions_SeveralExtensions");
	// Edited 2026-11-12: this check expected acceptance before. RFC 9112 requires a name after every
	// semicolon of a chunk extension.
	// Edited 2026-11-13: this check expected rejection before. It is accepted again, because the content
	// of an extension does not change the length of the chunk.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;;\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensions_RepeatedSemicolons");
	// Edited 2026-11-12: this check expected acceptance before. A value that is not quoted is a token,
	// and @ is not a token character.
	// Edited 2026-11-13: this check expected rejection before. It is accepted again, because the content
	// of an extension does not change the length of the chunk.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=@#$\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensions_NonTokenValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0;a=b\r\n\r\n", "FlHttpUtChunkExtensions_ValuedLastChunkExtension");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=1\r\nHELLO\r\n3;b=2\r\nabc\r\n1;c=3\r\nz\r\n0;d=4\r\n\r\n", "FlHttpUtChunkExtensions_ExtensionOnEveryChunk");

	// An extension does not change where the chunk after it begins, so a message carrying them has
	// to arrive in pieces exactly like one without them.
	{
		static const char message[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=1;b=2\r\nHELLO\r\n3;c\r\nabc\r\n0;d=4\r\nX: 1\r\n\r\n";
		FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(message) - 1, message, "FlHttpUtChunkExtensions_EveryPrefix");
	}

	// The chunk size line is bounded by the same limit as a field line, and a chunk extension is the
	// only thing that can make such a line long. Without that limit a peer could stream an extension
	// forever and make the receive buffer of the caller grow with it.
	{
		static const char chunkedHeader[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n";
		static const char chunkTail[] = "HELLO\r\n0\r\n\r\n";
		size_t chunkedHeaderSize = sizeof(chunkedHeader) - 1;

		char* buffer = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
		FL_UT_CHECK(buffer != NULL, "FlHttpUtChunkExtensions_BufferAllocation");
		if (buffer == NULL)
		{
			return;
		}

		// A chunk size line of exactly the maximum size is accepted and one byte more is not.
		for (size_t step = 0; step != 2; ++step)
		{
			size_t chunkSizeLineSize = FL_HTTP_MAX_FIELD_LINE_SIZE + step;
			memcpy(buffer, chunkedHeader, chunkedHeaderSize);
			buffer[chunkedHeaderSize] = '5';
			buffer[chunkedHeaderSize + 1] = ';';
			memset(buffer + chunkedHeaderSize + 2, 'a', chunkSizeLineSize - 2);
			size_t terminatorOffset = chunkedHeaderSize + chunkSizeLineSize;
			memcpy(buffer + terminatorOffset, "\r\n", 2);
			memcpy(buffer + terminatorOffset + 2, chunkTail, sizeof(chunkTail) - 1);

			FlHttpUtExpectLimitBoundary(testCount, failCount, step, terminatorOffset + 2 + (sizeof(chunkTail) - 1), buffer, "FlHttpUtChunkExtensions_ChunkSizeLineSizeAtLimit", "FlHttpUtChunkExtensions_ChunkSizeLineSizeOverLimit");

			// The limit is applied to the data received so far, so an extension that is already too
			// long is refused before the line it sits on has been terminated.
			FlHttpUtExpectResult(testCount, failCount, terminatorOffset, buffer, (step == 0) ? FL_HTTP_UT_RESULT_MORE_DATA : FL_HTTP_UT_RESULT_INVALID_DATA, (step == 0) ? "FlHttpUtChunkExtensions_UnterminatedChunkSizeLineAtLimit" : "FlHttpUtChunkExtensions_UnterminatedChunkSizeLineOverLimit");
		}

		// The last chunk carries extensions as well, and its size line reaches the limit through a
		// different transition than the chunks before it.
		for (size_t step = 0; step != 2; ++step)
		{
			size_t chunkSizeLineSize = FL_HTTP_MAX_FIELD_LINE_SIZE + step;
			memcpy(buffer, chunkedHeader, chunkedHeaderSize);
			buffer[chunkedHeaderSize] = '0';
			buffer[chunkedHeaderSize + 1] = ';';
			memset(buffer + chunkedHeaderSize + 2, 'a', chunkSizeLineSize - 2);
			size_t terminatorOffset = chunkedHeaderSize + chunkSizeLineSize;
			memcpy(buffer + terminatorOffset, "\r\n\r\n", 4);

			FlHttpUtExpectLimitBoundary(testCount, failCount, step, terminatorOffset + 4, buffer, "FlHttpUtChunkExtensions_LastChunkSizeLineSizeAtLimit", "FlHttpUtChunkExtensions_LastChunkSizeLineSizeOverLimit");
			FlHttpUtExpectResult(testCount, failCount, terminatorOffset, buffer, (step == 0) ? FL_HTTP_UT_RESULT_MORE_DATA : FL_HTTP_UT_RESULT_INVALID_DATA, (step == 0) ? "FlHttpUtChunkExtensions_UnterminatedLastChunkSizeLineAtLimit" : "FlHttpUtChunkExtensions_UnterminatedLastChunkSizeLineOverLimit");
		}

		free(buffer);
	}
}

/*
	The length of a request is decided by its header fields and by nothing else.

	Neither the method nor the protocol version takes part in framing. Both are validated and then
	forgotten, exactly as RFC 9112 requires, and these tests are what keeps them forgotten. A parser
	that decides a GET has no body ends a request in a different place than this one does, and two
	parsers of a request chain that disagree about where a request ends is the whole of request
	smuggling.

	Edited 2026-11-12: the one exception is an HTTP/1.0 request with a Transfer-Encoding field, whose
	framing RFC 9112 treats as faulty, so it is rejected instead of being framed as chunked.
	FlHttpUtProtocolVersionFraming tests it, and the checks of it here changed with it.
*/
static void FlHttpUtFramingIsFieldDriven(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// A Content-Length body is a body whatever the method is called. GET and HEAD are the methods a
	// parser is most likely to assume cannot carry one.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtFramingIsFieldDriven_GetWithContentLength");
	FlHttpUtExpectCompleteText(testCount, failCount, "HEAD / HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtFramingIsFieldDriven_HeadWithContentLength");
	FlHttpUtExpectCompleteText(testCount, failCount, "DELETE / HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtFramingIsFieldDriven_DeleteWithContentLength");
	FlHttpUtExpectCompleteText(testCount, failCount, "OPTIONS * HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtFramingIsFieldDriven_OptionsWithContentLength");
	FlHttpUtExpectCompleteText(testCount, failCount, "PUT / HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtFramingIsFieldDriven_PutWithContentLength");

	// A chunked body is a body whatever the method is called, too.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtFramingIsFieldDriven_GetWithChunkedBody");
	FlHttpUtExpectCompleteText(testCount, failCount, "DELETE / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", "FlHttpUtFramingIsFieldDriven_DeleteWithChunkedBody");

	// An unusual method frames its body like any other.
	FlHttpUtExpectCompleteText(testCount, failCount, "MKCALENDAR / HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtFramingIsFieldDriven_UnusualMethodWithContentLength");

	// The other direction: without a framing field there is no body, whatever the method suggests.
	// Reading to the end of the connection here is what hands the next request to this one.
	{
		static const char header[] = "POST / HTTP/1.1\r\n\r\n";
		static const char message[] = "POST / HTTP/1.1\r\n\r\nDATA";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(header) - 1, "FlHttpUtFramingIsFieldDriven_PostWithoutFramingFields");
	}
	{
		static const char header[] = "PUT /a HTTP/1.1\r\nHost: example.org\r\n\r\n";
		static const char message[] = "PUT /a HTTP/1.1\r\nHost: example.org\r\n\r\nGET /b HTTP/1.1\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(header) - 1, "FlHttpUtFramingIsFieldDriven_PutWithoutFramingFields");
	}

	// The protocol version takes no part in framing either. A Content-Length body on an HTTP/1.0
	// request frames exactly as it does on an HTTP/1.1 request.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.0\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtFramingIsFieldDriven_ContentLengthOnHttp10");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.0\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtFramingIsFieldDriven_GetContentLengthOnHttp10");

	// A chunked body on an HTTP/1.0 request is a known desync primitive: an intermediary that
	// downgrades a request to HTTP/1.0 and drops the Transfer-Encoding field reads no body at all and
	// hands the chunks on as a new request.
	// Edited 2026-11-12: these two checks expected a chunked body before. RFC 9112 treats the framing
	// of an HTTP/1.0 request with a Transfer-Encoding field as faulty, so it is rejected.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingIsFieldDriven_ChunkedBodyOnHttp10");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX: 1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingIsFieldDriven_ChunkedTrailerOnHttp10");

	// The empty line is what ends a header section. A request line that arrives without one before
	// it is a field line with no colon, not the start of the next request.
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nGET / HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingIsFieldDriven_MissingEmptyLineBetweenRequests");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 0\r\nPOST / HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingIsFieldDriven_MissingEmptyLineAfterFramingField");

	// A body carried by a method other than POST still has to arrive in pieces correctly.
	// Edited 2026-11-12: this message was an HTTP/1.0 request before, which is now rejected for its
	// Transfer-Encoding field, so it is an HTTP/1.1 request now.
	{
		static const char message[] = "GET /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n0\r\n\r\n";
		FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(message) - 1, message, "FlHttpUtFramingIsFieldDriven_EveryPrefix");
	}
}

/*
	Whatever follows a complete request, the request ends in the same place.

	The bytes after a request belong to the next one, so the parser must never let them change the
	size it reports. A parser whose answer depends on what happens to be behind the request hands a
	different number of bytes to the application than the peer sent, and the connection is desynced
	from that point on.
*/
static void FlHttpUtTrailingDataStability(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char messages[4][128] =
	{
		"GET /a HTTP/1.1\r\nHost: example.org\r\n\r\n",
		"POST /a HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO",
		"POST /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nX: 1\r\n\r\n",
		"GET /a HTTP/1.0\r\n\r\n"
	};

	// What the next request, or an attacker, might have put behind it: another request, half of a
	// request, bare terminators, and bytes that are not a request at all.
	static const char suffixes[6][64] =
	{
		"GET /b HTTP/1.1\r\n\r\n",
		"GET /b HTTP/1.1\r\nHost: ex",
		"\r\n",
		"\r",
		"\n\n\n",
		"\x01\x02\xFF not a request"
	};

	size_t mismatchCount = 0;
	size_t firstFailingMessage = FL_HTTP_UT_NO_FAILING_ITERATION;
	size_t firstFailingSuffix = 0;

	for (size_t messageIndex = 0; messageIndex != 4; ++messageIndex)
	{
		const char* message = messages[messageIndex];
		size_t messageSize = strlen(message);

		size_t expectedSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT expectedResult = FlHttpUtParseOnce(messageSize, message, &expectedSize);
		if (expectedResult != FL_HTTP_UT_RESULT_SUCCESS || expectedSize != messageSize)
		{
			++mismatchCount;
			continue;
		}

		for (size_t suffixIndex = 0; suffixIndex != 6; ++suffixIndex)
		{
			uint8_t buffer[256];
			size_t suffixSize = strlen(suffixes[suffixIndex]);
			memcpy(buffer, message, messageSize);
			memcpy(buffer + messageSize, suffixes[suffixIndex], suffixSize);

			size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT result = FlHttpUtParseOnce(messageSize + suffixSize, buffer, &parsedDataSize);
			if (result != FL_HTTP_UT_RESULT_SUCCESS || parsedDataSize != expectedSize)
			{
				if (firstFailingMessage == FL_HTTP_UT_NO_FAILING_ITERATION)
				{
					firstFailingMessage = messageIndex;
					firstFailingSuffix = suffixIndex;
				}
				++mismatchCount;
			}
		}
	}

	// Name the message and the suffix that first changed the answer.
	if (firstFailingMessage != FL_HTTP_UT_NO_FAILING_ITERATION)
	{
		printf("FAIL [FlHttpUtTrailingDataStability]: message %zu first changed size with suffix %zu\n", firstFailingMessage, firstFailingSuffix);
	}

	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtTrailingDataStability_SizeUnchanged");
}

// Parses a truncated message and checks that the parser reports incomplete together with the exact
// number of leading bytes it says it has consumed.
static void FlHttpUtExpectConsumedSize(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t expectedConsumedSize, _In_ const char* testName)
{
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result = FlHttpUtParseOnce(requestDataSize, requestData, &parsedDataSize);

	++(*testCount);
	if (result != FL_HTTP_UT_RESULT_MORE_DATA || parsedDataSize != expectedConsumedSize)
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX consumed %zu, expected 0x%08lX consumed %zu\n", testName, (unsigned long)result, parsedDataSize, (unsigned long)FL_HTTP_UT_RESULT_MORE_DATA, expectedConsumedSize);
	}
}

/*
	The number of bytes the parser reports as consumed when a request is incomplete.

	FlHttp.h documents this value as the offset at which parsing continues on the next call, so it is
	part of the contract and not a hint. Everything else in this file checks only that it does not
	exceed the data given to the parser, which a parser that always reported zero would satisfy. These
	tests pin the actual value in every state the parser can stop in.

	The expected offsets are written as the length of the part of the message that has been parsed,
	so each one says which byte the parser is expected to resume from.
*/
static void FlHttpUtIncompleteConsumedSize(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Nothing is consumed until the request line is complete, because a request line is only known
	// to be valid once it has been terminated.
	{
		static const char message[] = "POST /a HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n\r\nabcd";
		size_t requestLineSize = strlen("POST /a HTTP/1.1\r\n");
		size_t firstFieldLineEnd = strlen("POST /a HTTP/1.1\r\nHost: x\r\n");
		size_t headerSectionSize = strlen("POST /a HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n\r\n");

		// An empty buffer is the beginning of a request that has not arrived yet, so it is incomplete,
		// and nothing of it has been consumed.
		// Edited 2026-11-23: this check expected rejection before, when an empty buffer was invalid
		// because it held no request at all.
		FlHttpUtExpectConsumedSize(testCount, failCount, 0, message, 0, "FlHttpUtIncompleteConsumedSize_NothingReceived");
		FlHttpUtExpectConsumedSize(testCount, failCount, 10, message, 0, "FlHttpUtIncompleteConsumedSize_InsideRequestLine");
		FlHttpUtExpectConsumedSize(testCount, failCount, requestLineSize - 1, message, 0, "FlHttpUtIncompleteConsumedSize_RequestLineMissingLineFeed");

		// Once the request line is terminated it is consumed, and the parser resumes at the field
		// line that follows it.
		FlHttpUtExpectConsumedSize(testCount, failCount, requestLineSize, message, requestLineSize, "FlHttpUtIncompleteConsumedSize_AfterRequestLine");
		FlHttpUtExpectConsumedSize(testCount, failCount, requestLineSize + 3, message, requestLineSize, "FlHttpUtIncompleteConsumedSize_InsideFieldLine");
		FlHttpUtExpectConsumedSize(testCount, failCount, firstFieldLineEnd - 1, message, requestLineSize, "FlHttpUtIncompleteConsumedSize_FieldLineMissingLineFeed");
		FlHttpUtExpectConsumedSize(testCount, failCount, firstFieldLineEnd, message, firstFieldLineEnd, "FlHttpUtIncompleteConsumedSize_AfterFieldLine");

		// The empty line that ends the header section is consumed with the section, and from there
		// on every received body byte is consumed as it arrives, because body bytes are opaque.
		FlHttpUtExpectConsumedSize(testCount, failCount, headerSectionSize, message, headerSectionSize, "FlHttpUtIncompleteConsumedSize_AfterHeaderSection");
		FlHttpUtExpectConsumedSize(testCount, failCount, headerSectionSize + 1, message, headerSectionSize + 1, "FlHttpUtIncompleteConsumedSize_InsideContentLengthBody");
		FlHttpUtExpectConsumedSize(testCount, failCount, headerSectionSize + 3, message, headerSectionSize + 3, "FlHttpUtIncompleteConsumedSize_ContentLengthBodyOneByteShort");
	}

	// A chunked body stops in four more places of its own: the chunk size line, the chunk data, the
	// empty line that ends the chunk data, and the trailer section.
	{
		static const char message[] = "POST /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nX: 1\r\n\r\n";
		size_t headerSectionSize = strlen("POST /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n");
		size_t chunkSizeLineEnd = headerSectionSize + strlen("5\r\n");
		size_t chunkDataEnd = chunkSizeLineEnd + strlen("HELLO");
		size_t chunkTerminatorEnd = chunkDataEnd + strlen("\r\n");
		size_t lastChunkEnd = chunkTerminatorEnd + strlen("0\r\n");
		size_t trailerLineEnd = lastChunkEnd + strlen("X: 1\r\n");

		// Waiting for a chunk size line, and part way through one.
		FlHttpUtExpectConsumedSize(testCount, failCount, headerSectionSize, message, headerSectionSize, "FlHttpUtIncompleteConsumedSize_WaitingForChunkSizeLine");
		FlHttpUtExpectConsumedSize(testCount, failCount, headerSectionSize + 1, message, headerSectionSize, "FlHttpUtIncompleteConsumedSize_InsideChunkSizeLine");
		FlHttpUtExpectConsumedSize(testCount, failCount, chunkSizeLineEnd - 1, message, headerSectionSize, "FlHttpUtIncompleteConsumedSize_ChunkSizeLineMissingLineFeed");

		// Waiting for chunk data, and part way through it. Chunk data is opaque, so every byte of it
		// that has arrived is consumed.
		FlHttpUtExpectConsumedSize(testCount, failCount, chunkSizeLineEnd, message, chunkSizeLineEnd, "FlHttpUtIncompleteConsumedSize_WaitingForChunkData");
		FlHttpUtExpectConsumedSize(testCount, failCount, chunkSizeLineEnd + 3, message, chunkSizeLineEnd + 3, "FlHttpUtIncompleteConsumedSize_InsideChunkData");

		// The chunk data is complete but the empty line that follows it is not.
		FlHttpUtExpectConsumedSize(testCount, failCount, chunkDataEnd, message, chunkDataEnd, "FlHttpUtIncompleteConsumedSize_WaitingForChunkTerminator");
		FlHttpUtExpectConsumedSize(testCount, failCount, chunkDataEnd + 1, message, chunkDataEnd, "FlHttpUtIncompleteConsumedSize_ChunkTerminatorMissingLineFeed");
		FlHttpUtExpectConsumedSize(testCount, failCount, chunkTerminatorEnd, message, chunkTerminatorEnd, "FlHttpUtIncompleteConsumedSize_AfterChunkTerminator");

		// The last chunk has arrived and the trailer section has not.
		FlHttpUtExpectConsumedSize(testCount, failCount, lastChunkEnd, message, lastChunkEnd, "FlHttpUtIncompleteConsumedSize_WaitingForTrailer");
		FlHttpUtExpectConsumedSize(testCount, failCount, lastChunkEnd + 2, message, lastChunkEnd, "FlHttpUtIncompleteConsumedSize_InsideTrailerLine");
		FlHttpUtExpectConsumedSize(testCount, failCount, trailerLineEnd, message, trailerLineEnd, "FlHttpUtIncompleteConsumedSize_AfterTrailerLine");
		FlHttpUtExpectConsumedSize(testCount, failCount, trailerLineEnd + 1, message, trailerLineEnd, "FlHttpUtIncompleteConsumedSize_TrailerEndMissingLineFeed");

		// The complete message is the one length that is not reported as consumed but as the size of
		// the request, which is the same number here because the request fills the buffer.
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(message) - 1, "FlHttpUtIncompleteConsumedSize_Complete");
	}

	// The consumed size never runs backwards as more of the same message arrives, because the parser
	// only ever moves forward through the buffer.
	{
		static const char message[] = "POST /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n3;e=1\r\nabc\r\n0\r\nX: 1\r\n\r\n";
		size_t messageSize = sizeof(message) - 1;
		size_t previousConsumedSize = 0;
		size_t backwardsStepCount = 0;
		size_t firstBackwardsStep = 0;

		for (size_t prefixSize = 1; prefixSize != messageSize; ++prefixSize)
		{
			size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT result = FlHttpUtParseOnce(prefixSize, message, &parsedDataSize);
			if (result != FL_HTTP_UT_RESULT_MORE_DATA || parsedDataSize < previousConsumedSize)
			{
				if (backwardsStepCount == 0)
				{
					firstBackwardsStep = prefixSize;
				}
				++backwardsStepCount;
			}
			previousConsumedSize = parsedDataSize;
		}

		if (backwardsStepCount != 0)
		{
			printf("FAIL [FlHttpUtIncompleteConsumedSize_NeverMovesBackwards]: %zu steps, first at prefix size %zu\n", backwardsStepCount, firstBackwardsStep);
		}
		FL_UT_CHECK(backwardsStepCount == 0, "FlHttpUtIncompleteConsumedSize_NeverMovesBackwards");
	}
}

/*
	Parses every request of the reference data set in FlHttpUtReferenceData.h and checks that the
	parser reaches the outcome recorded for it.

	A valid and complete reference request must be accepted and framed to the recorded request size,
	which is smaller than the data when the data carries bytes that do not belong to the request. An
	invalid reference request must be rejected with the consumed size of zero that FlHttp.h
	documents. A valid but incomplete reference request must be reported as incomplete. The reference
	records no consumed size for it, so only the documented bound on the consumed size is checked.
	An entry marked both invalid and incomplete describes no outcome and is counted as a mismatch, so
	that a defect in the reference data cannot pass silently.
*/
static void FlHttpUtReferenceRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_CHECK(FlHttpUtParsedRequestCount != 0, "FlHttpUtReferenceRequests_DataSetIsNotEmpty");

	size_t mismatchCount = 0;
	for (size_t n = FlHttpUtParsedRequestCount, i = 0; i < n; i++)
	{
		const FlHttpUtParsedRequest* reference = &FlHttpUtParsedRequests[i];

		HRESULT expectedResult = FL_HTTP_UT_RESULT_INVALID_DATA;
		if (reference->isValid)
		{
			expectedResult = reference->isIncomplete ? FL_HTTP_UT_RESULT_MORE_DATA : FL_HTTP_UT_RESULT_SUCCESS;
		}
		int isReferenceMalformed = !reference->isValid && reference->isIncomplete;

		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpUtParseOnce(reference->dataSize, reference->data, &parsedDataSize);

		int isSizeCorrect;
		if (expectedResult == FL_HTTP_UT_RESULT_SUCCESS)
		{
			isSizeCorrect = parsedDataSize == reference->requestSize;
		}
		else if (expectedResult == FL_HTTP_UT_RESULT_MORE_DATA)
		{
			isSizeCorrect = parsedDataSize <= reference->dataSize;
		}
		else
		{
			isSizeCorrect = parsedDataSize == 0;
		}

		if (isReferenceMalformed || result != expectedResult || !isSizeCorrect)
		{
			++mismatchCount;
			printf("FAIL [FlHttpUtReferenceRequests]: entry %zu (isValid %d isIncomplete %d) result 0x%08lX size %zu, expected 0x%08lX size %zu\n", i, reference->isValid, reference->isIncomplete, (unsigned long)result, parsedDataSize, (unsigned long)expectedResult, reference->requestSize);
		}
	}

	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtReferenceRequests_AllEntriesMatch");
}

/*
	Parses the first half of every valid and complete request of the reference data set in
	FlHttpUtReferenceData.h and checks that the parser reports it as incomplete.

	The size of the request is halved rather than the size of the data, because the data of some
	reference requests carries bytes that do not belong to the request, and half of such data can
	still hold the whole request. A proper prefix of a valid request never holds a complete request,
	so the parser must report that more data is required and must not report a consumed size that
	exceeds the data given to it. Invalid and incomplete reference requests are skipped, because a
	prefix of them has no single documented outcome.
*/
static void FlHttpUtHalvedReferenceRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t halvedRequestCount = 0;
	size_t mismatchCount = 0;
	for (size_t n = FlHttpUtParsedRequestCount, i = 0; i < n; i++)
	{
		const FlHttpUtParsedRequest* reference = &FlHttpUtParsedRequests[i];
		if (!reference->isValid || reference->isIncomplete)
		{
			continue;
		}

		size_t halvedRequestSize = reference->requestSize / 2;
		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpUtParseOnce(halvedRequestSize, reference->data, &parsedDataSize);
		++halvedRequestCount;

		if (result != FL_HTTP_UT_RESULT_MORE_DATA || parsedDataSize > halvedRequestSize)
		{
			++mismatchCount;
			printf("FAIL [FlHttpUtHalvedReferenceRequests]: entry %zu (request size %zu) halved to %zu result 0x%08lX size %zu, expected 0x%08lX\n", i, reference->requestSize, halvedRequestSize, (unsigned long)result, parsedDataSize, (unsigned long)FL_HTTP_UT_RESULT_MORE_DATA);
		}
	}

	FL_UT_CHECK(halvedRequestCount != 0, "FlHttpUtHalvedReferenceRequests_DataSetHasCompleteRequests");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtHalvedReferenceRequests_AllReportIncomplete");
}

// Appends bytes to a templated request being built. Bytes that do not fit in the buffer are not
// written, but the returned offset still counts them, so that an overflow shows up as an offset past
// the end of the buffer instead of as corrupted memory.
static size_t FlHttpUtAppendTemplateBytes(_Inout_updates_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _In_ size_t offset, _In_ size_t dataSize, _In_reads_bytes_(dataSize) const void* data)
{
	if (offset <= FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE && dataSize <= FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE - offset)
	{
		memcpy(buffer + offset, data, dataSize);
	}
	return offset + dataSize;
}

// Appends a null terminated string to a templated request being built.
static size_t FlHttpUtAppendTemplateText(_Inout_updates_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _In_ size_t offset, _In_ const char* text)
{
	return FlHttpUtAppendTemplateBytes(buffer, offset, strlen(text), text);
}

// Appends whitespace characters, each of which is a space or, with a probability of one half, a
// horizontal tab.
static size_t FlHttpUtAppendTemplateWhitespace(_Inout_updates_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _In_ size_t offset, _In_ size_t whitespaceCount, _Inout_ uint32_t* randomState)
{
	for (size_t i = 0; i != whitespaceCount; ++i)
	{
		offset = FlHttpUtAppendTemplateText(buffer, offset, (FlHttpUtNextRandomValue(randomState) & 1) ? "\t" : " ");
	}
	return offset;
}

// Appends optional whitespace of zero to maximumWhitespaceCount whitespace characters.
static size_t FlHttpUtAppendTemplateOptionalWhitespace(_Inout_updates_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _In_ size_t offset, _In_ size_t maximumWhitespaceCount, _Inout_ uint32_t* randomState)
{
	return FlHttpUtAppendTemplateWhitespace(buffer, offset, FlHttpUtNextRandomValue(randomState) % (maximumWhitespaceCount + 1), randomState);
}

// Appends an obsolete line folding: a line terminator, the whitespace character that makes the next
// line a continuation, and zero to maximumWhitespaceCount more whitespace characters.
static size_t FlHttpUtAppendTemplateFold(_Inout_updates_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _In_ size_t offset, _In_ size_t maximumWhitespaceCount, _Inout_ uint32_t* randomState)
{
	offset = FlHttpUtAppendTemplateText(buffer, offset, "\r\n");
	offset = FlHttpUtAppendTemplateWhitespace(buffer, offset, 1, randomState);
	return FlHttpUtAppendTemplateOptionalWhitespace(buffer, offset, maximumWhitespaceCount, randomState);
}

/*
	Appends optional whitespace of zero to maximumWhitespaceCount whitespace characters that, with a
	probability of one half, continues with an obsolete line folding.

	A fold is followed by a second fold with a probability of one half, which makes the line between
	the two folds a continuation line of nothing but whitespace. The original template has no second
	fold, so the whitespace after it has up to FL_HTTP_UT_TEMPLATED_REQUEST_ADDED_WHITESPACE_COUNT
	characters.
*/
static size_t FlHttpUtAppendTemplateFoldableWhitespace(_Inout_updates_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _In_ size_t offset, _In_ size_t maximumWhitespaceCount, _Inout_ uint32_t* randomState)
{
	offset = FlHttpUtAppendTemplateOptionalWhitespace(buffer, offset, maximumWhitespaceCount, randomState);
	if (FlHttpUtNextRandomValue(randomState) & 1)
	{
		offset = FlHttpUtAppendTemplateFold(buffer, offset, maximumWhitespaceCount, randomState);
		if (FlHttpUtNextRandomValue(randomState) & 1)
		{
			offset = FlHttpUtAppendTemplateFold(buffer, offset, FL_HTTP_UT_TEMPLATED_REQUEST_ADDED_WHITESPACE_COUNT, randomState);
		}
	}
	return offset;
}

// One part of a templated field value or chunk extension, together with the largest number of
// whitespace characters in the whitespace that is generated in front of it.
typedef struct
{
	size_t maximumWhitespaceCount;
	const char* text;
} FlHttpUtTemplatePart;

// A part that has whitespace in front of it in the original template, and a part in front of which
// the original template has no whitespace.
#define FL_HTTP_UT_TEMPLATE_PART(text) { FL_HTTP_UT_TEMPLATED_REQUEST_ORIGINAL_WHITESPACE_COUNT, (text) }
#define FL_HTTP_UT_ADDED_TEMPLATE_PART(text) { FL_HTTP_UT_TEMPLATED_REQUEST_ADDED_WHITESPACE_COUNT, (text) }

// Appends a field line whose value is made of the given parts, with foldable whitespace in front of
// every part and after the last one.
static size_t FlHttpUtAppendTemplateFieldLine(_Inout_updates_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _In_ size_t offset, _In_ const char* fieldName, _In_ size_t valuePartCount, _In_reads_(valuePartCount) const FlHttpUtTemplatePart* valueParts, _Inout_ uint32_t* randomState)
{
	offset = FlHttpUtAppendTemplateText(buffer, offset, fieldName);
	offset = FlHttpUtAppendTemplateText(buffer, offset, ":");
	for (size_t i = 0; i != valuePartCount; ++i)
	{
		offset = FlHttpUtAppendTemplateFoldableWhitespace(buffer, offset, valueParts[i].maximumWhitespaceCount, randomState);
		offset = FlHttpUtAppendTemplateText(buffer, offset, valueParts[i].text);
	}
	offset = FlHttpUtAppendTemplateFoldableWhitespace(buffer, offset, FL_HTTP_UT_TEMPLATED_REQUEST_ORIGINAL_WHITESPACE_COUNT, randomState);
	return FlHttpUtAppendTemplateText(buffer, offset, "\r\n");
}

/*
	Appends a chunk size line holding a chunk size of one hexadecimal digit and chunk extensions made
	of the given parts, with optional whitespace in front of every part. The chunk size must be below
	0x10.

	The line ends in optional whitespace after the last part, or after the size when there are no
	parts. The original template has no whitespace there, so it has up to
	FL_HTTP_UT_TEMPLATED_REQUEST_ADDED_WHITESPACE_COUNT characters.
*/
static size_t FlHttpUtAppendTemplateChunkSizeLine(_Inout_updates_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _In_ size_t offset, _In_ size_t chunkSize, _In_ size_t extensionPartCount, _In_reads_opt_(extensionPartCount) const FlHttpUtTemplatePart* extensionParts, _Inout_ uint32_t* randomState)
{
	static const char hexadecimalDigits[] = "0123456789ABCDEF";

	offset = FlHttpUtAppendTemplateBytes(buffer, offset, 1, &hexadecimalDigits[chunkSize]);
	for (size_t i = 0; i != extensionPartCount; ++i)
	{
		offset = FlHttpUtAppendTemplateOptionalWhitespace(buffer, offset, extensionParts[i].maximumWhitespaceCount, randomState);
		offset = FlHttpUtAppendTemplateText(buffer, offset, extensionParts[i].text);
	}
	offset = FlHttpUtAppendTemplateOptionalWhitespace(buffer, offset, FL_HTTP_UT_TEMPLATED_REQUEST_ADDED_WHITESPACE_COUNT, randomState);
	return FlHttpUtAppendTemplateText(buffer, offset, "\r\n");
}

// Appends a chunk of one to FL_HTTP_UT_TEMPLATED_REQUEST_MAX_CHUNK_DATA_SIZE random bytes, whose chunk
// size line holds chunk extensions made of the given parts.
static size_t FlHttpUtAppendTemplateChunk(_Inout_updates_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _In_ size_t offset, _In_ size_t extensionPartCount, _In_reads_opt_(extensionPartCount) const FlHttpUtTemplatePart* extensionParts, _Inout_ uint32_t* randomState)
{
	size_t chunkDataSize = 1 + (FlHttpUtNextRandomValue(randomState) % FL_HTTP_UT_TEMPLATED_REQUEST_MAX_CHUNK_DATA_SIZE);
	offset = FlHttpUtAppendTemplateChunkSizeLine(buffer, offset, chunkDataSize, extensionPartCount, extensionParts, randomState);

	for (size_t i = 0; i != chunkDataSize; ++i)
	{
		uint8_t chunkDataByte = (uint8_t)(FlHttpUtNextRandomValue(randomState) & 0xFF);
		offset = FlHttpUtAppendTemplateBytes(buffer, offset, 1, &chunkDataByte);
	}
	return FlHttpUtAppendTemplateText(buffer, offset, "\r\n");
}

// Builds one request from the template of the templated chunked request test and returns its size.
static size_t FlHttpUtBuildTemplatedRequest(_Out_writes_bytes_(FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE) uint8_t* buffer, _Inout_ uint32_t* randomState)
{
	static const FlHttpUtTemplatePart hostValueParts[] = { FL_HTTP_UT_TEMPLATE_PART("example.com") };
	static const FlHttpUtTemplatePart transferEncodingValueParts[] = { FL_HTTP_UT_TEMPLATE_PART("chunked") };
	static const FlHttpUtTemplatePart trailerValueParts[] = { FL_HTTP_UT_TEMPLATE_PART("X-Checksum"), FL_HTTP_UT_TEMPLATE_PART(","), FL_HTTP_UT_TEMPLATE_PART("X-Chunk-Count"), FL_HTTP_UT_TEMPLATE_PART(","), FL_HTTP_UT_TEMPLATE_PART("X-Trailer-Note") };
	static const FlHttpUtTemplatePart thirdChunkExtensionParts[] = { FL_HTTP_UT_TEMPLATE_PART(";"), FL_HTTP_UT_TEMPLATE_PART("ext-3a"), FL_HTTP_UT_TEMPLATE_PART(";"), FL_HTTP_UT_TEMPLATE_PART("ext-3b"), FL_HTTP_UT_TEMPLATE_PART("="), FL_HTTP_UT_TEMPLATE_PART("token"), FL_HTTP_UT_TEMPLATE_PART(";"), FL_HTTP_UT_TEMPLATE_PART("ext-3c"), FL_HTTP_UT_TEMPLATE_PART("="), FL_HTTP_UT_TEMPLATE_PART("\"a;b=c\"") };
	static const FlHttpUtTemplatePart fourthChunkExtensionParts[] = { FL_HTTP_UT_TEMPLATE_PART(";"), FL_HTTP_UT_TEMPLATE_PART("ext-4a"), FL_HTTP_UT_TEMPLATE_PART("="), FL_HTTP_UT_TEMPLATE_PART("\"x\""), FL_HTTP_UT_TEMPLATE_PART(";"), FL_HTTP_UT_TEMPLATE_PART("ext-4b"), FL_HTTP_UT_TEMPLATE_PART("="), FL_HTTP_UT_TEMPLATE_PART("1"), FL_HTTP_UT_TEMPLATE_PART(";"), FL_HTTP_UT_TEMPLATE_PART("ext-4c") };
	static const FlHttpUtTemplatePart checksumValueParts[] = { FL_HTTP_UT_TEMPLATE_PART("0123abcd") };
	static const FlHttpUtTemplatePart chunkCountValueParts[] = { FL_HTTP_UT_TEMPLATE_PART("4") };

	// The original template has no whitespace inside the quoted value of the first chunk, between the
	// two words of the trailer note or on the last chunk, so the whitespace generated there is added
	// whitespace. The quoted value is split in two so that the whitespace inside it is generated too.
	static const FlHttpUtTemplatePart firstChunkExtensionParts[] = { FL_HTTP_UT_TEMPLATE_PART(";"), FL_HTTP_UT_TEMPLATE_PART("ext-1a"), FL_HTTP_UT_TEMPLATE_PART("="), FL_HTTP_UT_TEMPLATE_PART("token"), FL_HTTP_UT_TEMPLATE_PART(";"), FL_HTTP_UT_TEMPLATE_PART("ext-1b"), FL_HTTP_UT_TEMPLATE_PART("="), FL_HTTP_UT_TEMPLATE_PART("\"quoted"), FL_HTTP_UT_ADDED_TEMPLATE_PART("value\"") };
	static const FlHttpUtTemplatePart lastChunkExtensionParts[] = { FL_HTTP_UT_ADDED_TEMPLATE_PART(";"), FL_HTTP_UT_ADDED_TEMPLATE_PART("ext-0a"), FL_HTTP_UT_ADDED_TEMPLATE_PART("="), FL_HTTP_UT_ADDED_TEMPLATE_PART("token") };
	static const FlHttpUtTemplatePart trailerNoteValueParts[] = { FL_HTTP_UT_TEMPLATE_PART("all"), FL_HTTP_UT_ADDED_TEMPLATE_PART("done") };

	size_t offset = FlHttpUtAppendTemplateText(buffer, 0, "POST /upload HTTP/1.1\r\n");
	offset = FlHttpUtAppendTemplateFieldLine(buffer, offset, "Host", sizeof(hostValueParts) / sizeof(hostValueParts[0]), hostValueParts, randomState);
	offset = FlHttpUtAppendTemplateFieldLine(buffer, offset, "Transfer-Encoding", sizeof(transferEncodingValueParts) / sizeof(transferEncodingValueParts[0]), transferEncodingValueParts, randomState);
	offset = FlHttpUtAppendTemplateFieldLine(buffer, offset, "Trailer", sizeof(trailerValueParts) / sizeof(trailerValueParts[0]), trailerValueParts, randomState);
	offset = FlHttpUtAppendTemplateText(buffer, offset, "\r\n");

	offset = FlHttpUtAppendTemplateChunk(buffer, offset, sizeof(firstChunkExtensionParts) / sizeof(firstChunkExtensionParts[0]), firstChunkExtensionParts, randomState);
	offset = FlHttpUtAppendTemplateChunk(buffer, offset, 0, NULL, randomState);
	offset = FlHttpUtAppendTemplateChunk(buffer, offset, sizeof(thirdChunkExtensionParts) / sizeof(thirdChunkExtensionParts[0]), thirdChunkExtensionParts, randomState);
	offset = FlHttpUtAppendTemplateChunk(buffer, offset, sizeof(fourthChunkExtensionParts) / sizeof(fourthChunkExtensionParts[0]), fourthChunkExtensionParts, randomState);
	offset = FlHttpUtAppendTemplateChunkSizeLine(buffer, offset, 0, sizeof(lastChunkExtensionParts) / sizeof(lastChunkExtensionParts[0]), lastChunkExtensionParts, randomState);

	offset = FlHttpUtAppendTemplateFieldLine(buffer, offset, "X-Checksum", sizeof(checksumValueParts) / sizeof(checksumValueParts[0]), checksumValueParts, randomState);
	offset = FlHttpUtAppendTemplateFieldLine(buffer, offset, "X-Chunk-Count", sizeof(chunkCountValueParts) / sizeof(chunkCountValueParts[0]), chunkCountValueParts, randomState);
	offset = FlHttpUtAppendTemplateFieldLine(buffer, offset, "X-Trailer-Note", sizeof(trailerNoteValueParts) / sizeof(trailerNoteValueParts[0]), trailerNoteValueParts, randomState);
	return FlHttpUtAppendTemplateText(buffer, offset, "\r\n");
}

/*
	Parses requests generated from one template of a chunked request with a trailer section, and
	checks that every one of them is accepted and framed to its exact size.

	The template exercises the whitespace and the obsolete line foldings of field lines, the
	whitespace inside chunk extensions, chunk data of random bytes and random sizes, and the trailer
	section, all at once and in random combinations. A pseudo random sequence with a fixed seed picks
	every variable part, so every run of the test parses the same requests.

	Edited 2026-11-11: the generator used to avoid a fold after the chunked coding and a horizontal
	tab directly after a chunk size, because FlHttp.h did not accept either. Both are accepted now,
	so the generator follows the template exactly.

	Edited 2026-11-11: whitespace is now also generated where the grammar allows it but the original
	template has none: in a second fold after a fold, at the end of every chunk size line, inside the
	quoted value of the first chunk, between the two words of the trailer note, and on the last chunk,
	which now has a chunk extension of its own. The whitespace runs of the original template keep up to
	FL_HTTP_UT_TEMPLATED_REQUEST_ORIGINAL_WHITESPACE_COUNT characters, and the added runs have up to
	FL_HTTP_UT_TEMPLATED_REQUEST_ADDED_WHITESPACE_COUNT.

	The request is followed by a line terminator, the request line of the next request, a single null
	byte or nothing at all. None of that is part of the request, so it must not change its size.
*/
static void FlHttpUtTemplatedChunkedRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t zeroByte = 0;

	uint32_t randomState = FL_HTTP_UT_TEMPLATED_REQUEST_RANDOM_SEED;
	size_t overflowCount = 0;
	size_t mismatchCount = 0;
	size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;

	for (size_t iteration = 0; iteration != FL_HTTP_UT_TEMPLATED_REQUEST_COUNT; ++iteration)
	{
		uint8_t buffer[FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE];
		size_t requestSize = FlHttpUtBuildTemplatedRequest(buffer, &randomState);

		size_t dataSize = requestSize;
		uint32_t followingDataKind = FlHttpUtNextRandomValue(&randomState) % 4;
		if (followingDataKind == 0)
		{
			dataSize = FlHttpUtAppendTemplateText(buffer, dataSize, "\r\n");
		}
		else if (followingDataKind == 1)
		{
			dataSize = FlHttpUtAppendTemplateText(buffer, dataSize, "POST / HTTP/1.1\r\n");
		}
		else if (followingDataKind == 2)
		{
			dataSize = FlHttpUtAppendTemplateBytes(buffer, dataSize, 1, &zeroByte);
		}

		if (dataSize > FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE)
		{
			++overflowCount;
			continue;
		}

		//printf("-------------------------------------------------------------------------------------------\n%.*s\n", (int)dataSize, (char*)&buffer[0]);

		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpUtParseOnce(dataSize, buffer, &parsedDataSize);
		if (result != FL_HTTP_UT_RESULT_SUCCESS || parsedDataSize != requestSize)
		{
			if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION)
			{
				firstFailingIteration = iteration;
				printf("FAIL [FlHttpUtTemplatedChunkedRequests]: first failing iteration %zu result 0x%08lX size %zu, expected 0x%08lX size %zu\n", iteration, (unsigned long)result, parsedDataSize, (unsigned long)FL_HTTP_UT_RESULT_SUCCESS, requestSize);
			}
			++mismatchCount;
		}
	}

	if (mismatchCount != 0)
	{
		printf("FAIL [FlHttpUtTemplatedChunkedRequests]: %zu of %u requests not framed correctly\n", mismatchCount, (unsigned int)FL_HTTP_UT_TEMPLATED_REQUEST_COUNT);
	}

	FL_UT_CHECK(overflowCount == 0, "FlHttpUtTemplatedChunkedRequests_RequestsFitInBuffer");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtTemplatedChunkedRequests_AllRequestsFramed");
}

/*
	Empty lines before the request line, and the header section limit that they count towards.

	RFC 9112 asks a server to ignore at least one empty line that arrives before the request line,
	and this parser skips any number of them. FlHttp.h measures the header section from the first
	byte of the buffer, so the skipped empty lines belong to it, and the limit of the section is what
	stops a peer that sends them without end.

	The empty lines are also the only way the received data can outgrow the header section while the
	line being received is still within its own limit. The request line limit is smaller than the
	header section limit, so without empty lines in front of it an unterminated request line always
	reaches its own limit first. After a long run of empty lines it does not, and the header section
	limit is the one that has to refuse it, as soon as the received data exceeds that limit.

	The empty lines are bare line feeds, each of which is a whole empty line, so that the size of the
	run is exact to the byte.
*/
static void FlHttpUtLeadingEmptyLineLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char* buffer = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlHttpUtLeadingEmptyLineLimits_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}

	// A request whose empty lines fill the header section exactly is accepted, and the empty lines
	// are part of its size. One empty line more is refused.
	{
		static const char request[] = "GET / HTTP/1.1\r\n\r\n";
		size_t requestSize = sizeof(request) - 1;
		for (size_t step = 0; step != 2; ++step)
		{
			size_t emptyLineCount = FL_HTTP_MAX_HEADER_SECTION_SIZE - requestSize + step;
			memset(buffer, '\n', emptyLineCount);
			memcpy(buffer + emptyLineCount, request, requestSize);
			FlHttpUtExpectLimitBoundary(testCount, failCount, step, emptyLineCount + requestSize, buffer, "FlHttpUtLeadingEmptyLineLimits_RequestAtLimit", "FlHttpUtLeadingEmptyLineLimits_RequestOverLimit");
		}
	}

	// An unterminated request line behind the empty lines. The buffer holds one byte more than the
	// header section may, so all of it but its last byte is still within the limit.
	{
		static const char requestLinePrefix[] = "GET /";
		size_t requestLinePrefixSize = sizeof(requestLinePrefix) - 1;
		size_t emptyLineCount = FL_HTTP_MAX_HEADER_SECTION_SIZE - FL_HTTP_UT_PARTIAL_REQUEST_LINE_SIZE;
		memset(buffer, '\n', emptyLineCount);
		memcpy(buffer + emptyLineCount, requestLinePrefix, requestLinePrefixSize);
		memset(buffer + emptyLineCount + requestLinePrefixSize, 'a', FL_HTTP_UT_PARTIAL_REQUEST_LINE_SIZE + 1 - requestLinePrefixSize);

		// Within the limit the request is incomplete, and the empty lines are all that has been
		// consumed of it.
		FlHttpUtExpectConsumedSize(testCount, failCount, FL_HTTP_MAX_HEADER_SECTION_SIZE, buffer, emptyLineCount, "FlHttpUtLeadingEmptyLineLimits_UnterminatedRequestLineWithinLimit");

		// Past the limit the request is refused, although the request line itself is far shorter
		// than FL_HTTP_MAX_REQUEST_LINE_SIZE.
		FlHttpUtExpectResult(testCount, failCount, FL_HTTP_MAX_HEADER_SECTION_SIZE + 1, buffer, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtLeadingEmptyLineLimits_UnterminatedRequestLineOverLimit");

		// The same when the byte that crosses the limit arrives in a call of its own, which resumes
		// at the unterminated request line instead of parsing the empty lines again.
		FlHttpParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpParseRequestLength(FL_HTTP_MAX_HEADER_SECTION_SIZE, buffer, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtLeadingEmptyLineLimits_ResumedSetup");
		result = FlHttpParseRequestLength(FL_HTTP_MAX_HEADER_SECTION_SIZE + 1, buffer, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtLeadingEmptyLineLimits_ResumedUnterminatedRequestLineOverLimit");
	}

	free(buffer);
}

/*
	Transfer codings combined with the chunked coding.

	Any coding may be applied before the chunked coding, whether it is in the same Transfer-Encoding
	field or in an earlier one, because chunked is still the final coding and frames the body. That
	includes identity, which is no longer a transfer coding of HTTP/1.1, and codings this parser has
	no name for. Whether the caller supports them is for the caller to decide. A coding after chunked
	is rejected, because the length of a body whose final coding is not chunked can not be determined.

	The comma between two codings may have optional whitespace on either side, as the list syntax of
	RFC 9110 allows, and codings split over two Transfer-Encoding fields frame the message exactly
	like the same codings in one field. Every accepted message is checked for its full size, so a
	message that is accepted without being framed as chunked fails as well.

	Edited 2026-11-13: only gzip, deflate, compress, x-gzip and x-compress used to be accepted before
	the chunked coding. The codings before chunked do not change the length of the request, so the
	checks of other codings below expect the request to be framed as chunked.
*/
static void FlHttpUtTransferCodingCombinations(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// deflate and gzip in front of chunked, with and without spaces, and in a field of their own.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding:deflate,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_DeflateWithoutSpaces");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: deflate,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_DeflateSpaceAfterColon");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: deflate, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_DeflateSpaceAfterComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: deflate , chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_DeflateSpacesAroundComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: deflate\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_DeflateSeparateFields");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding:gzip,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_GzipWithoutSpaces");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_GzipSpaceAfterColon");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_GzipSpaceAfterComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip , chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_GzipSpacesAroundComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_GzipSeparateFields");

	// identity and an unknown coding in front of chunked are accepted in every one of the same shapes.
	// Edited 2026-11-13: these ten checks expected rejection before.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding:identity,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_IdentityWithoutSpaces");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: identity,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_IdentitySpaceAfterColon");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: identity, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_IdentitySpaceAfterComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: identity , chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_IdentitySpacesAroundComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: identity\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_IdentitySeparateFields");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding:test,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_UnknownCodingWithoutSpaces");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: test,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_UnknownCodingSpaceAfterColon");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: test, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_UnknownCodingSpaceAfterComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: test , chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_UnknownCodingSpacesAroundComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: test\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_UnknownCodingSeparateFields");

	// The corners of both rules. Coding names are compared without regard to letter case, a coding in
	// front of chunked is accepted whatever its name is, any amount of whitespace may surround the
	// comma, and a space before the comma does not let a coding follow chunked.
	// Edited 2026-11-13: the KnownCodingNamePrefix and UnknownCodingBehindKnownCoding checks expected
	// rejection before.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: GZIP, Chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_CodingNameCase");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzipx, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_KnownCodingNamePrefix");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip, deflate, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_SeveralPrecedingCodings");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip, test, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_UnknownCodingBehindKnownCoding");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip   ,   chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_SeveralSpacesAroundComma");
	// Edited 2026-11-11: this check expected rejection before. Optional whitespace may precede a comma,
	// and a tab is optional whitespace like a space.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\t, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_TabBeforeComma");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked , gzip\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingCombinations_SpaceBeforeCommaAfterChunked");

	// The other compression codings of RFC 9112 may precede chunked as well, including the names that
	// RFC 9112 asks a recipient to treat as gzip and compress.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: compress, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_CompressBeforeChunked");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: x-gzip, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_XGzipBeforeChunked");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: x-compress, chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingCombinations_XCompressBeforeChunked");

	// Transfer-Encoding fields combine into one list, so a coding in a field after the field of the
	// chunked coding follows chunked, whatever the coding is.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nTransfer-Encoding: gzip\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingCombinations_GzipFieldAfterChunkedField");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nTransfer-Encoding: identity\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingCombinations_IdentityFieldAfterChunkedField");
}

/*
	The list syntax of a Transfer-Encoding field value.

	RFC 9110 separates the elements of a list with commas, lets optional whitespace precede and follow
	every comma, and has a recipient ignore empty elements. A fold counts as whitespace, so it may
	appear wherever whitespace may, but it never separates two codings the way a comma does. None of
	this changes which codings frame the message, so every list below either frames the chunked body
	that follows it or is rejected.
*/
static void FlHttpUtTransferCodingListSyntax(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Spaces and horizontal tabs are the same optional whitespace on either side of a comma.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip,\tchunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_TabAfterComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\t,\tchunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_TabsAroundComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip \t , \t chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_MixedWhitespaceAroundComma");

	// Edited 2026-11-12: added check. Two Transfer-Encoding fields combine into one list as if a comma
	// separated them, so gzip in one field and chunked behind a tab in the next is gzip, chunked.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\nTransfer-Encoding:\tchunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_TabBeforeChunkedInSecondField");

	// Whitespace that is not next to a comma does not separate list elements. A parser that reads it
	// as a separator accepts gzip chunked as two codings, and one that drops it reads chun ked as the
	// chunked coding.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_SpaceWithoutComma");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chun ked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_SpaceInsideCoding");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\tchunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_SpaceWithoutComma");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chun\tked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_SpaceInsideCoding");
	// Edited 2026-11-12: these two checks passed their messages as null terminated text, which ended
	// each message at its null byte. The messages are sized arrays now, so the null byte is parsed.
	{
		static const char nullWithoutComma[] = "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\0chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n";
		FlHttpUtExpectResult(testCount, failCount, sizeof(nullWithoutComma) - 1, nullWithoutComma, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_NullWithoutComma");

		static const char nullInsideCoding[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chun\0ked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n";
		FlHttpUtExpectResult(testCount, failCount, sizeof(nullInsideCoding) - 1, nullInsideCoding, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_NullInsideCoding");
	}

	// A fold is whitespace before a comma, after a comma and after the last coding. It is not a
	// separator, so two codings with nothing but a fold between them are not a list, and a coding
	// split by a fold is two codings.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\n , chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_FoldBeforeComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip,\r\n\tchunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_FoldAfterComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n \t\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_FoldAfterLastCoding");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\n chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_FoldWithoutComma");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chun\r\n ked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_FoldInsideCoding");

	// Empty elements are ignored wherever they are, however many there are and whatever whitespace
	// surrounds them, and a field of nothing but empty elements adds no coding to the list.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: ,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_EmptyLeadingElement");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked,\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_EmptyTrailingElement");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: gzip,,chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_EmptyMiddleElement");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: , ,\tgzip , , chunked ,\t,\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_ManyEmptyElements");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: ,\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_EmptyFieldBeforeChunkedField");

	// An empty element hides nothing. A coding behind it still follows chunked, a field of empty
	// elements alone states no chunked coding, and it is still a Transfer-Encoding field when a
	// Content-Length field is present as well.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked, ,gzip\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_CodingAfterChunkedBehindEmptyElement");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: ,\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_OnlyEmptyElements");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: ,\r\nContent-Length: 5\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTransferCodingListSyntax_EmptyFieldWithContentLength");

	// A field of nothing but empty elements after the field of the chunked coding adds no coding
	// after chunked.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nTransfer-Encoding: ,\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtTransferCodingListSyntax_EmptyFieldAfterChunkedField");
}

/*
	CONNECT requests, which ask for a tunnel instead of carrying content.

	FlHttp.h frames a CONNECT request like a request of any other method. Without a framing field
	the request ends with its header section, and whatever follows it belongs to the tunnel. RFC 9110
	gives a CONNECT request no content, so one with a Transfer-Encoding field or a Content-Length
	field other than zero is invalid, but its framing fields still state its length clearly. Such a
	request is therefore accepted with its message body as part of it, and rejecting it is left to
	the caller. A framing field that leaves the length impossible to determine or ambiguous is
	rejected on a CONNECT request just as on any other. The request target of a CONNECT request is
	the host and the port of the tunnel, but it is not examined, because it takes no part in framing.

	Edited 2026-11-13: the request target used to be required to be a host and a port. The target
	takes no part in framing, so the checks of it below expect the request to be accepted with no
	body.

	Edited 2026-11-20: a CONNECT request with a Transfer-Encoding field or a Content-Length field
	other than zero used to be rejected as ambiguous. Such a request is invalid, but its length is
	clear, so the checks of it below expect its body to be framed, and checks were added for the
	framing of that body.
*/
static void FlHttpUtConnectRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The request ends with its header section, and the bytes after it belong to the tunnel.
	{
		static const char header[] = "CONNECT example.org:443 HTTP/1.1\r\nHost: example.org:443\r\n\r\n";
		static const char message[] = "CONNECT example.org:443 HTTP/1.1\r\nHost: example.org:443\r\n\r\n\x16\x03\x01";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(header) - 1, "FlHttpUtConnectRequests_TunnelDataIsNotPartOfRequest");
	}

	// A Content-Length of zero states that there is no body, however many digits it is written with.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 0\r\n\r\n", "FlHttpUtConnectRequests_ContentLengthZero");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 000\r\n\r\n", "FlHttpUtConnectRequests_ContentLengthZeroDigits");

	// Any other Content-Length frames a body, which is waited for until it has arrived.
	// Edited 2026-11-20: these two checks expected rejection before. A CONNECT request with a body is
	// invalid, but its length is clear, so rejecting it is left to the caller.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtConnectRequests_ContentLength");
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtConnectRequests_ContentLengthWithoutBody");

	// The body is part of the request and the bytes after it are not, wherever the buffer ends.
	{
		static const char request[] = "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO";
		static const char message[] = "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO\x16\x03\x01";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(request) - 1, "FlHttpUtConnectRequests_ContentLengthBodyThenTunnelData");
		FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(request) - 1, request, "FlHttpUtConnectRequests_ContentLengthBodyEveryPrefix");
	}

	// A chunked body is framed as well, whatever codings precede chunked.
	// Edited 2026-11-20: these two checks expected rejection before, for the same reason as the
	// Content-Length checks above.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", "FlHttpUtConnectRequests_Chunked");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nTransfer-Encoding: gzip, chunked\r\n\r\n0\r\n\r\n", "FlHttpUtConnectRequests_CodingList");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtConnectRequests_ChunkedBodyWithData");

	// The bytes after the header section are the chunked body, not tunnel data, so bytes that are not
	// a chunk size line leave the length of the request impossible to determine.
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n\x16\x03\x01", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_TunnelDataAsChunkedBody");

	// A framing field that is rejected on any other request is rejected on a CONNECT request too. A
	// Transfer-Encoding field without a final chunked coding, even one that holds no coding at all,
	// leaves the length impossible to determine. A Content-Length field together with a
	// Transfer-Encoding field, a repeated Content-Length field and a Transfer-Encoding field on an
	// HTTP/1.0 request are ambiguous.
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nTransfer-Encoding: ,\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_EmptyTransferEncoding");
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 0\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_ContentLengthZeroAndTransferEncoding");
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nTransfer-Encoding: gzip\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_TransferEncodingWithoutChunked");
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\nContent-Length: 5\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_RepeatedContentLength");
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_Http10TransferEncoding");

	// A framing field name inside a folded line is part of another field value and frames nothing.
	{
		static const char header[] = "CONNECT example.org:443 HTTP/1.1\r\nX: y\r\n Content-Length: 5\r\n\r\n";
		static const char message[] = "CONNECT example.org:443 HTTP/1.1\r\nX: y\r\n Content-Length: 5\r\n\r\nHELLO";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(header) - 1, "FlHttpUtConnectRequests_FoldedContentLength");
	}

	// The version makes no difference to a CONNECT request.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:443 HTTP/1.0\r\n\r\n", "FlHttpUtConnectRequests_Http10");

	// The target is usually a host and a port, where the host is a name, an IPv4 address or an IP
	// literal in brackets.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT 192.0.2.1:8080 HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_Ipv4Target");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT [::1]:443 HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_IpLiteralTarget");

	// A target of any other form is not examined either, and the request ends with its header section
	// all the same.
	// Edited 2026-11-13: these nine checks expected rejection before. The form of the target of a
	// CONNECT request does not change its length, so they are accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT /path HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_OriginFormTarget");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_TargetWithoutPort");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org: HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_TargetWithEmptyPort");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:44a HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_PortWithLetter");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT :443 HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_TargetWithoutHost");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT * HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_AsteriskTarget");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT http://example.org:443 HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_AbsoluteFormTarget");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT user@example.org:443 HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_TargetWithUserInformation");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT [::1:443 HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_UnclosedIpLiteral");

	// The method is compared with regard to letter case, so connect is an ordinary method, which has
	// no body here because the request has no framing field.
	// Edited 2026-11-13: this check expected rejection before, because the target of an ordinary
	// method had to begin with a slash or a URI scheme. The target is not examined any more.
	FlHttpUtExpectCompleteText(testCount, failCount, "connect example.org:443 HTTP/1.1\r\n\r\n", "FlHttpUtConnectRequests_LowerCaseMethod");
}

/*
	The protocol version and the framing of the message body.

	HTTP/1.0 has no chunked transfer coding, so RFC 9112 treats the framing of an HTTP/1.0 request
	that carries a Transfer-Encoding field as faulty. An intermediary that downgrades a request to
	HTTP/1.0 and drops that field would read the chunks as the next request, so such a request is
	rejected instead of being framed. Every version of HTTP/1 is accepted, and a minor version other
	than 0 is framed as HTTP/1.1.

	Edited 2026-11-12: a higher minor version of HTTP/1 used to be treated as HTTP/1.1. It is rejected
	now, so the HTTP/1.2 and HTTP/1.9 checks below expect rejection.

	Edited 2026-11-13: a higher minor version of HTTP/1 is framed as HTTP/1.1 again, as RFC 9110
	requires, so the HTTP/1.2 and HTTP/1.9 checks below expect the body to be framed.
*/
static void FlHttpUtProtocolVersionFraming(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// HTTP/1.0 requests without a body, and with a Content-Length body on any method.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.0\r\n\r\n", "FlHttpUtProtocolVersionFraming_Http10WithoutBody");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.0\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtProtocolVersionFraming_Http10ContentLength");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.0\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtProtocolVersionFraming_Http10GetContentLength");

	// Every Transfer-Encoding field on an HTTP/1.0 request is rejected, whatever its codings are.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http10Chunked");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.0\r\nTransfer-Encoding: gzip, chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http10CodingList");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.0\r\nTransfer-Encoding: gzip\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http10WithoutChunked");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.0\r\nTransfer-Encoding: ,\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http10EmptyTransferEncoding");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.0\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http10ContentLengthAndTransferEncoding");

	// The request is only known to be faulty once its header section has ended, so it is incomplete
	// until then and rejected after it, even before any body bytes arrive.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtProtocolVersionFraming_Http10HeaderSectionIncomplete");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http10HeaderSectionComplete");

	// A Transfer-Encoding field name inside a folded line is part of another field value.
	{
		static const char header[] = "POST / HTTP/1.0\r\nX: y\r\n Transfer-Encoding: chunked\r\n\r\n";
		static const char message[] = "POST / HTTP/1.0\r\nX: y\r\n Transfer-Encoding: chunked\r\n\r\n0\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(header) - 1, "FlHttpUtProtocolVersionFraming_Http10FoldedTransferEncoding");
	}

	// A higher minor version of HTTP/1 is framed as HTTP/1.1, so a chunked body frames as it does on an
	// HTTP/1.1 request, which is what tells it apart from HTTP/1.0.
	// Edited 2026-11-12: these three checks expected the body to be framed like HTTP/1.1 before.
	// Edited 2026-11-13: these three checks expected rejection before. A higher minor version of HTTP/1
	// is framed as HTTP/1.1 again, as RFC 9110 requires, so the length of these requests is clear.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.2\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtProtocolVersionFraming_Http12Chunked");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.9\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtProtocolVersionFraming_Http19Chunked");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.9\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtProtocolVersionFraming_Http19ContentLength");

	// Any other version is not HTTP/1, and the version is written exactly as HTTP/1. and one digit.
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/0.9\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http09");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/2.0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http20");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/2.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http21");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/3.0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_Http30");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.10\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_TwoMinorVersionDigits");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/10.0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_TwoMajorVersionDigits");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.x\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_MinorVersionNotDigit");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / http/1.0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtProtocolVersionFraming_LowerCaseProtocolName");

	// An HTTP/1.0 request has to arrive in pieces correctly as well.
	{
		static const char message[] = "POST /a HTTP/1.0\r\nHost: example.org\r\nContent-Length: 5\r\n\r\nHELLO";
		FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(message) - 1, message, "FlHttpUtProtocolVersionFraming_Http10EveryPrefix");
	}
}

/*
	The rules of the request line: the method, the request target, the early rejection of a request
	line that can never become valid, and the empty lines that may precede a request line.

	Edited 2026-11-13: the request target used to be checked against the forms of RFC 9112. Its form
	takes no part in framing, so it is not examined any more, and the checks of it below expect the
	request to be accepted.
*/
static void FlHttpUtRequestLineRules(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// A method is any token, and a method the parser has no name for frames its body like any other.
	FlHttpUtExpectCompleteText(testCount, failCount, "QUERY /contacts HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtRequestLineRules_UnknownMethodWithBody");
	FlHttpUtExpectCompleteText(testCount, failCount, "FOO / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtRequestLineRules_UnknownMethodWithChunkedBody");

	// The request target is not examined, so an asterisk is a target of any method and of any length,
	// and an absolute target needs no host.
	// Edited 2026-11-13: the AsteriskGet, AsteriskSearch, AsteriskWithMoreCharacters,
	// AbsoluteTargetWithoutHost and AbsoluteTargetWithEmptyHost checks expected rejection before. The
	// form of the target does not change the length of the request, so they are accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "OPTIONS * HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineRules_AsteriskOptions");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET * HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineRules_AsteriskGet");
	FlHttpUtExpectCompleteText(testCount, failCount, "M-SEARCH * HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineRules_AsteriskSearch");
	FlHttpUtExpectCompleteText(testCount, failCount, "OPTIONS *a HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineRules_AsteriskWithMoreCharacters");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET http://example.org HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineRules_AbsoluteTarget");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET http:// HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineRules_AbsoluteTargetWithoutHost");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET http:///a HTTP/1.1\r\n\r\n", "FlHttpUtRequestLineRules_AbsoluteTargetWithEmptyHost");

	// A request line is rejected as soon as it holds something that can never be part of a request
	// line, which is whitespace other than the two single spaces or a version other than HTTP/1,
	// before the line has been terminated, and an unterminated line that can still become a request
	// line is incomplete, whatever bytes its method and target hold.
	// Edited 2026-11-13: the PartialLineNullByte and PartialLineHighByte checks expected rejection
	// before. A null byte and a byte of the upper half are not whitespace, so a target that holds them
	// can still become part of a request line whose length is clear.
	{
		static const char nullInPartialLine[] = "GET /a\0b";
		FlHttpUtExpectResult(testCount, failCount, sizeof(nullInPartialLine) - 1, nullInPartialLine, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtRequestLineRules_PartialLineNullByte");
	}
	FlHttpUtExpectTextResult(testCount, failCount, "GET /\x80", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtRequestLineRules_PartialLineHighByte");
	FlHttpUtExpectTextResult(testCount, failCount, "GET\t", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineRules_PartialLineTab");
	FlHttpUtExpectTextResult(testCount, failCount, "GET  ", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineRules_PartialLineSecondSpace");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTX", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineRules_PartialLineProtocolName");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/2", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineRules_PartialLineMajorVersion");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1x", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtRequestLineRules_PartialLineAfterVersion");
	FlHttpUtExpectTextResult(testCount, failCount, "GE", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtRequestLineRules_PartialMethod");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtRequestLineRules_PartialVersion");

	// Empty lines before the request line wait for the request, and the request that follows them in
	// a later call is framed together with them.
	FlHttpUtExpectTextResult(testCount, failCount, "\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtRequestLineRules_OnlyEmptyLine");
	FlHttpUtExpectTextResult(testCount, failCount, "\n\n\r\n", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtRequestLineRules_OnlyEmptyLines");
	{
		static const char message[] = "\r\nGET / HTTP/1.1\r\n\r\n";
		FlHttpParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpParseRequestLength(2, message, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize == 2, "FlHttpUtRequestLineRules_EmptyLineThenWait");
		result = FlHttpParseRequestLength(sizeof(message) - 1, message, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == sizeof(message) - 1, "FlHttpUtRequestLineRules_EmptyLineThenRequest");
	}
}

/*
	Host fields. RFC 9112 requires a server to reject a request with more than one Host field,
	because two parsers of a request chain could each pick a different one. The Host field takes no
	part in framing, so FlHttpParseRequestLength leaves that rejection to the caller, together with
	the check that a request has a Host field at all.

	Edited 2026-11-13: a second Host field used to be rejected. It does not change the length of the
	request, so the checks of it below expect the request to be accepted.
*/
static void FlHttpUtDuplicateHostFields(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// A second Host field is accepted whatever its value is and however its name is written.
	// Edited 2026-11-13: these four checks expected rejection before.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n", "FlHttpUtDuplicateHostFields_TwoHostFields");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: a\r\nHost: a\r\n\r\n", "FlHttpUtDuplicateHostFields_TwoEqualHostFields");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: a\r\nhOST: b\r\n\r\n", "FlHttpUtDuplicateHostFields_NameLetterCase");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: a\r\nX: y\r\nHost: b\r\n\r\n", "FlHttpUtDuplicateHostFields_FieldsApart");

	// No Host field, one Host field, a Host field name inside a folded line, fields whose names only
	// resemble Host, and a Host field of the trailer section are all accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\n\r\n", "FlHttpUtDuplicateHostFields_NoHostField");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: a\r\n\r\n", "FlHttpUtDuplicateHostFields_OneHostField");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: a\r\nX: y\r\n Host: b\r\n\r\n", "FlHttpUtDuplicateHostFields_HostInsideFoldedLine");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: a\r\nHostx: b\r\nX-Host: c\r\n\r\n", "FlHttpUtDuplicateHostFields_SimilarFieldNames");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nHost: a\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nHost: b\r\n\r\n", "FlHttpUtDuplicateHostFields_HostInTrailer");
}

/*
	The hexadecimal chunk size. A chunk size is a hexadecimal number written in either letter case,
	and a size that does not fit in 64 bits is rejected rather than wrapped around into a small one.
*/
static void FlHttpUtChunkSizeHexadecimal(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Ordinary sizes, each framing exactly the chunk data it announces.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", "FlHttpUtChunkSizeHexadecimal_Zero");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1\r\nz\r\n0\r\n\r\n", "FlHttpUtChunkSizeHexadecimal_One");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n8\r\n01234567\r\n0\r\n\r\n", "FlHttpUtChunkSizeHexadecimal_Eight");

	// The hexadecimal digits are accepted in lower case, in upper case, and in a mix of both.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\na\r\n0123456789\r\n0\r\n\r\n", "FlHttpUtChunkSizeHexadecimal_LowerCaseDigit");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nA\r\n0123456789\r\n0\r\n\r\n", "FlHttpUtChunkSizeHexadecimal_UpperCaseDigit");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1a\r\nabcdefghijklmnopqrstuvwxyz\r\n0\r\n\r\n", "FlHttpUtChunkSizeHexadecimal_LowerCaseDigits");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1A\r\nabcdefghijklmnopqrstuvwxyz\r\n0\r\n\r\n", "FlHttpUtChunkSizeHexadecimal_UpperCaseDigits");
	{
		static const char header[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n";
		static const char chunkSizeLines[2][5] = { "aB\r\n", "Ab\r\n" };
		static const char lastChunk[] = "\r\n0\r\n\r\n";
		static const char* const testNames[2] = { "FlHttpUtChunkSizeHexadecimal_MixedCaseLowerFirst", "FlHttpUtChunkSizeHexadecimal_MixedCaseUpperFirst" };
		size_t chunkDataSize = 0xAB;
		for (size_t i = 0; i != 2; ++i)
		{
			uint8_t buffer[256];
			size_t offset = sizeof(header) - 1;
			memcpy(buffer, header, offset);
			memcpy(buffer + offset, chunkSizeLines[i], sizeof(chunkSizeLines[i]) - 1);
			offset += sizeof(chunkSizeLines[i]) - 1;
			memset(buffer + offset, 'x', chunkDataSize);
			offset += chunkDataSize;
			memcpy(buffer + offset, lastChunk, sizeof(lastChunk) - 1);
			offset += sizeof(lastChunk) - 1;
			FlHttpUtExpectSuccess(testCount, failCount, offset, buffer, offset, testNames[i]);
		}
	}

	// A size above ffffffffffffffff does not fit in 64 bits, however it is written.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n10000000000000000\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_First65BitValue");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nfffffffffffffffff\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_SeventeenLowerCaseDigits");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nFFFFFFFFFFFFFFFFF\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_SeventeenUpperCaseDigits");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n100000000000000000000\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_FarPast64Bits");

	// Edited 2026-11-12: added checks. A character that is not a hexadecimal digit is never part of a
	// chunk size, whether it is the whole size, follows hexadecimal digits, or sits between them, and
	// whether or not it looks like a digit of some other notation. A size like this is rejected as
	// soon as the character arrives, before the line has been terminated.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\ng\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_LowerCaseNonHexadecimalLetter");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nG\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_UpperCaseNonHexadecimalLetter");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5g\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_NonHexadecimalLetterAfterDigit");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1z0\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_NonHexadecimalLetterBetweenDigits");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5.0\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_FullStop");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5h\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_HexadecimalSuffix");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0x5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_HexadecimalPrefix");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n\xEF\xBC\x95\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_FullWidthDigit");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5g", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeHexadecimal_UnterminatedNonHexadecimalLetter");
}

/*
	Requests that name more than one host. A request names exactly one host, and a comma in the value
	of a Host field is what two Host fields look like after a recipient has combined them, so two
	parsers of a request chain could each pick a different host from it. Which host a request names
	takes no part in framing, so FlHttpParseRequestLength leaves rejecting such a request to the
	caller.

	Edited 2026-11-13: several Host fields and a Host field that lists several hosts used to be
	rejected. They do not change the length of the request, so the checks of them below expect the
	request to be accepted.
*/
static void FlHttpUtMultipleHostFields(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// One Host field naming one host is accepted, with or without a port.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org\r\n\r\n", "FlHttpUtMultipleHostFields_OneHostField");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org:8080\r\n\r\n", "FlHttpUtMultipleHostFields_OneHostFieldWithPort");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: [::1]:8080\r\n\r\n", "FlHttpUtMultipleHostFields_OneIpLiteralHost");

	// Several Host fields are accepted, even when they name the same host.
	// Edited 2026-11-13: these three checks expected rejection before.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org\r\nHost: example.net\r\n\r\n", "FlHttpUtMultipleHostFields_TwoHostFields");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org\r\nHost: example.org\r\n\r\n", "FlHttpUtMultipleHostFields_SameHostTwice");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\nHost: c\r\n\r\n", "FlHttpUtMultipleHostFields_ThreeHostFields");

	// One Host field holding a comma separated list of hosts is accepted, whatever the list looks
	// like, including a list that continues on a folded line.
	// Edited 2026-11-13: these six checks expected rejection before.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org, example.net\r\n\r\n", "FlHttpUtMultipleHostFields_HostList");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org,example.net\r\n\r\n", "FlHttpUtMultipleHostFields_HostListWithoutSpace");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org:80, example.org:81\r\n\r\n", "FlHttpUtMultipleHostFields_HostListWithPorts");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org,\r\n\r\n", "FlHttpUtMultipleHostFields_TrailingComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: ,example.org\r\n\r\n", "FlHttpUtMultipleHostFields_LeadingComma");
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org\r\n , example.net\r\n\r\n", "FlHttpUtMultipleHostFields_HostListAcrossFold");

	// A list in a field that only resembles Host, and a Host list in the trailer section, are accepted
	// as well.
	FlHttpUtExpectCompleteText(testCount, failCount, "GET / HTTP/1.1\r\nHost: example.org\r\nX-Forwarded-Host: example.net, example.com\r\n\r\n", "FlHttpUtMultipleHostFields_ListInOtherField");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nHost: example.org\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nHost: a, b\r\n\r\n", "FlHttpUtMultipleHostFields_HostListInTrailer");
}

/*
	Framing fields in the trailer section. RFC 9110 forbids sending a Content-Length or a
	Transfer-Encoding field in a trailer, because the length of the message has already been decided
	when the trailer arrives. A recipient that merges trailer fields into the header section would
	frame the request again with such a field, so an otherwise valid request that carries one in its
	trailer is rejected.
*/
static void FlHttpUtFramingFieldsInTrailer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The same request with an ordinary trailer field is accepted.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nX-Checksum: 1\r\n\r\n", "FlHttpUtFramingFieldsInTrailer_OrdinaryTrailerField");

	// A Content-Length field in the trailer is rejected whatever its value is, even the length of the
	// body or zero, wherever it is among the trailer fields, and however its name is written.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nContent-Length: 5\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_ContentLength");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nContent-Length: 0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_ContentLengthZero");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\ncontent-length: 5\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_ContentLengthLowerCase");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nCONTENT-LENGTH: 5\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_ContentLengthUpperCase");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nX: 1\r\nContent-Length: 5\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_ContentLengthAfterOtherField");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nContent-Length: 5\r\nX: 1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_ContentLengthBeforeOtherField");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nContent-Length: abc\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_MalformedContentLength");

	// A Transfer-Encoding field in the trailer is rejected whatever its codings are, including none,
	// and so is a longer field name that begins with Transfer-Encoding, as in the header section.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nTransfer-Encoding: chunked\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_TransferEncodingChunked");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nTransfer-Encoding: gzip\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_TransferEncodingGzip");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\ntransfer-encoding: chunked\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_TransferEncodingLowerCase");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nTransfer-Encoding: ,\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_EmptyTransferEncoding");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nTransfer-Encodingx: chunked\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_ObfuscatedTransferEncoding");

	// The request is rejected as soon as the framing field line has arrived, before the trailer
	// section ends.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nContent-Length: 5\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtFramingFieldsInTrailer_RejectedBeforeTrailerEnds");

	// A framing field name inside a folded line is part of another field value, and fields whose names
	// only resemble a framing field are ordinary fields.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nX: 1\r\n Content-Length: 5\r\n\r\n", "FlHttpUtFramingFieldsInTrailer_FramingFieldNameInsideFoldedLine");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nX-Content-Length: 5\r\nContent-Lengths: 5\r\nX-Transfer-Encoding: chunked\r\n\r\n", "FlHttpUtFramingFieldsInTrailer_SimilarFieldNames");
}

/*
	Complete requests given to the parser one byte at a time, which is how a request arrives when
	every packet of it carries a single byte.

	Each request is parsed with one continuation context, first with its first byte and then with one
	byte more on every call. Every call before the last one must report that more data is required
	without claiming to have consumed more than it was given, and the last call, which gives the parser
	the whole request, must report the request complete with its exact size. A request without a body,
	a request with a Content-Length body and a request with a chunked body are tested, because each of
	them ends in a different state of the parser.
*/
static void FlHttpUtByteByByteRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const requests[] =
	{
		"GET /index.html HTTP/1.1\r\nHost: example.org\r\nAccept: */*\r\n\r\n",
		"POST /upload HTTP/1.1\r\nHost: example.org\r\nContent-Length: 11\r\n\r\nHELLO WORLD",
		"POST /upload HTTP/1.1\r\nHost: example.org\r\nTransfer-Encoding: chunked\r\n\r\n5;e=1\r\nHELLO\r\n6\r\n WORLD\r\n0\r\nX-Checksum: 1\r\n\r\n"
	};
	static const char* const testNames[] =
	{
		"FlHttpUtByteByByteRequests_WithoutBody",
		"FlHttpUtByteByByteRequests_ContentLengthBody",
		"FlHttpUtByteByByteRequests_ChunkedBody"
	};

	for (size_t n = sizeof(requests) / sizeof(requests[0]), i = 0; i < n; i++)
	{
		const char* request = requests[i];
		size_t requestSize = strlen(request);

		FlHttpParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));

		// The loop stops at the first call that answers wrong, because the continuation context is
		// undefined after a call that did not report that more data is required.
		size_t failingGivenSize = FL_HTTP_UT_NO_FAILING_ITERATION;
		HRESULT failingResult = FL_HTTP_UT_RESULT_SUCCESS;
		size_t failingParsedDataSize = 0;
		for (size_t givenSize = 1; givenSize <= requestSize; ++givenSize)
		{
			size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT result = FlHttpParseRequestLength(givenSize, request, &parsedDataSize, &parsingContinuationContext);

			int isCorrect;
			if (givenSize == requestSize)
			{
				isCorrect = result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == requestSize;
			}
			else
			{
				isCorrect = result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize <= givenSize;
			}

			if (!isCorrect)
			{
				failingGivenSize = givenSize;
				failingResult = result;
				failingParsedDataSize = parsedDataSize;
				break;
			}
		}

		if (failingGivenSize != FL_HTTP_UT_NO_FAILING_ITERATION)
		{
			printf("FAIL [%s]: %zu of %zu bytes given, result 0x%08lX size %zu\n", testNames[i], failingGivenSize, requestSize, (unsigned long)failingResult, failingParsedDataSize);
		}
		FL_UT_CHECK(failingGivenSize == FL_HTTP_UT_NO_FAILING_ITERATION, testNames[i]);
	}
}

/*
	The chunk extensions of RFC 9112: optional whitespace and a semicolon, then an extension name that
	is a token, and optionally an equals sign with optional whitespace around it and a value that is a
	token or a quoted string.

	The parser does not interpret the extensions, so it does not check them against that grammar
	either. It only rejects a chunk size line that could be read differently by different parsers,
	which is what a smuggled chunk is made of: a second number after the size, a bare line feed, and
	a line that ends inside a quoted string or right after the backslash of a quoted pair.

	Edited 2026-11-13: the extensions used to be checked against the grammar, and the checks below
	that broke only the grammar expected the request to be rejected. The content of an extension does
	not change the length of the chunk, so those checks expect the request to be accepted now.
*/
static void FlHttpUtChunkExtensionGrammar(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Every form of the grammar frames the chunk that follows it.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_NameOnly");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=b\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_TokenValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"b c\"\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_QuotedValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"\"\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_EmptyQuotedValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"b\\\"c\\\\d\"\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_QuotedPairs");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"\x80\xFF\"\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_ObsoleteTextInQuotedValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5 ; a = b ;\tc\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_WhitespaceAroundSeparators");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=b \t\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_TrailingWhitespace");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=b\x0c\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_FormFeed");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0;a=\"b\"\r\n\r\n", "FlHttpUtChunkExtensionGrammar_LastChunkExtension");

	// A second number after the size, a bare line feed, and a line that ends inside a quoted string
	// are rejected, and every other break of the grammar is accepted.
	// Edited 2026-11-13: every check below other than SecondNumber, UnclosedQuote,
	// UnfinishedQuotedPair and BareLineFeed expected rejection before.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5 7;a=b\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkExtensionGrammar_SecondNumber");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a b=c\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_SecondWordAfterName");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=b c\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_SecondWordAfterValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;=b\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_MissingName");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_MissingNameAtEnd");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;;a\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_EmptyExtension");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_MissingValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a= \r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_MissingValueBeforeWhitespace");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"b\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkExtensionGrammar_UnclosedQuote");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"b\\\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkExtensionGrammar_UnfinishedQuotedPair");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"b\"c\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_TextAfterQuotedValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"b\x01\"\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_ControlCharacterInQuotedValue");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a\nb\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkExtensionGrammar_BareLineFeed");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=@\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_NonTokenValue");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\x80\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtChunkExtensionGrammar_ObsoleteTextOutsideQuotes");

	// The grammar is checked as the line arrives, so every prefix of a valid line is incomplete.
	{
		static const char message[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5 ; a = \"b;\\\"c\" ;d=e\t\r\nHELLO\r\n0;f\r\n\r\n";
		FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(message) - 1, message, "FlHttpUtChunkExtensionGrammar_EveryPrefix");
	}
}

// Builds a message of a prefix, one byte and a suffix, parses it, and returns a non-zero value when
// the parser answers with the expected result. A message the parser is expected to accept must be
// framed to its whole size, and a rejected one must report a consumed size of zero.
static int FlHttpUtIsSweptByteResultCorrect(_In_ const char* prefix, _In_ uint8_t byteValue, _In_ const char* suffix, _In_ HRESULT expectedResult)
{
	uint8_t buffer[FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE];
	size_t messageSize = FlHttpUtAppendTemplateText(buffer, 0, prefix);
	messageSize = FlHttpUtAppendTemplateBytes(buffer, messageSize, 1, &byteValue);
	messageSize = FlHttpUtAppendTemplateText(buffer, messageSize, suffix);
	if (messageSize > sizeof(buffer))
	{
		return 0;
	}

	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result = FlHttpUtParseOnce(messageSize, buffer, &parsedDataSize);
	if (result != expectedResult)
	{
		return 0;
	}
	if (result == FL_HTTP_UT_RESULT_SUCCESS)
	{
		return parsedDataSize == messageSize;
	}
	if (result == FL_HTTP_UT_RESULT_INVALID_DATA)
	{
		return parsedDataSize == 0;
	}
	return parsedDataSize <= messageSize;
}

/*
	Sweeps every byte value through one position of a message, between a prefix and a suffix, and
	checks that the parser accepts the message, framed to its whole size, for every byte that is not
	one of the rejected bytes, and rejects the message for every byte that is.
*/
static void FlHttpUtCheckByteSweep(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ const char* prefix, _In_ const char* suffix, _In_ size_t rejectedByteCount, _In_reads_(rejectedByteCount) const uint8_t* rejectedBytes, _In_ const char* testName)
{
	size_t incorrectByteCount = 0;
	size_t firstIncorrectByte = FL_HTTP_UT_NO_FAILING_ITERATION;
	for (size_t byteValue = 0; byteValue != FL_HTTP_UT_BYTE_VALUE_COUNT; ++byteValue)
	{
		int isRejected = rejectedByteCount != 0 && memchr(rejectedBytes, (int)byteValue, rejectedByteCount) != NULL;
		HRESULT expectedResult = isRejected ? FL_HTTP_UT_RESULT_INVALID_DATA : FL_HTTP_UT_RESULT_SUCCESS;
		if (!FlHttpUtIsSweptByteResultCorrect(prefix, (uint8_t)byteValue, suffix, expectedResult))
		{
			if (firstIncorrectByte == FL_HTTP_UT_NO_FAILING_ITERATION)
			{
				firstIncorrectByte = byteValue;
			}
			++incorrectByteCount;
		}
	}

	if (firstIncorrectByte != FL_HTTP_UT_NO_FAILING_ITERATION)
	{
		printf("FAIL [%s]: %zu byte values answered wrong, the first of them 0x%02X\n", testName, incorrectByteCount, (unsigned int)firstIncorrectByte);
	}
	FL_UT_CHECK(incorrectByteCount == 0, testName);
}

/*
	Content that takes no part in framing is not examined, so no byte of it makes the parser reject a
	request, while the bytes that do decide where a request ends are still rejected wherever they
	would leave its length ambiguous.

	Most of the checks sweep every byte value through one position of a request whose framing is
	otherwise fixed. A byte the parser examines by mistake shows up as a rejected request, and a byte
	it misreads as framing shows up as a request that is not framed to its whole size.
*/
static void FlHttpUtNonFramingContent(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t requestLineSeparatorBytes[] = { ' ', '\t', '\v', '\f', '\r', '\n' };
	static const uint8_t lineTerminatorBytes[] = { '\r', '\n' };
	static const uint8_t chunkExtensionRejectedBytes[] = { '\r', '\n', '"' };
	static const uint8_t quotedStringRejectedBytes[] = { '\r', '\n', '"', '\\' };

	// The method and the request target may hold every byte other than the bytes of a line
	// terminator and the whitespace a recipient may split a request line on.
	FlHttpUtCheckByteSweep(testCount, failCount, "M", " / HTTP/1.1\r\nContent-Length: 1\r\n\r\nz", sizeof(requestLineSeparatorBytes), requestLineSeparatorBytes, "FlHttpUtNonFramingContent_MethodBytes");
	FlHttpUtCheckByteSweep(testCount, failCount, "GET /", " HTTP/1.1\r\nContent-Length: 1\r\n\r\nz", sizeof(requestLineSeparatorBytes), requestLineSeparatorBytes, "FlHttpUtNonFramingContent_TargetBytes");

	// That whitespace is rejected as soon as it arrives, before the request line has been terminated,
	// in the method and in the target.
	FlHttpUtExpectTextResult(testCount, failCount, "GET\v", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonFramingContent_PartialMethodVerticalTab");
	FlHttpUtExpectTextResult(testCount, failCount, "GET\f", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonFramingContent_PartialMethodFormFeed");
	FlHttpUtExpectTextResult(testCount, failCount, "GET /\t", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonFramingContent_PartialTargetTab");
	FlHttpUtExpectTextResult(testCount, failCount, "GET /\v", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonFramingContent_PartialTargetVerticalTab");
	FlHttpUtExpectTextResult(testCount, failCount, "GET /\f", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonFramingContent_PartialTargetFormFeed");

	// Every minor version of HTTP/1 other than 0 is framed as HTTP/1.1, so a chunked body frames,
	// while HTTP/1.0 with a Transfer-Encoding field is still rejected.
	{
		size_t incorrectVersionCount = 0;
		for (uint8_t minorVersion = '0'; minorVersion <= '9'; ++minorVersion)
		{
			HRESULT expectedResult = (minorVersion == '0') ? FL_HTTP_UT_RESULT_INVALID_DATA : FL_HTTP_UT_RESULT_SUCCESS;
			if (!FlHttpUtIsSweptByteResultCorrect("POST / HTTP/1.", minorVersion, "\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", expectedResult))
			{
				++incorrectVersionCount;
			}
		}
		FL_UT_CHECK(incorrectVersionCount == 0, "FlHttpUtNonFramingContent_MinorVersions");
	}

	// Neither the target nor the method takes part in framing, so Content-Length frames the body of a
	// CONNECT request with any target, as it does for connect in lower case, which is an ordinary
	// method.
	// Edited 2026-11-20: the first check expected rejection before, when a CONNECT request with a
	// Content-Length field other than zero was rejected. Such a request is invalid, but its length is
	// clear, so rejecting it is left to the caller.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT /path HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtNonFramingContent_ConnectWithAnyTargetAndContentLength");
	FlHttpUtExpectCompleteText(testCount, failCount, "connect /path HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtNonFramingContent_LowerCaseConnectWithContentLength");

	// The value of a field that does not frame the message may hold every byte other than the bytes of
	// a line terminator, on a field line of the header section, on a continuation line of it, and on a
	// field line of the trailer section. A line feed ends the line early and leaves the rest of it as a
	// line without a colon, so it is rejected like a bare carriage return.
	FlHttpUtCheckByteSweep(testCount, failCount, "GET / HTTP/1.1\r\nX: a", "b\r\nContent-Length: 1\r\n\r\nz", sizeof(lineTerminatorBytes), lineTerminatorBytes, "FlHttpUtNonFramingContent_FieldValueBytes");
	FlHttpUtCheckByteSweep(testCount, failCount, "GET / HTTP/1.1\r\nX: a\r\n b", "c\r\nContent-Length: 1\r\n\r\nz", sizeof(lineTerminatorBytes), lineTerminatorBytes, "FlHttpUtNonFramingContent_FoldedFieldValueBytes");
	FlHttpUtCheckByteSweep(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX: a", "b\r\n\r\n", sizeof(lineTerminatorBytes), lineTerminatorBytes, "FlHttpUtNonFramingContent_TrailerFieldValueBytes");

	// Host fields take no part in framing, so several of them, one of which lists several hosts, leave
	// the body to Content-Length.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nHost: a\r\nHost: b, c\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtNonFramingContent_HostFieldsWithContentLength");

	// Any codings may precede the chunked coding, in the same field or in an earlier one, but chunked
	// must still be the final coding.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: foo, bar\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtNonFramingContent_UnknownCodingsBeforeChunked");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: foo\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonFramingContent_UnknownCodingWithoutChunked");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: foo, chunked, bar\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonFramingContent_UnknownCodingAfterChunked");

	// A chunk extension may hold every byte other than the bytes of a line terminator, except that a
	// quotation mark begins a quoted string that has to be closed before the line ends. Inside a quoted
	// string a backslash begins a quoted pair, whose second byte may be any byte other than the bytes
	// of a line terminator. The same holds on the last chunk.
	FlHttpUtCheckByteSweep(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a", "b\r\nHELLO\r\n0\r\n\r\n", sizeof(chunkExtensionRejectedBytes), chunkExtensionRejectedBytes, "FlHttpUtNonFramingContent_ChunkExtensionBytes");
	FlHttpUtCheckByteSweep(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"", "\"\r\nHELLO\r\n0\r\n\r\n", sizeof(quotedStringRejectedBytes), quotedStringRejectedBytes, "FlHttpUtNonFramingContent_QuotedStringBytes");
	FlHttpUtCheckByteSweep(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a=\"\\", "\"\r\nHELLO\r\n0\r\n\r\n", sizeof(lineTerminatorBytes), lineTerminatorBytes, "FlHttpUtNonFramingContent_QuotedPairBytes");
	FlHttpUtCheckByteSweep(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0;a", "b\r\n\r\n", sizeof(chunkExtensionRejectedBytes), chunkExtensionRejectedBytes, "FlHttpUtNonFramingContent_LastChunkExtensionBytes");

	// A quotation mark begins a quoted string wherever it is in the extensions, and a backslash outside
	// a quoted string is an ordinary byte.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a\"b\"\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtNonFramingContent_QuotedStringInName");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a\"b\r\nHELLO\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonFramingContent_UnclosedQuotedStringInName");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a\\\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtNonFramingContent_BackslashOutsideQuotedString");

	// A request that holds all of this at once is framed the same whichever way it is split between
	// calls.
	{
		static const char message[] = "M\x01 /\xFF HTTP/1.5\r\nHost: a\r\nHost: b, c\r\nX: \x7F\x00\r\nTransfer-Encoding: foo, chunked\r\n\r\n5;\x01\"\\\"\";\x80\r\nHELLO\r\n0;\xFF\r\nY: \x01\r\n\r\n";
		FlHttpUtCheckEveryPrefix(testCount, failCount, sizeof(message) - 1, message, "FlHttpUtNonFramingContent_EveryPrefix");

		size_t incorrectStepCount = 0;
		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpUtParseIncrementally(sizeof(message) - 1, message, 1, &parsedDataSize, &incorrectStepCount);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == sizeof(message) - 1 && incorrectStepCount == 0, "FlHttpUtNonFramingContent_ByteByByte");
	}
}

// Appends field lines to a message being built until it is exactly the requested size, like
// FlHttpUtFillWithFieldLines does, but with lines of at most FL_HTTP_UT_SHORT_FIELD_LINE_SIZE bytes of
// content. The lines are kept at half of that size so that the last line of the fill always has room
// for its terminator. The requested size must leave room for at least one field line.
static size_t FlHttpUtFillWithShortFieldLines(_Inout_updates_bytes_(FL_HTTP_UT_BUILD_BUFFER_SIZE) char* buffer, _In_ size_t offset, _In_ size_t targetOffset)
{
	while (offset != targetOffset)
	{
		size_t contentSize = targetOffset - offset - 2;
		if (contentSize > FL_HTTP_UT_SHORT_FIELD_LINE_SIZE)
		{
			contentSize = FL_HTTP_UT_SHORT_FIELD_LINE_SIZE / 2;
		}
		offset = FlHttpUtAppendFieldLine(buffer, offset, contentSize);
	}
	return offset;
}

/*
	The size limit of the trailer section, reached with field lines that are each far below the field
	line limit.

	FL_HTTP_MAX_FIELD_LINE_SIZE is the longest field line that fits in a trailer section on its own,
	so a trailer section of one such line is at the limit of the line and at the limit of the section
	at once, and a check of it can not tell which of the two limits refuses the line that is one byte
	longer. Here every line is far below the field line limit and there are far fewer lines than
	FL_HTTP_MAX_FIELD_LINE_COUNT, so only the limit of the section can refuse the request.

	The request has a chunk before its last chunk, so the section is measured from the first byte
	after the last chunk and not from anywhere earlier in the message body.
*/
static void FlHttpUtTrailerSectionSizeLimit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char chunkedBody[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n";
	size_t trailerSectionOffset = sizeof(chunkedBody) - 1;

	char* buffer = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlHttpUtTrailerSectionSizeLimit_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}
	memcpy(buffer, chunkedBody, trailerSectionOffset);

	// A trailer section of exactly the maximum size is accepted, and the request is framed to its
	// exact size. One byte more is not accepted.
	for (size_t step = 0; step != 2; ++step)
	{
		size_t offset = FlHttpUtFillWithShortFieldLines(buffer, trailerSectionOffset, trailerSectionOffset + FL_HTTP_MAX_HEADER_SECTION_SIZE + step - 2);
		memcpy(buffer + offset, "\r\n", 2);

		FlHttpUtExpectLimitBoundary(testCount, failCount, step, offset + 2, buffer, "FlHttpUtTrailerSectionSizeLimit_AtLimit", "FlHttpUtTrailerSectionSizeLimit_OverLimit");
	}

	// A trailer section that has already grown past the limit is rejected while its last line is
	// still unterminated, so that a peer can not make the caller buffer more than the limit allows.
	// The buffer holds one byte more than the section may, so all of it but its last byte is still
	// within the limit.
	{
		size_t trailerSectionEndOffset = trailerSectionOffset + FL_HTTP_MAX_HEADER_SECTION_SIZE;
		size_t partialLineOffset = FlHttpUtFillWithShortFieldLines(buffer, trailerSectionOffset, trailerSectionEndOffset - FL_HTTP_UT_PARTIAL_TRAILER_LINE_SIZE);
		memset(buffer + partialLineOffset, 'a', FL_HTTP_UT_PARTIAL_TRAILER_LINE_SIZE + 1);
		memcpy(buffer + partialLineOffset, "X:", 2);

		// Within the limit the request is incomplete, and the complete lines are all that has been
		// consumed of it.
		FlHttpUtExpectConsumedSize(testCount, failCount, trailerSectionEndOffset, buffer, partialLineOffset, "FlHttpUtTrailerSectionSizeLimit_UnterminatedLineWithinLimit");

		// Past the limit the request is refused, although the line itself is far shorter than
		// FL_HTTP_MAX_FIELD_LINE_SIZE.
		FlHttpUtExpectResult(testCount, failCount, trailerSectionEndOffset + 1, buffer, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTrailerSectionSizeLimit_UnterminatedLineOverLimit");

		// The same when the byte that crosses the limit arrives in a call of its own, which resumes
		// at the unterminated line instead of parsing the trailer section again.
		FlHttpParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpParseRequestLength(trailerSectionEndOffset, buffer, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtTrailerSectionSizeLimit_ResumedSetup");
		result = FlHttpParseRequestLength(trailerSectionEndOffset + 1, buffer, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTrailerSectionSizeLimit_ResumedUnterminatedLineOverLimit");
	}

	free(buffer);
}

/*
	Continuation lines of an obsolete line folding and the limit on the number of field lines.

	FlHttp.h counts every continuation line as a field line of its own, so one field that is folded
	over many lines reaches FL_HTTP_MAX_FIELD_LINE_COUNT exactly like the same number of separate
	field lines does, in the header section and in the trailer section alike.
*/
static void FlHttpUtContinuationLineCountLimit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Each section begins with the one field line that the continuation lines continue.
	static const char* const sectionBeginnings[2] =
	{
		"GET / HTTP/1.1\r\nX:a\r\n",
		"POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX:a\r\n"
	};
	static const char* const atLimitTestNames[2] =
	{
		"FlHttpUtContinuationLineCountLimit_HeaderSectionAtLimit",
		"FlHttpUtContinuationLineCountLimit_TrailerSectionAtLimit"
	};
	static const char* const overLimitTestNames[2] =
	{
		"FlHttpUtContinuationLineCountLimit_HeaderSectionOverLimit",
		"FlHttpUtContinuationLineCountLimit_TrailerSectionOverLimit"
	};
	static const char continuationLine[] = " b\r\n";
	size_t continuationLineSize = sizeof(continuationLine) - 1;

	char* buffer = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlHttpUtContinuationLineCountLimit_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}

	for (size_t sectionIndex = 0; sectionIndex != 2; ++sectionIndex)
	{
		// The field line and its continuation lines together are the maximum number of field lines,
		// which is accepted, and one continuation line more is not.
		for (size_t step = 0; step != 2; ++step)
		{
			size_t continuationLineCount = FL_HTTP_MAX_FIELD_LINE_COUNT - 1 + step;
			size_t offset = strlen(sectionBeginnings[sectionIndex]);
			memcpy(buffer, sectionBeginnings[sectionIndex], offset);
			for (size_t i = 0; i != continuationLineCount; ++i)
			{
				memcpy(buffer + offset, continuationLine, continuationLineSize);
				offset += continuationLineSize;
			}
			memcpy(buffer + offset, "\r\n", 2);

			FlHttpUtExpectLimitBoundary(testCount, failCount, step, offset + 2, buffer, atLimitTestNames[sectionIndex], overLimitTestNames[sectionIndex]);
		}
	}

	free(buffer);
}

#ifdef _WIN32

/*
	Calls the parser on a buffer of the guarded memory region of the buffer bounds test and returns a
	non-zero value when the call returned. Zero is returned when the parser read a page that can not
	be accessed, which is a read outside the buffer it was given.

	Structured exception handling is what turns such a read into a return value. With a compiler
	that does not have it the access violation ends the test process instead, which fails the test
	run all the same.
*/
static int FlHttpUtParseGuarded(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _Out_ HRESULT* result, _Out_ size_t* parsedDataSize, _Inout_ FlHttpParsingContinuationContext* parsingContinuationContext)
{
	*result = FL_HTTP_UT_RESULT_INVALID_DATA;
	*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
#ifdef _MSC_VER
	__try
	{
		*result = FlHttpParseRequestLength(requestDataSize, requestData, parsedDataSize, parsingContinuationContext);
	}
	__except ((GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
	{
		return 0;
	}
	return 1;
#else
	*result = FlHttpParseRequestLength(requestDataSize, requestData, parsedDataSize, parsingContinuationContext);
	return 1;
#endif // _MSC_VER
}

/*
	Parses the data of every reference request from buffers that touch the pages around the data
	pages of a guarded memory region, none of which can be accessed.

	The data is parsed from a buffer that ends at the last byte of the data pages and from a buffer
	that begins at their first byte, so a read of even one byte after or before the buffer is a read
	of a page that can not be accessed. Every prefix of the shorter reference requests is parsed the
	same way, in one call and as one continued parsing operation, because a parser that waits for
	more data is the one that is tempted to look at the byte that has not arrived yet. Only the
	whole data of the longer reference requests is parsed.

	Every result is also compared with the result of parsing the same bytes where they lie in the
	reference data, with the rest of the reference data behind them. The two can only differ when
	the parser lets bytes outside its buffer decide its answer.
*/
static void FlHttpUtCheckReadsInsideGuardedRegion(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t dataRegionSize, _Inout_updates_bytes_(dataRegionSize) uint8_t* dataBegin)
{
	uint8_t* dataEnd = dataBegin + dataRegionSize;
	size_t outsideReadCount = 0;
	size_t mismatchCount = 0;
	size_t firstFailingEntry = FL_HTTP_UT_NO_FAILING_ITERATION;

	for (size_t n = FlHttpUtParsedRequestCount, i = 0; i < n; i++)
	{
		const FlHttpUtParsedRequest* reference = &FlHttpUtParsedRequests[i];
		size_t failureCountBeforeEntry = outsideReadCount + mismatchCount;

		// Every prefix of a short reference request is parsed, beginning with the empty one, which
		// must not be read at all. The whole data is the only prefix parsed of a longer one.
		size_t smallestPrefixSize = (reference->dataSize <= FL_HTTP_UT_GUARDED_PREFIX_DATA_SIZE) ? 0 : reference->dataSize;
		FlHttpParsingContinuationContext continuedContext;
		memset(&continuedContext, 0, sizeof(continuedContext));
		int isContinuedOperationOver = 0;

		for (size_t prefixSize = smallestPrefixSize; prefixSize <= reference->dataSize; ++prefixSize)
		{
			size_t expectedParsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT expectedResult = FlHttpUtParseOnce(prefixSize, reference->data, &expectedParsedDataSize);

			// The buffer ends at the last byte of the data pages, and then begins at their first byte.
			for (size_t placement = 0; placement != 2; ++placement)
			{
				uint8_t* guardedData = (placement == 0) ? (dataEnd - prefixSize) : dataBegin;
				memcpy(guardedData, reference->data, prefixSize);

				FlHttpParsingContinuationContext parsingContinuationContext;
				memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
				HRESULT result = FL_HTTP_UT_RESULT_INVALID_DATA;
				size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
				if (!FlHttpUtParseGuarded(prefixSize, guardedData, &result, &parsedDataSize, &parsingContinuationContext))
				{
					++outsideReadCount;
				}
				else if (result != expectedResult || parsedDataSize != expectedParsedDataSize)
				{
					++mismatchCount;
				}
			}

			// The same prefix as the next call of one continued parsing operation. The buffer is at a
			// different address on every call, like a receive buffer that is reallocated as it
			// grows, which the parser must not notice, because its context holds offsets only.
			if (prefixSize != 0 && !isContinuedOperationOver)
			{
				uint8_t* guardedData = dataEnd - prefixSize;
				memcpy(guardedData, reference->data, prefixSize);

				HRESULT result = FL_HTTP_UT_RESULT_INVALID_DATA;
				size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
				if (!FlHttpUtParseGuarded(prefixSize, guardedData, &result, &parsedDataSize, &continuedContext))
				{
					++outsideReadCount;
					isContinuedOperationOver = 1;
				}
				else if (result != FL_HTTP_UT_RESULT_MORE_DATA)
				{
					// The call that ends the operation gives the same answer as the single call.
					if (result != expectedResult || parsedDataSize != expectedParsedDataSize)
					{
						++mismatchCount;
					}
					isContinuedOperationOver = 1;
				}
			}
		}

		if (firstFailingEntry == FL_HTTP_UT_NO_FAILING_ITERATION && (outsideReadCount + mismatchCount) != failureCountBeforeEntry)
		{
			firstFailingEntry = i;
		}
	}

	if (firstFailingEntry != FL_HTTP_UT_NO_FAILING_ITERATION)
	{
		printf("FAIL [FlHttpUtReadsStayInsideBuffer]: %zu reads outside the buffer and %zu differing results, first failing reference entry %zu\n", outsideReadCount, mismatchCount, firstFailingEntry);
	}
	FL_UT_CHECK(outsideReadCount == 0, "FlHttpUtReadsStayInsideBuffer_NoReadOutsideBuffer");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtReadsStayInsideBuffer_SameResultAsUnguarded");
}

/*
	The parser never reads outside the buffer it is given.

	FlHttp.h states that the function never reads outside the range described by requestDataSize
	and requestData. A read that stays inside the memory of the test process is invisible to every
	other test in this file, so this one reserves a memory region whose first and last page can not
	be accessed, makes only the pages between them accessible, and parses from buffers that touch
	those two pages.
*/
static void FlHttpUtReadsStayInsideBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	SYSTEM_INFO systemInformation;
	GetSystemInfo(&systemInformation);
	size_t pageSize = (size_t)systemInformation.dwPageSize;

	// The data pages hold the data of the largest reference request, and at least one page.
	size_t largestDataSize = 1;
	for (size_t n = FlHttpUtParsedRequestCount, i = 0; i < n; i++)
	{
		if (FlHttpUtParsedRequests[i].dataSize > largestDataSize)
		{
			largestDataSize = FlHttpUtParsedRequests[i].dataSize;
		}
	}
	size_t dataRegionSize = ((largestDataSize + pageSize - 1) / pageSize) * pageSize;

	// The whole region is reserved without access, and only the data pages in the middle of it are
	// committed, so the page before them and the page after them can never be read.
	uint8_t* region = (uint8_t*)VirtualAlloc(NULL, dataRegionSize + (2 * pageSize), MEM_RESERVE, PAGE_NOACCESS);
	FL_UT_CHECK(region != NULL, "FlHttpUtReadsStayInsideBuffer_RegionReservation");
	if (region == NULL)
	{
		return;
	}

	uint8_t* dataBegin = (uint8_t*)VirtualAlloc(region + pageSize, dataRegionSize, MEM_COMMIT, PAGE_READWRITE);
	FL_UT_CHECK(dataBegin != NULL, "FlHttpUtReadsStayInsideBuffer_DataPageCommit");
	if (dataBegin != NULL)
	{
		FlHttpUtCheckReadsInsideGuardedRegion(testCount, failCount, dataRegionSize, dataBegin);
	}

	BOOL isRegionReleased = VirtualFree(region, 0, MEM_RELEASE);
	FL_UT_CHECK(isRegionReleased, "FlHttpUtReadsStayInsideBuffer_RegionRelease");
}

#endif // _WIN32

#ifdef NDEBUG

/*
	Parameters that do not meet the requirements of FlHttp.h, which the function reports as invalid
	data instead of using them.

	The parser also asserts these requirements, and a failed assertion ends the test process, so
	this case exists only in a build without assertions, which is a build that defines NDEBUG. The
	unit test build script does not define it.
*/
static void FlHttpUtNullParameters(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char message[] = "GET / HTTP/1.1\r\nHost: example.org\r\n\r\n";
	size_t messageSize = sizeof(message) - 1;

	FlHttpParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));

	// A buffer that holds data but has no address.
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result = FlHttpParseRequestLength(messageSize, NULL, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNullParameters_NullBufferWithSize");
	FL_UT_CHECK(parsedDataSize == 0, "FlHttpUtNullParameters_NullBufferWithSizeOffsetIsZero");

	// No continuation context.
	parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	result = FlHttpParseRequestLength(messageSize, message, &parsedDataSize, NULL);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNullParameters_NullContext");
	FL_UT_CHECK(parsedDataSize == 0, "FlHttpUtNullParameters_NullContextOffsetIsZero");

	// Nowhere to write the parsed size to.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestLength(messageSize, message, NULL, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNullParameters_NullParsedDataSize");

	// The context was not used by any of those calls, so it still begins a new request.
	parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	result = FlHttpParseRequestLength(messageSize, message, &parsedDataSize, &parsingContinuationContext);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == messageSize, "FlHttpUtNullParameters_ContextStillUsable");
}

#endif // NDEBUG

/*
	Methods whose names only resemble CONNECT.

	A method that begins with the letters of "CONNECT", that is a beginning of them, or that differs
	from them in letter case is an ordinary method, so its framing fields frame a body. Every accepted
	message is checked for its full size, so a request that is cut off at its header section fails.

	Edited 2026-11-20: FlHttp.h used to treat a request whose method is exactly "CONNECT" as a
	CONNECT request that carries no message body, and these checks made sure that no other method was
	treated so. The method takes no part in framing any more, so a CONNECT request frames a body like
	these requests do, and the checks remain to show that a method name never changes the framing.
*/
static void FlHttpUtConnectMethodNames(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// A longer name, a shorter name and a name with something in front of it.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECTX example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtConnectMethodNames_LongerName");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNEC example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtConnectMethodNames_ShorterName");
	FlHttpUtExpectCompleteText(testCount, failCount, "XCONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtConnectMethodNames_PrefixedName");

	// The name in another letter case, wherever the letter that differs is.
	FlHttpUtExpectCompleteText(testCount, failCount, "Connect example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtConnectMethodNames_CapitalizedName");
	FlHttpUtExpectCompleteText(testCount, failCount, "cONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtConnectMethodNames_FirstLetterLowerCase");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECt example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", "FlHttpUtConnectMethodNames_LastLetterLowerCase");

	// A chunked body is framed for them as well.
	// Edited 2026-11-20: a CONNECT request with the same field used to be rejected, and is now framed
	// the same way.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECTX example.org:443 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtConnectMethodNames_LongerNameWithChunkedBody");
	FlHttpUtExpectCompleteText(testCount, failCount, "Connect example.org:443 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtConnectMethodNames_CapitalizedNameWithChunkedBody");

	// The body is waited for.
	// Edited 2026-11-20: a CONNECT request with the same field used to be rejected, and now waits for
	// its body the same way.
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECTX example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHEL", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtConnectMethodNames_LongerNameWaitsForBody");
}

/*
	The number of digits of a Content-Length field value.

	FlHttp.h limits the value of the field and not the number of digits it is written with, unlike
	a chunk size, which has at most FL_HTTP_MAX_CHUNK_SIZE_DIGITS digits. A value written with leading
	zeros is therefore the same length however many zeros there are, and the limit on the value is
	still applied to the digits behind them.
*/
static void FlHttpUtContentLengthDigitCount(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The largest accepted value has twenty digits, so twenty one digits and thirty digits are both
	// more digits than any accepted value needs.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 000000000000000000005\r\n\r\nHELLO", "FlHttpUtContentLengthDigitCount_TwentyOneDigits");
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 000000000000000000000000000005\r\n\r\nHELLO", "FlHttpUtContentLengthDigitCount_ThirtyDigits");

	// The request ends where the value says, and what follows it is the next request.
	{
		static const char request[] = "POST / HTTP/1.1\r\nContent-Length: 000000000000000000000000000005\r\n\r\nHELLO";
		static const char message[] = "POST / HTTP/1.1\r\nContent-Length: 000000000000000000000000000005\r\n\r\nHELLOGET /next HTTP/1.1\r\n\r\n";
		FlHttpUtExpectSuccess(testCount, failCount, sizeof(message) - 1, message, sizeof(request) - 1, "FlHttpUtContentLengthDigitCount_ThirtyDigitsThenNextRequest");
	}

	// Zero is zero with any number of digits, on a request of any method.
	// Edited 2026-11-20: this comment used to say that a zero value is what lets a CONNECT request
	// carry the field. A CONNECT request is framed like any other request now, so a value other than
	// zero is accepted on it as well.
	FlHttpUtExpectCompleteText(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 000000000000000000000000000000\r\n\r\n", "FlHttpUtContentLengthDigitCount_ThirtyDigitZero");
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 000000000000000000000000000000\r\n\r\n", "FlHttpUtContentLengthDigitCount_ThirtyDigitZeroOnConnect");

	// The limit on the value does not move with the zeros. The largest accepted value is still
	// accepted behind them, as a body that can never be received in full, and the value after it is
	// still rejected.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 000000000018446744073709551609\r\n\r\nHELLO", FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtContentLengthDigitCount_LargestValueBehindZeros");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nContent-Length: 000000000018446744073709551610\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtContentLengthDigitCount_PastLargestValueBehindZeros");
}

// Returns a non-zero value when the byte is a token character of RFC 9110, which is what a field
// name is made of: a letter, a digit or one of the characters "!#$%&'*+-.^_`|~".
static int FlHttpUtIsTokenByte(_In_ uint8_t byteValue)
{
	static const char tokenSpecialCharacters[] = "!#$%&'*+-.^_`|~";
	if ((byteValue >= '0' && byteValue <= '9') || (byteValue >= 'A' && byteValue <= 'Z') || (byteValue >= 'a' && byteValue <= 'z'))
	{
		return 1;
	}
	return memchr(tokenSpecialCharacters, (int)byteValue, sizeof(tokenSpecialCharacters) - 1) != NULL;
}

/*
	The bytes of a field name.

	FlHttp.h makes a field name one or more token characters, and a line whose field name is not a
	token ambiguous. Every byte value is swept through the first position of a field name, through a
	position inside it and through its last position, in the header section and in the trailer
	section, and the request must be accepted exactly when the byte is a token character.

	The colon is the one byte that is not a token character and is still accepted after the first
	position, because it ends the name there: A:B: v is the field A with the value B: v.
*/
static void FlHttpUtFieldNameBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint8_t rejectedBytes[FL_HTTP_UT_BYTE_VALUE_COUNT];
	size_t rejectedByteCount = 0;
	for (size_t byteValue = 0; byteValue != FL_HTTP_UT_BYTE_VALUE_COUNT; ++byteValue)
	{
		if (!FlHttpUtIsTokenByte((uint8_t)byteValue) && byteValue != ':')
		{
			rejectedBytes[rejectedByteCount] = (uint8_t)byteValue;
			++rejectedByteCount;
		}
	}

	// A position inside the name and the last position of it. The header field is followed by a
	// Content-Length field, so an accepted request is also framed to the end of its body.
	FlHttpUtCheckByteSweep(testCount, failCount, "POST / HTTP/1.1\r\nA", "B: v\r\nContent-Length: 1\r\n\r\nz", rejectedByteCount, rejectedBytes, "FlHttpUtFieldNameBytes_InsideHeaderFieldName");
	FlHttpUtCheckByteSweep(testCount, failCount, "POST / HTTP/1.1\r\nAB", ": v\r\nContent-Length: 1\r\n\r\nz", rejectedByteCount, rejectedBytes, "FlHttpUtFieldNameBytes_EndOfHeaderFieldName");
	FlHttpUtCheckByteSweep(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nA", "B: v\r\n\r\n", rejectedByteCount, rejectedBytes, "FlHttpUtFieldNameBytes_InsideTrailerFieldName");
	FlHttpUtCheckByteSweep(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nAB", ": v\r\n\r\n", rejectedByteCount, rejectedBytes, "FlHttpUtFieldNameBytes_EndOfTrailerFieldName");

	// The first position of the name of the first field line of the header section. A colon there
	// leaves the name empty, and a space or a horizontal tab makes the line a fold with no field
	// line to continue, so only token characters are accepted. A line feed is not swept, because
	// there it is the empty line that ends the header section, and the request is complete before
	// the field line.
	{
		size_t incorrectByteCount = 0;
		size_t firstIncorrectByte = FL_HTTP_UT_NO_FAILING_ITERATION;
		for (size_t byteValue = 0; byteValue != FL_HTTP_UT_BYTE_VALUE_COUNT; ++byteValue)
		{
			if (byteValue == '\n')
			{
				continue;
			}

			HRESULT expectedResult = FlHttpUtIsTokenByte((uint8_t)byteValue) ? FL_HTTP_UT_RESULT_SUCCESS : FL_HTTP_UT_RESULT_INVALID_DATA;
			if (!FlHttpUtIsSweptByteResultCorrect("POST / HTTP/1.1\r\n", (uint8_t)byteValue, "B: v\r\nContent-Length: 1\r\n\r\nz", expectedResult))
			{
				if (firstIncorrectByte == FL_HTTP_UT_NO_FAILING_ITERATION)
				{
					firstIncorrectByte = byteValue;
				}
				++incorrectByteCount;
			}
		}

		if (firstIncorrectByte != FL_HTTP_UT_NO_FAILING_ITERATION)
		{
			printf("FAIL [FlHttpUtFieldNameBytes_StartOfHeaderFieldName]: %zu byte values answered wrong, the first of them 0x%02X\n", incorrectByteCount, (unsigned int)firstIncorrectByte);
		}
		FL_UT_CHECK(incorrectByteCount == 0, "FlHttpUtFieldNameBytes_StartOfHeaderFieldName");
	}
}

/*
	A carriage return that is not followed by a line feed is rejected as soon as the byte after it
	has been received.

	FlHttp.h does not let such a request wait for the line feed that would end its line. Every
	message here ends right after the byte that follows the carriage return, with the line it is on
	still unterminated, so a parser that only looks for a bare carriage return once a line is
	complete reports these as incomplete.
*/
static void FlHttpUtEarlyBareCarriageReturn(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Before the request line, where a carriage return may also begin the terminator of an empty
	// line, and in the request line.
	FlHttpUtExpectTextResult(testCount, failCount, "\rG", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_FirstByteOfRequest");
	FlHttpUtExpectTextResult(testCount, failCount, "\r\r", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_FollowedByCarriageReturn");
	FlHttpUtExpectTextResult(testCount, failCount, "\r\n\rG", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_AfterEmptyLine");
	FlHttpUtExpectTextResult(testCount, failCount, "GET /a\rb", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_InsideRequestTarget");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\rH", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_AfterRequestLine");

	// The same request with its terminators in place is still rejected, so the early answer is the
	// final one.
	FlHttpUtExpectTextResult(testCount, failCount, "\rGET / HTTP/1.1\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_FirstByteOfCompleteRequest");

	// In the header section: in a field value, in a continuation line, and where a field line or the
	// empty line that ends the section would begin.
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nA: b\rc", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_InsideHeaderFieldValue");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n c\rd", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_InsideContinuationLine");
	FlHttpUtExpectTextResult(testCount, failCount, "GET / HTTP/1.1\r\nA: b\r\n\rC", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_BeforeHeaderFieldLine");

	// On a chunk size line, after the size and inside the chunk extensions, and after chunk data.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\rH", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_AfterChunkSize");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;a\rb", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_InsideChunkExtension");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\rX", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_AfterChunkData");

	// In the trailer section.
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\nX: a\rb", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_InsideTrailerFieldValue");
	FlHttpUtExpectTextResult(testCount, failCount, "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\rX", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEarlyBareCarriageReturn_BeforeTrailerFieldLine");

	// A carriage return as the last received byte is incomplete, and the next call, which brings the
	// byte after it, is the one that rejects the request.
	{
		static const char message[] = "GET / HTTP/1.1\r\nHost: a\rb";
		size_t carriageReturnEndOffset = sizeof(message) - 2;

		FlHttpParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpParseRequestLength(carriageReturnEndOffset, message, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtEarlyBareCarriageReturn_ContinuedTrailingCarriageReturn");

		parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		result = FlHttpParseRequestLength(carriageReturnEndOffset + 1, message, &parsedDataSize, &parsingContinuationContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0, "FlHttpUtEarlyBareCarriageReturn_ContinuedByteAfterCarriageReturn");
	}
}

/*
	Properties of a continued parsing operation that FlHttp.h states and that follow from all state
	of the operation living in the continuation context of the caller.

	The requests are a request without a message body that begins with an empty line and has a
	folded field, a request with a Content-Length body, and a request with a chunked body, chunk
	extensions and a trailer section. Between them they stop a continued parsing operation in every
	state of the parser.
*/
static void FlHttpUtContinuationProperties(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const requests[FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT] =
	{
		"\r\nGET /index.html HTTP/1.1\r\nHost: example.org\r\nAccept: text/html,\r\n */*\r\n\r\n",
		"POST /upload HTTP/1.0\r\nHost: example.org\r\nContent-Length: 11\r\n\r\nHELLO WORLD",
		"POST /upload HTTP/1.1\r\nTransfer-Encoding: gzip, chunked\r\n\r\n5;e=\"a;b\"\r\nHELLO\r\n6\r\n WORLD\r\n0\r\nX-Checksum: 1\r\n\r\n"
	};
	static const char* const parsedBytesTestNames[FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT] =
	{
		"FlHttpUtContinuationProperties_ParsedBytesNotExaminedWithoutBody",
		"FlHttpUtContinuationProperties_ParsedBytesNotExaminedContentLengthBody",
		"FlHttpUtContinuationProperties_ParsedBytesNotExaminedChunkedBody"
	};
	static const char* const interleavedTestNames[FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT] =
	{
		"FlHttpUtContinuationProperties_InterleavedWithoutBody",
		"FlHttpUtContinuationProperties_InterleavedContentLengthBody",
		"FlHttpUtContinuationProperties_InterleavedChunkedBody"
	};
	static const char* const repeatedCallTestNames[FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT] =
	{
		"FlHttpUtContinuationProperties_RepeatedCallWithoutBody",
		"FlHttpUtContinuationProperties_RepeatedCallContentLengthBody",
		"FlHttpUtContinuationProperties_RepeatedCallChunkedBody"
	};

	// A carriage return is what the bytes the parser has parsed are overwritten with, because it is
	// rejected anywhere a line is examined unless a line feed follows it.
	static const uint8_t overwritingByte = '\r';

	size_t requestSizes[FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT];
	size_t longestRequestSize = 0;
	for (size_t i = 0; i != FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT; ++i)
	{
		requestSizes[i] = strlen(requests[i]);
		if (requestSizes[i] > longestRequestSize)
		{
			longestRequestSize = requestSizes[i];
		}
	}
	FL_UT_CHECK(longestRequestSize <= FL_HTTP_UT_CONTINUATION_PROPERTY_BUFFER_SIZE, "FlHttpUtContinuationProperties_RequestsFitInBuffer");
	if (longestRequestSize > FL_HTTP_UT_CONTINUATION_PROPERTY_BUFFER_SIZE)
	{
		return;
	}

	// The function continues from where it stopped and does not examine the bytes it has already
	// parsed. Whatever size of a prefix the first call is given, the bytes it reports as consumed
	// can be overwritten before the second call without changing where the request ends. The test
	// breaks the requirement that the buffer keeps its bytes on purpose, for exactly the bytes that
	// FlHttp.h says are not examined again.
	for (size_t i = 0; i != FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT; ++i)
	{
		size_t incorrectPrefixCount = 0;
		size_t firstIncorrectPrefixSize = FL_HTTP_UT_NO_FAILING_ITERATION;
		for (size_t prefixSize = 1; prefixSize != requestSizes[i]; ++prefixSize)
		{
			uint8_t buffer[FL_HTTP_UT_CONTINUATION_PROPERTY_BUFFER_SIZE];
			memcpy(buffer, requests[i], requestSizes[i]);

			FlHttpParsingContinuationContext parsingContinuationContext;
			memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
			size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT result = FlHttpParseRequestLength(prefixSize, buffer, &parsedDataSize, &parsingContinuationContext);
			int isCorrect = result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize <= prefixSize;
			if (isCorrect)
			{
				memset(buffer, overwritingByte, parsedDataSize);
				parsedDataSize = FL_HTTP_UT_POISON_SIZE;
				result = FlHttpParseRequestLength(requestSizes[i], buffer, &parsedDataSize, &parsingContinuationContext);
				isCorrect = result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == requestSizes[i];
			}

			if (!isCorrect)
			{
				if (firstIncorrectPrefixSize == FL_HTTP_UT_NO_FAILING_ITERATION)
				{
					firstIncorrectPrefixSize = prefixSize;
				}
				++incorrectPrefixCount;
			}
		}

		if (firstIncorrectPrefixSize != FL_HTTP_UT_NO_FAILING_ITERATION)
		{
			printf("FAIL [%s]: %zu prefix sizes answered wrong, the first of them %zu\n", parsedBytesTestNames[i], incorrectPrefixCount, firstIncorrectPrefixSize);
		}
		FL_UT_CHECK(incorrectPrefixCount == 0, parsedBytesTestNames[i]);
	}

	// Any number of connections may be parsed at the same time. The requests are parsed one byte at
	// a time, each with a continuation context of its own, and every call for one request is
	// followed by a call for each of the others before the next byte of that request is given.
	{
		FlHttpParsingContinuationContext parsingContinuationContexts[FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT];
		memset(parsingContinuationContexts, 0, sizeof(parsingContinuationContexts));
		int isOperationOver[FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT] = { 0 };
		int isOperationCorrect[FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT] = { 0 };

		for (size_t givenSize = 1; givenSize <= longestRequestSize; ++givenSize)
		{
			for (size_t i = 0; i != FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT; ++i)
			{
				// An operation is over when its request is complete or when a call answered wrong,
				// because its continuation context is undefined from then on.
				if (isOperationOver[i])
				{
					continue;
				}

				size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
				HRESULT result = FlHttpParseRequestLength(givenSize, requests[i], &parsedDataSize, &parsingContinuationContexts[i]);
				if (givenSize == requestSizes[i])
				{
					isOperationCorrect[i] = result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == requestSizes[i];
					isOperationOver[i] = 1;
				}
				else if (result != FL_HTTP_UT_RESULT_MORE_DATA || parsedDataSize > givenSize)
				{
					isOperationOver[i] = 1;
				}
			}
		}

		for (size_t i = 0; i != FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT; ++i)
		{
			FL_UT_CHECK(isOperationCorrect[i], interleavedTestNames[i]);
		}
	}

	// The size of the buffer must not shrink between the calls of one operation, but it does not
	// have to grow. A call that brings no new data gives the same answer as the call before it and
	// leaves the operation where it was, so the request is still framed to its exact size.
	for (size_t i = 0; i != FL_HTTP_UT_CONTINUATION_PROPERTY_REQUEST_COUNT; ++i)
	{
		FlHttpParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));

		size_t failingGivenSize = FL_HTTP_UT_NO_FAILING_ITERATION;
		for (size_t givenSize = 1; givenSize != requestSizes[i]; ++givenSize)
		{
			size_t firstParsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT firstResult = FlHttpParseRequestLength(givenSize, requests[i], &firstParsedDataSize, &parsingContinuationContext);

			size_t repeatedParsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT repeatedResult = FL_HTTP_UT_RESULT_INVALID_DATA;
			if (firstResult == FL_HTTP_UT_RESULT_MORE_DATA)
			{
				repeatedResult = FlHttpParseRequestLength(givenSize, requests[i], &repeatedParsedDataSize, &parsingContinuationContext);
			}

			if (firstResult != FL_HTTP_UT_RESULT_MORE_DATA || repeatedResult != FL_HTTP_UT_RESULT_MORE_DATA || firstParsedDataSize > givenSize || repeatedParsedDataSize != firstParsedDataSize)
			{
				failingGivenSize = givenSize;
				break;
			}
		}

		int isCorrect = failingGivenSize == FL_HTTP_UT_NO_FAILING_ITERATION;
		if (isCorrect)
		{
			size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT result = FlHttpParseRequestLength(requestSizes[i], requests[i], &parsedDataSize, &parsingContinuationContext);
			isCorrect = result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == requestSizes[i];
		}
		else
		{
			printf("FAIL [%s]: %zu of %zu bytes given\n", repeatedCallTestNames[i], failingGivenSize, requestSizes[i]);
		}
		FL_UT_CHECK(isCorrect, repeatedCallTestNames[i]);
	}
}



// ---------------------------------------------------------------------------
// Test helpers of FlHttpParseRequestHeader
// ---------------------------------------------------------------------------

// A request and the text of the parsed request that FlHttpParseRequestHeader must produce for it, as
// FlHttpUtFormatParsedRequest writes it.
typedef struct
{
	const char* requestText;
	const char* expectedText;
	const char* testName;
} FlHttpUtParsedHeaderExpectation;

// A request header, the data that follows it in the buffer, and the text of the parsed request that
// FlHttpParseRequestHeader must produce for the header.
typedef struct
{
	const char* headerText;
	const char* followingText;
	const char* expectedText;
	const char* testName;
} FlHttpUtHeaderWithFollowingData;

// A request and the name of the check made with it.
typedef struct
{
	const char* requestText;
	const char* testName;
} FlHttpUtNamedRequest;

// Parses the request header of a message with a continuation context that has been filled with zero
// bytes, which is the single call form of the header parsing operation.
static HRESULT FlHttpUtParseHeaderOnce(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _Out_ size_t* parsedDataSize, _In_ size_t parsedRequestBufferSize, _Out_writes_bytes_to_opt_(parsedRequestBufferSize, *parsedRequestSize) FlHttpParsedRequest* parsedRequestBuffer, _Out_ size_t* parsedRequestSize)
{
	FlHttpRequestHeaderParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	*parsedRequestSize = FL_HTTP_UT_POISON_SIZE;
	return FlHttpParseRequestHeader(requestDataSize, requestData, parsedDataSize, &parsingContinuationContext, parsedRequestBufferSize, parsedRequestBuffer, parsedRequestSize);
}

/*
	Parses the request header of a message by feeding it to the parser in increments of at most
	incrementSize bytes, carrying one continuation context from call to call, and returns the result
	of the last call.

	Every call before the last one must report that more data is required, must report a consumed size
	that does not exceed the data given to it, and must report a parsed request size of zero, because
	nothing is parsed into the buffer before the header section is complete. Every departure from that
	is counted into incorrectStepCount.
*/
static HRESULT FlHttpUtParseHeaderIncrementally(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t incrementSize, _Out_ size_t* parsedDataSize, _In_ size_t parsedRequestBufferSize, _Out_writes_bytes_to_opt_(parsedRequestBufferSize, *parsedRequestSize) FlHttpParsedRequest* parsedRequestBuffer, _Out_ size_t* parsedRequestSize, _Inout_ size_t* incorrectStepCount)
{
	FlHttpRequestHeaderParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));

	size_t availableSize = 0;
	for (;;)
	{
		size_t remainingSize = requestDataSize - availableSize;
		availableSize += (remainingSize < incrementSize) ? remainingSize : incrementSize;

		*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		*parsedRequestSize = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpParseRequestHeader(availableSize, requestData, parsedDataSize, &parsingContinuationContext, parsedRequestBufferSize, parsedRequestBuffer, parsedRequestSize);
		if (*parsedDataSize > availableSize)
		{
			++(*incorrectStepCount);
		}
		if (result != FL_HTTP_UT_RESULT_MORE_DATA || availableSize == requestDataSize)
		{
			return result;
		}
		if (*parsedRequestSize != 0)
		{
			++(*incorrectStepCount);
		}
	}
}

// Returns a non-zero value when every one of the size bytes is the given value.
static int FlHttpUtIsFilledWith(_In_ size_t size, _In_reads_bytes_(size) const void* bytes, _In_ uint8_t value)
{
	for (size_t i = 0; i != size; ++i)
	{
		if (((const uint8_t*)bytes)[i] != value)
		{
			return 0;
		}
	}
	return 1;
}

// Returns a non-zero value when the rangeSize bytes at rangeBegin lie inside the bufferSize bytes at
// bufferBegin. The addresses are compared as integers, so a range anywhere else is rejected instead
// of being read.
static int FlHttpUtIsRangeInside(_In_ const void* bufferBegin, _In_ size_t bufferSize, _In_opt_ const void* rangeBegin, _In_ size_t rangeSize)
{
	uintptr_t bufferAddress = (uintptr_t)bufferBegin;
	uintptr_t rangeAddress = (uintptr_t)rangeBegin;
	if (rangeAddress < bufferAddress || (size_t)(rangeAddress - bufferAddress) > bufferSize)
	{
		return 0;
	}
	return rangeSize <= bufferSize - (size_t)(rangeAddress - bufferAddress);
}

// Returns a non-zero value when a string of a parsed request lies inside the parsed request together
// with its terminating null character, and that character is where the length of the string says.
static int FlHttpUtIsParsedStringValid(_In_ const void* bufferBegin, _In_ size_t bufferSize, _In_ size_t stringLength, _In_opt_ const char* string)
{
	if (stringLength >= bufferSize || !FlHttpUtIsRangeInside(bufferBegin, bufferSize, string, stringLength + 1))
	{
		return 0;
	}
	return string[stringLength] == 0;
}

// Returns a non-zero value when two byte strings are equal without regard to ASCII letter case.
static int FlHttpUtIsEqualIgnoringAsciiCase(_In_ size_t firstSize, _In_reads_bytes_(firstSize) const char* first, _In_ size_t secondSize, _In_reads_bytes_(secondSize) const char* second)
{
	if (firstSize != secondSize)
	{
		return 0;
	}
	for (size_t i = 0; i != firstSize; ++i)
	{
		uint8_t firstCharacter = (uint8_t)first[i];
		uint8_t secondCharacter = (uint8_t)second[i];
		firstCharacter = (firstCharacter >= 'A' && firstCharacter <= 'Z') ? (uint8_t)(firstCharacter + ('a' - 'A')) : firstCharacter;
		secondCharacter = (secondCharacter >= 'A' && secondCharacter <= 'Z') ? (uint8_t)(secondCharacter + ('a' - 'A')) : secondCharacter;
		if (firstCharacter != secondCharacter)
		{
			return 0;
		}
	}
	return 1;
}

/*
	Returns a non-zero value when a parsed request that FlHttpParseRequestHeader wrote has the form that
	FlHttp.h documents.

	Everything the parsed request refers to must lie inside its first parsedRequestSize bytes, which
	is also what shows that none of its pointers points into the request data. Every string must have
	its terminating null character where its length says, every value record must be aligned, there
	must be at most FL_HTTP_MAX_HEADER_COUNT names and at least one value for every name, and no two
	names may be equal without regard to ASCII letter case. Every range is checked before anything
	inside it is read, so a malformed parsed request fails the check instead of making it read
	outside the buffer.
*/
static int FlHttpUtIsParsedRequestWellFormed(_In_ size_t parsedRequestSize, _In_reads_bytes_(parsedRequestSize) const FlHttpParsedRequest* parsedRequest)
{
	if (parsedRequestSize < offsetof(FlHttpParsedRequest, headerTable) || parsedRequestSize > FL_HTTP_MAX_PARSED_REQUEST_SIZE)
	{
		return 0;
	}
	if (!FlHttpUtIsParsedStringValid(parsedRequest, parsedRequestSize, parsedRequest->methodLength, parsedRequest->method) ||
		!FlHttpUtIsParsedStringValid(parsedRequest, parsedRequestSize, parsedRequest->urlLength, parsedRequest->url) ||
		parsedRequest->headerCount > FL_HTTP_MAX_HEADER_COUNT ||
		!FlHttpUtIsRangeInside(parsedRequest, parsedRequestSize, parsedRequest->headerTable, parsedRequest->headerCount * sizeof(FlHttpParsedRequestHeader)))
	{
		return 0;
	}

	for (size_t n = parsedRequest->headerCount, i = 0; i < n; i++)
	{
		const FlHttpParsedRequestHeader* header = &parsedRequest->headerTable[i];
		if (header->nameLength == 0 ||
			!FlHttpUtIsParsedStringValid(parsedRequest, parsedRequestSize, header->nameLength, header->name) ||
			header->valueCount == 0 ||
			header->valueCount > FL_HTTP_MAX_FIELD_LINE_COUNT ||
			((uintptr_t)header->valueTable % sizeof(size_t)) != 0 ||
			!FlHttpUtIsRangeInside(parsedRequest, parsedRequestSize, header->valueTable, header->valueCount * sizeof(FlHttpParsedRequestHeaderValue*)))
		{
			return 0;
		}

		for (size_t j = 0; j != i; ++j)
		{
			if (FlHttpUtIsEqualIgnoringAsciiCase(parsedRequest->headerTable[j].nameLength, parsedRequest->headerTable[j].name, header->nameLength, header->name))
			{
				return 0;
			}
		}

		for (size_t valueIndex = 0; valueIndex != header->valueCount; ++valueIndex)
		{
			const FlHttpParsedRequestHeaderValue* value = header->valueTable[valueIndex];
			if (((uintptr_t)value % sizeof(size_t)) != 0 ||
				!FlHttpUtIsRangeInside(parsedRequest, parsedRequestSize, value, offsetof(FlHttpParsedRequestHeaderValue, value)) ||
				!FlHttpUtIsParsedStringValid(parsedRequest, parsedRequestSize, value->valueLength, value->value))
			{
				return 0;
			}
		}
	}
	return 1;
}

// Appends bytes to the text of a parsed request and keeps the text null terminated. Returns zero when
// the bytes and the terminating null character do not fit.
static int FlHttpUtAppendText(_Inout_ size_t* textLength, _In_ size_t textBufferSize, _Inout_updates_(textBufferSize) char* textBuffer, _In_ size_t size, _In_reads_bytes_(size) const void* bytes)
{
	if (size >= textBufferSize - *textLength)
	{
		return 0;
	}
	memcpy(textBuffer + *textLength, bytes, size);
	*textLength += size;
	textBuffer[*textLength] = 0;
	return 1;
}

/*
	Writes a parsed request as text, so that a case can compare it with the text it expects.

	The text is the method, a space and the request target on the first line, followed by one line for
	every field name: the name, and then every value of the name in brackets, such as "Host[a][b]". The
	bytes are copied as they are, so the text holds every null byte of the parsed request, and its
	length is written to textLength. Returns zero when the text does not fit in the buffer.
*/
static int FlHttpUtFormatParsedRequest(_In_ const FlHttpParsedRequest* parsedRequest, _In_ size_t textBufferSize, _Out_writes_(textBufferSize) char* textBuffer, _Out_ size_t* textLength)
{
	*textLength = 0;
	if (textBufferSize == 0)
	{
		return 0;
	}
	textBuffer[0] = 0;

	if (!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, parsedRequest->methodLength, parsedRequest->method) ||
		!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, " ") ||
		!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, parsedRequest->urlLength, parsedRequest->url) ||
		!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "\n"))
	{
		return 0;
	}

	for (size_t n = parsedRequest->headerCount, i = 0; i < n; i++)
	{
		const FlHttpParsedRequestHeader* header = &parsedRequest->headerTable[i];
		if (!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, header->nameLength, header->name))
		{
			return 0;
		}
		for (size_t valueIndex = 0; valueIndex != header->valueCount; ++valueIndex)
		{
			const FlHttpParsedRequestHeaderValue* value = header->valueTable[valueIndex];
			if (!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "[") ||
				!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, value->valueLength, value->value) ||
				!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "]"))
			{
				return 0;
			}
		}
		if (!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "\n"))
		{
			return 0;
		}
	}
	return 1;
}

/*
	Parses the request header of a message in one call and checks that it is accepted with the expected
	header size, that the parsed request is well formed, and that its text is the expected text.

	parsedRequestBuffer must have room for FL_HTTP_MAX_PARSED_REQUEST_SIZE bytes.
*/
static void FlHttpUtExpectParsedHeader(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_REQUEST_SIZE) FlHttpParsedRequest* parsedRequestBuffer, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t expectedHeaderSize, _In_z_ const char* expectedText, _In_z_ const char* testName)
{
	char text[FL_HTTP_UT_FORMATTED_REQUEST_SIZE];
	size_t textLength = 0;
	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result = FlHttpUtParseHeaderOnce(requestDataSize, requestData, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequestBuffer, &parsedRequestSize);

	int isCorrect = result == FL_HTTP_UT_RESULT_SUCCESS &&
		parsedDataSize == expectedHeaderSize &&
		FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequestBuffer) &&
		FlHttpUtFormatParsedRequest(parsedRequestBuffer, sizeof(text), text, &textLength) &&
		textLength == strlen(expectedText) &&
		memcmp(text, expectedText, textLength) == 0;

	++(*testCount);
	if (!isCorrect)
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX header size %zu, expected header size %zu\n", testName, (unsigned long)result, parsedDataSize, expectedHeaderSize);
	}
}

// Checks every entry of a table of request headers that are nothing but a request line and a header
// section, as FlHttpUtExpectParsedHeader checks one message.
static void FlHttpUtExpectParsedHeaderTable(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_REQUEST_SIZE) FlHttpParsedRequest* parsedRequestBuffer, _In_ size_t expectationCount, _In_reads_(expectationCount) const FlHttpUtParsedHeaderExpectation* expectations)
{
	for (size_t i = 0; i != expectationCount; ++i)
	{
		size_t requestSize = strlen(expectations[i].requestText);
		FlHttpUtExpectParsedHeader(testCount, failCount, parsedRequestBuffer, requestSize, expectations[i].requestText, requestSize, expectations[i].expectedText, expectations[i].testName);
	}
}

/*
	Parses one message with both parsers and returns a non-zero value when their results agree in the
	way FlHttp.h requires, because the header parser applies the rules of the length parser up to the
	end of the header section:

		- A rejected header section is a rejected request.
		- An incomplete header section is an incomplete request, consumed to the same offset.
		- An accepted header section ends where the length parser finds nothing wrong with the request:
		  the header section alone is either a whole request or the beginning of one that waits for its
		  message body, and the request in the whole data does not end before the header section does.

	An accepted header section must also give a well formed parsed request. headerResult receives the
	result of the header parser. parsedRequestBuffer must have room for
	FL_HTTP_MAX_PARSED_REQUEST_SIZE bytes.
*/
static int FlHttpUtIsHeaderResultConsistent(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_REQUEST_SIZE) FlHttpParsedRequest* parsedRequestBuffer, _Out_ HRESULT* headerResult)
{
	size_t requestSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT requestResult = FlHttpUtParseOnce(requestDataSize, requestData, &requestSize);

	size_t headerSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result = FlHttpUtParseHeaderOnce(requestDataSize, requestData, &headerSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequestBuffer, &parsedRequestSize);
	*headerResult = result;

	if (result == FL_HTTP_UT_RESULT_INVALID_DATA)
	{
		return headerSize == 0 && parsedRequestSize == 0 && requestResult == FL_HTTP_UT_RESULT_INVALID_DATA;
	}
	if (result == FL_HTTP_UT_RESULT_MORE_DATA)
	{
		return parsedRequestSize == 0 && requestResult == FL_HTTP_UT_RESULT_MORE_DATA && headerSize == requestSize;
	}
	if (result != FL_HTTP_UT_RESULT_SUCCESS)
	{
		return 0;
	}

	if (headerSize == 0 || headerSize > requestDataSize || !FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequestBuffer))
	{
		return 0;
	}
	if ((requestResult == FL_HTTP_UT_RESULT_SUCCESS || requestResult == FL_HTTP_UT_RESULT_MORE_DATA) && requestSize < headerSize)
	{
		return 0;
	}

	size_t prefixSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT prefixResult = FlHttpUtParseOnce(headerSize, requestData, &prefixSize);
	return (prefixResult == FL_HTTP_UT_RESULT_SUCCESS && prefixSize == headerSize) || prefixResult == FL_HTTP_UT_RESULT_MORE_DATA;
}

// Appends a field line "Hddd: v" whose name is the given letter followed by the three decimal digits
// of nameIndex, so that every index below 1000 gives a different name.
static size_t FlHttpUtAppendNumberedFieldLine(_Inout_updates_bytes_(FL_HTTP_UT_BUILD_BUFFER_SIZE) char* buffer, _In_ size_t offset, _In_ char firstLetter, _In_ size_t nameIndex)
{
	static const char fieldLineEnd[] = ": v\r\n";
	buffer[offset] = firstLetter;
	buffer[offset + 1] = (char)('0' + ((nameIndex / (FL_HTTP_UT_DECIMAL_BASE * FL_HTTP_UT_DECIMAL_BASE)) % FL_HTTP_UT_DECIMAL_BASE));
	buffer[offset + 2] = (char)('0' + ((nameIndex / FL_HTTP_UT_DECIMAL_BASE) % FL_HTTP_UT_DECIMAL_BASE));
	buffer[offset + 3] = (char)('0' + (nameIndex % FL_HTTP_UT_DECIMAL_BASE));
	memcpy(buffer + offset + 4, fieldLineEnd, sizeof(fieldLineEnd) - 1);
	return offset + FL_HTTP_UT_NUMBERED_FIELD_LINE_SIZE;
}

// ---------------------------------------------------------------------------
// Test cases of FlHttpParseRequestHeader
// ---------------------------------------------------------------------------

/*
	The smallest request is parsed into its request line and no field names.

	FlHttp.h states that the parsed request holds the method and the request target with their lengths
	and terminating null characters, and that headerCount is zero for a request without field lines.
*/
static void FlHttpUtHeaderMinimalRequest(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char request[] = "GET / HTTP/1.1\r\n\r\n";
	static const char expectedMethod[] = "GET";
	static const char expectedTarget[] = "/";

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtHeaderMinimalRequest_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result = FlHttpUtParseHeaderOnce(sizeof(request) - 1, request, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	int isWellFormed = result == FL_HTTP_UT_RESULT_SUCCESS && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequest);

	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == sizeof(request) - 1, "FlHttpUtHeaderMinimalRequest_HeaderSize");
	FL_UT_CHECK(isWellFormed, "FlHttpUtHeaderMinimalRequest_WellFormed");
	FL_UT_CHECK(isWellFormed && parsedRequest->methodLength == sizeof(expectedMethod) - 1 && memcmp(parsedRequest->method, expectedMethod, sizeof(expectedMethod)) == 0, "FlHttpUtHeaderMinimalRequest_Method");
	FL_UT_CHECK(isWellFormed && parsedRequest->urlLength == sizeof(expectedTarget) - 1 && memcmp(parsedRequest->url, expectedTarget, sizeof(expectedTarget)) == 0, "FlHttpUtHeaderMinimalRequest_Target");
	FL_UT_CHECK(isWellFormed && parsedRequest->headerCount == 0, "FlHttpUtHeaderMinimalRequest_NoFieldNames");

	free(parsedRequest);
}

/*
	An empty buffer, and the call sequence that begins with one.

	FlHttp.h states that an empty buffer is reported as incomplete, because the request has not arrived
	yet. That is what a caller has when it calls the parser for the next request as soon as the previous
	request of a connection has ended, as the usage pattern does. Nothing is written to the buffer of the
	parsed request, a size query is incomplete as well rather than too small, and the same continuation
	context parses the request once it has arrived, with the header parser and with the length parser.
*/
static void FlHttpUtHeaderEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char request[] = "GET / HTTP/1.1\r\nHost: a\r\n\r\n";
	static const char expectedText[] = "GET /\nHost[a]\n";
	size_t requestSize = sizeof(request) - 1;

	uint8_t* buffer = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlHttpUtHeaderEmptyInput_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)buffer;

	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result;

	// An empty buffer at an address that is not read, and an empty buffer without an address.
	memset(buffer, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	result = FlHttpUtParseHeaderOnce(0, request, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderEmptyInput_ZeroSize");
	result = FlHttpUtParseHeaderOnce(0, NULL, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderEmptyInput_NullBuffer");
	FL_UT_CHECK(FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_REQUEST_SIZE, buffer, FL_HTTP_UT_POISON_BYTE), "FlHttpUtHeaderEmptyInput_NothingWritten");

	// A size query on an empty buffer has no parsed request to measure yet.
	result = FlHttpUtParseHeaderOnce(0, NULL, &parsedDataSize, 0, NULL, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderEmptyInput_SizeQuery");

	// The first call of the sequence is made before anything of the request has arrived, and the same
	// context then parses the request.
	{
		FlHttpRequestHeaderParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		result = FlHttpParseRequestHeader(0, NULL, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize == 0, "FlHttpUtHeaderEmptyInput_SequenceFirstCall");

		char text[FL_HTTP_UT_FORMATTED_REQUEST_SIZE];
		size_t textLength = 0;
		result = FlHttpParseRequestHeader(requestSize, request, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == requestSize && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequest) &&
			FlHttpUtFormatParsedRequest(parsedRequest, sizeof(text), text, &textLength) && textLength == sizeof(expectedText) - 1 && memcmp(text, expectedText, textLength) == 0, "FlHttpUtHeaderEmptyInput_SequenceCompletes");
	}

	// The length parser continues from an empty buffer the same way.
	{
		FlHttpParsingContinuationContext requestParsingContext;
		memset(&requestParsingContext, 0, sizeof(requestParsingContext));
		result = FlHttpParseRequestLength(0, NULL, &parsedDataSize, &requestParsingContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize == 0, "FlHttpUtHeaderEmptyInput_LengthParserFirstCall");
		result = FlHttpParseRequestLength(requestSize, request, &parsedDataSize, &requestParsingContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == requestSize, "FlHttpUtHeaderEmptyInput_LengthParserSequenceCompletes");
	}

	free(buffer);
}

/*
	Parsing stops at the end of the header section.

	FlHttp.h states that the size reported on success is the size of the request line and the header
	section, which is the offset of the message body, and that neither the message body nor the next
	request of a pipelined connection is examined. A message body that the length parser rejects, or
	that has not arrived at all, therefore makes no difference, and the empty lines before the request
	line are counted in the size without being part of the parsed request.
*/
static void FlHttpUtHeaderStopsAtBody(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtHeaderWithFollowingData messages[] =
	{
		{ "POST / HTTP/1.1\r\nContent-Length: 5\r\n\r\n", "HELLO", "POST /\nContent-Length[5]\n", "FlHttpUtHeaderStopsAtBody_ContentLengthBody" },
		{ "POST / HTTP/1.1\r\nContent-Length: 5\r\n\r\n", "", "POST /\nContent-Length[5]\n", "FlHttpUtHeaderStopsAtBody_BodyNotReceived" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", "5\r\nHELLO\r\n0\r\n\r\n", "POST /\nTransfer-Encoding[chunked]\n", "FlHttpUtHeaderStopsAtBody_ChunkedBody" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", "ZZ\r\n", "POST /\nTransfer-Encoding[chunked]\n", "FlHttpUtHeaderStopsAtBody_BodyRejectedByLengthParser" },
		{ "GET /a HTTP/1.1\r\nHost: a\r\n\r\n", "GET /b HTTP/1.1\r\n\r\n", "GET /a\nHost[a]\n", "FlHttpUtHeaderStopsAtBody_PipelinedRequest" },
		{ "\r\n\nGET / HTTP/1.1\r\nHost: a\r\n\r\n", "", "GET /\nHost[a]\n", "FlHttpUtHeaderStopsAtBody_LeadingEmptyLines" },
		{ "CONNECT example.org:443 HTTP/1.1\r\nHost: example.org:443\r\n\r\n", "\x16\x03\x01", "CONNECT example.org:443\nHost[example.org:443]\n", "FlHttpUtHeaderStopsAtBody_TunnelData" },
		{ "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\n", "HELLO", "CONNECT example.org:443\nContent-Length[5]\n", "FlHttpUtHeaderStopsAtBody_ConnectWithBody" }
	};

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtHeaderStopsAtBody_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	for (size_t i = 0; i != sizeof(messages) / sizeof(messages[0]); ++i)
	{
		char message[FL_HTTP_UT_MESSAGE_BUFFER_SIZE];
		size_t headerSize = strlen(messages[i].headerText);
		size_t followingSize = strlen(messages[i].followingText);
		memcpy(message, messages[i].headerText, headerSize);
		memcpy(message + headerSize, messages[i].followingText, followingSize);
		FlHttpUtExpectParsedHeader(testCount, failCount, parsedRequest, headerSize + followingSize, message, headerSize, messages[i].expectedText, messages[i].testName);
	}

	// The body that the header parser does not examine really is one that the length parser rejects.
	{
		static const char rejectedBodyMessage[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nZZ\r\n";
		FlHttpUtExpectTextResult(testCount, failCount, rejectedBodyMessage, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtHeaderStopsAtBody_LengthParserRejectsBody");
	}

	free(parsedRequest);
}

/*
	Field lines with the same name are merged into one entry.

	FlHttp.h states that field names are compared without regard to ASCII letter case, that an entry is
	spelled as the first field line of its name, that the entries are in the order of the first field
	line of each name, and that the values of an entry are kept apart in the order of their field
	lines: they are neither joined into one comma separated list nor split at the commas of a list.
*/
static void FlHttpUtHeaderMerging(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtParsedHeaderExpectation expectations[] =
	{
		{ "GET / HTTP/1.1\r\nHost: a\r\nX-A: 1\r\nhost: b\r\nx-a: 2\r\n\r\n", "GET /\nHost[a][b]\nX-A[1][2]\n", "FlHttpUtHeaderMerging_LetterCase" },
		{ "GET / HTTP/1.1\r\nx-test: 1\r\nX-TEST: 2\r\nX-Test: 3\r\n\r\n", "GET /\nx-test[1][2][3]\n", "FlHttpUtHeaderMerging_FirstSpelling" },
		{ "GET / HTTP/1.1\r\nB: 1\r\nA: 2\r\nB: 3\r\nC: 4\r\nA: 5\r\n\r\n", "GET /\nB[1][3]\nA[2][5]\nC[4]\n", "FlHttpUtHeaderMerging_OrderOfFirstLine" },
		{ "GET / HTTP/1.1\r\nAccept: a, b\r\nAccept: c\r\n\r\n", "GET /\nAccept[a, b][c]\n", "FlHttpUtHeaderMerging_ListsKeptApart" },
		{ "GET / HTTP/1.1\r\nSet-Cookie: a=1; Path=/\r\nSet-Cookie: b=2\r\n\r\n", "GET /\nSet-Cookie[a=1; Path=/][b=2]\n", "FlHttpUtHeaderMerging_RepeatableField" },
		{ "GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n", "GET /\nHost[a][b]\n", "FlHttpUtHeaderMerging_TwoHostFields" },
		{ "GET / HTTP/1.1\r\nX-A: 1\r\nX-AB: 2\r\nX-A: 3\r\nX: 4\r\n\r\n", "GET /\nX-A[1][3]\nX-AB[2]\nX[4]\n", "FlHttpUtHeaderMerging_NamePrefixes" },
		{ "GET / HTTP/1.1\r\n!#$%&'*+-.^_`|~: 1\r\n!#$%&'*+-.^_`|~: 2\r\n\r\n", "GET /\n!#$%&'*+-.^_`|~[1][2]\n", "FlHttpUtHeaderMerging_SpecialTokenCharacters" },
		{ "GET / HTTP/1.1\r\nA-z: 1\r\na-Z: 2\r\n\r\n", "GET /\nA-z[1][2]\n", "FlHttpUtHeaderMerging_MixedLetterCase" },

		// An empty value is a value like any other, so every field line with an empty value keeps its
		// own place among the values of its name, also when the value is empty only because its
		// whitespace or its fold was removed.
		{ "GET / HTTP/1.1\r\nX:\r\nX: a\r\n\r\n", "GET /\nX[][a]\n", "FlHttpUtHeaderMerging_EmptyValueFirst" },
		{ "GET / HTTP/1.1\r\nX: a\r\nx:\r\n\r\n", "GET /\nX[a][]\n", "FlHttpUtHeaderMerging_EmptyValueLast" },
		{ "GET / HTTP/1.1\r\nX:\r\nx:\r\nX:\r\n\r\n", "GET /\nX[][][]\n", "FlHttpUtHeaderMerging_OnlyEmptyValues" },
		{ "GET / HTTP/1.1\r\nX: \t\r\nX:\r\n \r\nX: a\r\n\r\n", "GET /\nX[][][a]\n", "FlHttpUtHeaderMerging_WhitespaceAndFoldEmptyValues" },
		{ "GET / HTTP/1.1\r\nX:\r\nY:\r\nx:\r\n\r\n", "GET /\nX[][]\nY[]\n", "FlHttpUtHeaderMerging_EmptyValuesOfTwoNames" }
	};

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtHeaderMerging_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}
	FlHttpUtExpectParsedHeaderTable(testCount, failCount, parsedRequest, sizeof(expectations) / sizeof(expectations[0]), expectations);
	free(parsedRequest);
}

/*
	The whitespace of field values and obsolete line foldings.

	FlHttp.h states that the whitespace before and after a field value is removed, and that every
	obsolete line folding inside a value is replaced, together with the whitespace around it, by a
	single space. Whitespace inside a value that is not next to a fold is kept, and so is every byte
	that is not a space or a horizontal tab.
*/
static void FlHttpUtHeaderValueNormalization(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtParsedHeaderExpectation expectations[] =
	{
		{ "GET / HTTP/1.1\r\nX:   a b  \t\r\n\r\n", "GET /\nX[a b]\n", "FlHttpUtHeaderValueNormalization_SurroundingWhitespace" },
		{ "GET / HTTP/1.1\r\nX:a\r\n\r\n", "GET /\nX[a]\n", "FlHttpUtHeaderValueNormalization_NoWhitespace" },
		{ "GET / HTTP/1.1\r\nX:\t a  \t b \t\r\n\r\n", "GET /\nX[a  \t b]\n", "FlHttpUtHeaderValueNormalization_InnerWhitespaceKept" },
		{ "GET / HTTP/1.1\r\nX:\r\n\r\n", "GET /\nX[]\n", "FlHttpUtHeaderValueNormalization_EmptyValue" },
		{ "GET / HTTP/1.1\r\nX: \t \r\n\r\n", "GET /\nX[]\n", "FlHttpUtHeaderValueNormalization_WhitespaceOnlyValue" },
		{ "GET / HTTP/1.1\r\nX: a\r\n b\r\n\r\n", "GET /\nX[a b]\n", "FlHttpUtHeaderValueNormalization_Fold" },
		{ "GET / HTTP/1.1\r\nX: a\r\n\tb\r\n\r\n", "GET /\nX[a b]\n", "FlHttpUtHeaderValueNormalization_TabFold" },
		{ "GET / HTTP/1.1\r\nX: a \t\r\n \t b\r\n\r\n", "GET /\nX[a b]\n", "FlHttpUtHeaderValueNormalization_WhitespaceAroundFold" },
		{ "GET / HTTP/1.1\r\nX:\r\n a\r\n\r\n", "GET /\nX[a]\n", "FlHttpUtHeaderValueNormalization_LeadingFold" },
		{ "GET / HTTP/1.1\r\nX: a\r\n \r\n\r\n", "GET /\nX[a]\n", "FlHttpUtHeaderValueNormalization_TrailingFold" },
		{ "GET / HTTP/1.1\r\nX: a\r\n \r\n\t\r\n b\r\n\r\n", "GET /\nX[a b]\n", "FlHttpUtHeaderValueNormalization_WhitespaceOnlyFolds" },
		{ "GET / HTTP/1.1\r\nX: a\r\n b\r\n c\r\n\r\n", "GET /\nX[a b c]\n", "FlHttpUtHeaderValueNormalization_SeveralFolds" },
		{ "GET / HTTP/1.1\r\nX:\r\n \r\n\r\n", "GET /\nX[]\n", "FlHttpUtHeaderValueNormalization_FoldOnly" },
		{ "GET / HTTP/1.1\nX: a\n b\n\n", "GET /\nX[a b]\n", "FlHttpUtHeaderValueNormalization_LineFeedTerminators" },
		{ "GET / HTTP/1.1\r\nX: a\r\n b\r\nY: c\r\n\r\n", "GET /\nX[a b]\nY[c]\n", "FlHttpUtHeaderValueNormalization_FoldBeforeNextField" },
		{ "GET / HTTP/1.1\r\nX: y\r\n Content-Length: 5\r\n\r\n", "GET /\nX[y Content-Length: 5]\n", "FlHttpUtHeaderValueNormalization_FoldedFramingFieldName" },
		{ "GET / HTTP/1.1\r\nX: a\x0B" "b\x0C\r\n\r\n", "GET /\nX[a\x0B" "b\x0C]\n", "FlHttpUtHeaderValueNormalization_OtherWhitespaceKept" },
		{ "GET / HTTP/1.1\r\nX: a\r\n b\r\nx: c\r\n d \r\n\r\n", "GET /\nX[a b][c d]\n", "FlHttpUtHeaderValueNormalization_FoldsOfMergedFields" }
	};

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtHeaderValueNormalization_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}
	FlHttpUtExpectParsedHeaderTable(testCount, failCount, parsedRequest, sizeof(expectations) / sizeof(expectations[0]), expectations);
	free(parsedRequest);
}

/*
	Comma separated lists in field values, written in different ways.

	FlHttp.h states that a field value is kept as one value with only the whitespace at its ends
	removed and every obsolete line folding replaced by a single space, and that a comma separated list
	on one field line is not split into several values. Whatever way a list is written, with or without
	whitespace around its commas, with empty elements, with commas at its ends, folded over several
	lines or inside a quoted string, the parsed value must therefore be the list as it was received.

	A Transfer-Encoding list is examined for framing, but a list that is accepted is kept the same way,
	and the lists of several Transfer-Encoding fields are kept apart like the values of any other field.
	A list that breaks the grammar of a Transfer-Encoding or a Content-Length value is rejected by both
	parsers.
*/
static void FlHttpUtHeaderCommaSeparatedLists(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The value of a field that does not frame the message is not interpreted, so every list is kept.
	static const FlHttpUtParsedHeaderExpectation otherFieldLists[] =
	{
		{ "GET / HTTP/1.1\r\nAccept: a,b\r\n\r\n", "GET /\nAccept[a,b]\n", "FlHttpUtHeaderCommaSeparatedLists_NoWhitespace" },
		{ "GET / HTTP/1.1\r\nAccept: a, b\r\n\r\n", "GET /\nAccept[a, b]\n", "FlHttpUtHeaderCommaSeparatedLists_SpaceAfterComma" },
		{ "GET / HTTP/1.1\r\nAccept: a ,b\r\n\r\n", "GET /\nAccept[a ,b]\n", "FlHttpUtHeaderCommaSeparatedLists_SpaceBeforeComma" },
		{ "GET / HTTP/1.1\r\nAccept: a  ,  b\r\n\r\n", "GET /\nAccept[a  ,  b]\n", "FlHttpUtHeaderCommaSeparatedLists_SpacesAroundComma" },
		{ "GET / HTTP/1.1\r\nAccept: a\t,\tb\r\n\r\n", "GET /\nAccept[a\t,\tb]\n", "FlHttpUtHeaderCommaSeparatedLists_TabsAroundComma" },
		{ "GET / HTTP/1.1\r\nAccept: a, b, c, d, e\r\n\r\n", "GET /\nAccept[a, b, c, d, e]\n", "FlHttpUtHeaderCommaSeparatedLists_ManyElements" },
		{ "GET / HTTP/1.1\r\nAccept: a,,b\r\n\r\n", "GET /\nAccept[a,,b]\n", "FlHttpUtHeaderCommaSeparatedLists_EmptyElement" },
		{ "GET / HTTP/1.1\r\nAccept: a, ,\t, b\r\n\r\n", "GET /\nAccept[a, ,\t, b]\n", "FlHttpUtHeaderCommaSeparatedLists_WhitespaceElements" },
		{ "GET / HTTP/1.1\r\nAccept: \t, a ,\t\r\n\r\n", "GET /\nAccept[, a ,]\n", "FlHttpUtHeaderCommaSeparatedLists_CommasAtEnds" },
		{ "GET / HTTP/1.1\r\nAccept: ,\r\n\r\n", "GET /\nAccept[,]\n", "FlHttpUtHeaderCommaSeparatedLists_OnlyComma" },
		{ "GET / HTTP/1.1\r\nAccept: , ,\r\n\r\n", "GET /\nAccept[, ,]\n", "FlHttpUtHeaderCommaSeparatedLists_OnlyCommas" },
		{ "GET / HTTP/1.1\r\nAccept: text/html;q=0.9, */*;q=0.8\r\n\r\n", "GET /\nAccept[text/html;q=0.9, */*;q=0.8]\n", "FlHttpUtHeaderCommaSeparatedLists_ElementParameters" },
		{ "GET / HTTP/1.1\r\nX: \"a, b\", c\r\n\r\n", "GET /\nX[\"a, b\", c]\n", "FlHttpUtHeaderCommaSeparatedLists_CommaInQuotedString" },
		{ "GET / HTTP/1.1\r\nAccept: text/html,\r\n */*\r\n\r\n", "GET /\nAccept[text/html, */*]\n", "FlHttpUtHeaderCommaSeparatedLists_FoldAfterComma" },
		{ "GET / HTTP/1.1\r\nAccept: text/html\r\n , */*\r\n\r\n", "GET /\nAccept[text/html , */*]\n", "FlHttpUtHeaderCommaSeparatedLists_FoldBeforeComma" },
		{ "GET / HTTP/1.1\r\nAccept: a,\r\n \r\n b\r\n\r\n", "GET /\nAccept[a, b]\n", "FlHttpUtHeaderCommaSeparatedLists_WhitespaceOnlyFoldInList" },
		{ "GET / HTTP/1.1\r\nAccept: a, b\r\naccept: c,d\r\nACCEPT: ,e\r\n\r\n", "GET /\nAccept[a, b][c,d][,e]\n", "FlHttpUtHeaderCommaSeparatedLists_ListsOfMergedFields" },

		// A field name that no specification defines is merged like any other. Its field lines are
		// spelled in different letter case, another field lies between them, and every one of them
		// holds a list written in another way: spaces after commas, whitespace before a comma, empty
		// elements and commas at the ends, and a list folded after a comma. Every list stays one value
		// of the merged name, as it was received, in the order of its field line.
		{ "GET / HTTP/1.1\r\nZorp-Quibbleflux: a, b\r\nHost: example.org\r\nzORP-qUIBBLEFLUX: c,d ,\te\r\nZORP-QUIBBLEFLUX: ,f,,\r\nzorp-quibbleflux: g,\r\n h\r\n\r\n",
			"GET /\nZorp-Quibbleflux[a, b][c,d ,\te][,f,,][g, h]\nHost[example.org]\n",
			"FlHttpUtHeaderCommaSeparatedLists_NonsenseFieldListsMerged" }
	};

	// A Transfer-Encoding list that is accepted is kept exactly like any other list.
	static const FlHttpUtParsedHeaderExpectation transferEncodingLists[] =
	{
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip,chunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip,chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingNoWhitespace" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip, chunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip, chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingSpaceAfterComma" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip , chunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip , chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingSpacesAroundComma" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\t,\tchunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip\t,\tchunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingTabsAroundComma" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip, deflate, chunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip, deflate, chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingSeveralCodings" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: GZIP, Chunked\r\n\r\n", "POST /\nTransfer-Encoding[GZIP, Chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingLetterCase" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip,,chunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip,,chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingEmptyElement" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked,\r\n\r\n", "POST /\nTransfer-Encoding[chunked,]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingTrailingComma" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: , ,\tgzip , , chunked ,\t,\r\n\r\n", "POST /\nTransfer-Encoding[, ,\tgzip , , chunked ,\t,]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingManyEmptyElements" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip,\r\n\tchunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip, chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingFoldAfterComma" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\n , chunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip , chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingFoldBeforeComma" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip, deflate\r\nTransfer-Encoding: chunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip, deflate][chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingListsOfTwoFields" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip,\r\ntransfer-encoding: ,chunked\r\n\r\n", "POST /\nTransfer-Encoding[gzip,][,chunked]\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingListSplitBetweenFields" }
	};

	// A list that breaks the grammar of a framing field is rejected by both parsers.
	static const FlHttpUtNamedRequest rejectedLists[] =
	{
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip chunked\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingWithoutComma" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\n chunked\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingFoldWithoutComma" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked, gzip\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingCodingAfterChunked" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked, ,gzip\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingCodingAfterChunkedBehindEmptyElement" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked, chunked\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingChunkedTwice" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: ,\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingOnlyComma" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip;,chunked\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_TransferEncodingSeparatorInCoding" },
		{ "POST / HTTP/1.1\r\nContent-Length: 5,5\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_ContentLengthList" },
		{ "POST / HTTP/1.1\r\nContent-Length: 5 , 5\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_ContentLengthListWithSpaces" },
		{ "POST / HTTP/1.1\r\nContent-Length: 5,\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_ContentLengthTrailingComma" },
		{ "POST / HTTP/1.1\r\nContent-Length: ,5\r\n\r\n", "FlHttpUtHeaderCommaSeparatedLists_ContentLengthLeadingComma" }
	};

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtHeaderCommaSeparatedLists_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	FlHttpUtExpectParsedHeaderTable(testCount, failCount, parsedRequest, sizeof(otherFieldLists) / sizeof(otherFieldLists[0]), otherFieldLists);
	FlHttpUtExpectParsedHeaderTable(testCount, failCount, parsedRequest, sizeof(transferEncodingLists) / sizeof(transferEncodingLists[0]), transferEncodingLists);

	for (size_t i = 0; i != sizeof(rejectedLists) / sizeof(rejectedLists[0]); ++i)
	{
		size_t requestSize = strlen(rejectedLists[i].requestText);
		size_t parsedDataSize = 0;
		size_t parsedRequestSize = 0;
		size_t lengthParsedSize = 0;
		HRESULT headerResult = FlHttpUtParseHeaderOnce(requestSize, rejectedLists[i].requestText, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
		HRESULT lengthResult = FlHttpUtParseOnce(requestSize, rejectedLists[i].requestText, &lengthParsedSize);
		FL_UT_CHECK(headerResult == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0 && lengthResult == FL_HTTP_UT_RESULT_INVALID_DATA, rejectedLists[i].testName);
	}

	free(parsedRequest);
}

/*
	The method, the request target and the field values are copied byte for byte.

	FlHttp.h states that they are not validated, that they may hold null bytes, and that their lengths
	and not their terminating null characters mark their ends.
*/
static void FlHttpUtHeaderOpaqueBytes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char request[] = "G\xE9T /a\0b HTTP/1.1\r\nX: c\0d\xFF\r\n\r\n";
	static const char expectedMethod[] = "G\xE9T";
	static const char expectedTarget[] = "/a\0b";
	static const char expectedValue[] = "c\0d\xFF";

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtHeaderOpaqueBytes_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result = FlHttpUtParseHeaderOnce(sizeof(request) - 1, request, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	int isWellFormed = result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == sizeof(request) - 1 && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequest);

	FL_UT_CHECK(isWellFormed, "FlHttpUtHeaderOpaqueBytes_Accepted");
	FL_UT_CHECK(isWellFormed && parsedRequest->methodLength == sizeof(expectedMethod) - 1 && memcmp(parsedRequest->method, expectedMethod, sizeof(expectedMethod)) == 0, "FlHttpUtHeaderOpaqueBytes_Method");
	FL_UT_CHECK(isWellFormed && parsedRequest->urlLength == sizeof(expectedTarget) - 1 && memcmp(parsedRequest->url, expectedTarget, sizeof(expectedTarget)) == 0, "FlHttpUtHeaderOpaqueBytes_Target");
	FL_UT_CHECK(isWellFormed && parsedRequest->headerCount == 1 && parsedRequest->headerTable[0].valueCount == 1 &&
		parsedRequest->headerTable[0].valueTable[0]->valueLength == sizeof(expectedValue) - 1 &&
		memcmp(parsedRequest->headerTable[0].valueTable[0]->value, expectedValue, sizeof(expectedValue)) == 0, "FlHttpUtHeaderOpaqueBytes_Value");

	// The length parser accepts the same request, so the bytes really take no part in framing.
	{
		size_t requestSize = 0;
		FL_UT_CHECK(FlHttpUtParseOnce(sizeof(request) - 1, request, &requestSize) == FL_HTTP_UT_RESULT_SUCCESS && requestSize == sizeof(request) - 1, "FlHttpUtHeaderOpaqueBytes_LengthParserAccepts");
	}

	free(parsedRequest);
}

/*
	The header parser rejects exactly what the length parser rejects up to the end of the header
	section.

	Every header section below breaks a rule of FlHttp.h that the header section alone decides, so both
	parsers must reject it. A message whose header section is accepted, but whose message body breaks
	a rule, is accepted by the header parser and rejected by the length parser, which is the one
	difference FlHttp.h names apart from the limit on distinct field names.
*/
static void FlHttpUtHeaderSameValidity(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtNamedRequest headerRejections[] =
	{
		{ "POST / HTTP/1.1\r\nContent-Length: 5\r\nTransfer-Encoding: chunked\r\n\r\n", "FlHttpUtHeaderSameValidity_ContentLengthAndTransferEncoding" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\n\r\n", "FlHttpUtHeaderSameValidity_ChunkedNotLast" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked, gzip\r\n\r\n", "FlHttpUtHeaderSameValidity_CodingAfterChunked" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nTransfer-Encoding: chunked\r\n\r\n", "FlHttpUtHeaderSameValidity_ChunkedTwice" },
		{ "POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n", "FlHttpUtHeaderSameValidity_Http10TransferEncoding" },
		{ "POST / HTTP/1.1\r\nContent-Length: 5\r\nContent-Length: 5\r\n\r\n", "FlHttpUtHeaderSameValidity_RepeatedContentLength" },
		{ "POST / HTTP/1.1\r\nContent-Length: 5\r\ncontent-length: 5\r\n\r\n", "FlHttpUtHeaderSameValidity_RepeatedContentLengthOtherCase" },
		{ "POST / HTTP/1.1\r\nContent-Length: 5, 5\r\n\r\n", "FlHttpUtHeaderSameValidity_ContentLengthList" },
		{ "POST / HTTP/1.1\r\nContent-Length: \r\n\r\n", "FlHttpUtHeaderSameValidity_EmptyContentLength" },
		{ "POST / HTTP/1.1\r\nContent-Length: -5\r\n\r\n", "FlHttpUtHeaderSameValidity_NegativeContentLength" },
		{ "POST / HTTP/1.1\r\nContent-Length: 5\r\n 6\r\n\r\n", "FlHttpUtHeaderSameValidity_FoldedContentLengthDigits" },
		{ "POST / HTTP/1.1\r\nTransfer-Encodingx: chunked\r\n\r\n", "FlHttpUtHeaderSameValidity_ObfuscatedTransferEncoding" },
		{ "GET / HTTP/1.1\r\nX: a\rb\r\n\r\n", "FlHttpUtHeaderSameValidity_BareCarriageReturn" },
		{ "GET / HTTP/1.1\r\nHost : a\r\n\r\n", "FlHttpUtHeaderSameValidity_WhitespaceBeforeColon" },
		{ "GET / HTTP/1.1\r\nNoColon\r\n\r\n", "FlHttpUtHeaderSameValidity_NoColon" },
		{ "GET / HTTP/1.1\r\n X: a\r\n\r\n", "FlHttpUtHeaderSameValidity_FoldAsFirstLine" },
		{ "GET  / HTTP/1.1\r\n\r\n", "FlHttpUtHeaderSameValidity_TwoSpacesInRequestLine" },
		{ "GET / HTTP/2.0\r\n\r\n", "FlHttpUtHeaderSameValidity_Http2Version" },
		{ "GET /\r\n\r\n", "FlHttpUtHeaderSameValidity_Http09RequestLine" },
		{ "\x16\x03\x01\x02\r\n\r\n", "FlHttpUtHeaderSameValidity_NotHttp" }
	};

	static const FlHttpUtHeaderWithFollowingData bodyRejections[] =
	{
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", "ZZ\r\n", "POST /\nTransfer-Encoding[chunked]\n", "FlHttpUtHeaderSameValidity_InvalidChunkSize" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", "5\r\nHELLOX\r\n", "POST /\nTransfer-Encoding[chunked]\n", "FlHttpUtHeaderSameValidity_ChunkDataTooLong" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", "0\r\nContent-Length: 5\r\n\r\n", "POST /\nTransfer-Encoding[chunked]\n", "FlHttpUtHeaderSameValidity_FramingFieldInTrailer" }
	};

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtHeaderSameValidity_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	for (size_t i = 0; i != sizeof(headerRejections) / sizeof(headerRejections[0]); ++i)
	{
		size_t requestSize = strlen(headerRejections[i].requestText);
		size_t parsedDataSize = 0;
		size_t parsedRequestSize = 0;
		size_t lengthParsedSize = 0;
		HRESULT headerResult = FlHttpUtParseHeaderOnce(requestSize, headerRejections[i].requestText, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
		HRESULT lengthResult = FlHttpUtParseOnce(requestSize, headerRejections[i].requestText, &lengthParsedSize);
		FL_UT_CHECK(headerResult == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0 && lengthResult == FL_HTTP_UT_RESULT_INVALID_DATA, headerRejections[i].testName);
	}

	for (size_t i = 0; i != sizeof(bodyRejections) / sizeof(bodyRejections[0]); ++i)
	{
		char message[FL_HTTP_UT_MESSAGE_BUFFER_SIZE];
		size_t headerSize = strlen(bodyRejections[i].headerText);
		size_t followingSize = strlen(bodyRejections[i].followingText);
		memcpy(message, bodyRejections[i].headerText, headerSize);
		memcpy(message + headerSize, bodyRejections[i].followingText, followingSize);
		FlHttpUtExpectParsedHeader(testCount, failCount, parsedRequest, headerSize + followingSize, message, headerSize, bodyRejections[i].expectedText, bodyRejections[i].testName);

		size_t lengthParsedSize = 0;
		FL_UT_CHECK(FlHttpUtParseOnce(headerSize + followingSize, message, &lengthParsedSize) == FL_HTTP_UT_RESULT_INVALID_DATA, bodyRejections[i].testName);
	}

	free(parsedRequest);
}

/*
	Every reference request, and every prefix of the shorter ones, is parsed by both parsers.

	The results must agree as FlHttpUtIsHeaderResultConsistent describes, which over thousands of
	messages shows that the header parser applies exactly the rules of the length parser up to the end
	of the header section. A valid and complete reference request must have an accepted header section.
*/
static void FlHttpUtHeaderReferenceRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtHeaderReferenceRequests_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	size_t inconsistentCount = 0;
	size_t unacceptedCount = 0;
	size_t firstFailingEntry = FL_HTTP_UT_NO_FAILING_ITERATION;
	size_t firstFailingPrefixSize = 0;
	for (size_t n = FlHttpUtParsedRequestCount, i = 0; i < n; i++)
	{
		const FlHttpUtParsedRequest* reference = &FlHttpUtParsedRequests[i];
		size_t smallestPrefixSize = (reference->dataSize <= FL_HTTP_UT_GUARDED_PREFIX_DATA_SIZE) ? 0 : reference->dataSize;
		for (size_t prefixSize = smallestPrefixSize; prefixSize <= reference->dataSize; ++prefixSize)
		{
			size_t failureCountBefore = inconsistentCount + unacceptedCount;
			HRESULT headerResult = FL_HTTP_UT_RESULT_INVALID_DATA;
			if (!FlHttpUtIsHeaderResultConsistent(prefixSize, reference->data, parsedRequest, &headerResult))
			{
				++inconsistentCount;
			}
			if (prefixSize == reference->dataSize && reference->isValid && !reference->isIncomplete && headerResult != FL_HTTP_UT_RESULT_SUCCESS)
			{
				++unacceptedCount;
			}
			if (firstFailingEntry == FL_HTTP_UT_NO_FAILING_ITERATION && (inconsistentCount + unacceptedCount) != failureCountBefore)
			{
				firstFailingEntry = i;
				firstFailingPrefixSize = prefixSize;
			}
		}
	}

	if (firstFailingEntry != FL_HTTP_UT_NO_FAILING_ITERATION)
	{
		printf("FAIL [FlHttpUtHeaderReferenceRequests]: %zu inconsistent and %zu unaccepted results, first failing reference entry %zu with prefix size %zu\n", inconsistentCount, unacceptedCount, firstFailingEntry, firstFailingPrefixSize);
	}
	FL_UT_CHECK(inconsistentCount == 0, "FlHttpUtHeaderReferenceRequests_SameRulesAsLengthParser");
	FL_UT_CHECK(unacceptedCount == 0, "FlHttpUtHeaderReferenceRequests_ValidRequestsAccepted");

	free(parsedRequest);
}

/*
	Thousands of randomly mutated messages are parsed by both parsers.

	The results must agree as FlHttpUtIsHeaderResultConsistent describes, and feeding the same message
	to the header parser one byte at a time must reach the same result and write the same bytes into
	the same buffer as a single call does.
*/
static void FlHttpUtHeaderMutationSweep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char seedRequests[FL_HTTP_UT_HEADER_SEED_REQUEST_COUNT][128] =
	{
		"POST /upload HTTP/1.1\r\nHost: example.org\r\nContent-Length: 5\r\n\r\nHELLO",
		"POST /upload HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;e=1\r\nHELLO\r\n0\r\nX: 1\r\n\r\n",
		"GET /index.html HTTP/1.0\r\nHost: example.org\r\nAccept: */*\r\nhost: b\r\n\r\n",
		"GET / HTTP/1.1\r\nX: a\r\n b \r\n\tc\r\nx: d\r\nY:\r\n\r\n"
	};

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	uint8_t* singleCallBytes = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL && singleCallBytes != NULL, "FlHttpUtHeaderMutationSweep_BufferAllocation");
	if (parsedRequest == NULL || singleCallBytes == NULL)
	{
		free(parsedRequest);
		free(singleCallBytes);
		return;
	}

	uint32_t randomState = 0x13579BDFU;
	size_t inconsistentCount = 0;
	size_t incrementalMismatchCount = 0;
	size_t incorrectStepCount = 0;
	size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;

	for (size_t iteration = 0; iteration != FL_HTTP_UT_MUTATION_ITERATION_COUNT; ++iteration)
	{
		const char* seedRequest = seedRequests[iteration % FL_HTTP_UT_HEADER_SEED_REQUEST_COUNT];
		size_t seedRequestSize = strlen(seedRequest);

		uint8_t buffer[FL_HTTP_UT_MUTATION_BUFFER_SIZE];
		memcpy(buffer, seedRequest, seedRequestSize);
		size_t bufferSize = seedRequestSize;

		size_t mutationCount = 1 + (FlHttpUtNextRandomValue(&randomState) % 3);
		for (size_t mutation = 0; mutation != mutationCount; ++mutation)
		{
			uint32_t mutationKind = FlHttpUtNextRandomValue(&randomState) % 3;
			if (mutationKind == 0 && bufferSize != 0)
			{
				buffer[FlHttpUtNextRandomValue(&randomState) % bufferSize] = (uint8_t)(FlHttpUtNextRandomValue(&randomState) & 0xFF);
			}
			else if (mutationKind == 1 && bufferSize != 0)
			{
				bufferSize = FlHttpUtNextRandomValue(&randomState) % bufferSize;
			}
			else if (bufferSize != FL_HTTP_UT_MUTATION_BUFFER_SIZE)
			{
				size_t position = (bufferSize == 0) ? 0 : (FlHttpUtNextRandomValue(&randomState) % bufferSize);
				memmove(buffer + position + 1, buffer + position, bufferSize - position);
				buffer[position] = (uint8_t)(FlHttpUtNextRandomValue(&randomState) & 0xFF);
				++bufferSize;
			}
		}

		size_t failureCountBefore = inconsistentCount + incrementalMismatchCount + incorrectStepCount;

		HRESULT headerResult = FL_HTTP_UT_RESULT_INVALID_DATA;
		if (!FlHttpUtIsHeaderResultConsistent(bufferSize, buffer, parsedRequest, &headerResult))
		{
			++inconsistentCount;
		}

		// The single call writes the parsed request that the call sequence must write as well. Both
		// write into the same buffer, so even the addresses inside the parsed request are the same.
		size_t singleDataSize = 0;
		size_t singleRequestSize = 0;
		HRESULT singleResult = FlHttpUtParseHeaderOnce(bufferSize, buffer, &singleDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &singleRequestSize);
		if (singleResult == FL_HTTP_UT_RESULT_SUCCESS)
		{
			memcpy(singleCallBytes, parsedRequest, singleRequestSize);
		}

		size_t incrementalDataSize = 0;
		size_t incrementalRequestSize = 0;
		HRESULT incrementalResult = FlHttpUtParseHeaderIncrementally(bufferSize, buffer, 1, &incrementalDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &incrementalRequestSize, &incorrectStepCount);
		if (incrementalResult != singleResult || incrementalDataSize != singleDataSize || incrementalRequestSize != singleRequestSize ||
			(singleResult == FL_HTTP_UT_RESULT_SUCCESS && memcmp(singleCallBytes, parsedRequest, singleRequestSize) != 0))
		{
			++incrementalMismatchCount;
		}

		if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION && (inconsistentCount + incrementalMismatchCount + incorrectStepCount) != failureCountBefore)
		{
			firstFailingIteration = iteration;
		}
	}

	if (firstFailingIteration != FL_HTTP_UT_NO_FAILING_ITERATION)
	{
		printf("FAIL [FlHttpUtHeaderMutationSweep]: first failing iteration %zu of %u, seed request %zu\n", firstFailingIteration, (unsigned int)FL_HTTP_UT_MUTATION_ITERATION_COUNT, firstFailingIteration % FL_HTTP_UT_HEADER_SEED_REQUEST_COUNT);
	}
	FL_UT_CHECK(inconsistentCount == 0, "FlHttpUtHeaderMutationSweep_SameRulesAsLengthParser");
	FL_UT_CHECK(incrementalMismatchCount == 0, "FlHttpUtHeaderMutationSweep_IncrementalMatchesSingleCall");
	FL_UT_CHECK(incorrectStepCount == 0, "FlHttpUtHeaderMutationSweep_ContinuationSteps");

	free(parsedRequest);
	free(singleCallBytes);
}

/*
	A message split into two calls at every possible point.

	FlHttp.h states that the parsed request is written only when the function returns S_OK, so the
	buffer must be untouched after a call that reports that more data is required. The call that
	completes the header section must give the same result as a single call and write the same bytes,
	and no byte past the reported size of the parsed request may be written at all.
*/
static void FlHttpUtHeaderIncremental(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const messages[] =
	{
		"GET /index.html HTTP/1.1\r\nHost: example.org\r\nAccept: a, b\r\nhost: c\r\n\r\n",
		"\r\nPOST /a HTTP/1.1\r\nX: a\r\n b\r\nContent-Length: 5\r\n\r\nHELLO",
		"POST /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\nX:\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n",
		"GET / HTTP/1.1\nX: a\n\tb\n\n"
	};

	uint8_t* buffer = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	uint8_t* singleCallBytes = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(buffer != NULL && singleCallBytes != NULL, "FlHttpUtHeaderIncremental_BufferAllocation");
	if (buffer == NULL || singleCallBytes == NULL)
	{
		free(buffer);
		free(singleCallBytes);
		return;
	}
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)buffer;

	size_t singleCallFailureCount = 0;
	size_t writtenEarlyCount = 0;
	size_t mismatchCount = 0;
	for (size_t i = 0; i != sizeof(messages) / sizeof(messages[0]); ++i)
	{
		size_t messageSize = strlen(messages[i]);
		size_t singleDataSize = 0;
		size_t singleRequestSize = 0;
		HRESULT singleResult = FlHttpUtParseHeaderOnce(messageSize, messages[i], &singleDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &singleRequestSize);
		if (singleResult != FL_HTTP_UT_RESULT_SUCCESS || !FlHttpUtIsParsedRequestWellFormed(singleRequestSize, parsedRequest))
		{
			++singleCallFailureCount;
			continue;
		}
		memcpy(singleCallBytes, buffer, singleRequestSize);

		for (size_t splitSize = 1; splitSize != messageSize; ++splitSize)
		{
			memset(buffer, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_REQUEST_SIZE);

			FlHttpRequestHeaderParsingContinuationContext parsingContinuationContext;
			memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
			size_t parsedDataSize = 0;
			size_t parsedRequestSize = 0;
			HRESULT result = FlHttpParseRequestHeader(splitSize, messages[i], &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
			if (result == FL_HTTP_UT_RESULT_MORE_DATA)
			{
				if (parsedRequestSize != 0 || !FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_REQUEST_SIZE, buffer, FL_HTTP_UT_POISON_BYTE))
				{
					++writtenEarlyCount;
				}
				result = FlHttpParseRequestHeader(messageSize, messages[i], &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
			}

			if (result != FL_HTTP_UT_RESULT_SUCCESS || parsedDataSize != singleDataSize || parsedRequestSize != singleRequestSize ||
				memcmp(buffer, singleCallBytes, singleRequestSize) != 0 ||
				!FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_REQUEST_SIZE - singleRequestSize, buffer + singleRequestSize, FL_HTTP_UT_POISON_BYTE))
			{
				++mismatchCount;
			}
		}
	}

	FL_UT_CHECK(singleCallFailureCount == 0, "FlHttpUtHeaderIncremental_SingleCallAccepted");
	FL_UT_CHECK(writtenEarlyCount == 0, "FlHttpUtHeaderIncremental_NothingWrittenWhileIncomplete");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtHeaderIncremental_SameAsSingleCall");

	free(buffer);
	free(singleCallBytes);
}

/*
	The size of the buffer of the parsed request.

	FlHttp.h states that a call with no buffer reports the required size with
	HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), that a buffer of exactly that size is enough, that
	the continuation context stays valid after that result so the call can be repeated, also with more
	data, and that nothing is written to the buffer unless the function returns S_OK. A request that is
	rejected is reported as rejected also when the buffer is too small.
*/
static void FlHttpUtHeaderOutputBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char header[] = "GET /x HTTP/1.1\r\nHost: a\r\nX: 1\r\nx: 2\r\n\r\n";
	static const char message[] = "GET /x HTTP/1.1\r\nHost: a\r\nX: 1\r\nx: 2\r\n\r\nGET /next HTTP/1.1\r\n\r\n";
	static const char rejected[] = "POST / HTTP/1.0\r\nTransfer-Encoding: chunked\r\n\r\n";
	static const char expectedText[] = "GET /x\nHost[a]\nX[1][2]\n";
	size_t headerSize = sizeof(header) - 1;

	uint8_t* buffer = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlHttpUtHeaderOutputBuffer_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)buffer;

	FlHttpRequestHeaderParsingContinuationContext parsingContinuationContext;
	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result;

	// The size query.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestHeader(headerSize, header, &parsedDataSize, &parsingContinuationContext, 0, NULL, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER && parsedDataSize == headerSize && parsedRequestSize != 0 && parsedRequestSize <= FL_HTTP_MAX_PARSED_REQUEST_SIZE, "FlHttpUtHeaderOutputBuffer_SizeQuery");
	size_t requiredSize = (result == FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER && parsedRequestSize <= FL_HTTP_MAX_PARSED_REQUEST_SIZE) ? parsedRequestSize : 0;
	if (requiredSize == 0)
	{
		free(buffer);
		return;
	}

	// The same context, called again with a buffer of exactly the required size.
	memset(buffer, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	result = FlHttpParseRequestHeader(headerSize, header, &parsedDataSize, &parsingContinuationContext, requiredSize, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == headerSize && parsedRequestSize == requiredSize, "FlHttpUtHeaderOutputBuffer_RetryWithRequiredSize");
	{
		char text[FL_HTTP_UT_FORMATTED_REQUEST_SIZE];
		size_t textLength = 0;
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequest) &&
			FlHttpUtFormatParsedRequest(parsedRequest, sizeof(text), text, &textLength) && textLength == sizeof(expectedText) - 1 && memcmp(text, expectedText, textLength) == 0, "FlHttpUtHeaderOutputBuffer_RetryResult");
	}
	FL_UT_CHECK(FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_REQUEST_SIZE - requiredSize, buffer + requiredSize, FL_HTTP_UT_POISON_BYTE), "FlHttpUtHeaderOutputBuffer_NothingWrittenPastParsedRequest");

	// One byte too few, which leaves the buffer untouched, as many times as it is tried, and then
	// enough with more data in the buffer than the first call had.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	memset(buffer, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	result = FlHttpParseRequestHeader(headerSize, header, &parsedDataSize, &parsingContinuationContext, requiredSize - 1, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER && parsedDataSize == headerSize && parsedRequestSize == requiredSize, "FlHttpUtHeaderOutputBuffer_OneByteTooFew");
	FL_UT_CHECK(FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_REQUEST_SIZE, buffer, FL_HTTP_UT_POISON_BYTE), "FlHttpUtHeaderOutputBuffer_TooSmallBufferUntouched");
	result = FlHttpParseRequestHeader(headerSize, header, &parsedDataSize, &parsingContinuationContext, requiredSize - 1, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER && parsedDataSize == headerSize && parsedRequestSize == requiredSize, "FlHttpUtHeaderOutputBuffer_RepeatedTooFew");
	result = FlHttpParseRequestHeader(sizeof(message) - 1, message, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == headerSize && parsedRequestSize == requiredSize, "FlHttpUtHeaderOutputBuffer_RetryWithMoreData");

	// A rejected request is rejected whatever the size of the buffer is.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestHeader(sizeof(rejected) - 1, rejected, &parsedDataSize, &parsingContinuationContext, 0, NULL, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderOutputBuffer_RejectedWithoutBuffer");

	// Nothing is written while the header section is incomplete or when it is rejected.
	memset(buffer, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	result = FlHttpUtParseHeaderOnce(headerSize - 1, header, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedRequestSize == 0 && FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_REQUEST_SIZE, buffer, FL_HTTP_UT_POISON_BYTE), "FlHttpUtHeaderOutputBuffer_IncompleteUntouched");
	result = FlHttpUtParseHeaderOnce(sizeof(rejected) - 1, rejected, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedRequestSize == 0 && FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_REQUEST_SIZE, buffer, FL_HTTP_UT_POISON_BYTE), "FlHttpUtHeaderOutputBuffer_RejectedUntouched");

	free(buffer);
}

/*
	The parsed request does not depend on the request data after the call.

	FlHttp.h states that the parsed request holds copies, so the caller may reuse the receive buffer as
	soon as the function returns. The request data is overwritten after the call, and the parsed
	request must read the same as before.
*/
static void FlHttpUtHeaderSelfContained(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char message[] = "POST /a?b=c HTTP/1.1\r\nHost: example.org\r\nX: 1\r\n 2\r\nx: 3\r\n\r\n";
	static const char expectedText[] = "POST /a?b=c\nHost[example.org]\nX[1 2][3]\n";

	char* requestData = (char*)malloc(sizeof(message));
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(requestData != NULL && parsedRequest != NULL, "FlHttpUtHeaderSelfContained_BufferAllocation");
	if (requestData == NULL || parsedRequest == NULL)
	{
		free(requestData);
		free(parsedRequest);
		return;
	}
	memcpy(requestData, message, sizeof(message));

	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result = FlHttpUtParseHeaderOnce(sizeof(message) - 1, requestData, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	int isWellFormed = result == FL_HTTP_UT_RESULT_SUCCESS && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequest);
	FL_UT_CHECK(isWellFormed, "FlHttpUtHeaderSelfContained_PointersInsideBuffer");

	memset(requestData, 0xCC, sizeof(message));

	char text[FL_HTTP_UT_FORMATTED_REQUEST_SIZE];
	size_t textLength = 0;
	FL_UT_CHECK(isWellFormed && FlHttpUtFormatParsedRequest(parsedRequest, sizeof(text), text, &textLength) && textLength == sizeof(expectedText) - 1 && memcmp(text, expectedText, textLength) == 0, "FlHttpUtHeaderSelfContained_IndependentOfRequestData");

	free(requestData);
	free(parsedRequest);
}

/*
	The limit on distinct field names.

	FlHttp.h states that a header section with more than FL_HTTP_MAX_HEADER_COUNT distinct field names
	is rejected by the header parser, which is the one rejection that the length parser does not make.
	Names that differ only in letter case are one name, and repeating a name never counts again.
*/
static void FlHttpUtHeaderCountLimit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char requestLine[] = "GET / HTTP/1.1\r\n";
	size_t requestLineSize = sizeof(requestLine) - 1;

	char* buffer = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(buffer != NULL && parsedRequest != NULL, "FlHttpUtHeaderCountLimit_BufferAllocation");
	if (buffer == NULL || parsedRequest == NULL)
	{
		free(buffer);
		free(parsedRequest);
		return;
	}

	// Exactly the maximum number of distinct names is accepted, and one more is not, while the length
	// parser accepts both.
	for (size_t step = 0; step != 2; ++step)
	{
		size_t offset = requestLineSize;
		memcpy(buffer, requestLine, requestLineSize);
		for (size_t nameIndex = 0; nameIndex != FL_HTTP_MAX_HEADER_COUNT + step; ++nameIndex)
		{
			offset = FlHttpUtAppendNumberedFieldLine(buffer, offset, 'H', nameIndex);
		}
		memcpy(buffer + offset, "\r\n", 2);
		offset += 2;

		size_t parsedDataSize = 0;
		size_t parsedRequestSize = 0;
		size_t requestSize = 0;
		HRESULT headerResult = FlHttpUtParseHeaderOnce(offset, buffer, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
		HRESULT lengthResult = FlHttpUtParseOnce(offset, buffer, &requestSize);
		if (step == 0)
		{
			FL_UT_CHECK(headerResult == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == offset && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequest) && parsedRequest->headerCount == FL_HTTP_MAX_HEADER_COUNT, "FlHttpUtHeaderCountLimit_AtLimit");
		}
		else
		{
			FL_UT_CHECK(headerResult == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderCountLimit_OverLimit");
		}
		FL_UT_CHECK(lengthResult == FL_HTTP_UT_RESULT_SUCCESS && requestSize == offset, (step == 0) ? "FlHttpUtHeaderCountLimit_LengthParserAtLimit" : "FlHttpUtHeaderCountLimit_LengthParserOverLimit");
	}

	// A name in another letter case and repeated names after the maximum number of distinct names add
	// no name.
	{
		size_t offset = requestLineSize;
		memcpy(buffer, requestLine, requestLineSize);
		for (size_t nameIndex = 0; nameIndex != FL_HTTP_MAX_HEADER_COUNT; ++nameIndex)
		{
			offset = FlHttpUtAppendNumberedFieldLine(buffer, offset, 'H', nameIndex);
		}
		offset = FlHttpUtAppendNumberedFieldLine(buffer, offset, 'h', 0);
		for (size_t repetition = 0; repetition != FL_HTTP_MAX_HEADER_COUNT; ++repetition)
		{
			offset = FlHttpUtAppendNumberedFieldLine(buffer, offset, 'H', FL_HTTP_MAX_HEADER_COUNT - 1);
		}
		memcpy(buffer + offset, "\r\n", 2);
		offset += 2;

		size_t parsedDataSize = 0;
		size_t parsedRequestSize = 0;
		HRESULT headerResult = FlHttpUtParseHeaderOnce(offset, buffer, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
		int isWellFormed = headerResult == FL_HTTP_UT_RESULT_SUCCESS && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequest);
		FL_UT_CHECK(isWellFormed && parsedRequest->headerCount == FL_HTTP_MAX_HEADER_COUNT, "FlHttpUtHeaderCountLimit_RepeatedNamesAccepted");
		FL_UT_CHECK(isWellFormed && parsedRequest->headerTable[0].valueCount == 2 && parsedRequest->headerTable[0].name[0] == 'H', "FlHttpUtHeaderCountLimit_OtherLetterCaseMerged");
		FL_UT_CHECK(isWellFormed && parsedRequest->headerTable[FL_HTTP_MAX_HEADER_COUNT - 1].valueCount == 1 + FL_HTTP_MAX_HEADER_COUNT, "FlHttpUtHeaderCountLimit_RepetitionsMerged");
	}

	free(buffer);
	free(parsedRequest);
}

// Parses a message without a message body with both parsers and checks that the header parser gives
// the expected result of the length parser, which is what a message at or past a limit of the header
// section must give with both. An accepted message must also give a well formed parsed request.
static void FlHttpUtExpectSameLimitResult(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_REQUEST_SIZE) FlHttpParsedRequest* parsedRequestBuffer, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ HRESULT expectedResult, _In_z_ const char* testName)
{
	size_t requestSize = 0;
	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT lengthResult = FlHttpUtParseOnce(requestDataSize, requestData, &requestSize);
	HRESULT headerResult = FlHttpUtParseHeaderOnce(requestDataSize, requestData, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequestBuffer, &parsedRequestSize);

	int isCorrect = lengthResult == expectedResult && headerResult == expectedResult;
	if (isCorrect && expectedResult == FL_HTTP_UT_RESULT_SUCCESS)
	{
		isCorrect = requestSize == requestDataSize && parsedDataSize == requestDataSize && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequestBuffer);
	}

	++(*testCount);
	if (!isCorrect)
	{
		++(*failCount);
		printf("FAIL [%s]: length parser 0x%08lX, header parser 0x%08lX, expected 0x%08lX\n", testName, (unsigned long)lengthResult, (unsigned long)headerResult, (unsigned long)expectedResult);
	}
}

/*
	The limits of the header section.

	FlHttp.h states that the header parser applies the limits of the length parser to the request line
	and the header section in the same way, so a message without a message body at each limit is
	accepted by both, and one byte or one line more is rejected by both.
*/
static void FlHttpUtHeaderLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char requestLinePrefix[] = "GET /";
	static const char requestLineSuffix[] = " HTTP/1.1";
	static const char requestLine[] = "GET / HTTP/1.1\r\n";
	static const char continuationLine[] = " b\r\n";
	size_t requestLineOverheadSize = (sizeof(requestLinePrefix) - 1) + (sizeof(requestLineSuffix) - 1);
	size_t requestLineSize = sizeof(requestLine) - 1;

	char* buffer = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(buffer != NULL && parsedRequest != NULL, "FlHttpUtHeaderLimits_BufferAllocation");
	if (buffer == NULL || parsedRequest == NULL)
	{
		free(buffer);
		free(parsedRequest);
		return;
	}

	for (size_t step = 0; step != 2; ++step)
	{
		HRESULT expectedResult = (step == 0) ? FL_HTTP_UT_RESULT_SUCCESS : FL_HTTP_UT_RESULT_INVALID_DATA;

		// The request line.
		{
			size_t lineSize = FL_HTTP_MAX_REQUEST_LINE_SIZE + step;
			size_t targetSize = lineSize - requestLineOverheadSize;
			memcpy(buffer, requestLinePrefix, sizeof(requestLinePrefix) - 1);
			memset(buffer + (sizeof(requestLinePrefix) - 1), 'a', targetSize);
			memcpy(buffer + (sizeof(requestLinePrefix) - 1) + targetSize, requestLineSuffix, sizeof(requestLineSuffix) - 1);
			memcpy(buffer + lineSize, "\r\n\r\n", 4);
			FlHttpUtExpectSameLimitResult(testCount, failCount, parsedRequest, lineSize + 4, buffer, expectedResult, (step == 0) ? "FlHttpUtHeaderLimits_RequestLineAtLimit" : "FlHttpUtHeaderLimits_RequestLineOverLimit");
		}

		// The number of field lines.
		{
			size_t offset = requestLineSize;
			memcpy(buffer, requestLine, requestLineSize);
			for (size_t i = 0; i != FL_HTTP_MAX_FIELD_LINE_COUNT + step; ++i)
			{
				offset = FlHttpUtAppendFieldLine(buffer, offset, 4);
			}
			memcpy(buffer + offset, "\r\n", 2);
			FlHttpUtExpectSameLimitResult(testCount, failCount, parsedRequest, offset + 2, buffer, expectedResult, (step == 0) ? "FlHttpUtHeaderLimits_FieldLineCountAtLimit" : "FlHttpUtHeaderLimits_FieldLineCountOverLimit");
		}

		// The number of field lines reached with continuation lines.
		{
			static const char foldedFieldLine[] = "X:a\r\n";
			size_t offset = requestLineSize;
			memcpy(buffer, requestLine, requestLineSize);
			memcpy(buffer + offset, foldedFieldLine, sizeof(foldedFieldLine) - 1);
			offset += sizeof(foldedFieldLine) - 1;
			for (size_t i = 0; i != FL_HTTP_MAX_FIELD_LINE_COUNT - 1 + step; ++i)
			{
				memcpy(buffer + offset, continuationLine, sizeof(continuationLine) - 1);
				offset += sizeof(continuationLine) - 1;
			}
			memcpy(buffer + offset, "\r\n", 2);
			FlHttpUtExpectSameLimitResult(testCount, failCount, parsedRequest, offset + 2, buffer, expectedResult, (step == 0) ? "FlHttpUtHeaderLimits_ContinuationLineCountAtLimit" : "FlHttpUtHeaderLimits_ContinuationLineCountOverLimit");
		}

		// The size of the header section, filled with many field lines.
		{
			memcpy(buffer, requestLine, requestLineSize);
			size_t offset = FlHttpUtFillWithFieldLines(buffer, requestLineSize, FL_HTTP_MAX_HEADER_SECTION_SIZE + step - 2);
			memcpy(buffer + offset, "\r\n", 2);
			FlHttpUtExpectSameLimitResult(testCount, failCount, parsedRequest, offset + 2, buffer, expectedResult, (step == 0) ? "FlHttpUtHeaderLimits_HeaderSectionSizeAtLimit" : "FlHttpUtHeaderLimits_HeaderSectionSizeOverLimit");
		}

		// The size of the header section, filled with a single field line.
		{
			memcpy(buffer, requestLine, requestLineSize);
			size_t offset = FlHttpUtAppendFieldLine(buffer, requestLineSize, FL_HTTP_MAX_HEADER_SECTION_SIZE + step - requestLineSize - 4);
			memcpy(buffer + offset, "\r\n", 2);
			FlHttpUtExpectSameLimitResult(testCount, failCount, parsedRequest, offset + 2, buffer, expectedResult, (step == 0) ? "FlHttpUtHeaderLimits_SingleFieldLineAtSectionLimit" : "FlHttpUtHeaderLimits_SingleFieldLineOverSectionLimit");
		}
	}

	free(buffer);
	free(parsedRequest);
}

// Parses a request with a buffer of exactly FL_HTTP_MAX_PARSED_REQUEST_SIZE bytes and checks that it is
// accepted whole and gives a well formed parsed request that fits in the buffer.
static void FlHttpUtExpectWithinMaximumSize(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_REQUEST_SIZE) FlHttpParsedRequest* parsedRequestBuffer, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_z_ const char* testName)
{
	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result = FlHttpUtParseHeaderOnce(requestDataSize, requestData, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequestBuffer, &parsedRequestSize);
	int isCorrect = result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == requestDataSize && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequestBuffer);

	++(*testCount);
	if (!isCorrect)
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX, parsed request size %zu of at most %zu\n", testName, (unsigned long)result, parsedRequestSize, (size_t)FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	}
}

/*
	The requests that come closest to FL_HTTP_MAX_PARSED_REQUEST_SIZE.

	FlHttp.h states that a buffer of FL_HTTP_MAX_PARSED_REQUEST_SIZE bytes holds the parsed form of
	every request that the function accepts. The bound is approached by the requests that give the most
	output for the bytes of their header section: the most field lines of the shortest form, whose empty
	values need the most padding, the most distinct names, the most continuation lines, a header section
	at its limit filled by a single value, and a request line at its limit. Each one must fit.
*/
static void FlHttpUtHeaderMaximumSize(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char shortRequestLine[] = "A / HTTP/1.1\n";
	static const char shortestFieldLine[] = "a:\n";
	static const char shortContinuationLine[] = " b\n";
	static const char foldedFieldLine[] = "X:a\n";
	static const char requestLine[] = "GET / HTTP/1.1\r\n";
	size_t shortRequestLineSize = sizeof(shortRequestLine) - 1;
	size_t requestLineSize = sizeof(requestLine) - 1;

	char* buffer = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(buffer != NULL && parsedRequest != NULL, "FlHttpUtHeaderMaximumSize_BufferAllocation");
	if (buffer == NULL || parsedRequest == NULL)
	{
		free(buffer);
		free(parsedRequest);
		return;
	}

	// The maximum number of the shortest field lines, which have empty values.
	{
		size_t offset = shortRequestLineSize;
		memcpy(buffer, shortRequestLine, shortRequestLineSize);
		for (size_t i = 0; i != FL_HTTP_MAX_FIELD_LINE_COUNT; ++i)
		{
			memcpy(buffer + offset, shortestFieldLine, sizeof(shortestFieldLine) - 1);
			offset += sizeof(shortestFieldLine) - 1;
		}
		buffer[offset] = '\n';
		FlHttpUtExpectWithinMaximumSize(testCount, failCount, parsedRequest, offset + 1, buffer, "FlHttpUtHeaderMaximumSize_ShortestFieldLines");
	}

	// The maximum number of distinct names, followed by the shortest field lines up to the maximum
	// number of field lines.
	{
		size_t offset = shortRequestLineSize;
		memcpy(buffer, shortRequestLine, shortRequestLineSize);
		for (size_t nameIndex = 0; nameIndex != FL_HTTP_MAX_HEADER_COUNT - 1; ++nameIndex)
		{
			offset = FlHttpUtAppendNumberedFieldLine(buffer, offset, 'H', nameIndex);
		}
		for (size_t i = FL_HTTP_MAX_HEADER_COUNT - 1; i != FL_HTTP_MAX_FIELD_LINE_COUNT; ++i)
		{
			memcpy(buffer + offset, shortestFieldLine, sizeof(shortestFieldLine) - 1);
			offset += sizeof(shortestFieldLine) - 1;
		}
		buffer[offset] = '\n';
		FlHttpUtExpectWithinMaximumSize(testCount, failCount, parsedRequest, offset + 1, buffer, "FlHttpUtHeaderMaximumSize_DistinctNamesAndShortestFieldLines");
	}

	// The maximum number of continuation lines.
	{
		size_t offset = shortRequestLineSize;
		memcpy(buffer, shortRequestLine, shortRequestLineSize);
		memcpy(buffer + offset, foldedFieldLine, sizeof(foldedFieldLine) - 1);
		offset += sizeof(foldedFieldLine) - 1;
		for (size_t i = 0; i != FL_HTTP_MAX_FIELD_LINE_COUNT - 1; ++i)
		{
			memcpy(buffer + offset, shortContinuationLine, sizeof(shortContinuationLine) - 1);
			offset += sizeof(shortContinuationLine) - 1;
		}
		buffer[offset] = '\n';
		FlHttpUtExpectWithinMaximumSize(testCount, failCount, parsedRequest, offset + 1, buffer, "FlHttpUtHeaderMaximumSize_ContinuationLines");
	}

	// A header section at its limit, filled by a single value.
	{
		memcpy(buffer, requestLine, requestLineSize);
		size_t offset = FlHttpUtAppendFieldLine(buffer, requestLineSize, FL_HTTP_MAX_HEADER_SECTION_SIZE - requestLineSize - 4);
		memcpy(buffer + offset, "\r\n", 2);
		FlHttpUtExpectWithinMaximumSize(testCount, failCount, parsedRequest, offset + 2, buffer, "FlHttpUtHeaderMaximumSize_SingleValue");
	}

	// The maximum number of distinct names, followed by long field lines up to the header section limit.
	{
		size_t offset = requestLineSize;
		memcpy(buffer, requestLine, requestLineSize);
		for (size_t nameIndex = 0; nameIndex != FL_HTTP_MAX_HEADER_COUNT - 1; ++nameIndex)
		{
			offset = FlHttpUtAppendNumberedFieldLine(buffer, offset, 'H', nameIndex);
		}
		offset = FlHttpUtFillWithFieldLines(buffer, offset, FL_HTTP_MAX_HEADER_SECTION_SIZE - 2);
		memcpy(buffer + offset, "\r\n", 2);
		FlHttpUtExpectWithinMaximumSize(testCount, failCount, parsedRequest, offset + 2, buffer, "FlHttpUtHeaderMaximumSize_DistinctNamesAndLongValues");
	}

	// A request line at its limit.
	{
		static const char requestLinePrefix[] = "GET /";
		static const char requestLineSuffix[] = " HTTP/1.1";
		size_t targetSize = FL_HTTP_MAX_REQUEST_LINE_SIZE - (sizeof(requestLinePrefix) - 1) - (sizeof(requestLineSuffix) - 1);
		memcpy(buffer, requestLinePrefix, sizeof(requestLinePrefix) - 1);
		memset(buffer + (sizeof(requestLinePrefix) - 1), 'a', targetSize);
		memcpy(buffer + (sizeof(requestLinePrefix) - 1) + targetSize, requestLineSuffix, sizeof(requestLineSuffix) - 1);
		memcpy(buffer + FL_HTTP_MAX_REQUEST_LINE_SIZE, "\r\n\r\n", 4);
		FlHttpUtExpectWithinMaximumSize(testCount, failCount, parsedRequest, FL_HTTP_MAX_REQUEST_LINE_SIZE + 4, buffer, "FlHttpUtHeaderMaximumSize_RequestLine");
	}

	free(buffer);
	free(parsedRequest);
}

/*
	A continuation context that this parser did not produce is rejected instead of being trusted.

	The context is memory of the caller, so a context of the length parser, a corrupted context, a
	context that the header parser left complete but that is given to the length parser, and request
	data that the caller changed between calls must all be answered with a documented result, and must
	never make the parser read or write outside its buffers.
*/
static void FlHttpUtHeaderContextRejected(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char message[] = "GET /index.html HTTP/1.1\r\nHost: example.org\r\n\r\n";
	size_t messageSize = sizeof(message) - 1;

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtHeaderContextRejected_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	FlHttpRequestHeaderParsingContinuationContext parsingContinuationContext;
	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result;

	// A context of the length parser that waits for the bytes of a message body, which is a state the
	// header parser never leaves a context in.
	{
		static const char bodyMessage[] = "POST /a HTTP/1.1\r\nContent-Length: 10\r\n\r\n0123456789";
		size_t bodyMessageSize = sizeof(bodyMessage) - 1;
		FlHttpParsingContinuationContext requestParsingContext;
		memset(&requestParsingContext, 0, sizeof(requestParsingContext));
		result = FlHttpParseRequestLength(bodyMessageSize - 4, bodyMessage, &parsedDataSize, &requestParsingContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtHeaderContextRejected_BodyStateSetup");

		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		parsingContinuationContext.requestParsingContext = requestParsingContext;
		result = FlHttpParseRequestHeader(bodyMessageSize, bodyMessage, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderContextRejected_BodyState");
	}

	// A context claiming to have parsed more than the buffer holds.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	parsingContinuationContext.requestParsingContext.parsedSize = messageSize + 1;
	result = FlHttpParseRequestHeader(messageSize, message, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderContextRejected_ParsedPastBuffer");

	// A context that the header parser left with a complete header section belongs to the header
	// parser only.
	FlHttpRequestHeaderParsingContinuationContext completeContext;
	memset(&completeContext, 0, sizeof(completeContext));
	result = FlHttpParseRequestHeader(messageSize, message, &parsedDataSize, &completeContext, 0, NULL, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER, "FlHttpUtHeaderContextRejected_CompleteStateSetup");
	{
		FlHttpParsingContinuationContext requestParsingContext = completeContext.requestParsingContext;
		size_t requestSize = FL_HTTP_UT_POISON_SIZE;
		result = FlHttpParseRequestLength(messageSize, message, &requestSize, &requestParsingContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && requestSize == 0, "FlHttpUtHeaderContextRejected_CompleteStateGivenToLengthParser");
	}

	// Request data that the caller changed after the size was reported is walked again, and a header
	// section that is no longer one is rejected without anything being written.
	{
		static const char hostFieldPrefix[] = "GET /index.html HTTP/1.1\r\nHost";
		char changedMessage[sizeof(message)];
		memcpy(changedMessage, message, sizeof(message));

		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		result = FlHttpParseRequestHeader(messageSize, changedMessage, &parsedDataSize, &parsingContinuationContext, 0, NULL, &parsedRequestSize);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER, "FlHttpUtHeaderContextRejected_ChangedDataSetup");

		changedMessage[sizeof(hostFieldPrefix) - 1] = ' ';
		memset(parsedRequest, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_REQUEST_SIZE);
		result = FlHttpParseRequestHeader(messageSize, changedMessage, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderContextRejected_ChangedData");
		FL_UT_CHECK(FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, FL_HTTP_UT_POISON_BYTE), "FlHttpUtHeaderContextRejected_ChangedDataNothingWritten");
	}

	// Contexts filled with arbitrary bytes must always be answered with one of the documented results,
	// with sizes the buffers hold, and with a well formed parsed request when one is written. Two of
	// every three contexts get the state of a real context, one waiting in the header section and one
	// with the header section complete, and offsets within the message, so that the arbitrary bytes
	// also reach the parts of the parser behind the checks of the context.
	{
		FlHttpRequestHeaderParsingContinuationContext headerSectionContext;
		memset(&headerSectionContext, 0, sizeof(headerSectionContext));
		result = FlHttpParseRequestHeader(messageSize - 4, message, &parsedDataSize, &headerSectionContext, 0, NULL, &parsedRequestSize);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtHeaderContextRejected_HeaderSectionStateSetup");

		uint32_t randomState = 0x2545F491U;
		size_t incorrectResultCount = 0;
		size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;
		for (size_t iteration = 0; iteration != FL_HTTP_UT_RANDOM_CONTEXT_COUNT; ++iteration)
		{
			uint8_t contextBytes[sizeof(FlHttpRequestHeaderParsingContinuationContext)];
			for (size_t i = 0; i != sizeof(contextBytes); ++i)
			{
				contextBytes[i] = (uint8_t)(FlHttpUtNextRandomValue(&randomState) & 0xFF);
			}
			memcpy(&parsingContinuationContext, contextBytes, sizeof(parsingContinuationContext));

			FlHttpParsingContinuationContext* requestParsingContext = &parsingContinuationContext.requestParsingContext;
			if ((iteration % 3) != 0)
			{
				requestParsingContext->parsingState = ((iteration % 3) == 1) ? headerSectionContext.requestParsingContext.parsingState : completeContext.requestParsingContext.parsingState;
				requestParsingContext->parsedSize %= messageSize + 1;
				requestParsingContext->sectionOffset %= requestParsingContext->parsedSize + 1;
				requestParsingContext->fieldLineCount %= FL_HTTP_MAX_FIELD_LINE_COUNT + 1;
			}

			parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			parsedRequestSize = FL_HTTP_UT_POISON_SIZE;
			result = FlHttpParseRequestHeader(messageSize, message, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
			if (result == FL_HTTP_UT_RESULT_INVALID_DATA)
			{
				if (parsedDataSize != 0 || parsedRequestSize != 0)
				{
					++incorrectResultCount;
				}
			}
			else if (result == FL_HTTP_UT_RESULT_MORE_DATA)
			{
				if (parsedDataSize > messageSize || parsedRequestSize != 0)
				{
					++incorrectResultCount;
				}
			}
			else if (result == FL_HTTP_UT_RESULT_SUCCESS)
			{
				if (parsedDataSize > messageSize || !FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequest))
				{
					++incorrectResultCount;
				}
			}
			else
			{
				++incorrectResultCount;
			}

			// The generator is seeded with a fixed value, so the iteration index reproduces the exact
			// context bytes that went wrong.
			if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION && incorrectResultCount != 0)
			{
				firstFailingIteration = iteration;
			}
		}

		if (firstFailingIteration != FL_HTTP_UT_NO_FAILING_ITERATION)
		{
			printf("FAIL [FlHttpUtHeaderContextRejected_ArbitraryBytes]: first failing iteration %zu\n", firstFailingIteration);
		}
		FL_UT_CHECK(incorrectResultCount == 0, "FlHttpUtHeaderContextRejected_ArbitraryBytes");
	}

	free(parsedRequest);
}

#ifdef _WIN32

/*
	Calls the header parser on buffers of the guarded memory regions of the buffer bounds case of the
	header parser and returns a non-zero value when the call returned. Zero is returned when the parser
	read or wrote a page that can not be accessed, which is an access outside the buffers it was given.

	Structured exception handling is what turns such an access into a return value. With a compiler
	that does not have it the access violation ends the test process instead, which fails the test run
	all the same.
*/
static int FlHttpUtParseHeaderGuarded(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t parsedRequestBufferSize, _Out_writes_bytes_to_opt_(parsedRequestBufferSize, *parsedRequestSize) FlHttpParsedRequest* parsedRequestBuffer, _Out_ HRESULT* result, _Out_ size_t* parsedDataSize, _Out_ size_t* parsedRequestSize)
{
	*result = FL_HTTP_UT_RESULT_INVALID_DATA;
	*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	*parsedRequestSize = FL_HTTP_UT_POISON_SIZE;
#ifdef _MSC_VER
	__try
	{
		*result = FlHttpUtParseHeaderOnce(requestDataSize, requestData, parsedDataSize, parsedRequestBufferSize, parsedRequestBuffer, parsedRequestSize);
	}
	__except ((GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
	{
		return 0;
	}
	return 1;
#else
	*result = FlHttpUtParseHeaderOnce(requestDataSize, requestData, parsedDataSize, parsedRequestBufferSize, parsedRequestBuffer, parsedRequestSize);
	return 1;
#endif // _MSC_VER
}

/*
	Parses the data of every reference request, and every prefix of the shorter ones, from buffers that
	touch the pages around the data pages of a guarded region, into a parsed request buffer that ends
	at the last byte of the output pages of another guarded region.

	The data is placed so that it ends at the last byte of its pages and so that it begins at their
	first byte, so that a read of one byte after or before it is a read of a page that can not be
	accessed. The parsed request buffer is exactly as large as the parsed request, so a write of one
	byte past it is a write to a page that can not be accessed. The beginning of the parsed request
	must be aligned, so the few bytes between the end of an unaligned parsed request and the end of the
	pages are filled with a pattern and checked instead. Every result is compared with the result of
	parsing the same bytes where they lie in the reference data, into an ordinary buffer.
*/
static void FlHttpUtCheckHeaderBuffersInsideGuardedRegions(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t dataRegionSize, _Inout_updates_bytes_(dataRegionSize) uint8_t* dataBegin, _In_ size_t outputRegionSize, _Inout_updates_bytes_(outputRegionSize) uint8_t* outputBegin, _In_ size_t textBufferSize, _Out_writes_(textBufferSize) char* expectedText, _Out_writes_(textBufferSize) char* guardedText)
{
	uint8_t* dataEnd = dataBegin + dataRegionSize;
	uint8_t* outputEnd = outputBegin + outputRegionSize;
	size_t outsideAccessCount = 0;
	size_t mismatchCount = 0;
	size_t firstFailingEntry = FL_HTTP_UT_NO_FAILING_ITERATION;

	for (size_t n = FlHttpUtParsedRequestCount, i = 0; i < n; i++)
	{
		const FlHttpUtParsedRequest* reference = &FlHttpUtParsedRequests[i];
		size_t failureCountBeforeEntry = outsideAccessCount + mismatchCount;
		size_t smallestPrefixSize = (reference->dataSize <= FL_HTTP_UT_GUARDED_PREFIX_DATA_SIZE) ? 0 : reference->dataSize;

		for (size_t prefixSize = smallestPrefixSize; prefixSize <= reference->dataSize; ++prefixSize)
		{
			// The expected result is parsed into the beginning of the output pages, which are
			// accessible, and is kept as text before the guarded calls use the same pages.
			size_t expectedDataSize = 0;
			size_t expectedRequestSize = 0;
			size_t expectedTextLength = 0;
			HRESULT expectedResult = FlHttpUtParseHeaderOnce(prefixSize, reference->data, &expectedDataSize, outputRegionSize, (FlHttpParsedRequest*)outputBegin, &expectedRequestSize);
			if (expectedResult == FL_HTTP_UT_RESULT_SUCCESS && !FlHttpUtFormatParsedRequest((const FlHttpParsedRequest*)outputBegin, textBufferSize, expectedText, &expectedTextLength))
			{
				++mismatchCount;
				continue;
			}

			size_t parsedRequestBufferSize = (expectedResult == FL_HTTP_UT_RESULT_SUCCESS) ? expectedRequestSize : 0;
			size_t alignedBufferSize = ((parsedRequestBufferSize + (sizeof(size_t) - 1)) / sizeof(size_t)) * sizeof(size_t);
			uint8_t* parsedRequestBuffer = outputEnd - alignedBufferSize;

			for (size_t placement = 0; placement != 2; ++placement)
			{
				uint8_t* guardedData = (placement == 0) ? (dataEnd - prefixSize) : dataBegin;
				memcpy(guardedData, reference->data, prefixSize);
				memset(parsedRequestBuffer, FL_HTTP_UT_POISON_BYTE, alignedBufferSize);

				HRESULT result = FL_HTTP_UT_RESULT_INVALID_DATA;
				size_t parsedDataSize = 0;
				size_t parsedRequestSize = 0;
				if (!FlHttpUtParseHeaderGuarded(prefixSize, guardedData, parsedRequestBufferSize, (parsedRequestBufferSize != 0) ? (FlHttpParsedRequest*)parsedRequestBuffer : NULL, &result, &parsedDataSize, &parsedRequestSize))
				{
					++outsideAccessCount;
				}
				else if (result != expectedResult || parsedDataSize != expectedDataSize || parsedRequestSize != expectedRequestSize)
				{
					++mismatchCount;
				}
				else if (result == FL_HTTP_UT_RESULT_SUCCESS)
				{
					size_t guardedTextLength = 0;
					const FlHttpParsedRequest* guardedRequest = (const FlHttpParsedRequest*)parsedRequestBuffer;
					if (!FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, guardedRequest) ||
						!FlHttpUtFormatParsedRequest(guardedRequest, textBufferSize, guardedText, &guardedTextLength) ||
						guardedTextLength != expectedTextLength ||
						memcmp(guardedText, expectedText, expectedTextLength) != 0 ||
						!FlHttpUtIsFilledWith(alignedBufferSize - parsedRequestBufferSize, parsedRequestBuffer + parsedRequestBufferSize, FL_HTTP_UT_POISON_BYTE))
					{
						++mismatchCount;
					}
				}
			}
		}

		if (firstFailingEntry == FL_HTTP_UT_NO_FAILING_ITERATION && (outsideAccessCount + mismatchCount) != failureCountBeforeEntry)
		{
			firstFailingEntry = i;
		}
	}

	if (firstFailingEntry != FL_HTTP_UT_NO_FAILING_ITERATION)
	{
		printf("FAIL [FlHttpUtHeaderBuffersGuarded]: %zu accesses outside the buffers and %zu differing results, first failing reference entry %zu\n", outsideAccessCount, mismatchCount, firstFailingEntry);
	}
	FL_UT_CHECK(outsideAccessCount == 0, "FlHttpUtHeaderBuffersGuarded_NoAccessOutsideBuffers");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtHeaderBuffersGuarded_SameResultAsUnguarded");
}

/*
	The header parser never reads outside the request data and never writes outside the buffer of the
	parsed request.

	FlHttp.h states that the function never reads outside the range of the request data, and that the
	parsed request lies within the first parsedRequestSize bytes of its buffer. An access that stays
	inside the memory of the test process is invisible to every other case, so this one reserves two
	memory regions whose first and last pages can not be accessed, one for the request data and one
	for the parsed request, and makes only the pages between them accessible.
*/
static void FlHttpUtHeaderBuffersGuarded(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	SYSTEM_INFO systemInformation;
	GetSystemInfo(&systemInformation);
	size_t pageSize = (size_t)systemInformation.dwPageSize;

	size_t largestDataSize = 1;
	for (size_t n = FlHttpUtParsedRequestCount, i = 0; i < n; i++)
	{
		if (FlHttpUtParsedRequests[i].dataSize > largestDataSize)
		{
			largestDataSize = FlHttpUtParsedRequests[i].dataSize;
		}
	}
	size_t dataRegionSize = ((largestDataSize + pageSize - 1) / pageSize) * pageSize;
	size_t outputRegionSize = ((FL_HTTP_MAX_PARSED_REQUEST_SIZE + pageSize - 1) / pageSize) * pageSize;

	uint8_t* dataRegion = (uint8_t*)VirtualAlloc(NULL, dataRegionSize + (2 * pageSize), MEM_RESERVE, PAGE_NOACCESS);
	uint8_t* outputRegion = (uint8_t*)VirtualAlloc(NULL, outputRegionSize + (2 * pageSize), MEM_RESERVE, PAGE_NOACCESS);
	char* expectedText = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	char* guardedText = (char*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FL_UT_CHECK(dataRegion != NULL && outputRegion != NULL, "FlHttpUtHeaderBuffersGuarded_RegionReservation");
	FL_UT_CHECK(expectedText != NULL && guardedText != NULL, "FlHttpUtHeaderBuffersGuarded_TextAllocation");

	if (dataRegion != NULL && outputRegion != NULL && expectedText != NULL && guardedText != NULL)
	{
		uint8_t* dataBegin = (uint8_t*)VirtualAlloc(dataRegion + pageSize, dataRegionSize, MEM_COMMIT, PAGE_READWRITE);
		uint8_t* outputBegin = (uint8_t*)VirtualAlloc(outputRegion + pageSize, outputRegionSize, MEM_COMMIT, PAGE_READWRITE);
		FL_UT_CHECK(dataBegin != NULL && outputBegin != NULL, "FlHttpUtHeaderBuffersGuarded_PageCommit");
		if (dataBegin != NULL && outputBegin != NULL)
		{
			FlHttpUtCheckHeaderBuffersInsideGuardedRegions(testCount, failCount, dataRegionSize, dataBegin, outputRegionSize, outputBegin, FL_HTTP_UT_BUILD_BUFFER_SIZE, expectedText, guardedText);
		}
	}

	if (dataRegion != NULL)
	{
		BOOL isRegionReleased = VirtualFree(dataRegion, 0, MEM_RELEASE);
		FL_UT_CHECK(isRegionReleased, "FlHttpUtHeaderBuffersGuarded_DataRegionRelease");
	}
	if (outputRegion != NULL)
	{
		BOOL isRegionReleased = VirtualFree(outputRegion, 0, MEM_RELEASE);
		FL_UT_CHECK(isRegionReleased, "FlHttpUtHeaderBuffersGuarded_OutputRegionRelease");
	}
	free(expectedText);
	free(guardedText);
}

#endif // _WIN32

#ifdef NDEBUG

/*
	Parameters that do not meet the requirements of FlHttp.h, which the header parser reports as
	invalid data instead of using them.

	The parser also asserts these requirements, and a failed assertion ends the test process, so this
	case exists only in a build without assertions, which is a build that defines NDEBUG.
*/
static void FlHttpUtHeaderNullParameters(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char message[] = "GET / HTTP/1.1\r\n\r\n";
	size_t messageSize = sizeof(message) - 1;

	uint8_t* buffer = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE + sizeof(size_t));
	FL_UT_CHECK(buffer != NULL, "FlHttpUtHeaderNullParameters_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)buffer;

	FlHttpRequestHeaderParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	size_t parsedRequestSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result;

	result = FlHttpParseRequestHeader(messageSize, message, NULL, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedRequestSize == 0, "FlHttpUtHeaderNullParameters_ParsedDataSize");

	result = FlHttpParseRequestHeader(messageSize, message, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, NULL);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0, "FlHttpUtHeaderNullParameters_ParsedRequestSize");

	result = FlHttpParseRequestHeader(messageSize, message, &parsedDataSize, NULL, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderNullParameters_Context");

	result = FlHttpParseRequestHeader(messageSize, NULL, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderNullParameters_RequestData");

	result = FlHttpParseRequestHeader(messageSize, message, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, NULL, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderNullParameters_ParsedRequestBuffer");

	result = FlHttpParseRequestHeader(messageSize, message, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, (FlHttpParsedRequest*)(buffer + 1), &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedRequestSize == 0, "FlHttpUtHeaderNullParameters_MisalignedBuffer");

	// The context was not used by any of those calls, so it still begins a new request.
	result = FlHttpParseRequestHeader(messageSize, message, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == messageSize && FlHttpUtIsParsedRequestWellFormed(parsedRequestSize, parsedRequest), "FlHttpUtHeaderNullParameters_ContextStillUsable");

	free(buffer);
}

#endif // NDEBUG

// ---------------------------------------------------------------------------
// Test helpers of the message body readers
// ---------------------------------------------------------------------------

// Size of the line terminator that FlHttpSeekToNextRequestChunk reports on success.
#define FL_HTTP_UT_CHUNK_DATA_TERMINATOR_SIZE 2

// Size of the shortest complete chunk size line, a single digit followed by its line terminator.
#define FL_HTTP_UT_SHORTEST_CHUNK_SIZE_LINE_SIZE 3

// Size of the text that the formatting helpers of the chunk and trailer cases write.
#define FL_HTTP_UT_FORMATTED_BODY_TEXT_SIZE 0x400

// Number of random chunk size lines of the chunk size line differential case.
#define FL_HTTP_UT_RANDOM_CHUNK_LINE_COUNT 20000

// Largest size of a random chunk size line, its line terminator included. A line this short holds
// fewer semicolons than FL_HTTP_MAX_CHUNK_EXTENSION_COUNT, so the limit that only FlHttpParseRequestChunk
// has never decides the result of a random line.
#define FL_HTTP_UT_RANDOM_CHUNK_LINE_MAX_SIZE 0x20

// Largest number of hexadecimal digits that a random chunk size line begins with.
#define FL_HTTP_UT_RANDOM_CHUNK_LINE_MAX_DIGIT_COUNT 3

// Largest chunk size of a random chunk size line whose whole request the differential case builds.
#define FL_HTTP_UT_RANDOM_CHUNK_MAX_DATA_SIZE 0x1000

// Largest number of values of a field of a hand made parsed request, and of fields of one.
#define FL_HTTP_UT_HAND_MADE_VALUE_COUNT 2
#define FL_HTTP_UT_HAND_MADE_FIELD_COUNT 3

// Size of the buffer that a hand made parsed request is written in.
#define FL_HTTP_UT_HAND_MADE_BUFFER_SIZE 0x400

// Number of chunks whose extensions FlHttpUtFrameWithPipeline records, and size of the text it records
// for each of them and for the trailer section.
#define FL_HTTP_UT_PIPELINE_CHUNK_COUNT 8
#define FL_HTTP_UT_PIPELINE_TEXT_SIZE 0x100

// Number of seed requests of the mutation sweeps of the message body readers.
#define FL_HTTP_UT_BODY_SEED_REQUEST_COUNT 4

// Number of seed trailer sections of the mutation sweep of the trailer parser.
#define FL_HTTP_UT_TRAILER_SEED_COUNT 4

// Number of chunk size lines of a request of the templated chunked request test, the last chunk
// included.
#define FL_HTTP_UT_TEMPLATED_REQUEST_CHUNK_COUNT 5

// The result a function must return for an entry of a table of messages. A table of static storage
// duration can not hold the HRESULT itself, because HRESULT_FROM_WIN32 is a function and not a constant
// expression on some targets, so the table holds this value, which FlHttpUtGetExpectedResult turns into
// the HRESULT.
typedef enum FL_HTTP_UT_EXPECTED_RESULT
{
	FL_HTTP_UT_EXPECT_SUCCESS = 0,
	FL_HTTP_UT_EXPECT_MORE_DATA = 1,
	FL_HTTP_UT_EXPECT_INVALID_DATA = 2
} FL_HTTP_UT_EXPECTED_RESULT;

// A message, the result a function must return for it, and the name of the check made with it.
typedef struct
{
	const char* text;
	FL_HTTP_UT_EXPECTED_RESULT expectedResult;
	const char* testName;
} FlHttpUtTextResultExpectation;

// Returns the HRESULT of an expected result of a table entry.
static HRESULT FlHttpUtGetExpectedResult(_In_ FL_HTTP_UT_EXPECTED_RESULT expectedResult)
{
	switch (expectedResult)
	{
		case FL_HTTP_UT_EXPECT_SUCCESS:
			return FL_HTTP_UT_RESULT_SUCCESS;
		case FL_HTTP_UT_EXPECT_MORE_DATA:
			return FL_HTTP_UT_RESULT_MORE_DATA;
		default:
			return FL_HTTP_UT_RESULT_INVALID_DATA;
	}
}

/*
	Applies one to three random mutations to a message in a buffer of FL_HTTP_UT_MUTATION_BUFFER_SIZE
	bytes and returns the new size of the message. A mutation replaces a byte with a random byte,
	truncates the message at a random position, or inserts a random byte at a random position, as the
	mutation sweeps of FlHttpParseRequestLength and FlHttpParseRequestHeader do.
*/
static size_t FlHttpUtMutateMessage(_Inout_updates_bytes_(FL_HTTP_UT_MUTATION_BUFFER_SIZE) uint8_t* buffer, _In_ size_t messageSize, _Inout_ uint32_t* randomState)
{
	size_t mutationCount = 1 + (FlHttpUtNextRandomValue(randomState) % 3);
	for (size_t mutation = 0; mutation != mutationCount; ++mutation)
	{
		uint32_t mutationKind = FlHttpUtNextRandomValue(randomState) % 3;
		if (mutationKind == 0 && messageSize != 0)
		{
			size_t position = FlHttpUtNextRandomValue(randomState) % messageSize;
			buffer[position] = (uint8_t)(FlHttpUtNextRandomValue(randomState) & 0xFF);
		}
		else if (mutationKind == 1 && messageSize != 0)
		{
			messageSize = FlHttpUtNextRandomValue(randomState) % messageSize;
		}
		else if (messageSize != FL_HTTP_UT_MUTATION_BUFFER_SIZE)
		{
			size_t position = (messageSize == 0) ? 0 : (FlHttpUtNextRandomValue(randomState) % messageSize);
			memmove(buffer + position + 1, buffer + position, messageSize - position);
			buffer[position] = (uint8_t)(FlHttpUtNextRandomValue(randomState) & 0xFF);
			++messageSize;
		}
	}
	return messageSize;
}

/*
	Copies one of the seed requests of the mutation sweeps of the message body readers to a buffer of
	FL_HTTP_UT_MUTATION_BUFFER_SIZE bytes, mutates it, and returns its size.

	Between them the seeds frame their message bodies in every way FlHttp.h describes: by a
	Content-Length field and followed by the next request, by chunks with extensions and a trailer
	section, by nothing at all, and by chunks with a folded trailer field.
*/
static size_t FlHttpUtBuildMutatedBodyRequest(_In_ size_t iteration, _Out_writes_bytes_(FL_HTTP_UT_MUTATION_BUFFER_SIZE) uint8_t* buffer, _Inout_ uint32_t* randomState)
{
	static const char seedRequests[FL_HTTP_UT_BODY_SEED_REQUEST_COUNT][128] =
	{
		"POST /upload HTTP/1.1\r\nHost: example.org\r\nContent-Length: 5\r\n\r\nHELLOGET / HTTP/1.1\r\n\r\n",
		"POST /upload HTTP/1.1\r\nTransfer-Encoding: gzip, chunked\r\n\r\n5;e=1\r\nHELLO\r\n3\r\nabc\r\n0;last\r\nX-Sum: 1\r\n\r\n",
		"GET /index.html HTTP/1.0\r\nHost: example.org\r\n\r\n",
		"PUT /a HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n1a\r\nabcdefghijklmnopqrstuvwxyz\r\n0\r\nA: 1\r\n b\r\n\r\n"
	};

	const char* seedRequest = seedRequests[iteration % FL_HTTP_UT_BODY_SEED_REQUEST_COUNT];
	size_t seedRequestSize = strlen(seedRequest);
	memcpy(buffer, seedRequest, seedRequestSize);
	return FlHttpUtMutateMessage(buffer, seedRequestSize, randomState);
}

// Returns a non-zero value when a text of the given length is the null terminated expected text.
static int FlHttpUtIsTextEqual(_In_ size_t textLength, _In_reads_(textLength) const char* text, _In_z_ const char* expectedText)
{
	return textLength == strlen(expectedText) && memcmp(text, expectedText, textLength) == 0;
}

// Returns a non-zero value when a text of the given length begins with the null terminated prefix and
// ends with the null terminated suffix, without the two overlapping.
static int FlHttpUtHasPrefixAndSuffix(_In_ size_t textLength, _In_reads_(textLength) const char* text, _In_z_ const char* prefix, _In_z_ const char* suffix)
{
	size_t prefixLength = strlen(prefix);
	size_t suffixLength = strlen(suffix);
	return textLength >= prefixLength + suffixLength && memcmp(text, prefix, prefixLength) == 0 && memcmp(text + (textLength - suffixLength), suffix, suffixLength) == 0;
}

// Parses a chunk size line with a continuation context that has been filled with zero bytes, which is
// the single call form of the chunk parsing operation. The outputs are filled with poison values first,
// so that a call that fails to write them is noticed.
static HRESULT FlHttpUtParseChunkOnce(_In_ size_t requestDataSize, _In_reads_bytes_opt_(requestDataSize) const void* requestData, _Out_ size_t* parsedDataSize, _Out_ FlHttpParsedChunk* parsedChunk)
{
	FlHttpChunkParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	memset(parsedChunk, FL_HTTP_UT_POISON_BYTE, sizeof(FlHttpParsedChunk));
	return FlHttpParseRequestChunk(requestDataSize, requestData, parsedDataSize, &parsingContinuationContext, parsedChunk);
}

/*
	Returns a non-zero value when the outputs of FlHttpParseRequestChunk have the form that FlHttp.h
	documents for the result it returned for requestDataSize bytes of data.

	On S_OK the line is at least a digit and its line terminator long and lies within the data, the
	chunk is the last chunk exactly when its size is zero, there are at most
	FL_HTTP_MAX_CHUNK_EXTENSION_COUNT extensions, every range of a name or a value lies within the first
	parsedDataSize bytes, and an extension without a value has a value offset and length of zero. On
	every other result the parsed chunk is filled with zero bytes, a rejected line reports a size of zero
	and an incomplete line reports a size within the data.
*/
static int FlHttpUtIsChunkResultWellFormed(_In_ HRESULT result, _In_ size_t requestDataSize, _In_ size_t parsedDataSize, _In_ const FlHttpParsedChunk* parsedChunk)
{
	if (result == FL_HTTP_UT_RESULT_INVALID_DATA)
	{
		return parsedDataSize == 0 && FlHttpUtIsFilledWith(sizeof(FlHttpParsedChunk), parsedChunk, 0);
	}
	if (result == FL_HTTP_UT_RESULT_MORE_DATA)
	{
		return parsedDataSize <= requestDataSize && FlHttpUtIsFilledWith(sizeof(FlHttpParsedChunk), parsedChunk, 0);
	}
	if (result != FL_HTTP_UT_RESULT_SUCCESS)
	{
		return 0;
	}

	if (parsedDataSize < FL_HTTP_UT_SHORTEST_CHUNK_SIZE_LINE_SIZE ||
		parsedDataSize > requestDataSize ||
		parsedChunk->extensionCount > FL_HTTP_MAX_CHUNK_EXTENSION_COUNT ||
		(parsedChunk->isLastChunk != 0) != (parsedChunk->chunkSize == 0))
	{
		return 0;
	}
	for (size_t n = parsedChunk->extensionCount, i = 0; i < n; i++)
	{
		const FlHttpParsedChunkExtension* extension = &parsedChunk->extensionTable[i];
		if (extension->nameOffset > parsedDataSize || extension->nameLength > parsedDataSize - extension->nameOffset)
		{
			return 0;
		}
		if (extension->hasValue != 0)
		{
			if (extension->valueOffset > parsedDataSize || extension->valueLength > parsedDataSize - extension->valueOffset)
			{
				return 0;
			}
		}
		else if (extension->valueOffset != 0 || extension->valueLength != 0)
		{
			return 0;
		}
	}
	return 1;
}

// Returns a non-zero value when two parsed chunks describe a chunk size line the same way: the same
// size, the same last chunk flag, and the same extensions at the same offsets.
static int FlHttpUtIsSameParsedChunk(_In_ const FlHttpParsedChunk* first, _In_ const FlHttpParsedChunk* second)
{
	if (first->chunkSize != second->chunkSize ||
		(first->isLastChunk != 0) != (second->isLastChunk != 0) ||
		first->extensionCount != second->extensionCount ||
		first->extensionCount > FL_HTTP_MAX_CHUNK_EXTENSION_COUNT)
	{
		return 0;
	}
	for (size_t n = first->extensionCount, i = 0; i < n; i++)
	{
		const FlHttpParsedChunkExtension* firstExtension = &first->extensionTable[i];
		const FlHttpParsedChunkExtension* secondExtension = &second->extensionTable[i];
		if (firstExtension->nameOffset != secondExtension->nameOffset ||
			firstExtension->nameLength != secondExtension->nameLength ||
			(firstExtension->hasValue != 0) != (secondExtension->hasValue != 0) ||
			firstExtension->valueOffset != secondExtension->valueOffset ||
			firstExtension->valueLength != secondExtension->valueLength)
		{
			return 0;
		}
	}
	return 1;
}

/*
	Writes the extensions of a parsed chunk as text, so that a case can compare them with the text it
	expects.

	Every extension is written in brackets, as its name and, when it has a value, an equals sign and the
	value, such as "[a=1][b][c=]". The names and the values are read at their offsets in the data that
	the chunk size line was parsed from, so a wrong offset gives a wrong text. The bytes are copied as
	they are, so the text holds every null byte of them. Returns zero when the text does not fit in the
	buffer.
*/
static int FlHttpUtFormatChunkExtensions(_In_ const void* lineData, _In_ const FlHttpParsedChunk* parsedChunk, _In_ size_t textBufferSize, _Out_writes_(textBufferSize) char* textBuffer, _Out_ size_t* textLength)
{
	const uint8_t* data = (const uint8_t*)lineData;
	*textLength = 0;
	if (textBufferSize == 0)
	{
		return 0;
	}
	textBuffer[0] = 0;

	for (size_t n = parsedChunk->extensionCount, i = 0; i < n; i++)
	{
		const FlHttpParsedChunkExtension* extension = &parsedChunk->extensionTable[i];
		if (!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "[") ||
			!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, extension->nameLength, data + extension->nameOffset))
		{
			return 0;
		}
		if (extension->hasValue != 0 &&
			(!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "=") ||
			!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, extension->valueLength, data + extension->valueOffset)))
		{
			return 0;
		}
		if (!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "]"))
		{
			return 0;
		}
	}
	return 1;
}

// A chunk size line, the data that follows it in the buffer, and what FlHttpParseRequestChunk must
// report for the line: its chunk size, and its extensions as FlHttpUtFormatChunkExtensions writes them.
typedef struct
{
	const char* lineText;
	const char* followingText;
	uint64_t expectedChunkSize;
	const char* expectedExtensionText;
	const char* testName;
} FlHttpUtChunkLineExpectation;

/*
	Parses a chunk size line in one call and checks that it is accepted with the expected size of the
	line, that the parsed chunk is well formed, and that it reports the expected chunk size and the
	expected extensions.
*/
static void FlHttpUtExpectParsedChunk(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t expectedLineSize, _In_ uint64_t expectedChunkSize, _In_ size_t expectedTextLength, _In_reads_(expectedTextLength) const char* expectedText, _In_z_ const char* testName)
{
	FlHttpParsedChunk parsedChunk;
	char text[FL_HTTP_UT_FORMATTED_BODY_TEXT_SIZE];
	size_t textLength = 0;
	size_t parsedDataSize = 0;
	HRESULT result = FlHttpUtParseChunkOnce(requestDataSize, requestData, &parsedDataSize, &parsedChunk);

	int isCorrect = result == FL_HTTP_UT_RESULT_SUCCESS &&
		parsedDataSize == expectedLineSize &&
		FlHttpUtIsChunkResultWellFormed(result, requestDataSize, parsedDataSize, &parsedChunk) &&
		parsedChunk.chunkSize == expectedChunkSize &&
		FlHttpUtFormatChunkExtensions(requestData, &parsedChunk, sizeof(text), text, &textLength) &&
		textLength == expectedTextLength &&
		memcmp(text, expectedText, textLength) == 0;

	++(*testCount);
	if (!isCorrect)
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX line size %zu chunk size 0x%llX, expected line size %zu chunk size 0x%llX\n", testName, (unsigned long)result, parsedDataSize, (unsigned long long)parsedChunk.chunkSize, expectedLineSize, (unsigned long long)expectedChunkSize);
	}
}

// Checks every entry of a table of chunk size lines, each followed by its following data in the
// buffer, as FlHttpUtExpectParsedChunk checks one line.
static void FlHttpUtExpectParsedChunkTable(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t expectationCount, _In_reads_(expectationCount) const FlHttpUtChunkLineExpectation* expectations)
{
	for (size_t i = 0; i != expectationCount; ++i)
	{
		const FlHttpUtChunkLineExpectation* expectation = &expectations[i];
		uint8_t buffer[FL_HTTP_UT_MESSAGE_BUFFER_SIZE];
		size_t lineSize = strlen(expectation->lineText);
		size_t followingSize = strlen(expectation->followingText);
		if (lineSize + followingSize > sizeof(buffer))
		{
			FL_UT_CHECK(lineSize + followingSize <= sizeof(buffer), expectation->testName);
			continue;
		}
		memcpy(buffer, expectation->lineText, lineSize);
		memcpy(buffer + lineSize, expectation->followingText, followingSize);
		FlHttpUtExpectParsedChunk(testCount, failCount, lineSize + followingSize, buffer, lineSize, expectation->expectedChunkSize, strlen(expectation->expectedExtensionText), expectation->expectedExtensionText, expectation->testName);
	}
}

// Parses a chunk size line in one call and checks the return value together with the outputs that
// FlHttp.h documents for it.
static void FlHttpUtExpectChunkResult(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t requestDataSize, _In_reads_bytes_opt_(requestDataSize) const void* requestData, _In_ HRESULT expectedResult, _In_z_ const char* testName)
{
	FlHttpParsedChunk parsedChunk;
	size_t parsedDataSize = 0;
	HRESULT result = FlHttpUtParseChunkOnce(requestDataSize, requestData, &parsedDataSize, &parsedChunk);

	++(*testCount);
	if (result != expectedResult || !FlHttpUtIsChunkResultWellFormed(result, requestDataSize, parsedDataSize, &parsedChunk))
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX size %zu, expected 0x%08lX\n", testName, (unsigned long)result, parsedDataSize, (unsigned long)expectedResult);
	}
}

/*
	Parses a chunk size line by feeding it to the parser in increments of at most incrementSize bytes,
	carrying one continuation context from call to call, and returns the result of the last call.

	Every call must give outputs of the form FlHttpUtIsChunkResultWellFormed checks, every call before
	the last one must report that more data is required, and the size that such a call reports must not
	be smaller than the size the call before it reported. Every departure from that is counted into
	incorrectStepCount.
*/
static HRESULT FlHttpUtParseChunkIncrementally(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t incrementSize, _Out_ size_t* parsedDataSize, _Out_ FlHttpParsedChunk* parsedChunk, _Inout_ size_t* incorrectStepCount)
{
	FlHttpChunkParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));

	size_t availableSize = 0;
	size_t previousParsedDataSize = 0;
	for (;;)
	{
		size_t remainingSize = requestDataSize - availableSize;
		availableSize += (remainingSize < incrementSize) ? remainingSize : incrementSize;

		*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		memset(parsedChunk, FL_HTTP_UT_POISON_BYTE, sizeof(FlHttpParsedChunk));
		HRESULT result = FlHttpParseRequestChunk(availableSize, requestData, parsedDataSize, &parsingContinuationContext, parsedChunk);
		if (!FlHttpUtIsChunkResultWellFormed(result, availableSize, *parsedDataSize, parsedChunk))
		{
			++(*incorrectStepCount);
		}
		if (result != FL_HTTP_UT_RESULT_MORE_DATA || availableSize == requestDataSize)
		{
			return result;
		}
		if (*parsedDataSize < previousParsedDataSize)
		{
			++(*incorrectStepCount);
		}
		previousParsedDataSize = *parsedDataSize;
	}
}

// Parses a trailer section with a continuation context that has been filled with zero bytes, which is
// the single call form of the trailer parsing operation. The outputs are set to poison values first,
// so that a call that fails to write them is noticed.
static HRESULT FlHttpUtParseTrailerOnce(_In_ size_t requestDataSize, _In_reads_bytes_opt_(requestDataSize) const void* requestData, _Out_ size_t* parsedDataSize, _In_ size_t trailerBufferSize, _Out_writes_bytes_to_opt_(trailerBufferSize, *parsedTrailerDataSize) FlHttpParsedRequestHeader* trailerBuffer, _Out_ size_t* parsedTrailerDataSize, _Out_ size_t* parsedTrailerCount)
{
	FlHttpTrailerParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	*parsedTrailerDataSize = FL_HTTP_UT_POISON_SIZE;
	*parsedTrailerCount = FL_HTTP_UT_POISON_SIZE;
	return FlHttpParseRequestTrailer(requestDataSize, requestData, parsedDataSize, &parsingContinuationContext, trailerBufferSize, trailerBuffer, parsedTrailerDataSize, parsedTrailerCount);
}

/*
	Returns a non-zero value when a parsed trailer section that FlHttpParseRequestTrailer wrote has the
	form that FlHttp.h documents.

	The section has no size and no entries exactly when it has no field lines, it fits in
	FL_HTTP_MAX_PARSED_TRAILER_SIZE, and it has at most FL_HTTP_MAX_HEADER_COUNT entries. Everything it
	refers to lies inside its first parsedTrailerDataSize bytes, every string has its terminating null
	character where its length says, every value table and value record is aligned, every entry has at
	least one value, and no two names are equal without regard to ASCII letter case. Every range is
	checked before anything inside it is read.
*/
static int FlHttpUtIsParsedTrailerWellFormed(_In_ size_t parsedTrailerDataSize, _In_ size_t parsedTrailerCount, _In_reads_bytes_opt_(parsedTrailerDataSize) const FlHttpParsedRequestHeader* trailer)
{
	if (parsedTrailerDataSize > FL_HTTP_MAX_PARSED_TRAILER_SIZE ||
		parsedTrailerCount > FL_HTTP_MAX_HEADER_COUNT ||
		(parsedTrailerCount == 0) != (parsedTrailerDataSize == 0))
	{
		return 0;
	}
	if (parsedTrailerCount == 0)
	{
		return 1;
	}
	if (((uintptr_t)trailer % sizeof(size_t)) != 0 || !FlHttpUtIsRangeInside(trailer, parsedTrailerDataSize, trailer, parsedTrailerCount * sizeof(FlHttpParsedRequestHeader)))
	{
		return 0;
	}

	for (size_t n = parsedTrailerCount, i = 0; i < n; i++)
	{
		const FlHttpParsedRequestHeader* header = &trailer[i];
		if (header->nameLength == 0 ||
			!FlHttpUtIsParsedStringValid(trailer, parsedTrailerDataSize, header->nameLength, header->name) ||
			header->valueCount == 0 ||
			header->valueCount > FL_HTTP_MAX_FIELD_LINE_COUNT ||
			((uintptr_t)header->valueTable % sizeof(size_t)) != 0 ||
			!FlHttpUtIsRangeInside(trailer, parsedTrailerDataSize, header->valueTable, header->valueCount * sizeof(FlHttpParsedRequestHeaderValue*)))
		{
			return 0;
		}

		for (size_t j = 0; j != i; ++j)
		{
			if (FlHttpUtIsEqualIgnoringAsciiCase(trailer[j].nameLength, trailer[j].name, header->nameLength, header->name))
			{
				return 0;
			}
		}

		for (size_t valueIndex = 0; valueIndex != header->valueCount; ++valueIndex)
		{
			const FlHttpParsedRequestHeaderValue* value = header->valueTable[valueIndex];
			if (((uintptr_t)value % sizeof(size_t)) != 0 ||
				!FlHttpUtIsRangeInside(trailer, parsedTrailerDataSize, value, offsetof(FlHttpParsedRequestHeaderValue, value)) ||
				!FlHttpUtIsParsedStringValid(trailer, parsedTrailerDataSize, value->valueLength, value->value))
			{
				return 0;
			}
		}
	}
	return 1;
}

/*
	Writes a parsed trailer section as text, so that a case can compare it with the text it expects.

	The text has one line for every entry: the name, and then every value of the name in brackets, such
	as "X-Sum[a][b]". The bytes are copied as they are, so the text holds every null byte of the parsed
	trailer section. Returns zero when the text does not fit in the buffer.
*/
static int FlHttpUtFormatParsedTrailer(_In_ size_t parsedTrailerCount, _In_reads_opt_(parsedTrailerCount) const FlHttpParsedRequestHeader* trailer, _In_ size_t textBufferSize, _Out_writes_(textBufferSize) char* textBuffer, _Out_ size_t* textLength)
{
	*textLength = 0;
	if (textBufferSize == 0)
	{
		return 0;
	}
	textBuffer[0] = 0;

	for (size_t n = parsedTrailerCount, i = 0; i < n; i++)
	{
		const FlHttpParsedRequestHeader* header = &trailer[i];
		if (!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, header->nameLength, header->name))
		{
			return 0;
		}
		for (size_t valueIndex = 0; valueIndex != header->valueCount; ++valueIndex)
		{
			const FlHttpParsedRequestHeaderValue* value = header->valueTable[valueIndex];
			if (!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "[") ||
				!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, value->valueLength, value->value) ||
				!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "]"))
			{
				return 0;
			}
		}
		if (!FlHttpUtAppendText(textLength, textBufferSize, textBuffer, 1, "\n"))
		{
			return 0;
		}
	}
	return 1;
}

// A trailer section, the data that follows it in the buffer, and the text of the parsed trailer
// section that FlHttpParseRequestTrailer must produce for it, as FlHttpUtFormatParsedTrailer writes it.
typedef struct
{
	const char* trailerText;
	const char* followingText;
	const char* expectedText;
	const char* testName;
} FlHttpUtTrailerExpectation;

/*
	Parses a trailer section in one call and checks that it is accepted with the expected size, that
	the parsed trailer section is well formed, and that its text is the expected text.

	trailerBuffer must have room for FL_HTTP_MAX_PARSED_TRAILER_SIZE bytes.
*/
static void FlHttpUtExpectParsedTrailer(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_TRAILER_SIZE) FlHttpParsedRequestHeader* trailerBuffer, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t expectedTrailerSize, _In_ size_t expectedTextLength, _In_reads_(expectedTextLength) const char* expectedText, _In_z_ const char* testName)
{
	char text[FL_HTTP_UT_FORMATTED_BODY_TEXT_SIZE];
	size_t textLength = 0;
	size_t parsedDataSize = 0;
	size_t parsedTrailerDataSize = 0;
	size_t parsedTrailerCount = 0;
	HRESULT result = FlHttpUtParseTrailerOnce(requestDataSize, requestData, &parsedDataSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);

	int isCorrect = result == FL_HTTP_UT_RESULT_SUCCESS &&
		parsedDataSize == expectedTrailerSize &&
		FlHttpUtIsParsedTrailerWellFormed(parsedTrailerDataSize, parsedTrailerCount, trailerBuffer) &&
		FlHttpUtFormatParsedTrailer(parsedTrailerCount, trailerBuffer, sizeof(text), text, &textLength) &&
		textLength == expectedTextLength &&
		memcmp(text, expectedText, textLength) == 0;

	++(*testCount);
	if (!isCorrect)
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX trailer size %zu, expected trailer size %zu\n", testName, (unsigned long)result, parsedDataSize, expectedTrailerSize);
	}
}

// Checks every entry of a table of trailer sections, each followed by its following data in the
// buffer, as FlHttpUtExpectParsedTrailer checks one trailer section.
static void FlHttpUtExpectParsedTrailerTable(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_TRAILER_SIZE) FlHttpParsedRequestHeader* trailerBuffer, _In_ size_t expectationCount, _In_reads_(expectationCount) const FlHttpUtTrailerExpectation* expectations)
{
	for (size_t i = 0; i != expectationCount; ++i)
	{
		const FlHttpUtTrailerExpectation* expectation = &expectations[i];
		uint8_t buffer[FL_HTTP_UT_MESSAGE_BUFFER_SIZE];
		size_t trailerSize = strlen(expectation->trailerText);
		size_t followingSize = strlen(expectation->followingText);
		if (trailerSize + followingSize > sizeof(buffer))
		{
			FL_UT_CHECK(trailerSize + followingSize <= sizeof(buffer), expectation->testName);
			continue;
		}
		memcpy(buffer, expectation->trailerText, trailerSize);
		memcpy(buffer + trailerSize, expectation->followingText, followingSize);
		FlHttpUtExpectParsedTrailer(testCount, failCount, trailerBuffer, trailerSize + followingSize, buffer, trailerSize, strlen(expectation->expectedText), expectation->expectedText, expectation->testName);
	}
}

/*
	Parses a trailer section in one call into a buffer filled with poison bytes and checks that the
	result is the expected one, which must be a result other than S_OK, and that the outputs are those
	FlHttp.h documents for it: nothing written to the buffer, no parsed size and no entries, and a
	consumed size that is zero for a rejected trailer section and within the data for an incomplete one.

	trailerBuffer must have room for FL_HTTP_MAX_PARSED_TRAILER_SIZE bytes.
*/
static void FlHttpUtExpectTrailerResult(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_TRAILER_SIZE) FlHttpParsedRequestHeader* trailerBuffer, _In_ size_t requestDataSize, _In_reads_bytes_opt_(requestDataSize) const void* requestData, _In_ HRESULT expectedResult, _In_z_ const char* testName)
{
	size_t parsedDataSize = 0;
	size_t parsedTrailerDataSize = 0;
	size_t parsedTrailerCount = 0;
	memset(trailerBuffer, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	HRESULT result = FlHttpUtParseTrailerOnce(requestDataSize, requestData, &parsedDataSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);

	int isCorrect = result == expectedResult &&
		parsedTrailerDataSize == 0 &&
		parsedTrailerCount == 0 &&
		((result == FL_HTTP_UT_RESULT_INVALID_DATA) ? (parsedDataSize == 0) : (parsedDataSize <= requestDataSize)) &&
		FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, FL_HTTP_UT_POISON_BYTE);

	++(*testCount);
	if (!isCorrect)
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX size %zu, expected 0x%08lX\n", testName, (unsigned long)result, parsedDataSize, (unsigned long)expectedResult);
	}
}

/*
	Parses a trailer section by feeding it to the parser in increments of at most incrementSize bytes,
	carrying one continuation context from call to call, and returns the result of the last call.

	Every call must report a consumed size within the data given to it, and every call before the last
	one must report that more data is required and must report no parsed trailer section, because
	nothing is parsed into the buffer before the trailer section is complete. Every departure from that
	is counted into incorrectStepCount.
*/
static HRESULT FlHttpUtParseTrailerIncrementally(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t incrementSize, _Out_ size_t* parsedDataSize, _In_ size_t trailerBufferSize, _Out_writes_bytes_to_opt_(trailerBufferSize, *parsedTrailerDataSize) FlHttpParsedRequestHeader* trailerBuffer, _Out_ size_t* parsedTrailerDataSize, _Out_ size_t* parsedTrailerCount, _Inout_ size_t* incorrectStepCount)
{
	FlHttpTrailerParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));

	size_t availableSize = 0;
	for (;;)
	{
		size_t remainingSize = requestDataSize - availableSize;
		availableSize += (remainingSize < incrementSize) ? remainingSize : incrementSize;

		*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
		*parsedTrailerDataSize = FL_HTTP_UT_POISON_SIZE;
		*parsedTrailerCount = FL_HTTP_UT_POISON_SIZE;
		HRESULT result = FlHttpParseRequestTrailer(availableSize, requestData, parsedDataSize, &parsingContinuationContext, trailerBufferSize, trailerBuffer, parsedTrailerDataSize, parsedTrailerCount);
		if (*parsedDataSize > availableSize)
		{
			++(*incorrectStepCount);
		}
		if (result != FL_HTTP_UT_RESULT_MORE_DATA || availableSize == requestDataSize)
		{
			return result;
		}
		if (*parsedTrailerDataSize != 0 || *parsedTrailerCount != 0)
		{
			++(*incorrectStepCount);
		}
	}
}

// A string of a hand made parsed request together with its length, so that it may hold null bytes.
typedef struct
{
	const char* text;
	size_t length;
} FlHttpUtSizedText;

// Initializes a FlHttpUtSizedText with a string literal and its length without the terminating null
// character.
#define FL_HTTP_UT_SIZED_TEXT(literal) { (literal), sizeof(literal) - 1 }

// One entry of a hand made parsed request: a field name and its values.
typedef struct
{
	FlHttpUtSizedText name;
	size_t valueCount;
	FlHttpUtSizedText values[FL_HTTP_UT_HAND_MADE_VALUE_COUNT];
} FlHttpUtHandMadeField;

// Initializes a FlHttpUtHandMadeField with one value, and with two values.
#define FL_HTTP_UT_HAND_MADE_FIELD(name, value) { FL_HTTP_UT_SIZED_TEXT(name), 1, { FL_HTTP_UT_SIZED_TEXT(value) } }
#define FL_HTTP_UT_HAND_MADE_FIELD_WITH_TWO_VALUES(name, firstValue, secondValue) { FL_HTTP_UT_SIZED_TEXT(name), 2, { FL_HTTP_UT_SIZED_TEXT(firstValue), FL_HTTP_UT_SIZED_TEXT(secondValue) } }

// A hand made parsed request and the body type and content length that FlHttpGetRequestBodyType must
// report for it.
typedef struct
{
	size_t fieldCount;
	FlHttpUtHandMadeField fields[FL_HTTP_UT_HAND_MADE_FIELD_COUNT];
	FL_HTTP_BODY_TYPE expectedType;
	uint64_t expectedContentLength;
	const char* testName;
} FlHttpUtHandMadeRequest;

// Takes size bytes, aligned for the structures of a parsed request, from a buffer that is being filled
// from its beginning, and returns their address, or NULL when they do not fit in the buffer.
static void* FlHttpUtTakeHandMadeBytes(_Inout_ size_t* offset, _In_ size_t size, _In_ size_t bufferSize, _Inout_updates_bytes_(bufferSize) uint8_t* buffer)
{
	size_t alignedOffset = ((*offset + (sizeof(size_t) - 1)) / sizeof(size_t)) * sizeof(size_t);
	if (alignedOffset > bufferSize || size > bufferSize - alignedOffset)
	{
		return NULL;
	}
	*offset = alignedOffset + size;
	return buffer + alignedOffset;
}

// Copies a string to bytes taken from the buffer of a hand made parsed request, followed by a
// terminating null character, and returns the copy, or NULL when it does not fit in the buffer.
static char* FlHttpUtTakeHandMadeString(_Inout_ size_t* offset, _In_ const FlHttpUtSizedText* text, _In_ size_t bufferSize, _Inout_updates_bytes_(bufferSize) uint8_t* buffer)
{
	char* copy = (char*)FlHttpUtTakeHandMadeBytes(offset, text->length + 1, bufferSize, buffer);
	if (copy != NULL)
	{
		memcpy(copy, text->text, text->length);
		copy[text->length] = 0;
	}
	return copy;
}

/*
	Writes a parsed request made by hand into a buffer, which must be aligned for a FlHttpParsedRequest
	structure, and returns it, or NULL when it does not fit in the buffer.

	The request has the method POST, the request target /, and one entry for every given field, in the
	given order. Unlike FlHttpParseRequestHeader, this helper writes whatever it is given: values that
	are not valid for their field, several entries whose names differ only in letter case, and several
	values for a field that must have one. That is how the cases give FlHttpGetRequestBodyType a parsed
	request that FlHttpParseRequestHeader could not have written.
*/
static FlHttpParsedRequest* FlHttpUtWriteHandMadeParsedRequest(_In_ size_t fieldCount, _In_reads_(fieldCount) const FlHttpUtHandMadeField* fields, _In_ size_t bufferSize, _Out_writes_bytes_(bufferSize) uint8_t* buffer)
{
	static const FlHttpUtSizedText method = FL_HTTP_UT_SIZED_TEXT("POST");
	static const FlHttpUtSizedText target = FL_HTTP_UT_SIZED_TEXT("/");

	memset(buffer, 0, bufferSize);
	size_t offset = 0;
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)FlHttpUtTakeHandMadeBytes(&offset, offsetof(FlHttpParsedRequest, headerTable) + (fieldCount * sizeof(FlHttpParsedRequestHeader)), bufferSize, buffer);
	if (parsedRequest == NULL)
	{
		return NULL;
	}

	parsedRequest->methodLength = method.length;
	parsedRequest->method = FlHttpUtTakeHandMadeString(&offset, &method, bufferSize, buffer);
	parsedRequest->urlLength = target.length;
	parsedRequest->url = FlHttpUtTakeHandMadeString(&offset, &target, bufferSize, buffer);
	parsedRequest->headerCount = fieldCount;
	if (parsedRequest->method == NULL || parsedRequest->url == NULL)
	{
		return NULL;
	}

	for (size_t n = fieldCount, i = 0; i < n; i++)
	{
		const FlHttpUtHandMadeField* field = &fields[i];
		FlHttpParsedRequestHeader* header = &parsedRequest->headerTable[i];
		if (field->valueCount > FL_HTTP_UT_HAND_MADE_VALUE_COUNT)
		{
			return NULL;
		}

		header->nameLength = field->name.length;
		header->name = FlHttpUtTakeHandMadeString(&offset, &field->name, bufferSize, buffer);
		header->valueCount = field->valueCount;
		header->valueTable = (FlHttpParsedRequestHeaderValue**)FlHttpUtTakeHandMadeBytes(&offset, field->valueCount * sizeof(FlHttpParsedRequestHeaderValue*), bufferSize, buffer);
		if (header->name == NULL || header->valueTable == NULL)
		{
			return NULL;
		}

		for (size_t valueIndex = 0; valueIndex != field->valueCount; ++valueIndex)
		{
			const FlHttpUtSizedText* valueText = &field->values[valueIndex];
			FlHttpParsedRequestHeaderValue* value = (FlHttpParsedRequestHeaderValue*)FlHttpUtTakeHandMadeBytes(&offset, offsetof(FlHttpParsedRequestHeaderValue, value) + valueText->length + 1, bufferSize, buffer);
			if (value == NULL)
			{
				return NULL;
			}
			value->valueLength = valueText->length;
			memcpy(value->value, valueText->text, valueText->length);
			value->value[valueText->length] = 0;
			header->valueTable[valueIndex] = value;
		}
	}
	return parsedRequest;
}

/*
	Calls FlHttpGetRequestBodyType for a parsed request and checks that it reports the expected body
	type and content length, which is zero for every type other than FL_HTTP_BODY_TYPE_CONTENT_LENGTH,
	and that it does not change any of the parsedRequestSize bytes of the parsed request. The content
	length is set to a poison value before the call, so a call that fails to write it is noticed.
*/
static void FlHttpUtExpectBodyType(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t parsedRequestSize, _In_reads_bytes_(parsedRequestSize) const FlHttpParsedRequest* parsedRequest, _In_ FL_HTTP_BODY_TYPE expectedType, _In_ uint64_t expectedContentLength, _In_z_ const char* testName)
{
	uint8_t* copy = (uint8_t*)malloc(parsedRequestSize);
	if (copy != NULL)
	{
		memcpy(copy, parsedRequest, parsedRequestSize);
	}

	size_t contentLength = FL_HTTP_UT_POISON_SIZE;
	FL_HTTP_BODY_TYPE bodyType = FlHttpGetRequestBodyType(parsedRequest, &contentLength);
	int isUnchanged = copy != NULL && memcmp(copy, parsedRequest, parsedRequestSize) == 0;
	free(copy);

	++(*testCount);
	if (bodyType != expectedType || (uint64_t)contentLength != expectedContentLength || !isUnchanged)
	{
		++(*failCount);
		printf("FAIL [%s]: body type %d content length %llu unchanged %d, expected body type %d content length %llu\n", testName, (int)bodyType, (unsigned long long)contentLength, isUnchanged, (int)expectedType, (unsigned long long)expectedContentLength);
	}
}

/*
	Parses the request header of a message and returns a non-zero value when the body type that
	FlHttpGetRequestBodyType reports for it agrees with how FlHttpParseRequestLength frames the request.

	A header section that FlHttpParseRequestHeader accepts never has an unknown body type. A request
	without a message body ends with its header section, a request with a Content-Length field ends
	that many bytes after it, or is incomplete when the data does not reach that far, and a request with
	a chunked message body is incomplete when nothing but its header section has been received. A
	header section that is not accepted gives nothing to check, so it agrees.

	parsedRequestBuffer must have room for FL_HTTP_MAX_PARSED_REQUEST_SIZE bytes.
*/
static int FlHttpUtIsBodyTypeConsistent(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_REQUEST_SIZE) FlHttpParsedRequest* parsedRequestBuffer)
{
	size_t headerSize = 0;
	size_t parsedRequestSize = 0;
	if (FlHttpUtParseHeaderOnce(requestDataSize, requestData, &headerSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequestBuffer, &parsedRequestSize) != FL_HTTP_UT_RESULT_SUCCESS)
	{
		return 1;
	}

	size_t contentLength = FL_HTTP_UT_POISON_SIZE;
	FL_HTTP_BODY_TYPE bodyType = FlHttpGetRequestBodyType(parsedRequestBuffer, &contentLength);
	size_t requestSize = FL_HTTP_UT_POISON_SIZE;
	if (bodyType == FL_HTTP_BODY_TYPE_NONE)
	{
		HRESULT lengthResult = FlHttpUtParseOnce(requestDataSize, requestData, &requestSize);
		return contentLength == 0 && lengthResult == FL_HTTP_UT_RESULT_SUCCESS && requestSize == headerSize;
	}
	if (bodyType == FL_HTTP_BODY_TYPE_CONTENT_LENGTH)
	{
		HRESULT lengthResult = FlHttpUtParseOnce(requestDataSize, requestData, &requestSize);
		if (contentLength > requestDataSize - headerSize)
		{
			return lengthResult == FL_HTTP_UT_RESULT_MORE_DATA;
		}
		return lengthResult == FL_HTTP_UT_RESULT_SUCCESS && requestSize == headerSize + contentLength;
	}
	if (bodyType == FL_HTTP_BODY_TYPE_CHUNKED)
	{
		HRESULT lengthResult = FlHttpUtParseOnce(headerSize, requestData, &requestSize);
		return contentLength == 0 && lengthResult == FL_HTTP_UT_RESULT_MORE_DATA;
	}
	return 0;
}

// What FlHttpUtFrameWithPipeline found in the chunked message body of the request it framed: the
// number of chunk size lines, the extensions of the first FL_HTTP_UT_PIPELINE_CHUNK_COUNT of them as
// FlHttpUtFormatChunkExtensions writes them, and the trailer section as FlHttpUtFormatParsedTrailer
// writes it. isTextComplete is zero when a text did not fit.
typedef struct
{
	size_t chunkCount;
	size_t extensionTextLengths[FL_HTTP_UT_PIPELINE_CHUNK_COUNT];
	char extensionTexts[FL_HTTP_UT_PIPELINE_CHUNK_COUNT][FL_HTTP_UT_PIPELINE_TEXT_SIZE];
	size_t trailerTextLength;
	char trailerText[FL_HTTP_UT_PIPELINE_TEXT_SIZE];
	int isTextComplete;
} FlHttpUtPipelineSummary;

/*
	Frames the request at the beginning of the data with the functions of the usage pattern of
	FlHttp.h, each of them called once, with everything that follows the steps before it, and returns
	the result of the step that ended the request:
		- S_OK, with the size of the request in requestSize,
		- HRESULT_FROM_WIN32(ERROR_MORE_DATA) when a step needs more data than the buffer holds,
		- HRESULT_FROM_WIN32(ERROR_INVALID_DATA) when a step rejects the request or
		  FlHttpGetRequestBodyType reports the body type as unknown,
		- whatever else a step returned, which the usage pattern does not expect.
	The functions of the usage pattern apply the rules of FlHttpParseRequestLength, so the result must
	be the result of FlHttpParseRequestLength, and requestSize the size it reports.

	parsedRequestBuffer must have room for FL_HTTP_MAX_PARSED_REQUEST_SIZE bytes and trailerBuffer for
	FL_HTTP_MAX_PARSED_TRAILER_SIZE bytes. summary, when it is not NULL, receives the chunk extensions and
	the trailer section of a chunked message body.
*/
static HRESULT FlHttpUtFrameWithPipeline(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_REQUEST_SIZE) FlHttpParsedRequest* parsedRequestBuffer, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_TRAILER_SIZE) FlHttpParsedRequestHeader* trailerBuffer, _Out_ size_t* requestSize, _Out_opt_ FlHttpUtPipelineSummary* summary)
{
	const uint8_t* data = (const uint8_t*)requestData;
	*requestSize = 0;
	if (summary != NULL)
	{
		memset(summary, 0, sizeof(FlHttpUtPipelineSummary));
		summary->isTextComplete = 1;
	}

	// 1. The request header.
	size_t headerSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result = FlHttpUtParseHeaderOnce(requestDataSize, data, &headerSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequestBuffer, &parsedRequestSize);
	if (result != FL_HTTP_UT_RESULT_SUCCESS)
	{
		return result;
	}

	// 2. The type of the message body.
	size_t contentLength = 0;
	FL_HTTP_BODY_TYPE bodyType = FlHttpGetRequestBodyType(parsedRequestBuffer, &contentLength);
	if (bodyType == FL_HTTP_BODY_TYPE_NONE)
	{
		*requestSize = headerSize;
		return FL_HTTP_UT_RESULT_SUCCESS;
	}
	if (bodyType == FL_HTTP_BODY_TYPE_CONTENT_LENGTH)
	{
		if (contentLength > requestDataSize - headerSize)
		{
			return FL_HTTP_UT_RESULT_MORE_DATA;
		}
		*requestSize = headerSize + contentLength;
		return FL_HTTP_UT_RESULT_SUCCESS;
	}
	if (bodyType != FL_HTTP_BODY_TYPE_CHUNKED)
	{
		return FL_HTTP_UT_RESULT_INVALID_DATA;
	}

	// 3. The chunked message body.
	size_t offset = headerSize;
	for (;;)
	{
		FlHttpParsedChunk parsedChunk;
		size_t lineSize = 0;
		result = FlHttpUtParseChunkOnce(requestDataSize - offset, data + offset, &lineSize, &parsedChunk);
		if (result != FL_HTTP_UT_RESULT_SUCCESS)
		{
			return result;
		}
		if (summary != NULL)
		{
			if (summary->chunkCount < FL_HTTP_UT_PIPELINE_CHUNK_COUNT &&
				!FlHttpUtFormatChunkExtensions(data + offset, &parsedChunk, FL_HTTP_UT_PIPELINE_TEXT_SIZE, summary->extensionTexts[summary->chunkCount], &summary->extensionTextLengths[summary->chunkCount]))
			{
				summary->isTextComplete = 0;
			}
			++summary->chunkCount;
		}
		offset += lineSize;
		if (parsedChunk.isLastChunk != 0)
		{
			break;
		}

		// The data of the chunk is read without the functions of FlHttp.h.
		if (parsedChunk.chunkSize > (uint64_t)(requestDataSize - offset))
		{
			return FL_HTTP_UT_RESULT_MORE_DATA;
		}
		offset += (size_t)parsedChunk.chunkSize;

		size_t seekLength = 0;
		result = FlHttpSeekToNextRequestChunk(requestDataSize - offset, data + offset, &seekLength);
		if (result != FL_HTTP_UT_RESULT_SUCCESS)
		{
			return result;
		}
		offset += seekLength;
	}

	size_t trailerSize = 0;
	size_t parsedTrailerDataSize = 0;
	size_t parsedTrailerCount = 0;
	result = FlHttpUtParseTrailerOnce(requestDataSize - offset, data + offset, &trailerSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	if (result != FL_HTTP_UT_RESULT_SUCCESS)
	{
		return result;
	}
	if (summary != NULL && !FlHttpUtFormatParsedTrailer(parsedTrailerCount, trailerBuffer, sizeof(summary->trailerText), summary->trailerText, &summary->trailerTextLength))
	{
		summary->isTextComplete = 0;
	}

	*requestSize = offset + trailerSize;
	return FL_HTTP_UT_RESULT_SUCCESS;
}

/*
	Frames the request at the beginning of the data like FlHttpUtFrameWithPipeline, but as a server
	that receives the data one byte at a time does.

	Every step that parses data is called first with nothing of its part received and then once more
	for every byte that arrives, with one continuation context, as long as it reports that more data is
	required. The bytes of the message body that the caller reads itself are received until there are
	enough of them. Every call that reports that more data is required must report a consumed size within
	the data given to it, and every departure from that is counted into incorrectStepCount. The result
	and the request size must be those of FlHttpUtFrameWithPipeline.
*/
static HRESULT FlHttpUtFrameWithPipelineByteByByte(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_REQUEST_SIZE) FlHttpParsedRequest* parsedRequestBuffer, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_TRAILER_SIZE) FlHttpParsedRequestHeader* trailerBuffer, _Out_ size_t* requestSize, _Inout_ size_t* incorrectStepCount)
{
	const uint8_t* data = (const uint8_t*)requestData;
	size_t receivedSize = 0;
	HRESULT result = FL_HTTP_UT_RESULT_INVALID_DATA;
	*requestSize = 0;

	// 1. The request header.
	FlHttpRequestHeaderParsingContinuationContext headerContext;
	memset(&headerContext, 0, sizeof(headerContext));
	size_t headerSize = 0;
	size_t parsedRequestSize = 0;
	for (;;)
	{
		result = FlHttpParseRequestHeader(receivedSize, data, &headerSize, &headerContext, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequestBuffer, &parsedRequestSize);
		if (result != FL_HTTP_UT_RESULT_MORE_DATA)
		{
			break;
		}
		if (headerSize > receivedSize)
		{
			++(*incorrectStepCount);
		}
		if (receivedSize == requestDataSize)
		{
			return result;
		}
		++receivedSize;
	}
	if (result != FL_HTTP_UT_RESULT_SUCCESS)
	{
		return result;
	}

	// 2. The type of the message body.
	size_t contentLength = 0;
	FL_HTTP_BODY_TYPE bodyType = FlHttpGetRequestBodyType(parsedRequestBuffer, &contentLength);
	size_t offset = headerSize;
	if (bodyType == FL_HTTP_BODY_TYPE_NONE)
	{
		*requestSize = offset;
		return FL_HTTP_UT_RESULT_SUCCESS;
	}
	if (bodyType == FL_HTTP_BODY_TYPE_CONTENT_LENGTH)
	{
		if (contentLength > requestDataSize - offset)
		{
			return FL_HTTP_UT_RESULT_MORE_DATA;
		}
		*requestSize = offset + contentLength;
		return FL_HTTP_UT_RESULT_SUCCESS;
	}
	if (bodyType != FL_HTTP_BODY_TYPE_CHUNKED)
	{
		return FL_HTTP_UT_RESULT_INVALID_DATA;
	}

	// 3. The chunked message body.
	for (;;)
	{
		FlHttpChunkParsingContinuationContext chunkContext;
		memset(&chunkContext, 0, sizeof(chunkContext));
		FlHttpParsedChunk parsedChunk;
		size_t lineSize = 0;
		for (;;)
		{
			result = FlHttpParseRequestChunk(receivedSize - offset, data + offset, &lineSize, &chunkContext, &parsedChunk);
			if (result != FL_HTTP_UT_RESULT_MORE_DATA)
			{
				break;
			}
			if (lineSize > receivedSize - offset)
			{
				++(*incorrectStepCount);
			}
			if (receivedSize == requestDataSize)
			{
				return result;
			}
			++receivedSize;
		}
		if (result != FL_HTTP_UT_RESULT_SUCCESS)
		{
			return result;
		}
		offset += lineSize;
		if (parsedChunk.isLastChunk != 0)
		{
			break;
		}

		// The data of the chunk is read without the functions of FlHttp.h.
		if (parsedChunk.chunkSize > (uint64_t)(requestDataSize - offset))
		{
			return FL_HTTP_UT_RESULT_MORE_DATA;
		}
		offset += (size_t)parsedChunk.chunkSize;
		if (receivedSize < offset)
		{
			receivedSize = offset;
		}

		size_t seekLength = 0;
		for (;;)
		{
			result = FlHttpSeekToNextRequestChunk(receivedSize - offset, data + offset, &seekLength);
			if (result != FL_HTTP_UT_RESULT_MORE_DATA)
			{
				break;
			}
			if (receivedSize == requestDataSize)
			{
				return result;
			}
			++receivedSize;
		}
		if (result != FL_HTTP_UT_RESULT_SUCCESS)
		{
			return result;
		}
		offset += seekLength;
	}

	FlHttpTrailerParsingContinuationContext trailerContext;
	memset(&trailerContext, 0, sizeof(trailerContext));
	size_t trailerSize = 0;
	size_t parsedTrailerDataSize = 0;
	size_t parsedTrailerCount = 0;
	for (;;)
	{
		result = FlHttpParseRequestTrailer(receivedSize - offset, data + offset, &trailerSize, &trailerContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
		if (result != FL_HTTP_UT_RESULT_MORE_DATA)
		{
			break;
		}
		if (trailerSize > receivedSize - offset)
		{
			++(*incorrectStepCount);
		}
		if (receivedSize == requestDataSize)
		{
			return result;
		}
		++receivedSize;
	}
	if (result != FL_HTTP_UT_RESULT_SUCCESS)
	{
		return result;
	}

	*requestSize = offset + trailerSize;
	return FL_HTTP_UT_RESULT_SUCCESS;
}

// ---------------------------------------------------------------------------
// Test cases of FlHttpSeekToNextRequestChunk
// ---------------------------------------------------------------------------

// Calls FlHttpSeekToNextRequestChunk and returns a non-zero value when it returns the expected result,
// together with the seek length that FlHttp.h documents for it: the size of the line terminator on
// success and zero otherwise. The seek length is set to a poison value before the call.
static int FlHttpUtIsSeekResultCorrect(_In_ size_t requestDataSize, _In_reads_bytes_opt_(requestDataSize) const void* requestData, _In_ HRESULT expectedResult)
{
	size_t seekLength = FL_HTTP_UT_POISON_SIZE;
	HRESULT result = FlHttpSeekToNextRequestChunk(requestDataSize, requestData, &seekLength);
	return result == expectedResult && seekLength == ((result == FL_HTTP_UT_RESULT_SUCCESS) ? FL_HTTP_UT_CHUNK_DATA_TERMINATOR_SIZE : 0);
}

/*
	The line terminator that ends the data of a chunk.

	FlHttp.h states that the data of a chunk must be followed by exactly a carriage return and a line
	feed. That is skipped with a seek length of two, a buffer that is empty or holds nothing but a
	carriage return is incomplete, and anything else is rejected, because a chunk size that does not
	match the data that was sent is ambiguous. What follows the line terminator is the next chunk and is
	not examined.
*/
static void FlHttpUtSeekChunkTerminator(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtTextResultExpectation expectations[] =
	{
		{ "", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtSeekChunkTerminator_Empty" },
		{ "\r", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtSeekChunkTerminator_CarriageReturnOnly" },
		{ "\r\n", FL_HTTP_UT_EXPECT_SUCCESS, "FlHttpUtSeekChunkTerminator_Terminator" },
		{ "\r\n5\r\nHELLO\r\n", FL_HTTP_UT_EXPECT_SUCCESS, "FlHttpUtSeekChunkTerminator_NextChunkNotExamined" },
		{ "\r\n\r\n", FL_HTTP_UT_EXPECT_SUCCESS, "FlHttpUtSeekChunkTerminator_EmptyLineAfterTerminator" },
		{ "\r\n\n\r", FL_HTTP_UT_EXPECT_SUCCESS, "FlHttpUtSeekChunkTerminator_BareTerminatorsNotExamined" },
		{ "\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtSeekChunkTerminator_LineFeedOnly" },
		{ "\n\r", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtSeekChunkTerminator_ReversedTerminator" },
		{ "\r\r", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtSeekChunkTerminator_TwoCarriageReturns" },
		{ "\rX", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtSeekChunkTerminator_CarriageReturnWithoutLineFeed" },
		{ "\r \n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtSeekChunkTerminator_SpaceInsideTerminator" },
		{ "X", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtSeekChunkTerminator_MoreDataThanChunkSizeIncomplete" },
		{ "X\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtSeekChunkTerminator_MoreDataThanChunkSize" },
		{ " \r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtSeekChunkTerminator_WhitespaceBeforeTerminator" }
	};

	for (size_t i = 0; i != sizeof(expectations) / sizeof(expectations[0]); ++i)
	{
		FL_UT_CHECK(FlHttpUtIsSeekResultCorrect(strlen(expectations[i].text), expectations[i].text, FlHttpUtGetExpectedResult(expectations[i].expectedResult)), expectations[i].testName);
	}

	// Every byte value in the place of each of the two bytes of the line terminator. Only the carriage
	// return and the line feed make a line terminator, and a carriage return on its own waits for the
	// line feed.
	size_t incorrectCount = 0;
	for (size_t byteValue = 0; byteValue != FL_HTTP_UT_BYTE_VALUE_COUNT; ++byteValue)
	{
		uint8_t bytes[2];
		bytes[0] = (uint8_t)byteValue;
		if (!FlHttpUtIsSeekResultCorrect(1, bytes, (byteValue == '\r') ? FL_HTTP_UT_RESULT_MORE_DATA : FL_HTTP_UT_RESULT_INVALID_DATA))
		{
			++incorrectCount;
		}

		bytes[0] = '\r';
		bytes[1] = (uint8_t)byteValue;
		if (!FlHttpUtIsSeekResultCorrect(2, bytes, (byteValue == '\n') ? FL_HTTP_UT_RESULT_SUCCESS : FL_HTTP_UT_RESULT_INVALID_DATA))
		{
			++incorrectCount;
		}

		bytes[0] = (uint8_t)byteValue;
		bytes[1] = '\n';
		if (!FlHttpUtIsSeekResultCorrect(2, bytes, (byteValue == '\r') ? FL_HTTP_UT_RESULT_SUCCESS : FL_HTTP_UT_RESULT_INVALID_DATA))
		{
			++incorrectCount;
		}
	}
	FL_UT_CHECK(incorrectCount == 0, "FlHttpUtSeekChunkTerminator_EveryByteValue");

	// The data may be NULL when nothing has been received.
	FL_UT_CHECK(FlHttpUtIsSeekResultCorrect(0, NULL, FL_HTTP_UT_RESULT_MORE_DATA), "FlHttpUtSeekChunkTerminator_NoDataPointer");
}

#ifdef NDEBUG

/*
	Parameters that do not meet the requirements of FlHttp.h, which FlHttpSeekToNextRequestChunk reports
	as invalid data instead of using them.

	The function also asserts these requirements, and a failed assertion ends the test process, so this
	case exists only in a build without assertions, which is a build that defines NDEBUG.
*/
static void FlHttpUtSeekNullParameters(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char terminator[] = "\r\n";
	size_t terminatorSize = sizeof(terminator) - 1;
	size_t seekLength = FL_HTTP_UT_POISON_SIZE;

	HRESULT result = FlHttpSeekToNextRequestChunk(terminatorSize, terminator, NULL);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtSeekNullParameters_SeekLength");

	result = FlHttpSeekToNextRequestChunk(terminatorSize, NULL, &seekLength);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && seekLength == 0, "FlHttpUtSeekNullParameters_RequestData");
}

#endif // NDEBUG

// ---------------------------------------------------------------------------
// Test cases of FlHttpGetRequestBodyType
// ---------------------------------------------------------------------------

// A request and the body type and content length that FlHttpGetRequestBodyType must report for the
// parsed request that FlHttpParseRequestHeader writes for it.
typedef struct
{
	const char* requestText;
	FL_HTTP_BODY_TYPE expectedType;
	uint64_t expectedContentLength;
	const char* testName;
} FlHttpUtBodyTypeExpectation;

/*
	The body types of requests parsed by FlHttpParseRequestHeader.

	FlHttp.h states that the framing fields decide the body type as RFC 9112 decides the length of the
	message body: Transfer-Encoding fields give a chunked message body, a Content-Length field gives a
	message body of the length it states, and a request with neither has no message body. Field names
	are compared without regard to letter case, the method is not examined, and the content length is
	zero for every type other than FL_HTTP_BODY_TYPE_CONTENT_LENGTH.
*/
static void FlHttpUtBodyTypeFromParsedHeader(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtBodyTypeExpectation expectations[] =
	{
		{ "GET / HTTP/1.1\r\n\r\n", FL_HTTP_BODY_TYPE_NONE, 0, "FlHttpUtBodyTypeFromParsedHeader_NoFields" },
		{ "GET / HTTP/1.1\r\nHost: a\r\nAccept: */*\r\n\r\n", FL_HTTP_BODY_TYPE_NONE, 0, "FlHttpUtBodyTypeFromParsedHeader_NoFramingFields" },
		{ "GET / HTTP/1.0\r\nHost: a\r\n\r\n", FL_HTTP_BODY_TYPE_NONE, 0, "FlHttpUtBodyTypeFromParsedHeader_Http10NoFramingFields" },
		{ "GET / HTTP/1.1\r\nContent-Lengthx: 5\r\nX-Transfer-Encoding: chunked\r\n\r\n", FL_HTTP_BODY_TYPE_NONE, 0, "FlHttpUtBodyTypeFromParsedHeader_SimilarNames" },
		{ "POST / HTTP/1.1\r\nContent-Length: 0\r\n\r\n", FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 0, "FlHttpUtBodyTypeFromParsedHeader_ZeroContentLength" },
		{ "POST / HTTP/1.1\r\nContent-Length: 42\r\n\r\n", FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 42, "FlHttpUtBodyTypeFromParsedHeader_ContentLength" },
		{ "POST / HTTP/1.1\r\ncontent-LENGTH:\t 7 \t\r\n\r\n", FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 7, "FlHttpUtBodyTypeFromParsedHeader_ContentLengthLetterCaseAndWhitespace" },
		{ "POST / HTTP/1.1\r\nContent-Length:\r\n 12\r\n\r\n", FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 12, "FlHttpUtBodyTypeFromParsedHeader_FoldedContentLength" },
		{ "POST / HTTP/1.1\r\nContent-Length: 0012\r\n\r\n", FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 12, "FlHttpUtBodyTypeFromParsedHeader_ContentLengthLeadingZeros" },
		{ "POST / HTTP/1.0\r\nContent-Length: 3\r\n\r\n", FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 3, "FlHttpUtBodyTypeFromParsedHeader_Http10ContentLength" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeFromParsedHeader_Chunked" },
		{ "POST / HTTP/1.1\r\ntransfer-encoding: CHUNKED\r\n\r\n", FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeFromParsedHeader_ChunkedLetterCase" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip, chunked\r\n\r\n", FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeFromParsedHeader_CodingBeforeChunked" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\nTransfer-Encoding: chunked\r\n\r\n", FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeFromParsedHeader_CodingsInTwoFields" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: ,, gzip ,chunked ,\r\n\r\n", FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeFromParsedHeader_EmptyListElements" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: gzip,\r\n chunked\r\n\r\n", FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeFromParsedHeader_FoldedTransferEncoding" },
		{ "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nTransfer-Encoding:\r\n\r\n", FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeFromParsedHeader_EmptyFieldAfterChunked" },
		{ "CONNECT a:443 HTTP/1.1\r\nHost: a:443\r\n\r\n", FL_HTTP_BODY_TYPE_NONE, 0, "FlHttpUtBodyTypeFromParsedHeader_ConnectWithoutFraming" },
		{ "CONNECT a:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\n", FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 5, "FlHttpUtBodyTypeFromParsedHeader_ConnectWithContentLength" },
		{ "CONNECT a:443 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n", FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeFromParsedHeader_ConnectWithTransferEncoding" },
#if SIZE_MAX >= UINT64_MAX
		{ "POST / HTTP/1.1\r\nContent-Length: 4294967296\r\n\r\n", FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 4294967296ULL, "FlHttpUtBodyTypeFromParsedHeader_ContentLengthOver32Bits" },
		{ "POST / HTTP/1.1\r\nContent-Length: 18446744073709551609\r\n\r\n", FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 18446744073709551609ULL, "FlHttpUtBodyTypeFromParsedHeader_LargestContentLength" }
#else
		// A content length that a size_t can not count is unknown where size_t has 32 bits.
		{ "POST / HTTP/1.1\r\nContent-Length: 4294967296\r\n\r\n", FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeFromParsedHeader_ContentLengthOver32Bits" },
		{ "POST / HTTP/1.1\r\nContent-Length: 18446744073709551609\r\n\r\n", FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeFromParsedHeader_LargestContentLength" }
#endif // SIZE_MAX >= UINT64_MAX
	};

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtBodyTypeFromParsedHeader_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	for (size_t i = 0; i != sizeof(expectations) / sizeof(expectations[0]); ++i)
	{
		const FlHttpUtBodyTypeExpectation* expectation = &expectations[i];
		size_t requestSize = strlen(expectation->requestText);
		size_t parsedDataSize = 0;
		size_t parsedRequestSize = 0;
		HRESULT result = FlHttpUtParseHeaderOnce(requestSize, expectation->requestText, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == requestSize, expectation->testName);
		if (result == FL_HTTP_UT_RESULT_SUCCESS)
		{
			FlHttpUtExpectBodyType(testCount, failCount, parsedRequestSize, parsedRequest, expectation->expectedType, expectation->expectedContentLength, expectation->testName);
		}
	}

	free(parsedRequest);
}

/*
	Parsed requests that FlHttpParseRequestHeader could not have written.

	FlHttp.h states that the parsed request is memory of the caller, so the framing fields are examined
	again instead of being trusted, and that the body type is unknown when the request has both framing
	fields, more than one Content-Length value, a Content-Length value that is not one or more decimal
	digits, or Transfer-Encoding values whose combined list of codings does not end with the chunked
	coding or holds it more than once. A parsed request that does not meet the requirements of the
	function, such as one with more entries than any parsed request can have or with a missing name, a
	missing value table or a missing value, is unknown as well.
*/
static void FlHttpUtBodyTypeUntrustedParsedRequest(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtHandMadeRequest requests[] =
	{
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "12") }, FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 12, "FlHttpUtBodyTypeUntrustedParsedRequest_ContentLength" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "000") }, FL_HTTP_BODY_TYPE_CONTENT_LENGTH, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ZeroContentLength" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "chunked") }, FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_Chunked" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD_WITH_TWO_VALUES("Host", "a", "b") }, FL_HTTP_BODY_TYPE_NONE, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_NoFramingField" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD_WITH_TWO_VALUES("Transfer-Encoding", "gzip", "chunked") }, FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ChunkedInSecondValue" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD_WITH_TWO_VALUES("Transfer-Encoding", "chunked", "") }, FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_EmptyValueAfterChunked" },
		{ 2, { FL_HTTP_UT_HAND_MADE_FIELD("transfer-encoding", "gzip"), FL_HTTP_UT_HAND_MADE_FIELD("TRANSFER-ENCODING", "chunked") }, FL_HTTP_BODY_TYPE_CHUNKED, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ChunkedInSecondEntry" },
		{ 2, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "5"), FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "chunked") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ContentLengthAndTransferEncoding" },
		{ 2, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "chunked"), FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "5") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_TransferEncodingAndContentLength" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD_WITH_TWO_VALUES("Content-Length", "5", "5") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_RepeatedContentLength" },
		{ 2, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "5"), FL_HTTP_UT_HAND_MADE_FIELD("content-length", "5") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ContentLengthInTwoEntries" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_EmptyContentLength" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "1a") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_LetterInContentLength" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", " 1") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_LeadingWhitespace" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "1\t") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_TrailingWhitespace" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "+1") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_Sign" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "-1") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_NegativeSign" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "1,1") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ContentLengthList" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "1 1") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_TwoNumbers" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "0x5") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_HexadecimalContentLength" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "1\0") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_NullByteAfterDigits" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "\0") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_NullByteOnly" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "18446744073709551610") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ContentLengthTooLarge" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "99999999999999999999") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ContentLengthOverflow" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "184467440737095516090") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ContentLengthTooManyDigits" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "gzip") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_FinalCodingNotChunked" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "chunked, gzip") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_CodingAfterChunked" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "chunked, chunked") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ChunkedTwiceInOneValue" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD_WITH_TWO_VALUES("Transfer-Encoding", "chunked", "chunked") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_ChunkedTwiceInTwoValues" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD_WITH_TWO_VALUES("Transfer-Encoding", "chunked", "gzip") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_CodingInValueAfterChunked" },
		{ 2, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "chunked"), FL_HTTP_UT_HAND_MADE_FIELD("transfer-encoding", "gzip") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_CodingInEntryAfterChunked" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_NoCoding" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", ", ,") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_OnlyEmptyElements" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "gzip chunked") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_CodingsWithoutComma" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "chunked;q=1") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_CodingParameter" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "\"chunked\"") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_QuotedCoding" },
		{ 1, { FL_HTTP_UT_HAND_MADE_FIELD("Transfer-Encoding", "chunked\0") }, FL_HTTP_BODY_TYPE_UNKNOWN, 0, "FlHttpUtBodyTypeUntrustedParsedRequest_NullByteAfterCoding" }
	};

	uint8_t* buffer = (uint8_t*)malloc(FL_HTTP_UT_HAND_MADE_BUFFER_SIZE);
	FL_UT_CHECK(buffer != NULL, "FlHttpUtBodyTypeUntrustedParsedRequest_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}

	for (size_t i = 0; i != sizeof(requests) / sizeof(requests[0]); ++i)
	{
		const FlHttpUtHandMadeRequest* request = &requests[i];
		FlHttpParsedRequest* parsedRequest = FlHttpUtWriteHandMadeParsedRequest(request->fieldCount, request->fields, FL_HTTP_UT_HAND_MADE_BUFFER_SIZE, buffer);
		FL_UT_CHECK(parsedRequest != NULL, request->testName);
		if (parsedRequest != NULL)
		{
			FlHttpUtExpectBodyType(testCount, failCount, FL_HTTP_UT_HAND_MADE_BUFFER_SIZE, parsedRequest, request->expectedType, request->expectedContentLength, request->testName);
		}
	}

	// Parsed requests whose structure does not meet the requirements of the function. Each one is
	// first written as a valid parsed request with a Content-Length field and then broken.
	static const FlHttpUtHandMadeField contentLengthField = FL_HTTP_UT_HAND_MADE_FIELD("Content-Length", "5");
	static const char* const breakageNames[] =
	{
		"FlHttpUtBodyTypeUntrustedParsedRequest_TooManyEntries",
		"FlHttpUtBodyTypeUntrustedParsedRequest_MissingName",
		"FlHttpUtBodyTypeUntrustedParsedRequest_MissingValueTable",
		"FlHttpUtBodyTypeUntrustedParsedRequest_MissingValue",
		"FlHttpUtBodyTypeUntrustedParsedRequest_FramingFieldWithoutValues"
	};
	for (size_t breakage = 0; breakage != sizeof(breakageNames) / sizeof(breakageNames[0]); ++breakage)
	{
		FlHttpParsedRequest* parsedRequest = FlHttpUtWriteHandMadeParsedRequest(1, &contentLengthField, FL_HTTP_UT_HAND_MADE_BUFFER_SIZE, buffer);
		FL_UT_CHECK(parsedRequest != NULL, breakageNames[breakage]);
		if (parsedRequest == NULL)
		{
			continue;
		}

		if (breakage == 0)
		{
			// The function must not look at any entry of such a table, so the entries beyond the one
			// that was written are never read.
			parsedRequest->headerCount = FL_HTTP_MAX_HEADER_COUNT + 1;
		}
		else if (breakage == 1)
		{
			parsedRequest->headerTable[0].name = NULL;
		}
		else if (breakage == 2)
		{
			parsedRequest->headerTable[0].valueTable = NULL;
		}
		else if (breakage == 3)
		{
			parsedRequest->headerTable[0].valueTable[0] = NULL;
		}
		else
		{
			parsedRequest->headerTable[0].valueCount = 0;
		}
		FlHttpUtExpectBodyType(testCount, failCount, FL_HTTP_UT_HAND_MADE_BUFFER_SIZE, parsedRequest, FL_HTTP_BODY_TYPE_UNKNOWN, 0, breakageNames[breakage]);
	}

	free(buffer);
}

/*
	The body type of every request whose header FlHttpParseRequestHeader accepts agrees with how
	FlHttpParseRequestLength frames the request, as FlHttpUtIsBodyTypeConsistent describes.

	FlHttp.h states that every parsed request that FlHttpParseRequestHeader writes has a known body type.
	The requests are the reference requests of FlHttpUtReferenceData.h, with every prefix of the shorter
	ones, and randomly mutated requests that frame their message bodies in every way.
*/
static void FlHttpUtBodyTypeMatchesLengthParser(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtBodyTypeMatchesLengthParser_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	size_t referenceMismatchCount = 0;
	size_t firstFailingEntry = FL_HTTP_UT_NO_FAILING_ITERATION;
	for (size_t n = FlHttpUtParsedRequestCount, i = 0; i < n; i++)
	{
		const FlHttpUtParsedRequest* reference = &FlHttpUtParsedRequests[i];
		size_t smallestPrefixSize = (reference->dataSize <= FL_HTTP_UT_GUARDED_PREFIX_DATA_SIZE) ? 0 : reference->dataSize;
		for (size_t prefixSize = smallestPrefixSize; prefixSize <= reference->dataSize; ++prefixSize)
		{
			if (!FlHttpUtIsBodyTypeConsistent(prefixSize, reference->data, parsedRequest))
			{
				++referenceMismatchCount;
				if (firstFailingEntry == FL_HTTP_UT_NO_FAILING_ITERATION)
				{
					firstFailingEntry = i;
					printf("FAIL [FlHttpUtBodyTypeMatchesLengthParser_ReferenceRequests]: first failing reference entry %zu with prefix size %zu\n", i, prefixSize);
				}
			}
		}
	}
	FL_UT_CHECK(referenceMismatchCount == 0, "FlHttpUtBodyTypeMatchesLengthParser_ReferenceRequests");

	uint32_t randomState = 0x5EED0B0DU;
	size_t mutatedMismatchCount = 0;
	size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;
	for (size_t iteration = 0; iteration != FL_HTTP_UT_MUTATION_ITERATION_COUNT; ++iteration)
	{
		uint8_t buffer[FL_HTTP_UT_MUTATION_BUFFER_SIZE];
		size_t bufferSize = FlHttpUtBuildMutatedBodyRequest(iteration, buffer, &randomState);
		if (!FlHttpUtIsBodyTypeConsistent(bufferSize, buffer, parsedRequest))
		{
			++mutatedMismatchCount;
			if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION)
			{
				firstFailingIteration = iteration;
				printf("FAIL [FlHttpUtBodyTypeMatchesLengthParser_MutatedRequests]: first failing iteration %zu\n", iteration);
			}
		}
	}
	FL_UT_CHECK(mutatedMismatchCount == 0, "FlHttpUtBodyTypeMatchesLengthParser_MutatedRequests");

	free(parsedRequest);
}

#ifdef NDEBUG

/*
	Parameters that do not meet the requirements of FlHttp.h, which FlHttpGetRequestBodyType reports as
	an unknown body type instead of using them.

	The function also asserts these requirements, and a failed assertion ends the test process, so this
	case exists only in a build without assertions, which is a build that defines NDEBUG.
*/
static void FlHttpUtBodyTypeNullParameters(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char request[] = "POST / HTTP/1.1\r\nContent-Length: 5\r\n\r\n";

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FL_UT_CHECK(parsedRequest != NULL, "FlHttpUtBodyTypeNullParameters_BufferAllocation");
	if (parsedRequest == NULL)
	{
		return;
	}

	size_t parsedDataSize = 0;
	size_t parsedRequestSize = 0;
	HRESULT result = FlHttpUtParseHeaderOnce(sizeof(request) - 1, request, &parsedDataSize, FL_HTTP_MAX_PARSED_REQUEST_SIZE, parsedRequest, &parsedRequestSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS, "FlHttpUtBodyTypeNullParameters_Setup");

	size_t contentLength = FL_HTTP_UT_POISON_SIZE;
	FL_HTTP_BODY_TYPE bodyType = FlHttpGetRequestBodyType(NULL, &contentLength);
	FL_UT_CHECK(bodyType == FL_HTTP_BODY_TYPE_UNKNOWN && contentLength == 0, "FlHttpUtBodyTypeNullParameters_ParsedRequest");

	bodyType = FlHttpGetRequestBodyType(parsedRequest, NULL);
	FL_UT_CHECK(bodyType == FL_HTTP_BODY_TYPE_UNKNOWN, "FlHttpUtBodyTypeNullParameters_ContentLength");

	free(parsedRequest);
}

#endif // NDEBUG

// ---------------------------------------------------------------------------
// Test cases of FlHttpParseRequestChunk
// ---------------------------------------------------------------------------

/*
	Valid chunk size lines are parsed into their chunk size.

	FlHttp.h states that a chunk size is one to FL_HTTP_MAX_CHUNK_SIZE_DIGITS hexadecimal digits of
	either letter case, at most 0xFFFFFFFFFFFFFFEF, optionally followed by whitespace, that the last
	chunk is the chunk whose size is zero, and that the function parses the chunk size line only, so
	the data after the line terminator is not examined.
*/
static void FlHttpUtChunkSizeLines(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtChunkLineExpectation expectations[] =
	{
		{ "5\r\n", "HELLO\r\n", 0x5, "", "FlHttpUtChunkSizeLines_Size" },
		{ "0\r\n", "", 0x0, "", "FlHttpUtChunkSizeLines_LastChunk" },
		{ "0\r\n", "X-Sum: 1\r\n\r\n", 0x0, "", "FlHttpUtChunkSizeLines_TrailerSectionNotExamined" },
		{ "000\r\n", "\r\n", 0x0, "", "FlHttpUtChunkSizeLines_LastChunkWithLeadingZeros" },
		{ "a\r\n", "", 0xA, "", "FlHttpUtChunkSizeLines_LowerCaseDigit" },
		{ "A\r\n", "", 0xA, "", "FlHttpUtChunkSizeLines_UpperCaseDigit" },
		{ "aBcDeF\r\n", "", 0xABCDEF, "", "FlHttpUtChunkSizeLines_MixedLetterCase" },
		{ "0123456789\r\n", "", 0x123456789ULL, "", "FlHttpUtChunkSizeLines_DecimalDigits" },
		{ "0000000000000001\r\n", "", 0x1, "", "FlHttpUtChunkSizeLines_SixteenDigits" },
		{ "FFFFFFFFFFFFFFEF\r\n", "", 0xFFFFFFFFFFFFFFEFULL, "", "FlHttpUtChunkSizeLines_LargestSize" },
		{ "ffffffffffffffef\r\n", "", 0xFFFFFFFFFFFFFFEFULL, "", "FlHttpUtChunkSizeLines_LargestSizeLowerCase" },
		{ "5 \r\n", "", 0x5, "", "FlHttpUtChunkSizeLines_SpaceAfterSize" },
		{ "5\t\t \r\n", "", 0x5, "", "FlHttpUtChunkSizeLines_WhitespaceAfterSize" },
		{ "5 \t;a\r\n", "", 0x5, "[a]", "FlHttpUtChunkSizeLines_WhitespaceBeforeExtensions" },
		{ "5\r\n", "5\r\nHELLO\r\n", 0x5, "", "FlHttpUtChunkSizeLines_NextLineNotExamined" },
		{ "1\r\n", "\n\r", 0x1, "", "FlHttpUtChunkSizeLines_ChunkDataNotExamined" }
	};

	FlHttpUtExpectParsedChunkTable(testCount, failCount, sizeof(expectations) / sizeof(expectations[0]), expectations);
}

/*
	Chunk size lines whose length is impossible to determine or ambiguous are rejected, and lines that
	are not complete yet are reported as incomplete.

	FlHttp.h applies the rules of FlHttpParseRequestLength to chunk size lines unchanged: a line without
	a size, with whitespace or a sign before the size, with anything but whitespace and chunk extensions
	after it, with more than FL_HTTP_MAX_CHUNK_SIZE_DIGITS digits or a size above 0xFFFFFFFFFFFFFFEF,
	with a bare line feed or a carriage return that is not followed by a line feed, or that ends inside a
	quoted string, is rejected. A carriage return as the last byte may still become the line terminator.
	The parsed chunk is filled with zero bytes for every result other than S_OK.
*/
static void FlHttpUtChunkSizeLineErrors(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtTextResultExpectation expectations[] =
	{
		{ "\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_EmptyLine" },
		{ " 5\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_LeadingSpace" },
		{ "\t5\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_LeadingTab" },
		{ "+5\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_Sign" },
		{ "-5\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_NegativeSign" },
		{ "0x5\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_HexadecimalPrefix" },
		{ "5 7\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_TwoSizes" },
		{ "5_\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_Underscore" },
		{ "5,6\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_CommaAfterSize" },
		{ "G\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_NotHexadecimal" },
		{ ";a\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_ExtensionWithoutSize" },
		{ "00000000000000001\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_SeventeenDigits" },
		{ "FFFFFFFFFFFFFFF0\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_SizeTooLarge" },
		{ "10000000000000000\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_SizeOver64Bits" },
		{ "\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_BareLineFeed" },
		{ "5\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_BareLineFeedAfterSize" },
		{ "5;a\nb\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_BareLineFeedInExtension" },
		{ "5;a=\"x\ny\"\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_BareLineFeedInQuotedString" },
		{ "5\rX", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_CarriageReturnWithoutLineFeed" },
		{ "5;a\rb\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_BareCarriageReturnInExtension" },
		{ "5\r\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_TwoCarriageReturns" },
		{ "\rX", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_LeadingBareCarriageReturn" },
		{ "5;a=\"x\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_EndsInQuotedString" },
		{ "5;a=\"x\\\"\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_EndsAfterQuotedPair" },
		{ "5;a=\"x\\\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_EndsInQuotedPair" },
		{ "5;\"\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtChunkSizeLineErrors_UnterminatedQuotedString" },
		{ "", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_Empty" },
		{ "5", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_SizeOnly" },
		{ "0", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_LastChunkUnterminated" },
		{ "FFFFFFFFFFFFFFEF", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_LargestSizeUnterminated" },
		{ "5 ", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_WhitespaceUnterminated" },
		{ "5\r", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_CarriageReturnLast" },
		{ "\r", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_CarriageReturnOnly" },
		{ "5;", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_ExtensionsUnterminated" },
		{ "5;a=\"x", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_InQuotedString" },
		{ "5;a=\"x\\", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_InQuotedPair" },
		{ "5;a=\"x\r", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_CarriageReturnInQuotedString" }
	};

	for (size_t i = 0; i != sizeof(expectations) / sizeof(expectations[0]); ++i)
	{
		FlHttpUtExpectChunkResult(testCount, failCount, strlen(expectations[i].text), expectations[i].text, FlHttpUtGetExpectedResult(expectations[i].expectedResult), expectations[i].testName);
	}

	// The data may be NULL when nothing has been received.
	FlHttpUtExpectChunkResult(testCount, failCount, 0, NULL, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkSizeLineErrors_NoDataPointer");
}

/*
	The chunk extensions are split into names and values.

	FlHttp.h states that every semicolon that is not inside a quoted string begins an extension, that
	the name is separated from the value by the first equals sign that is not inside a quoted string,
	that the spaces and horizontal tabs at both ends of a name and of a value are removed, and that the
	names and the values are reported exactly as they were received otherwise, quotation marks and
	backslashes included. The cases include the examples of FlHttp.h.
*/
static void FlHttpUtChunkExtensionSplitting(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtChunkLineExpectation expectations[] =
	{
		{ "5;a=1 ; b ;a=\"x;y\"\r\n", "", 0x5, "[a=1][b][a=\"x;y\"]", "FlHttpUtChunkExtensionSplitting_DocumentedExample" },
		{ "5;=b\r\n", "", 0x5, "[=b]", "FlHttpUtChunkExtensionSplitting_EmptyName" },
		{ "5;a b=c\r\n", "", 0x5, "[a b=c]", "FlHttpUtChunkExtensionSplitting_NameWithSpace" },
		{ "5;;\r\n", "", 0x5, "[][]", "FlHttpUtChunkExtensionSplitting_TwoEmptyExtensions" },
		{ "5;\r\n", "", 0x5, "[]", "FlHttpUtChunkExtensionSplitting_OneEmptyExtension" },
		{ "5;\t\r\n", "", 0x5, "[]", "FlHttpUtChunkExtensionSplitting_ExtensionOfWhitespace" },
		{ "5;a=\r\n", "", 0x5, "[a=]", "FlHttpUtChunkExtensionSplitting_EmptyValue" },
		{ "5;a\r\n", "", 0x5, "[a]", "FlHttpUtChunkExtensionSplitting_NoValue" },
		{ "5;a;b=1;c\r\n", "", 0x5, "[a][b=1][c]", "FlHttpUtChunkExtensionSplitting_MixedExtensions" },
		{ "5;a=1;a=2\r\n", "", 0x5, "[a=1][a=2]", "FlHttpUtChunkExtensionSplitting_RepeatedNameNotMerged" },
		{ "5 ;  a  =  b  ;\tc\t\r\n", "", 0x5, "[a=b][c]", "FlHttpUtChunkExtensionSplitting_WhitespaceRemoved" },
		{ "5;a==b\r\n", "", 0x5, "[a==b]", "FlHttpUtChunkExtensionSplitting_EqualsSignInValue" },
		{ "5;a=b=c\r\n", "", 0x5, "[a=b=c]", "FlHttpUtChunkExtensionSplitting_SecondEqualsSign" },
		{ "5;a=b,c\r\n", "", 0x5, "[a=b,c]", "FlHttpUtChunkExtensionSplitting_CommaHasNoMeaning" },
		{ "5;a=\"x\\\"y\"\r\n", "", 0x5, "[a=\"x\\\"y\"]", "FlHttpUtChunkExtensionSplitting_QuotedPairKept" },
		{ "5;a=\"\\\\\"\r\n", "", 0x5, "[a=\"\\\\\"]", "FlHttpUtChunkExtensionSplitting_QuotedBackslash" },
		{ "5;a=\"b=c\"\r\n", "", 0x5, "[a=\"b=c\"]", "FlHttpUtChunkExtensionSplitting_EqualsSignInQuotedString" },
		{ "5;a=\"=\";b\r\n", "", 0x5, "[a=\"=\"][b]", "FlHttpUtChunkExtensionSplitting_QuotedEqualsSignBeforeExtension" },
		{ "5;\"q\"=v\r\n", "", 0x5, "[\"q\"=v]", "FlHttpUtChunkExtensionSplitting_QuotedName" },
		{ "5;\"a=b\"\r\n", "", 0x5, "[\"a=b\"]", "FlHttpUtChunkExtensionSplitting_QuotedNameWithEqualsSign" },
		{ "5;a=\"\"\r\n", "", 0x5, "[a=\"\"]", "FlHttpUtChunkExtensionSplitting_EmptyQuotedString" },
		{ "5;a=\"x\"\"y\"\r\n", "", 0x5, "[a=\"x\"\"y\"]", "FlHttpUtChunkExtensionSplitting_AdjacentQuotedStrings" },
		{ "5;a=\"x\" y\r\n", "", 0x5, "[a=\"x\" y]", "FlHttpUtChunkExtensionSplitting_TextAfterQuotedString" },
		{ "5; a = \" x \" \r\n", "", 0x5, "[a=\" x \"]", "FlHttpUtChunkExtensionSplitting_WhitespaceInQuotedStringKept" },
		{ "5;a=\"x;y=z\";b=\"\\\";\"\r\n", "", 0x5, "[a=\"x;y=z\"][b=\"\\\";\"]", "FlHttpUtChunkExtensionSplitting_SemicolonAfterQuotedPair" },
		{ "5;\x7F\xFF=\x80\x01\x0C\r\n", "", 0x5, "[\x7F\xFF=\x80\x01\x0C]", "FlHttpUtChunkExtensionSplitting_OpaqueBytes" },
		{ "0;a=1\r\n", "\r\n", 0x0, "[a=1]", "FlHttpUtChunkExtensionSplitting_LastChunk" },
		{ "1a ; name = value\r\n", "abcdefghijklmnopqrstuvwxyz\r\n", 0x1A, "[name=value]", "FlHttpUtChunkExtensionSplitting_FollowedByChunkData" }
	};

	FlHttpUtExpectParsedChunkTable(testCount, failCount, sizeof(expectations) / sizeof(expectations[0]), expectations);

	// Null bytes are bytes like any other in a name and in a value.
	{
		static const char line[] = "5;a=\0b;\0\r\n";
		static const char expectedText[] = "[a=\0b][\0]";
		FlHttpUtExpectParsedChunk(testCount, failCount, sizeof(line) - 1, line, sizeof(line) - 1, 0x5, sizeof(expectedText) - 1, expectedText, "FlHttpUtChunkExtensionSplitting_NullBytes");
	}
}

/*
	The number of chunk extensions.

	FlHttp.h states that a chunk with more than FL_HTTP_MAX_CHUNK_EXTENSION_COUNT extensions is rejected,
	which is a limit that only FlHttpParseRequestChunk has, and that every semicolon that begins an
	extension counts, also one that begins an empty extension. A semicolon inside a quoted string does
	not begin an extension, so it does not count.
*/
static void FlHttpUtChunkExtensionCountLimit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char chunkedHeader[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n";
	size_t headerSize = sizeof(chunkedHeader) - 1;
	uint8_t message[FL_HTTP_UT_MESSAGE_BUFFER_SIZE];
	memcpy(message, chunkedHeader, headerSize);
	uint8_t* line = message + headerSize;

	// Empty extensions and extensions with names, at the limit and one over it. The length parser has
	// no such limit, so it accepts the line in both cases and waits for the data of the chunk.
	for (size_t form = 0; form != 2; ++form)
	{
		for (size_t step = 0; step != 2; ++step)
		{
			size_t lineSize = 0;
			line[lineSize++] = '1';
			for (size_t i = 0; i != FL_HTTP_MAX_CHUNK_EXTENSION_COUNT + step; ++i)
			{
				line[lineSize++] = ';';
				if (form != 0)
				{
					line[lineSize++] = 'a';
				}
			}
			line[lineSize++] = '\r';
			line[lineSize++] = '\n';

			FlHttpParsedChunk parsedChunk;
			size_t parsedDataSize = 0;
			HRESULT result = FlHttpUtParseChunkOnce(lineSize, line, &parsedDataSize, &parsedChunk);
			if (step == 0)
			{
				FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == lineSize && parsedChunk.extensionCount == FL_HTTP_MAX_CHUNK_EXTENSION_COUNT, (form == 0) ? "FlHttpUtChunkExtensionCountLimit_EmptyExtensionsAtLimit" : "FlHttpUtChunkExtensionCountLimit_NamedExtensionsAtLimit");
			}
			else
			{
				FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && FlHttpUtIsChunkResultWellFormed(result, lineSize, parsedDataSize, &parsedChunk), (form == 0) ? "FlHttpUtChunkExtensionCountLimit_EmptyExtensionsOverLimit" : "FlHttpUtChunkExtensionCountLimit_NamedExtensionsOverLimit");
			}

			size_t requestSize = 0;
			HRESULT lengthResult = FlHttpUtParseOnce(headerSize + lineSize, message, &requestSize);
			FL_UT_CHECK(lengthResult == FL_HTTP_UT_RESULT_MORE_DATA && requestSize == headerSize + lineSize, "FlHttpUtChunkExtensionCountLimit_LengthParserHasNoLimit");
		}
	}

	// An empty extension after the maximum number of extensions with names is one too many, and
	// whitespace after them is not an extension.
	for (size_t step = 0; step != 2; ++step)
	{
		size_t lineSize = 0;
		line[lineSize++] = '1';
		for (size_t i = 0; i != FL_HTTP_MAX_CHUNK_EXTENSION_COUNT; ++i)
		{
			line[lineSize++] = ';';
			line[lineSize++] = 'x';
		}
		line[lineSize++] = (step == 0) ? ' ' : ';';
		line[lineSize++] = '\r';
		line[lineSize++] = '\n';

		FlHttpParsedChunk parsedChunk;
		size_t parsedDataSize = 0;
		HRESULT result = FlHttpUtParseChunkOnce(lineSize, line, &parsedDataSize, &parsedChunk);
		if (step == 0)
		{
			FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedChunk.extensionCount == FL_HTTP_MAX_CHUNK_EXTENSION_COUNT, "FlHttpUtChunkExtensionCountLimit_TrailingWhitespaceIsNoExtension");
		}
		else
		{
			FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkExtensionCountLimit_TrailingEmptyExtensionCounts");
		}
	}

	// Semicolons inside a quoted string do not begin extensions, also when there are more of them than
	// the limit, and also after the maximum number of extensions has been reached.
	{
		static const char quotedValueBegin[] = ";q=\"";
		static const char quotedValueEnd[] = "\"\r\n";
		static const size_t quotedSemicolonCount = 3 * FL_HTTP_MAX_CHUNK_EXTENSION_COUNT;
		size_t lineSize = 0;
		line[lineSize++] = '1';
		for (size_t i = 0; i != FL_HTTP_MAX_CHUNK_EXTENSION_COUNT - 1; ++i)
		{
			line[lineSize++] = ';';
			line[lineSize++] = 'x';
		}
		memcpy(line + lineSize, quotedValueBegin, sizeof(quotedValueBegin) - 1);
		lineSize += sizeof(quotedValueBegin) - 1;
		memset(line + lineSize, ';', quotedSemicolonCount);
		lineSize += quotedSemicolonCount;
		memcpy(line + lineSize, quotedValueEnd, sizeof(quotedValueEnd) - 1);
		lineSize += sizeof(quotedValueEnd) - 1;

		FlHttpParsedChunk parsedChunk;
		size_t parsedDataSize = 0;
		HRESULT result = FlHttpUtParseChunkOnce(lineSize, line, &parsedDataSize, &parsedChunk);
		int isAccepted = result == FL_HTTP_UT_RESULT_SUCCESS && parsedChunk.extensionCount == FL_HTTP_MAX_CHUNK_EXTENSION_COUNT;
		FL_UT_CHECK(isAccepted, "FlHttpUtChunkExtensionCountLimit_QuotedSemicolonsDoNotCount");
		FL_UT_CHECK(isAccepted && parsedChunk.extensionTable[FL_HTTP_MAX_CHUNK_EXTENSION_COUNT - 1].valueLength == quotedSemicolonCount + 2, "FlHttpUtChunkExtensionCountLimit_QuotedSemicolonsInValue");
	}
}

/*
	The size limit of a chunk size line.

	FlHttp.h subjects a chunk size line to FL_HTTP_MAX_FIELD_LINE_SIZE exactly as FlHttpParseRequestLength
	does, measured without the line terminator, and applies the limit as soon as it is exceeded, before
	the line has been terminated, also when the byte that exceeds it arrives in a call of its own.
*/
static void FlHttpUtChunkSizeLineLimit(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char chunkedHeader[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n";
	static const char linePrefix[] = "1;a=";
	size_t headerSize = sizeof(chunkedHeader) - 1;
	size_t linePrefixSize = sizeof(linePrefix) - 1;

	uint8_t* message = (uint8_t*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FL_UT_CHECK(message != NULL, "FlHttpUtChunkSizeLineLimit_BufferAllocation");
	if (message == NULL)
	{
		return;
	}
	memcpy(message, chunkedHeader, headerSize);
	uint8_t* line = message + headerSize;

	// A complete line at the limit is accepted, and one byte more is not, by both parsers.
	for (size_t step = 0; step != 2; ++step)
	{
		size_t contentSize = FL_HTTP_MAX_FIELD_LINE_SIZE + step;
		memcpy(line, linePrefix, linePrefixSize);
		memset(line + linePrefixSize, 'b', contentSize - linePrefixSize);
		memcpy(line + contentSize, "\r\n", 2);

		FlHttpParsedChunk parsedChunk;
		size_t parsedDataSize = 0;
		HRESULT result = FlHttpUtParseChunkOnce(contentSize + 2, line, &parsedDataSize, &parsedChunk);
		size_t requestSize = 0;
		HRESULT lengthResult = FlHttpUtParseOnce(headerSize + contentSize + 2, message, &requestSize);
		if (step == 0)
		{
			FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == contentSize + 2 && parsedChunk.extensionCount == 1 && parsedChunk.extensionTable[0].valueLength == contentSize - linePrefixSize, "FlHttpUtChunkSizeLineLimit_AtLimit");
			FL_UT_CHECK(lengthResult == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkSizeLineLimit_LengthParserAtLimit");
		}
		else
		{
			FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeLineLimit_OverLimit");
			FL_UT_CHECK(lengthResult == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeLineLimit_LengthParserOverLimit");
		}
	}

	// An unterminated line is refused as soon as it exceeds the limit. A carriage return after a line
	// at the limit may still become its line terminator.
	memcpy(line, linePrefix, linePrefixSize);
	memset(line + linePrefixSize, 'b', FL_HTTP_MAX_FIELD_LINE_SIZE + 1 - linePrefixSize);
	FlHttpUtExpectChunkResult(testCount, failCount, FL_HTTP_MAX_FIELD_LINE_SIZE, line, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkSizeLineLimit_UnterminatedAtLimit");
	FlHttpUtExpectChunkResult(testCount, failCount, FL_HTTP_MAX_FIELD_LINE_SIZE + 1, line, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeLineLimit_UnterminatedOverLimit");
	{
		size_t requestSize = 0;
		HRESULT lengthResult = FlHttpUtParseOnce(headerSize + FL_HTTP_MAX_FIELD_LINE_SIZE + 1, message, &requestSize);
		FL_UT_CHECK(lengthResult == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkSizeLineLimit_LengthParserUnterminatedOverLimit");
	}

	// The same when the byte that crosses the limit arrives in a call of its own, which continues from
	// the bytes already validated instead of parsing the line again.
	{
		FlHttpChunkParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		FlHttpParsedChunk parsedChunk;
		size_t parsedDataSize = 0;
		HRESULT result = FlHttpParseRequestChunk(FL_HTTP_MAX_FIELD_LINE_SIZE, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkSizeLineLimit_ResumedSetup");
		result = FlHttpParseRequestChunk(FL_HTTP_MAX_FIELD_LINE_SIZE + 1, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0, "FlHttpUtChunkSizeLineLimit_ResumedOverLimit");
	}

	// A line at the limit whose line terminator arrives one byte at a time.
	{
		memcpy(line + FL_HTTP_MAX_FIELD_LINE_SIZE, "\r\n", 2);
		FlHttpChunkParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		FlHttpParsedChunk parsedChunk;
		size_t parsedDataSize = 0;
		HRESULT result = FlHttpParseRequestChunk(FL_HTTP_MAX_FIELD_LINE_SIZE, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkSizeLineLimit_TerminatorInPiecesContent");
		result = FlHttpParseRequestChunk(FL_HTTP_MAX_FIELD_LINE_SIZE + 1, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkSizeLineLimit_TerminatorInPiecesCarriageReturn");
		result = FlHttpParseRequestChunk(FL_HTTP_MAX_FIELD_LINE_SIZE + 2, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == FL_HTTP_MAX_FIELD_LINE_SIZE + 2, "FlHttpUtChunkSizeLineLimit_TerminatorInPiecesLineFeed");
	}

	free(message);
}

/*
	Randomly generated chunk size lines are parsed by FlHttpParseRequestChunk and, after the header of a
	chunked request, by FlHttpParseRequestLength.

	FlHttp.h states that FlHttpParseRequestChunk rejects a chunk size line exactly when
	FlHttpParseRequestLength does, apart from the extension count limit, which a random line is too short
	to reach. A line that one parser rejects the other rejects too, and a line that is incomplete for one
	is incomplete for the other. A line that FlHttpParseRequestChunk accepts is accepted by the length
	parser, which then waits for the data of the chunk, and when the chunk size is small enough to build
	the rest of the request, the whole request, with chunk data of exactly the reported size, is framed
	to its exact size, which shows that both parsers read the same chunk size. Feeding every line one
	byte at a time must give the same result and the same parsed chunk as a single call.
*/
static void FlHttpUtChunkMatchesLengthParser(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char chunkedHeader[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n";
	static const char lastChunkAndTrailer[] = "\r\n0\r\n\r\n";
	static const uint8_t hexadecimalDigits[] = { '0', '1', '9', 'a', 'F' };
	static const uint8_t lineBytes[] = { '0', '7', 'a', 'F', 'x', 'g', ';', '=', '"', '\\', ' ', '\t', ',', '\r', '\n', 0x00, 0x80, 0xFF };
	size_t headerSize = sizeof(chunkedHeader) - 1;

	uint8_t* request = (uint8_t*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FL_UT_CHECK(request != NULL, "FlHttpUtChunkMatchesLengthParser_BufferAllocation");
	if (request == NULL)
	{
		return;
	}

	uint8_t message[FL_HTTP_UT_MESSAGE_BUFFER_SIZE];
	memcpy(message, chunkedHeader, headerSize);
	uint8_t* line = message + headerSize;

	uint32_t randomState = 0x0BADC0DEU;
	size_t acceptedCount = 0;
	size_t rejectedCount = 0;
	size_t malformedCount = 0;
	size_t mismatchCount = 0;
	size_t chunkSizeMismatchCount = 0;
	size_t incrementalMismatchCount = 0;
	size_t incorrectStepCount = 0;
	size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;

	for (size_t iteration = 0; iteration != FL_HTTP_UT_RANDOM_CHUNK_LINE_COUNT; ++iteration)
	{
		size_t failureCountBefore = malformedCount + mismatchCount + chunkSizeMismatchCount + incrementalMismatchCount + incorrectStepCount;

		// A line of a few digits, random bytes of the grammar of chunk size lines and, most of the time,
		// a line terminator.
		size_t lineSize = 0;
		size_t digitCount = FlHttpUtNextRandomValue(&randomState) % (FL_HTTP_UT_RANDOM_CHUNK_LINE_MAX_DIGIT_COUNT + 1);
		for (size_t i = 0; i != digitCount; ++i)
		{
			line[lineSize++] = hexadecimalDigits[FlHttpUtNextRandomValue(&randomState) % sizeof(hexadecimalDigits)];
		}
		size_t restSize = FlHttpUtNextRandomValue(&randomState) % (FL_HTTP_UT_RANDOM_CHUNK_LINE_MAX_SIZE - 2 - digitCount + 1);
		for (size_t i = 0; i != restSize; ++i)
		{
			line[lineSize++] = lineBytes[FlHttpUtNextRandomValue(&randomState) % sizeof(lineBytes)];
		}
		if ((FlHttpUtNextRandomValue(&randomState) % 4) != 0)
		{
			line[lineSize++] = '\r';
			line[lineSize++] = '\n';
		}

		FlHttpParsedChunk parsedChunk;
		size_t lineDataSize = 0;
		HRESULT chunkResult = FlHttpUtParseChunkOnce(lineSize, line, &lineDataSize, &parsedChunk);
		if (!FlHttpUtIsChunkResultWellFormed(chunkResult, lineSize, lineDataSize, &parsedChunk))
		{
			++malformedCount;
		}

		size_t requestSize = 0;
		if (chunkResult == FL_HTTP_UT_RESULT_SUCCESS)
		{
			++acceptedCount;

			// The length parser accepts the same line and continues with what follows it.
			HRESULT lengthResult = FlHttpUtParseOnce(headerSize + lineDataSize, message, &requestSize);
			if (lengthResult != FL_HTTP_UT_RESULT_MORE_DATA || requestSize != headerSize + lineDataSize)
			{
				++mismatchCount;
			}

			// The whole request, with chunk data of the reported size, is framed to its exact size.
			if (parsedChunk.chunkSize <= FL_HTTP_UT_RANDOM_CHUNK_MAX_DATA_SIZE)
			{
				size_t offset = headerSize + lineDataSize;
				memcpy(request, message, offset);
				if (parsedChunk.isLastChunk == 0)
				{
					memset(request + offset, 'x', (size_t)parsedChunk.chunkSize);
					offset += (size_t)parsedChunk.chunkSize;
					memcpy(request + offset, lastChunkAndTrailer, sizeof(lastChunkAndTrailer) - 1);
					offset += sizeof(lastChunkAndTrailer) - 1;
				}
				else
				{
					memcpy(request + offset, "\r\n", 2);
					offset += 2;
				}
				lengthResult = FlHttpUtParseOnce(offset, request, &requestSize);
				if (lengthResult != FL_HTTP_UT_RESULT_SUCCESS || requestSize != offset)
				{
					++chunkSizeMismatchCount;
				}
			}
		}
		else
		{
			if (chunkResult == FL_HTTP_UT_RESULT_INVALID_DATA)
			{
				++rejectedCount;
			}
			HRESULT lengthResult = FlHttpUtParseOnce(headerSize + lineSize, message, &requestSize);
			if (lengthResult != chunkResult)
			{
				++mismatchCount;
			}
		}

		// The same line one byte at a time.
		FlHttpParsedChunk incrementalChunk;
		size_t incrementalDataSize = 0;
		HRESULT incrementalResult = FlHttpUtParseChunkIncrementally(lineSize, line, 1, &incrementalDataSize, &incrementalChunk, &incorrectStepCount);
		if (incrementalResult != chunkResult ||
			(chunkResult != FL_HTTP_UT_RESULT_MORE_DATA && incrementalDataSize != lineDataSize) ||
			(chunkResult == FL_HTTP_UT_RESULT_SUCCESS && !FlHttpUtIsSameParsedChunk(&parsedChunk, &incrementalChunk)))
		{
			++incrementalMismatchCount;
		}

		if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION && malformedCount + mismatchCount + chunkSizeMismatchCount + incrementalMismatchCount + incorrectStepCount != failureCountBefore)
		{
			firstFailingIteration = iteration;
			printf("FAIL [FlHttpUtChunkMatchesLengthParser]: first failing iteration %zu, line \"%.*s\"\n", iteration, (int)lineSize, (const char*)line);
		}
	}

	// The generator must produce both accepted and rejected lines for the comparison to mean anything.
	FL_UT_CHECK(acceptedCount != 0 && rejectedCount != 0, "FlHttpUtChunkMatchesLengthParser_LinesOfEveryResult");
	FL_UT_CHECK(malformedCount == 0, "FlHttpUtChunkMatchesLengthParser_OutputsWellFormed");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtChunkMatchesLengthParser_SameResultAsLengthParser");
	FL_UT_CHECK(chunkSizeMismatchCount == 0, "FlHttpUtChunkMatchesLengthParser_SameChunkSizeAsLengthParser");
	FL_UT_CHECK(incrementalMismatchCount == 0, "FlHttpUtChunkMatchesLengthParser_ByteByByteMatchesSingleCall");
	FL_UT_CHECK(incorrectStepCount == 0, "FlHttpUtChunkMatchesLengthParser_ContinuationSteps");

	free(request);
}

/*
	A chunk size line split into two calls at every possible point, and fed one byte at a time.

	FlHttp.h states that the function continues from where it stopped while the buffer grows at its
	end. The call that completes or rejects the line must give the same result as a single call, an
	accepted line must be parsed into the same chunk, and the outcome of a line does not change once it
	has been decided, so a call on a prefix that decides it decides it as a single call on the whole data
	does.
*/
static void FlHttpUtChunkIncremental(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const lines[] =
	{
		"5\r\nHELLO\r\n",
		"1A;ext=\"v;w\"; b=1 ;c\r\nDATA",
		"0;a\r\n\r\n",
		"FFFFFFFFFFFFFFEF ; x=\"\\\"\"\r\n",
		"5;a=\"x\r\n",
		"5\rX",
		"5;a\nb\r\n",
		"00000000000000001\r\n"
	};

	size_t mismatchCount = 0;
	size_t incorrectStepCount = 0;
	for (size_t i = 0; i != sizeof(lines) / sizeof(lines[0]); ++i)
	{
		size_t messageSize = strlen(lines[i]);
		FlHttpParsedChunk singleChunk;
		size_t singleDataSize = 0;
		HRESULT singleResult = FlHttpUtParseChunkOnce(messageSize, lines[i], &singleDataSize, &singleChunk);

		for (size_t splitSize = 0; splitSize <= messageSize; ++splitSize)
		{
			FlHttpChunkParsingContinuationContext parsingContinuationContext;
			memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
			FlHttpParsedChunk parsedChunk;
			size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			HRESULT result = FlHttpParseRequestChunk(splitSize, lines[i], &parsedDataSize, &parsingContinuationContext, &parsedChunk);
			if (!FlHttpUtIsChunkResultWellFormed(result, splitSize, parsedDataSize, &parsedChunk))
			{
				++incorrectStepCount;
			}
			if (result == FL_HTTP_UT_RESULT_MORE_DATA)
			{
				result = FlHttpParseRequestChunk(messageSize, lines[i], &parsedDataSize, &parsingContinuationContext, &parsedChunk);
			}

			if (result != singleResult ||
				(result != FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize != singleDataSize) ||
				(result == FL_HTTP_UT_RESULT_SUCCESS && !FlHttpUtIsSameParsedChunk(&parsedChunk, &singleChunk)))
			{
				++mismatchCount;
			}
		}

		FlHttpParsedChunk incrementalChunk;
		size_t incrementalDataSize = 0;
		HRESULT incrementalResult = FlHttpUtParseChunkIncrementally(messageSize, lines[i], 1, &incrementalDataSize, &incrementalChunk, &incorrectStepCount);
		if (incrementalResult != singleResult ||
			(singleResult != FL_HTTP_UT_RESULT_MORE_DATA && incrementalDataSize != singleDataSize) ||
			(singleResult == FL_HTTP_UT_RESULT_SUCCESS && !FlHttpUtIsSameParsedChunk(&incrementalChunk, &singleChunk)))
		{
			++mismatchCount;
		}
	}

	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtChunkIncremental_SameAsSingleCall");
	FL_UT_CHECK(incorrectStepCount == 0, "FlHttpUtChunkIncremental_ContinuationSteps");
}

/*
	A continuation context that FlHttpParseRequestChunk did not produce is rejected instead of being
	trusted, and data changed between calls is never parsed differently from a single call.

	The context is memory of the caller, so a context that claims more data than the buffer holds or a
	line longer than its limit, a context in no known state, and a context whose fields contradict each
	other must all be rejected, and every context, also one filled with arbitrary bytes, must be answered
	with a documented result. FlHttp.h states that the parsed chunk describes the line in the data of the
	call that returned S_OK, so an accepted line must be parsed exactly as a single call parses it.
*/
static void FlHttpUtChunkContextRejected(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char line[] = "1A;ext=\"v;w\"; b\r\nDATA";
	static const char lineInsideExtensions[] = "1A;ext";
	static const uint32_t unknownStates[2] = { 0x80000000U, 0xFFFFFFFFU };
	size_t lineSize = sizeof(line) - 1;
	FlHttpChunkParsingContinuationContext parsingContinuationContext;
	FlHttpParsedChunk parsedChunk;
	size_t parsedDataSize = 0;
	HRESULT result;

	// A real context that stopped inside the chunk extensions, whose state the broken contexts below
	// are given, so that only the broken field can be the reason they are rejected.
	FlHttpChunkParsingContinuationContext extensionContext;
	memset(&extensionContext, 0, sizeof(extensionContext));
	result = FlHttpParseRequestChunk(sizeof(lineInsideExtensions) - 1, line, &parsedDataSize, &extensionContext, &parsedChunk);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkContextRejected_ExtensionStateSetup");

	// A context claiming to have validated more than the buffer holds.
	parsingContinuationContext = extensionContext;
	parsingContinuationContext.parsedSize = lineSize + 1;
	result = FlHttpParseRequestChunk(lineSize, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && FlHttpUtIsChunkResultWellFormed(result, lineSize, parsedDataSize, &parsedChunk), "FlHttpUtChunkContextRejected_ParsedPastBuffer");

	// A context that is still inside the digits of the size, which is the state of a context filled with
	// zero bytes, but that claims more validated bytes than digits.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	parsingContinuationContext.parsedSize = 2;
	parsingContinuationContext.digitCount = 1;
	result = FlHttpParseRequestChunk(lineSize, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkContextRejected_DigitsDisagree");

	// A context past the size of a line, without any digit.
	parsingContinuationContext = extensionContext;
	parsingContinuationContext.digitCount = 0;
	result = FlHttpParseRequestChunk(lineSize, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkContextRejected_NoDigits");

	// A context with more digits than any line has.
	parsingContinuationContext = extensionContext;
	parsingContinuationContext.parsedSize = FL_HTTP_MAX_CHUNK_SIZE_DIGITS + 2;
	parsingContinuationContext.digitCount = FL_HTTP_MAX_CHUNK_SIZE_DIGITS + 1;
	result = FlHttpParseRequestChunk(lineSize, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkContextRejected_TooManyDigits");

	// Contexts in no state the function ever leaves a context in.
	for (size_t i = 0; i != sizeof(unknownStates) / sizeof(unknownStates[0]); ++i)
	{
		parsingContinuationContext = extensionContext;
		parsingContinuationContext.parsingState = unknownStates[i];
		result = FlHttpParseRequestChunk(lineSize, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkContextRejected_UnknownState");
	}

	// A context that claims a line longer than the limit, in a buffer that holds that much. The same
	// context one byte shorter is a line at the limit, which is accepted.
	{
		uint8_t* longLine = (uint8_t*)malloc(FL_HTTP_MAX_FIELD_LINE_SIZE + 2);
		FL_UT_CHECK(longLine != NULL, "FlHttpUtChunkContextRejected_BufferAllocation");
		if (longLine != NULL)
		{
			memcpy(longLine, "1;", 2);
			memset(longLine + 2, 'a', FL_HTTP_MAX_FIELD_LINE_SIZE - 2);
			memcpy(longLine + FL_HTTP_MAX_FIELD_LINE_SIZE, "\r\n", 2);
			FlHttpChunkParsingContinuationContext partialContext;
			memset(&partialContext, 0, sizeof(partialContext));
			result = FlHttpParseRequestChunk(3, longLine, &parsedDataSize, &partialContext, &parsedChunk);
			FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtChunkContextRejected_LongLineSetup");

			for (size_t step = 0; step != 2; ++step)
			{
				parsingContinuationContext = partialContext;
				parsingContinuationContext.parsedSize = FL_HTTP_MAX_FIELD_LINE_SIZE + step;
				result = FlHttpParseRequestChunk(FL_HTTP_MAX_FIELD_LINE_SIZE + 2, longLine, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
				if (step == 0)
				{
					FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == FL_HTTP_MAX_FIELD_LINE_SIZE + 2, "FlHttpUtChunkContextRejected_LineAtLimit");
				}
				else
				{
					FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtChunkContextRejected_LineOverLimit");
				}
			}
			free(longLine);
		}
	}

	// Data changed between calls. A changed size or a bare carriage return in the bytes already
	// validated is rejected, and a changed extension is parsed as a single call parses the changed data.
	{
		// The line "5;ab" is validated, and then one of its bytes is changed before the line terminator
		// arrives: the size, an extension byte to a bare carriage return, and an extension byte to
		// another extension byte. Only the last change leaves a valid line.
		static const char partialLine[] = "5;ab";
		static const size_t changeOffsets[3] = { 0, 2, 3 };
		static const char changedBytes[3] = { '6', '\r', 'c' };
		static const char* const changeNames[3] =
		{
			"FlHttpUtChunkContextRejected_ChangedSize",
			"FlHttpUtChunkContextRejected_ChangedToBareCarriageReturn",
			"FlHttpUtChunkContextRejected_ChangedExtension"
		};
		size_t partialLineSize = sizeof(partialLine) - 1;

		for (size_t change = 0; change != sizeof(changeOffsets) / sizeof(changeOffsets[0]); ++change)
		{
			char changedLine[sizeof(partialLine) + 1];
			memcpy(changedLine, partialLine, partialLineSize);
			memcpy(changedLine + partialLineSize, "\r\n", 2);
			size_t changedLineSize = partialLineSize + 2;

			memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
			result = FlHttpParseRequestChunk(partialLineSize, changedLine, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
			FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, changeNames[change]);

			changedLine[changeOffsets[change]] = changedBytes[change];
			result = FlHttpParseRequestChunk(changedLineSize, changedLine, &parsedDataSize, &parsingContinuationContext, &parsedChunk);

			FlHttpParsedChunk singleChunk;
			size_t singleDataSize = 0;
			HRESULT singleResult = FlHttpUtParseChunkOnce(changedLineSize, changedLine, &singleDataSize, &singleChunk);
			if (changedBytes[change] == 'c')
			{
				FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && singleResult == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == singleDataSize && FlHttpUtIsSameParsedChunk(&parsedChunk, &singleChunk), changeNames[change]);
			}
			else
			{
				FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && FlHttpUtIsChunkResultWellFormed(result, changedLineSize, parsedDataSize, &parsedChunk), changeNames[change]);
			}
		}
	}

	// Contexts filled with arbitrary bytes must always be answered with one of the documented results,
	// and every accepted line must be parsed exactly as a single call parses it. Two of every three
	// contexts get a known state with fields within the ranges of a real context, so that the arbitrary
	// bytes also reach the parts of the parser behind the checks of the context.
	{
		FlHttpParsedChunk singleChunk;
		size_t singleDataSize = 0;
		HRESULT singleResult = FlHttpUtParseChunkOnce(lineSize, line, &singleDataSize, &singleChunk);
		FL_UT_CHECK(singleResult == FL_HTTP_UT_RESULT_SUCCESS, "FlHttpUtChunkContextRejected_ArbitraryBytesSetup");

		uint32_t randomState = 0x7F4A7C15U;
		size_t incorrectResultCount = 0;
		size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;
		for (size_t iteration = 0; iteration != FL_HTTP_UT_RANDOM_CONTEXT_COUNT; ++iteration)
		{
			uint8_t contextBytes[sizeof(FlHttpChunkParsingContinuationContext)];
			for (size_t i = 0; i != sizeof(contextBytes); ++i)
			{
				contextBytes[i] = (uint8_t)(FlHttpUtNextRandomValue(&randomState) & 0xFF);
			}
			memcpy(&parsingContinuationContext, contextBytes, sizeof(parsingContinuationContext));

			if ((iteration % 3) == 1)
			{
				parsingContinuationContext.parsingState = extensionContext.parsingState;
				parsingContinuationContext.digitCount = extensionContext.digitCount;
				parsingContinuationContext.parsedSize %= lineSize + 1;
			}
			else if ((iteration % 3) == 2)
			{
				parsingContinuationContext.parsingState %= extensionContext.parsingState + 3;
				parsingContinuationContext.digitCount %= FL_HTTP_MAX_CHUNK_SIZE_DIGITS + 1;
				parsingContinuationContext.parsedSize = parsingContinuationContext.digitCount + (parsingContinuationContext.parsedSize % 4);
			}

			parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			memset(&parsedChunk, FL_HTTP_UT_POISON_BYTE, sizeof(parsedChunk));
			result = FlHttpParseRequestChunk(lineSize, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
			if (!FlHttpUtIsChunkResultWellFormed(result, lineSize, parsedDataSize, &parsedChunk) ||
				(result == FL_HTTP_UT_RESULT_SUCCESS && (parsedDataSize != singleDataSize || !FlHttpUtIsSameParsedChunk(&parsedChunk, &singleChunk))))
			{
				++incorrectResultCount;
				if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION)
				{
					firstFailingIteration = iteration;
					printf("FAIL [FlHttpUtChunkContextRejected_ArbitraryBytes]: first failing iteration %zu\n", iteration);
				}
			}
		}
		FL_UT_CHECK(incorrectResultCount == 0, "FlHttpUtChunkContextRejected_ArbitraryBytes");
	}
}

#ifdef NDEBUG

/*
	Parameters that do not meet the requirements of FlHttp.h, which FlHttpParseRequestChunk reports as
	invalid data instead of using them.

	The function also asserts these requirements, and a failed assertion ends the test process, so this
	case exists only in a build without assertions, which is a build that defines NDEBUG.
*/
static void FlHttpUtChunkNullParameters(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char line[] = "5;a=1\r\n";
	size_t lineSize = sizeof(line) - 1;

	FlHttpChunkParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	FlHttpParsedChunk parsedChunk;
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result;

	memset(&parsedChunk, FL_HTTP_UT_POISON_BYTE, sizeof(parsedChunk));
	result = FlHttpParseRequestChunk(lineSize, line, NULL, &parsingContinuationContext, &parsedChunk);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && FlHttpUtIsFilledWith(sizeof(parsedChunk), &parsedChunk, 0), "FlHttpUtChunkNullParameters_ParsedDataSize");

	parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	result = FlHttpParseRequestChunk(lineSize, line, &parsedDataSize, &parsingContinuationContext, NULL);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0, "FlHttpUtChunkNullParameters_ParsedChunk");

	result = FlHttpParseRequestChunk(lineSize, line, &parsedDataSize, NULL, &parsedChunk);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && FlHttpUtIsChunkResultWellFormed(result, lineSize, parsedDataSize, &parsedChunk), "FlHttpUtChunkNullParameters_Context");

	result = FlHttpParseRequestChunk(lineSize, NULL, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && FlHttpUtIsChunkResultWellFormed(result, lineSize, parsedDataSize, &parsedChunk), "FlHttpUtChunkNullParameters_RequestData");

	// The context was not used by any of those calls, so it still begins a new chunk size line.
	result = FlHttpParseRequestChunk(lineSize, line, &parsedDataSize, &parsingContinuationContext, &parsedChunk);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == lineSize && parsedChunk.chunkSize == 5, "FlHttpUtChunkNullParameters_ContextStillUsable");
}

#endif // NDEBUG

// ---------------------------------------------------------------------------
// Test cases of FlHttpParseRequestTrailer
// ---------------------------------------------------------------------------

/*
	Trailer sections are parsed into their field lines.

	FlHttp.h states that the field lines of a trailer section are organized as FlHttpParseRequestHeader
	organizes the header section: names compared without regard to letter case and merged into the
	entry of their first spelling, entries in the order of their first field line, values kept apart
	in the order of their field lines, whitespace removed at both ends of a value, obsolete line foldings
	replaced by a single space, and the bytes of names and values copied as they are. A trailer section
	always ends with an empty line, and one without field lines needs no buffer at all. What follows the
	trailer section belongs to the next request and is not examined.
*/
static void FlHttpUtTrailerParsing(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtTrailerExpectation expectations[] =
	{
		{ "A: 1\r\n\r\n", "", "A[1]\n", "FlHttpUtTrailerParsing_SingleField" },
		{ "X-Checksum: abc\r\nX-Count: 4\r\n\r\n", "", "X-Checksum[abc]\nX-Count[4]\n", "FlHttpUtTrailerParsing_TwoFields" },
		{ "A: 1\r\nb: 2\r\na: 3\r\n\r\n", "", "A[1][3]\nb[2]\n", "FlHttpUtTrailerParsing_NamesMerged" },
		{ "x-a: 1\r\nX-A: 2\r\n\r\n", "", "x-a[1][2]\n", "FlHttpUtTrailerParsing_FirstSpellingKept" },
		{ "A:   x  y  \r\n\r\n", "", "A[x  y]\n", "FlHttpUtTrailerParsing_WhitespaceRemoved" },
		{ "A: x\r\n y\r\n\tz\r\n\r\n", "", "A[x y z]\n", "FlHttpUtTrailerParsing_ObsoleteLineFolding" },
		{ "A: x \r\n \t \r\n  y\r\n\r\n", "", "A[x y]\n", "FlHttpUtTrailerParsing_FoldOfWhitespace" },
		{ "A:\r\n\r\n", "", "A[]\n", "FlHttpUtTrailerParsing_EmptyValue" },
		{ "A: a, b\r\n\r\n", "", "A[a, b]\n", "FlHttpUtTrailerParsing_ListNotSplit" },
		{ "A: 1\nB: 2\n\n", "", "A[1]\nB[2]\n", "FlHttpUtTrailerParsing_LineFeedTerminators" },
		{ "A: \x01\x7F\xFF\r\n\r\n", "", "A[\x01\x7F\xFF]\n", "FlHttpUtTrailerParsing_OpaqueBytes" },
		{ "Host: a\r\nContent-Lengthx: 5\r\nTransfer-Encodin: x\r\n\r\n", "", "Host[a]\nContent-Lengthx[5]\nTransfer-Encodin[x]\n", "FlHttpUtTrailerParsing_SimilarNamesAccepted" },
		{ "A: 1\r\n\r\n", "GET / HTTP/1.1\r\n\r\n", "A[1]\n", "FlHttpUtTrailerParsing_NextRequestNotExamined" },
		{ "A: 1\r\n\r\n", "\r\nContent-Length: 5\r\n\r\n", "A[1]\n", "FlHttpUtTrailerParsing_FollowingDataNotExamined" }
	};

	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(trailerBuffer != NULL, "FlHttpUtTrailerParsing_BufferAllocation");
	if (trailerBuffer == NULL)
	{
		return;
	}

	FlHttpUtExpectParsedTrailerTable(testCount, failCount, trailerBuffer, sizeof(expectations) / sizeof(expectations[0]), expectations);

	// Null bytes are bytes like any other in a value.
	{
		static const char trailer[] = "A: x\0y\r\n\r\n";
		static const char expectedText[] = "A[x\0y]\n";
		FlHttpUtExpectParsedTrailer(testCount, failCount, trailerBuffer, sizeof(trailer) - 1, trailer, sizeof(trailer) - 1, sizeof(expectedText) - 1, expectedText, "FlHttpUtTrailerParsing_NullByte");
	}

	// A trailer section without field lines is accepted with no buffer at all, and reports no parsed
	// trailer section.
	{
		static const char* const emptyTrailers[3] = { "\r\n", "\n", "\r\nGET / HTTP/1.1\r\n\r\n" };
		static const size_t emptyTrailerSizes[3] = { 2, 1, 2 };
		for (size_t i = 0; i != sizeof(emptyTrailers) / sizeof(emptyTrailers[0]); ++i)
		{
			size_t parsedDataSize = 0;
			size_t parsedTrailerDataSize = 0;
			size_t parsedTrailerCount = 0;
			HRESULT result = FlHttpUtParseTrailerOnce(strlen(emptyTrailers[i]), emptyTrailers[i], &parsedDataSize, 0, NULL, &parsedTrailerDataSize, &parsedTrailerCount);
			FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == emptyTrailerSizes[i] && parsedTrailerDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerParsing_EmptyTrailerWithoutBuffer");
		}
	}

	// The data may be NULL when nothing has been received.
	FlHttpUtExpectTrailerResult(testCount, failCount, trailerBuffer, 0, NULL, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtTrailerParsing_NoDataPointer");

	free(trailerBuffer);
}

/*
	Trailer sections whose length is impossible to determine or ambiguous are rejected, and trailer
	sections that are not complete yet are reported as incomplete.

	FlHttp.h applies the rules of FlHttpParseRequestLength for the trailer section unchanged. A trailer
	section with a Content-Length field, a Transfer-Encoding field or a field whose name begins with
	Transfer-Encoding states the length of the request a second time, a first line that is folded can
	be read in two ways, and a field line with whitespace before its colon, without a colon or with a
	name that is not a token, and a bare carriage return, are ambiguous. Nothing is written to the buffer
	for any of them.
*/
static void FlHttpUtTrailerErrors(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlHttpUtTextResultExpectation expectations[] =
	{
		{ "Content-Length: 5\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_ContentLength" },
		{ "content-length: 0\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_ContentLengthLowerCase" },
		{ "A: 1\r\nContent-Length: 0\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_ContentLengthAfterField" },
		{ "Transfer-Encoding: chunked\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_TransferEncoding" },
		{ "transfer-encoding: gzip\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_TransferEncodingLowerCase" },
		{ "Transfer-Encodingx: a\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_ObfuscatedTransferEncoding" },
		{ "Transfer-Encoding-Extra: a\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_LongerTransferEncodingName" },
		{ " A: 1\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_FoldedFirstLine" },
		{ "\tA: 1\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_TabFoldedFirstLine" },
		{ "A : 1\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_WhitespaceBeforeColon" },
		{ "A\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_NoColon" },
		{ ":a\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_EmptyName" },
		{ "A(: 1\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_NameNotToken" },
		{ "A: 1\rX\r\n\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_BareCarriageReturn" },
		{ "A: 1\r\n\r\r\n", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_BareCarriageReturnInEmptyLine" },
		{ "\rX", FL_HTTP_UT_EXPECT_INVALID_DATA, "FlHttpUtTrailerErrors_LeadingBareCarriageReturn" },
		{ "", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtTrailerErrors_Empty" },
		{ "\r", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtTrailerErrors_CarriageReturnOnly" },
		{ "A", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtTrailerErrors_NameOnly" },
		{ "A: 1", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtTrailerErrors_LineUnterminated" },
		{ "A: 1\r", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtTrailerErrors_CarriageReturnLast" },
		{ "A: 1\r\n", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtTrailerErrors_NoEmptyLine" },
		{ "A: 1\r\n\r", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtTrailerErrors_EmptyLineUnterminated" },
		{ "A: 1\r\n b", FL_HTTP_UT_EXPECT_MORE_DATA, "FlHttpUtTrailerErrors_FoldUnterminated" }
	};

	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(trailerBuffer != NULL, "FlHttpUtTrailerErrors_BufferAllocation");
	if (trailerBuffer == NULL)
	{
		return;
	}

	for (size_t i = 0; i != sizeof(expectations) / sizeof(expectations[0]); ++i)
	{
		FlHttpUtExpectTrailerResult(testCount, failCount, trailerBuffer, strlen(expectations[i].text), expectations[i].text, FlHttpUtGetExpectedResult(expectations[i].expectedResult), expectations[i].testName);
	}

	free(trailerBuffer);
}

/*
	The size of the buffer of the parsed trailer section.

	FlHttp.h states that a call with no buffer reports the required size with
	HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and the size of the trailer section, that a buffer of
	exactly that size is enough, that the continuation context stays valid after that result, so the call
	can be repeated, also with more data, and that nothing is written to the buffer unless the function
	returns S_OK. A trailer section that is rejected is reported as rejected also when the buffer is too
	small.
*/
static void FlHttpUtTrailerOutputBuffer(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char trailer[] = "A: 1\r\nB: 2\r\na: 3\r\n\r\n";
	static const char message[] = "A: 1\r\nB: 2\r\na: 3\r\n\r\nGET /next HTTP/1.1\r\n\r\n";
	static const char rejected[] = "Content-Length: 1\r\n\r\n";
	static const char expectedText[] = "A[1][3]\nB[2]\n";
	size_t trailerSize = sizeof(trailer) - 1;

	uint8_t* buffer = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	uint8_t* singleCallBytes = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(buffer != NULL && singleCallBytes != NULL, "FlHttpUtTrailerOutputBuffer_BufferAllocation");
	if (buffer == NULL || singleCallBytes == NULL)
	{
		free(buffer);
		free(singleCallBytes);
		return;
	}
	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)buffer;

	// The single call that the other calls are compared with.
	size_t singleDataSize = 0;
	size_t singleTrailerDataSize = 0;
	size_t singleTrailerCount = 0;
	HRESULT result = FlHttpUtParseTrailerOnce(trailerSize, trailer, &singleDataSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &singleTrailerDataSize, &singleTrailerCount);
	char text[FL_HTTP_UT_FORMATTED_BODY_TEXT_SIZE];
	size_t textLength = 0;
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && singleDataSize == trailerSize && singleTrailerCount == 2 && FlHttpUtIsParsedTrailerWellFormed(singleTrailerDataSize, singleTrailerCount, trailerBuffer) && FlHttpUtFormatParsedTrailer(singleTrailerCount, trailerBuffer, sizeof(text), text, &textLength) && FlHttpUtIsTextEqual(textLength, text, expectedText), "FlHttpUtTrailerOutputBuffer_SingleCall");
	memcpy(singleCallBytes, buffer, singleTrailerDataSize);

	// No buffer reports the required size and the size of the trailer section.
	FlHttpTrailerParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	size_t parsedDataSize = 0;
	size_t parsedTrailerDataSize = 0;
	size_t parsedTrailerCount = FL_HTTP_UT_POISON_SIZE;
	result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, &parsingContinuationContext, 0, NULL, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER && parsedDataSize == trailerSize && parsedTrailerDataSize == singleTrailerDataSize && parsedTrailerCount == 0, "FlHttpUtTrailerOutputBuffer_SizeQuery");

	// The same context again, still without a buffer, gives the same answer.
	result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, &parsingContinuationContext, 0, NULL, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER && parsedDataSize == trailerSize && parsedTrailerDataSize == singleTrailerDataSize, "FlHttpUtTrailerOutputBuffer_RepeatedSizeQuery");

	// The same context with a buffer of exactly the required size, and with more data received in the
	// meantime, writes what the single call wrote, and nothing after it.
	memset(buffer, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	result = FlHttpParseRequestTrailer(sizeof(message) - 1, message, &parsedDataSize, &parsingContinuationContext, singleTrailerDataSize, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == trailerSize && parsedTrailerDataSize == singleTrailerDataSize && parsedTrailerCount == singleTrailerCount, "FlHttpUtTrailerOutputBuffer_RetryWithExactBuffer");
	FL_UT_CHECK(memcmp(buffer, singleCallBytes, singleTrailerDataSize) == 0, "FlHttpUtTrailerOutputBuffer_RetrySameAsSingleCall");
	FL_UT_CHECK(FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_TRAILER_SIZE - singleTrailerDataSize, buffer + singleTrailerDataSize, FL_HTTP_UT_POISON_BYTE), "FlHttpUtTrailerOutputBuffer_NothingWrittenPastSize");

	// A buffer one byte too small is not written at all.
	memset(buffer, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, &parsingContinuationContext, singleTrailerDataSize - 1, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER && parsedTrailerDataSize == singleTrailerDataSize && parsedTrailerCount == 0, "FlHttpUtTrailerOutputBuffer_OneByteShort");
	FL_UT_CHECK(FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_TRAILER_SIZE, buffer, FL_HTTP_UT_POISON_BYTE), "FlHttpUtTrailerOutputBuffer_OneByteShortNothingWritten");

	// Nothing is written while the trailer section is incomplete.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestTrailer(trailerSize - 1, trailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedTrailerDataSize == 0 && parsedTrailerCount == 0 && FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_TRAILER_SIZE, buffer, FL_HTTP_UT_POISON_BYTE), "FlHttpUtTrailerOutputBuffer_NothingWrittenWhileIncomplete");

	// A rejected trailer section is rejected also when the buffer is too small.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	result = FlHttpParseRequestTrailer(sizeof(rejected) - 1, rejected, &parsedDataSize, &parsingContinuationContext, 0, NULL, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerOutputBuffer_RejectedWithoutBuffer");

	free(buffer);
	free(singleCallBytes);
}

// Parses a trailer section with a buffer of exactly FL_HTTP_MAX_PARSED_TRAILER_SIZE bytes and checks
// that it is accepted whole, with the expected number of entries, and gives a well formed parsed
// trailer section that fits in the buffer.
static void FlHttpUtExpectTrailerWithinMaximumSize(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_TRAILER_SIZE) FlHttpParsedRequestHeader* trailerBuffer, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t expectedTrailerCount, _In_z_ const char* testName)
{
	size_t parsedDataSize = 0;
	size_t parsedTrailerDataSize = 0;
	size_t parsedTrailerCount = 0;
	HRESULT result = FlHttpUtParseTrailerOnce(requestDataSize, requestData, &parsedDataSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	int isCorrect = result == FL_HTTP_UT_RESULT_SUCCESS &&
		parsedDataSize == requestDataSize &&
		parsedTrailerCount == expectedTrailerCount &&
		FlHttpUtIsParsedTrailerWellFormed(parsedTrailerDataSize, parsedTrailerCount, trailerBuffer);

	++(*testCount);
	if (!isCorrect)
	{
		++(*failCount);
		printf("FAIL [%s]: result 0x%08lX, %zu entries, parsed trailer size %zu of at most %zu\n", testName, (unsigned long)result, parsedTrailerCount, parsedTrailerDataSize, (size_t)FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	}
}

// Parses a trailer section with both parsers, FlHttpParseRequestLength after the last chunk of a
// chunked request, and checks that both give the expected result, which is what a trailer section at
// or past a limit must give with both. The limits on the number of names, which only
// FlHttpParseRequestTrailer has, are checked separately.
static void FlHttpUtExpectSameTrailerLimitResult(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_TRAILER_SIZE) FlHttpParsedRequestHeader* trailerBuffer, _Inout_updates_bytes_(FL_HTTP_UT_BUILD_BUFFER_SIZE) uint8_t* requestBuffer, _In_ size_t lastChunkSize, _In_ size_t trailerSize, _In_ HRESULT expectedResult, _In_z_ const char* testName)
{
	size_t parsedDataSize = 0;
	size_t parsedTrailerDataSize = 0;
	size_t parsedTrailerCount = 0;
	HRESULT trailerResult = FlHttpUtParseTrailerOnce(trailerSize, requestBuffer + lastChunkSize, &parsedDataSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	size_t requestSize = 0;
	HRESULT lengthResult = FlHttpUtParseOnce(lastChunkSize + trailerSize, requestBuffer, &requestSize);

	int isCorrect = trailerResult == expectedResult && lengthResult == expectedResult;
	if (isCorrect && expectedResult == FL_HTTP_UT_RESULT_SUCCESS)
	{
		isCorrect = parsedDataSize == trailerSize && requestSize == lastChunkSize + trailerSize && FlHttpUtIsParsedTrailerWellFormed(parsedTrailerDataSize, parsedTrailerCount, trailerBuffer);
	}

	++(*testCount);
	if (!isCorrect)
	{
		++(*failCount);
		printf("FAIL [%s]: length parser 0x%08lX, trailer parser 0x%08lX, expected 0x%08lX\n", testName, (unsigned long)lengthResult, (unsigned long)trailerResult, (unsigned long)expectedResult);
	}
}

/*
	The limits of the trailer section.

	FlHttp.h states that the trailer parser applies the limits of FlHttpParseRequestLength to the trailer
	section in the same way, measured from the first byte of the trailer section, and that a trailer
	section with more than FL_HTTP_MAX_HEADER_COUNT distinct names is refused as well, which the length
	parser does not limit. FL_HTTP_MAX_PARSED_TRAILER_SIZE holds the parsed form of every trailer section
	that is accepted, which is checked with the trailer sections that give the most output for their
	bytes.
*/
static void FlHttpUtTrailerLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char lastChunk[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n";
	static const char shortestFieldLine[] = "a:\n";
	static const char shortContinuationLine[] = " b\n";
	static const char foldedFieldLine[] = "X:a\n";
	size_t lastChunkSize = sizeof(lastChunk) - 1;

	uint8_t* requestBuffer = (uint8_t*)malloc(FL_HTTP_UT_BUILD_BUFFER_SIZE);
	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(requestBuffer != NULL && trailerBuffer != NULL, "FlHttpUtTrailerLimits_BufferAllocation");
	if (requestBuffer == NULL || trailerBuffer == NULL)
	{
		free(requestBuffer);
		free(trailerBuffer);
		return;
	}
	memcpy(requestBuffer, lastChunk, lastChunkSize);
	char* trailer = (char*)requestBuffer + lastChunkSize;

	for (size_t step = 0; step != 2; ++step)
	{
		HRESULT expectedResult = (step == 0) ? FL_HTTP_UT_RESULT_SUCCESS : FL_HTTP_UT_RESULT_INVALID_DATA;

		// The number of distinct names, which only the trailer parser limits.
		{
			size_t offset = 0;
			for (size_t nameIndex = 0; nameIndex != FL_HTTP_MAX_HEADER_COUNT + step; ++nameIndex)
			{
				offset = FlHttpUtAppendNumberedFieldLine(trailer, offset, 'T', nameIndex);
			}
			memcpy(trailer + offset, "\r\n", 2);
			offset += 2;

			size_t parsedDataSize = 0;
			size_t parsedTrailerDataSize = 0;
			size_t parsedTrailerCount = 0;
			HRESULT result = FlHttpUtParseTrailerOnce(offset, trailer, &parsedDataSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
			size_t requestSize = 0;
			HRESULT lengthResult = FlHttpUtParseOnce(lastChunkSize + offset, requestBuffer, &requestSize);
			if (step == 0)
			{
				FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == offset && parsedTrailerCount == FL_HTTP_MAX_HEADER_COUNT && FlHttpUtIsParsedTrailerWellFormed(parsedTrailerDataSize, parsedTrailerCount, trailerBuffer), "FlHttpUtTrailerLimits_NameCountAtLimit");
			}
			else
			{
				FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerLimits_NameCountOverLimit");
			}
			FL_UT_CHECK(lengthResult == FL_HTTP_UT_RESULT_SUCCESS && requestSize == lastChunkSize + offset, (step == 0) ? "FlHttpUtTrailerLimits_LengthParserNameCountAtLimit" : "FlHttpUtTrailerLimits_LengthParserNameCountOverLimit");
		}

		// The number of field lines.
		{
			size_t offset = 0;
			for (size_t i = 0; i != FL_HTTP_MAX_FIELD_LINE_COUNT + step; ++i)
			{
				offset = FlHttpUtAppendFieldLine(trailer, offset, 4);
			}
			memcpy(trailer + offset, "\r\n", 2);
			FlHttpUtExpectSameTrailerLimitResult(testCount, failCount, trailerBuffer, requestBuffer, lastChunkSize, offset + 2, expectedResult, (step == 0) ? "FlHttpUtTrailerLimits_FieldLineCountAtLimit" : "FlHttpUtTrailerLimits_FieldLineCountOverLimit");
		}

		// The size of the trailer section, filled with many field lines.
		{
			size_t offset = FlHttpUtFillWithShortFieldLines(trailer, 0, FL_HTTP_MAX_HEADER_SECTION_SIZE + step - 2);
			memcpy(trailer + offset, "\r\n", 2);
			FlHttpUtExpectSameTrailerLimitResult(testCount, failCount, trailerBuffer, requestBuffer, lastChunkSize, offset + 2, expectedResult, (step == 0) ? "FlHttpUtTrailerLimits_SectionSizeAtLimit" : "FlHttpUtTrailerLimits_SectionSizeOverLimit");
		}

		// The size of a single field line.
		{
			size_t offset = FlHttpUtAppendFieldLine(trailer, 0, FL_HTTP_MAX_FIELD_LINE_SIZE + step);
			memcpy(trailer + offset, "\r\n", 2);
			FlHttpUtExpectSameTrailerLimitResult(testCount, failCount, trailerBuffer, requestBuffer, lastChunkSize, offset + 2, expectedResult, (step == 0) ? "FlHttpUtTrailerLimits_FieldLineSizeAtLimit" : "FlHttpUtTrailerLimits_FieldLineSizeOverLimit");
		}
	}

	// A trailer section that has already grown past the limit is refused while its last line is still
	// unterminated, also when the byte that crosses the limit arrives in a call of its own.
	{
		size_t partialLineOffset = FlHttpUtFillWithShortFieldLines(trailer, 0, FL_HTTP_MAX_HEADER_SECTION_SIZE - FL_HTTP_UT_PARTIAL_TRAILER_LINE_SIZE);
		memset(trailer + partialLineOffset, 'a', FL_HTTP_UT_PARTIAL_TRAILER_LINE_SIZE + 1);
		memcpy(trailer + partialLineOffset, "X:", 2);

		FlHttpUtExpectTrailerResult(testCount, failCount, trailerBuffer, FL_HTTP_MAX_HEADER_SECTION_SIZE, trailer, FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtTrailerLimits_UnterminatedLineWithinLimit");
		FlHttpUtExpectTrailerResult(testCount, failCount, trailerBuffer, FL_HTTP_MAX_HEADER_SECTION_SIZE + 1, trailer, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTrailerLimits_UnterminatedLineOverLimit");

		FlHttpTrailerParsingContinuationContext parsingContinuationContext;
		memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
		size_t parsedDataSize = 0;
		size_t parsedTrailerDataSize = 0;
		size_t parsedTrailerCount = 0;
		HRESULT result = FlHttpParseRequestTrailer(FL_HTTP_MAX_HEADER_SECTION_SIZE, trailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize == partialLineOffset, "FlHttpUtTrailerLimits_ResumedSetup");
		result = FlHttpParseRequestTrailer(FL_HTTP_MAX_HEADER_SECTION_SIZE + 1, trailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTrailerLimits_ResumedUnterminatedLineOverLimit");
	}

	// The trailer sections that come closest to FL_HTTP_MAX_PARSED_TRAILER_SIZE: the most field lines of
	// the shortest form, whose empty values need the most padding, the most distinct names followed by
	// such lines, the most continuation lines, a trailer section at its limit filled by a single value,
	// and the most distinct names followed by long values.
	{
		size_t offset = 0;
		for (size_t i = 0; i != FL_HTTP_MAX_FIELD_LINE_COUNT; ++i)
		{
			memcpy(trailer + offset, shortestFieldLine, sizeof(shortestFieldLine) - 1);
			offset += sizeof(shortestFieldLine) - 1;
		}
		trailer[offset] = '\n';
		FlHttpUtExpectTrailerWithinMaximumSize(testCount, failCount, trailerBuffer, offset + 1, trailer, 1, "FlHttpUtTrailerLimits_MaximumSizeShortestFieldLines");
	}
	{
		size_t offset = 0;
		for (size_t nameIndex = 0; nameIndex != FL_HTTP_MAX_HEADER_COUNT - 1; ++nameIndex)
		{
			offset = FlHttpUtAppendNumberedFieldLine(trailer, offset, 'H', nameIndex);
		}
		for (size_t i = FL_HTTP_MAX_HEADER_COUNT - 1; i != FL_HTTP_MAX_FIELD_LINE_COUNT; ++i)
		{
			memcpy(trailer + offset, shortestFieldLine, sizeof(shortestFieldLine) - 1);
			offset += sizeof(shortestFieldLine) - 1;
		}
		trailer[offset] = '\n';
		FlHttpUtExpectTrailerWithinMaximumSize(testCount, failCount, trailerBuffer, offset + 1, trailer, FL_HTTP_MAX_HEADER_COUNT, "FlHttpUtTrailerLimits_MaximumSizeDistinctNamesAndShortestFieldLines");
	}
	{
		size_t offset = 0;
		memcpy(trailer + offset, foldedFieldLine, sizeof(foldedFieldLine) - 1);
		offset += sizeof(foldedFieldLine) - 1;
		for (size_t i = 0; i != FL_HTTP_MAX_FIELD_LINE_COUNT - 1; ++i)
		{
			memcpy(trailer + offset, shortContinuationLine, sizeof(shortContinuationLine) - 1);
			offset += sizeof(shortContinuationLine) - 1;
		}
		trailer[offset] = '\n';
		FlHttpUtExpectTrailerWithinMaximumSize(testCount, failCount, trailerBuffer, offset + 1, trailer, 1, "FlHttpUtTrailerLimits_MaximumSizeContinuationLines");
	}
	{
		size_t offset = FlHttpUtAppendFieldLine(trailer, 0, FL_HTTP_MAX_HEADER_SECTION_SIZE - 4);
		memcpy(trailer + offset, "\r\n", 2);
		FlHttpUtExpectTrailerWithinMaximumSize(testCount, failCount, trailerBuffer, offset + 2, trailer, 1, "FlHttpUtTrailerLimits_MaximumSizeSingleValue");
	}
	{
		size_t offset = 0;
		for (size_t nameIndex = 0; nameIndex != FL_HTTP_MAX_HEADER_COUNT - 1; ++nameIndex)
		{
			offset = FlHttpUtAppendNumberedFieldLine(trailer, offset, 'H', nameIndex);
		}
		offset = FlHttpUtFillWithFieldLines(trailer, offset, FL_HTTP_MAX_HEADER_SECTION_SIZE - 2);
		memcpy(trailer + offset, "\r\n", 2);
		FlHttpUtExpectTrailerWithinMaximumSize(testCount, failCount, trailerBuffer, offset + 2, trailer, FL_HTTP_MAX_HEADER_COUNT, "FlHttpUtTrailerLimits_MaximumSizeDistinctNamesAndLongValues");
	}

	free(requestBuffer);
	free(trailerBuffer);
}

/*
	Thousands of randomly mutated trailer sections are parsed by FlHttpParseRequestTrailer and, after
	the last chunk of a chunked request, by FlHttpParseRequestLength.

	FlHttp.h states that the trailer parser rejects a trailer section exactly when the length parser
	does, apart from the limit on the number of names, which the short trailer sections of this case can
	not reach. Both must give the same result, and the same consumed size measured from the beginning of
	the trailer section, and an accepted trailer section must give a well formed parsed trailer section.
	Feeding the same trailer section one byte at a time must reach the same result and write the same
	bytes into the same buffer as a single call does.
*/
static void FlHttpUtTrailerMatchesLengthParser(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char lastChunk[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n";
	static const char seedTrailers[FL_HTTP_UT_TRAILER_SEED_COUNT][96] =
	{
		"X-Checksum: abc\r\nX-Count: 4\r\n\r\n",
		"A: 1\r\n b\r\n\tc\r\na: d\r\nB:\r\n\r\nGET / HTTP/1.1\r\n\r\n",
		"\r\n",
		"Trailer-Note: all done\nY: z\n\n"
	};
	size_t lastChunkSize = sizeof(lastChunk) - 1;

	uint8_t* trailerBytes = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	uint8_t* singleCallBytes = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(trailerBytes != NULL && singleCallBytes != NULL, "FlHttpUtTrailerMatchesLengthParser_BufferAllocation");
	if (trailerBytes == NULL || singleCallBytes == NULL)
	{
		free(trailerBytes);
		free(singleCallBytes);
		return;
	}
	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)trailerBytes;

	uint8_t message[sizeof(lastChunk) - 1 + FL_HTTP_UT_MUTATION_BUFFER_SIZE];
	memcpy(message, lastChunk, lastChunkSize);
	uint8_t* trailer = message + lastChunkSize;

	uint32_t randomState = 0x31415927U;
	size_t inconsistentCount = 0;
	size_t incrementalMismatchCount = 0;
	size_t incorrectStepCount = 0;
	size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;
	for (size_t iteration = 0; iteration != FL_HTTP_UT_MUTATION_ITERATION_COUNT; ++iteration)
	{
		size_t failureCountBefore = inconsistentCount + incrementalMismatchCount + incorrectStepCount;

		const char* seedTrailer = seedTrailers[iteration % FL_HTTP_UT_TRAILER_SEED_COUNT];
		size_t seedTrailerSize = strlen(seedTrailer);
		memcpy(trailer, seedTrailer, seedTrailerSize);
		size_t trailerSize = FlHttpUtMutateMessage(trailer, seedTrailerSize, &randomState);

		size_t singleDataSize = 0;
		size_t singleTrailerDataSize = 0;
		size_t singleTrailerCount = 0;
		HRESULT singleResult = FlHttpUtParseTrailerOnce(trailerSize, trailer, &singleDataSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &singleTrailerDataSize, &singleTrailerCount);
		size_t requestSize = 0;
		HRESULT lengthResult = FlHttpUtParseOnce(lastChunkSize + trailerSize, message, &requestSize);

		int isConsistent = 0;
		if (singleResult == FL_HTTP_UT_RESULT_SUCCESS)
		{
			isConsistent = lengthResult == FL_HTTP_UT_RESULT_SUCCESS && requestSize == lastChunkSize + singleDataSize && FlHttpUtIsParsedTrailerWellFormed(singleTrailerDataSize, singleTrailerCount, trailerBuffer);
			memcpy(singleCallBytes, trailerBytes, singleTrailerDataSize);
		}
		else if (singleResult == FL_HTTP_UT_RESULT_MORE_DATA)
		{
			isConsistent = lengthResult == FL_HTTP_UT_RESULT_MORE_DATA && requestSize == lastChunkSize + singleDataSize && singleTrailerDataSize == 0 && singleTrailerCount == 0;
		}
		else if (singleResult == FL_HTTP_UT_RESULT_INVALID_DATA)
		{
			isConsistent = lengthResult == FL_HTTP_UT_RESULT_INVALID_DATA && singleDataSize == 0 && singleTrailerDataSize == 0 && singleTrailerCount == 0;
		}
		if (!isConsistent)
		{
			++inconsistentCount;
		}

		size_t incrementalDataSize = 0;
		size_t incrementalTrailerDataSize = 0;
		size_t incrementalTrailerCount = 0;
		HRESULT incrementalResult = FlHttpUtParseTrailerIncrementally(trailerSize, trailer, 1, &incrementalDataSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &incrementalTrailerDataSize, &incrementalTrailerCount, &incorrectStepCount);
		if (incrementalResult != singleResult || incrementalDataSize != singleDataSize || incrementalTrailerDataSize != singleTrailerDataSize || incrementalTrailerCount != singleTrailerCount ||
			(singleResult == FL_HTTP_UT_RESULT_SUCCESS && memcmp(singleCallBytes, trailerBytes, singleTrailerDataSize) != 0))
		{
			++incrementalMismatchCount;
		}

		if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION && inconsistentCount + incrementalMismatchCount + incorrectStepCount != failureCountBefore)
		{
			firstFailingIteration = iteration;
			printf("FAIL [FlHttpUtTrailerMatchesLengthParser]: first failing iteration %zu, seed trailer section %zu\n", iteration, iteration % FL_HTTP_UT_TRAILER_SEED_COUNT);
		}
	}

	FL_UT_CHECK(inconsistentCount == 0, "FlHttpUtTrailerMatchesLengthParser_SameRulesAsLengthParser");
	FL_UT_CHECK(incrementalMismatchCount == 0, "FlHttpUtTrailerMatchesLengthParser_IncrementalMatchesSingleCall");
	FL_UT_CHECK(incorrectStepCount == 0, "FlHttpUtTrailerMatchesLengthParser_ContinuationSteps");

	free(trailerBytes);
	free(singleCallBytes);
}

/*
	The parsed trailer section does not depend on the request data.

	FlHttp.h states that the parsed trailer section holds copies and that none of its pointers points
	into the request data, so the caller may reuse the receive buffer as soon as the function returns.
	The receive buffer is overwritten and released, and the parsed trailer section must still give the
	same text and stay inside its own buffer.
*/
static void FlHttpUtTrailerSelfContained(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char trailer[] = "X-Checksum: abc\r\nx-checksum: def\r\nNote: all\r\n done\r\n\r\n";
	static const char expectedText[] = "X-Checksum[abc][def]\nNote[all done]\n";
	size_t trailerSize = sizeof(trailer) - 1;

	char* receiveBuffer = (char*)malloc(trailerSize);
	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(receiveBuffer != NULL && trailerBuffer != NULL, "FlHttpUtTrailerSelfContained_BufferAllocation");
	if (receiveBuffer == NULL || trailerBuffer == NULL)
	{
		free(receiveBuffer);
		free(trailerBuffer);
		return;
	}
	memcpy(receiveBuffer, trailer, trailerSize);

	size_t parsedDataSize = 0;
	size_t parsedTrailerDataSize = 0;
	size_t parsedTrailerCount = 0;
	HRESULT result = FlHttpUtParseTrailerOnce(trailerSize, receiveBuffer, &parsedDataSize, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == trailerSize && FlHttpUtIsParsedTrailerWellFormed(parsedTrailerDataSize, parsedTrailerCount, trailerBuffer), "FlHttpUtTrailerSelfContained_Parsed");

	memset(receiveBuffer, 'Z', trailerSize);
	free(receiveBuffer);

	char text[FL_HTTP_UT_FORMATTED_BODY_TEXT_SIZE];
	size_t textLength = 0;
	int isFormatted = result == FL_HTTP_UT_RESULT_SUCCESS && FlHttpUtFormatParsedTrailer(parsedTrailerCount, trailerBuffer, sizeof(text), text, &textLength);
	FL_UT_CHECK(isFormatted && FlHttpUtIsTextEqual(textLength, text, expectedText), "FlHttpUtTrailerSelfContained_TextAfterReceiveBufferReleased");
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && FlHttpUtIsParsedTrailerWellFormed(parsedTrailerDataSize, parsedTrailerCount, trailerBuffer), "FlHttpUtTrailerSelfContained_InsideOwnBuffer");

	free(trailerBuffer);
}

// Calls the trailer parser with a continuation context and returns a non-zero value when it rejects
// the call with every output at zero, which is how a context that the parser did not produce must be
// answered.
static int FlHttpUtIsTrailerContextRejected(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _Inout_ FlHttpTrailerParsingContinuationContext* parsingContinuationContext, _Out_writes_bytes_(FL_HTTP_MAX_PARSED_TRAILER_SIZE) FlHttpParsedRequestHeader* trailerBuffer)
{
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	size_t parsedTrailerDataSize = FL_HTTP_UT_POISON_SIZE;
	size_t parsedTrailerCount = FL_HTTP_UT_POISON_SIZE;
	HRESULT result = FlHttpParseRequestTrailer(requestDataSize, requestData, &parsedDataSize, parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	return result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerDataSize == 0 && parsedTrailerCount == 0;
}

/*
	A continuation context that FlHttpParseRequestTrailer did not produce is rejected instead of being
	trusted.

	The context is memory of the caller, so the contexts of the other parsers, in whatever state they
	stopped, a context filled with zero bytes except for a parsed size, a context claiming more data than
	the buffer holds, and trailer data that the caller changed between calls, must all be answered with a
	documented result. Contexts filled with arbitrary bytes must never make the parser report anything
	but a documented result and a well formed parsed trailer section.
*/
static void FlHttpUtTrailerContextRejected(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char header[] = "GET /index.html HTTP/1.1\r\nHost: example.org\r\n\r\n";
	static const char chunkedHeader[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n";
	static const char chunkedRequest[] = "POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\nA: 1\r\n\r\n";
	static const char contentLengthRequest[] = "POST / HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO";
	static const char trailer[] = "A: 1\r\nB: 2\r\n\r\n";
	size_t headerSize = sizeof(header) - 1;
	size_t chunkedHeaderSize = sizeof(chunkedHeader) - 1;
	size_t chunkedRequestSize = sizeof(chunkedRequest) - 1;
	size_t trailerSize = sizeof(trailer) - 1;

	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(trailerBuffer != NULL, "FlHttpUtTrailerContextRejected_BufferAllocation");
	if (trailerBuffer == NULL)
	{
		return;
	}

	FlHttpTrailerParsingContinuationContext parsingContinuationContext;
	size_t parsedDataSize = 0;
	size_t parsedTrailerDataSize = 0;
	size_t parsedTrailerCount = 0;
	HRESULT result;

	// Contexts of the header parser, waiting in the header section and with the header section complete.
	{
		FlHttpRequestHeaderParsingContinuationContext headerContext;
		size_t parsedRequestSize = 0;
		for (size_t state = 0; state != 2; ++state)
		{
			memset(&headerContext, 0, sizeof(headerContext));
			result = FlHttpParseRequestHeader((state == 0) ? (headerSize - 4) : headerSize, header, &parsedDataSize, &headerContext, 0, NULL, &parsedRequestSize);
			FL_UT_CHECK(result == ((state == 0) ? FL_HTTP_UT_RESULT_MORE_DATA : FL_HTTP_UT_RESULT_INSUFFICIENT_BUFFER), "FlHttpUtTrailerContextRejected_HeaderStateSetup");
			parsingContinuationContext.requestParsingContext = headerContext.requestParsingContext;
			FL_UT_CHECK(FlHttpUtIsTrailerContextRejected(headerSize, header, &parsingContinuationContext, trailerBuffer), (state == 0) ? "FlHttpUtTrailerContextRejected_HeaderSectionState" : "FlHttpUtTrailerContextRejected_HeaderCompleteState");
		}
	}

	// Contexts of the length parser that wait for a message body, in a chunk size line, in chunk data,
	// for the line terminator after chunk data, and in a trailer section that does not begin at the
	// beginning of the data. The message body of the chunked request is "5\r\nHELLO\r\n0\r\nA: 1\r\n\r\n",
	// and the length parser is stopped after "5\r", after "5\r\nHE", after "5\r\nHELLO\r" and after
	// "5\r\nHELLO\r\n0\r\nA: ".
	{
		static const size_t stopOffsetsInBody[4] = { 2, 5, 9, 16 };
		static const char* const stateNames[4] =
		{
			"FlHttpUtTrailerContextRejected_ChunkSizeLineState",
			"FlHttpUtTrailerContextRejected_ChunkDataState",
			"FlHttpUtTrailerContextRejected_ChunkDataTerminatorState",
			"FlHttpUtTrailerContextRejected_TrailerOfWholeRequestState"
		};
		for (size_t i = 0; i != sizeof(stopOffsetsInBody) / sizeof(stopOffsetsInBody[0]); ++i)
		{
			FlHttpParsingContinuationContext requestParsingContext;
			memset(&requestParsingContext, 0, sizeof(requestParsingContext));
			result = FlHttpParseRequestLength(chunkedHeaderSize + stopOffsetsInBody[i], chunkedRequest, &parsedDataSize, &requestParsingContext);
			FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, stateNames[i]);
			parsingContinuationContext.requestParsingContext = requestParsingContext;
			FL_UT_CHECK(FlHttpUtIsTrailerContextRejected(chunkedRequestSize, chunkedRequest, &parsingContinuationContext, trailerBuffer), stateNames[i]);
		}

		FlHttpParsingContinuationContext contentLengthContext;
		memset(&contentLengthContext, 0, sizeof(contentLengthContext));
		result = FlHttpParseRequestLength(sizeof(contentLengthRequest) - 2, contentLengthRequest, &parsedDataSize, &contentLengthContext);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA, "FlHttpUtTrailerContextRejected_ContentLengthBodyStateSetup");
		parsingContinuationContext.requestParsingContext = contentLengthContext;
		FL_UT_CHECK(FlHttpUtIsTrailerContextRejected(sizeof(contentLengthRequest) - 1, contentLengthRequest, &parsingContinuationContext, trailerBuffer), "FlHttpUtTrailerContextRejected_ContentLengthBodyState");
	}

	// A context filled with zero bytes except for a parsed size has not parsed anything, so it can not
	// have parsed that much.
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	parsingContinuationContext.requestParsingContext.parsedSize = 1;
	FL_UT_CHECK(FlHttpUtIsTrailerContextRejected(trailerSize, trailer, &parsingContinuationContext, trailerBuffer), "FlHttpUtTrailerContextRejected_ParsedSizeWithoutState");

	// A context of the trailer parser claiming to have parsed more than the buffer holds.
	FlHttpTrailerParsingContinuationContext trailerSectionContext;
	memset(&trailerSectionContext, 0, sizeof(trailerSectionContext));
	result = FlHttpParseRequestTrailer(trailerSize - 4, trailer, &parsedDataSize, &trailerSectionContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_MORE_DATA && parsedDataSize == 6, "FlHttpUtTrailerContextRejected_TrailerStateSetup");
	parsingContinuationContext = trailerSectionContext;
	parsingContinuationContext.requestParsingContext.parsedSize = trailerSize + 1;
	FL_UT_CHECK(FlHttpUtIsTrailerContextRejected(trailerSize, trailer, &parsingContinuationContext, trailerBuffer), "FlHttpUtTrailerContextRejected_ParsedPastBuffer");

	// A context of the trailer parser is not a context of the header parser.
	{
		FlHttpRequestHeaderParsingContinuationContext headerContext;
		headerContext.requestParsingContext = trailerSectionContext.requestParsingContext;
		size_t parsedRequestSize = 0;
		result = FlHttpParseRequestHeader(trailerSize, trailer, &parsedDataSize, &headerContext, 0, NULL, &parsedRequestSize);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtTrailerContextRejected_TrailerStateGivenToHeaderParser");
	}

	// Trailer data that the caller changed after it was parsed is walked again, and a trailer section
	// that is no longer one is rejected without anything being written.
	{
		char changedTrailer[sizeof(trailer)];
		memcpy(changedTrailer, trailer, sizeof(trailer));
		parsingContinuationContext = trailerSectionContext;
		changedTrailer[1] = ' ';
		memset(trailerBuffer, FL_HTTP_UT_POISON_BYTE, FL_HTTP_MAX_PARSED_TRAILER_SIZE);
		result = FlHttpParseRequestTrailer(trailerSize, changedTrailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
		FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerContextRejected_ChangedData");
		FL_UT_CHECK(FlHttpUtIsFilledWith(FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, FL_HTTP_UT_POISON_BYTE), "FlHttpUtTrailerContextRejected_ChangedDataNothingWritten");
	}

	// Contexts filled with arbitrary bytes must always be answered with one of the documented results,
	// with sizes the buffers hold, and with a well formed parsed trailer section when one is written.
	// Two of every three contexts get the state of a real context, one that has not begun and one that
	// waits in the trailer section, with offsets within the data, so that the arbitrary bytes also reach
	// the parts of the parser behind the checks of the context.
	{
		uint32_t randomState = 0x6A09E667U;
		size_t incorrectResultCount = 0;
		size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;
		for (size_t iteration = 0; iteration != FL_HTTP_UT_RANDOM_CONTEXT_COUNT; ++iteration)
		{
			uint8_t contextBytes[sizeof(FlHttpTrailerParsingContinuationContext)];
			for (size_t i = 0; i != sizeof(contextBytes); ++i)
			{
				contextBytes[i] = (uint8_t)(FlHttpUtNextRandomValue(&randomState) & 0xFF);
			}
			memcpy(&parsingContinuationContext, contextBytes, sizeof(parsingContinuationContext));

			FlHttpParsingContinuationContext* requestParsingContext = &parsingContinuationContext.requestParsingContext;
			if ((iteration % 3) == 1)
			{
				requestParsingContext->parsingState = trailerSectionContext.requestParsingContext.parsingState;
				requestParsingContext->parsedSize %= trailerSize + 1;
				requestParsingContext->sectionOffset = 0;
				requestParsingContext->fieldLineCount %= FL_HTTP_MAX_FIELD_LINE_COUNT + 1;
			}
			else if ((iteration % 3) == 2)
			{
				requestParsingContext->parsingState = 0;
				requestParsingContext->parsedSize = 0;
				requestParsingContext->sectionOffset = 0;
				requestParsingContext->fieldLineCount %= FL_HTTP_MAX_FIELD_LINE_COUNT + 1;
			}

			parsedDataSize = FL_HTTP_UT_POISON_SIZE;
			parsedTrailerDataSize = FL_HTTP_UT_POISON_SIZE;
			parsedTrailerCount = FL_HTTP_UT_POISON_SIZE;
			result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
			int isCorrect = 0;
			if (result == FL_HTTP_UT_RESULT_INVALID_DATA)
			{
				isCorrect = parsedDataSize == 0 && parsedTrailerDataSize == 0 && parsedTrailerCount == 0;
			}
			else if (result == FL_HTTP_UT_RESULT_MORE_DATA)
			{
				isCorrect = parsedDataSize <= trailerSize && parsedTrailerDataSize == 0 && parsedTrailerCount == 0;
			}
			else if (result == FL_HTTP_UT_RESULT_SUCCESS)
			{
				isCorrect = parsedDataSize <= trailerSize && FlHttpUtIsParsedTrailerWellFormed(parsedTrailerDataSize, parsedTrailerCount, trailerBuffer);
			}
			if (!isCorrect)
			{
				++incorrectResultCount;
				if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION)
				{
					firstFailingIteration = iteration;
					printf("FAIL [FlHttpUtTrailerContextRejected_ArbitraryBytes]: first failing iteration %zu\n", iteration);
				}
			}
		}
		FL_UT_CHECK(incorrectResultCount == 0, "FlHttpUtTrailerContextRejected_ArbitraryBytes");
	}

	free(trailerBuffer);
}

#ifdef NDEBUG

/*
	Parameters that do not meet the requirements of FlHttp.h, which FlHttpParseRequestTrailer reports as
	invalid data instead of using them.

	The function also asserts these requirements, and a failed assertion ends the test process, so this
	case exists only in a build without assertions, which is a build that defines NDEBUG.
*/
static void FlHttpUtTrailerNullParameters(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char trailer[] = "A: 1\r\n\r\n";
	size_t trailerSize = sizeof(trailer) - 1;

	uint8_t* buffer = (uint8_t*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE + sizeof(size_t));
	FL_UT_CHECK(buffer != NULL, "FlHttpUtTrailerNullParameters_BufferAllocation");
	if (buffer == NULL)
	{
		return;
	}
	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)buffer;

	FlHttpTrailerParsingContinuationContext parsingContinuationContext;
	memset(&parsingContinuationContext, 0, sizeof(parsingContinuationContext));
	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	size_t parsedTrailerDataSize = FL_HTTP_UT_POISON_SIZE;
	size_t parsedTrailerCount = FL_HTTP_UT_POISON_SIZE;
	HRESULT result;

	result = FlHttpParseRequestTrailer(trailerSize, trailer, NULL, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedTrailerDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerNullParameters_ParsedDataSize");

	result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, NULL, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerNullParameters_ParsedTrailerDataSize");

	result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, NULL);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerDataSize == 0, "FlHttpUtTrailerNullParameters_ParsedTrailerCount");

	result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, NULL, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerNullParameters_Context");

	result = FlHttpParseRequestTrailer(trailerSize, NULL, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerNullParameters_RequestData");

	result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, NULL, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerNullParameters_TrailerBuffer");

	result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, (FlHttpParsedRequestHeader*)(buffer + 1), &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA && parsedDataSize == 0 && parsedTrailerDataSize == 0 && parsedTrailerCount == 0, "FlHttpUtTrailerNullParameters_MisalignedBuffer");

	// The context was not used by any of those calls, so it still begins a new trailer section.
	result = FlHttpParseRequestTrailer(trailerSize, trailer, &parsedDataSize, &parsingContinuationContext, FL_HTTP_MAX_PARSED_TRAILER_SIZE, trailerBuffer, &parsedTrailerDataSize, &parsedTrailerCount);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_SUCCESS && parsedDataSize == trailerSize && FlHttpUtIsParsedTrailerWellFormed(parsedTrailerDataSize, parsedTrailerCount, trailerBuffer), "FlHttpUtTrailerNullParameters_ContextStillUsable");

	free(buffer);
}

#endif // NDEBUG

#ifdef _WIN32

// ---------------------------------------------------------------------------
// Buffer bounds of the message body readers
// ---------------------------------------------------------------------------

// A memory region whose accessible pages lie between two pages that can not be accessed. begin is the
// first accessible byte and size the number of accessible bytes.
typedef struct
{
	uint8_t* reservation;
	uint8_t* begin;
	size_t size;
} FlHttpUtGuardedRegion;

// Reserves a guarded region of at least minimumSize accessible bytes, so that an access of one byte
// before or after the accessible bytes is an access violation. Returns zero when the region could not
// be made, in which case the region can still be released.
static int FlHttpUtReserveGuardedRegion(_In_ size_t minimumSize, _Out_ FlHttpUtGuardedRegion* region)
{
	SYSTEM_INFO systemInformation;
	GetSystemInfo(&systemInformation);
	size_t pageSize = (size_t)systemInformation.dwPageSize;

	region->size = ((minimumSize + pageSize - 1) / pageSize) * pageSize;
	region->begin = NULL;
	region->reservation = (uint8_t*)VirtualAlloc(NULL, region->size + (2 * pageSize), MEM_RESERVE, PAGE_NOACCESS);
	if (region->reservation == NULL)
	{
		return 0;
	}
	region->begin = (uint8_t*)VirtualAlloc(region->reservation + pageSize, region->size, MEM_COMMIT, PAGE_READWRITE);
	return region->begin != NULL;
}

// Releases a guarded region, also one whose reservation failed, and returns zero when the release
// failed.
static int FlHttpUtReleaseGuardedRegion(_Inout_ FlHttpUtGuardedRegion* region)
{
	if (region->reservation == NULL)
	{
		return 1;
	}
	BOOL isReleased = VirtualFree(region->reservation, 0, MEM_RELEASE);
	region->reservation = NULL;
	region->begin = NULL;
	return isReleased != 0;
}

/*
	Calls the chunk parser and the seek function on data in a guarded region and returns a non-zero
	value when the call returned. Zero is returned when the function read a page that can not be
	accessed, which is an access outside the buffer it was given. isSeek selects the seek function, whose
	seek length is written to parsedDataSize.

	Structured exception handling is what turns such an access into a return value. With a compiler that
	does not have it the access violation ends the test process instead, which fails the test run all the
	same.
*/
static int FlHttpUtParseChunkGuarded(_In_ int isSeek, _In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _Out_ HRESULT* result, _Out_ size_t* parsedDataSize, _Out_ FlHttpParsedChunk* parsedChunk)
{
	*result = FL_HTTP_UT_RESULT_INVALID_DATA;
	*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	memset(parsedChunk, 0, sizeof(FlHttpParsedChunk));
#ifdef _MSC_VER
	__try
	{
		*result = isSeek ? FlHttpSeekToNextRequestChunk(requestDataSize, requestData, parsedDataSize) : FlHttpUtParseChunkOnce(requestDataSize, requestData, parsedDataSize, parsedChunk);
	}
	__except ((GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
	{
		return 0;
	}
	return 1;
#else
	*result = isSeek ? FlHttpSeekToNextRequestChunk(requestDataSize, requestData, parsedDataSize) : FlHttpUtParseChunkOnce(requestDataSize, requestData, parsedDataSize, parsedChunk);
	return 1;
#endif // _MSC_VER
}

/*
	The chunk parser and the seek function never read outside the request data.

	FlHttp.h states that both functions never read outside the range of the request data. Every prefix of
	chunk size lines and line terminators of every result is placed so that it ends at the last byte of
	the accessible pages of a guarded region, and so that it begins at their first byte, so that a read of
	one byte after or before it is a read of a page that can not be accessed. Every result is compared with
	the result of parsing the same bytes in an ordinary buffer.
*/
static void FlHttpUtChunkBuffersGuarded(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const lines[] =
	{
		"5\r\nHELLO",
		"1A;ext=\"v;w\"; b=1\r\n",
		"0;a=\"\\\"\"\r\n",
		"FFFFFFFFFFFFFFEF ; x\r\n",
		";;;\r\n",
		"5;a=\"x\r\n",
		"5\rX",
		"5;a\nb\r\n",
		"\r\n"
	};
	static const char* const terminators[] = { "\r\nX", "\rX", "X\r\n", "\n" };

	FlHttpUtGuardedRegion region;
	int isReserved = FlHttpUtReserveGuardedRegion(FL_HTTP_UT_MESSAGE_BUFFER_SIZE, &region);
	FL_UT_CHECK(isReserved, "FlHttpUtChunkBuffersGuarded_RegionReservation");

	size_t outsideAccessCount = 0;
	size_t mismatchCount = 0;
	if (isReserved)
	{
		uint8_t* dataEnd = region.begin + region.size;
		size_t lineCount = sizeof(lines) / sizeof(lines[0]);
		size_t terminatorCount = sizeof(terminators) / sizeof(terminators[0]);
		for (size_t n = lineCount + terminatorCount, i = 0; i < n; i++)
		{
			int isSeek = i >= lineCount;
			const char* text = isSeek ? terminators[i - lineCount] : lines[i];
			size_t textSize = strlen(text);
			for (size_t prefixSize = 0; prefixSize <= textSize; ++prefixSize)
			{
				FlHttpParsedChunk expectedChunk;
				size_t expectedDataSize = 0;
				HRESULT expectedResult = FL_HTTP_UT_RESULT_INVALID_DATA;
				if (!FlHttpUtParseChunkGuarded(isSeek, prefixSize, text, &expectedResult, &expectedDataSize, &expectedChunk))
				{
					++outsideAccessCount;
					continue;
				}

				for (size_t placement = 0; placement != 2; ++placement)
				{
					uint8_t* guardedData = (placement == 0) ? (dataEnd - prefixSize) : region.begin;
					memcpy(guardedData, text, prefixSize);

					FlHttpParsedChunk parsedChunk;
					size_t parsedDataSize = 0;
					HRESULT result = FL_HTTP_UT_RESULT_INVALID_DATA;
					if (!FlHttpUtParseChunkGuarded(isSeek, prefixSize, guardedData, &result, &parsedDataSize, &parsedChunk))
					{
						++outsideAccessCount;
					}
					else if (result != expectedResult || parsedDataSize != expectedDataSize || (!isSeek && result == FL_HTTP_UT_RESULT_SUCCESS && !FlHttpUtIsSameParsedChunk(&parsedChunk, &expectedChunk)))
					{
						++mismatchCount;
					}
				}
			}
		}
	}

	FL_UT_CHECK(outsideAccessCount == 0, "FlHttpUtChunkBuffersGuarded_NoAccessOutsideBuffers");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtChunkBuffersGuarded_SameResultAsUnguarded");
	FL_UT_CHECK(FlHttpUtReleaseGuardedRegion(&region), "FlHttpUtChunkBuffersGuarded_RegionRelease");
}

// Calls the trailer parser on buffers of guarded regions and returns a non-zero value when the call
// returned, as FlHttpUtParseChunkGuarded does for the chunk parser.
static int FlHttpUtParseTrailerGuarded(_In_ size_t requestDataSize, _In_reads_bytes_(requestDataSize) const void* requestData, _In_ size_t trailerBufferSize, _Out_writes_bytes_to_opt_(trailerBufferSize, *parsedTrailerDataSize) FlHttpParsedRequestHeader* trailerBuffer, _Out_ HRESULT* result, _Out_ size_t* parsedDataSize, _Out_ size_t* parsedTrailerDataSize, _Out_ size_t* parsedTrailerCount)
{
	*result = FL_HTTP_UT_RESULT_INVALID_DATA;
	*parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	*parsedTrailerDataSize = FL_HTTP_UT_POISON_SIZE;
	*parsedTrailerCount = FL_HTTP_UT_POISON_SIZE;
#ifdef _MSC_VER
	__try
	{
		*result = FlHttpUtParseTrailerOnce(requestDataSize, requestData, parsedDataSize, trailerBufferSize, trailerBuffer, parsedTrailerDataSize, parsedTrailerCount);
	}
	__except ((GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION) ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
	{
		return 0;
	}
	return 1;
#else
	*result = FlHttpUtParseTrailerOnce(requestDataSize, requestData, parsedDataSize, trailerBufferSize, trailerBuffer, parsedTrailerDataSize, parsedTrailerCount);
	return 1;
#endif // _MSC_VER
}

/*
	The trailer parser never reads outside the request data and never writes outside the buffer of the
	parsed trailer section.

	FlHttp.h states that the function never reads outside the range of the request data, and that the
	parsed trailer section lies within the first parsedTrailerDataSize bytes of its buffer. Every prefix of
	trailer sections of every result is placed at both ends of the accessible pages of a guarded region,
	and parsed into a buffer that ends at the last byte of the accessible pages of another guarded region
	and is exactly as large as the parsed trailer section. The beginning of the parsed trailer section
	must be aligned, so the few bytes between the end of an unaligned parsed trailer section and the end of
	the pages are filled with a pattern and checked instead. Every result is compared with the result of
	parsing the same bytes into an ordinary buffer.
*/
static void FlHttpUtTrailerBuffersGuarded(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const trailers[] =
	{
		"\r\n",
		"A: 1\r\n\r\n",
		"A: 1\r\n b\r\nB:\r\nb: 2\r\n\r\nGET",
		"X-Checksum: abc\nX: \x01\x80\n\n",
		"Content-Length: 1\r\n\r\n",
		"A: 1\rX\r\n\r\n",
		" A: 1\r\n\r\n"
	};

	FlHttpUtGuardedRegion dataRegion;
	FlHttpUtGuardedRegion outputRegion;
	int isReserved = FlHttpUtReserveGuardedRegion(FL_HTTP_UT_MESSAGE_BUFFER_SIZE, &dataRegion);
	isReserved = FlHttpUtReserveGuardedRegion(FL_HTTP_MAX_PARSED_TRAILER_SIZE, &outputRegion) && isReserved;
	FL_UT_CHECK(isReserved, "FlHttpUtTrailerBuffersGuarded_RegionReservation");

	size_t outsideAccessCount = 0;
	size_t mismatchCount = 0;
	if (isReserved)
	{
		uint8_t* dataEnd = dataRegion.begin + dataRegion.size;
		uint8_t* outputEnd = outputRegion.begin + outputRegion.size;
		for (size_t n = sizeof(trailers) / sizeof(trailers[0]), i = 0; i < n; i++)
		{
			size_t trailerSize = strlen(trailers[i]);
			for (size_t prefixSize = 0; prefixSize <= trailerSize; ++prefixSize)
			{
				// The expected result is parsed into the beginning of the output pages, which are
				// accessible, and is kept as text before the guarded calls use the same pages.
				char expectedText[FL_HTTP_UT_FORMATTED_BODY_TEXT_SIZE];
				size_t expectedTextLength = 0;
				size_t expectedDataSize = 0;
				size_t expectedTrailerDataSize = 0;
				size_t expectedTrailerCount = 0;
				HRESULT expectedResult = FlHttpUtParseTrailerOnce(prefixSize, trailers[i], &expectedDataSize, outputRegion.size, (FlHttpParsedRequestHeader*)outputRegion.begin, &expectedTrailerDataSize, &expectedTrailerCount);
				if (expectedResult == FL_HTTP_UT_RESULT_SUCCESS && !FlHttpUtFormatParsedTrailer(expectedTrailerCount, (const FlHttpParsedRequestHeader*)outputRegion.begin, sizeof(expectedText), expectedText, &expectedTextLength))
				{
					++mismatchCount;
					continue;
				}

				size_t trailerBufferSize = (expectedResult == FL_HTTP_UT_RESULT_SUCCESS) ? expectedTrailerDataSize : 0;
				size_t alignedBufferSize = ((trailerBufferSize + (sizeof(size_t) - 1)) / sizeof(size_t)) * sizeof(size_t);
				uint8_t* trailerBuffer = outputEnd - alignedBufferSize;

				for (size_t placement = 0; placement != 2; ++placement)
				{
					uint8_t* guardedData = (placement == 0) ? (dataEnd - prefixSize) : dataRegion.begin;
					memcpy(guardedData, trailers[i], prefixSize);
					memset(trailerBuffer, FL_HTTP_UT_POISON_BYTE, alignedBufferSize);

					HRESULT result = FL_HTTP_UT_RESULT_INVALID_DATA;
					size_t parsedDataSize = 0;
					size_t parsedTrailerDataSize = 0;
					size_t parsedTrailerCount = 0;
					if (!FlHttpUtParseTrailerGuarded(prefixSize, guardedData, trailerBufferSize, (trailerBufferSize != 0) ? (FlHttpParsedRequestHeader*)trailerBuffer : NULL, &result, &parsedDataSize, &parsedTrailerDataSize, &parsedTrailerCount))
					{
						++outsideAccessCount;
					}
					else if (result != expectedResult || parsedDataSize != expectedDataSize || parsedTrailerDataSize != expectedTrailerDataSize || parsedTrailerCount != expectedTrailerCount)
					{
						++mismatchCount;
					}
					else if (result == FL_HTTP_UT_RESULT_SUCCESS)
					{
						char guardedText[FL_HTTP_UT_FORMATTED_BODY_TEXT_SIZE];
						size_t guardedTextLength = 0;
						const FlHttpParsedRequestHeader* guardedTrailer = (const FlHttpParsedRequestHeader*)trailerBuffer;
						if (!FlHttpUtIsParsedTrailerWellFormed(parsedTrailerDataSize, parsedTrailerCount, guardedTrailer) ||
							!FlHttpUtFormatParsedTrailer(parsedTrailerCount, guardedTrailer, sizeof(guardedText), guardedText, &guardedTextLength) ||
							guardedTextLength != expectedTextLength ||
							memcmp(guardedText, expectedText, expectedTextLength) != 0 ||
							!FlHttpUtIsFilledWith(alignedBufferSize - trailerBufferSize, trailerBuffer + trailerBufferSize, FL_HTTP_UT_POISON_BYTE))
						{
							++mismatchCount;
						}
					}
				}
			}
		}
	}

	FL_UT_CHECK(outsideAccessCount == 0, "FlHttpUtTrailerBuffersGuarded_NoAccessOutsideBuffers");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtTrailerBuffersGuarded_SameResultAsUnguarded");
	FL_UT_CHECK(FlHttpUtReleaseGuardedRegion(&dataRegion), "FlHttpUtTrailerBuffersGuarded_DataRegionRelease");
	FL_UT_CHECK(FlHttpUtReleaseGuardedRegion(&outputRegion), "FlHttpUtTrailerBuffersGuarded_OutputRegionRelease");
}

#endif // _WIN32

// ---------------------------------------------------------------------------
// Test cases of the usage pattern of FlHttp.h
// ---------------------------------------------------------------------------

/*
	Every reference request is framed by the usage pattern of FlHttp.h exactly as FlHttpParseRequestLength
	frames it.

	The functions of the usage pattern apply the rules of FlHttpParseRequestLength, so reading a request
	with them must give the same result and end at the same byte. The requests are the reference requests
	of FlHttpUtReferenceData.h, with every prefix of the shorter ones, and a valid and complete reference
	request must be accepted with its reference size.
*/
static void FlHttpUtPipelineReferenceRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(parsedRequest != NULL && trailerBuffer != NULL, "FlHttpUtPipelineReferenceRequests_BufferAllocation");
	if (parsedRequest == NULL || trailerBuffer == NULL)
	{
		free(parsedRequest);
		free(trailerBuffer);
		return;
	}

	size_t mismatchCount = 0;
	size_t unacceptedCount = 0;
	size_t firstFailingEntry = FL_HTTP_UT_NO_FAILING_ITERATION;
	for (size_t n = FlHttpUtParsedRequestCount, i = 0; i < n; i++)
	{
		const FlHttpUtParsedRequest* reference = &FlHttpUtParsedRequests[i];
		size_t failureCountBefore = mismatchCount + unacceptedCount;
		size_t smallestPrefixSize = (reference->dataSize <= FL_HTTP_UT_GUARDED_PREFIX_DATA_SIZE) ? 0 : reference->dataSize;
		for (size_t prefixSize = smallestPrefixSize; prefixSize <= reference->dataSize; ++prefixSize)
		{
			size_t requestSize = 0;
			HRESULT lengthResult = FlHttpUtParseOnce(prefixSize, reference->data, &requestSize);
			size_t pipelineSize = 0;
			HRESULT pipelineResult = FlHttpUtFrameWithPipeline(prefixSize, reference->data, parsedRequest, trailerBuffer, &pipelineSize, NULL);
			if (pipelineResult != lengthResult || (pipelineResult == FL_HTTP_UT_RESULT_SUCCESS && pipelineSize != requestSize))
			{
				++mismatchCount;
			}
			if (prefixSize == reference->dataSize && reference->isValid && !reference->isIncomplete && (pipelineResult != FL_HTTP_UT_RESULT_SUCCESS || pipelineSize != reference->requestSize))
			{
				++unacceptedCount;
			}
		}

		if (firstFailingEntry == FL_HTTP_UT_NO_FAILING_ITERATION && mismatchCount + unacceptedCount != failureCountBefore)
		{
			firstFailingEntry = i;
			printf("FAIL [FlHttpUtPipelineReferenceRequests]: first failing reference entry %zu (isValid %d isIncomplete %d)\n", i, reference->isValid, reference->isIncomplete);
		}
	}

	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtPipelineReferenceRequests_SameAsLengthParser");
	FL_UT_CHECK(unacceptedCount == 0, "FlHttpUtPipelineReferenceRequests_ValidRequestsAccepted");

	free(parsedRequest);
	free(trailerBuffer);
}

/*
	The requests of the templated chunked request test are read with the usage pattern of FlHttp.h, in one
	call per step and one byte at a time.

	Every request must be accepted with its exact size both ways, and what the message body holds must be
	reported: five chunk size lines with the extensions of the template, their names and values without
	the whitespace around them, and the trailer section of the template, with obsolete line foldings
	replaced by single spaces. The whitespace that the template generates inside a quoted string and
	between the two words of the trailer note is part of the value, so only the parts around it are fixed.
*/
static void FlHttpUtPipelineTemplatedRequests(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const fixedExtensionTexts[FL_HTTP_UT_TEMPLATED_REQUEST_CHUNK_COUNT] =
	{
		NULL,
		"",
		"[ext-3a][ext-3b=token][ext-3c=\"a;b=c\"]",
		"[ext-4a=\"x\"][ext-4b=1][ext-4c]",
		"[ext-0a=token]"
	};

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FlHttpUtPipelineSummary* summary = (FlHttpUtPipelineSummary*)malloc(sizeof(FlHttpUtPipelineSummary));
	FL_UT_CHECK(parsedRequest != NULL && trailerBuffer != NULL && summary != NULL, "FlHttpUtPipelineTemplatedRequests_BufferAllocation");
	if (parsedRequest == NULL || trailerBuffer == NULL || summary == NULL)
	{
		free(parsedRequest);
		free(trailerBuffer);
		free(summary);
		return;
	}

	uint32_t randomState = FL_HTTP_UT_TEMPLATED_REQUEST_RANDOM_SEED;
	size_t overflowCount = 0;
	size_t mismatchCount = 0;
	size_t contentMismatchCount = 0;
	size_t byteByByteMismatchCount = 0;
	size_t incorrectStepCount = 0;
	size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;
	for (size_t iteration = 0; iteration != FL_HTTP_UT_TEMPLATED_REQUEST_COUNT; ++iteration)
	{
		size_t failureCountBefore = overflowCount + mismatchCount + contentMismatchCount + byteByByteMismatchCount + incorrectStepCount;

		uint8_t buffer[FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE];
		size_t requestSize = FlHttpUtBuildTemplatedRequest(buffer, &randomState);
		if (requestSize > FL_HTTP_UT_TEMPLATED_REQUEST_BUFFER_SIZE)
		{
			++overflowCount;
			continue;
		}

		size_t pipelineSize = 0;
		HRESULT result = FlHttpUtFrameWithPipeline(requestSize, buffer, parsedRequest, trailerBuffer, &pipelineSize, summary);
		if (result != FL_HTTP_UT_RESULT_SUCCESS || pipelineSize != requestSize)
		{
			++mismatchCount;
		}
		else
		{
			int isContentCorrect = summary->isTextComplete && summary->chunkCount == FL_HTTP_UT_TEMPLATED_REQUEST_CHUNK_COUNT;
			for (size_t chunkIndex = 0; isContentCorrect && chunkIndex != FL_HTTP_UT_TEMPLATED_REQUEST_CHUNK_COUNT; ++chunkIndex)
			{
				if (fixedExtensionTexts[chunkIndex] != NULL)
				{
					isContentCorrect = FlHttpUtIsTextEqual(summary->extensionTextLengths[chunkIndex], summary->extensionTexts[chunkIndex], fixedExtensionTexts[chunkIndex]);
				}
				else
				{
					isContentCorrect = FlHttpUtHasPrefixAndSuffix(summary->extensionTextLengths[chunkIndex], summary->extensionTexts[chunkIndex], "[ext-1a=token][ext-1b=\"quoted", "value\"]");
				}
			}
			if (!isContentCorrect || !FlHttpUtHasPrefixAndSuffix(summary->trailerTextLength, summary->trailerText, "X-Checksum[0123abcd]\nX-Chunk-Count[4]\nX-Trailer-Note[all", "done]\n"))
			{
				++contentMismatchCount;
			}
		}

		size_t byteByByteSize = 0;
		HRESULT byteByByteResult = FlHttpUtFrameWithPipelineByteByByte(requestSize, buffer, parsedRequest, trailerBuffer, &byteByByteSize, &incorrectStepCount);
		if (byteByByteResult != result || byteByByteSize != pipelineSize)
		{
			++byteByByteMismatchCount;
		}

		if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION && overflowCount + mismatchCount + contentMismatchCount + byteByByteMismatchCount + incorrectStepCount != failureCountBefore)
		{
			firstFailingIteration = iteration;
			printf("FAIL [FlHttpUtPipelineTemplatedRequests]: first failing iteration %zu result 0x%08lX size %zu, expected size %zu\n", iteration, (unsigned long)result, pipelineSize, requestSize);
		}
	}

	FL_UT_CHECK(overflowCount == 0, "FlHttpUtPipelineTemplatedRequests_RequestsFitInBuffer");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtPipelineTemplatedRequests_AllRequestsFramed");
	FL_UT_CHECK(contentMismatchCount == 0, "FlHttpUtPipelineTemplatedRequests_ExtensionsAndTrailerReported");
	FL_UT_CHECK(byteByByteMismatchCount == 0, "FlHttpUtPipelineTemplatedRequests_ByteByByteMatchesSingleCall");
	FL_UT_CHECK(incorrectStepCount == 0, "FlHttpUtPipelineTemplatedRequests_ContinuationSteps");

	free(parsedRequest);
	free(trailerBuffer);
	free(summary);
}

/*
	Thousands of randomly mutated requests are read with the usage pattern of FlHttp.h, in one call per
	step and one byte at a time, and framed by FlHttpParseRequestLength.

	All three must give the same result and, for an accepted request, the same size. The seed requests are
	far too short to reach the limits that only the functions of the usage pattern have.
*/
static void FlHttpUtPipelineMutationSweep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(parsedRequest != NULL && trailerBuffer != NULL, "FlHttpUtPipelineMutationSweep_BufferAllocation");
	if (parsedRequest == NULL || trailerBuffer == NULL)
	{
		free(parsedRequest);
		free(trailerBuffer);
		return;
	}

	uint32_t randomState = 0x9E3779B9U;
	size_t acceptedCount = 0;
	size_t mismatchCount = 0;
	size_t byteByByteMismatchCount = 0;
	size_t incorrectStepCount = 0;
	size_t firstFailingIteration = FL_HTTP_UT_NO_FAILING_ITERATION;
	for (size_t iteration = 0; iteration != FL_HTTP_UT_MUTATION_ITERATION_COUNT; ++iteration)
	{
		size_t failureCountBefore = mismatchCount + byteByByteMismatchCount + incorrectStepCount;

		uint8_t buffer[FL_HTTP_UT_MUTATION_BUFFER_SIZE];
		size_t bufferSize = FlHttpUtBuildMutatedBodyRequest(iteration, buffer, &randomState);

		size_t requestSize = 0;
		HRESULT lengthResult = FlHttpUtParseOnce(bufferSize, buffer, &requestSize);
		size_t pipelineSize = 0;
		HRESULT pipelineResult = FlHttpUtFrameWithPipeline(bufferSize, buffer, parsedRequest, trailerBuffer, &pipelineSize, NULL);
		if (pipelineResult != lengthResult || (pipelineResult == FL_HTTP_UT_RESULT_SUCCESS && pipelineSize != requestSize))
		{
			++mismatchCount;
		}
		if (pipelineResult == FL_HTTP_UT_RESULT_SUCCESS)
		{
			++acceptedCount;
		}

		size_t byteByByteSize = 0;
		HRESULT byteByByteResult = FlHttpUtFrameWithPipelineByteByByte(bufferSize, buffer, parsedRequest, trailerBuffer, &byteByByteSize, &incorrectStepCount);
		if (byteByByteResult != pipelineResult || byteByByteSize != pipelineSize)
		{
			++byteByByteMismatchCount;
		}

		if (firstFailingIteration == FL_HTTP_UT_NO_FAILING_ITERATION && mismatchCount + byteByByteMismatchCount + incorrectStepCount != failureCountBefore)
		{
			firstFailingIteration = iteration;
			printf("FAIL [FlHttpUtPipelineMutationSweep]: first failing iteration %zu, length parser 0x%08lX size %zu, usage pattern 0x%08lX size %zu, byte by byte 0x%08lX size %zu\n", iteration, (unsigned long)lengthResult, requestSize, (unsigned long)pipelineResult, pipelineSize, (unsigned long)byteByByteResult, byteByByteSize);
		}
	}

	FL_UT_CHECK(acceptedCount != 0, "FlHttpUtPipelineMutationSweep_SomeRequestsAccepted");
	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtPipelineMutationSweep_SameAsLengthParser");
	FL_UT_CHECK(byteByByteMismatchCount == 0, "FlHttpUtPipelineMutationSweep_ByteByByteMatchesSingleCall");
	FL_UT_CHECK(incorrectStepCount == 0, "FlHttpUtPipelineMutationSweep_ContinuationSteps");

	free(parsedRequest);
	free(trailerBuffer);
}

/*
	A pipelined connection is read request after request with the usage pattern of FlHttp.h.

	FlHttp.h states that every step begins at the first byte that the steps before it have not consumed,
	and that the next request begins right after the bytes that the last step of a request reported. The
	connection holds a request without a message body, one with a Content-Length field, one with a chunked
	message body and a trailer section, one preceded by an empty line, and one with an empty chunked
	message body, back to back. Every request must be read with the method and the request target it was
	sent with, end where FlHttpParseRequestLength ends it, and the last one must end with the connection
	data.
*/
static void FlHttpUtPipelinedConnection(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char connectionData[] =
		"GET /a HTTP/1.1\r\nHost: x\r\n\r\n"
		"POST /b HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO"
		"POST /c HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5;x=1\r\nHELLO\r\n3\r\nabc\r\n0\r\nX-Sum: 8\r\n\r\n"
		"\r\nGET /d HTTP/1.0\r\n\r\n"
		"PUT /e HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n";
	static const char* const expectedTargets[] = { "/a", "/b", "/c", "/d", "/e" };
	static const char* const expectedMethods[] = { "GET", "POST", "POST", "GET", "PUT" };
	size_t connectionDataSize = sizeof(connectionData) - 1;
	size_t expectedRequestCount = sizeof(expectedTargets) / sizeof(expectedTargets[0]);

	FlHttpParsedRequest* parsedRequest = (FlHttpParsedRequest*)malloc(FL_HTTP_MAX_PARSED_REQUEST_SIZE);
	FlHttpParsedRequestHeader* trailerBuffer = (FlHttpParsedRequestHeader*)malloc(FL_HTTP_MAX_PARSED_TRAILER_SIZE);
	FL_UT_CHECK(parsedRequest != NULL && trailerBuffer != NULL, "FlHttpUtPipelinedConnection_BufferAllocation");
	if (parsedRequest == NULL || trailerBuffer == NULL)
	{
		free(parsedRequest);
		free(trailerBuffer);
		return;
	}

	size_t offset = 0;
	size_t requestCount = 0;
	size_t mismatchCount = 0;
	size_t incorrectStepCount = 0;
	while (offset != connectionDataSize && requestCount != expectedRequestCount)
	{
		const char* requestData = connectionData + offset;
		size_t remainingSize = connectionDataSize - offset;

		size_t requestSize = 0;
		HRESULT lengthResult = FlHttpUtParseOnce(remainingSize, requestData, &requestSize);
		size_t byteByByteSize = 0;
		HRESULT byteByByteResult = FlHttpUtFrameWithPipelineByteByByte(remainingSize, requestData, parsedRequest, trailerBuffer, &byteByByteSize, &incorrectStepCount);
		size_t pipelineSize = 0;
		HRESULT pipelineResult = FlHttpUtFrameWithPipeline(remainingSize, requestData, parsedRequest, trailerBuffer, &pipelineSize, NULL);

		if (pipelineResult != FL_HTTP_UT_RESULT_SUCCESS || lengthResult != FL_HTTP_UT_RESULT_SUCCESS || byteByByteResult != FL_HTTP_UT_RESULT_SUCCESS || pipelineSize != requestSize || byteByByteSize != requestSize || pipelineSize == 0)
		{
			++mismatchCount;
			break;
		}
		if (!FlHttpUtIsTextEqual(parsedRequest->methodLength, parsedRequest->method, expectedMethods[requestCount]) ||
			!FlHttpUtIsTextEqual(parsedRequest->urlLength, parsedRequest->url, expectedTargets[requestCount]))
		{
			++mismatchCount;
		}

		offset += pipelineSize;
		++requestCount;
	}

	FL_UT_CHECK(mismatchCount == 0, "FlHttpUtPipelinedConnection_RequestsReadInOrder");
	FL_UT_CHECK(incorrectStepCount == 0, "FlHttpUtPipelinedConnection_ContinuationSteps");
	FL_UT_CHECK(requestCount == expectedRequestCount && offset == connectionDataSize, "FlHttpUtPipelinedConnection_EndsWithConnectionData");

	free(parsedRequest);
	free(trailerBuffer);
}

// ---------------------------------------------------------------------------
// Test suite entry point
// ---------------------------------------------------------------------------

void FlHttpUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	/*  These UT cases are for FlHttpParseRequestLength.
		Theses cases check that the function
		parses untrusted HTTP requests correctly locating
		the end of the request in robust manner while rejecting
		requests that have length that is impossible to determine or
		the data does not have the framing of an HTTP/1 request at all or
		the request length is ambiguous. */
	FL_UT_RUN_CASE(FlHttpUtMinimalRequest);
	FL_UT_RUN_CASE(FlHttpUtProtocolVersion);
	FL_UT_RUN_CASE(FlHttpUtRequestLineErrors);
	FL_UT_RUN_CASE(FlHttpUtFieldLines);
	FL_UT_RUN_CASE(FlHttpUtFieldLineErrors);
	FL_UT_RUN_CASE(FlHttpUtLineTerminators);
	FL_UT_RUN_CASE(FlHttpUtContentLength);
	FL_UT_RUN_CASE(FlHttpUtContentLengthErrors);
	FL_UT_RUN_CASE(FlHttpUtChunkedBody);
	FL_UT_RUN_CASE(FlHttpUtChunkedBodyErrors);
	FL_UT_RUN_CASE(FlHttpUtEveryPrefixIsIncomplete);
	FL_UT_RUN_CASE(FlHttpUtPipelinedRequests);
	FL_UT_RUN_CASE(FlHttpUtEmptyInput);
	FL_UT_RUN_CASE(FlHttpUtNonHttpData);
	FL_UT_RUN_CASE(FlHttpUtLimits);
	FL_UT_RUN_CASE(FlHttpUtLargeBody);
	FL_UT_RUN_CASE(FlHttpUtMutationSweep);
	FL_UT_RUN_CASE(FlHttpUtDeterminism);
	FL_UT_RUN_CASE(FlHttpUtContinuationMatchesSingleShot);
	FL_UT_RUN_CASE(FlHttpUtContinuationContextReuse);
	FL_UT_RUN_CASE(FlHttpUtContinuationContextRejected);
	FL_UT_RUN_CASE(FlHttpUtKnownSmugglingConstructs);
	FL_UT_RUN_CASE(FlHttpUtFormatEdgeCases);
	FL_UT_RUN_CASE(FlHttpUtObsoleteLineFolding);
	FL_UT_RUN_CASE(FlHttpUtFieldWhitespace);
	FL_UT_RUN_CASE(FlHttpUtChunkedBodyWhitespace);
	FL_UT_RUN_CASE(FlHttpUtChunkExtensions);
	FL_UT_RUN_CASE(FlHttpUtFramingIsFieldDriven);
	FL_UT_RUN_CASE(FlHttpUtTrailingDataStability);
	FL_UT_RUN_CASE(FlHttpUtIncompleteConsumedSize);
	FL_UT_RUN_CASE(FlHttpUtReferenceRequests);
	FL_UT_RUN_CASE(FlHttpUtHalvedReferenceRequests);
	FL_UT_RUN_CASE(FlHttpUtTemplatedChunkedRequests);
	FL_UT_RUN_CASE(FlHttpUtLeadingEmptyLineLimits);
	FL_UT_RUN_CASE(FlHttpUtTransferCodingCombinations);
	FL_UT_RUN_CASE(FlHttpUtTransferCodingListSyntax);
	FL_UT_RUN_CASE(FlHttpUtConnectRequests);
	FL_UT_RUN_CASE(FlHttpUtProtocolVersionFraming);
	FL_UT_RUN_CASE(FlHttpUtRequestLineRules);
	FL_UT_RUN_CASE(FlHttpUtDuplicateHostFields);
	FL_UT_RUN_CASE(FlHttpUtChunkExtensionGrammar);
	FL_UT_RUN_CASE(FlHttpUtChunkSizeHexadecimal);
	FL_UT_RUN_CASE(FlHttpUtMultipleHostFields);
	FL_UT_RUN_CASE(FlHttpUtFramingFieldsInTrailer);
	FL_UT_RUN_CASE(FlHttpUtByteByByteRequests);
	FL_UT_RUN_CASE(FlHttpUtNonFramingContent);
	FL_UT_RUN_CASE(FlHttpUtTrailerSectionSizeLimit);
	FL_UT_RUN_CASE(FlHttpUtContinuationLineCountLimit);
#ifdef _WIN32
	FL_UT_RUN_CASE(FlHttpUtReadsStayInsideBuffer);
#endif // _WIN32
#ifdef NDEBUG
	FL_UT_RUN_CASE(FlHttpUtNullParameters);
#endif // NDEBUG
	FL_UT_RUN_CASE(FlHttpUtConnectMethodNames);
	FL_UT_RUN_CASE(FlHttpUtContentLengthDigitCount);
	FL_UT_RUN_CASE(FlHttpUtFieldNameBytes);
	FL_UT_RUN_CASE(FlHttpUtEarlyBareCarriageReturn);
	FL_UT_RUN_CASE(FlHttpUtContinuationProperties);

	/*  These UT cases are for FlHttpParseRequestHeader.
		These cases check that the function rejects exactly
		what FlHttpParseRequestLength rejects up to the end of
		the header section, that the parsed request it writes
		has the form documented in FlHttp.h, and that it never
		reads or writes outside the buffers it is given. */
	FL_UT_RUN_CASE(FlHttpUtHeaderMinimalRequest);
	FL_UT_RUN_CASE(FlHttpUtHeaderEmptyInput);
	FL_UT_RUN_CASE(FlHttpUtHeaderStopsAtBody);
	FL_UT_RUN_CASE(FlHttpUtHeaderMerging);
	FL_UT_RUN_CASE(FlHttpUtHeaderValueNormalization);
	FL_UT_RUN_CASE(FlHttpUtHeaderCommaSeparatedLists);
	FL_UT_RUN_CASE(FlHttpUtHeaderOpaqueBytes);
	FL_UT_RUN_CASE(FlHttpUtHeaderSameValidity);
	FL_UT_RUN_CASE(FlHttpUtHeaderReferenceRequests);
	FL_UT_RUN_CASE(FlHttpUtHeaderMutationSweep);
	FL_UT_RUN_CASE(FlHttpUtHeaderIncremental);
	FL_UT_RUN_CASE(FlHttpUtHeaderOutputBuffer);
	FL_UT_RUN_CASE(FlHttpUtHeaderSelfContained);
	FL_UT_RUN_CASE(FlHttpUtHeaderCountLimit);
	FL_UT_RUN_CASE(FlHttpUtHeaderLimits);
	FL_UT_RUN_CASE(FlHttpUtHeaderMaximumSize);
	FL_UT_RUN_CASE(FlHttpUtHeaderContextRejected);
#ifdef _WIN32
	FL_UT_RUN_CASE(FlHttpUtHeaderBuffersGuarded);
#endif // _WIN32
#ifdef NDEBUG
	FL_UT_RUN_CASE(FlHttpUtHeaderNullParameters);
#endif // NDEBUG

	/*  These UT cases are for FlHttpSeekToNextRequestChunk.
		These cases check that the function accepts exactly the
		line terminator that must follow the data of a chunk. */
	FL_UT_RUN_CASE(FlHttpUtSeekChunkTerminator);
#ifdef NDEBUG
	FL_UT_RUN_CASE(FlHttpUtSeekNullParameters);
#endif // NDEBUG

	/*  These UT cases are for FlHttpGetRequestBodyType.
		These cases check that the body type agrees with how
		FlHttpParseRequestLength frames the request, and that
		a parsed request that FlHttpParseRequestHeader could not
		have written is examined instead of being trusted. */
	FL_UT_RUN_CASE(FlHttpUtBodyTypeFromParsedHeader);
	FL_UT_RUN_CASE(FlHttpUtBodyTypeUntrustedParsedRequest);
	FL_UT_RUN_CASE(FlHttpUtBodyTypeMatchesLengthParser);
#ifdef NDEBUG
	FL_UT_RUN_CASE(FlHttpUtBodyTypeNullParameters);
#endif // NDEBUG

	/*  These UT cases are for FlHttpParseRequestChunk.
		These cases check that the function rejects exactly
		the chunk size lines that FlHttpParseRequestLength
		rejects, apart from its own limit on chunk extensions,
		that it splits the chunk extensions as FlHttp.h
		documents, and that it never reads outside its buffer. */
	FL_UT_RUN_CASE(FlHttpUtChunkSizeLines);
	FL_UT_RUN_CASE(FlHttpUtChunkSizeLineErrors);
	FL_UT_RUN_CASE(FlHttpUtChunkExtensionSplitting);
	FL_UT_RUN_CASE(FlHttpUtChunkExtensionCountLimit);
	FL_UT_RUN_CASE(FlHttpUtChunkSizeLineLimit);
	FL_UT_RUN_CASE(FlHttpUtChunkMatchesLengthParser);
	FL_UT_RUN_CASE(FlHttpUtChunkIncremental);
	FL_UT_RUN_CASE(FlHttpUtChunkContextRejected);
#ifdef _WIN32
	FL_UT_RUN_CASE(FlHttpUtChunkBuffersGuarded);
#endif // _WIN32
#ifdef NDEBUG
	FL_UT_RUN_CASE(FlHttpUtChunkNullParameters);
#endif // NDEBUG

	/*  These UT cases are for FlHttpParseRequestTrailer.
		These cases check that the function rejects exactly
		the trailer sections that FlHttpParseRequestLength
		rejects, apart from its own limit on field names, that
		the parsed trailer section it writes has the form
		documented in FlHttp.h, and that it never reads or
		writes outside the buffers it is given. */
	FL_UT_RUN_CASE(FlHttpUtTrailerParsing);
	FL_UT_RUN_CASE(FlHttpUtTrailerErrors);
	FL_UT_RUN_CASE(FlHttpUtTrailerOutputBuffer);
	FL_UT_RUN_CASE(FlHttpUtTrailerLimits);
	FL_UT_RUN_CASE(FlHttpUtTrailerMatchesLengthParser);
	FL_UT_RUN_CASE(FlHttpUtTrailerSelfContained);
	FL_UT_RUN_CASE(FlHttpUtTrailerContextRejected);
#ifdef _WIN32
	FL_UT_RUN_CASE(FlHttpUtTrailerBuffersGuarded);
#endif // _WIN32
#ifdef NDEBUG
	FL_UT_RUN_CASE(FlHttpUtTrailerNullParameters);
#endif // NDEBUG

	/*  These UT cases are for the usage pattern of FlHttp.h.
		These cases check that reading requests with
		FlHttpParseRequestHeader, FlHttpGetRequestBodyType,
		FlHttpParseRequestChunk, FlHttpSeekToNextRequestChunk
		and FlHttpParseRequestTrailer frames every request
		exactly as FlHttpParseRequestLength frames it. */
	FL_UT_RUN_CASE(FlHttpUtPipelineReferenceRequests);
	FL_UT_RUN_CASE(FlHttpUtPipelineTemplatedRequests);
	FL_UT_RUN_CASE(FlHttpUtPipelineMutationSweep);
	FL_UT_RUN_CASE(FlHttpUtPipelinedConnection);
}
