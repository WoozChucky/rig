// Enums with a value from 0x80000000 up (spec 10.10), which differ between
// the systems: on Linux clang's unsigned int, enum u32 with the value; on
// Windows an int, the value wrapped into its range, enum s32.
enum Big { BIG_A = 0x80000000, BIG_B = 1 };
enum { LONE_BIG = 0xFFFFFFFF };
void set_big(enum Big big);
