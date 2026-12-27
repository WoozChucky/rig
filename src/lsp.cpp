// lsp.cpp: rig lsp, the language server (see lsp.h).
//
// A message's way through the server:
// - The reader thread (lsp_read_input) reads stdin 64 KiB at a time into a
//   buffer and takes each whole message out of it (lsp_frame_take), posting
//   its body to the server's queue (lsp_post, LSP_EVENT_MESSAGE). At the end
//   of the input, or a header that isn't right, it posts that and ends.
// - The main thread (lsp_loop) waits under the queue's lock until events
//   come, takes them all at once, lets the lock go, and handles each in
//   turn: a message's body through lsp_handle.
// - lsp_handle reads the body as JSON into the scratch arena, tells a
//   request (a method and an id) from a notification (a method alone) and
//   a response (an id and a result or an error: the client's answer to a
//   request of the server's), and gives each to its handler, by the
//   server's state: before initialize, running, or shut down.
// - What a handler sends, an answer or a request of the server's own, is
//   written with a Json_Writer, framed, and written whole with setup.write
//   (lsp_send), stdout's handle in command_lsp. Only the main thread writes
//   there, so two messages never mix.
// Then the scratch arena is reset: nothing of the message is left but what
// the handlers kept, the documents, folders, settings and workspace, each in
// memory of its own.
//
// The workspace's programs (lsp_programs.h) come from a scan of its
// folders, which reads the disk on a thread of its own (lsp_scan_thread),
// started at initialized and again when the folders or the exclude setting
// change. It touches nothing of the server's: it's given copies of what it
// needs, and posts its result (LSP_EVENT_SCANNED), which the main thread
// takes into the workspace, putting each open document's text in place of
// its file's. A scan asked for while one runs stops it, and runs once its
// stale result is in (Lsp_Server.scan_again); the server's exit stops it
// too (lsp_wait_for_the_threads). A file the editor says changed while one
// runs is read again once its result is in (Lsp_Server.changed), since the
// scan may have read it before the change. The programs are worked out
// again after each of these, and after a document opens or closes, and
// logged when they change.
//
// The checks (lsp.h's Checks): after each event the loop asks the
// scheduler (lsp_checks.h) which checks to start and stop (lsp_run_checks)
// and carries that out: a start makes a Check_Run and a worker thread
// (lsp_check_thread) that runs the child, a stop stops the child. The
// requests come from the handlers: every new program, once the scan is in;
// the programs of a document that opens, changes or closes, after the
// checkDelay pause; those of a file that changed on the disk; every
// program when runCompileTimeCode changes or the check setting turns on
// (lsp_did_change_configuration, which also stops the checks that run when
// runCompileTimeCode turns false). An edit's text is scanned again only
// once a check is due, not at every keystroke (Lsp_Server.texts_changed):
// what it loads and imports may change the programs, and so what's checked.
// When a worker posts its run (LSP_EVENT_CHECKED), the check's end is
// logged and its answer kept as its program's (Program_Answer). Between
// events the loop waits until the next check is due, at most.
//
// A check's end publishes its program's diagnostics (lsp_publish_files).
// Unless it was stopped, which changes nothing, the files its old answer
// showed diagnostics in and those its new one shows them in are worked out
// again, one at a time, in the byte order of their folded paths. A file's
// are those of every program whose answer's index lists it as a project
// file, but for a program checked alone, whose are its main file's alone,
// those it has in a read-only file, a library's or one of rig's own
// modules, where the project reaches that file (lsp_relocate), and, on each
// program's main file, those with no place, how its last check ended when
// that gave no index (lsp_outcome_message: a check past its time limit, a
// crash, a #run's exit, say), and why a program couldn't be loaded
// (lsp_file_diagnostics): each index's entries in it, mapped from the
// text the check read to the file's text now, an open document's or the
// disk's, through the edits since (lsp_answer_file_map, lsp_edits_map),
// then made the editor's positions; an index whose text of the file no
// edit leads from, or a range an edit has cut into, gives none there until
// the next check, which that change asked for. They're joined, sorted and
// each shown once (lsp_diagnostics_join), written as the notification's
// diagnostics array, and sent, under the open document's URI and version
// or, for a closed file, the URI it was last sent under, else its path's
// (lsp_uri_from_path), only when that array isn't the one the file was
// last sent (Lsp_Published): what didn't change is never sent again, and a
// file sent none is forgotten, as one never sent any. A program that goes
// has every file that shows diagnostics worked out again, and a document
// opened under another URI than its file's diagnostics were sent under has
// them moved to its own (lsp_did_open). Nothing is published before initialized,
// after shutdown, or while the check setting is off, whose turning off
// sends none to every file that shows some; the answers are kept all the
// same.
//
// rig/idle, a request of Rig's own, is a barrier, for tests (a session's
// .in can say "now wait for the checks") and editors' tests alike. Its id
// is kept (Lsp_Server.idle_id) rather than answered, and from then on the
// loop holds every event of the input it takes, a message, the input's end
// or a broken header, in order (Lsp_Server.held), while it goes on handling
// the scan's and the checks' events, and running the checks those ask for.
// After each event, once nothing is scanned, checked or waits to be
// (lsp_idle), it answers null and puts the held events back in front of
// the rest (lsp_answer_idle): what the checks' ends sent comes before the
// answer, and every message after the request is handled after it, as it
// would have been without the wait. With nothing to wait for, the answer
// comes right after the request's. It has no time limit of its own: a
// check ends by checkTimeout, and with checkTimeout 0 a check that hangs
// holds it, and the input with it.
//
// A question about the code (hover, go to definition, go to type
// definition, find references, document highlights, a file's symbols and
// the workspace's: lsp_navigation.h) is a request answered at once from
// the programs' answers, never waiting for a check, which may be running
// or not even asked for. Its way through:
// - The place (lsp_request_place): the request's file, and its position
//   made a byte offset into the file's text now, the open document's or
//   the disk's.
// - The program that answers (lsp_find_next): the first of the file's
//   programs (lsp_programs_of) whose answer's index holds the file's text
//   now, through the edits made since its check (lsp_lookup_map, as
//   lsp_answer_file_map gives it); maps the offset back to the text the
//   check read (lsp_edits_unmap; a cursor just past a name as that name's
//   end too, lsp_edits_unmap_end), which an offset in text typed since
//   can't be; has something there (lsp_index_at: a name, a string, an
//   expression's type); and whose something is still there in the text
//   now (lsp_still_there): no edit since inside it, and nothing typed on to
//   a name, so `length` made `lengthx` is no longer `length`. Each that
//   doesn't goes on to the next: a file two programs read differently
//   answers from the one that knows. One whose something is in an #if
//   branch it didn't take, whose names it declares but doesn't know, comes
//   after every other; and one whose answer's target (a declaration's name,
//   a file) isn't still there in its own index gives way to the next, as
//   when the target's file changed since its check and another program has
//   checked it again.
// - The answer: the places it names (a declaration's name, a file's start)
//   mapped forward to their files' texts now, each still there or left out
//   (lsp_location_now), made the editor's positions, under the URI each
//   file is known by (lsp_uri_of), each file's lines and URI worked out
//   once a request (lsp_text_now); a comment read in its file's text now,
//   by the check's own rule.
// - References: the declaration the answering program links the name to
//   is known to every program by its file and its name's offset in the
//   file's text now (Lsp_Declaration_Now), since each index has ids of its
//   own and its own text of the file. Each program whose index holds that
//   file's text now maps the place back and finds its declaration there
//   (lsp_declaration_in), and gives its references to it, each mapped
//   forward and still there (lsp_references_everywhere); joined, each
//   place comes once. Document highlights are those of one file, from the
//   programs of that file.
// - Symbols name no place: a file's come from the first of its programs
//   whose index holds its text now, its top-level declarations and their
//   members (lsp_document_symbol); the workspace's from every program's
//   index, the top-level declarations of its project files, each once by
//   its file and its name's place now, as references know a declaration
//   (lsp_workspace_symbol). Each is still there, or left out.
// With no such program, before any check has answered or once an edit has
// cut into what the last one saw, the answer is null until the next check
// (with check onType, the one that edit asked for). A file's symbols are
// null only when no program holds its text now, before any check has
// answered too; the workspace's are then []. A symbol an edit cut into is
// left out of either. A request reads each closed file from the disk at
// most once, however many programs hold it (Lsp_Lookups).
//
// Completion (lsp_completion.h) is the exception to all that: it is asked
// mid-word, so its place is almost always in text typed since the last
// check, which no index has. What is typed is read in the text now, lexed
// from the file's start to the cursor (lsp_before): the word, and the
// tokens before it, which say what is completed there, and the chain
// before a `.`. What the names in it mean is read in the first of the
// file's programs whose index holds its text now (lsp_completion_answer):
// the place is mapped back nearest (lsp_edits_unmap_near), so text typed
// since stands where it was typed, in the scopes that held that place,
// and the chain's names are looked up there, by the check's evidence
// where the chain is untouched since. An #if branch the program didn't
// take sends it after the others, as for the questions. With no such
// program, the keywords, the built-in names and the directives alone are
// listed; the list says it is incomplete then, when the index is of an
// older text, or while the word may still grow into `__`, whose names are
// listed only then, so the editor asks again as the word grows. Each item
// that is a declaration carries its file's URI and its name's place in the
// text now, by which completionItem/resolve finds it in whichever index
// knows it then (or by its name, its file's only one in every program that
// knows one, once typing has moved it), and gives its comment. Signature
// help reads its place the same way: the call around the cursor and the
// argument it is at, from the tokens before it, and the procedure called,
// from the same program's index: the check's call at that `(` while the
// callee and its `(` are untouched since, else by the callee's names.
//
// Inlay hints (lsp_inlay_hints) are no place's: they are the types the
// checks gave a file's `x := value` declarations, from every program whose
// index holds the file's text now, each declaration, its value included,
// still as its check read it. A check's end asks the editor, when it can
// be asked, to ask for them again (lsp_refresh_inlay_hints), so the hints
// it shows follow the checks with no edit.
//
// Rename (lsp_rename.h) is, beside rig/idle, the one request that waits:
// it edits every use of a name, so it reads the checks of the latest edits, never older ones
// (design, section 5). A rename or a prepareRename that can't be answered
// at once is kept (Lsp_Server.waiting) and answered by the loop after an
// event, before rig/idle's answer, once every program of its file, and of
// its declaration's, has no check waiting or running (lsp_rename_settled),
// the scan in, and each one's index holds the texts now, with no edit to
// map through (lsp_rename_fresh). One that isn't is asked for a check, once
// (an unsaved edit with check onSave); one still not, its check having
// given no index, or one of a program that couldn't be loaded, or a file
// of it edited while that check ran, refuses, as checking off does, and so
// do an edit of the request's document meanwhile and its deadline
// (checkDelay and checkTimeout after it came); a $/cancelRequest and
// shutdown answer it as cancelled (LSP_REQUEST_CANCELLED). Then, in those
// indexes, whose offsets are the texts' own: the declaration D the first
// program that links the name means; whether D can be renamed at all; the
// old name's findings of each program that knows D, each dropped when
// another one vouches for its place; the places it edits, D's name and
// every reference to it, from every such program, each place once, where
// no program of their files, those that don't know D settled and fresh
// too, links or declares a name that is another declaration than its own
// D; for a name that can mean D in every project file
// (lsp_rename_region's third case: not a local's or a parameter's), the
// project's .rig files no index lists, walked from the directories of the
// projects of D's file and of its programs' main files, but those only
// programs that don't read D's file hold, none of which may write it
// (lsp_rename_unread); for a rename, the new name's clashes and findings,
// those files' uses of it among them; and the edits, each place still the
// old name, whole.

#include "lsp.h"

#include "lsp_completion.h"
#include "lsp_navigation.h"
#include "lsp_rename.h"
#include "names.h"
#include "version.h"

// ---------------------------------------------------------------------------
// Framing

// `s` copied to the heap (one byte at least, so an empty string still has
// memory of its own to free).
static String lsp_heap_copy(String s) {
    u8 *bytes = (u8 *)heap_realloc(nullptr, (u64)(s.count ? s.count : 1));
    if (s.count) memcpy(bytes, s.data, (size_t)s.count);
    return String{bytes, s.count};
}

// `s` without the spaces and tabs around it.
static String lsp_trim(String s) {
    while (s.count && (s.data[0] == ' ' || s.data[0] == '\t')) s = string_slice(s, 1, s.count - 1);
    while (s.count && (s.data[s.count - 1] == ' ' || s.data[s.count - 1] == '\t')) s.count--;
    return s;
}

// A header that isn't right: *why, the message `text`, copied to the heap.
static Frame_Result lsp_frame_broken(String *why, String text) {
    *why = lsp_heap_copy(text);
    return FRAME_BROKEN;
}

Frame_Result lsp_frame_take(Array<u8> *buffer, String *body, String *why) {
    *body = {};
    *why = {};
    Arena a = {};  // for the messages of a broken header, copied to the heap
    // Where the header ends: past its empty line, found within its first
    // LSP_MAX_HEADER bytes. A header with no lines at all is the empty line
    // alone.
    s64 limit = buffer->count < LSP_MAX_HEADER ? buffer->count : LSP_MAX_HEADER;
    s64 end = -1;
    if (limit >= 2 && buffer->data[0] == '\r' && buffer->data[1] == '\n') end = 2;
    for (s64 i = 0; end < 0 && i + 4 <= limit; i++) {
        if (memcmp(buffer->data + i, "\r\n\r\n", 4) == 0) end = i + 4;
    }
    if (end < 0) {
        // No end yet: one that comes later would make the header too long
        // once LSP_MAX_HEADER bytes are in.
        Frame_Result result = FRAME_MORE;
        if (buffer->count >= LSP_MAX_HEADER) {
            result = lsp_frame_broken(
                why, string_printf(&a, "a message's header is longer than %lld bytes", (long long)LSP_MAX_HEADER));
        }
        arena_free(&a);
        return result;
    }

    // Its lines, each ended by \r\n, before the empty line.
    String header = {buffer->data, end - 2};
    s64 length = -1;
    Frame_Result result = FRAME_MORE;
    for (s64 at = 0; at < header.count && result != FRAME_BROKEN;) {
        s64 crlf = at;
        while (crlf + 1 < header.count && !(header.data[crlf] == '\r' && header.data[crlf + 1] == '\n')) crlf++;
        String line = string_slice(header, at, crlf - at);
        at = crlf + 2;
        s64 colon = 0;
        while (colon < line.count && line.data[colon] != ':') colon++;
        if (colon == line.count) {
            result = lsp_frame_broken(why, string_printf(&a, "a header line without ':': '" STR_FMT "'", STR_ARG(line)));
            break;
        }
        String name = lsp_trim(string_slice(line, 0, colon));
        String value = lsp_trim(string_slice(line, colon + 1, line.count - colon - 1));
        // lsp_same_letters (lsp_text.cpp) compares in either case: names
        // are case-insensitive, as HTTP's are.
        if (!lsp_same_letters(name, "content-length")) continue;  // Content-Type, or another: ignored
        if (length >= 0) {
            result = lsp_frame_broken(why, str("a message's header has two Content-Length lines"));
            break;
        }
        // Decimal digits; past LSP_MAX_BODY it stops counting, so a value
        // of any length can't overflow, and is said as written.
        bool digits = value.count > 0;
        bool too_big = false;
        length = 0;
        for (s64 i = 0; i < value.count && digits; i++) {
            u8 c = value.data[i];
            digits = c >= '0' && c <= '9';
            if (digits && !too_big) length = length * 10 + (c - '0');
            if (length > LSP_MAX_BODY) too_big = true;
        }
        if (!digits) {
            result = lsp_frame_broken(why, string_printf(&a, "Content-Length isn't a number: '" STR_FMT "'", STR_ARG(value)));
        } else if (too_big) {
            result = lsp_frame_broken(
                why, string_printf(&a, "a message of " STR_FMT " bytes is more than rig lsp takes (1 GiB)", STR_ARG(value)));
        }
    }
    arena_free(&a);
    if (result == FRAME_BROKEN) return result;
    if (length < 0) {
        *why = lsp_heap_copy(str("a message's header has no Content-Length"));
        return FRAME_BROKEN;
    }
    if (buffer->count - end < length) return FRAME_MORE;

    *body = lsp_heap_copy(String{buffer->data + end, length});
    s64 taken = end + length;
    if (buffer->count > taken) memmove(buffer->data, buffer->data + taken, (size_t)(buffer->count - taken));
    buffer->count -= taken;
    return FRAME_MESSAGE;
}

// ---------------------------------------------------------------------------
// The server's state

// Where the server is in the protocol's lifecycle.
enum Lsp_State {
    LSP_STARTING,   // before initialize: only initialize and exit are taken
    LSP_RUNNING,    // initialized
    LSP_SHUT_DOWN,  // after shutdown: only exit is taken
};

// The check setting: when a program is checked.
enum Lsp_Check_When {
    LSP_CHECK_ON_TYPE,  // after a pause in typing (a save adds nothing: its edits asked already)
    LSP_CHECK_ON_SAVE,  // when a file is saved
    LSP_CHECK_OFF,      // never
};

// The settings (spec 10.1), from initializationOptions and from each
// workspace/didChangeConfiguration's rig section.
struct Lsp_Settings {
    bool run_compile_time_code;  // runCompileTimeCode: false in a workspace the editor doesn't trust
    Lsp_Check_When check;
    s64 check_timeout;  // checkTimeout, in milliseconds (the setting is seconds); 0 for no limit
    s64 check_delay;    // checkDelay, in milliseconds
    // main: the paths as the setting gives them, and each made absolute
    // from the first workspace folder, made again when the folders change.
    // Both in main_arena.
    Array<String> main_written;
    Array<String> main;
    Arena main_arena;
    // exclude: globs, relative to a workspace folder, of the files the scan
    // leaves out (lsp_glob_match), in exclude_arena.
    Array<String> exclude;
    Arena exclude_arena;
};

// A scan of the workspace's folders, or a walk of directories made in
// them, on the scan thread: what it's given, copied into its own arena, and
// what it finds. The main thread makes it, the scan thread fills `result`
// and posts it, and the main thread frees it once the event is handled, or
// with the server when it never is. The main thread sets `stop` (an atomic
// store) to stop it: then its result, what it found so far, is stale, and
// dropped.
struct Lsp_Scan {
    Lsp_Server *server;
    s32 stop;
    Arena arena;
    // A walk's directories (walk_directories), each in the folder of the
    // same place in `folders`; a scan's none, its folders all of them.
    bool walk;
    Array<String> directories;
    Array<String> folders;
    Array<String> exclude;
    Module_Places places;
    String cache;
    s64 room;  // the most files it takes
    Scan_Result result;
};

static void lsp_scan_free(Lsp_Scan *scan) {
    scan_result_free(&scan->result);
    array_free(&scan->directories);
    array_free(&scan->folders);
    array_free(&scan->exclude);
    arena_free(&scan->arena);
    free(scan);
}

// A file whose diagnostics the editor shows: what it was last sent, which
// is never sent again (lsp_publish_files). A file sent none is forgotten,
// as one never sent any, so only those that show some are kept. The three
// strings are one block on the heap, freed with it.
struct Lsp_Published {
    String key;   // os_fold_case of its path
    String uri;   // the URI they were sent under
    String sent;  // the diagnostics array, as lsp_diagnostics_json wrote it
};

static Lsp_Published lsp_published_make(String key, String uri, String sent) {
    u8 *bytes = (u8 *)heap_realloc(nullptr, (u64)(key.count + uri.count + sent.count + 1));
    Lsp_Published p = {};
    p.key = String{bytes, key.count};
    p.uri = String{bytes + key.count, uri.count};
    p.sent = String{bytes + key.count + uri.count, sent.count};
    memcpy(bytes, key.data, (size_t)key.count);
    memcpy(bytes + key.count, uri.data, (size_t)uri.count);
    memcpy(bytes + key.count + uri.count, sent.data, (size_t)sent.count);
    return p;
}

static void lsp_published_free(Lsp_Published *p) {
    free((void *)p->key.data);
    *p = {};
}

// A rename or a prepareRename that waits for the checks of what it reads
// (lsp_rename_answer): its id, a copy in `arena`, as rig/idle's is kept;
// its document's URI, its position and, for a rename (`has_new_name`), the
// new name, in `arena` too; the version its document had as it came, -1
// for one not open, which an edit meanwhile changes, and the request with
// it; how long it waits, in milliseconds, the settings' as it came, and
// when it stops waiting, -1 for never (checkTimeout 0); and the programs
// it has asked checks of, each asked once.
struct Lsp_Waiting {
    Json *id;
    Arena arena;
    String uri, new_name;
    Lsp_Position position;
    bool has_new_name;
    s64 document_version;
    s64 wait, deadline;
    Array<s64> asked;
};

static void lsp_waiting_free(Lsp_Waiting *w) {
    array_free(&w->asked);
    arena_free(&w->arena);
    *w = {};
}

struct Lsp_Server {
    Lsp_Setup setup;

    // The queue: other threads add to it, under the lock, and the main
    // thread takes all it holds at once into `taken`, its own, handling
    // them from taken_next on. What a lsp_loop that returns early leaves
    // there waits for the next one.
    Lsp_Lock *lock;
    Array<Lsp_Event> queue;
    Array<Lsp_Event> taken;
    s64 taken_next;
    bool quit_when_idle;  // a LSP_EVENT_QUIT_WHEN_IDLE came

    // The barrier (rig/idle): the request's id while it waits for its
    // answer, a copy in idle_arena, else null; and the events of the
    // input taken meanwhile, held in order until it's answered.
    Json *idle_id;
    Arena idle_arena;
    Array<Lsp_Event> held;

    Arena scratch;  // a message's, reset after each event

    Lsp_State state;
    bool exited;  // lsp_loop returns `status`
    int status;
    Lsp_Encoding encoding;
    bool initialized;  // the initialized notification has come

    // The documents the editor has open, in the order it opened them, and
    // the serial the last one opened got (Lsp_Document.serial), from 1.
    Array<Lsp_Document> documents;
    s64 last_serial;
    // The workspace's folders, absolute paths, in folders_arena.
    Array<String> folders;
    Arena folders_arena;
    // The client can be asked to watch files (registerCapability).
    bool watch_files;

    Lsp_Settings settings;

    // The workspace's files and programs. Its folders, main paths and
    // exclude globs are views of `folders` and the settings', set again
    // whenever those change (lsp_workspace_views).
    Lsp_Workspace workspace;
    // Its programs are worked out once its first scan is in: before, they'd
    // be the open documents' alone.
    bool workspace_ready;
    bool scanning;    // a scan thread runs, and will post LSP_EVENT_SCANNED
    Lsp_Scan *scan;   // its scan or walk, while it runs: the main thread may stop it
    bool scan_again;  // the folders or exclude changed while it ran: its result is stale, and it's stopped
    // The paths the editor said changed while a scan or a walk ran, read
    // again once its result is in, as one batch; in changed_arena.
    Array<String> changed;
    Arena changed_arena;

    // The checks: the scheduler; the runs whose LSP_EVENT_CHECKED the main
    // thread hasn't handled yet (their workers may have posted them), which
    // the server stops and waits for when it exits; each program's answer;
    // and whether an open document was edited since the scan last read the
    // open texts.
    Checks checks;
    Array<Check_Run *> runs;
    Array<Program_Answer> answers;
    bool texts_changed;

    // The diagnostics: whether the client shows related lines as related
    // information (capabilities.textDocument.publishDiagnostics.
    // relatedInformation), and what the editor was last sent for each file
    // that shows some (lsp_publish_files).
    bool related_information;
    Array<Lsp_Published> published;
    // The questions about the code: whether the client prefers a hover's
    // text as Markdown (capabilities.textDocument.hover.contentFormat), and
    // a file's symbols as a tree (capabilities.textDocument.documentSymbol.
    // hierarchicalDocumentSymbolSupport); and how many closed files their
    // requests have read from the disk, each at most once a request
    // (Lsp_Lookups), for the tests.
    bool hover_markdown;
    bool hierarchical_symbols;
    // Whether it prefers a completion item's documentation as Markdown
    // (capabilities.textDocument.completion.completionItem.
    // documentationFormat), as a hover's.
    bool completion_markdown;
    // Signature help's: whether the client prefers a signature's
    // documentation as Markdown (capabilities.textDocument.signatureHelp.
    // signatureInformation.documentationFormat), and takes a parameter's
    // label as offsets into the signature's (signatureInformation.
    // parameterInformation.labelOffsetSupport).
    bool signature_markdown;
    bool label_offsets;
    // Inlay hints': whether the client can be asked to ask again for the
    // hints it shows (capabilities.workspace.inlayHint.refreshSupport),
    // and how many times it has been (lsp_refresh_inlay_hints), which
    // numbers each request's id.
    bool inlay_refresh;
    s64 inlay_refreshes;
    s64 disk_reads;
    // Rename's: whether the client asks prepareRename before a rename
    // (capabilities.textDocument.rename.prepareSupport), and takes a
    // WorkspaceEdit's changes as documentChanges, each file's with its
    // version (capabilities.workspace.workspaceEdit.documentChanges); and
    // the requests that wait for the checks, in the order they came; the
    // most directories its walk of a project counts (lsp_rename_unread):
    // RENAME_MAX_DIRECTORIES (the tests set fewer).
    bool rename_prepare;
    bool document_changes;
    Array<Lsp_Waiting> waiting;
    s64 rename_max_directories;
    // The time the main thread is at, set when it starts to handle an event
    // (a message: lsp_handle's `now`) or to run the checks (lsp_milliseconds'
    // clock).
    s64 now;
};

// JSON-RPC's error codes, and LSP's own.
const s64 LSP_PARSE_ERROR = -32700;
const s64 LSP_INVALID_REQUEST = -32600;
const s64 LSP_METHOD_NOT_FOUND = -32601;
const s64 LSP_INVALID_PARAMS = -32602;
const s64 LSP_SERVER_NOT_INITIALIZED = -32002;
// A request the client cancelled ($/cancelRequest), or one shutdown ended
// while it waited; and one the server can't carry out, saying why, which a
// rename's refusals are: an editor shows the message (-32801, content
// modified, VS Code drops without a word).
const s64 LSP_REQUEST_CANCELLED = -32800;
const s64 LSP_REQUEST_FAILED = -32803;

// The most directories a rename's walk of a project lists
// (lsp_rename_unread), and apart from them the most of those the exclude
// setting leaves out (walk_project), so a project's own aren't refused
// for an excluded tree's. It runs on the main thread, which answers nothing
// meanwhile: a project as big as a home directory, a lone file's there,
// refuses instead of holding every request up while it's walked.
const s64 RENAME_MAX_DIRECTORIES = 10000;

// A line of the log: "rig lsp: ", `message` and a line break.
static void lsp_log(Lsp_Server *s, String message) {
    String line = string_printf(&s->scratch, "rig lsp: " STR_FMT "\n", STR_ARG(message));
    s->setup.log(s->setup.log_data, line);
}

Lsp_Server *lsp_server_make(const Lsp_Setup *setup) {
    Lsp_Server *s = (Lsp_Server *)heap_realloc(nullptr, sizeof(Lsp_Server));
    *s = {};
    s->setup = *setup;
    s->lock = lsp_lock_make();
    s->state = LSP_STARTING;
    s->status = 1;
    s->encoding = LSP_UTF16;
    s->settings.run_compile_time_code = true;
    s->settings.check = LSP_CHECK_ON_TYPE;
    s->settings.check_timeout = 10000;
    s->settings.check_delay = 150;
    workspace_make(&s->workspace);
    s->checks.limit = setup->max_children > 0 ? setup->max_children : 1;
    s->rename_max_directories = RENAME_MAX_DIRECTORIES;
    return s;
}

// A document's URI and path, in one block on the heap, freed with it.
static void lsp_document_name(Lsp_Document *d, String uri, String path) {
    u8 *bytes = (u8 *)heap_realloc(nullptr, (u64)(uri.count + path.count + 1));
    memcpy(bytes, uri.data, (size_t)uri.count);
    if (path.count) memcpy(bytes + uri.count, path.data, (size_t)path.count);
    d->uri = String{bytes, uri.count};
    d->path = String{bytes + uri.count, path.count};
}

static void lsp_document_free(Lsp_Document *d) {
    free((void *)d->uri.data);
    array_free(&d->text);
    array_free(&d->edits);
    *d = {};
}

// Frees a check's run, its stop and its memory, its index's tree, and its
// decoded index and marks unless its program's answer took them over.
static void lsp_run_free(Check_Run *run) {
    if (run->stop) lsp_stop_free(run->stop);
    array_free(&run->argv);
    array_free(&run->marks);
    arena_free(&run->own);
    arena_free(&run->arena);
    lsp_index_free(run->decoded);
    free(run);
}

// Frees a program's answer: its index, its marks, its why and its reasons.
static void lsp_answer_free(Program_Answer *answer) {
    lsp_index_free(answer->index);
    array_free(&answer->marks);
    free((void *)answer->why.data);
    free((void *)answer->reasons.data);
    *answer = {};
}

// Frees what an event holds: its body, its why, and a scan's result or a
// check's run when it wasn't handled.
static void lsp_event_free(Lsp_Event *e) {
    free((void *)e->body.data);
    free((void *)e->why.data);
    if (e->kind == LSP_EVENT_SCANNED && e->data) lsp_scan_free((Lsp_Scan *)e->data);
    if (e->kind == LSP_EVENT_CHECKED && e->data) lsp_run_free((Check_Run *)e->data);
    *e = {};
}

void lsp_server_free(Lsp_Server *s) {
    for (s64 i = s->taken_next; i < s->taken.count; i++) lsp_event_free(&s->taken[i]);
    for (s64 i = 0; i < s->queue.count; i++) lsp_event_free(&s->queue[i]);
    for (s64 i = 0; i < s->held.count; i++) lsp_event_free(&s->held[i]);
    array_free(&s->taken);
    array_free(&s->queue);
    array_free(&s->held);
    arena_free(&s->idle_arena);
    lsp_lock_free(s->lock);
    for (s64 i = 0; i < s->documents.count; i++) lsp_document_free(&s->documents[i]);
    array_free(&s->documents);
    array_free(&s->folders);
    arena_free(&s->folders_arena);
    array_free(&s->settings.main_written);
    array_free(&s->settings.main);
    arena_free(&s->settings.main_arena);
    array_free(&s->settings.exclude);
    arena_free(&s->settings.exclude_arena);
    workspace_free(&s->workspace);
    array_free(&s->changed);
    arena_free(&s->changed_arena);
    // Every run left is an event's, freed above: lsp_loop waits for them.
    array_free(&s->runs);
    for (s64 i = 0; i < s->answers.count; i++) lsp_answer_free(&s->answers[i]);
    array_free(&s->answers);
    for (s64 i = 0; i < s->published.count; i++) lsp_published_free(&s->published[i]);
    array_free(&s->published);
    for (s64 i = 0; i < s->waiting.count; i++) lsp_waiting_free(&s->waiting[i]);
    array_free(&s->waiting);
    checks_free(&s->checks);
    arena_free(&s->scratch);
    free(s);
}

void lsp_post(Lsp_Server *s, Lsp_Event event) {
    lsp_lock(s->lock);
    array_add(&s->queue, event);
    lsp_wake(s->lock);
    lsp_unlock(s->lock);
}

// ---------------------------------------------------------------------------
// Sending

// Writes `body` as a message, its header first, in one write: a failed one
// means the editor is gone, which ends the server.
static void lsp_send(Lsp_Server *s, String body) {
    String header = string_printf(&s->scratch, "Content-Length: %lld\r\n\r\n", (long long)body.count);
    u8 *bytes = arena_new_array<u8>(&s->scratch, header.count + body.count);
    memcpy(bytes, header.data, (size_t)header.count);
    if (body.count) memcpy(bytes + header.count, body.data, (size_t)body.count);
    if (!s->setup.write(s->setup.write_data, String{bytes, header.count + body.count}) && !s->exited) {
        lsp_log(s, str("can't write a message to stdout: the editor has gone, so rig lsp ends"));
        s->exited = true;
        s->status = 1;
    }
}

// Writes what `w` holds as a message, and empties it.
static void lsp_send_writer(Lsp_Server *s, Json_Writer *w) {
    lsp_send(s, json_take(&s->scratch, w));
}

// Begins an answer to the request whose id is `id`: {"jsonrpc":"2.0",
// "id":ID, with ID null when `id` is (a message whose id can't be told).
// An id is written back as the request wrote it, a number's text as it
// came (json_write_json), never read into an s64 or a double: JSON-RPC
// asks for the same value back, so 1e400, which neither holds, comes back
// as 1e400, and 1.0 as 1.0, whatever the client makes of them.
static void lsp_begin_answer(Json_Writer *w, const Json *id) {
    json_begin_object(w);
    json_write_key(w, str("jsonrpc"));
    json_write_string(w, str("2.0"));
    json_write_key(w, str("id"));
    if (id) {
        json_write_json(w, id);
    } else {
        json_write_null(w);
    }
}

// Answers the request `id` with an error.
static void lsp_send_error(Lsp_Server *s, const Json *id, s64 code, String message) {
    Json_Writer w = {};
    lsp_begin_answer(&w, id);
    json_write_key(&w, str("error"));
    json_begin_object(&w);
    json_write_key(&w, str("code"));
    json_write_s64(&w, code);
    json_write_key(&w, str("message"));
    json_write_string(&w, message);
    json_end_object(&w);
    json_end_object(&w);
    lsp_send_writer(s, &w);
}

// ---------------------------------------------------------------------------
// Folders and settings

// Points the workspace's views at the folders and the settings' lists
// again, after one of them is made anew.
static void lsp_workspace_views(Lsp_Server *s) {
    s->workspace.folders = s->folders;
    s->workspace.mains = s->settings.main;
    s->workspace.exclude = s->settings.exclude;
}

// Makes settings.main again: each of `written` (as the setting gives them,
// "" left out) made absolute from the first workspace folder, or from this
// process's directory when there is none. `written` may be the old list:
// the new ones go in an arena of their own before the old one is freed.
static void lsp_set_main(Lsp_Server *s, Array<String> written) {
    Arena arena = {};
    Array<String> kept = {}, main = {};
    String base = s->folders.count ? s->folders[0] : os_current_directory(&arena);
    for (s64 i = 0; i < written.count; i++) {
        if (written[i].count == 0) continue;
        String path = string_copy(&arena, written[i]);
        array_add(&kept, path);
        array_add(&main, path_absolute(&arena, base, path, HOST_IS_WINDOWS));
    }
    array_free(&s->settings.main_written);
    array_free(&s->settings.main);
    arena_free(&s->settings.main_arena);
    s->settings.main_written = kept;
    s->settings.main = main;
    s->settings.main_arena = arena;
    lsp_workspace_views(s);
}

// Makes the exclude setting `globs`: true when that changes it.
static bool lsp_set_exclude(Lsp_Server *s, Array<String> globs) {
    bool same = globs.count == s->settings.exclude.count;
    for (s64 i = 0; i < globs.count && same; i++) same = string_eq(globs[i], s->settings.exclude[i]);
    if (same) return false;
    Arena arena = {};
    Array<String> exclude = {};
    for (s64 i = 0; i < globs.count; i++) array_add(&exclude, string_copy(&arena, globs[i]));
    array_free(&s->settings.exclude);
    arena_free(&s->settings.exclude_arena);
    s->settings.exclude = exclude;
    s->settings.exclude_arena = arena;
    lsp_workspace_views(s);
    return true;
}

// Makes the folders `paths` (absolute), logging them, and the main setting's
// paths again from the first.
static void lsp_set_folders(Lsp_Server *s, Array<String> paths) {
    Arena arena = {};
    Array<String> folders = {};
    for (s64 i = 0; i < paths.count; i++) array_add(&folders, string_copy(&arena, paths[i]));
    array_free(&s->folders);
    arena_free(&s->folders_arena);
    s->folders = folders;
    s->folders_arena = arena;
    lsp_workspace_views(s);
    if (folders.count == 0) lsp_log(s, str("no workspace folder"));
    for (s64 i = 0; i < folders.count; i++) {
        lsp_log(s, string_printf(&s->scratch, "workspace folder " STR_FMT, STR_ARG(folders[i])));
    }
    lsp_set_main(s, s->settings.main_written);
}

// The folder a WorkspaceFolder's (or rootUri's) URI names, in the scratch
// arena: false, logged, when it isn't a local file's.
static bool lsp_folder_path(Lsp_Server *s, String uri, String *path) {
    if (!lsp_path_from_uri(&s->scratch, uri, path)) {
        lsp_log(s, string_printf(&s->scratch, "the workspace folder " STR_FMT " isn't a local directory, left out",
                                 STR_ARG(uri)));
        return false;
    }
    // Without a trailing separator or a "." in it, as every path the
    // server makes.
    *path = path_absolute(&s->scratch, *path, *path, HOST_IS_WINDOWS);
    return true;
}

// Whether two paths name the same file: on Windows in either case.
static bool lsp_same_path(Arena *a, String x, String y) {
    return string_eq(os_fold_case(a, x), os_fold_case(a, y));
}

// Whether the number `j` isn't zero: a digit but 0 before its exponent.
static bool lsp_nonzero(const Json *j) {
    for (s64 i = 0; i < j->text.count && j->text.data[i] != 'e' && j->text.data[i] != 'E'; i++) {
        if (j->text.data[i] >= '1' && j->text.data[i] <= '9') return true;
    }
    return false;
}

// Reads the settings `settings` holds (initializationOptions, or a
// configuration change's rig section): a key that is absent, or null,
// keeps its value, and one whose value is wrong is said in the log and
// keeps it too. True when the exclude setting changed, which the scan
// reads.
static bool lsp_read_settings(Lsp_Server *s, const Json *settings) {
    if (!settings || settings->kind == JSON_NULL) return false;
    if (settings->kind != JSON_OBJECT) {
        lsp_log(s, str("the settings must be an object"));
        return false;
    }
    Lsp_Settings *set = &s->settings;
    const Json *j = json_get(settings, "runCompileTimeCode");
    if (j && j->kind != JSON_NULL && !json_bool(j, &set->run_compile_time_code)) {
        lsp_log(s, str("the setting runCompileTimeCode must be true or false"));
    }
    j = json_get(settings, "check");
    String check = {};
    if (j && j->kind != JSON_NULL) {
        if (json_string(j, &check) && string_eq(check, str("onType"))) {
            set->check = LSP_CHECK_ON_TYPE;
        } else if (json_string(j, &check) && string_eq(check, str("onSave"))) {
            set->check = LSP_CHECK_ON_SAVE;
        } else if (json_string(j, &check) && string_eq(check, str("off"))) {
            set->check = LSP_CHECK_OFF;
        } else {
            lsp_log(s, str("the setting check must be \"onType\", \"onSave\" or \"off\""));
        }
    }
    // Seconds, rounded to the nearest millisecond; one under half a
    // millisecond, but not 0, is one, never no limit.
    j = json_get(settings, "checkTimeout");
    s64 milliseconds = 0;
    if (j && j->kind != JSON_NULL) {
        bool negative = j->kind == JSON_NUMBER && j->text.count && j->text.data[0] == '-' && lsp_nonzero(j);
        if (!negative && json_rounded(j, 3, &milliseconds) && milliseconds >= 0) {
            if (milliseconds == 0 && lsp_nonzero(j)) milliseconds = 1;
            set->check_timeout = milliseconds;
        } else {
            lsp_log(s, str("the setting checkTimeout must be a number of seconds"));
        }
    }
    // Held to 2^62 ms, some 146 million years, as lsp_run_child holds a time
    // limit on Linux, so that adding it to the clock can't overflow.
    j = json_get(settings, "checkDelay");
    if (j && j->kind != JSON_NULL) {
        if (json_s64(j, &milliseconds) && milliseconds >= 0) {
            set->check_delay = milliseconds < ((s64)1 << 62) ? milliseconds : (s64)1 << 62;
        } else {
            lsp_log(s, str("the setting checkDelay must be a whole number of milliseconds"));
        }
    }
    // A path or a list of them; "" (VS Code's default) is none.
    j = json_get(settings, "main");
    if (j && j->kind != JSON_NULL) {
        Array<String> written = {};
        String path = {};
        bool right = true;
        if (json_string(j, &path)) {
            array_add(&written, path);
        } else if (j->kind == JSON_ARRAY) {
            for (s64 i = 0; i < j->count && right; i++) {
                right = json_string(j->items[i], &path);
                array_add(&written, path);
            }
        } else {
            right = false;
        }
        if (right) {
            lsp_set_main(s, written);
        } else {
            lsp_log(s, str("the setting main must be a path or a list of paths"));
        }
        array_free(&written);
    }
    // A list of globs; [] (the default) leaves nothing out.
    j = json_get(settings, "exclude");
    bool exclude_changed = false;
    if (j && j->kind != JSON_NULL) {
        Array<String> globs = {};
        String glob = {};
        bool right = j->kind == JSON_ARRAY;
        for (s64 i = 0; right && i < j->count; i++) {
            right = json_string(j->items[i], &glob);
            array_add(&globs, glob);
        }
        if (right) {
            exclude_changed = lsp_set_exclude(s, globs);
        } else {
            lsp_log(s, str("the setting exclude must be a list of globs"));
        }
        array_free(&globs);
    }
    return exclude_changed;
}

// ---------------------------------------------------------------------------
// Asking for checks

// Whether checks are asked for at all: the server has a child to run, and
// the check setting isn't off.
static bool lsp_checking(Lsp_Server *s) {
    return s->setup.checker.count > 0 && s->settings.check != LSP_CHECK_OFF;
}

// The workspace's program whose id is `id`, or null.
static const Lsp_Program *lsp_find_program(Lsp_Server *s, s64 id) {
    for (s64 i = 0; i < s->workspace.programs.count; i++) {
        if (s->workspace.programs[i].id == id) return &s->workspace.programs[i];
    }
    return nullptr;
}

// Asks for checks of the programs `ids` (one that's gone skipped, one
// twice asked for twice, which changes nothing), which may start at `due`:
// the first with `first_rank`, 0 for the one the editor answers from, the
// others with 1.
static void lsp_request_checks(Lsp_Server *s, Array<s64> ids, s64 due, s32 first_rank) {
    if (!lsp_checking(s)) return;
    bool first = true;
    for (s64 i = 0; i < ids.count; i++) {
        if (!lsp_find_program(s, ids[i])) continue;
        checks_request(&s->checks, ids[i], due, first ? first_rank : 1);
        first = false;
    }
}

// Asks for a check of every program, now.
static void lsp_request_all(Lsp_Server *s) {
    if (!lsp_checking(s)) return;
    for (s64 i = 0; i < s->workspace.programs.count; i++) {
        checks_request(&s->checks, s->workspace.programs[i].id, s->now, 1);
    }
}

void lsp_programs_of(Lsp_Server *s, String path, Array<s64> *ids) {
    s64 first = ids->count;
    workspace_programs_of(&s->workspace, path, ids);
    // The programs whose index lists it, of those the scan didn't give.
    String key = os_fold_case(&s->scratch, path);
    Array<s64> listed = {};
    for (s64 i = 0; i < s->answers.count; i++) {
        const Program_Answer *answer = &s->answers[i];
        if (!answer->index || lsp_index_file(answer->index, key) < 0) continue;
        bool given = false;
        for (s64 k = first; k < ids->count && !given; k++) given = (*ids)[k] == answer->program;
        if (!given) array_add(&listed, answer->program);
    }
    // In the workspace's order: the answers are in the order they came.
    for (s64 i = 0; listed.count && i < s->workspace.programs.count; i++) {
        s64 id = s->workspace.programs[i].id;
        for (s64 k = 0; k < listed.count; k++) {
            if (listed[k] == id) {
                array_add(ids, id);
                break;
            }
        }
    }
    array_free(&listed);
}

// Asks for checks of the programs the document at `path` belongs to
// (lsp_programs_of), after an edit: the check setting's pause from now,
// the first of them first; nothing unless the setting is onType. `before`,
// the programs it belonged to before the edit, are asked for too.
static void lsp_request_edited(Lsp_Server *s, String path, Array<s64> before) {
    if (s->settings.check != LSP_CHECK_ON_TYPE || path.count == 0) return;
    Array<s64> ids = {};
    lsp_programs_of(s, path, &ids);
    for (s64 i = 0; i < before.count; i++) array_add(&ids, before[i]);
    lsp_request_checks(s, ids, s->now + s->settings.check_delay, 0);
    array_free(&ids);
}

Program_Answer *lsp_program_answer(Lsp_Server *s, s64 program) {
    for (s64 i = 0; i < s->answers.count; i++) {
        if (s->answers[i].program == program) return &s->answers[i];
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The workspace

// Logs the programs, a line each: MODE PATH.
static void lsp_log_programs(Lsp_Server *s) {
    Array<Lsp_Program> programs = s->workspace.programs;
    if (programs.count == 0) lsp_log(s, str("no programs"));
    for (s64 i = 0; i < programs.count; i++) {
        lsp_log(s, string_printf(&s->scratch, "%s " STR_FMT, program_mode_name(programs[i].mode),
                                 STR_ARG(programs[i].main)));
    }
}

static void lsp_publish_shown(Lsp_Server *s);

// Works the programs out again, once the first scan is in, from the
// workspace's files, the main setting and the open documents, and logs
// them when they change. A program that came is checked now (every one,
// after the first scan); one that went is forgotten, its check stopped if
// it runs, and its answer dropped, and with it what that answer showed.
static void lsp_update_programs(Lsp_Server *s) {
    if (!s->workspace_ready) return;
    Array<String> open = {};
    for (s64 i = 0; i < s->documents.count; i++) {
        if (s->documents[i].path.count) array_add(&open, s->documents[i].path);
    }
    Array<s64> added = {}, removed = {};
    if (workspace_programs(&s->workspace, open, &added, &removed)) lsp_log_programs(s);
    bool dropped = false;
    for (s64 i = 0; i < removed.count; i++) {
        checks_forget(&s->checks, removed[i]);
        Program_Answer *answer = lsp_program_answer(s, removed[i]);
        if (answer) {
            lsp_answer_free(answer);
            *answer = s->answers[s->answers.count - 1];
            s->answers.count--;
            dropped = true;
        }
    }
    if (dropped) lsp_publish_shown(s);
    lsp_request_checks(s, added, s->now, 1);
    array_free(&open);
    array_free(&added);
    array_free(&removed);
}

// The open document whose file is at `path`, or -1.
static s64 lsp_document_of_path(Lsp_Server *s, String path) {
    for (s64 i = 0; i < s->documents.count; i++) {
        if (s->documents[i].path.count && lsp_same_path(&s->scratch, s->documents[i].path, path)) return i;
    }
    return -1;
}

// Puts each open document's text in place of its file's.
static void lsp_rescan_open_documents(Lsp_Server *s) {
    for (s64 i = 0; i < s->documents.count; i++) {
        Lsp_Document *d = &s->documents[i];
        if (d->path.count) workspace_rescan_file(&s->workspace, d->path, String{d->text.data, d->text.count}, true);
    }
}

// Adds to *ids each program a file of which is below `folded`, a folded
// directory.
static void lsp_programs_below(Lsp_Server *s, String folded, Array<s64> *ids) {
    for (s64 i = 0; i < s->workspace.programs.count; i++) {
        Lsp_Program *p = &s->workspace.programs[i];
        for (s64 k = 0; k < p->files.count; k++) {
            if (lsp_path_within(p->files[k], folded)) {
                array_add(ids, p->id);
                break;
            }
        }
    }
}

// Scans the file at `path` again from the disk: gone when it isn't there,
// an empty text when it is but can't be read (its check says why). One the
// scan wouldn't take isn't read at all.
static void lsp_rescan_from_disk(Lsp_Server *s, String path) {
    if (!workspace_takes(&s->workspace, path)) return;
    String text = {};
    bool exists = os_read_file(&s->scratch, path, &text);
    if (!exists) {
        exists = os_file_exists(path);
        text = {};
    }
    workspace_rescan_file(&s->workspace, path, text, exists);
}

static void lsp_start_walk(Lsp_Server *s, Array<String> made);

// Paths made, changed or deleted on the disk, as the editor says, read
// again from it as one batch, which tells which of them each is better
// than the change's type, as more may have come since. A rig.lock changes
// its directory's projects and the files below it; a .rig file is read
// again, unless it's open, whose text stands for it. Any other path is a
// directory's, or a file the workspace doesn't read: a directory that's
// there now is walked on the scan thread (lsp_start_walk), as the scan
// would walk it, which brings in the files of one renamed so (the editor
// tells of the directory, not of each file in it); one that's gone takes
// every file below it with it. A path where the workspace holds nothing,
// or one under a directory the scan leaves out (.git, an excluded folder),
// costs nothing but the question, however many there are: the deleted ones
// first, then the rest, so a rename near SCAN_MAX_FILES has room. Once the
// batch is read, the open documents' texts are put back once, if a
// directory went or a lock changed, and the programs worked out once, if
// anything changed. The programs a .rig file belonged to (lsp_programs_of,
// its index's too) and belongs to now (the scan's) are checked after the
// pause, and for a rig.lock every program whose main file is below it, its
// project's, and for a directory gone every program a file of which was
// below it (one made, once it's walked): with the check setting onSave
// too, since the disk changed. True when the programs were worked out.
static bool lsp_files_changed(Lsp_Server *s, Array<String> paths) {
    Lsp_Workspace *w = &s->workspace;
    Array<String> files = {}, locks = {}, gone = {}, made = {};
    Array<s64> ids = {};
    for (s64 i = 0; i < paths.count; i++) {
        String path = paths[i];
        if (lsp_same_name(&s->scratch, path_last_name(path, HOST_IS_WINDOWS), str("rig.lock"))) {
            if (!workspace_leaves_out(w, path_directory(path, HOST_IS_WINDOWS))) array_add(&locks, path);
        } else if (is_rig_file(path)) {
            if (lsp_document_of_path(s, path) >= 0 || !workspace_takes(w, path)) continue;
            array_add(&files, path);
            lsp_programs_of(s, path, &ids);
        } else {
            File_Kind kind = os_file_kind(path);
            if (kind == FILE_KIND_DIRECTORY) {
                array_add(&made, path);
            } else if (kind == FILE_KIND_NONE && workspace_held_below(w, path) > 0) {
                array_add(&gone, path);
                lsp_programs_below(s, os_fold_case(&s->scratch, path), &ids);
            }
        }
    }
    bool changed = false, put_back = false;
    for (s64 i = 0; i < gone.count; i++) {
        if (workspace_forget_below(w, gone[i])) changed = put_back = true;
    }
    for (s64 i = 0; i < locks.count; i++) {
        workspace_lock_changed(w, locks[i]);
        changed = put_back = true;
    }
    for (s64 i = 0; i < files.count; i++) {
        lsp_rescan_from_disk(s, files[i]);
        changed = true;
    }
    if (put_back) lsp_rescan_open_documents(s);
    if (made.count) lsp_start_walk(s, made);
    if (changed) lsp_update_programs(s);
    for (s64 i = 0; i < files.count; i++) workspace_programs_of(w, files[i], &ids);
    for (s64 i = 0; i < locks.count; i++) {
        String folded = os_fold_case(&s->scratch, path_directory(locks[i], HOST_IS_WINDOWS));
        for (s64 k = 0; k < w->programs.count; k++) {
            if (lsp_path_within(w->programs[k].key, folded)) array_add(&ids, w->programs[k].id);
        }
    }
    lsp_request_checks(s, ids, s->now + s->settings.check_delay, 1);
    array_free(&files);
    array_free(&locks);
    array_free(&gone);
    array_free(&made);
    array_free(&ids);
    return changed;
}

// The paths that changed while a scan or a walk ran, read again as one
// batch (lsp_files_changed), now that its result is in. True when the
// programs were worked out.
static bool lsp_take_changed(Lsp_Server *s) {
    if (s->changed.count == 0) return false;
    Array<String> changed = s->changed;
    Arena arena = s->changed_arena;
    s->changed = {};
    s->changed_arena = {};
    bool updated = lsp_files_changed(s, changed);
    array_free(&changed);
    arena_free(&arena);
    return updated;
}

// Takes a scan's files into the workspace, with each open document's text
// in place of its file's and the paths that changed while it ran read
// again, and works the programs out. `log`: the scan is said (not when
// there are no folders, so nothing was scanned).
static void lsp_take_scan(Lsp_Server *s, Scan_Result *r, bool log) {
    if (log) {
        if (r->capped) {
            lsp_log(s, string_printf(&s->scratch, "stopped looking for .rig files at %lld",
                                     (long long)s->workspace.max_files));
        }
        lsp_log(s, string_printf(&s->scratch, "scanned %lld .rig file%s in %lld director%s in %lld ms",
                                 (long long)r->files.count, r->files.count == 1 ? "" : "s", (long long)r->directories,
                                 r->directories == 1 ? "y" : "ies", (long long)r->milliseconds));
    }
    workspace_take_scan(&s->workspace, r);
    s->workspace_ready = true;
    lsp_rescan_open_documents(s);
    if (!lsp_take_changed(s)) lsp_update_programs(s);
}

// Takes a walk of directories made into the workspace (it says when it
// stopped at the most files or directories), with each open document's
// text in place of its file's, works the programs out, and has every
// program a file of which is below those directories checked after the
// pause; then reads again the paths that changed while it ran.
static void lsp_take_walk(Lsp_Server *s, Lsp_Scan *walk) {
    Scan_Result *r = &walk->result;
    if (r->capped) {
        lsp_log(s, string_printf(&s->scratch, "stopped looking for .rig files at %lld",
                                 (long long)s->workspace.max_files));
    }
    if (r->directories_capped) {
        lsp_log(s, string_printf(&s->scratch, "stopped looking in the directories made at %lld directories",
                                 (long long)WALK_MAX_DIRECTORIES));
    }
    workspace_take_walk(&s->workspace, walk->directories, r);
    lsp_rescan_open_documents(s);
    lsp_update_programs(s);
    Array<s64> ids = {};
    for (s64 i = 0; i < walk->directories.count; i++) {
        lsp_programs_below(s, os_fold_case(&s->scratch, walk->directories[i]), &ids);
    }
    lsp_request_checks(s, ids, s->now + s->settings.check_delay, 1);
    array_free(&ids);
    lsp_take_changed(s);
}

// Fills a scan's or a walk's result, scan_folders' or walk_directories'.
static void lsp_scan_run(Lsp_Scan *scan, const s32 *stop) {
    if (scan->walk) {
        walk_directories(scan->directories, scan->folders, scan->exclude, &scan->places, scan->cache, scan->room,
                         WALK_MAX_DIRECTORIES, stop, &scan->result);
    } else {
        scan_folders(scan->folders, scan->exclude, &scan->places, scan->cache, scan->room, stop, &scan->result);
    }
}

// The scan thread: the folders scanned, or the directories walked, then the
// result posted. It touches nothing of the server's but lsp_post, and
// nothing of the scan's once it's posted.
static void lsp_scan_thread(void *data) {
    Lsp_Scan *scan = (Lsp_Scan *)data;
    lsp_scan_run(scan, &scan->stop);
    lsp_post(scan->server, {LSP_EVENT_SCANNED, {}, {}, scan});
}

// Stops the scan or walk that runs, if one does: it ends at the next
// directory it would list, or file it would read, and posts what it found
// so far.
static void lsp_stop_scan(Lsp_Server *s) {
    if (s->scanning) __atomic_store_n(&s->scan->stop, 1, __ATOMIC_RELEASE);
}

// Says that a scan or a walk was stopped, with how far it got.
static void lsp_log_stopped_scan(Lsp_Server *s, const Lsp_Scan *scan) {
    const Scan_Result *r = &scan->result;
    if (!r->stopped) return;
    lsp_log(s, string_printf(&s->scratch, "stopped %s after %lld .rig file%s in %lld director%s",
                             scan->walk ? "walking the directories made" : "the scan of the workspace",
                             (long long)r->files.count, r->files.count == 1 ? "" : "s", (long long)r->directories,
                             r->directories == 1 ? "y" : "ies"));
}

// A scan or a walk, made: the workspace's exclude globs, places and cache
// copied into its own arena; the rest is the caller's to fill.
static Lsp_Scan *lsp_scan_make(Lsp_Server *s) {
    Lsp_Scan *scan = (Lsp_Scan *)heap_realloc(nullptr, sizeof(Lsp_Scan));
    *scan = {};
    scan->server = s;
    for (s64 i = 0; i < s->settings.exclude.count; i++) {
        array_add(&scan->exclude, string_copy(&scan->arena, s->settings.exclude[i]));
    }
    for (s64 i = 0; i < 2; i++) scan->places.places[i] = string_copy(&scan->arena, s->workspace.places.places[i]);
    scan->cache = string_copy(&scan->arena, s->workspace.cache);
    return scan;
}

static void lsp_scanned(Lsp_Server *s, Lsp_Scan *scan);

// Runs `scan` on the scan thread, which posts its result. When the thread
// can't be started, it runs here, and its result is taken at once.
static void lsp_scan_start(Lsp_Server *s, Lsp_Scan *scan) {
    if (!lsp_thread_start(lsp_scan_thread, scan)) {
        lsp_log(s, string_printf(&s->scratch, "can't start the thread that scans the workspace, so it's %s here: " STR_FMT,
                                 scan->walk ? "walked" : "scanned", STR_ARG(os_error_message(&s->scratch))));
        lsp_scan_run(scan, nullptr);
        lsp_scanned(s, scan);
        lsp_scan_free(scan);
        return;
    }
    s->scanning = true;
    s->scan = scan;
}

// Scans the workspace's folders again, on the scan thread; when a scan or
// a walk runs, it's stopped, and the new scan starts once it has ended.
// With no folders there's nothing to scan: the workspace is emptied at
// once.
static void lsp_start_scan(Lsp_Server *s) {
    if (s->scanning) {
        s->scan_again = true;
        lsp_stop_scan(s);
        return;
    }
    if (s->folders.count == 0) {
        Scan_Result r = {};
        r.projects = lsp_projects_make();
        lsp_take_scan(s, &r, false);
        return;
    }
    Lsp_Scan *scan = lsp_scan_make(s);
    for (s64 i = 0; i < s->folders.count; i++) array_add(&scan->folders, string_copy(&scan->arena, s->folders[i]));
    scan->room = s->workspace.max_files;
    lsp_scan_start(s, scan);
}

// A path made, and its length, folded, for lsp_start_walk's order.
struct Lsp_Made {
    String path;
    String folded;
};

static int lsp_compare_made(const void *x, const void *y) {
    s64 a = ((const Lsp_Made *)x)->folded.count, b = ((const Lsp_Made *)y)->folded.count;
    return a < b ? -1 : a > b ? 1 : 0;
}

// Walks the directories `made` on the scan thread (walk_directories), as
// the scan walks a folder, when no scan or walk runs (the paths that change
// while one runs wait for it). Each is walked once, and none below another
// one walked, the shortest looked at first, whatever their count: an
// editor may tell of every directory made. One the scan leaves out isn't
// walked. Its files may number what the workspace has room for, those it
// holds below them counted once (workspace_walk_room).
static void lsp_start_walk(Lsp_Server *s, Array<String> made) {
    Array<Lsp_Made> order = {};
    for (s64 i = 0; i < made.count; i++) array_add(&order, Lsp_Made{made[i], os_fold_case(&s->scratch, made[i])});
    if (order.count) qsort(order.data, (size_t)order.count, sizeof(Lsp_Made), lsp_compare_made);
    Table<bool> walked = {};
    Array<String> directories = {}, folders = {};
    for (s64 i = 0; i < order.count; i++) {
        bool below = false;
        for (String d = order[i].folded; d.count && !below;) {
            below = table_get(&walked, d) != nullptr;
            String up = path_directory(d, HOST_IS_WINDOWS);
            if (string_eq(up, d)) break;
            d = up;
        }
        String folder = {};
        if (below || !workspace_walks(&s->workspace, order[i].path, &folder)) continue;
        table_put(&walked, order[i].folded, true);
        array_add(&directories, order[i].path);
        array_add(&folders, folder);
    }
    if (directories.count) {
        Lsp_Scan *walk = lsp_scan_make(s);
        walk->walk = true;
        for (s64 i = 0; i < directories.count; i++) {
            array_add(&walk->directories, string_copy(&walk->arena, directories[i]));
            array_add(&walk->folders, string_copy(&walk->arena, folders[i]));
        }
        walk->room = workspace_walk_room(&s->workspace, directories);
        lsp_scan_start(s, walk);
    }
    table_free(&walked);
    array_free(&order);
    array_free(&directories);
    array_free(&folders);
}

// A scan's or a walk's result came: taken, unless the folders or the
// exclude setting changed while it ran, when it's dropped (the event frees
// it) and the folders scanned again.
static void lsp_scanned(Lsp_Server *s, Lsp_Scan *scan) {
    s->scanning = false;
    s->scan = nullptr;
    if (s->scan_again) {
        s->scan_again = false;
        lsp_log_stopped_scan(s, scan);
        lsp_start_scan(s);
        return;
    }
    if (scan->walk) {
        lsp_take_walk(s, scan);
    } else {
        lsp_take_scan(s, &scan->result, true);
    }
}

// ---------------------------------------------------------------------------
// Running checks

String check_input(Lsp_Server *s, const Lsp_Program *p) {
    Json_Writer w = {};
    json_begin_object(&w);
    json_write_key(&w, str("main"));
    json_write_string(&w, p->main);
    json_write_key(&w, str("mode"));
    json_write_string(&w, str(program_mode_name(p->mode)));
    json_write_key(&w, str("run_compile_time_code"));
    json_write_bool(&w, s->settings.run_compile_time_code);
    json_write_key(&w, str("overlays"));
    json_begin_object(&w);
    for (s64 i = 0; i < s->documents.count; i++) {
        Lsp_Document *d = &s->documents[i];
        if (d->path.count == 0) continue;  // untitled: no file to stand for
        json_write_key(&w, d->path);
        json_write_string(&w, String{d->text.data, d->text.count});
    }
    json_end_object(&w);
    json_end_object(&w);
    return json_take(&s->scratch, &w);
}

// Where the child of a check of the program whose main file is `main`
// runs: the workspace folder holding it, else its own directory. A view of
// the folder's path or of `main`, which the caller copies.
static String lsp_check_directory(Lsp_Server *s, String main) {
    String key = os_fold_case(&s->scratch, main);
    for (s64 i = 0; i < s->folders.count; i++) {
        if (lsp_path_within(key, os_fold_case(&s->scratch, s->folders[i]))) return s->folders[i];
    }
    return path_directory(main, HOST_IS_WINDOWS);
}

// What a JSON value that isn't an object is, for the log.
static const char *lsp_json_kind_name(Json_Kind kind) {
    switch (kind) {
    case JSON_NULL: return "null";
    case JSON_FALSE: return "false";
    case JSON_TRUE: return "true";
    case JSON_NUMBER: return "a number";
    case JSON_STRING: return "a string";
    case JSON_ARRAY: return "an array";
    case JSON_OBJECT: return "an object";
    }
    return "a value";
}

// Why a program couldn't be loaded, from its child's stderr `err`: each
// line that starts with "rig: error: ", as rig says why (lsp_check.h's
// "loaded"), without it and without a \r before its \n, then a \n, in the
// arena. A #run's output, the rest, is no reason: there is none, when the
// program wasn't loaded.
static String lsp_load_reasons(Arena *a, String err) {
    String prefix = str("rig: error: ");
    Array<u8> reasons = {};
    for (s64 at = 0; at < err.count;) {
        s64 end = at;
        while (end < err.count && err.data[end] != '\n') end++;
        String line = string_slice(err, at, end - at);
        at = end + 1;
        if (line.count && line.data[line.count - 1] == '\r') line.count--;
        if (line.count <= prefix.count || memcmp(line.data, prefix.data, (size_t)prefix.count) != 0) continue;
        for (s64 i = prefix.count; i < line.count; i++) array_add(&reasons, line.data[i]);
        array_add(&reasons, '\n');
    }
    String text = string_copy(a, String{reasons.data, reasons.count});
    array_free(&reasons);
    return text;
}

// The blocks of the arenas a check's worker holds its child's output and
// the tree parsed from it in, megabytes for a big program. Each block is
// large enough that LLVM's rpmalloc, which the Windows build links in
// place of the C runtime's malloc, maps it from the system and gives it
// back when it's freed: blocks of 64 KiB would stay in its caches once the
// run is freed, so the server would hold its biggest check's tree for
// good. (On Linux, glibc's malloc keeps freed blocks only up to its trim
// threshold, a few megabytes for each of its arenas.)
const u64 LSP_RUN_BLOCK = 4 * 1024 * 1024;

// A check's worker: the child run, its answer read, the run posted. It
// touches nothing but its run, and the server's queue through lsp_post,
// and nothing of the run once it's posted.
static void lsp_check_thread(void *data) {
    Check_Run *run = (Check_Run *)data;
    run->arena = arena_make(LSP_RUN_BLOCK);
    Arena child = arena_make(LSP_RUN_BLOCK);  // the child's output, dropped once read
    Process_Result result = {};
    String why = {};
    s64 dropped = 0;
    run->started = lsp_milliseconds();
    run->end = lsp_run_child(&child, run->argv, run->directory, run->input, run->milliseconds, run->stop, &result,
                             &why, LSP_CHILD_OUTPUT_MAX, &dropped);
    run->took = lsp_milliseconds() - run->started;
    run->result.exit_code = result.exit_code;
    run->result.timed_out = result.timed_out;
    switch (run->end) {
    case CHILD_NOT_STARTED:
        run->outcome = CHECK_NOT_STARTED;
        run->why = string_copy(&run->own, why);
        break;
    case CHILD_TIMED_OUT:
        run->outcome = CHECK_TIMED_OUT;
        break;
    case CHILD_STOPPED:
        run->outcome = CHECK_STOPPED;
        break;
    case CHILD_EXITED:
        run->outcome = CHECK_NO_ANSWER;
        if (result.exit_code != 0) break;
        // The index is read and decoded here, off the main thread: it can
        // be megabytes.
        if (!json_parse(&run->arena, result.out, &run->index, &why)) {
            run->why = string_copy(&run->own, why);
        } else if (run->index->kind != JSON_OBJECT) {
            run->why = string_printf(&run->own, "it's %s", lsp_json_kind_name(run->index->kind));
            run->index = nullptr;
        } else if (!lsp_index_read(&run->own, run->index, &run->decoded, &run->why)) {
            run->refused = true;
            run->index = nullptr;
        } else {
            run->outcome = CHECK_ANSWERED;
            if (!run->decoded->loaded) run->reasons = lsp_load_reasons(&run->own, result.err);
        }
        break;
    }
    if (!run->index) arena_free(&run->arena);
    // What it wrote on stderr (lsp_run_child kept only the first
    // LSP_CHILD_OUTPUT_MAX bytes), but for a stopped check's, which nothing
    // logs.
    if (run->outcome != CHECK_STOPPED) {
        run->result.err = string_copy(&run->own, result.err);
        run->err_dropped = dropped;
    }
    arena_free(&child);
    lsp_post(run->server, {LSP_EVENT_CHECKED, {}, {}, run});
}

// A child's exit status, as the system writes it: on Windows one of
// 0xC0000000 and above, an exception's (0xC0000005 for an access
// violation), in hex.
static String lsp_exit_status(Arena *a, s32 status) {
    if (HOST_IS_WINDOWS && (u32)status >= 0xC0000000u) return string_printf(a, "0x%08X", (unsigned)status);
    return string_printf(a, "%d", (int)status);
}

// Logs how a check ended, after what its child wrote on stderr, a line of
// the log for each of its lines. A stopped check logs nothing.
static void lsp_log_check(Lsp_Server *s, const Check_Run *run) {
    if (run->outcome == CHECK_STOPPED) return;
    String err = run->result.err;
    for (s64 at = 0; at < err.count;) {
        s64 end = at;
        while (end < err.count && err.data[end] != '\n') end++;
        String line = string_slice(err, at, end - at);
        if (line.count && line.data[line.count - 1] == '\r') line.count--;
        lsp_log(s, string_printf(&s->scratch, STR_FMT ": " STR_FMT, STR_ARG(run->main), STR_ARG(line)));
        at = end + 1;
    }
    if (run->err_dropped) {
        lsp_log(s, string_printf(&s->scratch, STR_FMT ": ... (%lld more bytes)", STR_ARG(run->main),
                                 (long long)run->err_dropped));
    }
    switch (run->outcome) {
    case CHECK_ANSWERED:
        lsp_log(s, string_printf(&s->scratch, "checked " STR_FMT " (%s) in %lld ms", STR_ARG(run->main),
                                 program_mode_name(run->mode), (long long)run->took));
        break;
    case CHECK_NO_ANSWER:
        if (run->why.count) {
            lsp_log(s, string_printf(&s->scratch, "rig lsp-check's output for " STR_FMT " isn't %s: " STR_FMT,
                                     STR_ARG(run->main), run->refused ? "an index" : "a JSON object",
                                     STR_ARG(run->why)));
        } else {
            lsp_log(s, string_printf(&s->scratch,
                                     "rig lsp-check stopped without an answer (exit status " STR_FMT
                                     "), checking " STR_FMT,
                                     STR_ARG(lsp_exit_status(&s->scratch, run->result.exit_code)), STR_ARG(run->main)));
        }
        break;
    case CHECK_TIMED_OUT:
        lsp_log(s, string_printf(&s->scratch, "checking " STR_FMT " took longer than " STR_FMT " s and was stopped",
                                 STR_ARG(run->main), STR_ARG(lsp_seconds(&s->scratch, run->milliseconds))));
        break;
    case CHECK_NOT_STARTED:
        lsp_log(s, string_printf(&s->scratch, "couldn't start rig lsp-check for " STR_FMT ": " STR_FMT,
                                 STR_ARG(run->main), STR_ARG(run->why)));
        break;
    case CHECK_STOPPED:
        break;
    }
}

// Keeps how a check ended as its program's answer: the decoded index, the
// marks of its texts and why it couldn't be loaded, when it answered, taken
// over from the run; the outcome and the time limit, unless it was
// stopped, which says nothing about the program.
static void lsp_keep_answer(Lsp_Server *s, Check_Run *run) {
    if (run->outcome == CHECK_STOPPED) return;
    Program_Answer *answer = lsp_program_answer(s, run->program);
    if (!answer) {
        Program_Answer fresh = {};
        fresh.program = run->program;
        array_add(&s->answers, fresh);
        answer = &s->answers[s->answers.count - 1];
    }
    if (run->outcome == CHECK_ANSWERED) {
        lsp_index_free(answer->index);
        answer->index = run->decoded;
        run->decoded = nullptr;
        answer->generation = run->generation;
        array_free(&answer->marks);
        answer->marks = run->marks;
        run->marks = {};
        free((void *)answer->reasons.data);
        answer->reasons = run->reasons.count ? lsp_heap_copy(run->reasons) : String{};
    }
    answer->last = run->outcome;
    answer->exit_status = run->result.exit_code;
    free((void *)answer->why.data);
    answer->why = run->why.count ? lsp_heap_copy(run->why) : String{};
    answer->limit = run->milliseconds;
}

// Where the edits of the open document `d` that the answer maps through
// begin: true with *from the number of the first, when it maps through
// them (lsp_answer_file_map's rules); false when it doesn't, its index not
// holding d's file, or holding another text of it.
static bool lsp_answer_edits_from(const Program_Answer *answer, const Lsp_Document *d, u64 index_hash, s64 *from) {
    for (s64 i = 0; i < answer->marks.count; i++) {
        const Lsp_Text_Mark *mark = &answer->marks.data[i];
        if (mark->serial != d->serial) continue;
        *from = mark->next_edit;
        return mark->hash == index_hash && mark->next_edit >= d->edits_from;
    }
    // Opened after the check began: through every edit since its opening,
    // when it was opened with the text the index read.
    *from = 0;
    return d->open_hash == index_hash && d->edits_from == 0;
}

// Forgets the edits of the open document `d` that nothing maps through any
// more: those before the first that an answer (lsp_answer_edits_from) or a
// check that runs, whose answer will be its marks', may still need. A
// check that runs with no mark of it began before it was opened, so its
// answer maps through every edit since the opening, while none is
// forgotten yet.
static void lsp_forget_edits(Lsp_Server *s, Lsp_Document *d) {
    s64 lowest = d->edits_from + d->edits.count;
    String key = d->path.count ? os_fold_case(&s->scratch, d->path) : String{};
    for (s64 i = 0; key.count && i < s->answers.count; i++) {
        const Program_Answer *answer = &s->answers[i];
        s32 file = answer->index ? lsp_index_file(answer->index, key) : -1;
        s64 from = 0;
        if (file >= 0 && lsp_answer_edits_from(answer, d, answer->index->files[file].hash, &from) && from < lowest) {
            lowest = from;
        }
    }
    for (s64 i = 0; key.count && i < s->runs.count; i++) {
        const Check_Run *run = s->runs[i];
        bool marked = false;
        for (s64 k = 0; k < run->marks.count; k++) {
            const Lsp_Text_Mark *mark = &run->marks.data[k];
            if (mark->serial != d->serial) continue;
            marked = true;
            if (mark->next_edit < lowest) lowest = mark->next_edit;
        }
        if (!marked && d->edits_from == 0) lowest = 0;
    }
    lsp_document_forget_edits(d, lowest);
}

// A closed file's text on the disk, as one request read it (Lsp_Lookups):
// `read` false when it couldn't be read.
struct Lsp_Disk_Text {
    String key;  // the file's, os_fold_case of its path
    String text;
    u64 hash;  // hash_string of `text`
    bool read;
};

// A file of an answer's index as it is now, looked up once for a request
// (lsp_lookup_map), as Lsp_Mapped_File is for a publish: `mapped` false
// when its entries are stale.
struct Lsp_Answer_File {
    s64 program;  // the answer's
    s32 file;
    bool mapped;
    Lsp_File_Map map;
};

// A file's text now as one request answers with places in it
// (lsp_text_now): its key, the URI it is known by (lsp_uri_of; `known`
// false for none), and its editor's lines, made the first time a place in
// it is answered with.
struct Lsp_Text_Now {
    String key;
    String uri;
    bool known;
    const u8 *data;  // the text's, which its lines are of
    Lsp_Lines lines;
};

// What one request about the code has looked up, so that it reads each
// closed file from the disk, and hashes it, at most once, however many
// programs hold the file (each of Basic's is in almost every program), and
// works out each answer's file maps once, and each file's lines and URI
// once, however many places it answers with there. Made for one request
// and freed at its end (lsp_lookups_free), its texts in the scratch arena:
// a file may change on the disk before the next request, and an edit moves
// an open document's edits (Lsp_File_Map).
struct Lsp_Lookups {
    Array<Lsp_Disk_Text> disk;
    Array<Lsp_Answer_File> maps;
    Array<Lsp_Text_Now> texts;
};

static void lsp_lookups_free(Lsp_Lookups *l) {
    array_free(&l->disk);
    array_free(&l->maps);
    for (s64 i = 0; i < l->texts.count; i++) lsp_lines_free(&l->texts[i].lines);
    array_free(&l->texts);
}

// The text on the disk of the closed file at `path`, whose key is `key`,
// in *text, and its hash in *hash: read into `a` and counted (disk_reads)
// the first time the request asks, then taken from `l`. False when it
// can't be read.
static bool lsp_disk_text(Lsp_Server *s, Lsp_Lookups *l, String key, String path, Arena *a, String *text,
                          u64 *hash) {
    s64 i = 0;
    while (i < l->disk.count && !string_eq(l->disk[i].key, key)) i++;
    if (i == l->disk.count) {
        Lsp_Disk_Text t = {};
        t.key = key;
        t.read = os_read_file(a, path, &t.text);
        if (t.read) t.hash = hash_string(t.text);
        s->disk_reads++;
        array_add(&l->disk, t);
    }
    *text = l->disk[i].text;
    *hash = l->disk[i].hash;
    return l->disk[i].read;
}

// lsp_answer_file_map's work, a closed file's text taken from `l` when
// there is one (lsp_disk_text), else read into `a`.
static bool lsp_file_map_in(Lsp_Server *s, const Program_Answer *answer, s32 file, Arena *a, Lsp_Lookups *l,
                            Lsp_File_Map *out) {
    *out = {};
    out->document = -1;
    const Lsp_Index_File *f = &answer->index->files[file];
    if (f->made) return false;
    for (s64 i = 0; i < s->documents.count; i++) {
        const Lsp_Document *d = &s->documents[i];
        if (!d->path.count || !string_eq(os_fold_case(a, d->path), f->key)) continue;
        s64 from = 0;
        if (!lsp_answer_edits_from(answer, d, f->hash, &from)) return false;
        out->text = String{d->text.data, d->text.count};
        out->document = i;
        out->edits = d->edits.data + (from - d->edits_from);
        out->count = d->edits_from + d->edits.count - from;
        return true;
    }
    String text = {};
    u64 hash = 0;
    if (l) {
        if (!lsp_disk_text(s, l, f->key, f->path, a, &text, &hash)) return false;
    } else {
        if (!os_read_file(a, f->path, &text)) return false;
        hash = hash_string(text);
    }
    if (hash != f->hash) return false;
    out->text = text;
    out->from_disk = true;
    return true;
}

bool lsp_answer_file_map(Lsp_Server *s, const Program_Answer *answer, s32 file, Arena *a, Lsp_File_Map *out) {
    return lsp_file_map_in(s, answer, file, a, nullptr, out);
}

// File `file` of `answer`'s index as it is now, from `l` or looked up
// (lsp_file_map_in, its closed file's text read once for the request) and
// added to it: null when its entries are stale. The map is in l->maps,
// which moves as it grows: it is good until the next lookup, so whatever
// keeps one copies it. Keeping it only saves lsp_file_map_in's work again
// (the disk's texts are l's either way): no answer depends on it, so no
// test can tell it's there but by the time a request takes.
static const Lsp_File_Map *lsp_lookup_map(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer, s32 file) {
    for (s64 i = 0; i < l->maps.count; i++) {
        Lsp_Answer_File *m = &l->maps[i];
        if (m->program == answer->program && m->file == file) return m->mapped ? &m->map : nullptr;
    }
    Lsp_Answer_File m = {};
    m.program = answer->program;
    m.file = file;
    m.mapped = lsp_file_map_in(s, answer, file, &s->scratch, l, &m.map);
    array_add(&l->maps, m);
    return m.mapped ? &l->maps[l->maps.count - 1].map : nullptr;
}

// ---------------------------------------------------------------------------
// Publishing diagnostics

// Whether diagnostics are published now: after initialized and before
// shutdown, while the check setting isn't off (and there's a child to
// check with). The answers are kept meanwhile all the same.
static bool lsp_publishing(Lsp_Server *s) {
    return s->initialized && s->state == LSP_RUNNING && lsp_checking(s);
}

// The entry of `published` for the file whose key is `key`, or -1.
static s64 lsp_published_index(Lsp_Server *s, String key) {
    for (s64 i = 0; i < s->published.count; i++) {
        if (string_eq(s->published[i].key, key)) return i;
    }
    return -1;
}

// Forgets entry `i` of `published`.
static void lsp_published_forget(Lsp_Server *s, s64 i) {
    lsp_published_free(&s->published[i]);
    s->published[i] = s->published[s->published.count - 1];
    s->published.count--;
}

// The open document whose file's key is `key`, or -1.
static s64 lsp_document_of_key(Lsp_Server *s, String key) {
    for (s64 i = 0; i < s->documents.count; i++) {
        const Lsp_Document *d = &s->documents[i];
        if (d->path.count && string_eq(os_fold_case(&s->scratch, d->path), key)) return i;
    }
    return -1;
}

// The URI the file whose key is `key` is published under, in *uri, and the
// version its diagnostics are of, in *version (-1 for none): an open
// document's own URI, as the client gave it, and its version; else the URI
// it was last published under; else its path's (lsp_uri_from_path), the
// path an index or a program gives (`path`, when the caller has it, else
// looked for). False when no path is known for it, so there's nothing to
// send it under.
static bool lsp_uri_of(Lsp_Server *s, String key, String path, String *uri, s64 *version) {
    *version = -1;
    s64 d = lsp_document_of_key(s, key);
    if (d >= 0) {
        *uri = s->documents[d].uri;
        *version = s->documents[d].version;
        return true;
    }
    s64 p = lsp_published_index(s, key);
    if (p >= 0) {
        *uri = s->published[p].uri;
        return true;
    }
    for (s64 i = 0; !path.count && i < s->answers.count; i++) {
        const Lsp_Index *x = s->answers[i].index;
        s32 file = x ? lsp_index_file(x, key) : -1;
        if (file >= 0) path = x->files[file].path;
    }
    for (s64 i = 0; !path.count && i < s->workspace.programs.count; i++) {
        if (string_eq(s->workspace.programs[i].key, key)) path = s->workspace.programs[i].main;
    }
    if (!path.count) return false;
    *uri = lsp_uri_from_path(&s->scratch, path);
    return true;
}

// What the editor is told, on the program's main file, of how its last
// check ended when that gave no index (design, section 4, Robustness), in
// the arena; empty when it gave one. The answer's index, the last one
// that came, stays shown beside it until a check answers again.
static String lsp_outcome_message(Arena *a, const Program_Answer *answer) {
    switch (answer->last) {
    case CHECK_TIMED_OUT:
        return string_printf(a, "checking took longer than " STR_FMT " s and was stopped",
                             STR_ARG(lsp_seconds(a, answer->limit)));
    case CHECK_NO_ANSWER:
        // Output that isn't JSON, or isn't an index, has its why; a child
        // that ended with a status but 0 (a crash, a #run's exit, C that
        // called a Rig procedure outside every call a #run makes) none.
        if (answer->why.count) {
            return string_printf(a, "rig lsp-check's output isn't an index: " STR_FMT, STR_ARG(answer->why));
        }
        return string_printf(a, "rig lsp-check stopped without an answer (exit status " STR_FMT ")",
                             STR_ARG(lsp_exit_status(a, answer->exit_status)));
    case CHECK_NOT_STARTED:
        return string_printf(a, "rig lsp-check couldn't be started: " STR_FMT, STR_ARG(answer->why));
    case CHECK_ANSWERED:
    case CHECK_STOPPED:  // never an answer's: a stopped check changes nothing
        break;
    }
    return {};
}

// Where the diagnostic `d`, in a read-only file of the index `x` (a
// library's, or one of rig's own modules, which the editor shows but the
// project can't change), is shown in the project: the place it reaches it
// by. The first of:
// - the first related line whose place is in a project file: a failed
//   #run's frame, or the call or use its instance chain names, "called at
//   main.rig:5:10" for a library generic given a type it can't take,
//   "used at main.rig:5:8" for a library generic struct's instance. *file and *start = *end its place, *name
//   true: the range is the name written there, once its text is known
//   (lsp_name_end);
// - the #import that reaches the file's module: the first string of a
//   project file that names a file of another module (an #import, not a
//   #load, which stays in its file's module), whose module is the file's
//   or imports it, at any depth through the modules' imports. *file and
//   [*start, *end] the string, its quotes included, *name false.
// False when there's neither, Preload's files' errors among them, which
// nothing imports by a string: the diagnostic goes at the program's main
// file's start.
static bool lsp_relocate(const Lsp_Index *x, const Lsp_Index_Diagnostic *d, s32 *file, s64 *start, s64 *end,
                         bool *name) {
    for (s64 i = 0; i < d->related.count; i++) {
        const Lsp_Index_Related *line = &d->related[i];
        if (line->file < 0 || !x->files[line->file].project) continue;
        *file = line->file;
        *start = *end = line->at;
        *name = true;
        return true;
    }
    s32 module = d->file >= 0 ? x->files[d->file].module : -1;
    if (module < 0) return false;  // a program not loaded has no modules
    // The modules that reach `module`: it, and each that imports one that
    // does, until no more join (imports can go round in a cycle).
    Array<bool> reaches = {};
    for (s64 i = 0; i < x->modules.count; i++) array_add(&reaches, i == module);
    for (bool more = true; more;) {
        more = false;
        for (s64 i = 0; i < x->modules.count; i++) {
            const Lsp_Slice<s32> &imports = x->modules[i].imports;
            for (s64 k = 0; !reaches[i] && k < imports.count; k++) {
                if (reaches[imports[k]]) reaches[i] = more = true;
            }
        }
    }
    bool found = false;
    for (s64 i = 0; !found && i < x->strings.count; i++) {
        const Lsp_Index_String *string = &x->strings[i];
        s32 from = x->files[string->file].module;
        s32 to = x->files[string->target].module;
        if (!x->files[string->file].project || to < 0 || to == from || !reaches[to]) continue;
        *file = string->file;
        *start = string->at;
        *end = string->at + string->length;
        *name = false;
        found = true;
    }
    array_free(&reaches);
    return found;
}

// Adds to *keys the files the program `p`'s answer shows diagnostics in
// (lsp_file_diagnostics), copied to the scratch arena: its main file for
// one with no place, for how its last check ended when that gave no index,
// and for why it couldn't be loaded; each project file one is in; and,
// for one in a read-only file, the project file it's shown in
// (lsp_relocate), else the main file. For a program checked alone, its
// main file alone. A main file's key is the program's own, valid only
// until the programs are worked out again (lsp_update_programs). Some may
// come twice.
static void lsp_answer_keys(Lsp_Server *s, const Lsp_Program *p, const Program_Answer *answer, Array<String> *keys) {
    if (!answer) return;
    const Lsp_Index *x = answer->index;
    if (answer->last != CHECK_ANSWERED || (x && !x->loaded)) array_add(keys, p->key);
    for (s64 i = 0; x && i < x->diagnostics.count; i++) {
        const Lsp_Index_Diagnostic *d = &x->diagnostics[i];
        s32 file = d->file;
        s64 start = 0, end = 0;
        bool name = false;
        if (file >= 0 && !x->files[file].project && !lsp_relocate(x, d, &file, &start, &end, &name)) file = -1;
        if (file < 0 || p->alone) {
            array_add(keys, p->key);
        } else {
            array_add(keys, string_copy(&s->scratch, x->files[file].key));
        }
    }
}

// A file of an answer's index as it is now, looked up once
// (lsp_answer_file_map): `mapped` false when its entries are stale.
struct Lsp_Mapped_File {
    s32 file;
    bool mapped;
    Lsp_File_Map map;
};

// File `file` of `answer`'s index as it is now, from `maps` (this answer's)
// or looked up and added to them: null when its entries are stale.
static const Lsp_File_Map *lsp_mapped(Lsp_Server *s, const Program_Answer *answer, s32 file,
                                      Array<Lsp_Mapped_File> *maps) {
    for (s64 i = 0; i < maps->count; i++) {
        if ((*maps)[i].file == file) return (*maps)[i].mapped ? &(*maps)[i].map : nullptr;
    }
    Lsp_Mapped_File m = {};
    m.file = file;
    m.mapped = lsp_answer_file_map(s, answer, file, &s->scratch, &m.map);
    array_add(maps, m);
    return m.mapped ? &(*maps)[maps->count - 1].map : nullptr;
}

// The range [start, end] of an index's text of a file, mapped to the text
// it is now (`map`), as the editor's positions: false when an end falls in
// bytes an edit replaced since. `name`: the range is the name written from
// `start` on, its end found in the text now (lsp_name_end).
static bool lsp_map_range(Lsp_Server *s, const Lsp_File_Map *map, s64 start, s64 end, bool name, Lsp_Position *from,
                          Lsp_Position *to) {
    if (!lsp_edits_map(map->edits, map->count, &start, &end)) return false;
    if (name) end = lsp_name_end(map->text, start);
    *from = lsp_position(map->text, start, s->encoding, map->from_disk);
    *to = lsp_position(map->text, end, s->encoding, map->from_disk);
    return true;
}

// Adds to *out a diagnostic at the main file's start, (0,0), saying
// `message`, with no related line.
static void lsp_add_at_start(Array<Lsp_Diagnostic> *out, String message) {
    Lsp_Diagnostic d = {};
    d.message = message;
    array_add(out, d);
}

// The diagnostics the file whose key is `key` shows (in no order, repeats
// kept: lsp_diagnostics_join's), added to *ds, which lsp_diagnostics_free
// frees; their strings are the indexes' and the scratch arena's. For each
// program, in the workspace's order, with an answer:
// - Those its index has in that file, when the index lists it as a project
//   file and its text then is one the file's text now maps from
//   (lsp_answer_file_map): each range mapped through the edits since,
//   which leaves out one an end of which was in bytes an edit replaced,
//   until the next check, which that edit asked for.
// - Those its index has in a read-only file, which the editor can't fix
//   there, where the project reaches that file (lsp_relocate): when that's
//   in this file, mapped as its own are. Each one's message starts with its
//   own place, Rig's PATH:L:C (rig_place), the path alone when its place
//   in the file's text now isn't known: that text isn't one the index's
//   maps to, or an edit since cut into the place. For a client that shows
//   related information, that place is its first related location.
// - On its main file: those with no place, and those in a read-only file
//   that nothing reaches, at (0,0); how its last check ended, when that gave
//   no index (lsp_outcome_message), the last index's kept beside it; and
//   for an index of a program that couldn't be loaded, each reason rig
//   gave, else that it couldn't be loaded.
// - For a program checked alone, only those of its main file.
// Each related line that names a place in a file of the index whose text
// maps is a related location, its range the name written there (in the
// file's text now); the others have none, and are folded into the message
// (lsp_diagnostics.h).
static void lsp_file_diagnostics(Lsp_Server *s, String key, Array<Lsp_Diagnostic> *ds) {
    for (s64 i = 0; i < s->workspace.programs.count; i++) {
        const Lsp_Program *p = &s->workspace.programs[i];
        const Program_Answer *answer = lsp_program_answer(s, p->id);
        if (!answer) continue;
        bool main = string_eq(p->key, key);
        if (p->alone && !main) continue;
        const Lsp_Index *x = answer->index;
        if (main) {
            String outcome = lsp_outcome_message(&s->scratch, answer);
            if (outcome.count) lsp_add_at_start(ds, outcome);
            if (x && !x->loaded) {
                // A line each, as the worker kept them, '\n' after each.
                String reasons = answer->reasons;
                for (s64 at = 0; at < reasons.count;) {
                    s64 end = at;
                    while (end < reasons.count && reasons.data[end] != '\n') end++;
                    lsp_add_at_start(ds, string_slice(reasons, at, end - at));
                    at = end + 1;
                }
                if (!reasons.count) lsp_add_at_start(ds, str("the program couldn't be loaded"));
            }
        }
        if (!x) continue;
        s32 file = lsp_index_file(x, key);
        if (file >= 0 && !x->files[file].project) file = -1;
        Array<Lsp_Mapped_File> maps = {};
        for (s64 k = 0; k < x->diagnostics.count; k++) {
            const Lsp_Index_Diagnostic *d = &x->diagnostics[k];
            Lsp_Diagnostic out = {};
            s32 at = d->file;
            s64 start = d->start, end = d->end;
            bool name = false;
            bool read_only = at >= 0 && !x->files[at].project;
            if (read_only && !lsp_relocate(x, d, &at, &start, &end, &name)) at = -1;
            if (at < 0) {
                if (!main) continue;
            } else {
                if (file < 0 || at != file) continue;
                const Lsp_File_Map *map = lsp_mapped(s, answer, file, &maps);
                if (!map || !lsp_map_range(s, map, start, end, name, &out.start, &out.end)) continue;
            }
            out.message = d->message;
            if (read_only) {
                // Its own place, said: in the file's text now, which is the
                // index's on the disk but for an open document's edits.
                const Lsp_Index_File *f = &x->files[d->file];
                const Lsp_File_Map *map = lsp_mapped(s, answer, d->file, &maps);
                s64 from = d->start, to = d->end;
                Lsp_Diagnostic_Related place = {};
                if (map && lsp_edits_map(map->edits, map->count, &from, &to)) {
                    place.start = lsp_position(map->text, from, s->encoding, map->from_disk);
                    place.end = lsp_position(map->text, to, s->encoding, map->from_disk);
                    s64 line = 0, col = 0;
                    rig_place(map->text, from, &line, &col);
                    out.message = string_printf(&s->scratch, STR_FMT ":%lld:%lld: " STR_FMT, STR_ARG(f->path),
                                                (long long)line, (long long)col, STR_ARG(d->message));
                    s64 version = 0;
                    place.message = d->message;
                    if (s->related_information && lsp_uri_of(s, f->key, f->path, &place.uri, &version)) {
                        array_add(&out.related, place);
                    }
                } else {
                    out.message = string_printf(&s->scratch, STR_FMT ": " STR_FMT, STR_ARG(f->path),
                                                STR_ARG(d->message));
                }
            }
            for (s64 r = 0; r < d->related.count; r++) {
                const Lsp_Index_Related *line = &d->related[r];
                Lsp_Diagnostic_Related related = {};
                related.message = line->message;
                const Lsp_File_Map *map = line->file >= 0 ? lsp_mapped(s, answer, line->file, &maps) : nullptr;
                const Lsp_Index_File *f = line->file >= 0 ? &x->files[line->file] : nullptr;
                s64 version = 0;
                bool placed = map && lsp_map_range(s, map, line->at, line->at, true, &related.start, &related.end) &&
                              lsp_uri_of(s, f->key, f->path, &related.uri, &version);
                if (!placed) related.uri = {};  // folded into the message
                array_add(&out.related, related);
            }
            array_add(ds, out);
        }
        array_free(&maps);
    }
}

// Two keys in byte order, a shorter one before a longer one it starts.
static int lsp_key_order(String x, String y) {
    s64 n = x.count < y.count ? x.count : y.count;
    int c = n ? memcmp(x.data, y.data, (size_t)n) : 0;
    if (c) return c;
    return x.count < y.count ? -1 : x.count > y.count ? 1 : 0;
}

static int lsp_compare_keys(const void *a, const void *b) {
    return lsp_key_order(*(const String *)a, *(const String *)b);
}

static int lsp_compare_published(const void *a, const void *b) {
    return lsp_key_order(((const Lsp_Published *)a)->key, ((const Lsp_Published *)b)->key);
}

// Sends the file whose key is `key` `ds`, its diagnostics, under `uri`, with
// `version` (-1 for none), and keeps what it was sent, `sent`, unless that
// is none.
static void lsp_send_diagnostics(Lsp_Server *s, String key, String uri, s64 version, Array<Lsp_Diagnostic> ds,
                                 String sent) {
    lsp_send(s, lsp_publish_json(&s->scratch, uri, version, ds, s->related_information));
    // `uri` may be the old entry's own (lsp_uri_of), which forgetting it
    // frees: the new entry is made first.
    Lsp_Published fresh = {};
    if (ds.count) fresh = lsp_published_make(key, uri, sent);
    s64 at = lsp_published_index(s, key);
    if (at >= 0) lsp_published_forget(s, at);
    if (ds.count) array_add(&s->published, fresh);
}

// Works out again the diagnostics of the files whose keys are `keys`
// (os_fold_case of their paths; one may come twice), in the byte order of
// their keys, and sends each one's (textDocument/publishDiagnostics) when
// they differ from what it was last sent, a file sent nothing counting as
// sent none. A file published under another URI than the one it is now
// (an open document's: lsp_uri_of) is first sent none there. Nothing is
// sent while nothing is published (lsp_publishing).
static void lsp_publish_files(Lsp_Server *s, Array<String> keys) {
    if (!lsp_publishing(s) || keys.count == 0) return;
    qsort(keys.data, (size_t)keys.count, sizeof(String), lsp_compare_keys);
    for (s64 i = 0; i < keys.count; i++) {
        String key = keys[i];
        if (i > 0 && string_eq(keys[i - 1], key)) continue;
        Array<Lsp_Diagnostic> ds = {};
        lsp_file_diagnostics(s, key, &ds);
        lsp_diagnostics_join(&ds);
        String sent = lsp_diagnostics_json(&s->scratch, ds, s->related_information);
        String uri = {};
        s64 version = -1;
        if (lsp_uri_of(s, key, {}, &uri, &version)) {
            s64 at = lsp_published_index(s, key);
            if (at >= 0 && !string_eq(s->published[at].uri, uri)) {
                lsp_send_diagnostics(s, key, s->published[at].uri, -1, {}, {});
                at = -1;
            }
            if (!string_eq(at >= 0 ? s->published[at].sent : str("[]"), sent)) {
                lsp_send_diagnostics(s, key, uri, version, ds, sent);
            }
        }
        lsp_diagnostics_free(&ds);
    }
}

// Works out again the diagnostics of every file that shows some
// (lsp_publish_files), after answers were dropped with their programs: a
// file that showed a dropped answer's diagnostics is among them.
static void lsp_publish_shown(Lsp_Server *s) {
    Array<String> keys = {};
    for (s64 i = 0; i < s->published.count; i++) array_add(&keys, string_copy(&s->scratch, s->published[i].key));
    lsp_publish_files(s, keys);
    array_free(&keys);
}

// Sends none to every file that shows diagnostics, and forgets them, in
// the byte order of their keys: the check setting turned off.
static void lsp_clear_published(Lsp_Server *s) {
    if (s->published.count) {
        qsort(s->published.data, (size_t)s->published.count, sizeof(Lsp_Published), lsp_compare_published);
    }
    for (s64 i = 0; i < s->published.count; i++) {
        Lsp_Published *p = &s->published[i];
        s64 d = lsp_document_of_key(s, p->key);
        s64 version = d >= 0 && string_eq(s->documents[d].uri, p->uri) ? s->documents[d].version : -1;
        lsp_send(s, lsp_publish_json(&s->scratch, p->uri, version, {}, false));
        lsp_published_free(p);
    }
    s->published.count = 0;
}

// Asks the client to ask again for the inlay hints it shows
// (workspace/inlayHint/refresh), when it can be asked (inlay_refresh) and
// before shutdown, after which the server asks nothing. A check's answer
// gives the types of the declarations a file's hints show, and an editor
// asks for them only as it shows a file or its text changes: without it,
// the hints shown before the check ended would stay as they were. Each
// request's id is its own, "rig/inlayHint/N", N counting from 1; the
// answer changes nothing (lsp_response).
static void lsp_refresh_inlay_hints(Lsp_Server *s) {
    if (!s->inlay_refresh || s->state != LSP_RUNNING) return;
    s->inlay_refreshes++;
    Json_Writer w = {};
    json_begin_object(&w);
    json_write_key(&w, str("jsonrpc"));
    json_write_string(&w, str("2.0"));
    json_write_key(&w, str("id"));
    json_write_string(&w, string_printf(&s->scratch, "rig/inlayHint/%lld", (long long)s->inlay_refreshes));
    json_write_key(&w, str("method"));
    json_write_string(&w, str("workspace/inlayHint/refresh"));
    json_end_object(&w);
    lsp_send_writer(s, &w);
}

// A check ended (its worker posted it, or it couldn't start): its slot
// freed, the program checked again when an edit came meanwhile, its end
// logged, its answer kept, the diagnostics of the files it changes
// published and the client asked to show its inlay hints again
// (lsp_refresh_inlay_hints), unless its program is gone; then the run is
// freed. A check that ran compile-time code and ended as the editor said to
// run none, too late for its stop, counts as stopped.
static void lsp_checked(Lsp_Server *s, Check_Run *run) {
    if (run->runs_compile_time_code && !s->settings.run_compile_time_code) run->outcome = CHECK_STOPPED;
    for (s64 i = 0; i < s->runs.count; i++) {
        if (s->runs[i] == run) {
            s->runs[i] = s->runs[s->runs.count - 1];
            s->runs.count--;
            break;
        }
    }
    bool kept = checks_finished(&s->checks, run->program, run->generation, s->now);
    if (kept) {
        lsp_log_check(s, run);
        // The files the answer showed diagnostics in, and those it shows
        // now, are published again: a stopped check changes nothing.
        const Lsp_Program *p = lsp_find_program(s, run->program);
        bool changed = run->outcome != CHECK_STOPPED && p;
        Array<String> keys = {};
        if (changed) lsp_answer_keys(s, p, lsp_program_answer(s, run->program), &keys);
        lsp_keep_answer(s, run);  // its tree stays where run->index points, until the run is freed
        // The answer it replaced, and the run, may have been the last to
        // map through a document's older edits.
        for (s64 i = 0; i < s->documents.count; i++) lsp_forget_edits(s, &s->documents[i]);
        if (changed) {
            lsp_answer_keys(s, p, lsp_program_answer(s, run->program), &keys);
            lsp_publish_files(s, keys);
            lsp_refresh_inlay_hints(s);
        }
        array_free(&keys);
    }
    if (s->setup.checked) s->setup.checked(s->setup.checked_data, run);
    lsp_run_free(run);
}

// Starts the check of `program`'s `generation`: a run made of what the
// child needs, the open documents' texts as they are now, and a worker
// thread that runs it. When the stop or the thread can't be made, the
// check ends here, not started.
static void lsp_start_check(Lsp_Server *s, s64 program, s64 generation) {
    Check_Run *run = (Check_Run *)heap_realloc(nullptr, sizeof(Check_Run));
    *run = {};
    run->server = s;
    run->program = program;
    run->generation = generation;
    const Lsp_Program *p = lsp_find_program(s, program);
    // A program that goes is forgotten at once, so one that starts is
    // there.
    RIG_ASSERT(p != nullptr);
    run->main = string_copy(&run->own, p->main);
    run->mode = p->mode;
    for (s64 i = 0; i < s->setup.checker.count; i++) array_add(&run->argv, string_copy(&run->own, s->setup.checker[i]));
    run->directory = string_copy(&run->own, lsp_check_directory(s, p->main));
    run->input = string_copy(&run->own, check_input(s, p));
    // The marks of the texts the input holds (lsp.h's Checks).
    for (s64 i = 0; i < s->documents.count; i++) {
        const Lsp_Document *d = &s->documents[i];
        if (d->path.count == 0) continue;
        String text = {d->text.data, d->text.count};
        array_add(&run->marks, Lsp_Text_Mark{d->serial, d->edits_from + d->edits.count, hash_string(text)});
    }
    run->milliseconds = s->settings.check_timeout;
    run->runs_compile_time_code = s->settings.run_compile_time_code;
    run->stop = lsp_stop_make();
    if (run->stop) {
        array_add(&s->runs, run);
        if (lsp_thread_start(lsp_check_thread, run)) return;
    }
    run->outcome = CHECK_NOT_STARTED;
    run->end = CHILD_NOT_STARTED;
    run->why = string_printf(&run->own, "can't start its %s: " STR_FMT, run->stop ? "thread" : "stop",
                             STR_ARG(os_error_message(&s->scratch)));
    lsp_checked(s, run);
}

// Starts and stops the checks the scheduler says to, at `now`. When a
// check is due and an open document was edited since the scan read the
// open texts, they're scanned again first, and the programs worked out
// again: what an edit loads and imports decides what's checked.
static void lsp_run_checks(Lsp_Server *s, s64 now) {
    s->now = now;
    s64 wake = checks_next_wake(&s->checks);
    if (s->texts_changed && wake >= 0 && wake <= now) {
        s->texts_changed = false;
        lsp_rescan_open_documents(s);
        lsp_update_programs(s);
    }
    checks_poll(&s->checks, now);
    // A start that fails ends its check here, which adds no action.
    for (s64 i = 0; i < s->checks.actions.count; i++) {
        Check_Action action = s->checks.actions[i];
        if (action.kind == CHECK_START) {
            lsp_start_check(s, action.program, action.generation);
            continue;
        }
        // A stop of a check whose run has ended already does nothing.
        for (s64 k = 0; k < s->runs.count; k++) {
            Check_Run *run = s->runs[k];
            if (run->program == action.program && run->generation == action.generation) lsp_stop(run->stop);
        }
    }
    s->checks.actions.count = 0;
    arena_reset(&s->scratch);
}

// ---------------------------------------------------------------------------
// Questions about the code, completion, signature help and inlay hints (the
// three paragraphs before the header's last)

// Answers the request `id` with null: nothing to say of that place.
static void lsp_send_null(Lsp_Server *s, const Json *id) {
    Json_Writer w = {};
    lsp_begin_answer(&w, id);
    json_write_key(&w, str("result"));
    json_write_null(&w);
    json_end_object(&w);
    lsp_send_writer(s, &w);
}

// Answers the request `id` with the Location *l, or null when l is.
static void lsp_send_location(Lsp_Server *s, const Json *id, const Lsp_Location *l) {
    if (!l) {
        lsp_send_null(s, id);
        return;
    }
    Json_Writer w = {};
    lsp_begin_answer(&w, id);
    json_write_key(&w, str("result"));
    lsp_write_location(&w, l);
    json_end_object(&w);
    lsp_send_writer(s, &w);
}

// The place a request asks about: its file's path, key (os_fold_case) and
// URI as the request gives it; the file's text now, the open document's or
// the disk's (`from_disk`, as lsp_position has it); and the request's
// position as a byte offset into that text, or, for a request about a
// range, its start's, and its end's in `end`.
struct Lsp_Place {
    String path, key, uri, text;
    bool from_disk;
    s64 offset;
    s64 end;  // a range's end (lsp_request_range); else `offset`
};

// A Position of the protocol, `j`, in *out: false when it hasn't a line and
// a character that are whole numbers.
static bool lsp_json_position(const Json *j, Lsp_Position *out) {
    return json_s64(json_get(j, "line"), &out->line) && json_s64(json_get(j, "character"), &out->character);
}

// The text of the file of out->uri, in *out (lsp_request_place's and
// lsp_request_range's): false, the request answered null, when there is
// none.
static bool lsp_request_text(Lsp_Server *s, const Json *id, Lsp_Lookups *l, Lsp_Place *out) {
    bool found = lsp_path_from_uri(&s->scratch, out->uri, &out->path);
    if (found) {
        out->key = os_fold_case(&s->scratch, out->path);
        s64 d = lsp_document_of_key(s, out->key);
        if (d >= 0) {
            out->text = String{s->documents[d].text.data, s->documents[d].text.count};
        } else {
            u64 hash = 0;
            out->from_disk = true;
            found = lsp_disk_text(s, l, out->key, out->path, &s->scratch, &out->text, &hash);
        }
    }
    if (!found) lsp_send_null(s, id);
    return found;
}

// The place of a request whose params are a TextDocumentPositionParams,
// `method`'s, in *out. The text is that of the open document of the file
// (found by its key, as lsp_answer_file_map finds it, whatever spelling of
// its URI the request has), else the disk's, read once for the request
// (`l`). False once it has answered the request itself: an error when the
// params have no textDocument's uri or no position of whole numbers,
//
//   METHOD's params need a textDocument with a uri and a position
//
// and null for a URI that names no file (untitled:) or a file that is
// neither open nor readable, which no program can say anything of.
static bool lsp_request_place(Lsp_Server *s, String method, const Json *id, const Json *params, Lsp_Lookups *l,
                              Lsp_Place *out) {
    *out = {};
    Lsp_Position position = {};
    if (!json_string(json_get(json_get(params, "textDocument"), "uri"), &out->uri) ||
        !lsp_json_position(json_get(params, "position"), &position)) {
        lsp_send_error(s, id, LSP_INVALID_PARAMS,
                       string_printf(&s->scratch, STR_FMT "'s params need a textDocument with a uri and a position",
                                     STR_ARG(method)));
        return false;
    }
    if (!lsp_request_text(s, id, l, out)) return false;
    out->offset = lsp_offset(out->text, position, s->encoding, out->from_disk);
    out->end = out->offset;
    return true;
}

// lsp_request_place for a request about a range of a document (params with
// a textDocument and a `range`), its start's offset in out->offset and its
// end's in out->end. Its error, for params with no textDocument's uri or no
// range of two such positions:
//
//   METHOD's params need a textDocument with a uri and a range
static bool lsp_request_range(Lsp_Server *s, String method, const Json *id, const Json *params, Lsp_Lookups *l,
                              Lsp_Place *out) {
    *out = {};
    const Json *range = json_get(params, "range");
    Lsp_Position start = {}, end = {};
    if (!json_string(json_get(json_get(params, "textDocument"), "uri"), &out->uri) ||
        !lsp_json_position(json_get(range, "start"), &start) || !lsp_json_position(json_get(range, "end"), &end)) {
        lsp_send_error(s, id, LSP_INVALID_PARAMS,
                       string_printf(&s->scratch, STR_FMT "'s params need a textDocument with a uri and a range",
                                     STR_ARG(method)));
        return false;
    }
    if (!lsp_request_text(s, id, l, out)) return false;
    out->offset = lsp_offset(out->text, start, s->encoding, out->from_disk);
    out->end = lsp_offset(out->text, end, s->encoding, out->from_disk);
    return true;
}

// What lsp_still_there asks of a range of an index's text (lsp_navigation.h
// says why): no edit since inside it, its ends mapped (lsp_edits_map), and
// then, by what the range is, its bytes now.
enum Lsp_Still {
    LSP_STILL_NAME,       // a name: no name byte just before or after it now (lsp_whole_name)
    LSP_STILL_STRING,     // a #load's or #import's string: a '"' at each end now
    LSP_STILL_UNTOUCHED,  // an expression: nothing more
    LSP_STILL_MAPS,       // a declaration's whole range: only that its ends map, an edit inside it kept
};

// The range [*start, *end) of an index's text of a file, made the range it
// is in the file's text now (`map`), when it is still there as `still`
// asks; and, whatever it is, within that text, since an index's offset may
// lie past its file's end. False, with *start and *end unchanged, when it
// isn't.
static bool lsp_still_there(const Lsp_File_Map *map, Lsp_Still still, s64 *start, s64 *end) {
    if (still != LSP_STILL_MAPS && !lsp_edits_untouched(map->edits, map->count, *start, *end)) return false;
    s64 from = *start, to = *end;
    if (!lsp_edits_map(map->edits, map->count, &from, &to)) return false;
    if (from < 0 || from > to || to > map->text.count) return false;
    if (still == LSP_STILL_NAME && !lsp_whole_name(map->text, from, to)) return false;
    // A range no edit has touched holds the bytes the check read, so a
    // string's quotes are there whenever the index is right. The check
    // stays for one that isn't: the index comes from rig lsp-check, which
    // may be another build of rig (lsp_index.h), and a string whose range
    // isn't its quotes would send the editor to a file from elsewhere.
    if (still == LSP_STILL_STRING && (to - from < 2 || map->text.data[from] != '"' || map->text.data[to - 1] != '"')) {
        return false;
    }
    *start = from;
    *end = to;
    return true;
}

// What a hit of lsp_index_at's kind must be to be still there.
static Lsp_Still lsp_hit_still(Lsp_Hit_Kind kind) {
    switch (kind) {
    case LSP_HIT_REFERENCE:
    case LSP_HIT_DECLARATION: return LSP_STILL_NAME;
    case LSP_HIT_STRING: return LSP_STILL_STRING;
    case LSP_HIT_NONE:
    case LSP_HIT_TYPE: break;
    }
    return LSP_STILL_UNTOUCHED;
}

// What a program's index has at a request's place: the program's answer,
// the file's index in it, the file's map (a copy, good until the server
// handles its next message: Lsp_File_Map), the place's offset in the text
// the index read, and what is there, which is still there in the text now
// at [start, end).
struct Lsp_Found_Place {
    const Program_Answer *answer;
    s32 file;
    Lsp_File_Map map;
    s64 offset;
    Lsp_Hit hit;
    s64 start, end;
};

// The programs that may answer a request's place, one at a time
// (lsp_find_next), from lsp_finder_begin until lsp_finder_end.
struct Lsp_Finder {
    Array<s64> ids;  // the place's file's programs, lsp_programs_of's
    s64 next;        // the next of them to look at
    // What programs that didn't check the place had there, in their order,
    // given once no other program has anything (lsp_find_next).
    Array<Lsp_Found_Place> deferred;
    s64 next_deferred;
};

static void lsp_finder_begin(Lsp_Server *s, const Lsp_Place *place, Lsp_Finder *f) {
    *f = {};
    lsp_programs_of(s, place->path, &f->ids);
}

static void lsp_finder_end(Lsp_Finder *f) {
    array_free(&f->ids);
    array_free(&f->deferred);
}

// What program ids[i]'s answer has at the place, in *out: its index lists
// the file, holds its text now (lsp_lookup_map: a stale one has nothing),
// maps the place back to that index's text (one in text typed since has
// nothing; with `touching`, a cursor just past a name is mapped as its end
// too), has something there (lsp_index_at, `touching` its), and that
// something is still there now (lsp_still_there).
static bool lsp_find_in(Lsp_Server *s, Lsp_Lookups *l, const Lsp_Place *place, bool touching, s64 program,
                        Lsp_Found_Place *out) {
    const Program_Answer *answer = lsp_program_answer(s, program);
    if (!answer || !answer->index) return false;
    s32 file = lsp_index_file(answer->index, place->key);
    const Lsp_File_Map *map = file >= 0 ? lsp_lookup_map(s, l, answer, file) : nullptr;
    if (!map) return false;
    s64 offset = place->offset, same = place->offset;
    Lsp_Hit hit = {LSP_HIT_NONE, -1, -1, 0, 0};
    if (lsp_edits_unmap(map->edits, map->count, &offset, &same)) {
        hit = lsp_index_at(answer->index, file, offset, touching);
    }
    // A cursor just past a name is the name's end, which text typed at
    // it, or bytes deleted just after it, leave where it is; mapped back
    // as an empty range, it would fall in the typed text or move past
    // the deleted bytes, onto what is there: with greet(x) made greet),
    // onto x's name, which is gone. So, with no name or string there, or
    // one that is no longer there, it is mapped back as an end too, for
    // a name that ends there.
    bool named = hit.kind == LSP_HIT_REFERENCE || hit.kind == LSP_HIT_DECLARATION || hit.kind == LSP_HIT_STRING;
    s64 start = hit.start, end = hit.end;
    bool there = hit.kind != LSP_HIT_NONE && lsp_still_there(map, lsp_hit_still(hit.kind), &start, &end);
    s64 at_end = place->offset;
    if (touching && (!named || !there) && lsp_edits_unmap_end(map->edits, map->count, &at_end)) {
        Lsp_Hit name = lsp_index_at(answer->index, file, at_end, true);
        if ((name.kind == LSP_HIT_REFERENCE || name.kind == LSP_HIT_DECLARATION) && name.end == at_end) {
            hit = name;
            offset = at_end;
            start = name.start;
            end = name.end;
            there = lsp_still_there(map, LSP_STILL_NAME, &start, &end);
        }
    }
    if (!there) return false;
    *out = {answer, file, *map, offset, hit, start, end};
    return true;
}

// The next program's answer of what is at the place (lsp_find_in), in
// *out: first each of the file's programs, in lsp_programs_of's order,
// that has something there and checked it; then, once none is left, each
// that has something there in an #if branch it didn't take
// (lsp_unchecked_at), which declares the branch's names but knows nothing
// of what they mean, in the same order. So a file two programs read
// differently, an #if's branch one of them takes and the other doesn't,
// or one checked since an edit and the other not, answers from the one
// that knows. A request takes the first whose answer it can give whole
// (its target still there, lsp_declaration_location), and asks for the
// next when it can't. False when none is left, before any check has
// answered too: a question never waits for a check.
static bool lsp_find_next(Lsp_Server *s, Lsp_Lookups *l, const Lsp_Place *place, bool touching, Lsp_Finder *f,
                          Lsp_Found_Place *out) {
    while (f->next < f->ids.count) {
        Lsp_Found_Place found = {};
        if (!lsp_find_in(s, l, place, touching, f->ids[f->next++], &found)) continue;
        if (lsp_unchecked_at(found.answer->index, found.file, found.hit.start)) {
            array_add(&f->deferred, found);
            continue;
        }
        *out = found;
        return true;
    }
    if (f->next_deferred >= f->deferred.count) return false;
    *out = f->deferred[f->next_deferred++];
    return true;
}

// The file whose key is `key` and path `path`, as this request answers
// with places in it, its text now being `map`'s (every map of one file in
// one request has the same text: the open document's, or the disk's as
// the request read it, which the text's bytes' address tells too): found
// in `l`, or added to it with its URI and its lines. Good until the next
// lookup, as l->texts moves when it grows.
static const Lsp_Text_Now *lsp_text_now(Lsp_Server *s, Lsp_Lookups *l, String key, String path,
                                        const Lsp_File_Map *map) {
    for (s64 i = 0; i < l->texts.count; i++) {
        if (string_eq(l->texts[i].key, key) && l->texts[i].data == map->text.data) return &l->texts[i];
    }
    Lsp_Text_Now t = {};
    t.key = key;
    t.data = map->text.data;
    s64 version = 0;
    t.known = lsp_uri_of(s, key, path, &t.uri, &version);
    lsp_lines_make(&t.lines, map->text, map->from_disk);
    array_add(&l->texts, t);
    return &l->texts[l->texts.count - 1];
}

// [start, end) of file `file` of the answer's index, still there now as
// `still` asks (lsp_still_there), as a place to answer with, in *out: its
// file's key, the URI the file is known by (lsp_uri_of: the open
// document's, else the one its diagnostics went under, else its path's)
// and the editor's positions in its text now. False when it isn't still
// there, its file's text is stale, or it has no URI.
static bool lsp_location_now(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer, s32 file, s64 start,
                             s64 end, Lsp_Still still, Lsp_Location *out) {
    const Lsp_File_Map *map = lsp_lookup_map(s, l, answer, file);
    if (!map || !lsp_still_there(map, still, &start, &end)) return false;
    const Lsp_Index_File *f = &answer->index->files[file];
    const Lsp_Text_Now *now = lsp_text_now(s, l, f->key, f->path, map);
    if (!now->known) return false;
    out->uri = now->uri;
    out->key = f->key;
    out->start = lsp_lines_position(&now->lines, map->text, start, s->encoding);
    out->end = lsp_lines_position(&now->lines, map->text, end, s->encoding);
    return true;
}

// Declaration `d` of the answer's index's name, as a place to answer with
// (lsp_location_now).
static bool lsp_declaration_location(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer, s32 d,
                                     Lsp_Location *out) {
    const Lsp_Index_Declaration *decl = &answer->index->declarations[d];
    return lsp_location_now(s, l, answer, decl->file, decl->at, decl->at + decl->name.count, LSP_STILL_NAME, out);
}

// The start, (0,0), of file `file` of the answer's index, a #load's or an
// #import's target, as a place to answer with: when its text now is the
// one the index read, as lsp_location_now asks, and whatever edits it has
// had since, since nothing comes before a file's start.
static bool lsp_file_location(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer, s32 file,
                              Lsp_Location *out) {
    const Lsp_Index_File *f = &answer->index->files[file];
    s64 version = 0;
    if (!lsp_lookup_map(s, l, answer, file) || !lsp_uri_of(s, f->key, f->path, &out->uri, &version)) return false;
    out->key = f->key;
    out->start = out->end = Lsp_Position{0, 0};
    return true;
}

// The comment of declaration `d` of the answer's index, as text, read in
// its file's text now by the check's own rule (names_comment): the run of
// // lines right above the line the declaration starts, its start mapped
// to the text now. So the comment is what the next check will say it is:
// a word typed in it is in it, a line of code typed among its lines, a
// line's // taken away, or a blank line typed below it, ends it there, and
// a comment typed above a declaration that had none is its comment. None
// when the declaration doesn't start its line, its file's text is stale,
// or an edit cut into its start.
static String lsp_comment_now(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer, s32 d) {
    const Lsp_Index_Declaration *decl = &answer->index->declarations[d];
    const Lsp_File_Map *map = lsp_lookup_map(s, l, answer, decl->file);
    s64 start = decl->start, end = decl->start;
    if (!map || !lsp_edits_map(map->edits, map->count, &start, &end) || start > map->text.count) return {};
    s64 line = 0, col = 0;
    rig_place(map->text, start, &line, &col);
    return names_comment(&s->scratch, map->text, Position{0, (s32)line, (s32)col});
}

// textDocument/hover (design, section 5): on a name, a reference or a
// declaration's own, its declaration's display text, then its comment; on
// an expression the index has a type for (a call, a member), away from its
// names, that type alone. Its range is the name's or the expression's, in
// the text now. Markdown, the code in a ```rig block, when the client
// takes it; else plain text (lsp_hover_value). Null on a string, and where
// nothing is: a keyword, a built-in name or white space outside every
// typed expression. The place is the character under the mouse, so a
// name that ends there isn't hovered (lsp_index_at's `touching`): on a
// call's '(' the call's type shows. A name in a generic's body that
// depends on its parameters shows its first instance's declaration, which
// the index links it to. A name is hovered from the first program
// (lsp_find_next) whose declaration of it is still there, in its file's
// text now, where its comment is read; when none's is, from the first that
// has the name, with its display alone: that display is of a declaration
// an edit has changed since, so the comment above it now may not be its.
static void lsp_hover(Lsp_Server *s, const Json *id, const Json *params) {
    Lsp_Lookups l = {};
    Lsp_Place place = {};
    Lsp_Found_Place found = {};
    if (lsp_request_place(s, str("textDocument/hover"), id, params, &l, &place)) {
        Lsp_Finder f = {};
        lsp_finder_begin(s, &place, &f);
        bool any = false, there = false;
        Lsp_Found_Place next = {};
        while (lsp_find_next(s, &l, &place, false, &f, &next)) {
            if (next.hit.kind == LSP_HIT_STRING) continue;
            if (!any) found = next;
            any = true;
            Lsp_Location at = {};
            if (next.hit.kind == LSP_HIT_TYPE ||
                lsp_declaration_location(s, &l, next.answer, next.hit.declaration, &at)) {
                found = next;
                there = true;
                break;
            }
        }
        lsp_finder_end(&f);
        if (!any) {
            lsp_send_null(s, id);
        } else {
            const Lsp_Index *x = found.answer->index;
            String code = {}, comment = {};
            if (found.hit.kind == LSP_HIT_TYPE) {
                code = x->types[found.hit.entry].type;
            } else {
                code = x->declarations[found.hit.declaration].display;
                if (there) comment = lsp_comment_now(s, &l, found.answer, found.hit.declaration);
            }
            String value = lsp_hover_value(&s->scratch, code, comment, s->hover_markdown);
            Lsp_Position start = lsp_position(found.map.text, found.start, s->encoding, found.map.from_disk);
            Lsp_Position end = lsp_position(found.map.text, found.end, s->encoding, found.map.from_disk);
            Json_Writer w = {};
            lsp_begin_answer(&w, id);
            json_write_key(&w, str("result"));
            lsp_write_hover(&w, value, s->hover_markdown, start, end);
            json_end_object(&w);
            lsp_send_writer(s, &w);
        }
    }
    lsp_lookups_free(&l);
}

// textDocument/definition (design, section 5): one Location or null. From
// a name, a reference or a declaration's own, to its declaration's name (at
// a definition that is where it is, an editor offers its references); from
// a module's, a named import's, to its module's module.rig, the file the
// string in its declaration names, at its start, or to the declaration
// when it holds no string; from a #load's or an #import's string to the
// file it names, at its start. An expression goes nowhere: its type's
// declaration is type definition's. The place is a cursor's, so a name
// that ends there is it (lsp_index_at's `touching`). From the first
// program (lsp_find_next) whose target is still there: one whose index read
// another text of the target's file, or whose declaration an edit has cut
// into since, gives way to the next.
static void lsp_definition(Lsp_Server *s, const Json *id, const Json *params) {
    Lsp_Lookups l = {};
    Lsp_Place place = {};
    Lsp_Found_Place found = {};
    if (lsp_request_place(s, str("textDocument/definition"), id, params, &l, &place)) {
        Lsp_Location to = {};
        bool there = false, target_known = true;
        Lsp_Finder f = {};
        lsp_finder_begin(s, &place, &f);
        while (!there && target_known && lsp_find_next(s, &l, &place, true, &f, &found)) {
            const Lsp_Index *x = found.answer->index;
            s32 target = -1;
            switch (found.hit.kind) {
            case LSP_HIT_STRING:
                there = lsp_file_location(s, &l, found.answer, x->strings[found.hit.entry].target, &to);
                break;
            case LSP_HIT_REFERENCE:
            case LSP_HIT_DECLARATION:
                target = lsp_module_target(x, found.hit.declaration);
                there = target >= 0 ? lsp_file_location(s, &l, found.answer, target, &to)
                                    : lsp_declaration_location(s, &l, found.answer, found.hit.declaration, &to);
                break;
            case LSP_HIT_NONE:
            case LSP_HIT_TYPE: target_known = false; break;  // an expression goes nowhere, in any program
            }
        }
        lsp_finder_end(&f);
        lsp_send_location(s, id, there ? &to : nullptr);
    }
    lsp_lookups_free(&l);
}

// textDocument/typeDefinition (design, section 5): one Location or null.
// From a name to its declaration's type definition (lsp_type_definition: a
// struct, union or enum is its own, an enum member's is its enum, a
// variable's or a field's is its type's struct, union or enum); from an
// expression to its type's struct, union or enum. A procedure, a module, a
// string, and a type with no declaration (float32) go nowhere. The place
// is a cursor's, as definition's, and the program that answers the first
// whose target is still there, as for definition.
static void lsp_type_definition_request(Lsp_Server *s, const Json *id, const Json *params) {
    Lsp_Lookups l = {};
    Lsp_Place place = {};
    Lsp_Found_Place found = {};
    if (lsp_request_place(s, str("textDocument/typeDefinition"), id, params, &l, &place)) {
        Lsp_Location to = {};
        bool there = false;
        s32 type = 0;
        Lsp_Finder f = {};
        lsp_finder_begin(s, &place, &f);
        while (!there && type >= 0 && lsp_find_next(s, &l, &place, true, &f, &found)) {
            type = -1;
            switch (found.hit.kind) {
            case LSP_HIT_REFERENCE:
            case LSP_HIT_DECLARATION: type = lsp_type_definition(found.answer->index, found.hit.declaration); break;
            case LSP_HIT_TYPE: type = found.hit.declaration; break;
            case LSP_HIT_NONE:
            case LSP_HIT_STRING: break;
            }
            there = type >= 0 && lsp_declaration_location(s, &l, found.answer, type, &to);
        }
        lsp_finder_end(&f);
        lsp_send_location(s, id, there ? &to : nullptr);
    }
    lsp_lookups_free(&l);
}

// A declaration as every program knows it (design, section 3): its file's
// key and path, its name, and its name's offset in the file's text now.
// Each index has its own ids, and its own text of the file, which edits
// since its check may have moved the name in; the place now is the same
// for all of them.
struct Lsp_Declaration_Now {
    String key, path, name;
    s64 at;
};

// Declaration `declaration` of the answer's index as every program knows
// it, in *out: false when its file's text is stale for that index, or its
// name is no longer there (lsp_still_there), so that no program can be
// asked for it.
static bool lsp_declaration_now(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer, s32 declaration,
                                Lsp_Declaration_Now *out) {
    const Lsp_Index_Declaration *decl = &answer->index->declarations[declaration];
    const Lsp_File_Map *map = lsp_lookup_map(s, l, answer, decl->file);
    s64 start = decl->at, end = decl->at + decl->name.count;
    if (!map || !lsp_still_there(map, LSP_STILL_NAME, &start, &end)) return false;
    const Lsp_Index_File *f = &answer->index->files[decl->file];
    *out = {f->key, f->path, decl->name, start};
    return true;
}

// The id in the answer's index of the declaration `now` is, and its file's
// index in *file; -1 when the index doesn't list the file, holds another
// text of it than the one now maps from (stale), or has no declaration of
// that name whose name, mapped forward, is there now. The place is mapped
// back to the index's text and the declaration found there
// (lsp_declaration_named), then mapped forward again: an edit since inside
// the name, or a name byte typed on to it, and it isn't the same one.
static s32 lsp_declaration_in(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer,
                              const Lsp_Declaration_Now *now, s32 *file) {
    *file = lsp_index_file(answer->index, now->key);
    if (*file < 0) return -1;
    const Lsp_File_Map *map = lsp_lookup_map(s, l, answer, *file);
    s64 start = now->at, end = now->at + now->name.count;
    if (!map || !lsp_edits_unmap(map->edits, map->count, &start, &end)) return -1;
    s32 d = lsp_declaration_named(answer->index, *file, start);
    if (d < 0 || !string_eq(answer->index->declarations[d].name, now->name)) return -1;
    // lsp_still_there holds only for a name no edit has touched, which,
    // mapped back and forward again, comes back to where it was: so
    // `start != now->at` never holds with it. It stays as the guard of
    // what this returns, the declaration at `now`'s own place.
    if (!lsp_still_there(map, LSP_STILL_NAME, &start, &end) || start != now->at) return -1;
    return d;
}

// A reference to a declaration in one program's index: the answer, the
// reference's index in it and its flags (names.h's Name_Flags: 1,
// dependent, which rename tells apart), and its place now.
struct Lsp_Found_Reference {
    const Program_Answer *answer;
    s32 reference;
    s32 flags;
    Lsp_Location location;
};

// Adds to *out every reference to the declaration `now` in every program's
// index (design, section 4: references join every program's index), in
// the workspace's order, or in `programs`' (ids) when it isn't null: each
// answer that knows the declaration (lsp_declaration_in) gives its
// references to it, a dependent one too, each still there now
// (lsp_location_now), only those in the file whose key is `in_key` when
// that isn't empty. A program whose index is stale in the declaration's
// file gives none: it can't say which of its names is that declaration
// until its next check. Two programs that read the same file give its
// references twice: the caller joins them.
static void lsp_references_everywhere(Lsp_Server *s, Lsp_Lookups *l, const Lsp_Declaration_Now *now,
                                      const Array<s64> *programs, String in_key, Array<Lsp_Found_Reference> *out) {
    s64 count = programs ? programs->count : s->workspace.programs.count;
    for (s64 i = 0; i < count; i++) {
        s64 program = programs ? programs->data[i] : s->workspace.programs[i].id;
        const Program_Answer *answer = lsp_program_answer(s, program);
        if (!answer || !answer->index) continue;
        s32 file = -1;
        s32 d = lsp_declaration_in(s, l, answer, now, &file);
        if (d < 0) continue;
        const Lsp_Index *x = answer->index;
        s32 in = in_key.count > 0 ? lsp_index_file(x, in_key) : -1;
        if (in_key.count > 0 && in < 0) continue;
        for (s32 k = 0; k < (s32)x->references.count; k++) {
            const Lsp_Index_Reference *r = &x->references[k];
            if (r->declaration != d || (in_key.count > 0 && r->file != in)) continue;
            Lsp_Found_Reference found = {answer, k, r->flags, {}};
            if (lsp_location_now(s, l, answer, r->file, r->at, r->at + r->length, LSP_STILL_NAME, &found.location)) {
                array_add(out, found);
            }
        }
    }
}

// Answers the request `id` with the places ls, joined (lsp_locations_join:
// sorted, each once), as an array of Locations, or as DocumentHighlights.
static void lsp_send_locations(Lsp_Server *s, const Json *id, Array<Lsp_Location> *ls, bool highlights) {
    lsp_locations_join(ls);
    Json_Writer w = {};
    lsp_begin_answer(&w, id);
    json_write_key(&w, str("result"));
    if (highlights) {
        lsp_write_highlights(&w, *ls);
    } else {
        json_begin_array(&w);
        for (s64 i = 0; i < ls->count; i++) lsp_write_location(&w, &(*ls)[i]);
        json_end_array(&w);
    }
    json_end_object(&w);
    lsp_send_writer(s, &w);
}

// textDocument/references (design, section 5): from a name, a reference or
// a declaration's own, every reference to its declaration, in every
// program that reads the declaration's file (lsp_references_everywhere),
// and the declaration's name too with context.includeDeclaration, each
// place once, sorted by file and place. The declaration is the one the
// first program (lsp_find_next) whose declaration of the name is still
// there links the name to, known to the others by its place now. [] when
// every place is stale; null off a name (a string, an expression) or when
// no program's declaration's own name is still there. The place is a
// cursor's, as definition's. A name in a generic's body that depends on
// its parameters is found only from its first instance's declaration,
// which the index links it to.
static void lsp_references(Lsp_Server *s, const Json *id, const Json *params) {
    Lsp_Lookups l = {};
    Lsp_Place place = {};
    Lsp_Found_Place found = {};
    if (lsp_request_place(s, str("textDocument/references"), id, params, &l, &place)) {
        Lsp_Declaration_Now now = {};
        bool named = true, known = false;
        Lsp_Finder f = {};
        lsp_finder_begin(s, &place, &f);
        while (named && !known && lsp_find_next(s, &l, &place, true, &f, &found)) {
            named = found.hit.kind == LSP_HIT_REFERENCE || found.hit.kind == LSP_HIT_DECLARATION;
            known = named && lsp_declaration_now(s, &l, found.answer, found.hit.declaration, &now);
        }
        lsp_finder_end(&f);
        if (!known) {
            lsp_send_null(s, id);
        } else {
            Array<Lsp_Found_Reference> references = {};
            lsp_references_everywhere(s, &l, &now, nullptr, {}, &references);
            Array<Lsp_Location> ls = {};
            for (s64 i = 0; i < references.count; i++) array_add(&ls, references[i].location);
            bool declaration = false;
            json_bool(json_get(json_get(params, "context"), "includeDeclaration"), &declaration);
            Lsp_Location at = {};
            if (declaration && lsp_declaration_location(s, &l, found.answer, found.hit.declaration, &at)) {
                array_add(&ls, at);
            }
            lsp_send_locations(s, id, &ls, false);
            array_free(&ls);
            array_free(&references);
        }
    }
    lsp_lookups_free(&l);
}

// textDocument/documentHighlight (design, section 5): from a name, a
// reference or a declaration's own, its declaration's name when it is in
// this file and every reference to it in this file, each still there now,
// in order. The declaration is the one references would find
// (lsp_find_next, lsp_declaration_now), and the references in this file
// those of every program of the file (lsp_references_everywhere), joined:
// a branch of an #if one program takes and another doesn't is in the one
// that does. When no program's declaration's name is still there (its
// file changed since), from the first program that answers alone, its own
// references in this file. Null off a name. The place is a cursor's, as
// definition's.
static void lsp_document_highlight(Lsp_Server *s, const Json *id, const Json *params) {
    Lsp_Lookups l = {};
    Lsp_Place place = {};
    Lsp_Found_Place found = {}, first = {};
    if (lsp_request_place(s, str("textDocument/documentHighlight"), id, params, &l, &place)) {
        Lsp_Declaration_Now now = {};
        bool named = true, known = false, any = false;
        Lsp_Finder f = {};
        lsp_finder_begin(s, &place, &f);
        while (named && !known && lsp_find_next(s, &l, &place, true, &f, &found)) {
            named = found.hit.kind == LSP_HIT_REFERENCE || found.hit.kind == LSP_HIT_DECLARATION;
            if (named && !any) first = found;
            any = any || named;
            known = named && lsp_declaration_now(s, &l, found.answer, found.hit.declaration, &now);
        }
        if (!any) {
            lsp_send_null(s, id);
        } else {
            const Lsp_Found_Place *from = known ? &found : &first;
            const Lsp_Index *x = from->answer->index;
            s32 d = from->hit.declaration;
            Array<Lsp_Location> ls = {};
            Lsp_Location at = {};
            if (x->declarations[d].file == from->file && lsp_declaration_location(s, &l, from->answer, d, &at)) {
                array_add(&ls, at);
            }
            if (known) {
                Array<Lsp_Found_Reference> references = {};
                lsp_references_everywhere(s, &l, &now, &f.ids, place.key, &references);
                for (s64 i = 0; i < references.count; i++) array_add(&ls, references[i].location);
                array_free(&references);
            } else {
                for (s64 k = 0; k < x->references.count; k++) {
                    const Lsp_Index_Reference *r = &x->references[k];
                    if (r->declaration != d || r->file != from->file) continue;
                    if (lsp_location_now(s, &l, from->answer, r->file, r->at, r->at + r->length, LSP_STILL_NAME,
                                         &at)) {
                        array_add(&ls, at);
                    }
                }
            }
            lsp_send_locations(s, id, &ls, true);
            array_free(&ls);
        }
        lsp_finder_end(&f);
    }
    lsp_lookups_free(&l);
}

// Declaration `d` of the answer's index as a symbol, a child of symbol
// `parent` (-1 for none), in *out: its name and its whole range in its
// file's text now, under the URI the file is known by (lsp_location_now).
// The name must be still there, as a name (lsp_still_there); the whole
// range need only map, so that a procedure edited inside stays, its range
// grown. False when either isn't so, or its file's text is stale.
static bool lsp_symbol_now(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer, s32 d, s32 parent,
                           Lsp_Symbol *out) {
    const Lsp_Index_Declaration *decl = &answer->index->declarations[d];
    Lsp_Location name = {}, whole = {};
    if (!lsp_location_now(s, l, answer, decl->file, decl->at, decl->at + decl->name.count, LSP_STILL_NAME, &name) ||
        !lsp_location_now(s, l, answer, decl->file, decl->start, decl->end, LSP_STILL_MAPS, &whole)) {
        return false;
    }
    *out = {decl->name, lsp_symbol_kind(decl->kind), name.uri, whole.start, whole.end, name.start, name.end, parent};
    return true;
}

// A declaration of an index by its name's offset, for a file's symbols in
// their order: an index's declarations come in its walk's.
struct Lsp_Declaration_At {
    s64 at;
    s32 declaration;
};

static int lsp_compare_declarations_at(const void *a, const void *b) {
    s64 x = ((const Lsp_Declaration_At *)a)->at, y = ((const Lsp_Declaration_At *)b)->at;
    return x < y ? -1 : x > y ? 1 : 0;
}

// textDocument/documentSymbol (design, section 5): the file's top-level
// declarations (those with a visibility), by their names' places, each
// with its members as its children, in the index's order: a struct's or a
// union's fields (an anonymous member's in its place) and an enum's
// members. A procedure has none: only the top level declares one, and
// locals are no symbols. They come from the first of the file's programs
// (lsp_programs_of) whose index lists the file and holds its text now (a
// stale one goes on to the next), each still there (lsp_symbol_now), a
// declaration that isn't taking its children with it. As DocumentSymbols,
// a tree, when the client takes one, else as SymbolInformations, which it
// nests by their whole ranges (lsp_write_document_symbols). Null for a URI
// that names no file, and when no program has the file's text now, before
// any check has answered too.
static void lsp_document_symbol(Lsp_Server *s, const Json *id, const Json *params) {
    String uri = {}, path = {};
    if (!json_string(json_get(json_get(params, "textDocument"), "uri"), &uri)) {
        lsp_send_error(s, id, LSP_INVALID_PARAMS,
                       str("textDocument/documentSymbol's params need a textDocument with a uri"));
        return;
    }
    if (!lsp_path_from_uri(&s->scratch, uri, &path)) {
        lsp_send_null(s, id);
        return;
    }
    String key = os_fold_case(&s->scratch, path);
    Lsp_Lookups l = {};
    Array<s64> ids = {};
    lsp_programs_of(s, path, &ids);
    const Program_Answer *answer = nullptr;
    s32 file = -1;
    for (s64 i = 0; i < ids.count && !answer; i++) {
        const Program_Answer *a = lsp_program_answer(s, ids[i]);
        if (!a || !a->index) continue;
        file = lsp_index_file(a->index, key);
        if (file >= 0 && lsp_lookup_map(s, &l, a, file)) answer = a;
    }
    array_free(&ids);
    if (!answer) {
        lsp_send_null(s, id);
    } else {
        const Lsp_Index *x = answer->index;
        Array<Lsp_Declaration_At> top = {};
        for (s32 d = 0; d < (s32)x->declarations.count; d++) {
            const Lsp_Index_Declaration *decl = &x->declarations[d];
            if (decl->file == file && decl->visibility != LSP_VISIBILITY_NONE) {
                array_add(&top, Lsp_Declaration_At{decl->at, d});
            }
        }
        if (top.count > 1) qsort(top.data, (size_t)top.count, sizeof(top[0]), lsp_compare_declarations_at);
        Array<Lsp_Symbol> symbols = {};
        for (s64 i = 0; i < top.count; i++) {
            Lsp_Symbol symbol = {};
            if (!lsp_symbol_now(s, &l, answer, top[i].declaration, -1, &symbol)) continue;
            s32 parent = (s32)symbols.count;
            array_add(&symbols, symbol);
            const Lsp_Slice<s32> members = x->declarations[top[i].declaration].members;
            for (s64 k = 0; k < members.count; k++) {
                if (lsp_symbol_now(s, &l, answer, members[k], parent, &symbol)) array_add(&symbols, symbol);
            }
        }
        Json_Writer w = {};
        lsp_begin_answer(&w, id);
        json_write_key(&w, str("result"));
        lsp_write_document_symbols(&w, symbols, s->hierarchical_symbols);
        json_end_object(&w);
        lsp_send_writer(s, &w);
        array_free(&symbols);
        array_free(&top);
    }
    lsp_lookups_free(&l);
}

// A symbol of the workspace's and its file's key, which they're sorted and
// told apart by.
struct Lsp_Workspace_Symbol {
    String key;
    Lsp_Symbol symbol;
};

// Two names with their ASCII letters folded to lower case (lsp_fold_byte,
// lsp_navigation.cpp's, which the unity build has before this file), byte
// by byte, a shorter one before a longer one it starts.
static int lsp_folded_order(String x, String y) {
    s64 n = x.count < y.count ? x.count : y.count;
    for (s64 i = 0; i < n; i++) {
        u8 a = lsp_fold_byte(x.data[i]), b = lsp_fold_byte(y.data[i]);
        if (a != b) return a < b ? -1 : 1;
    }
    return x.count < y.count ? -1 : x.count > y.count ? 1 : 0;
}

// By name, its case folded, then by file (lsp_key_order), then by the
// name's place: 0 for two that are the same declaration, at the same place
// of the same file's text now (whose bytes there are the name).
static int lsp_compare_workspace_symbols(const void *a, const void *b) {
    const Lsp_Workspace_Symbol *x = (const Lsp_Workspace_Symbol *)a, *y = (const Lsp_Workspace_Symbol *)b;
    int c = lsp_folded_order(x->symbol.name, y->symbol.name);
    if (!c) c = lsp_key_order(x->key, y->key);
    if (!c) c = lsp_compare_positions(x->symbol.name_start, y->symbol.name_start);
    return c;
}

// workspace/symbol (design, section 5): the project's top-level
// declarations whose names hold the query's bytes in order, ASCII letters
// in either case (lsp_matches; an empty query, every one). From every
// program's index, in its project files alone: Basic's and a library's
// declarations, read-only, are no part of the project to search. Each
// still there now, at its name (lsp_location_now), the place the editor
// lands on; each once, though every program that reads its file has it,
// known by its file and its name's place now, as references know a
// declaration; sorted by name, its case folded, then file, then place.
// [] when none is, before any check has answered too.
static void lsp_workspace_symbol(Lsp_Server *s, const Json *id, const Json *params) {
    String query = {};
    if (!json_string(json_get(params, "query"), &query)) {
        lsp_send_error(s, id, LSP_INVALID_PARAMS, str("workspace/symbol's params need a query"));
        return;
    }
    Lsp_Lookups l = {};
    Array<Lsp_Workspace_Symbol> found = {};
    for (s64 i = 0; i < s->workspace.programs.count; i++) {
        const Program_Answer *answer = lsp_program_answer(s, s->workspace.programs[i].id);
        if (!answer || !answer->index) continue;
        const Lsp_Index *x = answer->index;
        for (s32 d = 0; d < (s32)x->declarations.count; d++) {
            const Lsp_Index_Declaration *decl = &x->declarations[d];
            if (decl->visibility == LSP_VISIBILITY_NONE || !x->files[decl->file].project ||
                !lsp_matches(decl->name, query)) {
                continue;
            }
            Lsp_Location name = {};
            if (!lsp_location_now(s, &l, answer, decl->file, decl->at, decl->at + decl->name.count, LSP_STILL_NAME,
                                  &name)) {
                continue;
            }
            Lsp_Symbol symbol = {decl->name, lsp_symbol_kind(decl->kind), name.uri, name.start, name.end,
                                 name.start, name.end, -1};
            array_add(&found, Lsp_Workspace_Symbol{name.key, symbol});
        }
    }
    if (found.count > 1) {
        qsort(found.data, (size_t)found.count, sizeof(found[0]), lsp_compare_workspace_symbols);
    }
    Array<Lsp_Symbol> symbols = {};
    for (s64 i = 0; i < found.count; i++) {
        if (i > 0 && lsp_compare_workspace_symbols(&found[i - 1], &found[i]) == 0) continue;
        array_add(&symbols, found[i].symbol);
    }
    Json_Writer w = {};
    lsp_begin_answer(&w, id);
    json_write_key(&w, str("result"));
    lsp_write_workspace_symbols(&w, symbols);
    json_end_object(&w);
    lsp_send_writer(s, &w);
    array_free(&symbols);
    array_free(&found);
    lsp_lookups_free(&l);
}

// The program a completion reads names and types in
// (lsp_completion_answer): its answer, the place's file in its index, the
// file's map (a copy, good until the server handles its next message:
// Lsp_File_Map), and the place's offset in the text the index read, mapped
// back nearest.
struct Lsp_Completion_Place {
    const Program_Answer *answer;
    s32 file;
    Lsp_File_Map map;
    s64 offset;
};

// The program that answers a completion at `place`, in *out (design,
// section 4: completion is asked mid-word, so it reads the newest index's
// scopes at the place mapped back): the first of the file's programs
// (lsp_programs_of) whose answer's index lists the file and holds its text
// now (lsp_lookup_map), the place mapped back nearest
// (lsp_edits_unmap_near), so that one in text typed since stands where it
// was typed, in the scopes that held that place. One whose place is in an
// #if branch it didn't take (lsp_unchecked_at), whose scopes there it
// never checked, comes after every other, as lsp_find_next orders them.
// False when none does: before any check has answered, or with every index
// stale for the file.
static bool lsp_completion_answer(Lsp_Server *s, Lsp_Lookups *l, const Lsp_Place *place, Lsp_Completion_Place *out) {
    Array<s64> ids = {};
    lsp_programs_of(s, place->path, &ids);
    bool found = false, deferred = false;
    Lsp_Completion_Place later = {};
    for (s64 i = 0; i < ids.count && !found; i++) {
        const Program_Answer *answer = lsp_program_answer(s, ids[i]);
        if (!answer || !answer->index) continue;
        s32 file = lsp_index_file(answer->index, place->key);
        const Lsp_File_Map *map = file >= 0 ? lsp_lookup_map(s, l, answer, file) : nullptr;
        s64 offset = place->offset;
        if (!map || !lsp_edits_unmap_near(map->edits, map->count, &offset)) continue;
        Lsp_Completion_Place p = {answer, file, *map, offset};
        if (lsp_unchecked_at(answer->index, file, offset)) {
            if (!deferred) later = p;
            deferred = true;
            continue;
        }
        *out = p;
        found = true;
    }
    array_free(&ids);
    if (!found && deferred) {
        *out = later;
        found = true;
    }
    return found;
}

// A completion's items as they are gathered (lsp_completion): the word
// typed, which each item's label must match (lsp_matches), and its range in
// the text now, which each item replaces; the program that answers, null
// for none; and the URIs of the files of its index, by file, each worked
// out (lsp_uri_of) the first time an item of that file asks.
struct Lsp_Completion {
    Lsp_Server *s;
    Lsp_Lookups *l;
    const Lsp_Completion_Place *at;
    String word;
    s64 word_start;
    Lsp_Position from, to;
    Array<String> uris;
    Array<Lsp_Completion_Item> items;
};

// Adds an item, `label`, to c's: its kind, detail and sort text; with
// `declaration` (an id of the answering index, else -1), its data, the
// declaration's file's URI and its name's offset in that file's text now
// (lsp_declaration_now), which completionItem/resolve finds it by in
// whichever index answers then. A declaration whose name isn't still there
// now (an edit since has cut into it) is listed with no data: the name is
// still what the check saw, but no place now is its.
static void lsp_add_item(Lsp_Completion *c, String label, s32 kind, String detail, String sort, s32 declaration) {
    Lsp_Completion_Item item = {label, kind, detail, sort, c->from, c->to, {}, 0};
    Lsp_Declaration_Now now = {};
    if (declaration >= 0 && lsp_declaration_now(c->s, c->l, c->at->answer, declaration, &now)) {
        s32 file = c->at->answer->index->declarations[declaration].file;
        while (c->uris.count <= file) array_add(&c->uris, String{});
        s64 version = 0;
        if (!c->uris[file].count) lsp_uri_of(c->s, now.key, now.path, &c->uris[file], &version);
        item.uri = c->uris[file];
        item.at = now.at;
    }
    array_add(&c->items, item);
}

// Adds the names of `names` (lsp_visible_names') that the word matches,
// but for a declaration that is the word itself, each sorted by its tier,
// then its name: a declaration with its display,
// an implicit name with its type (`it: *Ship`), OS, Operating_System and
// the built-in procedures of checker.cpp's table with what they are
// (predeclared_meaning), size_of and type_info, which the parser reads,
// and a built-in type alone. Then the keywords the word matches, after
// every name: all of them at a statement's start, else those that are
// values.
static void lsp_add_names(Lsp_Completion *c, Array<Lsp_Name> names, bool statement) {
    Arena *a = &c->s->scratch;
    const Lsp_Index *x = c->at ? c->at->answer->index : nullptr;
    for (s64 i = 0; i < names.count; i++) {
        const Lsp_Name *n = &names[i];
        if (!lsp_matches(n->name, c->word)) continue;
        String sort = string_printf(a, "%d" STR_FMT, (int)n->tier, STR_ARG(n->name));
        String what = {};
        if (n->kind == LSP_NAME_BUILT_IN_PROCEDURE || n->kind == LSP_NAME_OS || n->kind == LSP_NAME_OPERATING_SYSTEM) {
            const char *meaning = predeclared_meaning(n->name);
            if (meaning) what = str(meaning);
        }
        switch (n->kind) {
        case LSP_NAME_DECLARATION: {
            const Lsp_Index_Declaration *d = &x->declarations[n->declaration];
            // A declaration whose name, untouched since, is just where the
            // word is, [word_start, the cursor), is the word itself, as a
            // check of it typed alone on its line declared it (the
            // parser's recovery): not a name the word may mean. One that
            // only starts there, with no word typed, is listed.
            s64 start = d->at, end = d->at + d->name.count;
            if (d->file == c->at->file && lsp_still_there(&c->at->map, LSP_STILL_NAME, &start, &end) &&
                start == c->word_start && end == c->word_start + c->word.count) {
                break;
            }
            lsp_add_item(c, n->name, lsp_completion_kind(d->kind), d->display, sort, n->declaration);
            break;
        }
        case LSP_NAME_IMPLICIT:
            lsp_add_item(c, n->name, LSP_ITEM_VARIABLE,
                         string_printf(a, STR_FMT ": " STR_FMT, STR_ARG(n->name), STR_ARG(n->type)), sort, -1);
            break;
        case LSP_NAME_BUILT_IN_TYPE: lsp_add_item(c, n->name, LSP_ITEM_STRUCT, {}, sort, -1); break;
        case LSP_NAME_BUILT_IN_PROCEDURE: lsp_add_item(c, n->name, LSP_ITEM_FUNCTION, what, sort, -1); break;
        case LSP_NAME_OS: lsp_add_item(c, n->name, LSP_ITEM_CONSTANT, what, sort, -1); break;
        case LSP_NAME_OPERATING_SYSTEM: lsp_add_item(c, n->name, LSP_ITEM_ENUM, what, sort, -1); break;
        }
    }
    for (const Keyword &k : KEYWORDS) {
        String name = str(k.text);
        if ((!statement && !lsp_value_keyword(name)) || !lsp_matches(name, c->word)) continue;
        lsp_add_item(c, name, LSP_ITEM_KEYWORD, {}, string_printf(a, "%d" STR_FMT, (int)LSP_TIER_KEYWORD, STR_ARG(name)),
                     -1);
    }
}

// Adds the members of `members` (lsp_members' of `type`) that the word
// matches, each sorted by its place (lsp_member_sort): a struct's own, 0
// and its order, then those using fields bring, 1 and theirs, so that the
// struct's order shows. One with no declaration is an Operating_System
// member, or an array's, a view's, a resizable array's or a string's
// built-in member (count, data; a resizable array's allocated and
// allocator too).
static void lsp_add_members(Lsp_Completion *c, Lsp_Type type, Array<Lsp_Member> members) {
    const Lsp_Index *x = c->at->answer->index;
    for (s64 i = 0; i < members.count; i++) {
        const Lsp_Member *m = &members[i];
        if (!lsp_matches(m->name, c->word)) continue;
        String sort = lsp_member_sort(&c->s->scratch, m->through_using, m->order);
        s32 kind = m->declaration >= 0                         ? lsp_completion_kind(x->declarations[m->declaration].kind)
                   : string_eq(type.text, str(OPERATING_SYSTEM)) ? LSP_ITEM_ENUM_MEMBER
                                                                 : LSP_ITEM_FIELD;
        lsp_add_item(c, m->name, kind, m->detail, sort, m->declaration);
    }
}

// textDocument/completion (design, section 5). What is typed before the
// cursor is read in the text now, with Rig's lexer (lsp_before): in a
// comment or a string the answer is null; else what is completed there
// (lsp_completion_at) says which items:
// - a statement's start, or a name's place: the names visible at the place
//   mapped back (lsp_visible_names: the scopes', the top level's by the
//   checker's tiers, the built-in names; `__` ones only when the word
//   starts with `__`), then the keywords, every one at a statement's start,
//   else those that are values;
// - after a chain's `.`: the members of its type (lsp_chain_type,
//   lsp_members), a module's names after a named import's;
// - after a bare `.`: the members of the type its value must be, where the
//   tokens before it say (lsp_expected_at, lsp_expected_type);
// - after '#': the directives, at a statement's start only those that
//   start one;
// - in a number, or after one's `1.`: none.
// Each item's label matches the word typed (lsp_matches), which it
// replaces, the '#' too for a directive; they're sorted (lsp_sort_items).
// The program whose index answers is lsp_completion_answer's; with none,
// only what needs no index is listed, the keywords, the built-in names and
// the directives, and a member's place has none. The list is incomplete,
// asked for again as the word grows, when no program answered or its index
// is of an older text of the file than this one: the answer improves once
// the check of the edits lands. It is incomplete too where the `__` names
// were left out and the word, empty or `_`, may still grow into `__`: a
// list of names, or of a module's. Complete otherwise: it holds every item
// that matches the word, so a client's own filtering of what is typed next
// is right.
static void lsp_completion(Lsp_Server *s, const Json *id, const Json *params) {
    Lsp_Lookups l = {};
    Lsp_Place place = {};
    if (lsp_request_place(s, str("textDocument/completion"), id, params, &l, &place)) {
        Arena *a = &s->scratch;
        Lsp_Before b = {};
        lsp_before(a, place.text, place.offset, &b);
        if (b.inside != LSP_IN_CODE) {
            lsp_send_null(s, id);
        } else {
            Lsp_Completion_At what = lsp_completion_at(&b);
            Lsp_Completion_Place at = {};
            bool answered = lsp_completion_answer(s, &l, &place, &at);
            s64 cursor = place.offset < place.text.count ? place.offset : place.text.count;
            s64 from = b.directive ? b.word_start - 1 : b.word_start;
            Lsp_Completion c = {};
            c.s = s;
            c.l = &l;
            c.at = answered ? &at : nullptr;
            c.word = string_slice(place.text, b.word_start, cursor - b.word_start);
            c.word_start = b.word_start;
            c.from = lsp_position(place.text, from, s->encoding, place.from_disk);
            c.to = lsp_position(place.text, cursor, s->encoding, place.from_disk);
            // An index with nothing in it, for the names that need none:
            // the built-in names alone.
            Lsp_Index none = {};
            const Lsp_Index *x = answered ? at.answer->index : &none;
            const Lsp_Edit *edits = answered ? at.map.edits : nullptr;
            s64 count = answered ? at.map.count : 0;
            s32 file = answered ? at.file : -1;
            // The `__` names are listed only for a word that starts with
            // `__`. Without them, a list is incomplete while the word,
            // empty or `_`, may still grow into one that does.
            bool double_underscore = c.word.count >= 2 && c.word.data[0] == '_' && c.word.data[1] == '_';
            bool may_grow = c.word.count == 0 || (c.word.count == 1 && c.word.data[0] == '_');
            bool underscores_left_out = false;
            Array<Lsp_Name> names = {};
            Array<Lsp_Member> members = {};
            Lsp_Type type = {};
            switch (what.kind) {
            case LSP_COMPLETE_NOTHING: break;
            case LSP_COMPLETE_NAMES:
            case LSP_COMPLETE_STATEMENT:
                lsp_visible_names(x, file, at.offset, double_underscore, &names);
                lsp_add_names(&c, names, what.kind == LSP_COMPLETE_STATEMENT);
                underscores_left_out = may_grow;
                break;
            case LSP_COMPLETE_MEMBERS:
            case LSP_COMPLETE_EXPECTED: {
                if (!answered) break;
                // Every name the chain may start with, `__` ones too: it is
                // typed in full, and the word is the member's.
                lsp_visible_names(x, file, at.offset, true, &names);
                Array<Lsp_Step> steps = {};
                Lsp_Expected e = {LSP_EXPECT_NONE, -1, -1};
                bool known = false;
                if (what.kind == LSP_COMPLETE_MEMBERS) {
                    known = lsp_chain(&b, what.dot - 1, &steps) &&
                            lsp_chain_type(a, x, file, names, edits, count, steps, &type);
                } else {
                    e = lsp_expected_at(&b, what.dot);
                    known = lsp_expected_type(a, x, file, at.offset, names, edits, count, &b, e, &type);
                }
                if (known) {
                    lsp_members(a, x, type, e.kind, double_underscore, &members);
                    lsp_add_members(&c, type, members);
                    underscores_left_out = type.module >= 0 && may_grow;
                }
                array_free(&steps);
                break;
            }
            case LSP_COMPLETE_DIRECTIVES:
            case LSP_COMPLETE_STARTING_DIRECTIVES:
                for (const char *directive : LSP_DIRECTIVES) {
                    if (what.kind == LSP_COMPLETE_STARTING_DIRECTIVES && !lsp_starts_a_statement(directive)) continue;
                    if (!lsp_matches(str(directive + 1), c.word)) continue;
                    lsp_add_item(&c, str(directive), LSP_ITEM_KEYWORD, {},
                                 string_printf(a, "%d%s", (int)LSP_TIER_KEYWORD, directive), -1);
                }
                break;
            }
            lsp_sort_items(&c.items);
            Json_Writer w = {};
            lsp_begin_answer(&w, id);
            json_write_key(&w, str("result"));
            lsp_write_completion_list(&w, !answered || count > 0 || underscores_left_out, c.items);
            json_end_object(&w);
            lsp_send_writer(s, &w);
            array_free(&names);
            array_free(&members);
            array_free(&c.uris);
            array_free(&c.items);
        }
        lsp_before_free(&b);
    }
    lsp_lookups_free(&l);
}

// The declaration named now->name in now's file of the answer's index when
// it is the only one of that name the index has in the file and it is
// still there now (lsp_declaration_now), its place now in *there; -1 when
// the index has none there (or no text of the file now maps from), or its
// one is no longer there; -2 when it has more than one, so which is
// meant can't be told. completionItem/resolve's way to a declaration that
// is no longer at its item's place: a complete list is filtered by the
// client itself as the word grows, and its items resolved then, with the
// data they were listed with, and what is typed moves every declaration
// below the place in the same file off its item's `at`.
static s32 lsp_declaration_alone(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer,
                                 const Lsp_Declaration_Now *now, Lsp_Declaration_Now *there) {
    const Lsp_Index *x = answer->index;
    s32 file = lsp_index_file(x, now->key);
    if (file < 0 || !lsp_lookup_map(s, l, answer, file)) return -1;
    s32 found = -1;
    for (s64 i = 0; i < x->declarations.count; i++) {
        if (x->declarations[i].file != file || !string_eq(x->declarations[i].name, now->name)) continue;
        if (found >= 0) return -2;
        found = (s32)i;
    }
    return found >= 0 && lsp_declaration_now(s, l, answer, found, there) ? found : -1;
}

// completionItem/resolve (design, section 5): the item as the client gives
// it, every key of it in its order, then its documentation, the comment of
// the declaration its data names: the declaration whose name, the item's
// label, is at data's offset in the text now of data's file, found in the
// first of that file's programs that knows it there (lsp_declaration_in,
// as references find a declaration in each index); when none does, as for
// one below the place the item was listed at once more is typed there, by
// its name alone: the file's only declaration of that name in each program
// that knows one (lsp_declaration_alone), when none knows two and all of
// theirs are at one place now. Its comment is read in the text now
// (lsp_comment_now). So the item resolves after a newer check too, whose
// index has ids of its own. Markdown when the client prefers it for an
// item's documentation, else plain text. An item with no data (or data
// whose offset no name can be at), one whose declaration is neither at its
// place nor known by its name alone, or one with no comment comes back as
// it is. Its params must be an object:
//
//   completionItem/resolve's params must be a completion item
static void lsp_completion_resolve(Lsp_Server *s, const Json *id, const Json *params) {
    if (!params || params->kind != JSON_OBJECT) {
        lsp_send_error(s, id, LSP_INVALID_PARAMS, str("completionItem/resolve's params must be a completion item"));
        return;
    }
    String label = {}, uri = {}, path = {}, comment = {};
    s64 at = 0;
    const Json *data = json_get(params, "data");
    // An offset no name can be at, negative or so large that the name's
    // end would overflow, is no data.
    if (json_string(json_get(params, "label"), &label) && json_string(json_get(data, "uri"), &uri) &&
        json_s64(json_get(data, "at"), &at) && at >= 0 && at <= INT64_MAX - label.count &&
        lsp_path_from_uri(&s->scratch, uri, &path)) {
        Lsp_Lookups l = {};
        Lsp_Declaration_Now now = {os_fold_case(&s->scratch, path), path, label, at};
        Array<s64> ids = {};
        lsp_programs_of(s, path, &ids);
        // At its place, in the first program that knows it there: its
        // comment is read in the text now, so whichever finds it, it's one.
        bool found = false;
        for (s64 i = 0; i < ids.count && !found; i++) {
            const Program_Answer *answer = lsp_program_answer(s, ids[i]);
            if (!answer || !answer->index) continue;
            s32 file = -1;
            s32 d = lsp_declaration_in(s, &l, answer, &now, &file);
            if (d < 0) continue;
            comment = lsp_comment_now(s, &l, answer, d);
            found = true;
        }
        // Else by its name alone, unless which is the item's can't be told:
        // a program knows two of it, or two programs' ones are at two
        // places now.
        const Program_Answer *alone = nullptr;
        s32 alone_d = -1;
        s64 alone_at = 0;
        bool torn = false;
        for (s64 i = 0; i < ids.count && !found && !torn; i++) {
            const Program_Answer *answer = lsp_program_answer(s, ids[i]);
            if (!answer || !answer->index) continue;
            Lsp_Declaration_Now there = {};
            s32 d = lsp_declaration_alone(s, &l, answer, &now, &there);
            if (d == -2 || (d >= 0 && alone && there.at != alone_at)) torn = true;
            if (d < 0 || alone) continue;
            alone = answer;
            alone_d = d;
            alone_at = there.at;
        }
        if (!found && !torn && alone) comment = lsp_comment_now(s, &l, alone, alone_d);
        array_free(&ids);
        lsp_lookups_free(&l);
    }
    Json_Writer w = {};
    lsp_begin_answer(&w, id);
    json_write_key(&w, str("result"));
    json_begin_object(&w);
    for (s64 i = 0; i < params->count; i++) {
        const Json_Member *m = &params->members[i];
        // Documentation the client sent is replaced by the comment.
        if (comment.count && string_eq(m->key, str("documentation"))) continue;
        json_write_key(&w, m->key);
        json_write_json(&w, m->value);
    }
    if (comment.count) {
        json_write_key(&w, str("documentation"));
        json_begin_object(&w);
        json_write_key(&w, str("kind"));
        json_write_string(&w, str(s->completion_markdown ? "markdown" : "plaintext"));
        json_write_key(&w, str("value"));
        json_write_string(&w, comment);
        json_end_object(&w);
    }
    json_end_object(&w);
    json_end_object(&w);
    lsp_send_writer(s, &w);
}

// textDocument/signatureHelp (design, section 5). The call the cursor is in
// is read in the text now, as completion reads what is typed (lsp_before,
// lsp_call_at): the innermost `(` not closed before the cursor that comes
// right after a chain, a `[` passed and a `{`, a block's or a literal's,
// ending the search; the argument, by the commas at that `(`'s depth
// before the cursor. The procedure it calls is read in completion's
// program (lsp_completion_answer), at the place mapped back nearest: the
// index's call at that `(`, while the callee and its `(` are untouched
// since the check, else the procedure, or the value of a procedure type,
// the callee chain names there (lsp_callee). Its one signature, as Rig
// has no overloading: its display as the label, default values and a
// generic's $Ts as written; its parameters split from it
// (lsp_signature_parameters), as offsets into it in the editor's units
// when the client takes them, else as their texts; the one the argument
// fills (lsp_active_parameter); and its comment, read in the text now
// (lsp_comment_now), Markdown when the client prefers it. Null in a
// comment or a string, outside a call, with no program that answers, and
// for a callee that names no procedure: a built-in one (array_add,
// size_of) has no declaration to show.
static void lsp_signature_help(Lsp_Server *s, const Json *id, const Json *params) {
    Lsp_Lookups l = {};
    Lsp_Place place = {};
    if (lsp_request_place(s, str("textDocument/signatureHelp"), id, params, &l, &place)) {
        Arena *a = &s->scratch;
        Lsp_Before b = {};
        lsp_before(a, place.text, place.offset, &b);
        Lsp_Call_At call = {};
        Lsp_Completion_Place at = {};
        s32 callee = -1;
        if (b.inside == LSP_IN_CODE && lsp_call_at(&b, &call) && lsp_completion_answer(s, &l, &place, &at)) {
            // Every name the callee may start with, `__` ones too: it is
            // typed in full.
            Array<Lsp_Name> names = {};
            lsp_visible_names(at.answer->index, at.file, at.offset, true, &names);
            callee = lsp_callee(a, at.answer->index, at.file, names, at.map.edits, at.map.count, &b, call.callee_last,
                                call.open);
            array_free(&names);
        }
        if (callee < 0) {
            lsp_send_null(s, id);
        } else {
            String label = at.answer->index->declarations[callee].display;
            Array<Lsp_Span> spans = {};
            lsp_signature_parameters(label, &spans);
            Json_Writer w = {};
            lsp_begin_answer(&w, id);
            json_write_key(&w, str("result"));
            lsp_write_signature_help(&w, label, lsp_comment_now(s, &l, at.answer, callee), s->signature_markdown, spans,
                                     s->label_offsets, s->encoding, lsp_active_parameter(label, spans, call.argument));
            json_end_object(&w);
            lsp_send_writer(s, &w);
            array_free(&spans);
        }
        lsp_before_free(&b);
    }
    lsp_lookups_free(&l);
}

// An inlay hint as lsp_inlay_hints gathers them: its place's offset in the
// text now, which orders the hints and tells one place from another, and
// the order it was found in, by which the first program's comes first.
struct Lsp_Hint_At {
    s64 offset;
    s64 found;
    Lsp_Inlay_Hint hint;
};

// By offset, then by the order found.
static int lsp_compare_hints(const void *a, const void *b) {
    const Lsp_Hint_At *x = (const Lsp_Hint_At *)a, *y = (const Lsp_Hint_At *)b;
    if (x->offset != y->offset) return x->offset < y->offset ? -1 : 1;
    return x->found < y->found ? -1 : x->found > y->found ? 1 : 0;
}

// The end of what declaration `d` of index x declares, its value included:
// its range's, or, when later, the place its scope has it visible from,
// which for a variable of `q, r := f();`, whose range is its name's alone
// (parser.cpp's parse_multi_var), is the statement's end.
static s64 lsp_declared_end(const Lsp_Index *x, s32 d) {
    const Lsp_Index_Declaration *decl = &x->declarations[d];
    s64 end = decl->end;
    if (decl->scope < 0 || x->scopes[decl->scope].file != decl->file) return end;
    const Lsp_Index_Scope *scope = &x->scopes[decl->scope];
    for (s64 i = 0; i < scope->names.count; i++) {
        if (scope->names[i].declaration == d && scope->names[i].from > end) end = scope->names[i].from;
    }
    return end;
}

// textDocument/inlayHint (design, section 5): `: TYPE` just past the name
// of each `x := value` declaration in the range, its ends included. From
// every program of the file (lsp_programs_of) whose index holds its text
// now (lsp_lookup_map), each declaration of the file the index has a type
// for ("inferred") that no edit has touched since the check from its start
// to the end of what it declares (lsp_edits_untouched, lsp_declared_end),
// its value included, so its type is the one the check gave that text
// (what the value names may have changed elsewhere since: the next check,
// and its refresh, tells), and whose name is still there
// (lsp_still_there): a name typed on is another, whose type the next check
// says. A file two programs read differently, an #if's branch one takes
// and the other doesn't, has the hints of both; a place both have shows
// once, the first program's type. Sorted by place.
// Null when no program holds the file's text now, before any check has
// answered too, and for a URI that names no file. The server always
// answers: whether hints are shown is the editor's setting (VS Code's
// rig.inlayHints, in the extension's middleware).
static void lsp_inlay_hints(Lsp_Server *s, const Json *id, const Json *params) {
    Lsp_Lookups l = {};
    Lsp_Place place = {};
    if (lsp_request_range(s, str("textDocument/inlayHint"), id, params, &l, &place)) {
        Array<s64> ids = {};
        lsp_programs_of(s, place.path, &ids);
        Array<Lsp_Hint_At> found = {};
        bool any = false;
        for (s64 i = 0; i < ids.count; i++) {
            const Program_Answer *answer = lsp_program_answer(s, ids[i]);
            if (!answer || !answer->index) continue;
            const Lsp_Index *x = answer->index;
            s32 file = lsp_index_file(x, place.key);
            const Lsp_File_Map *map = file >= 0 ? lsp_lookup_map(s, &l, answer, file) : nullptr;
            if (!map) continue;
            any = true;
            for (s64 d = 0; d < x->declarations.count; d++) {
                const Lsp_Index_Declaration *decl = &x->declarations[d];
                if (decl->file != file || !decl->inferred.count) continue;
                if (!lsp_edits_untouched(map->edits, map->count, decl->start, lsp_declared_end(x, (s32)d))) continue;
                s64 start = decl->at, end = decl->at + decl->name.count;
                if (!lsp_still_there(map, LSP_STILL_NAME, &start, &end)) continue;
                if (end < place.offset || end > place.end) continue;
                array_add(&found, Lsp_Hint_At{end, found.count, Lsp_Inlay_Hint{{}, decl->inferred}});
            }
        }
        array_free(&ids);
        if (!any) {
            lsp_send_null(s, id);
        } else {
            if (found.count > 1) qsort(found.data, (size_t)found.count, sizeof(found[0]), lsp_compare_hints);
            Lsp_Lines lines = {};
            lsp_lines_make(&lines, place.text, place.from_disk);
            Array<Lsp_Inlay_Hint> hints = {};
            for (s64 i = 0; i < found.count; i++) {
                if (i > 0 && found[i].offset == found[i - 1].offset) continue;
                Lsp_Inlay_Hint hint = found[i].hint;
                hint.at = lsp_lines_position(&lines, place.text, found[i].offset, s->encoding);
                array_add(&hints, hint);
            }
            Json_Writer w = {};
            lsp_begin_answer(&w, id);
            json_write_key(&w, str("result"));
            lsp_write_inlay_hints(&w, hints);
            json_end_object(&w);
            lsp_send_writer(s, &w);
            array_free(&hints);
            lsp_lines_free(&lines);
        }
        array_free(&found);
    }
    lsp_lookups_free(&l);
}

// ---------------------------------------------------------------------------
// Rename (the header's last paragraph)

// The file at `path`, whose key is `key`, as a refusal names it: relative
// to the first workspace folder that holds it, '/' between its names, else
// its path as the index has it.
static String lsp_rename_file_name(Lsp_Server *s, String key, String path) {
    for (s64 i = 0; i < s->folders.count; i++) {
        String folder = os_fold_case(&s->scratch, s->folders[i]);
        if (key.count == folder.count || !lsp_path_within(key, folder)) continue;
        String relative = lsp_relative(path, s->folders[i]);
        u8 *bytes = arena_new_array<u8>(&s->scratch, relative.count + 1);
        for (s64 k = 0; k < relative.count; k++) {
            u8 c = relative.data[k];
            bytes[k] = HOST_IS_WINDOWS && c == '\\' ? '/' : c;
        }
        return String{bytes, relative.count};
    }
    return path;
}

// A place as a refusal names it, FILE:LINE (lsp_rename_file_name's FILE,
// LINE 1-based): `offset` of the file at `path`, whose key is `key`, in
// `text`, its text now; for a read-only file, whose text the caller hasn't
// (empty), the disk's, read once for the request.
static String lsp_rename_where(Lsp_Server *s, Lsp_Lookups *l, String key, String path, String text, s64 offset) {
    u64 hash = 0;
    if (text.count == 0 && !lsp_disk_text(s, l, key, path, &s->scratch, &text, &hash)) text = {};
    s64 line = 0, col = 0;
    rig_place(text, offset, &line, &col);
    return string_printf(&s->scratch, STR_FMT ":%lld", STR_ARG(lsp_rename_file_name(s, key, path)), (long long)line);
}

// Whether what a rename reads of the file at `path` is settled (design,
// section 5: "the rename waits for the checks"): no scan runs, the first
// one is in, and no program of the file (lsp_programs_of) has a check
// waiting or running (checks_state), so each one's answer is the last it
// will have until the next edit.
static bool lsp_rename_settled(Lsp_Server *s, String path) {
    if (s->scanning || !s->workspace_ready) return false;
    Array<s64> ids = {};
    lsp_programs_of(s, path, &ids);
    bool settled = true;
    for (s64 i = 0; i < ids.count && settled; i++) settled = checks_state(&s->checks, ids[i]) == CHECK_IDLE;
    array_free(&ids);
    return settled;
}

// The first project file of `answer`'s index (it has one) that doesn't map
// with no edit since (lsp_lookup_map), an open document's text and a closed
// file's on the disk alike, whose text has left the index's; -1 for none.
static s32 lsp_rename_stale_file(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer) {
    const Lsp_Index *x = answer->index;
    for (s32 f = 0; f < (s32)x->files.count; f++) {
        if (!x->files[f].project) continue;
        const Lsp_File_Map *map = lsp_lookup_map(s, l, answer, f);
        if (!map || map->count != 0) return f;
    }
    return -1;
}

// Whether `answer`'s index holds the texts now, so that its offsets are
// theirs, with nothing to map through: it answered, its program was loaded,
// and no project file of it is stale (lsp_rename_stale_file). Its read-only
// files aren't asked: rename edits none of them.
static bool lsp_rename_fresh(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer) {
    const Lsp_Index *x = answer ? answer->index : nullptr;
    return x && x->loaded && lsp_rename_stale_file(s, l, answer) < 0;
}

// Answers the request `id` with refusal `r`'s message (lsp_rename_message),
// an error an editor shows where the rename was asked.
static void lsp_rename_refuse(Lsp_Server *s, const Json *id, const Lsp_Refusal *r) {
    lsp_send_error(s, id, LSP_REQUEST_FAILED, lsp_rename_message(&s->scratch, r));
}

// Whether the programs of the file at `path` can be read for the request
// `w` now: settled (lsp_rename_settled), each one fresh (lsp_rename_fresh),
// *done left as it is, for the caller answers. When they can't, false,
// with *done false while the request waits on, for the checks on their
// way, or for those it asks for now (rank 0, due now), once, of each
// program that isn't fresh; and *done true once it's refused, in this
// order: checking is off, which no check would make fresh; a program asked
// for already still isn't, its last check having given no index, or one of
// a program that couldn't be loaded, or one of texts a file of it has left
// since (edited while the check ran, CHANGED, naming that file); or it
// would wait past its deadline. `name`, the name renamed, is what a
// refusal names.
static bool lsp_rename_ready(Lsp_Server *s, Lsp_Lookups *l, Lsp_Waiting *w, String path, String name, bool *done) {
    Lsp_Refusal r = {};
    r.name = name;
    Array<s64> ask = {};
    bool settled = lsp_rename_settled(s, path);
    if (settled) {
        Array<s64> ids = {};
        lsp_programs_of(s, path, &ids);
        for (s64 i = 0; i < ids.count && r.kind == LSP_REFUSE_NONE; i++) {
            const Program_Answer *answer = lsp_program_answer(s, ids[i]);
            if (lsp_rename_fresh(s, l, answer)) continue;
            bool asked = false;
            for (s64 k = 0; k < w->asked.count && !asked; k++) asked = w->asked[k] == ids[i];
            if (!lsp_checking(s)) {
                r.kind = LSP_REFUSE_CHECKS_OFF;
            } else if (asked) {
                // lsp_programs_of gives the workspace's programs alone.
                const Lsp_Program *p = lsp_find_program(s, ids[i]);
                r.path = lsp_rename_file_name(s, p->key, p->main);
                if (!answer || answer->last != CHECK_ANSWERED || !answer->index) {
                    r.kind = LSP_REFUSE_NO_ANSWER;
                } else if (!answer->index->loaded) {
                    r.kind = LSP_REFUSE_NOT_LOADED;
                } else {
                    const Lsp_Index_File *f = &answer->index->files[lsp_rename_stale_file(s, l, answer)];
                    r.kind = LSP_REFUSE_CHANGED;
                    r.path = lsp_rename_file_name(s, f->key, f->path);
                }
            } else {
                array_add(&ask, ids[i]);
            }
        }
        array_free(&ids);
    }
    bool ready = settled && r.kind == LSP_REFUSE_NONE && ask.count == 0;
    if (!ready && r.kind == LSP_REFUSE_NONE && w->deadline >= 0 && s->now >= w->deadline) {
        r.kind = LSP_REFUSE_TIMED_OUT;
        r.path = lsp_rename_file_name(s, os_fold_case(&s->scratch, path), path);
        r.milliseconds = w->wait;
    }
    if (r.kind != LSP_REFUSE_NONE) {
        lsp_rename_refuse(s, w->id, &r);
        *done = true;
    } else if (!ready) {
        *done = false;
        if (ask.count) lsp_request_checks(s, ask, s->now, 0);
        for (s64 i = 0; i < ask.count; i++) array_add(&w->asked, ask[i]);
    }
    array_free(&ask);
    return ready;
}

// The name a cursor at `offset` of `text` is on: the identifier token that
// holds it, else one that ends there (Rig's lexer's, so none in a comment
// or a string), [*start, *end). False for none.
static bool lsp_rename_word(Lsp_Server *s, String text, s64 offset, s64 *start, s64 *end) {
    Array<Lsp_Token> tokens = {};
    lsp_tokens(&s->scratch, text, &tokens);
    bool found = false;
    for (s64 i = 0; i < tokens.count; i++) {
        const Lsp_Token *t = &tokens.data[i];
        if (t->kind != TOKEN_IDENT || offset < t->start || offset > t->end) continue;
        *start = t->start;
        *end = t->end;
        found = true;
        if (offset < t->end) break;  // one that holds it comes before one that ends there
    }
    array_free(&tokens);
    return found;
}

// The library a #foreign procedure's display names, `puts :: (s: *u8) ->
// s32 #foreign libc`: the name after its last #foreign.
static String lsp_foreign_library(String display) {
    String directive = str("#foreign");
    s64 at = -1;
    for (s64 i = 0; i + directive.count <= display.count; i++) {
        if (string_eq(string_slice(display, i, directive.count), directive)) at = i + directive.count;
    }
    if (at < 0) return {};
    while (at < display.count && display.data[at] == ' ') at++;
    s64 end = at;
    while (end < display.count && lsp_name_byte(display.data[end])) end++;
    return string_slice(display, at, end - at);
}

// A program that knows the declaration renamed, D: its answer, fresh; D's
// id in its index; and its files' texts now, each project file's, which
// its index's offsets are into, a read-only one's empty
// (lsp_rename_findings reads only the project's).
struct Lsp_Rename_Program {
    const Program_Answer *answer;
    s32 declaration;
    String *texts;
};

// The texts now of `answer`'s files, as Lsp_Rename_Program holds them, in
// the scratch arena.
static String *lsp_rename_texts(Lsp_Server *s, Lsp_Lookups *l, const Program_Answer *answer) {
    const Lsp_Index *x = answer->index;
    String *texts = arena_new_array<String>(&s->scratch, x->files.count + 1);
    for (s32 f = 0; f < (s32)x->files.count; f++) {
        texts[f] = {};
        const Lsp_File_Map *map = x->files[f].project ? lsp_lookup_map(s, l, answer, f) : nullptr;
        if (map) texts[f] = map->text;
    }
    return texts;
}

// The refusal of `hit`, one of program p's findings or clashes, in a
// rename of D, `name`, to `new_name` (empty for a prepareRename): the
// places, the other declaration and the owners as its message names them.
static Lsp_Refusal lsp_rename_refusal(Lsp_Server *s, Lsp_Lookups *l, const Lsp_Rename_Program *p,
                                      const Lsp_Rename_Hit *hit, String name, String new_name) {
    const Lsp_Index *x = p->answer->index;
    Lsp_Refusal r = {};
    r.kind = hit->kind;
    r.name = name;
    r.new_name = new_name;
    if (hit->file >= 0) {
        const Lsp_Index_File *f = &x->files[hit->file];
        r.where = lsp_rename_where(s, l, f->key, f->path, p->texts[hit->file], hit->at);
    }
    // The declaration it clashes with, or the generic a use is in: a
    // project one by its place, a read-only one by its module.
    if (hit->other >= 0) {
        const Lsp_Index_Declaration *o = &x->declarations[hit->other];
        const Lsp_Index_File *f = &x->files[o->file];
        r.other_name = o->name;
        r.enum_member = o->kind == LSP_DECL_ENUM_MEMBER;
        if (f->project) {
            r.other_where = lsp_rename_where(s, l, f->key, f->path, p->texts[o->file], o->at);
        } else {
            r.owner = lsp_rename_owner(x, hit->other);
        }
    }
    if (hit->kind == LSP_REFUSE_MEMBER) r.owner = x->declarations[hit->owner].name;
    if (hit->kind == LSP_REFUSE_BOTH) {
        // The name written there: the old one at a reference to D, the new
        // one at a use of it.
        String text = p->texts[hit->file];
        s64 end = hit->at + new_name.count;
        if (lsp_whole_name(text, hit->at, end) && string_eq(string_slice(text, hit->at, new_name.count), new_name)) {
            r.name = new_name;
        }
        // Two fields one scope's using parameters bring, each by its
        // struct; or two imported modules' names, each by its module, the
        // project's own modules' too.
        if (hit->owner >= 0) {
            s32 mine = lsp_field_owner(x, p->declaration);
            r.owner = x->declarations[hit->owner].name;
            r.renamed_owner = mine >= 0 ? x->declarations[mine].name : String{};
        } else {
            r.owner = lsp_rename_owner(x, hit->other);
            r.renamed_owner = lsp_rename_owner(x, p->declaration);
        }
    }
    return r;
}

// One of the programs' findings or clashes, for their join.
struct Lsp_Rename_Found {
    const Lsp_Rename_Program *program;
    Lsp_Rename_Hit hit;
};

// The first finding for `name` (lsp_rename_findings, `old_name` as there)
// of every program that knows D, that no other of them vouches for
// (lsp_rename_settles), by its file's key and place, in *out: false for
// none.
static bool lsp_rename_first_finding(Lsp_Server *s, Array<Lsp_Rename_Program> programs, String name, bool old_name,
                                     Lsp_Rename_Found *out) {
    Array<Lsp_Rename_Hit> hits = {};
    bool any = false;
    String first_key = {};
    for (s64 i = 0; i < programs.count; i++) {
        const Lsp_Rename_Program *p = &programs.data[i];
        const Lsp_Index *x = p->answer->index;
        lsp_rename_findings(&s->scratch, x, p->declaration, name, old_name, p->texts, &hits);
        for (s64 k = 0; k < hits.count; k++) {
            const Lsp_Rename_Hit *hit = &hits.data[k];
            String key = x->files[hit->file].key;
            bool settled = false;
            for (s64 j = 0; j < programs.count && !settled; j++) {
                if (j == i) continue;
                const Lsp_Index *other = programs[j].answer->index;
                s32 file = lsp_index_file(other, key);
                settled = file >= 0 && lsp_rename_settles(other, file, hit);
            }
            if (settled) continue;
            int order = any ? lsp_key_order(key, first_key) : -1;
            if (order < 0 || (order == 0 && hit->at < out->hit.at)) {
                *out = {p, *hit};
                first_key = key;
                any = true;
            }
        }
    }
    array_free(&hits);
    return any;
}

// A place a rename edits: D's own name or a reference to it, in one
// program's index, by its file's key.
struct Lsp_Rename_Place {
    String key, path;
    s64 start, end;
    const Program_Answer *answer;
    s32 file;
};

static int lsp_compare_rename_places(const void *a, const void *b) {
    const Lsp_Rename_Place *x = (const Lsp_Rename_Place *)a, *y = (const Lsp_Rename_Place *)b;
    int order = lsp_key_order(x->key, y->key);
    if (order) return order;
    if (x->start != y->start) return x->start < y->start ? -1 : 1;
    return x->end < y->end ? -1 : x->end > y->end ? 1 : 0;
}

// The places a rename edits (Decision 9), in *places, by file and place:
// D's own name and every reference to it, of every program that knows it,
// a place two of them have listed twice.
static void lsp_rename_places(Array<Lsp_Rename_Program> programs, Array<Lsp_Rename_Place> *places) {
    for (s64 i = 0; i < programs.count; i++) {
        const Program_Answer *answer = programs[i].answer;
        const Lsp_Index *x = answer->index;
        s32 d = programs[i].declaration;
        const Lsp_Index_Declaration *decl = &x->declarations[d];
        const Lsp_Index_File *f = &x->files[decl->file];
        array_add(places, Lsp_Rename_Place{f->key, f->path, decl->at, decl->at + decl->name.count, answer, decl->file});
        for (s64 k = 0; k < x->references.count; k++) {
            const Lsp_Index_Reference *r = &x->references[k];
            if (r->declaration != d) continue;
            const Lsp_Index_File *rf = &x->files[r->file];
            array_add(places, Lsp_Rename_Place{rf->key, rf->path, r->at, r->at + r->length, answer, r->file});
        }
    }
    if (places->count > 1) {
        qsort(places->data, (size_t)places->count, sizeof(Lsp_Rename_Place), lsp_compare_rename_places);
    }
}

// Whether every program of the files the rename `w` edits leaves its
// places to it: those that don't know D settled and fresh, as D's own are
// (lsp_rename_ready, *done as there), and none of them, those that know D
// included, linking a name at a place it edits, or declaring one there,
// that is another declaration than its own D. Then it names another
// declaration there: each program declares its own `size`, and a file both
// read returns it; or each takes another branch of a top-level #if that
// declares `limit` in both, which declares both limits in each program
// (so both know D), and a file both read returns limit. The first that
// does, by its file and place, refuses (OTHER_PROGRAM), naming that
// program, *done true.
static bool lsp_rename_others(Lsp_Server *s, Lsp_Lookups *l, Lsp_Waiting *w, Array<Lsp_Rename_Program> programs,
                              Array<Lsp_Rename_Place> places, String name, bool *done) {
    for (s64 i = 0; i < places.count; i++) {
        if (i > 0 && string_eq(places[i - 1].key, places[i].key)) continue;
        if (!lsp_rename_ready(s, l, w, places[i].path, name, done)) return false;
    }
    Array<s64> ids = {};
    Lsp_Refusal r = {};
    for (s64 i = 0; i < places.count && r.kind == LSP_REFUSE_NONE; i++) {
        const Lsp_Rename_Place *p = &places.data[i];
        if (i == 0 || !string_eq(places[i - 1].key, p->key)) {
            ids.count = 0;
            lsp_programs_of(s, p->path, &ids);
        }
        for (s64 k = 0; k < ids.count && r.kind == LSP_REFUSE_NONE; k++) {
            const Program_Answer *answer = lsp_program_answer(s, ids[k]);
            const Lsp_Index *x = answer ? answer->index : nullptr;
            s32 file = x ? lsp_index_file(x, p->key) : -1;
            if (file < 0) continue;
            // Its own id of D, -1 for one that doesn't know it.
            s32 mine = -1;
            for (s64 j = 0; j < programs.count && mine < 0; j++) {
                if (programs[j].answer == answer) mine = programs[j].declaration;
            }
            Lsp_Hit hit = lsp_index_at(x, file, p->start, false);
            if (hit.kind != LSP_HIT_REFERENCE && hit.kind != LSP_HIT_DECLARATION) continue;
            if (mine >= 0 && hit.declaration == mine) continue;
            const Lsp_File_Map *map = lsp_lookup_map(s, l, p->answer, p->file);
            const Lsp_Program *other = lsp_find_program(s, ids[k]);
            r.kind = LSP_REFUSE_OTHER_PROGRAM;
            r.name = name;
            r.where = lsp_rename_where(s, l, p->key, p->path, map ? map->text : String{}, p->start);
            r.path = lsp_rename_file_name(s, other->key, other->main);
        }
    }
    array_free(&ids);
    if (r.kind == LSP_REFUSE_NONE) return true;
    lsp_rename_refuse(s, w->id, &r);
    *done = true;
    return false;
}

// Answers the rename `w` with its edits (Decision 9), `places`
// (lsp_rename_places), each once, each one checked to be the old name,
// whole, in the text now; two that overlap but differ, or one that isn't
// so, refuse (MOVED). The files by key, each one's URI (lsp_uri_of) and,
// when it's open, its version.
static void lsp_rename_edits(Lsp_Server *s, Lsp_Lookups *l, Lsp_Waiting *w, Array<Lsp_Rename_Place> places,
                             String name) {
    Array<Lsp_File_Edits> files = {};
    Lsp_Refusal r = {};
    for (s64 i = 0; i < places.count && r.kind == LSP_REFUSE_NONE; i++) {
        const Lsp_Rename_Place *p = &places.data[i];
        bool same_file = i > 0 && string_eq(places[i - 1].key, p->key);
        if (same_file && places[i - 1].start == p->start && places[i - 1].end == p->end) continue;
        const Lsp_File_Map *map = lsp_lookup_map(s, l, p->answer, p->file);
        String text = map ? map->text : String{};
        bool there = map && map->count == 0 && lsp_whole_name(text, p->start, p->end) &&
                     string_eq(string_slice(text, p->start, p->end - p->start), name);
        if (!there || (same_file && places[i - 1].end > p->start)) {
            r.kind = LSP_REFUSE_MOVED;
            r.name = name;
            r.where = lsp_rename_where(s, l, p->key, p->path, text, p->start);
            break;
        }
        const Lsp_Text_Now *now = lsp_text_now(s, l, p->key, p->path, map);
        if (!same_file) {
            Lsp_File_Edits edits = {};
            edits.uri = now->uri;
            s64 d = lsp_document_of_key(s, p->key);
            edits.versioned = d >= 0;
            edits.version = d >= 0 ? s->documents[d].version : 0;
            array_add(&files, edits);
        }
        Lsp_Text_Edit edit = {lsp_lines_position(&now->lines, text, p->start, s->encoding),
                              lsp_lines_position(&now->lines, text, p->end, s->encoding)};
        array_add(&files[files.count - 1].edits, edit);
    }
    if (r.kind != LSP_REFUSE_NONE) {
        lsp_rename_refuse(s, w->id, &r);
    } else {
        Json_Writer jw = {};
        lsp_begin_answer(&jw, w->id);
        json_write_key(&jw, str("result"));
        lsp_write_workspace_edit(&jw, files, w->new_name, s->document_changes);
        json_end_object(&jw);
        lsp_send_writer(s, &jw);
    }
    for (s64 i = 0; i < files.count; i++) array_free(&files[i].edits);
    array_free(&files);
}

// Whether every program of the place's file whose index lists it left
// `offset` unchecked, in an #if branch it didn't take, and one does at
// least: no check here knows what a name there means.
static bool lsp_rename_unchecked_everywhere(Lsp_Server *s, const Lsp_Place *place, s64 offset) {
    Array<s64> ids = {};
    lsp_programs_of(s, place->path, &ids);
    bool any = false, every = true;
    for (s64 i = 0; i < ids.count && every; i++) {
        const Program_Answer *answer = lsp_program_answer(s, ids[i]);
        s32 file = answer && answer->index ? lsp_index_file(answer->index, place->key) : -1;
        if (file < 0) continue;
        any = true;
        every = lsp_unchecked_at(answer->index, file, offset);
    }
    array_free(&ids);
    return any && every;
}

// The offset of the first use of `name` in `text`, an identifier token
// (Rig's lexer's: never in a comment or a string), or -1. Only a text that
// holds the name whole somewhere is lexed.
static s64 lsp_rename_first_use(Arena *a, String text, String name) {
    bool written = false;
    for (s64 i = 0; !written && i + name.count <= text.count; i++) {
        written = text.data[i] == name.data[0] && lsp_whole_name(text, i, i + name.count) &&
                  memcmp(text.data + i, name.data, (size_t)name.count) == 0;
    }
    if (!written) return -1;
    Array<Lsp_Token> tokens = {};
    lsp_tokens(a, text, &tokens);
    s64 at = -1;
    for (s64 i = 0; i < tokens.count && at < 0; i++) {
        const Lsp_Token *t = &tokens.data[i];
        if (t->kind == TOKEN_IDENT && string_eq(string_slice(text, t->start, t->end - t->start), name)) at = t->start;
    }
    array_free(&tokens);
    return at;
}

// Whether the file at `path`, a .rig file the walk of lsp_rename_unread
// took, is one the exclude setting leaves out: the scan doesn't take it
// (workspace_takes), and would with no exclude globs. One under no
// workspace folder isn't, nor one the scan's own rules leave out, a dot
// directory's (which the walk takes when it starts in one).
static bool lsp_rename_excluded(Lsp_Server *s, String path) {
    if (workspace_takes(&s->workspace, path)) return false;
    Array<String> exclude = s->workspace.exclude;
    s->workspace.exclude = {};
    bool takes = workspace_takes(&s->workspace, path);
    s->workspace.exclude = exclude;
    return takes;
}

// The directory of the project the file at `path` is in, where it looks
// for its imports as a main file: its scanned file's (Scanned_File's
// `project`), else project_find's, else its own directory.
static String lsp_rename_project(Lsp_Server *s, String path) {
    Scanned_File **scanned = table_get(&s->workspace.files, os_fold_case(&s->scratch, path));
    String directory = {};
    if (scanned && *scanned) {
        directory = (*scanned)->project;
    } else {
        Project project = {};
        String why = {};
        project_find(&s->scratch, path, &project, &why);
        directory = project.directory;
    }
    return directory.count ? directory : path_directory(path, HOST_IS_WINDOWS);
}

// Adds `directory` to `directories`, none of which holds another: nothing
// when one of them holds it, else it in place of those it holds.
static void lsp_rename_add_directory(Lsp_Server *s, Array<String> *directories, String directory) {
    String key = os_fold_case(&s->scratch, directory);
    for (s64 i = 0; i < directories->count; i++) {
        if (lsp_path_within(key, os_fold_case(&s->scratch, (*directories)[i]))) return;
    }
    s64 kept = 0;
    for (s64 i = 0; i < directories->count; i++) {
        if (!lsp_path_within(os_fold_case(&s->scratch, (*directories)[i]), key)) {
            (*directories)[kept++] = (*directories)[i];
        }
    }
    directories->count = kept;
    array_add(directories, directory);
}

// Whether the scan knows the whole of program `p`'s closure, its `files`:
// it isn't checked alone (its files then are its main file alone), and
// every #load of its files names a scanned file. A load of one the scan
// doesn't hold, which the exclude setting leaves out, may reach any file,
// and the closure doesn't follow it.
static bool lsp_rename_closure_known(Lsp_Server *s, const Lsp_Program *p) {
    if (p->alone) return false;
    for (s64 f = 0; f < p->files.count; f++) {
        Scanned_File **file = table_get(&s->workspace.files, p->files.data[f]);
        if (!file || !*file) return false;
        for (s64 k = 0; k < (*file)->loads.count; k++) {
            Scanned_File **loaded = table_get(&s->workspace.files, os_fold_case(&s->scratch, (*file)->loads[k]));
            if (!loaded || !*loaded) return false;
        }
    }
    return true;
}

// A use the walk of lsp_rename_unread found: its file's key, its place,
// and the refusal it makes, WRITTEN_IF, WRITTEN_EXCLUDED or
// WRITTEN_UNREAD, with the place as the message names it; or a file it
// couldn't read, UNREADABLE, with the file as the message names it.
struct Lsp_Rename_Unread {
    String key;
    s64 at;
    Lsp_Refusal_Kind kind;
    String where;
};

// lsp_rename_unread's reading of one file, `key` and `path` its own: its
// text, an open document's or the disk's (read into `texts`, which the
// caller resets), and in it the first use of each of `names` (the old name,
// then the new one, empty for none), kept in found[n] when its file comes
// first by key; `branch`, whether only an #if branch not taken loads it
// (WRITTEN_IF). A file gone since holds no use; one that's there but can't
// be read may use either name: UNREADABLE, among the old name's.
static void lsp_rename_unread_file(Lsp_Server *s, Lsp_Lookups *l, Arena *texts, String key, String path, bool branch,
                                   const String names[2], Lsp_Rename_Unread found[2]) {
    String text = {};
    s64 d = lsp_document_of_key(s, key);
    if (d >= 0) {
        text = String{s->documents[d].text.data, s->documents[d].text.count};
    } else if (!os_read_file(texts, path, &text)) {
        File_Kind kind = os_file_kind(path);
        if (kind != FILE_KIND_FILE && !(kind == FILE_KIND_LINK && os_is_file(path))) return;
        Lsp_Rename_Unread *best = &found[0];
        if (best->kind != LSP_REFUSE_NONE && lsp_key_order(key, best->key) > 0) return;
        best->key = string_copy(&s->scratch, key);
        best->at = -1;
        best->kind = LSP_REFUSE_UNREADABLE;
        // Copied: under no workspace folder, the name is the path itself,
        // which the caller's freeing may free.
        best->where = string_copy(&s->scratch, lsp_rename_file_name(s, best->key, path));
        return;
    }
    for (s32 n = 0; n < 2; n++) {
        if (names[n].count == 0) continue;
        s64 at = lsp_rename_first_use(texts, text, names[n]);
        if (at < 0) continue;
        Lsp_Rename_Unread *best = &found[n];
        if (best->kind != LSP_REFUSE_NONE && lsp_key_order(key, best->key) > 0) continue;
        best->key = string_copy(&s->scratch, key);
        best->at = at;
        if (branch) {
            best->kind = LSP_REFUSE_WRITTEN_IF;
        } else if (lsp_rename_excluded(s, path)) {
            best->kind = LSP_REFUSE_WRITTEN_EXCLUDED;
        } else {
            best->kind = LSP_REFUSE_WRITTEN_UNREAD;
        }
        best->where = lsp_rename_where(s, l, best->key, path, text, at);
    }
}

// The project's .rig files no check read (design, section 5: a name
// "written where no check knows what it means"), for a rename of D,
// declared in the file at `path`, whose name can mean it in every project
// file (lsp_rename_region's third case). Every .rig file of the projects
// of D's file and of the main files of the programs that read it, where
// each looks for its imports as a main file (lsp_rename_project: the
// compiler takes a program's project from its main file), each walked
// once, as the scan walks a folder (walk_project, with no exclude: dot
// directories, vendored libraries, rig's module places and the cache left
// out), that no answer's index lists, but one that only programs that
// don't read D's file hold, whose closure the scan knows whole
// (lsp_rename_closure_known), their checks answered or not, whose uses
// can't mean D; but, whatever other programs read it, one that only an
// #if branch not taken loads in a program that reads D's file: one that
// the answer of such a program lists among its unchecked files, or one of
// such a program's closure, as the scan has it, that none of their
// answers lists among its files. And, outside the walk, each file of such
// a closure that none of their answers lists (`#load "../plat/linux.rig";`
// in a branch not taken, which an index's unchecked files leave out, being
// outside its project), and each of their unchecked files (one in a dot
// directory, which the walk leaves out). Its text, an open document's or
// the disk's, holding `old_name` as a name (lsp_rename_first_use)
// refuses. The refusal names the first such use, by file key and place:
// one in a file only an #if branch not taken loads, WRITTEN_IF; one the
// exclude setting leaves out (lsp_rename_excluded), WRITTEN_EXCLUDED; any
// other, under no workspace folder or one of a program whose check hasn't
// read it, WRITTEN_UNREAD. A file that's there but can't be read may use
// either name: it refuses as the old name's (UNREADABLE), in its place by
// key among the old name's uses. With no
// such use of `old_name`, one of `new_name` (empty for none, a
// prepareRename) refuses the same way: its refusal's name is the new
// name's, so the caller can put it among the new name's clashes. A walk
// that stops at the workspace's max_files, or at the server's
// rename_max_directories (the directories the exclude setting leaves out
// counted apart, against the same number), refuses, the old name's
// (TOO_MANY_FILES), naming the first directory walked: what it left unread
// may use either. True, with *out, when it refuses.
static bool lsp_rename_unread(Lsp_Server *s, Lsp_Lookups *l, String path, String old_name, String new_name,
                              Lsp_Refusal *out) {
    // The projects' directories, none in another: D's file's first.
    Array<s64> ids = {};
    lsp_programs_of(s, path, &ids);
    Array<String> directories = {};
    lsp_rename_add_directory(s, &directories, lsp_rename_project(s, path));
    for (s64 i = 0; i < ids.count; i++) {
        const Lsp_Program *p = lsp_find_program(s, ids[i]);
        if (p) lsp_rename_add_directory(s, &directories, lsp_rename_project(s, p->main));
    }
    Scan_Result walked = {};
    walk_project(directories, s->workspace.folders, s->workspace.exclude, &s->workspace.places, s->workspace.cache,
                 s->workspace.max_files, s->rename_max_directories, &walked);
    String first_directory = directories[0];
    array_free(&directories);
    *out = {};
    out->new_name = new_name;
    if (walked.capped || walked.directories_capped) {
        out->kind = LSP_REFUSE_TOO_MANY_FILES;
        out->name = old_name;
        out->path = lsp_rename_file_name(s, os_fold_case(&s->scratch, first_directory), first_directory);
        out->most = walked.capped ? s->workspace.max_files : s->rename_max_directories;
        out->directories = !walked.capped;
        scan_result_free(&walked);
        array_free(&ids);
        return true;
    }

    // The files the answers' indexes list, and those they list as
    // unchecked, by key, and the same of the answers of the programs that
    // read D's file alone; the files of the workspace's programs that read
    // D's file, and of those that don't whose closure the scan knows.
    Table<bool> listed = {}, unchecked = {}, read = {}, branch = {}, readers = {}, others = {};
    Array<String> branch_paths = {};  // the paths of `branch`'s keys
    for (s64 i = 0; i < s->answers.count; i++) {
        const Lsp_Index *x = s->answers[i].index;
        if (!x) continue;
        bool reads = false;
        for (s64 k = 0; k < ids.count && !reads; k++) reads = ids[k] == s->answers[i].program;
        for (s64 f = 0; f < x->files.count; f++) {
            table_put(&listed, x->files[f].key, true);
            if (reads) table_put(&read, x->files[f].key, true);
        }
        for (s64 f = 0; f < x->unchecked_files.count; f++) {
            String key = os_fold_case(&s->scratch, x->unchecked_files[f].path);
            table_put(&unchecked, key, true);
            if (reads) {
                table_put(&branch, key, true);
                array_add(&branch_paths, x->unchecked_files[f].path);
            }
        }
    }
    for (s64 i = 0; i < s->workspace.programs.count; i++) {
        Lsp_Program *p = &s->workspace.programs[i];
        bool reads = false;
        for (s64 k = 0; k < ids.count && !reads; k++) reads = ids[k] == p->id;
        if (!reads && !lsp_rename_closure_known(s, p)) continue;
        for (s64 f = 0; f < p->files.count; f++) table_put(reads ? &readers : &others, p->files[f], true);
    }
    // The first use of each name in the files left, each file's text read
    // into an arena of its own, reset for the next.
    Lsp_Rename_Unread found[2] = {{{}, -1, LSP_REFUSE_NONE, {}}, {{}, -1, LSP_REFUSE_NONE, {}}};
    String names[2] = {old_name, new_name};
    Arena texts = arena_make();
    Table<bool> walked_keys = {};
    for (s64 i = 0; i < walked.files.count; i++) {
        // One a reader's #if branch not taken loads, which no reader's
        // index lists, no rule reads, though another program's index lists
        // it or only other programs hold it: one a reader's index lists
        // among its unchecked files, or one of a reader's closure, as the
        // scan has it, outside a reader's project (`#load "../lib/linux.rig";`
        // from another project walked, which its unchecked files leave out).
        const Scanned_File *f = walked.files[i];
        table_put(&walked_keys, f->key, true);
        bool if_only = !table_get(&read, f->key) && (table_get(&branch, f->key) || table_get(&readers, f->key));
        bool held = table_get(&listed, f->key) || (table_get(&others, f->key) && !table_get(&readers, f->key));
        if (held && !if_only) continue;
        arena_reset(&texts);
        lsp_rename_unread_file(s, l, &texts, f->key, f->path, if_only || table_get(&unchecked, f->key), names,
                               found);
    }
    // And a file of a reader's closure, as the scan has it, that the walk
    // didn't reach and no reader's index lists: one an #if branch not taken
    // loads from outside the projects walked (`#load "../plat/linux.rig";`),
    // which the index's unchecked files leave out too.
    for (s64 i = 0; i < ids.count; i++) {
        const Lsp_Program *p = lsp_find_program(s, ids[i]);
        for (s64 f = 0; p && f < p->files.count; f++) {
            String key = p->files.data[f];
            Scanned_File **file = table_get(&s->workspace.files, key);
            if (!file || !*file || table_get(&walked_keys, key) || table_get(&read, key)) continue;
            table_put(&walked_keys, key, true);
            arena_reset(&texts);
            lsp_rename_unread_file(s, l, &texts, key, (*file)->path, true, names, found);
        }
    }
    // And a reader's unchecked file the walk left out (`#load ".gen/x.rig";`,
    // a dot directory's), which the scan doesn't hold either.
    for (s64 i = 0; i < branch_paths.count; i++) {
        String key = os_fold_case(&s->scratch, branch_paths[i]);
        if (table_get(&walked_keys, key) || table_get(&read, key)) continue;
        table_put(&walked_keys, key, true);
        arena_reset(&texts);
        lsp_rename_unread_file(s, l, &texts, key, branch_paths[i], true, names, found);
    }
    array_free(&branch_paths);
    table_free(&walked_keys);
    array_free(&ids);
    arena_free(&texts);
    table_free(&listed);
    table_free(&unchecked);
    table_free(&read);
    table_free(&branch);
    table_free(&readers);
    table_free(&others);
    scan_result_free(&walked);
    s32 n = found[0].kind != LSP_REFUSE_NONE ? 0 : 1;
    if (found[n].kind == LSP_REFUSE_NONE) return false;
    out->kind = found[n].kind;
    out->name = names[n];
    if (found[n].kind == LSP_REFUSE_UNREADABLE) {
        out->path = found[n].where;
    } else {
        out->where = found[n].where;
    }
    return true;
}

// lsp_rename_answer's work, with `l` for the request's lookups.
static void lsp_rename_read(Lsp_Server *s, Lsp_Lookups *l, Lsp_Waiting *w, bool *done) {
    *done = true;
    // The document changed while the request waited (its version): the
    // place the editor meant may be elsewhere now.
    String path = {};
    if (lsp_path_from_uri(&s->scratch, w->uri, &path)) {
        String key = os_fold_case(&s->scratch, path);
        s64 d = lsp_document_of_key(s, key);
        if ((d >= 0 ? s->documents[d].version : -1) != w->document_version) {
            Lsp_Refusal r = {};
            r.kind = LSP_REFUSE_CHANGED;
            r.path = lsp_rename_file_name(s, key, path);
            lsp_rename_refuse(s, w->id, &r);
            return;
        }
    }
    // The place, in the text now: off a name nothing is renamed, and
    // nothing need wait.
    Lsp_Place place = {};
    place.uri = w->uri;
    if (!lsp_request_text(s, w->id, l, &place)) return;
    place.offset = place.end = lsp_offset(place.text, w->position, s->encoding, place.from_disk);
    s64 word_start = 0, word_end = 0;
    if (!lsp_rename_word(s, place.text, place.offset, &word_start, &word_end)) {
        lsp_send_null(s, w->id);
        return;
    }
    String word = string_slice(place.text, word_start, word_end - word_start);
    if (!lsp_rename_ready(s, l, w, place.path, word, done)) return;

    // D: what the name means, in the first of the file's programs that
    // links it (lsp_find_next's order: one whose #if branch there it didn't
    // take last). One no program links is predeclared, in an #if branch no
    // program here took, or nothing to rename (an error).
    Lsp_Finder finder = {};
    lsp_finder_begin(s, &place, &finder);
    Lsp_Found_Place found = {};
    bool named = false;
    while (!named && lsp_find_next(s, l, &place, true, &finder, &found)) {
        named = (found.hit.kind == LSP_HIT_REFERENCE || found.hit.kind == LSP_HIT_DECLARATION) &&
                found.start == word_start && found.end == word_end;
    }
    lsp_finder_end(&finder);
    Lsp_Refusal r = {};
    if (!named) {
        r.name = word;
        if (lsp_is_predeclared(word)) {
            r.kind = LSP_REFUSE_PREDECLARED_AT;
        } else if (lsp_rename_unchecked_everywhere(s, &place, word_start)) {
            r.kind = LSP_REFUSE_WRITTEN_IF;
            r.where = lsp_rename_where(s, l, place.key, place.path, place.text, word_start);
        }
        if (r.kind != LSP_REFUSE_NONE) {
            lsp_rename_refuse(s, w->id, &r);
        } else {
            lsp_send_null(s, w->id);
        }
        return;
    }
    const Lsp_Index *x = found.answer->index;
    s32 d = found.hit.declaration;
    const Lsp_Index_Declaration *decl = &x->declarations[d];
    String name = decl->name, key = x->files[decl->file].key, d_path = x->files[decl->file].path;
    s64 at = decl->at;

    // D itself: a library's or rig's own, main, or a #foreign procedure's
    // name that is its C function's too.
    Lsp_Rename_Hit refused = lsp_rename_place(x, d);
    if (refused.kind != LSP_REFUSE_NONE) {
        r.kind = refused.kind;
        r.name = name;
        if (refused.kind == LSP_REFUSE_READ_ONLY) r.owner = lsp_rename_owner(x, d);
        if (refused.kind == LSP_REFUSE_FOREIGN) r.owner = lsp_foreign_library(decl->display);
        lsp_rename_refuse(s, w->id, &r);
        return;
    }
    // A rename to the name it has changes nothing.
    if (w->has_new_name && string_eq(w->new_name, name)) {
        lsp_rename_edits(s, l, w, {}, name);
        return;
    }
    // D's file's programs, when it's another file: settled and fresh too.
    if (!string_eq(key, place.key) && !lsp_rename_ready(s, l, w, d_path, name, done)) return;

    // The programs that know D, each by its own id of it: its file's
    // programs, whose indexes now hold its text, D's name at the same
    // place in each. Declared in an #if branch every one of them left
    // unchecked, it is known to none.
    Array<s64> ids = {};
    lsp_programs_of(s, d_path, &ids);
    Array<Lsp_Rename_Program> programs = {};
    bool unchecked = true;
    for (s64 i = 0; i < ids.count; i++) {
        const Program_Answer *answer = lsp_program_answer(s, ids[i]);
        const Lsp_Index *xi = answer ? answer->index : nullptr;
        s32 file = xi ? lsp_index_file(xi, key) : -1;
        s32 di = file >= 0 ? lsp_declaration_named(xi, file, at) : -1;
        if (di < 0 || !string_eq(xi->declarations[di].name, name)) continue;
        unchecked = unchecked && lsp_unchecked_at(xi, file, at);
        array_add(&programs, Lsp_Rename_Program{answer, di, lsp_rename_texts(s, l, answer)});
    }
    array_free(&ids);
    // The places it edits, which no program of their files may read as
    // another declaration (lsp_rename_others), asked once D's findings
    // let it go on.
    Array<Lsp_Rename_Place> places = {};
    lsp_rename_places(programs, &places);
    Lsp_Rename_Found first = {};
    if (programs.count > 0 && unchecked) {
        r.kind = LSP_REFUSE_DECLARED_UNCHECKED;
        r.name = name;
        lsp_rename_refuse(s, w->id, &r);
    } else if (lsp_rename_first_finding(s, programs, name, true, &first)) {
        // The old name written where no check vouches for it.
        r = lsp_rename_refusal(s, l, first.program, &first.hit, name, w->new_name);
        lsp_rename_refuse(s, w->id, &r);
    } else if (!lsp_rename_others(s, l, w, programs, places, name, done)) {
        // Another program of a file it edits: waited for, or refused.
    } else {
        // The project's files no check read (lsp_rename_unread), walked
        // once nothing is waited for, when D's name can mean it in any of
        // them: the old name written there refuses at once; the new name,
        // in its place among the clashes below.
        Lsp_Refusal unread = {};
        bool unread_use = lsp_rename_region(x, d).file < 0 &&
                          lsp_rename_unread(s, l, d_path, name, w->new_name, &unread);
        bool new_name_unread = unread_use && w->has_new_name && string_eq(unread.name, w->new_name);
        if (unread_use && !new_name_unread) {
            lsp_rename_refuse(s, w->id, &unread);
        } else if (!w->has_new_name) {
            Json_Writer jw = {};
            lsp_begin_answer(&jw, w->id);
            json_write_key(&jw, str("result"));
            lsp_write_prepare_rename(&jw, lsp_position(place.text, word_start, s->encoding, place.from_disk),
                                     lsp_position(place.text, word_end, s->encoding, place.from_disk), word);
            json_end_object(&jw);
            lsp_send_writer(s, &jw);
        } else {
            // The new name's clashes in each program, Decision 6's order:
            // in D's scope or among its members (or main made), in any
            // program; then written where no check knows what it means, in
            // an #if branch, then in a file no check read; then a name the
            // rename would make mean another declaration.
            Lsp_Rename_Found clash = {};
            clash.hit.kind = LSP_REFUSE_NONE;
            for (s64 i = 0; i < programs.count; i++) {
                const Lsp_Rename_Program *p = &programs.data[i];
                Lsp_Rename_Hit hit =
                    lsp_rename_clash(&s->scratch, p->answer->index, p->declaration, w->new_name, p->texts);
                bool first_rules =
                    hit.kind == LSP_REFUSE_MAIN || hit.kind == LSP_REFUSE_SCOPE || hit.kind == LSP_REFUSE_MEMBER;
                bool first_rule = clash.hit.kind == LSP_REFUSE_MAIN || clash.hit.kind == LSP_REFUSE_SCOPE ||
                                  clash.hit.kind == LSP_REFUSE_MEMBER;
                bool better = clash.hit.kind == LSP_REFUSE_NONE || (first_rules && !first_rule);
                if (hit.kind != LSP_REFUSE_NONE && better) clash = {p, hit};
            }
            bool first_rule = clash.hit.kind == LSP_REFUSE_MAIN || clash.hit.kind == LSP_REFUSE_SCOPE ||
                              clash.hit.kind == LSP_REFUSE_MEMBER;
            if (first_rule) {
                r = lsp_rename_refusal(s, l, clash.program, &clash.hit, name, w->new_name);
            } else if (lsp_rename_first_finding(s, programs, w->new_name, false, &first)) {
                r = lsp_rename_refusal(s, l, first.program, &first.hit, w->new_name, w->new_name);
            } else if (new_name_unread) {
                r = unread;
            } else if (clash.hit.kind != LSP_REFUSE_NONE) {
                r = lsp_rename_refusal(s, l, clash.program, &clash.hit, name, w->new_name);
            }
            if (r.kind != LSP_REFUSE_NONE) {
                lsp_rename_refuse(s, w->id, &r);
            } else {
                lsp_rename_edits(s, l, w, places, name);
            }
        }
    }
    array_free(&places);
    array_free(&programs);
}

// Answers the rename or prepareRename `w` when it can be now, *done true;
// else asks for the checks it waits for, if any, *done false (design,
// section 5, and the header's last paragraph).
static void lsp_rename_answer(Lsp_Server *s, Lsp_Waiting *w, bool *done) {
    Lsp_Lookups l = {};
    lsp_rename_read(s, &l, w, done);
    lsp_lookups_free(&l);
}

// prepareRename's and rename's start: the params read, a rename's new name
// checked at once (lsp_rename_name), as no check changes what it says;
// then the request is answered at once when what it reads is settled, else
// kept, waiting (Lsp_Server.waiting), for the loop to answer
// (lsp_answer_waiting). An error for params with no textDocument's uri, no
// position of whole numbers or, for a rename, no string newName:
//
//   textDocument/prepareRename's params need a textDocument with a uri and a position
//   textDocument/rename's params need a textDocument with a uri, a position and a newName
static void lsp_rename_request(Lsp_Server *s, const Json *id, String method, const Json *params, bool rename) {
    String uri = {}, new_name = {};
    Lsp_Position position = {};
    bool right = json_string(json_get(json_get(params, "textDocument"), "uri"), &uri) &&
                 lsp_json_position(json_get(params, "position"), &position);
    if (rename) right = right && json_string(json_get(params, "newName"), &new_name);
    if (!right) {
        lsp_send_error(s, id, LSP_INVALID_PARAMS,
                       string_printf(&s->scratch, STR_FMT "'s params need a textDocument with a uri%s",
                                     STR_ARG(method), rename ? ", a position and a newName" : " and a position"));
        return;
    }
    Lsp_Refusal r = {};
    r.kind = rename ? lsp_rename_name(new_name) : LSP_REFUSE_NONE;
    r.new_name = new_name;
    if (r.kind != LSP_REFUSE_NONE) {
        lsp_rename_refuse(s, id, &r);
        return;
    }
    // Kept as rig/idle's id is (lsp_request), with what the request asks,
    // in an arena of its own: the message's scratch arena goes after it.
    Lsp_Waiting w = {};
    w.id = arena_new<Json>(&w.arena);
    w.id->kind = id->kind;
    w.id->text = string_copy(&w.arena, id->text);
    w.uri = string_copy(&w.arena, uri);
    w.new_name = string_copy(&w.arena, new_name);
    w.position = position;
    w.has_new_name = rename;
    w.document_version = -1;
    String path = {};
    if (lsp_path_from_uri(&s->scratch, uri, &path)) {
        s64 d = lsp_document_of_path(s, path);
        if (d >= 0) w.document_version = s->documents[d].version;
    }
    // It waits for at most a check's pause and its time limit, as one asked
    // for as it came would take, whatever the settings say meanwhile.
    w.wait = s->settings.check_delay + s->settings.check_timeout;
    w.deadline = s->settings.check_timeout > 0 ? s->now + w.wait : -1;
    bool done = false;
    lsp_rename_answer(s, &w, &done);
    if (done) {
        lsp_waiting_free(&w);
    } else {
        array_add(&s->waiting, w);
    }
}

// textDocument/prepareRename (design, section 5): on a name the project
// owns, its range and the name, which the editor's box shows; on one it
// won't rename, an error saying why, at once, before a new name is typed;
// null off a name. lsp_rename_read says what is refused.
static void lsp_prepare_rename(Lsp_Server *s, const Json *id, const Json *params) {
    lsp_rename_request(s, id, str("textDocument/prepareRename"), params, false);
}

// textDocument/rename (design, section 5): a WorkspaceEdit that renames the
// declaration and every use of it, or an error saying why it won't
// (lsp_rename_read).
static void lsp_rename(Lsp_Server *s, const Json *id, const Json *params) {
    lsp_rename_request(s, id, str("textDocument/rename"), params, true);
}

// Answers each rename that waits and can be answered now
// (lsp_rename_answer), in the order they came, the others kept in theirs.
static void lsp_answer_waiting(Lsp_Server *s) {
    s64 kept = 0;
    for (s64 i = 0; i < s->waiting.count; i++) {
        bool done = false;
        lsp_rename_answer(s, &s->waiting[i], &done);
        if (done) {
            lsp_waiting_free(&s->waiting[i]);
        } else {
            s->waiting[kept++] = s->waiting[i];
        }
    }
    s->waiting.count = kept;
    arena_reset(&s->scratch);
}

// Answers the renames that wait whose id is `id` ($/cancelRequest's), or
// every one for a null `id` (shutdown), with the protocol's
// RequestCancelled, and forgets them.
static void lsp_cancel_waiting(Lsp_Server *s, const Json *id) {
    s64 kept = 0;
    for (s64 i = 0; i < s->waiting.count; i++) {
        Lsp_Waiting *w = &s->waiting[i];
        if (id && !(w->id->kind == id->kind && string_eq(w->id->text, id->text))) {
            s->waiting[kept++] = *w;
            continue;
        }
        lsp_send_error(s, w->id, LSP_REQUEST_CANCELLED, str("the rename was cancelled"));
        lsp_waiting_free(w);
    }
    s->waiting.count = kept;
}

// ---------------------------------------------------------------------------
// Requests and notifications

static const char *lsp_encoding_name(Lsp_Encoding e) {
    return e == LSP_UTF8 ? "utf-8" : "utf-16";
}

// Whether a client's list of MarkupKinds, `formats` (a hover's
// contentFormat, a completion item's documentationFormat), asks for
// Markdown: the list is in its order of preference, so the first of
// markdown and plaintext it holds decides, any other it lists aside. Plain
// text, which every client takes, without one.
static bool lsp_prefers_markdown(const Json *formats) {
    for (s64 i = 0; formats && formats->kind == JSON_ARRAY && i < formats->count; i++) {
        String name = {};
        if (!json_string(formats->items[i], &name)) continue;
        if (string_eq(name, str("markdown")) || string_eq(name, str("plaintext"))) {
            return string_eq(name, str("markdown"));
        }
    }
    return false;
}

// initialize: the client's capabilities, its folders and its settings
// taken, and the server's capabilities answered.
static void lsp_initialize(Lsp_Server *s, const Json *id, const Json *params) {
    if (!params || params->kind != JSON_OBJECT) {
        lsp_send_error(s, id, LSP_INVALID_PARAMS, str("initialize's params must be an object"));
        return;
    }
    const Json *capabilities = json_get(params, "capabilities");
    // UTF-8 when the client lists it among the encodings it can take, in
    // any place: the protocol has the server pick.
    s->encoding = LSP_UTF16;
    const Json *encodings = json_get(json_get(capabilities, "general"), "positionEncodings");
    for (s64 i = 0; encodings && encodings->kind == JSON_ARRAY && i < encodings->count; i++) {
        String name = {};
        if (json_string(encodings->items[i], &name) && string_eq(name, str("utf-8"))) s->encoding = LSP_UTF8;
    }
    bool watch = false;
    json_bool(json_get(json_get(json_get(capabilities, "workspace"), "didChangeWatchedFiles"), "dynamicRegistration"),
              &watch);
    s->watch_files = watch;
    // Related lines as related information, when the client shows them;
    // else in the message (lsp_diagnostics.h).
    bool related = false;
    json_bool(json_get(json_get(json_get(capabilities, "textDocument"), "publishDiagnostics"), "relatedInformation"),
              &related);
    s->related_information = related;
    // A hover, and a completion item's documentation, as Markdown when the
    // client prefers it (lsp_prefers_markdown); else plain text.
    const Json *text_document = json_get(capabilities, "textDocument");
    s->hover_markdown = lsp_prefers_markdown(json_get(json_get(text_document, "hover"), "contentFormat"));
    s->completion_markdown = lsp_prefers_markdown(
        json_get(json_get(json_get(text_document, "completion"), "completionItem"), "documentationFormat"));
    // A signature's documentation the same way; its parameters as offsets
    // into its label when the client takes them, else as their texts.
    const Json *signature = json_get(json_get(text_document, "signatureHelp"), "signatureInformation");
    s->signature_markdown = lsp_prefers_markdown(json_get(signature, "documentationFormat"));
    bool offsets = false;
    json_bool(json_get(json_get(signature, "parameterInformation"), "labelOffsetSupport"), &offsets);
    s->label_offsets = offsets;
    // Whether the client can be asked to show its inlay hints again.
    bool refresh = false;
    json_bool(json_get(json_get(json_get(capabilities, "workspace"), "inlayHint"), "refreshSupport"), &refresh);
    s->inlay_refresh = refresh;
    // A file's symbols as a tree when the client takes one; else a list.
    bool hierarchical = false;
    json_bool(json_get(json_get(json_get(capabilities, "textDocument"), "documentSymbol"),
                       "hierarchicalDocumentSymbolSupport"),
              &hierarchical);
    s->hierarchical_symbols = hierarchical;
    // Rename: prepareRename when the client asks it first, so that it says
    // why it won't before the new name is typed; a rename's edits with each
    // file's version when the client takes them, so that it refuses an edit
    // of an open document that changed since.
    bool prepare = false, document_changes = false;
    json_bool(json_get(json_get(text_document, "rename"), "prepareSupport"), &prepare);
    json_bool(json_get(json_get(json_get(capabilities, "workspace"), "workspaceEdit"), "documentChanges"),
              &document_changes);
    s->rename_prepare = prepare;
    s->document_changes = document_changes;

    String client = {}, client_version = {};
    json_string(json_get(json_get(params, "clientInfo"), "name"), &client);
    json_string(json_get(json_get(params, "clientInfo"), "version"), &client_version);
    lsp_log(s, string_printf(&s->scratch, "initialized%s" STR_FMT "%s" STR_FMT ": positions in %s", client.count ? " by " : "",
                             STR_ARG(client), client_version.count ? " " : "", STR_ARG(client_version),
                             lsp_encoding_name(s->encoding)));

    // The folders: workspaceFolders, which replaces rootUri, when the
    // client gives them; else rootUri's, when it isn't null.
    Array<String> folders = {};
    const Json *workspace_folders = json_get(params, "workspaceFolders");
    String uri = {}, path = {};
    if (workspace_folders && workspace_folders->kind == JSON_ARRAY) {
        for (s64 i = 0; i < workspace_folders->count; i++) {
            if (json_string(json_get(workspace_folders->items[i], "uri"), &uri) && lsp_folder_path(s, uri, &path)) {
                array_add(&folders, path);
            }
        }
    } else if (json_string(json_get(params, "rootUri"), &uri) && lsp_folder_path(s, uri, &path)) {
        array_add(&folders, path);
    }
    lsp_set_folders(s, folders);
    array_free(&folders);
    lsp_read_settings(s, json_get(params, "initializationOptions"));
    lsp_log(s, string_printf(&s->scratch, "runCompileTimeCode %s", s->settings.run_compile_time_code ? "true" : "false"));
    s->state = LSP_RUNNING;

    Json_Writer w = {};
    lsp_begin_answer(&w, id);
    json_write_key(&w, str("result"));
    json_begin_object(&w);
    json_write_key(&w, str("capabilities"));
    json_begin_object(&w);
    json_write_key(&w, str("positionEncoding"));
    json_write_string(&w, str(lsp_encoding_name(s->encoding)));
    // Documents: opened and closed, changed by incremental edits (2), and
    // saved, without their text, which the server has already.
    json_write_key(&w, str("textDocumentSync"));
    json_begin_object(&w);
    json_write_key(&w, str("openClose"));
    json_write_bool(&w, true);
    json_write_key(&w, str("change"));
    json_write_s64(&w, 2);
    json_write_key(&w, str("save"));
    json_begin_object(&w);
    json_write_key(&w, str("includeText"));
    json_write_bool(&w, false);
    json_end_object(&w);
    json_end_object(&w);
    // The questions about the code it answers.
    json_write_key(&w, str("hoverProvider"));
    json_write_bool(&w, true);
    json_write_key(&w, str("definitionProvider"));
    json_write_bool(&w, true);
    json_write_key(&w, str("typeDefinitionProvider"));
    json_write_bool(&w, true);
    json_write_key(&w, str("referencesProvider"));
    json_write_bool(&w, true);
    json_write_key(&w, str("documentHighlightProvider"));
    json_write_bool(&w, true);
    json_write_key(&w, str("documentSymbolProvider"));
    json_write_bool(&w, true);
    json_write_key(&w, str("workspaceSymbolProvider"));
    json_write_bool(&w, true);
    // Completion, asked again as a `.` or a '#' is typed, each item's
    // documentation given only once it's picked (completionItem/resolve).
    json_write_key(&w, str("completionProvider"));
    json_begin_object(&w);
    json_write_key(&w, str("triggerCharacters"));
    json_begin_array(&w);
    json_write_string(&w, str("."));
    json_write_string(&w, str("#"));
    json_end_array(&w);
    json_write_key(&w, str("resolveProvider"));
    json_write_bool(&w, true);
    json_end_object(&w);
    // Signature help, asked as a call's '(' or a ',' is typed, and asked
    // again, while it shows, as a ')' is, which may close the call.
    json_write_key(&w, str("signatureHelpProvider"));
    json_begin_object(&w);
    json_write_key(&w, str("triggerCharacters"));
    json_begin_array(&w);
    json_write_string(&w, str("("));
    json_write_string(&w, str(","));
    json_end_array(&w);
    json_write_key(&w, str("retriggerCharacters"));
    json_begin_array(&w);
    json_write_string(&w, str(")"));
    json_end_array(&w);
    json_end_object(&w);
    // Inlay hints, the types of := declarations, asked for again after
    // each check when the client can be asked (lsp_refresh_inlay_hints).
    json_write_key(&w, str("inlayHintProvider"));
    json_write_bool(&w, true);
    // Rename, with prepareRename to a client that asks it first.
    json_write_key(&w, str("renameProvider"));
    if (s->rename_prepare) {
        json_begin_object(&w);
        json_write_key(&w, str("prepareProvider"));
        json_write_bool(&w, true);
        json_end_object(&w);
    } else {
        json_write_bool(&w, true);
    }
    json_write_key(&w, str("workspace"));
    json_begin_object(&w);
    json_write_key(&w, str("workspaceFolders"));
    json_begin_object(&w);
    json_write_key(&w, str("supported"));
    json_write_bool(&w, true);
    json_write_key(&w, str("changeNotifications"));
    json_write_bool(&w, true);
    json_end_object(&w);
    json_end_object(&w);
    json_end_object(&w);
    json_write_key(&w, str("serverInfo"));
    json_begin_object(&w);
    json_write_key(&w, str("name"));
    json_write_string(&w, str("rig lsp"));
    json_write_key(&w, str("version"));
    json_write_string(&w, build_stamp().version);
    json_end_object(&w);
    json_end_object(&w);
    json_end_object(&w);
    lsp_send_writer(s, &w);
}

// A request: answered at once, every one but rig/idle, whose id is kept
// until the loop answers it (lsp_answer_idle), at once too when nothing
// runs or waits, and a rename or a prepareRename that waits for the checks
// of what it reads (lsp_rename_answer), which the loop answers once they've
// ended.
static void lsp_request(Lsp_Server *s, const Json *id, String method, const Json *params) {
    if (s->state == LSP_STARTING) {
        if (string_eq(method, str("initialize"))) {
            lsp_initialize(s, id, params);
        } else {
            lsp_send_error(s, id, LSP_SERVER_NOT_INITIALIZED, str("rig lsp isn't initialized yet"));
        }
        return;
    }
    if (s->state == LSP_SHUT_DOWN) {
        lsp_send_error(s, id, LSP_INVALID_REQUEST, str("rig lsp is shut down"));
        return;
    }
    if (string_eq(method, str("initialize"))) {
        lsp_send_error(s, id, LSP_INVALID_REQUEST, str("rig lsp is initialized already"));
    } else if (string_eq(method, str("shutdown"))) {
        // What waits for the checks is answered first: no check is asked
        // for after shutdown, and the client is about to go.
        lsp_cancel_waiting(s, nullptr);
        s->state = LSP_SHUT_DOWN;
        Json_Writer w = {};
        lsp_begin_answer(&w, id);
        json_write_key(&w, str("result"));
        json_write_null(&w);
        json_end_object(&w);
        lsp_send_writer(s, &w);
    } else if (string_eq(method, str("rig/idle"))) {
        // The id, a number or a string (lsp_handle), outlives the message's
        // scratch arena: copied into an arena of its own, its text as it
        // came (lsp_begin_answer). A second rig/idle can't come while one
        // waits: the loop holds it.
        s->idle_id = arena_new<Json>(&s->idle_arena);
        s->idle_id->kind = id->kind;
        s->idle_id->text = string_copy(&s->idle_arena, id->text);
    } else if (string_eq(method, str("textDocument/hover"))) {
        lsp_hover(s, id, params);
    } else if (string_eq(method, str("textDocument/definition"))) {
        lsp_definition(s, id, params);
    } else if (string_eq(method, str("textDocument/typeDefinition"))) {
        lsp_type_definition_request(s, id, params);
    } else if (string_eq(method, str("textDocument/references"))) {
        lsp_references(s, id, params);
    } else if (string_eq(method, str("textDocument/documentHighlight"))) {
        lsp_document_highlight(s, id, params);
    } else if (string_eq(method, str("textDocument/documentSymbol"))) {
        lsp_document_symbol(s, id, params);
    } else if (string_eq(method, str("workspace/symbol"))) {
        lsp_workspace_symbol(s, id, params);
    } else if (string_eq(method, str("textDocument/completion"))) {
        lsp_completion(s, id, params);
    } else if (string_eq(method, str("completionItem/resolve"))) {
        lsp_completion_resolve(s, id, params);
    } else if (string_eq(method, str("textDocument/signatureHelp"))) {
        lsp_signature_help(s, id, params);
    } else if (string_eq(method, str("textDocument/inlayHint"))) {
        lsp_inlay_hints(s, id, params);
    } else if (string_eq(method, str("textDocument/prepareRename"))) {
        lsp_prepare_rename(s, id, params);
    } else if (string_eq(method, str("textDocument/rename"))) {
        lsp_rename(s, id, params);
    } else {
        lsp_send_error(s, id, LSP_METHOD_NOT_FOUND,
                       string_printf(&s->scratch, "unknown method '" STR_FMT "'", STR_ARG(method)));
    }
}

// Asks the client to watch the workspace's .rig files and rig.lock files
// (workspace/didChangeWatchedFiles), every change of them; and every
// path's making and deleting (kind 5: WatchKind's Create 1 and Delete 4),
// for the directories: an editor tells of a directory made, deleted or
// renamed, not of each file in it, and only to a watcher whose glob matches
// the directory's own path (VS Code's do so), which neither of the others'
// does.
static void lsp_watch_files(Lsp_Server *s) {
    Json_Writer w = {};
    json_begin_object(&w);
    json_write_key(&w, str("jsonrpc"));
    json_write_string(&w, str("2.0"));
    json_write_key(&w, str("id"));
    json_write_string(&w, str("rig/watch"));
    json_write_key(&w, str("method"));
    json_write_string(&w, str("client/registerCapability"));
    json_write_key(&w, str("params"));
    json_begin_object(&w);
    json_write_key(&w, str("registrations"));
    json_begin_array(&w);
    json_begin_object(&w);
    json_write_key(&w, str("id"));
    json_write_string(&w, str("rig/watch"));
    json_write_key(&w, str("method"));
    json_write_string(&w, str("workspace/didChangeWatchedFiles"));
    json_write_key(&w, str("registerOptions"));
    json_begin_object(&w);
    json_write_key(&w, str("watchers"));
    json_begin_array(&w);
    const char *globs[] = {"**/*.rig", "**/rig.lock", "**/*"};
    for (const char *glob : globs) {
        json_begin_object(&w);
        json_write_key(&w, str("globPattern"));
        json_write_string(&w, str(glob));
        if (string_eq(str(glob), str("**/*"))) {
            json_write_key(&w, str("kind"));
            json_write_s64(&w, 5);
        }
        json_end_object(&w);
    }
    json_end_array(&w);
    json_end_object(&w);
    json_end_object(&w);
    json_end_array(&w);
    json_end_object(&w);
    json_end_object(&w);
    lsp_send_writer(s, &w);
}

// initialized: the client is ready for the server's own requests. The
// server asks it to watch files, when it can be asked, and starts the
// workspace's scan.
static void lsp_initialized(Lsp_Server *s) {
    if (s->initialized) return;
    s->initialized = true;
    if (s->watch_files) lsp_watch_files(s);
    lsp_start_scan(s);
}

// The open document named `uri`, or -1.
static s64 lsp_document_index(Lsp_Server *s, String uri) {
    for (s64 i = 0; i < s->documents.count; i++) {
        if (string_eq(s->documents[i].uri, uri)) return i;
    }
    return -1;
}

// A notification whose params aren't as the protocol has them: dropped,
// and said.
static void lsp_dropped(Lsp_Server *s, String method, const char *why) {
    lsp_log(s, string_printf(&s->scratch, "dropped " STR_FMT ": %s", STR_ARG(method), why));
}

// `text` without a UTF-8 byte-order mark at its start, which the compiler
// skips (and an editor drops from a file it opens).
static String lsp_without_mark(String text) {
    bool mark = text.count >= 3 && text.data[0] == 0xEF && text.data[1] == 0xBB && text.data[2] == 0xBF;
    return mark ? string_slice(text, 3, text.count - 3) : text;
}

// Whether a program reads the same from `x` as from `y`, the texts of one
// file: the same bytes, but for a byte-order mark at the start of either.
static bool lsp_same_source(String x, String y) {
    return string_eq(lsp_without_mark(x), lsp_without_mark(y));
}

// The edit that makes `to` of `from`, two texts of one file that differ:
// of the byte-order mark alone, its 3 bytes dropped or added, when that is
// all they differ by, so every other offset maps through it; else of all
// of `from`, through which nothing maps but an empty range at its end,
// which no replaced byte follows: that one moves to the end of `to`.
static Lsp_Edit lsp_edit_of_text(String from, String to) {
    if (!lsp_same_source(from, to)) return Lsp_Edit{0, from.count, to.count};
    return lsp_without_mark(from).count < from.count ? Lsp_Edit{0, 3, 0} : Lsp_Edit{0, 0, 3};
}

// textDocument/didOpen: the document and its text, kept until its
// didClose, with a serial of its own (Lsp_Document.serial) and its text's
// hash. When its text is the disk's but for a byte-order mark (an editor
// drops one as it reads the file), the hash is the disk's text's, and the
// mark's removal its first edit: an index that read the disk counts the
// mark's bytes in its offsets. A document opened again, which the client
// shouldn't do, gets the new text, recorded as an edit (lsp_edit_of_text)
// when it differs. A file's text is scanned in place of the file's, and
// the programs worked out again: a document the scan doesn't hold is a
// program of its own while it's open. Its programs are checked with its
// text, unless it's what they read already: the file's on the disk, or the
// text it held when it was open already. When its file's diagnostics were
// published under another URI, they move to its own.
static void lsp_did_open(Lsp_Server *s, String method, const Json *params) {
    const Json *document = json_get(params, "textDocument");
    String uri = {}, text = {};
    s64 version = 0;
    if (!json_string(json_get(document, "uri"), &uri) || !json_s64(json_get(document, "version"), &version) ||
        !json_string(json_get(document, "text"), &text)) {
        lsp_dropped(s, method, "its params need a textDocument with a uri, a version and a text");
        return;
    }
    s64 index = lsp_document_index(s, uri);
    bool same = false;
    if (index < 0) {
        Lsp_Document d = {};
        String path = {}, disk = {};
        lsp_path_from_uri(&s->scratch, uri, &path);  // none for a URI that isn't a file's
        same = path.count && os_read_file(&s->scratch, path, &disk) && lsp_same_source(disk, text);
        lsp_document_name(&d, uri, path);
        d.serial = ++s->last_serial;
        d.open_hash = hash_string(text);
        if (same && !string_eq(disk, text)) {
            d.open_hash = hash_string(disk);
            array_add(&d.edits, lsp_edit_of_text(disk, text));
        }
        array_add(&s->documents, d);
        index = s->documents.count - 1;
    } else {
        String old = {s->documents[index].text.data, s->documents[index].text.count};
        same = lsp_same_source(old, text);
        if (!string_eq(old, text)) array_add(&s->documents[index].edits, lsp_edit_of_text(old, text));
    }
    Lsp_Document *d = &s->documents[index];
    d->version = version;
    d->text.count = 0;
    array_reserve(&d->text, text.count);
    if (text.count) memcpy(d->text.data, text.data, (size_t)text.count);
    d->text.count = text.count;
    if (d->path.count) workspace_rescan_file(&s->workspace, d->path, text, true);
    lsp_update_programs(s);
    if (!same) lsp_request_edited(s, s->documents[index].path, {});
    // A file whose diagnostics were published under another URI than the
    // document's (another spelling of its path) is published again under
    // the document's, its version with it, and none sent to the other.
    d = &s->documents[index];
    String key = d->path.count ? os_fold_case(&s->scratch, d->path) : String{};
    s64 published = key.count ? lsp_published_index(s, key) : -1;
    if (published >= 0 && !string_eq(s->published[published].uri, d->uri)) {
        Array<String> keys = {};
        array_add(&keys, key);
        lsp_publish_files(s, keys);
        array_free(&keys);
    }
}

// textDocument/didChange: the document's edits, applied in order. One that
// isn't right is said, and it and the ones after it are dropped: the
// document's text may differ from the editor's then, until it's opened
// again. Its programs are checked after the pause; its text is scanned
// again once a check is due (lsp_run_checks).
static void lsp_did_change(Lsp_Server *s, String method, const Json *params) {
    const Json *document = json_get(params, "textDocument");
    const Json *changes = json_get(params, "contentChanges");
    String uri = {};
    s64 version = 0;
    if (!json_string(json_get(document, "uri"), &uri) || !json_s64(json_get(document, "version"), &version) ||
        !changes || changes->kind != JSON_ARRAY) {
        lsp_dropped(s, method, "its params need a textDocument with a uri and a version, and contentChanges");
        return;
    }
    s64 index = lsp_document_index(s, uri);
    if (index < 0) {
        lsp_log(s, string_printf(&s->scratch, "dropped " STR_FMT " of " STR_FMT ", which isn't open", STR_ARG(method),
                                 STR_ARG(uri)));
        return;
    }
    Lsp_Document *d = &s->documents[index];
    d->version = version;
    for (s64 i = 0; i < changes->count; i++) {
        String why = {};
        if (!lsp_document_change(d, changes->items[i], s->encoding, &why)) {
            lsp_log(s, string_printf(&s->scratch,
                                     "dropped change %lld of " STR_FMT " and the ones after it: " STR_FMT
                                     "; its text may now differ from the editor's",
                                     (long long)(i + 1), STR_ARG(uri), STR_ARG(why)));
            break;
        }
    }
    // With no check to come, as with the check setting off, the edits
    // would pile up until one answers.
    lsp_forget_edits(s, d);
    if (d->path.count) s->texts_changed = true;
    lsp_request_edited(s, d->path, {});
}

// textDocument/didClose: the document forgotten, the others kept in the
// order they were opened. Its file is scanned again from the disk, which
// holds what the editor saved, and the programs worked out again. The
// programs it belonged to, and belongs to now, are checked with the file,
// unless it holds the very bytes the document held: the offsets of an
// index that read the document's text don't hold in a file that differs
// from it by a byte-order mark alone, which the compiler skips, and a
// closed file has no edits to map them through.
static void lsp_did_close(Lsp_Server *s, String method, const Json *params) {
    String uri = {};
    if (!json_string(json_get(json_get(params, "textDocument"), "uri"), &uri)) {
        lsp_dropped(s, method, "its params need a textDocument with a uri");
        return;
    }
    s64 index = lsp_document_index(s, uri);
    if (index < 0) {
        lsp_log(s, string_printf(&s->scratch, "dropped " STR_FMT " of " STR_FMT ", which isn't open", STR_ARG(method),
                                 STR_ARG(uri)));
        return;
    }
    String path = string_copy(&s->scratch, s->documents[index].path);
    String disk = {};
    bool same = path.count && os_read_file(&s->scratch, path, &disk) &&
                string_eq(disk, String{s->documents[index].text.data, s->documents[index].text.count});
    Array<s64> before = {};
    if (path.count) lsp_programs_of(s, path, &before);
    lsp_document_free(&s->documents[index]);
    s64 after = s->documents.count - index - 1;
    if (after > 0) {
        memmove(s->documents.data + index, s->documents.data + index + 1, (size_t)after * sizeof(Lsp_Document));
    }
    s->documents.count--;
    if (path.count) lsp_rescan_from_disk(s, path);
    lsp_update_programs(s);
    if (!same) lsp_request_edited(s, path, before);
    array_free(&before);
}

// textDocument/didSave: with the check setting onSave, the document's
// programs are checked now; with onType its edits have asked already.
static void lsp_did_save(Lsp_Server *s, String method, const Json *params) {
    String uri = {}, path = {};
    if (!json_string(json_get(json_get(params, "textDocument"), "uri"), &uri)) {
        lsp_dropped(s, method, "its params need a textDocument with a uri");
        return;
    }
    if (s->settings.check != LSP_CHECK_ON_SAVE || !lsp_path_from_uri(&s->scratch, uri, &path)) return;
    Array<s64> ids = {};
    lsp_programs_of(s, path, &ids);
    lsp_request_checks(s, ids, s->now, 0);
    array_free(&ids);
}

// workspace/didChangeConfiguration: the settings again, from the rig
// section (VS Code sends the section its client names in
// synchronize.configurationSection). A change with no rig section changes
// nothing. A new exclude setting has the folders scanned again; any other
// change works the programs out again (the main setting's). When
// runCompileTimeCode changes (the editor trusts the workspace now, or
// doesn't any more), or the check setting turns on, every program is checked
// now, each check's end publishing again what it finds. When the check
// setting turns off, the checks asked for are dropped (a check that runs ends
// as it would), and every file's diagnostics are cleared. When
// runCompileTimeCode turns false, the checks that run are stopped, whatever
// the check setting: they run the compile-time code the editor says not to
// (issue #347). What one that has ended already found is dropped
// (lsp_checked).
static void lsp_did_change_configuration(Lsp_Server *s, const Json *params) {
    bool ran = s->settings.run_compile_time_code;
    bool checked = s->settings.check != LSP_CHECK_OFF;
    if (lsp_read_settings(s, json_get(json_get(params, "settings"), "rig")) && s->initialized) {
        lsp_start_scan(s);
    } else {
        lsp_update_programs(s);
    }
    if (ran && !s->settings.run_compile_time_code) {
        // Asking for a program again stops its check.
        for (s64 i = 0; i < s->runs.count; i++) checks_request(&s->checks, s->runs[i]->program, s->now, 1);
    }
    if (s->settings.check == LSP_CHECK_OFF) {
        checks_cancel_waiting(&s->checks);
        if (checked) lsp_clear_published(s);
    }
    if (ran != s->settings.run_compile_time_code || (!checked && s->settings.check != LSP_CHECK_OFF)) {
        lsp_request_all(s);
    }
}

// workspace/didChangeWatchedFiles: paths made, changed or deleted on the
// disk, read again from it as one batch (lsp_files_changed). While a scan
// or a walk runs, they're read again once its result is in. An open .rig
// file asks for nothing: its text, not the disk's, is what its checks read,
// so a check would give what the last one gave (and an editor tells of its
// own saves, which would stop the check the save asked for). Neither does
// a path that changes nothing of the workspace's: a file that isn't a .rig
// file or a rig.lock, made or changed, or one where the workspace holds
// nothing.
static void lsp_did_change_watched_files(Lsp_Server *s, String method, const Json *params) {
    const Json *changes = json_get(params, "changes");
    if (!changes || changes->kind != JSON_ARRAY) {
        lsp_dropped(s, method, "its params need a list of changes");
        return;
    }
    Array<String> paths = {};
    for (s64 i = 0; i < changes->count; i++) {
        String uri = {}, path = {};
        if (!json_string(json_get(changes->items[i], "uri"), &uri) || !lsp_path_from_uri(&s->scratch, uri, &path)) {
            continue;
        }
        if (s->scanning) {
            array_add(&s->changed, string_copy(&s->changed_arena, path));
        } else {
            array_add(&paths, path);
        }
    }
    if (paths.count) lsp_files_changed(s, paths);
    array_free(&paths);
}

// workspace/didChangeWorkspaceFolders: the folders removed, then the ones
// added, after the others; then scanned again.
static void lsp_did_change_workspace_folders(Lsp_Server *s, String method, const Json *params) {
    const Json *event = json_get(params, "event");
    const Json *added = json_get(event, "added");
    const Json *removed = json_get(event, "removed");
    if (!added || added->kind != JSON_ARRAY || !removed || removed->kind != JSON_ARRAY) {
        lsp_dropped(s, method, "its params need an event with added and removed folders");
        return;
    }
    Array<String> gone = {}, folders = {};
    String uri = {}, path = {};
    for (s64 i = 0; i < removed->count; i++) {
        if (json_string(json_get(removed->items[i], "uri"), &uri) && lsp_folder_path(s, uri, &path)) {
            array_add(&gone, path);
        }
    }
    for (s64 i = 0; i < s->folders.count; i++) {
        bool keep = true;
        for (s64 k = 0; k < gone.count && keep; k++) keep = !lsp_same_path(&s->scratch, s->folders[i], gone[k]);
        if (keep) array_add(&folders, s->folders[i]);
    }
    for (s64 i = 0; i < added->count; i++) {
        if (!json_string(json_get(added->items[i], "uri"), &uri) || !lsp_folder_path(s, uri, &path)) continue;
        bool known = false;
        for (s64 k = 0; k < folders.count && !known; k++) known = lsp_same_path(&s->scratch, folders[k], path);
        if (!known) array_add(&folders, path);
    }
    lsp_set_folders(s, folders);
    array_free(&gone);
    array_free(&folders);
    if (s->initialized) lsp_start_scan(s);
}

// A notification. Only exit is taken before initialize and after
// shutdown; any other is dropped then, as is one the server doesn't know.
static void lsp_notification(Lsp_Server *s, String method, const Json *params) {
    if (string_eq(method, str("exit"))) {
        s->exited = true;
        s->status = s->state == LSP_SHUT_DOWN ? 0 : 1;
        return;
    }
    if (s->state != LSP_RUNNING) return;
    if (string_eq(method, str("initialized"))) {
        lsp_initialized(s);
    } else if (string_eq(method, str("textDocument/didOpen"))) {
        lsp_did_open(s, method, params);
    } else if (string_eq(method, str("textDocument/didChange"))) {
        lsp_did_change(s, method, params);
    } else if (string_eq(method, str("textDocument/didClose"))) {
        lsp_did_close(s, method, params);
    } else if (string_eq(method, str("workspace/didChangeConfiguration"))) {
        lsp_did_change_configuration(s, params);
    } else if (string_eq(method, str("workspace/didChangeWorkspaceFolders"))) {
        lsp_did_change_workspace_folders(s, method, params);
    } else if (string_eq(method, str("workspace/didChangeWatchedFiles"))) {
        lsp_did_change_watched_files(s, method, params);
    } else if (string_eq(method, str("textDocument/didSave"))) {
        lsp_did_save(s, method, params);
    } else if (string_eq(method, str("$/cancelRequest"))) {
        // A rename that waits for the checks is answered as cancelled; one
        // that was answered already, or any other request, which is
        // answered as it comes (rig/idle holds every message after it, a
        // cancel included, until it's answered), has nothing to cancel.
        const Json *id = json_get(params, "id");
        if (id && (id->kind == JSON_NUMBER || id->kind == JSON_STRING)) lsp_cancel_waiting(s, id);
    }
    // Any other notification, $/setTrace among them, is dropped, as the
    // protocol has a server do with one it doesn't know.
}

// A response from the client to a request of the server's: there's nothing
// to wait for (registerCapability's answer changes nothing, nor does
// workspace/inlayHint/refresh's), so it's dropped; an error is said.
static void lsp_response(Lsp_Server *s, const Json *id, const Json *message) {
    const Json *error = json_get(message, "error");
    if (!error) return;
    Json_Writer w = {};
    json_write_json(&w, id);
    String id_text = json_take(&s->scratch, &w);
    String text = {};
    if (!json_string(json_get(error, "message"), &text)) text = str("(no message)");
    lsp_log(s, string_printf(&s->scratch, "the editor answered request " STR_FMT " with an error: " STR_FMT,
                             STR_ARG(id_text), STR_ARG(text)));
}

void lsp_handle(Lsp_Server *s, String body, s64 now) {
    s->now = now;
    Json *message = nullptr;
    String why = {};
    if (!json_parse(&s->scratch, body, &message, &why)) {
        lsp_send_error(s, nullptr, LSP_PARSE_ERROR,
                       string_printf(&s->scratch, "the message isn't JSON: " STR_FMT, STR_ARG(why)));
        arena_reset(&s->scratch);
        return;
    }
    // What the message is, by its members: json_get gives null for every
    // one of a message that isn't an object.
    String version = {}, method = {};
    const Json *id = json_get(message, "id");
    const Json *method_json = json_get(message, "method");
    bool rpc = json_string(json_get(message, "jsonrpc"), &version) && string_eq(version, str("2.0"));
    bool id_right = !id || id->kind == JSON_NUMBER || id->kind == JSON_STRING;
    bool method_right = method_json && json_string(method_json, &method);
    // A response: no method, an id (null when the client couldn't read the
    // request), and a result or an error.
    bool response = rpc && !method_json && id && (id_right || id->kind == JSON_NULL) &&
                    (json_get(message, "result") || json_get(message, "error"));
    if (response) {
        lsp_response(s, id, message);
    } else if (!rpc || !id_right || !method_right) {
        lsp_send_error(s, id_right ? id : nullptr, LSP_INVALID_REQUEST,
                       str("the message isn't a JSON-RPC 2.0 request or notification"));
    } else if (id) {
        lsp_request(s, id, method, json_get(message, "params"));
    } else {
        lsp_notification(s, method, json_get(message, "params"));
    }
    arena_reset(&s->scratch);
}

// ---------------------------------------------------------------------------
// The loop

// Whether nothing runs beside the main thread or waits to: no scan, and no
// check running or waiting.
static bool lsp_idle(Lsp_Server *s) {
    return !s->scanning && s->runs.count == 0 && checks_idle(&s->checks);
}

// Whether `e` waits for rig/idle's answer while one waits: the input's
// events, a message, its end or a broken header, and the unit tests' stand-in
// for its end (LSP_EVENT_QUIT_WHEN_IDLE), so each is handled after what came
// before it. The scan's and the checks' are what the barrier waits for.
static bool lsp_held_kind(const Lsp_Event *e) {
    return e->kind == LSP_EVENT_MESSAGE || e->kind == LSP_EVENT_INPUT_ENDED || e->kind == LSP_EVENT_INPUT_BROKEN ||
           e->kind == LSP_EVENT_QUIT_WHEN_IDLE;
}

// Puts the events `held` back in front of those `taken` and not yet handled
// (from `taken_next` on), in the order they came: `taken` then holds them
// all from its start, and `held`, with `taken`'s room, is empty.
static void lsp_events_put_back(Array<Lsp_Event> *held, Array<Lsp_Event> *taken, s64 *taken_next) {
    for (s64 i = *taken_next; i < taken->count; i++) array_add(held, (*taken)[i]);
    // `held` becomes `taken`, and `taken`'s room, emptied, the next `held`.
    Array<Lsp_Event> events = *taken;
    *taken = *held;
    *taken_next = 0;
    *held = events;
    held->count = 0;
}

// Answers the rig/idle that waits, with null, and puts the events held
// meanwhile back in front of those taken and not yet handled.
static void lsp_answer_idle(Lsp_Server *s) {
    Json_Writer w = {};
    lsp_begin_answer(&w, s->idle_id);
    json_write_key(&w, str("result"));
    json_write_null(&w);
    json_end_object(&w);
    lsp_send_writer(s, &w);
    s->idle_id = nullptr;
    arena_reset(&s->idle_arena);
    lsp_events_put_back(&s->held, &s->taken, &s->taken_next);
    arena_reset(&s->scratch);
}

// Handles one event, and frees what it holds.
static void lsp_handle_event(Lsp_Server *s, Lsp_Event *e) {
    s->now = lsp_milliseconds();
    switch (e->kind) {
    case LSP_EVENT_MESSAGE:
        lsp_handle(s, e->body, s->now);
        break;
    case LSP_EVENT_INPUT_ENDED:
        // The editor is gone, with a shutdown or without.
        lsp_log(s, e->why.count ? e->why : str("the input ended"));
        s->exited = true;
        s->status = s->state == LSP_SHUT_DOWN ? 0 : 1;
        break;
    case LSP_EVENT_INPUT_BROKEN:
        lsp_log(s, e->why);
        s->exited = true;
        s->status = 1;
        break;
    case LSP_EVENT_SCANNED:
        lsp_scanned(s, (Lsp_Scan *)e->data);  // the scan freed with the event, its result taken or not
        break;
    case LSP_EVENT_CHECKED:
        lsp_checked(s, (Check_Run *)e->data);  // which frees the run
        e->data = nullptr;
        break;
    case LSP_EVENT_QUIT_WHEN_IDLE:
        s->quit_when_idle = true;
        break;
    }
    lsp_event_free(e);
    arena_reset(&s->scratch);
}

// The scan whose result `events` hold, from `from` on, or null.
static Lsp_Scan *lsp_scan_in(Array<Lsp_Event> events, s64 from) {
    for (s64 i = from; i < events.count; i++) {
        if (events[i].kind == LSP_EVENT_SCANNED) return (Lsp_Scan *)events[i].data;
    }
    return nullptr;
}

// Whether `events`, from `from` on, hold a scan's result.
static bool lsp_holds_a_scan(Array<Lsp_Event> events, s64 from) {
    return lsp_scan_in(events, from) != nullptr;
}

// How many of `events`, from `from` on, are checks' ends.
static s64 lsp_count_checked(Array<Lsp_Event> events, s64 from) {
    s64 n = 0;
    for (s64 i = from; i < events.count; i++) n += events[i].kind == LSP_EVENT_CHECKED;
    return n;
}

// Once the server has exited: stops every check that runs, and a scan
// that runs, and waits for their events, which nothing handles now (the
// server frees them with the events left), so no thread posts to a server
// that's then freed. A stopped scan is said.
static void lsp_wait_for_the_threads(Lsp_Server *s) {
    for (s64 i = 0; i < s->runs.count; i++) lsp_stop(s->runs[i]->stop);
    lsp_stop_scan(s);
    // Those already taken are in: the others come to the queue.
    bool scan_in = !s->scanning || lsp_holds_a_scan(s->taken, s->taken_next);
    s64 runs_out = s->runs.count - lsp_count_checked(s->taken, s->taken_next);
    lsp_lock(s->lock);
    while ((!scan_in && !lsp_holds_a_scan(s->queue, 0)) || lsp_count_checked(s->queue, 0) < runs_out) {
        lsp_wait(s->lock, -1);
    }
    Lsp_Scan *scan = s->scanning ? lsp_scan_in(s->queue, 0) : nullptr;
    if (s->scanning && !scan) scan = lsp_scan_in(s->taken, s->taken_next);
    lsp_unlock(s->lock);
    if (scan) lsp_log_stopped_scan(s, scan);
    s->scanning = false;
    s->scan = nullptr;
    s->runs.count = 0;
}

int lsp_loop(Lsp_Server *s) {
    while (!s->exited) {
        if (s->taken_next == s->taken.count) {
            // Every event taken is handled: wait for more, or until a check
            // is due, and take them all, the queue left empty with the room
            // `taken` had.
            s->taken.count = 0;
            s->taken_next = 0;
            lsp_lock(s->lock);
            for (;;) {
                if (s->queue.count) break;
                // The next check's due, or a waiting rename's deadline.
                s64 wake = checks_next_wake(&s->checks);
                for (s64 i = 0; i < s->waiting.count; i++) {
                    s64 deadline = s->waiting[i].deadline;
                    if (deadline >= 0 && (wake < 0 || deadline < wake)) wake = deadline;
                }
                s64 now = lsp_milliseconds();
                if (wake >= 0 && wake <= now) break;
                lsp_wait(s->lock, wake >= 0 ? wake - now : -1);
            }
            Array<Lsp_Event> events = s->queue;
            s->queue = s->taken;
            s->taken = events;
            lsp_unlock(s->lock);
        }
        if (s->taken_next < s->taken.count) {
            Lsp_Event *e = &s->taken[s->taken_next++];
            if (s->idle_id && lsp_held_kind(e)) {
                array_add(&s->held, *e);
            } else {
                lsp_handle_event(s, e);
            }
        }
        if (!s->exited) lsp_run_checks(s, lsp_milliseconds());
        // The renames that waited, answered once what they read is checked,
        // before rig/idle, which a check one asks for holds back.
        if (!s->exited) lsp_answer_waiting(s);
        if (s->idle_id && !s->exited && lsp_idle(s)) lsp_answer_idle(s);
        if (s->quit_when_idle && !s->exited && lsp_idle(s)) {
            s->quit_when_idle = false;
            return 0;
        }
    }
    lsp_wait_for_the_threads(s);
    return s->status;
}

// ---------------------------------------------------------------------------
// rig lsp

// How much the reader reads at a time.
const s64 LSP_READ_CHUNK = 64 * 1024;
// The most room the reader's buffer keeps once the bytes it holds fit in
// half of it: a message bigger than that (a didOpen of a file of
// megabytes) grows it, and its room goes once the message is out.
const s64 LSP_BUFFER_KEEP = 1024 * 1024;

// Makes `buffer`, the reader's, small again when it has grown past
// LSP_BUFFER_KEEP and what it holds now fits in half of that: room for
// what it holds and a read more, at least two reads'.
static void lsp_buffer_shrink(Array<u8> *buffer) {
    if (buffer->capacity <= LSP_BUFFER_KEEP || buffer->count > LSP_BUFFER_KEEP / 2) return;
    s64 room = buffer->count + LSP_READ_CHUNK > 2 * LSP_READ_CHUNK ? buffer->count + LSP_READ_CHUNK : 2 * LSP_READ_CHUNK;
    buffer->data = (u8 *)heap_realloc(buffer->data, (u64)room);
    buffer->capacity = room;
}

// The reader thread's loop: the input into a buffer, 64 KiB at a time,
// each whole message posted as it comes, then the input's end or a broken
// header. read(data, into, most) reads at most `most` bytes, as
// lsp_read_stdin does: 0 at the input's end, -1 on an error. Apart from
// stdin, so the unit tests can give it an input of their own. It touches
// nothing of the server's but lsp_post.
static void lsp_read_messages(Lsp_Server *s, s64 (*read)(void *data, u8 *into, s64 most), void *data) {
    const s64 CHUNK = LSP_READ_CHUNK;
    Array<u8> buffer = {};
    for (;;) {
        String body = {}, why = {};
        Frame_Result r = lsp_frame_take(&buffer, &body, &why);
        if (r == FRAME_MESSAGE) {
            lsp_post(s, {LSP_EVENT_MESSAGE, body, {}, nullptr});
            lsp_buffer_shrink(&buffer);
            continue;
        }
        if (r == FRAME_BROKEN) {
            lsp_post(s, {LSP_EVENT_INPUT_BROKEN, {}, why, nullptr});
            break;
        }
        // Room for a chunk more, read straight into the buffer; doubled when
        // it grows, so a big message costs few copies.
        if (buffer.capacity < buffer.count + CHUNK) {
            array_reserve(&buffer, buffer.capacity * 2 > buffer.count + CHUNK ? buffer.capacity * 2 : buffer.count + CHUNK);
        }
        s64 n = read(data, buffer.data + buffer.count, CHUNK);
        if (n <= 0) {
            if (n < 0) {
                why = lsp_heap_copy(str("stdin can't be read, so rig lsp ends"));
            } else if (buffer.count > 0) {
                why = lsp_heap_copy(str("the input ended inside a message"));
            }
            lsp_post(s, {LSP_EVENT_INPUT_ENDED, {}, why, nullptr});
            break;
        }
        buffer.count += n;
    }
    array_free(&buffer);
}

static s64 lsp_read_from_stdin(void *, u8 *into, s64 most) {
    return lsp_read_stdin(into, most);
}

// The reader thread: stdin's messages (lsp_read_messages).
static void lsp_read_input(void *data) {
    lsp_read_messages((Lsp_Server *)data, lsp_read_from_stdin, nullptr);
}

static bool lsp_write_to_stdout(void *, String bytes) {
    return lsp_write_stdout(bytes);
}

static void lsp_log_to_stderr(void *, String line) {
    fprintf(stderr, STR_FMT, STR_ARG(line));
    fflush(stderr);
}

// How many checks rig lsp runs at once on a machine with `processors`: one
// a processor, at most 4.
static s32 lsp_check_limit(s32 processors) {
    return processors < 4 ? processors : 4;
}

int command_lsp(Arena *a, Array<String> words, void (*usage)()) {
    if (words.count > 1 || (words.count == 1 && !string_eq(words[0], str("--stdio")))) {
        usage();
        return 2;
    }
#ifdef _WIN32
    // Children inherit the error mode: a rig lsp-check that crashes, or a
    // #run in it that does, ends with its status, never with a dialog box
    // waiting for a click no one sees.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#else
    // An editor that closes the pipe then ends the server through EPIPE,
    // which ends its writes, not through a signal; its children get
    // SIGPIPE's default back (lsp_run_child).
    signal(SIGPIPE, SIG_IGN);
#endif
    lsp_export_server_pid();
    lsp_stdio_binary();

    // rig's own executable, which runs the checks; when the system can't
    // say where it is, nothing is checked (said once the log can be
    // written).
    Array<String> checker = {};
    String self = {};
    bool found_self = lsp_executable_path(a, &self);
    String why_not_self = found_self ? String{} : os_error_message(a);
    if (found_self) {
        array_add(&checker, self);
        array_add(&checker, str("lsp-check"));
    }
    Lsp_Setup setup = {};
    setup.checker = checker;
    setup.max_children = lsp_check_limit(lsp_processor_count());
    setup.write = lsp_write_to_stdout;
    setup.log = lsp_log_to_stderr;
    Lsp_Server *s = lsp_server_make(&setup);
    Build_Stamp stamp = build_stamp();
    lsp_log(s, string_printf(&s->scratch, "Rig " STR_FMT " (" STR_FMT "), on stdin and stdout", STR_ARG(stamp.version),
                             STR_ARG(stamp_commit_short(&s->scratch, stamp))));
    if (!found_self) {
        lsp_log(s, string_printf(&s->scratch, "can't find rig's own executable, so nothing is checked: " STR_FMT,
                                 STR_ARG(why_not_self)));
    }
    arena_reset(&s->scratch);
    if (!lsp_thread_start(lsp_read_input, s)) {
        lsp_log(s, string_printf(&s->scratch, "can't start the thread that reads stdin: " STR_FMT,
                                 STR_ARG(os_error_message(&s->scratch))));
        return 1;
    }
    // The server is never freed: the reader thread may still be waiting on
    // stdin, and post to it, until the process ends.
    return lsp_loop(s);
}
