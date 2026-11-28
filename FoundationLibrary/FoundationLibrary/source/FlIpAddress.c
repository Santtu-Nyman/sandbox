/*
	IP address string conversion.

	Description:

		A string is parsed in two steps. First the type of the address is
		detected from its first character and from the number of ':'
		characters in it, and the string is split at the brackets, the zone
		separator and the port separator into exact substrings
		(FlIpAddressParse). Then each substring is parsed as a whole by a
		function that knows nothing about the others. Every substring parser
		fails on any character it does not expect, so a character that ends
		up in the wrong substring makes the string invalid instead of being
		skipped.

		All numbers are parsed by FlIpAddressParseNumber, which checks the
		limit of the value before every digit is added, so no number of
		digits can overflow and leading zeros are harmless.

		An IPv6 address is parsed into its groups in the order they appear.
		When the address has "::", the groups after it are moved to the end of
		the address and the groups in between are zeros.

		The address and the port number are parsed into local variables and
		they are written to the caller only when the whole string is valid, so
		the caller's buffer is never partially written.

		A string is written into a local buffer of the maximum length first, so
		the length of the string is known before any character is written to
		the caller's buffer, and the caller's buffer is either written as a
		whole or not at all.

		The code does not use the C library character classification or
		number conversion functions, which depend on the locale. It assumes
		that the execution character set is ASCII.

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

#ifdef __cplusplus
extern "C" {
#endif

#include "FlIpAddress.h"
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Compile time assertion for C99. The name must be a unique PascalCase identifier.
#define FL_IP_ADDRESS_STATIC_ASSERT(condition, name) typedef char name[(condition) ? 1 : -1]

// Characters that structure an address string.
#define FL_IP_ADDRESS_OPENING_BRACKET '['
#define FL_IP_ADDRESS_CLOSING_BRACKET ']'
#define FL_IP_ADDRESS_PORT_SEPARATOR ':'
#define FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR ':'
#define FL_IP_ADDRESS_IPV4_PART_SEPARATOR '.'
#define FL_IP_ADDRESS_ZONE_SEPARATOR '%'

// A part of an IPv4 address that begins with this digit and has more characters is octal or,
// when the next character is one of the hexadecimal prefix letters, hexadecimal.
#define FL_IP_ADDRESS_RADIX_PREFIX_DIGIT '0'
#define FL_IP_ADDRESS_HEXADECIMAL_PREFIX_LOWER_CASE 'x'
#define FL_IP_ADDRESS_HEXADECIMAL_PREFIX_UPPER_CASE 'X'
#define FL_IP_ADDRESS_HEXADECIMAL_PREFIX_LENGTH 2
#define FL_IP_ADDRESS_OCTAL_PREFIX_LENGTH 1

// Bases of the numbers in an address string.
#define FL_IP_ADDRESS_OCTAL_BASE 8u
#define FL_IP_ADDRESS_DECIMAL_BASE 10u
#define FL_IP_ADDRESS_HEXADECIMAL_BASE 16u

// The value of the hexadecimal digits 'A' and 'a'.
#define FL_IP_ADDRESS_FIRST_LETTER_DIGIT_VALUE 10u

// The value FlIpAddressDigitValue returns for a character that is not a digit. It is not less
// than any base, so it is rejected as a digit of every base.
#define FL_IP_ADDRESS_NOT_A_DIGIT 0xFFFFFFFFu

#define FL_IP_ADDRESS_BITS_PER_BYTE 8u
#define FL_IP_ADDRESS_BYTE_MAX_VALUE 0xFFu

// IPv4 address string limits.
#define FL_IP_ADDRESS_IPV4_MAX_PART_COUNT 4
#define FL_IP_ADDRESS_IPV4_MAX_VALUE 0xFFFFFFFFu
#define FL_IP_ADDRESS_DOTTED_DECIMAL_MAX_DIGIT_COUNT 3

// IPv6 address layout and string limits.
#define FL_IP_ADDRESS_IPV6_GROUP_COUNT 8
#define FL_IP_ADDRESS_IPV6_GROUP_SIZE 2
#define FL_IP_ADDRESS_IPV6_GROUP_MAX_VALUE 0xFFFFu
#define FL_IP_ADDRESS_IPV6_GROUP_MAX_DIGIT_COUNT 4
// The number of groups that a dotted decimal IPv4 address at the end of an IPv6 address counts as.
#define FL_IP_ADDRESS_IPV6_EMBEDDED_IPV4_GROUP_COUNT (FL_IPV4_ADDRESS_SIZE / FL_IP_ADDRESS_IPV6_GROUP_SIZE)
// The shortest run of zero groups that is written as "::".
#define FL_IP_ADDRESS_IPV6_MIN_COMPRESSED_GROUP_COUNT 2
#define FL_IP_ADDRESS_HEXADECIMAL_DIGIT_BITS 4u
#define FL_IP_ADDRESS_HEXADECIMAL_DIGIT_MASK 0xFu

// An IPv4-mapped IPv6 address (::ffff:0:0/96) has zeros in its first groups, ones in the group
// after them and the IPv4 address in its last bytes.
#define FL_IP_ADDRESS_IPV4_MAPPED_ZERO_GROUP_COUNT 5
#define FL_IP_ADDRESS_IPV4_MAPPED_ONES_GROUP_INDEX 5
#define FL_IP_ADDRESS_IPV4_MAPPED_PREFIX "::ffff:"
#define FL_IP_ADDRESS_IPV4_MAPPED_PREFIX_LENGTH (sizeof(FL_IP_ADDRESS_IPV4_MAPPED_PREFIX) - 1)
#define FL_IP_ADDRESS_IPV4_MAPPED_IPV4_OFFSET (FL_IPV6_ADDRESS_SIZE - FL_IPV4_ADDRESS_SIZE)

// Port number limits.
#define FL_IP_ADDRESS_MAX_PORT 0xFFFFu
#define FL_IP_ADDRESS_PORT_MAX_DIGIT_COUNT 5

// The maximum lengths of the parts of a string written by FlIpAddressToString.
// "255.255.255.255"
#define FL_IP_ADDRESS_IPV4_STRING_MAX_LENGTH ((FL_IPV4_ADDRESS_SIZE * FL_IP_ADDRESS_DOTTED_DECIMAL_MAX_DIGIT_COUNT) + (FL_IPV4_ADDRESS_SIZE - 1))
// "ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff"
#define FL_IP_ADDRESS_IPV6_STRING_MAX_LENGTH ((FL_IP_ADDRESS_IPV6_GROUP_COUNT * FL_IP_ADDRESS_IPV6_GROUP_MAX_DIGIT_COUNT) + (FL_IP_ADDRESS_IPV6_GROUP_COUNT - 1))
// The brackets of an IPv6 address with a port number.
#define FL_IP_ADDRESS_BRACKET_COUNT 2
// ":65535"
#define FL_IP_ADDRESS_PORT_SUFFIX_MAX_LENGTH (1 + FL_IP_ADDRESS_PORT_MAX_DIGIT_COUNT)

FL_IP_ADDRESS_STATIC_ASSERT(FL_ADDRESS_TYPE_NONE == 0, FlIpAddressAssertNoneTypeHasNoBytes);
FL_IP_ADDRESS_STATIC_ASSERT(FL_ADDRESS_TYPE_IPV4 == FL_IPV4_ADDRESS_SIZE, FlIpAddressAssertIpv4TypeIsSize);
FL_IP_ADDRESS_STATIC_ASSERT(FL_ADDRESS_TYPE_IPV6 == FL_IPV6_ADDRESS_SIZE, FlIpAddressAssertIpv6TypeIsSize);
FL_IP_ADDRESS_STATIC_ASSERT(FL_IP_ADDRESS_MAX_SIZE >= FL_IPV4_ADDRESS_SIZE && FL_IP_ADDRESS_MAX_SIZE >= FL_IPV6_ADDRESS_SIZE, FlIpAddressAssertMaxSize);
FL_IP_ADDRESS_STATIC_ASSERT(FL_IP_ADDRESS_IPV6_GROUP_COUNT * FL_IP_ADDRESS_IPV6_GROUP_SIZE == FL_IPV6_ADDRESS_SIZE, FlIpAddressAssertIpv6GroupLayout);
FL_IP_ADDRESS_STATIC_ASSERT(FL_IP_ADDRESS_IPV4_MAPPED_ONES_GROUP_INDEX * FL_IP_ADDRESS_IPV6_GROUP_SIZE + FL_IP_ADDRESS_IPV6_GROUP_SIZE == FL_IP_ADDRESS_IPV4_MAPPED_IPV4_OFFSET, FlIpAddressAssertIpv4MappedLayout);
FL_IP_ADDRESS_STATIC_ASSERT(FL_IP_ADDRESS_IPV4_MAPPED_PREFIX_LENGTH + FL_IP_ADDRESS_IPV4_STRING_MAX_LENGTH <= FL_IP_ADDRESS_IPV6_STRING_MAX_LENGTH, FlIpAddressAssertIpv4MappedStringFits);
FL_IP_ADDRESS_STATIC_ASSERT(FL_IP_ADDRESS_BRACKET_COUNT + FL_IP_ADDRESS_IPV6_STRING_MAX_LENGTH + FL_IP_ADDRESS_PORT_SUFFIX_MAX_LENGTH == FL_IP_ADDRESS_STRING_MAX_LENGTH, FlIpAddressAssertIpv6StringMaxLength);
FL_IP_ADDRESS_STATIC_ASSERT(FL_IP_ADDRESS_IPV4_STRING_MAX_LENGTH + FL_IP_ADDRESS_PORT_SUFFIX_MAX_LENGTH <= FL_IP_ADDRESS_STRING_MAX_LENGTH, FlIpAddressAssertIpv4StringMaxLength);

// Returns the value of an ASCII decimal or hexadecimal digit in either letter case, or
// FL_IP_ADDRESS_NOT_A_DIGIT when the character is not one.
static uint32_t FlIpAddressDigitValue(_In_ char character)
{
	if (character >= '0' && character <= '9')
	{
		return (uint32_t)(character - '0');
	}
	else if (character >= 'A' && character <= 'F')
	{
		return (uint32_t)(character - 'A') + FL_IP_ADDRESS_FIRST_LETTER_DIGIT_VALUE;
	}
	else if (character >= 'a' && character <= 'f')
	{
		return (uint32_t)(character - 'a') + FL_IP_ADDRESS_FIRST_LETTER_DIGIT_VALUE;
	}
	return FL_IP_ADDRESS_NOT_A_DIGIT;
}

// Returns non-zero when the character belongs to the RFC 3986 unreserved set, which are the
// characters accepted in a zone.
static int FlIpAddressIsUnreservedCharacter(_In_ char character)
{
	return
		(character >= '0' && character <= '9') ||
		(character >= 'A' && character <= 'Z') ||
		(character >= 'a' && character <= 'z') ||
		character == '-' ||
		character == '.' ||
		character == '_' ||
		character == '~';
}

// Returns the index of the first occurrence of the character in the string, or length when the
// character does not occur in it.
static size_t FlIpAddressFindCharacter(_In_ size_t length, _In_reads_(length) const char* string, _In_ char character)
{
	for (size_t i = 0; i < length; i++)
	{
		if (string[i] == character)
		{
			return i;
		}
	}
	return length;
}

// Parses the whole string as an unsigned number in the given base. Fails when the string is
// empty, when a character is not a digit of the base or when the value exceeds maxValue.
_Success_(return != 0) static int FlIpAddressParseNumber(_In_ size_t length, _In_reads_(length) const char* string, _In_ uint32_t base, _In_ uint32_t maxValue, _Out_ uint32_t* value)
{
	assert(base == FL_IP_ADDRESS_OCTAL_BASE || base == FL_IP_ADDRESS_DECIMAL_BASE || base == FL_IP_ADDRESS_HEXADECIMAL_BASE);
	assert(maxValue >= base);

	*value = 0;
	if (length == 0)
	{
		return 0;
	}

	uint32_t number = 0;
	for (size_t i = 0; i < length; i++)
	{
		uint32_t digit = FlIpAddressDigitValue(string[i]);
		if (digit >= base)
		{
			return 0;
		}
		// number * base + digit <= maxValue, without overflow.
		if (number > (maxValue - digit) / base)
		{
			return 0;
		}
		number = (number * base) + digit;
	}

	*value = number;
	return 1;
}

// Parses a port number, which is a decimal number from 0 to FL_IP_ADDRESS_MAX_PORT.
_Success_(return != 0) static int FlIpAddressParsePort(_In_ size_t length, _In_reads_(length) const char* string, _Out_ uint16_t* port)
{
	uint32_t value;
	if (!FlIpAddressParseNumber(length, string, FL_IP_ADDRESS_DECIMAL_BASE, FL_IP_ADDRESS_MAX_PORT, &value))
	{
		*port = 0;
		return 0;
	}
	*port = (uint16_t)value;
	return 1;
}

// Splits an IPv4 address string at the '.' characters. The offsets and the lengths of the parts
// are written to partOffsets and partLengths, and the parts may be empty. Returns the number of
// parts, or 0 when the string has more than FL_IP_ADDRESS_IPV4_MAX_PART_COUNT parts.
static size_t FlIpAddressSplitIpv4Parts(_In_ size_t length, _In_reads_(length) const char* string, _Out_writes_to_(FL_IP_ADDRESS_IPV4_MAX_PART_COUNT, return) size_t* partOffsets, _Out_writes_to_(FL_IP_ADDRESS_IPV4_MAX_PART_COUNT, return) size_t* partLengths)
{
	size_t partCount = 0;
	size_t partOffset = 0;
	for (size_t i = 0; i < length; i++)
	{
		if (string[i] == FL_IP_ADDRESS_IPV4_PART_SEPARATOR)
		{
			// The part after this separator needs a place too.
			if (partCount == FL_IP_ADDRESS_IPV4_MAX_PART_COUNT - 1)
			{
				return 0;
			}
			partOffsets[partCount] = partOffset;
			partLengths[partCount] = i - partOffset;
			partCount++;
			partOffset = i + 1;
		}
	}
	partOffsets[partCount] = partOffset;
	partLengths[partCount] = length - partOffset;
	partCount++;
	return partCount;
}

// Writes a 32-bit IPv4 address value to 4 bytes in network byte order.
static void FlIpAddressStoreIpv4(_In_ uint32_t value, _Out_writes_bytes_all_(FL_IPV4_ADDRESS_SIZE) uint8_t* address)
{
	for (size_t i = 0; i < FL_IPV4_ADDRESS_SIZE; i++)
	{
		address[i] = (uint8_t)(value >> ((FL_IPV4_ADDRESS_SIZE - 1 - i) * FL_IP_ADDRESS_BITS_PER_BYTE));
	}
}

// Parses one part of an IPv4 address in hexadecimal, octal or decimal notation.
_Success_(return != 0) static int FlIpAddressParseIpv4Part(_In_ size_t length, _In_reads_(length) const char* string, _In_ uint32_t maxValue, _Out_ uint32_t* value)
{
	if (length > 1 && string[0] == FL_IP_ADDRESS_RADIX_PREFIX_DIGIT)
	{
		if (string[1] == FL_IP_ADDRESS_HEXADECIMAL_PREFIX_LOWER_CASE || string[1] == FL_IP_ADDRESS_HEXADECIMAL_PREFIX_UPPER_CASE)
		{
			return FlIpAddressParseNumber(length - FL_IP_ADDRESS_HEXADECIMAL_PREFIX_LENGTH, string + FL_IP_ADDRESS_HEXADECIMAL_PREFIX_LENGTH, FL_IP_ADDRESS_HEXADECIMAL_BASE, maxValue, value);
		}
		return FlIpAddressParseNumber(length - FL_IP_ADDRESS_OCTAL_PREFIX_LENGTH, string + FL_IP_ADDRESS_OCTAL_PREFIX_LENGTH, FL_IP_ADDRESS_OCTAL_BASE, maxValue, value);
	}
	return FlIpAddressParseNumber(length, string, FL_IP_ADDRESS_DECIMAL_BASE, maxValue, value);
}

// Parses an IPv4 address in any of the BSD inet_aton forms of one to four parts.
_Success_(return != 0) static int FlIpAddressParseIpv4(_In_ size_t length, _In_reads_(length) const char* string, _Out_writes_bytes_all_(FL_IPV4_ADDRESS_SIZE) uint8_t* address)
{
	size_t partOffsets[FL_IP_ADDRESS_IPV4_MAX_PART_COUNT];
	size_t partLengths[FL_IP_ADDRESS_IPV4_MAX_PART_COUNT];
	size_t partCount = FlIpAddressSplitIpv4Parts(length, string, partOffsets, partLengths);
	if (partCount == 0)
	{
		return 0;
	}

	// Every part but the last is one byte, from the first byte on.
	uint32_t addressValue = 0;
	for (size_t n = partCount - 1, i = 0; i < n; i++)
	{
		uint32_t byteValue;
		if (!FlIpAddressParseIpv4Part(partLengths[i], string + partOffsets[i], FL_IP_ADDRESS_BYTE_MAX_VALUE, &byteValue))
		{
			return 0;
		}
		addressValue |= byteValue << ((FL_IPV4_ADDRESS_SIZE - 1 - i) * FL_IP_ADDRESS_BITS_PER_BYTE);
	}

	// The last part fills all the remaining bytes.
	size_t lastPartIndex = partCount - 1;
	uint32_t lastPartMaxValue = FL_IP_ADDRESS_IPV4_MAX_VALUE >> (lastPartIndex * FL_IP_ADDRESS_BITS_PER_BYTE);
	uint32_t lastPartValue;
	if (!FlIpAddressParseIpv4Part(partLengths[lastPartIndex], string + partOffsets[lastPartIndex], lastPartMaxValue, &lastPartValue))
	{
		return 0;
	}
	addressValue |= lastPartValue;

	FlIpAddressStoreIpv4(addressValue, address);
	return 1;
}

// Parses an IPv4 address in strict dotted decimal notation: exactly four decimal parts from 0 to
// 255, each of at most three digits and without leading zeros.
_Success_(return != 0) static int FlIpAddressParseDottedDecimalIpv4(_In_ size_t length, _In_reads_(length) const char* string, _Out_writes_bytes_all_(FL_IPV4_ADDRESS_SIZE) uint8_t* address)
{
	size_t partOffsets[FL_IP_ADDRESS_IPV4_MAX_PART_COUNT];
	size_t partLengths[FL_IP_ADDRESS_IPV4_MAX_PART_COUNT];
	size_t partCount = FlIpAddressSplitIpv4Parts(length, string, partOffsets, partLengths);
	if (partCount != FL_IPV4_ADDRESS_SIZE)
	{
		return 0;
	}

	uint8_t parsedAddress[FL_IPV4_ADDRESS_SIZE];
	for (size_t i = 0; i < FL_IPV4_ADDRESS_SIZE; i++)
	{
		const char* part = string + partOffsets[i];
		size_t partLength = partLengths[i];
		if (partLength > FL_IP_ADDRESS_DOTTED_DECIMAL_MAX_DIGIT_COUNT || (partLength > 1 && part[0] == '0'))
		{
			return 0;
		}
		uint32_t byteValue;
		if (!FlIpAddressParseNumber(partLength, part, FL_IP_ADDRESS_DECIMAL_BASE, FL_IP_ADDRESS_BYTE_MAX_VALUE, &byteValue))
		{
			return 0;
		}
		parsedAddress[i] = (uint8_t)byteValue;
	}

	memcpy(address, parsedAddress, FL_IPV4_ADDRESS_SIZE);
	return 1;
}

// Parses an IPv6 address in the text forms of RFC 4291, without brackets or a zone.
_Success_(return != 0) static int FlIpAddressParseIpv6(_In_ size_t length, _In_reads_(length) const char* string, _Out_writes_bytes_all_(FL_IPV6_ADDRESS_SIZE) uint8_t* address)
{
	// The groups of the string in the order they appear. When the string has "::", the
	// compressionIndex first groups are before it and the rest after it.
	uint8_t groupBytes[FL_IPV6_ADDRESS_SIZE];
	size_t groupCount = 0;
	int hasCompression = 0;
	size_t compressionIndex = 0;
	size_t position = 0;

	if (length >= 2 && string[0] == FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR && string[1] == FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR)
	{
		hasCompression = 1;
		position = 2;
	}

	while (position < length)
	{
		// An element is a group or a dotted decimal IPv4 address. It ends at the next ':'.
		size_t elementEnd = position;
		int elementIsIpv4 = 0;
		while (elementEnd < length && string[elementEnd] != FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR)
		{
			if (string[elementEnd] == FL_IP_ADDRESS_IPV4_PART_SEPARATOR)
			{
				elementIsIpv4 = 1;
			}
			elementEnd++;
		}
		size_t elementLength = elementEnd - position;

		if (elementIsIpv4)
		{
			// A dotted decimal IPv4 address is accepted only as the last element.
			if (elementEnd != length || groupCount + FL_IP_ADDRESS_IPV6_EMBEDDED_IPV4_GROUP_COUNT > FL_IP_ADDRESS_IPV6_GROUP_COUNT)
			{
				return 0;
			}
			if (!FlIpAddressParseDottedDecimalIpv4(elementLength, string + position, groupBytes + (groupCount * FL_IP_ADDRESS_IPV6_GROUP_SIZE)))
			{
				return 0;
			}
			groupCount += FL_IP_ADDRESS_IPV6_EMBEDDED_IPV4_GROUP_COUNT;
			position = elementEnd;
		}
		else
		{
			// An empty element, as in ":::" or ":1", is rejected here as an empty number.
			uint32_t groupValue;
			if (groupCount == FL_IP_ADDRESS_IPV6_GROUP_COUNT ||
				elementLength > FL_IP_ADDRESS_IPV6_GROUP_MAX_DIGIT_COUNT ||
				!FlIpAddressParseNumber(elementLength, string + position, FL_IP_ADDRESS_HEXADECIMAL_BASE, FL_IP_ADDRESS_IPV6_GROUP_MAX_VALUE, &groupValue))
			{
				return 0;
			}
			groupBytes[groupCount * FL_IP_ADDRESS_IPV6_GROUP_SIZE] = (uint8_t)(groupValue >> FL_IP_ADDRESS_BITS_PER_BYTE);
			groupBytes[(groupCount * FL_IP_ADDRESS_IPV6_GROUP_SIZE) + 1] = (uint8_t)groupValue;
			groupCount++;
			position = elementEnd;

			if (position != length)
			{
				// Skip the ':' after the group. A second ':' is "::".
				position++;
				if (position == length)
				{
					// A single ':' at the end.
					return 0;
				}
				if (string[position] == FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR)
				{
					if (hasCompression)
					{
						return 0;
					}
					hasCompression = 1;
					compressionIndex = groupCount;
					position++;
				}
			}
		}
	}

	if (hasCompression)
	{
		// "::" stands for at least one group of zeros.
		if (groupCount > FL_IP_ADDRESS_IPV6_GROUP_COUNT - 1)
		{
			return 0;
		}
		size_t headSize = compressionIndex * FL_IP_ADDRESS_IPV6_GROUP_SIZE;
		size_t tailSize = (groupCount - compressionIndex) * FL_IP_ADDRESS_IPV6_GROUP_SIZE;
		memset(address, 0, FL_IPV6_ADDRESS_SIZE);
		memcpy(address, groupBytes, headSize);
		memcpy(address + (FL_IPV6_ADDRESS_SIZE - tailSize), groupBytes + headSize, tailSize);
	}
	else
	{
		if (groupCount != FL_IP_ADDRESS_IPV6_GROUP_COUNT)
		{
			return 0;
		}
		memcpy(address, groupBytes, FL_IPV6_ADDRESS_SIZE);
	}
	return 1;
}

// Parses an IPv6 address that may be followed by a zone. The zone is validated and ignored.
_Success_(return != 0) static int FlIpAddressParseIpv6WithZone(_In_ size_t length, _In_reads_(length) const char* string, _Out_writes_bytes_all_(FL_IPV6_ADDRESS_SIZE) uint8_t* address)
{
	size_t addressLength = FlIpAddressFindCharacter(length, string, FL_IP_ADDRESS_ZONE_SEPARATOR);
	if (addressLength != length)
	{
		size_t zoneOffset = addressLength + 1;
		if (zoneOffset == length)
		{
			return 0;
		}
		for (size_t i = zoneOffset; i < length; i++)
		{
			if (!FlIpAddressIsUnreservedCharacter(string[i]))
			{
				return 0;
			}
		}
	}
	return FlIpAddressParseIpv6(addressLength, string, address);
}

// Parses an address string as described for FlStringToIpAddress. Returns the type of the
// address, or FL_ADDRESS_TYPE_NONE when the string is not a valid address. The value of the
// returned type is the number of address bytes written, so the address is written only when the
// string is valid. The port number is 0 when the string is invalid or has no port number.
static FlAddressType FlIpAddressParse(_In_ size_t length, _In_reads_(length) const char* string, _Out_writes_bytes_to_(FL_IP_ADDRESS_MAX_SIZE, return) uint8_t* address, _Out_ uint16_t* port)
{
	*port = 0;
	if (length == 0)
	{
		return FL_ADDRESS_TYPE_NONE;
	}

	uint16_t parsedPort = 0;

	if (string[0] == FL_IP_ADDRESS_OPENING_BRACKET)
	{
		// "[" ipv6 [ "%" zone ] "]" [ ":" port ]
		size_t closingBracketIndex = FlIpAddressFindCharacter(length, string, FL_IP_ADDRESS_CLOSING_BRACKET);
		if (closingBracketIndex == length)
		{
			return FL_ADDRESS_TYPE_NONE;
		}
		uint8_t bracketedAddress[FL_IPV6_ADDRESS_SIZE];
		if (!FlIpAddressParseIpv6WithZone(closingBracketIndex - 1, string + 1, bracketedAddress))
		{
			return FL_ADDRESS_TYPE_NONE;
		}
		size_t suffixOffset = closingBracketIndex + 1;
		if (suffixOffset != length)
		{
			if (string[suffixOffset] != FL_IP_ADDRESS_PORT_SEPARATOR ||
				!FlIpAddressParsePort(length - suffixOffset - 1, string + suffixOffset + 1, &parsedPort))
			{
				return FL_ADDRESS_TYPE_NONE;
			}
		}
		memcpy(address, bracketedAddress, FL_IPV6_ADDRESS_SIZE);
		*port = parsedPort;
		return FL_ADDRESS_TYPE_IPV6;
	}

	size_t firstColonIndex = FlIpAddressFindCharacter(length, string, FL_IP_ADDRESS_PORT_SEPARATOR);
	if (firstColonIndex != length)
	{
		size_t afterFirstColonOffset = firstColonIndex + 1;
		size_t afterFirstColonLength = length - afterFirstColonOffset;
		if (FlIpAddressFindCharacter(afterFirstColonLength, string + afterFirstColonOffset, FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR) != afterFirstColonLength)
		{
			// Two or more ':' characters: ipv6 [ "%" zone ], without a port number.
			uint8_t bareAddress[FL_IPV6_ADDRESS_SIZE];
			if (!FlIpAddressParseIpv6WithZone(length, string, bareAddress))
			{
				return FL_ADDRESS_TYPE_NONE;
			}
			memcpy(address, bareAddress, FL_IPV6_ADDRESS_SIZE);
			return FL_ADDRESS_TYPE_IPV6;
		}
	}

	// ipv4 [ ":" port ]
	uint8_t ipv4Address[FL_IPV4_ADDRESS_SIZE];
	if (!FlIpAddressParseIpv4(firstColonIndex, string, ipv4Address))
	{
		return FL_ADDRESS_TYPE_NONE;
	}
	if (firstColonIndex != length)
	{
		if (!FlIpAddressParsePort(length - firstColonIndex - 1, string + firstColonIndex + 1, &parsedPort))
		{
			return FL_ADDRESS_TYPE_NONE;
		}
	}
	memcpy(address, ipv4Address, FL_IPV4_ADDRESS_SIZE);
	*port = parsedPort;
	return FL_ADDRESS_TYPE_IPV4;
}

HRESULT FlStringToIpAddress(_In_ size_t length, _In_reads_(length) const char* string, _In_ size_t addressBufferSize, _Out_writes_bytes_to_opt_(addressBufferSize, *addressSize) void* addressBuffer, _Out_ size_t* addressSize, _Out_ FlAddressType* addressType, _Out_opt_ uint16_t* port)
{
	if (addressSize != NULL)
	{
		*addressSize = 0;
	}
	if (addressType != NULL)
	{
		*addressType = FL_ADDRESS_TYPE_NONE;
	}
	if (port != NULL)
	{
		*port = 0;
	}

	if (addressSize == NULL || addressType == NULL || (string == NULL && length != 0) || (addressBuffer == NULL && addressBufferSize != 0))
	{
		return E_INVALIDARG;
	}

	uint8_t parsedAddress[FL_IP_ADDRESS_MAX_SIZE];
	uint16_t parsedPort;
	FlAddressType parsedType = FlIpAddressParse(length, string, parsedAddress, &parsedPort);
	if (parsedType == FL_ADDRESS_TYPE_NONE)
	{
		return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
	}
	assert(parsedType == FL_ADDRESS_TYPE_IPV4 || parsedType == FL_ADDRESS_TYPE_IPV6);

	// The value of the type is the size of the address in bytes.
	size_t parsedSize = (size_t)parsedType;
	*addressSize = parsedSize;
	*addressType = parsedType;
	if (port != NULL)
	{
		*port = parsedPort;
	}

	if (addressBufferSize < parsedSize)
	{
		return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
	}

	memcpy(addressBuffer, parsedAddress, parsedSize);
	return S_OK;
}

// Writes a number in decimal without leading zeros. Returns the number of characters written.
static size_t FlIpAddressFormatDecimal(_In_ uint16_t value, _Out_writes_to_(FL_IP_ADDRESS_PORT_MAX_DIGIT_COUNT, return) char* text)
{
	char reversedDigits[FL_IP_ADDRESS_PORT_MAX_DIGIT_COUNT];
	size_t digitCount = 0;
	uint32_t remainingValue = value;
	do
	{
		reversedDigits[digitCount] = (char)('0' + (remainingValue % FL_IP_ADDRESS_DECIMAL_BASE));
		digitCount++;
		remainingValue /= FL_IP_ADDRESS_DECIMAL_BASE;
	} while (remainingValue != 0);

	for (size_t i = 0; i < digitCount; i++)
	{
		text[i] = reversedDigits[digitCount - 1 - i];
	}
	return digitCount;
}

// Writes an IPv4 address in dotted decimal notation. Returns the number of characters written.
static size_t FlIpAddressFormatIpv4(_In_reads_bytes_(FL_IPV4_ADDRESS_SIZE) const uint8_t* address, _Out_writes_to_(FL_IP_ADDRESS_IPV4_STRING_MAX_LENGTH, return) char* text)
{
	size_t textLength = 0;
	for (size_t i = 0; i < FL_IPV4_ADDRESS_SIZE; i++)
	{
		if (i != 0)
		{
			text[textLength] = FL_IP_ADDRESS_IPV4_PART_SEPARATOR;
			textLength++;
		}
		textLength += FlIpAddressFormatDecimal(address[i], text + textLength);
	}
	assert(textLength <= FL_IP_ADDRESS_IPV4_STRING_MAX_LENGTH);
	return textLength;
}

// Writes a 16-bit group of an IPv6 address in lower case hexadecimal without leading zeros.
// Returns the number of characters written.
static size_t FlIpAddressFormatHexadecimalGroup(_In_ uint16_t group, _Out_writes_to_(FL_IP_ADDRESS_IPV6_GROUP_MAX_DIGIT_COUNT, return) char* text)
{
	size_t textLength = 0;
	for (size_t digitIndex = 0; digitIndex < FL_IP_ADDRESS_IPV6_GROUP_MAX_DIGIT_COUNT; digitIndex++)
	{
		uint32_t shift = (uint32_t)(FL_IP_ADDRESS_IPV6_GROUP_MAX_DIGIT_COUNT - 1 - digitIndex) * FL_IP_ADDRESS_HEXADECIMAL_DIGIT_BITS;
		uint32_t digit = ((uint32_t)group >> shift) & FL_IP_ADDRESS_HEXADECIMAL_DIGIT_MASK;
		// The last digit is written even when it is zero.
		if (digit != 0 || textLength != 0 || digitIndex == FL_IP_ADDRESS_IPV6_GROUP_MAX_DIGIT_COUNT - 1)
		{
			if (digit < FL_IP_ADDRESS_FIRST_LETTER_DIGIT_VALUE)
			{
				text[textLength] = (char)('0' + digit);
			}
			else
			{
				text[textLength] = (char)('a' + (digit - FL_IP_ADDRESS_FIRST_LETTER_DIGIT_VALUE));
			}
			textLength++;
		}
	}
	return textLength;
}

// Writes an IPv6 address in the canonical text form of RFC 5952. Returns the number of characters
// written.
static size_t FlIpAddressFormatIpv6(_In_reads_bytes_(FL_IPV6_ADDRESS_SIZE) const uint8_t* address, _Out_writes_to_(FL_IP_ADDRESS_IPV6_STRING_MAX_LENGTH, return) char* text)
{
	uint16_t groups[FL_IP_ADDRESS_IPV6_GROUP_COUNT];
	for (size_t i = 0; i < FL_IP_ADDRESS_IPV6_GROUP_COUNT; i++)
	{
		groups[i] = (uint16_t)(((uint32_t)address[i * FL_IP_ADDRESS_IPV6_GROUP_SIZE] << FL_IP_ADDRESS_BITS_PER_BYTE) | (uint32_t)address[(i * FL_IP_ADDRESS_IPV6_GROUP_SIZE) + 1]);
	}

	int isIpv4Mapped = groups[FL_IP_ADDRESS_IPV4_MAPPED_ONES_GROUP_INDEX] == FL_IP_ADDRESS_IPV6_GROUP_MAX_VALUE;
	for (size_t i = 0; i < FL_IP_ADDRESS_IPV4_MAPPED_ZERO_GROUP_COUNT; i++)
	{
		if (groups[i] != 0)
		{
			isIpv4Mapped = 0;
		}
	}
	if (isIpv4Mapped)
	{
		memcpy(text, FL_IP_ADDRESS_IPV4_MAPPED_PREFIX, FL_IP_ADDRESS_IPV4_MAPPED_PREFIX_LENGTH);
		return FL_IP_ADDRESS_IPV4_MAPPED_PREFIX_LENGTH + FlIpAddressFormatIpv4(address + FL_IP_ADDRESS_IPV4_MAPPED_IPV4_OFFSET, text + FL_IP_ADDRESS_IPV4_MAPPED_PREFIX_LENGTH);
	}

	// Find the first of the longest runs of zero groups.
	size_t longestRunOffset = 0;
	size_t longestRunLength = 0;
	size_t runOffset = 0;
	size_t runLength = 0;
	for (size_t i = 0; i < FL_IP_ADDRESS_IPV6_GROUP_COUNT; i++)
	{
		if (groups[i] == 0)
		{
			if (runLength == 0)
			{
				runOffset = i;
			}
			runLength++;
			if (runLength > longestRunLength)
			{
				longestRunOffset = runOffset;
				longestRunLength = runLength;
			}
		}
		else
		{
			runLength = 0;
		}
	}
	if (longestRunLength < FL_IP_ADDRESS_IPV6_MIN_COMPRESSED_GROUP_COUNT)
	{
		longestRunLength = 0;
	}

	size_t textLength = 0;
	size_t groupIndex = 0;
	while (groupIndex < FL_IP_ADDRESS_IPV6_GROUP_COUNT)
	{
		if (longestRunLength != 0 && groupIndex == longestRunOffset)
		{
			text[textLength] = FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR;
			text[textLength + 1] = FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR;
			textLength += 2;
			groupIndex += longestRunLength;
		}
		else
		{
			// Groups are separated by ':', except right after "::".
			if (textLength != 0 && text[textLength - 1] != FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR)
			{
				text[textLength] = FL_IP_ADDRESS_IPV6_GROUP_SEPARATOR;
				textLength++;
			}
			textLength += FlIpAddressFormatHexadecimalGroup(groups[groupIndex], text + textLength);
			groupIndex++;
		}
	}
	assert(textLength <= FL_IP_ADDRESS_IPV6_STRING_MAX_LENGTH);
	return textLength;
}

HRESULT FlIpAddressToString(_In_ FlAddressType addressType, _In_reads_bytes_(addressType) const void* address, _In_ uint16_t port, _In_ size_t bufferLength, _Out_writes_to_opt_(bufferLength, *stringLength) char* buffer, _Out_ size_t* stringLength)
{
	if (stringLength != NULL)
	{
		*stringLength = 0;
	}

	if (stringLength == NULL || (addressType != FL_ADDRESS_TYPE_IPV4 && addressType != FL_ADDRESS_TYPE_IPV6) || address == NULL || (buffer == NULL && bufferLength != 0))
	{
		return E_INVALIDARG;
	}

	const uint8_t* addressBytes = (const uint8_t*)address;
	char text[FL_IP_ADDRESS_STRING_MAX_LENGTH];
	size_t textLength = 0;
	if (addressType == FL_ADDRESS_TYPE_IPV4)
	{
		textLength = FlIpAddressFormatIpv4(addressBytes, text);
	}
	else
	{
		if (port != 0)
		{
			text[textLength] = FL_IP_ADDRESS_OPENING_BRACKET;
			textLength++;
		}
		textLength += FlIpAddressFormatIpv6(addressBytes, text + textLength);
		if (port != 0)
		{
			text[textLength] = FL_IP_ADDRESS_CLOSING_BRACKET;
			textLength++;
		}
	}
	if (port != 0)
	{
		text[textLength] = FL_IP_ADDRESS_PORT_SEPARATOR;
		textLength++;
		textLength += FlIpAddressFormatDecimal(port, text + textLength);
	}
	assert(textLength <= FL_IP_ADDRESS_STRING_MAX_LENGTH);

	*stringLength = textLength;
	if (bufferLength < textLength)
	{
		return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
	}

	memcpy(buffer, text, textLength);
	return S_OK;
}

#ifdef __cplusplus
}
#endif
