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
// files. lsp.cpp's header walks a message through.
//
// The server goes through the protocol's lifecycle (initialize,
// initialized, shutdown, exit), picks the position encoding (UTF-8 when
// the client offers it, else UTF-16), keeps the text of every document the
// editor has open through its incremental edits (lsp_text.h), and reads
// its settings from initializationOptions and each configuration change.
// It finds the workspace's programs (lsp_programs.h), scanning its folders
// at initialized and again when they or the exclude setting change, and
// each file the editor says changed on the disk, and logs them. It
// publishes no diagnostics and answers no question about the code yet.

#pragma once

#include "base.h"
#include "json.h"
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
    LSP_EVENT_CHECKED,         // a check ended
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

// What the server is run with: by command_lsp, stdout, stderr and rig
// itself; by the unit tests, arrays and a stand-in child.
struct Lsp_Setup {
    // The command line of the child that checks a program: rig's own
    // executable and lsp-check in command_lsp. The caller keeps it.
    Array<String> checker;
    s32 max_children;  // how many checks may run at once
    // Writes a message, its header and body, whole: false when it can't,
    // which ends the server. Called on the main thread only.
    bool (*write)(void *data, String bytes);
    void *write_data;
    // Writes a line of the log, "rig lsp: " first and its line break last.
    // Called on the main thread only.
    void (*log)(void *data, String line);
    void *log_data;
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
// alike, is written with setup.write before it returns.
void lsp_handle(Lsp_Server *server, String body, s64 now);

// Handles events, on the main thread, until the server has exited (the
// exit notification, the input's end, a broken header or a write that
// fails), then gives its exit status: 0 after a shutdown, else 1; a broken
// header or a write that fails 1. Before it returns, it waits for a scan
// that runs to post its event, which it leaves unhandled: the scan can't
// be stopped, and no thread may post to a server once it's freed. A
// LSP_EVENT_QUIT_WHEN_IDLE ends it with 0 too, the server not exited, as
// soon as no scan runs, so it can be called again with the events that
// came after.
int lsp_loop(Lsp_Server *server);

// rig lsp [--stdio]: the server on this process's stdin and stdout, until
// the editor ends it; its exit status. `words` are the words after "lsp":
// none, or --stdio, which editors add and which changes nothing; anything
// else is a malformed command line, which prints the usage and gives 2.
int command_lsp(Arena *a, Array<String> words, void (*usage)());
