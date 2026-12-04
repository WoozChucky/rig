// Structs held by their names (spec 10.10), as Microsoft's C has them
// (clang's default for Windows, -fms-extensions in args for Linux), whose
// fields' names would clash in the struct that holds them. A field of the
// holder's own that has a name a held struct's field has, its context_
// after the held context's, takes another _, context__. Two held structs
// whose fields have one name, each one's run of bit-fields _bitfields_0,
// or context's context_ and a context_ of C's, can't both be written in
// it: the holder is skipped, and what uses it.
typedef struct tagA { int a; unsigned fa : 1; } A;
typedef struct tagB { int b; unsigned fb : 1; } B;
typedef struct tagTwo { A; B; int c; } Two;
void use_two(Two *t);

typedef struct tagR { int context; } R;
typedef struct tagH { R; int context_; } H;
void use_h(H *h);

typedef struct tagR2 { int context_; } R2;
typedef struct tagH2 { R; R2; } H2;
void use_h2(H2 *h);
