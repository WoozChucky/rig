# A Pointer of an Ambiguous Type

**Goal:** `Color *p = null;`, with `Color` in two imports, is told the ambiguity alone, and declares `p`, as it does when one import has `Color` (issue #459).

**Spec:** `docs/rig-spec.md` 2.14 ("It is said once at each use, which then means neither, nothing more being said of it"), unchanged.

## Why

`check_statement` declares the name of a pointer declared as in C when what's before the `*` names a type (issue #427). A name that two imports have names none, so the statement was a product, whose `p` is an unknown identifier, as is `p` at every later use. A built-in type's name was let through in #456.

## Decision

Any name that two imports have, not only a built-in type's, is taken for a type there. Whether either import's is one isn't asked: the program is wrong, and the error to fix is the ambiguity.

## Limits

- In a product written as a statement, `a * b;` with `a` in two imports, whatever is wrong with `b` there (unknown, a type, a module, in two imports too) is told only once the ambiguity is fixed, as when one import has `a` and it's a type. Such a statement does nothing, so it's hardly ever meant. Taking `a` for a type only when `b` would be declared keeps those errors, and was tried: more code for them than they're worth.
- An instance of a generic struct that two imports have, `Box(int) *p = null;`, and a `*` before the type too, `*Color *p = null;`, still say that `p` is unknown.
- In a generic's body `Color *p = null;` still says that `p` is unknown, whether `Color` is ambiguous or not.

## The task

- [x] **Test first:** `import_ambiguity` (tests/unit/test_checker.cpp), `Color *p`, its uses, `Color **q`, and `(Color) *p`, which stays a product. It fails with five unknown identifiers.
- [x] **The change:** the condition in `check_statement` (src/checker.cpp) asks whether what's before the `*` is a name, not whether it's a built-in type's.
- [x] Both suites, on Windows and Linux.
