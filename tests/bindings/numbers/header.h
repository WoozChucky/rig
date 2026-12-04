// Every C number type rig bindings writes (spec 10.10), plain char apart,
// and the system headers' typedefs of numbers, which are the numbers
// themselves. long is 4 bytes on Windows and 8 on Linux, and wchar_t an
// unsigned short and an int, so the bindings differ between the systems.
#include <stddef.h>
#include <stdint.h>

void all_numbers(_Bool b, signed char sc, unsigned char uc, short s, unsigned short us, int i, unsigned u, long l,
                 unsigned long ul, long long ll, unsigned long long ull, float f, double d);
char plain(char c, char *text, const char *constant, signed char *signed_text, unsigned char *bytes);
void *pointers(void *p, void **pp, const void *cp, int *ip, int **ipp, const char **lines);
size_t sizes(size_t n, ptrdiff_t d, intptr_t ip, uintptr_t up);
int32_t fixed(int8_t a, uint8_t b, int16_t c, uint16_t d, int32_t e, uint32_t f, int64_t g, uint64_t h);

typedef long my_long;
my_long longs(my_long x);

struct Holder {
    long l;
    unsigned long ul;
    char name[8];
    wchar_t w;
    volatile int v;
};
