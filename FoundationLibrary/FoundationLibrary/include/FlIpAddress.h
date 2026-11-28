/*
	Public domain IP address string conversion.

	Version history
		version 0.1.0 2026-11-27
			Initial version. Added FlStringToIpAddress and FlIpAddressToString.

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

#ifndef FL_IP_ADDRESS_H
#define FL_IP_ADDRESS_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include "FlHRESULT.h"
#include "FlSAL.h"

// Size in bytes of an IPv4 address.
#define FL_IPV4_ADDRESS_SIZE 4

// Size in bytes of an IPv6 address.
#define FL_IPV6_ADDRESS_SIZE 16

// Size in bytes of the largest address of any FlAddressType. A buffer of this size can receive
// every address that FlStringToIpAddress parses.
#define FL_IP_ADDRESS_MAX_SIZE FL_IPV6_ADDRESS_SIZE

// The maximum length in characters of a string written by FlIpAddressToString. The longest
// string is "[ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff]:65535". The string is not null
// terminated, so this is also the buffer size that every string fits in.
#define FL_IP_ADDRESS_STRING_MAX_LENGTH 47

// Type of an IP address.
//
// The value of every type is the size in bytes of its address, so a type can be used directly as
// the byte count of an address, as the SAL annotation of FlIpAddressToString does.
typedef enum FlAddressType
{
	// No address. FlStringToIpAddress writes this type when it fails. An address of this type
	// has no bytes.
	FL_ADDRESS_TYPE_NONE = 0,

	// IPv4 address of FL_IPV4_ADDRESS_SIZE (4) bytes in network byte order.
	FL_ADDRESS_TYPE_IPV4 = FL_IPV4_ADDRESS_SIZE,

	// IPv6 address of FL_IPV6_ADDRESS_SIZE (16) bytes in network byte order.
	FL_ADDRESS_TYPE_IPV6 = FL_IPV6_ADDRESS_SIZE
} FlAddressType;

HRESULT FlStringToIpAddress(_In_ size_t length, _In_reads_(length) const char* string, _In_ size_t addressBufferSize, _Out_writes_bytes_to_opt_(addressBufferSize, *addressSize) void* addressBuffer, _Out_ size_t* addressSize, _Out_ FlAddressType* addressType, _Out_opt_ uint16_t* port);
/*
	Function:
		FlStringToIpAddress

	Description:
		This function parses an IPv4 or IPv6 address string with an optional port number. The
		function detects the type of the address from the string, writes the address in network
		byte order to addressBuffer and returns the port number in machine byte order.

		The whole string must be an address. No characters are skipped before the address and
		none are accepted after it, so white space is not accepted anywhere. The string is not
		required to be null terminated and a null character in it is not a terminator, it is a
		character that is not part of any address. Only ASCII characters are part of an address,
		so a UTF-8 string with any other character is not an address.

		The type of the address is detected from the string as follows.

			A string that begins with the character '[' is an IPv6 address in square brackets,
			which may be followed by a port number:

				"[" ipv6 [ "%" zone ] "]" [ ":" port ]

			Otherwise a string that contains two or more ':' characters is an IPv6 address
			without square brackets. It can not have a port number, because the ':' characters
			of the address and of a port number could not be told apart:

				ipv6 [ "%" zone ]

			For example "::1:80" is the IPv6 address ::1:80 without a port number. To give an
			IPv6 address with a port number, the address must be in square brackets, as in
			"[::1]:80".

			Otherwise the string is an IPv4 address, which may be followed by a port number:

				ipv4 [ ":" port ]

		An IPv4 address is accepted in the forms of the BSD inet_aton function, in which the
		address consists of one to four parts separated by the character '.'.

			Each part is a number in one of the following notations, and the parts of one
			address may use different notations, as in "0xC0.0250.1.1".

				Hexadecimal: "0x" or "0X" followed by one or more hexadecimal digits, for
				example "0xC0". The hexadecimal digits are accepted in upper case and in lower
				case in any combination.

				Octal: "0" followed by one or more octal digits from '0' to '7', for example
				"0300".

				Decimal: "0", or a digit from '1' to '9' followed by any number of decimal
				digits, for example "192".

			Leading zeros of a hexadecimal or an octal part are accepted in any number.

			With four parts "a.b.c.d", each part is one byte of the address, from the first byte
			to the last. With fewer parts, every part except the last is one byte of the address
			and the last part fills all the remaining bytes, in network byte order:

				"a"       a is the whole 32-bit address and must not exceed 4294967295.
				"a.b"     a is the first byte and b the last 24 bits, at most 16777215.
				"a.b.c"   a and b are the first two bytes and c the last 16 bits, at most
				          65535.
				"a.b.c.d" every part is one byte.

			Every part that is a single byte must not exceed 255. For example "192.168.1.1",
			"0300.0250.1.1", "0xC0.0xA8.0x1.0x1", "192.168.257", "192.11010305", "3232235777"
			and "0xC0A80101" are all the address 192.168.1.1.

			An empty part, as in "1..2", ".1" or "1.", a hexadecimal prefix without digits,
			as in "0x", the digits '8' and '9' in an octal part, a sign character and a part
			whose value exceeds its limit make the string invalid.

		An IPv6 address is accepted in the text forms of RFC 4291.

			The address consists of groups of one to four hexadecimal digits separated by the
			character ':', and each group is 16 bits of the address. The hexadecimal digits are
			accepted in upper case and in lower case in any combination.

			Without "::" the address has exactly eight groups.

			The characters "::" may appear once in the address, at its beginning, inside it or
			at its end. They stand for one or more groups of zeros, as many as the address needs
			to have eight groups, so with "::" the address has at most seven groups.

			The last 32 bits of the address may be written as an IPv4 address in dotted decimal
			notation, which counts as two groups, for example "::ffff:192.168.1.1" or
			"1:2:3:4:5:6:1.2.3.4". This IPv4 address must have exactly four parts in decimal
			notation, each from 0 to 255 with at most three digits and without leading zeros.
			The other IPv4 notations are not accepted inside an IPv6 address.

			A single ':' at the beginning or at the end of the address, ":::", "::" more than
			once, a group of more than four digits and a dotted IPv4 address anywhere but at the
			end make the string invalid.

		The IPv6 address may be followed by a zone that identifies the scope of the address, for
		example "fe80::1%eth0" or "[fe80::1%12]:80". The zone consists of the character '%'
		followed by one or more characters of the RFC 3986 unreserved set: the ASCII letters, the
		decimal digits and the characters '-', '.', '_' and '~'. The zone is validated and then
		ignored. It is not returned to the caller. Because the characters "25" are unreserved, the
		RFC 6874 form "[fe80::1%25eth0]", in which the character '%' is encoded as "%25", is
		accepted too. A zone is not accepted after an IPv4 address or after the character ']'.

		A port number consists of one or more decimal digits, and its value must not exceed
		65535. Leading zeros are accepted, so "00080" is the port number 80. A port number is
		always decimal. The port number 0 is accepted. An empty port number, as in "1.2.3.4:" or
		"[::1]:", makes the string invalid.

		The function does not use the locale. The function does not allocate memory, does not
		read or modify any global state and is reentrant. It never reads characters beyond the
		given length. The execution time is linear in the length of the string.

		To determine the required buffer size, call this function with addressBufferSize set to 0
		and addressBuffer set to NULL. The function then returns
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) for a valid string and the required number
		of bytes in addressSize. A buffer of FL_IP_ADDRESS_MAX_SIZE (16) bytes is large enough for
		every address, so a caller that passes a buffer of that size never needs to query the
		size.

	Parameters:
		length:
			The length of the string in characters, not including any terminating null
			character. When the length is zero the function returns
			HRESULT_FROM_WIN32(ERROR_INVALID_DATA) and does not use the string parameter.

		string:
			Pointer to the characters of the UTF-8 string to be parsed. The string does not need
			to be null terminated. When length is not zero, this parameter must point to at
			least length readable characters. The function does not modify the string.
			May be NULL when length is 0.

		addressBufferSize:
			Capacity of addressBuffer in bytes.
			Pass 0 to query the required buffer size without writing any output.

		addressBuffer:
			Pointer to the buffer that receives the address in network byte order. The function
			writes FL_IPV4_ADDRESS_SIZE (4) bytes for an IPv4 address and FL_IPV6_ADDRESS_SIZE
			(16) bytes for an IPv6 address, and it does not modify the bytes after them.
			Nothing is written to the buffer unless the function returns S_OK.
			May be NULL when addressBufferSize is 0.

		addressSize:
			Pointer to a variable that receives the size of the address in bytes.
			If the function returns S_OK, this is the number of bytes written to addressBuffer.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the
			required capacity of addressBuffer.
			In both cases the size is equal to the value of the type written to addressType.
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

		addressType:
			Pointer to a variable that receives the type of the address,
			FL_ADDRESS_TYPE_IPV4 or FL_ADDRESS_TYPE_IPV6, when the function returns S_OK or
			HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER).
			Receives FL_ADDRESS_TYPE_NONE if the function fails for any other reason.
			Must not be NULL.

		port:
			Pointer to a variable that receives the port number in machine byte order when the
			function returns S_OK or HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER). Receives 0
			when the string has no port number, so a string with the port number 0 can not be
			told apart from a string without a port number.
			Receives 0 if the function fails for any other reason.
			May be NULL. A string with a port number is then accepted and the port number is
			ignored.

	Return value:
		Returns S_OK if the address was written to addressBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if the string is a valid address
		and addressBufferSize is smaller than the size of the address. This includes every call
		made with a valid string and addressBufferSize set to 0.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_DATA) if the string is not a valid address as
		described above. This includes the empty string.
		Returns E_INVALIDARG if addressSize or addressType is NULL, if string is NULL and length
		is not 0, or if addressBuffer is NULL and addressBufferSize is not 0. The variables that
		the output pointers that are not NULL point to receive 0 and FL_ADDRESS_TYPE_NONE.
*/

HRESULT FlIpAddressToString(_In_ FlAddressType addressType, _In_reads_bytes_(addressType) const void* address, _In_ uint16_t port, _In_ size_t bufferLength, _Out_writes_to_opt_(bufferLength, *stringLength) char* buffer, _Out_ size_t* stringLength);
/*
	Function:
		FlIpAddressToString

	Description:
		This function converts an IPv4 or IPv6 address and an optional port number to a string.

		An IPv4 address is written in dotted decimal notation "a.b.c.d", where every part is one
		byte of the address in decimal without leading zeros, for example "192.168.1.1". When
		port is not 0, the character ':' and the port number in decimal are written after the
		address, for example "192.168.1.1:8080".

		An IPv6 address is written in the canonical text form of RFC 5952.

			Every group of 16 bits is written in lower case hexadecimal without leading zeros,
			so a group of zeros is written as "0".

			The longest run of two or more consecutive groups of zeros is written as "::".
			When there are several runs of the same length, the first of them is written as
			"::". A single group of zeros is never written as "::".

			An IPv4-mapped address, whose first 80 bits are zeros and whose next 16 bits are
			ones (::ffff:0:0/96), is written with its last 32 bits in dotted decimal notation,
			for example "::ffff:192.0.2.1". Every other address is written in hexadecimal only.

			For example "::", "::1", "2001:db8::1", "2001:db8:0:1:1:1:1:1" and
			"2001:db8::1:0:0:1".

		When port is not 0, the IPv6 address is written in square brackets, followed by the
		character ':' and the port number in decimal, for example "[2001:db8::1]:443".

		The string consists of ASCII characters only, so it is valid UTF-8. The string is not
		null terminated. FlStringToIpAddress parses every string that this function writes back
		to the same type, address and port number.

		To determine the required buffer size, call this function with bufferLength set to 0 and
		buffer set to NULL. The function then returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)
		and the required number of characters in stringLength. A buffer of
		FL_IP_ADDRESS_STRING_MAX_LENGTH (47) characters is large enough for every string, so a
		caller that passes a buffer of that length never needs to query the length.

		The function does not use the locale. The function does not allocate memory, does not
		read or modify any global state and is reentrant.

	Parameters:
		addressType:
			The type of the address, FL_ADDRESS_TYPE_IPV4 or FL_ADDRESS_TYPE_IPV6. The value of
			the type is the size of the address in bytes.
			For any other value, including FL_ADDRESS_TYPE_NONE, the function returns
			E_INVALIDARG without reading the address.

		address:
			Pointer to the address in network byte order. It must point to
			FL_IPV4_ADDRESS_SIZE (4) readable bytes for an IPv4 address and
			FL_IPV6_ADDRESS_SIZE (16) readable bytes for an IPv6 address. The function does not
			modify the address.

		port:
			The port number in machine byte order. When the port number is 0 no port number is
			written.

		bufferLength:
			Capacity of buffer in characters.
			Pass 0 to query the required buffer length without writing any output.

		buffer:
			Pointer to the buffer that receives the string. The string is not null terminated.
			Nothing is written to the buffer unless the function returns S_OK, and the function
			never writes beyond the length of the string.
			May be NULL when bufferLength is 0.

		stringLength:
			Pointer to a variable that receives the length of the string in characters.
			If the function returns S_OK, this is the number of characters written to buffer.
			If the function returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), this is the
			required capacity of buffer.
			The length is never greater than FL_IP_ADDRESS_STRING_MAX_LENGTH (47).
			Receives 0 if the function fails for any other reason.
			Must not be NULL.

	Return value:
		Returns S_OK if the string was written to buffer.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) if bufferLength is smaller than the
		length of the string. This includes every call made with bufferLength set to 0.
		Returns E_INVALIDARG if stringLength is NULL, if addressType is not FL_ADDRESS_TYPE_IPV4
		or FL_ADDRESS_TYPE_IPV6, if address is NULL, or if buffer is NULL and bufferLength is not
		0.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_IP_ADDRESS_H
