# An enum over an alias is over its type (issue #434) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `Byte :: u8; E :: enum Byte { A; }` is what `E :: enum u8 { A; }` is, everywhere: size, alignment, sign, members' range, layout of what holds it. Today it is an `int`, with no error.

**Architecture:** `check_enum_type`, which #432 added to say what's wrong with the type after `enum`, also stores the integer type it finds in the enum's `Type`. It runs wherever a struct's layout would be worked out: when a type that holds the enum by value is resolved. Until then nothing may read the enum's size.

**Tech Stack:** C++ (`src/checker.cpp`; two lines' order in `check_run.cpp`; comments only in `ast.h`, `checker.h`, `parser.cpp`), the unit tests, one program in `tests/run` with a C object.

**Spec:** `docs/rig-spec.md` 3.18, 3.22, 4.9.

**Prototype:** the whole change, tests and spec included, was built against main at f434b1c2 and gave the results below. It isn't in the repository. The code here is the prototype's, copied, but for `walk_described`'s order (Task 1, Step 3), added since. With both on main at 89e2b0eb, built on Windows in debug, all the unit tests pass, and the `run-tests` whose names contain `enum` or `type_info`.

## Global Constraints

- A program whose enums name a built-in integer type, or none, gives the same output and the same code, and takes the same time.
- No message is new, and none is reworded.
- A build never succeeds after a mistake with no error.
- Comments are full sentences, wrapped like their neighbours. No expected output depends on the system.

## Facts (main at f434b1c2)

Main is now at 89e2b0eb. #435, the one change since, touches `src/check_run.cpp` (a `#run` describes a generic struct's arguments), a comment in `src/lower.cpp`, the spec and the unit tests, and no `.rig` file. No fact changes with it.

1. **The issue reproduces.** `declare_top_level` looks the name up only among the built-in types (`type_from_name`) and takes `int` for any other. `check_enum_type` resolves the name later, and stores nothing when it is an integer type.
2. **An early read can't be taken back.** A struct's layout, a folded constant (`cast,trunc(E) 300`) and an array's `Type`, made once and shared, all keep the size they were made with. So the integer type must be known before the first read, not corrected later.
3. **What must be ready early already is, for structs.** A struct is laid out where a written type names it by value (`resolve_written`) or an array of it is made (`check_array_type`). An enum's size is read at the same places and later ones, and at two of its own: its members (`check_enum_members`) and a size asked for (`check_size_known`, from #432). LLVM and the debug information run only once `check()` is done. Lowering, the C ABI and the interpreter also run in the middle of it, for a `#run` or a `#modify` block, but only after `check_run.cpp`'s walk of what the code reaches: `walk_type` asks for the size of every type it holds, a moved pointer's target too, and `walk_described` for the members of every enum it describes, so each is settled by then.
4. **The grammar takes a name alone**: `enum M.Byte {` is `expected '{', found '.'`. The grammar stays. A named import's type goes there through an alias, `Byte :: M.Byte;`, and a plain import's by its name.
5. **No predeclared alias of an integer type exists, and no tracked `.rig` file has an enum over an alias.** So no module, example or test changes its layout. `rig bindings` writes built-in names.
6. **No other place has this mistake.** A union's `#tagged Tag` resolves its tag, and Rig has no bit fields. 17 uses of a type's name (casts, literals, C varargs, `$N: Byte`, generic arguments, `#modify`, `type_info`, a string literal for a `*Byte`, and others) gave the same with an alias as with the type, but for the name and columns in messages. The one exception is `Meta :: Type`, which has an error of its own: `Type` can't be aliased.
7. **Valid programs.** Generated programs with an enum over an alias, compared with main on the same program with the built-in type written. Aliases: direct, of an alias, `#type`, before or after, in another file, in a module, in an `#if`'s branch. Uses: some 40, in random orders.

   | Programs | The same | Refused by spec 4.9 (Limits) | Different |
   |---|---|---|---|
   | 2,402: each alias with each type, enum and use | 2,333 | 69 | 0 |
   | 6,000: several uses each | 5,260 | 740 | 0 |

   "The same" is errors, exit code and output. On Linux, all the executables both builds made (2,109 and 3,878) are the same byte for byte too, debug information included.
8. **Broken programs.** 14,700 random ones, valid and broken (types that aren't integers, constants, unknown names, circles, sizes in counts, `#if`s and `#run`s): 14,668 said exactly what main says with the type itself written. No crash, no hang, no failure without an error, and none that passes where main gives an error. The other 32 have an error on main too, and another one here:
   - most are circles: another name of the circle is given, or `'Two' is defined in terms of itself` for `Two :: [2]E; E :: enum Two { A; }`, where main says `an enum's type must be an integer type, not '[2]E'`;
   - a few say one mistake more or less beside the first, as `unknown type 'Gone'` for the alias an enum names, which main left out.
9. **Every tracked `.rig` file** (1,032, but for the two that loop on purpose) gives the same output with `rig check` and with an untrusted `rig lsp-check`.
10. **The code is the same.** Of the 344 programs of `tests/run` and `examples` as main has them, built on Linux by both, 315 executables are the same byte for byte. 28 are not built by either without the C object or library their tests give them. The last, `tests/run/union_run.rig`, bakes an address of the compiler's in on purpose, and differs between two builds of main's too.
11. **Time**, `rig check`, release build, medians of 25 in seconds:

    | Input | Main | Prototype |
    |---|---|---|
    | 10,000 enums over built-in types | 0.038 | 0.038 |
    | the same, each in a struct, an array, a constant and a signature | 0.123 | 0.121 |
    | the same, over aliases | 0.121 | 0.120 |
    | 10,000 enums over a chain of 900 aliases | 0.032 | 0.032 |

## Decisions

1. **Settle each enum's type at its first use, not all of them up front.** Settling them all once, right after the top level's names are declared, was built and tried. It is one loop, but:
   - the top-level `#if`s are decided before that, over the same `Type`s, so the look at first use is needed all the same: two mechanisms instead of one;
   - settling them before the `#if`s instead would refuse a valid program whose enum is over an alias a branch declares, though no condition needs it;
   - it moves circles' errors: `Bytes :: [size_of(E)]u8; E :: enum Bytes { A; }` no longer gets main's `'Bytes' is defined in terms of itself`.

   At first use there is one rule, the one structs follow already.
2. **One place decides: `check_enum_type`.** A second lookup of aliases in `declare_top_level` would have to agree with `resolve_written` on scopes, imports, `#type` and circles.
3. **A pointer, a view or a resizable array to the enum doesn't settle it** (`behind_pointer`), as it doesn't lay a struct out. So `#if size_of(*E) == 8 { Word :: u8; }` is fine for an `E :: enum Word`.
4. **The first answer stays.** What an `#if`'s condition settled isn't replaced when `check()` looks again: structs and arrays were made with it. `Ast_Type.resolved` tells the two apart. The second look is kept for its errors only, such as a name two imports declare.
5. **A wrong type keeps its message, and the enum stays over `int` with an unknown size**, as #432 has it. Nothing of #432's can go: `type_checked` stops circles and repeats, and `check_size_known` still finds the mistakes.
6. **While an enum's own type is being resolved its size reads as `int`'s**, as on main. Only a type that isn't an integer needs a size, so that program ends in an error.

## Limits

- **An alias that a top-level `#if` declares can't decide another**, when the condition needs the enum's size, range or members: `'Word' is declared in a top-level #if, so it can't decide another top-level #if`. It is spec 4.9's rule, and what a struct's field of that type gives. When the alias is in a file that a later branch loads, the message is `unknown type 'Word'`, as for a field. Main at 89e2b0eb refuses these programs already.
- **A condition may settle an enum by a plain import's `Byte` that its own branch then hides with the program's `Byte`.** The enum keeps the import's, as a struct's field does today. By spec 4.9 that condition should be an error. That is main's bug, for structs and constants alike, and isn't fixed here.

## Review Focus

1. **A size read as `int`'s first and as the alias's type's later.** Whatever reads `size`, `align`, `is_signed` or `underlying` of an enum's `Type` while checking must come after `check_enum_type`. Look for a way to hold a value of an enum that was only named behind a pointer: `f(.[p.*])` with `f :: (v: []E)`, and `..E`, are the ones found (`check_array_type`).
2. **The order in `check_enum_members` and `walk_described`**: `underlying` is read after `check_enum_type`. In `walk_described` the old order did no harm, as an integer type described reaches nothing more and lowering reads `underlying` again later, but it broke the rule of point 1.
3. **`decided`** (Decision 4) is read before `resolve_written`, which sets `resolved`.
4. **Layout changes of valid programs** are only those of enums over an alias.

---

### Task 1: The enum's integer type is the alias's

**Files:**
- Modify: `src/checker.cpp`, `src/check_run.cpp`; comments in `src/ast.h`, `src/checker.h`, `src/parser.cpp`
- Test: `tests/unit/test_checker.cpp`

- [ ] **Step 1: Write the tests.** Four go before `an_if_reaches_an_instance_with_no_type`:

```cpp
TEST(an_enum_over_an_alias_is_over_its_type) {
    // The name after enum may be an alias of an integer type, and the enum
    // is then over that type, as its members' range, a cast to it and its
    // sizes say (issue #434): never over int.
    Arena a = arena_make();
    CHECK_STR(check_source(&a,
                           "Byte :: u8;\n"
                           "E :: enum Byte { A; B :: 300; C :: 255; D; }\n"
                           "Look :: enum_flags Bits { A :: 128; B; }\n"
                           "Bits :: Later;\n"
                           "Later :: u8;\n"
                           "Low :: enum Tiny { A :: -128; B :: -129; }\n"
                           "Tiny :: #type s8;\n"
                           "K :: cast(E) 256;\n"
                           "main :: () { n := 1 / (size_of([2]Low) - 2); }\n"),
              "2:26: 300 doesn't fit in 'u8'\n"
              "2:41: 256 doesn't fit in 'u8'\n"
              "3:37: 256 doesn't fit in 'u8'\n"
              "6:36: -129 doesn't fit in 's8'\n"
              "8:6: 256 doesn't fit in 'E'\n"
              "9:21: division by zero\n");
    arena_free(&a);
}

TEST(an_enums_alias_is_known_before_its_size_is_read) {
    // Whatever reads the enum's size first, before the enum's own turn and
    // the alias's, reads the alias's type's: each N is 0.
    static const char *const uses[] = {
        "N :: size_of(E) - 1;",
        "N :: size_of([3]E) - 3;",
        "S :: struct { a: u8; e: E; b: u8; } N :: size_of(S) - 3;",
        "S :: struct { h: H; b: u8; } H :: [2]Mine; Mine :: E; N :: size_of(S) - 3;",
        "S :: union #tagged { e: E; none: void; } N :: size_of(S) - 2;",
        "Box :: struct (T: Type) { v: T; b: u8; } N :: size_of(Box(E)) - 2;",
        "N :: cast(int) cast,trunc(E) 300 - 44;",
        "N :: cast(int) ~F.A - 254;",
        "f :: (p: *E) -> int { q := p + 1; return cast(int) q - cast(int) p; } N :: #run f(null) - 1;",
        "f :: (p: *E) -> int { a := E.[p.*]; return size_of([1]E) + a.count; }\n"
        "g :: () -> int { e: E; return f(*e); } N :: #run g() - 2;",
        "f :: (p: *$T) -> int { a: [2]T; return size_of([2]T); }\n"
        "g :: (p: *E) -> int { return f(p); } N :: #run g(null) - 2;",
        // An array only a view names, []E's literal and ..E's arguments,
        // which name E as behind a pointer.
        "f :: (v: []E) -> int { return v.count; }\n"
        "g :: () -> int { p: *E; if p != null { return f(.[p.*]); } return 1; } N :: #run g() + size_of([1]E) - 2;",
        "f :: (v: ..E) -> int { return v.count; }\n"
        "g :: () -> int { p: *E; if p != null { return f(p.*); } return 1; } N :: #run g() + size_of([1]E) - 2;",
    };
    Arena a = arena_make();
    for (s64 i = 0; i < (s64)(sizeof uses / sizeof *uses); i++) {
        CHECK_STR(check_with_preload(&a, string_cstr(&a, string_printf(&a,
                                                                       "main :: () { n := 1 / N; }\n"
                                                                       "%s\n"
                                                                       "E :: enum Byte { A; B; }\n"
                                                                       "F :: enum_flags Byte { A; B; }\n"
                                                                       "Byte :: Octet;\n"
                                                                       "Octet :: u8;\n",
                                                                       uses[i]))),
                  "1:21: division by zero\n");
    }
    arena_free(&a);
}

TEST(a_top_level_if_reads_an_enum_over_an_alias) {
    // The decider and the checker have one answer for the enum's integer
    // type. An alias a top-level #if declares can't decide another (spec
    // 4.9), wherever the enum's size or range would have: K, folded at an
    // int's width, would be 300 in a program where E is a u8's.
    Arena a = arena_make();
    CHECK_STR(check_loaded(&a,
                           "S :: struct { e: E; h: H; }\n"
                           "H :: [3]E;\n"
                           "E :: enum Byte { A; B; }\n"
                           "Byte :: u8;\n"
                           "K :: cast(int) cast,trunc(E) 300;\n"
                           "#if size_of(S) == 4 && size_of(E) == 1 && K == 44 { yes :: () {} }\n"
                           "main :: () { yes(); n := 1 / (size_of(S) - 4); }\n",
                           SYSTEM_WINDOWS),
              "7:28: division by zero\n");
    static const char *const conditions[] = {
        "#if size_of(E) == 8", "#if xs.count == 3", "K :: cast(int) cast,trunc(E) 300; #if K == 300",
        "#if E.B == .B", "S :: struct { e: E; } #if size_of(S) == 8",
    };
    for (s64 i = 0; i < (s64)(sizeof conditions / sizeof *conditions); i++) {
        CHECK_STR(check_loaded(&a,
                               string_cstr(&a, string_printf(&a,
                                                             "E :: enum Word { A; B; }\n"
                                                             "xs: [3]E;\n"
                                                             "%s { Word :: u8; }\n"
                                                             "main :: () { }\n",
                                                             conditions[i])),
                               SYSTEM_WINDOWS),
                  "1:11: 'Word' is declared in a top-level #if, so it can't decide another top-level #if\n");
    }
    // One that only points at the enum needs nothing of it.
    CHECK_STR(check_loaded(&a,
                           "E :: enum Word { A; B; }\n"
                           "P :: struct { p: *E; v: []E; }\n"
                           "#if size_of(P) == 24 && size_of(*E) == 8 { Word :: u8; }\n"
                           "main :: () { n := 1 / (size_of([2]E) - 2); }\n",
                           SYSTEM_WINDOWS),
              "4:21: division by zero\n");
    arena_free(&a);
}

TEST(an_enums_type_in_a_circle) {
    // An alias that needs the enum it's the type of ends in an error,
    // whichever is reached first.
    static const char *const circles[][2] = {
        {"Bytes :: [size_of(E)]u8; E :: enum Bytes { A; }", "1:1: 'Bytes' is defined in terms of itself\n"},
        {"E :: enum Bytes { A; } Bytes :: [size_of(E)]u8;",
         "1:11: an enum's type must be an integer type, not '[8]u8'\n"},
        {"Two :: [2]E; E :: enum Two { A; }", "1:1: 'Two' is defined in terms of itself\n"},
        {"S :: struct { e: E; } E :: enum S { A; }", "1:33: an enum's type must be an integer type, not 'S'\n"},
        {"A :: B; B :: A; E :: enum B { X; }", "1:1: 'A' is defined in terms of itself\n"},
        {"E :: enum E { A; } F :: enum G { A; } G :: enum F { A; }",
         "1:11: an enum's type must be an integer type, not 'E'\n"
         "1:30: an enum's type must be an integer type, not 'G'\n"
         "1:49: an enum's type must be an integer type, not 'F'\n"},
    };
    Arena a = arena_make();
    for (s64 i = 0; i < (s64)(sizeof circles / sizeof *circles); i++) {
        CHECK_STR(check_source(&a, string_cstr(&a, string_printf(&a, "%s\nmain :: () { }\n", circles[i][0]))),
                  circles[i][1]);
    }
    arena_free(&a);
}
```

  and one before `program_name_precedes_import`:

```cpp
TEST(an_enum_keeps_the_type_a_condition_read) {
    // m's Byte, which the first #if read, is hidden by the program's own
    // when the program is checked. The enum stays over the one read: S was
    // laid out with it.
    Arena a = arena_make();
    String dir = checker_test_directory(&a, "an_enum_keeps_the_type_a_condition_read");
    write_scope_module(&a, dir, "m", "module.rig", "Byte :: u8;\n");
    CHECK_STR(check_scoped(&a, dir,
                           "#import \"m\";\n"
                           "E :: enum Byte { A; }\n"
                           "S :: struct { e: E; }\n"
                           "#if size_of(S) == 1 { Byte :: u16; }\n"
                           "main :: () { n := 1 / (size_of(E) - size_of(S)); n = 1 / (size_of(Byte) - 2); }\n"),
              "main.rig:5:21: division by zero\n"
              "main.rig:5:56: division by zero\n");
    arena_free(&a);
}
```

  In `import_ambiguity_after_an_if`, the condition `size_of(E) == 8` becomes `size_of(E) == 1`: its `E` is over an alias of `u8`.

- [ ] **Step 2: Run them:** `bin/unit-tests enum`. Expected: `25 passed, 5 failed`, the five new ones. Main says nothing of the 300 in a `u8`, finds no `division by zero`, gives `unknown identifier 'yes'` where the condition on the sizes should hold, and of the circles differs on `Two` only. `bin/unit-tests import_ambiguity_after`: `0 passed, 1 failed`.
- [ ] **Step 3: `src/checker.cpp` and `src/check_run.cpp`.** Declare `static void check_enum_type(Checker *c, Ast_Enum *e);` with the forward declarations at the top. Replace `check_enum_type` and its comment:

```cpp
// An enum's integer type, into its Type: its size, alignment and sign are
// that type's.
static void set_enum_integer(Type *t, Type *integer) {
    t->size = integer->size;
    t->align = integer->align;
    t->is_signed = integer->is_signed;
    t->underlying = integer;
}

// The type written after enum e's keyword, resolved once, where e's integer
// type is first needed: by a type that holds an e by value, as a struct's
// layout is (resolve_written, check_array_type), a size asked for
// (check_size_known), its members (check_enum_members), or its own turn in
// check()'s pass. An alias is the type it names (spec 3.22), so an enum over
// one is over int, as declare_top_level made it, only until then. Whatever
// reads an enum's Type.size, align, is_signed or underlying must have come
// through here, or it would read int's, and another the alias's type's.
//
// Anything but an integer type is "an enum's type must be an integer type,
// not 'float32'", at it, and the enum stays over int, its size unknown from
// here on (Type.size_unknown). Until then, and while it's resolved, its size
// is int's, so nothing is silent for want of it before the mistake is said;
// no alias of an integer type needs a size, so only a mistake reads that one.
// It's resolved as a pointer's target is (behind_pointer): a struct named
// there isn't laid out, it's only named. The mistake is said before returning
// to the scopes: it's the enum's own, so the chain of an instance that reads
// the size (enter_instance) doesn't follow it.
//
// A decider (Checker.deciding) knows only the names outside the top-level
// #ifs, so what it finds right is looked at again by check(): a branch may
// import a second of the name. Its answer stays the enum's all the same
// (Ast_Type.resolved holds it), as a struct it laid out stays laid out: the
// types and constants it made hold sizes it read.
static void check_enum_type(Checker *c, Ast_Enum *e) {
    if (!e->type_expr || e->type_checked) return;
    e->type_checked = true;
    bool decided = e->type_expr->resolved != nullptr;
    Outer_Scopes scopes = leave_scopes(c);  // its name is the top level's
    Type *written = resolve_written(c, e->type_expr, true);
    if (!written || written->kind != TYPE_INTEGER) {
        e->declared->size_unknown = true;
    } else if (!decided) {
        set_enum_integer(e->declared, written);
    }
    if (written && written->kind != TYPE_INTEGER) {
        diag_error(c->diag, e->type_expr->pos, "an enum's type must be an integer type, not '" STR_FMT "'",
                   STR_ARG(type_name(c->arena, written)));
    }
    if (c->deciding && !e->declared->size_unknown) e->type_checked = false;
    return_to_scopes(c, scopes);
}
```

  `declare_enum_type` calls `set_enum_integer(t, integer);` in place of its four assignments. In `check_enum_members`, `Type *integer = e->declared->underlying;` moves below `check_enum_type(c, e);`.

  In `check_array_type`, after the struct's line:

```cpp
    if (element->kind == TYPE_ENUM) check_enum_type(c, element->enum_decl);
```

  In `resolve_written`, before `if (t) written->resolved = t;`:

```cpp
    if (t && t->kind == TYPE_ENUM && !behind_pointer) check_enum_type(c, t->enum_decl);
```

  In `src/check_run.cpp`, `walk_described`'s `TYPE_ENUM` case, which reads `underlying` before `walk_enum` settles it, becomes:

```cpp
    case TYPE_ENUM:
        if (!walk_enum(r, t)) return false;
        // Over its own integer type now, if that's an alias's (check_enum_type).
        reach_described(r, t->underlying);
        return true;
```

- [ ] **Step 4: The comments** that say an enum has its size from the start: `check_array_type`, `resolve_written_inner` (its first paragraph and `behind_pointer`'s), `resolve_written`, the section "Enums (spec 3.18)" and `declare_top_level`'s enum in `checker.cpp`; `Ast_Enum.type_expr` and `type_checked` in `ast.h`; the enums' rule in `checker.h`; `walk_type` in `check_run.cpp`; the enum's grammar in `parser.cpp` ("a built-in integer type's or an alias's").
- [ ] **Step 5: Run `bin/unit-tests enum` again.** Expected: `30 passed, 0 failed`. Then all of `bin/unit-tests`: `2270 passed, 0 failed, 1 skipped` on Windows. Commit: `An enum over an alias is over its type`.

### Task 2: A whole program, with C, and the spec

**Files:**
- Create: `tests/run/enum_alias.rig`, `tests/run/enum_alias.c`, `tests/run/enum_alias.out`
- Modify: `docs/rig-spec.md`

- [ ] **Step 1: Write the program.** The runner builds the `.c` with the pinned clang and links it, so C's compiler checks the layout. `enum_alias.rig`:

```rig
// Enums over an alias of an integer type (issue #434, spec 3.18, 3.22) are
// over that type, as `enum u8` is: in a struct laid out before the enum and
// its alias are declared, in what a #run and a top-level #if read before
// then, and in structs C reads and writes. enum_alias.c is that C, built by
// the pinned clang: linked into the program (rig build's --link) and loaded
// by the interpreted run (--c-library), so C's own compiler says where each
// field is.
#import "Basic";

Packet :: struct { kind: Kind; look: Look; level: Level; kinds: [3]Kind; count: u16; next: *Kind; }

rig_test_size :: () -> s64 #foreign libc;
rig_test_make :: () -> Packet #foreign libc;
rig_test_sum :: (p: *Packet) -> s32 #foreign libc;
rig_test_next :: (kind: Kind, level: Level) -> Level #foreign libc;

SIZE :: size_of(Packet);
buffer: [SIZE]u8;

// Reached through a view and a pointer alone, by a #run whose turn comes
// before the enum's.
walk :: (kinds: []Kind) -> int {
    total := 0;
    for *kind: kinds { total = total * 10 + cast(int) kind.*; }
    return total * 10 + (cast(int) *kinds[1] - cast(int) *kinds[0]);
}
WALKED :: #run walk(Kind.[.TEXT, .IMAGE, .TEXT]);

#if size_of(Level) == 2 { LEVEL_SIZE :: "two"; } else { LEVEL_SIZE :: "not two"; }

Kind :: enum Byte { NONE; TEXT; IMAGE :: 200; }
Look :: enum_flags Flag_Bits { VISIBLE; SOLID; GLOWING :: 128; }
Level :: enum Short { LOW :: -300; HIGH :: 300; }

Byte :: Octet;
Octet :: u8;
#if OS == .WINDOWS { Flag_Bits :: u8; } else { Flag_Bits :: Byte; }
Short :: #type s16;

main :: () {
    print("{} {} {} {}\n", size_of(Kind), size_of(Look), size_of(Level), LEVEL_SIZE);
    print("{} {} {}\n", SIZE == rig_test_size(), buffer.count, WALKED);
    p := rig_test_make();
    print("{} {} {} {} {}\n", p.kind, p.look, p.level, p.kinds, p.count);
    p.kinds[1] = .IMAGE;
    p.level = .HIGH;
    p.look = ~p.look;
    print("{} {}\n", rig_test_sum(*p), cast(int) p.look);
    print("{} {}\n", rig_test_next(.IMAGE, .LOW), cast(int) rig_test_next(.TEXT, .LOW));
    t := cast(*Type_Info_Enum) type_info(Level);
    integer := cast(*Type_Info_Integer) t.underlying;
    print("{} {} {} {}\n", t.size, integer.size, integer.signed, t.values);
}
```

  `enum_alias.c`:

```c
// enum_alias.c: C's side of tests/run/enum_alias.rig (issue #434): the
// struct its enums are in, as C lays it out. The runner builds it with the
// pinned clang, into an object the program is linked with (rig build's
// --link) and into a library the interpreted run loads (bin/unit-tests
// --interpret's --c-library).
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is empty for the object and __declspec(dllexport)
// for the Windows DLL, so the program linked with the object exports
// nothing.

typedef struct {
    unsigned char kind;
    unsigned char look;
    short level;
    unsigned char kinds[3];
    unsigned short count;
    unsigned char *next;
} Packet;

RIG_TEST_EXPORT long long rig_test_size(void) { return sizeof(Packet); }

RIG_TEST_EXPORT Packet rig_test_make(void) { return (Packet){200, 129, -300, {1, 0, 200}, 7, 0}; }

// Every field, each at its own weight, so one read elsewhere shows.
RIG_TEST_EXPORT int rig_test_sum(const Packet *p) {
    return p->kind + p->look * 2 + p->level * 3 + p->kinds[0] * 5 + p->kinds[1] * 7 + p->kinds[2] * 11 + p->count * 13;
}

RIG_TEST_EXPORT short rig_test_next(unsigned char kind, short level) { return kind == 200 ? 300 : level + 1; }
```

  `enum_alias.out`:

```
1 1 2 two
true 24 21011
IMAGE VISIBLE | GLOWING LOW [TEXT, NONE, IMAGE] 7
5048 126
HIGH -299
2 2 true [-300, 300]
```

- [ ] **Step 2: Run it:** `bin/run-tests --only run/enum_alias`. Expected: `6 passed, 0 failed`. On main two of the six fail, the program and its interpreted run: `expected "1 1 2 two", got "8 8 8 not two"`.
- [ ] **Step 3: The spec.** In 3.18, "Declaration", "one of the integer types of section 3.2; without one it is `int`." becomes:

  > one of the integer types of section 3.2 or an alias of one (section 3.22), which is the same as writing the type itself: with `Byte :: u8;`, `enum Byte` is `enum u8`. It is a name alone, so a named import's type goes there through an alias, `Byte :: M.Byte;`. Without a name it is `int`.

  In 4.9, "What a condition may use", "the structs whose sizes they take" becomes "the structs and enums whose sizes they take".
- [ ] **Step 4: Both full suites**, on Windows in debug and release and on Linux in debug. Expected on Windows: `2270 passed, 0 failed, 1 skipped` and `3909 passed, 0 failed, 5 skipped`. On Linux: `2254 passed, 0 failed` and `3880 passed, 0 failed, 6 skipped`.
- [ ] **Step 5: Compare with main** over every tracked `.rig` file, with `rig check` and an untrusted `rig lsp-check`: no file differs. Compare trees without a `.build`: two programs of `tests/projects/locked` load a file the suite leaves there. Commit: `A test with C and the spec for an enum over an alias`.

## Release note

> **This changes the layout of programs that build today.** An enum whose integer type is written through a type alias (`Byte :: u8; E :: enum Byte { A; }`) now has that type's size, alignment, sign and range. It was stored as an `int`, 8 bytes, with no error. Structs, arrays and C signatures that hold such an enum change size, and a member that doesn't fit the type is now an error. Data written by a program built before may not read back. Enums over a built-in type written by its name, or over none, are unchanged.

Label: `bug`.

## Settled

1. **No open choices.**
2. **The numbers of tests** above are for main at 89e2b0eb: the prototype's, and the 2 unit tests #435 added.
3. **Found on main and filed apart:** a top-level `#if` can change the meaning of a name its condition read (#436). It is the second of the Limits.
