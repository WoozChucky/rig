// Unions and anonymous members (spec 10.10): an anonymous union and struct
// written in their record, records with no name that a field names, by
// value, through a pointer or as an array's elements, named after the
// struct and the field, and one inside an anonymous member, named after the
// struct around it.
typedef struct Anon {
    int kind;
    union {
        int i;
        float f;
    };
    struct {
        short lo, hi;
    };
    struct {
        int x, y;
    } pos;
} Anon;

typedef union Value {
    long long i;
    double d;
    unsigned char bytes[8];
} Value;

typedef struct Holder {
    struct {
        int x;
    } *ptr;
    struct {
        int y;
    } arr[2];
} Holder;

typedef struct Tagged {
    int type;
    union {
        struct {
            int a, b;
        };
        struct {
            float c;
        } inner;
    };
} Tagged;

void read_value(Value value, Anon *anon, Tagged *tagged);
