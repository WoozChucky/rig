// thing.h: the C header of module thing's library (tests/libraries/
// bindings_program), whose Rig declarations, thing.rig, rig bindings writes
// (spec 10.10), with thing.options. It declares one of each thing a program
// calling through bindings can feel: structs by value both ways, a struct
// constant from a CLITERAL-style macro, an enum whose members C takes as
// ints, a callback, a variadic function, an opaque handle, an anonymous
// union and bit-fields that C fills, a function named as a Rig keyword, a
// renamed and a skipped function, and a string and a float macro.
//
// THING_API is empty here, as raylib's RLAPI is, and so rig bindings skips
// it; thing.c defines it as RIG_TEST_EXPORT before including this file,
// which exports the functions from the Windows DLL.
#ifndef THING_H
#define THING_H

#ifndef THING_API
#define THING_API
#endif

#define THING_NAME "thing"
#define THING_SCALE 2.5f

#define CLITERAL(type) (type)
#define RED CLITERAL(Color){ 230, 41, 55, 255 }

typedef struct Vector2 {
    float x, y;
} Vector2;

typedef struct Color {
    unsigned char r, g, b, a;
} Color;

typedef enum {
    KEY_NULL = 0,
    KEY_A = 65,
    KEY_B = 66
} KeyboardKey;

// What thing_fill writes: kind 1 is an int in i, kind 2 a float in f.
typedef struct Thing_Value {
    int kind;
    union {
        int i;
        float f;
    };
} Thing_Value;

// x and y around two bit-fields, which Rig keeps as their bytes.
typedef struct Thing_Bits {
    int x;
    unsigned a : 3;
    unsigned b : 5;
    int y;
} Thing_Bits;

typedef struct Thing_Handle Thing_Handle;

typedef int (*Thing_Callback)(int value, void *user);

THING_API Vector2 thing_add(Vector2 a, Vector2 b);
THING_API int thing_sum_color(Color color);
THING_API int thing_key(int key);
THING_API int thing_key_typed(int key);
THING_API int thing_call(Thing_Callback callback, int value, void *user);
THING_API int thing_sum(int count, ...);
THING_API Thing_Handle *thing_open(int id);
THING_API int thing_id(Thing_Handle *handle);
THING_API void thing_close(Thing_Handle *handle);
THING_API void thing_fill(Thing_Value *value, int kind);
THING_API void thing_fill_bits(Thing_Bits *bits);
THING_API int context(int x);
THING_API int thing_old_name(int x);
THING_API int thing_skipped(int x);

#endif
