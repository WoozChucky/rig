// bindings_clang.cpp: libclang, clang's C API, which rig bindings reads C
// headers with (spec 10.10): where it is, beside rig, its table of
// functions, loaded at run time, and the reading of a header into the C
// model (bindings.h), the one place rig bindings calls it.

#include "bindings.h"
#include "link.h"  // macos_sdk, MACOS_OLDEST
#include "os.h"

String libclang_path(Arena *a) {
    return path_join(a, os_executable_directory(a), str(LIBCLANG_FILE));
}

String clang_resource_dir(Arena *a) {
    return path_join(a, os_executable_directory(a), str("clang"));
}

bool clang_use_host_sdk(Arena *a, String *said) {
#ifdef __APPLE__
    // xcrun answers with SDKROOT's SDK when that's set, an iPhone's say.
    const char *variable = getenv("SDKROOT");
    String own = variable ? string_printf(a, "%s", variable) : String{};
    unsetenv("SDKROOT");
    String path = {}, version = {}, error = {};
    if (!macos_sdk(a, &path, &version, &error, said)) {
        if (variable) setenv("SDKROOT", string_cstr(a, own), 1);
        return false;
    }
    setenv("SDKROOT", string_cstr(a, path), 1);
    setenv("MACOSX_DEPLOYMENT_TARGET", MACOS_OLDEST, 1);
#else
    (void)a;
    (void)said;
#endif
    return true;
}

bool clang_api_load(Arena *a, String path, Clang_Api *api, String *error) {
    *api = {};
    void *library = nullptr;
    String reason = {};
    if (!os_load_library(a, path, &library, &reason)) {
        const char *script = HOST_IS_WINDOWS ? "build.bat" : "build.sh";
        *error = string_printf(a,
                               "rig bindings needs libclang, and " STR_FMT " can't be loaded: " STR_FMT
                               "; rebuild Rig with %s, which puts it beside rig, or install Rig again",
                               STR_ARG(path), STR_ARG(reason), script);
        return false;
    }
    // Each function by its name, into the field of that name, typed as the
    // field is: os_library_function gives a void *, which only a cast makes
    // the function's pointer. The first one missing stops the loading; the
    // library stays loaded, as os_load_library's always do, unused.
#define CLANG_LOAD(f)                                                                                         \
    api->f = (decltype(api->f))os_library_function(library, str(#f));                                       \
    if (!api->f) {                                                                                            \
        *api = {};                                                                                            \
        *error = string_printf(a, STR_FMT " isn't the libclang %d rig bindings needs: it has no " #f,         \
                               STR_ARG(path), LLVM_VERSION_MAJOR);                                            \
        return false;                                                                                         \
    }
    CLANG_FUNCTIONS(CLANG_LOAD)
#undef CLANG_LOAD
    // Another major version's libclang reads with other headers than the
    // clang/include beside rig, and may lay out or name what it reads
    // otherwise.
    CXString version = api->clang_getClangVersion();
    const char *text = api->clang_getCString(version);
    *error = clang_version_problem(a, path, str(text ? text : ""));
    api->clang_disposeString(version);
    if (error->count) {
        *api = {};
        return false;
    }
    return true;
}

String clang_version_problem(Arena *a, String path, String version) {
    // The digits after "clang version ", up to the first '.'.
    String marker = str("clang version ");
    for (s64 i = 0; i + marker.count <= version.count; i++) {
        if (!string_eq(string_slice(version, i, marker.count), marker)) continue;
        s64 start = i + marker.count, end = start;
        while (end < version.count && version.data[end] >= '0' && version.data[end] <= '9') end++;
        String major = string_slice(version, start, end - start);
        bool dotted = end < version.count && version.data[end] == '.';
        if (dotted && string_eq(major, str(BINDINGS_STRINGIZE(LLVM_VERSION_MAJOR)))) return {};
        break;
    }
    return string_printf(a, STR_FMT " isn't the libclang %d rig bindings needs: it is " STR_FMT, STR_ARG(path),
                         LLVM_VERSION_MAJOR, STR_ARG(version));
}

// ---------------------------------------------------------------------------
// Reading a header into the C model (bindings_read_header)
//
// Three passes over libclang's cursors, the header's translation unit kept
// open through all three:
// 1. The declarations: the translation unit's children, in source order,
//    each declaration and macro of a bound file (spec 10.10) made a
//    Bind_Decl, the records and enums declared inside a record after it,
//    nothing of their contents read yet.
// 2. The macros: each object-like macro that isn't empty is declared in a
//    second translation unit, `static const __typeof__(M) __rig_macro_M =
//    M;`, which includes the header, and clang evaluates what compiles
//    (spec 10.10). Its errors only say which macros aren't constants, and
//    those whose lines an error may have swallowed are declared again in
//    another.
// 3. The contents: each declaration's fields, members and types. Types are
//    read as they're met: a struct, union, enum or typedef the first pass
//    didn't make, a system header's, gets its Bind_Decl then, at the end of
//    the list, and is read in turn by this pass, a system header's record
//    only once something needs it whole, not only through a pointer.

// What the reader keeps of each Bind_Decl beside it, at the same index.
struct Clang_Decl {
    CXCursor cursor;  // its first declaration (clang's canonical cursor); a macro's definition
    // A function's or variable's last declaration in a bound file, whose
    // type is the most complete: clang gives each declaration C's composite
    // of those before it (int f(); then int f(int x); is a function of an
    // int, named x).
    CXCursor last;
    bool filled;      // its contents are read (or it has none to read)
    bool needed;      // a system header's record: needed whole, not only pointed at
    bool candidate;   // a macro the macro pass evaluates
};

// The reader's state, for one header.
struct Clang_Reader {
    Arena *a;
    const Clang_Api *api;
    CXTranslationUnit tu;     // the header's
    Bindings *out;
    Array<Clang_Decl> state;  // one per out->decls
    // A declaration's index by the address of clang's Decl behind its
    // canonical cursor (data[0]), which every redeclaration shares: exact
    // within the header's translation unit, unnamed records included.
    Table<s32> by_decl;
    // A declaration's index by its USR, clang's name for a declaration that
    // is the same in every translation unit that includes its file: the
    // macro pass's literals name their types (records, typedefs) through it.
    Table<s32> by_usr;
    Table<s32> macros;        // a macro's index by its name
};

// A CXString's text, copied into the arena; the CXString is disposed of.
static String clang_text(Clang_Reader *r, CXString s) {
    const char *text = r->api->clang_getCString(s);
    String out = string_copy(r->a, str(text ? text : ""));
    r->api->clang_disposeString(s);
    return out;
}

// Whether a CXString's text is `text`; the CXString is disposed of. For
// the checks made of every type met (clang_is_va_list's), which shouldn't
// copy into the arena what they only look at.
static bool clang_text_is(Clang_Reader *r, CXString s, const char *text) {
    const char *spelled = r->api->clang_getCString(s);
    bool same = spelled && strcmp(spelled, text) == 0;
    r->api->clang_disposeString(s);
    return same;
}

static String clang_spelling(Clang_Reader *r, CXCursor c) {
    return clang_text(r, r->api->clang_getCursorSpelling(c));
}

static CXType clang_canonical(Clang_Reader *r, CXType t) {
    return r->api->clang_getCanonicalType(t);
}

// A cursor's children, in order, in a new array the caller frees.
static CXChildVisitResult clang_child_add(CXCursor c, CXCursor parent, CXClientData data) {
    (void)parent;
    array_add((Array<CXCursor> *)data, c);
    return CXChildVisit_Continue;
}
static Array<CXCursor> clang_children(Clang_Reader *r, CXCursor c) {
    Array<CXCursor> children = {};
    r->api->clang_visitChildren(c, clang_child_add, &children);
    return children;
}

// Whether a cursor has a child of `kind` (an attribute among them).
static bool clang_has_child(Clang_Reader *r, CXCursor c, CXCursorKind kind) {
    Array<CXCursor> children = clang_children(r, c);
    bool found = false;
    for (s64 i = 0; i < children.count; i++) found = found || r->api->clang_getCursorKind(children[i]) == kind;
    array_free(&children);
    return found;
}

// A record's fields, as clang_Type_visitFields gives them: every
// FieldDecl, in order, the unnamed one clang makes for each anonymous member
// among them (which a cursor's children leave out), in a new array the
// caller frees.
static CXVisitorResult clang_field_add(CXCursor c, CXClientData data) {
    array_add((Array<CXCursor> *)data, c);
    return CXVisit_Continue;
}
static Array<CXCursor> clang_fields(Clang_Reader *r, CXType record) {
    Array<CXCursor> fields = {};
    r->api->clang_Type_visitFields(record, clang_field_add, &fields);
    return fields;
}

// The file a cursor is in, and its line there, where its text is expanded
// (a declaration a macro writes is where the macro is used). Null for
// clang's own declarations, which no file holds (__builtin_va_list), and
// for the command line's macros.
static CXFile clang_file(Clang_Reader *r, CXCursor c, u32 *line) {
    CXFile file = nullptr;
    unsigned at_line = 0, column = 0, offset = 0;
    r->api->clang_getExpansionLocation(r->api->clang_getCursorLocation(c), &file, &at_line, &column, &offset);
    if (line) *line = at_line;
    return file;
}

// Whether `file`, of translation unit `tu`, is a system header (spec
// 10.10): one clang found in a system directory, its own, the system's or
// one of -isystem, which it marks so from the file's first byte. A #pragma
// system_header (GCC's or clang's) marks only the lines after it, so a
// header found otherwise, through -I or by quotes, is told by its first
// byte, and is the header's own whole.
static bool clang_is_system_file(Clang_Reader *r, CXTranslationUnit tu, CXFile file) {
    return r->api->clang_Location_isInSystemHeader(r->api->clang_getLocationForOffset(tu, file, 0));
}

// Whether the declaration at `c`, of the header's translation unit, is
// bound (spec 10.10): in a file, and not in a system header. clang's own
// aren't.
static bool clang_bound(Clang_Reader *r, CXCursor c) {
    CXFile file = clang_file(r, c, nullptr);
    return file && !clang_is_system_file(r, r->tu, file);
}

// A new Bind_Decl of `kind` named `c_name`, made from `c`, its first
// declaration, at the end of the list: where it is, and whether a system
// header declares it (a function or a variable the header declares again
// is the header's: clang_declare). Returns its index.
static s32 clang_decl_new(Clang_Reader *r, Decl_Kind kind, CXCursor c, String c_name) {
    Bind_Decl d = {};
    d.kind = kind;
    d.c_name = c_name;
    d.parent = -1;
    d.from_system = !clang_bound(r, c);
    u32 line = 0;
    CXFile file = clang_file(r, c, &line);
    if (file) d.file = clang_text(r, r->api->clang_getFileName(file));
    d.line = (s32)line;
    array_add(&r->out->decls, d);
    Clang_Decl state = {};
    state.cursor = c;
    state.last = c;
    array_add(&r->state, state);
    return (s32)(r->out->decls.count - 1);
}

// The index of the declaration whose first declaration is `first` (a
// canonical cursor), if it has a Bind_Decl yet.
static s32 *clang_known(Clang_Reader *r, CXCursor first) {
    return table_get(&r->by_decl, pointer_key(&first.data[0]));
}

// Records the index of a new declaration under its canonical cursor and,
// for the macro pass, its USR.
static void clang_remember(Clang_Reader *r, CXCursor first, s32 index) {
    table_put(&r->by_decl, string_copy(r->a, pointer_key(&first.data[0])), index);
    String usr = clang_text(r, r->api->clang_getCursorUSR(first));
    if (usr.count && !table_get(&r->by_usr, usr)) table_put(&r->by_usr, usr, index);
}

// A struct's, union's or enum's tag, or empty when it has none: `struct {
// ... }`, alone or named by a typedef. clang spells a record without a tag
// by its typedef's name, or as "struct (unnamed at FILE:LINE:COL)", so a
// tag is told by the record's type's spelling, which C writes with the
// keyword before a tag ("struct Vector2") and without it before a typedef's
// name ("Vector2").
static String clang_tag(Clang_Reader *r, CXCursor c) {
    if (r->api->clang_Cursor_isAnonymous(c)) return {};
    String name = clang_spelling(r, c);
    CXCursorKind kind = r->api->clang_getCursorKind(c);
    const char *keyword = kind == CXCursor_StructDecl ? "struct" : kind == CXCursor_UnionDecl ? "union" : "enum";
    String tagged = string_printf(r->a, "%s " STR_FMT, keyword, STR_ARG(name));
    String type = clang_text(r, r->api->clang_getTypeSpelling(r->api->clang_getCursorType(c)));
    return string_eq(type, tagged) ? name : String{};
}

// The Bind_Decl of the struct, union or enum any of whose declarations is
// `c`, made the first time one is met. A record starts incomplete (size and
// alignment -2), the third pass reading its definition, if it has one.
static s32 clang_tag_decl(Clang_Reader *r, CXCursor c) {
    CXCursor first = r->api->clang_getCanonicalCursor(c);
    if (s32 *known = clang_known(r, first)) return *known;
    CXCursorKind kind = r->api->clang_getCursorKind(first);
    Decl_Kind decl_kind = kind == CXCursor_StructDecl  ? DECL_STRUCT
                          : kind == CXCursor_UnionDecl ? DECL_UNION
                                                       : DECL_ENUM;
    s32 i = clang_decl_new(r, decl_kind, first, clang_tag(r, first));
    clang_remember(r, first, i);
    Bind_Decl *d = &r->out->decls[i];
    d->is_tag = true;
    if (decl_kind != DECL_ENUM) {
        d->anonymous_member = r->api->clang_Cursor_isAnonymousRecordDecl(first);
        d->size = d->align = -2;
    }
    return i;
}

// The Bind_Decl of the typedef, function or variable any of whose
// declarations is `c`, of `kind`, made the first time one is met (*made
// says so).
static s32 clang_plain_decl(Clang_Reader *r, CXCursor c, Decl_Kind kind, bool *made) {
    CXCursor first = r->api->clang_getCanonicalCursor(c);
    *made = false;
    if (s32 *known = clang_known(r, first)) return *known;
    s32 i = clang_decl_new(r, kind, first, clang_spelling(r, first));
    clang_remember(r, first, i);
    *made = true;
    return i;
}

static C_Type *clang_new_type(Clang_Reader *r, C_Kind kind) {
    C_Type *t = arena_new<C_Type>(r->a);
    t->kind = kind;
    return t;
}

static C_Type *clang_named(Clang_Reader *r, s32 decl) {
    C_Type *t = clang_new_type(r, C_NAMED);
    t->decl = decl;
    return t;
}

// The C_FUNCTION `t` is made of through any number of pointers and arrays
// (an array of function pointers, a pointer to one), or null when it's
// none: the function whose parameters a declarator of `t` names.
static C_Type *clang_function_within(C_Type *t) {
    while (t && (t->kind == C_POINTER || t->kind == C_ARRAY)) t = t->element;
    return t && t->kind == C_FUNCTION ? t : nullptr;
}

// Whether `t` is C's va_list (spec 10.10), which is a different type on
// each system: a char * on Windows; on Linux an array of one struct
// __va_list_tag, which a parameter has decayed to a pointer to it. So it's
// told by its sugar: a typedef named va_list, __builtin_va_list or
// __gnuc_va_list on the way from `t` to its type, or by the record
// __va_list_tag, the type itself, the target of the pointer it is, or the
// element of its array.
static bool clang_is_va_list(Clang_Reader *r, CXType t) {
    const Clang_Api *api = r->api;
    for (;;) {
        if (t.kind == CXType_Elaborated) {
            t = api->clang_Type_getNamedType(t);
            continue;
        }
        if (t.kind != CXType_Typedef) break;
        CXCursor d = api->clang_getTypeDeclaration(t);
        if (clang_text_is(r, api->clang_getCursorSpelling(d), "va_list") ||
            clang_text_is(r, api->clang_getCursorSpelling(d), "__builtin_va_list") ||
            clang_text_is(r, api->clang_getCursorSpelling(d), "__gnuc_va_list")) {
            return true;
        }
        t = api->clang_getTypedefDeclUnderlyingType(d);
    }
    CXType c = clang_canonical(r, t);
    if (c.kind == CXType_Pointer) c = clang_canonical(r, api->clang_getPointeeType(c));
    else if (c.kind == CXType_ConstantArray) c = clang_canonical(r, api->clang_getArrayElementType(c));
    return c.kind == CXType_Record &&
           clang_text_is(r, api->clang_getCursorSpelling(api->clang_getTypeDeclaration(c)), "__va_list_tag");
}

// Whether a canonical type is one of the integer types a C_INT is, or
// _Bool: the types whose values clang evaluates to an integer of at most
// 64 bits, an enum's included.
static bool clang_is_integer(CXTypeKind kind) {
    switch (kind) {
    case CXType_Bool:
    case CXType_Char_U:
    case CXType_UChar:
    case CXType_UShort:
    case CXType_UInt:
    case CXType_ULong:
    case CXType_ULongLong:
    case CXType_Char_S:
    case CXType_SChar:
    case CXType_Short:
    case CXType_Int:
    case CXType_Long:
    case CXType_LongLong:
    case CXType_Enum:
        return true;
    default:
        return false;
    }
}

// Whether an integer type of clang_is_integer is signed. Plain char is
// signed by default on both systems (CXType_Char_S); with -funsigned-char
// clang gives CXType_Char_U, unsigned.
static bool clang_is_signed(CXTypeKind kind) {
    return kind == CXType_Char_S || kind == CXType_SChar || kind == CXType_Short || kind == CXType_Int ||
           kind == CXType_Long || kind == CXType_LongLong;
}

// A system header's record that something needs whole, `t` it or an array
// of it, through any typedefs: the third pass reads its fields. A record
// that is only pointed at is bound as struct {} (spec 10.10), so what it
// holds needn't be bound at all.
static void clang_need(Clang_Reader *r, CXType t);

static C_Type *clang_function_type(Clang_Reader *r, CXType t);

// Whether `s` has ":LINE:COL)" at `at`, the end of where clang says a
// record with no name is.
static bool clang_location_end(String s, s64 at) {
    for (s32 number = 0; number < 2; number++) {
        if (at >= s.count || s.data[at] != ':') return false;
        s64 digits = ++at;
        while (at < s.count && s.data[at] >= '0' && s.data[at] <= '9') at++;
        if (at == digits) return false;
    }
    return at < s.count && s.data[at] == ')';
}

// C's spelling of a type, in the arena, for a skip's reason, its records
// with no name's places cut to their files' last names, as the header's
// name is: clang writes "(unnamed at ../t.h:1:20)" with the file as it was
// given, which the bindings' bytes mustn't depend on (spec 10.10).
static String clang_reason_spelling(Clang_Reader *r, String spelling) {
    String out = {};
    s64 from = 0;
    for (s64 i = 0; i < spelling.count; i++) {
        String rest = string_slice(spelling, i, spelling.count - i);
        bool unnamed = (rest.count >= 8 && memcmp(rest.data, "(unnamed", 8) == 0) ||
                       (rest.count >= 10 && memcmp(rest.data, "(anonymous", 10) == 0);
        if (!unnamed) continue;
        s64 path = i;
        while (path + 4 <= spelling.count && memcmp(spelling.data + path, " at ", 4) != 0) path++;
        if (path + 4 > spelling.count) break;
        path += 4;
        s64 end = path;
        while (end < spelling.count && !clang_location_end(spelling, end)) end++;
        if (end == spelling.count) break;
        String name = path_last_name(string_slice(spelling, path, end - path), HOST_IS_WINDOWS);
        out = string_printf(r->a, STR_FMT STR_FMT STR_FMT, STR_ARG(out),
                            STR_ARG(string_slice(spelling, from, path - from)), STR_ARG(name));
        from = end;
        i = end;
    }
    if (!from) return spelling;
    return string_printf(r->a, STR_FMT STR_FMT, STR_ARG(out),
                         STR_ARG(string_slice(spelling, from, spelling.count - from)));
}

// `t` as a C_Type (spec 10.10): numbers by their canonical type; void;
// pointers, arrays and functions, of what they're made of; a struct, union
// or enum as C_NAMED of its Bind_Decl. A typedef is C_NAMED of its own
// Bind_Decl when it's bound; a system header's is seen through, the
// number it names becoming that number (size_t a u64), but for one that
// names a struct, union or enum (FILE), whose name the bindings use too
// (spec 10.10). `pointed`: `t` is a pointer's target, so a system header's
// record it reaches needn't be read whole.
static C_Type *clang_type(Clang_Reader *r, CXType t, bool pointed) {
    const Clang_Api *api = r->api;
    if (clang_is_va_list(r, t)) return clang_new_type(r, C_VA_LIST);
    while (t.kind == CXType_Elaborated) t = api->clang_Type_getNamedType(t);
    if (t.kind == CXType_Typedef) {
        CXCursor d = api->clang_getTypeDeclaration(t);
        bool made = false;
        if (clang_bound(r, d)) {
            s32 i = clang_plain_decl(r, d, DECL_TYPEDEF, &made);
            if (!pointed) clang_need(r, t);
            return clang_named(r, i);
        }
        CXType under = api->clang_getTypedefDeclUnderlyingType(d);
        CXTypeKind kind = clang_canonical(r, under).kind;
        if (kind != CXType_Record && kind != CXType_Enum) return clang_type(r, under, pointed);
        // A system typedef of a record or an enum: read here and now, since
        // it's what it names and nothing more; the record's need is its
        // uses' own.
        s32 i = clang_plain_decl(r, d, DECL_TYPEDEF, &made);
        if (made) {
            r->state[i].filled = true;
            C_Type *named = clang_type(r, under, pointed);
            r->out->decls[i].type = named;
        } else if (!pointed) {
            clang_need(r, under);
        }
        return clang_named(r, i);
    }
    // Any other sugar (__typeof__) is seen through to the canonical type.
    CXType canonical = clang_canonical(r, t);
    if (t.kind != canonical.kind) t = canonical;
    C_Type *out = nullptr;
    switch (t.kind) {
    case CXType_Void:
        return clang_new_type(r, C_VOID);
    case CXType_Bool:
        out = clang_new_type(r, C_BOOL);
        out->size = (s32)api->clang_Type_getSizeOf(t);
        return out;
    case CXType_Char_S:
    case CXType_Char_U:
    case CXType_SChar:
    case CXType_UChar:
    case CXType_Short:
    case CXType_UShort:
    case CXType_Int:
    case CXType_UInt:
    case CXType_Long:
    case CXType_ULong:
    case CXType_LongLong:
    case CXType_ULongLong:
        out = clang_new_type(r, C_INT);
        out->size = (s32)api->clang_Type_getSizeOf(t);
        out->is_signed = clang_is_signed(t.kind);
        out->is_char = t.kind == CXType_Char_S || t.kind == CXType_Char_U;
        return out;
    case CXType_Float:
    case CXType_Double:
        out = clang_new_type(r, C_FLOAT);
        out->size = (s32)api->clang_Type_getSizeOf(t);
        return out;
    case CXType_Pointer: {
        out = clang_new_type(r, C_POINTER);
        C_Type *element = clang_type(r, api->clang_getPointeeType(t), true);
        out->element = element;
        return out;
    }
    case CXType_ConstantArray:
    case CXType_IncompleteArray: {
        out = clang_new_type(r, C_ARRAY);
        out->count = t.kind == CXType_ConstantArray ? api->clang_getArraySize(t) : 0;
        C_Type *element = clang_type(r, api->clang_getArrayElementType(t), false);
        out->element = element;
        return out;
    }
    case CXType_Record: {
        s32 i = clang_tag_decl(r, api->clang_getTypeDeclaration(t));
        if (!pointed) r->state[i].needed = true;
        return clang_named(r, i);
    }
    case CXType_Enum:
        return clang_named(r, clang_tag_decl(r, api->clang_getTypeDeclaration(t)));
    case CXType_FunctionProto:
    case CXType_FunctionNoProto:
        // A function pointer of another convention than C's (vectorcall,
        // ms_abi on Linux) is a type Rig hasn't got: #c_call is C's.
        if (api->clang_getFunctionTypeCallingConv(t) == CXCallingConv_C) return clang_function_type(r, t);
        break;
    default:
        break;
    }
    out = clang_new_type(r, C_UNSUPPORTED);
    out->spelling =
        clang_reason_spelling(r, clang_text(r, api->clang_getTypeSpelling(api->clang_getUnqualifiedType(canonical))));
    return out;
}

static void clang_need(Clang_Reader *r, CXType t) {
    CXType c = clang_canonical(r, t);
    while (c.kind == CXType_ConstantArray || c.kind == CXType_IncompleteArray) {
        c = clang_canonical(r, r->api->clang_getArrayElementType(c));
    }
    if (c.kind != CXType_Record) return;
    s32 i = clang_tag_decl(r, r->api->clang_getTypeDeclaration(c));
    r->state[i].needed = true;
}

// A parameter's type as C passes it: an array as a pointer to its element
// (int a[4] is an int *, int m[2][3] an int (*)[3]), a function as a pointer
// to it. libclang gives a parameter's type as written, before C decays it,
// sugar and all, so va_list is still va_list on Linux, where it's an
// array.
static C_Type *clang_param_type(Clang_Reader *r, CXType t) {
    const Clang_Api *api = r->api;
    if (clang_is_va_list(r, t)) return clang_new_type(r, C_VA_LIST);
    CXType c = clang_canonical(r, t);
    switch (c.kind) {
    case CXType_ConstantArray:
    case CXType_IncompleteArray:
    case CXType_VariableArray:
    case CXType_DependentSizedArray: {
        // The element as written when `t` is the array itself, else the
        // canonical one: a typedef of an array decays too.
        CXType array = t.kind == c.kind ? t : c;
        C_Type *p = clang_new_type(r, C_POINTER);
        C_Type *element = clang_type(r, api->clang_getArrayElementType(array), false);
        p->element = element;
        return p;
    }
    case CXType_FunctionProto:
    case CXType_FunctionNoProto: {
        C_Type *p = clang_new_type(r, C_POINTER);
        C_Type *element = clang_type(r, t, true);
        p->element = element;
        return p;
    }
    default:
        return clang_type(r, t, false);
    }
}

// Whether C passes a parameter of type `t` as a pointer it decays to: an
// array's or a function's, a Linux va_list (an array of one
// __va_list_tag) among them.
static bool clang_decays(Clang_Reader *r, CXType t) {
    CXTypeKind kind = clang_canonical(r, t).kind;
    return kind == CXType_ConstantArray || kind == CXType_IncompleteArray || kind == CXType_VariableArray ||
           kind == CXType_DependentSizedArray || kind == CXType_FunctionProto || kind == CXType_FunctionNoProto;
}

// A parameter's type as C spells it, as C passes it, in the arena: as
// written, but an array's or a function's as the pointer C passes, which
// libclang has no way to make: int[4] is int *, char *[2] char **,
// int[2][3] int (*)[3], void (int) void (*)(int).
static String clang_passed_spelling(Clang_Reader *r, CXType t) {
    const Clang_Api *api = r->api;
    CXType c = clang_canonical(r, t);
    if (!clang_decays(r, t)) return clang_reason_spelling(r, clang_text(r, api->clang_getTypeSpelling(t)));
    bool array = c.kind != CXType_FunctionProto && c.kind != CXType_FunctionNoProto;
    // What the pointer points at: an array's element (the one written when
    // `t` is the array itself, as clang_param_type takes it), or the function.
    CXType pointed = array ? api->clang_getArrayElementType(t.kind == c.kind ? t : c) : t;
    String target = clang_reason_spelling(r, clang_text(r, api->clang_getTypeSpelling(pointed)));
    // A target that is an array or a function itself: (*) before its [ or
    // its parameters' (; one that is a pointer to either, (*) in it
    // already, a * more there: int (*)(int) is int (**)(int). A record
    // with no name's place, "(unnamed at t.h:1:20)", is no such (.
    for (s64 i = 0; i < target.count; i++) {
        String rest = string_slice(target, i, target.count - i);
        if (bindings_starts_with(rest, "(unnamed") || bindings_starts_with(rest, "(anonymous")) {
            while (i < target.count && target.data[i] != ')') i++;
            continue;
        }
        if (target.data[i] != '[' && target.data[i] != '(') continue;
        if (target.data[i] == '(' && i + 1 < target.count && target.data[i + 1] == '*') {
            return string_printf(r->a, STR_FMT "*" STR_FMT, STR_ARG(string_slice(target, 0, i + 1)),
                                 STR_ARG(string_slice(target, i + 1, target.count - i - 1)));
        }
        bool spaced = i > 0 && target.data[i - 1] == ' ';
        return string_printf(r->a, STR_FMT "%s(*)" STR_FMT, STR_ARG(string_slice(target, 0, i)), spaced ? "" : " ",
                             STR_ARG(string_slice(target, i, target.count - i)));
    }
    bool pointer = target.count && target.data[target.count - 1] == '*';
    return string_printf(r->a, STR_FMT "%s*", STR_ARG(target), pointer ? "" : " ");
}

// A function's type as C_FUNCTION: its parameters' types (clang_param_type),
// unnamed (its declarations name them), each with C's spelling of it and
// its size, its result, and whether it takes C's '...' after them. A
// function declared without a prototype, int f(), takes nothing (spec
// 10.10), where libclang would call it variadic.
static C_Type *clang_function_type(Clang_Reader *r, CXType t) {
    const Clang_Api *api = r->api;
    C_Type *f = clang_new_type(r, C_FUNCTION);
    int count = api->clang_getNumArgTypes(t);  // -1 without a prototype
    for (int i = 0; i < count; i++) {
        C_Param p = {};
        CXType arg = api->clang_getArgType(t, (unsigned)i);
        p.type = clang_param_type(r, arg);
        // As C passes it: an array or a function as a pointer, of the
        // host's size, which rig bindings writes the bindings of. A va_list
        // is spelt so on every system, not as what it is on this one.
        p.spelling = p.type->kind == C_VA_LIST ? str("va_list") : clang_passed_spelling(r, arg);
        p.size = clang_decays(r, arg) ? (s64)sizeof(void *) : api->clang_Type_getSizeOf(arg);
        array_add(&f->params, p);
    }
    C_Type *result = clang_type(r, api->clang_getResultType(t), false);
    f->result = result;
    f->variadic = clang_canonical(r, t).kind == CXType_FunctionProto && api->clang_isFunctionTypeVariadic(t);
    return f;
}

// A declarator's ParmDecl children, in a new array the caller frees.
static Array<CXCursor> clang_parm_decls(Clang_Reader *r, CXCursor declarator) {
    Array<CXCursor> children = clang_children(r, declarator);
    Array<CXCursor> parms = {};
    for (s64 i = 0; i < children.count; i++) {
        if (r->api->clang_getCursorKind(children[i]) == CXCursor_ParmDecl) array_add(&parms, children[i]);
    }
    array_free(&children);
    return parms;
}

static void clang_param_names(Clang_Reader *r, CXCursor declarator, C_Type *t);

// Names the parameters of `f`, and of each function pointer (or pointer to
// one) its result is in turn, from the first `count` of `parms`, the
// ParmDecls of the declarator that writes them all: libclang visits a
// function's result before its parameters, so the innermost result's come
// first and f's own last, `int (*(*F)(int a))(int b)` giving b, then a. A
// parameter that is a function pointer itself is named from its own
// ParmDecl's children. When the count isn't theirs, none is named.
static void clang_name_functions(Clang_Reader *r, Array<CXCursor> parms, s64 count, C_Type *f) {
    s64 total = 0;
    for (C_Type *g = f; g; g = clang_function_within(g->result)) total += g->params.count;
    if (total != count) return;
    s64 end = count;
    for (C_Type *g = f; g; g = clang_function_within(g->result)) {
        s64 start = end - g->params.count;
        for (s64 k = 0; k < g->params.count; k++) {
            g->params[k].name = clang_spelling(r, parms[start + k]);
            clang_param_names(r, parms[start + k], g->params[k].type);
        }
        end = start;
    }
}

// A function pointer's parameter names, from the declarator that writes
// them, `t` its type (or the function's own, or an array of function
// pointers or a pointer to one, clang_function_within): a typedef's, a
// field's or a parameter's ParmDecl children, as `int (*cb)(int level,
// char *text)` and `int (*ops[2])(int a, int b)` have them, and those of
// the function pointers among its parameters and its result, at every
// level (clang_name_functions).
static void clang_param_names(Clang_Reader *r, CXCursor declarator, C_Type *t) {
    C_Type *f = clang_function_within(t);
    if (!f) return;
    Array<CXCursor> parms = clang_parm_decls(r, declarator);
    clang_name_functions(r, parms, parms.count, f);
    array_free(&parms);
}

// A macro's Bind_Decl (the first pass): a function-like or empty macro is
// skipped with its reason, any other is a candidate for the macro pass,
// not a constant until that pass gives it a value. A macro defined twice is
// the first's Bind_Decl, judged again by each later definition, so the
// last one, which the header leaves in force and the macro pass reads,
// decides what it is.
static void clang_macro_decl(Clang_Reader *r, CXCursor c) {
    String name = clang_spelling(r, c);
    s32 i = 0;
    if (s32 *known = table_get(&r->macros, name)) {
        i = *known;
    } else {
        i = clang_decl_new(r, DECL_MACRO, c, name);
        table_put(&r->macros, name, i);
        r->state[i].filled = true;
    }
    r->state[i].candidate = false;
    if (r->api->clang_Cursor_isMacroFunctionLike(c)) {
        r->out->decls[i].skip_reason = str("a function-like macro");
        return;
    }
    // The definition's tokens are its name and then its body.
    CXToken *tokens = nullptr;
    unsigned count = 0;
    r->api->clang_tokenize(r->tu, r->api->clang_getCursorExtent(c), &tokens, &count);
    r->api->clang_disposeTokens(r->tu, tokens, count);
    if (count <= 1) {
        r->out->decls[i].skip_reason = str("an empty macro");
        return;
    }
    r->out->decls[i].skip_reason = str("a macro that isn't a constant");
    r->state[i].candidate = true;
}

// A function or variable at `c`, one of its declarations in a bound file:
// the last met is the one its type is read from. One a system header
// declared first is the header's all the same (spec 10.10), where the
// header first declares it.
static void clang_redeclare(Clang_Reader *r, s32 i, CXCursor c) {
    r->state[i].last = c;
    Bind_Decl *d = &r->out->decls[i];
    if (!d->from_system) return;
    d->from_system = false;
    u32 line = 0;
    d->file = clang_text(r, r->api->clang_getFileName(clang_file(r, c, &line)));
    d->line = (s32)line;
}

// The first pass at a cursor of the translation unit, or a record's own
// record or enum: its Bind_Decl, and those of the records and enums
// declared inside it (C puts their names in the file's scope), after it, in
// order. A function's static or inline is taken from every declaration of
// it, its type from the last (clang_redeclare).
static void clang_declare(Clang_Reader *r, CXCursor c) {
    const Clang_Api *api = r->api;
    bool made = false;
    switch (api->clang_getCursorKind(c)) {
    case CXCursor_StructDecl:
    case CXCursor_UnionDecl: {
        clang_tag_decl(r, c);
        Array<CXCursor> children = clang_children(r, c);
        for (s64 i = 0; i < children.count; i++) {
            CXCursorKind kind = api->clang_getCursorKind(children[i]);
            if (kind == CXCursor_StructDecl || kind == CXCursor_UnionDecl || kind == CXCursor_EnumDecl) {
                clang_declare(r, children[i]);
            }
        }
        array_free(&children);
        break;
    }
    case CXCursor_EnumDecl:
        clang_tag_decl(r, c);
        break;
    case CXCursor_TypedefDecl:
        clang_plain_decl(r, c, DECL_TYPEDEF, &made);
        break;
    case CXCursor_FunctionDecl: {
        s32 i = clang_plain_decl(r, c, DECL_FUNCTION, &made);
        clang_redeclare(r, i, c);
        if (api->clang_Cursor_getStorageClass(c) == CX_SC_Static || api->clang_Cursor_isFunctionInlined(c)) {
            r->out->decls[i].is_static_or_inline = true;
        }
        break;
    }
    case CXCursor_VarDecl:
        clang_redeclare(r, clang_plain_decl(r, c, DECL_VARIABLE, &made), c);
        break;
    case CXCursor_MacroDefinition:
        clang_macro_decl(r, c);
        break;
    default:
        break;
    }
}

// The translation unit's order, the header's text with each #include'd
// file in its place, is the order the first pass makes the Bind_Decls in
// (spec 10.10 has the declarations so, macros among them). libclang
// gives the declarations in it, but every macro (and every other cursor of
// the preprocessing record) before them, so the two lists are merged by
// each cursor's place: the offsets of the #include directives that lead
// from the header to the cursor's file, then the cursor's own offset in
// that file, compared one after the other.

// The #include offsets leading to each file the translation unit includes
// (clang_getInclusions), by the file's CXFile.
struct Clang_Includes {
    Clang_Reader *r;
    Table<s32> by_file;        // a CXFile's address: its index in paths
    Array<Array<u32>> paths;   // from the header's own #include inwards
};

static void clang_include_add(CXFile file, CXSourceLocation *stack, unsigned depth, CXClientData data) {
    Clang_Includes *in = (Clang_Includes *)data;
    String key = pointer_key((const void *const *)&file);
    if (table_get(&in->by_file, key)) return;  // included again: where it was first
    // stack[0] is the #include of `file`, stack[depth - 1] the header's.
    Array<u32> path = {};
    for (unsigned k = depth; k > 0; k--) {
        CXFile in_file = nullptr;
        unsigned line = 0, column = 0, offset = 0;
        in->r->api->clang_getExpansionLocation(stack[k - 1], &in_file, &line, &column, &offset);
        array_add(&path, (u32)offset);
    }
    table_put(&in->by_file, string_copy(in->r->a, key), (s32)in->paths.count);
    array_add(&in->paths, path);
}

// A cursor's place, in a new array the caller frees.
static Array<u32> clang_place(Clang_Includes *in, CXCursor c) {
    CXFile file = nullptr;
    unsigned line = 0, column = 0, offset = 0;
    in->r->api->clang_getExpansionLocation(in->r->api->clang_getCursorLocation(c), &file, &line, &column, &offset);
    Array<u32> place = {};
    if (s32 *path = table_get(&in->by_file, pointer_key((const void *const *)&file))) {
        for (s64 i = 0; i < in->paths[*path].count; i++) array_add(&place, in->paths[*path][i]);
    }
    array_add(&place, (u32)offset);
    return place;
}

static bool clang_place_before(Array<u32> a, Array<u32> b) {
    for (s64 i = 0; i < a.count && i < b.count; i++) {
        if (a[i] != b[i]) return a[i] < b[i];
    }
    return a.count < b.count;
}

// The bound cursors of the translation unit's top level, the declarations
// and the macros' definitions, merged in its order (each list is in it
// already), into a new array the caller frees. The other cursors of the
// preprocessing record, a macro's expansion and an #include, which libclang
// gives among the macros, are neither: in the declarations' list they would
// break its order.
static Array<CXCursor> clang_top_level(Clang_Reader *r) {
    const Clang_Api *api = r->api;
    Array<CXCursor> all = clang_children(r, api->clang_getTranslationUnitCursor(r->tu));
    Array<CXCursor> lists[2] = {};  // the declarations, the macros
    for (s64 i = 0; i < all.count; i++) {
        CXCursorKind kind = api->clang_getCursorKind(all[i]);
        bool macro = kind == CXCursor_MacroDefinition;
        if ((!macro && !api->clang_isDeclaration(kind)) || !clang_bound(r, all[i])) continue;
        array_add(&lists[macro], all[i]);
    }
    Clang_Includes in = {};
    in.r = r;
    api->clang_getInclusions(r->tu, clang_include_add, &in);
    Array<CXCursor> merged = {};
    s64 next[2] = {0, 0};
    Array<u32> heads[2] = {};
    for (s32 k = 0; k < 2; k++) {
        if (lists[k].count) heads[k] = clang_place(&in, lists[k][0]);
    }
    while (next[0] < lists[0].count || next[1] < lists[1].count) {
        // The macro first only when it's before the declaration.
        s32 k = next[0] >= lists[0].count || (next[1] < lists[1].count && clang_place_before(heads[1], heads[0]));
        array_add(&merged, lists[k][next[k]]);
        next[k]++;
        array_free(&heads[k]);
        if (next[k] < lists[k].count) heads[k] = clang_place(&in, lists[k][next[k]]);
    }
    for (s64 i = 0; i < in.paths.count; i++) array_free(&in.paths[i]);
    array_free(&in.paths);
    table_free(&in.by_file);
    array_free(&lists[0]);
    array_free(&lists[1]);
    array_free(&all);
    return merged;
}

// The canonical type `t` is, its arrays' elements and its pointers'
// targets looked through: the record a field or a typedef of type `t`
// reaches, when it reaches one.
static CXType clang_record_held(Clang_Reader *r, CXType t) {
    CXType held = clang_canonical(r, t);
    for (;;) {
        if (held.kind == CXType_ConstantArray || held.kind == CXType_IncompleteArray) {
            held = clang_canonical(r, r->api->clang_getArrayElementType(held));
        } else if (held.kind == CXType_Pointer) {
            held = clang_canonical(r, r->api->clang_getPointeeType(held));
        } else {
            return held;
        }
    }
}

// The third pass for a struct or union: its size, alignment and fields
// (each with C's spelling of its type and its size) from its definition.
// One without a definition stays incomplete. An anonymous member is a
// field with no name whose type is its record; a record with no tag and no
// typedef that a named field holds (`struct { int x; } pos;`, or a pointer
// to it or an array of it) gets that field and its record as its parent.
static void clang_fill_record(Clang_Reader *r, s32 i) {
    const Clang_Api *api = r->api;
    CXCursor definition = api->clang_getCursorDefinition(r->state[i].cursor);
    if (api->clang_Cursor_isNull(definition)) return;
    CXType type = api->clang_getCursorType(definition);
    r->out->decls[i].size = api->clang_Type_getSizeOf(type);
    r->out->decls[i].align = api->clang_Type_getAlignOf(type);
    Array<CXCursor> fields = clang_fields(r, type);
    for (s64 k = 0; k < fields.count; k++) {
        CXCursor f = fields[k];
        CXType field_type = api->clang_getCursorType(f);
        // The record the field holds, itself, as an array's elements or as
        // a pointer's target.
        CXType held = clang_record_held(r, field_type);
        CXCursor record = api->clang_getTypeDeclaration(held);
        bool is_record = held.kind == CXType_Record;
        bool anonymous_member = is_record && api->clang_Cursor_isAnonymousRecordDecl(record);
        C_Field field = {};
        field.name = anonymous_member ? String{} : clang_spelling(r, f);
        field.type = clang_type(r, field_type, false);
        field.spelling = clang_reason_spelling(r, clang_text(r, api->clang_getTypeSpelling(field_type)));
        field.size = api->clang_Type_getSizeOf(field_type);
        field.align = api->clang_Type_getAlignOf(field_type);
        field.offset_bits = api->clang_Cursor_getOffsetOfField(f);
        field.bit_width = api->clang_Cursor_isBitField(f) ? api->clang_getFieldDeclBitWidth(f) : -1;
        clang_param_names(r, f, field.type);
        if (is_record && !anonymous_member && api->clang_Cursor_isAnonymous(record)) {
            s32 held_decl = clang_tag_decl(r, record);
            if (r->out->decls[held_decl].parent < 0) {
                r->out->decls[held_decl].parent = i;
                r->out->decls[held_decl].parent_field = field.name;
            }
        }
        array_add(&r->out->decls[i].fields, field);
    }
    array_free(&fields);
}

// The third pass for an enum: its integer type and its members, from its
// definition (or the declaration, for one declared with a fixed type and
// never defined).
static void clang_fill_enum(Clang_Reader *r, s32 i) {
    const Clang_Api *api = r->api;
    CXCursor c = api->clang_getCursorDefinition(r->state[i].cursor);
    if (api->clang_Cursor_isNull(c)) c = r->state[i].cursor;
    C_Type *integer = clang_type(r, clang_canonical(r, api->clang_getEnumDeclIntegerType(c)), false);
    r->out->decls[i].integer = integer;
    Array<CXCursor> children = clang_children(r, c);
    for (s64 k = 0; k < children.count; k++) {
        if (api->clang_getCursorKind(children[k]) != CXCursor_EnumConstantDecl) continue;
        C_Enum_Member m = {};
        m.name = clang_spelling(r, children[k]);
        m.value = api->clang_getEnumConstantDeclValue(children[k]);
        m.unsigned_value = api->clang_getEnumConstantDeclUnsignedValue(children[k]);
        array_add(&r->out->decls[i].members, m);
    }
    array_free(&children);
}

// The third pass for a bound typedef: what it names, as a pointer's target
// is (a typedef is a name, which needs no system header's record whole: its
// uses do, clang_type), and, for a function or a pointer to one, its
// parameters' names (clang_param_names), none when it doesn't name them
// all. A record
// with no tag that it names only through a pointer or an array, which no
// typedef names itself (`typedef struct { ... } *PFOO;`, which clang calls
// anonymous), gets the typedef as its parent, with no field.
static void clang_fill_typedef(Clang_Reader *r, s32 i) {
    const Clang_Api *api = r->api;
    CXCursor c = r->state[i].cursor;
    CXType under = api->clang_getTypedefDeclUnderlyingType(c);
    C_Type *type = clang_type(r, under, true);
    r->out->decls[i].type = type;
    CXType held = clang_record_held(r, under);
    CXCursor record = api->clang_getTypeDeclaration(held);
    if (held.kind == CXType_Record && api->clang_Cursor_isAnonymous(record)) {
        s32 held_decl = clang_tag_decl(r, record);
        if (r->out->decls[held_decl].parent < 0) r->out->decls[held_decl].parent = i;
    }
    clang_param_names(r, c, type);
}

// The third pass for a function: its type, its parameters' names (and
// those of the function pointers they are, and of the one it returns),
// from its definition when the header has one, else its last declaration,
// whether it's of C's calling convention, the platform's, the name the
// library exports it by, and its result's spelling and size.
static void clang_fill_function(Clang_Reader *r, s32 i) {
    const Clang_Api *api = r->api;
    CXCursor c = api->clang_getCursorDefinition(r->state[i].cursor);
    if (api->clang_Cursor_isNull(c)) c = r->state[i].last;
    CXType type = api->clang_getCursorType(c);
    C_Type *f = clang_function_type(r, type);
    Bind_Decl *d = &r->out->decls[i];
    d->type = f;
    d->c_calling_convention = api->clang_getFunctionTypeCallingConv(type) == CXCallingConv_C;
    // Its symbol, as clang names it for the linker: its C name, an asm
    // label's name (without the \1 that marks one, which says the name is
    // the label's as it is), the label #pragma redefine_extname gives it
    // (an implicit one, which the parse visits), or an overloadable
    // function's mangled name, which C has no way to write. (A calling
    // convention's decorations, __vectorcall's on Windows, are another
    // convention's, refused anyway.) On macOS a C name's symbol, and a
    // mangled one's, has a '_' before it, which rig adds to a #foreign
    // symbol too, so it's left out here; a label is the whole symbol, so
    // one without the '_', or that is only that, can't be a #foreign one.
    String mangling = clang_text(r, api->clang_Cursor_getMangling(c));
    if (mangling.count && mangling.data[0] == '\1') mangling = string_slice(mangling, 1, mangling.count - 1);
    bool labelled = clang_has_child(r, c, CXCursor_AsmLabelAttr);
    if (r->out->symbol_prefix && mangling.count) {
        if (mangling.count > 1 && mangling.data[0] == '_') {
            mangling = string_slice(mangling, 1, mangling.count - 1);
        } else if (labelled) {
            d->label_unprefixed = true;
            mangling = {};
        }
    }
    if (labelled) d->symbol = mangling;
    else d->mangled = mangling.count && !string_eq(mangling, d->c_name);
    CXType result = api->clang_getResultType(type);
    d->result_spelling = clang_reason_spelling(r, clang_text(r, api->clang_getTypeSpelling(result)));
    d->result_size = api->clang_Type_getSizeOf(result);
    int named = api->clang_Cursor_getNumArguments(c);
    for (s64 k = 0; k < f->params.count; k++) {
        String name = {};
        if (k < named) {
            CXCursor parameter = api->clang_Cursor_getArgument(c, (unsigned)k);
            name = clang_spelling(r, parameter);
            clang_param_names(r, parameter, f->params[k].type);
        }
        f->params[k].name = name;
    }
    // The ParmDecls of the function pointer it returns come before its own
    // (clang_name_functions).
    if (C_Type *result = clang_function_within(f->result)) {
        Array<CXCursor> parms = clang_parm_decls(r, c);
        if (parms.count >= f->params.count) clang_name_functions(r, parms, parms.count - f->params.count, result);
        array_free(&parms);
    }
}

static void clang_fill(Clang_Reader *r, s32 i) {
    switch (r->out->decls[i].kind) {
    case DECL_STRUCT:
    case DECL_UNION:
        clang_fill_record(r, i);
        break;
    case DECL_ENUM:
        clang_fill_enum(r, i);
        break;
    case DECL_TYPEDEF:
        clang_fill_typedef(r, i);
        break;
    case DECL_FUNCTION:
        clang_fill_function(r, i);
        break;
    case DECL_VARIABLE: {
        C_Type *type = clang_type(r, r->api->clang_getCursorType(r->state[i].last), false);
        r->out->decls[i].type = type;
        break;
    }
    case DECL_MACRO:
        break;
    }
}

// ---------------------------------------------------------------------------
// The macro pass

// The last of a cursor's children that is an expression, in *out: a
// variable's initializer (its __typeof__'s expression comes before it).
static bool clang_last_expression(Clang_Reader *r, CXCursor c, CXCursor *out) {
    Array<CXCursor> children = clang_children(r, c);
    bool found = false;
    for (s64 i = 0; i < children.count; i++) {
        if (r->api->clang_isExpression(r->api->clang_getCursorKind(children[i]))) {
            *out = children[i];
            found = true;
        }
    }
    array_free(&children);
    return found;
}

// The cursor's only child that is an expression, in *out; false when it
// has none or several.
static bool clang_only_expression(Clang_Reader *r, CXCursor c, CXCursor *out) {
    Array<CXCursor> children = clang_children(r, c);
    s64 count = 0;
    for (s64 i = 0; i < children.count; i++) {
        if (r->api->clang_isExpression(r->api->clang_getCursorKind(children[i]))) {
            *out = children[i];
            count++;
        }
    }
    array_free(&children);
    return count == 1;
}

// The number clang evaluates the variable or expression at `c` to, into
// *v, by its type: an integer type's (_Bool and enums among them) as signed
// or unsigned, as clang says it is; a float's or a double's as a double,
// with which it was. False for any other type, a pointer's or long double's
// among them, and when clang can't evaluate it.
static bool clang_number(Clang_Reader *r, CXCursor c, C_Value *v) {
    const Clang_Api *api = r->api;
    CXTypeKind kind = clang_canonical(r, api->clang_getCursorType(c)).kind;
    bool integer = clang_is_integer(kind), floating = kind == CXType_Float || kind == CXType_Double;
    if (!integer && !floating) return false;
    CXEvalResult result = api->clang_Cursor_Evaluate(c);
    if (!result) return false;
    CXEvalResultKind evaluated = api->clang_EvalResult_getKind(result);
    bool ok = (integer && evaluated == CXEval_Int) || (floating && evaluated == CXEval_Float);
    if (ok && integer && api->clang_EvalResult_isUnsignedInt(result)) {
        v->kind = VALUE_UNSIGNED;
        v->u = api->clang_EvalResult_getAsUnsigned(result);
    } else if (ok && integer) {
        v->kind = VALUE_INT;
        v->i = api->clang_EvalResult_getAsLongLong(result);
    } else if (ok) {
        v->kind = kind == CXType_Float ? VALUE_FLOAT32 : VALUE_FLOAT64;
        v->f = api->clang_EvalResult_getAsDouble(result);
    }
    api->clang_EvalResult_dispose(result);
    return ok;
}

// The Bind_Decl a type of the macro pass's translation unit names, through
// any `struct`: a typedef or a record of the header's own, found by its
// USR; -1 for any other (a system header's, or one with no declaration).
static s32 clang_usr_decl(Clang_Reader *r, CXType t) {
    while (t.kind == CXType_Elaborated) t = r->api->clang_Type_getNamedType(t);
    if (t.kind != CXType_Typedef && t.kind != CXType_Record) return -1;
    String usr = clang_text(r, r->api->clang_getCursorUSR(r->api->clang_getTypeDeclaration(t)));
    s32 *i = table_get(&r->by_usr, usr);
    return i ? *i : -1;
}

// A compound literal's initializer list, `list`, of type `type` (as
// written: a typedef's name, a field's type), into *out as a VALUE_LITERAL
// (spec 10.10). True only when it's what Rig's constant T.{V1, V2, ...}
// can hold: a struct of the header's (not a union, nor a system header's,
// whatever typedef names it), with no bit-field, which Rig's struct has
// none of (C stores 1 of a 9 in 3 bits), or an array; each initializer, in
// order, a number clang evaluates for an integer's or a float's field or
// element, or a {...} of its own for a struct's or an array's, with no
// designator (.x = 1, which libclang shows as a reference to the field) and
// no brace left out, which would give a value to the wrong field; an
// array's every element, none left for C to make zero. A field
// that is a pointer, a _Bool or an enum takes none: Rig writes those
// otherwise than as C's numbers. Each number is C's value for its field,
// since what the list holds is the initializer converted to the field's
// type, as C converts it: -1 for an unsigned char is 255.
static bool clang_literal(Clang_Reader *r, CXCursor list, CXType type, C_Value *out) {
    const Clang_Api *api = r->api;
    *out = {};
    out->kind = VALUE_LITERAL;
    out->type_decl = -1;
    CXType c = clang_canonical(r, type);
    // The type each initializer is for: a struct's fields' types; an
    // array's element type, `count` of them.
    Array<CXType> slots = {};
    CXType element = {};
    s64 count = 0;
    if (c.kind == CXType_Record) {
        CXCursor record = api->clang_getTypeDeclaration(c);
        if (api->clang_getCursorKind(record) != CXCursor_StructDecl) return false;
        // The struct the header declares, whatever typedef names it: one
        // of a system header's isn't among its declarations.
        s32 held = clang_usr_decl(r, c);
        if (held < 0 || r->out->decls[held].from_system) return false;
        out->type_decl = clang_usr_decl(r, type);
        if (out->type_decl < 0) return false;
        Array<CXCursor> fields = clang_fields(r, c);
        bool bit_field = false;
        for (s64 i = 0; i < fields.count; i++) {
            bit_field = bit_field || api->clang_Cursor_isBitField(fields[i]);
            array_add(&slots, api->clang_getCursorType(fields[i]));
        }
        array_free(&fields);
        if (bit_field) {
            array_free(&slots);
            return false;
        }
        count = slots.count;
    } else if (c.kind == CXType_ConstantArray) {
        element = api->clang_getArrayElementType(type.kind == CXType_ConstantArray ? type : c);
        count = api->clang_getArraySize(c);
    } else {
        return false;
    }
    Array<CXCursor> children = clang_children(r, list);
    bool ok = true;
    s64 k = 0;
    for (s64 i = 0; ok && i < children.count; i++) {
        CXCursor e = children[i];
        CXCursorKind kind = api->clang_getCursorKind(e);
        if (!api->clang_isExpression(kind)) continue;
        if (k >= count || clang_has_child(r, e, CXCursor_MemberRef)) {
            ok = false;
            break;
        }
        CXType slot = c.kind == CXType_Record ? slots[k] : element;
        CXType slot_type = clang_canonical(r, slot);
        C_Value v = {};
        if (slot_type.kind == CXType_Record || slot_type.kind == CXType_ConstantArray) {
            ok = kind == CXCursor_InitListExpr && clang_literal(r, e, slot, &v);
        } else if (slot_type.kind == CXType_Float || slot_type.kind == CXType_Double) {
            ok = kind != CXCursor_InitListExpr && clang_number(r, e, &v);
        } else if (clang_is_integer(slot_type.kind) && slot_type.kind != CXType_Bool && slot_type.kind != CXType_Enum) {
            ok = kind != CXCursor_InitListExpr && clang_number(r, e, &v);
        } else {
            ok = false;  // a pointer's, a bool's or an enum's, which Rig's constants don't write as C's numbers
        }
        if (ok) array_add(&out->elements, v);
        k++;
    }
    // An array given fewer elements than it has: C fills the rest with
    // zeros, but Rig's array literal gives every one. (A struct's fields
    // left out are zero in Rig's literal too.)
    if (c.kind == CXType_ConstantArray && k < count) ok = false;
    array_free(&children);
    array_free(&slots);
    return ok;
}

// The compound literal a macro pass's variable is initialized with,
// (Color){ 1, 2, 3, 4 }, in *literal: its initializer, or what's inside
// its parentheses and implicit conversions.
static bool clang_compound_literal(Clang_Reader *r, CXCursor var, CXCursor *literal) {
    CXCursor e = {};
    if (!clang_last_expression(r, var, &e)) return false;
    for (;;) {
        CXCursorKind kind = r->api->clang_getCursorKind(e);
        if (kind == CXCursor_CompoundLiteralExpr) {
            *literal = e;
            return true;
        }
        if (kind != CXCursor_ParenExpr && kind != CXCursor_UnexposedExpr) return false;
        if (!clang_only_expression(r, e, &e)) return false;
    }
}

// The value of macro `i` from its variable in the macro pass, `var`, by
// the variable's type, which is the macro's (spec 10.10): a number; a
// string, its bytes as they are; a compound literal of a struct; else its
// reason, the macro not a constant.
static void clang_macro_value(Clang_Reader *r, s32 i, CXCursor var) {
    const Clang_Api *api = r->api;
    CXType type = api->clang_getCursorType(var);
    CXType c = clang_canonical(r, type);
    C_Value v = {};
    v.type_decl = -1;
    String reason = str("a macro that isn't a constant");
    CXCursor literal = {}, list = {};
    switch (c.kind) {
    case CXType_ConstantArray: {
        // A string literal's array: its bytes but the terminating zero,
        // which are all its array holds unless one of them is a zero too
        // (getAsStr's text ends at the first). A wide string's are not
        // bytes. (An array's compound literal, (int[]){ 1, 2 }, never gets
        // here: C initializes no array with one, an error on its line.)
        CXEvalResult result = api->clang_Cursor_Evaluate(var);
        if (result && api->clang_EvalResult_getKind(result) == CXEval_StrLiteral) {
            const char *text = api->clang_EvalResult_getAsStr(result);
            s64 length = (s64)strlen(text);
            CXType element = clang_canonical(r, api->clang_getArrayElementType(c));
            if (api->clang_Type_getSizeOf(element) == 1 && length + 1 == api->clang_getArraySize(c)) {
                v.kind = VALUE_STRING;
                v.s = string_copy(r->a, str(text));
                reason = {};
            } else {
                reason = str("a string Rig's literals can't write");
            }
        }
        if (result) api->clang_EvalResult_dispose(result);
        break;
    }
    case CXType_Record:
        if (clang_compound_literal(r, var, &literal)) {
            reason = str("a compound literal Rig's constants can't hold");
            if (clang_only_expression(r, literal, &list) &&
                api->clang_getCursorKind(list) == CXCursor_InitListExpr &&
                clang_literal(r, list, api->clang_getCursorType(literal), &v)) {
                reason = {};
            }
        }
        break;
    case CXType_Int128:
    case CXType_UInt128:
    case CXType_LongDouble:
    case CXType_Float128:
    case CXType_Half:
    case CXType_Float16:
    case CXType_BFloat16:
    case CXType_Ibm128:
    case CXType_Complex:
        reason = string_printf(r->a, "'" STR_FMT "', which Rig has no type for",
                               STR_ARG(clang_text(r, api->clang_getTypeSpelling(api->clang_getUnqualifiedType(c)))));
        break;
    default:
        if (clang_number(r, var, &v)) reason = {};
        break;
    }
    r->out->decls[i].skip_reason = reason;
    if (!reason.count) r->out->decls[i].value = v;
}

// The macro pass (spec 10.10): each candidate macro M declared, in a
// translation unit of its own that includes the header (-include, by its
// absolute path, so nothing is searched for it), as `static const
// __typeof__(M) __rig_macro_M = M;`, on a line of its own, and evaluated by
// clang. A macro that isn't an expression (a type's name, a function's, a
// statement) makes an error on its line, and keeps its reason; the others
// still compile, with no limit on the errors before clang stops
// (-ferror-limit=0). `args` are the header's own, so the macros mean what
// they meant there, and then -w: no warning of these lines (each variable
// is unused) becomes an error, though the user's -Werror asks for it; and
// -Wno-fatal-errors: no error is fatal, though the user's -Wfatal-errors
// asks for it, since after a fatal error clang goes on but reports no
// other, and a later line that doesn't compile would look as if it did
// (`#define COMMA 1, 2` would be 1).
// Before the lines, each predefined macro whose value is where or when it
// is expanded, never the header's (the pass's file name and lines, the
// day), and each builtin function of the same meaning, is made a name
// nothing declares, so a macro that uses one, itself or through another, is
// an error on its line: it would be a wrong constant, and __DATE__ would
// make the bindings' bytes depend on the day they're made.
static const char *const clang_place_macros[] = {
    "__FILE__", "__FILE_NAME__", "__BASE_FILE__", "__LINE__", "__DATE__", "__TIME__", "__TIMESTAMP__",
    "__COUNTER__", "__INCLUDE_LEVEL__",
    "__builtin_LINE", "__builtin_COLUMN", "__builtin_FILE", "__builtin_FILE_NAME", "__builtin_FUNCTION"};

// A candidate's line in one translation unit of the macro pass.
struct Clang_Macro_Line {
    bool failed;    // an error where a macro expands on it
    bool declared;  // its variable is among the translation unit's declarations
    CXCursor var;
};

// One translation unit of the macro pass, for `macros`, candidates in
// order, each on a line of its own after the lines of clang_place_macros. A
// candidate whose line has its variable and no error gets its value. One
// whose line doesn't keeps its reason when that is its own doing: its line
// has its variable, so clang read the line as a declaration of its own and
// its errors are its tokens', or the candidate before it compiled, or there
// is none. Any other, whose line has no variable after a line that failed,
// may have been swallowed by that line: clang recovers from an error by
// skipping to the bracket that closes the one left open, so `#define LP (`
// makes the lines after it the contents of its parentheses. It's put in
// *retry, for another translation unit without the lines that failed. The
// first candidate that doesn't compile is always its own doing, so *retry
// is shorter than `macros`. When nothing of the translation unit can be
// trusted, clang couldn't make it or it has a fatal error, after which
// clang reports no other (an #error of the header's that only this
// translation unit meets), every candidate keeps its reason, and none is
// retried.
static void clang_macro_run(Clang_Reader *r, CXIndex index, Array<const char *> args, Array<s32> macros,
                            Array<s32> *retry) {
    const Clang_Api *api = r->api;
    Array<u8> text = {};
    u32 first_line = 1;  // the first candidate's
    for (const char *macro : clang_place_macros) {
        String line = string_printf(r->a, "#define %s __rig_not_a_constant\n", macro);
        for (s64 b = 0; b < line.count; b++) array_add(&text, line.data[b]);
        first_line++;
    }
    Array<Clang_Macro_Line> lines = {};
    for (s64 k = 0; k < macros.count; k++) {
        String name = r->out->decls[macros[k]].c_name;
        String line = string_printf(r->a, "static const __typeof__(" STR_FMT ") __rig_macro_" STR_FMT " = " STR_FMT
                                    ";\n", STR_ARG(name), STR_ARG(name), STR_ARG(name));
        for (s64 b = 0; b < line.count; b++) array_add(&text, line.data[b]);
        array_add(&lines, Clang_Macro_Line{});
    }
    const char *name = "__rig_bindings_macros.c";
    CXUnsavedFile file = {name, (const char *)text.data, (unsigned long)text.count};
    CXTranslationUnit tu = nullptr;
    CXErrorCode code = api->clang_parseTranslationUnit2(index, name, args.data, (int)args.count, &file, 1,
                                                        CXTranslationUnit_SkipFunctionBodies, &tu);
    if (code != CXError_Success) {
        array_free(&lines);
        array_free(&text);
        return;
    }
    // The lines with an error where a macro expands there: an error inside
    // the macro's body is in the header, where it's spelled, but expanded
    // on the macro's own line (a macro naming a type makes `= int;`, the
    // error at the int; `#define COMMA 1, 2` makes a declaration of a `2`).
    bool fatal = false;
    CXFile main_file = api->clang_getFile(tu, name);
    unsigned diagnostics = api->clang_getNumDiagnostics(tu);
    for (unsigned k = 0; k < diagnostics; k++) {
        CXDiagnostic d = api->clang_getDiagnostic(tu, k);
        CXDiagnosticSeverity severity = api->clang_getDiagnosticSeverity(d);
        CXFile in = nullptr;
        unsigned line = 0, column = 0, offset = 0;
        api->clang_getExpansionLocation(api->clang_getDiagnosticLocation(d), &in, &line, &column, &offset);
        fatal = fatal || severity == CXDiagnostic_Fatal;
        if (severity >= CXDiagnostic_Error && api->clang_File_isEqual(in, main_file) && line >= first_line &&
            line - first_line < (unsigned)lines.count) {
            lines[line - first_line].failed = true;
        }
        api->clang_disposeDiagnostic(d);
    }
    // Each candidate's variable, on its own line: one a macro's body names
    // on another line isn't its.
    Array<CXCursor> children = clang_children(r, api->clang_getTranslationUnitCursor(tu));
    String prefix = str("__rig_macro_");
    for (s64 k = 0; k < children.count; k++) {
        CXCursor c = children[k];
        if (api->clang_getCursorKind(c) != CXCursor_VarDecl) continue;
        if (!api->clang_Location_isFromMainFile(api->clang_getCursorLocation(c))) continue;
        u32 line = 0;
        clang_file(r, c, &line);
        String var = clang_spelling(r, c);
        if (var.count <= prefix.count || !string_eq(string_slice(var, 0, prefix.count), prefix)) continue;
        s32 *i = table_get(&r->macros, string_slice(var, prefix.count, var.count - prefix.count));
        if (!i || line < first_line || line - first_line >= (u32)lines.count || macros[line - first_line] != *i) {
            continue;
        }
        lines[line - first_line].declared = true;
        lines[line - first_line].var = c;
    }
    bool before_compiled = true;
    for (s64 k = 0; k < lines.count && !fatal; k++) {
        bool compiled = lines[k].declared && !lines[k].failed;
        if (compiled) clang_macro_value(r, macros[k], lines[k].var);
        else if (!lines[k].declared && !before_compiled) array_add(retry, macros[k]);
        before_compiled = compiled;
    }
    array_free(&children);
    array_free(&lines);
    array_free(&text);
    api->clang_disposeTranslationUnit(tu);
}

// The macro pass over every candidate, a translation unit for them, then
// one for those to retry, and so on until none is left.
static void clang_macro_pass(Clang_Reader *r, CXIndex index, String header, Array<const char *> args) {
    Array<s32> macros = {};
    for (s32 i = 0; i < (s32)r->state.count; i++) {
        if (r->state[i].candidate) array_add(&macros, i);
    }
    Array<const char *> pass_args = {};
    for (s64 k = 0; k < args.count; k++) array_add(&pass_args, args[k]);
    array_add(&pass_args, "-w");
    array_add(&pass_args, "-Wno-fatal-errors");
    array_add(&pass_args, "-ferror-limit=0");
    array_add(&pass_args, "-include");
    array_add(&pass_args, string_cstr(r->a, path_absolute(r->a, os_current_directory(r->a), header, HOST_IS_WINDOWS)));
    while (macros.count) {
        Array<s32> retry = {};
        clang_macro_run(r, index, pass_args, macros, &retry);
        array_free(&macros);
        macros = retry;
    }
    array_free(&pass_args);
}

bool bindings_read_header(Arena *a, const Clang_Api *api, String header, Array<String> args, String resource_dir,
                          Bindings *out, String *clang_errors, String *error) {
    *out = {};
    *clang_errors = {};
    *error = {};
    out->header_name = string_copy(a, path_last_name(header, HOST_IS_WINDOWS));
    // Spec 10.10: C, clang's own headers from beside rig, then the user's.
    Array<const char *> clang_args = {};
    array_add(&clang_args, "-x");
    array_add(&clang_args, "c");
    array_add(&clang_args, "-resource-dir");
    array_add(&clang_args, string_cstr(a, resource_dir));
    for (s64 i = 0; i < args.count; i++) array_add(&clang_args, string_cstr(a, args[i]));
    CXIndex index = api->clang_createIndex(0, 0);
    CXTranslationUnit tu = nullptr;
    CXErrorCode code = api->clang_parseTranslationUnit2(
        index, string_cstr(a, header), clang_args.data, (int)clang_args.count, nullptr, 0,
        CXTranslationUnit_DetailedPreprocessingRecord | CXTranslationUnit_SkipFunctionBodies |
            CXTranslationUnit_VisitImplicitAttributes,
        &tu);
    if (code != CXError_Success) {
        // No translation unit, so no diagnostics to say why: a crash, or a
        // command line clang refused before reading anything, which only
        // the user's words can make it (a second input, a -o without its
        // file). A word clang doesn't know is a diagnostic, below.
        *error = code == CXError_Crashed ? string_printf(a, "clang crashed reading " STR_FMT, STR_ARG(header))
                                         : string_printf(a,
                                                         "clang couldn't read " STR_FMT
                                                         " with the arguments after --; no bindings were written",
                                                         STR_ARG(header));
        array_free(&clang_args);
        api->clang_disposeIndex(index);
        return false;
    }
    // The target clang read the header for, the host's unless --target
    // named another, says how its C passes records: arm64's (arm64 or
    // aarch64) by its own rules on every system; every other Windows target's
    // normalised triple has -windows (x86_64-pc-windows-msvc, MinGW's
    // x86_64-w64-windows-gnu and Cygwin's x86_64-pc-windows-cygnus), and
    // UEFI's has -uefi, whose C passes them as Windows' does; every other
    // x86-64 target, Linux's among them, passes them as System V does. And
    // whether its C symbols start with a '_', as Apple's do. Known even when
    // the header has errors, which mean otherwise for each system.
    CXTargetInfo target = api->clang_getTranslationUnitTargetInfo(tu);
    CXString triple = api->clang_TargetInfo_getTriple(target);
    const char *triple_text = api->clang_getCString(triple);
    out->aapcs64 = triple_text && (!strncmp(triple_text, "arm64", 5) || !strncmp(triple_text, "aarch64", 7));
    out->system_v =
        !out->aapcs64 && !(triple_text && (strstr(triple_text, "-windows") || strstr(triple_text, "-uefi")));
    out->symbol_prefix = triple_text && strstr(triple_text, "-apple-");
    api->clang_disposeString(triple);
    api->clang_TargetInfo_dispose(target);
    // Spec 10.10: clang's errors, as it prints them; its warnings aren't.
    unsigned diagnostics = api->clang_getNumDiagnostics(tu);
    for (unsigned i = 0; i < diagnostics; i++) {
        CXDiagnostic d = api->clang_getDiagnostic(tu, i);
        if (api->clang_getDiagnosticSeverity(d) >= CXDiagnostic_Error) {
            CXString line = api->clang_formatDiagnostic(d, api->clang_defaultDiagnosticDisplayOptions());
            *clang_errors = string_printf(a, STR_FMT "%s\n", STR_ARG(*clang_errors), api->clang_getCString(line));
            api->clang_disposeString(line);
        }
        api->clang_disposeDiagnostic(d);
    }
    if (clang_errors->count) {
        *error = string_printf(a, "clang couldn't read " STR_FMT " (above); no bindings were written", STR_ARG(header));
        array_free(&clang_args);
        api->clang_disposeTranslationUnit(tu);
        api->clang_disposeIndex(index);
        return false;
    }
    Clang_Reader r = {};
    r.a = a;
    r.api = api;
    r.tu = tu;
    r.out = out;
    // The first pass: the bound declarations and macros, in source order.
    Array<CXCursor> top = clang_top_level(&r);
    for (s64 i = 0; i < top.count; i++) clang_declare(&r, top[i]);
    array_free(&top);
    // The second: the macros' values. Before the third, so the literals'
    // types are the header's own, which the first pass made.
    clang_macro_pass(&r, index, header, clang_args);
    // The third: every declaration's contents, those of the declarations
    // it makes on the way included, until every one is read: a system
    // header's record is read once something needs it whole, which may come
    // after the sweep passed it.
    for (bool more = true; more;) {
        more = false;
        for (s32 i = 0; i < (s32)out->decls.count; i++) {
            Bind_Decl *d = &out->decls[i];
            bool record = d->kind == DECL_STRUCT || d->kind == DECL_UNION;
            if (r.state[i].filled || (record && d->from_system && !r.state[i].needed)) continue;
            r.state[i].filled = true;
            clang_fill(&r, i);
            more = true;
        }
    }
    array_free(&r.state);
    table_free(&r.by_decl);
    table_free(&r.by_usr);
    table_free(&r.macros);
    array_free(&clang_args);
    api->clang_disposeTranslationUnit(tu);
    api->clang_disposeIndex(index);
    return true;
}
