/*
	Foundation Library FlFloatString unit tests.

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

		Unit tests for FlFloatToString.

		The tests consist of known values with their expected strings and of
		property checks that do not depend on a second implementation of the
		conversion algorithm. For a finite nonzero float the property checks
		verify the following from the string alone.

			Contract: the returned length is from 1 to FL_FLOAT_STRING_MAX_LENGTH,
			nothing is written beyond FL_FLOAT_STRING_MAX_LENGTH characters and the
			string does not depend on the previous contents of the buffer.

			Grammar: the string is one of the three documented notations, has no
			redundant characters and uses the notation that the decimal exponent
			requires.

			Round trip: strtof of the string gives back the same bits.

			Shortest: neither of the two decimals with one digit less that
			surround the string converts back to the same float.

			Closest: the digits are the exact decimal expansion of the float
			rounded half to even to the same number of digits. The exact
			expansion is printed with enough digits that no rounding takes place
			in printing. When that rounded decimal does not convert back to the
			float, which happens for floats whose neighbours are not equally
			distant, the string must be the decimal on the other side of the
			exact value.

		The tests above convert without a limit on the number of digits. The
		tests of the precision parameter consist of known values, whose
		expected strings were computed from the exact value of the float with
		big number arithmetic outside of this library, and of the following
		property checks.

			Unlimited: a float whose shortest string has at most precision
			significant digits is written as that string, and so is every
			zero, infinity and NaN.

			Rounded: any other float is written as a string that follows the
			grammar, has at most precision significant digits and is the
			exact decimal expansion of the float, printed as above, rounded
			half to even to precision digits with the zeros at its end
			removed.

		The tests of the decimal precision that the C standard requires of
		float verify the two guarantees that <float.h> describes, with
		strtof as the conversion from decimal to float.

			FLT_DIG: a decimal of at most FLT_DIG significant digits in the
			range of normalized floats converts to a float that is written as
			the same decimal with every precision that is not less than the
			number of digits of the decimal. This is verified for decimals of
			every decimal exponent of the range and for the strings written
			with a precision of at most FLT_DIG.

			FLT_DECIMAL_DIG: the string written with FLT_DECIMAL_DIG digits,
			or with DECIMAL_DIG of C99, gives back the same float. With a
			precision p the string gives back the float exactly when p is not
			less than the number of digits of the shortest string, so one
			digit less than FLT_DECIMAL_DIG is not enough for every float.

		Unit tests for FlStringToFloat.

		The results are compared as bit patterns, so the sign of zero and the
		exact NaN returned are verified too. The expected results come from
		four independent sources.

			Known values: strings with the bits of the float they must give.
			Where the string is also valid input for strtof, strtof must agree
			with the expected bits, which guards the test data itself.

			Midpoints: the exact decimal expansion of the value halfway between
			two adjacent floats is printed from a double, which holds it
			exactly. That string must give the float with the even significand,
			the same digits made slightly greater must give the upper float and
			made slightly smaller the lower float. These strings have up to 113
			significant digits and need no second implementation to verify.

			Round trip: the string written by FlFloatToString or by printf with
			enough digits must give back the float it was written from.

			Random decimals: strtof must give the same float.

		The tests of the decimal precision that the C standard requires of
		float verify for FlStringToFloat what the standard requires of a
		conversion from decimal to float. Their expected results are computed
		from exact decimal expansions instead of strtof, which the standard
		does not require to round correctly.

			FLT_DIG: a decimal of at most FLT_DIG significant digits in the
			range of normalized floats converts to a float whose exact value
			rounded to the same number of digits is the decimal again.

			FLT_DECIMAL_DIG: the exact value of every float rounded to
			FLT_DECIMAL_DIG significant digits, or to DECIMAL_DIG digits of
			C99, converts back to the same float. Rounded to one digit less it
			converts to the float nearest to it, which is not always the same
			float.

			DECIMAL_DIG: a decimal of at most DECIMAL_DIG significant digits
			converts to the float nearest to it, and a decimal halfway between
			two floats to the one with the even significand. This is verified
			for the decimals of every number of digits up to a few more than
			DECIMAL_DIG next to the midpoints between floats, whose results
			are compared with the exact midpoints around them.

			<float.h>: the decimal values of FLT_MAX, FLT_MIN, FLT_EPSILON and
			FLT_TRUE_MIN give the floats of the macros, 10^FLT_MIN_10_EXP and
			10^FLT_MAX_10_EXP are in the range of float and the powers of ten
			just outside it are not, and every integer of at most FLT_MANT_DIG
			bits converts exactly.

		Every conversion is also repeated with the string followed by
		characters that would change the result if they were read, and on
		Windows strings are converted from the very end of a page that is
		followed by a page without access.

		Unit tests for FlDoubleToString and FlStringToDouble.

		When FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT is defined, this file also
		contains the unit tests of the double precision functions. They are
		run by FlDoubleStringUtRun as a category of their own and are
		described at the beginning of the double precision part at the end of
		this file.
*/

#include "FlUt.h"
#include "../include/FlFloatString.h"
#include <fenv.h>
#include <float.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
// The length contract tests of FlStringToFloat and FlStringToDouble place strings next to a page
// that can not be accessed, which they get from the virtual memory functions of the operating system.
#include <Windows.h>
#endif // _WIN32

// Size of the buffers given to FlFloatToString. The part after
// FL_FLOAT_STRING_MAX_LENGTH characters is used for detecting overruns.
#define FL_FLOAT_STRING_UT_BUFFER_SIZE 32
#define FL_FLOAT_STRING_UT_TEXT_SIZE (FL_FLOAT_STRING_MAX_LENGTH + 1)
#define FL_FLOAT_STRING_UT_FIRST_GUARD ((char)0x5A)
#define FL_FLOAT_STRING_UT_SECOND_GUARD ((char)0xA5)

#define FL_FLOAT_STRING_UT_SIGN_BIT 0x80000000u
#define FL_FLOAT_STRING_UT_EXPONENT_MASK 0x7F800000u
#define FL_FLOAT_STRING_UT_SIGNIFICAND_MASK 0x007FFFFFu
#define FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT 23
#define FL_FLOAT_STRING_UT_SIGN_SHIFT 31
#define FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT 254u

#define FL_FLOAT_STRING_UT_DECIMAL_BASE 10
#define FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT 9
#define FL_FLOAT_STRING_UT_MIN_FIXED_EXPONENT (-4)
#define FL_FLOAT_STRING_UT_MAX_FIXED_EXPONENT 6
#define FL_FLOAT_STRING_UT_EXPONENT_PART_LENGTH 4

// The exact decimal expansion of a float has at most 112 significant digits.
#define FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT 120
#define FL_FLOAT_STRING_UT_EXACT_TEXT_SIZE 160
#define FL_FLOAT_STRING_UT_CANDIDATE_TEXT_SIZE 32

// Results of FlFloatStringUtVerify.
#define FL_FLOAT_STRING_UT_RESULT_OK 0
#define FL_FLOAT_STRING_UT_RESULT_CONTRACT 1
#define FL_FLOAT_STRING_UT_RESULT_GRAMMAR 2
#define FL_FLOAT_STRING_UT_RESULT_SIGN 3
#define FL_FLOAT_STRING_UT_RESULT_ROUND_TRIP 4
#define FL_FLOAT_STRING_UT_RESULT_NOT_SHORTEST 5
#define FL_FLOAT_STRING_UT_RESULT_EXPANSION 6
#define FL_FLOAT_STRING_UT_RESULT_NOT_CLOSEST 7
#define FL_FLOAT_STRING_UT_RESULT_SPECIAL 8

#define FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES 5

// Number of pseudo-random significands verified for each exponent in the random property test.
#define FL_FLOAT_STRING_UT_RANDOM_SIGNIFICANDS_PER_EXPONENT 160
#define FL_FLOAT_STRING_UT_RANDOM_SEED 0x9E3779B9u
// Distance between the bit patterns verified in the round trip sweep. The
// stride is a prime number, so the sweep visits every exponent and does not
// repeat the same significand bits.
#define FL_FLOAT_STRING_UT_SWEEP_STRIDE 16411u
#define FL_FLOAT_STRING_UT_BIT_PATTERN_COUNT 0x100000000ull
// Number of consecutive floats scanned for a string of the maximum length.
#define FL_FLOAT_STRING_UT_MAX_LENGTH_SCAN_COUNT 100000u
// The bit patterns of the floats 0.0001, 1000 and 1e+15. The floats that
// follow each of them are closer to each other than decimals of eight digits,
// so many of them need nine digits.
#define FL_FLOAT_STRING_UT_ONE_TEN_THOUSANDTH_BITS 0x38D1B717u
#define FL_FLOAT_STRING_UT_ONE_THOUSAND_BITS 0x447A0000u
#define FL_FLOAT_STRING_UT_TEN_TO_POWER_15_BITS 0x58635FA9u
// Number of consecutive floats verified in each range of FlFloatStringUtNineDigitRanges
// and the number of those ranges.
#define FL_FLOAT_STRING_UT_NINE_DIGIT_RANGE_COUNT 2000u
#define FL_FLOAT_STRING_UT_NINE_DIGIT_RANGES 4
// Number of floats verified for each power of two: the power of two and both of its neighbours.
#define FL_FLOAT_STRING_UT_FLOATS_PER_POWER_OF_TWO 3
// Number of the smallest and of the largest subnormal floats that are all verified.
#define FL_FLOAT_STRING_UT_SUBNORMAL_RANGE_COUNT 1000u
// Shift counts of the xorshift pseudo-random number generator.
#define FL_FLOAT_STRING_UT_RANDOM_FIRST_SHIFT 13
#define FL_FLOAT_STRING_UT_RANDOM_SECOND_SHIFT 17
#define FL_FLOAT_STRING_UT_RANDOM_THIRD_SHIFT 5

// The significant digits of a string written by FlFloatToString. The value
// is digits[0].digits[1]...digits[digitCount - 1] * 10^exponent.
typedef struct
{
	int isNegative;
	int digitCount;
	int exponent;
	char digits[FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT];
} FlFloatStringUtDecimal;

typedef struct
{
	uint32_t bits;
	const char* expected;
} FlFloatStringUtKnownBits;

typedef struct
{
	float value;
	const char* expected;
} FlFloatStringUtKnownValue;

typedef struct
{
	const char* text;
	int isValid;
	int digitCount;
	int exponent;
	const char* digits;
} FlFloatStringUtGrammarSample;

// Returns the float that has the given bit pattern.
static float FlFloatStringUtFromBits(uint32_t bits)
{
	float value;
	memcpy(&value, &bits, sizeof(value));
	return value;
}

// Returns the bit pattern of the float.
static uint32_t FlFloatStringUtToBits(float value)
{
	uint32_t bits;
	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

// Converts the float with the given bits to a null terminated string and
// verifies the buffer contract of FlFloatToString. The conversion is done
// twice to buffers with different contents. Returns the length of the string
// or zero when the contract was violated.
static size_t FlFloatStringUtConvert(uint32_t bits, _Out_writes_z_(FL_FLOAT_STRING_UT_TEXT_SIZE) char* text)
{
	char firstBuffer[FL_FLOAT_STRING_UT_BUFFER_SIZE];
	char secondBuffer[FL_FLOAT_STRING_UT_BUFFER_SIZE];
	memset(firstBuffer, FL_FLOAT_STRING_UT_FIRST_GUARD, sizeof(firstBuffer));
	memset(secondBuffer, FL_FLOAT_STRING_UT_SECOND_GUARD, sizeof(secondBuffer));
	float value = FlFloatStringUtFromBits(bits);
	size_t firstLength = FlFloatToString(value, FL_FLOAT_STRING_UNLIMITED_PRECISION, firstBuffer);
	size_t secondLength = FlFloatToString(value, FL_FLOAT_STRING_UNLIMITED_PRECISION, secondBuffer);
	text[0] = 0;
	if (firstLength == 0 || firstLength > FL_FLOAT_STRING_MAX_LENGTH || secondLength != firstLength)
	{
		return 0;
	}
	if (memcmp(firstBuffer, secondBuffer, firstLength) != 0)
	{
		return 0;
	}
	for (size_t i = FL_FLOAT_STRING_MAX_LENGTH; i < FL_FLOAT_STRING_UT_BUFFER_SIZE; i++)
	{
		if (firstBuffer[i] != FL_FLOAT_STRING_UT_FIRST_GUARD || secondBuffer[i] != FL_FLOAT_STRING_UT_SECOND_GUARD)
		{
			return 0;
		}
	}
	memcpy(text, firstBuffer, firstLength);
	text[firstLength] = 0;
	return firstLength;
}

// Returns nonzero when the character is a decimal digit. The C library
// classification functions are not used, because they depend on the locale.
static int FlFloatStringUtIsDigit(char character)
{
	return character >= '0' && character <= '9';
}

// Parses a string written by FlFloatToString for a finite nonzero float and
// verifies that it follows the documented grammar exactly. Returns nonzero
// when the string is well formed.
static int FlFloatStringUtParse(size_t length, _In_reads_(length) const char* text, _Out_ FlFloatStringUtDecimal* decimal)
{
	memset(decimal, 0, sizeof(*decimal));
	size_t begin = 0;
	if (length != 0 && text[0] == '-')
	{
		decimal->isNegative = 1;
		begin = 1;
	}

	// Locate the decimal point and the exponent and reject all unexpected characters.
	size_t exponentPosition = length;
	size_t pointPosition = length;
	for (size_t i = begin; i < length; i++)
	{
		char character = text[i];
		if (character == 'e')
		{
			if (exponentPosition != length)
			{
				return 0;
			}
			exponentPosition = i;
		}
		else if (character == '.')
		{
			if (pointPosition != length || exponentPosition != length)
			{
				return 0;
			}
			pointPosition = i;
		}
		else if (character == '+' || character == '-')
		{
			if (exponentPosition == length || i != exponentPosition + 1)
			{
				return 0;
			}
		}
		else if (!FlFloatStringUtIsDigit(character))
		{
			return 0;
		}
	}

	size_t mantissaEnd = exponentPosition;
	int hasPoint = pointPosition != length;
	if (!hasPoint)
	{
		pointPosition = mantissaEnd;
	}
	size_t integerLength = pointPosition - begin;
	size_t fractionLength = hasPoint ? (mantissaEnd - pointPosition - 1) : 0;
	const char* integerDigits = text + begin;
	const char* fractionDigits = text + pointPosition + 1;
	if (integerLength == 0)
	{
		return 0;
	}
	if (hasPoint && (fractionLength == 0 || text[mantissaEnd - 1] == '0'))
	{
		// A decimal point must be followed by digits and the last of them must not be zero.
		return 0;
	}

	if (exponentPosition != length)
	{
		// Scientific notation.
		if (integerLength != 1 || integerDigits[0] == '0')
		{
			return 0;
		}
		if (length - exponentPosition != FL_FLOAT_STRING_UT_EXPONENT_PART_LENGTH)
		{
			return 0;
		}
		char exponentSign = text[exponentPosition + 1];
		char exponentTens = text[exponentPosition + 2];
		char exponentOnes = text[exponentPosition + 3];
		if ((exponentSign != '+' && exponentSign != '-') || !FlFloatStringUtIsDigit(exponentTens) || !FlFloatStringUtIsDigit(exponentOnes))
		{
			return 0;
		}
		int exponent = (exponentTens - '0') * FL_FLOAT_STRING_UT_DECIMAL_BASE + (exponentOnes - '0');
		if (exponentSign == '-')
		{
			exponent = -exponent;
		}
		if (exponent >= FL_FLOAT_STRING_UT_MIN_FIXED_EXPONENT && exponent <= FL_FLOAT_STRING_UT_MAX_FIXED_EXPONENT)
		{
			// The value should have been written in fixed notation.
			return 0;
		}
		if (1 + fractionLength > FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT)
		{
			return 0;
		}
		decimal->digits[0] = integerDigits[0];
		memcpy(decimal->digits + 1, fractionDigits, fractionLength);
		decimal->digitCount = (int)(1 + fractionLength);
		decimal->exponent = exponent;
		return 1;
	}

	if (integerLength == 1 && integerDigits[0] == '0')
	{
		// Fixed notation with a zero before the decimal point.
		if (!hasPoint)
		{
			return 0;
		}
		size_t zeroCount = 0;
		while (zeroCount < fractionLength && fractionDigits[zeroCount] == '0')
		{
			zeroCount++;
		}
		if (zeroCount == fractionLength || zeroCount + 1 > (size_t)(-FL_FLOAT_STRING_UT_MIN_FIXED_EXPONENT))
		{
			return 0;
		}
		if (fractionLength - zeroCount > FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT)
		{
			return 0;
		}
		memcpy(decimal->digits, fractionDigits + zeroCount, fractionLength - zeroCount);
		decimal->digitCount = (int)(fractionLength - zeroCount);
		decimal->exponent = -(int)(zeroCount + 1);
		return 1;
	}

	// Fixed notation with a nonzero integer part.
	if (integerDigits[0] == '0' || integerLength > (size_t)(FL_FLOAT_STRING_UT_MAX_FIXED_EXPONENT + 1))
	{
		return 0;
	}
	if (integerLength + fractionLength > FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT)
	{
		return 0;
	}
	memcpy(decimal->digits, integerDigits, integerLength);
	memcpy(decimal->digits + integerLength, fractionDigits, fractionLength);
	decimal->digitCount = (int)(integerLength + fractionLength);
	decimal->exponent = (int)integerLength - 1;
	if (!hasPoint)
	{
		// The zeros at the end of an integer are not significant digits.
		while (decimal->digitCount > 1 && decimal->digits[decimal->digitCount - 1] == '0')
		{
			decimal->digitCount--;
		}
	}
	return 1;
}

// Adds one unit in the last place to a decimal number of digitCount digits.
static void FlFloatStringUtIncrement(int digitCount, _Inout_updates_(digitCount) char* digits, _Inout_ int* exponent)
{
	int index = digitCount - 1;
	while (index >= 0 && digits[index] == '9')
	{
		digits[index] = '0';
		index--;
	}
	if (index >= 0)
	{
		digits[index]++;
	}
	else
	{
		// All digits were nines, so the result is a one followed by zeros with a greater exponent.
		digits[0] = '1';
		(*exponent)++;
	}
}

// Converts the decimal number digits[0].digits[1]... * 10^exponent to a float
// with strtof and returns the bits of the float. The test program never
// changes the locale, so strtof uses the "C" locale that every C program
// starts with and the decimal point is always '.'.
static uint32_t FlFloatStringUtDecimalToBits(int isNegative, int digitCount, _In_reads_(digitCount) const char* digits, int exponent)
{
	char text[FL_FLOAT_STRING_UT_CANDIDATE_TEXT_SIZE];
	size_t length = 0;
	if (isNegative)
	{
		text[length++] = '-';
	}
	text[length++] = digits[0];
	text[length++] = '.';
	if (digitCount > 1)
	{
		memcpy(text + length, digits + 1, (size_t)(digitCount - 1));
		length += (size_t)(digitCount - 1);
	}
	else
	{
		text[length++] = '0';
	}
	// The exponent is written without library calls, so that there is no failure to handle.
	int exponentMagnitude = exponent;
	text[length++] = 'e';
	if (exponent < 0)
	{
		text[length++] = '-';
		exponentMagnitude = -exponent;
	}
	if (exponentMagnitude >= FL_FLOAT_STRING_UT_DECIMAL_BASE * FL_FLOAT_STRING_UT_DECIMAL_BASE)
	{
		text[length++] = (char)('0' + (exponentMagnitude / (FL_FLOAT_STRING_UT_DECIMAL_BASE * FL_FLOAT_STRING_UT_DECIMAL_BASE)) % FL_FLOAT_STRING_UT_DECIMAL_BASE);
	}
	text[length++] = (char)('0' + (exponentMagnitude / FL_FLOAT_STRING_UT_DECIMAL_BASE) % FL_FLOAT_STRING_UT_DECIMAL_BASE);
	text[length++] = (char)('0' + exponentMagnitude % FL_FLOAT_STRING_UT_DECIMAL_BASE);
	text[length] = 0;
	return FlFloatStringUtToBits(strtof(text, NULL));
}

// Returns nonzero when the parsed string has the given digits and exponent.
// The number of digits compared is the number of digits of the parsed string.
static int FlFloatStringUtDecimalEquals(_In_ const FlFloatStringUtDecimal* decimal, _In_reads_(decimal->digitCount) const char* digits, int exponent)
{
	return decimal->exponent == exponent && memcmp(decimal->digits, digits, (size_t)decimal->digitCount) == 0;
}

// Verifies the string written for a zero, an infinity or a NaN.
static int FlFloatStringUtVerifySpecial(uint32_t bits)
{
	const char* expected;
	if ((bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) != FL_FLOAT_STRING_UT_EXPONENT_MASK)
	{
		expected = (bits & FL_FLOAT_STRING_UT_SIGN_BIT) ? "-0" : "0";
	}
	else if (bits & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK)
	{
		expected = "nan";
	}
	else
	{
		expected = (bits & FL_FLOAT_STRING_UT_SIGN_BIT) ? "-inf" : "inf";
	}
	char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
	size_t length = FlFloatStringUtConvert(bits, text);
	if (length == 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_CONTRACT;
	}
	if (length != strlen(expected) || memcmp(text, expected, length) != 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_SPECIAL;
	}
	return FL_FLOAT_STRING_UT_RESULT_OK;
}

// Verifies the string written for the float with the given bits. The
// contract, the grammar and the round trip are always verified. The shortest
// and closest properties are verified when checkDigits is nonzero.
// Returns FL_FLOAT_STRING_UT_RESULT_OK or the result code of the first failed check.
static int FlFloatStringUtVerify(uint32_t bits, int checkDigits)
{
	if ((bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) == FL_FLOAT_STRING_UT_EXPONENT_MASK || (bits & ~FL_FLOAT_STRING_UT_SIGN_BIT) == 0)
	{
		return FlFloatStringUtVerifySpecial(bits);
	}

	char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
	size_t length = FlFloatStringUtConvert(bits, text);
	if (length == 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_CONTRACT;
	}
	FlFloatStringUtDecimal decimal;
	if (!FlFloatStringUtParse(length, text, &decimal))
	{
		return FL_FLOAT_STRING_UT_RESULT_GRAMMAR;
	}
	if (decimal.isNegative != (int)(bits >> FL_FLOAT_STRING_UT_SIGN_SHIFT))
	{
		return FL_FLOAT_STRING_UT_RESULT_SIGN;
	}
	if (FlFloatStringUtToBits(strtof(text, NULL)) != bits)
	{
		return FL_FLOAT_STRING_UT_RESULT_ROUND_TRIP;
	}
	if (!checkDigits)
	{
		return FL_FLOAT_STRING_UT_RESULT_OK;
	}

	// Shortest: the decimals with one digit less on both sides of the string must not round trip.
	if (decimal.digitCount > 1)
	{
		char shorterDigits[FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT];
		int shorterDigitCount = decimal.digitCount - 1;
		int shorterExponent = decimal.exponent;
		memcpy(shorterDigits, decimal.digits, (size_t)shorterDigitCount);
		if (FlFloatStringUtDecimalToBits(decimal.isNegative, shorterDigitCount, shorterDigits, shorterExponent) == bits)
		{
			return FL_FLOAT_STRING_UT_RESULT_NOT_SHORTEST;
		}
		FlFloatStringUtIncrement(shorterDigitCount, shorterDigits, &shorterExponent);
		if (FlFloatStringUtDecimalToBits(decimal.isNegative, shorterDigitCount, shorterDigits, shorterExponent) == bits)
		{
			return FL_FLOAT_STRING_UT_RESULT_NOT_SHORTEST;
		}
	}

	// Closest: print the exact decimal expansion of the magnitude as "d.ddd...e+XX".
	char exactText[FL_FLOAT_STRING_UT_EXACT_TEXT_SIZE];
	double magnitude = (double)FlFloatStringUtFromBits(bits & ~FL_FLOAT_STRING_UT_SIGN_BIT);
	int exactTextLength = snprintf(exactText, sizeof(exactText), "%.*e", FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT - 1, magnitude);
	if (exactTextLength <= FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT + 2 || (size_t)exactTextLength >= sizeof(exactText))
	{
		return FL_FLOAT_STRING_UT_RESULT_EXPANSION;
	}
	if (exactText[1] != '.' || exactText[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT + 1] != 'e')
	{
		return FL_FLOAT_STRING_UT_RESULT_EXPANSION;
	}
	char exactDigits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT];
	exactDigits[0] = exactText[0];
	memcpy(exactDigits + 1, exactText + 2, FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT - 1);
	for (size_t i = 0; i < FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT; i++)
	{
		if (!FlFloatStringUtIsDigit(exactDigits[i]))
		{
			return FL_FLOAT_STRING_UT_RESULT_EXPANSION;
		}
	}
	int exactExponent = (int)strtol(exactText + FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT + 2, NULL, FL_FLOAT_STRING_UT_DECIMAL_BASE);

	// The decimals of digitCount digits just below (or at) and just above the exact value.
	char lowerDigits[FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT];
	char upperDigits[FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT];
	int lowerExponent = exactExponent;
	int upperExponent = exactExponent;
	memcpy(lowerDigits, exactDigits, (size_t)decimal.digitCount);
	memcpy(upperDigits, exactDigits, (size_t)decimal.digitCount);
	FlFloatStringUtIncrement(decimal.digitCount, upperDigits, &upperExponent);

	// Round half to even using all of the remaining digits.
	char firstRemainingDigit = exactDigits[decimal.digitCount];
	int hasLaterNonzeroDigit = 0;
	for (size_t i = (size_t)decimal.digitCount + 1; i < FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT; i++)
	{
		if (exactDigits[i] != '0')
		{
			hasLaterNonzeroDigit = 1;
		}
	}
	int roundUp;
	if (firstRemainingDigit != '5')
	{
		roundUp = firstRemainingDigit > '5';
	}
	else if (hasLaterNonzeroDigit)
	{
		roundUp = 1;
	}
	else
	{
		roundUp = (lowerDigits[decimal.digitCount - 1] - '0') & 1;
	}
	const char* nearestDigits = roundUp ? upperDigits : lowerDigits;
	int nearestExponent = roundUp ? upperExponent : lowerExponent;
	const char* otherDigits = roundUp ? lowerDigits : upperDigits;
	int otherExponent = roundUp ? lowerExponent : upperExponent;
	if (FlFloatStringUtDecimalEquals(&decimal, nearestDigits, nearestExponent))
	{
		return FL_FLOAT_STRING_UT_RESULT_OK;
	}
	// The string may differ from the nearest decimal only when the nearest
	// decimal does not round trip, and then it must be the decimal on the
	// other side of the exact value.
	if (FlFloatStringUtDecimalToBits(decimal.isNegative, decimal.digitCount, nearestDigits, nearestExponent) == bits)
	{
		return FL_FLOAT_STRING_UT_RESULT_NOT_CLOSEST;
	}
	if (!FlFloatStringUtDecimalEquals(&decimal, otherDigits, otherExponent))
	{
		return FL_FLOAT_STRING_UT_RESULT_NOT_CLOSEST;
	}
	return FL_FLOAT_STRING_UT_RESULT_OK;
}

// Verifies one float and prints a diagnostic line for the first few failures.
static void FlFloatStringUtVerifyAndCount(uint32_t bits, int checkDigits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	int result = FlFloatStringUtVerify(bits, checkDigits);
	(*verifiedCount)++;
	if (result != FL_FLOAT_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
		{
			char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
			(void)FlFloatStringUtConvert(bits, text);
			printf("  float bits 0x%08X failed check %d, string \"%s\"\n", (unsigned int)bits, result, text);
		}
		(*failureCount)++;
	}
}

// Checks that the float with the given bits is written as the expected string
// and that the string passes all property checks.
static void FlFloatStringUtCheckBits(_Inout_ size_t* testCount, _Inout_ size_t* failCount, uint32_t bits, _In_z_ const char* expected, _In_z_ const char* testName)
{
	char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
	size_t length = FlFloatStringUtConvert(bits, text);
	int isExpected = length == strlen(expected) && memcmp(text, expected, length) == 0;
	if (!isExpected)
	{
		printf("  float bits 0x%08X: string \"%s\", expected \"%s\"\n", (unsigned int)bits, text, expected);
	}
	FL_UT_CHECK(isExpected, testName);
	int propertyResult = FlFloatStringUtVerify(bits, 1);
	if (propertyResult != FL_FLOAT_STRING_UT_RESULT_OK)
	{
		printf("  float bits 0x%08X failed check %d, string \"%s\"\n", (unsigned int)bits, propertyResult, text);
	}
	FL_UT_CHECK(propertyResult == FL_FLOAT_STRING_UT_RESULT_OK, testName);
}

// Floats given as bit patterns, so that the inputs do not depend on how the
// compiler converts decimal literals.
static void FlFloatStringUtKnownBitPatterns(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtKnownBits knownBits[] = {
		{ 0x3F800000u, "1" },
		{ 0xBF800000u, "-1" },
		{ 0x3F000000u, "0.5" },
		{ 0x3DCCCCCDu, "0.1" },
		{ 0x3E99999Au, "0.3" },
		{ 0x40490FDBu, "3.1415927" },
		{ 0x42F6E979u, "123.456" },
		{ 0x461C4000u, "10000" },
		{ 0x49742400u, "1000000" },
		{ 0x4B189680u, "1e+07" },
		{ 0x38D1B717u, "0.0001" },
		{ 0x3727C5ACu, "1e-05" },
		// 2^24, the first float whose shortest decimal needs scientific notation with eight digits.
		{ 0x4B800000u, "1.6777216e+07" },
		// 2097152.25 and 2097152.75 are exactly halfway between two decimals of eight digits.
		{ 0x4A000001u, "2097152.2" },
		{ 0x4A000003u, "2097152.8" },
		// The largest and the smallest normal float.
		{ 0x7F7FFFFFu, "3.4028235e+38" },
		{ 0xFF7FFFFFu, "-3.4028235e+38" },
		{ 0x00800000u, "1.1754944e-38" },
		// The largest and the smallest subnormal float.
		{ 0x007FFFFFu, "1.1754942e-38" },
		{ 0x00000001u, "1e-45" },
		{ 0x80000001u, "-1e-45" }
	};
	for (size_t n = sizeof(knownBits) / sizeof(knownBits[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtCheckBits(testCount, failCount, knownBits[i].bits, knownBits[i].expected, "FlFloatStringUtKnownBitPatterns");
	}
}

// Floats given as decimal literals, including the test values of the Zmij reference implementation.
static void FlFloatStringUtKnownValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtKnownValue knownValues[] = {
		{ 6.62607e-34f, "6.62607e-34" },
		{ 1.342178e+08f, "1.342178e+08" },
		{ 1.3421781e+08f, "1.3421781e+08" },
		{ 43210.0f, "43210" },
		{ 43210.1f, "43210.1" },
		{ -1.00000005e+15f, "-1.00000005e+15" },
		{ 1.5f, "1.5" },
		{ -2.5f, "-2.5" },
		{ 0.0625f, "0.0625" },
		{ 123456.7f, "123456.7" },
		{ 1234567.9f, "1234567.9" },
		{ 0.00012345f, "0.00012345" },
		{ 1e-38f, "1e-38" },
		{ 1e-10f, "1e-10" },
		{ 1e+10f, "1e+10" },
		{ 1e+38f, "1e+38" }
	};
	for (size_t n = sizeof(knownValues) / sizeof(knownValues[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtCheckBits(testCount, failCount, FlFloatStringUtToBits(knownValues[i].value), knownValues[i].expected, "FlFloatStringUtKnownValues");
	}
}

// Floats whose shortest decimal has nine significant digits, which is the
// maximum. Nine digits are needed where floats are closer to each other than
// decimals of eight digits, which is the case just above some powers of ten.
// The expected strings were produced with the Zmij reference implementation
// and each of them is also verified with the property checks.
static void FlFloatStringUtNineDigitStrings(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtKnownBits nineDigitBits[] = {
		// Fixed notation with a zero before the decimal point.
		{ 0x38D1B718u, "0.000100000005" },
		{ 0x38D28B48u, "0.000100395235" },
		{ 0x3C23D70Eu, "0.0100000035" },
		{ 0x3C2AD4D8u, "0.0104267225" },
		{ 0x3C2B4DF0u, "0.0104555935" },
		{ 0x3DCCCCD0u, "0.100000024" },
		{ 0x3DCDA0FEu, "0.100404724" },
		// Fixed notation with two to seven digits before the decimal point.
		{ 0x4120000Bu, "10.0000105" },
		{ 0x412022F4u, "10.0085335" },
		{ 0x41233EDDu, "10.2028475" },
		{ 0x42C80002u, "100.000015" },
		{ 0x42C94FEDu, "100.656105" },
		{ 0x447A0001u, "1000.00006" },
		{ 0x447B120Fu, "1004.28217" },
		{ 0x461C4015u, "10000.0205" },
		{ 0x46283215u, "10764.5205" },
		{ 0x47C35002u, "100000.016" },
		{ 0x47C480FEu, "100609.984" },
		{ 0x49742401u, "1000000.06" },
		{ 0x4974F831u, "1003395.06" },
		// Scientific notation with negative exponents.
		{ 0x03B5230Au, "1.06462684e-36" },
		{ 0x03BC4479u, "1.10653674e-36" },
		{ 0x0DA24269u, "1.00000085e-30" },
		{ 0x0DADD7A8u, "1.07138655e-30" },
		{ 0x1E3D6A31u, "1.00275366e-20" },
		{ 0x2EDBE701u, "1.00000015e-10" },
		{ 0x2EDD17FDu, "1.00541776e-10" },
		{ 0x3727C5AFu, "1.00000025e-05" },
		{ 0x3727ECD4u, "1.00091165e-05" },
		{ 0x372B2378u, "1.02006525e-05" },
		// Scientific notation with positive exponents.
		{ 0x4CBEBC23u, "1.00000024e+08" },
		{ 0x4CBF20EFu, "1.00206456e+08" },
		{ 0x4CC00C0Du, "1.00687976e+08" },
		{ 0x4E6E6B29u, "1.00000006e+09" },
		{ 0x4E6F3F59u, "1.00347654e+09" },
		{ 0x51BBCB46u, "1.00821156e+11" },
		{ 0x58635FAAu, "1.00000005e+15" },
		{ 0x586452C9u, "1.00417684e+15" },
		{ 0x6258D729u, "1.00000016e+21" },
		{ 0x626E73ECu, "1.09966954e+21" },
		{ 0x7149F2CDu, "1.00000024e+30" },
		{ 0x714B8095u, "1.00769445e+30" },
		{ 0x7CF0BDC3u, "1.00000006e+37" },
		{ 0x7CF1CFD1u, "1.00444685e+37" },
		// Negative values. The first three have the maximum length of fifteen characters.
		{ 0xB8D1B718u, "-0.000100000005" },
		{ 0xD8635FAAu, "-1.00000005e+15" },
		{ 0x83AA42ECu, "-1.00070665e-36" },
		{ 0xC9742401u, "-1000000.06" },
		{ 0xC47B120Fu, "-1004.28217" },
		{ 0xBDCDA0FEu, "-0.100404724" }
	};
	for (size_t n = sizeof(nineDigitBits) / sizeof(nineDigitBits[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtCheckBits(testCount, failCount, nineDigitBits[i].bits, nineDigitBits[i].expected, "FlFloatStringUtNineDigitStrings");
	}
}

// Floats whose shortest decimal has eight significant digits, in every
// position of the decimal point and in scientific notation. The expected
// strings were produced with the Zmij reference implementation and each of
// them is also verified with the property checks.
static void FlFloatStringUtEightDigitStrings(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtKnownBits eightDigitBits[] = {
		// Fixed notation with a zero before the decimal point.
		{ 0x38D1B719u, "0.00010000001" },
		{ 0x38D2AA37u, "0.00010045285" },
		{ 0x3A831270u, "0.0010000002" },
		{ 0x3A83E6A0u, "0.0010063238" },
		{ 0x3C23D70Bu, "0.010000001" },
		{ 0x3C24CA2Au, "0.010057965" },
		{ 0x3DCCCCCCu, "0.099999994" },
		{ 0x3DCCCCCEu, "0.10000001" },
		{ 0x3DCDDEDCu, "0.10052273" },
		{ 0x3E124925u, "0.14285715" },
		{ 0x3EAAAAABu, "0.33333334" },
		{ 0x3F7FFFFFu, "0.99999994" },
		// Fixed notation with one to seven digits before the decimal point.
		{ 0x3F800001u, "1.0000001" },
		{ 0x3F80D431u, "1.0064756" },
		{ 0x3FB504F3u, "1.4142135" },
		{ 0x3FFFFFFFu, "1.9999999" },
		{ 0x402DF854u, "2.7182817" },
		{ 0x41200001u, "10.000001" },
		{ 0x4120D431u, "10.051805" },
		{ 0x42C80001u, "100.00001" },
		{ 0x42C8D431u, "100.41444" },
		{ 0x4479CFC6u, "999.24646" },
		{ 0x4479FFFFu, "999.99994" },
		{ 0x447A0002u, "1000.0001" },
		{ 0x447AD431u, "1003.3155" },
		{ 0x461C4001u, "10000.001" },
		{ 0x461D1431u, "10053.048" },
		{ 0x47C35001u, "100000.01" },
		{ 0x47C42431u, "100424.38" },
		{ 0x497423FFu, "999999.94" },
		{ 0x49742402u, "1000000.1" },
		{ 0x497554FEu, "1004879.9" },
		// Scientific notation, including the floats next to the largest and the smallest normal float.
		{ 0x00800001u, "1.1754945e-38" },
		{ 0x02081CEBu, "1.0000001e-37" },
		{ 0x0DA24261u, "1.0000001e-30" },
		{ 0x1C971DA1u, "1.0000001e-21" },
		{ 0x2EDBE700u, "1.0000001e-10" },
		{ 0x34000000u, "1.1920929e-07" },
		{ 0x358637BEu, "1.0000001e-06" },
		{ 0x3727C5ADu, "1.0000001e-05" },
		{ 0x4B7FFFFFu, "1.6777215e+07" },
		{ 0x4CBEBC21u, "1.0000001e+08" },
		{ 0x4CEB79A3u, "1.2345679e+08" },
		{ 0x4E6E6B2Au, "1.0000001e+09" },
		{ 0x501502FAu, "1.0000001e+10" },
		{ 0x58635FABu, "1.0000001e+15" },
		{ 0x6258D728u, "1.0000001e+21" },
		{ 0x7149F2CBu, "1.0000001e+30" },
		{ 0x7CF0BDC4u, "1.0000001e+37" },
		{ 0x7E96769Au, "1.0000001e+38" },
		{ 0x7F7FFFFEu, "3.4028233e+38" },
		// Subnormal floats. A subnormal float has fewer significant bits, so its
		// shortest decimal has at most eight digits and fewer for smaller values.
		{ 0x007FFFFEu, "1.1754941e-38" },
		{ 0x006CE3EFu, "1.0000001e-38" },
		{ 0x00400001u, "5.877473e-39" },
		{ 0x00012345u, "1.04488e-40" },
		// Negative values.
		{ 0xBEAAAAABu, "-0.33333334" },
		{ 0xC97423FFu, "-999999.94" },
		{ 0xFF7FFFFEu, "-3.4028233e+38" },
		{ 0x807FFFFEu, "-1.1754941e-38" }
	};
	for (size_t n = sizeof(eightDigitBits) / sizeof(eightDigitBits[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtCheckBits(testCount, failCount, eightDigitBits[i].bits, eightDigitBits[i].expected, "FlFloatStringUtEightDigitStrings");
	}
}

// Verifies the given number of consecutive floats, starting from the float
// with the given bits, with all property checks. Returns the number of the
// floats whose string has FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT significant digits.
static size_t FlFloatStringUtVerifyRangeAndCountLongest(uint32_t firstBits, uint32_t floatCount, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	size_t longestCount = 0;
	for (uint32_t i = 0; i < floatCount; i++)
	{
		uint32_t bits = firstBits + i;
		FlFloatStringUtVerifyAndCount(bits, 1, verifiedCount, failureCount);
		char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
		FlFloatStringUtDecimal decimal;
		size_t length = FlFloatStringUtConvert(bits, text);
		if (length != 0 && FlFloatStringUtParse(length, text, &decimal) && decimal.digitCount == FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT)
		{
			longestCount++;
		}
	}
	return longestCount;
}

// All property checks for runs of consecutive floats in ranges where many
// floats need nine digits, one range for each of the three notations and one
// for negative values of the maximum length.
static void FlFloatStringUtNineDigitRanges(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t zeroIntegerCount = FlFloatStringUtVerifyRangeAndCountLongest(FL_FLOAT_STRING_UT_ONE_TEN_THOUSANDTH_BITS, FL_FLOAT_STRING_UT_NINE_DIGIT_RANGE_COUNT, &verifiedCount, &failureCount);
	size_t integerPartCount = FlFloatStringUtVerifyRangeAndCountLongest(FL_FLOAT_STRING_UT_ONE_THOUSAND_BITS, FL_FLOAT_STRING_UT_NINE_DIGIT_RANGE_COUNT, &verifiedCount, &failureCount);
	size_t scientificCount = FlFloatStringUtVerifyRangeAndCountLongest(FL_FLOAT_STRING_UT_TEN_TO_POWER_15_BITS, FL_FLOAT_STRING_UT_NINE_DIGIT_RANGE_COUNT, &verifiedCount, &failureCount);
	size_t negativeCount = FlFloatStringUtVerifyRangeAndCountLongest(FL_FLOAT_STRING_UT_TEN_TO_POWER_15_BITS | FL_FLOAT_STRING_UT_SIGN_BIT, FL_FLOAT_STRING_UT_NINE_DIGIT_RANGE_COUNT, &verifiedCount, &failureCount);
	FL_UT_CHECK(zeroIntegerCount != 0, "FlFloatStringUtNineDigitRanges_ZeroInteger");
	FL_UT_CHECK(integerPartCount != 0, "FlFloatStringUtNineDigitRanges_IntegerPart");
	FL_UT_CHECK(scientificCount != 0, "FlFloatStringUtNineDigitRanges_Scientific");
	FL_UT_CHECK(negativeCount == scientificCount, "FlFloatStringUtNineDigitRanges_Negative");
	FL_UT_CHECK(verifiedCount == FL_FLOAT_STRING_UT_NINE_DIGIT_RANGES * (size_t)FL_FLOAT_STRING_UT_NINE_DIGIT_RANGE_COUNT, "FlFloatStringUtNineDigitRanges_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtNineDigitRanges");
}

// Zeros, infinities and NaNs. Every NaN must be written as "nan" whatever its sign and payload are.
static void FlFloatStringUtSpecialValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtKnownBits specialBits[] = {
		{ 0x00000000u, "0" },
		{ 0x80000000u, "-0" },
		{ 0x7F800000u, "inf" },
		{ 0xFF800000u, "-inf" },
		{ 0x7FC00000u, "nan" },
		{ 0xFFC00000u, "nan" },
		{ 0x7F800001u, "nan" },
		{ 0xFF800001u, "nan" },
		{ 0x7FA00000u, "nan" },
		{ 0x7FFFFFFFu, "nan" },
		{ 0xFFFFFFFFu, "nan" }
	};
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
		size_t length = FlFloatStringUtConvert(specialBits[i].bits, text);
		int isExpected = length == strlen(specialBits[i].expected) && memcmp(text, specialBits[i].expected, length) == 0;
		if (!isExpected)
		{
			printf("  float bits 0x%08X: string \"%s\", expected \"%s\"\n", (unsigned int)specialBits[i].bits, text, specialBits[i].expected);
		}
		FL_UT_CHECK(isExpected, "FlFloatStringUtSpecialValues");
	}
}

// The limits between fixed and scientific notation: every power of ten that
// is written in fixed notation and the floats on both sides of both limits.
static void FlFloatStringUtNotationBoundaries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtKnownValue powersOfTen[] = {
		{ 1e-5f, "1e-05" },
		{ 1e-4f, "0.0001" },
		{ 1e-3f, "0.001" },
		{ 1e-2f, "0.01" },
		{ 1e-1f, "0.1" },
		{ 1e+0f, "1" },
		{ 1e+1f, "10" },
		{ 1e+2f, "100" },
		{ 1e+3f, "1000" },
		{ 1e+4f, "10000" },
		{ 1e+5f, "100000" },
		{ 1e+6f, "1000000" },
		{ 1e+7f, "1e+07" }
	};
	for (size_t n = sizeof(powersOfTen) / sizeof(powersOfTen[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtCheckBits(testCount, failCount, FlFloatStringUtToBits(powersOfTen[i].value), powersOfTen[i].expected, "FlFloatStringUtNotationBoundaries");
	}
	static const FlFloatStringUtKnownBits boundaryBits[] = {
		// The float just below 0.0001 and the float 0.0001.
		{ 0x38D1B716u, "9.999999e-05" },
		{ 0x38D1B717u, "0.0001" },
		// The floats 9999999, 10000000 and 10000001.
		{ 0x4B18967Fu, "9999999" },
		{ 0x4B189680u, "1e+07" },
		{ 0x4B189681u, "1.0000001e+07" }
	};
	for (size_t n = sizeof(boundaryBits) / sizeof(boundaryBits[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtCheckBits(testCount, failCount, boundaryBits[i].bits, boundaryBits[i].expected, "FlFloatStringUtNotationBoundaries");
	}
}

// Strings of the maximum length in scientific notation and in fixed notation.
static void FlFloatStringUtMaximumLength(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
	size_t scientificLength = FlFloatStringUtConvert(FlFloatStringUtToBits(-1.00000005e+15f), text);
	FL_UT_CHECK(scientificLength == FL_FLOAT_STRING_MAX_LENGTH, "FlFloatStringUtMaximumLength_Scientific");

	// Negative floats from 0.0001 upwards need nine digits often, which gives "-0.000" and nine digits.
	static const char fixedPrefix[] = "-0.000";
	uint32_t firstBits = FlFloatStringUtToBits(-1e-4f);
	size_t maximumLength = 0;
	size_t contractFailureCount = 0;
	int hasFixedPrefix = 0;
	for (uint32_t i = 0; i < FL_FLOAT_STRING_UT_MAX_LENGTH_SCAN_COUNT; i++)
	{
		size_t length = FlFloatStringUtConvert(firstBits + i, text);
		if (length == 0)
		{
			contractFailureCount++;
		}
		if (length > maximumLength)
		{
			maximumLength = length;
		}
		if (length == FL_FLOAT_STRING_MAX_LENGTH && memcmp(text, fixedPrefix, sizeof(fixedPrefix) - 1) == 0)
		{
			hasFixedPrefix = 1;
		}
	}
	FL_UT_CHECK(contractFailureCount == 0, "FlFloatStringUtMaximumLength_Contract");
	FL_UT_CHECK(maximumLength == FL_FLOAT_STRING_MAX_LENGTH, "FlFloatStringUtMaximumLength_Fixed");
	FL_UT_CHECK(hasFixedPrefix, "FlFloatStringUtMaximumLength_FixedPrefix");
}

// Every power of two and the floats next to it. A power of two is the only
// kind of float whose lower neighbour is closer than the upper one, and it is
// converted by a separate code path.
static void FlFloatStringUtPowersOfTwo(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (uint32_t rawExponent = 1; rawExponent <= FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint32_t powerOfTwoBits = rawExponent << FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT;
		uint32_t signBit = (rawExponent & 1) ? FL_FLOAT_STRING_UT_SIGN_BIT : 0;
		FlFloatStringUtVerifyAndCount((powerOfTwoBits - 1) | signBit, 1, &verifiedCount, &failureCount);
		FlFloatStringUtVerifyAndCount(powerOfTwoBits | signBit, 1, &verifiedCount, &failureCount);
		FlFloatStringUtVerifyAndCount((powerOfTwoBits + 1) | signBit, 1, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount == FL_FLOAT_STRING_UT_FLOATS_PER_POWER_OF_TWO * FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT, "FlFloatStringUtPowersOfTwo_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtPowersOfTwo");
}

// Subnormal floats: every power of two with its neighbours, small significands and the largest ones.
static void FlFloatStringUtSubnormalNumbers(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (uint32_t bitIndex = 0; bitIndex < FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT; bitIndex++)
	{
		uint32_t powerOfTwo = (uint32_t)1 << bitIndex;
		if (powerOfTwo > 1)
		{
			FlFloatStringUtVerifyAndCount(powerOfTwo - 1, 1, &verifiedCount, &failureCount);
		}
		FlFloatStringUtVerifyAndCount(powerOfTwo, 1, &verifiedCount, &failureCount);
		FlFloatStringUtVerifyAndCount((powerOfTwo + 1) | FL_FLOAT_STRING_UT_SIGN_BIT, 1, &verifiedCount, &failureCount);
	}
	for (uint32_t significand = 1; significand <= FL_FLOAT_STRING_UT_SUBNORMAL_RANGE_COUNT; significand++)
	{
		FlFloatStringUtVerifyAndCount(significand, 1, &verifiedCount, &failureCount);
	}
	for (uint32_t significand = FL_FLOAT_STRING_UT_SIGNIFICAND_MASK - FL_FLOAT_STRING_UT_SUBNORMAL_RANGE_COUNT; significand <= FL_FLOAT_STRING_UT_SIGNIFICAND_MASK; significand++)
	{
		FlFloatStringUtVerifyAndCount(significand, 1, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtSubnormalNumbers_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtSubnormalNumbers");
}

// The property checks are only as good as the parser that they are built on,
// so the parser is verified to reject strings that break the documented format.
static void FlFloatStringUtGrammarParser(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtGrammarSample samples[] = {
		{ "1", 1, 1, 0, "1" },
		{ "43210", 1, 4, 4, "4321" },
		{ "43210.1", 1, 6, 4, "432101" },
		{ "-1234567.9", 1, 8, 6, "12345679" },
		{ "0.1", 1, 1, -1, "1" },
		{ "0.000123456789", 1, 9, -4, "123456789" },
		{ "1e+07", 1, 1, 7, "1" },
		{ "-1.00000005e+15", 1, 9, 15, "100000005" },
		{ "1e-05", 1, 1, -5, "1" },
		// Empty strings and strings without digits.
		{ "", 0, 0, 0, "" },
		{ "-", 0, 0, 0, "" },
		{ ".", 0, 0, 0, "" },
		// Missing digits around the decimal point.
		{ "1.", 0, 0, 0, "" },
		{ ".5", 0, 0, 0, "" },
		{ "1.e+10", 0, 0, 0, "" },
		// Redundant zeros.
		{ "01", 0, 0, 0, "" },
		{ "1.50", 0, 0, 0, "" },
		{ "0.0", 0, 0, 0, "" },
		{ "0", 0, 0, 0, "" },
		{ "1.50e+10", 0, 0, 0, "" },
		// The wrong notation for the exponent.
		{ "0.00001", 0, 0, 0, "" },
		{ "12345678", 0, 0, 0, "" },
		{ "1e+06", 0, 0, 0, "" },
		{ "1e-04", 0, 0, 0, "" },
		{ "1e+00", 0, 0, 0, "" },
		// Malformed exponents and mantissas of scientific notation.
		{ "1.5e10", 0, 0, 0, "" },
		{ "1.5e+7", 0, 0, 0, "" },
		{ "1.5e+100", 0, 0, 0, "" },
		{ "1.5E+10", 0, 0, 0, "" },
		{ "12e+10", 0, 0, 0, "" },
		{ "0.5e+10", 0, 0, 0, "" },
		{ "1e+1.5", 0, 0, 0, "" },
		// Unexpected characters and too many digits.
		{ "+1", 0, 0, 0, "" },
		{ "1,5", 0, 0, 0, "" },
		{ " 1", 0, 0, 0, "" },
		{ "1.5.5", 0, 0, 0, "" },
		{ "1.234567891", 0, 0, 0, "" },
		{ "inf", 0, 0, 0, "" },
		{ "nan", 0, 0, 0, "" }
	};
	for (size_t n = sizeof(samples) / sizeof(samples[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtDecimal decimal;
		int isValid = FlFloatStringUtParse(strlen(samples[i].text), samples[i].text, &decimal);
		int isAsExpected = isValid == samples[i].isValid;
		if (isAsExpected && isValid)
		{
			isAsExpected = decimal.digitCount == samples[i].digitCount && decimal.exponent == samples[i].exponent &&
				decimal.isNegative == (samples[i].text[0] == '-') && memcmp(decimal.digits, samples[i].digits, (size_t)decimal.digitCount) == 0;
		}
		if (!isAsExpected)
		{
			printf("  grammar sample \"%s\" was not handled as expected\n", samples[i].text);
		}
		FL_UT_CHECK(isAsExpected, "FlFloatStringUtGrammarParser");
	}
}

// Returns the next number of a xorshift pseudo-random sequence. The sequence
// is the same on every run, so the test is reproducible.
static uint32_t FlFloatStringUtNextRandom(_Inout_ uint32_t* state)
{
	uint32_t value = *state;
	value ^= value << FL_FLOAT_STRING_UT_RANDOM_FIRST_SHIFT;
	value ^= value >> FL_FLOAT_STRING_UT_RANDOM_SECOND_SHIFT;
	value ^= value << FL_FLOAT_STRING_UT_RANDOM_THIRD_SHIFT;
	*state = value;
	return value;
}

// All property checks for boundary significands and pseudo-random significands of every exponent.
static void FlFloatStringUtRandomProperties(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint32_t boundarySignificands[] = {
		0x000000u, 0x000001u, 0x000002u, 0x000003u, 0x3FFFFFu, 0x400000u, 0x400001u,
		0x2AAAAAu, 0x555555u, 0x7FFFFDu, 0x7FFFFEu, 0x7FFFFFu };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (uint32_t rawExponent = 0; rawExponent <= FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint32_t exponentBits = rawExponent << FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT;
		for (size_t n = sizeof(boundarySignificands) / sizeof(boundarySignificands[0]), i = 0; i < n; i++)
		{
			FlFloatStringUtVerifyAndCount(exponentBits | boundarySignificands[i], 1, &verifiedCount, &failureCount);
		}
		for (size_t i = 0; i < FL_FLOAT_STRING_UT_RANDOM_SIGNIFICANDS_PER_EXPONENT; i++)
		{
			uint32_t randomValue = FlFloatStringUtNextRandom(&randomState);
			uint32_t bits = exponentBits | (randomValue & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_FLOAT_STRING_UT_SIGN_BIT);
			FlFloatStringUtVerifyAndCount(bits, 1, &verifiedCount, &failureCount);
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtRandomProperties_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtRandomProperties");
}

// The contract, the grammar and the round trip for bit patterns spread evenly
// over all floats, including zeros, infinities and NaNs.
static void FlFloatStringUtRoundTripSweep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (uint64_t bitPattern = 0; bitPattern < FL_FLOAT_STRING_UT_BIT_PATTERN_COUNT; bitPattern += FL_FLOAT_STRING_UT_SWEEP_STRIDE)
	{
		FlFloatStringUtVerifyAndCount((uint32_t)bitPattern, 0, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtRoundTripSweep_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtRoundTripSweep");
}

// ---------------------------------------------------------------------------
// The precision parameter of FlFloatToString
// ---------------------------------------------------------------------------

// The smallest valid precision.
#define FL_FLOAT_STRING_UT_MIN_PRECISION 1
// A precision far above FL_FLOAT_STRING_UNLIMITED_PRECISION.
#define FL_FLOAT_STRING_UT_LARGE_PRECISION 100

// Results of the precision checks in addition to the results of FlFloatStringUtVerify.
#define FL_FLOAT_STRING_UT_RESULT_TOO_MANY_DIGITS 9
#define FL_FLOAT_STRING_UT_RESULT_NOT_ROUNDED 10
#define FL_FLOAT_STRING_UT_RESULT_NOT_UNLIMITED 11

// Number of pseudo-random significands verified for each exponent in the precision property test.
#define FL_FLOAT_STRING_UT_PRECISION_RANDOM_SIGNIFICANDS_PER_EXPONENT 64
// Distance between the bit patterns verified in the precision sweep, a prime number.
#define FL_FLOAT_STRING_UT_PRECISION_SWEEP_STRIDE 65537u

typedef struct
{
	uint32_t bits;
	int precision;
	const char* expected;
} FlFloatStringUtPrecisionSample;

// The exact decimal expansion of the magnitude of a finite nonzero float. The
// value is digits[0].digits[1]... * 10^exponent. The expansion of a float has
// fewer digits than the structure holds and the digits after its end are zeros.
typedef struct
{
	int exponent;
	char digits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT];
} FlFloatStringUtExactDecimal;

// Converts the float with the given bits to a null terminated string with the
// given precision and verifies the buffer contract of FlFloatToString in the
// same way as FlFloatStringUtConvert. Returns the length of the string or
// zero when the contract was violated.
static size_t FlFloatStringUtConvertWithPrecision(uint32_t bits, int precision, _Out_writes_z_(FL_FLOAT_STRING_UT_TEXT_SIZE) char* text)
{
	char firstBuffer[FL_FLOAT_STRING_UT_BUFFER_SIZE];
	char secondBuffer[FL_FLOAT_STRING_UT_BUFFER_SIZE];
	memset(firstBuffer, FL_FLOAT_STRING_UT_FIRST_GUARD, sizeof(firstBuffer));
	memset(secondBuffer, FL_FLOAT_STRING_UT_SECOND_GUARD, sizeof(secondBuffer));
	float value = FlFloatStringUtFromBits(bits);
	size_t firstLength = FlFloatToString(value, precision, firstBuffer);
	size_t secondLength = FlFloatToString(value, precision, secondBuffer);
	text[0] = 0;
	if (firstLength == 0 || firstLength > FL_FLOAT_STRING_MAX_LENGTH || secondLength != firstLength)
	{
		return 0;
	}
	if (memcmp(firstBuffer, secondBuffer, firstLength) != 0)
	{
		return 0;
	}
	for (size_t i = FL_FLOAT_STRING_MAX_LENGTH; i < FL_FLOAT_STRING_UT_BUFFER_SIZE; i++)
	{
		if (firstBuffer[i] != FL_FLOAT_STRING_UT_FIRST_GUARD || secondBuffer[i] != FL_FLOAT_STRING_UT_SECOND_GUARD)
		{
			return 0;
		}
	}
	memcpy(text, firstBuffer, firstLength);
	text[firstLength] = 0;
	return firstLength;
}

// Gets the exact decimal expansion of the magnitude of the finite nonzero
// float with the given bits. The expansion is printed with printf with more
// digits than a float can have, so no rounding takes place in printing.
// Returns nonzero when the expansion was printed as expected.
_Success_(return != 0) static int FlFloatStringUtGetExactDecimal(uint32_t bits, _Out_ FlFloatStringUtExactDecimal* exact)
{
	char exactText[FL_FLOAT_STRING_UT_EXACT_TEXT_SIZE];
	double magnitude = (double)FlFloatStringUtFromBits(bits & ~FL_FLOAT_STRING_UT_SIGN_BIT);
	int exactTextLength = snprintf(exactText, sizeof(exactText), "%.*e", FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT - 1, magnitude);
	if (exactTextLength <= FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT + 2 || (size_t)exactTextLength >= sizeof(exactText))
	{
		return 0;
	}
	if (exactText[1] != '.' || exactText[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT + 1] != 'e')
	{
		return 0;
	}
	exact->digits[0] = exactText[0];
	memcpy(exact->digits + 1, exactText + 2, FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT - 1);
	for (size_t i = 0; i < FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT; i++)
	{
		if (!FlFloatStringUtIsDigit(exact->digits[i]))
		{
			return 0;
		}
	}
	if (exact->digits[0] == '0')
	{
		return 0;
	}
	exact->exponent = (int)strtol(exactText + FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT + 2, NULL, FL_FLOAT_STRING_UT_DECIMAL_BASE);
	return 1;
}

// Rounds the exact decimal expansion to the given number of significant
// digits, which must be from one to FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT. The
// expansion is rounded to the nearest decimal and an expansion that is exactly
// halfway between two decimals is rounded to the one with the even last
// digit. The zeros at the end of the rounded decimal are removed.
static void FlFloatStringUtRoundExactDecimal(_In_ const FlFloatStringUtExactDecimal* exact, int precision, _Out_ FlFloatStringUtDecimal* rounded)
{
	memset(rounded, 0, sizeof(*rounded));
	memcpy(rounded->digits, exact->digits, (size_t)precision);
	rounded->exponent = exact->exponent;
	char firstRemainingDigit = exact->digits[precision];
	int hasLaterNonzeroDigit = 0;
	for (size_t i = (size_t)precision + 1; i < FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT; i++)
	{
		if (exact->digits[i] != '0')
		{
			hasLaterNonzeroDigit = 1;
		}
	}
	int roundUp;
	if (firstRemainingDigit != '5')
	{
		roundUp = firstRemainingDigit > '5';
	}
	else if (hasLaterNonzeroDigit)
	{
		roundUp = 1;
	}
	else
	{
		roundUp = (rounded->digits[precision - 1] - '0') & 1;
	}
	if (roundUp)
	{
		FlFloatStringUtIncrement(precision, rounded->digits, &rounded->exponent);
	}
	rounded->digitCount = precision;
	while (rounded->digitCount > 1 && rounded->digits[rounded->digitCount - 1] == '0')
	{
		rounded->digitCount--;
	}
}

// Verifies the string written for the float with the given bits with the
// given precision, which must be greater than zero. The exact decimal
// expansion must be that of the float when the float is finite and not zero.
// It is not used for other floats.
//
// The string of a zero, an infinity or a NaN and the string of a float whose
// shortest string has at most precision significant digits must be the string
// written without a limit, which the other tests verify. Any other string
// must follow the grammar, have at most precision significant digits and be
// the exact decimal expansion rounded to precision digits. The grammar leaves
// only one way to write a decimal, so this determines the whole string.
// Returns FL_FLOAT_STRING_UT_RESULT_OK or the result code of the first failed check.
static int FlFloatStringUtVerifyPrecision(uint32_t bits, int precision, _In_ const FlFloatStringUtExactDecimal* exact)
{
	char shortestText[FL_FLOAT_STRING_UT_TEXT_SIZE];
	size_t shortestLength = FlFloatStringUtConvert(bits, shortestText);
	char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
	size_t length = FlFloatStringUtConvertWithPrecision(bits, precision, text);
	if (shortestLength == 0 || length == 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_CONTRACT;
	}
	int isSameAsShortest = length == shortestLength && memcmp(text, shortestText, length) == 0;
	if ((bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) == FL_FLOAT_STRING_UT_EXPONENT_MASK || (bits & ~FL_FLOAT_STRING_UT_SIGN_BIT) == 0)
	{
		return isSameAsShortest ? FL_FLOAT_STRING_UT_RESULT_OK : FL_FLOAT_STRING_UT_RESULT_SPECIAL;
	}

	FlFloatStringUtDecimal shortestDecimal;
	FlFloatStringUtDecimal decimal;
	if (!FlFloatStringUtParse(shortestLength, shortestText, &shortestDecimal) || !FlFloatStringUtParse(length, text, &decimal))
	{
		return FL_FLOAT_STRING_UT_RESULT_GRAMMAR;
	}
	if (decimal.isNegative != (int)(bits >> FL_FLOAT_STRING_UT_SIGN_SHIFT))
	{
		return FL_FLOAT_STRING_UT_RESULT_SIGN;
	}
	if (precision >= shortestDecimal.digitCount)
	{
		return isSameAsShortest ? FL_FLOAT_STRING_UT_RESULT_OK : FL_FLOAT_STRING_UT_RESULT_NOT_UNLIMITED;
	}
	if (decimal.digitCount > precision)
	{
		return FL_FLOAT_STRING_UT_RESULT_TOO_MANY_DIGITS;
	}
	FlFloatStringUtDecimal rounded;
	FlFloatStringUtRoundExactDecimal(exact, precision, &rounded);
	if (decimal.digitCount != rounded.digitCount || !FlFloatStringUtDecimalEquals(&decimal, rounded.digits, rounded.exponent))
	{
		return FL_FLOAT_STRING_UT_RESULT_NOT_ROUNDED;
	}
	return FL_FLOAT_STRING_UT_RESULT_OK;
}

// Verifies the strings written for the float with the given bits with every
// precision from firstPrecision to lastPrecision and prints a diagnostic line
// for the first few failures.
static void FlFloatStringUtVerifyPrecisionRange(uint32_t bits, int firstPrecision, int lastPrecision, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	FlFloatStringUtExactDecimal exact;
	memset(&exact, 0, sizeof(exact));
	int isFiniteNonzero = (bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) != FL_FLOAT_STRING_UT_EXPONENT_MASK && (bits & ~FL_FLOAT_STRING_UT_SIGN_BIT) != 0;
	int hasExpansion = !isFiniteNonzero || FlFloatStringUtGetExactDecimal(bits, &exact);
	for (int precision = firstPrecision; precision <= lastPrecision; precision++)
	{
		int result = hasExpansion ? FlFloatStringUtVerifyPrecision(bits, precision, &exact) : FL_FLOAT_STRING_UT_RESULT_EXPANSION;
		(*verifiedCount)++;
		if (result != FL_FLOAT_STRING_UT_RESULT_OK)
		{
			if (*failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
			{
				char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
				(void)FlFloatStringUtConvertWithPrecision(bits, precision, text);
				printf("  float bits 0x%08X precision %d failed check %d, string \"%s\"\n", (unsigned int)bits, precision, result, text);
			}
			(*failureCount)++;
		}
	}
}

// Checks that every sample is written as its expected string and that the
// string passes the precision checks.
static void FlFloatStringUtCheckPrecisionSamples(_Inout_ size_t* testCount, _Inout_ size_t* failCount, size_t sampleCount, _In_reads_(sampleCount) const FlFloatStringUtPrecisionSample* samples, _In_z_ const char* testName)
{
	for (size_t i = 0; i < sampleCount; i++)
	{
		char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
		size_t length = FlFloatStringUtConvertWithPrecision(samples[i].bits, samples[i].precision, text);
		int isExpected = length == strlen(samples[i].expected) && memcmp(text, samples[i].expected, length) == 0;
		if (!isExpected)
		{
			printf("  float bits 0x%08X precision %d: string \"%s\", expected \"%s\"\n", (unsigned int)samples[i].bits, samples[i].precision, text, samples[i].expected);
		}
		FL_UT_CHECK(isExpected, testName);
		size_t verifiedCount = 0;
		size_t failureCount = 0;
		FlFloatStringUtVerifyPrecisionRange(samples[i].bits, samples[i].precision, samples[i].precision, &verifiedCount, &failureCount);
		FL_UT_CHECK(verifiedCount == 1 && failureCount == 0, testName);
	}
}

// Well known values with every precision: the digits are rounded and not cut,
// zeros fill the places before the decimal point in fixed notation and a
// precision above the number of digits of the shortest string changes nothing.
static void FlFloatStringUtPrecisionKnownValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtPrecisionSample samples[] = {
		// Pi, shortest string 3.1415927.
		{ 0x40490FDBu, 1, "3" },
		{ 0x40490FDBu, 2, "3.1" },
		{ 0x40490FDBu, 3, "3.14" },
		{ 0x40490FDBu, 4, "3.142" },
		{ 0x40490FDBu, 5, "3.1416" },
		{ 0x40490FDBu, 6, "3.14159" },
		{ 0x40490FDBu, 7, "3.141593" },
		{ 0x40490FDBu, 8, "3.1415927" },
		{ 0x40490FDBu, 9, "3.1415927" },
		{ 0xC0490FDBu, 1, "-3" },
		{ 0xC0490FDBu, 3, "-3.14" },
		{ 0xC0490FDBu, 7, "-3.141593" },
		{ 0xC0490FDBu, 8, "-3.1415927" },
		// The base of the natural logarithm, shortest string 2.7182817.
		{ 0x402DF854u, 1, "3" },
		{ 0x402DF854u, 2, "2.7" },
		{ 0x402DF854u, 3, "2.72" },
		{ 0x402DF854u, 4, "2.718" },
		{ 0x402DF854u, 5, "2.7183" },
		{ 0x402DF854u, 6, "2.71828" },
		{ 0x402DF854u, 7, "2.718282" },
		{ 0x402DF854u, 8, "2.7182817" },
		// One third, shortest string 0.33333334.
		{ 0x3EAAAAABu, 1, "0.3" },
		{ 0x3EAAAAABu, 2, "0.33" },
		{ 0x3EAAAAABu, 3, "0.333" },
		{ 0x3EAAAAABu, 4, "0.3333" },
		{ 0x3EAAAAABu, 5, "0.33333" },
		{ 0x3EAAAAABu, 6, "0.333333" },
		{ 0x3EAAAAABu, 7, "0.3333333" },
		{ 0x3EAAAAABu, 8, "0.33333334" },
		// One tenth has a shortest string of one digit.
		{ 0x3DCCCCCDu, 1, "0.1" },
		{ 0x3DCCCCCDu, 9, "0.1" },
		// The largest finite float, shortest string 3.4028235e+38.
		{ 0x7F7FFFFFu, 1, "3e+38" },
		{ 0x7F7FFFFFu, 2, "3.4e+38" },
		{ 0x7F7FFFFFu, 3, "3.4e+38" },
		{ 0x7F7FFFFFu, 4, "3.403e+38" },
		{ 0x7F7FFFFFu, 5, "3.4028e+38" },
		{ 0x7F7FFFFFu, 6, "3.40282e+38" },
		{ 0x7F7FFFFFu, 7, "3.402823e+38" },
		{ 0x7F7FFFFFu, 8, "3.4028235e+38" },
		{ 0x7F7FFFFFu, 9, "3.4028235e+38" },
		{ 0xFF7FFFFFu, 1, "-3e+38" },
		{ 0xFF7FFFFFu, 7, "-3.402823e+38" },
		{ 0xFF7FFFFFu, 9, "-3.4028235e+38" },
		// The smallest normal float, shortest string 1.1754944e-38.
		{ 0x00800000u, 1, "1e-38" },
		{ 0x00800000u, 2, "1.2e-38" },
		{ 0x00800000u, 3, "1.18e-38" },
		{ 0x00800000u, 4, "1.175e-38" },
		{ 0x00800000u, 5, "1.1755e-38" },
		{ 0x00800000u, 6, "1.17549e-38" },
		{ 0x00800000u, 7, "1.175494e-38" },
		{ 0x00800000u, 8, "1.1754944e-38" },
		// Subnormal floats: the largest, the smallest and one with the shortest string 1.04488e-40.
		{ 0x007FFFFFu, 1, "1e-38" },
		{ 0x007FFFFFu, 4, "1.175e-38" },
		{ 0x007FFFFFu, 7, "1.175494e-38" },
		{ 0x007FFFFFu, 8, "1.1754942e-38" },
		{ 0x00000001u, 1, "1e-45" },
		{ 0x00000001u, 5, "1e-45" },
		{ 0x00000001u, 9, "1e-45" },
		{ 0x80000001u, 3, "-1e-45" },
		{ 0x00012345u, 1, "1e-40" },
		{ 0x00012345u, 2, "1e-40" },
		{ 0x00012345u, 3, "1.04e-40" },
		{ 0x00012345u, 4, "1.045e-40" },
		{ 0x00012345u, 5, "1.0449e-40" },
		{ 0x00012345u, 6, "1.04488e-40" },
		{ 0x00012345u, 9, "1.04488e-40" },
		// A string of the maximum length, 1.00000005e+15.
		{ 0x58635FAAu, 1, "1e+15" },
		{ 0x58635FAAu, 7, "1e+15" },
		{ 0x58635FAAu, 8, "1.0000001e+15" },
		{ 0x58635FAAu, 9, "1.00000005e+15" },
		// Shortest string 6.62607e-34.
		{ 0x085C305Fu, 1, "7e-34" },
		{ 0x085C305Fu, 2, "6.6e-34" },
		{ 0x085C305Fu, 3, "6.63e-34" },
		{ 0x085C305Fu, 4, "6.626e-34" },
		{ 0x085C305Fu, 5, "6.6261e-34" },
		{ 0x085C305Fu, 6, "6.62607e-34" },
		// Fixed notation with digits on both sides of the decimal point, shortest string 123456.79.
		{ 0x47F12065u, 1, "100000" },
		{ 0x47F12065u, 2, "120000" },
		{ 0x47F12065u, 3, "123000" },
		{ 0x47F12065u, 4, "123500" },
		{ 0x47F12065u, 5, "123460" },
		{ 0x47F12065u, 6, "123457" },
		{ 0x47F12065u, 7, "123456.8" },
		{ 0x47F12065u, 8, "123456.79" },
		// Shortest string 1234567.9.
		{ 0x4996B43Fu, 1, "1000000" },
		{ 0x4996B43Fu, 2, "1200000" },
		{ 0x4996B43Fu, 3, "1230000" },
		{ 0x4996B43Fu, 4, "1235000" },
		{ 0x4996B43Fu, 5, "1234600" },
		{ 0x4996B43Fu, 6, "1234570" },
		{ 0x4996B43Fu, 7, "1234568" },
		{ 0x4996B43Fu, 8, "1234567.9" },
		// Shortest string 12345.679.
		{ 0x4640E6B7u, 1, "10000" },
		{ 0x4640E6B7u, 2, "12000" },
		{ 0x4640E6B7u, 3, "12300" },
		{ 0x4640E6B7u, 4, "12350" },
		{ 0x4640E6B7u, 5, "12346" },
		{ 0x4640E6B7u, 6, "12345.7" },
		{ 0x4640E6B7u, 7, "12345.68" },
		{ 0x4640E6B7u, 8, "12345.679" },
		// Fixed notation with a zero before the decimal point, shortest string 0.00012345679.
		{ 0x3901742Eu, 1, "0.0001" },
		{ 0x3901742Eu, 2, "0.00012" },
		{ 0x3901742Eu, 3, "0.000123" },
		{ 0x3901742Eu, 4, "0.0001235" },
		{ 0x3901742Eu, 5, "0.00012346" },
		{ 0x3901742Eu, 6, "0.000123457" },
		{ 0x3901742Eu, 7, "0.0001234568" },
		{ 0x3901742Eu, 8, "0.00012345679" },
		// Scientific notation next to the limits of fixed notation, shortest strings 1.2345679e+07 and 1.2345679e-05.
		{ 0x4B3C614Fu, 1, "1e+07" },
		{ 0x4B3C614Fu, 2, "1.2e+07" },
		{ 0x4B3C614Fu, 3, "1.23e+07" },
		{ 0x4B3C614Fu, 4, "1.235e+07" },
		{ 0x4B3C614Fu, 5, "1.2346e+07" },
		{ 0x4B3C614Fu, 6, "1.23457e+07" },
		{ 0x4B3C614Fu, 7, "1.234568e+07" },
		{ 0x4B3C614Fu, 8, "1.2345679e+07" },
		{ 0x374F204Au, 1, "1e-05" },
		{ 0x374F204Au, 2, "1.2e-05" },
		{ 0x374F204Au, 3, "1.23e-05" },
		{ 0x374F204Au, 4, "1.235e-05" },
		{ 0x374F204Au, 5, "1.2346e-05" },
		{ 0x374F204Au, 6, "1.23457e-05" },
		{ 0x374F204Au, 7, "1.234568e-05" },
		{ 0x374F204Au, 8, "1.2345679e-05" },
		// Shortest strings 2.9979245e+08 and 6.0221406e+23.
		{ 0x4D8EF3C2u, 1, "3e+08" },
		{ 0x4D8EF3C2u, 3, "3e+08" },
		{ 0x4D8EF3C2u, 4, "2.998e+08" },
		{ 0x4D8EF3C2u, 5, "2.9979e+08" },
		{ 0x4D8EF3C2u, 6, "2.99792e+08" },
		{ 0x4D8EF3C2u, 7, "2.997924e+08" },
		{ 0x4D8EF3C2u, 8, "2.9979245e+08" },
		{ 0x66FF0C2Eu, 1, "6e+23" },
		{ 0x66FF0C2Eu, 2, "6e+23" },
		{ 0x66FF0C2Eu, 3, "6.02e+23" },
		{ 0x66FF0C2Eu, 4, "6.022e+23" },
		{ 0x66FF0C2Eu, 5, "6.0221e+23" },
		{ 0x66FF0C2Eu, 6, "6.02214e+23" },
		{ 0x66FF0C2Eu, 7, "6.022141e+23" },
		{ 0x66FF0C2Eu, 8, "6.0221406e+23" }
	};
	FlFloatStringUtCheckPrecisionSamples(testCount, failCount, sizeof(samples) / sizeof(samples[0]), samples, "FlFloatStringUtPrecisionKnownValues");
}

// Floats whose exact value is halfway between two decimals of precision
// digits. They must be rounded to the decimal with the even last digit. The
// comment of each sample is the exact value of the float.
static void FlFloatStringUtPrecisionTies(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtPrecisionSample samples[] = {
		{ 0x40200000u, 1, "2" }, // 2.5
		{ 0x40600000u, 1, "4" }, // 3.5
		{ 0x3FC00000u, 1, "2" }, // 1.5
		{ 0x3E800000u, 1, "0.2" }, // 0.25
		{ 0x3F400000u, 1, "0.8" }, // 0.75
		{ 0x41080000u, 1, "8" }, // 8.5
		{ 0x41180000u, 1, "10" }, // 9.5
		{ 0xC0200000u, 1, "-2" }, // -2.5
		{ 0xC0600000u, 1, "-4" }, // -3.5
		{ 0x4BBEBC20u, 1, "2e+07" }, // 25000000
		{ 0x4C0583B0u, 1, "4e+07" }, // 35000000
		{ 0x4F1502F9u, 1, "2e+09" }, // 2500000000
		{ 0x4B10F560u, 1, "1e+07" }, // 9500000
		{ 0x3E000000u, 2, "0.12" }, // 0.125
		{ 0xBE000000u, 2, "-0.12" }, // -0.125
		{ 0x3EC00000u, 2, "0.38" }, // 0.375
		{ 0x3D800000u, 2, "0.062" }, // 0.0625
		{ 0x3FA00000u, 2, "1.2" }, // 1.25
		{ 0x42C70000u, 2, "100" }, // 99.5
		{ 0x44834000u, 2, "1000" }, // 1050
		{ 0x49802C80u, 2, "1000000" }, // 1050000
		{ 0x4B2037A0u, 2, "1e+07" }, // 10500000
		{ 0x3E400000u, 3, "0.188" }, // 0.1875
		{ 0x3F900000u, 3, "1.12" }, // 1.125
		{ 0x42C90000u, 3, "100" }, // 100.5
		{ 0x42CB0000u, 3, "102" }, // 101.5
		{ 0x447B4000u, 3, "1000" }, // 1005
		{ 0x3F880000u, 4, "1.062" }, // 1.0625
		{ 0x447A2000u, 4, "1000" }, // 1000.5
		{ 0x3F840000u, 5, "1.0312" }, // 1.03125
		{ 0x447A1000u, 5, "1000.2" }, // 1000.25
		{ 0x3F820000u, 6, "1.01562" }, // 1.015625
		{ 0x3A800000u, 6, "0.000976562" }, // 0.0009765625
		{ 0x447A0800u, 6, "1000.12" }, // 1000.125
		{ 0x4B18967Bu, 6, "1e+07" }, // 9999995
		{ 0x3F810000u, 7, "1.007812" }, // 1.0078125
		{ 0x3A000000u, 7, "0.0004882812" }, // 0.00048828125
		{ 0x447A0400u, 7, "1000.062" }, // 1000.0625
		{ 0x49742408u, 7, "1000000" }, // 1000000.5
		{ 0x4A800001u, 7, "4194304" }, // 4194304.5
		{ 0x4A800003u, 7, "4194306" }, // 4194305.5
		{ 0x4AFFFFFFu, 7, "8388608" }, // 8388607.5
		{ 0x4B7FFFFFu, 7, "1.677722e+07" }, // 16777215
		{ 0x4B189685u, 7, "1e+07" }, // 10000005
		{ 0x447A0200u, 8, "1000.0312" }, // 1000.03125
		{ 0x49742404u, 8, "1000000.2" } // 1000000.25
	};
	FlFloatStringUtCheckPrecisionSamples(testCount, failCount, sizeof(samples) / sizeof(samples[0]), samples, "FlFloatStringUtPrecisionTies");
}

// Floats whose shortest string is halfway between two decimals of precision
// digits while the exact value is not. The rounding must follow the exact
// value, which is on one side of the shortest string, and not the shortest
// string. The comment of each sample is the shortest string and whether the
// exact value is below or above it.
static void FlFloatStringUtPrecisionHalfwayShortest(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtPrecisionSample samples[] = {
		// Values that look like ties when they are written in decimal.
		{ 0x3EB33333u, 1, "0.3" }, // 0.35 below
		{ 0xBEB33333u, 1, "-0.3" }, // -0.35 below
		{ 0x3E19999Au, 1, "0.2" }, // 0.15 above
		{ 0xBE19999Au, 1, "-0.2" }, // -0.15 above
		{ 0x3EE66666u, 1, "0.4" }, // 0.45 below
		{ 0x3F0CCCCDu, 1, "0.6" }, // 0.55 above
		{ 0x3F266666u, 1, "0.6" }, // 0.65 below
		{ 0x3F59999Au, 1, "0.9" }, // 0.85 above
		{ 0x3F733333u, 1, "0.9" }, // 0.95 below
		{ 0x3C75C28Fu, 1, "0.01" }, // 0.015 below
		{ 0x3CCCCCCDu, 1, "0.03" }, // 0.025 above
		{ 0x38C73ABDu, 1, "0.0001" }, // 9.5e-05 above
		{ 0x3F866666u, 2, "1" }, // 1.05 below
		{ 0x3F933333u, 2, "1.1" }, // 1.15 below
		{ 0x402B3333u, 3, "2.67" }, // 2.675 below
		{ 0x3F80A3D7u, 3, "1" }, // 1.005 below
		{ 0x7F7FFFFFu, 7, "3.402823e+38" }, // 3.4028235e+38 below
		{ 0x4D8EF3C2u, 7, "2.997924e+08" }, // 2.9979245e+08 below
		{ 0x58635FAAu, 8, "1.0000001e+15" }, // 1.00000005e+15 above
		// Subnormal floats.
		{ 0x0000000Bu, 1, "2e-44" }, // 1.5e-44 above
		{ 0x8000000Bu, 1, "-2e-44" }, // -1.5e-44 above
		{ 0x00000020u, 1, "4e-44" }, // 4.5e-44 below
		{ 0x0000004Bu, 2, "1.1e-43" }, // 1.05e-43 above
		{ 0x00000052u, 2, "1.1e-43" }, // 1.15e-43 below
		{ 0x000002CDu, 3, "1e-42" }, // 1.005e-42 below
		{ 0x000002EAu, 3, "1.05e-42" }, // 1.045e-42 above
		{ 0x00001BE4u, 4, "1.001e-41" }, // 1.0005e-41 above
		{ 0x00001BF2u, 4, "1.002e-41" }, // 1.0025e-41 below
		{ 0x000116C6u, 5, "1.0001e-40" }, // 1.00005e-40 above
		{ 0x000116CDu, 5, "1.0001e-40" }, // 1.00015e-40 below
		{ 0x000AE3AAu, 6, "1.00003e-39" }, // 1.000025e-39 above
		{ 0x000AE3BFu, 6, "1.00005e-39" }, // 1.000055e-39 below
		{ 0x006CE3F2u, 7, "1e-38" }, // 1.0000005e-38 below
		{ 0x006CE416u, 7, "1.000006e-38" }, // 1.0000055e-38 above
		// Small normal floats.
		{ 0x0DAA5F4Bu, 2, "1e-30" }, // 1.05e-30 below
		{ 0x0DBA9922u, 2, "1.2e-30" }, // 1.15e-30 above
		{ 0x0DA24295u, 6, "1e-30" }, // 1.000005e-30 below
		{ 0x0DA2436Au, 6, "1.00003e-30" }, // 1.000025e-30 above
		{ 0x0DA24269u, 8, "1.0000008e-30" }, // 1.00000085e-30 below
		{ 0x0DA2428Au, 8, "1.000004e-30" }, // 1.00000395e-30 above
		{ 0x1E3CE50Fu, 7, "1.000001e-20" }, // 1.0000005e-20 above
		{ 0x1E3CE527u, 7, "1.000002e-20" }, // 1.0000025e-20 below
		{ 0x1E3CE509u, 8, "1e-20" }, // 1.00000005e-20 below
		{ 0x1E3CE50Eu, 8, "1.0000005e-20" }, // 1.00000045e-20 above
		{ 0x2EDD0078u, 3, "1e-10" }, // 1.005e-10 below
		{ 0x2EDF336Cu, 3, "1.02e-10" }, // 1.015e-10 above
		{ 0x2EDBE701u, 8, "1.0000002e-10" }, // 1.00000015e-10 above
		{ 0x2EDBE70Bu, 8, "1.0000008e-10" }, // 1.00000085e-10 below
		{ 0x3727C5B2u, 7, "1.000001e-05" }, // 1.0000005e-05 above
		{ 0x3727C824u, 7, "1.000057e-05" }, // 1.0000575e-05 below
		{ 0x3727C5AFu, 8, "1.0000002e-05" }, // 1.00000025e-05 below
		{ 0x3727C5F1u, 8, "1.0000063e-05" }, // 1.00000625e-05 above
		// Floats written in fixed notation.
		{ 0x3A83141Cu, 5, "0.001" }, // 0.00100005 below
		{ 0x3A834316u, 5, "0.0010015" }, // 0.00100145 above
		{ 0x3A831273u, 7, "0.001000001" }, // 0.0010000005 above
		{ 0x3A831284u, 7, "0.001000002" }, // 0.0010000025 below
		{ 0x3F801062u, 4, "1" }, // 1.0005 below
		{ 0x3F803127u, 4, "1.002" }, // 1.0015 above
		{ 0x3F80002Au, 6, "1.00001" }, // 1.000005 above
		{ 0x3F800179u, 6, "1.00004" }, // 1.000045 below
		{ 0x3F800004u, 7, "1" }, // 1.0000005 below
		{ 0x3F80000Du, 7, "1.000002" }, // 1.0000015 above
		{ 0x447A0333u, 5, "1000" }, // 1000.05 below
		{ 0x447A099Au, 5, "1000.2" }, // 1000.15 above
		{ 0x447A0009u, 8, "1000.0005" }, // 1000.00055 below
		{ 0x447A000Eu, 8, "1000.0009" }, // 1000.00085 above
		// Large floats.
		{ 0x501C7652u, 2, "1e+10" }, // 1.05e+10 below
		{ 0x502B5D05u, 2, "1.2e+10" }, // 1.15e+10 above
		{ 0x501502FEu, 7, "1.000001e+10" }, // 1.0000005e+10 above
		{ 0x50150311u, 7, "1.000002e+10" }, // 1.0000025e+10 below
		{ 0x60AD78F2u, 8, "1.0000005e+20" }, // 1.00000055e+20 below
		{ 0x60AD78FAu, 8, "1.0000013e+20" }, // 1.00000125e+20 above
		{ 0x7149F2D5u, 8, "1.0000008e+30" }, // 1.00000085e+30 below
		{ 0x7149F2DDu, 8, "1.0000015e+30" }, // 1.00000145e+30 above
		{ 0x7E9DFC87u, 2, "1e+38" }, // 1.05e+38 below
		{ 0x7EAD0864u, 2, "1.2e+38" }, // 1.15e+38 above
		{ 0x7E96769Eu, 7, "1e+38" }, // 1.0000005e+38 below
		{ 0x7E9676B2u, 7, "1.000003e+38" } // 1.0000025e+38 above
	};
	FlFloatStringUtCheckPrecisionSamples(testCount, failCount, sizeof(samples) / sizeof(samples[0]), samples, "FlFloatStringUtPrecisionHalfwayShortest");
}

// Rounding up to the next power of ten, which can change the notation, and
// the removal of the zeros that rounding leaves at the end. The comment of
// each group is the shortest string of the float.
static void FlFloatStringUtPrecisionCarry(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtPrecisionSample samples[] = {
		// 9.999999
		{ 0x411FFFFFu, 1, "10" },
		{ 0x411FFFFFu, 6, "10" },
		{ 0x411FFFFFu, 7, "9.999999" },
		{ 0xC11FFFFFu, 3, "-10" },
		// 9999.999 and 99999.99
		{ 0x461C3FFFu, 3, "10000" },
		{ 0x461C3FFFu, 6, "10000" },
		{ 0x461C3FFFu, 7, "9999.999" },
		{ 0x47C34FFFu, 2, "100000" },
		{ 0x47C34FFFu, 6, "100000" },
		{ 0x47C34FFFu, 7, "99999.99" },
		// 999999.94
		{ 0x497423FFu, 1, "1000000" },
		{ 0x497423FFu, 6, "1000000" },
		{ 0x497423FFu, 7, "999999.9" },
		{ 0x497423FFu, 8, "999999.94" },
		// 9999999 is rounded up from fixed notation to scientific notation.
		{ 0x4B18967Fu, 1, "1e+07" },
		{ 0x4B18967Fu, 6, "1e+07" },
		{ 0x4B18967Fu, 7, "9999999" },
		{ 0x4B18967Bu, 5, "1e+07" },
		{ 0x4B18967Bu, 7, "9999995" },
		// 9.999999e-05 and 9.9999e-05 are rounded up from scientific notation to fixed notation.
		{ 0x38D1B716u, 1, "0.0001" },
		{ 0x38D1B716u, 6, "0.0001" },
		{ 0x38D1B716u, 7, "9.999999e-05" },
		{ 0x38D1B68Eu, 4, "0.0001" },
		{ 0x38D1B68Eu, 5, "9.9999e-05" },
		// 0.99999994 and 1.0000001
		{ 0x3F7FFFFFu, 1, "1" },
		{ 0x3F7FFFFFu, 6, "1" },
		{ 0x3F7FFFFFu, 7, "0.9999999" },
		{ 0x3F7FFFFFu, 8, "0.99999994" },
		{ 0x3F800001u, 1, "1" },
		{ 0x3F800001u, 7, "1" },
		{ 0x3F800001u, 8, "1.0000001" },
		// 9.999999e+10, 9.999999e-10 and 9.999999e+37: the exponent of scientific notation is incremented.
		{ 0x51BA43B6u, 1, "1e+11" },
		{ 0x51BA43B6u, 6, "1e+11" },
		{ 0x51BA43B6u, 7, "9.999999e+10" },
		{ 0x3089705Eu, 1, "1e-09" },
		{ 0x3089705Eu, 6, "1e-09" },
		{ 0x3089705Eu, 7, "9.999999e-10" },
		{ 0x7E967698u, 1, "1e+38" },
		{ 0x7E967698u, 6, "1e+38" },
		{ 0x7E967698u, 7, "9.999999e+37" },
		// 9.99999e-39 is a subnormal float that is rounded up to 1e-38.
		{ 0x006CE3E7u, 5, "1e-38" },
		{ 0x006CE3E7u, 6, "9.99999e-39" }
	};
	FlFloatStringUtCheckPrecisionSamples(testCount, failCount, sizeof(samples) / sizeof(samples[0]), samples, "FlFloatStringUtPrecisionCarry");
}

// A precision of FL_FLOAT_STRING_UNLIMITED_PRECISION or more sets no limit:
// the strings written with such precisions are the same as the string of the
// other tests, for bit patterns spread evenly over all floats.
static void FlFloatStringUtPrecisionUnlimited(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const int precisions[] = { FL_FLOAT_STRING_UNLIMITED_PRECISION, FL_FLOAT_STRING_UNLIMITED_PRECISION + 1, FL_FLOAT_STRING_UT_LARGE_PRECISION, INT_MAX };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (uint64_t bitPattern = 0; bitPattern < FL_FLOAT_STRING_UT_BIT_PATTERN_COUNT; bitPattern += FL_FLOAT_STRING_UT_SWEEP_STRIDE)
	{
		uint32_t bits = (uint32_t)bitPattern;
		char shortestText[FL_FLOAT_STRING_UT_TEXT_SIZE];
		size_t shortestLength = FlFloatStringUtConvert(bits, shortestText);
		for (size_t n = sizeof(precisions) / sizeof(precisions[0]), i = 0; i < n; i++)
		{
			char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
			size_t length = FlFloatStringUtConvertWithPrecision(bits, precisions[i], text);
			verifiedCount++;
			if (length == 0 || length != shortestLength || memcmp(text, shortestText, length) != 0)
			{
				if (failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
				{
					printf("  float bits 0x%08X precision %d: string \"%s\", expected \"%s\"\n", (unsigned int)bits, precisions[i], text, shortestText);
				}
				failureCount++;
			}
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtPrecisionUnlimited_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtPrecisionUnlimited");
}

// The precision has no effect on zeros, infinities and NaNs.
static void FlFloatStringUtPrecisionSpecialValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtKnownBits specialBits[] = {
		{ 0x00000000u, "0" },
		{ 0x80000000u, "-0" },
		{ 0x7F800000u, "inf" },
		{ 0xFF800000u, "-inf" },
		{ 0x7FC00000u, "nan" },
		{ 0xFFC00000u, "nan" },
		{ 0x7F800001u, "nan" },
		{ 0xFFFFFFFFu, "nan" }
	};
	static const int precisions[] = { 1, 2, 3, 4, 5, 6, 7, 8, FL_FLOAT_STRING_UNLIMITED_PRECISION, FL_FLOAT_STRING_UT_LARGE_PRECISION, INT_MAX };
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		for (size_t precisionCount = sizeof(precisions) / sizeof(precisions[0]), precisionIndex = 0; precisionIndex < precisionCount; precisionIndex++)
		{
			char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
			size_t length = FlFloatStringUtConvertWithPrecision(specialBits[i].bits, precisions[precisionIndex], text);
			int isExpected = length == strlen(specialBits[i].expected) && memcmp(text, specialBits[i].expected, length) == 0;
			if (!isExpected)
			{
				printf("  float bits 0x%08X precision %d: string \"%s\", expected \"%s\"\n", (unsigned int)specialBits[i].bits, precisions[precisionIndex], text, specialBits[i].expected);
			}
			FL_UT_CHECK(isExpected, "FlFloatStringUtPrecisionSpecialValues");
		}
	}
}

// The precision checks with every precision for boundary significands and
// pseudo-random significands of every exponent, which includes every power
// of two with its neighbours and subnormal floats, and for the smallest
// subnormal floats.
static void FlFloatStringUtPrecisionProperties(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint32_t boundarySignificands[] = {
		0x000000u, 0x000001u, 0x000002u, 0x000003u, 0x3FFFFFu, 0x400000u, 0x400001u,
		0x2AAAAAu, 0x555555u, 0x7FFFFDu, 0x7FFFFEu, 0x7FFFFFu };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (uint32_t rawExponent = 0; rawExponent <= FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint32_t exponentBits = rawExponent << FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT;
		for (size_t n = sizeof(boundarySignificands) / sizeof(boundarySignificands[0]), i = 0; i < n; i++)
		{
			FlFloatStringUtVerifyPrecisionRange(exponentBits | boundarySignificands[i], FL_FLOAT_STRING_UT_MIN_PRECISION, FL_FLOAT_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
		}
		for (size_t i = 0; i < FL_FLOAT_STRING_UT_PRECISION_RANDOM_SIGNIFICANDS_PER_EXPONENT; i++)
		{
			uint32_t randomValue = FlFloatStringUtNextRandom(&randomState);
			uint32_t bits = exponentBits | (randomValue & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_FLOAT_STRING_UT_SIGN_BIT);
			FlFloatStringUtVerifyPrecisionRange(bits, FL_FLOAT_STRING_UT_MIN_PRECISION, FL_FLOAT_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
		}
	}
	for (uint32_t significand = 1; significand <= FL_FLOAT_STRING_UT_SUBNORMAL_RANGE_COUNT; significand++)
	{
		FlFloatStringUtVerifyPrecisionRange(significand, FL_FLOAT_STRING_UT_MIN_PRECISION, FL_FLOAT_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtPrecisionProperties_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtPrecisionProperties");
}

// The precision checks with every precision for runs of consecutive floats
// in the ranges where many floats need nine digits, which are the floats
// that a precision of eight shortens.
static void FlFloatStringUtPrecisionNineDigitRanges(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint32_t rangeFirstBits[] = {
		FL_FLOAT_STRING_UT_ONE_TEN_THOUSANDTH_BITS, FL_FLOAT_STRING_UT_ONE_THOUSAND_BITS, FL_FLOAT_STRING_UT_TEN_TO_POWER_15_BITS,
		FL_FLOAT_STRING_UT_TEN_TO_POWER_15_BITS | FL_FLOAT_STRING_UT_SIGN_BIT };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (size_t n = sizeof(rangeFirstBits) / sizeof(rangeFirstBits[0]), i = 0; i < n; i++)
	{
		for (uint32_t offset = 0; offset < FL_FLOAT_STRING_UT_NINE_DIGIT_RANGE_COUNT; offset++)
		{
			FlFloatStringUtVerifyPrecisionRange(rangeFirstBits[i] + offset, FL_FLOAT_STRING_UT_MIN_PRECISION, FL_FLOAT_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
		}
	}
	FL_UT_CHECK(verifiedCount == FL_FLOAT_STRING_UT_NINE_DIGIT_RANGES * (size_t)FL_FLOAT_STRING_UT_NINE_DIGIT_RANGE_COUNT * FL_FLOAT_STRING_UNLIMITED_PRECISION, "FlFloatStringUtPrecisionNineDigitRanges_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtPrecisionNineDigitRanges");
}

// The precision checks with every precision for bit patterns spread evenly
// over all floats, including zeros, infinities and NaNs.
static void FlFloatStringUtPrecisionSweep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (uint64_t bitPattern = 0; bitPattern < FL_FLOAT_STRING_UT_BIT_PATTERN_COUNT; bitPattern += FL_FLOAT_STRING_UT_PRECISION_SWEEP_STRIDE)
	{
		FlFloatStringUtVerifyPrecisionRange((uint32_t)bitPattern, FL_FLOAT_STRING_UT_MIN_PRECISION, FL_FLOAT_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtPrecisionSweep_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtPrecisionSweep");
}

// ---------------------------------------------------------------------------
// FlStringToFloat
// ---------------------------------------------------------------------------

// The bits of the NaN that FlStringToFloat returns for a string that is not a number.
#define FL_FLOAT_STRING_UT_NOT_A_NUMBER_BITS 0x7FC00000u
#define FL_FLOAT_STRING_UT_INFINITY_BITS 0x7F800000u
#define FL_FLOAT_STRING_UT_MAX_FINITE_BITS 0x7F7FFFFFu
#define FL_FLOAT_STRING_UT_MIN_NORMAL_BITS 0x00800000u
// Returned by FlFloatStringUtToFloatBits when the result depended on the
// characters that follow the string. FlStringToFloat never returns these bits.
#define FL_FLOAT_STRING_UT_CONTRACT_FAILURE_BITS 0xFFFFFFFFu
// 2^128, the value that would follow the largest finite float.
#define FL_FLOAT_STRING_UT_TWO_TO_POWER_128 340282366920938463463374607431768211456.0

// Size of the buffers of the strings that the tests build. Strings that are
// shorter than this are also converted from guarded buffers and with strtof.
#define FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE 640
// Number of characters placed after a string in a guarded buffer and the number of different guards.
#define FL_FLOAT_STRING_UT_GUARD_LENGTH 24
#define FL_FLOAT_STRING_UT_GUARD_COUNT 3
// Number of characters of a string printed in a diagnostic line.
#define FL_FLOAT_STRING_UT_PRINTED_LENGTH 100

// The notations that FlFloatStringUtFormatDecimal writes.
#define FL_FLOAT_STRING_UT_NOTATION_SCIENTIFIC 0
#define FL_FLOAT_STRING_UT_NOTATION_FIXED 1
#define FL_FLOAT_STRING_UT_NOTATION_INTEGER_MANTISSA 2
#define FL_FLOAT_STRING_UT_NOTATION_SHIFTED 3
#define FL_FLOAT_STRING_UT_NOTATION_COUNT 4
// The characters before the digits in the shifted notation, the number of
// them and the number of places they move the decimal point.
#define FL_FLOAT_STRING_UT_SHIFTED_PREFIX "000.00"
#define FL_FLOAT_STRING_UT_SHIFTED_PREFIX_LENGTH 6
#define FL_FLOAT_STRING_UT_SHIFTED_PLACES 3
// Upper limit for the length of the exponent part that FlFloatStringUtFormatDecimal writes.
#define FL_FLOAT_STRING_UT_EXPONENT_PART_SIZE 16

// The variants of the digits of a midpoint that FlFloatStringUtVerifyMidpoint converts.
#define FL_FLOAT_STRING_UT_VARIANT_EXACT 0
#define FL_FLOAT_STRING_UT_VARIANT_EXACT_WITH_ZEROS 1
#define FL_FLOAT_STRING_UT_VARIANT_ABOVE_FAR 2
#define FL_FLOAT_STRING_UT_VARIANT_ABOVE_NEAR 3
#define FL_FLOAT_STRING_UT_VARIANT_BELOW 4
#define FL_FLOAT_STRING_UT_VARIANT_COUNT 5
// Numbers of digits appended to the digits of a midpoint in the variants.
#define FL_FLOAT_STRING_UT_VARIANT_ZERO_COUNT 50
#define FL_FLOAT_STRING_UT_VARIANT_FAR_ZERO_COUNT 100
#define FL_FLOAT_STRING_UT_VARIANT_NINE_COUNT 30
#define FL_FLOAT_STRING_UT_VARIANT_DIGITS_SIZE 256
// The least number of digits before the one that is appended right after the
// digits of a midpoint. A unit in the next digit is then at most 10^-9 of
// the midpoint, which is less than the distance between two floats.
#define FL_FLOAT_STRING_UT_VARIANT_MIN_DIGIT_COUNT 9
// Numbers of the floats whose midpoints are verified.
#define FL_FLOAT_STRING_UT_MIDPOINT_RANDOM_SIGNIFICANDS_PER_EXPONENT 6
#define FL_FLOAT_STRING_UT_MIDPOINT_SUBNORMAL_COUNT 300u
#define FL_FLOAT_STRING_UT_MIDPOINT_NORMAL_BOUNDARY_COUNT 150u

// Numbers of characters in the strings of the range limit and long input tests.
#define FL_FLOAT_STRING_UT_RANGE_ZERO_COUNT 400
#define FL_FLOAT_STRING_UT_LONG_DIGIT_COUNT 100000
// Number of characters around the long run of digits in the long input test.
#define FL_FLOAT_STRING_UT_LONG_EXTRA_SIZE 32

// Distance between the bit patterns printed with printf in the printf round
// trip test. The stride is odd, so the sweep visits every exponent with
// varying significand bits.
#define FL_FLOAT_STRING_UT_PRINTF_SWEEP_STRIDE 1048583u
// Number of digits after the decimal point that prints every float exactly in fixed notation.
#define FL_FLOAT_STRING_UT_FIXED_FRACTION_DIGIT_COUNT 150
#define FL_FLOAT_STRING_UT_FIXED_TEXT_SIZE 256
// Number of digits after the first one that identifies every float in scientific notation.
#define FL_FLOAT_STRING_UT_ROUND_TRIP_FRACTION_DIGIT_COUNT 8

// The random decimal strings: the number of them and the limits of their parts.
#define FL_FLOAT_STRING_UT_RANDOM_DECIMAL_COUNT 200000u
#define FL_FLOAT_STRING_UT_RANDOM_MAX_DIGIT_COUNT 40u
#define FL_FLOAT_STRING_UT_RANDOM_MIN_EXPONENT (-60)
#define FL_FLOAT_STRING_UT_RANDOM_EXPONENT_RANGE 111u
#define FL_FLOAT_STRING_UT_RANDOM_SIGN_CHOICES 3u
#define FL_FLOAT_STRING_UT_RANDOM_EXPONENT_CHOICES 4u
#define FL_FLOAT_STRING_UT_RANDOM_TEXT_SIZE 64

// Gives the length and the pointer of a string literal for the initializer of
// a sample. The length includes null characters that are written inside the literal.
#define FL_FLOAT_STRING_UT_LITERAL(literal) sizeof(literal) - 1, literal

typedef struct
{
	size_t length;
	const char* text;
	uint32_t expectedBits;
} FlFloatStringUtToFloatSample;

typedef struct
{
	size_t length;
	const char* text;
} FlFloatStringUtText;

// A string of the long input test: the null terminated prefix,
// FL_FLOAT_STRING_UT_LONG_DIGIT_COUNT times the repeated digit and the null
// terminated suffix, with the bits of the float that the string must give.
typedef struct
{
	const char* prefix;
	char repeatedDigit;
	const char* suffix;
	uint32_t expectedBits;
} FlFloatStringUtLongSample;

// Converts the string to a float with FlStringToFloat and returns the bits of
// the float. A string shorter than FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE is
// also converted from buffers where it is followed by digits, by a fraction
// and an exponent and by letters. All of these continue some numbers, so a
// conversion that reads beyond the length gives a different float, in which
// case FL_FLOAT_STRING_UT_CONTRACT_FAILURE_BITS is returned.
static uint32_t FlFloatStringUtToFloatBits(size_t length, _In_reads_(length) const char* text)
{
	static const char guards[FL_FLOAT_STRING_UT_GUARD_COUNT][FL_FLOAT_STRING_UT_GUARD_LENGTH + 1] = {
		"777777777777777777777777",
		".25e+3.25e+3.25e+3.25e+3",
		"inityinityinityinityinit" };
	uint32_t bits = FlFloatStringUtToBits(FlStringToFloat(length, text));
	if (length < FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE)
	{
		char buffer[FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE + FL_FLOAT_STRING_UT_GUARD_LENGTH];
		memcpy(buffer, text, length);
		for (size_t i = 0; i < FL_FLOAT_STRING_UT_GUARD_COUNT; i++)
		{
			memcpy(buffer + length, guards[i], FL_FLOAT_STRING_UT_GUARD_LENGTH);
			if (FlFloatStringUtToBits(FlStringToFloat(length, buffer)) != bits)
			{
				return FL_FLOAT_STRING_UT_CONTRACT_FAILURE_BITS;
			}
		}
	}
	return bits;
}

// Converts the string to a float with strtof and returns the bits of the
// float. The string must be shorter than FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE
// and must not contain null characters. The test program never changes the
// locale, so strtof uses the "C" locale.
static uint32_t FlFloatStringUtStrtofBits(size_t length, _In_reads_(length) const char* text)
{
	char buffer[FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE];
	if (length >= sizeof(buffer))
	{
		return FL_FLOAT_STRING_UT_CONTRACT_FAILURE_BITS;
	}
	memcpy(buffer, text, length);
	buffer[length] = 0;
	return FlFloatStringUtToBits(strtof(buffer, NULL));
}

// Prints a diagnostic line for a string that was not converted as expected.
static void FlFloatStringUtPrintToFloatFailure(_In_z_ const char* description, size_t length, _In_reads_(length) const char* text, uint32_t bits, uint32_t expectedBits)
{
	int printedLength = (int)((length < FL_FLOAT_STRING_UT_PRINTED_LENGTH) ? length : FL_FLOAT_STRING_UT_PRINTED_LENGTH);
	printf("  %s: string \"%.*s\" of length %zu gave float bits 0x%08X, expected 0x%08X\n", description, printedLength, text, length, (unsigned int)bits, (unsigned int)expectedBits);
}

// Converts the string with FlStringToFloat and counts the conversion, and
// counts it as a failure when the float does not have the expected bits. A
// diagnostic line is printed for the first few failures.
static void FlFloatStringUtExpectToFloat(size_t length, _In_reads_(length) const char* text, uint32_t expectedBits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	uint32_t bits = FlFloatStringUtToFloatBits(length, text);
	(*verifiedCount)++;
	if (bits != expectedBits)
	{
		if (*failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
		{
			FlFloatStringUtPrintToFloatFailure("FlStringToFloat", length, text, bits, expectedBits);
		}
		(*failureCount)++;
	}
}

// Verifies that every sample of the table is converted to the float with the
// expected bits. When checkStrtof is nonzero, the expected bits of the table
// are themselves verified with strtof, and the samples where strtof disagrees
// are counted to *testDataFailureCount.
static void FlFloatStringUtVerifyToFloatSamples(size_t sampleCount, _In_reads_(sampleCount) const FlFloatStringUtToFloatSample* samples, int checkStrtof, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* testDataFailureCount)
{
	for (size_t i = 0; i < sampleCount; i++)
	{
		FlFloatStringUtExpectToFloat(samples[i].length, samples[i].text, samples[i].expectedBits, verifiedCount, failureCount);
		if (checkStrtof)
		{
			uint32_t strtofBits = FlFloatStringUtStrtofBits(samples[i].length, samples[i].text);
			if (strtofBits != samples[i].expectedBits)
			{
				if (*testDataFailureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
				{
					FlFloatStringUtPrintToFloatFailure("strtof", samples[i].length, samples[i].text, strtofBits, samples[i].expectedBits);
				}
				(*testDataFailureCount)++;
			}
		}
	}
}

// Strings with the floats they must give, including the strings that
// FlFloatToString writes for them and strings with far more digits than a
// float holds.
static void FlFloatStringUtToFloatKnownValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtToFloatSample samples[] = {
		{ FL_FLOAT_STRING_UT_LITERAL("0"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-0"), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1"), 0x3F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1"), 0xBF800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("2"), 0x40000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.5"), 0x3F000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.25"), 0x3E800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.0625"), 0x3D800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-2.5"), 0xC0200000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.1"), 0x3DCCCCCDu },
		{ FL_FLOAT_STRING_UT_LITERAL("0.3"), 0x3E99999Au },
		{ FL_FLOAT_STRING_UT_LITERAL("0.01"), 0x3C23D70Au },
		{ FL_FLOAT_STRING_UT_LITERAL("0.001"), 0x3A83126Fu },
		{ FL_FLOAT_STRING_UT_LITERAL("3.1415927"), 0x40490FDBu },
		{ FL_FLOAT_STRING_UT_LITERAL("123.456"), 0x42F6E979u },
		{ FL_FLOAT_STRING_UT_LITERAL("100"), 0x42C80000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1000"), 0x447A0000u },
		{ FL_FLOAT_STRING_UT_LITERAL("10000"), 0x461C4000u },
		{ FL_FLOAT_STRING_UT_LITERAL("65536"), 0x47800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1000000"), 0x49742400u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777216"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e+07"), 0x4B189680u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e+10"), 0x501502F9u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e+15"), 0x58635FA9u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e+38"), 0x7E967699u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.0001"), 0x38D1B717u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-05"), 0x3727C5ACu },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-10"), 0x2EDBE6FFu },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-38"), 0x006CE3EEu },
		{ FL_FLOAT_STRING_UT_LITERAL("1.6777216e+07"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("2097152.2"), 0x4A000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("2097152.8"), 0x4A000003u },
		// The largest and the smallest normal float and the largest and the smallest subnormal float.
		{ FL_FLOAT_STRING_UT_LITERAL("3.4028235e+38"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("-3.4028235e+38"), 0xFF7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("1.1754944e-38"), 0x00800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.1754942e-38"), 0x007FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-45"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1e-45"), 0x80000001u },
		// Strings of nine and eight significant digits written by FlFloatToString.
		{ FL_FLOAT_STRING_UT_LITERAL("0.000100000005"), 0x38D1B718u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.00000005e+15"), 0x58635FAAu },
		{ FL_FLOAT_STRING_UT_LITERAL("-1.00070665e-36"), 0x83AA42ECu },
		{ FL_FLOAT_STRING_UT_LITERAL("1000000.06"), 0x49742401u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.06462684e-36"), 0x03B5230Au },
		{ FL_FLOAT_STRING_UT_LITERAL("1.00000006e+37"), 0x7CF0BDC3u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.99999994"), 0x3F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("1.0000001"), 0x3F800001u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.1754945e-38"), 0x00800001u },
		{ FL_FLOAT_STRING_UT_LITERAL("3.4028233e+38"), 0x7F7FFFFEu },
		{ FL_FLOAT_STRING_UT_LITERAL("1.1754941e-38"), 0x007FFFFEu },
		{ FL_FLOAT_STRING_UT_LITERAL("5.877473e-39"), 0x00400001u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.04488e-40"), 0x00012345u },
		// More digits than a float holds: the exact value of the float nearest
		// to 0.1, the double nearest to 0.1 and well known constants.
		{ FL_FLOAT_STRING_UT_LITERAL("0.100000001490116119384765625"), 0x3DCCCCCDu },
		{ FL_FLOAT_STRING_UT_LITERAL("0.1000000000000000055511151231257827"), 0x3DCCCCCDu },
		{ FL_FLOAT_STRING_UT_LITERAL("3.14159265358979323846264338327950288"), 0x40490FDBu },
		{ FL_FLOAT_STRING_UT_LITERAL("2.718281828459045235360287471352662497757"), 0x402DF854u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.41421356237309504880168872420969807856967"), 0x3FB504F3u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.33333333333333333333333333333333"), 0x3EAAAAABu },
		{ FL_FLOAT_STRING_UT_LITERAL("0.142857142857142857142857142857"), 0x3E124925u },
		{ FL_FLOAT_STRING_UT_LITERAL("-314159265358979323846264338327950288e-35"), 0xC0490FDBu },
		{ FL_FLOAT_STRING_UT_LITERAL("1.0000000000000000000000000000000000000000"), 0x3F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.99999999999999999999999999999999999999999"), 0x3F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.00000000000000000000000000000000000000001"), 0x3F800000u }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlFloatStringUtVerifyToFloatSamples(sampleCount, samples, 1, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlFloatStringUtToFloatKnownValues_Count");
	FL_UT_CHECK(testDataFailureCount == 0, "FlFloatStringUtToFloatKnownValues_TestData");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatKnownValues");
}

// Every form of the accepted syntax: digits on one side of the decimal point
// only, both letter cases of the exponent character, signs, redundant zeros
// and the decimal point moved with the exponent.
static void FlFloatStringUtToFloatSyntaxForms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtToFloatSample samples[] = {
		{ FL_FLOAT_STRING_UT_LITERAL(".5"), 0x3F000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+.5"), 0x3F000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-.5"), 0xBF000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("00.5"), 0x3F000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("5.e-1"), 0x3F000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("5."), 0x40A00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+5."), 0x40A00000u },
		{ FL_FLOAT_STRING_UT_LITERAL(".5e1"), 0x40A00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.e3"), 0x447A0000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1E5"), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e5"), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e+5"), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1E+5"), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e05"), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e+0005"), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("100000"), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("100000."), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("100000.0"), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+100000"), 0x47C35000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-0005"), 0x3727C5ACu },
		{ FL_FLOAT_STRING_UT_LITERAL("1E-5"), 0x3727C5ACu },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+1.5"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0001.50"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5e0"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5e-0"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5e+0"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5E00000"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("15e-1"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.15e1"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.00015e4"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("150000e-5"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("150000.e-5"), 0x3FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1.5"), 0xBFC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+1e+0"), 0x3F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1E-0"), 0xBF800000u },
		// Zeros. The sign of the string is the sign of the zero.
		{ FL_FLOAT_STRING_UT_LITERAL("+0"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.0"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0."), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL(".0"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("000"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0e0"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+0e-5"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.000000000000000000000000000000"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-0.0"), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-0."), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-.0"), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-0.0e5"), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-000000000000000000000000000000.0"), 0x80000000u }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlFloatStringUtVerifyToFloatSamples(sampleCount, samples, 1, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlFloatStringUtToFloatSyntaxForms_Count");
	FL_UT_CHECK(testDataFailureCount == 0, "FlFloatStringUtToFloatSyntaxForms_TestData");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatSyntaxForms");
}

// Strings that are not numbers. Every one of them must give the same NaN.
static void FlFloatStringUtToFloatInvalidInputs(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtText samples[] = {
		// The empty string and strings without digits.
		{ FL_FLOAT_STRING_UT_LITERAL("") },
		{ FL_FLOAT_STRING_UT_LITERAL("-") },
		{ FL_FLOAT_STRING_UT_LITERAL("+") },
		{ FL_FLOAT_STRING_UT_LITERAL(".") },
		{ FL_FLOAT_STRING_UT_LITERAL("-.") },
		{ FL_FLOAT_STRING_UT_LITERAL("+.") },
		{ FL_FLOAT_STRING_UT_LITERAL("..") },
		{ FL_FLOAT_STRING_UT_LITERAL("e") },
		{ FL_FLOAT_STRING_UT_LITERAL("E") },
		{ FL_FLOAT_STRING_UT_LITERAL("e5") },
		{ FL_FLOAT_STRING_UT_LITERAL("e+5") },
		{ FL_FLOAT_STRING_UT_LITERAL("-e5") },
		{ FL_FLOAT_STRING_UT_LITERAL(".e3") },
		{ FL_FLOAT_STRING_UT_LITERAL("+.e1") },
		// Exponents without digits and other malformed exponents.
		{ FL_FLOAT_STRING_UT_LITERAL("1e") },
		{ FL_FLOAT_STRING_UT_LITERAL("1E") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e+") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-") },
		{ FL_FLOAT_STRING_UT_LITERAL("1.e") },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5e") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e5e5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e5.5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e1.0") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e+-5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e--5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e++5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e 5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1d5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1D5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1p5") },
		// More than one sign or decimal point and signs in the wrong place.
		{ FL_FLOAT_STRING_UT_LITERAL("--1") },
		{ FL_FLOAT_STRING_UT_LITERAL("++1") },
		{ FL_FLOAT_STRING_UT_LITERAL("+-1") },
		{ FL_FLOAT_STRING_UT_LITERAL("-+1") },
		{ FL_FLOAT_STRING_UT_LITERAL("1-") },
		{ FL_FLOAT_STRING_UT_LITERAL("1+") },
		{ FL_FLOAT_STRING_UT_LITERAL("1-1") },
		{ FL_FLOAT_STRING_UT_LITERAL("1.2.3") },
		{ FL_FLOAT_STRING_UT_LITERAL("1..2") },
		{ FL_FLOAT_STRING_UT_LITERAL(".1.") },
		{ FL_FLOAT_STRING_UT_LITERAL("-.-1") },
		// White space and null characters.
		{ FL_FLOAT_STRING_UT_LITERAL(" ") },
		{ FL_FLOAT_STRING_UT_LITERAL(" 1") },
		{ FL_FLOAT_STRING_UT_LITERAL("1 ") },
		{ FL_FLOAT_STRING_UT_LITERAL("1\t") },
		{ FL_FLOAT_STRING_UT_LITERAL("\n1") },
		{ FL_FLOAT_STRING_UT_LITERAL("1\r\n") },
		{ FL_FLOAT_STRING_UT_LITERAL("- 1") },
		{ FL_FLOAT_STRING_UT_LITERAL("+ 1") },
		{ FL_FLOAT_STRING_UT_LITERAL("1 000") },
		{ FL_FLOAT_STRING_UT_LITERAL("1. 5") },
		{ FL_FLOAT_STRING_UT_LITERAL("\0") },
		{ FL_FLOAT_STRING_UT_LITERAL("1\0") },
		{ FL_FLOAT_STRING_UT_LITERAL("\0" "1") },
		{ FL_FLOAT_STRING_UT_LITERAL("1\0" "5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5\0\0\0\0\0\0\0\0") },
		// Other notations, suffixes and separators.
		{ FL_FLOAT_STRING_UT_LITERAL("0x10") },
		{ FL_FLOAT_STRING_UT_LITERAL("0X10") },
		{ FL_FLOAT_STRING_UT_LITERAL("0x1p3") },
		{ FL_FLOAT_STRING_UT_LITERAL("0x") },
		{ FL_FLOAT_STRING_UT_LITERAL("1x") },
		{ FL_FLOAT_STRING_UT_LITERAL("1f") },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5f") },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5F") },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5L") },
		{ FL_FLOAT_STRING_UT_LITERAL("1,5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1,000") },
		{ FL_FLOAT_STRING_UT_LITERAL("1_000") },
		{ FL_FLOAT_STRING_UT_LITERAL("1'000") },
		{ FL_FLOAT_STRING_UT_LITERAL("1/2") },
		{ FL_FLOAT_STRING_UT_LITERAL("50%") },
		{ FL_FLOAT_STRING_UT_LITERAL("(1)") },
		{ FL_FLOAT_STRING_UT_LITERAL("abc") },
		{ FL_FLOAT_STRING_UT_LITERAL("true") },
		{ FL_FLOAT_STRING_UT_LITERAL("null") },
		{ FL_FLOAT_STRING_UT_LITERAL("1.#INF") },
		{ FL_FLOAT_STRING_UT_LITERAL("1.#QNAN") },
		// The characters next to the digits in ASCII, alone and at every
		// position of a group of eight characters that is tested at once.
		{ FL_FLOAT_STRING_UT_LITERAL("/") },
		{ FL_FLOAT_STRING_UT_LITERAL(":") },
		{ FL_FLOAT_STRING_UT_LITERAL("1:2") },
		{ FL_FLOAT_STRING_UT_LITERAL("/2345678") },
		{ FL_FLOAT_STRING_UT_LITERAL("1/345678") },
		{ FL_FLOAT_STRING_UT_LITERAL("12/45678") },
		{ FL_FLOAT_STRING_UT_LITERAL("123/5678") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234/678") },
		{ FL_FLOAT_STRING_UT_LITERAL("12345/78") },
		{ FL_FLOAT_STRING_UT_LITERAL("123456/8") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234567/") },
		{ FL_FLOAT_STRING_UT_LITERAL(":2345678") },
		{ FL_FLOAT_STRING_UT_LITERAL("1:345678") },
		{ FL_FLOAT_STRING_UT_LITERAL("12:45678") },
		{ FL_FLOAT_STRING_UT_LITERAL("123:5678") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234:678") },
		{ FL_FLOAT_STRING_UT_LITERAL("12345:78") },
		{ FL_FLOAT_STRING_UT_LITERAL("123456:8") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234567:") },
		{ FL_FLOAT_STRING_UT_LITERAL("12345678:") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234567812345678/") },
		{ FL_FLOAT_STRING_UT_LITERAL("12345678123456:8") },
		{ FL_FLOAT_STRING_UT_LITERAL("0.1234567:") },
		{ FL_FLOAT_STRING_UT_LITERAL("0.12345678/9") },
		{ FL_FLOAT_STRING_UT_LITERAL("0./2345678") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e1234567:") },
		// Characters that are not ASCII. A digit with the most significant bit
		// set must not be taken for a digit in any position of a group.
		{ FL_FLOAT_STRING_UT_LITERAL("\xFF") },
		{ FL_FLOAT_STRING_UT_LITERAL("\x80") },
		{ FL_FLOAT_STRING_UT_LITERAL("\xB1") },
		{ FL_FLOAT_STRING_UT_LITERAL("1\xFF") },
		{ FL_FLOAT_STRING_UT_LITERAL("\xB1\xB2\xB3\xB4\xB5\xB6\xB7\xB8") },
		{ FL_FLOAT_STRING_UT_LITERAL("\xB0" "2345678") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234" "\xB0" "678") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234567" "\xB9") },
		{ FL_FLOAT_STRING_UT_LITERAL("\xBA" "2345678") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234567" "\xBA") },
		{ FL_FLOAT_STRING_UT_LITERAL("123" "\xAF" "5678") },
		{ FL_FLOAT_STRING_UT_LITERAL("0.1234" "\xB5" "678") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e" "\xB1") },
		{ FL_FLOAT_STRING_UT_LITERAL("1" "\xAE" "5") },
		{ FL_FLOAT_STRING_UT_LITERAL("\xAD" "1") },
		{ FL_FLOAT_STRING_UT_LITERAL("1" "\xE5" "5") },
		// The full width digit one, the Arabic-Indic digit three, the minus sign
		// U+2212 and the vulgar fraction one half in UTF-8.
		{ FL_FLOAT_STRING_UT_LITERAL("\xEF\xBC\x91") },
		{ FL_FLOAT_STRING_UT_LITERAL("\xD9\xA3") },
		{ FL_FLOAT_STRING_UT_LITERAL("\xE2\x88\x92" "1") },
		{ FL_FLOAT_STRING_UT_LITERAL("\xC2\xBD") },
		{ FL_FLOAT_STRING_UT_LITERAL("1" "\xC2\xA0" "000") },
		// Incomplete and extended forms of infinity and the forms of NaN of other libraries.
		{ FL_FLOAT_STRING_UT_LITERAL("i") },
		{ FL_FLOAT_STRING_UT_LITERAL("in") },
		{ FL_FLOAT_STRING_UT_LITERAL("infi") },
		{ FL_FLOAT_STRING_UT_LITERAL("infin") },
		{ FL_FLOAT_STRING_UT_LITERAL("infini") },
		{ FL_FLOAT_STRING_UT_LITERAL("infinit") },
		{ FL_FLOAT_STRING_UT_LITERAL("infinityx") },
		{ FL_FLOAT_STRING_UT_LITERAL("infinity ") },
		{ FL_FLOAT_STRING_UT_LITERAL("infx") },
		{ FL_FLOAT_STRING_UT_LITERAL("inf ") },
		{ FL_FLOAT_STRING_UT_LITERAL(" inf") },
		{ FL_FLOAT_STRING_UT_LITERAL("inf\0") },
		{ FL_FLOAT_STRING_UT_LITERAL("--inf") },
		{ FL_FLOAT_STRING_UT_LITERAL("+-inf") },
		{ FL_FLOAT_STRING_UT_LITERAL("inf.") },
		{ FL_FLOAT_STRING_UT_LITERAL("infe5") },
		{ FL_FLOAT_STRING_UT_LITERAL("1inf") },
		{ FL_FLOAT_STRING_UT_LITERAL("ynf") },
		{ FL_FLOAT_STRING_UT_LITERAL("hnf") },
		{ FL_FLOAT_STRING_UT_LITERAL("imf") },
		{ FL_FLOAT_STRING_UT_LITERAL("ing") },
		{ FL_FLOAT_STRING_UT_LITERAL("\x09\x0E\x06") },
		{ FL_FLOAT_STRING_UT_LITERAL("\xE9\xEE\xE6") },
		{ FL_FLOAT_STRING_UT_LITERAL("infinitx") },
		{ FL_FLOAT_STRING_UT_LITERAL("jnfinity") },
		{ FL_FLOAT_STRING_UT_LITERAL("nan(ind)") },
		{ FL_FLOAT_STRING_UT_LITERAL("-nan(ind)") },
		{ FL_FLOAT_STRING_UT_LITERAL("nan()") },
		{ FL_FLOAT_STRING_UT_LITERAL("nanx") },
		{ FL_FLOAT_STRING_UT_LITERAL("na") }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (size_t i = 0; i < sampleCount; i++)
	{
		FlFloatStringUtExpectToFloat(samples[i].length, samples[i].text, FL_FLOAT_STRING_UT_NOT_A_NUMBER_BITS, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount == sampleCount, "FlFloatStringUtToFloatInvalidInputs_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatInvalidInputs");
}

// The strings of infinity in both lengths, in every letter case and with both
// signs, and the strings of NaN, which give the same NaN as every other
// string that is not a number.
static void FlFloatStringUtToFloatInfinityAndNan(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtToFloatSample samples[] = {
		{ FL_FLOAT_STRING_UT_LITERAL("inf"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("INF"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("Inf"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("iNf"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("inF"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+inf"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+INF"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-inf"), 0xFF800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-INF"), 0xFF800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-Inf"), 0xFF800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("infinity"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("INFINITY"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("Infinity"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("iNfInItY"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("InFiNiTy"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+infinity"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+Infinity"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-infinity"), 0xFF800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-INFINITY"), 0xFF800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-iNfInItY"), 0xFF800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("nan"), 0x7FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("NaN"), 0x7FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("NAN"), 0x7FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-nan"), 0x7FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("+nan"), 0x7FC00000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-NAN"), 0x7FC00000u }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlFloatStringUtVerifyToFloatSamples(sampleCount, samples, 0, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlFloatStringUtToFloatInfinityAndNan_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatInfinityAndNan");
}

// Writes the decimal number d1.d2d3...dn * 10^exponent, where d1 to dn are
// the given digits, to a string in the given notation. The notations are the
// scientific notation with a signed exponent, the fixed notation without an
// exponent, all the digits as an integer followed by an exponent, and the
// digits after the characters FL_FLOAT_STRING_UT_SHIFTED_PREFIX followed by
// an exponent. The string is not null terminated. Returns the length of the
// string or zero when it does not fit in FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE
// characters.
static size_t FlFloatStringUtFormatDecimal(int notation, size_t digitCount, _In_reads_(digitCount) const char* digits, int exponent, _Out_writes_(FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE) char* text)
{
	size_t exponentMagnitude = (size_t)((exponent < 0) ? -exponent : exponent);
	if (digitCount == 0 || digitCount + exponentMagnitude + FL_FLOAT_STRING_UT_SHIFTED_PREFIX_LENGTH + FL_FLOAT_STRING_UT_EXPONENT_PART_SIZE >= FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE)
	{
		return 0;
	}
	size_t length = 0;
	const char* exponentFormat = NULL;
	int printedExponent = 0;
	if (notation == FL_FLOAT_STRING_UT_NOTATION_SCIENTIFIC)
	{
		text[length++] = digits[0];
		if (digitCount > 1)
		{
			text[length++] = '.';
			memcpy(text + length, digits + 1, digitCount - 1);
			length += digitCount - 1;
		}
		exponentFormat = "e%+d";
		printedExponent = exponent;
	}
	else if (notation == FL_FLOAT_STRING_UT_NOTATION_FIXED)
	{
		if (exponent < 0)
		{
			text[length++] = '0';
			text[length++] = '.';
			memset(text + length, '0', exponentMagnitude - 1);
			length += exponentMagnitude - 1;
			memcpy(text + length, digits, digitCount);
			length += digitCount;
		}
		else if (digitCount <= exponentMagnitude + 1)
		{
			memcpy(text, digits, digitCount);
			memset(text + digitCount, '0', exponentMagnitude + 1 - digitCount);
			length = exponentMagnitude + 1;
		}
		else
		{
			memcpy(text, digits, exponentMagnitude + 1);
			text[exponentMagnitude + 1] = '.';
			memcpy(text + exponentMagnitude + 2, digits + exponentMagnitude + 1, digitCount - exponentMagnitude - 1);
			length = digitCount + 1;
		}
	}
	else if (notation == FL_FLOAT_STRING_UT_NOTATION_INTEGER_MANTISSA)
	{
		memcpy(text, digits, digitCount);
		length = digitCount;
		exponentFormat = "E%d";
		printedExponent = exponent - (int)(digitCount - 1);
	}
	else
	{
		memcpy(text, FL_FLOAT_STRING_UT_SHIFTED_PREFIX, FL_FLOAT_STRING_UT_SHIFTED_PREFIX_LENGTH);
		memcpy(text + FL_FLOAT_STRING_UT_SHIFTED_PREFIX_LENGTH, digits, digitCount);
		length = FL_FLOAT_STRING_UT_SHIFTED_PREFIX_LENGTH + digitCount;
		exponentFormat = "e%d";
		printedExponent = exponent + FL_FLOAT_STRING_UT_SHIFTED_PLACES;
	}
	if (exponentFormat != NULL)
	{
		char exponentPart[FL_FLOAT_STRING_UT_EXPONENT_PART_SIZE];
		int exponentPartLength = snprintf(exponentPart, sizeof(exponentPart), exponentFormat, printedExponent);
		if (exponentPartLength <= 0 || (size_t)exponentPartLength >= sizeof(exponentPart))
		{
			return 0;
		}
		memcpy(text + length, exponentPart, (size_t)exponentPartLength);
		length += (size_t)exponentPartLength;
	}
	return length;
}

// Gets the exact decimal expansion of the value halfway between the float
// with the given bits, which must be finite and not negative, and the next
// float above it. For the largest finite float the next float is taken to be
// 2^128. The midpoint is exactly representable as a double and it is printed
// with more digits than its expansion has, so no rounding takes place. The
// significant digits d1 d2 ... dn are written to digits without the zeros at
// the end and the exponent of the first digit to *exponent, so that the
// midpoint is d1.d2...dn * 10^(*exponent). Returns n, or zero when the
// expansion could not be printed.
static size_t FlFloatStringUtGetMidpointDigits(uint32_t lowerBits, _Out_writes_(FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT) char* digits, _Out_ int* exponent)
{
	*exponent = 0;
	memset(digits, '0', FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT);
	double lower = (double)FlFloatStringUtFromBits(lowerBits);
	double upper = FL_FLOAT_STRING_UT_TWO_TO_POWER_128;
	if (lowerBits != FL_FLOAT_STRING_UT_MAX_FINITE_BITS)
	{
		upper = (double)FlFloatStringUtFromBits(lowerBits + 1);
	}
	// The sum has at most 26 significant bits, so it and its half are exact.
	double midpoint = (lower + upper) / 2;
	char exactText[FL_FLOAT_STRING_UT_EXACT_TEXT_SIZE];
	int exactTextLength = snprintf(exactText, sizeof(exactText), "%.*e", FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT - 1, midpoint);
	if (exactTextLength <= FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT + 2 || (size_t)exactTextLength >= sizeof(exactText))
	{
		return 0;
	}
	if (exactText[1] != '.' || exactText[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT + 1] != 'e')
	{
		return 0;
	}
	digits[0] = exactText[0];
	memcpy(digits + 1, exactText + 2, FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT - 1);
	for (size_t i = 0; i < FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT; i++)
	{
		if (!FlFloatStringUtIsDigit(digits[i]))
		{
			return 0;
		}
	}
	// The expansion is exact only when it ends before the printed digits do.
	if (digits[0] == '0' || digits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT - 1] != '0')
	{
		return 0;
	}
	*exponent = (int)strtol(exactText + FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT + 2, NULL, FL_FLOAT_STRING_UT_DECIMAL_BASE);
	size_t digitCount = FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT;
	while (digitCount > 1 && digits[digitCount - 1] == '0')
	{
		digitCount--;
	}
	return digitCount;
}

// Verifies the rounding around the midpoint of the float with the given bits,
// which must be finite and not negative, and the next float above it. The
// exact midpoint must give the one of the two floats whose significand is
// even, also when zeros follow its digits. The midpoint with a one appended
// after a hundred zeros, or right after its digits when there are at least
// nine of them, is greater than the midpoint and must give the upper float. The midpoint with its last digit
// decremented and nines appended is less than the midpoint and must give the
// lower float. Every variant is converted in all notations.
static void FlFloatStringUtVerifyMidpoint(uint32_t lowerBits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	char exactDigits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT];
	int exponent;
	size_t exactDigitCount = FlFloatStringUtGetMidpointDigits(lowerBits, exactDigits, &exponent);
	if (exactDigitCount == 0)
	{
		printf("  the midpoint above float bits 0x%08X could not be printed\n", (unsigned int)lowerBits);
		(*verifiedCount)++;
		(*failureCount)++;
		return;
	}
	uint32_t upperBits = lowerBits + 1;
	uint32_t evenBits = (lowerBits & 1) ? upperBits : lowerBits;
	char digits[FL_FLOAT_STRING_UT_VARIANT_DIGITS_SIZE];
	// One character is reserved before the string for the sign.
	char text[1 + FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE];
	for (int variant = 0; variant < FL_FLOAT_STRING_UT_VARIANT_COUNT; variant++)
	{
		size_t digitCount = exactDigitCount;
		uint32_t expectedBits = evenBits;
		memcpy(digits, exactDigits, exactDigitCount);
		if (variant == FL_FLOAT_STRING_UT_VARIANT_EXACT_WITH_ZEROS)
		{
			memset(digits + digitCount, '0', FL_FLOAT_STRING_UT_VARIANT_ZERO_COUNT);
			digitCount += FL_FLOAT_STRING_UT_VARIANT_ZERO_COUNT;
		}
		else if (variant == FL_FLOAT_STRING_UT_VARIANT_ABOVE_FAR)
		{
			memset(digits + digitCount, '0', FL_FLOAT_STRING_UT_VARIANT_FAR_ZERO_COUNT);
			digitCount += FL_FLOAT_STRING_UT_VARIANT_FAR_ZERO_COUNT;
			digits[digitCount++] = '1';
			expectedBits = upperBits;
		}
		else if (variant == FL_FLOAT_STRING_UT_VARIANT_ABOVE_NEAR)
		{
			// The appended one must be worth less than the distance between
			// the two floats, which is at least 2^-24 of the midpoint, so a
			// short expansion is first continued with zeros.
			while (digitCount < FL_FLOAT_STRING_UT_VARIANT_MIN_DIGIT_COUNT)
			{
				digits[digitCount++] = '0';
			}
			digits[digitCount++] = '1';
			expectedBits = upperBits;
		}
		else if (variant == FL_FLOAT_STRING_UT_VARIANT_BELOW)
		{
			// The last digit of the expansion is not zero.
			digits[digitCount - 1]--;
			memset(digits + digitCount, '9', FL_FLOAT_STRING_UT_VARIANT_NINE_COUNT);
			digitCount += FL_FLOAT_STRING_UT_VARIANT_NINE_COUNT;
			expectedBits = lowerBits;
		}
		for (int notation = 0; notation < FL_FLOAT_STRING_UT_NOTATION_COUNT; notation++)
		{
			size_t length = FlFloatStringUtFormatDecimal(notation, digitCount, digits, exponent, text + 1);
			if (length == 0)
			{
				printf("  the midpoint above float bits 0x%08X could not be formatted\n", (unsigned int)lowerBits);
				(*verifiedCount)++;
				(*failureCount)++;
			}
			else
			{
				FlFloatStringUtExpectToFloat(length, text + 1, expectedBits, verifiedCount, failureCount);
				if (variant == FL_FLOAT_STRING_UT_VARIANT_EXACT)
				{
					text[0] = '-';
					FlFloatStringUtExpectToFloat(length + 1, text, expectedBits | FL_FLOAT_STRING_UT_SIGN_BIT, verifiedCount, failureCount);
				}
			}
		}
	}
}

#ifdef _WIN32
// Converts every prefix of the string from a copy that ends exactly where the
// page that can not be accessed begins, so that reading a single character
// beyond the length is an access violation that ends the test program. The
// float must be the same as the one the prefix gives in an ordinary buffer.
// The string must not be longer than the page before the inaccessible page.
static void FlFloatStringUtVerifyPrefixesAtPageEnd(char* inaccessiblePage, size_t length, _In_reads_(length) const char* text, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	for (size_t prefixLength = 0; prefixLength <= length; prefixLength++)
	{
		char* copy = inaccessiblePage - prefixLength;
		memcpy(copy, text, prefixLength);
		uint32_t bits = FlFloatStringUtToBits(FlStringToFloat(prefixLength, copy));
		uint32_t expectedBits = FlFloatStringUtToFloatBits(prefixLength, text);
		(*verifiedCount)++;
		if (bits != expectedBits || expectedBits == FL_FLOAT_STRING_UT_CONTRACT_FAILURE_BITS)
		{
			if (*failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
			{
				FlFloatStringUtPrintToFloatFailure("FlStringToFloat at the end of a page", prefixLength, text, bits, expectedBits);
			}
			(*failureCount)++;
		}
	}
}
#endif // _WIN32

// The function must use exactly the given number of characters: a prefix of a
// longer string is converted as the prefix alone, and nothing is read beyond
// the length even when the string ends at the end of accessible memory.
static void FlFloatStringUtToFloatLengthContract(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;

	// Every prefix of a string of digits is the integer of those digits.
	static const char integerText[] = "1234567890123456";
	uint64_t prefixValue = 0;
	FlFloatStringUtExpectToFloat(0, integerText, FL_FLOAT_STRING_UT_NOT_A_NUMBER_BITS, &verifiedCount, &failureCount);
	for (size_t length = 1; length < sizeof(integerText); length++)
	{
		prefixValue = prefixValue * FL_FLOAT_STRING_UT_DECIMAL_BASE + (uint64_t)(integerText[length - 1] - '0');
		FlFloatStringUtExpectToFloat(length, integerText, FlFloatStringUtToBits((float)prefixValue), &verifiedCount, &failureCount);
	}

	// Prefixes that end inside the number, inside the exponent and inside infinity.
	static const char decimalText[] = "12.5e-3";
	static const uint32_t decimalPrefixBits[sizeof(decimalText)] = {
		0x7FC00000u, 0x3F800000u, 0x41400000u, 0x41400000u, 0x41480000u, 0x7FC00000u, 0x7FC00000u, 0x3C4CCCCDu };
	for (size_t length = 0; length < sizeof(decimalText); length++)
	{
		FlFloatStringUtExpectToFloat(length, decimalText, decimalPrefixBits[length], &verifiedCount, &failureCount);
	}
	static const char infinityText[] = "-INFINITY";
	static const uint32_t infinityPrefixBits[sizeof(infinityText)] = {
		0x7FC00000u, 0x7FC00000u, 0x7FC00000u, 0x7FC00000u, 0xFF800000u, 0x7FC00000u, 0x7FC00000u, 0x7FC00000u, 0x7FC00000u, 0xFF800000u };
	for (size_t length = 0; length < sizeof(infinityText); length++)
	{
		FlFloatStringUtExpectToFloat(length, infinityText, infinityPrefixBits[length], &verifiedCount, &failureCount);
	}
	// A number followed by characters that are not part of the string.
	static const char trailingText[] = "2.5e3xyz";
	FlFloatStringUtExpectToFloat(5, trailingText, 0x451C4000u, &verifiedCount, &failureCount);
	FlFloatStringUtExpectToFloat(6, trailingText, FL_FLOAT_STRING_UT_NOT_A_NUMBER_BITS, &verifiedCount, &failureCount);

#ifdef _WIN32
	// The strings whose prefixes are converted from the end of a page: long
	// runs of digits in every part of a number, strings that take the path of
	// more than 19 significant digits and its comparison with a midpoint,
	// infinity and strings that are not numbers.
	static const FlFloatStringUtText pageEndTexts[] = {
		{ FL_FLOAT_STRING_UT_LITERAL("123456789123456789123456789123456789123456789123") },
		{ FL_FLOAT_STRING_UT_LITERAL("0.2345678912345678912345678912345678912345678912") },
		{ FL_FLOAT_STRING_UT_LITERAL("123456789123456789123456.89123456789123456789123") },
		{ FL_FLOAT_STRING_UT_LITERAL("-12345678.12345678e-12") },
		{ FL_FLOAT_STRING_UT_LITERAL("+1234567812345678E+1234567812345678") },
		{ FL_FLOAT_STRING_UT_LITERAL("0.0000000000000000000000000000000000000000000001") },
		{ FL_FLOAT_STRING_UT_LITERAL("0000000000000000000000000000000000000000000000.1") },
		{ FL_FLOAT_STRING_UT_LITERAL("16777217.000000000000000000000000000000000000001") },
		{ FL_FLOAT_STRING_UT_LITERAL("16777217000000000000000000000000000000000000e-36") },
		{ FL_FLOAT_STRING_UT_LITERAL("0.00000005960464477539062500000000000000000000001") },
		{ FL_FLOAT_STRING_UT_LITERAL("340282356779733661637539395458142568448.00000001") },
		{ FL_FLOAT_STRING_UT_LITERAL("infinity") },
		{ FL_FLOAT_STRING_UT_LITERAL("-INFINITY") },
		{ FL_FLOAT_STRING_UT_LITERAL("+nan") },
		{ FL_FLOAT_STRING_UT_LITERAL("12345678x") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234567812345678x") },
		{ FL_FLOAT_STRING_UT_LITERAL("1234567.1234567x") },
		{ FL_FLOAT_STRING_UT_LITERAL("1e1234567812345678x") }
	};
	SYSTEM_INFO systemInformation;
	GetSystemInfo(&systemInformation);
	size_t pageSize = systemInformation.dwPageSize;
	char* pages = (char*)VirtualAlloc(NULL, 2 * pageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	FL_UT_CHECK(pages != NULL, "FlFloatStringUtToFloatLengthContract_PageAllocation");
	if (pages != NULL)
	{
		char* inaccessiblePage = pages + pageSize;
		DWORD previousProtection;
		BOOL isProtected = VirtualProtect(inaccessiblePage, pageSize, PAGE_NOACCESS, &previousProtection);
		FL_UT_CHECK(isProtected, "FlFloatStringUtToFloatLengthContract_PageProtection");
		if (isProtected)
		{
			for (size_t n = sizeof(pageEndTexts) / sizeof(pageEndTexts[0]), i = 0; i < n; i++)
			{
				FlFloatStringUtVerifyPrefixesAtPageEnd(inaccessiblePage, pageEndTexts[i].length, pageEndTexts[i].text, &verifiedCount, &failureCount);
			}
			// The exact midpoint of zero and the smallest positive float in
			// fixed notation, which is the longest midpoint.
			char midpointDigits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT];
			char midpointText[FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE];
			int midpointExponent;
			size_t midpointDigitCount = FlFloatStringUtGetMidpointDigits(0, midpointDigits, &midpointExponent);
			size_t midpointLength = 0;
			if (midpointDigitCount != 0)
			{
				midpointLength = FlFloatStringUtFormatDecimal(FL_FLOAT_STRING_UT_NOTATION_FIXED, midpointDigitCount, midpointDigits, midpointExponent, midpointText);
			}
			FL_UT_CHECK(midpointLength != 0 && midpointLength <= pageSize, "FlFloatStringUtToFloatLengthContract_Midpoint");
			if (midpointLength != 0 && midpointLength <= pageSize)
			{
				FlFloatStringUtVerifyPrefixesAtPageEnd(inaccessiblePage, midpointLength, midpointText, &verifiedCount, &failureCount);
			}
		}
		BOOL isFreed = VirtualFree(pages, 0, MEM_RELEASE);
		FL_UT_CHECK(isFreed, "FlFloatStringUtToFloatLengthContract_PageFree");
	}
#endif // _WIN32

	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtToFloatLengthContract_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatLengthContract");
}

// Decimals of at most 19 significant digits that are exactly halfway between
// two adjacent floats, which must give the float with the even significand,
// and decimals right next to them. These are converted without the comparison
// with a midpoint, so they verify the detection of ties in the rounding.
static void FlFloatStringUtToFloatTies(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtToFloatSample samples[] = {
		// 2^24 + 1 and 2^24 + 3 between floats that are two apart.
		{ FL_FLOAT_STRING_UT_LITERAL("16777217"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777218"), 0x4B800001u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777219"), 0x4B800002u },
		{ FL_FLOAT_STRING_UT_LITERAL("-16777217"), 0xCB800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-16777219"), 0xCB800002u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777217.0000000001"), 0x4B800001u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777216.999999999"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777218.999999999"), 0x4B800001u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777219.0000000001"), 0x4B800002u },
		// The same ties with the decimal point moved by the exponent.
		{ FL_FLOAT_STRING_UT_LITERAL("1.6777217e7"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.16777217e8"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("167772170e-1"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777217000000000e-9"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1677721700000000000e-11"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.6777219e7"), 0x4B800002u },
		{ FL_FLOAT_STRING_UT_LITERAL("1677721900000000000e-11"), 0x4B800002u },
		// The same ties followed by zeros, which makes more than 19 digits.
		{ FL_FLOAT_STRING_UT_LITERAL("16777217.00000000000000000000"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777219.00000000000000000000"), 0x4B800002u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777217.00000000000000000001"), 0x4B800001u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777216.99999999999999999999"), 0x4B800000u },
		// Halfway between integers in the range where the floats are the integers.
		{ FL_FLOAT_STRING_UT_LITERAL("8388608.5"), 0x4B000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("8388609.5"), 0x4B000002u },
		{ FL_FLOAT_STRING_UT_LITERAL("8388610.5"), 0x4B000002u },
		{ FL_FLOAT_STRING_UT_LITERAL("8388611.5"), 0x4B000004u },
		{ FL_FLOAT_STRING_UT_LITERAL("8388608.4999999999"), 0x4B000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("8388608.5000000001"), 0x4B000001u },
		// Ties with fractions: 2^20 + 2^-4, 2^10 + 2^-14 and 2^8 + 2^-16 and
		// the same with three times the fraction. The last ones have 19
		// digits and the smallest exponent that a tie of 19 digits can have.
		{ FL_FLOAT_STRING_UT_LITERAL("1048576.0625"), 0x49800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1048576.1875"), 0x49800002u },
		{ FL_FLOAT_STRING_UT_LITERAL("1024.00006103515625"), 0x44800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1024.00018310546875"), 0x44800002u },
		{ FL_FLOAT_STRING_UT_LITERAL("256.0000152587890625"), 0x43800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("256.0000457763671875"), 0x43800002u },
		{ FL_FLOAT_STRING_UT_LITERAL("256.0000152587890624"), 0x43800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("256.0000152587890626"), 0x43800001u },
		{ FL_FLOAT_STRING_UT_LITERAL("256.0000457763671874"), 0x43800001u },
		{ FL_FLOAT_STRING_UT_LITERAL("256.0000457763671876"), 0x43800002u },
		// Ties of large integers: 2^25 + 2, 2^53 + 2^29 and 2^63 + 2^39 and
		// the same with three times the second term.
		{ FL_FLOAT_STRING_UT_LITERAL("33554434"), 0x4C000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("33554438"), 0x4C000002u },
		{ FL_FLOAT_STRING_UT_LITERAL("9007199791611904"), 0x5A000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("9007200865353728"), 0x5A000002u },
		{ FL_FLOAT_STRING_UT_LITERAL("9007199791611905"), 0x5A000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("9007199791611903"), 0x5A000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("9223372586610589696"), 0x5F000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("9223373686122217472"), 0x5F000002u },
		{ FL_FLOAT_STRING_UT_LITERAL("9223372586610589697"), 0x5F000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("9223372586610589695"), 0x5F000000u },
		// Ties with a positive exponent: 9 * 10^9, 11 * 10^9 and 3 * 10^10
		// have 25 significant bits.
		{ FL_FLOAT_STRING_UT_LITERAL("9e9"), 0x50061C46u },
		{ FL_FLOAT_STRING_UT_LITERAL("11e9"), 0x5023E9ACu },
		{ FL_FLOAT_STRING_UT_LITERAL("1.1e10"), 0x5023E9ACu },
		{ FL_FLOAT_STRING_UT_LITERAL("3e10"), 0x50DF8476u },
		{ FL_FLOAT_STRING_UT_LITERAL("30000000000"), 0x50DF8476u },
		{ FL_FLOAT_STRING_UT_LITERAL("30000000001"), 0x50DF8476u },
		{ FL_FLOAT_STRING_UT_LITERAL("29999999999"), 0x50DF8475u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.5e10"), 0x505F8476u }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlFloatStringUtVerifyToFloatSamples(sampleCount, samples, 1, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlFloatStringUtToFloatTies_Count");
	FL_UT_CHECK(testDataFailureCount == 0, "FlFloatStringUtToFloatTies_TestData");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatTies");
}

// The exact midpoints of adjacent floats, which have up to 113 significant
// digits, and decimals slightly above and below them. The midpoints are those
// above boundary and pseudo-random significands of every exponent, which
// include the midpoint of zero and the smallest positive float and the
// midpoint of the largest finite float and infinity, and those above the
// smallest subnormal floats and around the smallest normal float.
static void FlFloatStringUtToFloatMidpoints(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint32_t boundarySignificands[] = {
		0x000000u, 0x000001u, 0x000002u, 0x3FFFFFu, 0x400000u, 0x2AAAAAu, 0x555555u, 0x7FFFFEu, 0x7FFFFFu };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (uint32_t rawExponent = 0; rawExponent <= FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint32_t exponentBits = rawExponent << FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT;
		for (size_t n = sizeof(boundarySignificands) / sizeof(boundarySignificands[0]), i = 0; i < n; i++)
		{
			FlFloatStringUtVerifyMidpoint(exponentBits | boundarySignificands[i], &verifiedCount, &failureCount);
		}
		for (size_t i = 0; i < FL_FLOAT_STRING_UT_MIDPOINT_RANDOM_SIGNIFICANDS_PER_EXPONENT; i++)
		{
			uint32_t randomValue = FlFloatStringUtNextRandom(&randomState);
			FlFloatStringUtVerifyMidpoint(exponentBits | (randomValue & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK), &verifiedCount, &failureCount);
		}
	}
	for (uint32_t bits = 0; bits < FL_FLOAT_STRING_UT_MIDPOINT_SUBNORMAL_COUNT; bits++)
	{
		FlFloatStringUtVerifyMidpoint(bits, &verifiedCount, &failureCount);
	}
	for (uint32_t bits = FL_FLOAT_STRING_UT_MIN_NORMAL_BITS - FL_FLOAT_STRING_UT_MIDPOINT_NORMAL_BOUNDARY_COUNT; bits <= FL_FLOAT_STRING_UT_MIN_NORMAL_BITS + FL_FLOAT_STRING_UT_MIDPOINT_NORMAL_BOUNDARY_COUNT; bits++)
	{
		FlFloatStringUtVerifyMidpoint(bits, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtToFloatMidpoints_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatMidpoints");
}

// The limits of the range of a float: the decimals around the values where
// the result becomes infinity and where it becomes zero, exponents that are
// far out of range or do not fit in any integer type, and exponents that are
// cancelled by the position of the decimal point.
static void FlFloatStringUtToFloatRangeLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtToFloatSample samples[] = {
		// The largest finite float and the midpoint of it and 2^128.
		{ FL_FLOAT_STRING_UT_LITERAL("340282346638528859811704183484516925440"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("340282356779733661637539395458142568447"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("340282356779733661637539395458142568448"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("340282356779733661637539395458142568449"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("340282356779733661637539395458142568447.99999999999999999999"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("340282356779733661637539395458142568448.00000000000000000001"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-340282356779733661637539395458142568447"), 0xFF7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("-340282356779733661637539395458142568448"), 0xFF800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("3.4028234e38"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("3.4028235e38"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("3.40282356e38"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("3.40282357e38"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("3.4028236e38"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("34028235e31"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("1e38"), 0x7E967699u },
		{ FL_FLOAT_STRING_UT_LITERAL("100000000000000000000000000000000000000"), 0x7E967699u },
		{ FL_FLOAT_STRING_UT_LITERAL("4e38"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("9.9e38"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e39"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1e39"), 0xFF800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.0000001e46"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e100"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e400"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1e400"), 0xFF800000u },
		// Exponents that do not fit in 32 bits, in 64 bits and in 128 bits.
		{ FL_FLOAT_STRING_UT_LITERAL("1e4294967296"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e18446744073709551616"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e99999999999999999999999999999999999999999"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-4294967296"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-18446744073709551616"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1e-99999999999999999999999999999999999999999"), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0e99999999999999999999"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-0e99999999999999999999"), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.000e-99999999999999999999"), 0x00000000u },
		// The smallest positive float 2^-149 (about 1.4013e-45) and half of
		// it (about 7.006492321624085354618e-46), at and below which the
		// result is zero. The decimals of 19 digits are one unit below and
		// above the half with the smallest exponent that is converted.
		{ FL_FLOAT_STRING_UT_LITERAL("1e-46"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1e-46"), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-100"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-400"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1e-400"), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("7e-46"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("7.006492321624085e-46"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("7.006492321624086e-46"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("7006492321624085354e-64"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("7006492321624085355e-64"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("9999999999999999999e-64"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("9999999999999999999e-65"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("7.1e-46"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-45"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.4e-45"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("2e-45"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("2.1e-45"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("2.102e-45"), 0x00000002u },
		{ FL_FLOAT_STRING_UT_LITERAL("2.2e-45"), 0x00000002u },
		{ FL_FLOAT_STRING_UT_LITERAL("2.8e-45"), 0x00000002u },
		{ FL_FLOAT_STRING_UT_LITERAL("3e-45"), 0x00000002u },
		{ FL_FLOAT_STRING_UT_LITERAL("3.6e-45"), 0x00000003u },
		{ FL_FLOAT_STRING_UT_LITERAL("-7.1e-46"), 0x80000001u },
		// Around the midpoint of the largest subnormal float and the smallest
		// normal float (about 1.1754942807573643e-38).
		{ FL_FLOAT_STRING_UT_LITERAL("1.17549428e-38"), 0x007FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("1.17549429e-38"), 0x00800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.1754943508222875e-38"), 0x00800000u },
		// Zeros after the decimal point that the exponent cancels.
		{ FL_FLOAT_STRING_UT_LITERAL("0.00000000000000000000000000000000000000001e+41"), 0x3F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("100000000000000000000000000000000000000000e-41"), 0x3F800000u }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlFloatStringUtVerifyToFloatSamples(sampleCount, samples, 1, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlFloatStringUtToFloatRangeLimits_Count");

	// Hundreds of zeros before and after the digit one, with and without an
	// exponent that cancels them.
	char zeros[FL_FLOAT_STRING_UT_RANGE_ZERO_COUNT];
	memset(zeros, '0', sizeof(zeros));
	static const char* const formats[] = { "0.%.*s1e%d", "1%.*se-%d", "0.%.*se999", "1%.*s", "0.%.*s1", "-0.%.*s1" };
	static const uint32_t formatBits[] = { 0x3F800000u, 0x3F800000u, 0x00000000u, 0x7F800000u, 0x00000000u, 0x80000000u };
	static const int formatExponents[] = { FL_FLOAT_STRING_UT_RANGE_ZERO_COUNT + 1, FL_FLOAT_STRING_UT_RANGE_ZERO_COUNT, 0, 0, 0, 0 };
	size_t formatFailureCount = 0;
	for (size_t n = sizeof(formats) / sizeof(formats[0]), i = 0; i < n; i++)
	{
		char text[FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE];
		int length = snprintf(text, sizeof(text), formats[i], FL_FLOAT_STRING_UT_RANGE_ZERO_COUNT, zeros, formatExponents[i]);
		if (length <= FL_FLOAT_STRING_UT_RANGE_ZERO_COUNT || (size_t)length >= sizeof(text))
		{
			formatFailureCount++;
		}
		else
		{
			FlFloatStringUtToFloatSample sample = { (size_t)length, text, formatBits[i] };
			FlFloatStringUtVerifyToFloatSamples(1, &sample, 1, &verifiedCount, &failureCount, &testDataFailureCount);
		}
	}
	FL_UT_CHECK(formatFailureCount == 0, "FlFloatStringUtToFloatRangeLimits_Format");
	FL_UT_CHECK(testDataFailureCount == 0, "FlFloatStringUtToFloatRangeLimits_TestData");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatRangeLimits");
}

// Strings of a hundred thousand digits. The result must be exact however
// many digits there are, and the digits far from the beginning still decide
// the rounding of a value next to a midpoint.
static void FlFloatStringUtToFloatLongInputs(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtLongSample samples[] = {
		{ "", '9', "", 0x7F800000u },
		{ "-", '9', "", 0xFF800000u },
		{ "0.", '0', "1", 0x00000000u },
		{ "-0.", '0', "1", 0x80000000u },
		{ "1.", '0', "", 0x3F800000u },
		{ "", '0', "1", 0x3F800000u },
		{ "", '0', "", 0x00000000u },
		{ "0.", '9', "", 0x3F800000u },
		{ "", '1', "e-99999", 0x3F8E38E4u },
		{ "0.", '0', "1e100001", 0x3F800000u },
		{ "1", '0', "e-100000", 0x3F800000u },
		// 16777217 is the midpoint of the floats 16777216 and 16777218.
		{ "16777217.", '0', "", 0x4B800000u },
		{ "16777217.", '0', "1", 0x4B800001u },
		{ "16777216.", '9', "", 0x4B800000u },
		{ "16777219.", '0', "", 0x4B800002u },
		{ "16777218.", '9', "", 0x4B800001u }
	};
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	char* text = (char*)malloc(FL_FLOAT_STRING_UT_LONG_DIGIT_COUNT + FL_FLOAT_STRING_UT_LONG_EXTRA_SIZE);
	FL_UT_CHECK(text != NULL, "FlFloatStringUtToFloatLongInputs_Allocation");
	if (text != NULL)
	{
		for (size_t n = sizeof(samples) / sizeof(samples[0]), i = 0; i < n; i++)
		{
			size_t prefixLength = strlen(samples[i].prefix);
			size_t suffixLength = strlen(samples[i].suffix);
			if (prefixLength + suffixLength <= FL_FLOAT_STRING_UT_LONG_EXTRA_SIZE)
			{
				memcpy(text, samples[i].prefix, prefixLength);
				memset(text + prefixLength, samples[i].repeatedDigit, FL_FLOAT_STRING_UT_LONG_DIGIT_COUNT);
				memcpy(text + prefixLength + FL_FLOAT_STRING_UT_LONG_DIGIT_COUNT, samples[i].suffix, suffixLength);
				FlFloatStringUtExpectToFloat(prefixLength + FL_FLOAT_STRING_UT_LONG_DIGIT_COUNT + suffixLength, text, samples[i].expectedBits, &verifiedCount, &failureCount);
			}
		}
		free(text);
	}
	FL_UT_CHECK(verifiedCount == sizeof(samples) / sizeof(samples[0]), "FlFloatStringUtToFloatLongInputs_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatLongInputs");
}

// Converts the float with the given bits to a string with FlFloatToString and
// the string back to a float with FlStringToFloat. The result must have the
// same bits, or be the NaN of FlStringToFloat when the float is a NaN.
static void FlFloatStringUtVerifyRoundTrip(uint32_t bits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	uint32_t expectedBits = bits;
	if ((bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) == FL_FLOAT_STRING_UT_EXPONENT_MASK && (bits & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK) != 0)
	{
		expectedBits = FL_FLOAT_STRING_UT_NOT_A_NUMBER_BITS;
	}
	char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
	size_t length = FlFloatStringUtConvert(bits, text);
	if (length == 0)
	{
		(*verifiedCount)++;
		(*failureCount)++;
		return;
	}
	FlFloatStringUtExpectToFloat(length, text, expectedBits, verifiedCount, failureCount);
}

// The round trip guarantee: the string that FlFloatToString writes for a
// float gives back the same float. Verified for bit patterns spread evenly
// over all floats, for every power of two and its neighbours with both
// signs, for the smallest and the largest subnormal floats and for runs of
// consecutive floats that need nine digits.
static void FlFloatStringUtToFloatRoundTrip(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint32_t specialBits[] = {
		0x00000000u, 0x80000000u, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0xFFC00000u, 0x7F800001u, 0xFFFFFFFFu,
		0x00000001u, 0x80000001u, 0x007FFFFFu, 0x00800000u, 0x7F7FFFFFu, 0xFF7FFFFFu };
	static const uint32_t rangeFirstBits[] = {
		FL_FLOAT_STRING_UT_ONE_TEN_THOUSANDTH_BITS, FL_FLOAT_STRING_UT_ONE_THOUSAND_BITS, FL_FLOAT_STRING_UT_TEN_TO_POWER_15_BITS,
		FL_FLOAT_STRING_UT_TEN_TO_POWER_15_BITS | FL_FLOAT_STRING_UT_SIGN_BIT };
	static const uint32_t signBits[] = { 0, FL_FLOAT_STRING_UT_SIGN_BIT };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtVerifyRoundTrip(specialBits[i], &verifiedCount, &failureCount);
	}
	for (uint64_t bitPattern = 0; bitPattern < FL_FLOAT_STRING_UT_BIT_PATTERN_COUNT; bitPattern += FL_FLOAT_STRING_UT_SWEEP_STRIDE)
	{
		FlFloatStringUtVerifyRoundTrip((uint32_t)bitPattern, &verifiedCount, &failureCount);
	}
	for (uint32_t rawExponent = 1; rawExponent <= FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint32_t powerOfTwoBits = rawExponent << FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT;
		for (size_t n = sizeof(signBits) / sizeof(signBits[0]), i = 0; i < n; i++)
		{
			FlFloatStringUtVerifyRoundTrip((powerOfTwoBits - 1) | signBits[i], &verifiedCount, &failureCount);
			FlFloatStringUtVerifyRoundTrip(powerOfTwoBits | signBits[i], &verifiedCount, &failureCount);
			FlFloatStringUtVerifyRoundTrip((powerOfTwoBits + 1) | signBits[i], &verifiedCount, &failureCount);
		}
	}
	for (uint32_t significand = 1; significand <= FL_FLOAT_STRING_UT_SUBNORMAL_RANGE_COUNT; significand++)
	{
		FlFloatStringUtVerifyRoundTrip(significand, &verifiedCount, &failureCount);
		FlFloatStringUtVerifyRoundTrip((FL_FLOAT_STRING_UT_SIGNIFICAND_MASK + 1 - significand) | FL_FLOAT_STRING_UT_SIGN_BIT, &verifiedCount, &failureCount);
	}
	for (size_t n = sizeof(rangeFirstBits) / sizeof(rangeFirstBits[0]), i = 0; i < n; i++)
	{
		for (uint32_t offset = 0; offset < FL_FLOAT_STRING_UT_NINE_DIGIT_RANGE_COUNT; offset++)
		{
			FlFloatStringUtVerifyRoundTrip(rangeFirstBits[i] + offset, &verifiedCount, &failureCount);
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtToFloatRoundTrip_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatRoundTrip");
}

// Strings printed with printf must give back the float they were printed
// from: nine significant digits in scientific notation, the exact value with
// 120 significant digits in scientific notation and the exact value in fixed
// notation, which has up to 39 digits before the decimal point and up to 149
// digits after it. This does not depend on FlFloatToString.
static void FlFloatStringUtToFloatPrintfRoundTrip(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t printFailureCount = 0;
	for (uint64_t bitPattern = 0; bitPattern < FL_FLOAT_STRING_UT_BIT_PATTERN_COUNT; bitPattern += FL_FLOAT_STRING_UT_PRINTF_SWEEP_STRIDE)
	{
		uint32_t bits = (uint32_t)bitPattern;
		if ((bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) != FL_FLOAT_STRING_UT_EXPONENT_MASK)
		{
			double value = (double)FlFloatStringUtFromBits(bits);
			char text[FL_FLOAT_STRING_UT_FIXED_TEXT_SIZE];
			int length = snprintf(text, sizeof(text), "%.*e", FL_FLOAT_STRING_UT_ROUND_TRIP_FRACTION_DIGIT_COUNT, value);
			if (length <= 0 || (size_t)length >= sizeof(text))
			{
				printFailureCount++;
			}
			else
			{
				FlFloatStringUtExpectToFloat((size_t)length, text, bits, &verifiedCount, &failureCount);
			}
			length = snprintf(text, sizeof(text), "%.*e", FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT - 1, value);
			if (length <= 0 || (size_t)length >= sizeof(text))
			{
				printFailureCount++;
			}
			else
			{
				FlFloatStringUtExpectToFloat((size_t)length, text, bits, &verifiedCount, &failureCount);
			}
			length = snprintf(text, sizeof(text), "%.*f", FL_FLOAT_STRING_UT_FIXED_FRACTION_DIGIT_COUNT, value);
			if (length <= 0 || (size_t)length >= sizeof(text))
			{
				printFailureCount++;
			}
			else
			{
				FlFloatStringUtExpectToFloat((size_t)length, text, bits, &verifiedCount, &failureCount);
			}
		}
	}
	FL_UT_CHECK(printFailureCount == 0, "FlFloatStringUtToFloatPrintfRoundTrip_Print");
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtToFloatPrintfRoundTrip_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatPrintfRoundTrip");
}

// Pseudo-random decimal strings with one to forty digits, the decimal point
// in a random place or missing, a random sign and a random exponent or none.
// strtof must give the same float.
static void FlFloatStringUtToFloatRandomDecimals(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (uint32_t sampleIndex = 0; sampleIndex < FL_FLOAT_STRING_UT_RANDOM_DECIMAL_COUNT; sampleIndex++)
	{
		char text[FL_FLOAT_STRING_UT_RANDOM_TEXT_SIZE];
		size_t length = 0;
		uint32_t signChoice = FlFloatStringUtNextRandom(&randomState) % FL_FLOAT_STRING_UT_RANDOM_SIGN_CHOICES;
		if (signChoice != 0)
		{
			text[length++] = (signChoice == 1) ? '-' : '+';
		}
		// The decimal point is written before the digit with the index
		// pointIndex, after the last digit or not at all.
		uint32_t digitCount = 1 + FlFloatStringUtNextRandom(&randomState) % FL_FLOAT_STRING_UT_RANDOM_MAX_DIGIT_COUNT;
		uint32_t pointIndex = FlFloatStringUtNextRandom(&randomState) % (digitCount + 2);
		for (uint32_t i = 0; i < digitCount; i++)
		{
			if (i == pointIndex)
			{
				text[length++] = '.';
			}
			text[length++] = (char)('0' + FlFloatStringUtNextRandom(&randomState) % FL_FLOAT_STRING_UT_DECIMAL_BASE);
		}
		if (pointIndex == digitCount)
		{
			text[length++] = '.';
		}
		if (FlFloatStringUtNextRandom(&randomState) % FL_FLOAT_STRING_UT_RANDOM_EXPONENT_CHOICES != 0)
		{
			int exponent = FL_FLOAT_STRING_UT_RANDOM_MIN_EXPONENT + (int)(FlFloatStringUtNextRandom(&randomState) % FL_FLOAT_STRING_UT_RANDOM_EXPONENT_RANGE);
			const char* exponentFormat = (FlFloatStringUtNextRandom(&randomState) & 1) ? "e%d" : "E%+d";
			int exponentLength = snprintf(text + length, sizeof(text) - length, exponentFormat, exponent);
			if (exponentLength > 0 && (size_t)exponentLength < sizeof(text) - length)
			{
				length += (size_t)exponentLength;
			}
		}
		FlFloatStringUtExpectToFloat(length, text, FlFloatStringUtStrtofBits(length, text), &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount == FL_FLOAT_STRING_UT_RANDOM_DECIMAL_COUNT, "FlFloatStringUtToFloatRandomDecimals_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatRandomDecimals");
}

// The result must not depend on the floating-point rounding mode of the
// thread. Ties, values next to midpoints and values at the limits of the
// range are converted in every rounding mode and must always be rounded to
// nearest. The rounding mode is restored at the end.
static void FlFloatStringUtToFloatRoundingModes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlFloatStringUtToFloatSample samples[] = {
		{ FL_FLOAT_STRING_UT_LITERAL("0.1"), 0x3DCCCCCDu },
		{ FL_FLOAT_STRING_UT_LITERAL("-0.1"), 0xBDCCCCCDu },
		{ FL_FLOAT_STRING_UT_LITERAL("0.3"), 0x3E99999Au },
		{ FL_FLOAT_STRING_UT_LITERAL("3.1415927"), 0x40490FDBu },
		{ FL_FLOAT_STRING_UT_LITERAL("1e10"), 0x501502F9u },
		{ FL_FLOAT_STRING_UT_LITERAL("1e-10"), 0x2EDBE6FFu },
		{ FL_FLOAT_STRING_UT_LITERAL("16777217"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777219"), 0x4B800002u },
		{ FL_FLOAT_STRING_UT_LITERAL("-16777217"), 0xCB800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777217.00000000000000000001"), 0x4B800001u },
		{ FL_FLOAT_STRING_UT_LITERAL("16777216.99999999999999999999"), 0x4B800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("0.33333333333333333333333333333333"), 0x3EAAAAABu },
		{ FL_FLOAT_STRING_UT_LITERAL("3.4028235e38"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("340282356779733661637539395458142568447"), 0x7F7FFFFFu },
		{ FL_FLOAT_STRING_UT_LITERAL("340282356779733661637539395458142568448"), 0x7F800000u },
		{ FL_FLOAT_STRING_UT_LITERAL("7.006492321624085e-46"), 0x00000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("7.006492321624086e-46"), 0x00000001u },
		{ FL_FLOAT_STRING_UT_LITERAL("-1e-46"), 0x80000000u },
		{ FL_FLOAT_STRING_UT_LITERAL("1.17549428e-38"), 0x007FFFFFu }
	};
	static const int roundingModes[] = { FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO, FE_TONEAREST };
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t modeCount = sizeof(roundingModes) / sizeof(roundingModes[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	size_t modeFailureCount = 0;
	int originalMode = fegetround();
	for (size_t i = 0; i < modeCount; i++)
	{
		if (fesetround(roundingModes[i]) != 0)
		{
			modeFailureCount++;
		}
		else
		{
			FlFloatStringUtVerifyToFloatSamples(sampleCount, samples, 0, &verifiedCount, &failureCount, &testDataFailureCount);
		}
	}
	if (fesetround(originalMode) != 0)
	{
		modeFailureCount++;
	}
	FL_UT_CHECK(modeFailureCount == 0, "FlFloatStringUtToFloatRoundingModes_Mode");
	FL_UT_CHECK(fegetround() == originalMode, "FlFloatStringUtToFloatRoundingModes_Restored");
	FL_UT_CHECK(verifiedCount == sampleCount * modeCount, "FlFloatStringUtToFloatRoundingModes_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatRoundingModes");
}

// ---------------------------------------------------------------------------
// The decimal precision of float that the C standard requires
// ---------------------------------------------------------------------------

// The C standard (ISO/IEC 9899, 5.2.4.2.2) describes the decimal precision of
// float with two numbers of <float.h>. FLT_DIG is the number of significant
// digits of a decimal that survives a conversion to float and back to the
// same number of digits. FLT_DECIMAL_DIG, which the C11 standard added, is
// the number of significant digits of a decimal that every float survives a
// conversion to and back. C99 defines DECIMAL_DIG, the same number for the
// widest floating type, which is not less than that of float.

// The radix and the number of significand digits of the IEEE 754 binary32
// format, which FlFloatToString converts.
#define FL_FLOAT_STRING_UT_BINARY_RADIX 2
#define FL_FLOAT_STRING_UT_SIGNIFICAND_DIGIT_COUNT (FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT + 1)

// Every decimal of at most this many significant digits is verified for each decimal exponent.
#define FL_FLOAT_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT 3
// Number of the smallest and of the largest significands of FLT_DIG digits verified for each decimal exponent.
#define FL_FLOAT_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT 50u
// Number of pseudo-random significands of FLT_DIG digits verified for each decimal exponent.
#define FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_SIGNIFICAND_COUNT 500u
// Number of pseudo-random floats verified for each exponent in the tests that start from floats.
#define FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_FLOAT_COUNT 16u
// Distances between the bit patterns verified in the tests that start from floats. Both are prime numbers.
#define FL_FLOAT_STRING_UT_C_STANDARD_DECIMAL_SWEEP_STRIDE 524287u
#define FL_FLOAT_STRING_UT_C_STANDARD_ROUND_TRIP_SWEEP_STRIDE 131071u
// Decimals of seven significant digits, one more than FLT_DIG, from
// 8.600000e+09 upwards. They are 1000 apart and the floats between them are
// 1024 apart, so some floats are the nearest float of two of these decimals,
// of which only one can survive a conversion to float and back.
#define FL_FLOAT_STRING_UT_C_STANDARD_COLLISION_SIGNIFICAND 8600000u
#define FL_FLOAT_STRING_UT_C_STANDARD_COLLISION_EXPONENT 9
#define FL_FLOAT_STRING_UT_C_STANDARD_COLLISION_COUNT 1000u
// Size of the buffer of FlFloatStringUtWriteDecimal: a sign, the decimal and a null character.
#define FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE (FL_FLOAT_STRING_UT_DECIMAL_TEXT_SIZE + 2)

// Results of the checks of the precision that the C standard requires, in
// addition to the results above: a decimal did not survive a conversion to
// float and back, a decimal is outside the range of normalized floats and was
// not verified, a string with fewer digits than the shortest string gave back
// the float, and a decimal could not be written as a string.
#define FL_FLOAT_STRING_UT_RESULT_NOT_PRESERVED 12
#define FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE 13
#define FL_FLOAT_STRING_UT_RESULT_NOT_LIMITED 14
#define FL_FLOAT_STRING_UT_RESULT_DECIMAL_TEXT 15

typedef struct
{
	uint32_t significand;
	int exponent;
	int expectedResult;
} FlFloatStringUtCStandardDecimalSample;

// Significands of the floats next to the powers of two, of the powers of two
// themselves and of floats in the middle of their binades.
static const uint32_t FlFloatStringUtCStandardBoundarySignificands[] = {
	0x000000u, 0x000001u, 0x000002u, 0x000003u, 0x3FFFFFu, 0x400000u, 0x400001u,
	0x2AAAAAu, 0x555555u, 0x7FFFFDu, 0x7FFFFEu, 0x7FFFFFu };

// Returns 10^exponent. The exponent must be from 0 to FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT.
static uint32_t FlFloatStringUtGetPowerOfTen(int exponent)
{
	uint32_t power = 1;
	for (int i = 0; i < exponent; i++)
	{
		power *= FL_FLOAT_STRING_UT_DECIMAL_BASE;
	}
	return power;
}

// Returns FLT_DIG as the C standard defines it for a float of
// p = FL_FLOAT_STRING_UT_SIGNIFICAND_DIGIT_COUNT binary digits:
// floor((p - 1) * log10(2)), which is the largest q for which
// 10^q <= 2^(p - 1). It is computed with integers, so that no rounding is
// involved.
static int FlFloatStringUtGetPreservedDigitCount(void)
{
	uint64_t powerOfTwo = (uint64_t)1 << (FL_FLOAT_STRING_UT_SIGNIFICAND_DIGIT_COUNT - 1);
	uint64_t powerOfTen = FL_FLOAT_STRING_UT_DECIMAL_BASE;
	int digitCount = 0;
	while (powerOfTen <= powerOfTwo)
	{
		digitCount++;
		powerOfTen *= FL_FLOAT_STRING_UT_DECIMAL_BASE;
	}
	return digitCount;
}

// Returns FLT_DECIMAL_DIG as the C11 standard defines it for a float of
// p = FL_FLOAT_STRING_UT_SIGNIFICAND_DIGIT_COUNT binary digits:
// ceil(1 + p * log10(2)), which is the smallest n for which
// 10^(n - 1) > 2^p. It is computed with integers, so that no rounding is
// involved.
static int FlFloatStringUtGetRoundTripDigitCount(void)
{
	uint64_t powerOfTwo = (uint64_t)1 << FL_FLOAT_STRING_UT_SIGNIFICAND_DIGIT_COUNT;
	uint64_t powerOfTen = 1;
	int digitCount = 1;
	while (powerOfTen <= powerOfTwo)
	{
		digitCount++;
		powerOfTen *= FL_FLOAT_STRING_UT_DECIMAL_BASE;
	}
	return digitCount;
}

// Sets the decimal to the number with the given sign whose significant digits
// are the digits of the significand without the zeros at its end and whose
// first digit has the given decimal exponent. The significand must not be
// zero and must have at most FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT digits.
static void FlFloatStringUtMakeDecimal(int isNegative, uint32_t significand, int exponent, _Out_ FlFloatStringUtDecimal* decimal)
{
	memset(decimal, 0, sizeof(*decimal));
	decimal->isNegative = isNegative;
	decimal->exponent = exponent;
	// The digits from the last one to the first one.
	char reversedDigits[FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT];
	int reversedDigitCount = 0;
	for (uint32_t remainingDigits = significand; remainingDigits != 0 && reversedDigitCount < FL_FLOAT_STRING_UT_MAX_DIGIT_COUNT; remainingDigits /= FL_FLOAT_STRING_UT_DECIMAL_BASE)
	{
		reversedDigits[reversedDigitCount] = (char)('0' + remainingDigits % FL_FLOAT_STRING_UT_DECIMAL_BASE);
		reversedDigitCount++;
	}
	int zeroCount = 0;
	while (zeroCount < reversedDigitCount && reversedDigits[zeroCount] == '0')
	{
		zeroCount++;
	}
	for (int i = reversedDigitCount - 1; i >= zeroCount; i--)
	{
		decimal->digits[decimal->digitCount] = reversedDigits[i];
		decimal->digitCount++;
	}
}

// Writes the decimal in scientific notation to a null terminated string.
// Returns the length of the string, or zero when the decimal could not be written.
static size_t FlFloatStringUtWriteDecimal(_In_ const FlFloatStringUtDecimal* decimal, _Out_writes_z_(FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE) char* text)
{
	size_t signLength = 0;
	if (decimal->isNegative)
	{
		text[0] = '-';
		signLength = 1;
	}
	size_t length = FlFloatStringUtFormatDecimal(FL_FLOAT_STRING_UT_NOTATION_SCIENTIFIC, (size_t)decimal->digitCount, decimal->digits, decimal->exponent, text + signLength);
	if (length == 0)
	{
		text[0] = 0;
		return 0;
	}
	text[signLength + length] = 0;
	return signLength + length;
}

// Verifies that the decimal survives a conversion to float and back. strtof
// converts the decimal to the nearest float, which FlFloatToString must write
// as the same decimal with every precision from the number of digits of the
// decimal to FL_FLOAT_STRING_UNLIMITED_PRECISION. For a decimal of at most
// FLT_DIG significant digits in the range of normalized floats the C standard
// guarantees that the float rounded to the number of digits of the decimal
// is the decimal again. Then no other decimal of at most FLT_DIG digits
// converts to the same float, so the decimal is also the shortest string of
// the float, which FlFloatToString writes with every greater precision.
//
// A decimal outside the range of normalized floats is not verified. Whether
// it is in the range is decided with the double nearest to it. The limits of
// the range are doubles, so rounding to double keeps the order of the decimal
// and a limit, unless the decimal is within half a unit in the last place of
// the double from the limit, which no decimal of a few digits is.
//
// Returns FL_FLOAT_STRING_UT_RESULT_OK, FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE
// or the result code of the first failed check.
static int FlFloatStringUtVerifyDecimalPreserved(_In_ const FlFloatStringUtDecimal* decimal)
{
	char text[FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE];
	if (FlFloatStringUtWriteDecimal(decimal, text) == 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_DECIMAL_TEXT;
	}
	double value = strtod(text, NULL);
	double magnitude = decimal->isNegative ? -value : value;
	if (magnitude < (double)FLT_MIN || magnitude > (double)FLT_MAX)
	{
		return FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE;
	}
	uint32_t bits = FlFloatStringUtToBits(strtof(text, NULL));
	for (int precision = decimal->digitCount; precision <= FL_FLOAT_STRING_UNLIMITED_PRECISION; precision++)
	{
		char writtenText[FL_FLOAT_STRING_UT_TEXT_SIZE];
		size_t writtenLength = FlFloatStringUtConvertWithPrecision(bits, precision, writtenText);
		if (writtenLength == 0)
		{
			return FL_FLOAT_STRING_UT_RESULT_CONTRACT;
		}
		FlFloatStringUtDecimal writtenDecimal;
		if (!FlFloatStringUtParse(writtenLength, writtenText, &writtenDecimal))
		{
			return FL_FLOAT_STRING_UT_RESULT_GRAMMAR;
		}
		if (writtenDecimal.isNegative != decimal->isNegative || writtenDecimal.digitCount != decimal->digitCount ||
			!FlFloatStringUtDecimalEquals(&writtenDecimal, decimal->digits, decimal->exponent))
		{
			return FL_FLOAT_STRING_UT_RESULT_NOT_PRESERVED;
		}
	}
	return FL_FLOAT_STRING_UT_RESULT_OK;
}

// Verifies that the decimal survives a conversion to float and back, counts
// the decimal as verified, or as skipped when it is outside the range of
// normalized floats, and prints a diagnostic line for the first few failures.
static void FlFloatStringUtVerifyDecimalAndCount(_In_ const FlFloatStringUtDecimal* decimal, _Inout_ size_t* verifiedCount, _Inout_ size_t* skippedCount, _Inout_ size_t* failureCount)
{
	int result = FlFloatStringUtVerifyDecimalPreserved(decimal);
	if (result == FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE)
	{
		(*skippedCount)++;
		return;
	}
	(*verifiedCount)++;
	if (result != FL_FLOAT_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
		{
			char text[FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE];
			(void)FlFloatStringUtWriteDecimal(decimal, text);
			printf("  decimal %s failed check %d\n", text, result);
		}
		(*failureCount)++;
	}
}

// Writes the float with the given bits with every precision from 1 to FLT_DIG
// and verifies that each string survives a conversion to float and back. A
// string outside the range of normalized floats is counted as skipped. Zeros,
// infinities and NaNs have no digits, so they are not verified.
static void FlFloatStringUtVerifyLimitedPrecisionPreserved(uint32_t bits, _Inout_ size_t* verifiedCount, _Inout_ size_t* skippedCount, _Inout_ size_t* failureCount)
{
	if ((bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) == FL_FLOAT_STRING_UT_EXPONENT_MASK || (bits & ~FL_FLOAT_STRING_UT_SIGN_BIT) == 0)
	{
		return;
	}
	for (int precision = FL_FLOAT_STRING_UT_MIN_PRECISION; precision <= FLT_DIG; precision++)
	{
		char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
		size_t length = FlFloatStringUtConvertWithPrecision(bits, precision, text);
		int result = FL_FLOAT_STRING_UT_RESULT_CONTRACT;
		if (length != 0)
		{
			FlFloatStringUtDecimal decimal;
			result = FlFloatStringUtParse(length, text, &decimal) ? FlFloatStringUtVerifyDecimalPreserved(&decimal) : FL_FLOAT_STRING_UT_RESULT_GRAMMAR;
		}
		if (result == FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE)
		{
			(*skippedCount)++;
		}
		else
		{
			(*verifiedCount)++;
			if (result != FL_FLOAT_STRING_UT_RESULT_OK)
			{
				if (*failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
				{
					printf("  float bits 0x%08X precision %d failed check %d, string \"%s\"\n", (unsigned int)bits, precision, result, text);
				}
				(*failureCount)++;
			}
		}
	}
}

// Verifies the round trip of the float with the given bits, which must not
// be a NaN, through strings converted back with strtof. The string written
// with a precision from 1 to roundTripDigitCount must give back the float
// exactly when the precision is not less than the number of significant
// digits of the shortest string, which is one for zeros and infinities. The
// string written with DECIMAL_DIG must be the shortest string. Sets
// *isLostWithOneDigitLess to nonzero when the string written with
// roundTripDigitCount - 1 digits does not give back the float. Returns
// FL_FLOAT_STRING_UT_RESULT_OK or the result code of the first failed check.
static int FlFloatStringUtVerifyRoundTripDigits(uint32_t bits, int roundTripDigitCount, _Out_ int* isLostWithOneDigitLess)
{
	*isLostWithOneDigitLess = 0;
	char shortestText[FL_FLOAT_STRING_UT_TEXT_SIZE];
	size_t shortestLength = FlFloatStringUtConvert(bits, shortestText);
	if (shortestLength == 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_CONTRACT;
	}
	int shortestDigitCount = 1;
	if ((bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) != FL_FLOAT_STRING_UT_EXPONENT_MASK && (bits & ~FL_FLOAT_STRING_UT_SIGN_BIT) != 0)
	{
		FlFloatStringUtDecimal shortestDecimal;
		if (!FlFloatStringUtParse(shortestLength, shortestText, &shortestDecimal))
		{
			return FL_FLOAT_STRING_UT_RESULT_GRAMMAR;
		}
		shortestDigitCount = shortestDecimal.digitCount;
	}
	for (int precision = FL_FLOAT_STRING_UT_MIN_PRECISION; precision <= roundTripDigitCount; precision++)
	{
		char limitedText[FL_FLOAT_STRING_UT_TEXT_SIZE];
		if (FlFloatStringUtConvertWithPrecision(bits, precision, limitedText) == 0)
		{
			return FL_FLOAT_STRING_UT_RESULT_CONTRACT;
		}
		int roundTrips = FlFloatStringUtToBits(strtof(limitedText, NULL)) == bits;
		if (precision >= shortestDigitCount && !roundTrips)
		{
			return FL_FLOAT_STRING_UT_RESULT_ROUND_TRIP;
		}
		if (precision < shortestDigitCount && roundTrips)
		{
			return FL_FLOAT_STRING_UT_RESULT_NOT_LIMITED;
		}
		if (precision == roundTripDigitCount - 1 && !roundTrips)
		{
			*isLostWithOneDigitLess = 1;
		}
	}
	char decimalDigitText[FL_FLOAT_STRING_UT_TEXT_SIZE];
	size_t decimalDigitLength = FlFloatStringUtConvertWithPrecision(bits, DECIMAL_DIG, decimalDigitText);
	if (decimalDigitLength == 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_CONTRACT;
	}
	if (decimalDigitLength != shortestLength || memcmp(decimalDigitText, shortestText, shortestLength) != 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_NOT_UNLIMITED;
	}
	return FL_FLOAT_STRING_UT_RESULT_OK;
}

// Verifies the round trip of the float with FlFloatStringUtVerifyRoundTripDigits,
// counts the float, and the floats that one digit less than roundTripDigitCount
// is not enough for, and prints a diagnostic line for the first few failures.
static void FlFloatStringUtVerifyRoundTripDigitsAndCount(uint32_t bits, int roundTripDigitCount, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* lostWithOneDigitLessCount)
{
	int isLostWithOneDigitLess = 0;
	int result = FlFloatStringUtVerifyRoundTripDigits(bits, roundTripDigitCount, &isLostWithOneDigitLess);
	(*verifiedCount)++;
	if (isLostWithOneDigitLess)
	{
		(*lostWithOneDigitLessCount)++;
	}
	if (result != FL_FLOAT_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
		{
			char text[FL_FLOAT_STRING_UT_TEXT_SIZE];
			(void)FlFloatStringUtConvert(bits, text);
			printf("  float bits 0x%08X failed check %d, string \"%s\"\n", (unsigned int)bits, result, text);
		}
		(*failureCount)++;
	}
}

// The digit counts of <float.h> that the following tests use are the ones
// that the C standard derives from the IEEE 754 binary32 format, and
// FL_FLOAT_STRING_UNLIMITED_PRECISION is the number of digits that the
// standard requires for a round trip of every float. DECIMAL_DIG of C99,
// which is for the widest floating type, is not less than that.
static void FlFloatStringUtCStandardDigitCounts(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	int preservedDigitCount = FlFloatStringUtGetPreservedDigitCount();
	int roundTripDigitCount = FlFloatStringUtGetRoundTripDigitCount();
	FL_UT_CHECK(FLT_RADIX == FL_FLOAT_STRING_UT_BINARY_RADIX, "FlFloatStringUtCStandardDigitCounts_Radix");
	FL_UT_CHECK(FLT_MANT_DIG == FL_FLOAT_STRING_UT_SIGNIFICAND_DIGIT_COUNT, "FlFloatStringUtCStandardDigitCounts_SignificandDigits");
	FL_UT_CHECK(FLT_DIG == preservedDigitCount, "FlFloatStringUtCStandardDigitCounts_PreservedDigits");
#ifdef FLT_DECIMAL_DIG
	FL_UT_CHECK(FLT_DECIMAL_DIG == roundTripDigitCount, "FlFloatStringUtCStandardDigitCounts_RoundTripDigits");
#endif // FLT_DECIMAL_DIG
	FL_UT_CHECK(DECIMAL_DIG >= roundTripDigitCount, "FlFloatStringUtCStandardDigitCounts_WidestTypeDigits");
	FL_UT_CHECK(FL_FLOAT_STRING_UNLIMITED_PRECISION == roundTripDigitCount, "FlFloatStringUtCStandardDigitCounts_UnlimitedPrecision");
}

// FLT_DIG: a decimal of at most FLT_DIG significant digits in the range of
// normalized floats survives a conversion to float and back. Verified for
// every decimal exponent from FLT_MIN_10_EXP - 1, whose decade contains
// FLT_MIN, to FLT_MAX_10_EXP, whose decade contains FLT_MAX, with every
// decimal of up to FL_FLOAT_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT
// significant digits, with the smallest and the largest significands of
// FLT_DIG digits and with pseudo-random significands of FLT_DIG digits, in
// alternating signs. The decimals of the decades at the two ends that are
// outside the range are skipped. Decimals of FLT_DIG digits next to FLT_MIN
// and FLT_MAX verify where the range ends. Finally the check is shown to be
// able to fail: of decimals of one digit more than FLT_DIG, some do not survive.
static void FlFloatStringUtCStandardDecimalDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Decimals of FLT_DIG digits next to FLT_MIN, 1.17549435e-38, and next to
	// FLT_MAX, 3.40282347e+38, and whether they are in the range.
	static const FlFloatStringUtCStandardDecimalSample limitSamples[] = {
		{ 117549u, FLT_MIN_10_EXP - 1, FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE },
		{ 117550u, FLT_MIN_10_EXP - 1, FL_FLOAT_STRING_UT_RESULT_OK },
		{ 117551u, FLT_MIN_10_EXP - 1, FL_FLOAT_STRING_UT_RESULT_OK },
		{ 340281u, FLT_MAX_10_EXP, FL_FLOAT_STRING_UT_RESULT_OK },
		{ 340282u, FLT_MAX_10_EXP, FL_FLOAT_STRING_UT_RESULT_OK },
		{ 340283u, FLT_MAX_10_EXP, FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE }
	};
	uint32_t smallestShortSignificand = FlFloatStringUtGetPowerOfTen(FL_FLOAT_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT - 1);
	uint32_t largestShortSignificand = FlFloatStringUtGetPowerOfTen(FL_FLOAT_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT) - 1;
	uint32_t smallestSignificand = FlFloatStringUtGetPowerOfTen(FLT_DIG - 1);
	uint32_t largestSignificand = FlFloatStringUtGetPowerOfTen(FLT_DIG) - 1;
	size_t verifiedCount = 0;
	size_t skippedCount = 0;
	size_t failureCount = 0;
	uint32_t sampleIndex = 0;
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (int exponent = FLT_MIN_10_EXP - 1; exponent <= FLT_MAX_10_EXP; exponent++)
	{
		FlFloatStringUtDecimal decimal;
		for (uint32_t significand = smallestShortSignificand; significand <= largestShortSignificand; significand++)
		{
			FlFloatStringUtMakeDecimal((int)(sampleIndex & 1), significand, exponent, &decimal);
			FlFloatStringUtVerifyDecimalAndCount(&decimal, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
		for (uint32_t offset = 0; offset < FL_FLOAT_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT; offset++)
		{
			FlFloatStringUtMakeDecimal((int)(sampleIndex & 1), smallestSignificand + offset, exponent, &decimal);
			FlFloatStringUtVerifyDecimalAndCount(&decimal, &verifiedCount, &skippedCount, &failureCount);
			FlFloatStringUtMakeDecimal((int)(sampleIndex & 1), largestSignificand - offset, exponent, &decimal);
			FlFloatStringUtVerifyDecimalAndCount(&decimal, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
		for (uint32_t i = 0; i < FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_SIGNIFICAND_COUNT; i++)
		{
			uint32_t significand = smallestSignificand + FlFloatStringUtNextRandom(&randomState) % (largestSignificand - smallestSignificand + 1);
			FlFloatStringUtMakeDecimal((int)(sampleIndex & 1), significand, exponent, &decimal);
			FlFloatStringUtVerifyDecimalAndCount(&decimal, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
	}
	// Only decimals of the decades at the two ends of the range can be outside it.
	size_t decimalsPerExponent = (size_t)(largestShortSignificand - smallestShortSignificand + 1) +
		2 * (size_t)FL_FLOAT_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT + FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_SIGNIFICAND_COUNT;
	FL_UT_CHECK(verifiedCount != 0 && skippedCount < 2 * decimalsPerExponent, "FlFloatStringUtCStandardDecimalDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtCStandardDecimalDigits");

	for (size_t n = sizeof(limitSamples) / sizeof(limitSamples[0]), i = 0; i < n; i++)
	{
		for (int isNegative = 0; isNegative <= 1; isNegative++)
		{
			FlFloatStringUtDecimal decimal;
			FlFloatStringUtMakeDecimal(isNegative, limitSamples[i].significand, limitSamples[i].exponent, &decimal);
			int result = FlFloatStringUtVerifyDecimalPreserved(&decimal);
			if (result != limitSamples[i].expectedResult)
			{
				char text[FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE];
				(void)FlFloatStringUtWriteDecimal(&decimal, text);
				printf("  decimal %s gave result %d, expected %d\n", text, result, limitSamples[i].expectedResult);
			}
			FL_UT_CHECK(result == limitSamples[i].expectedResult, "FlFloatStringUtCStandardDecimalDigits_RangeLimits");
		}
	}

	// The decimals of up to FLT_DIG digits among the collision decimals must
	// survive and some of the ones with more digits must not.
	size_t notPreservedCount = 0;
	size_t collisionFailureCount = 0;
	for (uint32_t offset = 0; offset < FL_FLOAT_STRING_UT_C_STANDARD_COLLISION_COUNT; offset++)
	{
		FlFloatStringUtDecimal decimal;
		FlFloatStringUtMakeDecimal(0, FL_FLOAT_STRING_UT_C_STANDARD_COLLISION_SIGNIFICAND + offset, FL_FLOAT_STRING_UT_C_STANDARD_COLLISION_EXPONENT, &decimal);
		int result = FlFloatStringUtVerifyDecimalPreserved(&decimal);
		if (result == FL_FLOAT_STRING_UT_RESULT_NOT_PRESERVED && decimal.digitCount > FLT_DIG)
		{
			notPreservedCount++;
		}
		else if (result != FL_FLOAT_STRING_UT_RESULT_OK)
		{
			collisionFailureCount++;
		}
	}
	FL_UT_CHECK(collisionFailureCount == 0, "FlFloatStringUtCStandardDecimalDigits_Collisions");
	FL_UT_CHECK(notPreservedCount != 0, "FlFloatStringUtCStandardDecimalDigits_Sensitivity");
}

// A string written with a precision of at most FLT_DIG has at most FLT_DIG
// significant digits, so by FLT_DIG it survives a conversion to float and
// back when it is in the range of normalized floats: the float that strtof
// gives for it is written as the same string with the same precision and
// with every greater precision. Unlike the decimals of
// FlFloatStringUtCStandardDecimalDigits, which are the shortest strings of
// their floats, these strings are mostly floats rounded to fewer digits than
// their shortest strings have. Verified with every precision from 1 to
// FLT_DIG for bit patterns spread evenly over all floats and for boundary and
// pseudo-random significands of every exponent of normal floats.
static void FlFloatStringUtCStandardLimitedPrecision(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t skippedCount = 0;
	size_t failureCount = 0;
	for (uint64_t bitPattern = 0; bitPattern < FL_FLOAT_STRING_UT_BIT_PATTERN_COUNT; bitPattern += FL_FLOAT_STRING_UT_C_STANDARD_DECIMAL_SWEEP_STRIDE)
	{
		FlFloatStringUtVerifyLimitedPrecisionPreserved((uint32_t)bitPattern, &verifiedCount, &skippedCount, &failureCount);
	}
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (uint32_t rawExponent = 1; rawExponent <= FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint32_t exponentBits = rawExponent << FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT;
		uint32_t signBit = (rawExponent & 1) ? FL_FLOAT_STRING_UT_SIGN_BIT : 0;
		for (size_t n = sizeof(FlFloatStringUtCStandardBoundarySignificands) / sizeof(FlFloatStringUtCStandardBoundarySignificands[0]), i = 0; i < n; i++)
		{
			FlFloatStringUtVerifyLimitedPrecisionPreserved(exponentBits | FlFloatStringUtCStandardBoundarySignificands[i] | signBit, &verifiedCount, &skippedCount, &failureCount);
		}
		for (uint32_t i = 0; i < FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_FLOAT_COUNT; i++)
		{
			uint32_t randomValue = FlFloatStringUtNextRandom(&randomState);
			uint32_t bits = exponentBits | (randomValue & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_FLOAT_STRING_UT_SIGN_BIT);
			FlFloatStringUtVerifyLimitedPrecisionPreserved(bits, &verifiedCount, &skippedCount, &failureCount);
		}
	}
	// Strings are outside the range only for subnormal floats and for floats next to the limits of the range.
	FL_UT_CHECK(verifiedCount != 0 && skippedCount < verifiedCount, "FlFloatStringUtCStandardLimitedPrecision_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtCStandardLimitedPrecision");
}

// FLT_DECIMAL_DIG: every float survives a conversion to a decimal of
// FLT_DECIMAL_DIG significant digits and back. The number of digits is
// computed with the formula of the C11 standard, which added
// FLT_DECIMAL_DIG, and the strings written with that precision and with
// DECIMAL_DIG of C99 must give back the same float with strtof. More
// precisely, the string written with a precision p gives back the float
// exactly when p is not less than the number of digits of the shortest
// string, so one digit less than FLT_DECIMAL_DIG is not enough for every
// float. Verified for zeros, infinities, the limits of the range, bit
// patterns spread evenly over all floats and boundary and pseudo-random
// significands of every exponent.
static void FlFloatStringUtCStandardRoundTripDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint32_t specialBits[] = {
		// Zeros and infinities.
		0x00000000u, 0x80000000u, 0x7F800000u, 0xFF800000u,
		// The smallest and the largest subnormal floats, FLT_MIN and FLT_MAX.
		0x00000001u, 0x807FFFFFu, 0x00800000u, 0xFF7FFFFFu,
		// Floats whose shortest strings have nine digits: 1000.00006 and -1.00000005e+15.
		0x447A0001u, 0xD8635FAAu };
	int roundTripDigitCount = FlFloatStringUtGetRoundTripDigitCount();
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t lostWithOneDigitLessCount = 0;
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtVerifyRoundTripDigitsAndCount(specialBits[i], roundTripDigitCount, &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
	}
	for (uint64_t bitPattern = 0; bitPattern < FL_FLOAT_STRING_UT_BIT_PATTERN_COUNT; bitPattern += FL_FLOAT_STRING_UT_C_STANDARD_ROUND_TRIP_SWEEP_STRIDE)
	{
		// A NaN can not give back its bits, because every NaN is written as "nan".
		uint32_t bits = (uint32_t)bitPattern;
		if ((bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) != FL_FLOAT_STRING_UT_EXPONENT_MASK || (bits & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK) == 0)
		{
			FlFloatStringUtVerifyRoundTripDigitsAndCount(bits, roundTripDigitCount, &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
		}
	}
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (uint32_t rawExponent = 0; rawExponent <= FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint32_t exponentBits = rawExponent << FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT;
		uint32_t signBit = (rawExponent & 1) ? FL_FLOAT_STRING_UT_SIGN_BIT : 0;
		for (size_t n = sizeof(FlFloatStringUtCStandardBoundarySignificands) / sizeof(FlFloatStringUtCStandardBoundarySignificands[0]), i = 0; i < n; i++)
		{
			FlFloatStringUtVerifyRoundTripDigitsAndCount(exponentBits | FlFloatStringUtCStandardBoundarySignificands[i] | signBit, roundTripDigitCount, &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
		}
		for (uint32_t i = 0; i < FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_FLOAT_COUNT; i++)
		{
			uint32_t randomValue = FlFloatStringUtNextRandom(&randomState);
			uint32_t bits = exponentBits | (randomValue & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_FLOAT_STRING_UT_SIGN_BIT);
			FlFloatStringUtVerifyRoundTripDigitsAndCount(bits, roundTripDigitCount, &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtCStandardRoundTripDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtCStandardRoundTripDigits");
	FL_UT_CHECK(lostWithOneDigitLessCount != 0, "FlFloatStringUtCStandardRoundTripDigits_OneDigitLess");
}

// ---------------------------------------------------------------------------
// The decimal precision of float that the C standard requires of FlStringToFloat
// ---------------------------------------------------------------------------

// The C standard states the precision of a conversion from decimal to float
// in three ways. FLT_DIG (5.2.4.2.2) is the number of significant digits of a
// decimal that survives a conversion to float and back to the same number of
// digits. FLT_DECIMAL_DIG, which the C11 standard added, is the number of
// significant digits of a decimal that every float survives a conversion to
// and back. The description of strtof (7.20.1.3 of C99) recommends, and
// Annex F (F.5) requires for IEC 60559 arithmetic, that a decimal of at most
// DECIMAL_DIG significant digits is rounded correctly, and that a decimal of
// more digits gives one of the floats that the two decimals of DECIMAL_DIG
// digits around it give. This applies to the default rounding mode, to
// nearest, which is the only one that FlStringToFloat uses. FlStringToFloat
// rounds every decimal correctly, which meets all of these requirements, and
// the following tests verify each of them as the standard states it. The
// significand of FLT_MANT_DIG binary digits and the limits of the range that
// <float.h> describes are verified too.
//
// The expected results are computed from exact decimal expansions printed
// with printf, as in FlFloatStringUtToFloatMidpoints, and not with strtof.
// The C standard only recommends that strtof rounds correctly, and the C
// library of Visual Studio 2019 does not: it rounds some decimals that are
// exactly halfway between two floats, such as 32768.384765625, to the float
// with the odd significand.

// Result of the checks of FlStringToFloat in addition to the results above:
// the float is not the one nearest to the decimal, or the decimal is halfway
// between two floats and the float is not the one with the even significand.
#define FL_FLOAT_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED 16

// Given to FlFloatStringUtVerifyToFloatDecimalAndCount as the expected bits
// when the result must be verified against the exact midpoints around it.
// These are the bits of a NaN, which FlStringToFloat never returns.
#define FL_FLOAT_STRING_UT_NEAREST_FLOAT_BITS 0xFFFFFFFFu

// The least number of significant digits for which the two decimals of that
// many digits next to the midpoint between two adjacent floats are nearer to
// it than to any other midpoint. A unit in the ninth digit is at most 10^-8
// of the midpoint, and the distance from the midpoint to the next midpoint on
// either side is more than half the distance between the two floats, which is
// more than 2^-25, about 3 * 10^-8, of the midpoint. So such a decimal below
// the midpoint must give the lower float and one above it the upper float.
#define FL_FLOAT_STRING_UT_C_STANDARD_NEAR_MIDPOINT_DIGIT_COUNT 9
// Number of digit counts above DECIMAL_DIG that the midpoints are also cut to.
#define FL_FLOAT_STRING_UT_C_STANDARD_EXTRA_DIGIT_COUNT 3
// Number of pseudo-random significands of every exponent whose midpoints are verified.
#define FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_MIDPOINT_COUNT 4u
// Distance between the integers verified, a prime number, and the number of
// integers verified on each side of every power of two.
#define FL_FLOAT_STRING_UT_C_STANDARD_INTEGER_STRIDE 257u
#define FL_FLOAT_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT 3u
// Size of the buffer of the digits of an integer: the ten digits of a 32-bit
// integer and a null character.
#define FL_FLOAT_STRING_UT_C_STANDARD_INTEGER_DIGITS_SIZE 16

// The decimals of DECIMAL_DIG digits and of a few more are cut from exact
// decimal expansions, which have FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT digits.
#if DECIMAL_DIG + FL_FLOAT_STRING_UT_C_STANDARD_EXTRA_DIGIT_COUNT >= FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT
#error "DECIMAL_DIG is too large for the exact decimal expansions of the tests."
#endif

// A decimal d1.d2...dn * 10^exponent, given by its digits as a null
// terminated string and the exponent of its first digit, with the bits of
// the float that it must give.
typedef struct
{
	const char* digits;
	int exponent;
	uint32_t expectedBits;
} FlFloatStringUtToFloatDecimalSample;

// A power of ten 10^exponent with the range of the bits of the float that it must give.
typedef struct
{
	int exponent;
	uint32_t minBits;
	uint32_t maxBits;
} FlFloatStringUtPowerOfTenRangeSample;

// Compares the positive decimals a1.a2...am * 10^firstExponent and
// b1.b2...bn * 10^secondExponent, whose first digits a1 and b1 are not zero.
// Returns -1, 0 or 1 when the first decimal is less than, equal to or greater
// than the second.
static int FlFloatStringUtCompareDecimals(size_t firstDigitCount, _In_reads_(firstDigitCount) const char* firstDigits, int firstExponent, size_t secondDigitCount, _In_reads_(secondDigitCount) const char* secondDigits, int secondExponent)
{
	if (firstExponent != secondExponent)
	{
		return (firstExponent < secondExponent) ? -1 : 1;
	}
	size_t digitCount = (firstDigitCount > secondDigitCount) ? firstDigitCount : secondDigitCount;
	for (size_t i = 0; i < digitCount; i++)
	{
		// The digits after the end of a decimal are zeros.
		char firstDigit = (i < firstDigitCount) ? firstDigits[i] : '0';
		char secondDigit = (i < secondDigitCount) ? secondDigits[i] : '0';
		if (firstDigit != secondDigit)
		{
			return (firstDigit < secondDigit) ? -1 : 1;
		}
	}
	return 0;
}

// Verifies that the float with the given bits is the float nearest to the
// decimal (-1)^isNegative * d1.d2...dn * 10^exponent, whose first digit d1 is
// not zero, and that a decimal halfway between two adjacent floats gave the
// one with the even significand. The decimal is compared with the exact
// midpoints between the float and its neighbours. It must not be less than
// the midpoint with the float below, which zero does not have, nor greater
// than the midpoint with the float above, which infinity does not have, and
// it may be equal to one of them only when the significand of the float is
// even. The midpoint above the largest finite float is the one with 2^128.
// Returns FL_FLOAT_STRING_UT_RESULT_OK or the result code of the first failed check.
static int FlFloatStringUtVerifyCorrectlyRounded(int isNegative, size_t digitCount, _In_reads_(digitCount) const char* digits, int exponent, uint32_t bits)
{
	if (digitCount == 0 || digits[0] < '1' || digits[0] > '9')
	{
		return FL_FLOAT_STRING_UT_RESULT_DECIMAL_TEXT;
	}
	if ((int)(bits >> FL_FLOAT_STRING_UT_SIGN_SHIFT) != isNegative)
	{
		return FL_FLOAT_STRING_UT_RESULT_SIGN;
	}
	uint32_t magnitudeBits = bits & ~FL_FLOAT_STRING_UT_SIGN_BIT;
	if (magnitudeBits > FL_FLOAT_STRING_UT_INFINITY_BITS)
	{
		return FL_FLOAT_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED;
	}
	char midpointDigits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT];
	int midpointExponent;
	if (magnitudeBits != 0)
	{
		size_t midpointDigitCount = FlFloatStringUtGetMidpointDigits(magnitudeBits - 1, midpointDigits, &midpointExponent);
		if (midpointDigitCount == 0)
		{
			return FL_FLOAT_STRING_UT_RESULT_EXPANSION;
		}
		int comparison = FlFloatStringUtCompareDecimals(digitCount, digits, exponent, midpointDigitCount, midpointDigits, midpointExponent);
		if (comparison < 0 || (comparison == 0 && (magnitudeBits & 1) != 0))
		{
			return FL_FLOAT_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED;
		}
	}
	if (magnitudeBits != FL_FLOAT_STRING_UT_INFINITY_BITS)
	{
		size_t midpointDigitCount = FlFloatStringUtGetMidpointDigits(magnitudeBits, midpointDigits, &midpointExponent);
		if (midpointDigitCount == 0)
		{
			return FL_FLOAT_STRING_UT_RESULT_EXPANSION;
		}
		int comparison = FlFloatStringUtCompareDecimals(digitCount, digits, exponent, midpointDigitCount, midpointDigits, midpointExponent);
		if (comparison > 0 || (comparison == 0 && (magnitudeBits & 1) != 0))
		{
			return FL_FLOAT_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED;
		}
	}
	return FL_FLOAT_STRING_UT_RESULT_OK;
}

// Rounds the exact decimal expansion half to even to digitCount significant
// digits like FlFloatStringUtRoundExactDecimal, but keeps the zeros at the
// end, so that there are always digitCount digits, and allows up to
// FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT - 1 digits. Writes the digits to
// digits and the exponent of the first digit to *exponent.
static void FlFloatStringUtRoundExactDigits(_In_ const FlFloatStringUtExactDecimal* exact, int digitCount, _Out_writes_(digitCount) char* digits, _Out_ int* exponent)
{
	memcpy(digits, exact->digits, (size_t)digitCount);
	*exponent = exact->exponent;
	char firstRemainingDigit = exact->digits[digitCount];
	int hasLaterNonzeroDigit = 0;
	for (size_t i = (size_t)digitCount + 1; i < FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT; i++)
	{
		if (exact->digits[i] != '0')
		{
			hasLaterNonzeroDigit = 1;
		}
	}
	int roundUp;
	if (firstRemainingDigit != '5')
	{
		roundUp = firstRemainingDigit > '5';
	}
	else if (hasLaterNonzeroDigit)
	{
		roundUp = 1;
	}
	else
	{
		roundUp = (digits[digitCount - 1] - '0') & 1;
	}
	if (roundUp)
	{
		FlFloatStringUtIncrement(digitCount, digits, exponent);
	}
}

// Writes the decimal (-1)^isNegative * d1.d2...dn * 10^exponent to a null
// terminated string in the given notation of FlFloatStringUtFormatDecimal.
// Returns the length of the string, or zero when the decimal could not be
// written, in which case the string is empty.
static size_t FlFloatStringUtWriteSignedDecimal(int notation, int isNegative, size_t digitCount, _In_reads_(digitCount) const char* digits, int exponent, _Out_writes_z_(FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE) char* text)
{
	size_t signLength = 0;
	if (isNegative)
	{
		text[0] = '-';
		signLength = 1;
	}
	size_t length = FlFloatStringUtFormatDecimal(notation, digitCount, digits, exponent, text + signLength);
	if (length == 0)
	{
		text[0] = 0;
		return 0;
	}
	text[signLength + length] = 0;
	return signLength + length;
}

// Writes the decimal (-1)^isNegative * d1.d2...dn * 10^exponent in the given
// notation and converts it with FlStringToFloat. When expectedBits is
// FL_FLOAT_STRING_UT_NEAREST_FLOAT_BITS, the first digit must not be zero and
// the result must be the float nearest to the decimal, which is verified with
// FlFloatStringUtVerifyCorrectlyRounded. Otherwise the result must have the
// expected bits. Counts the decimal as verified, and as a failure when a
// check fails, and prints a diagnostic line for the first few failures.
// Returns the bits of the result.
static uint32_t FlFloatStringUtVerifyToFloatDecimalAndCount(int notation, int isNegative, size_t digitCount, _In_reads_(digitCount) const char* digits, int exponent, uint32_t expectedBits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	char text[FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE];
	size_t length = FlFloatStringUtWriteSignedDecimal(notation, isNegative, digitCount, digits, exponent, text);
	uint32_t bits = FL_FLOAT_STRING_UT_CONTRACT_FAILURE_BITS;
	int result = FL_FLOAT_STRING_UT_RESULT_DECIMAL_TEXT;
	if (length != 0)
	{
		bits = FlFloatStringUtToFloatBits(length, text);
		if (bits == FL_FLOAT_STRING_UT_CONTRACT_FAILURE_BITS)
		{
			result = FL_FLOAT_STRING_UT_RESULT_CONTRACT;
		}
		else if (expectedBits == FL_FLOAT_STRING_UT_NEAREST_FLOAT_BITS)
		{
			result = FlFloatStringUtVerifyCorrectlyRounded(isNegative, digitCount, digits, exponent, bits);
		}
		else
		{
			result = (bits == expectedBits) ? FL_FLOAT_STRING_UT_RESULT_OK : FL_FLOAT_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED;
		}
	}
	(*verifiedCount)++;
	if (result != FL_FLOAT_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
		{
			int printedLength = (int)((length < FL_FLOAT_STRING_UT_PRINTED_LENGTH) ? length : FL_FLOAT_STRING_UT_PRINTED_LENGTH);
			if (expectedBits == FL_FLOAT_STRING_UT_NEAREST_FLOAT_BITS)
			{
				printf("  decimal \"%.*s\" gave float bits 0x%08X and failed check %d\n", printedLength, text, (unsigned int)bits, result);
			}
			else
			{
				printf("  decimal \"%.*s\" gave float bits 0x%08X, expected 0x%08X, check %d\n", printedLength, text, (unsigned int)bits, (unsigned int)expectedBits, result);
			}
		}
		(*failureCount)++;
	}
	return bits;
}

// Verifies that every decimal of the table, written in every notation with
// both signs, gives its expected float. The expected bits of the table are
// themselves verified against the exact midpoints around them, and the
// samples whose expected bits are not those of the float nearest to the
// decimal are counted to *testDataFailureCount.
static void FlFloatStringUtVerifyToFloatDecimalSamples(size_t sampleCount, _In_reads_(sampleCount) const FlFloatStringUtToFloatDecimalSample* samples, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* testDataFailureCount)
{
	for (size_t i = 0; i < sampleCount; i++)
	{
		size_t digitCount = strlen(samples[i].digits);
		int testDataResult = FlFloatStringUtVerifyCorrectlyRounded(0, digitCount, samples[i].digits, samples[i].exponent, samples[i].expectedBits);
		if (testDataResult != FL_FLOAT_STRING_UT_RESULT_OK)
		{
			if (*testDataFailureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
			{
				printf("  the expected float bits 0x%08X of the digits %s with the exponent %d failed check %d\n", (unsigned int)samples[i].expectedBits, samples[i].digits, samples[i].exponent, testDataResult);
			}
			(*testDataFailureCount)++;
		}
		for (int notation = 0; notation < FL_FLOAT_STRING_UT_NOTATION_COUNT; notation++)
		{
			for (int isNegative = 0; isNegative <= 1; isNegative++)
			{
				uint32_t signBit = isNegative ? FL_FLOAT_STRING_UT_SIGN_BIT : 0;
				(void)FlFloatStringUtVerifyToFloatDecimalAndCount(notation, isNegative, digitCount, samples[i].digits, samples[i].exponent, samples[i].expectedBits | signBit, verifiedCount, failureCount);
			}
		}
	}
}

// Converts the decimal of the integer, which must not be greater than
// 2^FLT_MANT_DIG, written in the given notation, with FlStringToFloat and
// verifies that it gives the integer exactly.
static void FlFloatStringUtVerifyToFloatInteger(uint32_t integer, int notation, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	char digits[FL_FLOAT_STRING_UT_C_STANDARD_INTEGER_DIGITS_SIZE];
	int digitCount = snprintf(digits, sizeof(digits), "%lu", (unsigned long)integer);
	if (digitCount <= 0 || (size_t)digitCount >= sizeof(digits))
	{
		printf("  the integer %lu could not be printed\n", (unsigned long)integer);
		(*verifiedCount)++;
		(*failureCount)++;
		return;
	}
	// The integer has at most FLT_MANT_DIG bits, so the conversion to float is exact.
	(void)FlFloatStringUtVerifyToFloatDecimalAndCount(notation, 0, (size_t)digitCount, digits, digitCount - 1, FlFloatStringUtToBits((float)integer), verifiedCount, failureCount);
}

// Verifies that the decimal survives a conversion to float with
// FlStringToFloat and back. The decimal is written in the given notation and
// converted, and the exact decimal expansion of the float rounded to the
// number of digits of the decimal must be the decimal again. A decimal of
// fewer than FLT_DIG digits is also a decimal of FLT_DIG digits with zeros at
// its end, so the expansion rounded to every greater number of digits up to
// FLT_DIG must be the decimal too. The rounding back depends neither on
// FlFloatToString nor on strtof.
//
// A decimal outside the range of normalized floats is not verified. Whether
// it is in the range is decided exactly by comparing it with the exact
// expansions of FLT_MIN and FLT_MAX.
//
// Returns FL_FLOAT_STRING_UT_RESULT_OK, FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE
// or the result code of the first failed check.
static int FlFloatStringUtVerifyToFloatDecimalPreserved(_In_ const FlFloatStringUtDecimal* decimal, int notation, _In_ const FlFloatStringUtExactDecimal* minNormal, _In_ const FlFloatStringUtExactDecimal* maxFinite)
{
	size_t digitCount = (size_t)decimal->digitCount;
	if (FlFloatStringUtCompareDecimals(digitCount, decimal->digits, decimal->exponent, FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT, minNormal->digits, minNormal->exponent) < 0 ||
		FlFloatStringUtCompareDecimals(digitCount, decimal->digits, decimal->exponent, FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT, maxFinite->digits, maxFinite->exponent) > 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE;
	}
	char text[FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE];
	size_t length = FlFloatStringUtWriteSignedDecimal(notation, decimal->isNegative, digitCount, decimal->digits, decimal->exponent, text);
	if (length == 0)
	{
		return FL_FLOAT_STRING_UT_RESULT_DECIMAL_TEXT;
	}
	uint32_t bits = FlFloatStringUtToFloatBits(length, text);
	if (bits == FL_FLOAT_STRING_UT_CONTRACT_FAILURE_BITS)
	{
		return FL_FLOAT_STRING_UT_RESULT_CONTRACT;
	}
	if ((int)(bits >> FL_FLOAT_STRING_UT_SIGN_SHIFT) != decimal->isNegative)
	{
		return FL_FLOAT_STRING_UT_RESULT_SIGN;
	}
	uint32_t magnitudeBits = bits & ~FL_FLOAT_STRING_UT_SIGN_BIT;
	if (magnitudeBits == 0 || magnitudeBits >= FL_FLOAT_STRING_UT_INFINITY_BITS)
	{
		return FL_FLOAT_STRING_UT_RESULT_NOT_PRESERVED;
	}
	FlFloatStringUtExactDecimal exact;
	if (!FlFloatStringUtGetExactDecimal(bits, &exact))
	{
		return FL_FLOAT_STRING_UT_RESULT_EXPANSION;
	}
	int lastPrecision = (decimal->digitCount > FLT_DIG) ? decimal->digitCount : FLT_DIG;
	for (int precision = decimal->digitCount; precision <= lastPrecision; precision++)
	{
		FlFloatStringUtDecimal rounded;
		FlFloatStringUtRoundExactDecimal(&exact, precision, &rounded);
		if (rounded.digitCount != decimal->digitCount || !FlFloatStringUtDecimalEquals(&rounded, decimal->digits, decimal->exponent))
		{
			return FL_FLOAT_STRING_UT_RESULT_NOT_PRESERVED;
		}
	}
	return FL_FLOAT_STRING_UT_RESULT_OK;
}

// Verifies that the decimal survives a conversion to float with
// FlStringToFloat and back, counts the decimal as verified, or as skipped
// when it is outside the range of normalized floats, and prints a diagnostic
// line for the first few failures.
static void FlFloatStringUtVerifyToFloatPreservedAndCount(_In_ const FlFloatStringUtDecimal* decimal, int notation, _In_ const FlFloatStringUtExactDecimal* minNormal, _In_ const FlFloatStringUtExactDecimal* maxFinite, _Inout_ size_t* verifiedCount, _Inout_ size_t* skippedCount, _Inout_ size_t* failureCount)
{
	int result = FlFloatStringUtVerifyToFloatDecimalPreserved(decimal, notation, minNormal, maxFinite);
	if (result == FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE)
	{
		(*skippedCount)++;
		return;
	}
	(*verifiedCount)++;
	if (result != FL_FLOAT_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_FLOAT_STRING_UT_MAX_REPORTED_FAILURES)
		{
			char text[FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE];
			(void)FlFloatStringUtWriteSignedDecimal(notation, decimal->isNegative, (size_t)decimal->digitCount, decimal->digits, decimal->exponent, text);
			printf("  decimal %s failed check %d\n", text, result);
		}
		(*failureCount)++;
	}
}

// Verifies the round trip of the finite float with the given bits through
// decimals converted with FlStringToFloat. The exact decimal expansion of the
// float rounded half to even to roundTripDigitCount significant digits, and
// to DECIMAL_DIG digits, keeping the zeros at the end, must give back the
// float. These are the decimals of these numbers of digits that are nearest
// to the float. The expansion rounded to one digit less than
// roundTripDigitCount must give the float nearest to it, and
// *lostWithOneDigitLessCount is incremented when that is not the float it was
// rounded from. The digits of a zero are zeros. The decimals are written in
// the notations from the given one on.
static void FlFloatStringUtVerifyToFloatRoundTripDigits(uint32_t bits, int roundTripDigitCount, int notation, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* lostWithOneDigitLessCount)
{
	int isNegative = (int)(bits >> FL_FLOAT_STRING_UT_SIGN_SHIFT);
	int isZero = (bits & ~FL_FLOAT_STRING_UT_SIGN_BIT) == 0;
	FlFloatStringUtExactDecimal exact;
	memset(&exact, 0, sizeof(exact));
	memset(exact.digits, '0', sizeof(exact.digits));
	if (!isZero && !FlFloatStringUtGetExactDecimal(bits, &exact))
	{
		printf("  the exact expansion of float bits 0x%08X could not be printed\n", (unsigned int)bits);
		(*verifiedCount)++;
		(*failureCount)++;
		return;
	}
	char digits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT];
	int exponent;
	FlFloatStringUtRoundExactDigits(&exact, roundTripDigitCount, digits, &exponent);
	(void)FlFloatStringUtVerifyToFloatDecimalAndCount(notation, isNegative, (size_t)roundTripDigitCount, digits, exponent, bits, verifiedCount, failureCount);
	FlFloatStringUtRoundExactDigits(&exact, DECIMAL_DIG, digits, &exponent);
	(void)FlFloatStringUtVerifyToFloatDecimalAndCount((notation + 1) % FL_FLOAT_STRING_UT_NOTATION_COUNT, isNegative, (size_t)DECIMAL_DIG, digits, exponent, bits, verifiedCount, failureCount);
	int lessDigitCount = roundTripDigitCount - 1;
	FlFloatStringUtRoundExactDigits(&exact, lessDigitCount, digits, &exponent);
	uint32_t lessBits = FlFloatStringUtVerifyToFloatDecimalAndCount((notation + 2) % FL_FLOAT_STRING_UT_NOTATION_COUNT, isNegative, (size_t)lessDigitCount, digits, exponent,
		isZero ? bits : FL_FLOAT_STRING_UT_NEAREST_FLOAT_BITS, verifiedCount, failureCount);
	if (lessBits != bits)
	{
		(*lostWithOneDigitLessCount)++;
	}
}

// Verifies the rounding of the decimals next to the midpoint between the
// float with the given bits, which must be finite and not negative, and the
// next float above it, with the given sign. For every number of digits n
// from one to FL_FLOAT_STRING_UT_C_STANDARD_EXTRA_DIGIT_COUNT more than
// DECIMAL_DIG, the midpoint is cut to n digits, with zeros appended when it
// has fewer, and the decimal one unit greater in the last of the n digits is
// formed. These are the two decimals of n digits nearest to the midpoint on
// either side, or the midpoint itself and the decimal above it. The midpoint
// must give the float with the even significand. From
// FL_FLOAT_STRING_UT_C_STANDARD_NEAR_MIDPOINT_DIGIT_COUNT digits on, a
// decimal below the midpoint must give the lower float and one above it the
// upper float. The results for fewer digits are verified against the exact
// midpoints around them. The decimals are written in the notations from the
// given one on. *tieCount is incremented for every conversion of a midpoint
// of at most DECIMAL_DIG digits.
static void FlFloatStringUtVerifyToFloatMidpointDigits(uint32_t lowerBits, int isNegative, int notation, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* tieCount)
{
	char midpointDigits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT];
	int midpointExponent;
	size_t midpointDigitCount = FlFloatStringUtGetMidpointDigits(lowerBits, midpointDigits, &midpointExponent);
	if (midpointDigitCount == 0)
	{
		printf("  the midpoint above float bits 0x%08X could not be printed\n", (unsigned int)lowerBits);
		(*verifiedCount)++;
		(*failureCount)++;
		return;
	}
	uint32_t signBit = isNegative ? FL_FLOAT_STRING_UT_SIGN_BIT : 0;
	uint32_t upperBits = lowerBits + 1;
	uint32_t evenBits = (lowerBits & 1) ? upperBits : lowerBits;
	size_t lastDigitCount = (size_t)DECIMAL_DIG + FL_FLOAT_STRING_UT_C_STANDARD_EXTRA_DIGIT_COUNT;
	for (size_t digitCount = 1; digitCount <= lastDigitCount; digitCount++)
	{
		char cutDigits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT];
		size_t copiedDigitCount = (digitCount < midpointDigitCount) ? digitCount : midpointDigitCount;
		memcpy(cutDigits, midpointDigits, copiedDigitCount);
		memset(cutDigits + copiedDigitCount, '0', digitCount - copiedDigitCount);
		char aboveDigits[FL_FLOAT_STRING_UT_EXACT_DIGIT_COUNT];
		memcpy(aboveDigits, cutDigits, digitCount);
		int aboveExponent = midpointExponent;
		FlFloatStringUtIncrement((int)digitCount, aboveDigits, &aboveExponent);

		int isMidpoint = digitCount >= midpointDigitCount;
		int isNearMidpoint = digitCount >= FL_FLOAT_STRING_UT_C_STANDARD_NEAR_MIDPOINT_DIGIT_COUNT;
		uint32_t cutExpectedBits = FL_FLOAT_STRING_UT_NEAREST_FLOAT_BITS;
		if (isMidpoint)
		{
			cutExpectedBits = evenBits | signBit;
		}
		else if (isNearMidpoint)
		{
			cutExpectedBits = lowerBits | signBit;
		}
		uint32_t aboveExpectedBits = isNearMidpoint ? (upperBits | signBit) : FL_FLOAT_STRING_UT_NEAREST_FLOAT_BITS;
		int cutNotation = (int)(((size_t)notation + digitCount) % FL_FLOAT_STRING_UT_NOTATION_COUNT);
		int aboveNotation = (cutNotation + 1) % FL_FLOAT_STRING_UT_NOTATION_COUNT;
		(void)FlFloatStringUtVerifyToFloatDecimalAndCount(cutNotation, isNegative, digitCount, cutDigits, midpointExponent, cutExpectedBits, verifiedCount, failureCount);
		(void)FlFloatStringUtVerifyToFloatDecimalAndCount(aboveNotation, isNegative, digitCount, aboveDigits, aboveExponent, aboveExpectedBits, verifiedCount, failureCount);
		if (isMidpoint && digitCount <= (size_t)DECIMAL_DIG)
		{
			(*tieCount)++;
		}
	}
}

// The characteristics of float in <float.h> (5.2.4.2.2) given as decimals.
// The decimal values that the C standard lists for FLT_MAX, FLT_MIN and
// FLT_EPSILON of the IEC 60559 single format, and for FLT_TRUE_MIN, which the
// C11 standard added, give the floats of the macros, and so do the longer
// values that Visual Studio and GCC define them with. 1 + FLT_EPSILON is the
// least float greater than 1, and the decimals halfway between the floats
// next to 1 and right next to these ties are rounded correctly, also when
// they differ from a tie by far less than the precision of double, which a
// conversion through double can not do. 10^FLT_MIN_10_EXP is a normalized
// float and 10^FLT_MAX_10_EXP a finite float, and the powers of ten just
// outside these limits are not.
static void FlFloatStringUtToFloatCStandardLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The decimals of the macros as the C standard lists them for the IEC
	// 60559 single format, with ten digits as Visual Studio defines them and
	// with 36 digits as GCC defines them.
	static const FlFloatStringUtKnownValue macroSamples[] = {
		{ FLT_MAX, "3.40282347E+38" },
		{ FLT_MIN, "1.17549435E-38" },
		{ FLT_EPSILON, "1.19209290E-07" },
		{ FLT_MAX, "3.402823466e+38" },
		{ FLT_MIN, "1.175494351e-38" },
		{ FLT_EPSILON, "1.192092896e-07" },
		{ FLT_MAX, "3.40282346638528859811704183484516925e+38" },
		{ FLT_MIN, "1.17549435082228750796873653722224568e-38" },
		{ FLT_EPSILON, "1.19209289550781250000000000000000000e-7" },
#ifdef FLT_TRUE_MIN
		{ FLT_TRUE_MIN, "1.40129846E-45" },
		{ FLT_TRUE_MIN, "1.401298464e-45" },
		{ FLT_TRUE_MIN, "1.40129846432481707092372958328991613e-45" },
#endif // FLT_TRUE_MIN
		// 1 + FLT_EPSILON, the least float greater than 1.
		{ 1.0f + FLT_EPSILON, "1.00000012" }
	};
	// Decimals around 1, where the floats are FLT_EPSILON apart above 1 and
	// FLT_EPSILON / 2 apart below it: 1 + FLT_EPSILON / 2, halfway between 1
	// and 1 + FLT_EPSILON, 1 + 3 * FLT_EPSILON / 2, halfway between
	// 1 + FLT_EPSILON and 1 + 2 * FLT_EPSILON, and 1 - FLT_EPSILON / 4, halfway
	// between 1 - FLT_EPSILON / 2 and 1, each followed by the decimals 10^-25
	// or 10^-26 above and below it, which a conversion through double would
	// round to the tie itself.
	static const FlFloatStringUtToFloatDecimalSample decimalSamples[] = {
		{ "1000000059604644775390625", 0, 0x3F800000u },
		{ "10000000596046447753906251", 0, 0x3F800001u },
		{ "10000000596046447753906249", 0, 0x3F800000u },
		{ "1000000178813934326171875", 0, 0x3F800002u },
		{ "10000001788139343261718751", 0, 0x3F800002u },
		{ "10000001788139343261718749", 0, 0x3F800001u },
		{ "9999999701976776123046875", -1, 0x3F800000u },
		{ "99999997019767761230468751", -1, 0x3F800000u },
		{ "99999997019767761230468749", -1, 0x3F7FFFFFu }
	};
	static const FlFloatStringUtPowerOfTenRangeSample powerSamples[] = {
		// 10^(FLT_MIN_10_EXP - 1) is less than FLT_MIN and greater than zero.
		{ FLT_MIN_10_EXP - 1, 0x00000001u, FL_FLOAT_STRING_UT_MIN_NORMAL_BITS - 1 },
		// 10^FLT_MIN_10_EXP is a normalized float.
		{ FLT_MIN_10_EXP, FL_FLOAT_STRING_UT_MIN_NORMAL_BITS, FL_FLOAT_STRING_UT_MAX_FINITE_BITS },
		// 10^FLT_MAX_10_EXP is a finite float.
		{ FLT_MAX_10_EXP, FL_FLOAT_STRING_UT_MIN_NORMAL_BITS, FL_FLOAT_STRING_UT_MAX_FINITE_BITS },
		// 10^(FLT_MAX_10_EXP + 1) is greater than FLT_MAX and gives infinity.
		{ FLT_MAX_10_EXP + 1, FL_FLOAT_STRING_UT_INFINITY_BITS, FL_FLOAT_STRING_UT_INFINITY_BITS }
	};
	// The significant digits of a power of ten.
	static const char powerOfTenDigits[] = "1";

	size_t macroFailureCount = 0;
	for (size_t n = sizeof(macroSamples) / sizeof(macroSamples[0]), i = 0; i < n; i++)
	{
		size_t length = strlen(macroSamples[i].expected);
		uint32_t bits = FlFloatStringUtToFloatBits(length, macroSamples[i].expected);
		uint32_t expectedBits = FlFloatStringUtToBits(macroSamples[i].value);
		if (bits != expectedBits)
		{
			FlFloatStringUtPrintToFloatFailure("FlStringToFloat", length, macroSamples[i].expected, bits, expectedBits);
			macroFailureCount++;
		}
	}
	FL_UT_CHECK(macroFailureCount == 0, "FlFloatStringUtToFloatCStandardLimits_Macros");

	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlFloatStringUtVerifyToFloatDecimalSamples(sizeof(decimalSamples) / sizeof(decimalSamples[0]), decimalSamples, &verifiedCount, &failureCount, &testDataFailureCount);
	size_t rangeFailureCount = 0;
	for (size_t n = sizeof(powerSamples) / sizeof(powerSamples[0]), i = 0; i < n; i++)
	{
		for (int notation = 0; notation < FL_FLOAT_STRING_UT_NOTATION_COUNT; notation++)
		{
			uint32_t bits = FlFloatStringUtVerifyToFloatDecimalAndCount(notation, 0, sizeof(powerOfTenDigits) - 1, powerOfTenDigits, powerSamples[i].exponent, FL_FLOAT_STRING_UT_NEAREST_FLOAT_BITS, &verifiedCount, &failureCount);
			if (bits < powerSamples[i].minBits || bits > powerSamples[i].maxBits)
			{
				printf("  1e%d gave float bits 0x%08X, expected 0x%08X to 0x%08X\n", powerSamples[i].exponent, (unsigned int)bits, (unsigned int)powerSamples[i].minBits, (unsigned int)powerSamples[i].maxBits);
				rangeFailureCount++;
			}
		}
	}
	FL_UT_CHECK(testDataFailureCount == 0, "FlFloatStringUtToFloatCStandardLimits_TestData");
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtToFloatCStandardLimits_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatCStandardLimits");
	FL_UT_CHECK(rangeFailureCount == 0, "FlFloatStringUtToFloatCStandardLimits_Range");
}

// FLT_MANT_DIG: the significand of a float has FLT_MANT_DIG binary digits, so
// every integer of at most FLT_MANT_DIG bits is a float and its decimal must
// give it exactly. Verified for integers spread evenly from zero to
// 2^FLT_MANT_DIG and for the integers next to every power of two up to it,
// in all notations. Of the integers after 2^FLT_MANT_DIG only the even ones
// are floats, and the odd ones, which are halfway between two floats, must
// give the one with the even significand.
static void FlFloatStringUtToFloatCStandardSignificandDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// 2^FLT_MANT_DIG - 1, 2^FLT_MANT_DIG and the integers after it.
	static const FlFloatStringUtToFloatDecimalSample samples[] = {
		{ "16777215", 7, 0x4B7FFFFFu },
		{ "16777216", 7, 0x4B800000u },
		{ "16777217", 7, 0x4B800000u },
		{ "16777218", 7, 0x4B800001u },
		{ "16777219", 7, 0x4B800002u },
		{ "16777220", 7, 0x4B800002u },
		{ "16777221", 7, 0x4B800002u },
		{ "16777222", 7, 0x4B800003u },
		{ "16777223", 7, 0x4B800004u }
	};
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlFloatStringUtVerifyToFloatDecimalSamples(sizeof(samples) / sizeof(samples[0]), samples, &verifiedCount, &failureCount, &testDataFailureCount);
	uint32_t integerLimit = (uint32_t)1 << FLT_MANT_DIG;
	uint32_t integerIndex = 0;
	for (uint32_t integer = 0; integer <= integerLimit; integer += FL_FLOAT_STRING_UT_C_STANDARD_INTEGER_STRIDE)
	{
		FlFloatStringUtVerifyToFloatInteger(integer, (int)(integerIndex % FL_FLOAT_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount);
		integerIndex++;
	}
	for (int power = 0; power <= FLT_MANT_DIG; power++)
	{
		uint32_t powerOfTwo = (uint32_t)1 << power;
		for (uint32_t offset = 0; offset <= 2 * FL_FLOAT_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT; offset++)
		{
			// The integers from FL_FLOAT_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT
			// below the power of two to as many above it that are not negative
			// and not greater than 2^FLT_MANT_DIG.
			if (powerOfTwo + offset >= FL_FLOAT_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT)
			{
				uint32_t integer = powerOfTwo + offset - FL_FLOAT_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT;
				if (integer <= integerLimit)
				{
					FlFloatStringUtVerifyToFloatInteger(integer, (int)(integerIndex % FL_FLOAT_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount);
					integerIndex++;
				}
			}
		}
	}
	FL_UT_CHECK(testDataFailureCount == 0, "FlFloatStringUtToFloatCStandardSignificandDigits_TestData");
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtToFloatCStandardSignificandDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatCStandardSignificandDigits");
}

// FLT_DIG: a decimal of at most FLT_DIG significant digits in the range of
// normalized floats survives a conversion to float with FlStringToFloat and
// back. The decimals are those of FlFloatStringUtCStandardDecimalDigits,
// written in all notations: for every decimal exponent from
// FLT_MIN_10_EXP - 1, whose decade contains FLT_MIN, to FLT_MAX_10_EXP,
// whose decade contains FLT_MAX, every decimal of up to
// FL_FLOAT_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT significant digits,
// the smallest and the largest significands of FLT_DIG digits and
// pseudo-random significands of FLT_DIG digits, in alternating signs. The
// decimals of the decades at the two ends that are outside the range are
// skipped. Decimals of FLT_DIG digits next to FLT_MIN and FLT_MAX verify
// where the range ends. Finally the check is shown to be able to fail: of
// decimals of one digit more than FLT_DIG, some do not survive.
static void FlFloatStringUtToFloatCStandardDecimalDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Decimals of FLT_DIG digits next to FLT_MIN, 1.17549435e-38, and next to
	// FLT_MAX, 3.40282347e+38, and whether they are in the range.
	static const FlFloatStringUtCStandardDecimalSample limitSamples[] = {
		{ 117549u, FLT_MIN_10_EXP - 1, FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE },
		{ 117550u, FLT_MIN_10_EXP - 1, FL_FLOAT_STRING_UT_RESULT_OK },
		{ 117551u, FLT_MIN_10_EXP - 1, FL_FLOAT_STRING_UT_RESULT_OK },
		{ 340281u, FLT_MAX_10_EXP, FL_FLOAT_STRING_UT_RESULT_OK },
		{ 340282u, FLT_MAX_10_EXP, FL_FLOAT_STRING_UT_RESULT_OK },
		{ 340283u, FLT_MAX_10_EXP, FL_FLOAT_STRING_UT_RESULT_OUT_OF_RANGE }
	};
	FlFloatStringUtExactDecimal minNormal;
	FlFloatStringUtExactDecimal maxFinite;
	memset(&minNormal, 0, sizeof(minNormal));
	memset(&maxFinite, 0, sizeof(maxFinite));
	int hasRange = FlFloatStringUtGetExactDecimal(FL_FLOAT_STRING_UT_MIN_NORMAL_BITS, &minNormal) && FlFloatStringUtGetExactDecimal(FL_FLOAT_STRING_UT_MAX_FINITE_BITS, &maxFinite);
	FL_UT_CHECK(hasRange, "FlFloatStringUtToFloatCStandardDecimalDigits_Range");
	if (!hasRange)
	{
		return;
	}
	uint32_t smallestShortSignificand = FlFloatStringUtGetPowerOfTen(FL_FLOAT_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT - 1);
	uint32_t largestShortSignificand = FlFloatStringUtGetPowerOfTen(FL_FLOAT_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT) - 1;
	uint32_t smallestSignificand = FlFloatStringUtGetPowerOfTen(FLT_DIG - 1);
	uint32_t largestSignificand = FlFloatStringUtGetPowerOfTen(FLT_DIG) - 1;
	size_t verifiedCount = 0;
	size_t skippedCount = 0;
	size_t failureCount = 0;
	// The sign alternates with every decimal and the notation changes every two decimals.
	uint32_t sampleIndex = 0;
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (int exponent = FLT_MIN_10_EXP - 1; exponent <= FLT_MAX_10_EXP; exponent++)
	{
		FlFloatStringUtDecimal decimal;
		for (uint32_t significand = smallestShortSignificand; significand <= largestShortSignificand; significand++)
		{
			FlFloatStringUtMakeDecimal((int)(sampleIndex & 1), significand, exponent, &decimal);
			FlFloatStringUtVerifyToFloatPreservedAndCount(&decimal, (int)((sampleIndex >> 1) % FL_FLOAT_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
		for (uint32_t offset = 0; offset < FL_FLOAT_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT; offset++)
		{
			FlFloatStringUtMakeDecimal((int)(sampleIndex & 1), smallestSignificand + offset, exponent, &decimal);
			FlFloatStringUtVerifyToFloatPreservedAndCount(&decimal, (int)((sampleIndex >> 1) % FL_FLOAT_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
			FlFloatStringUtMakeDecimal((int)(sampleIndex & 1), largestSignificand - offset, exponent, &decimal);
			FlFloatStringUtVerifyToFloatPreservedAndCount(&decimal, (int)((sampleIndex >> 1) % FL_FLOAT_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
		for (uint32_t i = 0; i < FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_SIGNIFICAND_COUNT; i++)
		{
			uint32_t significand = smallestSignificand + FlFloatStringUtNextRandom(&randomState) % (largestSignificand - smallestSignificand + 1);
			FlFloatStringUtMakeDecimal((int)(sampleIndex & 1), significand, exponent, &decimal);
			FlFloatStringUtVerifyToFloatPreservedAndCount(&decimal, (int)((sampleIndex >> 1) % FL_FLOAT_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
	}
	// Only decimals of the decades at the two ends of the range can be outside it.
	size_t decimalsPerExponent = (size_t)(largestShortSignificand - smallestShortSignificand + 1) +
		2 * (size_t)FL_FLOAT_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT + FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_SIGNIFICAND_COUNT;
	FL_UT_CHECK(verifiedCount != 0 && skippedCount < 2 * decimalsPerExponent, "FlFloatStringUtToFloatCStandardDecimalDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatCStandardDecimalDigits");

	for (size_t n = sizeof(limitSamples) / sizeof(limitSamples[0]), i = 0; i < n; i++)
	{
		for (int isNegative = 0; isNegative <= 1; isNegative++)
		{
			for (int notation = 0; notation < FL_FLOAT_STRING_UT_NOTATION_COUNT; notation++)
			{
				FlFloatStringUtDecimal decimal;
				FlFloatStringUtMakeDecimal(isNegative, limitSamples[i].significand, limitSamples[i].exponent, &decimal);
				int result = FlFloatStringUtVerifyToFloatDecimalPreserved(&decimal, notation, &minNormal, &maxFinite);
				if (result != limitSamples[i].expectedResult)
				{
					char text[FL_FLOAT_STRING_UT_C_STANDARD_TEXT_SIZE];
					(void)FlFloatStringUtWriteSignedDecimal(notation, isNegative, (size_t)decimal.digitCount, decimal.digits, decimal.exponent, text);
					printf("  decimal %s gave result %d, expected %d\n", text, result, limitSamples[i].expectedResult);
				}
				FL_UT_CHECK(result == limitSamples[i].expectedResult, "FlFloatStringUtToFloatCStandardDecimalDigits_RangeLimits");
			}
		}
	}

	// The decimals of up to FLT_DIG digits among the collision decimals must
	// survive and some of the ones with more digits must not.
	size_t notPreservedCount = 0;
	size_t collisionFailureCount = 0;
	for (uint32_t offset = 0; offset < FL_FLOAT_STRING_UT_C_STANDARD_COLLISION_COUNT; offset++)
	{
		FlFloatStringUtDecimal decimal;
		FlFloatStringUtMakeDecimal(0, FL_FLOAT_STRING_UT_C_STANDARD_COLLISION_SIGNIFICAND + offset, FL_FLOAT_STRING_UT_C_STANDARD_COLLISION_EXPONENT, &decimal);
		int result = FlFloatStringUtVerifyToFloatDecimalPreserved(&decimal, (int)(offset % FL_FLOAT_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite);
		if (result == FL_FLOAT_STRING_UT_RESULT_NOT_PRESERVED && decimal.digitCount > FLT_DIG)
		{
			notPreservedCount++;
		}
		else if (result != FL_FLOAT_STRING_UT_RESULT_OK)
		{
			collisionFailureCount++;
		}
	}
	FL_UT_CHECK(collisionFailureCount == 0, "FlFloatStringUtToFloatCStandardDecimalDigits_Collisions");
	FL_UT_CHECK(notPreservedCount != 0, "FlFloatStringUtToFloatCStandardDecimalDigits_Sensitivity");
}

// FLT_DECIMAL_DIG: every float survives a conversion to a decimal of
// FLT_DECIMAL_DIG significant digits and back with FlStringToFloat, and so
// it does with DECIMAL_DIG digits of C99. The decimal is the one of that many
// digits that is nearest to the exact value of the float, with a tie rounded
// to the even last digit. The test rounds it from the exact expansion of the
// float, so it does not depend on FlFloatToString. The decimals of one digit
// less must give the floats nearest to them, and some of them do not give
// back the float they were rounded from, which shows that FLT_DECIMAL_DIG
// digits are needed and that the check can fail. Verified for zeros, the
// limits of the range, bit patterns spread evenly over all floats and
// boundary and pseudo-random significands of every exponent, in all
// notations.
static void FlFloatStringUtToFloatCStandardRoundTripDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint32_t specialBits[] = {
		// Zeros.
		0x00000000u, 0x80000000u,
		// The smallest and the largest subnormal floats, FLT_MIN and FLT_MAX.
		0x00000001u, 0x807FFFFFu, 0x00800000u, 0xFF7FFFFFu,
		// Floats whose shortest strings have nine digits: 1000.00006 and -1.00000005e+15.
		0x447A0001u, 0xD8635FAAu };
	int roundTripDigitCount = FlFloatStringUtGetRoundTripDigitCount();
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t lostWithOneDigitLessCount = 0;
	uint32_t floatIndex = 0;
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		FlFloatStringUtVerifyToFloatRoundTripDigits(specialBits[i], roundTripDigitCount, (int)(floatIndex % FL_FLOAT_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
		floatIndex++;
	}
	for (uint64_t bitPattern = 0; bitPattern < FL_FLOAT_STRING_UT_BIT_PATTERN_COUNT; bitPattern += FL_FLOAT_STRING_UT_C_STANDARD_ROUND_TRIP_SWEEP_STRIDE)
	{
		// Infinities and NaNs have no decimal digits.
		uint32_t bits = (uint32_t)bitPattern;
		if ((bits & FL_FLOAT_STRING_UT_EXPONENT_MASK) != FL_FLOAT_STRING_UT_EXPONENT_MASK)
		{
			FlFloatStringUtVerifyToFloatRoundTripDigits(bits, roundTripDigitCount, (int)(floatIndex % FL_FLOAT_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
			floatIndex++;
		}
	}
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (uint32_t rawExponent = 0; rawExponent <= FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint32_t exponentBits = rawExponent << FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT;
		uint32_t signBit = (rawExponent & 1) ? FL_FLOAT_STRING_UT_SIGN_BIT : 0;
		for (size_t n = sizeof(FlFloatStringUtCStandardBoundarySignificands) / sizeof(FlFloatStringUtCStandardBoundarySignificands[0]), i = 0; i < n; i++)
		{
			FlFloatStringUtVerifyToFloatRoundTripDigits(exponentBits | FlFloatStringUtCStandardBoundarySignificands[i] | signBit, roundTripDigitCount, (int)(floatIndex % FL_FLOAT_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
			floatIndex++;
		}
		for (uint32_t i = 0; i < FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_FLOAT_COUNT; i++)
		{
			uint32_t randomValue = FlFloatStringUtNextRandom(&randomState);
			uint32_t bits = exponentBits | (randomValue & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_FLOAT_STRING_UT_SIGN_BIT);
			FlFloatStringUtVerifyToFloatRoundTripDigits(bits, roundTripDigitCount, (int)(floatIndex % FL_FLOAT_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
			floatIndex++;
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtToFloatCStandardRoundTripDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatCStandardRoundTripDigits");
	FL_UT_CHECK(lostWithOneDigitLessCount != 0, "FlFloatStringUtToFloatCStandardRoundTripDigits_OneDigitLess");
}

// DECIMAL_DIG: a decimal of at most DECIMAL_DIG significant digits converts
// to the float nearest to it, and a decimal halfway between two adjacent
// floats to the one with the even significand. The hardest decimals to round
// are the ones nearest to the midpoints between floats, so for every number
// of digits up to DECIMAL_DIG the decimals next to the midpoints are
// verified with FlFloatStringUtVerifyToFloatMidpointDigits, including the
// midpoints themselves when they have at most that many digits. A decimal of
// more than DECIMAL_DIG digits is only required to give one of the floats
// that the two decimals of DECIMAL_DIG digits around it give. Rounding it
// correctly gives one of them, and FlStringToFloat is documented to round
// every decimal correctly, so the decimals of a few more digits than
// DECIMAL_DIG are verified for correct rounding too. Verified for the
// midpoints above boundary and pseudo-random significands of every exponent,
// which include the midpoint between zero and the smallest positive float
// and the one between FLT_MAX and 2^128, in alternating signs.
static void FlFloatStringUtToFloatCStandardCorrectRounding(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t tieCount = 0;
	// The sign alternates with every midpoint and the first notation changes every two midpoints.
	uint32_t midpointIndex = 0;
	uint32_t randomState = FL_FLOAT_STRING_UT_RANDOM_SEED;
	for (uint32_t rawExponent = 0; rawExponent <= FL_FLOAT_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint32_t exponentBits = rawExponent << FL_FLOAT_STRING_UT_SIGNIFICAND_BIT_COUNT;
		for (size_t n = sizeof(FlFloatStringUtCStandardBoundarySignificands) / sizeof(FlFloatStringUtCStandardBoundarySignificands[0]), i = 0; i < n; i++)
		{
			FlFloatStringUtVerifyToFloatMidpointDigits(exponentBits | FlFloatStringUtCStandardBoundarySignificands[i], (int)(midpointIndex & 1), (int)((midpointIndex >> 1) % FL_FLOAT_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &tieCount);
			midpointIndex++;
		}
		for (uint32_t i = 0; i < FL_FLOAT_STRING_UT_C_STANDARD_RANDOM_MIDPOINT_COUNT; i++)
		{
			uint32_t randomValue = FlFloatStringUtNextRandom(&randomState);
			FlFloatStringUtVerifyToFloatMidpointDigits(exponentBits | (randomValue & FL_FLOAT_STRING_UT_SIGNIFICAND_MASK), (int)(midpointIndex & 1), (int)((midpointIndex >> 1) % FL_FLOAT_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &tieCount);
			midpointIndex++;
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlFloatStringUtToFloatCStandardCorrectRounding_Count");
	FL_UT_CHECK(tieCount != 0, "FlFloatStringUtToFloatCStandardCorrectRounding_Ties");
	FL_UT_CHECK(failureCount == 0, "FlFloatStringUtToFloatCStandardCorrectRounding");
}

void FlFloatStringUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlFloatStringUtGrammarParser);
	FL_UT_RUN_CASE(FlFloatStringUtKnownBitPatterns);
	FL_UT_RUN_CASE(FlFloatStringUtKnownValues);
	FL_UT_RUN_CASE(FlFloatStringUtNineDigitStrings);
	FL_UT_RUN_CASE(FlFloatStringUtEightDigitStrings);
	FL_UT_RUN_CASE(FlFloatStringUtNineDigitRanges);
	FL_UT_RUN_CASE(FlFloatStringUtSpecialValues);
	FL_UT_RUN_CASE(FlFloatStringUtNotationBoundaries);
	FL_UT_RUN_CASE(FlFloatStringUtMaximumLength);
	FL_UT_RUN_CASE(FlFloatStringUtPowersOfTwo);
	FL_UT_RUN_CASE(FlFloatStringUtSubnormalNumbers);
	FL_UT_RUN_CASE(FlFloatStringUtRandomProperties);
	FL_UT_RUN_CASE(FlFloatStringUtRoundTripSweep);
	FL_UT_RUN_CASE(FlFloatStringUtPrecisionKnownValues);
	FL_UT_RUN_CASE(FlFloatStringUtPrecisionTies);
	FL_UT_RUN_CASE(FlFloatStringUtPrecisionHalfwayShortest);
	FL_UT_RUN_CASE(FlFloatStringUtPrecisionCarry);
	FL_UT_RUN_CASE(FlFloatStringUtPrecisionUnlimited);
	FL_UT_RUN_CASE(FlFloatStringUtPrecisionSpecialValues);
	FL_UT_RUN_CASE(FlFloatStringUtPrecisionProperties);
	FL_UT_RUN_CASE(FlFloatStringUtPrecisionNineDigitRanges);
	FL_UT_RUN_CASE(FlFloatStringUtPrecisionSweep);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatKnownValues);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatSyntaxForms);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatInvalidInputs);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatInfinityAndNan);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatLengthContract);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatTies);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatMidpoints);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatRangeLimits);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatLongInputs);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatRoundTrip);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatPrintfRoundTrip);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatRandomDecimals);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatRoundingModes);
	FL_UT_RUN_CASE(FlFloatStringUtCStandardDigitCounts);
	FL_UT_RUN_CASE(FlFloatStringUtCStandardDecimalDigits);
	FL_UT_RUN_CASE(FlFloatStringUtCStandardLimitedPrecision);
	FL_UT_RUN_CASE(FlFloatStringUtCStandardRoundTripDigits);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatCStandardLimits);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatCStandardSignificandDigits);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatCStandardDecimalDigits);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatCStandardRoundTripDigits);
	FL_UT_RUN_CASE(FlFloatStringUtToFloatCStandardCorrectRounding);
}

#ifdef FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT

/*
	Foundation Library FlFloatString unit tests of the double precision
	functions.

	This part of the file is compiled only when
	FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT is defined. Its test cases are run by
	FlDoubleStringUtRun as a category of their own, separately from the test
	cases of the float functions.

	Description:

		Unit tests for FlDoubleToString.

		The tests consist of known values with their expected strings and of
		property checks that do not depend on a second implementation of the
		conversion algorithm. The expected strings of the known values were
		computed outside of this library with std::to_chars of the C++
		standard library, and every one of them is also verified with the
		property checks.

		The property checks are built on exact arithmetic of the test itself.
		There is no floating type wider than double to hold the exact value of
		a double, so a small big integer computes exact decimal expansions and
		compares decimal numbers with binary values. A decimal converts back to
		a double exactly when it is in the rounding interval of the double,
		which is bounded by the midpoints between the double and its
		neighbours and includes them only when the significand is even. This
		is what a correctly rounding conversion from decimal to double does,
		and it is decided without the C library. The big integer itself is
		verified against known exact expansions.

		For a finite nonzero double the property checks verify the following
		from the string alone.

			Contract: the returned length is from 1 to FL_DOUBLE_STRING_MAX_LENGTH,
			nothing is written beyond FL_DOUBLE_STRING_MAX_LENGTH characters and
			the string does not depend on the previous contents of the buffer.

			Grammar: the string is one of the three documented notations, has no
			redundant characters and uses the notation that the decimal exponent
			requires. The exponent of scientific notation has two digits, or
			three when its magnitude is at least 100.

			Round trip: the string is in the rounding interval of the double,
			and strtod of the string gives back the same bits.

			Shortest: neither of the two decimals with one digit less that
			surround the string is in the rounding interval.

			Closest: the digits are the exact decimal expansion of the double
			rounded half to even to the same number of digits. When that
			rounded decimal is not in the rounding interval, the string must be
			the decimal on the other side of the exact value.

		The tests above convert without a limit on the number of digits. The
		tests of the precision parameter consist of known values and of the
		following property checks.

			Unlimited: a double whose shortest string has at most precision
			significant digits is written as that string, and so is every
			zero, infinity and NaN.

			Rounded: any other double is written as a string that follows the
			grammar, has at most precision significant digits and is the
			exact decimal expansion of the double rounded half to even to
			precision digits with the zeros at its end removed.

		The tests of the decimal precision that the C standard requires of
		double verify the two guarantees that <float.h> describes. The
		conversion from decimal to double is done with strtod, and each of its
		results is verified with the exact arithmetic to be the double nearest
		to the decimal, so the tests do not depend on how well strtod rounds.

			DBL_DIG: a decimal of at most DBL_DIG significant digits in the
			range of normalized doubles converts to a double that is written as
			the same decimal with every precision that is not less than the
			number of digits of the decimal. This is verified for decimals of
			every decimal exponent of the range and for the strings written
			with a precision of at most DBL_DIG.

			DBL_DECIMAL_DIG: the string written with DBL_DECIMAL_DIG digits,
			or with DECIMAL_DIG of C99, converts back to the same double. With
			a precision p the string converts back to the double exactly when p
			is not less than the number of digits of the shortest string, so
			one digit less than DBL_DECIMAL_DIG is not enough for every double.

			<float.h>: DBL_MAX, DBL_MIN, DBL_EPSILON and DBL_TRUE_MIN are
			written as their shortest strings, and every integer of at most
			DBL_MANT_DIG bits is written exactly as its decimal digits.

		Unit tests for FlStringToDouble.

		The results are compared as bit patterns, so the sign of zero and the
		exact NaN returned are verified too. The tests do not depend on strtod
		or on any other conversion from decimal to double of the C library,
		because the C library of Visual Studio 2019 does not round every
		decimal correctly: it rounds some decimals that are exactly halfway
		between two doubles, such as 21778663782757.533203125, to the double
		with the odd significand. Instead the exact arithmetic of the test
		computes the exact decimal expansion of the midpoint between two
		adjacent doubles, which has up to 768 significant digits, and a
		decimal is compared digit by digit with the midpoints around a result.
		A result is the correctly rounded double of a decimal when the decimal
		is not below the midpoint with the double below and not above the
		midpoint with the double above, and is equal to one of them only when
		the significand of the result is even. The expansions of the midpoints
		are verified against known expansions. The expected results come from
		the following sources.

			Known values: strings with the bits of the double they must give,
			which were computed outside of this library with
			std::from_chars of the C++ standard library and corrected with
			exact arithmetic where it rounds a tie to odd. Every decimal of
			these tables is also verified with the midpoints, which guards the
			test data itself.

			Midpoints: the exact midpoint between two adjacent doubles must
			give the double with the even significand, the same digits made
			slightly greater must give the upper double and made slightly
			smaller the lower double. These strings need no second
			implementation to verify.

			Round trip: the string written by FlDoubleToString or by printf
			with enough digits must give back the double it was written from.

			Random decimals: the result is verified with the midpoints.

		The tests of the decimal precision that the C standard requires of
		double verify for FlStringToDouble what the standard requires of a
		conversion from decimal to double.

			DBL_DIG: a decimal of at most DBL_DIG significant digits in the
			range of normalized doubles converts to a double whose exact value
			rounded to the same number of digits is the decimal again.

			DBL_DECIMAL_DIG: the exact value of every double rounded to
			DBL_DECIMAL_DIG significant digits, or to DECIMAL_DIG digits of
			C99, converts back to the same double. Rounded to one digit less
			it converts to the double nearest to it, which is not always the
			same double.

			DECIMAL_DIG: a decimal of at most DECIMAL_DIG significant digits
			converts to the double nearest to it, and a decimal halfway between
			two doubles to the one with the even significand. This is verified
			for the decimals of every number of digits up to a few more than
			DECIMAL_DIG next to the midpoints between doubles.

			<float.h>: the decimal values of DBL_MAX, DBL_MIN, DBL_EPSILON and
			DBL_TRUE_MIN give the doubles of the macros, 10^DBL_MIN_10_EXP and
			10^DBL_MAX_10_EXP are in the range of double and the powers of ten
			just outside it are not, and every integer of at most DBL_MANT_DIG
			bits converts exactly.

		Every conversion of a string shorter than a limit is also repeated
		with the string followed by characters that would change the result
		if they were read, and on Windows strings are converted from the very
		end of a page that is followed by a page without access.
*/

// Size of the buffers given to FlDoubleToString. The part after
// FL_DOUBLE_STRING_MAX_LENGTH characters is used for detecting overruns.
#define FL_DOUBLE_STRING_UT_BUFFER_SIZE 48
#define FL_DOUBLE_STRING_UT_TEXT_SIZE (FL_DOUBLE_STRING_MAX_LENGTH + 1)
#define FL_DOUBLE_STRING_UT_FIRST_GUARD ((char)0x5A)
#define FL_DOUBLE_STRING_UT_SECOND_GUARD ((char)0xA5)

#define FL_DOUBLE_STRING_UT_SIGN_BIT 0x8000000000000000ull
#define FL_DOUBLE_STRING_UT_EXPONENT_MASK 0x7FF0000000000000ull
#define FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK 0x000FFFFFFFFFFFFFull
#define FL_DOUBLE_STRING_UT_IMPLICIT_BIT 0x0010000000000000ull
#define FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT 52
#define FL_DOUBLE_STRING_UT_SIGN_SHIFT 63
#define FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT 2046u
// The value of a normal double is its significand with the implicit bit times
// 2^(rawExponent - FL_DOUBLE_STRING_UT_EXPONENT_OFFSET). A subnormal double has
// no implicit bit and the binary exponent of the smallest normal doubles.
#define FL_DOUBLE_STRING_UT_EXPONENT_OFFSET 1075
#define FL_DOUBLE_STRING_UT_SUBNORMAL_BINARY_EXPONENT (-1074)

#define FL_DOUBLE_STRING_UT_DECIMAL_BASE 10
#define FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT 17
#define FL_DOUBLE_STRING_UT_MIN_FIXED_EXPONENT (-4)
#define FL_DOUBLE_STRING_UT_MAX_FIXED_EXPONENT 15
// The exponent part of scientific notation, for example "e+05" and "e-308".
#define FL_DOUBLE_STRING_UT_THREE_DIGIT_EXPONENT 100
#define FL_DOUBLE_STRING_UT_TWO_DIGIT_EXPONENT_PART_LENGTH 4
#define FL_DOUBLE_STRING_UT_THREE_DIGIT_EXPONENT_PART_LENGTH 5
// Size of a decimal written for strtod, "-d.dddddddddddddddde-324" and a null character.
#define FL_DOUBLE_STRING_UT_DECIMAL_TEXT_SIZE 32

// The big integer of the exact arithmetic: limbs of nine decimal digits. The
// exact decimal expansion of a double has at most 767 significant digits,
// which is the largest subnormal double, and the comparisons of decimals with
// binary values need fewer.
#define FL_DOUBLE_STRING_UT_BIG_LIMB_BASE 1000000000u
#define FL_DOUBLE_STRING_UT_BIG_DIGITS_PER_LIMB 9
#define FL_DOUBLE_STRING_UT_BIG_LIMB_COUNT 100
#define FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY (FL_DOUBLE_STRING_UT_BIG_LIMB_COUNT * FL_DOUBLE_STRING_UT_BIG_DIGITS_PER_LIMB)
#define FL_DOUBLE_STRING_UT_EXACT_MAX_DIGIT_COUNT 767
#define FL_DOUBLE_STRING_UT_BINARY_BASE 2u
#define FL_DOUBLE_STRING_UT_QUINARY_BASE 5u

// Results of FlDoubleStringUtVerify.
#define FL_DOUBLE_STRING_UT_RESULT_OK 0
#define FL_DOUBLE_STRING_UT_RESULT_CONTRACT 1
#define FL_DOUBLE_STRING_UT_RESULT_GRAMMAR 2
#define FL_DOUBLE_STRING_UT_RESULT_SIGN 3
#define FL_DOUBLE_STRING_UT_RESULT_ROUND_TRIP 4
#define FL_DOUBLE_STRING_UT_RESULT_NOT_SHORTEST 5
#define FL_DOUBLE_STRING_UT_RESULT_EXPANSION 6
#define FL_DOUBLE_STRING_UT_RESULT_NOT_CLOSEST 7
#define FL_DOUBLE_STRING_UT_RESULT_SPECIAL 8
#define FL_DOUBLE_STRING_UT_RESULT_STRTOD_ROUND_TRIP 9

#define FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES 5

// The xorshift pseudo-random number generator.
#define FL_DOUBLE_STRING_UT_RANDOM_SEED 0x9E3779B97F4A7C15ull
#define FL_DOUBLE_STRING_UT_RANDOM_FIRST_SHIFT 13
#define FL_DOUBLE_STRING_UT_RANDOM_SECOND_SHIFT 7
#define FL_DOUBLE_STRING_UT_RANDOM_THIRD_SHIFT 17

// Number of pseudo-random significands verified for each exponent in the random property test.
#define FL_DOUBLE_STRING_UT_RANDOM_SIGNIFICANDS_PER_EXPONENT 16
// Distance between the bit patterns verified in the round trip sweep, a
// prime number, so the sweep visits every exponent and does not repeat the
// same significand bits. The sweep verifies 2^64 / stride bit patterns.
#define FL_DOUBLE_STRING_UT_SWEEP_STRIDE 140737488355213ull
// Number of consecutive doubles scanned for strings of the maximum length.
#define FL_DOUBLE_STRING_UT_MAX_LENGTH_SCAN_COUNT 100000u
// The bit patterns of the doubles 0.0001, 1000 and 1e+16. The doubles that
// follow each of them are closer to each other than decimals of 16 digits,
// so many of them need 17 digits.
#define FL_DOUBLE_STRING_UT_ONE_TEN_THOUSANDTH_BITS 0x3F1A36E2EB1C432Dull
#define FL_DOUBLE_STRING_UT_ONE_THOUSAND_BITS 0x408F400000000000ull
#define FL_DOUBLE_STRING_UT_TEN_TO_POWER_16_BITS 0x4341C37937E08000ull
// Number of consecutive doubles verified in each range of FlDoubleStringUtSeventeenDigitRanges
// and the number of those ranges.
#define FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGE_COUNT 2000u
#define FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGES 4
// Number of doubles verified for each power of two: the power of two and both of its neighbours.
#define FL_DOUBLE_STRING_UT_DOUBLES_PER_POWER_OF_TWO 3
// Number of the smallest and of the largest subnormal doubles that are all verified.
#define FL_DOUBLE_STRING_UT_SUBNORMAL_RANGE_COUNT 1000u

// The significant digits of a string written by FlDoubleToString. The value
// is digits[0].digits[1]...digits[digitCount - 1] * 10^exponent.
typedef struct
{
	int isNegative;
	int digitCount;
	int exponent;
	char digits[FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT];
} FlDoubleStringUtDecimal;

typedef struct
{
	uint64_t bits;
	const char* expected;
} FlDoubleStringUtKnownBits;

typedef struct
{
	double value;
	const char* expected;
} FlDoubleStringUtKnownValue;

typedef struct
{
	const char* text;
	int isValid;
	int digitCount;
	int exponent;
	const char* digits;
} FlDoubleStringUtGrammarSample;

// A non-negative integer as limbs in the base FL_DOUBLE_STRING_UT_BIG_LIMB_BASE,
// the least significant limb first. The most significant limb is not zero
// and zero has no limbs.
typedef struct
{
	size_t limbCount;
	uint32_t limbs[FL_DOUBLE_STRING_UT_BIG_LIMB_COUNT];
} FlDoubleStringUtBigInteger;

// The exact decimal expansion of the magnitude of a finite nonzero double.
// The value is digits[0].digits[1]...digits[digitCount - 1] * 10^exponent and
// neither the first nor the last digit is zero.
typedef struct
{
	int exponent;
	size_t digitCount;
	char digits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
} FlDoubleStringUtExactDecimal;

// Returns the double that has the given bit pattern.
static double FlDoubleStringUtFromBits(uint64_t bits)
{
	double value;
	memcpy(&value, &bits, sizeof(value));
	return value;
}

// Returns the bit pattern of the double.
static uint64_t FlDoubleStringUtToBits(double value)
{
	uint64_t bits;
	memcpy(&bits, &value, sizeof(bits));
	return bits;
}

// Returns nonzero when the double with the given bits is a zero, an infinity or a NaN.
static int FlDoubleStringUtIsSpecial(uint64_t bits)
{
	return (bits & FL_DOUBLE_STRING_UT_EXPONENT_MASK) == FL_DOUBLE_STRING_UT_EXPONENT_MASK || (bits & ~FL_DOUBLE_STRING_UT_SIGN_BIT) == 0;
}

// Returns the next number of a xorshift pseudo-random sequence. The sequence
// is the same on every run, so the test is reproducible.
static uint64_t FlDoubleStringUtNextRandom(_Inout_ uint64_t* state)
{
	uint64_t value = *state;
	value ^= value << FL_DOUBLE_STRING_UT_RANDOM_FIRST_SHIFT;
	value ^= value >> FL_DOUBLE_STRING_UT_RANDOM_SECOND_SHIFT;
	value ^= value << FL_DOUBLE_STRING_UT_RANDOM_THIRD_SHIFT;
	*state = value;
	return value;
}

// ---------------------------------------------------------------------------
// Exact arithmetic
// ---------------------------------------------------------------------------

// Sets the big integer to the given value.
static void FlDoubleStringUtSetBigInteger(uint64_t value, _Out_ FlDoubleStringUtBigInteger* number)
{
	number->limbCount = 0;
	uint64_t remaining = value;
	while (remaining != 0)
	{
		number->limbs[number->limbCount] = (uint32_t)(remaining % FL_DOUBLE_STRING_UT_BIG_LIMB_BASE);
		number->limbCount++;
		remaining /= FL_DOUBLE_STRING_UT_BIG_LIMB_BASE;
	}
}

// Multiplies the big integer by base^exponent. The base must be from 2 to 10
// and the exponent must not be negative. Returns zero when the product does
// not fit in the big integer, and the value of the big integer is then unspecified.
_Success_(return != 0) static int FlDoubleStringUtMultiplyBigInteger(_Inout_ FlDoubleStringUtBigInteger* number, uint32_t base, int exponent)
{
	int remainingExponent = exponent;
	while (remainingExponent > 0)
	{
		// The largest power of the base that fits in 32 bits, or all of the remaining power.
		uint32_t multiplier = 1;
		while (remainingExponent > 0 && multiplier <= UINT32_MAX / base)
		{
			multiplier *= base;
			remainingExponent--;
		}
		uint64_t carry = 0;
		for (size_t n = number->limbCount, i = 0; i < n; i++)
		{
			uint64_t product = (uint64_t)number->limbs[i] * multiplier + carry;
			number->limbs[i] = (uint32_t)(product % FL_DOUBLE_STRING_UT_BIG_LIMB_BASE);
			carry = product / FL_DOUBLE_STRING_UT_BIG_LIMB_BASE;
		}
		while (carry != 0)
		{
			if (number->limbCount == FL_DOUBLE_STRING_UT_BIG_LIMB_COUNT)
			{
				return 0;
			}
			number->limbs[number->limbCount] = (uint32_t)(carry % FL_DOUBLE_STRING_UT_BIG_LIMB_BASE);
			number->limbCount++;
			carry /= FL_DOUBLE_STRING_UT_BIG_LIMB_BASE;
		}
	}
	return 1;
}

// Compares two big integers. Returns a negative value, zero or a positive
// value when the first is less than, equal to or greater than the second.
static int FlDoubleStringUtCompareBigIntegers(_In_ const FlDoubleStringUtBigInteger* first, _In_ const FlDoubleStringUtBigInteger* second)
{
	if (first->limbCount != second->limbCount)
	{
		return (first->limbCount < second->limbCount) ? -1 : 1;
	}
	for (size_t i = first->limbCount; i > 0; i--)
	{
		if (first->limbs[i - 1] != second->limbs[i - 1])
		{
			return (first->limbs[i - 1] < second->limbs[i - 1]) ? -1 : 1;
		}
	}
	return 0;
}

// Writes the decimal digits of the big integer, the most significant first
// and without leading zeros. Returns the number of digits, which is zero for zero.
static size_t FlDoubleStringUtBigIntegerToDigits(_In_ const FlDoubleStringUtBigInteger* number, _Out_writes_to_(FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY, return) char* digits)
{
	size_t digitCount = 0;
	for (size_t i = number->limbCount; i > 0; i--)
	{
		uint32_t remainder = number->limbs[i - 1];
		for (uint32_t divisor = FL_DOUBLE_STRING_UT_BIG_LIMB_BASE / FL_DOUBLE_STRING_UT_DECIMAL_BASE; divisor != 0; divisor /= FL_DOUBLE_STRING_UT_DECIMAL_BASE)
		{
			uint32_t digit = remainder / divisor;
			remainder -= digit * divisor;
			if (digitCount != 0 || digit != 0)
			{
				digits[digitCount] = (char)('0' + digit);
				digitCount++;
			}
		}
	}
	return digitCount;
}

// Gets the binary significand and exponent of the magnitude of the finite
// nonzero double with the given bits, whose value is significand * 2^binaryExponent.
static void FlDoubleStringUtDecompose(uint64_t bits, _Out_ uint64_t* significand, _Out_ int* binaryExponent)
{
	uint64_t rawExponent = (bits & FL_DOUBLE_STRING_UT_EXPONENT_MASK) >> FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
	*significand = bits & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK;
	*binaryExponent = FL_DOUBLE_STRING_UT_SUBNORMAL_BINARY_EXPONENT;
	if (rawExponent != 0)
	{
		*significand |= FL_DOUBLE_STRING_UT_IMPLICIT_BIT;
		*binaryExponent = (int)rawExponent - FL_DOUBLE_STRING_UT_EXPONENT_OFFSET;
	}
}

// Gets the exact decimal expansion of the magnitude of the finite nonzero
// double with the given bits. Returns nonzero when the expansion was computed.
_Success_(return != 0) static int FlDoubleStringUtGetExactDecimal(uint64_t bits, _Out_ FlDoubleStringUtExactDecimal* exact)
{
	uint64_t significand;
	int binaryExponent;
	FlDoubleStringUtDecompose(bits, &significand, &binaryExponent);
	FlDoubleStringUtBigInteger number;
	FlDoubleStringUtSetBigInteger(significand, &number);
	int lastDigitExponent = 0;
	int isComputed;
	if (binaryExponent >= 0)
	{
		isComputed = FlDoubleStringUtMultiplyBigInteger(&number, FL_DOUBLE_STRING_UT_BINARY_BASE, binaryExponent);
	}
	else
	{
		// 2^-n = 5^n * 10^-n
		isComputed = FlDoubleStringUtMultiplyBigInteger(&number, FL_DOUBLE_STRING_UT_QUINARY_BASE, -binaryExponent);
		lastDigitExponent = binaryExponent;
	}
	exact->exponent = 0;
	exact->digitCount = 0;
	if (!isComputed)
	{
		return 0;
	}
	size_t integerDigitCount = FlDoubleStringUtBigIntegerToDigits(&number, exact->digits);
	if (integerDigitCount == 0)
	{
		return 0;
	}
	exact->exponent = lastDigitExponent + (int)integerDigitCount - 1;
	// The zeros at the end of the integer are not significant digits.
	exact->digitCount = integerDigitCount;
	while (exact->digitCount > 1 && exact->digits[exact->digitCount - 1] == '0')
	{
		exact->digitCount--;
	}
	return exact->digitCount <= FL_DOUBLE_STRING_UT_EXACT_MAX_DIGIT_COUNT;
}

// Returns the digit of the exact decimal expansion at the given index. The
// digits after the end of the expansion are zeros.
static char FlDoubleStringUtGetExactDigit(_In_ const FlDoubleStringUtExactDecimal* exact, size_t index)
{
	return (index < exact->digitCount) ? exact->digits[index] : '0';
}

// Compares decimalSignificand * 10^decimalExponent with
// binarySignificand * 2^binaryExponent exactly. Sets *comparison to a negative
// value, zero or a positive value when the decimal is less than, equal to or
// greater than the binary value. Returns zero when the numbers did not fit in
// the big integers.
_Success_(return != 0) static int FlDoubleStringUtCompareDecimalToBinary(uint64_t decimalSignificand, int decimalExponent, uint64_t binarySignificand, int binaryExponent, _Out_ int* comparison)
{
	// The decimal is decimalSignificand * 2^decimalExponent * 5^decimalExponent.
	// The powers that both sides have in common are removed, so that all the
	// remaining exponents are not negative.
	int commonTwoExponent = (decimalExponent < binaryExponent) ? decimalExponent : binaryExponent;
	int commonFiveExponent = (decimalExponent < 0) ? decimalExponent : 0;
	FlDoubleStringUtBigInteger decimalValue;
	FlDoubleStringUtBigInteger binaryValue;
	FlDoubleStringUtSetBigInteger(decimalSignificand, &decimalValue);
	FlDoubleStringUtSetBigInteger(binarySignificand, &binaryValue);
	*comparison = 0;
	if (!FlDoubleStringUtMultiplyBigInteger(&decimalValue, FL_DOUBLE_STRING_UT_BINARY_BASE, decimalExponent - commonTwoExponent) ||
		!FlDoubleStringUtMultiplyBigInteger(&decimalValue, FL_DOUBLE_STRING_UT_QUINARY_BASE, decimalExponent - commonFiveExponent) ||
		!FlDoubleStringUtMultiplyBigInteger(&binaryValue, FL_DOUBLE_STRING_UT_BINARY_BASE, binaryExponent - commonTwoExponent) ||
		!FlDoubleStringUtMultiplyBigInteger(&binaryValue, FL_DOUBLE_STRING_UT_QUINARY_BASE, -commonFiveExponent))
	{
		return 0;
	}
	*comparison = FlDoubleStringUtCompareBigIntegers(&decimalValue, &binaryValue);
	return 1;
}

// Decides whether decimalSignificand * 10^decimalExponent is in the rounding
// interval of the magnitude of the finite nonzero double with the given bits,
// that is, whether a correctly rounding conversion converts it to that
// magnitude. The interval reaches to the midpoints between the double and
// its neighbours. The lower neighbour of a power of two above the smallest
// normal double is at half the distance of the upper one. The midpoints are
// in the interval only when the significand is even. Sets *isInside to
// nonzero when the decimal is in the interval. Returns zero when the exact
// arithmetic failed.
_Success_(return != 0) static int FlDoubleStringUtIsInRoundingInterval(uint64_t decimalSignificand, int decimalExponent, uint64_t bits, _Out_ int* isInside)
{
	uint64_t significand;
	int binaryExponent;
	FlDoubleStringUtDecompose(bits, &significand, &binaryExponent);
	// The midpoints are (2m + 1) * 2^(e - 1) above and (2m - 1) * 2^(e - 1)
	// or (4m - 1) * 2^(e - 2) below the double m * 2^e.
	uint64_t upperSignificand = (significand << 1) + 1;
	int upperExponent = binaryExponent - 1;
	uint64_t lowerSignificand = (significand << 1) - 1;
	int lowerExponent = binaryExponent - 1;
	if ((bits & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK) == 0 && (bits & FL_DOUBLE_STRING_UT_EXPONENT_MASK) > FL_DOUBLE_STRING_UT_IMPLICIT_BIT)
	{
		lowerSignificand = (significand << 2) - 1;
		lowerExponent = binaryExponent - 2;
	}
	int isEven = (significand & 1) == 0;
	int lowerComparison;
	int upperComparison;
	*isInside = 0;
	if (!FlDoubleStringUtCompareDecimalToBinary(decimalSignificand, decimalExponent, lowerSignificand, lowerExponent, &lowerComparison) ||
		!FlDoubleStringUtCompareDecimalToBinary(decimalSignificand, decimalExponent, upperSignificand, upperExponent, &upperComparison))
	{
		return 0;
	}
	*isInside = (lowerComparison > 0 || (lowerComparison == 0 && isEven)) && (upperComparison < 0 || (upperComparison == 0 && isEven));
	return 1;
}

// Returns the significand of the decimal, the integer of its digits.
static uint64_t FlDoubleStringUtGetDecimalSignificand(_In_ const FlDoubleStringUtDecimal* decimal)
{
	uint64_t significand = 0;
	for (int i = 0; i < decimal->digitCount; i++)
	{
		significand = significand * FL_DOUBLE_STRING_UT_DECIMAL_BASE + (uint64_t)(decimal->digits[i] - '0');
	}
	return significand;
}

// Decides whether the magnitude of the decimal converts to the magnitude of
// the finite nonzero double with the given bits with a correctly rounding
// conversion. Returns 1 when it does, 0 when it does not and -1 when the
// exact arithmetic failed.
static int FlDoubleStringUtDecimalConvertsTo(_In_ const FlDoubleStringUtDecimal* decimal, uint64_t bits)
{
	int isInside;
	if (!FlDoubleStringUtIsInRoundingInterval(FlDoubleStringUtGetDecimalSignificand(decimal), decimal->exponent - (decimal->digitCount - 1), bits, &isInside))
	{
		return -1;
	}
	return isInside ? 1 : 0;
}

// ---------------------------------------------------------------------------
// Conversion, parsing and the property checks
// ---------------------------------------------------------------------------

// Converts the double with the given bits to a null terminated string with
// the given precision and verifies the buffer contract of FlDoubleToString.
// The conversion is done twice to buffers with different contents. Returns
// the length of the string or zero when the contract was violated.
static size_t FlDoubleStringUtConvertWithPrecision(uint64_t bits, int precision, _Out_writes_z_(FL_DOUBLE_STRING_UT_TEXT_SIZE) char* text)
{
	char firstBuffer[FL_DOUBLE_STRING_UT_BUFFER_SIZE];
	char secondBuffer[FL_DOUBLE_STRING_UT_BUFFER_SIZE];
	memset(firstBuffer, FL_DOUBLE_STRING_UT_FIRST_GUARD, sizeof(firstBuffer));
	memset(secondBuffer, FL_DOUBLE_STRING_UT_SECOND_GUARD, sizeof(secondBuffer));
	double value = FlDoubleStringUtFromBits(bits);
	size_t firstLength = FlDoubleToString(value, precision, firstBuffer);
	size_t secondLength = FlDoubleToString(value, precision, secondBuffer);
	text[0] = 0;
	if (firstLength == 0 || firstLength > FL_DOUBLE_STRING_MAX_LENGTH || secondLength != firstLength)
	{
		return 0;
	}
	if (memcmp(firstBuffer, secondBuffer, firstLength) != 0)
	{
		return 0;
	}
	for (size_t i = FL_DOUBLE_STRING_MAX_LENGTH; i < FL_DOUBLE_STRING_UT_BUFFER_SIZE; i++)
	{
		if (firstBuffer[i] != FL_DOUBLE_STRING_UT_FIRST_GUARD || secondBuffer[i] != FL_DOUBLE_STRING_UT_SECOND_GUARD)
		{
			return 0;
		}
	}
	memcpy(text, firstBuffer, firstLength);
	text[firstLength] = 0;
	return firstLength;
}

// Converts the double with the given bits without a limit on the number of
// digits, in the same way as FlDoubleStringUtConvertWithPrecision.
static size_t FlDoubleStringUtConvert(uint64_t bits, _Out_writes_z_(FL_DOUBLE_STRING_UT_TEXT_SIZE) char* text)
{
	return FlDoubleStringUtConvertWithPrecision(bits, FL_DOUBLE_STRING_UNLIMITED_PRECISION, text);
}

// Returns nonzero when the character is a decimal digit. The C library
// classification functions are not used, because they depend on the locale.
static int FlDoubleStringUtIsDigit(char character)
{
	return character >= '0' && character <= '9';
}

// Parses a string written by FlDoubleToString for a finite nonzero double and
// verifies that it follows the documented grammar exactly. Returns nonzero
// when the string is well formed.
static int FlDoubleStringUtParse(size_t length, _In_reads_(length) const char* text, _Out_ FlDoubleStringUtDecimal* decimal)
{
	memset(decimal, 0, sizeof(*decimal));
	size_t begin = 0;
	if (length != 0 && text[0] == '-')
	{
		decimal->isNegative = 1;
		begin = 1;
	}

	// Locate the decimal point and the exponent and reject all unexpected characters.
	size_t exponentPosition = length;
	size_t pointPosition = length;
	for (size_t i = begin; i < length; i++)
	{
		char character = text[i];
		if (character == 'e')
		{
			if (exponentPosition != length)
			{
				return 0;
			}
			exponentPosition = i;
		}
		else if (character == '.')
		{
			if (pointPosition != length || exponentPosition != length)
			{
				return 0;
			}
			pointPosition = i;
		}
		else if (character == '+' || character == '-')
		{
			if (exponentPosition == length || i != exponentPosition + 1)
			{
				return 0;
			}
		}
		else if (!FlDoubleStringUtIsDigit(character))
		{
			return 0;
		}
	}

	size_t mantissaEnd = exponentPosition;
	int hasPoint = pointPosition != length;
	if (!hasPoint)
	{
		pointPosition = mantissaEnd;
	}
	size_t integerLength = pointPosition - begin;
	size_t fractionLength = hasPoint ? (mantissaEnd - pointPosition - 1) : 0;
	const char* integerDigits = text + begin;
	const char* fractionDigits = text + pointPosition + 1;
	if (integerLength == 0)
	{
		return 0;
	}
	if (hasPoint && (fractionLength == 0 || text[mantissaEnd - 1] == '0'))
	{
		// A decimal point must be followed by digits and the last of them must not be zero.
		return 0;
	}

	if (exponentPosition != length)
	{
		// Scientific notation. The exponent has two digits, or three digits
		// without a leading zero when its magnitude is at least 100.
		if (integerLength != 1 || integerDigits[0] == '0')
		{
			return 0;
		}
		size_t exponentPartLength = length - exponentPosition;
		if (exponentPartLength != FL_DOUBLE_STRING_UT_TWO_DIGIT_EXPONENT_PART_LENGTH && exponentPartLength != FL_DOUBLE_STRING_UT_THREE_DIGIT_EXPONENT_PART_LENGTH)
		{
			return 0;
		}
		char exponentSign = text[exponentPosition + 1];
		if (exponentSign != '+' && exponentSign != '-')
		{
			return 0;
		}
		int exponent = 0;
		for (size_t i = exponentPosition + 2; i < length; i++)
		{
			if (!FlDoubleStringUtIsDigit(text[i]))
			{
				return 0;
			}
			exponent = exponent * FL_DOUBLE_STRING_UT_DECIMAL_BASE + (text[i] - '0');
		}
		if (exponentPartLength == FL_DOUBLE_STRING_UT_THREE_DIGIT_EXPONENT_PART_LENGTH && exponent < FL_DOUBLE_STRING_UT_THREE_DIGIT_EXPONENT)
		{
			return 0;
		}
		if (exponentSign == '-')
		{
			exponent = -exponent;
		}
		if (exponent >= FL_DOUBLE_STRING_UT_MIN_FIXED_EXPONENT && exponent <= FL_DOUBLE_STRING_UT_MAX_FIXED_EXPONENT)
		{
			// The value should have been written in fixed notation.
			return 0;
		}
		if (1 + fractionLength > FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT)
		{
			return 0;
		}
		decimal->digits[0] = integerDigits[0];
		memcpy(decimal->digits + 1, fractionDigits, fractionLength);
		decimal->digitCount = (int)(1 + fractionLength);
		decimal->exponent = exponent;
		return 1;
	}

	if (integerLength == 1 && integerDigits[0] == '0')
	{
		// Fixed notation with a zero before the decimal point.
		if (!hasPoint)
		{
			return 0;
		}
		size_t zeroCount = 0;
		while (zeroCount < fractionLength && fractionDigits[zeroCount] == '0')
		{
			zeroCount++;
		}
		if (zeroCount == fractionLength || zeroCount + 1 > (size_t)(-FL_DOUBLE_STRING_UT_MIN_FIXED_EXPONENT))
		{
			return 0;
		}
		if (fractionLength - zeroCount > FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT)
		{
			return 0;
		}
		memcpy(decimal->digits, fractionDigits + zeroCount, fractionLength - zeroCount);
		decimal->digitCount = (int)(fractionLength - zeroCount);
		decimal->exponent = -(int)(zeroCount + 1);
		return 1;
	}

	// Fixed notation with a nonzero integer part.
	if (integerDigits[0] == '0' || integerLength > (size_t)(FL_DOUBLE_STRING_UT_MAX_FIXED_EXPONENT + 1))
	{
		return 0;
	}
	if (integerLength + fractionLength > FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT)
	{
		return 0;
	}
	memcpy(decimal->digits, integerDigits, integerLength);
	memcpy(decimal->digits + integerLength, fractionDigits, fractionLength);
	decimal->digitCount = (int)(integerLength + fractionLength);
	decimal->exponent = (int)integerLength - 1;
	if (!hasPoint)
	{
		// The zeros at the end of an integer are not significant digits.
		while (decimal->digitCount > 1 && decimal->digits[decimal->digitCount - 1] == '0')
		{
			decimal->digitCount--;
		}
	}
	return 1;
}

// Adds one unit in the last place to a decimal number of digitCount digits.
static void FlDoubleStringUtIncrement(int digitCount, _Inout_updates_(digitCount) char* digits, _Inout_ int* exponent)
{
	int index = digitCount - 1;
	while (index >= 0 && digits[index] == '9')
	{
		digits[index] = '0';
		index--;
	}
	if (index >= 0)
	{
		digits[index]++;
	}
	else
	{
		// All digits were nines, so the result is a one followed by zeros with a greater exponent.
		digits[0] = '1';
		(*exponent)++;
	}
}

// Returns nonzero when the parsed string has the given digits and exponent.
// The number of digits compared is the number of digits of the parsed string.
static int FlDoubleStringUtDecimalEquals(_In_ const FlDoubleStringUtDecimal* decimal, _In_reads_(decimal->digitCount) const char* digits, int exponent)
{
	return decimal->exponent == exponent && memcmp(decimal->digits, digits, (size_t)decimal->digitCount) == 0;
}

// Writes the decimal in scientific notation to a null terminated string that
// strtod accepts, for example "-1.5e-308". Returns the length of the string.
static size_t FlDoubleStringUtWriteDecimal(_In_ const FlDoubleStringUtDecimal* decimal, _Out_writes_z_(FL_DOUBLE_STRING_UT_DECIMAL_TEXT_SIZE) char* text)
{
	size_t length = 0;
	if (decimal->isNegative)
	{
		text[length++] = '-';
	}
	text[length++] = decimal->digits[0];
	text[length++] = '.';
	if (decimal->digitCount > 1)
	{
		memcpy(text + length, decimal->digits + 1, (size_t)(decimal->digitCount - 1));
		length += (size_t)(decimal->digitCount - 1);
	}
	else
	{
		text[length++] = '0';
	}
	// The exponent is written without library calls, so that there is no failure to handle.
	int exponentMagnitude = decimal->exponent;
	text[length++] = 'e';
	if (decimal->exponent < 0)
	{
		text[length++] = '-';
		exponentMagnitude = -decimal->exponent;
	}
	text[length++] = (char)('0' + (exponentMagnitude / (FL_DOUBLE_STRING_UT_DECIMAL_BASE * FL_DOUBLE_STRING_UT_DECIMAL_BASE)) % FL_DOUBLE_STRING_UT_DECIMAL_BASE);
	text[length++] = (char)('0' + (exponentMagnitude / FL_DOUBLE_STRING_UT_DECIMAL_BASE) % FL_DOUBLE_STRING_UT_DECIMAL_BASE);
	text[length++] = (char)('0' + exponentMagnitude % FL_DOUBLE_STRING_UT_DECIMAL_BASE);
	text[length] = 0;
	return length;
}

// Converts the decimal to a double with strtod and returns the bits of the
// double. The test program never changes the locale, so strtod uses the "C"
// locale that every C program starts with and the decimal point is always '.'.
static uint64_t FlDoubleStringUtStrtodBits(_In_ const FlDoubleStringUtDecimal* decimal)
{
	char text[FL_DOUBLE_STRING_UT_DECIMAL_TEXT_SIZE];
	(void)FlDoubleStringUtWriteDecimal(decimal, text);
	return FlDoubleStringUtToBits(strtod(text, NULL));
}

// Verifies the string written for a zero, an infinity or a NaN.
static int FlDoubleStringUtVerifySpecial(uint64_t bits)
{
	const char* expected;
	if ((bits & FL_DOUBLE_STRING_UT_EXPONENT_MASK) != FL_DOUBLE_STRING_UT_EXPONENT_MASK)
	{
		expected = (bits & FL_DOUBLE_STRING_UT_SIGN_BIT) ? "-0" : "0";
	}
	else if (bits & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK)
	{
		expected = "nan";
	}
	else
	{
		expected = (bits & FL_DOUBLE_STRING_UT_SIGN_BIT) ? "-inf" : "inf";
	}
	char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
	size_t length = FlDoubleStringUtConvert(bits, text);
	if (length == 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
	}
	if (length != strlen(expected) || memcmp(text, expected, length) != 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_SPECIAL;
	}
	return FL_DOUBLE_STRING_UT_RESULT_OK;
}

// Verifies the string written for the double with the given bits. The
// contract, the grammar and the round trip are always verified. The shortest
// and closest properties are verified when checkDigits is nonzero.
// Returns FL_DOUBLE_STRING_UT_RESULT_OK or the result code of the first failed check.
static int FlDoubleStringUtVerify(uint64_t bits, int checkDigits)
{
	if (FlDoubleStringUtIsSpecial(bits))
	{
		return FlDoubleStringUtVerifySpecial(bits);
	}

	char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
	size_t length = FlDoubleStringUtConvert(bits, text);
	if (length == 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
	}
	FlDoubleStringUtDecimal decimal;
	if (!FlDoubleStringUtParse(length, text, &decimal))
	{
		return FL_DOUBLE_STRING_UT_RESULT_GRAMMAR;
	}
	if (decimal.isNegative != (int)(bits >> FL_DOUBLE_STRING_UT_SIGN_SHIFT))
	{
		return FL_DOUBLE_STRING_UT_RESULT_SIGN;
	}
	int convertsBack = FlDoubleStringUtDecimalConvertsTo(&decimal, bits);
	if (convertsBack < 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
	}
	if (!convertsBack)
	{
		return FL_DOUBLE_STRING_UT_RESULT_ROUND_TRIP;
	}
	if (FlDoubleStringUtToBits(strtod(text, NULL)) != bits)
	{
		return FL_DOUBLE_STRING_UT_RESULT_STRTOD_ROUND_TRIP;
	}
	if (!checkDigits)
	{
		return FL_DOUBLE_STRING_UT_RESULT_OK;
	}

	// Shortest: the decimals with one digit less on both sides of the string must not convert back.
	if (decimal.digitCount > 1)
	{
		FlDoubleStringUtDecimal shorter = decimal;
		shorter.digitCount = decimal.digitCount - 1;
		int lowerConvertsBack = FlDoubleStringUtDecimalConvertsTo(&shorter, bits);
		FlDoubleStringUtIncrement(shorter.digitCount, shorter.digits, &shorter.exponent);
		int upperConvertsBack = FlDoubleStringUtDecimalConvertsTo(&shorter, bits);
		if (lowerConvertsBack < 0 || upperConvertsBack < 0)
		{
			return FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
		}
		if (lowerConvertsBack || upperConvertsBack)
		{
			return FL_DOUBLE_STRING_UT_RESULT_NOT_SHORTEST;
		}
	}

	// Closest: the exact decimal expansion rounded half to even to the same number of digits.
	FlDoubleStringUtExactDecimal exact;
	if (!FlDoubleStringUtGetExactDecimal(bits, &exact))
	{
		return FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
	}
	FlDoubleStringUtDecimal lower;
	memset(&lower, 0, sizeof(lower));
	lower.isNegative = decimal.isNegative;
	lower.digitCount = decimal.digitCount;
	lower.exponent = exact.exponent;
	for (int i = 0; i < decimal.digitCount; i++)
	{
		lower.digits[i] = FlDoubleStringUtGetExactDigit(&exact, (size_t)i);
	}
	FlDoubleStringUtDecimal upper = lower;
	FlDoubleStringUtIncrement(upper.digitCount, upper.digits, &upper.exponent);
	char firstRemainingDigit = FlDoubleStringUtGetExactDigit(&exact, (size_t)decimal.digitCount);
	int hasLaterNonzeroDigit = 0;
	for (size_t i = (size_t)decimal.digitCount + 1; i < exact.digitCount; i++)
	{
		if (exact.digits[i] != '0')
		{
			hasLaterNonzeroDigit = 1;
		}
	}
	int roundUp;
	if (firstRemainingDigit != '5')
	{
		roundUp = firstRemainingDigit > '5';
	}
	else if (hasLaterNonzeroDigit)
	{
		roundUp = 1;
	}
	else
	{
		roundUp = (lower.digits[decimal.digitCount - 1] - '0') & 1;
	}
	const FlDoubleStringUtDecimal* nearest = roundUp ? &upper : &lower;
	const FlDoubleStringUtDecimal* other = roundUp ? &lower : &upper;
	if (FlDoubleStringUtDecimalEquals(&decimal, nearest->digits, nearest->exponent))
	{
		return FL_DOUBLE_STRING_UT_RESULT_OK;
	}
	// The string may differ from the nearest decimal only when the nearest
	// decimal does not convert back, and then it must be the decimal on the
	// other side of the exact value.
	int nearestConvertsBack = FlDoubleStringUtDecimalConvertsTo(nearest, bits);
	if (nearestConvertsBack < 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
	}
	if (nearestConvertsBack || !FlDoubleStringUtDecimalEquals(&decimal, other->digits, other->exponent))
	{
		return FL_DOUBLE_STRING_UT_RESULT_NOT_CLOSEST;
	}
	return FL_DOUBLE_STRING_UT_RESULT_OK;
}

// Verifies one double and prints a diagnostic line for the first few failures.
static void FlDoubleStringUtVerifyAndCount(uint64_t bits, int checkDigits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	int result = FlDoubleStringUtVerify(bits, checkDigits);
	(*verifiedCount)++;
	if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
		{
			char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
			(void)FlDoubleStringUtConvert(bits, text);
			printf("  double bits 0x%016llX failed check %d, string \"%s\"\n", (unsigned long long)bits, result, text);
		}
		(*failureCount)++;
	}
}

// Checks that the double with the given bits is written as the expected
// string and that the string passes all property checks.
static void FlDoubleStringUtCheckBits(_Inout_ size_t* testCount, _Inout_ size_t* failCount, uint64_t bits, _In_z_ const char* expected, _In_z_ const char* testName)
{
	char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
	size_t length = FlDoubleStringUtConvert(bits, text);
	int isExpected = length == strlen(expected) && memcmp(text, expected, length) == 0;
	if (!isExpected)
	{
		printf("  double bits 0x%016llX: string \"%s\", expected \"%s\"\n", (unsigned long long)bits, text, expected);
	}
	FL_UT_CHECK(isExpected, testName);
	int propertyResult = FlDoubleStringUtVerify(bits, 1);
	if (propertyResult != FL_DOUBLE_STRING_UT_RESULT_OK)
	{
		printf("  double bits 0x%016llX failed check %d, string \"%s\"\n", (unsigned long long)bits, propertyResult, text);
	}
	FL_UT_CHECK(propertyResult == FL_DOUBLE_STRING_UT_RESULT_OK, testName);
}

// Checks every sample with FlDoubleStringUtCheckBits.
static void FlDoubleStringUtCheckKnownBits(_Inout_ size_t* testCount, _Inout_ size_t* failCount, size_t sampleCount, _In_reads_(sampleCount) const FlDoubleStringUtKnownBits* samples, _In_z_ const char* testName)
{
	for (size_t i = 0; i < sampleCount; i++)
	{
		FlDoubleStringUtCheckBits(testCount, failCount, samples[i].bits, samples[i].expected, testName);
	}
}

// ---------------------------------------------------------------------------
// The shortest string
// ---------------------------------------------------------------------------

typedef struct
{
	uint64_t bits;
	int exponent;
	size_t digitCount;
	const char* firstDigits;
	const char* lastDigits;
} FlDoubleStringUtExactSample;

typedef struct
{
	uint64_t decimalSignificand;
	int decimalExponent;
	uint64_t bits;
	int isInside;
} FlDoubleStringUtIntervalSample;

// The property checks are only as good as the exact arithmetic that they are
// built on, so the exact decimal expansions are compared with known ones and
// the rounding interval with decimals known to be inside or outside of it.
static void FlDoubleStringUtExactArithmetic(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The expansions were computed with std::to_chars of the C++ standard
	// library. The first and the last digits of the long ones are compared.
	static const FlDoubleStringUtExactSample exactSamples[] = {
		// 0.1
		{ 0x3FB999999999999Aull, -1, 55, "1000000000000000055511151231257827021181583404541015625", "1000000000000000055511151231257827021181583404541015625" },
		// 1/3
		{ 0x3FD5555555555555ull, -1, 54, "333333333333333314829616256247390992939472198486328125", "333333333333333314829616256247390992939472198486328125" },
		// 2^53
		{ 0x4340000000000000ull, 15, 16, "9007199254740992", "9007199254740992" },
		// DBL_MAX, all 309 digits.
		{ 0x7FEFFFFFFFFFFFFFull, 308, 309,
			"179769313486231570814527423731704356798070567525844996598917476803157260780028538760589558632766878171540458953514382464234321326889464182768467546703537516986049910576551282076245490090389328944075868508455133942304583236903222948165808559332123348274797826204144723168738177180919299881250404026184124858368",
			"179769313486231570814527423731704356798070567525844996598917476803157260780028538760589558632766878171540458953514382464234321326889464182768467546703537516986049910576551282076245490090389328944075868508455133942304583236903222948165808559332123348274797826204144723168738177180919299881250404026184124858368" },
		// The smallest subnormal double, the smallest normal double and the largest subnormal double.
		{ 0x0000000000000001ull, -324, 751, "4940656458412465441765687928682213723650", "4565229087538682506419718265533447265625" },
		{ 0x0010000000000000ull, -308, 715, "2225073858507201383090232717332404064219", "8678315290680984617210924625396728515625" },
		{ 0x000FFFFFFFFFFFFFull, -308, 767, "2225073858507200889024586876085859887650", "5434770912461317493580281734466552734375" }
	};
	static const FlDoubleStringUtIntervalSample intervalSamples[] = {
		// 0.1 and the decimals of 17 digits next to it.
		{ 1ull, -1, 0x3FB999999999999Aull, 1 },
		{ 10000000000000001ull, -17, 0x3FB999999999999Aull, 1 },
		{ 10000000000000002ull, -17, 0x3FB999999999999Aull, 0 },
		{ 10000000000000002ull, -17, 0x3FB999999999999Bull, 1 },
		{ 9999999999999999ull, -17, 0x3FB999999999999Aull, 0 },
		// 2^53 + 1 is the midpoint of 2^53 and 2^53 + 2, and it converts to the even significand.
		{ 9007199254740993ull, 0, 0x4340000000000000ull, 1 },
		{ 9007199254740993ull, 0, 0x4340000000000001ull, 0 },
		{ 9007199254740995ull, 0, 0x4340000000000002ull, 1 },
		{ 9007199254740995ull, 0, 0x4340000000000001ull, 0 },
		// 2^53 - 0.5 is the lower midpoint of the power of two 2^53, whose lower
		// neighbour 2^53 - 1 is closer than the upper one. It converts to the
		// even significand of 2^53 and not to the odd one of 2^53 - 1.
		{ 90071992547409915ull, -1, 0x4340000000000000ull, 1 },
		{ 90071992547409915ull, -1, 0x433FFFFFFFFFFFFFull, 0 },
		{ 900719925474099149ull, -2, 0x4340000000000000ull, 0 },
		{ 900719925474099149ull, -2, 0x433FFFFFFFFFFFFFull, 1 },
		// 2^53 + 1.5 is above the upper midpoint of 2^53.
		{ 90071992547409935ull, -1, 0x4340000000000000ull, 0 },
		// 5e-324 and 2e-324 for the smallest subnormal double, and 3e-324, which is above half of it.
		{ 5ull, -324, 0x0000000000000001ull, 1 },
		{ 2ull, -324, 0x0000000000000001ull, 0 },
		{ 3ull, -324, 0x0000000000000001ull, 1 },
		// DBL_MAX and the decimal of 17 digits above it.
		{ 17976931348623157ull, 292, 0x7FEFFFFFFFFFFFFFull, 1 },
		{ 17976931348623159ull, 292, 0x7FEFFFFFFFFFFFFFull, 0 }
	};
	for (size_t n = sizeof(exactSamples) / sizeof(exactSamples[0]), i = 0; i < n; i++)
	{
		FlDoubleStringUtExactDecimal exact;
		int isComputed = FlDoubleStringUtGetExactDecimal(exactSamples[i].bits, &exact);
		size_t firstLength = strlen(exactSamples[i].firstDigits);
		size_t lastLength = strlen(exactSamples[i].lastDigits);
		int isExpected = isComputed && exact.exponent == exactSamples[i].exponent && exact.digitCount == exactSamples[i].digitCount &&
			firstLength <= exact.digitCount && lastLength <= exact.digitCount &&
			memcmp(exact.digits, exactSamples[i].firstDigits, firstLength) == 0 &&
			memcmp(exact.digits + exact.digitCount - lastLength, exactSamples[i].lastDigits, lastLength) == 0;
		if (!isExpected)
		{
			printf("  exact expansion of double bits 0x%016llX is not as expected\n", (unsigned long long)exactSamples[i].bits);
		}
		FL_UT_CHECK(isExpected, "FlDoubleStringUtExactArithmetic_Expansion");
	}
	for (size_t n = sizeof(intervalSamples) / sizeof(intervalSamples[0]), i = 0; i < n; i++)
	{
		int isInside;
		int isComputed = FlDoubleStringUtIsInRoundingInterval(intervalSamples[i].decimalSignificand, intervalSamples[i].decimalExponent, intervalSamples[i].bits, &isInside);
		int isExpected = isComputed && isInside == intervalSamples[i].isInside;
		if (!isExpected)
		{
			printf("  decimal %llue%d and double bits 0x%016llX are not as expected\n", (unsigned long long)intervalSamples[i].decimalSignificand, intervalSamples[i].decimalExponent, (unsigned long long)intervalSamples[i].bits);
		}
		FL_UT_CHECK(isExpected, "FlDoubleStringUtExactArithmetic_Interval");
	}
}

// The property checks are only as good as the parser that they are built on,
// so the parser is verified to reject strings that break the documented format.
static void FlDoubleStringUtGrammarParser(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtGrammarSample samples[] = {
		{ "1", 1, 1, 0, "1" },
		{ "43210", 1, 4, 4, "4321" },
		{ "43210.1", 1, 6, 4, "432101" },
		{ "-1234567.9", 1, 8, 6, "12345679" },
		{ "9007199254740992", 1, 16, 15, "9007199254740992" },
		{ "1000000000000000.1", 1, 17, 15, "10000000000000001" },
		{ "0.1", 1, 1, -1, "1" },
		{ "0.00010000000000000002", 1, 17, -4, "10000000000000002" },
		{ "1e+16", 1, 1, 16, "1" },
		{ "-1.7976931348623157e+308", 1, 17, 308, "17976931348623157" },
		{ "1e-05", 1, 1, -5, "1" },
		{ "1e-99", 1, 1, -99, "1" },
		{ "1e+100", 1, 1, 100, "1" },
		{ "5e-324", 1, 1, -324, "5" },
		// Empty strings and strings without digits.
		{ "", 0, 0, 0, "" },
		{ "-", 0, 0, 0, "" },
		{ ".", 0, 0, 0, "" },
		// Missing digits around the decimal point.
		{ "1.", 0, 0, 0, "" },
		{ ".5", 0, 0, 0, "" },
		{ "1.e+20", 0, 0, 0, "" },
		// Redundant zeros.
		{ "01", 0, 0, 0, "" },
		{ "1.50", 0, 0, 0, "" },
		{ "0.0", 0, 0, 0, "" },
		{ "0", 0, 0, 0, "" },
		{ "1.50e+20", 0, 0, 0, "" },
		// The wrong notation for the exponent.
		{ "0.00001", 0, 0, 0, "" },
		{ "0.000012345", 0, 0, 0, "" },
		{ "12345678901234567", 0, 0, 0, "" },
		{ "10000000000000000", 0, 0, 0, "" },
		{ "1e+15", 0, 0, 0, "" },
		{ "1e-04", 0, 0, 0, "" },
		{ "1e+00", 0, 0, 0, "" },
		// Malformed exponents and mantissas of scientific notation.
		{ "1.5e20", 0, 0, 0, "" },
		{ "1.5e+7", 0, 0, 0, "" },
		{ "1e-5", 0, 0, 0, "" },
		{ "1.5e+016", 0, 0, 0, "" },
		{ "1.5e-099", 0, 0, 0, "" },
		{ "1.5e+1000", 0, 0, 0, "" },
		{ "1.5E+20", 0, 0, 0, "" },
		{ "12e+20", 0, 0, 0, "" },
		{ "0.5e+20", 0, 0, 0, "" },
		{ "1e+2.5", 0, 0, 0, "" },
		{ "1e+-20", 0, 0, 0, "" },
		// Unexpected characters and too many digits.
		{ "+1", 0, 0, 0, "" },
		{ "1,5", 0, 0, 0, "" },
		{ " 1", 0, 0, 0, "" },
		{ "1.5.5", 0, 0, 0, "" },
		{ "1.23456789012345678", 0, 0, 0, "" },
		{ "1234567890123456.78", 0, 0, 0, "" },
		{ "0.000123456789012345678", 0, 0, 0, "" },
		{ "1.23456789012345678e+20", 0, 0, 0, "" },
		{ "inf", 0, 0, 0, "" },
		{ "nan", 0, 0, 0, "" }
	};
	for (size_t n = sizeof(samples) / sizeof(samples[0]), i = 0; i < n; i++)
	{
		FlDoubleStringUtDecimal decimal;
		int isValid = FlDoubleStringUtParse(strlen(samples[i].text), samples[i].text, &decimal);
		int isAsExpected = isValid == samples[i].isValid;
		if (isAsExpected && isValid)
		{
			isAsExpected = decimal.digitCount == samples[i].digitCount && decimal.exponent == samples[i].exponent &&
				decimal.isNegative == (samples[i].text[0] == '-') && memcmp(decimal.digits, samples[i].digits, (size_t)decimal.digitCount) == 0;
		}
		if (!isAsExpected)
		{
			printf("  grammar sample \"%s\" was not handled as expected\n", samples[i].text);
		}
		FL_UT_CHECK(isAsExpected, "FlDoubleStringUtGrammarParser");
	}
}

// Doubles given as bit patterns, so that the inputs do not depend on how the
// compiler converts decimal literals.
static void FlDoubleStringUtKnownBitPatterns(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtKnownBits knownBits[] = {
		{ 0x3FF0000000000000ull, "1" },
		{ 0xBFF0000000000000ull, "-1" },
		{ 0x3FE0000000000000ull, "0.5" },
		{ 0x3FB999999999999Aull, "0.1" },
		{ 0x3FD3333333333333ull, "0.3" },
		// 0.1 + 0.2
		{ 0x3FD3333333333334ull, "0.30000000000000004" },
		{ 0x3FD5555555555555ull, "0.3333333333333333" },
		{ 0x400921FB54442D18ull, "3.141592653589793" },
		// 2^53 and the double after it.
		{ 0x4340000000000000ull, "9007199254740992" },
		{ 0x4340000000000001ull, "9007199254740994" },
		{ 0x430C6BF526340000ull, "1000000000000000" },
		{ 0x4341C37937E08000ull, "1e+16" },
		// The double nearest to 1e+23 is 9.999999999999999161e+22.
		{ 0x44B52D02C7E14AF6ull, "1e+23" },
		{ 0x3F1A36E2EB1C432Dull, "0.0001" },
		{ 0x3EE4F8B588E368F1ull, "1e-05" },
		{ 0x54B249AD2594C37Dull, "1e+100" },
		{ 0x2B2BFF2EE48E0530ull, "1e-100" },
		// The largest and the smallest normal double.
		{ 0x7FEFFFFFFFFFFFFFull, "1.7976931348623157e+308" },
		{ 0xFFEFFFFFFFFFFFFFull, "-1.7976931348623157e+308" },
		{ 0x0010000000000000ull, "2.2250738585072014e-308" },
		// The largest and the smallest subnormal double.
		{ 0x000FFFFFFFFFFFFFull, "2.225073858507201e-308" },
		{ 0x0000000000000001ull, "5e-324" },
		{ 0x8000000000000001ull, "-5e-324" },
		// 2^-25, a power of two whose fractional part in the conversion is exactly 2.5 tenths.
		{ 0x3E60000000000000ull, "2.9802322387695312e-08" },
		// Values from the test suite of the Ryu algorithm.
		{ 0xC352BD2668E077C4ull, "-2.109808898695963e+16" },
		{ 0x00000000000F4240ull, "4.940656e-318" },
		{ 0x00000000016E3600ull, "1.18575755e-316" },
		{ 0x0000008CDCDEA440ull, "2.989102097996e-312" },
		{ 0x434018601510C000ull, "9060801153433600" },
		{ 0x43D055DC36F24000ull, "4.708356024711512e+18" },
		{ 0x43E052961C6F8000ull, "9.409340012568248e+18" },
		{ 0x4830F0CF064DD592ull, "5.764607523034235e+39" },
		{ 0x4840F0CF064DD592ull, "1.152921504606847e+40" },
		{ 0x4850F0CF064DD592ull, "2.305843009213694e+40" },
		// Subnormal doubles with few significant digits.
		{ 0x000012688B70E62Cull, "1.00000000000005e-310" },
		{ 0x00000000000007E9ull, "1.0005e-320" }
	};
	FlDoubleStringUtCheckKnownBits(testCount, failCount, sizeof(knownBits) / sizeof(knownBits[0]), knownBits, "FlDoubleStringUtKnownBitPatterns");
}

// Doubles given as decimal literals.
static void FlDoubleStringUtKnownValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtKnownValue knownValues[] = {
		{ 1.5, "1.5" },
		{ -2.5, "-2.5" },
		{ 0.0625, "0.0625" },
		{ 43210.0, "43210" },
		{ 43210.1, "43210.1" },
		{ 123456.7, "123456.7" },
		{ 1234567890123456.7, "1234567890123456.8" },
		{ 0.00012345, "0.00012345" },
		{ 6.62607015e-34, "6.62607015e-34" },
		{ 1.2345678901234567, "1.2345678901234567" },
		{ 1e21, "1e+21" },
		{ 1e22, "1e+22" },
		{ 1e300, "1e+300" },
		{ 1e-300, "1e-300" },
		{ 4.940656e-318, "4.940656e-318" },
		{ 9.0608011534336e15, "9060801153433600" },
		{ 5.764607523034235e39, "5.764607523034235e+39" }
	};
	for (size_t n = sizeof(knownValues) / sizeof(knownValues[0]), i = 0; i < n; i++)
	{
		FlDoubleStringUtCheckBits(testCount, failCount, FlDoubleStringUtToBits(knownValues[i].value), knownValues[i].expected, "FlDoubleStringUtKnownValues");
	}
}

// Checks every sample with FlDoubleStringUtCheckBits and that the string has
// the given number of significant digits.
static void FlDoubleStringUtCheckDigitCountSamples(_Inout_ size_t* testCount, _Inout_ size_t* failCount, size_t sampleCount, _In_reads_(sampleCount) const FlDoubleStringUtKnownBits* samples, int digitCount, _In_z_ const char* testName)
{
	for (size_t i = 0; i < sampleCount; i++)
	{
		FlDoubleStringUtCheckBits(testCount, failCount, samples[i].bits, samples[i].expected, testName);
		FlDoubleStringUtDecimal decimal;
		int isParsed = FlDoubleStringUtParse(strlen(samples[i].expected), samples[i].expected, &decimal);
		FL_UT_CHECK(isParsed && decimal.digitCount == digitCount, testName);
	}
}

// Doubles whose shortest decimal has 17 significant digits, which is the
// maximum. 17 digits are needed where doubles are closer to each other than
// decimals of 16 digits, which is the case just above powers of ten.
static void FlDoubleStringUtSeventeenDigitStrings(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtKnownBits seventeenDigitBits[] = {
		// The doubles after the powers of ten from 1e-05 to 1e+17.
		{ 0x3EE4F8B588E368F2ull, "1.0000000000000003e-05" },
		{ 0x3F1A36E2EB1C432Eull, "0.00010000000000000002" },
		{ 0x3F50624DD2F1A9FDull, "0.0010000000000000002" },
		{ 0x3F847AE147AE147Cull, "0.010000000000000002" },
		{ 0x3FB999999999999Bull, "0.10000000000000002" },
		{ 0x3FF0000000000001ull, "1.0000000000000002" },
		{ 0x4024000000000001ull, "10.000000000000002" },
		{ 0x4059000000000001ull, "100.00000000000001" },
		{ 0x408F400000000001ull, "1000.0000000000001" },
		{ 0x40C3880000000001ull, "10000.000000000002" },
		{ 0x40F86A0000000001ull, "100000.00000000001" },
		{ 0x412E848000000001ull, "1000000.0000000001" },
		{ 0x416312D000000001ull, "10000000.000000002" },
		{ 0x4197D78400000001ull, "100000000.00000001" },
		{ 0x41CDCD6500000001ull, "1000000000.0000001" },
		{ 0x4202A05F20000001ull, "10000000000.000002" },
		{ 0x42374876E8000001ull, "100000000000.00002" },
		{ 0x426D1A94A2000001ull, "1000000000000.0001" },
		{ 0x42A2309CE5400001ull, "10000000000000.002" },
		{ 0x42D6BCC41E900001ull, "100000000000000.02" },
		{ 0x430C6BF526340001ull, "1000000000000000.1" },
		{ 0x4341C37937E08001ull, "1.0000000000000002e+16" },
		{ 0x4376345785D8A001ull, "1.0000000000000002e+17" },
		// The doubles after 1e-300, 1e-100, 1e+100 and 1e+300.
		{ 0x01A56E1FC2F8F35Aull, "1.0000000000000002e-300" },
		{ 0x2B2BFF2EE48E0531ull, "1.0000000000000001e-100" },
		{ 0x54B249AD2594C37Eull, "1.0000000000000002e+100" },
		{ 0x7E37E43C8800759Dull, "1.0000000000000002e+300" },
		// The largest double, the smallest normal double and 2^-25.
		{ 0x7FEFFFFFFFFFFFFFull, "1.7976931348623157e+308" },
		{ 0x0010000000000000ull, "2.2250738585072014e-308" },
		{ 0x3E60000000000000ull, "2.9802322387695312e-08" }
	};
	FlDoubleStringUtCheckDigitCountSamples(testCount, failCount, sizeof(seventeenDigitBits) / sizeof(seventeenDigitBits[0]), seventeenDigitBits, FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT, "FlDoubleStringUtSeventeenDigitStrings");
}

// Doubles whose shortest decimal has 16 significant digits: the doubles
// before the powers of ten from 1e-05 to 1e+17 and others.
static void FlDoubleStringUtSixteenDigitStrings(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtKnownBits sixteenDigitBits[] = {
		{ 0x3EE4F8B588E368F0ull, "9.999999999999999e-06" },
		{ 0x3F1A36E2EB1C432Cull, "9.999999999999999e-05" },
		{ 0x3F50624DD2F1A9FBull, "0.0009999999999999998" },
		{ 0x3F847AE147AE147Aull, "0.009999999999999998" },
		{ 0x3FB9999999999999ull, "0.09999999999999999" },
		{ 0x3FEFFFFFFFFFFFFFull, "0.9999999999999999" },
		{ 0x4023FFFFFFFFFFFFull, "9.999999999999998" },
		{ 0x4058FFFFFFFFFFFFull, "99.99999999999999" },
		{ 0x408F3FFFFFFFFFFFull, "999.9999999999999" },
		{ 0x40C387FFFFFFFFFFull, "9999.999999999998" },
		{ 0x40F869FFFFFFFFFFull, "99999.99999999999" },
		{ 0x412E847FFFFFFFFFull, "999999.9999999999" },
		{ 0x416312CFFFFFFFFFull, "9999999.999999998" },
		{ 0x4197D783FFFFFFFFull, "99999999.99999999" },
		{ 0x41CDCD64FFFFFFFFull, "999999999.9999999" },
		{ 0x4202A05F1FFFFFFFull, "9999999999.999998" },
		{ 0x42374876E7FFFFFFull, "99999999999.99998" },
		{ 0x426D1A94A1FFFFFFull, "999999999999.9999" },
		{ 0x42A2309CE53FFFFFull, "9999999999999.998" },
		{ 0x42D6BCC41E8FFFFFull, "99999999999999.98" },
		{ 0x430C6BF52633FFFFull, "999999999999999.9" },
		{ 0x4341C37937E07FFFull, "9999999999999998" },
		{ 0x4376345785D89FFFull, "9.999999999999998e+16" },
		{ 0x3FD5555555555555ull, "0.3333333333333333" },
		{ 0x400921FB54442D18ull, "3.141592653589793" },
		{ 0x000FFFFFFFFFFFFFull, "2.225073858507201e-308" }
	};
	FlDoubleStringUtCheckDigitCountSamples(testCount, failCount, sizeof(sixteenDigitBits) / sizeof(sixteenDigitBits[0]), sixteenDigitBits, FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT - 1, "FlDoubleStringUtSixteenDigitStrings");
}

// Verifies doubleCount consecutive doubles from the given bits with all
// property checks. Returns the number of them whose string has 17 digits.
static size_t FlDoubleStringUtVerifyRangeAndCountLongest(uint64_t firstBits, uint32_t doubleCount, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	size_t longestCount = 0;
	for (uint32_t i = 0; i < doubleCount; i++)
	{
		uint64_t bits = firstBits + i;
		FlDoubleStringUtVerifyAndCount(bits, 1, verifiedCount, failureCount);
		char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		FlDoubleStringUtDecimal decimal;
		size_t length = FlDoubleStringUtConvert(bits, text);
		if (length != 0 && FlDoubleStringUtParse(length, text, &decimal) && decimal.digitCount == FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT)
		{
			longestCount++;
		}
	}
	return longestCount;
}

// All property checks for runs of consecutive doubles in ranges where many
// doubles need 17 digits, one range for each of the three notations and one
// for negative values.
static void FlDoubleStringUtSeventeenDigitRanges(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t zeroIntegerCount = FlDoubleStringUtVerifyRangeAndCountLongest(FL_DOUBLE_STRING_UT_ONE_TEN_THOUSANDTH_BITS, FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGE_COUNT, &verifiedCount, &failureCount);
	size_t integerPartCount = FlDoubleStringUtVerifyRangeAndCountLongest(FL_DOUBLE_STRING_UT_ONE_THOUSAND_BITS, FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGE_COUNT, &verifiedCount, &failureCount);
	size_t scientificCount = FlDoubleStringUtVerifyRangeAndCountLongest(FL_DOUBLE_STRING_UT_TEN_TO_POWER_16_BITS, FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGE_COUNT, &verifiedCount, &failureCount);
	size_t negativeCount = FlDoubleStringUtVerifyRangeAndCountLongest(FL_DOUBLE_STRING_UT_TEN_TO_POWER_16_BITS | FL_DOUBLE_STRING_UT_SIGN_BIT, FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGE_COUNT, &verifiedCount, &failureCount);
	FL_UT_CHECK(zeroIntegerCount != 0, "FlDoubleStringUtSeventeenDigitRanges_ZeroInteger");
	FL_UT_CHECK(integerPartCount != 0, "FlDoubleStringUtSeventeenDigitRanges_IntegerPart");
	FL_UT_CHECK(scientificCount != 0, "FlDoubleStringUtSeventeenDigitRanges_Scientific");
	FL_UT_CHECK(negativeCount == scientificCount, "FlDoubleStringUtSeventeenDigitRanges_Negative");
	FL_UT_CHECK(verifiedCount == FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGES * (size_t)FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGE_COUNT, "FlDoubleStringUtSeventeenDigitRanges_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtSeventeenDigitRanges");
}

// Zeros, infinities and NaNs. Every NaN must be written as "nan" whatever its sign and payload are.
static void FlDoubleStringUtSpecialValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtKnownBits specialBits[] = {
		{ 0x0000000000000000ull, "0" },
		{ 0x8000000000000000ull, "-0" },
		{ 0x7FF0000000000000ull, "inf" },
		{ 0xFFF0000000000000ull, "-inf" },
		{ 0x7FF8000000000000ull, "nan" },
		{ 0xFFF8000000000000ull, "nan" },
		{ 0x7FF0000000000001ull, "nan" },
		{ 0xFFF0000000000001ull, "nan" },
		{ 0x7FF4000000000000ull, "nan" },
		{ 0x7FFFFFFFFFFFFFFFull, "nan" },
		{ 0xFFFFFFFFFFFFFFFFull, "nan" }
	};
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		size_t length = FlDoubleStringUtConvert(specialBits[i].bits, text);
		int isExpected = length == strlen(specialBits[i].expected) && memcmp(text, specialBits[i].expected, length) == 0;
		if (!isExpected)
		{
			printf("  double bits 0x%016llX: string \"%s\", expected \"%s\"\n", (unsigned long long)specialBits[i].bits, text, specialBits[i].expected);
		}
		FL_UT_CHECK(isExpected, "FlDoubleStringUtSpecialValues");
	}
}

// The limits between fixed and scientific notation: every power of ten that
// is written in fixed notation and the doubles on both sides of both limits.
static void FlDoubleStringUtNotationBoundaries(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtKnownValue powersOfTen[] = {
		{ 1e-5, "1e-05" },
		{ 1e-4, "0.0001" },
		{ 1e-3, "0.001" },
		{ 1e-2, "0.01" },
		{ 1e-1, "0.1" },
		{ 1e+0, "1" },
		{ 1e+1, "10" },
		{ 1e+2, "100" },
		{ 1e+3, "1000" },
		{ 1e+4, "10000" },
		{ 1e+5, "100000" },
		{ 1e+6, "1000000" },
		{ 1e+7, "10000000" },
		{ 1e+8, "100000000" },
		{ 1e+9, "1000000000" },
		{ 1e+10, "10000000000" },
		{ 1e+11, "100000000000" },
		{ 1e+12, "1000000000000" },
		{ 1e+13, "10000000000000" },
		{ 1e+14, "100000000000000" },
		{ 1e+15, "1000000000000000" },
		{ 1e+16, "1e+16" }
	};
	for (size_t n = sizeof(powersOfTen) / sizeof(powersOfTen[0]), i = 0; i < n; i++)
	{
		FlDoubleStringUtCheckBits(testCount, failCount, FlDoubleStringUtToBits(powersOfTen[i].value), powersOfTen[i].expected, "FlDoubleStringUtNotationBoundaries");
	}
	static const FlDoubleStringUtKnownBits boundaryBits[] = {
		// The double just below 0.0001 and the double 0.0001.
		{ 0x3F1A36E2EB1C432Cull, "9.999999999999999e-05" },
		{ 0x3F1A36E2EB1C432Dull, "0.0001" },
		// The doubles 9999999999999998, 1e+16 and the double after it.
		{ 0x4341C37937E07FFFull, "9999999999999998" },
		{ 0x4341C37937E08000ull, "1e+16" },
		{ 0x4341C37937E08001ull, "1.0000000000000002e+16" },
		// Sixteen digits before the decimal point and one after it.
		{ 0x430C6BF526340001ull, "1000000000000000.1" }
	};
	FlDoubleStringUtCheckKnownBits(testCount, failCount, sizeof(boundaryBits) / sizeof(boundaryBits[0]), boundaryBits, "FlDoubleStringUtNotationBoundaries");
}

// Scans count consecutive doubles from the given bits and returns the
// length of the longest string. Sets *hasPrefixAtMaximum to nonzero when a
// string of the given length begins with the given prefix.
static size_t FlDoubleStringUtScanLengths(uint64_t firstBits, uint32_t count, size_t prefixLength, _In_reads_(prefixLength) const char* prefix, size_t lengthWithPrefix, _Out_ int* hasPrefix, _Inout_ size_t* contractFailureCount)
{
	size_t maximumLength = 0;
	*hasPrefix = 0;
	for (uint32_t i = 0; i < count; i++)
	{
		char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		size_t length = FlDoubleStringUtConvert(firstBits + i, text);
		if (length == 0)
		{
			(*contractFailureCount)++;
		}
		if (length > maximumLength)
		{
			maximumLength = length;
		}
		if (length == lengthWithPrefix && memcmp(text, prefix, prefixLength) == 0)
		{
			*hasPrefix = 1;
		}
	}
	return maximumLength;
}

// Strings of the maximum length in scientific notation and the longest
// strings in fixed notation, which are one character shorter.
static void FlDoubleStringUtMaximumLength(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The smallest normal double and the double after -1e-100 have 17 digits and a three digit exponent.
	char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
	size_t scientificLength = FlDoubleStringUtConvert(0x8010000000000000ull, text);
	FL_UT_CHECK(scientificLength == FL_DOUBLE_STRING_MAX_LENGTH, "FlDoubleStringUtMaximumLength_Scientific");
	scientificLength = FlDoubleStringUtConvert(0xAB2BFF2EE48E0531ull, text);
	FL_UT_CHECK(scientificLength == FL_DOUBLE_STRING_MAX_LENGTH, "FlDoubleStringUtMaximumLength_ScientificNegativeExponent");

	// Negative doubles from 0.0001 upwards need 17 digits often, which gives
	// "-0.000" and 17 digits. Doubles from DBL_MIN upwards need 17 digits and
	// three exponent digits often.
	static const char fixedPrefix[] = "-0.000";
	static const char scientificPrefix[] = "-2.";
	size_t contractFailureCount = 0;
	int hasFixedPrefix;
	int hasScientificPrefix;
	size_t fixedMaximumLength = FlDoubleStringUtScanLengths(FlDoubleStringUtToBits(-1e-4), FL_DOUBLE_STRING_UT_MAX_LENGTH_SCAN_COUNT, sizeof(fixedPrefix) - 1, fixedPrefix, FL_DOUBLE_STRING_MAX_LENGTH - 1, &hasFixedPrefix, &contractFailureCount);
	size_t scientificMaximumLength = FlDoubleStringUtScanLengths(0x8010000000000000ull, FL_DOUBLE_STRING_UT_MAX_LENGTH_SCAN_COUNT, sizeof(scientificPrefix) - 1, scientificPrefix, FL_DOUBLE_STRING_MAX_LENGTH, &hasScientificPrefix, &contractFailureCount);
	FL_UT_CHECK(contractFailureCount == 0, "FlDoubleStringUtMaximumLength_Contract");
	FL_UT_CHECK(fixedMaximumLength == FL_DOUBLE_STRING_MAX_LENGTH - 1, "FlDoubleStringUtMaximumLength_Fixed");
	FL_UT_CHECK(hasFixedPrefix, "FlDoubleStringUtMaximumLength_FixedPrefix");
	FL_UT_CHECK(scientificMaximumLength == FL_DOUBLE_STRING_MAX_LENGTH, "FlDoubleStringUtMaximumLength_ScientificScan");
	FL_UT_CHECK(hasScientificPrefix, "FlDoubleStringUtMaximumLength_ScientificPrefix");
}

// Every power of two and the doubles next to it. A power of two is the only
// kind of double whose lower neighbour is closer than the upper one, and it
// is converted by a separate code path, so that path is verified for every
// exponent.
static void FlDoubleStringUtPowersOfTwo(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (uint64_t rawExponent = 1; rawExponent <= FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint64_t powerOfTwoBits = rawExponent << FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
		uint64_t signBit = (rawExponent & 1) ? FL_DOUBLE_STRING_UT_SIGN_BIT : 0;
		FlDoubleStringUtVerifyAndCount((powerOfTwoBits - 1) | signBit, 1, &verifiedCount, &failureCount);
		FlDoubleStringUtVerifyAndCount(powerOfTwoBits | signBit, 1, &verifiedCount, &failureCount);
		FlDoubleStringUtVerifyAndCount((powerOfTwoBits + 1) | signBit, 1, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount == FL_DOUBLE_STRING_UT_DOUBLES_PER_POWER_OF_TWO * FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT, "FlDoubleStringUtPowersOfTwo_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtPowersOfTwo");
}

// Subnormal doubles: every power of two with its neighbours, the smallest
// significands and the largest ones.
static void FlDoubleStringUtSubnormalNumbers(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (int bitIndex = 0; bitIndex < FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT; bitIndex++)
	{
		uint64_t powerOfTwo = 1ull << bitIndex;
		if (powerOfTwo > 1)
		{
			FlDoubleStringUtVerifyAndCount(powerOfTwo - 1, 1, &verifiedCount, &failureCount);
		}
		FlDoubleStringUtVerifyAndCount(powerOfTwo, 1, &verifiedCount, &failureCount);
		FlDoubleStringUtVerifyAndCount((powerOfTwo + 1) | FL_DOUBLE_STRING_UT_SIGN_BIT, 1, &verifiedCount, &failureCount);
	}
	for (uint64_t significand = 1; significand <= FL_DOUBLE_STRING_UT_SUBNORMAL_RANGE_COUNT; significand++)
	{
		FlDoubleStringUtVerifyAndCount(significand, 1, &verifiedCount, &failureCount);
	}
	for (uint64_t significand = FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK - FL_DOUBLE_STRING_UT_SUBNORMAL_RANGE_COUNT; significand <= FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK; significand++)
	{
		FlDoubleStringUtVerifyAndCount(significand, 1, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtSubnormalNumbers_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtSubnormalNumbers");
}

// Significands of the doubles next to the powers of two, of the powers of two
// themselves and of doubles in the middle of their binades.
static const uint64_t FlDoubleStringUtBoundarySignificands[] = {
	0x0000000000000ull, 0x0000000000001ull, 0x0000000000002ull, 0x0000000000003ull, 0x7FFFFFFFFFFFFull, 0x8000000000000ull, 0x8000000000001ull,
	0x5555555555555ull, 0xAAAAAAAAAAAAAull, 0xFFFFFFFFFFFFDull, 0xFFFFFFFFFFFFEull, 0xFFFFFFFFFFFFFull };

// All property checks for boundary significands and pseudo-random significands of every exponent.
static void FlDoubleStringUtRandomProperties(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint64_t rawExponent = 0; rawExponent <= FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint64_t exponentBits = rawExponent << FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
		for (size_t n = sizeof(FlDoubleStringUtBoundarySignificands) / sizeof(FlDoubleStringUtBoundarySignificands[0]), i = 0; i < n; i++)
		{
			FlDoubleStringUtVerifyAndCount(exponentBits | FlDoubleStringUtBoundarySignificands[i], 1, &verifiedCount, &failureCount);
		}
		for (size_t i = 0; i < FL_DOUBLE_STRING_UT_RANDOM_SIGNIFICANDS_PER_EXPONENT; i++)
		{
			uint64_t randomValue = FlDoubleStringUtNextRandom(&randomState);
			uint64_t bits = exponentBits | (randomValue & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_DOUBLE_STRING_UT_SIGN_BIT);
			FlDoubleStringUtVerifyAndCount(bits, 1, &verifiedCount, &failureCount);
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtRandomProperties_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtRandomProperties");
}

// The contract, the grammar and the round trip for bit patterns spread evenly
// over all doubles, including zeros, infinities and NaNs.
static void FlDoubleStringUtRoundTripSweep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint64_t bits = 0;
	do
	{
		FlDoubleStringUtVerifyAndCount(bits, 0, &verifiedCount, &failureCount);
		bits += FL_DOUBLE_STRING_UT_SWEEP_STRIDE;
	} while (bits >= FL_DOUBLE_STRING_UT_SWEEP_STRIDE);
	FL_UT_CHECK(verifiedCount == (size_t)(UINT64_MAX / FL_DOUBLE_STRING_UT_SWEEP_STRIDE) + 1, "FlDoubleStringUtRoundTripSweep_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtRoundTripSweep");
}

// The result must not depend on the floating-point rounding mode of the
// thread, because the conversion is done in integer arithmetic. Values whose
// conversion rounds in every direction are converted with several precisions
// in every rounding mode and must give the strings of the default mode. The
// rounding mode is restored at the end.
static void FlDoubleStringUtRoundingModes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint64_t sampleBits[] = {
		0x3FB999999999999Aull, 0xBFB999999999999Aull, 0x3FD3333333333334ull, 0x400921FB54442D18ull, 0x4340000000000001ull,
		0x44B52D02C7E14AF6ull, 0x7FEFFFFFFFFFFFFFull, 0x0010000000000000ull, 0x000FFFFFFFFFFFFFull, 0x0000000000000001ull,
		0x3E60000000000000ull, 0x4004000000000000ull, 0x400C000000000000ull, 0x3FC0000000000000ull, 0x430C6BF526340004ull,
		0x3FEFFFFFFFFFFFFFull, 0x3FF0000000000001ull, 0x4341C37937E07FFFull, 0x3F1A36E2EB1C432Eull, 0xC639DFE84177C3A3ull };
	static const int precisions[] = { 1, 2, 5, 15, 16, FL_DOUBLE_STRING_UNLIMITED_PRECISION };
	static const int roundingModes[] = { FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO, FE_TONEAREST };
	size_t sampleCount = sizeof(sampleBits) / sizeof(sampleBits[0]);
	size_t precisionCount = sizeof(precisions) / sizeof(precisions[0]);
	size_t modeCount = sizeof(roundingModes) / sizeof(roundingModes[0]);
	char expectedTexts[sizeof(sampleBits) / sizeof(sampleBits[0])][sizeof(precisions) / sizeof(precisions[0])][FL_DOUBLE_STRING_UT_TEXT_SIZE];
	for (size_t i = 0; i < sampleCount; i++)
	{
		for (size_t j = 0; j < precisionCount; j++)
		{
			(void)FlDoubleStringUtConvertWithPrecision(sampleBits[i], precisions[j], expectedTexts[i][j]);
		}
	}
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t modeFailureCount = 0;
	int originalMode = fegetround();
	for (size_t modeIndex = 0; modeIndex < modeCount; modeIndex++)
	{
		if (fesetround(roundingModes[modeIndex]) != 0)
		{
			modeFailureCount++;
			continue;
		}
		for (size_t i = 0; i < sampleCount; i++)
		{
			for (size_t j = 0; j < precisionCount; j++)
			{
				char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
				size_t length = FlDoubleStringUtConvertWithPrecision(sampleBits[i], precisions[j], text);
				verifiedCount++;
				if (length == 0 || strcmp(text, expectedTexts[i][j]) != 0)
				{
					failureCount++;
				}
			}
		}
	}
	if (fesetround(originalMode) != 0)
	{
		modeFailureCount++;
	}
	FL_UT_CHECK(modeFailureCount == 0, "FlDoubleStringUtRoundingModes_Mode");
	FL_UT_CHECK(fegetround() == originalMode, "FlDoubleStringUtRoundingModes_Restored");
	FL_UT_CHECK(verifiedCount == sampleCount * precisionCount * modeCount, "FlDoubleStringUtRoundingModes_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtRoundingModes");
}

// ---------------------------------------------------------------------------
// The precision parameter of FlDoubleToString
// ---------------------------------------------------------------------------

// The smallest valid precision.
#define FL_DOUBLE_STRING_UT_MIN_PRECISION 1
// A precision far above FL_DOUBLE_STRING_UNLIMITED_PRECISION.
#define FL_DOUBLE_STRING_UT_LARGE_PRECISION 100

// Results of the precision checks in addition to the results of FlDoubleStringUtVerify.
#define FL_DOUBLE_STRING_UT_RESULT_TOO_MANY_DIGITS 10
#define FL_DOUBLE_STRING_UT_RESULT_NOT_ROUNDED 11
#define FL_DOUBLE_STRING_UT_RESULT_NOT_UNLIMITED 12

// Number of pseudo-random significands verified for each exponent in the precision property test.
#define FL_DOUBLE_STRING_UT_PRECISION_RANDOM_SIGNIFICANDS_PER_EXPONENT 8
// Distance between the bit patterns verified in the precision sweep, a prime number.
#define FL_DOUBLE_STRING_UT_PRECISION_SWEEP_STRIDE 1125899906842597ull

typedef struct
{
	uint64_t bits;
	int precision;
	const char* expected;
} FlDoubleStringUtPrecisionSample;

// Rounds the exact decimal expansion to the given number of significant
// digits, which must be from one to FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT. The
// expansion is rounded to the nearest decimal and an expansion that is exactly
// halfway between two decimals is rounded to the one with the even last
// digit. The zeros at the end of the rounded decimal are removed.
static void FlDoubleStringUtRoundExactDecimal(_In_ const FlDoubleStringUtExactDecimal* exact, int precision, _Out_ FlDoubleStringUtDecimal* rounded)
{
	memset(rounded, 0, sizeof(*rounded));
	for (int i = 0; i < precision; i++)
	{
		rounded->digits[i] = FlDoubleStringUtGetExactDigit(exact, (size_t)i);
	}
	rounded->exponent = exact->exponent;
	char firstRemainingDigit = FlDoubleStringUtGetExactDigit(exact, (size_t)precision);
	int hasLaterNonzeroDigit = 0;
	for (size_t i = (size_t)precision + 1; i < exact->digitCount; i++)
	{
		if (exact->digits[i] != '0')
		{
			hasLaterNonzeroDigit = 1;
		}
	}
	int roundUp;
	if (firstRemainingDigit != '5')
	{
		roundUp = firstRemainingDigit > '5';
	}
	else if (hasLaterNonzeroDigit)
	{
		roundUp = 1;
	}
	else
	{
		roundUp = (rounded->digits[precision - 1] - '0') & 1;
	}
	if (roundUp)
	{
		FlDoubleStringUtIncrement(precision, rounded->digits, &rounded->exponent);
	}
	rounded->digitCount = precision;
	while (rounded->digitCount > 1 && rounded->digits[rounded->digitCount - 1] == '0')
	{
		rounded->digitCount--;
	}
}

// Verifies the string written for the double with the given bits with the
// given precision, which must be greater than zero. The exact decimal
// expansion must be that of the double when the double is finite and not
// zero. It is not used for other doubles.
//
// The string of a zero, an infinity or a NaN and the string of a double whose
// shortest string has at most precision significant digits must be the string
// written without a limit, which the other tests verify. Any other string
// must follow the grammar, have at most precision significant digits and be
// the exact decimal expansion rounded to precision digits. The grammar leaves
// only one way to write a decimal, so this determines the whole string.
// Returns FL_DOUBLE_STRING_UT_RESULT_OK or the result code of the first failed check.
static int FlDoubleStringUtVerifyPrecision(uint64_t bits, int precision, _In_ const FlDoubleStringUtExactDecimal* exact)
{
	char shortestText[FL_DOUBLE_STRING_UT_TEXT_SIZE];
	size_t shortestLength = FlDoubleStringUtConvert(bits, shortestText);
	char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
	size_t length = FlDoubleStringUtConvertWithPrecision(bits, precision, text);
	if (shortestLength == 0 || length == 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
	}
	int isSameAsShortest = length == shortestLength && memcmp(text, shortestText, length) == 0;
	if (FlDoubleStringUtIsSpecial(bits))
	{
		return isSameAsShortest ? FL_DOUBLE_STRING_UT_RESULT_OK : FL_DOUBLE_STRING_UT_RESULT_SPECIAL;
	}

	FlDoubleStringUtDecimal shortestDecimal;
	FlDoubleStringUtDecimal decimal;
	if (!FlDoubleStringUtParse(shortestLength, shortestText, &shortestDecimal) || !FlDoubleStringUtParse(length, text, &decimal))
	{
		return FL_DOUBLE_STRING_UT_RESULT_GRAMMAR;
	}
	if (decimal.isNegative != (int)(bits >> FL_DOUBLE_STRING_UT_SIGN_SHIFT))
	{
		return FL_DOUBLE_STRING_UT_RESULT_SIGN;
	}
	if (precision >= shortestDecimal.digitCount)
	{
		return isSameAsShortest ? FL_DOUBLE_STRING_UT_RESULT_OK : FL_DOUBLE_STRING_UT_RESULT_NOT_UNLIMITED;
	}
	if (decimal.digitCount > precision)
	{
		return FL_DOUBLE_STRING_UT_RESULT_TOO_MANY_DIGITS;
	}
	FlDoubleStringUtDecimal rounded;
	FlDoubleStringUtRoundExactDecimal(exact, precision, &rounded);
	if (decimal.digitCount != rounded.digitCount || !FlDoubleStringUtDecimalEquals(&decimal, rounded.digits, rounded.exponent))
	{
		return FL_DOUBLE_STRING_UT_RESULT_NOT_ROUNDED;
	}
	return FL_DOUBLE_STRING_UT_RESULT_OK;
}

// Verifies the strings written for the double with the given bits with every
// precision from firstPrecision to lastPrecision and prints a diagnostic line
// for the first few failures.
static void FlDoubleStringUtVerifyPrecisionRange(uint64_t bits, int firstPrecision, int lastPrecision, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	FlDoubleStringUtExactDecimal exact;
	memset(&exact, 0, sizeof(exact));
	int hasExpansion = FlDoubleStringUtIsSpecial(bits) || FlDoubleStringUtGetExactDecimal(bits, &exact);
	for (int precision = firstPrecision; precision <= lastPrecision; precision++)
	{
		int result = hasExpansion ? FlDoubleStringUtVerifyPrecision(bits, precision, &exact) : FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
		(*verifiedCount)++;
		if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
		{
			if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
			{
				char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
				(void)FlDoubleStringUtConvertWithPrecision(bits, precision, text);
				printf("  double bits 0x%016llX precision %d failed check %d, string \"%s\"\n", (unsigned long long)bits, precision, result, text);
			}
			(*failureCount)++;
		}
	}
}

// Checks that every sample is written as its expected string and that the
// string passes the precision checks.
static void FlDoubleStringUtCheckPrecisionSamples(_Inout_ size_t* testCount, _Inout_ size_t* failCount, size_t sampleCount, _In_reads_(sampleCount) const FlDoubleStringUtPrecisionSample* samples, _In_z_ const char* testName)
{
	for (size_t i = 0; i < sampleCount; i++)
	{
		char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		size_t length = FlDoubleStringUtConvertWithPrecision(samples[i].bits, samples[i].precision, text);
		int isExpected = length == strlen(samples[i].expected) && memcmp(text, samples[i].expected, length) == 0;
		if (!isExpected)
		{
			printf("  double bits 0x%016llX precision %d: string \"%s\", expected \"%s\"\n", (unsigned long long)samples[i].bits, samples[i].precision, text, samples[i].expected);
		}
		FL_UT_CHECK(isExpected, testName);
		size_t verifiedCount = 0;
		size_t failureCount = 0;
		FlDoubleStringUtVerifyPrecisionRange(samples[i].bits, samples[i].precision, samples[i].precision, &verifiedCount, &failureCount);
		FL_UT_CHECK(verifiedCount == 1 && failureCount == 0, testName);
	}
}

// Well known values with every precision: the digits are rounded and not cut,
// zeros fill the places before the decimal point in fixed notation and a
// precision above the number of digits of the shortest string changes nothing.
static void FlDoubleStringUtPrecisionKnownValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtPrecisionSample samples[] = {
		// Pi, shortest string 3.141592653589793.
		{ 0x400921FB54442D18ull, 1, "3" },
		{ 0x400921FB54442D18ull, 2, "3.1" },
		{ 0x400921FB54442D18ull, 3, "3.14" },
		{ 0x400921FB54442D18ull, 4, "3.142" },
		{ 0x400921FB54442D18ull, 5, "3.1416" },
		{ 0x400921FB54442D18ull, 6, "3.14159" },
		{ 0x400921FB54442D18ull, 7, "3.141593" },
		{ 0x400921FB54442D18ull, 8, "3.1415927" },
		{ 0x400921FB54442D18ull, 9, "3.14159265" },
		{ 0x400921FB54442D18ull, 10, "3.141592654" },
		{ 0x400921FB54442D18ull, 11, "3.1415926536" },
		{ 0x400921FB54442D18ull, 12, "3.14159265359" },
		{ 0x400921FB54442D18ull, 13, "3.14159265359" },
		{ 0x400921FB54442D18ull, 14, "3.1415926535898" },
		{ 0x400921FB54442D18ull, 15, "3.14159265358979" },
		{ 0x400921FB54442D18ull, 16, "3.141592653589793" },
		{ 0x400921FB54442D18ull, 17, "3.141592653589793" },
		// DBL_MAX, shortest string 1.7976931348623157e+308.
		{ 0x7FEFFFFFFFFFFFFFull, 1, "2e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 2, "1.8e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 3, "1.8e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 4, "1.798e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 5, "1.7977e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 6, "1.79769e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 7, "1.797693e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 8, "1.7976931e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 9, "1.79769313e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 10, "1.797693135e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 11, "1.7976931349e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 12, "1.79769313486e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 13, "1.797693134862e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 14, "1.7976931348623e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 15, "1.79769313486232e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 16, "1.797693134862316e+308" },
		{ 0x7FEFFFFFFFFFFFFFull, 17, "1.7976931348623157e+308" },
		// 2^53, shortest string 9007199254740992. Zeros fill the integer part.
		{ 0x4340000000000000ull, 1, "9000000000000000" },
		{ 0x4340000000000000ull, 2, "9000000000000000" },
		{ 0x4340000000000000ull, 3, "9010000000000000" },
		{ 0x4340000000000000ull, 4, "9007000000000000" },
		{ 0x4340000000000000ull, 5, "9007200000000000" },
		{ 0x4340000000000000ull, 6, "9007200000000000" },
		{ 0x4340000000000000ull, 7, "9007199000000000" },
		{ 0x4340000000000000ull, 8, "9007199300000000" },
		{ 0x4340000000000000ull, 9, "9007199250000000" },
		{ 0x4340000000000000ull, 10, "9007199255000000" },
		{ 0x4340000000000000ull, 11, "9007199254700000" },
		{ 0x4340000000000000ull, 12, "9007199254740000" },
		{ 0x4340000000000000ull, 13, "9007199254741000" },
		{ 0x4340000000000000ull, 14, "9007199254741000" },
		{ 0x4340000000000000ull, 15, "9007199254740990" },
		{ 0x4340000000000000ull, 16, "9007199254740992" },
		{ 0x4340000000000000ull, 17, "9007199254740992" },
		// The largest subnormal double, shortest string 2.225073858507201e-308.
		{ 0x000FFFFFFFFFFFFFull, 1, "2e-308" },
		{ 0x000FFFFFFFFFFFFFull, 2, "2.2e-308" },
		{ 0x000FFFFFFFFFFFFFull, 3, "2.23e-308" },
		{ 0x000FFFFFFFFFFFFFull, 4, "2.225e-308" },
		{ 0x000FFFFFFFFFFFFFull, 5, "2.2251e-308" },
		{ 0x000FFFFFFFFFFFFFull, 6, "2.22507e-308" },
		{ 0x000FFFFFFFFFFFFFull, 7, "2.225074e-308" },
		{ 0x000FFFFFFFFFFFFFull, 8, "2.2250739e-308" },
		{ 0x000FFFFFFFFFFFFFull, 9, "2.22507386e-308" },
		{ 0x000FFFFFFFFFFFFFull, 10, "2.225073859e-308" },
		{ 0x000FFFFFFFFFFFFFull, 11, "2.2250738585e-308" },
		{ 0x000FFFFFFFFFFFFFull, 12, "2.22507385851e-308" },
		{ 0x000FFFFFFFFFFFFFull, 13, "2.225073858507e-308" },
		{ 0x000FFFFFFFFFFFFFull, 14, "2.2250738585072e-308" },
		{ 0x000FFFFFFFFFFFFFull, 15, "2.2250738585072e-308" },
		{ 0x000FFFFFFFFFFFFFull, 16, "2.225073858507201e-308" },
		{ 0x000FFFFFFFFFFFFFull, 17, "2.225073858507201e-308" },
		// 123456.7, the integer part is rounded with zeros filling its places.
		{ 0x40FE240B33333333ull, 1, "100000" },
		{ 0x40FE240B33333333ull, 2, "120000" },
		{ 0x40FE240B33333333ull, 3, "123000" },
		{ 0x40FE240B33333333ull, 4, "123500" },
		{ 0x40FE240B33333333ull, 5, "123460" },
		{ 0x40FE240B33333333ull, 6, "123457" },
		{ 0x40FE240B33333333ull, 7, "123456.7" },
		{ 0x40FE240B33333333ull, 8, "123456.7" },
		// 6.02214076e+23
		{ 0x44DFE185CA57C517ull, 1, "6e+23" },
		{ 0x44DFE185CA57C517ull, 2, "6e+23" },
		{ 0x44DFE185CA57C517ull, 3, "6.02e+23" },
		{ 0x44DFE185CA57C517ull, 4, "6.022e+23" },
		{ 0x44DFE185CA57C517ull, 5, "6.0221e+23" },
		{ 0x44DFE185CA57C517ull, 6, "6.02214e+23" },
		{ 0x44DFE185CA57C517ull, 7, "6.022141e+23" },
		{ 0x44DFE185CA57C517ull, 8, "6.0221408e+23" },
		{ 0x44DFE185CA57C517ull, 9, "6.02214076e+23" },
		// Shortest strings of one digit are not changed by any precision.
		{ 0x3FB999999999999Aull, 1, "0.1" },
		{ 0x3FB999999999999Aull, 16, "0.1" },
		{ 0x0000000000000001ull, 1, "5e-324" },
		{ 0x0000000000000001ull, 16, "5e-324" },
		{ 0x44B52D02C7E14AF6ull, 1, "1e+23" },
		{ 0x44B52D02C7E14AF6ull, 16, "1e+23" }
	};
	FlDoubleStringUtCheckPrecisionSamples(testCount, failCount, sizeof(samples) / sizeof(samples[0]), samples, "FlDoubleStringUtPrecisionKnownValues");
}

// Doubles whose exact value is exactly halfway between two decimals of
// precision digits. They are rounded to the decimal with the even last digit.
// The comment of each sample is the exact value.
static void FlDoubleStringUtPrecisionTies(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtPrecisionSample samples[] = {
		{ 0x4004000000000000ull, 1, "2" }, // 2.5
		{ 0x400C000000000000ull, 1, "4" }, // 3.5
		{ 0x3FF8000000000000ull, 1, "2" }, // 1.5
		{ 0x3FD0000000000000ull, 1, "0.2" }, // 0.25
		{ 0xBFE8000000000000ull, 1, "-0.8" }, // -0.75
		{ 0x4021000000000000ull, 1, "8" }, // 8.5
		{ 0x4023000000000000ull, 1, "10" }, // 9.5
		{ 0xC004000000000000ull, 1, "-2" }, // -2.5
		{ 0xC00C000000000000ull, 1, "-4" }, // -3.5
		{ 0x4177D78400000000ull, 1, "20000000" }, // 25000000
		{ 0x4180B07600000000ull, 1, "40000000" }, // 35000000
		{ 0x3FC0000000000000ull, 2, "0.12" }, // 0.125
		{ 0xBFC0000000000000ull, 2, "-0.12" }, // -0.125
		{ 0x3FD8000000000000ull, 2, "0.38" }, // 0.375
		{ 0x3FB0000000000000ull, 2, "0.062" }, // 0.0625
		{ 0x3FF4000000000000ull, 2, "1.2" }, // 1.25
		{ 0x4058E00000000000ull, 2, "100" }, // 99.5
		{ 0x4090680000000000ull, 2, "1000" }, // 1050
		{ 0x3FF2000000000000ull, 3, "1.12" }, // 1.125
		{ 0x3FC8000000000000ull, 3, "0.188" }, // 0.1875
		{ 0xBFB8000000000000ull, 3, "-0.0938" }, // -0.09375
		{ 0x3F80000000000000ull, 4, "0.007812" }, // 0.0078125
		{ 0x3FA8000000000000ull, 4, "0.04688" }, // 0.046875
		{ 0x3F70000000000000ull, 5, "0.0039062" }, // 0.00390625
		{ 0x3FA4000000000000ull, 5, "0.039062" }, // 0.0390625
		{ 0x3F50000000000000ull, 6, "0.000976562" }, // 0.0009765625
		{ 0x408F410000000000ull, 6, "1000.12" }, // 1000.125
		{ 0x3F40000000000000ull, 7, "0.0004882812" }, // 0.00048828125
		{ 0x412E848100000000ull, 7, "1000000" }, // 1000000.5
		{ 0x3F30000000000000ull, 8, "0.00024414062" }, // 0.000244140625
		{ 0xBF48000000000000ull, 8, "-0.00073242188" }, // -0.000732421875
		{ 0x3F10000000000000ull, 9, "6.10351562e-05" }, // 6.103515625e-05
		{ 0x3F38000000000000ull, 9, "0.000366210938" }, // 0.0003662109375
		{ 0x3F00000000000000ull, 10, "3.051757812e-05" }, // 3.0517578125e-05
		{ 0xBF18000000000000ull, 10, "-9.155273438e-05" }, // -9.1552734375e-05
		{ 0x3EE0000000000000ull, 11, "7.6293945312e-06" }, // 7.62939453125e-06
		{ 0x3F08000000000000ull, 11, "4.5776367188e-05" }, // 4.57763671875e-05
		{ 0x3ED0000000000000ull, 12, "3.81469726562e-06" }, // 3.814697265625e-06
		{ 0xBEF8000000000000ull, 12, "-2.28881835938e-05" }, // -2.288818359375e-05
		{ 0x3EB0000000000000ull, 13, "9.536743164062e-07" }, // 9.5367431640625e-07
		{ 0x3ED8000000000000ull, 13, "5.722045898438e-06" }, // 5.7220458984375e-06
		{ 0x3EA0000000000000ull, 14, "4.7683715820312e-07" }, // 4.76837158203125e-07
		{ 0xBEC8000000000000ull, 14, "-2.8610229492188e-06" }, // -2.86102294921875e-06
		{ 0x3E90000000000000ull, 15, "2.38418579101562e-07" }, // 2.384185791015625e-07
		{ 0xBEA8000000000000ull, 15, "-7.15255737304688e-07" }, // -7.152557373046875e-07
		{ 0x3E80000000000000ull, 16, "1.192092895507812e-07" }, // 1.1920928955078125e-07
		{ 0xBE98000000000000ull, 16, "-3.576278686523438e-07" }, // -3.5762786865234375e-07
		{ 0x430C6BF526340004ull, 16, "1000000000000000" }, // 1000000000000000.5
		{ 0x430C6BF52634000Cull, 16, "1000000000000002" }, // 1000000000000001.5
		{ 0x432FFFFFFFFFFFFFull, 16, "4503599627370496" }, // 4503599627370495.5
		{ 0x432FFFFFFFFFFFFDull, 16, "4503599627370494" } // 4503599627370494.5
	};
	FlDoubleStringUtCheckPrecisionSamples(testCount, failCount, sizeof(samples) / sizeof(samples[0]), samples, "FlDoubleStringUtPrecisionTies");
}

// Doubles whose shortest string is halfway between two decimals of precision
// digits while the exact value is not. The rounding must follow the exact
// value, which is on one side of the shortest string, and not the shortest
// string. The comment of each sample is the shortest string and whether the
// exact value is below or above it.
static void FlDoubleStringUtPrecisionHalfwayShortest(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtPrecisionSample samples[] = {
		// Values that look like ties when they are written in decimal.
		{ 0x3FD6666666666666ull, 1, "0.3" }, // 0.35 below
		{ 0x3FC3333333333333ull, 1, "0.1" }, // 0.15 below
		{ 0xBFC3333333333333ull, 1, "-0.1" }, // -0.15 below
		{ 0x3FE199999999999Aull, 1, "0.6" }, // 0.55 above
		{ 0x3FEB333333333333ull, 1, "0.8" }, // 0.85 below
		{ 0x4005666666666666ull, 3, "2.67" }, // 2.675 below
		{ 0x3FF0147AE147AE14ull, 3, "1" }, // 1.005 below
		{ 0x3E065575E0FF4A28ull, 1, "7e-10" }, // 6.5e-10 above
		{ 0x3F76872B020C49BAull, 1, "0.005" }, // 0.0055 below
		{ 0xD4DDB7B95D11BDABull, 1, "-7e+100" }, // -6.5e+100 above
		{ 0xC639DFE84177C3A3ull, 2, "-2.1e+30" }, // -2.05e+30 above
		{ 0x80003DAB0653CFDDull, 2, "-3.3e-310" }, // -3.35e-310 below
		{ 0x8000000000004205ull, 2, "-8.4e-320" }, // -8.35e-320 above
		{ 0x8000000000001035ull, 2, "-2e-320" }, // -2.05e-320 below
		{ 0xB9D50B020BAE3386ull, 2, "-4.2e-30" }, // -4.15e-30 above
		{ 0x69A1A2FCF61DBAFCull, 2, "6.7e+200" }, // 6.75e+200 below
		{ 0xBFEF26E978D4FDF4ull, 3, "-0.974" }, // -0.9735 above
		{ 0x8000534C43C544B6ull, 3, "-4.52e-310" }, // -4.525e-310 below
		{ 0x969D801E56C88BE4ull, 3, "-9.64e-200" }, // -9.635e-200 above
		{ 0x3E0B554AC075166Cull, 3, "7.95e-10" }, // 7.955e-10 below
		{ 0xBF68FB43D89CE4A8ull, 4, "-0.00305" }, // -0.0030495 above
		{ 0x3F0FC394BFC01EE9ull, 4, "6.058e-05" }, // 6.0585e-05 below
		{ 0x01B63240C4E300A8ull, 4, "2.072e-300" }, // 2.0715e-300 above
		{ 0x464693C35219AC1Cull, 4, "3.577e+30" }, // 3.5775e+30 below
		{ 0x4048128F5C28F5C3ull, 4, "48.15" }, // 48.145 above
		{ 0x3FE685F06F694467ull, 4, "0.7038" }, // 0.70385 below
		{ 0xE99387320DDEFEF9ull, 5, "-3.737e+200" }, // -3.73695e+200 above
		{ 0x168B73FA29072209ull, 5, "4.4831e-200" }, // 4.48315e-200 below
		{ 0x40B293D99999999Aull, 5, "4755.9" }, // 4755.85 above
		{ 0x3F7263878ED51A79ull, 5, "0.0044894" }, // 0.00448945 below
		{ 0x3E0EAD2A4058FDF3ull, 6, "8.92802e-10" }, // 8.928015e-10 above
		{ 0x39E2D00555D1D25Bull, 6, "7.42025e-30" }, // 7.420255e-30 below
		{ 0xC42DC200E21E230Eull, 6, "-2.74468e+20" }, // -2.744675e+20 above
		{ 0xC00813DAF8DF7A4Eull, 6, "-3.00969" }, // -3.009695 below
		{ 0x54C875B5E4D746F0ull, 7, "2.674987e+100" }, // 2.6749865e+100 above
		{ 0xE9A318304DDECD15ull, 7, "-7.307942e+200" }, // -7.3079425e+200 below
		{ 0xBF8320EDA523545Dull, 7, "-0.00934015" }, // -0.0093401495 above
		{ 0x4442010FE526BCD3ull, 7, "6.642358e+20" }, // 6.6423585e+20 below
		{ 0x463350E518DDECA6ull, 8, "1.5303709e+30" }, // 1.53037085e+30 above
		{ 0x8000752FBE1A3138ull, 8, "-6.3659327e-310" }, // -6.36593275e-310 below
		{ 0x7E6CD5CD8832D5C3ull, 8, "9.6553532e+300" }, // 9.65535315e+300 above
		{ 0xBF829D84CC074902ull, 8, "-0.0090895056" }, // -0.00908950565 below
		{ 0xC04CD427B8404DCEull, 9, "-57.6574622" }, // -57.65746215 above
		{ 0x7E58552AFD990612ull, 9, "4.07385684e+300" }, // 4.073856845e+300 below
		{ 0x46551A02772FCE09ull, 9, "6.68736402e+30" }, // 6.687364015e+30 above
		{ 0x3FDAF833DA66D815ull, 9, "0.421399081" }, // 0.4213990815 below
		{ 0xBE09A7E3187D2A22ull, 10, "-7.466823141e-10" }, // -7.4668231405e-10 above
		{ 0x81B316CDF548748Cull, 10, "-1.781514403e-300" }, // -1.7815144035e-300 below
		{ 0xD4E64E2B8F5DE867ull, 10, "-9.757479542e+100" }, // -9.7574795415e+100 above
		{ 0x3E015F4FDBE4BB9Cull, 10, "5.056008318e-10" }, // 5.0560083185e-10 below
		{ 0xBF81D6F93C745E8Eull, 11, "-0.0087108108115" }, // -0.00871081081145 above
		{ 0xC652A1C6501F0EA0ull, 11, "-5.90469503e+30" }, // -5.90469503005e+30 below
		{ 0xFE6831C2EF8A9A15ull, 11, "-8.1014022503e+300" }, // -8.10140225025e+300 above
		{ 0x54DFF2D917E9773Full, 11, "6.9879653367e+100" }, // 6.98796533675e+100 below
		{ 0xC6557D93BE53F786ull, 12, "-6.81062259969e+30" }, // -6.810622599685e+30 above
		{ 0x8000B38914C7D297ull, 12, "-9.75292207995e-310" }, // -9.752922079955e-310 below
		{ 0x01AD2876636DE5A2ull, 12, "1.36060766419e-300" }, // 1.360607664185e-300 above
		{ 0x7E64446A5FA23D99ull, 12, "6.78641588039e+300" }, // 6.786415880395e+300 below
		{ 0xB9E36AD9B1FA520Full, 13, "-7.658807664366e-30" }, // -7.6588076643655e-30 above
		{ 0xD4E1C288A0332F9Full, 13, "-7.76906962379e+100" }, // -7.7690696237905e+100 below
		{ 0xC01E9DD03CD5F7D1ull, 13, "-7.654114676056" }, // -7.6541146760555 above
		{ 0xBF840CB76A7322E6ull, 13, "-0.009789879737938" }, // -0.0097898797379385 below
		{ 0xC65C0C76E9CA0979ull, 14, "-8.8889845112092e+30" }, // -8.88898451120915e+30 above
		{ 0x01D977BCA37529E5ull, 14, "9.5072394096981e-300" }, // 9.50723940969815e-300 below
		{ 0x69A80B1B5E0271F8ull, 14, "9.2020112559527e+200" }, // 9.20201125595265e+200 above
		{ 0x4231CDD021E21F5Cull, 14, "76467413474.122" }, // 76467413474.1225 below
		{ 0x3E02FF76D8A4E804ull, 15, "5.52911870184701e-10" }, // 5.529118701847005e-10 above
		{ 0xC04BCE6A9F20A122ull, 15, "-55.6126288327525" }, // -55.61262883275255 below
		{ 0xC02EDD34E7AFC3A7ull, 15, "-15.4320442583138" }, // -15.43204425831375 above
		{ 0xFE5E14FA47C8C9CCull, 15, "-5.03641592048753e+300" }, // -5.036415920487535e+300 below
		{ 0xBF06F69F89A68C49ull, 16, "-4.379915590681982e-05" }, // -4.3799155906819815e-05 above
		{ 0xC6494953026FC8C7ull, 16, "-4.006793641846767e+30" }, // -4.0067936418467675e+30 below
		{ 0x4095287EBDD0735Cull, 16, "1354.12377095894" }, // 1354.1237709589395 above
		{ 0x3EEEF3B355FC26B2ull, 16, "1.475904235760951e-05" }, // 1.4759042357609515e-05 below
		{ 0xC20DDA52D8181C31ull, 16, "-16027114243.01377" }, // -16027114243.013765 above
		{ 0x01CE73E7929CCB49ull, 16, "5.684089155200643e-300" } // 5.6840891552006435e-300 below
	};
	FlDoubleStringUtCheckPrecisionSamples(testCount, failCount, sizeof(samples) / sizeof(samples[0]), samples, "FlDoubleStringUtPrecisionHalfwayShortest");
}

// Rounding up to the next power of ten, which can change the notation, and
// the removal of the zeros that rounding leaves at the end. The comment of
// each group is the shortest string of the double.
static void FlDoubleStringUtPrecisionCarry(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtPrecisionSample samples[] = {
		// 9.999999999999998
		{ 0x4023FFFFFFFFFFFFull, 1, "10" },
		{ 0x4023FFFFFFFFFFFFull, 15, "10" },
		{ 0x4023FFFFFFFFFFFFull, 16, "9.999999999999998" },
		// 99999.99999999999
		{ 0x40F869FFFFFFFFFFull, 1, "100000" },
		{ 0x40F869FFFFFFFFFFull, 10, "100000" },
		{ 0x40F869FFFFFFFFFFull, 15, "100000" },
		{ 0x40F869FFFFFFFFFFull, 16, "99999.99999999999" },
		// 999999999999999.9 is rounded up to sixteen digits before the decimal point.
		{ 0x430C6BF52633FFFFull, 1, "1000000000000000" },
		{ 0x430C6BF52633FFFFull, 15, "1000000000000000" },
		{ 0x430C6BF52633FFFFull, 16, "999999999999999.9" },
		// 9999999999999998 is rounded up from fixed notation to scientific notation.
		{ 0x4341C37937E07FFFull, 1, "1e+16" },
		{ 0x4341C37937E07FFFull, 15, "1e+16" },
		{ 0x4341C37937E07FFFull, 16, "9999999999999998" },
		// 9.999999999999999e-05 is rounded up from scientific notation to fixed notation.
		{ 0x3F1A36E2EB1C432Cull, 1, "0.0001" },
		{ 0x3F1A36E2EB1C432Cull, 15, "0.0001" },
		{ 0x3F1A36E2EB1C432Cull, 16, "9.999999999999999e-05" },
		// 0.9999999999999999 and 1.0000000000000002
		{ 0x3FEFFFFFFFFFFFFFull, 1, "1" },
		{ 0x3FEFFFFFFFFFFFFFull, 15, "1" },
		{ 0x3FEFFFFFFFFFFFFFull, 16, "0.9999999999999999" },
		{ 0x3FF0000000000001ull, 1, "1" },
		{ 0x3FF0000000000001ull, 16, "1" },
		{ 0x3FF0000000000001ull, 17, "1.0000000000000002" },
		// -9.999999999999999e-300: the exponent of scientific notation is incremented.
		{ 0x81DAC9A7B3B7302Eull, 1, "-1e-299" },
		{ 0x81DAC9A7B3B7302Eull, 15, "-1e-299" },
		{ 0x81DAC9A7B3B7302Eull, 16, "-9.999999999999999e-300" },
		// 9.9e-322 is a subnormal double that is rounded up to 1e-321.
		{ 0x00000000000000C8ull, 1, "1e-321" },
		{ 0x00000000000000C8ull, 2, "9.9e-322" }
	};
	FlDoubleStringUtCheckPrecisionSamples(testCount, failCount, sizeof(samples) / sizeof(samples[0]), samples, "FlDoubleStringUtPrecisionCarry");
}

// A precision of FL_DOUBLE_STRING_UNLIMITED_PRECISION or more sets no limit:
// the strings written with such precisions are the same as the string of the
// other tests, for bit patterns spread evenly over all doubles.
static void FlDoubleStringUtPrecisionUnlimited(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const int precisions[] = { FL_DOUBLE_STRING_UNLIMITED_PRECISION + 1, FL_DOUBLE_STRING_UT_LARGE_PRECISION, INT_MAX };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint64_t bits = 0;
	do
	{
		char shortestText[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		size_t shortestLength = FlDoubleStringUtConvert(bits, shortestText);
		for (size_t n = sizeof(precisions) / sizeof(precisions[0]), i = 0; i < n; i++)
		{
			char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
			size_t length = FlDoubleStringUtConvertWithPrecision(bits, precisions[i], text);
			verifiedCount++;
			if (length == 0 || length != shortestLength || memcmp(text, shortestText, length) != 0)
			{
				if (failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
				{
					printf("  double bits 0x%016llX precision %d: string \"%s\", expected \"%s\"\n", (unsigned long long)bits, precisions[i], text, shortestText);
				}
				failureCount++;
			}
		}
		bits += FL_DOUBLE_STRING_UT_SWEEP_STRIDE;
	} while (bits >= FL_DOUBLE_STRING_UT_SWEEP_STRIDE);
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtPrecisionUnlimited_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtPrecisionUnlimited");
}

// The precision has no effect on zeros, infinities and NaNs.
static void FlDoubleStringUtPrecisionSpecialValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtKnownBits specialBits[] = {
		{ 0x0000000000000000ull, "0" },
		{ 0x8000000000000000ull, "-0" },
		{ 0x7FF0000000000000ull, "inf" },
		{ 0xFFF0000000000000ull, "-inf" },
		{ 0x7FF8000000000000ull, "nan" },
		{ 0xFFF8000000000000ull, "nan" },
		{ 0x7FF0000000000001ull, "nan" },
		{ 0xFFFFFFFFFFFFFFFFull, "nan" }
	};
	static const int precisions[] = { 1, 2, 3, 8, 15, 16, FL_DOUBLE_STRING_UNLIMITED_PRECISION, FL_DOUBLE_STRING_UT_LARGE_PRECISION, INT_MAX };
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		for (size_t precisionCount = sizeof(precisions) / sizeof(precisions[0]), precisionIndex = 0; precisionIndex < precisionCount; precisionIndex++)
		{
			char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
			size_t length = FlDoubleStringUtConvertWithPrecision(specialBits[i].bits, precisions[precisionIndex], text);
			int isExpected = length == strlen(specialBits[i].expected) && memcmp(text, specialBits[i].expected, length) == 0;
			if (!isExpected)
			{
				printf("  double bits 0x%016llX precision %d: string \"%s\", expected \"%s\"\n", (unsigned long long)specialBits[i].bits, precisions[precisionIndex], text, specialBits[i].expected);
			}
			FL_UT_CHECK(isExpected, "FlDoubleStringUtPrecisionSpecialValues");
		}
	}
}

// The precision checks with every precision for boundary significands and
// pseudo-random significands of every exponent, which includes every power
// of two with its neighbours and subnormal doubles, and for the smallest
// subnormal doubles.
static void FlDoubleStringUtPrecisionProperties(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint64_t rawExponent = 0; rawExponent <= FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint64_t exponentBits = rawExponent << FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
		for (size_t n = sizeof(FlDoubleStringUtBoundarySignificands) / sizeof(FlDoubleStringUtBoundarySignificands[0]), i = 0; i < n; i++)
		{
			FlDoubleStringUtVerifyPrecisionRange(exponentBits | FlDoubleStringUtBoundarySignificands[i], FL_DOUBLE_STRING_UT_MIN_PRECISION, FL_DOUBLE_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
		}
		for (size_t i = 0; i < FL_DOUBLE_STRING_UT_PRECISION_RANDOM_SIGNIFICANDS_PER_EXPONENT; i++)
		{
			uint64_t randomValue = FlDoubleStringUtNextRandom(&randomState);
			uint64_t bits = exponentBits | (randomValue & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_DOUBLE_STRING_UT_SIGN_BIT);
			FlDoubleStringUtVerifyPrecisionRange(bits, FL_DOUBLE_STRING_UT_MIN_PRECISION, FL_DOUBLE_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
		}
	}
	for (uint64_t significand = 1; significand <= FL_DOUBLE_STRING_UT_SUBNORMAL_RANGE_COUNT; significand++)
	{
		FlDoubleStringUtVerifyPrecisionRange(significand, FL_DOUBLE_STRING_UT_MIN_PRECISION, FL_DOUBLE_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtPrecisionProperties_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtPrecisionProperties");
}

// The precision checks with every precision for runs of consecutive doubles
// in the ranges where many doubles need 17 digits, which are the doubles
// that a precision of 16 shortens.
static void FlDoubleStringUtPrecisionSeventeenDigitRanges(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint64_t rangeFirstBits[] = {
		FL_DOUBLE_STRING_UT_ONE_TEN_THOUSANDTH_BITS, FL_DOUBLE_STRING_UT_ONE_THOUSAND_BITS, FL_DOUBLE_STRING_UT_TEN_TO_POWER_16_BITS,
		FL_DOUBLE_STRING_UT_TEN_TO_POWER_16_BITS | FL_DOUBLE_STRING_UT_SIGN_BIT };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (size_t n = sizeof(rangeFirstBits) / sizeof(rangeFirstBits[0]), i = 0; i < n; i++)
	{
		for (uint32_t offset = 0; offset < FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGE_COUNT; offset++)
		{
			FlDoubleStringUtVerifyPrecisionRange(rangeFirstBits[i] + offset, FL_DOUBLE_STRING_UT_MIN_PRECISION, FL_DOUBLE_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
		}
	}
	FL_UT_CHECK(verifiedCount == FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGES * (size_t)FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGE_COUNT * FL_DOUBLE_STRING_UNLIMITED_PRECISION, "FlDoubleStringUtPrecisionSeventeenDigitRanges_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtPrecisionSeventeenDigitRanges");
}

// The precision checks with every precision for bit patterns spread evenly
// over all doubles, including zeros, infinities and NaNs.
static void FlDoubleStringUtPrecisionSweep(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint64_t bits = 0;
	do
	{
		FlDoubleStringUtVerifyPrecisionRange(bits, FL_DOUBLE_STRING_UT_MIN_PRECISION, FL_DOUBLE_STRING_UNLIMITED_PRECISION, &verifiedCount, &failureCount);
		bits += FL_DOUBLE_STRING_UT_PRECISION_SWEEP_STRIDE;
	} while (bits >= FL_DOUBLE_STRING_UT_PRECISION_SWEEP_STRIDE);
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtPrecisionSweep_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtPrecisionSweep");
}

// ---------------------------------------------------------------------------
// The decimal precision of double that the C standard requires
// ---------------------------------------------------------------------------

// The C standard (ISO/IEC 9899, 5.2.4.2.2) describes the decimal precision of
// double with two numbers of <float.h>. DBL_DIG is the number of significant
// digits of a decimal that survives a conversion to double and back to the
// same number of digits. DBL_DECIMAL_DIG, which the C11 standard added, is
// the number of significant digits of a decimal that every double survives a
// conversion to and back. C99 defines DECIMAL_DIG, the same number for the
// widest floating type, which is not less than that of double.

// The radix and the number of significand digits of the IEEE 754 binary64
// format, which FlDoubleToString converts.
#define FL_DOUBLE_STRING_UT_BINARY_RADIX 2
#define FL_DOUBLE_STRING_UT_SIGNIFICAND_DIGIT_COUNT (FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT + 1)

// Every decimal of at most this many significant digits is verified for each decimal exponent.
#define FL_DOUBLE_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT 2
// Number of the smallest and of the largest significands of DBL_DIG digits verified for each decimal exponent.
#define FL_DOUBLE_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT 20u
// Number of pseudo-random significands of DBL_DIG digits verified for each decimal exponent.
#define FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_SIGNIFICAND_COUNT 100u
// Distances between the bit patterns verified in the tests that start from
// doubles. Both are prime numbers.
#define FL_DOUBLE_STRING_UT_C_STANDARD_DECIMAL_SWEEP_STRIDE 4503599627370449ull
#define FL_DOUBLE_STRING_UT_C_STANDARD_ROUND_TRIP_SWEEP_STRIDE 4503599627370449ull
// Decimals of 16 significant digits, one more than DBL_DIG, from
// 9.300000000000000e+18 upwards. They are 1000 apart and the doubles between
// them are 2048 apart, so some doubles are the nearest double of two of these
// decimals, of which only one can survive a conversion to double and back.
#define FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_SIGNIFICAND 9300000000000000ull
#define FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_EXPONENT 18
#define FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_STEP 1000ull
#define FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_COUNT 1000u
// Number of pseudo-random integers of at most DBL_MANT_DIG bits verified.
#define FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_INTEGER_COUNT 10000u
// The largest number of decimal digits of a 64-bit unsigned integer.
#define FL_DOUBLE_STRING_UT_UINT64_MAX_DIGIT_COUNT 20

// Results of the checks of the precision that the C standard requires, in
// addition to the results above: a decimal did not survive a conversion to
// double and back, a decimal is outside the range of normalized doubles and
// was not verified, a string with fewer digits than the shortest string
// converted back to the double, strtod did not give the double nearest to a
// decimal, which is a failure of the test data, and an integer was not
// written exactly.
#define FL_DOUBLE_STRING_UT_RESULT_NOT_PRESERVED 13
#define FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE 14
#define FL_DOUBLE_STRING_UT_RESULT_NOT_LIMITED 15
#define FL_DOUBLE_STRING_UT_RESULT_NOT_NEAREST 16
#define FL_DOUBLE_STRING_UT_RESULT_NOT_INTEGER 17

typedef struct
{
	uint64_t significand;
	int exponent;
	int expectedResult;
} FlDoubleStringUtCStandardDecimalSample;

// The significands of the doubles next to the powers of two and of a double
// in the middle of a binade, for the tests that start from doubles.
static const uint64_t FlDoubleStringUtCStandardBoundarySignificands[] = {
	0x0000000000000ull, 0x0000000000001ull, 0x5555555555555ull, 0xFFFFFFFFFFFFFull };

// Returns 10^exponent. The exponent must be from 0 to 19.
static uint64_t FlDoubleStringUtGetPowerOfTen(int exponent)
{
	uint64_t power = 1;
	for (int i = 0; i < exponent; i++)
	{
		power *= FL_DOUBLE_STRING_UT_DECIMAL_BASE;
	}
	return power;
}

// Returns DBL_DIG as the C standard defines it for a double of
// p = FL_DOUBLE_STRING_UT_SIGNIFICAND_DIGIT_COUNT binary digits:
// floor((p - 1) * log10(2)), which is the largest q for which
// 10^q <= 2^(p - 1). It is computed with integers, so that no rounding is
// involved.
static int FlDoubleStringUtGetPreservedDigitCount(void)
{
	uint64_t powerOfTwo = 1ull << (FL_DOUBLE_STRING_UT_SIGNIFICAND_DIGIT_COUNT - 1);
	uint64_t powerOfTen = FL_DOUBLE_STRING_UT_DECIMAL_BASE;
	int digitCount = 0;
	while (powerOfTen <= powerOfTwo)
	{
		digitCount++;
		powerOfTen *= FL_DOUBLE_STRING_UT_DECIMAL_BASE;
	}
	return digitCount;
}

// Returns DBL_DECIMAL_DIG as the C11 standard defines it for a double of
// p = FL_DOUBLE_STRING_UT_SIGNIFICAND_DIGIT_COUNT binary digits:
// ceil(1 + p * log10(2)), which is the smallest n for which
// 10^(n - 1) > 2^p. It is computed with integers, so that no rounding is
// involved.
static int FlDoubleStringUtGetRoundTripDigitCount(void)
{
	uint64_t powerOfTwo = 1ull << FL_DOUBLE_STRING_UT_SIGNIFICAND_DIGIT_COUNT;
	uint64_t powerOfTen = 1;
	int digitCount = 1;
	while (powerOfTen <= powerOfTwo)
	{
		digitCount++;
		powerOfTen *= FL_DOUBLE_STRING_UT_DECIMAL_BASE;
	}
	return digitCount;
}

// Sets the decimal to the number with the given sign whose significant digits
// are the digits of the significand without the zeros at its end and whose
// first digit has the given decimal exponent. The significand must not be
// zero and must have at most FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT digits.
static void FlDoubleStringUtMakeDecimal(int isNegative, uint64_t significand, int exponent, _Out_ FlDoubleStringUtDecimal* decimal)
{
	memset(decimal, 0, sizeof(*decimal));
	decimal->isNegative = isNegative;
	decimal->exponent = exponent;
	// The digits from the last one to the first one.
	char reversedDigits[FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT];
	int reversedDigitCount = 0;
	for (uint64_t remainingDigits = significand; remainingDigits != 0 && reversedDigitCount < FL_DOUBLE_STRING_UT_MAX_DIGIT_COUNT; remainingDigits /= FL_DOUBLE_STRING_UT_DECIMAL_BASE)
	{
		reversedDigits[reversedDigitCount] = (char)('0' + remainingDigits % FL_DOUBLE_STRING_UT_DECIMAL_BASE);
		reversedDigitCount++;
	}
	int zeroCount = 0;
	while (zeroCount < reversedDigitCount && reversedDigits[zeroCount] == '0')
	{
		zeroCount++;
	}
	for (int i = reversedDigitCount - 1; i >= zeroCount; i--)
	{
		decimal->digits[decimal->digitCount] = reversedDigits[i];
		decimal->digitCount++;
	}
}

// Verifies that the decimal survives a conversion to double and back. strtod
// converts the decimal to a double, which is verified with the exact
// arithmetic to be the double nearest to the decimal, and FlDoubleToString
// must write that double as the same decimal with every precision from the
// number of digits of the decimal to FL_DOUBLE_STRING_UNLIMITED_PRECISION.
// For a decimal of at most DBL_DIG significant digits in the range of
// normalized doubles the C standard guarantees that the double rounded to the
// number of digits of the decimal is the decimal again. Then no other decimal
// of at most DBL_DIG digits converts to the same double, so the decimal is
// also the shortest string of the double, which FlDoubleToString writes with
// every greater precision.
//
// A decimal outside the range of normalized doubles is not verified. Whether
// it is in the range is decided with the double that strtod gives for it. The
// limits of the range are doubles, so rounding keeps the order of the decimal
// and a limit, unless the decimal is within half a unit in the last place of
// the double from the limit, which no decimal of at most DBL_DIG digits is.
//
// Returns FL_DOUBLE_STRING_UT_RESULT_OK, FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE
// or the result code of the first failed check.
static int FlDoubleStringUtVerifyDecimalPreserved(_In_ const FlDoubleStringUtDecimal* decimal)
{
	uint64_t bits = FlDoubleStringUtStrtodBits(decimal);
	double magnitude = FlDoubleStringUtFromBits(bits & ~FL_DOUBLE_STRING_UT_SIGN_BIT);
	if (magnitude < DBL_MIN || magnitude > DBL_MAX)
	{
		return FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE;
	}
	if ((int)(bits >> FL_DOUBLE_STRING_UT_SIGN_SHIFT) != decimal->isNegative)
	{
		return FL_DOUBLE_STRING_UT_RESULT_NOT_NEAREST;
	}
	int isNearest = FlDoubleStringUtDecimalConvertsTo(decimal, bits);
	if (isNearest < 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
	}
	if (!isNearest)
	{
		return FL_DOUBLE_STRING_UT_RESULT_NOT_NEAREST;
	}
	for (int precision = decimal->digitCount; precision <= FL_DOUBLE_STRING_UNLIMITED_PRECISION; precision++)
	{
		char writtenText[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		size_t writtenLength = FlDoubleStringUtConvertWithPrecision(bits, precision, writtenText);
		if (writtenLength == 0)
		{
			return FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
		}
		FlDoubleStringUtDecimal writtenDecimal;
		if (!FlDoubleStringUtParse(writtenLength, writtenText, &writtenDecimal))
		{
			return FL_DOUBLE_STRING_UT_RESULT_GRAMMAR;
		}
		if (writtenDecimal.isNegative != decimal->isNegative || writtenDecimal.digitCount != decimal->digitCount ||
			!FlDoubleStringUtDecimalEquals(&writtenDecimal, decimal->digits, decimal->exponent))
		{
			return FL_DOUBLE_STRING_UT_RESULT_NOT_PRESERVED;
		}
	}
	return FL_DOUBLE_STRING_UT_RESULT_OK;
}

// Verifies that the decimal survives a conversion to double and back, counts
// the decimal as verified, or as skipped when it is outside the range of
// normalized doubles, and prints a diagnostic line for the first few failures.
static void FlDoubleStringUtVerifyDecimalAndCount(_In_ const FlDoubleStringUtDecimal* decimal, _Inout_ size_t* verifiedCount, _Inout_ size_t* skippedCount, _Inout_ size_t* failureCount)
{
	int result = FlDoubleStringUtVerifyDecimalPreserved(decimal);
	if (result == FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE)
	{
		(*skippedCount)++;
		return;
	}
	(*verifiedCount)++;
	if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
		{
			char text[FL_DOUBLE_STRING_UT_DECIMAL_TEXT_SIZE];
			(void)FlDoubleStringUtWriteDecimal(decimal, text);
			printf("  decimal %s failed check %d\n", text, result);
		}
		(*failureCount)++;
	}
}

// Writes the double with the given bits with every precision from 1 to
// DBL_DIG and verifies that each string survives a conversion to double and
// back. A string outside the range of normalized doubles is counted as
// skipped. Zeros, infinities and NaNs have no digits, so they are not verified.
static void FlDoubleStringUtVerifyLimitedPrecisionPreserved(uint64_t bits, _Inout_ size_t* verifiedCount, _Inout_ size_t* skippedCount, _Inout_ size_t* failureCount)
{
	if (FlDoubleStringUtIsSpecial(bits))
	{
		return;
	}
	for (int precision = FL_DOUBLE_STRING_UT_MIN_PRECISION; precision <= DBL_DIG; precision++)
	{
		char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		size_t length = FlDoubleStringUtConvertWithPrecision(bits, precision, text);
		int result = FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
		if (length != 0)
		{
			FlDoubleStringUtDecimal decimal;
			result = FlDoubleStringUtParse(length, text, &decimal) ? FlDoubleStringUtVerifyDecimalPreserved(&decimal) : FL_DOUBLE_STRING_UT_RESULT_GRAMMAR;
		}
		if (result == FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE)
		{
			(*skippedCount)++;
		}
		else
		{
			(*verifiedCount)++;
			if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
			{
				if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
				{
					printf("  double bits 0x%016llX precision %d failed check %d, string \"%s\"\n", (unsigned long long)bits, precision, result, text);
				}
				(*failureCount)++;
			}
		}
	}
}

// Decides whether the string written for the double with the given bits,
// which must not be a NaN, converts back to the same double. The string of a
// finite nonzero double is decided with the exact arithmetic. The string of a
// zero or an infinity is converted with strtod. Returns 1 when it converts
// back, 0 when it does not and -1 when the string could not be parsed or the
// exact arithmetic failed.
static int FlDoubleStringUtStringConvertsTo(size_t length, _In_reads_(length) const char* text, uint64_t bits)
{
	if (FlDoubleStringUtIsSpecial(bits))
	{
		return FlDoubleStringUtToBits(strtod(text, NULL)) == bits;
	}
	FlDoubleStringUtDecimal decimal;
	if (!FlDoubleStringUtParse(length, text, &decimal))
	{
		return -1;
	}
	if (decimal.isNegative != (int)(bits >> FL_DOUBLE_STRING_UT_SIGN_SHIFT))
	{
		return 0;
	}
	return FlDoubleStringUtDecimalConvertsTo(&decimal, bits);
}

// Verifies the round trip of the double with the given bits, which must not
// be a NaN. The string written with a precision from 1 to roundTripDigitCount
// must convert back to the double exactly when the precision is not less than
// the number of significant digits of the shortest string, which is one for
// zeros and infinities. The string written with DECIMAL_DIG must be the
// shortest string. Sets *isLostWithOneDigitLess to nonzero when the string
// written with roundTripDigitCount - 1 digits does not convert back. Returns
// FL_DOUBLE_STRING_UT_RESULT_OK or the result code of the first failed check.
static int FlDoubleStringUtVerifyRoundTripDigits(uint64_t bits, int roundTripDigitCount, _Out_ int* isLostWithOneDigitLess)
{
	*isLostWithOneDigitLess = 0;
	char shortestText[FL_DOUBLE_STRING_UT_TEXT_SIZE];
	size_t shortestLength = FlDoubleStringUtConvert(bits, shortestText);
	if (shortestLength == 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
	}
	int shortestDigitCount = 1;
	if (!FlDoubleStringUtIsSpecial(bits))
	{
		FlDoubleStringUtDecimal shortestDecimal;
		if (!FlDoubleStringUtParse(shortestLength, shortestText, &shortestDecimal))
		{
			return FL_DOUBLE_STRING_UT_RESULT_GRAMMAR;
		}
		shortestDigitCount = shortestDecimal.digitCount;
	}
	for (int precision = FL_DOUBLE_STRING_UT_MIN_PRECISION; precision <= roundTripDigitCount; precision++)
	{
		char limitedText[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		size_t limitedLength = FlDoubleStringUtConvertWithPrecision(bits, precision, limitedText);
		if (limitedLength == 0)
		{
			return FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
		}
		int convertsBack = FlDoubleStringUtStringConvertsTo(limitedLength, limitedText, bits);
		if (convertsBack < 0)
		{
			return FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
		}
		if (precision >= shortestDigitCount && !convertsBack)
		{
			return FL_DOUBLE_STRING_UT_RESULT_ROUND_TRIP;
		}
		if (precision < shortestDigitCount && convertsBack)
		{
			return FL_DOUBLE_STRING_UT_RESULT_NOT_LIMITED;
		}
		if (precision == roundTripDigitCount - 1 && !convertsBack)
		{
			*isLostWithOneDigitLess = 1;
		}
	}
	char decimalDigitText[FL_DOUBLE_STRING_UT_TEXT_SIZE];
	size_t decimalDigitLength = FlDoubleStringUtConvertWithPrecision(bits, DECIMAL_DIG, decimalDigitText);
	if (decimalDigitLength == 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
	}
	if (decimalDigitLength != shortestLength || memcmp(decimalDigitText, shortestText, shortestLength) != 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_NOT_UNLIMITED;
	}
	return FL_DOUBLE_STRING_UT_RESULT_OK;
}

// Verifies the round trip of the double with FlDoubleStringUtVerifyRoundTripDigits,
// counts the double, and the doubles that one digit less than roundTripDigitCount
// is not enough for, and prints a diagnostic line for the first few failures.
static void FlDoubleStringUtVerifyRoundTripDigitsAndCount(uint64_t bits, int roundTripDigitCount, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* lostWithOneDigitLessCount)
{
	int isLostWithOneDigitLess = 0;
	int result = FlDoubleStringUtVerifyRoundTripDigits(bits, roundTripDigitCount, &isLostWithOneDigitLess);
	(*verifiedCount)++;
	if (isLostWithOneDigitLess)
	{
		(*lostWithOneDigitLessCount)++;
	}
	if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
		{
			char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
			(void)FlDoubleStringUtConvert(bits, text);
			printf("  double bits 0x%016llX failed check %d, string \"%s\"\n", (unsigned long long)bits, result, text);
		}
		(*failureCount)++;
	}
}

// The digit counts of <float.h> that the following tests use are the ones
// that the C standard derives from the IEEE 754 binary64 format, and
// FL_DOUBLE_STRING_UNLIMITED_PRECISION is the number of digits that the
// standard requires for a round trip of every double. DECIMAL_DIG of C99,
// which is for the widest floating type, is not less than that.
static void FlDoubleStringUtCStandardDigitCounts(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	int preservedDigitCount = FlDoubleStringUtGetPreservedDigitCount();
	int roundTripDigitCount = FlDoubleStringUtGetRoundTripDigitCount();
	FL_UT_CHECK(FLT_RADIX == FL_DOUBLE_STRING_UT_BINARY_RADIX, "FlDoubleStringUtCStandardDigitCounts_Radix");
	FL_UT_CHECK(DBL_MANT_DIG == FL_DOUBLE_STRING_UT_SIGNIFICAND_DIGIT_COUNT, "FlDoubleStringUtCStandardDigitCounts_SignificandDigits");
	FL_UT_CHECK(DBL_DIG == preservedDigitCount, "FlDoubleStringUtCStandardDigitCounts_PreservedDigits");
#ifdef DBL_DECIMAL_DIG
	FL_UT_CHECK(DBL_DECIMAL_DIG == roundTripDigitCount, "FlDoubleStringUtCStandardDigitCounts_RoundTripDigits");
#endif // DBL_DECIMAL_DIG
	FL_UT_CHECK(DECIMAL_DIG >= roundTripDigitCount, "FlDoubleStringUtCStandardDigitCounts_WidestTypeDigits");
	FL_UT_CHECK(FL_DOUBLE_STRING_UNLIMITED_PRECISION == roundTripDigitCount, "FlDoubleStringUtCStandardDigitCounts_UnlimitedPrecision");
}

// DBL_DIG: a decimal of at most DBL_DIG significant digits in the range of
// normalized doubles survives a conversion to double and back. Verified for
// every decimal exponent from DBL_MIN_10_EXP - 1, whose decade contains
// DBL_MIN, to DBL_MAX_10_EXP, whose decade contains DBL_MAX, with every
// decimal of up to FL_DOUBLE_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT
// significant digits, with the smallest and the largest significands of
// DBL_DIG digits and with pseudo-random significands of DBL_DIG digits, in
// alternating signs. The decimals of the decades at the two ends that are
// outside the range are skipped. Decimals of DBL_DIG digits next to DBL_MIN
// and DBL_MAX verify where the range ends. Finally the check is shown to be
// able to fail: of decimals of one digit more than DBL_DIG, some do not survive.
static void FlDoubleStringUtCStandardDecimalDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Decimals of DBL_DIG digits next to DBL_MIN, 2.2250738585072014e-308,
	// and next to DBL_MAX, 1.7976931348623157e+308, and whether they are in the range.
	static const FlDoubleStringUtCStandardDecimalSample limitSamples[] = {
		{ 222507385850720ull, DBL_MIN_10_EXP - 1, FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE },
		{ 222507385850721ull, DBL_MIN_10_EXP - 1, FL_DOUBLE_STRING_UT_RESULT_OK },
		{ 222507385850722ull, DBL_MIN_10_EXP - 1, FL_DOUBLE_STRING_UT_RESULT_OK },
		{ 179769313486230ull, DBL_MAX_10_EXP, FL_DOUBLE_STRING_UT_RESULT_OK },
		{ 179769313486231ull, DBL_MAX_10_EXP, FL_DOUBLE_STRING_UT_RESULT_OK },
		{ 179769313486232ull, DBL_MAX_10_EXP, FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE }
	};
	uint64_t smallestShortSignificand = FlDoubleStringUtGetPowerOfTen(FL_DOUBLE_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT - 1);
	uint64_t largestShortSignificand = FlDoubleStringUtGetPowerOfTen(FL_DOUBLE_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT) - 1;
	uint64_t smallestSignificand = FlDoubleStringUtGetPowerOfTen(DBL_DIG - 1);
	uint64_t largestSignificand = FlDoubleStringUtGetPowerOfTen(DBL_DIG) - 1;
	size_t verifiedCount = 0;
	size_t skippedCount = 0;
	size_t failureCount = 0;
	uint64_t sampleIndex = 0;
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (int exponent = DBL_MIN_10_EXP - 1; exponent <= DBL_MAX_10_EXP; exponent++)
	{
		FlDoubleStringUtDecimal decimal;
		for (uint64_t significand = smallestShortSignificand; significand <= largestShortSignificand; significand++)
		{
			FlDoubleStringUtMakeDecimal((int)(sampleIndex & 1), significand, exponent, &decimal);
			FlDoubleStringUtVerifyDecimalAndCount(&decimal, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
		for (uint64_t offset = 0; offset < FL_DOUBLE_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT; offset++)
		{
			FlDoubleStringUtMakeDecimal((int)(sampleIndex & 1), smallestSignificand + offset, exponent, &decimal);
			FlDoubleStringUtVerifyDecimalAndCount(&decimal, &verifiedCount, &skippedCount, &failureCount);
			FlDoubleStringUtMakeDecimal((int)(sampleIndex & 1), largestSignificand - offset, exponent, &decimal);
			FlDoubleStringUtVerifyDecimalAndCount(&decimal, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
		for (uint32_t i = 0; i < FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_SIGNIFICAND_COUNT; i++)
		{
			uint64_t significand = smallestSignificand + FlDoubleStringUtNextRandom(&randomState) % (largestSignificand - smallestSignificand + 1);
			FlDoubleStringUtMakeDecimal((int)(sampleIndex & 1), significand, exponent, &decimal);
			FlDoubleStringUtVerifyDecimalAndCount(&decimal, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
	}
	// Only decimals of the decades at the two ends of the range can be outside it.
	size_t decimalsPerExponent = (size_t)(largestShortSignificand - smallestShortSignificand + 1) +
		2 * (size_t)FL_DOUBLE_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT + FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_SIGNIFICAND_COUNT;
	FL_UT_CHECK(verifiedCount != 0 && skippedCount < 2 * decimalsPerExponent, "FlDoubleStringUtCStandardDecimalDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtCStandardDecimalDigits");

	for (size_t n = sizeof(limitSamples) / sizeof(limitSamples[0]), i = 0; i < n; i++)
	{
		for (int isNegative = 0; isNegative <= 1; isNegative++)
		{
			FlDoubleStringUtDecimal decimal;
			FlDoubleStringUtMakeDecimal(isNegative, limitSamples[i].significand, limitSamples[i].exponent, &decimal);
			int result = FlDoubleStringUtVerifyDecimalPreserved(&decimal);
			if (result != limitSamples[i].expectedResult)
			{
				char text[FL_DOUBLE_STRING_UT_DECIMAL_TEXT_SIZE];
				(void)FlDoubleStringUtWriteDecimal(&decimal, text);
				printf("  decimal %s gave result %d, expected %d\n", text, result, limitSamples[i].expectedResult);
			}
			FL_UT_CHECK(result == limitSamples[i].expectedResult, "FlDoubleStringUtCStandardDecimalDigits_RangeLimits");
		}
	}

	// The decimals of up to DBL_DIG digits among the collision decimals must
	// survive and some of the ones with more digits must not.
	size_t notPreservedCount = 0;
	size_t collisionFailureCount = 0;
	for (uint64_t offset = 0; offset < FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_COUNT; offset++)
	{
		FlDoubleStringUtDecimal decimal;
		FlDoubleStringUtMakeDecimal(0, FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_SIGNIFICAND + offset, FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_EXPONENT, &decimal);
		int result = FlDoubleStringUtVerifyDecimalPreserved(&decimal);
		if (result == FL_DOUBLE_STRING_UT_RESULT_NOT_PRESERVED && decimal.digitCount > DBL_DIG)
		{
			notPreservedCount++;
		}
		else if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
		{
			collisionFailureCount++;
		}
	}
	FL_UT_CHECK(collisionFailureCount == 0, "FlDoubleStringUtCStandardDecimalDigits_Collisions");
	FL_UT_CHECK(notPreservedCount != 0, "FlDoubleStringUtCStandardDecimalDigits_Sensitivity");
}

// A string written with a precision of at most DBL_DIG has at most DBL_DIG
// significant digits, so by DBL_DIG it survives a conversion to double and
// back when it is in the range of normalized doubles: the double nearest to
// it is written as the same string with the same precision and with every
// greater precision. Unlike the decimals of FlDoubleStringUtCStandardDecimalDigits,
// which are the shortest strings of their doubles, these strings are mostly
// doubles rounded to fewer digits than their shortest strings have. Verified
// with every precision from 1 to DBL_DIG for bit patterns spread evenly over
// all doubles and for boundary and pseudo-random significands of every
// exponent of normal doubles.
static void FlDoubleStringUtCStandardLimitedPrecision(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t skippedCount = 0;
	size_t failureCount = 0;
	uint64_t sweepBits = 0;
	do
	{
		FlDoubleStringUtVerifyLimitedPrecisionPreserved(sweepBits, &verifiedCount, &skippedCount, &failureCount);
		sweepBits += FL_DOUBLE_STRING_UT_C_STANDARD_DECIMAL_SWEEP_STRIDE;
	} while (sweepBits >= FL_DOUBLE_STRING_UT_C_STANDARD_DECIMAL_SWEEP_STRIDE);
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint64_t rawExponent = 1; rawExponent <= FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint64_t exponentBits = rawExponent << FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
		uint64_t signBit = (rawExponent & 1) ? FL_DOUBLE_STRING_UT_SIGN_BIT : 0;
		for (size_t n = sizeof(FlDoubleStringUtCStandardBoundarySignificands) / sizeof(FlDoubleStringUtCStandardBoundarySignificands[0]), i = 0; i < n; i++)
		{
			FlDoubleStringUtVerifyLimitedPrecisionPreserved(exponentBits | FlDoubleStringUtCStandardBoundarySignificands[i] | signBit, &verifiedCount, &skippedCount, &failureCount);
		}
		uint64_t randomValue = FlDoubleStringUtNextRandom(&randomState);
		uint64_t bits = exponentBits | (randomValue & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_DOUBLE_STRING_UT_SIGN_BIT);
		FlDoubleStringUtVerifyLimitedPrecisionPreserved(bits, &verifiedCount, &skippedCount, &failureCount);
	}
	// Strings are outside the range only for subnormal doubles and for doubles next to the limits of the range.
	FL_UT_CHECK(verifiedCount != 0 && skippedCount < verifiedCount, "FlDoubleStringUtCStandardLimitedPrecision_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtCStandardLimitedPrecision");
}

// DBL_DECIMAL_DIG: every double survives a conversion to a decimal of
// DBL_DECIMAL_DIG significant digits and back. The number of digits is
// computed with the formula of the C11 standard, which added
// DBL_DECIMAL_DIG, and the strings written with that precision and with
// DECIMAL_DIG of C99 must convert back to the same double. More precisely,
// the string written with a precision p converts back to the double exactly
// when p is not less than the number of digits of the shortest string, so
// one digit less than DBL_DECIMAL_DIG is not enough for every double.
// Verified for zeros, infinities, the limits of the range, bit patterns
// spread evenly over all doubles and boundary and pseudo-random significands
// of every exponent.
static void FlDoubleStringUtCStandardRoundTripDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint64_t specialBits[] = {
		// Zeros and infinities.
		0x0000000000000000ull, 0x8000000000000000ull, 0x7FF0000000000000ull, 0xFFF0000000000000ull,
		// The smallest and the largest subnormal doubles, DBL_MIN and DBL_MAX.
		0x0000000000000001ull, 0x800FFFFFFFFFFFFFull, 0x0010000000000000ull, 0xFFEFFFFFFFFFFFFFull,
		// Doubles whose shortest strings have 17 digits: 1.0000000000000002 and -1.0000000000000002e+16.
		0x3FF0000000000001ull, 0xC341C37937E08001ull };
	int roundTripDigitCount = FlDoubleStringUtGetRoundTripDigitCount();
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t lostWithOneDigitLessCount = 0;
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		FlDoubleStringUtVerifyRoundTripDigitsAndCount(specialBits[i], roundTripDigitCount, &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
	}
	uint64_t sweepBits = 0;
	do
	{
		if ((sweepBits & FL_DOUBLE_STRING_UT_EXPONENT_MASK) != FL_DOUBLE_STRING_UT_EXPONENT_MASK || (sweepBits & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK) == 0)
		{
			FlDoubleStringUtVerifyRoundTripDigitsAndCount(sweepBits, roundTripDigitCount, &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
		}
		sweepBits += FL_DOUBLE_STRING_UT_C_STANDARD_ROUND_TRIP_SWEEP_STRIDE;
	} while (sweepBits >= FL_DOUBLE_STRING_UT_C_STANDARD_ROUND_TRIP_SWEEP_STRIDE);
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint64_t rawExponent = 0; rawExponent <= FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint64_t exponentBits = rawExponent << FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
		uint64_t signBit = (rawExponent & 1) ? FL_DOUBLE_STRING_UT_SIGN_BIT : 0;
		for (size_t n = sizeof(FlDoubleStringUtCStandardBoundarySignificands) / sizeof(FlDoubleStringUtCStandardBoundarySignificands[0]), i = 0; i < n; i++)
		{
			uint64_t bits = exponentBits | FlDoubleStringUtCStandardBoundarySignificands[i] | signBit;
			if (bits & ~FL_DOUBLE_STRING_UT_SIGN_BIT)
			{
				FlDoubleStringUtVerifyRoundTripDigitsAndCount(bits, roundTripDigitCount, &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
			}
		}
		uint64_t randomValue = FlDoubleStringUtNextRandom(&randomState);
		uint64_t bits = exponentBits | (randomValue & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_DOUBLE_STRING_UT_SIGN_BIT);
		FlDoubleStringUtVerifyRoundTripDigitsAndCount(bits, roundTripDigitCount, &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
	}
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtCStandardRoundTripDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtCStandardRoundTripDigits");
	// The digit count of the standard is the smallest that works: some doubles need all of it.
	FL_UT_CHECK(lostWithOneDigitLessCount != 0, "FlDoubleStringUtCStandardRoundTripDigits_OneDigitLess");
#ifdef DBL_DECIMAL_DIG
	size_t decimalDigitVerifiedCount = 0;
	size_t decimalDigitFailureCount = 0;
	size_t decimalDigitLostCount = 0;
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		FlDoubleStringUtVerifyRoundTripDigitsAndCount(specialBits[i], DBL_DECIMAL_DIG, &decimalDigitVerifiedCount, &decimalDigitFailureCount, &decimalDigitLostCount);
	}
	FL_UT_CHECK(decimalDigitFailureCount == 0, "FlDoubleStringUtCStandardRoundTripDigits_DecimalDig");
#endif // DBL_DECIMAL_DIG
}

// Writes the decimal digits of the integer to a null terminated string.
// Returns the length of the string.
static size_t FlDoubleStringUtWriteInteger(uint64_t integer, _Out_writes_z_(FL_DOUBLE_STRING_UT_UINT64_MAX_DIGIT_COUNT + 1) char* text)
{
	char reversedDigits[FL_DOUBLE_STRING_UT_UINT64_MAX_DIGIT_COUNT];
	size_t digitCount = 0;
	uint64_t remainingDigits = integer;
	do
	{
		reversedDigits[digitCount] = (char)('0' + remainingDigits % FL_DOUBLE_STRING_UT_DECIMAL_BASE);
		digitCount++;
		remainingDigits /= FL_DOUBLE_STRING_UT_DECIMAL_BASE;
	} while (remainingDigits != 0);
	for (size_t i = 0; i < digitCount; i++)
	{
		text[i] = reversedDigits[digitCount - 1 - i];
	}
	text[digitCount] = 0;
	return digitCount;
}

// Verifies that the integer, which must have at most DBL_MANT_DIG bits and
// is therefore a double, is written as its decimal digits with the given
// sign, without a limit on the number of digits and with a precision of the
// number of its digits. Returns FL_DOUBLE_STRING_UT_RESULT_OK or
// FL_DOUBLE_STRING_UT_RESULT_NOT_INTEGER.
static int FlDoubleStringUtVerifyInteger(uint64_t integer, int isNegative)
{
	char expected[FL_DOUBLE_STRING_UT_UINT64_MAX_DIGIT_COUNT + 2];
	size_t signLength = isNegative ? 1 : 0;
	expected[0] = '-';
	size_t digitCount = FlDoubleStringUtWriteInteger(integer, expected + signLength);
	double magnitude = (double)integer;
	uint64_t bits = FlDoubleStringUtToBits(isNegative ? -magnitude : magnitude);
	int precisions[] = { FL_DOUBLE_STRING_UNLIMITED_PRECISION, (int)digitCount };
	for (size_t n = sizeof(precisions) / sizeof(precisions[0]), i = 0; i < n; i++)
	{
		char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		size_t length = FlDoubleStringUtConvertWithPrecision(bits, precisions[i], text);
		if (length != signLength + digitCount || memcmp(text, expected, length) != 0)
		{
			return FL_DOUBLE_STRING_UT_RESULT_NOT_INTEGER;
		}
	}
	return FL_DOUBLE_STRING_UT_RESULT_OK;
}

// The limits of <float.h>: DBL_MAX, DBL_MIN, DBL_EPSILON and DBL_TRUE_MIN
// are the values of the binary64 format and are written as their shortest
// strings, 10^DBL_MIN_10_EXP and 10^DBL_MAX_10_EXP are normalized doubles
// written as powers of ten, and every integer of at most DBL_MANT_DIG bits
// is written exactly as its decimal digits, in fixed notation because it is
// less than 10^16. The integers are the powers of two up to 2^DBL_MANT_DIG
// with their neighbours and pseudo-random integers, in both signs.
static void FlDoubleStringUtCStandardLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_CHECK(FlDoubleStringUtToBits(DBL_MAX) == 0x7FEFFFFFFFFFFFFFull, "FlDoubleStringUtCStandardLimits_MaxBits");
	FL_UT_CHECK(FlDoubleStringUtToBits(DBL_MIN) == 0x0010000000000000ull, "FlDoubleStringUtCStandardLimits_MinBits");
	FL_UT_CHECK(FlDoubleStringUtToBits(DBL_EPSILON) == 0x3CB0000000000000ull, "FlDoubleStringUtCStandardLimits_EpsilonBits");
	FlDoubleStringUtCheckBits(testCount, failCount, FlDoubleStringUtToBits(DBL_MAX), "1.7976931348623157e+308", "FlDoubleStringUtCStandardLimits_Max");
	FlDoubleStringUtCheckBits(testCount, failCount, FlDoubleStringUtToBits(-DBL_MAX), "-1.7976931348623157e+308", "FlDoubleStringUtCStandardLimits_Max");
	FlDoubleStringUtCheckBits(testCount, failCount, FlDoubleStringUtToBits(DBL_MIN), "2.2250738585072014e-308", "FlDoubleStringUtCStandardLimits_Min");
	FlDoubleStringUtCheckBits(testCount, failCount, FlDoubleStringUtToBits(DBL_EPSILON), "2.220446049250313e-16", "FlDoubleStringUtCStandardLimits_Epsilon");
#ifdef DBL_TRUE_MIN
	FL_UT_CHECK(FlDoubleStringUtToBits(DBL_TRUE_MIN) == 0x0000000000000001ull, "FlDoubleStringUtCStandardLimits_TrueMinBits");
	FlDoubleStringUtCheckBits(testCount, failCount, FlDoubleStringUtToBits(DBL_TRUE_MIN), "5e-324", "FlDoubleStringUtCStandardLimits_TrueMin");
#endif // DBL_TRUE_MIN

	// The powers of ten at the limits of the decimal exponent range are normalized doubles.
	FlDoubleStringUtDecimal minimumPower;
	FlDoubleStringUtDecimal maximumPower;
	FlDoubleStringUtMakeDecimal(0, 1, DBL_MIN_10_EXP, &minimumPower);
	FlDoubleStringUtMakeDecimal(0, 1, DBL_MAX_10_EXP, &maximumPower);
	FL_UT_CHECK(FlDoubleStringUtVerifyDecimalPreserved(&minimumPower) == FL_DOUBLE_STRING_UT_RESULT_OK, "FlDoubleStringUtCStandardLimits_MinPowerOfTen");
	FL_UT_CHECK(FlDoubleStringUtVerifyDecimalPreserved(&maximumPower) == FL_DOUBLE_STRING_UT_RESULT_OK, "FlDoubleStringUtCStandardLimits_MaxPowerOfTen");
	FlDoubleStringUtCheckBits(testCount, failCount, FlDoubleStringUtStrtodBits(&minimumPower), "1e-307", "FlDoubleStringUtCStandardLimits_MinPowerOfTen");
	FlDoubleStringUtCheckBits(testCount, failCount, FlDoubleStringUtStrtodBits(&maximumPower), "1e+308", "FlDoubleStringUtCStandardLimits_MaxPowerOfTen");

	// Every integer of at most DBL_MANT_DIG bits is a double that is written exactly.
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (int bitCount = 0; bitCount <= DBL_MANT_DIG; bitCount++)
	{
		uint64_t powerOfTwo = 1ull << bitCount;
		uint64_t integers[] = { powerOfTwo - 1, powerOfTwo, powerOfTwo + 1 };
		for (size_t n = sizeof(integers) / sizeof(integers[0]), i = 0; i < n; i++)
		{
			if (integers[i] <= (1ull << DBL_MANT_DIG))
			{
				for (int isNegative = 0; isNegative <= 1; isNegative++)
				{
					int result = FlDoubleStringUtVerifyInteger(integers[i], isNegative);
					verifiedCount++;
					if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
					{
						if (failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
						{
							printf("  integer %s%llu was not written exactly\n", isNegative ? "-" : "", (unsigned long long)integers[i]);
						}
						failureCount++;
					}
				}
			}
		}
	}
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint32_t i = 0; i < FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_INTEGER_COUNT; i++)
	{
		// A pseudo-random number of bits, so that integers of every magnitude are verified.
		int bitCount = (int)(FlDoubleStringUtNextRandom(&randomState) % (DBL_MANT_DIG + 1));
		uint64_t randomValue = FlDoubleStringUtNextRandom(&randomState);
		uint64_t integer = randomValue & ((1ull << bitCount) - 1);
		int result = FlDoubleStringUtVerifyInteger(integer, (int)(randomValue >> FL_DOUBLE_STRING_UT_SIGN_SHIFT));
		verifiedCount++;
		if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
		{
			if (failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
			{
				printf("  integer %llu was not written exactly\n", (unsigned long long)integer);
			}
			failureCount++;
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtCStandardLimits_IntegerCount");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtCStandardLimits_Integers");
}

// ---------------------------------------------------------------------------
// FlStringToDouble
// ---------------------------------------------------------------------------

// The bits of the NaN that FlStringToDouble returns for a string that is not a number.
#define FL_DOUBLE_STRING_UT_NOT_A_NUMBER_BITS 0x7FF8000000000000ull
#define FL_DOUBLE_STRING_UT_INFINITY_BITS 0x7FF0000000000000ull
#define FL_DOUBLE_STRING_UT_MAX_FINITE_BITS 0x7FEFFFFFFFFFFFFFull
#define FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS 0x0010000000000000ull
// Returned by FlDoubleStringUtToDoubleBits when the result depended on the
// characters that follow the string. FlStringToDouble never returns these bits.
#define FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS 0xFFFFFFFFFFFFFFFFull

// Size of the buffers of the strings that the tests build. Strings that are
// shorter than this are also converted from guarded buffers. The longest
// strings built are the exact values of doubles printed in fixed notation
// with 1074 digits after the decimal point and the midpoints of doubles with
// up to 768 digits, a hundred more digits and up to 324 zeros.
#define FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE 1536
// Number of characters placed after a string in a guarded buffer and the number of different guards.
#define FL_DOUBLE_STRING_UT_GUARD_LENGTH 24
#define FL_DOUBLE_STRING_UT_GUARD_COUNT 3
// Number of characters of a string printed in a diagnostic line.
#define FL_DOUBLE_STRING_UT_PRINTED_LENGTH 100
// The exponent of a decimal scanned by the test saturates at this magnitude,
// which is far beyond the exponents of all doubles, so that the order of the
// decimal and every double is kept.
#define FL_DOUBLE_STRING_UT_SCAN_EXPONENT_LIMIT 1000000

// The notations that FlDoubleStringUtFormatDecimal writes.
#define FL_DOUBLE_STRING_UT_NOTATION_SCIENTIFIC 0
#define FL_DOUBLE_STRING_UT_NOTATION_FIXED 1
#define FL_DOUBLE_STRING_UT_NOTATION_INTEGER_MANTISSA 2
#define FL_DOUBLE_STRING_UT_NOTATION_SHIFTED 3
#define FL_DOUBLE_STRING_UT_NOTATION_COUNT 4
// The characters before the digits in the shifted notation, the number of
// them and the number of places they move the decimal point.
#define FL_DOUBLE_STRING_UT_SHIFTED_PREFIX "000.00"
#define FL_DOUBLE_STRING_UT_SHIFTED_PREFIX_LENGTH 6
#define FL_DOUBLE_STRING_UT_SHIFTED_PLACES 3
// Upper limit for the length of the exponent part that FlDoubleStringUtFormatDecimal writes.
#define FL_DOUBLE_STRING_UT_EXPONENT_PART_SIZE 16

// The variants of the digits of a midpoint that FlDoubleStringUtVerifyMidpoint converts.
#define FL_DOUBLE_STRING_UT_VARIANT_EXACT 0
#define FL_DOUBLE_STRING_UT_VARIANT_EXACT_WITH_ZEROS 1
#define FL_DOUBLE_STRING_UT_VARIANT_ABOVE_FAR 2
#define FL_DOUBLE_STRING_UT_VARIANT_ABOVE_NEAR 3
#define FL_DOUBLE_STRING_UT_VARIANT_BELOW 4
#define FL_DOUBLE_STRING_UT_VARIANT_COUNT 5
// Numbers of digits appended to the digits of a midpoint in the variants.
#define FL_DOUBLE_STRING_UT_VARIANT_ZERO_COUNT 50
#define FL_DOUBLE_STRING_UT_VARIANT_FAR_ZERO_COUNT 100
#define FL_DOUBLE_STRING_UT_VARIANT_NINE_COUNT 30
#define FL_DOUBLE_STRING_UT_VARIANT_DIGITS_SIZE 1024
// The least number of digits before the one that is appended right after the
// digits of a midpoint. A unit in the next digit is then at most 10^-17 of
// the midpoint, which is less than the distance between two doubles, which
// is more than 2^-53 of the midpoint.
#define FL_DOUBLE_STRING_UT_VARIANT_MIN_DIGIT_COUNT 17

// The raw exponents whose midpoints are verified: every
// FL_DOUBLE_STRING_UT_MIDPOINT_EXPONENT_STRIDE-th one, this many at each end
// of the range of finite doubles and the ones next to the exponents of 1 and
// of 2^52. The midpoint of a double with a small exponent has hundreds of
// digits, so verifying every exponent would make the test slow.
#define FL_DOUBLE_STRING_UT_MIDPOINT_EXPONENT_STRIDE 23u
#define FL_DOUBLE_STRING_UT_MIDPOINT_EDGE_EXPONENT_COUNT 3u
// The raw exponent of 1 and of the doubles from 2^52 to 2^53, which are the
// integers of that range, so that their midpoints end in .5.
#define FL_DOUBLE_STRING_UT_RAW_EXPONENT_OF_ONE 1023u
#define FL_DOUBLE_STRING_UT_RAW_EXPONENT_OF_INTEGERS 1075u
// Numbers of the doubles whose midpoints are verified.
#define FL_DOUBLE_STRING_UT_MIDPOINT_RANDOM_SIGNIFICANDS_PER_EXPONENT 2
#define FL_DOUBLE_STRING_UT_MIDPOINT_SUBNORMAL_COUNT 64u
#define FL_DOUBLE_STRING_UT_MIDPOINT_NORMAL_BOUNDARY_COUNT 32u

// Numbers of characters in the strings of the range limit and long input tests.
#define FL_DOUBLE_STRING_UT_RANGE_ZERO_COUNT 400
#define FL_DOUBLE_STRING_UT_LONG_DIGIT_COUNT 100000
// Number of characters around the long run of digits in the long input test.
#define FL_DOUBLE_STRING_UT_LONG_EXTRA_SIZE 32

// Every this many doubles of the round trip sweep, the strings written with
// every precision below FL_DOUBLE_STRING_UNLIMITED_PRECISION are verified too.
#define FL_DOUBLE_STRING_UT_LIMITED_ROUND_TRIP_INTERVAL 64u

// Distance between the bit patterns printed with printf in the printf round
// trip test, a prime number, so the sweep visits every exponent with varying
// significand bits.
#define FL_DOUBLE_STRING_UT_PRINTF_SWEEP_STRIDE 4503599627370449ull
// Number of digits after the first one that identifies every double in scientific notation.
#define FL_DOUBLE_STRING_UT_ROUND_TRIP_FRACTION_DIGIT_COUNT 16
// Numbers of digits after the decimal point that print every double exactly
// in scientific notation and in fixed notation.
#define FL_DOUBLE_STRING_UT_EXACT_FRACTION_DIGIT_COUNT (FL_DOUBLE_STRING_UT_EXACT_MAX_DIGIT_COUNT - 1)
#define FL_DOUBLE_STRING_UT_FIXED_FRACTION_DIGIT_COUNT 1074

// The random decimal strings: the number of them and the limits of their parts.
#define FL_DOUBLE_STRING_UT_RANDOM_DECIMAL_COUNT 50000u
#define FL_DOUBLE_STRING_UT_RANDOM_MAX_DIGIT_COUNT 40u
#define FL_DOUBLE_STRING_UT_RANDOM_MIN_EXPONENT (-360)
#define FL_DOUBLE_STRING_UT_RANDOM_EXPONENT_RANGE 691u
#define FL_DOUBLE_STRING_UT_RANDOM_SIGN_CHOICES 3u
#define FL_DOUBLE_STRING_UT_RANDOM_EXPONENT_CHOICES 4u
#define FL_DOUBLE_STRING_UT_RANDOM_TEXT_SIZE 64

// Results of the checks of FlStringToDouble in addition to the results above:
// the double is not the one nearest to the decimal, or the decimal is halfway
// between two doubles and the double is not the one with the even
// significand, and a string of the test is not a decimal or could not be
// written.
#define FL_DOUBLE_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED 18
#define FL_DOUBLE_STRING_UT_RESULT_DECIMAL_TEXT 19

// Gives the length and the pointer of a string literal for the initializer of
// a sample. The length includes null characters that are written inside the literal.
#define FL_DOUBLE_STRING_UT_LITERAL(literal) sizeof(literal) - 1, literal

typedef struct
{
	size_t length;
	const char* text;
	uint64_t expectedBits;
} FlDoubleStringUtToDoubleSample;

typedef struct
{
	size_t length;
	const char* text;
} FlDoubleStringUtText;

// A string of the long input test: the null terminated prefix,
// FL_DOUBLE_STRING_UT_LONG_DIGIT_COUNT times the repeated digit and the null
// terminated suffix, with the bits of the double that the string must give.
typedef struct
{
	const char* prefix;
	char repeatedDigit;
	const char* suffix;
	uint64_t expectedBits;
} FlDoubleStringUtLongSample;

// The expected exact decimal expansion of a midpoint: the number of its
// significant digits, the exponent of its first digit and its first and last digits.
typedef struct
{
	uint64_t lowerBits;
	size_t digitCount;
	int exponent;
	const char* firstDigits;
	const char* lastDigits;
} FlDoubleStringUtMidpointSample;

// Converts the string to a double with FlStringToDouble and returns the bits
// of the double. A string shorter than FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE
// is also converted from buffers where it is followed by digits, by a fraction
// and an exponent and by letters. All of these continue some numbers, so a
// conversion that reads beyond the length gives a different double, in which
// case FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS is returned.
static uint64_t FlDoubleStringUtToDoubleBits(size_t length, _In_reads_(length) const char* text)
{
	static const char guards[FL_DOUBLE_STRING_UT_GUARD_COUNT][FL_DOUBLE_STRING_UT_GUARD_LENGTH + 1] = {
		"777777777777777777777777",
		".25e+3.25e+3.25e+3.25e+3",
		"inityinityinityinityinit" };
	uint64_t bits = FlDoubleStringUtToBits(FlStringToDouble(length, text));
	if (length < FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE)
	{
		char buffer[FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE + FL_DOUBLE_STRING_UT_GUARD_LENGTH];
		memcpy(buffer, text, length);
		for (size_t i = 0; i < FL_DOUBLE_STRING_UT_GUARD_COUNT; i++)
		{
			memcpy(buffer + length, guards[i], FL_DOUBLE_STRING_UT_GUARD_LENGTH);
			if (FlDoubleStringUtToBits(FlStringToDouble(length, buffer)) != bits)
			{
				return FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS;
			}
		}
	}
	return bits;
}

// Gets the exact decimal expansion of the value halfway between the double
// with the given bits, which must be finite and not negative, and the next
// double above it. For the largest finite double the next double is taken to
// be 2^1024. The midpoint of the double m * 2^e is (2m + 1) * 2^(e - 1), which
// is computed with the big integer. The significant digits d1 d2 ... dn are
// written to digits without the zeros at the end and the exponent of the
// first digit to *exponent, so that the midpoint is d1.d2...dn * 10^(*exponent).
// Returns n, or zero when the expansion could not be computed.
static size_t FlDoubleStringUtGetMidpointDigits(uint64_t lowerBits, _Out_writes_to_(FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY, return) char* digits, _Out_ int* exponent)
{
	*exponent = 0;
	uint64_t significand;
	int binaryExponent;
	FlDoubleStringUtDecompose(lowerBits, &significand, &binaryExponent);
	FlDoubleStringUtBigInteger number;
	FlDoubleStringUtSetBigInteger((significand << 1) + 1, &number);
	int midpointBinaryExponent = binaryExponent - 1;
	int lastDigitExponent = 0;
	int isComputed;
	if (midpointBinaryExponent >= 0)
	{
		isComputed = FlDoubleStringUtMultiplyBigInteger(&number, FL_DOUBLE_STRING_UT_BINARY_BASE, midpointBinaryExponent);
	}
	else
	{
		// 2^-n = 5^n * 10^-n
		isComputed = FlDoubleStringUtMultiplyBigInteger(&number, FL_DOUBLE_STRING_UT_QUINARY_BASE, -midpointBinaryExponent);
		lastDigitExponent = midpointBinaryExponent;
	}
	if (!isComputed)
	{
		return 0;
	}
	size_t digitCount = FlDoubleStringUtBigIntegerToDigits(&number, digits);
	if (digitCount == 0)
	{
		return 0;
	}
	*exponent = lastDigitExponent + (int)digitCount - 1;
	// The zeros at the end of the integer are not significant digits.
	while (digitCount > 1 && digits[digitCount - 1] == '0')
	{
		digitCount--;
	}
	return digitCount;
}

// Compares the positive decimals a1.a2...am * 10^firstExponent and
// b1.b2...bn * 10^secondExponent, whose first digits a1 and b1 are not zero.
// Returns -1, 0 or 1 when the first decimal is less than, equal to or greater
// than the second.
static int FlDoubleStringUtCompareDecimals(size_t firstDigitCount, _In_reads_(firstDigitCount) const char* firstDigits, int firstExponent, size_t secondDigitCount, _In_reads_(secondDigitCount) const char* secondDigits, int secondExponent)
{
	if (firstExponent != secondExponent)
	{
		return (firstExponent < secondExponent) ? -1 : 1;
	}
	size_t digitCount = (firstDigitCount > secondDigitCount) ? firstDigitCount : secondDigitCount;
	for (size_t i = 0; i < digitCount; i++)
	{
		// The digits after the end of a decimal are zeros.
		char firstDigit = (i < firstDigitCount) ? firstDigits[i] : '0';
		char secondDigit = (i < secondDigitCount) ? secondDigits[i] : '0';
		if (firstDigit != secondDigit)
		{
			return (firstDigit < secondDigit) ? -1 : 1;
		}
	}
	return 0;
}

// Verifies that the double with the given bits is the double nearest to the
// decimal (-1)^isNegative * d1.d2...dn * 10^exponent, whose first digit d1 is
// not zero, and that a decimal halfway between two adjacent doubles gave the
// one with the even significand. The decimal is compared with the exact
// midpoints between the double and its neighbours. It must not be less than
// the midpoint with the double below, which zero does not have, nor greater
// than the midpoint with the double above, which infinity does not have, and
// it may be equal to one of them only when the significand of the double is
// even. The midpoint above the largest finite double is the one with 2^1024.
// Returns FL_DOUBLE_STRING_UT_RESULT_OK or the result code of the first failed check.
static int FlDoubleStringUtVerifyCorrectlyRounded(int isNegative, size_t digitCount, _In_reads_(digitCount) const char* digits, int exponent, uint64_t bits)
{
	if (digitCount == 0 || digits[0] < '1' || digits[0] > '9')
	{
		return FL_DOUBLE_STRING_UT_RESULT_DECIMAL_TEXT;
	}
	if ((int)(bits >> FL_DOUBLE_STRING_UT_SIGN_SHIFT) != isNegative)
	{
		return FL_DOUBLE_STRING_UT_RESULT_SIGN;
	}
	uint64_t magnitudeBits = bits & ~FL_DOUBLE_STRING_UT_SIGN_BIT;
	if (magnitudeBits > FL_DOUBLE_STRING_UT_INFINITY_BITS)
	{
		return FL_DOUBLE_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED;
	}
	char midpointDigits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
	int midpointExponent;
	if (magnitudeBits != 0)
	{
		size_t midpointDigitCount = FlDoubleStringUtGetMidpointDigits(magnitudeBits - 1, midpointDigits, &midpointExponent);
		if (midpointDigitCount == 0)
		{
			return FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
		}
		int comparison = FlDoubleStringUtCompareDecimals(digitCount, digits, exponent, midpointDigitCount, midpointDigits, midpointExponent);
		if (comparison < 0 || (comparison == 0 && (magnitudeBits & 1) != 0))
		{
			return FL_DOUBLE_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED;
		}
	}
	if (magnitudeBits != FL_DOUBLE_STRING_UT_INFINITY_BITS)
	{
		size_t midpointDigitCount = FlDoubleStringUtGetMidpointDigits(magnitudeBits, midpointDigits, &midpointExponent);
		if (midpointDigitCount == 0)
		{
			return FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
		}
		int comparison = FlDoubleStringUtCompareDecimals(digitCount, digits, exponent, midpointDigitCount, midpointDigits, midpointExponent);
		if (comparison > 0 || (comparison == 0 && (magnitudeBits & 1) != 0))
		{
			return FL_DOUBLE_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED;
		}
	}
	return FL_DOUBLE_STRING_UT_RESULT_OK;
}

// Scans a string of the decimal grammar of FlStringToDouble, independently of
// the function: an optional sign, a mantissa with at least one digit and an
// optional decimal point and an optional exponent part. Writes the sign to
// *isNegative, the significant digits without the zeros before the first and
// after the last nonzero digit to digits and their number to *digitCount,
// which is zero when the decimal is zero, and the exponent of the first
// significant digit to *exponent. Returns zero when the string is not such a
// decimal or has more significant digits than fit in the buffer.
_Success_(return != 0) static int FlDoubleStringUtScanDecimalText(size_t length, _In_reads_(length) const char* text, _Out_ int* isNegative, _Out_writes_to_(FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY, *digitCount) char* digits, _Out_ size_t* digitCount, _Out_ int* exponent)
{
	*isNegative = 0;
	*digitCount = 0;
	*exponent = 0;
	size_t position = 0;
	if (position < length && (text[position] == '-' || text[position] == '+'))
	{
		*isNegative = text[position] == '-';
		position++;
	}
	int64_t integerDigitCount = 0;
	int64_t mantissaDigitCount = 0;
	int64_t firstSignificantIndex = -1;
	// Zeros after a significant digit are stored only when a nonzero digit
	// follows them, so that the zeros at the end do not take space.
	size_t pendingZeroCount = 0;
	int hasPoint = 0;
	while (position < length)
	{
		char character = text[position];
		if (character == '.' && !hasPoint)
		{
			hasPoint = 1;
		}
		else if (FlDoubleStringUtIsDigit(character))
		{
			if (!hasPoint)
			{
				integerDigitCount++;
			}
			if (firstSignificantIndex < 0 && character != '0')
			{
				firstSignificantIndex = mantissaDigitCount;
			}
			if (firstSignificantIndex >= 0)
			{
				if (character == '0')
				{
					pendingZeroCount++;
				}
				else
				{
					if (pendingZeroCount + 1 > FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY - *digitCount)
					{
						return 0;
					}
					memset(digits + *digitCount, '0', pendingZeroCount);
					*digitCount += pendingZeroCount;
					pendingZeroCount = 0;
					digits[*digitCount] = character;
					(*digitCount)++;
				}
			}
			mantissaDigitCount++;
		}
		else
		{
			break;
		}
		position++;
	}
	if (mantissaDigitCount == 0)
	{
		return 0;
	}
	int64_t explicitExponent = 0;
	if (position < length && (text[position] == 'e' || text[position] == 'E'))
	{
		position++;
		int isExponentNegative = 0;
		if (position < length && (text[position] == '+' || text[position] == '-'))
		{
			isExponentNegative = text[position] == '-';
			position++;
		}
		if (position == length || !FlDoubleStringUtIsDigit(text[position]))
		{
			return 0;
		}
		while (position < length && FlDoubleStringUtIsDigit(text[position]))
		{
			if (explicitExponent < FL_DOUBLE_STRING_UT_SCAN_EXPONENT_LIMIT)
			{
				explicitExponent = explicitExponent * FL_DOUBLE_STRING_UT_DECIMAL_BASE + (text[position] - '0');
			}
			position++;
		}
		if (isExponentNegative)
		{
			explicitExponent = -explicitExponent;
		}
	}
	if (position != length)
	{
		return 0;
	}
	if (*digitCount != 0)
	{
		// The first significant digit has the weight 10^(integerDigitCount - 1 - firstSignificantIndex).
		// The zeros at the end of the digits were never stored.
		int64_t firstDigitExponent = explicitExponent + integerDigitCount - 1 - firstSignificantIndex;
		if (firstDigitExponent > FL_DOUBLE_STRING_UT_SCAN_EXPONENT_LIMIT)
		{
			firstDigitExponent = FL_DOUBLE_STRING_UT_SCAN_EXPONENT_LIMIT;
		}
		if (firstDigitExponent < -FL_DOUBLE_STRING_UT_SCAN_EXPONENT_LIMIT)
		{
			firstDigitExponent = -FL_DOUBLE_STRING_UT_SCAN_EXPONENT_LIMIT;
		}
		*exponent = (int)firstDigitExponent;
	}
	return 1;
}

// Verifies that the double with the given bits is the correctly rounded
// result of the decimal string, which is scanned by the test itself. A zero
// must give the zero of the same sign and any other decimal is verified with
// FlDoubleStringUtVerifyCorrectlyRounded. Returns FL_DOUBLE_STRING_UT_RESULT_OK
// or the result code of the first failed check.
static int FlDoubleStringUtVerifyTextCorrectlyRounded(size_t length, _In_reads_(length) const char* text, uint64_t bits)
{
	int isNegative;
	size_t digitCount;
	int exponent;
	char digits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
	if (!FlDoubleStringUtScanDecimalText(length, text, &isNegative, digits, &digitCount, &exponent))
	{
		return FL_DOUBLE_STRING_UT_RESULT_DECIMAL_TEXT;
	}
	if (digitCount == 0)
	{
		uint64_t zeroBits = isNegative ? FL_DOUBLE_STRING_UT_SIGN_BIT : 0;
		return (bits == zeroBits) ? FL_DOUBLE_STRING_UT_RESULT_OK : FL_DOUBLE_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED;
	}
	return FlDoubleStringUtVerifyCorrectlyRounded(isNegative, digitCount, digits, exponent, bits);
}

// Prints a diagnostic line for a string that was not converted as expected.
static void FlDoubleStringUtPrintToDoubleFailure(_In_z_ const char* description, size_t length, _In_reads_(length) const char* text, uint64_t bits, uint64_t expectedBits)
{
	int printedLength = (int)((length < FL_DOUBLE_STRING_UT_PRINTED_LENGTH) ? length : FL_DOUBLE_STRING_UT_PRINTED_LENGTH);
	printf("  %s: string \"%.*s\" of length %zu gave double bits 0x%016llX, expected 0x%016llX\n", description, printedLength, text, length, (unsigned long long)bits, (unsigned long long)expectedBits);
}

// Converts the string with FlStringToDouble and counts the conversion, and
// counts it as a failure when the double does not have the expected bits. A
// diagnostic line is printed for the first few failures.
static void FlDoubleStringUtExpectToDouble(size_t length, _In_reads_(length) const char* text, uint64_t expectedBits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	uint64_t bits = FlDoubleStringUtToDoubleBits(length, text);
	(*verifiedCount)++;
	if (bits != expectedBits)
	{
		if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
		{
			FlDoubleStringUtPrintToDoubleFailure("FlStringToDouble", length, text, bits, expectedBits);
		}
		(*failureCount)++;
	}
}

// Verifies that every sample of the table is converted to the double with the
// expected bits. When checkTestData is nonzero, the expected bits of the table
// are themselves verified against the exact midpoints, and the samples whose
// expected bits are not those of the correctly rounded double are counted to
// *testDataFailureCount.
static void FlDoubleStringUtVerifyToDoubleSamples(size_t sampleCount, _In_reads_(sampleCount) const FlDoubleStringUtToDoubleSample* samples, int checkTestData, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* testDataFailureCount)
{
	for (size_t i = 0; i < sampleCount; i++)
	{
		FlDoubleStringUtExpectToDouble(samples[i].length, samples[i].text, samples[i].expectedBits, verifiedCount, failureCount);
		if (checkTestData)
		{
			int testDataResult = FlDoubleStringUtVerifyTextCorrectlyRounded(samples[i].length, samples[i].text, samples[i].expectedBits);
			if (testDataResult != FL_DOUBLE_STRING_UT_RESULT_OK)
			{
				if (*testDataFailureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
				{
					int printedLength = (int)((samples[i].length < FL_DOUBLE_STRING_UT_PRINTED_LENGTH) ? samples[i].length : FL_DOUBLE_STRING_UT_PRINTED_LENGTH);
					printf("  the expected double bits 0x%016llX of the string \"%.*s\" failed check %d\n", (unsigned long long)samples[i].expectedBits, printedLength, samples[i].text, testDataResult);
				}
				(*testDataFailureCount)++;
			}
		}
	}
}

// Writes the decimal number d1.d2d3...dn * 10^exponent, where d1 to dn are
// the given digits, to a string in the given notation. The notations are the
// scientific notation with a signed exponent, the fixed notation without an
// exponent, all the digits as an integer followed by an exponent, and the
// digits after the characters FL_DOUBLE_STRING_UT_SHIFTED_PREFIX followed by
// an exponent. The string is not null terminated. Returns the length of the
// string or zero when it does not fit in FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE
// characters.
static size_t FlDoubleStringUtFormatDecimal(int notation, size_t digitCount, _In_reads_(digitCount) const char* digits, int exponent, _Out_writes_(FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE) char* text)
{
	size_t exponentMagnitude = (size_t)((exponent < 0) ? -exponent : exponent);
	if (digitCount == 0 || digitCount + exponentMagnitude + FL_DOUBLE_STRING_UT_SHIFTED_PREFIX_LENGTH + FL_DOUBLE_STRING_UT_EXPONENT_PART_SIZE >= FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE)
	{
		return 0;
	}
	size_t length = 0;
	const char* exponentFormat = NULL;
	int printedExponent = 0;
	if (notation == FL_DOUBLE_STRING_UT_NOTATION_SCIENTIFIC)
	{
		text[length++] = digits[0];
		if (digitCount > 1)
		{
			text[length++] = '.';
			memcpy(text + length, digits + 1, digitCount - 1);
			length += digitCount - 1;
		}
		exponentFormat = "e%+d";
		printedExponent = exponent;
	}
	else if (notation == FL_DOUBLE_STRING_UT_NOTATION_FIXED)
	{
		if (exponent < 0)
		{
			text[length++] = '0';
			text[length++] = '.';
			memset(text + length, '0', exponentMagnitude - 1);
			length += exponentMagnitude - 1;
			memcpy(text + length, digits, digitCount);
			length += digitCount;
		}
		else if (digitCount <= exponentMagnitude + 1)
		{
			memcpy(text, digits, digitCount);
			memset(text + digitCount, '0', exponentMagnitude + 1 - digitCount);
			length = exponentMagnitude + 1;
		}
		else
		{
			memcpy(text, digits, exponentMagnitude + 1);
			text[exponentMagnitude + 1] = '.';
			memcpy(text + exponentMagnitude + 2, digits + exponentMagnitude + 1, digitCount - exponentMagnitude - 1);
			length = digitCount + 1;
		}
	}
	else if (notation == FL_DOUBLE_STRING_UT_NOTATION_INTEGER_MANTISSA)
	{
		memcpy(text, digits, digitCount);
		length = digitCount;
		exponentFormat = "E%d";
		printedExponent = exponent - (int)(digitCount - 1);
	}
	else
	{
		memcpy(text, FL_DOUBLE_STRING_UT_SHIFTED_PREFIX, FL_DOUBLE_STRING_UT_SHIFTED_PREFIX_LENGTH);
		memcpy(text + FL_DOUBLE_STRING_UT_SHIFTED_PREFIX_LENGTH, digits, digitCount);
		length = FL_DOUBLE_STRING_UT_SHIFTED_PREFIX_LENGTH + digitCount;
		exponentFormat = "e%d";
		printedExponent = exponent + FL_DOUBLE_STRING_UT_SHIFTED_PLACES;
	}
	if (exponentFormat != NULL)
	{
		char exponentPart[FL_DOUBLE_STRING_UT_EXPONENT_PART_SIZE];
		int exponentPartLength = snprintf(exponentPart, sizeof(exponentPart), exponentFormat, printedExponent);
		if (exponentPartLength <= 0 || (size_t)exponentPartLength >= sizeof(exponentPart))
		{
			return 0;
		}
		memcpy(text + length, exponentPart, (size_t)exponentPartLength);
		length += (size_t)exponentPartLength;
	}
	return length;
}

// Verifies the rounding around the midpoint of the double with the given
// bits, which must be finite and not negative, and the next double above it.
// The exact midpoint must give the one of the two doubles whose significand
// is even, also when zeros follow its digits. The midpoint with a one
// appended after a hundred zeros, or right after its digits when there are
// at least FL_DOUBLE_STRING_UT_VARIANT_MIN_DIGIT_COUNT of them, is greater
// than the midpoint and must give the upper double. The midpoint with its
// last digit decremented and nines appended is less than the midpoint and
// must give the lower double. Every variant is converted in all notations.
static void FlDoubleStringUtVerifyMidpoint(uint64_t lowerBits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	char exactDigits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
	int exponent;
	size_t exactDigitCount = FlDoubleStringUtGetMidpointDigits(lowerBits, exactDigits, &exponent);
	if (exactDigitCount == 0 || exactDigitCount + FL_DOUBLE_STRING_UT_VARIANT_FAR_ZERO_COUNT + 1 > FL_DOUBLE_STRING_UT_VARIANT_DIGITS_SIZE)
	{
		printf("  the midpoint above double bits 0x%016llX could not be computed\n", (unsigned long long)lowerBits);
		(*verifiedCount)++;
		(*failureCount)++;
		return;
	}
	uint64_t upperBits = lowerBits + 1;
	uint64_t evenBits = (lowerBits & 1) ? upperBits : lowerBits;
	char digits[FL_DOUBLE_STRING_UT_VARIANT_DIGITS_SIZE];
	// One character is reserved before the string for the sign.
	char text[1 + FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE];
	for (int variant = 0; variant < FL_DOUBLE_STRING_UT_VARIANT_COUNT; variant++)
	{
		size_t digitCount = exactDigitCount;
		uint64_t expectedBits = evenBits;
		memcpy(digits, exactDigits, exactDigitCount);
		if (variant == FL_DOUBLE_STRING_UT_VARIANT_EXACT_WITH_ZEROS)
		{
			memset(digits + digitCount, '0', FL_DOUBLE_STRING_UT_VARIANT_ZERO_COUNT);
			digitCount += FL_DOUBLE_STRING_UT_VARIANT_ZERO_COUNT;
		}
		else if (variant == FL_DOUBLE_STRING_UT_VARIANT_ABOVE_FAR)
		{
			memset(digits + digitCount, '0', FL_DOUBLE_STRING_UT_VARIANT_FAR_ZERO_COUNT);
			digitCount += FL_DOUBLE_STRING_UT_VARIANT_FAR_ZERO_COUNT;
			digits[digitCount++] = '1';
			expectedBits = upperBits;
		}
		else if (variant == FL_DOUBLE_STRING_UT_VARIANT_ABOVE_NEAR)
		{
			// The appended one must be worth less than the distance between
			// the two doubles, which is more than 2^-53 of the midpoint, so a
			// short expansion is first continued with zeros.
			while (digitCount < FL_DOUBLE_STRING_UT_VARIANT_MIN_DIGIT_COUNT)
			{
				digits[digitCount++] = '0';
			}
			digits[digitCount++] = '1';
			expectedBits = upperBits;
		}
		else if (variant == FL_DOUBLE_STRING_UT_VARIANT_BELOW)
		{
			// The last digit of the expansion is not zero.
			digits[digitCount - 1]--;
			memset(digits + digitCount, '9', FL_DOUBLE_STRING_UT_VARIANT_NINE_COUNT);
			digitCount += FL_DOUBLE_STRING_UT_VARIANT_NINE_COUNT;
			expectedBits = lowerBits;
		}
		for (int notation = 0; notation < FL_DOUBLE_STRING_UT_NOTATION_COUNT; notation++)
		{
			size_t length = FlDoubleStringUtFormatDecimal(notation, digitCount, digits, exponent, text + 1);
			if (length == 0)
			{
				printf("  the midpoint above double bits 0x%016llX could not be formatted\n", (unsigned long long)lowerBits);
				(*verifiedCount)++;
				(*failureCount)++;
			}
			else
			{
				FlDoubleStringUtExpectToDouble(length, text + 1, expectedBits, verifiedCount, failureCount);
				if (variant == FL_DOUBLE_STRING_UT_VARIANT_EXACT)
				{
					text[0] = '-';
					FlDoubleStringUtExpectToDouble(length + 1, text, expectedBits | FL_DOUBLE_STRING_UT_SIGN_BIT, verifiedCount, failureCount);
				}
			}
		}
	}
}

// Returns nonzero when the midpoints of the doubles with the given raw
// exponent are verified by the tests of midpoints.
static int FlDoubleStringUtIsMidpointExponentVerified(uint32_t rawExponent)
{
	return rawExponent < FL_DOUBLE_STRING_UT_MIDPOINT_EDGE_EXPONENT_COUNT ||
		rawExponent > FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT - FL_DOUBLE_STRING_UT_MIDPOINT_EDGE_EXPONENT_COUNT ||
		rawExponent % FL_DOUBLE_STRING_UT_MIDPOINT_EXPONENT_STRIDE == 0 ||
		(rawExponent + 1 >= FL_DOUBLE_STRING_UT_RAW_EXPONENT_OF_ONE && rawExponent <= FL_DOUBLE_STRING_UT_RAW_EXPONENT_OF_ONE + 1) ||
		(rawExponent + 1 >= FL_DOUBLE_STRING_UT_RAW_EXPONENT_OF_INTEGERS && rawExponent <= FL_DOUBLE_STRING_UT_RAW_EXPONENT_OF_INTEGERS + 1);
}

#ifdef _WIN32
// Converts every prefix of the string from a copy that ends exactly where the
// page that can not be accessed begins, so that reading a single character
// beyond the length is an access violation that ends the test program. The
// double must be the same as the one the prefix gives in an ordinary buffer.
// The string must not be longer than the page before the inaccessible page.
static void FlDoubleStringUtVerifyPrefixesAtPageEnd(char* inaccessiblePage, size_t length, _In_reads_(length) const char* text, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	for (size_t prefixLength = 0; prefixLength <= length; prefixLength++)
	{
		char* copy = inaccessiblePage - prefixLength;
		memcpy(copy, text, prefixLength);
		uint64_t bits = FlDoubleStringUtToBits(FlStringToDouble(prefixLength, copy));
		uint64_t expectedBits = FlDoubleStringUtToDoubleBits(prefixLength, text);
		(*verifiedCount)++;
		if (bits != expectedBits || expectedBits == FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS)
		{
			if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
			{
				FlDoubleStringUtPrintToDoubleFailure("FlStringToDouble at the end of a page", prefixLength, text, bits, expectedBits);
			}
			(*failureCount)++;
		}
	}
}
#endif // _WIN32

// The exact decimal expansions of midpoints computed by the test, which the
// verification of all results depends on, against expansions computed
// outside of this library: the midpoints next to the smallest positive
// double, around the smallest normal double, which have the most digits, next
// to 1, next to 2^53, where the doubles are two apart, and between the
// largest finite double and 2^1024. The number of digits of every midpoint
// above the doubles next to the smallest normal double must not be greater
// than the 768 digits that FlStringToDouble is sized for.
static void FlDoubleStringUtToDoubleMidpointArithmetic(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtMidpointSample samples[] = {
		{ 0x0000000000000000ull, 752, -324, "24703282292062327208", "667236328125" },
		{ 0x0000000000000001ull, 752, -324, "74109846876186981626", "001708984375" },
		{ 0x000FFFFFFFFFFFFFull, 768, -308, "22250738585072011360", "332763671875" },
		{ 0x0010000000000000ull, 768, -308, "22250738585072016301", "667236328125" },
		{ 0x001FFFFFFFFFFFFFull, 768, -308, "44501477170144025191", "332763671875" },
		{ 0x3FF0000000000000ull, 54, 0, "100000000000000011102230246251565404236316680908203125", "100000000000000011102230246251565404236316680908203125" },
		{ 0x3FF0000000000001ull, 54, 0, "100000000000000033306690738754696212708950042724609375", "100000000000000033306690738754696212708950042724609375" },
		{ 0x3FEFFFFFFFFFFFFFull, 54, -1, "999999999999999944488848768742172978818416595458984375", "999999999999999944488848768742172978818416595458984375" },
		{ 0x4340000000000000ull, 16, 15, "9007199254740993", "9007199254740993" },
		{ 0x7FEFFFFFFFFFFFFFull, 309, 308, "17976931348623158079", "904174497792" }
	};
	size_t failureCount = 0;
	for (size_t n = sizeof(samples) / sizeof(samples[0]), i = 0; i < n; i++)
	{
		char digits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
		int exponent;
		size_t digitCount = FlDoubleStringUtGetMidpointDigits(samples[i].lowerBits, digits, &exponent);
		size_t firstLength = strlen(samples[i].firstDigits);
		size_t lastLength = strlen(samples[i].lastDigits);
		if (digitCount != samples[i].digitCount || exponent != samples[i].exponent || digitCount < firstLength || digitCount < lastLength ||
			memcmp(digits, samples[i].firstDigits, firstLength) != 0 || memcmp(digits + digitCount - lastLength, samples[i].lastDigits, lastLength) != 0)
		{
			printf("  the midpoint above double bits 0x%016llX has %zu digits and the exponent %d\n", (unsigned long long)samples[i].lowerBits, digitCount, exponent);
			failureCount++;
		}
	}
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleMidpointArithmetic");

	// The midpoints with the most digits are the ones of the doubles with the
	// smallest exponent and the most significant bits.
	size_t longestDigitCount = 0;
	for (uint64_t bits = FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS - FL_DOUBLE_STRING_UT_MIDPOINT_NORMAL_BOUNDARY_COUNT; bits <= FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS + FL_DOUBLE_STRING_UT_MIDPOINT_NORMAL_BOUNDARY_COUNT; bits++)
	{
		char digits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
		int exponent;
		size_t digitCount = FlDoubleStringUtGetMidpointDigits(bits, digits, &exponent);
		if (digitCount > longestDigitCount)
		{
			longestDigitCount = digitCount;
		}
	}
	char longestDigits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
	int longestExponent;
	size_t topDigitCount = FlDoubleStringUtGetMidpointDigits((FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS << 1) - 1, longestDigits, &longestExponent);
	FL_UT_CHECK(longestDigitCount == 768 && topDigitCount == 768, "FlDoubleStringUtToDoubleMidpointArithmetic_LongestMidpoint");
}

// Strings with the doubles they must give, including the strings that
// FlDoubleToString writes for them and strings with far more digits than a
// double holds.
static void FlDoubleStringUtToDoubleKnownValues(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtToDoubleSample samples[] = {
		{ FL_DOUBLE_STRING_UT_LITERAL("0"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-0"), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1"), 0x3FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1"), 0xBFF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2"), 0x4000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.5"), 0x3FE0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.25"), 0x3FD0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.0625"), 0x3FB0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-2.5"), 0xC004000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.1"), 0x3FB999999999999Aull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.2"), 0x3FC999999999999Aull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.3"), 0x3FD3333333333333ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.01"), 0x3F847AE147AE147Bull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.001"), 0x3F50624DD2F1A9FCull },
		{ FL_DOUBLE_STRING_UT_LITERAL("3.141592653589793"), 0x400921FB54442D18ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("123.456"), 0x405EDD2F1A9FBE77ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("100"), 0x4059000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1000"), 0x408F400000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("10000"), 0x40C3880000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("65536"), 0x40F0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1000000"), 0x412E848000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740992"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+16"), 0x4341C37937E08000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+22"), 0x4480F0CF064DD592ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+23"), 0x44B52D02C7E14AF6ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+100"), 0x54B249AD2594C37Dull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+300"), 0x7E37E43C8800759Cull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+308"), 0x7FE1CCF385EBC8A0ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.0001"), 0x3F1A36E2EB1C432Dull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-05"), 0x3EE4F8B588E368F1ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-10"), 0x3DDB7CDFD9D7BDBBull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-100"), 0x2B2BFF2EE48E0530ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-300"), 0x01A56E1FC2F8F359ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-307"), 0x0031FA182C40C60Dull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-308"), 0x000730D67819E8D2ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-320"), 0x00000000000007E8ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-323"), 0x0000000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.6777216e+07"), 0x4170000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("4503599627370496.2"), 0x4330000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("4503599627370496.8"), 0x4330000000000001ull },
		// The largest and the smallest normal double and the largest and the smallest subnormal double.
		{ FL_DOUBLE_STRING_UT_LITERAL("1.7976931348623157e+308"), 0x7FEFFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1.7976931348623157e+308"), 0xFFEFFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.2250738585072014e-308"), 0x0010000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.225073858507201e-308"), 0x000FFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("5e-324"), 0x0000000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-5e-324"), 0x8000000000000001ull },
		// Strings of 17 and 16 significant digits written by FlDoubleToString.
		{ FL_DOUBLE_STRING_UT_LITERAL("1.0000000000000002"), 0x3FF0000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.9999999999999999"), 0x3FEFFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.30000000000000004"), 0x3FD3333333333334ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.00010000000000000002"), 0x3F1A36E2EB1C432Eull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1000.0000000000001"), 0x408F400000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.0000000000000002e+16"), 0x4341C37937E08001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9.999999999999998e+15"), 0x4341C37937E07FFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.7976931348623155e+308"), 0x7FEFFFFFFFFFFFFEull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.225073858507202e-308"), 0x0010000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.2250738585072004e-308"), 0x000FFFFFFFFFFFFEull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.1125369292536007e-308"), 0x0008000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("3.684e-319"), 0x0000000000012345ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.23456789e-315"), 0x000000000EE4DB1Bull },
		// Values that are known to be hard to convert: the two sides of the
		// midpoint of the largest subnormal double and the smallest normal
		// double, and a 17 digit decimal that is close to a midpoint.
		{ FL_DOUBLE_STRING_UT_LITERAL("2.2250738585072011e-308"), 0x000FFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.2250738585072012e-308"), 0x0010000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("7.3177701707893310e+15"), 0x4339FF792393EDD3ull },
		// The largest finite float, the smallest normal float and 2^1023.
		{ FL_DOUBLE_STRING_UT_LITERAL("3.4028234663852886e+38"), 0x47EFFFFFE0000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.1754943508222875e-38"), 0x3810000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("8.98846567431158e+307"), 0x7FE0000000000000ull },
		// More digits than a double holds: the exact value of the double
		// nearest to 0.1 and well known constants.
		{ FL_DOUBLE_STRING_UT_LITERAL("0.1000000000000000055511151231257827021181583404541015625"), 0x3FB999999999999Aull },
		{ FL_DOUBLE_STRING_UT_LITERAL("3.14159265358979323846264338327950288419716939937510"), 0x400921FB54442D18ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.71828182845904523536028747135266249775724709369995"), 0x4005BF0A8B145769ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.41421356237309504880168872420969807856967187537694"), 0x3FF6A09E667F3BCDull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.333333333333333333333333333333333333333333"), 0x3FD5555555555555ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.142857142857142857142857142857142857142857"), 0x3FC2492492492492ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-314159265358979323846264338327950288e-35"), 0xC00921FB54442D18ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("123456789012345678901234567890"), 0x45F8EE90FF6C373Eull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.0000000000000000000000000000000000000000000"), 0x3FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.9999999999999999999999999999999999999999999"), 0x3FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.0000000000000000000000000000000000000000001"), 0x3FF0000000000000ull }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlDoubleStringUtVerifyToDoubleSamples(sampleCount, samples, 1, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlDoubleStringUtToDoubleKnownValues_Count");
	FL_UT_CHECK(testDataFailureCount == 0, "FlDoubleStringUtToDoubleKnownValues_TestData");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleKnownValues");
}

// Every form of the accepted syntax: digits on one side of the decimal point
// only, both letter cases of the exponent character, signs, redundant zeros
// and the decimal point moved with the exponent.
static void FlDoubleStringUtToDoubleSyntaxForms(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtToDoubleSample samples[] = {
		{ FL_DOUBLE_STRING_UT_LITERAL(".5"), 0x3FE0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+.5"), 0x3FE0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-.5"), 0xBFE0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("00.5"), 0x3FE0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("5.e-1"), 0x3FE0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("5."), 0x4014000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+5."), 0x4014000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL(".5e1"), 0x4014000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.e3"), 0x408F400000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1E5"), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e5"), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+5"), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1E+5"), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e05"), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+0005"), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("100000"), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("100000."), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("100000.0"), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+100000"), 0x40F86A0000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-0005"), 0x3EE4F8B588E368F1ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1E-5"), 0x3EE4F8B588E368F1ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+1.5"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0001.50"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5e0"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5e-0"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5e+0"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5E00000"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("15e-1"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.15e1"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.00015e4"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("150000e-5"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("150000.e-5"), 0x3FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1.5"), 0xBFF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+1e+0"), 0x3FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1E-0"), 0xBFF0000000000000ull },
		// Zeros. The sign of the string is the sign of the zero.
		{ FL_DOUBLE_STRING_UT_LITERAL("+0"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.0"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0."), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL(".0"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("000"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0e0"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+0e-5"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.000000000000000000000000000000"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-0.0"), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-0."), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-.0"), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-0.0e5"), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-000000000000000000000000000000.0"), 0x8000000000000000ull }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlDoubleStringUtVerifyToDoubleSamples(sampleCount, samples, 1, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlDoubleStringUtToDoubleSyntaxForms_Count");
	FL_UT_CHECK(testDataFailureCount == 0, "FlDoubleStringUtToDoubleSyntaxForms_TestData");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleSyntaxForms");
}

// Strings that are not numbers. Every one of them must give the same NaN.
static void FlDoubleStringUtToDoubleInvalidInputs(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtText samples[] = {
		// The empty string and strings without digits.
		{ FL_DOUBLE_STRING_UT_LITERAL("") },
		{ FL_DOUBLE_STRING_UT_LITERAL("-") },
		{ FL_DOUBLE_STRING_UT_LITERAL("+") },
		{ FL_DOUBLE_STRING_UT_LITERAL(".") },
		{ FL_DOUBLE_STRING_UT_LITERAL("-.") },
		{ FL_DOUBLE_STRING_UT_LITERAL("+.") },
		{ FL_DOUBLE_STRING_UT_LITERAL("..") },
		{ FL_DOUBLE_STRING_UT_LITERAL("e") },
		{ FL_DOUBLE_STRING_UT_LITERAL("E") },
		{ FL_DOUBLE_STRING_UT_LITERAL("e5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("e+5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("-e5") },
		{ FL_DOUBLE_STRING_UT_LITERAL(".e3") },
		{ FL_DOUBLE_STRING_UT_LITERAL("+.e1") },
		// Exponents without digits and other malformed exponents.
		{ FL_DOUBLE_STRING_UT_LITERAL("1e") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1E") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.e") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5e") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e5e5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e5.5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e1.0") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e+-5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e--5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e++5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e 5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1d5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1D5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1p5") },
		// More than one sign or decimal point and signs in the wrong place.
		{ FL_DOUBLE_STRING_UT_LITERAL("--1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("++1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("+-1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("-+1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1-") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1+") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1-1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.2.3") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1..2") },
		{ FL_DOUBLE_STRING_UT_LITERAL(".1.") },
		{ FL_DOUBLE_STRING_UT_LITERAL("-.-1") },
		// White space and null characters.
		{ FL_DOUBLE_STRING_UT_LITERAL(" ") },
		{ FL_DOUBLE_STRING_UT_LITERAL(" 1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1 ") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1\t") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\n1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1\r\n") },
		{ FL_DOUBLE_STRING_UT_LITERAL("- 1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("+ 1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1 000") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1. 5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\0") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1\0") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\0" "1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1\0" "5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5\0\0\0\0\0\0\0\0") },
		// Other notations, suffixes and separators.
		{ FL_DOUBLE_STRING_UT_LITERAL("0x10") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0X10") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0x1p3") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0x") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1x") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1f") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5f") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5F") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5L") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1,5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1,000") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1_000") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1'000") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1/2") },
		{ FL_DOUBLE_STRING_UT_LITERAL("50%") },
		{ FL_DOUBLE_STRING_UT_LITERAL("(1)") },
		{ FL_DOUBLE_STRING_UT_LITERAL("abc") },
		{ FL_DOUBLE_STRING_UT_LITERAL("true") },
		{ FL_DOUBLE_STRING_UT_LITERAL("null") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.#INF") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.#QNAN") },
		// The characters next to the digits in ASCII, alone and at every
		// position of a group of eight characters that is tested at once.
		{ FL_DOUBLE_STRING_UT_LITERAL("/") },
		{ FL_DOUBLE_STRING_UT_LITERAL(":") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1:2") },
		{ FL_DOUBLE_STRING_UT_LITERAL("/2345678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1/345678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("12/45678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("123/5678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234/678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("12345/78") },
		{ FL_DOUBLE_STRING_UT_LITERAL("123456/8") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234567/") },
		{ FL_DOUBLE_STRING_UT_LITERAL(":2345678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1:345678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("12:45678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("123:5678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234:678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("12345:78") },
		{ FL_DOUBLE_STRING_UT_LITERAL("123456:8") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234567:") },
		{ FL_DOUBLE_STRING_UT_LITERAL("12345678:") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234567812345678/") },
		{ FL_DOUBLE_STRING_UT_LITERAL("12345678123456:8") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.1234567:") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.12345678/9") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0./2345678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e1234567:") },
		// Characters that are not ASCII. A digit with the most significant bit
		// set must not be taken for a digit in any position of a group.
		{ FL_DOUBLE_STRING_UT_LITERAL("\xFF") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\x80") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\xB1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1\xFF") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\xB1\xB2\xB3\xB4\xB5\xB6\xB7\xB8") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\xB0" "2345678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234" "\xB0" "678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234567" "\xB9") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\xBA" "2345678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234567" "\xBA") },
		{ FL_DOUBLE_STRING_UT_LITERAL("123" "\xAF" "5678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.1234" "\xB5" "678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e" "\xB1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1" "\xAE" "5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\xAD" "1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1" "\xE5" "5") },
		// The full width digit one, the Arabic-Indic digit three, the minus sign
		// U+2212 and the vulgar fraction one half in UTF-8.
		{ FL_DOUBLE_STRING_UT_LITERAL("\xEF\xBC\x91") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\xD9\xA3") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\xE2\x88\x92" "1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\xC2\xBD") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1" "\xC2\xA0" "000") },
		// Incomplete and extended forms of infinity and the forms of NaN of other libraries.
		{ FL_DOUBLE_STRING_UT_LITERAL("i") },
		{ FL_DOUBLE_STRING_UT_LITERAL("in") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infi") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infin") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infini") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infinit") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infinityx") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infinity ") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infx") },
		{ FL_DOUBLE_STRING_UT_LITERAL("inf ") },
		{ FL_DOUBLE_STRING_UT_LITERAL(" inf") },
		{ FL_DOUBLE_STRING_UT_LITERAL("inf\0") },
		{ FL_DOUBLE_STRING_UT_LITERAL("--inf") },
		{ FL_DOUBLE_STRING_UT_LITERAL("+-inf") },
		{ FL_DOUBLE_STRING_UT_LITERAL("inf.") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infe5") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1inf") },
		{ FL_DOUBLE_STRING_UT_LITERAL("ynf") },
		{ FL_DOUBLE_STRING_UT_LITERAL("hnf") },
		{ FL_DOUBLE_STRING_UT_LITERAL("imf") },
		{ FL_DOUBLE_STRING_UT_LITERAL("ing") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\x09\x0E\x06") },
		{ FL_DOUBLE_STRING_UT_LITERAL("\xE9\xEE\xE6") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infinitx") },
		{ FL_DOUBLE_STRING_UT_LITERAL("jnfinity") },
		{ FL_DOUBLE_STRING_UT_LITERAL("nan(ind)") },
		{ FL_DOUBLE_STRING_UT_LITERAL("-nan(ind)") },
		{ FL_DOUBLE_STRING_UT_LITERAL("nan()") },
		{ FL_DOUBLE_STRING_UT_LITERAL("nanx") },
		{ FL_DOUBLE_STRING_UT_LITERAL("na") }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	for (size_t i = 0; i < sampleCount; i++)
	{
		FlDoubleStringUtExpectToDouble(samples[i].length, samples[i].text, FL_DOUBLE_STRING_UT_NOT_A_NUMBER_BITS, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount == sampleCount, "FlDoubleStringUtToDoubleInvalidInputs_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleInvalidInputs");
}

// The strings of infinity in both lengths, in every letter case and with both
// signs, and the strings of NaN, which give the same NaN as every other
// string that is not a number.
static void FlDoubleStringUtToDoubleInfinityAndNan(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtToDoubleSample samples[] = {
		{ FL_DOUBLE_STRING_UT_LITERAL("inf"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("INF"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("Inf"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("iNf"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("inF"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+inf"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+INF"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-inf"), 0xFFF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-INF"), 0xFFF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-Inf"), 0xFFF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("infinity"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("INFINITY"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("Infinity"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("iNfInItY"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("InFiNiTy"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+infinity"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+Infinity"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-infinity"), 0xFFF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-INFINITY"), 0xFFF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-iNfInItY"), 0xFFF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("nan"), 0x7FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("NaN"), 0x7FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("NAN"), 0x7FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-nan"), 0x7FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("+nan"), 0x7FF8000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-NAN"), 0x7FF8000000000000ull }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlDoubleStringUtVerifyToDoubleSamples(sampleCount, samples, 0, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlDoubleStringUtToDoubleInfinityAndNan_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleInfinityAndNan");
}

// The function must use exactly the given number of characters: a prefix of a
// longer string is converted as the prefix alone, and nothing is read beyond
// the length even when the string ends at the end of accessible memory.
static void FlDoubleStringUtToDoubleLengthContract(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;

	// Every prefix of a string of digits is the integer of those digits.
	static const char integerText[] = "1234567890123456";
	uint64_t prefixValue = 0;
	FlDoubleStringUtExpectToDouble(0, integerText, FL_DOUBLE_STRING_UT_NOT_A_NUMBER_BITS, &verifiedCount, &failureCount);
	for (size_t length = 1; length < sizeof(integerText); length++)
	{
		prefixValue = prefixValue * FL_DOUBLE_STRING_UT_DECIMAL_BASE + (uint64_t)(integerText[length - 1] - '0');
		FlDoubleStringUtExpectToDouble(length, integerText, FlDoubleStringUtToBits((double)prefixValue), &verifiedCount, &failureCount);
	}

	// Prefixes that end inside the number, inside the exponent and inside infinity.
	static const char decimalText[] = "12.5e-3";
	static const uint64_t decimalPrefixBits[sizeof(decimalText)] = {
		0x7FF8000000000000ull, 0x3FF0000000000000ull, 0x4028000000000000ull, 0x4028000000000000ull,
		0x4029000000000000ull, 0x7FF8000000000000ull, 0x7FF8000000000000ull, 0x3F8999999999999Aull };
	for (size_t length = 0; length < sizeof(decimalText); length++)
	{
		FlDoubleStringUtExpectToDouble(length, decimalText, decimalPrefixBits[length], &verifiedCount, &failureCount);
	}
	static const char infinityText[] = "-INFINITY";
	static const uint64_t infinityPrefixBits[sizeof(infinityText)] = {
		0x7FF8000000000000ull, 0x7FF8000000000000ull, 0x7FF8000000000000ull, 0x7FF8000000000000ull, 0xFFF0000000000000ull,
		0x7FF8000000000000ull, 0x7FF8000000000000ull, 0x7FF8000000000000ull, 0x7FF8000000000000ull, 0xFFF0000000000000ull };
	for (size_t length = 0; length < sizeof(infinityText); length++)
	{
		FlDoubleStringUtExpectToDouble(length, infinityText, infinityPrefixBits[length], &verifiedCount, &failureCount);
	}
	// A number followed by characters that are not part of the string.
	static const char trailingText[] = "2.5e3xyz";
	FlDoubleStringUtExpectToDouble(5, trailingText, 0x40A3880000000000ull, &verifiedCount, &failureCount);
	FlDoubleStringUtExpectToDouble(6, trailingText, FL_DOUBLE_STRING_UT_NOT_A_NUMBER_BITS, &verifiedCount, &failureCount);

#ifdef _WIN32
	// The strings whose prefixes are converted from the end of a page: long
	// runs of digits in every part of a number, strings that take the path of
	// more than 19 significant digits and its comparison with a midpoint,
	// infinity and strings that are not numbers.
	static const FlDoubleStringUtText pageEndTexts[] = {
		{ FL_DOUBLE_STRING_UT_LITERAL("123456789123456789123456789123456789123456789123") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.2345678912345678912345678912345678912345678912") },
		{ FL_DOUBLE_STRING_UT_LITERAL("123456789123456789123456.89123456789123456789123") },
		{ FL_DOUBLE_STRING_UT_LITERAL("-12345678.12345678e-12") },
		{ FL_DOUBLE_STRING_UT_LITERAL("+1234567812345678E+1234567812345678") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.0000000000000000000000000000000000000000000001") },
		{ FL_DOUBLE_STRING_UT_LITERAL("0000000000000000000000000000000000000000000000.1") },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740993.000000000000000000000000000000001") },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740993000000000000000000000000000000e-30") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.00000000000000011102230246251565404236316680908203125000001") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.797693134862315807937289714053e308") },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.4703282292062327208828439643411068618252990130716238e-324") },
		{ FL_DOUBLE_STRING_UT_LITERAL("infinity") },
		{ FL_DOUBLE_STRING_UT_LITERAL("-INFINITY") },
		{ FL_DOUBLE_STRING_UT_LITERAL("+nan") },
		{ FL_DOUBLE_STRING_UT_LITERAL("12345678x") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234567812345678x") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1234567.1234567x") },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e1234567812345678x") }
	};
	SYSTEM_INFO systemInformation;
	GetSystemInfo(&systemInformation);
	size_t pageSize = systemInformation.dwPageSize;
	char* pages = (char*)VirtualAlloc(NULL, 2 * pageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	FL_UT_CHECK(pages != NULL, "FlDoubleStringUtToDoubleLengthContract_PageAllocation");
	if (pages != NULL)
	{
		char* inaccessiblePage = pages + pageSize;
		DWORD previousProtection;
		BOOL isProtected = VirtualProtect(inaccessiblePage, pageSize, PAGE_NOACCESS, &previousProtection);
		FL_UT_CHECK(isProtected, "FlDoubleStringUtToDoubleLengthContract_PageProtection");
		if (isProtected)
		{
			for (size_t n = sizeof(pageEndTexts) / sizeof(pageEndTexts[0]), i = 0; i < n; i++)
			{
				FlDoubleStringUtVerifyPrefixesAtPageEnd(inaccessiblePage, pageEndTexts[i].length, pageEndTexts[i].text, &verifiedCount, &failureCount);
			}
			// The exact midpoint above the double with the smallest normal
			// exponent and all significand bits set, which is one of the
			// midpoints with the most digits, in fixed notation.
			char midpointDigits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
			char midpointText[FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE];
			int midpointExponent;
			size_t midpointDigitCount = FlDoubleStringUtGetMidpointDigits((FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS << 1) - 1, midpointDigits, &midpointExponent);
			size_t midpointLength = 0;
			if (midpointDigitCount != 0)
			{
				midpointLength = FlDoubleStringUtFormatDecimal(FL_DOUBLE_STRING_UT_NOTATION_FIXED, midpointDigitCount, midpointDigits, midpointExponent, midpointText);
			}
			FL_UT_CHECK(midpointLength != 0 && midpointLength <= pageSize, "FlDoubleStringUtToDoubleLengthContract_Midpoint");
			if (midpointLength != 0 && midpointLength <= pageSize)
			{
				FlDoubleStringUtVerifyPrefixesAtPageEnd(inaccessiblePage, midpointLength, midpointText, &verifiedCount, &failureCount);
			}
		}
		BOOL isFreed = VirtualFree(pages, 0, MEM_RELEASE);
		FL_UT_CHECK(isFreed, "FlDoubleStringUtToDoubleLengthContract_PageFree");
	}
#endif // _WIN32

	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtToDoubleLengthContract_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleLengthContract");
}

// Decimals of at most 19 significant digits that are exactly halfway between
// two adjacent doubles, which must give the double with the even
// significand, and decimals right next to them. These are converted without
// the comparison with a midpoint, so they verify the detection of ties in the
// rounding, over the whole range of decimal exponents from -4 to 23 where a
// decimal of at most 19 digits can be a tie.
static void FlDoubleStringUtToDoubleTies(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtToDoubleSample samples[] = {
		// 2^53 + 1 and 2^53 + 3 between doubles that are two apart.
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740993"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740994"), 0x4340000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740995"), 0x4340000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-9007199254740993"), 0xC340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-9007199254740995"), 0xC340000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740993.0000000001"), 0x4340000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740992.999999999"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740994.999999999"), 0x4340000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740995.0000000001"), 0x4340000000000002ull },
		// The same ties with the decimal point moved by the exponent. The
		// decimals of 19 digits have the exponent -3.
		{ FL_DOUBLE_STRING_UT_LITERAL("9.007199254740993e15"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.9007199254740993e16"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("90071992547409930e-1"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740993000e-3"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9.007199254740995e+15"), 0x4340000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740995000e-3"), 0x4340000000000002ull },
		// The same ties followed by zeros, which makes more than 19 digits.
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740993.00000000000000000000"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740995.00000000000000000000"), 0x4340000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740993.00000000000000000001"), 0x4340000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740992.99999999999999999999"), 0x4340000000000000ull },
		// Halfway between integers in the range where the doubles are the integers.
		{ FL_DOUBLE_STRING_UT_LITERAL("4503599627370496.5"), 0x4330000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("4503599627370497.5"), 0x4330000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("4503599627370498.5"), 0x4330000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("4503599627370499.5"), 0x4330000000000004ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("4503599627370496.4999999999"), 0x4330000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("4503599627370496.5000000001"), 0x4330000000000001ull },
		// Ties with fractions: 2^49 + 2^-4 and 2^49 + 3 * 2^-4, which have 19
		// digits and the smallest exponent that a tie of 19 digits can have,
		// and the decimals one unit in the last digit away from them.
		{ FL_DOUBLE_STRING_UT_LITERAL("562949953421312.0625"), 0x4300000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("562949953421312.1875"), 0x4300000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("562949953421312.0624"), 0x4300000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("562949953421312.0626"), 0x4300000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("562949953421312.1874"), 0x4300000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("562949953421312.1876"), 0x4300000000000002ull },
		// Ties of large integers: 2^54 + 2 and 2^63 + 2^10 and the same with
		// three times the second term, and their neighbours.
		{ FL_DOUBLE_STRING_UT_LITERAL("18014398509481986"), 0x4350000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("18014398509481990"), 0x4350000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("18014398509481987"), 0x4350000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("18014398509481985"), 0x4350000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9223372036854776832"), 0x43E0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9223372036854778880"), 0x43E0000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9223372036854776833"), 0x43E0000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9223372036854776831"), 0x43E0000000000000ull },
		// Ties with the largest exponents: 7 * 10^22 and 10^23, whose odd
		// factors 7 * 5^22 and 5^23 have 54 bits, and the same with more than
		// 19 digits and their neighbours.
		{ FL_DOUBLE_STRING_UT_LITERAL("7e22"), 0x44ADA56A4B0835C0ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("70000000000000000000000"), 0x44ADA56A4B0835C0ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e23"), 0x44B52D02C7E14AF6ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("100000000000000000000000"), 0x44B52D02C7E14AF6ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("100000000000000000000001"), 0x44B52D02C7E14AF7ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("99999999999999999999999"), 0x44B52D02C7E14AF6ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.000000000000000000000000000000000000000000001e23"), 0x44B52D02C7E14AF7ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9.99999999999999999999999999999999999999999999e22"), 0x44B52D02C7E14AF6ull }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlDoubleStringUtVerifyToDoubleSamples(sampleCount, samples, 1, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlDoubleStringUtToDoubleTies_Count");
	FL_UT_CHECK(testDataFailureCount == 0, "FlDoubleStringUtToDoubleTies_TestData");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleTies");
}

// The exact midpoints of adjacent doubles, which have up to 768 significant
// digits, and decimals slightly above and below them. The midpoints are those
// above boundary and pseudo-random significands of the exponents selected by
// FlDoubleStringUtIsMidpointExponentVerified, which include the midpoint of
// zero and the smallest positive double and the midpoint of the largest
// finite double and infinity, and those above the smallest subnormal doubles
// and around the smallest normal double.
static void FlDoubleStringUtToDoubleMidpoints(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint64_t boundarySignificands[] = {
		0x0000000000000ull, 0x0000000000001ull, 0x0000000000002ull, 0x7FFFFFFFFFFFFull, 0x8000000000000ull,
		0x5555555555555ull, 0xAAAAAAAAAAAAAull, 0xFFFFFFFFFFFFEull, 0xFFFFFFFFFFFFFull };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint32_t rawExponent = 0; rawExponent <= FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		if (FlDoubleStringUtIsMidpointExponentVerified(rawExponent))
		{
			uint64_t exponentBits = (uint64_t)rawExponent << FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
			for (size_t n = sizeof(boundarySignificands) / sizeof(boundarySignificands[0]), i = 0; i < n; i++)
			{
				FlDoubleStringUtVerifyMidpoint(exponentBits | boundarySignificands[i], &verifiedCount, &failureCount);
			}
			for (size_t i = 0; i < FL_DOUBLE_STRING_UT_MIDPOINT_RANDOM_SIGNIFICANDS_PER_EXPONENT; i++)
			{
				uint64_t randomValue = FlDoubleStringUtNextRandom(&randomState);
				FlDoubleStringUtVerifyMidpoint(exponentBits | (randomValue & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK), &verifiedCount, &failureCount);
			}
		}
	}
	for (uint64_t bits = 0; bits < FL_DOUBLE_STRING_UT_MIDPOINT_SUBNORMAL_COUNT; bits++)
	{
		FlDoubleStringUtVerifyMidpoint(bits, &verifiedCount, &failureCount);
	}
	for (uint64_t bits = FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS - FL_DOUBLE_STRING_UT_MIDPOINT_NORMAL_BOUNDARY_COUNT; bits <= FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS + FL_DOUBLE_STRING_UT_MIDPOINT_NORMAL_BOUNDARY_COUNT; bits++)
	{
		FlDoubleStringUtVerifyMidpoint(bits, &verifiedCount, &failureCount);
	}
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtToDoubleMidpoints_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleMidpoints");
}

// The limits of the range of a double: the decimals around the values where
// the result becomes infinity and where it becomes zero, exponents that are
// far out of range or do not fit in any integer type, and exponents that are
// cancelled by the position of the decimal point.
static void FlDoubleStringUtToDoubleRangeLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtToDoubleSample samples[] = {
		// The largest finite double and the midpoint of it and 2^1024, about
		// 1.7976931348623158079372897140530341508e+308.
		{ FL_DOUBLE_STRING_UT_LITERAL("1.7976931348623157e308"), 0x7FEFFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.7976931348623158e308"), 0x7FEFFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.797693134862315807937289714053e308"), 0x7FEFFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.797693134862315807937289714054e308"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.7976931348623159e308"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.8e308"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1.8e308"), 0xFFF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e309"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1e309"), 0xFFF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.0000001e316"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e400"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1e400"), 0xFFF0000000000000ull },
		// Exponents that do not fit in 32 bits, in 64 bits and in 128 bits.
		{ FL_DOUBLE_STRING_UT_LITERAL("1e4294967296"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e18446744073709551616"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e99999999999999999999999999999999999999999"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-4294967296"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-18446744073709551616"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1e-99999999999999999999999999999999999999999"), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0e99999999999999999999"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-0e99999999999999999999"), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.000e-99999999999999999999"), 0x0000000000000000ull },
		// The smallest positive double 2^-1074 (about 4.94e-324) and half of
		// it (about 2.4703282292062327209e-324), at and below which the
		// result is zero. The decimals of 19 digits are one unit below and
		// above the half with the smallest exponent that is converted, and
		// the largest decimals of 19 digits of the two smallest exponents.
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-325"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1e-325"), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-400"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1e-400"), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2e-324"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.4703282292062327e-324"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.4703282292062328e-324"), 0x0000000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-2.4703282292062328e-324"), 0x8000000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2470328229206232720e-342"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2470328229206232721e-342"), 0x0000000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9999999999999999999e-343"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9999999999999999999e-342"), 0x0000000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("4.9e-324"), 0x0000000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("5e-324"), 0x0000000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("7.4e-324"), 0x0000000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("7.5e-324"), 0x0000000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9.8e-324"), 0x0000000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-323"), 0x0000000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.48e-323"), 0x0000000000000003ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.5e-323"), 0x0000000000000003ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-7.5e-324"), 0x8000000000000002ull },
		// Around the midpoint of the largest subnormal double and the smallest
		// normal double (about 2.2250738585072011360574097967091319759e-308).
		{ FL_DOUBLE_STRING_UT_LITERAL("2.2250738585072011e-308"), 0x000FFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.2250738585072012e-308"), 0x0010000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.22507385850720113605740979670913e-308"), 0x000FFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.22507385850720113605740979670914e-308"), 0x0010000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.2250738585072014e-308"), 0x0010000000000000ull },
		// Zeros after the decimal point that the exponent cancels.
		{ FL_DOUBLE_STRING_UT_LITERAL("0.00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001e+113"), 0x3FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("10000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000e-112"), 0x3FF0000000000000ull }
	};
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlDoubleStringUtVerifyToDoubleSamples(sampleCount, samples, 1, &verifiedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(verifiedCount == sampleCount, "FlDoubleStringUtToDoubleRangeLimits_Count");

	// The exact midpoints at the two ends of the range, the one of the largest
	// finite double and 2^1024, which has 309 digits, and the one of zero and
	// the smallest positive double, which has 752 digits.
	size_t midpointVerifiedCount = 0;
	FlDoubleStringUtVerifyMidpoint(FL_DOUBLE_STRING_UT_MAX_FINITE_BITS, &midpointVerifiedCount, &failureCount);
	FlDoubleStringUtVerifyMidpoint(0, &midpointVerifiedCount, &failureCount);
	FL_UT_CHECK(midpointVerifiedCount != 0, "FlDoubleStringUtToDoubleRangeLimits_MidpointCount");

	// Hundreds of zeros before and after the digit one, with and without an
	// exponent that cancels them.
	char zeros[FL_DOUBLE_STRING_UT_RANGE_ZERO_COUNT];
	memset(zeros, '0', sizeof(zeros));
	static const char* const formats[] = { "0.%.*s1e%d", "1%.*se-%d", "0.%.*se999", "1%.*s", "0.%.*s1", "-0.%.*s1" };
	static const uint64_t formatBits[] = { 0x3FF0000000000000ull, 0x3FF0000000000000ull, 0x0000000000000000ull, 0x7FF0000000000000ull, 0x0000000000000000ull, 0x8000000000000000ull };
	static const int formatExponents[] = { FL_DOUBLE_STRING_UT_RANGE_ZERO_COUNT + 1, FL_DOUBLE_STRING_UT_RANGE_ZERO_COUNT, 0, 0, 0, 0 };
	size_t formatFailureCount = 0;
	for (size_t n = sizeof(formats) / sizeof(formats[0]), i = 0; i < n; i++)
	{
		char text[FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE];
		int length = snprintf(text, sizeof(text), formats[i], FL_DOUBLE_STRING_UT_RANGE_ZERO_COUNT, zeros, formatExponents[i]);
		if (length <= FL_DOUBLE_STRING_UT_RANGE_ZERO_COUNT || (size_t)length >= sizeof(text))
		{
			formatFailureCount++;
		}
		else
		{
			FlDoubleStringUtToDoubleSample sample = { (size_t)length, text, formatBits[i] };
			FlDoubleStringUtVerifyToDoubleSamples(1, &sample, 1, &verifiedCount, &failureCount, &testDataFailureCount);
		}
	}
	FL_UT_CHECK(formatFailureCount == 0, "FlDoubleStringUtToDoubleRangeLimits_Format");
	FL_UT_CHECK(testDataFailureCount == 0, "FlDoubleStringUtToDoubleRangeLimits_TestData");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleRangeLimits");
}

// Strings of a hundred thousand digits. The result must be exact however
// many digits there are, and the digits far from the beginning still decide
// the rounding of a value next to a midpoint.
static void FlDoubleStringUtToDoubleLongInputs(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtLongSample samples[] = {
		{ "", '9', "", 0x7FF0000000000000ull },
		{ "-", '9', "", 0xFFF0000000000000ull },
		{ "0.", '0', "1", 0x0000000000000000ull },
		{ "-0.", '0', "1", 0x8000000000000000ull },
		{ "1.", '0', "", 0x3FF0000000000000ull },
		{ "", '0', "1", 0x3FF0000000000000ull },
		{ "", '0', "", 0x0000000000000000ull },
		{ "0.", '9', "", 0x3FF0000000000000ull },
		{ "", '1', "e-99999", 0x3FF1C71C71C71C72ull },
		{ "0.", '0', "1e100001", 0x3FF0000000000000ull },
		{ "1", '0', "e-100000", 0x3FF0000000000000ull },
		// 9007199254740993 is the midpoint of the doubles 9007199254740992 and 9007199254740994.
		{ "9007199254740993.", '0', "", 0x4340000000000000ull },
		{ "9007199254740993.", '0', "1", 0x4340000000000001ull },
		{ "9007199254740992.", '9', "", 0x4340000000000000ull },
		{ "9007199254740995.", '0', "", 0x4340000000000002ull },
		{ "9007199254740994.", '9', "", 0x4340000000000001ull }
	};
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	char* text = (char*)malloc(FL_DOUBLE_STRING_UT_LONG_DIGIT_COUNT + FL_DOUBLE_STRING_UT_LONG_EXTRA_SIZE);
	FL_UT_CHECK(text != NULL, "FlDoubleStringUtToDoubleLongInputs_Allocation");
	if (text != NULL)
	{
		for (size_t n = sizeof(samples) / sizeof(samples[0]), i = 0; i < n; i++)
		{
			size_t prefixLength = strlen(samples[i].prefix);
			size_t suffixLength = strlen(samples[i].suffix);
			if (prefixLength + suffixLength <= FL_DOUBLE_STRING_UT_LONG_EXTRA_SIZE)
			{
				memcpy(text, samples[i].prefix, prefixLength);
				memset(text + prefixLength, samples[i].repeatedDigit, FL_DOUBLE_STRING_UT_LONG_DIGIT_COUNT);
				memcpy(text + prefixLength + FL_DOUBLE_STRING_UT_LONG_DIGIT_COUNT, samples[i].suffix, suffixLength);
				FlDoubleStringUtExpectToDouble(prefixLength + FL_DOUBLE_STRING_UT_LONG_DIGIT_COUNT + suffixLength, text, samples[i].expectedBits, &verifiedCount, &failureCount);
			}
		}
		free(text);
	}
	FL_UT_CHECK(verifiedCount == sizeof(samples) / sizeof(samples[0]), "FlDoubleStringUtToDoubleLongInputs_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleLongInputs");
}

// Converts the double with the given bits to a string with FlDoubleToString
// and the string back to a double with FlStringToDouble. The result must have
// the same bits, or be the NaN of FlStringToDouble when the double is a NaN.
static void FlDoubleStringUtVerifyRoundTrip(uint64_t bits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	uint64_t expectedBits = bits;
	if ((bits & FL_DOUBLE_STRING_UT_EXPONENT_MASK) == FL_DOUBLE_STRING_UT_EXPONENT_MASK && (bits & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK) != 0)
	{
		expectedBits = FL_DOUBLE_STRING_UT_NOT_A_NUMBER_BITS;
	}
	char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
	size_t length = FlDoubleStringUtConvert(bits, text);
	if (length == 0)
	{
		(*verifiedCount)++;
		(*failureCount)++;
		return;
	}
	FlDoubleStringUtExpectToDouble(length, text, expectedBits, verifiedCount, failureCount);
}

// Converts the double with the given bits with FlDoubleToString with every
// precision that limits the number of digits and verifies that each string
// gives the double nearest to it, which is not always the double the string
// was written from. Zeros, infinities and NaNs have no digits, so they are not verified.
static void FlDoubleStringUtVerifyLimitedRoundTrip(uint64_t bits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	if (FlDoubleStringUtIsSpecial(bits))
	{
		return;
	}
	for (int precision = FL_DOUBLE_STRING_UT_MIN_PRECISION; precision < FL_DOUBLE_STRING_UNLIMITED_PRECISION; precision++)
	{
		char text[FL_DOUBLE_STRING_UT_TEXT_SIZE];
		size_t length = FlDoubleStringUtConvertWithPrecision(bits, precision, text);
		uint64_t resultBits = FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS;
		int result = FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
		if (length != 0)
		{
			resultBits = FlDoubleStringUtToDoubleBits(length, text);
			if (resultBits != FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS)
			{
				result = FlDoubleStringUtVerifyTextCorrectlyRounded(length, text, resultBits);
			}
		}
		(*verifiedCount)++;
		if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
		{
			if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
			{
				printf("  double bits 0x%016llX precision %d: string \"%s\" gave double bits 0x%016llX and failed check %d\n", (unsigned long long)bits, precision, text, (unsigned long long)resultBits, result);
			}
			(*failureCount)++;
		}
	}
}

// The round trip guarantee: the string that FlDoubleToString writes for a
// double gives back the same double. Verified for bit patterns spread evenly
// over all doubles, for every power of two and its neighbours with both
// signs, for the smallest and the largest subnormal doubles and for runs of
// consecutive doubles that need 17 digits. The strings written with every
// precision that limits the number of digits, for some of the doubles of the
// sweep, must give the doubles nearest to them.
static void FlDoubleStringUtToDoubleRoundTrip(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint64_t specialBits[] = {
		0x0000000000000000ull, 0x8000000000000000ull, 0x7FF0000000000000ull, 0xFFF0000000000000ull,
		0x7FF8000000000000ull, 0xFFF8000000000000ull, 0x7FF0000000000001ull, 0xFFFFFFFFFFFFFFFFull,
		0x0000000000000001ull, 0x8000000000000001ull, 0x000FFFFFFFFFFFFFull, 0x0010000000000000ull,
		0x7FEFFFFFFFFFFFFFull, 0xFFEFFFFFFFFFFFFFull };
	static const uint64_t rangeFirstBits[] = {
		FL_DOUBLE_STRING_UT_ONE_TEN_THOUSANDTH_BITS, FL_DOUBLE_STRING_UT_ONE_THOUSAND_BITS, FL_DOUBLE_STRING_UT_TEN_TO_POWER_16_BITS,
		FL_DOUBLE_STRING_UT_TEN_TO_POWER_16_BITS | FL_DOUBLE_STRING_UT_SIGN_BIT };
	static const uint64_t signBits[] = { 0, FL_DOUBLE_STRING_UT_SIGN_BIT };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t limitedVerifiedCount = 0;
	size_t limitedFailureCount = 0;
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		FlDoubleStringUtVerifyRoundTrip(specialBits[i], &verifiedCount, &failureCount);
	}
	uint64_t bits = 0;
	size_t sweepIndex = 0;
	do
	{
		FlDoubleStringUtVerifyRoundTrip(bits, &verifiedCount, &failureCount);
		if (sweepIndex % FL_DOUBLE_STRING_UT_LIMITED_ROUND_TRIP_INTERVAL == 0)
		{
			FlDoubleStringUtVerifyLimitedRoundTrip(bits, &limitedVerifiedCount, &limitedFailureCount);
		}
		sweepIndex++;
		bits += FL_DOUBLE_STRING_UT_SWEEP_STRIDE;
	} while (bits >= FL_DOUBLE_STRING_UT_SWEEP_STRIDE);
	for (uint64_t rawExponent = 1; rawExponent <= FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint64_t powerOfTwoBits = rawExponent << FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
		for (size_t n = sizeof(signBits) / sizeof(signBits[0]), i = 0; i < n; i++)
		{
			FlDoubleStringUtVerifyRoundTrip((powerOfTwoBits - 1) | signBits[i], &verifiedCount, &failureCount);
			FlDoubleStringUtVerifyRoundTrip(powerOfTwoBits | signBits[i], &verifiedCount, &failureCount);
			FlDoubleStringUtVerifyRoundTrip((powerOfTwoBits + 1) | signBits[i], &verifiedCount, &failureCount);
		}
	}
	for (uint64_t significand = 1; significand <= FL_DOUBLE_STRING_UT_SUBNORMAL_RANGE_COUNT; significand++)
	{
		FlDoubleStringUtVerifyRoundTrip(significand, &verifiedCount, &failureCount);
		FlDoubleStringUtVerifyRoundTrip((FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK + 1 - significand) | FL_DOUBLE_STRING_UT_SIGN_BIT, &verifiedCount, &failureCount);
	}
	for (size_t n = sizeof(rangeFirstBits) / sizeof(rangeFirstBits[0]), i = 0; i < n; i++)
	{
		for (uint64_t offset = 0; offset < FL_DOUBLE_STRING_UT_SEVENTEEN_DIGIT_RANGE_COUNT; offset++)
		{
			FlDoubleStringUtVerifyRoundTrip(rangeFirstBits[i] + offset, &verifiedCount, &failureCount);
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtToDoubleRoundTrip_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleRoundTrip");
	FL_UT_CHECK(limitedVerifiedCount != 0, "FlDoubleStringUtToDoubleRoundTrip_LimitedCount");
	FL_UT_CHECK(limitedFailureCount == 0, "FlDoubleStringUtToDoubleRoundTrip_Limited");
}

// Strings printed with printf must give back the double they were printed
// from: 17 significant digits in scientific notation, the exact value with
// 767 significant digits in scientific notation and the exact value in fixed
// notation, which has up to 309 digits before the decimal point and up to
// 1074 digits after it. This does not depend on FlDoubleToString. The
// printed strings are themselves verified against the exact midpoints.
static void FlDoubleStringUtToDoublePrintfRoundTrip(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const char* const formats[] = { "%.*e", "%.*e", "%.*f" };
	static const int fractionDigitCounts[] = {
		FL_DOUBLE_STRING_UT_ROUND_TRIP_FRACTION_DIGIT_COUNT, FL_DOUBLE_STRING_UT_EXACT_FRACTION_DIGIT_COUNT, FL_DOUBLE_STRING_UT_FIXED_FRACTION_DIGIT_COUNT };
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t printFailureCount = 0;
	size_t testDataFailureCount = 0;
	uint64_t bits = 0;
	do
	{
		if ((bits & FL_DOUBLE_STRING_UT_EXPONENT_MASK) != FL_DOUBLE_STRING_UT_EXPONENT_MASK)
		{
			double value = FlDoubleStringUtFromBits(bits);
			for (size_t n = sizeof(formats) / sizeof(formats[0]), i = 0; i < n; i++)
			{
				char text[FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE];
				int length = snprintf(text, sizeof(text), formats[i], fractionDigitCounts[i], value);
				if (length <= 0 || (size_t)length >= sizeof(text))
				{
					printFailureCount++;
				}
				else
				{
					int testDataResult = FlDoubleStringUtVerifyTextCorrectlyRounded((size_t)length, text, bits);
					if (testDataResult != FL_DOUBLE_STRING_UT_RESULT_OK)
					{
						if (testDataFailureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
						{
							printf("  printf wrote \"%.*s\" for double bits 0x%016llX, which failed check %d\n", (int)((length < FL_DOUBLE_STRING_UT_PRINTED_LENGTH) ? length : FL_DOUBLE_STRING_UT_PRINTED_LENGTH), text, (unsigned long long)bits, testDataResult);
						}
						testDataFailureCount++;
					}
					FlDoubleStringUtExpectToDouble((size_t)length, text, bits, &verifiedCount, &failureCount);
				}
			}
		}
		bits += FL_DOUBLE_STRING_UT_PRINTF_SWEEP_STRIDE;
	} while (bits >= FL_DOUBLE_STRING_UT_PRINTF_SWEEP_STRIDE);
	FL_UT_CHECK(printFailureCount == 0, "FlDoubleStringUtToDoublePrintfRoundTrip_Print");
	FL_UT_CHECK(testDataFailureCount == 0, "FlDoubleStringUtToDoublePrintfRoundTrip_TestData");
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtToDoublePrintfRoundTrip_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoublePrintfRoundTrip");
}

// Pseudo-random decimal strings with one to forty digits, the decimal point
// in a random place or missing, a random sign and a random exponent or none.
// The double must be the one nearest to the decimal, which is verified
// against the exact midpoints around it.
static void FlDoubleStringUtToDoubleRandomDecimals(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint32_t sampleIndex = 0; sampleIndex < FL_DOUBLE_STRING_UT_RANDOM_DECIMAL_COUNT; sampleIndex++)
	{
		char text[FL_DOUBLE_STRING_UT_RANDOM_TEXT_SIZE];
		size_t length = 0;
		uint32_t signChoice = (uint32_t)(FlDoubleStringUtNextRandom(&randomState) % FL_DOUBLE_STRING_UT_RANDOM_SIGN_CHOICES);
		if (signChoice != 0)
		{
			text[length++] = (signChoice == 1) ? '-' : '+';
		}
		// The decimal point is written before the digit with the index
		// pointIndex, after the last digit or not at all.
		uint32_t digitCount = 1 + (uint32_t)(FlDoubleStringUtNextRandom(&randomState) % FL_DOUBLE_STRING_UT_RANDOM_MAX_DIGIT_COUNT);
		uint32_t pointIndex = (uint32_t)(FlDoubleStringUtNextRandom(&randomState) % (digitCount + 2));
		for (uint32_t i = 0; i < digitCount; i++)
		{
			if (i == pointIndex)
			{
				text[length++] = '.';
			}
			text[length++] = (char)('0' + FlDoubleStringUtNextRandom(&randomState) % FL_DOUBLE_STRING_UT_DECIMAL_BASE);
		}
		if (pointIndex == digitCount)
		{
			text[length++] = '.';
		}
		if (FlDoubleStringUtNextRandom(&randomState) % FL_DOUBLE_STRING_UT_RANDOM_EXPONENT_CHOICES != 0)
		{
			int exponent = FL_DOUBLE_STRING_UT_RANDOM_MIN_EXPONENT + (int)(FlDoubleStringUtNextRandom(&randomState) % FL_DOUBLE_STRING_UT_RANDOM_EXPONENT_RANGE);
			const char* exponentFormat = (FlDoubleStringUtNextRandom(&randomState) & 1) ? "e%d" : "E%+d";
			int exponentLength = snprintf(text + length, sizeof(text) - length, exponentFormat, exponent);
			if (exponentLength > 0 && (size_t)exponentLength < sizeof(text) - length)
			{
				length += (size_t)exponentLength;
			}
		}
		uint64_t bits = FlDoubleStringUtToDoubleBits(length, text);
		int result = FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
		if (bits != FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS)
		{
			result = FlDoubleStringUtVerifyTextCorrectlyRounded(length, text, bits);
		}
		verifiedCount++;
		if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
		{
			if (failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
			{
				printf("  string \"%.*s\" gave double bits 0x%016llX and failed check %d\n", (int)length, text, (unsigned long long)bits, result);
			}
			failureCount++;
		}
	}
	FL_UT_CHECK(verifiedCount == FL_DOUBLE_STRING_UT_RANDOM_DECIMAL_COUNT, "FlDoubleStringUtToDoubleRandomDecimals_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleRandomDecimals");
}

// The result must not depend on the floating-point rounding mode of the
// thread. Ties, values next to midpoints and values at the limits of the
// range are converted in every rounding mode and must always be rounded to
// nearest. The rounding mode is restored at the end.
static void FlDoubleStringUtToDoubleRoundingModes(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const FlDoubleStringUtToDoubleSample samples[] = {
		{ FL_DOUBLE_STRING_UT_LITERAL("0.1"), 0x3FB999999999999Aull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-0.1"), 0xBFB999999999999Aull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.3"), 0x3FD3333333333333ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("3.141592653589793"), 0x400921FB54442D18ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e23"), 0x44B52D02C7E14AF6ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1e-23"), 0x3B282DB34012B251ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740993"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740995"), 0x4340000000000002ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-9007199254740993"), 0xC340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740993.00000000000000000001"), 0x4340000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("9007199254740992.99999999999999999999"), 0x4340000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("0.33333333333333333333333333333333333"), 0x3FD5555555555555ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.7976931348623157e308"), 0x7FEFFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.797693134862315807937289714053e308"), 0x7FEFFFFFFFFFFFFFull },
		{ FL_DOUBLE_STRING_UT_LITERAL("1.797693134862315807937289714054e308"), 0x7FF0000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.4703282292062327e-324"), 0x0000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.4703282292062328e-324"), 0x0000000000000001ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("-1e-325"), 0x8000000000000000ull },
		{ FL_DOUBLE_STRING_UT_LITERAL("2.2250738585072011e-308"), 0x000FFFFFFFFFFFFFull }
	};
	static const int roundingModes[] = { FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO, FE_TONEAREST };
	size_t sampleCount = sizeof(samples) / sizeof(samples[0]);
	size_t modeCount = sizeof(roundingModes) / sizeof(roundingModes[0]);
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	size_t modeFailureCount = 0;
	int originalMode = fegetround();
	for (size_t i = 0; i < modeCount; i++)
	{
		if (fesetround(roundingModes[i]) != 0)
		{
			modeFailureCount++;
		}
		else
		{
			FlDoubleStringUtVerifyToDoubleSamples(sampleCount, samples, 0, &verifiedCount, &failureCount, &testDataFailureCount);
		}
	}
	if (fesetround(originalMode) != 0)
	{
		modeFailureCount++;
	}
	// The expected bits are verified in the default rounding mode.
	size_t checkedCount = 0;
	FlDoubleStringUtVerifyToDoubleSamples(sampleCount, samples, 1, &checkedCount, &failureCount, &testDataFailureCount);
	FL_UT_CHECK(modeFailureCount == 0, "FlDoubleStringUtToDoubleRoundingModes_Mode");
	FL_UT_CHECK(fegetround() == originalMode, "FlDoubleStringUtToDoubleRoundingModes_Restored");
	FL_UT_CHECK(verifiedCount == sampleCount * modeCount, "FlDoubleStringUtToDoubleRoundingModes_Count");
	FL_UT_CHECK(testDataFailureCount == 0, "FlDoubleStringUtToDoubleRoundingModes_TestData");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleRoundingModes");
}

// ---------------------------------------------------------------------------
// The decimal precision of double that the C standard requires of FlStringToDouble
// ---------------------------------------------------------------------------

// The C standard states the precision of a conversion from decimal to double
// in three ways. DBL_DIG (5.2.4.2.2) is the number of significant digits of a
// decimal that survives a conversion to double and back to the same number
// of digits. DBL_DECIMAL_DIG, which the C11 standard added, is the number of
// significant digits of a decimal that every double survives a conversion to
// and back. The description of strtod (7.20.1.3 of C99) recommends, and
// Annex F (F.5) requires for IEC 60559 arithmetic, that a decimal of at most
// DECIMAL_DIG significant digits is rounded correctly, and that a decimal of
// more digits gives one of the doubles that the two decimals of DECIMAL_DIG
// digits around it give. This applies to the default rounding mode, to
// nearest, which is the only one that FlStringToDouble uses. FlStringToDouble
// rounds every decimal correctly, which meets all of these requirements, and
// the following tests verify each of them as the standard states it. The
// significand of DBL_MANT_DIG binary digits and the limits of the range that
// <float.h> describes are verified too.
//
// The expected results are computed from exact decimal expansions computed by
// the test, as in FlDoubleStringUtToDoubleMidpoints, and not with strtod, which
// the C standard only recommends to round correctly.

// Given to FlDoubleStringUtVerifyToDoubleDecimalAndCount as the expected bits
// when the result must be verified against the exact midpoints around it.
// These are the bits of a NaN, which FlStringToDouble never returns.
#define FL_DOUBLE_STRING_UT_NEAREST_DOUBLE_BITS 0xFFFFFFFFFFFFFFFFull

// The least number of significant digits for which the two decimals of that
// many digits next to the midpoint between two adjacent doubles are nearer to
// it than to any other midpoint. A unit in the 18th digit is at most 10^-17
// of the midpoint, and the distance from the midpoint to the next midpoint on
// either side is more than half the distance between the two doubles, which
// is more than 2^-54, about 5.6 * 10^-17, of the midpoint. So such a decimal
// below the midpoint must give the lower double and one above it the upper double.
#define FL_DOUBLE_STRING_UT_C_STANDARD_NEAR_MIDPOINT_DIGIT_COUNT 18
// Number of digit counts above DECIMAL_DIG that the midpoints are also cut to.
#define FL_DOUBLE_STRING_UT_C_STANDARD_EXTRA_DIGIT_COUNT 3
// Number of pseudo-random significands of every verified exponent whose midpoints are verified.
#define FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_MIDPOINT_COUNT 2u
// Number of pseudo-random doubles of every exponent whose round trip through decimals is verified.
#define FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_DOUBLE_COUNT 2u
// Number of pseudo-random significands of DBL_DIG digits verified for each
// decimal exponent in the test of DBL_DIG for FlStringToDouble.
#define FL_DOUBLE_STRING_UT_C_STANDARD_TO_DOUBLE_RANDOM_SIGNIFICAND_COUNT 30u
// Distance between the integers verified, an odd number, so that about fifty
// thousand integers with varying last digits are verified, and the number of
// integers verified on each side of every power of two.
#define FL_DOUBLE_STRING_UT_C_STANDARD_INTEGER_STRIDE 180143985091ull
#define FL_DOUBLE_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT 3u
// Size of a decimal written by FlDoubleStringUtWriteSignedDecimal: a sign, the
// decimal and a null character.
#define FL_DOUBLE_STRING_UT_C_STANDARD_TEXT_SIZE (FL_DOUBLE_STRING_UT_TO_DOUBLE_TEXT_SIZE + 2)

// The decimals of DECIMAL_DIG digits and of a few more are cut from exact
// decimal expansions, which have at most FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY digits.
#if DECIMAL_DIG + FL_DOUBLE_STRING_UT_C_STANDARD_EXTRA_DIGIT_COUNT >= FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY
#error "DECIMAL_DIG is too large for the exact decimal expansions of the tests."
#endif

// A decimal d1.d2...dn * 10^exponent, given by its digits as a null
// terminated string and the exponent of its first digit, with the bits of
// the double that it must give.
typedef struct
{
	const char* digits;
	int exponent;
	uint64_t expectedBits;
} FlDoubleStringUtToDoubleDecimalSample;

// A power of ten 10^exponent with the range of the bits of the double that it must give.
typedef struct
{
	int exponent;
	uint64_t minBits;
	uint64_t maxBits;
} FlDoubleStringUtPowerOfTenRangeSample;

// Rounds the exact decimal expansion half to even to digitCount significant
// digits like FlDoubleStringUtRoundExactDecimal, but keeps the zeros at the
// end, so that there are always digitCount digits, and allows more digits
// than a FlDoubleStringUtDecimal holds. The digits of a zero expansion, which
// has no digits, are zeros. Writes the digits to digits and the exponent of
// the first digit to *exponent.
static void FlDoubleStringUtRoundExactDigits(_In_ const FlDoubleStringUtExactDecimal* exact, int digitCount, _Out_writes_(digitCount) char* digits, _Out_ int* exponent)
{
	for (int i = 0; i < digitCount; i++)
	{
		digits[i] = FlDoubleStringUtGetExactDigit(exact, (size_t)i);
	}
	*exponent = exact->exponent;
	char firstRemainingDigit = FlDoubleStringUtGetExactDigit(exact, (size_t)digitCount);
	int hasLaterNonzeroDigit = 0;
	for (size_t i = (size_t)digitCount + 1; i < exact->digitCount; i++)
	{
		if (exact->digits[i] != '0')
		{
			hasLaterNonzeroDigit = 1;
		}
	}
	int roundUp;
	if (firstRemainingDigit != '5')
	{
		roundUp = firstRemainingDigit > '5';
	}
	else if (hasLaterNonzeroDigit)
	{
		roundUp = 1;
	}
	else
	{
		roundUp = (digits[digitCount - 1] - '0') & 1;
	}
	if (roundUp)
	{
		FlDoubleStringUtIncrement(digitCount, digits, exponent);
	}
}

// Writes the decimal (-1)^isNegative * d1.d2...dn * 10^exponent to a null
// terminated string in the given notation of FlDoubleStringUtFormatDecimal.
// Returns the length of the string, or zero when the decimal could not be
// written, in which case the string is empty.
static size_t FlDoubleStringUtWriteSignedDecimal(int notation, int isNegative, size_t digitCount, _In_reads_(digitCount) const char* digits, int exponent, _Out_writes_z_(FL_DOUBLE_STRING_UT_C_STANDARD_TEXT_SIZE) char* text)
{
	size_t signLength = 0;
	if (isNegative)
	{
		text[0] = '-';
		signLength = 1;
	}
	size_t length = FlDoubleStringUtFormatDecimal(notation, digitCount, digits, exponent, text + signLength);
	if (length == 0)
	{
		text[0] = 0;
		return 0;
	}
	text[signLength + length] = 0;
	return signLength + length;
}

// Writes the decimal (-1)^isNegative * d1.d2...dn * 10^exponent in the given
// notation and converts it with FlStringToDouble. When expectedBits is
// FL_DOUBLE_STRING_UT_NEAREST_DOUBLE_BITS, the first digit must not be zero
// and the result must be the double nearest to the decimal, which is verified
// with FlDoubleStringUtVerifyCorrectlyRounded. Otherwise the result must have
// the expected bits. Counts the decimal as verified, and as a failure when a
// check fails, and prints a diagnostic line for the first few failures.
// Returns the bits of the result.
static uint64_t FlDoubleStringUtVerifyToDoubleDecimalAndCount(int notation, int isNegative, size_t digitCount, _In_reads_(digitCount) const char* digits, int exponent, uint64_t expectedBits, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	char text[FL_DOUBLE_STRING_UT_C_STANDARD_TEXT_SIZE];
	size_t length = FlDoubleStringUtWriteSignedDecimal(notation, isNegative, digitCount, digits, exponent, text);
	uint64_t bits = FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS;
	int result = FL_DOUBLE_STRING_UT_RESULT_DECIMAL_TEXT;
	if (length != 0)
	{
		bits = FlDoubleStringUtToDoubleBits(length, text);
		if (bits == FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS)
		{
			result = FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
		}
		else if (expectedBits == FL_DOUBLE_STRING_UT_NEAREST_DOUBLE_BITS)
		{
			result = FlDoubleStringUtVerifyCorrectlyRounded(isNegative, digitCount, digits, exponent, bits);
		}
		else
		{
			result = (bits == expectedBits) ? FL_DOUBLE_STRING_UT_RESULT_OK : FL_DOUBLE_STRING_UT_RESULT_NOT_CORRECTLY_ROUNDED;
		}
	}
	(*verifiedCount)++;
	if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
		{
			int printedLength = (int)((length < FL_DOUBLE_STRING_UT_PRINTED_LENGTH) ? length : FL_DOUBLE_STRING_UT_PRINTED_LENGTH);
			if (expectedBits == FL_DOUBLE_STRING_UT_NEAREST_DOUBLE_BITS)
			{
				printf("  decimal \"%.*s\" gave double bits 0x%016llX and failed check %d\n", printedLength, text, (unsigned long long)bits, result);
			}
			else
			{
				printf("  decimal \"%.*s\" gave double bits 0x%016llX, expected 0x%016llX, check %d\n", printedLength, text, (unsigned long long)bits, (unsigned long long)expectedBits, result);
			}
		}
		(*failureCount)++;
	}
	return bits;
}

// Verifies that every decimal of the table, written in every notation with
// both signs, gives its expected double. The expected bits of the table are
// themselves verified against the exact midpoints around them, and the
// samples whose expected bits are not those of the double nearest to the
// decimal are counted to *testDataFailureCount.
static void FlDoubleStringUtVerifyToDoubleDecimalSamples(size_t sampleCount, _In_reads_(sampleCount) const FlDoubleStringUtToDoubleDecimalSample* samples, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* testDataFailureCount)
{
	for (size_t i = 0; i < sampleCount; i++)
	{
		size_t digitCount = strlen(samples[i].digits);
		int testDataResult = FlDoubleStringUtVerifyCorrectlyRounded(0, digitCount, samples[i].digits, samples[i].exponent, samples[i].expectedBits);
		if (testDataResult != FL_DOUBLE_STRING_UT_RESULT_OK)
		{
			if (*testDataFailureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
			{
				printf("  the expected double bits 0x%016llX of the digits %s with the exponent %d failed check %d\n", (unsigned long long)samples[i].expectedBits, samples[i].digits, samples[i].exponent, testDataResult);
			}
			(*testDataFailureCount)++;
		}
		for (int notation = 0; notation < FL_DOUBLE_STRING_UT_NOTATION_COUNT; notation++)
		{
			for (int isNegative = 0; isNegative <= 1; isNegative++)
			{
				uint64_t signBit = isNegative ? FL_DOUBLE_STRING_UT_SIGN_BIT : 0;
				(void)FlDoubleStringUtVerifyToDoubleDecimalAndCount(notation, isNegative, digitCount, samples[i].digits, samples[i].exponent, samples[i].expectedBits | signBit, verifiedCount, failureCount);
			}
		}
	}
}

// Converts the decimal of the integer, which must not be greater than
// 2^DBL_MANT_DIG, written in the given notation, with FlStringToDouble and
// verifies that it gives the integer exactly.
static void FlDoubleStringUtVerifyToDoubleInteger(uint64_t integer, int notation, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount)
{
	char digits[FL_DOUBLE_STRING_UT_UINT64_MAX_DIGIT_COUNT + 1];
	size_t digitCount = FlDoubleStringUtWriteInteger(integer, digits);
	// The integer has at most DBL_MANT_DIG bits, so the conversion to double is exact.
	(void)FlDoubleStringUtVerifyToDoubleDecimalAndCount(notation, 0, digitCount, digits, (int)digitCount - 1, FlDoubleStringUtToBits((double)integer), verifiedCount, failureCount);
}

// Verifies that the decimal survives a conversion to double with
// FlStringToDouble and back. The decimal is written in the given notation and
// converted, and the exact decimal expansion of the double rounded to the
// number of digits of the decimal must be the decimal again. A decimal of
// fewer than DBL_DIG digits is also a decimal of DBL_DIG digits with zeros at
// its end, so the expansion rounded to every greater number of digits up to
// DBL_DIG must be the decimal too. The rounding back depends neither on
// FlDoubleToString nor on strtod.
//
// A decimal outside the range of normalized doubles is not verified. Whether
// it is in the range is decided exactly by comparing it with the exact
// expansions of DBL_MIN and DBL_MAX.
//
// Returns FL_DOUBLE_STRING_UT_RESULT_OK, FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE
// or the result code of the first failed check.
static int FlDoubleStringUtVerifyToDoubleDecimalPreserved(_In_ const FlDoubleStringUtDecimal* decimal, int notation, _In_ const FlDoubleStringUtExactDecimal* minNormal, _In_ const FlDoubleStringUtExactDecimal* maxFinite)
{
	size_t digitCount = (size_t)decimal->digitCount;
	if (FlDoubleStringUtCompareDecimals(digitCount, decimal->digits, decimal->exponent, minNormal->digitCount, minNormal->digits, minNormal->exponent) < 0 ||
		FlDoubleStringUtCompareDecimals(digitCount, decimal->digits, decimal->exponent, maxFinite->digitCount, maxFinite->digits, maxFinite->exponent) > 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE;
	}
	char text[FL_DOUBLE_STRING_UT_C_STANDARD_TEXT_SIZE];
	size_t length = FlDoubleStringUtWriteSignedDecimal(notation, decimal->isNegative, digitCount, decimal->digits, decimal->exponent, text);
	if (length == 0)
	{
		return FL_DOUBLE_STRING_UT_RESULT_DECIMAL_TEXT;
	}
	uint64_t bits = FlDoubleStringUtToDoubleBits(length, text);
	if (bits == FL_DOUBLE_STRING_UT_CONTRACT_FAILURE_BITS)
	{
		return FL_DOUBLE_STRING_UT_RESULT_CONTRACT;
	}
	if ((int)(bits >> FL_DOUBLE_STRING_UT_SIGN_SHIFT) != decimal->isNegative)
	{
		return FL_DOUBLE_STRING_UT_RESULT_SIGN;
	}
	uint64_t magnitudeBits = bits & ~FL_DOUBLE_STRING_UT_SIGN_BIT;
	if (magnitudeBits == 0 || magnitudeBits >= FL_DOUBLE_STRING_UT_INFINITY_BITS)
	{
		return FL_DOUBLE_STRING_UT_RESULT_NOT_PRESERVED;
	}
	FlDoubleStringUtExactDecimal exact;
	if (!FlDoubleStringUtGetExactDecimal(bits, &exact))
	{
		return FL_DOUBLE_STRING_UT_RESULT_EXPANSION;
	}
	int lastPrecision = (decimal->digitCount > DBL_DIG) ? decimal->digitCount : DBL_DIG;
	for (int precision = decimal->digitCount; precision <= lastPrecision; precision++)
	{
		FlDoubleStringUtDecimal rounded;
		FlDoubleStringUtRoundExactDecimal(&exact, precision, &rounded);
		if (rounded.digitCount != decimal->digitCount || !FlDoubleStringUtDecimalEquals(&rounded, decimal->digits, decimal->exponent))
		{
			return FL_DOUBLE_STRING_UT_RESULT_NOT_PRESERVED;
		}
	}
	return FL_DOUBLE_STRING_UT_RESULT_OK;
}

// Verifies that the decimal survives a conversion to double with
// FlStringToDouble and back, counts the decimal as verified, or as skipped
// when it is outside the range of normalized doubles, and prints a
// diagnostic line for the first few failures.
static void FlDoubleStringUtVerifyToDoublePreservedAndCount(_In_ const FlDoubleStringUtDecimal* decimal, int notation, _In_ const FlDoubleStringUtExactDecimal* minNormal, _In_ const FlDoubleStringUtExactDecimal* maxFinite, _Inout_ size_t* verifiedCount, _Inout_ size_t* skippedCount, _Inout_ size_t* failureCount)
{
	int result = FlDoubleStringUtVerifyToDoubleDecimalPreserved(decimal, notation, minNormal, maxFinite);
	if (result == FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE)
	{
		(*skippedCount)++;
		return;
	}
	(*verifiedCount)++;
	if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
	{
		if (*failureCount < FL_DOUBLE_STRING_UT_MAX_REPORTED_FAILURES)
		{
			char text[FL_DOUBLE_STRING_UT_C_STANDARD_TEXT_SIZE];
			(void)FlDoubleStringUtWriteSignedDecimal(notation, decimal->isNegative, (size_t)decimal->digitCount, decimal->digits, decimal->exponent, text);
			printf("  decimal %s failed check %d\n", text, result);
		}
		(*failureCount)++;
	}
}

// Verifies the round trip of the finite double with the given bits through
// decimals converted with FlStringToDouble. The exact decimal expansion of
// the double rounded half to even to roundTripDigitCount significant digits,
// and to DECIMAL_DIG digits, keeping the zeros at the end, must give back the
// double. These are the decimals of these numbers of digits that are nearest
// to the double. The expansion rounded to one digit less than
// roundTripDigitCount must give the double nearest to it, and
// *lostWithOneDigitLessCount is incremented when that is not the double it
// was rounded from. The digits of a zero are zeros. The decimals are written
// in the notations from the given one on.
static void FlDoubleStringUtVerifyToDoubleRoundTripDigits(uint64_t bits, int roundTripDigitCount, int notation, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* lostWithOneDigitLessCount)
{
	int isNegative = (int)(bits >> FL_DOUBLE_STRING_UT_SIGN_SHIFT);
	int isZero = (bits & ~FL_DOUBLE_STRING_UT_SIGN_BIT) == 0;
	FlDoubleStringUtExactDecimal exact;
	memset(&exact, 0, sizeof(exact));
	if (!isZero && !FlDoubleStringUtGetExactDecimal(bits, &exact))
	{
		printf("  the exact expansion of double bits 0x%016llX could not be computed\n", (unsigned long long)bits);
		(*verifiedCount)++;
		(*failureCount)++;
		return;
	}
	char digits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
	int exponent;
	FlDoubleStringUtRoundExactDigits(&exact, roundTripDigitCount, digits, &exponent);
	(void)FlDoubleStringUtVerifyToDoubleDecimalAndCount(notation, isNegative, (size_t)roundTripDigitCount, digits, exponent, bits, verifiedCount, failureCount);
	FlDoubleStringUtRoundExactDigits(&exact, DECIMAL_DIG, digits, &exponent);
	(void)FlDoubleStringUtVerifyToDoubleDecimalAndCount((notation + 1) % FL_DOUBLE_STRING_UT_NOTATION_COUNT, isNegative, (size_t)DECIMAL_DIG, digits, exponent, bits, verifiedCount, failureCount);
	int lessDigitCount = roundTripDigitCount - 1;
	FlDoubleStringUtRoundExactDigits(&exact, lessDigitCount, digits, &exponent);
	uint64_t lessBits = FlDoubleStringUtVerifyToDoubleDecimalAndCount((notation + 2) % FL_DOUBLE_STRING_UT_NOTATION_COUNT, isNegative, (size_t)lessDigitCount, digits, exponent,
		isZero ? bits : FL_DOUBLE_STRING_UT_NEAREST_DOUBLE_BITS, verifiedCount, failureCount);
	if (lessBits != bits)
	{
		(*lostWithOneDigitLessCount)++;
	}
}

// Verifies the rounding of the decimals next to the midpoint between the
// double with the given bits, which must be finite and not negative, and the
// next double above it, with the given sign. For every number of digits n
// from one to FL_DOUBLE_STRING_UT_C_STANDARD_EXTRA_DIGIT_COUNT more than
// DECIMAL_DIG, the midpoint is cut to n digits, with zeros appended when it
// has fewer, and the decimal one unit greater in the last of the n digits is
// formed. These are the two decimals of n digits nearest to the midpoint on
// either side, or the midpoint itself and the decimal above it. The midpoint
// must give the double with the even significand. From
// FL_DOUBLE_STRING_UT_C_STANDARD_NEAR_MIDPOINT_DIGIT_COUNT digits on, a
// decimal below the midpoint must give the lower double and one above it the
// upper double. The results for fewer digits are verified against the exact
// midpoints around them. The decimals are written in the notations from the
// given one on. *tieCount is incremented for every conversion of a midpoint
// of at most DECIMAL_DIG digits.
static void FlDoubleStringUtVerifyToDoubleMidpointDigits(uint64_t lowerBits, int isNegative, int notation, _Inout_ size_t* verifiedCount, _Inout_ size_t* failureCount, _Inout_ size_t* tieCount)
{
	char midpointDigits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
	int midpointExponent;
	size_t midpointDigitCount = FlDoubleStringUtGetMidpointDigits(lowerBits, midpointDigits, &midpointExponent);
	if (midpointDigitCount == 0)
	{
		printf("  the midpoint above double bits 0x%016llX could not be computed\n", (unsigned long long)lowerBits);
		(*verifiedCount)++;
		(*failureCount)++;
		return;
	}
	uint64_t signBit = isNegative ? FL_DOUBLE_STRING_UT_SIGN_BIT : 0;
	uint64_t upperBits = lowerBits + 1;
	uint64_t evenBits = (lowerBits & 1) ? upperBits : lowerBits;
	size_t lastDigitCount = (size_t)DECIMAL_DIG + FL_DOUBLE_STRING_UT_C_STANDARD_EXTRA_DIGIT_COUNT;
	for (size_t digitCount = 1; digitCount <= lastDigitCount; digitCount++)
	{
		char cutDigits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
		size_t copiedDigitCount = (digitCount < midpointDigitCount) ? digitCount : midpointDigitCount;
		memcpy(cutDigits, midpointDigits, copiedDigitCount);
		memset(cutDigits + copiedDigitCount, '0', digitCount - copiedDigitCount);
		char aboveDigits[FL_DOUBLE_STRING_UT_EXACT_DIGIT_CAPACITY];
		memcpy(aboveDigits, cutDigits, digitCount);
		int aboveExponent = midpointExponent;
		FlDoubleStringUtIncrement((int)digitCount, aboveDigits, &aboveExponent);

		int isMidpoint = digitCount >= midpointDigitCount;
		int isNearMidpoint = digitCount >= FL_DOUBLE_STRING_UT_C_STANDARD_NEAR_MIDPOINT_DIGIT_COUNT;
		uint64_t cutExpectedBits = FL_DOUBLE_STRING_UT_NEAREST_DOUBLE_BITS;
		if (isMidpoint)
		{
			cutExpectedBits = evenBits | signBit;
		}
		else if (isNearMidpoint)
		{
			cutExpectedBits = lowerBits | signBit;
		}
		uint64_t aboveExpectedBits = isNearMidpoint ? (upperBits | signBit) : FL_DOUBLE_STRING_UT_NEAREST_DOUBLE_BITS;
		int cutNotation = (int)(((size_t)notation + digitCount) % FL_DOUBLE_STRING_UT_NOTATION_COUNT);
		int aboveNotation = (cutNotation + 1) % FL_DOUBLE_STRING_UT_NOTATION_COUNT;
		(void)FlDoubleStringUtVerifyToDoubleDecimalAndCount(cutNotation, isNegative, digitCount, cutDigits, midpointExponent, cutExpectedBits, verifiedCount, failureCount);
		(void)FlDoubleStringUtVerifyToDoubleDecimalAndCount(aboveNotation, isNegative, digitCount, aboveDigits, aboveExponent, aboveExpectedBits, verifiedCount, failureCount);
		if (isMidpoint && digitCount <= (size_t)DECIMAL_DIG)
		{
			(*tieCount)++;
		}
	}
}

// The characteristics of double in <float.h> (5.2.4.2.2) given as decimals.
// The decimal values that the C standard lists for DBL_MAX, DBL_MIN and
// DBL_EPSILON of the IEC 60559 double format, and for DBL_TRUE_MIN, which the
// C11 standard added, give the doubles of the macros, and so do the values
// that Visual Studio and GCC define them with. 1 + DBL_EPSILON is the least
// double greater than 1, and the decimals halfway between the doubles next
// to 1 and right next to these ties are rounded correctly, also when they
// differ from a tie only in the 55th significant digit. 10^DBL_MIN_10_EXP is
// a normalized double and 10^DBL_MAX_10_EXP a finite double, and the powers
// of ten just outside these limits are not.
static void FlDoubleStringUtToDoubleCStandardLimits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// The decimals of the macros as the C standard lists them for the IEC
	// 60559 double format, with 17 digits as Visual Studio defines them and
	// with 36 digits as GCC defines them.
	static const FlDoubleStringUtKnownValue macroSamples[] = {
		{ DBL_MAX, "1.7976931348623157E+308" },
		{ DBL_MIN, "2.2250738585072014E-308" },
		{ DBL_EPSILON, "2.2204460492503131E-16" },
		{ DBL_MAX, "1.7976931348623158e+308" },
		{ DBL_MIN, "2.2250738585072014e-308" },
		{ DBL_EPSILON, "2.2204460492503131e-016" },
		{ DBL_MAX, "1.79769313486231570814527423731704357e+308" },
		{ DBL_MIN, "2.22507385850720138309023271733240406e-308" },
		{ DBL_EPSILON, "2.22044604925031308084726333618164062e-16" },
#ifdef DBL_TRUE_MIN
		{ DBL_TRUE_MIN, "4.9406564584124654E-324" },
		{ DBL_TRUE_MIN, "4.9406564584124654e-324" },
		{ DBL_TRUE_MIN, "4.94065645841246544176568792868221372e-324" },
#endif // DBL_TRUE_MIN
		// 1 + DBL_EPSILON, the least double greater than 1.
		{ 1.0 + DBL_EPSILON, "1.0000000000000002" }
	};
	// Decimals around 1, where the doubles are DBL_EPSILON apart above 1 and
	// DBL_EPSILON / 2 apart below it: 1 + DBL_EPSILON / 2, halfway between 1
	// and 1 + DBL_EPSILON, 1 + 3 * DBL_EPSILON / 2, halfway between
	// 1 + DBL_EPSILON and 1 + 2 * DBL_EPSILON, and 1 - DBL_EPSILON / 4,
	// halfway between 1 - DBL_EPSILON / 2 and 1, each followed by the decimals
	// one unit in the 55th digit above and below it.
	static const FlDoubleStringUtToDoubleDecimalSample decimalSamples[] = {
		{ "100000000000000011102230246251565404236316680908203125", 0, 0x3FF0000000000000ull },
		{ "1000000000000000111022302462515654042363166809082031251", 0, 0x3FF0000000000001ull },
		{ "1000000000000000111022302462515654042363166809082031249", 0, 0x3FF0000000000000ull },
		{ "100000000000000033306690738754696212708950042724609375", 0, 0x3FF0000000000002ull },
		{ "1000000000000000333066907387546962127089500427246093751", 0, 0x3FF0000000000002ull },
		{ "1000000000000000333066907387546962127089500427246093749", 0, 0x3FF0000000000001ull },
		{ "999999999999999944488848768742172978818416595458984375", -1, 0x3FF0000000000000ull },
		{ "9999999999999999444888487687421729788184165954589843751", -1, 0x3FF0000000000000ull },
		{ "9999999999999999444888487687421729788184165954589843749", -1, 0x3FEFFFFFFFFFFFFFull }
	};
	static const FlDoubleStringUtPowerOfTenRangeSample powerSamples[] = {
		// 10^(DBL_MIN_10_EXP - 1) is less than DBL_MIN and greater than zero.
		{ DBL_MIN_10_EXP - 1, 0x0000000000000001ull, FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS - 1 },
		// 10^DBL_MIN_10_EXP is a normalized double.
		{ DBL_MIN_10_EXP, FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS, FL_DOUBLE_STRING_UT_MAX_FINITE_BITS },
		// 10^DBL_MAX_10_EXP is a finite double.
		{ DBL_MAX_10_EXP, FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS, FL_DOUBLE_STRING_UT_MAX_FINITE_BITS },
		// 10^(DBL_MAX_10_EXP + 1) is greater than DBL_MAX and gives infinity.
		{ DBL_MAX_10_EXP + 1, FL_DOUBLE_STRING_UT_INFINITY_BITS, FL_DOUBLE_STRING_UT_INFINITY_BITS }
	};
	// The significant digits of a power of ten.
	static const char powerOfTenDigits[] = "1";

	size_t macroFailureCount = 0;
	for (size_t n = sizeof(macroSamples) / sizeof(macroSamples[0]), i = 0; i < n; i++)
	{
		size_t length = strlen(macroSamples[i].expected);
		uint64_t bits = FlDoubleStringUtToDoubleBits(length, macroSamples[i].expected);
		uint64_t expectedBits = FlDoubleStringUtToBits(macroSamples[i].value);
		if (bits != expectedBits)
		{
			FlDoubleStringUtPrintToDoubleFailure("FlStringToDouble", length, macroSamples[i].expected, bits, expectedBits);
			macroFailureCount++;
		}
	}
	FL_UT_CHECK(macroFailureCount == 0, "FlDoubleStringUtToDoubleCStandardLimits_Macros");

	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlDoubleStringUtVerifyToDoubleDecimalSamples(sizeof(decimalSamples) / sizeof(decimalSamples[0]), decimalSamples, &verifiedCount, &failureCount, &testDataFailureCount);
	size_t rangeFailureCount = 0;
	for (size_t n = sizeof(powerSamples) / sizeof(powerSamples[0]), i = 0; i < n; i++)
	{
		for (int notation = 0; notation < FL_DOUBLE_STRING_UT_NOTATION_COUNT; notation++)
		{
			uint64_t bits = FlDoubleStringUtVerifyToDoubleDecimalAndCount(notation, 0, sizeof(powerOfTenDigits) - 1, powerOfTenDigits, powerSamples[i].exponent, FL_DOUBLE_STRING_UT_NEAREST_DOUBLE_BITS, &verifiedCount, &failureCount);
			if (bits < powerSamples[i].minBits || bits > powerSamples[i].maxBits)
			{
				printf("  1e%d gave double bits 0x%016llX, expected 0x%016llX to 0x%016llX\n", powerSamples[i].exponent, (unsigned long long)bits, (unsigned long long)powerSamples[i].minBits, (unsigned long long)powerSamples[i].maxBits);
				rangeFailureCount++;
			}
		}
	}
	FL_UT_CHECK(testDataFailureCount == 0, "FlDoubleStringUtToDoubleCStandardLimits_TestData");
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtToDoubleCStandardLimits_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleCStandardLimits");
	FL_UT_CHECK(rangeFailureCount == 0, "FlDoubleStringUtToDoubleCStandardLimits_Range");
}

// DBL_MANT_DIG: the significand of a double has DBL_MANT_DIG binary digits,
// so every integer of at most DBL_MANT_DIG bits is a double and its decimal
// must give it exactly. Verified for integers spread evenly from zero to
// 2^DBL_MANT_DIG, for the integers next to every power of two up to it and
// for pseudo-random integers of every number of bits, in all notations. Of
// the integers after 2^DBL_MANT_DIG only the even ones are doubles, and the
// odd ones, which are halfway between two doubles, must give the one with the
// even significand.
static void FlDoubleStringUtToDoubleCStandardSignificandDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// 2^DBL_MANT_DIG - 1, 2^DBL_MANT_DIG and the integers after it.
	static const FlDoubleStringUtToDoubleDecimalSample samples[] = {
		{ "9007199254740991", 15, 0x433FFFFFFFFFFFFFull },
		{ "9007199254740992", 15, 0x4340000000000000ull },
		{ "9007199254740993", 15, 0x4340000000000000ull },
		{ "9007199254740994", 15, 0x4340000000000001ull },
		{ "9007199254740995", 15, 0x4340000000000002ull },
		{ "9007199254740996", 15, 0x4340000000000002ull },
		{ "9007199254740997", 15, 0x4340000000000002ull },
		{ "9007199254740998", 15, 0x4340000000000003ull },
		{ "9007199254740999", 15, 0x4340000000000004ull }
	};
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t testDataFailureCount = 0;
	FlDoubleStringUtVerifyToDoubleDecimalSamples(sizeof(samples) / sizeof(samples[0]), samples, &verifiedCount, &failureCount, &testDataFailureCount);
	uint64_t integerLimit = 1ull << DBL_MANT_DIG;
	uint32_t integerIndex = 0;
	for (uint64_t integer = 0; integer <= integerLimit; integer += FL_DOUBLE_STRING_UT_C_STANDARD_INTEGER_STRIDE)
	{
		FlDoubleStringUtVerifyToDoubleInteger(integer, (int)(integerIndex % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount);
		integerIndex++;
	}
	for (int power = 0; power <= DBL_MANT_DIG; power++)
	{
		uint64_t powerOfTwo = 1ull << power;
		for (uint64_t offset = 0; offset <= 2 * FL_DOUBLE_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT; offset++)
		{
			// The integers from FL_DOUBLE_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT
			// below the power of two to as many above it that are not negative
			// and not greater than 2^DBL_MANT_DIG.
			if (powerOfTwo + offset >= FL_DOUBLE_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT)
			{
				uint64_t integer = powerOfTwo + offset - FL_DOUBLE_STRING_UT_C_STANDARD_INTEGER_NEIGHBOUR_COUNT;
				if (integer <= integerLimit)
				{
					FlDoubleStringUtVerifyToDoubleInteger(integer, (int)(integerIndex % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount);
					integerIndex++;
				}
			}
		}
	}
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint32_t i = 0; i < FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_INTEGER_COUNT; i++)
	{
		// A pseudo-random number of bits, so that integers of every magnitude are verified.
		int bitCount = (int)(FlDoubleStringUtNextRandom(&randomState) % (DBL_MANT_DIG + 1));
		uint64_t integer = FlDoubleStringUtNextRandom(&randomState) & ((1ull << bitCount) - 1);
		FlDoubleStringUtVerifyToDoubleInteger(integer, (int)(integerIndex % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount);
		integerIndex++;
	}
	FL_UT_CHECK(testDataFailureCount == 0, "FlDoubleStringUtToDoubleCStandardSignificandDigits_TestData");
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtToDoubleCStandardSignificandDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleCStandardSignificandDigits");
}

// DBL_DIG: a decimal of at most DBL_DIG significant digits in the range of
// normalized doubles survives a conversion to double with FlStringToDouble
// and back. The decimals are written in all notations: for every decimal
// exponent from DBL_MIN_10_EXP - 1, whose decade contains DBL_MIN, to
// DBL_MAX_10_EXP, whose decade contains DBL_MAX, every decimal of up to
// FL_DOUBLE_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT significant digits,
// the smallest and the largest significands of DBL_DIG digits and
// pseudo-random significands of DBL_DIG digits, in alternating signs. The
// decimals of the decades at the two ends that are outside the range are
// skipped. Decimals of DBL_DIG digits next to DBL_MIN and DBL_MAX verify
// where the range ends. Finally the check is shown to be able to fail: of
// decimals of one digit more than DBL_DIG, some do not survive.
static void FlDoubleStringUtToDoubleCStandardDecimalDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	// Decimals of DBL_DIG digits next to DBL_MIN, 2.2250738585072014e-308,
	// and next to DBL_MAX, 1.7976931348623157e+308, and whether they are in the range.
	static const FlDoubleStringUtCStandardDecimalSample limitSamples[] = {
		{ 222507385850720ull, DBL_MIN_10_EXP - 1, FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE },
		{ 222507385850721ull, DBL_MIN_10_EXP - 1, FL_DOUBLE_STRING_UT_RESULT_OK },
		{ 222507385850722ull, DBL_MIN_10_EXP - 1, FL_DOUBLE_STRING_UT_RESULT_OK },
		{ 179769313486230ull, DBL_MAX_10_EXP, FL_DOUBLE_STRING_UT_RESULT_OK },
		{ 179769313486231ull, DBL_MAX_10_EXP, FL_DOUBLE_STRING_UT_RESULT_OK },
		{ 179769313486232ull, DBL_MAX_10_EXP, FL_DOUBLE_STRING_UT_RESULT_OUT_OF_RANGE }
	};
	FlDoubleStringUtExactDecimal minNormal;
	FlDoubleStringUtExactDecimal maxFinite;
	memset(&minNormal, 0, sizeof(minNormal));
	memset(&maxFinite, 0, sizeof(maxFinite));
	int hasRange = FlDoubleStringUtGetExactDecimal(FL_DOUBLE_STRING_UT_MIN_NORMAL_BITS, &minNormal) && FlDoubleStringUtGetExactDecimal(FL_DOUBLE_STRING_UT_MAX_FINITE_BITS, &maxFinite);
	FL_UT_CHECK(hasRange, "FlDoubleStringUtToDoubleCStandardDecimalDigits_Range");
	if (!hasRange)
	{
		return;
	}
	uint64_t smallestShortSignificand = FlDoubleStringUtGetPowerOfTen(FL_DOUBLE_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT - 1);
	uint64_t largestShortSignificand = FlDoubleStringUtGetPowerOfTen(FL_DOUBLE_STRING_UT_C_STANDARD_ALL_DECIMALS_DIGIT_COUNT) - 1;
	uint64_t smallestSignificand = FlDoubleStringUtGetPowerOfTen(DBL_DIG - 1);
	uint64_t largestSignificand = FlDoubleStringUtGetPowerOfTen(DBL_DIG) - 1;
	size_t verifiedCount = 0;
	size_t skippedCount = 0;
	size_t failureCount = 0;
	// The sign alternates with every decimal and the notation changes every two decimals.
	uint32_t sampleIndex = 0;
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (int exponent = DBL_MIN_10_EXP - 1; exponent <= DBL_MAX_10_EXP; exponent++)
	{
		FlDoubleStringUtDecimal decimal;
		for (uint64_t significand = smallestShortSignificand; significand <= largestShortSignificand; significand++)
		{
			FlDoubleStringUtMakeDecimal((int)(sampleIndex & 1), significand, exponent, &decimal);
			FlDoubleStringUtVerifyToDoublePreservedAndCount(&decimal, (int)((sampleIndex >> 1) % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
		for (uint64_t offset = 0; offset < FL_DOUBLE_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT; offset++)
		{
			FlDoubleStringUtMakeDecimal((int)(sampleIndex & 1), smallestSignificand + offset, exponent, &decimal);
			FlDoubleStringUtVerifyToDoublePreservedAndCount(&decimal, (int)((sampleIndex >> 1) % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
			FlDoubleStringUtMakeDecimal((int)(sampleIndex & 1), largestSignificand - offset, exponent, &decimal);
			FlDoubleStringUtVerifyToDoublePreservedAndCount(&decimal, (int)((sampleIndex >> 1) % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
		for (uint32_t i = 0; i < FL_DOUBLE_STRING_UT_C_STANDARD_TO_DOUBLE_RANDOM_SIGNIFICAND_COUNT; i++)
		{
			uint64_t significand = smallestSignificand + FlDoubleStringUtNextRandom(&randomState) % (largestSignificand - smallestSignificand + 1);
			FlDoubleStringUtMakeDecimal((int)(sampleIndex & 1), significand, exponent, &decimal);
			FlDoubleStringUtVerifyToDoublePreservedAndCount(&decimal, (int)((sampleIndex >> 1) % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite, &verifiedCount, &skippedCount, &failureCount);
			sampleIndex++;
		}
	}
	// Only decimals of the decades at the two ends of the range can be outside it.
	size_t decimalsPerExponent = (size_t)(largestShortSignificand - smallestShortSignificand + 1) +
		2 * (size_t)FL_DOUBLE_STRING_UT_C_STANDARD_BOUNDARY_SIGNIFICAND_COUNT + FL_DOUBLE_STRING_UT_C_STANDARD_TO_DOUBLE_RANDOM_SIGNIFICAND_COUNT;
	FL_UT_CHECK(verifiedCount != 0 && skippedCount < 2 * decimalsPerExponent, "FlDoubleStringUtToDoubleCStandardDecimalDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleCStandardDecimalDigits");

	for (size_t n = sizeof(limitSamples) / sizeof(limitSamples[0]), i = 0; i < n; i++)
	{
		for (int isNegative = 0; isNegative <= 1; isNegative++)
		{
			for (int notation = 0; notation < FL_DOUBLE_STRING_UT_NOTATION_COUNT; notation++)
			{
				FlDoubleStringUtDecimal decimal;
				FlDoubleStringUtMakeDecimal(isNegative, limitSamples[i].significand, limitSamples[i].exponent, &decimal);
				int result = FlDoubleStringUtVerifyToDoubleDecimalPreserved(&decimal, notation, &minNormal, &maxFinite);
				if (result != limitSamples[i].expectedResult)
				{
					char text[FL_DOUBLE_STRING_UT_C_STANDARD_TEXT_SIZE];
					(void)FlDoubleStringUtWriteSignedDecimal(notation, isNegative, (size_t)decimal.digitCount, decimal.digits, decimal.exponent, text);
					printf("  decimal %s gave result %d, expected %d\n", text, result, limitSamples[i].expectedResult);
				}
				FL_UT_CHECK(result == limitSamples[i].expectedResult, "FlDoubleStringUtToDoubleCStandardDecimalDigits_RangeLimits");
			}
		}
	}

	// The decimals of up to DBL_DIG digits among the collision decimals must
	// survive and some of the ones with more digits must not.
	size_t notPreservedCount = 0;
	size_t collisionFailureCount = 0;
	for (uint64_t offset = 0; offset < FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_COUNT; offset++)
	{
		// One unit in the last of the 16 digits is FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_STEP.
		FlDoubleStringUtDecimal decimal;
		FlDoubleStringUtMakeDecimal(0, FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_SIGNIFICAND + offset, FL_DOUBLE_STRING_UT_C_STANDARD_COLLISION_EXPONENT, &decimal);
		int result = FlDoubleStringUtVerifyToDoubleDecimalPreserved(&decimal, (int)(offset % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &minNormal, &maxFinite);
		if (result == FL_DOUBLE_STRING_UT_RESULT_NOT_PRESERVED && decimal.digitCount > DBL_DIG)
		{
			notPreservedCount++;
		}
		else if (result != FL_DOUBLE_STRING_UT_RESULT_OK)
		{
			collisionFailureCount++;
		}
	}
	FL_UT_CHECK(collisionFailureCount == 0, "FlDoubleStringUtToDoubleCStandardDecimalDigits_Collisions");
	FL_UT_CHECK(notPreservedCount != 0, "FlDoubleStringUtToDoubleCStandardDecimalDigits_Sensitivity");
}

// DBL_DECIMAL_DIG: every double survives a conversion to a decimal of
// DBL_DECIMAL_DIG significant digits and back with FlStringToDouble, and so
// it does with DECIMAL_DIG digits of C99. The decimal is the one of that many
// digits that is nearest to the exact value of the double, with a tie
// rounded to the even last digit. The test rounds it from the exact expansion
// of the double, so it does not depend on FlDoubleToString. The decimals of
// one digit less must give the doubles nearest to them, and some of them do
// not give back the double they were rounded from, which shows that
// DBL_DECIMAL_DIG digits are needed and that the check can fail. Verified for
// zeros, the limits of the range, bit patterns spread evenly over all
// doubles and boundary and pseudo-random significands of every exponent, in
// all notations.
static void FlDoubleStringUtToDoubleCStandardRoundTripDigits(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	static const uint64_t specialBits[] = {
		// Zeros.
		0x0000000000000000ull, 0x8000000000000000ull,
		// The smallest and the largest subnormal doubles, DBL_MIN and DBL_MAX.
		0x0000000000000001ull, 0x800FFFFFFFFFFFFFull, 0x0010000000000000ull, 0xFFEFFFFFFFFFFFFFull,
		// Doubles whose shortest strings have 17 digits: 0.00010000000000000002 and -1.0000000000000002e+16.
		0x3F1A36E2EB1C432Eull, 0xC341C37937E08001ull };
	int roundTripDigitCount = FlDoubleStringUtGetRoundTripDigitCount();
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t lostWithOneDigitLessCount = 0;
	uint32_t doubleIndex = 0;
	for (size_t n = sizeof(specialBits) / sizeof(specialBits[0]), i = 0; i < n; i++)
	{
		FlDoubleStringUtVerifyToDoubleRoundTripDigits(specialBits[i], roundTripDigitCount, (int)(doubleIndex % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
		doubleIndex++;
	}
	uint64_t sweepBits = 0;
	do
	{
		// Infinities and NaNs have no decimal digits.
		if ((sweepBits & FL_DOUBLE_STRING_UT_EXPONENT_MASK) != FL_DOUBLE_STRING_UT_EXPONENT_MASK)
		{
			FlDoubleStringUtVerifyToDoubleRoundTripDigits(sweepBits, roundTripDigitCount, (int)(doubleIndex % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
			doubleIndex++;
		}
		sweepBits += FL_DOUBLE_STRING_UT_C_STANDARD_ROUND_TRIP_SWEEP_STRIDE;
	} while (sweepBits >= FL_DOUBLE_STRING_UT_C_STANDARD_ROUND_TRIP_SWEEP_STRIDE);
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint64_t rawExponent = 0; rawExponent <= FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		uint64_t exponentBits = rawExponent << FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
		uint64_t signBit = (rawExponent & 1) ? FL_DOUBLE_STRING_UT_SIGN_BIT : 0;
		for (size_t n = sizeof(FlDoubleStringUtCStandardBoundarySignificands) / sizeof(FlDoubleStringUtCStandardBoundarySignificands[0]), i = 0; i < n; i++)
		{
			FlDoubleStringUtVerifyToDoubleRoundTripDigits(exponentBits | FlDoubleStringUtCStandardBoundarySignificands[i] | signBit, roundTripDigitCount, (int)(doubleIndex % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
			doubleIndex++;
		}
		for (uint32_t i = 0; i < FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_DOUBLE_COUNT; i++)
		{
			uint64_t randomValue = FlDoubleStringUtNextRandom(&randomState);
			uint64_t bits = exponentBits | (randomValue & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK) | (randomValue & FL_DOUBLE_STRING_UT_SIGN_BIT);
			FlDoubleStringUtVerifyToDoubleRoundTripDigits(bits, roundTripDigitCount, (int)(doubleIndex % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &lostWithOneDigitLessCount);
			doubleIndex++;
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtToDoubleCStandardRoundTripDigits_Count");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleCStandardRoundTripDigits");
	FL_UT_CHECK(lostWithOneDigitLessCount != 0, "FlDoubleStringUtToDoubleCStandardRoundTripDigits_OneDigitLess");
}

// DECIMAL_DIG: a decimal of at most DECIMAL_DIG significant digits converts
// to the double nearest to it, and a decimal halfway between two adjacent
// doubles to the one with the even significand. The hardest decimals to round
// are the ones nearest to the midpoints between doubles, so for every number
// of digits up to DECIMAL_DIG the decimals next to the midpoints are verified
// with FlDoubleStringUtVerifyToDoubleMidpointDigits, including the midpoints
// themselves when they have at most that many digits. A decimal of more than
// DECIMAL_DIG digits is only required to give one of the doubles that the two
// decimals of DECIMAL_DIG digits around it give. Rounding it correctly gives
// one of them, and FlStringToDouble is documented to round every decimal
// correctly, so the decimals of a few more digits than DECIMAL_DIG are
// verified for correct rounding too. Verified for the midpoints above
// boundary and pseudo-random significands of the exponents selected by
// FlDoubleStringUtIsMidpointExponentVerified, which include the midpoint
// between zero and the smallest positive double and the one between DBL_MAX
// and 2^1024, in alternating signs.
static void FlDoubleStringUtToDoubleCStandardCorrectRounding(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	size_t verifiedCount = 0;
	size_t failureCount = 0;
	size_t tieCount = 0;
	// The sign alternates with every midpoint and the first notation changes every two midpoints.
	uint32_t midpointIndex = 0;
	uint64_t randomState = FL_DOUBLE_STRING_UT_RANDOM_SEED;
	for (uint32_t rawExponent = 0; rawExponent <= FL_DOUBLE_STRING_UT_MAX_FINITE_RAW_EXPONENT; rawExponent++)
	{
		if (FlDoubleStringUtIsMidpointExponentVerified(rawExponent))
		{
			uint64_t exponentBits = (uint64_t)rawExponent << FL_DOUBLE_STRING_UT_SIGNIFICAND_BIT_COUNT;
			for (size_t n = sizeof(FlDoubleStringUtCStandardBoundarySignificands) / sizeof(FlDoubleStringUtCStandardBoundarySignificands[0]), i = 0; i < n; i++)
			{
				FlDoubleStringUtVerifyToDoubleMidpointDigits(exponentBits | FlDoubleStringUtCStandardBoundarySignificands[i], (int)(midpointIndex & 1), (int)((midpointIndex >> 1) % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &tieCount);
				midpointIndex++;
			}
			for (uint32_t i = 0; i < FL_DOUBLE_STRING_UT_C_STANDARD_RANDOM_MIDPOINT_COUNT; i++)
			{
				uint64_t randomValue = FlDoubleStringUtNextRandom(&randomState);
				FlDoubleStringUtVerifyToDoubleMidpointDigits(exponentBits | (randomValue & FL_DOUBLE_STRING_UT_SIGNIFICAND_MASK), (int)(midpointIndex & 1), (int)((midpointIndex >> 1) % FL_DOUBLE_STRING_UT_NOTATION_COUNT), &verifiedCount, &failureCount, &tieCount);
				midpointIndex++;
			}
		}
	}
	FL_UT_CHECK(verifiedCount != 0, "FlDoubleStringUtToDoubleCStandardCorrectRounding_Count");
	FL_UT_CHECK(tieCount != 0, "FlDoubleStringUtToDoubleCStandardCorrectRounding_Ties");
	FL_UT_CHECK(failureCount == 0, "FlDoubleStringUtToDoubleCStandardCorrectRounding");
}

void FlDoubleStringUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
{
	FL_UT_RUN_CASE(FlDoubleStringUtExactArithmetic);
	FL_UT_RUN_CASE(FlDoubleStringUtGrammarParser);
	FL_UT_RUN_CASE(FlDoubleStringUtKnownBitPatterns);
	FL_UT_RUN_CASE(FlDoubleStringUtKnownValues);
	FL_UT_RUN_CASE(FlDoubleStringUtSeventeenDigitStrings);
	FL_UT_RUN_CASE(FlDoubleStringUtSixteenDigitStrings);
	FL_UT_RUN_CASE(FlDoubleStringUtSeventeenDigitRanges);
	FL_UT_RUN_CASE(FlDoubleStringUtSpecialValues);
	FL_UT_RUN_CASE(FlDoubleStringUtNotationBoundaries);
	FL_UT_RUN_CASE(FlDoubleStringUtMaximumLength);
	FL_UT_RUN_CASE(FlDoubleStringUtPowersOfTwo);
	FL_UT_RUN_CASE(FlDoubleStringUtSubnormalNumbers);
	FL_UT_RUN_CASE(FlDoubleStringUtRandomProperties);
	FL_UT_RUN_CASE(FlDoubleStringUtRoundTripSweep);
	FL_UT_RUN_CASE(FlDoubleStringUtRoundingModes);
	FL_UT_RUN_CASE(FlDoubleStringUtPrecisionKnownValues);
	FL_UT_RUN_CASE(FlDoubleStringUtPrecisionTies);
	FL_UT_RUN_CASE(FlDoubleStringUtPrecisionHalfwayShortest);
	FL_UT_RUN_CASE(FlDoubleStringUtPrecisionCarry);
	FL_UT_RUN_CASE(FlDoubleStringUtPrecisionUnlimited);
	FL_UT_RUN_CASE(FlDoubleStringUtPrecisionSpecialValues);
	FL_UT_RUN_CASE(FlDoubleStringUtPrecisionProperties);
	FL_UT_RUN_CASE(FlDoubleStringUtPrecisionSeventeenDigitRanges);
	FL_UT_RUN_CASE(FlDoubleStringUtPrecisionSweep);
	FL_UT_RUN_CASE(FlDoubleStringUtCStandardDigitCounts);
	FL_UT_RUN_CASE(FlDoubleStringUtCStandardDecimalDigits);
	FL_UT_RUN_CASE(FlDoubleStringUtCStandardLimitedPrecision);
	FL_UT_RUN_CASE(FlDoubleStringUtCStandardRoundTripDigits);
	FL_UT_RUN_CASE(FlDoubleStringUtCStandardLimits);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleMidpointArithmetic);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleKnownValues);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleSyntaxForms);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleInvalidInputs);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleInfinityAndNan);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleLengthContract);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleTies);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleMidpoints);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleRangeLimits);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleLongInputs);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleRoundTrip);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoublePrintfRoundTrip);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleRandomDecimals);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleRoundingModes);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleCStandardLimits);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleCStandardSignificandDigits);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleCStandardDecimalDigits);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleCStandardRoundTripDigits);
	FL_UT_RUN_CASE(FlDoubleStringUtToDoubleCStandardCorrectRounding);
}

#endif // FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT
