// unnamed_bitfields_by_value's structs and unions, read for macOS on arm64
// (spec 10.10), whose C counts an unnamed bit-field's bytes as an integer's
// when it passes a struct by value, as Rig counts a run's: FloatU goes in an
// integer register in both, and what System V's C passes otherwise is bound.
// Only a struct of unnamed bit-fields alone is passed as nothing, whatever
// its size: B3, B160, which System V's C passes in memory, and HeldB3, which
// holds B3 alone. C ignores such a struct, and a : 0, in what holds it too:
// where only floats are left, up to 4 of one type and as large as the whole,
// they go in float registers, where Rig would pass the run's bytes in an
// integer one: OrNone, OrNones, HeldOr, OrZero and HeldOrs are skipped, and
// OrMore, whose struct is larger, Mixed, OrNoArray, which holds an array of
// none, and Five are bound. The args make clang read the header for macOS, so
// the output is the same on every host.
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
struct B160 { int : 32; int : 32; int : 32; int : 32; int : 32; };
struct HeldB3 { struct B3 items[2]; };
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
int take_b160(struct B160 v);
struct HeldB3 make_held_b3(void);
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
struct None32 { int : 32; };
struct None64 { long long : 64; };
union OrNone { float f; struct None32 b; };
union OrNones { double d; struct None32 b[2]; };
struct HeldOr { union OrNone u; float g; };
union OrZero { float f; int : 0; };
struct HeldOrs { union OrNone u[2]; float g[2]; };
union OrMore { float f; struct None64 b; };
union Mixed { float f; struct None32 b; double d; };
union OrNoArray { float f; struct None32 b; int none[0]; };
union Five { float f[5]; struct None32 b; };
int take_or_none(union OrNone v);
int take_or_nones(union OrNones v);
int take_held_or(struct HeldOr v);
union OrZero make_or_zero(void);
int call_held_ors(int (*cb)(struct HeldOrs v));
int take_or_more(union OrMore v);
int take_mixed(union Mixed v);
int take_or_no_array(union OrNoArray v);
int take_five(union Five v);
