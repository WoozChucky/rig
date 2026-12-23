// A struct whose only bit-fields are unnamed, of more than 16 bytes (spec
// 10.10): System V's C passes it in memory, as Rig does, so on Linux it is
// bound, where one of up to 16 bytes, which it passes as nothing, is
// skipped. On macOS arm64's C passes both as nothing, so both are skipped.
// On Windows both are bound. Their bytes are [16]u8 and [17]u8 on
// Linux and macOS, whose C aligns them to 1, and [2]u64 and [3]u64 on Windows, whose
// C aligns them to 8 and puts B17's char in a unit of its own at byte 16.
struct B16 { long long : 64; long long : 64; };
struct B17 { long long : 64; long long : 64; unsigned char : 8; };
int p_b16(struct B16 s, int x);
int p_b17(struct B17 s, int x);
