# rig test: design

Status: approved, 2026-12-06. Part of milestone 7, tools (`docs/superpowers/specs/2026-11-11-rig-language-design.md`, section 11: "`rig test` runs procedures marked as tests").

## Intent

A Rig programmer marks procedures as tests with `#test`, and `rig test` finds them, builds a test program and runs it. Today a program that wants tests writes its own runner and keeps a list of its tests by hand: the playground's `TESTS :: Test.[...]`, rig-json's `tests/support/check.rig` with `run.ps1` and `run.sh`. A test missing from the list never runs and nothing says so, and every project writes its runner again.

What this gives:

- **Discovery.** A test is a test because it says `#test`; there is no list to keep.
- **Tests stay out of the program.** `rig build` checks them but doesn't put them in the executable.
- **One way to test.** Every program, project and library tests with the same command, the same output and the same exit status, which CI reads.
- **Tests beside the code.** A test in the file it tests reaches that file's `#scope_file` procedures, which a test program of its own can't.

## Goals, non-goals, anti-goals

**Goals**

- `#test` on a procedure, `rig test FILE.rig`, `rig test MODULE_DIR`, a filter.
- A `Testing` module shipped with rig (`modules/Testing`): the checks, the runner, its output. It starts from the playground's (`rig-playground/modules/Testing/module.rig`, below).
- Windows and Linux alike.

**Non-goals** (later, maybe)

- Finding tests while compiling (a `#run` that asks for every `#test` procedure). That is notes and compile-time reflection, a bigger feature (Approaches, B); `#test` may become sugar for it.
- Running each test in a process of its own, or restarting after a crash (Decisions, 4).
- Running `rig test` with no file, or finding `*_test.rig` files.
- VS Code's Test Explorer, a "Run test" link above each `#test`, debugging a single test from the editor.
- Moving Rig's own tests (`tests/run`, `tests/errors`, the C++ unit tests) to `rig test`, and moving rig-json to `#test`.
- Setup and teardown hooks, parallel tests, benchmarks.

**Anti-goals** (would make this a failure even if it works)

- A hidden import: a file that uses `Test_State` imports `Testing` itself, as it imports `Basic`.
- Exceptions or unwinding to stop a test. A check gives a `bool`; a test that must stop returns.
- Test code in the executable `rig build` makes.
- Policy in the compiler: what a test run prints, how it counts, leaks and filters, is Rig code in `Testing`, which a project can replace. The compiler only finds the tests and starts the runner.

## Constraints

- The spec (`docs/rig-spec.md`) is the source of truth: `#test` and `rig test` get their sections, messages included, in its style.
- C-style C++23 in `src/`, as the rest of the compiler.
- No network, no new dependency.
- Lowering emits every procedure of the program, called or not (`src/lower.cpp`, around line 5984), so leaving tests out of `rig build` is work, not a side effect.
- A runtime error (section 8.1) writes one line with its place and ends the process with status 101: no stack trace at run time. So the runner has to say which test is running before it runs it, or a crash can't be traced to its test.
- A project's own module takes the place of rig's of the same name (section 2.14): a project with its own `modules/Testing` (the playground has one) gets its own runner.

## Approaches

- **A. `#test` and `rig test`, the runner in Rig (chosen).** The compiler collects the `#test` procedures and makes a `main` that hands them to `Testing`'s runner. Small, and the policy stays in Rig. As Odin does (`@(test)` and `odin test`).
- **B. Notes and compile-time reflection.** `@test` on a procedure, and a `#run` that asks the compiler for every procedure with a given note; the runner finds its tests itself. More general (benchmarks, registration, serialization), but a language feature of its own, and `rig test` would still be wanted on top. Not now; A doesn't close it off.
- **C. A library alone.** What the playground has: a `#run` or `main` calling `run_tests` on a list kept by hand. Needs no compiler change, but the list is the problem this solves.

Chosen: A.

## Decisions

### 1. `#test`

```rig
#import "Testing";

min_max :: (values: []int) -> int, int { ... }

test_min_max :: (t: *Test_State) #test {
    lo, hi := min_max(.[7, 3, 9]);
    expect_equal(t, lo, 3);
    expect_equal(t, hi, 9);
}
```

- A directive after the signature, where `#c_call` and `#no_abc` go (`src/parser.cpp`, around line 2590): Rig's twenty-first (section 2.7).
- The procedure takes exactly one parameter, a `*Test_State`, and returns nothing. The test's name is the procedure's.
- Which `Test_State`: the one the test's own scope sees, through its own `#import "Testing"`, as any type name is resolved (my call, from the builder's read). The program and the project's modules find the same `Testing` (section 2.14), so the tests that run all share the runner's. A library's tests may see another `Testing` (a library's imports look only at its lock and at rig's modules); they're checked against that one, and never run (decision 3). A `#test` whose scope sees no `Test_State` is the usual unknown-name error.
- It may be in any scope: the program's, a module's, `#scope_file`, `#scope_module`. The runner reaches it wherever it is.
- **Only `rig test` runs a test.** A `#test` procedure can't be called or used as a value anywhere, by run-time code, a `#run` or a constant alike: `'test_add' is a test (#test): only rig test runs it` (the wording the spec's to settle). So a test never runs twice, and nothing in a program can reach one. What tests share goes in procedures without `#test`, and a list of tests kept by hand (approach C) holds procedures without `#test` too.
- `rig build` and `rig check` check a `#test` procedure as any other, so a test can't rot unseen. `rig build` leaves it, and what only it reaches, out of what it lowers; since nothing else may use a test, that is every `#test` procedure.

### 2. What `rig test` takes

```text
rig test FILE.rig [FILTER] [--no-bounds-checks] [--link FILE]... [--dynamic NAME]...
rig test DIR [FILTER] ...
```

- **A file**: the program whose main file it is, as `rig build` reads it. Its `main` isn't needed, and isn't called when there is one.
- **A directory with a `module.rig`, or a `module.rig`**: that module, imported by its name as a program's `#import` would import it, so its `#scope_module` and `#scope_file` mean what they mean to its users. Its project is the one around it (the nearest `rig.lock`, section 10.1), so its own `#import`s find what they would. Modules are found by name, never by path (section 2.14), so the directory must be the one `#import "NAME"` finds from that project, NAME being the lock's `module` line for the project's own module and the directory's name otherwise; anything else is an error saying which module that name finds instead, or, for a project root whose lock names no module, that a `module NAME` line is needed (my call, from the builder's read: strict now, loosened later if needed). A shadowed rig module or a vendored library copy is refused this way. Its tests are named `NAME.test_x`.
- **The filter**: a test runs when its name contains it. It goes to the test program as its first command-line argument; the runner applies it.
- The options are `rig build`'s, but `-o` and `--quiet`, with the same meanings.

### 3. Which tests run

The tests of the code the project's programmer wrote:

- every `#test` in the program's own scope: the main file and every file it loads;
- every `#test` in the modules of the project that the program imports, directly or not: the project's own module (`PROJECT/module.rig`, named by the lock's `module` line) and the modules in `PROJECT/modules/` that aren't libraries (no line in `rig.lock`).

Never those of a library (`rig get`, in the cache or vendored in `modules/NAME`) or of a module shipped with rig. `rig test DIR` on one module runs that module's tests alone.

A module's tests are named with the module's name first, `Testing.test_values_differ`; the program's by their names alone.

### 4. One process, and a crash ends the run

`rig test` builds the test program and runs it once; every test runs in that process, in order (the program's in load order, then each module's). A runtime error in a test ends the run with status 101, as any program's: the tests after it don't run. The runner writes each test's name, and flushes it, before running it, so the runtime error's line follows the name of the test that crashed.

### 5. The test program

`rig test` makes a `main` that passes the tests, each a `Test.{name, procedure}`, to the `Testing` runner as a view and exits with the status the runner gives. The contract between the compiler and the module is three names: `Test_State`, `Test :: struct { name: string; body: (*Test_State); }` and `test_main :: (tests: []Test)`. `test_main` reads the filter, runs the tests, prints, and ends the program with the exit status (decision 6) through C's `exit` (spec 7.4), so the made `main` is a single call (my call, while planning: it was `-> s32`, which would have the made `main` call `exit` itself); `run_tests :: (tests: []Test) -> Test_Results`, which it calls, stays for a program's own `main` or `#run`. The filter, and what "no test matches" means, are the runner's, so a project's own runner may read the filter otherwise (my call, from the builder's read, following the anti-goal of no policy in the compiler). A `Testing` that doesn't declare the three is an error at `rig test`, naming what's missing. A project that brings its own `Testing` brings its own runner, as with any module of rig's but Preload.

The executable is written to `.build/`, named after the main file (or the module) with `-test`: `.build/main-test.exe` and its PDB on Windows, `.build/main-test` on Linux, so a debugger can run it. It runs in the current directory, as a program `rig build` made would be run from there. `rig test` prints no build report.

### 6. Exit status and what's said

- 0: every test that ran passed (skipped ones included).
- 1: a test failed; or the program has errors, reported as `rig build` reports them, and nothing runs.
- 101: a test crashed (the runtime error's own status).
- No `#test` in the tests of decision 3: `rig test: no tests in main.rig's program`, status 0, said by `rig test`, which knows, before anything is built.
- A filter no test name contains: the runner's to say, and `Testing`'s says `no test's name contains 'mni'`, status 1, since it's most likely a typo.

### 7. The `Testing` module

Shipped in `modules/Testing`, from the playground's module as it is today. It already does:

- the checks, each giving a `bool` and reporting a failure at its caller's place (`#caller_location`): `expect`, `expect_equal` and `expect_not_equal` (deep, through type information: structs field by field, arrays, views and resizable arrays element by element, strings, tagged unions by member, with where two values differ: `they differ at .tags[1]`), `expect_near`, `expect_less`, `expect_greater`, `expect_in_range`, `expect_contains` and `expect_not_contains` (an array's element or a string's substring), `expect_count`, `expect_starts_with`, `expect_ends_with`, `fail`, `skip`, `values_equal`;
- the runner: each test under its own memory debugger, so one that doesn't free what it allocated fails, with the places of the allocations; `PASS`, `FAIL` or `SKIP` with the checks and the time; the failures under the test's line; a summary naming the failed tests; the filter from the first command-line argument;
- `assert_all_passed`, for a `#run` that runs a list of tests while compiling.

What changes: `test_main` joins it (decision 5); a test's time leaves the output, which must be the same from run to run for Rig's own tests to compare it byte for byte (my call, while planning; a flag can bring it back); `run_tests` writes and flushes each test's name before running it (decision 4); `run_tests` stays callable from a program's own `main` or `#run` with a list of its own, of procedures without `#test` (decision 1), so approach C keeps working.

### 8. The VS Code extension

In scope: a `test` snippet (the grammar colours any `#word` as a directive already, so `#test` needs nothing there), and `test` as a command of the `rig` task type (`{ "type": "rig", "command": "test", "file": "main.rig" }`), whose failures the problem matcher reads, since each is a line of its own, `PATH:LINE:COL: error: MESSAGE` (my call, while planning: the matcher needs the `error:` and the path at the line's start).

### 9. The spec

- Section 2.7: `#test` among the directives.
- A section on `#test` in chapter 7, beside `main` (7.4): the signature, the scopes, what `rig build` does with it, the messages.
- Section 10.1: `rig test`, its arguments, which tests run, the test program, the exit status, the messages.
- Section 2.14's list of modules shipped with rig: `Testing`, and the contract of decision 5.

## Left to the builder

- How the made `main` reaches a `#scope_file` or `#scope_module` test (the checker holds the declarations; no name lookup is needed).
- How `rig build` leaves tests out: not lowering `#test` procedures, and what only they reach (generic instances, say), or another way, as long as the executable holds none of their code.
- The messages for a wrong `#test` (wrong signature, on a `#foreign`, `#compiler` or generic procedure, on `main`, on something that isn't a procedure, a `#test` used as a value or called), in the spec's style.
- What `rig test` does with two tests of one name (`#scope_file` tests in two files): names that tell them apart, or an error.

## Settled after a builder's read

- A `#test`'s `Test_State` is the one its own scope sees (decision 1). My call.
- A `#test` procedure can't be used by other code (decision 1). The user's choice, over allowing it everywhere (which would make `rig build` follow procedure values to keep what's used, and run a listed test twice) or only while compiling (hard to explain and to check).
- The runner owns the filter and the exit status: the contract is `test_main` (decisions 5, 6). My call, following the anti-goal of no policy in the compiler.
- `rig test DIR` takes only a module its name finds (decision 2). My call.
- The output's exact format, within decision 4.
- The end-to-end tests: a directory beside `tests/run` whose cases are `rig test` runs with their expected output and status, on both systems.
