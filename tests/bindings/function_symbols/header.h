// A function's symbol (spec 10.10): one an asm label names, which symbol
// versioning and compatibility shims use, or #pragma redefine_extname, is
// its #foreign string, so the function C calls is the one Rig calls.
//
// macOS's C puts a '_' before a function's name to make its symbol, as Rig
// does for a #foreign one, but takes a label as the whole symbol. So there
// under's string is "under_v2", and versioned and redefined, whose labels
// have no '_', are skipped. A name that starts with a '_' is the C name
// itself on every system.
int versioned(int x) __asm__("versioned_v2");
#pragma redefine_extname redefined redefined_real
int redefined(int x);
int under(int x) __asm__("_under_v2");
int _lead(int x);
