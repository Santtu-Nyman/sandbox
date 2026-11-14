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

		Unit tests for FlHttpParseRequestLength.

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

// An empty buffer holds no request at all, so it is invalid, and it is never dereferenced. A buffer of
// nothing but empty lines may still be followed by a request, so it is incomplete.
static void FlHttpUtEmptyInput(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char anyData[1] = { 'G' };

	size_t parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	HRESULT result = FlHttpUtParseOnce(0, anyData, &parsedDataSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEmptyInput_ZeroSize");
	FL_UT_CHECK(parsedDataSize == 0, "FlHttpUtEmptyInput_ZeroSizeOffsetIsZero");

	parsedDataSize = FL_HTTP_UT_POISON_SIZE;
	result = FlHttpUtParseOnce(0, NULL, &parsedDataSize);
	FL_UT_CHECK(result == FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtEmptyInput_NullBuffer");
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

		// An empty buffer holds no request at all, so it is invalid rather than incomplete.
		FlHttpUtExpectResult(testCount, failCount, 0, message, FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtIncompleteConsumedSize_NothingReceived");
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

	RFC 9110 gives a CONNECT request no content, and whatever follows its header section belongs to
	the tunnel. A Content-Length or Transfer-Encoding field on it would let a proxy that refuses the
	tunnel read those bytes as a body while this parser hands them to the tunnel, so such a request is
	rejected. A Content-Length of zero states that there is no body and is accepted. The request target
	of a CONNECT request is the host and the port of the tunnel, but it is not examined, because the
	method alone decides that the request has no body.

	Edited 2026-11-13: the request target used to be required to be a host and a port. The target
	takes no part in framing, so the checks of it below expect the request to be accepted with no
	body.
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

	// Any other Content-Length is rejected, whether the bytes it announces have arrived or not.
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_ContentLength");
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 5\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_ContentLengthWithoutBody");

	// Every Transfer-Encoding field is rejected, even one that holds no coding at all.
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_Chunked");
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nTransfer-Encoding: gzip, chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_CodingList");
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nTransfer-Encoding: ,\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_EmptyTransferEncoding");
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT example.org:443 HTTP/1.1\r\nContent-Length: 0\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtConnectRequests_ContentLengthZeroAndTransferEncoding");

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

	// A CONNECT request has no body whatever its target is, so a Content-Length field on it is still
	// rejected, while connect in lower case is an ordinary method whose body Content-Length frames.
	FlHttpUtExpectTextResult(testCount, failCount, "CONNECT /path HTTP/1.1\r\nContent-Length: 5\r\n\r\nHELLO", FL_HTTP_UT_RESULT_INVALID_DATA, "FlHttpUtNonFramingContent_ConnectWithAnyTargetAndContentLength");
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

	FlHttp.h makes a request a CONNECT request, which carries no message body, only when its method
	is exactly "CONNECT", compared with regard to letter case. A method that begins with those
	letters, that is a beginning of them, or that differs from them in letter case is an ordinary
	method, so its framing fields frame a body. Every accepted message is checked for its full size,
	so a request that is cut off at its header section like a CONNECT request fails.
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

	// A chunked body is framed for them as well, where a CONNECT request is rejected for its
	// Transfer-Encoding field.
	FlHttpUtExpectCompleteText(testCount, failCount, "CONNECTX example.org:443 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtConnectMethodNames_LongerNameWithChunkedBody");
	FlHttpUtExpectCompleteText(testCount, failCount, "Connect example.org:443 HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHELLO\r\n0\r\n\r\n", "FlHttpUtConnectMethodNames_CapitalizedNameWithChunkedBody");

	// The body is waited for, where a CONNECT request with the same field is rejected.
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

	// Zero is zero with any number of digits, which is also what lets a CONNECT request carry the
	// field.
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
}
