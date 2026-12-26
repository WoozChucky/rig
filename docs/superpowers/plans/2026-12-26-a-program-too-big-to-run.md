# A program too big to run isn't built (issue #438) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `rig build` refuses a program whose variables take more than its system can run, with an error of Rig's own at the largest of them, exit code 1 and no executable. Today it says nothing, or prints LLVM's or the linker's words, and may exit with 0.

**Architecture:** Both limits are found where the program is made, not in the checker. LLVM says which procedure's frame is too large, through a diagnostic handler that looks up the procedure and its largest variable. The data is summed before the object is written, and what only the linker knows is read from its result: a Windows or macOS executable's size in memory, or Linux's `out of range`.

**Tech Stack:** C++ (`src/llvm_backend.*`, `src/driver.cpp`, `src/lower.cpp`, `src/ir.h`, `src/base.cpp`), the unit tests, one program in `tests/errors` and one in `tests/build`.

**Spec:** `docs/rig-spec.md` 9.4 (new text); 3.11, 9.3, 10.1 and 10.8 (a line or a sentence each).

**Prototype:** the whole change, tests and spec included, was built against main at f891481f and gave the results below. It isn't in the repository. The code here is the prototype's, without its longer comments: what they say is in the facts and decisions, and the implementer writes them. It differs in one thing, found wrong when the plan was checked: how `take_diagnostic` finds the procedure (Fact 19).

**Since then:** a Mac ran the implementation, and macOS's limit became the size of the program in memory, as Windows' is (the facts of macOS below). The tasks' code still has the prototype's limit there, how far code reaches.

## Global Constraints

- A program that runs today is still built, to the same executable, in the same time. The two exceptions are under Limits.
- `rig check`, the editor and `rig lsp-check` say what they said.
- One mistake gives one error. A build with an error of these leaves no executable.
- Comments are full sentences, wrapped like their neighbours. Lines are at most 120 characters: the prototype's unit tests have five longer, to wrap. Only `tests/build/data_too_big` has expected output per system, with the runner's `expected.windows.err`, `expected.linux.err` and `expected.macos.err`.

## Facts (main at f891481f)

**Windows, the whole program**

1. **The limit is an image of 0x77000000 bytes, 1,996,488,704.** In a program whose code and other data take 84 KB, `g: [1996402520]u8` gives a `SizeOfImage` of exactly that and runs. (They hold the compiler's own path, so another checkout's differ by a few pages: `main :: () { g[0] = 1; }` built by C:\dev\rig's takes 1996414808.) One byte more gives 0x77001000, and Windows says `%1 is not a valid Win32 application`. The PE format limits an image to 2 GiB; the published kernel source has the exact number, `MM_SIZE_OF_LARGEST_IMAGE`. The linker checks neither.
2. Everything in the image counts: 1,000 globals of 3 MB, initialised or zeroed data, constants, a C object's variables. All build with exit 0 on main.
3. From 4,294,967,295 bytes on, the section's 32-bit size wraps in the object LLVM writes. (When several objects' variables add up to as much, `lld-link` refuses them: `section larger than 4 GiB: .data`.) The program then *starts*, and crashes with 0xc0000005 when it uses the variable.
4. With `--optimize` an unneeded global is gone, so a program with a 3 GB one runs. It must still be accepted.

**Linux, the whole program**

5. **There is no limit on one zeroed variable.** One of 3e9, 2^32 or 5e9 bytes, last in the program, runs and reads and writes both ends. Only its *start* must be within 2 GiB of the code, as an element's address is worked out in 64 bits.
6. A variable used *after* 2 GiB of zeroed ones can't be reached. The linker fails with `relocation R_X86_64_PC32 out of range`, a page of its words, and exit 1. `#import "Basic"` has such variables, so the issue's 3 GB global fails there and runs without it.
7. **More than 2 GiB of initialised data links and doesn't run.** The table C calls go through comes after `.data`, and the linker doesn't check that distance: at 0x90000000 it exits with 0 and the program crashes at its first C call, at 0x70000000 it runs. So none can depend on it. Such data is also written whole to the object and the executable: a `struct { n: int; b: [1000000000000]u8; }` with `n = 1` asks for a terabyte of disk. Constants don't add to it: they come before the code, which reaches 2 GiB either way, so 1.2 GB of each runs. Those that hold an address are after it, with the variables.

**macOS (arm64)**

- *Measured* on one Mac, macOS 26.6.2. A program with one zeroed `[N]u8` global of 2147483648 bytes or more builds with exit 0 and aborts as it starts: `dyld cache '(null)' not loaded: syscall to map cache into shared region failed`, then `Library not loaded: /usr/lib/libSystem.B.dylib`. The order of the globals changes nothing, and a C program Apple's `cc` builds does the same. A smaller one depends on the run. By the size of the whole program, from 0x100000000 to the end of `__LINKEDIT`, of 2013546320 bytes none of 3000 runs failed, of 2040268624 none of 5837, of 2050279248 none of 5809, of 2056275792 (87.0 MiB short of 0x180000000) none of 5789; with N = 2060000000, about 83 MiB short, 6 of 400 did. In 5000 starts the program was loaded evenly between 0 and 79.98 MiB past 0x100000000.
- *Inferred*, documented nowhere: the system's libraries are mapped at 0x180000000 or a little above, and the whole program has to fit before them, wherever it was loaded. The load address alone doesn't explain where the failures begin: something else, perhaps `dyld`, takes a few MiB more. So the limit is 0x78000000, 2013265920: those 2 GiB, less 128 MiB, about 41 MiB more than what never failed.
- *From documentation:* a Mach-O file's `LC_SEGMENT_64` commands give each segment's address and size, `__TEXT` first after `__PAGEZERO`, and `__LINKEDIT` last. `ld64.lld` 23.1.5, run on Linux, writes them so.

**Frames, every system**

8. LLVM warns only from 4 GiB: `stack frame size (...) exceeds limit`, exit 0. On the stack the system gives by default, no program with such a local gets past its start.
9. **From 2 GiB LLVM's code is wrong, silently.** On Linux with `ulimit -s unlimited`, a local of 2,147,483,516 bytes gives the right answers, and one of 2,147,483,716 doesn't: `x[i] = 3` is compiled as `x[0] = 3`. LLVM replaces the index register with the part of the offset that doesn't fit a signed 32-bit number.
10. The size LLVM reports leaves out the 128 bytes of the red zone, so 2^31 - 128 is the largest frame that is sure. The largest local the prototype accepts, 2,147,483,416 bytes, gives the right answers at both ends and in between, in a procedure that calls others and in one that doesn't.
11. A call's result, an argument's copy, a literal and an `Any`'s copy are `IR_LOCAL`s, as variables are, so the frame's size counts them. So do procedures `--optimize` inlines: two with 1.5 GB each make one frame of 3 GB, with no warning on main.
12. A struct of 4 GiB or more passed as C does is refused on Linux by LLVM's verifier: `huge 'byval' arguments are unsupported`, three times, exit 1.

**Compile-time code**

13. A `#run`'s local past the interpreter's 8 MB is `#run failed: runtime error: stack overflow`, at once, whatever its size. That needs no change.
14. **A `#run`'s global takes the machine's memory**, as the arena zeroes it with `memset`. One of 3e9 bytes takes 1.5 s and 2.9 GB, one of 1e10 4.8 s and 9.8 GB. One of 1e11 took 46 s and 100 GB on Windows. With `calloc` instead they take 0.00 s and 13 MB on Linux, the pages the run uses. On Windows `calloc` changes nothing, as the one rig has there is that of LLVM's libraries (rpmalloc), which writes every byte: with `VirtualAlloc` a global of 3e9 bytes takes 16 MB.

**The prototype**

15. **Programs with a known answer.** Variables just below, at and just above each limit, and far above: arrays, aliases, struct fields, unions, tagged unions, generics' instances and nested arrays; as globals, locals, results, arguments, literals, `Any`s, C arguments, locals of instances and of `#run`s; 1, 3 or 40 at a time; optimised and not. Accepted ones that are safe to run wrote and read their first and last byte.

    | | Programs | Exit 0 | Refused | Run | Wrong |
    |---|---|---|---|---|---|
    | Windows, prototype | 802 | 331 | 471 | 199 | 0 |
    | Windows, main | 793 | 789 | 4 | 345 | 419 |
    | Linux, prototype | 808 | 364 | 444 | 205 | 0 |
    | Linux, main | 808 | 647 | 161 | 205 | 428 |

    Main builds 458 on Windows and 283 on Linux that the prototype refuses. Of the 161, 157 are in the linker's or LLVM's words, or stopped by the test's own limit on a file's size, and 4 are `#run`s past their stack. On Windows, which has no such limit, 9 programs that main would write whole to disk were left out.
16. **Every tracked `.rig` file** (1,036, but for those that loop on purpose) gives the same output with `rig check` and with an untrusted `rig lsp-check`.
17. **The code is the same.** Of the 316 programs of `tests/run` and `examples`, built on Linux by both from one path, the executables are the same byte for byte: 312 with `--optimize`, 311 without. Four are built by neither without their C object. `tests/run/union_run.rig` bakes an address of the compiler's in on purpose.
18. **Time**, release build on Linux, medians in seconds:

    | Input | Main | Prototype |
    |---|---|---|
    | `rig build`, 5,000 procedures and 10,000 globals | 0.566 | 0.573 |
    | the same with `--optimize` | 0.341 | 0.336 |
    | `rig build`, 100,000 globals | 0.788 | 0.791 |
    | `rig build`, `tests/run/arithmetic.rig` | 0.020 | 0.019 |
    | `rig check`, the first input | 0.059 | 0.062 |

    The last is steady on Linux, and none of the new code runs in `rig check`, but for the arena's, which isn't the cause: with main's arena it is the same. On Windows it is 0.073 and 0.074. It is taken for the place of the code in the executable, which wasn't proved.
19. **A procedure can't be found by its LLVM function's address.** The prototype kept each function's pointer and compared it with the one LLVM named. With `--optimize`, the function made in place of one whose argument is dropped is often put where one already removed was, so another procedure matched: of 40 generated programs of 2 to 12 recursive procedures with an unused argument, 19 blamed another one, mostly Preload's (`'__array_add' needs more than ...`, at its place in Preload), or said `memset.1` or nothing for a procedure called `memset`. The new function takes the old one's name, so the name LLVM gave each procedure, kept when its function is made, finds it: 0 of 40 wrong, on Windows and on Linux.

## Decisions

1. **Where the program is made, not in the checker.** Three places were compared:

   | | For | Against |
   |---|---|---|
   | A limit on a variable's type, in the checker | `rig check` and the editor say it; a few lines | misses every sum (1,000 globals of 3 MB, three locals of 800 MB), what is inlined, and constants; one number for all systems refuses Linux programs that run today (Fact 5); refuses optimised ones that run (Fact 4); a second check is needed all the same |
   | A sum over the IR when code is generated | exact for data | a frame's size is LLVM's: slots it shares, spills, what it inlines or removes |
   | LLVM's and the linker's answers, as errors | exact, and nothing else can disagree with it | said only by `rig build` |

   The third is chosen, with a sum of the data before the object is written, as that would be written to disk (Fact 7). `rig check` already says nothing of what only the build finds, a compiler's procedure called at run time (section 7.9).
2. **One frame limit for every system, 2^31 - 128.** The code LLVM makes is wrong past it (Fact 9), so no program can depend on more, though one that only uses constant indices happens to work.
3. **`warn-stack-size`, not a count of `IR_LOCAL`s.** It is an attribute of each function, given after the optimiser and just before the object is written, so neither the code nor the IR `llvm_ir_text` prints changes.
4. **At the largest variable.** For a frame it is the largest `IR_LOCAL` with a position; when the procedure's own are less than half the limit, inlined ones fill it, and the error is at the procedure's name. For the program it is the largest global or constant. One error per procedure, as each is its own mistake, and one per program.
5. **A 10 MB local is the program's own affair.** How much stack there is, is known only when it runs (`ulimit -s`, a thread's own size), so the line is where no stack is enough.
6. **A C object's own data** has no place in the source: `rig: error: the program and its variables take more than ...`. It is told by the program's variables being at most half of the limit. On Linux the linker's words stay then, as they name the object.
7. **Not done: reaching every variable on Linux** (large sections, 64-bit addresses). It would make programs of Fact 6 run, but at a cost in the code of every program or a new rule for which variables get it, and Windows and the frame would need the errors all the same.

## Limits

- **Two kinds of program that run today are refused.** On Linux with an unlimited stack: one with a frame of 2 GiB or more that only uses constant indices or pointers, and one with a frame in the last 128 bytes below that. LLVM gives no way to tell the first from those it compiles wrong.
- On Windows, a program with 4 GiB or more of zeroed variables it never uses may start today, as its size in the file wraps to a small one, and crash only where it uses one. It is refused.
- A procedure that is never called is refused too, when it isn't removed by `--optimize`: LLVM makes its code all the same.
- On Linux, constants or initialised data just under 2 GiB (less than the code's own size) may still be past reach. The linker then says so and it's this error, but for C's call table (Fact 7), whose distance it doesn't check.
- In an optimised program a frame's error may be at a variable the optimiser removed: LLVM says the frame's size, not what is left in it. For the program's own size only the globals LLVM still has count, and are where the error may be.
- On macOS the number was measured on one Mac and one version of the system. A program up to about 40 MiB past it started every time there, and is refused.
- On Windows, when the variables of a program within the limit pass 4 GiB with its C objects', the build fails with `lld-link`'s words, `section larger than 4 GiB: .data`, not this error's.
- On Windows, when no section passes 4 GiB but the image does, as with a C object that has 2.2 GB of zeroed variables in `.data` and as much in a section of its own, `SizeOfImage` wraps (4,400,078,848 is written as 105,111,552), `lld-link` says nothing, and the build exits with 0.
- With `rig test --optimize`, a test whose frame is too large may be inlined into the main that `rig test` makes, when it's the only one. The error is then said for that `main` too, at 1:1, before the test's own.
- On Linux, when a program's variables are more than half of the limit and a path in the linker's output holds `out of range: `, any error of the linker's is taken for this one. The build fails all the same.
- A Windows or macOS program refused once it's linked leaves its object file and the PDB or `.dSYM` written with it, as a later build overwrites them.

## Review Focus

1. **`take_diagnostic` now gets everything LLVM says while the object is written.** An error it doesn't know must fail the build with LLVM's words, and a warning must be printed. LLVM's text is matched twice (`stack frame size (`, `huge 'byval'`): should a new LLVM change it, the build must not succeed in silence. `llvm_refuses_a_frame_too_big` holds both.
2. **The procedure is found by the name LLVM gave it** (Fact 19). The optimiser replaces a function whose argument it drops, and LLVM renames one called `memset`. A function the optimiser makes under a name of its own is no procedure's: the error is then said with that name and no place, and the build still fails.
3. **`data_size` leaves zeroed variables out, but on Windows.** Look for a variable that is zeroed and yet written to the file, or the reverse.
4. **`Diagnostics.context`** is set for one error and emptied after it.
5. **Only an arena's requests of 1 MiB or more are in pages of the system's** (`os_zeroed_pages`), zero already. Its other blocks are still zeroed by `arena_alloc`, as a reset leaves them dirty. (Task 3's `big_alloc` was replaced by it.)

---

### Task 1: A frame too large is an error

**Files:**
- Modify: `src/llvm_backend.h`, `src/llvm_backend.cpp`, `src/ir.h`, `src/lower.cpp`, `src/driver.cpp`
- Create: `tests/errors/frame_too_big.rig`, `.err`, and an empty `.check.err` (`rig check` says nothing)
- Test: `tests/unit/test_llvm.cpp`

- [ ] **Step 1: Write the tests.** `frame_too_big.rig`:

```rig
// A procedure's stack frame can't be larger than 2147483520 bytes (spec 9.4):
// said once for each procedure, when the program is built, at the largest
// thing its frame holds, a variable or what a statement needs memory for.
// rig check, which makes no code, has nothing to say.
#import "Basic";

Huge :: struct { count: int; bytes: [3000000000]u8; }

one :: () { x: [4294967296]u8; x[0] = 1; }

// None of them is too big alone.
sum :: () {
    a: [700000000]u8 = ---;
    b: [900000000]u8 = ---;
    c: [800000000]u8 = ---;
    a[0] = b[0] + c[0];
}

// Its caller's memory holds the result, h too.
made :: () -> Huge { h: Huge = ---; return h; }
result :: () -> int { n := 1; return n + made().count; }

taken :: (h: Huge) -> int { return h.count; }
argument :: (p: *Huge) -> int { return taken(p.*); }
literal :: (n: int) -> int { return taken(.{count = n}); }

shown :: (a: Any) { }
any :: () { shown(made()); }

// In an instance, followed by its chain.
inner :: ($N: int, v: $T) { x: [N]T = ---; x[0] = v; }
outer :: (v: $T) { inner(3000000000, v); }

// A pointer to one is fine.
fine :: (p: *Huge) -> *Huge { q := p; return q; }

main :: () {
    one();
    sum();
    outer(cast(u8) 1);
}
```

  `frame_too_big.err` has seven errors, `'NAME' needs more than 2147483520 bytes of stack for its variables, the most a procedure can have`, each with its line and caret: `one` at 9:13, `sum` at 14:5 (`b`, the largest), `result` at 21:31, `argument` at 24:33, `literal` at 25:30, `any` at 28:13 and `inner` at 31:29, followed by

```
    in 'inner' with N = 3000000000, T = u8, called at tests/errors/frame_too_big.rig:32:20
    in 'outer' with T = u8, called at tests/errors/frame_too_big.rig:40:5
```

  In `test_llvm.cpp`, `llvm_refuses_a_frame_too_big` lowers each program for each target built, with Preload (`lower_with_preload`: without its procedures, which the optimiser removes, the last row doesn't show Fact 19), and checks `llvm_emit_object`'s result, its whole message, and that an object is there only when it succeeded:

  | Program | `optimize` | Refused for |
  |---|---|---|
  | `main` with a local of 2,147,483,000 bytes | no | |
  | of 2,147,483,647; of 2^40; two of 1.1e9 | no | `main` |
  | `take :: (t: T) #foreign libc; p: *T; main :: () { take(p.*); }`, a `T` of 5e9 bytes | no | `main` |
  | a local of 3e9 bytes, only `x[0] = 1` | yes | |
  | a local of 1.1e9 given to a foreign procedure, in `main` and in `other`, which `main` calls | yes | `main` |
  | `memset :: (i: int) { x: [3000000000]u8 = ---; take(*x[0]); if x[1] > 5 { memset(i - 1); } }`, called twice | yes | `memset` |

- [ ] **Step 2: Run them.** `bin/run-tests --only frame_too_big`: `4 passed, 1 failed`: main builds it with exit 0, and LLVM's warning for `one` and `any`. `bin/unit-tests llvm_refuses_a_frame`: `0 passed, 1 failed`.
- [ ] **Step 3: `src/ir.h` and `src/lower.cpp`.** `Ir_Proc` gets `String context;`, "an instance's chain (Ast_Instance.context), for an error the backend finds in it; empty for any other procedure". `lower_body` sets it where it sets the diagnostics': `l->proc->context = l->diag->context;`.
- [ ] **Step 4: `src/llvm_backend.h`.** `llvm_emit_object` takes a last parameter `Diagnostics *d = nullptr`, to which each error with a place is reported. For this task and the next:

```cpp
s64 target_memory_limit(Target t);                // code, variables and constants together
const s64 FRAME_MAX_SIZE = ((s64)1 << 31) - 128;  // on every system
void llvm_say_too_big(Ir_Module *m, Target t, Arena *a, String *error, Diagnostics *d);
```

- [ ] **Step 5: `src/llvm_backend.cpp`.** `Backend` gets `String *names;`, "each procedure's name in LLVM, by IR index: its own, but where LLVM changed it, as one called memset; empty for one with no body". `backend_build` makes it beside `functions`, `b->names = arena_new_array<String>(a, m->procs.count ? m->procs.count : 1);`, and fills it after each `LLVMAddFunction` of the program's own:

```cpp
        size_t length = 0;
        const char *name = LLVMGetValueName2(functions[i], &length);
        b->names[i] = string_copy(a, String{(const u8 *)name, (s64)length});
```

  Before `llvm_emit_object`:

```cpp
s64 target_memory_limit(Target t) {
    switch (t) {
    case TARGET_WINDOWS_X64: return 0x77000000;
    case TARGET_LINUX_X64: return (s64)1 << 31;
    case TARGET_MACOS_ARM64: return (s64)1 << 32;
    }
    RIG_ASSERT(!"unknown target");
    return 0;
}

void llvm_say_too_big(Ir_Module *m, Target t, Arena *a, String *error, Diagnostics *d) {
    Ir_Global *largest = nullptr;
    s64 total = 0;
    for (s64 i = 0; i < m->globals.count; i++) {
        Ir_Global *g = &m->globals[i];
        if (g->is_removed) continue;
        total += g->size;
        if (g->pos.line > 0 && (!largest || g->size > largest->size)) largest = g;
    }
    *error = string_printf(a, "the program and its variables take more than %lld bytes, the most %s",
                           (long long)target_memory_limit(t),
                           t == TARGET_WINDOWS_X64 ? "Windows runs" : "its code can reach");
    if (d && largest && total > target_memory_limit(t) / 2) diag_error(d, largest->pos, STR_FMT, STR_ARG(*error));
}

struct Emission {
    Backend *b;
    Ir_Module *m;
    String *error;  // set when the object is no good
    Diagnostics *d;
};

static u64 locals_size(Ir_Proc *p, Position *at) {
    *at = p->pos;
    u64 largest = 0, total = 0;
    for (s64 k = 0; k < p->blocks.count; k++) {
        Ir_Block *block = p->blocks[k];
        for (s64 n = 0; n < block->instrs.count; n++) {
            Ir_Instr *instr = &block->instrs[n];
            if (instr->op != IR_LOCAL || instr->type != IR_VOID) continue;
            total += instr->constant;
            if (instr->constant <= largest || instr->pos.line == 0) continue;
            largest = instr->constant;
            *at = instr->pos;
        }
    }
    return total;
}

static void say_frame_too_big(Emission *e, Ir_Proc *p, String function) {
    Position at = {};
    if (p && locals_size(p, &at) < FRAME_MAX_SIZE / 2) at = p->pos;  // most of it is inlined procedures'
    String name = p && p->source_name.count ? p->source_name : function;
    for (s64 i = 0; i < name.count; i++) {
        if (name.data[i] == '(') name.count = i;
    }
    *e->error = string_printf(e->b->arena,
                              "'" STR_FMT "' needs more than %lld bytes of stack for its variables, the most a "
                              "procedure can have",
                              STR_ARG(name), (long long)FRAME_MAX_SIZE);
    if (!e->d || !p) return;
    e->d->context = p->context;
    diag_error(e->d, at, STR_FMT, STR_ARG(*e->error));
    e->d->context = {};
}

static void take_diagnostic(LLVMDiagnosticInfoRef info, void *data) {
    Emission *e = (Emission *)data;
    LLVMDiagnosticSeverity severity = LLVMGetDiagInfoSeverity(info);
    if (severity != LLVMDSError && severity != LLVMDSWarning) return;
    String text = take_message(e->b->arena, LLVMGetDiagInfoDescription(info));
    const char *in = " in function '";
    const char *at = strstr(string_cstr(e->b->arena, text), "stack frame size (");
    const char *name = at ? strstr(at, in) : nullptr;
    if (name) {
        name += strlen(in);
        String function = {(const u8 *)name, (s64)strlen(name) - 1};  // its closing quote left out
        Ir_Proc *p = nullptr;
        for (s64 i = 0; i < e->m->procs.count; i++) {
            if (string_eq(e->b->names[i], function)) p = e->m->procs[i];
        }
        say_frame_too_big(e, p, function);
    } else if (severity == LLVMDSError) {
        *e->error = text;
    } else {
        fprintf(stderr, "warning: " STR_FMT "\n", STR_ARG(text));
    }
}

static void limit_frames(Backend *b) {
    const char *limit = string_cstr(b->arena, string_printf(b->arena, "%lld", (long long)FRAME_MAX_SIZE));
    for (LLVMValueRef f = LLVMGetFirstFunction(b->module); f; f = LLVMGetNextFunction(f)) {
        if (!LLVMIsDeclaration(f)) add_string_attribute(b->context, f, "warn-stack-size", limit);
    }
}
```

  In `llvm_emit_object`, after `backend_build`:

```cpp
    String said = {};
    Emission emission = {&b, m, &said, d};
    if (!ok && strstr(string_cstr(a, *error), "huge 'byval' arguments are unsupported")) {
        for (s64 i = 0; i < m->procs.count; i++) {
            Position at;
            Ir_Proc *p = m->procs[i];
            if (locals_size(p, &at) > (u64)FRAME_MAX_SIZE) say_frame_too_big(&emission, p, p->name);
        }
        if (said.count) *error = said;
    }
```

  Just before `LLVMTargetMachineEmitToFile`, `limit_frames(&b);` and `LLVMContextSetDiagnosticHandler(b.context, take_diagnostic, &emission);`. After its result is looked at, `if (said.count) { os_remove_tree(path); *error = said; ok = false; }`.

- [ ] **Step 6: `src/driver.cpp`.** `emit_and_link` keeps `s64 errors = c->d.error_count;` before the call, passes `&c->d`, and after the times are stored, `if (c->d.error_count > errors) { compilation_print(c); return 1; }`.

- [ ] **Step 7: Run them again.** `bin/run-tests --only frame_too_big`: `5 passed, 0 failed`. `bin/unit-tests llvm_refuses_a_frame`: `1 passed, 0 failed`. Commit: `A procedure whose frame is too large is an error`.

### Task 2: A program too large for its system is an error

**Files:**
- Modify: `src/llvm_backend.cpp`, `src/driver.cpp`, `src/lower.cpp`, a comment in `src/ir.h`
- Create: `tests/build/data_too_big/`
- Test: `tests/unit/test_llvm.cpp`, `tests/unit/test_driver.cpp`

- [ ] **Step 1: Write the tests.** `tests/build/data_too_big/build.rig` makes a workspace of each of these files, in this order:

```rig
// filled.rig: written whole to the file, its first value not being all zeros
Table :: struct { count: int; bytes: [5000000000]u8; }
table: Table = .{count = 1};
main :: () { table.bytes[0] = 1; }
// constant.rig: the same Table, TABLE :: Table.{count = 1}; main :: () { i := 1; first := TABLE.bytes[i]; }
// zeroed.rig:   before: int; table: [5000000000]u8; after: int; main :: () { table[0] = 1; after = 1; }
// many.rig:     one: [1800000000]u8; two: [1900000000]u8; three: [1700000000]u8; after: int; and a use of each
// fine.rig:     table: [1000000000]u8; after: int; main writes the last byte and after, reads them back, puts("fine")
```

  `expected.exit` is `1`, `expected.programs` and `fine.out` are `fine`, and the expected errors are one for each of the first four, at `table`, `TABLE`, `table` and `two`: `the program and its variables take more than 1996488704 bytes, the most Windows runs` in `expected.windows.err`, `... 2147483648 bytes, the most its code can reach` in `expected.linux.err`, and 4294967296 in `expected.macos.err`.

  `llvm_refuses_a_program_too_big_for_its_system`, in `test_llvm.cpp`, checks as Task 1's does:

  | Program | `optimize` | Refused on |
  |---|---|---|
  | a 5 GB struct with a first value; a constant of it | no | every system |
  | `table: [1996488705]u8`; two of 1e9 | no | Windows |
  | `table: [1996488704]u8` | no | |
  | `table: [5000000000]u8`, only `table[0] = 2` | yes | |

  `a_linked_program_that_outgrew_its_system`, in `test_driver.cpp`, gives `windows_image_size` files whose PE header says 0x10000, 0x77000000, 0x77001000 and 0xfffff000 (`outgrown` for the last two, and for none on Linux), one of two bytes and one that isn't there (0). Then `outgrown` on Linux with the linker's `out of range` text: not with 1,000 bytes of globals, but with 2,000,000,000; and not with `undefined symbol`.

  `llvm_big_global_holds_no_zeros` builds an object with a global of a terabyte: on Windows it now expects the error, on the others the object.

  **Never run `data_too_big` on main:** it writes `filled` and `constant` to disk, 5 GB each and twice.

- [ ] **Step 2: Run `bin/unit-tests llvm_refuses_a_program`** with the first row's cases left out, for the same reason, and before `test_driver.cpp`'s test is added, as the unit tests don't compile with it until Step 5. Expected: `0 passed, 1 failed`.
- [ ] **Step 3: `src/lower.cpp`.** So that each constant has a place: `add_global_array` sets `g.pos = value->pos;`, and `read_only_global` takes its node as an `Ast *` (its key is `const void *pointer = node; pointer_key(&pointer)`) and sets `g.pos = node->pos;`. `Ir_Global.pos`'s comment says so.
- [ ] **Step 4: `src/llvm_backend.cpp`.** Before `struct Emission` (not in Task 1, where nothing calls it, a warning):

```cpp
static s64 data_size(Backend *b, Ir_Module *m) {
    LLVMTargetDataRef layout = LLVMGetModuleDataLayout(b->module);
    s64 before = 0, after = 0;
    for (s64 i = 0; i < m->globals.count; i++) {
        String name = b->global_names[i];
        LLVMValueRef global = LLVMGetNamedGlobalWithLength(b->module, (const char *)name.data, (size_t)name.count);
        m->globals[i].is_removed = !global;  // by the optimiser
        if (!global) continue;
        bool constant = LLVMIsGlobalConstant(global);
        if (b->target != TARGET_WINDOWS_X64 && !constant && LLVMIsNull(LLVMGetInitializer(global))) continue;
        s64 size = (s64)LLVMABISizeOfType(layout, LLVMGlobalGetValueType(global));
        if (constant && !m->globals[i].relocs.count) before += size;
        else after += size;
    }
    if (b->target == TARGET_WINDOWS_X64) return before + after;
    return before > after ? before : after;
}
```

  `Backend.global_names` is made as `names` is, where each LLVM global is. In `llvm_emit_object`, after the optimiser and before anything is written, `if (ok && data_size(&b, m) > target_memory_limit(t)) { llvm_say_too_big(m, t, a, error, d); ok = false; }`.

- [ ] **Step 5: `src/driver.cpp`.** Before `emit_and_link`:

```cpp
static s64 windows_image_size(String path) {
    s64 size = 0;
    os_read_file_parts(path, [](void *context, String part) {
        u32 at = 0, image = 0;
        if (part.count >= 0x40 && memcmp(part.data, "MZ", 2) == 0) memcpy(&at, part.data + 0x3c, 4);
        if (at && (s64)at + 84 <= part.count) memcpy(&image, part.data + at + 80, 4);
        *(s64 *)context = image;
        return false;
    }, &size);
    return size;
}

static bool outgrown(Arena *a, Ir_Module *m, Target t, String executable, bool linked, String error) {
    if (linked) return t == TARGET_WINDOWS_X64 && windows_image_size(executable) > target_memory_limit(t);
    s64 size = 0;
    for (s64 i = 0; i < m->globals.count; i++) {
        if (!m->globals[i].is_removed) size += m->globals[i].size;
    }
    return size > target_memory_limit(t) / 2 && strstr(string_cstr(a, error), "out of range");
}
```

  In it, after `link_executable`:

```cpp
    if (outgrown(a, module, target, executable, linked, error)) {
        c->times.phases[PHASE_LINKING] += os_nanoseconds() - start;
        if (linked) os_remove_tree(executable);
        llvm_say_too_big(module, target, a, &error, &c->d);
        if (c->d.error_count == errors) fprintf(stderr, "rig: error: " STR_FMT "\n", STR_ARG(error));
        compilation_print(c);
        return 1;
    }
```

- [ ] **Step 6: Run them.** `bin/run-tests --only data_too_big`: `1 passed, 0 failed`. `bin/unit-tests llvm_`: `86 passed, 0 failed`. `bin/unit-tests outgrew`: `1 passed, 0 failed`. Commit: `A program too large for its system is an error`.

### Task 3: A `#run`'s large variable takes only what it uses, and the spec

**Files:**
- Modify: `src/base.cpp`, `docs/rig-spec.md`

- [ ] **Step 1: See it.** `g: [3000000000]u8; f :: () -> int { g[g.count - 1] = 2; return 1; } N :: #run f(); main :: () { a: [N]int; }` with `rig check` takes 2.9 GB on main (`/usr/bin/time -v`). No test can hold this without a limit on memory, so none is added; the arena's tests hold that big requests are zeroed.
- [ ] **Step 2: `src/base.cpp`.** Before `arena_alloc`, which starts with `if (needed > block_size) return big_alloc(a, size, align, needed);` once `needed` is known, and loses its own branch for it:

```cpp
static void *big_alloc(Arena *a, u64 size, u64 align, u64 needed) {
    Arena_Block *b = (Arena_Block *)calloc(1, (size_t)(sizeof(Arena_Block) + needed));
    if (!b) out_of_memory();
    b->size = needed;
    b->next = a->big;
    a->big = b;
    u8 *p = fit_in_block(b, size, align);
    RIG_ASSERT(p != nullptr);
    b->used = (u64)(p + size - block_data(b));
    return p;
}
```

- [ ] **Step 3: Run** `bin/unit-tests arena`: `10 passed, 0 failed`, and Step 1's program: 13 MB.
- [ ] **Step 4: The spec.** At the end of 9.4:

  > `rig build` refuses a program that takes more memory than one can, and leaves no executable. It finds out as it makes the program, so `rig check` says nothing of it, and what the optimiser removes from an optimised program counts for nothing:
  >
  > - **The stack.** A procedure's stack frame, which holds its variables and its statements' temporaries (section 10.3), is at most 2147483520 bytes, 128 less than 2 GiB, on every system: `'main' needs more than 2147483520 bytes of stack for its variables, the most a procedure can have`. It is said once for each such procedure, at its largest variable, or at the statement that needs the memory (a call's result, an argument's copy), followed in an instance by its chain (section 7.11); in an optimised program, at the procedure's name when most of the frame is that of procedures inlined into it, and the largest variable may be one the optimiser removed. A smaller frame may still be more than the stack the system gives the program, 1 MiB on Windows and usually 8 MiB on Linux and macOS: the program then fails as it calls the procedure, as a C program would.
  > - **The program.** On Windows, the code, the global variables and the constants of a program, its C libraries' included, take at most 1996488704 bytes together: Windows starts no larger one. On Linux, code reaches a global variable by a signed 32-bit distance: the constants, which come before the code, take at most 2 GiB, the variables whose first value isn't all zeros, after it, 2 GiB more (a constant that holds an address counts with them), and a variable of zeros, which comes after those, in the order declared, starts within 2 GiB of the code that uses it, wherever it ends. On macOS that distance is 4 GiB. A program past its system's limit is `the program and its variables take more than 1996488704 bytes, the most Windows runs`, or, on the other systems, `the program and its variables take more than 2147483648 bytes, the most its code can reach`, at the largest of its variables and constants; when a C library's variables are most of it, it is said after `rig: error: `, with no place.

  - 3.11, after the limit of a type: "A program's variables have less room than that: section 9.4 says how much."
  - 9.3's table: `'main' needs more than 2147483520 bytes of stack for its variables, the most a procedure can have` and `the program and its variables take more than 1996488704 bytes, the most Windows runs`, both 9.4.
  - 10.1, `rig check` "prints the same diagnostics, but for those found only as the program is made (sections 7.9 and 9.4), and stops".
  - 10.8, on globals: "A large one takes the machine's memory only where a run uses it."
- [ ] **Step 5: Both full suites**, on Windows in debug and release and on Linux in debug. Expected on Windows: `2287 passed, 0 failed, 1 skipped` and `3930 passed, 0 failed, 5 skipped`. On Linux: `2271 passed, 0 failed` and `3901 passed, 0 failed, 6 skipped`.
- [ ] **Step 6: Compare with main** over every tracked `.rig` file, with `rig check` and an untrusted `rig lsp-check`: no file differs. Compare trees without a `.build`: two programs of `tests/projects/locked` load a file the suite leaves there. Commit: `The spec's limits of a program's memory`.

## Release note

> `rig build` refuses a program whose variables take more memory than its system can run, at the largest of them, and leaves no executable: more than 2 GiB for one procedure's variables, more than 1,996,488,704 bytes for a whole program on Windows or 2,013,265,920 on macOS, and data its code can't reach on Linux. Such a program was built with no error, or with a warning or a page of the linker's, and failed as it started or gave wrong results. A `#run` with a very large global no longer takes that much memory.

Label: `bug`.

## Settled

- **`rig check` and the editor say nothing of it.** The limits are said by `rig build`, for the system it builds for, and are exact. A checker's error for one large local would be a second place with the same message, say nothing of sums or temporaries, and refuse optimised programs that run today. One limit for all systems on every variable's type would refuse Linux programs that run today.
- `main` moved to 7b81b018 (#443) after the prototype was made. It applies there unchanged.
