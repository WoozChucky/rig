// json.h: JSON (RFC 8259), read into a tree and written out (issue #311).
// rig lsp speaks it with the editor, JSON-RPC 2.0 messages, and reads the
// index rig lsp-check writes in it; rig lsp-check reads its input in it
// and writes that index with the writer here (issue #310).
//
// The reader takes all of RFC 8259 and nothing more: one value, with white
// space (space, tab, LF, CR) around it; no comments, no trailing commas, no
// leading zeros, no NaN. Where the RFC leaves a choice, it chooses so:
// - Strings are UTF-8, and a byte in one that isn't part of valid UTF-8
//   (a byte no character starts with, a character cut short, an overlong
//   form, a surrogate, one past U+10FFFF) is read as U+FFFD, the
//   replacement character, each such byte one, as the writer writes it: a
//   message whose text holds one is taken, not refused, and a string the
//   reader gives is always valid UTF-8. Outside a string such a byte is no
//   JSON, and refuses the text.
// - A \uD800-\uDBFF escape followed by a \uDC00-\uDFFF one is one
//   character, the pair UTF-16 makes of it (\ud83d\ude00 is U+1F600); a
//   surrogate without its other half is U+FFFD, the replacement character,
//   as an editor would show it.
// - An object keeps every member, in the order written, duplicate keys
//   included; json_get gives the first of them.
// - Arrays and objects nest at most JSON_MAX_DEPTH deep, so a hostile
//   message can't run the reader, which recurses, out of stack.
//
// The writer writes compact JSON (no white space) that is always valid,
// whatever bytes it's given: a byte that isn't part of valid UTF-8 is
// written as U+FFFD, so a file's text or a program's output that isn't
// UTF-8 never makes a message the editor refuses.

#pragma once

#include "base.h"

enum Json_Kind {
    JSON_NULL,
    JSON_FALSE,
    JSON_TRUE,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT,
};

struct Json;

struct Json_Member {
    String key;  // its escapes decoded, as a string's text
    Json *value;
};

// One value. Everything a parse makes, the strings included, is in the
// arena given to json_parse, so the text it read can go.
struct Json {
    Json_Kind kind;
    // A number's text as written (-2.5e3), which json_s64 and json_scaled
    // read and the writer writes back unchanged; a string's bytes with its
    // escapes decoded. Empty for the others.
    String text;
    Json **items;          // an array's, in order
    Json_Member *members;  // an object's, in the order written
    s64 count;             // how many items or members
};

// How deep arrays and objects may nest: [[1]] is 2 deep.
const s32 JSON_MAX_DEPTH = 512;

// The text `text` read as one JSON value, into the arena: true with *out
// its tree. False with *out null and *why, in the arena, "byte N: MESSAGE",
// N the 0-based offset in `text` where the problem is found:
//
//   expected a value, found X
//   expected ':', found X
//   expected ',' or '}', found X
//   expected ',' or ']', found X
//   expected a string as a key, found X
//   expected '"', found the end of the text
//   expected a digit, found X                   (after '-', '.', 'e')
//   expected the end of the text, found X       (01: the value is 0)
//   a control character (0xNN) in a string
//   '\' followed by X isn't an escape
//   '\u' needs four hex digits
//   nested deeper than 512
//
// X is 'c' for a byte from '!' to '~', "the end of the text", or "byte
// 0xNN" for any other. An escape's problems are at its '\'.
bool json_parse(Arena *a, String text, Json **out, String *why);

// The first member of `object` named `key`, or null: also when `object` is
// null or no object, so a chain of lookups needs one check at its end.
Json *json_get(const Json *object, const char *key);

// A string's text, or a boolean: false when `j` is null or another kind.
bool json_string(const Json *j, String *out);
bool json_bool(const Json *j, bool *out);

// A number written as an integer (no '.', no exponent) that fits in an
// s64: false for any other value, 1.0 and 1e2 included.
bool json_s64(const Json *j, s64 *out);

// A number times 10^decimals, when that is an integer that fits in an s64
// (a fraction and an exponent allowed): seconds read as milliseconds with
// 3, 0.3 giving 300 and 2e1 20000. False for any other value, a number
// with digits left after the point (0.0001 with 3) or too big included.
// It works on the digits, never on a double, so it is exact.
bool json_scaled(const Json *j, s32 decimals, s64 *out);

// The same, but rounded to the nearest integer, a half away from zero, when
// digits are left after the point: 0.0004 with 3 is 0, 1.2345 1235, -0.0005
// -1. False for a value that isn't a number or, rounded, doesn't fit.
bool json_rounded(const Json *j, s32 decimals, s64 *out);

// Writes JSON into `out`, compact, a value at a time:
//
//   Json_Writer w = {};
//   json_begin_object(&w);
//   json_write_key(&w, str("id"));
//   json_write_s64(&w, 1);
//   json_end_object(&w);
//   String text = json_take(a, &w);   // {"id":1}
//
// after_value says a value was the last thing written, so the next one
// needs a comma before it; a key's value never does. The calls must make
// valid JSON (a key only inside an object, before each of its values):
// the writer places commas, and checks nothing else.
struct Json_Writer {
    Array<u8> out;
    bool after_value;
};

void json_begin_object(Json_Writer *w);
void json_end_object(Json_Writer *w);
void json_begin_array(Json_Writer *w);
void json_end_array(Json_Writer *w);
void json_write_key(Json_Writer *w, String key);

// `s` as a JSON string: '"' and '\' escaped, \b \f \n \r \t for those
// bytes, \u00XX (lower-case hex) for any other byte below 0x20, every other
// byte as it is, but a byte that isn't part of valid UTF-8, which is
// written as U+FFFD (EF BF BD). 0x7F, which JSON allows, is written as is.
void json_write_string(Json_Writer *w, String s);
void json_write_s64(Json_Writer *w, s64 value);
void json_write_bool(Json_Writer *w, bool value);
void json_write_null(Json_Writer *w);

// A tree json_parse made (or one built like it), as its value: a number as
// its text, a string as json_write_string writes it, members and items in
// their order.
void json_write_json(Json_Writer *w, const Json *j);

// What was written, copied into the arena; the writer is emptied, its
// memory freed, and can be used again.
String json_take(Arena *a, Json_Writer *w);
