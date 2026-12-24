// thunk.cpp: the call thunks, and the entries that stand for Rig procedures
// (see thunk.h).
//
// Every name here starts with Thunk_ or thunk_, but the assembly's
// rig_thunk_call and rig_thunk_entries: in the unity build, the files
// around this one have static names of their own that would collide. Those
// two aren't static but global symbols of the executable, which the linker
// sees beside the C library's and LLVM's, so they carry rig_ to stay clear
// of theirs.
//
// rig_thunk_call is written in assembly, as a file-scope asm statement: the
// compiler passes its text to its assembler as it is, into the same object
// file, so no build script changes. It isn't a naked C++ function, since
// clang gives a naked function no Windows unwind information, and a
// debugger or a crash report walking the stack through the thunk needs it.
// So each thunk declares its own: .seh_* directives on Windows, .cfi_* on
// Linux, saying where it saved what, so an unwinder can step from the C
// function, through the thunk, to the interpreter that called it.
//
// Both thunks do much the same, in the same order:
//   1. save rbp and rbx, the two callee-saved registers they use, and set
//      rbp to the stack pointer: rbx holds the Thunk_Call across the call,
//      rbp the frame the stack pointer is restored from;
//   2. pad the stack by 8 bytes when the stack arguments are an even
//      number, so the stack is 16-aligned at the call, as both conventions
//      require;
//   3. push the stack arguments, the last first, so the first ends at the
//      lowest address; one push at a time touches the stack in order, so a
//      Windows guard page is never jumped over, however many there are;
//   4. on Windows, leave the 32 bytes of shadow space below them;
//   5. load the argument registers, call, and store rax, xmm0, rdx and
//      xmm1, all four whatever the function returns;
//   6. restore the stack pointer from rbp, and rbx and rbp from the stack.
// They differ in step 1's order. Windows' unwind codes ask for the frame
// register to be set after the pushes, so the unwinder can find them from
// it: Windows pushes both and then sets rbp, so rbp is the stack pointer to
// restore. SysV's call frame information could describe either order, and
// it uses the usual frame-pointer chain: it sets rbp between the two
// pushes, so rbp points at the caller's saved rbp with the return address
// above it, and a tool that walks the stack by frame pointers, not by the
// call frame information, steps through the thunk too. The stack pointer
// to restore is then rbp - 8, where rbx was saved.
//
// The 16-alignment: the call that entered the thunk pushed its return
// address, so rsp was 8 past a multiple of 16 on entry, and the two saves
// leave it so again. An odd number of 8-byte pushes then makes it a
// multiple of 16; an even number needs the 8 bytes of padding first.
// (Windows' 32 bytes of shadow space keep it so.)
//
// The arm64 thunk (macOS) does the same with its own instructions: it saves
// x19 and x20 and the frame record (x29 and the return address in x30),
// which macOS requires every function to keep, with x29 pointing at it;
// lowers sp by the stack arguments rounded up to 16 bytes; copies them in,
// the last word first; loads x0 to x7, v0 to v7 and x8; calls; stores x0,
// x1 and v0 to v3; and restores sp from x29, then the saves.

#include "thunk.h"

#if THUNK_ARM64
static_assert(offsetof(Thunk_Call, target) == 0);
static_assert(offsetof(Thunk_Call, ints) == 8);
static_assert(offsetof(Thunk_Call, floats) == 72);
static_assert(offsetof(Thunk_Call, stack) == 136);
static_assert(offsetof(Thunk_Call, stack_count) == 144);
static_assert(offsetof(Thunk_Call, x8) == 152);
static_assert(offsetof(Thunk_Call, x0) == 160);
static_assert(offsetof(Thunk_Call, x1) == 168);
static_assert(offsetof(Thunk_Call, v) == 176);
#else
static_assert(offsetof(Thunk_Call, target) == 0);
static_assert(offsetof(Thunk_Call, ints) == 8);
static_assert(offsetof(Thunk_Call, floats) == 56);
static_assert(offsetof(Thunk_Call, stack) == 120);
static_assert(offsetof(Thunk_Call, stack_count) == 128);
static_assert(offsetof(Thunk_Call, vector_count) == 136);
static_assert(offsetof(Thunk_Call, rax) == 144);
static_assert(offsetof(Thunk_Call, xmm0) == 152);
static_assert(offsetof(Thunk_Call, rdx) == 160);
static_assert(offsetof(Thunk_Call, xmm1) == 168);
#endif

#ifdef _WIN32

// The Windows x64 thunk. On entry rcx is the Thunk_Call.
//
// A function with unwind information on Windows has a prologue the unwinder
// can undo, declared with .seh_* directives right after each instruction:
// .seh_pushreg for each register pushed, .seh_setframe for the frame
// register (rbp, which then holds rsp as it was after the pushes, so the
// unwinder finds them from rbp wherever rsp has gone since), and
// .seh_endprologue. The epilogue must be the form the unwinder recognises:
// `leaq offset(%rbp), %rsp`, the pops in the reverse order, `retq`.
asm(R"asm(
    .text
    .globl rig_thunk_call
    .def rig_thunk_call; .scl 2; .type 32; .endef   # an external function, for the COFF symbol table
    .p2align 4
rig_thunk_call:
    .seh_proc rig_thunk_call      # the function starts: its unwind information follows
    pushq %rbp                    # save the caller's rbp
    .seh_pushreg %rbp             # unwind: rbp was pushed here
    pushq %rbx                    # and its rbx
    .seh_pushreg %rbx             # unwind: rbx was pushed here
    movq %rsp, %rbp               # rbp: the stack pointer to come back to
    .seh_setframe %rbp, 0         # unwind: rbp holds rsp as it was after the pushes
    .seh_endprologue              # the prologue ends: the unwinder undoes everything above
    movq %rcx, %rbx               # rbx: the Thunk_Call, kept across the call
    movq 128(%rbx), %rcx          # rcx: stack_count
    testq $1, %rcx
    jnz 1f                        # an odd number of stack arguments aligns the stack by itself
    subq $8, %rsp                 # an even number needs 8 bytes of padding
1:  movq 120(%rbx), %rax          # rax: stack, the stack arguments
    testq %rcx, %rcx
    jz 3f                         # none
2:  pushq -8(%rax,%rcx,8)         # push stack[rcx - 1]: the last first
    decq %rcx
    jnz 2b
3:  subq $32, %rsp                # the shadow space: the callee may save rcx, rdx, r8, r9 there
    movq 56(%rbx), %xmm0          # floats[0..3]: the first four arguments' xmm registers
    movq 64(%rbx), %xmm1
    movq 72(%rbx), %xmm2
    movq 80(%rbx), %xmm3
    movq 8(%rbx), %rcx            # ints[0..3]: the first four arguments' integer registers
    movq 16(%rbx), %rdx
    movq 24(%rbx), %r8
    movq 32(%rbx), %r9
    callq *(%rbx)                 # call target
    movq %rax, 144(%rbx)          # rax: an integer or pointer result
    movq %xmm0, 152(%rbx)         # xmm0: a float result
    movq %rdx, 160(%rbx)          # rdx and xmm1: nothing Windows returns in, kept as on SysV
    movq %xmm1, 168(%rbx)
    leaq 0(%rbp), %rsp            # drop the shadow space, the stack arguments and the padding
    popq %rbx                     # restore the caller's rbx
    popq %rbp                     # and rbp
    retq                          # back to the caller, rsp as on entry
    .seh_endproc                  # the function ends
)asm");

#elif defined(__x86_64__)

// The System V AMD64 thunk. On entry rdi is the Thunk_Call.
//
// Unwind information on Linux is DWARF call frame information, declared
// with .cfi_* directives after each instruction that changes it: where the
// canonical frame address (the stack pointer before the call that entered
// the function) is now, as a register and an offset, and where each saved
// register is, as an offset from it.
asm(R"asm(
    .text
    .globl rig_thunk_call
    .type rig_thunk_call, @function
    .p2align 4
rig_thunk_call:
    .cfi_startproc                # the frame address is rsp + 8: the return address is on the stack
    pushq %rbp                    # save the caller's rbp
    .cfi_def_cfa_offset 16        # now rsp + 16
    .cfi_offset %rbp, -16         # rbp is saved 16 below it
    movq %rsp, %rbp               # rbp: the frame, at the saved rbp, the return address above it
    .cfi_def_cfa_register %rbp    # the frame address is rbp + 16 from here on, wherever rsp goes
    pushq %rbx                    # save the caller's rbx
    .cfi_offset %rbx, -24         # 24 below the frame address
    movq %rdi, %rbx               # rbx: the Thunk_Call, kept across the call
    movq 128(%rbx), %rcx          # rcx: stack_count
    testq $1, %rcx
    jnz 1f                        # an odd number of stack arguments aligns the stack by itself
    subq $8, %rsp                 # an even number needs 8 bytes of padding
1:  movq 120(%rbx), %rax          # rax: stack, the stack arguments
    testq %rcx, %rcx
    jz 3f                         # none
2:  pushq -8(%rax,%rcx,8)         # push stack[rcx - 1]: the last first
    decq %rcx
    jnz 2b
3:  movq 56(%rbx), %xmm0          # floats[0..7]: the float arguments' registers, in order
    movq 64(%rbx), %xmm1
    movq 72(%rbx), %xmm2
    movq 80(%rbx), %xmm3
    movq 88(%rbx), %xmm4
    movq 96(%rbx), %xmm5
    movq 104(%rbx), %xmm6
    movq 112(%rbx), %xmm7
    movq 8(%rbx), %rdi            # ints[0..5]: the integer arguments' registers, in order
    movq 16(%rbx), %rsi
    movq 24(%rbx), %rdx
    movq 32(%rbx), %rcx
    movq 40(%rbx), %r8
    movq 48(%rbx), %r9
    movq 136(%rbx), %rax          # al: how many xmm registers hold arguments, for a variadic callee
    callq *(%rbx)                 # call target
    movq %rax, 144(%rbx)          # rax: an integer or pointer result
    movq %xmm0, 152(%rbx)         # xmm0: a float result
    movq %rdx, 160(%rbx)          # rdx: a struct's second integer piece
    movq %xmm1, 168(%rbx)         # xmm1: a struct's second float piece
    leaq -8(%rbp), %rsp           # drop the stack arguments and the padding, back to the saved rbx
    popq %rbx                     # restore the caller's rbx
    popq %rbp                     # and rbp
    .cfi_def_cfa %rsp, 8          # the frame address is rsp + 8 again
    retq                          # back to the caller, rsp as on entry
    .cfi_endproc                  # the function ends
    .size rig_thunk_call, .-rig_thunk_call

    # The code needs no executable stack. The linker makes the stack
    # executable when an object file lacks a .note.GNU-stack section. clang
    # emits one for every object file it compiles, this thunk's included;
    # the thunk says it as well, as an assembly file must, so it stays
    # right if it is ever moved into one.
    .pushsection .note.GNU-stack, "", @progbits
    .popsection
)asm");

#elif THUNK_ARM64

// The arm64 thunk, for Apple's AAPCS64. On entry x0 is the Thunk_Call.
//
// Unwind information on macOS is DWARF call frame information too, which
// the assembler turns into the compact form where it can: .cfi_* after each
// instruction that changes it. Mach-O names a C symbol with a leading _.
// The saves are as clang lays out a function's: x19 and x20 as a pair, the
// frame record above them, x29 pointing at it, so the frame address is
// x29 + 16.
asm(R"asm(
    .text
    .globl _rig_thunk_call
    .p2align 2
_rig_thunk_call:
    .cfi_startproc                // the frame address is sp: nothing is on the stack yet
    stp x20, x19, [sp, #-32]!     // save the caller's x19, and x20 beside it, as a pair
    .cfi_def_cfa_offset 32        // now sp + 32
    .cfi_offset w19, -24          // x19 is saved 24 below it
    .cfi_offset w20, -32          // and x20 32 below
    stp x29, x30, [sp, #16]       // the frame record: the caller's x29, and the return address
    .cfi_offset w30, -8
    .cfi_offset w29, -16
    add x29, sp, #16              // x29: the frame record
    .cfi_def_cfa w29, 16          // the frame address is x29 + 16 from here on, wherever sp goes
    mov x19, x0                   // x19: the Thunk_Call, kept across the call
    ldr x9, [x19, #144]           // x9: stack_count, the stack arguments' words
    add x10, x9, #1
    and x10, x10, #-2             // rounded up to an even number: sp stays 16-aligned
    sub sp, sp, x10, lsl #3
    ldr x11, [x19, #136]          // x11: stack, the stack arguments
    cbz x9, 2f                    // none
1:  sub x9, x9, #1                // the last word first, so the stack is touched from the top down
    ldr x10, [x11, x9, lsl #3]
    str x10, [sp, x9, lsl #3]
    cbnz x9, 1b
2:  ldp d0, d1, [x19, #72]        // floats[0..7]: the float arguments' registers, in order
    ldp d2, d3, [x19, #88]
    ldp d4, d5, [x19, #104]
    ldp d6, d7, [x19, #120]
    ldp x0, x1, [x19, #8]         // ints[0..7]: the integer arguments' registers, in order
    ldp x2, x3, [x19, #24]
    ldp x4, x5, [x19, #40]
    ldp x6, x7, [x19, #56]
    ldr x8, [x19, #152]           // x8: where C writes an aggregate result
    ldr x9, [x19]
    blr x9                        // call target
    stp x0, x1, [x19, #160]       // x0 and x1: an integer result, or a struct's integer pieces
    stp d0, d1, [x19, #176]       // v0 to v3: a float result, or an HFA's floats
    stp d2, d3, [x19, #192]
    sub sp, x29, #16              // drop the stack arguments, back to the saves
    .cfi_def_cfa wsp, 32          // the frame address is sp + 32 again
    ldp x29, x30, [sp, #16]       // restore the caller's x29 and the return address
    ldp x20, x19, [sp], #32       // and x19 and x20
    .cfi_def_cfa_offset 0         // sp as on entry
    ret                           // back to the caller
    .cfi_endproc                  // the function ends
)asm");

// On another processor (Linux on arm64) there's no thunk: the interpreter
// refuses a C call there (interp_call_c).

#endif

// The Rig procedures' entries (thunk.h): 65,536 jumps, 1 MB of code, all to
// the one after the last, which goes on to rig_c_called_rig as if C had
// called it. They use no stack and touch no register, so they need no
// unwind information.
#ifdef __APPLE__
#define THUNK_SYMBOL(name) "_" name
#else
#define THUNK_SYMBOL(name) name
#endif
#ifdef __aarch64__
#define THUNK_JUMP "b "
#else
#define THUNK_JUMP "jmp "
#endif
asm("    .text\n"
    "    .globl " THUNK_SYMBOL("rig_thunk_entries") "\n"
    "    .p2align 4\n"
    THUNK_SYMBOL("rig_thunk_entries") ":\n"
    "    .rept 65536\n"
    "    " THUNK_JUMP "1f\n"
    "    .p2align 4\n"
    "    .endr\n"
    "1:  " THUNK_JUMP THUNK_SYMBOL("rig_c_called_rig") "\n");

#if THUNK_ARM64

// The bytes a value of IR type `type` takes on the stack on macOS, where
// each takes its own size: an i1 or i8 1, an i16 2, an i32 or f32 4, any
// other 8.
static s64 thunk_size(Ir_Type type) {
    switch (type) {
    case IR_I1:
    case IR_I8: return 1;
    case IR_I16: return 2;
    case IR_I32:
    case IR_F32: return 4;
    default: return 8;
    }
}

// Puts v's low `size` bytes on the stack at the next offset from *offset
// aligned to `align`, the bytes skipped 0, and moves *offset past them.
// The stack grows a word at a time, each new one 0.
static void thunk_stack_put(Array<u64> *stack, s64 *offset, s64 align, u64 v, s64 size) {
    s64 at = (*offset + align - 1) / align * align;
    while (stack->count * 8 < at + size) array_add(stack, (u64)0);
    memcpy((u8 *)stack->data + at, &v, (size_t)size);
    *offset = at + size;
}

#endif

#ifndef _WIN32

// An s8 or s16 argument sign-extended to the whole register or 8-byte
// stack slot. The backend marks such a parameter signext on Linux and
// macOS (llvm_backend.cpp's extension_attribute), as clang does, and
// clang-built code relies on it: a callee may use the 32-bit register as it
// is. An
// unsigned one is zero-extended already, being canonical. (v ^ sign) - sign
// copies the top bit up in unsigned arithmetic, as interp.cpp's
// interp_signed does.
static u64 thunk_widen(u64 v, Ir_Type type, Ir_Ext ext) {
    if (ext != IR_EXT_SIGN || (type != IR_I8 && type != IR_I16)) return v;
    u64 sign = type == IR_I8 ? 0x80 : 0x8000;
    return (v ^ sign) - sign;
}

#endif

void thunk_place(Thunk_Call *call, const Thunk_Argument *args, s64 count, Array<u64> *stack) {
    memset(call->ints, 0, sizeof call->ints);
    memset(call->floats, 0, sizeof call->floats);
    stack->count = 0;
#if THUNK_ARM64
    // Integers and floats counted apart, eight registers each; once a kind's
    // run out, its arguments go on the stack in order, each at its own
    // size's alignment and taking only its size. Every variadic argument
    // goes on the stack, at an 8-aligned offset, in 8 bytes, whatever
    // registers are free: C's va_arg reads it there. A narrow signed integer
    // is widened, which Apple's convention asks of the caller (to 32 bits;
    // all 64 here). A struct by value is its pieces, or a ptr to a copy
    // (C_PASS_REFERENCE): never a byval. The pieces C takes as one, a block
    // (an HFA's floats, or a struct's two i64s), go in that many registers
    // of their kind in a row when that many are left; otherwise on the stack
    // whole, packed at their own size, and that kind's registers are all
    // used up: no later argument of it takes one. The sret pointer goes in
    // x8 and takes none of x0 to x7.
    call->x8 = 0;
    s64 ints = 0, floats = 0, offset = 0;
    for (s64 i = 0; i < count; i++) {
        const Thunk_Argument *arg = &args[i];
        RIG_ASSERT(arg->byval == 0);
        bool is_float = ir_is_float(arg->type);
        u64 v = is_float ? arg->value : thunk_widen(arg->value, arg->type, arg->ext);
        if (arg->sret) {
            call->x8 = v;
        } else if (arg->variadic) {
            thunk_stack_put(stack, &offset, 8, v, 8);
        } else if (arg->block > 0) {
            RIG_ASSERT(i + arg->block <= count);
            s64 *used = is_float ? &floats : &ints;
            u64 *regs = is_float ? call->floats : call->ints;
            for (s64 k = i; k < i + arg->block; k++) RIG_ASSERT(ir_is_float(args[k].type) == is_float);
            if (*used + arg->block <= 8) {
                for (s64 k = i; k < i + arg->block; k++) regs[(*used)++] = args[k].value;
            } else {
                *used = 8;
                for (s64 k = i; k < i + arg->block; k++) {
                    s64 size = thunk_size(args[k].type);
                    thunk_stack_put(stack, &offset, size, args[k].value, size);
                }
            }
            i += arg->block - 1;
        } else if (is_float && floats < 8) {
            call->floats[floats++] = v;
        } else if (!is_float && ints < 8) {
            call->ints[ints++] = v;
        } else {
            s64 size = thunk_size(arg->type);
            thunk_stack_put(stack, &offset, size, v, size);
        }
    }
#elif defined(_WIN32)
    // By position: argument i < 4 in the i-th integer register, or the i-th
    // xmm register for a float. A float goes in both: a variadic callee
    // (printf) reads it from the integer register, a fixed parameter from
    // the xmm one, and the thunk doesn't know which this is. A narrow
    // integer's upper bits are the callee's to ignore, so canonical values
    // go as they are. A struct is never byval here: C passes one of 1, 2, 4
    // or 8 bytes as an integer and any other as a ptr to a copy (c_abi.h).
    for (s64 i = 0; i < count; i++) {
        const Thunk_Argument *arg = &args[i];
        RIG_ASSERT(arg->byval == 0);
        if (i < 4) {
            call->ints[i] = arg->value;
            if (ir_is_float(arg->type)) call->floats[i] = arg->value;
        } else {
            array_add(stack, arg->value);
        }
    }
#else
    call->vector_count = 0;
    // Integers and floats counted apart: each takes the next register of
    // its kind while there is one, and the stack once they run out, in the
    // order of the arguments, whatever kind went there before. A byval
    // argument's bytes go on the stack at once, 8 to a slot, in that same
    // order, taking no register: the classifier sent the struct there
    // because its pieces didn't fit, or it is over 16 bytes, and C reads it
    // from its place among the stack arguments. Rig has no type aligned
    // above 8, so no slot needs padding before it.
    s64 ints = 0, floats = 0;
    for (s64 i = 0; i < count; i++) {
        const Thunk_Argument *arg = &args[i];
        if (arg->byval > 0) {
            const u8 *bytes = (const u8 *)(uintptr_t)arg->value;
            for (s64 at = 0; at < arg->byval; at += 8) {
                u64 slot = 0;
                memcpy(&slot, bytes + at, (size_t)(arg->byval - at < 8 ? arg->byval - at : 8));
                array_add(stack, slot);
            }
        } else if (ir_is_float(arg->type)) {
            if (floats < 8) {
                call->floats[floats++] = arg->value;
            } else {
                array_add(stack, arg->value);
            }
        } else {
            u64 v = thunk_widen(arg->value, arg->type, arg->ext);
            if (ints < 6) {
                call->ints[ints++] = v;
            } else {
                array_add(stack, v);
            }
        }
    }
    call->vector_count = (u64)floats;
#endif
    call->stack = stack->data;
    call->stack_count = (u64)stack->count;
}

// A result's canonical bits from the register it came back in, of IR type
// `type`. The callee sets only its result's own bits, on both conventions:
// a narrow integer's, leaving the bits above it undefined, and an f32's,
// the register's low 32. (clang marks an s8 or s16 result signext on SysV,
// but the ABI doesn't ask the callee to widen it, and LLVM's x86-64 backend
// doesn't.) So every narrow integer is masked here; a bool is 0 or 1 in
// al, so the register & 1.
static u64 thunk_bits(u64 reg, Ir_Type type) {
    switch (type) {
    case IR_VOID: break;
    case IR_I1: return reg & 1;
    case IR_I8: return reg & 0xFF;
    case IR_I16: return reg & 0xFFFF;
    case IR_I32:
    case IR_F32: return reg & 0xFFFFFFFF;
    case IR_I64:
    case IR_PTR:
    case IR_F64: return reg;
    }
    RIG_ASSERT(!"not a result's IR type");
    return 0;
}

void thunk_results(Thunk_Call *call, const Ir_Param *results, s64 count, u64 *out) {
    // The registers of each kind in the order C fills them: a struct's
    // first integer piece in rax and its second in rdx, its first float
    // piece in xmm0 and its second in xmm1, whichever kind comes first
    // (SysV's {double, long} is xmm0 then rax). A lone result is rax or
    // xmm0, on both conventions. On macOS: x0 and x1, and v0 to v3, an
    // HFA's floats.
#if THUNK_ARM64
    u64 ints[] = {call->x0, call->x1};
    u64 floats[] = {call->v[0], call->v[1], call->v[2], call->v[3]};
#else
    u64 ints[] = {call->rax, call->rdx};
    u64 floats[] = {call->xmm0, call->xmm1};
#endif
    RIG_ASSERT(count >= 0 && count <= THUNK_MAX_RESULTS);
    s64 next_int = 0, next_float = 0;
    for (s64 i = 0; i < count; i++) {
        Ir_Type type = results[i].type;
        bool is_float = ir_is_float(type);
        RIG_ASSERT(is_float ? next_float < (s64)(sizeof floats / sizeof floats[0])
                            : next_int < (s64)(sizeof ints / sizeof ints[0]));
        u64 reg = is_float ? floats[next_float++] : ints[next_int++];
        out[i] = thunk_bits(reg, type);
    }
}
