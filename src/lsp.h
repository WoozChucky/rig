// lsp.h: rig lsp, Rig's language server (issue #311): an editor starts it
// and talks to it over its stdin and stdout with the Language Server
// Protocol 3.17, JSON-RPC 2.0 messages each after a Content-Length header
// (spec 10.1). It logs to stderr, which editors show as the server's
// output, and writes nothing but messages to stdout.
//
// One thread owns the server: the compiler's thread, which command_lsp
// runs on, handles every message, keeps every piece of state and is the
// only one to write to stdout. The others only post events to its queue
// (lsp_post), under the one lock lsp_os.h gives: the stdin reader, a
// message at a time, and the input's end; the scan thread, the workspace's
// files; a worker for each check that runs, its child's answer.
// lsp.cpp's header walks a message through.
//
// The server goes through the protocol's lifecycle (initialize,
// initialized, shutdown, exit), picks the position encoding (UTF-8 when
// the client offers it, else UTF-16), keeps the text of every document the
// editor has open through its incremental edits (lsp_text.h), and reads
// its settings from initializationOptions and each configuration change.
// It finds the workspace's programs (lsp_programs.h), scanning its folders
// at initialized and again when they or the exclude setting change, and
// each file the editor says changed on the disk, and logs them. It checks
// each program in a child process of its own, rig lsp-check (Checks,
// below), when lsp_checks.h's scheduler says so, and keeps each program's
// answer. From the answers it publishes each file's diagnostics, in every
// file of the project, open or not: those of every program whose index
// lists it (but a program checked alone, which shows its main file's
// alone), the same one once (lsp_diagnostics.h), at their places in the
// file's text now, worked out again as each check ends and sent when they
// differ from what the editor has. An error in a read-only file is shown
// where the project reaches it, and a check that gives no index, or a
// program that can't be loaded, is said on the program's main file. From
// the answers too it answers questions about the code (lsp_navigation.h):
// hover, go to definition and go to type definition, at once, never
// waiting for a check, each from the first of the file's programs whose
// index knows the place and its target, through the edits made since its
// check (lsp.cpp's header); find references from every program that reads
// the declaration's file, each place once, and document highlights, in
// one file, from every program of that file; a file's symbols from the
// first that holds its text now, and the workspace's from every program,
// each once. It completes what is typed (lsp_completion.h): the text before
// the cursor read as it is now, the names it means read in the first
// program's index that holds the file, at the place mapped back nearest;
// and resolves an item's documentation in whichever index knows its
// declaration then. It shows the signature of the call the cursor is in,
// found the same way, with the parameter being written. It shows the type of
// each `x := value` declaration as an inlay hint, from every program that
// holds the file, where the declaration is as the check read it, and asks
// the editor to show them again after each check. It renames a declaration
// of the project's and every use of it (lsp_rename.h), in every program
// that reads its file, open files and closed ones, once the checks of what
// it reads have caught up with the latest edits, waiting for them, or
// says why it won't.

#pragma once

#include "base.h"
#include "json.h"
#include "lsp_checks.h"
#include "lsp_diagnostics.h"
#include "lsp_index.h"
#include "lsp_os.h"
#include "lsp_programs.h"
#include "lsp_text.h"

// ---------------------------------------------------------------------------
// Framing
//
// A message is a header, lines of "Name: value\r\n" ended by an empty
// "\r\n", then the body, Content-Length bytes of JSON:
//
//   Content-Length: 52\r\n
//   \r\n
//   {"jsonrpc":"2.0","method":"initialized","params":{}}
//
// Names are read in any case. Content-Length, decimal digits, is required,
// and at most 1 GiB; Content-Type, which the protocol allows, and any
// other header are ignored. A header that breaks these leaves no way to
// tell where the next message starts, so it ends the server.

enum Frame_Result {
    FRAME_MORE,     // the buffer holds no whole message yet
    FRAME_MESSAGE,  // *body is the first one's, taken out of the buffer
    FRAME_BROKEN,   // the first header isn't right: *why says how
};

// The most a message's body may be, and its header (its lines, the empty
// one included).
const s64 LSP_MAX_BODY = (s64)1 << 30;
const s64 LSP_MAX_HEADER = 8192;

// Takes the first whole message of `buffer`, the bytes read so far:
// FRAME_MESSAGE with its body in *body, copied to the heap (the caller
// frees it), and the message removed from the buffer; FRAME_MORE when the
// buffer holds less than a message; FRAME_BROKEN with *why, on the heap
// too, when the first header is one of these, the buffer unchanged:
//
//   a message's header has no Content-Length
//   a message's header has two Content-Length lines
//   Content-Length isn't a number: 'VALUE'
//   a message of N bytes is more than rig lsp takes (1 GiB)
//   a header line without ':': 'LINE'
//   a message's header is longer than 8192 bytes
//
// VALUE and N are written as the header has them, white space around the
// value dropped.
Frame_Result lsp_frame_take(Array<u8> *buffer, String *body, String *why);

// ---------------------------------------------------------------------------
// The server

// What another thread tells the main thread.
enum Lsp_Event_Kind {
    LSP_EVENT_MESSAGE,         // a message's body
    LSP_EVENT_INPUT_ENDED,     // the input ended; why, when it ended inside a message or couldn't be read, says so
    LSP_EVENT_INPUT_BROKEN,    // a header wasn't right; why: how (lsp_frame_take)
    LSP_EVENT_SCANNED,         // the workspace's files were read; data: the scan's (lsp.cpp's Lsp_Scan)
    LSP_EVENT_CHECKED,         // a check ended; data: its Check_Run
    LSP_EVENT_QUIT_WHEN_IDLE,  // for the unit tests: lsp_loop returns 0 once nothing runs or waits
};

// An event, posted by any thread and handled by the main thread. Its body
// and why are on the heap, the poster's to give and the main thread's to
// free once it has handled the event; data is the kind's own.
struct Lsp_Event {
    Lsp_Event_Kind kind;
    String body;
    String why;
    void *data;
};

struct Check_Run;

// What the server is run with: by command_lsp, stdout, stderr and rig
// itself; by the unit tests, arrays and a stand-in child.
struct Lsp_Setup {
    // The command line of the child that checks a program: rig's own
    // executable and lsp-check in command_lsp. The caller keeps it. Empty,
    // nothing is checked (the protocol's unit tests).
    Array<String> checker;
    s32 max_children;  // how many checks may run at once; at least 1 is taken
    // Writes a message, its header and body, whole: false when it can't,
    // which ends the server. Called on the main thread only.
    bool (*write)(void *data, String bytes);
    void *write_data;
    // Writes a line of the log, "rig lsp: " first and its line break last.
    // Called on the main thread only.
    void (*log)(void *data, String line);
    void *log_data;
    // When not null, called with each check as it ends (a stopped one, and
    // one whose program is gone, included, but not those the server's exit
    // stops, whose ends are left unhandled: lsp_loop), after its end is
    // logged and its answer kept (lsp_program_answer), when they are, and
    // before the run is freed: for the unit tests. Called on the main thread
    // only.
    void (*checked)(void *data, const Check_Run *run);
    void *checked_data;
};

// The server's state, defined in lsp.cpp: only the main thread reads or
// writes it, but for its queue, under its lock (the unit tests, which
// include lsp.cpp in the unity build, read it too).
struct Lsp_Server;

// A server, not yet initialized, with `setup`, which it copies.
Lsp_Server *lsp_server_make(const Lsp_Setup *setup);
// Frees the server and everything it holds, the events left in its queue
// included. Nothing may post to it then.
void lsp_server_free(Lsp_Server *server);

// Adds `event` to the server's queue and wakes the main thread: from any
// thread.
void lsp_post(Lsp_Server *server, Lsp_Event event);

// Handles one message's body, on the main thread, at `now` (milliseconds,
// lsp_milliseconds' clock). Every message it sends, answers and requests
// alike, is written with setup.write before it returns, but rig/idle's
// answer, which lsp_loop writes once nothing runs or waits, and the answer
// of a rename that waits for the checks of what it reads, which lsp_loop
// writes once they've ended.
void lsp_handle(Lsp_Server *server, String body, s64 now);

// Handles events, on the main thread, until the server has exited (the
// exit notification, the input's end, a broken header or a write that
// fails), then gives its exit status: 0 after a shutdown, else 1; a broken
// header or a write that fails 1. Before it returns, it stops every check
// that runs and a scan that runs, which ends at the next directory it
// would list (and says so in the log), and waits for their workers and the
// scan's thread to post their events, which it leaves unhandled: no thread
// may post to a server once it's freed. Meanwhile it waits for
// events until the next check is due, or a waiting rename's deadline, and
// starts the checks that are due, then answers the renames that can be.
// While a rig/idle waits for its answer, the input's events (and
// LSP_EVENT_QUIT_WHEN_IDLE) are held, in order, and handled once it's
// answered (lsp.cpp's header). A LSP_EVENT_QUIT_WHEN_IDLE ends it with 0
// too, the server not exited, as soon as no scan or check runs or waits,
// so it can be called again with the events that came after.
int lsp_loop(Lsp_Server *server);

// ---------------------------------------------------------------------------
// Checks
//
// Each program is checked in a child process of its own, rig lsp-check
// (lsp_check.h), when the scheduler (lsp_checks.h) says so. The main thread
// makes a Check_Run, with everything the child needs copied into it, and
// starts a worker thread with it, which runs the child (lsp_run_child),
// reads its answer and posts the run back (LSP_EVENT_CHECKED). The worker
// owns the run until it posts it, and never touches it again; the main
// thread, until then, only reads its program, generation, stop and marks,
// which the worker never writes, and calls lsp_stop on its stop. The worker
// allocates what it keeps in the run's own arena, which the main thread
// doesn't touch until the run is posted. The child's side:
// - Its command line is setup.checker, nothing added. Its directory is the
//   workspace folder holding the program's main file, else that file's own
//   directory.
// - Its stdin, closed once written, is one JSON object, keys in this order
//   (check_input): {"main":PATH,"mode":MODE,"run_compile_time_code":BOOL,
//   "overlays":{PATH:TEXT,...}}, each PATH absolute with the host's
//   separators, MODE program_mode_name's, and the overlays the text of
//   every open document that is a file, in the order they were opened,
//   which the child reads in place of the files.
// - Its stdout is the program's index, one JSON object, which lsp_check.h
//   describes, every field of it. The worker parses it and decodes the tree
//   into an Lsp_Index (lsp_index.h), every id and range in it checked
//   there, off the main thread: an index can be megabytes. The answer is an
//   exit status of 0 and an output that is an index; anything else is none,
//   as when the child refused its input (1), a #run called exit (its
//   status), or the output isn't JSON, or isn't an index (lsp_index_read's
//   why). The tree stays in the run's arena, for the checked hook, and goes
//   with the run: the program's answer keeps the Lsp_Index alone, about the
//   text's size where the tree is ten times it.
// - Its stderr is anything else (a #run's output, and why the program
//   couldn't be loaded, for an index whose "loaded" is false): the server
//   keeps only its first 64 KiB (LSP_CHILD_OUTPUT_MAX), the rest counted as
//   it comes and dropped, and the log shows them, a line of the log for
//   each of its lines.
// It's killed, with everything it started, when a newer edit stops it, when
// it runs past the checkTimeout setting, when runCompileTimeCode turns
// false, and when the server exits. When the server dies, its job kills it
// on Windows (lsp_run_child), and on Linux the child's own death signal
// does (lsp_check_stdio).
//
// The editor goes on typing while a check runs, so the offsets of its
// index are into the texts the check read, which the open documents may
// have left behind by the time it answers. So the check's start records,
// for each open document that is a file, a text mark (Lsp_Text_Mark): which
// opening of it, the number of the next edit made to it (lsp_text.h's
// Lsp_Document.edits), and the hash of the text the child is given. The
// answer keeps the marks of the check whose index it holds, and
// lsp_answer_file_map gives, for a file of that index, the text it is in
// now and the edits made to it since the index's text, through which an
// offset maps (lsp_edits_map); or says the index's entries there are
// stale, when the text it has isn't the one the index read. The edits no
// answer and no check that runs still maps through are forgotten after
// each answer kept, and after each didChange.

// How a check ended.
enum Check_Outcome {
    CHECK_ANSWERED,     // the index came
    CHECK_NO_ANSWER,    // the child ended without one: its exit status, or why its output is none
    CHECK_TIMED_OUT,    // it ran past checkTimeout and was killed
    CHECK_STOPPED,      // the server stopped it: a newer edit, runCompileTimeCode turned false,
                        // its program gone, or the server's exit
    CHECK_NOT_STARTED,  // the child, or its worker, couldn't be started
};

// How much of a child's stderr the log shows.
const s64 LSP_CHILD_OUTPUT_MAX = 64 * 1024;

// An open document as a check found it when it started (above).
struct Lsp_Text_Mark {
    s64 serial;     // the document's opening (Lsp_Document.serial)
    s64 next_edit;  // the number its next edit was to get: the edits from it on came after
    u64 hash;       // hash_string of its text then, which the check read
};

// One check of one program, from its start to its end. The main thread
// fills the fields up to `own`, all of them in memory of the run's own, so
// nothing of the server's is read off the main thread; the worker fills
// the rest, then posts it.
struct Check_Run {
    Lsp_Server *server;  // whom the worker posts it to
    s64 program;         // the program's id
    s64 generation;      // its start's (Check_Action)
    String main;         // the program's main file, for the log
    Program_Mode mode;
    Array<String> argv;  // setup.checker's copy
    String directory;
    String input;
    s64 milliseconds;  // the time limit; 0 for none
    bool runs_compile_time_code;  // the setting as it started, which `input` has
    Lsp_Stop *stop;    // made with the run, freed with it
    // A mark for each open document that is a file, as the input has its
    // text; on the heap, freed with the run unless its answer takes them.
    Array<Lsp_Text_Mark> marks;
    // The memory of the strings above, and of what the worker keeps of the
    // child's stderr, why and reasons; freed with the run.
    Arena own;

    // The worker's:
    Child_End end;
    // exit_code and timed_out, as lsp_run_child gives them; err, the first
    // LSP_CHILD_OUTPUT_MAX bytes of the child's stderr (none for a stopped
    // check), err_dropped how many came after them; out none: the index is
    // read from it, and it's dropped.
    Process_Result result;
    s64 err_dropped;
    // CHECK_NO_ANSWER: why the output is no index ("byte 0: expected a
    // value, found 'n'", "files must be a list"; empty for an exit status
    // but 0), and `refused` when it is JSON but no index (lsp_index_read's
    // why); CHECK_NOT_STARTED: why the child couldn't start.
    String why;
    bool refused;
    Arena arena;  // the index's tree's, freed with the run
    Json *index;  // CHECK_ANSWERED: the index as JSON; else null
    // CHECK_ANSWERED: the index decoded, which the program's answer takes
    // over; else null.
    Lsp_Index *decoded;
    // For an index whose "loaded" is false: why the program couldn't be
    // loaded, each line of the child's stderr that starts with "rig: error: ",
    // without it, ending in '\n'.
    String reasons;
    Check_Outcome outcome;
    // When the worker began to run the child (lsp_milliseconds' clock),
    // whether or not the child could start; 0 when no worker ran.
    s64 started;
    s64 took;  // milliseconds from the child's start to its end
};

// What a program's checks gave: its newest answer, the index of the latest
// check that answered and the marks of that check's texts, and how its
// latest check that wasn't stopped ended. Diagnostics and every query read
// them.
struct Program_Answer {
    s64 program;       // the program's id
    Lsp_Index *index;  // taken over from its run; null until a check answers
    s64 generation;    // the check's that answered
    Array<Lsp_Text_Mark> marks;  // that check's, taken over from its run
    Check_Outcome last;
    s32 exit_status;  // the last check's child's
    String why;       // the last check's, as Check_Run's; on the heap
    s64 limit;        // the last check's time limit, in milliseconds; 0 for none
    String reasons;   // the index's, as Check_Run's; on the heap
};

// The text a file of an answer's index is in now, and the edits made to it
// since the index's text, which map an offset of the index to one of `text`
// (lsp_edits_map) and back (lsp_edits_unmap).
struct Lsp_File_Map {
    String text;
    bool from_disk;  // `text` is the disk's: the file isn't open (lsp_position's)
    s64 document;    // the open document's index in the server's, -1 for a closed file
    // The document's, valid only until the server handles its next message
    // or check's end: an edit, an opening again or a trimming (after each
    // answer kept) moves them. A map is used at once, never kept.
    const Lsp_Edit *edits;
    s64 count;
};

// The child's input for checking `p`, in the server's scratch arena: the
// JSON object above, with the open documents' texts as they are now.
String check_input(Lsp_Server *server, const Lsp_Program *p);

// The answer of the program whose id is `program`, or null when none of
// its checks has ended yet (but by being stopped).
Program_Answer *lsp_program_answer(Lsp_Server *server, s64 program);

// File `file` of the answer's index, as it is now (Lsp_File_Map), in *out:
// - an open document, when the index read its text: the edits since the
//   check's mark of it, when it was open as the check started and its
//   mark's hash is the index's for the file; all its edits since it was
//   opened, when it was opened after, with the index's text;
// - a closed file, read from the disk into `a`, when it holds the text the
//   index read (its hash), with no edits.
// False otherwise: the index's entries in that file are stale, its text
// changed in a way no edit recorded, and only the next check, which that
// change asked for, gives them again; also for a made file, which no disk
// holds, and one that can't be read.
bool lsp_answer_file_map(Lsp_Server *server, const Program_Answer *answer, s32 file, Arena *a, Lsp_File_Map *out);

// Adds to *ids the programs the file at `path` belongs to, each once (but
// for those *ids held already): those whose closure, as the scan found it,
// holds it (workspace_programs_of), then those whose answer's index lists
// it, a read-only file too, both in the workspace's order. The index knows
// what the check read, which the scan may not: a file under no workspace
// folder, a library's that a program imports.
void lsp_programs_of(Lsp_Server *server, String path, Array<s64> *ids);

// rig lsp [--stdio]: the server on this process's stdin and stdout, until
// the editor ends it; its exit status. `words` are the words after "lsp":
// none, or --stdio, which editors add and which changes nothing; anything
// else is a malformed command line, which prints the usage and gives 2.
int command_lsp(Arena *a, Array<String> words, void (*usage)());
