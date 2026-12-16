// lsp_diagnostics.h: the diagnostics rig lsp publishes (issue #311), as the
// editor shows them: a file's, once its programs' indexes have given them
// and the server has made their offsets the editor's positions (lsp.cpp's
// lsp_file_diagnostics), joined into one list, and written as the protocol's
// textDocument/publishDiagnostics notification. Nothing here knows of the
// server: positions come in, JSON goes out.
//
// A file may be in several programs, and each program's check says what it
// finds in it, so the same error can come twice: a file two programs #load,
// with an error of its own, which both find. The design shows it once: the
// diagnostics are sorted by where they start, then where they end, then by
// message, and one whose range and message are an earlier one's is dropped,
// with its related lines (lsp_diagnostics_join). A Rig diagnostic is always
// an error (spec 9 has no warnings), so each is written with severity 1
// (Error) and the source "rig".
//
// A diagnostic's related lines are the lines rig prints after its caret: a
// generic's instance chain ("in 'max' with T = V, called at main.rig:5:10"),
// "... 12 more calls". When the client can show related information
// (capabilities.textDocument.publishDiagnostics.relatedInformation), each line
// that names a place is a DiagnosticRelatedInformation, a location and its
// message, which the editor shows as a link; any other line, and every line
// for a client that can't, is added to the message after a line break, in
// order, so nothing rig says is lost.

#pragma once

#include "base.h"
#include "lsp_text.h"

// A line said after a diagnostic: the place it names, in the editor's
// positions, the file's URI empty for a line that names none.
struct Lsp_Diagnostic_Related {
    String uri;
    Lsp_Position start, end;
    String message;
};

// A diagnostic as the editor gets it: its range in the file's text as it is
// now, in the negotiated position encoding, its message, and its related
// lines, in order. `related` is on the heap: lsp_diagnostics_free frees it.
struct Lsp_Diagnostic {
    Lsp_Position start, end;
    String message;
    Array<Lsp_Diagnostic_Related> related;
};

// Sorts `ds` by start, then end (line, then character), then message (byte
// by byte), and drops each whose range and message are those of one before
// it, its related lines freed: of equal ones, the first kept is the one that
// came first, with its related lines.
void lsp_diagnostics_join(Array<Lsp_Diagnostic> *ds);

// Frees every diagnostic's related lines, and the array.
void lsp_diagnostics_free(Array<Lsp_Diagnostic> *ds);

// The diagnostics array of a publishDiagnostics notification, in the arena:
// [{"range":{"start":{"line":L,"character":C},"end":{...}},"severity":1,
// "source":"rig","message":M[,"relatedInformation":[{"location":{"uri":U,
// "range":R},"message":M},...]]},...]. With `related_information`, the lines
// with a place are relatedInformation, and the others are added to the
// message, each after a '\n'; without it, every line is. A diagnostic with
// no line in relatedInformation has no such key.
String lsp_diagnostics_json(Arena *a, Array<Lsp_Diagnostic> ds, bool related_information);

// The whole notification, in the arena: {"jsonrpc":"2.0","method":
// "textDocument/publishDiagnostics","params":{"uri":U,["version":V,]
// "diagnostics":[...]}}, the array as lsp_diagnostics_json writes it. A
// version below 0 is left out: a closed file's diagnostics belong to no
// version of a document.
String lsp_publish_json(Arena *a, String uri, s64 version, Array<Lsp_Diagnostic> ds, bool related_information);

// Writes a Range into `w`: {"start":{"line":L,"character":C},"end":{...}}.
// Every range rig lsp sends is written so, its questions' answers
// (lsp_navigation.h) too.
void lsp_write_range(Json_Writer *w, Lsp_Position start, Lsp_Position end);

// Where the name that starts at `at` in `text` ends: past the ASCII
// letters, digits and '_' from `at` on; `at` itself when none starts there.
// An `at` past the text's end is its end; a negative one is 0.
s64 lsp_name_end(String text, s64 at);
