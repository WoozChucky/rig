// test_build.cpp: rig test's program, its tests and its made main (see
// test_build.h).

#include "test_build.h"

#include "os.h"

// Whether scope `scope`'s module is one of the project's own (D3): its
// module.rig is PROJECT/module.rig, the lock naming the project's own
// module, or PROJECT/modules/NAME/module.rig, NAME the module's and no
// lock line's, by the loader's rules (load_same_file). rig's own modules,
// and the libraries in the cache, are elsewhere.
static bool project_module(Ast_File *tree, const Project *project, Diagnostics *d, Arena *a, s32 scope) {
    const Ast_Scope *s = &tree->scopes[scope];
    if (!project || !project->directory.count || s->module_file < 0 || s->module_file >= d->files.count) return false;
    String file = d->files[s->module_file].path;
    if (project->own_module.count && load_same_file(file, path_join(a, project->directory, str("module.rig")))) {
        return true;
    }
    if (lock_line_named(project->dependencies, s->name)) return false;
    String modules = path_join(a, project->directory, str("modules"));
    return load_same_file(file, path_join(a, path_join(a, modules, s->name), str("module.rig")));
}

// Adds scope `scope`'s tests to *tests, in load order (tree->procs'), each
// named `prefix` and its name.
static void add_tests_of(Ast_File *tree, s32 scope, String prefix, Arena *a, Array<Test_Entry> *tests) {
    for (s64 i = 0; i < tree->procs.count; i++) {
        Ast_Proc *proc = tree->procs[i];
        if (!proc->is_test || proc->is_broken || ast_scope_of(tree, proc->pos.file) != scope) continue;
        array_add(tests, {string_printf(a, STR_FMT STR_FMT, STR_ARG(prefix), STR_ARG(proc->name)), proc});
    }
}

// Adds `path`'s names, split at its separators ('/', and '\' on Windows),
// to *names, each a view of path's text. Only the first may be empty, a
// root's ("/a" is "", "a"), so a root's own separator, "C:\"'s, adds none.
static void add_path_names(String path, Array<String> *names) {
    s64 start = 0;
    for (s64 i = 0; i <= path.count; i++) {
        if (i < path.count && path.data[i] != '/' && !(HOST_IS_WINDOWS && path.data[i] == '\\')) continue;
        if (i > start || !names->count) array_add(names, String{path.data + start, i - start});
        start = i + 1;
    }
}

// `path` relative to `directory`, both made absolute from the directory rig
// runs in (path_absolute), its names separated by '/' on every system:
// "sub/a.rig", or "../x.rig" for a file beside the directory. Names are
// compared as the system compares them (os_fold_case). A path on another
// root than the directory's (another drive) has nothing in common with it,
// and is absolute, with '/' too. In the arena.
static String relative_path(Arena *a, String directory, String path) {
    String here = os_current_directory(a);
    Array<String> from = {}, to = {};
    add_path_names(path_absolute(a, here, directory, HOST_IS_WINDOWS), &from);
    String to_absolute = path_absolute(a, here, path, HOST_IS_WINDOWS);
    add_path_names(to_absolute, &to);
    // Each name as the volume of the directory it's in compares names:
    // `path`'s own directories, asked one by one.
    s64 common = 0;
    while (common < from.count && common < to.count) {
        String directory = {to_absolute.data, to[common].data - to_absolute.data};
        bool folds = os_folds_case(directory.count ? directory : to_absolute);
        if (!string_eq(os_fold_case_as(a, from[common], folds), os_fold_case_as(a, to[common], folds))) break;
        common++;
    }
    String relative = {};
    if (!common) {
        relative = to.count ? to[0] : String{};
        for (s64 i = 1; i < to.count; i++) {
            relative = string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(relative), STR_ARG(to[i]));
        }
    } else {
        for (s64 i = common; i < from.count; i++) {
            relative = relative.count ? string_printf(a, STR_FMT "/..", STR_ARG(relative)) : str("..");
        }
        for (s64 i = common; i < to.count; i++) {
            relative = relative.count ? string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(relative), STR_ARG(to[i])) : to[i];
        }
    }
    array_free(&from);
    array_free(&to);
    return string_copy(a, relative);
}

Array<Test_Entry> test_collect(Ast_File *tree, const Project *project, Diagnostics *d, Arena *a, s32 only_scope) {
    Array<Test_Entry> tests = {};
    if (only_scope < 0) add_tests_of(tree, 0, {}, a, &tests);
    for (s32 scope = 1; scope < tree->scopes.count; scope++) {
        if (only_scope >= 0 ? scope != only_scope : !project_module(tree, project, d, a, scope)) continue;
        add_tests_of(tree, scope, string_printf(a, STR_FMT ".", STR_ARG(tree->scopes[scope].name)), a, &tests);
    }
    // Two of one name (#scope_file tests in two files, say) are each named
    // by their file's path too, so the runner's names, and its filter, tell
    // them apart: relative, with '/' on every system, to the project's
    // directory for the program's (the main file's when there's none), to
    // the module's directory for a module's, after the module's name.
    Table<s64> named = {};
    for (s64 i = 0; i < tests.count; i++) {
        s64 *count = table_get(&named, tests[i].name);
        table_put(&named, tests[i].name, count ? *count + 1 : 1);
    }
    for (s64 i = 0; i < tests.count; i++) {
        if (*table_get(&named, tests[i].name) < 2) continue;
        String path = d->files[tests[i].proc->pos.file].path;
        const Ast_Scope *s = &tree->scopes[ast_scope_of(tree, tests[i].proc->pos.file)];
        String prefix = {}, directory = {};
        if (s->module_file >= 0 && s->module_file < d->files.count) {
            prefix = string_printf(a, STR_FMT ".", STR_ARG(s->name));
            directory = path_directory(d->files[s->module_file].path, HOST_IS_WINDOWS);
        } else if (project && project->directory.count) {
            directory = project->directory;
        } else if (d->files.count) {
            directory = path_directory(d->files[0].path, HOST_IS_WINDOWS);
        }
        tests[i].name = string_printf(a, STR_FMT STR_FMT ":" STR_FMT, STR_ARG(prefix),
                                      STR_ARG(relative_path(a, directory, path)), STR_ARG(tests[i].proc->name));
    }
    table_free(&named);
    return tests;
}

// The declaration of `name` in scope `scope`, a procedure (not an
// operator's) or a struct as `kind` says; null when it has none.
static Ast *declared_in(Ast_File *tree, s32 scope, String name, Ast_Kind kind) {
    if (kind == AST_PROC) {
        for (s64 i = 0; i < tree->procs.count; i++) {
            Ast_Proc *proc = tree->procs[i];
            if (proc->is_broken || proc->op != TOKEN_EOF || !string_eq(proc->name, name)) continue;
            if (ast_scope_of(tree, proc->pos.file) == scope) return proc;
        }
        return nullptr;
    }
    for (s64 i = 0; i < tree->globals.count; i++) {
        Ast *decl = tree->globals[i];
        if (decl->kind != kind || !string_eq(((Ast_Struct *)decl)->name, name)) continue;
        if (ast_scope_of(tree, decl->pos.file) == scope) return decl;
    }
    return nullptr;
}

// A name bound to `decl` (Ast_Name.bound), at `pos`.
static Ast_Name *bound_name(Arena *a, Position pos, String name, Ast *decl) {
    Ast_Name *node = ast_new<Ast_Name>(a, AST_NAME, pos);
    node->name = name;
    node->decl = decl;
    node->bound = true;
    return node;
}

bool test_add_main(Ast_File *tree, Array<Test_Entry> tests, Diagnostics *d, Arena *a) {
    // The program side's Testing: the one an #import of the program's side
    // reaches, from the program's scope or a module's that isn't a
    // library's, as each of them finds the same (module_find): rig's, the
    // project's own, or a lock's. A library's own, which only libraries
    // reach, isn't. None: the tests' signatures say what's wrong.
    if (!tree->scopes.count) return false;
    s32 testing = -1;
    for (s64 i = 0; i < tree->loads.count && testing < 0; i++) {
        Ast_Load *load = tree->loads[i];
        if (load->imports <= 0 || tree->scopes[ast_scope_of(tree, load->pos.file)].library) continue;
        const Ast_Scope *s = &tree->scopes[load->imports];
        if (s->module_file >= 0 && string_eq(s->name, str("Testing"))) testing = load->imports;
    }
    if (testing < 0) return false;
    Ast *test_main = declared_in(tree, testing, str("test_main"), AST_PROC);
    const char *missing = !test_main                                                 ? "test_main"
                          : !declared_in(tree, testing, str("Test"), AST_STRUCT)       ? "Test"
                          : !declared_in(tree, testing, str("Test_State"), AST_STRUCT) ? "Test_State"
                                                                                       : nullptr;
    if (missing) {
        diag_error(d, {0, 1, 1}, "rig test needs Testing's test_main, Test and Test_State; " STR_FMT " has no '%s'",
                   STR_ARG(d->files[tree->scopes[testing].module_file].path), missing);
        return false;
    }

    // main :: () { test_main(.[.{"NAME", proc}, ...]); }, every node at the
    // main file's 1:1.
    Position at = {0, 1, 1};
    Ast_Literal *entries = ast_new<Ast_Literal>(a, AST_LITERAL, at);
    entries->is_array = true;
    for (s64 i = 0; i < tests.count; i++) {
        Ast_Literal *entry = ast_new<Ast_Literal>(a, AST_LITERAL, at);
        Ast_String *name = ast_new<Ast_String>(a, AST_STRING, at);
        name->value = string_copy(a, tests[i].name);
        array_add(&entry->values, (Ast *)name);
        array_add(&entry->values, (Ast *)bound_name(a, at, tests[i].proc->name, tests[i].proc));
        array_add(&entries->values, (Ast *)entry);
    }
    Ast_Call *call = ast_new<Ast_Call>(a, AST_CALL, at);
    call->callee = bound_name(a, at, str("test_main"), test_main);
    array_add(&call->args, (Ast *)entries);
    Ast_Proc *made = ast_new<Ast_Proc>(a, AST_PROC, at);
    made->name = str("main");
    made->body = ast_new<Ast_Block>(a, AST_BLOCK, at);
    made->body->end = at;
    made->body->proc = made;
    array_add(&made->body->statements, (Ast *)call);

    // In its place in load order, before whatever the main file declares,
    // after Preload's, as the loader sorted procs (ast_sort_declarations).
    s64 place = 0;
    while (place < tree->procs.count && ast_before(tree, tree->procs[place]->pos, at)) place++;
    array_add(&tree->procs, made);
    for (s64 i = tree->procs.count - 1; i > place; i--) tree->procs[i] = tree->procs[i - 1];
    tree->procs[place] = made;
    tree->made_main = made;
    tree->testing = true;
    return true;
}
