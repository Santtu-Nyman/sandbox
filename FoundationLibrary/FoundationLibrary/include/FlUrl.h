/*
	URL parser by Santtu S. Nyman.

	Description:

		FlParseUrl parses a URL the way web browsers do, by the basic URL parser of the WHATWG URL
		Standard, into a single buffer of the caller. The parsed URL holds every component of the URL in
		the normalized form that a browser gives it, together with the path split into percent-decoded
		segments and the query split into decoded parameters, as URLSearchParams splits it. A relative
		URL is resolved against a base URL when the caller gives one.

		Like a browser, the parser is lenient. It repairs what browsers repair, such as surrounding
		spaces, tabs and newlines inside the URL, backslashes used as slashes, characters that need
		percent-encoding, IPv4 addresses in shorthand forms and dot segments, and it rejects only what
		browsers reject. The input is still treated as fully untrusted.

	Version history
		version 0.2.0 2026-11-28
			FlParseUrl follows the WHATWG URL Standard instead of RFC 3986, and takes an optional base
			URL. The user information component is reported as a username and a password.
		version 0.1.0 2026-11-27
			Initial version containing FlParseUrl.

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

#ifndef FL_URL_H
#define FL_URL_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include <stdint.h>
#include "FlSAL.h"
#include "FlHRESULT.h"

// Maximum accepted length in bytes of a URL, and separately of a base URL. Every request target of an
// HTTP request line that FlHttp.h accepts is shorter, because FL_HTTP_MAX_REQUEST_LINE_SIZE has the
// same value and the request line also holds the method, the version and two spaces.
#define FL_URL_MAX_LENGTH 0x10000

// Maximum accepted number of segments in the path of a URL. Every segment, also an empty one, counts.
#define FL_URL_MAX_PATH_SEGMENT_COUNT 0x100

// Maximum accepted number of parameters in the query of a URL. The empty pieces of the query that
// are skipped do not count.
#define FL_URL_MAX_QUERY_PARAMETER_COUNT 0x100

// Size in bytes of the binary form of the host of a parsed URL, which is large enough for an IPv6
// address.
#define FL_URL_HOST_ADDRESS_SIZE 16

// Largest number of bytes that one byte of a URL becomes in a component of a parsed URL. A byte that
// is percent-encoded becomes a percent sign and two hexadecimal digits.
#define FL_URL_MAX_ENCODED_BYTE_SIZE 3

// Largest number of bytes that the components of a parsed URL hold in addition to the encoded bytes
// of the URL and the base URL: 39 for the longest serialized IP address, which is an IPv6 address, 2
// for the slashes that a path may gain, and 7 for the terminating null characters of the seven
// components.
#define FL_URL_MAX_COMPONENT_OVERHEAD_SIZE 48

// Type of the host of a URL parsed by FlParseUrl.
typedef enum FlUrlHostType
{
	// The URL has no host, because it has no authority, as in "mailto:user@example.org" or
	// "web+demo:/a".
	FL_URL_HOST_TYPE_NONE = 0,

	// The host is empty, as in "file:///etc/hosts", "file://localhost/etc/hosts" and "foo:///a".
	FL_URL_HOST_TYPE_EMPTY = 1,

	// The host is a domain of a URL with a special scheme. It is percent-decoded and its ASCII letters
	// are lowercase.
	FL_URL_HOST_TYPE_DOMAIN = 2,

	// The host is an opaque host of a URL with a scheme that is not special. It is percent-encoded with
	// the C0 control percent-encode set and keeps its letter case.
	FL_URL_HOST_TYPE_OPAQUE = 3,

	// The host is an IPv4 address. The host string is its dotted-decimal form.
	FL_URL_HOST_TYPE_IPV4 = 4,

	// The host is an IPv6 address. The host string is its compressed form in lowercase, without the
	// square brackets that surround it in the URL.
	FL_URL_HOST_TYPE_IPV6 = 5
} FlUrlHostType;

// One segment of the path of a URL parsed by FlParseUrl.
//
// text is the segment with its percent-encoded octets decoded, and textLength is its length in
// bytes, which does not include the null character that terminates it. The decoded segment may hold
// any byte values, null bytes included, so textLength and not the terminating null character marks
// its end.
typedef struct
{
	size_t textLength;
	char* text;
} FlParsedUrlPathSegment;

// One parameter of the query of a URL parsed by FlParseUrl.
//
// name and value are the parts of the parameter before and after its first equals sign, decoded as
// URLSearchParams decodes them: every plus sign is replaced by a space, the percent-encoded octets are
// decoded, and the bytes are decoded as UTF-8 with every invalid sequence replaced by U+FFFD
// REPLACEMENT CHARACTER. nameLength and valueLength are their lengths in bytes, which do not include
// the null characters that terminate them. A parameter without an equals sign has an empty value. The
// name and the value are always valid UTF-8, but they may hold null characters, so the lengths and not
// the terminating null characters mark their ends.
typedef struct
{
	size_t nameLength;
	char* name;
	size_t valueLength;
	char* value;
} FlParsedUrlQueryParameter;

// A URL parsed by FlParseUrl. The function writes this structure at the beginning of the buffer of
// the caller, and everything the structure refers to after it in the same buffer.
//
// scheme, username, password, host, path, query and fragment are the components of the URL in their
// normalized form, each with its length in bytes, which does not include the null character that
// terminates it. scheme, username, password and path are never NULL, and username and password are
// empty strings when the URL has no credentials. host, query and fragment are NULL pointers with a
// length of zero when the URL does not have them, and empty strings when the URL has them but they are
// empty.
//
// hostType tells what kind of host the URL has, and host is NULL exactly when hostType is
// FL_URL_HOST_TYPE_NONE. hostAddress holds the address of an IPv4 or IPv6 host in network byte order,
// in its first 4 or 16 bytes, and is zero otherwise. hasPort is non-zero when the URL has a port that
// is not the default port of its scheme, and port is then its value. port is zero when hasPort is
// zero.
//
// hasOpaquePath is non-zero when the path is opaque, which is the case for a URL whose scheme is not
// special and is not followed by a slash, such as "mailto:user@example.org". An opaque path is not
// split into segments.
//
// pathSegmentTable points to an array of pathSegmentCount path segments, in the order of the path,
// and queryParameterTable points to an array of queryParameterCount query parameters, in the order of
// the query. A table whose count is zero is a NULL pointer.
typedef struct
{
	size_t schemeLength;
	char* scheme;
	size_t usernameLength;
	char* username;
	size_t passwordLength;
	char* password;
	size_t hostLength;
	char* host;
	size_t pathLength;
	char* path;
	size_t queryLength;
	char* query;
	size_t fragmentLength;
	char* fragment;
	size_t pathSegmentCount; // limited to FL_URL_MAX_PATH_SEGMENT_COUNT
	FlParsedUrlPathSegment* pathSegmentTable;
	size_t queryParameterCount; // limited to FL_URL_MAX_QUERY_PARAMETER_COUNT
	FlParsedUrlQueryParameter* queryParameterTable;
	FlUrlHostType hostType;
	uint32_t hasPort;
	uint32_t hasOpaquePath;
	uint16_t port;
	uint8_t hostAddress[FL_URL_HOST_ADDRESS_SIZE];
} FlParsedUrl;

/*
	Size in bytes of a buffer that holds the parsed form of every URL that FlParseUrl accepts. A caller
	that gives the function a buffer of at least this size never receives
	HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), so the buffer can be allocated once at
	initialization.

	The size is an upper bound made of the following parts.
		- The structure, and the tables with room for the largest accepted numbers of segments and
		  parameters.
		- The components. Each component is made from a part of the URL or of the base URL, and those
		  parts do not overlap, so together they are made from at most FL_URL_MAX_LENGTH bytes of the
		  URL and FL_URL_MAX_LENGTH bytes of the base URL. Each of those bytes becomes at most
		  FL_URL_MAX_ENCODED_BYTE_SIZE bytes, and FL_URL_MAX_COMPONENT_OVERHEAD_SIZE covers what the
		  components hold beyond that.
		- The decoded segments, which are made from the segments of the path, which may come from both
		  the URL and the base URL. Decoding never makes a segment longer, so they take at most
		  2 * FL_URL_MAX_LENGTH bytes and one terminating null character for every segment.
		- The decoded parameters, which are made from the query, which comes from either the URL or the
		  base URL. Decoding never makes a parameter longer, because a replacement character replaces a
		  byte that was written as a percent-encoded octet of three bytes, so they take at most
		  FL_URL_MAX_LENGTH bytes and two terminating null characters for every parameter.
*/
#define FL_URL_MAX_PARSED_URL_SIZE (sizeof(FlParsedUrl) + (FL_URL_MAX_PATH_SEGMENT_COUNT * sizeof(FlParsedUrlPathSegment)) + (FL_URL_MAX_QUERY_PARAMETER_COUNT * sizeof(FlParsedUrlQueryParameter)) + (2 * FL_URL_MAX_ENCODED_BYTE_SIZE * FL_URL_MAX_LENGTH) + FL_URL_MAX_COMPONENT_OVERHEAD_SIZE + (2 * FL_URL_MAX_LENGTH) + FL_URL_MAX_PATH_SEGMENT_COUNT + FL_URL_MAX_LENGTH + (2 * FL_URL_MAX_QUERY_PARAMETER_COUNT))

HRESULT FlParseUrl(
	_In_ size_t urlLength,
	_In_reads_opt_(urlLength) _When_(urlLength != 0, _Pre_notnull_) const char* url,
	_In_ size_t baseUrlLength,
	_In_reads_opt_(baseUrlLength) _When_(baseUrlLength != 0, _Pre_notnull_) const char* baseUrl,
	_In_ size_t parsedUrlBufferSize,
	_Out_writes_bytes_to_opt_(parsedUrlBufferSize, *parsedUrlSize) _When_(parsedUrlBufferSize != 0, _Pre_notnull_) FlParsedUrl* parsedUrlBuffer,
	_Out_ size_t* parsedUrlSize);
/*
	Function:
		FlParseUrl

	Description:
		This function parses a UTF-8 encoded URL the way web browsers do, and writes the parsed URL into a
		single buffer of the caller, beginning with a FlParsedUrl structure.

		The URL is parsed by the basic URL parser of the WHATWG URL Standard, the algorithm that browsers
		implement, with the differences that the section "Differences from browsers" below lists. The
		result is what the URL constructor of a browser gives for the same input, as in
		new URL(url, baseUrl). An absolute URL, such as "https://example.org/a?b#c", is parsed on its own.
		A relative URL, such as "/a/b?c", "../d", "?c" or "#c", is resolved against the base URL, and is
		rejected when there is no base URL.

		A server that parses the request target of an HTTP request, which FlHttpParseRequestHeader
		reports in the url member of FlHttpParsedRequest, gives the origin form of the target, such as
		"/a?b", as the URL, and the scheme and the Host header field of the request, such as
		"http://example.org", as the base URL. The absolute form of a target is parsed the same way, and
		the base URL then does not change the result. The target is parsed as a browser parses a link in
		a page, which is not always what a server expects, so a server has to make the checks that the
		section "HTTP servers" below lists. In particular a target that begins with two slashes names
		another host, and the authority form of the target of a CONNECT request must not be passed to
		this function.

		The URL and the base URL are treated as fully untrusted input. The function never reads outside
		the ranges described by urlLength and url and by baseUrlLength and baseUrl, always terminates,
		and never modifies the input. The function allocates no memory and acquires no other run-time
		resource, and it keeps no state between calls, so parsing the same URL always produces the same
		result and any number of URLs may be parsed at the same time.

		The parsed URL is written to parsedUrlBuffer only when the function returns S_OK. When the URL is
		accepted but parsedUrlBufferSize is smaller than the parsed URL, the function returns
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), writes the required size to parsedUrlSize and
		writes nothing to parsedUrlBuffer. The caller can then call the function again with a buffer of
		at least the required size. To determine the required size without writing any output, call the
		function with parsedUrlBufferSize set to 0 and parsedUrlBuffer set to NULL. A buffer of
		FL_URL_MAX_PARSED_URL_SIZE bytes holds every URL that the function accepts. A caller that
		allocates such a buffer when it initializes never receives
		HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) and needs no second call.

	Parsing:
		The following summarizes how the URL is parsed. The WHATWG URL Standard defines every detail.

		Preprocessing:
			All control characters and spaces (U+0000 through U+0020) at the beginning and at the end of
			the URL are removed, and every tab, line feed and carriage return is removed from anywhere in
			the URL, also from the middle of a component or of a percent-encoded octet.

		Scheme:
			A URL that begins with a letter followed by letters, digits, plus signs, hyphens and periods
			and a colon has that scheme, which is converted to lowercase. Any other URL is relative. The
			schemes "ftp", "file", "http", "https", "ws" and "wss" are special, and their default ports
			are 21, none, 80, 443, 80 and 443. A backslash is treated as a slash wherever a slash would
			separate parts of a URL with a special scheme, and any number of slashes and backslashes may
			stand for the two slashes before its host, so "http:example.org", "http:/example.org",
			"http:\\example.org" and "http:///example.org" all have the host "example.org".

		Authority:
			The credentials end at the last commercial at of the authority, and the first colon in them
			separates the username from the password. A URL that has a commercial at but no host after it
			is rejected. The host of a URL with a special scheme other than "file" must not be empty.

		Host:
			A host in square brackets is an IPv6 address, which may hold a double colon and an IPv4
			address in place of its last two groups, and which is rejected when it is not valid. The host
			of a URL whose scheme is not special is otherwise an opaque host, which is rejected when it
			holds a forbidden host code point (a null character, a tab, a line feed, a carriage return, a
			space or one of # / : < > ? @ [ \ ] ^ |) and is percent-encoded otherwise.
			The host of a URL with a special scheme is otherwise percent-decoded and converted to
			lowercase. It is rejected when it then holds a control character, a space, a delete character
			or one of # % / : < > ? @ [ \ ] ^ |. A host whose last label, ignoring one empty label after a
			final period, is a number (decimal digits, or "0x" or "0X" followed by hexadecimal digits) is
			an IPv4 address, in any of the forms that browsers accept: one to four parts, each decimal,
			hexadecimal with a "0x" prefix or octal with a "0" prefix, with the last part filling the
			bytes that the parts before it do not. For example "127.1", "0x7F.1", "2130706433" and
			"0177.0.0.1" are all the address 127.0.0.1. Such a host is rejected when it is not a valid
			IPv4 address. A "file" URL whose host is "localhost" has an empty host.

		Port:
			A port is any number of decimal digits. A port without digits is no port, a port that is the
			default port of the scheme is removed, and a port larger than 65535 or holding anything but
			digits is rejected.

		Path:
			The path is split into segments at every slash, and also at every backslash when the scheme is
			special. A segment "." and a segment ".." are dot segments also when their periods are
			percent-encoded as "%2E" or "%2e". A dot segment "." is removed, and a dot segment ".." is
			removed together with the segment before it. When the scheme is "file", a segment of a letter
			followed by a colon or a vertical line at the beginning of the path is a Windows drive letter.
			Its vertical line is replaced by a colon, and a dot segment ".." does not remove it. The path
			of a URL with a special scheme always has at least one segment, so it is at least "/".
			A URL whose scheme is not special and is not followed by a slash has an opaque path instead,
			which is the rest of the URL up to its query or fragment, kept as it is but percent-encoded.

		Query and fragment:
			The query begins at the first question mark after the path and ends at the first number sign
			after it, and the fragment is the rest of the URL after that number sign.

		Percent-encoding:
			Every component is percent-encoded with the percent-encode set of the WHATWG URL Standard for
			it. Every byte of a UTF-8 sequence and every control character is encoded everywhere.
			Additionally a space, " < > and ` are encoded in the fragment, a space, " # < and > in the
			query, also ' when the scheme is special, the characters of the query and ? ^ ` { } in the
			path, and the characters of the path and / : ; = @ [ \ ] | in the username and the password.
			Percent-encoded octets in the URL are kept as they are, and a percent sign that does not begin
			one is kept as it is.

		Relative URLs:
			A relative URL is resolved against the base URL as browsers resolve it. It takes from the base
			URL the scheme and, unless it gives its own, the authority, then the path, then the query. A
			relative path replaces the last segment of the path of the base URL. A base URL whose path is
			opaque accepts only a relative URL that is a fragment. A URL with a special scheme that is the
			scheme of the base URL is resolved against the base URL also when it has a scheme, so
			"http:g" with the base URL "http://a/b/c/d" is "http://a/b/c/g".

	Differences from browsers:
		- The host of a URL with a special scheme that holds characters other than ASCII after it has
		  been percent-decoded is rejected. Browsers convert such a host to ASCII with the IDNA
		  processing of Unicode Technical Standard #46, which this function does not implement. A host
		  that is already in its ASCII form, such as "xn--r8jz45g.jp", is accepted.
		- A URL or a base URL that is not valid UTF-8 is rejected. A browser holds a URL as a string of
		  Unicode characters, so it never parses a URL that is not valid UTF-8. A valid URL may hold any
		  Unicode character, and every one of them is accepted where browsers accept it.
		- The query is always encoded as UTF-8, as the URL constructor of a browser encodes it, also for
		  a URL that a browser would encode in the character encoding of a document.
		- The limits below apply.
		- Like a browser, the function does not report the validation errors of the WHATWG URL Standard,
		  which are not failures, so a URL that a browser accepts is accepted however it is written.

	HTTP servers:
		A server finds the URL of a request by passing its request target as the URL, and the scheme of
		the connection the request came in on, followed by "://" and the value of the Host field, as the
		base URL. The function resolves the target against the base URL as a browser resolves a link in a
		page of that URL, and it validates neither the target as a request target nor the Host field as a
		host. Warning: a server that uses the parsed URL to decide which host or which file a request is
		for has to check the following itself, or a request can reach a host or a file that the server
		does not mean to serve.
			- A target that begins with two slashes, or with a slash and a backslash, such as
			  "//evil.example/x" or "/\evil.example/x", is not a path but a URL of another host, as in a
			  browser. With the base URL "http://example.org" it is "http://evil.example/x". RFC 9112 makes
			  "//evil.example/x" a valid origin form whose path begins with an empty segment, so such a
			  target can arrive in an ordinary request. A server has to compare the host of the parsed URL
			  with the Host field, or reject such a target before it parses it. The absolute form of a
			  target, such as "http://other.example/x", names its own host too, which takes the place of
			  the Host field as RFC 9112 requires.
			- A target that is in neither the origin form, which begins with a slash, nor the absolute
			  form, which begins with a scheme, such as "x" or "?q", is not a valid request target. It is
			  resolved against the base URL like any relative URL, so its result depends on the Host field.
			  A server has to check the form of the target before it parses it.
			- The asterisk form "*" of the target of an OPTIONS request is not a URL, but it is accepted as
			  a relative path, so with the base URL "http://example.org" it is "http://example.org/*". A
			  server has to recognize it before it parses the target.
			- The authority form of the target of a CONNECT request, such as "example.org:443", is not a
			  URL, and it must not be passed to this function, because it is accepted as a URL whose scheme
			  is "example.org" and whose opaque path is "443".
			- A Host field that holds credentials, such as "user@example.org", gives a parsed URL with a
			  username or a password, which a server has to reject. A Host field that holds a path, a query
			  or a fragment, such as "example.org/admin", is accepted, and the parsed URL of a target in the
			  origin form does not show them, because the target replaces them. A server that requires the
			  Host field to be a host and an optional port, as RFC 9110 does, has to validate it itself. An
			  empty Host field makes the base URL invalid, so the function rejects the URL. A request with
			  more than one Host field, or without one where one is required, has to be rejected by the
			  server, as RFC 9110 and RFC 9112 require.
			- Dot segments are removed from the path, so the segments never climb above its root, but a
			  decoded segment may hold slashes, backslashes and null bytes, such as "../secret.txt" decoded
			  from "..%2Fsecret.txt". A server that maps segments to names, such as the names of files, has
			  to reject such segments, as the section "Path segments" below says.

	Parsed URL:
		On success the buffer begins with a FlParsedUrl structure. Everything the structure refers to,
		directly or through the tables, lies in the same buffer within its first *parsedUrlSize bytes.
		How that data is arranged after the structure is not specified, but every one of those bytes is
		written, padding included, so the bytes of the parsed URL depend on nothing but the URL, the base
		URL and the address of the buffer.

		The parsed URL holds copies of the parts of the URL, and none of its pointers points into url or
		baseUrl, so the caller may reuse or release the input as soon as the function returns. The
		pointers are absolute addresses, so the parsed URL stays valid only as long as the buffer that
		holds it does, and the buffer must not be moved or copied to another address.

		The components are written in the form in which a browser serializes them, which is also the
		form that the properties of the URL objects of browsers give, except that the host of an IPv6
		address is given without square brackets and that every component is given without its
		delimiters. The scheme is lowercase, the username, the password, the path, the query and the
		fragment are percent-encoded, and the host is written as its type describes. Every component is
		followed by a null character that its length does not include.

		Path segments:
			The segments of a path that is not opaque are reported in pathSegmentTable, each with its
			percent-encoded octets decoded on its own, so a slash that was percent-encoded as "%2F" stays
			inside its segment and does not split the path. A plus sign in a segment is not changed. A
			percent sign that does not begin a percent-encoded octet is kept as it is. For example the path
			"/a%2Fb/c" has the segments "a/b" and "c", the path "/" has one empty segment, and the empty
			path of "foo://h" has no segments.
			The dot segments have been removed, so no decoded segment is "." or "..", which makes the
			segments safe to map to a hierarchy such as a file system one by one. A decoded segment may
			still hold slashes, backslashes, null bytes and bytes that are not valid UTF-8, which a caller
			that maps segments to names has to reject itself.

		Query parameters:
			The query is split into parameters as URLSearchParams splits it: at every ampersand, skipping
			the empty pieces, and each parameter at its first equals sign into a name and a value. The
			name and the value are decoded as the description of FlParsedUrlQueryParameter above says, so
			a plus sign that was percent-encoded as "%2B" is a plus sign and not a space. For example
			"?a=1&&b&c=x=y&d+e=%2B" has the parameters a with the value "1", b with an empty value, c with
			the value "x=y", and "d e" with the value "+". A URL without a query and a URL with an empty
			query both have no parameters, and query tells them apart.

	Limits:
		A URL or a base URL longer than FL_URL_MAX_LENGTH bytes, a path that holds more than
		FL_URL_MAX_PATH_SEGMENT_COUNT segments at any point while it is parsed, before later dot segments
		remove some of them, and a query with more than FL_URL_MAX_QUERY_PARAMETER_COUNT parameters are
		rejected. The limits bound the size of the parsed URL by FL_URL_MAX_PARSED_URL_SIZE, so that a
		buffer for it can be allocated once at initialization.

	Parameters:
		urlLength:
			Length in bytes of the URL pointed to by url, which does not include any terminating null
			character.
			May be zero, in which case the URL is the empty string, which is a relative URL that resolves
			to the base URL without its fragment.

		url:
			Pointer to the UTF-8 encoded URL. The URL does not need to be null terminated.
			The URL must not be modified while the function runs.
			May be NULL only when urlLength is zero.

		baseUrlLength:
			Length in bytes of the base URL pointed to by baseUrl, which does not include any terminating
			null character.
			Must be zero when baseUrl is NULL.

		baseUrl:
			Pointer to the UTF-8 encoded base URL that a relative URL is resolved against, or NULL when
			there is no base URL. The base URL does not need to be null terminated, and it is parsed as an
			absolute URL by the same rules as the URL. A base URL that is rejected, which includes the
			empty string and every relative URL, makes the function reject the URL.
			The base URL must not be modified while the function runs.

		parsedUrlBufferSize:
			Size in bytes of the buffer pointed to by parsedUrlBuffer.
			May be zero, to determine the required size of the buffer without writing any output.

		parsedUrlBuffer:
			Pointer to the buffer that receives the parsed URL, beginning with a FlParsedUrl structure, as
			the section "Parsed URL" above describes.
			The buffer must be aligned for a FlParsedUrl structure, which memory returned by malloc is.
			Nothing is written to the buffer unless the function returns S_OK.
			May be NULL only when parsedUrlBufferSize is zero.

		parsedUrlSize:
			Receives a byte count whose meaning depends on the return value.
			On S_OK it receives the number of leading bytes of parsedUrlBuffer that hold the parsed URL.
			On HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) it receives the size in bytes that
			parsedUrlBuffer needs to hold the parsed URL, which is never greater than
			FL_URL_MAX_PARSED_URL_SIZE.
			On HRESULT_FROM_WIN32(ERROR_INVALID_DATA) it receives zero.
			This parameter is always written and must not be NULL.

	Return value:
		Returns HRESULT_FROM_WIN32(ERROR_SUCCESS), which is S_OK, when the URL is accepted and the parsed
		URL has been written to parsedUrlBuffer.
		Returns HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) when the URL is accepted, but
		parsedUrlBufferSize is smaller than the parsed URL. Nothing has been written to parsedUrlBuffer,
		and the required size has been written to parsedUrlSize. A URL that is rejected is reported as
		HRESULT_FROM_WIN32(ERROR_INVALID_DATA) also when the buffer is too small.
		Returns HRESULT_FROM_WIN32(ERROR_INVALID_DATA) when the URL or the base URL is rejected as the
		sections above describe, or exceeds a limit of this function. The same value is also returned in
		the cases of the calling contract, which are not the rejection of a URL: when parsedUrlBuffer is
		not aligned for a FlParsedUrl structure, and when a parameter does not meet the requirements given
		for it above.
*/

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_URL_H
