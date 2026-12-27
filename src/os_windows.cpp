// os_windows.cpp: os.h on Windows, through the Win32 API. Paths and command
// lines go to Windows as UTF-16, converted from Rig's UTF-8 Strings.

#include "os.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <corecrt_startup.h>  // _configure_wide_argv
#include <locale.h>           // setlocale, _configthreadlocale, for os_c_locale_for_run and the others
#include <process.h>          // _cexit, for os_exit_through_ucrtbase
#include <signal.h>           // signal and SIGABRT, for os_flush_streams_on_crash
#include <stdlib.h>           // __p___argc, __p___wargv; _set_invalid_parameter_handler, for os_flush_streams_on_crash

// GetLastError() of the last failing os_ function on this thread: one
// thread's failure can't become another's reason.
static thread_local DWORD os_last_error;

static bool os_fail() {
    os_last_error = GetLastError();
    return false;
}

// UTF-8 to a zero-terminated UTF-16 string in the arena.
static wchar_t *to_wide(Arena *a, String s) {
    int n = s.count ? MultiByteToWideChar(CP_UTF8, 0, (const char *)s.data, (int)s.count, nullptr, 0) : 0;
    wchar_t *w = arena_new_array<wchar_t>(a, n + 1);
    if (n) MultiByteToWideChar(CP_UTF8, 0, (const char *)s.data, (int)s.count, w, n);
    w[n] = 0;
    return w;
}

// A path for the wide file functions, zero-terminated UTF-16 in the arena.
// Without a manifest saying the program knows long paths, Windows holds
// those functions to 260 characters (MAX_PATH), a name below a deep
// directory in the cache past it, where Linux takes 4096 bytes. A path in
// the \\?\ form isn't held to that, up to 32,767 characters, but isn't
// made whole either: Windows takes it as it is, with no '/' turned into a
// '\', no "." or ".." taken out, and a trailing dot or space kept. So a
// path, "C:\x", "C:/x", a share's, "\\server\share\x", or one relative to
// the current directory, is first made whole as Windows itself makes it
// before opening it (GetFullPathNameW: absolute, from the current
// directory, the current drive's or a drive's own; '\' separators; no "."
// or ".."; a name's trailing dots and spaces dropped), then given the \\?\
// form, \\?\C:\x or \\?\UNC\server\share\x, so it names the file it named
// before, and a long one can be reached too. A path in the \\?\ or \\.\
// form already, and one GetFullPathNameW takes for a device ("C:\x\CON" is
// \\.\CON), are as they were, as is one in the NT form, \??\C:\x. Only
// paths for the file functions go through this: a command line, the
// linker's arguments among them, a child's directory, and a library
// LoadLibraryExW loads take paths as they are.
static wchar_t *to_wide_path(Arena *a, String path) {
    wchar_t *wide = to_wide(a, path);
    bool prefixed = path.count >= 4 && is_separator(path.data[0], true) && is_separator(path.data[1], true) &&
                    (path.data[2] == '?' || path.data[2] == '.') && is_separator(path.data[3], true);
    // \??\C:\x, the NT form, which CreateFileW takes as it is, as it takes
    // \\?\C:\x; GetFullPathNameW would make it C:\??\C:\x.
    bool nt = path.count >= 4 && memcmp(path.data, "\\??\\", 4) == 0;
    if (path.count == 0 || prefixed || nt) return wide;
    DWORD room = GetFullPathNameW(wide, 0, nullptr, nullptr);
    if (!room) return wide;
    // Room for \\?\UNC before it, of which the full path's own "\\" is two.
    wchar_t *full = arena_new_array<wchar_t>(a, (s64)room + 8);
    const s64 at = 8;
    DWORD n = GetFullPathNameW(wide, room, full + at, nullptr);
    if (!n || n >= room) return wide;
    wchar_t *made = full + at;
    if (made[0] == L'\\' && made[1] == L'\\') {
        // A device, \\.\CON: exactly the \\.\ and \\?\ prefixes, not a
        // server whose name starts with a dot or a '?', \\.srv\share\x,
        // which is a share's path like any other.
        if ((made[2] == L'?' || made[2] == L'.') && made[3] == L'\\') return made;
        // \\server\share\x is \\?\UNC\server\share\x: "\\?\UNC" in place
        // of its first '\'.
        made -= 6;
        memcpy(made, L"\\\\?\\UNC", 7 * sizeof(wchar_t));
        return made;
    }
    made -= 4;
    memcpy(made, L"\\\\?\\", 4 * sizeof(wchar_t));
    return made;
}

// Zero-terminated UTF-16 to UTF-8 in the arena.
static String from_wide(Arena *a, const wchar_t *w, int length = -1) {
    if (length < 0) length = (int)wcslen(w);
    int n = length ? WideCharToMultiByte(CP_UTF8, 0, w, length, nullptr, 0, nullptr, nullptr) : 0;
    u8 *s = (u8 *)arena_alloc(a, (u64)n + 1, 1);
    if (n) WideCharToMultiByte(CP_UTF8, 0, w, length, (char *)s, n, nullptr, nullptr);
    return {s, n};
}

// Opened sharing every access, as os_file_id opens it, so a file another
// program holds open (an editor's) can be read as it can be identified; one
// that shrinks while it's read is read to its new end. Without
// FILE_FLAG_BACKUP_SEMANTICS CreateFileW refuses a directory, so a
// directory isn't read as a file (os.h); its reason, access denied, would
// send the user to the file's permissions, so a directory's is
// ERROR_DIRECTORY_NOT_SUPPORTED instead, as Linux's is EISDIR, and so is
// that of a directory named with a trailing '\' ("dir\"), which CreateFileW
// refuses as a path not found. The file opened to read, or
// INVALID_HANDLE_VALUE with the reason remembered: for os_read_file and
// os_file_readable.
static HANDLE open_to_read(Arena *a, String path) {
    wchar_t *wpath = to_wide_path(a, path);
    HANDLE file = CreateFileW(wpath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        DWORD attributes = GetFileAttributesW(wpath);
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            error = ERROR_DIRECTORY_NOT_SUPPORTED;
        }
        os_last_error = error;
    }
    return file;
}

void *os_zeroed_pages(u64 size) {
    return VirtualAlloc(nullptr, (SIZE_T)size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

void os_free_pages(void *pages) {
    VirtualFree(pages, 0, MEM_RELEASE);
}

bool os_read_file(Arena *a, String path, String *out) {
    HANDLE file = open_to_read(a, path);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size)) {
        os_fail();
        CloseHandle(file);
        return false;
    }
    u8 *data = (u8 *)arena_alloc(a, (u64)size.QuadPart + 1, 1);  // + 1: a zero after, for C
    s64 done = 0;
    while (done < size.QuadPart) {
        DWORD chunk = (DWORD)(size.QuadPart - done > (1 << 30) ? (1 << 30) : size.QuadPart - done);
        DWORD n = 0;
        if (!ReadFile(file, data + done, chunk, &n, nullptr)) {
            os_fail();
            CloseHandle(file);
            return false;
        }
        if (n == 0) break;  // the file shrank
        done += n;
    }
    CloseHandle(file);
    *out = {data, done};
    return true;
}

bool os_read_file_parts(String path, bool (*take)(void *context, String part), void *context) {
    Arena scratch = arena_make(1024);
    HANDLE file = open_to_read(&scratch, path);
    arena_free(&scratch);
    if (file == INVALID_HANDLE_VALUE) return false;
    const DWORD PART = 1 << 20;
    u8 *buffer = (u8 *)heap_realloc(nullptr, PART);
    bool ok = true;
    for (;;) {
        DWORD n = 0;
        if (!ReadFile(file, buffer, PART, &n, nullptr)) {
            ok = os_fail();
            break;
        }
        if (n == 0) break;
        if (!take(context, String{buffer, (s64)n})) break;
    }
    free(buffer);
    CloseHandle(file);
    return ok;
}

bool os_file_readable(String path) {
    Arena scratch = arena_make(1024);
    HANDLE file = open_to_read(&scratch, path);
    arena_free(&scratch);
    if (file == INVALID_HANDLE_VALUE) return false;
    CloseHandle(file);
    return true;
}

// ReadFile on the standard input handle itself, not the C runtime's stdin:
// the handle gives the bytes as they are, where the C runtime's text mode
// would turn "\r\n" into "\n" and stop at a Ctrl+Z (0x1A).
bool os_read_stdin(Arena *a, String *out) {
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (input == nullptr || input == INVALID_HANDLE_VALUE) {
        SetLastError(ERROR_INVALID_HANDLE);  // started with no stdin at all
        return os_fail();
    }
    Array<u8> buffer = {};
    u8 chunk[65536];
    for (;;) {
        DWORD n = 0;
        if (!ReadFile(input, chunk, sizeof chunk, &n, nullptr)) {
            // A pipe whose writer has closed it reports its end this way.
            if (GetLastError() == ERROR_BROKEN_PIPE) break;
            os_fail();
            array_free(&buffer);
            return false;
        }
        if (n == 0) break;  // the end of a file, or Ctrl+Z on a console
        for (DWORD i = 0; i < n; i++) array_add(&buffer, chunk[i]);
    }
    u8 *data = (u8 *)arena_alloc(a, (u64)buffer.count + 1, 1);  // + 1: a zero after, for C
    if (buffer.count) memcpy(data, buffer.data, (size_t)buffer.count);
    *out = {data, buffer.count};
    array_free(&buffer);
    return true;
}

bool os_write_file(String path, String data) {
    Arena scratch = arena_make(1024);
    HANDLE file = CreateFileW(to_wide_path(&scratch, path), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    arena_free(&scratch);
    if (file == INVALID_HANDLE_VALUE) return os_fail();
    s64 done = 0;
    while (done < data.count) {
        DWORD chunk = (DWORD)(data.count - done > (1 << 30) ? (1 << 30) : data.count - done);
        DWORD n = 0;
        if (!WriteFile(file, data.data + done, chunk, &n, nullptr)) {
            os_fail();
            CloseHandle(file);
            return false;
        }
        done += n;
    }
    if (!CloseHandle(file)) return os_fail();
    return true;
}

bool os_file_exists(String path) {
    Arena scratch = arena_make(1024);
    bool exists = GetFileAttributesW(to_wide_path(&scratch, path)) != INVALID_FILE_ATTRIBUTES;
    if (!exists) os_fail();
    arena_free(&scratch);
    return exists;
}

// The file is opened for its attributes alone, as os_file_id opens it, so
// a symbolic link is followed, as stat follows it on Linux: a link to a
// file is one, and a dangling link, or one to a directory, is none.
// GetFileAttributesW would describe the link itself. A device opens as a
// character device or a pipe, never a disk file.
bool os_is_file(String path) {
    Arena scratch = arena_make(1024);
    HANDLE file = CreateFileW(to_wide_path(&scratch, path), FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) os_fail();
    arena_free(&scratch);
    if (file == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info;
    bool regular = GetFileType(file) == FILE_TYPE_DISK && GetFileInformationByHandle(file, &info) != 0 &&
                   !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
    CloseHandle(file);
    return regular;
}

// The file is opened for its attributes alone, sharing every access, so a
// file another program holds open (an editor's) can still be identified;
// FILE_FLAG_BACKUP_SEMANTICS lets the open succeed on a directory too, as
// stat does on Linux. The volume's serial number and the file's id on it,
// which the file system keeps for as long as the file exists, are its
// identity. The id is FILE_ID_INFO's 128 bits, not the 64-bit index
// GetFileInformationByHandle gives: ReFS (a Dev Drive's file system) has
// 128-bit ids, and their 64-bit index can be the same for two files. On
// NTFS the 128-bit id is the index, its high half 0. A file system without
// 128-bit ids fails FileIdInfo, and its 64-bit index is the id, with 0
// above it. Every name of the file opens that same file, so gives the same
// id: Windows takes "." and ".." out of a path by its text before opening
// it, names in another case are the same name, and opening follows links.
// Which ids a file system gives is its own affair, though, and some (a
// network share's, a virtual machine's shared folder's) give every file 0:
// such an id would make every file the first one, so it counts as none.
bool os_file_id(String path, u64 id[3]) {
    Arena scratch = arena_make(1024);
    HANDLE file = CreateFileW(to_wide_path(&scratch, path), FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) os_fail();
    arena_free(&scratch);
    if (file == INVALID_HANDLE_VALUE) return false;
    FILE_ID_INFO info;
    bool ok = GetFileInformationByHandleEx(file, FileIdInfo, &info, sizeof info) != 0;
    if (ok) {
        id[0] = info.VolumeSerialNumber;
        memcpy(&id[1], info.FileId.Identifier, sizeof info.FileId.Identifier);
    } else {
        BY_HANDLE_FILE_INFORMATION old;
        ok = GetFileInformationByHandle(file, &old) != 0;
        if (ok) {
            id[0] = old.dwVolumeSerialNumber;
            id[1] = ((u64)old.nFileIndexHigh << 32) | old.nFileIndexLow;
            id[2] = 0;
        }
    }
    if (!ok) os_fail();
    CloseHandle(file);
    if (ok && id[1] == 0 && id[2] == 0) {
        os_last_error = ERROR_NOT_SUPPORTED;
        return false;
    }
    return ok;
}

// LCMapStringEx's upper case in the invariant locale: the same on every
// machine, whatever language its user chose (on a Turkish user's machine
// too, i is taken as I, not as İ as Turkish has it), and one UTF-16 unit
// for each, so the result is as long as the path. Should it fail, the path
// stays as it is: its names in another case would then count as other
// files, which is no worse than not folding.
String os_fold_case(Arena *a, String path) {
    return os_fold_case_as(a, path, true);
}

String os_fold_case_as(Arena *a, String path, bool folds) {
    if (path.count == 0 || !folds) return path;
    Arena scratch = arena_make(1024);
    wchar_t *wide = to_wide(&scratch, path);
    int n = (int)wcslen(wide);
    wchar_t *upper = arena_new_array<wchar_t>(&scratch, n);
    int done = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, wide, n, upper, n, nullptr, nullptr, 0);
    String folded = done > 0 ? from_wide(a, upper, done) : path;
    arena_free(&scratch);
    return folded;
}

bool os_folds_case([[maybe_unused]] String path) {
    return true;
}

bool os_make_directory(String path) {
    Arena scratch = arena_make(1024);
    wchar_t *wpath = to_wide_path(&scratch, path);
    bool ok = CreateDirectoryW(wpath, nullptr) != 0;
    if (!ok && GetLastError() == ERROR_ALREADY_EXISTS) {
        DWORD attributes = GetFileAttributesW(wpath);
        ok = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
        if (!ok) SetLastError(ERROR_DIRECTORY);
    }
    if (!ok) os_fail();
    arena_free(&scratch);
    return ok;
}

// CreateDirectoryW itself refuses a name that's taken
// (ERROR_ALREADY_EXISTS), whatever is there.
bool os_make_new_directory(String path, bool *taken) {
    Arena scratch = arena_make(1024);
    bool ok = CreateDirectoryW(to_wide_path(&scratch, path), nullptr) != 0;
    *taken = !ok && GetLastError() == ERROR_ALREADY_EXISTS;
    if (!ok) os_fail();
    arena_free(&scratch);
    return ok;
}

// The entry is opened for its attributes alone, sharing every access (so a
// file another program holds open is still looked at), with
// FILE_FLAG_OPEN_REPARSE_POINT, so a link is the link itself, not what it
// reaches, and FILE_FLAG_BACKUP_SEMANTICS, so a directory opens too. Its
// reparse tag says what a reparse point is: a name surrogate (a symbolic
// link, a junction) names another file, and is a link; any other tag only
// stores the file differently, and the file is what it is. GetFileType
// tells a device or a pipe from a file on a disk. Should the entry not
// open (a system file locked against even that), its attributes alone say
// what it is, a reparse point taken for a link, the tag unknown.
File_Kind os_file_kind(String path) {
    Arena scratch = arena_make(1024);
    wchar_t *wpath = to_wide_path(&scratch, path);
    HANDLE file = CreateFileW(wpath, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                              nullptr);
    File_Kind kind = FILE_KIND_NONE;
    if (file != INVALID_HANDLE_VALUE) {
        FILE_ATTRIBUTE_TAG_INFO info;
        if (GetFileType(file) != FILE_TYPE_DISK) {
            kind = FILE_KIND_OTHER;
        } else if (!GetFileInformationByHandleEx(file, FileAttributeTagInfo, &info, sizeof info)) {
            os_fail();
        } else if ((info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(info.ReparseTag)) {
            kind = FILE_KIND_LINK;
        } else {
            kind = (info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? FILE_KIND_DIRECTORY : FILE_KIND_FILE;
        }
        CloseHandle(file);
    } else {
        DWORD error = GetLastError();
        DWORD attributes = GetFileAttributesW(wpath);
        if (attributes == INVALID_FILE_ATTRIBUTES) {
            os_last_error = error;
        } else if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
            kind = FILE_KIND_LINK;
        } else {
            kind = (attributes & FILE_ATTRIBUTE_DIRECTORY) ? FILE_KIND_DIRECTORY : FILE_KIND_FILE;
        }
    }
    arena_free(&scratch);
    return kind;
}

// The length of the directory holding `path`'s last name, by the text:
// what's before its last separator, with one separator after it ("x\\y"
// gives "x\", "x\y\" "x\"), and a root's kept whole ("C:\x" gives "C:\",
// "\\server\share\x" "\\server\share\"). The separator keeps the name as
// it is in `path`, where it is followed by one: Windows drops the spaces
// and dots that end a path's last name ("d " would be "d"), not those of a
// name a separator follows, so "d \x" is in "d ", which "d \" names. -1
// when there's no separator in it, so no parent to make.
static s64 parent_length(String path) {
    s64 end = path.count;
    while (end > 0 && is_separator(path.data[end - 1], true)) end--;  // "x\y\" is "x\y"
    while (end > 0 && !is_separator(path.data[end - 1], true)) end--;
    if (end == 0) return -1;
    s64 separator = end;  // just past the last separator
    while (end > 0 && is_separator(path.data[end - 1], true)) end--;
    // A drive's root, "C:\", keeps its separators: "C:" is the drive's
    // current directory, not its root; so does a path at "\".
    if (end == 0 || (end == 2 && path.data[1] == ':')) return separator;
    return end + 1;
}

// CreateDirectoryW fails with ERROR_PATH_NOT_FOUND when a parent is
// missing, and only then are the parents made, from the nearest one
// upwards, so a directory that's there, or one of a drive or a share's
// root that can't be made, is never asked for.
bool os_make_directories(String path) {
    if (os_make_directory(path)) return true;
    if (os_last_error != ERROR_PATH_NOT_FOUND) return false;
    s64 parent = parent_length(path);
    if (parent <= 0 || parent >= path.count) return false;
    if (!os_make_directories(string_slice(path, 0, parent))) return false;
    return os_make_directory(path);
}

// Whether a rename that failed with `error` is tried again: the errors
// another program holding a file in it gives (an antivirus scanning a file
// just written, the search indexer), for up to 2 seconds from `started`
// (GetTickCount64's), as Go's module cache tries (cmd/go/internal/robustio).
// It waits first, *wait milliseconds, twice as long each time, from 1 ms up
// to 128.
static bool held_for_now(DWORD error, ULONGLONG started, DWORD *wait) {
    if (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION) return false;
    if (GetTickCount64() - started >= 2000) return false;
    Sleep(*wait);
    if (*wait < 128) *wait *= 2;
    return true;
}

// MoveFileExW with no flags refuses a `to` that's there, a directory or a
// file, with ERROR_ALREADY_EXISTS. A `to` that's there by the time a
// refusal is looked at, whatever the refusal was, ends the trying with
// that reason, as nothing will change it.
bool os_rename_directory(String from, String to) {
    Arena scratch = arena_make(1024);
    wchar_t *wfrom = to_wide_path(&scratch, from), *wto = to_wide_path(&scratch, to);
    ULONGLONG started = GetTickCount64();
    DWORD wait = 1;
    bool ok = false;
    for (;;) {
        if (MoveFileExW(wfrom, wto, 0)) {
            ok = true;
            break;
        }
        DWORD error = GetLastError();
        if (GetFileAttributesW(wto) != INVALID_FILE_ATTRIBUTES) {
            os_last_error = ERROR_ALREADY_EXISTS;
            break;
        }
        if (!held_for_now(error, started, &wait)) {
            os_last_error = error;
            break;
        }
    }
    arena_free(&scratch);
    return ok;
}

// MOVEFILE_REPLACE_EXISTING replaces `to` in one step, so a reader sees the
// old file or the new one. Nothing here flushes the new file's bytes to the
// disk (MOVEFILE_WRITE_THROUGH waits for that only when the move is done as
// a copy and a delete, to another volume), so a crash right after may
// leave `to` without the new file's bytes.
bool os_replace_file(String from, String to) {
    Arena scratch = arena_make(1024);
    wchar_t *wfrom = to_wide_path(&scratch, from), *wto = to_wide_path(&scratch, to);
    ULONGLONG started = GetTickCount64();
    DWORD wait = 1;
    bool ok = false;
    for (;;) {
        if (MoveFileExW(wfrom, wto, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            ok = true;
            break;
        }
        DWORD error = GetLastError();
        if (!held_for_now(error, started, &wait)) {
            os_last_error = error;
            break;
        }
    }
    arena_free(&scratch);
    return ok;
}

// GetFileAttributesW describes the entry itself, never what a link
// reaches. A directory that is a link, a junction or a symbolic link to a
// directory, is removed with RemoveDirectoryW, which removes the link and
// nothing it reaches; a real directory is emptied first. A directory that
// is a reparse point is a link only as os_file_kind tells one, a name
// surrogate: one that's a reparse point for how it's stored (OneDrive's
// folders) is a real directory, and emptied. One that can't be told is
// taken for a link, never gone into. Anything else, a file or a link to
// one, is removed with DeleteFileW, which refuses a read-only file, so
// that attribute is cleared first.
static bool remove_entry(Arena *a, String path) {
    wchar_t *wpath = to_wide_path(a, path);
    DWORD attributes = GetFileAttributesW(wpath);
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return true;
        return os_fail();
    }
    if (attributes & FILE_ATTRIBUTE_READONLY) {
        DWORD writable = attributes & ~(DWORD)FILE_ATTRIBUTE_READONLY;
        SetFileAttributesW(wpath, writable ? writable : FILE_ATTRIBUTE_NORMAL);
    }
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) return DeleteFileW(wpath) ? true : os_fail();
    if (!(attributes & FILE_ATTRIBUTE_REPARSE_POINT) || os_file_kind(path) == FILE_KIND_DIRECTORY) {
        Array<String> names = {};
        if (!os_list_directory(a, path, &names)) {
            array_free(&names);
            return false;
        }
        bool ok = true;
        for (s64 i = 0; ok && i < names.count; i++) {
            ok = remove_entry(a, string_printf(a, STR_FMT "\\" STR_FMT, STR_ARG(path), STR_ARG(names[i])));
        }
        array_free(&names);
        if (!ok) return false;
    }
    return RemoveDirectoryW(wpath) ? true : os_fail();
}

bool os_remove_tree(String path) {
    Arena scratch = arena_make();
    bool ok = remove_entry(&scratch, path);
    arena_free(&scratch);
    return ok;
}

u64 os_process_id() {
    return GetCurrentProcessId();
}

// A process whose exit code is STILL_ACTIVE (259) is running, or ended
// with that code, which counts as running: a directory left is no harm.
bool os_process_alive(u64 pid) {
    if (pid > 0xffffffff) return false;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!process) return GetLastError() != ERROR_INVALID_PARAMETER;
    DWORD code = 0;
    bool running = !GetExitCodeProcess(process, &code) || code == STILL_ACTIVE;
    CloseHandle(process);
    return running;
}

String os_host_name(Arena *a) {
    DWORD n = 0;
    GetComputerNameExW(ComputerNameDnsHostname, nullptr, &n);
    if (!n) return String{};
    wchar_t *name = arena_new_array<wchar_t>(a, n);
    if (!GetComputerNameExW(ComputerNameDnsHostname, name, &n)) return String{};
    return from_wide(a, name, (int)n);
}

// GetFileAttributesExW gives a link's own times, as it's not followed.
// Both times are in 100-nanosecond ticks since 1601.
bool os_file_age(String path, s64 *seconds) {
    Arena scratch = arena_make(1024);
    WIN32_FILE_ATTRIBUTE_DATA data;
    bool ok = GetFileAttributesExW(to_wide_path(&scratch, path), GetFileExInfoStandard, &data) || os_fail();
    arena_free(&scratch);
    if (!ok) return false;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    s64 modified = (s64)((u64)data.ftLastWriteTime.dwHighDateTime << 32 | data.ftLastWriteTime.dwLowDateTime);
    s64 current = (s64)((u64)now.dwHighDateTime << 32 | now.dwLowDateTime);
    *seconds = (current - modified) / 10000000;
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
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW(to_wide_path(a, string_printf(a, STR_FMT "\\*", STR_ARG(dir))), &found);
    if (search == INVALID_HANDLE_VALUE) return os_fail();
    s64 first = names->count;
    do {
        if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0) continue;
        array_add(names, from_wide(a, found.cFileName));
    } while (FindNextFileW(search, &found));
    bool ok = GetLastError() == ERROR_NO_MORE_FILES;
    if (!ok) os_fail();
    FindClose(search);
    qsort(names->data + first, (size_t)(names->count - first), sizeof(String), compare_strings);
    return ok;
}

String os_executable_directory(Arena *a) {
    // Room for the longest path Windows has, 32767 characters, on the heap:
    // its 64 KB would take a whole small stack, and the loader asks for this
    // on whatever stack it runs on (the modules' places, load.cpp).
    const DWORD capacity = 32768;
    wchar_t *path = (wchar_t *)heap_realloc(nullptr, capacity * sizeof(wchar_t));
    DWORD n = GetModuleFileNameW(nullptr, path, capacity);
    RIG_ASSERT(n > 0 && n < capacity);
    while (n > 0 && path[n - 1] != L'\\' && path[n - 1] != L'/') n--;
    if (n > 0) n--;  // drop the separator
    String directory = from_wide(a, path, (int)n);
    free(path);
    return directory;
}

// GetSystemDirectoryW with no room says how much it needs, its zero
// included; with the room, how many characters it wrote, without it.
String os_system_directory(Arena *a) {
    UINT needed = GetSystemDirectoryW(nullptr, 0);
    if (!needed) return String{};
    wchar_t *path = arena_new_array<wchar_t>(a, needed);
    UINT n = GetSystemDirectoryW(path, needed);
    if (!n || n >= needed) return String{};
    return from_wide(a, path, (int)n);
}

// Appends one argument to a command line so that the C runtime's parser
// gives it back unchanged. Windows passes a program one string; each
// program splits it itself, and these are the rules Microsoft's C runtime
// splits by:
// - an argument with no space, tab, newline or quote, and not empty, goes as
//   it is;
// - otherwise it goes in quotes, where backslashes are literal except right
//   before a quote: there 2n backslashes and a quote become n backslashes
//   and the end of the quotes, 2n+1 backslashes and a quote become n
//   backslashes and a literal quote. So each run of backslashes is doubled
//   when a quote (or the closing quote) follows it, and a quote is escaped.
static void append_quoted(Array<u8> *line, String arg) {
    bool plain = arg.count > 0;
    for (s64 i = 0; i < arg.count && plain; i++) {
        u8 c = arg.data[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '"') plain = false;
    }
    if (plain) {
        for (s64 i = 0; i < arg.count; i++) array_add(line, arg.data[i]);
        return;
    }
    array_add(line, (u8)'"');
    for (s64 i = 0;; i++) {
        s64 backslashes = 0;
        while (i < arg.count && arg.data[i] == '\\') {
            backslashes++;
            i++;
        }
        if (i == arg.count) {
            // Before the closing quote: double them, so none escapes it.
            for (s64 k = 0; k < backslashes * 2; k++) array_add(line, (u8)'\\');
            break;
        }
        if (arg.data[i] == '"') {
            for (s64 k = 0; k < backslashes * 2 + 1; k++) array_add(line, (u8)'\\');
        } else {
            for (s64 k = 0; k < backslashes; k++) array_add(line, (u8)'\\');
        }
        array_add(line, arg.data[i]);
    }
    array_add(line, (u8)'"');
}

struct Pipe_Reader {
    HANDLE pipe;
    Array<u8> buffer;
};

// Reads a pipe to its end. Each pipe gets a thread of its own: reading one
// to its end first would deadlock with a child that fills the other, and the
// calling thread is free to wait for the program with a timeout.
static DWORD WINAPI read_pipe(void *argument) {
    Pipe_Reader *reader = (Pipe_Reader *)argument;
    u8 chunk[65536];
    DWORD n;
    while (ReadFile(reader->pipe, chunk, sizeof chunk, &n, nullptr) && n > 0) {
        for (DWORD i = 0; i < n; i++) array_add(&reader->buffer, chunk[i]);
    }
    return 0;
}

struct Pipe_Writer {
    HANDLE pipe;
    String data;
};

// Writes the program's input into its stdin pipe, then closes the pipe, so
// the program reads the end of its input. A thread of its own, like the
// readers: a program writes while it reads, and the parent writing all of
// a big input before reading anything would wait on a program waiting on
// it. If the program ends before reading it all, WriteFile fails (the
// pipe's other end is gone) and the rest is dropped.
static DWORD WINAPI write_pipe(void *argument) {
    Pipe_Writer *writer = (Pipe_Writer *)argument;
    s64 done = 0;
    while (done < writer->data.count) {
        DWORD chunk = (DWORD)(writer->data.count - done > 65536 ? 65536 : writer->data.count - done);
        DWORD n = 0;
        if (!WriteFile(writer->pipe, writer->data.data + done, chunk, &n, nullptr)) break;
        done += n;
    }
    CloseHandle(writer->pipe);
    return 0;
}

// The milliseconds until `deadline` (on GetTickCount64's clock, which only
// goes forward), for the Wait functions: 0 once it's past, and INFINITE when
// there is no deadline (0).
static DWORD time_left(ULONGLONG deadline) {
    if (!deadline) return INFINITE;
    ULONGLONG now = GetTickCount64();
    return now >= deadline ? 0 : (DWORD)(deadline - now);
}

// The performance counter's ticks as nanoseconds, `frequency` ticks a
// second. ticks * 1000000000 would overflow an s64 after 15 minutes of
// uptime at the usual 10 MHz, so the whole seconds and the ticks left over
// are converted apart; the second product stays below frequency * 10^9,
// which fits for any frequency under 9 GHz.
static s64 ticks_to_nanoseconds(s64 ticks, s64 frequency) {
    return ticks / frequency * 1000000000 + ticks % frequency * 1000000000 / frequency;
}

// QueryPerformanceCounter, not GetTickCount64: its steps are well under a
// microsecond, where GetTickCount64's are 10-16 ms. Its frequency is fixed
// at the system's start, so it is read once.
s64 os_nanoseconds() {
    static s64 frequency = 0;
    if (!frequency) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        frequency = f.QuadPart;
    }
    LARGE_INTEGER ticks;
    QueryPerformanceCounter(&ticks);
    return ticks_to_nanoseconds(ticks.QuadPart, frequency);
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

// One variable of an environment block: its text, NAME=VALUE, and the
// lengths of that and of NAME.
struct Block_Variable {
    const wchar_t *text;
    int length;
    int name_length;
};

// NAME's length in NAME=VALUE: up to the first '=' past the first
// character, as the variables that hold the drives' current directories
// are named =C: and the like.
static int block_name_length(const wchar_t *text, int length) {
    for (int i = 1; i < length; i++) {
        if (text[i] == L'=') return i;
    }
    return length;
}

// Whether two names name the same variable: without regard to case, as
// Windows compares them.
static bool block_names_equal(const wchar_t *x, int x_length, const wchar_t *y, int y_length) {
    return CompareStringOrdinal(x, x_length, y, y_length, TRUE) == CSTR_EQUAL;
}

// qsort's order of a block's variables: by name, without regard to case.
static int compare_block_variables(const void *x, const void *y) {
    const Block_Variable *v = (const Block_Variable *)x;
    const Block_Variable *w = (const Block_Variable *)y;
    return CompareStringOrdinal(v->text, v->name_length, w->text, w->name_length, TRUE) - CSTR_EQUAL;
}

// The environment block of the programs this thread starts, in the arena:
// this process's variables, but those a change names, then each change
// that sets one (the last change to a name alone), sorted, each ended by
// a zero and the block by another. Null when this thread has no changes,
// for CreateProcessW to give the program this process's own.
static wchar_t *child_environment_block(Arena *a) {
    if (!child_change_count) return nullptr;
    Array<Block_Variable> variables = {};
    // The changes' names, in UTF-16.
    wchar_t **names = arena_new_array<wchar_t *>(a, child_change_count);
    int *name_lengths = arena_new_array<int>(a, child_change_count);
    for (s64 i = 0; i < child_change_count; i++) {
        names[i] = to_wide(a, child_changes[i].name);
        name_lengths[i] = (int)wcslen(names[i]);
    }
    wchar_t *process = GetEnvironmentStringsW();
    for (const wchar_t *p = process; p && *p;) {
        int length = (int)wcslen(p);
        int name_length = block_name_length(p, length);
        bool changed = false;
        for (s64 i = 0; i < child_change_count && !changed; i++) {
            changed = block_names_equal(p, name_length, names[i], name_lengths[i]);
        }
        if (!changed) array_add(&variables, Block_Variable{p, length, name_length});
        p += length + 1;
    }
    for (s64 i = 0; i < child_change_count; i++) {
        bool later = false;
        for (s64 j = i + 1; j < child_change_count && !later; j++) {
            later = block_names_equal(names[i], name_lengths[i], names[j], name_lengths[j]);
        }
        if (later || child_changes[i].unset) continue;
        wchar_t *text = to_wide(
            a, string_printf(a, STR_FMT "=" STR_FMT, STR_ARG(child_changes[i].name), STR_ARG(child_changes[i].value)));
        array_add(&variables, Block_Variable{text, (int)wcslen(text), name_lengths[i]});
    }
    qsort(variables.data, (size_t)variables.count, sizeof(Block_Variable), compare_block_variables);
    // Each variable and its zero, then the block's zero (an empty block is
    // two zeros). The arena's memory comes zeroed, so only the texts are
    // copied.
    s64 total = 1;
    for (s64 i = 0; i < variables.count; i++) total += variables[i].length + 1;
    wchar_t *block = arena_new_array<wchar_t>(a, total < 2 ? 2 : total);
    s64 at = 0;
    for (s64 i = 0; i < variables.count; i++) {
        memcpy(block + at, variables[i].text, (size_t)variables[i].length * sizeof(wchar_t));
        at += variables[i].length + 1;
    }
    if (process) FreeEnvironmentStringsW(process);
    array_free(&variables);
    return block;
}

// CreateProcessW, for a child that inherits the `count` handles, no others
// (0: every inheritable one), and is made in `job` when there's one. A child
// that starts suspended and is put in its job then is in none for a moment,
// and when this process is killed in that moment nothing ever ends the
// child, nor lets it run (issue #348). False when it can't be made,
// GetLastError saying why.
static bool create_child(Arena *a, wchar_t *application, wchar_t *command_line, STARTUPINFOW startup, HANDLE *handles,
                         DWORD count, HANDLE job, DWORD flags, wchar_t *environment, wchar_t *directory,
                         PROCESS_INFORMATION *process) {
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
    STARTUPINFOEXW extended = {startup, (LPPROC_THREAD_ATTRIBUTE_LIST)arena_alloc(a, size, 16)};
    extended.StartupInfo.cb = sizeof extended;
    if (!InitializeProcThreadAttributeList(extended.lpAttributeList, 2, 0, &size)) return false;
    bool made = (!count || UpdateProcThreadAttribute(extended.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                                     handles, count * sizeof(HANDLE), nullptr, nullptr)) &&
                (!job || UpdateProcThreadAttribute(extended.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &job,
                                                   sizeof job, nullptr, nullptr)) &&
                CreateProcessW(application, command_line, nullptr, nullptr, TRUE, flags | EXTENDED_STARTUPINFO_PRESENT,
                               environment, directory, &extended.StartupInfo, process);
    DWORD error = made ? 0 : GetLastError();
    DeleteProcThreadAttributeList(extended.lpAttributeList);
    SetLastError(error);
    return made;
}

// os_run_with_input, and with `merge` os_run_merged: the program's stderr
// is then its stdout's pipe too. With `hold_stdin`, os_run_with_stdin_open:
// the input pipe is made, but nothing is written to it, and the parent's
// end closes only once the program has ended.
static bool run_process(Arena *a, Array<String> argv, String directory, s32 seconds, String input, bool merge,
                        bool hold_stdin, Process_Result *result) {
    RIG_ASSERT(argv.count > 0 && seconds >= 0);
    result->timed_out = false;
    Array<u8> line = {};
    for (s64 i = 0; i < argv.count; i++) {
        if (i) array_add(&line, (u8)' ');
        append_quoted(&line, argv[i]);
    }
    wchar_t *command_line = to_wide(a, {line.data, line.count});
    array_free(&line);

    // Pipes for stdout and stderr: the child gets the write ends, the parent
    // keeps the read ends. stdin is NUL, or with input (or held open) a
    // third pipe the other way round: the child gets its read end, and the
    // parent keeps the write end. They're all made not inheritable, and
    // only the child's ends are then made inheritable, so this process's
    // own ends never are, even for a moment. Those are named in the child's
    // handle list (PROC_THREAD_ATTRIBUTE_HANDLE_LIST), and CreateProcessW
    // gives the child those and nothing else: without the list, it would
    // give every inheritable handle of the process, so a child started
    // while another thread's child ran would hold that one's pipes, and
    // that one's output, or its input's end, wouldn't come until this
    // child exited (lsp_run_child's children are started so too). Merged,
    // stdout and stderr are both the stdout pipe's write end, and the
    // stderr pipe's isn't the child's at all: it has no writer once the
    // parent's copy closes (below), and its reader ends at once, with
    // nothing. Should NUL not open, the child starts with no stdin at all.
    HANDLE out_read = nullptr, out_write = nullptr, err_read = nullptr, err_write = nullptr;
    HANDLE child_input = nullptr, in_write = nullptr;
    DWORD error = 0;
    if (!CreatePipe(&out_read, &out_write, nullptr, 0) || !CreatePipe(&err_read, &err_write, nullptr, 0)) {
        error = GetLastError();
    } else if (input.count || hold_stdin) {
        if (!CreatePipe(&child_input, &in_write, nullptr, 0)) error = GetLastError();
    } else {
        child_input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                  nullptr);
        if (child_input == INVALID_HANDLE_VALUE) child_input = nullptr;
    }
    HANDLE inherited[3] = {};
    DWORD inherited_count = 0;
    if (child_input) inherited[inherited_count++] = child_input;
    inherited[inherited_count++] = out_write;
    if (!merge) inherited[inherited_count++] = err_write;
    for (DWORD i = 0; i < inherited_count && !error; i++) {
        if (!SetHandleInformation(inherited[i], HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) error = GetLastError();
    }

    STARTUPINFOW startup = {};
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = child_input;
    startup.hStdOutput = out_write;
    startup.hStdError = merge ? out_write : err_write;
    PROCESS_INFORMATION process = {};
    // A bare name has no application name: Windows takes the program from
    // the command line and searches the PATH for it, adding .exe, as a shell
    // does. That search doesn't treat a forward slash as a path, though, so a
    // path (either slash) is given as the application name, used as it is.
    bool is_path = false;
    for (s64 i = 0; i < argv[0].count; i++) {
        if (argv[0].data[i] == '/' || argv[0].data[i] == '\\') is_path = true;
    }
    wchar_t *application = is_path ? to_wide(a, argv[0]) : nullptr;
    // A relative application name is completed from this process's
    // directory, whatever the child's will be.
    wchar_t *child_directory = directory.count ? to_wide(a, directory) : nullptr;
    // With a timeout the program goes into a job, so TerminateJobObject ends
    // it and whatever it started (a child it gave its stdout to would keep
    // the pipe open). It's made in the job (create_child), so nothing it
    // starts escapes. If it can't be (the job this process is in may refuse
    // one within it), it's made outside, and the timeout still ends the
    // program itself.
    // Only tests give a timeout, and their programs may crash on purpose:
    // the job's JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION ends a process
    // in it that crashes at once, as SEM_NOGPFAULTERRORBOX in its error mode
    // would, not after Windows Error Reporting has had it for seconds,
    // whatever that mode is (GetErrorMode still gives the one it
    // inherited). That mode is this process's, which bin/run-tests sets to
    // SEM_NOGPFAULTERRORBOX; but some calls inside Windows change the
    // process's mode for a moment and put it back, and two threads in such
    // calls at once can each put back the other's moment, leaving it
    // changed for good. Without the limit (a job that refuses it), the
    // program still runs, with the mode it inherits. The job also ends
    // what is in it when its one handle, ours and not inheritable, closes
    // (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE): below, once the program has
    // ended, and when this process ends, however it ends, TerminateProcess
    // included. So a test runner that is killed (bin/unit-tests -j's file
    // processes, bin/run-tests' programs) leaves nothing running on, as a
    // timeout would leave nothing.
    HANDLE job = !error && seconds ? CreateJobObjectW(nullptr, nullptr) : nullptr;
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
        limits.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits);
    }
    // This process's environment, or this thread's changes to it
    // (os_child_environment), in UTF-16.
    wchar_t *environment = error ? nullptr : child_environment_block(a);
    DWORD flags = environment ? CREATE_UNICODE_ENVIRONMENT : 0;
    bool started = !error && create_child(a, application, command_line, startup, inherited, inherited_count, job, flags,
                                          environment, child_directory, &process);
    if (!error && !started) error = GetLastError();
    if (error == ERROR_ACCESS_DENIED && job) {
        CloseHandle(job);
        job = nullptr;
        started = create_child(a, application, command_line, startup, inherited, inherited_count, nullptr, flags,
                               environment, child_directory, &process);
        error = started ? 0 : GetLastError();
    }
    // The parent's copies of the write ends must close, or the read ends
    // never see the end of the stream. Likewise its copy of the stdin
    // pipe's read end: once the program has gone, writing must fail rather
    // than fill a pipe nobody reads. Not started, its own ends close too.
    HANDLE child_ends[3] = {out_write, err_write, child_input};
    for (HANDLE end : child_ends) {
        if (end) CloseHandle(end);
    }
    if (!started) {
        HANDLE own[4] = {out_read, err_read, in_write, job};
        for (HANDLE handle : own) {
            if (handle) CloseHandle(handle);
        }
        os_last_error = error;
        return false;
    }

    // The threads: two readers, and the writer when there's input. The
    // writer closes its pipe itself; a held one is closed below.
    Pipe_Reader out = {out_read, {}}, err = {err_read, {}};
    Pipe_Writer in = {in_write, input};
    bool writing = in_write && !hold_stdin;
    HANDLE threads[3] = {CreateThread(nullptr, 0, read_pipe, &out, 0, nullptr),
                         CreateThread(nullptr, 0, read_pipe, &err, 0, nullptr),
                         writing ? CreateThread(nullptr, 0, write_pipe, &in, 0, nullptr) : nullptr};
    DWORD thread_count = writing ? 3 : 2;
    RIG_ASSERT(threads[0] && threads[1] && (!writing || threads[2]));
    // First the program, then the pipes' ends (a program it started may
    // still hold them), all within the time given.
    ULONGLONG deadline = seconds ? GetTickCount64() + (ULONGLONG)seconds * 1000 : 0;
    bool late = WaitForSingleObject(process.hProcess, time_left(deadline)) == WAIT_TIMEOUT;
    if (!late) late = WaitForMultipleObjects(thread_count, threads, TRUE, time_left(deadline)) == WAIT_TIMEOUT;
    if (late) {
        if (job) TerminateJobObject(job, 1);
        else TerminateProcess(process.hProcess, 1);
        result->timed_out = true;
        WaitForSingleObject(process.hProcess, INFINITE);
        // Killed, the program's pipes end, unless something it started
        // outside the job still holds them (when the program couldn't join
        // it). Then the threads' ReadFile and WriteFile calls are
        // cancelled, which ends them; again every 100 ms, in case a thread
        // was between two calls.
        DWORD wait = 1000;
        while (WaitForMultipleObjects(thread_count, threads, TRUE, wait) == WAIT_TIMEOUT) {
            for (DWORD i = 0; i < thread_count; i++) CancelSynchronousIo(threads[i]);
            wait = 100;
        }
    }
    // The program has ended, or been killed: a held stdin can close.
    if (hold_stdin) CloseHandle(in_write);
    for (DWORD i = 0; i < thread_count; i++) CloseHandle(threads[i]);
    CloseHandle(out_read);
    CloseHandle(err_read);
    if (job) CloseHandle(job);

    DWORD exit_code = 0;
    GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);

    result->exit_code = (s32)exit_code;
    result->out = string_copy(a, {out.buffer.data, out.buffer.count});
    result->err = string_copy(a, {err.buffer.data, err.buffer.count});
    array_free(&out.buffer);
    array_free(&err.buffer);
    return true;
}

// The console control handler while os_run_attached waits. Ctrl+C and
// Ctrl+Break reach every process on the console, the program included, which
// decides what they do to it; this process, if it ended at once (the
// default), would end the program with it (the job's
// JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE), before a handler of the program's
// own could finish. So they're left to the program, and rig ends when it
// does, with its status, as on Linux. Closing the console, logging off and
// shutting down aren't: the default ends this process, and the job the
// program. A handler routine rather than SetConsoleCtrlHandler(nullptr,
// TRUE), which the program would inherit.
static BOOL WINAPI leave_stop_to_program(DWORD event) {
    return event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT;
}

bool os_run_attached(Arena *a, Array<String> argv, s32 *exit_code) {
    RIG_ASSERT(argv.count > 0);
    fflush(stdout);
    fflush(stderr);
    Array<u8> line = {};
    for (s64 i = 0; i < argv.count; i++) {
        if (i) array_add(&line, (u8)' ');
        append_quoted(&line, argv[i]);
    }
    wchar_t *command_line = to_wide(a, {line.data, line.count});
    array_free(&line);
    // The program's standard handles are ours, which CreateProcessW passes
    // on only when they're inheritable.
    STARTUPINFOW startup = {};
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    HANDLE handles[3] = {startup.hStdInput, startup.hStdOutput, startup.hStdError};
    for (HANDLE h : handles) {
        if (h && h != INVALID_HANDLE_VALUE) SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    }
    // A path (either slash) is the application name as it is; a bare name
    // is searched for in the PATH, as run_process has it.
    bool is_path = false;
    for (s64 i = 0; i < argv[0].count; i++) {
        if (argv[0].data[i] == '/' || argv[0].data[i] == '\\') is_path = true;
    }
    wchar_t *application = is_path ? to_wide(a, argv[0]) : nullptr;
    // The program's life is tied to this process's: it goes into a job
    // that ends whatever is in it when its last handle closes
    // (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE), and the only handle, which
    // isn't inheritable, is ours, closed when this process ends however it
    // ends, TerminateProcess included. So a rig test that is stopped (an
    // editor ending its task, a CI's timeout) stops the program too,
    // rather than leaving it to run, a hung test forever, holding the
    // output rig was given. What the program starts is in the job too,
    // unless it breaks away (JOB_OBJECT_LIMIT_BREAKAWAY_OK). The program
    // is made in the job (create_child). This process may be in a job
    // itself (a terminal's, an editor's, the test runner's): a job can be
    // within another, which is what this one then is. If the job can't be
    // made, or the program can't be made in it, the program runs untied.
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits)) {
            CloseHandle(job);
            job = nullptr;
        }
    }
    PROCESS_INFORMATION process = {};
    bool started = create_child(a, application, command_line, startup, nullptr, 0, job, 0, nullptr, nullptr, &process);
    if (!started && GetLastError() == ERROR_ACCESS_DENIED && job) {
        CloseHandle(job);
        job = nullptr;
        started = create_child(a, application, command_line, startup, nullptr, 0, nullptr, 0, nullptr, nullptr, &process);
    }
    if (!started) {
        os_fail();
        if (job) CloseHandle(job);
        return false;
    }
    CloseHandle(process.hThread);
    SetConsoleCtrlHandler(leave_stop_to_program, TRUE);
    WaitForSingleObject(process.hProcess, INFINITE);
    SetConsoleCtrlHandler(leave_stop_to_program, FALSE);
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    // The program has ended; closing the job ends what it started and left
    // running, as stopping rig would have.
    if (job) CloseHandle(job);
    *exit_code = (s32)code;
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

// The C runtime's wide arguments, split from the UTF-16 command line by the
// rules append_quoted writes for, which split every Rig program's arguments
// too (Rig's start-up, runtime/windows.c, spec 10.6), so rig, bin/unit-tests
// and the programs they run split a command line alike. (shell32's
// CommandLineToArgvW reads a "" inside quotes otherwise: "a""b" c is a"b and
// c to the C runtime, and one argument, a"b c, to it.) main's startup made
// only the narrow argv, so the first call makes the wide one with
// _configure_wide_argv(1), unexpanded, as the narrow one was. That sets
// __argc to the wide count, so __argc gets the narrow count back, for C code
// that reads it with __argv. The wide array ends with a null, so it's walked
// to that. Should the C runtime fail to make it (out of memory), the
// arguments are argv as given.
Array<String> os_arguments(Arena *a, int argc, char **argv) {
    Array<String> args = {};
    if (!*__p___wargv()) {
        int narrow_count = *__p___argc();
        _configure_wide_argv(_crt_argv_unexpanded_arguments);
        *__p___argc() = narrow_count;
    }
    wchar_t **wide = *__p___wargv();
    if (!wide) {
        for (int i = 0; i < argc; i++) array_add(&args, str(argv[i]));
        return args;
    }
    for (int i = 0; wide[i]; i++) array_add(&args, from_wide(a, wide[i]));
    return args;
}

String os_current_directory(Arena *a) {
    DWORD n = GetCurrentDirectoryW(0, nullptr);
    wchar_t *path = (wchar_t *)arena_alloc(a, (u64)n * sizeof(wchar_t), 2);
    n = GetCurrentDirectoryW(n, path);
    while (n > 3 && (path[n - 1] == L'\\' || path[n - 1] == L'/')) n--;  // keep C:\ whole
    return from_wide(a, path, (int)n);
}

// Asked twice: first for the room the value needs, its zero included,
// which is 0 only when the variable isn't set (one set to "" needs 1);
// then for the value, which an empty one gives as 0 characters too, so the
// last error, cleared first, tells it from one unset meanwhile. A value
// that grows between the two (another thread setting it) is asked for
// again.
bool os_environment(Arena *a, String name, String *value) {
    wchar_t *wname = to_wide(a, name);
    DWORD room = GetEnvironmentVariableW(wname, nullptr, 0);
    for (;;) {
        if (room == 0) return os_fail();
        wchar_t *buffer = arena_new_array<wchar_t>(a, room);
        SetLastError(ERROR_SUCCESS);
        DWORD n = GetEnvironmentVariableW(wname, buffer, room);
        if (n == 0 && GetLastError() == ERROR_ENVVAR_NOT_FOUND) return os_fail();
        if (n < room) {
            *value = from_wide(a, buffer, (int)n);
            return true;
        }
        room = n;
    }
}

// Opened for nothing but its name, following links, as os_file_id opens a
// file. The name comes in the \\?\ form, \\?\C:\x or \\?\UNC\server\share,
// which is given back as C:\x or \\server\share.
String os_real_path(Arena *a, String path) {
    HANDLE file = CreateFileW(to_wide_path(a, path), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) return path;
    DWORD room = GetFinalPathNameByHandleW(file, nullptr, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    wchar_t *name = room ? arena_new_array<wchar_t>(a, room) : nullptr;
    DWORD n = name ? GetFinalPathNameByHandleW(file, name, room, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS) : 0;
    CloseHandle(file);
    if (!n || n >= room) return path;
    String real = from_wide(a, name, (int)n);
    if (real.count >= 8 && memcmp(real.data, "\\\\?\\UNC\\", 8) == 0) {
        return string_printf(a, "\\\\" STR_FMT, STR_ARG(string_slice(real, 8, real.count - 8)));
    }
    if (real.count >= 4 && memcmp(real.data, "\\\\?\\", 4) == 0) return string_slice(real, 4, real.count - 4);
    return real;
}

// GetFullPathNameW fails only for a path too long for it (32,767
// characters), or an empty one, which --link's caller never gives; the path
// as given is then the best there is.
String os_absolute_path(Arena *a, String path) {
    wchar_t *wpath = to_wide(a, path);
    DWORD n = GetFullPathNameW(wpath, 0, nullptr, nullptr);
    wchar_t *full = n ? arena_new_array<wchar_t>(a, n) : nullptr;
    DWORD written = full ? GetFullPathNameW(wpath, n, full, nullptr) : 0;
    if (!written || written >= n) return path;
    return from_wide(a, full, (int)written);
}

String os_error_message(Arena *a) {
    wchar_t *message = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                 FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, os_last_error, 0, (wchar_t *)&message, 0, nullptr);
    if (!n) return string_printf(a, "error %lu", (unsigned long)os_last_error);
    // System messages end with ".\r\n"; Rig's own sentences don't.
    while (n > 0 && (message[n - 1] == L'\r' || message[n - 1] == L'\n' || message[n - 1] == L'.')) n--;
    String s = from_wide(a, message, (int)n);
    LocalFree(message);
    return s;
}

struct Thread_Start {
    void (*fn)(void *data);
    void *data;
};

// Whether os_leave_c_call has gone back once, from any thread's C, and the
// thread it did so on, written first.
static bool os_c_was_left;
static DWORD os_c_left_by;

static void os_flush_both_runtimes();
static void os_add_exit_handler_again();

// Once C was left, this thread flushes the streams itself, as its last act:
// the C may have been left inside a stream's function, and only the thread
// that took a stream's lock can still use it. Any other, the main thread
// flushing them among them, would wait for ever.
static DWORD WINAPI thread_start(LPVOID start) {
    Thread_Start *s = (Thread_Start *)start;
    s->fn(s->data);
    if (__atomic_load_n(&os_c_was_left, __ATOMIC_SEQ_CST)) os_flush_both_runtimes();
    return 0;
}

bool os_run_on_stack(u64 stack_size, void (*fn)(void *data), void *data) {
    Thread_Start start = {fn, data};
    // The size reserves the stack's addresses; pages are committed only as
    // the stack grows into them, so a large one costs nothing until used.
    HANDLE thread = CreateThread(nullptr, (SIZE_T)stack_size, thread_start, &start,
                                 STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!thread) return os_fail();
    WaitForSingleObject(thread, INFINITE);
    CloseHandle(thread);
    return true;
}

u64 os_stack_size() {
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    return (u64)(high - low);
}

// The main thread's id: static objects are made on the main thread, before
// main() runs.
static const DWORD main_thread_id = GetCurrentThreadId();

bool os_on_main_thread() {
    return GetCurrentThreadId() == main_thread_id;
}

// Compile-time execution.

void os_note_signals() {}
void os_put_back_signals() {}

// Whether ExitProcess has stopped the other threads and is telling the DLLs.
static bool os_process_ending() {
    BOOLEAN(NTAPI *ending)() =
        (BOOLEAN(NTAPI *)())GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlDllShutdownInProgress");
    return ending && ending();
}

// longjmp unwinds the frames it leaves only when the buffer names the frame
// that set it; without one it puts the registers back and goes there. The
// stack the system believes the thread is on stays the same, so a fiber's
// can't be left: back on the thread's own, the stack couldn't grow.
void os_leave_c_call(jmp_buf at) {
    if (os_process_ending()) return;
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    ULONG_PTR back = ((_JUMP_BUFFER *)at)->Rsp;
    if (back < low || back >= high) return;
    os_add_exit_handler_again();
    os_c_left_by = GetCurrentThreadId();
    __atomic_store_n(&os_c_was_left, true, __ATOMIC_SEQ_CST);
    ((_JUMP_BUFFER *)at)->Frame = 0;
    longjmp(at, 1);
}

// TerminateProcess, as the C runtime's _Exit takes the lock exit holds.
void os_end_if_c_was_left(int status) {
    if (__atomic_load_n(&os_c_was_left, __ATOMIC_SEQ_CST)) TerminateProcess(GetCurrentProcess(), (UINT)status);
}

// The message goes straight to the system, and the process is terminated
// rather than exited: it may be ending already, its other threads stopped
// whatever they held, and C's streams can't be used then. Nor can they
// once C was left, when a stream's lock may be held for good (thread_start)
// and there is no asking whether it is: what the code printed since the
// last call of C outside the image, which flushed the compiler's stdout
// (os_before_c_call), is lost then, and what a library wrote through
// ucrtbase.dll in a call still running. What is still in the buffer of a
// file the code or a library opened is lost either way.
//
// Several threads may come here at once, those a C library shares its work
// among, say: the first past the flushes writes the message, and the others
// wait for it to end the process. The first past the flushes, not the first
// to come, as one that waits may hold a stream's lock, which the flushes
// would wait for in turn. Once the process is ending there is no other
// thread to wait for, and one that was first may have been stopped before
// it wrote, so the message is written whether or not there was one.
//
// No call of C has returned here: os_after_c_call is called for what it
// flushes, ucrtbase.dll's stdout and stderr, which a library writes through.
void os_end_with(const char *message) {
    bool ending = os_process_ending();
    if (!ending && !__atomic_load_n(&os_c_was_left, __ATOMIC_SEQ_CST)) {
        fflush(stdout);
        os_after_c_call();
    }
    static bool begun;
    if (__atomic_exchange_n(&begun, true, __ATOMIC_SEQ_CST) && !ending) Sleep(INFINITE);
    DWORD written;
    WriteFile(GetStdHandle(STD_ERROR_HANDLE), message, (DWORD)strlen(message), &written, nullptr);
    TerminateProcess(GetCurrentProcess(), 1);
    __assume(false);
}

// The top-level exception filter os_flush_streams_on_crash replaced, null
// if there was none.
static LPTOP_LEVEL_EXCEPTION_FILTER os_previous_crash_filter;

// Flushes C's streams for the three hooks below. Once C was left, a stream's
// lock may be held for good by the thread that left it (thread_start). That
// thread can still flush them; any other, a thread C made, would wait for
// ever, so there nothing is flushed, as in os_end_with.
static void os_flush_for_crash() {
    if (__atomic_load_n(&os_c_was_left, __ATOMIC_SEQ_CST) && GetCurrentThreadId() != os_c_left_by) return;
    fflush(nullptr);
}

// Windows calls the top-level filter for an exception nothing handled, a
// fault in any thread (the compiler's work runs on os_run_on_stack's, which
// the C runtime's own handler around main doesn't cover), before it ends
// the process. Flushed, the exception goes on as it would have: to the
// filter this one replaced, or, with EXCEPTION_CONTINUE_SEARCH, to
// Windows, which ends the process with the exception's code as its status.
static LONG WINAPI os_flush_on_exception(EXCEPTION_POINTERS *exception) {
    os_flush_for_crash();
    if (os_previous_crash_filter) return os_previous_crash_filter(exception);
    return EXCEPTION_CONTINUE_SEARCH;
}

// The C runtime's abort raises SIGABRT, which raises no exception, and
// once this returns ends the process as it would with no handler, by a
// fail-fast (0xC0000409). C that the compiler runs calls this runtime's
// abort, the compiler's own, as interp_c_functions.cpp's table holds
// C17's <stdlib.h>. Nothing else raises SIGABRT in it: raise, <signal.h>'s,
// isn't in that table, so C calls ucrtbase.dll's (os_find_c_function),
// which keeps signal handlers of its own, and this one never sees that
// signal.
static void os_flush_on_abort(int) {
    os_flush_for_crash();
}

// A C runtime function given an invalid argument, fclose(null) or
// printf(null), calls the invalid-parameter handler. The default one ends
// the process with a fail-fast, which raises no exception and no SIGABRT,
// so neither of the others would see it. This one flushes and then fails
// fast as the default does, with the same status (0xC0000409). It must not
// return: the function that called it would go on, returning EINVAL.
static void os_flush_on_invalid_parameter(const wchar_t *, const wchar_t *, const wchar_t *, unsigned, uintptr_t) {
    os_flush_for_crash();
    __fastfail(FAST_FAIL_INVALID_ARG);
}

static bool os_install_crash_flush() {
    os_previous_crash_filter = SetUnhandledExceptionFilter(os_flush_on_exception);
    signal(SIGABRT, os_flush_on_abort);
    _set_invalid_parameter_handler(os_flush_on_invalid_parameter);
    return true;
}

// A static's initializer runs once, the first time, even when threads call
// at the same time: installing twice would make the filter its own
// previous one, which would call itself until the stack ran out.
void os_flush_streams_on_crash() {
    static bool installed = os_install_crash_flush();
    (void)installed;
}

// kernel32.dll is in every process. ucrtbase.dll isn't the compiler's (its
// C runtime is linked in statically), though the system DLLs it uses
// usually load it; LoadLibraryW makes sure, once, and the handle is kept
// for the process's life. A function ucrtbase.dll has shares no state with
// the compiler's own C runtime: its errno, its heap and its FILEs are
// another runtime's (interp_c_functions.cpp says why that matters).
void *os_find_c_function(String name) {
    static HMODULE ucrtbase = LoadLibraryW(L"ucrtbase.dll");
    Arena scratch = arena_make(1024);
    const char *c_name = string_cstr(&scratch, name);
    void *f = (void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), c_name);
    if (!f && ucrtbase) f = (void *)GetProcAddress(ucrtbase, c_name);
    arena_free(&scratch);
    return f;
}

// The start of the executable image the compiler runs from, rig.exe's or
// bin/unit-tests'; the linker defines it. Its PE header says how far the
// image goes, every section of it, the compiler's own copies of C's
// functions (interp_c_functions.cpp) among them.
extern "C" IMAGE_DOS_HEADER __ImageBase;

// What os_after_c_call flushes ucrtbase.dll's streams with: its fflush,
// its stdout and stderr (__acrt_iob_func(1) and (2), which stay the same
// FILEs for the process's life) and its _errno, which gives the calling
// thread's errno, so it's called each time. All null when ucrtbase.dll, or
// any of the four, can't be found. With them its _crt_atexit, which
// os_exit_through_ucrtbase is added to its exit table with, null when only
// it can't be found.
struct Os_Ucrt_Streams {
    int (*flush)(FILE *stream);
    FILE *out;
    FILE *err;
    int *(*error_number)();
    int (*at_exit)(void (*handler)());
};

static const Os_Ucrt_Streams &os_ucrt_streams();

// Whether this thread has begun os_exit_through_ucrtbase and not left it.
static thread_local bool os_in_exit_through_ucrtbase;

// The handler os_find_ucrt_streams adds to ucrtbase.dll's own exit table
// (its _crt_atexit's), which only ucrtbase.dll's exit runs: a library's C
// ending the process. The compiler's exit is its static C runtime's, whose
// table holds the compiler's exit work, diag_print_at_exit's handler
// among it, and ucrtbase.dll's exit never runs that table: a library's
// exit would end the compiler without the diagnostics found so far (spec
// 7.8). So this flushes the compiler's stdout and stderr, then
// ucrtbase.dll's, so that what the code printed and then what the library
// wrote before its exit come out before what the compiler prints now, then
// does what the compiler's own exit does before it ends the process:
// _cexit runs the compiler's table, then flushes and closes its streams,
// and returns. ucrtbase.dll's exit then ends the process with the
// library's status. When the library was called directly, the compiler's
// streams are empty already (os_before_c_call flushed them, and C can't
// call Rig code); when the compiler's own qsort or bsearch called it, they
// hold what the code printed before that call. Nothing runs twice: the
// compiler's exit, its return from main and ExitProcess never run
// ucrtbase.dll's table, and _cexit empties the compiler's table as it runs
// it.
static void os_exit_through_ucrtbase() {
    os_in_exit_through_ucrtbase = true;
    fflush(stdout);
    fflush(stderr);
    const Os_Ucrt_Streams &ucrt = os_ucrt_streams();
    ucrt.flush(ucrt.out);
    ucrt.flush(ucrt.err);
    _cexit();
}

// For os_leave_c_call: ucrtbase.dll takes a handler out of its exit table
// before it calls it, so when C is left inside os_exit_through_ucrtbase, in
// an exit handler of the run's that _cexit called, it's added again, for a
// later exit of a library's to do the compiler's exit work.
static void os_add_exit_handler_again() {
    if (!os_in_exit_through_ucrtbase) return;
    os_in_exit_through_ucrtbase = false;
    os_ucrt_streams().at_exit(os_exit_through_ucrtbase);
}

// LoadLibraryW as os_find_c_function does it: ucrtbase.dll is usually
// loaded already, and stays loaded. os_exit_through_ucrtbase is added to
// its exit table here, when the four are found, which it needs, and its
// _crt_atexit is too.
static Os_Ucrt_Streams os_find_ucrt_streams() {
    Os_Ucrt_Streams streams = {};
    HMODULE ucrtbase = LoadLibraryW(L"ucrtbase.dll");
    if (!ucrtbase) return streams;
    int (*flush)(FILE *) = (int (*)(FILE *))GetProcAddress(ucrtbase, "fflush");
    FILE *(*iob)(unsigned) = (FILE * (*)(unsigned))GetProcAddress(ucrtbase, "__acrt_iob_func");
    int *(*error_number)() = (int *(*)())GetProcAddress(ucrtbase, "_errno");
    if (!flush || !iob || !error_number) return streams;
    streams.flush = flush;
    streams.out = iob(1);
    streams.err = iob(2);
    streams.error_number = error_number;
    streams.at_exit = (int (*)(void (*)()))GetProcAddress(ucrtbase, "_crt_atexit");
    if (streams.at_exit) streams.at_exit(os_exit_through_ucrtbase);
    return streams;
}

// ucrtbase.dll's streams, looked up the first time: by os_load_library,
// before it loads a library, or by os_before_c_call's first call of C
// outside the image, whichever comes first. So ucrtbase.dll's exit table
// has os_exit_through_ucrtbase before any library's code runs, whether
// the code calls the library's C directly or gives it to the compiler's
// own qsort or bsearch, which call it with no call outside the image.
static const Os_Ucrt_Streams &os_ucrt_streams() {
    static Os_Ucrt_Streams streams = os_find_ucrt_streams();
    return streams;
}

// The image's bounds are read once, the first time: a call outside them is
// a library's, a C runtime's other than the compiler's, or the system's.
// The last error is taken before ucrtbase.dll's functions are looked up
// (os_ucrt_streams), which may set it. errno is a call, _errno, that finds
// the thread's own; its address is taken once for the read and the write,
// which halves what keeping it costs a call.
bool os_before_c_call(const void *f) {
    static const u8 *image_end =
        (const u8 *)&__ImageBase +
        ((const IMAGE_NT_HEADERS *)((const u8 *)&__ImageBase + __ImageBase.e_lfanew))->OptionalHeader.SizeOfImage;
    const u8 *at = (const u8 *)f;
    if (at >= (const u8 *)&__ImageBase && at < image_end) return false;
    DWORD last_error = GetLastError();
    int *error_number = &errno;
    int saved = *error_number;
    os_ucrt_streams();
    fflush(stdout);
    fflush(stderr);
    *error_number = saved;
    SetLastError(last_error);
    return true;
}

// ucrtbase.dll's errno is kept as the compiler's is in os_before_c_call,
// through one call of its _errno.
void os_after_c_call() {
    DWORD last_error = GetLastError();
    const Os_Ucrt_Streams &ucrt = os_ucrt_streams();
    if (ucrt.flush) {
        int *error_number = ucrt.error_number();
        int saved = *error_number;
        ucrt.flush(ucrt.out);
        ucrt.flush(ucrt.err);
        *error_number = saved;
    }
    SetLastError(last_error);
}

// Every stream, not only stdout and stderr, as exit would: ucrtbase.dll
// flushes its own as the process exits, but isn't told when it's terminated
// (os_end_if_c_was_left), and a library may have left a file open.
static void os_flush_both_runtimes() {
    fflush(nullptr);
    const Os_Ucrt_Streams &ucrt = os_ucrt_streams();
    if (ucrt.flush) ucrt.flush(nullptr);
}

// Whether the compiler's global locale may be other than "C": set by a
// run's first change of it (os_c_locale_will_change), cleared by
// os_c_locale_reset. Nothing else changes it: the compiler never calls
// setlocale but here, and a run's other ways to change a locale reach
// only ucrtbase.dll's (_wsetlocale, a library's own setlocale), which
// the compiler's thread switches don't touch. While it's clear, the
// global locale and the thread's own are both "C", so the switches around
// a run would change nothing a run can see, and are skipped: each run then
// costs nothing, where the switches cost about 0.5 us (os.h).
static bool os_c_locale_changed;

// _DISABLE_PER_THREAD_LOCALE makes the thread follow the global locale
// again, which the thread's C functions read from then on, and which
// setlocale on the thread then changes.
void os_c_locale_for_run() {
    if (os_c_locale_changed) _configthreadlocale(_DISABLE_PER_THREAD_LOCALE);
}

// _ENABLE_PER_THREAD_LOCALE turns the thread's own locale back on, from
// then on apart from the global one. It holds whatever the thread last
// read: the run's global locale, or its earlier "C" if the run called
// nothing that reads the locale, as UCRT catches a thread up with the
// global locale only when a C function reads it. setlocale, on the thread
// now, makes it "C" either way. Skipped while the global locale is "C":
// the thread has no locale of its own then, and follows the global "C".
void os_c_locale_for_compiler() {
    if (!os_c_locale_changed) return;
    _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
    setlocale(LC_ALL, "C");
}

// The run's first change: os_c_locale_for_run left the thread in its own
// "C", so it is made to follow the global locale now, still "C", for the
// change to reach the global one, as the switch would have done.
void os_c_locale_will_change() {
    if (os_c_locale_changed) return;
    os_c_locale_changed = true;
    _configthreadlocale(_DISABLE_PER_THREAD_LOCALE);
}

// The global locale is reached by turning the thread's own off for a
// moment, only when a run changed it. ucrtbase.dll's is reset whatever
// the flag says, as a run can change it alone; its setlocale is looked up
// once (os_find_c_function), and skipped when it can't be found; its
// locale there is the global one, as nothing but a run's own call of
// ucrtbase.dll's _configthreadlocale gives the thread one of its own
// there. A query comes before each change, so an interpreter whose runs
// left the locale "C", as most do, changes nothing.
void os_c_locale_reset() {
    static char *(*ucrt_setlocale)(int, const char *) =
        (char *(*)(int, const char *))os_find_c_function(str("setlocale"));
    if (os_c_locale_changed) {
        _configthreadlocale(_DISABLE_PER_THREAD_LOCALE);
        const char *now = setlocale(LC_ALL, nullptr);
        if (!now || strcmp(now, "C") != 0) setlocale(LC_ALL, "C");
        _configthreadlocale(_ENABLE_PER_THREAD_LOCALE);
        os_c_locale_changed = false;
    }
    if (ucrt_setlocale) {
        const char *now = ucrt_setlocale(LC_ALL, nullptr);
        if (!now || strcmp(now, "C") != 0) ucrt_setlocale(LC_ALL, "C");
    }
}

// LoadLibraryW of a relative path with a directory in it searches the
// standard places for it too, and wants backslashes; GetFullPathNameW makes
// it the one file the caller means, from the current directory, with every
// '/' a '\'. LOAD_WITH_ALTERED_SEARCH_PATH, which takes only an absolute
// path, then looks for the libraries it imports in its own directory first,
// as Windows does for a program's. A name with no directory in it (no
// slash, and no drive's ':') is the system's to search for, as LoadLibraryW
// searches. ucrtbase.dll's streams are looked up first, once
// (os_ucrt_streams), which adds os_exit_through_ucrtbase to its exit table
// before the library's code can run; nothing when ucrtbase.dll can't be
// found. That is before the load, whose last error a failure reports.
bool os_load_library(Arena *a, String path, void **library, String *error) {
    os_ucrt_streams();
    bool has_directory = false;
    for (s64 i = 0; i < path.count; i++) {
        if (path.data[i] == '/' || path.data[i] == '\\' || path.data[i] == ':') has_directory = true;
    }
    wchar_t *wpath = to_wide(a, path);
    HMODULE handle = nullptr;
    if (has_directory) {
        DWORD n = GetFullPathNameW(wpath, 0, nullptr, nullptr);
        wchar_t *full = n ? arena_new_array<wchar_t>(a, n) : nullptr;
        if (full && GetFullPathNameW(wpath, n, full, nullptr)) {
            handle = LoadLibraryExW(full, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        }
    } else {
        handle = LoadLibraryW(wpath);
    }
    *library = handle;
    if (!handle) {
        os_fail();
        *error = os_error_message(a);
        // A system message with an insert, as ERROR_BAD_EXE_FORMAT's "%1 is
        // not a valid Win32 application", has it as written
        // (FORMAT_MESSAGE_IGNORE_INSERTS, os_error_message): the %1 is the
        // file, so it's put there.
        for (s64 i = 0; i + 1 < error->count; i++) {
            if (error->data[i] != '%' || error->data[i + 1] != '1') continue;
            *error = string_printf(a, STR_FMT STR_FMT STR_FMT, STR_ARG(string_slice(*error, 0, i)), STR_ARG(path),
                                   STR_ARG(string_slice(*error, i + 2, error->count - i - 2)));
            break;
        }
        return false;
    }
    return true;
}

void *os_library_function(void *library, String name) {
    Arena scratch = arena_make(1024);
    void *f = (void *)GetProcAddress((HMODULE)library, string_cstr(&scratch, name));
    arena_free(&scratch);
    return f;
}
