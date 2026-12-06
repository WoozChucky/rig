// Structs and unions with unnamed bit-fields, passed by value (spec 10.10).
// System V's C passes each eightbyte of one of up to 16 bytes by the class
// of what it holds, unnamed bit-fields ignored, where Rig counts a run's
// bytes as an integer's: FloatU's f goes in a float register in C, in an
// integer one, with the bit-field's bytes, in Rig, so a function passing
// it, as a parameter or its result, inside a function pointer, held by
// another struct or as an array's element, is skipped. So is one passing
// LeadU or DoubleU, whose eightbyte of the unnamed bit-field holds nothing
// to C, or the union FloatOr. Named's eightbyte holds a named bit-field,
// and Split's an int, which C passes as an integer too, and Wide and
// WideLead are over 16 bytes, which both pass in memory: those are bound,
// as is a pointer. B3, unnamed bit-fields alone, is an empty struct to
// System V's C. An enum, a typedef's int or a _Bool shares EnumU's, TdU's
// and BoolU's eightbyte, so C passes it as an integer, and they are bound;
// AnonU's anonymous member holds FloatU's
// float, so it is skipped. A FloatU after a long long's eightbyte, held,
// as an array's element, a union's second element, or in an anonymous
// member, is walked at its own offset, and skipped, and an int or a named
// bit-field held after a double, in HeldInt and HeldNamed, shares the
// run's eightbyte at its own, so those are bound. TailInt's long long :
// 64, kept in [2]u32 as C aligns TailInt to 4, has an eightbyte of its
// own, and GapInt's, after the padding its run keeps, shares none with x,
// so a function passing either, or TailHolder, by value is skipped;
// CharGap's and Small's runs, kept from where their char ends, share c's
// eightbyte, and Big is over 16 bytes: those are bound. FloatThenLong's
// and ShortThenInt's runs are split, one field per C storage unit, which
// together keep the bytes one run would: FloatThenLong's first eightbyte
// holds f and its unnamed bit-field's piece, nothing of an integer's to C,
// so a function passing it is skipped, while ShortThenInt's s shares its
// eightbyte with both pieces, so one passing it is bound. A run of : 0
// bit-fields alone counts by the bytes it keeps: FZ's int : 0 keeps none,
// so f and g alone share the first eightbyte, and take_fz is bound, while
// FZL's long long : 0 moves g to byte 8, its run keeping bytes 4 to 8
// from where f ends, an eightbyte that holds only f to C, and take_fzl is
// skipped. The args make clang read the header for Linux, so the output
// is Linux's on either host.
struct FloatU { float f; int : 32; };
struct LeadU { long long : 64; double d; };
struct DoubleU { double d; long long : 64; };
union FloatOr { float f; int : 32; };
struct FloatHolder { struct FloatU inner; };
struct FloatArr { struct FloatU items[1]; };
struct Named { float f; int : 16; int on : 16; };
struct Split { int x; int : 32; double d; };
struct Wide { double a; double b; int : 32; };
struct WideLead { float f; int : 32; double a; double b; };
struct B3 { int : 3; };
enum E { E_A };
struct EnumU { enum E e; int : 32; };
typedef int myint;
struct TdU { myint t; int : 32; };
struct BoolU { _Bool b; int : 24; float f; };
struct AnonU { struct { float f; }; int : 32; };
struct LongFloatU { long long x; struct FloatU u; };
struct IntsArr { int x; int y; struct FloatU items[1]; };
union LongOrPair { long long x; struct FloatU items[2]; };
struct AnonAfter { long long x; struct { float f; int : 32; }; };
struct IntU { int i; int : 32; };
struct HeldInt { double d; struct IntU u; };
struct HeldNamed { double d; struct Named n; };
struct TailInt { long long : 64; int x; };
struct GapInt { int x; long long : 64; };
struct TailHolder { struct TailInt inner; };
struct CharGap { char c; int : 32; };
struct Small { char c; short : 16; char d; };
struct Big { long long : 64; long long : 64; int x; };
struct FloatThenLong { float f; char : 2; long long b : 60; };
struct ShortThenInt { short s; char a : 2; int b : 20; };
struct FZ { float f; int : 0; float g; };
struct FZL { float f; long long : 0; float g; };
int take_float_u(struct FloatU v, int x);
int take_lead_u(struct LeadU v);
int take_double_u(struct DoubleU v);
int take_float_or(union FloatOr v);
int take_holder(struct FloatHolder v);
int take_arr(struct FloatArr v);
struct FloatU make_float_u(void);
int call_float(int (*cb)(struct FloatU v));
int take_named(struct Named v);
int take_split(struct Split v);
int take_wide(struct Wide v);
int take_wide_lead(struct WideLead v);
int take_b3(struct B3 v);
int take_enum_u(struct EnumU v);
int take_td_u(struct TdU v);
int take_bool_u(struct BoolU v);
int take_anon_u(struct AnonU v);
int take_long_float_u(struct LongFloatU v);
int take_ints_arr(struct IntsArr v);
int take_long_or_pair(union LongOrPair v);
int take_anon_after(struct AnonAfter v);
int take_held_int(struct HeldInt v);
int take_held_named(struct HeldNamed v);
int by_pointer(struct FloatU *v);
int take_tail_int(struct TailInt v);
int take_gap_int(struct GapInt v);
int take_tail_holder(struct TailHolder v);
int take_char_gap(struct CharGap v);
int take_small(struct Small v);
int take_big(struct Big v);
struct TailInt make_tail_int(void);
int call_tail(int (*cb)(struct TailInt t));
int use_pointers(struct TailInt *t, struct GapInt *g);
int take_ftl(struct FloatThenLong v);
int take_sti(struct ShortThenInt v);
int take_fz(struct FZ v);
int take_fzl(struct FZL v);
