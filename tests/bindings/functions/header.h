// Functions (spec 10.10): variadic ones, unnamed parameters, arrays as
// pointers, no prototype, structs by value, a function returning a
// function pointer, a typedef of void, one of char; and the ones skipped:
// a va_list's, static inline, a variable, long double, another calling
// convention, main and __rig_, and a struct the header doesn't define
// passed by value.
#include <stdarg.h>

int sum(int count, ...);
void vlog(const char *format, va_list args);
static inline int helper(int x) {
    return x;
}
extern int global_count;
void unnamed(int, float);
void takes_array(int a[4], int m[2][3]);
int no_proto();
int no_params(void);
long double ld(void);

typedef struct Point {
    int x, y;
} Point;
Point make_point(int x, int y);
void move_point(Point *point, Point by);
const char *name_of(int id);

#ifdef _WIN32
void __vectorcall fast(int x);
#else
void __attribute__((ms_abi)) fast(int x);
#endif

int main(int argc, char **argv);
void __rig_hidden(void);
int (*get_cb(void))(int);

// A typedef of void is void: a pointer to it *void, a function returning
// it returning nothing.
typedef void GLvoid;
GLvoid *gl_map(const GLvoid *data);
GLvoid gl_flush(int mode);

// A typedef of plain char, through any typedefs, is u8 as a pointer's
// target or an array's element, as char is, so a string literal passes
// for a const GLchar *; anywhere else it's the typedef.
typedef char GLchar;
typedef GLchar GLtext;
void shader(const GLchar *src);
void shaders(int count, const GLchar *const *sources);
typedef struct Label {
    GLtext text[8];
    GLchar first;
} Label;

// A struct the header declares but doesn't define has no size C could
// pass it with by value, as a parameter or a result, itself, through a
// typedef or by a function pointer: those are skipped. Through a pointer
// it's bound, as struct {}.
struct Inc;
typedef struct Inc IncT;
void by_value(struct Inc s);
struct Inc by_result(void);
void by_typedef(IncT t);
void by_callback(void (*cb)(struct Inc));
void by_pointer(struct Inc *p);

// A function's symbol: one an asm label names, which symbol versioning and
// compatibility shims use, or #pragma redefine_extname, is its #foreign
// string, so the function C calls is the one Rig calls; an overloadable
// function, whose symbol clang mangles as C++'s, is skipped.
int versioned(int x) __asm__("versioned_v2");
#pragma redefine_extname redefined redefined_real
int redefined(int x);
int __attribute__((overloadable)) over(int x);
int __attribute__((overloadable)) over(float x);
