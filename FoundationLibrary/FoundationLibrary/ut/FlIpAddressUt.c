/*
	Foundation Library FlIpAddress unit tests.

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

		Unit tests for FlStringToIpAddress and FlIpAddressToString.

		Known values: tables of strings with the type, address and port
		number they must give, and of addresses and port numbers with the
		string they must give. The expected values were computed by hand
		from the documented grammar and from RFC 5952.

		Every valid string is parsed from a buffer in which the string is
		followed by guard characters that would change the result if they
		were read, so a read beyond the given length is detected. Every
		output buffer is filled with guard bytes before a call, so a write
		beyond the documented size or a write on failure is detected.

		Invalid strings: tables of strings that must be rejected, each of
		which breaks one rule of the grammar, with checks that every output
		is reset and the address buffer is not written.

		Contracts: the size query, a buffer one byte or character too small,
		a buffer of the exact size, and every E_INVALIDARG case.

		Round trip: pseudo-random addresses, with many runs of zero groups
		and IPv4-mapped addresses, and port numbers are written to a string
		and parsed back to the same values.

		Robustness: pseudo-random strings, mutations of valid strings and
		every short string over an alphabet of the syntax characters are
		parsed, and the result must either be a valid address whose canonical
		string parses back to the same values or a clean rejection.
*/

#include "FlUt.h"
#include "FlIpAddress.h"
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Capacity of the buffers that hold a string under test, including the guard characters after it.
#define FL_IP_ADDRESS_UT_STRING_BUFFER_LENGTH 256

// Guard character written after a string under test. Reading it would change the result of
// every valid string in the tables: it extends the last number or the zone, or makes the string
// invalid.
#define FL_IP_ADDRESS_UT_STRING_GUARD_CHARACTER '1'

// Guard byte written to an address buffer before a call.
#define FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE 0xA5

// Guard character written to a string buffer before a call.
#define FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER '#'

// Number of guard bytes or characters after an output buffer.
#define FL_IP_ADDRESS_UT_GUARD_SIZE 16

// Values written to output variables before a call, so that the call must overwrite them.
#define FL_IP_ADDRESS_UT_SIZE_SENTINEL ((size_t)0x5A5A5A5A)
#define FL_IP_ADDRESS_UT_TYPE_SENTINEL ((FlAddressType)0x55)
#define FL_IP_ADDRESS_UT_PORT_SENTINEL ((uint16_t)0xBEEF)

// An address type value that is not a member of FlAddressType.
#define FL_IP_ADDRESS_UT_INVALID_TYPE ((FlAddressType)5)

// Iteration counts of the pseudo-random tests.
#define FL_IP_ADDRESS_UT_ROUND_TRIP_COUNT 200000
#define FL_IP_ADDRESS_UT_RANDOM_STRING_COUNT 200000
#define FL_IP_ADDRESS_UT_RANDOM_STRING_MAX_LENGTH 48
#define FL_IP_ADDRESS_UT_MUTATION_COUNT_PER_SEED 3000
#define FL_IP_ADDRESS_UT_MAX_MUTATIONS_PER_STRING 3
#define FL_IP_ADDRESS_UT_EXHAUSTIVE_MAX_LENGTH 4

// The seed of the pseudo-random number generator. Any value other than zero works.
#define FL_IP_ADDRESS_UT_RANDOM_SEED 0x2545F491u

#define FL_IP_ADDRESS_UT_IPV6_GROUP_COUNT 8
#define FL_IP_ADDRESS_UT_IPV6_GROUP_SIZE 2

#define FL_IP_ADDRESS_UT_ARRAY_LENGTH(array) (sizeof(array) / sizeof((array)[0]))

typedef struct FlIpAddressUtParseCase
{
	const char* string;
	FlAddressType addressType;
	uint8_t address[FL_IP_ADDRESS_MAX_SIZE];
	uint16_t port;
} FlIpAddressUtParseCase;

typedef struct FlIpAddressUtFormatCase
{
	FlAddressType addressType;
	uint8_t address[FL_IP_ADDRESS_MAX_SIZE];
	uint16_t port;
	const char* string;
} FlIpAddressUtFormatCase;

// Characters of the address syntax, used to build random and mutated strings.
static const char FlIpAddressUtSyntaxAlphabet[] = "0123456789abcdefABCDEFxXg.:[]%-_~ ";

// The guard characters after an output must be unchanged.
static int FlIpAddressUtIsFilledWith(_In_ size_t size, _In_reads_bytes_(size) const void* buffer, _In_ uint8_t value)
{
	const uint8_t* bytes = (const uint8_t*)buffer;
	for (size_t i = 0; i < size; i++)
	{
		if (bytes[i] != value)
		{
			return 0;
		}
	}
	return 1;
}

// xorshift32 pseudo-random number generator. The state must not be zero.
static uint32_t FlIpAddressUtNextRandom(_Inout_ uint32_t* state)
{
	uint32_t value = *state;
	value ^= value << 13;
	value ^= value >> 17;
	value ^= value << 5;
	*state = value;
	return value;
}

// Parses a string that must be valid and checks the result and every buffer contract with it.
static void FlIpAddressUtCheckValid(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ const FlIpAddressUtParseCase* parseCase)
{
	const char* testName = parseCase->string;
	size_t length = strlen(parseCase->string);
	size_t expectedSize = (size_t)parseCase->addressType;

	FL_UT_CHECK(length < FL_IP_ADDRESS_UT_STRING_BUFFER_LENGTH, testName);
	if (length >= FL_IP_ADDRESS_UT_STRING_BUFFER_LENGTH)
	{
		return;
	}

	// The string is followed by guard characters and is not null terminated.
	char string[FL_IP_ADDRESS_UT_STRING_BUFFER_LENGTH];
	memset(string, FL_IP_ADDRESS_UT_STRING_GUARD_CHARACTER, sizeof(string));
	memcpy(string, parseCase->string, length);

	uint8_t buffer[FL_IP_ADDRESS_MAX_SIZE + FL_IP_ADDRESS_UT_GUARD_SIZE];
	size_t addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	FlAddressType addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	uint16_t port = FL_IP_ADDRESS_UT_PORT_SENTINEL;

	// A buffer of the maximum size.
	memset(buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE, sizeof(buffer));
	HRESULT result = FlStringToIpAddress(length, string, FL_IP_ADDRESS_MAX_SIZE, buffer, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == S_OK, testName);
	FL_UT_CHECK(addressType == parseCase->addressType, testName);
	FL_UT_CHECK(addressSize == expectedSize, testName);
	FL_UT_CHECK(memcmp(buffer, parseCase->address, expectedSize) == 0, testName);
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer) - expectedSize, buffer + expectedSize, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), testName);
	FL_UT_CHECK(port == parseCase->port, testName);

	// Without the port output, a port number is accepted and ignored.
	memset(buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE, sizeof(buffer));
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	result = FlStringToIpAddress(length, string, FL_IP_ADDRESS_MAX_SIZE, buffer, &addressSize, &addressType, NULL);
	FL_UT_CHECK(result == S_OK, testName);
	FL_UT_CHECK(addressType == parseCase->addressType, testName);
	FL_UT_CHECK(addressSize == expectedSize, testName);
	FL_UT_CHECK(memcmp(buffer, parseCase->address, expectedSize) == 0, testName);

	// The size query.
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
	result = FlStringToIpAddress(length, string, 0, NULL, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), testName);
	FL_UT_CHECK(addressSize == expectedSize, testName);
	FL_UT_CHECK(addressType == parseCase->addressType, testName);
	FL_UT_CHECK(port == parseCase->port, testName);

	// A buffer one byte too small is not written.
	memset(buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE, sizeof(buffer));
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlStringToIpAddress(length, string, expectedSize - 1, buffer, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), testName);
	FL_UT_CHECK(addressSize == expectedSize, testName);
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer), buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), testName);

	// A buffer of the exact size.
	memset(buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE, sizeof(buffer));
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlStringToIpAddress(length, string, expectedSize, buffer, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == S_OK, testName);
	FL_UT_CHECK(addressSize == expectedSize, testName);
	FL_UT_CHECK(memcmp(buffer, parseCase->address, expectedSize) == 0, testName);
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer) - expectedSize, buffer + expectedSize, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), testName);
}

// Parses a string of the given length that must be rejected as invalid data.
static void FlIpAddressUtCheckInvalidWithLength(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t length, _In_reads_(length) const char* invalidString, _In_z_ const char* testName)
{
	FL_UT_CHECK(length < FL_IP_ADDRESS_UT_STRING_BUFFER_LENGTH, testName);
	if (length >= FL_IP_ADDRESS_UT_STRING_BUFFER_LENGTH)
	{
		return;
	}

	char string[FL_IP_ADDRESS_UT_STRING_BUFFER_LENGTH];
	memset(string, FL_IP_ADDRESS_UT_STRING_GUARD_CHARACTER, sizeof(string));
	memcpy(string, invalidString, length);

	uint8_t buffer[FL_IP_ADDRESS_MAX_SIZE + FL_IP_ADDRESS_UT_GUARD_SIZE];
	memset(buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE, sizeof(buffer));
	size_t addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	FlAddressType addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	uint16_t port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
	HRESULT result = FlStringToIpAddress(length, string, FL_IP_ADDRESS_MAX_SIZE, buffer, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INVALID_DATA), testName);
	FL_UT_CHECK(addressSize == 0, testName);
	FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_NONE, testName);
	FL_UT_CHECK(port == 0, testName);
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer), buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), testName);

	// An invalid string is reported as invalid also by the size query.
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	result = FlStringToIpAddress(length, string, 0, NULL, &addressSize, &addressType, NULL);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INVALID_DATA), testName);
	FL_UT_CHECK(addressSize == 0, testName);
	FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_NONE, testName);
}

static void FlIpAddressUtCheckInvalid(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_z_ const char* invalidString)
{
	FlIpAddressUtCheckInvalidWithLength(testCount, failCount, strlen(invalidString), invalidString, invalidString);
}

// Formats an address that must give the expected string and checks every buffer contract with it.
// The string must also parse back to the same address and port number.
static void FlIpAddressUtCheckFormat(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ const FlIpAddressUtFormatCase* formatCase)
{
	const char* testName = formatCase->string;
	size_t expectedLength = strlen(formatCase->string);
	FL_UT_CHECK(expectedLength != 0 && expectedLength <= FL_IP_ADDRESS_STRING_MAX_LENGTH, testName);
	if (expectedLength == 0 || expectedLength > FL_IP_ADDRESS_STRING_MAX_LENGTH)
	{
		return;
	}

	char buffer[FL_IP_ADDRESS_STRING_MAX_LENGTH + FL_IP_ADDRESS_UT_GUARD_SIZE];
	size_t stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;

	// A buffer of the maximum length.
	memset(buffer, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER, sizeof(buffer));
	HRESULT result = FlIpAddressToString(formatCase->addressType, formatCase->address, formatCase->port, FL_IP_ADDRESS_STRING_MAX_LENGTH, buffer, &stringLength);
	FL_UT_CHECK(result == S_OK, testName);
	FL_UT_CHECK(stringLength == expectedLength, testName);
	FL_UT_CHECK(memcmp(buffer, formatCase->string, expectedLength) == 0, testName);
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer) - expectedLength, buffer + expectedLength, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER), testName);
	if (result == S_OK && stringLength != expectedLength && stringLength <= FL_IP_ADDRESS_STRING_MAX_LENGTH)
	{
		printf("  expected \"%s\", got \"%.*s\"\n", formatCase->string, (int)stringLength, buffer);
	}

	// The length query.
	stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlIpAddressToString(formatCase->addressType, formatCase->address, formatCase->port, 0, NULL, &stringLength);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), testName);
	FL_UT_CHECK(stringLength == expectedLength, testName);

	// A buffer one character too small is not written.
	memset(buffer, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER, sizeof(buffer));
	stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlIpAddressToString(formatCase->addressType, formatCase->address, formatCase->port, expectedLength - 1, buffer, &stringLength);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), testName);
	FL_UT_CHECK(stringLength == expectedLength, testName);
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer), buffer, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER), testName);

	// A buffer of the exact length.
	memset(buffer, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER, sizeof(buffer));
	stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlIpAddressToString(formatCase->addressType, formatCase->address, formatCase->port, expectedLength, buffer, &stringLength);
	FL_UT_CHECK(result == S_OK, testName);
	FL_UT_CHECK(stringLength == expectedLength, testName);
	FL_UT_CHECK(memcmp(buffer, formatCase->string, expectedLength) == 0, testName);
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer) - expectedLength, buffer + expectedLength, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER), testName);

	// The string parses back to the same values.
	uint8_t address[FL_IP_ADDRESS_MAX_SIZE];
	size_t addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	FlAddressType addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	uint16_t port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
	result = FlStringToIpAddress(expectedLength, formatCase->string, sizeof(address), address, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == S_OK, testName);
	FL_UT_CHECK(addressType == formatCase->addressType, testName);
	FL_UT_CHECK(addressSize == (size_t)formatCase->addressType, testName);
	FL_UT_CHECK(memcmp(address, formatCase->address, (size_t)formatCase->addressType) == 0, testName);
	FL_UT_CHECK(port == formatCase->port, testName);
}

// Parses any string and checks that the result is consistent: either the string is accepted and
// its canonical string parses back to the same values, or it is cleanly rejected.
static void FlIpAddressUtCheckParseInvariants(_Inout_ size_t* testCount, _Inout_ size_t* failCount, _In_ size_t length, _In_reads_(length) const char* string)
{
	static const char testName[] = "parse invariants";
	size_t failCountBefore = *failCount;

	uint8_t buffer[FL_IP_ADDRESS_MAX_SIZE + FL_IP_ADDRESS_UT_GUARD_SIZE];
	memset(buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE, sizeof(buffer));
	size_t addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	FlAddressType addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	uint16_t port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
	HRESULT result = FlStringToIpAddress(length, string, FL_IP_ADDRESS_MAX_SIZE, buffer, &addressSize, &addressType, &port);
	if (result == S_OK)
	{
		FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_IPV4 || addressType == FL_ADDRESS_TYPE_IPV6, testName);
		FL_UT_CHECK(addressSize == (size_t)addressType, testName);
		if (addressSize <= FL_IP_ADDRESS_MAX_SIZE)
		{
			FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer) - addressSize, buffer + addressSize, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), testName);

			char text[FL_IP_ADDRESS_STRING_MAX_LENGTH];
			size_t textLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
			result = FlIpAddressToString(addressType, buffer, port, sizeof(text), text, &textLength);
			FL_UT_CHECK(result == S_OK, testName);
			if (result == S_OK)
			{
				uint8_t reparsedAddress[FL_IP_ADDRESS_MAX_SIZE];
				size_t reparsedSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
				FlAddressType reparsedType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
				uint16_t reparsedPort = FL_IP_ADDRESS_UT_PORT_SENTINEL;
				result = FlStringToIpAddress(textLength, text, sizeof(reparsedAddress), reparsedAddress, &reparsedSize, &reparsedType, &reparsedPort);
				FL_UT_CHECK(result == S_OK, testName);
				FL_UT_CHECK(reparsedType == addressType, testName);
				FL_UT_CHECK(reparsedSize == addressSize, testName);
				FL_UT_CHECK(memcmp(reparsedAddress, buffer, addressSize) == 0, testName);
				FL_UT_CHECK(reparsedPort == port, testName);
			}
		}
	}
	else
	{
		FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INVALID_DATA), testName);
		FL_UT_CHECK(addressSize == 0, testName);
		FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_NONE, testName);
		FL_UT_CHECK(port == 0, testName);
		FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer), buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), testName);
	}

	if (*failCount != failCountBefore)
	{
		printf("  input: \"%.*s\"\n", (int)length, string);
	}
}

static const FlIpAddressUtParseCase FlIpAddressUtIpv4Cases[] =
{
	// Dotted decimal.
	{ "192.168.1.1", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "0.0.0.0", FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "255.255.255.255", FL_ADDRESS_TYPE_IPV4, { 0xFF, 0xFF, 0xFF, 0xFF }, 0 },
	{ "10.20.30.40", FL_ADDRESS_TYPE_IPV4, { 0x0A, 0x14, 0x1E, 0x28 }, 0 },
	// Octal.
	{ "0300.0250.01.01", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "0377.0377.0377.0377", FL_ADDRESS_TYPE_IPV4, { 0xFF, 0xFF, 0xFF, 0xFF }, 0 },
	{ "00.000.0000.00000", FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0x00 }, 0 },
	// Hexadecimal in both letter cases.
	{ "0xC0.0Xa8.0x1.0x1", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "0xff.0XFF.0xFf.0XfF", FL_ADDRESS_TYPE_IPV4, { 0xFF, 0xFF, 0xFF, 0xFF }, 0 },
	{ "0x0.0x00.0x000.0x0000", FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0x00 }, 0 },
	// Mixed notations.
	{ "0xC0.0250.1.1", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "0377.0xff.255.0", FL_ADDRESS_TYPE_IPV4, { 0xFF, 0xFF, 0xFF, 0x00 }, 0 },
	// One part.
	{ "3232235777", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "0xC0A80101", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "0xc0a80101", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "030052000401", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "0", FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "00", FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "1", FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "4294967295", FL_ADDRESS_TYPE_IPV4, { 0xFF, 0xFF, 0xFF, 0xFF }, 0 },
	{ "0xFFFFFFFF", FL_ADDRESS_TYPE_IPV4, { 0xFF, 0xFF, 0xFF, 0xFF }, 0 },
	{ "037777777777", FL_ADDRESS_TYPE_IPV4, { 0xFF, 0xFF, 0xFF, 0xFF }, 0 },
	{ "0x00000000FF", FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0xFF }, 0 },
	// Two parts.
	{ "192.11010305", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "127.1", FL_ADDRESS_TYPE_IPV4, { 0x7F, 0x00, 0x00, 0x01 }, 0 },
	{ "1.16777215", FL_ADDRESS_TYPE_IPV4, { 0x01, 0xFF, 0xFF, 0xFF }, 0 },
	{ "0x1.0xFFFFFF", FL_ADDRESS_TYPE_IPV4, { 0x01, 0xFF, 0xFF, 0xFF }, 0 },
	// Three parts.
	{ "192.168.257", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "1.2.65535", FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0xFF, 0xFF }, 0 },
	{ "1.2.0177777", FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0xFF, 0xFF }, 0 },
	// Many leading zeros can not overflow.
	{ "000000000000000000000001.2.3.4", FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0x03, 0x04 }, 0 },
	{ "0x0000000000000000000000FF.2.3.4", FL_ADDRESS_TYPE_IPV4, { 0xFF, 0x02, 0x03, 0x04 }, 0 },
	{ "0x00000000000000000000000000000001", FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0x01 }, 0 },
};

static void FlIpAddressUtIpv4Forms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(FlIpAddressUtIpv4Cases), i = 0; i < n; i++)
	{
		FlIpAddressUtCheckValid(testCount, failCount, &FlIpAddressUtIpv4Cases[i]);
	}
}

static void FlIpAddressUtIpv4Invalid(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const invalidStrings[] =
	{
		// Empty parts and separators.
		"", ".", "..", "...", "....", "1.", ".1", "1..2", "1.2.3.", "1.2.3.4.", ".1.2.3.4", "1.2..4",
		// Too many parts.
		"1.2.3.4.5", "0.0.0.0.0",
		// Values above the limit of the part.
		"256.0.0.0", "1.256.0.0", "1.2.256.0", "1.2.3.256", "0400.0.0.0", "0x100.0.0.0",
		"4294967296", "0x100000000", "040000000000", "1.16777216", "1.0x1000000", "1.2.65536", "1.2.0200000",
		"99999999999999999999", "0x1FFFFFFFFFFFFFFFF", "18446744073709551616", "1.2.3.99999999999999999999",
		// Bad digits and prefixes.
		"0x", "0X", "0x.1.2.3", "1.0x.3.4", "08", "09", "0.08", "019", "0xG", "0x1G", "1a", "a", "0b1", "0o7", "x1", "0xx1",
		// Signs, white space and other characters.
		" 1.2.3.4", "1.2.3.4 ", "1 .2.3.4", "1. 2.3.4", "+1.2.3.4", "-1", "1.-2.3.4", "1.2.3.4\t", "\n1.2.3.4",
		"1,2,3,4", "1.2.3.4/24", "1.2.3.4%1", "1.2.3.4]", "[1.2.3.4", "1.2.3.4#",
		// A character that is not ASCII: the fullwidth digit one.
		"\xEF\xBC\x91.2.3.4",
	};

	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(invalidStrings), i = 0; i < n; i++)
	{
		FlIpAddressUtCheckInvalid(testCount, failCount, invalidStrings[i]);
	}
}

static const FlIpAddressUtParseCase FlIpAddressUtPortCases[] =
{
	{ "1.2.3.4:80", FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0x03, 0x04 }, 80 },
	{ "1.2.3.4:0", FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0x03, 0x04 }, 0 },
	{ "1.2.3.4:1", FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0x03, 0x04 }, 1 },
	{ "1.2.3.4:65535", FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0x03, 0x04 }, 65535 },
	{ "1.2.3.4:00080", FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0x03, 0x04 }, 80 },
	{ "1.2.3.4:0000000000000000000065535", FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0x03, 0x04 }, 65535 },
	{ "10.0.0.1:443", FL_ADDRESS_TYPE_IPV4, { 0x0A, 0x00, 0x00, 0x01 }, 443 },
	{ "0xC0A80101:8080", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 8080 },
	{ "1:80", FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0x01 }, 80 },
	{ "0300.0250.1.1:010", FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 10 },
	{ "[::1]:443", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 443 },
	{ "[::1]:0", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "[::1]:65535", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 65535 },
	{ "[::1]:000000000000000000443", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 443 },
	{ "[::ffff:1.2.3.4]:80", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x01, 0x02, 0x03, 0x04 }, 80 },
};

static void FlIpAddressUtPorts(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(FlIpAddressUtPortCases), i = 0; i < n; i++)
	{
		FlIpAddressUtCheckValid(testCount, failCount, &FlIpAddressUtPortCases[i]);
	}

	static const char* const invalidStrings[] =
	{
		"1.2.3.4:", "1.2.3.4:65536", "1.2.3.4:99999", "1.2.3.4:4294967296", "1.2.3.4:99999999999999999999",
		"1.2.3.4:0x50", "1.2.3.4:-1", "1.2.3.4:+1", "1.2.3.4: 80", "1.2.3.4:80 ", "1.2.3.4:8a", "1.2.3.4:80:80",
		":80", ":", "1.2.3.4:.", "1.2.3.4:80.0",
		"[::1]:", "[::1]:65536", "[::1]:-1", "[::1]::80", "[::1]:80:80", "[::1]80", "[::1]:[80]", "[::1]:80]",
	};

	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(invalidStrings), i = 0; i < n; i++)
	{
		FlIpAddressUtCheckInvalid(testCount, failCount, invalidStrings[i]);
	}
}

static const FlIpAddressUtParseCase FlIpAddressUtIpv6Cases[] =
{
	{ "::", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "::1", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "1::", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "1::8", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08 }, 0 },
	{ "1:2:3:4:5:6:7:8", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x00, 0x07, 0x00, 0x08 }, 0 },
	{ "1:2:3:4:5:6:7::", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x00, 0x07, 0x00, 0x00 }, 0 },
	{ "::2:3:4:5:6:7:8", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x00, 0x07, 0x00, 0x08 }, 0 },
	{ "1:2:3:4:5:6::8", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x00, 0x00, 0x00, 0x08 }, 0 },
	{ "1:2:3::6:7:8", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x00, 0x07, 0x00, 0x08 }, 0 },
	{ "2001:DB8::AbCd", FL_ADDRESS_TYPE_IPV6, { 0x20, 0x01, 0x0D, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xAB, 0xCD }, 0 },
	{ "2001:db8:85a3:0:0:8a2e:370:7334", FL_ADDRESS_TYPE_IPV6, { 0x20, 0x01, 0x0D, 0xB8, 0x85, 0xA3, 0x00, 0x00, 0x00, 0x00, 0x8A, 0x2E, 0x03, 0x70, 0x73, 0x34 }, 0 },
	{ "2001:0db8:85a3:0000:0000:8a2e:0370:7334", FL_ADDRESS_TYPE_IPV6, { 0x20, 0x01, 0x0D, 0xB8, 0x85, 0xA3, 0x00, 0x00, 0x00, 0x00, 0x8A, 0x2E, 0x03, 0x70, 0x73, 0x34 }, 0 },
	{ "FFFF:FFFF:FFFF:FFFF:FFFF:FFFF:FFFF:FFFF", FL_ADDRESS_TYPE_IPV6, { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }, 0 },
	{ "abcd:EF01:2345:6789:aBcD:eF01:2345:6789", FL_ADDRESS_TYPE_IPV6, { 0xAB, 0xCD, 0xEF, 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF, 0x01, 0x23, 0x45, 0x67, 0x89 }, 0 },
	{ "0000:0000::0001", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "0:0:0:0:0:0:0:0", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "fe80::", FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "f:f0:f00:f000::", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x0F, 0x00, 0xF0, 0x0F, 0x00, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0 },
	// A dotted decimal IPv4 address in the last 32 bits.
	{ "::ffff:192.168.1.1", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "::FFFF:192.168.1.1", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "::192.168.1.1", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC0, 0xA8, 0x01, 0x01 }, 0 },
	{ "1:2:3:4:5:6:1.2.3.4", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x01, 0x02, 0x03, 0x04 }, 0 },
	{ "1:2:3:4:5::1.2.3.4", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04 }, 0 },
	{ "1::1.2.3.4", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04 }, 0 },
	{ "64:ff9b::1.2.3.4", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x64, 0xFF, 0x9B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04 }, 0 },
	{ "::ffff:0.0.0.0", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "::255.255.255.255", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF }, 0 },
	{ "::10.0.100.200", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0A, 0x00, 0x64, 0xC8 }, 0 },
	// An IPv6 address without brackets never has a port number.
	{ "::1:80", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x80 }, 0 },
	// Brackets without a port number.
	{ "[::1]", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "[::]", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "[1:2:3:4:5:6:7:8]", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x00, 0x07, 0x00, 0x08 }, 0 },
	{ "[FE80::1]", FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "[::ffff:1.2.3.4]", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x01, 0x02, 0x03, 0x04 }, 0 },
};

static void FlIpAddressUtIpv6Forms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(FlIpAddressUtIpv6Cases), i = 0; i < n; i++)
	{
		FlIpAddressUtCheckValid(testCount, failCount, &FlIpAddressUtIpv6Cases[i]);
	}
}

static void FlIpAddressUtIpv6Invalid(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const invalidStrings[] =
	{
		// Bad use of ':'.
		":::", "1:::2", "1::2::3", "::1::", "::1::2", ":1::", ":1:2:3:4:5:6:7:8", "1::2:", "1:2:3:4:5:6:7:8:", "::1:",
		"1:2:", ":1:2",
		// Wrong number of groups.
		"1:2:3:4:5:6:7", "1:2:3:4:5:6:7:8:9", "1:2:3:4:5:6:7::8", "::1:2:3:4:5:6:7:8", "1::2:3:4:5:6:7:8",
		"1:2:3:4::5:6:7:8", "::0:0:0:0:0:0:0:0", "0:0:0:0:0:0:0:0::",
		// Bad groups.
		"12345::", "00000::", "::12345", "g::", "::g", "1:2:3:4:5:6:7:8g", "::-1", "::+1", "::0x1", "::1 ", " ::1", ":: 1",
		"1:2:3:4:5:6:7:\xC3\xA4",
		// Bad dotted decimal IPv4 addresses.
		"::1.2.3", "::1.2.3.4.5", "1.2.3.4::", "::1.2.3.4:5", "::1.2.3.4::", "1:2:3:4:5:6:7:1.2.3.4",
		"1:2:3:4:5:6:7:8:1.2.3.4", "::1.2.3.4:1:2", "::01.2.3.4", "::1.02.3.4", "::1.2.3.00", "::0x1.2.3.4", "::256.1.1.1",
		"::1.2.3.256", "::1.2.3.0377", "::1..3.4", "::1.2.3.4.", "::.1.2.3", "::1.2.3.4a", "::1000.2.3.4", "::ffff:1.2.3",
		"::ffff:3232235777", "1:2:3:4:5:6:1.2.3.4:", "::1.2:3.4",
		// Bad brackets.
		"[]", "[]:80", "[", "]", "[::1", "::1]", "[1.2.3.4]", "[1.2.3.4]:80", "[3232235777]", "[[::1]]", "[::1]]", "[::1]x",
		"[::1] :80", " [::1]", "[ ::1]", "[::1 ]", "[[::1]", "[::1][", "[]::1]",
	};

	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(invalidStrings), i = 0; i < n; i++)
	{
		FlIpAddressUtCheckInvalid(testCount, failCount, invalidStrings[i]);
	}
}

static const FlIpAddressUtParseCase FlIpAddressUtZoneCases[] =
{
	{ "fe80::1%eth0", FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "fe80::1%12", FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "fe80::1%a", FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "fe80::1%A-z.0_9~", FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "[fe80::1%25eth0]:80", FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 80 },
	{ "[fe80::1%en0]", FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	{ "::%1", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0 },
	{ "::ffff:1.2.3.4%1", FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x01, 0x02, 0x03, 0x04 }, 0 },
};

static void FlIpAddressUtZones(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(FlIpAddressUtZoneCases), i = 0; i < n; i++)
	{
		FlIpAddressUtCheckValid(testCount, failCount, &FlIpAddressUtZoneCases[i]);
	}

	static const char* const invalidStrings[] =
	{
		// Empty zones.
		"fe80::1%", "[fe80::1%]", "[fe80::1%]:80", "::%",
		// Characters outside the unreserved set.
		"fe80::1%eth 0", "fe80::1%eth0%1", "fe80::1%%", "fe80::1%%41", "fe80::1%eth0]", "fe80::1%eth:0", "fe80::1%eth/0",
		"fe80::1%eth0 ", "fe80::1%\xC3\xA4", "fe80::1%[0]", "[fe80::1%eth0:80]",
		// Zones in the wrong place or on an IPv4 address.
		"1.2.3.4%1", "1.2.3.4%1:80", "[fe80::1]%1", "[fe80::1]:80%1", "%eth0", "%", "fe80%1::1", "fe80::%1:1",
	};

	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(invalidStrings), i = 0; i < n; i++)
	{
		FlIpAddressUtCheckInvalid(testCount, failCount, invalidStrings[i]);
	}
}

static void FlIpAddressUtStringLength(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Only the first length characters are parsed.
	static const struct
	{
		const char* string;
		size_t length;
		FlAddressType addressType;
		uint8_t address[FL_IP_ADDRESS_MAX_SIZE];
		uint16_t port;
	} prefixCases[] =
	{
		{ "1.2.3.45", 7, FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0x03, 0x04 }, 0 },
		{ "1.2.3.4:8080", 9, FL_ADDRESS_TYPE_IPV4, { 0x01, 0x02, 0x03, 0x04 }, 8 },
		{ "::12", 3, FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
		{ "::1", 2, FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0 },
		{ "[::1]:80", 5, FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
		{ "fe80::1%eth0", 7, FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0 },
	};

	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(prefixCases), i = 0; i < n; i++)
	{
		const char* testName = prefixCases[i].string;
		uint8_t buffer[FL_IP_ADDRESS_MAX_SIZE];
		size_t addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
		FlAddressType addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
		uint16_t port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
		HRESULT result = FlStringToIpAddress(prefixCases[i].length, prefixCases[i].string, sizeof(buffer), buffer, &addressSize, &addressType, &port);
		FL_UT_CHECK(result == S_OK, testName);
		FL_UT_CHECK(addressType == prefixCases[i].addressType, testName);
		FL_UT_CHECK(addressSize == (size_t)prefixCases[i].addressType, testName);
		FL_UT_CHECK(memcmp(buffer, prefixCases[i].address, (size_t)prefixCases[i].addressType) == 0, testName);
		FL_UT_CHECK(port == prefixCases[i].port, testName);
	}

	// A null character inside the length is not a terminator.
	FlIpAddressUtCheckInvalidWithLength(testCount, failCount, 8, "1.2.3.4\0", "\"1.2.3.4\\0\"");
	FlIpAddressUtCheckInvalidWithLength(testCount, failCount, 8, "1.2\0.3.4", "\"1.2\\0.3.4\"");
	FlIpAddressUtCheckInvalidWithLength(testCount, failCount, 1, "\0", "\"\\0\"");
	FlIpAddressUtCheckInvalidWithLength(testCount, failCount, 4, "::1\0", "\"::1\\0\"");
	FlIpAddressUtCheckInvalidWithLength(testCount, failCount, 6, "[::1]\0", "\"[::1]\\0\"");
	FlIpAddressUtCheckInvalidWithLength(testCount, failCount, 9, "fe80::1%\0", "\"fe80::1%\\0\"");
	FlIpAddressUtCheckInvalidWithLength(testCount, failCount, 11, "1.2.3.4:80\0", "\"1.2.3.4:80\\0\"");

	// An empty string, with and without a string pointer.
	uint8_t buffer[FL_IP_ADDRESS_MAX_SIZE];
	memset(buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE, sizeof(buffer));
	size_t addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	FlAddressType addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	uint16_t port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
	HRESULT result = FlStringToIpAddress(0, NULL, sizeof(buffer), buffer, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INVALID_DATA), "empty NULL string");
	FL_UT_CHECK(addressSize == 0, "empty NULL string");
	FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_NONE, "empty NULL string");
	FL_UT_CHECK(port == 0, "empty NULL string");
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer), buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), "empty NULL string");
	FlIpAddressUtCheckInvalidWithLength(testCount, failCount, 0, "1.2.3.4", "empty string");
}

static void FlIpAddressUtParseArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char validString[] = "1.2.3.4:80";
	static const char invalidString[] = "1.2.3.4.5";
	size_t validLength = sizeof(validString) - 1;
	size_t invalidLength = sizeof(invalidString) - 1;
	uint8_t buffer[FL_IP_ADDRESS_MAX_SIZE];
	size_t addressSize;
	FlAddressType addressType;
	uint16_t port;
	HRESULT result;

	// addressSize is NULL.
	memset(buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE, sizeof(buffer));
	addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
	result = FlStringToIpAddress(validLength, validString, sizeof(buffer), buffer, NULL, &addressType, &port);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL addressSize");
	FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_NONE, "NULL addressSize");
	FL_UT_CHECK(port == 0, "NULL addressSize");
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer), buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), "NULL addressSize");

	// addressType is NULL.
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
	result = FlStringToIpAddress(validLength, validString, sizeof(buffer), buffer, &addressSize, NULL, &port);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL addressType");
	FL_UT_CHECK(addressSize == 0, "NULL addressType");
	FL_UT_CHECK(port == 0, "NULL addressType");
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer), buffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), "NULL addressType");

	// Both are NULL, and so is the port.
	result = FlStringToIpAddress(validLength, validString, sizeof(buffer), buffer, NULL, NULL, NULL);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL outputs");

	// string is NULL with a length that is not 0.
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
	result = FlStringToIpAddress(validLength, NULL, sizeof(buffer), buffer, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL string");
	FL_UT_CHECK(addressSize == 0, "NULL string");
	FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_NONE, "NULL string");
	FL_UT_CHECK(port == 0, "NULL string");

	// addressBuffer is NULL with a size that is not 0.
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	port = FL_IP_ADDRESS_UT_PORT_SENTINEL;
	result = FlStringToIpAddress(validLength, validString, FL_IP_ADDRESS_MAX_SIZE, NULL, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL addressBuffer");
	FL_UT_CHECK(addressSize == 0, "NULL addressBuffer");
	FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_NONE, "NULL addressBuffer");
	FL_UT_CHECK(port == 0, "NULL addressBuffer");

	// An invalid argument is reported before an invalid string.
	addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	result = FlStringToIpAddress(invalidLength, invalidString, sizeof(buffer), buffer, NULL, &addressType, NULL);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL addressSize with an invalid string");
	FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_NONE, "NULL addressSize with an invalid string");

	// The size query with a NULL port output.
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	addressType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
	result = FlStringToIpAddress(validLength, validString, 0, NULL, &addressSize, &addressType, NULL);
	FL_UT_CHECK(result == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "size query");
	FL_UT_CHECK(addressSize == FL_IPV4_ADDRESS_SIZE, "size query");
	FL_UT_CHECK(addressType == FL_ADDRESS_TYPE_IPV4, "size query");

	// A buffer larger than the address receives only the address.
	uint8_t largeBuffer[FL_IP_ADDRESS_MAX_SIZE * 4];
	memset(largeBuffer, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE, sizeof(largeBuffer));
	addressSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlStringToIpAddress(validLength, validString, sizeof(largeBuffer), largeBuffer, &addressSize, &addressType, &port);
	FL_UT_CHECK(result == S_OK, "large buffer");
	FL_UT_CHECK(addressSize == FL_IPV4_ADDRESS_SIZE, "large buffer");
	FL_UT_CHECK(port == 80, "large buffer");
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(largeBuffer) - FL_IPV4_ADDRESS_SIZE, largeBuffer + FL_IPV4_ADDRESS_SIZE, FL_IP_ADDRESS_UT_ADDRESS_GUARD_BYTE), "large buffer");
}

static const FlIpAddressUtFormatCase FlIpAddressUtFormatCases[] =
{
	// IPv4.
	{ FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 0, "192.168.1.1" },
	{ FL_ADDRESS_TYPE_IPV4, { 0xC0, 0xA8, 0x01, 0x01 }, 8080, "192.168.1.1:8080" },
	{ FL_ADDRESS_TYPE_IPV4, { 0x00, 0x00, 0x00, 0x00 }, 0, "0.0.0.0" },
	{ FL_ADDRESS_TYPE_IPV4, { 0xFF, 0xFF, 0xFF, 0xFF }, 65535, "255.255.255.255:65535" },
	{ FL_ADDRESS_TYPE_IPV4, { 0x0A, 0x00, 0x00, 0x01 }, 1, "10.0.0.1:1" },
	{ FL_ADDRESS_TYPE_IPV4, { 0x01, 0x14, 0x64, 0x00 }, 10, "1.20.100.0:10" },
	{ FL_ADDRESS_TYPE_IPV4, { 0x7F, 0x00, 0x00, 0x01 }, 100, "127.0.0.1:100" },
	{ FL_ADDRESS_TYPE_IPV4, { 0x09, 0x63, 0xC7, 0xFF }, 9999, "9.99.199.255:9999" },
	// IPv6 compression of the longest run of zero groups.
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0, "::" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0, "::1" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0, "1::" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x20, 0x01, 0x0D, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0, "2001:db8::1" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x20, 0x01, 0x0D, 0xB8, 0x85, 0xA3, 0x00, 0x00, 0x00, 0x00, 0x8A, 0x2E, 0x03, 0x70, 0x73, 0x34 }, 0, "2001:db8:85a3::8a2e:370:7334" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x20, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0, "2001:0:0:1::1" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x20, 0x01, 0x0D, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 0, "2001:db8::1:0:0:1" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00 }, 0, "0:0:1::1:0" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00 }, 0, "1::2:0:0:3:0" },
	{ FL_ADDRESS_TYPE_IPV6, { 0xFE, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 0, "fe80::" },
	// A single group of zeros is not compressed.
	{ FL_ADDRESS_TYPE_IPV6, { 0x20, 0x01, 0x0D, 0xB8, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01 }, 0, "2001:db8:0:1:1:1:1:1" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x00, 0x07, 0x00, 0x00 }, 0, "1:2:3:4:5:6:7:0" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x00, 0x07, 0x00, 0x08 }, 0, "0:2:3:4:5:6:7:8" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00 }, 0, "1:0:3:0:5:0:7:0" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x00, 0x07, 0x00, 0x08 }, 0, "1:2:3:4:5:6:7:8" },
	// Lower case hexadecimal without leading zeros.
	{ FL_ADDRESS_TYPE_IPV6, { 0xAB, 0xCD, 0xEF, 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF, 0x01, 0x23, 0x45, 0x67, 0x89 }, 0, "abcd:ef01:2345:6789:abcd:ef01:2345:6789" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x0F, 0x00, 0xF0, 0x0F, 0x00, 0xF0, 0x00, 0x00, 0x0A, 0x00, 0xA0, 0x0A, 0x00, 0xA0, 0x00 }, 0, "f:f0:f00:f000:a:a0:a00:a000" },
	// IPv4-mapped addresses are written with a dotted decimal IPv4 address.
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xC0, 0x00, 0x02, 0x01 }, 0, "::ffff:192.0.2.1" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00 }, 0, "::ffff:0.0.0.0" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }, 0, "::ffff:255.255.255.255" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xC0, 0x00, 0x02, 0x01 }, 80, "[::ffff:192.0.2.1]:80" },
	// Other addresses with IPv4 addresses in them are written in hexadecimal.
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04 }, 0, "::102:304" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00 }, 0, "1::ffff:0:0" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04 }, 0, "::ffff:0:102:304" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0x01, 0x02, 0x03, 0x04 }, 0, "::1:ffff:102:304" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x64, 0xFF, 0x9B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04 }, 0, "64:ff9b::102:304" },
	// Port numbers.
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 443, "[::1]:443" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, 1, "[::]:1" },
	{ FL_ADDRESS_TYPE_IPV6, { 0x20, 0x01, 0x0D, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }, 65535, "[2001:db8::1]:65535" },
	// The longest string.
	{ FL_ADDRESS_TYPE_IPV6, { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }, 65535, "[ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff]:65535" },
};

static void FlIpAddressUtToString(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(FlIpAddressUtFormatCases), i = 0; i < n; i++)
	{
		FlIpAddressUtCheckFormat(testCount, failCount, &FlIpAddressUtFormatCases[i]);
	}

	// The longest string has the documented maximum length.
	FL_UT_CHECK(strlen("[ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff]:65535") == FL_IP_ADDRESS_STRING_MAX_LENGTH, "maximum length");
}

static void FlIpAddressUtToStringArguments(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint8_t address[FL_IP_ADDRESS_MAX_SIZE] = { 0x01, 0x02, 0x03, 0x04 };
	char buffer[FL_IP_ADDRESS_STRING_MAX_LENGTH];
	size_t stringLength;
	HRESULT result;

	// stringLength is NULL.
	memset(buffer, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER, sizeof(buffer));
	result = FlIpAddressToString(FL_ADDRESS_TYPE_IPV4, address, 0, sizeof(buffer), buffer, NULL);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL stringLength");
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer), buffer, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER), "NULL stringLength");

	// Address types that are not valid, which must not read the address.
	static const FlAddressType invalidTypes[] = { FL_ADDRESS_TYPE_NONE, FL_IP_ADDRESS_UT_INVALID_TYPE, (FlAddressType)1, (FlAddressType)(FL_IPV6_ADDRESS_SIZE + 1), (FlAddressType)-1 };
	for (size_t n = FL_IP_ADDRESS_UT_ARRAY_LENGTH(invalidTypes), i = 0; i < n; i++)
	{
		memset(buffer, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER, sizeof(buffer));
		stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
		result = FlIpAddressToString(invalidTypes[i], NULL, 0, sizeof(buffer), buffer, &stringLength);
		FL_UT_CHECK(result == E_INVALIDARG, "invalid address type");
		FL_UT_CHECK(stringLength == 0, "invalid address type");
		FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(buffer), buffer, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER), "invalid address type");

		stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
		result = FlIpAddressToString(invalidTypes[i], address, 80, sizeof(buffer), buffer, &stringLength);
		FL_UT_CHECK(result == E_INVALIDARG, "invalid address type");
		FL_UT_CHECK(stringLength == 0, "invalid address type");
	}

	// address is NULL.
	stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlIpAddressToString(FL_ADDRESS_TYPE_IPV4, NULL, 0, sizeof(buffer), buffer, &stringLength);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL address");
	FL_UT_CHECK(stringLength == 0, "NULL address");
	stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlIpAddressToString(FL_ADDRESS_TYPE_IPV6, NULL, 0, 0, NULL, &stringLength);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL address");
	FL_UT_CHECK(stringLength == 0, "NULL address");

	// buffer is NULL with a length that is not 0.
	stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlIpAddressToString(FL_ADDRESS_TYPE_IPV4, address, 0, sizeof(buffer), NULL, &stringLength);
	FL_UT_CHECK(result == E_INVALIDARG, "NULL buffer");
	FL_UT_CHECK(stringLength == 0, "NULL buffer");

	// A buffer longer than the string receives only the string.
	char largeBuffer[FL_IP_ADDRESS_STRING_MAX_LENGTH * 4];
	memset(largeBuffer, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER, sizeof(largeBuffer));
	stringLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
	result = FlIpAddressToString(FL_ADDRESS_TYPE_IPV4, address, 0, sizeof(largeBuffer), largeBuffer, &stringLength);
	FL_UT_CHECK(result == S_OK, "large buffer");
	FL_UT_CHECK(stringLength == 7 && memcmp(largeBuffer, "1.2.3.4", 7) == 0, "large buffer");
	FL_UT_CHECK(FlIpAddressUtIsFilledWith(sizeof(largeBuffer) - 7, largeBuffer + 7, FL_IP_ADDRESS_UT_OUTPUT_GUARD_CHARACTER), "large buffer");
}

// Writes pseudo-random addresses and port numbers to strings and parses them back.
static void FlIpAddressUtRoundTrip(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	uint32_t randomState = FL_IP_ADDRESS_UT_RANDOM_SEED;
	for (size_t iteration = 0; iteration < FL_IP_ADDRESS_UT_ROUND_TRIP_COUNT; iteration++)
	{
		uint32_t choice = FlIpAddressUtNextRandom(&randomState);
		FlAddressType addressType = (choice & 1) ? FL_ADDRESS_TYPE_IPV6 : FL_ADDRESS_TYPE_IPV4;

		uint8_t address[FL_IP_ADDRESS_MAX_SIZE];
		for (size_t i = 0; i < FL_IP_ADDRESS_MAX_SIZE; i += sizeof(uint32_t))
		{
			uint32_t randomValue = FlIpAddressUtNextRandom(&randomState);
			memcpy(address + i, &randomValue, sizeof(randomValue));
		}

		if (addressType == FL_ADDRESS_TYPE_IPV6)
		{
			// Make groups zero with a high probability, so that runs of every length and position
			// are written.
			uint32_t zeroMask = FlIpAddressUtNextRandom(&randomState) & FlIpAddressUtNextRandom(&randomState);
			zeroMask |= FlIpAddressUtNextRandom(&randomState) & FlIpAddressUtNextRandom(&randomState);
			for (size_t i = 0; i < FL_IP_ADDRESS_UT_IPV6_GROUP_COUNT; i++)
			{
				if ((zeroMask >> i) & 1)
				{
					address[i * FL_IP_ADDRESS_UT_IPV6_GROUP_SIZE] = 0;
					address[(i * FL_IP_ADDRESS_UT_IPV6_GROUP_SIZE) + 1] = 0;
				}
			}
			// Make some of the addresses IPv4-mapped.
			if (((choice >> 1) & 7) == 0)
			{
				memset(address, 0, 10);
				address[10] = 0xFF;
				address[11] = 0xFF;
			}
		}

		uint16_t port = (uint16_t)(((choice >> 4) & 3) == 0 ? 0 : (choice >> 16));

		char text[FL_IP_ADDRESS_STRING_MAX_LENGTH];
		size_t textLength = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
		HRESULT result = FlIpAddressToString(addressType, address, port, sizeof(text), text, &textLength);
		FL_UT_CHECK(result == S_OK, "round trip format");
		if (result != S_OK || textLength > FL_IP_ADDRESS_STRING_MAX_LENGTH)
		{
			continue;
		}

		// The string has no upper case letters and uses brackets only with a port number.
		int hasUpperCase = 0;
		for (size_t i = 0; i < textLength; i++)
		{
			if (text[i] >= 'A' && text[i] <= 'Z')
			{
				hasUpperCase = 1;
			}
		}
		FL_UT_CHECK(!hasUpperCase, "round trip lower case");
		FL_UT_CHECK((text[0] == '[') == (addressType == FL_ADDRESS_TYPE_IPV6 && port != 0), "round trip brackets");

		uint8_t parsedAddress[FL_IP_ADDRESS_MAX_SIZE];
		size_t parsedSize = FL_IP_ADDRESS_UT_SIZE_SENTINEL;
		FlAddressType parsedType = FL_IP_ADDRESS_UT_TYPE_SENTINEL;
		uint16_t parsedPort = FL_IP_ADDRESS_UT_PORT_SENTINEL;
		result = FlStringToIpAddress(textLength, text, sizeof(parsedAddress), parsedAddress, &parsedSize, &parsedType, &parsedPort);
		size_t failCountBefore = *failCount;
		FL_UT_CHECK(result == S_OK, "round trip parse");
		FL_UT_CHECK(parsedType == addressType, "round trip type");
		FL_UT_CHECK(parsedSize == (size_t)addressType, "round trip size");
		FL_UT_CHECK(memcmp(parsedAddress, address, (size_t)addressType) == 0, "round trip address");
		FL_UT_CHECK(parsedPort == port, "round trip port");
		if (*failCount != failCountBefore)
		{
			printf("  string: \"%.*s\"\n", (int)textLength, text);
		}
	}
}

// Parses pseudo-random strings of syntax characters.
static void FlIpAddressUtRandomStrings(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t alphabetLength = sizeof(FlIpAddressUtSyntaxAlphabet) - 1;
	uint32_t randomState = FL_IP_ADDRESS_UT_RANDOM_SEED;
	char string[FL_IP_ADDRESS_UT_RANDOM_STRING_MAX_LENGTH];
	for (size_t iteration = 0; iteration < FL_IP_ADDRESS_UT_RANDOM_STRING_COUNT; iteration++)
	{
		size_t length = FlIpAddressUtNextRandom(&randomState) % (FL_IP_ADDRESS_UT_RANDOM_STRING_MAX_LENGTH + 1);
		for (size_t i = 0; i < length; i++)
		{
			string[i] = FlIpAddressUtSyntaxAlphabet[FlIpAddressUtNextRandom(&randomState) % alphabetLength];
		}
		FlIpAddressUtCheckParseInvariants(testCount, failCount, length, string);
	}
}

// Parses mutations of valid strings, which are near the boundary between valid and invalid strings.
static void FlIpAddressUtMutatedStrings(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	const FlIpAddressUtParseCase* const caseTables[] = { FlIpAddressUtIpv4Cases, FlIpAddressUtPortCases, FlIpAddressUtIpv6Cases, FlIpAddressUtZoneCases };
	const size_t caseTableLengths[] =
	{
		FL_IP_ADDRESS_UT_ARRAY_LENGTH(FlIpAddressUtIpv4Cases),
		FL_IP_ADDRESS_UT_ARRAY_LENGTH(FlIpAddressUtPortCases),
		FL_IP_ADDRESS_UT_ARRAY_LENGTH(FlIpAddressUtIpv6Cases),
		FL_IP_ADDRESS_UT_ARRAY_LENGTH(FlIpAddressUtZoneCases),
	};

	size_t alphabetLength = sizeof(FlIpAddressUtSyntaxAlphabet) - 1;
	uint32_t randomState = FL_IP_ADDRESS_UT_RANDOM_SEED;
	char string[FL_IP_ADDRESS_UT_STRING_BUFFER_LENGTH];
	for (size_t tableIndex = 0; tableIndex < FL_IP_ADDRESS_UT_ARRAY_LENGTH(caseTables); tableIndex++)
	{
		for (size_t caseIndex = 0; caseIndex < caseTableLengths[tableIndex]; caseIndex++)
		{
			const char* seed = caseTables[tableIndex][caseIndex].string;
			size_t seedLength = strlen(seed);
			for (size_t iteration = 0; iteration < FL_IP_ADDRESS_UT_MUTATION_COUNT_PER_SEED; iteration++)
			{
				memcpy(string, seed, seedLength);
				size_t length = seedLength;
				size_t mutationCount = 1 + (FlIpAddressUtNextRandom(&randomState) % FL_IP_ADDRESS_UT_MAX_MUTATIONS_PER_STRING);
				for (size_t mutation = 0; mutation < mutationCount; mutation++)
				{
					uint32_t randomValue = FlIpAddressUtNextRandom(&randomState);
					char character = FlIpAddressUtSyntaxAlphabet[(randomValue >> 8) % alphabetLength];
					size_t position = length != 0 ? (size_t)(randomValue >> 16) % length : 0;
					switch (randomValue % 3)
					{
						case 0:
							// Replace a character.
							if (length != 0)
							{
								string[position] = character;
							}
							break;
						case 1:
							// Insert a character.
							if (length < sizeof(string))
							{
								memmove(string + position + 1, string + position, length - position);
								string[position] = character;
								length++;
							}
							break;
						default:
							// Delete a character.
							if (length != 0)
							{
								memmove(string + position, string + position + 1, length - position - 1);
								length--;
							}
							break;
					}
				}
				FlIpAddressUtCheckParseInvariants(testCount, failCount, length, string);
			}
		}
	}
}

// Parses every string of up to FL_IP_ADDRESS_UT_EXHAUSTIVE_MAX_LENGTH characters of a small alphabet.
static void FlIpAddressUtExhaustiveShortStrings(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char alphabet[] = "0179afxX.:[]%";
	size_t alphabetLength = sizeof(alphabet) - 1;
	char string[FL_IP_ADDRESS_UT_EXHAUSTIVE_MAX_LENGTH];
	size_t digits[FL_IP_ADDRESS_UT_EXHAUSTIVE_MAX_LENGTH];
	size_t acceptedCount = 0;
	for (size_t length = 0; length <= FL_IP_ADDRESS_UT_EXHAUSTIVE_MAX_LENGTH; length++)
	{
		memset(digits, 0, sizeof(digits));
		for (;;)
		{
			for (size_t i = 0; i < length; i++)
			{
				string[i] = alphabet[digits[i]];
			}

			uint8_t address[FL_IP_ADDRESS_MAX_SIZE];
			size_t addressSize;
			FlAddressType addressType;
			if (FlStringToIpAddress(length, string, sizeof(address), address, &addressSize, &addressType, NULL) == S_OK)
			{
				acceptedCount++;
			}
			FlIpAddressUtCheckParseInvariants(testCount, failCount, length, string);

			// Advance to the next string of this length.
			size_t position = 0;
			while (position < length && ++digits[position] == alphabetLength)
			{
				digits[position] = 0;
				position++;
			}
			if (position == length)
			{
				break;
			}
		}
	}

	// Some of the strings must be accepted, or the test does not test anything. "::", "0", "1:7"
	// and "[::]" are among them.
	FL_UT_CHECK(acceptedCount != 0, "exhaustive short strings");
}

void FlIpAddressUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlIpAddressUtIpv4Forms);
	FL_UT_RUN_CASE(FlIpAddressUtIpv4Invalid);
	FL_UT_RUN_CASE(FlIpAddressUtPorts);
	FL_UT_RUN_CASE(FlIpAddressUtIpv6Forms);
	FL_UT_RUN_CASE(FlIpAddressUtIpv6Invalid);
	FL_UT_RUN_CASE(FlIpAddressUtZones);
	FL_UT_RUN_CASE(FlIpAddressUtStringLength);
	FL_UT_RUN_CASE(FlIpAddressUtParseArguments);
	FL_UT_RUN_CASE(FlIpAddressUtToString);
	FL_UT_RUN_CASE(FlIpAddressUtToStringArguments);
	FL_UT_RUN_CASE(FlIpAddressUtRoundTrip);
	FL_UT_RUN_CASE(FlIpAddressUtRandomStrings);
	FL_UT_RUN_CASE(FlIpAddressUtMutatedStrings);
	FL_UT_RUN_CASE(FlIpAddressUtExhaustiveShortStrings);
}
