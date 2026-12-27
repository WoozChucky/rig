// lsp_os_linux.cpp: lsp_os.h on Linux, and on macOS (__APPLE__ where they
// differ), through POSIX calls. It comes after
// os_linux.cpp in the unity build and calls its static helpers:
// milliseconds_now for the clock, Thread_Start for a thread's function,
// os_c_error_message for the reasons' words, os_pipe2,
// os_writes_without_sigpipe, os_take_pending_sigpipe and
// os_signal_when_parent_ends, and os_fail and
// os_last_error for the reasons os_error_message gives.

#include "lsp_os.h"

struct Lsp_Lock {
    pthread_mutex_t mutex;
    pthread_cond_t wake;
};

// The condition variable waits on CLOCK_MONOTONIC, lsp_milliseconds'
// clock: on the default, the time of day, a wait would end early or late
// when the time was set. macOS has no pthread_condattr_setclock: there
// lsp_wait waits for a length of time instead, which no setting moves.
Lsp_Lock *lsp_lock_make() {
    Lsp_Lock *lock = (Lsp_Lock *)heap_realloc(nullptr, sizeof(Lsp_Lock));
    pthread_mutex_init(&lock->mutex, nullptr);
    pthread_condattr_t attributes;
    pthread_condattr_init(&attributes);
#ifndef __APPLE__
    pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC);
#endif
    pthread_cond_init(&lock->wake, &attributes);
    pthread_condattr_destroy(&attributes);
    return lock;
}

void lsp_lock_free(Lsp_Lock *lock) {
    pthread_cond_destroy(&lock->wake);
    pthread_mutex_destroy(&lock->mutex);
    free(lock);
}

void lsp_lock(Lsp_Lock *lock) {
    pthread_mutex_lock(&lock->mutex);
}

void lsp_unlock(Lsp_Lock *lock) {
    pthread_mutex_unlock(&lock->mutex);
}

void lsp_wake(Lsp_Lock *lock) {
    pthread_cond_broadcast(&lock->wake);
}

// pthread_cond_timedwait takes the time to wait until, not how long.
void lsp_wait(Lsp_Lock *lock, s64 milliseconds) {
    if (milliseconds < 0) {
        pthread_cond_wait(&lock->wake, &lock->mutex);
        return;
    }
#ifdef __APPLE__
    struct timespec length = {(time_t)(milliseconds / 1000), (long)(milliseconds % 1000) * 1000000};
    pthread_cond_timedwait_relative_np(&lock->wake, &lock->mutex, &length);
    return;
#endif
    struct timespec until;
    clock_gettime(CLOCK_MONOTONIC, &until);
    until.tv_sec += (time_t)(milliseconds / 1000);
    until.tv_nsec += (long)(milliseconds % 1000) * 1000000;
    if (until.tv_nsec >= 1000000000) {
        until.tv_sec++;
        until.tv_nsec -= 1000000000;
    }
    pthread_cond_timedwait(&lock->wake, &lock->mutex, &until);
}

// The thread's function and data are copied to the heap, since the caller's
// may be gone before the thread runs; the thread frees the copy.
static void *detached_thread_start(void *start) {
    Thread_Start s = *(Thread_Start *)start;
    free(start);
    s.fn(s.data);
    return nullptr;
}

// A detached thread's resources go when it ends; nothing joins it.
bool lsp_thread_start(void (*fn)(void *data), void *data) {
    Thread_Start *start = (Thread_Start *)heap_realloc(nullptr, sizeof(Thread_Start));
    *start = {fn, data};
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    pthread_t thread;
    int error = pthread_create(&thread, &attributes, detached_thread_start, start);
    pthread_attr_destroy(&attributes);
    if (error) {
        os_last_error = error;
        free(start);
        return false;
    }
    return true;
}

s64 lsp_milliseconds() {
    return milliseconds_now();
}

s32 lsp_processor_count() {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n < 1 ? 1 : n > 4096 ? 4096 : (s32)n;
}

// readlink says nothing of the room a path needs: given too little, it
// fills it all. So the room doubles until the path is shorter, up to
// PATH_MAX's 4096 bytes and well past.
//
// On macOS it's the path the program was started by, made real, as
// os_executable_directory has it.
bool lsp_executable_path(Arena *a, String *path) {
    *path = {};
#ifdef __APPLE__
    char started[4096], real[4096];
    uint32_t size = sizeof started;
    if (_NSGetExecutablePath(started, &size) != 0) {
        errno = ENAMETOOLONG;
        return os_fail();
    }
    if (!realpath(started, real)) return os_fail();
    *path = string_copy(a, str(real));
    return true;
#endif
    for (size_t capacity = 256; capacity <= 65536; capacity *= 2) {
        char *bytes = (char *)heap_realloc(nullptr, capacity);
        ssize_t n = readlink("/proc/self/exe", bytes, capacity);
        if (n < 0) os_fail();
        if (n >= 0 && (size_t)n < capacity) *path = string_copy(a, {(const u8 *)bytes, (s64)n});
        free(bytes);
        if (n < 0 || (size_t)n < capacity) return n > 0;
    }
    errno = ENAMETOOLONG;
    os_fail();
    return false;
}

struct Lsp_Stop {
    int pipe[2];  // read end, polled with the child's pipes; write end, written a byte to stop
};

// Both ends are non-blocking: a stop never waits on a full pipe (one byte
// is enough, and once stopped it stays so), and the read end is only ever
// polled, never read, so it stays readable.
Lsp_Stop *lsp_stop_make() {
    int ends[2];
    if (os_pipe2(ends, O_CLOEXEC | O_NONBLOCK) < 0) {
        os_fail();
        return nullptr;
    }
    Lsp_Stop *stop = (Lsp_Stop *)heap_realloc(nullptr, sizeof(Lsp_Stop));
    stop->pipe[0] = ends[0];
    stop->pipe[1] = ends[1];
    return stop;
}

// The read end is open until lsp_stop_free, so the write raises no SIGPIPE;
// a full pipe (EAGAIN) is a stop already made.
void lsp_stop(Lsp_Stop *stop) {
    u8 byte = 1;
    ssize_t n = write(stop->pipe[1], &byte, 1);
    (void)n;
}

void lsp_stop_free(Lsp_Stop *stop) {
    close(stop->pipe[0]);
    close(stop->pipe[1]);
    free(stop);
}

// strerror's sentence for `code`, in the "C" locale's words, as
// os_error_message gives os_last_error's: lsp_run_child gives its reason
// with its result, the worker's own errno made a sentence on the worker's
// thread. os_c_error_message is safe on any thread.
static String child_error_reason(Arena *a, int code) {
    return os_c_error_message(a, code);
}

// Closes each descriptor that is open, and marks it closed.
static void close_descriptors(int *fds, s32 count) {
    for (s32 i = 0; i < count; i++) {
        if (fds[i] >= 0) close(fds[i]);
        fds[i] = -1;
    }
}

// Writes what it can of the rest of `input` to the child's stdin, `in`,
// once poll has found room in it (or its end), from `*written` on. The
// pipe closes once it's all written, or on an error: EPIPE, the child gone
// without reading the rest, sets *broken_pipe.
static void write_input(struct pollfd *in, String input, s64 *written, bool *broken_pipe) {
    if (in->fd < 0 || !(in->revents & (POLLOUT | POLLHUP | POLLERR))) return;
    ssize_t n = write(in->fd, input.data + *written, (size_t)(input.count - *written));
    int error = n < 0 ? errno : 0;
    if (n > 0) *written += n;
    if (error == EPIPE) *broken_pipe = true;
    if ((error && error != EINTR && error != EAGAIN) || *written == input.count) {
        close(in->fd);
        in->fd = -1;  // poll ignores negative descriptors
    }
}

// The milliseconds poll may wait before `deadline` (0: none): `most` (-1:
// for ever) without one; with one, the time left, at most `most` (-1: no
// most), and 0 once it's past.
static int poll_wait(s64 deadline, int most) {
    if (!deadline) return most;
    s64 left = deadline - milliseconds_now();
    if (left <= 0) return 0;
    if (most >= 0 && left > most) return most;
    return left > (1 << 30) ? (1 << 30) : (int)left;
}

// Reads what has come on `fd`, as read_some does, but keeps `buffer` to its
// first `max` bytes (0: no limit): the rest is read, so the child never
// waits on a full pipe, and dropped, counted in *dropped. False at the end
// of the output or on an error.
static bool read_capped(int fd, Array<u8> *buffer, s64 max, s64 *dropped) {
    u8 chunk[65536];
    ssize_t n = read(fd, chunk, sizeof chunk);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) return true;
    if (n <= 0) return false;
    s64 keep = n;
    if (max && buffer->count + keep > max) keep = max - buffer->count;
    lsp_append(buffer, chunk, keep);
    *dropped += n - keep;
    return true;
}

// Reads what `fd`, non-blocking, holds now, as read_capped does, without
// waiting for more: at most 16 reads of 64 KiB, the most a pipe holds unless
// the system is set otherwise (/proc/sys/fs/pipe-max-size), so a writer
// that keeps it full can't hold the run.
static void read_what_is_held(int fd, Array<u8> *buffer, s64 max, s64 *dropped) {
    for (int i = 0; i < 16; i++) {
        s64 before = buffer->count + *dropped;
        if (!read_capped(fd, buffer, max, dropped) || buffer->count + *dropped == before) return;
    }
}

// Whether child `pid` has ended, leaving it unreaped (waitid's WNOWAIT), so
// its pid, and its process group's number, are still its own. A wait that
// fails, other than by a signal, is taken as its end, so the run never
// waits for a child it can't see.
static bool child_ended(pid_t pid) {
    siginfo_t ended = {};
    int found = waitid(P_PID, (id_t)pid, &ended, WEXITED | WNOHANG | WNOWAIT);
    return (found == 0 && ended.si_pid == pid) || (found < 0 && errno != EINTR);
}

Child_End lsp_run_child(Arena *a, Array<String> argv, String directory, String input, s64 milliseconds,
                        Lsp_Stop *stop, Process_Result *result, String *why, s64 err_max, s64 *err_dropped) {
    RIG_ASSERT(argv.count > 0 && milliseconds >= 0);
    *result = {};
    if (err_dropped) *err_dropped = 0;
    char **cargv = arena_new_array<char *>(a, argv.count + 1);
    for (s64 i = 0; i < argv.count; i++) cargv[i] = (char *)string_cstr(a, argv[i]);
    cargv[argv.count] = nullptr;
    // The child changes directory before it starts the program, so a
    // relative path to the program is made absolute first: it's this
    // process's, as on Windows.
    if (directory.count && argv[0].count && argv[0].data[0] != '/') {
        cargv[0] = (char *)string_cstr(a, string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(os_current_directory(a)),
                                                         STR_ARG(argv[0])));
    }

    // Three pipes: the child's stdin, stdout and stderr, each end closed
    // on exec (O_CLOEXEC), so a child started by another thread at the same
    // moment inherits none of them. dup2 clears O_CLOEXEC on the copies the
    // child gets as 0, 1 and 2, so only those survive into it.
    int fds[6] = {-1, -1, -1, -1, -1, -1};  // the stdin, stdout and stderr pipes' read and write ends
    int *in_pipe = fds, *out_pipe = fds + 2, *err_pipe = fds + 4;
    if (os_pipe2(in_pipe, O_CLOEXEC) < 0 || os_pipe2(out_pipe, O_CLOEXEC) < 0 || os_pipe2(err_pipe, O_CLOEXEC) < 0) {
        int error = errno;
        close_descriptors(fds, 6);
        *why = child_error_reason(a, error);
        return CHILD_NOT_STARTED;
    }
    os_writes_without_sigpipe(in_pipe[1]);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, in_pipe[0], 0);
    posix_spawn_file_actions_adddup2(&actions, out_pipe[1], 1);
    posix_spawn_file_actions_adddup2(&actions, err_pipe[1], 2);
    if (directory.count) posix_spawn_file_actions_addchdir_np(&actions, string_cstr(a, directory));
    // The child gets a process group of its own, whose number is its pid,
    // so kill(-pid) ends it and whatever it started. It starts with no
    // signal blocked, whatever this thread's mask (a thread starts with its
    // creator's, and the caller may block signals), and with SIGPIPE's
    // default action: the server ignores SIGPIPE for the whole process,
    // and a program would inherit that too.
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF |
                                                  OS_SPAWN_CLOEXEC_DEFAULT);
    posix_spawnattr_setpgroup(&attributes, 0);
    sigset_t none, pipe_signal;
    sigemptyset(&none);
    sigemptyset(&pipe_signal);
    sigaddset(&pipe_signal, SIGPIPE);
    posix_spawnattr_setsigmask(&attributes, &none);
    posix_spawnattr_setsigdefault(&attributes, &pipe_signal);
    pid_t pid;
    int spawn_error = posix_spawn(&pid, cargv[0], &actions, &attributes, cargv, environ);
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    // This process's copies of the child's ends close: the output's read
    // ends would otherwise never see the end, and the input's writer would
    // never learn that the child had gone.
    close_descriptors(&in_pipe[0], 1);
    close_descriptors(&out_pipe[1], 1);
    close_descriptors(&err_pipe[1], 1);
    if (spawn_error) {
        close_descriptors(fds, 6);
        *why = child_error_reason(a, spawn_error);
        return CHILD_NOT_STARTED;
    }

    // Writing to a pipe whose reader has gone (a child that ended without
    // reading all its input) raises SIGPIPE, which would end this process
    // unless it ignores the signal. Ignoring it for the whole process while
    // writing isn't safe here: several workers write at once, each would
    // put back what another had set, and the server's other threads (or
    // the tests') would lose their own SIGPIPE meanwhile. So, as
    // os_run_with_input does, it's blocked in this thread alone, for the
    // run: write() then fails with EPIPE, and the signal, which went to
    // this thread, waits blocked, and is taken (sigtimedwait) before the
    // mask is put back, so it's never delivered. It's raised and waits so
    // even when the process ignores SIGPIPE, as rig lsp does: a blocked
    // signal is kept, since its action could change before it's unblocked.
    sigset_t mask_before;
    pthread_sigmask(SIG_BLOCK, &pipe_signal, &mask_before);
    bool broken_pipe = false;
    // A write mustn't block when the pipe is full, so the loop below goes
    // on reading the child's output meanwhile. Without input the pipe
    // closes at once: the child reads the end of its input.
    if (input.count) fcntl(in_pipe[1], F_SETFL, fcntl(in_pipe[1], F_GETFL) | O_NONBLOCK);
    else close_descriptors(&in_pipe[1], 1);

    // Read both output pipes as data arrives (reading one to its end first
    // would deadlock with a child that fills the other), write the input
    // whenever its pipe has room (POLLOUT), and watch the stop's pipe, all
    // in one poll, which waits no longer than the time left. The output
    // ends when everything holding its pipes has ended or closed them; but
    // stderr needn't end for the run to: something the child started may
    // hold it long after the child has gone (a #run's `system("sleep 30
    // &")`). So once stdout has ended, the child's end is looked for every
    // 10 ms, and once the child has ended too, what stderr holds is read,
    // without waiting for more (its read end is non-blocking), and the run
    // goes on to its end.
    fcntl(err_pipe[0], F_SETFL, fcntl(err_pipe[0], F_GETFL) | O_NONBLOCK);
    Array<u8> out = {}, err = {};
    Array<u8> *buffers[2] = {&out, &err};
    s64 maxes[2] = {0, err_max};
    s64 dropped[2] = {0, 0};
    struct pollfd polled[4] = {{out_pipe[0], POLLIN, 0},
                               {err_pipe[0], POLLIN, 0},
                               {in_pipe[1], POLLOUT, 0},
                               {stop ? stop->pipe[0] : -1, POLLIN, 0}};
    s64 written = 0;
    // A limit is held to 2^62 ms, some 146 million years, so that adding it
    // to the clock can't overflow.
    if (milliseconds > ((s64)1 << 62)) milliseconds = (s64)1 << 62;
    s64 deadline = milliseconds ? milliseconds_now() + milliseconds : 0;
    Child_End end = CHILD_EXITED;
    while (polled[0].fd >= 0 || polled[1].fd >= 0) {
        if (polled[0].fd < 0 && child_ended(pid)) {
            read_what_is_held(polled[1].fd, &err, err_max, &dropped[1]);
            close_descriptors(&polled[1].fd, 1);
            break;
        }
        int wait = poll_wait(deadline, polled[0].fd < 0 ? 10 : -1);
        if (deadline && wait == 0) {
            end = CHILD_TIMED_OUT;
            break;
        }
        if (poll(polled, 4, wait) < 0) {
            if (errno == EINTR) continue;
            break;  // left to the wait for the child's end, below
        }
        if (polled[3].revents & POLLIN) {
            end = CHILD_STOPPED;
            break;
        }
        for (int i = 0; i < 2; i++) {
            if (polled[i].fd < 0 || !(polled[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            if (!read_capped(polled[i].fd, buffers[i], maxes[i], &dropped[i])) {
                close(polled[i].fd);
                polled[i].fd = -1;  // poll ignores negative descriptors
            }
        }
        write_input(&polled[2], input, &written, &broken_pipe);
    }

    // The output can end before the child does: it may close its stdout
    // and stderr and run on, perhaps still reading its input. Within the
    // time left and until the stop, look every 10 ms whether it has ended,
    // waiting between looks on its stdin's pipe, which goes on being
    // written to its end, as on Windows, and on the stop's (polled[2] and
    // [3]); child_ended leaves it unreaped, so its pid, and its process
    // group's number, are still its own below.
    while (end == CHILD_EXITED && !child_ended(pid)) {
        int wait = poll_wait(deadline, 10);
        if (deadline && wait == 0) {
            end = CHILD_TIMED_OUT;
            break;
        }
        if (poll(&polled[2], 2, wait) <= 0) continue;
        if (polled[3].revents & POLLIN) end = CHILD_STOPPED;
        else write_input(&polled[2], input, &written, &broken_pipe);
    }
    // The whole group is killed, however the run ended: late or stopped,
    // the child and everything it started; ended, whatever it started that
    // runs on, so nothing outlives the check (as the job's closing does on
    // Windows), unless it left the group (setsid or setpgid, as a daemon or
    // a runner with a time limit of its own does), which a process group,
    // unlike Windows' job, can't hold. The child isn't reaped yet, so the
    // group's number can't have gone to another. Then the child is reaped,
    // and the output's pipes, which nothing can be writing to any more, are
    // closed: what came until then is the output.
    kill(-pid, SIGKILL);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    close_descriptors(&polled[0].fd, 1);
    close_descriptors(&polled[1].fd, 1);
    close_descriptors(&polled[2].fd, 1);
    if (broken_pipe) os_take_pending_sigpipe(&pipe_signal);
    pthread_sigmask(SIG_SETMASK, &mask_before, nullptr);

    result->timed_out = end == CHILD_TIMED_OUT;
    // A child killed by a signal reports 128 + the signal, as shells do.
    result->exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    result->out = string_copy(a, {out.data, out.count});
    result->err = string_copy(a, {err.data, err.count});
    array_free(&out);
    array_free(&err);
    if (err_dropped) *err_dropped = dropped[1];
    return end;
}

void lsp_stdio_binary() {}

s64 lsp_read_stdin(u8 *buffer, s64 size) {
    for (;;) {
        ssize_t n = read(0, buffer, (size_t)size);
        if (n >= 0) return (s64)n;
        if (errno != EINTR) return -1;
    }
}

// All of `bytes` on descriptor `fd`; false when a write fails, errno
// saying why.
static bool write_all(int fd, String bytes) {
    s64 done = 0;
    while (done < bytes.count) {
        ssize_t n = write(fd, bytes.data + done, (size_t)(bytes.count - done));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return false;
        if (n == 0) {
            errno = EIO;
            return false;
        }
        done += n;
    }
    return true;
}

// An editor that has closed the pipe gives EPIPE here, since rig lsp
// ignores SIGPIPE; a write that fails ends the write.
bool lsp_write_stdout(String bytes) {
    return write_all(1, bytes);
}

// The original stdout, a copy of descriptor 1 made before it became 2's.
struct Lsp_Check_Out {
    int fd;
};

// The death signal's handler (lsp_os.h): only async-signal-safe calls. A
// child that leads its group, as lsp_run_child starts it, kills the group,
// itself with it; any other, run by hand or by a test, ends alone. On macOS
// kill returns before this process has died of it, so it's waited for, or
// _exit's status could come first. sleep, not pause: a container's first
// process never dies of its own SIGKILL, and must end here too.
static void lsp_check_parent_gone(int) {
    if (getpgrp() == getpid()) {
        kill(0, SIGKILL);
        sleep(1);
    }
    _exit(1);
}

// Takes the death signal, on a thread of its own, when the working thread
// blocks it, as a #run's C may: the main thread blocks every signal while it
// waits (os_run_on_stack), so rig lsp-check would run on for nobody. The C
// may take the signal itself too, with sigwait or a handler of its own, so
// the thread also looks every second whether the parent is still the
// server, whose pid `data` is.
static void lsp_check_watch_server(void *data) {
    while (getppid() == (pid_t)(intptr_t)data) sleep(1);
    lsp_check_parent_gone(0);
}

void lsp_export_server_pid() {
    char pid[32];
    snprintf(pid, sizeof pid, "%lld", (long long)getpid());
    setenv("RIG_LSP_SERVER_PID", pid, 1);
}

// The pid rig lsp-check's parent must have, the server's: `named`,
// RIG_LSP_SERVER_PID's value, when it's a pid's digits, as rig lsp gives
// them; else `parent`, the parent it has when it starts (a check run by
// hand or by a test, with no server).
static pid_t lsp_check_server(const char *named, pid_t parent) {
    if (!named || !*named) return parent;
    long long pid = 0;
    for (const char *c = named; *c; c++) {
        if (*c < '0' || *c > '9') return parent;
        pid = pid * 10 + (*c - '0');
        if (pid > 0x7fffffff) return parent;
    }
    return pid > 0 ? (pid_t)pid : parent;
}

// The variable is taken out of the environment at once, so nothing a #run
// starts inherits it: a rig lsp-check that a #run ran would take this
// check's server for its own, which isn't its parent, and give up.
bool lsp_check_stdio(Lsp_Check_Out **out) {
    static Lsp_Check_Out kept = {-1};
    pid_t server = lsp_check_server(getenv("RIG_LSP_SERVER_PID"), getppid());
    unsetenv("RIG_LSP_SERVER_PID");
    struct sigaction gone = {};
    gone.sa_handler = lsp_check_parent_gone;
    sigemptyset(&gone.sa_mask);
    if (sigaction(SIGTERM, &gone, nullptr) != 0) return false;
    // The other signals are the #run's, so the thread that takes this one,
    // and macOS's that waits for the parent's end, block them. A thread
    // starts with its creator's mask: they are blocked here first, as one
    // that blocked them itself could take a signal before it did. The
    // thread is started last: a server already gone is an error here.
    sigset_t others, before;
    sigfillset(&others);
    sigdelset(&others, SIGTERM);
    pthread_sigmask(SIG_SETMASK, &others, &before);
    bool told = os_signal_when_parent_ends(SIGTERM);
    // An orphan's new parent is init, or a subreaper, so not always 1.
    if (told && getppid() != server) {
        errno = ESRCH;
        told = os_fail();
    }
    told = told && lsp_thread_start(lsp_check_watch_server, (void *)(intptr_t)server);
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    if (!told) return false;
    fflush(stdout);
    int fd = fcntl(1, F_DUPFD_CLOEXEC, 3);
    if (fd < 0) return os_fail();
    if (dup2(2, 1) < 0) {
        os_fail();
        close(fd);
        return false;
    }
    kept.fd = fd;
    *out = &kept;
    return true;
}

bool lsp_check_write(Lsp_Check_Out *out, String bytes) {
    fflush(nullptr);
    return write_all(out->fd, bytes) || os_fail();
}
