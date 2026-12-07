// test_build.h: rig test's program (spec 7.14, 10.1): the tests it runs,
// found in a loaded program, and the main it adds to the program to run
// them, through the Testing module's runner.
//
// Which tests run are the code the project's programmer wrote: every #test
// of the program's own scope, and of each module of the project's own the
// program reaches, never a library's or one of rig's modules' (the
// design's D3). The program's are named by their names alone, a module's
// with its name first, geo.test_area; two that would have one name are
// each named by its file's path too, relative and with '/', so the runner,
// and its filter, tell them apart: a.rig:test_a, sub/b.rig:test_a,
// geo.extra.rig:test_hidden.
//
// The made main is `main :: () { test_main(.[.{"NAME", proc}, ...]); }`:
// one call of Testing's test_main, which reads the filter, runs the tests
// and ends the program with their status (spec 10.1). Testing is the one
// on the program's side, which the program and the project's modules
// import (a library's lock may name a Testing of its own, which only it
// sees), and its contract is three names: Test_State, which a test takes;
// Test :: struct { name: string; body: (*Test_State); }, each entry; and
// test_main :: (tests: []Test). The main reaches each test, and
// test_main, wherever it is (a #scope_file or #scope_module test, a module
// the main file doesn't import), as its names are bound to their
// declarations (Ast_Name.bound), never looked up.

#pragma once

#include "ast.h"
#include "load.h"

// One test that rig test runs: its name as the runner shows it, and its procedure.
struct Test_Entry { String name; Ast_Proc *proc; };

// The tests of D3, in load order: the program scope's, then each of the
// project's own modules' (PROJECT/module.rig when project->own_module names
// it; PROJECT/modules/NAME when NAME has no line in project->dependencies),
// named NAME for the program's, MODULE.NAME for a module's, and PATH:NAME,
// or MODULE.PATH:NAME, when another entry has the same name.
//
// The modules are taken in the order the program first reached them
// (Ast_File.scopes), each module's tests in load order; a module's
// module.rig is compared with those two paths by the loader's rules
// (load_same_file). PATH is the path of the test's file, as d has it,
// relative to the project's directory (the main file's, with no project)
// for the program's, and to the module's directory for a module's, its
// names separated by '/' on every system. The names are in the arena; the
// array is the caller's to free (array_free).
//
// only_scope, when it isn't negative, is rig test's module mode: the tests
// of that scope alone, whoever's module it is, named MODULE.NAME.
Array<Test_Entry> test_collect(Ast_File *tree, const Project *project, Diagnostics *d, Arena *a, s32 only_scope = -1);

// Adds to tree, for rig test, `main :: () { test_main(.[.{"NAME", proc}, ...]); }`,
// at the main file's 1:1, every name bound (Ast_Name::bound) to its
// declaration: test_main and Test from the program side's Testing (the
// one the program's side imports, below), each proc the entry's.
// Sets tree->testing. False when that Testing lacks test_main, Test or
// Test_State, with `rig test needs Testing's test_main, Test and
// Test_State; PATH has no 'NAME'` in d (PATH its module.rig's).
//
// The program side's Testing is the one an #import in a file of the
// program's scope, or of a module's that isn't a library's
// (Ast_Scope.library), reaches: each finds the same one (load.h's
// module_find), rig's, the project's own or the one its lock names. The
// main is in tree->procs, in its place in load order, and is
// tree->made_main, which no scope declares: the checker makes it the
// program's main (Ast_Proc.is_program_main), and the program's own main,
// if any, an ordinary procedure, which lowering names main$2. Test needs
// no name in it: the literal's type is test_main's parameter's, as any
// argument's. NAME is the first of the three missing, in that order, at
// the main file's 1:1. With no Testing on the program's side, false, with
// nothing said: each test's *Test_State is then the checker's unknown
// name, which says what's wrong. The nodes are in the arena.
bool test_add_main(Ast_File *tree, Array<Test_Entry> tests, Diagnostics *d, Arena *a);
