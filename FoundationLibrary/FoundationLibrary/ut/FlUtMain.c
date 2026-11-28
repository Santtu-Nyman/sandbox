/*
	Foundation Library unit test runner by Santtu S. Nyman.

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

		Entry point for the Foundation Library unit test suite.

		Results are reported per feature category, followed by an overall
		summary line.  Each category maps to one UT module.

		The reported numbers are test cases, not checks.  One written test case
		counts as one test however many checks it performs, so covering more
		inputs from an existing case does not inflate the numbers.

		To add a new UT module:
		  1. Implement void FlXxxUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount)
		     in ut/FlXxxUt.c following the pattern in FlCrc32Ut.c, running each
		     test case of the module with the FL_UT_RUN_CASE macro.
		  2. Forward-declare the run function below.
		  3. Add a FL_UT_RUN_CATEGORY call for it inside main().
*/

#include "FlUt.h"
#include <stddef.h>
#include <stdio.h>

// Forward declarations of all UT module run functions.
void FlCrc32UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlFraction64UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlMd5UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlSha1UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlSha256UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlSha384UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlSha512UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlSha3_256UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlSha3_384UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlSha3_512UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlShake128UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlShake256UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlSha256HmacUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlPbkdf2Sha256HmacUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlRandomFileNameUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlRandomUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlUuidUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlUnicodeUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlAes256UtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlWin32FilePathUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlWin32CommandLineUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlVirtualHeapUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlBlockPoolUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlHttpUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlApplicationDataUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlFloatStringUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlIpAddressUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
void FlUrlUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
#ifdef FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT
// The double precision functions of FlFloatString and their tests exist only when
// FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT is defined, as ut/build_ut.bat does.
void FlDoubleStringUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);
#endif // FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT

// Runs a UT category, prints its result line, and accumulates into the totals.
// The counts are test cases of the category, not the checks the cases perform.
#define FL_UT_RUN_CATEGORY(category_name, run_function, total_test_count, total_fail_count) \
	do { \
		size_t categoryTestCount = 0; \
		size_t categoryFailCount = 0; \
		(run_function)(&categoryTestCount, &categoryFailCount); \
		size_t categoryPassCount = categoryTestCount - categoryFailCount; \
		if (categoryFailCount == 0) \
			printf("%-24s PASS  (%zu/%zu cases passed)\n", (category_name), categoryPassCount, categoryTestCount); \
		else \
			printf("%-24s FAIL  (%zu/%zu cases passed)\n", (category_name), categoryPassCount, categoryTestCount); \
		*(total_test_count) += categoryTestCount; \
		*(total_fail_count) += categoryFailCount; \
	} while (0)

int main(void)
{
	size_t testCount = 0;
	size_t failCount = 0;

	FL_UT_RUN_CATEGORY("CRC32",              FlCrc32UtRun,            &testCount, &failCount);
	FL_UT_RUN_CATEGORY("Fraction64",         FlFraction64UtRun,       &testCount, &failCount);
	FL_UT_RUN_CATEGORY("MD5",                FlMd5UtRun,              &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHA1",               FlSha1UtRun,             &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHA256",             FlSha256UtRun,           &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHA384",             FlSha384UtRun,           &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHA512",             FlSha512UtRun,           &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHA3-256",           FlSha3_256UtRun,         &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHA3-384",           FlSha3_384UtRun,         &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHA3-512",           FlSha3_512UtRun,         &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHAKE128",           FlShake128UtRun,         &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHAKE256",           FlShake256UtRun,         &testCount, &failCount);
	FL_UT_RUN_CATEGORY("SHA256-HMAC",        FlSha256HmacUtRun,       &testCount, &failCount);
	FL_UT_RUN_CATEGORY("PBKDF2-HMAC-SHA256", FlPbkdf2Sha256HmacUtRun, &testCount, &failCount);
	FL_UT_RUN_CATEGORY("RandomFileName",     FlRandomFileNameUtRun,   &testCount, &failCount);
	FL_UT_RUN_CATEGORY("Random",             FlRandomUtRun,           &testCount, &failCount);
	FL_UT_RUN_CATEGORY("UUID",               FlUuidUtRun,             &testCount, &failCount);
	FL_UT_RUN_CATEGORY("Unicode",            FlUnicodeUtRun,          &testCount, &failCount);
	FL_UT_RUN_CATEGORY("AES-256",            FlAes256UtRun,           &testCount, &failCount);
	FL_UT_RUN_CATEGORY("Win32FilePath",      FlWin32FilePathUtRun,    &testCount, &failCount);
	FL_UT_RUN_CATEGORY("Win32CommandLine",   FlWin32CommandLineUtRun, &testCount, &failCount);
	FL_UT_RUN_CATEGORY("VirtualHeap",        FlVirtualHeapUtRun,      &testCount, &failCount);
	FL_UT_RUN_CATEGORY("BlockPool",          FlBlockPoolUtRun,        &testCount, &failCount);
	FL_UT_RUN_CATEGORY("HTTP",               FlHttpUtRun,             &testCount, &failCount);
	FL_UT_RUN_CATEGORY("ApplicationData",    FlApplicationDataUtRun,  &testCount, &failCount);
	FL_UT_RUN_CATEGORY("FloatString",        FlFloatStringUtRun,      &testCount, &failCount);
	FL_UT_RUN_CATEGORY("IpAddress",          FlIpAddressUtRun,        &testCount, &failCount);
	FL_UT_RUN_CATEGORY("URL",                FlUrlUtRun,              &testCount, &failCount);
#ifdef FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT
	FL_UT_RUN_CATEGORY("DoubleString",       FlDoubleStringUtRun,     &testCount, &failCount);
#endif // FL_FLOAT_STRING_ENABLE_DOUBLE_SUPPORT

	printf("--------------------------------------------------\n");
	if (failCount == 0)
		printf("Result: PASS  (%zu/%zu cases passed)\n", testCount, testCount);
	else
		printf("Result: FAIL  (%zu/%zu cases passed)\n", testCount - failCount, testCount);

	return failCount == 0 ? 0 : 1;
}
