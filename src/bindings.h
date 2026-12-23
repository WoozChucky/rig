// bindings.h: rig bindings (spec 10.10), the C bindings generator: a C
// header's declarations written as Rig, read through libclang, clang's C
// API. libclang is loaded at run time from beside rig, never linked: rig
// has no import of it, so every other command works on a machine without
// it, and only command_bindings loads it (bindings_clang.cpp).
//
// bindings.cpp holds the command, the options file, read and applied to
// the model, and the translation of the C model to Rig: names, skips and
// the file's text; bindings_check.cpp, the check of that text as Rig, of
// the options file's types against their C types' sizes, and of its
// layouts against clang's, before it is written; bindings_clang.cpp,
// libclang's table of functions and its loading, and the reading of a
// header into the C model below (bindings_read_header): the header's
// declarations as plain structs, which the rest of the command reads
// without libclang.

#pragma once

#include "base.h"

// libclang's C API, for its functions' and types' declarations alone: the
// table below takes each function's type from its declaration
// (decltype(&clang_xxx)), which references nothing, so nothing of libclang
// is linked or imported. Without CINDEX_NO_EXPORTS, clang-c/Platform.h
// would declare them __declspec(dllimport) on Windows; with it, they are
// plain declarations on both hosts, and a direct call made by mistake fails
// to link, since no libclang is on the link line.
#define CINDEX_NO_EXPORTS
#include <clang-c/Index.h>
// LLVM_VERSION_MAJOR and LLVM_VERSION_MINOR, the pinned LLVM's (get_llvm
// keeps the header), for libclang's file name.
#include <llvm/Config/llvm-config.h>

// A macro's value as a string literal: BINDINGS_STRINGIZE(LLVM_VERSION_MAJOR)
// is "23". Two levels, so the argument is expanded before # makes it a
// string (one level would give "LLVM_VERSION_MAJOR").
#define BINDINGS_STRINGIZE_TEXT(x) #x
#define BINDINGS_STRINGIZE(x) BINDINGS_STRINGIZE_TEXT(x)

// libclang's file beside rig, as build.bat and build.sh copy it there and
// the release archives carry it: libclang.dll on Windows; on Linux its
// SONAME, libclang.so.MAJOR.MINOR (libclang.so.23.1), the name the library
// gives itself (the pinned release's file is libclang.so.23.1.5, with
// libclang.so.23.1 a link to it). Made from the pinned LLVM's version, so
// changing the version moves it. The runner's no_libclang_test names it
// too. On macOS it's libclang.dylib, the one file LLVM's macOS release has.
#ifdef _WIN32
#define LIBCLANG_FILE "libclang.dll"
#elif defined(__APPLE__)
#define LIBCLANG_FILE "libclang.dylib"
#else
#define LIBCLANG_FILE \
    "libclang.so." BINDINGS_STRINGIZE(LLVM_VERSION_MAJOR) "." BINDINGS_STRINGIZE(LLVM_VERSION_MINOR)
#endif

// rig bindings HEADER.h -o OUT.rig --library NAME [--options FILE] [--
// CLANG_ARGS...] (spec 10.10), from main.cpp, `words` being the words
// after "bindings". Returns the exit status: 2 with the usage for a
// malformed command line (bindings_parse_command); 1 with `rig: error: `
// and the reason on stderr for any other failure, nothing written; 0 when
// the bindings are written. In order, before libclang is loaded: the output
// must end in .rig, so the header is never written over; --library's name
// must be an ASCII identifier (spec 2.5) that Rig doesn't keep for itself
// (a keyword, one of Rig's own types, another predeclared name, size_of,
// type_info, or one of Preload's public names, preload_public_names, which
// the command reads once), and not libc, the C library's, main, nor one
// starting with __rig_; then the header must be readable, and the options
// file is read and its lines checked (bindings_read_options); and only
// then is libclang loaded (clang_api_load), the last of the checks before
// the header is parsed. Then the header is read into the C model
// (bindings_read_header), the options file applied to the model
// (bindings_apply_options), the model named (bindings_name) and its text
// made (bindings_text), which is checked as Rig, with its structs' layouts
// against clang's (bindings_check), then written beside OUT, as
// OUT.tmp-PID, and renamed over it (os_replace_file), so OUT is never left
// half written, nor written with a layout that isn't C's; on success
// nothing is printed.
int command_bindings(Arena *a, Array<String> words, void (*print_usage)());

// rig bindings' command line, parsed (bindings_parse_command).
struct Bindings_Command {
    String header, output, library, options;  // options empty when not given
    Array<String> clang_args;                 // after the first --, in the arena
};

// The words after "bindings" into *command, in any order: one header, -o
// OUT, --library NAME, an optional --options FILE, and every word after the
// first -- for clang, verbatim and in order, a second -- or a -o among
// them. The word after -o, --library or --options is its value whatever it
// is, as rig build's -o takes its name. False for a malformed line, which
// the caller answers with the usage and status 2: no header or two, -o or
// --library missing, any of the three given twice, without a value or with
// an empty one, or a word starting with '-' before -- that is none of them.
// *command's strings are the words' own; clang_args is an array of the
// arena's, never grown or freed.
bool bindings_parse_command(Arena *a, Array<String> words, Bindings_Command *command);

// Preload's public top-level names (ast_public_names), sorted, as the
// loader finds Preload from this rig (module_places): what every program
// sees, so neither --library's name nor a binding's may be one of them. The
// loader reads Preload behind an empty main file of no project. Empty when
// there's no Preload to read. The list and its names are in the arena.
Array<String> preload_public_names(Arena *a);

// libclang's functions, loaded at run time (never linked): CLANG_FUNCTIONS(X)
// lists every one rig bindings calls, X(name) each, and the table holds a
// pointer of each one's own type per name, filled by clang_api_load. A
// function used anywhere is added here; clang_api_load then requires it of
// the file it loads, so a libclang without it is refused before anything is
// read. clang_getClangVersion is first, so a file that isn't libclang at all
// is said to lack it.
#define CLANG_FUNCTIONS(X)                                                                            \
    X(clang_getClangVersion) X(clang_getCString) X(clang_disposeString) X(clang_createIndex)          \
    X(clang_disposeIndex) X(clang_parseTranslationUnit2) X(clang_disposeTranslationUnit)              \
    X(clang_getTranslationUnitCursor) X(clang_visitChildren) X(clang_getCursorKind)                   \
    X(clang_getCursorSpelling) X(clang_getCursorType) X(clang_getCursorLocation)                      \
    X(clang_getCursorExtent) X(clang_getCursorUSR) X(clang_getCanonicalCursor)                        \
    X(clang_getCursorDefinition) X(clang_Cursor_isNull) X(clang_isExpression) X(clang_isDeclaration)  \
    X(clang_getExpansionLocation) X(clang_getFileName) X(clang_getFile) X(clang_File_isEqual)         \
    X(clang_getLocationForOffset) X(clang_Location_isInSystemHeader) X(clang_Location_isFromMainFile) \
    X(clang_getNumDiagnostics) X(clang_getDiagnostic) X(clang_disposeDiagnostic)                      \
    X(clang_getDiagnosticSeverity) X(clang_getDiagnosticLocation) X(clang_formatDiagnostic)           \
    X(clang_defaultDiagnosticDisplayOptions) X(clang_getCanonicalType) X(clang_getTypeSpelling)       \
    X(clang_getTypeDeclaration) X(clang_getTypedefDeclUnderlyingType) X(clang_Type_getNamedType)      \
    X(clang_getPointeeType) X(clang_getArrayElementType) X(clang_getArraySize) X(clang_Type_getSizeOf) \
    X(clang_Type_getAlignOf) X(clang_getNumArgTypes) X(clang_getArgType) X(clang_getResultType)       \
    X(clang_isFunctionTypeVariadic) X(clang_getFunctionTypeCallingConv) X(clang_Type_visitFields)     \
    X(clang_Cursor_getOffsetOfField) X(clang_Cursor_isBitField) X(clang_getFieldDeclBitWidth)         \
    X(clang_Cursor_isAnonymous) X(clang_Cursor_isAnonymousRecordDecl) X(clang_getEnumDeclIntegerType) \
    X(clang_getEnumConstantDeclValue) X(clang_getEnumConstantDeclUnsignedValue)                       \
    X(clang_Cursor_getNumArguments) X(clang_Cursor_getArgument) X(clang_Cursor_getStorageClass)       \
    X(clang_Cursor_isFunctionInlined) X(clang_Cursor_getMangling) X(clang_Cursor_isMacroFunctionLike) \
    X(clang_tokenize) X(clang_disposeTokens) X(clang_Cursor_Evaluate) X(clang_EvalResult_getKind)     \
    X(clang_EvalResult_isUnsignedInt) X(clang_EvalResult_getAsUnsigned)                               \
    X(clang_EvalResult_getAsLongLong) X(clang_EvalResult_getAsDouble) X(clang_EvalResult_getAsStr)    \
    X(clang_EvalResult_dispose) X(clang_getUnqualifiedType) X(clang_getInclusions)                    \
    X(clang_getTranslationUnitTargetInfo) X(clang_TargetInfo_getTriple) X(clang_TargetInfo_dispose)

struct Clang_Api {
// ::f, the declaration's, whose type the field takes; the field takes its
// name, so a call reads api.clang_createIndex(0, 0).
#define CLANG_FIELD(f) decltype(&::f) f;
    CLANG_FUNCTIONS(CLANG_FIELD)
#undef CLANG_FIELD
};

// libclang's path beside the running executable, in the arena:
// DIR/libclang.dll, DIR/libclang.so.23.1 (LIBCLANG_FILE), DIR being
// os_executable_directory's, absolute.
String libclang_path(Arena *a);

// clang's resource directory beside the running executable, DIR/clang, in
// the arena: clang's own headers (stddef.h, stdarg.h, stdbool.h...) are in
// DIR/clang/include, where build.bat and build.sh copy them and the release
// archives carry them. libclang is given it as -resource-dir: its default,
// found from its own file as an LLVM tree has it (bin/../lib/clang/MAJOR),
// isn't there beside rig.
String clang_resource_dir(Arena *a);

// Has clang find the C library's headers where the system keeps them, once
// a libclang is loaded and before a header is read. On macOS they're in the
// SDK (macos_sdk, link.h), which clang is told of by its own environment
// variables, so that it reads them for Apple's targets alone, and the
// user's words, -isysroot or --target, win: SDKROOT, the SDK's path, and
// MACOSX_DEPLOYMENT_TARGET, MACOS_OLDEST, since a header may declare
// otherwise for each macOS, and clang's default is the SDK's version. Both
// are set over what rig was started with, so the bindings are the same on
// every Mac. False when there is no SDK, `said` set to what xcrun said and
// the environment as it was. On Windows and Linux clang finds the headers
// itself: true, and nothing done.
bool clang_use_host_sdk(Arena *a, String *said);

// Loads the library at `path` (os_load_library, for the process's life),
// looks up every function of the table (os_library_function) into *api,
// and checks that it is the pinned release's libclang, of its major
// version (clang_version_problem). False, *api emptied, with the whole
// message in *error, in the arena, without the "rig: error: " the command
// prints before it:
//   rig bindings needs libclang, and PATH can't be loaded: REASON; rebuild Rig with build.bat, which puts it beside rig, or install Rig again
//   PATH isn't the libclang 23 rig bindings needs: it has no clang_getClangVersion
//   PATH isn't the libclang 23 rig bindings needs: it is Ubuntu clang version 21.1.8
// the first when the file isn't there or isn't a library (REASON the
// system's, os_load_library's; build.sh on Linux), the second, naming the
// first function of CLANG_FUNCTIONS it lacks, for a library that isn't
// libclang, or a release of it that lacks one of the functions (another
// release's may), the third for a libclang of another major version,
// which reads with other headers than the clang/include beside rig.
bool clang_api_load(Arena *a, String path, Clang_Api *api, String *error);

// Why the libclang at `path`, whose clang_getClangVersion says `version`
// ("clang version 23.1.5 (https://github.com/llvm/llvm-project ...)"),
// isn't the one rig bindings needs, in the arena, or {} when it is: one
// whose version, after "clang version ", has another major version than
// the pinned LLVM's (LLVM_VERSION_MAJOR), or none, is said by that text, as
// clang_api_load's third message.
String clang_version_problem(Arena *a, String path, String version);

// ---------------------------------------------------------------------------
// The options file (spec 10.10, Appendix A.5): what the bindings leave out,
// the Rig types some parameters, results and fields take in place of their
// C ones, and the Rig names some declarations take in place of their C
// ones. Read before libclang is loaded (bindings_read_options), applied to
// the model once the header is read (bindings_apply_options), before
// bindings_name names it.

enum Option_Kind { OPTION_SKIP, OPTION_TYPE, OPTION_RENAME };

// One line of the options file:
//   skip [struct|union|enum] NAME
//   type FUNC.PARAM TYPE, type FUNC.return TYPE, type STRUCT.FIELD TYPE
//   rename [struct|union|enum] NAME RIG_NAME
struct Bindings_Option {
    Option_Kind kind;
    s32 line;               // from 1, for messages
    String tag;             // "struct", "union", "enum" or empty (skip, rename)
    String name;            // C_NAME, or FUNC / STRUCT for type
    String member;          // type: PARAM, FIELD or "return"
    String value;           // type: the Rig type; rename: RIG_NAME
};

// Reads the options file's text (spec 10.10, Appendix A.5) into *options,
// a heap array, in order, its strings in the arena. `shown` is the file's
// name as messages give it, the path as given. Lines are read as rig.lock's
// are (spec 10.9): words split at spaces and tabs, a carriage return before
// a line break ignored, a UTF-8 byte-order mark first skipped, and a blank
// line, or one whose first word starts with #, skipped. Each line's words
// are checked here, before the header is read: a C name is an identifier;
// a type is one Rig type written without white space, whose brackets match
// and whose ',' and ':' are inside its parentheses, so it can't reach past
// its place in the text (s32,y:s32 would add a parameter); a Rig name is an
// identifier Rig doesn't keep for itself (rig_name_reserved, main, or one
// starting with __rig_), `preload_names` being Preload's public names
// (preload_public_names). A second line for one target, the same C name
// (and tag) for skip and rename alike, or the same FUNC.PARAM for type, is
// a mistake. False with *error, in the arena, without the "rig: error: "
// the command prints before it, at the first mistake:
//   raylib.options:3: unknown option 'skp'; the options are skip, type and rename
//   raylib.options:3: 'skip' takes one C name, as in skip TraceLog
//   raylib.options:3: 'type' takes a function's parameter and a Rig type, as in type IsKeyDown.key KeyboardKey
//   raylib.options:3: 's32;' isn't one Rig type, as in *Color or [4]u8
//   raylib.options:3: 'rename' takes a C name and a Rig name, as in rename CloseWindow close_window
//   raylib.options:3: 'close-window' isn't a Rig name
//   raylib.options:3: 'context' is a Rig keyword; a name needs another
//   raylib.options:3: 'TraceLog' is skipped on line 2 already
bool bindings_read_options(Arena *a, String shown, String text, Array<String> preload_names,
                           Array<Bindings_Option> *options, String *error);

// ---------------------------------------------------------------------------
// The C model: the header's declarations as rig bindings sees them, before
// any Rig name is chosen. bindings_read_header makes it from libclang's
// cursors; the rest of rig bindings reads it without libclang. Its structs,
// C_Types and strings are in the arena the reader is given; its Arrays are
// on the heap, as the AST's are, and live as long as the command.

// What a C type is, by its canonical type (typedefs and qualifiers seen
// through, const and volatile dropped), but for a typedef rig bindings
// binds, which stays C_NAMED, and va_list, which is C_VA_LIST whatever it is
// on the host (spec 10.10: told by the type as written).
enum C_Kind {
    C_VOID,         // void, as a pointer's target or a function's result
    C_BOOL,         // _Bool
    C_INT,          // every integer type, char among them
    C_FLOAT,        // float, double
    C_POINTER,      // T *
    C_ARRAY,        // T[N], and T[] (a flexible array member)
    C_FUNCTION,     // a function's type: a function pointer's target
    C_NAMED,        // a struct, union or enum, or a typedef that is bound
    C_VA_LIST,      // C's va_list, which Rig can't pass
    C_UNSUPPORTED,  // a type Rig has none for: long double, __int128, _Complex...
};
struct C_Param;
struct C_Type {
    C_Kind kind;
    s32 size;               // C_INT, C_BOOL, C_FLOAT: bytes
    bool is_signed;         // C_INT
    bool is_char;           // C_INT: plain char, neither signed char nor unsigned char (spec 10.10)
    C_Type *element;        // C_POINTER: its target (C_VOID for void *); C_ARRAY: its element
    s64 count;              // C_ARRAY: its length; 0 for a flexible array member
    Array<C_Param> params;  // C_FUNCTION: its parameters, in order
    C_Type *result;         // C_FUNCTION: C_VOID for none
    bool variadic;          // C_FUNCTION: it takes C's '...' after them
    s32 decl;               // C_NAMED: index into Bindings.decls
    String spelling;        // C_UNSUPPORTED: C's spelling, for the skip's reason ("long double")
};
// A parameter of a C_FUNCTION. Its name is C's, empty when C gives none: a
// function's are its definition's, else its last declaration's; a function
// pointer's those its declarator writes (int (*cb)(int level)), when it
// writes one for each.
struct C_Param {
    String name;
    C_Type *type;
    String spelling;  // its type as C spells it, as passed (an array as a pointer), and its size in
    s64 size;         //   bytes, clang's, a pointer's for one that decays to a pointer, negative for a
                      //   struct declared but not defined: for the type option's check (bindings_check)
    const Bindings_Option *type_option;  // a function's parameter's: the options file's type line that
                                         // gives it its Rig type (bindings_apply_options), or null
    String rig_name;  // bindings_name's: its Rig name (argN for one C leaves unnamed, a function's); empty
                      // in a function pointer's type that doesn't name every parameter
};

// A field of a struct or union, in C's order, which is their order in
// memory.
struct C_Field {
    String name;        // empty for an anonymous member, and for an unnamed bit-field (int : 3)
    C_Type *type;       // an anonymous member's: C_NAMED of its record
    s64 offset_bits;    // clang's, in bits from the record's start
    s32 bit_width;      // -1 unless a bit-field
    String spelling;    // its type as C spells it, and its size in bytes, clang's (negative for a
    s64 size;           //   flexible array member's): for the type option's check (bindings_check),
                        //   and, the size, for where a run of bit-fields after it starts
                        //   (bindings_bitfield_run)
    s64 align;          // its type's alignment in bytes, clang's (0 or less when clang gives none):
                        //   with its size, how Rig lays out a field the options file gives a type
                        //   in deciding a run's place and split (bindings_field_size,
                        //   bindings_field_align)
    const Bindings_Option *type_option;  // the options file's type line that gives it its Rig type
                                         // (bindings_apply_options), or null
    String rig_name;    // bindings_name's: its Rig name; for a bit-field, the name of the field that
                        // keeps the bytes of the run it starts (_bitfields_N), empty for the rest of
                        // the run; empty for an anonymous member
};

// A member of an enum, its value read both ways: `value` as a signed
// integer of 64 bits, `unsigned_value` as an unsigned one, of which the
// enum's integer type's signedness says which is C's.
struct C_Enum_Member {
    String name;
    s64 value;
    u64 unsigned_value;
    String renamed;   // the options file's Rig name for it (rename), or empty
    const Bindings_Option *rename_option;  // and the line that gives it, for messages, or null
    String rig_name;  // bindings_name's: the member's Rig name, and its constant's
};

// A macro's value (spec 10.10), as clang evaluates it. A float is held as
// a double, a float's exactly; VALUE_FLOAT32 says it was a float, whose
// shortest text is shorter.
enum C_Value_Kind {
    VALUE_INT,       // i: an integer of a signed type
    VALUE_UNSIGNED,  // u: an integer of an unsigned type (0xFFFFFFFFFFFFFFFFull)
    VALUE_FLOAT32,   // f: a float
    VALUE_FLOAT64,   // f: a double
    VALUE_STRING,    // s: a string literal's bytes, without its terminating zero
    VALUE_LITERAL,   // a compound literal of a struct, (Color){ 200, 200, 200, 255 }
};
struct C_Value {
    C_Value_Kind kind;
    s64 i;
    u64 u;
    f64 f;
    String s;
    s32 type_decl;             // VALUE_LITERAL: the type it's written with, as C_NAMED's decl
                               // (Pair_t's typedef, or a struct's tag); -1 for an array's {...}
    Array<C_Value> elements;   // VALUE_LITERAL: its initializers, in order; a struct or an
                               // array field's {...} a VALUE_LITERAL of its own
};

enum Decl_Kind { DECL_STRUCT, DECL_UNION, DECL_ENUM, DECL_TYPEDEF, DECL_FUNCTION, DECL_VARIABLE, DECL_MACRO };

// One declaration of the header, or of a system header when a bound one
// needs it (spec 10.10). A C declaration declared more than once is one
// Bind_Decl, where it is first declared, with its definition's contents, or
// a function's or variable's last declaration's when it has no definition.
struct Bind_Decl {
    Decl_Kind kind;
    String c_name;         // a tag's for a tagged record or enum; empty for one without a tag (struct {
                           // ... } and typedef enum { ... } Name, which a typedef names) until named
    bool is_tag;           // a struct, union or enum: its name is in C's tag namespace
    bool from_system;      // declared in a system header: bound only when needed (spec 10.10); a
                           // function or variable the header declares too is the header's
    bool anonymous_member; // a record that is a struct's or union's anonymous member
    s32 parent;            // a record named only by a field, `struct { int x; } pos;` (or `*pos`, `pos[2]`):
                           // its record; one a typedef names only through a pointer or an array,
                           // `typedef struct { ... } *PFOO;`: the typedef; else -1
    String parent_field;   //   and that field's name (spec 10.10 names its record after both); empty
                           //   for a typedef
    s64 size, align;       // records: clang's, bytes; -2 when incomplete, and for a system
                           // header's record that is only pointed at (bound as struct {})
    Array<C_Field> fields;          // records
    C_Type *integer;                // DECL_ENUM: clang's integer type, a C_INT (or C_BOOL)
    Array<C_Enum_Member> members;   // DECL_ENUM, in order
    C_Type *type;                   // DECL_TYPEDEF: what it names; DECL_FUNCTION: its C_FUNCTION;
                                    // DECL_VARIABLE: its type
    bool is_static_or_inline;       // DECL_FUNCTION: static or inline in any of its declarations
    bool c_calling_convention;      // DECL_FUNCTION: the platform's C convention
    String symbol;                  // DECL_FUNCTION: the name the library exports it by, its asm
                                    // label's (int f(int) __asm__("f_v2");) when it has one; empty
                                    // for its C name
    bool mangled;                   // DECL_FUNCTION: exported by a name clang mangles, as it does an
                                    // overloadable function's (__attribute__((overloadable)))
    bool label_unprefixed;          // DECL_FUNCTION: its asm label lacks the '_' its target's C symbols
                                    // start with (Bindings.symbol_prefix), so #foreign can't name it
    String result_spelling;         // DECL_FUNCTION: its result's type as C spells it, and its size in
    s64 result_size;                //   bytes, clang's, negative for a struct declared but not
                                    //   defined: for the type option's check (bindings_check)
    const Bindings_Option *result_option;  // DECL_FUNCTION: the options file's type line that gives its
                                           // result its Rig type (FUNC.return), or null
    C_Value value;                  // DECL_MACRO, when it is a constant
    String skip_reason;             // why it isn't bound, empty when it is: the reader's for a macro
                                    // it has no value for (spec 10.10), the options file's skip
                                    // (`skipped by raylib.options:3`), bindings_name's for the rest
    String renamed;                 // the options file's Rig name for it (rename), or empty
    const Bindings_Option *rename_option;  // and the line that gives it, for messages, or null
    String file;                    // where declared, as clang names the file, and its line: the
    s32 line;                       //   reader's record of its source order, which the tests check

    // Set by bindings_name (spec 10.10), for bindings_text:
    String rig_name;       // its Rig name: a struct's, union's or enum's its typedef's when it's written
                           // under that, `Anon_pos` for one named after its field; a typedef left out
                           // (left_out), the text of what it's written as, its record's name, Rig's
                           // own type (u8) or another typedef's name, which its uses are written
                           // with; empty for a record or enum with no name (an anonymous enum is
                           // written as its constants alone)
    String shown_name;     // its name in the header comment's skipped list and in messages: its C name,
                           // its typedef's when it's written under that, its Rig name when it has no
                           // C name (Anon_pos)
    bool left_out;         // not written as a declaration of its own, nor listed as skipped: a typedef
                           // written as its struct, union or enum, or naming Rig's own type of its
                           // name (typedef unsigned char u8); an anonymous member, written in its
                           // record; a record with no name; a system header's type nothing bound needs;
                           // a macro whose value is an enum member's of its name (#define X X)
    s32 outer;             // an anonymous member's, or a record's named after its field: the
                           // top-level record it's written in or after; else -1
};

struct Bindings {
    Array<Bind_Decl> decls;     // in source order (macros among them), then system types as first needed
    String header_name;         // the header's file name, no directory
    Array<Bindings_Option> options;  // the options file's lines (bindings_apply_options), which the
                                     // type_options above point into; empty without one
    String options_shown;            // the options file's name as messages give it, the path as given
    bool system_v;              // the target clang reads the header for passes records as System V
                                // does (Linux's), not as Windows' C does: its by-value rules
                                // (bindings_by_value_reason) follow the target, not the host
    bool aapcs64;               // or as arm64's C does (macOS's); neither is Windows' on x86-64
    bool symbol_prefix;         // that target's C symbols start with a '_' (macOS's), which rig adds to
                                // a #foreign symbol there, so the bindings leave it out
};

// Parses `header` with libclang (spec 10.10: -x c, -resource-dir
// `resource_dir`, then `args`, the user's, verbatim) into *out, then
// evaluates its object-like macros in a second translation unit
// (spec 10.10). Every declaration and macro of a file that isn't a system
// header is read, a system header's types only when one of those needs them
// (spec 10.10). A file is a system header by where clang found it, in a
// system directory, its own or one of -isystem, as clang marks the file's
// start; a #pragma system_header in a header found otherwise doesn't make
// its rest one. out->system_v says whether the target clang read it for,
// the host's or the one --target names, passes records as System V does.
// False when clang failed: on a diagnostic of severity error or fatal,
// every one of those is in *clang_errors, formatted as clang prints them,
// each ending in \n, and *error says `clang couldn't read HEADER (above);
// no bindings were written`; on a crashed parse, *clang_errors is empty
// and *error says `clang crashed reading HEADER`; on a command line clang
// refuses before it reads anything, with no diagnostic (a second input, a
// -o without its file), *clang_errors is empty and *error says `clang
// couldn't read HEADER with the arguments after --; no bindings were
// written`. HEADER is `header` as given. The macro pass's errors are never
// given: they only make their macros not constants.
bool bindings_read_header(Arena *a, const Clang_Api *api, String header, Array<String> args,
                          String resource_dir, Bindings *out, String *clang_errors, String *error);

// ---------------------------------------------------------------------------
// Translation to Rig (bindings.cpp): the model's declarations named, those
// Rig can't bind skipped with their reasons, and the whole file written.

// Applies the options file's lines, `options` (bindings_read_options), to
// the model read from the header, in place, before bindings_name names it:
// a skip gives each declaration of its C name the reason `skipped by
// FILE:LINE`, FILE `shown`'s file name, so the bytes don't depend on where
// it is; a rename gives each its `renamed` (an enum's member too); a type
// line points its parameter, result or field at the line (type_option,
// result_option). A line without a tag is for every declaration of its C
// name, in the tag namespace and out of it, but one a line with a tag is
// for, whatever their order: `rename stat file_stat` and `rename struct stat
// stat_t` part a struct and a function C calls alike. A type line's FUNC is
// a function's C name, and STRUCT a struct's or union's, by its tag or a
// typedef's name, its FIELD reached through its anonymous members; PARAM is
// a parameter's C name, or argN, N its place from 1, for one C leaves
// unnamed when no parameter's C name is argN. b->options holds a copy of
// `options`, which each rename_option and type_option points into, and
// b->options_shown `shown`. False with *error, in the arena, without the
// "rig: error: ", at the first line, in the file's order, whose target the
// header lacks:
//   raylib.options:3: raylib.h declares no 'IsKeyDwn'
//   raylib.options:3: 'IsKeyDown' has no parameter 'ky'
//   raylib.options:3: 'Color' has no field 'alpha'
//   raylib.options:3: 'IsKeyDown' is a function, not a struct
//   raylib.options:3: 'Color' is a struct, not a function
//   raylib.options:3: 'KEY_A' is an enum member, not a function, a struct or a union
//   raylib.options:3: 'KEY_A' is an enum member, which skip can't leave out alone; skip its enum
//   raylib.options:3: 'GLvoid' names void, which Rig writes as itself, so it can't be renamed
//   raylib.options:3: 'CloseWindow' returns void, which 'type' can't change
//   raylib.options:3: 'Bits.flag' is a bit-field, which has no field of its own in Rig
//   raylib.options:3: 'Camera3D.up' is given a type on line 2 already
// the last for a field two names reach, a struct's tag and its typedef's; a
// type line's name must be a function's, a struct's or a union's.
bool bindings_apply_options(Arena *a, Bindings *b, String shown, Array<Bindings_Option> options, String *error);

// Chooses every bound declaration's Rig name and skips what Rig can't bind
// (spec 10.10), in place: each Bind_Decl's rig_name, shown_name, left_out,
// outer and skip_reason, and the rig_name of each C_Field, C_Param and
// C_Enum_Member of what is written. The options file's skips and renames
// (bindings_apply_options) are kept: a struct written under its typedef's
// name takes the typedef's skip and rename, or its own rename (renamed to
// one name and its typedef to another, it isn't written under the
// typedef's name, the typedef being an alias of it), and a typedef skipped
// is left out only as its record, or when it names its record or enum
// under its own name and that is skipped too, whose skip covers it, so one
// that names Rig's own type or void, or a record not skipped, is listed,
// and what uses it is skipped. A parameter, result or field the options
// file gives a type is written with it, its C type no reason to skip what
// holds it, and no need for a system header's type. `library` is
// --library's name, which no declaration may have in Rig; `preload_names`
// are Preload's public names (preload_public_names). False with
// *error, in the arena, without the "rig: error: " the command prints
// before it, when two declarations would have one Rig name, or one would
// have the library's; a Rig name the options file gives is said by its
// line, the one to change:
//   raylib.h's 'stat' (a struct) and 'stat' (a function) would both be 'stat' in Rig; rename one with the options file, as in rename struct stat stat_t
//   raylib.h's 'CloseWindow' (a function) and 'IsKeyDown' (a function) would both be 'IsKeyDown' in Rig; change the rename on raylib.options:3
//   --library raylib names raylib.h's 'raylib' too; choose another library name
//   raylib.options:3: 'CloseWindow' is renamed to 'raylib', --library's name; choose another name
bool bindings_name(Arena *a, Bindings *b, String library, Array<String> preload_names, String *error);

// Whether field `f` of a record of `b` is an anonymous member, `union {
// ... };` in its record: a field with no name that isn't a bit-field, of a
// struct or union, whose fields Rig reaches as its record's own. Its record
// has no name (Bind_Decl.anonymous_member), or, in Microsoft's C (clang's
// default for Windows, -fms-extensions elsewhere), is one with a name of
// its own, a top-level declaration too, held by its name with no field's
// (struct tagInner; in a struct, windows.h's DUMMYSTRUCTNAME).
bool bindings_is_anonymous_member(const Bindings *b, const C_Field *f);

// Whether Rig keeps `name` for itself (spec 10.10), so a binding can't
// have it: a keyword, one of Rig's own types (float included), another
// predeclared name (OS, Operating_System, a resizable array's procedure),
// size_of, type_info, or one of `preload_names`, Preload's public names
// (preload_public_names), read once by the caller.
bool rig_name_reserved(String name, const Array<String> *preload_names);

// A C type as Rig writes it, in the arena, from the names bindings_name
// chose (spec 10.10). `element_of_text`: it's a pointer's target or an
// array's element, where a plain char, or a typedef of one, is u8, as C
// keeps text there; it's s8 anywhere else, or u8 when char is unsigned
// (-funsigned-char). A pointer to a function is a #c_call procedure type,
// which is a pointer already.
String bindings_rig_type(Arena *a, const Bindings *b, const C_Type *t, bool element_of_text);

// What the file's first lines say (spec 10.10): the --library name, the
// options file's name (empty when there's none), the version of rig that
// writes it, build_stamp().version, never the commit, so builds of one
// version write the same bytes, and the words after --.
struct Bindings_Header {
    String library, options_name, version;
    Array<String> clang_args;
};

// The whole file, in the arena (spec 10.10): the header comment, then the
// declarations bindings_name left bound, in the header's order. LF line
// ends, one at the end.
String bindings_text(Arena *a, const Bindings *b, const Bindings_Header *h);

// A macro's float as Rig writes it (spec 10.10), in the arena: the
// shortest of printf's %.Pg for P from 1 to 9 (a float32) or 17 (a float64)
// that reads back as the same value, ".0" added when it has no '.' and no
// exponent, so it's a float literal: 3.1415927 for C's float pi, 100.0, 1e+20.
// Infinity and NaN, which Rig can't write, are the caller's to refuse.
String bindings_float_text(Arena *a, f64 value, bool is_float32);

// A macro's string as a Rig literal (spec 2.10), quotes included, in
// *text: \n, \t, \r, \ and \" escaped, every other byte from 0x20 up as it
// is. False for a string with any other byte below 0x20, which Rig's
// literals can't write.
bool bindings_string_text(Arena *a, String bytes, String *text);

// ---------------------------------------------------------------------------
// The layout check (bindings_check.cpp): the text checked as Rig before it
// is written, the options file's types' sizes compared with their C types',
// and its structs' layouts compared with clang's.

// Checks `text`, the bindings of `b` (named by bindings_name) to be written
// to `output`, as Rig (spec 10.10), before anything is written: loads and
// checks, in an arena and a compile-time world of its own, freed before it
// returns, a program whose main file, beside the output and never on disk,
// declares the library, `LIBRARY :: #system_library "LIBRARY";`, #loads
// the output, whose text is `text` in place of what's on disk, and declares
// an empty main; its project is the output's directory alone, so no rig.lock
// is read. When Preload can't be found or read beside rig, the check is
// false, and *error is the loader's reason, as rig build says it. Any
// diagnostic is printed as rig build prints them, at its place in the
// output's name, and then the check is false, its message:
//   the bindings of raylib.h don't check as Rig (above); skip or rename those declarations with the options file
// Otherwise each parameter, result and field written with the options
// file's type (bindings_apply_options) is compared with C's, in the header's
// order: a type of another size than C's, which would pass or hold another
// value than C's, or of the same size but of another kind, which C passes
// otherwise (an integer, a pointer, an enum or a bool where C has a float,
// a float where C has none, or anything but a struct or a union where C has
// one; a field's array is held as a struct is), is said, every one, with the
// options file's line, and then the check is false, with one line for each,
// joined by "\n", the layouts not compared (a field's own size makes its
// struct's differ); a parameter or result of a C type with no size, a struct
// declared but not defined passed by value, has no Rig type C passes alike,
// and is said so:
//   raylib.options:5: 'IsKeyDown.key' is a 4-byte 'int' in C, but 'u8' is 1 byte
//   raylib.options:5: 'IsKeyDown.key' is a 4-byte 'int' in C, but 'float32' is a float
//   raylib.options:6: 'f.s' is 'struct Inc' in C, which has no size; skip it with the options file, as in skip f
// Otherwise every struct and union written whole (not an incomplete one,
// written struct {}) is compared with clang's: its size, its alignment, and
// each field's offset, a named field's and each run of bit-fields'
// _bitfields_N, those of its anonymous members found through them; the first
// difference of each is said, every one is checked, and the check is false
// with one line for each that differs, joined by "\n":
//   raylib.h's 'Packed' is 5 bytes in C but 8 in Rig; skip it with the options file, as in skip Packed
//   raylib.h's 'Wide' is aligned to 16 bytes in C but 4 in Rig; skip it with the options file, as in skip Wide
//   raylib.h's 'Moved' puts 'b' at byte 4 in C but 2 in Rig; skip it with the options file, as in skip Moved
// the record named as the header comment names it, a field by its C name
// (a run of bit-fields by its first one's, or by its Rig name when that one
// has none), and the skip a record named after its field needs being its
// outer struct's. *error is in the arena, without the "rig: error: " the
// command prints before each line.
bool bindings_check(Arena *a, const Bindings *b, String output, String library, String text, String *error);

// bindings_check, the diagnostics it prints given instead, in *diagnostics,
// in the arena, as diag_render renders them, sorted (empty when there are
// none): what the unit tests read.
bool bindings_check_quiet(Arena *a, const Bindings *b, String output, String library, String text,
                          String *diagnostics, String *error);
