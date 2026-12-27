// os_linux.cpp: os.h on Linux, and on macOS, through POSIX calls. Where
// macOS lacks a Linux call, or names it otherwise, __APPLE__ chooses its
// own.

#include "os.h"

#include <dirent.h>
#include <dlfcn.h>  // dlopen, dlsym, dlinfo, dladdr1: os_find_c_function, os_load_library, os_library_function
#include <errno.h>
#include <fcntl.h>
#include <locale.h>  // setlocale, newlocale and uselocale, for os_c_locale_for_run and the others
#include <poll.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>  // kill; sigaction, also for os_flush_streams_on_crash, as raise is
#include <time.h>    // clock_gettime
#include <unistd.h>
#ifdef __APPLE__
#include <sys/event.h>    // kqueue, for os_signal_when_parent_ends
#include <mach-o/dyld.h>  // _NSGetExecutablePath
#include <xlocale.h>      // locale_t, newlocale, uselocale, strerror_l: <locale.h> has them on Linux
#include <limits.h>       // MB_LEN_MAX, for os_fold_case
#include <wchar.h>        // mbrtowc_l, wcrtomb_l, for os_fold_case
#include <wctype.h>       // towupper_l, for os_fold_case
#else
#include <sys/prctl.h>  // prctl, for os_signal_when_parent_ends
#endif

extern char **environ;

// pipe2: a pipe whose two ends get `flags`, O_CLOEXEC and O_NONBLOCK, as
// they're made. macOS has no pipe2: there the flags are set just after, a
// moment in which another thread's spawn could inherit the ends (and keep
// a pipe from ending when its own program does). So on macOS the spawns
// whose threads run beside others' (the runner's jobs, rig lsp's checks)
// ask for POSIX_SPAWN_CLOEXEC_DEFAULT, OS_SPAWN_CLOEXEC_DEFAULT below: the
// child inherits only the descriptors its file actions give it.
#ifdef __APPLE__
#define OS_SPAWN_CLOEXEC_DEFAULT POSIX_SPAWN_CLOEXEC_DEFAULT
#else
#define OS_SPAWN_CLOEXEC_DEFAULT 0
#endif
static int os_pipe2(int fds[2], int flags) {
#ifdef __APPLE__
    if (pipe(fds) != 0) return -1;
    for (int i = 0; i < 2; i++) {
        if (((flags & O_CLOEXEC) && fcntl(fds[i], F_SETFD, FD_CLOEXEC) != 0) ||
            ((flags & O_NONBLOCK) && fcntl(fds[i], F_SETFL, fcntl(fds[i], F_GETFL) | O_NONBLOCK) != 0)) {
            int error = errno;
            close(fds[0]);
            close(fds[1]);
            errno = error;
            return -1;
        }
    }
    return 0;
#else
    return pipe2(fds, flags);
#endif
}

// A write to `fd`, this process's end of a pipe to a program, that finds
// the program gone fails with EPIPE and raises no SIGPIPE. On Linux
// SIGPIPE goes to the writing thread, which blocks it around such writes
// and takes it after (os_take_pending_sigpipe); macOS may send it to the
// process, whose other threads may not block it, so there the pipe's end is
// told not to raise it (F_SETNOSIGPIPE). Only this process's end: the
// program's ends, which it writes its output to, raise SIGPIPE as ever.
static void os_writes_without_sigpipe(int fd) {
#ifdef __APPLE__
    fcntl(fd, F_SETNOSIGPIPE, 1);
#else
    (void)fd;
#endif
}

// Takes the SIGPIPE pending on this thread, if one is, without waiting:
// what a write to a gone reader raised while SIGPIPE was blocked. macOS
// has no sigtimedwait: there sigwait takes it once sigpending shows it.
static void os_take_pending_sigpipe(const sigset_t *pipe_signal) {
#ifdef __APPLE__
    sigset_t pending;
    int taken;
    if (sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE)) sigwait(pipe_signal, &taken);
#else
    struct timespec now = {0, 0};
    sigtimedwait(pipe_signal, nullptr, &now);
#endif
}

// errno of the last failing os_ function on this thread: one thread's
// failure can't become another's reason.
static thread_local int os_last_error;

static bool os_fail() {
    os_last_error = errno;
    return false;
}

// Paths longer than the system takes in one call. Linux takes 4096 bytes,
// more than a path rig makes can be (a library's files in the cache are at
// most 3072 bytes below it). macOS takes 1024 (PATH_MAX), so there a longer
// path is reached a piece at a time: os_at opens its leading directories,
// in pieces shorter than PATH_MAX, each with openat from the last, and
// gives that directory and the rest of the path, which is shorter, for the
// *at calls below to take from there. A path short enough is AT_FDCWD and
// itself, and so is every path on Linux. -1 with errno when a piece can't
// be opened (ENAMETOOLONG for one name longer than PATH_MAX).
static int os_at(const char *path, const char **rest) {
    *rest = path;
#ifdef __APPLE__
    int dir = AT_FDCWD;
    while (strlen(*rest) >= PATH_MAX) {
        const char *at = *rest;
        size_t cut = 0;  // the last '/' in reach, which ends the piece
        for (size_t i = 1; i < PATH_MAX - 1; i++) {
            if (at[i] == '/') cut = i;
        }
        if (cut == 0 && at[0] != '/') {
            if (dir != AT_FDCWD) close(dir);
            errno = ENAMETOOLONG;
            return -1;
        }
        char piece[PATH_MAX];
        size_t length = cut == 0 ? 1 : cut;  // "/" alone, for an absolute path's root
        memcpy(piece, at, length);
        piece[length] = 0;
        // O_SEARCH: a directory on the way need only be searched, as when
        // the path is looked up in one call, not read.
        int next = openat(dir, piece, O_SEARCH | O_DIRECTORY | O_CLOEXEC);
        int error = errno;
        if (dir != AT_FDCWD) close(dir);
        if (next < 0) {
            errno = error;
            return -1;
        }
        dir = next;
        at += length;
        while (*at == '/') at++;
        *rest = *at ? at : ".";
    }
    return dir;
#else
    return AT_FDCWD;
#endif
}

// Closes os_at's directory, keeping errno: the call made from it failed or
// didn't, and that's what the caller reports.
static void os_close_at(int dir) {
    if (dir < 0) return;  // AT_FDCWD, or none opened
    int error = errno;
    close(dir);
    errno = error;
}

static int path_open(const char *path, int flags, mode_t mode = 0) {
    const char *rest;
    int dir = os_at(path, &rest);
    if (dir == -1) return -1;
    int fd = openat(dir, rest, flags, mode);
    os_close_at(dir);
    return fd;
}

// stat, or with AT_SYMLINK_NOFOLLOW lstat.
static int path_stat(const char *path, struct stat *st, int flags = 0) {
    const char *rest;
    int dir = os_at(path, &rest);
    if (dir == -1) return -1;
    int result = fstatat(dir, rest, st, flags);
    os_close_at(dir);
    return result;
}

static int path_mkdir(const char *path, mode_t mode) {
    const char *rest;
    int dir = os_at(path, &rest);
    if (dir == -1) return -1;
    int result = mkdirat(dir, rest, mode);
    os_close_at(dir);
    return result;
}

// unlink, or with AT_REMOVEDIR rmdir.
static int path_unlink(const char *path, int flags = 0) {
    const char *rest;
    int dir = os_at(path, &rest);
    if (dir == -1) return -1;
    int result = unlinkat(dir, rest, flags);
    os_close_at(dir);
    return result;
}

static int path_chmod(const char *path, mode_t mode) {
    const char *rest;
    int dir = os_at(path, &rest);
    if (dir == -1) return -1;
    int result = fchmodat(dir, rest, mode, 0);
    os_close_at(dir);
    return result;
}

// renameat, or on macOS with flags renameatx_np (RENAME_EXCL).
static int path_rename(const char *from, const char *to, [[maybe_unused]] unsigned flags = 0) {
    const char *from_rest, *to_rest;
    int from_dir = os_at(from, &from_rest);
    if (from_dir == -1) return -1;
    int to_dir = os_at(to, &to_rest);
    if (to_dir == -1) {
        os_close_at(from_dir);
        return -1;
    }
#ifdef __APPLE__
    int result = flags ? renameatx_np(from_dir, from_rest, to_dir, to_rest, flags)
                       : renameat(from_dir, from_rest, to_dir, to_rest);
#else
    int result = renameat(from_dir, from_rest, to_dir, to_rest);
#endif
    os_close_at(from_dir);
    os_close_at(to_dir);
    return result;
}

// Has `signal` sent to this process when its parent ends, however that ends:
// for a child that has no use once nobody reads it. Linux sends it itself
// (PR_SET_PDEATHSIG). macOS has no such signal: there a thread of the
// process waits on a kqueue for the parent's exit (EVFILT_PROC, NOTE_EXIT)
// and sends it. That thread blocks every signal: one sent to the process is
// for the others, which may block it to take it with sigwait. A parent gone
// already isn't an error: as with prctl, the caller compares getppid() with
// the parent it expects afterwards.
#ifdef __APPLE__
static int os_parent_end_signal;

static void *os_wait_for_parent_end(void *queue) {
    struct kevent ended;
    while (kevent((int)(intptr_t)queue, nullptr, 0, &ended, 1, nullptr) < 0 && errno == EINTR) {
    }
    kill(getpid(), os_parent_end_signal);
    return nullptr;
}
#endif

static bool os_signal_when_parent_ends(int signal) {
#ifdef __APPLE__
    os_parent_end_signal = signal;
    int queue = kqueue();
    if (queue < 0) return os_fail();
    fcntl(queue, F_SETFD, FD_CLOEXEC);
    struct kevent watch;
    EV_SET(&watch, getppid(), EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, nullptr);
    if (kevent(queue, &watch, 1, nullptr, 0, nullptr) != 0) {
        int error = errno;
        close(queue);
        if (error == ESRCH) return true;
        errno = error;
        return os_fail();
    }
    pthread_t waiter;
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    // A thread starts with its creator's mask.
    sigset_t all, before;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &before);
    int error = pthread_create(&waiter, &attributes, os_wait_for_parent_end, (void *)(intptr_t)queue);
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    pthread_attr_destroy(&attributes);
    if (error) {
        close(queue);
        errno = error;
        return os_fail();
    }
    return true;
#else
    return prctl(PR_SET_PDEATHSIG, signal) == 0 || os_fail();
#endif
}

// open() takes a directory, and fstat gives its size, which on some file
// systems is 0 for an empty one (btrfs): the loop below would read nothing
// and take it for an empty file. So whatever isn't a regular file is
// refused, after the fstat: a directory with EISDIR, the reason read()
// gives where it refuses one, anything else (a pipe, a device) with
// EINVAL. O_NONBLOCK so a pipe's open doesn't wait for a writer; on a
// regular file it changes nothing. The file opened to read, its stat in
// *st, or -1 with the reason remembered: for os_read_file and
// os_file_readable.
static int open_to_read(Arena *a, String path, struct stat *st) {
    int fd = path_open(string_cstr(a, path), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        os_fail();
        return -1;
    }
    if (fstat(fd, st) < 0) {
        os_fail();
        close(fd);
        return -1;
    }
    if (!S_ISREG(st->st_mode)) {
        os_last_error = S_ISDIR(st->st_mode) ? EISDIR : EINVAL;
        close(fd);
        return -1;
    }
    return fd;
}

void *os_zeroed_pages(u64 size) {
    return calloc(1, (size_t)size);
}

void os_free_pages(void *pages) {
    free(pages);
}

bool os_read_file(Arena *a, String path, String *out) {
    struct stat st;
    int fd = open_to_read(a, path, &st);
    if (fd < 0) return false;
    u8 *data = (u8 *)arena_alloc(a, (u64)st.st_size + 1, 1);  // + 1: a zero after, for C
    s64 done = 0;
    while (done < st.st_size) {
        ssize_t n = read(fd, data + done, (size_t)(st.st_size - done));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            os_fail();
            close(fd);
            return false;
        }
        if (n == 0) break;  // the file shrank
        done += n;
    }
    close(fd);
    *out = {data, done};
    return true;
}

bool os_read_file_parts(String path, bool (*take)(void *context, String part), void *context) {
    Arena scratch = arena_make(1024);
    struct stat st;
    int fd = open_to_read(&scratch, path, &st);
    arena_free(&scratch);
    if (fd < 0) return false;
    const s64 PART = 1 << 20;
    u8 *buffer = (u8 *)heap_realloc(nullptr, PART);
    bool ok = true;
    for (;;) {
        ssize_t n = read(fd, buffer, (size_t)PART);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            ok = os_fail();
            break;
        }
        if (n == 0) break;
        if (!take(context, String{buffer, (s64)n})) break;
    }
    free(buffer);
    close(fd);
    return ok;
}

bool os_file_readable(String path) {
    Arena scratch = arena_make(1024);
    struct stat st;
    int fd = open_to_read(&scratch, path, &st);
    arena_free(&scratch);
    if (fd < 0) return false;
    close(fd);
    return true;
}

// Linux has no text mode: read() gives the bytes as they are.
bool os_read_stdin(Arena *a, String *out) {
    Array<u8> buffer = {};
    u8 chunk[65536];
    for (;;) {
        ssize_t n = read(0, chunk, sizeof chunk);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            os_fail();
            array_free(&buffer);
            return false;
        }
        if (n == 0) break;
        for (ssize_t i = 0; i < n; i++) array_add(&buffer, chunk[i]);
    }
    u8 *data = (u8 *)arena_alloc(a, (u64)buffer.count + 1, 1);  // + 1: a zero after, for C
    if (buffer.count) memcpy(data, buffer.data, (size_t)buffer.count);
    *out = {data, buffer.count};
    array_free(&buffer);
    return true;
}

bool os_write_file(String path, String data) {
    Arena scratch = arena_make(1024);
    int fd = path_open(string_cstr(&scratch, path), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    arena_free(&scratch);
    if (fd < 0) return os_fail();
    s64 done = 0;
    while (done < data.count) {
        ssize_t n = write(fd, data.data + done, (size_t)(data.count - done));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            os_fail();
            close(fd);
            return false;
        }
        done += n;
    }
    if (close(fd) < 0) return os_fail();
    return true;
}

bool os_file_exists(String path) {
    Arena scratch = arena_make(1024);
    struct stat st;
    bool exists = path_stat(string_cstr(&scratch, path), &st) == 0;
    if (!exists) os_fail();
    arena_free(&scratch);
    return exists;
}

// stat follows links, so a link to a file is one, as opening it would read it.
bool os_is_file(String path) {
    Arena scratch = arena_make(1024);
    struct stat st;
    bool there = path_stat(string_cstr(&scratch, path), &st) == 0;
    if (!there) os_fail();
    arena_free(&scratch);
    return there && S_ISREG(st.st_mode);
}

// The device the file is on and its inode there: stat follows every
// symbolic link on the way, and the kernel resolves "..", so every name of
// the file reaches the same pair. The id's third u64 is 0: an inode number
// fits in one, where Windows' 128-bit file ids take two (os_windows.cpp).
// No file has inode 0, so a file system that reports it has no inodes to
// give (as a Windows one can have no ids), and it counts as none.
bool os_file_id(String path, u64 id[3]) {
    Arena scratch = arena_make(1024);
    struct stat st;
    bool ok = path_stat(string_cstr(&scratch, path), &st) == 0;
    if (!ok) os_fail();
    arena_free(&scratch);
    if (!ok) return false;
    if (st.st_ino == 0) {
        os_last_error = ENOTSUP;
        return false;
    }
    id[0] = (u64)st.st_dev;
    id[1] = (u64)st.st_ino;
    id[2] = 0;
    return true;
}

#ifdef __APPLE__
// The volume's answer for `path`, or for its nearest ancestor that's there:
// pathconf fails with ENOENT or ENOTDIR for one that isn't, and is asked
// again of its directory, "." for a relative path's first name, until "/"
// or "." answers. Any other failure (a volume that has no answer, EINVAL)
// is taken as case mattering, so nothing is folded.
// An absolute path's answer is kept, once found, for the process's life:
// the volume a path is on stays (a volume mounted over it later aside), and
// the editor's server asks of the same paths again and again. A relative
// path's depends on the directory rig runs in, so it's asked each time.
static pthread_mutex_t os_folds_lock = PTHREAD_MUTEX_INITIALIZER;
static Table<bool> os_folds_known;
static Arena os_folds_keys;

bool os_folds_case(String path) {
    bool absolute = path.count && path.data[0] == '/';
    if (absolute) {
        pthread_mutex_lock(&os_folds_lock);
        bool *known = table_get(&os_folds_known, path);
        bool answer = known && *known;
        pthread_mutex_unlock(&os_folds_lock);
        if (known) return answer;
    }
    Arena scratch = arena_make(1024);
    String at = path.count ? path : str(".");
    bool folds = false;
    for (;;) {
        errno = 0;
        const char *rest;
        int dir = os_at(string_cstr(&scratch, at), &rest);  // pathconf has no *at call
        long sensitive = -1;
        if (dir == AT_FDCWD) {
            sensitive = pathconf(rest, _PC_CASE_SENSITIVE);
        } else if (dir >= 0) {
            // A directory, searched; a file is ENOTDIR, and its directory,
            // on its volume, is asked.
            int fd = openat(dir, rest, O_SEARCH | O_DIRECTORY | O_CLOEXEC);
            if (fd >= 0) {
                sensitive = fpathconf(fd, _PC_CASE_SENSITIVE);
                os_close_at(fd);
            }
            os_close_at(dir);
        }
        if (sensitive >= 0) {
            folds = sensitive == 0;
            break;
        }
        // Not there, or not to be looked in (EACCES): its directory's volume.
        if ((errno != ENOENT && errno != ENOTDIR && errno != EACCES) || string_eq(at, str("/")) ||
            string_eq(at, str("."))) {
            break;
        }
        s64 slash = at.count - 1;
        while (slash >= 0 && at.data[slash] != '/') slash--;
        at = slash < 0 ? str(".") : slash == 0 ? str("/") : string_slice(at, 0, slash);
    }
    arena_free(&scratch);
    if (absolute) {
        pthread_mutex_lock(&os_folds_lock);
        if (!table_get(&os_folds_known, path)) table_put(&os_folds_known, string_copy(&os_folds_keys, path), folds);
        pthread_mutex_unlock(&os_folds_lock);
    }
    return folds;
}

// A UTF-8 locale's LC_CTYPE, for towupper_l: C.UTF-8, which macOS has
// from 13 on, else en_US.UTF-8. Made once and kept. Null with neither:
// then only ASCII's letters are folded.
static locale_t os_utf8_ctype() {
    static locale_t made = [] {
        locale_t l = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
        return l ? l : newlocale(LC_CTYPE_MASK, "en_US.UTF-8", nullptr);
    }();
    return made;
}

String os_fold_case_as(Arena *a, String path, bool folds) {
    if (path.count == 0 || !folds) return path;
    locale_t utf8 = os_utf8_ctype();
    Array<u8> out = {};
    mbstate_t in_state = {};
    for (s64 i = 0; i < path.count;) {
        wchar_t c = 0;
        size_t n = utf8 ? mbrtowc_l(&c, (const char *)path.data + i, (size_t)(path.count - i), &in_state, utf8)
                        : (size_t)-1;
        if (n == 0 || n == (size_t)-1 || n == (size_t)-2) {
            // Not UTF-8 here (or no locale to read it with): the byte as it
            // is, ASCII's letters folded.
            u8 b = path.data[i];
            array_add(&out, (u8)(b >= 'a' && b <= 'z' ? b - 32 : b));
            in_state = {};
            i++;
            continue;
        }
        // The dotless ı is kept: its upper case is I, but APFS, folding
        // names by Unicode's case folding, keeps ı.rig and i.rig apart.
        wchar_t upper = c == 0x131 ? c : (wchar_t)towupper_l((wint_t)c, utf8);
        char bytes[MB_LEN_MAX];
        mbstate_t out_state = {};
        size_t m = wcrtomb_l(bytes, upper, &out_state, utf8);
        if (m == (size_t)-1) {
            for (size_t k = 0; k < n; k++) array_add(&out, path.data[i + (s64)k]);
        } else {
            for (size_t k = 0; k < m; k++) array_add(&out, (u8)bytes[k]);
        }
        i += (s64)n;
    }
    String folded = string_copy(a, {out.data, out.count});
    array_free(&out);
    return folded;
}

String os_fold_case(Arena *a, String path) {
    return path.count ? os_fold_case_as(a, path, os_folds_case(path)) : path;
}
#else
bool os_folds_case([[maybe_unused]] String path) {
    return false;
}

// Linux's names are bytes, compared as they are: nothing to fold, so the
// path itself, with nothing put in the arena.
String os_fold_case([[maybe_unused]] Arena *a, String path) {
    return path;
}

String os_fold_case_as([[maybe_unused]] Arena *a, String text, [[maybe_unused]] bool folds) {
    return text;
}
#endif

// `path` without the '/'s at its end, though "/" stays itself. The kernel
// takes a name followed by a '/' for a directory, following a link to
// reach one, even for lstat and O_NOFOLLOW: "x/link/" would be what the
// link reaches. Without them it's the entry itself, as Windows takes
// "x\link\" to be.
static String without_trailing_slashes(String path) {
    s64 end = path.count;
    while (end > 1 && path.data[end - 1] == '/') end--;
    return string_slice(path, 0, end);
}

// Made as the entry itself, its trailing '/'s left off: given one, macOS's
// mkdir follows a link to nothing and makes what it points at, where
// Linux's says EEXIST.
bool os_make_directory(String path) {
    Arena scratch = arena_make(1024);
    const char *cpath = string_cstr(&scratch, without_trailing_slashes(path));
    bool ok = path_mkdir(cpath, 0755) == 0;
    if (!ok && errno == EEXIST) {
        struct stat st;
        ok = path_stat(cpath, &st) == 0 && S_ISDIR(st.st_mode);
        if (!ok) errno = ENOTDIR;
    }
    if (!ok) os_fail();
    arena_free(&scratch);
    return ok;
}

// mkdir itself refuses a name that's taken (EEXIST), whatever is there.
bool os_make_new_directory(String path, bool *taken) {
    Arena scratch = arena_make(1024);
    bool ok = path_mkdir(string_cstr(&scratch, without_trailing_slashes(path)), 0755) == 0;
    *taken = !ok && errno == EEXIST;
    if (!ok) os_fail();
    arena_free(&scratch);
    return ok;
}

// lstat describes the entry itself, never what a link reaches.
File_Kind os_file_kind(String path) {
    Arena scratch = arena_make(1024);
    struct stat st;
    bool there = path_stat(string_cstr(&scratch, without_trailing_slashes(path)), &st, AT_SYMLINK_NOFOLLOW) == 0;
    if (!there) os_fail();
    arena_free(&scratch);
    if (!there) return FILE_KIND_NONE;
    if (S_ISLNK(st.st_mode)) return FILE_KIND_LINK;
    if (S_ISREG(st.st_mode)) return FILE_KIND_FILE;
    if (S_ISDIR(st.st_mode)) return FILE_KIND_DIRECTORY;
    return FILE_KIND_OTHER;
}

// mkdir fails with ENOENT when a parent is missing, and only then are the
// parents made, from the nearest one upwards: what's before the last '/',
// the '/'s before that name dropped too ("x/y/" gives "x"), but "/" kept
// for a path at the root.
bool os_make_directories(String path) {
    if (os_make_directory(path)) return true;
    if (os_last_error != ENOENT) return false;
    s64 end = path.count;
    while (end > 0 && path.data[end - 1] == '/') end--;
    while (end > 0 && path.data[end - 1] != '/') end--;
    if (end == 0) return false;  // no parent to make
    while (end > 1 && path.data[end - 1] == '/') end--;
    if (!os_make_directories(string_slice(path, 0, end))) return false;
    return os_make_directory(path);
}

// rename(2), unless anything is at `to`, which fails with EEXIST: `to` is
// looked at first, and renamed to only when nothing is there. Not one
// step, so another process may make `to` in between; for a file system
// without RENAME_NOREPLACE.
static int rename_unless_there(const char *from, const char *to) {
    struct stat st;
    if (path_stat(to, &st, AT_SYMLINK_NOFOLLOW) == 0) {
        errno = EEXIST;
        return -1;
    }
    return path_rename(from, to);
}

// renameat2's RENAME_NOREPLACE refuses a `to` that's there, as one step
// with the rename. A file system that doesn't have it (some network and
// FUSE ones) gives EINVAL, as a kernel older than 3.15 gives ENOSYS; then
// it's rename_unless_there. On macOS it's renameatx_np's RENAME_EXCL, which
// a file system without it refuses with ENOTSUP.
bool os_rename_directory(String from, String to) {
    Arena scratch = arena_make(1024);
    const char *cfrom = string_cstr(&scratch, from), *cto = string_cstr(&scratch, to);
#ifdef __APPLE__
    int result = path_rename(cfrom, cto, RENAME_EXCL);
    if (result != 0 && (errno == ENOTSUP || errno == EINVAL)) result = rename_unless_there(cfrom, cto);
#else
    int result = renameat2(AT_FDCWD, cfrom, AT_FDCWD, cto, RENAME_NOREPLACE);
    if (result != 0 && (errno == EINVAL || errno == ENOSYS)) result = rename_unless_there(cfrom, cto);
#endif
    if (result != 0) os_fail();
    arena_free(&scratch);
    return result == 0;
}

// The mode is copied as best it can be: a `to` that isn't there, or a
// chmod refused, leaves `from`'s as it was made.
bool os_replace_file(String from, String to) {
    Arena scratch = arena_make(1024);
    const char *c_from = string_cstr(&scratch, from), *c_to = string_cstr(&scratch, to);
    struct stat st;
    if (path_stat(c_to, &st) == 0 && S_ISREG(st.st_mode)) path_chmod(c_from, st.st_mode & 07777);
    bool ok = path_rename(c_from, c_to) == 0;
    if (!ok) os_fail();
    arena_free(&scratch);
    return ok;
}

// Empties the directory open as *fd: its names are read first, then each
// is removed within it. Every entry is looked at with fstatat's
// AT_SYMLINK_NOFOLLOW, so a link is unlinked as a link. A directory is
// opened within its parent with O_NOFOLLOW, which refuses a link, so one
// swapped in for the directory since it was looked at is never followed
// (ELOOP), as rm -r guards against too; it's emptied the same way, and
// then removed. While it's emptied, *fd is closed: holding one descriptor
// a level, a tree as deep as an archive's 3072 bytes of path allow (1536
// levels) would run out of them (`ulimit -n`, 1024 as a rule). Once it's
// emptied, the directory above is opened again as its "..", and taken
// only when it's still this one (its device and inode), so nothing is
// removed from a directory put there meanwhile. *fd is then the new
// descriptor, or -1 when there's none, for the caller to close. Something
// already gone by the time it's removed (ENOENT) is no failure.
static bool empty_directory(int *fd) {
    // fdopendir takes the descriptor it's given, so it's given a copy.
    int listing = fcntl(*fd, F_DUPFD_CLOEXEC, 0);
    if (listing < 0) return os_fail();
    DIR *d = fdopendir(listing);
    if (!d) {
        os_fail();
        close(listing);
        return false;
    }
    Arena scratch = arena_make(1024);
    Array<const char *> names = {};
    while (struct dirent *e = readdir(d)) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        array_add(&names, string_cstr(&scratch, str(e->d_name)));
    }
    closedir(d);  // and listing with it
    bool ok = true;
    for (s64 i = 0; ok && i < names.count; i++) {
        const char *name = names[i];
        struct stat st, here, back;
        if (fstatat(*fd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
            ok = errno == ENOENT ? true : os_fail();
            continue;
        }
        if (!S_ISDIR(st.st_mode)) {
            ok = (unlinkat(*fd, name, 0) == 0 || errno == ENOENT) ? true : os_fail();
            continue;
        }
        if (fstat(*fd, &here) != 0) {
            ok = os_fail();
            continue;
        }
        int child = openat(*fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (child < 0) {
            ok = os_fail();
            continue;
        }
        close(*fd);
        *fd = -1;
        ok = empty_directory(&child);
        if (ok) {
            *fd = openat(child, "..", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
            if (*fd < 0 || fstat(*fd, &back) != 0) {
                ok = os_fail();
            } else if (back.st_dev != here.st_dev || back.st_ino != here.st_ino) {
                errno = ENOENT;  // the directory it was in is no longer there
                ok = os_fail();
            }
        }
        if (child >= 0) close(child);
        if (ok) ok = (unlinkat(*fd, name, AT_REMOVEDIR) == 0 || errno == ENOENT) ? true : os_fail();
    }
    array_free(&names);
    arena_free(&scratch);
    return ok;
}

// `path` itself is looked at, and a directory opened, as empty_directory
// does an entry, by the path instead of within a parent.
bool os_remove_tree(String path) {
    Arena scratch = arena_make(1024);
    const char *cpath = string_cstr(&scratch, without_trailing_slashes(path));
    struct stat st;
    bool ok = true;
    if (path_stat(cpath, &st, AT_SYMLINK_NOFOLLOW) != 0) {
        ok = errno == ENOENT ? true : os_fail();
    } else if (!S_ISDIR(st.st_mode)) {
        ok = (path_unlink(cpath) == 0 || errno == ENOENT) ? true : os_fail();
    } else {
        int fd = path_open(cpath, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        ok = fd >= 0 ? empty_directory(&fd) : os_fail();
        if (fd >= 0) close(fd);
        if (ok) ok = (path_unlink(cpath, AT_REMOVEDIR) == 0 || errno == ENOENT) ? true : os_fail();
    }
    arena_free(&scratch);
    return ok;
}

u64 os_process_id() {
    return (u64)getpid();
}

bool os_process_alive(u64 pid) {
    // A pid_t is an int: one past it, or 0 and below (a process group's
    // to kill), is no process's.
    if (pid == 0 || pid > 0x7fffffff) return false;
    return kill((pid_t)pid, 0) == 0 || errno == EPERM;
}

String os_host_name(Arena *a) {
    // HOST_NAME_MAX is 64; a longer name is cut short, and its end may
    // then have no zero byte, which the last one here gives it.
    char name[256] = {};
    if (gethostname(name, sizeof name - 1) != 0) return String{};
    return string_copy(a, str(name));
}

bool os_file_age(String path, s64 *seconds) {
    Arena scratch = arena_make(1024);
    struct stat st;
    bool ok = path_stat(string_cstr(&scratch, path), &st, AT_SYMLINK_NOFOLLOW) == 0 || os_fail();
    arena_free(&scratch);
    if (!ok) return false;
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
#ifdef __APPLE__
    *seconds = (s64)now.tv_sec - (s64)st.st_mtimespec.tv_sec;
#else
    *seconds = (s64)now.tv_sec - (s64)st.st_mtim.tv_sec;
#endif
    return true;
}

static int compare_strings(const void *x, const void *y) {
    const String *a = (const String *)x, *b = (const String *)y;
    s64 n = a->count < b->count ? a->count : b->count;
    int c = n ? memcmp(a->data, b->data, (size_t)n) : 0;
    if (c) return c;
    return a->count < b->count ? -1 : a->count > b->count;
}

bool os_list_directory(Arena *a, String dir, Array<String> *names) {
    int fd = path_open(string_cstr(a, dir), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *d = fd >= 0 ? fdopendir(fd) : nullptr;
    if (!d) {
        os_fail();
        if (fd >= 0) close(fd);
        return false;
    }
    s64 first = names->count;
    while (struct dirent *e = readdir(d)) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        array_add(names, string_copy(a, str(e->d_name)));
    }
    closedir(d);
    qsort(names->data + first, (size_t)(names->count - first), sizeof(String), compare_strings);
    return true;
}

// The running program's own file, its links followed: /proc/self/exe's
// target on Linux; on macOS the path it was started by, made real.
String os_executable_directory(Arena *a) {
    char path[4096];
#ifdef __APPLE__
    char started[4096];
    uint32_t size = sizeof started;
    RIG_ASSERT(_NSGetExecutablePath(started, &size) == 0 && realpath(started, path));
    ssize_t n = (ssize_t)strlen(path);
#else
    ssize_t n = readlink("/proc/self/exe", path, sizeof path);
#endif
    RIG_ASSERT(n > 0 && n < (ssize_t)sizeof path);
    while (n > 0 && path[n - 1] != '/') n--;
    if (n > 1) n--;  // drop the slash, unless it's the root
    return string_copy(a, {(const u8 *)path, n});
}

String os_system_directory(Arena *) {
    return String{};
}

// Reads whatever is available on fd into buffer. False at the end of the
// stream.
static bool read_some(int fd, Array<u8> *buffer) {
    u8 chunk[65536];
    ssize_t n = read(fd, chunk, sizeof chunk);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) return true;
    if (n <= 0) return false;
    for (ssize_t i = 0; i < n; i++) array_add(buffer, chunk[i]);
    return true;
}

// Milliseconds on a clock that only goes forward, for timeouts: the time of
// day can jump when it's set.
static s64 milliseconds_now() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (s64)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// The same clock, to the nanosecond.
s64 os_nanoseconds() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (s64)t.tv_sec * 1000000000 + t.tv_nsec;
}

bool os_run(Arena *a, Array<String> argv, Process_Result *result) { return os_run_for(a, argv, {}, 0, result); }

bool os_run_in(Arena *a, Array<String> argv, String directory, Process_Result *result) {
    return os_run_for(a, argv, directory, 0, result);
}

bool os_run_for(Arena *a, Array<String> argv, String directory, s32 seconds, Process_Result *result) {
    return os_run_with_input(a, argv, directory, seconds, {}, result);
}

// The changes os_child_environment gave this thread, for run_process.
static thread_local const Os_Variable *child_changes;
static thread_local s64 child_change_count;

void os_child_environment(const Os_Variable *changes, s64 count) {
    RIG_ASSERT(count >= 0 && (changes || !count));
    child_changes = changes;
    child_change_count = count;
}

// The environment of the programs this thread starts, as posix_spawnp's
// envp, in the arena: this process's variables (environ's own strings),
// but those a change names, then each change that sets one (the last
// change to a name alone). environ itself when this thread has no
// changes.
static char **child_environment(Arena *a) {
    if (!child_change_count) return environ;
    s64 process_count = 0;
    while (environ[process_count]) process_count++;
    char **envp = arena_new_array<char *>(a, process_count + child_change_count + 1);
    s64 n = 0;
    for (s64 e = 0; e < process_count; e++) {
        String variable = str(environ[e]);
        s64 name_length = 0;
        while (name_length < variable.count && variable.data[name_length] != '=') name_length++;
        String name = string_slice(variable, 0, name_length);
        bool changed = false;
        for (s64 i = 0; i < child_change_count && !changed; i++) changed = string_eq(child_changes[i].name, name);
        if (!changed) envp[n++] = environ[e];
    }
    for (s64 i = 0; i < child_change_count; i++) {
        bool later = false;
        for (s64 j = i + 1; j < child_change_count && !later; j++) {
            later = string_eq(child_changes[i].name, child_changes[j].name);
        }
        if (later || child_changes[i].unset) continue;
        envp[n++] = (char *)string_cstr(
            a, string_printf(a, STR_FMT "=" STR_FMT, STR_ARG(child_changes[i].name), STR_ARG(child_changes[i].value)));
    }
    envp[n] = nullptr;
    return envp;
}

// os_run_with_input, and with `merge` os_run_merged: the program's stderr
// is then its stdout's pipe too. With `hold_stdin`, os_run_with_stdin_open:
// the input pipe is made, but nothing is written to it, and the parent's
// end closes only once the program has ended.
static bool run_process(Arena *a, Array<String> argv, String directory, s32 seconds, String input, bool merge,
                        bool hold_stdin, Process_Result *result) {
    RIG_ASSERT(argv.count > 0 && seconds >= 0);
    result->timed_out = false;
    char **cargv = arena_new_array<char *>(a, argv.count + 1);
    for (s64 i = 0; i < argv.count; i++) cargv[i] = (char *)string_cstr(a, argv[i]);
    // The child changes directory before it starts the program, so a
    // relative path to the program is made absolute first: it's this
    // process's, as on Windows.
    String program = argv[0];
    bool is_path = false;
    for (s64 i = 0; i < program.count; i++) {
        if (program.data[i] == '/') is_path = true;
    }
    if (directory.count && is_path && program.data[0] != '/') {
        cargv[0] = (char *)string_cstr(a, string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(os_current_directory(a)),
                                                         STR_ARG(program)));
    }

    int out_pipe[2], err_pipe[2], in_pipe[2] = {-1, -1};
    if (os_pipe2(out_pipe, O_CLOEXEC) < 0) return os_fail();
    if (os_pipe2(err_pipe, O_CLOEXEC) < 0) {
        os_fail();
        close(out_pipe[0]);
        close(out_pipe[1]);
        return false;
    }
    if ((input.count || hold_stdin) && os_pipe2(in_pipe, O_CLOEXEC) < 0) {
        os_fail();
        close(out_pipe[0]);
        close(out_pipe[1]);
        close(err_pipe[0]);
        close(err_pipe[1]);
        return false;
    }
    if (in_pipe[1] >= 0) os_writes_without_sigpipe(in_pipe[1]);

    // The child's stdout and stderr are the pipes' write ends (both the
    // first one's when merged: the second pipe then sees no writer and ends
    // at once), its stdin is /dev/null, or with input (or held open) the
    // read end of a third pipe. dup2 clears O_CLOEXEC on the copies, so only
    // they survive into the program.
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    if (in_pipe[0] >= 0) posix_spawn_file_actions_adddup2(&actions, in_pipe[0], 0);
    else posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, out_pipe[1], 1);
    posix_spawn_file_actions_adddup2(&actions, merge ? out_pipe[1] : err_pipe[1], 2);
    if (directory.count) posix_spawn_file_actions_addchdir_np(&actions, string_cstr(a, directory));
    // With a timeout the program gets a process group of its own, whose
    // number is its pid, so kill(-pid) ends it and whatever it started (a
    // child it gave its stdout to would keep the pipe open). Without one it
    // stays in ours, so Ctrl-C in the terminal reaches it too. It starts
    // with no signal blocked, whatever this thread's mask (a thread starts
    // with its creator's, and the caller may block signals), and with
    // SIGPIPE's default action, which a program expects, whatever this
    // process's: a caller that ignores SIGPIPE, so that a write to a closed
    // pipe fails rather than ends it, would pass that on otherwise.
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes,
                             POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | (seconds ? POSIX_SPAWN_SETPGROUP : 0) |
                                 OS_SPAWN_CLOEXEC_DEFAULT);
    if (seconds) posix_spawnattr_setpgroup(&attributes, 0);
    sigset_t none, pipe_signal;
    sigemptyset(&none);
    sigemptyset(&pipe_signal);
    sigaddset(&pipe_signal, SIGPIPE);
    posix_spawnattr_setsigmask(&attributes, &none);
    posix_spawnattr_setsigdefault(&attributes, &pipe_signal);
    pid_t pid;
    // This process's environment, or this thread's changes to it
    // (os_child_environment). posix_spawnp searches this process's PATH
    // for a bare argv[0], whatever the program's own PATH.
    int spawn_error = posix_spawnp(&pid, cargv[0], &actions, &attributes, cargv, child_environment(a));
    posix_spawnattr_destroy(&attributes);
    posix_spawn_file_actions_destroy(&actions);
    // The parent's copies of the child's ends close: the read ends would
    // otherwise never see the end of the output, and the input's writer
    // would never learn that the program had gone.
    close(out_pipe[1]);
    close(err_pipe[1]);
    if (in_pipe[0] >= 0) close(in_pipe[0]);
    if (spawn_error) {
        close(out_pipe[0]);
        close(err_pipe[0]);
        if (in_pipe[1] >= 0) close(in_pipe[1]);
        os_last_error = spawn_error;
        return false;
    }

    // Writing to a pipe whose reader has gone (a program that ended without
    // reading all its input) raises SIGPIPE, which would end this process
    // unless it ignores the signal. Ignoring it for the whole process while
    // the input is written would do, but only one thread at a time: two
    // would each put back what the other had set, and the process's other
    // threads would lose their own SIGPIPE meanwhile. So it's blocked in
    // this thread alone, for the loop below, as lsp_run_child blocks it:
    // write() then fails with EPIPE, and the signal, which went to this
    // thread, waits blocked, and is taken (sigtimedwait) before the mask is
    // put back, so it's never delivered. It's raised and waits so even when
    // the process ignores SIGPIPE: a blocked signal is kept, since its
    // action could change before it's unblocked.
    sigset_t mask_before;
    sigemptyset(&mask_before);
    bool broken_pipe = false;
    if (input.count) {
        pthread_sigmask(SIG_BLOCK, &pipe_signal, &mask_before);
        // A write mustn't block when the pipe is full, so the loop below
        // goes on reading the program's output meanwhile.
        fcntl(in_pipe[1], F_SETFL, fcntl(in_pipe[1], F_GETFL) | O_NONBLOCK);
    }

    // Read both pipes as data arrives: reading one to its end first would
    // deadlock with a child that fills the other. The pipes end when every
    // program holding them has ended, so with a timeout poll waits no longer
    // than what's left of it, and then kills the group; the pipes then end
    // too. The input, if any, is written in the same loop whenever its pipe
    // has room (POLLOUT), and its pipe closed once it's all written, or when
    // the program can no longer read it. A held pipe isn't polled.
    Array<u8> out = {}, err = {};
    struct pollfd fds[3] = {
        {out_pipe[0], POLLIN, 0}, {err_pipe[0], POLLIN, 0}, {hold_stdin ? -1 : in_pipe[1], POLLOUT, 0}};
    Array<u8> *buffers[2] = {&out, &err};
    int open_count = 2;
    s64 written = 0;
    s64 deadline = seconds ? milliseconds_now() + (s64)seconds * 1000 : 0;
    while (open_count > 0) {
        int wait = -1;  // for ever
        if (deadline && !result->timed_out) {
            s64 left = deadline - milliseconds_now();
            if (left <= 0) {
                // Whether it had ended, looked at without reaping it.
                siginfo_t ended = {};
                result->ended_first =
                    waitid(P_PID, (id_t)pid, &ended, WEXITED | WNOHANG | WNOWAIT) == 0 && ended.si_pid == pid;
                kill(-pid, SIGKILL);
                result->timed_out = true;
            } else {
                wait = (int)left;
            }
        }
        if (poll(fds, 3, wait) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 0; i < 2; i++) {
            if (fds[i].fd < 0 || !(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            if (!read_some(fds[i].fd, buffers[i])) {
                close(fds[i].fd);
                fds[i].fd = -1;  // poll ignores negative descriptors
                open_count--;
            }
        }
        if (fds[2].fd >= 0 && (fds[2].revents & (POLLOUT | POLLHUP | POLLERR))) {
            ssize_t n = write(fds[2].fd, input.data + written, (size_t)(input.count - written));
            int error = n < 0 ? errno : 0;
            if (n > 0) written += n;
            if (error == EPIPE) broken_pipe = true;  // the program has gone
            bool failed = error && error != EINTR && error != EAGAIN;
            if (failed || written == input.count) {
                close(fds[2].fd);
                fds[2].fd = -1;
            }
        }
    }
    // The output ended before the input was all written (the program
    // closed its stdout and stderr, or ended): the rest is dropped.
    if (fds[2].fd >= 0) close(fds[2].fd);
    if (input.count) {
        if (broken_pipe) {
            os_take_pending_sigpipe(&pipe_signal);
        }
        pthread_sigmask(SIG_SETMASK, &mask_before, nullptr);
    }

    // The pipes can end before the program does: it may close its stdout
    // and stderr and run on. Within the time left, check every 10 ms
    // whether it has ended (WNOHANG: don't wait), and kill it when time is
    // up; then wait for it.
    int status = 0;
    while (deadline && !result->timed_out) {
        pid_t ended = waitpid(pid, &status, WNOHANG);
        if (ended == pid) break;
        if (ended < 0 && errno != EINTR) break;
        if (milliseconds_now() >= deadline) {
            kill(-pid, SIGKILL);
            result->timed_out = true;
            break;
        }
        struct timespec pause = {0, 10 * 1000000};
        nanosleep(&pause, nullptr);
    }
    if (!deadline || result->timed_out) {
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
    }
    if (hold_stdin) close(in_pipe[1]);
    // A program killed by a signal reports 128 + the signal, as shells do.
    result->exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    result->out = string_copy(a, {out.data, out.count});
    result->err = string_copy(a, {err.data, err.count});
    array_free(&out);
    array_free(&err);
    return true;
}

// The program os_run_attached waits for (0 when none), and the last signal
// asking this process to stop that pass_on_stop was given, which it passes
// on to the program. Each is written by one side and read by the other in
// the order that makes sure one of them sends the signal (pass_on_stop and
// os_run_attached), with sequentially consistent atomics: the handler may
// run on another thread than the one waiting.
static int attached_program = 0;
static int stop_signal = 0;

// SIGINT, SIGTERM and SIGHUP's handler while os_run_attached waits: the
// signal is passed on to the program, so the program stops when rig is
// stopped (by an editor ending its task, a CI's timeout, the terminal
// closing), rather than running on, a hung test forever, holding the
// output rig was given. rig then ends when the program does: by the
// signal, when that ended the program, otherwise with its status.
// Async-signal-safe: atomics and kill.
static void pass_on_stop(int signal) {
    __atomic_store_n(&stop_signal, signal, __ATOMIC_SEQ_CST);
    int program = __atomic_load_n(&attached_program, __ATOMIC_SEQ_CST);
    if (program > 0) kill(program, signal);
}

bool os_run_attached(Arena *a, Array<String> argv, s32 *exit_code) {
    RIG_ASSERT(argv.count > 0);
    fflush(stdout);
    fflush(stderr);
    char **cargv = arena_new_array<char *>(a, argv.count + 1);
    for (s64 i = 0; i < argv.count; i++) cargv[i] = (char *)string_cstr(a, argv[i]);
    // A stop signal is passed on (pass_on_stop) from before the program
    // starts until it has ended. One this process ignores (nohup's SIGHUP)
    // stays ignored, so the program inherits that as it would have:
    // posix_spawn gives the program the default action for each signal
    // this process handles, and keeps those it ignores.
    const int stops[3] = {SIGINT, SIGTERM, SIGHUP};
    struct sigaction pass = {}, before[3] = {};
    pass.sa_handler = pass_on_stop;
    sigemptyset(&pass.sa_mask);
    pass.sa_flags = SA_RESTART;
    bool handled[3] = {};
    __atomic_store_n(&attached_program, 0, __ATOMIC_SEQ_CST);
    __atomic_store_n(&stop_signal, 0, __ATOMIC_SEQ_CST);
    for (int i = 0; i < 3; i++) {
        if (sigaction(stops[i], nullptr, &before[i]) == 0 && before[i].sa_handler != SIG_IGN) {
            handled[i] = sigaction(stops[i], &pass, nullptr) == 0;
        }
    }
    // No file actions: the program keeps our descriptors 0, 1 and 2, and
    // stays in our process group, so Ctrl-C in the terminal reaches it too.
    pid_t pid;
    int spawn_error = posix_spawnp(&pid, cargv[0], nullptr, nullptr, cargv, environ);
    if (!spawn_error) {
        // A signal that came before the program was known is sent now; one
        // that comes after is sent by the handler (both, at worst: the same
        // signal twice).
        __atomic_store_n(&attached_program, (int)pid, __ATOMIC_SEQ_CST);
        int early = __atomic_load_n(&stop_signal, __ATOMIC_SEQ_CST);
        if (early) kill(pid, early);
    }
    // The program is waited for without being reaped (WNOWAIT), and only
    // reaped once the handler can no longer pass a signal on to it: until
    // then its process id is its own, never another process's.
    int status = 0;
    bool waited = true;
    siginfo_t ended;
    while (!spawn_error && waitid(P_PID, (id_t)pid, &ended, WEXITED | WNOWAIT) < 0) {
        if (errno != EINTR) {
            waited = os_fail();
            break;
        }
    }
    __atomic_store_n(&attached_program, 0, __ATOMIC_SEQ_CST);
    while (!spawn_error && waited && waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            waited = os_fail();
            break;
        }
    }
    for (int i = 0; i < 3; i++) {
        if (handled[i]) sigaction(stops[i], &before[i], nullptr);
    }
    if (spawn_error) {
        os_last_error = spawn_error;
        return false;
    }
    if (!waited) return false;
    // The program ended by the signal that stopped this process, passed
    // on: this process ends by it too, as it would have with no program to
    // pass it on to, so what started it sees it stopped, not ended with a
    // status of its own (a shell running rig test in a loop stops at
    // Ctrl-C, rather than going on with the next).
    int stop = __atomic_load_n(&stop_signal, __ATOMIC_SEQ_CST);
    if (stop && WIFSIGNALED(status) && WTERMSIG(status) == stop) {
        fflush(stdout);
        fflush(stderr);
        signal(stop, SIG_DFL);
        raise(stop);
    }
    *exit_code = WIFSIGNALED(status) ? 128 + WTERMSIG(status) : WEXITSTATUS(status);
    return true;
}

bool os_run_with_input(Arena *a, Array<String> argv, String directory, s32 seconds, String input,
                       Process_Result *result) {
    return run_process(a, argv, directory, seconds, input, false, false, result);
}

bool os_run_with_stdin_open(Arena *a, Array<String> argv, String directory, s32 seconds, Process_Result *result) {
    return run_process(a, argv, directory, seconds, {}, false, true, result);
}

bool os_run_merged(Arena *a, Array<String> argv, String directory, s32 seconds, Process_Result *result) {
    return run_process(a, argv, directory, seconds, {}, true, false, result);
}

// The arena is in os.h's signature for Windows, which converts its UTF-16
// command line into it; Linux's argv is UTF-8 already, so the strings point
// into argv and need no copy.
Array<String> os_arguments([[maybe_unused]] Arena *a, int argc, char **argv) {
    Array<String> args = {};
    for (int i = 0; i < argc; i++) array_add(&args, str(argv[i]));
    return args;
}

// getcwd() names the directory with every symlink on the way to it
// resolved: started in ~/work, a symlink to /data/work, it says /data/work.
// A shell keeps the name the directory was reached by in $PWD, and that's
// the name the user, and VS Code, know it by. So, as LLVM's current_path
// does, $PWD is the answer when it's an absolute name of the very same
// directory (the same device and inode: a $PWD inherited from a process
// that ran somewhere else names another), and getcwd()'s name otherwise.
String os_current_directory(Arena *a) {
    const char *pwd = getenv("PWD");
    struct stat named, here;
    if (pwd && pwd[0] == '/' && stat(pwd, &named) == 0 && stat(".", &here) == 0 && named.st_dev == here.st_dev &&
        named.st_ino == here.st_ino) {
        String s = string_copy(a, str(pwd));
        while (s.count > 1 && s.data[s.count - 1] == '/') s.count--;  // no trailing separator
        return s;
    }
    char *path = getcwd(nullptr, 0);
    RIG_ASSERT(path);
    String s = string_copy(a, str(path));
    free(path);
    return s;
}

// getenv's value is the environment's own, which a later setenv may
// change or free, so it's copied.
bool os_environment(Arena *a, String name, String *value) {
    const char *found = getenv(string_cstr(a, name));
    if (!found) {
        os_last_error = ENOENT;
        return false;
    }
    *value = string_copy(a, str(found));
    return true;
}

String os_real_path(Arena *a, String path) {
    char *real = realpath(string_cstr(a, path), nullptr);
    if (!real) return path;
    String result = string_copy(a, str(real));
    free(real);
    return result;
}

String os_absolute_path(Arena *a, String path) {
    if (path.count && path.data[0] == '/') return path;
    return string_printf(a, STR_FMT "/" STR_FMT, STR_ARG(os_current_directory(a)), STR_ARG(path));
}

// The compiler's own "C" locale, made once and kept for the process's
// life. For "C" glibc's newlocale gives its own static locale object,
// allocating nothing, so it never fails; the null check where it's used
// only guards a C library that would.
static locale_t os_compiler_c_locale() {
    static locale_t c_locale = newlocale(LC_ALL_MASK, "C", (locale_t)0);
    return c_locale;
}

// strerror's sentence for `code` in the "C" locale's words, safe on any
// thread. macOS has no strerror_l, nor translates the sentences: there
// it's strerror_r's.
static String os_c_error_message(Arena *a, int code) {
#ifdef __APPLE__
    char message[256];
    if (strerror_r(code, message, sizeof message) != 0) snprintf(message, sizeof message, "error %d", code);
    return string_copy(a, str(message));
#else
    locale_t c_locale = os_compiler_c_locale();
    const char *message = c_locale ? strerror_l(code, c_locale) : strerror(code);
    return string_copy(a, str(message));
#endif
}

// In the "C" locale's words, whatever locale the thread is in: during a
// run it is the program's (os_c_locale_for_run), whose LC_MESSAGES would
// translate strerror's (spec 10.8).
String os_error_message(Arena *a) {
    return os_c_error_message(a, os_last_error);
}

struct Thread_Start {
    void (*fn)(void *data);
    void *data;
    // os_run_on_stack's: the signals its thread blocks while fn runs, the
    // caller's own (thread_start). lsp_thread_start leaves it out, which
    // would warn without the default, and its threads ignore it.
    sigset_t mask = {};
};

// Whether os_leave_c_call has gone back once, from any thread's C, and the
// thread it did so on, written first.
static bool os_c_was_left;
static pthread_t os_c_left_by;

// Once C was left, this thread flushes C's streams itself, as its last act:
// the C may have been left inside a stream's function, and only the thread
// that took a stream's lock can still use it. Any other, the main thread
// flushing them among them, would wait for ever.
static void *thread_start(void *start) {
    Thread_Start *s = (Thread_Start *)start;
    pthread_sigmask(SIG_SETMASK, &s->mask, nullptr);
    s->fn(s->data);
    if (__atomic_load_n(&os_c_was_left, __ATOMIC_SEQ_CST)) fflush(nullptr);
    return nullptr;
}

// The signals the crash hook catches (os_flush_streams_on_crash): a fault's,
// a bad instruction's, a division by zero's and abort's.
static const int os_crash_signals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};

bool os_run_on_stack(u64 stack_size, void (*fn)(void *data), void *data) {
    Thread_Start start = {fn, data};
    // A signal sent to the whole process, with kill, by an alarm or by the
    // terminal, goes to a thread that doesn't block it, the main thread
    // first on Linux. There its handler would run while the new thread went
    // on: past the kill it called, or waiting in a pause, a sleep or a read
    // that only a signal on its own thread cuts short, as it does in a
    // built program (issue #418). Nor would a signal the new thread blocks,
    // to take it with sigwait, wait for that: this thread would take it,
    // and the process could die of it. So every signal is blocked here while
    // the new thread runs, and goes to that one, the one doing the work. The
    // default action of a signal such as Ctrl+C's ends every thread,
    // whichever one the signal goes to. They are blocked before the thread is
    // made, since it may send one before this thread runs again. A thread
    // starts with its creator's mask, so the new one first puts back the
    // caller's (thread_start). (sigfillset leaves out the two signals glibc
    // keeps for itself, one of which setuid sends every thread and waits
    // for.)
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, &start.mask);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    int error = pthread_attr_setstacksize(&attributes, (size_t)stack_size);
    pthread_t thread;
    if (!error) error = pthread_create(&thread, &attributes, thread_start, &start);
    pthread_attr_destroy(&attributes);
    if (!error) pthread_join(thread, nullptr);
    pthread_sigmask(SIG_SETMASK, &start.mask, nullptr);
    if (error) {
        os_last_error = error;
        return false;
    }
    return true;
}

u64 os_stack_size() {
#ifdef __APPLE__
    return (u64)pthread_get_stacksize_np(pthread_self());
#else
    pthread_attr_t attributes;
    if (pthread_getattr_np(pthread_self(), &attributes) != 0) return 0;
    size_t size = 0;
    pthread_attr_getstacksize(&attributes, &size);
    pthread_attr_destroy(&attributes);
    return (u64)size;
#endif
}

bool os_on_main_thread() {
#ifdef __APPLE__
    return pthread_main_np() != 0;
#else
    return gettid() == getpid();  // the main thread's id is the process's
#endif
}

// Compile-time execution.

// The signals this thread blocked when its run started.
static thread_local sigset_t os_noted_signals;

void os_note_signals() {
    pthread_sigmask(SIG_BLOCK, nullptr, &os_noted_signals);
}

void os_put_back_signals() {
    pthread_sigmask(SIG_SETMASK, &os_noted_signals, nullptr);
}

// _longjmp, unlike longjmp on macOS, leaves the signals blocked as they
// are, so they're put back first.
//
// On macOS, C left in a signal's handler that runs on an alternate stack
// (SA_ONSTACK) leaves the thread counted as on that stack, so a later
// sigaltstack on it fails with EPERM. setjmp and longjmp would put that
// back too, but setjmp takes about 280 ns there, on every call of C, and
// _setjmp 3; the run has failed by then, and rig never calls sigaltstack.
void os_leave_c_call(jmp_buf at) {
    os_c_left_by = pthread_self();
    __atomic_store_n(&os_c_was_left, true, __ATOMIC_SEQ_CST);
    os_put_back_signals();
    _longjmp(at, 1);
}

void os_end_if_c_was_left(int status) {
    if (__atomic_load_n(&os_c_was_left, __ATOMIC_SEQ_CST)) _exit(status);
}

// Only stdout is flushed: another thread may be waiting for input with
// stdin's lock held, which fflush(nullptr) would wait for. Once C was left,
// stdout's own lock may be held for good (thread_start), so then it's
// flushed only if nobody else holds it.
//
// Several threads may come here at once, those a C library shares its work
// among, say: the first past the flush writes the message, and the others
// wait for it to end the process. The first past the flush, not the first
// to come, as one that waits may hold stdout's lock, which the flush would
// wait for in turn. Every signal is blocked before one is chosen, so that
// no handler comes back here on the thread that is to write, and waits for
// that same thread.
void os_end_with(const char *message) {
    if (!__atomic_load_n(&os_c_was_left, __ATOMIC_SEQ_CST) || ftrylockfile(stdout) == 0) fflush(stdout);
    sigset_t all;
    sigfillset(&all);
    pthread_sigmask(SIG_BLOCK, &all, nullptr);
    static bool begun;
    if (__atomic_exchange_n(&begun, true, __ATOMIC_SEQ_CST)) {
        for (;;) pause();
    }
    ssize_t written = write(STDERR_FILENO, message, strlen(message));
    (void)written;
    _exit(1);
}

// Flushes, then raises the same signal again. SA_RESETHAND has put back
// the default action before this ran, and the signal is blocked while it
// runs (no SA_NODEFER), so the one raised here waits, and ends the process
// as it would have with no handler, 128 + the signal to the shell, as soon
// as this returns. Returning alone isn't enough: a fault would happen again
// at the same instruction, but a signal sent with raise or kill, which C
// the compiler runs may call, isn't sent again, and the process would go
// on. The default action ends every thread, whichever one the signal is
// raised on; but run on another thread, this would leave the thread doing
// the work going on while it flushes, racing the flush and printing past
// the kill. So a signal sent with kill, to the whole process, comes here on
// that thread too, as os_run_on_stack's waiting thread blocks every
// signal, as does macOS's that waits for the parent's end
// (os_signal_when_parent_ends), and rig lsp-check's that watches its server
// every one but SIGTERM (lsp_check_stdio). A fault inside the flush ends
// the process with the default action. The default action is put back here
// too: POSIX leaves it to the system whether SA_RESETHAND does so for
// SIGILL, and macOS doesn't, so the SIGILL raised here would come back to
// this handler, again and again.
//
// Once C was left, a stream's lock may be held for good by the thread that
// left it (thread_start). That thread can still flush them all; on any
// other, a thread C made, fflush(nullptr) would wait for ever, so there
// only stdout is flushed, and only if nobody else holds its lock, as in
// os_end_with.
static void os_flush_on_signal(int crash) {
    signal(crash, SIG_DFL);
    if (!__atomic_load_n(&os_c_was_left, __ATOMIC_SEQ_CST) || pthread_equal(pthread_self(), os_c_left_by)) {
        fflush(nullptr);
    } else if (ftrylockfile(stdout) == 0) {
        fflush(stdout);
    }
    raise(crash);
}

static bool os_install_crash_flush() {
    struct sigaction flush = {};
    flush.sa_handler = os_flush_on_signal;
    flush.sa_flags = SA_RESETHAND;
    sigemptyset(&flush.sa_mask);
    for (int crash : os_crash_signals) sigaction(crash, &flush, nullptr);
    return true;
}

// A static's initializer runs once, the first time, even when threads call
// at the same time.
void os_flush_streams_on_crash() {
    static bool installed = os_install_crash_flush();
    (void)installed;
}

// The compiler is linked with libc and libm dynamically (build.sh's -lm,
// which LLVM needs too), so both are loaded already: RTLD_NOLOAD takes a
// handle to each without loading anything, kept for the process's life.
// libc is searched first, as a program's link line names libc.so.6 before
// libm.so.6 (10.6), so a name both export (copysign, frexp, ldexp, modf,
// scalbn) is libc's, as a program's call binds to it at run time; then
// libm, for its own (sqrt, sinf, hypotf). dlsym on libc's handle searches
// libc and the dynamic loader it depends on; on libm's, libm and what it
// depends on, libc again, which is harmless after libc's own search. A
// handle that couldn't be taken is skipped rather than ending the search.
// RTLD_DEFAULT would search every library the compiler loaded, libstdc++
// among them, and find functions no program can link (10.6). Neither handle
// finds what libc.so.6 doesn't export (atexit, at_quick_exit,
// pthread_atfork), which a program gets from Rig's runtime and
// interp_c_functions.cpp gives instead. dlsym finds data too (stdout,
// environ): the interpreter calls what a #foreign declaration names, as the
// linker would link it.
//
// On macOS the C library and its maths are both libSystem.B.dylib, which
// the compiler is linked with as every program is (10.6): one handle, and
// dlsym on it searches what libSystem re-exports, libsystem_c's functions
// and libsystem_m's alike. libc++, which the compiler loads too, isn't
// among them. atexit and pthread_atfork are interp_c_functions.cpp's, as
// on Linux.
void *os_find_c_function(String name) {
#ifdef __APPLE__
    static void *libc = dlopen("/usr/lib/libSystem.B.dylib", RTLD_LAZY | RTLD_NOLOAD);
    static void *libm = nullptr;
#else
    static void *libc = dlopen("libc.so.6", RTLD_LAZY | RTLD_NOLOAD);
    static void *libm = dlopen("libm.so.6", RTLD_LAZY | RTLD_NOLOAD);
#endif
    Arena scratch = arena_make(1024);
    const char *c_name = string_cstr(&scratch, name);
    void *f = libc ? dlsym(libc, c_name) : nullptr;
    if (!f && libm) f = dlsym(libm, c_name);
    arena_free(&scratch);
    return f;
}

// The compiler and every library it calls write through glibc's one set
// of streams, so their output is in order with nothing flushed.
bool os_before_c_call(const void *) {
    return false;
}

// Never called: os_before_c_call is always false here.
void os_after_c_call() {}

// LC_GLOBAL_LOCALE makes the thread follow the global locale again, the
// one setlocale sets.
void os_c_locale_for_run() {
    uselocale(LC_GLOBAL_LOCALE);
}

// The thread's own "C" is os_compiler_c_locale.
void os_c_locale_for_compiler() {
    locale_t c_locale = os_compiler_c_locale();
    if (c_locale) uselocale(c_locale);
}

// Never called: a run's setlocale is glibc's own here, not a wrapper, and
// the switches around a run, a few ns, are always made, as a library's
// setlocale changes the global locale the compiler's thread reads too.
void os_c_locale_will_change() {}

// setlocale changes the global locale whatever the thread uses, and a
// thread with a locale of its own keeps it. The query is the global
// locale's name too.
void os_c_locale_reset() {
    const char *now = setlocale(LC_ALL, nullptr);
    if (!now || strcmp(now, "C") != 0) setlocale(LC_ALL, "C");
}

// dlopen takes a name with a slash in it as a path, from the current
// directory, and searches for any other as the dynamic loader searches
// (LD_LIBRARY_PATH, the cache, the system's directories). Its failure
// isn't in errno but in dlerror's sentence, "PATH: cannot open shared
// object file: No such file or directory", whose PATH, which the caller
// says already, is left out. The sentence is made in the "C" locale's
// words: dlerror translates it by the thread's LC_MESSAGES, the program's
// during a run (spec 10.8). dlopen itself runs in the thread's locale, as
// it runs the library's constructors, the program's code. macOS's
// RTLD_FIRST is for os_library_function.
bool os_load_library(Arena *a, String path, void **library, String *error) {
#ifdef __APPLE__
    int mode = RTLD_NOW | RTLD_LOCAL | RTLD_FIRST;
#else
    int mode = RTLD_NOW | RTLD_LOCAL;
#endif
    *library = dlopen(string_cstr(a, path), mode);
    if (!*library) {
        locale_t c_locale = os_compiler_c_locale();
        locale_t was = c_locale ? uselocale(c_locale) : (locale_t)0;
        const char *message = dlerror();
        String reason = string_copy(a, str(message ? message : "dlopen failed"));
        if (c_locale) uselocale(was);
        if (reason.count > path.count + 2 && memcmp(reason.data, path.data, (size_t)path.count) == 0 &&
            reason.data[path.count] == ':' && reason.data[path.count + 1] == ' ') {
            reason = string_slice(reason, path.count + 2, reason.count - path.count - 2);
        }
        *error = reason;
        return false;
    }
    return true;
}

// dlsym on a handle searches its file, then the libraries it needs, so a
// library that links libc would give libc's strlen as its own. The symbol
// is kept only when it's in the file itself: when the file dladdr1 says
// holds it (its link_map) is the handle's, which dlinfo gives. Both write
// a struct link_map *, kept here as a void *: <link.h>, which declares it,
// is a name src/ has a file of its own by.
//
// macOS needs none of that: dlsym on a handle opened with RTLD_FIRST
// (os_load_library) searches the file and the libraries it re-exports, and
// no other it needs, which is what the linker takes for the library's own.
// A framework's functions are often re-exported: Cocoa has none itself, and
// gives AppKit's and Foundation's.
void *os_library_function(void *library, String name) {
    Arena scratch = arena_make(1024);
    void *f = dlsym(library, string_cstr(&scratch, name));
    arena_free(&scratch);
#ifndef __APPLE__
    void *own = nullptr, *holder = nullptr;
    Dl_info info = {};
    if (f && (dlinfo(library, RTLD_DI_LINKMAP, &own) != 0 || !dladdr1(f, &info, &holder, RTLD_DL_LINKMAP) ||
              holder != own)) {
        f = nullptr;
    }
#endif
    return f;
}
