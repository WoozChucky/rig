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
// its file's. A scan asked for while one runs waits for its end, then runs
// (Lsp_Server.scan_again); a file the editor says changed while one runs is
// read again once its result is in (Lsp_Server.changed), since the scan may
// have read it before the change. The programs are worked out again after
// each of these, and after a document opens or closes, and logged when
// they change.

#include "lsp.h"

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
    LSP_CHECK_ON_TYPE,  // after a pause in typing, and when a file is saved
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

// A scan of the workspace's folders, on its thread: what it's given,
// copied into its own arena, and what it finds. The main thread makes it,
// the scan thread fills `result` and posts it, and the main thread frees
// it once the event is handled, or with the server when it never is.
struct Lsp_Scan {
    Lsp_Server *server;
    Arena arena;
    Array<String> folders;
    Array<String> exclude;
    Module_Places places;
    String cache;
    Scan_Result result;
};

static void lsp_scan_free(Lsp_Scan *scan) {
    scan_result_free(&scan->result);
    array_free(&scan->folders);
    array_free(&scan->exclude);
    arena_free(&scan->arena);
    free(scan);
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

    Arena scratch;  // a message's, reset after each event

    Lsp_State state;
    bool exited;  // lsp_loop returns `status`
    int status;
    Lsp_Encoding encoding;
    bool initialized;  // the initialized notification has come

    // The documents the editor has open, in the order it opened them.
    Array<Lsp_Document> documents;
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
    bool scan_again;  // the folders or exclude changed while it ran: its result is stale
    // The files the editor said changed while a scan ran, read again once
    // its result is in; in changed_arena.
    Array<String> changed;
    Arena changed_arena;
};

// JSON-RPC's error codes, and LSP's own.
const s64 LSP_PARSE_ERROR = -32700;
const s64 LSP_INVALID_REQUEST = -32600;
const s64 LSP_METHOD_NOT_FOUND = -32601;
const s64 LSP_INVALID_PARAMS = -32602;
const s64 LSP_SERVER_NOT_INITIALIZED = -32002;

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
    *d = {};
}

// Frees what an event holds: its body, its why, and a scan's result when
// it wasn't taken.
static void lsp_event_free(Lsp_Event *e) {
    free((void *)e->body.data);
    free((void *)e->why.data);
    if (e->kind == LSP_EVENT_SCANNED && e->data) lsp_scan_free((Lsp_Scan *)e->data);
    *e = {};
}

void lsp_server_free(Lsp_Server *s) {
    for (s64 i = s->taken_next; i < s->taken.count; i++) lsp_event_free(&s->taken[i]);
    for (s64 i = 0; i < s->queue.count; i++) lsp_event_free(&s->queue[i]);
    array_free(&s->taken);
    array_free(&s->queue);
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
    // Seconds, read to the millisecond, as rig.checkTimeout has them.
    j = json_get(settings, "checkTimeout");
    s64 milliseconds = 0;
    if (j && j->kind != JSON_NULL) {
        if (json_scaled(j, 3, &milliseconds) && milliseconds >= 0) {
            set->check_timeout = milliseconds;
        } else {
            lsp_log(s, str("the setting checkTimeout must be a number of seconds"));
        }
    }
    j = json_get(settings, "checkDelay");
    if (j && j->kind != JSON_NULL) {
        if (json_s64(j, &milliseconds) && milliseconds >= 0) {
            set->check_delay = milliseconds;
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

// Works the programs out again, once the first scan is in, from the
// workspace's files, the main setting and the open documents, and logs
// them when they change.
static void lsp_update_programs(Lsp_Server *s) {
    if (!s->workspace_ready) return;
    Array<String> open = {};
    for (s64 i = 0; i < s->documents.count; i++) {
        if (s->documents[i].path.count) array_add(&open, s->documents[i].path);
    }
    Array<s64> added = {}, removed = {};
    if (workspace_programs(&s->workspace, open, &added, &removed)) lsp_log_programs(s);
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

// The file at `path` changed on the disk: made, changed or deleted, which
// the disk tells. A rig.lock changes its directory's projects and the files
// below it (an open document's text put back); a .rig file is read again,
// unless it's open, whose text stands for it.
static void lsp_file_changed(Lsp_Server *s, String path) {
    if (lsp_same_name(&s->scratch, path_last_name(path, HOST_IS_WINDOWS), str("rig.lock"))) {
        workspace_lock_changed(&s->workspace, path);
        lsp_rescan_open_documents(s);
    } else if (is_rig_file(path) && lsp_document_of_path(s, path) < 0) {
        lsp_rescan_from_disk(s, path);
    }
}

// Takes a scan's files into the workspace, with each open document's text
// in place of its file's and the files that changed while it ran read
// again, and works the programs out. `log`: the scan is said (not when
// there are no folders, so nothing was scanned).
static void lsp_take_scan(Lsp_Server *s, Scan_Result *r, bool log) {
    if (log) {
        if (r->capped) {
            lsp_log(s, string_printf(&s->scratch, "stopped looking for .rig files at %lld", (long long)SCAN_MAX_FILES));
        }
        lsp_log(s, string_printf(&s->scratch, "scanned %lld .rig file%s in %lld director%s in %lld ms",
                                 (long long)r->files.count, r->files.count == 1 ? "" : "s", (long long)r->directories,
                                 r->directories == 1 ? "y" : "ies", (long long)r->milliseconds));
    }
    workspace_take_scan(&s->workspace, r);
    s->workspace_ready = true;
    lsp_rescan_open_documents(s);
    for (s64 i = 0; i < s->changed.count; i++) lsp_file_changed(s, s->changed[i]);
    array_free(&s->changed);
    arena_free(&s->changed_arena);
    lsp_update_programs(s);
}

// The scan thread: the folders scanned (scan_folders), then the result
// posted. It touches nothing of the server's but lsp_post, and nothing of
// the scan's once it's posted.
static void lsp_scan_thread(void *data) {
    Lsp_Scan *scan = (Lsp_Scan *)data;
    scan_folders(scan->folders, scan->exclude, &scan->places, scan->cache, &scan->result);
    lsp_post(scan->server, {LSP_EVENT_SCANNED, {}, {}, scan});
}

// Scans the workspace's folders again, on the scan thread; after the one
// that runs, when one does. With no folders there's nothing to scan: the
// workspace is emptied at once.
static void lsp_start_scan(Lsp_Server *s) {
    if (s->scanning) {
        s->scan_again = true;
        return;
    }
    if (s->folders.count == 0) {
        Scan_Result r = {};
        r.projects = lsp_projects_make();
        lsp_take_scan(s, &r, false);
        return;
    }
    // What the thread reads, its own copies.
    Lsp_Scan *scan = (Lsp_Scan *)heap_realloc(nullptr, sizeof(Lsp_Scan));
    *scan = {};
    scan->server = s;
    for (s64 i = 0; i < s->folders.count; i++) array_add(&scan->folders, string_copy(&scan->arena, s->folders[i]));
    for (s64 i = 0; i < s->settings.exclude.count; i++) {
        array_add(&scan->exclude, string_copy(&scan->arena, s->settings.exclude[i]));
    }
    for (s64 i = 0; i < 2; i++) scan->places.places[i] = string_copy(&scan->arena, s->workspace.places.places[i]);
    scan->cache = string_copy(&scan->arena, s->workspace.cache);
    if (!lsp_thread_start(lsp_scan_thread, scan)) {
        // Then on this thread, which waits for it.
        lsp_log(s, string_printf(&s->scratch,
                                 "can't start the thread that scans the workspace, so it's scanned here: " STR_FMT,
                                 STR_ARG(os_error_message(&s->scratch))));
        scan_folders(scan->folders, scan->exclude, &scan->places, scan->cache, &scan->result);
        lsp_take_scan(s, &scan->result, true);
        lsp_scan_free(scan);
        return;
    }
    s->scanning = true;
}

// A scan's result came: taken, unless the folders or the exclude setting
// changed while it ran, when it's dropped (the event frees it) and the
// scan runs again.
static void lsp_scanned(Lsp_Server *s, Lsp_Scan *scan) {
    s->scanning = false;
    if (s->scan_again) {
        s->scan_again = false;
        lsp_start_scan(s);
        return;
    }
    lsp_take_scan(s, &scan->result, true);
}

// ---------------------------------------------------------------------------
// Requests and notifications

static const char *lsp_encoding_name(Lsp_Encoding e) {
    return e == LSP_UTF8 ? "utf-8" : "utf-16";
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

// A request: answered at once, every one of them.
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
        s->state = LSP_SHUT_DOWN;
        Json_Writer w = {};
        lsp_begin_answer(&w, id);
        json_write_key(&w, str("result"));
        json_write_null(&w);
        json_end_object(&w);
        lsp_send_writer(s, &w);
    } else {
        lsp_send_error(s, id, LSP_METHOD_NOT_FOUND,
                       string_printf(&s->scratch, "unknown method '" STR_FMT "'", STR_ARG(method)));
    }
}

// Asks the client to watch the workspace's .rig files and rig.lock files
// (workspace/didChangeWatchedFiles).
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
    const char *globs[] = {"**/*.rig", "**/rig.lock"};
    for (const char *glob : globs) {
        json_begin_object(&w);
        json_write_key(&w, str("globPattern"));
        json_write_string(&w, str(glob));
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

// textDocument/didOpen: the document and its text, kept until its
// didClose. A document opened again, which the client shouldn't do, gets
// the new text. A file's text is scanned in place of the file's, and the
// programs worked out again: a document the scan doesn't hold is a program
// of its own while it's open.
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
    if (index < 0) {
        Lsp_Document d = {};
        String path = {};
        lsp_path_from_uri(&s->scratch, uri, &path);  // none for a URI that isn't a file's
        lsp_document_name(&d, uri, path);
        array_add(&s->documents, d);
        index = s->documents.count - 1;
    }
    Lsp_Document *d = &s->documents[index];
    d->version = version;
    d->text.count = 0;
    array_reserve(&d->text, text.count);
    if (text.count) memcpy(d->text.data, text.data, (size_t)text.count);
    d->text.count = text.count;
    if (d->path.count) workspace_rescan_file(&s->workspace, d->path, text, true);
    lsp_update_programs(s);
}

// textDocument/didChange: the document's edits, applied in order. One that
// isn't right is said, and it and the ones after it are dropped: the
// document's text may differ from the editor's then, until it's opened
// again.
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
}

// textDocument/didClose: the document forgotten, the others kept in the
// order they were opened. Its file is scanned again from the disk, which
// holds what the editor saved, and the programs worked out again.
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
    lsp_document_free(&s->documents[index]);
    s64 after = s->documents.count - index - 1;
    if (after > 0) {
        memmove(s->documents.data + index, s->documents.data + index + 1, (size_t)after * sizeof(Lsp_Document));
    }
    s->documents.count--;
    if (path.count) lsp_rescan_from_disk(s, path);
    lsp_update_programs(s);
}

// workspace/didChangeConfiguration: the settings again, from the rig
// section (VS Code sends the section its client names in
// synchronize.configurationSection). A change with no rig section changes
// nothing. A new exclude setting has the folders scanned again; any other
// change works the programs out again (the main setting's).
static void lsp_did_change_configuration(Lsp_Server *s, const Json *params) {
    if (lsp_read_settings(s, json_get(json_get(params, "settings"), "rig")) && s->initialized) {
        lsp_start_scan(s);
    } else {
        lsp_update_programs(s);
    }
}

// workspace/didChangeWatchedFiles: files made, changed or deleted on the
// disk, each read again from it (lsp_file_changed), which tells which of
// them it is better than the change's type, as more may have come since.
// While a scan runs, they're read again once its result is in.
static void lsp_did_change_watched_files(Lsp_Server *s, String method, const Json *params) {
    const Json *changes = json_get(params, "changes");
    if (!changes || changes->kind != JSON_ARRAY) {
        lsp_dropped(s, method, "its params need a list of changes");
        return;
    }
    for (s64 i = 0; i < changes->count; i++) {
        String uri = {}, path = {};
        if (!json_string(json_get(changes->items[i], "uri"), &uri) || !lsp_path_from_uri(&s->scratch, uri, &path)) {
            continue;
        }
        if (s->scanning) {
            array_add(&s->changed, string_copy(&s->changed_arena, path));
        } else {
            lsp_file_changed(s, path);
        }
    }
    lsp_update_programs(s);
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
    }
    // Taken and dropped: textDocument/didSave, since the text the server
    // keeps is the editor's already; and $/cancelRequest, since every
    // request is answered as it comes, so none is waiting to be cancelled.
    // Any other notification, $/setTrace among them, is dropped too, as the
    // protocol has a server do with one it doesn't know.
}

// A response from the client to a request of the server's: there's nothing
// to wait for (registerCapability's answer changes nothing), so it's
// dropped; an error is said.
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

void lsp_handle(Lsp_Server *s, String body, [[maybe_unused]] s64 now) {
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

// Whether nothing runs beside the main thread or waits to: no scan.
static bool lsp_idle(Lsp_Server *s) {
    return !s->scanning;
}

// Handles one event, and frees what it holds.
static void lsp_handle_event(Lsp_Server *s, Lsp_Event *e) {
    switch (e->kind) {
    case LSP_EVENT_MESSAGE:
        lsp_handle(s, e->body, lsp_milliseconds());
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
        break;  // nothing posts it yet
    case LSP_EVENT_QUIT_WHEN_IDLE:
        s->quit_when_idle = true;
        break;
    }
    lsp_event_free(e);
    arena_reset(&s->scratch);
}

// Whether `events`, from `from` on, hold a scan's result.
static bool lsp_holds_a_scan(Array<Lsp_Event> events, s64 from) {
    for (s64 i = from; i < events.count; i++) {
        if (events[i].kind == LSP_EVENT_SCANNED) return true;
    }
    return false;
}

// Once the server has exited: waits for a running scan's event, which
// nothing handles now (the server frees it with the events left), so the
// scan thread, which can't be stopped, posts nothing to a server that's
// then freed.
static void lsp_wait_for_the_scan(Lsp_Server *s) {
    if (!s->scanning) return;
    if (!lsp_holds_a_scan(s->taken, s->taken_next)) {
        lsp_lock(s->lock);
        while (!lsp_holds_a_scan(s->queue, 0)) lsp_wait(s->lock, -1);
        lsp_unlock(s->lock);
    }
    s->scanning = false;
}

int lsp_loop(Lsp_Server *s) {
    while (!s->exited) {
        if (s->taken_next == s->taken.count) {
            // Every event taken is handled: wait for more, and take them
            // all, the queue left empty with the room `taken` had.
            s->taken.count = 0;
            s->taken_next = 0;
            lsp_lock(s->lock);
            while (s->queue.count == 0) lsp_wait(s->lock, -1);
            Array<Lsp_Event> events = s->queue;
            s->queue = s->taken;
            s->taken = events;
            lsp_unlock(s->lock);
        }
        lsp_handle_event(s, &s->taken[s->taken_next++]);
        if (s->quit_when_idle && !s->exited && lsp_idle(s)) {
            s->quit_when_idle = false;
            return 0;
        }
    }
    lsp_wait_for_the_scan(s);
    return s->status;
}

// ---------------------------------------------------------------------------
// rig lsp

// The reader thread: stdin into a buffer, 64 KiB at a time, each whole
// message posted as it comes, then the input's end or a broken header. It
// touches nothing of the server's but lsp_post.
static void lsp_read_input(void *data) {
    Lsp_Server *s = (Lsp_Server *)data;
    const s64 CHUNK = 64 * 1024;
    Array<u8> buffer = {};
    for (;;) {
        String body = {}, why = {};
        Frame_Result r = lsp_frame_take(&buffer, &body, &why);
        if (r == FRAME_MESSAGE) {
            lsp_post(s, {LSP_EVENT_MESSAGE, body, {}, nullptr});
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
        s64 n = lsp_read_stdin(buffer.data + buffer.count, CHUNK);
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

static bool lsp_write_to_stdout(void *, String bytes) {
    return lsp_write_stdout(bytes);
}

static void lsp_log_to_stderr(void *, String line) {
    fprintf(stderr, STR_FMT, STR_ARG(line));
    fflush(stderr);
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
    lsp_stdio_binary();

    Array<String> checker = {};
    array_add(&checker, lsp_executable_path(a));
    array_add(&checker, str("lsp-check"));
    Lsp_Setup setup = {};
    setup.checker = checker;
    setup.max_children = lsp_processor_count() < 4 ? lsp_processor_count() : 4;
    setup.write = lsp_write_to_stdout;
    setup.log = lsp_log_to_stderr;
    Lsp_Server *s = lsp_server_make(&setup);
    Build_Stamp stamp = build_stamp();
    lsp_log(s, string_printf(&s->scratch, "Rig " STR_FMT " (" STR_FMT "), on stdin and stdout", STR_ARG(stamp.version),
                             STR_ARG(stamp_commit_short(&s->scratch, stamp))));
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
