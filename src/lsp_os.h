// lsp_os.h: what rig lsp needs of the system beyond os.h (issue #311):
// threads, a lock with a wake-up, a clock, and a child process another
// thread can stop. The server's main thread owns all of its state; the
// other threads (the stdin reader, the workspace scan, one worker per
// running check) only post events to a queue under the one lock here
// (Lsp_Lock), and a worker runs its check's child with lsp_run_child,
// which the main thread can end at any moment with lsp_stop, when a newer
// edit makes the check useless.
//
// os.h's runners wait for their program on the calling thread, and nothing
// else can end them, so lsp_run_child is new (lsp_os_windows.cpp,
// lsp_os_linux.cpp), with what of os_windows.cpp and os_linux.cpp the
// unity build lets it call: on Windows the command line's quoting, the
// input's writer (write_pipe) and Thread_Start, the readers being its own,
// which cap stderr; on Linux only the clock, Thread_Start and the error
// reporting, the pipe loop being its own, since it caps stderr and watches
// the stop. Two things os.h's runners don't need to care about, because
// Rig runs them one at a time, matter here, where up to four children
// start and end at once:
// - On Windows a child must inherit only its own pipes: CreateProcessW
//   gives a child every inheritable handle of the process, so one started
//   while another's pipes were open would hold them, and that other's
//   output wouldn't end until it did.
// - On Linux a child that exits without reading its input makes the
//   writing thread's write() raise SIGPIPE, which ends a process that
//   doesn't ignore it (the unit tests, any other caller); ignoring it for
//   the whole process while writing, as os_run_with_input does, isn't safe
//   with several workers writing at once.
//
// os_last_error, behind os_error_message, is one for the process; the
// functions here that fail on a worker (lsp_run_child) give their own
// reason, from the thread's own error code, rather than set it.

#pragma once

#include "os.h"

// A lock and a condition to wait on under it, for the server's event queue:
// threads post under the lock and wake the main thread, which waits for an
// event or the next time something is due. Windows: an SRWLOCK and a
// CONDITION_VARIABLE; Linux: a mutex and a condition variable on
// CLOCK_MONOTONIC, the clock lsp_milliseconds reads, so a wait isn't
// lengthened or cut short when the time of day is set.
struct Lsp_Lock;
Lsp_Lock *lsp_lock_make();
void lsp_lock_free(Lsp_Lock *lock);
void lsp_lock(Lsp_Lock *lock);
void lsp_unlock(Lsp_Lock *lock);
// Wakes every thread waiting on the lock.
void lsp_wake(Lsp_Lock *lock);
// With the lock held: lets it go and waits until woken, until `milliseconds`
// have passed (-1: for ever), or for no reason at all (a spurious wake-up,
// which both systems allow), then takes it again. So callers wait in a loop
// on their own condition.
void lsp_wait(Lsp_Lock *lock, s64 milliseconds);

// Starts fn(data) on a new thread, detached: nothing waits for it, and it
// frees what it has when fn returns. False, with the reason for
// os_error_message, when it can't be started.
bool lsp_thread_start(void (*fn)(void *data), void *data);

// Milliseconds on a clock that only goes forward, the one the children's
// time limits use: GetTickCount64 on Windows, CLOCK_MONOTONIC on Linux.
s64 lsp_milliseconds();

// The processors the system has online, at least 1: how many checks may run
// at once (at most 4 of them).
s32 lsp_processor_count();

// This program's own file, absolute, for starting rig lsp-check: the same
// executable, whatever the editor called it by, in *path. Windows:
// GetModuleFileNameW, with room grown until the path fits; Linux:
// /proc/self/exe's target. False, with the reason for os_error_message,
// when the system can't say (Linux without /proc mounted).
bool lsp_executable_path(Arena *a, String *path);

// Appends `count` bytes to `buffer` at once, the room doubling as
// array_add's does, or more when they need more.
inline void lsp_append(Array<u8> *buffer, const u8 *bytes, s64 count) {
    if (count <= 0) return;
    s64 needed = buffer->count + count;
    if (needed > buffer->capacity) {
        s64 doubled = buffer->capacity == 0 ? 8 : buffer->capacity * 2;
        array_reserve(buffer, needed > doubled ? needed : doubled);
    }
    memcpy(buffer->data + buffer->count, bytes, (size_t)count);
    buffer->count = needed;
}

// A stop for one child: any thread may call lsp_stop, any number of times,
// and lsp_run_child, waiting on it with the child, then ends the child at
// once. Once stopped it stays so. Windows: a manual-reset event; Linux: a
// non-blocking pipe, which poll waits on with the child's pipes, written a
// byte to stop. Made before the worker starts and freed only once the
// worker has finished, so it never dangles. lsp_stop_make gives null, with
// the reason for os_error_message, when the system has no room for one
// (Linux: no descriptors left).
struct Lsp_Stop;
Lsp_Stop *lsp_stop_make();
void lsp_stop(Lsp_Stop *stop);
void lsp_stop_free(Lsp_Stop *stop);

// How lsp_run_child's child ended.
enum Child_End {
    CHILD_EXITED,       // it ended by itself (a crash included): result holds its status and output
    CHILD_TIMED_OUT,    // it, or what it started, ran past the time limit and was killed
    CHILD_STOPPED,      // lsp_stop ended it
    CHILD_NOT_STARTED,  // it couldn't be started: *why says why
};

// Runs argv[0] with the other arguments exactly as given, in `directory`
// (empty: this process's), with `input` on its stdin, then the end of its
// input, and its stdout and stderr read into result->out and err, all at
// once, so a child that writes while it reads never waits on this one.
// argv[0] is a path, used as it is (no search, no .exe added); a relative
// one is from this process's directory, whatever the child's. Of its
// stderr only the first `err_max` bytes are kept (0: all of them): the rest
// is read as it comes, so the child never waits on a full pipe, and
// dropped, its count in *err_dropped (when not null). So a child that
// writes without end (a #run printing in a loop) doesn't fill this
// process's memory until its time limit.
//
// It waits for the child to end and for its stdout to end (something the
// child started may still hold it), within `milliseconds` (0: no limit) and
// until `stop` (null: none) is stopped. Its stderr's end isn't waited for
// once both have ended, since something the child started may hold it long
// after (a #run's `system("sleep 30 &")`): what it holds then is read, and
// the rest dropped. The input is written until both have ended; then the
// rest is dropped, even when something the child started still holds its
// stdin. Late or stopped, the child and everything it started are killed:
// on Windows it runs in a job of its own, which also kills them when the
// job's handle closes, at the end of every run and when this process dies,
// however it dies, so nothing it started outlives the check; on Linux in a
// process group of its own, which is killed at the end of every run too, so
// nothing it started outlives the check unless it left the group (setsid or
// setpgid, as a daemon or a runner with a time limit of its own does),
// which a process group, unlike a job, can't hold. What it wrote until then
// is in result.
//
// result->exit_code is the child's status, on Linux 128 + the signal that
// ended it, as os_run_for gives it (a crash is an exit: 0xC0000005 on
// Windows, 139 on Linux); result->timed_out is set for CHILD_TIMED_OUT.
// *why is set only for CHILD_NOT_STARTED, from this thread's own error
// code. A child that ends without reading its input is fine. Safe to call
// from several threads at once, each with its own arena.
Child_End lsp_run_child(Arena *a, Array<String> argv, String directory, String input, s64 milliseconds,
                        Lsp_Stop *stop, Process_Result *result, String *why, s64 err_max = 0,
                        s64 *err_dropped = nullptr);

// The server's own stdin and stdout, which carry the protocol: bytes, never
// text. lsp_stdio_binary makes the C library's stdin and stdout binary on
// Windows (_setmode), so nothing in the process ever turns a \n into \r\n
// on them or stops at a Ctrl+Z; nothing on Linux. lsp_read_stdin reads at
// most `size` bytes, as many as have come: 0 at the end of the input, a
// closed pipe included, -1 on an error. lsp_write_stdout writes all of
// `bytes` on the handle itself, bypassing the C library's buffer, or gives
// false.
void lsp_stdio_binary();
s64 lsp_read_stdin(u8 *buffer, s64 size);
bool lsp_write_stdout(String bytes);

// rig lsp-check's stdout (lsp_check.h), which carries the index and nothing
// else, kept aside from everything the program it checks may print.
// lsp_check_stdio runs first thing, before anything can print: it points
// the C library's standard output at standard error, every C library the
// process has, and keeps the original in *out, for lsp_check_write alone.
// - On Windows rig's own C runtime is linked in statically, and the C a
//   #run calls is ucrtbase.dll's (os_find_c_function), a second C runtime
//   with its own stdout, and a library may bring msvcrt.dll's, a third:
//   each is flushed and has its descriptor 1 made a copy of its 2 (_dup2),
//   and the process's standard output handle is made its standard
//   error's, which a program a #run starts inherits. Each _dup2 closes the
//   handle its descriptor 1 held, the original, which all of them share:
//   so the original is first protected from closing, which makes every
//   close of it fail harmlessly (the C runtimes ignore that failure), and
//   the handle is never closed twice, nor its value given to another and
//   that one closed. In a process being debugged, each refused close also
//   raises STATUS_HANDLE_NOT_CLOSABLE, which is handled while the _dup2
//   calls run, so a debugger sees no more than a first-chance exception,
//   one for each C runtime whose 1 held the original. It's kept, not
//   inherited by any program a #run starts, whose output would otherwise
//   hold the index's pipe open.
// - On Linux, first, the server's death, which nothing else would tell it
//   (lsp_run_child's process group dies with no parent): the death signal
//   (PR_SET_PDEATHSIG) is SIGTERM, whose handler kills the child's
//   process group, everything a #run started with it, when the child leads
//   one, as lsp_run_child starts it, else ends the child alone (status 1).
//   It comes when the thread that started the child ends, which for the
//   server is its worker, waiting on the child until it ends. A server
//   that died before the signal was asked for is seen once it is: the
//   parent must then be the server, whose pid rig lsp gives each child in
//   its environment, RIG_LSP_SERVER_PID (lsp_export_server_pid), or,
//   without it (a check run by hand or by a test), the parent it had when
//   it started; any other parent, an orphan's (init or a subreaper), gives
//   false, ESRCH, so a check never runs on for nobody. The variable is
//   taken out of the environment, so nothing a #run starts inherits it.
//   Then descriptor 1 is copied, close-on-exec, kept, and made a copy of 2.
// False with the reason for os_error_message.
struct Lsp_Check_Out;
bool lsp_check_stdio(Lsp_Check_Out **out);
// Puts this process's pid in its environment as RIG_LSP_SERVER_PID, which
// every rig lsp-check it starts inherits, for lsp_check_stdio (Linux;
// nothing on Windows, whose job ends a check with the server). rig lsp
// calls it first, before any thread starts: setenv isn't safe while
// another thread may read the environment.
void lsp_export_server_pid();
// Writes all of `bytes` on the original stdout, once every C library's
// streams are flushed, so nothing they hold comes after. False with the
// reason for os_error_message.
bool lsp_check_write(Lsp_Check_Out *out, String bytes);
