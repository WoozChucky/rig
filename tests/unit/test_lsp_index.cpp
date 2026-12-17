// test_lsp_index.cpp: rig lsp-check's index read into memory
// (src/lsp_index.h, issue #311): every section of an index read back, field
// by field, with a file looked up by its folded path; an index not loaded,
// and an object holding none of an index's keys, which reads as an empty
// one; each word of a declaration's kind and visibility read as its own
// value; and the indexes refused, each with what's wrong in it: a section
// that isn't a list, a field missing, a hash that isn't one, an id out of
// range (in each place that names one), a range that ends before it
// starts or past 2^48 (in each entry that holds one), a word rig lsp-check
// doesn't write, a scope's parent that isn't an earlier scope, and a call's
// argument of the wrong shape or filling a parameter its procedure doesn't
// have. Then what completion reads (issue #314), read and refused the same
// way: a using field's or parameter's flag, a procedure's result and its
// parameters' types, a scope's implicit names. The runner
// (tests/runner.cpp) decodes every index rig lsp-check writes in its tests
// too.

#include "test.h"

#include "../../src/lsp_index.h"

// `text`, JSON, read as an index: true with *out, else false with *why.
static bool read_index_text(Arena *a, const char *text, Lsp_Index **out, String *why) {
    Json *j = nullptr;
    if (!json_parse(a, str(text), &j, why)) {
        *out = nullptr;
        return false;
    }
    return lsp_index_read(a, j, out, why);
}

// An index with an entry of each kind, its ids consistent: two files, the
// program's own and Preload's (a made one, for the field's sake), two
// modules, and a struct, its field, a local and a procedure.
static const char *const EVERY_SECTION =
    "{\"loaded\":true,"
    "\"files\":[{\"path\":\"/proj/main.rig\",\"project\":true,\"hash\":\"0123456789abcdef\",\"module\":0,"
    "\"imports\":[1]},"
    "{\"path\":\"/proj/Preload.rig\",\"project\":false,\"made\":true,\"hash\":\"FEDCBA9876543210\",\"module\":1}],"
    "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[1]},{\"name\":\"Preload\",\"file\":1,\"imports\":[]}],"
    "\"preload\":1,"
    "\"diagnostics\":[{\"file\":0,\"range\":[160,166],\"message\":\"unknown identifier 'nosuch'\","
    "\"related\":[{\"message\":\"in 'max' with T = Vec2, called at main.rig:9:5\",\"file\":0,\"at\":120},"
    "{\"message\":\"... 12 more calls\"}]},"
    "{\"message\":\"at no place\"}],"
    "\"declarations\":["
    "{\"name\":\"Vec2\",\"kind\":\"struct\",\"file\":0,\"at\":52,\"range\":[52,94],\"visibility\":\"export\","
    "\"display\":\"Vec2 :: struct { x: float32; }\",\"comment\":[20,42],\"members\":[1]},"
    "{\"name\":\"x\",\"kind\":\"field\",\"file\":0,\"at\":70,\"range\":[70,82],\"display\":\"x: float32\"},"
    "{\"name\":\"v\",\"kind\":\"local\",\"file\":0,\"at\":129,\"range\":[129,137],\"scope\":0,\"display\":\"v: Vec2\","
    "\"type_declaration\":0,\"inferred\":\"Vec2\"},"
    "{\"name\":\"area\",\"kind\":\"procedure\",\"file\":1,\"at\":20,\"range\":[20,70],\"visibility\":\"file\","
    "\"display\":\"area :: (side: int) -> int\",\"parameters\":[\"side: int\"]}],"
    "\"references\":[[0,118,1,2],[0,300,4,0,1]],"
    "\"strings\":[[0,6,11,1]],"
    "\"scopes\":[{\"file\":0,\"range\":[107,169],\"parent\":-1,\"names\":[[2,137]]},"
    "{\"file\":0,\"range\":[110,160],\"parent\":0,\"names\":[]}],"
    "\"types\":[[0,142,145,\"float32\"],[0,129,133,\"Vec2\",0]],"
    "\"calls\":[[0,153,169,3,[[154,160,0],[162,168,-1]]]],"
    "\"unchecked\":[{\"file\":0,\"range\":[400,415],\"why\":\"if\"},"
    "{\"file\":0,\"range\":[500,900],\"why\":\"generic\"}],"
    "\"unchecked_files\":[{\"path\":\"/proj/windows_only.rig\",\"hash\":\"00000000000000ff\"}]}";

TEST(lsp_index_reads_every_section) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String why = {};
    CHECK(read_index_text(&a, EVERY_SECTION, &x, &why));
    CHECK_STR(why, "");
    if (!x) {
        arena_free(&a);
        return;
    }
    CHECK(x->loaded);
    CHECK_EQ(x->preload, 1);

    CHECK_EQ(x->files.count, 2);
    CHECK_STR(x->files[0].path, "/proj/main.rig");
    CHECK_STR(x->files[0].key, string_cstr(&a, os_fold_case(&a, str("/proj/main.rig"))));
    CHECK(x->files[0].project && !x->files[0].made);
    CHECK(x->files[0].hash == 0x0123456789abcdefull);
    CHECK_EQ(x->files[0].module, 0);
    CHECK_EQ(x->files[0].imports.count, 1);
    CHECK_EQ(x->files[0].imports[0], 1);
    CHECK(!x->files[1].project && x->files[1].made);
    CHECK(x->files[1].hash == 0xfedcba9876543210ull);  // upper-case digits read too
    CHECK_EQ(x->files[1].module, 1);
    CHECK_EQ(x->files[1].imports.count, 0);
    CHECK_EQ(lsp_index_file(x, os_fold_case(&a, str("/proj/Preload.rig"))), 1);
    CHECK_EQ(lsp_index_file(x, os_fold_case(&a, str("/proj/other.rig"))), -1);

    CHECK_EQ(x->modules.count, 2);
    CHECK_STR(x->modules[0].name, "");
    CHECK_EQ(x->modules[0].file, -1);
    CHECK_EQ(x->modules[0].imports.count, 1);
    CHECK_STR(x->modules[1].name, "Preload");
    CHECK_EQ(x->modules[1].file, 1);
    CHECK_EQ(x->modules[1].imports.count, 0);

    CHECK_EQ(x->diagnostics.count, 2);
    Lsp_Index_Diagnostic *d = &x->diagnostics[0];
    CHECK_EQ(d->file, 0);
    CHECK_EQ(d->start, 160);
    CHECK_EQ(d->end, 166);
    CHECK_STR(d->message, "unknown identifier 'nosuch'");
    CHECK_EQ(d->related.count, 2);
    if (d->related.count == 2) {
        CHECK_STR(d->related[0].message, "in 'max' with T = Vec2, called at main.rig:9:5");
        CHECK_EQ(d->related[0].file, 0);
        CHECK_EQ(d->related[0].at, 120);
        CHECK_STR(d->related[1].message, "... 12 more calls");
        CHECK_EQ(d->related[1].file, -1);
        CHECK_EQ(d->related[1].at, -1);
    }
    d = &x->diagnostics[1];
    CHECK(d->file == -1 && d->start == -1 && d->end == -1 && d->related.count == 0);
    CHECK_STR(d->message, "at no place");

    CHECK_EQ(x->declarations.count, 4);
    Lsp_Index_Declaration *s = &x->declarations[0];
    CHECK_STR(s->name, "Vec2");
    CHECK_EQ(s->kind, LSP_DECL_STRUCT);
    CHECK(s->file == 0 && s->at == 52 && s->start == 52 && s->end == 94 && s->scope == -1);
    CHECK_EQ(s->visibility, LSP_VISIBILITY_EXPORT);
    CHECK_STR(s->display, "Vec2 :: struct { x: float32; }");
    CHECK(s->comment_start == 20 && s->comment_end == 42);
    CHECK_EQ(s->type_declaration, -1);
    CHECK_STR(s->inferred, "");
    CHECK(s->members.count == 1 && s->members[0] == 1);
    CHECK_EQ(s->parameters.count, 0);
    Lsp_Index_Declaration *field = &x->declarations[1];
    CHECK_EQ(field->kind, LSP_DECL_FIELD);
    CHECK_EQ(field->visibility, LSP_VISIBILITY_NONE);
    CHECK(field->comment_start == -1 && field->comment_end == -1);
    Lsp_Index_Declaration *local = &x->declarations[2];
    CHECK_EQ(local->kind, LSP_DECL_LOCAL);
    CHECK_EQ(local->scope, 0);
    CHECK_EQ(local->type_declaration, 0);
    CHECK_STR(local->inferred, "Vec2");
    Lsp_Index_Declaration *area = &x->declarations[3];
    CHECK_EQ(area->kind, LSP_DECL_PROCEDURE);
    CHECK_EQ(area->file, 1);
    CHECK_EQ(area->visibility, LSP_VISIBILITY_FILE);
    CHECK(area->parameters.count == 1 && string_eq(area->parameters[0], str("side: int")));

    CHECK_EQ(x->references.count, 2);
    Lsp_Index_Reference *r = &x->references[0];
    CHECK(r->file == 0 && r->at == 118 && r->length == 1 && r->declaration == 2 && r->flags == 0);
    r = &x->references[1];
    CHECK(r->file == 0 && r->at == 300 && r->length == 4 && r->declaration == 0 && r->flags == 1);

    CHECK_EQ(x->strings.count, 1);
    CHECK(x->strings[0].file == 0 && x->strings[0].at == 6 && x->strings[0].length == 11 && x->strings[0].target == 1);

    CHECK_EQ(x->scopes.count, 2);
    Lsp_Index_Scope *scope = &x->scopes[0];
    CHECK(scope->file == 0 && scope->start == 107 && scope->end == 169 && scope->parent == -1);
    CHECK(scope->names.count == 1 && scope->names[0].declaration == 2 && scope->names[0].from == 137);
    CHECK(x->scopes[1].parent == 0 && x->scopes[1].names.count == 0);

    CHECK_EQ(x->types.count, 2);
    CHECK(x->types[0].file == 0 && x->types[0].start == 142 && x->types[0].end == 145 &&
          x->types[0].declaration == -1);
    CHECK_STR(x->types[0].type, "float32");
    CHECK_EQ(x->types[1].declaration, 0);
    CHECK_STR(x->types[1].type, "Vec2");

    CHECK_EQ(x->calls.count, 1);
    Lsp_Index_Call *call = &x->calls[0];
    CHECK(call->file == 0 && call->open_paren == 153 && call->end == 169 && call->procedure == 3);
    CHECK_EQ(call->arguments.count, 2);
    if (call->arguments.count == 2) {
        CHECK(call->arguments[0].start == 154 && call->arguments[0].end == 160 && call->arguments[0].parameter == 0);
        CHECK(call->arguments[1].start == 162 && call->arguments[1].end == 168 && call->arguments[1].parameter == -1);
    }

    CHECK_EQ(x->unchecked.count, 2);
    CHECK(x->unchecked[0].file == 0 && x->unchecked[0].start == 400 && x->unchecked[0].end == 415 &&
          !x->unchecked[0].generic);
    CHECK(x->unchecked[1].start == 500 && x->unchecked[1].end == 900 && x->unchecked[1].generic);

    CHECK_EQ(x->unchecked_files.count, 1);
    CHECK_STR(x->unchecked_files[0].path, "/proj/windows_only.rig");
    CHECK(x->unchecked_files[0].hash == 0xff);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_index_lean) {
    // Not loaded: only files and diagnostics, a file with no module.
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String why = {};
    CHECK(read_index_text(&a,
                          "{\"loaded\":false,\"files\":[{\"path\":\"/proj/main.rig\",\"project\":true,"
                          "\"hash\":\"f975e64136b58c55\"}],\"diagnostics\":[]}",
                          &x, &why));
    if (x) {
        CHECK(!x->loaded);
        CHECK_EQ(x->files.count, 1);
        CHECK(x->files[0].hash == 0xf975e64136b58c55ull);
        CHECK_EQ(x->files[0].module, -1);
        CHECK(x->modules.count == 0 && x->diagnostics.count == 0 && x->declarations.count == 0);
        CHECK_EQ(x->preload, -1);
        lsp_index_free(x);
    }
    // What the stand-in's echo writes, its input: none of an index's keys,
    // an empty index, loaded.
    CHECK(read_index_text(&a, "{\"main\":\"x\"}", &x, &why));
    if (x) {
        CHECK(x->loaded);
        CHECK(x->files.count == 0 && x->references.count == 0 && x->unchecked_files.count == 0);
        lsp_index_free(x);
    }
    lsp_index_free(nullptr);  // fine, as free's
    arena_free(&a);
}

// Checks that `text` is refused, saying `expected`.
static void check_refused(const char *text, const char *expected) {
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String why = {};
    bool read = read_index_text(&a, text, &x, &why);
    if (read || !string_eq(why, str(expected))) fprintf(stderr, "  %s\n", text);
    CHECK(!read);
    CHECK(x == nullptr);
    CHECK_STR(why, expected);
    lsp_index_free(x);
    arena_free(&a);
}

// A file entry, for the refusals' indexes.
#define REFUSED_FILE "{\"path\":\"/p/a.rig\",\"project\":true,\"hash\":\"0123456789abcdef\"}"

TEST(lsp_index_refuses) {
    check_refused("{\"files\":7}", "files must be a list");
    check_refused("{\"files\":[{\"project\":true,\"hash\":\"0123456789abcdef\"}]}", "files[0].path must be a string");
    check_refused("{\"files\":[{\"path\":\"/p/a.rig\",\"project\":true,\"hash\":\"abc\"}]}",
                  "files[0].hash must be 16 hex digits");
    check_refused("{\"files\":[{\"path\":\"/p/a.rig\",\"project\":true,\"hash\":\"0123456789abcdeg\"}]}",
                  "files[0].hash must be 16 hex digits");
    check_refused("{\"files\":[" REFUSED_FILE "," REFUSED_FILE "],\"diagnostics\":[{\"file\":2,\"range\":[0,1],"
                  "\"message\":\"m\"}]}",
                  "diagnostics[0].file must name one of the 2 files");
    check_refused("{\"files\":[" REFUSED_FILE "],\"diagnostics\":[{\"file\":0,\"range\":[5,4],\"message\":\"m\"}]}",
                  "diagnostics[0].range must be [start, end], 0 <= start <= end <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"diagnostics\":[{\"file\":0,\"message\":\"m\"}]}",
                  "diagnostics[0] must have both a file and a range, or neither");
    check_refused("{\"files\":[" REFUSED_FILE "],\"diagnostics\":[{\"message\":\"m\",\"related\":[{\"message\":\"r\","
                  "\"file\":0}]}]}",
                  "diagnostics[0].related[0].at must be a whole number from 0 to 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"diagnostics\":[{\"message\":\"m\",\"related\":[{\"message\":\"r\","
                  "\"at\":3}]}]}",
                  "diagnostics[0].related[0] has an 'at' but no 'file'");
    // Three declarations, a reference naming a ninth.
#define REFUSED_DECLARATION "{\"name\":\"d\",\"kind\":\"local\",\"file\":0,\"at\":0,\"range\":[0,1],\"display\":\"d\"}"
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "," REFUSED_DECLARATION
                  "," REFUSED_DECLARATION "],\"references\":[[0,1,1,9]]}",
                  "references[0] names declaration 9 of 3");
    check_refused("{\"files\":[" REFUSED_FILE "],\"references\":[[0,1,1]]}",
                  "references[0] must be [file, at, length, declaration(, flags)]");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"d\",\"kind\":\"widget\",\"file\":0,"
                  "\"at\":0,\"range\":[0,1],\"display\":\"d\"}]}",
                  "declarations[0].kind 'widget' isn't one rig lsp-check writes");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"scopes\":[{\"file\":0,\"range\":[0,1],\"parent\":0,\"names\":[]}]}",
                  "scopes[0].parent must be an earlier scope or -1");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"d\",\"kind\":\"local\",\"file\":0,"
                  "\"at\":0,\"range\":[0,1],\"scope\":1,\"display\":\"d\"}],"
                  "\"scopes\":[{\"file\":0,\"range\":[0,1],\"parent\":-1,\"names\":[[0,0]]}]}",
                  "declarations[0].scope must name one of the 1 scopes");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"calls\":[[0,1,5,0,[[1]]]]}",
                  "calls[0].arguments[0] must be [start, end, parameter]");
    check_refused("{\"files\":[" REFUSED_FILE "],\"unchecked\":[{\"file\":0,\"range\":[0,1],\"why\":\"maybe\"}]}",
                  "unchecked[0].why must be \"if\" or \"generic\"");
    // The ids each section names: a module's file and imports, a file's
    // module, preload, a string's target, a type's declaration, a struct's
    // members.
    check_refused("{\"files\":[" REFUSED_FILE "],\"modules\":[{\"name\":\"\",\"file\":1,\"imports\":[]}]}",
                  "modules[0].file must name one of the 1 files or -1");
    check_refused("{\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[1]}]}",
                  "modules[0].imports[0] names module 1 of 1");
    check_refused("{\"files\":[{\"path\":\"/p/a.rig\",\"project\":true,\"hash\":\"0123456789abcdef\",\"module\":0}]}",
                  "files[0].module must name one of the 0 modules");
    check_refused("{\"preload\":0}", "preload must name one of the 0 modules or -1");
    check_refused("{\"loaded\":1}", "loaded must be true or false");
    check_refused("{\"files\":[" REFUSED_FILE "],\"strings\":[[0,1,2,1]]}", "strings[0] names file 1 of 1");
    check_refused("{\"files\":[" REFUSED_FILE "],\"types\":[[0,1,2,\"int\",0]]}", "types[0] names declaration 0 of 0");
    check_refused("{\"files\":[" REFUSED_FILE "],\"types\":[[0,2,1,\"int\"]]}",
                  "types[0] must have 0 <= start <= end <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"S\",\"kind\":\"struct\",\"file\":0,"
                  "\"at\":0,\"range\":[0,1],\"display\":\"S\",\"members\":[3]}]}",
                  "declarations[0].members[0] names declaration 3 of 1");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"calls\":[[0,1,5,1,[]]]}",
                  "calls[0] names declaration 1 of 1");
    check_refused("{\"files\":[\"x\"]}", "files[0] must be an object");
    // A declaration's type_declaration, a file's imports and a scope's
    // name, each naming one that isn't there.
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"d\",\"kind\":\"local\",\"file\":0,"
                  "\"at\":0,\"range\":[0,1],\"display\":\"d\",\"type_declaration\":5}]}",
                  "declarations[0].type_declaration must name one of the 1 declarations");
    check_refused("{\"files\":[{\"path\":\"/p/a.rig\",\"project\":true,\"hash\":\"0123456789abcdef\",\"imports\":[3]}]}",
                  "files[0].imports[0] names module 3 of 0");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"scopes\":[{\"file\":0,\"range\":[0,1],\"parent\":-1,\"names\":[[7,0]]}]}",
                  "scopes[0].names[0] names declaration 7 of 1");
    // A file that isn't there, in each section that names one.
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"references\":[[1,0,1,0]]}",
                  "references[0] names file 1 of 1");
    check_refused("{\"files\":[" REFUSED_FILE "],\"strings\":[[1,1,2,0]]}", "strings[0] names file 1 of 1");
    check_refused("{\"files\":[" REFUSED_FILE "],\"types\":[[1,1,2,\"int\"]]}", "types[0] names file 1 of 1");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"calls\":[[1,1,5,0,[]]]}",
                  "calls[0] names file 1 of 1");
    check_refused("{\"files\":[" REFUSED_FILE "],\"scopes\":[{\"file\":1,\"range\":[0,1],\"parent\":-1,\"names\":[]}]}",
                  "scopes[0].file must name one of the 1 files");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"d\",\"kind\":\"local\",\"file\":1,"
                  "\"at\":0,\"range\":[0,1],\"display\":\"d\"}]}",
                  "declarations[0].file must name one of the 1 files");
    check_refused("{\"files\":[" REFUSED_FILE "],\"unchecked\":[{\"file\":1,\"range\":[0,1],\"why\":\"if\"}]}",
                  "unchecked[0].file must name one of the 1 files");
    check_refused("{\"files\":[" REFUSED_FILE "],\"diagnostics\":[{\"message\":\"m\",\"related\":[{\"message\":\"r\","
                  "\"file\":1,\"at\":0}]}]}",
                  "diagnostics[0].related[0].file must name one of the 1 files");
    // The ranges of the entries that are lists, each ending before it
    // starts, or starting before 0.
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"calls\":[[0,9,5,0,[]]]}",
                  "calls[0] must have 0 <= open_paren <= end <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"calls\":[[0,1,5,0,[[4,2,-1]]]]}",
                  "calls[0].arguments[0] must be [start, end, parameter]");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"calls\":[[0,1,5,0,[[1,2,-2]]]]}",
                  "calls[0].arguments[0] must be [start, end, parameter]");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"references\":[[0,-1,1,0]]}",
                  "references[0] must have 0 <= at <= at + length <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"references\":[[0,1,-1,0]]}",
                  "references[0] must have 0 <= at <= at + length <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"references\":[[0,1,1,0,-1]]}",
                  "references[0] must be [file, at, length, declaration(, flags)]");
    check_refused("{\"files\":[" REFUSED_FILE "],\"strings\":[[0,-1,2,0]]}",
                  "strings[0] must have 0 <= at <= at + length <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"scopes\":[{\"file\":0,\"range\":[0,1],\"parent\":-1,\"names\":[[0,-1]]}]}",
                  "scopes[0].names[0] must be [declaration, from]");
    // An argument filling a parameter the procedure called doesn't have.
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,"
                  "\"at\":0,\"range\":[0,9],\"display\":\"f :: (a: int)\",\"parameters\":[\"a: int\"]}],"
                  "\"calls\":[[0,1,5,0,[[2,3,0],[3,4,7]]]]}",
                  "calls[0].arguments[1] names parameter 7 of 1");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"calls\":[[0,1,5,0,[[2,3,0]]]]}",
                  "calls[0].arguments[0] names parameter 0 of 0");
    // A word rig lsp-check doesn't write.
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"d\",\"kind\":\"local\",\"file\":0,"
                  "\"at\":0,\"range\":[0,1],\"display\":\"d\",\"visibility\":\"public\"}]}",
                  "declarations[0].visibility 'public' isn't one rig lsp-check writes");
    // Offsets past 2^48 (281474976710656), which no file reaches, so that
    // nothing that reads an offset can overflow adding to it: a range's,
    // a reference's or a string's end, an offset alone, a list entry's.
    check_refused("{\"files\":[" REFUSED_FILE "],\"diagnostics\":[{\"file\":0,\"range\":[0,9223372036854775807],"
                  "\"message\":\"m\"}]}",
                  "diagnostics[0].range must be [start, end], 0 <= start <= end <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"diagnostics\":[{\"file\":0,\"range\":[0,281474976710657],"
                  "\"message\":\"m\"}]}",
                  "diagnostics[0].range must be [start, end], 0 <= start <= end <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"d\",\"kind\":\"local\",\"file\":0,"
                  "\"at\":281474976710657,\"range\":[0,1],\"display\":\"d\"}]}",
                  "declarations[0].at must be a whole number from 0 to 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"references\":[[0,281474976710656,1,0]]}",
                  "references[0] must have 0 <= at <= at + length <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"references\":[[0,9223372036854775807,9223372036854775807,0]]}",
                  "references[0] must have 0 <= at <= at + length <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"strings\":[[0,1,281474976710656,0]]}",
                  "strings[0] must have 0 <= at <= at + length <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"types\":[[0,0,281474976710657,\"int\"]]}",
                  "types[0] must have 0 <= start <= end <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"calls\":[[0,1,281474976710657,0,[]]]}",
                  "calls[0] must have 0 <= open_paren <= end <= 2^48");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"calls\":[[0,1,5,0,[[1,281474976710657,-1]]]]}",
                  "calls[0].arguments[0] must be [start, end, parameter]");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                  "\"scopes\":[{\"file\":0,\"range\":[0,1],\"parent\":-1,\"names\":[[0,281474976710657]]}]}",
                  "scopes[0].names[0] must be [declaration, from]");
    // 2^48 itself is still an offset: a reference ending there, a range.
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String why = {};
    CHECK(read_index_text(&a,
                          "{\"files\":[" REFUSED_FILE "],\"declarations\":[" REFUSED_DECLARATION "],"
                          "\"references\":[[0,281474976710655,1,0]],"
                          "\"diagnostics\":[{\"file\":0,\"range\":[0,281474976710656],\"message\":\"m\"}]}",
                          &x, &why));
    CHECK_STR(why, "");
    lsp_index_free(x);
    arena_free(&a);
#undef REFUSED_DECLARATION
}

TEST(lsp_index_kinds_and_visibilities) {
    // Each word a declaration's kind or visibility is written as, read as
    // its own value.
    static const char *const kinds[] = {"procedure", "struct", "union", "enum",      "enum member", "field",
                                        "constant",  "global", "local", "parameter", "module",      "library"};
    static const Lsp_Declaration_Kind kind_values[] = {
        LSP_DECL_PROCEDURE, LSP_DECL_STRUCT, LSP_DECL_UNION,     LSP_DECL_ENUM,   LSP_DECL_ENUM_MEMBER,
        LSP_DECL_FIELD,     LSP_DECL_CONSTANT, LSP_DECL_GLOBAL, LSP_DECL_LOCAL, LSP_DECL_PARAMETER,
        LSP_DECL_MODULE,    LSP_DECL_LIBRARY};
    static const char *const visibilities[] = {"export", "module", "file"};
    static const Lsp_Visibility visibility_values[] = {LSP_VISIBILITY_EXPORT, LSP_VISIBILITY_MODULE,
                                                       LSP_VISIBILITY_FILE};
    Arena a = arena_make();
    for (s64 k = 0; k < (s64)(sizeof kinds / sizeof kinds[0]); k++) {
        String text = string_printf(&a,
                                    "{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"d\",\"kind\":\"%s\","
                                    "\"file\":0,\"at\":0,\"range\":[0,1],\"display\":\"d\"}]}",
                                    kinds[k]);
        Lsp_Index *x = nullptr;
        String why = {};
        CHECK(read_index_text(&a, string_cstr(&a, text), &x, &why));
        if (x) CHECK_EQ(x->declarations[0].kind, kind_values[k]);
        lsp_index_free(x);
    }
    for (s64 k = 0; k < (s64)(sizeof visibilities / sizeof visibilities[0]); k++) {
        String text = string_printf(&a,
                                    "{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"d\",\"kind\":\"local\","
                                    "\"file\":0,\"at\":0,\"range\":[0,1],\"display\":\"d\",\"visibility\":\"%s\"}]}",
                                    visibilities[k]);
        Lsp_Index *x = nullptr;
        String why = {};
        CHECK(read_index_text(&a, string_cstr(&a, text), &x, &why));
        if (x) CHECK_EQ(x->declarations[0].visibility, visibility_values[k]);
        lsp_index_free(x);
    }
    arena_free(&a);
}

TEST(lsp_index_reads_completion_keys) {
    // What completion reads (issue #314): a using parameter, a procedure's
    // result and its parameters' types, a scope's implicit names; and a
    // declaration and a scope without them, which read as none.
    Arena a = arena_make();
    Lsp_Index *x = nullptr;
    String why = {};
    CHECK(read_index_text(&a,
                          "{\"files\":[" REFUSED_FILE "],\"declarations\":["
                          "{\"name\":\"Ship\",\"kind\":\"struct\",\"file\":0,\"at\":0,\"range\":[0,9],"
                          "\"display\":\"Ship\"},"
                          "{\"name\":\"steer\",\"kind\":\"procedure\",\"file\":0,\"at\":10,\"range\":[10,60],"
                          "\"display\":\"steer :: (using s: *Ship, n: int) -> *Ship\","
                          "\"parameters\":[\"s: *Ship\",\"n: int\"],\"result\":\"*Ship\",\"result_declaration\":0,"
                          "\"parameter_types\":[0,-1]},"
                          "{\"name\":\"s\",\"kind\":\"parameter\",\"file\":0,\"at\":26,\"range\":[20,34],"
                          "\"display\":\"s: *Ship\",\"type_declaration\":0,\"using\":true}],"
                          "\"scopes\":[{\"file\":0,\"range\":[50,60],\"parent\":-1,\"names\":[],"
                          "\"implicit\":[[\"it\",\"*Ship\",0],[\"it_index\",\"int\",-1]]},"
                          "{\"file\":0,\"range\":[52,58],\"parent\":0,\"names\":[]}]}",
                          &x, &why));
    CHECK_STR(why, "");
    if (!x) {
        arena_free(&a);
        return;
    }
    Lsp_Index_Declaration *ship = &x->declarations[0];
    CHECK(!ship->is_using);
    CHECK_STR(ship->result, "");
    CHECK_EQ(ship->result_declaration, -1);
    CHECK_EQ(ship->parameter_types.count, 0);
    Lsp_Index_Declaration *steer = &x->declarations[1];
    CHECK(!steer->is_using);
    CHECK_STR(steer->result, "*Ship");
    CHECK_EQ(steer->result_declaration, 0);
    CHECK_EQ(steer->parameter_types.count, 2);
    if (steer->parameter_types.count == 2) {
        CHECK_EQ(steer->parameter_types[0], 0);
        CHECK_EQ(steer->parameter_types[1], -1);
    }
    CHECK(x->declarations[2].is_using);
    Lsp_Index_Scope *scope = &x->scopes[0];
    CHECK_EQ(scope->implicit.count, 2);
    if (scope->implicit.count == 2) {
        CHECK_STR(scope->implicit[0].name, "it");
        CHECK_STR(scope->implicit[0].type, "*Ship");
        CHECK_EQ(scope->implicit[0].declaration, 0);
        CHECK_STR(scope->implicit[1].name, "it_index");
        CHECK_STR(scope->implicit[1].type, "int");
        CHECK_EQ(scope->implicit[1].declaration, -1);
    }
    CHECK_EQ(x->scopes[1].implicit.count, 0);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_index_refuses_completion_keys) {
    // Three declarations, the first a procedure of two parameters.
#define COMPLETION_DECLARATION \
    "{\"name\":\"d\",\"kind\":\"struct\",\"file\":0,\"at\":0,\"range\":[0,1],\"display\":\"d\"}"
#define COMPLETION_PROCEDURE(KEYS)                                                                                 \
    "{\"files\":[" REFUSED_FILE "],\"declarations\":[{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":0," \
    "\"range\":[0,9],\"display\":\"f :: (a: d, b: int)\",\"parameters\":[\"a: d\",\"b: int\"]," KEYS "},"          \
    COMPLETION_DECLARATION "," COMPLETION_DECLARATION "]}"
    check_refused(COMPLETION_PROCEDURE("\"parameter_types\":[0]"),
                  "declarations[0].parameter_types must have one per parameter");
    check_refused(COMPLETION_PROCEDURE("\"parameter_types\":[7,-1]"),
                  "declarations[0].parameter_types[0] names declaration 7 of 3");
    check_refused(COMPLETION_PROCEDURE("\"parameter_types\":[0,\"d\"]"),
                  "declarations[0].parameter_types[1] must be a whole number");
    check_refused(COMPLETION_PROCEDURE("\"parameter_types\":7"), "declarations[0].parameter_types must be a list");
    check_refused(COMPLETION_PROCEDURE("\"result_declaration\":9"),
                  "declarations[0].result_declaration must name one of the 3 declarations");
    check_refused(COMPLETION_PROCEDURE("\"result\":1"), "declarations[0].result must be a string");
    check_refused(COMPLETION_PROCEDURE("\"using\":1"), "declarations[0].using must be true or false");
    // A scope's implicit name: not a list of three, a type that isn't a
    // string, a declaration out of range.
    check_refused("{\"files\":[" REFUSED_FILE "],\"scopes\":[{\"file\":0,\"range\":[0,1],\"parent\":-1,\"names\":[],"
                  "\"implicit\":[[\"it\"]]}]}",
                  "scopes[0].implicit[0] must be [name, type, declaration]");
    check_refused("{\"files\":[" REFUSED_FILE "],\"scopes\":[{\"file\":0,\"range\":[0,1],\"parent\":-1,\"names\":[],"
                  "\"implicit\":[[\"it\",5,-1]]}]}",
                  "scopes[0].implicit[0] must be [name, type, declaration]");
    check_refused("{\"files\":[" REFUSED_FILE "],\"declarations\":[" COMPLETION_DECLARATION "],"
                  "\"scopes\":[{\"file\":0,\"range\":[0,1],\"parent\":-1,\"names\":[],"
                  "\"implicit\":[[\"it\",\"d\",1]]}]}",
                  "scopes[0].implicit[0] names declaration 1 of 1");
    check_refused("{\"files\":[" REFUSED_FILE "],\"scopes\":[{\"file\":0,\"range\":[0,1],\"parent\":-1,\"names\":[],"
                  "\"implicit\":{}}]}",
                  "scopes[0].implicit must be a list");
#undef COMPLETION_PROCEDURE
#undef COMPLETION_DECLARATION
}

#undef REFUSED_FILE
