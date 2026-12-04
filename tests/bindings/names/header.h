// Names Rig keeps for itself (spec 10.10): a keyword, a built-in type's
// name, a predeclared name or Preload's gets a trailing _, a function's C
// name kept as its #foreign string; fields and parameters made unique; a
// typedef named as Rig's own type of its number left out, one of another
// type renamed.
int context(int cast, int);
typedef struct Fields {
    int context;
    int context_;
    int string;
    int it;
    int type;
} Fields;
typedef int string;
typedef unsigned char u8;
typedef int s32;
typedef int u16;
typedef struct Any Any;
typedef struct Context Context;
#define OS 1
void array_add(void);
#define size_of 2
void type_info(int arg2, int);
void use(u8 byte, s32 number, string text, u16 wide, Any *any, Context *ctx);
