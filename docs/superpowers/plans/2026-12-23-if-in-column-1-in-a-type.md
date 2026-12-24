# A column-1 #if among a type's fields (issue #355) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** An `#if` in column 1 among the fields of a struct, or the members of a union or an enum, that has its `}` gives one error, the one the indented `#if` has. The type's own `}` closes it. When that `}` is missing, the `#if` is still the next top-level declaration, with one error.

**Architecture:** Parser only (`src/parser.cpp`). One new function, `type_close`, finds the `}` that closes the type, or says it is missing. It uses the brace count #365 added (`Parser.closes`), a second one like it that stops at a declaration only the top level has (`closes_before_declaration`), and a walk to that `}`. `braced_next`, which every struct, union and enum asks before each field or member, uses it for an `#if`: with the `}` there, the `#if` is refused and the type is given up, up to its `}`.

**Tech Stack:** C++ (unity build, `build.bat` / `build.sh`), Rig tests (`tests/errors`, `tests/unit/test_parser.cpp`).

**Spec:** `docs/rig-spec.md` 4.9 (`:2346`) and 9.2 (`:5474`).

## Global Constraints

- `docs/rig-spec.md` is the spec; it changes in the same commit as the code.
- No new message. One mistake gives one message.
- Valid programs are untouched, their `rig lsp-check` index included.
- A type whose `}` is missing before a column-1 `#if` keeps its one error, and the declarations in that `#if` are read.
- Nothing takes time that grows with the square of the file.
- #356, #377 to #379, #381 to #384, #389, #391, #403 and #404 are not fixed here.
- `OS` is `.WINDOWS`, `.LINUX` or `.MACOS`: no test's expected output may depend on which.
- `.err` files are LF-only (Rig on Windows writes CRLF to a redirected stderr: strip the `\r`).
- Commit with the repository's configured identity, no AI attribution trailers. The PR gets the `bug` and `compiler` labels and milestone 7: Tools, and closes #355.

## Facts (main at 4fe8d6fd)

1. **The cause.** `braced_next` (`src/parser.cpp:4826`) runs before each field or member. For any `#if` in column 1 (`:4829`) it says `expected '}'`, sets `p->resume` to the `#if` and gives the type up, without looking for the type's `}`. The top level then reads the `#if` and the fields after it as declarations, and the `}` as a stray one.
2. **One place serves every form.** `parse_members` (`:4916`) reads structs, unions, tagged unions, generic structs and anonymous members. `parse_enum` (`:5136`) reads `enum` and `enum_flags`. Both ask `braced_next` (`:4922`, `:5151`).
3. **How many messages main gives** depends on what the top level makes of the rest: 2 for a struct or a union, 3 for the issue's enum (`B;` and `C;` are no declarations), 2 and an `unknown type 'T'` for each `T` from the `#if` on for a generic struct (5 with three).
4. **The indented `#if`** is refused by the callers (`:4926`, `:5155`) and the type is given up. `skip_to_next_declaration` (`:5725`) counts braces from the type's start, so it passes the `}`. `broken_entry` keeps the type's name, so nothing is said of the type, its fields, or the names in the branches.
5. **The skipping stops in column 1 too.** Inside braces it still resumes at a column-1 `#if`, procedure or type (`:5743`, `:5757`). So an indented `#if` with a column-1 `#if` or procedure after it, or in its branch, gives 2 messages on main as well.
6. **The count is there.** `too_few_closes` (`:2340`, from #365) fills `p->closes`: for each token, how many of the braces open before it the `}`s from it on close. A `{` never closed later in the file doesn't lower it. `p->branches` counts the top-level `#if` branches open, and `p->anonymous` the anonymous members.
7. **`resume_after_stray_tokens`** (`:5849`) moves the parser forward and notes a `#load` or an `#import` it passes (`p->lost_a_file`), so what that file declares isn't unknown.

## Decisions

1. **The rule.** An `#if` where a field or a member goes is among them when the type's `}` is there. It is missing when either is so:
   - The `}`s from the `#if` to the end of the file are too few to close the type (with the anonymous members open in it) and every top-level `#if` branch around it.
   - A declaration that only the top level has (`declaration_at`: a procedure, a type, a library, an operator, `#run {` or a `#scope_` directive, in column 1) comes before that `}`, outside any braces opened after the `#if`: a branch's, or an anonymous member's. A `#run g();` isn't one: a body can hold it, so it counts for nothing here, though in column 1 it ends a struct's fields by itself.

   With the `}` missing, main's code runs as it is.
2. **Why both conditions.** The count alone is right for one mistake. With a second one, a `}` too many further on, it takes that `}` for the type's and loses every declaration before it: in 800 of 1,500 generated inputs with a brace mistake after the type, a procedure main reads was lost. With the second condition, none. The second alone fails for a type in a top-level `#if`'s branch: it takes the branch's `}`.
3. **The message** is the indented `#if`'s: `#if can't be among a struct's fields, for now` (`a union's members`, `an enum's members`). It names the mistake, and it is in the spec.
4. **The names: as the indented `#if`.** The type is given up and its name kept, so no field or member is unknown, whether declared before the `#if`, after it or in it. Keeping the fields instead would need the branches' names listed, for little: the program fails either way. Measured: for each of the 1,426 types in the tracked files, a column-1 `#if` with the fix gives the messages an indented one gives on main, but in one file (Limits, first point).
5. **The type is given up to its `}`.** The parser moves to that `}`, and the skipping starts there. So nothing in column 1 before it (a second `#if`, a procedure in a branch) is taken for the top level's. This holds for the indented `#if` too, which fixes Fact 5's two messages at no cost.
6. **`braced_next` says the message,** given what the braces hold (`"a struct's fields"`), so its two callers lose their own `#if` blocks.
7. **The raw count gets its own function,** `closes_to_come`. `too_few_closes` never says a `}` is missing when the file ends in a comment never closed, which is right for an `else`. Here it would send the walk to the end of the file for each type: quadratic, 2.6 s more for 10,000 types.
8. **Other declarations in column 1 are left out:** `f :: () {}` in a closed struct keeps its two messages (Found, 1). The rule doesn't cover it: its second condition reads just such a procedure as proof that the `}` is missing.
9. **Limits:**
   - A mistake before the `#if` in the same type (`a int;`, then a column-1 `#if`) still gives a second message at the type's `}`: the skipping after the first resumes at the `#if`. As on main.
   - An `#if` and then a procedure in column 1, both in a closed struct, give main's two messages.
   - A type whose `}` is missing, with only globals, constants and `#run g();`s between the `#if` and a `}` too many, reads as a closed struct whose fields aren't indented. The message is the `#if`'s, and those globals are unknown where they are used.
   - A column-1 procedure in an anonymous member after the `#if` doesn't say the `}` is missing. When that member's `}` was forgotten and there are enough `}`s later, the procedure is given up with the type, and its uses are unknown. Main reads it.
   - With the branch's own `}` missing, the count is one short, so the `#if` is the top level's: one message, `expected '}'`, at the `#if`. As on main.

### Main and the fix (`rig check`)

Numbers are messages. Each `#if` is in column 1 unless the row says otherwise.

| Input | main | fix |
|---|---|---|
| the issue's struct | 2 | 1 |
| over several lines, `} else {`, a field after it, that field used | 2 | 1 |
| `else #if` and `else`, each `{` on its own line | 2 | 1 |
| in a union, a tagged union or an anonymous member | 2 | 1 |
| in an enum or an `enum_flags`, a member after it, used | 3 | 1 |
| in a generic struct, `T` three times from the `#if` on; with a `#modify` block, twice | 5; 4 | 1 |
| a broken condition, `#if x :: 1 {` | 2 | 1 |
| the branch's `{` missing | 3 | 1 |
| a `}` too many in the branch | 2 | 1 |
| an anonymous member and a column-1 procedure in the branch | 3 | 1 |
| two `#if`s | 2 | 1 |
| an indented `#if`, then one in column 1 | 2 | 1 |
| an indented `#if` with a column-1 procedure in its branch | 2 | 1 |
| in a type inside a top-level `#if`'s branch | 2 | 1 |
| an `#import` in the branch, its procedures used | 2 | 1 |
| an `#import` in column 1 right before the `#if` | 2 | 2: `#import can only be at the top level` and the `#if`'s |
| a later procedure missing its `}` | 3 | 2: the `#if`'s and that one |
| the type's `}` missing, procedures in the `#if` | 1 | 1, the same |
| the same in a top-level `#if`'s branch | 1 | 1, the same |
| the type's `}` missing, a `}` too many in a later procedure | 2 | 2, the same |
| the branch's `}` missing | 1 | 1, the same |
| an indented `#if` | 1 | 1, the same |
| `f :: () {}` or `#run g();` in column 1 in a closed struct | 2 | 2, the same |

### Checked on the prototype (debug, asserts on, Windows)

- **Suites,** with this plan's tests in. `bin/unit-tests`: 2215 passed, 0 failed, 1 skipped. `bin/run-tests`: 3827 passed, 0 failed, 5 skipped (raylib's library and the network, not set up there).
- **Tracked files.** `rig check` and the untrusted `rig lsp-check` give the same output as main for all 1019 tracked `.rig` files (less `tests/lsp/session/cancel` and `hang`).
- **Column 1 against indented.** An `#if` put in each of the 1426 types of the tracked files: in 1425, column 1 with the fix gives the messages the indented `#if` gives on main. The other is a struct with a field named `context`, a mistake before the `#if` (Limits). On main, column 1 never gives the indented one's.
- **Fuzz.** 30,000 inputs, each through `rig check` and the untrusted `rig lsp-check` on both. One or two `#if`s go among a type's fields: three in four in column 1, on one line or several, with and without `else`, some with a broken condition, a nested `#if` or a column-1 procedure in a branch. A procedure with a type error follows the type, to tell whether the type's end was found. No crash, assert or hang. "More than one" counts the inputs with more than one message beyond the file's own.

  | Inputs, 2,500 each | fewer messages | more | more than one, main | fix |
  |---|---|---|---|---|
  | generated types | 1871 | 0 | 1803 | 0 |
  | the same, one token deleted, inserted or swapped in the type | 1321 | 2 | 1752 | 502 |
  | the same, a brace deleted or inserted after the type | 1796 | 16 | 2345 | 2062 |
  | generated types, their `}` deleted | 0 | 0 | 1497 | 1497 |
  | the same, one token edited in the type | 112 | 0 | 1591 | 1492 |
  | the same, a brace edited after the type | 0 | 0 | 2272 | 2272 |
  | tracked files' types | 1402 | 272 | 1287 | 91 |
  | the same, one token edited in the type | 1086 | 262 | 1363 | 426 |
  | the same, a brace edited after the type | 1498 | 245 | 1912 | 1825 |
  | tracked files' types, their `}` deleted | 0 | 0 | 1010 | 1010 |
  | the same, one token edited in the type | 76 | 27 | 1204 | 1144 |
  | the same, a brace edited after the type | 0 | 0 | 1826 | 1826 |

  - **The type's end.** In no input does the fix lose the procedure after the type where main reads it.
  - **The `}` deleted and nothing else edited, or a brace after the type:** the output is main's, message for message, in all 10,000.
  - **Tracked files with more messages: 806.** In 796 the extra ones are the file's own. Main read the `#if` as the top level's and gave it up for its condition, which silences every unknown name in the program. The other 10 are unknown names too: fields reached through `using` (Found, 2), or knock-ons of the second edit that main's given-up `#if` had silenced.
  - **Generated files with more: 18,** all with a second mistake. In those read, the type is in a top-level `#if`'s branch. On main the type's `}` closed that branch early, which hid a knock-on that main reports when the type has no `#if`.
  - **The 91 tracked inputs left with more than one** have the knock-ons of a type given up, those an indented `#if` gives on main.
- **Time,** `rig check`, best of 3. Messages in brackets.

  | File, 10,000 of each | main | fix |
  |---|---|---|
  | types, a column-1 `#if` and a field after it in each | 11.18 s (20,000) | 5.50 s (10,000) |
  | the same, the `#if` indented | 5.66 s (10,000) | 5.48 s (10,000) |
  | types whose `}` is missing, a column-1 `#if` in each | 5.45 s (10,000) | 5.61 s (10,000) |
  | the same, and 10,000 `}`s at the end | 5.57 s (10,001) | 5.56 s (10,001) |
  | the same, the types indented, a comment never closed at the end | 5.81 s (10,001) | 5.73 s (10,001) |
  | column-1 `#if`s in one struct | 0.06 s (2) | 0.04 s (1) |
  | the same, its `}` missing | 0.06 s (1) | 0.06 s (1) |
  | valid types | 0.11 s | 0.10 s |

  Measured after the final review, debug: 2,000 indented types whose `}` is missing, 20,000 indented procedures, then 2,000 column-1 procedures each followed by a `}`: 1.74 s on main and with the fix (4,000 messages), 2.47 s before `closes_before_declaration`.

  The seconds are the messages', whose printing takes time that grows with the square of their number (#391): half as many take a quarter of it on both.

Linux and macOS weren't run.

## Review Focus

1. **`type_close`'s two conditions** decide everything. Take each away and the unit test fails; so it does without the move to the `}`.
2. **`closes_before_declaration` passes over braces opened after the token it is asked at,** by keeping the count after each `}` until its `{`. Otherwise a column-1 procedure in a later `#if`'s branch counts as the top level's. It is one pass over the file: a walk at each type took time that grew with the square of the file when many types' `}`s are missing and as many come later.
3. **The walk can't reach the end of the file:** the counts say the `}` comes, and an assert holds it to that.
4. **An indented `#if` in a type whose `}` is missing** is refused where it is, and the skipping goes on from it, as on main.
5. **The `#load`s in column 1 before the `#if`:** misplaced when the type is closed, read again at the top level when it isn't, as before.

---

### Task 1: An #if in column 1 among a type's fields is one mistake

**Files:**
- Modify: `src/parser.cpp`: `too_few_closes` (`:2340`), `Braced_Next` and `braced_next` (`:4815`, `:4826`), `parse_members` (`:4916`), `parse_enum` (`:5136`), and their comments; the comments at `:174`, `:2282` and `:2457`
- Modify: `src/parser.h`: comments at `:590` and `:640`
- Modify: `docs/rig-spec.md`: 4.9 (`:2346`), 9.2 (`:5474`)
- Create: `tests/errors/if_in_column_1_in_a_type.rig`, `.err`
- Test: `tests/unit/test_parser.cpp`, a new test after `parse_if_directive_in_a_struct` (`:3537`), and two rows of `if_missing_brace_is_one_mistake` (`:4289`)

**Interfaces:**
- Consumes: `Parser.closes`, `p->branches`, `p->anonymous`, `declaration_at`, `resume_after_stray_tokens` (its declaration moves up from before `parse_load`)
- Produces:
  - `static s32 closes_to_come(Parser *p)`: the count at the next token
  - `static s32 closes_before_declaration(Parser *p)`: the same, but only those before a declaration only the top level has
  - `static s64 type_close(Parser *p)`: the token of the `}` that closes the type around the next token, or -1
  - `static Braced_Next braced_next(Parser *p, const char *among, s64 *first_load, Array<Token *> *loads)`

- [ ] **Step 1: Write the failing unit test**

After `parse_if_directive_in_a_struct`:

```cpp
TEST(parse_if_directive_in_column_1_in_a_type) {
    // An #if in column 1 among a type's fields or members is one mistake
    // when the type's '}' is there (issue #355), as an indented one is: the
    // type is given up, up to that '}'. With the '}' missing, it's the top
    // level's, and read there.
    Arena a = arena_make();
    struct {
        const char *text;  // main follows each
        const char *errors;
        const char *dump;
    } cases[] = {
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        {"S :: struct {\n    x: int;\n#if A {\n    y: int;\n} else #if B\n{\n    y: u8;\n}\nelse {\n    y: s8;\n}\n"
         "    z: int;\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        {"U :: union {\n    x: int;\n#if A { y: int; }\n}\n", "3:1: #if can't be among a union's members, for now\n",
         "(broken U)\n"},
        {"U :: union #tagged {\n    x: int;\n#if A { y: int; }\n}\n",
         "3:1: #if can't be among a union's members, for now\n", "(broken U)\n"},
        {"E :: enum {\n    P;\n#if A { Q; }\n    R;\n}\n", "3:1: #if can't be among an enum's members, for now\n",
         "(broken E)\n"},
        // In an anonymous member: up to the '}' of the type it's in.
        {"S :: struct {\n    union {\n        x: int;\n#if A { y: int; }\n    };\n    z: int;\n}\n",
         "4:1: #if can't be among a union's members, for now\n", "(broken S)\n"},
        // A procedure in a branch after that member is the branch's.
        {"S :: struct {\n    union {\n#if A { y: int; }\n    };\n#if B {\nf :: () { }\n}\n}\n",
         "3:1: #if can't be among a union's members, for now\n", "(broken S)\n"},
        // After a generic struct's parameters and its #modify block.
        {"S :: struct (T: Type) #modify { return true; } {\n    x: T;\n#if A { y: T; }\n    z: T;\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        // Its condition, or its branch's '{', isn't looked at.
        {"S :: struct {\n#if A :: 1 { y: int; }\n}\n", "2:1: #if can't be among a struct's fields, for now\n",
         "(broken S)\n"},
        // Whatever is in column 1 before the '}' is the type's: another #if,
        // a procedure in a branch, after an indented #if too.
        {"S :: struct {\n    #if A {\nf :: () { if x { } }\n}\n#if B { y: int; }\n}\n",
         "2:5: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
        // Loads before it are misplaced.
        {"S :: struct {\n#load \"a.rig\";\n#if A { y: int; }\n}\n",
         "2:1: #load can only be at the top level\n3:1: #if can't be among a struct's fields, for now\n",
         "(broken S)\n"},
        // In a branch, whose '}' isn't the type's.
        {"#if B {\nS :: struct {\n    x: int;\n#if A { y: int; }\n}\nN :: 1;\n}\n",
         "4:1: #if can't be among a struct's fields, for now\n", "(#if (name B) (block (broken S) (const N (int 1))))\n"},
        {"#if B {\nS :: struct {\n    x: int;\n#if A { y: int; }\nN :: 1;\n}\n",
         "4:1: expected '}', found directive\n",
         "(#if (name B) (block (broken S) (#if (name A) (block (var y int))) (const N (int 1))))\n"},
        // The '}' missing, the #if's declarations are kept.
        {"S :: struct {\n    x: int;\n#if A { f :: () {} } else { f :: () {} }\n",
         "3:1: expected '}', found directive\n",
         "(broken S)\n(#if (name A) (block (proc f (params) (block))) (block (proc f (params) (block))))\n"},
        {"E :: enum {\n    P;\n#if A {\n    f :: () {}\n}\n", "3:1: expected '}', found directive\n",
         "(broken E)\n(#if (name A) (block (proc f (params) (block))))\n"},
        {"S :: struct {\n    union {\n        x: int;\n#if A { y: int; }\n    };\n",
         "4:1: expected '}', found directive\n5:5: expected identifier, found '}'\n",
         "(broken S)\n(#if (name A) (block (var y int)))\n(broken)\n"},
        // A '}' too many after a procedure isn't taken for it.
        {"S :: struct {\n    x: int;\n#if A { y: int; }\nf :: () { } }\n",
         "3:1: expected '}', found directive\n4:13: expected identifier, found '}'\n",
         "(broken S)\n(#if (name A) (block (var y int)))\n(proc f (params) (block))\n(broken)\n"},
        {"S :: struct {\n    union {\n        x: int;\n#if A { y: int; }\n    };\nf :: () { } }\n",
         "4:1: expected '}', found directive\n5:5: expected identifier, found '}'\n"
         "6:13: expected identifier, found '}'\n",
         "(broken S)\n(#if (name A) (block (var y int)))\n(broken)\n(proc f (params) (block))\n(broken)\n"},
        // But one inside braces opened after the #if doesn't say the '}' is
        // missing, an anonymous member's too.
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n    union {\n        z: int;\nf :: () { }\n    };\n}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n"},
    };
    for (s64 i = 0; i < (s64)(sizeof cases / sizeof cases[0]); i++) {
        String errors;
        const char *text = string_cstr(&a, string_printf(&a, "%smain :: () {}\n", cases[i].text));
        const char *dump = string_cstr(&a, string_printf(&a, "%s(proc main (params) (block))\n", cases[i].dump));
        CHECK_STR(parse_src(&a, text, &errors), dump);
        CHECK_STR(errors, cases[i].errors);
    }
    arena_free(&a);
}
```

In `parse_if_directive_in_a_struct`'s comment, "fields never closed" becomes "fields whose '}' is missing".

In `if_missing_brace_is_one_mistake`, the two struct rows and their comment (`:4289` to `:4297`) pinned main's two messages. They become:

```cpp
        // One in column 1 among a struct's fields is said to be there (issue
        // #355), and the '}' after the lines after it is the struct's.
        {"S :: struct {\n    x: int;\n#if A { y: int; }\n    z: int;\n}\nmain :: () {}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n(proc main (params) (block))\n", false},
        {"S :: struct {\n    x: int;\n#if A { y: int; } z: int;\n}\nmain :: () {}\n",
         "3:1: #if can't be among a struct's fields, for now\n", "(broken S)\n(proc main (params) (block))\n", false},
        // One that ended a body isn't checked: the '}' after the lines after
        // it is the body's, and the #if is kept.
```

- [ ] **Step 2: Write the error test**

`tests/errors/if_in_column_1_in_a_type.rig`:

```rig
// An #if in column 1 among a type's fields or members is one mistake (issue
// #355, spec 9.2): the type is given up, up to its '}', and nothing more is
// said of it or of its fields. What follows the type is read and checked.
#import "Basic";

Point :: struct {
    x: int;
#if OS == .WINDOWS { handle: *void; }
}
a :: () { p: Point; p.x = 1; p.handle = null; bad: int = "checked"; }

File :: struct {
    size: s64;
#if OS == .WINDOWS {
    handle: *void;
} else #if OS == .LINUX {
    descriptor: s32;
} else {
    descriptor: s32;
}
    name: string;
}
b :: (f: *File) { f.name = ""; f.descriptor = 1; bad: int = "checked"; }

Value :: union {
    i: int;
#if true
{
    f: float;
}
    s: string;
}
Shape :: union #tagged {
    side: int;
#if true { radius: float; }
}
c :: (v: Value, s: Shape) {
    print("{}\n", v.f);
    if s == { case .side; case .radius; }
    bad: int = "checked";
}

Mode :: enum {
    READ;
#if OS == .WINDOWS { OVERLAPPED; }
    WRITE;
}
Flags :: enum_flags u8 {
    A;
#if true { B; } else { B :: 4; }
}
d :: () { m := Mode.WRITE; m = .OVERLAPPED; f := Flags.A | .B; bad: int = "checked"; }

List :: struct (T: Type) {
    union {
        first: T;
#if true { bits: u64; }
    };
    count: int;
}
e :: () { l: List(int); l.count = l.first; bad: int = "checked"; }

// The '}' forgotten: the #if is the top level's, its branches read.
Open :: struct {
    x: int;
#if true { g :: () { } } else { g :: () { } }

main :: () { a(); b(null); d(); e(); g(); o: Open; o.x = 1; bad: int = "checked"; }
```

Its `.err` holds these messages, each with its path, source line and caret as in the other `.err` files:

```text
8:1: error: #if can't be among a struct's fields, for now
10:58: error: a value of type 'string' doesn't convert to 'int' implicitly
14:1: error: #if can't be among a struct's fields, for now
23:61: error: a value of type 'string' doesn't convert to 'int' implicitly
27:1: error: #if can't be among a union's members, for now
35:1: error: #if can't be among a union's members, for now
40:16: error: a value of type 'string' doesn't convert to 'int' implicitly
45:1: error: #if can't be among an enum's members, for now
50:1: error: #if can't be among an enum's members, for now
52:75: error: a value of type 'string' doesn't convert to 'int' implicitly
57:1: error: #if can't be among a union's members, for now
61:55: error: a value of type 'string' doesn't convert to 'int' implicitly
66:1: error: expected '}', found directive
68:72: error: a value of type 'string' doesn't convert to 'int' implicitly
```

- [ ] **Step 3: Build and run them to verify they fail**

Run: `build.bat`, then `bin\unit-tests.exe` and `bin\run-tests.exe --only if_in_column_1`.
Expected: `parse_if_directive_in_column_1_in_a_type` and `if_missing_brace_is_one_mistake` FAIL, the first row getting `3:1: expected '}', found directive` and `4:1: expected identifier, found '}'`. The error test FAILS with 24 messages, not 14.

- [ ] **Step 4: Implement**

1. `too_few_closes` gives its count to a new function, before it. Its loop doesn't change:

   ```cpp
   // How many of the braces open before the next token the '}'s from it to the
   // end of the file close. The count is made once for every token, from the
   // end of the file back (p->closes), so a file of many tokens that ask isn't
   // read to its end at each.
   static s32 closes_to_come(Parser *p) {
       s64 last = p->tokens.count - 1;  // its TOKEN_EOF
       if (!p->closes) {
           p->closes = arena_new_array<s32>(p->arena, p->tokens.count);
           for (s64 i = last - 1; i >= 0; i--) {
               s32 closes = p->closes[i + 1];
               if (p->tokens[i].kind == TOKEN_RBRACE) closes++;
               if (p->tokens[i].kind == TOKEN_LBRACE && closes > 0) closes--;
               p->closes[i] = closes;
           }
       }
       return p->closes[p->next];
   }

   // Whether a '}' was forgotten before the next token, an else: the '}'s from
   // there to the end of the file close fewer than `open` of the braces open
   // before it (closes_to_come). A block comment never closed may hold the
   // missing ones, so none is said to be missing then (ends_in_comment).
   static bool too_few_closes(Parser *p, s32 open) {
       return closes_to_come(p) < open && !ends_in_comment(p, p->tokens.count - 1);
   }
   ```

2. `BRACED_ENDED` now also stands for an `#if` among them, and `closes_before_declaration` (its counts in `Parser.closes_before`) and `type_close` go after `Braced_Next`. The declaration of `resume_after_stray_tokens` before `parse_load` moves to before `Braced_Next`.

   ```cpp
   enum Braced_Next : u8 {
       BRACED_ITEM,     // a field or a member, or a mistake where one should be: the caller's to read
       BRACED_SKIPPED,  // a #load or an #import, skipped (reported, or kept in the caller's loads)
       BRACED_ENDED,    // the declaration is given up, its error said: the braces were never closed
                        // ("expected '}'", p->resume set), or an #if is among them
   };

   // How many of the braces open before the next token the '}'s from it on
   // close before a declaration only the top level has (declaration_at). One
   // inside braces opened after the next token, an #if's branch or an
   // anonymous member's, isn't looked at. Nor is an #if one, even with a
   // procedure in a branch: it may be among a type's fields too. The count is
   // made once for every token, as closes_to_come's is, so a file of many
   // types whose '}' is missing isn't read up to that declaration at each.
   static s32 closes_before_declaration(Parser *p) {
       if (!p->closes_before) {
           s64 last = p->tokens.count - 1;  // its TOKEN_EOF
           p->closes_before = arena_new_array<s32>(p->arena, p->tokens.count);
           Array<s32> after = {};  // the count after each '}' whose '{' isn't reached yet
           for (s64 i = last - 1; i >= 0; i--) {
               Token *t = &p->tokens[i];
               s32 closes = p->closes_before[i + 1];
               if (t->kind == TOKEN_RBRACE) {
                   array_add(&after, closes);
                   closes++;
               } else if (t->kind == TOKEN_LBRACE) {
                   closes = after.count ? array_pop(&after) : 0;
               } else if (!is_directive(t, "if") && declaration_at(p, i)) {
                   closes = 0;
               }
               p->closes_before[i] = closes;
           }
           array_free(&after);
       }
       return p->closes_before[p->next];
   }

   // The '}' that closes the struct, union or enum given up at the next token,
   // an #if where one of its fields or members goes (braced_next), past those
   // of the anonymous members open there. -1 when it's missing: the '}'s from
   // there to the end of the file are too few to close it and the top-level
   // #ifs' branches around it (closes_to_come), or a declaration only the top
   // level has comes before it, outside any braces opened after the #if
   // (closes_before_declaration), so that a '}' too many further on isn't
   // taken for it.
   static s64 type_close(Parser *p) {
       s32 open = p->anonymous + 1;  // the braces open where a field goes
       if (closes_to_come(p) < p->branches + open || closes_before_declaration(p) < open) return -1;
       for (s64 i = p->next;; i++) {
           Token_Kind kind = p->tokens[i].kind;
           RIG_ASSERT(kind != TOKEN_EOF);  // the counts say the '}' comes
           if (kind == TOKEN_LBRACE) open++;
           if (kind == TOKEN_RBRACE && --open == 0) return i;
       }
   }
   ```

3. `braced_next`:

   ```cpp
   // Before a struct's field or an enum's member, with the column-1 loads up
   // to here starting at *first_load (-1 for none) and kept, not reported yet,
   // in *loads: the braces' end without their '}', or a load or an #if among
   // them, as parse_members says. `among` is what an #if's message calls what
   // they hold, "a struct's fields".
   static Braced_Next braced_next(Parser *p, const char *among, s64 *first_load, Array<Token *> *loads) {
       // A #run in column 1 is the top level's, and so is an #if there when the
       // braces' '}' is missing.
       Token *t = peek(p);
       bool is_if = is_directive(t, "if");
       s64 close = is_if ? type_close(p) : -1;
       bool top_level_directive = (is_directive(t, "run") || is_if) && t->pos.col == 1;
       if (t->kind == TOKEN_EOF || (close < 0 && (top_level_directive || starts_declaration(p)))) {
           // Those loads are the top level's, read again there.
           array_free(loads);
           if (*first_load >= 0) p->next = *first_load;
           error_expected(p, token_kind_name(TOKEN_RBRACE));
           p->resume = p->next;
           return BRACED_ENDED;
       }
       if (is_load_or_import(t)) {
           bool in_column_1 = t->pos.col == 1;
           if (in_column_1 && *first_load < 0) *first_load = p->next;
           array_add(loads, skip_misplaced_load(p));
           if (!in_column_1) {
               report_misplaced_loads(p, loads);
               *first_load = -1;
           }
           return BRACED_SKIPPED;
       }
       report_misplaced_loads(p, loads);
       *first_load = -1;
       if (is_if) {
           diag_error(p->diag, t->pos, "#if can't be among %s, for now", among);
           // The skipping after the error starts at the '}', past whatever is in
           // column 1 before it.
           if (close >= 0) resume_after_stray_tokens(p, p->next, close);
           return BRACED_ENDED;
       }
       return BRACED_ITEM;
   }
   ```

4. `parse_members` passes `members ? "a union's members" : "a struct's fields"` and `parse_enum` passes `"an enum's members"`. Each loses its `if (is_directive(..., "if")) { ... }` block.
5. The comments: `parse_members`' and `parse_enum`'s say when a column-1 `#if` ends the braces and that any other is refused, the type given up to its `}`; `closed_too_early`'s (`:2282`) loses its example from this issue, and `parse_if_directive`'s (`:2457`) its `(#355)`; `src/parser.h`'s two say the same of a struct.

- [ ] **Step 5: Run the tests to verify they pass**

Run: `build.bat`, `bin\unit-tests.exe parse_`, `bin\unit-tests.exe if_missing_brace`, `bin\run-tests.exe --only if_in_column_1`.
Expected: all PASS.

- [ ] **Step 6: Update the spec**

In 4.9 (`:2346`), "and the struct is given up, unless it is in column 1, where it ends the fields as the next top-level declaration (section 9.2)." becomes:

> and the struct is given up, up to its `}`. One in column 1 when that `}` is missing is the next top-level declaration instead, and ends the fields (section 9.2).

In 9.2 (`:5474`), the sentence that begins "Any `#if` in column 1 ends a struct's fields or an enum's members" becomes:

> An `#if` in column 1 ends a struct's fields, a union's or an enum's members when their `}` is missing: when too few `}`s follow it in the file to close them and every branch around them, or when a declaration in column 1 that ends a body too (a procedure's, say, but not a `#run g();`, nor another `#if`, whatever its branches declare) comes before that `}`, outside any braces opened after the `#if` (a branch's, or an anonymous member's). Any other `#if` among them, in column 1 or not, is `#if can't be among a struct's fields, for now` (`#if can't be among a union's members, for now`, `#if can't be among an enum's members, for now`), and the declaration is given up, up to its `}` when it has one, whatever is in column 1 before it.

3.18 and 3.19 say an `#if` among the members is refused, which now holds in column 1 too: they stay.

- [ ] **Step 7: Run every test**

Run: `bin\unit-tests.exe`, then `bin\run-tests.exe`.
Expected: 0 failed, no other `.err` changed. Linux comes after Step 8, since its checkout pulls the pushed commit: `./build.sh && bin/unit-tests && bin/run-tests`, 0 failed.

- [ ] **Step 8: Commit**

```bash
git add src/parser.cpp src/parser.h docs/rig-spec.md tests/unit/test_parser.cpp tests/errors/if_in_column_1_in_a_type.rig tests/errors/if_in_column_1_in_a_type.err docs/superpowers/plans/2026-12-23-if-in-column-1-in-a-type.md
git commit -m "A column-1 #if among a type's fields is one mistake (#355)"
```

## Related issues

Each issue's repro gives the same messages on main and with the fix.

- **#356** (a column-1 procedure in a given-up top-level `#if`'s branch) has a similar cause: the skipping after the error resumes in column 1 inside braces (`:5757`). One rule can't serve both. There a column-1 procedure is the branch's own, so the second condition here would be wrong. What they share is the count. Tried on this prototype: in `parse_if_directive`, when the broken `#if`'s `{` is on its line and the `}`s close it, set `p->if_end` to the end of its chain (`if_chain_end`, `after_block`), about seven lines. The issue's program gives 1 message, one with an `else #if` and an `else` 1 instead of 6, and the unit tests pass unchanged. The cost: with the branch's `}` missing and a `}` too many later, the procedures between them aren't read. Main reads them. Left to #356, which needs its own answer to that, and its own fuzz.
- **#384** gives two messages on main now, not the three it lists: #354 fixed the third.
- **#377, #378, #379, #381, #382, #383** and **#389**: mistakes in a body or a string, which this doesn't touch.

## Found (on main, not fixed here)

1. **Another column-1 declaration in a closed type** gives two messages: a procedure, a type, `#run g();` or a `#scope_` directive.

   ```rig
   S :: struct {
       a: int;
   f :: () {}
   }
   main :: () { f(); }
   ```

   ```text
   3:1: error: expected '}', found identifier 'f'
   4:1: error: expected identifier, found '}'
   ```

   Only the count could tell here, and Decision 2 says what that costs with a second brace mistake.

2. **A field of a given-up struct reached through `using`** is unknown, for any syntax error in that struct:

   ```rig
   Entity :: struct {
       id: int;
       x int;
   }
   f :: (using e: *Entity) { id = 1; }
   Player :: struct { using base: Entity; hp: int; }
   main :: () { p: Player; p.id = 1; }
   ```

   ```text
   3:7: error: expected ':', found identifier 'int'
   5:27: error: unknown identifier 'id'
   7:27: error: 'Player' has no field 'id'
   ```

   Expected: only the first. An `#if` among the fields does the same, indented on main and in column 1 with the fix.

3. **A mistake in a field, then a column-1 `#if`** in a closed struct: the second message is at the struct's `}` (Limits, first point).

   ```rig
   S :: struct {
       a int;
   #if true { b: int; }
   }
   main :: () { }
   ```

   ```text
   2:7: error: expected ':', found identifier 'int'
   4:1: error: expected identifier, found '}'
   ```

   Two mistakes, two messages, though the second names the wrong one. Low value.

## Settled

1. **The message** is the indented `#if`'s, as it is (chosen while the maintainer was away, as recommended): the mistake is the same, and moving the `#if` right wouldn't help.
2. **"Found", 1** is filed as #403 and **"Found", 2** as #404. **"Found", 3** stays a limit.
