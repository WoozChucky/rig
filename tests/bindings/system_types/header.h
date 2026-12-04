// A system header's types (spec 10.10): bound only as the header needs
// them, FILE as struct {}, since it's only pointed at, size_t as the
// number it is, div_t whole, since it's returned by value; after the
// header's own declarations.
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

void write_to(FILE *file, const char *text, size_t length);
FILE *open_file(const char *path);
div_t my_div(int a, int b);
