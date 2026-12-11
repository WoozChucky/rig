// lsp_os_windows.cpp: lsp_os.h on Windows, through the Win32 API. It comes
// after os_windows.cpp in the unity build and calls its static helpers:
// append_quoted and to_wide for the child's command line, from_wide for
// paths, write_pipe (with Pipe_Writer) for the child's input, Thread_Start
// for a thread's function, and os_fail for the reasons os_error_message
// gives.

#include "lsp_os.h"

#include <fcntl.h>  // _O_BINARY, for lsp_stdio_binary
#include <io.h>     // _setmode, _fileno; _get_osfhandle and _dup2, for lsp_check_stdio

struct Lsp_Lock {
    SRWLOCK lock;
    CONDITION_VARIABLE wake;
};

Lsp_Lock *lsp_lock_make() {
    Lsp_Lock *lock = (Lsp_Lock *)heap_realloc(nullptr, sizeof(Lsp_Lock));
    InitializeSRWLock(&lock->lock);
    InitializeConditionVariable(&lock->wake);
    return lock;
}

// Neither needs freeing of its own: an SRWLOCK and a CONDITION_VARIABLE
// hold nothing but their few bytes.
void lsp_lock_free(Lsp_Lock *lock) {
    free(lock);
}

void lsp_lock(Lsp_Lock *lock) {
    AcquireSRWLockExclusive(&lock->lock);
}

void lsp_unlock(Lsp_Lock *lock) {
    ReleaseSRWLockExclusive(&lock->lock);
}

void lsp_wake(Lsp_Lock *lock) {
    WakeAllConditionVariable(&lock->wake);
}

// A wait of INFINITE milliseconds or more would be for ever, so a long one
// stops just short of it: the caller's loop waits again.
void lsp_wait(Lsp_Lock *lock, s64 milliseconds) {
    DWORD wait = INFINITE;
    if (milliseconds >= 0) wait = milliseconds >= (s64)INFINITE ? INFINITE - 1 : (DWORD)milliseconds;
    SleepConditionVariableSRW(&lock->wake, &lock->lock, wait, 0);
}

// The thread's function and data are copied to the heap, since the caller's
// may be gone before the thread runs; the thread frees the copy.
static DWORD WINAPI detached_thread_start(LPVOID start) {
    Thread_Start s = *(Thread_Start *)start;
    free(start);
    s.fn(s.data);
    return 0;
}

// Closing the thread's handle detaches it: the thread runs on, and its
// resources go when it ends.
bool lsp_thread_start(void (*fn)(void *data), void *data) {
    Thread_Start *start = (Thread_Start *)heap_realloc(nullptr, sizeof(Thread_Start));
    *start = {fn, data};
    HANDLE thread = CreateThread(nullptr, 0, detached_thread_start, start, 0, nullptr);
    if (!thread) {
        os_fail();
        free(start);
        return false;
    }
    CloseHandle(thread);
    return true;
}

s64 lsp_milliseconds() {
    return (s64)GetTickCount64();
}

s32 lsp_processor_count() {
    SYSTEM_INFO info = {};
    GetSystemInfo(&info);
    return info.dwNumberOfProcessors > 0 ? (s32)info.dwNumberOfProcessors : 1;
}

// GetModuleFileNameW says nothing of the room a path needs: given too
// little, it fills it all and gives its size. So the room doubles until the
// path is shorter, up to the longest path Windows has, 32,767 characters.
bool lsp_executable_path(Arena *a, String *path) {
    *path = {};
    for (DWORD capacity = MAX_PATH; capacity <= 65536; capacity *= 2) {
        wchar_t *wide = (wchar_t *)heap_realloc(nullptr, capacity * sizeof(wchar_t));
        DWORD n = GetModuleFileNameW(nullptr, wide, capacity);
        if (n > 0 && n < capacity) *path = from_wide(a, wide, (int)n);
        if (n == 0) os_fail();
        free(wide);
        if (n < capacity) return n > 0;
    }
    SetLastError(ERROR_INSUFFICIENT_BUFFER);
    os_fail();
    return false;
}

struct Lsp_Stop {
    HANDLE event;  // manual reset: once set, it stays set
};

Lsp_Stop *lsp_stop_make() {
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!event) {
        os_fail();
        return nullptr;
    }
    Lsp_Stop *stop = (Lsp_Stop *)heap_realloc(nullptr, sizeof(Lsp_Stop));
    stop->event = event;
    return stop;
}

void lsp_stop(Lsp_Stop *stop) {
    SetEvent(stop->event);
}

void lsp_stop_free(Lsp_Stop *stop) {
    CloseHandle(stop->event);
    free(stop);
}

// The system's sentence for `code`, as os_error_message gives
// os_last_error's: a worker's reason is its own thread's GetLastError(),
// which os_last_error, the process's one, could have changed under it.
static String child_error_reason(Arena *a, DWORD code) {
    wchar_t *message = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                 FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, code, 0, (wchar_t *)&message, 0, nullptr);
    if (!n) return string_printf(a, "error %lu", (unsigned long)code);
    // System messages end with ".\r\n"; Rig's own sentences don't.
    while (n > 0 && (message[n - 1] == L'\r' || message[n - 1] == L'\n' || message[n - 1] == L'.')) n--;
    String s = from_wide(a, message, (int)n);
    LocalFree(message);
    return s;
}

// Closes each handle that is open, and marks it closed.
static void close_handles(HANDLE *handles, s32 count) {
    for (s32 i = 0; i < count; i++) {
        if (handles[i]) CloseHandle(handles[i]);
        handles[i] = nullptr;
    }
}

// Waits for `object` within the time left before `deadline` (0: none), and
// until `stop` (null: none) is set. Both at once is the object's end: a
// child that has ended has ended. A wait that fails is taken as late, so
// the child is killed rather than waited for without a way to end.
//
// A wait takes a DWORD of milliseconds, INFINITE being for ever, and a time
// limit, an s64, can be longer: os_windows.cpp's time_left would keep only
// its low 32 bits, so a limit of 2^32 ms and 300 would be over in 300. A
// long wait stops just short of INFINITE instead, and waits again.
static Child_End wait_or_stop(HANDLE object, HANDLE stop, ULONGLONG deadline) {
    HANDLE handles[2] = {object, stop};
    for (;;) {
        DWORD wait = INFINITE;
        if (deadline) {
            ULONGLONG now = GetTickCount64();
            wait = now >= deadline ? 0 : deadline - now >= INFINITE ? INFINITE - 1 : (DWORD)(deadline - now);
        }
        DWORD n = WaitForMultipleObjects(stop ? 2 : 1, handles, FALSE, wait);
        if (n == WAIT_OBJECT_0) return CHILD_EXITED;
        if (n == WAIT_OBJECT_0 + 1) return CHILD_STOPPED;
        if (n != WAIT_TIMEOUT || GetTickCount64() >= deadline) return CHILD_TIMED_OUT;
    }
}

// Kills the child and everything it started (the job), waits for the child,
// then for the pipe threads, whose pipes end once nothing holds them. Only
// a process outside the job could still hold one (the child can give a copy
// of a handle to any process it can open), so, as run_process does, after a
// second the threads' ReadFile and WriteFile calls are cancelled, which ends
// them; again every 100 ms, in case a thread was between two calls.
static void kill_job(HANDLE job, HANDLE process, HANDLE *threads, DWORD thread_count) {
    TerminateJobObject(job, 1);
    WaitForSingleObject(process, INFINITE);
    DWORD wait = 1000;
    while (thread_count && WaitForMultipleObjects(thread_count, threads, TRUE, wait) == WAIT_TIMEOUT) {
        for (DWORD i = 0; i < thread_count; i++) CancelSynchronousIo(threads[i]);
        wait = 100;
    }
}

// A pipe read to its end on a thread of its own, as read_pipe reads it, but
// keeping only its first `max` bytes (0: all of them): the rest is read as
// it comes, so the child never waits on a full pipe, and dropped, counted
// in `dropped`.
struct Capped_Reader {
    HANDLE pipe;
    Array<u8> buffer;
    s64 max;
    s64 dropped;
};

static DWORD WINAPI read_capped(void *argument) {
    Capped_Reader *reader = (Capped_Reader *)argument;
    u8 chunk[65536];
    DWORD n;
    while (ReadFile(reader->pipe, chunk, sizeof chunk, &n, nullptr) && n > 0) {
        s64 keep = n;
        if (reader->max && reader->buffer.count + keep > reader->max) keep = reader->max - reader->buffer.count;
        lsp_append(&reader->buffer, chunk, keep);
        reader->dropped += n - keep;
    }
    return 0;
}

Child_End lsp_run_child(Arena *a, Array<String> argv, String directory, String input, s64 milliseconds,
                        Lsp_Stop *stop, Process_Result *result, String *why, s64 err_max, s64 *err_dropped) {
    RIG_ASSERT(argv.count > 0 && milliseconds >= 0);
    *result = {};
    if (err_dropped) *err_dropped = 0;
    Array<u8> line = {};
    for (s64 i = 0; i < argv.count; i++) {
        if (i) array_add(&line, (u8)' ');
        append_quoted(&line, argv[i]);
    }
    wchar_t *command_line = to_wide(a, {line.data, line.count});
    array_free(&line);

    // Three pipes: the child's stdin, stdout and stderr. They're made not
    // inheritable, and only the child's three ends are then made
    // inheritable, so this process's own ends never are, even for a
    // moment. Those three are named in the child's handle list
    // (PROC_THREAD_ATTRIBUTE_HANDLE_LIST), and CreateProcessW gives the
    // child those and nothing else: without the list, it would give every
    // inheritable handle of the process, the other running children's
    // ends among them, and a child that held another's pipe would keep
    // that one's output from ending until it did.
    HANDLE in_read = nullptr, in_write = nullptr, out_read = nullptr, out_write = nullptr, err_read = nullptr,
           err_write = nullptr;
    DWORD error = 0;
    if (!CreatePipe(&in_read, &in_write, nullptr, 0) || !CreatePipe(&out_read, &out_write, nullptr, 0) ||
        !CreatePipe(&err_read, &err_write, nullptr, 0)) {
        error = GetLastError();
    }
    HANDLE inherited[3] = {in_read, out_write, err_write};
    for (s32 i = 0; i < 3 && !error; i++) {
        if (!SetHandleInformation(inherited[i], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) error = GetLastError();
    }
    SIZE_T list_size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &list_size);
    LPPROC_THREAD_ATTRIBUTE_LIST list = (LPPROC_THREAD_ATTRIBUTE_LIST)arena_alloc(a, list_size, 16);
    bool list_made = !error && InitializeProcThreadAttributeList(list, 1, 0, &list_size);
    if (!error && !list_made) error = GetLastError();
    if (!error && !UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
                                             sizeof inherited, nullptr, nullptr)) {
        error = GetLastError();
    }

    // The child runs in a job that kills whatever is in it when its last
    // handle closes (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE). The only handle,
    // not inheritable, is this process's, closed at the end of the run, and
    // by Windows when this process ends, however it ends: so nothing the
    // child started outlives the check, and no child outlives the server.
    // TerminateJobObject kills the child and what it started (a program it
    // gave its stdout to would keep the pipe open). The child starts
    // suspended and joins the job before it runs, so nothing it starts
    // escapes. A child that can't join is killed and isn't started: run
    // untied, a check could outlive the server.
    HANDLE job = nullptr;
    if (!error) {
        job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits)) {
            error = GetLastError();
        }
    }

    // argv[0] is the application name, used as it is: CreateProcessW
    // searches the PATH only without one. A relative one is completed from
    // this process's directory, whatever the child's will be. No window:
    // the server runs under an editor that may have no console, where a
    // console program would get a window of its own, flashing up for each
    // check.
    PROCESS_INFORMATION process = {};
    if (!error) {
        STARTUPINFOEXW startup = {};
        startup.StartupInfo.cb = sizeof startup;
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = in_read;
        startup.StartupInfo.hStdOutput = out_write;
        startup.StartupInfo.hStdError = err_write;
        startup.lpAttributeList = list;
        wchar_t *application = to_wide(a, argv[0]);
        wchar_t *child_directory = directory.count ? to_wide(a, directory) : nullptr;
        if (!CreateProcessW(application, command_line, nullptr, nullptr, TRUE,
                            CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                            child_directory, &startup.StartupInfo, &process)) {
            error = GetLastError();
        } else if (!AssignProcessToJobObject(job, process.hProcess) || ResumeThread(process.hThread) == (DWORD)-1) {
            error = GetLastError();
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, INFINITE);
            CloseHandle(process.hProcess);
            CloseHandle(process.hThread);
            process = {};
        } else {
            CloseHandle(process.hThread);
        }
    }
    if (list_made) DeleteProcThreadAttributeList(list);
    // This process's copies of the child's ends close: the output's read
    // ends would otherwise never see the end, and once the child has gone,
    // writing its input must fail rather than fill a pipe nobody reads.
    HANDLE child_ends[3] = {in_read, out_write, err_write};
    close_handles(child_ends, 3);
    if (error) {
        HANDLE own_ends[4] = {in_write, out_read, err_read, job};
        close_handles(own_ends, 4);
        *why = child_error_reason(a, error);
        return CHILD_NOT_STARTED;
    }

    // A thread for each pipe (anonymous pipes can't be waited on): two
    // readers, and a writer when there's input, which closes its pipe once
    // it's all written. Without input, the pipe closes at once: the child
    // reads the end of its input. A thread that can't be made ends the run
    // before it began.
    Capped_Reader out = {out_read, {}, 0, 0}, err = {err_read, {}, err_max, 0};
    Pipe_Writer in = {in_write, input};
    LPTHREAD_START_ROUTINE routines[3] = {read_capped, read_capped, write_pipe};
    void *arguments[3] = {&out, &err, &in};
    HANDLE threads[3] = {};
    DWORD thread_count = 0;
    for (DWORD i = 0; i < (input.count ? 3u : 2u) && !error; i++) {
        threads[i] = CreateThread(nullptr, 0, routines[i], arguments[i], 0, nullptr);
        if (threads[i]) thread_count++;
        else error = GetLastError();
    }
    if (thread_count < 3) CloseHandle(in_write);  // no writer took it

    // First the child, then its stdout's end (something it started may
    // still hold the pipe), each within the time left and until the stop:
    // the stdout reader's thread, not the stderr reader's nor the writer's.
    // Its input is written until both have ended, as on Linux, and then the
    // rest is dropped, even when something the child started holds its
    // stdin: the job is killed however the run ended (late or stopped, the
    // child and everything it started; ended, whatever it started that runs
    // on), which ends the writer too. Its stderr's end isn't waited for:
    // something the child started may hold it long after the child has gone
    // (a #run's `system("start /b ping -n 30 127.0.0.1")`). Killing the job
    // closes every copy of the pipe a process in it held, and its reader
    // then reads what the pipe holds, to its end, as on Linux.
    ULONGLONG deadline = milliseconds ? GetTickCount64() + (ULONGLONG)milliseconds : 0;
    HANDLE stop_event = stop ? stop->event : nullptr;
    Child_End end = error ? CHILD_NOT_STARTED : wait_or_stop(process.hProcess, stop_event, deadline);
    if (thread_count && end == CHILD_EXITED) end = wait_or_stop(threads[0], stop_event, deadline);
    kill_job(job, process.hProcess, threads, thread_count);
    result->timed_out = end == CHILD_TIMED_OUT;
    close_handles(threads, 3);
    CloseHandle(out_read);
    CloseHandle(err_read);
    CloseHandle(job);

    DWORD exit_code = 0;
    GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);
    result->exit_code = (s32)exit_code;
    result->out = string_copy(a, {out.buffer.data, out.buffer.count});
    result->err = string_copy(a, {err.buffer.data, err.buffer.count});
    array_free(&out.buffer);
    array_free(&err.buffer);
    if (err_dropped) *err_dropped = err.dropped;
    if (end == CHILD_NOT_STARTED) *why = child_error_reason(a, error);
    return end;
}

// The job ends a check with the server, whenever the server dies.
void lsp_export_server_pid() {}

void lsp_stdio_binary() {
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
}

// ReadFile and WriteFile take at most 4 GiB less a byte at once; a read or
// write is held to 1 GiB, and a write goes on until it's done.
s64 lsp_read_stdin(u8 *buffer, s64 size) {
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (input == nullptr || input == INVALID_HANDLE_VALUE) return -1;
    DWORD n = 0;
    DWORD want = size > (1 << 30) ? (DWORD)(1 << 30) : (DWORD)size;
    if (!ReadFile(input, buffer, want, &n, nullptr)) {
        // A pipe whose writer has closed it reports its end this way.
        return GetLastError() == ERROR_BROKEN_PIPE ? 0 : -1;
    }
    return (s64)n;
}

// All of `bytes` on `output`; false when a write fails, GetLastError
// saying why.
static bool write_all(HANDLE output, String bytes) {
    s64 done = 0;
    while (done < bytes.count) {
        DWORD chunk = bytes.count - done > (1 << 30) ? (DWORD)(1 << 30) : (DWORD)(bytes.count - done);
        DWORD n = 0;
        if (!WriteFile(output, bytes.data + done, chunk, &n, nullptr)) return false;
        if (n == 0) {
            SetLastError(ERROR_WRITE_FAULT);
            return false;
        }
        done += n;
    }
    return true;
}

bool lsp_write_stdout(String bytes) {
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (output == nullptr || output == INVALID_HANDLE_VALUE) return false;
    return write_all(output, bytes);
}

// The original stdout, and the fflush of each C runtime other than rig's
// own that lsp_check_stdio pointed at stderr, null for one not found.
struct Lsp_Check_Out {
    HANDLE out;
    int (*flush[2])(FILE *stream);
};

// A close of the protected original raises STATUS_HANDLE_NOT_CLOSABLE
// (ntstatus.h's, which windows.h doesn't define) in a process being
// debugged, after the close was refused all the same. Handled here, it goes
// on where it was raised, and the debugger sees it at most as a
// first-chance exception, not as an unhandled one it stops at.
static LONG WINAPI lsp_close_refused(EXCEPTION_POINTERS *e) {
    const DWORD handle_not_closable = 0xC0000235;
    return e->ExceptionRecord->ExceptionCode == handle_not_closable ? EXCEPTION_CONTINUE_EXECUTION
                                                                     : EXCEPTION_CONTINUE_SEARCH;
}

// rig's own C runtime first, then the process's standard output handle,
// then ucrtbase.dll's, loaded as os_find_c_function loads it, and
// msvcrt.dll's when the process has it already. A runtime loaded here
// starts with the standard handles as they are then, stderr's for both its
// 1 and 2, so its _dup2 closes nothing (the UCRT doesn't close the handle
// its 1 and 2 share); were it loaded before the handle was set, its
// 1 would be the copy rig's own _dup2 made, which its _dup2 would close
// under rig's stdout. A runtime whose fflush or _dup2 can't be found is
// left alone: its stdout can't be told apart from rig's.
bool lsp_check_stdio(Lsp_Check_Out **out) {
    static Lsp_Check_Out kept = {};
    fflush(stdout);
    HANDLE original = (HANDLE)_get_osfhandle(_fileno(stdout));
    if (original == INVALID_HANDLE_VALUE || original == nullptr || original == (HANDLE)-2) {
        SetLastError(ERROR_INVALID_HANDLE);  // started with no stdout
        return os_fail();
    }
    if (!SetHandleInformation(original, HANDLE_FLAG_INHERIT | HANDLE_FLAG_PROTECT_FROM_CLOSE,
                              HANDLE_FLAG_PROTECT_FROM_CLOSE)) {
        return os_fail();
    }
    void *refused = AddVectoredExceptionHandler(1, lsp_close_refused);
    if (_dup2(_fileno(stderr), _fileno(stdout)) != 0) {
        int why = errno;
        if (refused) RemoveVectoredExceptionHandler(refused);
        // _dup2 says why in errno, not in the last error os_fail reads.
        SetLastError(why == EMFILE ? ERROR_TOO_MANY_OPEN_FILES : ERROR_INVALID_HANDLE);
        return os_fail();
    }
    SetStdHandle(STD_OUTPUT_HANDLE, GetStdHandle(STD_ERROR_HANDLE));
    HMODULE ucrtbase = GetModuleHandleW(L"ucrtbase.dll");
    if (!ucrtbase) ucrtbase = LoadLibraryW(L"ucrtbase.dll");
    HMODULE runtimes[2] = {ucrtbase, GetModuleHandleW(L"msvcrt.dll")};
    for (s32 i = 0; i < 2; i++) {
        if (!runtimes[i]) continue;
        int (*flush)(FILE *) = (int (*)(FILE *))GetProcAddress(runtimes[i], "fflush");
        int (*dup2)(int, int) = (int (*)(int, int))GetProcAddress(runtimes[i], "_dup2");
        if (!flush || !dup2) continue;
        flush(nullptr);
        dup2(2, 1);
        kept.flush[i] = flush;
    }
    if (refused) RemoveVectoredExceptionHandler(refused);
    kept.out = original;
    *out = &kept;
    return true;
}

bool lsp_check_write(Lsp_Check_Out *out, String bytes) {
    fflush(nullptr);
    for (s32 i = 0; i < 2; i++) {
        if (out->flush[i]) out->flush[i](nullptr);
    }
    return write_all(out->out, bytes) || os_fail();
}
