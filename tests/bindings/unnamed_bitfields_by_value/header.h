// Structs and a union of up to 16 bytes with unnamed bit-fields, passed by
// value (spec 10.10). System V's C passes each eightbyte by the class of
// what it holds, unnamed bit-fields ignored, where Rig counts a run's bytes
// as an integer's: FloatU's f goes in a float register in C, in an integer
// one, with the bit-field's bytes, in Rig, so a function passing it, as a
// parameter or its result, inside a function pointer, held by another
// struct or as an array's element, is skipped. So is one passing LeadU or
// DoubleU, whose eightbyte of the unnamed bit-field holds nothing to C, or
// the union FloatOr. Named's eightbyte holds a named bit-field, and Split's
// an int, which C passes as an integer too, and Wide is over 16 bytes,
// which both pass in memory: those are bound, as is a pointer. B3, unnamed
// bit-fields alone, is an empty struct to System V's C. The args make clang
// read the header for Linux, so the output is Linux's on either host.
struct FloatU { float f; int : 32; };
struct LeadU { long long : 64; double d; };
struct DoubleU { double d; long long : 64; };
union FloatOr { float f; int : 32; };
struct FloatHolder { struct FloatU inner; };
struct FloatArr { struct FloatU items[1]; };
struct Named { float f; int : 16; int on : 16; };
struct Split { int x; int : 32; double d; };
struct Wide { double a; double b; int : 32; };
struct B3 { int : 3; };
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
int take_b3(struct B3 v);
int by_pointer(struct FloatU *v);
