// test_interp.cpp: the IR interpreter (issue #114): Rig's IR run inside the
// compiler, with the meaning the LLVM backend gives it. Most tests lower a
// program from source (helpers.cpp's lower_source) and run one of its
// procedures. The ones that need IR lowering never makes (operands it never
// gives, a panic without its prefix, a relocation to a later global, a
// mismatched call's effects that source hides), or that would be awkward to
// write as source (a module growing between runs, a relocation to a C
// function that isn't there, a call of a stray address or of a native one
// of the test's own, 65,537 procedures), build it by hand. Then the call
// thunks' tests (thunk.h) call C functions through them directly, in this
// process, and the next ones have interpreted code call C, as a program
// does. The last ones run bin/unit-tests --interpret (interpret_mode.cpp)
// as a child process, which interprets a whole program as bin/run-tests
// does each of tests/run.

#include "test.h"

#include <locale.h>  // setlocale and localeconv, for interp_keeps_a_runs_c_locale_apart_from_the_compilers
#include <math.h>    // copysignf, hypotf, ldexp, sqrt, sqrtf and sqrtl, for thunk_float_results and interp_finds_c_functions_by_name
#include <time.h>    // time, for interp_recursion_to_the_limit; time, localtime and difftime, for interp_finds_c_functions_by_name
#ifdef _WIN32
#include <ctype.h>    // toupper, isalpha, for interp_finds_c_functions_by_name
#include <errno.h>    // ERANGE, for interp_windows_shares_the_compilers_streams_and_errno
#include <process.h>  // _getpid, for interp_calls_a_windows_function
#else
#include <dlfcn.h>         // dlopen, dlsym, RTLD_LAZY, RTLD_NOLOAD and RTLD_DEFAULT, for interp_finds_c_functions_by_name
#include <execinfo.h>      // backtrace, for thunk_unwinds_through_the_thunk
#include <pthread.h>       // pthread_atfork, for interp_finds_c_functions_by_name
#include <signal.h>        // the crash signals, and sigaction, for the tests of C that crashes or calls Rig
#include <sys/resource.h>  // getrlimit and setrlimit, for interpret_mode_keeps_output_when_c_crashes
#include <unwind.h>        // _Unwind_Backtrace, for thunk_unwinds_the_callers_registers
#endif

// The index of m's procedure `name`, which must be there.
static s32 interp_test_proc(Ir_Module *m, const char *name) {
    for (s64 i = 0; i < m->procs.count; i++) {
        if (string_eq(m->procs[i]->name, str(name))) return (s32)i;
    }
    fprintf(stderr, "interp_test_proc: no procedure '%s'\n", name);
    RIG_ASSERT(false);
    return -1;
}

// The index of m's global `name`, which must be there.
static s32 interp_test_global(Ir_Module *m, const char *name) {
    for (s64 i = 0; i < m->globals.count; i++) {
        if (string_eq(m->globals[i].name, str(name))) return (s32)i;
    }
    fprintf(stderr, "interp_test_global: no global '%s'\n", name);
    RIG_ASSERT(false);
    return -1;
}

// Runs m's procedure `name`, which takes no arguments, in `in`, into *r.
// A failure that wasn't expected prints its message, so a broken test says
// why.
static void interp_test_run(Interp *in, Ir_Module *m, const char *name, Arena *a, Interp_Result *r) {
    interp_run(in, interp_test_proc(m, name), {}, a, r);
    if (!r->ok) fprintf(stderr, "  %s failed: " STR_FMT "\n", name, STR_ARG(r->message));
}

static void interp_test_free(Interp_Result *r) {
    array_free(&r->results);
    array_free(&r->frames);
}

// m's procedure `name`, which takes no arguments, run in `in`, which must
// succeed and give one result: that result, or all ones when it fails.
static u64 interp_test_value_in(Arena *a, Interp *in, Ir_Module *m, const char *name) {
    Interp_Result r = {};
    interp_test_run(in, m, name, a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    u64 value = r.ok && r.results.count == 1 ? r.results[0] : ~(u64)0;
    interp_test_free(&r);
    return value;
}

// interp_test_value_in in an interpreter of its own.
static u64 interp_test_value(Arena *a, Ir_Module *m, const char *name) {
    Interp *in = interp_new(m);
    u64 value = interp_test_value_in(a, in, m, name);
    interp_free(in);
    return value;
}

// The C function the interpreter finds by `name`, looked up as it does: the
// compiler's own table first (the standard C library on Windows; what
// libc_nonshared.a links in on Linux), then the system's, on Windows by
// the name the backend declares.
static void *interp_test_c_function(const char *name) {
    void *f = interp_c_library_function(str(name));
#ifdef _WIN32
    return f ? f : os_find_c_function(ir_windows_c_name(str(name)));
#else
    return f ? f : os_find_c_function(str(name));
#endif
}

// Runs m's procedure `name`, which takes no arguments, and checks that it
// fails with `message`, its one frame `name` itself at line:col.
static void interp_test_fails_at(Interp *in, Ir_Module *m, const char *name, Arena *a, const char *message,
                                 s32 line, s32 col) {
    Interp_Result r = {};
    interp_run(in, interp_test_proc(m, name), {}, a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, message);
    CHECK_EQ(r.frames.count, 1);
    if (r.frames.count == 1) {
        CHECK_STR(r.frames[0].proc, name);
        CHECK_EQ(r.frames[0].pos.line, line);
        CHECK_EQ(r.frames[0].pos.col, col);
    }
    interp_test_free(&r);
}

TEST(interp_returns_a_constant) {
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "answer :: () -> int { return 42; }\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "answer"), 42);
    // Rig's main is C's, with the int result C's runtime hands to exit: 0.
    CHECK_EQ(interp_test_value(&a, m, "main"), 0);
    arena_free(&a);
}

TEST(interp_integer_ops_wrap) {
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "up :: () -> s8 { x : s8 = 127; return x + 1; }\n"
                                "carried :: () -> u8 { x : u8 = 200; return x + 100; }\n"
                                "carried_to_zero :: () -> bool { x : u8 = 255; return x + 1 == 0; }\n"
                                "carried_negative :: () -> bool { x : s16 = 32767; return x + 1 < 0; }\n"
                                "down :: () -> u64 { x : u64 = 0; return x - 1; }\n"
                                "times :: () -> u32 { x : u32 = 65536; return x * x + 3; }\n"
                                "negative :: () -> s16 { x : s16 = 300; return x * -200; }\n"
                                "quotient :: () -> s8 { x : s8 = -7; return x / 2; }\n"
                                "remainder :: () -> s8 { x : s8 = -7; return x % 2; }\n"
                                "wide_quotient :: () -> s16 { x : s16 = -30000; return x / 7; }\n"
                                "widened :: () -> int { x : s8 = -5; return cast(int) x; }\n"
                                "widened_32 :: () -> s32 { x : s8 = -5; return cast(s32) x; }\n"
                                "widened_16 :: () -> s16 { x : s8 = -5; return cast(s16) x; }\n"
                                "zero_extended :: () -> int { x : u8 = 200; return cast(int) x; }\n"
                                "truncated :: () -> s8 { x : int = 300; return cast,trunc(s8) x; }\n"
                                "by_minus_one :: () -> s64 { x : s64 = 5; y : s64 = -1; return x / y; }\n"
                                "lowest_by_minus_one :: () -> s8 { x : s8 = -128; y : s8 = -1; return x / y; }\n"
                                "lowest_remainder :: () -> s8 { x : s8 = -128; y : s8 = -1; return x % y; }\n"
                                "unsigned_quotient :: () -> u64 {\n"
                                "    x : u64 = 0xFFFF_FFFF_FFFF_FFFF;\n"
                                "    return x / 2;\n"
                                "}\n"
                                "unsigned_remainder :: () -> u64 {\n"
                                "    x : u64 = 0xFFFF_FFFF_FFFF_FFFF;\n"
                                "    return x % 10;\n"
                                "}\n"
                                "small_unsigned :: () -> u8 { x : u8 = 250; return x / 3; }\n"
                                "bitwise :: () -> u8, u8, u8, u8, bool, bool {\n"
                                "    x : u8 = 0b1100_1010;\n"
                                "    y : u8 = 0b1010_0110;\n"
                                "    yes := true;\n"
                                "    no := false;\n"
                                "    return x ^ y, ~x, x & y, x | y, !yes, !no;\n"
                                "}\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "up"), 0x80);  // -128 as an i8's bits
    // A sum that carries past its width is cut back to it at once, before
    // anything uses it: 300 is 0x12C, 256 is 0x100, and 32768 is 0x8000,
    // -32768 as an i16's bits.
    CHECK_EQ(interp_test_value(&a, m, "carried"), 0x2C);
    CHECK_EQ(interp_test_value(&a, m, "carried_to_zero"), 1);
    CHECK_EQ(interp_test_value(&a, m, "carried_negative"), 1);
    CHECK(interp_test_value(&a, m, "down") == ~(u64)0);
    CHECK_EQ(interp_test_value(&a, m, "times"), 3);  // 2^32 wraps to 0
    CHECK_EQ(interp_test_value(&a, m, "negative"), (u16)(s16)(300 * -200));  // -60000 wraps to 5536
    // A signed operand narrower than 64 bits is read sign-extended: -7, not
    // the 249 its bits are unsigned; the result is cut back to its width.
    CHECK_EQ(interp_test_value(&a, m, "quotient"), 0xFD);   // -3
    CHECK_EQ(interp_test_value(&a, m, "remainder"), 0xFF);  // -1, the dividend's sign
    CHECK_EQ(interp_test_value(&a, m, "wide_quotient"), (u16)(s16)(-30000 / 7));
    CHECK(interp_test_value(&a, m, "widened") == ~(u64)4);  // -5 sign-extended to 64 bits
    // To a narrower type, the copies of the sign stop at its width.
    CHECK_EQ(interp_test_value(&a, m, "widened_32"), 0xFFFFFFFB);
    CHECK_EQ(interp_test_value(&a, m, "widened_16"), 0xFFFB);
    CHECK_EQ(interp_test_value(&a, m, "zero_extended"), 200);  // 0xC8's top bit not copied up
    CHECK_EQ(interp_test_value(&a, m, "truncated"), 0x2C);     // 0x12C cut to 8 bits
    // A divisor that is -1 when the program runs: lowering selects 1 in its
    // place and the negation for the quotient, which wraps for the most
    // negative value, with remainder 0.
    CHECK(interp_test_value(&a, m, "by_minus_one") == ~(u64)4);  // -5
    CHECK_EQ(interp_test_value(&a, m, "lowest_by_minus_one"), 0x80);
    CHECK_EQ(interp_test_value(&a, m, "lowest_remainder"), 0);
    // Unsigned operands are read as they are, never sign-extended: the
    // largest u64 isn't -1.
    CHECK_EQ(interp_test_value(&a, m, "unsigned_quotient"), 0x7FFFFFFFFFFFFFFF);
    CHECK_EQ(interp_test_value(&a, m, "unsigned_remainder"), 5);
    CHECK_EQ(interp_test_value(&a, m, "small_unsigned"), 83);
    // The bitwise operators, ~ and ! among them: lowering makes each an xor,
    // with all ones and with 1.
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "bitwise", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 6);
    if (r.results.count == 6) {
        CHECK_EQ(r.results[0], 0x6C);  // 0b0110_1100
        CHECK_EQ(r.results[1], 0x35);  // 0b0011_0101, kept to 8 bits
        CHECK_EQ(r.results[2], 0x82);  // 0b1000_0010
        CHECK_EQ(r.results[3], 0xEE);  // 0b1110_1110
        CHECK_EQ(r.results[4], 0);
        CHECK_EQ(r.results[5], 1);
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_signed_division_by_minus_one) {
    // Lowering never divides by -1 (LLVM leaves the most negative value by
    // -1 undefined; it computes 0 - a instead), but IR built by hand may:
    // the interpreter gives Rig's answer (spec 5.4), the most negative value
    // itself, remainder 0, where C++'s / would trap.
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    Ir_Proc *p = new_proc_returning(m, &a, "divide", IR_I64);
    array_add(&p->results, {IR_I64, IR_EXT_NONE, 0});
    s32 b = ir_new_block(&a, p);
    s32 most_negative = emit_const(p, b, IR_I64, (u64)INT64_MIN);
    s32 minus_one = emit_const(p, b, IR_I64, ~(u64)0);
    s32 quotient = emit_binary(p, b, IR_SDIV, IR_I64, most_negative, minus_one);
    s32 remainder = emit_binary(p, b, IR_SREM, IR_I64, most_negative, minus_one);
    Ir_Instr *ret = ir_emit(p, b, IR_RET, IR_VOID);
    array_add(&ret->args, quotient);
    array_add(&ret->args, remainder);
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "divide", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 2);
    if (r.results.count == 2) {
        CHECK(r.results[0] == (u64)INT64_MIN);
        CHECK_EQ(r.results[1], 0);
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_switch_by_hand) {
    // A switch goes to the block of the case whose value is its operand's,
    // compared as the type's bits (255 is an i8's -1), or to its default.
    // Issue #222.
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    Ir_Proc *p = new_proc_returning(m, &a, "pick", IR_I64);
    s32 x = ir_add_param(p, IR_I8, IR_EXT_NONE);
    s32 b0 = ir_new_block(&a, p), b1 = ir_new_block(&a, p), b2 = ir_new_block(&a, p), b3 = ir_new_block(&a, p);
    Ir_Instr *dispatch = ir_emit(p, b0, IR_SWITCH, IR_I8);
    dispatch->a = x;
    dispatch->target = b3;
    array_add(&dispatch->cases, Ir_Case{1, b1});
    array_add(&dispatch->cases, Ir_Case{255, b2});
    emit_ret(p, b1, emit_const(p, b1, IR_I64, 10));
    emit_ret(p, b2, emit_const(p, b2, IR_I64, 20));
    emit_ret(p, b3, emit_const(p, b3, IR_I64, 30));
    Interp *in = interp_new(m);
    u64 picks[3][2] = {{1, 10}, {255, 20}, {7, 30}};
    for (s64 i = 0; i < 3; i++) {
        Array<u64> args = {};
        array_add(&args, picks[i][0]);
        Interp_Result r = {};
        interp_run(in, interp_test_proc(m, "pick"), args, &a, &r);
        CHECK(r.ok);
        CHECK_EQ(r.results.count, 1);
        if (r.results.count == 1) CHECK_EQ(r.results[0], picks[i][1]);
        array_free(&args);
        interp_test_free(&r);
    }
    interp_free(in);
    arena_free(&a);
}

TEST(interp_shifts_mask_their_amount) {
    // Lowering masks every shift's amount to the width; the interpreter
    // does too, rather than shift by the width or more, which C++ leaves
    // undefined. So shl i32 1, 33 shifts by 1. What a left shift carries
    // past the width is cut off: 0x80000001's top bit goes.
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    Ir_Proc *p = new_proc_returning(m, &a, "shifts", IR_I32);
    array_add(&p->results, {IR_I32, IR_EXT_NONE, 0});
    array_add(&p->results, {IR_I32, IR_EXT_NONE, 0});
    array_add(&p->results, {IR_I32, IR_EXT_NONE, 0});
    s32 b = ir_new_block(&a, p);
    s32 one = emit_const(p, b, IR_I32, 1);
    s32 top = emit_const(p, b, IR_I32, 0x80000000);
    s32 top_and_one = emit_const(p, b, IR_I32, 0x80000001);
    s32 amount = emit_const(p, b, IR_I32, 33);
    s32 left = emit_binary(p, b, IR_SHL, IR_I32, one, amount);
    s32 logical = emit_binary(p, b, IR_LSHR, IR_I32, top, amount);
    s32 arithmetic = emit_binary(p, b, IR_ASHR, IR_I32, top, amount);
    s32 carried = emit_binary(p, b, IR_SHL, IR_I32, top_and_one, amount);
    Ir_Instr *ret = ir_emit(p, b, IR_RET, IR_VOID);
    array_add(&ret->args, left);
    array_add(&ret->args, logical);
    array_add(&ret->args, arithmetic);
    array_add(&ret->args, carried);
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "shifts", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 4);
    if (r.results.count == 4) {
        CHECK_EQ(r.results[0], 2);
        CHECK_EQ(r.results[1], 0x40000000);
        CHECK_EQ(r.results[2], 0xC0000000);  // the sign bit copied in, the value kept to 32 bits
        CHECK_EQ(r.results[3], 2);           // 0x100000002 cut to 32 bits
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_comparisons_signed_and_unsigned) {
    // The same bits compare differently by the predicate's sign: an s32 -1
    // is below 1, a u32 0xFFFFFFFF above it.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "compare :: () -> bool, bool, bool, bool, bool, bool, bool, bool, bool,\n"
                                "                 bool, bool, bool, bool {\n"
                                "    a : s32 = -1;\n"
                                "    b : s32 = 1;\n"
                                "    c : u32 = 4294967295;\n"
                                "    d : u32 = 1;\n"
                                "    low : s8 = -128;\n"
                                "    high : s8 = 127;\n"
                                "    return a < b, c > d, b < a, d >= c, low < high, a == -1, a <= b, b > a, b >= a,\n"
                                "           c < d, c <= d, d < c, d <= c;\n"
                                "}\n"
                                "equal :: () -> bool, bool, bool, bool, bool, bool, bool, bool, bool, bool, bool, bool {\n"
                                "    a : s32 = -1;\n"
                                "    same_a : s32 = -1;\n"
                                "    b : s32 = 1;\n"
                                "    c : u32 = 4294967295;\n"
                                "    same_c : u32 = 4294967295;\n"
                                "    return a <= same_a, a < same_a, a > same_a, a >= same_a,\n"
                                "           c <= same_c, c < same_c, c > same_c, c >= same_c,\n"
                                "           a == same_a, a != same_a, a == b, a != b;\n"
                                "}\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "compare", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 13);
    if (r.results.count == 13) {
        CHECK_EQ(r.results[0], 1);
        CHECK_EQ(r.results[1], 1);
        CHECK_EQ(r.results[2], 0);
        CHECK_EQ(r.results[3], 0);
        CHECK_EQ(r.results[4], 1);
        CHECK_EQ(r.results[5], 1);
        CHECK_EQ(r.results[6], 1);  // -1 <= 1, which unsigned (0xFFFFFFFF) it isn't
        CHECK_EQ(r.results[7], 1);  // 1 > -1
        CHECK_EQ(r.results[8], 1);  // 1 >= -1
        // Unsigned, 0xFFFFFFFF is above 1, though signed it would be -1.
        CHECK_EQ(r.results[9], 0);
        CHECK_EQ(r.results[10], 0);
        CHECK_EQ(r.results[11], 1);
        CHECK_EQ(r.results[12], 1);
    }
    interp_test_free(&r);
    // Equal operands tell each strict predicate from its non-strict one:
    // <= and >= hold, < and > don't, signed and unsigned.
    interp_test_run(in, m, "equal", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 12);
    if (r.results.count == 12) {
        static const u64 expected[12] = {1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1};
        for (s64 k = 0; k < 12; k++) CHECK_EQ(r.results[k], expected[k]);
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_floats) {
    // (An untyped float meeting no type is a float32: the variables that
    // must be doubles say so.)
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "sum :: () -> float64 { x : float64 = 0.1; y : float64 = 0.2; return x + y; }\n"
                                "difference :: () -> float64 { x : float64 = 0.3; y : float64 = 0.1; return x - y; }\n"
                                "single_difference :: () -> float32 {\n"
                                "    x : float32 = 0.3;\n"
                                "    y : float32 = 0.1;\n"
                                "    return x - y;\n"
                                "}\n"
                                "small_signed :: () -> float64 { x : s8 = -1; return cast(float64) x; }\n"
                                "doubled :: () -> float32 { x : float32 = 3.4028235e38; return x * 2; }\n"
                                "narrowed :: () -> float32 { x : float64 = 1.1; return cast(float32) x; }\n"
                                "negated :: () -> float64 { x : float64 = 0.0; return -x; }\n"
                                "not_a_number :: () -> bool { z := 0.0; n := z / z; return n != n; }\n"
                                "nan_to_int :: () -> int { z := 0.0; return cast(int) (z / z); }\n"
                                "saturated :: () -> s32 { big : float64 = 1e30; return cast(s32) big; }\n"
                                "rounded_once :: () -> float32 { x := 9007199791611905; return cast(float32) x; }\n"
                                "unsigned_rounded_once :: () -> float32 {\n"
                                "    x : u64 = 0x8000_0080_0000_0001;\n"
                                "    return cast(float32) x;\n"
                                "}\n"
                                "single_negated :: () -> float32 { x : float32 = 0.0; return -x; }\n"
                                "widened :: () -> float64 { x : float32 = 0.1; return cast(float64) x; }\n"
                                "unsigned_to_double :: () -> float64 {\n"
                                "    x : u64 = 0xFFFF_FFFF_FFFF_FFFF;\n"
                                "    return cast(float64) x;\n"
                                "}\n"
                                "unsigned_to_single :: () -> float32 {\n"
                                "    x : u64 = 0xFFFF_FFFF_FFFF_FFFF;\n"
                                "    return cast(float32) x;\n"
                                "}\n"
                                "single_to_int :: () -> int { f : float32 = -2.5; return cast(int) f; }\n"
                                "negative_to_s32 :: () -> s32 { f : float64 = -2.5; return cast(s32) f; }\n"
                                "single_to_s8 :: () -> s8 { f : float32 = -2.5; return cast(s8) f; }\n"
                                "single_saturated :: () -> s32 { f : float32 = 3e9; return cast(s32) f; }\n"
                                "low_saturated :: () -> s32 { big : float64 = -1e30; return cast(s32) big; }\n"
                                "at_the_limit :: () -> s32 { x : float64 = 2147483648.0; return cast(s32) x; }\n"
                                "to_u8 :: () -> u8 { big : float64 = 1e30; return cast(u8) big; }\n"
                                "to_u8_just_past :: () -> u8 { x : float64 = 300.0; return cast(u8) x; }\n"
                                "to_u64 :: () -> u64 { big : float64 = 1e30; return cast(u64) big; }\n"
                                "to_u64_at_the_limit :: () -> u64 {\n"
                                "    x : float64 = 18446744073709551616.0;\n"
                                "    return cast(u64) x;\n"
                                "}\n"
                                "negative_to_u32 :: () -> u32 { neg : float64 = -5.5; return cast(u32) neg; }\n"
                                "small_negative_to_u32 :: () -> u32 { neg : float64 = -0.5; return cast(u32) neg; }\n"
                                "nan_to_u16 :: () -> u16 { z := 0.0; return cast(u16) (z / z); }\n"
                                "ordered :: () -> bool, bool, bool, bool, bool, bool, bool {\n"
                                "    z := 0.0;\n"
                                "    n := z / z;\n"
                                "    one := 1.0;\n"
                                "    return n < one, n <= one, n > one, n >= one, n == n, one <= one, one >= one;\n"
                                "}\n"
                                "single_sum :: () -> float32 { x : float32 = 0.1; y : float32 = 0.2; return x + y; }\n"
                                "product :: () -> float64 { x : float64 = 0.1; y : float64 = 3.0; return x * y; }\n"
                                "quotient :: () -> float64 { x : float64 = 0.1; y : float64 = 3.0; return x / y; }\n"
                                "single_order :: () -> bool, bool, bool, bool, bool, bool, bool, bool, bool, bool, bool,\n"
                                "                      bool {\n"
                                "    one : float32 = 1.0;\n"
                                "    two : float32 = 2.0;\n"
                                "    return one < two, two < one, one > two, two > one, one < one, one > one,\n"
                                "           one <= two, two <= one, one >= two, two >= one, one == one, one != one;\n"
                                "}\n"
                                "double_order :: () -> bool, bool, bool, bool, bool, bool, bool, bool, bool, bool, bool,\n"
                                "                      bool {\n"
                                "    one : float64 = 1.0;\n"
                                "    two : float64 = 2.0;\n"
                                "    return one < two, two < one, one > two, two > one, one < one, one > one,\n"
                                "           one <= two, two <= one, one >= two, two >= one, one == one, one != one;\n"
                                "}\n"
                                "main :: () { }\n");
    volatile f64 tenth = 0.1, fifth = 0.2;
    CHECK_EQ(interp_test_value(&a, m, "sum"), f64_bits(tenth + fifth));
    volatile f64 three_tenths = 0.3;
    CHECK_EQ(interp_test_value(&a, m, "difference"), f64_bits(three_tenths - tenth));
    volatile f32 single_three_tenths = 0.3f, single_tenth = 0.1f;
    CHECK_EQ(interp_test_value(&a, m, "single_difference"), interp_f32_bits(single_three_tenths - single_tenth));
    volatile f32 single_fifth = 0.2f;
    CHECK_EQ(interp_test_value(&a, m, "single_sum"), interp_f32_bits(single_tenth + single_fifth));
    volatile f64 three = 3.0;
    CHECK_EQ(interp_test_value(&a, m, "product"), f64_bits(tenth * three));
    CHECK_EQ(interp_test_value(&a, m, "quotient"), f64_bits(tenth / three));
    // A narrow signed integer converts from its own width, sign and all.
    CHECK(interp_test_value(&a, m, "small_signed") == f64_bits(-1.0));
    CHECK_EQ(interp_test_value(&a, m, "doubled"), 0x7F800000);  // +inf
    volatile f64 one_point_one = 1.1;
    CHECK_EQ(interp_test_value(&a, m, "narrowed"), interp_f32_bits((f32)one_point_one));
    CHECK(interp_test_value(&a, m, "negated") == f64_bits(-0.0));
    CHECK_EQ(interp_test_value(&a, m, "not_a_number"), 1);
    CHECK_EQ(interp_test_value(&a, m, "nan_to_int"), 0);
    CHECK_EQ(interp_test_value(&a, m, "saturated"), INT32_MAX);
    // 2^53 + 2^29 + 1 straight to the nearest float, 2^53 + 2^30: through
    // the nearest double, 2^53 + 2^29, it would round twice, the second
    // time from a tie down to 2^53. The test's own conversions show the
    // two differ.
    volatile s64 odd = 9007199791611905;
    volatile f64 odd_double = (f64)odd;
    CHECK(interp_f32_bits((f32)odd) != interp_f32_bits((f32)odd_double));
    CHECK_EQ(interp_test_value(&a, m, "rounded_once"), interp_f32_bits((f32)odd));
    // The same unsigned: 2^63 + 2^39 + 1 is 2^63 + 2^40 as a float, but
    // through the nearest double, 2^63 + 2^39, a tie, it would be 2^63.
    volatile u64 odd_unsigned = 0x8000008000000001;
    volatile f64 odd_unsigned_double = (f64)odd_unsigned;
    CHECK(interp_f32_bits((f32)odd_unsigned) != interp_f32_bits((f32)odd_unsigned_double));
    CHECK_EQ(interp_f32_bits((f32)odd_unsigned), 0x5F000001);
    CHECK_EQ(interp_test_value(&a, m, "unsigned_rounded_once"), interp_f32_bits((f32)odd_unsigned));
    // An f32's sign is its bit 31, not 63.
    CHECK_EQ(interp_test_value(&a, m, "single_negated"), 0x80000000);
    CHECK(interp_test_value(&a, m, "widened") == f64_bits((f64)single_tenth));
    // The largest u64 is no -1: it rounds up to 2^64.
    CHECK(interp_test_value(&a, m, "unsigned_to_double") == f64_bits(18446744073709551616.0));
    CHECK_EQ(interp_test_value(&a, m, "unsigned_to_single"), 0x5F800000);  // 2^64
    // An f32 converts from its own bits, saturating as a double does.
    CHECK(interp_test_value(&a, m, "single_to_int") == ~(u64)1);  // -2
    // A negative result in range is cut to the type's width, as any value.
    CHECK_EQ(interp_test_value(&a, m, "negative_to_s32"), 0xFFFFFFFE);  // -2
    CHECK_EQ(interp_test_value(&a, m, "single_to_s8"), 0xFE);
    CHECK_EQ(interp_test_value(&a, m, "single_saturated"), INT32_MAX);
    // The signed range's ends: below it the most negative, and 2^31, the
    // first value past it, the largest.
    CHECK_EQ(interp_test_value(&a, m, "low_saturated"), 0x80000000);
    CHECK_EQ(interp_test_value(&a, m, "at_the_limit"), INT32_MAX);
    // Unsigned: past the range the largest, 2^64 too; below it, -0.5 (whose
    // whole part is -0.0) included, and NaN, 0.
    CHECK_EQ(interp_test_value(&a, m, "to_u8"), 255);
    CHECK_EQ(interp_test_value(&a, m, "to_u8_just_past"), 255);
    CHECK(interp_test_value(&a, m, "to_u64") == ~(u64)0);
    CHECK(interp_test_value(&a, m, "to_u64_at_the_limit") == ~(u64)0);
    CHECK_EQ(interp_test_value(&a, m, "negative_to_u32"), 0);
    CHECK_EQ(interp_test_value(&a, m, "small_negative_to_u32"), 0);
    CHECK_EQ(interp_test_value(&a, m, "nan_to_u16"), 0);
    // <, <=, >, >= and == are ordered: false with a NaN.
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "ordered", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 7);
    if (r.results.count == 7) {
        for (s64 k = 0; k < 5; k++) CHECK_EQ(r.results[k], 0);
        CHECK_EQ(r.results[5], 1);
        CHECK_EQ(r.results[6], 1);
    }
    interp_test_free(&r);
    // Without a NaN, each comparison points its own way, and only <=, >=
    // and == hold between equal operands; the same in either precision.
    const char *orders[] = {"single_order", "double_order"};
    for (const char *name : orders) {
        interp_test_run(in, m, name, &a, &r);
        CHECK(r.ok);
        CHECK_EQ(r.results.count, 12);
        if (r.results.count == 12) {
            static const u64 expected[12] = {1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 1, 0};
            for (s64 k = 0; k < 12; k++) CHECK_EQ(r.results[k], expected[k]);
        }
        interp_test_free(&r);
    }
    interp_free(in);

    // A float constant is a double's bits, rounded to the nearest float
    // for an f32: one twice float's largest overflows to +inf. The checker
    // refuses that constant in source, so it's built by hand.
    Ir_Module *by_hand = arena_new<Ir_Module>(&a);
    Ir_Proc *p = new_proc_returning(by_hand, &a, "overflow", IR_F32);
    s32 b = ir_new_block(&a, p);
    emit_ret(p, b, emit_const(p, b, IR_F32, f64_bits(3.4028235e38 * 2)));
    CHECK_EQ(interp_test_value(&a, by_hand, "overflow"), 0x7F800000);
    arena_free(&a);
}

TEST(interp_locals_structs_arrays_views) {
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "Vec2 :: struct { x: int; y: int; }\n"
                                "sum :: (v: []int) -> int {\n"
                                "    s := 0;\n"
                                "    for v { s += it; }\n"
                                "    return s;\n"
                                "}\n"
                                "field :: () -> int {\n"
                                "    numbers := int.[1, 2, 3, 4];\n"
                                "    view : []int = numbers;\n"
                                "    p : Vec2;\n"
                                "    p.x = sum(view);\n"
                                "    p.y = 7;\n"
                                "    q := p;\n"
                                "    q.y = 8;\n"
                                "    return q.x * 100 + p.y * 10 + q.y;\n"
                                "}\n"
                                "as_bool :: () -> bool {\n"
                                "    byte : u8 = 2;\n"
                                "    return (cast(*bool) *byte).*;\n"
                                "}\n"
                                "zeroed :: () -> int {\n"
                                "    total := 0;\n"
                                "    n := 0;\n"
                                "    while n < 2 {\n"
                                "        v : Vec2;\n"
                                "        total += v.x;\n"
                                "        v.x = 99;\n"
                                "        n += 1;\n"
                                "    }\n"
                                "    return total;\n"
                                "}\n"
                                "aligned :: () -> int, int, int, int, int {\n"
                                "    b1 : u8 = 1;\n"
                                "    i : int = 2;\n"
                                "    b2 : u8 = 3;\n"
                                "    f : float64 = 4.0;\n"
                                "    b3 : u8 = 5;\n"
                                "    v : Vec2;\n"
                                "    b4 : u8 = 6;\n"
                                "    h : u16 = 7;\n"
                                "    b5 : u8 = 8;\n"
                                "    w : u32 = 9;\n"
                                "    return cast(int) *i % 8, cast(int) *f % 8, cast(int) *v % 8, cast(int) *h % 2,\n"
                                "           cast(int) *w % 4;\n"
                                "}\n"
                                "Packed :: struct { a: u8; b: u8; c: u16; d: u16; e: u32; f: u32; }\n"
                                "widths :: () -> u8, u16, u32 {\n"
                                "    s := Packed.{1, 2, 3, 4, 5, 6};\n"
                                "    return s.a, s.c, s.e;\n"
                                "}\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "field"), 1078);
    // A bool in memory is any byte but 0 (ir.h's "Memory"), and reads as 1.
    CHECK_EQ(interp_test_value(&a, m, "as_bool"), 1);
    // A declaration zeroes its variable each time it runs: the second
    // iteration's v is zero again, though the first wrote 99 into the same
    // slot.
    CHECK_EQ(interp_test_value(&a, m, "zeroed"), 0);
    // Each slot is at its type's alignment, though a byte comes before it,
    // as C expects of an address it's given (x86 itself would take any).
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "aligned", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 5);
    if (r.results.count == 5) {
        for (s64 k = 0; k < 5; k++) CHECK_EQ(r.results[k], 0);
    }
    interp_test_free(&r);
    // A load reads its type's bytes and no more: each field here has a
    // non-zero one right after it.
    interp_test_run(in, m, "widths", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 3);
    if (r.results.count == 3) {
        CHECK_EQ(r.results[0], 1);
        CHECK_EQ(r.results[1], 3);
        CHECK_EQ(r.results[2], 5);
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_local_in_a_loop_reuses_its_slot) {
    // A local declared in a loop's body has one slot for the whole call, as
    // the backend allocates every slot at the procedure's entry: a slot per
    // iteration would take 1 GB here, far past the 8 MB data stack, and the
    // run would fail with "stack overflow". Its address never changes.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "same_slot :: () -> bool, int {\n"
                                "    first : *[1024]u8 = null;\n"
                                "    same := true;\n"
                                "    n := 0;\n"
                                "    while n < 1_000_000 {\n"
                                "        buffer : [1024]u8;\n"
                                "        if first == null { first = *buffer; }\n"
                                "        if *buffer != first { same = false; }\n"
                                "        n += 1;\n"
                                "    }\n"
                                "    return same && first != null, n;\n"
                                "}\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "same_slot", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 2);
    if (r.results.count == 2) {
        CHECK_EQ(r.results[0], 1);
        CHECK_EQ(r.results[1], 1000000);
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_calls_with_several_and_aggregate_results) {
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "Vec2 :: struct { x: int; y: int; }\n"
                                "make :: (n: int) -> int, Vec2 { return n * 2, Vec2.{n, n + 1}; }\n"
                                "use :: () -> int {\n"
                                "    k, v := make(5);\n"
                                "    return k * 100 + v.x * 10 + v.y;\n"
                                "}\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "use"), 1056);
    // Run directly, the aggregate result's hidden pointer comes first: here
    // memory of the test's own.
    Interp *in = interp_new(m);
    s64 vec[2] = {};
    Array<u64> args = {};
    array_add(&args, (u64)(uintptr_t)vec);
    array_add(&args, 21);
    Interp_Result r = {};
    interp_run(in, interp_test_proc(m, "make"), args, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 42);
    CHECK_EQ(vec[0], 21);
    CHECK_EQ(vec[1], 22);
    array_free(&args);
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_globals_and_relocations) {
    // Globals of every kind: a string (a view whose data is a relocation to
    // a literal), a view of an array literal (a relocation to array.N), a
    // procedure value (a relocation to a procedure), and scalars, a float32
    // (its initial value a double's bits, rounded) among them. A literal's
    // bytes are writable, as spec 10.8 says, though compiled they're
    // read-only: what poke writes into greeting's, a later run reads. The
    // write is into the interpreter's copy, not the module's bytes, so a
    // new interpreter starts again from "hello".
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "greeting := \"hello\";\n"
                                "numbers : []int = int.[1, 2, 3];\n"
                                "add :: (a: int, b: int) -> int { return a + b; }\n"
                                "op : (int, int) -> int = add;\n"
                                "odd := \"odd\";\n"
                                "third : float32 = 1.1;\n"
                                "small : u16 = 2;\n"
                                "after_odd : float64 = 0.5;\n"
                                "read :: () -> int {\n"
                                "    letter := cast(int) greeting[1];\n"
                                "    return greeting.count * 1000 + letter * 10 + numbers[2] + op(20, 30) * 100000;\n"
                                "}\n"
                                "single :: () -> float32 { return third; }\n"
                                "poke :: () { p := greeting.data; p.* = 106; }\n"  // 'j'
                                "first :: () -> int { return cast(int) greeting[0]; }\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "read"), 5 * 1000 + 'e' * 10 + 3 + 50 * 100000);
    volatile f64 one_point_one = 1.1;
    CHECK_EQ(interp_test_value(&a, m, "single"), interp_f32_bits((f32)one_point_one));
    // The globals' own bytes, once a run has mapped them.
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "single", &a, &r);
    CHECK(r.ok);
    u64 held = 0;
    if (r.ok) {
        f32 bytes = 0;
        memcpy(&bytes, interp_global(in, interp_test_global(m, "third")), sizeof bytes);
        CHECK_EQ(interp_f32_bits(bytes), interp_f32_bits((f32)one_point_one));
        memcpy(&held, interp_global(in, interp_test_global(m, "op")), sizeof held);
        CHECK(held == interp_proc_address(in, interp_test_proc(m, "add")));
        // Each global at the alignment C expects of an address it's given,
        // though the literal before it may end at any byte: a variable of
        // bytes at its own, a scalar at its size.
        for (s32 k = 0; k < (s32)m->globals.count; k++) {
            Ir_Global *g = &m->globals[k];
            u64 align = g->type != IR_VOID ? interp_size(g->type) : g->has_layout ? g->align : 1;
            CHECK_EQ((u64)(uintptr_t)interp_global(in, k) % align, 0);
        }
    }
    interp_test_free(&r);
    interp_test_run(in, m, "poke", &a, &r);
    CHECK(r.ok);
    interp_test_free(&r);
    interp_test_run(in, m, "first", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 'j');
    interp_test_free(&r);
    interp_free(in);
    in = interp_new(m);
    interp_test_run(in, m, "first", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 'h');
    interp_test_free(&r);
    interp_free(in);

    // Lowering's relocations to globals all point back, to a literal or an
    // array.N made before the variable. By hand, one names a later global,
    // at offset 8 of a 16-byte variable whose first 8 bytes are given:
    // every global is made before any relocation is written, and the
    // relocation goes where it says, the bytes before it keeping their
    // first value.
    Ir_Module *by_hand = arena_new<Ir_Module>(&a);
    static const u8 first_bytes[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    s32 holder = add_byte_global(by_hand, "holder", 16, 8);
    by_hand->globals[holder].bytes = {first_bytes, 8};
    array_add(&by_hand->globals[holder].relocs, Ir_Reloc{8, holder + 1, false});
    Ir_Global later = {};
    later.name = str("later");
    later.type = IR_I64;
    later.initial = 7;
    array_add(&by_hand->globals, later);
    Ir_Proc *p = new_proc_returning(by_hand, &a, "follow", IR_I64);
    s32 b = ir_new_block(&a, p);
    s32 slot = emit_ptradd(p, b, emit_addr(p, b, holder), emit_const(p, b, IR_I64, 8));
    emit_ret(p, b, emit_load(p, b, IR_I64, emit_load(p, b, IR_PTR, slot)));
    in = interp_new(by_hand);
    interp_test_run(in, by_hand, "follow", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 7);
    if (r.ok) {
        u8 *bytes_held = interp_global(in, holder);
        CHECK(memcmp(bytes_held, first_bytes, sizeof first_bytes) == 0);
        memcpy(&held, bytes_held + 8, sizeof held);
        CHECK(held == (u64)(uintptr_t)interp_global(in, holder + 1));
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_maps_read_only_globals) {
    // A data constant's bytes, read-only in the compiled program, are
    // mapped as a variable of bytes is: at their alignment, the bytes given
    // and then zeros, each relocation written, and writable, as a string
    // literal's are (spec 10.8). Here @const.0 is 24 bytes: a count (3),
    // the address of @str.0, and 8 zeros. @zeros is 16 bytes, none given,
    // all zero; it is mapped just before @const.0, so were it given fewer
    // than its size its last bytes would be @const.0's.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a, "main :: () { }\n");
    s32 text = add_string(m, "str.0", "abc");
    s32 zeros = add_read_only_global(m, "zeros", 16, 8);
    s32 constant = add_read_only_global(m, "const.0", 24, 8);
    u8 *bytes = (u8 *)arena_alloc(&a, 24, 1);  // zeroed
    bytes[0] = 3;
    m->globals[constant].bytes = {bytes, 24};
    array_add(&m->globals[constant].relocs, {8, text, false});
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "main", &a, &r);
    CHECK(r.ok);
    if (r.ok) {
        u8 *held = interp_global(in, constant);
        CHECK_EQ((u64)(uintptr_t)held % 8, 0);
        CHECK_EQ(held[0], 3);
        u64 address = 0;
        memcpy(&address, held + 8, sizeof address);
        CHECK(address == (u64)(uintptr_t)interp_global(in, text));
        u8 *zeroed = interp_global(in, zeros);
        CHECK_EQ((u64)(uintptr_t)zeroed % 8, 0);
        for (int i = 0; i < 16; i++) CHECK_EQ(zeroed[i], 0);
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_global_at_finds_a_mapped_global) {
    // The globals a module gained are mapped without a run (interp_map),
    // as a #modify block's run needs a description's address before it
    // starts (spec 7.12); and a global is found again by the address its
    // bytes start at, but not by one inside them.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a, "main :: () { }\n");
    s32 first = add_read_only_global(m, "first", 16, 8);
    s32 second = add_read_only_global(m, "second", 16, 8);
    Interp *in = interp_new(m);
    String error = {};
    CHECK(interp_map(in, &a, &error));
    CHECK_STR(error, "");
    CHECK_EQ(interp_global_at(in, (u64)(uintptr_t)interp_global(in, first)), first);
    CHECK_EQ(interp_global_at(in, (u64)(uintptr_t)interp_global(in, second)), second);
    CHECK_EQ(interp_global_at(in, (u64)(uintptr_t)interp_global(in, first) + 8), -1);
    CHECK_EQ(interp_global_at(in, 0), -1);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_reads_constant_data) {
    // Issue #113: constants' read-only globals, read at run time through an
    // index, a for and a procedure in a table: sub(7, 2) * 1000, plus the
    // primes' sum (28) * 10, plus 'i' (105).
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "add :: (a: int, b: int) -> int { return a + b; }\n"
                                "sub :: (a: int, b: int) -> int { return a - b; }\n"
                                "Op :: struct { symbol: *u8; run: (int, int) -> int; }\n"
                                "OPS :: Op.[.{\"+\", add}, .{\"-\", sub}];\n"
                                "PRIMES :: int.[2, 3, 5, 7, 11];\n"
                                "NAME :: \"rig\";\n"
                                "read :: () -> int {\n"
                                "    i := 1;\n"
                                "    total := 0;\n"
                                "    for PRIMES { total += it; }\n"
                                "    return OPS[i].run(PRIMES[i + 2], 2) * 1000 + total * 10 + cast(int) NAME[i];\n"
                                "}\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "read"), 5385);
    arena_free(&a);
}

TEST(interp_procedure_values) {
    // A procedure's value is the same from procaddr, from a global's
    // relocation, and after a cast to *void and back (procedure_values.rig's
    // shape), and a call through each runs it.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "add :: (a: int, b: int) -> int { return a + b; }\n"
                                "sub :: (a: int, b: int) -> int { return a - b; }\n"
                                "ADD :: add;\n"
                                "first : (int, int) -> int = ADD;\n"
                                "compare :: () -> bool, bool, bool, int, int, int {\n"
                                "    g := add;\n"
                                "    p := cast(*void) g;\n"
                                "    h := cast((int, int) -> int) p;\n"
                                "    return g == first, h == first, g != sub, g(1, 2), first(30, 4), h(500, 6);\n"
                                "}\n"
                                "value :: () -> *void { return cast(*void) sub; }\n"
                                "mismatched :: () -> int, int, int, int {\n"
                                "    p := cast(*void) add;\n"
                                "    fewer := cast((int) -> int) p;\n"
                                "    more := cast((int, int, int) -> (int, int)) p;\n"
                                "    kept := 77;\n"
                                "    w := add(40, 2);\n"
                                "    x := fewer(1);\n"
                                "    y, z := more(1, 2, 3);\n"
                                "    return kept, x, y, z;\n"
                                "}\n"
                                "two :: (a: int, b: int, c: int) -> int, int { return 9, 9; }\n"
                                "fewer_results :: () -> int, int {\n"
                                "    f : (int, int, int) -> (int, int) = two;\n"
                                "    p := cast(*void) add;\n"
                                "    last_y := 0;\n"
                                "    last_z := 0;\n"
                                "    n := 0;\n"
                                "    while n < 2 {\n"
                                "        y, z := f(1, 2, 3);\n"
                                "        last_y = y;\n"
                                "        last_z = z;\n"
                                "        f = cast((int, int, int) -> (int, int)) p;\n"
                                "        n += 1;\n"
                                "    }\n"
                                "    return last_y, last_z;\n"
                                "}\n"
                                "wide :: (x: int) -> int { return x + 0x1_0000_0000; }\n"
                                "narrowed :: () -> s32, bool {\n"
                                "    f := cast((int) -> s32) cast(*void) wide;\n"
                                "    return f(5), f(5) == 5;\n"
                                "}\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "compare", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 6);
    if (r.results.count == 6) {
        CHECK_EQ(r.results[0], 1);
        CHECK_EQ(r.results[1], 1);
        CHECK_EQ(r.results[2], 1);
        CHECK_EQ(r.results[3], 3);
        CHECK_EQ(r.results[4], 34);
        CHECK_EQ(r.results[5], 506);
    }
    interp_test_free(&r);
    interp_test_run(in, m, "value", &a, &r);
    CHECK(r.ok);
    s32 sub = interp_test_proc(m, "sub");
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK(r.results[0] == interp_proc_address(in, sub));
    interp_test_free(&r);
    // Called through a type with other parameters and results than its own
    // (spec 3.15 says not to), a procedure writes nothing outside the
    // frames: the run ends, the caller's locals as they were. fewer gives
    // add fewer arguments than its parameters; more gives it more, and
    // expects more results than it returns. A parameter or result given no
    // value is 0 here, the compiled program's undefined; the ones given one
    // are as usual. fewer(1) runs where add(40, 2) ran just before, so b
    // would still hold 2 if it weren't given its 0. (A procedure returning
    // more than its call expects, and an argument wider than its
    // parameter, are interp_mismatched_calls_by_hand's.)
    interp_test_run(in, m, "mismatched", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 4);
    if (r.results.count == 4) {
        CHECK_EQ(r.results[0], 77);
        CHECK_EQ(r.results[1], 1);  // add(1, 0)
        CHECK_EQ(r.results[2], 3);  // add(1, 2)
        CHECK_EQ(r.results[3], 0);  // the result add doesn't give
    }
    interp_test_free(&r);
    // The same for a result the call expects but the procedure doesn't
    // return: the one call in fewer_results' loop runs two first, which
    // gives z its 9, then add, which gives it nothing. So z would still hold
    // 9 if it weren't given its 0.
    interp_test_run(in, m, "fewer_results", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 2);
    if (r.results.count == 2) {
        CHECK_EQ(r.results[0], 3);  // add(1, 2)
        CHECK_EQ(r.results[1], 0);
    }
    interp_test_free(&r);
    // And for a result narrower in the call's type than in the procedure's:
    // it's cut to the call's width, all the compiled caller reads of its
    // register, so it's the s32 5, and equal to 5, not 0x1_0000_0005.
    interp_test_run(in, m, "narrowed", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 2);
    if (r.results.count == 2) {
        CHECK_EQ(r.results[0], 5);
        CHECK_EQ(r.results[1], 1);
    }
    interp_test_free(&r);
    // Each Rig procedure's address is where spec 10.8 puts it, procedure
    // k at 16 x k bytes past the range's start (16 written out, the spec's
    // number, not INTERP_PROC_STRIDE), and maps back to it, and nothing
    // else does: not null, not an address between two, not one past
    // the module's procedures, not a native one. The range starts at
    // procedure 0's address, add's.
    u64 base = interp_proc_address(in, 0);
    for (s32 k = 0; k < (s32)m->procs.count; k++) {
        u64 address = interp_proc_address(in, k);
        CHECK(address != 0);
        CHECK_EQ(address, base + 16 * (u64)k);
        CHECK_EQ(address % 16, 0);
        CHECK_EQ(interp_proc_at(in, address), k);
        CHECK_EQ(interp_proc_at(in, address + 1), -1);
    }
    CHECK(interp_proc_address(in, 0) != interp_proc_address(in, 1));
    CHECK_EQ(interp_proc_at(in, interp_proc_address(in, 0) + INTERP_PROC_STRIDE * (u64)m->procs.count), -1);
    CHECK_EQ(interp_proc_at(in, 0), -1);
    CHECK_EQ(interp_proc_at(in, (u64)(uintptr_t)&r), -1);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_panic_gives_message_and_frames) {
    // An index out of bounds fails in __rig_bounds_failed, which the
    // compiler makes and the frames leave out: the innermost is make_table,
    // at the '[' the message names, then main, at the statement waiting on
    // the call (its first token).
    Arena a = arena_make();
    Ir_Module *m = lower_file(&a, "tables.rig",
                              "make_table :: () -> int {\n"
                              "    t : [10]int;\n"
                              "    i := 10;\n"
                              "    return t[i];\n"
                              "}\n"
                              "main :: () {\n"
                              "    x := make_table();\n"
                              "}\n"
                              "before_the_start :: () -> int {\n"
                              "    t : [10]int;\n"
                              "    i := -1;\n"
                              "    return t[i];\n"
                              "}\n",
                              true);
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_run(in, interp_test_proc(m, "main"), {}, &a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, "index 10 is out of bounds (count 10)");
    CHECK_STR(r.panic_text, "tables.rig:4:13: runtime error: index 10 is out of bounds (count 10)\n");
    CHECK_EQ(r.frames.count, 2);
    if (r.frames.count == 2) {
        CHECK_STR(r.frames[0].proc, "make_table");
        CHECK_EQ(r.frames[0].pos.line, 4);
        CHECK_EQ(r.frames[0].pos.col, 13);
        CHECK_STR(r.frames[1].proc, "main");
        CHECK_EQ(r.frames[1].pos.line, 7);
        CHECK_EQ(r.frames[1].pos.col, 5);
    }
    Array<String> paths = {};
    array_add(&paths, str("tables.rig"));
    CHECK_STR(interp_frames_text(&a, r.frames, paths),
              "    in make_table (tables.rig:4:13)\n"
              "    in main (tables.rig:7:5)\n");
    array_free(&paths);
    interp_test_free(&r);
    // A negative index is written with its '-' and its magnitude, which
    // __rig_bounds_failed selects: 0 - value for a negative one.
    interp_run(in, interp_test_proc(m, "before_the_start"), {}, &a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, "index -1 is out of bounds (count 10)");
    interp_test_free(&r);
    interp_free(in);

    // Frames from several files (#load's): each line names its own.
    Array<Interp_Frame> frames = {};
    array_add(&frames, Interp_Frame{str("inner"), Position{1, 3, 9}});
    array_add(&frames, Interp_Frame{str("outer"), Position{0, 12, 5}});
    array_add(&paths, str("a.rig"));
    array_add(&paths, str("b.rig"));
    CHECK_STR(interp_frames_text(&a, frames, paths),
              "    in inner (b.rig:3:9)\n"
              "    in outer (a.rig:12:5)\n");
    array_free(&paths);
    array_free(&frames);
    arena_free(&a);
}

TEST(interp_panic_without_a_prefix) {
    // Built by hand, a panic doesn't know its prefix's length (-1): its
    // message is the whole text but the final newline. The same from a
    // literal and from %a and %b.
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    s32 text = add_string(m, "str.0", "boom\n");
    Ir_Proc *p = new_proc_returning(m, &a, "from_literal", IR_VOID);
    s32 b = ir_new_block(&a, p);
    ir_emit(p, b, IR_PANIC, IR_VOID)->target = text;
    p = new_proc_returning(m, &a, "from_bytes", IR_VOID);
    b = ir_new_block(&a, p);
    s32 at = emit_addr(p, b, text);
    s32 count = emit_const(p, b, IR_I64, 5);
    Ir_Instr *panic = ir_emit(p, b, IR_PANIC, IR_VOID);
    panic->a = at;
    panic->b = count;
    const char *names[] = {"from_literal", "from_bytes"};
    for (const char *name : names) {
        Interp *in = interp_new(m);
        Interp_Result r = {};
        interp_run(in, interp_test_proc(m, name), {}, &a, &r);
        CHECK(!r.ok);
        CHECK_STR(r.message, "boom");
        CHECK_STR(r.panic_text, "boom\n");
        CHECK_EQ(r.frames.count, 0);  // procedures without a source_name, as the compiler's
        interp_test_free(&r);
        interp_free(in);
    }
    arena_free(&a);
}

TEST(a_runtime_error_call_fails_with_its_text) {
    // Issue #157 (spec 8.1, 10.8): a call of Preload's __runtime_error,
    // which lowering makes a panic (test_ir.cpp's
    // a_runtime_error_call_is_a_panic, whose program this is), fails the
    // run as a failing check does: panic_text the whole text, as the
    // compiled program writes it, and the message what follows
    // message_start, without the final newline; the innermost frame the
    // procedure that called it, at the call's name. A message_start
    // outside the text, -1 here, gives the whole text as the message.
    Arena a = arena_make();
    struct Expected {
        int start;
        const char *message;
    };
    Expected expected[] = {
        {26, "boom"},
        {-1, "x.rig:1:1: runtime error: boom"},
    };
    for (const Expected &e : expected) {
        Ir_Module *m = nullptr;
        CHECK_STR(lower_messages(&a, runtime_error_program(&a, e.start), &m), "");
        Interp *in = interp_new(m);
        Interp_Result r = {};
        interp_run(in, interp_test_proc(m, "main"), {}, &a, &r);
        CHECK(!r.ok);
        CHECK_STR(r.message, e.message);
        CHECK(r.panicked);
        CHECK_STR(r.panic_text, "x.rig:1:1: runtime error: boom\n");
        CHECK_EQ(r.frames.count, 2);
        if (r.frames.count == 2) {
            CHECK_STR(r.frames[0].proc, "f");
            CHECK_EQ(r.frames[0].pos.line, 2);
            CHECK_EQ(r.frames[0].pos.col, 11);
            CHECK_STR(r.frames[1].proc, "main");
            CHECK_EQ(r.frames[1].pos.line, 3);
            CHECK_EQ(r.frames[1].pos.col, 14);
        }
        interp_test_free(&r);
        interp_free(in);
    }
    arena_free(&a);
}

TEST(interp_call_of_an_address_that_isnt_a_procedure) {
    // A call through an address in the range procedures' values come from,
    // but no Rig procedure's: between two, one past the module's last, or
    // a foreign procedure's place, which stands for nothing. The run fails
    // at the call; through a procedure's own address, it runs. A null
    // address, outside the range, isn't C's either: the call fails as the
    // compiled program's check does (lowering makes that check before every
    // indirect call, so only IR made by hand gets here).
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    Ir_Proc *answer = new_proc_returning(m, &a, "answer", IR_I64);
    s32 b = ir_new_block(&a, answer);
    emit_ret(answer, b, emit_const(answer, b, IR_I64, 42));
    ir_new_proc(m, &a, str("puts"))->is_foreign = true;
    Ir_Proc *signature = arena_new<Ir_Proc>(&a);
    array_add(&signature->results, {IR_I64, IR_EXT_NONE, 0});
    Ir_Proc *caller = new_proc_returning(m, &a, "caller", IR_I64);
    caller->source_name = str("caller");
    s32 address = ir_add_param(caller, IR_PTR, IR_EXT_NONE);
    b = ir_new_block(&a, caller);
    Ir_Instr *call = ir_emit_call_indirect(caller, b, address, signature, {});
    call->pos = {0, 3, 9};
    emit_ret(caller, b, call->result);

    Interp *in = interp_new(m);
    u64 base = interp_proc_address(in, 0);
    // Each address the call fails at, and how.
    struct Stray {
        u64 address;
        const char *message;
    };
    static const char *not_a_procedure = "call of an address that isn't a procedure";
    Stray strays[] = {
        {base + 8, not_a_procedure},
        {base + INTERP_PROC_STRIDE * (u64)m->procs.count, not_a_procedure},
        {base + INTERP_PROC_STRIDE, not_a_procedure},
        {0, "null procedure call"},
    };
    Array<u64> args = {};
    array_add(&args, base);
    Interp_Result r = {};
    interp_run(in, interp_test_proc(m, "caller"), args, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 42);
    interp_test_free(&r);
    for (Stray stray : strays) {
        args[0] = stray.address;
        interp_run(in, interp_test_proc(m, "caller"), args, &a, &r);
        CHECK(!r.ok);
        CHECK_STR(r.message, stray.message);
        CHECK_EQ(r.frames.count, 1);
        if (r.frames.count == 1) {
            CHECK_STR(r.frames[0].proc, "caller");
            CHECK_EQ(r.frames[0].pos.line, 3);
            CHECK_EQ(r.frames[0].pos.col, 9);
        }
        interp_test_free(&r);
    }
    array_free(&args);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_mismatched_calls_by_hand) {
    // Two mismatched calls (spec 3.15 says not to make them) whose effects
    // lowering's IR can't show without crashing or hiding them, built by
    // hand:
    // - A procedure returning more results than its call expects: the
    //   surplus goes nowhere. surplus' call gives its last value, so the
    //   value after it would be the first bytes of its locals, kept's 77.
    // - An argument wider than its parameter's type, from a call or from
    //   interp_run: it's cut to the parameter's width, all the compiled
    //   callee reads of its register (lowering stores every scalar
    //   parameter to a slot at its width, which would cut it anyway). 300
    //   given to an i8 is 44.
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    s32 two = (s32)m->procs.count;
    Ir_Proc *p = new_proc_returning(m, &a, "two", IR_I64);
    array_add(&p->results, {IR_I64, IR_EXT_NONE, 0});
    s32 b = ir_new_block(&a, p);
    s32 one = emit_const(p, b, IR_I64, 1);
    s32 second = emit_const(p, b, IR_I64, 2);
    Ir_Instr *ret = ir_emit(p, b, IR_RET, IR_VOID);
    array_add(&ret->args, one);
    array_add(&ret->args, second);

    s32 narrow = (s32)m->procs.count;
    p = new_proc_returning(m, &a, "narrow", IR_I64);
    s32 x = ir_add_param(p, IR_I8, IR_EXT_SIGN);
    b = ir_new_block(&a, p);
    emit_ret(p, b, emit_convert(p, b, IR_SEXT, IR_I8, x, IR_I64));

    // surplus: the load of kept is in the block after the call's but
    // numbered before it.
    Ir_Proc *one_result = arena_new<Ir_Proc>(&a);
    array_add(&one_result->results, {IR_I64, IR_EXT_NONE, 0});
    p = new_proc_returning(m, &a, "surplus", IR_I64);
    array_add(&p->results, {IR_I64, IR_EXT_NONE, 0});
    s32 entry = ir_new_block(&a, p);
    s32 after = ir_new_block(&a, p);
    s32 kept = ir_emit(p, entry, IR_LOCAL, IR_I64)->result;
    emit_binary(p, entry, IR_STORE, IR_I64, emit_const(p, entry, IR_I64, 77), kept);
    Ir_Instr *address = ir_emit(p, entry, IR_PROC_ADDR, IR_PTR);
    address->target = two;
    s32 value = address->result;
    s32 still = emit_load(p, after, IR_I64, kept);
    s32 first = ir_emit_call_indirect(p, entry, value, one_result, {})->result;
    CHECK_EQ(first, p->value_count - 1);
    ir_emit(p, entry, IR_JUMP, IR_VOID)->target = after;
    ret = ir_emit(p, after, IR_RET, IR_VOID);
    array_add(&ret->args, first);
    array_add(&ret->args, still);

    // wide: narrow called through a value of type (int) -> int.
    Ir_Proc *takes_int = arena_new<Ir_Proc>(&a);
    ir_add_param(takes_int, IR_I64, IR_EXT_NONE);
    array_add(&takes_int->results, {IR_I64, IR_EXT_NONE, 0});
    p = new_proc_returning(m, &a, "wide", IR_I64);
    b = ir_new_block(&a, p);
    address = ir_emit(p, b, IR_PROC_ADDR, IR_PTR);
    address->target = narrow;
    value = address->result;
    Array<s32> args = {};
    array_add(&args, emit_const(p, b, IR_I64, 300));
    emit_ret(p, b, ir_emit_call_indirect(p, b, value, takes_int, args)->result);

    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "surplus", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 2);
    if (r.results.count == 2) {
        CHECK_EQ(r.results[0], 1);
        CHECK_EQ(r.results[1], 77);
    }
    interp_test_free(&r);
    CHECK_EQ(interp_test_value(&a, m, "wide"), 44);
    Array<u64> wide_args = {};
    array_add(&wide_args, 300);
    interp_run(in, narrow, wide_args, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 44);
    array_free(&wide_args);
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

// The message of a C function that isn't there, as the tests below name it.
static const char *INTERP_TEST_NOPE = "'nope_not_a_function' isn't in the C library at compile time";

// The message of a Rig procedure given to C: refused before C runs, or,
// when the call didn't see it, once C calls it.
static const char *INTERP_TEST_REFUSED = "a Rig procedure can't be passed to C at compile time, for now";

TEST(interp_c_functions_by_hand) {
    // A C function the C library doesn't have fails the run where it's
    // needed: taking its value or calling it, each at its instruction (the
    // procaddr, the call), the procedure there its frame. Run directly, it
    // fails before it starts, with no frames. One the library has runs
    // directly too, given its arguments as its parameters type them:
    // strlen, called with a string, and refused, with no frames, a Rig
    // procedure's value or any other address in the Rig procedures' range.
    // A foreign procedure made by hand isn't a C signature (Ir_Proc.c_abi),
    // whose two results would be a struct's pieces, so C gives it one
    // result at most: a call, or a direct run, that expects two gets 0 for
    // the second, not whatever C left in rdx. dirty runs first and leaves
    // its values on the stack where pair's frame goes, so a result left
    // unwritten would show. A C signature's two results are a struct's
    // pieces, and a direct run gives both: lldiv's and csqrt's, made by
    // hand as lowering makes them on the host (on SysV lldiv's quot and rem
    // in rax and rdx, csqrt's re and im in xmm0 and xmm1; on Windows both
    // 16-byte structs come back through the pointer passed first, sret, and
    // csqrt's argument goes as a pointer to a copy).
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    s32 nope = (s32)m->procs.count;
    ir_new_proc(m, &a, str("nope_not_a_function"))->is_foreign = true;
    s32 strlen_proc = (s32)m->procs.count;
    Ir_Proc *p = ir_new_proc(m, &a, str("strlen"));
    p->is_foreign = true;
    ir_add_param(p, IR_PTR, IR_EXT_NONE);
    array_add(&p->results, {IR_I64, IR_EXT_NONE, 0});
    s32 strlen_twice = (s32)m->procs.count;
    p = ir_new_proc(m, &a, str("strlen"));
    p->is_foreign = true;
    ir_add_param(p, IR_PTR, IR_EXT_NONE);
    array_add(&p->results, {IR_I64, IR_EXT_NONE, 0});
    array_add(&p->results, {IR_I64, IR_EXT_NONE, 0});
    s32 lldiv_proc = (s32)m->procs.count;
    p = ir_new_proc(m, &a, str("lldiv"));
    p->is_foreign = true;
    p->c_abi = true;
#ifdef _WIN32
    p->sret = true;
    ir_add_param(p, IR_PTR, IR_EXT_NONE);
#else
    array_add(&p->results, {IR_I64, IR_EXT_NONE, 0});
    array_add(&p->results, {IR_I64, IR_EXT_NONE, 0});
#endif
    ir_add_param(p, IR_I64, IR_EXT_NONE);
    ir_add_param(p, IR_I64, IR_EXT_NONE);
    s32 csqrt_proc = (s32)m->procs.count;
    p = ir_new_proc(m, &a, str("csqrt"));
    p->is_foreign = true;
    p->c_abi = true;
#ifdef _WIN32
    p->sret = true;
    ir_add_param(p, IR_PTR, IR_EXT_NONE);
    ir_add_param(p, IR_PTR, IR_EXT_NONE);
#else
    ir_add_param(p, IR_F64, IR_EXT_NONE);
    ir_add_param(p, IR_F64, IR_EXT_NONE);
    array_add(&p->results, {IR_F64, IR_EXT_NONE, 0});
    array_add(&p->results, {IR_F64, IR_EXT_NONE, 0});
#endif

    p = new_proc_returning(m, &a, "value", IR_PTR);
    p->source_name = str("value");
    s32 b = ir_new_block(&a, p);
    Ir_Instr *address = ir_emit(p, b, IR_PROC_ADDR, IR_PTR);
    address->target = nope;
    address->pos = {0, 2, 5};
    emit_ret(p, b, address->result);

    p = new_proc_returning(m, &a, "direct", IR_VOID);
    p->source_name = str("direct");
    b = ir_new_block(&a, p);
    ir_emit_call(m, p, b, nope, {})->pos = {0, 4, 9};
    emit_ret(p, b, -1);

    p = new_proc_returning(m, &a, "dirty", IR_I64);
    b = ir_new_block(&a, p);
    s32 last = -1;
    for (s32 i = 0; i < 8; i++) last = emit_const(p, b, IR_I64, 0x5A5A);
    emit_ret(p, b, last);

    // pair: strlen called through its value as (s: *u8) -> u64, u64.
    Ir_Proc *two_results = arena_new<Ir_Proc>(&a);
    ir_add_param(two_results, IR_PTR, IR_EXT_NONE);
    array_add(&two_results->results, {IR_I64, IR_EXT_NONE, 0});
    array_add(&two_results->results, {IR_I64, IR_EXT_NONE, 0});
    p = new_proc_returning(m, &a, "pair", IR_I64);
    array_add(&p->results, {IR_I64, IR_EXT_NONE, 0});
    s32 text = ir_add_param(p, IR_PTR, IR_EXT_NONE);
    b = ir_new_block(&a, p);
    address = ir_emit(p, b, IR_PROC_ADDR, IR_PTR);
    address->target = strlen_proc;
    Array<s32> call_args = {};
    array_add(&call_args, text);
    s32 first = ir_emit_call_indirect(p, b, address->result, two_results, call_args)->result;
    Ir_Instr *ret = ir_emit(p, b, IR_RET, IR_VOID);
    array_add(&ret->args, first);
    array_add(&ret->args, first + 1);

    Interp *in = interp_new(m);
    interp_test_fails_at(in, m, "value", &a, INTERP_TEST_NOPE, 2, 5);
    interp_test_fails_at(in, m, "direct", &a, INTERP_TEST_NOPE, 4, 9);
    Interp_Result r = {};
    interp_run(in, nope, {}, &a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, INTERP_TEST_NOPE);
    CHECK_EQ(r.frames.count, 0);
    interp_test_free(&r);
    Array<u64> args = {};
    array_add(&args, (u64)(uintptr_t) "hello");
    interp_run(in, strlen_proc, args, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 5);
    interp_test_free(&r);
    interp_run(in, strlen_twice, args, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 2);
    if (r.results.count == 2) {
        CHECK_EQ(r.results[0], 5);
        CHECK_EQ(r.results[1], 0);
    }
    interp_test_free(&r);
    // lldiv(17, 5) = {3, 2}, csqrt(-9 + 0i) = 0 + 3i.
    s64 quotient[2] = {};
    f64 root[2] = {};
    f64 minus_nine[2] = {-9.0, 0.0};
    Array<u64> division = {};
    Array<u64> square = {};
#ifdef _WIN32
    s64 pieces = 0;
    array_add(&division, (u64)(uintptr_t)quotient);
    array_add(&square, (u64)(uintptr_t)root);
    array_add(&square, (u64)(uintptr_t)minus_nine);
#else
    s64 pieces = 2;
    array_add(&square, f64_bits(minus_nine[0]));
    array_add(&square, f64_bits(minus_nine[1]));
#endif
    array_add(&division, 17);
    array_add(&division, 5);
    interp_run(in, lldiv_proc, division, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, pieces);
    if (r.results.count == 2) memcpy(quotient, r.results.data, sizeof quotient);
    CHECK_EQ(quotient[0], 3);
    CHECK_EQ(quotient[1], 2);
    interp_test_free(&r);
    interp_run(in, csqrt_proc, square, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, pieces);
    if (r.results.count == 2) memcpy(root, r.results.data, sizeof root);
    CHECK(root[0] == 0.0);
    CHECK(root[1] == 3.0);
    interp_test_free(&r);
    array_free(&division);
    array_free(&square);
    interp_test_run(in, m, "dirty", &a, &r);
    CHECK(r.ok);
    interp_test_free(&r);
    interp_run(in, interp_test_proc(m, "pair"), args, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 2);
    if (r.results.count == 2) {
        CHECK_EQ(r.results[0], 5);
        CHECK_EQ(r.results[1], 0);
    }
    interp_test_free(&r);
    // Not only a procedure's own address is refused: any address in the
    // range is, halfway into one (+ 8) or at the range's last byte, as C
    // can run none of them. (Procedure 0 is foreign, with no address of its
    // own; the range starts there all the same.)
    s32 value = interp_test_proc(m, "value");
    u64 value_address = interp_proc_address(in, value);
    u64 base = value_address - INTERP_PROC_STRIDE * (u64)value;
    u64 refused[] = {value_address, value_address + 8, base + INTERP_PROC_RANGE - 1};
    for (u64 stray : refused) {
        args[0] = stray;
        interp_run(in, strlen_proc, args, &a, &r);
        CHECK(!r.ok);
        CHECK_STR(r.message, INTERP_TEST_REFUSED);
        CHECK_EQ(r.frames.count, 0);
        interp_test_free(&r);
    }
    array_free(&call_args);
    array_free(&args);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_global_that_cant_be_mapped) {
    // A global whose relocation names a C function the C library doesn't
    // have can't be mapped: the run fails before it starts, with no frames,
    // and the globals it mapped are forgotten, so the next run tries again
    // and fails the same way. Once the relocation names a Rig procedure,
    // the run maps every global, the one after it too, and runs.
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    s32 foreign = (s32)m->procs.count;
    ir_new_proc(m, &a, str("nope_not_a_function"))->is_foreign = true;
    s32 holder = add_byte_global(m, "holder", 8, 8);
    array_add(&m->globals[holder].relocs, Ir_Reloc{0, foreign, true});
    Ir_Global after = {};
    after.name = str("after");
    after.type = IR_I64;
    after.initial = 42;
    array_add(&m->globals, after);
    s32 answer = (s32)m->procs.count;
    Ir_Proc *p = new_proc_returning(m, &a, "answer", IR_I64);
    s32 b = ir_new_block(&a, p);
    emit_ret(p, b, emit_load(p, b, IR_I64, emit_addr(p, b, holder + 1)));

    Interp *in = interp_new(m);
    Interp_Result r = {};
    for (s32 run = 0; run < 2; run++) {
        interp_run(in, answer, {}, &a, &r);
        CHECK(!r.ok);
        CHECK_STR(r.message, INTERP_TEST_NOPE);
        CHECK_EQ(r.frames.count, 0);
        interp_test_free(&r);
    }
    m->globals[holder].relocs[0].global = answer;
    interp_test_run(in, m, "answer", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 42);
    if (r.ok) {
        u64 held = 0;
        memcpy(&held, interp_global(in, holder), sizeof held);
        CHECK(held == interp_proc_address(in, answer));
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_too_many_procedures) {
    // Each procedure's index, a C function's too, takes a 16-byte place in
    // the range their values come from, which has room for 65,536: a
    // module of more isn't run at all, failing before it starts, with no
    // frames.
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    Ir_Proc *p = new_proc_returning(m, &a, "answer", IR_I64);
    s32 b = ir_new_block(&a, p);
    emit_ret(p, b, emit_const(p, b, IR_I64, 42));
    while (m->procs.count < 65536) ir_new_proc(m, &a, str("puts"))->is_foreign = true;
    CHECK_EQ(interp_test_value(&a, m, "answer"), 42);
    ir_new_proc(m, &a, str("puts"))->is_foreign = true;
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_run(in, interp_test_proc(m, "answer"), {}, &a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, "the program has 65537 procedures, more than the 65536 the interpreter can give addresses to");
    CHECK_EQ(r.frames.count, 0);
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_division_by_zero_message) {
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "divide :: () -> int {\n"
                                "    z := 0;\n"
                                "    return 10 / z;\n"
                                "}\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_run(in, interp_test_proc(m, "divide"), {}, &a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, "division by zero");
    CHECK_STR(r.panic_text, "test.rig:3:15: runtime error: division by zero\n");
    CHECK_EQ(r.frames.count, 1);
    if (r.frames.count == 1) {
        CHECK_STR(r.frames[0].proc, "divide");
        CHECK_EQ(r.frames[0].pos.line, 3);
        CHECK_EQ(r.frames[0].pos.col, 15);
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_recursion_to_the_limit) {
    // Endless recursion ends at the 8 MB data stack, every frame's
    // bookkeeping counted, with the whole chain of calls, out to the
    // procedure that started it; a deep recursion of small frames fits.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "forever :: (n: int) -> int { return forever(n + 1) + 1; }\n"
                                "outer :: () -> int { return forever(0); }\n"
                                "deep :: (n: int) -> int {\n"
                                "    if n == 0 { return 0; }\n"
                                "    return deep(n - 1) + 1;\n"
                                "}\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    Array<u64> args = {};
    Interp_Result r = {};
    time_t start = time(nullptr);
    interp_run(in, interp_test_proc(m, "outer"), args, &a, &r);
    CHECK(time(nullptr) - start < 10);
    CHECK(!r.ok);
    CHECK_STR(r.message, "stack overflow");
    CHECK(!r.panicked);
    CHECK_STR(r.panic_text, "");
    CHECK(r.frames.count > 1000);
    if (r.frames.count > 0) {
        CHECK_STR(r.frames[0].proc, "forever");
        CHECK_EQ(r.frames[0].pos.line, 1);
        CHECK_EQ(r.frames[0].pos.col, 30);  // the return statement waiting on the call
        // Every frame but the last is forever's; the last, outer's, so a
        // chain cut short of its outermost frame fails here.
        s64 last = r.frames.count - 1;
        s64 forevers = 0;
        for (s64 i = 0; i < last; i++) {
            if (string_eq(r.frames[i].proc, str("forever"))) forevers++;
        }
        CHECK_EQ(forevers, last);
        CHECK_STR(r.frames[last].proc, "outer");
        CHECK_EQ(r.frames[last].pos.line, 2);
        CHECK_EQ(r.frames[last].pos.col, 22);
    }
    interp_test_free(&r);
    array_add(&args, 10000);
    interp_run(in, interp_test_proc(m, "deep"), args, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 10000);
    interp_test_free(&r);
    array_free(&args);
    interp_free(in);

    // One frame whose locals alone are past the stack never fits: called,
    // the run fails at the call, the caller its only frame; run directly,
    // it fails before it starts, with no frames. One whose locals nearly
    // fill the 8 MB (8,388,608 bytes) fits, so the two pin the stack's size
    // from both sides.
    m = lower_source(&a,
                     "huge :: () -> int { b : [9_000_000]u8; return 1; }\n"
                     "calls_huge :: () -> int { return huge(); }\n"
                     "big :: () -> int { b : [8_000_000]u8; b[7_999_999] = 1; return cast(int) b[7_999_999]; }\n"
                     "main :: () { }\n");
    in = interp_new(m);
    interp_run(in, interp_test_proc(m, "calls_huge"), {}, &a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, "stack overflow");
    CHECK_EQ(r.frames.count, 1);
    if (r.frames.count == 1) {
        CHECK_STR(r.frames[0].proc, "calls_huge");
        CHECK_EQ(r.frames[0].pos.line, 2);
        CHECK_EQ(r.frames[0].pos.col, 27);  // its return statement
    }
    interp_test_free(&r);
    interp_run(in, interp_test_proc(m, "huge"), {}, &a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, "stack overflow");
    CHECK_EQ(r.frames.count, 0);
    interp_test_free(&r);
    interp_run(in, interp_test_proc(m, "big"), {}, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 1);
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_a_return_frees_its_frame) {
    // A return pops its frame: a million calls in a loop, in one run, each
    // frame tens of bytes, would take far more than the 8 MB data stack if
    // the frames stayed, and the run would fail with "stack overflow".
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "inc :: (n: int) -> int { return n + 1; }\n"
                                "count :: () -> int {\n"
                                "    n := 0;\n"
                                "    while n < 1_000_000 { n = inc(n); }\n"
                                "    return n;\n"
                                "}\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "count"), 1000000);
    arena_free(&a);
}

TEST(interp_globals_survive_between_runs) {
    // One interpreter is one compile-time world: what a run leaves in a
    // global, the next run reads.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "counter : int = 1;\n"
                                "bump :: () { counter += 5; }\n"
                                "read :: () -> int { return counter; }\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "bump", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 0);
    interp_test_free(&r);
    interp_test_run(in, m, "bump", &a, &r);
    CHECK(r.ok);
    interp_test_free(&r);
    interp_test_run(in, m, "read", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 11);
    interp_test_free(&r);

    // The module may grow between runs (#115's #run adds to it): the next
    // run maps the globals and procedures it gained, the earlier ones kept
    // as they were. Here a scalar global, a global of bytes holding
    // counter's address, and a procedure reading both and calling read.
    s32 counter = interp_test_global(m, "counter");
    Ir_Global forty = {};
    forty.name = str("forty");
    forty.type = IR_I64;
    forty.initial = 40;
    array_add(&m->globals, forty);
    s32 forty_index = (s32)(m->globals.count - 1);
    s32 pointer = add_byte_global(m, "pointer", 8, 8);
    array_add(&m->globals[pointer].relocs, Ir_Reloc{0, counter, false});
    Ir_Proc *p = new_proc_returning(m, &a, "later", IR_I64);
    s32 b = ir_new_block(&a, p);
    s32 from_forty = emit_load(p, b, IR_I64, emit_addr(p, b, forty_index));
    s32 address = emit_load(p, b, IR_PTR, emit_addr(p, b, pointer));
    s32 sum = emit_binary(p, b, IR_ADD, IR_I64, from_forty, emit_load(p, b, IR_I64, address));
    Ir_Instr *call = ir_emit_call(m, p, b, interp_test_proc(m, "read"), {});
    s32 counted = call->result;
    emit_ret(p, b, emit_binary(p, b, IR_ADD, IR_I64, sum, counted));
    interp_test_run(in, m, "later", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 40 + 11 + 11);
    if (r.ok) {
        u64 held = 0;
        memcpy(&held, interp_global(in, pointer), sizeof held);
        CHECK(held == (u64)(uintptr_t)interp_global(in, counter));
    }
    interp_test_free(&r);

    // A foreign procedure it gains is C's as well: strlen, which a global
    // gained holds the value of, and a procedure gained calls on a literal
    // gained.
    s32 strlen_proc = (s32)m->procs.count;
    Ir_Proc *c = ir_new_proc(m, &a, str("strlen"));
    c->is_foreign = true;
    ir_add_param(c, IR_PTR, IR_EXT_NONE);
    array_add(&c->results, {IR_I64, IR_EXT_NONE, 0});
    s32 text = add_string(m, "str.0", "seven!!");
    s32 holder = add_byte_global(m, "holder", 8, 8);
    array_add(&m->globals[holder].relocs, Ir_Reloc{0, strlen_proc, true});
    p = new_proc_returning(m, &a, "measure", IR_I64);
    b = ir_new_block(&a, p);
    Array<s32> call_args = {};
    array_add(&call_args, emit_addr(p, b, text));
    emit_ret(p, b, ir_emit_call(m, p, b, strlen_proc, call_args)->result);
    interp_test_run(in, m, "measure", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 7);
    if (r.ok) {
        u64 held = 0;
        memcpy(&held, interp_global(in, holder), sizeof held);
        CHECK(held == (u64)(uintptr_t)interp_test_c_function("strlen"));
    }
    interp_test_free(&r);
    array_free(&call_args);
    interp_free(in);
    arena_free(&a);
}

// Issue #115: runs lowered on demand into one compile-time module, run in
// one interpreter.

// The int the compile-time bytes of m's global `name` hold.
static s64 interp_test_int_global(Interp *in, Ir_Module *m, const char *name) {
    s64 value = 0;
    memcpy(&value, interp_global(in, interp_test_global(m, name)), sizeof value);
    return value;
}

TEST(interp_runs_lowered_runs_in_one_world) {
    // test_ir.cpp's program: each run lowered, then run, the module growing
    // between them, and counter carrying over from one run to the next.
    Arena a = arena_make();
    Lowered_Runs lowered = lower_runs_of(&a, LOWERING_ON_DEMAND_PROGRAM);
    Ir_Module *m = lowered.module;
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_run(in, ir_lower_run(lowered.lowering, lowered.file->runs[0]), {}, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 0);
    if (r.ok) CHECK_EQ(interp_test_int_global(in, m, "counter"), 6);
    interp_test_free(&r);

    interp_run(in, ir_lower_run(lowered.lowering, lowered.file->runs[1]), {}, &a, &r);
    CHECK(r.ok);
    if (r.ok) CHECK_EQ(interp_test_int_global(in, m, "counter"), 7);
    interp_test_free(&r);

    interp_run(in, ir_lower_run(lowered.lowering, constant_run(lowered.file, "N")), {}, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 6);
    if (r.ok) CHECK_EQ(interp_test_int_global(in, m, "counter"), 8);
    interp_test_free(&r);
    interp_free(in);
    lowered_runs_free(&lowered);
    arena_free(&a);
}

TEST(interp_fails_a_call_of_a_procedure_not_lowered) {
    // A Rig procedure with no blocks is only declared: its body was never
    // lowered. A call of it, direct or through its value, fails at the
    // call, before any frame is pushed for it.
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    new_proc_returning(m, &a, "empty", IR_VOID);
    Ir_Proc *starts = new_proc_returning(m, &a, "main", IR_VOID);
    starts->source_name = str("main");
    s32 b = ir_new_block(&a, starts);
    ir_emit_call(m, starts, b, interp_test_proc(m, "empty"), {})->pos = {0, 3, 5};
    emit_ret(starts, b, -1);

    // through: empty called through its value, as () -> ().
    Ir_Proc *through = new_proc_returning(m, &a, "through", IR_VOID);
    through->source_name = str("through");
    b = ir_new_block(&a, through);
    Ir_Instr *address = ir_emit(through, b, IR_PROC_ADDR, IR_PTR);
    address->target = interp_test_proc(m, "empty");
    ir_emit_call_indirect(through, b, address->result, arena_new<Ir_Proc>(&a), {})->pos = {0, 7, 9};
    emit_ret(through, b, -1);

    Interp *in = interp_new(m);
    interp_test_fails_at(in, m, "main", &a, "call of an address that isn't a procedure", 3, 5);
    interp_test_fails_at(in, m, "through", &a, "call of an address that isn't a procedure", 7, 9);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_finds_foreign_procedures_by_address) {
    // A foreign procedure's value is its C function's address, which leads
    // back to the procedure once the interpreter has found it; nothing else
    // does, null included, nor a search that starts after it. strlen comes
    // after puts, so its index isn't 0.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                "strlen :: (s: *u8) -> u64 #foreign libc;\n"
                                "get :: () -> *void { return cast(*void) strlen; }\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_proc(m, "strlen"), 1);
    Interp *in = interp_new(m);
    CHECK_EQ(interp_c_function_at(in, 1, 0), -1);
    Interp_Result r = {};
    interp_test_run(in, m, "get", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) {
        u64 address = r.results[0];
        CHECK_EQ(interp_c_function_at(in, address, 0), interp_test_proc(m, "strlen"));
        CHECK_EQ(interp_c_function_at(in, address, interp_test_proc(m, "strlen")), interp_test_proc(m, "strlen"));
        CHECK_EQ(interp_c_function_at(in, address, interp_test_proc(m, "strlen") + 1), -1);
        CHECK_EQ(interp_c_function_at(in, address + 1, 0), -1);
        CHECK_EQ(interp_c_function_at(in, 0, 0), -1);
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_bounds_checks_are_on_at_compile_time) {
    // A run's code is always bounds checked: its failure is in the run's
    // own procedure, #run, at the '[' (the check's place), and
    // __rig_bounds_failed, the compiler's, is left out of the frames.
    Arena a = arena_make();
    Lowered_Runs lowered = lower_runs_of(&a, "#run { a : [3]int; i := 5; x := a[i]; }\nmain :: () { }\n");
    Interp *in = interp_new(lowered.module);
    Interp_Result r = {};
    interp_run(in, ir_lower_run(lowered.lowering, lowered.file->runs[0]), {}, &a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, "index 5 is out of bounds (count 3)");
    CHECK_EQ(r.frames.count, 1);
    if (r.frames.count == 1) {
        CHECK_STR(r.frames[0].proc, "#run");
        CHECK_EQ(r.frames[0].pos.line, 1);
        CHECK_EQ(r.frames[0].pos.col, 34);
    }
    interp_test_free(&r);
    interp_free(in);
    lowered_runs_free(&lowered);
    arena_free(&a);
}

// The call thunks are x86-64's and macOS arm64's (thunk.cpp): on another
// host a test that calls one skips, and the symbol is a stand-in no test
// reaches.
#if THUNK_HAS_ONE
#define THUNK_TEST_NEEDS_THE_THUNK() ((void)0)
#else
#define THUNK_TEST_NEEDS_THE_THUNK()                         \
    do {                                                     \
        test_skip("there's no call thunk for this host");    \
        return;                                              \
    } while (0)
extern "C" void rig_thunk_call(Thunk_Call *) {
    RIG_ASSERT(false);
}
#endif

TEST(interp_a_run_meeting_no_case) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // A run whose #complete switch meets a value no case has stops with the
    // no-case message alone, its "PATH:L:C: runtime error: " left out (the
    // panic's c), and frames in the source's procedures only, pick at the
    // switch's `if` and #run at its `#run`: __rig_no_case, the compiler's, is
    // left out of them.
    Arena a = arena_make();
    Lowered_Runs lowered = lower_runs_of(&a,
                                         "Mode :: enum s8 { ALLOCATE; FREE :: -2; }\n"
                                         "pick :: (m: Mode) {\n"
                                         "    if #complete m == { case .ALLOCATE; case .FREE; }\n"
                                         "}\n"
                                         "#run pick(cast(Mode) -7);\n"
                                         "main :: () { }\n");
    Interp *in = interp_new(lowered.module);
    Interp_Result r = {};
    interp_run(in, ir_lower_run(lowered.lowering, lowered.file->runs[0]), {}, &a, &r);
    CHECK(!r.ok);
    CHECK_STR(r.message, "no case for value -7 of 'Mode'");
    CHECK_EQ(r.frames.count, 2);
    if (r.frames.count == 2) {
        CHECK_STR(r.frames[0].proc, "pick");
        CHECK_EQ(r.frames[0].pos.line, 3);
        CHECK_EQ(r.frames[0].pos.col, 5);
        CHECK_STR(r.frames[1].proc, "#run");
        CHECK_EQ(r.frames[1].pos.line, 5);
        CHECK_EQ(r.frames[1].pos.col, 1);
    }
    interp_test_free(&r);
    interp_free(in);
    lowered_runs_free(&lowered);
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// The call thunks (thunk.h): C functions called with canonical values laid
// out by the host's convention, as the interpreter calls C.

// The most arguments a test's C call takes, and the size of the text the
// snprintf calls write.
static const s64 THUNK_TEST_MAX_ARGS = 24;
static const s64 THUNK_TEST_TEXT_SIZE = 128;

// The host's own of three expectations: `windows` on Windows, `linux` on
// Linux, `macos` on macOS.
template <typename T>
static T thunk_test_host([[maybe_unused]] T windows, [[maybe_unused]] T linux, [[maybe_unused]] T macos) {
#ifdef _WIN32
    return windows;
#elif defined(__APPLE__)
    return macos;
#else
    return linux;
#endif
}

// Sets the registers a call's results come back in, as the call would
// leave them: the first two integer ones and the first two float ones
// (rax, rdx, xmm0, xmm1; x0, x1, v0, v1).
static void thunk_test_set_results(Thunk_Call *call, u64 int0, u64 int1, u64 float0, u64 float1) {
#if THUNK_ARM64
    call->x0 = int0;
    call->x1 = int1;
    call->v[0] = float0;
    call->v[1] = float1;
#else
    call->rax = int0;
    call->rdx = int1;
    call->xmm0 = float0;
    call->xmm1 = float1;
#endif
}

// A C call's arguments, added one at a time.
// fixed, when 0 or more, is a variadic callee's fixed parameters: the
// arguments added from it on are variadic.
struct Thunk_Test_Args {
    Thunk_Argument args[THUNK_TEST_MAX_ARGS];
    s64 count;
    s64 fixed = -1;
};

// Adds an argument; one with a byval, a ptr to that many bytes, which the
// thunk copies onto the stack (Ir_Param.byval).
static void thunk_test_add(Thunk_Test_Args *args, Ir_Type type, u64 value, Ir_Ext ext = IR_EXT_NONE,
                           s64 byval = 0) {
    RIG_ASSERT(args->count < THUNK_TEST_MAX_ARGS);
    Thunk_Argument *arg = &args->args[args->count++];
    *arg = {};
    arg->value = value;
    arg->type = type;
    arg->ext = ext;
    arg->byval = byval;
    arg->variadic = args->fixed >= 0 && args->count > args->fixed;
}

// `function` called with args through rig_thunk_call: the canonical bits of
// its `count` results, typed `results`, in out. *stack_count, when asked
// for, is how many stack slots the arguments took.
static void thunk_test_call_results(void *function, Thunk_Test_Args *args, const Ir_Param *results, s64 count,
                                    u64 *out, s64 *stack_count = nullptr) {
    Thunk_Call call = {};
    call.target = function;
    Array<u64> stack = {};
    thunk_place(&call, args->args, args->count, &stack);
    if (stack_count) *stack_count = (s64)call.stack_count;
    rig_thunk_call(&call);
    array_free(&stack);
    thunk_results(&call, results, count, out);
}

// The same with one result, of type `result`, or none for IR_VOID: its
// canonical bits, 0 for none.
static u64 thunk_test_call(void *function, Thunk_Test_Args *args, Ir_Type result, s64 *stack_count = nullptr) {
    Ir_Param param = {result, IR_EXT_NONE, 0};
    u64 out = 0;
    thunk_test_call_results(function, args, &param, result == IR_VOID ? 0 : 1, &out, stack_count);
    return out;
}

// Only the result of type `type` in registers *call holds, as thunk_results
// reads it.
static u64 thunk_test_result(Thunk_Call *call, Ir_Type type) {
    Ir_Param param = {type, IR_EXT_NONE, 0};
    u64 out = 0;
    thunk_results(call, &param, 1, &out);
    return out;
}

// snprintf(text, THUNK_TEST_TEXT_SIZE, format, ...)'s first three
// arguments, which every snprintf call here starts with.
static void thunk_test_snprintf_start(Thunk_Test_Args *args, char *text, const char *format) {
    thunk_test_add(args, IR_PTR, (u64)(uintptr_t)text);
    thunk_test_add(args, IR_I64, (u64)THUNK_TEST_TEXT_SIZE);
    thunk_test_add(args, IR_PTR, (u64)(uintptr_t)format);
    args->fixed = 3;
}

// Those three, then the 12 values THUNK_TEST_TWELVE_FORMAT takes: 8
// integers and 7 doubles in all, past Windows' 4 registers and SysV's 6
// integer ones. snprintf writes THUNK_TEST_TWELVE_TEXT for them; a test
// passing more appends their conversions and text to these.
#define THUNK_TEST_TWELVE_FORMAT "%d %f %s %lld %f %d %f %f %f %f %f %d"
#define THUNK_TEST_TWELVE_TEXT \
    "1 2.500000 three -4000000000 5.250000 -6 7.500000 8.125000 9.500000 10.750000 11.000000 12"

static void thunk_test_snprintf_args(Thunk_Test_Args *args, char *text, const char *format) {
    thunk_test_snprintf_start(args, text, format);
    thunk_test_add(args, IR_I32, 1);
    thunk_test_add(args, IR_F64, f64_bits(2.5));
    thunk_test_add(args, IR_PTR, (u64)(uintptr_t) "three");
    thunk_test_add(args, IR_I64, (u64)-4000000000LL);
    thunk_test_add(args, IR_F64, f64_bits(5.25));
    thunk_test_add(args, IR_I32, (u32)-6);  // canonical: zero-extended from 32 bits
    thunk_test_add(args, IR_F64, f64_bits(7.5));
    thunk_test_add(args, IR_F64, f64_bits(8.125));
    thunk_test_add(args, IR_F64, f64_bits(9.5));
    thunk_test_add(args, IR_F64, f64_bits(10.75));
    thunk_test_add(args, IR_F64, f64_bits(11.0));
    thunk_test_add(args, IR_I32, 12);
}

// Calls snprintf with args (into `text`, THUNK_TEST_TEXT_SIZE bytes, as
// thunk_test_snprintf_start started them), and checks what it wrote, what
// it returned and how many 8-byte words of arguments the host's convention
// put on the stack. On macOS that's every variadic argument, one word each.
static void thunk_test_snprintf(Thunk_Test_Args *args, char *text, const char *expected, s64 windows_stack,
                                s64 sysv_stack, s64 macos_stack) {
    memset(text, 0, (size_t)THUNK_TEST_TEXT_SIZE);
    s64 stack_count = 0;
    u64 written = thunk_test_call((void *)&snprintf, args, IR_I32, &stack_count);
    CHECK_STR(text, expected);
    CHECK_EQ(written, strlen(expected));
    CHECK_EQ(stack_count, thunk_test_host(windows_stack, sysv_stack, macos_stack));
}

TEST(thunk_calls_snprintf_past_the_registers) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // A variadic call with integers and doubles mixed past every register.
    // The thunk keeps the stack 16-aligned at the call by padding it when
    // the stack arguments are an even number, so each host runs with an
    // odd and an even number of them, and SysV runs with doubles past its
    // 8 xmm registers too.
    char text[THUNK_TEST_TEXT_SIZE];

    // The 12 values: Windows 11 on the stack, SysV 2 (integers), macOS all
    // 12.
    Thunk_Test_Args args = {};
    thunk_test_snprintf_args(&args, text, THUNK_TEST_TWELVE_FORMAT);
    thunk_test_snprintf(&args, text, THUNK_TEST_TWELVE_TEXT, 11, 2, 12);

    // And one integer more: Windows 12, SysV 3, macOS 13.
    args = {};
    thunk_test_snprintf_args(&args, text, THUNK_TEST_TWELVE_FORMAT " %d");
    thunk_test_add(&args, IR_I32, 13);
    thunk_test_snprintf(&args, text, THUNK_TEST_TWELVE_TEXT " 13", 12, 3, 13);

    // Two doubles more, 9 in all: Windows 13, SysV 3 (two integers, a
    // double), macOS 14.
    args = {};
    thunk_test_snprintf_args(&args, text, THUNK_TEST_TWELVE_FORMAT " %f %f");
    thunk_test_add(&args, IR_F64, f64_bits(13.5));
    thunk_test_add(&args, IR_F64, f64_bits(14.25));
    thunk_test_snprintf(&args, text, THUNK_TEST_TWELVE_TEXT " 13.500000 14.250000", 13, 3, 14);

    // Two doubles and an integer more: Windows 14, SysV 4, macOS 15.
    args = {};
    thunk_test_snprintf_args(&args, text, THUNK_TEST_TWELVE_FORMAT " %f %f %d");
    thunk_test_add(&args, IR_F64, f64_bits(13.5));
    thunk_test_add(&args, IR_F64, f64_bits(14.25));
    thunk_test_add(&args, IR_I32, 15);
    thunk_test_snprintf(&args, text, THUNK_TEST_TWELVE_TEXT " 13.500000 14.250000 15", 14, 4, 15);
}

TEST(thunk_passes_a_variadic_double_in_a_register) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // snprintf(text, size, "%f %d", 2.5, 7): the double is the fourth
    // argument, in r9 and xmm3 on Windows. A variadic callee reads it from
    // the integer register, so the thunk must put it in both. On SysV it is
    // the first xmm register's, with al 1, and nothing goes on the stack. On
    // macOS a variadic argument always goes on the stack, the registers
    // free or not: the double and the int, a word each.
    char text[THUNK_TEST_TEXT_SIZE];
    Thunk_Test_Args args = {};
    thunk_test_snprintf_start(&args, text, "%f %d");
    thunk_test_add(&args, IR_F64, f64_bits(2.5));
    thunk_test_add(&args, IR_I32, 7);
    thunk_test_snprintf(&args, text, "2.500000 7", 1, 0, 2);
}

TEST(thunk_reuses_a_call_and_its_stack) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // One Thunk_Call and one stack array for three calls, as a caller may
    // keep them: each thunk_place empties the stack and rewrites every
    // argument field, so nothing the call before left remains. Windows: 14
    // stack arguments, then a double in floats[3] and 1 on the stack, then
    // neither. SysV: 4 on the stack and 8 xmm registers, then 1 xmm
    // register, then none. macOS: the variadic arguments, 15 words, then 2,
    // then none, and no float register either time.
    Thunk_Call call = {};
    Array<u64> stack = {};
    char text[THUNK_TEST_TEXT_SIZE];

    Thunk_Test_Args args = {};
    thunk_test_snprintf_args(&args, text, THUNK_TEST_TWELVE_FORMAT " %f %f %d");
    thunk_test_add(&args, IR_F64, f64_bits(13.5));
    thunk_test_add(&args, IR_F64, f64_bits(14.25));
    thunk_test_add(&args, IR_I32, 15);
    memset(text, 0, sizeof text);
    call.target = (void *)&snprintf;
    thunk_place(&call, args.args, args.count, &stack);
    CHECK_EQ(call.stack_count, thunk_test_host(14, 4, 15));
#if THUNK_ARM64
    for (s64 i = 0; i < 8; i++) CHECK_EQ(call.floats[i], 0);
#elif !defined(_WIN32)
    CHECK_EQ(call.vector_count, 8);
#endif
    rig_thunk_call(&call);
    CHECK_STR(text, THUNK_TEST_TWELVE_TEXT " 13.500000 14.250000 15");

    args = {};
    thunk_test_snprintf_start(&args, text, "%f %d");
    thunk_test_add(&args, IR_F64, f64_bits(2.5));
    thunk_test_add(&args, IR_I32, 7);
    memset(text, 0, sizeof text);
    thunk_place(&call, args.args, args.count, &stack);
    CHECK_EQ(call.stack_count, thunk_test_host(1, 0, 2));
#if THUNK_ARM64
    for (s64 i = 0; i < 8; i++) CHECK_EQ(call.floats[i], 0);
#elif !defined(_WIN32)
    CHECK_EQ(call.vector_count, 1);
    for (s64 i = 1; i < 8; i++) CHECK_EQ(call.floats[i], 0);
#endif
    rig_thunk_call(&call);
    CHECK_STR(text, "2.500000 7");
    CHECK_EQ(thunk_test_result(&call, IR_I32), 10);

    args = {};
    thunk_test_add(&args, IR_PTR, (u64)(uintptr_t) "hello");
    call.target = (void *)&strlen;
    thunk_place(&call, args.args, args.count, &stack);
    CHECK_EQ(call.stack_count, 0);
    CHECK_EQ(stack.count, 0);
#if !THUNK_ARM64
    CHECK_EQ(call.vector_count, 0);
#endif
    for (s64 i = 1; i < (s64)(sizeof call.ints / sizeof call.ints[0]); i++) CHECK_EQ(call.ints[i], 0);
    for (s64 i = 0; i < 8; i++) CHECK_EQ(call.floats[i], 0);
    rig_thunk_call(&call);
    CHECK_EQ(thunk_test_result(&call, IR_I64), 5);
    array_free(&stack);
}

TEST(thunk_calls_strlen) {
    THUNK_TEST_NEEDS_THE_THUNK();
    Thunk_Test_Args args = {};
    thunk_test_add(&args, IR_PTR, (u64)(uintptr_t) "hello, thunk");
    CHECK_EQ(thunk_test_call((void *)&strlen, &args, IR_I64), 12);
    args = {};
    thunk_test_add(&args, IR_PTR, (u64)(uintptr_t) "");
    CHECK_EQ(thunk_test_call((void *)&strlen, &args, IR_I64), 0);
}

TEST(thunk_float_results) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // An f32 result is xmm0's low 32 bits, an f64 all 64, and an f32
    // argument goes in an xmm register's low 32. C++'s <math.h> overloads
    // some of these, so each is taken as the one C function it is.
    float (*copysign_float)(float, float) = copysignf;
    Thunk_Test_Args args = {};
    thunk_test_add(&args, IR_F32, interp_f32_bits(3.0f));
    thunk_test_add(&args, IR_F32, interp_f32_bits(-1.0f));
    CHECK_EQ(thunk_test_call((void *)copysign_float, &args, IR_F32), interp_f32_bits(-3.0f));

    // A double and an int: in xmm0 and the first integer register on SysV,
    // which counts them apart; in xmm0 and rdx on Windows, by position.
    double (*ldexp_double)(double, int) = ldexp;
    args = {};
    thunk_test_add(&args, IR_F64, f64_bits(1.0));
    thunk_test_add(&args, IR_I32, 10);
    CHECK_EQ(thunk_test_call((void *)ldexp_double, &args, IR_F64), f64_bits(1024.0));
}

// C functions with fixed float parameters, for
// thunk_passes_fixed_float_parameters. thunk_test_four_doubles takes xmm0
// to xmm3 on both hosts; thunk_test_mixed alternates integers and floats,
// so takes xmm1 and xmm3 on Windows, by position, and xmm0 and xmm1 on
// SysV, which counts them apart. (SysV's xmm4 to xmm7 are
// thunk_passes_fixed_parameters_past_the_registers'.) Each weighs its
// parameters differently, so a parameter that went to the wrong register,
// or to none, changes the result.
static double thunk_test_four_doubles(double a, double b, double c, double d) {
    return a + 2.0 * b + 4.0 * c + 8.0 * d;
}

static double thunk_test_mixed(u64 a, float b, u64 c, double d) {
    return (double)a + 2.0 * (double)b + 4.0 * (double)c + 8.0 * d;
}

TEST(thunk_passes_fixed_float_parameters) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // Four doubles: xmm0 to xmm3 on both hosts. On Windows snprintf, being
    // variadic, reads its doubles from the integer registers, so only a
    // fixed-parameter callee shows that xmm2 and xmm3 are loaded.
    // 1 + 2*2 + 4*3 + 8*4 = 49.
    Thunk_Test_Args args = {};
    thunk_test_add(&args, IR_F64, f64_bits(1.0));
    thunk_test_add(&args, IR_F64, f64_bits(2.0));
    thunk_test_add(&args, IR_F64, f64_bits(3.0));
    thunk_test_add(&args, IR_F64, f64_bits(4.0));
    CHECK_EQ(thunk_test_call((void *)thunk_test_four_doubles, &args, IR_F64), f64_bits(49.0));

    // Integers and floats taking turns: by position on Windows, rcx, xmm1,
    // r8, xmm3; counted apart on SysV, rdi, xmm0, rsi, xmm1.
    // 3 + 2*0.25 + 4*5 + 8*0.125 = 24.5.
    args = {};
    thunk_test_add(&args, IR_I64, 3);
    thunk_test_add(&args, IR_F32, interp_f32_bits(0.25f));
    thunk_test_add(&args, IR_I64, 5);
    thunk_test_add(&args, IR_F64, f64_bits(0.125));
    CHECK_EQ(thunk_test_call((void *)thunk_test_mixed, &args, IR_F64), f64_bits(24.5));
}

// C functions of narrow types for thunk_narrow_results_and_arguments. A
// narrow result's upper bits are whatever the callee left there, on either
// convention, so thunk_results masks them. Which build leaves what depends
// on the compiler: at -O0 (on both hosts) thunk_test_negate negates the
// whole widened int, so negating 1 leaves 0xFFFFFFFF in eax; at -O2 it
// negates al alone, which on SysV leaves the argument's upper bits, all
// ones for -5, and on Windows the canonical argument's zeros.
// thunk_test_same returns its whole register, so whatever the build, it
// shows the bits above a narrow result and how the thunk widened an
// argument. And SysV clang-built code takes a narrow argument already
// widened to 32 bits by the caller (llvm_backend.cpp's
// extension_attribute): at -O2 thunk_test_widen is a plain move there, so
// it returns what the thunk widened.
static signed char thunk_test_negate(signed char c) {
    return (signed char)-c;
}

static int thunk_test_widen(signed char c) {
    return c;
}

static bool thunk_test_is_negative(int n) {
    return n < 0;
}

static u64 thunk_test_same(u64 x) {
    return x;
}

static double thunk_test_same_double(double x) {
    return x;
}

// The s8 0xFB (-5) and the s16 0x8001, passed IR_EXT_SIGN, as the callee's
// register or stack slot holds them whole: on SysV sign-extended to all 64
// bits; on Windows as they are, canonical.
#ifdef _WIN32
static const u64 THUNK_TEST_S8_WIDENED = 0xFB, THUNK_TEST_S16_WIDENED = 0x8001;
#else
static const u64 THUNK_TEST_S8_WIDENED = 0xFFFFFFFFFFFFFFFB, THUNK_TEST_S16_WIDENED = 0xFFFFFFFFFFFF8001;
#endif

TEST(thunk_narrow_results_and_arguments) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // -5 as an s8 is 0xFB, canonical; negated it's 5.
    Thunk_Test_Args args = {};
    thunk_test_add(&args, IR_I8, 0xFB, IR_EXT_SIGN);
    CHECK_EQ(thunk_test_call((void *)thunk_test_negate, &args, IR_I8), 5);
    // 1 negated is -1: 0xFF as an i8, nothing above.
    args = {};
    thunk_test_add(&args, IR_I8, 1, IR_EXT_SIGN);
    CHECK_EQ(thunk_test_call((void *)thunk_test_negate, &args, IR_I8), 0xFF);
    // -5 as an int: 0xFFFFFFFB, canonical i32 (on SysV at -O2 it is the
    // thunk's widening, returned as it is).
    args = {};
    thunk_test_add(&args, IR_I8, 0xFB, IR_EXT_SIGN);
    CHECK_EQ(thunk_test_call((void *)thunk_test_widen, &args, IR_I32), 0xFFFFFFFB);
    // A bool result is 0 or 1.
    args = {};
    thunk_test_add(&args, IR_I32, (u32)-3);
    CHECK_EQ(thunk_test_call((void *)thunk_test_is_negative, &args, IR_I1), 1);
    args = {};
    thunk_test_add(&args, IR_I32, 4);
    CHECK_EQ(thunk_test_call((void *)thunk_test_is_negative, &args, IR_I1), 0);

    // A whole register read back as each narrower type: only that type's
    // bits, whatever is above them.
    args = {};
    thunk_test_add(&args, IR_I64, 0x123456789ABCDE01);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I1), 1);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I8), 0x01);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I16), 0xDE01);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I32), 0x9ABCDE01);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), 0x123456789ABCDE01);
    // A bool with al's other bits set is still bit 0 alone.
    args = {};
    thunk_test_add(&args, IR_I64, 0x123456789ABCDEFE);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I1), 0);

    // An f32 result is xmm0's low 32 bits (3.0f), whatever is above them
    // (here 2.0's high half).
    args = {};
    thunk_test_add(&args, IR_F64, 0x4000000040400000);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same_double, &args, IR_F32), interp_f32_bits(3.0f));

    // A narrow argument as the callee's register holds it: on SysV an
    // IR_EXT_SIGN i8 or i16 sign-extended to all 64 bits, anything else as
    // it is, canonical; on Windows every one as it is.
    args = {};
    thunk_test_add(&args, IR_I8, 0xFB, IR_EXT_SIGN);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), THUNK_TEST_S8_WIDENED);
    args = {};
    thunk_test_add(&args, IR_I8, 0x05, IR_EXT_SIGN);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), 0x05);
    args = {};
    thunk_test_add(&args, IR_I8, 0x7F, IR_EXT_SIGN);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), 0x7F);
    args = {};
    thunk_test_add(&args, IR_I16, 0x8001, IR_EXT_SIGN);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), THUNK_TEST_S16_WIDENED);
    args = {};
    thunk_test_add(&args, IR_I16, 0x7FFF, IR_EXT_SIGN);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), 0x7FFF);
    args = {};
    thunk_test_add(&args, IR_I8, 0xFB, IR_EXT_ZERO);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), 0xFB);
    args = {};
    thunk_test_add(&args, IR_I16, 0x8001, IR_EXT_ZERO);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), 0x8001);
    args = {};
    thunk_test_add(&args, IR_I32, 0xFFFFFFFB);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), 0xFFFFFFFB);
    // A bool argument goes in an integer register as it is, 0 or 1 and
    // nothing above, on both hosts.
    args = {};
    thunk_test_add(&args, IR_I1, 1);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), 1);
    args = {};
    thunk_test_add(&args, IR_I1, 0);
    CHECK_EQ(thunk_test_call((void *)thunk_test_same, &args, IR_I64), 0);
}

TEST(thunk_results_mask_what_the_callee_left) {
    // thunk_results alone, one result each, on registers whose bits above
    // each narrow type are not zero: only the type's own bits come back.
    // No result is nothing: out is left alone.
    Thunk_Call call = {};
    thunk_test_set_results(&call, 0xDEADBEEF12345601, 0, 0xFFFFFFFF40400000, 0);
    u64 untouched = 7;
    thunk_results(&call, nullptr, 0, &untouched);
    CHECK_EQ(untouched, 7);
    CHECK_EQ(thunk_test_result(&call, IR_I1), 1);
    CHECK_EQ(thunk_test_result(&call, IR_I8), 0x01);
    CHECK_EQ(thunk_test_result(&call, IR_I16), 0x5601);
    CHECK_EQ(thunk_test_result(&call, IR_I32), 0x12345601);
    CHECK_EQ(thunk_test_result(&call, IR_I64), 0xDEADBEEF12345601);
    CHECK_EQ(thunk_test_result(&call, IR_PTR), 0xDEADBEEF12345601);
    CHECK_EQ(thunk_test_result(&call, IR_F32), 0x40400000);
    CHECK_EQ(thunk_test_result(&call, IR_F64), 0xFFFFFFFF40400000);
    // A bool is bit 0 alone: 0 however many bits above it are set, in al
    // too, and 1 whatever is above it.
    thunk_test_set_results(&call, 0xDEADBEEF12345600, 0, 0, 0);
    CHECK_EQ(thunk_test_result(&call, IR_I1), 0);
    thunk_test_set_results(&call, 0xDEADBEEF123456FE, 0, 0, 0);
    CHECK_EQ(thunk_test_result(&call, IR_I1), 0);
    CHECK_EQ(thunk_test_result(&call, IR_I8), 0xFE);
    thunk_test_set_results(&call, 0xDEADBEEF12345603, 0, 0, 0);
    CHECK_EQ(thunk_test_result(&call, IR_I1), 1);
}

TEST(thunk_results_reads_each_register) {
    // Two results, as a struct's two pieces come back on SysV: each from
    // the next register of its kind, integers from rax then rdx (x0 then
    // x1), floats from xmm0 then xmm1 (v0 then v1), whatever kind came
    // before; a narrow one masked as a lone result is.
    Thunk_Call call = {};
    thunk_test_set_results(&call, 0x1111111111111111, 0x2222222222222222, 0x3333333333333333, 0x4444444444444444);
    struct Row {
        Ir_Type types[2];
        s64 count;
        u64 expected[2];
    };
    static const Row rows[] = {
        {{IR_I64, IR_F64}, 2, {0x1111111111111111, 0x3333333333333333}},
        {{IR_F64, IR_I64}, 2, {0x3333333333333333, 0x1111111111111111}},
        {{IR_F64, IR_F64}, 2, {0x3333333333333333, 0x4444444444444444}},
        {{IR_I64, IR_I64}, 2, {0x1111111111111111, 0x2222222222222222}},
        {{IR_PTR, IR_I32}, 2, {0x1111111111111111, 0x22222222}},
        {{IR_F32, IR_F32}, 2, {0x33333333, 0x44444444}},
        {{IR_I8, IR_VOID}, 1, {0x11, 0}},
    };
    for (s64 i = 0; i < (s64)(sizeof rows / sizeof rows[0]); i++) {
        Ir_Param results[2] = {{rows[i].types[0], IR_EXT_NONE, 0}, {rows[i].types[1], IR_EXT_NONE, 0}};
        u64 out[2] = {};
        thunk_results(&call, results, rows[i].count, out);
        CHECK_EQ(out[0], rows[i].expected[0]);
        CHECK_EQ(out[1], rows[i].expected[1]);
    }
}

// C-layout structs, C_ABI_TYPES' (test_c_abi.cpp) of the same names, and
// clang-built functions taking and returning them by value, for
// thunk_passes_structs_by_value and thunk_returns_two_registers. Each
// function weighs its arguments' fields by their places, so a piece in the
// wrong register, or bytes from the wrong place, change the sum.
struct Thunk_Test_Vector2 {
    float x, y;
};

struct Thunk_Test_Vector3 {
    float x, y, z;
};

struct Thunk_Test_ID {
    s64 i;
    double d;
};

struct Thunk_Test_DI {
    double d;
    s64 i;
};

struct Thunk_Test_S8 {
    s64 a;
};

struct Thunk_Test_S16 {
    s64 a, b;
};

struct Thunk_Test_D2 {
    double a, b;
};

struct Thunk_Test_Matrix {
    float m[16];
};

struct Thunk_Test_Rectangle {
    float x, y, width, height;
};

struct Thunk_Test_D4 {
    double a, b, c, d;
};

struct Thunk_Test_S32 {
    s64 a, b, c, d;
};

static double thunk_test_vector2(Thunk_Test_Vector2 v) {
    return (double)v.x + 2.0 * (double)v.y;
}

static double thunk_test_id(Thunk_Test_ID v) {
    return (double)v.i + 2.0 * v.d;
}

static double thunk_test_matrix(Thunk_Test_Matrix v) {
    double sum = 0;
    for (int i = 0; i < 16; i++) sum += (double)(i + 1) * (double)v.m[i];
    return sum;
}

static double thunk_test_around_matrix(s64 a, s64 b, s64 c, s64 d, s64 e, s64 f, s64 g, Thunk_Test_Matrix m,
                                       s64 h) {
    double sum = (double)(a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 24 * h);
    for (int i = 0; i < 16; i++) sum += (double)(i + 8) * (double)m.m[i];
    return sum;
}

static double thunk_test_around_vector3(double d0, double d1, double d2, double d3, double d4, double d5,
                                        double d6, double d7, double e, Thunk_Test_Vector3 v, double g) {
    return d0 + 2 * d1 + 3 * d2 + 4 * d3 + 5 * d4 + 6 * d5 + 7 * d6 + 8 * d7 + 9 * e + 10 * (double)v.x +
           11 * (double)v.y + 12 * (double)v.z + 13 * g;
}

static s64 thunk_test_late(s64 a, s64 b, s64 c, s64 d, s64 e, Thunk_Test_S16 s, Thunk_Test_S8 t) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * s.a + 7 * s.b + 8 * t.a;
}

static double thunk_test_mixed_structs(double d0, double d1, double d2, double d3, double d4, double d5,
                                       double d6, s64 i, Thunk_Test_DI x, Thunk_Test_DI y) {
    return d0 + 2 * d1 + 3 * d2 + 4 * d3 + 5 * d4 + 6 * d5 + 7 * d6 + 8 * (double)i + 9 * x.d +
           10 * (double)x.i + 11 * y.d + 12 * (double)y.i;
}

static Thunk_Test_ID thunk_test_make_id(s64 n) {
    return {n, (double)n + 0.5};
}

static Thunk_Test_DI thunk_test_make_di(s64 n) {
    return {(double)n + 0.5, n};
}

static Thunk_Test_S16 thunk_test_make_s16(s64 n) {
    return {n, -n};
}

static Thunk_Test_D2 thunk_test_make_d2(s64 n) {
    return {(double)n + 0.25, (double)n + 0.5};
}

static Thunk_Test_S8 thunk_test_make_s8(s64 n) {
    return {n};
}

static Thunk_Test_Rectangle thunk_test_make_rectangle(s64 n) {
    return {(float)n, (float)n + 1.0f, (float)n + 2.0f, (float)n + 3.0f};
}

static Thunk_Test_D4 thunk_test_make_d4(s64 n) {
    return {(double)n + 0.5, (double)n + 1.5, (double)n + 2.5, (double)n + 3.5};
}

static Thunk_Test_S32 thunk_test_make_s32(s64 n) {
    return {n, n + 1, n + 2, n + 3};
}

static double thunk_test_rectangle_late(double d0, double d1, double d2, double d3, double d4, double d5,
                                        Thunk_Test_Rectangle r, double g) {
    return d0 + d1 + d2 + d3 + d4 + d5 + 10.0 * ((double)r.x + (double)r.y + (double)r.width + (double)r.height) +
           100.0 * g;
}

static s64 thunk_test_s16_late(s64 a, s64 b, s64 c, s64 d, s64 e, s64 f, s64 g, Thunk_Test_S16 s, s64 h) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * s.a + 9 * s.b + 10 * h;
}

// What the host's C passes C_ABI_TYPES' types named `names` as, and the
// one named `result` (null for none): c_signature on target_host().
static C_Signature thunk_test_signature(Ast_File *f, const char *const *names, s64 param_count,
                                        const char *result) {
    Type *params[16];
    RIG_ASSERT(param_count <= 16);
    for (s64 i = 0; i < param_count; i++) params[i] = c_abi_type(f, names[i]);
    return c_signature(target_host(), params, param_count, result ? c_abi_type(f, result) : nullptr);
}

// The bytes a piece of IR type `type` holds.
static s64 thunk_test_piece_bytes(Ir_Type type) {
    switch (type) {
    case IR_I8: return 1;
    case IR_I16: return 2;
    case IR_I32:
    case IR_F32: return 4;
    default: return 8;
    }
}

// Adds an aggregate argument, `size` bytes at `bytes`, as `part` says, as
// lowering's code does: its pieces, each loaded from its offset, a
// piece_stride apart, with the bytes past the value 0 (so each piece is
// canonical: on Windows the one piece is the value's size), and marked as
// one block when C takes them as one; a ptr byval of its size; or a ptr to
// it, by reference.
static void thunk_test_add_aggregate(Thunk_Test_Args *args, C_Part part, const void *bytes, s64 size) {
    switch (part.pass) {
    case C_PASS_PIECES: {
        s64 first = args->count;
        for (s32 i = 0; i < part.piece_count; i++) {
            s64 at = (s64)i * part.piece_stride, n = thunk_test_piece_bytes(part.pieces[i]);
            if (n > size - at) n = size - at;
            u64 piece = 0;
            memcpy(&piece, (const u8 *)bytes + at, (size_t)n);
            thunk_test_add(args, part.pieces[i], piece);
        }
        if (part.block && part.piece_count > 1) args->args[first].block = part.piece_count;
        break;
    }
    case C_PASS_MEMORY: thunk_test_add(args, IR_PTR, (u64)(uintptr_t)bytes, IR_EXT_NONE, size); break;
    case C_PASS_REFERENCE: thunk_test_add(args, IR_PTR, (u64)(uintptr_t)bytes); break;
    case C_PASS_SCALAR: RIG_ASSERT(!"not an aggregate's part"); break;
    }
}

TEST(thunk_passes_structs_by_value) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // Structs as the classifier says the host's C passes them, laid out by
    // thunk_place and read by clang-built C: pieces in registers, a copy on
    // the stack (byval, SysV), or a ptr to the caller's copy (Windows). On
    // Windows an 8-byte struct of floats goes in an integer register (the
    // plan's Review Focus 5).
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    const char *const vector2[] = {"Vector2"};
    C_Signature s = thunk_test_signature(f, vector2, 1, nullptr);
    CHECK_STR(c_part_text(&a, s.params[0]), thunk_test_host("pieces i64", "pieces f64", "pieces f32 f32 stride 4 block"));
    Thunk_Test_Vector2 v = {1.5f, -4.0f};
    Thunk_Test_Args args = {};
    thunk_test_add_aggregate(&args, s.params[0], &v, sizeof v);
    CHECK_EQ(thunk_test_call((void *)thunk_test_vector2, &args, IR_F64), f64_bits(-6.5));
    c_signature_free(&s);

    // An integer and a float in one 16-byte struct: rdi and xmm0 on SysV,
    // by reference on Windows, two integer registers on macOS, x0 and x1.
    // -3 + 2*0.25 = -2.5.
    const char *const id[] = {"ID"};
    s = thunk_test_signature(f, id, 1, nullptr);
    CHECK_STR(c_part_text(&a, s.params[0]), thunk_test_host("reference", "pieces i64 f64", "pieces i64 i64 block"));
    Thunk_Test_ID i = {-3, 0.25};
    args = {};
    thunk_test_add_aggregate(&args, s.params[0], &i, sizeof i);
    CHECK_EQ(thunk_test_call((void *)thunk_test_id, &args, IR_F64), f64_bits(-2.5));
    c_signature_free(&s);

    // A Matrix, 64 bytes from a local array: on SysV a copy in 8 stack
    // slots; on Windows and macOS a ptr to it, in rcx or x0. 1*1 + 2*2 +
    // ... + 16*16 = 1496.
    const char *const matrix[] = {"Matrix"};
    s = thunk_test_signature(f, matrix, 1, nullptr);
    CHECK_STR(c_part_text(&a, s.params[0]), thunk_test_host("reference", "memory", "reference"));
    Thunk_Test_Matrix m = {};
    for (int k = 0; k < 16; k++) m.m[k] = (float)(k + 1);
    args = {};
    thunk_test_add_aggregate(&args, s.params[0], &m, sizeof m);
    s64 stack_count = 0;
    CHECK_EQ(thunk_test_call((void *)thunk_test_matrix, &args, IR_F64, &stack_count), f64_bits(1496.0));
    CHECK_EQ(stack_count, thunk_test_host(0, 8, 0));
    c_signature_free(&s);

    // Out of registers (the plan's Review Focus 1). late: after five
    // integers, the S16 needs two integer registers and only r9 is left, so
    // it goes on the stack whole, 2 slots, and the S8 still takes r9. On
    // Windows the S16 is by reference, and the 5th argument on is on the
    // stack, 3 slots. On macOS, with eight integer registers, the S16 takes
    // x5 and x6 and the S8 x7. 1 + 2*2 + 3*3 + 4*4 + 5*5 + 6*6 + 7*7 + 8*8 =
    // 204.
    const char *const late[] = {"s64", "s64", "s64", "s64", "s64", "S16", "S8"};
    s = thunk_test_signature(f, late, 7, nullptr);
    CHECK_STR(c_part_text(&a, s.params[5]), thunk_test_host("reference", "memory", "pieces i64 i64 block"));
    CHECK_STR(c_part_text(&a, s.params[6]), thunk_test_host("pieces i64", "pieces i64", "pieces i64 block"));
    Thunk_Test_S16 s16 = {6, 7};
    Thunk_Test_S8 s8 = {8};
    args = {};
    for (s64 k = 1; k <= 5; k++) thunk_test_add(&args, IR_I64, (u64)k);
    thunk_test_add_aggregate(&args, s.params[5], &s16, sizeof s16);
    thunk_test_add_aggregate(&args, s.params[6], &s8, sizeof s8);
    CHECK_EQ(thunk_test_call((void *)thunk_test_late, &args, IR_I64, &stack_count), 204);
    CHECK_EQ(stack_count, thunk_test_host(3, 2, 0));
    c_signature_free(&s);

    // mixed: seven doubles in xmm0 to xmm6 and an integer in rdi; the first
    // DI takes xmm7 and rsi, and the second, with no SSE register left, goes
    // on the stack, 2 slots. On Windows both are by reference, and the 5th
    // argument on is on the stack, 6 slots. On macOS a DI isn't all floats,
    // so each takes two integer registers, x1 and x2, then x3 and x4, and
    // nothing goes on the stack. 1 + 2*2 + ... + 7*7 = 140, 8*8
    // = 64, 9*0.5 + 10*10 = 104.5, 11*0.25 + 12*20 = 242.75: 551.25.
    const char *const mixed[] = {"float64", "float64", "float64", "float64", "float64",
                                 "float64", "float64", "s64",     "DI",      "DI"};
    s = thunk_test_signature(f, mixed, 10, nullptr);
    CHECK_STR(c_part_text(&a, s.params[8]), thunk_test_host("reference", "pieces f64 i64", "pieces i64 i64 block"));
    CHECK_STR(c_part_text(&a, s.params[9]), thunk_test_host("reference", "memory", "pieces i64 i64 block"));
    Thunk_Test_DI x = {0.5, 10}, y = {0.25, 20};
    args = {};
    for (s64 k = 1; k <= 7; k++) thunk_test_add(&args, IR_F64, f64_bits((f64)k));
    thunk_test_add(&args, IR_I64, 8);
    thunk_test_add_aggregate(&args, s.params[8], &x, sizeof x);
    thunk_test_add_aggregate(&args, s.params[9], &y, sizeof y);
    CHECK_EQ(thunk_test_call((void *)thunk_test_mixed_structs, &args, IR_F64, &stack_count), f64_bits(551.25));
    CHECK_EQ(stack_count, thunk_test_host(6, 2, 0));
    c_signature_free(&s);

    // Among other stack arguments: a byval struct's slots go where it comes
    // in order, after the scalars before it and before those after it.
    // around_matrix: six integers in registers, then g, the Matrix's 8
    // slots and h on the stack, 10 slots on SysV. On Windows the Matrix is
    // by reference, and the 5th argument on is on the stack, 5 slots. On
    // macOS the Matrix is by reference, its ptr in x7, and h alone on the
    // stack. 1 + 2*2 + ... + 7*7 = 140, 8*1 + 9*2 + ... + 23*16 = 2448,
    // 24*24 = 576: 3164.
    const char *const around_matrix[] = {"s64", "s64", "s64", "s64", "s64", "s64", "s64", "Matrix", "s64"};
    s = thunk_test_signature(f, around_matrix, 9, nullptr);
    CHECK_STR(c_part_text(&a, s.params[7]), thunk_test_host("reference", "memory", "reference"));
    args = {};
    for (s64 k = 1; k <= 7; k++) thunk_test_add(&args, IR_I64, (u64)k);
    thunk_test_add_aggregate(&args, s.params[7], &m, sizeof m);
    thunk_test_add(&args, IR_I64, 24);
    CHECK_EQ(thunk_test_call((void *)thunk_test_around_matrix, &args, IR_F64, &stack_count), f64_bits(3164.0));
    CHECK_EQ(stack_count, thunk_test_host(5, 10, 1));
    c_signature_free(&s);

    // A byval struct whose size isn't a multiple of 8, between stack
    // scalars. around_vector3: eight doubles in xmm0 to xmm7, so the
    // Vector3's two SSE pieces don't fit and it goes on the stack whole,
    // between e and g: 12 bytes in 2 slots, the second holding only z, its
    // upper 4 bytes 0 though the 4 bytes after the struct aren't (thunk.h).
    // 4 slots on SysV; on Windows the Vector3 is by reference, 7 slots. On
    // macOS the Vector3 is a block of three floats, with no float register
    // left: 12 bytes at 8, after e, and g at 24, 8-aligned, 4 words.
    // 1 + 2*2 + ... + 8*8 = 204, 9*9 = 81, 10*10 + 11*11 + 12*12 = 365,
    // 13*13 = 169: 819.
    const char *const around_vector3[] = {"float64", "float64", "float64", "float64", "float64", "float64",
                                          "float64", "float64", "float64", "Vector3", "float64"};
    s = thunk_test_signature(f, around_vector3, 11, nullptr);
    CHECK_STR(c_part_text(&a, s.params[9]), thunk_test_host("reference", "memory", "pieces f32 f32 f32 stride 4 block"));
    struct {
        Thunk_Test_Vector3 v;
        u32 after;
    } padded = {{10.0f, 11.0f, 12.0f}, 0xFFFFFFFF};
    args = {};
    for (s64 k = 1; k <= 9; k++) thunk_test_add(&args, IR_F64, f64_bits((f64)k));
    thunk_test_add_aggregate(&args, s.params[9], &padded.v, sizeof padded.v);
    thunk_test_add(&args, IR_F64, f64_bits(13.0));
    Thunk_Call call = {};
    call.target = (void *)thunk_test_around_vector3;
    Array<u64> stack = {};
    thunk_place(&call, args.args, args.count, &stack);
    CHECK_EQ((s64)call.stack_count, thunk_test_host(7, 4, 4));
#ifndef _WIN32
    if (call.stack_count == 4) CHECK_EQ(call.stack[2], (u64)interp_f32_bits(12.0f));
#endif
#ifdef __APPLE__
    if (call.stack_count == 4) {
        CHECK_EQ(call.stack[0], f64_bits(9.0));
        CHECK_EQ(call.stack[1], (u64)interp_f32_bits(10.0f) | (u64)interp_f32_bits(11.0f) << 32);
        CHECK_EQ(call.stack[3], f64_bits(13.0));
    }
#endif
    rig_thunk_call(&call);
    array_free(&stack);
    CHECK_EQ(thunk_test_result(&call, IR_F64), f64_bits(819.0));
    c_signature_free(&s);
    arena_free(&a);
}

// `function`, one of the thunk_test_make_ functions, called through the
// thunk with n, returning C_ABI_TYPES' `type` as the host's C does
// (c_signature): its pieces, from the registers thunk_results reads,
// stored at offsets 0 and 8 of *out, size bytes in all; or, for one
// returned in memory, its bytes written to *out by the function itself,
// through the hidden pointer, the first argument. Checks that it crosses
// as `part` says ("pieces i64 f64", or "sret").
static void thunk_test_make(Arena *a, Ast_File *f, void *function, const char *type, s64 n, void *out, s64 size,
                            const char *part) {
    C_Signature s = thunk_test_signature(f, nullptr, 0, type);
    CHECK_STR(s.sret ? "sret" : string_cstr(a, c_part_text(a, s.result)), part);
    Thunk_Test_Args args = {};
    if (s.sret) {
        thunk_test_add(&args, IR_PTR, (u64)(uintptr_t)out);
        args.args[0].sret = true;
    }
    thunk_test_add(&args, IR_I64, (u64)n);
    Ir_Param results[THUNK_MAX_RESULTS] = {};
    s32 count = s.sret ? 0 : s.result.piece_count;
    for (s32 i = 0; i < count; i++) results[i] = {s.result.pieces[i], IR_EXT_NONE, 0};
    u64 pieces[THUNK_MAX_RESULTS] = {};
    thunk_test_call_results(function, &args, results, count, pieces);
    // The pieces a piece_stride apart, as lowering stores them.
    for (s32 i = 0; i < count; i++) {
        s64 at = (s64)i * s.result.piece_stride, n_bytes = thunk_test_piece_bytes(s.result.pieces[i]);
        if (n_bytes > size - at) n_bytes = size - at;
        memcpy((u8 *)out + at, &pieces[i], (size_t)n_bytes);
    }
    c_signature_free(&s);
}

TEST(thunk_returns_two_registers) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // A struct's pieces come back in registers, and both are read: on SysV
    // an integer and a float in rax and xmm0, whichever comes first, two
    // integers in rax and rdx, two doubles in xmm0 and xmm1. On Windows an
    // 8-byte struct comes back in rax, and a 16-byte one through the
    // hidden pointer, which goes in rcx, before n. On macOS one of 16 bytes
    // or fewer comes back in x0 and x1, but an HFA's doubles in v0 and v1.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    Thunk_Test_ID id = {};
    thunk_test_make(&a, f, (void *)thunk_test_make_id, "ID", -7, &id, sizeof id,
                    thunk_test_host("sret", "pieces i64 f64", "pieces i64 i64 block"));
    CHECK_EQ(id.i, -7);
    CHECK(id.d == -6.5);
    Thunk_Test_DI di = {};
    thunk_test_make(&a, f, (void *)thunk_test_make_di, "DI", 9, &di, sizeof di,
                    thunk_test_host("sret", "pieces f64 i64", "pieces i64 i64 block"));
    CHECK(di.d == 9.5);
    CHECK_EQ(di.i, 9);
    Thunk_Test_S16 s16 = {};
    thunk_test_make(&a, f, (void *)thunk_test_make_s16, "S16", 0x123456789, &s16, sizeof s16,
                    thunk_test_host("sret", "pieces i64 i64", "pieces i64 i64 block"));
    CHECK_EQ(s16.a, 0x123456789);
    CHECK_EQ(s16.b, -0x123456789);
    Thunk_Test_D2 d2 = {};
    thunk_test_make(&a, f, (void *)thunk_test_make_d2, "D2", 3, &d2, sizeof d2,
                    thunk_test_host("sret", "pieces f64 f64", "pieces f64 f64 block"));
    CHECK(d2.a == 3.25);
    CHECK(d2.b == 3.5);
    Thunk_Test_S8 s8 = {};
    thunk_test_make(&a, f, (void *)thunk_test_make_s8, "S8", -42, &s8, sizeof s8,
                    thunk_test_host("pieces i64", "pieces i64", "pieces i64 block"));
    CHECK_EQ(s8.a, -42);
    arena_free(&a);
}

TEST(thunk_passes_a_block_that_does_not_fit) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // Six doubles, then a Rectangle: on macOS an HFA of four floats, a
    // block wanting four v registers with two left. It goes on the stack
    // whole (16 bytes at 0), and the last double after it too (8 bytes at
    // 16), not in v6: once a block doesn't fit, no later float takes a
    // register. Windows: the fifth argument on goes on the stack, the
    // Rectangle as a ptr (4 words); SysV: the Rectangle's two eightbytes in
    // xmm6 and xmm7, the last double on the stack (1 word).
    // 1+2+3+4+5+6 + 10*(1+2+3+4) + 100*0.5 = 171.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    const char *const names[] = {"float64", "float64", "float64", "float64",
                                 "float64", "float64", "Rectangle", "float64"};
    C_Signature s = thunk_test_signature(f, names, 8, nullptr);
    CHECK_STR(c_part_text(&a, s.params[6]),
              thunk_test_host("reference", "pieces f64 f64", "pieces f32 f32 f32 f32 stride 4 block"));
    Thunk_Test_Rectangle r = {1.0f, 2.0f, 3.0f, 4.0f};
    Thunk_Test_Args args = {};
    for (s64 k = 1; k <= 6; k++) thunk_test_add(&args, IR_F64, f64_bits((f64)k));
    thunk_test_add_aggregate(&args, s.params[6], &r, sizeof r);
    thunk_test_add(&args, IR_F64, f64_bits(0.5));
    s64 stack_count = 0;
    CHECK_EQ(thunk_test_call((void *)thunk_test_rectangle_late, &args, IR_F64, &stack_count), f64_bits(171.0));
    CHECK_EQ(stack_count, thunk_test_host(4, 1, 3));
    c_signature_free(&s);
    arena_free(&a);
}

TEST(thunk_passes_an_integer_block_that_does_not_fit) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // Seven s64s 1..7, then an S16 {8, 9} (on macOS two i64s as one block,
    // with one x register left), then the s64 10. On macOS the S16 goes on
    // the stack whole (16 bytes at 0), and 10 after it too (at 16): 3
    // words, x7 unused. SysV: g is the seventh integer, on the stack
    // already, then the S16 (2 words) and h (4 words in all); Windows: the
    // fifth argument on goes on the stack, the S16 as a ptr (5 words).
    // 1 + 2*2 + ... + 7*7 = 140, 8*8 + 9*9 = 145, 10*10 = 100: 385.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    const char *const names[] = {"s64", "s64", "s64", "s64", "s64", "s64", "s64", "S16", "s64"};
    C_Signature s = thunk_test_signature(f, names, 9, nullptr);
    CHECK_STR(c_part_text(&a, s.params[7]), thunk_test_host("reference", "memory", "pieces i64 i64 block"));
    Thunk_Test_S16 s16 = {8, 9};
    Thunk_Test_Args args = {};
    for (s64 k = 1; k <= 7; k++) thunk_test_add(&args, IR_I64, (u64)k);
    thunk_test_add_aggregate(&args, s.params[7], &s16, sizeof s16);
    thunk_test_add(&args, IR_I64, 10);
    s64 stack_count = 0;
    CHECK_EQ((s64)thunk_test_call((void *)thunk_test_s16_late, &args, IR_I64, &stack_count), 385);
    CHECK_EQ(stack_count, thunk_test_host(5, 4, 3));
    c_signature_free(&s);
    arena_free(&a);
}

TEST(thunk_returns_an_hfa_of_four) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // An HFA of four comes back in v0 to v3 on macOS: a Rectangle's four
    // floats, a D4's four doubles. On SysV the Rectangle is two eightbytes
    // of floats, xmm0 and xmm1, and the D4, 32 bytes, comes back through the
    // hidden pointer, as both do on Windows.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    Thunk_Test_Rectangle r = {};
    thunk_test_make(&a, f, (void *)thunk_test_make_rectangle, "Rectangle", 1, &r, sizeof r,
                    thunk_test_host("sret", "pieces f64 f64", "pieces f32 f32 f32 f32 stride 4 block"));
    CHECK(r.x == 1.0f);
    CHECK(r.y == 2.0f);
    CHECK(r.width == 3.0f);
    CHECK(r.height == 4.0f);
    Thunk_Test_D4 d4 = {};
    thunk_test_make(&a, f, (void *)thunk_test_make_d4, "D4", 1, &d4, sizeof d4,
                    thunk_test_host("sret", "sret", "pieces f64 f64 f64 f64 block"));
    CHECK(d4.a == 1.5);
    CHECK(d4.b == 2.5);
    CHECK(d4.c == 3.5);
    CHECK(d4.d == 4.5);
    arena_free(&a);
}

TEST(thunk_returns_through_the_sret_pointer) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // An S32 (32 bytes) comes back through the pointer the call passes on
    // every host: in x8 on macOS, rdi on SysV, rcx on Windows. On macOS
    // the pointer takes no argument register, so n still takes x0.
    Arena a = arena_make();
    Ast_File *f = nullptr;
    check_c_abi_types(&a, &f);
    Thunk_Test_S32 big = {};
    thunk_test_make(&a, f, (void *)thunk_test_make_s32, "S32", 1, &big, sizeof big, "sret");
    CHECK_EQ(big.a, 1);
    CHECK_EQ(big.b, 2);
    CHECK_EQ(big.c, 3);
    CHECK_EQ(big.d, 4);
    arena_free(&a);
}

// C functions with fixed parameters past every register, for
// thunk_passes_fixed_parameters_past_the_registers: 7 integers and 9
// doubles, which fill SysV's 6 integer and 8 xmm registers with one of each
// left over, then an s8, an s16 and an f32, on the stack on both hosts.
// thunk_test_past_the_registers takes them as C declares them and keeps
// what it got in thunk_test_seen. thunk_test_past_the_registers_whole reads
// the last three as whole 8-byte stack slots instead, to show how the thunk
// widened them: clang-built SysV code may load a signext parameter's slot
// at 32 bits, as it may use its register.
struct Thunk_Test_Seen {
    u64 ints[7];
    double doubles[9];
    int narrow[2];  // the s8 and the s16, widened by C to int
    float single;
    u64 slots[3];  // the last three stack slots, whole
};

static Thunk_Test_Seen thunk_test_seen;

static float thunk_test_past_the_registers(u64 i0, u64 i1, u64 i2, u64 i3, u64 i4, u64 i5, u64 i6, double d0,
                                           double d1, double d2, double d3, double d4, double d5, double d6,
                                           double d7, double d8, signed char c, short s, float f) {
    u64 ints[7] = {i0, i1, i2, i3, i4, i5, i6};
    double doubles[9] = {d0, d1, d2, d3, d4, d5, d6, d7, d8};
    memcpy(thunk_test_seen.ints, ints, sizeof ints);
    memcpy(thunk_test_seen.doubles, doubles, sizeof doubles);
    thunk_test_seen.narrow[0] = c;
    thunk_test_seen.narrow[1] = s;
    thunk_test_seen.single = f;
    return f * 2.0f;
}

#ifndef __APPLE__
static void thunk_test_past_the_registers_whole(u64, u64, u64, u64, u64, u64, u64, double, double, double, double,
                                                double, double, double, double, double, u64 c, u64 s, u64 f) {
    thunk_test_seen.slots[0] = c;
    thunk_test_seen.slots[1] = s;
    thunk_test_seen.slots[2] = f;
}
#endif

static s64 thunk_test_nine(s64 a, s64 b, s64 c, s64 d, s64 e, s64 f, s64 g, s64 h, s64 i) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i;
}

TEST(thunk_passes_fixed_parameters_past_the_registers) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // A fixed-parameter (not variadic) callee reads each stack argument as
    // its own type: SysV's 7th integer and 9th double, and the s8, s16 and
    // f32 after them. Windows: 15 on the stack, every one past the 4th;
    // SysV: those 5. macOS has eight integer registers, so the s8 takes x7;
    // the 9th double, the s16 and the f32 go on the stack, each at its own
    // size's alignment: 8 bytes at 0, 2 at 8, 4 at 12, 2 words.
    Thunk_Test_Args args = {};
    for (s64 i = 0; i < 7; i++) thunk_test_add(&args, IR_I64, 0x1000000000000000 + (u64)i);
    for (s64 i = 0; i < 9; i++) thunk_test_add(&args, IR_F64, f64_bits(0.5 + (f64)i));
    thunk_test_add(&args, IR_I8, 0xFB, IR_EXT_SIGN);
    thunk_test_add(&args, IR_I16, 0x8001, IR_EXT_SIGN);
    thunk_test_add(&args, IR_F32, interp_f32_bits(-2.5f));
    thunk_test_seen = {};
    s64 stack_count = 0;
    CHECK_EQ(thunk_test_call((void *)thunk_test_past_the_registers, &args, IR_F32, &stack_count),
             interp_f32_bits(-5.0f));
    CHECK_EQ(stack_count, thunk_test_host(15, 5, 2));
    for (s64 i = 0; i < 7; i++) CHECK_EQ(thunk_test_seen.ints[i], 0x1000000000000000 + (u64)i);
    for (s64 i = 0; i < 9; i++) CHECK(thunk_test_seen.doubles[i] == 0.5 + (f64)i);
    CHECK_EQ(thunk_test_seen.narrow[0], -5);
    CHECK_EQ(thunk_test_seen.narrow[1], -32767);
    CHECK(thunk_test_seen.single == -2.5f);

#ifdef __APPLE__
    // The stack's two words as the thunk laid them out: the double, then
    // the s16's 2 bytes, 2 of padding, 0, and the f32's 4.
    Thunk_Call call = {};
    Array<u64> stack = {};
    thunk_place(&call, args.args, args.count, &stack);
    CHECK_EQ(call.stack_count, 2);
    if (call.stack_count == 2) {
        CHECK_EQ(call.stack[0], f64_bits(8.5));
        CHECK_EQ(call.stack[1], 0x8001 | (u64)interp_f32_bits(-2.5f) << 32);
    }
    array_free(&stack);
#else
    // The same slots read whole: on SysV the s8 and the s16 sign-extended
    // to all 64 bits, like a register argument; on Windows as they are,
    // canonical. The f32 is its canonical bits, nothing above them.
    thunk_test_call((void *)thunk_test_past_the_registers_whole, &args, IR_VOID);
    CHECK_EQ(thunk_test_seen.slots[0], THUNK_TEST_S8_WIDENED);
    CHECK_EQ(thunk_test_seen.slots[1], THUNK_TEST_S16_WIDENED);
    CHECK_EQ(thunk_test_seen.slots[2], interp_f32_bits(-2.5f));
#endif

    // Nine s64s: on macOS the ninth alone is on the stack, one word, which
    // the thunk pads to two so the stack stays 16-aligned at the call.
    // 1*1 + 2*2 + ... + 9*9 = 285.
    args = {};
    for (s64 n = 1; n <= 9; n++) thunk_test_add(&args, IR_I64, (u64)n);
    CHECK_EQ((s64)thunk_test_call((void *)thunk_test_nine, &args, IR_I64, &stack_count), 285);
    CHECK_EQ(stack_count, thunk_test_host(5, 3, 1));
}

// s64 a..h, then s8, s16, s32 and s8: the four past x7 on macOS.
static s64 thunk_test_narrow_stack(s64 a, s64 b, s64 c, s64 d, s64 e, s64 f, s64 g, s64 h, s8 i, s16 j, s32 k,
                                   s8 l) {
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k + 12 * l;
}

TEST(thunk_packs_narrow_stack_arguments) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // Past the integer registers, macOS packs an s8, an s16 and an s32 at
    // their natural alignment (1 at 0, 2 at 2, 4 at 4, 1 at 8: 2 words);
    // SysV and Windows give each a slot (6 and 8).
    Thunk_Test_Args args = {};
    for (s64 n = 1; n <= 8; n++) thunk_test_add(&args, IR_I64, (u64)n);
    thunk_test_add(&args, IR_I8, (u64)(u8)-3, IR_EXT_SIGN);
    thunk_test_add(&args, IR_I16, (u64)(u16)-300, IR_EXT_SIGN);
    thunk_test_add(&args, IR_I32, (u64)(u32)-70000, IR_EXT_SIGN);
    thunk_test_add(&args, IR_I8, 5);
    s64 stack_count = 0;
    CHECK_EQ((s64)thunk_test_call((void *)thunk_test_narrow_stack, &args, IR_I64, &stack_count),
             204 - 27 - 3000 - 770000 + 60);
    CHECK_EQ(stack_count, thunk_test_host(8, 6, 2));
}

// count u64s, each weighed by its place, so one out of order changes the
// sum: the first once, the second twice, and so on.
static u64 thunk_test_sum(int count, ...) {
    va_list list;
    va_start(list, count);
    u64 sum = 0;
    for (int i = 0; i < count; i++) sum += (u64)(i + 1) * va_arg(list, u64);
    va_end(list);
    return sum;
}

// thunk_pushes_its_stack_arguments_in_order's call: thunk_test_sum with its
// count and 4096 values, about 32 KB of them on the stack. Its arguments
// are too many for a test's stack, so they live here.
static const s64 THUNK_TEST_MANY_ARGS = 4097;

struct Thunk_Test_Many {
    Thunk_Argument args[THUNK_TEST_MANY_ARGS];
    u64 sum;
};

static Thunk_Test_Many thunk_test_many;

// os_run_on_stack's function: the call, on a stack of its own.
static void thunk_test_call_many(void *data) {
    Thunk_Test_Many *many = (Thunk_Test_Many *)data;
    Thunk_Call call = {};
    call.target = (void *)thunk_test_sum;
    Array<u64> stack = {};
    thunk_place(&call, many->args, THUNK_TEST_MANY_ARGS, &stack);
    rig_thunk_call(&call);
    array_free(&stack);
    many->sum = thunk_test_result(&call, IR_I64);
}

TEST(thunk_pushes_its_stack_arguments_in_order) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // A new thread's stack on Windows has only its top pages committed, with
    // a guard page below them: touching the guard page commits it and puts
    // the guard on the page below, but a write further down, past it, is an
    // access violation. So the thunk pushes its stack arguments one at a
    // time, from the stack's top down, and 32 KB of them, eight pages, run
    // on a fresh RIG_STACK_SIZE thread. (On Linux the whole stack is mapped
    // from the start, and the test simply passes.)
    thunk_test_many.args[0] = {};
    thunk_test_many.args[0].type = IR_I32;
    thunk_test_many.args[0].ext = IR_EXT_SIGN;
    thunk_test_many.args[0].value = THUNK_TEST_MANY_ARGS - 1;
    u64 expected = 0;
    for (s64 i = 1; i < THUNK_TEST_MANY_ARGS; i++) {
        Thunk_Argument *arg = &thunk_test_many.args[i];
        *arg = {};
        arg->type = IR_I64;
        arg->value = 0x100000000 + (u64)i;
        arg->variadic = true;
        expected += (u64)i * arg->value;
    }
    thunk_test_many.sum = 0;
    CHECK(os_run_on_stack(RIG_STACK_SIZE, thunk_test_call_many, &thunk_test_many));
    CHECK_EQ(thunk_test_many.sum, expected);
}

// The most frames a trace keeps, CaptureStackBackTrace's or backtrace's:
// 62, CaptureStackBackTrace's limit (FramesToSkip + FramesToCapture under
// 63 on older Windows), and far more than the stack holds here (the test,
// the harness and the C runtime's start), as
// thunk_unwinds_through_the_thunk compares whole traces and neither may be
// cut short.
static const s64 THUNK_TEST_MAX_FRAMES = 62;

// The return addresses on the stack when thunk_test_trace runs, from its
// own outwards, as the host's unwinder finds them: from Windows' unwind
// information (.pdata and .xdata) or Linux's (.eh_frame).
struct Thunk_Test_Trace {
    void *frames[THUNK_TEST_MAX_FRAMES];
    s64 count;
};

static void thunk_test_trace(Thunk_Test_Trace *trace) {
#ifdef _WIN32
    trace->count = CaptureStackBackTrace(0, (DWORD)THUNK_TEST_MAX_FRAMES, trace->frames, nullptr);
#else
    trace->count = backtrace(trace->frames, (int)THUNK_TEST_MAX_FRAMES);
#endif
}

TEST(thunk_unwinds_through_the_thunk) {
    THUNK_TEST_NEEDS_THE_THUNK();
    // The thunk's unwind information lets an unwinder step from the C
    // function, through the thunk, to its caller. The same function traced
    // from here directly and through the thunk sees the same frames, with
    // one more, the thunk's, between it and this test: the frames past this
    // test's (the harness's) are the same addresses in both. (The direct
    // call goes through a volatile pointer, so it isn't inlined.)
    void (*volatile trace_function)(Thunk_Test_Trace *) = thunk_test_trace;
    Thunk_Test_Trace direct = {};
    trace_function(&direct);

    Thunk_Test_Trace through = {};
    Thunk_Test_Args args = {};
    thunk_test_add(&args, IR_PTR, (u64)(uintptr_t)&through);
    Thunk_Call call = {};
    call.target = (void *)thunk_test_trace;
    Array<u64> stack = {};
    thunk_place(&call, args.args, args.count, &stack);
    rig_thunk_call(&call);
    array_free(&stack);

    // [0] thunk_test_trace, [1] this test, [2..] the harness; through the
    // thunk, [1] is the thunk and the rest one further on.
    CHECK(direct.count >= 3);
    CHECK_EQ(through.count, direct.count + 1);
    if (through.count == direct.count + 1) {
        for (s64 i = 2; i < direct.count; i++) CHECK(through.frames[i + 1] == direct.frames[i]);
    }
}

// The two tests of the thunks' registers below are written for each
// processor's own: x86-64's, then macOS arm64's; on another host they skip.
#if defined(__x86_64__)

// The thunk's caller's registers, as the caller had them at the call or as
// an unwinder recovers them from inside the callee: the thunk's caller's
// rbx and rbp, which the thunk saved, and its stack pointer and return
// address, which the thunk's frame gives.
struct Thunk_Test_Registers {
    u64 rbx, rbp, rsp, rip;
};

// The value thunk_unwinds_the_callers_registers gives rbx for the call: one
// of its own, so rbx and rbp can't hold the same.
static const u64 THUNK_TEST_RBX = 0x0123456789ABCDEF;

#ifdef _WIN32

// Called through the thunk: the thunk's caller's registers, unwound from
// here with Windows' unwind information, a step out of this function and a
// step out of the thunk. They stay 0 if a function has none.
static void thunk_test_unwind(Thunk_Test_Registers *out) {
    CONTEXT context;
    RtlCaptureContext(&context);
    for (s64 i = 0; i < 2; i++) {
        DWORD64 image_base = 0;
        RUNTIME_FUNCTION *function = RtlLookupFunctionEntry(context.Rip, &image_base, nullptr);
        if (!function) return;
        void *handler_data = nullptr;
        DWORD64 establisher_frame = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, context.Rip, function, &context, &handler_data,
                         &establisher_frame, nullptr);
    }
    out->rbx = context.Rbx;
    out->rbp = context.Rbp;
    out->rsp = context.Rsp;
    out->rip = context.Rip;
}

#else

// thunk_test_unwind's walk through the frames.
struct Thunk_Test_Unwind {
    Thunk_Test_Registers *out;
    bool past_the_thunk;  // the thunk's frame is behind: this one is its caller's
};

// _Unwind_Backtrace's callback, once for each frame from the innermost out:
// past the thunk's frame, its caller's registers, in DWARF's numbering (3
// is rbx, 6 rbp). _Unwind_GetCFA gives a frame's stack pointer, which for
// the caller is the thunk's frame address.
static _Unwind_Reason_Code thunk_test_unwind_frame(_Unwind_Context *context, void *data) {
    Thunk_Test_Unwind *unwind = (Thunk_Test_Unwind *)data;
    if (unwind->past_the_thunk) {
        unwind->out->rbx = _Unwind_GetGR(context, 3);
        unwind->out->rbp = _Unwind_GetGR(context, 6);
        unwind->out->rsp = _Unwind_GetCFA(context);
        unwind->out->rip = _Unwind_GetIP(context);
        return _URC_END_OF_STACK;  // done: stop the walk
    }
    if (_Unwind_FindEnclosingFunction((void *)_Unwind_GetIP(context)) == (void *)rig_thunk_call) {
        unwind->past_the_thunk = true;
    }
    return _URC_NO_REASON;
}

// Called through the thunk: the thunk's caller's registers, unwound from
// here with Linux's unwind information. They stay 0 if the walk doesn't
// reach the thunk's caller.
static void thunk_test_unwind(Thunk_Test_Registers *out) {
    Thunk_Test_Unwind unwind = {out, false};
    _Unwind_Backtrace(thunk_test_unwind_frame, &unwind);
}

#endif

TEST(thunk_unwinds_the_callers_registers) {
    // The thunk's unwind information says where it saved rbx and rbp, so an
    // unwinder stepping out of it recovers the caller's, not each other's,
    // with the caller's stack pointer and return address: a debugger shows
    // them, and an exception unwinding through the thunk restores them.
    // thunk_unwinds_through_the_thunk's return addresses would come out
    // right with the two saves swapped.
    //
    // The call is made from assembly, so the registers noted are the ones
    // at the call itself, with no code of the compiler's in between. rbx
    // gets THUNK_TEST_RBX for it, and the Thunk_Call goes in rcx and rdi,
    // the first argument's register on each host. After the call the asm
    // copies rbx, rbp and rsp to rax, rdx and rcx, the after_call outputs:
    // the thunk's own epilogue must have restored them, whether or not the
    // compiler's code around it would notice. The asm statement names every
    // other register a call may change on either host as clobbered, and rbx,
    // so the compiler keeps nothing in them across it (and saves this test's
    // caller's rbx itself). (after_call's three outputs are registers, not
    // memory, as at -O0 clang takes a register for each memory operand's
    // address, and the clobbers leave too few for six.) The other
    // callee-saved registers are thunk_keeps_the_callers_registers'.
    Thunk_Test_Registers unwound = {}, at_call = {}, after_call = {};
    Thunk_Test_Args args = {};
    thunk_test_add(&args, IR_PTR, (u64)(uintptr_t)&unwound);
    Thunk_Call call = {};
    call.target = (void *)thunk_test_unwind;
    Array<u64> stack = {};
    thunk_place(&call, args.args, args.count, &stack);
    asm volatile("movabsq %6, %%rbx\n\t"
                 "movq %%rbp, %0\n\t"
                 "movq %%rsp, %1\n\t"
                 "leaq 1f(%%rip), %%rax\n\t"  // the return address: the label after the call
                 "movq %%rax, %2\n\t"
                 "movq %7, %%rcx\n\t"
                 "movq %7, %%rdi\n\t"
                 "callq rig_thunk_call\n"
                 "1:\n\t"
                 "movq %%rbx, %3\n\t"
                 "movq %%rbp, %4\n\t"
                 "movq %%rsp, %5"
                 : "=m"(at_call.rbp), "=m"(at_call.rsp), "=m"(at_call.rip), "=&a"(after_call.rbx),
                   "=&d"(after_call.rbp), "=&c"(after_call.rsp)
                 : "i"(THUNK_TEST_RBX), "r"(&call)
                 : "rbx", "rsi", "rdi", "r8", "r9", "r10", "r11", "xmm0", "xmm1", "xmm2",
                   "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13",
                   "xmm14", "xmm15", "memory", "cc");
    array_free(&stack);

    CHECK_EQ(unwound.rbx, THUNK_TEST_RBX);
    CHECK_EQ(unwound.rbp, at_call.rbp);
    CHECK_EQ(unwound.rsp, at_call.rsp);
    CHECK_EQ(unwound.rip, at_call.rip);
    CHECK_EQ(after_call.rbx, THUNK_TEST_RBX);
    CHECK_EQ(after_call.rbp, at_call.rbp);
    CHECK_EQ(after_call.rsp, at_call.rsp);
}

// The callee-saved registers besides rbx and rbp, which the thunk must leave
// alone: r12 to r15 on both hosts, and rsi, rdi and xmm6 on Windows (xmm6
// standing for xmm6 to xmm15).
#ifdef _WIN32
static const s64 THUNK_TEST_KEPT = 7;
#else
static const s64 THUNK_TEST_KEPT = 4;
#endif

TEST(thunk_keeps_the_callers_registers) {
    // The thunk saves rbx and rbp (thunk_unwinds_the_callers_registers) and
    // must not touch the other callee-saved registers: the interpreter's
    // optimised code may keep its state in them across the call. The asm
    // loads a value of its own into each from kept[], calls the thunk, and
    // stores each back into kept[]: nothing of the compiler's runs in
    // between. rbx holds kept's address, which the thunk restores, and the
    // Thunk_Call goes in rcx or rdi, the first argument's register. The asm
    // names every register it or a call may change as clobbered, but rax,
    // which holds the Thunk_Call and the call's result.
    u64 kept[THUNK_TEST_KEPT], expected[THUNK_TEST_KEPT];
    for (s64 i = 0; i < THUNK_TEST_KEPT; i++) expected[i] = kept[i] = 0x1111111111111111 * (u64)(i + 1);
    Thunk_Test_Args args = {};
    thunk_test_add(&args, IR_PTR, (u64)(uintptr_t) "hello");
    Thunk_Call call = {};
    call.target = (void *)&strlen;
    Array<u64> stack = {};
    thunk_place(&call, args.args, args.count, &stack);
    Thunk_Call *call_pointer = &call;
    asm volatile("movq 0(%%rbx), %%r12\n\t"
                 "movq 8(%%rbx), %%r13\n\t"
                 "movq 16(%%rbx), %%r14\n\t"
                 "movq 24(%%rbx), %%r15\n\t"
#ifdef _WIN32
                 "movq 32(%%rbx), %%rsi\n\t"
                 "movq 40(%%rbx), %%rdi\n\t"
                 "movq 48(%%rbx), %%xmm6\n\t"
                 "movq %%rax, %%rcx\n\t"
#else
                 "movq %%rax, %%rdi\n\t"
#endif
                 "callq rig_thunk_call\n\t"
                 "movq %%r12, 0(%%rbx)\n\t"
                 "movq %%r13, 8(%%rbx)\n\t"
                 "movq %%r14, 16(%%rbx)\n\t"
#ifdef _WIN32
                 "movq %%r15, 24(%%rbx)\n\t"
                 "movq %%rsi, 32(%%rbx)\n\t"
                 "movq %%rdi, 40(%%rbx)\n\t"
                 "movq %%xmm6, 48(%%rbx)"
#else
                 "movq %%r15, 24(%%rbx)"
#endif
                 : "+a"(call_pointer)
                 : "b"(kept)
                 : "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15", "xmm0", "xmm1",
                   "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7", "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13",
                   "xmm14", "xmm15", "memory", "cc");
    array_free(&stack);

    CHECK_EQ(thunk_test_result(&call, IR_I64), 5);
    for (s64 i = 0; i < THUNK_TEST_KEPT; i++) CHECK_EQ(kept[i], expected[i]);
}

#elif THUNK_ARM64

// The thunk's caller's registers, as the caller had them at the call or as
// an unwinder recovers them from inside the callee: x19, which the thunk
// saved, x29, the frame record's, and its stack pointer and return address,
// which the thunk's frame gives.
struct Thunk_Test_Registers {
    u64 x19, x29, sp, pc;
};

// The value thunk_unwinds_the_callers_registers gives x19 for the call.
static const u64 THUNK_TEST_X19 = 0x0123456789ABCDEF;

// thunk_test_unwind's walk through the frames.
struct Thunk_Test_Unwind {
    Thunk_Test_Registers *out;
    bool past_the_thunk;  // the thunk's frame is behind: this one is its caller's
};

// _Unwind_Backtrace's callback, once for each frame from the innermost out:
// past the thunk's frame, its caller's registers, in DWARF's numbering (19
// is x19, 29 x29). _Unwind_GetCFA gives the caller's stack pointer.
static _Unwind_Reason_Code thunk_test_unwind_frame(_Unwind_Context *context, void *data) {
    Thunk_Test_Unwind *unwind = (Thunk_Test_Unwind *)data;
    if (unwind->past_the_thunk) {
        unwind->out->x19 = _Unwind_GetGR(context, 19);
        unwind->out->x29 = _Unwind_GetGR(context, 29);
        unwind->out->sp = _Unwind_GetCFA(context);
        unwind->out->pc = _Unwind_GetIP(context);
        return _URC_END_OF_STACK;  // done: stop the walk
    }
    if (_Unwind_FindEnclosingFunction((void *)_Unwind_GetIP(context)) == (void *)rig_thunk_call) {
        unwind->past_the_thunk = true;
    }
    return _URC_NO_REASON;
}

// Called through the thunk: the thunk's caller's registers, unwound from
// here with macOS's unwind information. They stay 0 if the walk doesn't
// reach the thunk's caller.
static void thunk_test_unwind(Thunk_Test_Registers *out) {
    Thunk_Test_Unwind unwind = {out, false};
    _Unwind_Backtrace(thunk_test_unwind_frame, &unwind);
}

TEST(thunk_unwinds_the_callers_registers) {
    // The thunk's unwind information says where it saved x19 and the frame
    // record, so an unwinder stepping out of it recovers the caller's, with
    // the caller's stack pointer and return address: a debugger shows
    // them, and an exception unwinding through the thunk restores them.
    //
    // The call is made from assembly, so the registers noted are the ones
    // at the call itself. x19 gets THUNK_TEST_X19 for it, x0 the
    // Thunk_Call, and x21, which the thunk doesn't touch, `noted`: the asm
    // writes x29, sp and the return address there before the call, and
    // x19, x29 and sp after it, which the thunk's epilogue must have
    // restored. The asm names every other register a call may change as
    // clobbered, so the compiler keeps nothing in them across it.
    Thunk_Test_Registers unwound = {};
    u64 noted[6] = {};  // at the call: x29, sp, the return address; after it: x19, x29, sp
    Thunk_Test_Args args = {};
    thunk_test_add(&args, IR_PTR, (u64)(uintptr_t)&unwound);
    Thunk_Call call = {};
    call.target = (void *)thunk_test_unwind;
    Array<u64> stack = {};
    thunk_place(&call, args.args, args.count, &stack);
    register u64 *noted_register asm("x21") = noted;
    register Thunk_Call *call_register asm("x0") = &call;
    register u64 x19 asm("x19") = THUNK_TEST_X19;
    asm volatile("str x29, [x21, #0]\n\t"
                 "mov x9, sp\n\t"
                 "str x9, [x21, #8]\n\t"
                 "adr x9, 1f\n\t"  // the return address: the label after the call
                 "str x9, [x21, #16]\n\t"
                 "bl _rig_thunk_call\n"
                 "1:\n\t"
                 "str x19, [x21, #24]\n\t"
                 "str x29, [x21, #32]\n\t"
                 "mov x9, sp\n\t"
                 "str x9, [x21, #40]"
                 : "+r"(noted_register), "+r"(call_register), "+r"(x19)
                 :
                 : "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
                   "x16", "x17", "x30", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v16", "v17", "v18", "v19",
                   "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31", "memory",
                   "cc");
    array_free(&stack);

    CHECK_EQ(unwound.x19, THUNK_TEST_X19);
    CHECK_EQ(unwound.x29, noted[0]);
    CHECK_EQ(unwound.sp, noted[1]);
    CHECK_EQ(unwound.pc, noted[2]);
    CHECK_EQ(noted[3], THUNK_TEST_X19);
    CHECK_EQ(noted[4], noted[0]);
    CHECK_EQ(noted[5], noted[1]);
}

TEST(thunk_keeps_the_callers_registers) {
    // The thunk saves x19 and x20 and must leave the other callee-saved
    // registers alone, x21 to x28 and d8 to d15: the interpreter's
    // optimised code may keep its state in them across the call. The asm
    // loads a value of its own into each from kept[] (x9 its address, kept
    // on the stack across the call), calls the thunk with the Thunk_Call in
    // x0, and stores each back into kept[]: nothing of the compiler's runs
    // in between.
    u64 kept[18], expected[18];
    for (s64 i = 0; i < 18; i++) expected[i] = kept[i] = 0x1111111111111111 * (u64)(i % 15 + 1);
    Thunk_Test_Args args = {};
    thunk_test_add(&args, IR_PTR, (u64)(uintptr_t) "hello");
    Thunk_Call call = {};
    call.target = (void *)&strlen;
    Array<u64> stack = {};
    thunk_place(&call, args.args, args.count, &stack);
    register u64 *kept_register asm("x9") = kept;
    register Thunk_Call *call_register asm("x0") = &call;
    asm volatile("str x9, [sp, #-16]!\n\t"
                 "ldp x19, x20, [x9, #0]\n\t"
                 "ldp x21, x22, [x9, #16]\n\t"
                 "ldp x23, x24, [x9, #32]\n\t"
                 "ldp x25, x26, [x9, #48]\n\t"
                 "ldp x27, x28, [x9, #64]\n\t"
                 "ldp d8, d9, [x9, #80]\n\t"
                 "ldp d10, d11, [x9, #96]\n\t"
                 "ldp d12, d13, [x9, #112]\n\t"
                 "ldp d14, d15, [x9, #128]\n\t"
                 "bl _rig_thunk_call\n\t"
                 "ldr x9, [sp], #16\n\t"
                 "stp x19, x20, [x9, #0]\n\t"
                 "stp x21, x22, [x9, #16]\n\t"
                 "stp x23, x24, [x9, #32]\n\t"
                 "stp x25, x26, [x9, #48]\n\t"
                 "stp x27, x28, [x9, #64]\n\t"
                 "stp d8, d9, [x9, #80]\n\t"
                 "stp d10, d11, [x9, #96]\n\t"
                 "stp d12, d13, [x9, #112]\n\t"
                 "stp d14, d15, [x9, #128]"
                 : "+r"(kept_register), "+r"(call_register)
                 :
                 : "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8", "x10", "x11", "x12", "x13", "x14", "x15", "x16",
                   "x17", "x19", "x20", "x21", "x22", "x23", "x24", "x25", "x26", "x27", "x28", "x30", "v0", "v1",
                   "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15", "v16",
                   "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30",
                   "v31", "memory", "cc");
    array_free(&stack);

    CHECK_EQ(thunk_test_result(&call, IR_I64), 5);
    for (s64 i = 0; i < 18; i++) CHECK_EQ(kept[i], expected[i]);
}

#else

TEST(thunk_unwinds_the_callers_registers) {
    test_skip("there's no call thunk for this host");
}

TEST(thunk_keeps_the_callers_registers) {
    test_skip("there's no call thunk for this host");
}

#endif

// ---------------------------------------------------------------------------
// Interpreted code calling C: foreign procedures and their values, found by
// name and called through the thunks.

TEST(interp_calls_c) {
    // C's functions, called as a program calls them:
    // - snprintf, given 13 variadic values, at least one of each kind
    //   lowering promotes (an s32, an int, a u8 made an s32, a float32
    //   made a float64, float64s), 4 integers and 9 floats past every
    //   integer and float register of either convention, into a local
    //   buffer, which strlen measures and the global `written` keeps;
    // - malloc's memory, which memset sets and free frees;
    // - float32 arguments and results, a float32 beside an s32, and a
    //   float64 result. copysignf and scalbnf are <math.h>'s, which glibc's
    //   libc exports itself (libm, which every program links too, has them
    //   as well): called here as libc's.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "snprintf :: (buffer: *u8, size: u64, format: *u8, ..) -> s32 #foreign libc;\n"
                                "strlen :: (s: *u8) -> u64 #foreign libc;\n"
                                "malloc :: (size: u64) -> *void #foreign libc;\n"
                                "memset :: (p: *void, c: s32, n: u64) -> *void #foreign libc;\n"
                                "free :: (p: *void) #foreign libc;\n"
                                "copysignf :: (x: float32, y: float32) -> float32 #foreign libc;\n"
                                "scalbnf :: (x: float32, n: s32) -> float32 #foreign libc;\n"
                                "atof :: (s: *u8) -> float64 #foreign libc;\n"
                                "written : [128]u8;\n"
                                "format :: () -> s32, u64 {\n"
                                "    buffer : [128]u8;\n"
                                "    i : s32 = -7;\n"
                                "    big := 1234567890123;\n"
                                "    small : u8 = 200;\n"
                                "    half : float32 = 0.5;\n"
                                "    x := 1.25;\n"
                                "    n := snprintf(buffer.data, 128,\n"
                                "                  \"%d %.2f %lld %.1f %d %.2f %.2f %.2f %.2f %.2f %.2f %.2f %d\",\n"
                                "                  i, x, big, half, small, x * 2.0, x * 3.0, x * 4.0, x * 5.0,\n"
                                "                  x * 6.0, x * 7.0, x * 8.0, i * 2);\n"
                                "    written = buffer;\n"
                                "    return n, strlen(buffer.data);\n"
                                "}\n"
                                "memory :: () -> int {\n"
                                "    p := malloc(64);\n"
                                "    memset(p, 171, 64);\n"
                                "    bytes := cast(*u8) p;\n"
                                "    sum := cast(int) bytes[0] + cast(int) bytes[63];\n"
                                "    free(p);\n"
                                "    return sum;\n"
                                "}\n"
                                "floats :: () -> float32, float32, float64 {\n"
                                "    three : float32 = 3;\n"
                                "    minus_one : float32 = -1;\n"
                                "    return copysignf(three, minus_one), scalbnf(three, 3), atof(\"2.5\");\n"
                                "}\n"
                                "main :: () { }\n");
    static const char *expected = "-7 1.25 1234567890123 0.5 200 2.50 3.75 5.00 6.25 7.50 8.75 10.00 -14";
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "format", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 2);
    if (r.results.count == 2) {
        CHECK_EQ(r.results[0], strlen(expected));
        CHECK_EQ(r.results[1], strlen(expected));
    }
    if (r.ok) CHECK_STR((const char *)interp_global(in, interp_test_global(m, "written")), expected);
    interp_test_free(&r);
    interp_test_run(in, m, "memory", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 171 * 2);
    interp_test_free(&r);
    interp_test_run(in, m, "floats", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 3);
    if (r.results.count == 3) {
        CHECK_EQ(r.results[0], interp_f32_bits(-3.0f));
        CHECK_EQ(r.results[1], interp_f32_bits(24.0f));
        CHECK_EQ(r.results[2], f64_bits(2.5));
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_calls_c_by_its_c_name) {
    // Issue #135: a foreign procedure with a C name of its own is found by
    // that name, called or through its value, beside another declaration of
    // the same C function under its own name, each called as it declares
    // it. One the C library doesn't have fails under the C name, which is
    // what was looked for, its frame the Rig procedure calling it.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "length :: (s: *u8) -> u64 #foreign libc \"strlen\";\n"
                                "strlen :: (s: *u8) -> u32 #foreign libc;\n"
                                "nope :: () #foreign libc \"nope_not_a_function\";\n"
                                "lengths :: () -> u64, u32, u64 {\n"
                                "    f := length;\n"
                                "    return length(\"four\"), strlen(\"three\"), f(\"hello!\");\n"
                                "}\n"
                                "missing :: () {\n"
                                "    nope();\n"
                                "}\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "lengths", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 3);
    if (r.results.count == 3) {
        CHECK_EQ(r.results[0], 4);
        CHECK_EQ(r.results[1], 5);
        CHECK_EQ(r.results[2], 6);
    }
    interp_test_free(&r);
    interp_test_fails_at(in, m, "missing", &a, INTERP_TEST_NOPE, 9, 5);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_calls_c_with_narrow_types) {
    // A C function's narrow result and argument, typed by the foreign
    // procedure's declaration:
    // - atoi declared to return an s8: the result is the low byte of the
    //   int C leaves in eax, as the compiled program reads al, so "511"
    //   (0x1FF) is -1;
    // - abs given an s8: on Linux the caller sign-extends it to 32 bits
    //   (spec 10.4), so -5 reaches abs as an int -5. On Windows the callee
    //   extends it, and abs, which takes an int, doesn't, so its result
    //   isn't checked there.
    // Each is called directly, typed by the foreign procedure, and through
    // a value, typed by the value's procedure type: the call's signature.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "atoi :: (s: *u8) -> s8 #foreign libc;\n"
                                "abs :: (x: s8) -> s32 #foreign libc;\n"
                                "narrow_result :: () -> s8 { return atoi(\"511\"); }\n"
                                "narrow_argument :: () -> s32 {\n"
                                "    x : s8 = -5;\n"
                                "    return abs(x);\n"
                                "}\n"
                                "narrow_result_through_a_value :: () -> s8 {\n"
                                "    g : (s: *u8) -> s8 #c_call = atoi;\n"
                                "    return g(\"511\");\n"
                                "}\n"
                                "narrow_argument_through_a_value :: () -> s32 {\n"
                                "    f : (x: s8) -> s32 #c_call = abs;\n"
                                "    y : s8 = -5;\n"
                                "    return f(y);\n"
                                "}\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "narrow_result"), 0xFF);
    CHECK_EQ(interp_test_value(&a, m, "narrow_result_through_a_value"), 0xFF);
    u64 absolute = interp_test_value(&a, m, "narrow_argument");
    u64 absolute_through_a_value = interp_test_value(&a, m, "narrow_argument_through_a_value");
#ifdef _WIN32
    (void)absolute;
    (void)absolute_through_a_value;
#else
    CHECK_EQ(absolute, 5);
    CHECK_EQ(absolute_through_a_value, 5);
#endif
    arena_free(&a);
}

TEST(interp_calls_a_native_address) {
    // A call through any non-null address outside the Rig procedures'
    // range goes to C, not only one a foreign procedure gave: here
    // thunk_test_widen's, the test's own, as a pointer C returns or a
    // native caller passes in would be. Given the s8 -5 it gives the int
    // -5 on both hosts: on Windows clang-built code widens the argument
    // itself, on SysV the thunk sign-extends it (spec 10.4).
    Arena a = arena_make();
    Ir_Module *m = arena_new<Ir_Module>(&a);
    Ir_Proc *signature = arena_new<Ir_Proc>(&a);
    ir_add_param(signature, IR_I8, IR_EXT_SIGN);
    array_add(&signature->results, {IR_I32, IR_EXT_NONE, 0});
    Ir_Proc *p = new_proc_returning(m, &a, "widen", IR_I32);
    s32 address = ir_add_param(p, IR_PTR, IR_EXT_NONE);
    s32 narrow = ir_add_param(p, IR_I8, IR_EXT_SIGN);
    s32 b = ir_new_block(&a, p);
    Array<s32> call_args = {};
    array_add(&call_args, narrow);
    emit_ret(p, b, ir_emit_call_indirect(p, b, address, signature, call_args)->result);

    Interp *in = interp_new(m);
    Array<u64> args = {};
    array_add(&args, (u64)(uintptr_t)&thunk_test_widen);
    array_add(&args, 0xFB);
    Interp_Result r = {};
    interp_run(in, interp_test_proc(m, "widen"), args, &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 0xFFFFFFFB);
    interp_test_free(&r);
    array_free(&call_args);
    array_free(&args);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_calls_c_through_a_value) {
    // A C function's value is its native address, the one the interpreter
    // looks up by name, and a call through it goes to C, float32 arguments
    // and result too (the float registers, as the signature types them).
    // atexit's is the compiler's own on both hosts, from its table (on
    // Linux, libc.so.6 doesn't export it). On Linux, pthread_atfork is the
    // compiler's own too, from its table, and a direct call of it, given no
    // handlers, adds an entry fork has nothing to run for, and gives 0.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "strlen :: (s: *u8) -> u64 #foreign libc;\n"
                                "copysignf :: (x: float32, y: float32) -> float32 #foreign libc;\n"
                                "measure :: () -> u64 {\n"
                                "    say : (s: *u8) -> u64 #c_call = strlen;\n"
                                "    n := say(\"four\");\n"
                                "    return n;\n"
                                "}\n"
                                "floats :: () -> float32 {\n"
                                "    h : (x: float32, y: float32) -> float32 #c_call = copysignf;\n"
                                "    three : float32 = 3;\n"
                                "    minus_one : float32 = -1;\n"
                                "    return h(three, minus_one);\n"
                                "}\n"
                                "value :: () -> *void { return cast(*void) strlen; }\n"
                                "atexit :: (f: () #c_call) -> s32 #foreign libc;\n"
                                "exit_hook :: () -> *void { return cast(*void) atexit; }\n"
                                "pthread_atfork :: (prepare: *void, parent: *void, child: *void) -> s32 #foreign libc;\n"
                                "no_fork_handlers :: () -> s32 { return pthread_atfork(null, null, null); }\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "measure"), 4);
    CHECK_EQ(interp_test_value(&a, m, "floats"), interp_f32_bits(-3.0f));
    void *strlen_function = interp_test_c_function("strlen");
    CHECK(strlen_function != nullptr);
    CHECK(interp_test_value(&a, m, "value") == (u64)(uintptr_t)strlen_function);
    CHECK(interp_test_value(&a, m, "exit_hook") == (u64)(uintptr_t)&atexit);
#ifndef _WIN32
    CHECK_EQ(interp_test_value(&a, m, "no_fork_handlers"), 0);
#endif
    arena_free(&a);
}

TEST(interp_c_relocation) {
    // A global struct holding a C function's value: the relocation is the
    // function's native address, the same as its procaddr gives, and a call
    // through the field goes to C.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "strlen :: (s: *u8) -> u64 #foreign libc;\n"
                                "Measure :: struct { name: *u8; run: (s: *u8) -> u64 #c_call; }\n"
                                "measure := Measure.{\"strlen\", strlen};\n"
                                "use :: () -> u64 { return measure.run(\"seven!!\"); }\n"
                                "value :: () -> *void { return cast(*void) strlen; }\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    Interp_Result r = {};
    interp_test_run(in, m, "use", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK_EQ(r.results[0], 7);
    interp_test_free(&r);
    interp_test_run(in, m, "value", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) {
        u64 held = 0;
        memcpy(&held, interp_global(in, interp_test_global(m, "measure")) + 8, sizeof held);
        CHECK(held == r.results[0]);
        CHECK(held == (u64)(uintptr_t)interp_test_c_function("strlen"));
    }
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_refuses_a_rig_procedure_to_c) {
    // C can't call a Rig procedure at compile time, so a C call given one is
    // refused before C runs, at the call (its statement's first token):
    // given to qsort as its comparison, to free as a *void, to printf as a
    // variadic argument, and to free through a value of its own. Only
    // pointers are looked at, as an integer may lie in the range by
    // chance: a procedure's value cast to an s64 reaches C, here llabs,
    // which gives back the address standing for it.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "qsort :: (base: *void, count: u64, size: u64,\n"
                                "          compare: (a: *void, b: *void) -> s32 #c_call) #foreign libc;\n"
                                "free :: (p: *void) #foreign libc;\n"
                                "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                "compare :: (a: *void, b: *void) -> s32 #c_call { return 0; }\n"
                                "sort :: () {\n"
                                "    numbers := int.[3, 1, 2];\n"
                                "    qsort(numbers.data, 3, size_of(int), compare);\n"
                                "}\n"
                                "as_pointer :: () {\n"
                                "    free(cast(*void) compare);\n"
                                "}\n"
                                "as_variadic :: () {\n"
                                "    printf(\"%p\\n\", cast(*void) compare);\n"
                                "}\n"
                                "through_a_value :: () {\n"
                                "    release : (p: *void) #c_call = free;\n"
                                "    release(cast(*void) compare);\n"
                                "}\n"
                                "llabs :: (x: s64) -> s64 #foreign libc;\n"
                                "as_integer :: () -> s64 {\n"
                                "    return llabs(cast(s64) cast(*void) compare);\n"
                                "}\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    interp_test_fails_at(in, m, "sort", &a, INTERP_TEST_REFUSED, 8, 5);
    interp_test_fails_at(in, m, "as_pointer", &a, INTERP_TEST_REFUSED, 11, 5);
    interp_test_fails_at(in, m, "as_variadic", &a, INTERP_TEST_REFUSED, 14, 5);
    interp_test_fails_at(in, m, "through_a_value", &a, INTERP_TEST_REFUSED, 18, 5);
    Interp_Result r = {};
    interp_test_run(in, m, "as_integer", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK(r.results[0] == interp_proc_address(in, interp_test_proc(m, "compare")));
    interp_test_free(&r);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_refuses_a_rig_procedure_inside_a_struct_to_c) {
    // A struct C takes by value is looked into at its pointers and
    // procedure values (Ir_Param.addresses): a Rig procedure in one is
    // refused before C runs, as one given alone is, at the call. In PF,
    // in two pieces on Linux and by reference on Windows; in Deep, past an
    // integer field and inside an array of PFs, on the stack (byval) on
    // Linux; and in Window, a pointer field holding one, in the one piece
    // of an 8-byte struct on both. An array's elements' are runs
    // (Ir_Address_Run), each looked at whole: in Ptrs, the last of an
    // array of pointers, one run; in Pairs, the last pointer of the last
    // Pair, whose array of two among an integer makes the array a group,
    // walked once per element; in Many, the last Pair of a thousand, and
    // in Grid, the last of an array of arrays of them, a group of groups;
    // in NP, past an integer, in the second piece on Linux, where the
    // run is cut to that piece; in Tail, the last pointer of the last of
    // an array of Qs past an integer, a group at 8, and the pointer after
    // it, walked once the group is done; in Cells, the pointer after its
    // second Cell's own group of Pairs; and in US, an array of one union
    // whose members overlap, the 16 bytes of two pieces on Linux, in the
    // pointer that lies in the first and in the second pointer of its
    // member a, in the second. strlen is never called: given these, it
    // would read the code at the procedure's address. A struct whose
    // integer field holds the address, PI, isn't refused: as an integer
    // argument, it may lie in the range by chance; llabs, given PI by
    // value (8 bytes, an integer piece on both), gives it back. Nor is a
    // Tail whose first Q's integer holds it, at 8, where its group starts,
    // nor a Tails, an array of two Tails (a group of groups), whose second
    // Tail's first Q's does: a group's entries are read once per element at
    // their own offsets, never as a leaf themselves nor again from the top.
    // llabs, given these by reference on Windows and on the stack on Linux,
    // reads only their address or garbage, so only that the call ran is
    // checked.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "PF :: struct { f: (x: s32) -> s32 #c_call; k: s32; }\n"
                                "Deep :: struct { n: s64; pfs: [2]PF; }\n"
                                "Window :: struct { p: *void; }\n"
                                "PI :: struct { i: s64; }\n"
                                "plus1 :: (x: s32) -> s32 #c_call { return x + 1; }\n"
                                "strlen_pf :: (p: PF) -> u64 #foreign libc \"strlen\";\n"
                                "strlen_deep :: (d: Deep) -> u64 #foreign libc \"strlen\";\n"
                                "strlen_window :: (w: Window) -> u64 #foreign libc \"strlen\";\n"
                                "llabs_pi :: (p: PI) -> s64 #foreign libc \"llabs\";\n"
                                "pieces :: () -> u64 { return strlen_pf(.{plus1, 41}); }\n"
                                "deep :: () -> u64 {\n"
                                "    d := Deep.{7, .[.{null, 1}, .{plus1, 2}]};\n"
                                "    return strlen_deep(d);\n"
                                "}\n"
                                "window :: () -> u64 { return strlen_window(.{cast(*void) plus1}); }\n"
                                "integer :: () -> s64 { return llabs_pi(.{cast(s64) cast(*void) plus1}); }\n"
                                "Ptrs :: struct { ps: [3]*void; }\n"
                                "Pair :: struct { ps: [2]*void; n: s64; }\n"
                                "Pairs :: struct { xs: [2]Pair; }\n"
                                "NP :: struct { n: s64; p: *void; }\n"
                                "strlen_ptrs :: (v: Ptrs) -> u64 #foreign libc \"strlen\";\n"
                                "strlen_pairs :: (v: Pairs) -> u64 #foreign libc \"strlen\";\n"
                                "strlen_np :: (v: NP) -> u64 #foreign libc \"strlen\";\n"
                                "ptrs :: () -> u64 { return strlen_ptrs(.{.[null, null, cast(*void) plus1]}); }\n"
                                "pairs :: () -> u64 {\n"
                                "    return strlen_pairs(.{.[.{.[null, null], 1}, .{.[null, cast(*void) plus1], 2}]});\n"
                                "}\n"
                                "np :: () -> u64 { return strlen_np(.{5, cast(*void) plus1}); }\n"
                                "Many :: struct { xs: [1000]Pair; }\n"
                                "Grid :: struct { rows: [3][4]Pair; }\n"
                                "strlen_many :: (v: Many) -> u64 #foreign libc \"strlen\";\n"
                                "strlen_grid :: (v: Grid) -> u64 #foreign libc \"strlen\";\n"
                                "many :: () -> u64 {\n"
                                "    m: Many;\n"
                                "    m.xs[999].ps[1] = cast(*void) plus1;\n"
                                "    return strlen_many(m);\n"
                                "}\n"
                                "grid :: () -> u64 {\n"
                                "    g: Grid;\n"
                                "    g.rows[2][3].ps[1] = cast(*void) plus1;\n"
                                "    return strlen_grid(g);\n"
                                "}\n"
                                "Q :: struct { n: s64; ps: [2]*void; }\n"
                                "Tail :: struct { n: s64; xs: [3]Q; p: *void; }\n"
                                "Cell :: struct { a: [2]Pair; p: *void; }\n"
                                "Cells :: struct { cs: [2]Cell; }\n"
                                "U :: union { a: [2]*void; p: *void; }\n"
                                "US :: struct { xs: [1]U; }\n"
                                "strlen_tail :: (v: Tail) -> u64 #foreign libc \"strlen\";\n"
                                "strlen_cells :: (v: Cells) -> u64 #foreign libc \"strlen\";\n"
                                "strlen_us :: (v: US) -> u64 #foreign libc \"strlen\";\n"
                                "tail_inside :: () -> u64 {\n"
                                "    t: Tail;\n"
                                "    t.xs[2].ps[1] = cast(*void) plus1;\n"
                                "    return strlen_tail(t);\n"
                                "}\n"
                                "tail_after :: () -> u64 {\n"
                                "    t: Tail;\n"
                                "    t.p = cast(*void) plus1;\n"
                                "    return strlen_tail(t);\n"
                                "}\n"
                                "cells_after :: () -> u64 {\n"
                                "    c: Cells;\n"
                                "    c.cs[1].p = cast(*void) plus1;\n"
                                "    return strlen_cells(c);\n"
                                "}\n"
                                "union_first :: () -> u64 {\n"
                                "    u: US;\n"
                                "    u.xs[0].p = cast(*void) plus1;\n"
                                "    return strlen_us(u);\n"
                                "}\n"
                                "union_second :: () -> u64 {\n"
                                "    u: US;\n"
                                "    u.xs[0].a[1] = cast(*void) plus1;\n"
                                "    return strlen_us(u);\n"
                                "}\n"
                                "Tails :: struct { ts: [2]Tail; }\n"
                                "llabs_tail :: (v: Tail) -> s64 #foreign libc \"llabs\";\n"
                                "llabs_tails :: (v: Tails) -> s64 #foreign libc \"llabs\";\n"
                                "tail_integer :: () -> s64 {\n"
                                "    t: Tail;\n"
                                "    t.xs[0].n = cast(s64) cast(*void) plus1;\n"
                                "    return llabs_tail(t);\n"
                                "}\n"
                                "tails_integer :: () -> s64 {\n"
                                "    t: Tails;\n"
                                "    t.ts[1].xs[0].n = cast(s64) cast(*void) plus1;\n"
                                "    return llabs_tails(t);\n"
                                "}\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    interp_test_fails_at(in, m, "pieces", &a, INTERP_TEST_REFUSED, 10, 23);
    interp_test_fails_at(in, m, "deep", &a, INTERP_TEST_REFUSED, 13, 5);
    interp_test_fails_at(in, m, "window", &a, INTERP_TEST_REFUSED, 15, 23);
    interp_test_fails_at(in, m, "ptrs", &a, INTERP_TEST_REFUSED, 24, 21);
    interp_test_fails_at(in, m, "pairs", &a, INTERP_TEST_REFUSED, 26, 5);
    interp_test_fails_at(in, m, "np", &a, INTERP_TEST_REFUSED, 28, 19);
    interp_test_fails_at(in, m, "many", &a, INTERP_TEST_REFUSED, 36, 5);
    interp_test_fails_at(in, m, "grid", &a, INTERP_TEST_REFUSED, 41, 5);
    interp_test_fails_at(in, m, "tail_inside", &a, INTERP_TEST_REFUSED, 55, 5);
    interp_test_fails_at(in, m, "tail_after", &a, INTERP_TEST_REFUSED, 60, 5);
    interp_test_fails_at(in, m, "cells_after", &a, INTERP_TEST_REFUSED, 65, 5);
    interp_test_fails_at(in, m, "union_first", &a, INTERP_TEST_REFUSED, 70, 5);
    interp_test_fails_at(in, m, "union_second", &a, INTERP_TEST_REFUSED, 75, 5);
    Interp_Result r = {};
    interp_test_run(in, m, "integer", &a, &r);
    CHECK(r.ok);
    CHECK_EQ(r.results.count, 1);
    if (r.results.count == 1) CHECK(r.results[0] == interp_proc_address(in, interp_test_proc(m, "plus1")));
    interp_test_free(&r);
    Interp_Result tail = {};
    interp_test_run(in, m, "tail_integer", &a, &tail);
    CHECK(tail.ok);
    interp_test_free(&tail);
    Interp_Result tails = {};
    interp_test_run(in, m, "tails_integer", &a, &tails);
    CHECK(tails.ok);
    interp_test_free(&tails);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_missing_c_function) {
    // A C function the C library doesn't have fails the run where it's
    // needed: at its call, or where its value is taken.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "nope_not_a_function :: () #foreign libc;\n"
                                "call_it :: () {\n"
                                "    nope_not_a_function();\n"
                                "}\n"
                                "take_it :: () -> *void {\n"
                                "    return cast(*void) nope_not_a_function;\n"
                                "}\n"
                                "main :: () { }\n");
    Interp *in = interp_new(m);
    interp_test_fails_at(in, m, "call_it", &a, INTERP_TEST_NOPE, 3, 5);
    interp_test_fails_at(in, m, "take_it", &a, INTERP_TEST_NOPE, 6, 5);
    interp_free(in);
    arena_free(&a);
}

TEST(interp_finds_c_functions_by_name) {
    // Where each host's C functions come from. Windows: the standard C
    // library's from the compiler's own table, which has no
    // aligned_alloc (UCRT has none) and no function of Windows'; those
    // from kernel32.dll, and the C runtime's extras from ucrtbase.dll. The
    // table holds a function of each header spec 10.8 names: <time.h>'s
    // too, much of which UCRT has only as inline functions (ucrtbase.dll
    // exports _time64, not time), and <ctype.h>'s, which ucrtbase.dll would
    // answer with a second C runtime's locale.
    // Linux: everything from libc and the dynamic loader it depends on
    // (__tls_get_addr is the loader's), but what libc_nonshared.a links in
    // statically (atexit, at_quick_exit, pthread_atfork), which libc.so.6
    // doesn't export, the compiler's own from its table; then libm's
    // (sqrt, sinf, hypotf), as a program's link line names libc.so.6, then
    // libm.so.6 (spec 10.6), so a name both export (copysign) is libc's, as
    // a program's call binds to it. libstdc++'s, which the compiler loads
    // too, aren't found, as no program could link them. Neither finds a name
    // nothing has. macOS: libSystem.B.dylib's, the C library and its maths
    // alike, but atexit and pthread_atfork, the compiler's own as on Linux;
    // libc++'s aren't found either.
#ifdef _WIN32
    CHECK(interp_c_library_function(str("strlen")) == (void *)&strlen);
    CHECK(interp_c_library_function(str("sqrt")) == (void *)static_cast<double (*)(double)>(&sqrt));
    CHECK(interp_c_library_function(str("sqrtf")) == (void *)&sqrtf);
    CHECK(interp_c_library_function(str("sqrtl")) == (void *)static_cast<long double (*)(long double)>(&sqrtl));
    CHECK(interp_c_library_function(str("memchr")) ==
          (void *)static_cast<const void *(*)(const void *, int, size_t)>(&memchr));
    CHECK(interp_c_library_function(str("strtol")) == (void *)&strtol);
    CHECK(interp_c_library_function(str("fopen")) == (void *)&fopen);
    CHECK(interp_c_library_function(str("toupper")) == (void *)&toupper);
    CHECK(interp_c_library_function(str("isalpha")) == (void *)&isalpha);
    CHECK(interp_c_library_function(str("time")) == (void *)&time);
    CHECK(interp_c_library_function(str("localtime")) == (void *)&localtime);
    CHECK(interp_c_library_function(str("difftime")) == (void *)&difftime);
    CHECK(interp_c_library_function(str("aligned_alloc")) == nullptr);
    CHECK(interp_c_library_function(str("GetCurrentProcessId")) == nullptr);
    CHECK(os_find_c_function(str("GetCurrentProcessId")) != nullptr);
    CHECK(os_find_c_function(str("_getpid")) != nullptr);
    // hypotf is the table's, the header's inline function over the static
    // _hypotf, found first; ucrtbase.dll exports only _hypotf, the name
    // ir_windows_c_name gives it.
    CHECK(interp_c_library_function(str("hypotf")) == (void *)&hypotf);
    CHECK(string_eq(ir_windows_c_name(str("hypotf")), str("_hypotf")));
    CHECK(os_find_c_function(str("_hypotf")) != nullptr);
    CHECK(os_find_c_function(str("hypotf")) == nullptr);
#else
    CHECK(interp_c_library_function(str("printf")) == nullptr);
    CHECK(os_find_c_function(str("printf")) != nullptr);
#ifndef __APPLE__
    CHECK(os_find_c_function(str("__tls_get_addr")) != nullptr);
#endif
    CHECK(interp_test_c_function("atexit") == (void *)&atexit);
#ifndef __APPLE__
    CHECK(interp_test_c_function("at_quick_exit") == (void *)&at_quick_exit);
#endif
    CHECK(interp_test_c_function("pthread_atfork") == (void *)&pthread_atfork);
    double (*root)(double) = (double (*)(double))os_find_c_function(str("sqrt"));
    CHECK(root != nullptr);
    if (root) CHECK(root(2.0) == 1.4142135623730951);
    CHECK(os_find_c_function(str("sinf")) != nullptr);
    CHECK(os_find_c_function(str("hypotf")) != nullptr);
#ifdef __APPLE__
    void *system = dlopen("/usr/lib/libSystem.B.dylib", RTLD_LAZY | RTLD_NOLOAD);
    CHECK(system != nullptr);
    CHECK(os_find_c_function(str("sqrt")) == dlsym(system, "sqrt"));
    CHECK(os_find_c_function(str("copysign")) == dlsym(system, "copysign"));
#else
    void *libc = dlopen("libc.so.6", RTLD_LAZY | RTLD_NOLOAD);
    void *libm = dlopen("libm.so.6", RTLD_LAZY | RTLD_NOLOAD);
    CHECK(libc != nullptr && libm != nullptr);
    CHECK(os_find_c_function(str("sqrt")) == dlsym(libm, "sqrt"));
    CHECK(os_find_c_function(str("copysign")) == dlsym(libc, "copysign"));
    CHECK(dlsym(libc, "copysign") != dlsym(libm, "copysign"));
#endif
    // std::terminate is in the process, through libstdc++ (libc++ on
    // macOS), so a null result shows the lookup left its functions out.
    CHECK(dlsym(RTLD_DEFAULT, "_ZSt9terminatev") != nullptr);
    CHECK(os_find_c_function(str("_ZSt9terminatev")) == nullptr);
#endif
    CHECK(interp_test_c_function("nope_not_a_function") == nullptr);
}

TEST(os_finds_the_c_librarys_functions) {
#ifdef _WIN32
    test_skip("Windows' are the compiler's own copies");
#else
    // The C library the compiler is linked with: its functions and its
    // maths', and nothing of the C++ library's, which no program links.
    CHECK(os_find_c_function(str("strlen")) != nullptr);
    CHECK(os_find_c_function(str("sqrt")) != nullptr);
    CHECK(os_find_c_function(str("malloc")) != nullptr);
    CHECK(os_find_c_function(str("rig_no_such_function")) == nullptr);
    CHECK(os_find_c_function(str("_Znwm")) == nullptr);  // operator new
#endif
}

#ifdef _WIN32
TEST(interp_windows_uses_the_compilers_own_printf) {
    // The compiler links its C runtime statically, so the printf
    // interpreted code calls is the compiler's own, writing into the same
    // stdout buffer, not a second C runtime's.
    CHECK(interp_c_library_function(str("printf")) == (void *)&printf);
}

TEST(interp_windows_shares_the_compilers_streams_and_errno) {
    // C17's stdin, stdout, stderr, errno and MB_CUR_MAX are macros, which
    // UCRT expands to calls of functions a Rig program declares itself.
    // They're the compiler's own too, so interpreted code gets the stdout
    // the table's fputs and printf write into, and the errno its strtol
    // sets: "99999999999999999999" is out of a long's range.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "__acrt_iob_func :: (i: u32) -> *void #foreign libc;\n"
                                "_errno :: () -> *s32 #foreign libc;\n"
                                "strtol :: (s: *u8, end: *void, base: s32) -> s64 #foreign libc;\n"
                                "standard_output :: () -> *void { return __acrt_iob_func(1); }\n"
                                "out_of_range :: () -> s32 {\n"
                                "    _errno().* = 0;\n"
                                "    strtol(\"99999999999999999999\", null, 10);\n"
                                "    return _errno().*;\n"
                                "}\n"
                                "main :: () { }\n");
    CHECK(interp_test_value(&a, m, "standard_output") == (u64)(uintptr_t)stdout);
    CHECK_EQ(interp_test_value(&a, m, "out_of_range"), ERANGE);
    CHECK(interp_c_library_function(str("___mb_cur_max_func")) == (void *)&___mb_cur_max_func);
    arena_free(&a);
}

TEST(interp_calls_a_windows_function) {
    // A function the compiler's table doesn't have, found in kernel32.dll
    // and called from interpreted code.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "GetCurrentProcessId :: () -> u32 #foreign libc;\n"
                                "pid :: () -> u32 { return GetCurrentProcessId(); }\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "pid"), (u64)_getpid());
    arena_free(&a);
}

TEST(interp_windows_finds_the_64_bit_time_functions) {
    // The compiler's table has C17's time functions, the 64-bit ones, but
    // not Microsoft's, which ucrtbase.dll exports only under their 64-bit
    // names (_mkgmtime64, _gmtime64_s): the interpreter looks those up, as
    // the backend declares them (ir_windows_c_name), whether the C name is
    // the procedure's own or given. 2100-07-01T00:00:00Z is past the 32-bit
    // time_t's end in 2038.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a,
                                "Tm :: struct { second: s32; minute: s32; hour: s32; day: s32; month: s32;\n"
                                "               year: s32; weekday: s32; year_day: s32; is_dst: s32; }\n"
                                "_mkgmtime :: (tm: *Tm) -> s64 #foreign libc;\n"
                                "c_gmtime_s :: (tm: *Tm, t: *s64) -> s32 #foreign libc \"gmtime_s\";\n"
                                "later :: () -> s64 {\n"
                                "    tm : Tm;\n"
                                "    tm.day = 1;\n"
                                "    tm.month = 6;\n"
                                "    tm.year = 200;\n"
                                "    return _mkgmtime(*tm);\n"
                                "}\n"
                                "later_year :: () -> s32 {\n"
                                "    t : s64 = 4118083200;\n"
                                "    tm : Tm;\n"
                                "    if c_gmtime_s(*tm, *t) != 0 { return -1; }\n"
                                "    return tm.year + 1900;\n"
                                "}\n"
                                "main :: () { }\n");
    CHECK_EQ(interp_test_value(&a, m, "later"), 4118083200);
    CHECK_EQ(interp_test_value(&a, m, "later_year"), 2100);
    arena_free(&a);
}
#endif

TEST(interp_keeps_a_runs_c_locale_apart_from_the_compilers) {
    // Issue #273, spec 10.8. A run's setlocale sets the locale every C
    // function it calls follows, as in the built program: on Windows the
    // compiler's own copies (localeconv, strtod, mblen) and ucrtbase.dll's
    // alike, as setlocale is a wrapper that sets both runtimes'. That
    // locale is the program's: it lasts from one run to the next in the
    // same interpreter, but the compiler's own C, between runs, stays in
    // "C" (its strtod reads float literals, its snprintf writes messages
    // and instances' names), even after a run that failed; and a new
    // interpreter starts in "C" again, as a program does. Linux has only
    // C, C.utf8 and POSIX installed on many machines: C.UTF-8, whose
    // MB_CUR_MAX is 6, shows the locale there, and the comma checks need
    // de_DE.UTF-8, which they're skipped without.
#ifdef _WIN32
    const char *names = "LC_ALL :: 0;\nLC_CTYPE :: 2;\nLC_NUMERIC :: 4;\nCOMMA :: \"de-DE\";\nUTF8 :: \".UTF-8\";\n";
#elif defined(__APPLE__)
    const char *names = "LC_ALL :: 0;\nLC_CTYPE :: 2;\nLC_NUMERIC :: 4;\nCOMMA :: \"de_DE.UTF-8\";\n"
                        "UTF8 :: \"C.UTF-8\";\n";
#else
    const char *names = "LC_ALL :: 6;\nLC_CTYPE :: 0;\nLC_NUMERIC :: 1;\nCOMMA :: \"de_DE.UTF-8\";\n"
                        "UTF8 :: \"C.UTF-8\";\n";
#endif
    // é is written as its two UTF-8 bytes, which Rig has no escape for.
    const char *body = "setlocale :: (category: s32, locale: *u8) -> *u8 #foreign libc;\n"
                       "Lconv :: struct { decimal_point: *u8; }\n"
                       "localeconv :: () -> *Lconv #foreign libc;\n"
                       "strtod :: (s: *u8, end: **u8) -> float64 #foreign libc;\n"
                       "mblen :: (s: *u8, n: u64) -> s32 #foreign libc;\n"
                       "strcmp :: (a: *u8, b: *u8) -> s32 #foreign libc;\n"
                       "set_locale :: () -> s32 {\n"
                       "    if setlocale(LC_CTYPE, UTF8) == null { return 0; }\n"
                       "    if setlocale(LC_NUMERIC, COMMA) == null { return 1; }\n"
                       "    return 2;\n"
                       "}\n"
                       "point :: () -> u8 { return localeconv().decimal_point[0]; }\n"
                       "tenths :: () -> s64 { return cast(s64) (strtod(\"1,5\", null) * 10.0); }\n"
                       "utf8_bytes :: () -> s32 { return mblen(\"\xC3\xA9\", 2); }\n"
                       "is_c :: () -> s32 {\n"
                       "    if strcmp(setlocale(LC_ALL, null), \"C\") == 0 { return 1; }\n"
                       "    return 0;\n"
                       "}\n"
                       "restore_numeric :: () -> s32 {\n"
                       "    now := setlocale(LC_NUMERIC, null);\n"
                       "    if setlocale(LC_NUMERIC, now) == null { return 0; }\n"
                       "    return 1;\n"
                       "}\n"
                       "set_and_fail :: () -> s32 {\n"
                       "    setlocale(LC_NUMERIC, COMMA);\n"
                       "    t : [2]s32;\n"
                       "    i := 2;\n"
                       "    return t[i];\n"
                       "}\n"
                       "main :: () {}\n";
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a, string_cstr(&a, string_printf(&a, "%s%s", names, body)));
    Interp *in = interp_new(m);

    // The run sets the program's locale.
    u64 set = interp_test_value_in(&a, in, m, "set_locale");
    if (set == 0) {
        interp_free(in);
        arena_free(&a);
        test_skip("no UTF-8 locale (C.UTF-8 or .UTF-8)");
        return;
    }
    if (HOST_IS_WINDOWS) CHECK_EQ(set, 2);
    bool comma = set == 2;

    // The compiler, after the run, is in "C".
    CHECK(strtod("1.5", nullptr) == 1.5);
    char written[16];
    snprintf(written, sizeof written, "%g", 1.5);
    CHECK_STR(written, "1.5");
    CHECK_EQ(MB_CUR_MAX, 1);
    CHECK_STR(localeconv()->decimal_point, ".");

    // The next run sees the program's locale, in every function it calls.
    CHECK_EQ(interp_test_value_in(&a, in, m, "utf8_bytes"), 2);
    if (comma) {
        CHECK_EQ(interp_test_value_in(&a, in, m, "point"), ',');
        CHECK_EQ(interp_test_value_in(&a, in, m, "tenths"), 15);
    }

#ifdef _WIN32
    // localeconv is the compiler's own; setlocale is neither the compiler's
    // nor ucrtbase.dll's, but the wrapper, which set ucrtbase.dll's locale
    // too.
    CHECK(interp_c_library_function(str("localeconv")) == (void *)&localeconv);
    void *wrapper = interp_c_library_function(str("setlocale"));
    CHECK(wrapper != nullptr);
    CHECK(wrapper != (void *)&setlocale);
    CHECK(wrapper != os_find_c_function(str("setlocale")));
    lconv *(*ucrt_localeconv)() = (lconv * (*)())os_find_c_function(str("localeconv"));
    CHECK(ucrt_localeconv != nullptr);
    if (ucrt_localeconv) CHECK_STR(ucrt_localeconv()->decimal_point, ",");

    // C lets the string a query returns be passed back to setlocale, as the
    // run's restoring call does. ucrtbase.dll's LC_NUMERIC is put to "C"
    // here, as a library's own setlocale would, so that only that call makes
    // it "," again: this pins that the restoring call reaches ucrtbase.dll.
    // The restoring call passes back the string the compiler's setlocale
    // frees as it sets the locale, so without the copy of the name the
    // wrapper makes first, ucrtbase.dll would read freed memory: in practice
    // these checks then fail, or the process fails fast. So they catch a
    // missing copy too, though only through undefined behaviour, not by a
    // guarantee.
    char *(*ucrt_setlocale)(int, const char *) =
        (char *(*)(int, const char *))os_find_c_function(str("setlocale"));
    CHECK(ucrt_setlocale != nullptr);
    if (comma && ucrt_setlocale && ucrt_localeconv) {
        CHECK(ucrt_setlocale(LC_NUMERIC, "C") != nullptr);
        CHECK_EQ(interp_test_value_in(&a, in, m, "restore_numeric"), 1);
        CHECK_STR(ucrt_localeconv()->decimal_point, ",");
        CHECK_STR(ucrt_setlocale(LC_NUMERIC, nullptr), "de-DE");
    }
#endif

    // A run that fails still hands the compiler back its "C". Run directly:
    // interp_test_run would print the failure, which is expected here.
    Interp_Result r = {};
    interp_run(in, interp_test_proc(m, "set_and_fail"), {}, &a, &r);
    CHECK(!r.ok);
    interp_test_free(&r);
    CHECK(strtod("1.5", nullptr) == 1.5);
    CHECK_EQ(MB_CUR_MAX, 1);

    // So does a C function run by itself, whose run returns before any Rig
    // procedure's would.
    r = {};
    interp_run(in, interp_test_proc(m, "localeconv"), {}, &a, &r);
    CHECK(r.ok);
    interp_test_free(&r);
    CHECK(strtod("1.5", nullptr) == 1.5);
    CHECK_EQ(MB_CUR_MAX, 1);

    // Freeing the interpreter puts the global locale back to "C" (on
    // Windows ucrtbase.dll's, as the compiler's thread answers a query with
    // its own), so the next interpreter starts there.
    interp_free(in);
#ifdef _WIN32
    if (ucrt_setlocale) CHECK_STR(ucrt_setlocale(LC_ALL, nullptr), "C");
#else
    CHECK_STR(setlocale(LC_ALL, nullptr), "C");
#endif
    in = interp_new(m);
    CHECK_EQ(interp_test_value_in(&a, in, m, "is_c"), 1);

    // Its runs start with nothing switched on Windows, as the locale is
    // "C" (os_c_locale_for_run), until one calls setlocale: that first
    // change reaches the global locale all the same, so a later run sees
    // it, and the compiler doesn't.
    CHECK_EQ(interp_test_value_in(&a, in, m, "set_locale"), set);
    CHECK_EQ(MB_CUR_MAX, 1);
    CHECK_EQ(interp_test_value_in(&a, in, m, "utf8_bytes"), 2);
    interp_free(in);
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// A library's functions (spec 7.6, 10.8): a #run calls them through the
// library's dynamic file, which the test writes, or builds from C, in
// .build/tests/interp/NAME/lib/. The program is test.rig in the directory
// the tests run in (check_src, check_source), so its #library "D/lib/greet"
// names that file by D, .build/tests/interp/NAME.

// .build/tests/interp/NAME, emptied of a last run's files, with its lib/
// directory made: D in the test's #library "D/lib/greet".
static String interp_test_library_directory(Arena *a, const char *name) {
    String dir = string_printf(a, ".build/tests/interp/%s", name);
    os_remove_tree(dir);
    CHECK(os_make_directories(string_printf(a, STR_FMT "/lib", STR_ARG(dir))));
    return dir;
}

// The host's file of the library "D/lib/greet": its static one,
// D/lib/greet.lib or D/lib/libgreet.a, or its dynamic one, D/lib/greet.dll,
// D/lib/libgreet.so or D/lib/libgreet.dylib (spec 7.6).
static String interp_test_library_file(Arena *a, String dir, bool dynamic) {
    if (HOST_IS_WINDOWS) return string_printf(a, STR_FMT "/lib/greet.%s", STR_ARG(dir), dynamic ? "dll" : "lib");
    const char *dynamic_extension = HOST_IS_MACOS ? "dylib" : "so";
    return string_printf(a, STR_FMT "/lib/libgreet.%s", STR_ARG(dir), dynamic ? dynamic_extension : "a");
}

#ifdef _WIN32
// The pinned bin has no clang.exe: clang++.exe, given -x c, compiles C.
static const char *INTERP_TEST_CLANG = "clang++.exe";
static const char *INTERP_TEST_LLVM_DEPS = "deps/llvm-windows";
#else
static const char *INTERP_TEST_CLANG = "clang";
static const char *INTERP_TEST_LLVM_DEPS = HOST_IS_MACOS ? "deps/llvm-macos" : "deps/llvm-linux";
#endif

// One step of building a test's library, argv, run: false, with a line
// saying what it wrote, when it can't start or exits with another status
// than 0. Frees argv.
static bool interp_test_build_step(Arena *a, Array<String> argv) {
    Process_Result r = {};
    bool ran = os_run(a, argv, &r);
    if (!ran || r.exit_code != 0) {
        fprintf(stderr, "  " STR_FMT " failed: " STR_FMT STR_FMT "\n", STR_ARG(argv[0]), STR_ARG(r.out),
                STR_ARG(r.err));
    }
    array_free(&argv);
    return ran && r.exit_code == 0;
}

// The C `text` built into the dynamic library D/lib/greet.dll,
// D/lib/libgreet.so or D/lib/libgreet.dylib, as the runner builds a test's
// C (runner.cpp's c_library): with the pinned clang, found as the runner's
// find_clang finds it, in $RIG_LLVM_DIR/bin or else the repository's deps,
// and linked by the linker beside bin/unit-tests, the one rig links with,
// with no C runtime (but on macOS libSystem, which every dylib links).
// The C defines RIG_TEST_EXPORT, __declspec(dllexport) on Windows. False
// when a step fails, or there's no clang: the unit tests have no skip, so
// the test fails then, as the runner's C tests do.
static bool interp_test_build_library(Arena *a, String dir, const char *text) {
    String source = string_printf(a, STR_FMT "/lib/greet.c", STR_ARG(dir));
    String object = string_printf(a, STR_FMT "/lib/greet%s", STR_ARG(dir), HOST_IS_WINDOWS ? ".obj" : ".o");
    CHECK(os_write_file(source, str(text)));
    const char *llvm = getenv("RIG_LLVM_DIR");
    String clang = llvm && *llvm ? string_printf(a, "%s/bin/%s", llvm, INTERP_TEST_CLANG) : String{};
    if (!clang.count || !os_file_exists(clang)) {
        clang = string_printf(a, "%s/bin/%s", INTERP_TEST_LLVM_DEPS, INTERP_TEST_CLANG);
    }
    if (!os_file_exists(clang)) {
        fprintf(stderr, "  no %s in $RIG_LLVM_DIR/bin or %s/bin to build the test's C with\n", INTERP_TEST_CLANG,
                INTERP_TEST_LLVM_DEPS);
        return false;
    }
    Array<String> compile = {};
    array_add(&compile, clang);
    const char *flags[] = {"-x", "c", "-std=c17", "-O2", "-ffreestanding", "-Wall", "-Werror"};
    for (const char *flag : flags) array_add(&compile, str(flag));
#ifdef _WIN32
    array_add(&compile, str("--target=x86_64-pc-windows-msvc"));
    array_add(&compile, str("-DRIG_TEST_EXPORT=__declspec(dllexport)"));
#else
#ifdef __APPLE__
    array_add(&compile, str("--target=arm64-apple-macos14.0"));
#endif
    array_add(&compile, str("-fPIC"));
    array_add(&compile, str("-DRIG_TEST_EXPORT="));
#endif
    array_add(&compile, str("-c"));
    array_add(&compile, source);
    array_add(&compile, str("-o"));
    array_add(&compile, object);
    if (!interp_test_build_step(a, compile)) return false;
    String bin = os_executable_directory(a);
    Array<String> link = {};
#ifdef _WIN32
    array_add(&link, string_printf(a, STR_FMT "\\lld-link.exe", STR_ARG(bin)));
    const char *link_flags[] = {"/nologo", "/dll", "/noentry", "/nodefaultlib", "/noimplib"};
    for (const char *flag : link_flags) array_add(&link, str(flag));
    array_add(&link, string_printf(a, "/out:" STR_FMT, STR_ARG(interp_test_library_file(a, dir, true))));
#elif defined(__APPLE__)
    String sdk = {}, version = {}, error = {};
    if (!macos_sdk(a, &sdk, &version, &error)) {
        fprintf(stderr, "  " STR_FMT "\n", STR_ARG(error));
        return false;
    }
    array_add(&link, string_printf(a, STR_FMT "/ld64.lld", STR_ARG(bin)));
    const char *link_flags[] = {"-dylib", "-arch", "arm64", "-platform_version", "macos", "14.0"};
    for (const char *flag : link_flags) array_add(&link, str(flag));
    array_add(&link, version);
    array_add(&link, str("-syslibroot"));
    array_add(&link, sdk);
    array_add(&link, str("-lSystem"));
    array_add(&link, str("-install_name"));
    array_add(&link, str("@rpath/libgreet.dylib"));
    array_add(&link, str("-o"));
    array_add(&link, interp_test_library_file(a, dir, true));
#else
    array_add(&link, string_printf(a, STR_FMT "/ld.lld", STR_ARG(bin)));
    array_add(&link, str("-shared"));
    array_add(&link, str("-o"));
    array_add(&link, interp_test_library_file(a, dir, true));
#endif
    array_add(&link, object);
    return interp_test_build_step(a, link);
}

TEST(interp_library_static_only) {
    // A library with only a static file has nothing a #run can load: the
    // call fails, at its statement, naming the dynamic file looked for (as
    // the library's path is written, joined to test.rig's directory, which
    // is none), as it does with neither file there. A function the C
    // library has, strlen, is never looked for there instead (spec 10.8).
    // Taking the function's value fails the same way, at the statement
    // that takes it, and so does a global holding it, before the #run
    // starts, with no frames.
    Arena a = arena_make();
    String dir = interp_test_library_directory(&a, "library_static_only");
    const char *text = string_cstr(&a, string_printf(&a,
                                                     "greet :: #library \"" STR_FMT "/lib/greet\";\n"
                                                     "greet_twice :: (x: s32) -> s32 #foreign greet;\n"
                                                     "twice :: () -> s32 { return greet_twice(21); }\n"
                                                     "TWICE :: #run twice();\n"
                                                     "glen :: (s: *u8) -> u64 #foreign greet \"strlen\";\n"
                                                     "LEN :: #run glen(\"abc\");\n"
                                                     "by_value :: () -> s32 { f := greet_twice; return f(21); }\n"
                                                     "BY_VALUE :: #run by_value();\n"
                                                     "held : (x: s32) -> s32 #c_call = greet_twice;\n"
                                                     "HELD :: #run held(21);\n"
                                                     "main :: () { }\n",
                                                     STR_ARG(dir)));
    String file = interp_test_library_file(&a, dir, true);
    String expected = string_printf(&a,
                                    "4:10: #run failed: runtime error: #run can't call 'greet_twice': greet has no "
                                    "dynamic library here (looked for " STR_FMT ")\n"
                                    "    in twice (test.rig:3:22)\n"
                                    "    in #run (test.rig:4:10)\n"
                                    "6:8: #run failed: runtime error: #run can't call 'strlen': greet has no "
                                    "dynamic library here (looked for " STR_FMT ")\n"
                                    "    in #run (test.rig:6:8)\n"
                                    "8:13: #run failed: runtime error: #run can't call 'greet_twice': greet has no "
                                    "dynamic library here (looked for " STR_FMT ")\n"
                                    "    in by_value (test.rig:7:25)\n"
                                    "    in #run (test.rig:8:13)\n"
                                    "10:9: #run failed: runtime error: #run can't call 'greet_twice': greet has no "
                                    "dynamic library here (looked for " STR_FMT ")\n",
                                    STR_ARG(file), STR_ARG(file), STR_ARG(file), STR_ARG(file));
    CHECK_STR(check_source(&a, text), string_cstr(&a, expected));
    CHECK(os_write_file(interp_test_library_file(&a, dir, false), str("!<arch>\n")));
    CHECK_STR(check_source(&a, text), string_cstr(&a, expected));
    arena_free(&a);
}

// The C of the library the next tests build: a function of a number, a
// time of its own, which isn't the C runtime's, and a count of its calls,
// which is the library's state.
static const char *const INTERP_TEST_GREET_C = "RIG_TEST_EXPORT int greet_twice(int x) { return 2 * x; }\n"
                                               "RIG_TEST_EXPORT long long time(void) { return 7; }\n"
                                               "static int calls;\n"
                                               "RIG_TEST_EXPORT int next_call(void) { return ++calls; }\n";

TEST(interp_library_calls_its_dynamic_file) {
    // A #run calls a library's function from its dynamic file, by its C
    // name as it is: a library's time is its own, never the C runtime's,
    // which Windows would look up as _time64 (spec 10.6). Its constants are
    // the C's results. The file stays loaded until the process exits, so
    // the library's state lasts from one #run to the next, and from one
    // compilation to the next. A function's value, taken in a #run or held
    // by a global, calls the same function.
    Arena a = arena_make();
    String dir = interp_test_library_directory(&a, "library_calls_its_dynamic_file");
    CHECK(interp_test_build_library(&a, dir, INTERP_TEST_GREET_C));
    const char *text = string_cstr(&a, string_printf(&a,
                                                     "greet :: #library \"" STR_FMT "/lib/greet\";\n"
                                                     "greet_twice :: (x: s32) -> s32 #foreign greet;\n"
                                                     "seven :: () -> s64 #foreign greet \"time\";\n"
                                                     "next_call :: () -> s32 #foreign greet;\n"
                                                     "TWICE :: #run greet_twice(21);\n"
                                                     "SEVEN :: #run seven();\n"
                                                     "FIRST :: #run next_call();\n"
                                                     "SECOND :: #run next_call();\n"
                                                     "by_value :: () -> s32 { f := greet_twice; return f(21); }\n"
                                                     "BY_VALUE :: #run by_value();\n"
                                                     "held : (x: s32) -> s32 #c_call = greet_twice;\n"
                                                     "HELD :: #run held(21);\n"
                                                     "main :: () { }\n",
                                                     STR_ARG(dir)));
    Checked c = check_src(&a, text);
    CHECK_STR(sorted_messages(&a, &c), "");
    CHECK_EQ(global_named(&c, "TWICE")->constant, 42u);
    CHECK_EQ(global_named(&c, "BY_VALUE")->constant, 42u);
    CHECK_EQ(global_named(&c, "HELD")->constant, 42u);
    CHECK_EQ(global_named(&c, "SEVEN")->constant, 7u);
    CHECK_EQ(global_named(&c, "FIRST")->constant, 1u);
    CHECK_EQ(global_named(&c, "SECOND")->constant, 2u);
    token_list_free(c.list);
    c = check_src(&a, text);
    CHECK_STR(sorted_messages(&a, &c), "");
    CHECK_EQ(global_named(&c, "FIRST")->constant, 3u);
    CHECK_EQ(global_named(&c, "SECOND")->constant, 4u);
    token_list_free(c.list);
    arena_free(&a);
}

TEST(interp_library_missing_function) {
    // A function the library's dynamic file doesn't export fails the call,
    // naming the file as messages name it; the library's other functions
    // are still called. A function the C library has, strlen, is looked
    // for in the library's file alone, which exports no such function, and
    // isn't found (spec 10.8).
    Arena a = arena_make();
    String dir = interp_test_library_directory(&a, "library_missing_function");
    CHECK(interp_test_build_library(&a, dir, INTERP_TEST_GREET_C));
    const char *text = string_cstr(&a, string_printf(&a,
                                                     "greet :: #library \"" STR_FMT "/lib/greet\";\n"
                                                     "greet_twice :: (x: s32) -> s32 #foreign greet;\n"
                                                     "nope :: () -> s32 #foreign greet;\n"
                                                     "use_nope :: () -> s32 { return nope(); }\n"
                                                     "TWICE :: #run greet_twice(21);\n"
                                                     "NOPE :: #run use_nope();\n"
                                                     "glen :: (s: *u8) -> u64 #foreign greet \"strlen\";\n"
                                                     "LEN :: #run glen(\"abc\");\n"
                                                     "main :: () { }\n",
                                                     STR_ARG(dir)));
    String file = interp_test_library_file(&a, dir, true);
    String expected = string_printf(&a,
                                    "6:9: #run failed: runtime error: 'nope' isn't in greet's dynamic library " STR_FMT
                                    "\n"
                                    "    in use_nope (test.rig:4:25)\n"
                                    "    in #run (test.rig:6:9)\n"
                                    "8:8: #run failed: runtime error: 'strlen' isn't in greet's dynamic library " STR_FMT
                                    "\n"
                                    "    in #run (test.rig:8:8)\n",
                                    STR_ARG(file), STR_ARG(file));
    CHECK_STR(check_source(&a, text), string_cstr(&a, expected));
    arena_free(&a);
}

TEST(interp_library_looks_in_its_own_file) {
    // Two libraries whose files both export value: each procedure's is
    // looked up in its own library's file, never in another the run has
    // loaded, so one's value is 1 and two's is 2, and a function only two
    // exports isn't one's, though two is loaded by then; nor is it a libc
    // procedure's, which no library's file is searched for (spec 10.8).
    Arena a = arena_make();
    String one = interp_test_library_directory(&a, "library_looks_in_its_own_file_one");
    String two = interp_test_library_directory(&a, "library_looks_in_its_own_file_two");
    CHECK(interp_test_build_library(&a, one, "RIG_TEST_EXPORT int value(void) { return 1; }\n"));
    CHECK(interp_test_build_library(&a, two,
                                    "RIG_TEST_EXPORT int value(void) { return 2; }\n"
                                    "RIG_TEST_EXPORT int two_only(void) { return 3; }\n"));
    const char *text = string_cstr(&a, string_printf(&a,
                                                     "one :: #library \"" STR_FMT "/lib/greet\";\n"
                                                     "two :: #library \"" STR_FMT "/lib/greet\";\n"
                                                     "one_value :: () -> s32 #foreign one \"value\";\n"
                                                     "two_value :: () -> s32 #foreign two \"value\";\n"
                                                     "missing :: () -> s32 #foreign one \"two_only\";\n"
                                                     "from_libc :: () -> s32 #foreign libc \"two_only\";\n"
                                                     "ONE :: #run one_value();\n"
                                                     "TWO :: #run two_value();\n"
                                                     "MISSING :: #run missing();\n"
                                                     "FROM_LIBC :: #run from_libc();\n"
                                                     "main :: () { }\n",
                                                     STR_ARG(one), STR_ARG(two)));
    Checked c = check_src(&a, text);
    String expected = string_printf(&a,
                                    "9:12: #run failed: runtime error: 'two_only' isn't in one's dynamic library " STR_FMT
                                    "\n"
                                    "    in #run (test.rig:9:12)\n"
                                    "10:14: #run failed: runtime error: 'two_only' isn't in the C library at compile "
                                    "time\n"
                                    "    in #run (test.rig:10:14)\n",
                                    STR_ARG(interp_test_library_file(&a, one, true)));
    CHECK_STR(sorted_messages(&a, &c), string_cstr(&a, expected));
    CHECK_EQ(global_named(&c, "ONE")->constant, 1u);
    CHECK_EQ(global_named(&c, "TWO")->constant, 2u);
    token_list_free(c.list);
    arena_free(&a);
}

TEST(interp_library_unloadable) {
    // A dynamic file the system can't load, text here, fails the call with
    // the system's reason, which differs between systems: the message is
    // compared up to it.
    Arena a = arena_make();
    String dir = interp_test_library_directory(&a, "library_unloadable");
    CHECK(os_write_file(interp_test_library_file(&a, dir, true), str("not a library\n")));
    const char *text = string_cstr(&a, string_printf(&a,
                                                     "greet :: #library \"" STR_FMT "/lib/greet\";\n"
                                                     "greet_twice :: (x: s32) -> s32 #foreign greet;\n"
                                                     "TWICE :: #run greet_twice(21);\n"
                                                     "main :: () { }\n",
                                                     STR_ARG(dir)));
    String start = string_printf(&a,
                                 "3:10: #run failed: runtime error: #run can't call 'greet_twice': greet's dynamic "
                                 "library " STR_FMT " can't be loaded: ",
                                 STR_ARG(interp_test_library_file(&a, dir, true)));
    String said = check_source(&a, text);
    CHECK(said.count > start.count);
    CHECK_STR(string_slice(said, 0, said.count < start.count ? said.count : start.count), string_cstr(&a, start));
    arena_free(&a);
}

TEST(interp_system_library_failures) {
    // A system library with no file names what was looked for as rig
    // build's message does: the file in Windows' system directory, on macOS
    // the stub in the SDK, or on Linux both names, in each directory glibc is looked for in. A
    // function a system library's file doesn't export names the file the
    // #run loaded, absolute: on Linux libm.so.6, beside libm.so, the linker
    // script a #run can't load, and on macOS the one libm's stub names.
    Arena a = arena_make();
    Library_Host host = library_host_rules(&a);
    const char *system_name = HOST_IS_WINDOWS ? "ntdll" : "m";
    const char *text = string_cstr(&a, string_printf(&a,
                                                     "none :: #system_library \"rig_no_such_library\";\n"
                                                     "f :: () -> s32 #foreign none;\n"
                                                     "F :: #run f();\n"
                                                     "k :: #system_library \"%s\";\n"
                                                     "nope :: () -> s32 #foreign k \"rig_nope\";\n"
                                                     "NOPE :: #run nope();\n"
                                                     "main :: () { }\n",
                                                     system_name));
    String looked = {};
    if (HOST_IS_WINDOWS) {
        looked = string_printf(&a, STR_FMT "\\rig_no_such_library.dll", STR_ARG(host.system_directory));
    } else if (HOST_IS_MACOS) {
        looked = string_printf(&a, "librig_no_such_library.tbd in " STR_FMT "/usr/lib", STR_ARG(host.sdk));
    } else {
        looked = str("librig_no_such_library.so and librig_no_such_library.so.N in ");
        for (s64 i = 0; i < host.linux_directories.count; i++) {
            const char *separator = i == 0 ? "" : i == host.linux_directories.count - 1 ? " and " : ", ";
            looked = string_printf(&a, STR_FMT "%s" STR_FMT, STR_ARG(looked), separator,
                                   STR_ARG(host.linux_directories[i]));
        }
    }
    Library_Files files = {};
    system_library_find(&a, &host, str(system_name), &files);
    CHECK(files.run_file.count > 0);
    String expected = string_printf(&a,
                                    "3:6: #run failed: runtime error: #run can't call 'f': none has no dynamic library "
                                    "here (looked for " STR_FMT ")\n"
                                    "    in #run (test.rig:3:6)\n"
                                    "6:9: #run failed: runtime error: 'rig_nope' isn't in k's dynamic library " STR_FMT
                                    "\n"
                                    "    in #run (test.rig:6:9)\n",
                                    STR_ARG(looked), STR_ARG(files.run_file));
    CHECK_STR(check_source(&a, text), string_cstr(&a, expected));
    array_free(&files.looked);
    array_free(&host.linux_directories);
    arena_free(&a);
}

#ifdef __APPLE__
TEST(interp_framework_failures) {
    // A framework that isn't there names the stub looked for, whole; a
    // function a framework doesn't export names the file the #run loaded.
    Arena a = arena_make();
    Library_Host host = library_host_rules(&a);
    String expected = string_printf(
        &a,
        "3:6: #run failed: runtime error: #run can't call 'f': coco has no dynamic library here (looked for " STR_FMT
        "/System/Library/Frameworks/Coco.framework/Coco.tbd)\n"
        "    in #run (test.rig:3:6)\n"
        "6:9: #run failed: runtime error: 'rig_nope' isn't in cg's dynamic library "
        "/System/Library/Frameworks/CoreGraphics.framework/Versions/A/CoreGraphics\n"
        "    in #run (test.rig:6:9)\n",
        STR_ARG(host.sdk));
    CHECK_STR(check_source(&a, "coco :: #system_framework \"Coco\";\n"
                               "f :: () -> s32 #foreign coco;\n"
                               "F :: #run f();\n"
                               "cg :: #system_framework \"CoreGraphics\";\n"
                               "nope :: () -> s32 #foreign cg \"rig_nope\";\n"
                               "NOPE :: #run nope();\n"
                               "main :: () { }\n"),
              string_cstr(&a, expected));
    array_free(&host.linux_directories);
    arena_free(&a);
}
#endif

TEST(interp_system_library_script_only) {
    // A Linux system library whose libNAME.so is a linker script, with no
    // libNAME.so.N beside it, links, but a #run has no file to load: the
    // message names the script, which was found, and says why it can't be
    // loaded. With neither file, it names what was looked for, and where.
    // Linux's rules, in a directory of the test's own, on either host.
    Arena a = arena_make();
    String dir = interp_test_library_directory(&a, "system_library_script_only");
    Library_Host host = {false, {}, {}};
    array_add(&host.linux_directories, dir);
    String script = path_join(&a, dir, str("libscript.so"));
    CHECK(os_write_file(script, str("/* GNU ld script */\nGROUP ( libscript.so.1 )\n")));
    Ir_Library library = {str("s"), str("script"), true, false};
    Library_Files files = {};
    system_library_find(&a, &host, str("script"), &files);
    String expected = string_printf(&a,
                                    "#run can't call 'f': s's dynamic library " STR_FMT
                                    " can't be loaded: it isn't an ELF file, and there's no libscript.so.N beside it",
                                    STR_ARG(script));
    CHECK_STR(interp_no_run_file(&a, &host, &library, str("f"), &files), string_cstr(&a, expected));
    array_free(&files.looked);
    system_library_find(&a, &host, str("none"), &files);
    expected = string_printf(&a,
                             "#run can't call 'f': s has no dynamic library here (looked for libnone.so and "
                             "libnone.so.N in " STR_FMT ")",
                             STR_ARG(dir));
    CHECK_STR(interp_no_run_file(&a, &host, &library, str("f"), &files), string_cstr(&a, expected));
    array_free(&files.looked);
    array_free(&host.linux_directories);
    arena_free(&a);
}

TEST(interp_no_run_file_on_macos) {
    // A macOS system library whose SDK stub names no file to load: the
    // message names the stub and says what it lacks. macOS's rules, in a
    // directory of the test's own, on any host.
    Arena a = arena_make();
    String dir = interp_test_library_directory(&a, "no_run_file_on_macos");
    Library_Host host = {};
    host.macos = true;
    host.sdk = dir;
    String stub = path_join(&a, path_join(&a, path_join(&a, dir, str("usr")), str("lib")), str("libz.tbd"));
    CHECK(os_make_directories(path_join(&a, path_join(&a, dir, str("usr")), str("lib"))));
    CHECK(os_write_file(stub, str("--- !tapi-tbd\ntbd-version:     4\n")));
    Ir_Library library = {str("z"), str("z"), true, false};
    Library_Files files = {};
    system_library_find(&a, &host, str("z"), &files);
    String expected = string_printf(
        &a, "#run can't call 'f': z's dynamic library " STR_FMT " names no file to load (it has no install-name)",
        STR_ARG(stub));
    CHECK_STR(interp_no_run_file(&a, &host, &library, str("f"), &files), string_cstr(&a, expected));
    array_free(&files.looked);
    arena_free(&a);
}

TEST(interp_no_run_file_without_the_sdk) {
    // On macOS with no SDK no stub was looked for, so a #run says how to
    // get one, as rig build does (choose_linking), for a framework and a
    // system library alike.
    Arena a = arena_make();
    Library_Host host = {};
    host.macos = true;
    host.sdk_error = macos_sdk_message(&a, str("xcrun: error: invalid active developer path"));
    const char *expected = "#run can't call 'f': rig needs Apple's Command Line Tools to link on macOS; install them "
                           "with xcode-select --install (xcrun said: xcrun: error: invalid active developer path)";
    Ir_Library cocoa = {str("cocoa"), str("Cocoa"), true, true};
    Library_Files files = {};
    system_framework_find(&a, &host, str("Cocoa"), &files);
    CHECK_STR(interp_no_run_file(&a, &host, &cocoa, str("f"), &files), expected);
    array_free(&files.looked);
    Ir_Library z = {str("z"), str("z"), true, false};
    system_library_find(&a, &host, str("z"), &files);
    CHECK_STR(interp_no_run_file(&a, &host, &z, str("f"), &files), expected);
    array_free(&files.looked);
    arena_free(&a);
}

#ifndef _WIN32
TEST(interp_system_library_glibc) {
    // On Linux a system library's function that its file doesn't export is
    // looked for in glibc, libc.so.6, the loader and libm.so.6, as the
    // program's linker finds it there (spec 10.8): since glibc 2.34
    // libpthread.so.0 holds none of its functions, pthread_self among them,
    // which are libc.so.6's; m's strlen is libc's too. A name glibc doesn't
    // have either still names the library's file. On macOS m's and
    // pthread's SDK stubs both name libSystem.B.dylib, which has them all.
    Arena a = arena_make();
    Library_Host host = library_host_rules(&a);
    Library_Files files = {};
    system_library_find(&a, &host, str("m"), &files);
    CHECK(files.run_file.count > 0);
    Checked c = check_src(&a, "m :: #system_library \"m\";\n"
                              "pt :: #system_library \"pthread\";\n"
                              "mlen :: (s: *u8) -> u64 #foreign m \"strlen\";\n"
                              "pthread_self :: () -> u64 #foreign pt;\n"
                              "SQRT :: #run sqrt(4.0);\n"
                              "LEN :: #run mlen(\"abc\");\n"
                              "SELF :: #run pthread_self();\n"
                              "sqrt :: (x: float64) -> float64 #foreign m;\n"
                              "main :: () { }\n");
    CHECK_STR(sorted_messages(&a, &c), "");
    CHECK_EQ(global_named(&c, "SQRT")->constant, f64_bits(2.0));
    CHECK_EQ(global_named(&c, "LEN")->constant, 3u);
    CHECK(global_named(&c, "SELF")->constant != 0);
    token_list_free(c.list);
    String expected = string_printf(&a,
                                    "3:9: #run failed: runtime error: 'rig_nope' isn't in m's dynamic library " STR_FMT
                                    "\n"
                                    "    in #run (test.rig:3:9)\n",
                                    STR_ARG(files.run_file));
    CHECK_STR(check_source(&a, "m :: #system_library \"m\";\n"
                               "nope :: () -> s32 #foreign m \"rig_nope\";\n"
                               "NOPE :: #run nope();\n"
                               "main :: () { }\n"),
              string_cstr(&a, expected));
    array_free(&files.looked);
    array_free(&host.linux_directories);
    arena_free(&a);
}
#endif

// ---------------------------------------------------------------------------
// bin/unit-tests --interpret FILE.rig (interpret_mode.cpp), the mode the
// test runner interprets every tests/run program with, run here as a child
// process: a program's exit, or its failure, ends the process.

// .build/tests/interp/NAME.rig holding `text`, written for the mode to run;
// its path.
static String interpret_test_file(Arena *a, const char *name, const char *text) {
    os_make_directory(str(".build"));
    os_make_directory(str(".build/tests"));
    os_make_directory(str(".build/tests/interp"));
    String path = string_printf(a, ".build/tests/interp/%s.rig", name);
    CHECK(os_write_file(path, str(text)));
    return path;
}

// bin/unit-tests --interpret followed by the `count` words of `words`, with
// a minute to finish, its stdout and stderr one pipe when `merged`: what it
// wrote, byte for byte.
static Process_Result interpret_test_raw(Arena *a, const String *words, s64 count, bool merged) {
    Array<String> argv = {};
    array_add(&argv, unit_tests_path(a));
    array_add(&argv, str("--interpret"));
    for (s64 i = 0; i < count; i++) array_add(&argv, words[i]);
    Process_Result r = {};
    bool ran = merged ? os_run_merged(a, argv, {}, 60, &r) : os_run_for(a, argv, {}, 60, &r);
    CHECK(ran);
    CHECK(!r.timed_out);
    array_free(&argv);
    return r;
}

// interpret_test_raw's run without its carriage returns (test_link.cpp's
// without_cr): the interpreted program writes as a compiled one does, in
// text mode, so on Windows each "\n" comes out "\r\n".
static Process_Result interpret_test_run(Arena *a, const String *words, s64 count, bool merged) {
    Process_Result r = interpret_test_raw(a, words, count, merged);
    r.out = without_cr(a, r.out);
    r.err = without_cr(a, r.err);
    return r;
}

TEST(interpret_mode_runs_a_program) {
    Arena a = arena_make();
    String path = interpret_test_file(&a, "hello",
                                      "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                      "main :: () { puts(\"Hello\"); }\n");
    // Byte for byte: stdout is in text mode, as a compiled program's is, so
    // on Windows its "\n" is "\r\n" (unit.cpp's main starts the mode before
    // helper_mode would make it binary).
    Process_Result r = interpret_test_raw(&a, &path, 1, false);
#ifdef _WIN32
    CHECK_STR(r.out, "Hello\r\n");
#else
    CHECK_STR(r.out, "Hello\n");
#endif
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 0);
    arena_free(&a);
}

TEST(interpret_mode_library_declared_elsewhere) {
    // A library declared in a file in another directory than the one rig
    // runs in is that directory's path joined to its string (spec 7.6),
    // found from the directory rig runs in. Run from the repository's root,
    // D/main.rig's #library "lib/greet" is D/lib/greet: its constant's #run
    // and main both call its function, main exiting with 2 x (2 x 21) - 42.
    Arena a = arena_make();
    String dir = interp_test_library_directory(&a, "library_declared_elsewhere");
    CHECK(interp_test_build_library(&a, dir, INTERP_TEST_GREET_C));
    String path = string_printf(&a, STR_FMT "/main.rig", STR_ARG(dir));
    CHECK(os_write_file(path, str("exit :: (status: s32) #foreign libc;\n"
                                  "greet :: #library \"lib/greet\";\n"
                                  "greet_twice :: (x: s32) -> s32 #foreign greet;\n"
                                  "TWICE :: #run greet_twice(21);\n"
                                  "main :: () { exit(greet_twice(TWICE) - 42); }\n")));
    Process_Result r = interpret_test_run(&a, &path, 1, false);
    CHECK_STR(r.out, "");
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 42);
    arena_free(&a);
}

TEST(interpret_mode_command_line) {
    // The words after --interpret are FILE.rig and --no-bounds-checks, in
    // either order, each once, until a --, after which every word is the
    // program's (issue #152); anything else is the usage, with exit status
    // 2. The program reads one past the end of a struct's array, which
    // without the bounds check is the field after it, 42, its exit status.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "unchecked",
                                      "exit :: (status: s32) #foreign libc;\n"
                                      "Holder :: struct { a: [4]int; b: int; }\n"
                                      "main :: () {\n"
                                      "    h : Holder;\n"
                                      "    h.b = 42;\n"
                                      "    i := 4;\n"
                                      "    exit(cast(s32) h.a[i]);\n"
                                      "}\n");
    String flag = str("--no-bounds-checks");
    const char *usage =
        "usage: unit-tests --interpret FILE.rig [--no-bounds-checks] [--c-library PATH]... [-- ARGS...]\n";

    String checked[] = {path};
    Process_Result r = interpret_test_run(&a, checked, 1, false);
    CHECK_STR(r.out, "");
    CHECK_STR(r.err, ".build/tests/interp/unchecked.rig:7:23: runtime error: index 4 is out of bounds (count 4)\n");
    CHECK_EQ(r.exit_code, 101);

    String file_first[] = {path, flag};
    r = interpret_test_run(&a, file_first, 2, false);
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 42);
    String flag_first[] = {flag, path};
    r = interpret_test_run(&a, flag_first, 2, false);
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 42);
    // After --, the flag is the program's argument, not the mode's: the
    // program runs bounds-checked.
    String flag_after_dashes[] = {path, str("--"), flag};
    r = interpret_test_run(&a, flag_after_dashes, 3, false);
    CHECK_STR(r.err, ".build/tests/interp/unchecked.rig:7:23: runtime error: index 4 is out of bounds (count 4)\n");
    CHECK_EQ(r.exit_code, 101);

    String no_file[] = {flag};
    String unknown[] = {path, str("--bogus")};
    String flag_twice[] = {path, flag, flag};
    String two_files[] = {path, str(".build/tests/interp/other.rig")};
    String file_after_dashes[] = {str("--"), path};  // FILE after -- is the program's argument
    struct Words {
        const String *words;
        s64 count;
    };
    Words malformed[] = {{nullptr, 0},    {no_file, 1},   {unknown, 2},
                         {flag_twice, 3}, {two_files, 2}, {file_after_dashes, 2}};
    for (const Words &w : malformed) {
        r = interpret_test_run(&a, w.words, w.count, false);
        CHECK_STR(r.out, "");
        CHECK_STR(r.err, usage);
        CHECK_EQ(r.exit_code, 2);
    }

    // A file that can't be read: exit status 1, and why, from the system.
    // The system's wording varies, so the line is held to its shape: the
    // prefix, then some text, then the line break.
    String missing = str(".build/tests/interp/missing.rig");
    remove(string_cstr(&a, missing));
    r = interpret_test_run(&a, &missing, 1, false);
    const char *cannot = "unit-tests: error: cannot read '.build/tests/interp/missing.rig': ";
    s64 n = (s64)strlen(cannot);
    CHECK(r.err.count > n + 1);
    CHECK_STR(string_slice(r.err, 0, r.err.count < n ? r.err.count : n), cannot);
    CHECK_EQ(r.err.count ? r.err.data[r.err.count - 1] : 0, '\n');
    CHECK_STR(r.out, "");
    CHECK_EQ(r.exit_code, 1);
    arena_free(&a);
}

TEST(interpret_mode_loads_c_libraries) {
    // --c-library PATH, any number of times, before FILE or after it but
    // not after a --, loads each library before anything is read, for the
    // program's foreign procedures to be found in after the C library's
    // (spec 10.8): a system library by its bare name loads, and the program
    // runs. One that can't be loaded is said, exit status 1, and the
    // program doesn't run, nor is read; --c-library with no path, or an
    // empty one, is the usage. Which library a foreign procedure is found
    // in, the C library first and then each in order, is the runner's to
    // check: it builds libraries to load (c_libraries_test).
    Arena a = arena_make();
    String path = interpret_test_file(&a, "libraries",
                                      "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                      "main :: () { puts(\"ran\"); }\n");
    String option = str("--c-library");
#ifdef _WIN32
    String system = str("kernel32.dll");
#else
    String system = str(HOST_IS_MACOS ? "libm.dylib" : "libm.so.6");
#endif
    String twice[] = {path, option, system, option, system};
    Process_Result r = interpret_test_run(&a, twice, 5, false);
    CHECK_STR(r.out, "ran\n");
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 0);
    // Before FILE too, as the mode's words come in any order.
    String option_first[] = {option, system, path};
    r = interpret_test_run(&a, option_first, 3, false);
    CHECK_STR(r.out, "ran\n");
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 0);
    // After --, --c-library and its path are the program's arguments, not
    // the mode's: nothing is loaded, and the program runs.
    String option_after_dashes[] = {path, str("--"), option, str(".build/tests/interp/no-such-library")};
    r = interpret_test_run(&a, option_after_dashes, 4, false);
    CHECK_STR(r.out, "ran\n");
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 0);

    String missing[] = {path, option, str(".build/tests/interp/no-such-library")};
    r = interpret_test_run(&a, missing, 3, false);
    const char *cannot = "unit-tests: error: cannot load '.build/tests/interp/no-such-library': ";
    s64 n = (s64)strlen(cannot);
    CHECK(r.err.count > n + 1);
    CHECK_STR(string_slice(r.err, 0, r.err.count < n ? r.err.count : n), cannot);
    CHECK_EQ(r.err.count ? r.err.data[r.err.count - 1] : 0, '\n');
    CHECK_STR(r.out, "");
    CHECK_EQ(r.exit_code, 1);
    // Loaded before FILE is read: with no FILE either, the library is
    // said, alone.
    String loaded_first[] = {str(".build/tests/interp/no-such-file.rig"), option,
                             str(".build/tests/interp/no-such-library")};
    Process_Result first = interpret_test_run(&a, loaded_first, 3, false);
    CHECK_STR(first.err, string_cstr(&a, r.err));
    CHECK_STR(first.out, "");
    CHECK_EQ(first.exit_code, 1);

    const char *usage =
        "usage: unit-tests --interpret FILE.rig [--no-bounds-checks] [--c-library PATH]... [-- ARGS...]\n";
    String no_path[] = {path, option};
    String empty_path[] = {path, option, str("")};
    r = interpret_test_run(&a, no_path, 2, false);
    CHECK_STR(r.err, usage);
    CHECK_EQ(r.exit_code, 2);
    r = interpret_test_run(&a, empty_path, 3, false);
    CHECK_STR(r.err, usage);
    CHECK_EQ(r.exit_code, 2);
    arena_free(&a);
}

TEST(interpret_mode_reads_a_utf8_path) {
    // FILE is read as rig build reads it, in UTF-8 (os_arguments): on
    // Windows, main's own argv is in the ANSI code page, which can't name
    // every file and isn't UTF-8 (test_os.cpp's os_arguments_are_utf8).
    // This file's name, ação 日本, is one it can't name: 日本 is in no
    // Western code page. Its runtime error names the file as given.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "a\xC3\xA7\xC3\xA3o \xE6\x97\xA5\xE6\x9C\xAC",  // ação 日本
                                      "main :: () {\n"
                                      "    zero := 0;\n"
                                      "    n := 1 / zero;\n"
                                      "}\n");
    Process_Result r = interpret_test_run(&a, &path, 1, false);
    CHECK_STR(r.out, "");
    CHECK_STR(r.err,
              ".build/tests/interp/a\xC3\xA7\xC3\xA3o \xE6\x97\xA5\xE6\x9C\xAC.rig:3:12: runtime error: division by zero\n");
    CHECK_EQ(r.exit_code, 101);
    arena_free(&a);
}

TEST(interpret_mode_passes_the_words_after_dashes) {
    // Issue #152: main is given argv[0], FILE as given, then every word
    // after --, as it is, an empty one, --no-bounds-checks and a second --
    // included, in UTF-8; each is followed by a zero byte its count doesn't
    // include. With no --, or nothing after it, the program has FILE alone.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "arguments",
                                      "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                      "main :: () {\n"
                                      "    printf(\"%d\\n\", cast(s32) __command_line_arguments.count);\n"
                                      "    for __command_line_arguments { printf(\"[%s] %d\\n\", it.data, cast(s32) "
                                      "it.data[it.count]); }\n"
                                      "}\n");
    String words[] = {path, str("--"), str("one"), str("two words"), str(""), str("--no-bounds-checks"), str("--"),
                      str("W\xC3\xB6rld \xE6\x97\xA5\xE6\x9C\xAC")};
    Process_Result r = interpret_test_run(&a, words, 8, false);
    CHECK_STR(r.out, "7\n"
                     "[.build/tests/interp/arguments.rig] 0\n"
                     "[one] 0\n"
                     "[two words] 0\n"
                     "[] 0\n"
                     "[--no-bounds-checks] 0\n"
                     "[--] 0\n"
                     "[W\xC3\xB6rld \xE6\x97\xA5\xE6\x9C\xAC] 0\n");
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 0);

    const char *alone = "1\n[.build/tests/interp/arguments.rig] 0\n";
    r = interpret_test_run(&a, words, 1, false);
    CHECK_STR(r.out, alone);
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 0);
    r = interpret_test_run(&a, words, 2, false);
    CHECK_STR(r.out, alone);
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 0);
    arena_free(&a);
}

#ifdef _WIN32
TEST(windows_interpret_mode_splits_a_command_line_as_a_compiled_program) {
    // Issue #205: given the same words on its command line, a program gets
    // the same arguments interpreted as compiled, test_os.cpp's tricky ones
    // too, which shell32's CommandLineToArgvW would split otherwise. Each
    // run's command line is given to CreateProcessW exactly, as no argv
    // that os_run quotes can say it.
    Arena a = arena_make();
    const char *text = "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                       "main :: () {\n"
                       "    for 1..__command_line_arguments.count - 1 {\n"
                       "        printf(\"[%s]\\n\", __command_line_arguments[it].data);\n"
                       "    }\n"
                       "}\n";
    String program = link_module(&a, lower_with_preload(&a, text), "split-arguments-test");
    if (program.count) {
        String out = {};
        CHECK_EQ(run_command_line(&a, program_command_line(&a, program, L"", TRICKY_WORDS), "split-compiled", &out), 0);
        CHECK_STR(without_cr(&a, out), TRICKY_ARGUMENTS);
    }
    String path = interpret_test_file(&a, "split_arguments", text);
    wchar_t *options = to_wide(&a, string_printf(&a, " --interpret " STR_FMT " --", STR_ARG(path)));
    String out = {};
    CHECK_EQ(run_command_line(&a, program_command_line(&a, unit_tests_path(&a), options, TRICKY_WORDS),
                              "split-interpreted", &out),
             0);
    CHECK_STR(without_cr(&a, out), TRICKY_ARGUMENTS);
    arena_free(&a);
}
#endif

TEST(interpret_mode_exit) {
    // C's exit ends the process, the mode's, with its status, and flushes
    // what printf wrote before it.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "exit",
                                      "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                      "exit :: (status: s32) #foreign libc;\n"
                                      "main :: () {\n"
                                      "    printf(\"before %d\\n\", 7);\n"
                                      "    exit(7);\n"
                                      "    printf(\"after\\n\");\n"
                                      "}\n");
    Process_Result r = interpret_test_run(&a, &path, 1, false);
    CHECK_STR(r.out, "before 7\n");
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 7);
    arena_free(&a);
}

TEST(interpret_mode_flushes_before_failing) {
    // stdout and stderr one pipe, as a compiled program's are in
    // runner.cpp's merged_output_test: what printf wrote comes out before
    // the runtime error, which is the program's own panic text.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "fail",
                                      "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                      "main :: () {\n"
                                      "    printf(\"before\\n\");\n"
                                      "    zero := 0;\n"
                                      "    n := 1 / zero;\n"
                                      "}\n");
    Process_Result r = interpret_test_run(&a, &path, 1, true);
    CHECK_STR(r.out, "before\n.build/tests/interp/fail.rig:5:12: runtime error: division by zero\n");
    CHECK_EQ(r.exit_code, 101);
    arena_free(&a);
}

TEST(interpret_mode_keeps_output_when_c_crashes) {
    // C that crashes the compiler (issue #264): strlen reading address 16
    // faults, and abort ends the process. stdout is a pipe, so fully
    // buffered: what printf wrote before is still in C's buffer when the
    // crash comes, and comes out only because the crash hook
    // (os_flush_streams_on_crash, which interp_new installs) flushes it
    // first. The process still dies of the crash itself, with the status
    // it had without the hook. The interpreter's thunk is on the stack when
    // C faults, so on Windows the exception reaches the top-level filter
    // through the thunk's unwind information.
    //
    // No crash dialog waits for a click on Windows, and no core file lands
    // in the repository on Linux (where `ulimit -c` allows one): the
    // children inherit both settings, set here for the test's length and
    // then put back, so that a later crash of bin/unit-tests itself still
    // leaves its dialog, its report or its core file (--crash-after-two-hooks
    // sets them in the child, for itself; these children are --interpret's,
    // which has no such setting). Only the soft core limit is lowered: the
    // hard one, once lowered, couldn't be raised again.
#ifdef _WIN32
    UINT error_mode = GetErrorMode();
    SetErrorMode(error_mode | SEM_NOGPFAULTERRORBOX);
#else
    struct rlimit core = {};
    getrlimit(RLIMIT_CORE, &core);
    struct rlimit no_core = {0, core.rlim_max};
    setrlimit(RLIMIT_CORE, &no_core);
#endif
    Arena a = arena_make();
    String crash = interpret_test_file(&a, "crash",
                                       "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                       "strlen :: (s: *u8) -> u64 #foreign libc;\n"
                                       "main :: () {\n"
                                       "    printf(\"kept\\n\");\n"
                                       "    n := strlen(cast(*u8) 16);\n"
                                       "}\n");
    Process_Result r = interpret_test_run(&a, &crash, 1, false);
    CHECK_STR(r.out, "kept\n");
    CHECK_STR(r.err, "");
#ifdef _WIN32
    CHECK_EQ(r.exit_code, (s32)EXCEPTION_ACCESS_VIOLATION);
#else
    CHECK_EQ(r.exit_code, 128 + SIGSEGV);
#endif

    // abort: once the hook's SIGABRT handler returns, the Universal C
    // Runtime's ends the process with a fail-fast (0xC0000409, as with no
    // handler); on Linux the hook raises SIGABRT again, now with its
    // default action.
    String aborts = interpret_test_file(&a, "abort",
                                        "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                        "abort :: () #foreign libc;\n"
                                        "main :: () {\n"
                                        "    printf(\"kept\\n\");\n"
                                        "    abort();\n"
                                        "}\n");
    r = interpret_test_run(&a, &aborts, 1, false);
    CHECK_STR(r.out, "kept\n");
#ifdef _WIN32
    CHECK_EQ(r.exit_code, (s32)0xC0000409);

    // A C function given an invalid argument, fclose(null), calls the C
    // runtime's invalid-parameter handler, whose default ends the process
    // with a fail-fast, the same 0xC0000409, raising no exception and no
    // SIGABRT: the hook's own handler flushes first.
    String invalid = interpret_test_file(&a, "invalid",
                                         "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                         "fclose :: (f: *void) -> s32 #foreign libc;\n"
                                         "main :: () {\n"
                                         "    printf(\"kept\\n\");\n"
                                         "    r := fclose(null);\n"
                                         "    printf(\"lost\\n\");\n"
                                         "}\n");
    r = interpret_test_run(&a, &invalid, 1, false);
    CHECK_STR(r.out, "kept\n");
    CHECK_EQ(r.exit_code, (s32)0xC0000409);
#else
    CHECK_EQ(r.exit_code, 128 + SIGABRT);

    // Each signal the hook catches, sent with raise, as C may send one:
    // nothing sends it again once the handler returns, as a fault is
    // repeated and abort raises again, so the hook raises it itself, and
    // the process dies of it, its output flushed, rather than going on to
    // print "lost" and exit 0. Then the same signal sent with kill, to the
    // whole process rather than to the thread that runs the program: the
    // thread os_run_on_stack waits in blocks it, so it is the program's
    // thread that takes it, and nothing after kill runs. Linux only: there
    // a program's raise is the compiler's own C library's, the one the
    // hook is installed in, while on Windows it is ucrtbase.dll's, whose
    // signals are its own.
    const int crashes[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
    for (int crash : crashes) {
        char name[32], text[256];
        snprintf(name, sizeof name, "raise%d", crash);
        snprintf(text, sizeof text,
                 "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                 "raise :: (sig: s32) -> s32 #foreign libc;\n"
                 "main :: () {\n"
                 "    printf(\"kept\\n\");\n"
                 "    r := raise(%d);\n"
                 "    printf(\"lost\\n\");\n"
                 "}\n",
                 crash);
        String raises = interpret_test_file(&a, name, text);
        r = interpret_test_run(&a, &raises, 1, false);
        CHECK_STR(r.out, "kept\n");
        CHECK_EQ(r.exit_code, 128 + crash);

        snprintf(name, sizeof name, "kill%d", crash);
        snprintf(text, sizeof text,
                 "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                 "getpid :: () -> s32 #foreign libc;\n"
                 "kill :: (pid: s32, sig: s32) -> s32 #foreign libc;\n"
                 "main :: () {\n"
                 "    printf(\"kept\\n\");\n"
                 "    r := kill(getpid(), %d);\n"
                 "    printf(\"lost\\n\");\n"
                 "}\n",
                 crash);
        String kills = interpret_test_file(&a, name, text);
        r = interpret_test_run(&a, &kills, 1, false);
        CHECK_STR(r.out, "kept\n");
        CHECK_EQ(r.exit_code, 128 + crash);
    }
#endif
    arena_free(&a);
#ifdef _WIN32
    SetErrorMode(error_mode);
#else
    setrlimit(RLIMIT_CORE, &core);
#endif
}

// The programs below give C a Rig procedure's address as an integer, which
// a C call doesn't look at. The declarations take three lines.
static const char *INTERP_TEST_ADDRESS =
    "Holder :: struct { f: (a: *void, b: *void) -> s32 #c_call; }\n"
    "called :: (a: *void, b: *void) -> s32 #c_call { return 0; }\n"
    "address :: () -> u64 { h: Holder; h.f = called; return (cast(*u64) *h).*; }\n";

TEST(interp_c_that_calls_a_rig_procedure_fails_the_call) {
    // C's qsort calls the procedure (issue #212): the run fails at the call
    // of qsort, and the interpreter goes on: the next run's C calls work,
    // in both C runtimes on Windows. The range's last address (the 65,536
    // and the 16 written out, the spec's numbers), which is no procedure's
    // here, fails the same way.
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a, string_cstr(&a, string_printf(&a,
                                "%s"
                                "qsort :: (base: *void, count: u64, size: u64, compare: u64) #foreign libc;\n"
                                "abs :: (x: s32) -> s32 #foreign libc;\n"
                                "getpid :: () -> s32 #foreign libc \"%s\";\n"
                                "sorts :: () { n := int.[3, 1, 2]; qsort(n.data, 3, 8, address()); }\n"
                                "last : u64;\n"
                                "no_procedure :: () { n := int.[3, 1, 2]; qsort(n.data, 3, 8, last); }\n"
                                "works :: () -> bool { return abs(-5) == 5 && getpid() > 0; }\n"
                                "main :: () { }\n",
                                INTERP_TEST_ADDRESS, HOST_IS_WINDOWS ? "_getpid" : "getpid")));
    Interp *in = interp_new(m);
    for (int i = 0; i < 100; i++) {
        interp_test_fails_at(in, m, "sorts", &a, INTERP_TEST_REFUSED, 7, 35);
        *(u64 *)interp_global(in, interp_test_global(m, "last")) = interp_proc_address(in, 0) + 16 * 65535;
        interp_test_fails_at(in, m, "no_procedure", &a, INTERP_TEST_REFUSED, 9, 42);
        CHECK_EQ(interp_test_value_in(&a, in, m, "works"), 1);
    }
    interp_free(in);
    arena_free(&a);
}

TEST(interpret_mode_c_calls_a_rig_procedure_outside_a_call) {
    // On a thread C made, and as the process ends: no call of the run's is
    // to blame, so the process ends with a line on stderr and status 1,
    // what the program printed kept. exit called by the program is such a
    // call: the run fails there, and the process ends though the C library
    // still holds the lock exit took. So it does when C faulted in fwrite,
    // the procedure being what handles a fault, though the stream stays
    // locked by a thread that has ended. When Rig code itself faults, no C
    // is running, though calls of C returned before: no call fails, and
    // none that returned is gone back to. Before issue #212's fix the
    // process crashed in each; a lock waited for would run into
    // interpret_test_raw's time limit.
    const char *ended = "rig: error: C called a Rig procedure on another thread, from a signal, or as the compiler "
                        "ended; a Rig procedure can't be passed to C at compile time, for now\n";
    struct {
        const char *name, *text;
        s32 line;  // of the call that fails, at column 5; 0 for `ended`
    } cases[] = {
#ifdef _WIN32
        {"called_on_thread",
         "CreateThread :: (security: *void, stack: u64, start: u64, data: *void, flags: u32, id: *u32) -> *void "
         "#foreign libc;\n"
         "WaitForSingleObject :: (handle: *void, ms: u32) -> u32 #foreign libc;\n"
         "main :: () {\n"
         "    printf(\"kept\\n\");\n"
         "    WaitForSingleObject(CreateThread(null, 0, address(), null, 0, null), 0xFFFF_FFFF);\n"
         "    printf(\"lost\\n\");\n"
         "}\n",
         0},
        {"called_in_fwrite",
         "AddVectoredExceptionHandler :: (first: u32, handler: u64) -> *void #foreign libc;\n"
         "fopen :: (path: *u8, mode: *u8) -> *void #foreign libc;\n"
         "fwrite :: (data: *void, size: u64, count: u64, file: *void) -> u64 #foreign libc;\n"
         "main :: () {\n"
         "    printf(\"kept\\n\");\n"
         "    f := fopen(\"NUL\", \"wb\");\n"
         "    AddVectoredExceptionHandler(1, address());\n"
         "    fwrite(cast(*void) 16, 1, 100, f);\n"
         "    printf(\"lost\\n\");\n"
         "}\n",
         12},
        {"called_in_rig_code",
         "AddVectoredExceptionHandler :: (first: u32, handler: u64) -> *void #foreign libc;\n"
         "main :: () {\n"
         "    printf(\"kept\\n\");\n"
         "    AddVectoredExceptionHandler(1, address());\n"
         "    x := (cast(*int) 16).*;\n"
         "    printf(\"lost\\n\");\n"
         "}\n",
         0},
#else
        {"called_on_thread",
         "pthread_create :: (thread: *u64, options: *void, start: u64, data: *void) -> s32 #foreign libc;\n"
         "pthread_join :: (thread: u64, result: *void) -> s32 #foreign libc;\n"
         "main :: () {\n"
         "    printf(\"kept\\n\");\n"
         "    t : u64;\n"
         "    pthread_create(*t, null, address(), null);\n"
         "    pthread_join(t, null);\n"
         "    printf(\"lost\\n\");\n"
         "}\n",
         0},
        // SIGSEGV is 11 on Linux and macOS, and what address 16 raises.
        {"called_in_fwrite",
#ifdef __APPLE__
         "C_Sigaction :: struct { handler: u64; mask: u32; flags: s32; }\n"
#else
         "C_Sigaction :: struct { handler: u64; mask: [16]u64; flags: s32; pad: s32; restorer: *void; }\n"
#endif
         "sigaction :: (signal: s32, action: *C_Sigaction, old: *C_Sigaction) -> s32 #foreign libc;\n"
         "fopen :: (path: *u8, mode: *u8) -> *void #foreign libc;\n"
         "fwrite :: (data: *void, size: u64, count: u64, file: *void) -> u64 #foreign libc;\n"
         "main :: () {\n"
         "    printf(\"kept\\n\");\n"
         "    f := fopen(\"/dev/null\", \"wb\");\n"
         "    action : C_Sigaction;\n"
         "    action.handler = address();\n"
         "    sigaction(11, *action, null);\n"
         "    fwrite(cast(*void) 16, 1, 100, f);\n"
         "    printf(\"lost\\n\");\n"
         "}\n",
         15},
        {"called_in_rig_code",
#ifdef __APPLE__
         "C_Sigaction :: struct { handler: u64; mask: u32; flags: s32; }\n"
#else
         "C_Sigaction :: struct { handler: u64; mask: [16]u64; flags: s32; pad: s32; restorer: *void; }\n"
#endif
         "sigaction :: (signal: s32, action: *C_Sigaction, old: *C_Sigaction) -> s32 #foreign libc;\n"
         "main :: () {\n"
         "    printf(\"kept\\n\");\n"
         "    action : C_Sigaction;\n"
         "    action.handler = address();\n"
         "    sigaction(11, *action, null);\n"
         "    x := (cast(*int) 16).*;\n"
         "    printf(\"lost\\n\");\n"
         "}\n",
         0},
#endif
        {"called_at_end",
         "atexit :: (f: u64) -> s32 #foreign libc;\n"
         "main :: () {\n"
         "    atexit(address());\n"
         "    printf(\"kept\\n\");\n"
         "}\n",
         0},
        {"called_in_exit",
         "atexit :: (f: u64) -> s32 #foreign libc;\n"
         "exit :: (status: s32) #foreign libc;\n"
         "main :: () {\n"
         "    printf(\"kept\\n\");\n"
         "    atexit(address());\n"
         "    exit(3);\n"
         "    printf(\"lost\\n\");\n"
         "}\n",
         10},
    };
    Arena a = arena_make();
    for (auto c : cases) {
        String text = string_printf(&a, "%sprintf :: (format: *u8, ..) -> s32 #foreign libc;\n%s", INTERP_TEST_ADDRESS,
                                    c.text);
        String path = interpret_test_file(&a, c.name, string_cstr(&a, text));
        Process_Result r = interpret_test_run(&a, &path, 1, false);
        CHECK_STR(r.out, "kept\n");
        String failed = string_printf(&a, STR_FMT ":%d:5: runtime error: %s\n", STR_ARG(path), c.line,
                                      INTERP_TEST_REFUSED);
        CHECK_STR(r.err, c.line ? string_cstr(&a, failed) : ended);
        CHECK_EQ(r.exit_code, c.line ? 101 : 1);
    }
    arena_free(&a);
}

#ifndef _WIN32
TEST(interp_a_signals_handler_that_is_a_rig_procedure) {
    // sigaction is given the handler in a struct (issue #212). raise runs it
    // at once, in the C call: the run fails there, twice, as the signal,
    // blocked while its handler runs, is no longer blocked after, nor is
    // one the action's mask adds. One this thread blocked before the run
    // still is. SIGUSR2, which the run blocks and raises first, comes as
    // the first handler's C is left: were it to come later, outside the C
    // call, it would end the process.
    struct sigaction before = {}, second_before = {};
    sigaction(SIGUSR1, nullptr, &before);
    sigaction(SIGUSR2, nullptr, &second_before);
    sigset_t window, mask_before;
    sigemptyset(&window);
    sigaddset(&window, SIGWINCH);
    pthread_sigmask(SIG_BLOCK, &window, &mask_before);
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a, string_cstr(&a, string_printf(&a,
                                "C_Sigaction :: struct { handler: (signal: s32) #c_call; %s }\n"
                                "sigaction :: (signal: s32, action: *C_Sigaction, old: *C_Sigaction) -> s32 "
                                "#foreign libc;\n"
                                "raise :: (signal: s32) -> s32 #foreign libc;\n"
                                "pthread_sigmask :: (how: s32, set: *void, old: *void) -> s32 #foreign libc;\n"
                                "on_signal :: (signal: s32) #c_call { }\n"
                                "raises :: () {\n"
                                "    action : C_Sigaction;\n"
                                "    action.handler = on_signal;\n"
                                "    action.%s = %d;\n"
                                "    sigaction(%d, *action, null);\n"
                                "    sigaction(%d, *action, null);\n"
                                "    pthread_sigmask(%d, *action.mask, null);\n"
                                "    raise(%d);\n"
                                "    raise(%d);\n"
                                "}\n"
                                "main :: () { }\n",
#ifdef __APPLE__
                                "mask: u32; flags: s32;", "mask",
#else
                                "mask: [16]u64; flags: s32; pad: s32; restorer: *void;", "mask[0]",
#endif
                                1 << (SIGUSR2 - 1), SIGUSR1, SIGUSR2, SIG_BLOCK, SIGUSR2, SIGUSR1)));
    Interp *in = interp_new(m);
    for (int i = 0; i < 2; i++) {
        interp_test_fails_at(in, m, "raises", &a, INTERP_TEST_REFUSED, 14, 5);
        sigset_t blocked;
        pthread_sigmask(SIG_BLOCK, nullptr, &blocked);
        CHECK(!sigismember(&blocked, SIGUSR1));
        CHECK(!sigismember(&blocked, SIGUSR2));
        CHECK(sigismember(&blocked, SIGWINCH));
    }
    interp_free(in);
    arena_free(&a);
    sigaction(SIGUSR1, &before, nullptr);
    sigaction(SIGUSR2, &second_before, nullptr);
    pthread_sigmask(SIG_SETMASK, &mask_before, nullptr);
}
#endif

#ifndef _WIN32
TEST(interp_a_run_puts_back_the_signals_it_blocked) {
    // The waiting thread blocks every signal (os_run_on_stack), so one the
    // run's thread went on blocking would stay blocked for the whole
    // process: Ctrl+C wouldn't stop rig for the rest of its work. Here a run
    // blocks SIGINT and ends, then one does and fails. Within a run it's
    // blocked, as the second call of pthread_sigmask, in the same run, sees.
    // One this thread blocked before the runs still is.
    sigset_t window, mask_before;
    sigemptyset(&window);
    sigaddset(&window, SIGWINCH);
    pthread_sigmask(SIG_BLOCK, &window, &mask_before);
    Arena a = arena_make();
    Ir_Module *m = lower_source(&a, string_cstr(&a, string_printf(&a,
                                "Signal_Set :: struct { bits: [16]u64; }\n"
                                "sigemptyset :: (set: *Signal_Set) -> s32 #foreign libc;\n"
                                "sigaddset :: (set: *Signal_Set, signal: s32) -> s32 #foreign libc;\n"
                                "sigismember :: (set: *Signal_Set, signal: s32) -> s32 #foreign libc;\n"
                                "pthread_sigmask :: (how: s32, set: *Signal_Set, old: *Signal_Set) -> s32 "
                                "#foreign libc;\n"
                                "blocks :: () -> bool {\n"
                                "    set : Signal_Set;\n"
                                "    now : Signal_Set;\n"
                                "    sigemptyset(*set);\n"
                                "    sigaddset(*set, %d);\n"
                                "    pthread_sigmask(%d, *set, null);\n"
                                "    pthread_sigmask(%d, null, *now);\n"
                                "    return sigismember(*now, %d) == 1;\n"
                                "}\n"
                                "zero := 0;\n"
                                "fails :: () { blocks(); x := 1 / zero; }\n"
                                "main :: () { }\n",
                                SIGINT, SIG_BLOCK, SIG_BLOCK, SIGINT)));
    Interp *in = interp_new(m);
    for (int i = 0; i < 2; i++) {
        if (i == 0) CHECK_EQ(interp_test_value_in(&a, in, m, "blocks"), 1);
        else interp_test_fails_at(in, m, "fails", &a, "division by zero", 16, 32);
        sigset_t blocked;
        pthread_sigmask(SIG_BLOCK, nullptr, &blocked);
        CHECK(!sigismember(&blocked, SIGINT));
        CHECK(sigismember(&blocked, SIGWINCH));
    }
    interp_free(in);
    arena_free(&a);
    pthread_sigmask(SIG_SETMASK, &mask_before, nullptr);
}
#endif

TEST(interpret_mode_leaves_c_output_buffered) {
    // A call of the compiler's own copy of a C function, printf here,
    // flushes nothing, not even with a library loaded (--c-library), which
    // interp_call_c once did so that output survived a crash, now the crash
    // hook's work: printf's "a" stays in stdout's buffer, a pipe's, so
    // fully buffered. On Linux and macOS write is the same C library as
    // printf's, and nothing is flushed before it either, so "b", written to
    // the descriptor itself, past that buffer, comes out at once: "ba", the
    // "a" flushed only at exit. On Windows a call of any other C function,
    // kernel32.dll's GetStdHandle here, has the compiler's stdout flushed
    // first (os_before_c_call), so "a" goes out before WriteFile's "b":
    // "ab". So on Windows "ab" doesn't tell whether printf's call flushed;
    // the second program, below, is what checks that interp_call_c flushes
    // nothing before a call of the compiler's own copy, on both hosts.
    Arena a = arena_make();
#ifdef _WIN32
    const char *text = "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                       "GetStdHandle :: (which: s32) -> *void #foreign libc;\n"
                       "WriteFile :: (handle: *void, data: *u8, count: u32, written: *u32, overlapped: *void) "
                       "-> s32 #foreign libc;\n"
                       "main :: () {\n"
                       "    printf(\"a\");\n"
                       "    written : u32;\n"
                       "    r := WriteFile(GetStdHandle(-11), \"b\", 1, *written, null);\n"
                       "}\n";
    String system = str("kernel32.dll");
    const char *expected = "ab";
#else
    const char *text = "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                       "write :: (fd: s32, data: *u8, count: u64) -> s64 #foreign libc;\n"
                       "main :: () {\n"
                       "    printf(\"a\");\n"
                       "    r := write(1, \"b\", 1);\n"
                       "}\n";
    String system = str(HOST_IS_MACOS ? "libm.dylib" : "libm.so.6");
    const char *expected = "ba";
#endif
    String path = interpret_test_file(&a, "buffered", text);
    String words[] = {path, str("--c-library"), system};
    Process_Result r = interpret_test_run(&a, words, 3, false);
    CHECK_STR(r.out, expected);
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 0);

    // printf and _Exit are both the compiler's own copies, and _Exit
    // flushes no stream, so "a", left in stdout's buffer, is lost: any
    // flush before a call of an own copy would let it out.
    String exits = interpret_test_file(&a, "buffered_exit",
                                       "printf :: (format: *u8, ..) -> s32 #foreign libc;\n"
                                       "_Exit :: (status: s32) #foreign libc;\n"
                                       "main :: () {\n"
                                       "    printf(\"a\");\n"
                                       "    _Exit(0);\n"
                                       "}\n");
    String exit_words[] = {exits, str("--c-library"), system};
    r = interpret_test_run(&a, exit_words, 3, false);
    CHECK_STR(r.out, "");
    CHECK_STR(r.err, "");
    CHECK_EQ(r.exit_code, 0);
    arena_free(&a);
}

TEST(interpret_mode_failure_without_a_panic) {
    // A failure that isn't the program's panic, the stack running out, is
    // written as a runtime error would be, at its innermost frame: the call
    // that didn't fit.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "overflow",
                                      "down :: (n: int) -> int {\n"
                                      "    return down(n + 1) + 1;\n"
                                      "}\n"
                                      "main :: () { down(0); }\n");
    Process_Result r = interpret_test_run(&a, &path, 1, false);
    CHECK_STR(r.out, "");
    CHECK_STR(r.err, ".build/tests/interp/overflow.rig:2:5: runtime error: stack overflow\n");
    CHECK_EQ(r.exit_code, 101);
    arena_free(&a);
}

TEST(interpret_mode_failure_before_main) {
    // A failure before main starts, a global's relocation to a C function
    // the C library doesn't have, has no frame: it names the file alone.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "nowhere",
                                      "nowhere_at_all :: () #foreign libc;\n"
                                      "f : () #c_call = nowhere_at_all;\n"
                                      "main :: () { }\n");
    Process_Result r = interpret_test_run(&a, &path, 1, false);
    CHECK_STR(r.out, "");
    CHECK_STR(r.err,
              ".build/tests/interp/nowhere.rig: runtime error: 'nowhere_at_all' isn't in the C library at compile "
              "time\n");
    CHECK_EQ(r.exit_code, 101);
    arena_free(&a);
}

TEST(interpret_mode_runs_a_program_of_several_files) {
    // A program that #loads another file runs as rig build would build it,
    // the loaded file's declarations with the main file's (load_program),
    // and a failure in the loaded file names it by its path from the main
    // file's: the division's panic, whose text the lowering wrote, and the
    // stack running out, whose message names the innermost frame's file by
    // the mode's copy of the files' paths.
    Arena a = arena_make();
    interpret_test_file(&a, "loaded_helper",
                        "divide :: (n: int) -> int {\n"
                        "    zero := 0;\n"
                        "    return n / zero;\n"
                        "}\n"
                        "down :: (n: int) -> int {\n"
                        "    return down(n + 1) + 1;\n"
                        "}\n");
    String divides = interpret_test_file(&a, "loads_divide",
                                         "#load \"loaded_helper.rig\";\n"
                                         "main :: () { divide(1); }\n");
    Process_Result r = interpret_test_run(&a, &divides, 1, false);
    CHECK_STR(r.out, "");
    CHECK_STR(r.err, ".build/tests/interp/loaded_helper.rig:3:14: runtime error: division by zero\n");
    CHECK_EQ(r.exit_code, 101);

    String overflows = interpret_test_file(&a, "loads_down",
                                           "#load \"loaded_helper.rig\";\n"
                                           "main :: () { down(0); }\n");
    r = interpret_test_run(&a, &overflows, 1, false);
    CHECK_STR(r.out, "");
    CHECK_STR(r.err, ".build/tests/interp/loaded_helper.rig:6:5: runtime error: stack overflow\n");
    CHECK_EQ(r.exit_code, 101);
    arena_free(&a);
}

TEST(interpret_mode_reports_a_programs_errors) {
    // A program that doesn't check isn't run, nor are its top-level #runs
    // (spec 7.8), so nothing is printed: its diagnostics, as rig build
    // prints them, and exit status 1.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "broken",
                                      "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                      "#run puts(\"must not print\");\n"
                                      "main :: () { putz(\"hi\"); }\n");
    Process_Result r = interpret_test_run(&a, &path, 1, false);
    CHECK_STR(r.out, "");
    CHECK_STR(r.err,
              ".build/tests/interp/broken.rig:3:14: error: unknown identifier 'putz'\n"
              "    main :: () { putz(\"hi\"); }\n"
              "                 ^\n");
    CHECK_EQ(r.exit_code, 1);
    arena_free(&a);
}

TEST(interpret_mode_reports_a_failed_top_level_run) {
    // A top-level #run that fails is the program's error, as in rig build:
    // its diagnostic, with its frame, then exit status 1, and main isn't
    // run. In one pipe, what the run printed comes out before it.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "run_fails",
                                      "puts :: (s: *u8) -> s32 #foreign libc;\n"
                                      "#run { puts(\"the run's line\"); a : [1]int; i := 2; a[i] = 0; }\n"
                                      "main :: () { puts(\"main must not run\"); }\n");
    const char *failure =
        ".build/tests/interp/run_fails.rig:2:1: error: #run failed: runtime error: index 2 is out of bounds (count 1)\n"
        "    #run { puts(\"the run's line\"); a : [1]int; i := 2; a[i] = 0; }\n"
        "    ^\n"
        "    in #run (.build/tests/interp/run_fails.rig:2:53)\n";
    Process_Result r = interpret_test_run(&a, &path, 1, false);
    CHECK_STR(r.out, "the run's line\n");
    CHECK_STR(r.err, failure);
    CHECK_EQ(r.exit_code, 1);
    r = interpret_test_run(&a, &path, 1, true);
    CHECK_STR(r.out, string_cstr(&a, string_printf(&a, "the run's line\n%s", failure)));
    CHECK_EQ(r.exit_code, 1);

    // A later top-level run that calls C's exit ends the mode there, with
    // its status: the diagnostics found by then are printed as it ends
    // (diag_print_at_exit), after what the runs printed.
    path = interpret_test_file(&a, "run_fails_then_exits",
                               "puts :: (s: *u8) -> s32 #foreign libc;\n"
                               "exit :: (status: s32) #foreign libc;\n"
                               "#run { puts(\"the run's line\"); a : [1]int; i := 2; a[i] = 0; }\n"
                               "#run { puts(\"before exit\"); exit(3); }\n"
                               "main :: () { puts(\"main must not run\"); }\n");
    r = interpret_test_run(&a, &path, 1, true);
    CHECK_STR(r.out, "the run's line\n"
                     "before exit\n"
                     ".build/tests/interp/run_fails_then_exits.rig:3:1: error: #run failed: runtime error: index 2 is out "
                     "of bounds (count 1)\n"
                     "    #run { puts(\"the run's line\"); a : [1]int; i := 2; a[i] = 0; }\n"
                     "    ^\n"
                     "    in #run (.build/tests/interp/run_fails_then_exits.rig:3:53)\n");
    CHECK_EQ(r.exit_code, 3);
    arena_free(&a);
}

#ifdef _WIN32
TEST(interpret_mode_prints_exit_diagnostics_outside_the_runs_locale) {
    // Issue #273, spec 10.8: the compiler's own work never sees the C
    // locale a run sets, the diagnostics a run's exit prints included
    // (diag_print_at_exit). The run sets "de-DE", whose code page is 1252,
    // then calls exit on the compiler's thread, still in the run's locale.
    // On a console, the C runtime converts what is written in a locale
    // other than "C" from the locale's code page to the console's, UTF-8
    // here, so the é of the diagnostic's source line, two UTF-8 bytes, came
    // out as the two characters 1252 gives them, "Ã©". A pipe or a file
    // gets the bytes as they are, so only a console shows it: the mode runs
    // in one of its own, without a window, under --console-capture
    // (unit.cpp), which writes back what the console shows.
    Arena a = arena_make();
    String path = interpret_test_file(&a, "exit_in_a_locale",
                                      "setlocale :: (category: s32, locale: *u8) -> *u8 #foreign libc;\n"
                                      "exit :: (status: s32) #foreign libc;\n"
                                      "bad : u8 = 300; // caf\xC3\xA9\n"
                                      "stop :: () -> int { setlocale(0, \"de-DE\"); exit(3); return 0; }\n"
                                      "Y :: #run stop();\n"
                                      "main :: () {}\n");
    String shown_path = str(".build/tests/interp/exit_in_a_locale.console");
    os_remove_tree(shown_path);
    const wchar_t *line = program_command_line(
        &a, unit_tests_path(&a),
        to_wide(&a, string_printf(&a, " --console-capture " STR_FMT, STR_ARG(shown_path))),
        to_wide(&a, string_printf(&a, " --interpret " STR_FMT, STR_ARG(path))));
    // CreateProcessW may write into the command line it's given.
    s64 length = (s64)wcslen(line);
    wchar_t *writable = arena_new_array<wchar_t>(&a, length + 1);
    memcpy(writable, line, (size_t)(length + 1) * sizeof(wchar_t));
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process = {};
    BOOL started = CreateProcessW(nullptr, writable, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                  &startup, &process);
    CHECK(started);
    if (started) {
        if (WaitForSingleObject(process.hProcess, 120000) != WAIT_OBJECT_0) {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, INFINITE);
        }
        DWORD code = 1;
        GetExitCodeProcess(process.hProcess, &code);
        CHECK_EQ(code, 0);
        CloseHandle(process.hProcess);
        CloseHandle(process.hThread);
    }
    String shown = {};
    CHECK(os_read_file(&a, shown_path, &shown));
    CHECK_STR(shown, ".build/tests/interp/exit_in_a_locale.rig:3:12: error: 300 doesn't fit in 'u8'\n"
                     "    bad : u8 = 300; // caf\xC3\xA9\n"
                     "               ^\n"
                     "exit 3\n");
    arena_free(&a);
}
#endif
