// lsp_diagnostics.cpp: the diagnostics rig lsp publishes, joined and
// written (see lsp_diagnostics.h).

#include "lsp_diagnostics.h"

#include "json.h"

// A diagnostic to sort, and where it was in the list: of two equal ones,
// the one that came first stays first, which qsort alone doesn't promise.
struct Lsp_Sorted_Diagnostic {
    Lsp_Diagnostic d;
    s64 order;
};

static int lsp_compare_positions(Lsp_Position x, Lsp_Position y) {
    if (x.line != y.line) return x.line < y.line ? -1 : 1;
    if (x.character != y.character) return x.character < y.character ? -1 : 1;
    return 0;
}

// Byte by byte, a shorter string before a longer one it starts.
static int lsp_compare_strings(String x, String y) {
    s64 n = x.count < y.count ? x.count : y.count;
    int c = n ? memcmp(x.data, y.data, (size_t)n) : 0;
    if (c) return c < 0 ? -1 : 1;
    return x.count < y.count ? -1 : x.count > y.count ? 1 : 0;
}

// By start, end and message: 0 for two that are the same diagnostic.
static int lsp_compare_diagnostics(const Lsp_Diagnostic *x, const Lsp_Diagnostic *y) {
    int c = lsp_compare_positions(x->start, y->start);
    if (!c) c = lsp_compare_positions(x->end, y->end);
    if (!c) c = lsp_compare_strings(x->message, y->message);
    return c;
}

static int lsp_compare_sorted(const void *a, const void *b) {
    const Lsp_Sorted_Diagnostic *x = (const Lsp_Sorted_Diagnostic *)a, *y = (const Lsp_Sorted_Diagnostic *)b;
    int c = lsp_compare_diagnostics(&x->d, &y->d);
    if (c) return c;
    return x->order < y->order ? -1 : x->order > y->order ? 1 : 0;
}

void lsp_diagnostics_join(Array<Lsp_Diagnostic> *ds) {
    if (ds->count < 2) return;
    Array<Lsp_Sorted_Diagnostic> sorted = {};
    for (s64 i = 0; i < ds->count; i++) array_add(&sorted, Lsp_Sorted_Diagnostic{(*ds)[i], i});
    qsort(sorted.data, (size_t)sorted.count, sizeof(Lsp_Sorted_Diagnostic), lsp_compare_sorted);
    ds->count = 0;
    for (s64 i = 0; i < sorted.count; i++) {
        Lsp_Diagnostic *d = &sorted[i].d;
        if (ds->count && lsp_compare_diagnostics(&(*ds)[ds->count - 1], d) == 0) {
            array_free(&d->related);
            continue;
        }
        array_add(ds, *d);
    }
    array_free(&sorted);
}

void lsp_diagnostics_free(Array<Lsp_Diagnostic> *ds) {
    for (s64 i = 0; i < ds->count; i++) array_free(&(*ds)[i].related);
    array_free(ds);
}

// {"start":{"line":L,"character":C},"end":{...}}
static void lsp_write_range(Json_Writer *w, Lsp_Position start, Lsp_Position end) {
    json_begin_object(w);
    Lsp_Position ends[2] = {start, end};
    for (s64 i = 0; i < 2; i++) {
        json_write_key(w, str(i == 0 ? "start" : "end"));
        json_begin_object(w);
        json_write_key(w, str("line"));
        json_write_s64(w, ends[i].line);
        json_write_key(w, str("character"));
        json_write_s64(w, ends[i].character);
        json_end_object(w);
    }
    json_end_object(w);
}

// Writes the diagnostics array (lsp_diagnostics_json).
static void lsp_write_diagnostics(Arena *a, Json_Writer *w, Array<Lsp_Diagnostic> ds, bool related_information) {
    json_begin_array(w);
    for (s64 i = 0; i < ds.count; i++) {
        const Lsp_Diagnostic *d = &ds[i];
        // The message, with the lines that aren't relatedInformation after
        // it, a line each.
        String message = d->message;
        s64 linked = 0;
        for (s64 k = 0; k < d->related.count; k++) {
            const Lsp_Diagnostic_Related *r = &d->related.data[k];
            if (related_information && r->uri.count) {
                linked++;
            } else {
                message = string_printf(a, STR_FMT "\n" STR_FMT, STR_ARG(message), STR_ARG(r->message));
            }
        }
        json_begin_object(w);
        json_write_key(w, str("range"));
        lsp_write_range(w, d->start, d->end);
        json_write_key(w, str("severity"));
        json_write_s64(w, 1);
        json_write_key(w, str("source"));
        json_write_string(w, str("rig"));
        json_write_key(w, str("message"));
        json_write_string(w, message);
        if (linked) {
            json_write_key(w, str("relatedInformation"));
            json_begin_array(w);
            for (s64 k = 0; k < d->related.count; k++) {
                const Lsp_Diagnostic_Related *r = &d->related.data[k];
                if (!r->uri.count) continue;
                json_begin_object(w);
                json_write_key(w, str("location"));
                json_begin_object(w);
                json_write_key(w, str("uri"));
                json_write_string(w, r->uri);
                json_write_key(w, str("range"));
                lsp_write_range(w, r->start, r->end);
                json_end_object(w);
                json_write_key(w, str("message"));
                json_write_string(w, r->message);
                json_end_object(w);
            }
            json_end_array(w);
        }
        json_end_object(w);
    }
    json_end_array(w);
}

String lsp_diagnostics_json(Arena *a, Array<Lsp_Diagnostic> ds, bool related_information) {
    Json_Writer w = {};
    lsp_write_diagnostics(a, &w, ds, related_information);
    return json_take(a, &w);
}

String lsp_publish_json(Arena *a, String uri, s64 version, Array<Lsp_Diagnostic> ds, bool related_information) {
    Json_Writer w = {};
    json_begin_object(&w);
    json_write_key(&w, str("jsonrpc"));
    json_write_string(&w, str("2.0"));
    json_write_key(&w, str("method"));
    json_write_string(&w, str("textDocument/publishDiagnostics"));
    json_write_key(&w, str("params"));
    json_begin_object(&w);
    json_write_key(&w, str("uri"));
    json_write_string(&w, uri);
    if (version >= 0) {
        json_write_key(&w, str("version"));
        json_write_s64(&w, version);
    }
    json_write_key(&w, str("diagnostics"));
    lsp_write_diagnostics(a, &w, ds, related_information);
    json_end_object(&w);
    json_end_object(&w);
    return json_take(a, &w);
}

s64 lsp_name_end(String text, s64 at) {
    if (at < 0) at = 0;
    if (at > text.count) at = text.count;
    while (at < text.count) {
        u8 c = text.data[at];
        bool name = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        if (!name) break;
        at++;
    }
    return at;
}
