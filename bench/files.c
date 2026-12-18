// files, C's side: writes bench/.out/files.data, 256 MiB in 64 KiB chunks,
// chunk k filled with the byte k & 255; reads it back in 64 KiB chunks,
// adding up its bytes by wrapping u64 arithmetic; and deletes it. It prints
// the bytes read and the checksum.
//
// It makes the system calls Basic's files (modules/Basic/file.rig) make on
// each host, with the same flags. On Windows: each open converts the path
// to UTF-16 as to_wide_path does, MultiByteToWideChar asked the size and
// then converting, into a malloc'd copy that is freed once CreateFileW has
// returned; CreateFileW opens with GENERIC_WRITE and CREATE_ALWAYS to
// write, or GENERIC_READ and OPEN_EXISTING to read, sharing read and
// write, no security attributes, FILE_ATTRIBUTE_NORMAL and no template;
// WriteFile and ReadFile have no overlapped; CloseHandle closes; and
// delete_file opens the file for reading and closes it, as file_exists
// does, then converts the path again for DeleteFileW. On Linux: each open
// copies the path to a malloc'd C string, freed after fopen, which opens
// with "wb" or "rb"; opening to read then reads the file's position with
// fgetpos, one byte with fread, checks ferror and sets the position back
// with fsetpos; fwrite and fread move the chunks, fclose closes, and
// delete_file opens to read as above, closes, copies the path again and
// calls remove.
//
// It includes no header: the machine building it may have no C library's
// headers, so it declares what it calls, as the C library has them.

int printf(const char *format, ...);
void *malloc(unsigned long long size);
void free(void *memory);
void *memcpy(void *to, const void *from, unsigned long long count);

#define PATH "bench/.out/files.data"
#define CHUNK 65536
#define CHUNKS 4096

typedef long long s64;
typedef unsigned long long u64;
typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned short u16;

// An open file: the handle alone, as Basic's File holds only it.
typedef struct {
    void *handle;
} file_t;

#ifdef _WIN32

#define GENERIC_READ 2147483648u
#define GENERIC_WRITE 1073741824u
#define FILE_SHARE_READ_WRITE 3u
#define CREATE_ALWAYS 2u
#define OPEN_EXISTING 3u
#define FILE_ATTRIBUTE_NORMAL 128u
#define CP_UTF8 65001u
#define MB_ERR_INVALID_CHARS 8u
// The most bytes one ReadFile or WriteFile is handed: 1 GiB.
#define FILE_PIECE_MAX 1073741824

__declspec(dllimport) void *CreateFileW(const u16 *path, u32 access, u32 share, void *security, u32 disposition, u32 flags, void *template);
__declspec(dllimport) int ReadFile(void *handle, void *buffer, u32 count, u32 *read, void *overlapped);
__declspec(dllimport) int WriteFile(void *handle, const void *data, u32 count, u32 *written, void *overlapped);
__declspec(dllimport) int CloseHandle(void *handle);
__declspec(dllimport) int DeleteFileW(const u16 *path);
__declspec(dllimport) int MultiByteToWideChar(u32 code_page, u32 flags, const char *bytes, int byte_count, u16 *wide, int wide_count);

// path in UTF-16 and a zero unit, from malloc, as to_wide_path makes it.
static u16 *to_wide_path(const char *path, s64 length) {
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, (int)length, 0, 0);
    if (count <= 0) return 0;
    u16 *wide = malloc(((u64)count + 1) * 2);
    if (wide == 0) return 0;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, (int)length, wide, count) != count) {
        free(wide);
        return 0;
    }
    wide[count] = 0;
    return wide;
}

static s64 string_length(const char *s) {
    s64 n = 0;
    while (s[n]) n++;
    return n;
}

static file_t file_open(const char *path, int write) {
    file_t file = {0};
    u16 *wide = to_wide_path(path, string_length(path));
    if (wide == 0) return file;
    u32 access = GENERIC_READ;
    u32 disposition = OPEN_EXISTING;
    if (write) {
        access = GENERIC_WRITE;
        disposition = CREATE_ALWAYS;
    }
    void *handle = CreateFileW(wide, access, FILE_SHARE_READ_WRITE, 0, disposition, FILE_ATTRIBUTE_NORMAL, 0);
    free(wide);
    if ((s64)handle == -1) return file;
    file.handle = handle;
    return file;
}

static void file_close(file_t file) {
    if (file.handle == 0) return;
    CloseHandle(file.handle);
}

static s64 file_read(file_t file, u8 *buffer, s64 count) {
    if (file.handle == 0 || count <= 0) return 0;
    if (count > FILE_PIECE_MAX) count = FILE_PIECE_MAX;
    u32 read = 0;
    if (ReadFile(file.handle, buffer, (u32)count, &read, 0) == 0) return 0;
    return read;
}

static int file_write(file_t file, const u8 *data, s64 count) {
    if (file.handle == 0) return 0;
    if (count <= 0) return 1;
    s64 done = 0;
    while (done < count) {
        s64 piece = count - done;
        if (piece > FILE_PIECE_MAX) piece = FILE_PIECE_MAX;
        u32 written = 0;
        if (WriteFile(file.handle, data + done, (u32)piece, &written, 0) == 0 || written == 0) return 0;
        done += written;
    }
    return 1;
}

static int delete_file(const char *path) {
    file_t file = file_open(path, 0);
    file_close(file);
    if (file.handle == 0) return 0;
    u16 *wide = to_wide_path(path, string_length(path));
    if (wide == 0) return 0;
    int result = DeleteFileW(wide) != 0;
    free(wide);
    return result;
}

#else

typedef struct {
    s64 position;
    u64 reserved;
} fpos;

void *fopen(const char *path, const char *mode);
int fclose(void *file);
unsigned long long fread(void *buffer, unsigned long long size, unsigned long long count, void *file);
unsigned long long fwrite(const void *data, unsigned long long size, unsigned long long count, void *file);
int fgetpos(void *file, fpos *position);
int fsetpos(void *file, const fpos *position);
int ferror(void *file);
int remove(const char *path);

static s64 string_length(const char *s) {
    s64 n = 0;
    while (s[n]) n++;
    return n;
}

// path and a zero byte, from malloc, as to_c_string makes it.
static char *to_c_string(const char *path) {
    s64 length = string_length(path);
    char *c = malloc(length + 1);
    if (c == 0) return 0;
    memcpy(c, path, length);
    c[length] = 0;
    return c;
}

static file_t file_open(const char *path, int write) {
    file_t file = {0};
    char *c_path = to_c_string(path);
    if (c_path == 0) return file;
    void *handle = fopen(c_path, write ? "wb" : "rb");
    free(c_path);
    if (handle == 0) return file;
    if (!write) {
        fpos start;
        if (fgetpos(handle, &start) != 0) {
            fclose(handle);
            return file;
        }
        u8 probe;
        fread(&probe, 1, 1, handle);
        if (ferror(handle) != 0 || fsetpos(handle, &start) != 0) {
            fclose(handle);
            return file;
        }
    }
    file.handle = handle;
    return file;
}

static void file_close(file_t file) {
    if (file.handle == 0) return;
    fclose(file.handle);
}

static s64 file_read(file_t file, u8 *buffer, s64 count) {
    if (file.handle == 0 || count <= 0) return 0;
    return (s64)fread(buffer, 1, (u64)count, file.handle);
}

static int file_write(file_t file, const u8 *data, s64 count) {
    if (file.handle == 0) return 0;
    if (count <= 0) return 1;
    return fwrite(data, 1, (u64)count, file.handle) == (u64)count;
}

static int delete_file(const char *path) {
    file_t file = file_open(path, 0);
    file_close(file);
    if (file.handle == 0) return 0;
    char *c_path = to_c_string(path);
    if (c_path == 0) return 0;
    int result = remove(c_path) == 0;
    free(c_path);
    return result;
}

#endif

int main(void) {
    u8 *buffer = malloc(CHUNK);

    file_t file = file_open(PATH, 1);
    if (file.handle == 0) {
        printf("cannot write %s\n", PATH);
        return 1;
    }
    for (s64 k = 0; k < CHUNKS; k++) {
        for (s64 i = 0; i < CHUNK; i++) buffer[i] = (u8)k;
        if (!file_write(file, buffer, CHUNK)) {
            printf("write failed\n");
            return 1;
        }
    }
    file_close(file);

    file = file_open(PATH, 0);
    if (file.handle == 0) {
        printf("cannot read %s\n", PATH);
        return 1;
    }
    s64 total = 0;
    u64 sum = 0;
    for (;;) {
        s64 n = file_read(file, buffer, CHUNK);
        if (n <= 0) break;
        for (s64 i = 0; i < n; i++) sum += buffer[i];
        total += n;
    }
    file_close(file);

    if (!delete_file(PATH)) {
        printf("delete failed\n");
        return 1;
    }
    printf("%lld\n", total);
    printf("%llu\n", sum);
    return 0;
}
