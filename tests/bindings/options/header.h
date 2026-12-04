// The options file (spec 10.10, Appendix A.5): what it skips, a function,
// a struct by its tag, and a struct written under its typedef's name by
// that name, and what uses them; the types it gives a named parameter, an
// unnamed one (argN), a result, a struct's field, and a parameter whose C
// type is skipped (a va_list's callback), which its type binds; the names
// it gives a function, which keeps its C name for #foreign, a struct and
// its typedef, which their uses follow, a macro, and an enum's member, in
// the enum and as its constant; and a tag's rename beside a rename of the
// same name without one, each for its own declaration.
#include <stdarg.h>

#define RL_VERSION "6.2"

typedef struct Vector2 {
    float x, y;
} Vector2;

typedef struct Pair_s {
    int a, b;
} Pair_t;

struct Hidden {
    int h;
};

typedef enum { KEY_NULL = 0, KEY_A = 65 } KeyboardKey;

typedef struct Camera {
    Vector2 position;
    int mode;
} Camera;

typedef void (*TraceLogCallback)(int logLevel, const char *text, va_list args);

void TraceLog(int logLevel, const char *text, ...);
void SetTraceLogCallback(TraceLogCallback callback);
int IsKeyDown(int key);
int GetKeyPressed(void);
void SetKeys(int, int);
void CloseWindow(void);
Vector2 GetMousePosition(void);
int UsePair(Pair_t pair);
void UseHidden(struct Hidden *hidden);

struct stat {
    long long st_size;
};

int stat(const char *path, struct stat *buf);
