// test_json.cpp: JSON (src/json.h), the language server's messages and
// rig lsp-check's index (issue #311): every kind read and written back,
// escapes and surrogates, a string's bytes that aren't UTF-8 read as
// U+FFFD, each refusal at its byte, numbers read exactly and rounded, and
// strings always written as valid JSON.

#include "test.h"

#include "../../src/json.h"

// `text` parsed, checked to succeed; null when it didn't.
static Json *json_parsed(Arena *a, String text) {
    Json *j = nullptr;
    String why = {};
    bool ok = json_parse(a, text, &j, &why);
    if (!ok) fprintf(stderr, "  json_parse: " STR_FMT "\n", STR_ARG(why));
    CHECK(ok);
    return ok ? j : nullptr;
}

static Json *json_parsed(Arena *a, const char *text) {
    return json_parsed(a, str(text));
}

// The tree written back by the writer.
static String json_written(Arena *a, const Json *j) {
    Json_Writer w = {};
    json_write_json(&w, j);
    return json_take(a, &w);
}

// Why `text` is refused; empty when it isn't.
static String json_refusal(Arena *a, String text) {
    Json *j = nullptr;
    String why = {};
    bool ok = json_parse(a, text, &j, &why);
    CHECK(!ok);
    CHECK(j == nullptr);
    return ok ? String{} : why;
}

static String json_refusal(Arena *a, const char *text) {
    return json_refusal(a, str(text));
}

// Whether `s` is exactly the `count` bytes `bytes`.
static bool json_bytes_are(String s, const u8 *bytes, s64 count) {
    return s.count == count && memcmp(s.data, bytes, (size_t)count) == 0;
}

// The string `text` (a JSON string) reads to.
static String json_string_of(Arena *a, const char *text) {
    Json *j = json_parsed(a, text);
    String s = {};
    CHECK(j && json_string(j, &s));
    return s;
}

// `s` written as a JSON string.
static String json_string_written(Arena *a, String s) {
    Json_Writer w = {};
    json_write_string(&w, s);
    return json_take(a, &w);
}

TEST(json_reads_every_kind_and_writes_it_back) {
    Arena a = {};
    Json *j = json_parsed(&a, "{\"a\": [1, -2.5e3, true, false, null, \"x\"], \"b\": {}, \"c\": [], \"d\": \"\"}");
    if (!j) return;
    CHECK_EQ(j->kind, JSON_OBJECT);
    CHECK_EQ(j->count, 4);
    CHECK_STR(json_written(&a, j), "{\"a\":[1,-2.5e3,true,false,null,\"x\"],\"b\":{},\"c\":[],\"d\":\"\"}");
    Json *array = json_get(j, "a");
    CHECK(array && array->kind == JSON_ARRAY);
    if (!array) return;
    CHECK_EQ(array->count, 6);
    CHECK_EQ(array->items[0]->kind, JSON_NUMBER);
    CHECK_STR(array->items[1]->text, "-2.5e3");
    bool b = false;
    CHECK(json_bool(array->items[2], &b) && b);
    CHECK(json_bool(array->items[3], &b) && !b);
    CHECK_EQ(array->items[4]->kind, JSON_NULL);
    String s = {};
    CHECK(json_string(array->items[5], &s));
    CHECK_STR(s, "x");
    CHECK(json_get(j, "z") == nullptr);
    CHECK(json_get(json_get(j, "d"), "x") == nullptr);
    CHECK(json_get(nullptr, "x") == nullptr);
    // The wrong kind, or no value, is no string and no boolean.
    CHECK(!json_string(array->items[0], &s));
    CHECK(!json_bool(nullptr, &b));
    // White space, all four kinds, around the value and between tokens.
    Json *spaced = json_parsed(&a, " \t\r\n{ \"a\" :\r\n[ 1 ,\t2 ] }\n ");
    if (spaced) CHECK_STR(json_written(&a, spaced), "{\"a\":[1,2]}");
    // Empty containers with white space inside, as a client that
    // pretty-prints its messages writes them.
    Json *empty = json_parsed(&a, "{ \"a\" : [ ] , \"b\" : {\n} }");
    if (empty) CHECK_STR(json_written(&a, empty), "{\"a\":[],\"b\":{}}");
    // Containers with items, read after siblings of their own, as every
    // message nests its "params": each keeps its own items, not those
    // collected before it.
    const char *nested_text = "[1,[2,3],{\"k\":[4,5]},{\"a\":{\"b\":1,\"c\":2},\"d\":3}]";
    Json *nested = json_parsed(&a, nested_text);
    if (nested) {
        CHECK_STR(json_written(&a, nested), nested_text);
        s64 c = 0;
        CHECK(nested->count == 4 && json_s64(json_get(json_get(nested->items[3], "a"), "c"), &c));
        CHECK_EQ(c, 2);
    }
    arena_free(&a);
}

TEST(json_tree_outlives_its_text) {
    Arena a = {};
    // The text read from a buffer then overwritten, as the server reuses
    // the one it reads messages into: keys, strings and numbers stay.
    const char *message = "{\"k\":\"text\",\"n\":12}";
    s64 count = (s64)strlen(message);
    u8 *buffer = arena_new_array<u8>(&a, count);
    memcpy(buffer, message, (size_t)count);
    Json *j = json_parsed(&a, String{buffer, count});
    memset(buffer, '#', (size_t)count);
    if (!j) return;
    CHECK(j->count == 2);
    CHECK_STR(j->members[0].key, "k");
    CHECK_STR(j->members[1].key, "n");
    String s = {};
    CHECK(json_string(json_get(j, "k"), &s));
    CHECK_STR(s, "text");
    Json *n = json_get(j, "n");
    CHECK(n && n->kind == JSON_NUMBER);
    if (n) CHECK_STR(n->text, "12");
    arena_free(&a);
}

TEST(json_reads_escapes) {
    Arena a = {};
    String s = json_string_of(&a, R"("\"\\\/\b\f\n\r\t\u00e9\ud83d\ude00\u0000")");
    static const u8 decoded[] = {'"', '\\', '/', '\b', '\f', '\n', '\r', '\t', 0xC3, 0xA9, 0xF0, 0x9F, 0x98, 0x80, 0x00};
    CHECK(json_bytes_are(s, decoded, sizeof decoded));
    // Written back, '/' needs no escape, and U+00E9 and U+1F600 are written
    // as their UTF-8.
    CHECK_STR(json_string_written(&a, s), R"("\"\\/\b\f\n\r\t)" "\xC3\xA9\xF0\x9F\x98\x80" R"(\u0000")");
    // A surrogate without its other half is U+FFFD, whatever follows it:
    // nothing, another character, or an escape that isn't a low surrogate,
    // which is read as its own character.
    static const u8 replacement[] = {0xEF, 0xBF, 0xBD};
    static const u8 replacement_x[] = {0xEF, 0xBF, 0xBD, 'x'};
    static const u8 replacement_a[] = {0xEF, 0xBF, 0xBD, 'A'};
    CHECK(json_bytes_are(json_string_of(&a, R"("\ud83d")"), replacement, 3));
    CHECK(json_bytes_are(json_string_of(&a, R"("\ude00x")"), replacement_x, 4));
    CHECK(json_bytes_are(json_string_of(&a, R"("\ud83dA")"), replacement_a, 4));
    CHECK(json_bytes_are(json_string_of(&a, R"("\ud83d\u0041")"), replacement_a, 4));
    // Hex digits are read in either case.
    static const u8 upper[] = {0xF0, 0x9F, 0x98, 0x80, 0xC3, 0xA9};
    CHECK(json_bytes_are(json_string_of(&a, R"("\uD83D\uDE00\u00E9")"), upper, sizeof upper));
    // UTF-8 as it is, 2-, 3- and 4-byte characters and spaces, is the
    // string's text: without escapes, and with one, which the decoding
    // pass copies it around.
    static const u8 raw[] = {'a', ' ', 0xC3, 0xA9, 0xE2, 0x82, 0xAC, 0xF0, 0x9F, 0x98, 0x80, ' ', 'b'};
    CHECK(json_bytes_are(json_string_of(&a, "\"a \xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80 b\""), raw, sizeof raw));
    static const u8 raw_escaped[] = {0xC3, 0xA9, '\n', ' ', 0xE2, 0x82, 0xAC, 0xF0, 0x9F, 0x98, 0x80};
    CHECK(json_bytes_are(json_string_of(&a, "\"\xc3\xa9\\n \xe2\x82\xac\xf0\x9f\x98\x80\""), raw_escaped,
                         sizeof raw_escaped));
    // A byte that isn't part of valid UTF-8 is read as U+FFFD, each one,
    // as the writer writes it: a lone one, an overlong form, a surrogate, a
    // character cut short, one past U+10FFFF; with escapes around them too.
    CHECK_STR(json_string_of(&a, "\"a\xff\""), "a\xEF\xBF\xBD");
    CHECK_STR(json_string_of(&a, "\"a\xc0\xaf\""), "a\xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK_STR(json_string_of(&a, "\"\xed\xa0\x80\""), "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK_STR(json_string_of(&a, "\"\xe2\x82\""), "\xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK_STR(json_string_of(&a, "\"\xf4\x90\x80\x80x\""),
              "\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD" "x");
    CHECK_STR(json_string_of(&a, "\"\\n\xff\\t\xff\xff\""), "\n\xEF\xBF\xBD\t\xEF\xBF\xBD\xEF\xBF\xBD");
    CHECK_STR(json_string_of(&a, "\"\xc3\xa9\xff\""), "\xC3\xA9\xEF\xBF\xBD");
    // In a key too.
    Json *invalid = json_parsed(&a, "{\"k\xff\":1}");
    CHECK(json_get(invalid, "k\xEF\xBF\xBD") != nullptr);
    // A key's escapes are decoded as a string's.
    Json *j = json_parsed(&a, R"({"\u0061b":1})");
    CHECK(json_get(j, "ab") != nullptr);
    arena_free(&a);
}

TEST(json_refuses_with_a_place) {
    Arena a = {};
    CHECK_STR(json_refusal(&a, "{\"a\":}"), "byte 5: expected a value, found '}'");
    CHECK_STR(json_refusal(&a, "[1,]"), "byte 3: expected a value, found ']'");
    CHECK_STR(json_refusal(&a, "01"), "byte 1: expected the end of the text, found '1'");
    CHECK_STR(json_refusal(&a, "{\"a\" 1}"), "byte 5: expected ':', found '1'");
    CHECK_STR(json_refusal(&a, "{\"a\":1 \"b\":2}"), "byte 7: expected ',' or '}', found '\"'");
    CHECK_STR(json_refusal(&a, "[1 2]"), "byte 3: expected ',' or ']', found '2'");
    CHECK_STR(json_refusal(&a, "{1:2}"), "byte 1: expected a string as a key, found '1'");
    CHECK_STR(json_refusal(&a, "\"abc"), "byte 4: expected '\"', found the end of the text");
    CHECK_STR(json_refusal(&a, R"("a\qb")"), "byte 2: '\\' followed by 'q' isn't an escape");
    CHECK_STR(json_refusal(&a, R"("\u12G4")"), "byte 1: '\\u' needs four hex digits");
    // The text ending inside an escape: after the '\', and among the hex
    // digits, where nothing past the text may be read.
    CHECK_STR(json_refusal(&a, R"("\)"), "byte 1: '\\' followed by the end of the text isn't an escape");
    CHECK_STR(json_refusal(&a, R"("\u12)"), "byte 1: '\\u' needs four hex digits");
    CHECK_STR(json_refusal(&a, "\"a\tb\""), "byte 2: a control character (0x09) in a string");
    CHECK_STR(json_refusal(&a, "\"a\x1f" "b\""), "byte 2: a control character (0x1f) in a string");
    CHECK_STR(json_refusal(&a, "-"), "byte 1: expected a digit, found the end of the text");
    CHECK_STR(json_refusal(&a, "1."), "byte 2: expected a digit, found the end of the text");
    CHECK_STR(json_refusal(&a, "1e+"), "byte 3: expected a digit, found the end of the text");
    CHECK_STR(json_refusal(&a, "tru"), "byte 0: expected a value, found 't'");
    CHECK_STR(json_refusal(&a, ""), "byte 0: expected a value, found the end of the text");
    CHECK_STR(json_refusal(&a, "\xc3\xa9"), "byte 0: expected a value, found byte 0xc3");
    // White space is a byte too, two hex digits always, where none is
    // skipped.
    CHECK_STR(json_refusal(&a, "- "), "byte 1: expected a digit, found byte 0x20");
    CHECK_STR(json_refusal(&a, "-\t"), "byte 1: expected a digit, found byte 0x09");

    // JSON_MAX_DEPTH arrays inside each other are read; one more isn't.
    for (s64 depth = 512; depth <= 513; depth++) {
        u8 *text = arena_new_array<u8>(&a, 2 * depth);
        memset(text, '[', (size_t)depth);
        memset(text + depth, ']', (size_t)depth);
        Json *j = nullptr;
        String why = {};
        bool ok = json_parse(&a, String{text, 2 * depth}, &j, &why);
        if (depth == 512) {
            CHECK(ok);
        } else {
            CHECK(!ok);
            CHECK_STR(why, "byte 512: nested deeper than 512");
        }
    }
    // Objects as well: {"a":{"a":...1...}}, the 513th '{' at byte 512 * 5.
    for (s64 depth = 512; depth <= 513; depth++) {
        s64 count = 6 * depth + 1;
        u8 *text = arena_new_array<u8>(&a, count);
        for (s64 i = 0; i < depth; i++) memcpy(text + 5 * i, "{\"a\":", 5);
        text[5 * depth] = '1';
        memset(text + 5 * depth + 1, '}', (size_t)depth);
        Json *j = nullptr;
        String why = {};
        bool ok = json_parse(&a, String{text, count}, &j, &why);
        if (depth == 512) {
            CHECK(ok);
        } else {
            CHECK(!ok);
            CHECK_STR(why, "byte 2560: nested deeper than 512");
        }
    }
    // Depth counts the containers around a value, not those before it: 600
    // empty arrays and 600 empty objects side by side are read.
    {
        s64 pairs = 600;
        s64 count = 1 + 6 * pairs + 2;
        u8 *text = arena_new_array<u8>(&a, count);
        text[0] = '[';
        for (s64 i = 0; i < pairs; i++) memcpy(text + 1 + 6 * i, "[],{},", 6);
        memcpy(text + 1 + 6 * pairs, "0]", 2);
        Json *j = json_parsed(&a, String{text, count});
        CHECK(j && j->count == 2 * pairs + 1);
    }
    arena_free(&a);
}

TEST(json_reads_numbers) {
    Arena a = {};
    struct Integer {
        const char *text;
        s64 value;
    };
    static const Integer integers[] = {
        {"0", 0},
        {"-7", -7},
        {"9223372036854775807", INT64_MAX},
        {"-9223372036854775808", INT64_MIN},
    };
    for (const Integer &integer : integers) {
        s64 value = 1;
        CHECK(json_s64(json_parsed(&a, integer.text), &value));
        CHECK_EQ(value, integer.value);
    }
    // Past an s64, a fraction or an exponent, or no number at all.
    static const char *not_integers[] = {"9223372036854775808", "1.0", "1e2", "\"1\""};
    for (const char *text : not_integers) {
        s64 value = 0;
        CHECK(!json_s64(json_parsed(&a, text), &value));
    }
    s64 none = 0;
    CHECK(!json_s64(nullptr, &none));

    struct Scaled {
        const char *text;
        s64 value;
    };
    static const Scaled scaled[] = {
        {"10", 10000},  {"0.3", 300},  {"1.25", 1250},    {"2e1", 20000},
        {"-0.5", -500}, {"5e-1", 500}, {"1500E-3", 1500}, {"1.5E+1", 15000},
    };
    for (const Scaled &s : scaled) {
        s64 value = 0;
        CHECK(json_scaled(json_parsed(&a, s.text), 3, &value));
        CHECK_EQ(value, s.value);
    }
    s64 value = 0;
    CHECK(!json_scaled(json_parsed(&a, "0.0001"), 3, &value));  // not an integer
    CHECK(!json_scaled(json_parsed(&a, "1e-4"), 3, &value));    // not an integer
    CHECK(!json_scaled(json_parsed(&a, "1e30"), 3, &value));    // too big
    // Too big only once the zeros the power adds are counted, and just
    // small enough.
    CHECK(!json_scaled(json_parsed(&a, "1e19"), 0, &value));
    CHECK(!json_scaled(json_parsed(&a, "9223372036854776e3"), 0, &value));
    CHECK(json_scaled(json_parsed(&a, "922337203685477580e1"), 0, &value));
    CHECK_EQ(value, (s64)9223372036854775800);
    // Too big in the digits themselves, and just small enough.
    CHECK(!json_scaled(json_parsed(&a, "9223372036854775.808"), 3, &value));
    CHECK(json_scaled(json_parsed(&a, "9223372036854775.807"), 3, &value));
    CHECK_EQ(value, INT64_MAX);
    // Exponents too long for an s64, unless they stop growing as they're
    // read: 18446744073709551626 is 2^64 + 10, which wraps to 10, and
    // with the fraction's digit 2^64 + 1 would wrap to a power of 0.
    CHECK(!json_scaled(json_parsed(&a, "1e18446744073709551626"), 0, &value));
    CHECK(!json_scaled(json_parsed(&a, "1e99999999999999999999"), 0, &value));
    CHECK(!json_scaled(json_parsed(&a, "0.1e18446744073709551617"), 0, &value));
    CHECK(!json_scaled(json_parsed(&a, "1e99999999999999999999999"), 3, &value));
    CHECK(!json_scaled(json_parsed(&a, "1e-99999999999999999999999"), 3, &value));  // not an integer
    value = 1;
    CHECK(json_scaled(json_parsed(&a, "0e99999999999999999999"), 3, &value));
    CHECK_EQ(value, 0);

    // Rounded: to the nearest, a half away from zero; what fits exactly is
    // json_scaled's.
    struct {
        const char *text;
        s64 value;
    } rounded[] = {{"1.2344", 1234},   {"1.2345", 1235},    {"1.2346", 1235},  {"0.0004", 0},     {"0.0005", 1},
                   {"-0.0005", -1},    {"-1.2344", -1234},  {"2.5e-4", 0},     {"5e-4", 1},       {"9.9999", 10000},
                   {"0.5", 500},       {"1e-99999999999999999999999", 0},   {"123456e-7", 12},
                   {"0.00049999", 0},  {"0.0004999e1", 5},  {"10", 10000}};
    for (auto &r : rounded) {
        value = 7;
        CHECK(json_rounded(json_parsed(&a, r.text), 3, &value));
        if (value != r.value) fprintf(stderr, "  %s: %lld\n", r.text, (long long)value);
        CHECK_EQ(value, r.value);
    }
    CHECK(json_rounded(json_parsed(&a, "9223372036854775.8074"), 3, &value));
    CHECK_EQ(value, INT64_MAX);
    CHECK(!json_rounded(json_parsed(&a, "9223372036854775.8075"), 3, &value));  // too big, rounded
    CHECK(!json_rounded(json_parsed(&a, "1e30"), 3, &value));
    CHECK(!json_rounded(json_parsed(&a, "\"1\""), 3, &value));
    arena_free(&a);
}

TEST(json_keeps_duplicate_keys) {
    Arena a = {};
    Json *j = json_parsed(&a, "{\"a\":1,\"a\":2}");
    if (!j) return;
    CHECK_EQ(j->count, 2);
    s64 value = 0;
    CHECK(json_s64(json_get(j, "a"), &value));
    CHECK_EQ(value, 1);
    CHECK_STR(json_written(&a, j), "{\"a\":1,\"a\":2}");
    arena_free(&a);
}

TEST(json_writes_strings_validly) {
    Arena a = {};
    CHECK_STR(json_string_written(&a, str("a\x01" "b")), "\"a\\u0001b\"");
    CHECK_STR(json_string_written(&a, str("\x1b")), "\"\\u001b\"");
    CHECK_STR(json_string_written(&a, str("\x7f")), "\"\x7f\"");
    // A byte that isn't part of valid UTF-8 is U+FFFD, each byte of a
    // character cut short one of its own.
    CHECK_STR(json_string_written(&a, str("a\xff" "b")), "\"a\xEF\xBF\xBD" "b\"");
    CHECK_STR(json_string_written(&a, str("\xe2\x82")), "\"\xEF\xBF\xBD\xEF\xBF\xBD\"");
    CHECK_STR(json_string_written(&a, str("\xe2\x82\xac")), "\"\xe2\x82\xac\"");
    // A run longer than the writer's room doubled, written whole.
    char *long_run = arena_new_array<char>(&a, 300 + 3);
    long_run[0] = '"';
    memset(long_run + 1, 'x', 300);
    long_run[301] = '"';
    long_run[302] = 0;
    CHECK_STR(json_string_written(&a, String{(u8 *)long_run + 1, 300}), long_run);
    arena_free(&a);
}

TEST(json_writer_places_commas) {
    Arena a = {};
    Json_Writer w = {};
    json_begin_object(&w);
    json_write_key(&w, str("k"));
    json_begin_array(&w);
    json_write_s64(&w, 1);
    json_write_bool(&w, true);
    json_write_null(&w);
    json_write_string(&w, str("s"));
    json_begin_object(&w);
    json_end_object(&w);
    json_end_array(&w);
    json_end_object(&w);
    CHECK_STR(json_take(&a, &w), "{\"k\":[1,true,null,\"s\",{}]}");
    // Taken, the writer is empty and starts again.
    CHECK_EQ(w.out.count, 0);
    json_write_s64(&w, -9);
    CHECK_STR(json_take(&a, &w), "-9");
    // A key is escaped as a string is, and reads back the same.
    String key = str("C:\\x\"y\n");
    json_begin_object(&w);
    json_write_key(&w, key);
    json_write_s64(&w, 1);
    json_end_object(&w);
    String text = json_take(&a, &w);
    CHECK_STR(text, "{\"C:\\\\x\\\"y\\n\":1}");
    Json *j = json_parsed(&a, text);
    CHECK(j && j->count == 1 && string_eq(j->members[0].key, key));
    arena_free(&a);
}
