// test.h: Rig's unit test harness, a few macros and no framework.
//
//   TEST(name) { CHECK(cond); CHECK_EQ(a, b); }
//
// TEST registers the function before main runs (a static object's
// constructor), so a test file needs no list of its tests. A failed check
// prints where and what, marks the test failed, and the test goes on.
// A test its host can't run calls test_skip and returns: it's said as
// SKIP, with why, and counted in the summary, as bin/run-tests says a
// debugger test on a host without the debugger.

#pragma once

#include "../../src/base.h"

typedef void (*Test_Function)();

void test_register(const char *name, const char *file, Test_Function function);
void test_fail(const char *file, int line, const char *message);
void test_fail_values(const char *file, int line, const char *check, s64 a, s64 b);
void test_check_str(const char *file, int line, const char *check, String actual, const char *expected);
void test_check_str(const char *file, int line, const char *check, const char *actual, const char *expected);
// Marks the running test skipped, saying why. A test that also failed a
// check is failed: a skip never hides a failure.
void test_skip(const char *why);

#ifndef _WIN32
// mincore's answer for a page: unsigned char on Linux, char on macOS.
#ifdef __APPLE__
typedef char Mincore_Vector;
#else
typedef unsigned char Mincore_Vector;
#endif

// The signal a process dies of when it touches pages that are mapped but
// that nothing may touch, as os_reserve_inaccessible's: SIGSEGV on Linux,
// SIGBUS on macOS.
#ifdef __APPLE__
#define TEST_FAULT_SIGNAL SIGBUS
#else
#define TEST_FAULT_SIGNAL SIGSEGV
#endif

// True when no mapping holds `address`, as after os_release_inaccessible:
// on Linux mincore fails with ENOMEM there; on macOS, whose mincore
// answers for any address, the region mach_vm_region finds from it starts
// above it, or there's none.
bool test_range_is_free(const void *address);
#endif

// sprintf, for text written into a buffer sized for it beforehand: macOS's
// SDK marks sprintf itself deprecated, which would warn.
int test_sprintf(char *at, const char *format, ...);

struct Test_Registrar {
    Test_Registrar(const char *name, const char *file, Test_Function function) { test_register(name, file, function); }
};

#define TEST(name)                                                    \
    static void test_##name();                                        \
    static Test_Registrar test_registrar_##name(#name, __FILE__, test_##name); \
    static void test_##name()

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) test_fail(__FILE__, __LINE__, "CHECK(" #cond ")"); \
    } while (0)

// Compares two integers (any integer types, or pointers cast to them) and
// prints both when they differ.
#define CHECK_EQ(a, b)                                                                     \
    do {                                                                                   \
        s64 check_a_ = (s64)(a), check_b_ = (s64)(b);                                      \
        if (check_a_ != check_b_)                                                          \
            test_fail_values(__FILE__, __LINE__, "CHECK_EQ(" #a ", " #b ")", check_a_, check_b_); \
    } while (0)

// Compares a String or a C string with an expected C string, byte for byte,
// and prints both when they differ.
#define CHECK_STR(actual, expected) \
    test_check_str(__FILE__, __LINE__, "CHECK_STR(" #actual ", " #expected ")", (actual), (expected))
