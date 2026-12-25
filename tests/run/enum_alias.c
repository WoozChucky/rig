// enum_alias.c: C's side of tests/run/enum_alias.rig (issue #434): the
// struct its enums are in, as C lays it out. The runner builds it with the
// pinned clang, into an object the program is linked with (rig build's
// --link) and into a library the interpreted run loads (bin/unit-tests
// --interpret's --c-library).
//
// No headers: the runner compiles it -ffreestanding, with nothing but
// clang. RIG_TEST_EXPORT is empty for the object and __declspec(dllexport)
// for the Windows DLL, so the program linked with the object exports
// nothing.

typedef struct {
    unsigned char kind;
    unsigned char look;
    short level;
    unsigned char kinds[3];
    unsigned short count;
    unsigned char *next;
} Packet;

RIG_TEST_EXPORT long long rig_test_size(void) { return sizeof(Packet); }

RIG_TEST_EXPORT Packet rig_test_make(void) { return (Packet){200, 129, -300, {1, 0, 200}, 7, 0}; }

// Every field, each at its own weight, so one read elsewhere shows: next by
// the Kind it points at.
RIG_TEST_EXPORT int rig_test_sum(const Packet *p) {
    return p->kind + p->look * 2 + p->level * 3 + p->kinds[0] * 5 + p->kinds[1] * 7 + p->kinds[2] * 11 + p->count * 13 +
           *p->next * 17;
}

RIG_TEST_EXPORT short rig_test_next(unsigned char kind, short level) { return kind == 200 ? 300 : level + 1; }
