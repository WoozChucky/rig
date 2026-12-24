// diag.cpp: collecting and printing errors (see diag.h for the format).

#include "diag.h"
#include "lexer.h"  // lex_token_end, for diag_fill_ends

s32 diag_add_file(Diagnostics *d, String path, String text) {
    s32 index = (s32)d->files.count;
    array_add(&d->files, {string_copy(&d->arena, path), text, {}, {}, false, index, {}});
    return index;
}

void diag_locate_file(Diagnostics *d, s32 file, String directory, bool windows) {
    Source_File *f = &d->files[file];
    f->directory = string_copy(&d->arena, directory);
    f->absolute_path = path_absolute(&d->arena, directory, f->path, windows);
}

void diag_error_v(Diagnostics *d, Position start, Position end, const char *fmt, va_list args) {
    // vsnprintf twice: once to measure, once to write. Each reads the
    // arguments from the start, so the first reads a copy.
    va_list measure;
    va_copy(measure, args);
    int n = vsnprintf(nullptr, 0, fmt, measure);
    va_end(measure);
    char *text = (char *)arena_alloc(&d->arena, (u64)n + 1, 1);
    vsnprintf(text, (size_t)n + 1, fmt, args);

    // An error inside an instance of a generic procedure takes the chain
    // the checker set (spec 7.11), copied: the checker's text may not
    // outlive it.
    String context = d->context.count ? string_copy(&d->arena, d->context) : String{};
    array_add(&d->messages, {start, end, {(const u8 *)text, n}, {}, context});
    d->error_count++;
}

void diag_error(Diagnostics *d, Position pos, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    diag_error_v(d, pos, {}, fmt, args);
    va_end(args);
}

void diag_error_range(Diagnostics *d, Position start, Position end, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    diag_error_v(d, start, end, fmt, args);
    va_end(args);
}

void diag_fill_ends(Diagnostics *d) {
    for (s64 i = 0; i < d->messages.count; i++) {
        Diagnostic *m = &d->messages[i];
        if (m->end.line != 0 || m->pos.line == 0) continue;
        s64 line = diag_file_line_start(d, m->pos.file, m->pos.line);
        m->end = {m->pos.file, m->pos.line, lex_token_end(d->files[m->pos.file].text, line, m->pos)};
    }
}

void diag_withdraw(Diagnostics *d, const bool *withdrawn) {
    // One pass: each kept message moves down over the withdrawn ones before
    // it. Their text stays in the arena, freed with the rest.
    s64 kept = 0;
    for (s64 i = 0; i < d->messages.count; i++) {
        if (withdrawn[i]) {
            d->error_count--;
        } else {
            d->messages[kept++] = d->messages[i];
        }
    }
    d->messages.count = kept;
}

void diag_add_lines(Diagnostics *d, String lines) {
    RIG_ASSERT(d->messages.count > 0);
    d->messages[d->messages.count - 1].lines = string_copy(&d->arena, lines);
}

s64 diag_line_start(String text, s32 line) {
    s64 start = text.count >= 3 && memcmp(text.data, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
    for (s32 l = 1; l < line && start < text.count; start++) {
        if (text.data[start] == '\n') l++;
    }
    return start;
}

const Array<s64> *diag_line_starts(Diagnostics *d, s32 file) {
    Source_File *f = &d->files[file];
    if (!f->line_starts.count) {
        // Line 1 starts after a byte-order mark, each later one after a '\n'.
        array_add(&f->line_starts, diag_line_start(f->text, 1));
        for (s64 i = 0; i < f->text.count; i++) {
            if (f->text.data[i] == '\n') array_add(&f->line_starts, i + 1);
        }
    }
    return &f->line_starts;
}

s64 diag_file_line_start(Diagnostics *d, s32 file, s32 line) {
    const Array<s64> *starts = diag_line_starts(d, file);
    // Past the table's last line is the text's end, unless rig ran out of
    // memory making the table and is printing the errors as it exits: it was
    // cut short then, and the line is looked for in the text.
    if (line > starts->count) return diag_line_start(d->files[file].text, line);
    return starts->data[line > 1 ? line - 1 : 0];
}

// The text of the line that starts at byte `start`, without its line break.
static String source_line(String text, s64 start) {
    s64 end = start;
    while (end < text.count && text.data[end] != '\n') end++;
    if (end > start && text.data[end - 1] == '\r') end--;
    return string_slice(text, start, end - start);
}

// Whether x comes before y: file by file in load order (Source_File.order),
// then line and column.
static bool comes_before(Diagnostics *d, Position x, Position y) {
    if (x.file != y.file) return d->files[x.file].order < d->files[y.file].order;
    if (x.line != y.line) return x.line < y.line;
    return x.col < y.col;
}

// A merge sort, bottom up: runs of 1, 2, 4... messages are merged in pairs,
// from one buffer into the other, until one run holds them all. It's stable
// (of two messages at the same place, the left run's goes first), and it
// takes n log n steps however the messages came. An insertion sort would be
// shorter, but slow on a program of many files: the checker reports after
// every file has been lexed and parsed, so a checker error in the first
// file would be moved back past every later file's syntax and #load
// errors.
void diag_sort(Diagnostics *d) {
    s64 n = d->messages.count;
    Array<Diagnostic> other = {};
    array_reserve(&other, n);
    Diagnostic *from = d->messages.data;
    Diagnostic *to = other.data;
    for (s64 width = 1; width < n; width *= 2) {
        for (s64 left = 0; left < n; left += 2 * width) {
            s64 middle = left + width < n ? left + width : n;
            s64 end = middle + width < n ? middle + width : n;
            s64 i = left, k = middle, out = left;
            while (i < middle && k < end) {
                to[out++] = comes_before(d, from[k].pos, from[i].pos) ? from[k++] : from[i++];
            }
            while (i < middle) to[out++] = from[i++];
            while (k < end) to[out++] = from[k++];
        }
        Diagnostic *sorted = to;
        to = from;
        from = sorted;
    }
    if (from != d->messages.data) memcpy(d->messages.data, from, (size_t)n * sizeof(Diagnostic));
    array_free(&other);
}

static void append(Array<u8> *out, String s) {
    for (s64 i = 0; i < s.count; i++) array_add(out, s.data[i]);
}

String diag_render(Arena *a, Diagnostics *d) {
    Array<u8> out = {};
    for (s64 i = 0; i < d->messages.count; i++) {
        Diagnostic *m = &d->messages[i];
        Source_File *file = &d->files[m->pos.file];
        append(&out, string_printf(a, STR_FMT ":%d:%d: error: " STR_FMT "\n", STR_ARG(file->path), m->pos.line,
                             m->pos.col, STR_ARG(m->message)));

        // The line, then the caret under the column. Each byte before the
        // column becomes a space, except a tab, which stays a tab, so the
        // caret lines up however wide tabs are drawn.
        String line = source_line(file->text, diag_file_line_start(d, m->pos.file, m->pos.line));
        append(&out, str("    "));
        append(&out, line);
        append(&out, str("\n    "));
        for (s64 c = 0; c < m->pos.col - 1; c++) {
            array_add(&out, c < line.count && line.data[c] == '\t' ? (u8)'\t' : (u8)' ');
        }
        append(&out, str("^\n"));
        // Then its lines, if it has any: a failed #run's frames; then its
        // instance chain, if it's inside an instance of a generic procedure.
        append(&out, m->lines);
        append(&out, m->context);
    }
    String result = string_copy(a, {out.data, out.count});
    array_free(&out);
    return result;
}

void diag_print(Diagnostics *d) {
    Arena a = arena_make();
    String text = diag_render(&a, d);
    // stdout is buffered when it's a pipe: the #runs' output still in the
    // buffer would otherwise come out after the diagnostics.
    fflush(stdout);
    fwrite(text.data, 1, (size_t)text.count, stderr);
    fflush(stderr);
    arena_free(&a);
}

// The diagnostics a process ending now must print (diag_print_at_exit), or
// null: rig printed them itself, or there's no compilation under way.
static Diagnostics *printed_at_exit;

// Whether print_at_exit has begun (diag_at_exit_began).
static bool at_exit_began;

// The atexit handler. A #run's code that calls C's exit() ends the process
// from inside the checker or a top-level run, where rig would print what it
// found only later: they come out here instead, before the C runtime's own
// end flushes the streams, and after what the runs printed (diag_print
// flushes stdout first). The checker's at_exit, set while it runs, takes
// back the messages it would have withdrawn at its end (checker.cpp's
// withdraw_at_exit) before they're sorted. It runs too when rig itself
// exits meanwhile (out of memory, say), and printing allocates, as at_exit
// may: the pointer is cleared first, so an exit from inside it (out of
// memory again) prints nothing more. A library's C that calls its own
// exit runs it too: on Linux that exit is glibc's, whose atexit this is;
// on Windows it is ucrtbase.dll's, which the compiler's static C runtime
// doesn't share, and whose exit runs it through the compiler's _cexit
// (os_windows.cpp's os_exit_through_ucrtbase). An exit inside a run ends
// the process before interp_run puts the compiler's thread back in its own
// "C" locale, so that is done here first (spec 10.8): on Windows, when the
// locale isn't "C", the C runtime converts what it writes to a console
// from the locale's code page to the console's, which would garble the
// UTF-8 of a source line or a path, as a run's "de-DE" (code page 1252)
// makes é "Ã©".
static void print_at_exit() {
    at_exit_began = true;
    Diagnostics *d = printed_at_exit;
    printed_at_exit = nullptr;
    if (!d) return;
    os_c_locale_for_compiler();
    if (d->at_exit) d->at_exit(d->at_exit_data);
    diag_sort(d);
    diag_print(d);
}

void diag_print_at_exit(Diagnostics *d) {
    static bool registered = false;
    if (!registered) {
        atexit(print_at_exit);
        registered = true;
    }
    printed_at_exit = d;
}

bool diag_at_exit_began() {
    return at_exit_began;
}

void diag_free(Diagnostics *d) {
    for (s64 i = 0; i < d->files.count; i++) array_free(&d->files[i].line_starts);
    array_free(&d->files);
    array_free(&d->messages);
    arena_free(&d->arena);
    d->error_count = 0;
}
