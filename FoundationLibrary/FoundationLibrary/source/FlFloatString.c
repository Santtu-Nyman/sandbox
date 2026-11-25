/*
	Floating-point number string conversion.

	Description:

		A float is converted to a string in four steps, all of them in
		integer arithmetic, so that the result does not depend on the
		floating-point environment.

			The bits are decoded to an integer significand m and a binary
			exponent e, so that the value of the float is v = m * 2^e. NaN,
			the infinities and the zeros are written directly. The decimal
			numbers that convert back to the float are those in its
			rounding interval, which reaches halfway to each neighbouring
			float. The neighbours are at the same distance (the regular
			case), except for a power of two above the smallest normal
			float, whose lower neighbour is at half the distance of the
			upper one (the irregular case). The smallest normal float is
			handled as irregular too, which does not change its result.

			The shortest decimal in the rounding interval, the one closest
			to v when there are several, is found with the Zmij algorithm.
			The decimal exponent k = floor(log10(w)), where w is the width
			of the interval (2^e, or 3/4 * 2^e in the irregular case), is
			computed with an integer multiplication and a shift. Multiplying
			v by 10^(-k-1), approximated with 64 bits (128 bits in the
			irregular case) from a table, gives v in units of 10^(k+1) as a
			fixed-point number. In this scale the interval is narrower than
			one, so it contains at most one integer, and at least one tenth
			wide, so it contains a number with one decimal place. When the
			integral part or the integral part plus one is in the interval,
			it is the result. Otherwise the result has one more digit: the
			fractional part rounded to the nearest tenth, but not below the
			lower end of the interval. For a normal float the integral part
			has six to eight digits, so the result has at most nine.

			When the precision is less than nine, the exact value of the
			float is rounded to that many significant digits. This is done
			by rounding the shortest decimal, which gives the same digits
			except when the shortest decimal is exactly halfway between the
			two nearest numbers with that many digits. Only then is the
			exact value computed, with the small fixed-size big number that
			the string to float conversion also uses, and compared with the
			shortest decimal to decide the direction. An exact tie is
			rounded to the even digit.

			The first eight digits are converted to characters in a single
			64-bit integer, with multiplications and shifts that split them
			into lanes of four, two and one digit. The last digit is in the
			most significant byte, so the number of trailing zero digits is
			found by counting the leading zero bits. Fixed notation is used
			when the decimal exponent of the first digit is from -4 to 6,
			and scientific notation otherwise. The characters are written
			with a fixed number of fixed-size stores, none of which reaches
			beyond FL_FLOAT_STRING_MAX_LENGTH characters, and the trailing
			zeros are left beyond the returned length.

		A string is converted to a float in three steps, all of them in
		integer arithmetic, so that the result does not depend on the
		floating-point environment. The result is the float nearest to the
		exact value of the string, however many digits it has, and a tie is
		rounded to the float with the even significand.

			After an optional sign, the string is scanned into a decimal
			significand w and a decimal exponent q, so that its value is
			w * 10^q (FlFloatStringScanDecimalNumber). The digits are
			accumulated eight at a time, tested and converted in one 64-bit
			integer that is loaded only when all eight characters are inside
			the string. q is the exponent part corrected by the position of
			the decimal point. A 64-bit integer holds 19 decimal digits, so
			when there are more significant digits, w is accumulated again
			from the first 19 of them, and the value is at least w * 10^q and
			less than (w + 1) * 10^q. A string that is not a decimal gives
			infinity when it is "inf" or "infinity" and NaN otherwise.

			w * 10^q is converted with the Eisel-Lemire algorithm
			(FlFloatStringDecimalToFloatBits). w is shifted left until its
			most significant bit is set and multiplied by the upper 64 bits
			of the 128-bit significand of 10^q. The most significant set bit
			of the product is one of its two top bits. The 24 bits from it on
			are the binary significand with the implicit bit, and the next
			bit decides the rounding. The lower 64 bits of the power could
			only add a carry, which reaches these bits only through a run of
			ones below them, so only then is the product refined with them.
			Mushtak and Lemire proved that the bits are then always right for
			every 64-bit w, so no slower fallback is needed. The binary
			exponent is floor(log2(10^q)), computed with a multiplication and
			a shift, plus the normalization shifts. The significand is
			rounded by adding the rounding bit, after shifting it to the
			position of a subnormal significand when the value is below the
			smallest normal float. An exact tie, possible only for q from -17
			to 10, shows as zeros in all the bits below the rounding bit and
			is rounded to the even significand. A zero w and the values
			beyond the range of the table give zero or infinity directly.

			With more than 19 significant digits, both w * 10^q and
			(w + 1) * 10^q are converted (FlFloatStringDecimalNumberToFloatBits).
			Rounding is monotonic, so when they give the same float, which is
			almost always the case, the value between them gives it too.
			Otherwise they give two adjacent floats, and the value is compared
			with their midpoint (FlFloatStringCompareToMidpoint). The
			midpoint (2m + 1) * 2^(e - 1), where m * 2^e is the lower float,
			is converted exactly to a decimal of at most 113 digits with a
			small fixed-size big number, and its digits are compared with the
			digits of the string. A value above the midpoint gives the upper
			float, below it the lower float and equal to it the one with the
			even significand.

			The scanning and the Eisel-Lemire algorithm follow:
			D. Lemire, "Number Parsing at a Gigabyte per Second", Software:
			Practice and Experience, 2021, and N. Mushtak and D. Lemire, "Fast
			Number Parsing Without Fallback", Software: Practice and
			Experience, 2023.

		The double precision conversions FlDoubleToString and
		FlStringToDouble are compiled only when
		FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT is defined. They use the same
		algorithms with the constants and tables of the double format, and
		share the parts that do not depend on the format with the float
		conversions. They are described at the beginning of the double
		precision part at the end of this file.

		The code assumes a little-endian target.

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

#include "FlFloatString.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

// Selection of the compiler-specific 64-bit multiplication and bit scan
// primitives. FL_FLOAT_STRING_USE_INT128 selects the unsigned __int128 type,
// FL_FLOAT_STRING_USE_MSVC_64_BIT_INTRINSICS selects __umulh and
// _BitScanReverse64. When neither is defined the portable code is used.
// FL_FLOAT_STRING_UNREACHABLE marks code that is never executed.
#if defined(__clang__)
#define FL_FLOAT_STRING_UNREACHABLE() __builtin_unreachable()
#if defined(__SIZEOF_INT128__)
#define FL_FLOAT_STRING_USE_INT128
#endif
#elif defined(_MSC_VER)
#include <intrin.h>
#define FL_FLOAT_STRING_UNREACHABLE() __assume(0)
#if defined(_M_X64) || defined(_M_ARM64)
#define FL_FLOAT_STRING_USE_MSVC_64_BIT_INTRINSICS
#endif
#elif defined(__GNUC__)
#define FL_FLOAT_STRING_UNREACHABLE() __builtin_unreachable()
#if defined(__SIZEOF_INT128__)
#define FL_FLOAT_STRING_USE_INT128
#endif
#else
#define FL_FLOAT_STRING_UNREACHABLE() do {} while (0)
#endif

// Compile time assertion for C99. The name must be a unique PascalCase identifier.
#define FL_FLOAT_STRING_STATIC_ASSERT(condition, name) typedef char name[(condition) ? 1 : -1]

// Layout of the 32-bit IEEE 754 binary floating-point number.
#define FL_FLOAT_STRING_SIGN_SHIFT 31
#define FL_FLOAT_STRING_SIGNIFICAND_BIT_COUNT 23
#define FL_FLOAT_STRING_RAW_EXPONENT_MASK 0xFFu
#define FL_FLOAT_STRING_RAW_SIGNIFICAND_MASK 0x007FFFFFu
#define FL_FLOAT_STRING_IMPLICIT_BIT 0x00800000u
// The raw exponent of infinities and NaNs.
#define FL_FLOAT_STRING_RAW_EXPONENT_SPECIAL 0xFFu
// The raw exponent that subnormal numbers are converted with.
#define FL_FLOAT_STRING_RAW_EXPONENT_SUBNORMAL 1
// Exponent bias (127) plus the number of significand bits (23). The value of
// a float is binarySignificand * 2^(rawExponent - FL_FLOAT_STRING_EXPONENT_OFFSET).
#define FL_FLOAT_STRING_EXPONENT_OFFSET 150
#define FL_FLOAT_STRING_MIN_BINARY_EXPONENT (-149)
#define FL_FLOAT_STRING_MAX_BINARY_EXPONENT 104

#define FL_FLOAT_STRING_UINT64_BIT_COUNT 64
#define FL_FLOAT_STRING_UINT32_BIT_COUNT 32
#define FL_FLOAT_STRING_BITS_PER_CHARACTER 8

// floor(log10(2^binaryExponent)) is computed as
// (binaryExponent * FL_FLOAT_STRING_LOG10_2_MULTIPLIER) >> FL_FLOAT_STRING_LOG10_2_SHIFT,
// where the multiplier is round(log10(2) * 2^20). For floats whose lower
// neighbour is closer than the upper one the exponent is
// floor(log10(3/4 * 2^binaryExponent)) and the correction, which is
// -log10(3/4) * 2^20 rounded to a power of two, is subtracted first.
#define FL_FLOAT_STRING_LOG10_2_MULTIPLIER 315653
#define FL_FLOAT_STRING_LOG10_2_SHIFT 20
#define FL_FLOAT_STRING_LOG10_3_OVER_4_CORRECTION 131072
// Added before the shift and subtracted after it, so that a negative value is never shifted.
#define FL_FLOAT_STRING_DECIMAL_EXPONENT_BIAS 45
#define FL_FLOAT_STRING_MIN_DECIMAL_EXPONENT (-45)
#define FL_FLOAT_STRING_MAX_DECIMAL_EXPONENT 31

// floor(log2(10^exponent)) is computed as
// (exponent * FL_FLOAT_STRING_LOG2_10_MULTIPLIER) >> FL_FLOAT_STRING_LOG2_10_SHIFT,
// where the multiplier is round(log2(10) * 2^16) + 1.
#define FL_FLOAT_STRING_LOG2_10_MULTIPLIER 217707
#define FL_FLOAT_STRING_LOG2_10_SHIFT 16
// Added before the shift and subtracted after it, so that a negative value is never shifted.
#define FL_FLOAT_STRING_POWER_EXPONENT_BIAS 107

// The range of the table of powers of ten.
#define FL_FLOAT_STRING_MIN_POWER_OF_TEN (-32)
#define FL_FLOAT_STRING_MAX_POWER_OF_TEN 44
#define FL_FLOAT_STRING_POWER_OF_TEN_COUNT 77

// Number of fractional bits of the fixed-point product for floats that have
// equally distant neighbours (the regular case).
#define FL_FLOAT_STRING_REGULAR_FRACTION_BIT_COUNT 34
#define FL_FLOAT_STRING_REGULAR_MIN_SHIFT 31
#define FL_FLOAT_STRING_REGULAR_MAX_SHIFT 34
// Number of bits the 128-bit product is shifted to the right to get a product
// with 64 fractional bits for floats whose lower neighbour is closer than the
// upper one (the irregular case).
#define FL_FLOAT_STRING_IRREGULAR_EXTRA_SHIFT 6
#define FL_FLOAT_STRING_IRREGULAR_MIN_SHIFT 3
#define FL_FLOAT_STRING_IRREGULAR_MAX_SHIFT 7

#define FL_FLOAT_STRING_DECIMAL_BASE 10
// The digit that a fraction of exactly 2.5 is rounded to (round half to even).
#define FL_FLOAT_STRING_HALFWAY_EVEN_DIGIT 2

#define FL_FLOAT_STRING_ONE_HUNDRED 100u
#define FL_FLOAT_STRING_ONE_THOUSAND 1000u
#define FL_FLOAT_STRING_TEN_THOUSAND 10000u
#define FL_FLOAT_STRING_HUNDRED_THOUSAND 100000u
#define FL_FLOAT_STRING_ONE_MILLION 1000000u
#define FL_FLOAT_STRING_TEN_MILLION 10000000u
#define FL_FLOAT_STRING_HUNDRED_MILLION 100000000u
// The decimal exponent of the first digit of a seven digit significand
// relative to the decimal exponent of the shortest decimal.
#define FL_FLOAT_STRING_FIRST_DIGIT_EXPONENT_OFFSET 7
// Upper limit for the number of times the significand of a subnormal number
// is multiplied by ten to make it eight digits long.
#define FL_FLOAT_STRING_SUBNORMAL_SCALING_LIMIT 8

// Constants for converting eight decimal digits to eight bytes in one 64-bit integer.
// Division by 10000, 100 and 10 is done by multiplying with 2^shift / divisor + 1
// and shifting. The split multipliers place the remainder above the quotient.
#define FL_FLOAT_STRING_DIVIDE_BY_10000_MULTIPLIER 109951163ull
#define FL_FLOAT_STRING_DIVIDE_BY_10000_SHIFT 40
#define FL_FLOAT_STRING_SPLIT_BY_10000_SHIFT 32
#define FL_FLOAT_STRING_SPLIT_BY_10000_MULTIPLIER ((10000ull << FL_FLOAT_STRING_SPLIT_BY_10000_SHIFT) - 1)
#define FL_FLOAT_STRING_DIVIDE_BY_100_MULTIPLIER 5243ull
#define FL_FLOAT_STRING_DIVIDE_BY_100_SHIFT 19
#define FL_FLOAT_STRING_DIVIDE_BY_100_MASK 0x0000007F0000007Full
#define FL_FLOAT_STRING_SPLIT_BY_100_SHIFT 16
#define FL_FLOAT_STRING_SPLIT_BY_100_MULTIPLIER ((100ull << FL_FLOAT_STRING_SPLIT_BY_100_SHIFT) - 1)
#define FL_FLOAT_STRING_DIVIDE_BY_10_MULTIPLIER 103ull
#define FL_FLOAT_STRING_DIVIDE_BY_10_SHIFT 10
#define FL_FLOAT_STRING_DIVIDE_BY_10_MASK 0x000F000F000F000Full
#define FL_FLOAT_STRING_SPLIT_BY_10_SHIFT 8
#define FL_FLOAT_STRING_SPLIT_BY_10_MULTIPLIER ((10ull << FL_FLOAT_STRING_SPLIT_BY_10_SHIFT) - 1)

// Eight '0' characters.
#define FL_FLOAT_STRING_ASCII_ZEROS 0x3030303030303030ull
// The characters "0.000000" in memory order.
#define FL_FLOAT_STRING_ZERO_POINT_PREFIX 0x3030303030302E30ull
#define FL_FLOAT_STRING_EIGHT_DIGIT_COUNT 8
#define FL_FLOAT_STRING_MAX_DIGIT_COUNT 9
// The smallest valid value of the precision parameter of FlFloatToString.
#define FL_FLOAT_STRING_MIN_PRECISION 1
// The index of the last of the eight digits in the 64-bit integer holding them.
#define FL_FLOAT_STRING_EIGHTH_DIGIT_SHIFT 56
// Values with the decimal exponent of the first digit in this range are written in fixed notation.
#define FL_FLOAT_STRING_MIN_FIXED_EXPONENT (-4)
#define FL_FLOAT_STRING_MAX_FIXED_EXPONENT 6
// Length of the exponent part of scientific notation, for example "e+38".
#define FL_FLOAT_STRING_EXPONENT_TEXT_LENGTH 4
// Length of the strings "inf" and "nan".
#define FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH 3

FL_FLOAT_STRING_STATIC_ASSERT(sizeof(float) == sizeof(uint32_t), FlFloatStringAssertFloatIs32Bits);
// The exponent part of scientific notation is written as one 32-bit integer.
FL_FLOAT_STRING_STATIC_ASSERT(sizeof(uint32_t) == FL_FLOAT_STRING_EXPONENT_TEXT_LENGTH, FlFloatStringAssertExponentTextLength);
FL_FLOAT_STRING_STATIC_ASSERT(FL_FLOAT_STRING_MAX_POWER_OF_TEN - FL_FLOAT_STRING_MIN_POWER_OF_TEN + 1 == FL_FLOAT_STRING_POWER_OF_TEN_COUNT, FlFloatStringAssertPowerOfTenCount);
FL_FLOAT_STRING_STATIC_ASSERT(-FL_FLOAT_STRING_MAX_DECIMAL_EXPONENT - 1 == FL_FLOAT_STRING_MIN_POWER_OF_TEN, FlFloatStringAssertMinPowerOfTen);
FL_FLOAT_STRING_STATIC_ASSERT(-FL_FLOAT_STRING_MIN_DECIMAL_EXPONENT - 1 == FL_FLOAT_STRING_MAX_POWER_OF_TEN, FlFloatStringAssertMaxPowerOfTen);
// The longest strings are a sign, nine digits, a decimal point and the exponent
// part in scientific notation, and a sign, "0.000" and nine digits in fixed notation.
FL_FLOAT_STRING_STATIC_ASSERT(1 + FL_FLOAT_STRING_MAX_DIGIT_COUNT + 1 + FL_FLOAT_STRING_EXPONENT_TEXT_LENGTH == FL_FLOAT_STRING_MAX_LENGTH, FlFloatStringAssertMaxScientificLength);
FL_FLOAT_STRING_STATIC_ASSERT(1 + (1 - FL_FLOAT_STRING_MIN_FIXED_EXPONENT) + FL_FLOAT_STRING_MAX_DIGIT_COUNT == FL_FLOAT_STRING_MAX_LENGTH, FlFloatStringAssertMaxFixedLength);
// A precision that does not limit the number of digits is one that is not less than the largest number of digits.
FL_FLOAT_STRING_STATIC_ASSERT(FL_FLOAT_STRING_UNLIMITED_PRECISION == FL_FLOAT_STRING_MAX_DIGIT_COUNT, FlFloatStringAssertUnlimitedPrecision);

// The most significant 128 bits of the significand of a power of ten rounded down.
// The most significant bit of the high part is always set.
typedef struct
{
	uint64_t high;
	uint64_t low;
} FlFloatStringPowerOfTen;

// The shortest decimal representation of a float. The value is
// (significand * 10 + lastDigit) * 10^exponent. The last digit is zero when
// the significand alone is the shortest representation.
typedef struct
{
	uint32_t significand;
	int exponent;
	uint32_t lastDigit;
} FlFloatStringDecimal;

// Powers of ten from 10^-32 to 10^44. These are the powers needed for
// converting floats: the power used is 10^(-decimalExponent - 1), where the
// decimal exponent is from -45 to 31.
static const FlFloatStringPowerOfTen FlFloatStringPowersOfTen[FL_FLOAT_STRING_POWER_OF_TEN_COUNT] = {
	{ 0xCFB11EAD453994BAull, 0x67DE18EDA5814AF2ull }, // 10^-32
	{ 0x81CEB32C4B43FCF4ull, 0x80EACF948770CED7ull }, // 10^-31
	{ 0xA2425FF75E14FC31ull, 0xA1258379A94D028Dull }, // 10^-30
	{ 0xCAD2F7F5359A3B3Eull, 0x096EE45813A04330ull }, // 10^-29
	{ 0xFD87B5F28300CA0Dull, 0x8BCA9D6E188853FCull }, // 10^-28
	{ 0x9E74D1B791E07E48ull, 0x775EA264CF55347Dull }, // 10^-27
	{ 0xC612062576589DDAull, 0x95364AFE032A819Dull }, // 10^-26
	{ 0xF79687AED3EEC551ull, 0x3A83DDBD83F52204ull }, // 10^-25
	{ 0x9ABE14CD44753B52ull, 0xC4926A9672793542ull }, // 10^-24
	{ 0xC16D9A0095928A27ull, 0x75B7053C0F178293ull }, // 10^-23
	{ 0xF1C90080BAF72CB1ull, 0x5324C68B12DD6338ull }, // 10^-22
	{ 0x971DA05074DA7BEEull, 0xD3F6FC16EBCA5E03ull }, // 10^-21
	{ 0xBCE5086492111AEAull, 0x88F4BB1CA6BCF584ull }, // 10^-20
	{ 0xEC1E4A7DB69561A5ull, 0x2B31E9E3D06C32E5ull }, // 10^-19
	{ 0x9392EE8E921D5D07ull, 0x3AFF322E62439FCFull }, // 10^-18
	{ 0xB877AA3236A4B449ull, 0x09BEFEB9FAD487C2ull }, // 10^-17
	{ 0xE69594BEC44DE15Bull, 0x4C2EBE687989A9B3ull }, // 10^-16
	{ 0x901D7CF73AB0ACD9ull, 0x0F9D37014BF60A10ull }, // 10^-15
	{ 0xB424DC35095CD80Full, 0x538484C19EF38C94ull }, // 10^-14
	{ 0xE12E13424BB40E13ull, 0x2865A5F206B06FB9ull }, // 10^-13
	{ 0x8CBCCC096F5088CBull, 0xF93F87B7442E45D3ull }, // 10^-12
	{ 0xAFEBFF0BCB24AAFEull, 0xF78F69A51539D748ull }, // 10^-11
	{ 0xDBE6FECEBDEDD5BEull, 0xB573440E5A884D1Bull }, // 10^-10
	{ 0x89705F4136B4A597ull, 0x31680A88F8953030ull }, // 10^-9
	{ 0xABCC77118461CEFCull, 0xFDC20D2B36BA7C3Dull }, // 10^-8
	{ 0xD6BF94D5E57A42BCull, 0x3D32907604691B4Cull }, // 10^-7
	{ 0x8637BD05AF6C69B5ull, 0xA63F9A49C2C1B10Full }, // 10^-6
	{ 0xA7C5AC471B478423ull, 0x0FCF80DC33721D53ull }, // 10^-5
	{ 0xD1B71758E219652Bull, 0xD3C36113404EA4A8ull }, // 10^-4
	{ 0x83126E978D4FDF3Bull, 0x645A1CAC083126E9ull }, // 10^-3
	{ 0xA3D70A3D70A3D70Aull, 0x3D70A3D70A3D70A3ull }, // 10^-2
	{ 0xCCCCCCCCCCCCCCCCull, 0xCCCCCCCCCCCCCCCCull }, // 10^-1
	{ 0x8000000000000000ull, 0x0000000000000000ull }, // 10^0
	{ 0xA000000000000000ull, 0x0000000000000000ull }, // 10^1
	{ 0xC800000000000000ull, 0x0000000000000000ull }, // 10^2
	{ 0xFA00000000000000ull, 0x0000000000000000ull }, // 10^3
	{ 0x9C40000000000000ull, 0x0000000000000000ull }, // 10^4
	{ 0xC350000000000000ull, 0x0000000000000000ull }, // 10^5
	{ 0xF424000000000000ull, 0x0000000000000000ull }, // 10^6
	{ 0x9896800000000000ull, 0x0000000000000000ull }, // 10^7
	{ 0xBEBC200000000000ull, 0x0000000000000000ull }, // 10^8
	{ 0xEE6B280000000000ull, 0x0000000000000000ull }, // 10^9
	{ 0x9502F90000000000ull, 0x0000000000000000ull }, // 10^10
	{ 0xBA43B74000000000ull, 0x0000000000000000ull }, // 10^11
	{ 0xE8D4A51000000000ull, 0x0000000000000000ull }, // 10^12
	{ 0x9184E72A00000000ull, 0x0000000000000000ull }, // 10^13
	{ 0xB5E620F480000000ull, 0x0000000000000000ull }, // 10^14
	{ 0xE35FA931A0000000ull, 0x0000000000000000ull }, // 10^15
	{ 0x8E1BC9BF04000000ull, 0x0000000000000000ull }, // 10^16
	{ 0xB1A2BC2EC5000000ull, 0x0000000000000000ull }, // 10^17
	{ 0xDE0B6B3A76400000ull, 0x0000000000000000ull }, // 10^18
	{ 0x8AC7230489E80000ull, 0x0000000000000000ull }, // 10^19
	{ 0xAD78EBC5AC620000ull, 0x0000000000000000ull }, // 10^20
	{ 0xD8D726B7177A8000ull, 0x0000000000000000ull }, // 10^21
	{ 0x878678326EAC9000ull, 0x0000000000000000ull }, // 10^22
	{ 0xA968163F0A57B400ull, 0x0000000000000000ull }, // 10^23
	{ 0xD3C21BCECCEDA100ull, 0x0000000000000000ull }, // 10^24
	{ 0x84595161401484A0ull, 0x0000000000000000ull }, // 10^25
	{ 0xA56FA5B99019A5C8ull, 0x0000000000000000ull }, // 10^26
	{ 0xCECB8F27F4200F3Aull, 0x0000000000000000ull }, // 10^27
	{ 0x813F3978F8940984ull, 0x4000000000000000ull }, // 10^28
	{ 0xA18F07D736B90BE5ull, 0x5000000000000000ull }, // 10^29
	{ 0xC9F2C9CD04674EDEull, 0xA400000000000000ull }, // 10^30
	{ 0xFC6F7C4045812296ull, 0x4D00000000000000ull }, // 10^31
	{ 0x9DC5ADA82B70B59Dull, 0xF020000000000000ull }, // 10^32
	{ 0xC5371912364CE305ull, 0x6C28000000000000ull }, // 10^33
	{ 0xF684DF56C3E01BC6ull, 0xC732000000000000ull }, // 10^34
	{ 0x9A130B963A6C115Cull, 0x3C7F400000000000ull }, // 10^35
	{ 0xC097CE7BC90715B3ull, 0x4B9F100000000000ull }, // 10^36
	{ 0xF0BDC21ABB48DB20ull, 0x1E86D40000000000ull }, // 10^37
	{ 0x96769950B50D88F4ull, 0x1314448000000000ull }, // 10^38
	{ 0xBC143FA4E250EB31ull, 0x17D955A000000000ull }, // 10^39
	{ 0xEB194F8E1AE525FDull, 0x5DCFAB0800000000ull }, // 10^40
	{ 0x92EFD1B8D0CF37BEull, 0x5AA1CAE500000000ull }, // 10^41
	{ 0xB7ABC627050305ADull, 0xF14A3D9E40000000ull }, // 10^42
	{ 0xE596B7B0C643C719ull, 0x6D9CCD05D0000000ull }, // 10^43
	{ 0x8F7E32CE7BEA5C6Full, 0xE4820023A2000000ull }  // 10^44
};

// Returns the most significant 64 bits of the 128-bit product of two 64-bit unsigned integers.
static uint64_t FlFloatStringMultiplyHigh64(uint64_t multiplicand, uint64_t multiplier)
{
#if defined(FL_FLOAT_STRING_USE_INT128)
	return (uint64_t)(((unsigned __int128)multiplicand * multiplier) >> FL_FLOAT_STRING_UINT64_BIT_COUNT);
#elif defined(FL_FLOAT_STRING_USE_MSVC_64_BIT_INTRINSICS)
	return __umulh(multiplicand, multiplier);
#else
	uint64_t multiplicandHigh = multiplicand >> FL_FLOAT_STRING_UINT32_BIT_COUNT;
	uint64_t multiplicandLow = (uint32_t)multiplicand;
	uint64_t multiplierHigh = multiplier >> FL_FLOAT_STRING_UINT32_BIT_COUNT;
	uint64_t multiplierLow = (uint32_t)multiplier;
	uint64_t highHigh = multiplicandHigh * multiplierHigh;
	uint64_t highLow = multiplicandHigh * multiplierLow;
	uint64_t lowHigh = multiplicandLow * multiplierHigh;
	uint64_t lowLow = multiplicandLow * multiplierLow;
	uint64_t crossSum = (lowLow >> FL_FLOAT_STRING_UINT32_BIT_COUNT) + (uint32_t)highLow + (uint32_t)lowHigh;
	return highHigh + (highLow >> FL_FLOAT_STRING_UINT32_BIT_COUNT) + (lowHigh >> FL_FLOAT_STRING_UINT32_BIT_COUNT) + (crossSum >> FL_FLOAT_STRING_UINT32_BIT_COUNT);
#endif
}

// Returns (multiplicand * FL_FLOAT_STRING_DECIMAL_BASE + addend) >> 64.
static uint32_t FlFloatStringMultiplyByTenAddHigh64(uint64_t multiplicand, uint64_t addend)
{
	uint64_t productHigh = FlFloatStringMultiplyHigh64(multiplicand, FL_FLOAT_STRING_DECIMAL_BASE);
	uint64_t productLow = multiplicand * FL_FLOAT_STRING_DECIMAL_BASE;
	uint64_t carry = (productLow + addend < productLow) ? 1 : 0;
	return (uint32_t)(productHigh + carry);
}

// Returns the number of zero bits above the most significant set bit. The value must not be zero.
static int FlFloatStringCountLeadingZeroBits64(uint64_t value)
{
	assert(value != 0);
#if defined(__clang__)
	return __builtin_clzll(value);
#elif defined(_MSC_VER)
	unsigned long bitIndex;
#if defined(FL_FLOAT_STRING_USE_MSVC_64_BIT_INTRINSICS)
	(void)_BitScanReverse64(&bitIndex, value);
	return (FL_FLOAT_STRING_UINT64_BIT_COUNT - 1) - (int)bitIndex;
#else
	if (_BitScanReverse(&bitIndex, (unsigned long)(value >> FL_FLOAT_STRING_UINT32_BIT_COUNT)))
	{
		return (FL_FLOAT_STRING_UINT32_BIT_COUNT - 1) - (int)bitIndex;
	}
	(void)_BitScanReverse(&bitIndex, (unsigned long)value);
	return (FL_FLOAT_STRING_UINT64_BIT_COUNT - 1) - (int)bitIndex;
#endif
#elif defined(__GNUC__)
	return __builtin_clzll(value);
#else
	int leadingZeroBitCount = 0;
	while (!(value >> (FL_FLOAT_STRING_UINT64_BIT_COUNT - 1)))
	{
		value <<= 1;
		leadingZeroBitCount++;
	}
	return leadingZeroBitCount;
#endif
}

// The big decimal number: a non-negative integer of up to
// FL_FLOAT_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT decimal digits for exact values
// that do not fit in 64 bits. The string to float conversion holds the
// midpoint of two adjacent floats in it, of which the largest,
// (2^25 - 1) * 5^150, has 113 decimal digits. The float to string conversion
// holds the exact value of a float and a decimal number that is less than ten
// times that value in it, which have at most 113 decimal digits, when it
// rounds the float to a limited precision.
#define FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE 1000000000u
#define FL_FLOAT_STRING_BIG_DECIMAL_DIGITS_PER_LIMB 9
#define FL_FLOAT_STRING_BIG_DECIMAL_LIMB_COUNT 13
#define FL_FLOAT_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT 117
#define FL_FLOAT_STRING_MIDPOINT_MAX_DIGIT_COUNT 113
// The bases of the powers that a binary value is multiplied by.
#define FL_FLOAT_STRING_BINARY_BASE 2u
#define FL_FLOAT_STRING_QUINARY_BASE 5u

FL_FLOAT_STRING_STATIC_ASSERT(FL_FLOAT_STRING_BIG_DECIMAL_LIMB_COUNT * FL_FLOAT_STRING_BIG_DECIMAL_DIGITS_PER_LIMB == FL_FLOAT_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT, FlFloatStringAssertBigDecimalDigitCount);
FL_FLOAT_STRING_STATIC_ASSERT(FL_FLOAT_STRING_MIDPOINT_MAX_DIGIT_COUNT <= FL_FLOAT_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT, FlFloatStringAssertMidpointFitsBigDecimal);

// A non-negative integer as limbs in the base FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE,
// the least significant limb first. The most significant limb is not zero.
typedef struct
{
	size_t limbCount;
	uint32_t limbs[FL_FLOAT_STRING_BIG_DECIMAL_LIMB_COUNT];
} FlFloatStringBigDecimal;

// Multiplies the number by base^exponent. The base must be at least two and
// the exponent must not be negative. The product must fit in the number.
static void FlFloatStringMultiplyBigDecimalByPower(_Inout_ FlFloatStringBigDecimal* number, uint32_t base, int exponent)
{
	assert(base >= FL_FLOAT_STRING_BINARY_BASE && exponent >= 0);
	int remainingExponent = exponent;
	while (remainingExponent > 0)
	{
		// The largest power of the base that fits in 32 bits, or all of the
		// remaining power when that is smaller.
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
			number->limbs[i] = (uint32_t)(product % FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);
			carry = product / FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE;
		}
		while (carry != 0 && number->limbCount < FL_FLOAT_STRING_BIG_DECIMAL_LIMB_COUNT)
		{
			number->limbs[number->limbCount] = (uint32_t)(carry % FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);
			number->limbCount++;
			carry /= FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE;
		}
		assert(carry == 0);
	}
}

// Sets the number to the integer for which significand * 2^binaryExponent is
// the number times a power of ten, and returns the exponent of that power of
// ten, which is zero or negative. A negative power of two 2^-n is written as
// 5^n * 10^-n. The significand must not be zero and must be less than
// FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE. The result must fit in the number.
static int FlFloatStringBinaryToBigDecimal(uint32_t significand, int binaryExponent, _Out_ FlFloatStringBigDecimal* number)
{
	assert(significand != 0 && significand < FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);
	number->limbCount = 1;
	number->limbs[0] = significand;
	if (binaryExponent >= 0)
	{
		FlFloatStringMultiplyBigDecimalByPower(number, FL_FLOAT_STRING_BINARY_BASE, binaryExponent);
		return 0;
	}
	FlFloatStringMultiplyBigDecimalByPower(number, FL_FLOAT_STRING_QUINARY_BASE, -binaryExponent);
	return binaryExponent;
}

// Compares two big decimal numbers. Returns a negative value when the first
// number is less than the second, zero when they are equal and a positive
// value when the first number is greater than the second.
static int FlFloatStringCompareBigDecimals(_In_ const FlFloatStringBigDecimal* first, _In_ const FlFloatStringBigDecimal* second)
{
	assert(first->limbCount <= FL_FLOAT_STRING_BIG_DECIMAL_LIMB_COUNT && second->limbCount <= FL_FLOAT_STRING_BIG_DECIMAL_LIMB_COUNT);
	// The most significant limb is not zero, so the number with more limbs is the greater one.
	if (first->limbCount != second->limbCount)
	{
		return (first->limbCount < second->limbCount) ? -1 : 1;
	}
	for (size_t i = first->limbCount; i > 0; i--)
	{
		uint32_t firstLimb = first->limbs[i - 1];
		uint32_t secondLimb = second->limbs[i - 1];
		if (firstLimb != secondLimb)
		{
			return (firstLimb < secondLimb) ? -1 : 1;
		}
	}
	return 0;
}

// Returns floor(log10(2^binaryExponent)) when isRegular is nonzero and
// floor(log10(3/4 * 2^binaryExponent)) when isRegular is zero.
static int FlFloatStringComputeDecimalExponent(int binaryExponent, int isRegular)
{
	assert(binaryExponent >= FL_FLOAT_STRING_MIN_BINARY_EXPONENT && binaryExponent <= FL_FLOAT_STRING_MAX_BINARY_EXPONENT);
	int32_t scaledLogarithm = (int32_t)binaryExponent * FL_FLOAT_STRING_LOG10_2_MULTIPLIER;
	if (!isRegular)
	{
		scaledLogarithm -= FL_FLOAT_STRING_LOG10_3_OVER_4_CORRECTION;
	}
	int32_t biasedLogarithm = scaledLogarithm + ((int32_t)FL_FLOAT_STRING_DECIMAL_EXPONENT_BIAS << FL_FLOAT_STRING_LOG10_2_SHIFT);
	assert(biasedLogarithm >= 0);
	int decimalExponent = (int)((uint32_t)biasedLogarithm >> FL_FLOAT_STRING_LOG10_2_SHIFT) - FL_FLOAT_STRING_DECIMAL_EXPONENT_BIAS;
	assert(decimalExponent >= FL_FLOAT_STRING_MIN_DECIMAL_EXPONENT && decimalExponent <= FL_FLOAT_STRING_MAX_DECIMAL_EXPONENT);
	return decimalExponent;
}

// Returns the number of bits the binary significand has to be shifted to the
// left, so that the product of the shifted significand and the 64-bit
// significand of 10^-powerExponent has its binary point at bit 64.
// The value multiplied is binarySignificand * 2^binaryExponent * 10^-powerExponent.
static int FlFloatStringComputeExponentShift(int binaryExponent, int powerExponent)
{
	assert(binaryExponent >= FL_FLOAT_STRING_MIN_BINARY_EXPONENT && binaryExponent <= FL_FLOAT_STRING_MAX_BINARY_EXPONENT);
	assert(-powerExponent >= FL_FLOAT_STRING_MIN_POWER_OF_TEN && -powerExponent <= FL_FLOAT_STRING_MAX_POWER_OF_TEN);
	int32_t biasedLogarithm = (int32_t)(-powerExponent) * FL_FLOAT_STRING_LOG2_10_MULTIPLIER + ((int32_t)FL_FLOAT_STRING_POWER_EXPONENT_BIAS << FL_FLOAT_STRING_LOG2_10_SHIFT);
	assert(biasedLogarithm >= 0);
	// floor(log2(10^-powerExponent))
	int powerBinaryExponent = (int)((uint32_t)biasedLogarithm >> FL_FLOAT_STRING_LOG2_10_SHIFT) - FL_FLOAT_STRING_POWER_EXPONENT_BIAS;
	return binaryExponent + powerBinaryExponent + 1;
}

// Returns the power of ten 10^exponent.
static const FlFloatStringPowerOfTen* FlFloatStringGetPowerOfTen(int exponent)
{
	assert(exponent >= FL_FLOAT_STRING_MIN_POWER_OF_TEN && exponent <= FL_FLOAT_STRING_MAX_POWER_OF_TEN);
	return &FlFloatStringPowersOfTen[exponent - FL_FLOAT_STRING_MIN_POWER_OF_TEN];
}

// Converts binarySignificand * 2^(rawExponent - FL_FLOAT_STRING_EXPONENT_OFFSET)
// to its shortest decimal representation. Both neighbouring floats must be at
// the same distance from the value. The binary significand must not be zero
// and must include the implicit bit, unless the number is subnormal.
static FlFloatStringDecimal FlFloatStringToDecimalRegular(uint32_t binarySignificand, int rawExponent)
{
	assert(binarySignificand != 0 && binarySignificand < (FL_FLOAT_STRING_IMPLICIT_BIT << 1));
	int binaryExponent = rawExponent - FL_FLOAT_STRING_EXPONENT_OFFSET;
	int decimalExponent = FlFloatStringComputeDecimalExponent(binaryExponent, 1);
	int shift = FlFloatStringComputeExponentShift(binaryExponent, decimalExponent + 1) + FL_FLOAT_STRING_REGULAR_FRACTION_BIT_COUNT;
	assert(shift >= FL_FLOAT_STRING_REGULAR_MIN_SHIFT && shift <= FL_FLOAT_STRING_REGULAR_MAX_SHIFT);
	uint64_t fractionOne = 1ull << FL_FLOAT_STRING_REGULAR_FRACTION_BIT_COUNT;

	// The value scaled by 10^(-decimalExponent - 1) as a fixed-point number.
	// The integral part has from six to eight decimal digits.
	uint64_t powerHigh = FlFloatStringGetPowerOfTen(-decimalExponent - 1)->high;
	uint64_t product = FlFloatStringMultiplyHigh64(powerHigh + 1, (uint64_t)binarySignificand << shift);
	uint64_t integral = product >> FL_FLOAT_STRING_REGULAR_FRACTION_BIT_COUNT;
	uint64_t fractional = product & (fractionOne - 1);

	// Half of the distance to the neighbouring floats in the same scale.
	// The interval of decimals that round to the float includes its end
	// points only when the binary significand is even.
	uint64_t isEven = 1 - (uint64_t)(binarySignificand & 1);
	uint64_t halfUnitInLastPlace = (powerHigh >> (FL_FLOAT_STRING_UINT64_BIT_COUNT + 1 - shift)) + isEven;
	uint64_t roundUp = (fractional + halfUnitInLastPlace) >> FL_FLOAT_STRING_REGULAR_FRACTION_BIT_COUNT;
	uint64_t roundDown = (halfUnitInLastPlace > fractional) ? 1 : 0;
	assert(roundUp <= 1);

	// The extra digit is the fractional part rounded to one decimal digit.
	uint32_t lastDigit = (uint32_t)((fractional * FL_FLOAT_STRING_DECIMAL_BASE + (fractionOne >> 1)) >> FL_FLOAT_STRING_REGULAR_FRACTION_BIT_COUNT);
	if (fractional == (fractionOne >> 2))
	{
		lastDigit = FL_FLOAT_STRING_HALFWAY_EVEN_DIGIT;
	}
	if (roundUp | roundDown)
	{
		lastDigit = 0;
	}
	assert(lastDigit < FL_FLOAT_STRING_DECIMAL_BASE);

	FlFloatStringDecimal decimal;
	decimal.significand = (uint32_t)(integral + roundUp);
	decimal.exponent = decimalExponent;
	decimal.lastDigit = lastDigit;
	return decimal;
}

// Converts 2^(rawExponent - FL_FLOAT_STRING_EXPONENT_OFFSET + FL_FLOAT_STRING_SIGNIFICAND_BIT_COUNT)
// to its shortest decimal representation. This is the case of a normal float
// with all significand bits zero, whose lower neighbour is at half the
// distance of the upper neighbour.
static FlFloatStringDecimal FlFloatStringToDecimalIrregular(int rawExponent)
{
	int binaryExponent = rawExponent - FL_FLOAT_STRING_EXPONENT_OFFSET;
	int decimalExponent = FlFloatStringComputeDecimalExponent(binaryExponent, 0);
	int shift = FlFloatStringComputeExponentShift(binaryExponent, decimalExponent + 1) + FL_FLOAT_STRING_IRREGULAR_EXTRA_SHIFT;
	assert(shift >= FL_FLOAT_STRING_IRREGULAR_MIN_SHIFT && shift <= FL_FLOAT_STRING_IRREGULAR_MAX_SHIFT);

	// The most significant 128 bits of the 192-bit product of the 128-bit
	// power of ten and the shifted binary significand.
	const FlFloatStringPowerOfTen* power = FlFloatStringGetPowerOfTen(-decimalExponent - 1);
	uint64_t shiftedSignificand = (uint64_t)FL_FLOAT_STRING_IMPLICIT_BIT << shift;
	uint64_t productHigh = FlFloatStringMultiplyHigh64(power->high, shiftedSignificand);
	uint64_t productMiddle = power->high * shiftedSignificand;
	uint64_t productLow = productMiddle + FlFloatStringMultiplyHigh64(power->low, shiftedSignificand);
	if (productLow < productMiddle)
	{
		productHigh++;
	}

	// The value scaled by 10^(-decimalExponent - 1) as a fixed-point number with 64 fractional bits.
	uint64_t integral = productHigh >> FL_FLOAT_STRING_IRREGULAR_EXTRA_SHIFT;
	uint64_t fractional = (productHigh << (FL_FLOAT_STRING_UINT64_BIT_COUNT - FL_FLOAT_STRING_IRREGULAR_EXTRA_SHIFT)) | (productLow >> FL_FLOAT_STRING_IRREGULAR_EXTRA_SHIFT);

	// Half of the distance to the upper neighbour. Half of the distance to
	// the lower neighbour is half of that.
	uint64_t halfUnitInLastPlace = power->high >> (FL_FLOAT_STRING_IRREGULAR_EXTRA_SHIFT + 1 - shift);
	uint64_t roundUp = (halfUnitInLastPlace > UINT64_MAX - fractional) ? 1 : 0;
	uint64_t roundDown = ((halfUnitInLastPlace >> 1) > fractional) ? 1 : 0;

	// The extra digit is the fractional part rounded to one decimal digit,
	// but not below the lower end of the interval of decimals that round to
	// the float.
	uint32_t lastDigit = FlFloatStringMultiplyByTenAddHigh64(fractional, (1ull << (FL_FLOAT_STRING_UINT64_BIT_COUNT - 1)) - 1);
	uint32_t lowestDigit = FlFloatStringMultiplyByTenAddHigh64(fractional - (halfUnitInLastPlace >> 1), UINT64_MAX);
	if (lastDigit < lowestDigit)
	{
		lastDigit = lowestDigit;
	}
	if (roundUp | roundDown)
	{
		lastDigit = 0;
	}
	assert(lastDigit < FL_FLOAT_STRING_DECIMAL_BASE);

	FlFloatStringDecimal decimal;
	decimal.significand = (uint32_t)(integral + roundUp);
	decimal.exponent = decimalExponent;
	decimal.lastDigit = lastDigit;
	return decimal;
}

// Converts a number less than 10^8 to eight decimal digits. Each digit is
// returned as a byte with a value from 0 to 9. The most significant digit is
// in the least significant byte, so that the digits are in reading order when
// the integer is stored to memory.
static uint64_t FlFloatStringEncodeEightDigits(uint32_t value)
{
	assert(value < FL_FLOAT_STRING_HUNDRED_MILLION);
	// Two four digit numbers in 32-bit lanes, the more significant in the lower lane.
	uint64_t quotient10000 = ((uint64_t)value * FL_FLOAT_STRING_DIVIDE_BY_10000_MULTIPLIER) >> FL_FLOAT_STRING_DIVIDE_BY_10000_SHIFT;
	uint64_t fourDigitLanes = ((uint64_t)value << FL_FLOAT_STRING_SPLIT_BY_10000_SHIFT) - quotient10000 * FL_FLOAT_STRING_SPLIT_BY_10000_MULTIPLIER;
	// Four two digit numbers in 16-bit lanes.
	uint64_t quotient100 = ((fourDigitLanes * FL_FLOAT_STRING_DIVIDE_BY_100_MULTIPLIER) >> FL_FLOAT_STRING_DIVIDE_BY_100_SHIFT) & FL_FLOAT_STRING_DIVIDE_BY_100_MASK;
	uint64_t twoDigitLanes = (fourDigitLanes << FL_FLOAT_STRING_SPLIT_BY_100_SHIFT) - quotient100 * FL_FLOAT_STRING_SPLIT_BY_100_MULTIPLIER;
	// Eight digits in 8-bit lanes.
	uint64_t quotient10 = ((twoDigitLanes * FL_FLOAT_STRING_DIVIDE_BY_10_MULTIPLIER) >> FL_FLOAT_STRING_DIVIDE_BY_10_SHIFT) & FL_FLOAT_STRING_DIVIDE_BY_10_MASK;
	return (twoDigitLanes << FL_FLOAT_STRING_SPLIT_BY_10_SHIFT) - quotient10 * FL_FLOAT_STRING_SPLIT_BY_10_MULTIPLIER;
}

// Compares the exact value of binarySignificand * 2^binaryExponent with the
// decimal number decimalSignificand * 10^decimalExponent. Returns a negative
// value when the binary value is less than the decimal number, zero when
// they are equal and a positive value when the binary value is greater.
// The binary significand and exponent must be those of a finite nonzero
// float. The decimal significand must not be zero and must be less than
// FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE. Each of the two values must be less
// than ten times the other, which keeps both within the big decimal number.
static int FlFloatStringCompareFloatToDecimal(uint32_t binarySignificand, int binaryExponent, uint32_t decimalSignificand, int decimalExponent)
{
	assert(binarySignificand != 0 && binarySignificand < (FL_FLOAT_STRING_IMPLICIT_BIT << 1));
	assert(binaryExponent >= FL_FLOAT_STRING_MIN_BINARY_EXPONENT && binaryExponent <= FL_FLOAT_STRING_MAX_BINARY_EXPONENT);
	assert(decimalSignificand != 0 && decimalSignificand < FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);

	// Both values as an integer times a power of ten.
	FlFloatStringBigDecimal binaryValue;
	int binaryValueDecimalExponent = FlFloatStringBinaryToBigDecimal(binarySignificand, binaryExponent, &binaryValue);
	FlFloatStringBigDecimal decimalValue;
	decimalValue.limbCount = 1;
	decimalValue.limbs[0] = decimalSignificand;

	// The value with the greater power of ten is multiplied by the quotient
	// of the two powers, so that both are integers times the same power of ten.
	if (decimalExponent >= binaryValueDecimalExponent)
	{
		FlFloatStringMultiplyBigDecimalByPower(&decimalValue, FL_FLOAT_STRING_DECIMAL_BASE, decimalExponent - binaryValueDecimalExponent);
	}
	else
	{
		FlFloatStringMultiplyBigDecimalByPower(&binaryValue, FL_FLOAT_STRING_DECIMAL_BASE, binaryValueDecimalExponent - decimalExponent);
	}
	return FlFloatStringCompareBigDecimals(&binaryValue, &decimalValue);
}

// Powers of ten from 10^0 to 10^8.
static const uint32_t FlFloatStringSmallPowersOfTen[FL_FLOAT_STRING_MAX_DIGIT_COUNT] = {
	1u, FL_FLOAT_STRING_DECIMAL_BASE, FL_FLOAT_STRING_ONE_HUNDRED, FL_FLOAT_STRING_ONE_THOUSAND, FL_FLOAT_STRING_TEN_THOUSAND,
	FL_FLOAT_STRING_HUNDRED_THOUSAND, FL_FLOAT_STRING_ONE_MILLION, FL_FLOAT_STRING_TEN_MILLION, FL_FLOAT_STRING_HUNDRED_MILLION };

// Returns the number divided by 10^exponent rounded down. The exponent must
// be from 1 to 8. Every case divides by a constant, so that the compiler can
// replace the division with a multiplication by the reciprocal of the
// divisor, which is several times faster than dividing by a variable.
static uint32_t FlFloatStringDivideByPowerOfTen(uint32_t number, int exponent)
{
	assert(exponent >= 1 && exponent < FL_FLOAT_STRING_MAX_DIGIT_COUNT);
	uint32_t quotient = 0;
	switch (exponent)
	{
	case 1:
		quotient = number / FL_FLOAT_STRING_DECIMAL_BASE;
		break;
	case 2:
		quotient = number / FL_FLOAT_STRING_ONE_HUNDRED;
		break;
	case 3:
		quotient = number / FL_FLOAT_STRING_ONE_THOUSAND;
		break;
	case 4:
		quotient = number / FL_FLOAT_STRING_TEN_THOUSAND;
		break;
	case 5:
		quotient = number / FL_FLOAT_STRING_HUNDRED_THOUSAND;
		break;
	case 6:
		quotient = number / FL_FLOAT_STRING_ONE_MILLION;
		break;
	case 7:
		quotient = number / FL_FLOAT_STRING_TEN_MILLION;
		break;
	case 8:
		quotient = number / FL_FLOAT_STRING_HUNDRED_MILLION;
		break;
	default:
		FL_FLOAT_STRING_UNREACHABLE();
	}
	return quotient;
}

// Rounds the exact value of the float binarySignificand * 2^binaryExponent to
// the given number of significant decimal digits. The value is rounded to
// the nearest decimal number and a value exactly halfway between two decimal
// numbers is rounded to the one with the even last digit.
//
// The shortest decimal representation of the float is given as a number of
// nine digits with a nonzero first digit, nineDigits * 10^nineDigitsExponent.
// The precision must be from FL_FLOAT_STRING_MIN_PRECISION to
// FL_FLOAT_STRING_EIGHT_DIGIT_COUNT.
//
// Returns the rounded number as a number of eight digits with a nonzero
// first digit, or as 10^8 when the value was rounded up to the next power of
// ten. The value of the rounded number is the returned number times
// 10^(nineDigitsExponent + 1).
//
// The shortest representation is rounded instead of the exact value. When it
// has at most precision digits, nothing is removed and it is returned as it
// is. Otherwise a halfway point between two decimal numbers of precision
// digits has at most as many digits as the shortest representation has. If
// such a point was at the exact value or between the exact value and the
// shortest representation, it would convert back to the same float and be
// closer to the exact value. That is not possible, because the shortest
// representation is the closest of the shortest decimal numbers that convert
// back to the float. The exact value and the shortest representation are
// therefore rounded in the same direction, unless the shortest representation
// is itself a halfway point. In that case the exact value is compared with it.
static uint32_t FlFloatStringRoundToPrecision(uint32_t nineDigits, int nineDigitsExponent, int precision, uint32_t binarySignificand, int binaryExponent)
{
	assert(nineDigits >= FL_FLOAT_STRING_HUNDRED_MILLION && nineDigits < FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);
	assert(precision >= FL_FLOAT_STRING_MIN_PRECISION && precision <= FL_FLOAT_STRING_EIGHT_DIGIT_COUNT);
	// The first precision digits and the digits after them.
	int removedDigitCount = FL_FLOAT_STRING_MAX_DIGIT_COUNT - precision;
	uint32_t divisor = FlFloatStringSmallPowersOfTen[removedDigitCount];
	uint32_t quotient = FlFloatStringDivideByPowerOfTen(nineDigits, removedDigitCount);
	uint32_t remainder = nineDigits - quotient * divisor;
	uint32_t half = divisor >> 1;
	uint32_t roundUp;
	if (remainder != half)
	{
		roundUp = (remainder > half) ? 1u : 0u;
	}
	else
	{
		int comparison = FlFloatStringCompareFloatToDecimal(binarySignificand, binaryExponent, nineDigits, nineDigitsExponent);
		if (comparison != 0)
		{
			roundUp = (comparison > 0) ? 1u : 0u;
		}
		else
		{
			// The exact value is the halfway point. The even one of the quotient and the quotient plus one is selected.
			roundUp = quotient & 1;
		}
	}
	return (quotient + roundUp) * FlFloatStringSmallPowersOfTen[FL_FLOAT_STRING_EIGHT_DIGIT_COUNT - precision];
}

size_t FlFloatToString(_In_ float value, _In_ _In_range_(>, 0) int precision, _Out_writes_to_(FL_FLOAT_STRING_MAX_LENGTH, return) char* buffer)
{
	// A precision that is not valid is handled as the smallest valid precision.
	assert(precision >= FL_FLOAT_STRING_MIN_PRECISION);
	int digitLimit = (precision < FL_FLOAT_STRING_MIN_PRECISION) ? FL_FLOAT_STRING_MIN_PRECISION : precision;

	uint32_t bits;
	memcpy(&bits, &value, sizeof(bits));
	size_t signLength = (size_t)(bits >> FL_FLOAT_STRING_SIGN_SHIFT);
	uint32_t rawExponent = (bits >> FL_FLOAT_STRING_SIGNIFICAND_BIT_COUNT) & FL_FLOAT_STRING_RAW_EXPONENT_MASK;
	uint32_t rawSignificand = bits & FL_FLOAT_STRING_RAW_SIGNIFICAND_MASK;

	if (rawExponent == FL_FLOAT_STRING_RAW_EXPONENT_SPECIAL)
	{
		if (rawSignificand != 0)
		{
			memcpy(buffer, "nan", FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH);
			return FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH;
		}
		buffer[0] = '-';
		memcpy(buffer + signLength, "inf", FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH);
		return signLength + FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH;
	}

	// The sign is overwritten by the first character of the number when the value is not negative.
	buffer[0] = '-';
	char* text = buffer + signLength;

	// The significant digits as an eight digit number with a nonzero first
	// digit and an optional ninth digit, which is zero when it is not present,
	// and the decimal exponent of the first digit.
	uint32_t eightDigits;
	uint32_t ninthDigit;
	int decimalExponent;
	if (rawExponent != 0)
	{
		FlFloatStringDecimal decimal;
		if (rawSignificand != 0)
		{
			decimal = FlFloatStringToDecimalRegular(rawSignificand | FL_FLOAT_STRING_IMPLICIT_BIT, (int)rawExponent);
		}
		else
		{
			decimal = FlFloatStringToDecimalIrregular((int)rawExponent);
		}
		uint32_t significand = decimal.significand;
		uint32_t lastDigit = decimal.lastDigit;
		decimalExponent = decimal.exponent + FL_FLOAT_STRING_FIRST_DIGIT_EXPONENT_OFFSET + ((significand >= FL_FLOAT_STRING_TEN_MILLION) ? 1 : 0);
		if (significand < FL_FLOAT_STRING_ONE_MILLION)
		{
			significand = significand * FL_FLOAT_STRING_DECIMAL_BASE + lastDigit;
			lastDigit = 0;
			decimalExponent--;
		}
		if (significand < FL_FLOAT_STRING_TEN_MILLION)
		{
			eightDigits = significand * FL_FLOAT_STRING_DECIMAL_BASE + lastDigit;
			ninthDigit = 0;
		}
		else
		{
			eightDigits = significand;
			ninthDigit = lastDigit;
		}
	}
	else
	{
		if (rawSignificand == 0)
		{
			text[0] = '0';
			return signLength + 1;
		}
		// A subnormal number has fewer significant bits, so its shortest
		// decimal may have fewer digits than the eight that are encoded.
		FlFloatStringDecimal decimal = FlFloatStringToDecimalRegular(rawSignificand, FL_FLOAT_STRING_RAW_EXPONENT_SUBNORMAL);
		eightDigits = decimal.significand * FL_FLOAT_STRING_DECIMAL_BASE + decimal.lastDigit;
		decimalExponent = decimal.exponent + FL_FLOAT_STRING_FIRST_DIGIT_EXPONENT_OFFSET;
		assert(eightDigits != 0);
		for (int i = 0; i < FL_FLOAT_STRING_SUBNORMAL_SCALING_LIMIT && eightDigits < FL_FLOAT_STRING_TEN_MILLION; i++)
		{
			eightDigits *= FL_FLOAT_STRING_DECIMAL_BASE;
			decimalExponent--;
		}
		ninthDigit = 0;
	}
	assert(eightDigits >= FL_FLOAT_STRING_TEN_MILLION && eightDigits < FL_FLOAT_STRING_HUNDRED_MILLION);
	assert(ninthDigit < FL_FLOAT_STRING_DECIMAL_BASE);

	if (digitLimit < FL_FLOAT_STRING_MAX_DIGIT_COUNT)
	{
		// The digits are the shortest representation as a nine digit number,
		// whose last digit is eight places below the first digit. The float
		// is binarySignificand * 2^binaryExponent, where a subnormal number
		// has no implicit bit and the exponent of the smallest normal numbers.
		uint32_t nineDigits = eightDigits * FL_FLOAT_STRING_DECIMAL_BASE + ninthDigit;
		int nineDigitsExponent = decimalExponent - (FL_FLOAT_STRING_MAX_DIGIT_COUNT - 1);
		uint32_t binarySignificand = rawSignificand;
		int binaryExponent = FL_FLOAT_STRING_RAW_EXPONENT_SUBNORMAL - FL_FLOAT_STRING_EXPONENT_OFFSET;
		if (rawExponent != 0)
		{
			binarySignificand |= FL_FLOAT_STRING_IMPLICIT_BIT;
			binaryExponent = (int)rawExponent - FL_FLOAT_STRING_EXPONENT_OFFSET;
		}
		eightDigits = FlFloatStringRoundToPrecision(nineDigits, nineDigitsExponent, digitLimit, binarySignificand, binaryExponent);
		ninthDigit = 0;
		if (eightDigits == FL_FLOAT_STRING_HUNDRED_MILLION)
		{
			// The value was rounded up to the next power of ten.
			eightDigits = FL_FLOAT_STRING_TEN_MILLION;
			decimalExponent++;
		}
		assert(eightDigits >= FL_FLOAT_STRING_TEN_MILLION && eightDigits < FL_FLOAT_STRING_HUNDRED_MILLION);
	}

	// The least significant bit is set before counting, so that the count is
	// defined for every input. It does not change the result, because the
	// first digit is not zero.
	uint64_t digitValues = FlFloatStringEncodeEightDigits(eightDigits);
	uint64_t digits = digitValues + FL_FLOAT_STRING_ASCII_ZEROS;
	char ninthCharacter = (char)('0' + ninthDigit);
	int digitCount = FL_FLOAT_STRING_MAX_DIGIT_COUNT;
	if (ninthDigit == 0)
	{
		digitCount = FL_FLOAT_STRING_EIGHT_DIGIT_COUNT - (FlFloatStringCountLeadingZeroBits64(digitValues | 1) / FL_FLOAT_STRING_BITS_PER_CHARACTER);
	}

	size_t length;
	if (decimalExponent >= 0 && decimalExponent <= FL_FLOAT_STRING_MAX_FIXED_EXPONENT)
	{
		// Fixed notation with at least one digit before the decimal point.
		// The first eight characters are composed in an integer: the integer
		// digits, the decimal point and the fraction digits moved up by one
		// character. The eighth digit is moved out and written separately.
		// When there is no fraction, the zero digit values pad the integer
		// and the decimal point is left beyond the returned length.
		int integerDigitCount = decimalExponent + 1;
		int pointShift = integerDigitCount * FL_FLOAT_STRING_BITS_PER_CHARACTER;
		uint64_t integerMask = (1ull << pointShift) - 1;
		uint64_t firstCharacters = (digits & integerMask) | ((uint64_t)'.' << pointShift) | ((digits & ~integerMask) << FL_FLOAT_STRING_BITS_PER_CHARACTER);
		memcpy(text, &firstCharacters, sizeof(firstCharacters));
		text[FL_FLOAT_STRING_EIGHT_DIGIT_COUNT] = (char)(digits >> FL_FLOAT_STRING_EIGHTH_DIGIT_SHIFT);
		text[FL_FLOAT_STRING_EIGHT_DIGIT_COUNT + 1] = ninthCharacter;
		length = (size_t)((digitCount > integerDigitCount) ? (digitCount + 1) : integerDigitCount);
	}
	else if (decimalExponent >= FL_FLOAT_STRING_MIN_FIXED_EXPONENT && decimalExponent < 0)
	{
		// Fixed notation with a zero before the decimal point.
		uint64_t zeroPointPrefix = FL_FLOAT_STRING_ZERO_POINT_PREFIX;
		int digitOffset = 1 - decimalExponent;
		memcpy(text, &zeroPointPrefix, sizeof(zeroPointPrefix));
		memcpy(text + digitOffset, &digits, sizeof(digits));
		text[digitOffset + FL_FLOAT_STRING_EIGHT_DIGIT_COUNT] = ninthCharacter;
		length = (size_t)(digitOffset + digitCount);
	}
	else
	{
		// Scientific notation. The digits are written after the position of
		// the decimal point and the first digit is then moved before it.
		// The exponent overwrites the decimal point when there is one digit.
		memcpy(text + 1, &digits, sizeof(digits));
		text[FL_FLOAT_STRING_EIGHT_DIGIT_COUNT + 1] = ninthCharacter;
		text[0] = (char)digits;
		text[1] = '.';
		int exponentOffset = digitCount + ((digitCount > 1) ? 1 : 0);
		uint32_t exponentMagnitude = (uint32_t)((decimalExponent < 0) ? -decimalExponent : decimalExponent);
		assert(exponentMagnitude < FL_FLOAT_STRING_DECIMAL_BASE * FL_FLOAT_STRING_DECIMAL_BASE);
		uint32_t exponentTens = (exponentMagnitude * (uint32_t)FL_FLOAT_STRING_DIVIDE_BY_10_MULTIPLIER) >> FL_FLOAT_STRING_DIVIDE_BY_10_SHIFT;
		uint32_t exponentOnes = exponentMagnitude - exponentTens * FL_FLOAT_STRING_DECIMAL_BASE;
		// The four characters of the exponent part are composed in an integer in memory order.
		uint32_t exponentSign = (decimalExponent < 0) ? (uint32_t)'-' : (uint32_t)'+';
		uint32_t exponentText = (uint32_t)'e' |
			(exponentSign << FL_FLOAT_STRING_BITS_PER_CHARACTER) |
			(((uint32_t)'0' + exponentTens) << (2 * FL_FLOAT_STRING_BITS_PER_CHARACTER)) |
			(((uint32_t)'0' + exponentOnes) << (3 * FL_FLOAT_STRING_BITS_PER_CHARACTER));
		memcpy(text + exponentOffset, &exponentText, sizeof(exponentText));
		length = (size_t)(exponentOffset + FL_FLOAT_STRING_EXPONENT_TEXT_LENGTH);
	}

	assert(length != 0 && signLength + length <= FL_FLOAT_STRING_MAX_LENGTH);
	return signLength + length;
}

// String to float conversion. The steps of the algorithm are described in the
// description at the beginning of this file.

#define FL_FLOAT_STRING_SIGN_BIT 0x80000000u
// The bits of positive infinity.
#define FL_FLOAT_STRING_INFINITY_BITS 0x7F800000u
// The bits of the float returned for a string that is not a number: a positive quiet NaN without a payload.
#define FL_FLOAT_STRING_QUIET_NAN_BITS 0x7FC00000u
// The raw exponent of a normal float is its binary exponent plus this bias.
#define FL_FLOAT_STRING_EXPONENT_BIAS 127

// The bit that is set in an ASCII lower case letter and clear in the corresponding upper case letter.
#define FL_FLOAT_STRING_ASCII_LOWER_CASE_BIT 0x20
// Length of the string "infinity". Its first FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH characters are the string "inf".
#define FL_FLOAT_STRING_INFINITY_TEXT_LENGTH 8

// The number of decimal digits that always fit in a 64-bit unsigned integer
// and the smallest integer with that many digits (10^18).
#define FL_FLOAT_STRING_EXACT_DIGIT_COUNT 19
#define FL_FLOAT_STRING_MIN_EXACT_DIGIT_INTEGER 1000000000000000000ull
// The exponent part of a string is not accumulated beyond this limit (10^17),
// so that it can not overflow. The limit is greater than the number of digits
// in any string that fits in memory, so an exponent at the limit is never
// cancelled by the position of the decimal point.
#define FL_FLOAT_STRING_EXPONENT_SATURATION_LIMIT 100000000000000000ll
// Upper limit for the length of a string, far above the size of any address
// space, that keeps the 64-bit arithmetic on decimal exponents from overflowing.
#define FL_FLOAT_STRING_MAX_SCAN_LENGTH (1ull << 60)

// Constants for testing and converting eight ASCII digits in one 64-bit integer.
// A byte of the sum of the characters and the addend has its most significant
// bit set when the character is above '9', and a byte of the difference of
// the characters and FL_FLOAT_STRING_ASCII_ZEROS when the character is below '0'.
#define FL_FLOAT_STRING_DIGIT_TEST_ADDEND 0x4646464646464646ull
#define FL_FLOAT_STRING_DIGIT_TEST_MASK 0x8080808080808080ull
// The two digit numbers in the bytes 0 and 4 are selected with the mask. The
// ones in the bytes 2 and 6 are moved to the same position with the shift.
#define FL_FLOAT_STRING_DIGIT_PAIR_MASK 0x000000FF000000FFull
#define FL_FLOAT_STRING_DIGIT_PAIR_SHIFT 16
// 100 + (1000000 << 32) and 1 + (10000 << 32). The products place the sum of
// the two digit numbers weighted by their powers of ten in the upper 32 bits.
#define FL_FLOAT_STRING_FIRST_PAIRS_MULTIPLIER 0x000F424000000064ull
#define FL_FLOAT_STRING_SECOND_PAIRS_MULTIPLIER 0x0000271000000001ull

// The range of the table of powers of ten of the string to float conversion.
// A decimal with a nonzero 64-bit significand and a smaller exponent is less
// than half of the smallest float (2^64 * 10^-65 < 2^-150), and one with a
// larger exponent is greater than every finite float.
#define FL_FLOAT_STRING_PARSE_MIN_POWER_OF_TEN (-64)
#define FL_FLOAT_STRING_PARSE_MAX_POWER_OF_TEN 38
#define FL_FLOAT_STRING_PARSE_POWER_OF_TEN_COUNT 103

// floor(log2(10^exponent)) is computed as
// (exponent * FL_FLOAT_STRING_PARSE_LOG2_10_MULTIPLIER) >> FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT,
// where the multiplier is round(log2(10) * 2^16). This is exact for all
// exponents in the range of the table.
#define FL_FLOAT_STRING_PARSE_LOG2_10_MULTIPLIER 217706
#define FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT 16
// Added before the shift and subtracted after it, so that a negative value is never shifted.
#define FL_FLOAT_STRING_PARSE_LOG2_10_BIAS 213

// Number of bits of the product that are used on top of the explicit bits of
// the significand: the implicit bit, the bit that decides the rounding and
// one bit that is lost when the most significant bit of the product is zero.
#define FL_FLOAT_STRING_PARSE_EXTRA_BIT_COUNT 3
// The bits of the upper half of the product that are below the used bits.
// Only when all of them are ones can the lower half of the power of ten
// change the used bits.
#define FL_FLOAT_STRING_PARSE_PRECISION_MASK (UINT64_MAX >> (FL_FLOAT_STRING_SIGNIFICAND_BIT_COUNT + FL_FLOAT_STRING_PARSE_EXTRA_BIT_COUNT))
// Number of bits the upper half of the product is shifted to the right, when
// its most significant bit is zero, to get the significand with the implicit
// bit and the rounding bit.
#define FL_FLOAT_STRING_PARSE_SIGNIFICAND_SHIFT (FL_FLOAT_STRING_UINT64_BIT_COUNT - FL_FLOAT_STRING_SIGNIFICAND_BIT_COUNT - FL_FLOAT_STRING_PARSE_EXTRA_BIT_COUNT)
// A decimal of at most 19 digits can be exactly halfway between two adjacent
// floats only when its exponent is in this range.
#define FL_FLOAT_STRING_PARSE_MIN_TIE_EXPONENT (-17)
#define FL_FLOAT_STRING_PARSE_MAX_TIE_EXPONENT 10
// The rounding bit and the lowest bit of the significand above it, and their
// value when the rounding bit is set and the significand is even. In a tie
// this is the case where the significand must not be rounded up.
#define FL_FLOAT_STRING_PARSE_TIE_BITS_MASK 3u
#define FL_FLOAT_STRING_PARSE_TIE_EVEN_BITS 1u

FL_FLOAT_STRING_STATIC_ASSERT(FL_FLOAT_STRING_PARSE_MAX_POWER_OF_TEN - FL_FLOAT_STRING_PARSE_MIN_POWER_OF_TEN + 1 == FL_FLOAT_STRING_PARSE_POWER_OF_TEN_COUNT, FlFloatStringAssertParsePowerOfTenCount);
// The biased logarithm must not be negative for the smallest exponent of the table.
FL_FLOAT_STRING_STATIC_ASSERT(FL_FLOAT_STRING_PARSE_MIN_POWER_OF_TEN * FL_FLOAT_STRING_PARSE_LOG2_10_MULTIPLIER + (FL_FLOAT_STRING_PARSE_LOG2_10_BIAS << FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT) >= 0, FlFloatStringAssertParseLogarithmBias);
// Eight characters are loaded to one 64-bit integer.
FL_FLOAT_STRING_STATIC_ASSERT(sizeof(uint64_t) == FL_FLOAT_STRING_EIGHT_DIGIT_COUNT, FlFloatStringAssertEightCharactersIn64Bits);

// A decimal number scanned from a string. When hasMoreDigits is zero, the
// value of the number is exactly significand * 10^exponent. Otherwise the
// significand holds the first FL_FLOAT_STRING_EXACT_DIGIT_COUNT significant
// digits of the number and the value is greater than or equal to
// significand * 10^exponent and less than (significand + 1) * 10^exponent.
// The digits of the number are the digits of the integer part followed by the
// digits of the fraction part. They are in the scanned string, which must
// outlive the structure. The index of the first nonzero digit is
// significantDigitIndex, which is only set when hasMoreDigits is nonzero.
typedef struct
{
	uint64_t significand;
	int64_t exponent;
	const char* integerDigits;
	size_t integerDigitCount;
	const char* fractionDigits;
	size_t fractionDigitCount;
	size_t significantDigitIndex;
	int hasMoreDigits;
} FlFloatStringDecimalNumber;

// Powers of ten from 10^-64 to 10^38 as the most significant 128 bits of
// their significands, with the rounding that the Eisel-Lemire algorithm
// requires: the powers from 10^-27 to 10^-1 are rounded up and the other
// powers that are not exact are rounded down. This differs from the rounding
// of FlFloatStringPowersOfTen, so the two tables
// can not be shared.
static const FlFloatStringPowerOfTen FlFloatStringParsePowersOfTen[FL_FLOAT_STRING_PARSE_POWER_OF_TEN_COUNT] = {
	{ 0xA87FEA27A539E9A5ull, 0x3F2398D747B36224ull }, // 10^-64
	{ 0xD29FE4B18E88640Eull, 0x8EEC7F0D19A03AADull }, // 10^-63
	{ 0x83A3EEEEF9153E89ull, 0x1953CF68300424ACull }, // 10^-62
	{ 0xA48CEAAAB75A8E2Bull, 0x5FA8C3423C052DD7ull }, // 10^-61
	{ 0xCDB02555653131B6ull, 0x3792F412CB06794Dull }, // 10^-60
	{ 0x808E17555F3EBF11ull, 0xE2BBD88BBEE40BD0ull }, // 10^-59
	{ 0xA0B19D2AB70E6ED6ull, 0x5B6ACEAEAE9D0EC4ull }, // 10^-58
	{ 0xC8DE047564D20A8Bull, 0xF245825A5A445275ull }, // 10^-57
	{ 0xFB158592BE068D2Eull, 0xEED6E2F0F0D56712ull }, // 10^-56
	{ 0x9CED737BB6C4183Dull, 0x55464DD69685606Bull }, // 10^-55
	{ 0xC428D05AA4751E4Cull, 0xAA97E14C3C26B886ull }, // 10^-54
	{ 0xF53304714D9265DFull, 0xD53DD99F4B3066A8ull }, // 10^-53
	{ 0x993FE2C6D07B7FABull, 0xE546A8038EFE4029ull }, // 10^-52
	{ 0xBF8FDB78849A5F96ull, 0xDE98520472BDD033ull }, // 10^-51
	{ 0xEF73D256A5C0F77Cull, 0x963E66858F6D4440ull }, // 10^-50
	{ 0x95A8637627989AADull, 0xDDE7001379A44AA8ull }, // 10^-49
	{ 0xBB127C53B17EC159ull, 0x5560C018580D5D52ull }, // 10^-48
	{ 0xE9D71B689DDE71AFull, 0xAAB8F01E6E10B4A6ull }, // 10^-47
	{ 0x9226712162AB070Dull, 0xCAB3961304CA70E8ull }, // 10^-46
	{ 0xB6B00D69BB55C8D1ull, 0x3D607B97C5FD0D22ull }, // 10^-45
	{ 0xE45C10C42A2B3B05ull, 0x8CB89A7DB77C506Aull }, // 10^-44
	{ 0x8EB98A7A9A5B04E3ull, 0x77F3608E92ADB242ull }, // 10^-43
	{ 0xB267ED1940F1C61Cull, 0x55F038B237591ED3ull }, // 10^-42
	{ 0xDF01E85F912E37A3ull, 0x6B6C46DEC52F6688ull }, // 10^-41
	{ 0x8B61313BBABCE2C6ull, 0x2323AC4B3B3DA015ull }, // 10^-40
	{ 0xAE397D8AA96C1B77ull, 0xABEC975E0A0D081Aull }, // 10^-39
	{ 0xD9C7DCED53C72255ull, 0x96E7BD358C904A21ull }, // 10^-38
	{ 0x881CEA14545C7575ull, 0x7E50D64177DA2E54ull }, // 10^-37
	{ 0xAA242499697392D2ull, 0xDDE50BD1D5D0B9E9ull }, // 10^-36
	{ 0xD4AD2DBFC3D07787ull, 0x955E4EC64B44E864ull }, // 10^-35
	{ 0x84EC3C97DA624AB4ull, 0xBD5AF13BEF0B113Eull }, // 10^-34
	{ 0xA6274BBDD0FADD61ull, 0xECB1AD8AEACDD58Eull }, // 10^-33
	{ 0xCFB11EAD453994BAull, 0x67DE18EDA5814AF2ull }, // 10^-32
	{ 0x81CEB32C4B43FCF4ull, 0x80EACF948770CED7ull }, // 10^-31
	{ 0xA2425FF75E14FC31ull, 0xA1258379A94D028Dull }, // 10^-30
	{ 0xCAD2F7F5359A3B3Eull, 0x096EE45813A04330ull }, // 10^-29
	{ 0xFD87B5F28300CA0Dull, 0x8BCA9D6E188853FCull }, // 10^-28
	{ 0x9E74D1B791E07E48ull, 0x775EA264CF55347Eull }, // 10^-27
	{ 0xC612062576589DDAull, 0x95364AFE032A819Eull }, // 10^-26
	{ 0xF79687AED3EEC551ull, 0x3A83DDBD83F52205ull }, // 10^-25
	{ 0x9ABE14CD44753B52ull, 0xC4926A9672793543ull }, // 10^-24
	{ 0xC16D9A0095928A27ull, 0x75B7053C0F178294ull }, // 10^-23
	{ 0xF1C90080BAF72CB1ull, 0x5324C68B12DD6339ull }, // 10^-22
	{ 0x971DA05074DA7BEEull, 0xD3F6FC16EBCA5E04ull }, // 10^-21
	{ 0xBCE5086492111AEAull, 0x88F4BB1CA6BCF585ull }, // 10^-20
	{ 0xEC1E4A7DB69561A5ull, 0x2B31E9E3D06C32E6ull }, // 10^-19
	{ 0x9392EE8E921D5D07ull, 0x3AFF322E62439FD0ull }, // 10^-18
	{ 0xB877AA3236A4B449ull, 0x09BEFEB9FAD487C3ull }, // 10^-17
	{ 0xE69594BEC44DE15Bull, 0x4C2EBE687989A9B4ull }, // 10^-16
	{ 0x901D7CF73AB0ACD9ull, 0x0F9D37014BF60A11ull }, // 10^-15
	{ 0xB424DC35095CD80Full, 0x538484C19EF38C95ull }, // 10^-14
	{ 0xE12E13424BB40E13ull, 0x2865A5F206B06FBAull }, // 10^-13
	{ 0x8CBCCC096F5088CBull, 0xF93F87B7442E45D4ull }, // 10^-12
	{ 0xAFEBFF0BCB24AAFEull, 0xF78F69A51539D749ull }, // 10^-11
	{ 0xDBE6FECEBDEDD5BEull, 0xB573440E5A884D1Cull }, // 10^-10
	{ 0x89705F4136B4A597ull, 0x31680A88F8953031ull }, // 10^-9
	{ 0xABCC77118461CEFCull, 0xFDC20D2B36BA7C3Eull }, // 10^-8
	{ 0xD6BF94D5E57A42BCull, 0x3D32907604691B4Dull }, // 10^-7
	{ 0x8637BD05AF6C69B5ull, 0xA63F9A49C2C1B110ull }, // 10^-6
	{ 0xA7C5AC471B478423ull, 0x0FCF80DC33721D54ull }, // 10^-5
	{ 0xD1B71758E219652Bull, 0xD3C36113404EA4A9ull }, // 10^-4
	{ 0x83126E978D4FDF3Bull, 0x645A1CAC083126EAull }, // 10^-3
	{ 0xA3D70A3D70A3D70Aull, 0x3D70A3D70A3D70A4ull }, // 10^-2
	{ 0xCCCCCCCCCCCCCCCCull, 0xCCCCCCCCCCCCCCCDull }, // 10^-1
	{ 0x8000000000000000ull, 0x0000000000000000ull }, // 10^0
	{ 0xA000000000000000ull, 0x0000000000000000ull }, // 10^1
	{ 0xC800000000000000ull, 0x0000000000000000ull }, // 10^2
	{ 0xFA00000000000000ull, 0x0000000000000000ull }, // 10^3
	{ 0x9C40000000000000ull, 0x0000000000000000ull }, // 10^4
	{ 0xC350000000000000ull, 0x0000000000000000ull }, // 10^5
	{ 0xF424000000000000ull, 0x0000000000000000ull }, // 10^6
	{ 0x9896800000000000ull, 0x0000000000000000ull }, // 10^7
	{ 0xBEBC200000000000ull, 0x0000000000000000ull }, // 10^8
	{ 0xEE6B280000000000ull, 0x0000000000000000ull }, // 10^9
	{ 0x9502F90000000000ull, 0x0000000000000000ull }, // 10^10
	{ 0xBA43B74000000000ull, 0x0000000000000000ull }, // 10^11
	{ 0xE8D4A51000000000ull, 0x0000000000000000ull }, // 10^12
	{ 0x9184E72A00000000ull, 0x0000000000000000ull }, // 10^13
	{ 0xB5E620F480000000ull, 0x0000000000000000ull }, // 10^14
	{ 0xE35FA931A0000000ull, 0x0000000000000000ull }, // 10^15
	{ 0x8E1BC9BF04000000ull, 0x0000000000000000ull }, // 10^16
	{ 0xB1A2BC2EC5000000ull, 0x0000000000000000ull }, // 10^17
	{ 0xDE0B6B3A76400000ull, 0x0000000000000000ull }, // 10^18
	{ 0x8AC7230489E80000ull, 0x0000000000000000ull }, // 10^19
	{ 0xAD78EBC5AC620000ull, 0x0000000000000000ull }, // 10^20
	{ 0xD8D726B7177A8000ull, 0x0000000000000000ull }, // 10^21
	{ 0x878678326EAC9000ull, 0x0000000000000000ull }, // 10^22
	{ 0xA968163F0A57B400ull, 0x0000000000000000ull }, // 10^23
	{ 0xD3C21BCECCEDA100ull, 0x0000000000000000ull }, // 10^24
	{ 0x84595161401484A0ull, 0x0000000000000000ull }, // 10^25
	{ 0xA56FA5B99019A5C8ull, 0x0000000000000000ull }, // 10^26
	{ 0xCECB8F27F4200F3Aull, 0x0000000000000000ull }, // 10^27
	{ 0x813F3978F8940984ull, 0x4000000000000000ull }, // 10^28
	{ 0xA18F07D736B90BE5ull, 0x5000000000000000ull }, // 10^29
	{ 0xC9F2C9CD04674EDEull, 0xA400000000000000ull }, // 10^30
	{ 0xFC6F7C4045812296ull, 0x4D00000000000000ull }, // 10^31
	{ 0x9DC5ADA82B70B59Dull, 0xF020000000000000ull }, // 10^32
	{ 0xC5371912364CE305ull, 0x6C28000000000000ull }, // 10^33
	{ 0xF684DF56C3E01BC6ull, 0xC732000000000000ull }, // 10^34
	{ 0x9A130B963A6C115Cull, 0x3C7F400000000000ull }, // 10^35
	{ 0xC097CE7BC90715B3ull, 0x4B9F100000000000ull }, // 10^36
	{ 0xF0BDC21ABB48DB20ull, 0x1E86D40000000000ull }, // 10^37
	{ 0x96769950B50D88F4ull, 0x1314448000000000ull }  // 10^38
};

// Returns nonzero when the character is an ASCII decimal digit.
static int FlFloatStringIsDigit(char character)
{
	return (uint8_t)((uint8_t)character - (uint8_t)'0') < FL_FLOAT_STRING_DECIMAL_BASE;
}

// Converts eight ASCII digits to their value. The digits are in the integer
// in memory order, so the first of them is in the least significant byte.
// All eight characters must be digits.
static uint32_t FlFloatStringDecodeEightDigits(uint64_t characters)
{
	uint64_t digitValues = characters - FL_FLOAT_STRING_ASCII_ZEROS;
	// Four two digit numbers in the bytes 0, 2, 4 and 6.
	uint64_t digitPairs = (digitValues * FL_FLOAT_STRING_DECIMAL_BASE) + (digitValues >> FL_FLOAT_STRING_BITS_PER_CHARACTER);
	uint64_t weightedSum = ((digitPairs & FL_FLOAT_STRING_DIGIT_PAIR_MASK) * FL_FLOAT_STRING_FIRST_PAIRS_MULTIPLIER) +
		(((digitPairs >> FL_FLOAT_STRING_DIGIT_PAIR_SHIFT) & FL_FLOAT_STRING_DIGIT_PAIR_MASK) * FL_FLOAT_STRING_SECOND_PAIRS_MULTIPLIER);
	uint32_t value = (uint32_t)(weightedSum >> FL_FLOAT_STRING_UINT32_BIT_COUNT);
	assert(value < FL_FLOAT_STRING_HUNDRED_MILLION);
	return value;
}

// Scans the decimal digits at the beginning of the string and appends them to
// the decimal integer in *value, which wraps around when it does not fit in
// 64 bits. Returns the number of digits scanned.
static size_t FlFloatStringScanDigits(_In_ size_t length, _In_reads_(length) const char* string, _Inout_ uint64_t* value)
{
	uint64_t accumulator = *value;
	size_t position = 0;
	// Eight digits at a time. The characters are loaded only when all eight of them are inside the string.
	while (length - position >= FL_FLOAT_STRING_EIGHT_DIGIT_COUNT)
	{
		uint64_t characters;
		memcpy(&characters, string + position, sizeof(characters));
		if (((characters + FL_FLOAT_STRING_DIGIT_TEST_ADDEND) | (characters - FL_FLOAT_STRING_ASCII_ZEROS)) & FL_FLOAT_STRING_DIGIT_TEST_MASK)
		{
			break;
		}
		accumulator = accumulator * FL_FLOAT_STRING_HUNDRED_MILLION + FlFloatStringDecodeEightDigits(characters);
		position += FL_FLOAT_STRING_EIGHT_DIGIT_COUNT;
	}
	while (position < length && FlFloatStringIsDigit(string[position]))
	{
		accumulator = accumulator * FL_FLOAT_STRING_DECIMAL_BASE + (uint64_t)(string[position] - '0');
		position++;
	}
	*value = accumulator;
	return position;
}

// Returns the digit character at the given index of the digits of the number.
static char FlFloatStringGetDigit(_In_ const FlFloatStringDecimalNumber* number, size_t index)
{
	assert(index < number->integerDigitCount + number->fractionDigitCount);
	if (index < number->integerDigitCount)
	{
		return number->integerDigits[index];
	}
	return number->fractionDigits[index - number->integerDigitCount];
}

// Scans a decimal number without a sign: a mantissa with at least one digit
// and an optional decimal point, followed by an optional exponent part.
// Returns nonzero when the whole string is such a number. When the string is
// not, returns zero and the contents of the number are unspecified.
_Success_(return != 0) static int FlFloatStringScanDecimalNumber(_In_ size_t length, _In_reads_(length) const char* string, _Out_ FlFloatStringDecimalNumber* number)
{
	assert((uint64_t)length <= FL_FLOAT_STRING_MAX_SCAN_LENGTH);
	uint64_t significand = 0;
	size_t integerDigitCount = FlFloatStringScanDigits(length, string, &significand);
	size_t position = integerDigitCount;
	const char* fractionDigits = string + position;
	size_t fractionDigitCount = 0;
	if (position < length && string[position] == '.')
	{
		position++;
		fractionDigits = string + position;
		fractionDigitCount = FlFloatStringScanDigits(length - position, fractionDigits, &significand);
		position += fractionDigitCount;
	}
	size_t digitCount = integerDigitCount + fractionDigitCount;
	if (digitCount == 0)
	{
		return 0;
	}

	int64_t explicitExponent = 0;
	if (position < length && (string[position] | FL_FLOAT_STRING_ASCII_LOWER_CASE_BIT) == 'e')
	{
		position++;
		int isExponentNegative = 0;
		if (position < length && (string[position] == '+' || string[position] == '-'))
		{
			isExponentNegative = string[position] == '-';
			position++;
		}
		if (position == length || !FlFloatStringIsDigit(string[position]))
		{
			return 0;
		}
		while (position < length && FlFloatStringIsDigit(string[position]))
		{
			if (explicitExponent < FL_FLOAT_STRING_EXPONENT_SATURATION_LIMIT)
			{
				explicitExponent = explicitExponent * FL_FLOAT_STRING_DECIMAL_BASE + (string[position] - '0');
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

	number->integerDigits = string;
	number->integerDigitCount = integerDigitCount;
	number->fractionDigits = fractionDigits;
	number->fractionDigitCount = fractionDigitCount;
	number->significantDigitIndex = 0;
	number->hasMoreDigits = 0;

	// The number of the digits that are in the significand. The digits after
	// them, when there are any, are in effect a fraction of the significand.
	size_t accumulatedDigitCount = digitCount;
	if (digitCount > FL_FLOAT_STRING_EXACT_DIGIT_COUNT)
	{
		// The significand has wrapped around unless enough of the digits are
		// zeros before the first nonzero digit, which do not count.
		size_t leadingZeroCount = 0;
		while (leadingZeroCount < digitCount && FlFloatStringGetDigit(number, leadingZeroCount) == '0')
		{
			leadingZeroCount++;
		}
		if (digitCount - leadingZeroCount > FL_FLOAT_STRING_EXACT_DIGIT_COUNT)
		{
			accumulatedDigitCount = leadingZeroCount + FL_FLOAT_STRING_EXACT_DIGIT_COUNT;
			significand = 0;
			for (size_t i = leadingZeroCount; i < accumulatedDigitCount; i++)
			{
				significand = significand * FL_FLOAT_STRING_DECIMAL_BASE + (uint64_t)(FlFloatStringGetDigit(number, i) - '0');
			}
			assert(significand >= FL_FLOAT_STRING_MIN_EXACT_DIGIT_INTEGER);
			number->significantDigitIndex = leadingZeroCount;
			number->hasMoreDigits = 1;
		}
	}
	number->significand = significand;
	number->exponent = explicitExponent + (int64_t)integerDigitCount - (int64_t)accumulatedDigitCount;
	return 1;
}

// Returns nonzero when the string is "inf" or "infinity" in any letter case.
static int FlFloatStringIsInfinityText(_In_ size_t length, _In_reads_(length) const char* string)
{
	static const char infinityText[FL_FLOAT_STRING_INFINITY_TEXT_LENGTH + 1] = "infinity";
	if (length != FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH && length != FL_FLOAT_STRING_INFINITY_TEXT_LENGTH)
	{
		return 0;
	}
	for (size_t i = 0; i < length; i++)
	{
		// Setting the lower case bit maps only a letter and its upper case form to the letter.
		if ((string[i] | FL_FLOAT_STRING_ASCII_LOWER_CASE_BIT) != infinityText[i])
		{
			return 0;
		}
	}
	return 1;
}

// Returns the bits of the float that is nearest to significand * 10^decimalExponent,
// with a tie rounded to the float with the even significand. The sign bit of
// the result is zero. The value is converted with the Eisel-Lemire algorithm,
// which gives the correctly rounded result for every 64-bit significand.
static uint32_t FlFloatStringDecimalToFloatBits(uint64_t significand, int64_t decimalExponent)
{
	if (significand == 0 || decimalExponent < FL_FLOAT_STRING_PARSE_MIN_POWER_OF_TEN)
	{
		return 0;
	}
	if (decimalExponent > FL_FLOAT_STRING_PARSE_MAX_POWER_OF_TEN)
	{
		return FL_FLOAT_STRING_INFINITY_BITS;
	}

	// The significand with its most significant bit set times the most
	// significant 64 bits of the power of ten.
	int leadingZeroBitCount = FlFloatStringCountLeadingZeroBits64(significand);
	uint64_t normalizedSignificand = significand << leadingZeroBitCount;
	const FlFloatStringPowerOfTen* power = &FlFloatStringParsePowersOfTen[(size_t)(decimalExponent - FL_FLOAT_STRING_PARSE_MIN_POWER_OF_TEN)];
	uint64_t productHigh = FlFloatStringMultiplyHigh64(normalizedSignificand, power->high);
	uint64_t productLow = normalizedSignificand * power->high;
	if ((productHigh & FL_FLOAT_STRING_PARSE_PRECISION_MASK) == FL_FLOAT_STRING_PARSE_PRECISION_MASK)
	{
		// The bits of the product that are used may still change, so the
		// product is refined with the next 64 bits of the power of ten.
		uint64_t secondProductHigh = FlFloatStringMultiplyHigh64(normalizedSignificand, power->low);
		productLow += secondProductHigh;
		if (productLow < secondProductHigh)
		{
			productHigh++;
		}
	}

	// The binary significand with the implicit bit and one rounding bit below it.
	int upperBit = (int)(productHigh >> (FL_FLOAT_STRING_UINT64_BIT_COUNT - 1));
	int shift = upperBit + FL_FLOAT_STRING_PARSE_SIGNIFICAND_SHIFT;
	uint64_t binarySignificand = productHigh >> shift;

	// floor(log2(10^decimalExponent))
	int32_t biasedLogarithm = (int32_t)decimalExponent * FL_FLOAT_STRING_PARSE_LOG2_10_MULTIPLIER + ((int32_t)FL_FLOAT_STRING_PARSE_LOG2_10_BIAS << FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT);
	assert(biasedLogarithm >= 0);
	int powerBinaryExponent = (int)((uint32_t)biasedLogarithm >> FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT) - FL_FLOAT_STRING_PARSE_LOG2_10_BIAS;
	// The raw exponent of the float when the value is in the range of normal floats.
	int rawExponent = powerBinaryExponent + (FL_FLOAT_STRING_UINT64_BIT_COUNT - 1) + upperBit - leadingZeroBitCount + FL_FLOAT_STRING_EXPONENT_BIAS;

	if (rawExponent <= 0)
	{
		// The value is below the smallest normal float. The significand is
		// shifted to the position of the significand of a subnormal float and
		// rounded. A decimal of at most 19 digits is never exactly halfway
		// between two subnormal floats, so the rounding bit alone decides.
		int subnormalShift = FL_FLOAT_STRING_RAW_EXPONENT_SUBNORMAL - rawExponent;
		if (subnormalShift >= FL_FLOAT_STRING_UINT64_BIT_COUNT)
		{
			return 0;
		}
		binarySignificand >>= subnormalShift;
		binarySignificand += binarySignificand & 1;
		binarySignificand >>= 1;
		// When the significand was rounded up to the implicit bit, the value
		// is the smallest normal float and the bit is its raw exponent.
		assert(binarySignificand <= FL_FLOAT_STRING_IMPLICIT_BIT);
		return (uint32_t)binarySignificand;
	}

	// The value is exactly halfway between two floats when the rounding bit
	// is set and all the bits of the exact product below it are zeros, which
	// is possible only for a small range of exponents. The significand is
	// then rounded to even: the rounding bit is cleared when the bit above it
	// is zero, and rounded up below otherwise.
	if (productLow <= 1 &&
		decimalExponent >= FL_FLOAT_STRING_PARSE_MIN_TIE_EXPONENT && decimalExponent <= FL_FLOAT_STRING_PARSE_MAX_TIE_EXPONENT &&
		(binarySignificand & FL_FLOAT_STRING_PARSE_TIE_BITS_MASK) == FL_FLOAT_STRING_PARSE_TIE_EVEN_BITS && (binarySignificand << shift) == productHigh)
	{
		binarySignificand &= ~(uint64_t)1;
	}

	binarySignificand += binarySignificand & 1;
	binarySignificand >>= 1;
	if (binarySignificand >= ((uint64_t)FL_FLOAT_STRING_IMPLICIT_BIT << 1))
	{
		// The significand was rounded up to the next power of two.
		binarySignificand = FL_FLOAT_STRING_IMPLICIT_BIT;
		rawExponent++;
	}
	if (rawExponent >= (int)FL_FLOAT_STRING_RAW_EXPONENT_SPECIAL)
	{
		return FL_FLOAT_STRING_INFINITY_BITS;
	}
	assert((binarySignificand & FL_FLOAT_STRING_IMPLICIT_BIT) != 0 && binarySignificand < ((uint64_t)FL_FLOAT_STRING_IMPLICIT_BIT << 1));
	return ((uint32_t)rawExponent << FL_FLOAT_STRING_SIGNIFICAND_BIT_COUNT) | ((uint32_t)binarySignificand & FL_FLOAT_STRING_RAW_SIGNIFICAND_MASK);
}

// Writes the decimal digits of the number as ASCII characters, the most
// significant digit first and without leading zeros. Returns the number of
// digits written, which is zero when the number is zero.
static size_t FlFloatStringBigDecimalToDigits(_In_ const FlFloatStringBigDecimal* number, _Out_writes_to_(FL_FLOAT_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT, return) char* digits)
{
	assert(number->limbCount <= FL_FLOAT_STRING_BIG_DECIMAL_LIMB_COUNT);
	size_t digitCount = 0;
	for (size_t i = number->limbCount; i > 0; i--)
	{
		uint32_t remainder = number->limbs[i - 1];
		for (uint32_t divisor = FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE / FL_FLOAT_STRING_DECIMAL_BASE; divisor != 0; divisor /= FL_FLOAT_STRING_DECIMAL_BASE)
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

// Compares the exact value of a scanned number that has more digits than its
// significand holds with the midpoint of two adjacent floats: the float with
// the given bits, which must be finite and not negative, and the next float
// above it, which may be infinity as the float that would follow the largest
// finite float. Returns a negative value when the number is less than the
// midpoint, zero when it is equal to the midpoint and a positive value when
// it is greater than the midpoint.
static int FlFloatStringCompareToMidpoint(_In_ const FlFloatStringDecimalNumber* number, uint32_t lowerBits)
{
	assert(number->hasMoreDigits && lowerBits < FL_FLOAT_STRING_INFINITY_BITS);

	// The lower float is binarySignificand * 2^binaryExponent and the midpoint
	// is (2 * binarySignificand + 1) * 2^(binaryExponent - 1).
	uint32_t lowerRawExponent = lowerBits >> FL_FLOAT_STRING_SIGNIFICAND_BIT_COUNT;
	uint32_t binarySignificand = lowerBits & FL_FLOAT_STRING_RAW_SIGNIFICAND_MASK;
	int binaryExponent = FL_FLOAT_STRING_RAW_EXPONENT_SUBNORMAL - FL_FLOAT_STRING_EXPONENT_OFFSET;
	if (lowerRawExponent != 0)
	{
		binarySignificand |= FL_FLOAT_STRING_IMPLICIT_BIT;
		binaryExponent = (int)lowerRawExponent - FL_FLOAT_STRING_EXPONENT_OFFSET;
	}
	int midpointBinaryExponent = binaryExponent - 1;

	// The midpoint as an integer times a power of ten.
	FlFloatStringBigDecimal midpoint;
	int midpointDecimalExponent = FlFloatStringBinaryToBigDecimal((binarySignificand << 1) + 1, midpointBinaryExponent, &midpoint);
	char midpointDigits[FL_FLOAT_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT];
	size_t midpointDigitCount = FlFloatStringBigDecimalToDigits(&midpoint, midpointDigits);
	assert(midpointDigitCount != 0 && midpointDigitCount <= FL_FLOAT_STRING_MIDPOINT_MAX_DIGIT_COUNT);

	// Both values are written as a fraction 0.d1 d2 d3 ... with a nonzero
	// first digit times a power of ten. The one with the greater power of ten
	// is the greater value. The significand of the number holds its first
	// FL_FLOAT_STRING_EXACT_DIGIT_COUNT significant digits.
	int64_t numberMagnitude = number->exponent + FL_FLOAT_STRING_EXACT_DIGIT_COUNT;
	int64_t midpointMagnitude = (int64_t)midpointDigitCount + midpointDecimalExponent;
	if (numberMagnitude != midpointMagnitude)
	{
		return (numberMagnitude < midpointMagnitude) ? -1 : 1;
	}

	// The digits are compared from the most significant one. The shorter of
	// the two digit sequences is continued with zeros.
	size_t significantDigitCount = number->integerDigitCount + number->fractionDigitCount - number->significantDigitIndex;
	size_t comparedDigitCount = (significantDigitCount > midpointDigitCount) ? significantDigitCount : midpointDigitCount;
	for (size_t i = 0; i < comparedDigitCount; i++)
	{
		char numberDigit = (i < significantDigitCount) ? FlFloatStringGetDigit(number, number->significantDigitIndex + i) : '0';
		char midpointDigit = (i < midpointDigitCount) ? midpointDigits[i] : '0';
		if (numberDigit != midpointDigit)
		{
			return (numberDigit < midpointDigit) ? -1 : 1;
		}
	}
	return 0;
}

// Returns the bits of the float that is nearest to the value of the scanned
// number, with a tie rounded to the float with the even significand. The
// sign bit of the result is zero.
static uint32_t FlFloatStringDecimalNumberToFloatBits(_In_ const FlFloatStringDecimalNumber* number)
{
	uint32_t lowerBits = FlFloatStringDecimalToFloatBits(number->significand, number->exponent);
	if (!number->hasMoreDigits)
	{
		return lowerBits;
	}

	// The value is between the significand and the significand plus one
	// times the power of ten. The conversion is monotonic, so when both ends
	// of the interval round to the same float, the value does too.
	assert(number->significand >= FL_FLOAT_STRING_MIN_EXACT_DIGIT_INTEGER && number->significand < UINT64_MAX);
	uint32_t upperBits = FlFloatStringDecimalToFloatBits(number->significand + 1, number->exponent);
	if (lowerBits == upperBits)
	{
		return lowerBits;
	}

	// The interval is much narrower than the distance between two floats, so
	// it contains only one midpoint of adjacent floats and the two results
	// are those floats. Their bits are consecutive integers, also when the
	// upper one is infinity. The value is rounded by comparing it with the
	// midpoint, and a value equal to the midpoint is rounded to the float
	// whose significand is even.
	assert(upperBits == lowerBits + 1);
	int comparison = FlFloatStringCompareToMidpoint(number, lowerBits);
	if (comparison > 0 || (comparison == 0 && (lowerBits & 1) != 0))
	{
		return upperBits;
	}
	return lowerBits;
}

float FlStringToFloat(_In_ size_t length, _In_reads_(length) const char* string)
{
	uint32_t bits = FL_FLOAT_STRING_QUIET_NAN_BITS;
	if (length != 0)
	{
		assert(string != NULL);
		uint32_t signBit = 0;
		size_t signLength = 0;
		if (string[0] == '-')
		{
			signBit = FL_FLOAT_STRING_SIGN_BIT;
			signLength = 1;
		}
		else if (string[0] == '+')
		{
			signLength = 1;
		}
		size_t magnitudeLength = length - signLength;
		const char* magnitude = string + signLength;
		FlFloatStringDecimalNumber number;
		if (FlFloatStringScanDecimalNumber(magnitudeLength, magnitude, &number))
		{
			bits = signBit | FlFloatStringDecimalNumberToFloatBits(&number);
		}
		else if (FlFloatStringIsInfinityText(magnitudeLength, magnitude))
		{
			bits = signBit | FL_FLOAT_STRING_INFINITY_BITS;
		}
	}
	float value;
	memcpy(&value, &bits, sizeof(value));
	return value;
}

#ifdef FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT

/*
	Double precision floating-point number string conversion.

	This part of the file is compiled only when
	FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT is defined. It implements
	FlDoubleToString and FlStringToDouble with the same algorithms as the float
	conversion above, with the constants, the tables of powers of ten and the
	big number size of the 64-bit IEEE 754 format. The parts that do not depend
	on the format are shared with the float conversion: the 64-bit
	multiplication and bit scan primitives, the conversion of eight digits to
	characters, the format-independent constants and the whole scanning of a
	decimal string.

	Description:

		A double is converted to a string in four steps, all of them in
		integer arithmetic, so that the result does not depend on the
		floating-point environment.

			The bits are decoded to an integer significand m and a binary
			exponent e, so that the value of the double is v = m * 2^e. NaN,
			the infinities and the zeros are written directly. The decimal
			numbers that convert back to the double are those in its rounding
			interval, which reaches halfway to each neighbouring double. The
			neighbours are at the same distance (the regular case), except for
			a power of two above the smallest normal double, whose lower
			neighbour is at half the distance of the upper one (the irregular
			case). The smallest normal double is handled as irregular too,
			which does not change its result.

			The shortest decimal in the rounding interval, the one closest to
			v when there are several, is found with the Zmij algorithm. The
			decimal exponent k = floor(log10(w)), where w is the width of the
			interval (2^e, or 3/4 * 2^e in the irregular case), is computed
			with an integer multiplication and a shift. Multiplying v by
			10^(-k-1), approximated with 128 bits from a table, gives v in
			units of 10^(k+1) as a fixed-point number with 64 fractional bits.
			In this scale the interval is narrower than one, so it contains at
			most one integer, and at least one tenth wide, so it contains a
			number with one decimal place. When the integral part or the
			integral part plus one is in the interval, it is the result.
			Otherwise the result has one more digit: the fractional part
			rounded to the nearest tenth, but in the irregular case not below
			the lower end of the interval. For a normal double the integral
			part has 15 or 16 digits, so the result has at most 17.

			When the precision is less than 17, the exact value of the double
			is rounded to that many significant digits. This is done by
			rounding the shortest decimal, which gives the same digits except
			when the shortest decimal is exactly halfway between the two
			nearest numbers with that many digits. Only then is the exact value
			computed, with a small fixed-size big number, and compared with the
			shortest decimal to decide the direction. An exact tie is rounded
			to the even digit.

			The digits are converted to characters in two 64-bit integers of
			eight digits each, with multiplications and shifts that split them
			into lanes of four, two and one digit, and a seventeenth character.
			The last digit of each integer is in its most significant byte, so
			the number of trailing zero digits is found by counting the leading
			zero bits. Fixed notation is used when the decimal exponent of the
			first digit is from -4 to 15, and scientific notation otherwise.
			The characters are written with fixed-size stores, none of which
			reaches beyond FL_DOUBLE_STRING_MAX_LENGTH characters, and the
			trailing zeros are left beyond the returned length.

		A string is converted to a double in three steps, all of them in
		integer arithmetic, so that the result does not depend on the
		floating-point environment. The result is the double nearest to the
		exact value of the string, however many digits it has, and a tie is
		rounded to the double with the even significand.

			After an optional sign, the string is scanned into a decimal
			significand w and a decimal exponent q, so that its value is
			w * 10^q, by the same function as in the string to float
			conversion (FlFloatStringScanDecimalNumber).

			w * 10^q is converted with the Eisel-Lemire algorithm
			(FlDoubleStringDecimalToDoubleBits). w is shifted left until its
			most significant bit is set and multiplied by the upper 64 bits
			of the 128-bit significand of 10^q. The most significant set bit
			of the product is one of its two top bits. The 53 bits from it on
			are the binary significand with the implicit bit, and the next
			bit decides the rounding. The lower 64 bits of the power could
			only add a carry, which reaches these bits only through a run of
			ones below them, so only then is the product refined with them.
			Mushtak and Lemire proved that the bits are then always right for
			every 64-bit w, so no slower fallback is needed. The binary
			exponent is floor(log2(10^q)), computed with a multiplication and
			a shift, plus the normalization shifts. The significand is
			rounded by adding the rounding bit, after shifting it to the
			position of a subnormal significand when the value is below the
			smallest normal double. An exact tie, possible only for q from -4
			to 23, shows as zeros in all the bits below the rounding bit and
			is rounded to the even significand. A zero w and the values
			beyond the range of the table give zero or infinity directly.

			With more than 19 significant digits, both w * 10^q and
			(w + 1) * 10^q are converted
			(FlDoubleStringDecimalNumberToDoubleBits). Rounding is monotonic,
			so when they give the same double, which is almost always the
			case, the value between them gives it too. Otherwise they give two
			adjacent doubles, and the value is compared with their midpoint
			(FlDoubleStringCompareToMidpoint). The midpoint
			(2m + 1) * 2^(e - 1), where m * 2^e is the lower double, is
			converted exactly to a decimal of at most 768 digits with the
			small fixed-size big number, and its digits are compared with the
			digits of the string. A value above the midpoint gives the upper
			double, below it the lower double and equal to it the one with
			the even significand.
*/

// Layout of the 64-bit IEEE 754 binary floating-point number.
#define FL_DOUBLE_STRING_SIGN_SHIFT 63
#define FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT 52
#define FL_DOUBLE_STRING_RAW_EXPONENT_MASK 0x7FFu
#define FL_DOUBLE_STRING_RAW_SIGNIFICAND_MASK 0x000FFFFFFFFFFFFFull
#define FL_DOUBLE_STRING_IMPLICIT_BIT 0x0010000000000000ull
// The raw exponent of infinities and NaNs.
#define FL_DOUBLE_STRING_RAW_EXPONENT_SPECIAL 0x7FFu
// The raw exponent that subnormal numbers are converted with.
#define FL_DOUBLE_STRING_RAW_EXPONENT_SUBNORMAL 1
// Exponent bias (1023) plus the number of significand bits (52). The value of
// a double is binarySignificand * 2^(rawExponent - FL_DOUBLE_STRING_EXPONENT_OFFSET).
#define FL_DOUBLE_STRING_EXPONENT_OFFSET 1075
#define FL_DOUBLE_STRING_MIN_BINARY_EXPONENT (-1074)
#define FL_DOUBLE_STRING_MAX_BINARY_EXPONENT 971

// floor(log10(2^binaryExponent)) and, for doubles whose lower neighbour is
// closer than the upper one, floor(log10(3/4 * 2^binaryExponent)) are computed
// with FL_FLOAT_STRING_LOG10_2_MULTIPLIER, FL_FLOAT_STRING_LOG10_2_SHIFT and
// FL_FLOAT_STRING_LOG10_3_OVER_4_CORRECTION. Both are exact for every binary
// exponent of a double.
// Added before the shift and subtracted after it, so that a negative value is never shifted.
#define FL_DOUBLE_STRING_DECIMAL_EXPONENT_BIAS 324
#define FL_DOUBLE_STRING_MIN_DECIMAL_EXPONENT (-324)
#define FL_DOUBLE_STRING_MAX_DECIMAL_EXPONENT 292

// floor(log2(10^exponent)) is computed with FL_FLOAT_STRING_LOG2_10_MULTIPLIER
// and FL_FLOAT_STRING_LOG2_10_SHIFT. This is exact for all exponents in the
// range of the table of powers of ten.
// Added before the shift and subtracted after it, so that a negative value is never shifted.
#define FL_DOUBLE_STRING_POWER_EXPONENT_BIAS 974

// The range of the table of powers of ten.
#define FL_DOUBLE_STRING_MIN_POWER_OF_TEN (-293)
#define FL_DOUBLE_STRING_MAX_POWER_OF_TEN 323
#define FL_DOUBLE_STRING_POWER_OF_TEN_COUNT 617

// Number of bits of the 128-bit product above the 64 fractional bits that
// are not part of the integral part, for doubles that have equally distant
// neighbours (the regular case). The binary significand is shifted to the
// left by an amount in the range below, which keeps it within 64 bits.
#define FL_DOUBLE_STRING_REGULAR_EXTRA_SHIFT 9
#define FL_DOUBLE_STRING_REGULAR_MIN_SHIFT 6
#define FL_DOUBLE_STRING_REGULAR_MAX_SHIFT 9
// The range of the exponent shift for doubles whose lower neighbour is closer
// than the upper one (the irregular case).
#define FL_DOUBLE_STRING_IRREGULAR_MIN_SHIFT (-2)
#define FL_DOUBLE_STRING_IRREGULAR_MAX_SHIFT 1
// The integral part of the value in the irregular case is half of the
// distance to the upper neighbour shifted to the right by this amount.
#define FL_DOUBLE_STRING_IRREGULAR_INTEGRAL_SHIFT (FL_FLOAT_STRING_UINT64_BIT_COUNT - 1 - FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT)

// The extra digit is (fractional * 10 + bias) >> 64, which rounds the
// fractional part to the nearest digit. The bias is slightly less than one
// half, which rounds the tie at 2.5 down to the even digit, except for a
// fractional part in the range (1/4, 3/4], where it is slightly more than one
// half, which rounds the tie at 7.5 up to the even digit. These are the only
// fractional parts that can be exactly halfway between two digits.
#define FL_DOUBLE_STRING_DIGIT_ROUNDING_BIAS 0x7FFFFFFFFFFFFFFFull
#define FL_DOUBLE_STRING_MIDDLE_DIGIT_ROUNDING_BIAS 0x8000000000000007ull
#define FL_DOUBLE_STRING_MIDDLE_FRACTION_LOWER_LIMIT 0x4000000000000000ull
#define FL_DOUBLE_STRING_MIDDLE_FRACTION_UPPER_LIMIT 0xC000000000000000ull

// Powers of ten from 10^1 to 10^17.
#define FL_DOUBLE_STRING_POWER_OF_TEN_1 10ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_2 100ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_3 1000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_4 10000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_5 100000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_6 1000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_7 10000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_8 100000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_9 1000000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_10 10000000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_11 100000000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_12 1000000000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_13 10000000000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_14 100000000000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_15 1000000000000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_16 10000000000000000ull
#define FL_DOUBLE_STRING_POWER_OF_TEN_17 100000000000000000ull

// The decimal exponent of the first digit of a 16 digit significand relative
// to the decimal exponent of the shortest decimal.
#define FL_DOUBLE_STRING_FIRST_DIGIT_EXPONENT_OFFSET 15
// Upper limit for the number of times the significand of a subnormal number
// is multiplied by ten to make it 16 digits long.
#define FL_DOUBLE_STRING_SUBNORMAL_SCALING_LIMIT 16

#define FL_DOUBLE_STRING_SIXTEEN_DIGIT_COUNT 16
#define FL_DOUBLE_STRING_MAX_DIGIT_COUNT 17
// The smallest valid value of the precision parameter of FlDoubleToString.
#define FL_DOUBLE_STRING_MIN_PRECISION 1
// Values with the decimal exponent of the first digit in this range are written in fixed notation.
#define FL_DOUBLE_STRING_MIN_FIXED_EXPONENT (-4)
#define FL_DOUBLE_STRING_MAX_FIXED_EXPONENT 15
// The magnitude of the decimal exponent from which three exponent digits are written.
#define FL_DOUBLE_STRING_THREE_DIGIT_EXPONENT 100
// Length of the longest exponent part of scientific notation, for example
// "e+308": the character 'e' and the sign, followed by two or three digits.
#define FL_DOUBLE_STRING_MAX_EXPONENT_TEXT_LENGTH 5
#define FL_DOUBLE_STRING_EXPONENT_PREFIX_LENGTH 2
#define FL_DOUBLE_STRING_MIN_EXPONENT_DIGIT_COUNT 2
#define FL_DOUBLE_STRING_MAX_EXPONENT_DIGIT_COUNT 3

FL_FLOAT_STRING_STATIC_ASSERT(sizeof(double) == sizeof(uint64_t), FlDoubleStringAssertDoubleIs64Bits);
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_MAX_POWER_OF_TEN - FL_DOUBLE_STRING_MIN_POWER_OF_TEN + 1 == FL_DOUBLE_STRING_POWER_OF_TEN_COUNT, FlDoubleStringAssertPowerOfTenCount);
FL_FLOAT_STRING_STATIC_ASSERT(-FL_DOUBLE_STRING_MAX_DECIMAL_EXPONENT - 1 == FL_DOUBLE_STRING_MIN_POWER_OF_TEN, FlDoubleStringAssertMinPowerOfTen);
FL_FLOAT_STRING_STATIC_ASSERT(-FL_DOUBLE_STRING_MIN_DECIMAL_EXPONENT - 1 == FL_DOUBLE_STRING_MAX_POWER_OF_TEN, FlDoubleStringAssertMaxPowerOfTen);
FL_FLOAT_STRING_STATIC_ASSERT(-FL_DOUBLE_STRING_MIN_DECIMAL_EXPONENT == FL_DOUBLE_STRING_DECIMAL_EXPONENT_BIAS, FlDoubleStringAssertDecimalExponentBias);
// The biased logarithms must not be negative and must not overflow a 32-bit integer.
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_MIN_BINARY_EXPONENT * FL_FLOAT_STRING_LOG10_2_MULTIPLIER - FL_FLOAT_STRING_LOG10_3_OVER_4_CORRECTION + (FL_DOUBLE_STRING_DECIMAL_EXPONENT_BIAS << FL_FLOAT_STRING_LOG10_2_SHIFT) >= 0, FlDoubleStringAssertDecimalLogarithmBias);
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_MAX_BINARY_EXPONENT * FL_FLOAT_STRING_LOG10_2_MULTIPLIER + (FL_DOUBLE_STRING_DECIMAL_EXPONENT_BIAS << FL_FLOAT_STRING_LOG10_2_SHIFT) <= INT32_MAX, FlDoubleStringAssertDecimalLogarithmRange);
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_MIN_POWER_OF_TEN * FL_FLOAT_STRING_LOG2_10_MULTIPLIER + (FL_DOUBLE_STRING_POWER_EXPONENT_BIAS << FL_FLOAT_STRING_LOG2_10_SHIFT) >= 0, FlDoubleStringAssertBinaryLogarithmBias);
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_MAX_POWER_OF_TEN * FL_FLOAT_STRING_LOG2_10_MULTIPLIER + (FL_DOUBLE_STRING_POWER_EXPONENT_BIAS << FL_FLOAT_STRING_LOG2_10_SHIFT) <= INT32_MAX, FlDoubleStringAssertBinaryLogarithmRange);
// The longest string in scientific notation is a sign, 17 digits, a decimal
// point and an exponent part of five characters. The digits are written with
// two eight character stores and one character store after the first digit.
FL_FLOAT_STRING_STATIC_ASSERT(1 + FL_DOUBLE_STRING_MAX_DIGIT_COUNT + 1 + FL_DOUBLE_STRING_MAX_EXPONENT_TEXT_LENGTH == FL_DOUBLE_STRING_MAX_LENGTH, FlDoubleStringAssertMaxScientificLength);
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_EXPONENT_PREFIX_LENGTH + FL_DOUBLE_STRING_MAX_EXPONENT_DIGIT_COUNT == FL_DOUBLE_STRING_MAX_EXPONENT_TEXT_LENGTH, FlDoubleStringAssertExponentTextLength);
// The longest string in fixed notation with a zero before the decimal point is
// a sign, "0.000" and 17 digits, which are written after an eight character
// prefix store.
FL_FLOAT_STRING_STATIC_ASSERT(1 + (1 - FL_DOUBLE_STRING_MIN_FIXED_EXPONENT) + FL_DOUBLE_STRING_MAX_DIGIT_COUNT <= FL_DOUBLE_STRING_MAX_LENGTH, FlDoubleStringAssertMaxFixedFractionLength);
FL_FLOAT_STRING_STATIC_ASSERT(1 + FL_FLOAT_STRING_EIGHT_DIGIT_COUNT <= FL_DOUBLE_STRING_MAX_LENGTH, FlDoubleStringAssertZeroPointPrefixStore);
// In fixed notation with digits before the decimal point, the 17 digits are
// written after a sign and one character, and the integer part has at most 16 digits.
FL_FLOAT_STRING_STATIC_ASSERT(1 + 1 + FL_DOUBLE_STRING_MAX_DIGIT_COUNT <= FL_DOUBLE_STRING_MAX_LENGTH, FlDoubleStringAssertMaxFixedIntegerLength);
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_MAX_FIXED_EXPONENT + 1 <= FL_DOUBLE_STRING_SIXTEEN_DIGIT_COUNT, FlDoubleStringAssertFixedIntegerDigits);
// A precision that does not limit the number of digits is one that is not less than the largest number of digits.
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_UNLIMITED_PRECISION == FL_DOUBLE_STRING_MAX_DIGIT_COUNT, FlDoubleStringAssertUnlimitedPrecision);

// A 128-bit unsigned integer.
typedef struct
{
	uint64_t high;
	uint64_t low;
} FlDoubleStringUnsigned128;

// The shortest decimal representation of a double. The value is
// (significand * 10 + lastDigit) * 10^exponent. The last digit is zero when
// the significand alone is the shortest representation.
typedef struct
{
	uint64_t significand;
	int exponent;
	uint32_t lastDigit;
} FlDoubleStringDecimal;

// Powers of ten from 10^-293 to 10^323. These are the powers needed for
// converting doubles: the power used is 10^(-decimalExponent - 1), where the
// decimal exponent is from -324 to 292.
static const FlFloatStringPowerOfTen FlDoubleStringPowersOfTen[FL_DOUBLE_STRING_POWER_OF_TEN_COUNT] = {
	{ 0xCC5FC196FEFD7D0Cull, 0x1E53ED49A96272C8ull }, // 10^-293
	{ 0xFF77B1FCBEBCDC4Full, 0x25E8E89C13BB0F7Aull }, // 10^-292
	{ 0x9FAACF3DF73609B1ull, 0x77B191618C54E9ACull }, // 10^-291
	{ 0xC795830D75038C1Dull, 0xD59DF5B9EF6A2417ull }, // 10^-290
	{ 0xF97AE3D0D2446F25ull, 0x4B0573286B44AD1Dull }, // 10^-289
	{ 0x9BECCE62836AC577ull, 0x4EE367F9430AEC32ull }, // 10^-288
	{ 0xC2E801FB244576D5ull, 0x229C41F793CDA73Full }, // 10^-287
	{ 0xF3A20279ED56D48Aull, 0x6B43527578C1110Full }, // 10^-286
	{ 0x9845418C345644D6ull, 0x830A13896B78AAA9ull }, // 10^-285
	{ 0xBE5691EF416BD60Cull, 0x23CC986BC656D553ull }, // 10^-284
	{ 0xEDEC366B11C6CB8Full, 0x2CBFBE86B7EC8AA8ull }, // 10^-283
	{ 0x94B3A202EB1C3F39ull, 0x7BF7D71432F3D6A9ull }, // 10^-282
	{ 0xB9E08A83A5E34F07ull, 0xDAF5CCD93FB0CC53ull }, // 10^-281
	{ 0xE858AD248F5C22C9ull, 0xD1B3400F8F9CFF68ull }, // 10^-280
	{ 0x91376C36D99995BEull, 0x23100809B9C21FA1ull }, // 10^-279
	{ 0xB58547448FFFFB2Dull, 0xABD40A0C2832A78Aull }, // 10^-278
	{ 0xE2E69915B3FFF9F9ull, 0x16C90C8F323F516Cull }, // 10^-277
	{ 0x8DD01FAD907FFC3Bull, 0xAE3DA7D97F6792E3ull }, // 10^-276
	{ 0xB1442798F49FFB4Aull, 0x99CD11CFDF41779Cull }, // 10^-275
	{ 0xDD95317F31C7FA1Dull, 0x40405643D711D583ull }, // 10^-274
	{ 0x8A7D3EEF7F1CFC52ull, 0x482835EA666B2572ull }, // 10^-273
	{ 0xAD1C8EAB5EE43B66ull, 0xDA3243650005EECFull }, // 10^-272
	{ 0xD863B256369D4A40ull, 0x90BED43E40076A82ull }, // 10^-271
	{ 0x873E4F75E2224E68ull, 0x5A7744A6E804A291ull }, // 10^-270
	{ 0xA90DE3535AAAE202ull, 0x711515D0A205CB36ull }, // 10^-269
	{ 0xD3515C2831559A83ull, 0x0D5A5B44CA873E03ull }, // 10^-268
	{ 0x8412D9991ED58091ull, 0xE858790AFE9486C2ull }, // 10^-267
	{ 0xA5178FFF668AE0B6ull, 0x626E974DBE39A872ull }, // 10^-266
	{ 0xCE5D73FF402D98E3ull, 0xFB0A3D212DC8128Full }, // 10^-265
	{ 0x80FA687F881C7F8Eull, 0x7CE66634BC9D0B99ull }, // 10^-264
	{ 0xA139029F6A239F72ull, 0x1C1FFFC1EBC44E80ull }, // 10^-263
	{ 0xC987434744AC874Eull, 0xA327FFB266B56220ull }, // 10^-262
	{ 0xFBE9141915D7A922ull, 0x4BF1FF9F0062BAA8ull }, // 10^-261
	{ 0x9D71AC8FADA6C9B5ull, 0x6F773FC3603DB4A9ull }, // 10^-260
	{ 0xC4CE17B399107C22ull, 0xCB550FB4384D21D3ull }, // 10^-259
	{ 0xF6019DA07F549B2Bull, 0x7E2A53A146606A48ull }, // 10^-258
	{ 0x99C102844F94E0FBull, 0x2EDA7444CBFC426Dull }, // 10^-257
	{ 0xC0314325637A1939ull, 0xFA911155FEFB5308ull }, // 10^-256
	{ 0xF03D93EEBC589F88ull, 0x793555AB7EBA27CAull }, // 10^-255
	{ 0x96267C7535B763B5ull, 0x4BC1558B2F3458DEull }, // 10^-254
	{ 0xBBB01B9283253CA2ull, 0x9EB1AAEDFB016F16ull }, // 10^-253
	{ 0xEA9C227723EE8BCBull, 0x465E15A979C1CADCull }, // 10^-252
	{ 0x92A1958A7675175Full, 0x0BFACD89EC191EC9ull }, // 10^-251
	{ 0xB749FAED14125D36ull, 0xCEF980EC671F667Bull }, // 10^-250
	{ 0xE51C79A85916F484ull, 0x82B7E12780E7401Aull }, // 10^-249
	{ 0x8F31CC0937AE58D2ull, 0xD1B2ECB8B0908810ull }, // 10^-248
	{ 0xB2FE3F0B8599EF07ull, 0x861FA7E6DCB4AA15ull }, // 10^-247
	{ 0xDFBDCECE67006AC9ull, 0x67A791E093E1D49Aull }, // 10^-246
	{ 0x8BD6A141006042BDull, 0xE0C8BB2C5C6D24E0ull }, // 10^-245
	{ 0xAECC49914078536Dull, 0x58FAE9F773886E18ull }, // 10^-244
	{ 0xDA7F5BF590966848ull, 0xAF39A475506A899Eull }, // 10^-243
	{ 0x888F99797A5E012Dull, 0x6D8406C952429603ull }, // 10^-242
	{ 0xAAB37FD7D8F58178ull, 0xC8E5087BA6D33B83ull }, // 10^-241
	{ 0xD5605FCDCF32E1D6ull, 0xFB1E4A9A90880A64ull }, // 10^-240
	{ 0x855C3BE0A17FCD26ull, 0x5CF2EEA09A55067Full }, // 10^-239
	{ 0xA6B34AD8C9DFC06Full, 0xF42FAA48C0EA481Eull }, // 10^-238
	{ 0xD0601D8EFC57B08Bull, 0xF13B94DAF124DA26ull }, // 10^-237
	{ 0x823C12795DB6CE57ull, 0x76C53D08D6B70858ull }, // 10^-236
	{ 0xA2CB1717B52481EDull, 0x54768C4B0C64CA6Eull }, // 10^-235
	{ 0xCB7DDCDDA26DA268ull, 0xA9942F5DCF7DFD09ull }, // 10^-234
	{ 0xFE5D54150B090B02ull, 0xD3F93B35435D7C4Cull }, // 10^-233
	{ 0x9EFA548D26E5A6E1ull, 0xC47BC5014A1A6DAFull }, // 10^-232
	{ 0xC6B8E9B0709F109Aull, 0x359AB6419CA1091Bull }, // 10^-231
	{ 0xF867241C8CC6D4C0ull, 0xC30163D203C94B62ull }, // 10^-230
	{ 0x9B407691D7FC44F8ull, 0x79E0DE63425DCF1Dull }, // 10^-229
	{ 0xC21094364DFB5636ull, 0x985915FC12F542E4ull }, // 10^-228
	{ 0xF294B943E17A2BC4ull, 0x3E6F5B7B17B2939Dull }, // 10^-227
	{ 0x979CF3CA6CEC5B5Aull, 0xA705992CEECF9C42ull }, // 10^-226
	{ 0xBD8430BD08277231ull, 0x50C6FF782A838353ull }, // 10^-225
	{ 0xECE53CEC4A314EBDull, 0xA4F8BF5635246428ull }, // 10^-224
	{ 0x940F4613AE5ED136ull, 0x871B7795E136BE99ull }, // 10^-223
	{ 0xB913179899F68584ull, 0x28E2557B59846E3Full }, // 10^-222
	{ 0xE757DD7EC07426E5ull, 0x331AEADA2FE589CFull }, // 10^-221
	{ 0x9096EA6F3848984Full, 0x3FF0D2C85DEF7621ull }, // 10^-220
	{ 0xB4BCA50B065ABE63ull, 0x0FED077A756B53A9ull }, // 10^-219
	{ 0xE1EBCE4DC7F16DFBull, 0xD3E8495912C62894ull }, // 10^-218
	{ 0x8D3360F09CF6E4BDull, 0x64712DD7ABBBD95Cull }, // 10^-217
	{ 0xB080392CC4349DECull, 0xBD8D794D96AACFB3ull }, // 10^-216
	{ 0xDCA04777F541C567ull, 0xECF0D7A0FC5583A0ull }, // 10^-215
	{ 0x89E42CAAF9491B60ull, 0xF41686C49DB57244ull }, // 10^-214
	{ 0xAC5D37D5B79B6239ull, 0x311C2875C522CED5ull }, // 10^-213
	{ 0xD77485CB25823AC7ull, 0x7D633293366B828Bull }, // 10^-212
	{ 0x86A8D39EF77164BCull, 0xAE5DFF9C02033197ull }, // 10^-211
	{ 0xA8530886B54DBDEBull, 0xD9F57F830283FDFCull }, // 10^-210
	{ 0xD267CAA862A12D66ull, 0xD072DF63C324FD7Bull }, // 10^-209
	{ 0x8380DEA93DA4BC60ull, 0x4247CB9E59F71E6Dull }, // 10^-208
	{ 0xA46116538D0DEB78ull, 0x52D9BE85F074E608ull }, // 10^-207
	{ 0xCD795BE870516656ull, 0x67902E276C921F8Bull }, // 10^-206
	{ 0x806BD9714632DFF6ull, 0x00BA1CD8A3DB53B6ull }, // 10^-205
	{ 0xA086CFCD97BF97F3ull, 0x80E8A40ECCD228A4ull }, // 10^-204
	{ 0xC8A883C0FDAF7DF0ull, 0x6122CD128006B2CDull }, // 10^-203
	{ 0xFAD2A4B13D1B5D6Cull, 0x796B805720085F81ull }, // 10^-202
	{ 0x9CC3A6EEC6311A63ull, 0xCBE3303674053BB0ull }, // 10^-201
	{ 0xC3F490AA77BD60FCull, 0xBEDBFC4411068A9Cull }, // 10^-200
	{ 0xF4F1B4D515ACB93Bull, 0xEE92FB5515482D44ull }, // 10^-199
	{ 0x991711052D8BF3C5ull, 0x751BDD152D4D1C4Aull }, // 10^-198
	{ 0xBF5CD54678EEF0B6ull, 0xD262D45A78A0635Dull }, // 10^-197
	{ 0xEF340A98172AACE4ull, 0x86FB897116C87C34ull }, // 10^-196
	{ 0x9580869F0E7AAC0Eull, 0xD45D35E6AE3D4DA0ull }, // 10^-195
	{ 0xBAE0A846D2195712ull, 0x8974836059CCA109ull }, // 10^-194
	{ 0xE998D258869FACD7ull, 0x2BD1A438703FC94Bull }, // 10^-193
	{ 0x91FF83775423CC06ull, 0x7B6306A34627DDCFull }, // 10^-192
	{ 0xB67F6455292CBF08ull, 0x1A3BC84C17B1D542ull }, // 10^-191
	{ 0xE41F3D6A7377EECAull, 0x20CABA5F1D9E4A93ull }, // 10^-190
	{ 0x8E938662882AF53Eull, 0x547EB47B7282EE9Cull }, // 10^-189
	{ 0xB23867FB2A35B28Dull, 0xE99E619A4F23AA43ull }, // 10^-188
	{ 0xDEC681F9F4C31F31ull, 0x6405FA00E2EC94D4ull }, // 10^-187
	{ 0x8B3C113C38F9F37Eull, 0xDE83BC408DD3DD04ull }, // 10^-186
	{ 0xAE0B158B4738705Eull, 0x9624AB50B148D445ull }, // 10^-185
	{ 0xD98DDAEE19068C76ull, 0x3BADD624DD9B0957ull }, // 10^-184
	{ 0x87F8A8D4CFA417C9ull, 0xE54CA5D70A80E5D6ull }, // 10^-183
	{ 0xA9F6D30A038D1DBCull, 0x5E9FCF4CCD211F4Cull }, // 10^-182
	{ 0xD47487CC8470652Bull, 0x7647C3200069671Full }, // 10^-181
	{ 0x84C8D4DFD2C63F3Bull, 0x29ECD9F40041E073ull }, // 10^-180
	{ 0xA5FB0A17C777CF09ull, 0xF468107100525890ull }, // 10^-179
	{ 0xCF79CC9DB955C2CCull, 0x7182148D4066EEB4ull }, // 10^-178
	{ 0x81AC1FE293D599BFull, 0xC6F14CD848405530ull }, // 10^-177
	{ 0xA21727DB38CB002Full, 0xB8ADA00E5A506A7Cull }, // 10^-176
	{ 0xCA9CF1D206FDC03Bull, 0xA6D90811F0E4851Cull }, // 10^-175
	{ 0xFD442E4688BD304Aull, 0x908F4A166D1DA663ull }, // 10^-174
	{ 0x9E4A9CEC15763E2Eull, 0x9A598E4E043287FEull }, // 10^-173
	{ 0xC5DD44271AD3CDBAull, 0x40EFF1E1853F29FDull }, // 10^-172
	{ 0xF7549530E188C128ull, 0xD12BEE59E68EF47Cull }, // 10^-171
	{ 0x9A94DD3E8CF578B9ull, 0x82BB74F8301958CEull }, // 10^-170
	{ 0xC13A148E3032D6E7ull, 0xE36A52363C1FAF01ull }, // 10^-169
	{ 0xF18899B1BC3F8CA1ull, 0xDC44E6C3CB279AC1ull }, // 10^-168
	{ 0x96F5600F15A7B7E5ull, 0x29AB103A5EF8C0B9ull }, // 10^-167
	{ 0xBCB2B812DB11A5DEull, 0x7415D448F6B6F0E7ull }, // 10^-166
	{ 0xEBDF661791D60F56ull, 0x111B495B3464AD21ull }, // 10^-165
	{ 0x936B9FCEBB25C995ull, 0xCAB10DD900BEEC34ull }, // 10^-164
	{ 0xB84687C269EF3BFBull, 0x3D5D514F40EEA742ull }, // 10^-163
	{ 0xE65829B3046B0AFAull, 0x0CB4A5A3112A5112ull }, // 10^-162
	{ 0x8FF71A0FE2C2E6DCull, 0x47F0E785EABA72ABull }, // 10^-161
	{ 0xB3F4E093DB73A093ull, 0x59ED216765690F56ull }, // 10^-160
	{ 0xE0F218B8D25088B8ull, 0x306869C13EC3532Cull }, // 10^-159
	{ 0x8C974F7383725573ull, 0x1E414218C73A13FBull }, // 10^-158
	{ 0xAFBD2350644EEACFull, 0xE5D1929EF90898FAull }, // 10^-157
	{ 0xDBAC6C247D62A583ull, 0xDF45F746B74ABF39ull }, // 10^-156
	{ 0x894BC396CE5DA772ull, 0x6B8BBA8C328EB783ull }, // 10^-155
	{ 0xAB9EB47C81F5114Full, 0x066EA92F3F326564ull }, // 10^-154
	{ 0xD686619BA27255A2ull, 0xC80A537B0EFEFEBDull }, // 10^-153
	{ 0x8613FD0145877585ull, 0xBD06742CE95F5F36ull }, // 10^-152
	{ 0xA798FC4196E952E7ull, 0x2C48113823B73704ull }, // 10^-151
	{ 0xD17F3B51FCA3A7A0ull, 0xF75A15862CA504C5ull }, // 10^-150
	{ 0x82EF85133DE648C4ull, 0x9A984D73DBE722FBull }, // 10^-149
	{ 0xA3AB66580D5FDAF5ull, 0xC13E60D0D2E0EBBAull }, // 10^-148
	{ 0xCC963FEE10B7D1B3ull, 0x318DF905079926A8ull }, // 10^-147
	{ 0xFFBBCFE994E5C61Full, 0xFDF17746497F7052ull }, // 10^-146
	{ 0x9FD561F1FD0F9BD3ull, 0xFEB6EA8BEDEFA633ull }, // 10^-145
	{ 0xC7CABA6E7C5382C8ull, 0xFE64A52EE96B8FC0ull }, // 10^-144
	{ 0xF9BD690A1B68637Bull, 0x3DFDCE7AA3C673B0ull }, // 10^-143
	{ 0x9C1661A651213E2Dull, 0x06BEA10CA65C084Eull }, // 10^-142
	{ 0xC31BFA0FE5698DB8ull, 0x486E494FCFF30A62ull }, // 10^-141
	{ 0xF3E2F893DEC3F126ull, 0x5A89DBA3C3EFCCFAull }, // 10^-140
	{ 0x986DDB5C6B3A76B7ull, 0xF89629465A75E01Cull }, // 10^-139
	{ 0xBE89523386091465ull, 0xF6BBB397F1135823ull }, // 10^-138
	{ 0xEE2BA6C0678B597Full, 0x746AA07DED582E2Cull }, // 10^-137
	{ 0x94DB483840B717EFull, 0xA8C2A44EB4571CDCull }, // 10^-136
	{ 0xBA121A4650E4DDEBull, 0x92F34D62616CE413ull }, // 10^-135
	{ 0xE896A0D7E51E1566ull, 0x77B020BAF9C81D17ull }, // 10^-134
	{ 0x915E2486EF32CD60ull, 0x0ACE1474DC1D122Eull }, // 10^-133
	{ 0xB5B5ADA8AAFF80B8ull, 0x0D819992132456BAull }, // 10^-132
	{ 0xE3231912D5BF60E6ull, 0x10E1FFF697ED6C69ull }, // 10^-131
	{ 0x8DF5EFABC5979C8Full, 0xCA8D3FFA1EF463C1ull }, // 10^-130
	{ 0xB1736B96B6FD83B3ull, 0xBD308FF8A6B17CB2ull }, // 10^-129
	{ 0xDDD0467C64BCE4A0ull, 0xAC7CB3F6D05DDBDEull }, // 10^-128
	{ 0x8AA22C0DBEF60EE4ull, 0x6BCDF07A423AA96Bull }, // 10^-127
	{ 0xAD4AB7112EB3929Dull, 0x86C16C98D2C953C6ull }, // 10^-126
	{ 0xD89D64D57A607744ull, 0xE871C7BF077BA8B7ull }, // 10^-125
	{ 0x87625F056C7C4A8Bull, 0x11471CD764AD4972ull }, // 10^-124
	{ 0xA93AF6C6C79B5D2Dull, 0xD598E40D3DD89BCFull }, // 10^-123
	{ 0xD389B47879823479ull, 0x4AFF1D108D4EC2C3ull }, // 10^-122
	{ 0x843610CB4BF160CBull, 0xCEDF722A585139BAull }, // 10^-121
	{ 0xA54394FE1EEDB8FEull, 0xC2974EB4EE658828ull }, // 10^-120
	{ 0xCE947A3DA6A9273Eull, 0x733D226229FEEA32ull }, // 10^-119
	{ 0x811CCC668829B887ull, 0x0806357D5A3F525Full }, // 10^-118
	{ 0xA163FF802A3426A8ull, 0xCA07C2DCB0CF26F7ull }, // 10^-117
	{ 0xC9BCFF6034C13052ull, 0xFC89B393DD02F0B5ull }, // 10^-116
	{ 0xFC2C3F3841F17C67ull, 0xBBAC2078D443ACE2ull }, // 10^-115
	{ 0x9D9BA7832936EDC0ull, 0xD54B944B84AA4C0Dull }, // 10^-114
	{ 0xC5029163F384A931ull, 0x0A9E795E65D4DF11ull }, // 10^-113
	{ 0xF64335BCF065D37Dull, 0x4D4617B5FF4A16D5ull }, // 10^-112
	{ 0x99EA0196163FA42Eull, 0x504BCED1BF8E4E45ull }, // 10^-111
	{ 0xC06481FB9BCF8D39ull, 0xE45EC2862F71E1D6ull }, // 10^-110
	{ 0xF07DA27A82C37088ull, 0x5D767327BB4E5A4Cull }, // 10^-109
	{ 0x964E858C91BA2655ull, 0x3A6A07F8D510F86Full }, // 10^-108
	{ 0xBBE226EFB628AFEAull, 0x890489F70A55368Bull }, // 10^-107
	{ 0xEADAB0ABA3B2DBE5ull, 0x2B45AC74CCEA842Eull }, // 10^-106
	{ 0x92C8AE6B464FC96Full, 0x3B0B8BC90012929Dull }, // 10^-105
	{ 0xB77ADA0617E3BBCBull, 0x09CE6EBB40173744ull }, // 10^-104
	{ 0xE55990879DDCAABDull, 0xCC420A6A101D0515ull }, // 10^-103
	{ 0x8F57FA54C2A9EAB6ull, 0x9FA946824A12232Dull }, // 10^-102
	{ 0xB32DF8E9F3546564ull, 0x47939822DC96ABF9ull }, // 10^-101
	{ 0xDFF9772470297EBDull, 0x59787E2B93BC56F7ull }, // 10^-100
	{ 0x8BFBEA76C619EF36ull, 0x57EB4EDB3C55B65Aull }, // 10^-99
	{ 0xAEFAE51477A06B03ull, 0xEDE622920B6B23F1ull }, // 10^-98
	{ 0xDAB99E59958885C4ull, 0xE95FAB368E45ECEDull }, // 10^-97
	{ 0x88B402F7FD75539Bull, 0x11DBCB0218EBB414ull }, // 10^-96
	{ 0xAAE103B5FCD2A881ull, 0xD652BDC29F26A119ull }, // 10^-95
	{ 0xD59944A37C0752A2ull, 0x4BE76D3346F0495Full }, // 10^-94
	{ 0x857FCAE62D8493A5ull, 0x6F70A4400C562DDBull }, // 10^-93
	{ 0xA6DFBD9FB8E5B88Eull, 0xCB4CCD500F6BB952ull }, // 10^-92
	{ 0xD097AD07A71F26B2ull, 0x7E2000A41346A7A7ull }, // 10^-91
	{ 0x825ECC24C873782Full, 0x8ED400668C0C28C8ull }, // 10^-90
	{ 0xA2F67F2DFA90563Bull, 0x728900802F0F32FAull }, // 10^-89
	{ 0xCBB41EF979346BCAull, 0x4F2B40A03AD2FFB9ull }, // 10^-88
	{ 0xFEA126B7D78186BCull, 0xE2F610C84987BFA8ull }, // 10^-87
	{ 0x9F24B832E6B0F436ull, 0x0DD9CA7D2DF4D7C9ull }, // 10^-86
	{ 0xC6EDE63FA05D3143ull, 0x91503D1C79720DBBull }, // 10^-85
	{ 0xF8A95FCF88747D94ull, 0x75A44C6397CE912Aull }, // 10^-84
	{ 0x9B69DBE1B548CE7Cull, 0xC986AFBE3EE11ABAull }, // 10^-83
	{ 0xC24452DA229B021Bull, 0xFBE85BADCE996168ull }, // 10^-82
	{ 0xF2D56790AB41C2A2ull, 0xFAE27299423FB9C3ull }, // 10^-81
	{ 0x97C560BA6B0919A5ull, 0xDCCD879FC967D41Aull }, // 10^-80
	{ 0xBDB6B8E905CB600Full, 0x5400E987BBC1C920ull }, // 10^-79
	{ 0xED246723473E3813ull, 0x290123E9AAB23B68ull }, // 10^-78
	{ 0x9436C0760C86E30Bull, 0xF9A0B6720AAF6521ull }, // 10^-77
	{ 0xB94470938FA89BCEull, 0xF808E40E8D5B3E69ull }, // 10^-76
	{ 0xE7958CB87392C2C2ull, 0xB60B1D1230B20E04ull }, // 10^-75
	{ 0x90BD77F3483BB9B9ull, 0xB1C6F22B5E6F48C2ull }, // 10^-74
	{ 0xB4ECD5F01A4AA828ull, 0x1E38AEB6360B1AF3ull }, // 10^-73
	{ 0xE2280B6C20DD5232ull, 0x25C6DA63C38DE1B0ull }, // 10^-72
	{ 0x8D590723948A535Full, 0x579C487E5A38AD0Eull }, // 10^-71
	{ 0xB0AF48EC79ACE837ull, 0x2D835A9DF0C6D851ull }, // 10^-70
	{ 0xDCDB1B2798182244ull, 0xF8E431456CF88E65ull }, // 10^-69
	{ 0x8A08F0F8BF0F156Bull, 0x1B8E9ECB641B58FFull }, // 10^-68
	{ 0xAC8B2D36EED2DAC5ull, 0xE272467E3D222F3Full }, // 10^-67
	{ 0xD7ADF884AA879177ull, 0x5B0ED81DCC6ABB0Full }, // 10^-66
	{ 0x86CCBB52EA94BAEAull, 0x98E947129FC2B4E9ull }, // 10^-65
	{ 0xA87FEA27A539E9A5ull, 0x3F2398D747B36224ull }, // 10^-64
	{ 0xD29FE4B18E88640Eull, 0x8EEC7F0D19A03AADull }, // 10^-63
	{ 0x83A3EEEEF9153E89ull, 0x1953CF68300424ACull }, // 10^-62
	{ 0xA48CEAAAB75A8E2Bull, 0x5FA8C3423C052DD7ull }, // 10^-61
	{ 0xCDB02555653131B6ull, 0x3792F412CB06794Dull }, // 10^-60
	{ 0x808E17555F3EBF11ull, 0xE2BBD88BBEE40BD0ull }, // 10^-59
	{ 0xA0B19D2AB70E6ED6ull, 0x5B6ACEAEAE9D0EC4ull }, // 10^-58
	{ 0xC8DE047564D20A8Bull, 0xF245825A5A445275ull }, // 10^-57
	{ 0xFB158592BE068D2Eull, 0xEED6E2F0F0D56712ull }, // 10^-56
	{ 0x9CED737BB6C4183Dull, 0x55464DD69685606Bull }, // 10^-55
	{ 0xC428D05AA4751E4Cull, 0xAA97E14C3C26B886ull }, // 10^-54
	{ 0xF53304714D9265DFull, 0xD53DD99F4B3066A8ull }, // 10^-53
	{ 0x993FE2C6D07B7FABull, 0xE546A8038EFE4029ull }, // 10^-52
	{ 0xBF8FDB78849A5F96ull, 0xDE98520472BDD033ull }, // 10^-51
	{ 0xEF73D256A5C0F77Cull, 0x963E66858F6D4440ull }, // 10^-50
	{ 0x95A8637627989AADull, 0xDDE7001379A44AA8ull }, // 10^-49
	{ 0xBB127C53B17EC159ull, 0x5560C018580D5D52ull }, // 10^-48
	{ 0xE9D71B689DDE71AFull, 0xAAB8F01E6E10B4A6ull }, // 10^-47
	{ 0x9226712162AB070Dull, 0xCAB3961304CA70E8ull }, // 10^-46
	{ 0xB6B00D69BB55C8D1ull, 0x3D607B97C5FD0D22ull }, // 10^-45
	{ 0xE45C10C42A2B3B05ull, 0x8CB89A7DB77C506Aull }, // 10^-44
	{ 0x8EB98A7A9A5B04E3ull, 0x77F3608E92ADB242ull }, // 10^-43
	{ 0xB267ED1940F1C61Cull, 0x55F038B237591ED3ull }, // 10^-42
	{ 0xDF01E85F912E37A3ull, 0x6B6C46DEC52F6688ull }, // 10^-41
	{ 0x8B61313BBABCE2C6ull, 0x2323AC4B3B3DA015ull }, // 10^-40
	{ 0xAE397D8AA96C1B77ull, 0xABEC975E0A0D081Aull }, // 10^-39
	{ 0xD9C7DCED53C72255ull, 0x96E7BD358C904A21ull }, // 10^-38
	{ 0x881CEA14545C7575ull, 0x7E50D64177DA2E54ull }, // 10^-37
	{ 0xAA242499697392D2ull, 0xDDE50BD1D5D0B9E9ull }, // 10^-36
	{ 0xD4AD2DBFC3D07787ull, 0x955E4EC64B44E864ull }, // 10^-35
	{ 0x84EC3C97DA624AB4ull, 0xBD5AF13BEF0B113Eull }, // 10^-34
	{ 0xA6274BBDD0FADD61ull, 0xECB1AD8AEACDD58Eull }, // 10^-33
	{ 0xCFB11EAD453994BAull, 0x67DE18EDA5814AF2ull }, // 10^-32
	{ 0x81CEB32C4B43FCF4ull, 0x80EACF948770CED7ull }, // 10^-31
	{ 0xA2425FF75E14FC31ull, 0xA1258379A94D028Dull }, // 10^-30
	{ 0xCAD2F7F5359A3B3Eull, 0x096EE45813A04330ull }, // 10^-29
	{ 0xFD87B5F28300CA0Dull, 0x8BCA9D6E188853FCull }, // 10^-28
	{ 0x9E74D1B791E07E48ull, 0x775EA264CF55347Dull }, // 10^-27
	{ 0xC612062576589DDAull, 0x95364AFE032A819Dull }, // 10^-26
	{ 0xF79687AED3EEC551ull, 0x3A83DDBD83F52204ull }, // 10^-25
	{ 0x9ABE14CD44753B52ull, 0xC4926A9672793542ull }, // 10^-24
	{ 0xC16D9A0095928A27ull, 0x75B7053C0F178293ull }, // 10^-23
	{ 0xF1C90080BAF72CB1ull, 0x5324C68B12DD6338ull }, // 10^-22
	{ 0x971DA05074DA7BEEull, 0xD3F6FC16EBCA5E03ull }, // 10^-21
	{ 0xBCE5086492111AEAull, 0x88F4BB1CA6BCF584ull }, // 10^-20
	{ 0xEC1E4A7DB69561A5ull, 0x2B31E9E3D06C32E5ull }, // 10^-19
	{ 0x9392EE8E921D5D07ull, 0x3AFF322E62439FCFull }, // 10^-18
	{ 0xB877AA3236A4B449ull, 0x09BEFEB9FAD487C2ull }, // 10^-17
	{ 0xE69594BEC44DE15Bull, 0x4C2EBE687989A9B3ull }, // 10^-16
	{ 0x901D7CF73AB0ACD9ull, 0x0F9D37014BF60A10ull }, // 10^-15
	{ 0xB424DC35095CD80Full, 0x538484C19EF38C94ull }, // 10^-14
	{ 0xE12E13424BB40E13ull, 0x2865A5F206B06FB9ull }, // 10^-13
	{ 0x8CBCCC096F5088CBull, 0xF93F87B7442E45D3ull }, // 10^-12
	{ 0xAFEBFF0BCB24AAFEull, 0xF78F69A51539D748ull }, // 10^-11
	{ 0xDBE6FECEBDEDD5BEull, 0xB573440E5A884D1Bull }, // 10^-10
	{ 0x89705F4136B4A597ull, 0x31680A88F8953030ull }, // 10^-9
	{ 0xABCC77118461CEFCull, 0xFDC20D2B36BA7C3Dull }, // 10^-8
	{ 0xD6BF94D5E57A42BCull, 0x3D32907604691B4Cull }, // 10^-7
	{ 0x8637BD05AF6C69B5ull, 0xA63F9A49C2C1B10Full }, // 10^-6
	{ 0xA7C5AC471B478423ull, 0x0FCF80DC33721D53ull }, // 10^-5
	{ 0xD1B71758E219652Bull, 0xD3C36113404EA4A8ull }, // 10^-4
	{ 0x83126E978D4FDF3Bull, 0x645A1CAC083126E9ull }, // 10^-3
	{ 0xA3D70A3D70A3D70Aull, 0x3D70A3D70A3D70A3ull }, // 10^-2
	{ 0xCCCCCCCCCCCCCCCCull, 0xCCCCCCCCCCCCCCCCull }, // 10^-1
	{ 0x8000000000000000ull, 0x0000000000000000ull }, // 10^0
	{ 0xA000000000000000ull, 0x0000000000000000ull }, // 10^1
	{ 0xC800000000000000ull, 0x0000000000000000ull }, // 10^2
	{ 0xFA00000000000000ull, 0x0000000000000000ull }, // 10^3
	{ 0x9C40000000000000ull, 0x0000000000000000ull }, // 10^4
	{ 0xC350000000000000ull, 0x0000000000000000ull }, // 10^5
	{ 0xF424000000000000ull, 0x0000000000000000ull }, // 10^6
	{ 0x9896800000000000ull, 0x0000000000000000ull }, // 10^7
	{ 0xBEBC200000000000ull, 0x0000000000000000ull }, // 10^8
	{ 0xEE6B280000000000ull, 0x0000000000000000ull }, // 10^9
	{ 0x9502F90000000000ull, 0x0000000000000000ull }, // 10^10
	{ 0xBA43B74000000000ull, 0x0000000000000000ull }, // 10^11
	{ 0xE8D4A51000000000ull, 0x0000000000000000ull }, // 10^12
	{ 0x9184E72A00000000ull, 0x0000000000000000ull }, // 10^13
	{ 0xB5E620F480000000ull, 0x0000000000000000ull }, // 10^14
	{ 0xE35FA931A0000000ull, 0x0000000000000000ull }, // 10^15
	{ 0x8E1BC9BF04000000ull, 0x0000000000000000ull }, // 10^16
	{ 0xB1A2BC2EC5000000ull, 0x0000000000000000ull }, // 10^17
	{ 0xDE0B6B3A76400000ull, 0x0000000000000000ull }, // 10^18
	{ 0x8AC7230489E80000ull, 0x0000000000000000ull }, // 10^19
	{ 0xAD78EBC5AC620000ull, 0x0000000000000000ull }, // 10^20
	{ 0xD8D726B7177A8000ull, 0x0000000000000000ull }, // 10^21
	{ 0x878678326EAC9000ull, 0x0000000000000000ull }, // 10^22
	{ 0xA968163F0A57B400ull, 0x0000000000000000ull }, // 10^23
	{ 0xD3C21BCECCEDA100ull, 0x0000000000000000ull }, // 10^24
	{ 0x84595161401484A0ull, 0x0000000000000000ull }, // 10^25
	{ 0xA56FA5B99019A5C8ull, 0x0000000000000000ull }, // 10^26
	{ 0xCECB8F27F4200F3Aull, 0x0000000000000000ull }, // 10^27
	{ 0x813F3978F8940984ull, 0x4000000000000000ull }, // 10^28
	{ 0xA18F07D736B90BE5ull, 0x5000000000000000ull }, // 10^29
	{ 0xC9F2C9CD04674EDEull, 0xA400000000000000ull }, // 10^30
	{ 0xFC6F7C4045812296ull, 0x4D00000000000000ull }, // 10^31
	{ 0x9DC5ADA82B70B59Dull, 0xF020000000000000ull }, // 10^32
	{ 0xC5371912364CE305ull, 0x6C28000000000000ull }, // 10^33
	{ 0xF684DF56C3E01BC6ull, 0xC732000000000000ull }, // 10^34
	{ 0x9A130B963A6C115Cull, 0x3C7F400000000000ull }, // 10^35
	{ 0xC097CE7BC90715B3ull, 0x4B9F100000000000ull }, // 10^36
	{ 0xF0BDC21ABB48DB20ull, 0x1E86D40000000000ull }, // 10^37
	{ 0x96769950B50D88F4ull, 0x1314448000000000ull }, // 10^38
	{ 0xBC143FA4E250EB31ull, 0x17D955A000000000ull }, // 10^39
	{ 0xEB194F8E1AE525FDull, 0x5DCFAB0800000000ull }, // 10^40
	{ 0x92EFD1B8D0CF37BEull, 0x5AA1CAE500000000ull }, // 10^41
	{ 0xB7ABC627050305ADull, 0xF14A3D9E40000000ull }, // 10^42
	{ 0xE596B7B0C643C719ull, 0x6D9CCD05D0000000ull }, // 10^43
	{ 0x8F7E32CE7BEA5C6Full, 0xE4820023A2000000ull }, // 10^44
	{ 0xB35DBF821AE4F38Bull, 0xDDA2802C8A800000ull }, // 10^45
	{ 0xE0352F62A19E306Eull, 0xD50B2037AD200000ull }, // 10^46
	{ 0x8C213D9DA502DE45ull, 0x4526F422CC340000ull }, // 10^47
	{ 0xAF298D050E4395D6ull, 0x9670B12B7F410000ull }, // 10^48
	{ 0xDAF3F04651D47B4Cull, 0x3C0CDD765F114000ull }, // 10^49
	{ 0x88D8762BF324CD0Full, 0xA5880A69FB6AC800ull }, // 10^50
	{ 0xAB0E93B6EFEE0053ull, 0x8EEA0D047A457A00ull }, // 10^51
	{ 0xD5D238A4ABE98068ull, 0x72A4904598D6D880ull }, // 10^52
	{ 0x85A36366EB71F041ull, 0x47A6DA2B7F864750ull }, // 10^53
	{ 0xA70C3C40A64E6C51ull, 0x999090B65F67D924ull }, // 10^54
	{ 0xD0CF4B50CFE20765ull, 0xFFF4B4E3F741CF6Dull }, // 10^55
	{ 0x82818F1281ED449Full, 0xBFF8F10E7A8921A4ull }, // 10^56
	{ 0xA321F2D7226895C7ull, 0xAFF72D52192B6A0Dull }, // 10^57
	{ 0xCBEA6F8CEB02BB39ull, 0x9BF4F8A69F764490ull }, // 10^58
	{ 0xFEE50B7025C36A08ull, 0x02F236D04753D5B4ull }, // 10^59
	{ 0x9F4F2726179A2245ull, 0x01D762422C946590ull }, // 10^60
	{ 0xC722F0EF9D80AAD6ull, 0x424D3AD2B7B97EF5ull }, // 10^61
	{ 0xF8EBAD2B84E0D58Bull, 0xD2E0898765A7DEB2ull }, // 10^62
	{ 0x9B934C3B330C8577ull, 0x63CC55F49F88EB2Full }, // 10^63
	{ 0xC2781F49FFCFA6D5ull, 0x3CBF6B71C76B25FBull }, // 10^64
	{ 0xF316271C7FC3908Aull, 0x8BEF464E3945EF7Aull }, // 10^65
	{ 0x97EDD871CFDA3A56ull, 0x97758BF0E3CBB5ACull }, // 10^66
	{ 0xBDE94E8E43D0C8ECull, 0x3D52EEED1CBEA317ull }, // 10^67
	{ 0xED63A231D4C4FB27ull, 0x4CA7AAA863EE4BDDull }, // 10^68
	{ 0x945E455F24FB1CF8ull, 0x8FE8CAA93E74EF6Aull }, // 10^69
	{ 0xB975D6B6EE39E436ull, 0xB3E2FD538E122B44ull }, // 10^70
	{ 0xE7D34C64A9C85D44ull, 0x60DBBCA87196B616ull }, // 10^71
	{ 0x90E40FBEEA1D3A4Aull, 0xBC8955E946FE31CDull }, // 10^72
	{ 0xB51D13AEA4A488DDull, 0x6BABAB6398BDBE41ull }, // 10^73
	{ 0xE264589A4DCDAB14ull, 0xC696963C7EED2DD1ull }, // 10^74
	{ 0x8D7EB76070A08AECull, 0xFC1E1DE5CF543CA2ull }, // 10^75
	{ 0xB0DE65388CC8ADA8ull, 0x3B25A55F43294BCBull }, // 10^76
	{ 0xDD15FE86AFFAD912ull, 0x49EF0EB713F39EBEull }, // 10^77
	{ 0x8A2DBF142DFCC7ABull, 0x6E3569326C784337ull }, // 10^78
	{ 0xACB92ED9397BF996ull, 0x49C2C37F07965404ull }, // 10^79
	{ 0xD7E77A8F87DAF7FBull, 0xDC33745EC97BE906ull }, // 10^80
	{ 0x86F0AC99B4E8DAFDull, 0x69A028BB3DED71A3ull }, // 10^81
	{ 0xA8ACD7C0222311BCull, 0xC40832EA0D68CE0Cull }, // 10^82
	{ 0xD2D80DB02AABD62Bull, 0xF50A3FA490C30190ull }, // 10^83
	{ 0x83C7088E1AAB65DBull, 0x792667C6DA79E0FAull }, // 10^84
	{ 0xA4B8CAB1A1563F52ull, 0x577001B891185938ull }, // 10^85
	{ 0xCDE6FD5E09ABCF26ull, 0xED4C0226B55E6F86ull }, // 10^86
	{ 0x80B05E5AC60B6178ull, 0x544F8158315B05B4ull }, // 10^87
	{ 0xA0DC75F1778E39D6ull, 0x696361AE3DB1C721ull }, // 10^88
	{ 0xC913936DD571C84Cull, 0x03BC3A19CD1E38E9ull }, // 10^89
	{ 0xFB5878494ACE3A5Full, 0x04AB48A04065C723ull }, // 10^90
	{ 0x9D174B2DCEC0E47Bull, 0x62EB0D64283F9C76ull }, // 10^91
	{ 0xC45D1DF942711D9Aull, 0x3BA5D0BD324F8394ull }, // 10^92
	{ 0xF5746577930D6500ull, 0xCA8F44EC7EE36479ull }, // 10^93
	{ 0x9968BF6ABBE85F20ull, 0x7E998B13CF4E1ECBull }, // 10^94
	{ 0xBFC2EF456AE276E8ull, 0x9E3FEDD8C321A67Eull }, // 10^95
	{ 0xEFB3AB16C59B14A2ull, 0xC5CFE94EF3EA101Eull }, // 10^96
	{ 0x95D04AEE3B80ECE5ull, 0xBBA1F1D158724A12ull }, // 10^97
	{ 0xBB445DA9CA61281Full, 0x2A8A6E45AE8EDC97ull }, // 10^98
	{ 0xEA1575143CF97226ull, 0xF52D09D71A3293BDull }, // 10^99
	{ 0x924D692CA61BE758ull, 0x593C2626705F9C56ull }, // 10^100
	{ 0xB6E0C377CFA2E12Eull, 0x6F8B2FB00C77836Cull }, // 10^101
	{ 0xE498F455C38B997Aull, 0x0B6DFB9C0F956447ull }, // 10^102
	{ 0x8EDF98B59A373FECull, 0x4724BD4189BD5EACull }, // 10^103
	{ 0xB2977EE300C50FE7ull, 0x58EDEC91EC2CB657ull }, // 10^104
	{ 0xDF3D5E9BC0F653E1ull, 0x2F2967B66737E3EDull }, // 10^105
	{ 0x8B865B215899F46Cull, 0xBD79E0D20082EE74ull }, // 10^106
	{ 0xAE67F1E9AEC07187ull, 0xECD8590680A3AA11ull }, // 10^107
	{ 0xDA01EE641A708DE9ull, 0xE80E6F4820CC9495ull }, // 10^108
	{ 0x884134FE908658B2ull, 0x3109058D147FDCDDull }, // 10^109
	{ 0xAA51823E34A7EEDEull, 0xBD4B46F0599FD415ull }, // 10^110
	{ 0xD4E5E2CDC1D1EA96ull, 0x6C9E18AC7007C91Aull }, // 10^111
	{ 0x850FADC09923329Eull, 0x03E2CF6BC604DDB0ull }, // 10^112
	{ 0xA6539930BF6BFF45ull, 0x84DB8346B786151Cull }, // 10^113
	{ 0xCFE87F7CEF46FF16ull, 0xE612641865679A63ull }, // 10^114
	{ 0x81F14FAE158C5F6Eull, 0x4FCB7E8F3F60C07Eull }, // 10^115
	{ 0xA26DA3999AEF7749ull, 0xE3BE5E330F38F09Dull }, // 10^116
	{ 0xCB090C8001AB551Cull, 0x5CADF5BFD3072CC5ull }, // 10^117
	{ 0xFDCB4FA002162A63ull, 0x73D9732FC7C8F7F6ull }, // 10^118
	{ 0x9E9F11C4014DDA7Eull, 0x2867E7FDDCDD9AFAull }, // 10^119
	{ 0xC646D63501A1511Dull, 0xB281E1FD541501B8ull }, // 10^120
	{ 0xF7D88BC24209A565ull, 0x1F225A7CA91A4226ull }, // 10^121
	{ 0x9AE757596946075Full, 0x3375788DE9B06958ull }, // 10^122
	{ 0xC1A12D2FC3978937ull, 0x0052D6B1641C83AEull }, // 10^123
	{ 0xF209787BB47D6B84ull, 0xC0678C5DBD23A49Aull }, // 10^124
	{ 0x9745EB4D50CE6332ull, 0xF840B7BA963646E0ull }, // 10^125
	{ 0xBD176620A501FBFFull, 0xB650E5A93BC3D898ull }, // 10^126
	{ 0xEC5D3FA8CE427AFFull, 0xA3E51F138AB4CEBEull }, // 10^127
	{ 0x93BA47C980E98CDFull, 0xC66F336C36B10137ull }, // 10^128
	{ 0xB8A8D9BBE123F017ull, 0xB80B0047445D4184ull }, // 10^129
	{ 0xE6D3102AD96CEC1Dull, 0xA60DC059157491E5ull }, // 10^130
	{ 0x9043EA1AC7E41392ull, 0x87C89837AD68DB2Full }, // 10^131
	{ 0xB454E4A179DD1877ull, 0x29BABE4598C311FBull }, // 10^132
	{ 0xE16A1DC9D8545E94ull, 0xF4296DD6FEF3D67Aull }, // 10^133
	{ 0x8CE2529E2734BB1Dull, 0x1899E4A65F58660Cull }, // 10^134
	{ 0xB01AE745B101E9E4ull, 0x5EC05DCFF72E7F8Full }, // 10^135
	{ 0xDC21A1171D42645Dull, 0x76707543F4FA1F73ull }, // 10^136
	{ 0x899504AE72497EBAull, 0x6A06494A791C53A8ull }, // 10^137
	{ 0xABFA45DA0EDBDE69ull, 0x0487DB9D17636892ull }, // 10^138
	{ 0xD6F8D7509292D603ull, 0x45A9D2845D3C42B6ull }, // 10^139
	{ 0x865B86925B9BC5C2ull, 0x0B8A2392BA45A9B2ull }, // 10^140
	{ 0xA7F26836F282B732ull, 0x8E6CAC7768D7141Eull }, // 10^141
	{ 0xD1EF0244AF2364FFull, 0x3207D795430CD926ull }, // 10^142
	{ 0x8335616AED761F1Full, 0x7F44E6BD49E807B8ull }, // 10^143
	{ 0xA402B9C5A8D3A6E7ull, 0x5F16206C9C6209A6ull }, // 10^144
	{ 0xCD036837130890A1ull, 0x36DBA887C37A8C0Full }, // 10^145
	{ 0x802221226BE55A64ull, 0xC2494954DA2C9789ull }, // 10^146
	{ 0xA02AA96B06DEB0FDull, 0xF2DB9BAA10B7BD6Cull }, // 10^147
	{ 0xC83553C5C8965D3Dull, 0x6F92829494E5ACC7ull }, // 10^148
	{ 0xFA42A8B73ABBF48Cull, 0xCB772339BA1F17F9ull }, // 10^149
	{ 0x9C69A97284B578D7ull, 0xFF2A760414536EFBull }, // 10^150
	{ 0xC38413CF25E2D70Dull, 0xFEF5138519684ABAull }, // 10^151
	{ 0xF46518C2EF5B8CD1ull, 0x7EB258665FC25D69ull }, // 10^152
	{ 0x98BF2F79D5993802ull, 0xEF2F773FFBD97A61ull }, // 10^153
	{ 0xBEEEFB584AFF8603ull, 0xAAFB550FFACFD8FAull }, // 10^154
	{ 0xEEAABA2E5DBF6784ull, 0x95BA2A53F983CF38ull }, // 10^155
	{ 0x952AB45CFA97A0B2ull, 0xDD945A747BF26183ull }, // 10^156
	{ 0xBA756174393D88DFull, 0x94F971119AEEF9E4ull }, // 10^157
	{ 0xE912B9D1478CEB17ull, 0x7A37CD5601AAB85Dull }, // 10^158
	{ 0x91ABB422CCB812EEull, 0xAC62E055C10AB33Aull }, // 10^159
	{ 0xB616A12B7FE617AAull, 0x577B986B314D6009ull }, // 10^160
	{ 0xE39C49765FDF9D94ull, 0xED5A7E85FDA0B80Bull }, // 10^161
	{ 0x8E41ADE9FBEBC27Dull, 0x14588F13BE847307ull }, // 10^162
	{ 0xB1D219647AE6B31Cull, 0x596EB2D8AE258FC8ull }, // 10^163
	{ 0xDE469FBD99A05FE3ull, 0x6FCA5F8ED9AEF3BBull }, // 10^164
	{ 0x8AEC23D680043BEEull, 0x25DE7BB9480D5854ull }, // 10^165
	{ 0xADA72CCC20054AE9ull, 0xAF561AA79A10AE6Aull }, // 10^166
	{ 0xD910F7FF28069DA4ull, 0x1B2BA1518094DA04ull }, // 10^167
	{ 0x87AA9AFF79042286ull, 0x90FB44D2F05D0842ull }, // 10^168
	{ 0xA99541BF57452B28ull, 0x353A1607AC744A53ull }, // 10^169
	{ 0xD3FA922F2D1675F2ull, 0x42889B8997915CE8ull }, // 10^170
	{ 0x847C9B5D7C2E09B7ull, 0x69956135FEBADA11ull }, // 10^171
	{ 0xA59BC234DB398C25ull, 0x43FAB9837E699095ull }, // 10^172
	{ 0xCF02B2C21207EF2Eull, 0x94F967E45E03F4BBull }, // 10^173
	{ 0x8161AFB94B44F57Dull, 0x1D1BE0EEBAC278F5ull }, // 10^174
	{ 0xA1BA1BA79E1632DCull, 0x6462D92A69731732ull }, // 10^175
	{ 0xCA28A291859BBF93ull, 0x7D7B8F7503CFDCFEull }, // 10^176
	{ 0xFCB2CB35E702AF78ull, 0x5CDA735244C3D43Eull }, // 10^177
	{ 0x9DEFBF01B061ADABull, 0x3A0888136AFA64A7ull }, // 10^178
	{ 0xC56BAEC21C7A1916ull, 0x088AAA1845B8FDD0ull }, // 10^179
	{ 0xF6C69A72A3989F5Bull, 0x8AAD549E57273D45ull }, // 10^180
	{ 0x9A3C2087A63F6399ull, 0x36AC54E2F678864Bull }, // 10^181
	{ 0xC0CB28A98FCF3C7Full, 0x84576A1BB416A7DDull }, // 10^182
	{ 0xF0FDF2D3F3C30B9Full, 0x656D44A2A11C51D5ull }, // 10^183
	{ 0x969EB7C47859E743ull, 0x9F644AE5A4B1B325ull }, // 10^184
	{ 0xBC4665B596706114ull, 0x873D5D9F0DDE1FEEull }, // 10^185
	{ 0xEB57FF22FC0C7959ull, 0xA90CB506D155A7EAull }, // 10^186
	{ 0x9316FF75DD87CBD8ull, 0x09A7F12442D588F2ull }, // 10^187
	{ 0xB7DCBF5354E9BECEull, 0x0C11ED6D538AEB2Full }, // 10^188
	{ 0xE5D3EF282A242E81ull, 0x8F1668C8A86DA5FAull }, // 10^189
	{ 0x8FA475791A569D10ull, 0xF96E017D694487BCull }, // 10^190
	{ 0xB38D92D760EC4455ull, 0x37C981DCC395A9ACull }, // 10^191
	{ 0xE070F78D3927556Aull, 0x85BBE253F47B1417ull }, // 10^192
	{ 0x8C469AB843B89562ull, 0x93956D7478CCEC8Eull }, // 10^193
	{ 0xAF58416654A6BABBull, 0x387AC8D1970027B2ull }, // 10^194
	{ 0xDB2E51BFE9D0696Aull, 0x06997B05FCC0319Eull }, // 10^195
	{ 0x88FCF317F22241E2ull, 0x441FECE3BDF81F03ull }, // 10^196
	{ 0xAB3C2FDDEEAAD25Aull, 0xD527E81CAD7626C3ull }, // 10^197
	{ 0xD60B3BD56A5586F1ull, 0x8A71E223D8D3B074ull }, // 10^198
	{ 0x85C7056562757456ull, 0xF6872D5667844E49ull }, // 10^199
	{ 0xA738C6BEBB12D16Cull, 0xB428F8AC016561DBull }, // 10^200
	{ 0xD106F86E69D785C7ull, 0xE13336D701BEBA52ull }, // 10^201
	{ 0x82A45B450226B39Cull, 0xECC0024661173473ull }, // 10^202
	{ 0xA34D721642B06084ull, 0x27F002D7F95D0190ull }, // 10^203
	{ 0xCC20CE9BD35C78A5ull, 0x31EC038DF7B441F4ull }, // 10^204
	{ 0xFF290242C83396CEull, 0x7E67047175A15271ull }, // 10^205
	{ 0x9F79A169BD203E41ull, 0x0F0062C6E984D386ull }, // 10^206
	{ 0xC75809C42C684DD1ull, 0x52C07B78A3E60868ull }, // 10^207
	{ 0xF92E0C3537826145ull, 0xA7709A56CCDF8A82ull }, // 10^208
	{ 0x9BBCC7A142B17CCBull, 0x88A66076400BB691ull }, // 10^209
	{ 0xC2ABF989935DDBFEull, 0x6ACFF893D00EA435ull }, // 10^210
	{ 0xF356F7EBF83552FEull, 0x0583F6B8C4124D43ull }, // 10^211
	{ 0x98165AF37B2153DEull, 0xC3727A337A8B704Aull }, // 10^212
	{ 0xBE1BF1B059E9A8D6ull, 0x744F18C0592E4C5Cull }, // 10^213
	{ 0xEDA2EE1C7064130Cull, 0x1162DEF06F79DF73ull }, // 10^214
	{ 0x9485D4D1C63E8BE7ull, 0x8ADDCB5645AC2BA8ull }, // 10^215
	{ 0xB9A74A0637CE2EE1ull, 0x6D953E2BD7173692ull }, // 10^216
	{ 0xE8111C87C5C1BA99ull, 0xC8FA8DB6CCDD0437ull }, // 10^217
	{ 0x910AB1D4DB9914A0ull, 0x1D9C9892400A22A2ull }, // 10^218
	{ 0xB54D5E4A127F59C8ull, 0x2503BEB6D00CAB4Bull }, // 10^219
	{ 0xE2A0B5DC971F303Aull, 0x2E44AE64840FD61Dull }, // 10^220
	{ 0x8DA471A9DE737E24ull, 0x5CEAECFED289E5D2ull }, // 10^221
	{ 0xB10D8E1456105DADull, 0x7425A83E872C5F47ull }, // 10^222
	{ 0xDD50F1996B947518ull, 0xD12F124E28F77719ull }, // 10^223
	{ 0x8A5296FFE33CC92Full, 0x82BD6B70D99AAA6Full }, // 10^224
	{ 0xACE73CBFDC0BFB7Bull, 0x636CC64D1001550Bull }, // 10^225
	{ 0xD8210BEFD30EFA5Aull, 0x3C47F7E05401AA4Eull }, // 10^226
	{ 0x8714A775E3E95C78ull, 0x65ACFAEC34810A71ull }, // 10^227
	{ 0xA8D9D1535CE3B396ull, 0x7F1839A741A14D0Dull }, // 10^228
	{ 0xD31045A8341CA07Cull, 0x1EDE48111209A050ull }, // 10^229
	{ 0x83EA2B892091E44Dull, 0x934AED0AAB460432ull }, // 10^230
	{ 0xA4E4B66B68B65D60ull, 0xF81DA84D5617853Full }, // 10^231
	{ 0xCE1DE40642E3F4B9ull, 0x36251260AB9D668Eull }, // 10^232
	{ 0x80D2AE83E9CE78F3ull, 0xC1D72B7C6B426019ull }, // 10^233
	{ 0xA1075A24E4421730ull, 0xB24CF65B8612F81Full }, // 10^234
	{ 0xC94930AE1D529CFCull, 0xDEE033F26797B627ull }, // 10^235
	{ 0xFB9B7CD9A4A7443Cull, 0x169840EF017DA3B1ull }, // 10^236
	{ 0x9D412E0806E88AA5ull, 0x8E1F289560EE864Eull }, // 10^237
	{ 0xC491798A08A2AD4Eull, 0xF1A6F2BAB92A27E2ull }, // 10^238
	{ 0xF5B5D7EC8ACB58A2ull, 0xAE10AF696774B1DBull }, // 10^239
	{ 0x9991A6F3D6BF1765ull, 0xACCA6DA1E0A8EF29ull }, // 10^240
	{ 0xBFF610B0CC6EDD3Full, 0x17FD090A58D32AF3ull }, // 10^241
	{ 0xEFF394DCFF8A948Eull, 0xDDFC4B4CEF07F5B0ull }, // 10^242
	{ 0x95F83D0A1FB69CD9ull, 0x4ABDAF101564F98Eull }, // 10^243
	{ 0xBB764C4CA7A4440Full, 0x9D6D1AD41ABE37F1ull }, // 10^244
	{ 0xEA53DF5FD18D5513ull, 0x84C86189216DC5EDull }, // 10^245
	{ 0x92746B9BE2F8552Cull, 0x32FD3CF5B4E49BB4ull }, // 10^246
	{ 0xB7118682DBB66A77ull, 0x3FBC8C33221DC2A1ull }, // 10^247
	{ 0xE4D5E82392A40515ull, 0x0FABAF3FEAA5334Aull }, // 10^248
	{ 0x8F05B1163BA6832Dull, 0x29CB4D87F2A7400Eull }, // 10^249
	{ 0xB2C71D5BCA9023F8ull, 0x743E20E9EF511012ull }, // 10^250
	{ 0xDF78E4B2BD342CF6ull, 0x914DA9246B255416ull }, // 10^251
	{ 0x8BAB8EEFB6409C1Aull, 0x1AD089B6C2F7548Eull }, // 10^252
	{ 0xAE9672ABA3D0C320ull, 0xA184AC2473B529B1ull }, // 10^253
	{ 0xDA3C0F568CC4F3E8ull, 0xC9E5D72D90A2741Eull }, // 10^254
	{ 0x8865899617FB1871ull, 0x7E2FA67C7A658892ull }, // 10^255
	{ 0xAA7EEBFB9DF9DE8Dull, 0xDDBB901B98FEEAB7ull }, // 10^256
	{ 0xD51EA6FA85785631ull, 0x552A74227F3EA565ull }, // 10^257
	{ 0x8533285C936B35DEull, 0xD53A88958F87275Full }, // 10^258
	{ 0xA67FF273B8460356ull, 0x8A892ABAF368F137ull }, // 10^259
	{ 0xD01FEF10A657842Cull, 0x2D2B7569B0432D85ull }, // 10^260
	{ 0x8213F56A67F6B29Bull, 0x9C3B29620E29FC73ull }, // 10^261
	{ 0xA298F2C501F45F42ull, 0x8349F3BA91B47B8Full }, // 10^262
	{ 0xCB3F2F7642717713ull, 0x241C70A936219A73ull }, // 10^263
	{ 0xFE0EFB53D30DD4D7ull, 0xED238CD383AA0110ull }, // 10^264
	{ 0x9EC95D1463E8A506ull, 0xF4363804324A40AAull }, // 10^265
	{ 0xC67BB4597CE2CE48ull, 0xB143C6053EDCD0D5ull }, // 10^266
	{ 0xF81AA16FDC1B81DAull, 0xDD94B7868E94050Aull }, // 10^267
	{ 0x9B10A4E5E9913128ull, 0xCA7CF2B4191C8326ull }, // 10^268
	{ 0xC1D4CE1F63F57D72ull, 0xFD1C2F611F63A3F0ull }, // 10^269
	{ 0xF24A01A73CF2DCCFull, 0xBC633B39673C8CECull }, // 10^270
	{ 0x976E41088617CA01ull, 0xD5BE0503E085D813ull }, // 10^271
	{ 0xBD49D14AA79DBC82ull, 0x4B2D8644D8A74E18ull }, // 10^272
	{ 0xEC9C459D51852BA2ull, 0xDDF8E7D60ED1219Eull }, // 10^273
	{ 0x93E1AB8252F33B45ull, 0xCABB90E5C942B503ull }, // 10^274
	{ 0xB8DA1662E7B00A17ull, 0x3D6A751F3B936243ull }, // 10^275
	{ 0xE7109BFBA19C0C9Dull, 0x0CC512670A783AD4ull }, // 10^276
	{ 0x906A617D450187E2ull, 0x27FB2B80668B24C5ull }, // 10^277
	{ 0xB484F9DC9641E9DAull, 0xB1F9F660802DEDF6ull }, // 10^278
	{ 0xE1A63853BBD26451ull, 0x5E7873F8A0396973ull }, // 10^279
	{ 0x8D07E33455637EB2ull, 0xDB0B487B6423E1E8ull }, // 10^280
	{ 0xB049DC016ABC5E5Full, 0x91CE1A9A3D2CDA62ull }, // 10^281
	{ 0xDC5C5301C56B75F7ull, 0x7641A140CC7810FBull }, // 10^282
	{ 0x89B9B3E11B6329BAull, 0xA9E904C87FCB0A9Dull }, // 10^283
	{ 0xAC2820D9623BF429ull, 0x546345FA9FBDCD44ull }, // 10^284
	{ 0xD732290FBACAF133ull, 0xA97C177947AD4095ull }, // 10^285
	{ 0x867F59A9D4BED6C0ull, 0x49ED8EABCCCC485Dull }, // 10^286
	{ 0xA81F301449EE8C70ull, 0x5C68F256BFFF5A74ull }, // 10^287
	{ 0xD226FC195C6A2F8Cull, 0x73832EEC6FFF3111ull }, // 10^288
	{ 0x83585D8FD9C25DB7ull, 0xC831FD53C5FF7EABull }, // 10^289
	{ 0xA42E74F3D032F525ull, 0xBA3E7CA8B77F5E55ull }, // 10^290
	{ 0xCD3A1230C43FB26Full, 0x28CE1BD2E55F35EBull }, // 10^291
	{ 0x80444B5E7AA7CF85ull, 0x7980D163CF5B81B3ull }, // 10^292
	{ 0xA0555E361951C366ull, 0xD7E105BCC332621Full }, // 10^293
	{ 0xC86AB5C39FA63440ull, 0x8DD9472BF3FEFAA7ull }, // 10^294
	{ 0xFA856334878FC150ull, 0xB14F98F6F0FEB951ull }, // 10^295
	{ 0x9C935E00D4B9D8D2ull, 0x6ED1BF9A569F33D3ull }, // 10^296
	{ 0xC3B8358109E84F07ull, 0x0A862F80EC4700C8ull }, // 10^297
	{ 0xF4A642E14C6262C8ull, 0xCD27BB612758C0FAull }, // 10^298
	{ 0x98E7E9CCCFBD7DBDull, 0x8038D51CB897789Cull }, // 10^299
	{ 0xBF21E44003ACDD2Cull, 0xE0470A63E6BD56C3ull }, // 10^300
	{ 0xEEEA5D5004981478ull, 0x1858CCFCE06CAC74ull }, // 10^301
	{ 0x95527A5202DF0CCBull, 0x0F37801E0C43EBC8ull }, // 10^302
	{ 0xBAA718E68396CFFDull, 0xD30560258F54E6BAull }, // 10^303
	{ 0xE950DF20247C83FDull, 0x47C6B82EF32A2069ull }, // 10^304
	{ 0x91D28B7416CDD27Eull, 0x4CDC331D57FA5441ull }, // 10^305
	{ 0xB6472E511C81471Dull, 0xE0133FE4ADF8E952ull }, // 10^306
	{ 0xE3D8F9E563A198E5ull, 0x58180FDDD97723A6ull }, // 10^307
	{ 0x8E679C2F5E44FF8Full, 0x570F09EAA7EA7648ull }, // 10^308
	{ 0xB201833B35D63F73ull, 0x2CD2CC6551E513DAull }, // 10^309
	{ 0xDE81E40A034BCF4Full, 0xF8077F7EA65E58D1ull }, // 10^310
	{ 0x8B112E86420F6191ull, 0xFB04AFAF27FAF782ull }, // 10^311
	{ 0xADD57A27D29339F6ull, 0x79C5DB9AF1F9B563ull }, // 10^312
	{ 0xD94AD8B1C7380874ull, 0x18375281AE7822BCull }, // 10^313
	{ 0x87CEC76F1C830548ull, 0x8F2293910D0B15B5ull }, // 10^314
	{ 0xA9C2794AE3A3C69Aull, 0xB2EB3875504DDB22ull }, // 10^315
	{ 0xD433179D9C8CB841ull, 0x5FA60692A46151EBull }, // 10^316
	{ 0x849FEEC281D7F328ull, 0xDBC7C41BA6BCD333ull }, // 10^317
	{ 0xA5C7EA73224DEFF3ull, 0x12B9B522906C0800ull }, // 10^318
	{ 0xCF39E50FEAE16BEFull, 0xD768226B34870A00ull }, // 10^319
	{ 0x81842F29F2CCE375ull, 0xE6A1158300D46640ull }, // 10^320
	{ 0xA1E53AF46F801C53ull, 0x60495AE3C1097FD0ull }, // 10^321
	{ 0xCA5E89B18B602368ull, 0x385BB19CB14BDFC4ull }, // 10^322
	{ 0xFCF62C1DEE382C42ull, 0x46729E03DD9ED7B5ull }  // 10^323
};

// Returns the most significant 128 bits of the 192-bit product of the 128-bit
// significand of a power of ten and a 64-bit unsigned integer.
static FlDoubleStringUnsigned128 FlDoubleStringMultiplyPowerOfTen(_In_ const FlFloatStringPowerOfTen* power, uint64_t multiplier)
{
	uint64_t highProductHigh = FlFloatStringMultiplyHigh64(power->high, multiplier);
	uint64_t highProductLow = power->high * multiplier;
	uint64_t lowProductHigh = FlFloatStringMultiplyHigh64(power->low, multiplier);
	FlDoubleStringUnsigned128 product;
	product.low = highProductLow + lowProductHigh;
	product.high = highProductHigh + ((product.low < highProductLow) ? 1 : 0);
	return product;
}

// The big decimal number: a non-negative integer of up to
// FL_DOUBLE_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT decimal digits for exact values
// that do not fit in 64 bits. The double to string conversion holds the exact
// value of a double, which has at most FL_DOUBLE_STRING_EXACT_MAX_DIGIT_COUNT
// significant digits ((2^53 - 1) * 5^1074 has 767 digits), and a decimal
// number that is less than ten times that value in it, when it rounds the
// double to a limited precision. The string to double conversion holds the
// midpoint of two adjacent doubles in it, of which the largest,
// (2^54 - 1) * 5^1075, has FL_DOUBLE_STRING_MIDPOINT_MAX_DIGIT_COUNT digits.
// The limbs have the same base as the limbs of the float big decimal,
// FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE, and only their count differs.
#define FL_DOUBLE_STRING_BIG_DECIMAL_LIMB_COUNT 86
#define FL_DOUBLE_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT 774
#define FL_DOUBLE_STRING_EXACT_MAX_DIGIT_COUNT 767
#define FL_DOUBLE_STRING_MIDPOINT_MAX_DIGIT_COUNT 768

FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_BIG_DECIMAL_LIMB_COUNT * FL_FLOAT_STRING_BIG_DECIMAL_DIGITS_PER_LIMB == FL_DOUBLE_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT, FlDoubleStringAssertBigDecimalDigitCount);
// The exact value and a decimal number less than ten times it, which has one digit more.
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_EXACT_MAX_DIGIT_COUNT + 1 <= FL_DOUBLE_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT, FlDoubleStringAssertExactValueFitsBigDecimal);
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_MIDPOINT_MAX_DIGIT_COUNT <= FL_DOUBLE_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT, FlDoubleStringAssertMidpointFitsBigDecimal);
// A significand of a double, the significand 2m + 1 of a midpoint and a
// decimal of 17 digits fit in two limbs.
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_POWER_OF_TEN_17 < (uint64_t)FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE * FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE, FlDoubleStringAssertDecimalFitsTwoLimbs);
FL_FLOAT_STRING_STATIC_ASSERT((FL_DOUBLE_STRING_IMPLICIT_BIT << 1) < (uint64_t)FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE * FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE, FlDoubleStringAssertSignificandFitsTwoLimbs);
FL_FLOAT_STRING_STATIC_ASSERT((FL_DOUBLE_STRING_IMPLICIT_BIT << 2) < (uint64_t)FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE * FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE, FlDoubleStringAssertMidpointSignificandFitsTwoLimbs);

// A non-negative integer as limbs in the base FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE,
// the least significant limb first. The most significant limb is not zero.
typedef struct
{
	size_t limbCount;
	uint32_t limbs[FL_DOUBLE_STRING_BIG_DECIMAL_LIMB_COUNT];
} FlDoubleStringBigDecimal;

// Sets the number to the given value, which must not be zero and must fit in two limbs.
static void FlDoubleStringSetBigDecimal(uint64_t value, _Out_ FlDoubleStringBigDecimal* number)
{
	assert(value != 0 && value < (uint64_t)FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE * FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);
	uint32_t highLimb = (uint32_t)(value / FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);
	number->limbs[0] = (uint32_t)(value - (uint64_t)highLimb * FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);
	number->limbs[1] = highLimb;
	number->limbCount = (highLimb != 0) ? 2 : 1;
}

// Multiplies the number by base^exponent. The base must be at least two and
// the exponent must not be negative. The product must fit in the number.
static void FlDoubleStringMultiplyBigDecimalByPower(_Inout_ FlDoubleStringBigDecimal* number, uint32_t base, int exponent)
{
	assert(base >= FL_FLOAT_STRING_BINARY_BASE && exponent >= 0);
	int remainingExponent = exponent;
	while (remainingExponent > 0)
	{
		// The largest power of the base that fits in 32 bits, or all of the
		// remaining power when that is smaller.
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
			number->limbs[i] = (uint32_t)(product % FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);
			carry = product / FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE;
		}
		while (carry != 0 && number->limbCount < FL_DOUBLE_STRING_BIG_DECIMAL_LIMB_COUNT)
		{
			number->limbs[number->limbCount] = (uint32_t)(carry % FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE);
			number->limbCount++;
			carry /= FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE;
		}
		assert(carry == 0);
	}
}

// Sets the number to the integer for which significand * 2^binaryExponent is
// the number times a power of ten, and returns the exponent of that power of
// ten, which is zero or negative. A negative power of two 2^-n is written as
// 5^n * 10^-n. The significand must not be zero and must be less than
// 2^(FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT + 2), which includes the
// significand of a double and the significand 2m + 1 of the midpoint of two
// adjacent doubles. The result must fit in the number.
static int FlDoubleStringBinaryToBigDecimal(uint64_t significand, int binaryExponent, _Out_ FlDoubleStringBigDecimal* number)
{
	assert(significand != 0 && significand < (FL_DOUBLE_STRING_IMPLICIT_BIT << 2));
	FlDoubleStringSetBigDecimal(significand, number);
	if (binaryExponent >= 0)
	{
		FlDoubleStringMultiplyBigDecimalByPower(number, FL_FLOAT_STRING_BINARY_BASE, binaryExponent);
		return 0;
	}
	FlDoubleStringMultiplyBigDecimalByPower(number, FL_FLOAT_STRING_QUINARY_BASE, -binaryExponent);
	return binaryExponent;
}

// Compares two big decimal numbers. Returns a negative value when the first
// number is less than the second, zero when they are equal and a positive
// value when the first number is greater than the second.
static int FlDoubleStringCompareBigDecimals(_In_ const FlDoubleStringBigDecimal* first, _In_ const FlDoubleStringBigDecimal* second)
{
	assert(first->limbCount <= FL_DOUBLE_STRING_BIG_DECIMAL_LIMB_COUNT && second->limbCount <= FL_DOUBLE_STRING_BIG_DECIMAL_LIMB_COUNT);
	// The most significant limb is not zero, so the number with more limbs is the greater one.
	if (first->limbCount != second->limbCount)
	{
		return (first->limbCount < second->limbCount) ? -1 : 1;
	}
	for (size_t i = first->limbCount; i > 0; i--)
	{
		uint32_t firstLimb = first->limbs[i - 1];
		uint32_t secondLimb = second->limbs[i - 1];
		if (firstLimb != secondLimb)
		{
			return (firstLimb < secondLimb) ? -1 : 1;
		}
	}
	return 0;
}

// Returns floor(log10(2^binaryExponent)) when isRegular is nonzero and
// floor(log10(3/4 * 2^binaryExponent)) when isRegular is zero.
static int FlDoubleStringComputeDecimalExponent(int binaryExponent, int isRegular)
{
	assert(binaryExponent >= FL_DOUBLE_STRING_MIN_BINARY_EXPONENT && binaryExponent <= FL_DOUBLE_STRING_MAX_BINARY_EXPONENT);
	int32_t scaledLogarithm = (int32_t)binaryExponent * FL_FLOAT_STRING_LOG10_2_MULTIPLIER;
	if (!isRegular)
	{
		scaledLogarithm -= FL_FLOAT_STRING_LOG10_3_OVER_4_CORRECTION;
	}
	int32_t biasedLogarithm = scaledLogarithm + ((int32_t)FL_DOUBLE_STRING_DECIMAL_EXPONENT_BIAS << FL_FLOAT_STRING_LOG10_2_SHIFT);
	assert(biasedLogarithm >= 0);
	int decimalExponent = (int)((uint32_t)biasedLogarithm >> FL_FLOAT_STRING_LOG10_2_SHIFT) - FL_DOUBLE_STRING_DECIMAL_EXPONENT_BIAS;
	assert(decimalExponent >= FL_DOUBLE_STRING_MIN_DECIMAL_EXPONENT && decimalExponent <= FL_DOUBLE_STRING_MAX_DECIMAL_EXPONENT);
	return decimalExponent;
}

// Returns binaryExponent + floor(log2(10^-powerExponent)) + 1. The value
// multiplied by the power of ten is binarySignificand * 2^binaryExponent *
// 10^-powerExponent, and the returned exponent shift places its binary point
// relative to the most significant bit of the significand of the power.
static int FlDoubleStringComputeExponentShift(int binaryExponent, int powerExponent)
{
	assert(binaryExponent >= FL_DOUBLE_STRING_MIN_BINARY_EXPONENT && binaryExponent <= FL_DOUBLE_STRING_MAX_BINARY_EXPONENT);
	assert(-powerExponent >= FL_DOUBLE_STRING_MIN_POWER_OF_TEN && -powerExponent <= FL_DOUBLE_STRING_MAX_POWER_OF_TEN);
	int32_t biasedLogarithm = (int32_t)(-powerExponent) * FL_FLOAT_STRING_LOG2_10_MULTIPLIER + ((int32_t)FL_DOUBLE_STRING_POWER_EXPONENT_BIAS << FL_FLOAT_STRING_LOG2_10_SHIFT);
	assert(biasedLogarithm >= 0);
	// floor(log2(10^-powerExponent))
	int powerBinaryExponent = (int)((uint32_t)biasedLogarithm >> FL_FLOAT_STRING_LOG2_10_SHIFT) - FL_DOUBLE_STRING_POWER_EXPONENT_BIAS;
	return binaryExponent + powerBinaryExponent + 1;
}

// Returns the power of ten 10^exponent.
static const FlFloatStringPowerOfTen* FlDoubleStringGetPowerOfTen(int exponent)
{
	assert(exponent >= FL_DOUBLE_STRING_MIN_POWER_OF_TEN && exponent <= FL_DOUBLE_STRING_MAX_POWER_OF_TEN);
	return &FlDoubleStringPowersOfTen[exponent - FL_DOUBLE_STRING_MIN_POWER_OF_TEN];
}

// Converts binarySignificand * 2^(rawExponent - FL_DOUBLE_STRING_EXPONENT_OFFSET)
// to its shortest decimal representation. Both neighbouring doubles must be at
// the same distance from the value. The binary significand must not be zero
// and must include the implicit bit, unless the number is subnormal.
static FlDoubleStringDecimal FlDoubleStringToDecimalRegular(uint64_t binarySignificand, int rawExponent)
{
	assert(binarySignificand != 0 && binarySignificand < (FL_DOUBLE_STRING_IMPLICIT_BIT << 1));
	int binaryExponent = rawExponent - FL_DOUBLE_STRING_EXPONENT_OFFSET;
	int decimalExponent = FlDoubleStringComputeDecimalExponent(binaryExponent, 1);
	int shift = FlDoubleStringComputeExponentShift(binaryExponent, decimalExponent + 1) + FL_DOUBLE_STRING_REGULAR_EXTRA_SHIFT;
	assert(shift >= FL_DOUBLE_STRING_REGULAR_MIN_SHIFT && shift <= FL_DOUBLE_STRING_REGULAR_MAX_SHIFT);

	// The value scaled by 10^(-decimalExponent - 1) as a fixed-point number
	// with 64 fractional bits. The integral part has 15 or 16 decimal digits
	// for a normal double.
	const FlFloatStringPowerOfTen* power = FlDoubleStringGetPowerOfTen(-decimalExponent - 1);
	FlDoubleStringUnsigned128 product = FlDoubleStringMultiplyPowerOfTen(power, binarySignificand << shift);
	uint64_t integral = product.high >> FL_DOUBLE_STRING_REGULAR_EXTRA_SHIFT;
	uint64_t fractional = (product.high << (FL_FLOAT_STRING_UINT64_BIT_COUNT - FL_DOUBLE_STRING_REGULAR_EXTRA_SHIFT)) | (product.low >> FL_DOUBLE_STRING_REGULAR_EXTRA_SHIFT);

	// Half of the distance to the neighbouring doubles in the same scale.
	// The interval of decimals that round to the double includes its end
	// points only when the binary significand is even.
	uint64_t isEven = 1 - (binarySignificand & 1);
	uint64_t halfUnitInLastPlace = (power->high >> (FL_DOUBLE_STRING_REGULAR_EXTRA_SHIFT + 1 - shift)) + isEven;
	uint64_t roundUp = (fractional + halfUnitInLastPlace < fractional) ? 1 : 0;
	uint64_t roundDown = (halfUnitInLastPlace > fractional) ? 1 : 0;

	// The extra digit is the fractional part rounded to the nearest digit.
	uint64_t roundingBias = FL_DOUBLE_STRING_DIGIT_ROUNDING_BIAS;
	if (fractional > FL_DOUBLE_STRING_MIDDLE_FRACTION_LOWER_LIMIT && fractional <= FL_DOUBLE_STRING_MIDDLE_FRACTION_UPPER_LIMIT)
	{
		roundingBias = FL_DOUBLE_STRING_MIDDLE_DIGIT_ROUNDING_BIAS;
	}
	uint32_t lastDigit = FlFloatStringMultiplyByTenAddHigh64(fractional, roundingBias);
	if (roundUp | roundDown)
	{
		lastDigit = 0;
	}
	assert(lastDigit < FL_FLOAT_STRING_DECIMAL_BASE);

	FlDoubleStringDecimal decimal;
	decimal.significand = integral + roundUp;
	decimal.exponent = decimalExponent;
	decimal.lastDigit = lastDigit;
	assert(decimal.significand < FL_DOUBLE_STRING_POWER_OF_TEN_16);
	assert(decimal.significand >= FL_DOUBLE_STRING_POWER_OF_TEN_14 || binarySignificand < FL_DOUBLE_STRING_IMPLICIT_BIT);
	return decimal;
}

// Converts 2^(rawExponent - FL_DOUBLE_STRING_EXPONENT_OFFSET + FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT)
// to its shortest decimal representation. This is the case of a normal double
// with all significand bits zero, whose lower neighbour is at half the
// distance of the upper neighbour.
static FlDoubleStringDecimal FlDoubleStringToDecimalIrregular(int rawExponent)
{
	int binaryExponent = rawExponent - FL_DOUBLE_STRING_EXPONENT_OFFSET;
	int decimalExponent = FlDoubleStringComputeDecimalExponent(binaryExponent, 0);
	int exponentShift = FlDoubleStringComputeExponentShift(binaryExponent, decimalExponent + 1);
	assert(exponentShift >= FL_DOUBLE_STRING_IRREGULAR_MIN_SHIFT && exponentShift <= FL_DOUBLE_STRING_IRREGULAR_MAX_SHIFT);

	// The binary significand is the implicit bit alone, so the value scaled by
	// 10^(-decimalExponent - 1) is the 128-bit power of ten shifted. The
	// fractional part has 64 bits.
	const FlFloatStringPowerOfTen* power = FlDoubleStringGetPowerOfTen(-decimalExponent - 1);
	int fractionShift = exponentShift + FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT;
	uint64_t fractional = (power->high << fractionShift) | (power->low >> (FL_FLOAT_STRING_UINT64_BIT_COUNT - fractionShift));

	// Half of the distance to the upper neighbour. Half of the distance to
	// the lower neighbour is half of that. The integral part is the value,
	// which is 2^(FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT + 1) times the half distance.
	uint64_t halfUnitInLastPlace = power->high >> (1 - exponentShift);
	uint64_t integral = halfUnitInLastPlace >> FL_DOUBLE_STRING_IRREGULAR_INTEGRAL_SHIFT;
	uint64_t roundUp = (halfUnitInLastPlace > UINT64_MAX - fractional) ? 1 : 0;
	uint64_t roundDown = ((halfUnitInLastPlace >> 1) > fractional) ? 1 : 0;

	// The extra digit is the fractional part rounded to the nearest digit,
	// but not below the lower end of the interval of decimals that round to
	// the double. The fractional part of a power of two can only be exactly
	// halfway between two digits at 2.5, which is rounded down to the even digit.
	uint32_t lastDigit = FlFloatStringMultiplyByTenAddHigh64(fractional, FL_DOUBLE_STRING_DIGIT_ROUNDING_BIAS);
	uint32_t lowestDigit = (uint32_t)FlFloatStringMultiplyHigh64(fractional - (halfUnitInLastPlace >> 1), FL_FLOAT_STRING_DECIMAL_BASE) + 1;
	if (lastDigit < lowestDigit)
	{
		lastDigit = lowestDigit;
	}
	if (roundUp | roundDown)
	{
		lastDigit = 0;
	}
	assert(lastDigit < FL_FLOAT_STRING_DECIMAL_BASE);

	FlDoubleStringDecimal decimal;
	decimal.significand = integral + roundUp;
	decimal.exponent = decimalExponent;
	decimal.lastDigit = lastDigit;
	assert(decimal.significand >= FL_DOUBLE_STRING_POWER_OF_TEN_14 && decimal.significand < FL_DOUBLE_STRING_POWER_OF_TEN_16);
	return decimal;
}

// Compares the exact value of binarySignificand * 2^binaryExponent with the
// decimal number decimalSignificand * 10^decimalExponent. Returns a negative
// value when the binary value is less than the decimal number, zero when
// they are equal and a positive value when the binary value is greater.
// The binary significand and exponent must be those of a finite nonzero
// double. The decimal significand must not be zero and must be less than
// 10^17. Each of the two values must be less than ten times the other, which
// keeps both within the big decimal number.
static int FlDoubleStringCompareDoubleToDecimal(uint64_t binarySignificand, int binaryExponent, uint64_t decimalSignificand, int decimalExponent)
{
	assert(binarySignificand != 0 && binarySignificand < (FL_DOUBLE_STRING_IMPLICIT_BIT << 1));
	assert(binaryExponent >= FL_DOUBLE_STRING_MIN_BINARY_EXPONENT && binaryExponent <= FL_DOUBLE_STRING_MAX_BINARY_EXPONENT);
	assert(decimalSignificand != 0 && decimalSignificand < FL_DOUBLE_STRING_POWER_OF_TEN_17);

	// Both values as an integer times a power of ten.
	FlDoubleStringBigDecimal binaryValue;
	int binaryValueDecimalExponent = FlDoubleStringBinaryToBigDecimal(binarySignificand, binaryExponent, &binaryValue);
	FlDoubleStringBigDecimal decimalValue;
	FlDoubleStringSetBigDecimal(decimalSignificand, &decimalValue);

	// The value with the greater power of ten is multiplied by the quotient
	// of the two powers, so that both are integers times the same power of ten.
	if (decimalExponent >= binaryValueDecimalExponent)
	{
		FlDoubleStringMultiplyBigDecimalByPower(&decimalValue, FL_FLOAT_STRING_DECIMAL_BASE, decimalExponent - binaryValueDecimalExponent);
	}
	else
	{
		FlDoubleStringMultiplyBigDecimalByPower(&binaryValue, FL_FLOAT_STRING_DECIMAL_BASE, binaryValueDecimalExponent - decimalExponent);
	}
	return FlDoubleStringCompareBigDecimals(&binaryValue, &decimalValue);
}

// Powers of ten from 10^0 to 10^16.
static const uint64_t FlDoubleStringSmallPowersOfTen[FL_DOUBLE_STRING_MAX_DIGIT_COUNT] = {
	1ull, FL_DOUBLE_STRING_POWER_OF_TEN_1, FL_DOUBLE_STRING_POWER_OF_TEN_2, FL_DOUBLE_STRING_POWER_OF_TEN_3,
	FL_DOUBLE_STRING_POWER_OF_TEN_4, FL_DOUBLE_STRING_POWER_OF_TEN_5, FL_DOUBLE_STRING_POWER_OF_TEN_6,
	FL_DOUBLE_STRING_POWER_OF_TEN_7, FL_DOUBLE_STRING_POWER_OF_TEN_8, FL_DOUBLE_STRING_POWER_OF_TEN_9,
	FL_DOUBLE_STRING_POWER_OF_TEN_10, FL_DOUBLE_STRING_POWER_OF_TEN_11, FL_DOUBLE_STRING_POWER_OF_TEN_12,
	FL_DOUBLE_STRING_POWER_OF_TEN_13, FL_DOUBLE_STRING_POWER_OF_TEN_14, FL_DOUBLE_STRING_POWER_OF_TEN_15,
	FL_DOUBLE_STRING_POWER_OF_TEN_16 };

// Returns the number divided by 10^exponent rounded down. The exponent must
// be from 1 to 16. Every case divides by a constant, so that the compiler can
// replace the division with a multiplication by the reciprocal of the
// divisor, which is several times faster than dividing by a variable.
static uint64_t FlDoubleStringDivideByPowerOfTen(uint64_t number, int exponent)
{
	assert(exponent >= 1 && exponent < FL_DOUBLE_STRING_MAX_DIGIT_COUNT);
	uint64_t quotient = 0;
	switch (exponent)
	{
	case 1:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_1;
		break;
	case 2:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_2;
		break;
	case 3:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_3;
		break;
	case 4:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_4;
		break;
	case 5:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_5;
		break;
	case 6:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_6;
		break;
	case 7:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_7;
		break;
	case 8:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_8;
		break;
	case 9:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_9;
		break;
	case 10:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_10;
		break;
	case 11:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_11;
		break;
	case 12:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_12;
		break;
	case 13:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_13;
		break;
	case 14:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_14;
		break;
	case 15:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_15;
		break;
	case 16:
		quotient = number / FL_DOUBLE_STRING_POWER_OF_TEN_16;
		break;
	default:
		FL_FLOAT_STRING_UNREACHABLE();
	}
	return quotient;
}

// Rounds the exact value of the double binarySignificand * 2^binaryExponent
// to the given number of significant decimal digits. The value is rounded to
// the nearest decimal number and a value exactly halfway between two decimal
// numbers is rounded to the one with the even last digit.
//
// The shortest decimal representation of the double is given as a number of
// 17 digits with a nonzero first digit,
// seventeenDigits * 10^seventeenDigitsExponent. The precision must be from
// FL_DOUBLE_STRING_MIN_PRECISION to FL_DOUBLE_STRING_SIXTEEN_DIGIT_COUNT.
//
// Returns the rounded number as a number of 16 digits with a nonzero first
// digit, or as 10^16 when the value was rounded up to the next power of ten.
// The value of the rounded number is the returned number times
// 10^(seventeenDigitsExponent + 1).
//
// The shortest representation is rounded instead of the exact value. When it
// has at most precision digits, nothing is removed and it is returned as it
// is. Otherwise a halfway point between two decimal numbers of precision
// digits has at most as many digits as the shortest representation has. If
// such a point was at the exact value or between the exact value and the
// shortest representation, it would convert back to the same double and be
// closer to the exact value. That is not possible, because the shortest
// representation is the closest of the shortest decimal numbers that convert
// back to the double. The exact value and the shortest representation are
// therefore rounded in the same direction, unless the shortest representation
// is itself a halfway point. In that case the exact value is compared with it.
static uint64_t FlDoubleStringRoundToPrecision(uint64_t seventeenDigits, int seventeenDigitsExponent, int precision, uint64_t binarySignificand, int binaryExponent)
{
	assert(seventeenDigits >= FL_DOUBLE_STRING_POWER_OF_TEN_16 && seventeenDigits < FL_DOUBLE_STRING_POWER_OF_TEN_17);
	assert(precision >= FL_DOUBLE_STRING_MIN_PRECISION && precision <= FL_DOUBLE_STRING_SIXTEEN_DIGIT_COUNT);
	// The first precision digits and the digits after them.
	int removedDigitCount = FL_DOUBLE_STRING_MAX_DIGIT_COUNT - precision;
	uint64_t divisor = FlDoubleStringSmallPowersOfTen[removedDigitCount];
	uint64_t quotient = FlDoubleStringDivideByPowerOfTen(seventeenDigits, removedDigitCount);
	uint64_t remainder = seventeenDigits - quotient * divisor;
	uint64_t half = divisor >> 1;
	uint64_t roundUp;
	if (remainder != half)
	{
		roundUp = (remainder > half) ? 1u : 0u;
	}
	else
	{
		int comparison = FlDoubleStringCompareDoubleToDecimal(binarySignificand, binaryExponent, seventeenDigits, seventeenDigitsExponent);
		if (comparison != 0)
		{
			roundUp = (comparison > 0) ? 1u : 0u;
		}
		else
		{
			// The exact value is the halfway point. The even one of the quotient and the quotient plus one is selected.
			roundUp = quotient & 1;
		}
	}
	return (quotient + roundUp) * FlDoubleStringSmallPowersOfTen[FL_DOUBLE_STRING_SIXTEEN_DIGIT_COUNT - precision];
}

size_t FlDoubleToString(_In_ double value, _In_ _In_range_(>, 0) int precision, _Out_writes_to_(FL_DOUBLE_STRING_MAX_LENGTH, return) char* buffer)
{
	// A precision that is not valid is handled as the smallest valid precision.
	assert(precision >= FL_DOUBLE_STRING_MIN_PRECISION);
	int digitLimit = (precision < FL_DOUBLE_STRING_MIN_PRECISION) ? FL_DOUBLE_STRING_MIN_PRECISION : precision;

	uint64_t bits;
	memcpy(&bits, &value, sizeof(bits));
	size_t signLength = (size_t)(bits >> FL_DOUBLE_STRING_SIGN_SHIFT);
	uint32_t rawExponent = (uint32_t)(bits >> FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT) & FL_DOUBLE_STRING_RAW_EXPONENT_MASK;
	uint64_t rawSignificand = bits & FL_DOUBLE_STRING_RAW_SIGNIFICAND_MASK;

	if (rawExponent == FL_DOUBLE_STRING_RAW_EXPONENT_SPECIAL)
	{
		if (rawSignificand != 0)
		{
			memcpy(buffer, "nan", FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH);
			return FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH;
		}
		buffer[0] = '-';
		memcpy(buffer + signLength, "inf", FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH);
		return signLength + FL_FLOAT_STRING_SPECIAL_TEXT_LENGTH;
	}

	// The sign is overwritten by the first character of the number when the value is not negative.
	buffer[0] = '-';
	char* text = buffer + signLength;

	if (rawExponent == 0 && rawSignificand == 0)
	{
		text[0] = '0';
		return signLength + 1;
	}

	// The double is binarySignificand * 2^binaryExponent, where a subnormal
	// number has no implicit bit and the exponent of the smallest normal numbers.
	uint64_t binarySignificand = rawSignificand;
	int binaryExponent = FL_DOUBLE_STRING_RAW_EXPONENT_SUBNORMAL - FL_DOUBLE_STRING_EXPONENT_OFFSET;
	FlDoubleStringDecimal decimal;
	if (rawExponent != 0)
	{
		binarySignificand |= FL_DOUBLE_STRING_IMPLICIT_BIT;
		binaryExponent = (int)rawExponent - FL_DOUBLE_STRING_EXPONENT_OFFSET;
		if (rawSignificand != 0)
		{
			decimal = FlDoubleStringToDecimalRegular(binarySignificand, (int)rawExponent);
		}
		else
		{
			decimal = FlDoubleStringToDecimalIrregular((int)rawExponent);
		}
	}
	else
	{
		decimal = FlDoubleStringToDecimalRegular(rawSignificand, FL_DOUBLE_STRING_RAW_EXPONENT_SUBNORMAL);
	}

	// The significant digits as a 16 digit number with a nonzero first digit
	// and an optional seventeenth digit, which is zero when it is not
	// present, and the decimal exponent of the first digit. The significand of
	// a normal double has 15 or 16 digits. A subnormal number has fewer
	// significant bits, so its shortest decimal may have fewer digits, and
	// its digits are moved up to the first of the 16 digits.
	uint64_t sixteenDigits;
	uint32_t seventeenthDigit;
	int decimalExponent = decimal.exponent + FL_DOUBLE_STRING_FIRST_DIGIT_EXPONENT_OFFSET;
	if (decimal.significand >= FL_DOUBLE_STRING_POWER_OF_TEN_15)
	{
		sixteenDigits = decimal.significand;
		seventeenthDigit = decimal.lastDigit;
		decimalExponent++;
	}
	else
	{
		sixteenDigits = decimal.significand * FL_FLOAT_STRING_DECIMAL_BASE + decimal.lastDigit;
		seventeenthDigit = 0;
		assert(sixteenDigits != 0);
		for (int i = 0; i < FL_DOUBLE_STRING_SUBNORMAL_SCALING_LIMIT && sixteenDigits < FL_DOUBLE_STRING_POWER_OF_TEN_15; i++)
		{
			sixteenDigits *= FL_FLOAT_STRING_DECIMAL_BASE;
			decimalExponent--;
		}
	}
	assert(sixteenDigits >= FL_DOUBLE_STRING_POWER_OF_TEN_15 && sixteenDigits < FL_DOUBLE_STRING_POWER_OF_TEN_16);
	assert(seventeenthDigit < FL_FLOAT_STRING_DECIMAL_BASE);

	if (digitLimit < FL_DOUBLE_STRING_MAX_DIGIT_COUNT)
	{
		// The digits are the shortest representation as a 17 digit number,
		// whose last digit is 16 places below the first digit.
		uint64_t seventeenDigits = sixteenDigits * FL_FLOAT_STRING_DECIMAL_BASE + seventeenthDigit;
		int seventeenDigitsExponent = decimalExponent - (FL_DOUBLE_STRING_MAX_DIGIT_COUNT - 1);
		sixteenDigits = FlDoubleStringRoundToPrecision(seventeenDigits, seventeenDigitsExponent, digitLimit, binarySignificand, binaryExponent);
		seventeenthDigit = 0;
		if (sixteenDigits == FL_DOUBLE_STRING_POWER_OF_TEN_16)
		{
			// The value was rounded up to the next power of ten.
			sixteenDigits = FL_DOUBLE_STRING_POWER_OF_TEN_15;
			decimalExponent++;
		}
		assert(sixteenDigits >= FL_DOUBLE_STRING_POWER_OF_TEN_15 && sixteenDigits < FL_DOUBLE_STRING_POWER_OF_TEN_16);
	}

	// The 16 digits as characters in two integers of eight characters each.
	// The least significant bit is set before counting, so that the count is
	// defined for every input. It does not change the result, because the
	// first digit is not zero.
	uint32_t firstEightDigits = (uint32_t)(sixteenDigits / FL_DOUBLE_STRING_POWER_OF_TEN_8);
	uint32_t lastEightDigits = (uint32_t)(sixteenDigits - (uint64_t)firstEightDigits * FL_DOUBLE_STRING_POWER_OF_TEN_8);
	uint64_t firstDigitValues = FlFloatStringEncodeEightDigits(firstEightDigits);
	uint64_t lastDigitValues = FlFloatStringEncodeEightDigits(lastEightDigits);
	uint64_t firstCharacters = firstDigitValues + FL_FLOAT_STRING_ASCII_ZEROS;
	uint64_t lastCharacters = lastDigitValues + FL_FLOAT_STRING_ASCII_ZEROS;
	char seventeenthCharacter = (char)('0' + seventeenthDigit);
	int digitCount = FL_DOUBLE_STRING_MAX_DIGIT_COUNT;
	if (seventeenthDigit == 0)
	{
		if (lastDigitValues != 0)
		{
			digitCount = FL_DOUBLE_STRING_SIXTEEN_DIGIT_COUNT - (FlFloatStringCountLeadingZeroBits64(lastDigitValues) / FL_FLOAT_STRING_BITS_PER_CHARACTER);
		}
		else
		{
			digitCount = FL_FLOAT_STRING_EIGHT_DIGIT_COUNT - (FlFloatStringCountLeadingZeroBits64(firstDigitValues | 1) / FL_FLOAT_STRING_BITS_PER_CHARACTER);
		}
	}
	assert(digitCount >= 1 && digitCount <= FL_DOUBLE_STRING_MAX_DIGIT_COUNT);

	size_t length;
	if (decimalExponent >= 0 && decimalExponent <= FL_DOUBLE_STRING_MAX_FIXED_EXPONENT)
	{
		// Fixed notation with at least one digit before the decimal point.
		// The 17 digits are written one character after the beginning, the
		// integer digits are moved to the beginning and the decimal point is
		// written after them. When there is no fraction, the zero digits pad
		// the integer and the decimal point is left beyond the returned length.
		int integerDigitCount = decimalExponent + 1;
		memcpy(text + 1, &firstCharacters, sizeof(firstCharacters));
		memcpy(text + 1 + FL_FLOAT_STRING_EIGHT_DIGIT_COUNT, &lastCharacters, sizeof(lastCharacters));
		text[1 + FL_DOUBLE_STRING_SIXTEEN_DIGIT_COUNT] = seventeenthCharacter;
		memmove(text, text + 1, (size_t)integerDigitCount);
		text[integerDigitCount] = '.';
		length = (size_t)((digitCount > integerDigitCount) ? (digitCount + 1) : integerDigitCount);
	}
	else if (decimalExponent >= FL_DOUBLE_STRING_MIN_FIXED_EXPONENT && decimalExponent < 0)
	{
		// Fixed notation with a zero before the decimal point.
		uint64_t zeroPointPrefix = FL_FLOAT_STRING_ZERO_POINT_PREFIX;
		int digitOffset = 1 - decimalExponent;
		memcpy(text, &zeroPointPrefix, sizeof(zeroPointPrefix));
		memcpy(text + digitOffset, &firstCharacters, sizeof(firstCharacters));
		memcpy(text + digitOffset + FL_FLOAT_STRING_EIGHT_DIGIT_COUNT, &lastCharacters, sizeof(lastCharacters));
		text[digitOffset + FL_DOUBLE_STRING_SIXTEEN_DIGIT_COUNT] = seventeenthCharacter;
		length = (size_t)(digitOffset + digitCount);
	}
	else
	{
		// Scientific notation. The digits are written after the position of
		// the decimal point and the first digit is then moved before it.
		// The exponent overwrites the decimal point when there is one digit.
		memcpy(text + 1, &firstCharacters, sizeof(firstCharacters));
		memcpy(text + 1 + FL_FLOAT_STRING_EIGHT_DIGIT_COUNT, &lastCharacters, sizeof(lastCharacters));
		text[1 + FL_DOUBLE_STRING_SIXTEEN_DIGIT_COUNT] = seventeenthCharacter;
		text[0] = (char)firstCharacters;
		text[1] = '.';
		size_t exponentOffset = (size_t)(digitCount + ((digitCount > 1) ? 1 : 0));
		uint32_t exponentMagnitude = (uint32_t)((decimalExponent < 0) ? -decimalExponent : decimalExponent);
		assert(exponentMagnitude < FL_FLOAT_STRING_DECIMAL_BASE * FL_FLOAT_STRING_ONE_HUNDRED);
		text[exponentOffset] = 'e';
		text[exponentOffset + 1] = (decimalExponent < 0) ? '-' : '+';
		size_t exponentDigitOffset = exponentOffset + FL_DOUBLE_STRING_EXPONENT_PREFIX_LENGTH;
		uint32_t lastTwoExponentDigits = exponentMagnitude;
		if (exponentMagnitude >= FL_DOUBLE_STRING_THREE_DIGIT_EXPONENT)
		{
			uint32_t exponentHundreds = exponentMagnitude / FL_FLOAT_STRING_ONE_HUNDRED;
			text[exponentDigitOffset] = (char)('0' + exponentHundreds);
			exponentDigitOffset++;
			lastTwoExponentDigits = exponentMagnitude - exponentHundreds * FL_FLOAT_STRING_ONE_HUNDRED;
		}
		uint32_t exponentTens = lastTwoExponentDigits / FL_FLOAT_STRING_DECIMAL_BASE;
		uint32_t exponentOnes = lastTwoExponentDigits - exponentTens * FL_FLOAT_STRING_DECIMAL_BASE;
		text[exponentDigitOffset] = (char)('0' + exponentTens);
		text[exponentDigitOffset + 1] = (char)('0' + exponentOnes);
		length = exponentDigitOffset + FL_DOUBLE_STRING_MIN_EXPONENT_DIGIT_COUNT;
	}

	assert(length != 0 && signLength + length <= FL_DOUBLE_STRING_MAX_LENGTH);
	return signLength + length;
}

// String to double conversion. The steps of the algorithm are described in the
// description at the beginning of the double precision part of this file.

#define FL_DOUBLE_STRING_SIGN_BIT 0x8000000000000000ull
// The bits of positive infinity.
#define FL_DOUBLE_STRING_INFINITY_BITS 0x7FF0000000000000ull
// The bits of the double returned for a string that is not a number: a positive quiet NaN without a payload.
#define FL_DOUBLE_STRING_QUIET_NAN_BITS 0x7FF8000000000000ull
// The raw exponent of a normal double is its binary exponent plus this bias.
#define FL_DOUBLE_STRING_EXPONENT_BIAS 1023

// The range of the table of powers of ten of the string to double conversion.
// A decimal with a nonzero 64-bit significand and a smaller exponent is less
// than half of the smallest double (2^64 * 10^-343 < 2^-1075), and one with a
// larger exponent is greater than every finite double.
#define FL_DOUBLE_STRING_PARSE_MIN_POWER_OF_TEN (-342)
#define FL_DOUBLE_STRING_PARSE_MAX_POWER_OF_TEN 308
#define FL_DOUBLE_STRING_PARSE_POWER_OF_TEN_COUNT 651

// floor(log2(10^exponent)) is computed with FL_FLOAT_STRING_PARSE_LOG2_10_MULTIPLIER
// and FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT. This is exact for all exponents in
// the range of the table.
// Added before the shift and subtracted after it, so that a negative value is never shifted.
#define FL_DOUBLE_STRING_PARSE_LOG2_10_BIAS 1137

// The bits of the upper half of the product that are below the used bits.
// Only when all of them are ones can the lower half of the power of ten
// change the used bits.
#define FL_DOUBLE_STRING_PARSE_PRECISION_MASK (UINT64_MAX >> (FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT + FL_FLOAT_STRING_PARSE_EXTRA_BIT_COUNT))
// Number of bits the upper half of the product is shifted to the right, when
// its most significant bit is zero, to get the significand with the implicit
// bit and the rounding bit.
#define FL_DOUBLE_STRING_PARSE_SIGNIFICAND_SHIFT (FL_FLOAT_STRING_UINT64_BIT_COUNT - FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT - FL_FLOAT_STRING_PARSE_EXTRA_BIT_COUNT)
// A decimal of at most 19 digits can be exactly halfway between two adjacent
// doubles only when its exponent is in this range.
#define FL_DOUBLE_STRING_PARSE_MIN_TIE_EXPONENT (-4)
#define FL_DOUBLE_STRING_PARSE_MAX_TIE_EXPONENT 23

FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_PARSE_MAX_POWER_OF_TEN - FL_DOUBLE_STRING_PARSE_MIN_POWER_OF_TEN + 1 == FL_DOUBLE_STRING_PARSE_POWER_OF_TEN_COUNT, FlDoubleStringAssertParsePowerOfTenCount);
// The biased logarithm must not be negative for the smallest exponent of the
// table and must not overflow a 32-bit integer for the largest one.
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_PARSE_MIN_POWER_OF_TEN * FL_FLOAT_STRING_PARSE_LOG2_10_MULTIPLIER + (FL_DOUBLE_STRING_PARSE_LOG2_10_BIAS << FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT) >= 0, FlDoubleStringAssertParseLogarithmBias);
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_PARSE_MAX_POWER_OF_TEN * FL_FLOAT_STRING_PARSE_LOG2_10_MULTIPLIER + (FL_DOUBLE_STRING_PARSE_LOG2_10_BIAS << FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT) <= INT32_MAX, FlDoubleStringAssertParseLogarithmRange);
// The significand of a scanned decimal is at least 10^18 when it holds the first 19 of more significant digits.
FL_FLOAT_STRING_STATIC_ASSERT(FL_FLOAT_STRING_MIN_EXACT_DIGIT_INTEGER == FL_DOUBLE_STRING_POWER_OF_TEN_17 * FL_FLOAT_STRING_DECIMAL_BASE, FlDoubleStringAssertParseMinExactDigitInteger);
// The significand with the implicit bit and the rounding bit fits in the upper half of the product.
FL_FLOAT_STRING_STATIC_ASSERT(FL_DOUBLE_STRING_PARSE_SIGNIFICAND_SHIFT > 0, FlDoubleStringAssertParseSignificandShift);

// Powers of ten from 10^-342 to 10^308 as the most significant 128 bits of
// their significands, with the rounding that the Eisel-Lemire algorithm
// requires: the powers from 10^-27 to 10^-1 are rounded up and
// the other powers that are not exact are rounded down. This
// differs from the rounding of FlDoubleStringPowersOfTen, and the range is
// different, so the two tables can not be shared.
static const FlFloatStringPowerOfTen FlDoubleStringParsePowersOfTen[FL_DOUBLE_STRING_PARSE_POWER_OF_TEN_COUNT] = {
	{ 0xEEF453D6923BD65Aull, 0x113FAA2906A13B3Full }, // 10^-342
	{ 0x9558B4661B6565F8ull, 0x4AC7CA59A424C507ull }, // 10^-341
	{ 0xBAAEE17FA23EBF76ull, 0x5D79BCF00D2DF649ull }, // 10^-340
	{ 0xE95A99DF8ACE6F53ull, 0xF4D82C2C107973DCull }, // 10^-339
	{ 0x91D8A02BB6C10594ull, 0x79071B9B8A4BE869ull }, // 10^-338
	{ 0xB64EC836A47146F9ull, 0x9748E2826CDEE284ull }, // 10^-337
	{ 0xE3E27A444D8D98B7ull, 0xFD1B1B2308169B25ull }, // 10^-336
	{ 0x8E6D8C6AB0787F72ull, 0xFE30F0F5E50E20F7ull }, // 10^-335
	{ 0xB208EF855C969F4Full, 0xBDBD2D335E51A935ull }, // 10^-334
	{ 0xDE8B2B66B3BC4723ull, 0xAD2C788035E61382ull }, // 10^-333
	{ 0x8B16FB203055AC76ull, 0x4C3BCB5021AFCC31ull }, // 10^-332
	{ 0xADDCB9E83C6B1793ull, 0xDF4ABE242A1BBF3Dull }, // 10^-331
	{ 0xD953E8624B85DD78ull, 0xD71D6DAD34A2AF0Dull }, // 10^-330
	{ 0x87D4713D6F33AA6Bull, 0x8672648C40E5AD68ull }, // 10^-329
	{ 0xA9C98D8CCB009506ull, 0x680EFDAF511F18C2ull }, // 10^-328
	{ 0xD43BF0EFFDC0BA48ull, 0x0212BD1B2566DEF2ull }, // 10^-327
	{ 0x84A57695FE98746Dull, 0x014BB630F7604B57ull }, // 10^-326
	{ 0xA5CED43B7E3E9188ull, 0x419EA3BD35385E2Dull }, // 10^-325
	{ 0xCF42894A5DCE35EAull, 0x52064CAC828675B9ull }, // 10^-324
	{ 0x818995CE7AA0E1B2ull, 0x7343EFEBD1940993ull }, // 10^-323
	{ 0xA1EBFB4219491A1Full, 0x1014EBE6C5F90BF8ull }, // 10^-322
	{ 0xCA66FA129F9B60A6ull, 0xD41A26E077774EF6ull }, // 10^-321
	{ 0xFD00B897478238D0ull, 0x8920B098955522B4ull }, // 10^-320
	{ 0x9E20735E8CB16382ull, 0x55B46E5F5D5535B0ull }, // 10^-319
	{ 0xC5A890362FDDBC62ull, 0xEB2189F734AA831Dull }, // 10^-318
	{ 0xF712B443BBD52B7Bull, 0xA5E9EC7501D523E4ull }, // 10^-317
	{ 0x9A6BB0AA55653B2Dull, 0x47B233C92125366Eull }, // 10^-316
	{ 0xC1069CD4EABE89F8ull, 0x999EC0BB696E840Aull }, // 10^-315
	{ 0xF148440A256E2C76ull, 0xC00670EA43CA250Dull }, // 10^-314
	{ 0x96CD2A865764DBCAull, 0x380406926A5E5728ull }, // 10^-313
	{ 0xBC807527ED3E12BCull, 0xC605083704F5ECF2ull }, // 10^-312
	{ 0xEBA09271E88D976Bull, 0xF7864A44C633682Eull }, // 10^-311
	{ 0x93445B8731587EA3ull, 0x7AB3EE6AFBE0211Dull }, // 10^-310
	{ 0xB8157268FDAE9E4Cull, 0x5960EA05BAD82964ull }, // 10^-309
	{ 0xE61ACF033D1A45DFull, 0x6FB92487298E33BDull }, // 10^-308
	{ 0x8FD0C16206306BABull, 0xA5D3B6D479F8E056ull }, // 10^-307
	{ 0xB3C4F1BA87BC8696ull, 0x8F48A4899877186Cull }, // 10^-306
	{ 0xE0B62E2929ABA83Cull, 0x331ACDABFE94DE87ull }, // 10^-305
	{ 0x8C71DCD9BA0B4925ull, 0x9FF0C08B7F1D0B14ull }, // 10^-304
	{ 0xAF8E5410288E1B6Full, 0x07ECF0AE5EE44DD9ull }, // 10^-303
	{ 0xDB71E91432B1A24Aull, 0xC9E82CD9F69D6150ull }, // 10^-302
	{ 0x892731AC9FAF056Eull, 0xBE311C083A225CD2ull }, // 10^-301
	{ 0xAB70FE17C79AC6CAull, 0x6DBD630A48AAF406ull }, // 10^-300
	{ 0xD64D3D9DB981787Dull, 0x092CBBCCDAD5B108ull }, // 10^-299
	{ 0x85F0468293F0EB4Eull, 0x25BBF56008C58EA5ull }, // 10^-298
	{ 0xA76C582338ED2621ull, 0xAF2AF2B80AF6F24Eull }, // 10^-297
	{ 0xD1476E2C07286FAAull, 0x1AF5AF660DB4AEE1ull }, // 10^-296
	{ 0x82CCA4DB847945CAull, 0x50D98D9FC890ED4Dull }, // 10^-295
	{ 0xA37FCE126597973Cull, 0xE50FF107BAB528A0ull }, // 10^-294
	{ 0xCC5FC196FEFD7D0Cull, 0x1E53ED49A96272C8ull }, // 10^-293
	{ 0xFF77B1FCBEBCDC4Full, 0x25E8E89C13BB0F7Aull }, // 10^-292
	{ 0x9FAACF3DF73609B1ull, 0x77B191618C54E9ACull }, // 10^-291
	{ 0xC795830D75038C1Dull, 0xD59DF5B9EF6A2417ull }, // 10^-290
	{ 0xF97AE3D0D2446F25ull, 0x4B0573286B44AD1Dull }, // 10^-289
	{ 0x9BECCE62836AC577ull, 0x4EE367F9430AEC32ull }, // 10^-288
	{ 0xC2E801FB244576D5ull, 0x229C41F793CDA73Full }, // 10^-287
	{ 0xF3A20279ED56D48Aull, 0x6B43527578C1110Full }, // 10^-286
	{ 0x9845418C345644D6ull, 0x830A13896B78AAA9ull }, // 10^-285
	{ 0xBE5691EF416BD60Cull, 0x23CC986BC656D553ull }, // 10^-284
	{ 0xEDEC366B11C6CB8Full, 0x2CBFBE86B7EC8AA8ull }, // 10^-283
	{ 0x94B3A202EB1C3F39ull, 0x7BF7D71432F3D6A9ull }, // 10^-282
	{ 0xB9E08A83A5E34F07ull, 0xDAF5CCD93FB0CC53ull }, // 10^-281
	{ 0xE858AD248F5C22C9ull, 0xD1B3400F8F9CFF68ull }, // 10^-280
	{ 0x91376C36D99995BEull, 0x23100809B9C21FA1ull }, // 10^-279
	{ 0xB58547448FFFFB2Dull, 0xABD40A0C2832A78Aull }, // 10^-278
	{ 0xE2E69915B3FFF9F9ull, 0x16C90C8F323F516Cull }, // 10^-277
	{ 0x8DD01FAD907FFC3Bull, 0xAE3DA7D97F6792E3ull }, // 10^-276
	{ 0xB1442798F49FFB4Aull, 0x99CD11CFDF41779Cull }, // 10^-275
	{ 0xDD95317F31C7FA1Dull, 0x40405643D711D583ull }, // 10^-274
	{ 0x8A7D3EEF7F1CFC52ull, 0x482835EA666B2572ull }, // 10^-273
	{ 0xAD1C8EAB5EE43B66ull, 0xDA3243650005EECFull }, // 10^-272
	{ 0xD863B256369D4A40ull, 0x90BED43E40076A82ull }, // 10^-271
	{ 0x873E4F75E2224E68ull, 0x5A7744A6E804A291ull }, // 10^-270
	{ 0xA90DE3535AAAE202ull, 0x711515D0A205CB36ull }, // 10^-269
	{ 0xD3515C2831559A83ull, 0x0D5A5B44CA873E03ull }, // 10^-268
	{ 0x8412D9991ED58091ull, 0xE858790AFE9486C2ull }, // 10^-267
	{ 0xA5178FFF668AE0B6ull, 0x626E974DBE39A872ull }, // 10^-266
	{ 0xCE5D73FF402D98E3ull, 0xFB0A3D212DC8128Full }, // 10^-265
	{ 0x80FA687F881C7F8Eull, 0x7CE66634BC9D0B99ull }, // 10^-264
	{ 0xA139029F6A239F72ull, 0x1C1FFFC1EBC44E80ull }, // 10^-263
	{ 0xC987434744AC874Eull, 0xA327FFB266B56220ull }, // 10^-262
	{ 0xFBE9141915D7A922ull, 0x4BF1FF9F0062BAA8ull }, // 10^-261
	{ 0x9D71AC8FADA6C9B5ull, 0x6F773FC3603DB4A9ull }, // 10^-260
	{ 0xC4CE17B399107C22ull, 0xCB550FB4384D21D3ull }, // 10^-259
	{ 0xF6019DA07F549B2Bull, 0x7E2A53A146606A48ull }, // 10^-258
	{ 0x99C102844F94E0FBull, 0x2EDA7444CBFC426Dull }, // 10^-257
	{ 0xC0314325637A1939ull, 0xFA911155FEFB5308ull }, // 10^-256
	{ 0xF03D93EEBC589F88ull, 0x793555AB7EBA27CAull }, // 10^-255
	{ 0x96267C7535B763B5ull, 0x4BC1558B2F3458DEull }, // 10^-254
	{ 0xBBB01B9283253CA2ull, 0x9EB1AAEDFB016F16ull }, // 10^-253
	{ 0xEA9C227723EE8BCBull, 0x465E15A979C1CADCull }, // 10^-252
	{ 0x92A1958A7675175Full, 0x0BFACD89EC191EC9ull }, // 10^-251
	{ 0xB749FAED14125D36ull, 0xCEF980EC671F667Bull }, // 10^-250
	{ 0xE51C79A85916F484ull, 0x82B7E12780E7401Aull }, // 10^-249
	{ 0x8F31CC0937AE58D2ull, 0xD1B2ECB8B0908810ull }, // 10^-248
	{ 0xB2FE3F0B8599EF07ull, 0x861FA7E6DCB4AA15ull }, // 10^-247
	{ 0xDFBDCECE67006AC9ull, 0x67A791E093E1D49Aull }, // 10^-246
	{ 0x8BD6A141006042BDull, 0xE0C8BB2C5C6D24E0ull }, // 10^-245
	{ 0xAECC49914078536Dull, 0x58FAE9F773886E18ull }, // 10^-244
	{ 0xDA7F5BF590966848ull, 0xAF39A475506A899Eull }, // 10^-243
	{ 0x888F99797A5E012Dull, 0x6D8406C952429603ull }, // 10^-242
	{ 0xAAB37FD7D8F58178ull, 0xC8E5087BA6D33B83ull }, // 10^-241
	{ 0xD5605FCDCF32E1D6ull, 0xFB1E4A9A90880A64ull }, // 10^-240
	{ 0x855C3BE0A17FCD26ull, 0x5CF2EEA09A55067Full }, // 10^-239
	{ 0xA6B34AD8C9DFC06Full, 0xF42FAA48C0EA481Eull }, // 10^-238
	{ 0xD0601D8EFC57B08Bull, 0xF13B94DAF124DA26ull }, // 10^-237
	{ 0x823C12795DB6CE57ull, 0x76C53D08D6B70858ull }, // 10^-236
	{ 0xA2CB1717B52481EDull, 0x54768C4B0C64CA6Eull }, // 10^-235
	{ 0xCB7DDCDDA26DA268ull, 0xA9942F5DCF7DFD09ull }, // 10^-234
	{ 0xFE5D54150B090B02ull, 0xD3F93B35435D7C4Cull }, // 10^-233
	{ 0x9EFA548D26E5A6E1ull, 0xC47BC5014A1A6DAFull }, // 10^-232
	{ 0xC6B8E9B0709F109Aull, 0x359AB6419CA1091Bull }, // 10^-231
	{ 0xF867241C8CC6D4C0ull, 0xC30163D203C94B62ull }, // 10^-230
	{ 0x9B407691D7FC44F8ull, 0x79E0DE63425DCF1Dull }, // 10^-229
	{ 0xC21094364DFB5636ull, 0x985915FC12F542E4ull }, // 10^-228
	{ 0xF294B943E17A2BC4ull, 0x3E6F5B7B17B2939Dull }, // 10^-227
	{ 0x979CF3CA6CEC5B5Aull, 0xA705992CEECF9C42ull }, // 10^-226
	{ 0xBD8430BD08277231ull, 0x50C6FF782A838353ull }, // 10^-225
	{ 0xECE53CEC4A314EBDull, 0xA4F8BF5635246428ull }, // 10^-224
	{ 0x940F4613AE5ED136ull, 0x871B7795E136BE99ull }, // 10^-223
	{ 0xB913179899F68584ull, 0x28E2557B59846E3Full }, // 10^-222
	{ 0xE757DD7EC07426E5ull, 0x331AEADA2FE589CFull }, // 10^-221
	{ 0x9096EA6F3848984Full, 0x3FF0D2C85DEF7621ull }, // 10^-220
	{ 0xB4BCA50B065ABE63ull, 0x0FED077A756B53A9ull }, // 10^-219
	{ 0xE1EBCE4DC7F16DFBull, 0xD3E8495912C62894ull }, // 10^-218
	{ 0x8D3360F09CF6E4BDull, 0x64712DD7ABBBD95Cull }, // 10^-217
	{ 0xB080392CC4349DECull, 0xBD8D794D96AACFB3ull }, // 10^-216
	{ 0xDCA04777F541C567ull, 0xECF0D7A0FC5583A0ull }, // 10^-215
	{ 0x89E42CAAF9491B60ull, 0xF41686C49DB57244ull }, // 10^-214
	{ 0xAC5D37D5B79B6239ull, 0x311C2875C522CED5ull }, // 10^-213
	{ 0xD77485CB25823AC7ull, 0x7D633293366B828Bull }, // 10^-212
	{ 0x86A8D39EF77164BCull, 0xAE5DFF9C02033197ull }, // 10^-211
	{ 0xA8530886B54DBDEBull, 0xD9F57F830283FDFCull }, // 10^-210
	{ 0xD267CAA862A12D66ull, 0xD072DF63C324FD7Bull }, // 10^-209
	{ 0x8380DEA93DA4BC60ull, 0x4247CB9E59F71E6Dull }, // 10^-208
	{ 0xA46116538D0DEB78ull, 0x52D9BE85F074E608ull }, // 10^-207
	{ 0xCD795BE870516656ull, 0x67902E276C921F8Bull }, // 10^-206
	{ 0x806BD9714632DFF6ull, 0x00BA1CD8A3DB53B6ull }, // 10^-205
	{ 0xA086CFCD97BF97F3ull, 0x80E8A40ECCD228A4ull }, // 10^-204
	{ 0xC8A883C0FDAF7DF0ull, 0x6122CD128006B2CDull }, // 10^-203
	{ 0xFAD2A4B13D1B5D6Cull, 0x796B805720085F81ull }, // 10^-202
	{ 0x9CC3A6EEC6311A63ull, 0xCBE3303674053BB0ull }, // 10^-201
	{ 0xC3F490AA77BD60FCull, 0xBEDBFC4411068A9Cull }, // 10^-200
	{ 0xF4F1B4D515ACB93Bull, 0xEE92FB5515482D44ull }, // 10^-199
	{ 0x991711052D8BF3C5ull, 0x751BDD152D4D1C4Aull }, // 10^-198
	{ 0xBF5CD54678EEF0B6ull, 0xD262D45A78A0635Dull }, // 10^-197
	{ 0xEF340A98172AACE4ull, 0x86FB897116C87C34ull }, // 10^-196
	{ 0x9580869F0E7AAC0Eull, 0xD45D35E6AE3D4DA0ull }, // 10^-195
	{ 0xBAE0A846D2195712ull, 0x8974836059CCA109ull }, // 10^-194
	{ 0xE998D258869FACD7ull, 0x2BD1A438703FC94Bull }, // 10^-193
	{ 0x91FF83775423CC06ull, 0x7B6306A34627DDCFull }, // 10^-192
	{ 0xB67F6455292CBF08ull, 0x1A3BC84C17B1D542ull }, // 10^-191
	{ 0xE41F3D6A7377EECAull, 0x20CABA5F1D9E4A93ull }, // 10^-190
	{ 0x8E938662882AF53Eull, 0x547EB47B7282EE9Cull }, // 10^-189
	{ 0xB23867FB2A35B28Dull, 0xE99E619A4F23AA43ull }, // 10^-188
	{ 0xDEC681F9F4C31F31ull, 0x6405FA00E2EC94D4ull }, // 10^-187
	{ 0x8B3C113C38F9F37Eull, 0xDE83BC408DD3DD04ull }, // 10^-186
	{ 0xAE0B158B4738705Eull, 0x9624AB50B148D445ull }, // 10^-185
	{ 0xD98DDAEE19068C76ull, 0x3BADD624DD9B0957ull }, // 10^-184
	{ 0x87F8A8D4CFA417C9ull, 0xE54CA5D70A80E5D6ull }, // 10^-183
	{ 0xA9F6D30A038D1DBCull, 0x5E9FCF4CCD211F4Cull }, // 10^-182
	{ 0xD47487CC8470652Bull, 0x7647C3200069671Full }, // 10^-181
	{ 0x84C8D4DFD2C63F3Bull, 0x29ECD9F40041E073ull }, // 10^-180
	{ 0xA5FB0A17C777CF09ull, 0xF468107100525890ull }, // 10^-179
	{ 0xCF79CC9DB955C2CCull, 0x7182148D4066EEB4ull }, // 10^-178
	{ 0x81AC1FE293D599BFull, 0xC6F14CD848405530ull }, // 10^-177
	{ 0xA21727DB38CB002Full, 0xB8ADA00E5A506A7Cull }, // 10^-176
	{ 0xCA9CF1D206FDC03Bull, 0xA6D90811F0E4851Cull }, // 10^-175
	{ 0xFD442E4688BD304Aull, 0x908F4A166D1DA663ull }, // 10^-174
	{ 0x9E4A9CEC15763E2Eull, 0x9A598E4E043287FEull }, // 10^-173
	{ 0xC5DD44271AD3CDBAull, 0x40EFF1E1853F29FDull }, // 10^-172
	{ 0xF7549530E188C128ull, 0xD12BEE59E68EF47Cull }, // 10^-171
	{ 0x9A94DD3E8CF578B9ull, 0x82BB74F8301958CEull }, // 10^-170
	{ 0xC13A148E3032D6E7ull, 0xE36A52363C1FAF01ull }, // 10^-169
	{ 0xF18899B1BC3F8CA1ull, 0xDC44E6C3CB279AC1ull }, // 10^-168
	{ 0x96F5600F15A7B7E5ull, 0x29AB103A5EF8C0B9ull }, // 10^-167
	{ 0xBCB2B812DB11A5DEull, 0x7415D448F6B6F0E7ull }, // 10^-166
	{ 0xEBDF661791D60F56ull, 0x111B495B3464AD21ull }, // 10^-165
	{ 0x936B9FCEBB25C995ull, 0xCAB10DD900BEEC34ull }, // 10^-164
	{ 0xB84687C269EF3BFBull, 0x3D5D514F40EEA742ull }, // 10^-163
	{ 0xE65829B3046B0AFAull, 0x0CB4A5A3112A5112ull }, // 10^-162
	{ 0x8FF71A0FE2C2E6DCull, 0x47F0E785EABA72ABull }, // 10^-161
	{ 0xB3F4E093DB73A093ull, 0x59ED216765690F56ull }, // 10^-160
	{ 0xE0F218B8D25088B8ull, 0x306869C13EC3532Cull }, // 10^-159
	{ 0x8C974F7383725573ull, 0x1E414218C73A13FBull }, // 10^-158
	{ 0xAFBD2350644EEACFull, 0xE5D1929EF90898FAull }, // 10^-157
	{ 0xDBAC6C247D62A583ull, 0xDF45F746B74ABF39ull }, // 10^-156
	{ 0x894BC396CE5DA772ull, 0x6B8BBA8C328EB783ull }, // 10^-155
	{ 0xAB9EB47C81F5114Full, 0x066EA92F3F326564ull }, // 10^-154
	{ 0xD686619BA27255A2ull, 0xC80A537B0EFEFEBDull }, // 10^-153
	{ 0x8613FD0145877585ull, 0xBD06742CE95F5F36ull }, // 10^-152
	{ 0xA798FC4196E952E7ull, 0x2C48113823B73704ull }, // 10^-151
	{ 0xD17F3B51FCA3A7A0ull, 0xF75A15862CA504C5ull }, // 10^-150
	{ 0x82EF85133DE648C4ull, 0x9A984D73DBE722FBull }, // 10^-149
	{ 0xA3AB66580D5FDAF5ull, 0xC13E60D0D2E0EBBAull }, // 10^-148
	{ 0xCC963FEE10B7D1B3ull, 0x318DF905079926A8ull }, // 10^-147
	{ 0xFFBBCFE994E5C61Full, 0xFDF17746497F7052ull }, // 10^-146
	{ 0x9FD561F1FD0F9BD3ull, 0xFEB6EA8BEDEFA633ull }, // 10^-145
	{ 0xC7CABA6E7C5382C8ull, 0xFE64A52EE96B8FC0ull }, // 10^-144
	{ 0xF9BD690A1B68637Bull, 0x3DFDCE7AA3C673B0ull }, // 10^-143
	{ 0x9C1661A651213E2Dull, 0x06BEA10CA65C084Eull }, // 10^-142
	{ 0xC31BFA0FE5698DB8ull, 0x486E494FCFF30A62ull }, // 10^-141
	{ 0xF3E2F893DEC3F126ull, 0x5A89DBA3C3EFCCFAull }, // 10^-140
	{ 0x986DDB5C6B3A76B7ull, 0xF89629465A75E01Cull }, // 10^-139
	{ 0xBE89523386091465ull, 0xF6BBB397F1135823ull }, // 10^-138
	{ 0xEE2BA6C0678B597Full, 0x746AA07DED582E2Cull }, // 10^-137
	{ 0x94DB483840B717EFull, 0xA8C2A44EB4571CDCull }, // 10^-136
	{ 0xBA121A4650E4DDEBull, 0x92F34D62616CE413ull }, // 10^-135
	{ 0xE896A0D7E51E1566ull, 0x77B020BAF9C81D17ull }, // 10^-134
	{ 0x915E2486EF32CD60ull, 0x0ACE1474DC1D122Eull }, // 10^-133
	{ 0xB5B5ADA8AAFF80B8ull, 0x0D819992132456BAull }, // 10^-132
	{ 0xE3231912D5BF60E6ull, 0x10E1FFF697ED6C69ull }, // 10^-131
	{ 0x8DF5EFABC5979C8Full, 0xCA8D3FFA1EF463C1ull }, // 10^-130
	{ 0xB1736B96B6FD83B3ull, 0xBD308FF8A6B17CB2ull }, // 10^-129
	{ 0xDDD0467C64BCE4A0ull, 0xAC7CB3F6D05DDBDEull }, // 10^-128
	{ 0x8AA22C0DBEF60EE4ull, 0x6BCDF07A423AA96Bull }, // 10^-127
	{ 0xAD4AB7112EB3929Dull, 0x86C16C98D2C953C6ull }, // 10^-126
	{ 0xD89D64D57A607744ull, 0xE871C7BF077BA8B7ull }, // 10^-125
	{ 0x87625F056C7C4A8Bull, 0x11471CD764AD4972ull }, // 10^-124
	{ 0xA93AF6C6C79B5D2Dull, 0xD598E40D3DD89BCFull }, // 10^-123
	{ 0xD389B47879823479ull, 0x4AFF1D108D4EC2C3ull }, // 10^-122
	{ 0x843610CB4BF160CBull, 0xCEDF722A585139BAull }, // 10^-121
	{ 0xA54394FE1EEDB8FEull, 0xC2974EB4EE658828ull }, // 10^-120
	{ 0xCE947A3DA6A9273Eull, 0x733D226229FEEA32ull }, // 10^-119
	{ 0x811CCC668829B887ull, 0x0806357D5A3F525Full }, // 10^-118
	{ 0xA163FF802A3426A8ull, 0xCA07C2DCB0CF26F7ull }, // 10^-117
	{ 0xC9BCFF6034C13052ull, 0xFC89B393DD02F0B5ull }, // 10^-116
	{ 0xFC2C3F3841F17C67ull, 0xBBAC2078D443ACE2ull }, // 10^-115
	{ 0x9D9BA7832936EDC0ull, 0xD54B944B84AA4C0Dull }, // 10^-114
	{ 0xC5029163F384A931ull, 0x0A9E795E65D4DF11ull }, // 10^-113
	{ 0xF64335BCF065D37Dull, 0x4D4617B5FF4A16D5ull }, // 10^-112
	{ 0x99EA0196163FA42Eull, 0x504BCED1BF8E4E45ull }, // 10^-111
	{ 0xC06481FB9BCF8D39ull, 0xE45EC2862F71E1D6ull }, // 10^-110
	{ 0xF07DA27A82C37088ull, 0x5D767327BB4E5A4Cull }, // 10^-109
	{ 0x964E858C91BA2655ull, 0x3A6A07F8D510F86Full }, // 10^-108
	{ 0xBBE226EFB628AFEAull, 0x890489F70A55368Bull }, // 10^-107
	{ 0xEADAB0ABA3B2DBE5ull, 0x2B45AC74CCEA842Eull }, // 10^-106
	{ 0x92C8AE6B464FC96Full, 0x3B0B8BC90012929Dull }, // 10^-105
	{ 0xB77ADA0617E3BBCBull, 0x09CE6EBB40173744ull }, // 10^-104
	{ 0xE55990879DDCAABDull, 0xCC420A6A101D0515ull }, // 10^-103
	{ 0x8F57FA54C2A9EAB6ull, 0x9FA946824A12232Dull }, // 10^-102
	{ 0xB32DF8E9F3546564ull, 0x47939822DC96ABF9ull }, // 10^-101
	{ 0xDFF9772470297EBDull, 0x59787E2B93BC56F7ull }, // 10^-100
	{ 0x8BFBEA76C619EF36ull, 0x57EB4EDB3C55B65Aull }, // 10^-99
	{ 0xAEFAE51477A06B03ull, 0xEDE622920B6B23F1ull }, // 10^-98
	{ 0xDAB99E59958885C4ull, 0xE95FAB368E45ECEDull }, // 10^-97
	{ 0x88B402F7FD75539Bull, 0x11DBCB0218EBB414ull }, // 10^-96
	{ 0xAAE103B5FCD2A881ull, 0xD652BDC29F26A119ull }, // 10^-95
	{ 0xD59944A37C0752A2ull, 0x4BE76D3346F0495Full }, // 10^-94
	{ 0x857FCAE62D8493A5ull, 0x6F70A4400C562DDBull }, // 10^-93
	{ 0xA6DFBD9FB8E5B88Eull, 0xCB4CCD500F6BB952ull }, // 10^-92
	{ 0xD097AD07A71F26B2ull, 0x7E2000A41346A7A7ull }, // 10^-91
	{ 0x825ECC24C873782Full, 0x8ED400668C0C28C8ull }, // 10^-90
	{ 0xA2F67F2DFA90563Bull, 0x728900802F0F32FAull }, // 10^-89
	{ 0xCBB41EF979346BCAull, 0x4F2B40A03AD2FFB9ull }, // 10^-88
	{ 0xFEA126B7D78186BCull, 0xE2F610C84987BFA8ull }, // 10^-87
	{ 0x9F24B832E6B0F436ull, 0x0DD9CA7D2DF4D7C9ull }, // 10^-86
	{ 0xC6EDE63FA05D3143ull, 0x91503D1C79720DBBull }, // 10^-85
	{ 0xF8A95FCF88747D94ull, 0x75A44C6397CE912Aull }, // 10^-84
	{ 0x9B69DBE1B548CE7Cull, 0xC986AFBE3EE11ABAull }, // 10^-83
	{ 0xC24452DA229B021Bull, 0xFBE85BADCE996168ull }, // 10^-82
	{ 0xF2D56790AB41C2A2ull, 0xFAE27299423FB9C3ull }, // 10^-81
	{ 0x97C560BA6B0919A5ull, 0xDCCD879FC967D41Aull }, // 10^-80
	{ 0xBDB6B8E905CB600Full, 0x5400E987BBC1C920ull }, // 10^-79
	{ 0xED246723473E3813ull, 0x290123E9AAB23B68ull }, // 10^-78
	{ 0x9436C0760C86E30Bull, 0xF9A0B6720AAF6521ull }, // 10^-77
	{ 0xB94470938FA89BCEull, 0xF808E40E8D5B3E69ull }, // 10^-76
	{ 0xE7958CB87392C2C2ull, 0xB60B1D1230B20E04ull }, // 10^-75
	{ 0x90BD77F3483BB9B9ull, 0xB1C6F22B5E6F48C2ull }, // 10^-74
	{ 0xB4ECD5F01A4AA828ull, 0x1E38AEB6360B1AF3ull }, // 10^-73
	{ 0xE2280B6C20DD5232ull, 0x25C6DA63C38DE1B0ull }, // 10^-72
	{ 0x8D590723948A535Full, 0x579C487E5A38AD0Eull }, // 10^-71
	{ 0xB0AF48EC79ACE837ull, 0x2D835A9DF0C6D851ull }, // 10^-70
	{ 0xDCDB1B2798182244ull, 0xF8E431456CF88E65ull }, // 10^-69
	{ 0x8A08F0F8BF0F156Bull, 0x1B8E9ECB641B58FFull }, // 10^-68
	{ 0xAC8B2D36EED2DAC5ull, 0xE272467E3D222F3Full }, // 10^-67
	{ 0xD7ADF884AA879177ull, 0x5B0ED81DCC6ABB0Full }, // 10^-66
	{ 0x86CCBB52EA94BAEAull, 0x98E947129FC2B4E9ull }, // 10^-65
	{ 0xA87FEA27A539E9A5ull, 0x3F2398D747B36224ull }, // 10^-64
	{ 0xD29FE4B18E88640Eull, 0x8EEC7F0D19A03AADull }, // 10^-63
	{ 0x83A3EEEEF9153E89ull, 0x1953CF68300424ACull }, // 10^-62
	{ 0xA48CEAAAB75A8E2Bull, 0x5FA8C3423C052DD7ull }, // 10^-61
	{ 0xCDB02555653131B6ull, 0x3792F412CB06794Dull }, // 10^-60
	{ 0x808E17555F3EBF11ull, 0xE2BBD88BBEE40BD0ull }, // 10^-59
	{ 0xA0B19D2AB70E6ED6ull, 0x5B6ACEAEAE9D0EC4ull }, // 10^-58
	{ 0xC8DE047564D20A8Bull, 0xF245825A5A445275ull }, // 10^-57
	{ 0xFB158592BE068D2Eull, 0xEED6E2F0F0D56712ull }, // 10^-56
	{ 0x9CED737BB6C4183Dull, 0x55464DD69685606Bull }, // 10^-55
	{ 0xC428D05AA4751E4Cull, 0xAA97E14C3C26B886ull }, // 10^-54
	{ 0xF53304714D9265DFull, 0xD53DD99F4B3066A8ull }, // 10^-53
	{ 0x993FE2C6D07B7FABull, 0xE546A8038EFE4029ull }, // 10^-52
	{ 0xBF8FDB78849A5F96ull, 0xDE98520472BDD033ull }, // 10^-51
	{ 0xEF73D256A5C0F77Cull, 0x963E66858F6D4440ull }, // 10^-50
	{ 0x95A8637627989AADull, 0xDDE7001379A44AA8ull }, // 10^-49
	{ 0xBB127C53B17EC159ull, 0x5560C018580D5D52ull }, // 10^-48
	{ 0xE9D71B689DDE71AFull, 0xAAB8F01E6E10B4A6ull }, // 10^-47
	{ 0x9226712162AB070Dull, 0xCAB3961304CA70E8ull }, // 10^-46
	{ 0xB6B00D69BB55C8D1ull, 0x3D607B97C5FD0D22ull }, // 10^-45
	{ 0xE45C10C42A2B3B05ull, 0x8CB89A7DB77C506Aull }, // 10^-44
	{ 0x8EB98A7A9A5B04E3ull, 0x77F3608E92ADB242ull }, // 10^-43
	{ 0xB267ED1940F1C61Cull, 0x55F038B237591ED3ull }, // 10^-42
	{ 0xDF01E85F912E37A3ull, 0x6B6C46DEC52F6688ull }, // 10^-41
	{ 0x8B61313BBABCE2C6ull, 0x2323AC4B3B3DA015ull }, // 10^-40
	{ 0xAE397D8AA96C1B77ull, 0xABEC975E0A0D081Aull }, // 10^-39
	{ 0xD9C7DCED53C72255ull, 0x96E7BD358C904A21ull }, // 10^-38
	{ 0x881CEA14545C7575ull, 0x7E50D64177DA2E54ull }, // 10^-37
	{ 0xAA242499697392D2ull, 0xDDE50BD1D5D0B9E9ull }, // 10^-36
	{ 0xD4AD2DBFC3D07787ull, 0x955E4EC64B44E864ull }, // 10^-35
	{ 0x84EC3C97DA624AB4ull, 0xBD5AF13BEF0B113Eull }, // 10^-34
	{ 0xA6274BBDD0FADD61ull, 0xECB1AD8AEACDD58Eull }, // 10^-33
	{ 0xCFB11EAD453994BAull, 0x67DE18EDA5814AF2ull }, // 10^-32
	{ 0x81CEB32C4B43FCF4ull, 0x80EACF948770CED7ull }, // 10^-31
	{ 0xA2425FF75E14FC31ull, 0xA1258379A94D028Dull }, // 10^-30
	{ 0xCAD2F7F5359A3B3Eull, 0x096EE45813A04330ull }, // 10^-29
	{ 0xFD87B5F28300CA0Dull, 0x8BCA9D6E188853FCull }, // 10^-28
	{ 0x9E74D1B791E07E48ull, 0x775EA264CF55347Eull }, // 10^-27
	{ 0xC612062576589DDAull, 0x95364AFE032A819Eull }, // 10^-26
	{ 0xF79687AED3EEC551ull, 0x3A83DDBD83F52205ull }, // 10^-25
	{ 0x9ABE14CD44753B52ull, 0xC4926A9672793543ull }, // 10^-24
	{ 0xC16D9A0095928A27ull, 0x75B7053C0F178294ull }, // 10^-23
	{ 0xF1C90080BAF72CB1ull, 0x5324C68B12DD6339ull }, // 10^-22
	{ 0x971DA05074DA7BEEull, 0xD3F6FC16EBCA5E04ull }, // 10^-21
	{ 0xBCE5086492111AEAull, 0x88F4BB1CA6BCF585ull }, // 10^-20
	{ 0xEC1E4A7DB69561A5ull, 0x2B31E9E3D06C32E6ull }, // 10^-19
	{ 0x9392EE8E921D5D07ull, 0x3AFF322E62439FD0ull }, // 10^-18
	{ 0xB877AA3236A4B449ull, 0x09BEFEB9FAD487C3ull }, // 10^-17
	{ 0xE69594BEC44DE15Bull, 0x4C2EBE687989A9B4ull }, // 10^-16
	{ 0x901D7CF73AB0ACD9ull, 0x0F9D37014BF60A11ull }, // 10^-15
	{ 0xB424DC35095CD80Full, 0x538484C19EF38C95ull }, // 10^-14
	{ 0xE12E13424BB40E13ull, 0x2865A5F206B06FBAull }, // 10^-13
	{ 0x8CBCCC096F5088CBull, 0xF93F87B7442E45D4ull }, // 10^-12
	{ 0xAFEBFF0BCB24AAFEull, 0xF78F69A51539D749ull }, // 10^-11
	{ 0xDBE6FECEBDEDD5BEull, 0xB573440E5A884D1Cull }, // 10^-10
	{ 0x89705F4136B4A597ull, 0x31680A88F8953031ull }, // 10^-9
	{ 0xABCC77118461CEFCull, 0xFDC20D2B36BA7C3Eull }, // 10^-8
	{ 0xD6BF94D5E57A42BCull, 0x3D32907604691B4Dull }, // 10^-7
	{ 0x8637BD05AF6C69B5ull, 0xA63F9A49C2C1B110ull }, // 10^-6
	{ 0xA7C5AC471B478423ull, 0x0FCF80DC33721D54ull }, // 10^-5
	{ 0xD1B71758E219652Bull, 0xD3C36113404EA4A9ull }, // 10^-4
	{ 0x83126E978D4FDF3Bull, 0x645A1CAC083126EAull }, // 10^-3
	{ 0xA3D70A3D70A3D70Aull, 0x3D70A3D70A3D70A4ull }, // 10^-2
	{ 0xCCCCCCCCCCCCCCCCull, 0xCCCCCCCCCCCCCCCDull }, // 10^-1
	{ 0x8000000000000000ull, 0x0000000000000000ull }, // 10^0
	{ 0xA000000000000000ull, 0x0000000000000000ull }, // 10^1
	{ 0xC800000000000000ull, 0x0000000000000000ull }, // 10^2
	{ 0xFA00000000000000ull, 0x0000000000000000ull }, // 10^3
	{ 0x9C40000000000000ull, 0x0000000000000000ull }, // 10^4
	{ 0xC350000000000000ull, 0x0000000000000000ull }, // 10^5
	{ 0xF424000000000000ull, 0x0000000000000000ull }, // 10^6
	{ 0x9896800000000000ull, 0x0000000000000000ull }, // 10^7
	{ 0xBEBC200000000000ull, 0x0000000000000000ull }, // 10^8
	{ 0xEE6B280000000000ull, 0x0000000000000000ull }, // 10^9
	{ 0x9502F90000000000ull, 0x0000000000000000ull }, // 10^10
	{ 0xBA43B74000000000ull, 0x0000000000000000ull }, // 10^11
	{ 0xE8D4A51000000000ull, 0x0000000000000000ull }, // 10^12
	{ 0x9184E72A00000000ull, 0x0000000000000000ull }, // 10^13
	{ 0xB5E620F480000000ull, 0x0000000000000000ull }, // 10^14
	{ 0xE35FA931A0000000ull, 0x0000000000000000ull }, // 10^15
	{ 0x8E1BC9BF04000000ull, 0x0000000000000000ull }, // 10^16
	{ 0xB1A2BC2EC5000000ull, 0x0000000000000000ull }, // 10^17
	{ 0xDE0B6B3A76400000ull, 0x0000000000000000ull }, // 10^18
	{ 0x8AC7230489E80000ull, 0x0000000000000000ull }, // 10^19
	{ 0xAD78EBC5AC620000ull, 0x0000000000000000ull }, // 10^20
	{ 0xD8D726B7177A8000ull, 0x0000000000000000ull }, // 10^21
	{ 0x878678326EAC9000ull, 0x0000000000000000ull }, // 10^22
	{ 0xA968163F0A57B400ull, 0x0000000000000000ull }, // 10^23
	{ 0xD3C21BCECCEDA100ull, 0x0000000000000000ull }, // 10^24
	{ 0x84595161401484A0ull, 0x0000000000000000ull }, // 10^25
	{ 0xA56FA5B99019A5C8ull, 0x0000000000000000ull }, // 10^26
	{ 0xCECB8F27F4200F3Aull, 0x0000000000000000ull }, // 10^27
	{ 0x813F3978F8940984ull, 0x4000000000000000ull }, // 10^28
	{ 0xA18F07D736B90BE5ull, 0x5000000000000000ull }, // 10^29
	{ 0xC9F2C9CD04674EDEull, 0xA400000000000000ull }, // 10^30
	{ 0xFC6F7C4045812296ull, 0x4D00000000000000ull }, // 10^31
	{ 0x9DC5ADA82B70B59Dull, 0xF020000000000000ull }, // 10^32
	{ 0xC5371912364CE305ull, 0x6C28000000000000ull }, // 10^33
	{ 0xF684DF56C3E01BC6ull, 0xC732000000000000ull }, // 10^34
	{ 0x9A130B963A6C115Cull, 0x3C7F400000000000ull }, // 10^35
	{ 0xC097CE7BC90715B3ull, 0x4B9F100000000000ull }, // 10^36
	{ 0xF0BDC21ABB48DB20ull, 0x1E86D40000000000ull }, // 10^37
	{ 0x96769950B50D88F4ull, 0x1314448000000000ull }, // 10^38
	{ 0xBC143FA4E250EB31ull, 0x17D955A000000000ull }, // 10^39
	{ 0xEB194F8E1AE525FDull, 0x5DCFAB0800000000ull }, // 10^40
	{ 0x92EFD1B8D0CF37BEull, 0x5AA1CAE500000000ull }, // 10^41
	{ 0xB7ABC627050305ADull, 0xF14A3D9E40000000ull }, // 10^42
	{ 0xE596B7B0C643C719ull, 0x6D9CCD05D0000000ull }, // 10^43
	{ 0x8F7E32CE7BEA5C6Full, 0xE4820023A2000000ull }, // 10^44
	{ 0xB35DBF821AE4F38Bull, 0xDDA2802C8A800000ull }, // 10^45
	{ 0xE0352F62A19E306Eull, 0xD50B2037AD200000ull }, // 10^46
	{ 0x8C213D9DA502DE45ull, 0x4526F422CC340000ull }, // 10^47
	{ 0xAF298D050E4395D6ull, 0x9670B12B7F410000ull }, // 10^48
	{ 0xDAF3F04651D47B4Cull, 0x3C0CDD765F114000ull }, // 10^49
	{ 0x88D8762BF324CD0Full, 0xA5880A69FB6AC800ull }, // 10^50
	{ 0xAB0E93B6EFEE0053ull, 0x8EEA0D047A457A00ull }, // 10^51
	{ 0xD5D238A4ABE98068ull, 0x72A4904598D6D880ull }, // 10^52
	{ 0x85A36366EB71F041ull, 0x47A6DA2B7F864750ull }, // 10^53
	{ 0xA70C3C40A64E6C51ull, 0x999090B65F67D924ull }, // 10^54
	{ 0xD0CF4B50CFE20765ull, 0xFFF4B4E3F741CF6Dull }, // 10^55
	{ 0x82818F1281ED449Full, 0xBFF8F10E7A8921A4ull }, // 10^56
	{ 0xA321F2D7226895C7ull, 0xAFF72D52192B6A0Dull }, // 10^57
	{ 0xCBEA6F8CEB02BB39ull, 0x9BF4F8A69F764490ull }, // 10^58
	{ 0xFEE50B7025C36A08ull, 0x02F236D04753D5B4ull }, // 10^59
	{ 0x9F4F2726179A2245ull, 0x01D762422C946590ull }, // 10^60
	{ 0xC722F0EF9D80AAD6ull, 0x424D3AD2B7B97EF5ull }, // 10^61
	{ 0xF8EBAD2B84E0D58Bull, 0xD2E0898765A7DEB2ull }, // 10^62
	{ 0x9B934C3B330C8577ull, 0x63CC55F49F88EB2Full }, // 10^63
	{ 0xC2781F49FFCFA6D5ull, 0x3CBF6B71C76B25FBull }, // 10^64
	{ 0xF316271C7FC3908Aull, 0x8BEF464E3945EF7Aull }, // 10^65
	{ 0x97EDD871CFDA3A56ull, 0x97758BF0E3CBB5ACull }, // 10^66
	{ 0xBDE94E8E43D0C8ECull, 0x3D52EEED1CBEA317ull }, // 10^67
	{ 0xED63A231D4C4FB27ull, 0x4CA7AAA863EE4BDDull }, // 10^68
	{ 0x945E455F24FB1CF8ull, 0x8FE8CAA93E74EF6Aull }, // 10^69
	{ 0xB975D6B6EE39E436ull, 0xB3E2FD538E122B44ull }, // 10^70
	{ 0xE7D34C64A9C85D44ull, 0x60DBBCA87196B616ull }, // 10^71
	{ 0x90E40FBEEA1D3A4Aull, 0xBC8955E946FE31CDull }, // 10^72
	{ 0xB51D13AEA4A488DDull, 0x6BABAB6398BDBE41ull }, // 10^73
	{ 0xE264589A4DCDAB14ull, 0xC696963C7EED2DD1ull }, // 10^74
	{ 0x8D7EB76070A08AECull, 0xFC1E1DE5CF543CA2ull }, // 10^75
	{ 0xB0DE65388CC8ADA8ull, 0x3B25A55F43294BCBull }, // 10^76
	{ 0xDD15FE86AFFAD912ull, 0x49EF0EB713F39EBEull }, // 10^77
	{ 0x8A2DBF142DFCC7ABull, 0x6E3569326C784337ull }, // 10^78
	{ 0xACB92ED9397BF996ull, 0x49C2C37F07965404ull }, // 10^79
	{ 0xD7E77A8F87DAF7FBull, 0xDC33745EC97BE906ull }, // 10^80
	{ 0x86F0AC99B4E8DAFDull, 0x69A028BB3DED71A3ull }, // 10^81
	{ 0xA8ACD7C0222311BCull, 0xC40832EA0D68CE0Cull }, // 10^82
	{ 0xD2D80DB02AABD62Bull, 0xF50A3FA490C30190ull }, // 10^83
	{ 0x83C7088E1AAB65DBull, 0x792667C6DA79E0FAull }, // 10^84
	{ 0xA4B8CAB1A1563F52ull, 0x577001B891185938ull }, // 10^85
	{ 0xCDE6FD5E09ABCF26ull, 0xED4C0226B55E6F86ull }, // 10^86
	{ 0x80B05E5AC60B6178ull, 0x544F8158315B05B4ull }, // 10^87
	{ 0xA0DC75F1778E39D6ull, 0x696361AE3DB1C721ull }, // 10^88
	{ 0xC913936DD571C84Cull, 0x03BC3A19CD1E38E9ull }, // 10^89
	{ 0xFB5878494ACE3A5Full, 0x04AB48A04065C723ull }, // 10^90
	{ 0x9D174B2DCEC0E47Bull, 0x62EB0D64283F9C76ull }, // 10^91
	{ 0xC45D1DF942711D9Aull, 0x3BA5D0BD324F8394ull }, // 10^92
	{ 0xF5746577930D6500ull, 0xCA8F44EC7EE36479ull }, // 10^93
	{ 0x9968BF6ABBE85F20ull, 0x7E998B13CF4E1ECBull }, // 10^94
	{ 0xBFC2EF456AE276E8ull, 0x9E3FEDD8C321A67Eull }, // 10^95
	{ 0xEFB3AB16C59B14A2ull, 0xC5CFE94EF3EA101Eull }, // 10^96
	{ 0x95D04AEE3B80ECE5ull, 0xBBA1F1D158724A12ull }, // 10^97
	{ 0xBB445DA9CA61281Full, 0x2A8A6E45AE8EDC97ull }, // 10^98
	{ 0xEA1575143CF97226ull, 0xF52D09D71A3293BDull }, // 10^99
	{ 0x924D692CA61BE758ull, 0x593C2626705F9C56ull }, // 10^100
	{ 0xB6E0C377CFA2E12Eull, 0x6F8B2FB00C77836Cull }, // 10^101
	{ 0xE498F455C38B997Aull, 0x0B6DFB9C0F956447ull }, // 10^102
	{ 0x8EDF98B59A373FECull, 0x4724BD4189BD5EACull }, // 10^103
	{ 0xB2977EE300C50FE7ull, 0x58EDEC91EC2CB657ull }, // 10^104
	{ 0xDF3D5E9BC0F653E1ull, 0x2F2967B66737E3EDull }, // 10^105
	{ 0x8B865B215899F46Cull, 0xBD79E0D20082EE74ull }, // 10^106
	{ 0xAE67F1E9AEC07187ull, 0xECD8590680A3AA11ull }, // 10^107
	{ 0xDA01EE641A708DE9ull, 0xE80E6F4820CC9495ull }, // 10^108
	{ 0x884134FE908658B2ull, 0x3109058D147FDCDDull }, // 10^109
	{ 0xAA51823E34A7EEDEull, 0xBD4B46F0599FD415ull }, // 10^110
	{ 0xD4E5E2CDC1D1EA96ull, 0x6C9E18AC7007C91Aull }, // 10^111
	{ 0x850FADC09923329Eull, 0x03E2CF6BC604DDB0ull }, // 10^112
	{ 0xA6539930BF6BFF45ull, 0x84DB8346B786151Cull }, // 10^113
	{ 0xCFE87F7CEF46FF16ull, 0xE612641865679A63ull }, // 10^114
	{ 0x81F14FAE158C5F6Eull, 0x4FCB7E8F3F60C07Eull }, // 10^115
	{ 0xA26DA3999AEF7749ull, 0xE3BE5E330F38F09Dull }, // 10^116
	{ 0xCB090C8001AB551Cull, 0x5CADF5BFD3072CC5ull }, // 10^117
	{ 0xFDCB4FA002162A63ull, 0x73D9732FC7C8F7F6ull }, // 10^118
	{ 0x9E9F11C4014DDA7Eull, 0x2867E7FDDCDD9AFAull }, // 10^119
	{ 0xC646D63501A1511Dull, 0xB281E1FD541501B8ull }, // 10^120
	{ 0xF7D88BC24209A565ull, 0x1F225A7CA91A4226ull }, // 10^121
	{ 0x9AE757596946075Full, 0x3375788DE9B06958ull }, // 10^122
	{ 0xC1A12D2FC3978937ull, 0x0052D6B1641C83AEull }, // 10^123
	{ 0xF209787BB47D6B84ull, 0xC0678C5DBD23A49Aull }, // 10^124
	{ 0x9745EB4D50CE6332ull, 0xF840B7BA963646E0ull }, // 10^125
	{ 0xBD176620A501FBFFull, 0xB650E5A93BC3D898ull }, // 10^126
	{ 0xEC5D3FA8CE427AFFull, 0xA3E51F138AB4CEBEull }, // 10^127
	{ 0x93BA47C980E98CDFull, 0xC66F336C36B10137ull }, // 10^128
	{ 0xB8A8D9BBE123F017ull, 0xB80B0047445D4184ull }, // 10^129
	{ 0xE6D3102AD96CEC1Dull, 0xA60DC059157491E5ull }, // 10^130
	{ 0x9043EA1AC7E41392ull, 0x87C89837AD68DB2Full }, // 10^131
	{ 0xB454E4A179DD1877ull, 0x29BABE4598C311FBull }, // 10^132
	{ 0xE16A1DC9D8545E94ull, 0xF4296DD6FEF3D67Aull }, // 10^133
	{ 0x8CE2529E2734BB1Dull, 0x1899E4A65F58660Cull }, // 10^134
	{ 0xB01AE745B101E9E4ull, 0x5EC05DCFF72E7F8Full }, // 10^135
	{ 0xDC21A1171D42645Dull, 0x76707543F4FA1F73ull }, // 10^136
	{ 0x899504AE72497EBAull, 0x6A06494A791C53A8ull }, // 10^137
	{ 0xABFA45DA0EDBDE69ull, 0x0487DB9D17636892ull }, // 10^138
	{ 0xD6F8D7509292D603ull, 0x45A9D2845D3C42B6ull }, // 10^139
	{ 0x865B86925B9BC5C2ull, 0x0B8A2392BA45A9B2ull }, // 10^140
	{ 0xA7F26836F282B732ull, 0x8E6CAC7768D7141Eull }, // 10^141
	{ 0xD1EF0244AF2364FFull, 0x3207D795430CD926ull }, // 10^142
	{ 0x8335616AED761F1Full, 0x7F44E6BD49E807B8ull }, // 10^143
	{ 0xA402B9C5A8D3A6E7ull, 0x5F16206C9C6209A6ull }, // 10^144
	{ 0xCD036837130890A1ull, 0x36DBA887C37A8C0Full }, // 10^145
	{ 0x802221226BE55A64ull, 0xC2494954DA2C9789ull }, // 10^146
	{ 0xA02AA96B06DEB0FDull, 0xF2DB9BAA10B7BD6Cull }, // 10^147
	{ 0xC83553C5C8965D3Dull, 0x6F92829494E5ACC7ull }, // 10^148
	{ 0xFA42A8B73ABBF48Cull, 0xCB772339BA1F17F9ull }, // 10^149
	{ 0x9C69A97284B578D7ull, 0xFF2A760414536EFBull }, // 10^150
	{ 0xC38413CF25E2D70Dull, 0xFEF5138519684ABAull }, // 10^151
	{ 0xF46518C2EF5B8CD1ull, 0x7EB258665FC25D69ull }, // 10^152
	{ 0x98BF2F79D5993802ull, 0xEF2F773FFBD97A61ull }, // 10^153
	{ 0xBEEEFB584AFF8603ull, 0xAAFB550FFACFD8FAull }, // 10^154
	{ 0xEEAABA2E5DBF6784ull, 0x95BA2A53F983CF38ull }, // 10^155
	{ 0x952AB45CFA97A0B2ull, 0xDD945A747BF26183ull }, // 10^156
	{ 0xBA756174393D88DFull, 0x94F971119AEEF9E4ull }, // 10^157
	{ 0xE912B9D1478CEB17ull, 0x7A37CD5601AAB85Dull }, // 10^158
	{ 0x91ABB422CCB812EEull, 0xAC62E055C10AB33Aull }, // 10^159
	{ 0xB616A12B7FE617AAull, 0x577B986B314D6009ull }, // 10^160
	{ 0xE39C49765FDF9D94ull, 0xED5A7E85FDA0B80Bull }, // 10^161
	{ 0x8E41ADE9FBEBC27Dull, 0x14588F13BE847307ull }, // 10^162
	{ 0xB1D219647AE6B31Cull, 0x596EB2D8AE258FC8ull }, // 10^163
	{ 0xDE469FBD99A05FE3ull, 0x6FCA5F8ED9AEF3BBull }, // 10^164
	{ 0x8AEC23D680043BEEull, 0x25DE7BB9480D5854ull }, // 10^165
	{ 0xADA72CCC20054AE9ull, 0xAF561AA79A10AE6Aull }, // 10^166
	{ 0xD910F7FF28069DA4ull, 0x1B2BA1518094DA04ull }, // 10^167
	{ 0x87AA9AFF79042286ull, 0x90FB44D2F05D0842ull }, // 10^168
	{ 0xA99541BF57452B28ull, 0x353A1607AC744A53ull }, // 10^169
	{ 0xD3FA922F2D1675F2ull, 0x42889B8997915CE8ull }, // 10^170
	{ 0x847C9B5D7C2E09B7ull, 0x69956135FEBADA11ull }, // 10^171
	{ 0xA59BC234DB398C25ull, 0x43FAB9837E699095ull }, // 10^172
	{ 0xCF02B2C21207EF2Eull, 0x94F967E45E03F4BBull }, // 10^173
	{ 0x8161AFB94B44F57Dull, 0x1D1BE0EEBAC278F5ull }, // 10^174
	{ 0xA1BA1BA79E1632DCull, 0x6462D92A69731732ull }, // 10^175
	{ 0xCA28A291859BBF93ull, 0x7D7B8F7503CFDCFEull }, // 10^176
	{ 0xFCB2CB35E702AF78ull, 0x5CDA735244C3D43Eull }, // 10^177
	{ 0x9DEFBF01B061ADABull, 0x3A0888136AFA64A7ull }, // 10^178
	{ 0xC56BAEC21C7A1916ull, 0x088AAA1845B8FDD0ull }, // 10^179
	{ 0xF6C69A72A3989F5Bull, 0x8AAD549E57273D45ull }, // 10^180
	{ 0x9A3C2087A63F6399ull, 0x36AC54E2F678864Bull }, // 10^181
	{ 0xC0CB28A98FCF3C7Full, 0x84576A1BB416A7DDull }, // 10^182
	{ 0xF0FDF2D3F3C30B9Full, 0x656D44A2A11C51D5ull }, // 10^183
	{ 0x969EB7C47859E743ull, 0x9F644AE5A4B1B325ull }, // 10^184
	{ 0xBC4665B596706114ull, 0x873D5D9F0DDE1FEEull }, // 10^185
	{ 0xEB57FF22FC0C7959ull, 0xA90CB506D155A7EAull }, // 10^186
	{ 0x9316FF75DD87CBD8ull, 0x09A7F12442D588F2ull }, // 10^187
	{ 0xB7DCBF5354E9BECEull, 0x0C11ED6D538AEB2Full }, // 10^188
	{ 0xE5D3EF282A242E81ull, 0x8F1668C8A86DA5FAull }, // 10^189
	{ 0x8FA475791A569D10ull, 0xF96E017D694487BCull }, // 10^190
	{ 0xB38D92D760EC4455ull, 0x37C981DCC395A9ACull }, // 10^191
	{ 0xE070F78D3927556Aull, 0x85BBE253F47B1417ull }, // 10^192
	{ 0x8C469AB843B89562ull, 0x93956D7478CCEC8Eull }, // 10^193
	{ 0xAF58416654A6BABBull, 0x387AC8D1970027B2ull }, // 10^194
	{ 0xDB2E51BFE9D0696Aull, 0x06997B05FCC0319Eull }, // 10^195
	{ 0x88FCF317F22241E2ull, 0x441FECE3BDF81F03ull }, // 10^196
	{ 0xAB3C2FDDEEAAD25Aull, 0xD527E81CAD7626C3ull }, // 10^197
	{ 0xD60B3BD56A5586F1ull, 0x8A71E223D8D3B074ull }, // 10^198
	{ 0x85C7056562757456ull, 0xF6872D5667844E49ull }, // 10^199
	{ 0xA738C6BEBB12D16Cull, 0xB428F8AC016561DBull }, // 10^200
	{ 0xD106F86E69D785C7ull, 0xE13336D701BEBA52ull }, // 10^201
	{ 0x82A45B450226B39Cull, 0xECC0024661173473ull }, // 10^202
	{ 0xA34D721642B06084ull, 0x27F002D7F95D0190ull }, // 10^203
	{ 0xCC20CE9BD35C78A5ull, 0x31EC038DF7B441F4ull }, // 10^204
	{ 0xFF290242C83396CEull, 0x7E67047175A15271ull }, // 10^205
	{ 0x9F79A169BD203E41ull, 0x0F0062C6E984D386ull }, // 10^206
	{ 0xC75809C42C684DD1ull, 0x52C07B78A3E60868ull }, // 10^207
	{ 0xF92E0C3537826145ull, 0xA7709A56CCDF8A82ull }, // 10^208
	{ 0x9BBCC7A142B17CCBull, 0x88A66076400BB691ull }, // 10^209
	{ 0xC2ABF989935DDBFEull, 0x6ACFF893D00EA435ull }, // 10^210
	{ 0xF356F7EBF83552FEull, 0x0583F6B8C4124D43ull }, // 10^211
	{ 0x98165AF37B2153DEull, 0xC3727A337A8B704Aull }, // 10^212
	{ 0xBE1BF1B059E9A8D6ull, 0x744F18C0592E4C5Cull }, // 10^213
	{ 0xEDA2EE1C7064130Cull, 0x1162DEF06F79DF73ull }, // 10^214
	{ 0x9485D4D1C63E8BE7ull, 0x8ADDCB5645AC2BA8ull }, // 10^215
	{ 0xB9A74A0637CE2EE1ull, 0x6D953E2BD7173692ull }, // 10^216
	{ 0xE8111C87C5C1BA99ull, 0xC8FA8DB6CCDD0437ull }, // 10^217
	{ 0x910AB1D4DB9914A0ull, 0x1D9C9892400A22A2ull }, // 10^218
	{ 0xB54D5E4A127F59C8ull, 0x2503BEB6D00CAB4Bull }, // 10^219
	{ 0xE2A0B5DC971F303Aull, 0x2E44AE64840FD61Dull }, // 10^220
	{ 0x8DA471A9DE737E24ull, 0x5CEAECFED289E5D2ull }, // 10^221
	{ 0xB10D8E1456105DADull, 0x7425A83E872C5F47ull }, // 10^222
	{ 0xDD50F1996B947518ull, 0xD12F124E28F77719ull }, // 10^223
	{ 0x8A5296FFE33CC92Full, 0x82BD6B70D99AAA6Full }, // 10^224
	{ 0xACE73CBFDC0BFB7Bull, 0x636CC64D1001550Bull }, // 10^225
	{ 0xD8210BEFD30EFA5Aull, 0x3C47F7E05401AA4Eull }, // 10^226
	{ 0x8714A775E3E95C78ull, 0x65ACFAEC34810A71ull }, // 10^227
	{ 0xA8D9D1535CE3B396ull, 0x7F1839A741A14D0Dull }, // 10^228
	{ 0xD31045A8341CA07Cull, 0x1EDE48111209A050ull }, // 10^229
	{ 0x83EA2B892091E44Dull, 0x934AED0AAB460432ull }, // 10^230
	{ 0xA4E4B66B68B65D60ull, 0xF81DA84D5617853Full }, // 10^231
	{ 0xCE1DE40642E3F4B9ull, 0x36251260AB9D668Eull }, // 10^232
	{ 0x80D2AE83E9CE78F3ull, 0xC1D72B7C6B426019ull }, // 10^233
	{ 0xA1075A24E4421730ull, 0xB24CF65B8612F81Full }, // 10^234
	{ 0xC94930AE1D529CFCull, 0xDEE033F26797B627ull }, // 10^235
	{ 0xFB9B7CD9A4A7443Cull, 0x169840EF017DA3B1ull }, // 10^236
	{ 0x9D412E0806E88AA5ull, 0x8E1F289560EE864Eull }, // 10^237
	{ 0xC491798A08A2AD4Eull, 0xF1A6F2BAB92A27E2ull }, // 10^238
	{ 0xF5B5D7EC8ACB58A2ull, 0xAE10AF696774B1DBull }, // 10^239
	{ 0x9991A6F3D6BF1765ull, 0xACCA6DA1E0A8EF29ull }, // 10^240
	{ 0xBFF610B0CC6EDD3Full, 0x17FD090A58D32AF3ull }, // 10^241
	{ 0xEFF394DCFF8A948Eull, 0xDDFC4B4CEF07F5B0ull }, // 10^242
	{ 0x95F83D0A1FB69CD9ull, 0x4ABDAF101564F98Eull }, // 10^243
	{ 0xBB764C4CA7A4440Full, 0x9D6D1AD41ABE37F1ull }, // 10^244
	{ 0xEA53DF5FD18D5513ull, 0x84C86189216DC5EDull }, // 10^245
	{ 0x92746B9BE2F8552Cull, 0x32FD3CF5B4E49BB4ull }, // 10^246
	{ 0xB7118682DBB66A77ull, 0x3FBC8C33221DC2A1ull }, // 10^247
	{ 0xE4D5E82392A40515ull, 0x0FABAF3FEAA5334Aull }, // 10^248
	{ 0x8F05B1163BA6832Dull, 0x29CB4D87F2A7400Eull }, // 10^249
	{ 0xB2C71D5BCA9023F8ull, 0x743E20E9EF511012ull }, // 10^250
	{ 0xDF78E4B2BD342CF6ull, 0x914DA9246B255416ull }, // 10^251
	{ 0x8BAB8EEFB6409C1Aull, 0x1AD089B6C2F7548Eull }, // 10^252
	{ 0xAE9672ABA3D0C320ull, 0xA184AC2473B529B1ull }, // 10^253
	{ 0xDA3C0F568CC4F3E8ull, 0xC9E5D72D90A2741Eull }, // 10^254
	{ 0x8865899617FB1871ull, 0x7E2FA67C7A658892ull }, // 10^255
	{ 0xAA7EEBFB9DF9DE8Dull, 0xDDBB901B98FEEAB7ull }, // 10^256
	{ 0xD51EA6FA85785631ull, 0x552A74227F3EA565ull }, // 10^257
	{ 0x8533285C936B35DEull, 0xD53A88958F87275Full }, // 10^258
	{ 0xA67FF273B8460356ull, 0x8A892ABAF368F137ull }, // 10^259
	{ 0xD01FEF10A657842Cull, 0x2D2B7569B0432D85ull }, // 10^260
	{ 0x8213F56A67F6B29Bull, 0x9C3B29620E29FC73ull }, // 10^261
	{ 0xA298F2C501F45F42ull, 0x8349F3BA91B47B8Full }, // 10^262
	{ 0xCB3F2F7642717713ull, 0x241C70A936219A73ull }, // 10^263
	{ 0xFE0EFB53D30DD4D7ull, 0xED238CD383AA0110ull }, // 10^264
	{ 0x9EC95D1463E8A506ull, 0xF4363804324A40AAull }, // 10^265
	{ 0xC67BB4597CE2CE48ull, 0xB143C6053EDCD0D5ull }, // 10^266
	{ 0xF81AA16FDC1B81DAull, 0xDD94B7868E94050Aull }, // 10^267
	{ 0x9B10A4E5E9913128ull, 0xCA7CF2B4191C8326ull }, // 10^268
	{ 0xC1D4CE1F63F57D72ull, 0xFD1C2F611F63A3F0ull }, // 10^269
	{ 0xF24A01A73CF2DCCFull, 0xBC633B39673C8CECull }, // 10^270
	{ 0x976E41088617CA01ull, 0xD5BE0503E085D813ull }, // 10^271
	{ 0xBD49D14AA79DBC82ull, 0x4B2D8644D8A74E18ull }, // 10^272
	{ 0xEC9C459D51852BA2ull, 0xDDF8E7D60ED1219Eull }, // 10^273
	{ 0x93E1AB8252F33B45ull, 0xCABB90E5C942B503ull }, // 10^274
	{ 0xB8DA1662E7B00A17ull, 0x3D6A751F3B936243ull }, // 10^275
	{ 0xE7109BFBA19C0C9Dull, 0x0CC512670A783AD4ull }, // 10^276
	{ 0x906A617D450187E2ull, 0x27FB2B80668B24C5ull }, // 10^277
	{ 0xB484F9DC9641E9DAull, 0xB1F9F660802DEDF6ull }, // 10^278
	{ 0xE1A63853BBD26451ull, 0x5E7873F8A0396973ull }, // 10^279
	{ 0x8D07E33455637EB2ull, 0xDB0B487B6423E1E8ull }, // 10^280
	{ 0xB049DC016ABC5E5Full, 0x91CE1A9A3D2CDA62ull }, // 10^281
	{ 0xDC5C5301C56B75F7ull, 0x7641A140CC7810FBull }, // 10^282
	{ 0x89B9B3E11B6329BAull, 0xA9E904C87FCB0A9Dull }, // 10^283
	{ 0xAC2820D9623BF429ull, 0x546345FA9FBDCD44ull }, // 10^284
	{ 0xD732290FBACAF133ull, 0xA97C177947AD4095ull }, // 10^285
	{ 0x867F59A9D4BED6C0ull, 0x49ED8EABCCCC485Dull }, // 10^286
	{ 0xA81F301449EE8C70ull, 0x5C68F256BFFF5A74ull }, // 10^287
	{ 0xD226FC195C6A2F8Cull, 0x73832EEC6FFF3111ull }, // 10^288
	{ 0x83585D8FD9C25DB7ull, 0xC831FD53C5FF7EABull }, // 10^289
	{ 0xA42E74F3D032F525ull, 0xBA3E7CA8B77F5E55ull }, // 10^290
	{ 0xCD3A1230C43FB26Full, 0x28CE1BD2E55F35EBull }, // 10^291
	{ 0x80444B5E7AA7CF85ull, 0x7980D163CF5B81B3ull }, // 10^292
	{ 0xA0555E361951C366ull, 0xD7E105BCC332621Full }, // 10^293
	{ 0xC86AB5C39FA63440ull, 0x8DD9472BF3FEFAA7ull }, // 10^294
	{ 0xFA856334878FC150ull, 0xB14F98F6F0FEB951ull }, // 10^295
	{ 0x9C935E00D4B9D8D2ull, 0x6ED1BF9A569F33D3ull }, // 10^296
	{ 0xC3B8358109E84F07ull, 0x0A862F80EC4700C8ull }, // 10^297
	{ 0xF4A642E14C6262C8ull, 0xCD27BB612758C0FAull }, // 10^298
	{ 0x98E7E9CCCFBD7DBDull, 0x8038D51CB897789Cull }, // 10^299
	{ 0xBF21E44003ACDD2Cull, 0xE0470A63E6BD56C3ull }, // 10^300
	{ 0xEEEA5D5004981478ull, 0x1858CCFCE06CAC74ull }, // 10^301
	{ 0x95527A5202DF0CCBull, 0x0F37801E0C43EBC8ull }, // 10^302
	{ 0xBAA718E68396CFFDull, 0xD30560258F54E6BAull }, // 10^303
	{ 0xE950DF20247C83FDull, 0x47C6B82EF32A2069ull }, // 10^304
	{ 0x91D28B7416CDD27Eull, 0x4CDC331D57FA5441ull }, // 10^305
	{ 0xB6472E511C81471Dull, 0xE0133FE4ADF8E952ull }, // 10^306
	{ 0xE3D8F9E563A198E5ull, 0x58180FDDD97723A6ull }, // 10^307
	{ 0x8E679C2F5E44FF8Full, 0x570F09EAA7EA7648ull }  // 10^308
};

// Returns the bits of the double that is nearest to significand * 10^decimalExponent,
// with a tie rounded to the double with the even significand. The sign bit of
// the result is zero. The value is converted with the Eisel-Lemire algorithm,
// which gives the correctly rounded result for every 64-bit significand.
static uint64_t FlDoubleStringDecimalToDoubleBits(uint64_t significand, int64_t decimalExponent)
{
	if (significand == 0 || decimalExponent < FL_DOUBLE_STRING_PARSE_MIN_POWER_OF_TEN)
	{
		return 0;
	}
	if (decimalExponent > FL_DOUBLE_STRING_PARSE_MAX_POWER_OF_TEN)
	{
		return FL_DOUBLE_STRING_INFINITY_BITS;
	}

	// The significand with its most significant bit set times the most
	// significant 64 bits of the power of ten.
	int leadingZeroBitCount = FlFloatStringCountLeadingZeroBits64(significand);
	uint64_t normalizedSignificand = significand << leadingZeroBitCount;
	const FlFloatStringPowerOfTen* power = &FlDoubleStringParsePowersOfTen[(size_t)(decimalExponent - FL_DOUBLE_STRING_PARSE_MIN_POWER_OF_TEN)];
	uint64_t productHigh = FlFloatStringMultiplyHigh64(normalizedSignificand, power->high);
	uint64_t productLow = normalizedSignificand * power->high;
	if ((productHigh & FL_DOUBLE_STRING_PARSE_PRECISION_MASK) == FL_DOUBLE_STRING_PARSE_PRECISION_MASK)
	{
		// The bits of the product that are used may still change, so the
		// product is refined with the next 64 bits of the power of ten.
		uint64_t secondProductHigh = FlFloatStringMultiplyHigh64(normalizedSignificand, power->low);
		productLow += secondProductHigh;
		if (productLow < secondProductHigh)
		{
			productHigh++;
		}
	}

	// The binary significand with the implicit bit and one rounding bit below it.
	int upperBit = (int)(productHigh >> (FL_FLOAT_STRING_UINT64_BIT_COUNT - 1));
	int shift = upperBit + FL_DOUBLE_STRING_PARSE_SIGNIFICAND_SHIFT;
	uint64_t binarySignificand = productHigh >> shift;

	// floor(log2(10^decimalExponent))
	int32_t biasedLogarithm = (int32_t)decimalExponent * FL_FLOAT_STRING_PARSE_LOG2_10_MULTIPLIER + ((int32_t)FL_DOUBLE_STRING_PARSE_LOG2_10_BIAS << FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT);
	assert(biasedLogarithm >= 0);
	int powerBinaryExponent = (int)((uint32_t)biasedLogarithm >> FL_FLOAT_STRING_PARSE_LOG2_10_SHIFT) - FL_DOUBLE_STRING_PARSE_LOG2_10_BIAS;
	// The raw exponent of the double when the value is in the range of normal doubles.
	int rawExponent = powerBinaryExponent + (FL_FLOAT_STRING_UINT64_BIT_COUNT - 1) + upperBit - leadingZeroBitCount + FL_DOUBLE_STRING_EXPONENT_BIAS;

	if (rawExponent <= 0)
	{
		// The value is below the smallest normal double. The significand is
		// shifted to the position of the significand of a subnormal double
		// and rounded. A decimal of at most 19 digits is never exactly halfway
		// between two subnormal doubles, so the rounding bit alone decides.
		int subnormalShift = FL_DOUBLE_STRING_RAW_EXPONENT_SUBNORMAL - rawExponent;
		if (subnormalShift >= FL_FLOAT_STRING_UINT64_BIT_COUNT)
		{
			return 0;
		}
		binarySignificand >>= subnormalShift;
		binarySignificand += binarySignificand & 1;
		binarySignificand >>= 1;
		// When the significand was rounded up to the implicit bit, the value
		// is the smallest normal double and the bit is its raw exponent.
		assert(binarySignificand <= FL_DOUBLE_STRING_IMPLICIT_BIT);
		return binarySignificand;
	}

	// The value is exactly halfway between two doubles when the rounding bit
	// is set and all the bits of the exact product below it are zeros, which
	// is possible only for a small range of exponents. The significand is
	// then rounded to even: the rounding bit is cleared when the bit above it
	// is zero, and rounded up below otherwise.
	if (productLow <= 1 &&
		decimalExponent >= FL_DOUBLE_STRING_PARSE_MIN_TIE_EXPONENT && decimalExponent <= FL_DOUBLE_STRING_PARSE_MAX_TIE_EXPONENT &&
		(binarySignificand & FL_FLOAT_STRING_PARSE_TIE_BITS_MASK) == FL_FLOAT_STRING_PARSE_TIE_EVEN_BITS && (binarySignificand << shift) == productHigh)
	{
		binarySignificand &= ~(uint64_t)1;
	}

	binarySignificand += binarySignificand & 1;
	binarySignificand >>= 1;
	if (binarySignificand >= (FL_DOUBLE_STRING_IMPLICIT_BIT << 1))
	{
		// The significand was rounded up to the next power of two.
		binarySignificand = FL_DOUBLE_STRING_IMPLICIT_BIT;
		rawExponent++;
	}
	if (rawExponent >= (int)FL_DOUBLE_STRING_RAW_EXPONENT_SPECIAL)
	{
		return FL_DOUBLE_STRING_INFINITY_BITS;
	}
	assert((binarySignificand & FL_DOUBLE_STRING_IMPLICIT_BIT) != 0 && binarySignificand < (FL_DOUBLE_STRING_IMPLICIT_BIT << 1));
	return ((uint64_t)rawExponent << FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT) | (binarySignificand & FL_DOUBLE_STRING_RAW_SIGNIFICAND_MASK);
}

// Writes the decimal digits of the number as ASCII characters, the most
// significant digit first and without leading zeros. Returns the number of
// digits written, which is zero when the number is zero.
static size_t FlDoubleStringBigDecimalToDigits(_In_ const FlDoubleStringBigDecimal* number, _Out_writes_to_(FL_DOUBLE_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT, return) char* digits)
{
	assert(number->limbCount <= FL_DOUBLE_STRING_BIG_DECIMAL_LIMB_COUNT);
	size_t digitCount = 0;
	for (size_t i = number->limbCount; i > 0; i--)
	{
		uint32_t remainder = number->limbs[i - 1];
		for (uint32_t divisor = FL_FLOAT_STRING_BIG_DECIMAL_LIMB_BASE / FL_FLOAT_STRING_DECIMAL_BASE; divisor != 0; divisor /= FL_FLOAT_STRING_DECIMAL_BASE)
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

// Compares the exact value of a scanned number that has more digits than its
// significand holds with the midpoint of two adjacent doubles: the double
// with the given bits, which must be finite and not negative, and the next
// double above it, which may be infinity as the double that would follow the
// largest finite double. Returns a negative value when the number is less
// than the midpoint, zero when it is equal to the midpoint and a positive
// value when it is greater than the midpoint.
static int FlDoubleStringCompareToMidpoint(_In_ const FlFloatStringDecimalNumber* number, uint64_t lowerBits)
{
	assert(number->hasMoreDigits && lowerBits < FL_DOUBLE_STRING_INFINITY_BITS);

	// The lower double is binarySignificand * 2^binaryExponent and the
	// midpoint is (2 * binarySignificand + 1) * 2^(binaryExponent - 1).
	uint64_t lowerRawExponent = lowerBits >> FL_DOUBLE_STRING_SIGNIFICAND_BIT_COUNT;
	uint64_t binarySignificand = lowerBits & FL_DOUBLE_STRING_RAW_SIGNIFICAND_MASK;
	int binaryExponent = FL_DOUBLE_STRING_RAW_EXPONENT_SUBNORMAL - FL_DOUBLE_STRING_EXPONENT_OFFSET;
	if (lowerRawExponent != 0)
	{
		binarySignificand |= FL_DOUBLE_STRING_IMPLICIT_BIT;
		binaryExponent = (int)lowerRawExponent - FL_DOUBLE_STRING_EXPONENT_OFFSET;
	}
	int midpointBinaryExponent = binaryExponent - 1;

	// The midpoint as an integer times a power of ten.
	FlDoubleStringBigDecimal midpoint;
	int midpointDecimalExponent = FlDoubleStringBinaryToBigDecimal((binarySignificand << 1) + 1, midpointBinaryExponent, &midpoint);
	char midpointDigits[FL_DOUBLE_STRING_BIG_DECIMAL_MAX_DIGIT_COUNT];
	size_t midpointDigitCount = FlDoubleStringBigDecimalToDigits(&midpoint, midpointDigits);
	assert(midpointDigitCount != 0 && midpointDigitCount <= FL_DOUBLE_STRING_MIDPOINT_MAX_DIGIT_COUNT);

	// Both values are written as a fraction 0.d1 d2 d3 ... with a nonzero
	// first digit times a power of ten. The one with the greater power of ten
	// is the greater value. The significand of the number holds its first
	// FL_FLOAT_STRING_EXACT_DIGIT_COUNT significant digits.
	int64_t numberMagnitude = number->exponent + FL_FLOAT_STRING_EXACT_DIGIT_COUNT;
	int64_t midpointMagnitude = (int64_t)midpointDigitCount + midpointDecimalExponent;
	if (numberMagnitude != midpointMagnitude)
	{
		return (numberMagnitude < midpointMagnitude) ? -1 : 1;
	}

	// The digits are compared from the most significant one. The shorter of
	// the two digit sequences is continued with zeros.
	size_t significantDigitCount = number->integerDigitCount + number->fractionDigitCount - number->significantDigitIndex;
	size_t comparedDigitCount = (significantDigitCount > midpointDigitCount) ? significantDigitCount : midpointDigitCount;
	for (size_t i = 0; i < comparedDigitCount; i++)
	{
		char numberDigit = (i < significantDigitCount) ? FlFloatStringGetDigit(number, number->significantDigitIndex + i) : '0';
		char midpointDigit = (i < midpointDigitCount) ? midpointDigits[i] : '0';
		if (numberDigit != midpointDigit)
		{
			return (numberDigit < midpointDigit) ? -1 : 1;
		}
	}
	return 0;
}

// Returns the bits of the double that is nearest to the value of the scanned
// number, with a tie rounded to the double with the even significand. The
// sign bit of the result is zero.
static uint64_t FlDoubleStringDecimalNumberToDoubleBits(_In_ const FlFloatStringDecimalNumber* number)
{
	uint64_t lowerBits = FlDoubleStringDecimalToDoubleBits(number->significand, number->exponent);
	if (!number->hasMoreDigits)
	{
		return lowerBits;
	}

	// The value is between the significand and the significand plus one
	// times the power of ten. The conversion is monotonic, so when both ends
	// of the interval round to the same double, the value does too.
	assert(number->significand >= FL_FLOAT_STRING_MIN_EXACT_DIGIT_INTEGER && number->significand < UINT64_MAX);
	uint64_t upperBits = FlDoubleStringDecimalToDoubleBits(number->significand + 1, number->exponent);
	if (lowerBits == upperBits)
	{
		return lowerBits;
	}

	// The interval is much narrower than the distance between two doubles,
	// so it contains only one midpoint of adjacent doubles and the two
	// results are those doubles. Their bits are consecutive integers, also
	// when the upper one is infinity. The value is rounded by comparing it
	// with the midpoint, and a value equal to the midpoint is rounded to the
	// double whose significand is even.
	assert(upperBits == lowerBits + 1);
	int comparison = FlDoubleStringCompareToMidpoint(number, lowerBits);
	if (comparison > 0 || (comparison == 0 && (lowerBits & 1) != 0))
	{
		return upperBits;
	}
	return lowerBits;
}

double FlStringToDouble(_In_ size_t length, _In_reads_(length) const char* string)
{
	uint64_t bits = FL_DOUBLE_STRING_QUIET_NAN_BITS;
	if (length != 0)
	{
		assert(string != NULL);
		uint64_t signBit = 0;
		size_t signLength = 0;
		if (string[0] == '-')
		{
			signBit = FL_DOUBLE_STRING_SIGN_BIT;
			signLength = 1;
		}
		else if (string[0] == '+')
		{
			signLength = 1;
		}
		size_t magnitudeLength = length - signLength;
		const char* magnitude = string + signLength;
		FlFloatStringDecimalNumber number;
		if (FlFloatStringScanDecimalNumber(magnitudeLength, magnitude, &number))
		{
			bits = signBit | FlDoubleStringDecimalNumberToDoubleBits(&number);
		}
		else if (FlFloatStringIsInfinityText(magnitudeLength, magnitude))
		{
			bits = signBit | FL_DOUBLE_STRING_INFINITY_BITS;
		}
	}
	double value;
	memcpy(&value, &bits, sizeof(value));
	return value;
}

#endif // FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT

#ifdef __cplusplus
}
#endif
