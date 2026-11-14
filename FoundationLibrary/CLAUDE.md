Foundation Library Project Directory Structure:
 - "FoundationLibrary/include/" (Header files of the Foundation Library)
 - "FoundationLibrary/source/" (Implementation source files of the Foundation Library)
 - "FoundationLibrary/ut/" (Unit tests of the Foundation Library)
 - "FoundationLibrary/ut/build_ut.bat" (Unit test build script)
 - "FoundationLibrary/ut/build" (UT build output binary directory)

Coding Conventions:
 - Write code in C99 (ISO/IEC 9899:1999) with compiler-specific intrinsics, following professional low-level systems programming practices.
 - Make sure that the code written is of robust, production quality.
 - For written code, robustness is always the first priority and performance is always the second priority.
 - When possible, write functional code to avoid side effects.
 - When possible, avoid modifying any global state.
 - Avoid complexity when writing code. Prefer simple solutions.
 - Prefer simple data structures over complex ones.
 - Prefer POD types over non-POD types. There should be a good reason for using a non-POD type.
 - Try to reuse existing code when possible instead of writing new code.
 - Avoid writing unnecessary code. Only write code when it is needed to implement a feature.
 - Prefer using types from <stddef.h> and <stdint.h>.
 - Prefer using size_t for indexing when the maximum index is not known at compile time.
 - Never use thread-local storage.
 - Use Allman style braces.
 - The body of an if, else, switch, for, while or do statement shall always be enclosed in braces, even when it is a single statement. The only exception is an if statement that directly follows an else ("else if").
 - Use screaming snake case ("SCREAMING_SNAKE_CASE") for naming macros, enum types and enum values.
 - Use Pascal case with an initial uppercase letter ("PascalCase") when naming functions, structure types, union types, typedefs and function pointer types.
 - Use camel case with an initial lowercase letter ("camelCase") when naming variables, structure members and function parameters.
 - Use uppercase letters for hexadecimal digits.
 - Use meaningful and descriptive names for functions, variables and macros.
 - Prefer clarity over brevity in identifier names. Avoid abbreviations.
 - Do not use acronyms that are not widely accepted, and use widely accepted ones only when necessary.
 - Avoid using single-letter names, except for simple loop counters and spatial coordinates. The letter n may be used for the number of iterations of a loop, as in "for (size_t n = GetItemCount(list), i = 0; i < n; i++)".
 - Whenever an object or function is declared or defined, its type shall be explicitly stated.
 - Functions with no parameters shall be declared and defined with a void parameter list.
 - A pointer parameter in a function prototype should be declared as a pointer to const if the pointer is not used to modify the addressed object.
 - Do not hide dereference operations inside macros or typedefs.
 - An identifier in an inner scope shall not use the same name as an identifier in an outer scope, thereby hiding that identifier.
 - The functions strdup, strndup and strerror from <string.h> shall not be used.
 - Assume that the target platform is little-endian.
 - Assume that the target platform is x86 with SSE4.2 (indicated by the C macro __i386__ or _M_IX86), x64 with SSE4.2 (indicated by the C macro __x86_64__ or _M_X64) or ARM64 with the Advanced SIMD extension (Neon) (indicated by the C macro __aarch64__ or _M_ARM64).
 - Assume that the compiler is MSVC (indicated by the C macro _MSC_VER), Clang (indicated by the C macro __clang__) or GCC (indicated by the C macro __GNUC__). Clang may also define _MSC_VER or __GNUC__, so when detecting the compiler check __clang__ first, then _MSC_VER, then __GNUC__.
 - Assume that dynamic memory allocations are 16-byte aligned.
 - Unreachable code must be marked as unreachable with a macro that expands to __assume(0) or __builtin_unreachable(), depending on the compiler.
 - Use the appropriate namespace (Fl prefix) for the current project.
 - Always name constant values.
 - Strings should always be UTF-8 unless another character encoding is required by an external API.
 - Strings should always be accompanied by their length in function parameters and in structure members. The length is expressed in characters and does not include the terminating null character.

Error Handling:
 - Avoid run-time failures by not acquiring unnecessary run-time resources. Avoid allocating dynamic memory when it is not needed. Avoid opening handles when they are not needed.
 - Avoid run-time failures by moving possible failure cases to compile time when possible.
 - If a failure case cannot be moved to compile time, move it to program initialization. Avoid writing possible run-time failure cases after program initialization.
 - Errors should be propagated through function return values. Error codes should be expressed as HRESULT. Include "FlHRESULT.h" instead of <Windows.h> for HRESULT; it includes <Windows.h> on Windows and provides replacements for other targets. Note that, when needed, HRESULT_FROM_WIN32 can be used to convert Win32 error codes to HRESULT.
 - Functions should always clean up before returning from recoverable errors.
 - Validate all external inputs at the boundary.
 - Avoid dynamic memory allocation after process initialization when possible.
 - Functions at the external boundary validate their input and return HRESULT. Internal functions that cannot fail with valid input and have no side effects should not return error codes. They should assert their preconditions instead.
 - Never ignore a return value that indicates an error. Discard other unused return values with an explicit (void) cast.

Security:
 - Write fault-tolerant code. The code written should be able to recover from run-time errors that occur after the program has finished initialization.
 - Avoid writing code that may have unexpected run-time behavior.
 - Avoid making calls into external code that may return run-time errors whenever possible.
 - Make sure that the written code can execute reliably over a long period of time.
 - Use static type checking.
 - Avoid calling any code that relies on the user locale. To ensure predictable and secure results, always use an explicit locale.
 - Use static and dynamic assertions as sanity checks.
 - Never trust user input. Always validate user input before using it.
 - Ensure security by always validating any data received over a network.
 - Use SAL (Microsoft source code annotation language) annotations to reduce C/C++ code defects. Include "FlSAL.h" for the annotation macros; it includes <sal.h> for MSVC and provides replacements for other compilers.

Performance:
 - Avoid writing pessimized code by avoiding commonly known performance issues.
 - Never acquire run-time resources inside a hot loop. Run-time resources needed inside a hot loop must be preallocated before entering the loop.
 - Be aware of what code may block, and avoid blocking inside loops. Be skeptical of external code. Do not trust it to be non-blocking or to have a predictable execution time.
 - Avoid making unnecessary copies of chunks of data or large objects.
 - When passing chunks of data or large objects to functions, pass them by pointer.
 - Prefer writing code that accesses memory in a predictable linear pattern.
 - Avoid prematurely multi-threading code. To allow possible future multi-threading, functions should be reentrant: no hidden shared mutable state, with all state passed through parameters.
 - Never create dedicated I/O threads. If non-blocking I/O is needed, OS-level asynchronous I/O should be used.
 - Avoid using strings as an internal data format unless needed. Prefer binary data over strings.
 - Prefer 32-bit floats over 64-bit floats.

Documentation:
 - Always write documentation for function declarations.
 - Always document header file function declarations in detail, in a style similar to Linux manual pages or the official Win32 API documentation.
 - Along with the function documentation, annotate function parameters and return values with SAL.
 - Always verify that the documentation you write is consistent with the SAL annotations.

Testing:
 - Code should be tested with unit tests (UTs).
 - Ensure the security of production code by always validating user input and by creating UTs that try to break the code being tested.
 - When creating UTs, plan how to cover all corner cases.
 - Never modify or remove existing UTs. If an existing UT is itself wrong or a requirement has changed, stop and report it.
 - After writing or modifying code, double-check that it follows these rules and run the unit tests for it.
 - UTs are not performance critical. Unlike all other code, UT cases do not need to follow the performance-related coding conventions.
 - In UTs, avoiding dynamic memory allocation is not necessary, unlike in other code.
 - After finishing any code modifications, always build and run all UTs to verify that they all pass. On Windows, use "FoundationLibrary/ut/build_ut.bat" to build and run the UTs.
 - Before reporting a task complete, verify that it actually works by running the UTs.
 - If compiling the UTs fails or there are any failing UT cases, resolve these issues. Fix failing UTs by correcting the code under test, never by changing the test.
 - Report outcomes faithfully. If tests fail, say so with the relevant output; if you did not run a verification step, say that rather than implying it succeeded.

Tools:
 - Use "FlSAL.h" instead of <sal.h> for annotation.
 - Use "FlHRESULT.h" instead of <Windows.h> for HRESULT.
 - Use MSVC compiler from Microsoft Visual Studio 2022 (64-bit)
 - Use .bat scripts for builds. "FoundationLibrary/ut/build_ut.bat" is to build and run UTs.
