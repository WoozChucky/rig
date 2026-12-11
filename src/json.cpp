// json.cpp: JSON read into a tree and written out (see json.h).

#include "json.h"

// ---------------------------------------------------------------------------
// Reading
//
// Recursive descent, one function for each kind of value, over the text as
// bytes. An array's items and an object's members are gathered on two
// stacks shared by the whole parse, each container's on top of those of the
// containers around it, and copied into the arena when it closes, at their
// final count: two heap arrays for the whole parse, not one per container.

struct Json_Parser {
    Arena *a;
    String text;
    s64 at;                      // the next byte to read
    s32 depth;                   // the arrays and objects open around `at`
    Array<Json *> items;         // the items of the arrays being read
    Array<Json_Member> members;  // the members of the objects being read
    String why;                  // the problem, once there is one
};

static bool json_is_space(u8 c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static bool json_is_digit(u8 c) {
    return c >= '0' && c <= '9';
}

static void json_skip_space(Json_Parser *p) {
    while (p->at < p->text.count && json_is_space(p->text.data[p->at])) p->at++;
}

// Whether the byte at p->at is `c` (false at the end of the text).
static bool json_next_is(Json_Parser *p, u8 c) {
    return p->at < p->text.count && p->text.data[p->at] == c;
}

static bool json_digit_next(Json_Parser *p) {
    return p->at < p->text.count && json_is_digit(p->text.data[p->at]);
}

// The byte at `at` as a message names it: 'c' when it shows as itself,
// "byte 0xNN" when it doesn't (white space, a control character, a byte of
// a multi-byte character), or the end of the text.
static String json_found(Arena *a, String text, s64 at) {
    if (at >= text.count) return str("the end of the text");
    u8 c = text.data[at];
    if (c >= '!' && c <= '~') return string_printf(a, "'%c'", c);
    return string_printf(a, "byte 0x%02x", c);
}

// Records the problem at `at`. Returns false, for the callers that return
// it; every function gives up as soon as one it calls fails, so the first
// problem is the only one.
static bool json_fail(Json_Parser *p, s64 at, String message) {
    p->why = string_printf(p->a, "byte %lld: " STR_FMT, (long long)at, STR_ARG(message));
    return false;
}

// "expected WHAT, found X", X the byte at `at`.
static bool json_expected(Json_Parser *p, s64 at, const char *what) {
    return json_fail(p, at, string_printf(p->a, "expected %s, found " STR_FMT, what,
                                          STR_ARG(json_found(p->a, p->text, at))));
}

static Json *json_new(Json_Parser *p, Json_Kind kind) {
    Json *j = arena_new<Json>(p->a);
    j->kind = kind;
    return j;
}

// The four hex digits at s.data[at], as a number in *out when it isn't
// null: false when there aren't four there.
static bool json_hex4(String s, s64 at, u32 *out) {
    if (s.count - at < 4) return false;
    u32 value = 0;
    for (s64 i = at; i < at + 4; i++) {
        u8 c = s.data[i];
        u32 digit;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        } else {
            return false;
        }
        value = value << 4 | digit;
    }
    if (out) *out = value;
    return true;
}

// The string whose opening '"' is at p->at, its escapes decoded, in the
// arena; p->at moves past its closing '"'.
//
// Two passes. The first checks every byte up to the closing quote (no
// control characters, valid escapes) and finds that quote, counting the
// bytes that aren't part of valid UTF-8. A string without escapes or such
// bytes, most of them, is then its bytes as they are, copied; any other is
// decoded by a second pass, which can't fail, into room for as many bytes
// as the string's text has, and two more for each byte that isn't UTF-8,
// which becomes U+FFFD's three: no escape decodes to more bytes than it is
// written in (\u00e9 is 6 bytes for 2, a surrogate pair 12 for 4).
static bool json_read_string(Json_Parser *p, String *out) {
    String t = p->text;
    s64 start = p->at + 1;
    bool escaped = false;
    s64 invalid = 0;
    s64 i = start;
    for (;;) {
        if (i == t.count) return json_expected(p, i, "'\"'");
        u8 c = t.data[i];
        if (c == '"') break;
        if (c < 0x20) return json_fail(p, i, string_printf(p->a, "a control character (0x%02x) in a string", c));
        if (c == '\\') {
            escaped = true;
            u8 e = i + 1 < t.count ? t.data[i + 1] : 0;
            if (e == 'u') {
                if (!json_hex4(t, i + 2, nullptr)) return json_fail(p, i, str("'\\u' needs four hex digits"));
                i += 6;
            } else if (e == '"' || e == '\\' || e == '/' || e == 'b' || e == 'f' || e == 'n' || e == 'r' ||
                       e == 't') {
                i += 2;
            } else {
                return json_fail(p, i, string_printf(p->a, "'\\' followed by " STR_FMT " isn't an escape",
                                                     STR_ARG(json_found(p->a, t, i + 1))));
            }
        } else if (c >= 0x80) {
            // A byte that isn't part of valid UTF-8 is U+FFFD, as the
            // writer writes it: an editor's text with one is taken, not
            // refused.
            int length = utf8_length(t, i);
            if (length == 0) invalid++;
            i += length ? length : 1;
        } else {
            i++;
        }
    }
    p->at = i + 1;
    String raw = string_slice(t, start, i - start);
    if (!escaped && !invalid) {
        *out = string_copy(p->a, raw);
        return true;
    }

    u8 *bytes = arena_new_array<u8>(p->a, raw.count + 2 * invalid);
    s64 n = 0;
    for (s64 k = 0; k < raw.count;) {
        u8 c = raw.data[k];
        if (c >= 0x80) {
            int length = utf8_length(raw, k);
            if (length == 0) {
                memcpy(bytes + n, "\xEF\xBF\xBD", 3);
                n += 3;
                k++;
            } else {
                memcpy(bytes + n, raw.data + k, (size_t)length);
                n += length;
                k += length;
            }
            continue;
        }
        if (c != '\\') {
            bytes[n++] = c;
            k++;
            continue;
        }
        u8 e = raw.data[k + 1];
        if (e != 'u') {
            switch (e) {
            case 'b': bytes[n++] = '\b'; break;
            case 'f': bytes[n++] = '\f'; break;
            case 'n': bytes[n++] = '\n'; break;
            case 'r': bytes[n++] = '\r'; break;
            case 't': bytes[n++] = '\t'; break;
            default: bytes[n++] = e; break;  // '"', '\' and '/' are themselves
            }
            k += 2;
            continue;
        }
        u32 code = 0;
        json_hex4(raw, k + 2, &code);
        k += 6;
        // A high surrogate and the low one right after it are one character
        // past U+FFFF, as UTF-16 writes it. Either half alone is no
        // character, and becomes U+FFFD; what follows a lone high one,
        // another escape included, is read as itself.
        if (code >= 0xd800 && code <= 0xdbff) {
            u32 low = 0;
            if (k + 1 < raw.count && raw.data[k] == '\\' && raw.data[k + 1] == 'u' && json_hex4(raw, k + 2, &low) &&
                low >= 0xdc00 && low <= 0xdfff) {
                code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                k += 6;
            } else {
                code = 0xfffd;
            }
        } else if (code >= 0xdc00 && code <= 0xdfff) {
            code = 0xfffd;
        }
        // archive.cpp's (the unity build sees its static functions).
        n += utf8_put(code, bytes + n);
    }
    *out = String{bytes, n};
    return true;
}

// A number, its text kept as written: -?(0|[1-9][0-9]*)(.[0-9]+)?([eE][+-]?[0-9]+)?
// A leading zero ends the integer part, so 01 is the number 0 followed by
// a 1 the caller refuses.
static Json *json_number(Json_Parser *p) {
    s64 start = p->at;
    if (json_next_is(p, '-')) p->at++;
    if (!json_digit_next(p)) {
        json_expected(p, p->at, "a digit");
        return nullptr;
    }
    if (json_next_is(p, '0')) {
        p->at++;
    } else {
        while (json_digit_next(p)) p->at++;
    }
    if (json_next_is(p, '.')) {
        p->at++;
        if (!json_digit_next(p)) {
            json_expected(p, p->at, "a digit");
            return nullptr;
        }
        while (json_digit_next(p)) p->at++;
    }
    if (json_next_is(p, 'e') || json_next_is(p, 'E')) {
        p->at++;
        if (json_next_is(p, '+') || json_next_is(p, '-')) p->at++;
        if (!json_digit_next(p)) {
            json_expected(p, p->at, "a digit");
            return nullptr;
        }
        while (json_digit_next(p)) p->at++;
    }
    Json *j = json_new(p, JSON_NUMBER);
    j->text = string_copy(p->a, string_slice(p->text, start, p->at - start));
    return j;
}

static Json *json_value(Json_Parser *p);

// An array or an object opens at p->at: one more level, unless that is one
// too many.
static bool json_open(Json_Parser *p) {
    if (p->depth == JSON_MAX_DEPTH) {
        return json_fail(p, p->at, string_printf(p->a, "nested deeper than %d", JSON_MAX_DEPTH));
    }
    p->depth++;
    p->at++;
    json_skip_space(p);
    return true;
}

static Json *json_array(Json_Parser *p) {
    if (!json_open(p)) return nullptr;
    s64 first = p->items.count;
    if (json_next_is(p, ']')) {
        p->at++;
    } else {
        for (;;) {
            Json *item = json_value(p);
            if (!item) return nullptr;
            array_add(&p->items, item);
            json_skip_space(p);
            if (json_next_is(p, ',')) {
                p->at++;
            } else if (json_next_is(p, ']')) {
                p->at++;
                break;
            } else {
                json_expected(p, p->at, "',' or ']'");
                return nullptr;
            }
        }
    }
    p->depth--;
    Json *j = json_new(p, JSON_ARRAY);
    j->count = p->items.count - first;
    j->items = arena_new_array<Json *>(p->a, j->count);
    if (j->count) memcpy(j->items, p->items.data + first, sizeof(Json *) * (size_t)j->count);
    p->items.count = first;
    return j;
}

static Json *json_object(Json_Parser *p) {
    if (!json_open(p)) return nullptr;
    s64 first = p->members.count;
    if (json_next_is(p, '}')) {
        p->at++;
    } else {
        for (;;) {
            json_skip_space(p);
            if (!json_next_is(p, '"')) {
                json_expected(p, p->at, "a string as a key");
                return nullptr;
            }
            Json_Member member = {};
            if (!json_read_string(p, &member.key)) return nullptr;
            json_skip_space(p);
            if (!json_next_is(p, ':')) {
                json_expected(p, p->at, "':'");
                return nullptr;
            }
            p->at++;
            member.value = json_value(p);
            if (!member.value) return nullptr;
            array_add(&p->members, member);
            json_skip_space(p);
            if (json_next_is(p, ',')) {
                p->at++;
            } else if (json_next_is(p, '}')) {
                p->at++;
                break;
            } else {
                json_expected(p, p->at, "',' or '}'");
                return nullptr;
            }
        }
    }
    p->depth--;
    Json *j = json_new(p, JSON_OBJECT);
    j->count = p->members.count - first;
    j->members = arena_new_array<Json_Member>(p->a, j->count);
    if (j->count) memcpy(j->members, p->members.data + first, sizeof(Json_Member) * (size_t)j->count);
    p->members.count = first;
    return j;
}

// Whether the text at p->at is `word` (true, false or null); p->at moves
// past it when it is.
static bool json_take_word(Json_Parser *p, const char *word) {
    s64 n = (s64)strlen(word);
    if (p->text.count - p->at < n || memcmp(p->text.data + p->at, word, (size_t)n) != 0) return false;
    p->at += n;
    return true;
}

// The value at p->at, after any white space.
static Json *json_value(Json_Parser *p) {
    json_skip_space(p);
    if (p->at == p->text.count) {
        json_expected(p, p->at, "a value");
        return nullptr;
    }
    u8 c = p->text.data[p->at];
    if (c == '{') return json_object(p);
    if (c == '[') return json_array(p);
    if (c == '-' || json_is_digit(c)) return json_number(p);
    if (c == '"') {
        String s = {};
        if (!json_read_string(p, &s)) return nullptr;
        Json *j = json_new(p, JSON_STRING);
        j->text = s;
        return j;
    }
    if (json_take_word(p, "true")) return json_new(p, JSON_TRUE);
    if (json_take_word(p, "false")) return json_new(p, JSON_FALSE);
    if (json_take_word(p, "null")) return json_new(p, JSON_NULL);
    // tru, or anything else no value starts with: the problem is where the
    // value should start.
    json_expected(p, p->at, "a value");
    return nullptr;
}

bool json_parse(Arena *a, String text, Json **out, String *why) {
    Json_Parser p = {};
    p.a = a;
    p.text = text;
    Json *j = json_value(&p);
    if (j) {
        json_skip_space(&p);
        if (p.at != text.count) {
            json_expected(&p, p.at, "the end of the text");
            j = nullptr;
        }
    }
    array_free(&p.items);
    array_free(&p.members);
    *out = j;
    if (!j) *why = p.why;
    return j != nullptr;
}

Json *json_get(const Json *object, const char *key) {
    if (!object || object->kind != JSON_OBJECT) return nullptr;
    String k = str(key);
    for (s64 i = 0; i < object->count; i++) {
        if (string_eq(object->members[i].key, k)) return object->members[i].value;
    }
    return nullptr;
}

bool json_string(const Json *j, String *out) {
    if (!j || j->kind != JSON_STRING) return false;
    *out = j->text;
    return true;
}

bool json_bool(const Json *j, bool *out) {
    if (!j || (j->kind != JSON_TRUE && j->kind != JSON_FALSE)) return false;
    *out = j->kind == JSON_TRUE;
    return true;
}

bool json_s64(const Json *j, s64 *out) {
    if (!j || j->kind != JSON_NUMBER) return false;
    for (s64 i = 0; i < j->text.count; i++) {
        u8 c = j->text.data[i];
        if (c == '.' || c == 'e' || c == 'E') return false;
    }
    return json_scaled(j, 0, out);
}

// The k-th of a number's digits, `digits` its first: the integer part's,
// then, past the point, the fraction's.
static u64 json_digit(const u8 *digits, s64 integer_count, s64 k) {
    return (u64)(digits[k < integer_count ? k : k + 1] - '0');
}

// The number is read as a run of digits D, the integer part's then the
// fraction's, times a power of ten: 1.25e1 is 125 times 10^(1 - 2). Scaled
// by 10^decimals, it is an integer when the power, counting D's trailing
// zeros into it, isn't negative; and it fits when D's significant digits,
// then as many zeros as the power says, stay within an s64. Each step is
// checked against the limit before it's taken, so nothing overflows, and
// an exponent of any length stops growing once it reaches 10^15 (it stays
// below 10^16): past the length of any text in memory, so neither D's
// trailing zeros nor the fraction's digits, which the power adds and takes
// away, can bring the power of a held exponent back to between 0 and 19,
// where it could give an s64.
// json_scaled, and with `round` json_rounded: the digits a negative power
// would leave after the point are dropped, the first of them deciding the
// rounding.
static bool json_scale(const Json *j, s32 decimals, bool round, s64 *out) {
    if (!j || j->kind != JSON_NUMBER) return false;
    String t = j->text;
    s64 i = 0;
    bool negative = i < t.count && t.data[i] == '-';
    if (negative) i++;
    s64 integer_start = i;
    while (i < t.count && json_is_digit(t.data[i])) i++;
    s64 integer_count = i - integer_start;
    s64 fraction_count = 0;
    if (i < t.count && t.data[i] == '.') {
        i++;
        s64 fraction_start = i;
        while (i < t.count && json_is_digit(t.data[i])) i++;
        fraction_count = i - fraction_start;
    }
    s64 exponent = 0;
    if (i < t.count && (t.data[i] == 'e' || t.data[i] == 'E')) {
        i++;
        bool exponent_negative = i < t.count && t.data[i] == '-';
        if (i < t.count && (t.data[i] == '-' || t.data[i] == '+')) i++;
        while (i < t.count && json_is_digit(t.data[i])) {
            if (exponent < 1000000000000000) exponent = exponent * 10 + (t.data[i] - '0');
            i++;
        }
        if (exponent_negative) exponent = -exponent;
    }
    s64 count = integer_count + fraction_count;
    if (i != t.count || integer_count == 0) return false;  // not a number's text

    const u8 *digits = t.data + integer_start;
    s64 lead = 0;
    while (lead < count && json_digit(digits, integer_count, lead) == 0) lead++;
    if (lead == count) {
        *out = 0;  // zero, -0 and 0e99 included
        return true;
    }
    s64 last = count - 1;
    while (json_digit(digits, integer_count, last) == 0) last--;
    s64 power = exponent + decimals - fraction_count + (count - 1 - last);
    // Rounded, the last digit kept is `last` less the digits dropped, and
    // the one after it, when it's 5 or more, adds one: a half goes away
    // from zero. Dropping them all, or more, leaves none.
    bool up = false;
    if (round && power < 0) {
        s64 dropped = -power;
        s64 kept_last = dropped > last - lead + 1 ? lead - 2 : last - dropped;
        up = kept_last + 1 >= lead && kept_last + 1 <= last && json_digit(digits, integer_count, kept_last + 1) >= 5;
        last = kept_last;
        power = 0;
    }
    if (power < 0 || power > 19) return false;
    u64 limit = negative ? (u64)1 << 63 : ((u64)1 << 63) - 1;
    u64 value = 0;
    for (s64 k = lead; k <= last; k++) {
        u64 d = json_digit(digits, integer_count, k);
        if (value > (limit - d) / 10) return false;
        value = value * 10 + d;
    }
    if (up) {
        if (value == limit) return false;
        value++;
    }
    for (s64 k = 0; k < power; k++) {
        if (value > limit / 10) return false;
        value *= 10;
    }
    *out = negative ? (s64)(0 - value) : (s64)value;
    return true;
}

bool json_scaled(const Json *j, s32 decimals, s64 *out) {
    return json_scale(j, decimals, false, out);
}

bool json_rounded(const Json *j, s32 decimals, s64 *out) {
    return json_scale(j, decimals, true, out);
}

// ---------------------------------------------------------------------------
// Writing

// `count` bytes at the end, the room doubling as array_add's does, or more
// when they need more.
static void json_put(Json_Writer *w, const void *bytes, s64 count) {
    if (count == 0) return;
    s64 needed = w->out.count + count;
    if (needed > w->out.capacity) {
        s64 doubled = w->out.capacity == 0 ? 8 : w->out.capacity * 2;
        array_reserve(&w->out, needed > doubled ? needed : doubled);
    }
    memcpy(w->out.data + w->out.count, bytes, (size_t)count);
    w->out.count = needed;
}

static void json_put_byte(Json_Writer *w, u8 c) {
    array_add(&w->out, c);
}

// A comma when a value came last: before the next item or member.
static void json_before_value(Json_Writer *w) {
    if (w->after_value) json_put_byte(w, ',');
}

// `s` in quotes, escaped (json_write_string). The bytes that need nothing
// are copied a run at a time.
static void json_put_string(Json_Writer *w, String s) {
    json_put_byte(w, '"');
    s64 run = 0;  // the first byte not copied yet
    for (s64 i = 0; i < s.count;) {
        u8 c = s.data[i];
        if (c >= 0x80) {
            int length = utf8_length(s, i);
            if (length > 0) {
                i += length;
                continue;
            }
        } else if (c >= 0x20 && c != '"' && c != '\\') {
            i++;
            continue;
        }
        json_put(w, s.data + run, i - run);
        switch (c) {
        case '"': json_put(w, "\\\"", 2); break;
        case '\\': json_put(w, "\\\\", 2); break;
        case '\b': json_put(w, "\\b", 2); break;
        case '\f': json_put(w, "\\f", 2); break;
        case '\n': json_put(w, "\\n", 2); break;
        case '\r': json_put(w, "\\r", 2); break;
        case '\t': json_put(w, "\\t", 2); break;
        default:
            if (c < 0x20) {
                char escape[8];
                snprintf(escape, sizeof escape, "\\u%04x", c);
                json_put(w, escape, 6);
            } else {
                json_put(w, "\xEF\xBF\xBD", 3);  // U+FFFD for a byte that isn't UTF-8
            }
            break;
        }
        i++;
        run = i;
    }
    json_put(w, s.data + run, s.count - run);
    json_put_byte(w, '"');
}

void json_begin_object(Json_Writer *w) {
    json_before_value(w);
    json_put_byte(w, '{');
    w->after_value = false;
}

void json_end_object(Json_Writer *w) {
    json_put_byte(w, '}');
    w->after_value = true;
}

void json_begin_array(Json_Writer *w) {
    json_before_value(w);
    json_put_byte(w, '[');
    w->after_value = false;
}

void json_end_array(Json_Writer *w) {
    json_put_byte(w, ']');
    w->after_value = true;
}

void json_write_key(Json_Writer *w, String key) {
    json_before_value(w);
    json_put_string(w, key);
    json_put_byte(w, ':');
    w->after_value = false;
}

void json_write_string(Json_Writer *w, String s) {
    json_before_value(w);
    json_put_string(w, s);
    w->after_value = true;
}

void json_write_s64(Json_Writer *w, s64 value) {
    json_before_value(w);
    char digits[24];
    int n = snprintf(digits, sizeof digits, "%lld", (long long)value);
    json_put(w, digits, n);
    w->after_value = true;
}

void json_write_bool(Json_Writer *w, bool value) {
    json_before_value(w);
    if (value) {
        json_put(w, "true", 4);
    } else {
        json_put(w, "false", 5);
    }
    w->after_value = true;
}

void json_write_null(Json_Writer *w) {
    json_before_value(w);
    json_put(w, "null", 4);
    w->after_value = true;
}

void json_write_json(Json_Writer *w, const Json *j) {
    switch (j->kind) {
    case JSON_NULL: json_write_null(w); break;
    case JSON_FALSE: json_write_bool(w, false); break;
    case JSON_TRUE: json_write_bool(w, true); break;
    case JSON_NUMBER:
        json_before_value(w);
        json_put(w, j->text.data, j->text.count);
        w->after_value = true;
        break;
    case JSON_STRING: json_write_string(w, j->text); break;
    case JSON_ARRAY:
        json_begin_array(w);
        for (s64 i = 0; i < j->count; i++) json_write_json(w, j->items[i]);
        json_end_array(w);
        break;
    case JSON_OBJECT:
        json_begin_object(w);
        for (s64 i = 0; i < j->count; i++) {
            json_write_key(w, j->members[i].key);
            json_write_json(w, j->members[i].value);
        }
        json_end_object(w);
        break;
    }
}

String json_take(Arena *a, Json_Writer *w) {
    String text = string_copy(a, String{w->out.data, w->out.count});
    array_free(&w->out);
    w->after_value = false;
    return text;
}
