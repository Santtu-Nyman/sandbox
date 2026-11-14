/*
	Foundation Library unit test infrastructure by Santtu S. Nyman.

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

		Shared infrastructure for all Foundation Library unit test modules.

		Each UT module exposes a single run function with the signature:

			void FlXxxUtRun(_Inout_ size_t* testCount, _Inout_ size_t* failCount);

		The counters are counted in test cases, not in checks.  The run function
		increments *testCount by one for every test case it runs and *failCount
		by one for every test case in which at least one check failed.  A test
		case is one written test function, so a test case that repeats the same
		check over a table of inputs, over a range of parameters or over every
		prefix of an input is still one test case.  The reported numbers
		therefore say how many of the written test cases pass, which does not
		change when a case is given more inputs to cover.

		A test case is a function with the signature:

			void FlXxxUtCaseName(_Inout_ size_t* testCount, _Inout_ size_t* failCount);

		and it is run from the run function with the FL_UT_RUN_CASE macro, which
		is what turns the checks of the case into the single case result.  Inside
		a test case the counters count checks, so every check that fails still
		prints its own diagnostic line.

		Both macros depend on the parameter names being exactly testCount and
		failCount, so all UT functions must use those names for the counter
		parameters.
*/

#ifndef FL_UT_H
#define FL_UT_H

#include <stddef.h>
#include <stdio.h>
#include "FlSAL.h"

// Evaluates condition, increments *testCount, and on failure increments
// *failCount and prints a diagnostic line.  testCount and failCount must be
// the names of the size_t pointer parameters in scope where this macro is used.
#define FL_UT_CHECK(condition, test_name) \
	do { \
		++(*testCount); \
		if (!(condition)) \
		{ \
			++(*failCount); \
			printf("FAIL [%s]: %s\n", (test_name), #condition); \
		} \
	} while (0)

// Runs one test case and counts it as one test, whatever number of checks the
// case performs.  The case counts as failed when at least one of its checks
// failed.  The checks of the case are counted into counters of their own, so a
// case that covers more inputs does not change the reported numbers, and every
// failing check still prints its own diagnostic line.  testCount and failCount
// must be the names of the size_t pointer parameters in scope where this macro
// is used.
#define FL_UT_RUN_CASE(case_function) \
	do { \
		size_t caseCheckCount = 0; \
		size_t caseCheckFailCount = 0; \
		(case_function)(&caseCheckCount, &caseCheckFailCount); \
		++(*testCount); \
		if (caseCheckFailCount != 0) \
		{ \
			++(*failCount); \
		} \
	} while (0)

#endif // FL_UT_H
