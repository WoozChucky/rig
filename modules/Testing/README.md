# Testing

Testing is Rig's test library, written in Rig: the checks a test makes, and the runner that runs a program's tests and reports them. It ships with rig, so a program imports it by its name (spec 2.14), beside Basic, which it uses:

```rig
#import "Basic";
#import "Testing";

add :: (a: int, b: int) -> int { return a + b; }

test_add :: (t: *Test_State) {
    expect_equal(t, add(2, 2), 4);
    expect(t, add(-1, 1) == 0, "add cancels out");
}

main :: () {
    test_main(Test.[
        .{"test_add", test_add},
    ]);
}
```

Rig has no closures, so a test is a top-level procedure that takes the test's state, through which its checks record failures. `rig test` builds that `main` and the list of `Test`s from a program's `#test` procedures; a program can also write them by hand, as above.

## The checks

Each gives whether it passed, so a test can stop at a failure: `if !expect(t, p != null, "p is set") { return; }`. A failed check doesn't stop its test: every check runs, and each failure is reported with the place of the check's call (`#caller_location`, spec 7.2).

- `expect(t, condition, message)`: a condition.
- `expect_equal(t, actual, expected)`, `expect_not_equal(t, actual, other)`: deep equality, of any type, by the types' information: numbers, strings, enums and pointers by value, structs field by field, arrays, views and resizable arrays element by element, tagged unions by tag then member. A difference says where: `they differ at .tags[1]`. A union is compared byte by byte.
- `expect_near(t, actual, expected, tolerance)`: floats; a NaN is near nothing.
- `expect_less(t, a, b)`, `expect_greater(t, a, b)`, `expect_in_range(t, value, low, high)`: numbers.
- `expect_contains(t, haystack, needle)`, `expect_not_contains(t, haystack, needle)`: an array's element (deeply equal), or a string's substring.
- `expect_count(t, items, count)`: an array's or a string's count.
- `expect_starts_with(t, s, prefix)`, `expect_ends_with(t, s, suffix)`.
- `fail(t, message)`: a failure, unconditionally.
- `skip(t, reason)`: marks the test skipped; return after it.

`values_equal(a, b)` is no check: it gives whether two values are equal, deeply, as `expect_equal` compares them, and records nothing.

## Its types

- `Test_State`: the state of the test that is running, which a test takes as `t: *Test_State`: its `name`, the `checks` made and the `failures` among them, whether it is `skipped` and its `skip_reason`, and the `log` of its failures' lines.
- `Test`: a test, its `name: string` and its `body: (*Test_State)`.
- `Test_Results`: what a run gave, the tests `passed`, `failed` and `skipped`, and those `filtered` out by the filter.

## The runner

- `run_tests(tests: []Test) -> Test_Results` runs the tests in order, each with a memory debugger as the context's allocator, so a test that doesn't free what it allocated through the context fails, with the place of each allocation not freed (under the test's line, indented six spaces). It prints each test's line and a summary, and gives the counts (`passed`, `failed`, `skipped`, `filtered`).
- `test_main(tests: []Test)` is what a program's `main` calls: it reads the filter, the command line's first argument, runs the tests, and ends the program through C's `exit`, with 0 when no test failed, 1 when one did, or when a filter is given and no test's name contains it.
- `assert_all_passed(results)` fails a `#run` (so the build) when a test failed: `#run assert_all_passed(run_tests(TESTS));`.

The output has no times, so it is the same from one run to the next. The name is written, and flushed, before the test runs, then its result on the same line, so a test that ends the program, by a runtime error or a crash, leaves its name as the output's last, a runtime error's line after it:

```text
test_add ... PASS (2 checks)
test_min_max ... FAIL (1 of 5 checks failed)
main.rig:53:5: error: expected 8, got 9
test_later ... SKIP (not ready)

1 passed, 1 failed, 1 skipped
failed: test_min_max
```

A failure's line is `PATH:LINE:COL: error: MESSAGE`, unindented, which an editor's problem matcher reads. A test with one check says `(1 check)`. A filter adds `, 3 filtered out by "min"` to the summary; one that no name contains prints only `no test's name contains 'mni'`.

## Its contract with the compiler

`rig test` relies on three names when it builds a program's `#test` procedures into a runner (spec 7.14): `Test_State`, the type a test takes; `Test`, a struct of a `name: string` and a `body: (*Test_State)`; and `test_main :: (tests: []Test)`, which its `main` calls. Keep them. Nothing else is the compiler's: not `Test_State`'s fields, nor `run_tests` and `assert_all_passed`, which serve a program's own `main` or `#run`.

Everything above is public. The runner's helpers (`run_one`, `check`, `find_in`, `values_differ`, `quoted`, its binding of C's `exit` and the rest) are `#scope_module`, the module's own, and so are its own tests, which `rig test modules/Testing` runs and `rig build` leaves out.
