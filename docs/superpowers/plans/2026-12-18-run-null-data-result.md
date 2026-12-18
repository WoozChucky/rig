# A #run's result with null data and a count (issue #325) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A `#run` (or `#modify`) whose result holds a string or a view with null data and a count above 0 is refused at the `#run` with `#run failed: its result holds a string with a count but no data` (`a view with ...`), instead of crashing the compiler.

**Architecture:** Every place a `#run`'s or a `#modify` block's result memory is followed goes through one function, `bake_value` in `src/run.cpp`; it already refuses a negative count there. Add the null-data refusal beside it, for a string always and for a view whose elements take bytes. No other file reads a result's data.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), Rig tests (`tests/errors`, `tests/unit/test_run.cpp`).

**Spec:** `docs/rig-spec.md` section 7.8 ("Results", the list of what can't be baked) and 7.12 ("Failures"); the wording follows 7.9's `'create_workspace' was given a string with a count but no data`.

## Global Constraints

- The spec is `docs/rig-spec.md`; it is updated in the same commit as the code.
- Messages: `%s failed: its result holds a string with a count but no data` and `%s failed: its result holds a view with a count but no data`, `%s` being `#run` or `#modify` (`Baking.who`), said at the `#run`/`#modify` once baking stops, like the negative-count refusal.
- `.err` files are LF-only (rig on Windows writes CRLF to a redirected stderr: strip the `\r` before committing).
- Commits as Nuno Silva, no AI attribution trailers; the PR gets a release-notes category label (bug) and milestone 7: Tools.

## Facts (main at 84142df3)

- Root cause: `src/run.cpp:391-410`, `bake_value`'s `TYPE_STRING`/`TYPE_VIEW` case, reads `count` and `data` and refuses only `count < 0` (`:397-400`). With `data == null` and `count > 0`, a string goes to `baked_string` (`:328-335`), whose `memcpy(bytes, data, count)` (`:331`) reads address 0; a view goes to `bake_elements` (`:343-353`), which calls `bake_value` on `data + i * size` (`:348`), reading address 0 (and a `[]u8` also calls `baked_string`, `:404-405`). Access violation, 0xC0000005 (bash shows 139).
- `bake_value` is the only reader of a result's memory: `compile_time_run` (`:530-560`, every expression `#run`: constants, globals' values, locals, array counts) and `compile_time_modify` (`:617-696`: the message at `:669`, each constant slot at `:674`) call it; structs (`:432-441`), arrays (`:411`), tagged unions (`bake_tagged`, `:306-323`) and views of strings recurse into it. A union's bytes are copied without following them (`:419-431`); a pointer, an `Any` and a `Type_Info` address are refused before anything is read (`bake_scalar`, `:237-260`). Rig has no `#insert`. Top-level `#run`s bake nothing. A build program's `Compiler` procedures check their own strings and views (`src/compiler_module.cpp:60-66`, `:86-90`) and already say `'create_workspace' was given a string with a count but no data` (spec 7.9, `docs/rig-spec.md:4067`, `:5629`; unit tests `tests/unit/test_compiler_module.cpp:522-567`).
- The existing refusal's test: `tests/errors/run_negative_count.rig` / `.err`, unit test `TEST(run_negative_counts_are_refused)` at `tests/unit/test_run.cpp:700-716`. That unit test's `huge` view has **null data** and count `1 << 60` and expects `6:6: '[1152921504606846976]int' is too big`: the new view check must come after `check_array_type` (`src/run.cpp:402`) so that stays.
- A view of elements of no size with null data and a count bakes today and works: `E :: struct { }`, `made :: () -> []E { v: []E; v.count = 3; return v; } MADE :: #run made();`, then `print("{}\n", MADE.count)` prints `3` (built with main's `bin/rig.exe`). `bake_elements` reads nothing for size-0 elements (`:345`). It must keep baking. Same for `[][0]int`.
- Null data with count 0 bakes today (`baked_string` copies 0 bytes; `bake_elements` loops 0 times) and must keep baking.
- Spec today: `docs/rig-spec.md:3919`'s next-to-last sentence is "A view whose data isn't memory the compiler may read is a memory error that no check catches (section 8.6).", followed by "Some results can't be baked, each said at the `#run`, which then has no value:", which introduces the list; and 10.8's **Memory** paragraph says such an error "may corrupt the compiler or stop it". So null data was a spec-allowed crash; this fix turns the null case into a refusal, and other unreadable data stays a memory error. The refusals list is `:3921-3925`; the negative-count bullet is `:3923`. Section 7.12's **Failures** names the negative-count refusal for `#modify` at `:4717`. The section 9 message table (`:5768`, `:5780`) lists only the "can't be baked, for now" refusals, not the negative count or the tagged-union one: the new message isn't added there either.
- Comments that list the refusals and must name the new one: `src/run.cpp:67-80` (file header, "What can't be baked"), `:359-361` and `:385-387` (`bake_value`'s comment), `:612-614` (`compile_time_modify` step 5), `src/checker.h:799-805`, `src/run.h:33` ("(a pointer, a negative count)").
- The sweep: `tests/runner.cpp:759-781`: every `tests/errors/NAME.rig` gets `rig check` (must print `NAME.err`, exit 1), `--names` (`bin/unit-tests --names`, same stderr), trusted `rig lsp-check` (its index's diagnostics must be the head lines of `rig check`'s), and untrusted `rig lsp-check` (diagnostics a subset; it never runs a `#run`, so it says nothing here). A new `tests/errors` program is in all of them with no runner change: `bin/run-tests --only tests/errors/run_null_data` runs 5 tests.

### What the compiler does today (main's `bin/rig.exe check`), and with the fix

| Result | main | fixed |
|---|---|---|
| `string`, null data, count 3 | crash | refused (string) |
| `[]int` / `[]u8`, null data, count 3 | crash | refused (view) |
| struct field / `[2]string` element / tagged union member string, null data | crash | refused (string) |
| `[]string` whose element 1 has null data | crash | refused (string) |
| global `g := #run made();`, `#run` in a body | crash | refused |
| `#modify` message `m: string; m.count = 2; return false, m;` | crash | `#modify failed: ... string with a count but no data` |
| `#modify` constant `S.data = null; S.count = 3;` | crash | same |
| union holding such a string (bytes) | bakes | bakes (not followed) |
| `Any` / `*u8` | pointer refusal | unchanged |
| `[]E` (size-0 elements), null data, count 3 | bakes | bakes |
| null data, count 0 | bakes | bakes |
| `#run` in an array count (`[#run f()]int`) | scalar, fine | unchanged |
| data `cast(*u8) 16`, count 3 (dangling) | crash | crash: memory error, spec 7.8/8.6/10.8, out of scope |
| valid data, count `2147483648` | crash | crash: same, out of scope |
| valid data, count `1 << 40` | `rig: out of memory`, exit 1 | unchanged |

### Fuzzing (mutants of every `tests/run` and `tests/errors` program holding `#run` or `#modify`, 129 programs)

Mutations: delete a `-`, replace an integer literal (0, -1, 3, 2^31, 2^40, 2^62, ...), delete or duplicate a line, delete a token, set a `.count`, add `x.data = null;` / `x.count = 3;` / `x.data = cast(*u8) 16;` after a declaration, empty a string literal, swap a type word, swap `null`. `rig check` on each, flagged on an exit other than 0/1 or "internal compiler error" / "not implemented yet" on stderr.

- Seed 1, 2439 mutants, main: 6 flagged. Seed 2, 3933 mutants (the same ones on both): main 15 flagged, fixed build 12 (the 3 fixed are `run_negative_count.rig`'s). Seed 3, 3980 mutants, fixed build only (the new `run_null_data.rig` among the sources): 20 flagged, none a null-data case; every crash in it is one of the kinds below, and 5 are timeouts of `run_slow.rig`, `run_constants.rig` and `run_tables.rig` with a loop count mutated to 2^40 or a counter duplicated (slow or endless code in a `#run`, as spec'd).
- Unmutated, `rig check` of all 524 programs of `tests/run` and `tests/errors` prints the same with the fix as with main (9 differ only in the absolute path of `modules/`, the copy's against `C:\dev\rig`'s).
- **Covered by this fix** (crash on main, refusal with the fix): `run_negative_count.rig` with a `-` deleted or a count set to 3 (4 mutants: the issue's), `modify_refused.rig`'s `neg` with a null-data string, and `context.rig` with `s.data = bytes;` deleted (the issue's `context.rig` mutants).
- **Spec-allowed memory errors, not covered** (crash on both): a `#run` result whose data is non-null but not readable (`memory_debugger_run.rig`, `report.data = cast(*u8) 16`), or whose count runs past its memory (`context.rig`'s `s.count = 2147483648`, `modify_refused.rig`'s `S.count = 2147483648`), and a `#run` writing or reading out of bounds through a raw pointer (`context.rig`'s `bytes[2147483648] = 114`, `preload_heap_allocator.rig`'s `for 0..1 << 62 { (numbers + it).* = it; }` and, with its `.RESIZE` line deleted, writes past 8 ints), `array_pop` of an empty array under `#no_abc` (`resizable_array_run_bad_count.rig`, count `0`; 8.6 lists it), and a wrong pointer cast (`type_info_while_compiling.rig`'s `any_pointee_size(Late.{}, 0)` casts `int`'s description to `*Type_Info_Pointer` and follows `pointer_to`). Spec 7.8 (`:3919`) and 10.8 ("Memory") say these may stop the compiler.
- **Unrelated, not covered:** `locale_run_float_message.rig` with `LC_ALL :: 255` and `locale_while_compiling.rig` with `LC_NUMERIC :: 255` on Windows: `setlocale(255, ...)` in a `#run` ends rig with 0xC0000409 (the UCRT's invalid-parameter handler, fail-fast). C given a bad argument, as 10.8 allows; the compiled program would stop the same way.
- **Not crashes:** exit codes -1, -3, -128, 3 from mutants of `run_exit_*` and `library_checked_before_runs.rig`, whose `#run` calls `exit(N)` with a mutated N: the process exits with the program's code, as spec'd.
- No internal compiler error (assertion) in any mutant, on main or with the fix.

## Decisions

1. **Wording: "a count but no data"**, not the issue's "no data and a count of 3": it is the phrase the compiler already uses for the same state in 7.9 (`'create_workspace' was given a string with a count but no data`), and it keeps the sentence parallel to `a string with a negative count`. No count in the message, as the negative-count one has none. (Settled 1 below.)
2. **A view whose elements take no bytes is not refused** (`t->element->size == 0`): nothing is read, it bakes and runs today, and refusing it would break a working program. A string is always refused (its bytes are 1 each).
3. **Order:** negative count first (unchanged); for a view, `check_array_type`'s "too big" next (unchanged, keeps `run_negative_counts_are_refused`'s `huge`), then no data. A string has no array type: negative, then no data.
4. **Only null is checked**: other unreadable data stays a memory error (spec 8.6, 10.8); checking it would need probing memory, which the spec doesn't promise.
5. The section 9 message table isn't extended (it doesn't list the negative-count refusal either).

## Review Focus

- A `[]E` of an empty struct (or `[][0]int`) with null data and a count must still bake, with its count: the error test's `E :: #run empties();` and the unit test's `M` say nothing.
- A view of null data whose count makes its array too big still says `'[N]T' is too big`, not the new message: `run_negative_counts_are_refused` unchanged.
- A union's bytes holding such a string are not followed: the error test's `R :: #run raw();` says nothing.
- `#modify`: the message and a constant slot both go through `bake_value`; the error test's `say` (message) and `cut` (constant) each say `#modify failed: ...` with their chain line.
- Trusted `rig lsp-check` gives the same first lines; untrusted says nothing (never runs the `#run`): both checked by the sweep for the new program.

---

### Task 1: Refuse null data with a count when baking

**Files:**
- Modify: `src/run.cpp:391-410` (`bake_value`), comments at `:67-80`, `:359-361`, `:385-387`, `:612-614`
- Modify: `src/checker.h:799-805`, `src/run.h:33`
- Modify: `docs/rig-spec.md:3919`, `:3923` (add a bullet after it), `:4717`
- Create: `tests/errors/run_null_data.rig`, `tests/errors/run_null_data.err`
- Test: `tests/unit/test_run.cpp` (new test after `run_negative_counts_are_refused`, `:716`)

**Interfaces:** none across tasks.

- [ ] **Step 1: Write the failing unit test** in `tests/unit/test_run.cpp`, after `run_negative_counts_are_refused`:

```cpp
TEST(run_null_data_with_a_count_is_refused) {
    // A view or a string whose data is null though its count is above 0
    // has no bytes to copy (issue #325): its #run fails, where reading
    // them crashed the compiler. A view of elements of no size reads
    // none, and bakes, as does a null string with a count of 0.
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "text :: () -> string { s : string; s.count = 3; return s; }\n"
                           "view :: () -> []int { v : []int; v.count = 2; return v; }\n"
                           "E :: struct { }\n"
                           "empties :: () -> []E { v : []E; v.count = 3; return v; }\n"
                           "none :: () -> string { s : string; return s; }\n"
                           "T :: #run text();\n"
                           "V :: #run view();\n"
                           "M :: #run empties();\n"
                           "N :: #run none();\n"
                           "main :: () { }\n"),
              "6:6: #run failed: its result holds a string with a count but no data\n"
              "7:6: #run failed: its result holds a view with a count but no data\n");
    arena_free(&a);
}
```

- [ ] **Step 2: Write the failing error test** `tests/errors/run_null_data.rig` (rewrap the header comment to the file's width):

```rig
// A #run whose result holds a string or a view whose data is null though
// its count is above 0 fails (issue #325, spec 7.8): there are no bytes to
// copy, as a zeroed one's has none once only its count is set. So does one
// held in a struct, in an array, in a view of strings or as a tagged
// union's member, a global's value and a #run in a body. A #modify block's
// message and its constants are baked so too (spec 7.12). A union's bytes
// aren't followed, a view of elements of no size reads none, and a count
// of 0 none either: those bake.
text :: () -> string { s: string; s.count = 3; return s; }
view :: () -> []int { v: []int; v.count = 3; return v; }
bytes :: () -> []u8 { v: []u8; v.count = 2; return v; }
Holder :: struct { n: int; s: string; }
held :: () -> Holder { h: Holder; h.s.count = 2; return h; }
pair :: () -> [2]string { p: [2]string; p[1].count = 1; return p; }
strings :: () -> []string { a := string.["x", "y"]; v: []string = a; v[1].data = null; return v; }
Shape :: union #tagged { n: int; s: string; }
tagged :: () -> Shape { s: string; s.count = 4; return .{s = s}; }
Raw :: union { n: int; s: string; }
raw :: () -> Raw { r: Raw; r.s.count = 4; return r; }
Empty :: struct { }
empties :: () -> []Empty { v: []Empty; v.count = 3; return v; }
none :: () -> string { s: string; return s; }

T :: #run text();
V :: #run view();
B :: #run bytes();
H :: #run held();
P :: #run pair();
S :: #run strings();
U :: #run tagged();
R :: #run raw();
E :: #run empties();
N :: #run none();
g := #run text();

say :: (v: $T) #modify { m: string; m.count = 2; return false, m; } { }
cut :: ($S: string) -> string #modify { S.data = null; return true; } { return S; }

main :: () {
    x := #run view();
    say(1);
    cut("x");
}
```

and `tests/errors/run_null_data.err` (LF line endings; line numbers assume the 8-line header above, shift them if the rewrap changes its length):

```text
tests/errors/run_null_data.rig:24:6: error: #run failed: its result holds a string with a count but no data
    T :: #run text();
         ^
tests/errors/run_null_data.rig:25:6: error: #run failed: its result holds a view with a count but no data
    V :: #run view();
         ^
tests/errors/run_null_data.rig:26:6: error: #run failed: its result holds a view with a count but no data
    B :: #run bytes();
         ^
tests/errors/run_null_data.rig:27:6: error: #run failed: its result holds a string with a count but no data
    H :: #run held();
         ^
tests/errors/run_null_data.rig:28:6: error: #run failed: its result holds a string with a count but no data
    P :: #run pair();
         ^
tests/errors/run_null_data.rig:29:6: error: #run failed: its result holds a string with a count but no data
    S :: #run strings();
         ^
tests/errors/run_null_data.rig:30:6: error: #run failed: its result holds a string with a count but no data
    U :: #run tagged();
         ^
tests/errors/run_null_data.rig:34:6: error: #run failed: its result holds a string with a count but no data
    g := #run text();
         ^
tests/errors/run_null_data.rig:36:16: error: #modify failed: its result holds a string with a count but no data
    say :: (v: $T) #modify { m: string; m.count = 2; return false, m; } { }
                   ^
    in 'say' with T = int, called at tests/errors/run_null_data.rig:41:5
tests/errors/run_null_data.rig:37:31: error: #modify failed: its result holds a string with a count but no data
    cut :: ($S: string) -> string #modify { S.data = null; return true; } { return S; }
                                  ^
    in 'cut' with S = "x", called at tests/errors/run_null_data.rig:42:5
tests/errors/run_null_data.rig:40:10: error: #run failed: its result holds a view with a count but no data
        x := #run view();
             ^
```

- [ ] **Step 3: Run them to see them fail**

Run: `bin/unit-tests run_null_data` and `bin/run-tests --only tests/errors/run_null_data`
Expected: the unit test's process crashes (FAIL of `test_run.cpp`); the run-tests cases FAIL with rig exiting 0xC0000005 / 139.

- [ ] **Step 4: Implement in `bake_value` (`src/run.cpp`)**

After the negative-count refusal:
- view: after `check_array_type` returns null → `return nullptr` (as now); then `if (count > 0 && !data && t->element->size > 0) return refuse(b, "%s failed: its result holds a view with a count but no data");` before `bake_elements`;
- string: `if (count > 0 && !data) return refuse(b, "%s failed: its result holds a string with a count but no data");` before `baked_string`.

Update the comments listed under **Files** to name the refusal beside the negative count: "a view or a string whose data is null though its count is above 0, `#run failed: its result holds a view with a count but no data` (a string's says string); a view of elements of no size reads none, and isn't refused". In `bake_value`'s view bullet, "Data that isn't memory the compiler may read is a memory error" becomes "Other data that isn't memory the compiler may read (not null) is a memory error". `src/run.h:33`: "(a pointer, a negative count, null data with a count)".

- [ ] **Step 5: Update the spec**

`docs/rig-spec.md:3919`, the sentence "A view whose data isn't memory the compiler may read is a memory error that no check catches (section 8.6)." (the next-to-last; the last, "Some results can't be baked, ...:", stays) becomes:

> A view or a string whose data, not `null`, isn't memory the compiler may read, as a dangling pointer, or whose count runs past the memory it points into, is a memory error that no check catches (section 8.6).

After the bullet at `:3923`, add:

> - A view or a string whose data is `null` though its count is above zero, as a zeroed one's is once only its count is set, has no elements to copy either: `#run failed: its result holds a view with a count but no data` (`a string with a count but no data` for a string). A view whose elements take no bytes, an empty struct's or a `[0]T`'s, reads none, and is baked whatever its data, as one counting 0 is.

At `:4717`, "a variable or the message being a string with a negative count: `#modify failed: its result holds a string with a negative count`" becomes "a variable or the message being a string with a negative count, or with a count but no data: `#modify failed: its result holds a string with a negative count` (`a string with a count but no data`)".

- [ ] **Step 6: Run the tests to see them pass**

Run: `bin/unit-tests test_run` → all pass, `run_negative_counts_are_refused` included (its `huge` still too big).
Run: `bin/run-tests --only tests/errors/run_null_data --only tests/errors/run_negative_count --only tests/errors/modify_refused --only tests/run/context` → all PASS (`run_null_data`: built-error, names, rig check, rig lsp-check, untrusted lsp-check).
Then the full suites, one after the other: `bin/unit-tests`, then `bin/run-tests` (spec examples included, since 7.8 changed), and on Linux in WSL (`~/rig-wt/325`).

- [ ] **Step 7: Commit**

```bash
git add src/run.cpp src/run.h src/checker.h docs/rig-spec.md tests/unit/test_run.cpp tests/errors/run_null_data.rig tests/errors/run_null_data.err
git commit -m "A #run result with null data and a count is refused, not a crash (#325)"
```

## Settled

1. **Message wording:** keep spec 7.9's phrase, `#run failed: its result holds a string with a count but no data` (`a view with a count but no data`; `#modify failed: ...` from a `#modify` block). One wording for one state, wherever rig meets it.
