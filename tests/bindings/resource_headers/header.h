// clang's own headers, which rig bindings finds beside rig (spec 10.10):
// read with -nostdlibinc, no system header at all, so the bindings are the
// same on both systems. The package scripts bind it too, as a check of the
// archive they make.
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>

bool ok_flag(bool flag);
int ok(bool flag, const char *format, ...);
int vok(const char *format, va_list args);
size_t length(const char *text);
