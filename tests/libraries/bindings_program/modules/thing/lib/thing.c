// thing.c: the C of module thing's library, lib/thing (tests/libraries/
// bindings_program), built by the runner both ways, into a static library
// and into a dynamic one, and called through the bindings rig bindings
// writes from ../thing.h.
//
// The runner compiles it -ffreestanding, with nothing but clang: stdarg.h
// is clang's own. RIG_TEST_EXPORT is __declspec(dllexport) for the Windows
// DLL and empty otherwise; THING_API, which the header's declarations
// start with, is it here.
#include <stdarg.h>

#define THING_API RIG_TEST_EXPORT
#include "../thing.h"

// The handles thing_open gives out: C's own, which Rig only points at.
struct Thing_Handle {
    int id;
    int open;
};

static Thing_Handle handles[4];

THING_API Vector2 thing_add(Vector2 a, Vector2 b) {
    Vector2 sum = {a.x + b.x, a.y + b.y};
    return sum;
}

THING_API int thing_sum_color(Color color) {
    return color.r + color.g + color.b + color.a;
}

THING_API int thing_key(int key) {
    return key == KEY_A ? 1 : 0;
}

THING_API int thing_key_typed(int key) {
    return key + 1000;
}

THING_API int thing_call(Thing_Callback callback, int value, void *user) {
    return callback(value, user) + 1;
}

THING_API int thing_sum(int count, ...) {
    va_list args;
    va_start(args, count);
    int sum = 0;
    for (int i = 0; i < count; i++) sum += va_arg(args, int);
    va_end(args);
    return sum;
}

THING_API Thing_Handle *thing_open(int id) {
    for (int i = 0; i < 4; i++) {
        if (handles[i].open) continue;
        handles[i].id = id;
        handles[i].open = 1;
        return &handles[i];
    }
    return 0;
}

THING_API int thing_id(Thing_Handle *handle) {
    return handle->open ? handle->id : -1;
}

THING_API void thing_close(Thing_Handle *handle) {
    handle->open = 0;
}

THING_API void thing_fill(Thing_Value *value, int kind) {
    value->kind = kind;
    if (kind == 1) {
        value->i = 42;
    } else {
        value->f = 1.5f;
    }
}

THING_API void thing_fill_bits(Thing_Bits *bits) {
    bits->x = 11;
    bits->a = 5;
    bits->b = 17;
    bits->y = 22;
}

THING_API int context(int x) {
    return x * 3;
}

THING_API int thing_old_name(int x) {
    return x - 1;
}

THING_API int thing_skipped(int x) {
    return x;
}
