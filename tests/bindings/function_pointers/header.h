// Function pointers (spec 10.10): #c_call procedure types, with their
// parameters' names when C gives each one and without when it doesn't, a
// function type's typedef, pointers to them (a typedef of one is #type),
// arrays of them, one returned;
// and the ones skipped: a va_list's, a variadic one's, and what uses them.
#include <stdarg.h>

typedef int (*Cmp)(const void *a, const void *b);
typedef void (*Bare)(int, const char *);
typedef void (*Nothing)(void);
typedef void (*Log)(int level, const char *format, va_list args);
typedef int (*Printer)(const char *format, ...);
typedef int Fn(int x);
typedef void (**PP)(int);

void sort(void *items, int count, int size, Cmp cmp);
void set_log(Log log);
void set_printer(Printer printer);
void set_callback(void (*callback)(int code, const char *message));
int apply(Fn *fn, int x);
int (*pick(int which))(int);

typedef struct Ops {
    int (*add)(int a, int b);
    void (*hooks[2])(void);
    int (**indirect)(int);
    Bare bare;
} Ops;
