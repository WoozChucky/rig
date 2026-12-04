// Structs (spec 10.10): a typedef's name taken by the struct it names, a
// tag kept when a declaration names the struct by it, a struct declared
// inside another, one pointing at itself, a flexible array member, arrays
// of arrays, opaque structs and unions, a struct declared before its
// definition, structs by value, aliases, and a pointer's typedef to a
// struct with no name, which Rig can't name.
typedef struct Vector2 {
    float x, y;
} Vector2;

typedef struct Pair_s {
    int a, b;
} Pair_t;

typedef struct Kept_s {
    int a;
} Kept_t;
void use_kept(struct Kept_s *kept);

struct Outer {
    struct Inner {
        int a;
    } inner;
    char name[8];
    double weight;
};

struct Node {
    struct Node *next;
    int value;
};

typedef struct Flex {
    int count;
    int data[];
} Flex;

typedef struct Matrix {
    float m[4][4];
} Matrix;

typedef struct Handle Handle;
Handle *open_handle(const char *name);
void close_handle(Handle *handle);

union Opaque;
void use_opaque(union Opaque *opaque);

struct Later;
void use_later(struct Later *later);
struct Later {
    int x;
};

Vector2 add(Vector2 a, Vector2 b);
typedef Vector2 Point;
typedef Pair_t *Pair_Ptr;

typedef struct {
    int z;
} *PFOO;
void use_pfoo(PFOO foo);
