// os.h: what Rig needs from the operating system: files, directories,
// running other programs (the linker, the tests' programs), a clock for
// timing the compiler's phases, the compiler's stack, and, for compile-time
// execution, address space and the system's C functions by name. One
// interface, two implementations: os_windows.cpp and os_linux.cpp; all.cpp
// includes the host's.
//
// Paths are UTF-8 Strings on both systems; on Windows either slash works.
// A function that fails returns false (or null) and remembers why, for
// os_error_message.

#pragma once

#include "base.h"

#include <setjmp.h>  // jmp_buf, for os_leave_c_call

// The whole file into the arena. False if it can't be read, and for what
// isn't a file: a directory, whose size says nothing of its contents (an
// empty one's is 0 on some file systems, btrfs's), or, on Linux, a pipe or
// a device, which could make the reading wait forever.
bool os_read_file(Arena *a, String path, String *out);

// `size` bytes, all zero, in pages of their own, which take no memory until
// they're touched; null when there's no room for them. Windows: VirtualAlloc,
// as the calloc rig has there, LLVM's libraries' own, writes every byte.
// Linux: calloc, which gives a large block so.
void *os_zeroed_pages(u64 size);
void os_free_pages(void *pages);

// The file's bytes as os_read_file would read them, but a part at a time,
// each given to `take` with `context` as it's read, never all at once: for
// a file too big to hold whole, a cached tree's (up to 1 GiB) hashed back
// from the disk. A part is at most 1 MiB, held in a buffer of the call's
// own and gone once `take` returns. `take` returns whether to go on: false
// ends the reading there, the rest of the file never read (a reader of a
// file's first bytes needs no more), and the call is still true. False,
// with the reason, when the file can't be opened or read, as os_read_file
// would refuse it (a directory, a pipe), the parts given before it then
// being all there was.
bool os_read_file_parts(String path, bool (*take)(void *context, String part), void *context);

// True if os_read_file could read the file, which is opened to see and
// closed, never read: for rig build's --link files, which the linker reads
// (a static library can be hundreds of megabytes), and rig bindings'
// header, which clang reads. False, with the reason os_read_file would
// give, if it can't be.
bool os_file_readable(String path);

// Everything on standard input, to its end, into the arena: the bytes as
// they come, with no text-mode translation (a "\r\n" stays two bytes, as
// os_read_file would read it from the file). False if it can't be read.
bool os_read_stdin(Arena *a, String *out);

// Creates or replaces the file with exactly these bytes.
bool os_write_file(String path, String data);

bool os_file_exists(String path);

// Whether `path` names a regular file: there, and not a directory (nor, on
// Linux, a pipe, a device or a socket; on Windows, a device), a symbolic
// link followed on both: a link to a file is one, a dangling link none.
// The loader looks for a project's rig.lock so (load.h), where a directory
// of that name doesn't count. False otherwise, with the reason when it
// isn't there.
bool os_is_file(String path);

// The file's identity, in id: the same for one file whatever path names it
// (through a symbolic link, with "." and "..", in another case on Windows),
// and different for another file, so the loader reads each file of a
// program once (load.h). A directory has one too. Linux: stat's st_dev and
// st_ino, and 0; Windows: the volume's serial number and the file's 128-bit
// id (FILE_ID_INFO), in two, or, on a file system without 128-bit ids, its
// 64-bit index and 0. False when the file isn't there or can't be reached,
// and when its inode or file id is 0: some file systems (a network
// share's, say) give every file 0, which would make every file the same
// one, so 0 is taken as no id at all (os_error_message says why).
bool os_file_id(String path, u64 id[3]);

// `path` with its letters' case folded as the system folds names': on
// Windows, where a name's case doesn't matter, every letter in upper case
// (ä as Ä, not only a as A), as the invariant locale has it, close to the
// table NTFS compares names by; on Linux, where case does matter, `path`
// itself; on macOS, as on Windows where its volume ignores case
// (os_folds_case), each character in upper case as a UTF-8 locale has it
// (a byte that isn't UTF-8 kept as it is), and `path` itself where it
// doesn't. For knowing a file with no id (os_file_id) by its path: two
// names of one file that differ in case alone fold to one.
String os_fold_case(Arena *a, String path);

// `text` folded as os_fold_case folds a path on a volume that ignores case
// when `folds` (os_folds_case), else itself: for a name whose volume is
// its directory's, not the one rig runs from, or a part of a path. On
// Linux always itself.
String os_fold_case_as(Arena *a, String text, bool folds);

// True when the volume `path` is on compares names without their case:
// always on Windows, never on Linux, and on macOS as the volume says
// (pathconf's _PC_CASE_SENSITIVE), which ignores case by default and may
// not. A path that isn't there is on its nearest ancestor's volume that
// is, a relative one with none the current directory's. A volume that
// can't say is taken to compare names exactly.
bool os_folds_case(String path);

// Creates one directory (not its parents). True if it exists already.
bool os_make_directory(String path);

// Creates one directory (not its parents) that isn't there yet, in the one
// step that looks and makes it, so no two callers, in this process or any
// other, both get it. False when anything is at `path` already, a
// directory or not, *taken then true, with the system's "already exists"
// reason; false with *taken false when it can't be made for another
// reason. For the cache's temporary directories (cache.h).
bool os_make_new_directory(String path, bool *taken);

// What a path names, by the entry itself: a link is FILE_KIND_LINK, never
// followed, whatever it reaches or if it reaches nothing, also when the
// path ends in a separator ("x/link/"). Linux: lstat's type, a pipe, a
// device and a socket being FILE_KIND_OTHER; Windows: a
// reparse point that names another file, a symbolic link or a junction
// (a "name surrogate", as Windows calls them), is a link, while one that
// only stores a file differently (OneDrive's files kept online, a
// deduplicated one) is the file or directory it is, and a device, NUL say,
// is FILE_KIND_OTHER. FILE_KIND_NONE when nothing is there, or it can't be
// looked at (os_error_message says why). For the cache (cache.h), which
// refuses a link in a library's tree and must remove one as a link.
enum File_Kind { FILE_KIND_NONE, FILE_KIND_FILE, FILE_KIND_DIRECTORY, FILE_KIND_LINK, FILE_KIND_OTHER };
File_Kind os_file_kind(String path);

// Creates a directory and every parent it lacks, as mkdir -p does. True
// when it exists already. False when it can't be made, or something on the
// way is a file, with the reason of the directory that failed.
bool os_make_directories(String path);

// Renames the directory `from` to `to`, on the same file system, in one
// step: anyone looking sees it at one name or the other, never half moved.
// False when anything is at `to` already, an empty directory too, with the
// system's "already exists" reason: a rename never replaces. Linux:
// renameat2 with RENAME_NOREPLACE, where rename(2) would replace an empty
// directory; on a file system without it (EINVAL), or a kernel older than
// 3.15, which has no renameat2 (ENOSYS), `to` is looked at first
// and then renamed, which leaves a moment for another process to make an
// empty `to` in between. Windows: MoveFileExW, which refuses an existing
// `to` itself. While another program (an antivirus, the search indexer)
// holds a file inside, Windows refuses with ERROR_ACCESS_DENIED or
// ERROR_SHARING_VIOLATION, so those are tried again for up to 2 seconds, as
// Go's module cache does.
bool os_rename_directory(String from, String to);

// Renames the file `from` to `to`, replacing `to` if it's there, in one
// step: a reader sees the old file or the new one, never part of either.
// For rewriting a file that others read, rig.lock or rig bindings' output,
// after writing the new bytes beside it. Linux: rename(2), `from` first
// given the mode of the `to` it replaces, so a lock only its owner may read
// stays so; Windows: MoveFileExW with MOVEFILE_REPLACE_EXISTING and
// MOVEFILE_WRITE_THROUGH, tried again as os_rename_directory is.
bool os_replace_file(String from, String to);

// Removes `path` and, when it's a directory, everything in it, at any
// depth. A link is removed as a link, never followed, also when the path
// ends in a separator: what it reaches is left, a directory's files too.
// On Windows a read-only file is removed as well. True when nothing is
// left, which includes nothing having been there; false at the first entry
// that couldn't be removed, the rest left.
// Linux: each directory is opened by name within its parent, refusing a
// link (O_NOFOLLOW), so a directory swapped for a link while the tree is
// removed isn't followed either; only a few are open at once, whatever the
// tree's depth.
bool os_remove_tree(String path);

// This process's id: no other running process on this system has it,
// though a later one may, and so may one in another PID namespace (another
// container). The cache names its temporary directories with it (cache.h),
// rig get the rig.lock it writes before renaming it into place
// (package.h), and rig bindings its output's (bindings.h).
u64 os_process_id();

// Whether a process with the id `pid` is running on this system, as far as
// this process can see: false when there's none, so one that has ended,
// for the cache to remove the temporary directories it left (cache.h).
// One that has ended may have been followed by another with its id, which
// counts as running; and one in another PID namespace (another container)
// can't be seen, so counts as gone. Linux: kill with no signal, which
// fails with ESRCH only when there's no such process (EPERM, one of
// another user's, is running); Windows: OpenProcess, which fails with
// ERROR_INVALID_PARAMETER only then, and a process that opens is running
// until its exit code is set. Windows ignores an id's low two bits, so P
// counts as running while P with them cleared does: harmless for the
// cache, which then keeps more.
bool os_process_alive(u64 pid);

// This machine's name, as the system gives it (Linux: gethostname;
// Windows: GetComputerNameExW's DNS host name), in the arena; empty when
// it gives none. The cache names its temporary directories with it too
// (cache.h), since one may be shared by machines (a network file system),
// whose processes' ids say nothing of each other's.
String os_host_name(Arena *a);

// How long ago `path` was last modified, in whole seconds, by this
// system's clock, into *seconds: negative when its time is ahead of the
// clock (a file server's clock ahead of this one's). A link's own time,
// not followed. False when there's nothing at `path`, or it can't be
// looked at. For the cache's temporary directories, which are removed only
// once they're old (cache.h).
bool os_file_age(String path, s64 *seconds);

// The names in a directory, without "." and "..", sorted bytewise, added to
// names (allocated in the arena).
bool os_list_directory(Arena *a, String dir, Array<String> *names);

// The directory holding the running program, without a trailing separator.
String os_executable_directory(Arena *a);

// Windows' system directory, where its own DLLs are, as
// GetSystemDirectoryW gives it (C:\WINDOWS\system32), without a trailing
// separator, in the arena: where a #system_library's NAME.dll is (spec
// 7.6). Empty on Linux, which has none, and when Windows doesn't say.
String os_system_directory(Arena *a);

struct Process_Result {
    s32 exit_code;
    String out;      // everything the program wrote to stdout
    String err;      // and to stderr
    bool timed_out;  // os_run_for gave up on it and killed it
    // Timed out though the program itself had ended: what kept its output
    // open was another process holding it, one it started, say. Linux and
    // macOS; false on Windows.
    bool ended_first;
};

// Runs argv[0] with the other arguments exactly as given. argv[0] is a path
// (it has a slash, either kind), used exactly as given (no .exe added), or a
// bare name, searched for in the PATH (on Windows with .exe added). Waits
// for the program and captures its output; its stdin is empty (but see
// os_run_with_input). False only when the program couldn't be started; a
// program that runs and fails gives true and its exit code.
//
// os_run and the runners below it (os_run_in, os_run_for,
// os_run_with_input, os_run_with_stdin_open, os_run_merged) may run on
// several threads at once, as bin/run-tests runs its tests (issue #334):
// on Windows a program inherits only its own pipes, never those of a
// program another thread runs, which would keep that one's output from
// ending until this one did; on Linux a write to a program that has gone
// fails with EPIPE, its SIGPIPE blocked on the writing thread alone, never
// ignored for the whole process. On Linux every program starts with
// SIGPIPE's default action and no signal blocked, whatever the caller's.
// Every program gets this process's environment, with the changes
// os_child_environment gave the thread that starts it.
bool os_run(Arena *a, Array<String> argv, Process_Result *result);

// Runs argv[0] with the other arguments exactly as given (as os_run), in the
// current directory, with the program using this process's own stdin, stdout
// and stderr: what it writes appears as it writes it, and it reads what this
// process would. Waits for it and gives its exit status in *exit_code, or,
// on Linux, 128 plus the signal that ended it, as a shell does. This
// process's own stdout and stderr are flushed first. The program doesn't
// outlive this process: on Windows it runs in a job that ends it, and what
// it started, when this process ends, however it ends, while a Ctrl+C or a
// Ctrl+Break at the console, which reaches the program too, is left to it
// (this process ends when it does); on Linux SIGINT, SIGTERM and SIGHUP are
// passed on to it while it runs (a SIGKILL can't be: an editor ends this
// process's group, which the program is in), and when the one passed on
// ends it, this process ends by that signal too, and doesn't return. False
// only when the program couldn't be started.
bool os_run_attached(Arena *a, Array<String> argv, s32 *exit_code);

// The program's arguments, argv[0] included, as UTF-8. On Linux that's
// argv; on Windows main's argv is in the ANSI code page (a path like
// C:\Users\João wouldn't survive), so they're the C runtime's wide ones
// instead, split from the UTF-16 command line by the same rules. The
// first call on Windows has the C runtime build its wide arguments, which
// it keeps: call it from one thread.
Array<String> os_arguments(Arena *a, int argc, char **argv);

// The current directory, without a trailing separator. On Linux, by the
// name it was reached by, $PWD, when that names it (os_linux.cpp says why).
String os_current_directory(Arena *a);

// The value of the environment variable `name`, as UTF-8, in the arena: for
// where the cache is (cache.h). False when it isn't set; one set to "" is
// set, and empty. Windows: GetEnvironmentVariableW, the process's own
// variables in UTF-16, so a value outside the ANSI code page, a path like
// C:\Users\João, comes through whole, as getenv's in the C runtime's copy
// wouldn't; Linux: getenv, its bytes as they are.
bool os_environment(Arena *a, String name, String *value);

// `path` made absolute, from the current directory, in the system's own
// form, into the arena; nothing on disk is looked at, so it needn't exist.
// Windows: GetFullPathNameW's, so "/x.obj" is the current drive's root's
// x.obj, "C:x.obj" C:'s current directory's, and every '/' a '\'; Linux:
// one starting with '/' as it is, any other after os_current_directory and
// a '/', its ".." segments left for the system to follow, as it would have
// (base.h's path_absolute takes them away by the text, which through a
// symbolic link names another directory). For rig build's --link files,
// which the linker is given so: a name starting with '-', '@' or, on
// Windows, '/' would otherwise be read as an option or a response file of
// its own.
String os_absolute_path(Arena *a, String path);

// The file `path` names, by the path that reaches it with no link on the
// way: every symbolic link (on Windows a junction too) followed, absolute,
// in the arena. For rewriting a file that may be a link: rig get writes
// rig.lock beside the file a link reaches and renames it over that file,
// so the link stays a link (package.h). `path` itself when it can't be
// followed (nothing is there, or a link reaches nothing). Linux: realpath;
// Windows: GetFinalPathNameByHandleW of the file opened, without its \\?\.
String os_real_path(Arena *a, String path);

// os_run, with the program started in `directory`. A relative path in
// argv[0] is still relative to the caller's directory.
bool os_run_in(Arena *a, Array<String> argv, String directory, Process_Result *result);

// os_run_in, giving up after `seconds` (0: never): if by then the program
// hasn't ended, or something it started still holds its stdout or stderr,
// the program and everything it started are killed and timed_out is set.
// What it wrote until then is in out and err. directory may be {}: the
// caller's. On Windows, with a time limit, the program and what it starts
// end at once when they crash, without Windows Error Reporting (each
// process in the job that holds them ends at once on an unhandled
// exception, JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION, as
// SEM_NOGPFAULTERRORBOX would make it), whatever the caller's error mode;
// and whatever is still running in that job is killed when the program has
// ended, and when this process ends, however it ends
// (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE).
bool os_run_for(Arena *a, Array<String> argv, String directory, s32 seconds, Process_Result *result);

// os_run_for, with `input` on the program's stdin instead of nothing: the
// program reads those bytes, exactly, then the end of its input. A program
// that ends, or is killed, before reading them all is fine: the rest is
// dropped. Empty input is the same as os_run_for's empty stdin.
bool os_run_with_input(Arena *a, Array<String> argv, String directory, s32 seconds, String input,
                       Process_Result *result);

// os_run_for, with the program's stdin a pipe that nothing is written to
// and that stays open while the program runs: a program that reads it
// waits until it's killed (give it seconds). For a test that a program
// doesn't read its stdin before something else, or at all.
bool os_run_with_stdin_open(Arena *a, Array<String> argv, String directory, s32 seconds, Process_Result *result);

// os_run_for, with the program's stdout and stderr both the one pipe, as a
// shell's `2>&1` makes them: everything it wrote is in out, in the order it
// reached the pipe, and err is empty. For a test of the order a program's
// output and its error messages come out in.
bool os_run_merged(Arena *a, Array<String> argv, String directory, s32 seconds, Process_Result *result);

// A change to the environment a program is started with
// (os_child_environment): `name` set to `value`, or, with `unset`, taken
// away. UTF-8, as os_environment gives a value.
struct Os_Variable {
    String name;
    String value;
    bool unset;
};

// Gives the programs this thread starts from now with os_run and the
// runners below it this process's environment with `changes` made to it,
// `count` of them in order (a later change to a name wins), until it's
// called again; 0 changes (`changes` may then be null) gives them this
// process's environment as it is, as every thread's start does. The
// process's own environment isn't changed, so threads that each give
// their own changes, at once, don't see each other's: for bin/run-tests,
// whose tests run on several threads and each set variables for their own
// programs (issue #334). rig never calls it. The caller keeps `changes`
// alive until the next call. The environment is read as each program
// starts, so it's the process's of that moment. Windows: an environment
// block in UTF-16 (CREATE_UNICODE_ENVIRONMENT), its names compared without
// regard to case, as Windows compares them, and sorted, as Windows wants a
// block sorted, by name without regard to case (CompareStringOrdinal); a
// bare argv[0] is still searched for in this process's PATH. Linux: an
// envp for posix_spawnp, its names compared byte for byte, which also
// still searches this process's PATH. os_run_attached, which only rig
// uses, takes this process's environment as it is.
void os_child_environment(const Os_Variable *changes, s64 count);

// Why the last failing os_ function on this thread failed, as a sentence
// from the system: each thread has its own, so another thread's failure
// meanwhile doesn't change it.
String os_error_message(Arena *a);

// Nanoseconds on a clock that only goes forward, from some fixed point (the
// system's start, say), for timing what the compiler does: one reading
// means nothing alone, only the difference of two. Fine enough for a phase
// that takes microseconds. Windows: QueryPerformanceCounter, not the
// timeouts' GetTickCount64, whose steps are 10-16 ms. Linux: clock_gettime's
// CLOCK_MONOTONIC, the timeouts' clock, read to the nanosecond instead of
// the millisecond. Neither follows the time of day, which jumps when it's
// set.
s64 os_nanoseconds();

// The stack the compiler works on, on every system (issue #77): the parser,
// the checker and lowering recurse a level at a time, up to MAX_DEPTH
// (ast.h), and the main thread's stack is the system's, 1 MB on Windows and
// `ulimit -s` (8 MB, usually) on Linux. rig, and the unit tests, do their
// work on a thread with this much instead (os_run_on_stack), as clang and
// rustc do, so every system has the same room, well past what the limits
// need.
const u64 RIG_STACK_SIZE = 8 * 1024 * 1024;

// Runs fn(data) on a new thread with a stack of stack_size bytes, and waits
// for it to end. False, with nothing run, when the thread can't be made.
// Linux and macOS: the waiting thread blocks every signal from before the
// new one starts, so one sent to the process goes to fn's, which runs with
// the caller's signal mask.
// When C was left during fn or before (os_leave_c_call), the new thread
// flushes C's streams, both C runtimes' on Windows, once fn has returned:
// the caller may not be able to.
bool os_run_on_stack(u64 stack_size, void (*fn)(void *data), void *data);

// The size of the calling thread's stack, as the system reports it: the
// whole of it, used or not (what was reserved for it on Windows; the
// thread's attributes on Linux, `ulimit -s` for the main thread). 0 if the
// system won't say.
u64 os_stack_size();

// Whether the calling thread is the program's main thread, the one main()
// started on.
bool os_on_main_thread();

// Compile-time execution (issue #114).

// Notes the signals the calling thread blocks, for os_put_back_signals and
// os_leave_c_call. Called as a run starts. Windows has no signals to block:
// nothing.
void os_note_signals();

// Has the calling thread block the signals os_note_signals noted, and no
// others. Called as a run ends: a signal that the run's C blocked and never
// unblocked, Ctrl+C's say, would otherwise not stop the compiler for the
// rest of its work, nor the programs it starts, which inherit what this
// thread blocks (os_run_attached). Windows: nothing.
void os_put_back_signals();

// Goes back to `at`, set with _setjmp by a function still running on this
// thread, over the frames of the C it called, as C's own longjmp out of a
// callback does. No frame is unwound, on Windows either, where longjmp
// would run the C's exception handlers. On Linux and macOS the signals
// blocked are os_note_signals's again: the C may have been a signal's
// handler, which runs with that signal blocked. Returns only when it can't
// go back, on Windows alone: once the process is ending and its DLLs are
// being told, when no other thread runs, and on a fiber's stack.
void os_leave_c_call(jmp_buf at);

// Ends the process with `status` when os_leave_c_call has gone back once,
// without running what exit runs: the C left may hold a lock that exit
// waits for, exit's own when exit called it, or a stream's. C's streams are
// flushed already, by the thread os_run_on_stack started. Otherwise
// nothing. main calls it last.
void os_end_if_c_was_left(int status);

// Writes `message` on stderr and ends the process at once with status 1.
// C's stdout is flushed first, on Windows ucrtbase.dll's stdout and stderr
// too, unless its lock may never be free: once C was left, on Linux and
// macOS, when another thread holds it, and on Windows, where that can't be
// asked, always. Nor is it on Windows once the process is ending and its
// DLLs are being told, as a thread that held the lock is gone. Callable from
// any thread, from a signal's handler and while the process ends. When
// several threads call it, one writes its message, and the others wait for
// the process to end.
[[noreturn]] void os_end_with(const char *message);

// Has a crash of the process flush every C stream first (issue #264): when
// C that compile-time code calls faults or calls abort, what it and the
// code printed before is still in C's buffers, stdout's and those of files
// the code opened, and would be lost with the process. These are the
// compiler's own C library's streams, the ones the interpreter's C writes
// through (spec 10.8). The flush runs in the crash's own thread and then
// lets the crash go on unchanged, so the process still dies of the same
// fault or signal, with the same status. Windows: a top-level exception
// filter (SetUnhandledExceptionFilter), which calls the one it replaced;
// a SIGABRT handler (signal), as the C runtime's abort reports through
// SIGABRT, not an exception (the only SIGABRT this runtime sees: C the
// compiler runs calls its abort, interp_c_functions.cpp's table's, but
// ucrtbase.dll's raise, not in that table, with signals of its own); and
// an invalid-parameter handler (_set_invalid_parameter_handler), for a C
// runtime function given an invalid argument, which fails fast as the
// default handler does. Linux: one handler for SIGSEGV, SIGBUS, SIGILL,
// SIGFPE and SIGABRT (sigaction, SA_RESETHAND), which flushes and raises
// the signal again, now with the default action, so a signal sent with
// raise or kill ends the process as surely as a fault or abort does; a
// signal sent with kill goes to the whole process, and runs the handler in
// the thread doing the work because os_run_on_stack's waiting thread
// blocks every signal. Process-wide and idempotent: the first call
// installs it, from any thread, and later ones do nothing.
//
// Once C was left (os_leave_c_call), a stream's lock may never be free, so
// a crash on any thread but the one that left it flushes stdout alone, and
// only when no other thread holds its lock; on Windows it flushes nothing.
//
// Some crashes it can't help: one inside stdio itself (printf faulting on
// a bad string while it holds stdout's lock), where the flush re-enters the
// stream on the same thread, whose lock is recursive, so it doesn't
// deadlock but may write the partial line garbled, and a second fault there
// ends the process with the default action, as with no hook; a C stack
// overflow on Linux and macOS, where the handler has no stack to run on (no
// sigaltstack), so the process dies as it would with no hook (on macOS of
// SIGILL, whatever the signal was); a failed stack protector check on macOS,
// whose libSystem ends the process with SIGABRT, running no handler; and any
// other fail-fast on Windows (a corrupt heap, a stack buffer overrun's
// check), which ends the process at once, running no handler.
void os_flush_streams_on_crash();

// A function of the system's C library or of the OS, by name, for
// compile-time C calls, or null. Linux: dlsym on dlopen("libc.so.6",
// RTLD_LAZY | RTLD_NOLOAD), then on libm.so.6's, taken the same way (libc,
// the dynamic loader it depends on, and libm, as 10.6 links a program
// against libc.so.6, the loader and libm.so.6, in that order); what libc.so.6
// doesn't export and Rig's runtime defines in a program (atexit,
// at_quick_exit, pthread_atfork) is looked up before this, in the
// compiler's own table.
// Windows: GetProcAddress in kernel32.dll, then in ucrtbase.dll
// (LoadLibraryW once); the standard C library's functions are looked up
// before this, in the compiler's own table. Null isn't a failure: a name
// nothing has leaves os_error_message as it was.
void *os_find_c_function(String name);

// Called before a compile-time call of the C function at f, so that what C
// writes through a C runtime other than the compiler's own comes out in
// order with what the compiler's own copies of C's functions buffered, as
// it does in the built program (spec 10.8, issue #287). On Windows the
// compiler links its C runtime statically, so its printf writes into a
// stdout buffer of its own, and a library's C, or ucrtbase.dll's own
// functions, into ucrtbase.dll's. When f lies outside the compiler's own
// executable image, where the only C is its own copies
// (interp_c_functions.cpp's table), this flushes the compiler's stdout,
// then its stderr, and gives true: the caller then calls os_after_c_call
// once the call returns. kernel32.dll's functions count as another
// runtime's too, which needs no list of the system's DLLs: a raw WriteFile
// then comes out after what printf wrote before it, and ExitProcess keeps
// what printf wrote, as in the built program. Each such call pays for it:
// with nothing printed since the last one, some 25-40 ns (two flushes of
// empty buffers in each runtime, errno and the last error kept); when the
// code printed between two of them, the write of what it printed, so code
// that prints a line and calls a system or library function in a loop
// writes each line on its own, about 1 us a line to a pipe and 2 us to a
// file where a buffered line costs some 150 ns. The compiler's own copies
// are called with nothing flushed (false), so printf in a loop keeps its
// buffering. A flush can fail, on a closed stdout, and set errno and the
// thread's last error, which Rig code may read after the call: both are
// left as they were. The first such call, unless os_load_library did it
// already, also adds a handler to ucrtbase.dll's exit table, so that a
// library's C calling ucrtbase.dll's exit does the compiler's exit work
// first, as the compiler's own exit would: the compiler's streams flushed,
// then ucrtbase.dll's, then the diagnostics found so far printed
// (diag_print_at_exit, spec 7.8). On Linux the compiler and every
// library share glibc's one set of streams, and its one exit, so nothing
// needs doing: always false.
bool os_before_c_call(const void *f);

// Called after a C call os_before_c_call gave true for: on Windows,
// flushes ucrtbase.dll's stdout, then its stderr, so that what the C
// wrote there comes out before anything the code prints next, ucrtbase's
// errno and the thread's last error left as they were. Only ucrtbase.dll's
// streams: the one C runtime every library built for Rig, raylib among
// them, and the built program itself write through. A library built
// against msvcrt.dll, or with its own static copy of a C runtime, keeps
// its output in a buffer of its own until it flushes it, as in the built
// program. Nothing when ucrtbase.dll, or a function it should have, can't
// be found; never called on Linux.
void os_after_c_call();

// The C locale of compile-time code and the compiler's own (spec 10.8,
// issue #273). A #run's setlocale sets the program's locale, which every C
// function the run calls follows, as in the built program; but the
// compiler's own C needs "C" whatever a run set: strtod reads float
// literals with a '.', snprintf writes the floats in messages and in
// instances' names, and LLVM, linked in with the same C runtime, writes
// floats with snprintf too. So the program's locale is the process's
// global one, which lasts from one run to the next, and the compiler's
// thread keeps a "C" locale of its own between runs, which nothing a run
// sets reaches. Windows: _configthreadlocale turns the thread's own locale
// off and on, with the "C" set again each time, about 0.5 us a run
// whatever the program's locale, only once a run has called setlocale
// (os_c_locale_will_change), and nothing before; Linux:
// uselocale, a few ns, always. Other threads always use the global
// locale; the compiler's other threads only move bytes through pipes.

// From here on, the calling thread's C functions use the global locale,
// the one setlocale sets: the program's. Called as a run starts. On
// Windows nothing is switched until a run has changed the locale: until
// then the global locale is "C", and the thread, with no locale of its
// own, follows it.
void os_c_locale_for_run();

// From here on, the calling thread's C functions use "C", a locale of the
// thread's own, and the global locale stays as the run left it, for the
// next run. Called as a run ends, however it ends, and before the
// diagnostics a run's exit ends the process with are printed (diag.cpp's
// print_at_exit), as that ends it inside the run. On Linux, nothing when
// glibc couldn't make the "C" locale_t, which it always can.
void os_c_locale_for_compiler();

// Called by a run's setlocale before it changes the locale (Windows'
// interp_setlocale): from then on, until os_c_locale_reset, runs switch to
// the global locale and back, and the calling thread, inside the run,
// follows the global locale from now on. Until then they don't need to:
// only this setlocale changes the compiler's global locale. Never called
// on Linux, whose setlocale is glibc's own, with the switches always made.
void os_c_locale_will_change();

// Puts the global locale back to "C", as a program starts in (on Windows
// both C runtimes': the compiler's own and ucrtbase.dll's, which a #run's
// setlocale sets too), the calling thread left in "C": the next
// interpreter's runs start there. Called as an interpreter is freed. A
// global locale that is "C" already is left alone.
void os_c_locale_reset();

// Loads the dynamic library at `path`, its handle in *library, for the
// process's life (nothing unloads it). A path with a directory in it (a
// slash, either kind on Windows, or there a drive's ':', as in C:lib.dll)
// is that file, relative to the current directory (C:'s, for C:lib.dll);
// a bare name (kernel32.dll, libm.so.6) is searched for as the system
// searches for a library. Windows: LoadLibraryExW, of the path made
// absolute, with LOAD_WITH_ALTERED_SEARCH_PATH, so the libraries it needs
// are looked for beside it first; Linux: dlopen with RTLD_NOW, so a symbol
// it needs and nothing has fails here rather than at its first call, and
// RTLD_LOCAL, so its names are found only through its handle. False, with
// *library null and the system's reason in *error (dlerror's, on Linux,
// without the path it starts with; on Windows with `path` for the %1 of a
// message that has one, "PATH is not a valid Win32 application"), in the
// arena. For a #run calling a library's function, which loads the
// library's dynamic file by its absolute path (interp.cpp's
// interp_load_library), for bin/unit-tests --interpret's --c-library
// (interp_add_c_library), and for rig bindings, which loads libclang from
// beside rig (bindings.h's clang_api_load). On Windows the first call, before
// it loads anything, adds os_before_c_call's handler to ucrtbase.dll's exit
// table: a library's C can call its exit with no call of C outside the
// compiler's own copies, from a comparison the compiler's own qsort calls.
bool os_load_library(Arena *a, String path, void **library, String *error);

// The function, or other symbol, `name` that `library` (os_load_library's)
// exports itself, or null: GetProcAddress, which searches only the file's
// own exports; dlsym, which searches the libraries the file needs too, so
// what it finds in one of those is refused, but for one the file re-exports
// on macOS, whose symbols are the file's own to the linker.
void *os_library_function(void *library, String name);
