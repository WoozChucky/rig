// test_lsp_navigation.cpp: what rig lsp's questions about the code read in
// one program's index (src/lsp_navigation.h, issue #313), apart from the
// server: what is at an offset, a name, a string or the smallest typed
// expression, with a cursor just past a name meaning it or not; a
// declaration known by its name's place; where type definition goes from
// each kind of declaration, and a named import's module; whether edits
// since a check left a range untouched, and whether a name is still whole
// in the text now; the workspace's subsequence match; the protocol's
// symbol kinds; hover's text, as Markdown and as plain text; places joined,
// sorted and each once; and the answers' JSON, document symbols nested and
// flat. Then the requests through the server (src/lsp.cpp), with
// test_lsp_checks.cpp's stand-in child answering the indexes the tests
// write: the first of a file's programs whose index still maps it and has
// something at the place answers; places move with the edits since, a
// cursor just past a name means it after an edit there, and a name edited
// since, or typed since, has no answer; a read-only file's places come
// from its text on the disk, while that is the text its index read; a
// named import's definition is its module's file; positions are UTF-16, or
// UTF-8 when the client takes it, past a byte-order mark a file on the disk
// has; a request before any check has answered isn't held for one; and
// params that aren't a place.
// References join every program's index, each place once, a dependent one
// too, each program's through its own edits since, a stale one adding
// nothing, and read each closed file once; highlights are one file's. A
// file's symbols are its first program's that holds its text now, each
// still there through the edits since, a member left out with its parent;
// the workspace's are every program's, each declaration once.

#include "test.h"

#include "../../src/lsp_navigation.h"

// The `navigation` session's program (the plan's Fact 5): main.rig, file 0,
// and world.rig, file 1, project files; Basic's module.rig, file 2,
// read-only, which the #import names.
static const char *const NAV_MAIN =
    "#import \"Basic\";\n"
    "#load \"world.rig\";\n"
    "\n"
    "// A colour.\n"
    "Color :: enum { RED; GREEN; }\n"
    "\n"
    "// A point\n"
    "// in space.\n"
    "Vec2 :: struct {\n"
    "    x: float32;\n"
    "    y: float32;\n"
    "}\n"
    "\n"
    "length :: (v: Vec2) -> float32 {\n"
    "    return v.x + v.y;\n"
    "}\n"
    "\n"
    "main :: () {\n"
    "    v := Vec2.{x = 1, y = 2};\n"
    "    c: Color = .GREEN;\n"
    "    n := length(v);\n"
    "    w := make_world();\n"
    "    print(\"% % %\\n\", w.size, n, c);\n"
    "}\n";

static const char *const NAV_WORLD =
    "// The world.\n"
    "World :: struct { size: int; }\n"
    "\n"
    "make_world :: () -> World { return World.{size = 1}; }\n";

// The byte offset of the 0-based line and column `line`, `col` (both texts
// are ASCII, so a column is a byte) of `text`, through rig_offset.
static s64 nav_offset(const char *text, s32 line, s32 col) {
    return rig_offset(str(text), line + 1, col + 1);
}

// The index of NAV_MAIN and NAV_WORLD as rig lsp-check writes it, every
// M(L,C) an offset in main.rig and every W(L,C) one in world.rig. Its
// declarations' ids, in order: Color 0, RED 1, GREEN 2, Vec2 3, x 4, y 5,
// length 6, its parameter v 7, main 8, its locals v 9, c 10, n 11 and w 12,
// World 13, size 14, make_world 15.
static const char *const NAV_INDEX =
    "{\"files\":["
    "{\"path\":\"/proj/main.rig\",\"project\":true,\"hash\":\"0000000000000001\",\"module\":0},"
    "{\"path\":\"/proj/world.rig\",\"project\":true,\"hash\":\"0000000000000002\",\"module\":0},"
    "{\"path\":\"/rig/modules/Basic/module.rig\",\"project\":false,\"hash\":\"0000000000000003\",\"module\":1}],"
    "\"modules\":[{\"name\":\"\",\"file\":-1,\"imports\":[1]},{\"name\":\"Basic\",\"file\":2,\"imports\":[]}],"
    "\"declarations\":["
    "{\"name\":\"Color\",\"kind\":\"enum\",\"file\":0,\"at\":M(4,0),\"range\":[M(4,0),M(4,29)],"
    "\"visibility\":\"module\",\"display\":\"Color :: enum { RED; GREEN; }\",\"comment\":[M(3,0),M(3,12)],"
    "\"members\":[1,2]},"
    "{\"name\":\"RED\",\"kind\":\"enum member\",\"file\":0,\"at\":M(4,16),\"range\":[M(4,16),M(4,20)],"
    "\"display\":\"Color.RED\"},"
    "{\"name\":\"GREEN\",\"kind\":\"enum member\",\"file\":0,\"at\":M(4,21),\"range\":[M(4,21),M(4,27)],"
    "\"display\":\"Color.GREEN\"},"
    "{\"name\":\"Vec2\",\"kind\":\"struct\",\"file\":0,\"at\":M(8,0),\"range\":[M(8,0),M(11,1)],"
    "\"visibility\":\"module\",\"display\":\"Vec2 :: struct { x: float32; y: float32; }\","
    "\"comment\":[M(6,0),M(7,13)],\"members\":[4,5]},"
    "{\"name\":\"x\",\"kind\":\"field\",\"file\":0,\"at\":M(9,4),\"range\":[M(9,4),M(9,15)],\"display\":\"x: float32\"},"
    "{\"name\":\"y\",\"kind\":\"field\",\"file\":0,\"at\":M(10,4),\"range\":[M(10,4),M(10,15)],"
    "\"display\":\"y: float32\"},"
    "{\"name\":\"length\",\"kind\":\"procedure\",\"file\":0,\"at\":M(13,0),\"range\":[M(13,0),M(15,1)],"
    "\"visibility\":\"module\",\"display\":\"length :: (v: Vec2) -> float32\",\"parameters\":[\"v: Vec2\"]},"
    "{\"name\":\"v\",\"kind\":\"parameter\",\"file\":0,\"at\":M(13,11),\"range\":[M(13,11),M(13,18)],"
    "\"display\":\"v: Vec2\",\"type_declaration\":3},"
    "{\"name\":\"main\",\"kind\":\"procedure\",\"file\":0,\"at\":M(17,0),\"range\":[M(17,0),M(23,1)],"
    "\"visibility\":\"module\",\"display\":\"main :: ()\"},"
    "{\"name\":\"v\",\"kind\":\"local\",\"file\":0,\"at\":M(18,4),\"range\":[M(18,4),M(18,28)],"
    "\"display\":\"v: Vec2\",\"type_declaration\":3,\"inferred\":\"Vec2\"},"
    "{\"name\":\"c\",\"kind\":\"local\",\"file\":0,\"at\":M(19,4),\"range\":[M(19,4),M(19,21)],"
    "\"display\":\"c: Color\",\"type_declaration\":0},"
    "{\"name\":\"n\",\"kind\":\"local\",\"file\":0,\"at\":M(20,4),\"range\":[M(20,4),M(20,18)],"
    "\"display\":\"n: float32\",\"inferred\":\"float32\"},"
    "{\"name\":\"w\",\"kind\":\"local\",\"file\":0,\"at\":M(21,4),\"range\":[M(21,4),M(21,21)],"
    "\"display\":\"w: World\",\"type_declaration\":13,\"inferred\":\"World\"},"
    "{\"name\":\"World\",\"kind\":\"struct\",\"file\":1,\"at\":W(1,0),\"range\":[W(1,0),W(1,30)],"
    "\"visibility\":\"module\",\"display\":\"World :: struct { size: int; }\",\"comment\":[W(0,0),W(0,13)],"
    "\"members\":[14]},"
    "{\"name\":\"size\",\"kind\":\"field\",\"file\":1,\"at\":W(1,18),\"range\":[W(1,18),W(1,28)],"
    "\"display\":\"size: int\"},"
    "{\"name\":\"make_world\",\"kind\":\"procedure\",\"file\":1,\"at\":W(3,0),\"range\":[W(3,0),W(3,54)],"
    "\"visibility\":\"module\",\"display\":\"make_world :: () -> World\"}],"
    "\"references\":["
    "[0,M(13,14),4,3],[0,M(18,9),4,3],"
    "[0,M(14,11),1,7],[0,M(14,17),1,7],[0,M(14,13),1,4],[0,M(18,15),1,4],[0,M(14,19),1,5],[0,M(18,22),1,5],"
    "[0,M(19,7),5,0],[0,M(19,16),5,2],[0,M(20,9),6,6],[0,M(20,16),1,9],[0,M(21,9),10,15],"
    "[0,M(22,21),1,12],[0,M(22,23),4,14],[0,M(22,29),1,11],[0,M(22,32),1,10],"
    "[1,W(3,20),5,13],[1,W(3,35),5,13],[1,W(3,42),4,14]],"
    "\"strings\":[[0,M(0,8),7,2],[0,M(1,6),11,1]],"
    "\"types\":[[0,M(14,11),M(14,14),\"float32\"],[0,M(14,17),M(14,20),\"float32\"],"
    "[0,M(20,9),M(20,18),\"float32\"],[0,M(21,9),M(21,21),\"World\",13],[0,M(22,21),M(22,27),\"int\"]]}";

// `text`, JSON, read as an index, or null after a failed check.
static Lsp_Index *nav_read(Arena *a, String text) {
    Json *j = nullptr;
    String why = {};
    Lsp_Index *x = nullptr;
    CHECK(json_parse(a, text, &j, &why) && lsp_index_read(a, j, &x, &why));
    CHECK_STR(why, "");
    return x;
}

// NAV_INDEX with its places made offsets, read.
static Lsp_Index *nav_index(Arena *a) {
    Array<u8> out = {};
    for (const char *p = NAV_INDEX; *p; p++) {
        if ((*p == 'M' || *p == 'W') && p[1] == '(') {
            const char *text = *p == 'M' ? NAV_MAIN : NAV_WORLD;
            char *end = nullptr;
            long line = strtol(p + 2, &end, 10);
            long col = strtol(end + 1, &end, 10);
            String n = string_printf(a, "%lld", (long long)nav_offset(text, (s32)line, (s32)col));
            for (s64 k = 0; k < n.count; k++) array_add(&out, n.data[k]);
            p = end;  // the ')'
            continue;
        }
        array_add(&out, (u8)*p);
    }
    String text = string_copy(a, String{out.data, out.count});
    array_free(&out);
    return nav_read(a, text);
}

// The declaration named `name` in `x`, the first of that name.
static s32 nav_declaration(const Lsp_Index *x, const char *name) {
    for (s64 i = 0; i < x->declarations.count; i++) {
        if (string_eq(x->declarations[i].name, str(name))) return (s32)i;
    }
    return -1;
}

TEST(lsp_index_at_names) {
    Arena a = arena_make();
    Lsp_Index *x = nav_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    s32 vec2 = nav_declaration(x, "Vec2");
    // Inside `Vec2` in the literal: the reference, the name its range.
    Lsp_Hit h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 18, 10), false);
    CHECK_EQ(h.kind, LSP_HIT_REFERENCE);
    CHECK_EQ(h.declaration, vec2);
    CHECK_EQ(h.start, nav_offset(NAV_MAIN, 18, 9));
    CHECK_EQ(h.end, nav_offset(NAV_MAIN, 18, 13));
    CHECK_EQ(x->references[h.entry].at, h.start);

    // Just past it, on the '.': nothing for a hover, the name for a cursor.
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 18, 13), false);
    CHECK_EQ(h.kind, LSP_HIT_NONE);
    CHECK_EQ(h.entry, -1);
    CHECK_EQ(h.declaration, -1);
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 18, 13), true);
    CHECK_EQ(h.kind, LSP_HIT_REFERENCE);
    CHECK_EQ(h.declaration, vec2);

    // Its own name.
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 8, 1), false);
    CHECK_EQ(h.kind, LSP_HIT_DECLARATION);
    CHECK_EQ(h.entry, vec2);
    CHECK_EQ(h.declaration, vec2);
    CHECK_EQ(h.start, nav_offset(NAV_MAIN, 8, 0));
    CHECK_EQ(h.end, nav_offset(NAV_MAIN, 8, 4));

    // Just past it, on the space: nothing for a hover, the declaration for
    // a cursor.
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 8, 4), false);
    CHECK_EQ(h.kind, LSP_HIT_NONE);
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 8, 4), true);
    CHECK_EQ(h.kind, LSP_HIT_DECLARATION);
    CHECK_EQ(h.entry, vec2);
    CHECK_EQ(h.declaration, vec2);
    CHECK_EQ(h.start, nav_offset(NAV_MAIN, 8, 0));
    CHECK_EQ(h.end, nav_offset(NAV_MAIN, 8, 4));

    // Inside `length` in `length(v)`: the name before the call's type
    // around it, the procedure, not float32.
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 20, 10), false);
    CHECK_EQ(h.kind, LSP_HIT_REFERENCE);
    CHECK_EQ(h.declaration, nav_declaration(x, "length"));
    CHECK_EQ(h.start, nav_offset(NAV_MAIN, 20, 9));
    CHECK_EQ(h.end, nav_offset(NAV_MAIN, 20, 15));

    // The #load's string, its quotes included, naming world.rig.
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 1, 8), false);
    CHECK_EQ(h.kind, LSP_HIT_STRING);
    CHECK_EQ(h.declaration, -1);
    CHECK_EQ(h.start, nav_offset(NAV_MAIN, 1, 6));
    CHECK_EQ(h.end, nav_offset(NAV_MAIN, 1, 17));
    if (h.kind == LSP_HIT_STRING) CHECK_EQ(x->strings[h.entry].target, 1);
    // Its closing quote is in it; the ';' after it isn't, for a cursor
    // either: a string has no `touching` end.
    CHECK_EQ(lsp_index_at(x, 0, nav_offset(NAV_MAIN, 1, 16), false).kind, LSP_HIT_STRING);
    CHECK_EQ(lsp_index_at(x, 0, nav_offset(NAV_MAIN, 1, 17), false).kind, LSP_HIT_NONE);
    CHECK_EQ(lsp_index_at(x, 0, nav_offset(NAV_MAIN, 1, 17), true).kind, LSP_HIT_NONE);

    // make_world()'s ')': the call's type, World.
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 21, 20), false);
    CHECK_EQ(h.kind, LSP_HIT_TYPE);
    CHECK_EQ(h.declaration, nav_declaration(x, "World"));
    CHECK_EQ(h.start, nav_offset(NAV_MAIN, 21, 9));
    CHECK_EQ(h.end, nav_offset(NAV_MAIN, 21, 21));
    if (h.kind == LSP_HIT_TYPE) CHECK_STR(x->types[h.entry].type, "World");

    // Its '(': the call's type under the mouse; the procedure for a cursor
    // just past its name.
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 21, 19), false);
    CHECK_EQ(h.kind, LSP_HIT_TYPE);
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 21, 19), true);
    CHECK_EQ(h.kind, LSP_HIT_REFERENCE);
    CHECK_EQ(h.declaration, nav_declaration(x, "make_world"));

    // A keyword is nothing, and so is the end of the file.
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 14, 5), true);
    CHECK_EQ(h.kind, LSP_HIT_NONE);
    h = lsp_index_at(x, 0, (s64)strlen(NAV_MAIN), true);
    CHECK_EQ(h.kind, LSP_HIT_NONE);

    // The other file's names are its own: `size` in world.rig, and at the
    // same offset in main.rig, nothing of world.rig's.
    h = lsp_index_at(x, 1, nav_offset(NAV_WORLD, 3, 43), false);
    CHECK_EQ(h.kind, LSP_HIT_REFERENCE);
    CHECK_EQ(h.declaration, nav_declaration(x, "size"));
    CHECK_EQ(lsp_index_at(x, 0, nav_offset(NAV_WORLD, 3, 43), false).kind, LSP_HIT_NONE);  // a comment
    // make_world's name in world.rig is a comment's byte in main.rig; World
    // in world.rig's `-> World` is RED's name in main.rig; and main.rig's
    // #load string is `struct` in world.rig.
    CHECK_EQ(lsp_index_at(x, 0, nav_offset(NAV_WORLD, 3, 1), false).kind, LSP_HIT_NONE);
    CHECK_EQ(nav_offset(NAV_WORLD, 3, 20), nav_offset(NAV_MAIN, 4, 16));
    h = lsp_index_at(x, 0, nav_offset(NAV_MAIN, 4, 16), false);
    CHECK_EQ(h.kind, LSP_HIT_DECLARATION);
    CHECK_EQ(h.declaration, nav_declaration(x, "RED"));
    CHECK_EQ(lsp_index_at(x, 1, nav_offset(NAV_MAIN, 1, 8), false).kind, LSP_HIT_NONE);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_index_at_innermost_type) {
    Arena a = arena_make();
    Lsp_Index *x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"project\":true,\"hash\":\"0000000000000001\"},"
                                    "{\"path\":\"/p/b.rig\",\"project\":true,\"hash\":\"0000000000000002\"}],"
                                    "\"types\":[[0,10,30,\"A\"],[0,12,20,\"B\"],[0,12,20,\"C\"]]}"));
    if (!x) {
        arena_free(&a);
        return;
    }
    // The inner one, the first of the two the same size.
    Lsp_Hit h = lsp_index_at(x, 0, 15, false);
    CHECK_EQ(h.kind, LSP_HIT_TYPE);
    CHECK_EQ(h.entry, 1);
    CHECK_EQ(h.start, 12);
    CHECK_EQ(h.end, 20);
    // Outside the inner ones, the outer; past all, nothing. A type's end
    // is no name's: `touching` doesn't make it one. Another file has none.
    CHECK_EQ(lsp_index_at(x, 0, 25, false).entry, 0);
    CHECK_EQ(lsp_index_at(x, 0, 30, true).kind, LSP_HIT_NONE);
    CHECK_EQ(lsp_index_at(x, 1, 15, false).kind, LSP_HIT_NONE);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_type_definitions) {
    Arena a = arena_make();
    Lsp_Index *x = nav_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    s32 color = nav_declaration(x, "Color"), vec2 = nav_declaration(x, "Vec2"), world = nav_declaration(x, "World");
    // A struct is its own.
    CHECK_EQ(lsp_type_definition(x, vec2), vec2);
    CHECK_EQ(lsp_type_definition(x, color), color);
    // An enum member's is its enum.
    CHECK_EQ(lsp_enum_of(x, nav_declaration(x, "GREEN")), color);
    CHECK_EQ(lsp_type_definition(x, nav_declaration(x, "GREEN")), color);
    CHECK_EQ(lsp_enum_of(x, vec2), -1);
    // A local's or a parameter's is its type's declaration: w, a World;
    // length's v, a Vec2; n and the field x, float32s, have none.
    CHECK_EQ(lsp_type_definition(x, nav_declaration(x, "w")), world);
    CHECK_EQ(nav_declaration(x, "v"), 7);
    CHECK_EQ(lsp_type_definition(x, nav_declaration(x, "v")), vec2);
    CHECK_EQ(lsp_type_definition(x, nav_declaration(x, "n")), -1);
    CHECK_EQ(lsp_type_definition(x, nav_declaration(x, "x")), -1);
    // A procedure has none.
    CHECK_EQ(lsp_type_definition(x, nav_declaration(x, "length")), -1);
    CHECK_EQ(lsp_module_target(x, nav_declaration(x, "length")), -1);
    lsp_index_free(x);

    // A union is its own; a field's, a global's and a constant's is the
    // struct or union their type is.
    x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"project\":true,\"hash\":\"0000000000000001\"}],"
                         "\"declarations\":["
                         "{\"name\":\"U\",\"kind\":\"union\",\"file\":0,\"at\":0,\"range\":[0,8],\"display\":\"U\"},"
                         "{\"name\":\"S\",\"kind\":\"struct\",\"file\":0,\"at\":10,\"range\":[10,18],\"display\":\"S\"},"
                         "{\"name\":\"f\",\"kind\":\"field\",\"file\":0,\"at\":12,\"range\":[12,16],\"display\":\"f: U\","
                         "\"type_declaration\":0},"
                         "{\"name\":\"g\",\"kind\":\"global\",\"file\":0,\"at\":20,\"range\":[20,28],\"display\":\"g: S\","
                         "\"type_declaration\":1},"
                         "{\"name\":\"k\",\"kind\":\"constant\",\"file\":0,\"at\":30,\"range\":[30,38],"
                         "\"display\":\"k: U\",\"type_declaration\":0}]}"));
    if (x) {
        CHECK_EQ(lsp_type_definition(x, 0), 0);
        CHECK_EQ(lsp_type_definition(x, 2), 0);
        CHECK_EQ(lsp_type_definition(x, 3), 1);
        CHECK_EQ(lsp_type_definition(x, 4), 0);
        lsp_index_free(x);
    }

    // A named import's module: the string in its range names module.rig. A
    // module whose range holds no string (the index's own doing) has none:
    // not one before it, one that starts in it and ends past it, or one
    // after it. A string in another file at the same offsets isn't its.
    x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/main.rig\",\"project\":true,\"hash\":\"0000000000000001\"},"
                         "{\"path\":\"/m/json/module.rig\",\"project\":false,\"hash\":\"0000000000000002\"}],"
                         "\"declarations\":["
                         "{\"name\":\"J\",\"kind\":\"module\",\"file\":0,\"at\":0,\"range\":[0,18],"
                         "\"visibility\":\"file\",\"display\":\"J :: #import \\\"json\\\"\"},"
                         "{\"name\":\"K\",\"kind\":\"module\",\"file\":0,\"at\":20,\"range\":[20,30],"
                         "\"visibility\":\"file\",\"display\":\"K :: #import \\\"x\\\"\"},"
                         "{\"name\":\"L\",\"kind\":\"module\",\"file\":1,\"at\":0,\"range\":[0,18],"
                         "\"display\":\"L :: #import \\\"y\\\"\"}],"
                         "\"strings\":[[0,12,6,1],[0,26,6,1],[0,34,7,1]]}"));
    if (x) {
        CHECK_EQ(lsp_module_target(x, 0), 1);
        CHECK_EQ(lsp_module_target(x, 1), -1);
        CHECK_EQ(lsp_module_target(x, 2), -1);
        // A module is no type.
        CHECK_EQ(lsp_type_definition(x, 0), -1);
        lsp_index_free(x);
    }
    arena_free(&a);
}

TEST(lsp_declaration_named) {
    Arena a = arena_make();
    Lsp_Index *x = nav_index(&a);
    if (!x) {
        arena_free(&a);
        return;
    }
    s64 at = nav_offset(NAV_MAIN, 8, 0);
    CHECK_EQ(lsp_declaration_named(x, 0, at), nav_declaration(x, "Vec2"));
    CHECK_EQ(lsp_declaration_named(x, 0, at + 1), -1);
    // The file counts: World is at (1,0) of world.rig, not of main.rig.
    CHECK_EQ(lsp_declaration_named(x, 1, nav_offset(NAV_WORLD, 1, 0)), nav_declaration(x, "World"));
    CHECK_EQ(lsp_declaration_named(x, 0, nav_offset(NAV_WORLD, 1, 0)), -1);
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_unchecked_at) {
    // An #if branch not taken, [10, 20) of file 0, holds 10 to 19; a
    // generic's body with no instance, [30, 40), is no such branch; nor is
    // the same range of file 1.
    Arena a = arena_make();
    Lsp_Index *x = nav_read(&a, str("{\"files\":[{\"path\":\"/p/a.rig\",\"hash\":\"0000000000000001\",\"project\":true},"
                                    "{\"path\":\"/p/b.rig\",\"hash\":\"0000000000000002\",\"project\":true}],"
                                    "\"unchecked\":[{\"file\":0,\"range\":[10,20],\"why\":\"if\"},"
                                    "{\"file\":0,\"range\":[30,40],\"why\":\"generic\"}]}"));
    if (!x) {
        arena_free(&a);
        return;
    }
    CHECK(!lsp_unchecked_at(x, 0, 9));
    CHECK(lsp_unchecked_at(x, 0, 10));
    CHECK(lsp_unchecked_at(x, 0, 19));
    CHECK(!lsp_unchecked_at(x, 0, 20));
    CHECK(!lsp_unchecked_at(x, 0, 35));
    CHECK(!lsp_unchecked_at(x, 1, 15));
    lsp_index_free(x);
    arena_free(&a);
}

TEST(lsp_edits_untouched) {
    // One edit each, against [10, 20).
    struct One {
        Lsp_Edit edit;
        bool untouched;
    };
    One ones[] = {
        {{10, 10, 3}, true},   // an insert at its start
        {{20, 20, 3}, true},   // an insert at its end
        {{0, 5, 1}, true},     // an edit before it
        {{25, 30, 0}, true},   // an edit after it
        {{5, 10, 0}, true},    // an edit that ends at its start
        {{20, 25, 9}, true},   // one that starts at its end
        {{15, 15, 1}, false},  // an insert inside it
        {{18, 22, 0}, false},  // an edit across its end
        {{5, 12, 2}, false},   // an edit across its start
        {{12, 14, 2}, false},  // bytes inside it replaced, its length the same
        {{0, 30, 30}, false},  // all of it replaced
    };
    for (s64 i = 0; i < (s64)(sizeof ones / sizeof ones[0]); i++) {
        CHECK_EQ(lsp_edits_untouched(&ones[i].edit, 1, 10, 20), ones[i].untouched);
    }
    // The range is carried through the edits in turn: an insert of 3 at 0
    // moves it to [13, 23), and an insert at 13 is then at its start.
    Lsp_Edit two[] = {{0, 0, 3}, {13, 13, 2}};
    CHECK(lsp_edits_untouched(two, 2, 10, 20));
    // ... while at 14 it is inside it.
    two[1] = {14, 14, 2};
    CHECK(!lsp_edits_untouched(two, 2, 10, 20));
    // An edit at 15 after one that removed [0, 10) is at the range's 25,
    // past its end, now [0, 10).
    Lsp_Edit removed[] = {{0, 10, 0}, {15, 15, 1}};
    CHECK(lsp_edits_untouched(removed, 2, 10, 20));
    // No edits: untouched. An empty range is carried as its start, the
    // byte after it, as lsp_edits_map has it: an insert at it or an edit
    // that ends at it moves it, but bytes replaced from it on take it away.
    CHECK(lsp_edits_untouched(nullptr, 0, 10, 20));
    Lsp_Edit at[] = {{10, 10, 4}};
    CHECK(lsp_edits_untouched(at, 1, 10, 10));
    Lsp_Edit ending[] = {{5, 10, 0}};
    CHECK(lsp_edits_untouched(ending, 1, 10, 10));
    Lsp_Edit around[] = {{8, 12, 0}};
    CHECK(!lsp_edits_untouched(around, 1, 10, 10));
    Lsp_Edit from[] = {{10, 15, 0}};
    CHECK(!lsp_edits_untouched(from, 1, 10, 10));
    // ... the same answers lsp_edits_map gives.
    const Lsp_Edit *edits[] = {at, ending, around, from};
    for (s64 i = 0; i < 4; i++) {
        s64 s = 10, t = 10;
        CHECK_EQ(lsp_edits_map(edits[i], 1, &s, &t), lsp_edits_untouched(edits[i], 1, 10, 10));
    }
}

TEST(lsp_whole_name) {
    String text = str("  lengthx(v)");
    CHECK(!lsp_whole_name(text, 2, 8));  // `x` follows
    CHECK(lsp_whole_name(text, 2, 9));
    CHECK(!lsp_whole_name(text, 3, 9));  // `l` before it
    CHECK(lsp_whole_name(text, 10, 11)); // `v`, between ( and )
    CHECK(lsp_whole_name(text, 0, 0));
    CHECK(lsp_whole_name(text, 12, 12));  // the end
    CHECK(!lsp_whole_name(text, 5, 40));  // past the end
    CHECK(!lsp_whole_name(text, -1, 2));
    CHECK(!lsp_whole_name(text, 6, 5));
    // A name at the text's start and end has no byte around it.
    CHECK(lsp_whole_name(str("abc"), 0, 3));
    CHECK(!lsp_whole_name(str("ab_"), 0, 2));
    CHECK(!lsp_whole_name(str("9ab"), 1, 3));
}

TEST(lsp_matching) {
    CHECK(lsp_matches(str("Vec2"), str("vec")));
    CHECK(lsp_matches(str("make_world"), str("mw")));
    CHECK(lsp_matches(str("main"), str("MN")));
    CHECK(lsp_matches(str("x"), str("")));
    CHECK(lsp_matches(str("Json_Value"), str("jv")));
    CHECK(lsp_matches(str("Vec2"), str("Vec2")));
    CHECK(!lsp_matches(str("main"), str("nm")));
    CHECK(!lsp_matches(str("Vec2"), str("vec3")));
    CHECK(!lsp_matches(str(""), str("a")));
    // Case folds ASCII letters alone: '_' and '\x7f' are themselves.
    CHECK(!lsp_matches(str("a_b"), str("a\x7f")));
}

TEST(lsp_symbol_kinds) {
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_PROCEDURE), 12);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_STRUCT), 23);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_UNION), 23);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_ENUM), 10);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_ENUM_MEMBER), 22);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_FIELD), 8);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_CONSTANT), 14);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_GLOBAL), 13);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_LOCAL), 13);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_PARAMETER), 13);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_MODULE), 2);
    CHECK_EQ(lsp_symbol_kind(LSP_DECL_LIBRARY), 4);
}

TEST(lsp_hover_values) {
    Arena a = arena_make();
    String code = str("Vec2 :: struct { x: float32; y: float32; }");
    CHECK_STR(lsp_hover_value(&a, code, str("A point\nin space."), true),
              "```rig\nVec2 :: struct { x: float32; y: float32; }\n```\n\nA point\nin space.");
    CHECK_STR(lsp_hover_value(&a, code, str("A point\nin space."), false),
              "Vec2 :: struct { x: float32; y: float32; }\n\nA point\nin space.");
    CHECK_STR(lsp_hover_value(&a, code, {}, true), "```rig\nVec2 :: struct { x: float32; y: float32; }\n```");
    CHECK_STR(lsp_hover_value(&a, code, {}, false), "Vec2 :: struct { x: float32; y: float32; }");

    // The Hover, its kind as the value was made.
    Json_Writer w = {};
    lsp_write_hover(&w, str("```rig\nWorld\n```"), true, {21, 9}, {21, 21});
    CHECK_STR(json_take(&a, &w), "{\"contents\":{\"kind\":\"markdown\",\"value\":\"```rig\\nWorld\\n```\"},\"range\":"
                                "{\"start\":{\"line\":21,\"character\":9},\"end\":{\"line\":21,\"character\":21}}}");
    lsp_write_hover(&w, str("World"), false, {0, 0}, {0, 5});
    CHECK_STR(json_take(&a, &w), "{\"contents\":{\"kind\":\"plaintext\",\"value\":\"World\"},\"range\":"
                                "{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":0,\"character\":5}}}");
    arena_free(&a);
}

TEST(lsp_locations_joined) {
    Arena a = arena_make();
    Array<Lsp_Location> ls = {};
    array_add(&ls, Lsp_Location{str("b"), str("file:///b"), {3, 1}, {3, 4}});
    array_add(&ls, Lsp_Location{str("a"), str("file:///a"), {3, 1}, {3, 4}});
    array_add(&ls, Lsp_Location{str("b"), str("file:///b"), {3, 1}, {3, 4}});
    array_add(&ls, Lsp_Location{str("a"), str("file:///a"), {1, 7}, {1, 8}});
    lsp_locations_join(&ls);
    CHECK_EQ(ls.count, 3);
    if (ls.count == 3) {
        CHECK_STR(ls[0].key, "a");
        CHECK_EQ(ls[0].start.line, 1);
        CHECK_STR(ls[1].key, "a");
        CHECK_EQ(ls[1].start.line, 3);
        CHECK_STR(ls[2].key, "b");
    }
    array_free(&ls);

    // By key byte by byte, a shorter one first; then the end decides; one
    // place is no join; none is none.
    array_add(&ls, Lsp_Location{str("ab"), {}, {0, 0}, {0, 2}});
    array_add(&ls, Lsp_Location{str("a"), {}, {0, 0}, {0, 3}});
    array_add(&ls, Lsp_Location{str("a"), {}, {0, 0}, {0, 1}});
    array_add(&ls, Lsp_Location{str("B"), {}, {0, 0}, {0, 1}});
    lsp_locations_join(&ls);
    CHECK_EQ(ls.count, 4);
    if (ls.count == 4) {
        CHECK_STR(ls[0].key, "B");
        CHECK_STR(ls[1].key, "a");
        CHECK_EQ(ls[1].end.character, 1);
        CHECK_STR(ls[2].key, "a");
        CHECK_EQ(ls[2].end.character, 3);
        CHECK_STR(ls[3].key, "ab");
    }
    ls.count = 1;
    lsp_locations_join(&ls);
    CHECK_EQ(ls.count, 1);
    ls.count = 0;
    lsp_locations_join(&ls);
    CHECK_EQ(ls.count, 0);
    array_free(&ls);

    // A Location, and highlights: the ranges alone.
    Json_Writer w = {};
    Lsp_Location l = {str("k"), str("file:///p/main.rig"), {8, 0}, {8, 4}};
    lsp_write_location(&w, &l);
    CHECK_STR(json_take(&a, &w), "{\"uri\":\"file:///p/main.rig\",\"range\":{\"start\":{\"line\":8,\"character\":0},"
                                "\"end\":{\"line\":8,\"character\":4}}}");
    array_add(&ls, l);
    array_add(&ls, Lsp_Location{str("k"), str("file:///p/main.rig"), {14, 11}, {14, 12}});
    lsp_write_highlights(&w, ls);
    CHECK_STR(json_take(&a, &w), "[{\"range\":{\"start\":{\"line\":8,\"character\":0},\"end\":{\"line\":8,\"character\":4}}},"
                                "{\"range\":{\"start\":{\"line\":14,\"character\":11},\"end\":{\"line\":14,"
                                "\"character\":12}}}]");
    ls.count = 0;
    lsp_write_highlights(&w, ls);
    CHECK_STR(json_take(&a, &w), "[]");
    array_free(&ls);
    arena_free(&a);
}

// The range (l1,c1)-(l2,c2) as lsp_write_range writes it, in the arena.
static const char *nav_range(Arena *a, s64 l1, s64 c1, s64 l2, s64 c2) {
    String r = string_printf(a, "{\"start\":{\"line\":%lld,\"character\":%lld},\"end\":{\"line\":%lld,\"character\":%lld}}",
                             (long long)l1, (long long)c1, (long long)l2, (long long)c2);
    return (const char *)r.data;
}

TEST(lsp_symbols_written) {
    Arena a = arena_make();
    String uri = str("file:///p/main.rig");
    Array<Lsp_Symbol> ss = {};
    array_add(&ss, Lsp_Symbol{str("Color"), 10, uri, {4, 0}, {4, 29}, {4, 0}, {4, 5}, -1});
    array_add(&ss, Lsp_Symbol{str("RED"), 22, uri, {4, 16}, {4, 20}, {4, 16}, {4, 19}, 0});
    array_add(&ss, Lsp_Symbol{str("GREEN"), 22, uri, {4, 21}, {4, 27}, {4, 21}, {4, 26}, 0});
    array_add(&ss, Lsp_Symbol{str("Vec2"), 23, uri, {8, 0}, {11, 1}, {8, 0}, {8, 4}, -1});

    Json_Writer w = {};
    lsp_write_document_symbols(&w, ss, true);
    String expected = string_printf(
        &a,
        "[{\"name\":\"Color\",\"kind\":10,\"range\":%s,\"selectionRange\":%s,\"children\":["
        "{\"name\":\"RED\",\"kind\":22,\"range\":%s,\"selectionRange\":%s},"
        "{\"name\":\"GREEN\",\"kind\":22,\"range\":%s,\"selectionRange\":%s}]},"
        "{\"name\":\"Vec2\",\"kind\":23,\"range\":%s,\"selectionRange\":%s}]",
        nav_range(&a, 4, 0, 4, 29), nav_range(&a, 4, 0, 4, 5), nav_range(&a, 4, 16, 4, 20),
        nav_range(&a, 4, 16, 4, 19), nav_range(&a, 4, 21, 4, 27), nav_range(&a, 4, 21, 4, 26),
        nav_range(&a, 8, 0, 11, 1), nav_range(&a, 8, 0, 8, 4));
    CHECK_STR(json_take(&a, &w), string_cstr(&a, expected));

    // Flat: four SymbolInformations, the whole ranges, the members with
    // their enum's name.
    lsp_write_document_symbols(&w, ss, false);
    expected = string_printf(
        &a,
        "[{\"name\":\"Color\",\"kind\":10,\"location\":{\"uri\":\"file:///p/main.rig\",\"range\":%s}},"
        "{\"name\":\"RED\",\"kind\":22,\"location\":{\"uri\":\"file:///p/main.rig\",\"range\":%s},"
        "\"containerName\":\"Color\"},"
        "{\"name\":\"GREEN\",\"kind\":22,\"location\":{\"uri\":\"file:///p/main.rig\",\"range\":%s},"
        "\"containerName\":\"Color\"},"
        "{\"name\":\"Vec2\",\"kind\":23,\"location\":{\"uri\":\"file:///p/main.rig\",\"range\":%s}}]",
        nav_range(&a, 4, 0, 4, 29), nav_range(&a, 4, 16, 4, 20), nav_range(&a, 4, 21, 4, 27),
        nav_range(&a, 8, 0, 11, 1));
    CHECK_STR(json_take(&a, &w), string_cstr(&a, expected));

    // A child's own children nest under it, a level deeper.
    array_add(&ss, Lsp_Symbol{str("Inner"), 23, uri, {12, 0}, {12, 9}, {12, 0}, {12, 5}, 3});
    array_add(&ss, Lsp_Symbol{str("deep"), 8, uri, {12, 2}, {12, 4}, {12, 2}, {12, 4}, 4});
    lsp_write_document_symbols(&w, ss, true);
    String nested = json_take(&a, &w);
    String tail = string_printf(
        &a,
        "{\"name\":\"Vec2\",\"kind\":23,\"range\":%s,\"selectionRange\":%s,\"children\":["
        "{\"name\":\"Inner\",\"kind\":23,\"range\":%s,\"selectionRange\":%s,\"children\":["
        "{\"name\":\"deep\",\"kind\":8,\"range\":%s,\"selectionRange\":%s}]}]}]",
        nav_range(&a, 8, 0, 11, 1), nav_range(&a, 8, 0, 8, 4), nav_range(&a, 12, 0, 12, 9),
        nav_range(&a, 12, 0, 12, 5), nav_range(&a, 12, 2, 12, 4), nav_range(&a, 12, 2, 12, 4));
    CHECK(nested.count >= tail.count &&
          string_eq(string_slice(nested, nested.count - tail.count, tail.count), tail));

    // None: an empty list, either way.
    ss.count = 0;
    lsp_write_document_symbols(&w, ss, true);
    CHECK_STR(json_take(&a, &w), "[]");
    lsp_write_document_symbols(&w, ss, false);
    CHECK_STR(json_take(&a, &w), "[]");

    // The workspace's: each at its name, no container.
    array_add(&ss, Lsp_Symbol{str("Vec2"), 23, uri, {8, 0}, {11, 1}, {8, 0}, {8, 4}, -1});
    array_add(&ss, Lsp_Symbol{str("f"), 12, str("file:///p/shared.rig"), {1, 0}, {1, 10}, {1, 0}, {1, 1}, -1});
    lsp_write_workspace_symbols(&w, ss);
    expected = string_printf(&a,
                             "[{\"name\":\"Vec2\",\"kind\":23,\"location\":{\"uri\":\"file:///p/main.rig\",\"range\":%s}},"
                             "{\"name\":\"f\",\"kind\":12,\"location\":{\"uri\":\"file:///p/shared.rig\",\"range\":%s}}]",
                             nav_range(&a, 8, 0, 8, 4), nav_range(&a, 1, 0, 1, 1));
    CHECK_STR(json_take(&a, &w), string_cstr(&a, expected));
    array_free(&ss);
    arena_free(&a);
}

// ---------------------------------------------------------------------------
// The requests, through the server (lsp.cpp's lsp_hover, lsp_definition),
// with test_lsp_checks.cpp's stand-in child in mode index, which answers the
// indexes the tests write

// A request textDocument/METHOD, `id`, at the editor's (line, character) of
// the file at `path`.
static String nav_request(Arena *a, s64 id, const char *method, String path, s64 line, s64 character) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"method\":\"textDocument/%s\",\"params\":{\"textDocument\":"
                         "{\"uri\":\"" STR_FMT "\"},\"position\":{\"line\":%lld,\"character\":%lld}}}",
                         (long long)id, method, STR_ARG(lsp_uri_from_path(a, path)), (long long)line,
                         (long long)character);
}

// What the server writes when it handles `message` now, a body a line, as
// a C string: whatever it wrote before is dropped first.
static const char *nav_ask(Checks_Test *t, String message) {
    checks_bodies(t);
    lsp_handle(t->server, message, lsp_milliseconds());
    return string_cstr(&t->arena, checks_bodies(t));
}

// The answer to request `id`, its result `result` (JSON), its line break
// included.
static const char *nav_answer(Checks_Test *t, s64 id, String result) {
    return string_cstr(&t->arena, string_printf(&t->arena, "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"result\":" STR_FMT "}\n",
                                                (long long)id, STR_ARG(result)));
}

// A plain-text Hover of `value` at (l1,c1)-(l2,c2), as a result: the
// server's tests' client takes no Markdown.
static String nav_hover(Checks_Test *t, const char *value, s64 l1, s64 c1, s64 l2, s64 c2) {
    Json_Writer w = {};
    lsp_write_hover(&w, str(value), false, {l1, c1}, {l2, c2});
    return json_take(&t->arena, &w);
}

// A Location in the file at `path`, (l1,c1)-(l2,c2), as a result.
static String nav_location(Checks_Test *t, String path, s64 l1, s64 c1, s64 l2, s64 c2) {
    Json_Writer w = {};
    Lsp_Location l = {{}, lsp_uri_from_path(&t->arena, path), {l1, c1}, {l2, c2}};
    lsp_write_location(&w, &l);
    return json_take(&t->arena, &w);
}

// The place (l1,c1)-(l2,c2) in the file at `path`.
static Lsp_Location nav_place(Checks_Test *t, String path, s64 l1, s64 c1, s64 l2, s64 c2) {
    return Lsp_Location{{}, lsp_uri_from_path(&t->arena, path), {l1, c1}, {l2, c2}};
}

// The places ls[0..count) as a result: an array of Locations, in order.
static String nav_locations(Checks_Test *t, const Lsp_Location *ls, s64 count) {
    Json_Writer w = {};
    json_begin_array(&w);
    for (s64 i = 0; i < count; i++) lsp_write_location(&w, &ls[i]);
    json_end_array(&w);
    return json_take(&t->arena, &w);
}

// The ranges of ls[0..count) as DocumentHighlights, a result.
static String nav_highlights(Checks_Test *t, const Lsp_Location *ls, s64 count) {
    Array<Lsp_Location> all = {};
    for (s64 i = 0; i < count; i++) array_add(&all, ls[i]);
    Json_Writer w = {};
    lsp_write_highlights(&w, all);
    array_free(&all);
    return json_take(&t->arena, &w);
}

// w.rig, which two programs load: g declared at 0, and called at 21.
static const char *const NAV_W = "g :: () {}\nf :: () { g(); }\n";

// A program's index of `main` (with `main_text`) and w.rig, at `w_path`,
// read with the text `w_read`: NAV_W's g, its display `display`, and, when
// `call`, its call.
static String nav_w_index(Checks_Test *t, String main, const char *main_text, String w_path, const char *w_read,
                          const char *display, bool call) {
    return string_printf(&t->arena,
                         "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"g\","
                         "\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,10],\"visibility\":\"module\","
                         "\"display\":\"%s\"}],\"references\":[%s]}",
                         STR_ARG(checks_index_file(&t->arena, main, main_text)),
                         STR_ARG(checks_index_file(&t->arena, w_path, w_read)), display, call ? "[1,21,1,0]" : "");
}

TEST(lsp_navigation_first_program_that_maps) {
    // a.rig and b.rig both load w.rig, which declares g and calls it. Both
    // indexes read the disk's text of w.rig: a, w.rig's first program,
    // answers, from its own index.
    const char *loads = "#load \"w.rig\";\nmain :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_first_program_that_maps", "index");
    programs_write(&t.arena, t.folder, "a.rig", loads);
    programs_write(&t.arena, t.folder, "b.rig", loads);
    programs_write(&t.arena, t.folder, "w.rig", NAV_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    CHECK_EQ(nav_offset(NAV_W, 1, 10), 21);
    checks_write_index(&t, "a", nav_w_index(&t, a_path, loads, w_path, NAV_W, "a's g", true));
    checks_write_index(&t, "b", nav_w_index(&t, b_path, loads, w_path, NAV_W, "b's g", true));
    checks_initialize(&t, "\"check\":\"onSave\"");  // an edit asks for no check: a change on the disk does
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);  // main.rig's, a.rig's and b.rig's
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "hover", w_path, 1, 10)),
              nav_answer(&t, 3, nav_hover(&t, "a's g", 1, 10, 1, 11)));
    // a's index holds w.rig's text but has nothing at the call, as for an
    // #if's branch a doesn't take: b, the next, answers.
    checks_write_index(&t, "a", nav_w_index(&t, a_path, loads, w_path, NAV_W, "a's g", false));
    programs_post(t.server, programs_watched(&t.arena, a_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "hover", w_path, 1, 10)),
              nav_answer(&t, 4, nav_hover(&t, "b's g", 1, 10, 1, 11)));
    // a's index read another text of w.rig than the disk's: stale there, so
    // b answers.
    checks_write_index(&t, "a", nav_w_index(&t, a_path, loads, w_path, "g :: () {}\n", "a's g", true));
    programs_post(t.server, programs_watched(&t.arena, a_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "hover", w_path, 1, 10)),
              nav_answer(&t, 5, nav_hover(&t, "b's g", 1, 10, 1, 11)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 6, "definition", w_path, 1, 10)),
              nav_answer(&t, 6, nav_location(&t, w_path, 0, 0, 0, 1)));
    // b's index read another text too: none answers.
    checks_write_index(&t, "b", nav_w_index(&t, b_path, loads, w_path, "g :: () {}\n", "b's g", true));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 6);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 7, "hover", w_path, 1, 10)), nav_answer(&t, 7, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 8, "definition", w_path, 1, 10)), nav_answer(&t, 8, str("null")));
    // Both read the disk's text again. w.rig is opened with it, and the
    // call's name replaced (by the same byte, so the text stays the one
    // both read): a has the call there, but the edit has cut into it since
    // a's check, so it is no longer there, and nor is it for b. Once b is
    // checked again, after the edit, b answers, though a comes first.
    checks_write_index(&t, "a", nav_w_index(&t, a_path, loads, w_path, NAV_W, "a's g", true));
    checks_write_index(&t, "b", nav_w_index(&t, b_path, loads, w_path, NAV_W, "b's g", true));
    programs_post(t.server, programs_watched(&t.arena, a_path, 2));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 8);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", w_path, NAV_W), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, w_path, 2, 1, 10, 1, 11, "g"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 9, "hover", w_path, 1, 10)), nav_answer(&t, 9, str("null")));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 9);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 10, "hover", w_path, 1, 10)),
              nav_answer(&t, 10, nav_hover(&t, "b's g", 1, 10, 1, 11)));
    checks_end(&t);
}

TEST(lsp_navigation_untaken_branch_last) {
    // a.rig and b.rig load w.rig, whose f calls g. a's check didn't take
    // the #if branch the call is in (its index says so: an "if" unchecked
    // range around it), b's did: though a comes first, b answers, hover,
    // definition and highlights. So that each tells which answers, a's
    // index links the call to f, as no check would: from a, definition
    // goes to f, and the highlights are f's. A generic's body with no
    // instance is no such branch: a answers. Once b has nothing there, a
    // answers, as the one that has anything.
    const char *loads = "#load \"w.rig\";\nmain :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_untaken_branch_last", "index");
    programs_write(&t.arena, t.folder, "a.rig", loads);
    programs_write(&t.arena, t.folder, "b.rig", loads);
    programs_write(&t.arena, t.folder, "w.rig", NAV_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    auto a_index = [&](const char *why) {
        return string_printf(&t.arena,
                             "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"g\",\"kind\":"
                             "\"procedure\",\"file\":1,\"at\":0,\"range\":[0,10],\"visibility\":\"module\","
                             "\"display\":\"a's g\"},{\"name\":\"f\",\"kind\":\"procedure\",\"file\":1,\"at\":11,"
                             "\"range\":[11,27],\"visibility\":\"module\",\"display\":\"a's f\"}],"
                             "\"references\":[[1,21,1,1]],\"unchecked\":[{\"file\":1,\"range\":[19,27],\"why\":"
                             "\"%s\"}]}",
                             STR_ARG(checks_index_file(&t.arena, a_path, loads)),
                             STR_ARG(checks_index_file(&t.arena, w_path, NAV_W)), why);
    };
    Lsp_Location g_highlights[] = {nav_place(&t, w_path, 0, 0, 0, 1), nav_place(&t, w_path, 1, 10, 1, 11)};
    Lsp_Location f_highlights[] = {nav_place(&t, w_path, 1, 0, 1, 1), nav_place(&t, w_path, 1, 10, 1, 11)};
    checks_write_index(&t, "a", a_index("if"));
    checks_write_index(&t, "b", nav_w_index(&t, b_path, loads, w_path, NAV_W, "b's g", true));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "hover", w_path, 1, 10)),
              nav_answer(&t, 3, nav_hover(&t, "b's g", 1, 10, 1, 11)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "definition", w_path, 1, 10)),
              nav_answer(&t, 4, nav_location(&t, w_path, 0, 0, 0, 1)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "documentHighlight", w_path, 1, 10)),
              nav_answer(&t, 5, nav_highlights(&t, g_highlights, 2)));
    // A generic's body: a, the first, answers.
    checks_write_index(&t, "a", a_index("generic"));
    programs_post(t.server, programs_watched(&t.arena, a_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 6, "hover", w_path, 1, 10)),
              nav_answer(&t, 6, nav_hover(&t, "a's f", 1, 10, 1, 11)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 7, "definition", w_path, 1, 10)),
              nav_answer(&t, 7, nav_location(&t, w_path, 1, 0, 1, 1)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 8, "documentHighlight", w_path, 1, 10)),
              nav_answer(&t, 8, nav_highlights(&t, f_highlights, 2)));
    // Back to the #if branch, and b without the call: a, which alone has
    // anything there, answers.
    checks_write_index(&t, "a", a_index("if"));
    checks_write_index(&t, "b", nav_w_index(&t, b_path, loads, w_path, NAV_W, "b's g", false));
    programs_post(t.server, programs_watched(&t.arena, a_path, 2));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 6);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 9, "hover", w_path, 1, 10)),
              nav_answer(&t, 9, nav_hover(&t, "a's f", 1, 10, 1, 11)));
    checks_end(&t);
}

TEST(lsp_navigation_stale_target_next) {
    // a.rig and b.rig load u.rig, which calls g, and w.rig, which declares
    // it, with a comment, and T, h's type (as the index says). Both indexes
    // read u.rig's text on the disk, but a's read another text of w.rig:
    // the call is a's first, but its declaration isn't still there in a's
    // index, so b, whose is, answers hover (with the comment), definition,
    // type definition and references; were a to answer, each would be null,
    // or the hover bare.
    const char *loads = "#load \"u.rig\";\n#load \"w.rig\";\nmain :: () {}\n";
    const char *u_text = "h :: () { g(); }\n";
    const char *w_text = "// Gee.\ng :: () {}\nT :: struct {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_stale_target_next", "index");
    programs_write(&t.arena, t.folder, "a.rig", loads);
    programs_write(&t.arena, t.folder, "b.rig", loads);
    programs_write(&t.arena, t.folder, "u.rig", u_text);
    programs_write(&t.arena, t.folder, "w.rig", w_text);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String u_path = path_join(&t.arena, t.folder, str("u.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    auto index = [&](String main, const char *w_read, const char *display) {
        return string_printf(&t.arena,
                             "{\"files\":[" STR_FMT "," STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"g\","
                             "\"kind\":\"procedure\",\"file\":2,\"at\":8,\"range\":[8,18],\"visibility\":"
                             "\"module\",\"display\":\"%s\",\"comment\":[0,7]},{\"name\":\"T\",\"kind\":"
                             "\"struct\",\"file\":2,\"at\":19,\"range\":[19,33],\"visibility\":\"module\","
                             "\"display\":\"T :: struct {}\"},{\"name\":\"h\",\"kind\":\"global\",\"file\":1,"
                             "\"at\":0,\"range\":[0,1],\"display\":\"h: T\",\"type_declaration\":1}],"
                             "\"references\":[[1,10,1,0]]}",
                             STR_ARG(checks_index_file(&t.arena, main, loads)),
                             STR_ARG(checks_index_file(&t.arena, u_path, u_text)),
                             STR_ARG(checks_index_file(&t.arena, w_path, w_read)), display);
    };
    checks_write_index(&t, "a", index(a_path, "// Gee.\ng :: () {}\n", "a's g"));
    checks_write_index(&t, "b", index(b_path, w_text, "b's g"));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "hover", u_path, 0, 10)),
              nav_answer(&t, 3, nav_hover(&t, "b's g\n\nGee.", 0, 10, 0, 11)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "definition", u_path, 0, 10)),
              nav_answer(&t, 4, nav_location(&t, w_path, 1, 0, 1, 1)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "typeDefinition", u_path, 0, 0)),
              nav_answer(&t, 5, nav_location(&t, w_path, 2, 0, 2, 1)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 6, "references", u_path, 0, 10)),
              nav_answer(&t, 6, string_printf(&t.arena, "[" STR_FMT "]",
                                               STR_ARG(nav_location(&t, u_path, 0, 10, 0, 11)))));
    // b reads another text too: no program's declaration is still there.
    // Hover falls back to the first program's display alone; definition
    // and references are null; highlights fall back to the first program's
    // own references in u.rig, the call.
    checks_write_index(&t, "b", index(b_path, "// Gee.\ng :: () {}\n", "b's g"));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 7, "hover", u_path, 0, 10)),
              nav_answer(&t, 7, nav_hover(&t, "a's g", 0, 10, 0, 11)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 8, "definition", u_path, 0, 10)), nav_answer(&t, 8, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 9, "references", u_path, 0, 10)), nav_answer(&t, 9, str("null")));
    Lsp_Location call = nav_place(&t, u_path, 0, 10, 0, 11);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 10, "documentHighlight", u_path, 0, 10)),
              nav_answer(&t, 10, nav_highlights(&t, &call, 1)));
    checks_end(&t);
}

TEST(lsp_navigation_through_edits) {
    // main.rig calls greet, which world.rig declares. Its program is
    // checked while main.rig is closed (the index read the disk's text),
    // then again: main.rig is opened with that text after the second check
    // began, and a line is put before the call. The answer maps through
    // every edit since the opening: the call moved a line down. A place in
    // the line typed since has none. An edit just past the name leaves it
    // there: a cursor just past it still means it. An x typed at the
    // name's start, xgreet, or a byte of it replaced, grxet, is no name
    // the check saw.
    s64 call = nav_offset(CHECKS_MAIN_EDITED, 1, 13);
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_through_edits", "index", nullptr, "300");
    programs_write(&t.arena, t.folder, "main.rig", CHECKS_MAIN_EDITED);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"greet\","
                                     "\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,14],\"visibility\":"
                                     "\"module\",\"display\":\"greet :: ()\"}],\"references\":[[0,%lld,5,0]]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN_EDITED)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, CHECKS_WORLD)), (long long)call));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    // Closed: from the disk.
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "hover", t.main, 1, 15)),
              nav_answer(&t, 3, nav_hover(&t, "greet :: ()", 1, 13, 1, 18)));
    s64 now = lsp_milliseconds();
    lsp_handle(t.server, checks_save(&t.arena, t.main), now);
    lsp_run_checks(t.server, now);
    CHECK_EQ(t.server->runs.count, 1);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, CHECKS_MAIN_EDITED), now);
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 2, 1, 0, 1, 0, "// a long line\n"), now);
    // While it runs, and once it has answered: the name moved.
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "hover", t.main, 2, 15)),
              nav_answer(&t, 4, nav_hover(&t, "greet :: ()", 2, 13, 2, 18)));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 2);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "hover", t.main, 2, 15)),
              nav_answer(&t, 5, nav_hover(&t, "greet :: ()", 2, 13, 2, 18)));
    // Another spelling of the document's URI, a letter of its file's name
    // escaped, names the same open document: its text, not the disk's.
    String escaped = replaced(&t.arena, nav_request(&t.arena, 16, "hover", t.main, 2, 15), str("main.rig"),
                              "m%61in.rig");
    CHECK(contains(escaped, "m%61in.rig"));
    CHECK_STR(nav_ask(&t, escaped), nav_answer(&t, 16, nav_hover(&t, "greet :: ()", 2, 13, 2, 18)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 6, "definition", t.main, 2, 18)),
              nav_answer(&t, 6, nav_location(&t, t.world, 0, 0, 0, 5)));
    // The line typed since has no answer, though (1,13)'s offset now, 32,
    // is the call's in the text the check read.
    CHECK_EQ(nav_offset(CHECKS_MAIN_EDITED, 1, 13), 19 + 13);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 7, "hover", t.main, 1, 13)), nav_answer(&t, 7, str("null")));
    // The '(' just past the name deleted, greet);, then a space typed
    // there, greet );: the name is still there, and a cursor just past it,
    // at (2,18), means it.
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 3, 2, 18, 2, 19, ""), now);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 8, "definition", t.main, 2, 18)),
              nav_answer(&t, 8, nav_location(&t, t.world, 0, 0, 0, 5)));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 4, 2, 18, 2, 18, " "), now);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 9, "hover", t.main, 2, 15)),
              nav_answer(&t, 9, nav_hover(&t, "greet :: ()", 2, 13, 2, 18)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 10, "definition", t.main, 2, 18)),
              nav_answer(&t, 10, nav_location(&t, t.world, 0, 0, 0, 5)));
    // An insert at the name's start: the name is no longer there. Deleted
    // again, it is.
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 5, 2, 13, 2, 13, "x"), now);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 11, "hover", t.main, 2, 15)), nav_answer(&t, 11, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 12, "definition", t.main, 2, 19)), nav_answer(&t, 12, str("null")));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 6, 2, 13, 2, 14, ""), now);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 13, "hover", t.main, 2, 15)),
              nav_answer(&t, 13, nav_hover(&t, "greet :: ()", 2, 13, 2, 18)));
    // A byte inside the name replaced by another name byte: grxet is a
    // whole name, but not the one the check saw.
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 7, 2, 15, 2, 16, "x"), now);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 14, "hover", t.main, 2, 14)), nav_answer(&t, 14, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 15, "definition", t.main, 2, 18)), nav_answer(&t, 15, str("null")));
    checks_end(&t);
}

TEST(lsp_navigation_deleted_after_a_name) {
    // main.rig calls greet with X. It is opened with the text its check
    // read, and "(X" just past greet deleted, greet);, the last argument
    // of a call taken away with its '(': a cursor just past greet means it
    // still, though the deleted bytes end with X's name, which is gone.
    const char *main_text = "#load \"world.rig\";\nX :: 1;\nmain :: () { greet(X); }\n";
    s64 x = nav_offset(main_text, 1, 0), call = nav_offset(main_text, 2, 13);
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_deleted_after_a_name", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"greet\","
                                     "\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,14],\"visibility\":"
                                     "\"module\",\"display\":\"greet :: ()\"},{\"name\":\"X\",\"kind\":\"constant\","
                                     "\"file\":0,\"at\":%lld,\"range\":[%lld,%lld],\"visibility\":\"module\","
                                     "\"display\":\"X :: 1\"}],\"references\":[[0,%lld,5,0],[0,%lld,1,1]]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, main_text)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, CHECKS_WORLD)), (long long)x,
                                     (long long)x, (long long)x + 6, (long long)call, (long long)call + 6));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, main_text), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 2, 2, 18, 2, 20, ""), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "definition", t.main, 2, 18)),
              nav_answer(&t, 3, nav_location(&t, t.world, 0, 0, 0, 5)));
    checks_end(&t);
}

TEST(lsp_navigation_comment_through_edits) {
    // greet's comment, in world.rig, which is opened with the text the
    // check read. The hover shows the comment in the text now, by the
    // check's own rule (the // lines right above the declaration's line):
    // a word typed inside it, or its last byte replaced, is in it. A line
    // of code typed below it, then a comment line, leaves that line alone
    // the comment; a blank line typed between it and greet, or its // taken
    // away, leaves greet none.
    const char *world_text = "// Says hello.\ngreet :: () {}\n";
    s64 call = nav_offset(CHECKS_MAIN_EDITED, 1, 13);
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_comment_through_edits", "index");
    programs_write(&t.arena, t.folder, "main.rig", CHECKS_MAIN_EDITED);
    programs_write(&t.arena, t.folder, "world.rig", world_text);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"greet\","
                                     "\"kind\":\"procedure\",\"file\":1,\"at\":15,\"range\":[15,29],\"visibility\":"
                                     "\"module\",\"display\":\"greet :: ()\",\"comment\":[0,14]}],"
                                     "\"references\":[[0,%lld,5,0]]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN_EDITED)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, world_text)), (long long)call));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.world, world_text), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "hover", t.main, 1, 14)),
              nav_answer(&t, 3, nav_hover(&t, "greet :: ()\n\nSays hello.", 1, 13, 1, 18)));
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 2, 0, 8, 0, 8, "big "), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "hover", t.main, 1, 14)),
              nav_answer(&t, 4, nav_hover(&t, "greet :: ()\n\nSays big hello.", 1, 13, 1, 18)));
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 3, 0, 17, 0, 18, "!"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "hover", t.main, 1, 14)),
              nav_answer(&t, 5, nav_hover(&t, "greet :: ()\n\nSays big hello!", 1, 13, 1, 18)));
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 4, 1, 0, 1, 0, "x :: 1;\n// Twice.\n"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 6, "hover", t.main, 1, 14)),
              nav_answer(&t, 6, nav_hover(&t, "greet :: ()\n\nTwice.", 1, 13, 1, 18)));
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 5, 3, 0, 3, 0, "\n"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 7, "hover", t.main, 1, 14)),
              nav_answer(&t, 7, nav_hover(&t, "greet :: ()", 1, 13, 1, 18)));
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 6, 3, 0, 4, 0, ""), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 8, "hover", t.main, 1, 14)),
              nav_answer(&t, 8, nav_hover(&t, "greet :: ()\n\nTwice.", 1, 13, 1, 18)));
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 7, 2, 0, 2, 2, "x"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 9, "hover", t.main, 1, 14)),
              nav_answer(&t, 9, nav_hover(&t, "greet :: ()", 1, 13, 1, 18)));
    checks_end(&t);
}

TEST(lsp_navigation_hover_name_typed_on) {
    // greet, in world.rig, has a comment. world.rig is opened with the text
    // the check read, and an x typed on to greet's name: greet's
    // declaration isn't still there, so the call's hover falls back to its
    // display alone, with no comment (the comment above greetx is no longer
    // known to be greet's), and definition has nothing.
    const char *world_text = "// Says hello.\ngreet :: () {}\n";
    s64 call = nav_offset(CHECKS_MAIN_EDITED, 1, 13);
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_hover_name_typed_on", "index");
    programs_write(&t.arena, t.folder, "main.rig", CHECKS_MAIN_EDITED);
    programs_write(&t.arena, t.folder, "world.rig", world_text);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"greet\","
                                     "\"kind\":\"procedure\",\"file\":1,\"at\":15,\"range\":[15,29],\"visibility\":"
                                     "\"module\",\"display\":\"greet :: ()\",\"comment\":[0,14]}],"
                                     "\"references\":[[0,%lld,5,0]]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN_EDITED)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, world_text)), (long long)call));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.world, world_text), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "hover", t.main, 1, 14)),
              nav_answer(&t, 3, nav_hover(&t, "greet :: ()\n\nSays hello.", 1, 13, 1, 18)));
    lsp_handle(t.server, checks_edit(&t.arena, t.world, 2, 1, 5, 1, 5, "x"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "hover", t.main, 1, 14)),
              nav_answer(&t, 4, nav_hover(&t, "greet :: ()", 1, 13, 1, 18)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "definition", t.main, 1, 14)), nav_answer(&t, 5, str("null")));
    checks_end(&t);
}

TEST(lsp_navigation_past_the_end) {
    // An index's offsets may lie past its file's end: main.rig's #load
    // string here starts at its last byte and a typed expression at the one
    // before, and both run past its end. Neither is still there, so
    // neither answers, and nothing is read past the text.
    s64 n = (s64)strlen(CHECKS_MAIN);
    CHECK_EQ(nav_offset(CHECKS_MAIN, 1, 12), n - 2);
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_past_the_end", "index");
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"greet\","
                                     "\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,14],\"visibility\":"
                                     "\"module\",\"display\":\"greet :: ()\"}],\"strings\":[[0,%lld,6,1]],"
                                     "\"types\":[[0,%lld,%lld,\"T\",0]]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, CHECKS_WORLD)), (long long)n - 1,
                                     (long long)n - 2, (long long)n + 5));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "hover", t.main, 1, 12)), nav_answer(&t, 3, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "typeDefinition", t.main, 1, 12)),
              nav_answer(&t, 4, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "definition", t.main, 1, 13)), nav_answer(&t, 5, str("null")));
    checks_end(&t);
}

TEST(lsp_navigation_read_only) {
    // greet is declared in lib/x.rig, a read-only file (a library's), with
    // a comment; main.rig calls it. Its place, and its comment, come from
    // the disk's text, read once each request, with main.rig's; once the
    // disk holds another text than the index read, the place is gone, and
    // the hover shows no comment.
    const char *x_text = "// Says hello.\ngreet :: () {}\n";
    s64 call = nav_offset(CHECKS_MAIN_EDITED, 1, 13);
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_read_only", "index");
    programs_write(&t.arena, t.folder, "main.rig", CHECKS_MAIN_EDITED);
    programs_write(&t.arena, t.folder, "lib/x.rig", x_text);
    String x_path = programs_path(&t.arena, t.folder, "lib/x.rig");
    Json_Writer w = {};
    json_write_string(&w, x_path);
    String x_json = json_take(&t.arena, &w);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT ",{\"path\":" STR_FMT ",\"project\":false,\"hash\":\""
                                     STR_FMT "\"}],\"declarations\":[{\"name\":\"greet\",\"kind\":\"procedure\","
                                     "\"file\":1,\"at\":15,\"range\":[15,29],\"visibility\":\"module\",\"display\":"
                                     "\"greet :: ()\",\"comment\":[0,14]}],\"references\":[[0,%lld,5,0]]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, CHECKS_MAIN_EDITED)), STR_ARG(x_json),
                                     STR_ARG(checks_hash(&t.arena, x_text)), (long long)call));
    checks_initialize(&t, "");
    programs_run(t.server);
    s64 reads = t.server->disk_reads;
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "definition", t.main, 1, 14)),
              nav_answer(&t, 3, nav_location(&t, x_path, 1, 0, 1, 5)));
    CHECK_EQ(t.server->disk_reads, reads + 2);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "hover", t.main, 1, 14)),
              nav_answer(&t, 4, nav_hover(&t, "greet :: ()\n\nSays hello.", 1, 13, 1, 18)));
    CHECK_EQ(t.server->disk_reads, reads + 4);
    programs_write(&t.arena, t.folder, "lib/x.rig", "greet :: () {}\n");
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "definition", t.main, 1, 14)), nav_answer(&t, 5, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 6, "hover", t.main, 1, 14)),
              nav_answer(&t, 6, nav_hover(&t, "greet :: ()", 1, 13, 1, 18)));
    checks_end(&t);
}

TEST(lsp_navigation_named_import) {
    // J names its module, lib/j/module.rig, a read-only file: from J, a
    // reference or its own name, definition goes to that file's start. K's
    // range holds no string (the index's own doing): from K, to its name.
    const char *main_text = "J :: #import \"j\";\nK :: #import \"k\";\nmain :: () { J.f(); K.g(); }\n";
    const char *j_text = "f :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_named_import", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    programs_write(&t.arena, t.folder, "lib/j/module.rig", j_text);
    String j_path = programs_path(&t.arena, t.folder, "lib/j/module.rig");
    Json_Writer w = {};
    json_write_string(&w, j_path);
    String j_json = json_take(&t.arena, &w);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT ",{\"path\":" STR_FMT ",\"project\":false,\"hash\":\""
                                     STR_FMT "\"}],\"declarations\":["
                                     "{\"name\":\"J\",\"kind\":\"module\",\"file\":0,\"at\":0,\"range\":[0,16],"
                                     "\"visibility\":\"file\",\"display\":\"J :: #import \\\"j\\\"\"},"
                                     "{\"name\":\"K\",\"kind\":\"module\",\"file\":0,\"at\":18,\"range\":[18,22],"
                                     "\"visibility\":\"file\",\"display\":\"K :: #import \\\"k\\\"\"}],"
                                     "\"references\":[[0,%lld,1,0],[0,%lld,1,1]],\"strings\":[[0,13,3,1]]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, main_text)), STR_ARG(j_json),
                                     STR_ARG(checks_hash(&t.arena, j_text)),
                                     (long long)nav_offset(main_text, 2, 13), (long long)nav_offset(main_text, 2, 20)));
    CHECK_EQ(nav_offset(main_text, 1, 0), 18);
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "definition", t.main, 2, 13)),
              nav_answer(&t, 3, nav_location(&t, j_path, 0, 0, 0, 0)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "definition", t.main, 0, 0)),
              nav_answer(&t, 4, nav_location(&t, j_path, 0, 0, 0, 0)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "definition", t.main, 2, 20)),
              nav_answer(&t, 5, nav_location(&t, t.main, 1, 0, 1, 1)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 8, "definition", t.main, 0, 14)),
              nav_answer(&t, 8, nav_location(&t, j_path, 0, 0, 0, 0)));
    // The module's file holds another text on the disk than the index
    // read: stale, so neither J nor its string goes there.
    programs_write(&t.arena, t.folder, "lib/j/module.rig", "f :: () { }\n");
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 6, "definition", t.main, 2, 13)), nav_answer(&t, 6, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 7, "definition", t.main, 0, 14)), nav_answer(&t, 7, str("null")));
    checks_end(&t);
}

// A program's main.rig and world.rig that both start with a byte-order
// mark, which a file read from the disk has as no character, and have an é
// (two bytes, one UTF-16 unit) before a name on a line: main.rig's #load's
// string, at 9, names world.rig; main.rig calls greet, at (1,19) in bytes,
// declared in world.rig at 15, (0,12) in bytes past the mark.
static const char *const NAV_MARKED_MAIN = "\xEF\xBB\xBF#load \"world.rig\";\nmain :: () { \"\xC3\xA9\"; greet(); }\n";
static const char *const NAV_MARKED_WORLD = "\xEF\xBB\xBF" "caf\xC3\xA9 :: 1; greet :: () {}\n";

// Begins test `name` with NAV_MARKED_MAIN and NAV_MARKED_WORLD on the disk,
// and their program's index written.
static void nav_marked_begin(Checks_Test *t, const char *name) {
    checks_begin(t, name, "index");
    programs_write(&t->arena, t->folder, "main.rig", NAV_MARKED_MAIN);
    programs_write(&t->arena, t->folder, "world.rig", NAV_MARKED_WORLD);
    CHECK_EQ(nav_offset(NAV_MARKED_MAIN, 0, 6), 9);
    CHECK_EQ(nav_offset(NAV_MARKED_WORLD, 0, 12), 15);
    checks_write_index(t, "main",
                       string_printf(&t->arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"greet\","
                                     "\"kind\":\"procedure\",\"file\":1,\"at\":15,\"range\":[15,29],\"visibility\":"
                                     "\"module\",\"display\":\"greet :: ()\"}],\"references\":[[0,%lld,5,0]],"
                                     "\"strings\":[[0,9,11,1]]}",
                                     STR_ARG(checks_index_file(&t->arena, t->main, NAV_MARKED_MAIN)),
                                     STR_ARG(checks_index_file(&t->arena, t->world, NAV_MARKED_WORLD)),
                                     (long long)nav_offset(NAV_MARKED_MAIN, 1, 19)));
}

TEST(lsp_navigation_positions) {
    // The positions are the editor's, UTF-16 by default. main.rig is
    // closed: its #load's string at (0,6), past the mark, goes to
    // world.rig; its call of greet, after the é, is at (1,18); and greet's
    // declaration in world.rig, past the mark and an é, at (0,11).
    Checks_Test t;
    nav_marked_begin(&t, "lsp_navigation_positions");
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "definition", t.main, 0, 6)),
              nav_answer(&t, 3, nav_location(&t, t.world, 0, 0, 0, 0)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "hover", t.main, 1, 18)),
              nav_answer(&t, 4, nav_hover(&t, "greet :: ()", 1, 18, 1, 23)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "definition", t.main, 1, 18)),
              nav_answer(&t, 5, nav_location(&t, t.world, 0, 11, 0, 16)));
    checks_end(&t);
}

TEST(lsp_navigation_positions_utf8) {
    // The same files, with a client that takes UTF-8: the positions count
    // bytes, past the mark still. In main.rig, greet's call is at
    // (1,19)-(1,24), so (1,23), its t, is on it, and (1,18) isn't; greet's
    // declaration in world.rig is at (0,12)-(0,17), on the first line, so
    // hover's range there leaves the mark out too.
    Checks_Test t;
    nav_marked_begin(&t, "lsp_navigation_positions_utf8");
    programs_post(t.server,
                  string_printf(&t.arena,
                                "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":"
                                "{\"processId\":null,\"rootUri\":\"" STR_FMT "\",\"capabilities\":{\"general\":"
                                "{\"positionEncodings\":[\"utf-8\"]}},\"initializationOptions\":{\"checkDelay\":10}}}",
                                STR_ARG(t.uri)));
    programs_post(t.server, str(PROGRAMS_INITIALIZED));
    programs_run(t.server);
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "hover", t.main, 1, 23)),
              nav_answer(&t, 3, nav_hover(&t, "greet :: ()", 1, 19, 1, 24)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "hover", t.main, 1, 18)), nav_answer(&t, 4, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "definition", t.main, 1, 19)),
              nav_answer(&t, 5, nav_location(&t, t.world, 0, 12, 0, 17)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 6, "hover", t.world, 0, 12)),
              nav_answer(&t, 6, nav_hover(&t, "greet :: ()", 0, 12, 0, 17)));
    checks_end(&t);
}

// A request textDocument/references, `id`, at the editor's (line,
// character) of the file at `path`, with the declaration or without.
static String nav_references(Arena *a, s64 id, String path, s64 line, s64 character, bool declaration) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"method\":\"textDocument/references\",\"params\":"
                         "{\"textDocument\":{\"uri\":\"" STR_FMT "\"},\"position\":{\"line\":%lld,\"character\":%lld},"
                         "\"context\":{\"includeDeclaration\":%s}}}",
                         (long long)id, STR_ARG(lsp_uri_from_path(a, path)), (long long)line, (long long)character,
                         declaration ? "true" : "false");
}

// A program's main file that loads w.rig and calls its g, at 28: (1,13).
static const char *const NAV_W_CALLER = "#load \"w.rig\";\nmain :: () { g(); }\n";

// A program's index of `main` (NAV_W_CALLER) and w.rig, at `w_path`, read
// with the text `w_read`, in which g is declared at `at` and called at
// `call`: g, its call in w.rig and its call in `main`, with `flags`.
static String nav_caller_index(Checks_Test *t, String main, String w_path, const char *w_read, s64 at, s64 call,
                               s32 flags) {
    return string_printf(&t->arena,
                         "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"g\","
                         "\"kind\":\"procedure\",\"file\":1,\"at\":%lld,\"range\":[%lld,%lld],\"visibility\":"
                         "\"module\",\"display\":\"g :: ()\"}],\"references\":[[1,%lld,1,0],[0,28,1,0,%d]]}",
                         STR_ARG(checks_index_file(&t->arena, main, NAV_W_CALLER)),
                         STR_ARG(checks_index_file(&t->arena, w_path, w_read)), (long long)at, (long long)at,
                         (long long)at + 10, (long long)call, (int)flags);
}

TEST(lsp_navigation_references_name_cut) {
    // a.rig and b.rig load w.rig, which declares go and calls it; a's index
    // lists the call, b's doesn't. w.rig is opened, and go's 'o' replaced
    // by the same byte: only b is checked again after that edit. From go's
    // declaration, b's is the one now; a's go, which that edit cut into
    // since a's check, isn't it (lsp_declaration_in: the name now doesn't
    // map back to a's), so a gives no references, the call among them.
    const char *loads = "#load \"w.rig\";\nmain :: () {}\n";
    const char *w_text = "go :: () {}\nf :: () { go(); }\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_references_name_cut", "index");
    programs_write(&t.arena, t.folder, "a.rig", loads);
    programs_write(&t.arena, t.folder, "b.rig", loads);
    programs_write(&t.arena, t.folder, "w.rig", w_text);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    CHECK_EQ(nav_offset(w_text, 1, 10), 22);
    auto index = [&](String main, const char *references) {
        return string_printf(&t.arena,
                             "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"go\","
                             "\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,11],\"visibility\":"
                             "\"module\",\"display\":\"go :: ()\"}],\"references\":[%s]}",
                             STR_ARG(checks_index_file(&t.arena, main, loads)),
                             STR_ARG(checks_index_file(&t.arena, w_path, w_text)), references);
    };
    checks_write_index(&t, "a", index(a_path, "[1,22,2,0]"));
    checks_write_index(&t, "b", index(b_path, ""));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    Lsp_Location call = nav_place(&t, w_path, 1, 10, 1, 12);
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 3, w_path, 0, 0, false)),
              nav_answer(&t, 3, nav_locations(&t, &call, 1)));
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", w_path, w_text), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, w_path, 2, 0, 1, 0, 2, "o"), lsp_milliseconds());
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 4, w_path, 0, 0, false)), nav_answer(&t, 4, str("[]")));
    checks_end(&t);
}

TEST(lsp_navigation_references_join) {
    // a.rig and b.rig both load w.rig, which declares g and calls it, and
    // each calls g; b's call is dependent (a name in a generic's body that
    // depends on its parameters: still a use of g). Each index has g, w.rig's
    // call and its own main file's: joined, the four places come in order,
    // w.rig's once each, from g's declaration and from a call alike.
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_references_join", "index");
    programs_write(&t.arena, t.folder, "a.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "b.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "w.rig", NAV_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    CHECK_EQ(nav_offset(NAV_W_CALLER, 1, 13), 28);
    checks_write_index(&t, "a", nav_caller_index(&t, a_path, w_path, NAV_W, 0, 21, 0));
    checks_write_index(&t, "b", nav_caller_index(&t, b_path, w_path, NAV_W, 0, 21, 1));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);  // main.rig's, a.rig's and b.rig's
    Lsp_Location all[] = {nav_place(&t, a_path, 1, 13, 1, 14), nav_place(&t, b_path, 1, 13, 1, 14),
                          nav_place(&t, w_path, 0, 0, 0, 1), nav_place(&t, w_path, 1, 10, 1, 11)};
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 3, w_path, 0, 0, true)),
              nav_answer(&t, 3, nav_locations(&t, all, 4)));
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 4, b_path, 1, 13, true)),
              nav_answer(&t, 4, nav_locations(&t, all, 4)));
    // Without the declaration, from just past a.rig's call.
    Lsp_Location uses[] = {all[0], all[1], all[3]};
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 5, a_path, 1, 14, false)),
              nav_answer(&t, 5, nav_locations(&t, uses, 3)));
    // A place with no name has none.
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 6, a_path, 1, 5, true)), nav_answer(&t, 6, str("null")));
    checks_end(&t);
}

TEST(lsp_navigation_references_stale) {
    // As above, with check onSave, and a third program, c.rig, whose index
    // read another text of w.rig than either's: c's call is no use of g the
    // others know of, since c's index is stale in g's file. After the first
    // checks w.rig is opened with the disk's text and a line put before g;
    // b, saved, is checked again (alone: the edit asked for nothing), with
    // the text after the edit. a's index holds the text before it and maps
    // g through the edit; b's holds the text after: both find g, where it
    // is now, as both calls show.
    const char *w_after = "// x\ng :: () {}\nf :: () { g(); }\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_references_stale", "index");
    programs_write(&t.arena, t.folder, "a.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "b.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "c.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "w.rig", NAV_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String c_path = path_join(&t.arena, t.folder, str("c.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    checks_write_index(&t, "a", nav_caller_index(&t, a_path, w_path, NAV_W, 0, 21, 0));
    checks_write_index(&t, "b", nav_caller_index(&t, b_path, w_path, NAV_W, 0, 21, 0));
    checks_write_index(&t, "c", nav_caller_index(&t, c_path, w_path, "g :: () {}\n", 0, 21, 0));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    Lsp_Location before[] = {nav_place(&t, a_path, 1, 13, 1, 14), nav_place(&t, b_path, 1, 13, 1, 14),
                             nav_place(&t, w_path, 0, 0, 0, 1), nav_place(&t, w_path, 1, 10, 1, 11)};
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 3, w_path, 0, 0, true)),
              nav_answer(&t, 3, nav_locations(&t, before, 4)));
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", w_path, NAV_W), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, w_path, 2, 0, 0, 0, 0, "// x\n"), lsp_milliseconds());
    CHECK_EQ(t.server->runs.count, 0);
    checks_write_index(&t, "b", nav_caller_index(&t, b_path, w_path, w_after, 5, 26, 0));
    programs_post(t.server, checks_save(&t.arena, b_path));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    CHECK_STR(t.seen[4].main, string_cstr(&t.arena, b_path));
    Lsp_Location after[] = {nav_place(&t, a_path, 1, 13, 1, 14), nav_place(&t, b_path, 1, 13, 1, 14),
                            nav_place(&t, w_path, 1, 0, 1, 1), nav_place(&t, w_path, 2, 10, 2, 11)};
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 4, w_path, 1, 0, true)),
              nav_answer(&t, 4, nav_locations(&t, after, 4)));
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 5, b_path, 1, 13, true)),
              nav_answer(&t, 5, nav_locations(&t, after, 4)));
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 6, a_path, 1, 13, true)),
              nav_answer(&t, 6, nav_locations(&t, after, 4)));
    // c's own call is a use of c's g, which no other program knows of: c's
    // index is the one that answers from c.rig, and it can't say where g is.
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 7, c_path, 1, 13, true)), nav_answer(&t, 7, str("null")));
    // A byte typed on to every use of g since (gx), w.rig's and, opened,
    // a.rig's and b.rig's: g is still there, with no use, [].
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", a_path, NAV_W_CALLER), lsp_milliseconds());
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", b_path, NAV_W_CALLER), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, a_path, 2, 1, 14, 1, 14, "x"), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, b_path, 2, 1, 14, 1, 14, "x"), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, w_path, 3, 2, 11, 2, 11, "x"), lsp_milliseconds());
    CHECK_EQ(t.server->runs.count, 0);
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 8, w_path, 1, 0, false)), nav_answer(&t, 8, str("[]")));
    // Each byte taken back: every use is there again.
    lsp_handle(t.server, checks_edit(&t.arena, a_path, 3, 1, 14, 1, 15, ""), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, b_path, 3, 1, 14, 1, 15, ""), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, w_path, 4, 2, 11, 2, 12, ""), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 9, w_path, 1, 0, true)),
              nav_answer(&t, 9, nav_locations(&t, after, 4)));
    // A name byte typed on to g's name since (xg): none.
    lsp_handle(t.server, checks_edit(&t.arena, w_path, 5, 1, 0, 1, 0, "x"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 10, a_path, 1, 13, true)), nav_answer(&t, 10, str("null")));
    checks_end(&t);
}

// A program's index of `main`, read with the text `main_read`, and w.rig,
// at `w_path`, read with the text `w_read`: a procedure `name`, declared at
// w.rig's start (`name :: () {}`), and its call in `main` at 28.
static String nav_named_index(Checks_Test *t, String main, const char *main_read, String w_path, const char *w_read,
                              const char *name) {
    s32 length = (s32)strlen(name);
    return string_printf(&t->arena,
                         "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"%s\",\"kind\":"
                         "\"procedure\",\"file\":1,\"at\":0,\"range\":[0,%d],\"visibility\":\"module\",\"display\":"
                         "\"%s :: ()\"}],\"references\":[[0,28,%d,0]]}",
                         STR_ARG(checks_index_file(&t->arena, main, main_read)),
                         STR_ARG(checks_index_file(&t->arena, w_path, w_read)), name, (int)length + 9, name,
                         (int)length);
}

TEST(lsp_navigation_references_same_name) {
    // With check onSave, a.rig calls g and b.rig calls gg, each declared at
    // the start of w.rig in the text its index read: b's index read
    // "gg :: () {}", and a's, checked again once w.rig is opened, its second
    // g deleted and a.rig saved, "g :: () {}". g's place now, mapped back to
    // b's text, is where b's gg is, untouched by the edit, and is a whole
    // name now; but gg is another declaration, whose call is no use of g.
    const char *b_text = "#load \"w.rig\";\nmain :: () { gg(); }\n";
    const char *w_before = "gg :: () {}\n";
    const char *w_after = "g :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_references_same_name", "index");
    programs_write(&t.arena, t.folder, "a.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "b.rig", b_text);
    programs_write(&t.arena, t.folder, "w.rig", w_before);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    checks_write_index(&t, "a", nav_named_index(&t, a_path, NAV_W_CALLER, w_path, w_after, "g"));
    checks_write_index(&t, "b", nav_named_index(&t, b_path, b_text, w_path, w_before, "gg"));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);  // main.rig's, a.rig's and b.rig's
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", w_path, w_before), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, w_path, 2, 0, 1, 0, 2, ""), lsp_milliseconds());
    programs_post(t.server, checks_save(&t.arena, a_path));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_STR(t.seen[3].main, string_cstr(&t.arena, a_path));
    Lsp_Location all[] = {nav_place(&t, a_path, 1, 13, 1, 14), nav_place(&t, w_path, 0, 0, 0, 1)};
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 3, a_path, 1, 13, true)),
              nav_answer(&t, 3, nav_locations(&t, all, 2)));
    checks_end(&t);
}

TEST(lsp_navigation_highlights_one_file) {
    // g, declared in w.rig, is called in w.rig and in a.rig: from a.rig's
    // call, only that call; from w.rig's, or g's own name, the declaration
    // and w.rig's call, in order. Off a name, none.
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_highlights_one_file", "index");
    programs_write(&t.arena, t.folder, "a.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "w.rig", NAV_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    checks_write_index(&t, "a", nav_caller_index(&t, a_path, w_path, NAV_W, 0, 21, 0));
    checks_initialize(&t, "");
    programs_run(t.server);
    Lsp_Location in_a[] = {nav_place(&t, a_path, 1, 13, 1, 14)};
    Lsp_Location in_w[] = {nav_place(&t, w_path, 0, 0, 0, 1), nav_place(&t, w_path, 1, 10, 1, 11)};
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "documentHighlight", a_path, 1, 14)),
              nav_answer(&t, 3, nav_highlights(&t, in_a, 1)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 4, "documentHighlight", w_path, 1, 10)),
              nav_answer(&t, 4, nav_highlights(&t, in_w, 2)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 5, "documentHighlight", w_path, 0, 0)),
              nav_answer(&t, 5, nav_highlights(&t, in_w, 2)));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 6, "documentHighlight", w_path, 0, 3)),
              nav_answer(&t, 6, str("null")));
    checks_end(&t);
}

TEST(lsp_navigation_highlights_every_program) {
    // a.rig and b.rig load w.rig, which declares g and calls it; b.rig
    // calls it too. a, w.rig's first program, doesn't list w.rig's call
    // (a branch of an #if it doesn't take), b does: from g's name, w.rig's
    // highlights are its declaration and b's call there, but not b.rig's
    // call, in another file.
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_highlights_every_program", "index");
    programs_write(&t.arena, t.folder, "a.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "b.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "w.rig", NAV_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    checks_write_index(&t, "a", nav_w_index(&t, a_path, NAV_W_CALLER, w_path, NAV_W, "g :: ()", false));
    checks_write_index(&t, "b", nav_caller_index(&t, b_path, w_path, NAV_W, 0, 21, 0));
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);
    Lsp_Location in_w[] = {nav_place(&t, w_path, 0, 0, 0, 1), nav_place(&t, w_path, 1, 10, 1, 11)};
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "documentHighlight", w_path, 0, 0)),
              nav_answer(&t, 3, nav_highlights(&t, in_w, 2)));
    checks_end(&t);
}

TEST(lsp_navigation_highlights_in_order) {
    // w.rig calls g before it declares it: from g's own name, the call
    // first, then the declaration, in the file's order.
    const char *w_text = "f :: () { g(); }\ng :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_highlights_in_order", "index");
    programs_write(&t.arena, t.folder, "a.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "w.rig", w_text);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    checks_write_index(&t, "a", nav_caller_index(&t, a_path, w_path, w_text, 17, 10, 0));
    checks_initialize(&t, "");
    programs_run(t.server);
    Lsp_Location in_w[] = {nav_place(&t, w_path, 0, 10, 0, 11), nav_place(&t, w_path, 1, 0, 1, 1)};
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 3, "documentHighlight", w_path, 1, 0)),
              nav_answer(&t, 3, nav_highlights(&t, in_w, 2)));
    checks_end(&t);
}

TEST(lsp_navigation_reads_each_file_once) {
    // main.rig, a.rig and b.rig, three programs, none open, each call
    // greet, which lib/x.rig, a read-only file each index lists, declares.
    // References of greet, from main.rig, read each file once: main.rig,
    // for the place, lib/x.rig, for greet's place now, which all three
    // indexes map, and a.rig and b.rig, for their calls. (Each loads
    // world.rig, so that world.rig is no program of its own; lib/x.rig,
    // which none loads, is one, whose check gives no index.)
    const char *main_text = CHECKS_MAIN_EDITED;
    const char *x_text = "// Says hello.\ngreet :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_reads_each_file_once", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    programs_write(&t.arena, t.folder, "a.rig", main_text);
    programs_write(&t.arena, t.folder, "b.rig", main_text);
    programs_write(&t.arena, t.folder, "lib/x.rig", x_text);
    String x_path = programs_path(&t.arena, t.folder, "lib/x.rig");
    Json_Writer w = {};
    json_write_string(&w, x_path);
    String x_json = json_take(&t.arena, &w);
    const char *names[] = {"main", "a", "b"};
    String paths[3] = {};
    for (s64 i = 0; i < 3; i++) {
        paths[i] = path_join(&t.arena, t.folder, string_printf(&t.arena, "%s.rig", names[i]));
        checks_write_index(&t, names[i],
                           string_printf(&t.arena,
                                         "{\"files\":[" STR_FMT ",{\"path\":" STR_FMT ",\"project\":false,\"hash\":"
                                         "\"" STR_FMT "\"}],\"declarations\":[{\"name\":\"greet\",\"kind\":"
                                         "\"procedure\",\"file\":1,\"at\":15,\"range\":[15,29],\"visibility\":"
                                         "\"module\",\"display\":\"greet :: ()\"}],\"references\":[[0,32,5,0]]}",
                                         STR_ARG(checks_index_file(&t.arena, paths[i], main_text)), STR_ARG(x_json),
                                         STR_ARG(checks_hash(&t.arena, x_text))));
    }
    checks_initialize(&t, "");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);  // lib/x.rig's too
    // In the keys' order: a.rig, b.rig, lib/x.rig, main.rig.
    Lsp_Location uses[] = {nav_place(&t, paths[1], 1, 13, 1, 18), nav_place(&t, paths[2], 1, 13, 1, 18),
                           nav_place(&t, paths[0], 1, 13, 1, 18)};
    Lsp_Location all[] = {uses[0], uses[1], nav_place(&t, x_path, 1, 0, 1, 5), uses[2]};
    s64 reads = t.server->disk_reads;
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 3, paths[0], 1, 15, false)),
              nav_answer(&t, 3, nav_locations(&t, uses, 3)));
    CHECK_EQ(t.server->disk_reads, reads + 4);
    // Each request reads them again: a file may have changed since.
    CHECK_STR(nav_ask(&t, nav_references(&t.arena, 4, paths[0], 1, 15, true)),
              nav_answer(&t, 4, nav_locations(&t, all, 4)));
    CHECK_EQ(t.server->disk_reads, reads + 8);
    checks_end(&t);
}

// Waits, at most `milliseconds`, until the server has written `needle`.
static bool nav_wait_for_written(Checks_Test *t, const char *needle, s64 milliseconds) {
    s64 until = lsp_milliseconds() + milliseconds;
    lsp_lock(t->lock);
    bool found = contains(String{t->written.data, t->written.count}, needle);
    for (s64 now = lsp_milliseconds(); !found && now < until; now = lsp_milliseconds()) {
        lsp_wait(t->lock, 10);  // a write doesn't wake the test: it looks again
        found = contains(String{t->written.data, t->written.count}, needle);
    }
    lsp_unlock(t->lock);
    return found;
}

TEST(lsp_navigation_before_any_answer) {
    // The program's check takes 2 seconds. A hover once it has begun is
    // answered at once, null, as nothing has answered yet: a query never
    // waits for a check.
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_before_any_answer", "sleep", "2000");
    checks_loop_start(&t);
    checks_initialize(&t, "");
    checks_wait_for_log(&t, checks_line(&t, "program %s", t.main));
    programs_post(t.server, nav_request(&t.arena, 3, "hover", t.main, 1, 1));
    CHECK(nav_wait_for_written(&t, "{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":null}", 1500));
    lsp_lock(t.lock);
    CHECK_EQ(t.seen.count, 0);  // the check hasn't ended
    lsp_unlock(t.lock);
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"shutdown\"}"));
    programs_post(t.server, str("{\"jsonrpc\":\"2.0\",\"method\":\"exit\"}"));
    CHECK(checks_loop_wait(&t, 10000));
    CHECK_EQ(t.status, 0);
    checks_test_free(&t);
}

TEST(lsp_navigation_params) {
    // A request with no place is refused; one on a document that is no
    // file, or on a file that is nowhere, has no answer.
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_params", "index");
    checks_initialize(&t, "");
    programs_run(t.server);
    String uri = lsp_uri_from_path(&t.arena, t.main);
    String no_position = string_printf(&t.arena,
                                       "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"textDocument/hover\",\"params\":"
                                       "{\"textDocument\":{\"uri\":\"" STR_FMT "\"}}}",
                                       STR_ARG(uri));
    CHECK_STR(nav_ask(&t, no_position),
              "{\"jsonrpc\":\"2.0\",\"id\":3,\"error\":{\"code\":-32602,\"message\":\"textDocument/hover's params need "
              "a textDocument with a uri and a position\"}}\n");
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"textDocument/definition\"}")),
              "{\"jsonrpc\":\"2.0\",\"id\":4,\"error\":{\"code\":-32602,\"message\":\"textDocument/definition's params "
              "need a textDocument with a uri and a position\"}}\n");
    String half = string_printf(&t.arena,
                                "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"textDocument/typeDefinition\",\"params\":"
                                "{\"textDocument\":{\"uri\":\"" STR_FMT "\"},\"position\":{\"line\":0,\"character\":"
                                "\"one\"}}}",
                                STR_ARG(uri));
    CHECK_STR(nav_ask(&t, half),
              "{\"jsonrpc\":\"2.0\",\"id\":5,\"error\":{\"code\":-32602,\"message\":\"textDocument/typeDefinition's "
              "params need a textDocument with a uri and a position\"}}\n");
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"textDocument/references\"}")),
              "{\"jsonrpc\":\"2.0\",\"id\":8,\"error\":{\"code\":-32602,\"message\":\"textDocument/references's "
              "params need a textDocument with a uri and a position\"}}\n");
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"textDocument/documentHighlight\"}")),
              "{\"jsonrpc\":\"2.0\",\"id\":9,\"error\":{\"code\":-32602,\"message\":\"textDocument/documentHighlight's "
              "params need a textDocument with a uri and a position\"}}\n");
    String untitled = str("{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"textDocument/hover\",\"params\":"
                          "{\"textDocument\":{\"uri\":\"untitled:x\"},\"position\":{\"line\":0,\"character\":0}}}");
    CHECK_STR(nav_ask(&t, untitled), nav_answer(&t, 6, str("null")));
    CHECK_STR(nav_ask(&t, nav_request(&t.arena, 7, "definition", path_join(&t.arena, t.folder, str("none.rig")), 0, 0)),
              nav_answer(&t, 7, str("null")));
    // A file's symbols need its uri alone; the workspace's, a query.
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"textDocument/documentSymbol\",\"params\":"
                              "{\"textDocument\":{}}}")),
              "{\"jsonrpc\":\"2.0\",\"id\":10,\"error\":{\"code\":-32602,\"message\":\"textDocument/documentSymbol's "
              "params need a textDocument with a uri\"}}\n");
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"workspace/symbol\",\"params\":"
                              "{\"query\":1}}")),
              "{\"jsonrpc\":\"2.0\",\"id\":11,\"error\":{\"code\":-32602,\"message\":\"workspace/symbol's params need "
              "a query\"}}\n");
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"workspace/symbol\"}")),
              "{\"jsonrpc\":\"2.0\",\"id\":12,\"error\":{\"code\":-32602,\"message\":\"workspace/symbol's params need "
              "a query\"}}\n");
    CHECK_STR(nav_ask(&t, str("{\"jsonrpc\":\"2.0\",\"id\":13,\"method\":\"textDocument/documentSymbol\",\"params\":"
                              "{\"textDocument\":{\"uri\":\"untitled:x\"}}}")),
              nav_answer(&t, 13, str("null")));
    checks_end(&t);
}

// A request textDocument/documentSymbol, `id`, of the file at `path`.
static String nav_document_symbols(Arena *a, s64 id, String path) {
    return string_printf(a,
                         "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"method\":\"textDocument/documentSymbol\",\"params\":"
                         "{\"textDocument\":{\"uri\":\"" STR_FMT "\"}}}",
                         (long long)id, STR_ARG(lsp_uri_from_path(a, path)));
}

// A request workspace/symbol, `id`, of `query`.
static String nav_workspace_symbols(Arena *a, s64 id, const char *query) {
    return string_printf(a, "{\"jsonrpc\":\"2.0\",\"id\":%lld,\"method\":\"workspace/symbol\",\"params\":{\"query\":"
                            "\"%s\"}}",
                         (long long)id, query);
}

// The symbols ss[0..count) as a result: SymbolInformations, a file's as a
// client with no tree takes them (the unit tests' client), or, with
// `workspace`, the workspace's.
static String nav_symbols(Checks_Test *t, const Lsp_Symbol *ss, s64 count, bool workspace) {
    Array<Lsp_Symbol> all = {};
    for (s64 i = 0; i < count; i++) array_add(&all, ss[i]);
    Json_Writer w = {};
    if (workspace) {
        lsp_write_workspace_symbols(&w, all);
    } else {
        lsp_write_document_symbols(&w, all, false);
    }
    array_free(&all);
    return json_take(&t->arena, &w);
}

// A symbol named `name`, of kind `kind`, in the file at `path`: its whole
// range (l1,c1)-(l2,c2) and its name's, `name`'s length from (l1,c1), a
// child of symbol `parent`, or -1.
static Lsp_Symbol nav_symbol(Checks_Test *t, const char *name, s32 kind, String path, s64 l1, s64 c1, s64 l2,
                             s64 c2, s32 parent) {
    s64 length = (s64)strlen(name);
    String uri = lsp_uri_from_path(&t->arena, path);
    return Lsp_Symbol{str(name), kind, uri, {l1, c1}, {l2, c2}, {l1, c1}, {l1, c1 + length}, parent};
}

TEST(lsp_navigation_symbols_through_edits) {
    // main.rig declares P, a struct with a field x, and main, which calls
    // world.rig's greet. With check onSave, it is opened with the text its
    // check read and edited. A call typed inside main's body leaves main,
    // its range grown. A byte typed on to P's name takes P out, and x, its
    // field, with it, until the byte is deleted again. A byte of x's name
    // replaced, by the same byte, takes x out alone: P's range only needs
    // to map, and an edit inside it keeps it. A byte of main's name
    // replaced takes main out. P's closing brace deleted takes P out too:
    // its name is still there, but its whole range's end, in the bytes
    // deleted, doesn't map. The workspace's symbols are the top-level
    // declarations alone, never x, and need only the name: P stays there.
    const char *main_text = "#load \"world.rig\";\nP :: struct { x: int; }\nmain :: () { greet(); }\n";
    s64 p = nav_offset(main_text, 1, 0), x = nav_offset(main_text, 1, 14), m = nav_offset(main_text, 2, 0);
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_symbols_through_edits", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":["
                                     "{\"name\":\"main\",\"kind\":\"procedure\",\"file\":0,\"at\":%lld,\"range\":"
                                     "[%lld,%lld],\"visibility\":\"module\",\"display\":\"main :: ()\"},"
                                     "{\"name\":\"P\",\"kind\":\"struct\",\"file\":0,\"at\":%lld,\"range\":[%lld,%lld],"
                                     "\"visibility\":\"module\",\"display\":\"P :: struct { x: int; }\","
                                     "\"members\":[2]},"
                                     "{\"name\":\"x\",\"kind\":\"field\",\"file\":0,\"at\":%lld,\"range\":[%lld,%lld],"
                                     "\"display\":\"x: int\"},"
                                     "{\"name\":\"greet\",\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,14],"
                                     "\"visibility\":\"module\",\"display\":\"greet :: ()\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, main_text)),
                                     STR_ARG(checks_index_file(&t.arena, t.world, CHECKS_WORLD)), (long long)m,
                                     (long long)m, (long long)m + 23, (long long)p, (long long)p, (long long)p + 23,
                                     (long long)x, (long long)x, (long long)x + 7));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    // Closed, from the disk: by their names' places, main declared first in
    // the index; x under P.
    Lsp_Symbol all[] = {nav_symbol(&t, "P", 23, t.main, 1, 0, 1, 23, -1), nav_symbol(&t, "x", 8, t.main, 1, 14, 1, 21, 0),
                        nav_symbol(&t, "main", 12, t.main, 2, 0, 2, 23, -1)};
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 3, t.main)), nav_answer(&t, 3, nav_symbols(&t, all, 3, false)));
    // world.rig's own, from the same index.
    Lsp_Symbol world[] = {nav_symbol(&t, "greet", 12, t.world, 0, 0, 0, 14, -1)};
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 4, t.world)),
              nav_answer(&t, 4, nav_symbols(&t, world, 1, false)));
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", t.main, main_text), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 2, 2, 13, 2, 13, "greet(); "), lsp_milliseconds());
    CHECK_EQ(t.server->runs.count, 0);
    all[2].end = {2, 32};
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 5, t.main)), nav_answer(&t, 5, nav_symbols(&t, all, 3, false)));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 3, 1, 1, 1, 1, "Q"), lsp_milliseconds());
    Lsp_Symbol main_alone[] = {all[2]};
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 6, t.main)),
              nav_answer(&t, 6, nav_symbols(&t, main_alone, 1, false)));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 4, 1, 1, 1, 2, ""), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 7, t.main)), nav_answer(&t, 7, nav_symbols(&t, all, 3, false)));
    // x, still there, is no workspace symbol: a field has no visibility.
    Lsp_Symbol greet = nav_symbol(&t, "greet", 12, t.world, 0, 0, 0, 14, -1);
    Lsp_Symbol named[] = {greet, all[2], all[0]};
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 11, "")),
              nav_answer(&t, 11, nav_symbols(&t, named, 3, true)));
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 12, "x")), nav_answer(&t, 12, str("[]")));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 5, 1, 14, 1, 15, "x"), lsp_milliseconds());
    Lsp_Symbol no_x[] = {all[0], all[2]};
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 8, t.main)), nav_answer(&t, 8, nav_symbols(&t, no_x, 2, false)));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 6, 2, 1, 2, 2, "a"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 9, t.main)), nav_answer(&t, 9, nav_symbols(&t, all, 1, false)));
    // The workspace's symbols are the same top-level names, still there:
    // P, and greet, whose file no edit touched.
    Lsp_Symbol top[] = {greet, all[0]};
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 10, "")), nav_answer(&t, 10, nav_symbols(&t, top, 2, true)));
    lsp_handle(t.server, checks_edit(&t.arena, t.main, 7, 1, 22, 1, 23, ""), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 13, t.main)), nav_answer(&t, 13, str("[]")));
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 14, "")), nav_answer(&t, 14, nav_symbols(&t, top, 2, true)));
    checks_end(&t);
}

// A program's index of `main` (with `main_text`) and w.rig, at `w_path`,
// read with the text `w_read`: NAV_W's g, and, when `f`, its f.
static String nav_symbols_index(Checks_Test *t, String main, const char *main_text, String w_path,
                                const char *w_read, bool f) {
    return string_printf(&t->arena,
                         "{\"files\":[" STR_FMT "," STR_FMT "],\"declarations\":[{\"name\":\"g\","
                         "\"kind\":\"procedure\",\"file\":1,\"at\":0,\"range\":[0,10],\"visibility\":\"module\","
                         "\"display\":\"g :: ()\"}%s]}",
                         STR_ARG(checks_index_file(&t->arena, main, main_text)),
                         STR_ARG(checks_index_file(&t->arena, w_path, w_read)),
                         f ? ",{\"name\":\"f\",\"kind\":\"procedure\",\"file\":1,\"at\":11,\"range\":[11,27],"
                             "\"visibility\":\"module\",\"display\":\"f :: ()\"}"
                           : "");
}

TEST(lsp_navigation_symbols_stale_first) {
    // a.rig and b.rig both load w.rig, NAV_W. a's index has g alone in it,
    // b's g and f. While a's index holds the disk's text of w.rig, w.rig's
    // symbols are a's, its first program's; once a's has read another, b's;
    // once b's has too, none: null. The workspace's symbols are each
    // program's still there, each place once: g, which both hold, once.
    const char *loads = "#load \"w.rig\";\nmain :: () {}\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_symbols_stale_first", "index");
    programs_write(&t.arena, t.folder, "a.rig", loads);
    programs_write(&t.arena, t.folder, "b.rig", loads);
    programs_write(&t.arena, t.folder, "w.rig", NAV_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    checks_write_index(&t, "a", nav_symbols_index(&t, a_path, loads, w_path, NAV_W, false));
    checks_write_index(&t, "b", nav_symbols_index(&t, b_path, loads, w_path, NAV_W, true));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 3);  // main.rig's, a.rig's and b.rig's
    Lsp_Symbol g = nav_symbol(&t, "g", 12, w_path, 0, 0, 0, 10, -1);
    Lsp_Symbol f = nav_symbol(&t, "f", 12, w_path, 1, 0, 1, 16, -1);
    Lsp_Symbol from_a[] = {g}, from_b[] = {g, f}, sorted[] = {f, g};
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 3, w_path)),
              nav_answer(&t, 3, nav_symbols(&t, from_a, 1, false)));
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 4, "")), nav_answer(&t, 4, nav_symbols(&t, sorted, 2, true)));
    checks_write_index(&t, "a", nav_symbols_index(&t, a_path, loads, w_path, "g :: () {}\n", false));
    programs_post(t.server, programs_watched(&t.arena, a_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 5, w_path)),
              nav_answer(&t, 5, nav_symbols(&t, from_b, 2, false)));
    checks_write_index(&t, "b", nav_symbols_index(&t, b_path, loads, w_path, "g :: () {}\n", true));
    programs_post(t.server, programs_watched(&t.arena, b_path, 2));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    CHECK_STR(nav_ask(&t, nav_document_symbols(&t.arena, 6, w_path)), nav_answer(&t, 6, str("null")));
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 7, "")), nav_answer(&t, 7, str("[]")));
    checks_end(&t);
}

TEST(lsp_navigation_workspace_symbols_joined) {
    // As lsp_navigation_references_stale: a.rig, b.rig and c.rig load w.rig,
    // whose g each index declares, c's in another text of w.rig than the
    // disk's. With check onSave, w.rig is opened and a line put before g; b
    // is checked again with the text after the edit. a's g, mapped through
    // the edit, and b's are at the same place now: g comes once, and c's
    // not at all, its index being stale there. A query is matched in any
    // case, its letters in order; a byte typed on to g's name takes it out.
    const char *w_after = "// x\ng :: () {}\nf :: () { g(); }\n";
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_workspace_symbols_joined", "index");
    programs_write(&t.arena, t.folder, "a.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "b.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "c.rig", NAV_W_CALLER);
    programs_write(&t.arena, t.folder, "w.rig", NAV_W);
    String a_path = path_join(&t.arena, t.folder, str("a.rig"));
    String b_path = path_join(&t.arena, t.folder, str("b.rig"));
    String c_path = path_join(&t.arena, t.folder, str("c.rig"));
    String w_path = path_join(&t.arena, t.folder, str("w.rig"));
    checks_write_index(&t, "a", nav_caller_index(&t, a_path, w_path, NAV_W, 0, 21, 0));
    checks_write_index(&t, "b", nav_caller_index(&t, b_path, w_path, NAV_W, 0, 21, 0));
    checks_write_index(&t, "c", nav_caller_index(&t, c_path, w_path, "g :: () {}\n", 0, 21, 0));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 4);
    lsp_handle(t.server, programs_document(&t.arena, "didOpen", w_path, NAV_W), lsp_milliseconds());
    lsp_handle(t.server, checks_edit(&t.arena, w_path, 2, 0, 0, 0, 0, "// x\n"), lsp_milliseconds());
    checks_write_index(&t, "b", nav_caller_index(&t, b_path, w_path, w_after, 5, 26, 0));
    programs_post(t.server, checks_save(&t.arena, b_path));
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 5);
    Lsp_Symbol g[] = {nav_symbol(&t, "g", 12, w_path, 1, 0, 1, 10, -1)};
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 3, "")), nav_answer(&t, 3, nav_symbols(&t, g, 1, true)));
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 4, "G")), nav_answer(&t, 4, nav_symbols(&t, g, 1, true)));
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 5, "gg")), nav_answer(&t, 5, str("[]")));
    lsp_handle(t.server, checks_edit(&t.arena, w_path, 3, 1, 1, 1, 1, "x"), lsp_milliseconds());
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 6, "")), nav_answer(&t, 6, str("[]")));
    checks_end(&t);
}

TEST(lsp_navigation_workspace_symbols_order) {
    // main.rig declares f in both branches of an #if, both top-level, then
    // gx and g; its index lists them backwards. The workspace's symbols
    // are both fs, by their places, each its own, then g before gx, which
    // it starts.
    const char *main_text = "#load \"world.rig\";\n#if OS == .WINDOWS { f :: () {} } else { f :: () {} }\n"
                            "gx :: () {}\ng :: () {}\n";
    s64 f1 = nav_offset(main_text, 1, 21), f2 = nav_offset(main_text, 1, 41);
    s64 gx = nav_offset(main_text, 2, 0), g = nav_offset(main_text, 3, 0);
    Checks_Test t;
    checks_begin(&t, "lsp_navigation_workspace_symbols_order", "index");
    programs_write(&t.arena, t.folder, "main.rig", main_text);
    checks_write_index(&t, "main",
                       string_printf(&t.arena,
                                     "{\"files\":[" STR_FMT "],\"declarations\":["
                                     "{\"name\":\"g\",\"kind\":\"procedure\",\"file\":0,\"at\":%lld,\"range\":"
                                     "[%lld,%lld],\"visibility\":\"module\",\"display\":\"g :: ()\"},"
                                     "{\"name\":\"gx\",\"kind\":\"procedure\",\"file\":0,\"at\":%lld,\"range\":"
                                     "[%lld,%lld],\"visibility\":\"module\",\"display\":\"gx :: ()\"},"
                                     "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":%lld,\"range\":"
                                     "[%lld,%lld],\"visibility\":\"module\",\"display\":\"f :: ()\"},"
                                     "{\"name\":\"f\",\"kind\":\"procedure\",\"file\":0,\"at\":%lld,\"range\":"
                                     "[%lld,%lld],\"visibility\":\"module\",\"display\":\"f :: ()\"}]}",
                                     STR_ARG(checks_index_file(&t.arena, t.main, main_text)), (long long)g,
                                     (long long)g, (long long)g + 10, (long long)gx, (long long)gx,
                                     (long long)gx + 11, (long long)f2, (long long)f2, (long long)f2 + 10,
                                     (long long)f1, (long long)f1, (long long)f1 + 10));
    checks_initialize(&t, "\"check\":\"onSave\"");
    programs_run(t.server);
    CHECK_EQ(t.seen.count, 1);
    Lsp_Symbol sorted[] = {nav_symbol(&t, "f", 12, t.main, 1, 21, 1, 31, -1),
                           nav_symbol(&t, "f", 12, t.main, 1, 41, 1, 51, -1),
                           nav_symbol(&t, "g", 12, t.main, 3, 0, 3, 10, -1),
                           nav_symbol(&t, "gx", 12, t.main, 2, 0, 2, 11, -1)};
    CHECK_STR(nav_ask(&t, nav_workspace_symbols(&t.arena, 3, "")), nav_answer(&t, 3, nav_symbols(&t, sorted, 4, true)));
    checks_end(&t);
}
