/*
	Public domain floating-point number string conversion.

	Version history
		version 1.3.0 2026-11-19
			Merged FlDoubleString.h into this file. FlDoubleToString (added
			2026-11-17) and FlStringToDouble (added 2026-11-18) are declared
			only when FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT is defined.
		version 1.2.0 2026-11-15
			Added the precision parameter to FlFloatToString.
		version 1.1.0 2026-11-15
			Added FlStringToFloat.
		version 1.0.0 2026-11-14
			Added FlFloatToString.
		version 0.1.0 2026-11-14
			Initial file skeleton.

	Configuration:

		The 32-bit float functions FlFloatToString and FlStringToFloat are
		always available.

		The 64-bit double functions FlDoubleToString and FlStringToDouble are
		available only when the macro FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT is
		defined. Define it, for example with the compiler option
		/DFL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT or
		-DFL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT, both when compiling
		FlFloatString.c and in every translation unit that includes this header
		and uses the double functions. When it is not defined, the double
		functions and their tables of powers of ten (about 20 KB) are neither
		declared nor compiled. Defining it for the callers but not for
		FlFloatString.c fails at link time, not at run time.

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

#ifndef FL_FLOAT_STRING_H
#define FL_FLOAT_STRING_H

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

#include <stddef.h>
#include "FlSAL.h"

// The maximum length of a string written by FlFloatToString in characters.
// The string is not null terminated, so this is also the required buffer size.
#define FL_FLOAT_STRING_MAX_LENGTH 15

// The value of the precision parameter of FlFloatToString that sets no limit
// on the number of significant digits written. It is the largest number of
// significant digits that the shortest decimal representation of a float can
// have, so every greater value has the same meaning.
#define FL_FLOAT_STRING_UNLIMITED_PRECISION 9

size_t FlFloatToString(_In_ float value, _In_ _In_range_(>, 0) int precision, _Out_writes_to_(FL_FLOAT_STRING_MAX_LENGTH, return) char* buffer);
/*
	Function:
		FlFloatToString

	Description:
		This function converts a 32-bit IEEE 754 binary floating-point number to
		a decimal string with at most the given number of significant digits.

		The function first finds the shortest decimal representation of a
		finite value, which has from one to nine significant digits. It has the
		round trip guarantee: converting it back to a float with a correctly
		rounding string to float conversion gives exactly the original value,
		including the sign of zero. Of all the decimal numbers with this
		property it is the one with the fewest significant digits, and when
		there are several of those, the one that is closest to the exact value
		of the float. A tie between two equally close candidates is resolved to
		the one with the even last digit.

		The precision parameter limits the number of significant digits of the
		number that is written.

			When the shortest decimal representation has at most precision
			significant digits, it is the number that is written. This is
			always the case when precision is
			FL_FLOAT_STRING_UNLIMITED_PRECISION (9) or greater, and the string
			then has the round trip guarantee.

			Otherwise the number that is written is the exact value of the
			float rounded to precision significant digits. The value that is
			rounded is the exact binary value of the float and not its shortest
			decimal representation, so the result is the decimal number of
			precision significant digits that is nearest to the float. When the
			exact value is halfway between two such numbers, it is rounded to
			the one whose last digit is even. For example, with a precision of
			one the float 2.5 is written as "2" and the float 3.5 as "4", and
			the float nearest to 0.35, whose exact value is slightly less than
			0.35, is written as "0.3".

			Zeros at the end of the rounded number are not significant digits
			and they are not written, so the string can have fewer significant
			digits than precision. For example, with a precision of three the
			float 1.0000001 is written as "1". Rounding up can carry to the
			next power of ten: with a precision of three the float 9999999 is
			written as "1e+07".

			A string that has fewer significant digits than the shortest
			decimal representation does not have the round trip guarantee.

		The string consists of ASCII characters only, so it is valid UTF-8.
		The string is not null terminated.

		The format of the string depends on the value as follows.

			Negative values, including negative zero and negative infinity,
			begin with the character '-'. No sign character is written for
			other values.

			Zero is written as "0" and negative zero as "-0".

			Positive infinity is written as "inf" and negative infinity as
			"-inf".

			Every NaN is written as "nan". The sign and the payload of the NaN
			are ignored, so the result does not depend on how the NaN was
			produced.

			The precision has no effect on how zeros, infinities and NaNs are
			written.

			For all other values the number that is written, as described
			above, has the significant digits d1 d2 ... dn (n is from 1 to 9
			and not greater than precision, d1 is not zero and dn is not zero)
			and the decimal exponent e of the first digit, so that the number
			is d1.d2...dn * 10^e.

			When e is from 0 to 6 the value is written in fixed notation with
			e + 1 digits before the decimal point, for example "1", "43210",
			"43210.1" and "1234567.9". When there are fewer than e + 1
			significant digits, the remaining digits before the decimal point
			are zeros. The decimal point is written only when at least one
			digit follows it.

			When e is from -4 to -1 the value is written in fixed notation as
			"0." followed by -e - 1 zeros and the significant digits, for
			example "0.1", "0.0625" and "0.0001".

			Otherwise the value is written in scientific notation as the first
			digit, a decimal point and the remaining digits when n is greater
			than one, the character 'e', the sign of the exponent ('+' or '-')
			and exactly two exponent digits, for example "1e+07", "1e-05",
			"3.4028235e+38" and "1e-45".

		The function does not use the locale. The decimal point is always the
		character '.'.

		The function does not allocate memory, does not read or modify any
		global state and is reentrant. The function can not fail.

	Parameters:
		value:
			The number to be converted. Every value of a float is valid input,
			including subnormal numbers, zeros, infinities and NaNs.

		precision:
			The maximum number of significant digits written. The value must be
			greater than zero. FL_FLOAT_STRING_UNLIMITED_PRECISION (9) and
			every greater value set no limit on the number of digits.
			Passing a value that is not greater than zero is a programming
			error. It is caught by an assertion when assertions are enabled.
			When they are not, the value is handled as a precision of one.

		buffer:
			Pointer to a buffer that receives the string. The buffer must be at
			least FL_FLOAT_STRING_MAX_LENGTH (15) characters long.
			The function may modify all FL_FLOAT_STRING_MAX_LENGTH characters of
			the buffer. The contents of the characters after the returned length
			are unspecified when the function returns. The function never
			writes beyond the first FL_FLOAT_STRING_MAX_LENGTH characters.

	Return value:
		Returns the length of the string written to the buffer in characters.
		The returned length is never zero and never greater than
		FL_FLOAT_STRING_MAX_LENGTH (15).
*/

float FlStringToFloat(_In_ size_t length, _In_reads_(length) const char* string);
/*
	Function:
		FlStringToFloat

	Description:
		This function converts a decimal string to the nearest 32-bit IEEE 754
		binary floating-point number.

		The whole string must be a number. No characters are skipped before
		the number and none are accepted after it. The string is not required
		to be null terminated and a null character in it is not a terminator,
		it is a character that is not part of any number.

		The accepted strings are the following, where a digit is one of the
		ASCII characters '0' to '9'.

			number   = [ "+" | "-" ] ( decimal | infinity )
			decimal  = mantissa [ exponent ]
			mantissa = digits [ "." [ digits ] ] | "." digits
			exponent = ( "e" | "E" ) [ "+" | "-" ] digits
			digits   = digit { digit }
			infinity = "inf" | "infinity"

			The letters of infinity are accepted in upper case and in lower
			case in any combination, for example "inf", "INF" and "Infinity".

			A mantissa has at least one digit, so "1", "1.", ".5", "0001.50"
			and "1.e3" are numbers, but "." is not. An exponent has at least
			one digit, so "1e5", "1E+5" and "1e-05" are numbers, but "1e" and
			"1e+" are not. There is no limit on the number of digits in the
			mantissa or in the exponent.

		Every string written by FlFloatToString is accepted. For a value that
		is not a NaN, converting the string written by FlFloatToString with the
		precision FL_FLOAT_STRING_UNLIMITED_PRECISION gives back exactly the
		original value, including the sign of zero.

		The value of a decimal is the mantissa multiplied by ten to the power
		of the exponent. The function returns the float that is nearest to
		this exact value, using all the digits of the string however many
		there are. When the exact value is halfway between two adjacent
		floats, the function returns the one of them whose significand is even
		(round to nearest, ties to even, the default rounding of IEEE 754).
		The rounding is done once on the exact value and it never depends on
		the floating-point rounding mode of the calling thread.

		The result for values outside the range of a float follows from this
		rounding as follows.

			A value whose magnitude is at least 2^128 - 2^103
			(340282356779733661637539395458142568448), which is halfway
			between the largest finite float and 2^128, is converted to
			infinity. For example "1e39" gives positive infinity and "-1e39"
			gives negative infinity.

			A value whose magnitude is at most 2^-150 (about 7.006e-46), which
			is half of the smallest positive float, is converted to zero. For
			example "1e-46" gives zero. Values between this limit and the
			smallest positive normal float are converted to subnormal floats.

			The sign of the string is kept in every case, so "-0", "-0.0" and
			"-1e-46" give negative zero.

		When the string is not a number, the function returns NaN. This
		includes the empty string, strings with white space or other
		characters before, after or inside the number, strings in other
		notations such as hexadecimal ("0x10"), and the string "nan" in any
		letter case with or without a sign. The NaN returned is always the
		same positive quiet NaN with the bits 0x7FC00000, whatever the string
		is. Because every decimal and infinity string gives a value that is
		not a NaN, a returned NaN always means that the string was not a
		number. The function can not be used to tell the string "nan" apart
		from other strings that are not numbers.

		The function does not use the locale. The decimal point is always the
		character '.' and no digit grouping characters are accepted. Only
		ASCII characters are part of a number, so a UTF-8 string with any
		other character is not a number.

		The function does not allocate memory, does not read or modify any
		global state, does not perform floating-point arithmetic and is
		reentrant. The function can not fail. It never reads characters beyond
		the given length. The execution time is linear in the length of the
		string.

	Parameters:
		length:
			The length of the string in characters, not including any
			terminating null character. When the length is zero the function
			returns NaN and does not use the string parameter.

		string:
			Pointer to the characters of the string to be converted. The
			string does not need to be null terminated. When length is not
			zero, this parameter must point to at least length readable
			characters. The function does not modify the string.

	Return value:
		Returns the float nearest to the value of the string when the string
		is a number, which is a finite value, positive infinity or negative
		infinity and never a NaN. Returns the quiet NaN with the bits
		0x7FC00000 when the string is not a number.
*/

// The double precision functions are declared only when
// FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT is defined. FlFloatString.c must be
// compiled with the same definition. See Configuration at the beginning of
// this file.
#ifdef FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT

// The maximum length of a string written by FlDoubleToString in characters.
// The string is not null terminated, so this is also the required buffer size.
#define FL_DOUBLE_STRING_MAX_LENGTH 24

// The value of the precision parameter of FlDoubleToString that sets no limit
// on the number of significant digits written. It is the largest number of
// significant digits that the shortest decimal representation of a double
// can have, so every greater value has the same meaning.
#define FL_DOUBLE_STRING_UNLIMITED_PRECISION 17

size_t FlDoubleToString(_In_ double value, _In_ _In_range_(>, 0) int precision, _Out_writes_to_(FL_DOUBLE_STRING_MAX_LENGTH, return) char* buffer);
/*
	Function:
		FlDoubleToString

	Description:
		This function converts a 64-bit IEEE 754 binary floating-point number
		(double) to a decimal string with at most the given number of
		significant digits.

		The function first finds the shortest decimal representation of a
		finite value, which has from one to seventeen significant digits. It
		has the round trip guarantee: converting it back to a double with a
		correctly rounding string to double conversion gives exactly the
		original value, including the sign of zero. Of all the decimal numbers
		with this property it is the one with the fewest significant digits,
		and when there are several of those, the one that is closest to the
		exact value of the double. A tie between two equally close candidates
		is resolved to the one with the even last digit.

		The precision parameter limits the number of significant digits of the
		number that is written.

			When the shortest decimal representation has at most precision
			significant digits, it is the number that is written. This is
			always the case when precision is
			FL_DOUBLE_STRING_UNLIMITED_PRECISION (17) or greater, and the
			string then has the round trip guarantee.

			Otherwise the number that is written is the exact value of the
			double rounded to precision significant digits. The value that is
			rounded is the exact binary value of the double and not its
			shortest decimal representation, so the result is the decimal
			number of precision significant digits that is nearest to the
			double. When the exact value is halfway between two such numbers,
			it is rounded to the one whose last digit is even. For example,
			with a precision of one the double 2.5 is written as "2" and the
			double 3.5 as "4", and the double nearest to 0.35, whose exact
			value is slightly less than 0.35, is written as "0.3".

			Zeros at the end of the rounded number are not significant digits
			and they are not written, so the string can have fewer significant
			digits than precision. For example, with a precision of three the
			double 1.0000000000000002 is written as "1". Rounding up can carry
			to the next power of ten: with a precision of three the double
			9999999999999998 is written as "1e+16".

			A string that has fewer significant digits than the shortest
			decimal representation does not have the round trip guarantee.

		The string consists of ASCII characters only, so it is valid UTF-8.
		The string is not null terminated.

		The format of the string depends on the value as follows.

			Negative values, including negative zero and negative infinity,
			begin with the character '-'. No sign character is written for
			other values.

			Zero is written as "0" and negative zero as "-0".

			Positive infinity is written as "inf" and negative infinity as
			"-inf".

			Every NaN is written as "nan". The sign and the payload of the NaN
			are ignored, so the result does not depend on how the NaN was
			produced.

			The precision has no effect on how zeros, infinities and NaNs are
			written.

			For all other values the number that is written, as described
			above, has the significant digits d1 d2 ... dn (n is from 1 to 17
			and not greater than precision, d1 is not zero and dn is not zero)
			and the decimal exponent e of the first digit, so that the number
			is d1.d2...dn * 10^e.

			When e is from 0 to 15 the value is written in fixed notation with
			e + 1 digits before the decimal point, for example "1", "43210",
			"43210.1", "9007199254740992" and "1000000000000000.1". When there
			are fewer than e + 1 significant digits, the remaining digits
			before the decimal point are zeros. The decimal point is written
			only when at least one digit follows it.

			When e is from -4 to -1 the value is written in fixed notation as
			"0." followed by -e - 1 zeros and the significant digits, for
			example "0.1", "0.0625" and "0.0001".

			Otherwise the value is written in scientific notation as the first
			digit, a decimal point and the remaining digits when n is greater
			than one, the character 'e', the sign of the exponent ('+' or '-')
			and the exponent digits. The exponent is written with exactly two
			digits when its magnitude is less than 100 and with exactly three
			digits otherwise, for example "1e+16", "1e-05", "1e+100",
			"1.7976931348623157e+308" and "5e-324".

		The function does not use the locale. The decimal point is always the
		character '.'.

		The function does not allocate memory, does not read or modify any
		global state and is reentrant. The function can not fail.

	Parameters:
		value:
			The number to be converted. Every value of a double is valid
			input, including subnormal numbers, zeros, infinities and NaNs.

		precision:
			The maximum number of significant digits written. The value must be
			greater than zero. FL_DOUBLE_STRING_UNLIMITED_PRECISION (17) and
			every greater value set no limit on the number of digits.
			Passing a value that is not greater than zero is a programming
			error. It is caught by an assertion when assertions are enabled.
			When they are not, the value is handled as a precision of one.

		buffer:
			Pointer to a buffer that receives the string. The buffer must be at
			least FL_DOUBLE_STRING_MAX_LENGTH (24) characters long.
			The function may modify all FL_DOUBLE_STRING_MAX_LENGTH characters
			of the buffer. The contents of the characters after the returned
			length are unspecified when the function returns. The function
			never writes beyond the first FL_DOUBLE_STRING_MAX_LENGTH
			characters.

	Return value:
		Returns the length of the string written to the buffer in characters.
		The returned length is never zero and never greater than
		FL_DOUBLE_STRING_MAX_LENGTH (24).
*/

double FlStringToDouble(_In_ size_t length, _In_reads_(length) const char* string);
/*
	Function:
		FlStringToDouble

	Description:
		This function converts a decimal string to the nearest 64-bit IEEE 754
		binary floating-point number (double).

		The whole string must be a number. No characters are skipped before
		the number and none are accepted after it. The string is not required
		to be null terminated and a null character in it is not a terminator,
		it is a character that is not part of any number.

		The accepted strings are the following, where a digit is one of the
		ASCII characters '0' to '9'.

			number   = [ "+" | "-" ] ( decimal | infinity )
			decimal  = mantissa [ exponent ]
			mantissa = digits [ "." [ digits ] ] | "." digits
			exponent = ( "e" | "E" ) [ "+" | "-" ] digits
			digits   = digit { digit }
			infinity = "inf" | "infinity"

			The letters of infinity are accepted in upper case and in lower
			case in any combination, for example "inf", "INF" and "Infinity".

			A mantissa has at least one digit, so "1", "1.", ".5", "0001.50"
			and "1.e3" are numbers, but "." is not. An exponent has at least
			one digit, so "1e5", "1E+5" and "1e-05" are numbers, but "1e" and
			"1e+" are not. There is no limit on the number of digits in the
			mantissa or in the exponent.

		Every string written by FlDoubleToString is accepted. For a value that
		is not a NaN, converting the string written by FlDoubleToString with
		the precision FL_DOUBLE_STRING_UNLIMITED_PRECISION gives back exactly
		the original value, including the sign of zero.

		The value of a decimal is the mantissa multiplied by ten to the power
		of the exponent. The function returns the double that is nearest to
		this exact value, using all the digits of the string however many
		there are. When the exact value is halfway between two adjacent
		doubles, the function returns the one of them whose significand is
		even (round to nearest, ties to even, the default rounding of IEEE
		754). The rounding is done once on the exact value and it never
		depends on the floating-point rounding mode of the calling thread.

		The result for values outside the range of a double follows from this
		rounding as follows.

			A value whose magnitude is at least 2^1024 - 2^970 (about
			1.7976931348623158e+308), which is halfway between the largest
			finite double and 2^1024, is converted to infinity. For example
			"1e309" gives positive infinity and "-1e309" gives negative
			infinity.

			A value whose magnitude is at most 2^-1075 (about
			2.4703282292062327e-324), which is half of the smallest positive
			double, is converted to zero. For example "1e-325" gives zero.
			Values between this limit and the smallest positive normal double
			are converted to subnormal doubles.

			The sign of the string is kept in every case, so "-0", "-0.0" and
			"-1e-325" give negative zero.

		When the string is not a number, the function returns NaN. This
		includes the empty string, strings with white space or other
		characters before, after or inside the number, strings in other
		notations such as hexadecimal ("0x10"), and the string "nan" in any
		letter case with or without a sign. The NaN returned is always the
		same positive quiet NaN with the bits 0x7FF8000000000000, whatever the
		string is. Because every decimal and infinity string gives a value
		that is not a NaN, a returned NaN always means that the string was not
		a number. The function can not be used to tell the string "nan" apart
		from other strings that are not numbers.

		The function does not use the locale. The decimal point is always the
		character '.' and no digit grouping characters are accepted. Only
		ASCII characters are part of a number, so a UTF-8 string with any
		other character is not a number.

		The function does not allocate memory, does not read or modify any
		global state, does not perform floating-point arithmetic and is
		reentrant. The function can not fail. It never reads characters beyond
		the given length. The execution time is linear in the length of the
		string.

	Parameters:
		length:
			The length of the string in characters, not including any
			terminating null character. When the length is zero the function
			returns NaN and does not use the string parameter.

		string:
			Pointer to the characters of the string to be converted. The
			string does not need to be null terminated. When length is not
			zero, this parameter must point to at least length readable
			characters. The function does not modify the string.

	Return value:
		Returns the double nearest to the value of the string when the string
		is a number, which is a finite value, positive infinity or negative
		infinity and never a NaN. Returns the quiet NaN with the bits
		0x7FF8000000000000 when the string is not a number.
*/

#endif // FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT

#ifdef __cplusplus
}
#endif // __cplusplus

#endif // FL_FLOAT_STRING_H
