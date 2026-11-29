# Basic and Preload, generic Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Basic's maths, sorting and hash tables are rewritten on top of the milestone's generics. `min`, `max`, `clamp`, `abs` and one `sqrt`, `sin`, `pow`, ... each replace the per-type procedures. `sort(items: []$T, less: (a: T, b: T) -> bool)` and `binary_search` take typed views and typed comparisons. `Table(K, V)`, hashed by a generic `hash(key)`, replaces `Table` and `Int_Table`. The nine resizable-array procedures stay built in, and the spec says why. An ECS-style program in `tests/run` uses every feature of the milestone together. All of it works compiled, interpreted, in a `#run` and in the debugger, on Windows and Linux.

**Architecture:**
- **Library only.** No compiler change is expected: every probe below compiled, ran interpreted and ran in a `#run` on `bin\rig.exe` at a31e6f6. A compiler bug found while porting gets fixed in the task that runs into it, with a unit test, and the commit body names it.
- **Choosing per type is done with `#if T == ...` in the body, and refusing with `#modify`.** Kind tests go through `type_info(T).tag` inside `#modify`, where `#if` on `T` isn't allowed (spec 7.12).
- **Each task ports one file** of Basic and its tests, docs and spec lines. Then the Preload and docs sweep and the debugger test, then the ECS program.

**Tech Stack:** Rig (the modules and tests); C-style C++23 only for comments in `src/`; gdb and cdb for the debugger test; Node for `editors/vscode/test/check.js` and the site build.

**Spec:** GitHub issue #230 (`gh issue view 230 </dev/null`). Its Decisions are binding. Section 10 of the milestone's design, `docs/superpowers/specs/2026-11-22-milestone-5-type-system-design.md`, applies, and so do the design's scope, non-goals and anti-goals:
- **Non-goals:** no overloading by name, no constraints or traits on generics (`#modify` is the check), no methods or closures.
- **Anti-goals:**
  - An error inside generic code names the instance and the call that made it.
  - Nothing works compiled but not in `#run` or the debugger.
  - Today's code keeps compiling, except for the renamed and removed names, which are listed (Global Constraints).

Also read `docs/rig-spec.md` 3.17, 3.21 to 3.23 and 7.11 to 7.13, `modules/Basic/README.md` and `modules/Preload/README.md`.

## Global Constraints

- **Repository rules:**
  - `docs/rig-spec.md` is the source of truth. It moves with the library, in the task that changes the behaviour. The old design doc is not updated.
  - Every user-visible change goes in four places: `docs/rig-spec.md`, `site/features.md`, `modules/Basic/README.md` (or `modules/Preload/README.md`), and at most one `README.md` line (Task 4).
  - The VS Code grammar is unchanged: there's no new keyword or directive.
  - Code is study material. Each rewritten procedure has a comment in the style of the file's comments today: what it does, its edge cases, and why. File headers that say "Rig had no generic procedures when they were written" get rewritten (Facts 2 to 4).
- **New public names avoid names programs are likely to use.** Before adding a name, run `grep -rnE '^\s*NAME ::' modules/ tests/ docs/rig-spec.md`. The only new names are those Decisions 2, 6 and 9 list. Helpers keep the module's prefixes (`table_`, `sort_`, `hash_`).
- **Removed and changed names go in a release-notes list in the PR body**, under `## Removed` and `## Changed`, kept up to date by each task (Decision 11 has the full lists).
- **Tests:**
  - Programs in `tests/run` are built and run compiled, then interpreted, by `bin/run-tests`. A top-level `#run`'s output is the program's `.build.out`.
  - Compile errors go in `tests/errors`. A path into a module is written `@MODULES@/Basic/FILE.rig:L:C`.
  - `#run` is used where Decisions say so, and the debugger test is Task 4's.
  - Unit tests only if a compiler fix is needed.
- **Expected files.** Generate each one once the behaviour is right, then read it line by line against this plan. Use LF line endings.
  - A rewritten test keeps its `.out`, `.err` and `.build.out` byte for byte, except for the lines its task names.
  - Rewrite calls in place, line for line, so that the places `basic_caller_locations` and `basic_context_defaults` record (`ALLOCATE 144:9`) don't move.
  - Hash values and probing are unchanged for `string` and `int` keys (Decision 7), so every iteration order in an existing `.out` stays.
- **Same output on both hosts.** No test prints an address, `OS` or anything else that differs. Float output stays at the decimals `basic_math` uses today.
- **Both hosts for every commit.** Windows before the push, Linux right after. A Linux failure gets fixed in a new commit. Debugger tests must PASS, not SKIP.
  - **Windows** (PowerShell, cwd `C:\dev\rig-wt\230`): `$env:RIG_LLVM_DIR = 'C:\dev\rig\deps\llvm-windows'; cmd /c build.bat`, then `.\bin\unit-tests.exe` and `.\bin\run-tests.exe`. Also run `node editors/vscode/test/check.js`, since `tests/` changes in every task.
  - **Linux** (WSL), in `~/rig-wt/230`, tracking `origin/issue/230-generic-basic` (the worktree exists already). Had it not, the command would be `git -C ~/rig fetch origin && git -C ~/rig worktree add ~/rig-wt/230 issue/230-generic-basic`. Never go through `/mnt/c`. From Git Bash:
    ```bash
    MSYS_NO_PATHCONV=1 wsl -e bash -s <<'EOF'
    cd ~/rig-wt/230 && git pull -q --ff-only
    RIG_LLVM_DIR=$HOME/rig/deps/llvm-linux ./build.sh && bin/unit-tests && RIG_DEBUGGER_TESTS=required bin/run-tests
    $(ls -d ~/.vscode-server/bin/*/node | head -1) editors/vscode/test/check.js
    EOF
    ```
    `~/rig/bin/rig` is a stale build: always build in the worktree.
  - Before the final review, run `build.bat release` and `./build.sh release`, each followed by both test programs. Then run `cd site && npm ci && npm run docs:build`, since `site/features.md` changes.
- **Work flow:**
  - Branch `issue/230-generic-basic`, worktree `C:\dev\rig-wt\230`, from `main` at a31e6f6 or later. This plan is the first commit, as `docs/superpowers/plans/2026-11-29-generic-basic.md`.
  - Push and open a draft PR at once:
    - Body: `Fixes #230`, the `## Removed` and `## Changed` lists, and a line saying that a program declaring its own `min`, `max`, `log`, `hash` (Decision 2's names) at the top level must rename it.
    - Labels `library` and `language`. Milestone `5: The rest of the type system`.
  - Push after each commit. If anything merges into `main`, run `git merge origin/main` (a merge commit, never a rebase).
  - **Commits:**
    - A summary line of at most 72 characters, in the imperative, then a blank line, an optional body, and nothing else.
    - Commit as `Nuno Silva` with the personal address. Check `git config user.name` and `git config user.email` before the first commit: never the work address.
    - No mention of an assistant, of the tool that wrote the code, or of a session, anywhere: code, comments, tests, docs, commits, the PR. No `Co-Authored-By`, no trailers.
  - After the last task, an independent review runs before the PR is marked ready. Every finding in code and tests gets fixed, minor ones included, and so does any wrong comment or doc. Doc polish never holds the PR: it becomes issues labelled `documentation`.

## Facts (verified at a31e6f6)

1. **Probes**, written to the scratchpad and run on `C:\dev\rig\bin\rig.exe` (built 2026-11-29 00:45), compiled and with `bin\unit-tests.exe --interpret`, gave the same output both ways:
   - `#if T == string { hash_bytes(key.data, key.count) } else { copy := key; hash_bytes(cast(*u8) *copy, size_of(T)) }` hashes:
     - a `string`, an `int`, a `u8`, an enum, an `enum_flags` and a pointer;
     - in a `#run` too, with enum, `u16` and pointer keys.
   - A `#modify` that tests `type_info(T).tag` for `.STRING`, `.INTEGER`, `.ENUM` (which `enum_flags` types are too) and `.POINTER` refuses the others:
     - `my_hash(1.5)` gives `'my_hash' refused T = float32: hash takes a string, an integer, an enum or a pointer`, at the call;
     - `Vec2.{}` is refused the same way;
     - from inside `box_set :: (b: *Box($K, $V), key: K)`, the refusal is followed by `    in 'box_set' with K = float64, V = int, called at ...`.
   - **A generic struct's own `#modify` refuses at the type as written.** `T_Table :: struct (K: Type, V: Type) #modify { return hashable(type_info(K)), "..."; }` makes `bad: T_Table(Vec2, int);` say `'T_Table' refused K = Vec2, V = int: ...` at `T_Table`, even with no procedure called. A block may call an ordinary procedure that takes a `*Type_Info`.
   - **Inside `#modify`, `#if T == int` is an error** (`the condition of '#if' must be known while compiling`, `tests/errors/modify_mistakes.rig:17`). Use `if` there. A `Type` can't be passed to a procedure (`a value of type 'Type' can't be an argument of ...`), so pass `type_info(T)`.
   - `my_sort :: (items: []$T, less: (a: T, b: T) -> bool, allocator: Allocator = context.allocator, loc: Source_Code_Location = #caller_location)`:
     - It sorts a `[5]int`, a `[..]int` and a `[]Person` by `by_age :: (a: Person, b: Person) -> bool`, and works in a `#run`.
     - `my_sort(.[3, 1], my_less_int)` checks: `T` comes from `less`.
     - A recursive generic merge with `scratch: []T` works, and so do elements of 0 bytes (`size_of(Empty)` is 0).
   - `my_search :: (items: []$T, key: $K, compare: (key: K, element: T) -> int) -> int, bool`:
     - `my_search(numbers, 7, my_compare_int)` binds `K = int`;
     - `my_search(people, 41, age_is)` compares an `int` key with `Person` elements.
   - **What a typed comparison rejects:**
     - `my_sort(bytes, my_less_int)`, with a `[2]u8`, gives `argument 2 of 'my_sort' has type '(int, int) -> bool', which can't be converted to '(u8, u8) -> bool'`.
     - With `s64.[3, 1]` it gives `... to '(s64, s64) -> bool'`, since `int` and `s64` are two types.
     - A generic passed as `less` gives `'gless' is generic; call it, or wrap one instance in a procedure`.
   - **A generic table works.** `My_Table :: struct (K: Type, V: Type) { ...; entries: *My_Entry(K, V); ... }` and its procedures `(t: *My_Table($K, $V), key: K, value: V) -> *V` work with:
     - keys `string`, `Mode`, an `enum_flags`, `*int` and `Entity :: u32;` (an alias), set with an untyped `7`;
     - values `[3]int`, a tagged union and a struct literal `.{1, 2}`;
     - string keys compared with `==` after copying them;
     - `#if K == string` for the key's copy;
     - `table_entry`-style `-> bool, K, *V` and `none: K;`;
     - `get :: (w: *World, e: Entity, $T: Type) -> *T { #if T == Position { ... } }`;
     - a `#run`.
   - **Generic maths works.**
     - `gmin(1, 2.5)` is `float32` and `gmin(Mode.C, Mode.B)` is `B`.
     - `gabs` takes an `s32`, a `u64` (where `-value` is allowed), `-2.5` and a `float64` `-0.0`, choosing with `#if T == float32 ... else #if T == float64 ... else`.
     - A `#modify` that sets `T = float64;` for an integer `T` makes `gsqrt(2)` call the `float64` instance.
     - `gsqrt(2.0)` is `float32`.
     - A local hides a top-level name of Basic's: `min_int := 3;` in `main` compiles and prints 3, so only top-level declarations clash.
   - **A program that declares a name Basic declares** gets `'min_int' is already declared at clash.rig:3:1`, at Basic's declaration (`math.rig:37:1`).
2. **`modules/Basic/math.rig`** (396 lines):
   - The header is lines 1-33, then `#load "libc.rig";` at 34. It says that "Rig had no overloading or generic procedures when they were written".
   - `min_int` to `abs_float64` are at 37-140. `PI` and `TAU` are at 145-146.
   - The float64 functions are at 149-275 and the float32 ones at 278-396. Each is only a call of `libc.rig`'s `c_NAME` (float64) or `c_NAMEf` (float32), but for `mod`, which calls `c_fmod` and `c_fmodf`.
   - `libc.rig:170-172` and `211-212` name `sqrt_float64`, `mod_float64`, `sqrt_float32` and `mod_float32` in comments.
3. **`modules/Basic/sort.rig`** (235 lines):
   - The header is 1-22 ("Rig had no generic procedures when they were written (spec 7.11; issue #230 ...)").
   - `SORT_INSERTION_MAX` is at 32, `sort_by_insertion` at 42, `sort_by_merging` at 84, `sort` at 139 and `binary_search` at 174.
   - `less_int` is at 196, `less_float64` at 207, `less_string` at 216, `compare_int` at 222 and `compare_string` at 233.
   - Today's callers:
     - `directory.rig:243`: `sort(views, count, size_of(string), less_string, HEAP_ALLOCATOR)`;
     - `memory_debugger.rig:340`: `sort(live, count, size_of(Memory_Debugger_Record), memory_debugger_less, HEAP_ALLOCATOR)`, with `memory_debugger_less` at 309.
4. **`modules/Basic/table.rig`** (462 lines):
   - The header is 1-35 ("since Rig has no generic structs (issue #227) or overloading yet").
   - The declarations:
     - `Table_Entry_State` at 42 and `hash_bytes` at 59;
     - `hash_string` at 71 and `hash_int` at 77;
     - `Table_Entry_Header` at 87, `Table_Entry` at 96 and `Int_Table_Entry` at 103;
     - `TABLE_VALUE_OFFSET` and `INT_TABLE_VALUE_OFFSET` at 110-111;
     - `Table` at 117, `Int_Table` at 128 and `table_entry_size` at 145;
     - `table_probe` at 164, `table_make_room` at 211 and `table_same_key` at 244;
     - `table_init`, `table_set`, `table_find`, `table_remove`, `table_entry` and `table_free` at 257-375;
     - `int_table_same_key` and `int_table_*` at 378-462.
   - `table_make_room` zeroes new entries with `set_memory`. With a refusing allocator, that is where the program stops: `@MODULES@/Basic/memory.rig:46:29: runtime error: null pointer dereference` (`tests/run/basic_table_overflow.err`).
   - `table_entry` bounds-checks through `check_index`: `@MODULES@/Basic/array.rig:27:23` (`basic_table_entry_bounds.err`, `basic_int_table_entry_empty.err`).
   - A zeroed `Table` set without `table_init` has `entry_size` 0 and a null allocator procedure.
5. **`modules/Basic/memory_debugger.rig`:**
   - `records: Int_Table` is at 69 and `int_table_init` at 93.
   - `int_table_set` and `int_table_find` keyed by `cast(int) memory` are at 231, 236, 264, 268 and 273.
   - `int_table_entry` is at 292 and 330, and `int_table_free` at 356.
   - The report sorts by number (340), so the table's order never shows.
6. **Other users of removed names:**
   - `min_int` in `tests/run/basic_builder.rig:29` and `basic_print_format.rig:113`;
   - `basic_math.rig` (306 uses; its `.out` has 60 lines);
   - `basic_sort.rig` (48 calls of the sort procedures and comparisons, `less_float64` at 263-265);
   - `basic_table.rig` (134 calls of the table and hash procedures, and 17 variables and parameters of the table types; its `.out` has 39 lines);
   - `basic_caller_locations.rig:144, 151-171`;
   - `basic_context_defaults.rig:117-128, 185`;
   - `basic_int_table_entry_empty.rig`, `basic_table_entry_bounds.rig`, `basic_table_overflow.rig`;
   - `memory_debugger_basic.rig`: a `Table` and an `Int_Table` at 63-71, and `sort(unsorted.data, unsorted.count, size_of(int), less_int)` at 100. Its `.out` is only the report's count (136 allocations), which stays.

   `random.rig`'s `random_float64` and `numbers.rig` are outside `math.rig`, and they stay.
7. **Programs that would collide with the new names** (`grep -rnE '^\s*(min|max|...|hash) ::'`, with Basic imported):
   - `tests/run/basic_print_format.rig:16`, `log :: (format: string, args: ..Any)` (called at 62);
   - `tests/run/generic_procedures.rig:26`, `max :: (a: $T, b: T) -> T` (its `.out` and `.build.out` never print "max");
   - spec 7.2's ```` ```rig ```` example at `docs/rig-spec.md:3142-3160`, `log`;
   - spec 7.11's example at 4099-4130 (the code at 4099-4124, its output after), `max`. The ```` ```rig error ```` block at 4132 declares a `max` too but doesn't import Basic. `bin/run-tests` runs every spec example.

   The others don't import Basic, so they're unaffected: `tests/errors/defaults_after_variadic.rig:9` (`log`), `tests/run/foreign_math.rig:9-12` (`sqrt`, `sin`, `pow` and `floor`, `#foreign libc`), and `sort` in `tests/run/sort.rig`, `acceptance_2b.rig` and `tests/debug/acceptance_2c.rig`.
8. **Spec places:**
   - 3.17 "**Why they are built in.**" at `docs/rig-spec.md:906` says "moving them into Preload as generic procedures is issue #230".
   - 3.22 is at 1631, 3.23 at 1687, 7.7 at 3479, 7.11 at 3916 (its last part, **Errors inside an instance**, at 4152, and the section ends before 4172), 7.12's **Refusals** at 4236, and 10.7 at 5332.
   - 2.14 (line 338) sends readers to each module's `README.md`, and the spec lists none of Basic's procedures today.
9. **Compiler comments that promise #230 moves the array procedures into Preload:**
   - `src/checker.cpp:4554-4557`;
   - `src/checker.h:950-955`;
   - `modules/Basic/print.rig:28` ("#230 makes Basic generic").
10. **Docs:**
    - `modules/Basic/README.md`:
      - the intro is line 3;
      - Math is at 102-129;
      - Hash tables are at 290-314;
      - Sorting and searching is at 316-326;
      - Memory debugger's `records: Int_Table` is at 583, and `memory_debugger_less` at 593;
      - "Waiting on the language" is at 595-601 (no type aliases, no generics).
    - `modules/Preload/README.md:237-239`'s "Waiting on the language" says there are no type aliases, so the allocator's procedure type is written out (`module.rig:59` and each allocator procedure).
    - `site/features.md:15` has "math (min, max, clamp and abs, π and C's math functions) ... hash tables, sorting and searching".
    - `README.md:88` is the Generics line and `README.md:93` is "Memory under control".
11. **Debugger tests.**
    - `tests/debug/generics.{gdb,cdb}` stop in an instance with `break 'pick(T = Vec2)'` and `bm generics!pick*`.
    - gdb shows an instance whose argument is a pointer type, `Box(*u8)`, as `struct Box* u8` under `whatis` (`generic_structs.gdb.expect`), and `whatis/r` shows the real name.
    - Debug tests may `#import "Basic"` (`break_at_allocation.rig:7`).
12. **The names the ECS program can use without clashing.** `Entity`, `World`, `Position`, `Velocity`, `Health`, `Components`, `Event`, `Damage`, `Kind` and `Bits` are free. `Pool` is Basic's (`allocators.rig:249`), and Preload's README shows a `Vec2`, which `module.rig` doesn't declare.

## Decisions this plan makes

1. **One PR, five tasks**, each green on both hosts:
   1. maths;
   2. sorting;
   3. tables;
   4. Preload, the docs and the debugger;
   5. the ECS program.

   Tasks 1-3 touch different files apart from `README.md`'s sections, `site/features.md:15` and the spec's new paragraph (Decision 10). Tasks 2 and 3 also share `memory_debugger.rig`, `basic_caller_locations.rig`, `basic_context_defaults.rig` and `memory_debugger_basic.rig`. Run them in order, since each one extends that paragraph.
2. **The new names** are the issue's: `min`, `max`, `clamp` and `abs`, and for the float functions `sqrt`, `cbrt`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `exp`, `exp2`, `log`, `log2`, `log10`, `pow`, `hypot`, `floor`, `ceil`, `round`, `trunc` and `mod`. Also `hash` and its helper `hash_takes`.

   Programs in the repository that collide are renamed:
   - `basic_print_format`'s and spec 7.2's `log` become `trace`;
   - `generic_procedures`'s and spec 7.11's `max` become `larger`.

   Q1 (settled) keeps these names for `log` and `hash`.
3. **Maths** (`math.rig`):
   - `min`, `max :: (a: $T, b: T) -> T` and `clamp :: (value: $T, low: T, high: T) -> T` have no `#modify`. They take any type whose `<` and `>` their bodies take: numbers, enums and a struct with operators (spec 7.13), as Jai's do. A type without them is the body's error, said with the instance's chain line.
   - `abs :: (value: $T) -> T` is refused for anything but an integer or a float type: `'abs' refused T = Vec2: abs takes an integer or a float`. A float's sign bit is cleared through a copy (today's bodies); an integer is negated when below 0, so a `u64` comes back unchanged.
   - **Each float function** is `NAME :: (x: $T) -> T`, or two parameters `(a: $T, b: T)` as today's names have them (`atan2(y, x)`, `pow(base, exponent)`, `hypot(x, y)`, `mod(a, b)`). Its block is `if type_info(T).tag == .INTEGER { T = float32; } return T == float32 || T == float64, "sqrt takes a float32 or a float64";` (the first statement is Q2's settled answer). Its body is `#if T == float32 { return c_NAMEf(...); } else { return c_NAME(...); }`, `mod`'s calling `c_fmodf` and `c_fmod`.
   - The edge behaviour and every comment of today's per-type procedures carry over. `PI` and `TAU` are unchanged.
4. **Sorting** (`sort.rig`), with the signatures in Task 2's Interfaces:
   - Elements are views, `[]$T`, moved by assignment, not a byte at a time. A comparison gets values, so "a comparison may be given a pointer to a copy in the scratch memory" goes away.
   - The scratch is `[]T`, half the count, from the allocator. `sort_by_merging` takes it as a `[]T`, and a short one stops the program at the view's own bounds check.
   - A count of 1 or less, or elements of 0 bytes (`size_of(T) == 0`, which would divide by zero in the overflow test), compares and moves nothing.
   - `binary_search`'s key keeps its own type, `key: $K`, as today's untyped `compare` lets it. `K` comes from the key, or from `compare` when the key is untyped. A string literal is typed, so `binary_search(numbers, "x", compare_int)` binds `K = string` and is refused at `compare_int` (Task 2).
   - `binary_search` of no elements, or of elements of 0 bytes, gives 0 and `false` without calling `compare`, as today's `element_size` of 0 does.
   - `sort` keeps its guard against a scratch size an `int` can't count (`half <= LARGEST / size_of(T)`), for a view whose count was set by hand. No test reaches it any more: a type is at most 2^40 bytes (spec 3.11), and a comparison of such elements by value needs a stack frame no system gives.
   - `less_int`, `less_float64`, `less_string`, `compare_int` and `compare_string` stay, typed (the issue). No new ones.
5. **`memory_debugger_less`** becomes `(a: Memory_Debugger_Record, b: Memory_Debugger_Record) -> bool` (Task 2), and `records` becomes `Table(*void, Memory_Debugger_Record)` (Task 3).
6. **Hashing** (`table.rig`):
   - `hash_takes :: (info: *Type_Info) -> bool` is true for `.STRING`, `.INTEGER`, `.ENUM` and `.POINTER`.
   - `hash :: (key: $T) -> u64 #modify { return hash_takes(type_info(T)), "hash takes a string, an integer, an enum or a pointer"; }`. Its body is Fact 1's `#if T == string` form, so a string hashes its bytes and every other key hashes its `size_of(T)` bytes in memory order.
   - `hash_bytes` stays.
7. **Tables:**
   - `Table_Entry :: struct (K: Type, V: Type) { hash: u64; state: Table_Entry_State; key: K; value: V; }`.
   - `Table :: struct (K: Type, V: Type) #modify { return hash_takes(type_info(K)), "a table's key is a string, an integer, an enum or a pointer"; } { count: int; removed: int; capacity: int; entries: *Table_Entry(K, V); allocator: Allocator; }`. Its block makes `Table(float64, int)` an error where it's written, used or not (Q4).
   - Probing, growth (16 entries at first, doubling past half, rehashing past three quarters used or removed) and removal marks are today's. The FNV-1a hash of a `string` and of an `int` is unchanged, so are iteration orders.
   - Keys compare with `==`.
   - A string key is copied into the table's allocator and given back on remove and free, under `#if K == string`.
   - A value is passed by value, so a value from the table itself is safe across a rehash. `table_make_room` gives the old entries back itself, with `loc`.
   - A zeroed `Table` takes `context.allocator` at its first set, as a `[..]T` does (spec 3.17). `table_init` only chooses another (Q3).
8. **The resizable-array procedures stay built in** (the issue). Only spec 3.17's paragraph and the comments of Fact 9 change.
9. **Preload gains `Allocator_Proc`** (Q5), Jai's name: `Allocator_Proc :: (mode: Allocator_Mode, size: int, old_size: int, old_memory: *void, data: *void) -> *void;`. `Allocator.proc` and Basic's README use it. The allocator procedures keep their written-out signatures, since a procedure is declared with a signature, not a type.
10. **The spec lists the signatures** (the issue) in a new paragraph at the end of 7.11, "**Basic's generics.**", before 7.12. Tasks 1-3 each add their part:
    - the signatures;
    - one ```` ```rig ```` example;
    - a ```` ```rig error ```` example of the refusals, with its output.

    7.12's **Refusals** gains one sentence pointing at it.
11. **The release-notes lists**, in the PR body:
    - **Removed:**
      - `min_int`, `max_int`, `clamp_int`, `abs_int`;
      - `min_u64`, `max_u64`, `clamp_u64`;
      - `min_float32`, `max_float32`, `clamp_float32`, `abs_float32`;
      - `min_float64`, `max_float64`, `clamp_float64`, `abs_float64`;
      - `NAME_float32` and `NAME_float64` for each of Decision 2's 21 float functions;
      - `Int_Table`, `Int_Table_Entry`, `Table_Entry_Header`;
      - `TABLE_VALUE_OFFSET`, `INT_TABLE_VALUE_OFFSET`;
      - `table_entry_size`, `table_same_key`, `int_table_same_key`;
      - `int_table_init`, `int_table_set`, `int_table_find`, `int_table_remove`, `int_table_entry`, `int_table_free`;
      - `hash_string`, `hash_int`;
      - `Table`'s fields `value_size` and `entry_size`.
    - **Changed:**
      - `Table` and `Table_Entry` are now generic;
      - `table_init`, `table_set`, `table_find`, `table_remove`, `table_entry`, `table_free`, `table_probe` and `table_make_room`;
      - `sort`, `sort_by_insertion`, `sort_by_merging` and `binary_search`;
      - `less_int`, `less_float64`, `less_string`, `compare_int`, `compare_string` and `memory_debugger_less`;
      - `Memory_Debugger.records`.
    - **New:** Decision 2's names, plus `Allocator_Proc` (Q5, accepted).

## Review Focus

1. **Untyped arguments meeting a generic.** `min(1, 2.5)` is `float32`. `max(18446744073709551615, 1)` needs no cast: a literal past `int`'s largest is a `u64` already (spec 3.12), so the call is `u64`'s. `sqrt(2.0)` and `sin(PI)` are `float32`. `sqrt(2)` is `float32` too (Q2). A typed `int` passed to `sqrt` gets `argument 1 of 'sqrt' has type 'int', which can't be converted to 'float32'`.

   Expected: these exact types and messages. Tests: Task 1's `basic_math_generic` (`.out` lines `untyped`) and `tests/errors/basic_math_refusals`.
2. **Every `#if` branch instantiated.** A generic body nobody instantiates isn't type-checked (spec 7.11), so `rig check` can't vouch for Basic. Every Basic generic needs at least one instance of each of its branches in a test:
   - each float function for `float32` and `float64`;
   - `abs` for a signed and an unsigned integer and both floats;
   - `hash` for a string, an integer, an enum, an `enum_flags` type and a pointer;
   - `table_*` with string and non-string keys.

   Tests: Task 1's `basic_math` and `basic_math_generic`, Task 3's `basic_table_keys`.
3. **Errors inside Basic's generics name the instance and the user's call.** `min(Vec2.{}, Vec2.{})` without operators gives `'<' needs numbers, not 'Vec2'` at `@MODULES@/Basic/math.rig:L:C`, then `    in 'min' with T = Vec2, called at tests/errors/...`. `sort(items, less)` with a mismatched `less` is the caller's error, at the argument.

   Tests: `tests/errors/basic_math_refusals`, `tests/errors/basic_sort_mistakes`.
4. **Zero-size and huge elements.** `sort` of `[4]Empty` and `binary_search` of it must not divide by zero. `Table(int, Empty)` sets, finds and iterates. A refusing allocator stops a table's first set at `set_memory`, as today.

   Tests: Task 2's `basic_sort` (its `empty elements` line), Task 3's `basic_table_keys` and `basic_table_overflow`.
5. **Tables in compile-time code and nested in generics.** A `Table(string, int)` built and read in a top-level `#run`. A `Table(K, V)` field of a generic struct of the program's own, `Index :: struct (T: Type) { by_name: Table(string, T); }`. A `Table(Vec2, int)` written inside a generic's instance is refused with that instance's chain.

   Tests: Task 3's `basic_table_keys` (`.build.out`) and `tests/errors/basic_table_keys`.

---

### Task 1: Maths, generic

**Spec sections:**
- 7.11's new paragraph **Basic's generics.**: its maths part (Decision 3).
  - A ```` ```rig ```` block: `min(3, 7)`, `max(2.5, 1.5)`, `clamp(cast(u8) 9, 0, 5)`, `abs(-4)`, `sqrt(cast(float64) 2)` printed with `print_float(x, 6)`, and `min(Mode.C, Mode.B)`, with its `text` output.
  - A ```` ```rig error ```` block: `sqrt("x")`, `abs(true)`, and `n := 2; r := sqrt(n);`.
- 7.2's example: `log` becomes `trace`, the same output.
- 7.11's example at 4100: `max` becomes `larger`, the same output.

**Files:**
- Modify: `modules/Basic/math.rig` (all), `modules/Basic/libc.rig:170-172, 211-212` (comments)
- Modify: `tests/run/basic_math.rig` (calls only: the `.out` is unchanged), `tests/run/basic_builder.rig:29`, `tests/run/basic_print_format.rig:16, 62, 113`, `tests/run/generic_procedures.rig` (`max` to `larger`, header comment line 7)
- Create: `tests/run/basic_math_generic.rig`, `.out`, `.build.out`; `tests/errors/basic_math_refusals.rig`, `.err`
- Modify: `docs/rig-spec.md`, `modules/Basic/README.md:102-129` and its intro (line 3), `site/features.md:15` (the maths phrase)

**Interfaces** (Produces, `math.rig`):
```rig
min   :: (a: $T, b: T) -> T
max   :: (a: $T, b: T) -> T
clamp :: (value: $T, low: T, high: T) -> T
abs   :: (value: $T) -> T                      // #modify: integer or float types
sqrt, cbrt, sin, cos, tan, asin, acos, atan, exp, exp2, log, log2, log10, floor, ceil, round, trunc :: (x: $T) -> T
atan2 :: (y: $T, x: T) -> T
pow   :: (base: $T, exponent: T) -> T
hypot :: (x: $T, y: T) -> T
mod   :: (a: $T, b: T) -> T                    // each float one: #modify of Decision 3
```

- [ ] **Step 1: Write the failing tests.**
  - `basic_math.rig`: rewrite every call in place with the new name.
    - The type each old name fixed is given by a typed argument where every argument is untyped: `min_float64(0.5, 0.25)` becomes `min(cast(float64) 0.5, 0.25)`, `sin_float64(PI)` becomes `sin(cast(float64) PI)`, and `max_u64(18446744073709551615, 1)` becomes `max(cast(u64) 18446744073709551615, 1)`.
    - `basic_math.out` must not change. Its labels, `sqrt_float64:` and the rest, are strings the test prints (`start_line("sqrt_float64")`), and they stay as they are: they say which type each line is.
    - Update the header comment, which names the per-type procedures.
  - `basic_math_generic.rig` (new):
    - **Header:** a comment saying what it shows and why.
    - **`min`/`max`/`clamp`:**
      - over `u8`, `s32`, `float32` and `Mode :: enum { A; B; C; }`;
      - over `Money :: struct { cents: int; }` with `operator <` and `operator >` declared.
    - **`abs`:**
      - on `cast(s8) -128` (prints `-128`), a `u64` 5 and a `float32` `-0.0`;
      - type-pinned results: `a: s8 = abs(x8);`, `d: float64 = sqrt(two64);` and `f: float32 = sqrt(2.0);`.
    - **The `untyped` line:** `print_float(sqrt(2), 4)` and `print_float(sqrt(2.0), 4)`, both `1.4142` (Q2: `sqrt(2)` is the `float32` instance).
    - **Every float function:** once with a `float32` and once with a `float64` argument, so both branches are instantiated (Review Focus 2). Print at `basic_math`'s decimals.
    - **The `#run` lines:** a top-level `#run { print("{} {}\n", min(3, 4), sqrt(cast(float64) 16)); }`, for its `.build.out`, and `R :: #run clamp(12, 0, 10);`, printed by `main`.
  - `tests/errors/basic_math_refusals.rig`:
    - `sqrt("x")` gives `'sqrt' refused T = string: sqrt takes a float32 or a float64`.
    - `pow(true, true)` gives the `pow` refusal.
    - `abs(Vec2.{})` gives `'abs' refused T = Vec2: abs takes an integer or a float`.
    - `n := 2; r := sqrt(n);` gives the conversion message of Review Focus 1.
    - `m := min(Vec2.{}, Vec2.{});` gives the body's `'<' needs numbers, not 'Vec2'` at `@MODULES@/Basic/math.rig`, then its `in 'min' with T = Vec2, called at ...` line.
    - Each sits on its own line, in source order.
  - `basic_print_format.rig`: `log` becomes `trace` (the `.out` is unchanged). `generic_procedures.rig`: `max` becomes `larger`, with its comment (its `.out` and `.build.out` are unchanged).
- [ ] **Step 2: Run** `.\bin\run-tests.exe`. The new tests fail (unknown `sqrt`, ...), and `basic_math`, `basic_builder` and `basic_print_format` fail to compile, since the new names aren't declared yet.
- [ ] **Step 3: Implement** Decision 3 in `math.rig`:
  - Rewrite the header: one procedure per operation, generic over its types; `#modify` restricts the float functions and `abs`; untyped arguments meet it as any generic's do (spec 7.11).
  - Fix `libc.rig`'s comments.
  - Spec: Decisions 2 and 10. README Math section: one bullet per procedure with its signature, the edge cases kept, and a sentence on untyped arguments (Review Focus 1). README intro and `site/features.md`: "min, max, clamp and abs for any ordered type, π and C's math functions, one name each for float32 and float64".
- [ ] **Step 4: Run all tests** on both hosts.
- [ ] **Step 5: Commit** `Make Basic's maths generic: min, max, clamp, abs, sqrt and the rest`. Push. Add the maths names to the PR body's lists.

### Task 2: Sorting and searching, typed

**Spec sections:**
- 7.11's **Basic's generics.**: the sorting part. The example sorts a `[]string` with `less_string`, then searches it with `compare_string`. The error block gives `sort(bytes, less_int)` with a `[3]u8`, and `sort(numbers, larger)` with a generic `larger`.

**Files:**
- Modify: `modules/Basic/sort.rig` (all), `modules/Basic/directory.rig:243`, `modules/Basic/memory_debugger.rig:309-311, 340`
- Modify: `tests/run/basic_sort.rig`, `.out` (only the lines Step 1 names change), `tests/run/basic_caller_locations.rig:144`, `tests/run/basic_context_defaults.rig:185`, `tests/run/memory_debugger_basic.rig:100`
- Create: `tests/errors/basic_sort_mistakes.rig`, `.err`
- Modify: `docs/rig-spec.md`, `modules/Basic/README.md:316-326, 593`, `site/features.md:15` ("sorting and searching over any view, by a typed comparison")

**Interfaces** (Produces, `sort.rig`; Decision 4):
```rig
SORT_INSERTION_MAX :: 4;
sort_by_insertion :: (items: []$T, less: (a: T, b: T) -> bool)
sort_by_merging   :: (items: []$T, scratch: []T, less: (a: T, b: T) -> bool)   // scratch.count >= items.count / 2
sort :: (items: []$T, less: (a: T, b: T) -> bool, allocator: Allocator = context.allocator, loc: Source_Code_Location = #caller_location)
binary_search :: (items: []$T, key: $K, compare: (key: K, element: T) -> int) -> int, bool
less_int       :: (a: int, b: int) -> bool
less_float64   :: (a: float64, b: float64) -> bool    // NaN after every number, as today
less_string    :: (a: string, b: string) -> bool
compare_int    :: (key: int, element: int) -> int
compare_string :: (key: string, element: string) -> int
memory_debugger_less :: (a: Memory_Debugger_Record, b: Memory_Debugger_Record) -> bool
```

- [ ] **Step 1: Write the failing tests.**
  - `basic_sort.rig`: rewrite in place. A struct's comparison (`less_key`, `less_counted`, `compare_checked`) takes values, `(a: Keyed, b: Keyed)`.
    - Keep these: the counting of comparisons (n log n bound, n for sorted input), stability, the insertion fallback with a refusing allocator, NaN ordering, and `binary_search`'s lower bound.
    - The calls that pass an element size of 0 or less, or one too large for the scratch, have no typed form. Their lines change so:
      - `none and one:` stays, from the empty view and the one element; its `5, 0` and `5, -8` calls go.
      - `too large for scratch:` and `largest scratch:` go (Decision 4: no type is that large).
      - `merging no size:` and `insertion no size:` stay, `comparisons 0`, from a `[6]Empty` and a view of one element; the `-8` calls go.
      - `search no size:` becomes `search no size: 0/false`, from a `[6]Empty` (Decision 4); the `-8` result goes.
      - `search inside:` stays. `compare_checked` takes `(key: int, element: int)` and notes an element that isn't one of `sorted`'s, since a read outside the view is now the view's own bounds check. `calls for none` counts its calls for an empty view.
    - Add these lines to `.out`:
      - `empty elements: done`, after `sort` and `binary_search` of a `[4]Empty` (Review Focus 4);
      - `dynamic: [1, 2, 3]`, from a sorted `[..]int`;
      - `run: 1009`, from `R :: #run sorted();` sorting an `[4]int` while compiling;
      - `search by key: 3/true 7/false`, searches for the keys 2 and 4 in the sorted `[7]Pair` (keys 1 1 1 2 2 3 3) with `compare_key :: (key: int, element: Pair) -> int`, so `K` and `T` differ (today's test has no such search).
    - Every other line stays.
  - `basic_caller_locations.rig:144`: `sort(values, less_int);`, where `values` is the view `sort(values.data, 7, ...)` used (keep the line and the column of `sort`). `basic_context_defaults.rig:185` likewise. Both `.out`s are unchanged.
  - `tests/errors/basic_sort_mistakes.rig`, each case on its own line:
    - `sort(bytes, less_int)` with `bytes := u8.[3, 1, 2];` gives `argument 2 of 'sort' has type '(int, int) -> bool', which can't be converted to '(u8, u8) -> bool'`.
    - `sort(numbers, larger)`, with a generic `larger`, gives `'larger' is generic; call it, or wrap one instance in a procedure`.
    - `sort(numbers, by_pointer)`, with `by_pointer :: (a: *int, b: *int) -> bool`, today's way of comparing, gives `argument 2 of 'sort' has type '(*int, *int) -> bool', which can't be converted to '(int, int) -> bool'`.
    - `binary_search(numbers, "x", compare_int)`: `"x"` binds `K = string`, so it gives `argument 3 of 'binary_search' has type '(int, int) -> int', which can't be converted to '(string, int) -> int'`, at `compare_int`.
- [ ] **Step 2: Run** `.\bin\run-tests.exe`: the rewritten tests fail.
- [ ] **Step 3: Implement** Decision 4, with `directory.rig` and `memory_debugger.rig`'s callers:
  - `directory.rig` builds its `[]string` view before sorting.
  - `memory_debugger.rig`'s report sorts a `[]Memory_Debugger_Record` view of `live`.
  - Rewrite the file header: why a merge sort, why stable, the scratch, and the fallback, without the byte moves.
  - Update the spec (Decision 10) and the README section.
- [ ] **Step 4: Run all tests** on both hosts. Every `memory_debugger_*` `.out` is unchanged.
- [ ] **Step 5: Commit** `Sort and search typed views with typed comparisons`. Push. Update the PR body's lists.

### Task 3: Hash tables, generic

**Spec sections:**
- 7.11's **Basic's generics.**: the tables part.
  - The example: a `Table(string, int)` of ages and a `Table(Mode, string)`, gone over with `table_entry`.
  - The error block: `t: Table(float64, int);` gives `'Table' refused K = float64, V = int: a table's key is a string, an integer, an enum or a pointer`, and `h := hash(1.5);` gives `'hash' refused T = float32: hash takes a string, an integer, an enum or a pointer`.
- 7.12's **Refusals**: one sentence, "Basic's `Table` and `hash` refuse a key they can't hash this way (section 7.11)".

**Files:**
- Modify: `modules/Basic/table.rig` (all), `modules/Basic/memory_debugger.rig` (Fact 5's lines)
- Modify: `tests/run/basic_table.rig`, `.out` (Step 1 names the lines that change), `tests/run/basic_table_entry_bounds.rig`, `tests/run/basic_table_overflow.rig`, `.out`, `tests/run/basic_caller_locations.rig:151-171`, `.out`, `tests/run/basic_context_defaults.rig:117-128`, `.out`, `tests/run/memory_debugger_basic.rig:63-71` (its `.out` is unchanged)
- Rename: `tests/run/basic_int_table_entry_empty.*` to `basic_table_entry_empty.*` (`git mv`), rewritten
- Create: `tests/run/basic_table_keys.rig`, `.out`, `.build.out`; `tests/errors/basic_table_keys.rig`, `.err`
- Modify: `docs/rig-spec.md`, `modules/Basic/README.md:290-314, 583`, `site/features.md:15` ("hash tables typed by key and value, `Table(string, int)`")

**Interfaces** (Produces, `table.rig`; Decisions 6, 7):
```rig
Table_Entry_State :: enum { EMPTY; USED; REMOVED; }              // unchanged
hash_bytes :: (data: *u8, count: int) -> u64                      // unchanged
hash_takes :: (info: *Type_Info) -> bool
hash       :: (key: $T) -> u64                                     // #modify: hash_takes
Table_Entry :: struct (K: Type, V: Type) { hash: u64; state: Table_Entry_State; key: K; value: V; }
Table       :: struct (K: Type, V: Type) #modify { ... } { count: int; removed: int; capacity: int; entries: *Table_Entry(K, V); allocator: Allocator; }
table_probe     :: (table: Table($K, $V), key_hash: u64, key: K) -> int, int     // found or -1, where it would go or -1
table_make_room :: (table: *Table($K, $V), loc: Source_Code_Location)            // grows or rehashes, frees the old entries
table_init   :: (table: *Table($K, $V), allocator: Allocator = context.allocator)
table_set    :: (table: *Table($K, $V), key: K, value: V, loc: Source_Code_Location = #caller_location) -> *V
table_find   :: (table: Table($K, $V), key: K) -> *V
table_remove :: (table: *Table($K, $V), key: K, loc: Source_Code_Location = #caller_location) -> bool
table_entry  :: (table: Table($K, $V), index: int) -> bool, K, *V
table_free   :: (table: *Table($K, $V), loc: Source_Code_Location = #caller_location)
// memory_debugger.rig: Memory_Debugger.records: Table(*void, Memory_Debugger_Record)
```

- [ ] **Step 1: Write the failing tests.**
  - `basic_table.rig`: a `Table(string, int)` and a `Table(int, int)` in place of the two kinds. `same_string_key` and `same_int_key` become comparisons through `table_probe`. Of the 39 lines of `.out`:
    - `same key:` stays, now through `table_probe`;
    - `bool values: entry size 32, aligned true` stays, its size now read as `size_of(Table_Entry(int, bool))` (32, as `entry_size` was) and its alignment from `table_entry`'s value addresses;
    - `null value:`, `null over a value:` and `negative value size:` go, since values are passed by value and have a type;
    - `own value set while growing:` keeps its numbers (2 allocations, 2 frees);
    - a new line `zeroed table: 1 16` (Q3): set without `table_init`, then the count and the capacity.

    Every other line is unchanged.
  - `basic_table_entry_empty` (renamed): a `Table(int, int)`. Its `.err` is unchanged, `@MODULES@/Basic/array.rig:27:23: runtime error: index 0 is out of bounds (count 0)`.
  - `basic_table_entry_bounds`: a `Table(string, int)`. Its `.out` and `.err` are unchanged.
  - `basic_table_overflow`: a `Table(int, int)` over the refusing allocator. The `entry size` line goes from its `.out` (no value size to overflow), and `asked for 9223372036854775807` becomes `asked for 512`: 16 entries of `size_of(Table_Entry(int, int))`, 32 bytes. Its `.err` is unchanged, `memory.rig:46:29`. Its header comment, which is about the entry size's overflow, is rewritten.
  - `basic_caller_locations` and `basic_context_defaults`: `Int_Table` becomes `Table(int, int)` in place.
    - Their `.out` lines labelled `int_table_*` become `table_* (int keys)`.
    - The places are unchanged.
    - In `basic_caller_locations.out`, under the third `table_set` (line 159, the set that grows the table), `FREE 159:9` now comes before the new key's `ALLOCATE 159:9`, since `table_make_room` gives the old entries back before the set copies its key (Decision 7). It was `ALLOCATE`, `ALLOCATE`, `FREE`.
    - `table_remove` of an int key now takes `loc`, so `basic_caller_locations` gains no line: an int key frees nothing.
  - `basic_table_keys.rig` (new):
    - **Key types:** `string`, `u8`, `s64`, `Mode`, `Look :: enum_flags { R; G; }` (`.R | .G` as a key), `*int` and `Entity :: u32;`, each set, found, removed and found missing.
    - **Value types:** `[3]int`, `Shape :: union #tagged {...}` and `Empty`.
    - **Nested in a generic:** an `Index :: struct (T: Type) { by_name: Table(string, T); }` of the program's own.
    - **A zeroed table** set without `table_init`.
    - **The `#run`:** a top-level `#run` that builds a `Table(string, int)` and prints its count and one value (its `.build.out`).
    - Pointer keys print no addresses: only `true` or `false` and counts.
  - `tests/errors/basic_table_keys.rig`:
    - `t: Table(float64, int);` and `u: Table(Vec2, int);` give the `Table` refusals.
    - `h := hash(true);` gives the `hash` refusal.
    - `wrap :: (v: $T) { t: Table(T, int); }` called with `1.5` gives the `Table` refusal, then `    in 'wrap' with T = float32, called at ...`.
    - `table_set(*ages, 5, 1)` on a `Table(string, int)` gives the argument conversion message.
- [ ] **Step 2: Run** `.\bin\run-tests.exe`: the rewritten and new tests fail.
- [ ] **Step 3: Implement** Decisions 6 and 7, and Decision 5's `records`.
  - `memory_debugger.rig` keys by the `*void` address (8 bytes, the same hash as the `int` today) and reads `table_find`'s `*Memory_Debugger_Record` without a cast.
  - Rewrite the file header:
    - one table type, generic over key and value;
    - the layout;
    - probing and growth;
    - why `hash` refuses what it refuses: a float's `0.0` and `-0.0` are equal with different bytes, a struct may have padding;
    - `loc`.
  - Update the spec and the README section: one bullet per name with its signature, and the zeroed table.
- [ ] **Step 4: Run all tests** on both hosts. Every `memory_debugger_*` and `break_at_allocation` expectation is unchanged.
- [ ] **Step 5: Commit** `Make Basic's hash tables generic: Table(K, V), hashed by hash(key)`. Push. Update the PR body's lists.

### Task 4: Preload, the docs, and Basic in the debugger

**Spec sections:**
- **3.17 Why they are built in:** rewritten per the issue. Generics can express the nine procedures' signatures now (`array_add :: (array: *[..]$T, item: T)`). As Preload procedures they would lose two things: a caller's `#no_abc` turning off their bounds checks (section 7.7), and their runtime errors at the caller's line (this section). So the compiler checks each call against its array's `T` and calls Preload's helper. Keep the paragraph's `Any` and `..T` argument, now as history.
- **10.7:** one sentence. A Basic generic's instance is a subprogram like any other: `table_set(K = string, V = int)` in a backtrace, and `Table(string, int)` as a struct type. Say what the tests found.

**Files:**
- Modify: `docs/rig-spec.md`, `src/checker.cpp:4554-4557`, `src/checker.h:950-955`, `modules/Basic/print.rig:28` (comments, Fact 9)
- Modify: `modules/Preload/module.rig:58-59` (`Allocator_Proc`, Q5), `modules/Preload/README.md` (The allocator; Waiting on the language), `modules/Basic/README.md:3, 595-601`, `site/features.md:15` (Preload's sentence names `Allocator_Proc`), `README.md` (one line, below)
- Create: `tests/debug/basic_generic.rig`, `.gdb`, `.gdb.expect`, `.cdb`, `.cdb.expect`

**Interfaces:**
- Consumes: Tasks 1-3's signatures.
- Produces: `Allocator_Proc :: (mode: Allocator_Mode, size: int, old_size: int, old_memory: *void, data: *void) -> *void;` in Preload (Q5). No other new name.

- [ ] **Step 1: Write the failing tests.**
  - `tests/debug/basic_generic.rig`:
    - **Header:** a comment in the style of `generics.rig`.
    - **Its `main`:**
      ```rig
      ages: Table(string, int); table_set(*ages, "ada", 36);
      numbers := int.[3, 1, 2]; sort(numbers, less_int);
      small := min(cast(u8) 3, 4);
      root := sqrt(cast(float64) 2);
      ```
      then one `print` of `ages.count`, `numbers`, `small` and `root`. Each statement is on a line of its own.
    - **`.gdb`:** `break 'table_set(K = string, V = int)'`, `run`, `bt 2`, `whatis *table` (`type = struct Table(string, int)`), `print key`, `delete`, `break 'sort(T = int)'`, `continue`, `print items.count`, `break 'min(T = u8)'`, `continue`, `bt 1`, `finish`, `continue`.
    - **`.cdb`:** `generics.cdb`'s setup lines, `x basic_generic!table_set*`, `bp @!"basic_generic!table_set(K = string, V = int)"`, `bp @!"basic_generic!sort(T = int)"`, `g`, `p`, `k 2`, `dv /t`, `g`, `p`, `k 1`, `q`.
    - **Expectations:** the instance names, `struct Table(string, int)`, `items.count` 3, and `main` as each one's caller.
    - Never `whatis` a pointer-argument instance in gdb (Fact 11). Print no addresses.
  - Generate the expectations from the real output and read them line by line. If a debugger shows another name, fix the cause, not the expectation.
- [ ] **Step 2: Run** the tests on Windows, and on Linux with `RIG_DEBUGGER_TESTS=required`.
- [ ] **Step 3: Implement**:
  - **Comments:** Fact 9's comments say that the procedures stay built in, and why, pointing at spec 3.17. `print.rig:28` says that one walk writes to either a builder or standard output, which needs no generics.
  - **Preload:** `Allocator_Proc`, used by `Allocator.proc`. The README's "Waiting on the language" loses its alias bullet, and the section goes if it's empty.
  - **Basic's README:**
    - The intro names the tables as `Table(K, V)`, and sorting as over views.
    - "Waiting on the language" drops the alias and generics bullets. It keeps named arguments, and `Time` if still true.
  - **`README.md`:** one new line after Generics: `- **A generic library:** Basic's hash tables, Table(string, int), its sort and binary search over any view, and min, max, sqrt and the rest of its maths for every type they fit.` (in its own words, one line).
  - **`site/features.md`:** reread the Modules item as a whole, so that its three phrases from Tasks 1-3 read as one sentence.
- [ ] **Step 4: Run all tests** on both hosts.
- [ ] **Step 5: Commit** `Say why array procedures stay built in; show Basic in debuggers`. Push.

### Task 5: The ECS-style test program

**Spec sections:** none. This task checks the milestone's intent and changes no rule. If it finds a bug, fix it here, with the spec line the fix needs.

**Files:**
- Create: `tests/run/ecs.rig`, `.out`, `.build.out`; `tests/errors/ecs_mistakes.rig`, `.err`

**Interfaces:**
- Consumes: Tasks 1-4. Produces nothing.

- [ ] **Step 1: Write the tests.** `tests/run/ecs.rig` opens with a comment saying that it's the milestone's end-to-end check (issue #230, the milestone design's Intent) and which feature each part uses. Use only Fact 12's names.
  - **Types:**
    - `Entity :: u32;`, a type alias (3.22).
    - `Vec2 :: struct { x: float; y: float; }`, with `operator +`, `operator -`, `operator * :: (v: Vec2, s: float) -> Vec2 #symmetric` and `operator ==`. `+=` comes from the derived form (7.13).
    - `Position :: struct { using at: Vec2; }` and `Velocity :: struct { using by: Vec2; }` (`using`, 3.21).
    - `Health :: struct { points: int; most: int; }`.
    - `Components :: enum_flags { POSITION; VELOCITY; HEALTH; }`, the signature.
    - `Kind :: enum { PLAYER; ENEMY; ROCK; }`.
    - `Damage :: struct { target: Entity; amount: int; }`.
    - `Event :: union #tagged { spawned: Entity; damaged: Damage; healed: Damage; died: Entity; }`.
    - `Bits :: union { f: float32; u: u32; }` (a C union), whose `u` folds the positions' bits into a checksum.
    - `Recent :: struct (T: Type, N: int) { items: [N]T; count: int; }`, the last `N` events, for a generic struct with a constant parameter.
  - **The world:**
    - `World :: struct { next: Entity; kinds: Table(Entity, Kind); signatures: Table(Entity, Components); positions: Table(Entity, Position); velocities: Table(Entity, Velocity); healths: Table(Entity, Health); events: [..]Event; recent: Recent(Event, 4); }`.
    - It's zeroed, and its tables are set without `table_init` (Q3).
  - **Typed component storage:**
    - `storage :: (w: *World, $T: Type) -> *Table(Entity, T) #modify { return T == Position || T == Velocity || T == Health, "a component is a Position, a Velocity or a Health"; }`, choosing the table with `#if T == ...`.
    - `add :: (w: *World, e: Entity, component: $T)`, which sets the component and ORs `component_flag(T)` into the signature. `component_flag :: ($T: Type) -> Components` has the same `#modify`.
    - `get :: (w: *World, e: Entity, $T: Type) -> *T`, through `table_find`.
    - `has :: (w: *World, e: Entity, needed: Components) -> bool`, which is `(signature & needed) == needed`.
  - **Systems:**
    - **Movement:** gather the entities with `.POSITION | .VELOCITY` from `table_entry`, then `sort` them with `less_entity :: (a: Entity, b: Entity) -> bool`. Then `p.at += v.by * dt;` in id order. Use `dt := 0.5`, so every float is exact.
    - **Lookup:** `binary_search(ids, target, compare_entity)` finds one entity among the sorted ids.
    - **Damage:** `clamp`, `max` and `min` on health points, and `abs` of a signed difference. `sqrt` of a squared length, printed with `print_float(x, 2)`.
    - **Labels:** `if #complete kind == { case .PLAYER; ...; case .ENEMY; ...; #through; case .ROCK; ... }`.
    - **Events:** `process :: (w: *World)` drains `events` in a swapped queue, so events added while handling go to the next round. It switches on each `Event` with a case for every member and no `case;`, so the switch is complete (3.20). `.damaged` to 0 points pushes `.died`, and `.died` removes the entity from every table and from the signatures. Each event also goes into `recent`.
  - **Output:**
    - **The simulation:** `simulate :: (steps: int) -> int` spawns a player, two enemies and a rock, runs `steps` rounds, and returns a checksum. `SUMMARY :: #run simulate(3);`.
    - **The `#run`:** a top-level `#run { print("while compiling: {}\n", SUMMARY); }`, which gives the `.build.out`.
    - **`main`:** runs `simulate(3)` again, printing each round's positions (by id), healths and events by member name. It finally prints `same as while compiling: true`.
    - Nothing prints an address or a hash-order iteration.
  - **`tests/errors/ecs_mistakes.rig`**, each case on its own line:
    - `get(*w, e, int)` gives `'storage' refused T = int: a component is a Position, a Velocity or a Health`, at `get`'s call of `storage`, then `    in 'get' with T = int, called at tests/errors/ecs_mistakes.rig:L:C`: `get` has no block of its own, so the refusal is `storage`'s, inside `get`'s instance (probed).
    - A switch on `Event` that leaves out `.died` gives `this switch doesn't handle 'Event.died'; add its case or a 'case;'`.
    - `positions: Table(Vec2, int);` gives the `Table` refusal.
    - `p.at * v.by` with no `Vec2 * Vec2` operator gives today's `'*' needs numbers, not 'Vec2'`.
- [ ] **Step 2: Run** `.\bin\run-tests.exe`. Read `ecs.out` and `ecs.build.out` by hand against the rules: three rounds of positions moved by `v * 0.5`, health clamped at 0, the died entity gone from every later round, and the checksum the same both times.
- [ ] **Step 3: Fix** whatever it finds, in the library or, with a unit test, in the compiler.
- [ ] **Step 4: Run all tests** on both hosts. Then build `release` on both hosts and run both test programs, then build the site (Global Constraints).
- [ ] **Step 5: Commit** `Add an ECS-style program that uses every milestone 5 feature`. Push. Then run the independent review, and mark the PR ready once its findings are fixed.

## Limitations found by the probes

These are what the issue's Decisions run into. None blocks them, but each shapes what users see.

1. **Untyped arguments take their default type.**
   - The generic replaces a name that fixed the type. `sin(PI)` and `sqrt(2.0)` become `float32`, where `sin_float64(PI)` was `float64`.
   - `max(18446744073709551615, 1)` still works, a literal past `int`'s largest being a `u64`, but `clamp(7, 10, 20)` is `int`'s, and a `u64` one needs `cast(u64) 7`.
   - `sqrt(2)` binds `T = int` unless `#modify` maps it (Q2).
   - Tests and examples that meant `float64` must say so with a typed argument.
2. **A ready-made comparison serves one element type.** Procedure types convert only to themselves, and a generic can't be passed as a value. So `less_int` sorts `[]int` but not `[]s64`, `[]s32` or `[]u8`, and programs write their own comparison for those. The issue keeps the `less_*` procedures as they are, and this plan adds no others.
3. **`hash`'s own refusal comes late.** It only surfaces when a table procedure is instantiated, inside that instance, with a chain line. A `Table(float64, int)` that is only declared compiles. `Table`'s own `#modify` fixes this (Decision 7, Q4).
4. **`#modify` can't use `#if T == ...`.** It also can't pass `T` to a helper. The blocks use `if` and `type_info(T)`, and the shared check is `hash_takes(*Type_Info)`.
5. **New top-level names collide with programs that declare the same names.** Two tests and two spec examples in the repository do (Fact 7, Q1).
6. **Generic bodies are only checked when instantiated.** So the tests must reach every branch (Review Focus 2).
7. **gdb reads some instance names as C++ declarations**, as #227 found for `Box(*u8)` (`Box* u8` under `whatis`; `whatis/r` shows it right). Spec 10.7 says an instance of two arguments, `Two(*u8, int)`, reads as no declaration and shows as written, so `Table(*void, Memory_Debugger_Record)` should too; no test looks at it.

## Not in this plan

- Moving the nine resizable-array procedures into Preload (the issue: they stay built in).
- Making `print`, `numbers.rig`'s parsers or `random.rig` generic (outside the issue's tables, sorting and maths).
- New ready-made comparisons beyond today's (`less_s64`, `less_float32` and the like).
- Overloading by name, constraints on generics (milestone non-goals).

## Settled by the maintainer

- **Q1, `log` and `hash`:** the issue's names. Basic has `log`, `log2`, `log10` and `hash`. The repository's two logging `log`s (tests/run/basic_print_format.rig and spec 7.2's example) are renamed `trace`, and the release notes list the clash.
- **Q2, `sqrt(2)`:** each float function's `#modify` block maps an integer `T` to `float32`, the type an untyped number takes as a float (spec 3.12), so `sqrt(2)` is `sqrt(2.0)`. A typed `int` argument still fails at the argument with the conversion message.
- **Q3, zeroed table:** a zeroed `Table(K, V)` works. Its first set takes `context.allocator` and keeps it, as a `[..]T` does (spec 3.17); `table_init` only chooses another allocator.
- **Q4, unhashable keys:** refused by `hash`'s block and also by `Table`'s own `#modify`, at the `Table(float64, int)` the user wrote, used or not. Both share the public helper `hash_takes`.
- **Q5, `Allocator_Proc`:** Preload gains `Allocator_Proc` (Jai's name), used for `Allocator.proc`, and its README no longer says type aliases don't exist.
